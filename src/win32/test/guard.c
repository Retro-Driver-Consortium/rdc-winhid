/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Linked into every Win32 test program (guard.py): what could change the PC a
 * test runs on, or show a dialog there, ends the program with 99; the registry
 * is empty, a driver is not there, a pipe only when the test made it, and a
 * file outside the folder the test starts in cannot be written. Its windows
 * are on a desktop of their own that nobody sees, and its mutexes have names
 * of their own. A function is asked for by name only when guard-allow.txt has
 * it. This is against accidents: a hard link, a handle from the program that
 * started the test or a picture drawn on the screen itself get past it.
 * guard.py makes guard-names.inc from the import libraries: a stand-in for
 * each function whose name begins as one of its list. */
#include <windows.h>

const char guard_mark[] = "RDC test guard 1";

typedef FARPROC (WINAPI *proc_fn)(HMODULE, LPCSTR);
static HMODULE kernel;
static char root[MAX_PATH];
static int same(const char *a, const char *b, unsigned n)
{
    unsigned i;

    for (i = 0; i < n; ++i)
        if ((a[i] | 32) != (b[i] | 32)) return 0;
    return 1;
}

static void put(const char *text)
{
    DWORD wrote;

    WriteFile(GetStdHandle(STD_ERROR_HANDLE), text, (DWORD)lstrlenA(text), &wrote, NULL);
}

static void stop(const char *name)
{
    put("TEST GUARD: a test called ");
    put(name);
    put("\r\n");
    ExitProcess(99);
}

/* The entry of KERNEL32 itself, past the stand-ins of this file. */
static FARPROC real(const char *name)
{
    BYTE *base;
    IMAGE_EXPORT_DIRECTORY *e;
    IMAGE_DATA_DIRECTORY *d;
    DWORD *names, *entries, at, i;
    WORD *order;

    if (!kernel) kernel = GetModuleHandleA("KERNEL32.DLL");
    base = (BYTE *)kernel;
    d = &((IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew))->OptionalHeader.DataDirectory[0];
    e = (IMAGE_EXPORT_DIRECTORY *)(base + d->VirtualAddress);
    names = (DWORD *)(base + (DWORD)e->AddressOfNames);
    entries = (DWORD *)(base + (DWORD)e->AddressOfFunctions);
    order = (WORD *)(base + (DWORD)e->AddressOfNameOrdinals);
    for (i = 0; i < e->NumberOfNames; ++i) {
        if (lstrcmpA((char *)base + names[i], name)) continue;
        at = entries[order[i]];
        if (at < d->VirtualAddress || at >= d->VirtualAddress + d->Size) return (FARPROC)(base + at);
        break;
    }
    stop(name);
    return NULL;
}

/* 1: below the folder the test started in, or no file at all. A link to
 * another folder on the way there counts as outside. */
static int ours(const char *path)
{
    char full[MAX_PATH], *part, kept;
    DWORD what;
    unsigned i, n;

    if (!lstrcmpiA(path, "NUL") || !lstrcmpiA(path, "CONOUT$") || !lstrcmpiA(path, "CON")) return 1;
    if (!root[0] && !GetCurrentDirectoryA(MAX_PATH, root)) stop("GetCurrentDirectoryA");
    n = GetFullPathNameA(path, MAX_PATH, full, &part);
    if (!n || n >= MAX_PATH || full[1] != ':') return 0;
    n = (unsigned)lstrlenA(root);
    if (n < 4 || !same(full, root, n) || full[n] != '\\') return 0;
    for (i = n + 1; ; ++i) {
        if (full[i] && full[i] != '\\') continue;
        kept = full[i];
        full[i] = 0;
        what = GetFileAttributesA(full);
        if (what != 0xffffffffUL && what & 0x400) return 0;     /* FILE_ATTRIBUTE_REPARSE_POINT */
        full[i] = kept;
        if (!kept) return 1;
    }
}

static int refused(const char *path)
{
    if (ours(path)) return 0;
    put("test guard: not written: ");
    put(path);
    put("\r\n");
    SetLastError(ERROR_PATH_NOT_FOUND);
    return 1;
}

typedef void (*stand_in)(void);
struct named { const char *name; stand_in in; };
#define STOP(name) static void stop_##name(void) { stop(#name); }
#include "guard-names.inc"

/* ---- the registry: nothing in it ---- */
static LONG WINAPI open_a(HKEY k, LPCSTR p, DWORD o, REGSAM a, PHKEY out)
{ (void)k; (void)p; (void)o; (void)a; if (out) *out = NULL; return ERROR_FILE_NOT_FOUND; }
static LONG WINAPI open_w(HKEY k, LPCWSTR p, DWORD o, REGSAM a, PHKEY out)
{ (void)k; (void)p; (void)o; (void)a; if (out) *out = NULL; return ERROR_FILE_NOT_FOUND; }
static LONG WINAPI query_a(HKEY k, LPCSTR n, LPDWORD r, LPDWORD t, LPBYTE d, LPDWORD s)
{ (void)k; (void)n; (void)r; (void)t; (void)d; (void)s; return ERROR_FILE_NOT_FOUND; }
static LONG WINAPI query_w(HKEY k, LPCWSTR n, LPDWORD r, LPDWORD t, LPBYTE d, LPDWORD s)
{ (void)k; (void)n; (void)r; (void)t; (void)d; (void)s; return ERROR_FILE_NOT_FOUND; }
static LONG WINAPI enum_key(HKEY k, DWORD i, LPSTR n, LPDWORD s, LPDWORD r, LPSTR c, LPDWORD cs, PFILETIME t)
{ (void)k; (void)i; (void)n; (void)s; (void)r; (void)c; (void)cs; (void)t; return ERROR_NO_MORE_ITEMS; }
static LONG WINAPI enum_value(HKEY k, DWORD i, LPSTR n, LPDWORD s, LPDWORD r, LPDWORD t, LPBYTE d, LPDWORD ds)
{ (void)k; (void)i; (void)n; (void)s; (void)r; (void)t; (void)d; (void)ds; return ERROR_NO_MORE_ITEMS; }
static LONG WINAPI close_key(HKEY k) { (void)k; return ERROR_SUCCESS; }

/* ---- files, modules ---- */
static char pipes[8][MAX_PATH];
static unsigned pipe_count;

static int own_pipe(const char *p)
{
    unsigned i;

    for (i = 0; i < pipe_count; ++i)
        if (!lstrcmpiA(p, pipes[i])) return 1;
    return 0;
}

static HANDLE WINAPI make_pipe(LPCSTR p, DWORD open, DWORD mode, DWORD count, DWORD out, DWORD in, DWORD wait,
                               LPSECURITY_ATTRIBUTES s)
{
    typedef HANDLE (WINAPI *fn)(LPCSTR, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPSECURITY_ATTRIBUTES);

    HANDLE pipe;

    if (pipe_count == sizeof(pipes) / sizeof(pipes[0]) || lstrlenA(p) >= MAX_PATH) stop("CreateNamedPipeA");
    /* FILE_FLAG_FIRST_PIPE_INSTANCE: not one more of another program's. */
    if (!own_pipe(p)) open |= 0x80000UL;
    pipe = ((fn)real("CreateNamedPipeA"))(p, open, mode, count, out, in, wait, s);
    if (pipe != INVALID_HANDLE_VALUE && !own_pipe(p)) lstrcpyA(pipes[pipe_count++], p);
    return pipe;
}

static HANDLE WINAPI create_file(LPCSTR p, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES s, DWORD how,
                                 DWORD flags, HANDLE like)
{
    typedef HANDLE (WINAPI *fn)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

    if (p[0] == '\\' && p[1] == '\\' && !own_pipe(p)) {  /* a driver, a pipe or another PC */
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    if (!own_pipe(p) && (access & ~(GENERIC_READ | FILE_GENERIC_READ) || how != OPEN_EXISTING ||
                         flags & FILE_FLAG_DELETE_ON_CLOSE) && refused(p))
        return INVALID_HANDLE_VALUE;
    return ((fn)real("CreateFileA"))(p, access, share, s, how, flags, like);
}

#define ONE_PATH(function, name) \
    static BOOL WINAPI function(LPCSTR p) \
    { \
        if (refused(p)) return FALSE; \
        return ((BOOL (WINAPI *)(LPCSTR))real(name))(p); \
    }
ONE_PATH(delete_file, "DeleteFileA")
ONE_PATH(remove_folder, "RemoveDirectoryA")

/* TEMP is other programs' too: a test's is its own folder. */
static DWORD WINAPI temp_path(DWORD size, LPSTR path)
{
    unsigned n;

    if (!root[0] && !GetCurrentDirectoryA(MAX_PATH, root)) stop("GetCurrentDirectoryA");
    n = (unsigned)lstrlenA(root);
    if (size < n + 2) return n + 2;
    lstrcpyA(path, root);
    if (path[n - 1] != '\\') lstrcatA(path, "\\");
    return (DWORD)lstrlenA(path);
}

static BOOL WINAPI make_folder(LPCSTR p, LPSECURITY_ATTRIBUTES s)
{
    if (refused(p)) return FALSE;
    return ((BOOL (WINAPI *)(LPCSTR, LPSECURITY_ATTRIBUTES))real("CreateDirectoryA"))(p, s);
}

static BOOL WINAPI set_attributes(LPCSTR p, DWORD a)
{
    if (refused(p)) return FALSE;
    return ((BOOL (WINAPI *)(LPCSTR, DWORD))real("SetFileAttributesA"))(p, a);
}

static BOOL WINAPI move_file(LPCSTR from, LPCSTR to)
{
    if (refused(from) || refused(to)) return FALSE;
    return ((BOOL (WINAPI *)(LPCSTR, LPCSTR))real("MoveFileA"))(from, to);
}

static BOOL WINAPI move_file_ex(LPCSTR from, LPCSTR to, DWORD flags)
{
    /* "At the next start" is a note in the registry. */
    if (flags & MOVEFILE_DELAY_UNTIL_REBOOT || !to) stop("MoveFileExA");
    if (refused(from) || refused(to)) return FALSE;
    return ((BOOL (WINAPI *)(LPCSTR, LPCSTR, DWORD))real("MoveFileExA"))(from, to, flags);
}

static HMODULE WINAPI load_library(LPCSTR name)
{
    static const char *const module[] = { "KERNEL32", "USER32", "GDI32", "ADVAPI32" };
    unsigned i, n;

    for (i = 0; i < sizeof(module) / sizeof(module[0]); ++i) {
        n = (unsigned)lstrlenA(module[i]);
        if (same(name, module[i], n) && (!name[n] || !lstrcmpiA(name + n, ".DLL")))
            return ((HMODULE (WINAPI *)(LPCSTR))real("LoadLibraryA"))(name);
    }
    SetLastError(ERROR_MOD_NOT_FOUND);
    return NULL;
}

/* A function of USER32 itself. */
static FARPROC user(const char *name)
{
    FARPROC in = ((proc_fn)real("GetProcAddress"))(GetModuleHandleA("USER32.DLL"), name);

    if (!in) stop(name);
    return in;
}

/* Before the first window of a thread: off the desktop that is seen. */
static void hide(void)
{
    typedef HANDLE (WINAPI *create_fn)(LPCSTR, LPCSTR, LPVOID, DWORD, DWORD, LPSECURITY_ATTRIBUTES);
    typedef BOOL (WINAPI *info_fn)(HANDLE, int, PVOID, DWORD, LPDWORD);
    typedef HANDLE (WINAPI *get_fn)(DWORD);
    typedef BOOL (WINAPI *set_fn)(HANDLE);
    static HANDLE hidden;
    typedef HANDLE (WINAPI *open_fn)(DWORD, BOOL, DWORD);
    char name[64], seen[64];
    HANDLE input;
    DWORD got;
    info_fn info = (info_fn)user("GetUserObjectInformationA");

    /* Already on one that is not seen: another thread's, or the caller's. */
    input = ((open_fn)user("OpenInputDesktop"))(0, FALSE, 1 /* DESKTOP_READOBJECTS */);
    lstrcpyA(seen, "Default");
    if (input) {
        info(input, 2 /* UOI_NAME */, seen, sizeof(seen), &got);
        ((set_fn)user("CloseDesktop"))(input);
    }
    if (info(((get_fn)user("GetThreadDesktop"))(GetCurrentThreadId()), 2, name, sizeof(name), &got) &&
        lstrcmpiA(name, "Default") && lstrcmpiA(name, seen)) return;
    wsprintfA(name, "RdcTest%lu", GetCurrentProcessId());
    if (!hidden) hidden = ((create_fn)user("CreateDesktopA"))(name, NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!hidden || !((set_fn)user("SetThreadDesktop"))(hidden)) stop("CreateWindowExA");
}

static HWND WINAPI create_window(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                 HWND parent, HMENU menu, HINSTANCE instance, LPVOID data)
{
    typedef HWND (WINAPI *fn)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);

    hide();
    return ((fn)user("CreateWindowExA"))(ex, cls, title, style, x, y, w, h, parent, menu, instance, data);
}

/* What a person types on this PC while a test runs is not the test's. */
static SHORT WINAPI no_key(int key) { (void)key; return 0; }

static HWND own_window(HWND w)
{
    typedef DWORD (WINAPI *fn)(HWND, LPDWORD);
    DWORD process = 0;

    if (w) ((fn)user("GetWindowThreadProcessId"))(w, &process);
    return process == GetCurrentProcessId() ? w : NULL;
}

/* NULL is the whole screen: that of the test's own desktop. */
static HDC WINAPI get_dc(HWND w)
{
    hide();
    return w && !own_window(w) ? NULL : ((HDC (WINAPI *)(HWND))user("GetDC"))(w);
}

static HWND WINAPI find_window(LPCSTR cls, LPCSTR title)
{
    hide();
    return own_window(((HWND (WINAPI *)(LPCSTR, LPCSTR))user("FindWindowA"))(cls, title));
}

/* The next one of the test's own; another program's is passed over. */
static HWND WINAPI find_window_ex(HWND parent, HWND after, LPCSTR cls, LPCSTR title)
{
    typedef HWND (WINAPI *fn)(HWND, HWND, LPCSTR, LPCSTR);

    hide();
    if (parent && !own_window(parent)) return NULL;
    do {
        after = ((fn)user("FindWindowExA"))(parent, after, cls, title);
    } while (after && !own_window(after));
    return after;
}

static HWND WINAPI front_window(void)
{
    hide();
    return own_window(((HWND (WINAPI *)(void))user("GetForegroundWindow"))());
}

static BOOL WINAPI to_front(HWND w)
{
    return own_window(w) && ((BOOL (WINAPI *)(HWND))user("SetForegroundWindow"))(w);
}

/* To the program's own windows alone; NULL is a thread's own queue. */
static BOOL WINAPI post_message(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (w && !own_window(w)) return FALSE;
    return ((BOOL (WINAPI *)(HWND, UINT, WPARAM, LPARAM))user("PostMessageA"))(w, m, wp, lp);
}

static LRESULT WINAPI send_message(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (!own_window(w)) return 0;
    return ((LRESULT (WINAPI *)(HWND, UINT, WPARAM, LPARAM))user("SendMessageA"))(w, m, wp, lp);
}

static UINT WINAPI temp_name(LPCSTR folder, LPCSTR begin, UINT number, LPSTR name)
{
    typedef UINT (WINAPI *fn)(LPCSTR, LPCSTR, UINT, LPSTR);
    char path[MAX_PATH];

    if (lstrlenA(folder) > MAX_PATH - 14) return 0;
    wsprintfA(path, "%s\\x", folder);
    if (refused(path)) return 0;
    return ((fn)real("GetTempFileNameA"))(folder, begin, number, name);
}

static BOOL WINAPI replace_file(LPCSTR to, LPCSTR from, LPCSTR keep, DWORD flags, LPVOID a, LPVOID b)
{
    typedef BOOL (WINAPI *fn)(LPCSTR, LPCSTR, LPCSTR, DWORD, LPVOID, LPVOID);

    if (refused(to) || refused(from) || (keep && refused(keep))) return FALSE;
    return ((fn)real("ReplaceFileA"))(to, from, keep, flags, a, b);
}

static HANDLE WINAPI make_mutex(LPSECURITY_ATTRIBUTES s, BOOL own, LPCSTR name)
{
    typedef HANDLE (WINAPI *fn)(LPSECURITY_ATTRIBUTES, BOOL, LPCSTR);
    char other[MAX_PATH];

    if (name) {
        if (lstrlenA(name) > MAX_PATH - 20) stop("CreateMutexA");
        wsprintfA(other, "%s.test%lu", name, GetCurrentProcessId());
        name = other;
    }
    return ((fn)real("CreateMutexA"))(s, own, name);
}

static BOOL WINAPI parameters(UINT what, UINT n, PVOID p, UINT keep)
{
    typedef BOOL (WINAPI *fn)(UINT, UINT, PVOID, UINT);

    if (what != SPI_GETWORKAREA && what != SPI_GETNONCLIENTMETRICS && what != SPI_GETWHEELSCROLLLINES)
        stop("SystemParametersInfoA");
    return ((fn)user("SystemParametersInfoA"))(what, n, p, keep);
}

static FARPROC WINAPI get_proc(HMODULE module, LPCSTR name);

static const struct { const char *name; FARPROC in; } filtered[] = {
    { "RegOpenKeyExA", (FARPROC)open_a }, { "RegOpenKeyExW", (FARPROC)open_w },
    { "RegQueryValueExA", (FARPROC)query_a }, { "RegQueryValueExW", (FARPROC)query_w },
    { "RegEnumKeyExA", (FARPROC)enum_key }, { "RegEnumValueA", (FARPROC)enum_value },
    { "RegCloseKey", (FARPROC)close_key }, { "CreateFileA", (FARPROC)create_file },
    { "CreateNamedPipeA", (FARPROC)make_pipe },
    { "DeleteFileA", (FARPROC)delete_file }, { "RemoveDirectoryA", (FARPROC)remove_folder },
    { "CreateDirectoryA", (FARPROC)make_folder }, { "SetFileAttributesA", (FARPROC)set_attributes },
    { "MoveFileA", (FARPROC)move_file }, { "MoveFileExA", (FARPROC)move_file_ex },
    { "LoadLibraryA", (FARPROC)load_library }, { "GetProcAddress", (FARPROC)get_proc },
    { "SystemParametersInfoA", (FARPROC)parameters }, { "CreateWindowExA", (FARPROC)create_window },
    { "CreateMutexA", (FARPROC)make_mutex }, { "GetTempPathA", (FARPROC)temp_path },
    { "FindWindowA", (FARPROC)find_window }, { "FindWindowExA", (FARPROC)find_window_ex },
    { "GetForegroundWindow", (FARPROC)front_window },
    { "SetForegroundWindow", (FARPROC)to_front }, { "PostMessageA", (FARPROC)post_message },
    { "SendMessageA", (FARPROC)send_message }, { "GetTempFileNameA", (FARPROC)temp_name },
    { "ReplaceFileA", (FARPROC)replace_file }, { "GetDC", (FARPROC)get_dc },
    { "GetKeyState", (FARPROC)no_key }, { "GetAsyncKeyState", (FARPROC)no_key }
};
#include "guard-imports.inc"

static FARPROC WINAPI get_proc(HMODULE module, LPCSTR name)
{
    unsigned i;

    if ((DWORD)name < 0x10000UL) stop("GetProcAddress by number");
    for (i = 0; i < sizeof(filtered) / sizeof(filtered[0]); ++i)
        if (!lstrcmpA(filtered[i].name, name)) return filtered[i].in;
    for (i = 0; i < sizeof(stopped) / sizeof(stopped[0]); ++i)
        if (!lstrcmpA(stopped[i].name, name)) return (FARPROC)stopped[i].in;
    for (i = 0; i < sizeof(allowed) / sizeof(allowed[0]); ++i)
        if (!lstrcmpA(allowed[i], name)) return ((proc_fn)real("GetProcAddress"))(module, name);
    put("test guard: not on the list: ");
    put(name);
    put("\r\n");
    return NULL;
}
