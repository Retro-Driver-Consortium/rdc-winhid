/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Where the Control Panel applet looks for the settings program: on Windows
   NT in the folder the user chose, on 95, 98 and Me in the one their Setup
   recorded, else in the Windows folder. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cpl.h>
#include <stdio.h>
#include <string.h>

#define NINE_X 0xC0000004UL
#define NT4    0x05650004UL
#define NT_PATH "C:\\WINDOWS\\RDCHID\\RDCHCF32.EXE"

static DWORD version, type;
static const char *recorded, *present;
static char started[MAX_PATH], command_line[MAX_PATH + 2];
static int starts, other_keys, failures;

static DWORD fake_GetVersion(void) { return version; }

static LONG fake_RegOpenKeyExA(HKEY root, const char *key, DWORD options, REGSAM access, HKEY *out)
{
    (void)options;
    (void)access;
    if (root != HKEY_LOCAL_MACHINE ||
        strcmp(key, version & 0x80000000UL ?
               "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHid" :
               "Software\\RDC\\WinHid Setup")) {
        other_keys++;
        return ERROR_FILE_NOT_FOUND;
    }
    if (!recorded) return ERROR_FILE_NOT_FOUND;
    *out = (HKEY)1;
    return ERROR_SUCCESS;
}

/* As Windows does: a value that does not fit is not copied, and one stored
   without its NUL comes without one. */
static DWORD stored;

static LONG fake_RegQueryValueExA(HKEY key, const char *name, DWORD *reserved, DWORD *kind,
                                  BYTE *data, DWORD *size)
{
    (void)key;
    (void)reserved;
    if (strcmp(name, version & 0x80000000UL ? "UninstallString" : "Folder"))
        return ERROR_FILE_NOT_FOUND;
    *kind = type;
    if (stored > *size) {
        *size = stored;
        return ERROR_MORE_DATA;
    }
    memcpy(data, recorded, stored);
    *size = stored;
    return ERROR_SUCCESS;
}

static LONG fake_RegCloseKey(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}

static DWORD fake_GetFileAttributesA(const char *path)
{
    return present && !_stricmp(path, present) ? FILE_ATTRIBUTE_NORMAL : (DWORD)-1;
}

static UINT fake_GetWindowsDirectoryA(char *out, UINT size)
{
    (void)size;
    strcpy(out, "C:\\WINDOWS");
    return 10;
}

static BOOL fake_CreateProcessA(const char *path, char *command, LPSECURITY_ATTRIBUTES pa,
                                LPSECURITY_ATTRIBUTES ta, BOOL inherit, DWORD flags, void *env,
                                const char *dir, STARTUPINFOA *startup, PROCESS_INFORMATION *out)
{
    (void)pa; (void)ta; (void)inherit; (void)flags; (void)env; (void)dir; (void)startup;
    starts++;
    strcpy(started, path);
    strcpy(command_line, command);
    memset(out, 0, sizeof(*out));
    return TRUE;
}

static BOOL fake_CloseHandle(HANDLE h)
{
    (void)h;
    return TRUE;
}

static int open_window, iconic, restored, raised, hidden_popup, hidden, unhidden;
/* The one window there is: its class and title. */
static const char *window_class, *window_title;

static HWND fake_FindWindowA(const char *cls, const char *title)
{
    if (!open_window || (cls && strcmp(cls, window_class)) || (title && strcmp(title, window_title)))
        return NULL;
    return (HWND)1;
}

static BOOL fake_IsIconic(HWND w) { (void)w; return iconic; }

static BOOL fake_ShowWindow(HWND w, int how)
{
    if (w == (HWND)1 && how == SW_RESTORE)
        restored++;
    if (w == (HWND)1 && how == SW_SHOW)
        unhidden++;
    return TRUE;
}

static HWND fake_GetLastActivePopup(HWND w) { return w == (HWND)1 ? (HWND)2 : NULL; }

static BOOL fake_IsWindowVisible(HWND w) { return w == (HWND)2 ? !hidden_popup : !hidden; }

static BOOL fake_SetForegroundWindow(HWND w)
{
    if (w == (HWND)(hidden_popup ? 1 : 2))
        raised++;
    return TRUE;
}

#define FindWindowA fake_FindWindowA
#define IsIconic fake_IsIconic
#define ShowWindow fake_ShowWindow
#define GetLastActivePopup fake_GetLastActivePopup
#define IsWindowVisible fake_IsWindowVisible
#define SetForegroundWindow fake_SetForegroundWindow
#define GetVersion fake_GetVersion
#define RegOpenKeyExA fake_RegOpenKeyExA
#define RegQueryValueExA fake_RegQueryValueExA
#define RegCloseKey fake_RegCloseKey
#define GetFileAttributesA fake_GetFileAttributesA
#define GetWindowsDirectoryA fake_GetWindowsDirectoryA
#define CreateProcessA fake_CreateProcessA
#define CloseHandle fake_CloseHandle
#include "../rdchcpl.c"

static void opens(const char *what, DWORD os, const char *value, DWORD kind, const char *file,
                  const char *want)
{
    char quoted[MAX_PATH + 2];
    version = os;
    recorded = value;
    stored = value ? (DWORD)strlen(value) + 1 : 0;
    type = kind;
    present = file;
    starts = other_keys = 0;
    started[0] = command_line[0] = 0;
    CPlApplet(NULL, CPL_DBLCLK, 0, 0);
    sprintf(quoted, "\"%s\"", want);
    if (starts != 1 || strcmp(started, want) || strcmp(command_line, quoted)) {
        printf("FAIL %s: %d starts, %s\n", what, starts, started);
        failures++;
    }
    if (other_keys) {
        printf("FAIL %s: another key was read\n", what);
        failures++;
    }
}

int main(void)
{
    static const char ours[] = "C:\\RDCHID\\SETUP.EXE /uninstall";
    static const char there[] = "C:\\RDCHID\\RDCHCF32.EXE";
    static char longest[400];
    NEWCPLINFOA info;

    opens("9x, the folder Setup recorded", NINE_X, ours, REG_SZ, there, there);
    opens("9x, another system drive", NINE_X, "D:\\RDCHID\\SETUP.EXE /uninstall", REG_SZ,
          "D:\\RDCHID\\RDCHCF32.EXE", "D:\\RDCHID\\RDCHCF32.EXE");
    opens("9x, no entry", NINE_X, NULL, REG_SZ, there, NT_PATH);
    opens("9x, the program is not there", NINE_X, ours, REG_SZ, NULL, NT_PATH);
    opens("9x, another command", NINE_X, "C:\\RDCHID\\OTHER.EXE /uninstall", REG_SZ, there, NT_PATH);
    opens("9x, a command alone", NINE_X, "\\SETUP.EXE /uninstall", REG_SZ, there, NT_PATH);
    opens("9x, not a string", NINE_X, ours, REG_BINARY, there, NT_PATH);
    opens("9x, not a full path", NINE_X, "RDCHID\\SETUP.EXE /uninstall", REG_SZ, "RDCHID\\RDCHCF32.EXE",
          NT_PATH);
    memset(longest, 'a', sizeof(longest) - 1);
    opens("9x, too long", NINE_X, longest, REG_SZ, there, NT_PATH);
    opens("NT, no folder chosen", NT4, NULL, REG_SZ, NULL, NT_PATH);
    opens("NT, the folder chosen", NT4, "D:\\Own programs\\RDC", REG_SZ, NULL,
          "D:\\Own programs\\RDC\\RDCHCF32.EXE");
    opens("NT, a folder of the network", NT4, "\\\\server\\share\\RDC", REG_SZ, NULL, NT_PATH);
    opens("NT, no full path", NT4, "RDC", REG_SZ, NULL, NT_PATH);
    opens("NT, a drive alone", NT4, "D:\\", REG_SZ, NULL, NT_PATH);
    opens("NT, not a string", NT4, "D:\\RDC", REG_BINARY, NULL, NT_PATH);
    opens("NT, too long", NT4, longest, REG_SZ, NULL, NT_PATH);

    /* An open window: 95, 98 and Me bring it to the front, NT starts another. */
    open_window = 1;
    window_class = "RdcHidControl";
    window_title = "RDC WinHID Settings 0.0.1.0";
    for (iconic = 0; iconic < 2; iconic++) {
        starts = restored = raised = 0;
        version = NINE_X;
        CPlApplet(NULL, CPL_DBLCLK, 0, 0);
        if (starts || raised != 1 || restored != iconic) {
            printf("FAIL 9x, an open window: %d starts, %d raised, %d restored\n", starts, raised,
                   restored);
            failures++;
        }
    }
    hidden_popup = 1;
    iconic = starts = raised = 0;
    version = NINE_X;
    CPlApplet(NULL, CPL_DBLCLK, 0, 0);
    if (starts || raised != 1) {
        printf("FAIL 9x, a hidden popup: the main window was not raised\n");
        failures++;
    }
    hidden_popup = 0;
    hidden = 1;
    starts = raised = restored = unhidden = 0;
    CPlApplet(NULL, CPL_DBLCLK, 0, 0);
    if (starts || raised != 1 || unhidden != 1 || restored) {
        printf("FAIL 9x, a hidden window: %d starts, %d shown\n", starts, unhidden);
        failures++;
    }
    hidden = 0;
    /* Another program's window with the same title is not taken. */
    window_class = "Notepad";
    opens("9x, another program's window", NINE_X, ours, REG_SZ, there, there);
    window_class = "RdcHidControl";
    starts = raised = 0;
    version = NT4;
    CPlApplet(NULL, CPL_DBLCLK, 0, 0);
    if (starts != 1 || raised) {
        printf("FAIL NT, an open window: %d starts\n", starts);
        failures++;
    }
    open_window = 0;

    memset(&info, 0, sizeof(info));
    CPlApplet(NULL, CPL_NEWINQUIRE, 0, (LPARAM)&info);
    if (info.dwSize != sizeof(info) || strcmp(info.szName, "RDC WinHID Settings") || !info.hIcon) {
        printf("FAIL the name and icon\n");
        failures++;
    }
    if (failures)
        return 1;
    printf("Control Panel applet tests passed\n");
    return 0;
}
