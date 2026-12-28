/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WITNESS "HARDWARE\\RDCWinHidCalibrationWitness"
#define RUNONCE "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define CALROOT "SYSTEM\\CurrentControlSet\\Services\\RDCHIDI\\Parameters\\Calibration"
#define PHASE "C:\\E0\\CALPHASE"
#define OBSERVER "C:\\E0\\SETUPLG.EXE"
#define OFFER "This touch screen needs calibrating before it can be used."

static FILE *logfile;
static HWND setup_dialog, capture;
static char message[256];
static DWORD setup_pid;
static int phase;

static int error(const char *reason)
{
    fprintf(logfile, "E0 SETUP error %s\n", reason);
    return 1;
}

static int arm(void)
{
    HKEY key;
    char value[512];
    DWORD type, size = sizeof(value) - sizeof(OBSERVER) - 2;
    LONG status;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                      "Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                      0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return 1;
    /* Observe alongside Explorer so a modal RunOnce cannot delay the observer. */
    status = RegQueryValueExA(key, "Userinit", NULL, &type, (BYTE *)value, &size);
    if (status == ERROR_SUCCESS && type == REG_SZ && size > 1 &&
        value[size - 1] == 0 && !strstr(value, OBSERVER)) {
        if (value[size - 2] != ',')
            strcat(value, ",");
        strcat(value, OBSERVER);
        status = RegSetValueExA(key, "Userinit", 0, REG_SZ, (const BYTE *)value,
                                (DWORD)strlen(value) + 1);
    } else
        status = ERROR_INVALID_DATA;
    RegCloseKey(key);
    return status != ERROR_SUCCESS;
}

static int advance(int next)
{
    FILE *state = fopen(PHASE, "wb");
    if (!state)
        return 0;
    fputc(next, state);
    return fclose(state) == 0;
}

static int nonce(int present)
{
    HKEY key;
    DWORD value = 0, type, size = sizeof(value);
    LONG rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, WITNESS, 0, KEY_QUERY_VALUE, &key);
    if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) {
        fprintf(logfile, "E0 SETUP nonce absent\n");
        return !present;
    }
    if (rc != ERROR_SUCCESS)
        return 0;
    rc = RegQueryValueExA(key, "BootNonce", NULL, &type, (BYTE *)&value, &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || type != REG_DWORD || size != sizeof(value) || !value)
        return 0;
    fprintf(logfile, "E0 SETUP nonce %08lx\n", value);
    return present;
}

static int runonce(void)
{
    HKEY key;
    DWORD index, size, bytes, type;
    unsigned found = 0;
    char name[256], command[512], expected[MAX_PATH + 4], root[MAX_PATH];
    if (!GetWindowsDirectoryA(root, sizeof(root)))
        return 0;
    sprintf(expected, "\"%s\\RDCHID\\SETUP.EXE\"", root);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, RUNONCE, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    for (index = 0;; ++index) {
        size = sizeof(name);
        bytes = sizeof(command);
        if (RegEnumValueA(key, index, name, &size, NULL, &type,
                          (BYTE *)command, &bytes) != ERROR_SUCCESS)
            break;
        if (size == 21 && !strncmp(name, "!RdcHidSetup-", 13) &&
            type == REG_SZ && bytes && command[bytes - 1] == 0 &&
            !lstrcmpiA(command, expected))
            ++found;
    }
    RegCloseKey(key);
    return found == 1;
}

static int running(void)
{
    SERVICE_STATUS status;
    SC_HANDLE manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE service;
    int ok = 0;
    if (!manager)
        return 0;
    service = OpenServiceA(manager, "RDCHIDI", SERVICE_QUERY_STATUS);
    if (service) {
        ok = QueryServiceStatus(service, &status) && status.dwCurrentState == SERVICE_RUNNING;
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    return ok;
}

static int fit(void)
{
    HKEY parent, key;
    DWORD index, size, bytes, type;
    unsigned count = 0, i;
    BYTE data[76], saved[76];
    char name[256];
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, CALROOT, 0, KEY_READ, &parent) != ERROR_SUCCESS)
        return 0;
    for (index = 0;; ++index) {
        size = sizeof(name);
        if (RegEnumKeyExA(parent, index, name, &size, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExA(parent, name, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
            continue;
        bytes = sizeof(data);
        if (RegQueryValueExA(key, "TouchCalData", NULL, &type, data, &bytes) == ERROR_SUCCESS &&
            type == REG_BINARY && bytes == sizeof(data)) {
            memcpy(saved, data, sizeof(saved));
            ++count;
        }
        RegCloseKey(key);
    }
    RegCloseKey(parent);
    if (count != 1)
        return 0;
    fprintf(logfile, "E0 SETUP fit ");
    for (i = 0; i < sizeof(saved); ++i)
        fprintf(logfile, "%02x", (unsigned)saved[i]);
    fputc('\n', logfile);
    return 1;
}

static BOOL CALLBACK find_windows(HWND window, LPARAM unused)
{
    char kind[40], title[80];
    DWORD pid;
    (void)unused;
    if (!IsWindowVisible(window) || !GetClassNameA(window, kind, sizeof(kind)))
        return TRUE;
    GetWindowThreadProcessId(window, &pid);
    GetWindowTextA(window, title, sizeof(title));
    if (!strcmp(kind, "#32770") &&
        (!strncmp(title, "RDC WinHID Setup", 16) ||
         (setup_pid && pid == setup_pid && !strcmp(title, "Calibrate"))) &&
        (!setup_pid || pid == setup_pid)) {
        setup_pid = pid;
        setup_dialog = window;
    }
    if (phase == 2 && !strcmp(kind, "RdcHidCalibration"))
        capture = window;
    return TRUE;
}

static BOOL CALLBACK read_static(HWND window, LPARAM unused)
{
    char kind[20], text[256];
    DWORD length;
    (void)unused;
    if (GetClassNameA(window, kind, sizeof(kind)) && !strcmp(kind, "Static") &&
        SendMessageTimeoutA(window, WM_GETTEXT, sizeof(text), (LPARAM)text,
                            SMTO_ABORTIFHUNG, 1000, &length) && length) {
        fprintf(logfile, "E0 SETUP text %s\n", text);
        if (!strcmp(text, OFFER) || !strcmp(text, "Calibration complete."))
            strcpy(message, text);
    }
    return TRUE;
}

static int read_dialog(void)
{
    HWND list = GetDlgItem(setup_dialog, 102);
    DWORD index, ignored, length, count;
    int action = 0, hidi = 0;
    message[0] = 0;
    if (!list) {
        EnumChildWindows(setup_dialog, read_static, 0);
        if (!strcmp(message, OFFER))
            return 3;
        if (!strcmp(message, "Calibration complete."))
            return 4;
        return 0;
    }
    if (!SendMessageTimeoutA(list, LB_GETCOUNT, 0, 0, SMTO_ABORTIFHUNG, 1000, &count))
        return 0;
    for (index = 0; index < count; ++index) {
        if (!SendMessageTimeoutA(list, LB_GETTEXTLEN, index, 0, SMTO_ABORTIFHUNG, 1000, &length) ||
            length >= sizeof(message) ||
            !SendMessageTimeoutA(list, LB_GETTEXT, index, (LPARAM)message,
                                 SMTO_ABORTIFHUNG, 1000, &ignored))
            continue;
        fprintf(logfile, "E0 SETUP plan %s\n", message);
        if (!strncmp(message, "RDC WinHID Setup will ", 22))
            action = 5;
        if (!strcmp(message, "    Driver for I2C touch pads and touch screens"))
            hidi = 1;
        if (!strcmp(message, "Continue?"))
            action = 1;
        if (!strcmp(message, "Restart Windows now?"))
            action = 2;
        if (!strcmp(message, "RDC WinHID Setup has finished."))
            action = 10;
        if (!strcmp(message, "RDC WinHID Setup is almost finished."))
            action = 13;
        if (!strncmp(message, "Result ", 7))
            action = 10 + atoi(message + 7);
    }
    return action == 1 && !hidi ? -1 : action;
}

static unsigned pixel(unsigned step, unsigned mask, unsigned extent)
{
    DWORD unit = step & mask ? 57343UL : 8192UL;
    return (unsigned)((unit * (extent - 1) + 32767UL) / 65535UL);
}

static int target(unsigned step, RECT *rect, unsigned *x, unsigned *y)
{
    HDC dc;
    COLORREF color, red;
    if (!GetClientRect(capture, rect) || rect->right < 64 || rect->bottom < 64)
        return -1;
    *x = pixel(step, 1, rect->right);
    *y = pixel(step, 2, rect->bottom);
    dc = GetDC(capture);
    if (!dc)
        return -1;
    color = GetPixel(dc, *x, *y);
    red = GetNearestColor(dc, RGB(200, 0, 0));
    ReleaseDC(capture, dc);
    return color == CLR_INVALID || red == CLR_INVALID ? -1 : color == red;
}

static int install(void)
{
    char path[] = "D:\\PKG\\NT3-4\\SETUP.EXE", command[] = "SETUP.EXE /I2C";
    STARTUPINFOA start;
    PROCESS_INFORMATION child;
    DWORD began = GetTickCount();
    while (!FindWindowA("Shell_TrayWnd", NULL) && GetTickCount() - began < 60000UL)
        Sleep(250);
    while (path[0] <= 'M' && GetFileAttributesA(path) == (DWORD)-1)
        ++path[0];
    if (path[0] > 'M')
        return 0;
    ZeroMemory(&start, sizeof(start));
    start.cb = sizeof(start);
    if (!CreateProcessA(path, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &child))
        return 0;
    setup_pid = child.dwProcessId;
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return 1;
}

static int observe(void)
{
    HWND prior_dialog = NULL, prior_capture = NULL;
    int action = 0, complete = 0, accepted = 0, offered = 0;
    unsigned step = 0, x, y;
    RECT rect;
    POINT cursor;
    DWORD began = GetTickCount();

    while (GetTickCount() - began < 420000UL) {
        capture = setup_dialog = NULL;
        EnumWindows(find_windows, 0);
        if (setup_dialog && setup_dialog != prior_dialog) {
            action = read_dialog();
            if (action == 1 && phase == 1)
                fprintf(logfile, "E0 SETUP apply\n");
            else if (action == 2 && phase == 1) {
                if (!runonce() || !advance(2))
                    return error("missing Setup RunOnce or phase write failed");
                fprintf(logfile, "E0 SETUP runonce\nE0 SETUP restart\n");
            } else if (action == 3 && phase == 2 && !offered) {
                if (!nonce(1))
                    return error("invalid post-restart BootNonce");
                offered = 1;
            } else if (action == 4 && phase == 2 && accepted)
                complete = 1;
            else if (action >= 10) {
                fprintf(logfile, "E0 SETUP result %d\n", action - 10);
                if (phase == 2 && action == 10 && complete) {
                    PostMessageA(setup_dialog, WM_COMMAND, IDOK, 0);
                    break;
                }
                if (phase != 1 || action != 13)
                    return error("Setup did not reach the required result");
            } else if (action == -1)
                return error("Setup plan did not select RDCHIDI");
            else if (action != 5 || phase != 1)
                return error("unexpected Setup dialog");
            Sleep(2500);
            PostMessageA(setup_dialog, WM_COMMAND, IDOK, 0);
        }
        prior_dialog = setup_dialog;
        if (phase == 2 && offered && capture && !setup_dialog) {
            if (capture != prior_capture)
                PostMessageA(capture, WM_KEYDOWN, VK_RETURN, 0);
            if (step < 4 && target(step, &rect, &x, &y) == 1) {
                fprintf(logfile, "E0 SETUP want target %u %u %u %ld %ld\n",
                        step++, x, y, rect.right, rect.bottom);
            } else if (step == 4 && !accepted && target(3, &rect, &x, &y) == 0) {
                PostMessageA(capture, WM_KEYDOWN, 'A', 0);
                fprintf(logfile, "E0 SETUP accept-fit\n");
                accepted = 1;
            }
            prior_capture = capture;
        }
        Sleep(100);
    }
    if (!complete || !setup_dialog || action != 10)
        return error("timed out waiting for Setup continuation or restart");
    if (!running() || !fit())
        return error("RDCHIDI service or saved fit missing");
    fprintf(logfile, "E0 SETUP service running\n");
    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2);
    fprintf(logfile, "E0 SETUP want tap\n");
    Sleep(12000);
    if (!GetCursorPos(&cursor))
        return error("cursor read failed");
    fprintf(logfile, "E0 CAL cursor fitted %ld %ld %d %d\n", cursor.x, cursor.y,
            GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    if (!advance(3))
        return error("phase write failed");
    return 0;
}

int main(int argc, char **argv)
{
    FILE *state;
    int result;
    if (argc == 2 && !strcmp(argv[1], "arm"))
        return arm();
    logfile = fopen("COM1", "wt");
    if (!logfile)
        return 1;
    setvbuf(logfile, NULL, _IONBF, 0);
    state = fopen(PHASE, "rb");
    phase = state ? fgetc(state) : 1;
    if (state)
        fclose(state);

    if (phase == 1) {
        fprintf(logfile, "E0 SETUP install\n");
        result = nonce(0) && install() ? observe() : error("dirty start or Setup launch failed");
    } else if (phase == 2) {
        fprintf(logfile, "E0 SETUP resumed\n");
        result = observe();
    } else if (phase == 3) {
        fprintf(logfile, "E0 SETUP cold\n");
        result = nonce(0) ? 0 : error("BootNonce survived power cycle");
    } else
        result = error("invalid boot phase");
    fprintf(logfile, "E0 SETUP observer-exit %d\n", result);
    fclose(logfile);
    return result;
}
