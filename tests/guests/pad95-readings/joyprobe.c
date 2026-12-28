/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Guest probe of the Windows 95 game pad route (record 0037, section 5).
 * Reports what WinMM gives a program, on QEMU's debug port 402h (Windows
 * 95 lets a program write it), then opens the Control Panel's joystick
 * page for the screen capture.
 */
#include <windows.h>
#include <mmsystem.h>
#include <conio.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

static void say(const char *format, ...)
{
    char line[400];
    const char *p;
    va_list args;

    va_start(args, format);
    _vsnprintf(line, sizeof(line) - 2, format, args);
    va_end(args);
    line[sizeof(line) - 2] = 0;
    for (p = line; *p; p++)
        outp(0x402, *p);
    outp(0x402, '\n');
}

/* The joystick registry, for the record of what Windows made of the setup. */
static void dump(HKEY root, const char *path, int depth)
{
    HKEY key;
    char name[128];
    BYTE data[256];
    DWORD i, n, size, type, j;

    if (depth > 5 || RegOpenKeyExA(root, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    say("reg %d [%s]", depth, path);
    for (i = 0;; i++) {
        char text[200];
        n = sizeof(name);
        size = sizeof(data);
        if (RegEnumValueA(key, i, name, &n, NULL, &type, data, &size) != ERROR_SUCCESS)
            break;
        if (type == REG_SZ)
            say("reg   %s = %.150s", name, (char *)data);
        else {
            for (j = 0; j < size && j < 48; j++)
                _snprintf(text + 3 * j, 4, "%02x ", data[j]);
            text[3 * j] = 0;
            say("reg   %s (%lu) = %s", name, size, text);
        }
    }
    for (i = 0;; i++) {
        n = sizeof(name);
        if (RegEnumKeyExA(key, i, name, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        dump(key, name, depth + 1);
    }
    RegCloseKey(key);
}

static void read_pads(void)
{
    UINT id;

    for (id = 0; id < 2; id++) {
        JOYCAPSA caps;
        JOYINFOEX info;
        MMRESULT r;

        r = joyGetDevCapsA(id, &caps, sizeof(caps));
        if (r == JOYERR_NOERROR)
            say("caps %u name \"%s\" buttons %u axes %u/%u flags %lx oem \"%s\"", id, caps.szPname,
                caps.wNumButtons, caps.wNumAxes, caps.wMaxAxes, (long)caps.wCaps, caps.szOEMVxD);
        else
            say("caps %u error %u", id, r);
        memset(&info, 0, sizeof(info));
        info.dwSize = sizeof(info);
        info.dwFlags = JOY_RETURNALL;
        r = joyGetPosEx(id, &info);
        if (r == JOYERR_NOERROR)
            say("pos %u x %lu y %lu z %lu r %lu u %lu v %lu pov %lu buttons %lx", id,
                info.dwXpos, info.dwYpos, info.dwZpos, info.dwRpos, info.dwUpos,
                info.dwVpos, info.dwPOV, info.dwButtons);
        else
            say("pos %u error %u", id, r);
    }
}

#define JOY_PATH "System\\CurrentControlSet\\control\\MediaResources\\joystick"
#define SETTINGS "\\CurrentJoystickSettings"

/* The devnode of the root device the import added: Windows 95 lists every
 * devnode under HKEY_DYN_DATA, named by its value in hexadecimal. 0 none. */
static DWORD our_devnode(void)
{
    HKEY all, one;
    char name[64], hardware[128];
    DWORD i, n, size, type, node = 0;

    if (RegOpenKeyExA(HKEY_DYN_DATA, "Config Manager\\Enum", 0, KEY_READ, &all) != ERROR_SUCCESS)
        return 0;
    for (i = 0; !node; i++) {
        n = sizeof(name);
        if (RegEnumKeyExA(all, i, name, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExA(all, name, 0, KEY_READ, &one) != ERROR_SUCCESS)
            continue;
        size = sizeof(hardware);
        if (RegQueryValueExA(one, "HardWareKey", NULL, &type, (BYTE *)hardware, &size) == ERROR_SUCCESS
            && !lstrcmpiA(hardware, "ROOT\\MEDIA\\0099"))
            node = (DWORD)strtoul(name, NULL, 16);
        RegCloseKey(one);
    }
    RegCloseKey(all);
    say("devnode %lx", node);
    return node;
}

/* VJOYD reads the settings of the key that holds its devnode. The import
 * wrote them for the first msjstick.drv instance; copy them to the key
 * Windows made for the device, for the next boot, if that is another. */
static void bind_settings(void)
{
    HKEY joy, from, to;
    char name[128], path[256], value[64];
    BYTE data[256];
    DWORD i, j, n, size, type, node, ours = our_devnode();

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, JOY_PATH, 0, KEY_ALL_ACCESS, &joy) != ERROR_SUCCESS) {
        say("binding none: no joystick key");
        return;
    }
    for (i = 0;; i++) {
        n = sizeof(name);
        if (RegEnumKeyExA(joy, i, name, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        size = sizeof(node);
        sprintf(path, "%s", name);
        if (RegOpenKeyExA(joy, path, 0, KEY_READ, &to) != ERROR_SUCCESS)
            continue;
        n = RegQueryValueExA(to, "DevNode", NULL, &type, (BYTE *)&node, &size);
        RegCloseKey(to);
        if (n != ERROR_SUCCESS || !ours || node != ours)
            continue;           /* another joystick's settings stay */
        sprintf(path, "%s" SETTINGS, name);
        if (RegOpenKeyExA(joy, path, 0, KEY_READ, &to) == ERROR_SUCCESS) {
            size = sizeof(data);
            n = RegQueryValueExA(to, "Joystick1OEMCallout", NULL, &type, data, &size);
            RegCloseKey(to);
            if (n == ERROR_SUCCESS && !lstrcmpiA((char *)data, "rdcupad.vxd")) {
                say("binding ok %s", name);
                continue;
            }
        }
        if (RegOpenKeyExA(joy, "msjstick.drv<0000>" SETTINGS, 0, KEY_READ, &from) != ERROR_SUCCESS
            || RegCreateKeyExA(joy, path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &to, NULL) != ERROR_SUCCESS) {
            say("binding failed %s", name);
            continue;
        }
        for (j = 0;; j++) {
            n = sizeof(value);
            size = sizeof(data);
            if (RegEnumValueA(from, j, value, &n, NULL, &type, data, &size) != ERROR_SUCCESS)
                break;
            RegSetValueExA(to, value, 0, type, data, size);
        }
        RegFlushKey(to);
        RegCloseKey(from);
        RegCloseKey(to);
        say("binding copied %s", name);
    }
    RegCloseKey(joy);
}

/* Lists the visible windows' titles; the argument names the list. */
static BOOL CALLBACK window(HWND hwnd, LPARAM list)
{
    char title[128];

    if (IsWindowVisible(hwnd) && GetWindowTextA(hwnd, title, sizeof(title)) > 0)
        say("%s %s", (const char *)list, title);
    return TRUE;
}

int main(void)
{
    int round;

    say("probe start");
    Sleep(20000);
    say("numdevs %u", joyGetNumDevs());
    for (round = 0; round < 3; round++) {
        read_pads();
        Sleep(2000);
    }
    dump(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\control\\MediaResources\\joystick", 0);
    dump(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Services\\Class\\Media\\0099", 0);
    bind_settings();
    say("probe-end");
    EnumWindows(window, (LPARAM)"before");
    say("control panel %u", WinExec("control.exe joy.cpl", SW_SHOW));
    Sleep(20000);
    EnumWindows(window, (LPARAM)"window");
    say("cpl-shown");
    for (;;) {
        Sleep(10000);
        read_pads();
    }
}
