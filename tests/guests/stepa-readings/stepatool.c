/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Guest-only helpers for the Windows 98 SE Step A reading. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <share.h>
#include <stdlib.h>
#include <string.h>

static FILE *events;

static int present(const char *device)
{
    HANDLE handle = CreateFileA(device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        printf("%s absent error=%lu\n", device, GetLastError());
        return 1;
    }
    CloseHandle(handle);
    printf("%s present\n", device);
    return 0;
}

static int load(const char *ready, const char *stop)
{
    DWORD start = GetTickCount();
    char system[MAX_PATH];
    UINT length = GetSystemDirectoryA(system, sizeof(system));
    HANDLE marker, handle;
    if (!length || length >= sizeof(system) || !SetCurrentDirectoryA(system)) {
        printf("system directory error=%lu\n", GetLastError());
        return 1;
    }
    handle = CreateFileA("\\\\.\\RDCHID.VXD", 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        printf("load error=%lu\n", GetLastError());
        return 1;
    }
    puts("loaded");
    fflush(stdout);
    marker = CreateFileA(ready, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (marker != INVALID_HANDLE_VALUE) {
        CloseHandle(marker);
        while (GetFileAttributesA(stop) == 0xFFFFFFFFUL &&
               GetTickCount() - start < 90000)
            Sleep(100);
    }
    if (!CloseHandle(handle)) {
        printf("close error=%lu\n", GetLastError());
        return 1;
    }
    puts("closed");
    return 0;
}

static int left_down(void)
{
    return (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
}

static LRESULT CALLBACK probe_window(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    const char *event;
    switch (msg) {
    case WM_LBUTTONDOWN: event = "WM_LBUTTONDOWN"; break;
    case WM_LBUTTONUP: event = "WM_LBUTTONUP"; break;
    case WM_MOUSEMOVE: event = "WM_MOUSEMOVE"; break;
    case WM_TIMER:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
    fprintf(events, "%lu %s %d %d\n", GetTickCount(), event,
            (int)(short)LOWORD(lp), (int)(short)HIWORD(lp));
    fflush(events);
    return 0;
}

static int probe(const char *path)
{
    WNDCLASSA cls;
    HWND hwnd;
    MSG message;
    BOOL result;

    memset(&cls, 0, sizeof(cls));
    cls.lpfnWndProc = probe_window;
    cls.hInstance = GetModuleHandleA(NULL);
    cls.hCursor = LoadCursor(NULL, IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.lpszClassName = "StepAHoldProbe";
    if (!RegisterClassA(&cls)) return 1;
    events = _fsopen(path, "wt", SH_DENYNO);
    if (!events) return 1;
    hwnd = CreateWindowExA(0, cls.lpszClassName, "Step A held drag", WS_POPUP,
                           0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                           NULL, NULL, cls.hInstance, NULL);
    /* Four hold attempts, retry lifts and the disable observation. */
    if (!hwnd || !SetTimer(hwnd, 1, 300000, NULL)) {
        fclose(events);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    fputs("ready\n", events);
    fflush(events);
    while ((result = GetMessageA(&message, NULL, 0, 0)) > 0)
        DispatchMessageA(&message);
    return fclose(events) != 0 || result < 0;
}

static int read_probe(const char *path, int tail, int *held)
{
    FILE *log = _fsopen(path, "rt", SH_DENYNO);
    char line[128], name[40];
    unsigned long tick;
    int down = 0, moved = 0, up = 0;

    if (!log) return 0;
    while (fgets(line, sizeof(line), log)) {
        if (sscanf(line, "%lu %39s", &tick, name) != 2) continue;
        if (!strcmp(name, "WM_LBUTTONDOWN")) {
            down = 1;
            moved = up = 0;
        } else if (!strcmp(name, "WM_LBUTTONUP")) {
            up = down && moved;
            down = 0;
        } else if (down && !strcmp(name, "WM_MOUSEMOVE")) {
            moved = 1;
        }
        if (tail) fputs(line, stdout);
    }
    fclose(log);
    *held = down && moved;
    return up;
}

static int sample(const char *path)
{
    DWORD start = GetTickCount(), elapsed;
    int held, up;
    do {
        up = read_probe(path, 0, &held);
        elapsed = GetTickCount() - start;
        printf("sample %lu %lu left=%s probe_up=%d\n",
               GetTickCount(), elapsed, left_down() ? "down" : "up", up);
        if (elapsed >= 10000) break;
        Sleep(200);
    } while (1);
    return 0;
}

static void window_info(const char *label, HWND window)
{
    char cls[128] = "", title[128] = "";
    char *ch;

    if (window) {
        GetClassNameA(window, cls, sizeof(cls));
        GetWindowTextA(window, title, sizeof(title));
    }
    for (ch = title; *ch; ch++)
        if ((unsigned char)*ch < ' ') *ch = ' ';
    printf("%s %s|%s\n", label, cls, title);
}

static int position(void)
{
    POINT point;

    if (!GetCursorPos(&point)) {
        printf("cursor-error %lu\n", GetLastError());
        return 1;
    }
    printf("cursor %lu %ld %ld\n", GetTickCount(), point.x, point.y);
    window_info("foreground", GetForegroundWindow());
    window_info("hit", WindowFromPoint(point));
    return 0;
}

static int wait_seconds(const char *text, int uptime)
{
    const DWORD max_seconds = MAXDWORD / 1000UL;
    DWORD seconds = 0, digit, target, tick;

    if (!*text) return 2;
    for (; *text; text++) {
        if (*text < '0' || *text > '9') return 2;
        digit = *text - '0';
        if (seconds > (max_seconds - digit) / 10) return 2;
        seconds = seconds * 10 + digit;
    }
    target = seconds * 1000UL;
    if (!uptime) {
        Sleep(target);
        return 0;
    }
    tick = GetTickCount();
    printf("uptime-before %lu\n", tick);
    while (tick < target) {
        Sleep(target - tick);
        tick = GetTickCount();
    }
    printf("uptime-after %lu\n", tick);
    return 0;
}

static int arm(const char *mode, const char *text)
{
    HKEY run;
    char command[128], waits[62];
    char *end;
    unsigned long seconds;
    LONG status;
    int idle = !strcmp(mode, "idle");

    if (!idle && strcmp(mode, "dosbox")) return 2;
    seconds = strtoul(text, &end, 10);
    if (end == text || *end || seconds < 10 || seconds > 600) return 2;
    if (idle) {
        sprintf(command, "C:\\E0\\IDLE.EXE %lu", seconds);
    } else {
        memset(waits, 'x', seconds / 10);
        waits[seconds / 10] = 0;
        sprintf(command, "C:\\WINDOWS\\COMMAND\\START.EXE /m C:\\E0\\IDLEBAT.BAT %s %lu",
                waits, seconds % 10);
    }
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_SET_VALUE, &run) != ERROR_SUCCESS) return 1;
    status = RegSetValueExA(run, "StepAIdle", 0, REG_SZ, (const BYTE *)command,
                           (DWORD)strlen(command) + 1);
    if (status == ERROR_SUCCESS) {
        status = RegDeleteValueA(run, "E0LEG");
        if (status != ERROR_SUCCESS) RegDeleteValueA(run, "StepAIdle");
    }
    RegCloseKey(run);
    return status != ERROR_SUCCESS;
}

int main(int argc, char **argv)
{
    int held = 0, down;
    if (argc == 4 && !strcmp(argv[1], "arm")) return arm(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "load")) return load(argv[2], argv[3]);
    if (argc == 2 && !strcmp(argv[1], "position")) return position();
    if (argc != 3) return 2;
    if (!strcmp(argv[1], "sleep")) return wait_seconds(argv[2], 0);
    if (!strcmp(argv[1], "uptime-wait")) return wait_seconds(argv[2], 1);
    if (!strcmp(argv[1], "present")) return present(argv[2]);
    if (!strcmp(argv[1], "probe")) return probe(argv[2]);
    if (!strcmp(argv[1], "sample")) return sample(argv[2]);
    if (!strcmp(argv[1], "held")) {
        read_probe(argv[2], 1, &held);
        down = left_down();
        printf("held %lu left=%s probe=%d\n", GetTickCount(), down ? "down" : "up", held);
        return !(down && held);
    }
    return 2;
}
