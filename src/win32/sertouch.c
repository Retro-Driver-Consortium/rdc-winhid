/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WINVER 0x0500
#define _WIN32_WINNT 0x0500
#include "sertouch.h"
#include "rdchdiag.h"
#include "rdchset.h"

static void clear(void *bytes, unsigned n)
{
    volatile BYTE *p = bytes;
    while (n--) *p++ = 0;
}

void ser_touch_close(struct serial_port *p)
{
    if (p->handle) {
        if (p->restore) {
            SetCommState(p->handle, &p->prior_dcb);
            SetCommTimeouts(p->handle, &p->prior_timeouts);
        }
        CloseHandle(p->handle);
    }
    if (p->claim) {
        ReleaseMutex(p->claim);
        CloseHandle(p->claim);
    }
    clear(p, sizeof *p);
}

enum port_result ser_touch_open(struct serial_port *p, unsigned number, tw_u32 rate,
                                DWORD (*claim)(const char *, HANDLE *))
{
    char name[32];
    DWORD error;
    DCB dcb;
    COMMTIMEOUTS timeouts;

    wsprintfA(name, "Global\\RdcHidSerialCOM%u", number);
    error = claim(name, &p->claim);
    if (error != ERROR_SUCCESS) {
        p->error = error;
        return error == ERROR_ACCESS_DENIED || error == ERROR_BUSY ? PORT_BUSY : PORT_FAILED;
    }
    wsprintfA(name, "\\\\.\\COM%u", number);
    p->handle = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                            FILE_FLAG_OVERLAPPED, NULL);
    if (p->handle == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        p->handle = NULL;
        ser_touch_close(p);
        p->error = error;
        return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED ||
               error == ERROR_BUSY ? PORT_BUSY : PORT_FAILED;
    }
    p->prior_dcb.DCBlength = sizeof p->prior_dcb;
    if (!GetCommState(p->handle, &p->prior_dcb) || !GetCommTimeouts(p->handle, &p->prior_timeouts)) {
        error = GetLastError();
        ser_touch_close(p);
        p->error = error;
        return PORT_FAILED;
    }
    p->restore = 1;
    clear(&dcb, sizeof dcb);
    dcb.DCBlength = sizeof dcb;
    dcb.BaudRate = rate;
    dcb.fBinary = TRUE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    clear(&timeouts, sizeof timeouts);
    timeouts.ReadIntervalTimeout = MAXDWORD;
    if (!SetCommState(p->handle, &dcb) || !SetCommTimeouts(p->handle, &timeouts) ||
        !PurgeComm(p->handle, PURGE_RXCLEAR)) {
        error = GetLastError();
        ser_touch_close(p);
        p->error = error;
        return PORT_FAILED;
    }
    return PORT_OPEN;
}

void ser_touch_cancel(HANDLE handle, OVERLAPPED *reading, int *pending,
                      ser_cancel_fn cancel)
{
    DWORD done;

    if (!*pending) return;
    cancel(handle);
    GetOverlappedResult(handle, reading, &done, TRUE);
    *pending = 0;
}

int ser_touch_read(HANDLE handle, OVERLAPPED *reading, int *pending,
                   BYTE *bytes, DWORD size, int purge, int *empty, DWORD *n, DWORD *errors,
                   ser_cancel_fn cancel)
{
    COMSTAT stats;

    if (empty) {
        *empty = 0;
        if (*pending) {
            cancel(handle);
            if (!GetOverlappedResult(handle, reading, n, TRUE)) {
                if (GetLastError() != ERROR_OPERATION_ABORTED) return 0;
                *n = (DWORD)reading->InternalHigh;  /* taken before the cancellation */
            }
            *pending = 0;
        }
    }
    if (!ClearCommError(handle, errors, &stats)) return 0;
    if (*errors || purge) {
        /* The driver cannot identify which bytes in this batch were affected. */
        ser_touch_cancel(handle, reading, pending, cancel);
        clear(bytes, size);
        *n = 0;
        return PurgeComm(handle, PURGE_RXCLEAR) != 0;
    }
    if (empty) {
        *empty = !*n && !stats.cbInQue;
        return 1;
    }
    if (*pending) {
        if (!GetOverlappedResult(handle, reading, n, FALSE))
            return GetLastError() == ERROR_IO_INCOMPLETE;
        *pending = 0;
    } else {
        ResetEvent(reading->hEvent);
        if (!ReadFile(handle, bytes, size, n, reading)) {
            *pending = GetLastError() == ERROR_IO_PENDING;
            return *pending;
        }
    }
    return 1;
}

static int send_key(struct ser_touch_sink *sink, unsigned scan, DWORD flags)
{
    INPUT input;
    clear(&input, sizeof input);
    input.type = INPUT_KEYBOARD;
    input.ki.wScan = (WORD)(scan & 0xff);
    input.ki.dwFlags = flags | KEYEVENTF_SCANCODE | ((scan & 0x100) ? KEYEVENTF_EXTENDEDKEY : 0);
    input.ki.dwExtraInfo = 0x5244484dUL;
    return sink->send(1, &input, sizeof input) == 1;
}

static int send_mouse(struct ser_touch_sink *sink, LONG x, LONG y, DWORD flags, DWORD data)
{
    INPUT input;
    clear(&input, sizeof input);
    input.type = INPUT_MOUSE;
    input.mi.dx = x;
    input.mi.dy = y;
    input.mi.dwFlags = flags;
    input.mi.mouseData = data;
    input.mi.dwExtraInfo = 0x5244484dUL;
    return sink->send(1, &input, sizeof input) == 1;
}

int ser_touch_sink_init(struct ser_touch_sink *sink, int horizontal)
{
    HMODULE user = GetModuleHandleA("user32.dll");
    clear(sink, sizeof *sink);
    sink->send = (ser_input_fn)GetProcAddress(user, "SendInput");
    sink->metrics = (ser_metrics_fn)GetProcAddress(user, "GetSystemMetrics");
    sink->scale = (ser_scale_fn)GetProcAddress(GetModuleHandleA("kernel32.dll"), "MulDiv");
    sink->horizontal = horizontal;
    return sink->send != NULL;
}

static DWORD absolute_position(struct ser_touch_sink *sink, LONG *x, LONG *y)
{
    int left, top, width, height, primary_width, primary_height;

    if (!sink->metrics || !sink->scale) return 0;
    left = sink->metrics(SM_XVIRTUALSCREEN);
    top = sink->metrics(SM_YVIRTUALSCREEN);
    width = sink->metrics(SM_CXVIRTUALSCREEN);
    height = sink->metrics(SM_CYVIRTUALSCREEN);
    primary_width = sink->metrics(SM_CXSCREEN);
    primary_height = sink->metrics(SM_CYSCREEN);
    if (width < 2 || height < 2 || primary_width < 1 || primary_height < 1)
        return 0;
    /* The capture targets and fitted coordinates refer to the primary screen. */
    *x = sink->scale(sink->scale(*x, primary_width - 1, 65535) - left, 65535, width - 1);
    *y = sink->scale(sink->scale(*y, primary_height - 1, 65535) - top, 65535, height - 1);
    return MOUSEEVENTF_VIRTUALDESK;
}

void ser_touch_emit(struct ser_touch_sink *sink, const struct tw_out *out, int releasing)
{
    static const DWORD down[] = {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_MIDDLEDOWN};
    static const DWORD up[] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_MIDDLEUP};
    DWORD flags = 0;
    LONG x = 0, y = 0;
    unsigned i, bit;

    if (!sink->send) return;
    if (!releasing && (out->flags & TW_OUT_ABS)) {
        x = out->x;
        y = out->y;
        flags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE | absolute_position(sink, &x, &y);
    } else if (!releasing && (out->flags & TW_OUT_REL)) {
        flags = MOUSEEVENTF_MOVE;
        x = out->dx;
        y = out->dy;
    }
    if (sink->key && sink->key != out->key &&
        send_key(sink, tw_key_scan(sink->key), KEYEVENTF_KEYUP))
        sink->key = 0;
    for (bit = 1; bit <= TW_KEY_WIN; bit <<= 1)
        if (((out->keys ^ sink->modifiers) & bit) &&
            send_key(sink, tw_mod_scan(bit), out->keys & bit ? 0 : KEYEVENTF_KEYUP))
            sink->modifiers ^= bit;
    if (out->key && !sink->key && send_key(sink, tw_key_scan(out->key), 0))
        sink->key = out->key;
    for (i = 0; i < 3; ++i)
        if ((out->buttons ^ sink->buttons) & (1U << i))
            flags |= (out->buttons & (1U << i)) ? down[i] : up[i];
    if (flags && send_mouse(sink, x, y, flags, 0)) sink->buttons = out->buttons;
    if (out->wheel) send_mouse(sink, 0, 0, MOUSEEVENTF_WHEEL, (DWORD)((LONG)out->wheel * 120));
    if (out->hwheel && sink->horizontal)
        send_mouse(sink, 0, 0, 0x1000, (DWORD)((LONG)out->hwheel * 120));
}

static DWORD setting_dword(HKEY key, const char *name, DWORD fallback, DWORD min, DWORD max)
{
    DWORD value, size = sizeof value, type;
    if (key && RegQueryValueExA(key, name, NULL, &type, (BYTE *)&value, &size) == ERROR_SUCCESS &&
        size == sizeof value && type == REG_DWORD && value >= min && value <= max)
        return value;
    return fallback;
}

int ser_touch_config(DWORD view, struct tw_config *cfg)
{
    static const struct {
        const char *name, *core;
        DWORD fallback, min, max;
    } rows[] = { RDC_SET_AGENT_TOUCH };
    HKEY key = NULL;
    DWORD value, enabled;
    unsigned i;
    int no_hold = 0;

    clear(cfg, sizeof *cfg);
    tw_config_default(cfg);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\RDC\\WinHid", 0,
                      KEY_QUERY_VALUE | view, &key) != ERROR_SUCCESS) key = NULL;
    for (i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        value = setting_dword(key, rows[i].name, rows[i].fallback, rows[i].min, rows[i].max);
        if (!lstrcmpA(rows[i].name, RDC_SET_TouchHoldTime) && value < 200) {
            no_hold = !value;
            value = rows[i].fallback;
        }
        if (!lstrcmpA(rows[i].name, RDC_SET_TouchRotation) && value % 90) value = rows[i].fallback;
        tw_config_set(cfg, rows[i].core, (tw_s32)value);
    }
    if (no_hold) cfg->flags &= (tw_u16)~TWF_HOLD;
    enabled = setting_dword(key, RDC_SET_TouchEnable, RDC_SET_TouchEnable_DEFAULT,
                            RDC_SET_TouchEnable_MIN, RDC_SET_TouchEnable_MAX);
    if (key) RegCloseKey(key);
    return enabled != 0;
}

#define SERIAL_RETRY_MS 2000UL
#define SERIAL_LIMIT_MS 60000UL

void ser_touch_failed(struct ser_touch_retry *retry, DWORD now, unsigned port, DWORD error)
{
    if (!retry->reason) {
        retry->start = now;
        retry->reason = RDCH_REASON_SERIAL_NO_ANSWER;
        retry->limit = SERIAL_LIMIT_MS;
        retry->flags = RDCH_RF_F_RETRYING;
    }
    retry->last = now;
    retry->detail = port;
    retry->error = error;
    ++retry->attempts;
    retry->waited = now - retry->start;
}

int ser_touch_due(struct ser_touch_retry *retry, DWORD now)
{
    if (!retry->reason) return 1;
    if (!(retry->flags & RDCH_RF_F_RETRYING)) return 0;
    retry->waited = now - retry->start;
    if (retry->waited >= retry->limit) {
        retry->flags &= ~RDCH_RF_F_RETRYING;
        return 0;
    }
    return now - retry->last >= SERIAL_RETRY_MS;
}
