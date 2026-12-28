/* SPDX-License-Identifier: GPL-2.0-or-later */
/* For guest rigs that drive the Setup wizard by messages (both Setups). The
 * ids are those of src/win32/setupwiz/setupwiz.h and each Setup's .rc.
 *
 * A page is told by its heading (control 152): "Welcome to RDC WinHID Setup",
 * "Devices", "Summary", "Progress", "Finish", or "" for a message. The plan,
 * question or result is the text of control 155; no page has a list box.
 * "Next >", "Install", "OK" and "Finish" are IDOK, "Cancel" is IDCANCEL,
 * "< Back" 150. On "Finish" with a restart, 156 is "Restart now"
 * (preselected) and 157 "Restart later". */
#ifndef RDC_SETUPWIZ_DRIVE_H
#define RDC_SETUPWIZ_DRIVE_H

#include <windows.h>

#define WIZDRIVE_HEADING 152
#define WIZDRIVE_BODY 155
#define WIZDRIVE_NOW 156
#define WIZDRIVE_LATER 157

/* 1 when the wizard waits for an answer on the page with this heading; its
 * body text goes to text where size is not 0. */
static int wizdrive_on(HWND window, const char *heading, char *text, int size)
{
    char now[64];

    now[0] = 0;
    GetDlgItemTextA(window, WIZDRIVE_HEADING, now, sizeof(now));
    if (!IsWindowVisible(GetDlgItem(window, IDOK)) || lstrcmpA(now, heading))
        return 0;
    if (size)
        SendDlgItemMessageA(window, WIZDRIVE_BODY, WM_GETTEXT, size, (LPARAM)text);
    return 1;
}

/* Ticks every row that can be ticked and is not. */
static void wizdrive_tick(HWND window)
{
    int i;

    for (i = 0; i < 44; ++i) {
        HWND row = GetDlgItem(window, 400 + i);

        if (row && IsWindowEnabled(row) && !SendMessageA(row, BM_GETCHECK, 0, 0))
            SendMessageA(row, BM_CLICK, 0, 0);
    }
}

/* Goes from Welcome or Devices on to the page with this heading, at most for
 * timeout ms. Ticks are set before with BM_CLICK on the Devices page; where
 * nothing is ticked, "Next >" is greyed and every row is ticked. */
static int wizdrive_next_to(HWND window, const char *heading, DWORD timeout)
{
    DWORD began = GetTickCount();
    char last[64], now[64];

    last[0] = 1;
    last[1] = 0;
    while (GetTickCount() - began < timeout) {
        if (wizdrive_on(window, heading, NULL, 0))
            return 1;
        now[0] = 0;
        GetDlgItemTextA(window, WIZDRIVE_HEADING, now, sizeof(now));
        if (IsWindowVisible(GetDlgItem(window, IDOK)) && lstrcmpA(now, last)) {
            lstrcpyA(last, now);
            if (!lstrcmpA(now, "Devices") && !IsWindowEnabled(GetDlgItem(window, IDOK)))
                wizdrive_tick(window);
            PostMessageA(window, WM_COMMAND, IDOK, 0);
        }
        Sleep(200);
    }
    return 0;
}
#endif
