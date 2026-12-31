/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cpl.h>
#include "instdir.h"

static void clear(void *data, unsigned size)
{
    unsigned char *byte = data;
    while (size--)
        *byte++ = 0;
}

/* The Windows 95, 98 and Me Setup installs to a folder of the system drive,
   not under the Windows folder, and records itself in its Add or Remove
   Programs entry as "<folder>\SETUP.EXE /uninstall" (record 0033).
   1 when that folder holds the settings program. */
static int recorded_program(char *path, unsigned size)
{
    static const char tail[] = "\\SETUP.EXE /uninstall";
    static const char program[] = "\\RDCHCF32.EXE";
    char value[MAX_PATH];
    DWORD type = 0, bytes = sizeof(value) - 1, attributes;
    HKEY key;
    LONG rc;
    int length;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                      "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHid",
                      0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    rc = RegQueryValueExA(key, "UninstallString", NULL, &type, (BYTE *)value, &bytes);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || type != REG_SZ || bytes >= sizeof(value))
        return 0;
    value[bytes] = 0;
    length = lstrlenA(value) - (int)(sizeof(tail) - 1);
    /* Setup records a full path of a drive. */
    if (length < 3 || value[1] != ':' || value[2] != '\\' || lstrcmpiA(value + length, tail) ||
        (unsigned)length + sizeof(program) > size)
        return 0;
    value[length] = 0;
    lstrcpyA(path, value);
    lstrcpyA(path + length, program);
    attributes = GetFileAttributesA(path);
    return attributes != (DWORD)-1 && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

/* One Settings window: an open one comes to the front, with the dialog it
   shows. "RdcHidControl" is its class (window.c). */
static int show_open_window(void)
{
    HWND window = FindWindowA("RdcHidControl", NULL), shown;

    if (!window)
        return 0;
    if (IsIconic(window))
        ShowWindow(window, SW_RESTORE);
    else if (!IsWindowVisible(window))
        ShowWindow(window, SW_SHOW);
    shown = GetLastActivePopup(window);
    /* Where Windows refuses the activation there is still no second window. */
    SetForegroundWindow(IsWindowVisible(shown) ? shown : window);
    return 1;
}

static LONG open_settings(void)
{
    static const char suffix[] = "\\RDCHID\\RDCHCF32.EXE";
    char path[MAX_PATH], command[MAX_PATH + 2];
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    UINT length;

    int nine_x = (GetVersion() & 0x80000000UL) != 0;

    if (nine_x && show_open_window())
        return 0;
    /* Windows NT: the program is in the folder the user chose, or in the
     * Windows folder. */
    if (!nine_x && instdir_named(path)) {
        lstrcatA(path, suffix + sizeof("\\RDCHID") - 1);
    } else if (!nine_x || !recorded_program(path, sizeof(path))) {
        length = GetWindowsDirectoryA(path, sizeof(path));
        if (!length || length > sizeof(path) - sizeof(suffix))
            return 1;
        lstrcpyA(path + length, suffix);
    }
    command[0] = '"';
    lstrcpyA(command + 1, path);
    lstrcpyA(command + 1 + lstrlenA(path), "\"");
    clear(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    if (!CreateProcessA(path, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
        return 1;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}

LONG WINAPI CPlApplet(HWND panel, UINT message, LPARAM index, LPARAM data)
{
    CPLINFO *info;
    NEWCPLINFOA *details;
    (void)panel;

    switch (message) {
    case CPL_INIT:
    case CPL_GETCOUNT:
        return 1;
    case CPL_INQUIRE:
        if (index || !data)
            return 1;
        info = (CPLINFO *)data;
        info->idIcon = CPL_DYNAMIC_RES;
        info->idName = CPL_DYNAMIC_RES;
        info->idInfo = CPL_DYNAMIC_RES;
        info->lData = 0;
        break;
    case CPL_NEWINQUIRE:
        if (index || !data)
            return 1;
        details = (NEWCPLINFOA *)data;
        clear(details, sizeof(*details));
        details->dwSize = sizeof(*details);
        {
            /* The icon of this file, whatever its name: the module is the
             * memory that holds this code. */
            MEMORY_BASIC_INFORMATION code;
            details->hIcon = VirtualQuery((LPCVOID)CPlApplet, &code, sizeof(code)) ?
                LoadIconA((HINSTANCE)code.AllocationBase, MAKEINTRESOURCEA(1)) : NULL;
            if (!details->hIcon)
                details->hIcon = LoadIconA(NULL, IDI_APPLICATION);
        }
        lstrcpyA(details->szName, "RDC WinHID Settings");
        lstrcpyA(details->szInfo, "RDC WinHID Settings");
        break;
    case CPL_DBLCLK:
        return index ? 1 : open_settings();
    }
    return 0;
}
