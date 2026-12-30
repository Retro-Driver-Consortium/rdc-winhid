/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The entry of the 95, 98 and Me SETUP.EXE (record 0033 section 3): the
   switches, the facts the engine needs first, the wizard's pages, and the
   restart after a yes. Raw
   Win32 entry, no C runtime, as the Win32 clients in src/win32. */
#include <windows.h>
#include "rdchver.h"
#include "s9xwin.h"
#include "s9xargs.h"
#include "s9xdlg.h"
#include "../../win32/setupwiz/setupwiz.h"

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
    int offer_restart;  /* the engine asks for a restart: the Finish page offers it */
    int chose;          /* the Devices page was shown: the plan can go back to it */
    char last;          /* the last character written to standard output */
    int installs; /* the plan asked about takes nothing back */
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

static int m_same(const char *a, const char *b)
{
    while (*a != '\0' && m_upper(*a) == m_upper(*b)) {
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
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

/* A request of the wizard with everything else off. */
static void m_request(struct setupwiz_request *r, int kind, const char *text)
{
    r->kind = kind;
    r->title = M_TITLE;
    r->text = text;
    r->install = 0;
    r->question = 0;
    r->can_back = 0;
    r->default_cancel = 0;
    r->restart = 0;
    r->devices = NULL;
}

/* Between two pages of the wizard; a console run has it in its output. */
static void m_tell(void *ctx, const char *text)
{
    if (m.console) {
        m_out(ctx, text);
    } else {
        MessageBoxA(setupwiz_window(), text, M_TITLE,
                    MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
    }
}

/* /list shows the plan and applies nothing; /yes shows it and applies;
   otherwise the wizard's Summary page asks. */
static void m_asks(void *ctx, int installs)
{
    (void)ctx;
    m.installs = installs;
}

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
    {
        struct setupwiz_request request;
        static char shown[16384];

        shown[0] = '\0';
        m_request(&request, SETUPWIZ_ASK, m_cat(shown, sizeof shown, plan) ? shown : plan);
        request.install = m.installs;
        request.question = 1;
        request.can_back = m.chose;
        switch (setupwiz_show(&request)) {
        case SETUPWIZ_OK:
            return 1;
        case SETUPWIZ_BACK:
            return S9X_BACK;
        case SETUPWIZ_CANCEL:
            return 0;
        }
    }
    /* No window: the question as a message box. */
    return MessageBoxA(NULL, plan, M_TITLE,
                       MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) ==
           IDYES;
}

/* ---- the choice (record 0011 section 3.5.7) ---- */

static struct s9x_eng *m_choice;    /* one dialog at a time */

/* The controllers /serial= takes, in its order (the NT window's list). */
static const char *const m_controllers[] = {
    "auto", "elo", "mtouch", "penmount", "egalax", "elo6b", "elo4b", "elo3b",
    "penmount6000", "penmount3000"
};
#define M_CONTROLLERS (sizeof m_controllers / sizeof m_controllers[0])

static void m_copy(char *out, unsigned size, const char *s);

/* COM1 to COM4, the present ports above them, and a port named otherwise
   stays in the list. */
static void m_lists(HWND dlg)
{
    char port[8], controller[16], name[8];
    unsigned i, at = 0, next = 0, listed = 4;
    int on, usable;

    SendDlgItemMessageA(dlg, ID_PORT, CB_RESETCONTENT, 0, 0);
    SendDlgItemMessageA(dlg, ID_CONTROLLER, CB_RESETCONTENT, 0, 0);
    s9x_serial_row(m_choice, &on, &usable, port, controller);
    for (i = 0; i < 4; i++) {
        m_copy(name, sizeof name, "COM1");
        name[3] = (char)('1' + i);
        SendDlgItemMessageA(dlg, ID_PORT, CB_ADDSTRING, 0, (LPARAM)name);
        if (m_same(name, port)) {
            at = i + 1;
        }
    }
    while (s9x_serial_port_at(m_choice, &next, name)) {
        /* COM1 to COM4 are there already. */
        if (name[3] >= '1' && name[3] <= '4' && name[4] == '\0') {
            continue;
        }
        SendDlgItemMessageA(dlg, ID_PORT, CB_ADDSTRING, 0, (LPARAM)name);
        listed++;
        if (m_same(name, port)) {
            at = listed;
        }
    }
    if (!at) {
        SendDlgItemMessageA(dlg, ID_PORT, CB_ADDSTRING, 0, (LPARAM)port);
        at = listed + 1;
    }
    SendDlgItemMessageA(dlg, ID_PORT, CB_SETCURSEL, at - 1, 0);
    for (i = 0, at = 0; i < M_CONTROLLERS; i++) {
        SendDlgItemMessageA(dlg, ID_CONTROLLER, CB_ADDSTRING, 0,
                            (LPARAM)(i ? m_controllers[i] : "Automatic"));
        if (m_same(m_controllers[i], controller)) {
            at = i;
        }
    }
    SendDlgItemMessageA(dlg, ID_CONTROLLER, CB_SETCURSEL, at, 0);
}

static void m_serial_click(HWND dlg)
{
    char port[16];
    LRESULT p, c;

    p = SendDlgItemMessageA(dlg, ID_PORT, CB_GETCURSEL, 0, 0);
    c = SendDlgItemMessageA(dlg, ID_CONTROLLER, CB_GETCURSEL, 0, 0);
    if (p < 0 || c < 0 || c >= (LRESULT)M_CONTROLLERS ||
        SendDlgItemMessageA(dlg, ID_PORT, CB_GETLBTEXTLEN, p, 0) >=
            (LRESULT)sizeof port ||
        SendDlgItemMessageA(dlg, ID_PORT, CB_GETLBTEXT, p, (LPARAM)port) ==
            CB_ERR) {
        return;
    }
    s9x_serial_choose(m_choice, IsDlgButtonChecked(dlg, ID_SERIAL) == BST_CHECKED,
                      port, m_controllers[c]);
}

static void m_serial_state(HWND dlg)
{
    char port[8], controller[16];
    int on, usable;
    const char *why = s9x_serial_why(m_choice);

    s9x_serial_row(m_choice, &on, &usable, port, controller);
    SetDlgItemTextA(dlg, ID_SERIAL_WHY, why ? why : "");
    CheckDlgButton(dlg, ID_SERIAL, on);
    EnableWindow(GetDlgItem(dlg, ID_SERIAL), usable);
    EnableWindow(GetDlgItem(dlg, ID_PORT), usable && on);
    EnableWindow(GetDlgItem(dlg, ID_CONTROLLER), usable && on);
}

static void m_devices_init(HWND dlg, void *ctx)
{
    (void)ctx;
    m_lists(dlg);
    m_serial_state(dlg);
}

static void m_devices_command(HWND dlg, int id, int code, void *ctx)
{
    (void)ctx;
    if ((id == ID_SERIAL && code == BN_CLICKED) ||
        ((id == ID_PORT || id == ID_CONTROLLER) && code == CBN_SELCHANGE &&
         IsDlgButtonChecked(dlg, ID_SERIAL) == BST_CHECKED)) {
        m_serial_click(dlg);
        m_serial_state(dlg);
    }
}

static unsigned m_devices_rows(void *ctx, struct setupwiz_row *rows, unsigned most)
{
    static struct s9x_conn row;
    unsigned n;

    (void)ctx;
    for (n = 0; n < most && (int)n < s9x_conn_count(m_choice); n++) {
        s9x_conn_row(m_choice, (int)n, &row);
        rows[n].name[0] = rows[n].state[0] = rows[n].detail[0] = '\0';
        m_cat(rows[n].name, sizeof rows[n].name, row.label);
        if (row.found >= 0) {
            m_cat(rows[n].state, sizeof rows[n].state, row.found ? "Found" : "Not found");
        }
        m_cat(rows[n].detail, sizeof rows[n].detail, row.detail);
        rows[n].on = row.on;
        rows[n].enabled = row.usable;
    }
    {
        static struct s9x_untried untried;
        int i;
        for (i = 0; n < most && i < s9x_untried_count(m_choice); i++, n++) {
            s9x_untried_row(m_choice, i, &untried);
            rows[n].name[0] = rows[n].state[0] = rows[n].detail[0] = '\0';
            m_cat(rows[n].name, sizeof rows[n].name, untried.label);
            if (untried.found >= 0) {
                m_cat(rows[n].state, sizeof rows[n].state, untried.found ? "Found" : "Not found");
            }
            m_cat(rows[n].detail, sizeof rows[n].detail, untried.description);
            rows[n].on = untried.on;
            rows[n].enabled = untried.usable;
        }
    }
    return n;
}

static void m_devices_toggle(void *ctx, unsigned row, int on)
{
    (void)ctx;
    if ((int)row < s9x_conn_count(m_choice)) {
        s9x_conn_toggle(m_choice, (int)row, on);
    } else {
        s9x_untried_choose(m_choice, (int)row - s9x_conn_count(m_choice), on);
    }
}

/* The engine holds each click already: the page never asks for a new plan
   here, only refuses a choice it cannot take. */
static int m_devices_changed(HWND dlg, void *ctx)
{
    const char *why = s9x_choice_refusal(m_choice);

    (void)ctx;
    if (why != NULL) {
        MessageBoxA(dlg, why, M_TITLE, MB_OK | MB_ICONINFORMATION);
        return -1;
    }
    return 0;
}

static int m_choose(void *ctx, struct s9x_eng *e)
{
    static struct setupwiz_devices devices;
    struct setupwiz_request request;

    (void)ctx;
    m_choice = e;
    m.chose = 1;
    s9x_conn_mode(e);
    devices.context = NULL;
    devices.init = m_devices_init;
    devices.command = m_devices_command;
    devices.rows = m_devices_rows;
    devices.toggle = m_devices_toggle;
    devices.changed = m_devices_changed;
    devices.serial_box = ID_SERIAL;
    m_request(&request, SETUPWIZ_CHOOSE, "");
    request.devices = &devices;
    return setupwiz_show(&request) == SETUPWIZ_OK;
}

/* Record 0011 section 3: restart only after an explicit answer, and an
   unattended run always leaves the restart to its caller. The answer is
   taken on the Finish page, with the result. */
static int m_ask_restart(void *ctx, const char *why)
{
    (void)ctx;
    (void)why;
    if (!m.console) {
        m.offer_restart = 1;
    }
    return 0;
}

/* ---- the facts the engine needs first ---- */

static void m_copy(char *out, unsigned size, const char *s)
{
    out[0] = '\0';
    m_cat(out, size, s);
}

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
    char want[S9X_PATH];
    HKEY key;
    DWORD type = 0;
    DWORD size;
    UINT n;
    DWORD k;

    env->windir[0] = env->sysdir[0] = env->kitdir[0] = '\0';
    env->kitroot[0] = env->version_number[0] = '\0';
    env->usb_screens_95 = S9X_USB_SCREENS_95;
    env->usb_screens_me = S9X_USB_SCREENS_ME;
    env->installed_copy = 0;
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
    want[0] = '\0';
    m_cat(want, sizeof want, env->sysdrive);
    m_cat(want, sizeof want, "\\RDCHID");
    env->installed_copy = m_same(env->kitdir, want);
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
    ui.asks = m_asks;
    ui.ask_restart = m_ask_restart;
    ui.choose = m_choose;
    ui.open = m_open;
    /* The check of the first start has a box of its own, not the Finish page. */
    ui.window = !m.console && opt.verify != 1;

    result = s9x_run(&sys, &env, &opt, &ui);

    m_log_line(&ui);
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
            struct setupwiz_request request;
            int answered;

            m_request(&request, SETUPWIZ_FINISH, m.text);
            request.restart = m.offer_restart;
            answered = setupwiz_show(&request);
            if (answered == SETUPWIZ_RESTART) {
                m.restart = 1;
            } else if (answered == SETUPWIZ_ERROR) {
                MessageBoxA(NULL, m.text, M_TITLE, MB_OK | MB_SETFOREGROUND | icon);
            }
        }
    }
    setupwiz_close();
    if (m.text != NULL) {
        HeapFree(GetProcessHeap(), 0, m.text);
    }
    /* Only after the user's yes, and only once everything is written. */
    if (m.restart && !opt.yes && !opt.list) {
        ExitWindowsEx(EWX_REBOOT, 0);
    }
    ExitProcess((UINT)result);
}
