/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The Win32 system table of the 95, 98 and Me Setup engine (record 0033).
   Every call here is one Windows 95 retail exports (check-imports9x.py
   holds the image to s9x-imports.allow); no C runtime. */
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include "s9xdlg.h"
#include "s9xwin.h"
#include "../../wdm/pad/rdcupmrg.c"   /* XpHidRead */
#include "s9xeng.h"
#include "s9xbuild.h"
#include "rdchctl.h"
#include "rdchmonstop.h"

#define W_HELPER_NAME "RDCHDI.EXE"
/* Draft names (record 0033 section 2 keeps the job and result contract;
   the folder is this table's choice). Each job has its own serial,
   RDCJnnnn.JOB, .RES and .PND: a helper an earlier job or run left
   running never writes a file a later job reads, and the .PND marker,
   written once the helper starts and removed when it is known to have
   ended, names its process for a later run. */
#define W_JOB_STEM    "RDCJ"
#define W_JOB_NAME    "RDCJ0000.JOB" /* the length of every job name */
#define W_LOG_NAME    "RDCHINST.LOG"
#define W_PENDING_HEAD "RDCHDI-PENDING "
/* A 16-bit program's command tail holds 126 characters and the job path
   at most 80 (the helper's contract, as rdc-usb-windows reads it on 98
   SE: CreateProcessA failed at 127). */
#define W_TAIL_MAX    126U
#define W_JOBPATH_MAX 80U
/* The helper's END line there and the process still running this long:
   the job is over and the process is stuck (rdc-usb-windows' wait). */
#define W_END_GRACE_MS 60000UL
#define W_KEY_MAX     (2U * S9X_PATH)

static struct w_state {
    char sysdrive[S9X_PATH];
    char log_given[S9X_PATH];
    int log_explicit;
    int logging;
    int log_state;
    char log_path[S9X_PATH];
    HANDLE log_file;
    unsigned long helper_cap_ms;
    /* A job that did not end within the cap: from then on the table
       changes nothing (s9xsys.h, S9X_PENDING). */
    int outstanding;
    int frozen_noted;
    HANDLE outstanding_process;
    HANDLE lock_file;
    char lock_path[S9X_PATH];
    HANDLE one_setup;           /* the lock whatever the folder */
    char folder[S9X_PATH];      /* the installation's (at_folder) */
} w;

/* ---- strings ---- */

static unsigned w_len(const char *s)
{
    unsigned n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static char w_upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

/* Copies or appends within size; 0 when it does not fit (out holds what
   it held before for an append, or "" for a copy). */
static int w_copy(char *out, unsigned size, const char *s)
{
    unsigned n = w_len(s);

    if (size == 0 || n >= size) {
        if (size != 0) {
            out[0] = '\0';
        }
        return 0;
    }
    for (size = 0; size <= n; size++) {
        out[size] = s[size];
    }
    return 1;
}

static int w_cat(char *out, unsigned size, const char *s)
{
    unsigned n = w_len(out);
    unsigned m = w_len(s);
    unsigned i;

    if (n + m >= size) {
        return 0;
    }
    for (i = 0; i <= m; i++) {
        out[n + i] = s[i];
    }
    return 1;
}

/* dir, a backslash unless dir ends in one, then name. */
static int w_join(char *out, unsigned size, const char *dir, const char *name)
{
    unsigned n;

    if (!w_copy(out, size, dir)) {
        return 0;
    }
    n = w_len(out);
    if (n != 0 && out[n - 1] != '\\' && !w_cat(out, size, "\\")) {
        return 0;
    }
    return w_cat(out, size, name);
}

static void w_mem_copy(void *to, const void *from, unsigned long n)
{
    unsigned char *t = (unsigned char *)to;
    const unsigned char *f = (const unsigned char *)from;

    while (n-- != 0) {
        *t++ = *f++;
    }
}

/* ---- errors ---- */

static int w_file_error(DWORD error)
{
    switch (error) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return S9X_ABSENT;
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return S9X_INUSE;
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS:
        return S9X_EXISTS;
    default:
        return S9X_FAIL;
    }
}

/* Windows 95 reports a missing key as ERROR_FILE_NOT_FOUND, and a key
   path that cannot be opened at all (a missing HKEY_DYN_DATA branch) as
   ERROR_BADKEY. */
static int w_reg_error(LONG error)
{
    switch (error) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_BADKEY:
    case ERROR_NO_MORE_ITEMS:
        return S9X_ABSENT;
    case ERROR_MORE_DATA:
        return S9X_SMALL;
    default:
        return S9X_FAIL;
    }
}

/* ---- memory ---- */

static void *w_alloc(void *ctx, unsigned long size)
{
    (void)ctx;
    return HeapAlloc(GetProcessHeap(), 0, size != 0 ? size : 1);
}

static void w_release(void *ctx, void *block)
{
    (void)ctx;
    if (block != NULL) {
        HeapFree(GetProcessHeap(), 0, block);
    }
}

/* ---- log ---- */

static unsigned long w_ticks(void *ctx)
{
    (void)ctx;
    return GetTickCount();
}

/* A global atom: Windows 95 to Me keep it when the program that made it has
   ended and when the user logs off, and lose it when they start (read on 95,
   95 OSR2, 98, 98 SE and Me). */
static int w_start_mark(void *ctx, int set)
{
    static const char mark[] = "RDCWinHidStart";

    (void)ctx;
    if (GlobalFindAtomA(mark) != 0) {
        return 1;
    }
    return set && GlobalAddAtomA(mark) != 0;
}

static int w_lead_byte(void *ctx, unsigned char c)
{
    (void)ctx;
    return IsDBCSLeadByte(c) != 0;
}

static void w_host_info(void *ctx, char *when, unsigned when_size, char *machine, unsigned machine_size)
{
    SYSTEMTIME t;
    SYSTEM_INFO si;
    char line[160], rev[16];
    HKEY key;
    DWORD type, size = sizeof(rev) - 1;

    (void)ctx;
    GetLocalTime(&t);
    wsprintfA(line, "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
              t.wSecond);
    w_copy(when, when_size, line);
    rev[0] = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion", 0, KEY_READ,
                      &key) == ERROR_SUCCESS) {
        if (RegQueryValueExA(key, "SubVersionNumber", NULL, &type, (BYTE *)rev, &size) != ERROR_SUCCESS ||
            type != REG_SZ)
            size = 0;
        rev[size < sizeof(rev) ? size : sizeof(rev) - 1] = 0;
        RegCloseKey(key);
    }
    GetSystemInfo(&si);
    wsprintfA(line, "%s, code page %u, language 0x%04x, processor %lu, Setup build " S9X_BUILD_ID, rev, GetACP(),
              (unsigned)GetSystemDefaultLangID(), si.dwProcessorType);
    w_copy(machine, machine_size, line);
}

/* A run that finds its log over W_LOG_MOST bytes keeps it as the one older
   copy, RDCHINST.OLD, and starts a new file; never in the middle of a run.
   Where a step would fail, the log just goes on in the same file. A file of
   the passing name is not Setup's to delete: then there is no rollover. */
#define W_LOG_MOST 0x40000UL

static void w_log_roll(const char *path)
{
    char old[S9X_PATH], passing[S9X_PATH];
    HANDLE h;
    DWORD size;
    unsigned n;

    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    size = GetFileSize(h, NULL);
    CloseHandle(h);
    if (size == 0xFFFFFFFFUL || size <= W_LOG_MOST || !w_copy(old, sizeof old, path)) return;
    n = w_len(old);
    if (n < 3) return;
    old[n - 3] = 'O';
    old[n - 2] = 'L';
    old[n - 1] = 'D';
    /* The log gives up its name first: one that is held open then costs
       the earlier copy nothing. */
    w_copy(passing, sizeof passing, old);
    passing[n - 1] = '~';
    if (GetFileAttributesA(passing) != 0xFFFFFFFFUL) return;
    /* An earlier copy that is read-only or held open cannot be replaced. */
    if (GetFileAttributesA(old) != 0xFFFFFFFFUL) {
        h = CreateFileA(old, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) return;
        CloseHandle(h);
    }
    if (!MoveFileA(path, passing)) return;
    if ((!DeleteFileA(old) && GetFileAttributesA(old) != 0xFFFFFFFFUL) || !MoveFileA(passing, old))
        MoveFileA(passing, path);
}

static HANDLE w_log_open(const char *path)
{
    HANDLE h;

    /* A file /log names may be anybody's: only Setup's own log rolls over. */
    if (!w.log_explicit) w_log_roll(path);
    /* Through to the disk: after a crash the last step can be read. */
    h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);

    if (h != INVALID_HANDLE_VALUE &&
        SetFilePointer(h, 0, NULL, FILE_END) == 0xFFFFFFFFUL) {
        CloseHandle(h);
        h = INVALID_HANDLE_VALUE;
    }
    return h;
}

/* Record 0011 section 3: the explicit /log path, else the system drive's
   root, else the system's temp directory; an explicit path that fails
   gets no fallback, since the caller chose where the log goes. */
static void w_log_start(void)
{
    char path[S9X_PATH];
    char temp[S9X_PATH];
    DWORD n;

    w.log_state = S9X_LOG_FAILED;
    w.log_path[0] = '\0';
    if (w.log_explicit) {
        w_copy(path, sizeof path, w.log_given);
    } else if (!w_copy(path, sizeof path, w.sysdrive) ||
               !w_join(path, sizeof path, path, W_LOG_NAME)) {
        path[0] = '\0';
    }
    if (path[0] != '\0') {
        w.log_file = w_log_open(path);
        if (w.log_file != INVALID_HANDLE_VALUE) {
            w.log_state = S9X_LOG_OPEN;
            w_copy(w.log_path, sizeof w.log_path, path);
            return;
        }
    }
    if (w.log_explicit) {
        return;
    }
    n = GetTempPathA(sizeof temp, temp);
    if (n == 0 || n >= sizeof temp ||
        !w_join(path, sizeof path, temp, W_LOG_NAME)) {
        return;
    }
    w.log_file = w_log_open(path);
    if (w.log_file != INVALID_HANDLE_VALUE) {
        w.log_state = S9X_LOG_FALLBACK;
        w_copy(w.log_path, sizeof w.log_path, path);
    }
}

static void w_log(void *ctx, const char *line)
{
    DWORD wrote;

    (void)ctx;
    if (!w.logging) {
        return;
    }
    if (w.log_state == S9X_LOG_NONE) {
        w_log_start();
    }
    if (w.log_state != S9X_LOG_OPEN && w.log_state != S9X_LOG_FALLBACK) {
        return;
    }
    if (!WriteFile(w.log_file, line, w_len(line), &wrote, NULL) ||
        wrote != w_len(line) ||
        !WriteFile(w.log_file, "\r\n", 2, &wrote, NULL) || wrote != 2) {
        /* A log that stops part-way is a failed log: say so at the end. */
        CloseHandle(w.log_file);
        w.log_file = INVALID_HANDLE_VALUE;
        w.log_state = S9X_LOG_FAILED;
    }
}

/* While a helper job is outstanding every change is refused: the helper
   may still be writing through SETUPX, so neither the next step nor a
   rollback may run (s9xsys.h, S9X_PENDING). The lock and the record
   stay as they are for a later run. */
static int w_frozen(void)
{
    if (!w.outstanding) {
        return 0;
    }
    if (!w.frozen_noted) {
        w.frozen_noted = 1;
        w_log(NULL, "helper: a job is outstanding; Setup changes nothing more");
    }
    return 1;
}

/* ---- registry ---- */

static HKEY w_root(enum s9x_root root)
{
    return root == S9X_HKDD ? HKEY_DYN_DATA : HKEY_LOCAL_MACHINE;
}

/* The key opened, or the root itself for an empty path (*opened 0). */
static LONG w_open(HKEY root, const char *key, REGSAM access, HKEY *h,
                   int *opened)
{
    *opened = 0;
    if (key == NULL || key[0] == '\0') {
        *h = root;
        return ERROR_SUCCESS;
    }
    *opened = 1;
    return RegOpenKeyExA(root, key, 0, access, h);
}

static void w_close_key(HKEY h, int opened)
{
    if (opened) {
        RegCloseKey(h);
    }
}

static int w_reg_subkey(void *ctx, enum s9x_root root, const char *key,
                        unsigned long index, char *name, unsigned size)
{
    HKEY h;
    int opened;
    LONG e;
    DWORD n = size;

    (void)ctx;
    e = w_open(w_root(root), key, KEY_READ, &h, &opened);
    if (e != ERROR_SUCCESS) {
        return w_reg_error(e);
    }
    e = RegEnumKeyExA(h, index, name, &n, NULL, NULL, NULL, NULL);
    w_close_key(h, opened);
    return e == ERROR_SUCCESS ? S9X_OK : w_reg_error(e);
}

static int w_reg_value_at(void *ctx, enum s9x_root root, const char *key,
                          unsigned long index, char *name,
                          unsigned name_size, unsigned long *type,
                          unsigned char *data, unsigned long *size)
{
    HKEY h;
    int opened;
    LONG e;
    DWORD n = name_size;
    DWORD t = 0;
    DWORD d = *size;
    char big[S9X_MAX_NAME + 1];

    (void)ctx;
    e = w_open(w_root(root), key, KEY_READ, &h, &opened);
    if (e != ERROR_SUCCESS) {
        return w_reg_error(e);
    }
    e = RegEnumValueA(h, index, name, &n, NULL, &t, data, &d);
    if (e == ERROR_MORE_DATA) {
        /* Windows 95 does not say which of the two did not fit, nor
           always how much data there is: ask again for the sizes alone. */
        n = sizeof big;
        d = 0;
        e = RegEnumValueA(h, index, big, &n, NULL, &t, NULL, &d);
        if (e == ERROR_SUCCESS) {
            *size = d;
            e = ERROR_MORE_DATA;
        }
    } else if (e == ERROR_SUCCESS) {
        *size = d;
    }
    w_close_key(h, opened);
    if (type != NULL) {
        *type = t;
    }
    return e == ERROR_SUCCESS ? S9X_OK : w_reg_error(e);
}

static int w_reg_get(void *ctx, enum s9x_root root, const char *key,
                     const char *value, unsigned long *type,
                     unsigned char *data, unsigned long *size)
{
    HKEY h;
    int opened;
    LONG e;
    DWORD t = 0;
    DWORD d = *size;
    const char *v = value != NULL && value[0] != '\0' ? value : NULL;

    (void)ctx;
    e = w_open(w_root(root), key, KEY_READ, &h, &opened);
    if (e != ERROR_SUCCESS) {
        return w_reg_error(e);
    }
    e = RegQueryValueExA(h, v, NULL, &t, data, &d);
    if (e == ERROR_MORE_DATA) {
        d = 0;
        if (RegQueryValueExA(h, v, NULL, &t, NULL, &d) == ERROR_SUCCESS) {
            *size = d;
        }
    } else if (e == ERROR_SUCCESS) {
        *size = d;
    }
    w_close_key(h, opened);
    if (type != NULL) {
        *type = t;
    }
    return e == ERROR_SUCCESS ? S9X_OK : w_reg_error(e);
}

static int w_reg_create_key(void *ctx, const char *key)
{
    HKEY h;
    DWORD how;
    LONG e;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    if (key == NULL || key[0] == '\0') {
        return S9X_FAIL;
    }
    e = RegCreateKeyExA(HKEY_LOCAL_MACHINE, key, 0, "",
                        REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &h,
                        &how);
    if (e != ERROR_SUCCESS) {
        return S9X_FAIL;
    }
    RegCloseKey(h);
    return S9X_OK;
}

static int w_reg_set(void *ctx, const char *key, const char *value,
                     unsigned long type, const unsigned char *data,
                     unsigned long size)
{
    HKEY h;
    DWORD how;
    LONG e;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    if (key == NULL || key[0] == '\0') {
        return S9X_FAIL;
    }
    e = RegCreateKeyExA(HKEY_LOCAL_MACHINE, key, 0, "",
                        REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &h,
                        &how);
    if (e != ERROR_SUCCESS) {
        return S9X_FAIL;
    }
    e = RegSetValueExA(h, value != NULL && value[0] != '\0' ? value : NULL,
                       0, type, (CONST BYTE *)data, size);
    RegCloseKey(h);
    return e == ERROR_SUCCESS ? S9X_OK : S9X_FAIL;
}

static int w_reg_delete_value(void *ctx, const char *key, const char *value)
{
    HKEY h;
    int opened;
    LONG e;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    e = w_open(HKEY_LOCAL_MACHINE, key, KEY_SET_VALUE, &h, &opened);
    if (e != ERROR_SUCCESS) {
        return w_reg_error(e);
    }
    e = RegDeleteValueA(h, value != NULL && value[0] != '\0' ?
                           (LPSTR)value : NULL);
    w_close_key(h, opened);
    return e == ERROR_SUCCESS ? S9X_OK : w_reg_error(e);
}

/* Subkeys first, then the key. Windows 95's RegDeleteKey would take the
   subkeys with it, but NT's would not, and the walk makes the order of
   the deletes the same as the fake system's in the host tests. */
static int w_delete_tree(const char *key)
{
    char child[W_KEY_MAX];
    char name[S9X_MAX_NAME + 1];
    HKEY h;
    LONG e;
    DWORD n;
    int r;

    e = RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_ALL_ACCESS, &h);
    if (e != ERROR_SUCCESS) {
        return w_reg_error(e);
    }
    for (;;) {
        n = sizeof name;
        e = RegEnumKeyExA(h, 0, name, &n, NULL, NULL, NULL, NULL);
        if (e == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (e != ERROR_SUCCESS || !w_join(child, sizeof child, key, name)) {
            RegCloseKey(h);
            return S9X_FAIL;
        }
        r = w_delete_tree(child);
        if (r != S9X_OK) {
            RegCloseKey(h);
            return S9X_FAIL;
        }
    }
    RegCloseKey(h);
    e = RegDeleteKeyA(HKEY_LOCAL_MACHINE, key);
    return e == ERROR_SUCCESS ? S9X_OK : S9X_FAIL;
}

static int w_reg_delete_tree(void *ctx, const char *key)
{
    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    /* Never the whole of HKEY_LOCAL_MACHINE. */
    if (key == NULL || key[0] == '\0') {
        return S9X_FAIL;
    }
    return w_delete_tree(key);
}

/* HKEY_LOCAL_MACHINE: on Windows 95, 98 and Me that writes the registry's
   files, whichever key changed. */
static int w_reg_flush(void *ctx)
{
    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    return RegFlushKey(HKEY_LOCAL_MACHINE) == ERROR_SUCCESS ? S9X_OK : S9X_FAIL;
}

static void w_note(const char *a, const char *b);

/* The volume of path written to the disk: INT 21h AX=710Dh with flush
   through VWIN32 (the DOS register packet), else INT 21h AH=0Dh, which
   resets every disk. A path without a drive letter has nothing to do.
   0 refused, 1 this volume is written, 2 every disk is. */
static int w_cache_out(HANDLE vwin32, const char *path)
{
    struct { DWORD ebx, edx, ecx, eax, edi, esi, flags; } r;
    DWORD got;
    char letter = (char)(path[0] | 0x20);

    if (letter < 'a' || letter > 'z' || path[1] != ':') return 1;
    r.ebx = r.edi = r.esi = 0;
    r.edx = (DWORD)(letter - 'a' + 1);
    r.ecx = 1;
    r.eax = 0x710d;
    r.flags = 1;
    if (DeviceIoControl(vwin32, 1, &r, sizeof(r), &r, sizeof(r), &got, NULL) &&
        !(r.flags & 1) && (r.eax & 0xffffUL) != 0x7100)
        return 1;
    r.ebx = r.edx = r.ecx = r.edi = r.esi = r.flags = 0;
    r.eax = 0x0d00;
    return DeviceIoControl(vwin32, 1, &r, sizeof(r), &r, sizeof(r), &got, NULL) ? 2 : 0;
}

static int w_disk_flush(void *ctx)
{
    char windows[MAX_PATH], kit[MAX_PATH];
    HANDLE h;
    int ok, more;

    (void)ctx;
    if (w_frozen() || !GetWindowsDirectoryA(windows, sizeof(windows))) return S9X_FAIL;
    h = CreateFileA("\\\\.\\VWIN32", 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) return S9X_FAIL;
    ok = w_cache_out(h, windows);
    if (ok != 2 && !GetModuleFileNameA(NULL, kit, sizeof(kit))) {
        ok = 0;
    } else if (ok != 2 && (kit[0] | 0x20) != (windows[0] | 0x20)) {
        more = w_cache_out(h, kit);
        /* A reset of every disk has the Windows volume in it. */
        ok = more == 2 ? 2 : more ? ok : 0;
    }
    /* A folder chosen on another disk; w_cache_out has nothing to do for none. */
    if (ok == 1 && (w.folder[0] | 0x20) != (windows[0] | 0x20) && (w.folder[0] | 0x20) != (kit[0] | 0x20)) {
        more = w_cache_out(h, w.folder);
        ok = more == 2 ? 2 : more ? ok : 0;
    }
    CloseHandle(h);
    return ok ? S9X_OK : S9X_FAIL;
}

/* ---- files ---- */

static DWORD w_attributes(const char *path)
{
    return GetFileAttributesA(path);
}

#define W_NONE 0xFFFFFFFFUL

/* A read-only destination is Setup's to replace: copies from a CD keep
   the CD's read-only bit, so clear it before a write and after a copy. */
static void w_writable(const char *path)
{
    DWORD a = w_attributes(path);

    if (a != W_NONE && (a & FILE_ATTRIBUTE_READONLY) &&
        !(a & FILE_ATTRIBUTE_DIRECTORY)) {
        SetFileAttributesA(path, a & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    }
}

/* Windows 95 answers a write to a running program's or a loaded DLL's
   file with ERROR_ACCESS_DENIED rather than a sharing violation. Taken as
   in use when the file is there, is no folder, is no longer read-only and
   an exclusive open is refused too. */
static int w_in_use(const char *path, DWORD error)
{
    DWORD a;
    HANDLE h;
    DWORD e;

    if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION) {
        return 1;
    }
    if (error != ERROR_ACCESS_DENIED) {
        return 0;
    }
    a = w_attributes(path);
    if (a == W_NONE ||
        (a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY))) {
        return 0;
    }
    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return 0;
    }
    e = GetLastError();
    return e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION ||
           e == ERROR_ACCESS_DENIED;
}

static HANDLE w_open_read(const char *path)
{
    return CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}

static int w_file_size(void *ctx, const char *path, unsigned long *size)
{
    HANDLE h;
    DWORD n;

    (void)ctx;
    h = w_open_read(path);
    if (h == INVALID_HANDLE_VALUE) {
        return w_file_error(GetLastError());
    }
    n = GetFileSize(h, NULL);
    CloseHandle(h);
    if (n == 0xFFFFFFFFUL) {
        return S9X_FAIL;
    }
    *size = n;
    return S9X_OK;
}

static int w_read_whole(const char *path, unsigned char *buf,
                        unsigned long cap, unsigned long *len)
{
    HANDLE h;
    DWORD size;
    DWORD got = 0;
    DWORD part;

    *len = 0;
    h = w_open_read(path);
    if (h == INVALID_HANDLE_VALUE) {
        return w_file_error(GetLastError());
    }
    size = GetFileSize(h, NULL);
    if (size == 0xFFFFFFFFUL) {
        CloseHandle(h);
        return S9X_FAIL;
    }
    *len = size;
    if (size > cap) {
        CloseHandle(h);
        return S9X_SMALL;
    }
    while (got < size) {
        if (!ReadFile(h, buf + got, size - got, &part, NULL) || part == 0) {
            CloseHandle(h);
            return S9X_FAIL;
        }
        got += part;
    }
    CloseHandle(h);
    return S9X_OK;
}

static int w_file_read(void *ctx, const char *path, unsigned char *buf,
                       unsigned long cap, unsigned long *len)
{
    (void)ctx;
    return w_read_whole(path, buf, cap, len);
}

static int w_write_whole(const char *path, const void *data,
                         unsigned long len)
{
    HANDLE h;
    DWORD wrote;
    DWORD e;

    w_writable(path);
    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        e = GetLastError();
        return w_in_use(path, e) ? S9X_INUSE : w_file_error(e);
    }
    if (len != 0 &&
        (!WriteFile(h, data, len, &wrote, NULL) || wrote != len)) {
        CloseHandle(h);
        return S9X_FAIL;
    }
    /* On disk before the caller goes on: a saved record generation or
       original must outlive a power cut that follows (record 0033 6.2). */
    if (!FlushFileBuffers(h)) {
        CloseHandle(h);
        return S9X_FAIL;
    }
    if (!CloseHandle(h)) {
        return S9X_FAIL;
    }
    return S9X_OK;
}

static int w_file_write(void *ctx, const char *path, const void *data,
                        unsigned long len)
{
    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    return w_write_whole(path, data, len);
}

static int w_file_patch(void *ctx, const char *path, const void *data,
                        unsigned long len)
{
    HANDLE h;
    DWORD wrote;
    DWORD e;
    int ok;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    w_writable(path);
    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        e = GetLastError();
        return w_in_use(path, e) ? S9X_INUSE : w_file_error(e);
    }
    ok = WriteFile(h, data, len, &wrote, NULL) && wrote == len &&
         FlushFileBuffers(h);
    return CloseHandle(h) && ok ? S9X_OK : S9X_FAIL;
}

/* Copies through a handle of its own and flushes that handle, for the
   reason w_write_whole gives: the queue line that could finish this file
   goes next (record 0033 6.2). A flush through another handle, as after
   CopyFile, need not write what this one wrote. */
static int w_file_copy(void *ctx, const char *src, const char *dst)
{
    static BYTE block[16384];
    FILETIME changed;
    DWORD attributes;
    DWORD wrote;
    DWORD n;
    DWORD e;
    HANDLE from;
    HANDLE to;
    int ok;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    attributes = w_attributes(src);
    if (attributes == W_NONE) {
        return S9X_ABSENT;
    }
    from = CreateFileA(src, GENERIC_READ, FILE_SHARE_READ, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (from == INVALID_HANDLE_VALUE) {
        return S9X_FAIL;
    }
    w_writable(dst);
    to = CreateFileA(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                     FILE_ATTRIBUTE_ARCHIVE |
                     (attributes & (FILE_ATTRIBUTE_HIDDEN |
                                    FILE_ATTRIBUTE_SYSTEM)), NULL);
    if (to == INVALID_HANDLE_VALUE) {
        e = GetLastError();
        CloseHandle(from);
        return w_in_use(dst, e) ? S9X_INUSE : w_file_error(e);
    }
    do {
        ok = ReadFile(from, block, sizeof block, &n, NULL) &&
             (n == 0 || (WriteFile(to, block, n, &wrote, NULL) && wrote == n));
    } while (ok && n != 0);
    /* The copy keeps the date, as a copy in Windows does. */
    ok = ok && GetFileTime(from, NULL, NULL, &changed) &&
         SetFileTime(to, NULL, NULL, &changed) && FlushFileBuffers(to);
    CloseHandle(from);
    return CloseHandle(to) && ok ? S9X_OK : S9X_FAIL;
}

/* Windows 95 has no rename that replaces (its MoveFileEx is not
   implemented) and the old file is never deleted first: a stop between
   the two would leave neither. s9x_write_safe moves the old generation
   aside instead (record 0033 section 6.2). MoveFile does not say the new
   name is on the disk when it returns: the file's first bytes are written
   again under it and flushed, which writes its directory entry too. */
static int w_name_flushed(const char *path)
{
    BYTE b[S9X_SECTOR];
    HANDLE h;
    DWORD n;
    DWORD wrote;
    int ok;

    h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    ok = ReadFile(h, b, sizeof b, &n, NULL) &&
         SetFilePointer(h, 0, NULL, FILE_BEGIN) == 0 &&
         (n == 0 || (WriteFile(h, b, n, &wrote, NULL) && wrote == n)) &&
         FlushFileBuffers(h);
    return CloseHandle(h) && ok;
}

static int w_file_rename(void *ctx, const char *src, const char *dst)
{
    DWORD e;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    if (w_attributes(src) == W_NONE) {
        return S9X_ABSENT;
    }
    if (w_attributes(dst) != W_NONE) {
        return S9X_EXISTS;
    }
    if (!MoveFileA(src, dst)) {
        e = GetLastError();
        return w_in_use(src, e) ? S9X_INUSE : S9X_FAIL;
    }
    if (!w_name_flushed(dst)) {
        w_note("rename: the new name may not be on the disk yet: ", dst);
    }
    return S9X_OK;
}

/* Emptied, on the disk, before it is deleted. Windows 95, 98 and Me write
   the freed clusters to the file allocation table before the folder's
   entry goes: after a power cut the file is there again, over clusters
   that are free or another file's (read from the disk of 98 SE and 95
   guests). An empty file has none. A file in use stays
   as it is, with GetLastError saying so. */
static BOOL w_gone(const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);

    if (h != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(h);
        CloseHandle(h);
    } else if (w_in_use(path, GetLastError())) {
        SetLastError(ERROR_SHARING_VIOLATION);
        return FALSE;
    }
    return DeleteFileA(path);
}

static int w_file_delete(void *ctx, const char *path)
{
    DWORD a;
    DWORD e;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    a = w_attributes(path);
    if (a == W_NONE) {
        return S9X_ABSENT;
    }
    if (a & FILE_ATTRIBUTE_DIRECTORY) {
        return S9X_FAIL;
    }
    w_writable(path);
    if (!w_gone(path)) {
        e = GetLastError();
        return w_in_use(path, e) ? S9X_INUSE : w_file_error(e);
    }
    return S9X_OK;
}

static int w_file_create_new(void *ctx, const char *path)
{
    HANDLE h;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();

        /* A file another Setup holds open answers with a sharing
           violation on some redirectors: it exists all the same. */
        if (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS ||
            (e == ERROR_SHARING_VIOLATION && w_attributes(path) != W_NONE)) {
            return S9X_EXISTS;
        }
        return w_file_error(e);
    }
    CloseHandle(h);
    return S9X_OK;
}

static int w_file_version(void *ctx, const char *path, unsigned long *ms,
                          unsigned long *ls)
{
    DWORD handle = 0;
    DWORD size;
    void *block;
    VS_FIXEDFILEINFO *fixed = NULL;
    UINT got = 0;
    int r = S9X_ABSENT;

    (void)ctx;
    if (w_attributes(path) == W_NONE) {
        return S9X_ABSENT;
    }
    size = GetFileVersionInfoSizeA((LPSTR)path, &handle);
    if (size == 0) {
        return S9X_ABSENT;
    }
    block = HeapAlloc(GetProcessHeap(), 0, size);
    if (block == NULL) {
        return S9X_FAIL;
    }
    if (!GetFileVersionInfoA((LPSTR)path, handle, size, block)) {
        r = S9X_FAIL;
    } else if (VerQueryValueA(block, "\\", (LPVOID *)&fixed, &got) &&
               fixed != NULL && got >= sizeof(VS_FIXEDFILEINFO) &&
               fixed->dwSignature == 0xFEEF04BDUL) {
        *ms = fixed->dwFileVersionMS;
        *ls = fixed->dwFileVersionLS;
        r = S9X_OK;
    }
    HeapFree(GetProcessHeap(), 0, block);
    return r;
}

static int w_is_dir(const char *path)
{
    DWORD a = w_attributes(path);

    return a != W_NONE && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* The folder and any missing parents. */
static int w_make_dir(void *ctx, const char *path)
{
    char p[S9X_PATH];
    unsigned i;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    if (w_is_dir(path)) {
        return S9X_OK;
    }
    if (!w_copy(p, sizeof p, path)) {
        return S9X_FAIL;
    }
    /* Past "X:\" (or a UNC server and share), each backslash ends a
       parent to make first. */
    for (i = 3; p[i] != '\0'; i++) {
        if (p[i] == '\\' && p[i + 1] != '\0') {
            p[i] = '\0';
            if (!w_is_dir(p)) {
                CreateDirectoryA(p, NULL);
            }
            p[i] = '\\';
        }
    }
    CreateDirectoryA(p, NULL);
    return w_is_dir(path) ? S9X_OK : S9X_FAIL;
}

static int w_remove_dir(void *ctx, const char *path)
{
    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    if (w_attributes(path) == W_NONE) {
        return S9X_ABSENT;
    }
    return RemoveDirectoryA(path) ? S9X_OK : S9X_FAIL;
}

/* By index. The files are asked for in order, so the listing goes on where the
   last call left it; any other index, or another folder, starts it again. (From
   its start each time, INF with its hundreds of files took a square of calls.) */
static struct {
    HANDLE find;                /* 0: none open */
    unsigned long next;         /* the index the next call can have */
    char dir[S9X_PATH];
} w_list;

static void w_list_close(void)
{
    if (w_list.find) {
        FindClose(w_list.find);
        w_list.find = 0;
    }
}

static int w_dir_entry(void *ctx, const char *dir, unsigned long index,
                       char *name, unsigned size)
{
    char pattern[S9X_PATH];
    WIN32_FIND_DATAA found;
    int more;

    (void)ctx;
    if (w_list.find && index && index == w_list.next && s9x_ieq(dir, w_list.dir)) {
        more = FindNextFileA(w_list.find, &found);
    } else {
        w_list_close();
        if (!w_is_dir(dir)) {
            return S9X_ABSENT;
        }
        if (!w_join(pattern, sizeof pattern, dir, "*.*") ||
            !w_copy(w_list.dir, sizeof w_list.dir, dir)) {
            return S9X_FAIL;
        }
        w_list.next = 0;
        w_list.find = FindFirstFileA(pattern, &found);
        if (w_list.find == INVALID_HANDLE_VALUE) {
            w_list.find = 0;
            return GetLastError() == ERROR_FILE_NOT_FOUND ||
                   GetLastError() == ERROR_NO_MORE_FILES ? S9X_ABSENT : S9X_FAIL;
        }
        more = 1;
    }
    for (; more; more = FindNextFileA(w_list.find, &found)) {
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue;
        }
        if (w_list.next++ == index) {
            return w_copy(name, size, found.cFileName) ? S9X_OK : S9X_SMALL;
        }
    }
    more = GetLastError() == ERROR_NO_MORE_FILES;
    w_list_close();
    return more ? S9X_ABSENT : S9X_FAIL;
}

/* ---- the device-install helper ---- */

typedef DWORD (WINAPI *w_short_fn)(LPCSTR, LPSTR, DWORD);

/* GetShortPathNameA, looked up when it is needed: NT 3.1 does not export
   it, and an import would keep Setup from starting there to say which
   folder is the right one. 0, a failure, where it is missing. */
static DWORD w_get_short(const char *path, char *out, DWORD size)
{
    HMODULE kernel = GetModuleHandleA("KERNEL32.DLL");
    w_short_fn fn = kernel == NULL ? NULL :
                    (w_short_fn)GetProcAddress(kernel, "GetShortPathNameA");

    return fn == NULL ? 0 : fn(path, out, size);
}

/* 1 when every part of p after "X:\" is an 8.3 name, as the helper's
   job contract asks for its paths. */
static int w_short_ok(const char *p)
{
    unsigned base = 0;
    unsigned ext = 0;
    int dot = 0;

    if (!((w_upper(p[0]) >= 'A' && w_upper(p[0]) <= 'Z') && p[1] == ':' &&
          p[2] == '\\')) {
        return 0;
    }
    for (p += 3; *p != '\0'; p++) {
        char c = *p;

        if (c == '\\') {
            if (base == 0 || (dot && ext == 0)) {
                return 0;
            }
            base = ext = 0;
            dot = 0;
        } else if (c == '.') {
            if (dot || base == 0) {
                return 0;
            }
            dot = 1;
        } else if (c <= ' ' || c > '~' || c == '"' || c == '*' || c == '?' ||
                   c == '/' || c == ':' || c == '<' || c == '>' || c == '|' ||
                   c == '+' || c == ',' || c == ';' || c == '=' ||
                   c == '[' || c == ']') {
            return 0;
        } else if (dot) {
            if (++ext > 3) {
                return 0;
            }
        } else if (++base > 8) {
            return 0;
        }
    }
    return !(dot && ext == 0);
}

/* The folder for the job and result files and the marker: the install
   directory, which is there once a run holds its lock, so every later run
   looks in the same place whatever its temp directory is. Before that the
   temp directory, in its 8.3 form when the job path fits the 80
   characters, else the system drive's root. out ends in a backslash. */
static int w_helper_folder(char *out, unsigned size)
{
    char temp[S9X_PATH];
    char brief[S9X_PATH];
    DWORD n;
    unsigned m;

    if (w.folder[0] != '\0' && w_copy(temp, sizeof temp, w.folder) && w_is_dir(temp)) {
        n = w_len(temp);
    } else {
        n = GetTempPathA(sizeof temp, temp);
    }
    if (n != 0 && n < sizeof temp && w_is_dir(temp)) {
        n = w_get_short(temp, brief, sizeof brief);
        if (n != 0 && n < sizeof brief) {
            m = w_len(brief);
            if (m != 0 && brief[m - 1] != '\\') {
                w_cat(brief, sizeof brief, "\\");
                m++;
            }
            for (n = 0; brief[n] != '\0'; n++) {
                brief[n] = w_upper(brief[n]);
            }
            if (m + w_len(W_JOB_NAME) <= W_JOBPATH_MAX) {
                w_cat(brief, sizeof brief, W_JOB_NAME);
                if (w_short_ok(brief)) {
                    brief[m] = '\0';
                    return w_copy(out, size, brief);
                }
            }
        }
    }
    return w_copy(out, size, w.sysdrive) && w_cat(out, size, "\\");
}

/* The engine's job text with its RESULT line naming result (the engine
   writes the whole job; where the files go is this table's choice).
   NULL when the job has no RESULT line or the text does not fit. */
static char *w_job_text(const char *job, const char *result)
{
    unsigned long n = w_len(job);
    unsigned long r = w_len(result);
    char *out = (char *)HeapAlloc(GetProcessHeap(), 0, n + r + 16);
    const char *p = job;
    char *o = out;
    int done = 0;

    if (out == NULL) {
        return NULL;
    }
    while (*p != '\0') {
        const char *e = p;
        const char *c;

        while (*e != '\0' && *e != '\n') {
            e++;
        }
        c = e;
        if (c > p && c[-1] == '\r') {
            c--;
        }
        if (!done && c - p >= 6 && p[0] == 'R' && p[1] == 'E' &&
            p[2] == 'S' && p[3] == 'U' && p[4] == 'L' && p[5] == 'T' &&
            (c - p == 6 || p[6] == ' ' || p[6] == '\t')) {
            w_mem_copy(o, "RESULT ", 7);
            o += 7;
            w_mem_copy(o, result, r);
            o += r;
            done = 1;
        } else {
            w_mem_copy(o, p, (unsigned long)(c - p));
            o += c - p;
        }
        /* Each line keeps the end it had, CR LF or LF alone. */
        if (c != e) {
            *o++ = '\r';
        }
        if (*e == '\n') {
            *o++ = '\n';
            e++;
        }
        p = e;
    }
    *o = '\0';
    if (!done) {
        HeapFree(GetProcessHeap(), 0, out);
        return NULL;
    }
    return out;
}

/* 1 when the result text holds its END line (the helper's contract: the
   END line, not the exit code, says the job is over). */
static int w_ended(const char *text)
{
    const char *p = text;

    while (*p != '\0') {
        if (p[0] == 'E' && p[1] == 'N' && p[2] == 'D' &&
            (p[3] == '\0' || p[3] == '\r' || p[3] == '\n' || p[3] == ' ')) {
            return 1;
        }
        while (*p != '\0' && *p != '\n') {
            p++;
        }
        if (*p == '\n') {
            p++;
        }
    }
    return 0;
}

static void w_note(const char *a, const char *b)
{
    char line[2 * S9X_PATH + 64];

    line[0] = '\0';
    w_cat(line, sizeof line, a);
    w_cat(line, sizeof line, b);
    w_log(NULL, line);
}

/* A line for the log and for a console that somebody is watching. */
static void w_say(const char *a)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD wrote;

    if (out != NULL && out != INVALID_HANDLE_VALUE) {
        (void)WriteFile(out, a, w_len(a), &wrote, NULL);
        (void)WriteFile(out, "\r\n", 2, &wrote, NULL);
    }
    w_log(NULL, a);
}

/* The box that says why an attended run is waiting. It is not modal: the
   helper wait goes on, pumps its messages and takes it away again. */
static HWND w_box;

static BOOL CALLBACK w_box_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    /* A drag of the caption would run Windows' own message loop, which
       holds the helper wait until the button is let go. */
    if ((msg == WM_NCLBUTTONDOWN && wp == HTCAPTION) ||
        (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_MOVE)) {
        return TRUE;
    }
    if (msg == WM_COMMAND &&
        (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL)) {
        DestroyWindow(dlg);
        w_box = NULL;
        return TRUE;
    }
    /* FALSE at WM_INITDIALOG: the focus stays with the wizard. */
    return FALSE;
}

static int w_window;

void s9x_win_window(int shown)
{
    w_window = shown;
}

static void w_box_open(void)
{
    if (w_window) {
        return;
    }
    w_box = CreateDialogParamA(GetModuleHandleA(NULL),
                               MAKEINTRESOURCEA(DLG_WAIT), NULL, w_box_proc, 0);
    if (w_box != NULL) {
        ShowWindow(w_box, SW_SHOWNOACTIVATE);
    }
}

static void w_box_pump(void)
{
    MSG msg;
    int left = 32;      /* a full queue must not keep the wait from its turn */

    while (left-- > 0 && PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (w_box == NULL || !IsDialogMessageA(w_box, &msg)) {
            DispatchMessageA(&msg);
        }
    }
}

static void w_box_close(void)
{
    if (w_box != NULL) {
        DestroyWindow(w_box);
        w_box = NULL;
    }
}

/* Reads the result file into result (terminated); S9X_ABSENT with no
   file or an empty one. */
static int w_read_result(const char *path, char *result, unsigned size)
{
    unsigned long len = 0;
    int r;

    if (size == 0) {
        return S9X_SMALL;
    }
    result[0] = '\0';
    r = w_read_whole(path, (unsigned char *)result, size - 1UL, &len);
    if (r == S9X_OK) {
        result[len] = '\0';
        if (len == 0) {
            r = S9X_ABSENT;
        }
    } else {
        result[0] = '\0';
    }
    return r;
}

/* The job's three names: folder, the stem, four hex digits, ext. */
static int w_job_file(char *out, unsigned size, const char *folder,
                      unsigned serial, const char *ext)
{
    static const char digits[] = "0123456789ABCDEF";
    char name[16];
    unsigned i;

    w_copy(name, sizeof name, W_JOB_STEM);
    for (i = 0; i < 4; i++) {
        name[4 + i] = digits[(serial >> (12 - 4 * i)) & 15U];
    }
    name[8] = '.';
    name[9] = '\0';
    return w_cat(name, sizeof name, ext) && w_join(out, size, folder, name);
}

/* A whole new file, never one that is there (the job file claims its
   serial this way). */
static int w_write_new(const char *path, const char *data, unsigned long len)
{
    HANDLE h;
    DWORD wrote;
    int ok;

    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_FILE_EXISTS ||
               GetLastError() == ERROR_ALREADY_EXISTS ? S9X_EXISTS : S9X_FAIL;
    }
    ok = (len == 0 || (WriteFile(h, data, len, &wrote, NULL) && wrote == len)) &&
         FlushFileBuffers(h);
    if (!CloseHandle(h) || !ok) {
        w_gone(path);
        return S9X_FAIL;
    }
    return S9X_OK;
}

/* 1 while the process is there and has not ended. A process id that
   cannot be opened belongs to no running process (it ended, or Windows
   restarted since); one opened again after a restart only delays the
   next run, never lets it run beside the helper. */
static int w_process_running(DWORD pid)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    DWORD code = 0;
    int running;

    if (h == NULL) {
        return 0;
    }
    running = !GetExitCodeProcess(h, &code) || code == STILL_ACTIVE;
    CloseHandle(h);
    return running;
}

/* The marker's process id, or 0 when it names none: a marker still as it
   was before its helper started, or one cut short. */
static DWORD w_marker_pid(const char *path)
{
    char text[64];
    unsigned long len = 0;
    unsigned i;
    unsigned head = w_len(W_PENDING_HEAD);
    DWORD pid = 0;

    if (w_read_whole(path, (unsigned char *)text, sizeof text - 1, &len) !=
        S9X_OK) {
        return 0;
    }
    text[len] = '\0';
    for (i = 0; i < head; i++) {
        if (text[i] != W_PENDING_HEAD[i]) {
            return 0;
        }
    }
    for (i = head; i < head + 8; i++) {
        char c = text[i];

        if (c >= '0' && c <= '9') {
            pid = (pid << 4) | (DWORD)(c - '0');
        } else if (c >= 'A' && c <= 'F') {
            pid = (pid << 4) | (DWORD)(c - 'A' + 10);
        } else {
            return 0;
        }
    }
    return text[head + 8] == '\r' ? pid : 0;
}

/* The marker of serial's helper: pid 0 before it starts. */
static void w_marker_text(char *out, unsigned size, DWORD pid)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned i;
    unsigned m;

    w_copy(out, size, W_PENDING_HEAD);
    m = w_len(out);
    for (i = 0; i < 8; i++) {
        out[m + i] = digits[(pid >> (28 - 4 * i)) & 15UL];
    }
    out[m + 8] = '\0';
    w_cat(out, size, "\r\n");
}

/* 1 when t, a file's time, is before Windows started: nothing that ran
   then runs now, whatever has its process id. The margin takes in the
   two seconds of a FAT time and the start itself; inside it the answer
   is 0, which only makes a run wait. */
static int w_before_start(const FILETIME *t)
{
    SYSTEMTIME clock;
    FILETIME now;
    DWORD ms = GetTickCount();
    DWORD lo;
    DWORD hi;
    DWORD part;

    /* In two calls: NT 3.1 and 3.5 do not export
       GetSystemTimeAsFileTime. */
    GetSystemTime(&clock);
    if (!SystemTimeToFileTime(&clock, &now)) {
        return 0;
    }
    /* now - (ms + 10000) * 10000 in 100 ns units, in two halves (no C
       runtime for a 64-bit product). */
    if (ms > 0xFFFFFFFFUL - 10000UL) {
        return 0;
    }
    ms += 10000UL;
    lo = (ms & 0xFFFFUL) * 10000UL;
    part = (ms >> 16) * 10000UL;
    hi = part >> 16;
    part <<= 16;
    lo += part;
    if (lo < part) {
        hi++;
    }
    if (now.dwLowDateTime < lo) {
        hi++;
    }
    now.dwLowDateTime -= lo;
    if (now.dwHighDateTime < hi) {
        return 0;
    }
    now.dwHighDateTime -= hi;
    return t->dwHighDateTime < now.dwHighDateTime ||
           (t->dwHighDateTime == now.dwHighDateTime &&
            t->dwLowDateTime < now.dwLowDateTime);
}

/* A job's files once its helper is known to have ended: what its result
   file said goes to the log, then the files go, the marker last. */
static void w_job_finished(const char *folder, unsigned serial)
{
    char res[S9X_PATH];
    char job[S9X_PATH];
    char pnd[S9X_PATH];
    char text[512];

    if (!w_job_file(res, sizeof res, folder, serial, "RES") ||
        !w_job_file(job, sizeof job, folder, serial, "JOB") ||
        !w_job_file(pnd, sizeof pnd, folder, serial, "PND")) {
        return;
    }
    w_note("helper: an earlier job's helper has ended: ", pnd);
    if (w_read_result(res, text, sizeof text) == S9X_OK && w_ended(text)) {
        w_note("helper: its result ended: ", text);
    } else {
        w_note("helper: it left no complete result: ", res);
    }
    w_gone(res);
    w_gone(job);
    w_gone(pnd);
}

/* 1 when a job some run left outstanding may still run: its marker is of
   this start of Windows and its process is running, or it names none (a
   run stopped as it started the helper). Ended ones are cleared. */
static int w_earlier_job_running(void)
{
    char folder[S9X_PATH];
    char pattern[S9X_PATH];
    char pnd[S9X_PATH];
    unsigned found[16];
    int before[16];
    unsigned n = 0;
    unsigned i;
    int running = 0;
    WIN32_FIND_DATAA f;
    HANDLE find;

    if (!w_helper_folder(folder, sizeof folder) ||
        !w_join(pattern, sizeof pattern, folder, W_JOB_STEM "????.PND")) {
        return 0;
    }
    find = FindFirstFileA(pattern, &f);
    if (find == INVALID_HANDLE_VALUE) {
        /* A folder that cannot be looked at says nothing about a job. */
        DWORD e = GetLastError();

        return e != ERROR_FILE_NOT_FOUND && e != ERROR_NO_MORE_FILES &&
               e != ERROR_PATH_NOT_FOUND;
    }
    /* Names first, then the files: nothing is deleted under the search. */
    do {
        unsigned v = 0;
        int ok = 1;

        for (i = 4; i < 8; i++) {
            char c = w_upper(f.cFileName[i]);

            if (c >= '0' && c <= '9') {
                v = (v << 4) | (unsigned)(c - '0');
            } else if (c >= 'A' && c <= 'F') {
                v = (v << 4) | (unsigned)(c - 'A' + 10);
            } else {
                ok = 0;
            }
        }
        if (ok && n < sizeof found / sizeof found[0]) {
            /* An empty one was deleted when its helper had ended, and is
               back after a power cut (w_gone). */
            before[n] = (f.nFileSizeLow == 0 && f.nFileSizeHigh == 0) ||
                        w_before_start(&f.ftLastWriteTime);
            found[n++] = v;
        } else if (ok) {
            running = 1; /* more than this table follows: wait for them */
        }
    } while (FindNextFileA(find, &f));
    if (GetLastError() != ERROR_NO_MORE_FILES) {
        running = 1; /* the rest was not seen: one may be a live job's */
    }
    FindClose(find);
    for (i = 0; i < n; i++) {
        DWORD pid;

        if (!w_job_file(pnd, sizeof pnd, folder, found[i], "PND")) {
            continue;
        }
        pid = w_marker_pid(pnd);
        if (!before[i] && (pid == 0 || w_process_running(pid))) {
            w_note("helper: an earlier job's helper is still running: ", pnd);
            running = 1;
        } else {
            w_job_finished(folder, found[i]);
        }
    }
    return running;
}

/* A helper not known to have ended may still be inside SETUPX, whatever
   it wrote: nothing more changes (w_frozen), and its job file and marker
   stay for the run that finds it ended. */
static int w_outstanding(HANDLE process, const char *marker, char *result)
{
    w.outstanding = 1;
    w.outstanding_process = process;
    w_note("helper: outstanding: ", marker);
    w_note(S9X_TEXT_HELPER_PENDING, "");
    result[0] = '\0';
    return S9X_PENDING;
}

static DWORD w_end_grace = W_END_GRACE_MS;

static int w_helper(void *ctx, const char *helper_dir, const char *job,
                    char *result, unsigned size)
{
    char folder[S9X_PATH];
    char job_path[S9X_PATH];
    char res_path[S9X_PATH];
    char pnd_path[S9X_PATH];
    char exe[S9X_PATH];
    char exe_short[S9X_PATH];
    char cmd[2 * S9X_PATH];
    char tail[W_TAIL_MAX + 2];
    char marker[32];
    char *text;
    int r;
    DWORD n;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD start;
    DWORD end_seen = 0;
    int said = 0;
    int ended = 0;
    DWORD wait = WAIT_TIMEOUT;
    unsigned char *zero;
    unsigned serial;
    unsigned tries;

    (void)ctx;
    if (size == 0) {
        return S9X_SMALL;
    }
    result[0] = '\0';
    /* One job at a time: none starts beside a helper that may still run. */
    if (w.outstanding) {
        w_note("helper: not started; an earlier job is outstanding", "");
        return S9X_PENDING;
    }
    if (w_earlier_job_running()) {
        return S9X_PENDING;
    }
    /* A path with blanks would split the command line: the helper is
       named by its 8.3 form. */
    if (!w_join(exe, sizeof exe, helper_dir, W_HELPER_NAME) ||
        w_attributes(exe) == W_NONE) {
        w_note("helper: not found: ", exe);
        return S9X_FAIL;
    }
    n = w_get_short(exe, exe_short, sizeof exe_short);
    if (n == 0 || n >= sizeof exe_short) {
        w_copy(exe_short, sizeof exe_short, exe);
    }
    if (!w_helper_folder(folder, sizeof folder) ||
        !w_job_file(job_path, sizeof job_path, folder, 0, "JOB") ||
        w_len(job_path) > W_JOBPATH_MAX || !w_short_ok(job_path)) {
        w_note("helper: no folder for its job file: ", folder);
        return S9X_FAIL;
    }
    /* The job's serial: the first from a start that differs from run to
       run whose three names are all free, claimed by creating the job
       file exclusively. */
    serial = (unsigned)(GetTickCount() & 0xFFFFUL);
    for (tries = 0; tries < 0x10000U; tries++, serial = (serial + 1U) & 0xFFFFU) {
        if (!w_job_file(job_path, sizeof job_path, folder, serial, "JOB") ||
            !w_job_file(res_path, sizeof res_path, folder, serial, "RES") ||
            !w_job_file(pnd_path, sizeof pnd_path, folder, serial, "PND")) {
            return S9X_FAIL;
        }
        if (w_attributes(res_path) != W_NONE || w_attributes(pnd_path) != W_NONE ||
            w_attributes(job_path) != W_NONE) {
            continue;
        }
        tail[0] = '\0';
        /* The first word is the build id the helper checks against its
           own (s9xbuild.h); a display version would be refused. */
        if (w_len(S9X_BUILD_ID) + 1 + w_len(job_path) > W_TAIL_MAX ||
            !w_cat(tail, sizeof tail, S9X_BUILD_ID) ||
            !w_cat(tail, sizeof tail, " ") || !w_cat(tail, sizeof tail, job_path)) {
            w_note("helper: the command tail is too long: ", job_path);
            return S9X_FAIL;
        }
        text = w_job_text(job, res_path);
        if (text == NULL) {
            w_note("helper: the job has no RESULT line", "");
            return S9X_FAIL;
        }
        r = w_write_new(job_path, text, w_len(text));
        HeapFree(GetProcessHeap(), 0, text);
        if (r == S9X_EXISTS) {
            continue;
        }
        if (r != S9X_OK) {
            w_note("helper: the job file cannot be written: ", job_path);
            return S9X_FAIL;
        }
        break;
    }
    if (tries == 0x10000U) {
        w_note("helper: no free job name in ", folder);
        return S9X_FAIL;
    }
    cmd[0] = '\0';
    if (!w_cat(cmd, sizeof cmd, exe_short) || !w_cat(cmd, sizeof cmd, " ") ||
        !w_cat(cmd, sizeof cmd, tail)) {
        w_gone(job_path);
        return S9X_FAIL;
    }
    /* The marker is there before the helper can run, so no later run
       misses it; with none, the helper does not start. */
    w_marker_text(marker, sizeof marker, 0);
    if (w_write_new(pnd_path, marker, w_len(marker)) != S9X_OK) {
        w_note("helper: its marker cannot be written: ", pnd_path);
        w_gone(job_path);
        return S9X_FAIL;
    }
    w_note("helper: ", cmd);
    zero = (unsigned char *)&si;
    for (n = 0; n < sizeof si; n++) {
        zero[n] = 0;
    }
    si.cb = sizeof si;
    zero = (unsigned char *)&pi;
    for (n = 0; n < sizeof pi; n++) {
        zero[n] = 0;
    }
    /* A Win16 program started from Win32 on Windows 9x gives a process
       handle that is signalled when it ends, as rdc-usb-windows' 98 SE and
       ME installer waits for its helper. */
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si,
                        &pi)) {
        w_gone(job_path);
        w_gone(pnd_path);
        w_note("helper: it did not start: ", cmd);
        return S9X_FAIL;
    }
    CloseHandle(pi.hThread);
    /* Now it names the running helper. If that fails the first marker
       stands: a later run waits for a restart instead. Written over the
       same length in place: an empty marker is one whose helper ended. */
    w_marker_text(marker, sizeof marker, pi.dwProcessId);
    if (w_file_patch(NULL, pnd_path, marker, w_len(marker)) != S9X_OK) {
        w_note("helper: its marker does not name it: ", pnd_path);
    }
    start = GetTickCount();
    for (;;) {
        wait = WaitForSingleObject(pi.hProcess, w_box != NULL ? 100 : 1000);
        if (wait != WAIT_TIMEOUT) {
            break;
        }
        if (w_box != NULL) {
            w_box_pump();
        }
        if (w_read_result(res_path, result, size) == S9X_OK &&
            w_ended(result)) {
            if (!ended) {
                ended = 1;
                end_seen = GetTickCount();
                w_box_close();
            } else if (GetTickCount() - end_seen > w_end_grace) {
                w_note("helper: its END line has stood for 60 s and it "
                       "has not ended", "");
                return w_outstanding(pi.hProcess, pnd_path, result);
            }
        }
        /* Windows' own wizard for another new device holds the install. Setup
           has no window of its own here, so somebody at an attended run is told
           with a box. */
        if (!ended && !said && GetTickCount() - start > 60000UL) {
            said = 1;
            w_say(W_WIZARD);
            if (w.helper_cap_ms == 0) {
                w_box_open();
            }
        }
        /* Record 0011 section 3.1: an unattended run cannot answer a
           Windows dialog the helper is waiting on, so it stops waiting.
           The helper may still be inside SETUPX: the job is unresolved,
           nothing more changes (w_frozen), and its files and marker
           stay for the run that finds it ended. */
        if (!ended && w.helper_cap_ms != 0 &&
            GetTickCount() - start > w.helper_cap_ms) {
            w_note("helper: the unattended wait ran out", "");
            return w_outstanding(pi.hProcess, pnd_path, result);
        }
    }
    w_box_close();
    /* Only a handle that was signalled says the helper has ended. */
    if (wait != WAIT_OBJECT_0) {
        w_note("helper: the wait for it failed", "");
        return w_outstanding(pi.hProcess, pnd_path, result);
    }
    CloseHandle(pi.hProcess);
    r = w_read_result(res_path, result, size);
    w_gone(job_path);
    if (r == S9X_OK || r == S9X_SMALL) {
        w_gone(res_path);
    } else {
        w_note("helper: it wrote no result file: ", res_path);
    }
    w_gone(pnd_path);
    if (r != S9X_OK && r != S9X_SMALL) {
        return S9X_FAIL;
    }
    if (r == S9X_SMALL) {
        w_note("helper: its result is larger than the engine's buffer", "");
        result[0] = '\0';
    }
    return r;
}

/* ---- the lock and short paths ---- */

/* The lock is a file this process holds open without sharing, so a
   running Setup is told apart from a lock file one that stopped left
   (the handle went with its process). */
static int w_lock(void *ctx, const char *path, int take)
{
    HANDLE h;
    DWORD e;

    (void)ctx;
    if (!take) {
        if (w.outstanding) {
            /* The file stays, held by nobody: the run that finds the
               helper ended takes it over. */
            if (w.lock_file != INVALID_HANDLE_VALUE) {
                CloseHandle(w.lock_file);
                w.lock_file = INVALID_HANDLE_VALUE;
            }
            w_note("lock: kept while a helper job is outstanding: ", path);
            return S9X_PENDING;
        }
        if (w.lock_file == INVALID_HANDLE_VALUE) {
            return S9X_ABSENT;
        }
        CloseHandle(w.lock_file);
        w.lock_file = INVALID_HANDLE_VALUE;
        return w_gone(path) ? S9X_OK : w_file_error(GetLastError());
    }
    if (w.outstanding) {
        return S9X_PENDING;
    }
    if (w.lock_file != INVALID_HANDLE_VALUE) {
        return S9X_EXISTS;
    }
    /* A Setup with another folder has another lock file: the name of an
       event tells of it, and stays until the end of this process. */
    if (w.one_setup == NULL) {
        w.one_setup = CreateEventA(NULL, TRUE, FALSE, "RDCWinHidSetup");
        e = GetLastError();
        if (w.one_setup == NULL) {
            return w_file_error(e);
        }
        if (e == ERROR_ALREADY_EXISTS) {
            CloseHandle(w.one_setup);
            w.one_setup = NULL;
            return S9X_EXISTS;
        }
    }
    w_writable(path);
    h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        e = GetLastError();
        return w_in_use(path, e) ? S9X_EXISTS : w_file_error(e);
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        w_note("lock: taken over from a Setup that stopped: ", path);
    }
    /* Under the lock: a run that let go of it a moment ago may have left a
       helper running since any earlier look. */
    if (w_earlier_job_running()) {
        CloseHandle(h);
        return S9X_PENDING;
    }
    w.lock_file = h;
    w_copy(w.lock_path, sizeof w.lock_path, path);
    return S9X_OK;
}

static void w_log_path(void *ctx, char *path, unsigned size)
{
    (void)ctx;
    s9x_win_log_state(path, size);
}

static void w_at_folder(void *ctx, const char *path)
{
    (void)ctx;
    w_copy(w.folder, sizeof w.folder, path);
}

/* INT 21h AX=71AAh, BH=2: the drive is a folder of another (SUBST). */
static int w_subst(char letter)
{
    struct { DWORD ebx, edx, ecx, eax, edi, esi, flags; } r;
    char target[S9X_PATH];
    DWORD got;
    HANDLE vwin32 = CreateFileA("\\\\.\\VWIN32", 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    int is;

    if (vwin32 == INVALID_HANDLE_VALUE) {
        return 0;
    }
    r.edi = r.esi = r.ecx = 0;
    r.ebx = 0x200 | (DWORD)(w_upper(letter) - 'A' + 1);
    r.edx = (DWORD)target;
    r.eax = 0x71aa;
    r.flags = 1;
    is = DeviceIoControl(vwin32, 1, &r, sizeof r, &r, sizeof r, &got, NULL) &&
         !(r.flags & 1) && (r.eax & 0xffffUL) != 0x7100;
    CloseHandle(vwin32);
    return is;
}

/* What is in the folder. Setup's own two folders are looked into: a power cut
   can bring them back with what was in them, emptied. */
static int w_look_files(const char *path, int inner)
{
    char next[S9X_PATH];
    WIN32_FIND_DATAA found;
    HANDLE find;
    DWORD error;
    int says = S9X_LOOK_EMPTY;

    if (!w_join(next, sizeof next, path, "*.*")) {
        return S9X_LOOK_FAIL;
    }
    find = FindFirstFileA(next, &found);
    if (find == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_FILE_NOT_FOUND ? S9X_LOOK_EMPTY : S9X_LOOK_FAIL;
    }
    do {
        const char *name = found.cFileName;
        if ((name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'))) ||
            (!inner && s9x_ieq(name, S9X_LOCK))) {
            continue;
        }
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            says = found.nFileSizeLow || found.nFileSizeHigh ? S9X_LOOK_HELD : S9X_LOOK_EMPTIED;
        } else if (!inner && (s9x_ieq(name, "PKG") || s9x_ieq(name, "SAVE"))) {
            says = w_join(next, sizeof next, path, name) ? w_look_files(next, 1) : S9X_LOOK_FAIL;
            if (says == S9X_LOOK_EMPTY) {
                says = S9X_LOOK_EMPTIED;
            }
        } else {
            says = S9X_LOOK_HELD;
        }
    } while ((says == S9X_LOOK_EMPTY || says == S9X_LOOK_EMPTIED) && FindNextFileA(find, &found));
    error = says == S9X_LOOK_EMPTY || says == S9X_LOOK_EMPTIED ? GetLastError() : ERROR_NO_MORE_FILES;
    FindClose(find);
    return error == ERROR_NO_MORE_FILES ? says : S9X_LOOK_FAIL;
}

static int w_look_folder(void *ctx, const char *path, unsigned long *longest)
{
    char root[4];
    DWORD attributes, parts = 0, error;
    UINT mode;
    int known;

    (void)ctx;
    root[0] = path[0];
    root[1] = ':';
    root[2] = '\\';
    root[3] = '\0';
    if (GetDriveTypeA(root) != DRIVE_FIXED || w_subst(path[0])) {
        return S9X_LOOK_NO_DISK;
    }
    /* No box for a disk that is not ready. */
    mode = SetErrorMode(SEM_FAILCRITICALERRORS);
    known = GetVolumeInformationA(root, NULL, 0, NULL, &parts, NULL, NULL, 0);
    SetErrorMode(mode);
    if (!known) {
        return S9X_LOOK_FAIL;
    }
    *longest = parts;
    attributes = GetFileAttributesA(path);
    if (attributes == W_NONE) {
        error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? S9X_LOOK_NONE : S9X_LOOK_FAIL;
    }
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return S9X_LOOK_HELD;
    }
    return w_look_files(path, 0);
}

static int w_short_path(void *ctx, const char *path, char *out, unsigned size)
{
    DWORD n;
    unsigned i;

    (void)ctx;
    if (size == 0) {
        return S9X_SMALL;
    }
    out[0] = '\0';
    if (w_attributes(path) == W_NONE) {
        return S9X_ABSENT;
    }
    n = w_get_short(path, out, size);
    if (n == 0) {
        out[0] = '\0';
        return S9X_FAIL;
    }
    if (n >= size) {
        out[0] = '\0';
        return S9X_SMALL;
    }
    /* The helper compares no case; the short form is upper case anyway
       on FAT, and a long-name-free volume may give the name as typed. */
    for (i = 0; out[i] != '\0'; i++) {
        out[i] = w_upper(out[i]);
    }
    return S9X_OK;
}

/* ---- the Start menu and the driver ---- */

/* OLE32 and SHELL32 are loaded when a Start menu item is made, never
   imported: an image importing them would not start on NT 3.1, whose
   loader must start it so that Setup names the right folder
   (check-imports9x.py), and a missing name fails one item, not Setup.
   The names are those Windows 95 retail exports (s9x-imports.allow, its
   run-time rows). The GUIDs are written here: no uuid library is linked. */
typedef HRESULT (WINAPI *w_co_init_fn)(LPVOID);
typedef void (WINAPI *w_co_uninit_fn)(void);
typedef HRESULT (WINAPI *w_co_create_fn)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
typedef HRESULT (WINAPI *w_sh_folder_fn)(HWND, int, LPITEMIDLIST *);
typedef BOOL (WINAPI *w_sh_path_fn)(LPCITEMIDLIST, LPSTR);
typedef HRESULT (WINAPI *w_sh_malloc_fn)(LPMALLOC *);

static const GUID w_clsid_shell_link =
    { 0x00021401UL, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID w_iid_shell_link_a =
    { 0x000214EEUL, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID w_iid_persist_file =
    { 0x0000010BUL, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

#define W_SHELL_FOLDERS \
    "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders"

/* The Shell Folders value Explorer writes for the user, when the shell's
   own call gives no path. */
static int w_programs_from_registry(const char *value, char *out, unsigned size)
{
    HKEY h;
    DWORD type = 0;
    DWORD n = size;
    LONG e;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, W_SHELL_FOLDERS, 0, KEY_READ, &h) !=
        ERROR_SUCCESS) {
        return S9X_ABSENT;
    }
    e = RegQueryValueExA(h, value, NULL, &type, (LPBYTE)out, &n);
    RegCloseKey(h);
    if (e != ERROR_SUCCESS || type != REG_SZ || n == 0 || n > size ||
        out[n - 1] != '\0' || out[0] == '\0') {
        if (size != 0) {
            out[0] = '\0';
        }
        return e == ERROR_MORE_DATA ? S9X_SMALL : S9X_ABSENT;
    }
    return w_is_dir(out) ? S9X_OK : S9X_ABSENT;
}

/* A folder of the Start menu: its shell number, and the name it has
   under Shell Folders. */
static int w_menu_dir(int which, const char *value, char *out, unsigned size)
{
    HMODULE shell;
    char path[MAX_PATH];
    int r = S9X_ABSENT;

    shell = LoadLibraryA("SHELL32.DLL");
    if (shell != NULL) {
        w_sh_folder_fn folder =
            (w_sh_folder_fn)GetProcAddress(shell, "SHGetSpecialFolderLocation");
        w_sh_path_fn to_path =
            (w_sh_path_fn)GetProcAddress(shell, "SHGetPathFromIDListA");
        w_sh_malloc_fn get_malloc =
            (w_sh_malloc_fn)GetProcAddress(shell, "SHGetMalloc");
        LPITEMIDLIST pidl = NULL;
        LPMALLOC m = NULL;

        if (folder != NULL && to_path != NULL && get_malloc != NULL &&
            SUCCEEDED(folder(NULL, which, &pidl)) && pidl != NULL) {
            path[0] = '\0';
            if (to_path(pidl, path) && path[0] != '\0' && w_is_dir(path)) {
                r = w_copy(out, size, path) ? S9X_OK : S9X_SMALL;
            }
            /* The shell's own allocator frees what it gave. */
            if (SUCCEEDED(get_malloc(&m)) && m != NULL) {
                m->lpVtbl->Free(m, pidl);
                m->lpVtbl->Release(m);
            }
        }
        FreeLibrary(shell);
    }
    if (r == S9X_ABSENT) {
        r = w_programs_from_registry(value, out, size);
    }
    if (r != S9X_OK) {
        w_note("Start menu: no folder ", value);
    }
    return r;
}

static int w_programs_dir(void *ctx, char *out, unsigned size)
{
    (void)ctx;
    return w_menu_dir(CSIDL_PROGRAMS, "Programs", out, size);
}

static int w_startup_dir(void *ctx, char *out, unsigned size)
{
    (void)ctx;
    return w_menu_dir(CSIDL_STARTUP, "Startup", out, size);
}

/* IShellLink and IPersistFile, as Windows 95 documents a shell link. */
static int w_shortcut_create(void *ctx, const char *link, const char *target,
                             const char *args, const char *workdir,
                             const char *desc)
{
    HMODULE ole;
    w_co_init_fn init;
    w_co_uninit_fn uninit;
    w_co_create_fn create;
    IShellLinkA *sl = NULL;
    IPersistFile *pf = NULL;
    WCHAR wide[S9X_PATH];
    int r = S9X_FAIL;

    (void)ctx;
    if (w_frozen()) {
        return S9X_FAIL;
    }
    ole = LoadLibraryA("OLE32.DLL");
    if (ole == NULL) {
        w_note("Start menu: OLE32.DLL did not load for ", link);
        return S9X_FAIL;
    }
    init = (w_co_init_fn)GetProcAddress(ole, "CoInitialize");
    uninit = (w_co_uninit_fn)GetProcAddress(ole, "CoUninitialize");
    create = (w_co_create_fn)GetProcAddress(ole, "CoCreateInstance");
    if (init != NULL && uninit != NULL && create != NULL &&
        SUCCEEDED(init(NULL))) {
        if (SUCCEEDED(create(&w_clsid_shell_link, NULL, CLSCTX_INPROC_SERVER,
                             &w_iid_shell_link_a, (LPVOID *)&sl)) &&
            sl != NULL) {
            if (SUCCEEDED(sl->lpVtbl->SetPath(sl, target)) &&
                SUCCEEDED(sl->lpVtbl->SetArguments(sl, args)) &&
                SUCCEEDED(sl->lpVtbl->SetWorkingDirectory(sl, workdir)) &&
                SUCCEEDED(sl->lpVtbl->SetDescription(sl, desc)) &&
                SUCCEEDED(sl->lpVtbl->QueryInterface(sl, &w_iid_persist_file,
                                                     (LPVOID *)&pf)) &&
                pf != NULL) {
                if (MultiByteToWideChar(CP_ACP, 0, link, -1, wide,
                                        S9X_PATH) > 0 &&
                    SUCCEEDED(pf->lpVtbl->Save(pf, wide, TRUE))) {
                    r = S9X_OK;
                }
                pf->lpVtbl->Release(pf);
            }
            sl->lpVtbl->Release(sl);
        }
        uninit();
    }
    FreeLibrary(ole);
    if (r != S9X_OK) {
        w_note("Start menu: the shell link was not saved: ", link);
    }
    return r;
}

/* The running RDCHID.VXD by its name, as RDCHCF32 opens it; the engine
   asks only after a restart (s9xsys.h: the open loads a VxD not running). */
static int w_driver_devices(void *ctx, unsigned char *buf, unsigned long cap,
                            unsigned long *len)
{
    HANDLE h;
    DWORD got = 0;
    BOOL ok;

    (void)ctx;
    *len = 0;
    h = CreateFileA("\\\\.\\RDCHID", 0, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return S9X_ABSENT;
    }
    ok = DeviceIoControl(h, RDCHCTL_LIST_DEVICES, NULL, 0, buf, cap, &got,
                         NULL);
    CloseHandle(h);
    if (!ok || got > cap) {
        return S9X_ABSENT;
    }
    *len = got;
    return S9X_OK;
}

static void w_wait_ms(void *ctx, unsigned long ms)
{
    (void)ctx;
    Sleep(ms);
}

/* The HID class stand-in's table of HID game pads (record 0037, section 8).
   Windows 95 routes no program to a driver WINWDM.386 hosts but through its
   gateway on \\.\WDMKIT (rdc-winwdm record 0029): WK_GATE_OPEN with the
   driver's link name, the driver's own control, WK_GATE_CLOSE. */
#define W_GATE_OPEN  0x83372804UL
#define W_GATE_CLOSE 0x83372808UL

static int w_hid_pads(void *ctx)
{
    static const struct { DWORD access; char name[13]; } open = { 0, "RdcuHidClass" };
    static XU8 bytes[XP_HID_TABLE_MAX];
    XP_HID_PAD pads[XP_HID_PADS];
    HANDLE h;
    DWORD got = 0, none = 0;
    unsigned i;
    int rc = -1;

    (void)ctx;
    h = CreateFileA("\\\\.\\WDMKIT", 0, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    if (DeviceIoControl(h, W_GATE_OPEN, (void *)&open, sizeof open, NULL, 0, &none, NULL)) {
        /* The gateway takes an output buffer only the program has written. */
        for (i = 0; i < sizeof bytes; i++) {
            bytes[i] = 0;
        }
        if (DeviceIoControl(h, IOCTL_RDCUHC_PADS, NULL, 0, bytes, sizeof bytes, &got, NULL) &&
            got <= sizeof bytes && XpHidRead(bytes, got, pads)) {
            rc = 0;
            for (i = 0; i < XP_HID_PADS; i++) {
                if (pads[i].Present) {
                    rc = 1;
                }
            }
        }
        DeviceIoControl(h, W_GATE_CLOSE, NULL, 0, NULL, 0, &none, NULL);
    }
    CloseHandle(h);
    return rc;
}

/* The status program's window class and title (rdchmon.c). WM_CLOSE is the
   stop it honours (rdchmonstop.h). */
#define W_MON_WINDOW "RdcHidMon"

static int w_stop_status(void *ctx)
{
    HWND window = FindWindowA(W_MON_WINDOW, W_MON_WINDOW);
    DWORD pid = 0, state = WAIT_TIMEOUT;
    HANDLE process;

    (void)ctx;
    if (!window) return 0;
    GetWindowThreadProcessId(window, &pid);
    process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process) return 0;
    if (PostMessageA(window, WM_CLOSE, 0, 0))
        state = WaitForSingleObject(process, RDCHMON_CLOSE_MS + RDCHMON_RELEASE_MS);
    CloseHandle(process);
    return state == WAIT_OBJECT_0;
}

/* ---- the table ---- */

void s9x_win_table(struct s9x_sys *sys, const char *sysdrive,
                   const char *log_path, int logging,
                   unsigned long helper_cap_ms)
{
    w_copy(w.sysdrive, sizeof w.sysdrive, sysdrive);
    w.log_explicit = log_path != NULL && log_path[0] != '\0';
    if (!w.log_explicit || !w_copy(w.log_given, sizeof w.log_given, log_path)) {
        w.log_given[0] = '\0';
    }
    w.logging = logging;
    w.log_state = S9X_LOG_NONE;
    w.log_path[0] = '\0';
    w.log_file = INVALID_HANDLE_VALUE;
    w.helper_cap_ms = helper_cap_ms;
    w.outstanding = 0;
    w.frozen_noted = 0;
    w.outstanding_process = NULL;
    w.lock_file = INVALID_HANDLE_VALUE;
    w.lock_path[0] = w.folder[0] = '\0';

    sys->ctx = &w;
    sys->reg_subkey = w_reg_subkey;
    sys->reg_value_at = w_reg_value_at;
    sys->reg_get = w_reg_get;
    sys->reg_set = w_reg_set;
    sys->reg_delete_value = w_reg_delete_value;
    sys->reg_delete_tree = w_reg_delete_tree;
    sys->file_size = w_file_size;
    sys->file_read = w_file_read;
    sys->file_write = w_file_write;
    sys->file_copy = w_file_copy;
    sys->file_rename = w_file_rename;
    sys->file_delete = w_file_delete;
    sys->file_create_new = w_file_create_new;
    sys->file_version = w_file_version;
    sys->make_dir = w_make_dir;
    sys->helper = w_helper;
    sys->alloc = w_alloc;
    sys->release = w_release;
    sys->log = w_log;
    sys->host_info = w_host_info;
    sys->ticks = w_ticks;
    sys->start_mark = w_start_mark;
    sys->lead_byte = w_lead_byte;
    sys->reg_create_key = w_reg_create_key;
    sys->dir_entry = w_dir_entry;
    sys->remove_dir = w_remove_dir;
    sys->programs_dir = w_programs_dir;
    sys->startup_dir = w_startup_dir;
    sys->shortcut_create = w_shortcut_create;
    sys->driver_devices = w_driver_devices;
    sys->wait_ms = w_wait_ms;
    sys->stop_status = w_stop_status;
    sys->short_path = w_short_path;
    sys->lock = w_lock;
    sys->file_patch = w_file_patch;
    sys->reg_flush = w_reg_flush;
    sys->disk_flush = w_disk_flush;
    sys->hid_pads = w_hid_pads;
    sys->look_folder = w_look_folder;
    sys->log_path = w_log_path;
    sys->at_folder = w_at_folder;
}

int s9x_win_log_state(char *path, unsigned size)
{
    if (size != 0) {
        if (w.log_state == S9X_LOG_OPEN || w.log_state == S9X_LOG_FALLBACK) {
            w_copy(path, size, w.log_path);
        } else {
            path[0] = '\0';
        }
    }
    return w.log_state;
}

void s9x_win_close(void)
{
    if (w.log_file != INVALID_HANDLE_VALUE) {
        CloseHandle(w.log_file);
        w.log_file = INVALID_HANDLE_VALUE;
    }
}
