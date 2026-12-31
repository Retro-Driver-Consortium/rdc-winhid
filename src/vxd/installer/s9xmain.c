/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The entry of the 95, 98 and Me SETUP.EXE (record 0033 section 3): the
   switches, the facts the engine needs first, the wizard's pages, and the
   restart after a yes. Raw
   Win32 entry, no C runtime, as the Win32 clients in src/win32. */
#include <windows.h>
#include "rdchver.h"
#include "s9xwin.h"
#include "s9xargs.h"
#include "s9xview.h"
#include "wizwin.h"

#define M_TITLE "RDC WinHID Setup " RDCH_PRODUCT_VERSION
/* Record 0011 section 3.1 bounds what an unattended run waits for the
   device installer: rdc-usb-windows' 15 minutes. */
#define M_HELPER_CAP_MS (15UL * 60UL * 1000UL)
#define M_VERSION_KEY "Software\\Microsoft\\Windows\\CurrentVersion"

static struct m_state {
    int console;        /* /list or /yes: standard output, no window */
    int list;
    HANDLE out;         /* standard output, once found */
    int allocated;      /* the console is ours: pause before it closes */
    char *text;         /* the window route's text, shown at the end */
    unsigned long used, cap;
    int restart;        /* the user chose to restart now */
    int again;          /* the user chose to try once more */
    char last;          /* the last character written to standard output */
} m;

static unsigned m_len(const char *s)
{
    unsigned n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static int m_cat(char *out, unsigned size, const char *s)
{
    unsigned n = m_len(out);
    unsigned k = m_len(s);
    unsigned i;

    if (n + k >= size) {
        return 0;
    }
    for (i = 0; i <= k; i++) {
        out[n + i] = s[i];
    }
    return 1;
}

static char m_upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

/* ---- standard output ---- */

/* An inherited standard output (a redirection or the parent's console)
   is used as it is; with none, a console of Setup's own. */
static HANDLE m_stdout(void)
{
    HANDLE h;

    if (m.out != NULL) {
        return m.out;
    }
    h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h == NULL || h == INVALID_HANDLE_VALUE ||
        GetFileType(h) == FILE_TYPE_UNKNOWN) {
        if (AllocConsole()) {
            m.allocated = 1;
        }
        h = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    if (h == NULL) {
        h = INVALID_HANDLE_VALUE;
    }
    m.out = h;
    return h;
}

/* Writes text with every bare LF as CR LF, so that a redirected file
   reads in Notepad and the console starts each line at the left. */
static void m_write(const char *text)
{
    char chunk[512];
    unsigned n = 0;
    DWORD wrote;
    HANDLE h = m_stdout();
    char before = '\0';

    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    for (; *text != '\0'; text++) {
        if (n + 2 > sizeof chunk) {
            WriteFile(h, chunk, n, &wrote, NULL);
            n = 0;
        }
        if (*text == '\n' && before != '\r') {
            chunk[n++] = '\r';
        }
        chunk[n++] = *text;
        before = *text;
        m.last = *text;
    }
    if (n != 0) {
        WriteFile(h, chunk, n, &wrote, NULL);
    }
}

/* ---- the window route's text ---- */

static void m_keep(const char *text)
{
    unsigned long k = m_len(text);
    unsigned long i;

    if (m.used + k + 1 > m.cap) {
        unsigned long cap = (m.used + k + 1) * 2UL + 256UL;
        char *grown = m.text == NULL ?
            (char *)HeapAlloc(GetProcessHeap(), 0, cap) :
            (char *)HeapReAlloc(GetProcessHeap(), 0, m.text, cap);

        if (grown == NULL) {
            return;
        }
        m.text = grown;
        m.cap = cap;
    }
    for (i = 0; i < k; i++) {
        m.text[m.used + i] = text[i];
    }
    m.used += k;
    m.text[m.used] = '\0';
}

/* ---- the window route (record 0033 section 3.1) ---- */

static void m_out(void *ctx, const char *text)
{
    (void)ctx;
    if (m.console) {
        m_write(text);
    } else {
        m_keep(text);
    }
}

/* A console of Setup's own is open and SYSTEM.INI written out before Setup
   reads anything: the first console of a Windows writes to it. */
static void m_open(void *ctx)
{
    (void)ctx;
    if (!m.console) {
        return;
    }
    m_stdout();
    if (m.allocated) {
        WritePrivateProfileStringA(NULL, NULL, NULL, "SYSTEM.INI");
    }
}

/* A console run has it in its output. */
static void m_tell(void *ctx, const char *text)
{
    if (m.console) {
        m_out(ctx, text);
    } else {
        MessageBoxA(NULL, text, M_TITLE, MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
    }
}

/* /list shows the plan and applies nothing; /yes shows it and applies;
   without a window the question is a message box. */
static int m_confirm(void *ctx, const char *plan)
{
    (void)ctx;
    if (m.console) {
        m_write(plan);
        if (plan[0] != '\0' && plan[m_len(plan) - 1] != '\n') {
            m_write("\n");
        }
        return m.list ? 0 : 1;
    }
    return MessageBoxA(NULL, plan, M_TITLE,
                       MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) ==
           IDYES;
}

/* ---- the window ---- */

static void m_restart(void *ctx)
{
    (void)ctx;
    m.restart = 1;
}

/* The settings program of the folder, by its 8.3 name. */
static void m_settings(void *ctx, const char *folder)
{
    char line[S9X_PATH];
    STARTUPINFOA start;
    PROCESS_INFORMATION made;
    unsigned i;

    (void)ctx;
    for (i = 0; i < sizeof start; i++) {
        ((char *)&start)[i] = 0;
    }
    start.cb = sizeof start;
    line[0] = '\0';
    if (m_cat(line, sizeof line, folder) && m_cat(line, sizeof line, "\\RDCHCF32.EXE") &&
        CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &start, &made)) {
        CloseHandle(made.hThread);
        CloseHandle(made.hProcess);
    }
}

static int m_stop(struct wiz_stop *stop)
{
    int answer = wiz_stop(stop);

    m.again = answer == WA_RETRY;
    return answer;
}

static const struct s9x_pages m_pages = {
    wiz_start, wiz_look, wiz_choose, wiz_folder, wiz_check, wiz_changed, wiz_work, wiz_step,
    wiz_windows_asks, wiz_finish, m_stop, m_restart, m_settings
};

static void m_copy(char *out, unsigned size, const char *s)
{
    out[0] = '\0';
    m_cat(out, size, s);
}

/* ---- the facts the engine needs first ---- */

/* Cuts the last part of path; a root keeps its backslash ("C:\"). */
static void m_parent(char *path)
{
    unsigned n = m_len(path);
    unsigned cut = 0;
    unsigned i;

    for (i = 0; i < n; i++) {
        if (path[i] == '\\') {
            cut = i;
        }
    }
    if (cut == 2 && path[1] == ':') {
        path[3] = '\0';
    } else if (cut != 0) {
        path[cut] = '\0';
    }
}

static void m_env(struct s9x_env *env)
{
    char self[S9X_PATH];
    HKEY key;
    DWORD type = 0;
    DWORD size;
    UINT n;
    DWORD k;

    env->windir[0] = env->sysdir[0] = env->kitdir[0] = '\0';
    env->kitroot[0] = env->version_number[0] = '\0';
    env->usb_screens_95 = S9X_USB_SCREENS_95;
    env->usb_screens_me = S9X_USB_SCREENS_ME;
    n = GetWindowsDirectoryA(env->windir, sizeof env->windir);
    if (n == 0 || n >= sizeof env->windir) {
        env->windir[0] = '\0';
    }
    n = GetSystemDirectoryA(env->sysdir, sizeof env->sysdir);
    if (n == 0 || n >= sizeof env->sysdir) {
        env->sysdir[0] = '\0';
    }
    /* The system drive is the Windows directory's (record 0011 section
       3.2: the install directory and the log go on it). */
    if (env->windir[0] != '\0' && env->windir[1] == ':') {
        env->sysdrive[0] = m_upper(env->windir[0]);
        env->sysdrive[1] = ':';
        env->sysdrive[2] = '\0';
    } else {
        m_copy(env->sysdrive, sizeof env->sysdrive, "C:");
    }
    k = GetModuleFileNameA(NULL, self, sizeof self);
    if (k != 0 && k < sizeof self) {
        m_parent(self);
        m_copy(env->kitdir, sizeof env->kitdir, self);
        m_parent(self);
        m_copy(env->kitroot, sizeof env->kitroot, self);
    }
    /* No VersionNumber (NT, or a damaged registry) leaves it empty, which
       the engine refuses with the folder message (record 0033 3.2). */
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, M_VERSION_KEY, 0, KEY_READ,
                      &key) == ERROR_SUCCESS) {
        size = sizeof env->version_number - 1;
        if (RegQueryValueExA(key, "VersionNumber", NULL, &type,
                             (LPBYTE)env->version_number, &size) !=
                ERROR_SUCCESS || type != REG_SZ) {
            env->version_number[0] = '\0';
        } else {
            env->version_number[size < sizeof env->version_number ?
                                size : sizeof env->version_number - 1] =
                '\0';
        }
        RegCloseKey(key);
    }
}

/* A refused command line is told where the caller will see it: a
   scripted run (/yes, /unattended, /list anywhere in it) on standard
   output, so that no window waits for an answer, otherwise in a box. */
static int m_scripted(const char *tail)
{
    static const char *const words[] = { "/YES", "/UNATTENDED", "/LIST" };
    unsigned i;
    unsigned j;

    for (; *tail != '\0'; tail++) {
        for (i = 0; i < sizeof words / sizeof words[0]; i++) {
            for (j = 0; words[i][j] != '\0' &&
                        m_upper(tail[j]) == words[i][j]; j++) {
            }
            if (words[i][j] == '\0' &&
                (tail[j] == '\0' || tail[j] == ' ' || tail[j] == '\t')) {
                return 1;
            }
        }
    }
    return 0;
}

static void m_pause(int nopause)
{
    char line[16];
    DWORD got;
    HANDLE in;

    /* Only a console Setup opened itself closes with it; /nopause skips
       the wait (record 0011 section 3.1). */
    if (!m.allocated || nopause) {
        return;
    }
    m_write("\nPress Enter to close this window.\n");
    in = GetStdHandle(STD_INPUT_HANDLE);
    if (in != NULL && in != INVALID_HANDLE_VALUE) {
        ReadFile(in, line, sizeof line, &got, NULL);
    }
}

/* ---- a box at the start of Windows ---- */

/* MB_SETFOREGROUND is not enough there: another program can have the keyboard
   or take it as the box comes up, and Enter then does nothing for a user who
   may have no mouse. The box gets a window of ours as its owner, and a thread
   asks for the keyboard until the box has had it for a second. After that the
   user may go elsewhere. To be let through, each try joins the input of the
   program in front for the call, in a thread of its own: if that program hangs
   just then, only that try waits for it, and the next one, which finds the
   program hung, asks without joining. A try left behind like that does nothing
   more when it gets on. The box is another thread's and takes
   Enter all the while, and the end of Setup ends them all. */
#define M_FRONT_MS     200U
#define M_FRONT_HELD   5            /* times in a row that make the second */
#define M_FRONT_TRIES  150          /* half a minute, more beside a hung program */
#define M_FRONT_STUCK  1000U        /* a try that takes longer is left alone */

static HWND m_box;                  /* set before a try starts */
static volatile DWORD m_try;        /* the try that may still act */

static DWORD WINAPI m_to_front(LPVOID arg)
{
    HWND w = m_box;
    HWND fg = GetForegroundWindow();
    DWORD me = GetCurrentThreadId();
    DWORD other = fg != NULL ? GetWindowThreadProcessId(fg, NULL) : 0;
    DWORD alive;
    int joined;

    joined = other != 0 && other != me &&
             SendMessageTimeoutA(fg, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK,
                                 M_FRONT_MS, &alive) != 0 &&
             m_try == (DWORD)arg &&
             AttachThreadInput(me, other, TRUE);
    if (m_try == (DWORD)arg) {
        BringWindowToTop(w);
    }
    if (m_try == (DWORD)arg) {
        SetForegroundWindow(w);
    }
    if (joined) {
        AttachThreadInput(me, other, FALSE);
    }
    return 0;
}

static DWORD WINAPI m_front(LPVOID arg)
{
    HWND owner = (HWND)arg;
    HANDLE thread;
    DWORD id;
    int held = 0, tries;

    for (tries = 0; tries < M_FRONT_TRIES && held < M_FRONT_HELD; tries++) {
        HWND box = GetLastActivePopup(owner);

        if (box != NULL && box != owner) {
            if (GetForegroundWindow() == box) {
                held++;
            } else {
                held = 0;
                m_box = box;
                thread = CreateThread(NULL, 0, m_to_front, (LPVOID)m_try, 0, &id);
                if (thread != NULL) {
                    if (WaitForSingleObject(thread, M_FRONT_STUCK) != WAIT_OBJECT_0) {
                        m_try++;
                    }
                    CloseHandle(thread);
                }
            }
        }
        Sleep(M_FRONT_MS);
    }
    return 0;
}

static void m_start_box(const char *text, UINT icon)
{
    HANDLE thread;
    DWORD id;
    HWND owner = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "STATIC",
                                 M_TITLE, WS_POPUP,
                                 GetSystemMetrics(SM_CXSCREEN) / 2,
                                 GetSystemMetrics(SM_CYSCREEN) / 2, 0, 0,
                                 NULL, NULL, GetModuleHandleA(NULL), NULL);

    if (owner != NULL) {
        ShowWindow(owner, SW_SHOW);
        thread = CreateThread(NULL, 0, m_front, owner, 0, &id);
        if (thread != NULL) {
            CloseHandle(thread);
        }
    }
    MessageBoxA(owner, text, M_TITLE, MB_OK | MB_SETFOREGROUND | icon);
}

/* Record 0011 section 3: show the log's path, a failure to write it and
   whether the fallback was used. */
static void m_log_line(struct s9x_ui *ui)
{
    char path[S9X_PATH];
    char text[S9X_PATH + 160];
    int state = s9x_win_log_state(path, sizeof path);

    text[0] = '\0';
    if (state == S9X_LOG_OPEN) {
        m_cat(text, sizeof text, ui->window ? "\nDetails are in " : "\nSetup log: ");
        m_cat(text, sizeof text, path);
        m_cat(text, sizeof text, ui->window ? ".\n" : "\n");
    } else if (state == S9X_LOG_FALLBACK) {
        m_cat(text, sizeof text, "\nSetup log: ");
        m_cat(text, sizeof text, path);
        m_cat(text, sizeof text, " (the root of the system drive could not "
                                 "be written)\n");
    } else if (state == S9X_LOG_FAILED) {
        m_cat(text, sizeof text, "\nThe Setup log could not be written.\n");
    }
    if (text[0] != '\0') {
        ui->out(ui->ctx, text);
    }
}

void s9x_start(void);
#pragma aux s9x_start "_s9x_start" aborts;
void s9x_start(void)
{
    static struct s9x_sys sys;
    static struct s9x_env env;
    static struct s9x_options opt;
    static struct s9x_ui ui;
    static char log_path[S9X_PATH];
    char bad[256];
    char text[512];
    const char *tail = s9x_args_tail(GetCommandLineA());
    int result;

    /* Record 0033 section 3.1: the switches are judged before any read
       that could block. */
    if (s9x_parse_args(tail, &opt, log_path, sizeof log_path, bad,
                       sizeof bad) != 0) {
        text[0] = '\0';
        m_cat(text, sizeof text, bad);
        m_cat(text, sizeof text, "\nSetup made no changes.\n");
        if (m_scripted(tail)) {
            m_write(text);
            m_pause(opt.nopause);
        } else {
            MessageBoxA(NULL, text, M_TITLE,
                        MB_OK | MB_ICONSTOP | MB_SETFOREGROUND);
        }
        ExitProcess(1);
    }
    m.console = opt.list || opt.yes;
    m.list = opt.list;
    m_env(&env);
    s9x_win_table(&sys, env.sysdrive, opt.log_path, !opt.list,
                  opt.yes ? M_HELPER_CAP_MS : 0UL);
    ui.ctx = &m;
    ui.out = m_out;
    ui.tell = m_tell;
    ui.confirm = m_confirm;
    ui.asks = NULL;
    ui.ask_restart = NULL;
    ui.choose = NULL;
    /* The check of the first start has a box of its own. */
    ui.pages = !m.console && opt.verify != 1 && wiz_open(M_TITLE) ? &m_pages : NULL;
    ui.open = m_open;
    ui.window = !m.console && opt.verify != 1;

    s9x_win_window(ui.pages != NULL);

    do {
        m.again = 0;
        result = s9x_run(&sys, &env, &opt, &ui);
    } while (m.again);

    if (m.console || m.used != 0) {
        m_log_line(&ui);
    }
    s9x_win_close();
    if (m.console) {
        /* A prompt or a redirected file starts on a line of its own. */
        if (m.last != '\0' && m.last != '\n') {
            m_write("\n");
        }
        m_pause(opt.nopause);
    } else if (m.text != NULL && m.used != 0 &&
               !(opt.verify == 1 && opt.nopause == 1 && result == 0)) {
        /* The check of the first start after an install (under Run, with
           /nopause): no window when all is well. */
        UINT icon = result == 2 || result == 5 ? MB_ICONSTOP :
                    result == 1 || result == 4 ? MB_ICONEXCLAMATION :
                    MB_ICONINFORMATION;

        if (opt.verify == 1) {
            m_start_box(m.text, icon);
        } else {
            MessageBoxA(NULL, m.text, M_TITLE, MB_OK | MB_SETFOREGROUND | icon);
        }
    }
    wiz_close();
    if (m.text != NULL) {
        HeapFree(GetProcessHeap(), 0, m.text);
    }
    /* Only after the user's yes, and only once everything is written. */
    if (m.restart && !opt.yes && !opt.list) {
        ExitWindowsEx(EWX_REBOOT, 0);
    }
    ExitProcess((UINT)result);
}
