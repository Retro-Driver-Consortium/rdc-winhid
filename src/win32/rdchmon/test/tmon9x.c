/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The 9x tray's /EXIT as Setup runs it, with the window, queue, clock and
 * process exit replaced. */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#define TRAY ((HWND)0x7173)
#define PAUSE ((HANDLE)0x7174)
static int running, have_event, exit_arg, status_arg;
static unsigned accept_at, posts, pauses, clock_ms, exit_seen, failures;
static jmp_buf exited;

static HWND WINAPI fake_find(LPCSTR cls, LPCSTR title)
{
    (void)cls;
    (void)title;
    return running ? TRAY : NULL;
}

static BOOL WINAPI fake_post(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)wp;
    (void)lp;
    if (wnd != TRAY || msg != WM_CLOSE) return FALSE;
    return ++posts >= accept_at;
}

static DWORD WINAPI fake_ticks(void) { return clock_ms; }

static DWORD WINAPI fake_wait(HANDLE handle, DWORD ms)
{
    if (handle != PAUSE) return WaitForSingleObject(handle, ms);
    ++pauses;
    clock_ms += ms;
    return WAIT_TIMEOUT;
}

static HANDLE WINAPI fake_event(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL initial, LPCSTR name)
{
    (void)sa;
    (void)manual;
    (void)initial;
    (void)name;
    return have_event ? PAUSE : NULL;
}

static BOOL WINAPI fake_close(HANDLE handle)
{
    return handle == PAUSE || CloseHandle(handle);
}

/* The two values that keep the program without a tray view, and the start
 * of a tray that would follow. */
static int show_there, quick_there;
static DWORD show_value, quick_value, fake_version, kept;
static DWORD tray_starts, wheel_starts, key_set, waits;

static LONG WINAPI fake_open(HKEY parent, LPCSTR name, DWORD options, REGSAM access, PHKEY key)
{
    (void)parent; (void)name; (void)options; (void)access;
    *key = (HKEY)0x7175;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_query(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data,
                              LPDWORD size)
{
    int show = !strcmp(name, "ShowStatus");

    (void)key; (void)reserved;
    if (show ? !show_there : (strcmp(name, "QuickSaveKey") || !quick_there))
        return ERROR_FILE_NOT_FOUND;
    *type = REG_DWORD;
    *size = sizeof(DWORD);
    memcpy(data, show ? &show_value : &quick_value, sizeof(DWORD));
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_key_close(HKEY key) { (void)key; return ERROR_SUCCESS; }
static DWORD WINAPI fake_get_version(void) { return fake_version; }
static HANDLE WINAPI fake_mutex(LPSECURITY_ATTRIBUTES sa, BOOL owner, LPCSTR name)
{
    (void)sa; (void)owner; (void)name;
    SetLastError(0);
    return PAUSE;
}

static ATOM WINAPI fake_class(const WNDCLASSA *cls) { (void)cls; return 1; }

static HWND WINAPI fake_window(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y,
                               int width, int height, HWND parent, HMENU menu, HINSTANCE inst,
                               LPVOID param)
{
    (void)ex; (void)cls; (void)title; (void)style; (void)x; (void)y; (void)width;
    (void)height; (void)parent; (void)menu; (void)inst; (void)param;
    ++kept;
    return TRAY;
}

static UINT_PTR WINAPI fake_timer(HWND wnd, UINT_PTR id, UINT ms, TIMERPROC proc)
{
    (void)wnd; (void)ms; (void)proc;
    return id;
}

static BOOL WINAPI fake_get_message(LPMSG msg, HWND wnd, UINT first, UINT last)
{
    (void)msg; (void)wnd; (void)first; (void)last;
    ++waits;
    return FALSE;
}

static BOOL WINAPI fake_destroy(HWND wnd) { (void)wnd; return TRUE; }

static void WINAPI fake_exit(UINT code)
{
    exit_seen = code;
    longjmp(exited, 1);
}

#define FindWindowA fake_find
#define PostMessageA fake_post
#define GetTickCount fake_ticks
#define WaitForSingleObject fake_wait
#define CreateEventA fake_event
#define CloseHandle fake_close
#define ExitProcess fake_exit
#define RegOpenKeyExA fake_open
#define RegQueryValueExA fake_query
#define RegCloseKey fake_key_close
#define GetVersion fake_get_version
#define CreateMutexA fake_mutex
#define CreateWindowExA fake_window
#define RegisterClassA fake_class
#define SetTimer fake_timer
#define GetMessageA fake_get_message
#define DestroyWindow fake_destroy
#ifdef RDCH_MON9X_MUTANT
#include "mon9x-mutant.c"
#else
#include "../mon9x.c"
#endif
#undef DestroyWindow
#undef GetMessageA
#undef SetTimer
#undef RegisterClassA
#undef CreateWindowExA
#undef CreateMutexA
#undef GetVersion
#undef RegCloseKey
#undef RegQueryValueExA
#undef RegOpenKeyExA
#undef ExitProcess
#undef CloseHandle
#undef CreateEventA
#undef WaitForSingleObject
#undef GetTickCount
#undef PostMessageA
#undef FindWindowA

int mon_tray_argument(const char *arg)
{
    return (exit_arg && !strcmp(arg, "/EXIT")) || (status_arg && !strcmp(arg, "/STATUS"));
}
int mon_tray_message(UINT msg, WPARAM wp, LPARAM lp) { (void)msg; (void)wp; (void)lp; return 0; }
void mon_tray_key(DWORD setting) { key_set = setting; }
void mon_tray_tick(void) {}
void mon_tray_setting(HKEY key) { (void)key; }
void mon_tray_stop(void) {}
void mon_wheel_start(HWND wnd, unsigned minor, HANDLE quit) { (void)wnd; (void)minor; (void)quit; ++wheel_starts; }
void mon_wheel_settings(HKEY key) { (void)key; }
int mon_wheel_message(UINT msg, WPARAM wp, LPARAM lp) { (void)msg; (void)wp; (void)lp; return 0; }
static unsigned sound_starts, sound_ends;
static int sound_on;
int mon_sound_wanted(HKEY key) { (void)key; return sound_on; }
void mon_sound_setting(HKEY key) { (void)key; }
void mon_sound_start(HANDLE quit, int nine_x, int hosted) { (void)quit; sound_starts += nine_x && hosted == !HIBYTE(fake_version); }
void mon_sound_end(void) { ++sound_ends; }
static unsigned wheel_stops;
int mon_wheel_stop(void) { ++wheel_stops; return 1; }
void mon_tray_start(HWND wnd, HINSTANCE inst, unsigned major, unsigned minor, int show, HANDLE quit)
{
    (void)wnd; (void)inst; (void)major; (void)minor; (void)show; (void)quit;
    ++tray_starts;
}

static unsigned run_exit(int tray, int event, unsigned accept)
{
    running = tray;
    have_event = event;
    accept_at = accept;
    posts = pauses = clock_ms = 0;
    exit_seen = 99;
    exit_arg = 1;
    if (!setjmp(exited)) mon9x_start();
    exit_arg = 0;
    return exit_seen;
}

static void check(int ok, const char *name)
{
    if (!ok) ++failures;
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
}

/* 1: it starts its tray, wheel and hot key and waits for messages; 0: it
 * ends before its window; -1: anything between. minor: 0 is 95, 10 is 98. */
static int stays(unsigned minor, int has_show, DWORD show, int has_quick, DWORD quick, int status)
{
    fake_version = 4 | (minor << 8);
    show_there = has_show;
    show_value = show;
    quick_there = has_quick;
    quick_value = quick;
    have_event = 1;
    kept = tray_starts = wheel_starts = key_set = waits = 0;
    sound_starts = sound_ends = 0;
    exit_arg = 0;
    status_arg = status;
    if (!setjmp(exited)) mon9x_start();
    status_arg = 0;
    if (!kept && !tray_starts && !wheel_starts && !waits) return 0;
    return kept == 1 && tray_starts == 1 && wheel_starts == 1 && waits == 1 &&
           sound_starts == 1 && sound_ends == 1 &&
           key_set == (has_quick ? quick : 0) ? 1 : -1;
}

int main(void)
{
    check(run_exit(0, 1, 1) == 0 && !posts, "/EXIT returns 0 when no tray runs");
    check(run_exit(1, 1, 1) == 0 && posts == 1 && !pauses, "/EXIT returns 0 once WM_CLOSE is queued");
    check(run_exit(1, 1, 4) == 0 && posts == 4 && pauses == 3, "/EXIT retries a full queue");
    check(run_exit(1, 1, 1000) == 1 && posts == 51 && pauses == 50,
          "/EXIT returns 1 when the queue stays full");
    check(run_exit(1, 0, 1000) == 1 && posts == 1, "/EXIT without a pause event reports a failed post");
    check(run_exit(1, 0, 1) == 0 && posts == 1, "/EXIT without a pause event still posts");
    stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    check(!tray_proc(NULL, WM_ENDSESSION, 0, 0) && !wheel_stops && WaitForSingleObject(stop, 0) == WAIT_TIMEOUT,
          "a session end that was refused stops nothing");
    check(!tray_proc(NULL, WM_ENDSESSION, 1, 0) && wheel_stops == 1 && WaitForSingleObject(stop, 0) == WAIT_OBJECT_0,
          "a session end waits for the wheel threads");
    running = 0;
    check(stays(10, 0, 0, 0, 0, 0) == 1, "98 stays with the icon shown by default");
    check(stays(10, 1, 0, 0, 0, 0) == 0, "98 ends at once with the icon off and no hot key");
    check(stays(90, 1, 0, 1, 0, 0) == 0, "Me ends at once with the hot key off");
    check(stays(10, 1, 0, 1, 2, 0) == 1, "98 stays for the quick-save key");
    check(stays(0, 1, 0, 0, 0, 0) == 1, "95 stays for its wheel with the icon off");
    sound_on = 1;
    check(stays(10, 1, 0, 0, 0, 0) == 1, "98 stays for the sound of touches");
    sound_on = 0;
    check(stays(10, 1, 0, 0, 0, 1) == 1, "/STATUS stays with the icon off");
    return failures != 0;
}
