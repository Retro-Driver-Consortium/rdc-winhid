/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "realsys.h"
#include "setupreal.h"
#include "../../../src/include/rdchmonstop.h"

static const char window_name[] = "RdcHidMon";
static struct real_system sys;
static struct setup_ports ports;
static struct setup_object file = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
static struct setup_object process = { OBJ_PROCESS, "RDCHID\\RDCHMON.EXE", "" };
static struct setup_snapshot image, absent;

/* The child stands in for the status program's close sequence:
 * /child exits released, /owed exits with input owed, /keep ignores the
 * request and keeps its window, /linger marks its window released and
 * stays running. */
enum child_mode { CHILD_RELEASED, CHILD_OWED, CHILD_KEEP, CHILD_LINGER };
static enum child_mode mode;

static LRESULT CALLBACK child_window(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    if (message == WM_CLOSE) {
        if (mode == CHILD_RELEASED)
            ExitProcess(RDCHMON_EXIT_RELEASED);
        if (mode == CHILD_OWED)
            ExitProcess(RDCHMON_EXIT_INPUT_OWED);
        if (mode == CHILD_LINGER) {
            SetWindowLongA(window, RDCHMON_MARK_INDEX, RDCHMON_RELEASED_MARK);
            Sleep(INFINITE);
        }
        return 0;
    }
    return DefWindowProcA(window, message, wp, lp);
}

static void child(void)
{
    WNDCLASSA cls = { 0 };
    MSG msg;
    cls.hInstance = GetModuleHandleA(NULL);
    cls.lpfnWndProc = child_window;
    cls.cbWndExtra = RDCHMON_WINDOW_EXTRA;
    cls.lpszClassName = window_name;
    if (!RegisterClassA(&cls) ||
        !CreateWindowExA(0, window_name, window_name, WS_POPUP,
                         0, 0, 1, 1, NULL, NULL, cls.hInstance, NULL))
        ExitProcess(3);
    while (GetMessageA(&msg, NULL, 0, 0) > 0)
        DispatchMessageA(&msg);
    ExitProcess(4);
}

static int ends_with(const char *text, const char *tail)
{
    DWORD length = lstrlenA(text), size = lstrlenA(tail);
    return length >= size && !lstrcmpiA(text + length - size, tail);
}

static int launch(const char *path, const char *argument, PROCESS_INFORMATION *info,
                  DWORD *error)
{
    STARTUPINFOA start = { 0 };
    char command[40];
    HWND window;
    DWORD pid, begin;
    start.cb = sizeof(start);
    *error = 0;
    lstrcpyA(command, "RDCHMON.EXE ");
    lstrcatA(command, argument);
    if (!CreateProcessA(path, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, info)) {
        *error = GetLastError();
        return 0;
    }
    CloseHandle(info->hThread);
    begin = GetTickCount();
    do {
        window = FindWindowA(window_name, window_name);
        if (window && GetWindowThreadProcessId(window, &pid) && pid == info->dwProcessId)
            return 1;
        Sleep(50);
    } while (GetTickCount() - begin < 5000);
    TerminateProcess(info->hProcess, 5);
    CloseHandle(info->hProcess);
    *error = WAIT_TIMEOUT;
    return 0;
}

static int alive(HANDLE child_process)
{
    return WaitForSingleObject(child_process, 0) == WAIT_TIMEOUT;
}

/* Ends a child the port was expected to leave alone. */
static void finish(PROCESS_INFORMATION *info)
{
    TerminateProcess(info->hProcess, 5);
    WaitForSingleObject(info->hProcess, 5000);
    CloseHandle(info->hProcess);
}

/* One stop reading against an installed child in the given mode. */
static int stop_child(const char *owned, const char *argument, DWORD *error, DWORD *code,
                      int *alive_after)
{
    PROCESS_INFORMATION launched;
    int stopped;
    *code = 0xffffffffUL;
    *alive_after = -1;
    if (!launch(owned, argument, &launched, error))
        return -1;
    stopped = ports.agent_state(&sys, &process, &image, &image, &absent);
    *alive_after = alive(launched.hProcess);
    if (*alive_after) {
        finish(&launched);
    } else {
        GetExitCodeProcess(launched.hProcess, code);
        CloseHandle(launched.hProcess);
    }
    return stopped;
}

void WINAPI AgentProbeEntry(void)
{
    char foreign[SETUP_ROOT], owned[SETUP_ROOT], line[320];
    char *tail;
    PROCESS_INFORMATION launched;
    DWORD length, written, exit = 0xffffffffUL, owed_exit = 0xffffffffUL;
    DWORD keep_exit = 0xffffffffUL, linger_exit = 0xffffffffUL, launch_error = 0;
    int stopped = -1, foreign_read = -1, foreign_stop = -1, owned_read = -1, readback = -1;
    int owed = -1, keep = -1, linger = -1, owed_alive = -1, keep_alive = -1, linger_alive = -1;
    int running, expected, inspect = -1, stage = 1, bound = -1;
    HANDLE serial;
    const char *command = GetCommandLineA();

    if (ends_with(command, " /owed"))
        mode = CHILD_OWED;
    else if (ends_with(command, " /keep"))
        mode = CHILD_KEEP;
    else if (ends_with(command, " /linger"))
        mode = CHILD_LINGER;
    if (mode != CHILD_RELEASED || ends_with(command, " /child"))
        child();
    serial = CreateFileA("COM1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (serial == INVALID_HANDLE_VALUE)
        ExitProcess(2);
    length = GetModuleFileNameA(NULL, foreign, sizeof(foreign));
    if (!length || length >= sizeof(foreign) - 1 || length < sizeof("A5PROBE.EXE") - 1 ||
        !real_nt_version(GetVersion(), &sys.os_major, &sys.os_minor, &sys.os_build, &sys.os))
        goto done;
    tail = foreign + length - (sizeof("A5PROBE.EXE") - 1);
    lstrcpyA(tail, "RDCHMON.EXE");
    length = GetWindowsDirectoryA(sys.system_root, sizeof(sys.system_root));
    if (!length || length >= sizeof(sys.system_root) - sizeof("\\RDCHID\\RDCHMON.EXE"))
        goto done;
    sys.arch = ARCH_X86;
    lstrcpyA(owned, sys.system_root);
    lstrcatA(owned, "\\RDCHID");
    CreateDirectoryA(owned, NULL);
    lstrcatA(owned, "\\RDCHMON.EXE");
    if (!CopyFileA(foreign, owned, TRUE))
        goto done;
    real_fill_files(&sys, &ports.files);
    real_fill_agent(&sys, &ports);
    /* Setup binds a running monitor through the kernel's names for its
     * primary image and its mapping, which XP and later provide; before XP
     * both owned reads stay pending. */
    bound = real_resolve("PSAPI.DLL", "GetMappedFileNameA", OS_NT351) != NULL &&
            (real_resolve("KERNEL32.DLL", "QueryFullProcessImageNameA", OS_OTHER) != NULL ||
             real_resolve("PSAPI.DLL", "GetProcessImageFileNameA", OS_OTHER) != NULL);
    absent.presence = STATE_ABSENT;

    stage = 2;
    inspect = ports.files.inspect(&sys, &file, &image);
    if (inspect != PORT_OK || image.presence != STATE_PRESENT)
        goto done;

    stage = 3;
    if (!launch(foreign, "/child", &launched, &launch_error))
        goto done;
    foreign_read = ports.agent_read(&sys, &running);
    expected = sys.os_major >= 5 ? PORT_OK : PORT_PENDING;
    if (foreign_read != expected || running || !alive(launched.hProcess)) {
        finish(&launched);
        goto done;
    }
    stage = 4;
    foreign_stop = ports.agent_state(&sys, &process, &image, &image, &absent);
    if (foreign_stop != expected || !alive(launched.hProcess)) {
        finish(&launched);
        goto done;
    }
    PostMessageA(FindWindowA(window_name, window_name), WM_CLOSE, 0, 0);
    if (WaitForSingleObject(launched.hProcess, 5000) != WAIT_OBJECT_0) {
        finish(&launched);
        goto done;
    }
    CloseHandle(launched.hProcess);

    stage = 5;
    if (!launch(owned, "/child", &launched, &launch_error))
        goto done;
    stage = 6;
    owned_read = ports.agent_read(&sys, &running);
    if (owned_read != (bound ? PORT_OK : PORT_PENDING) || running != bound) {
        finish(&launched);
        goto done;
    }
    stage = 7;
    stopped = ports.agent_state(&sys, &process, &image, &image, &absent);
    if (!bound) {
        expected = stopped == PORT_PENDING && alive(launched.hProcess);
        finish(&launched);
        if (expected)
            stage = 0;
        goto done;
    }
    readback = ports.agent_read(&sys, &running);
    GetExitCodeProcess(launched.hProcess, &exit);
    if (alive(launched.hProcess)) {
        finish(&launched);
        goto done;
    }
    CloseHandle(launched.hProcess);
    if (stopped != PORT_OK || readback != PORT_OK || running || exit != RDCHMON_EXIT_RELEASED)
        goto done;

    stage = 8;
    owed = stop_child(owned, "/owed", &launch_error, &owed_exit, &owed_alive);
    if (owed != PORT_DEFERRED || owed_alive || owed_exit != RDCHMON_EXIT_INPUT_OWED)
        goto done;
    stage = 9;
    keep = stop_child(owned, "/keep", &launch_error, &keep_exit, &keep_alive);
    if (keep != PORT_DEFERRED || !keep_alive)
        goto done;
    stage = 10;
    linger = stop_child(owned, "/linger", &launch_error, &linger_exit, &linger_alive);
    if (linger == PORT_OK && !linger_alive)
        stage = 0;

done:
    wsprintfA(line, "A5 stage %d bound %d foreign %d fstop %d owned %d stop %d readback %d "
              "exit %lx owed %d/%lx keep %d/%d linger %d/%d NT %lu.%lu launch %lu inspect %d\r\n",
              stage, bound, foreign_read, foreign_stop, owned_read, stopped, readback, exit,
              owed, owed_exit, keep, keep_alive, linger, linger_alive,
              sys.os_major, sys.os_minor, launch_error, inspect);
    WriteFile(serial, line, lstrlenA(line), &written, NULL);
    CloseHandle(serial);
    ExitProcess(stage);
}
