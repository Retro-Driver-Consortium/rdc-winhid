/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * monwheel.c - Windows 95's mouse class passes no wheel on, so the hosted touch drivers offer
 * it over the control RDCHCTL_WHEEL_WAIT, and the status program scrolls (design record 0034,
 * section 7). rdc-winwdm's gateway takes synchronous controls only: one thread for each
 * driver waits there. The driver answers after a second at the latest, with no detents when
 * there were none, so that a wait keeps neither the gateway nor this program's end waiting.
 */
#include "montray.h"
#include "monwheel.h"
#include "monscroll.h"
#include "../winregdword.h"
#include "rdchctl.h"
#include "rdchset.h"

#define WM_WHEEL    (WM_USER + 85)      /* wParam: vertical, lParam: detents */
#define RETRY_MS    2000                /* a driver that is not there is looked for this often */
#define PAUSE_MS    250                 /* after an empty answer that came at once */

static const char *const drivers[] = { "RdcTPad", "RdcTouch" };
#define DRIVERS (sizeof drivers / sizeof drivers[0])

static HANDLE threads[DRIVERS], stop;
static HWND window;
static DWORD wheel_lines = RDC_SET_WheelLines_DEFAULT;
static DWORD wheel_target = RDC_SET_WheelTarget_DEFAULT;

static int stopped(DWORD ms)
{
    return WaitForSingleObject(stop, ms) != WAIT_TIMEOUT;
}

static int offers_wheel(HANDLE handle)
{
    DWORD reply[3], got;

    return DeviceIoControl(handle, RDCHCTL_GET_VERSION, NULL, 0, reply, sizeof reply, &got, NULL) &&
           got >= 2 * sizeof(DWORD) &&
           (reply[1] & (RDCHCAP_VALID | RDCHCAP_WHEEL_WAIT)) == (RDCHCAP_VALID | RDCHCAP_WHEEL_WAIT);
}

/* Until the driver goes or the program ends. */
static void read_wheel(HANDLE handle)
{
    LONG detents[2];
    DWORD got, start;

    while (!stopped(0)) {
        start = GetTickCount();
        got = 0;
        if (!DeviceIoControl(handle, RDCHCTL_WHEEL_WAIT, NULL, 0, detents, sizeof detents, &got, NULL))
            return;
        if (got >= sizeof(LONG) && detents[0]) PostMessageA(window, WM_WHEEL, TRUE, detents[0]);
        if (got == sizeof detents && detents[1]) PostMessageA(window, WM_WHEEL, FALSE, detents[1]);
        if (!got && GetTickCount() - start < PAUSE_MS && stopped(PAUSE_MS)) return;
    }
}

static DWORD WINAPI wheel_thread(void *param)
{
    HANDLE handle;
    DWORD error;

    do {
        handle = mon_gate_open((const char *)param, &error);
        if (handle != INVALID_HANDLE_VALUE) {
            if (offers_wheel(handle)) read_wheel(handle);
            CloseHandle(handle);
        }
    } while (!stopped(RETRY_MS));
    return 0;
}

/* Windows 98 and Me have a wheel of their own. */
void mon_wheel_start(HWND wnd, unsigned minor, HANDLE quit)
{
    unsigned i;
    DWORD id;

    if (minor >= 10) return;
    window = wnd;
    stop = quit;
    for (i = 0; i < DRIVERS; ++i)
        threads[i] = CreateThread(NULL, 0, wheel_thread, (void *)drivers[i], 0, &id);
}

/* The stop event is set. 0: a thread has not ended yet and may still use the event and the
   window, so they have to stay until the process ends. */
int mon_wheel_stop(void)
{
    unsigned i;
    int ended = 1;

    for (i = 0; i < DRIVERS; ++i) {
        if (!threads[i]) continue;
        if (WaitForSingleObject(threads[i], 3000) != WAIT_OBJECT_0) {
            ended = 0;
            continue;
        }
        CloseHandle(threads[i]);
        threads[i] = NULL;
    }
    return ended;
}

/* key: the user's settings, or NULL without any. */
void mon_wheel_settings(HKEY key)
{
    DWORD lines = RDC_SET_WheelLines_DEFAULT, target = RDC_SET_WheelTarget_DEFAULT;

    if (key) {
        lines = ReadDword(key, RDC_SET_WheelLines, lines);
        target = ReadDword(key, RDC_SET_WheelTarget, target);
    }
    if (lines < RDC_SET_WheelLines_MIN) lines = RDC_SET_WheelLines_MIN;
    if (lines > RDC_SET_WheelLines_MAX) lines = RDC_SET_WheelLines_MAX;
    wheel_lines = lines;
    wheel_target = target == 1;
}

int mon_wheel_message(UINT msg, WPARAM wp, LPARAM lp)
{
    POINT pos;
    HWND start;

    if (msg != WM_WHEEL) return 0;
    if (wheel_target) start = FocusStart();
    else start = GetCursorPos(&pos) ? WindowFromPoint(pos) : NULL;
    PostScroll(start, (LONG)lp, wp != 0, wheel_lines);
    return 1;
}
