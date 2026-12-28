/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <stdlib.h>

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    char *end;
    unsigned long seconds = 150;

    (void)instance;
    (void)previous;
    (void)show;
    if (*command) {
        seconds = strtoul(command, &end, 10);
        if (end == command || *end || seconds > 600) return 2;
    }
    Sleep(seconds * 1000UL);
    return ExitWindowsEx(EWX_POWEROFF | EWX_FORCE, 0) ? 0 : 1;
}
