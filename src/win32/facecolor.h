/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Our windows are painted COLOR_BTNFACE, but Windows gives the labels and check
 * boxes of a program stamped for Windows 3.10 the window colour.  face_color()
 * answers those two messages, for the status window's icon square too, which
 * stands on the same grey.  Every other control is left to Windows: a read
 * only or disabled edit field sends the static message too.  One brush of our
 * own, as NT 3.1 has no GetSysColorBrush; it is dropped when the colours change
 * or the window goes. */
#ifndef RDCH_FACECOLOR_H
#define RDCH_FACECOLOR_H

static HBRUSH face_brush;

/* 1 when the message is answered in *answer. */
static int face_color(UINT message, WPARAM wp, LPARAM lp, LRESULT *answer)
{
    char name[8];
    HWND child = (HWND)lp;
    COLORREF text;

    if (message == WM_SYSCOLORCHANGE || message == WM_DESTROY) {
        if (face_brush)
            DeleteObject(face_brush);
        face_brush = NULL;
        return 0;
    }
    if (message != WM_CTLCOLORSTATIC && message != WM_CTLCOLORBTN)
        return 0;
    if (!GetClassNameA(child, name, sizeof(name)) ||
        (lstrcmpiA(name, "Static") && lstrcmpiA(name, "Button")))
        return 0;
    if (!face_brush)
        face_brush = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
    if (!face_brush)
        return 0;
    /* A disabled label stays grey.  COLOR_GRAYTEXT reads 0 where the display
     * has no grey to give: that black is kept, except on a black face. */
    text = GetSysColor(COLOR_BTNTEXT);
    if (!IsWindowEnabled(child)) {
        COLORREF grey = GetSysColor(COLOR_GRAYTEXT);
        if (grey || GetSysColor(COLOR_BTNFACE))
            text = grey;
    }
    SetBkColor((HDC)wp, GetSysColor(COLOR_BTNFACE));
    SetTextColor((HDC)wp, text);
    *answer = (LRESULT)face_brush;
    return 1;
}

#endif
