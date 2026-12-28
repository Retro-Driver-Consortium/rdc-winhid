/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A radio button reached by its letter is also the selected one.  The dialog
 * manager of NT 3.x only moves the focus there, and Enter would then act on the
 * other button's choice.  Called after a message has been dispatched; nothing
 * is clicked, so nothing starts. */
#ifndef RDCH_WIZRADIO_H
#define RDCH_WIZRADIO_H

/* letters: the lower case mnemonic of each button from first to last. */
static void wiz_key_selects(HWND dialog, const MSG *typed, int first, int last,
                            const char *letters)
{
    HWND focus;
    int id;

    if (typed->message != WM_CHAR && typed->message != WM_SYSCHAR)
        return;
    focus = GetFocus();
    for (id = first; focus && id <= last; ++id)
        if ((typed->wParam | 32) == (WPARAM)letters[id - first] &&
            focus == GetDlgItem(dialog, id))
            CheckRadioButton(dialog, first, last, id);
}

#endif
