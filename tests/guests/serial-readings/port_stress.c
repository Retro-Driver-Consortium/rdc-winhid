/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Opens LPT1 and COM2 without a pause, as other programs would, while RDCHID
 * closes and opens its own port again and again (record 0002, section 26.6).
 *   port_stress control   the ports alone, before RDCHID is installed
 *   port_stress reading   with RDCHID: CYCLES reloads with a changed setting
 *   port_stress force     with RDCHID serving: a forced restart during the opens
 *   port_stress stop      with RDCHID serving: a shutdown after the opens, because
 *                         Windows can stand still in a shutdown during opens
 *                         without RDCHID too
 * It owns a top-level window, so the broadcasts of a port open reach it. The
 * report goes to the emulator's debug console at 402h, not to a port. */
#include <windows.h>
#include <conio.h>
#include <stdarg.h>
#include "rdchctl.h"
#include "../../../src/core/touch/core/twproto.h"

#define KEY "Software\\RDC\\WinHid"
#define REPORT_PORT 0x402
#define HEADER 16
#define CYCLES 60
#define SERVE_LIMIT_MS 60000

static const char *const names[] = {"LPT1", "COM2"};
static DWORD opened[2], refused[2], error[2], longest;
static volatile LONG done, resting;
static CRITICAL_SECTION report;
static HANDLE device = INVALID_HANDLE_VALUE;

static void line(const char *format, ...)
{
    char text[256], *at;
    va_list args;
    va_start(args, format);
    wvsprintfA(text, format, args);
    va_end(args);
    lstrcatA(text, "\r\n");
    EnterCriticalSection(&report);
    for (at = text; *at; ++at) _outp(REPORT_PORT, (unsigned char)*at);
    LeaveCriticalSection(&report);
}

static void pump(void)
{
    MSG message;
    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&message);
}

/* One open of each port from the thread that owns the window. */
static void open_ports(void)
{
    int i;
    for (i = 0; i < 2; ++i) {
        DWORD start = GetTickCount(), took;
        HANDLE port = CreateFileA(names[i], GENERIC_WRITE | (i ? GENERIC_READ : 0), 0, NULL,
                                  OPEN_EXISTING, 0, NULL);
        if (port == INVALID_HANDLE_VALUE) {
            ++refused[i];
            /* The first error that is not a missing port stays. */
            if (!error[i] || error[i] == ERROR_FILE_NOT_FOUND) error[i] = GetLastError();
        } else {
            ++opened[i];
            CloseHandle(port);
        }
        took = GetTickCount() - start;
        if (took > longest) longest = took;
    }
    pump();
}

static DWORD control(DWORD code, unsigned op, unsigned char *reply, DWORD size)
{
    unsigned char in[HEADER + sizeof(struct tw_cmd)];
    struct tw_cmd cmd;
    DWORD got = 0, *header = (DWORD *)in;
    ZeroMemory(in, sizeof in);
    ZeroMemory(&cmd, sizeof cmd);
    header[0] = HEADER;
    header[1] = 1;
    cmd.magic = TW_MAGIC;
    cmd.op = (tw_u8)op;
    CopyMemory(in + HEADER, &cmd, sizeof cmd);
    if (!DeviceIoControl(device, code, in, sizeof in, reply, size, &got, NULL) || got < HEADER)
        return GetLastError() ? GetLastError() : (DWORD)-1;
    return ((DWORD *)reply)[3];
}

static BOOL wait_served(void)
{
    unsigned char reply[256];
    DWORD start = GetTickCount();
    while (GetTickCount() - start < SERVE_LIMIT_MS) {
        if (!control(RDCHCTL_TOUCH_810, 0, reply, sizeof reply)) return TRUE;
        Sleep(20);
    }
    return FALSE;
}

static BOOL select_port(const char *setting)
{
    HKEY key;
    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, KEY, 0, KEY_SET_VALUE, &key);
    if (result) return FALSE;
    result = RegSetValueExA(key, "SerialTouch", 0, REG_SZ, (const BYTE *)setting, lstrlenA(setting) + 1);
    RegCloseKey(key);
    return !result;
}

static DWORD WINAPI reload_port(void *unused)
{
    unsigned char reply[256];
    char original[80];
    DWORD size = sizeof original, type, result = 0, i, served;
    HKEY key;
    (void)unused;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, KEY, 0, KEY_QUERY_VALUE, &key) ||
        RegQueryValueExA(key, "SerialTouch", NULL, &type, (BYTE *)original, &size) || type != REG_SZ) {
        line("failed setting");
        done = 1;
        return 0;
    }
    RegCloseKey(key);
    line("setting %s", original);
    if (!wait_served()) {
        line("failed first-serve");
        done = 1;
        return 0;
    }
    line("served");
    for (i = 0; i <= CYCLES; ++i) {
        const char *setting = i == CYCLES ? original : i & 1 ? "COM1 9600 elo" : "COM1 19200 elo";
        if (!select_port(setting)) {
            line("failed registry %lu", i);
            break;
        }
        result = control(RDCHCTL_TOUCH_811, TWC_RELOAD, reply, sizeof reply);
        if (result) {
            line("failed reload %lu %lu", i, result);
            break;
        }
        /* The queued reload may still find the old port open. */
        Sleep(60 + i % 7 * 10);
        if (!wait_served()) {
            line("failed serve %lu", i);
            break;
        }
        /* Opens of the other thread between two services show that both run. */
        served = opened[0] + refused[0];
        if (i % 10 == 9) line("cycle %lu opens %lu", i + 1, served);
    }
    if (i <= CYCLES && !select_port(original)) line("failed restore");
    line("cycles %lu", i);
    done = 1;
    return 0;
}

static DWORD WINAPI leave_windows(void *flags)
{
    if (!wait_served()) {
        line("failed first-serve");
        return 0;
    }
    line("served");
    line("opens %lu %lu, com2 refused %lu error %lu", opened[0], opened[1], refused[1], error[1]);
    Sleep(3000);
    if (!wait_served()) {
        line("failed serve");
        return 0;
    }
    if ((DWORD)flags == EWX_SHUTDOWN) {
        done = 1;
        while (!resting) Sleep(10);
    }
    /* What Windows refuses after this line is its own forced restart. */
    line("exit %lu after %lu %lu opens, com2 refused %lu", (DWORD)flags, opened[0], opened[1],
         refused[1]);
    if (!ExitWindowsEx((UINT)(DWORD)flags, 0)) line("failed exit %lu", GetLastError());
    return 0;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR args, int show)
{
    WNDCLASSA cls;
    DWORD id, start = GetTickCount(), last = start;
    BOOL reading = !lstrcmpA(args, "reading"), force = !lstrcmpA(args, "force"),
         stop = !lstrcmpA(args, "stop");
    (void)previous;
    (void)show;
    InitializeCriticalSection(&report);
    line("ports %s", args);
    ZeroMemory(&cls, sizeof cls);
    cls.lpfnWndProc = DefWindowProcA;
    cls.hInstance = instance;
    cls.lpszClassName = "RdcPortStress";
    if (!RegisterClassA(&cls) ||
        !CreateWindowExA(0, cls.lpszClassName, "", WS_POPUP, 0, 0, 10, 10, NULL, NULL, instance, NULL)) {
        line("failed window %lu", GetLastError());
        return 1;
    }
    if (reading || force || stop) {
        device = CreateFileA("\\\\.\\RDCHID", 0, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (device == INVALID_HANDLE_VALUE) {
            line("failed vxd %lu", GetLastError());
            return 1;
        }
    }
    if (reading) {
        if (!CreateThread(NULL, 0, reload_port, NULL, 0, &id)) return 1;
    } else if (force || stop) {
        DWORD flags = force ? EWX_REBOOT | EWX_FORCE : EWX_SHUTDOWN;
        if (!CreateThread(NULL, 0, leave_windows, (void *)flags, 0, &id)) return 1;
    }
    while (reading ? !done : force || stop ? GetTickCount() - start < 120000 : GetTickCount() - start < 5000) {
        if (stop && done) {
            resting = 1;
            pump();
            Sleep(10);
            continue;
        }
        open_ports();
        if (GetTickCount() - last >= 10000) {
            last = GetTickCount();
            line("alive %lu %lu", opened[0], opened[1]);
        }
    }
    line("lpt1 opened %lu refused %lu error %lu", opened[0], refused[0], error[0]);
    line("com2 opened %lu refused %lu error %lu", opened[1], refused[1], error[1]);
    line("longest %lu ms", longest);
    line("ports-end");
    return 0;
}
