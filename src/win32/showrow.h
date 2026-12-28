/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Selects a row of the Devices list and brings it into view.  To be called
 * when the window has its final size: a row shown before the list shrank can
 * end up below its edge, and then nothing seems selected.  The list view is
 * scrolled to its end first, so the row lands at the top, as in the list box. */
#ifndef CF_SHOWROW_H
#define CF_SHOWROW_H

static void show_row(HWND list, int list_view, int row)
{
    if (list_view) {
        LVITEMA item;
        LRESULT count = SendMessageA(list, LVM_GETITEMCOUNT, 0, 0);

        item.stateMask = item.state = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageA(list, LVM_SETITEMSTATE, (WPARAM)row, (LPARAM)&item);
        SendMessageA(list, LVM_ENSUREVISIBLE, (WPARAM)(count - 1), FALSE);
        SendMessageA(list, LVM_ENSUREVISIBLE, (WPARAM)row, FALSE);
    } else {
        SendMessageA(list, LB_SETCURSEL, (WPARAM)row, 0);
        SendMessageA(list, LB_SETTOPINDEX, (WPARAM)row, 0);
    }
}

#endif
