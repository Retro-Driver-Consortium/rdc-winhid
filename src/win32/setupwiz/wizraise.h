/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Windows asks some of its questions from the thread that does the work,
 * above all about a driver without the Windows Logo (SetupCopyOEMInf takes no
 * window). Such a box can lie behind the wizard, which then only says that
 * Setup is working. The wizard moves itself below the box. It moves only its
 * own window, only downwards, and leaves the foreground where it is. */
#ifndef SETUPWIZ_WIZRAISE_H
#define SETUPWIZ_WIZRAISE_H

/* A dialog of this program that another thread has on the screen. */
static int wiz_is_box(HWND window)
{
    DWORD process = 0, thread = GetWindowThreadProcessId(window, &process);
    char name[8];

    return process == GetCurrentProcessId() && thread != GetCurrentThreadId() &&
           IsWindowVisible(window) &&
           GetClassNameA(window, name, sizeof(name)) && !lstrcmpA(name, "#32770");
}

static void wiz_drop_behind_box(HWND wizard)
{
    HWND below;

    for (below = GetWindow(wizard, GW_HWNDNEXT); below; below = GetWindow(below, GW_HWNDNEXT))
        if (wiz_is_box(below)) {
            SetWindowPos(wizard, below, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            return;
        }
}

#endif
