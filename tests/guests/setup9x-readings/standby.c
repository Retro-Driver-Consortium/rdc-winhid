/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Puts Windows 98 or Me into standby: powrprof.dll's SetSuspendState with
   Hibernate off. "rundll32 powrprof.dll,SetSuspendState" passes a window
   handle where the Hibernate flag is read, so it can switch the machine off. */
#include <windows.h>

typedef BOOLEAN (WINAPI *suspend_fn)(BOOLEAN, BOOLEAN, BOOLEAN);

int main(void)
{
    HMODULE library = LoadLibraryA("powrprof.dll");
    suspend_fn suspend = library ? (suspend_fn)GetProcAddress(library, "SetSuspendState") : NULL;

    return suspend && suspend(FALSE, FALSE, FALSE) ? 0 : 1;
}
