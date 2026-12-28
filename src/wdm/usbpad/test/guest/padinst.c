/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * padinst.c - Windows 2000 and later, for the guest readings: gives the present devices of
 * one hardware id the driver of an INF, as a user's Update Driver does. Plugging alone does
 * not take a HID pad from the system's own HID driver: that driver is signed and Windows
 * prefers it to an unsigned one.
 *
 *   PADINST hardware-id full-inf-path
 */
#include <windows.h>
#include <stdio.h>

typedef BOOL (WINAPI *P_Update)(HWND, LPCSTR, LPCSTR, DWORD, PBOOL);

int main(int argc, char **argv)
{
    HMODULE lib = LoadLibrary("newdev.dll");
    P_Update update;
    BOOL reboot = FALSE, ok;
    DWORD error;

    if (argc != 3 || !lib) return 2;
    update = (P_Update)GetProcAddress(lib, "UpdateDriverForPlugAndPlayDevicesA");
    if (!update) return 2;
    ok = update(NULL, argv[1], argv[2], 1 /* INSTALLFLAG_FORCE */, &reboot);
    error = ok ? 0 : GetLastError();
    printf("PADINST ok=%d error=%08lx reboot=%d\n", ok, error, reboot);
    return ok ? 0 : 1;
}
