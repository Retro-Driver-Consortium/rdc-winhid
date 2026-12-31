/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "montray.h"
#include "monquick.h"
#include "monwheel.h"
#include "monsound.h"
#include "../winregdword.h"
#include "rdchset.h"

static const char class_name[] = "RdcHidMon";
static HANDLE stop;

struct exit_post {
    HWND wnd;
    HANDLE pause;
};

static int exit_post(void *ctx)
{
    return PostMessageA(((struct exit_post *)ctx)->wnd, WM_CLOSE, 0, 0) != 0;
}

static unsigned exit_now(void *ctx)
{
    (void)ctx;
    return GetTickCount();
}

static void exit_pause(void *ctx, unsigned ms)
{
    WaitForSingleObject(((struct exit_post *)ctx)->pause, ms);
}

/* Setup's /EXIT. 0 means no tray runs or WM_CLOSE is queued for it; the
 * tray and its quick-save child may still be closing. 1 means the queue
 * stayed full and the request was not delivered. */
static unsigned exit_code(void)
{
    struct exit_post e;
    int posted;

    e.wnd = FindWindowA(class_name, class_name);
    if (!e.wnd) return 0;
    e.pause = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!e.pause) return !exit_post(&e);
    posted = mon_quick_post(&e, exit_post, exit_now, exit_pause);
    CloseHandle(e.pause);
    return !posted;
}

void mon_zero(void *ptr, unsigned size)
{
    unsigned char *p = ptr;
    while (size--) *p++ = 0;
}

static void read_settings(void)
{
    DWORD setting = RDC_SET_QuickSaveKey_DEFAULT;
    HKEY key;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\RDC\\WinHid", 0,
                      KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        setting = ReadDword(key, RDC_SET_QuickSaveKey, setting);
        mon_wheel_settings(key);
        mon_tray_setting(key);
        mon_sound_setting(key);
        RegCloseKey(key);
    } else {
        mon_wheel_settings(NULL);
        mon_tray_setting(NULL);
        mon_sound_setting(NULL);
    }
    mon_tray_key(setting);
}

/* Record 0013, section 4: without the status icon the program stays only for
 * Windows 95's wheel (monwheel.c), for the quick-save key and for the sound
 * of touches (monsound.c). */
static int needed(unsigned minor)
{
    DWORD show = RDC_SET_ShowStatus_DEFAULT, quick = RDC_SET_QuickSaveKey_DEFAULT;
    int sound = 0;
    HKEY key;

    if (minor < 10) return 1;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\RDC\\WinHid", 0,
                      KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        show = ReadDword(key, RDC_SET_ShowStatus, show);
        quick = ReadDword(key, RDC_SET_QuickSaveKey, quick);
        sound = mon_sound_wanted(key);
        RegCloseKey(key);
    }
    return show != 0 || sound || (quick && quick <= RDC_SET_QuickSaveKey_MAX);
}

static LRESULT CALLBACK tray_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (mon_tray_message(msg, wp, lp) || mon_wheel_message(msg, wp, lp)) return 0;
    switch (msg) {
    case WM_TIMER:
        read_settings();
        mon_tray_tick();
        return 0;
    case WM_SETTINGCHANGE:
        read_settings();
        return 0;
    case WM_ENDSESSION:
        if (!wp) return 0;
        /* Windows may end the process once this returns: no wait is left behind. */
        SetEvent(stop);
        mon_wheel_stop();
        PostQuitMessage(0);
        return 0;
    case WM_CLOSE:
        SetEvent(stop);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

void __stdcall mon9x_start(void)
{
    HINSTANCE instance = GetModuleHandleA(NULL);
    DWORD version = GetVersion();
    int show = mon_status_argument();
    WNDCLASSA cls;
    MSG msg;
    HWND wnd;
    HANDLE mutex;
    int ended = 1;

    if (mon_tray_argument("/EXIT")) ExitProcess(exit_code());
    mutex = CreateMutexA(NULL, FALSE, class_name);
    if (!mutex) ExitProcess(1);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        wnd = FindWindowA(class_name, class_name);
        if (wnd && show)
            PostMessageA(wnd, RegisterWindowMessageA("RdcHidMonShowStatus"), 0, 0);
        CloseHandle(mutex);
        ExitProcess(0);
    }
    if (!show && !needed(HIBYTE(version))) {
        CloseHandle(mutex);
        ExitProcess(0);
    }

    mon_zero(&cls, sizeof cls);
    cls.hInstance = instance;
    cls.lpfnWndProc = tray_proc;
    cls.lpszClassName = class_name;
    wnd = RegisterClassA(&cls) ?
        CreateWindowExA(0, class_name, class_name, WS_POPUP, 0, 0, 0, 0,
                        NULL, NULL, instance, NULL) : NULL;
    stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (wnd && stop && SetTimer(wnd, 1, 250, NULL)) {
        mon_tray_start(wnd, instance, LOBYTE(version), HIBYTE(version), show, stop);
        read_settings();
        mon_sound_start(stop, 1, HIBYTE(version) < 10);
        mon_wheel_start(wnd, HIBYTE(version), stop);
        while (GetMessageA(&msg, NULL, 0, 0) > 0) DispatchMessageA(&msg);
        SetEvent(stop);
        mon_sound_end();
        ended = mon_wheel_stop();
        mon_tray_stop();
    }
    if (wnd && ended) DestroyWindow(wnd);
    if (stop && ended) CloseHandle(stop);
    CloseHandle(mutex);
    ExitProcess(0);
}
