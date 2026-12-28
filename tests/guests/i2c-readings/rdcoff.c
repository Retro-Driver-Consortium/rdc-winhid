/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RDCOFF.EXE [off|reboot] - forced shutdown for NT 4.0 and Windows 9x, which have no shutdown.exe.
   Built with MSVC 6.0 for subsystem 4.00 (guest-only helper of the I2C readings). */
#include <windows.h>
int main(int argc, char **argv)
{
    UINT how = EWX_SHUTDOWN | EWX_FORCE;
    OSVERSIONINFO v;
    if (argc > 1 && argv[1][0] == 'r') how = EWX_REBOOT | EWX_FORCE;
    else if (argc > 1 && argv[1][0] == 'o') how = EWX_POWEROFF | EWX_FORCE;
    v.dwOSVersionInfoSize = sizeof v;
    GetVersionEx(&v);
    if (v.dwPlatformId == VER_PLATFORM_WIN32_NT) {
        HANDLE t;
        TOKEN_PRIVILEGES p;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &t)) {
            LookupPrivilegeValue(NULL, "SeShutdownPrivilege", &p.Privileges[0].Luid);
            p.PrivilegeCount = 1;
            p.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(t, FALSE, &p, 0, NULL, NULL);
        }
    }
    return ExitWindowsEx(how, 0) ? 0 : 1;
}
