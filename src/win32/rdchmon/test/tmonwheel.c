/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The wheel threads of the 95 tray, with the gateway, the clock, the waits
 * and the windows replaced. The first thread runs inside mon_wheel_start. */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "rdchctl.h"

#define TRAY ((HWND)0x7173)
#define QUIT ((HANDLE)0x7174)
#define GATE ((HANDLE)0x7175)
#define PAGE ((HWND)0x7176)
#define FOCUS ((HWND)0x7177)
#define THREAD ((HANDLE)0x7178)

struct answer { DWORD bytes; LONG v, h; DWORD ms; };
static const struct answer *script;
static unsigned answers, asked, opens, closes, left, started, waited, failures;
static DWORD clock_ms, caps;
static int has_gate, mdi, hung, stuck;
static unsigned mdi_asked;
static struct { HWND wnd; UINT msg; WPARAM wp; LPARAM lp; } posts[64];
static unsigned nposts;
static char opened[16];

HANDLE mon_gate_open(const char *name, DWORD *error)
{
    if (!opens++) strcpy(opened, name);
    *error = ERROR_FILE_NOT_FOUND;
    return has_gate ? GATE : INVALID_HANDLE_VALUE;
}

static BOOL WINAPI fake_control(HANDLE h, DWORD code, LPVOID in, DWORD in_size, LPVOID out, DWORD size,
                                LPDWORD got, LPOVERLAPPED block)
{
    LONG *d = (LONG *)out;
    const struct answer *a;

    (void)in; (void)in_size; (void)block;
    if (h != GATE) return FALSE;
    if (code == RDCHCTL_GET_VERSION) {
        d[0] = 0x100;
        d[1] = (LONG)caps;
        *got = 8;
        return TRUE;
    }
    if (code != RDCHCTL_WHEEL_WAIT || size != 8 || asked == answers) return FALSE;
    a = &script[asked++];
    clock_ms += a->ms;
    d[0] = a->v;
    d[1] = a->h;
    *got = a->bytes;
    return TRUE;
}

/* The program ends after so many waits for it. */
static DWORD WINAPI fake_wait(HANDLE h, DWORD ms)
{
    if (h == THREAD) return stuck ? WAIT_TIMEOUT : WAIT_OBJECT_0;
    if (h != QUIT || !left) return WAIT_OBJECT_0;
    --left;
    waited += ms;
    clock_ms += ms;
    return WAIT_TIMEOUT;
}

static HANDLE WINAPI fake_thread(LPSECURITY_ATTRIBUTES sa, DWORD stack, LPTHREAD_START_ROUTINE run, LPVOID param,
                                 DWORD flags, LPDWORD id)
{
    (void)sa; (void)stack; (void)flags; (void)id;
    if (!started++) run(param);
    return THREAD;
}

static BOOL WINAPI fake_close(HANDLE h) { if (h == GATE) ++closes; return TRUE; }
static DWORD WINAPI fake_ticks(void) { return clock_ms; }
static BOOL WINAPI fake_post(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (nposts < 64) {
        posts[nposts].wnd = wnd;
        posts[nposts].msg = msg;
        posts[nposts].wp = wp;
        posts[nposts].lp = lp;
    }
    ++nposts;
    return TRUE;
}
static BOOL WINAPI fake_cursor(LPPOINT p) { p->x = p->y = 5; return TRUE; }
static HWND WINAPI fake_at(POINT p) { (void)p; return PAGE; }
static HWND WINAPI fake_front(void) { return FOCUS; }
static DWORD WINAPI fake_owner(HWND w, LPDWORD pid) { (void)w; (void)pid; return GetCurrentThreadId(); }
static HWND WINAPI fake_focus(void) { return FOCUS; }
static LONG WINAPI fake_long(HWND w, int i) { (void)i; return mdi && w == PAGE ? 0 : WS_VSCROLL | WS_HSCROLL; }
static int WINAPI fake_class(HWND w, LPSTR text, int n)
{
    (void)n;
    strcpy(text, mdi && w == PAGE ? "MDIClient" : "Page");
    return (int)strlen(text);
}
static LRESULT WINAPI fake_ask(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT flags, UINT ms, LPDWORD result)
{
    (void)wp; (void)lp; (void)flags;
    if (w != PAGE || msg != WM_MDIGETACTIVE) return 0;
    ++mdi_asked;
    if (hung) {
        clock_ms += ms;
        return 0;
    }
    *result = (DWORD)FOCUS;
    return 1;
}
static HWND WINAPI fake_parent(HWND w) { (void)w; return NULL; }
static BOOL WINAPI fake_children(HWND w, WNDENUMPROC p, LPARAM l) { (void)w; (void)p; (void)l; return TRUE; }

#define DeviceIoControl fake_control
#define WaitForSingleObject fake_wait
#define CreateThread fake_thread
#define CloseHandle fake_close
#define GetTickCount fake_ticks
#define PostMessageA fake_post
#define GetCursorPos fake_cursor
#define WindowFromPoint fake_at
#define GetForegroundWindow fake_front
#define GetWindowThreadProcessId fake_owner
#define GetFocus fake_focus
#define GetWindowLongA fake_long
#define GetClassNameA fake_class
#define SendMessageTimeoutA fake_ask
#define GetParent fake_parent
#define EnumChildWindows fake_children
#ifdef RDCH_MONWHEEL_MUTANT
#include "monwheel-mutant.c"
#else
#include "../monwheel.c"
#endif

static void check(int ok, const char *name)
{
    if (!ok) ++failures;
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
}

static void run(const struct answer *a, unsigned n, unsigned waits, unsigned minor)
{
    script = a;
    answers = n;
    asked = opens = closes = started = waited = nposts = 0;
    left = waits;
    mon_wheel_start(TRAY, minor, QUIT);
    mon_wheel_stop();
}

int main(void)
{
    unsigned i;
    static const struct answer some[] = { { 8, 2, 0, 40 }, { 8, -3, 1, 40 }, { 0, 7, 7, 1000 }, { 4, 1, 9, 40 } };
    static const struct answer at_once[] = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
    static const struct answer slow[] = { { 0, 0, 0, 1000 }, { 0, 0, 0, 1000 }, { 0, 0, 0, 1000 } };

    has_gate = 1;
    caps = RDCHCAP_VALID | RDCHCAP_WHEEL_WAIT;
    run(some, 4, 100, 10);
    check(!started && !opens, "Windows 98 and Me start no wheel thread");
    run(some, 4, 5, 0);
    check(started == 2 && !strcmp(opened, "RdcTPad"), "Windows 95 starts a thread for each driver");
    check(nposts == 4 && posts[0].wnd == TRAY && posts[0].wp == 1 && posts[0].lp == 2 && posts[1].lp == -3 &&
          posts[2].wp == 0 && posts[2].lp == 1 && posts[3].wp == 1 && posts[3].lp == 1,
          "the detents go to the window, up and down and sideways");
    check(opens && closes == opens, "every handle is closed");
    run(at_once, 3, 4, 0);
    check(asked == 2 && waited == 2 * PAUSE_MS, "empty answers at once do not spin");
    run(slow, 3, 2, 0);
    check(asked == 2 && !waited, "after a full wait it asks again at once");
    caps = RDCHCAP_VALID;
    run(some, 4, 3, 0);
    check(!asked && opens == 4 && waited == 3 * RETRY_MS, "a driver without a wheel is asked for none");
    caps = RDCHCAP_VALID | RDCHCAP_WHEEL_WAIT;
    has_gate = 0;
    run(some, 4, 3, 0);
    check(!asked && !closes && waited == 3 * RETRY_MS, "a missing driver is looked for every two seconds");

    nposts = 0;
    mon_wheel_settings(NULL);
    check(mon_wheel_message(WM_WHEEL, TRUE, 2) && nposts == 7 && posts[0].wnd == PAGE && posts[0].msg == WM_VSCROLL &&
          posts[0].wp == SB_LINEUP && posts[6].wp == SB_ENDSCROLL, "two detents up are six lines and an end");
    nposts = 0;
    mon_wheel_message(WM_WHEEL, FALSE, -1);
    check(nposts == 4 && posts[0].msg == WM_HSCROLL && posts[0].wp == SB_LINELEFT, "a detent left is three lines left");
    nposts = 0;
    wheel_target = 1;
    mon_wheel_message(WM_WHEEL, TRUE, -1);
    check(nposts == 4 && posts[0].wnd == FOCUS && posts[0].wp == SB_LINEDOWN, "the focus is the target when so set");
    wheel_target = 0;
    mdi = 1;
    nposts = 0;
    mon_wheel_message(WM_WHEEL, TRUE, -1);
    check(nposts == 4 && posts[0].wnd == FOCUS, "an MDI program scrolls its active child");
    hung = 1;
    nposts = mdi_asked = 0;
    for (i = 0; i < 10; ++i) mon_wheel_message(WM_WHEEL, TRUE, -1);
    check(mdi_asked == 1 && !nposts, "one that hangs costs one wait, not one for each detent");
    hung = 0;
    clock_ms += 5000;
    mon_wheel_message(WM_WHEEL, TRUE, -1);
    check(mdi_asked == 2 && nposts == 4, "and is asked again later");
    mdi = 0;
    threads[0] = THREAD;
    stuck = 1;
    check(!mon_wheel_stop() && threads[0] == THREAD, "a thread that does not end keeps its handle, and the caller is told");
    stuck = 0;
    check(mon_wheel_stop() && !threads[0], "one that ends gives it back");
    check(!mon_wheel_message(WM_TIMER, 0, 0), "other messages are left");
    return failures != 0;
}
