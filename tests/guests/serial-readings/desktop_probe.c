/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <conio.h>
#include <stdarg.h>
#include "calib.h"
#include "rdchbind.h"
#include "rdchdiag.h"
#include "rdchctl.h"

#define ROOT "Software\\RDC\\WinHid"
#define SERIAL ROOT "\\Serial\\Parameters"
#define AGENT "C:\\RDCHMON.EXE"
#define DEBUG_PORT 0xe9

static HANDLE log_port = INVALID_HANDLE_VALUE;
static BOOL debug_port;
static int width, height;

static BOOL debug_port_ready(void)
{
    __try {
        /* MSVC 6 can sign-extend the byte returned by _inp. */
        return (unsigned char)_inp(DEBUG_PORT) == 0xe9;
    } __except (GetExceptionCode() == EXCEPTION_PRIV_INSTRUCTION ?
                EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return FALSE;
    }
}

static void write_log(const char *text, DWORD size)
{
    DWORD sent;
    if (log_port != INVALID_HANDLE_VALUE) {
        WriteFile(log_port, text, size, &sent, NULL);
    } else if (debug_port) {
        __try {
            while (size--)
                _outp(DEBUG_PORT, (unsigned char)*text++);
        } __except (GetExceptionCode() == EXCEPTION_PRIV_INSTRUCTION ?
                    EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
            debug_port = FALSE;
        }
    }
}

static void line(const char *format, ...)
{
    char text[256];
    va_list args;
    va_start(args, format);
    wvsprintfA(text, format, args);
    va_end(args);
    lstrcatA(text, "\r\n");
    write_log(text, lstrlenA(text));
}

static BOOL put(const char *path, const char *name, DWORD type,
                const void *data, DWORD size)
{
    HKEY key;
    LONG result = RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, 0,
                                  KEY_SET_VALUE, NULL, &key, NULL);
    if (result != ERROR_SUCCESS) return FALSE;
    result = RegSetValueExA(key, name, 0, type, data, size);
    if (result == ERROR_SUCCESS) result = RegFlushKey(key);
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

static BOOL copy(const char *directory, const char *name)
{
    char source[MAX_PATH], dest[MAX_PATH];
    wsprintfA(source, "%s%s", directory, name);
    GetSystemDirectoryA(dest, sizeof dest);
    lstrcatA(dest, "\\");
    lstrcatA(dest, name);
    return CopyFileA(source, dest, FALSE);
}

static BOOL spawn(char *command, PROCESS_INFORMATION *child)
{
    STARTUPINFOA startup;
    ZeroMemory(&startup, sizeof startup);
    startup.cb = sizeof startup;
    if (!CreateProcessA(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL,
                        &startup, child)) return FALSE;
    CloseHandle(child->hThread);
    return TRUE;
}

static BOOL install(const char *directory, BOOL nt)
{
    char command[MAX_PATH + 40], path[MAX_PATH], binding[RDCH_INI_ID_MAX + 1];
    PROCESS_INFORMATION child;
    DWORD result = 1;
    if (nt) {
        static const struct rdch_cal_point corners[] = {
            {0, 0}, {65535, 0}, {0, 65535}, {65535, 65535}
        };
#ifdef SDESK_SERIAL_AUTO
        /* No controller named: the agent finds it, then takes the same fit. */
        static const char selection[] = "COM1";
#else
        static const char selection[] = "COM1 9600 elo";
#endif
        struct rdch_cal_record fit = {0};
        rdch_u8 bytes[RDCH_SEAL_BYTES];
        unsigned ignored;
        fit.protocol = 1;
        fit.verified = 9600;
        fit.revision = 1;
        if (rdch_cal_fit_affine(&fit, corners, corners, 0, 0, &ignored) != RDCH_CAL_FIT_OK ||
            !rdch_cal_encode(bytes, sizeof bytes, &fit) ||
            !rdch_bind_serial(binding, sizeof binding, 1, RDCH_BIND_ELO)) return FALSE;
        wsprintfA(path, SERIAL "\\Calibration\\%s", binding);
        wsprintfA(command, "%sRDCHMON.EXE", directory);
        return CopyFileA(command, AGENT, FALSE) &&
            put(path, "TouchCalData", REG_BINARY, bytes, sizeof bytes) &&
            put(SERIAL, "SerialTouch", REG_SZ, selection, sizeof selection);
    }
    if (!copy(directory, "RDCHID.VXD") || !copy(directory, "RDCMOU.DRV") ||
        !copy(directory, "RDCWHL.EXE")) return FALSE;
    wsprintfA(command, "%sRDCSTAGE.EXE stage 1 0 0", directory);
    if (!spawn(command, &child)) return FALSE;
    if (WaitForSingleObject(child.hProcess, 30000) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &result);
    CloseHandle(child.hProcess);
    line("stage-exit %lu", result);
#ifdef SDESK_TRACE
    /* A diagnosis build: RDCHID's log also goes live to port E9h. */
    {
        DWORD level = 2;
        if (!put(ROOT, "Options", REG_SZ, "/D", sizeof "/D") ||
            !put(ROOT, "DebugLevel", REG_DWORD, &level, sizeof level)) return FALSE;
    }
#endif
#ifdef SDESK_SERIAL_OFF
    /* A diagnosis build: RDCHID loads with serial touch off. */
    return result == 0 && put(ROOT, "SerialTouch", REG_SZ, "", sizeof "");
#else
    return result == 0 && put(ROOT, "SerialTouch", REG_SZ, "COM1", sizeof "COM1");
#endif
}

static void vxd_log(void)
{
    static rdch_u8 bytes[RDCH_LG_SIZE + RDCH_HEAD_SIZE + RDCH_LOG_RING_SIZE];
    HANDLE device = CreateFileA("\\\\.\\RDCHID", 0, 0, NULL, OPEN_EXISTING, 0, NULL);
    DWORD got;
    unsigned i, offset, count;
    const unsigned sections[][2] = {
        {RDCH_LG_HEAD_OFFSET, RDCH_LG_HEAD_BYTES},
        {RDCH_LG_RING_OFFSET, RDCH_LG_RING_BYTES}
    };
    if (device == INVALID_HANDLE_VALUE) {
        line("vxd-absent %lu", GetLastError());
        return;
    }
    if (DeviceIoControl(device, RDCHCTL_GET_LOG, NULL, 0, bytes, sizeof bytes, &got, NULL) &&
        got >= RDCH_LG_SIZE && got <= sizeof bytes &&
        rdch_get32(bytes + RDCH_LG_DRIVER) == RDCH_DRV_VXD) {
        line("vxd-log-begin");
        for (i = 0; i < 2; ++i) {
            offset = rdch_get32(bytes + sections[i][0]);
            count = rdch_get32(bytes + sections[i][1]);
            if (offset <= got && count <= got - offset)
                write_log((const char *)bytes + offset, count);
        }
        line("\nvxd-log-end");
    } else line("vxd-log-error %lu", GetLastError());
    CloseHandle(device);
}

static int pixel(int raw, int extent)
{
    return MulDiv(raw, extent - 1, 4095);
}

static void target(HDC dc, int raw_x, int raw_y)
{
    int x = pixel(raw_x, width), y = pixel(raw_y, height);
    Ellipse(dc, x - 12, y - 12, x + 13, y + 13);
    MoveToEx(dc, x - 7, y, NULL);
    LineTo(dc, x + 8, y);
    MoveToEx(dc, x, y - 7, NULL);
    LineTo(dc, x, y + 8);
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    const char *event;
    PAINTSTRUCT paint;
    HDC dc;
    switch (msg) {
    case WM_PAINT:
        dc = BeginPaint(window, &paint);
        MoveToEx(dc, pixel(1000, width), pixel(1100, height), NULL);
        LineTo(dc, pixel(2800, width), pixel(2500, height));
        target(dc, 1000, 1100);
        target(dc, 1500, 1700);
        target(dc, 2800, 2500);
        EndPaint(window, &paint);
        return 0;
    case WM_MOUSEMOVE: event = "WM_MOUSEMOVE"; break;
    case WM_LBUTTONDOWN: event = "WM_LBUTTONDOWN"; break;
    case WM_LBUTTONUP: event = "WM_LBUTTONUP"; break;
    case WM_RBUTTONDOWN: event = "WM_RBUTTONDOWN"; break;
    case WM_RBUTTONUP: event = "WM_RBUTTONUP"; break;
    case WM_MBUTTONDOWN: event = "WM_MBUTTONDOWN"; break;
    case WM_MBUTTONUP: event = "WM_MBUTTONUP"; break;
    default: return DefWindowProcA(window, msg, wp, lp);
    }
    line("%s %d %d", event, (short)LOWORD(lp), (short)HIWORD(lp));
    return 0;
}

static BOOL sample(const char *phase)
{
    POINT point;
    MSG message;
    DWORD start = GetTickCount();
    if (!GetCursorPos(&point)) return FALSE;
    line("begin %s %ld %ld", phase, point.x, point.y);
    while (GetTickCount() - start < 6500) {
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageA(&message);
        Sleep(10);
    }
    if (!GetCursorPos(&point)) return FALSE;
    line("end %s %ld %ld", phase, point.x, point.y);
    return TRUE;
}

static BOOL probe(HINSTANCE instance, BOOL nt, BOOL control)
{
    WNDCLASSA cls;
    HWND window, shell;
    DWORD id = 0, start = GetTickCount();
    MSG message;
    PROCESS_INFORMATION child;
    BOOL ok;
    char agent[] = AGENT;

    /* The logon poller can run before Explorer creates the taskbar. */
    while (!(shell = FindWindowA("Shell_TrayWnd", NULL))) {
        if (GetTickCount() - start >= 30000) {
            SetLastError(ERROR_TIMEOUT);
            return FALSE;
        }
        Sleep(250);
    }
    line("desktop-shell");
    if (nt && !control) {
        if (!spawn(agent, &child)) return FALSE;
        Sleep(2500);
        window = FindWindowA("RdcHidMon", "RdcHidMon");
        if (window) GetWindowThreadProcessId(window, &id);
        CloseHandle(child.hProcess);
        if (id != child.dwProcessId) return FALSE;
        line("agent-active");
    } else if (nt) {
        if (FindWindowA("RdcHidMon", "RdcHidMon")) return FALSE;
        line("agent-absent");
    }
    width = GetSystemMetrics(SM_CXSCREEN);
    height = GetSystemMetrics(SM_CYSCREEN);
    line("screen %d %d", width, height);
    ZeroMemory(&cls, sizeof cls);
    cls.lpfnWndProc = window_proc;
    cls.hInstance = instance;
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.hCursor = LoadCursor(NULL, IDC_ARROW);
    cls.lpszClassName = "RdcSerialDesktopProbe";
    if (!RegisterClassA(&cls)) return FALSE;
    window = CreateWindowExA(WS_EX_TOPMOST, cls.lpszClassName, "", WS_POPUP | WS_VISIBLE,
                             0, 0, width, height, NULL, NULL, instance, NULL);
    if (!window) return FALSE;
    SetForegroundWindow(window);
    UpdateWindow(window);
    ok = SetCursorPos(width / 8, height / 8);
    Sleep(500);
    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&message);
    ok = ok && GetForegroundWindow() == window && sample("tap") && sample("drag");
    DestroyWindow(window);
    if (!nt) vxd_log();
    return ok;
}

/* Windows 95 restarts without EWX_FORCE, and the probe stays until Windows
 * ends it. After a forced restart whose caller returned at once the first
 * release stopped at a fatal exception 0E in KERNEL32. Its SHELL32 has no
 * restart that RUNDLL32 can call. */
static BOOL restart_95(void)
{
    DWORD version = GetVersion(), start;
    MSG message;
    if (!(version & 0x80000000UL) || LOBYTE(LOWORD(version)) != 4 || HIBYTE(LOWORD(version)))
        return FALSE;
    if (!ExitWindowsEx(EWX_REBOOT, 0)) {
        line("shutdown-error %lu", GetLastError());
        return TRUE;
    }
    start = GetTickCount();
    while (GetTickCount() - start < 120000) {
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageA(&message);
        Sleep(50);
    }
    return TRUE;
}

static void reboot_guest(BOOL nt)
{
    TOKEN_PRIVILEGES privilege;
    HANDLE token;
    if (nt && OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        privilege.PrivilegeCount = 1;
        privilege.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueA(NULL, SE_SHUTDOWN_NAME, &privilege.Privileges[0].Luid))
            AdjustTokenPrivileges(token, FALSE, &privilege, 0, NULL, NULL);
        CloseHandle(token);
    }
    if (restart_95())
        return;
    if (!ExitWindowsEx(EWX_REBOOT | EWX_FORCE, 0))
        line("shutdown-error %lu", GetLastError());
}

/* "os PLATFORM MAJOR.MINOR BUILD [CSD]": the judge checks it against the
 * profile. The 9x build number is the low word. */
static void report_os(void)
{
    OSVERSIONINFOA info;
    ZeroMemory(&info, sizeof info);
    info.dwOSVersionInfoSize = sizeof info;
    if (!GetVersionExA(&info)) {
        line("os-error %lu", GetLastError());
        return;
    }
    line("os %lu %lu.%lu %lu [%s]", info.dwPlatformId, info.dwMajorVersion, info.dwMinorVersion,
         info.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS ? info.dwBuildNumber & 0xffff : info.dwBuildNumber,
         info.szCSDVersion);
}

static int port_error(const char *port, const char *step)
{
    char error[64];
    wsprintfA(error, "%s %s failed (%lu)", port, step, GetLastError());
    MessageBoxA(NULL, error, "Serial probe", MB_OK);
    if (log_port != INVALID_HANDLE_VALUE) CloseHandle(log_port);
    return 1;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR args, int show)
{
    char directory[MAX_PATH], *name;
    BOOL nt = !(GetVersion() & 0x80000000UL), control;
    DCB state;
    COMMTIMEOUTS timeouts = {0};
    (void)previous;
    (void)show;
    control = !lstrcmpA(args, "control");
    if (!control && lstrcmpA(args, "reading")) return 1;
    if (nt) {
        log_port = CreateFileA("COM2", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (log_port == INVALID_HANDLE_VALUE) return port_error("COM2", "open");
        ZeroMemory(&state, sizeof state);
        state.DCBlength = sizeof state;
        if (!GetCommState(log_port, &state)) return port_error("COM2", "read settings");
        state.BaudRate = 115200;
        state.ByteSize = 8;
        state.Parity = NOPARITY;
        state.StopBits = ONESTOPBIT;
        state.fBinary = TRUE;
        state.fParity = FALSE;
        state.fOutxCtsFlow = state.fOutxDsrFlow = state.fOutX = state.fInX = FALSE;
        state.fDtrControl = DTR_CONTROL_ENABLE;
        state.fRtsControl = RTS_CONTROL_ENABLE;
        timeouts.WriteTotalTimeoutConstant = 5000;
        if (!SetCommState(log_port, &state)) return port_error("COM2", "write settings");
        if (!SetCommTimeouts(log_port, &timeouts)) return port_error("COM2", "write timeouts");
    } else {
        /* COM1 carries touch data, and these bases have no Windows COM2 device. */
        log_port = CreateFileA("LPT1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (log_port == INVALID_HANDLE_VALUE) {
            DWORD error = GetLastError();
            debug_port = debug_port_ready();
            if (!debug_port) {
                SetLastError(error);
                return port_error("LPT1", "open");
            }
        }
    }
    line("boot %s", args);
    report_os();
    if (log_port == INVALID_HANDLE_VALUE && !debug_port) return 1;
    if (!GetModuleFileNameA(instance, directory, sizeof directory)) return 1;
    name = directory + lstrlenA(directory);
    while (name > directory && name[-1] != '\\') --name;
    *name = 0;
    if (!probe(instance, nt, control)) {
        line("failed probe %lu", GetLastError());
        return 1;
    }
    line("probe-end");
    if (log_port == INVALID_HANDLE_VALUE && !debug_port) return 1;
    if (control) {
        if (!install(directory, nt)) {
            line("failed install %lu", GetLastError());
            return 1;
        }
        line("installed");
    }
    line("reboot");
    if (log_port == INVALID_HANDLE_VALUE && !debug_port) return 1;
    if (log_port != INVALID_HANDLE_VALUE) FlushFileBuffers(log_port);
    reboot_guest(nt);
    if (log_port != INVALID_HANDLE_VALUE) CloseHandle(log_port);
    return 0;
}
