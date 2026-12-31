/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host tests of the Win32 table (s9xwin.c) on the build machine: the
   rename that never replaces, the lock, short paths, and a helper job
   that outlives the unattended bound. The helper is t_s9xslp.exe copied
   in as RDCHDI.EXE: it only sleeps, as a helper blocked in a SETUPX
   dialog would.
   t_s9xwin.exe <scratch folder> <sleeper exe> */
#include <stdio.h>
#include <string.h>
#include "../s9xwin.c"

static unsigned passed, failed;

#define CHECK(expr, label) do { \
    if (expr) passed++; \
    else { failed++; fprintf(stderr, "FAIL: %s (line %d)\n", label, __LINE__); } \
} while (0)

static char dir[MAX_PATH];

static void path_in(char *out, const char *name)
{
    sprintf(out, "%s\\%s", dir, name);
}

static void put(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static int has(const char *path, const char *text)
{
    char b[256];
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(b, 1, sizeof(b) - 1, f);
    fclose(f);
    b[n] = 0;
    return !strcmp(b, text);
}

static int exists(const char *path)
{
    return GetFileAttributesA(path) != 0xFFFFFFFFUL;
}

/* Files of the helper folder matching pattern. */
static int count(const char *pattern)
{
    char folder[S9X_PATH], p[S9X_PATH];
    WIN32_FIND_DATAA f;
    HANDLE h;
    int n = 0;
    if (!w_helper_folder(folder, sizeof folder)) return -1;
    sprintf(p, "%s%s", folder, pattern);
    h = FindFirstFileA(p, &f);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do n++; while (FindNextFileA(h, &f));
    FindClose(h);
    return n;
}

static void table(struct s9x_sys *sys, unsigned long cap)
{
    char log[MAX_PATH];
    path_in(log, "T_S9XWIN.LOG");
    /* The scratch folder stands for the system drive, so that an install
       directory of this machine is not where the helper jobs go. */
    s9x_win_table(sys, dir, log, 1, cap);
}

static void t_rename(struct s9x_sys *sys)
{
    char a[MAX_PATH], b[MAX_PATH];
    table(sys, 0);
    path_in(a, "A.TXT");
    path_in(b, "B.TXT");
    put(a, "new");
    put(b, "old");
    CHECK(sys->file_rename(sys->ctx, a, b) == S9X_EXISTS && has(a, "new") && has(b, "old"),
          "rename: never over an existing file, nothing deleted");
    DeleteFileA(b);
    CHECK(sys->file_rename(sys->ctx, a, b) == S9X_OK && has(b, "new") && !exists(a), "rename: to a free name");
    DeleteFileA(b);
}

static void t_lock(struct s9x_sys *sys)
{
    char l[MAX_PATH];
    HANDLE other;
    table(sys, 0);
    path_in(l, "RDCHSET.LCK");
    DeleteFileA(l);
    CHECK(sys->lock(sys->ctx, l, 1) == S9X_OK && exists(l), "lock: taken");
    CHECK(sys->lock(sys->ctx, l, 1) == S9X_EXISTS, "lock: held once");
    CHECK(sys->lock(sys->ctx, l, 0) == S9X_OK && !exists(l), "lock: released and removed");
    /* A lock file a stopped Setup left: nobody holds it. */
    put(l, "");
    CHECK(sys->lock(sys->ctx, l, 1) == S9X_OK, "lock: a left lock file is taken over");
    sys->lock(sys->ctx, l, 0);
    /* Another running Setup holds it open. */
    other = CreateFileA(l, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, 0, NULL);
    CHECK(other != INVALID_HANDLE_VALUE && sys->lock(sys->ctx, l, 1) == S9X_EXISTS,
          "lock: a running Setup's lock refuses");
    CloseHandle(other);
    DeleteFileA(l);
}

static void t_short(struct s9x_sys *sys)
{
    char d[MAX_PATH], f[MAX_PATH], s[S9X_PATH];
    int rc;
    char t[MAX_PATH];
    table(sys, 0);
    /* The temp folder's volume may make no 8.3 names; the system's folder of
       shared programs has had one since Windows was installed. */
    GetTempPathA(sizeof t, t);
    sprintf(d, "%sRDC Long Folder Name", t);
    CreateDirectoryA(d, NULL);
    sprintf(f, "%s\\RDCMOU.INF", d);
    put(f, "inf");
    rc = sys->short_path(sys->ctx, f, s, sizeof s);
    if (rc == S9X_OK && strchr(s, ' ')) {
        rc = (int)GetEnvironmentVariableA("CommonProgramFiles", t, sizeof t);
        if (rc < 1 || rc >= (int)sizeof t || !strchr(t, ' ') || GetFileAttributesA(t) == (DWORD)-1)
            strcpy(t, d);
        rc = sys->short_path(sys->ctx, t, s, sizeof s);
        if (rc == S9X_OK && strchr(s, ' '))
            printf("SKIP short path: no volume here makes 8.3 names\n");
        else
            CHECK(rc == S9X_OK && w_short_ok(s), "short path: an 8.3 form of a system folder");
    } else {
        CHECK(rc == S9X_OK && !strchr(s, ' ') && strstr(s, "RDCMOU.INF"), "short path: an 8.3 form");
    }
    CHECK(sys->short_path(sys->ctx, "C:\\NO\\SUCH\\FILE.INF", s, sizeof s) == S9X_ABSENT,
          "short path: absent file");
    DeleteFileA(f);
    RemoveDirectoryA(d);
}

/* The folder to install in: only files with something in them hold it. */
static void t_look(void)
{
    char d[MAX_PATH], pkg[MAX_PATH], f[MAX_PATH], lock[MAX_PATH], in[MAX_PATH];
    path_in(d, "LOOK");
    sprintf(pkg, "%s\\PKG", d);
    sprintf(f, "%s\\RDCHPS.SET", d);
    sprintf(lock, "%s\\" S9X_LOCK, d);
    sprintf(in, "%s\\RDCHID.VXD", pkg);
    CreateDirectoryA(d, NULL);
    CHECK(w_look_files(d, 0) == S9X_LOOK_EMPTY, "look: an empty folder");
    put(lock, "x");
    CHECK(w_look_files(d, 0) == S9X_LOOK_EMPTY, "look: Setup's lock counts as nothing");
    put(f, "");
    CreateDirectoryA(pkg, NULL);
    put(in, "");
    CHECK(w_look_files(d, 0) == S9X_LOOK_EMPTIED, "look: emptied files");
    put(in, "driver");
    CHECK(w_look_files(d, 0) == S9X_LOOK_HELD, "look: a file in Setup's own folder below");
    DeleteFileA(in);
    put(f, "set");
    CHECK(w_look_files(d, 0) == S9X_LOOK_HELD, "look: a file with something in it");
    DeleteFileA(f);
    RemoveDirectoryA(pkg);
    sprintf(pkg, "%s\\MINE", d);
    CreateDirectoryA(pkg, NULL);
    CHECK(w_look_files(d, 0) == S9X_LOOK_HELD, "look: a folder that is not Setup's");
    RemoveDirectoryA(pkg);
    DeleteFileA(lock);
    RemoveDirectoryA(d);
}

static void t_outstanding(struct s9x_sys *sys, const char *sleeper)
{
    char helper[MAX_PATH], exe[MAX_PATH], l[MAX_PATH], probe[MAX_PATH], res[512];
    DWORD t0;
    int rc, jobs, pnds;
    sprintf(helper, "%s\\HELPER", dir);
    CreateDirectoryA(helper, NULL);
    sprintf(exe, "%s\\RDCHDI.EXE", helper);
    CopyFileA(sleeper, exe, FALSE);
    path_in(l, "RDCHSET.LCK");
    path_in(probe, "PROBE.TXT");
    DeleteFileA(l);
    DeleteFileA(probe); /* one a failed earlier run left */
    jobs = count("RDCJ????.JOB");
    pnds = count("RDCJ????.PND");

    table(sys, 1500);
    CHECK(sys->lock(sys->ctx, l, 1) == S9X_OK, "outstanding: lock taken first");
    t0 = GetTickCount();
    rc = sys->helper(sys->ctx, helper, "RDCHDI-JOB 1\r\nJOB probe\r\nRESULT x\r\nHWND 0\r\nEND\r\n",
                     res, sizeof res);
    /* The stand-in ends by itself only long after this: PENDING is the
       bound's answer, however slow the machine. */
    CHECK(rc == S9X_PENDING && GetTickCount() - t0 < 500000, "outstanding: the bound gives S9X_PENDING");
    CHECK(count("RDCJ????.JOB") == jobs + 1 && count("RDCJ????.PND") == pnds + 1,
          "outstanding: its job file and marker stay");
    CHECK(sys->helper(sys->ctx, helper, "RDCHDI-JOB 1\r\nJOB probe\r\nRESULT x\r\nEND\r\n",
                      res, sizeof res) == S9X_PENDING && count("RDCJ????.JOB") == jobs + 1,
          "outstanding: no second job starts");
    CHECK(sys->file_write(sys->ctx, probe, "x", 1) == S9X_FAIL && !exists(probe) &&
          sys->make_dir(sys->ctx, probe) == S9X_FAIL && !exists(probe),
          "outstanding: every change refused, rollback included");
    CHECK(sys->lock(sys->ctx, l, 0) == S9X_PENDING && exists(l), "outstanding: the lock stays");
    s9x_win_close();

    /* A later run while the helper still runs: it waits. */
    {
        HANDLE proc = w.outstanding_process;
        table(sys, 1500);
        CHECK(sys->lock(sys->ctx, l, 1) == S9X_PENDING, "later run: the lock waits for the helper");
        CHECK(sys->helper(sys->ctx, helper, "RDCHDI-JOB 1\r\nJOB probe\r\nRESULT x\r\nEND\r\n",
                          res, sizeof res) == S9X_PENDING, "later run: no job beside it");
        /* The helper ends (the user closed its dialog, or Windows restarted). */
        TerminateProcess(proc, 1);
        WaitForSingleObject(proc, INFINITE);
        CloseHandle(proc);
        CHECK(sys->lock(sys->ctx, l, 1) == S9X_OK, "later run: the lock is taken over once it ended");
        CHECK(count("RDCJ????.JOB") == jobs && count("RDCJ????.PND") == pnds,
              "later run: the ended job's files are cleared");
        CHECK(sys->lock(sys->ctx, l, 0) == S9X_OK && !exists(l), "later run: released");
        s9x_win_close();
    }
    /* A job that wrote its END line and does not end is no finished one. */
    w_end_grace = 500;
    table(sys, 0);
    rc = sys->helper(sys->ctx, helper, "RDCHDI-JOB 1\r\nJOB index\r\nRESULT x\r\nHWND 0\r\nEND\r\n",
                     res, sizeof res);
    CHECK(rc == S9X_PENDING && !res[0] && count("RDCJ????.PND") == pnds + 1,
          "END and still running: outstanding, its marker stays");
    TerminateProcess(w.outstanding_process, 1);
    WaitForSingleObject(w.outstanding_process, INFINITE);
    CloseHandle(w.outstanding_process);
    s9x_win_close();
    table(sys, 0);
    CHECK(sys->lock(sys->ctx, l, 1) == S9X_OK && count("RDCJ????.PND") == pnds, "END and still running: cleared once it ended");
    sys->lock(sys->ctx, l, 0);
    w_end_grace = W_END_GRACE_MS;

    /* A run stopped as it started its helper: the marker names none, so
       a later run waits until Windows has started again. */
    {
        char folder[S9X_PATH], m[S9X_PATH], text[32];
        HANDLE h;
        FILETIME old;
        w_helper_folder(folder, sizeof folder);
        w_job_file(m, sizeof m, folder, 0xFFFFU, "PND");
        w_marker_text(text, sizeof text, 0);
        put(m, text);
        CHECK(sys->lock(sys->ctx, l, 1) == S9X_PENDING && exists(m), "a marker with no process: waited for");
        put(m, "");
        CHECK(sys->lock(sys->ctx, l, 1) == S9X_OK && !exists(m), "an empty marker: its helper had ended, cleared");
        sys->lock(sys->ctx, l, 0);
        put(m, text);
        GetSystemTimeAsFileTime(&old);
        old.dwHighDateTime -= 0x10000UL; /* some 325 days of this unit's high half */
        h = CreateFileA(m, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        SetFileTime(h, NULL, NULL, &old);
        CloseHandle(h);
        CHECK(sys->lock(sys->ctx, l, 1) == S9X_OK && !exists(m), "a marker from before this start: cleared");
        sys->lock(sys->ctx, l, 0);
        /* The same with a process id that runs: it was given out again. */
        w_marker_text(text, sizeof text, GetCurrentProcessId());
        put(m, text);
        CHECK(sys->lock(sys->ctx, l, 1) == S9X_PENDING, "a marker naming a running process: waited for");
        h = CreateFileA(m, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        SetFileTime(h, NULL, NULL, &old);
        CloseHandle(h);
        CHECK(sys->lock(sys->ctx, l, 1) == S9X_OK && !exists(m), "an old marker with a reused process id: cleared");
        sys->lock(sys->ctx, l, 0);
        /* Just now is not before the start. */
        GetSystemTimeAsFileTime(&old);
        CHECK(!w_before_start(&old), "a file of now is not from before the start");
        old.dwLowDateTime = old.dwHighDateTime = 0;
        CHECK(w_before_start(&old), "a file of long ago is");
    }
    s9x_win_close();

    DeleteFileA(exe);
    RemoveDirectoryA(helper);
}

/* A copy is whole at each size around the block it goes through, keeps
   the date, and replaces a longer read-only file. */
static void t_copy(struct s9x_sys *sys)
{
    static const DWORD sizes[] = { 0, 1, 16383, 16384, 16385, 40000 };
    static BYTE a[40000], b[40001];
    char src[MAX_PATH], dst[MAX_PATH];
    FILETIME t, u;
    DWORD n;
    HANDLE h;
    int i;

    for (n = 0; n < sizeof a; n++) a[n] = (BYTE)(n * 7 + (n >> 8));
    path_in(src, "COPY.SRC");
    path_in(dst, "COPY.DST");
    t.dwLowDateTime = 0;
    t.dwHighDateTime = 0x01C00000;
    for (i = 0; i < 6; i++) {
        h = CreateFileA(src, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        WriteFile(h, a, sizes[i], &n, NULL);
        SetFileTime(h, NULL, NULL, &t);
        CloseHandle(h);
        h = CreateFileA(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        WriteFile(h, b, sizeof b, &n, NULL);
        CloseHandle(h);
        SetFileAttributesA(dst, FILE_ATTRIBUTE_READONLY);
        CHECK(sys->file_copy(sys->ctx, src, dst) == S9X_OK, "copy: done over a read-only file");
        h = CreateFileA(dst, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        n = 0;
        ReadFile(h, b, sizeof b, &n, NULL);
        GetFileTime(h, NULL, NULL, &u);
        CloseHandle(h);
        CHECK(n == sizes[i] && !memcmp(a, b, n), "copy: every byte");
        CHECK(!CompareFileTime(&t, &u), "copy: the date kept");
    }
    h = CreateFileA(dst, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(sys->file_copy(sys->ctx, src, dst) == S9X_INUSE, "copy: a file held open is in use");
    CloseHandle(h);
    DeleteFileA(src);
    CHECK(sys->file_copy(sys->ctx, src, dst) == S9X_ABSENT && exists(dst), "copy: no source, nothing touched");
    DeleteFileA(dst);
}

/* What a power cut can bring back of a deleted file is empty: read
   through a second name for the same file. */
static void t_delete(struct s9x_sys *sys)
{
    typedef BOOL (WINAPI *link_fn)(LPCSTR, LPCSTR, LPSECURITY_ATTRIBUTES);
    link_fn hard = (link_fn)GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "CreateHardLinkA");
    char path[MAX_PATH], other[MAX_PATH];
    HANDLE h;

    path_in(path, "GONE.TXT");
    path_in(other, "GONE2.TXT");
    put(path, "bytes");
    CHECK(hard && hard(other, path, NULL), "delete: a second name");
    CHECK(sys->file_delete(sys->ctx, path) == S9X_OK && !exists(path), "delete: gone");
    CHECK(has(other, ""), "delete: emptied first");
    h = CreateFileA(other, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    put(path, "x");
    CHECK(sys->file_delete(sys->ctx, other) == S9X_INUSE && exists(other), "delete: a file held open is in use");
    CloseHandle(h);
    DeleteFileA(other);
    DeleteFileA(path);
}

/* A temporary folder of this process alone, where the system volume has
   8.3 names: the helper jobs and their markers go there, so that copies of
   this test running at once, or a long TEMP, change nothing. */
static void own_temp(char *out, unsigned size)
{
    char base[MAX_PATH];
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
    if (n && n < sizeof base - 8) strcat(base, "\\Temp");
    else if (!GetTempPathA(sizeof base, base)) base[0] = 0;
    n = (DWORD)strlen(base);
    if (n && base[n - 1] == '\\') base[n - 1] = 0;
    _snprintf(out, size, "%s\\S9X%05lu", base, (unsigned long)(GetCurrentProcessId() % 100000UL));
    CreateDirectoryA(out, NULL);
    SetEnvironmentVariableA("TMP", out);
    SetEnvironmentVariableA("TEMP", out);
}

/* Every file once, in one order, whether asked for in turn or not. */
static void t_list(struct s9x_sys *sys)
{
    static char seen[40][S9X_PATH];
    char sub[MAX_PATH], two[MAX_PATH], p[MAX_PATH], name[S9X_PATH];
    unsigned long i, n;
    int once = 1, same = 1;

    path_in(sub, "list");
    path_in(two, "list2");
    CreateDirectoryA(sub, NULL);
    CreateDirectoryA(two, NULL);
    for (i = 0; i < 30; i++) {
        sprintf(p, "%s\\F%lu.INF", sub, i);
        put(p, "x");
    }
    sprintf(p, "%s\\F9D", sub);
    CreateDirectoryA(p, NULL);
    sprintf(p, "%s\\ONE.INF", two);
    put(p, "x");
    for (n = 0; n < 40 && sys->dir_entry(sys->ctx, sub, n, seen[n], S9X_PATH) == S9X_OK; n++)
        for (i = 0; i < n; i++)
            if (!strcmp(seen[i], seen[n])) once = 0;
    CHECK(n == 30 && once, "a listing names each file once and no folder");
    CHECK(sys->dir_entry(sys->ctx, sub, n, name, sizeof name) == S9X_ABSENT &&
              sys->dir_entry(sys->ctx, sub, n + 5, name, sizeof name) == S9X_ABSENT, "a listing: absent past its end");
    for (i = 0; i < n; i++)
        if (sys->dir_entry(sys->ctx, sub, n - 1 - i, name, sizeof name) != S9X_OK || strcmp(name, seen[n - 1 - i])) same = 0;
    CHECK(same, "a listing: the same by any index");
    CHECK(sys->dir_entry(sys->ctx, sub, 0, name, sizeof name) == S9X_OK && !strcmp(name, seen[0]) &&
              sys->dir_entry(sys->ctx, two, 0, name, sizeof name) == S9X_OK && !strcmp(name, "ONE.INF") &&
              sys->dir_entry(sys->ctx, sub, 1, name, sizeof name) == S9X_OK && !strcmp(name, seen[1]) &&
              sys->dir_entry(sys->ctx, two, 1, name, sizeof name) == S9X_ABSENT, "a listing: another folder in between");
    CHECK(sys->dir_entry(sys->ctx, sub, 1, name, 2) == S9X_SMALL &&
              sys->dir_entry(sys->ctx, sub, 2, name, sizeof name) == S9X_OK && !strcmp(name, seen[2]),
          "a listing: goes on after a name too long");
    path_in(p, "nothing");
    CHECK(sys->dir_entry(sys->ctx, p, 0, name, sizeof name) == S9X_ABSENT, "a listing: no such folder");
    for (i = 0; i < 30; i++) {
        sprintf(p, "%s\\F%lu.INF", sub, i);
        DeleteFileA(p);
    }
    sprintf(p, "%s\\F9D", sub);
    RemoveDirectoryA(p);
    sprintf(p, "%s\\ONE.INF", two);
    DeleteFileA(p);
    CHECK(sys->dir_entry(sys->ctx, sub, 0, name, sizeof name) == S9X_ABSENT, "a listing: an empty folder");
    CHECK(RemoveDirectoryA(sub) && RemoveDirectoryA(two), "a listing leaves no folder open");
}

/* A full log becomes the one older copy, replacing an earlier one. */
static void t_roll(void)
{
    char path[MAX_PATH], old[MAX_PATH];
    FILE *f;
    long i, n;

    sprintf(path, "%s\\ROLL.LOG", dir);
    sprintf(old, "%s\\ROLL.OLD", dir);
    f = fopen(old, "wb");
    fputs("an earlier copy", f);
    fclose(f);
    f = fopen(path, "wb");
    for (i = 0; i < 100; i++) fputs("short\r\n", f);
    fclose(f);
    w_log_roll(path);
    CHECK(GetFileAttributesA(path) != 0xFFFFFFFFUL, "log: a short one stays");
    f = fopen(path, "ab");
    for (i = 0; i < 40000; i++) fputs("a line\r\n", f);
    fclose(f);
    w_log_roll(path);
    f = fopen(old, "rb");
    n = 0;
    if (f) {
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fclose(f);
    }
    CHECK(GetFileAttributesA(path) == 0xFFFFFFFFUL && n > (long)W_LOG_MOST,
          "log: a full one becomes the older copy, whole");

    /* A step that would fail: the log stays where it is. */
    CHECK(MoveFileA(old, path), "log: full again");
    f = fopen(old, "wb");
    if (f) {
        fputs("kept", f);
        fclose(f);
    }
    SetFileAttributesA(old, FILE_ATTRIBUTE_READONLY);
    w_log_roll(path);
    CHECK(GetFileAttributesA(path) != 0xFFFFFFFFUL && GetFileAttributesA(old) != 0xFFFFFFFFUL,
          "log: beside a read-only older copy it goes on");
    SetFileAttributesA(old, FILE_ATTRIBUTE_NORMAL);
    sprintf(old, "%s\\ROLL.OL~", dir);
    f = fopen(old, "wb");
    if (f) {
        fputs("another's", f);
        fclose(f);
    }
    w_log_roll(path);
    CHECK(GetFileAttributesA(path) != 0xFFFFFFFFUL && GetFileAttributesA(old) != 0xFFFFFFFFUL,
          "log: a file of the passing name is not deleted");
    DeleteFileA(old);
}

int main(int argc, char **argv)
{
    struct s9x_sys sys;
    char temp[MAX_PATH], folder[S9X_PATH];
    if (argc < 3) {
        fprintf(stderr, "usage: t_s9xwin <scratch folder> <sleeper exe>\n");
        return 2;
    }
    GetFullPathNameA(argv[1], sizeof dir, dir, NULL);
    CreateDirectoryA(dir, NULL);
    memset(&sys, 0, sizeof sys);
    own_temp(temp, sizeof temp);
    table(&sys, 0);
    CHECK(w_helper_folder(folder, sizeof folder) && strlen(folder) > 3 && strstr(folder, "S9X"),
          "the helper folder is this test's own");
    s9x_win_close();
    t_rename(&sys);
    t_copy(&sys);
    t_delete(&sys);
    t_lock(&sys);
    t_short(&sys);
    t_look();
    t_list(&sys);
    t_roll();
    t_outstanding(&sys, argv[2]);
    RemoveDirectoryA(temp);
    printf("t_s9xwin: %u passed, %u failed\n", passed, failed);
    return failed ? 1 : 0;
}
