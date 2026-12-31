/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The whole start check on the Windows calls of fakewin: one pad that did
 * not start, and every way its box can end. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../startwin.c"

enum way { ANSWERED, ANSWERED_YES, NO_BOX, NO_TIMER, PROGRAM_END, SETUP_SEEN, SETUP_GONE };

static enum way way;
static int restores;
static const char *chosen;     /* the folder Setup names */
static int native_only;        /* it is in the 64-bit view */
DWORD GetVersion(void) { return 0x0A280105; }
static unsigned windows_major = 5;
static char verb[16], image[300], argument[32];
static int mutex, stopped, quits, posts, boxes, marks, sets, deletes, timers, closed_worker;
static char value[400], shown[600], debug[200];
static DWORD clock_now, error;
static TIMERPROC timer_proc;
#define H(n) ((HANDLE)(size_t)(n))
enum { H_STOP = 10, H_THREAD, H_MUTEX, H_KEY, H_SETUPKEY, H_SET, H_LIB, H_TOKEN, H_EVENT, H_SHELL, H_FOLDER };

DWORD GetTickCount(void) { return clock_now; }
DWORD GetLastError(void) { return error; }
DWORD WaitForSingleObject(HANDLE h, DWORD ms)
{
    if (h == H(H_THREAD)) return WAIT_TIMEOUT;  /* the worker is under the box */
    assert(h == H(H_STOP));
    if (stopped) return WAIT_OBJECT_0;
    clock_now += ms;
    return WAIT_TIMEOUT;
}
HANDLE GetCurrentProcess(void) { return H(1); }
HANDLE OpenMutexA(DWORD a, BOOL b, LPCSTR name)
{
    (void)a; (void)b;
    assert(!strcmp(name, "Global\\RDCNTSetup"));
    error = ERROR_FILE_NOT_FOUND;
    return mutex ? H(H_MUTEX) : NULL;
}
HANDLE CreateThread(void *a, DWORD b, DWORD (*f)(void *), void *c, DWORD d, DWORD *id)
{
    (void)a; (void)b; (void)f; (void)c; (void)d;
    *id = 7;
    return H(H_THREAD);
}
BOOL CloseHandle(HANDLE h)
{
    if (h == H(H_THREAD) || h == H(H_STOP)) ++closed_worker;
    return TRUE;
}
BOOL DuplicateHandle(HANDLE a, HANDLE h, HANDLE b, HANDLE *out, DWORD c, BOOL d, DWORD e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    assert(h == H(H_EVENT));
    *out = H(H_STOP);
    return TRUE;
}

static HDEVINFO f_devs(const GUID *a, PCSTR b, HWND c, DWORD d) { (void)a; (void)b; (void)c; (void)d; return H(H_SET); }
static BOOL f_info(HDEVINFO a, DWORD i, PSP_DEVINFO_DATA d) { (void)a; (void)d; error = ERROR_NO_MORE_ITEMS; return !i; }
static BOOL f_property(HDEVINFO a, PSP_DEVINFO_DATA d, DWORD which, PDWORD type, PBYTE out, DWORD size, PDWORD n)
{
    (void)a; (void)d; (void)size; (void)n;
    *type = REG_SZ;
    strcpy((char *)out, which == SPDRP_SERVICE ? "rdcutpad" : "Test pad");
    return TRUE;
}
static BOOL f_id(HDEVINFO a, PSP_DEVINFO_DATA d, PSTR out, DWORD size, PDWORD n)
{
    (void)a; (void)d; (void)size; (void)n;
    strcpy(out, "USB\\PAD\\1");
    return TRUE;
}
static BOOL f_destroy(HDEVINFO a) { return a == H(H_SET); }
static DWORD f_status(ULONG *s, ULONG *p, DWORD a, ULONG b) { (void)a; (void)b; *s = DN_HAS_PROBLEM_; *p = 10; return 0; }
static void f_debug(LPCSTR text) { strcpy(debug, text); }

UINT GetSystemDirectoryA(char *out, UINT size)
{
    assert(size == MAX_PATH);
    strcpy(out, "C:\\WINDOWS\\system32");
    return (UINT)strlen(out);
}
/* SETUP /restore, started for Yes alone. */
static HINSTANCE f_execute(HWND w, LPCSTR v, LPCSTR file, LPCSTR args, LPCSTR dir, int how)
{
    (void)w; (void)dir;
    assert(how == SW_SHOWNORMAL);
    strcpy(verb, v ? v : "");
    strcpy(image, file);
    strcpy(argument, args ? args : "");
    ++restores;
    return H(33);
}

HMODULE LoadLibraryA(LPCSTR n) { return !strcmp(n, "shell32.dll") ? H(H_SHELL) : H(H_LIB); }
HMODULE GetModuleHandleA(LPCSTR n) { (void)n; return H(H_LIB); }
BOOL FreeLibrary(HMODULE h) { (void)h; ++closed_worker; return TRUE; }
FARPROC GetProcAddress(HMODULE h, LPCSTR n)
{
    if (!strcmp(n, "SetupDiGetClassDevsA")) return (FARPROC)f_devs;
    if (!strcmp(n, "SetupDiEnumDeviceInfo")) return (FARPROC)f_info;
    if (!strcmp(n, "SetupDiGetDeviceRegistryPropertyA")) return (FARPROC)f_property;
    if (!strcmp(n, "SetupDiGetDeviceInstanceIdA")) return (FARPROC)f_id;
    if (!strcmp(n, "SetupDiDestroyDeviceInfoList")) return (FARPROC)f_destroy;
    if (!strcmp(n, "CM_Get_DevNode_Status")) return (FARPROC)f_status;
    if (!strcmp(n, "ShellExecuteA")) {
        assert(h == H(H_SHELL));
        return (FARPROC)f_execute;
    }
    assert(h != H(H_SHELL));
    assert(!strcmp(n, "OutputDebugStringA"));
    return (FARPROC)f_debug;
}
BOOL OpenProcessToken(HANDLE p, DWORD a, HANDLE *out) { (void)p; (void)a; *out = H(H_TOKEN); return TRUE; }
BOOL GetTokenInformation(HANDLE h, int c, void *out, DWORD size, DWORD *got)
{
    TOKEN_STATISTICS *t = out;
    (void)h; (void)c; (void)size; (void)got;
    t->AuthenticationId.LowPart = 0x1234;
    t->AuthenticationId.HighPart = 0;
    return TRUE;
}
LONG RegOpenKeyExA(HKEY r, LPCSTR n, DWORD a, DWORD b, HKEY *out)
{
    (void)a;
    assert(r == HKEY_LOCAL_MACHINE);
    if (!strcmp(n, "Software\\RDC\\WinHid Setup")) {
        *out = H(H_FOLDER);
        return chosen && (!native_only || (b & 0x100)) ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    }
    assert(!strcmp(n, "SYSTEM\\Setup"));
    *out = H(H_SETUPKEY);
    return ERROR_SUCCESS;
}
LONG RegCreateKeyExA(HKEY r, LPCSTR n, DWORD a, char *b, DWORD options, DWORD c, void *d, HKEY *out, DWORD *e)
{
    (void)n; (void)a; (void)b; (void)c; (void)d; (void)e;
    assert(r == HKEY_CURRENT_USER && options == REG_OPTION_VOLATILE);
    *out = H(H_KEY);
    return ERROR_SUCCESS;
}
LONG RegQueryValueExA(HKEY k, LPCSTR n, DWORD *a, DWORD *b, BYTE *c, DWORD *d)
{
    (void)a;
    if (k == H(H_FOLDER)) {
        assert(!strcmp(n, "Folder") && *d > strlen(chosen));
        *b = REG_SZ;
        *d = (DWORD)strlen(chosen);
        memcpy(c, chosen, *d);
        return ERROR_SUCCESS;
    }
    return k == H(H_KEY) && marks && !strcmp(n, value) ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}
LONG RegSetValueExA(HKEY k, LPCSTR n, DWORD a, DWORD b, const BYTE *c, DWORD d)
{
    (void)k; (void)a; (void)b; (void)c; (void)d;
    strcpy(value, n);
    marks = 1;
    ++sets;
    return ERROR_SUCCESS;
}
LONG RegDeleteValueA(HKEY k, LPCSTR n)
{
    (void)k;
    assert(marks && !strcmp(n, value));
    marks = 0;
    ++deletes;
    return ERROR_SUCCESS;
}
LONG RegCloseKey(HKEY k) { (void)k; return ERROR_SUCCESS; }
UINT SetTimer(HWND w, UINT id, UINT ms, TIMERPROC f)
{
    (void)w; (void)id;
    assert(ms == 1000);
    timer_proc = f;
    if (way == NO_TIMER) return 0;
    ++timers;
    return 5;
}
BOOL KillTimer(HWND w, UINT id) { (void)w; assert(id == 5); --timers; return TRUE; }
BOOL PeekMessageA(MSG *m, HWND w, UINT a, UINT b, UINT c)
{
    (void)m; (void)w; (void)a; (void)b; (void)c;
    if (!quits) return FALSE;
    quits = 0;
    return TRUE;
}
BOOL PostThreadMessageA(DWORD id, UINT msg, DWORD a, LONG b)
{
    (void)a; (void)b;
    assert(id == 7 && msg == WM_QUIT);
    ++posts;
    ++quits;
    return TRUE;
}
void PostQuitMessage(int code) { (void)code; ++quits; }

/* The box ends with the quit message as with an answer: what it returns does
 * not tell them apart, so a box that was closed may return Yes here. */
int MessageBoxA(HWND w, LPCSTR text, LPCSTR title, UINT flags)
{
    (void)w; (void)title;
    /* Yes and No, and No is the default. */
    assert((flags & 0x0F) == MB_YESNO && (flags & 0x0F00) == MB_DEFBUTTON2);
    assert(marks && timers == 1 && !quits);
    ++boxes;
    strcpy(shown, text);
    timer_proc(NULL, 0, 5, 0);
    assert(!quits);             /* neither Setup nor the end yet */
    switch (way) {
    case NO_BOX: return 0;
    case PROGRAM_END:
        stopped = 1;
        mon_start_end();
        assert(posts == 20 && !closed_worker);  /* it is still in use */
        break;
    case SETUP_SEEN:
    case SETUP_GONE:
        mutex = 1;
        timer_proc(NULL, 0, 5, 0);
        assert(quits == 1);
        timer_proc(NULL, 0, 5, 0);
        assert(quits == 1);
        if (way == SETUP_GONE) mutex = 0;
        break;
    default: break;
    }
    return way == ANSWERED ? IDNO : IDYES;
}
char *lstrcpyA(char *a, LPCSTR b) { return strcpy(a, b); }
char *lstrcatA(char *a, LPCSTR b) { return strcat(a, b); }
int lstrlenA(LPCSTR a) { return (int)strlen(a); }
int wsprintfA(char *out, LPCSTR format, ...)
{
    char plain[200];
    const char *p;
    unsigned n = 0;
    int used;
    va_list args;
    /* DWORD is an int here. */
    for (p = format; *p; ++p) if (*p != 'l' || p == format || (p[-1] != '%' && p[-1] != '8')) plain[n++] = *p;
    plain[n] = 0;
    va_start(args, format);
    used = vsprintf(out, plain, args);
    va_end(args);
    return used;
}

/* One run of the program; the program's end is final, so it comes last. */
static void run(enum way w)
{
    way = w;
    mutex = stopped = quits = posts = boxes = sets = deletes = timers = restores = 0;
    mon_start_begin(H(H_EVENT), windows_major, 1);
    assert(thread == H(H_THREAD));
    start_worker(NULL);
    assert(!timers);
}

int main(void)
{
    run(NO_BOX);
    assert(boxes == 1 && sets == 1 && deletes == 1 && !marks && strstr(debug, "not shown or closed"));
    run(NO_TIMER);
    assert(!boxes && sets == 1 && deletes == 1 && !marks);
    run(SETUP_SEEN);
    assert(boxes == 1 && deletes == 1 && !marks && strstr(debug, "not shown or closed"));
    run(SETUP_GONE);
    assert(boxes == 1 && deletes == 1 && !marks && strstr(debug, "not shown or closed"));
    run(ANSWERED);
    assert(boxes == 1 && sets == 1 && !deletes && marks && strstr(debug, "message shown, rdcutpad, code 10"));
    assert(!strcmp(value, "0000000000001234 USB\\PAD\\1") && strstr(shown, "\n\nTest pad"));
    run(ANSWERED);
    assert(!boxes && !sets && marks && strstr(debug, "already shown"));
    assert(!restores);          /* nothing was answered with Yes */
    marks = 0;
    run(ANSWERED);
    assert(boxes == 1 && marks && !restores && strstr(shown, "Give this device back to Windows now?"));
    marks = 0;
    run(ANSWERED_YES);
    assert(boxes == 1 && restores == 1 && marks);
    assert(!strcmp(image, "C:\\WINDOWS\\RDCHID\\SETUP.EXE") && !strcmp(argument, "/restore"));
    assert(!verb[0]);           /* before Vista no elevation is asked for */
    marks = 0;
    windows_major = 6;
    run(ANSWERED_YES);
    assert(restores == 1 && !strcmp(verb, "runas"));
    assert(!strcmp(image, "C:\\WINDOWS\\RDCHID\\SETUP.EXE") && !strcmp(argument, "/restore"));
    /* The folder the user chose, and none a full path of a drive is not. */
    chosen = "E:\\Own programs\\RDC";
    for (native_only = 0; native_only < 2; ++native_only) {
        marks = 0;
        run(ANSWERED_YES);
        assert(restores == 1 && !strcmp(image, "E:\\Own programs\\RDC\\SETUP.EXE"));
    }
    chosen = "\\\\server\\share";
    marks = 0;
    run(ANSWERED_YES);
    assert(!strcmp(image, "C:\\WINDOWS\\RDCHID\\SETUP.EXE"));
    chosen = NULL;
    windows_major = 5;
    marks = 0;
    run(SETUP_SEEN);
    assert(!restores);          /* a box closed for Setup starts nothing */
    marks = 0;
    run(PROGRAM_END);           /* no Setup to be seen after the box */
    assert(boxes == 1 && sets == 1 && deletes == 1 && !marks && strstr(debug, "not shown or closed"));
    assert(!restores);          /* nor one closed by the program's end */
    puts("PASS start check box: 14 cases");
    return 0;
}
