/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A topmost window that never takes the focus, closes after its time or by
 * its close box, and reports a click as the shell reports a balloon's.  It
 * follows rdc-usb-windows src/tree/rdcu_tr_popw.c and rdcu_tr_pop.c, cut to
 * one notice without a stem or a queue.  Only calls that NT 3.1 has: this
 * object is part of the image every NT version loads. */
#include "monpop.h"

#define POP_TIMER 1
#define POP_TIME 15000
#define POP_WIDTH 320
#define POP_PAD 8
#define POP_BOX 12
/* Breaks a path that has no space in it; NT 3.1 ignores it. */
#define POP_WRAP (DT_WORDBREAK | DT_NOPREFIX | 0x2000)

HWND mon_pop_window;
static HWND pop_owner;
static UINT pop_message;
static char pop_title[64], pop_text[640];
static int title_height;

void mon_pop_place(const RECT *screen, const RECT *work, int width, int height, POINT *at)
{
    /* A taskbar on the top or the left pushes the work area away from that
     * edge; otherwise it is at the bottom or the right. */
    at->x = work->left > screen->left ? work->left : work->right - width;
    at->y = work->top > screen->top ? work->top : work->bottom - height;
    if (at->x < work->left) at->x = work->left;
    if (at->y < work->top) at->y = work->top;
}

static void close_box(HWND w, RECT *box)
{
    GetClientRect(w, box);
    box->right -= POP_PAD / 2;
    box->left = box->right - POP_BOX;
    box->top = POP_PAD / 2;
    box->bottom = box->top + POP_BOX;
}

static void pop_paint(HWND w)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(w, &ps);
    HBRUSH back = CreateSolidBrush(GetSysColor(COLOR_INFOBK));
    HGDIOBJ font = GetStockObject(DEFAULT_GUI_FONT), old = NULL;
    RECT client, box, at;

    GetClientRect(w, &client);
    if (back) {
        FillRect(dc, &client, back);
        DeleteObject(back);
    }
    if (font) old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_INFOTEXT));
    at = client;
    at.left = at.top = POP_PAD;
    at.right -= POP_PAD + POP_BOX;
    at.bottom = POP_PAD + title_height;
    DrawTextA(dc, pop_title, -1, &at, DT_SINGLELINE | DT_NOPREFIX);
    at.top = at.bottom + POP_PAD / 2;
    at.right = client.right - POP_PAD;
    at.bottom = client.bottom - POP_PAD;
    DrawTextA(dc, pop_text, -1, &at, POP_WRAP);
    close_box(w, &box);
    MoveToEx(dc, box.left + 2, box.top + 2, NULL);
    LineTo(dc, box.right - 2, box.bottom - 2);
    MoveToEx(dc, box.right - 3, box.top + 2, NULL);
    LineTo(dc, box.left + 1, box.bottom - 2);
    if (old) SelectObject(dc, old);
    EndPaint(w, &ps);
}

static LRESULT CALLBACK pop_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    POINT at;
    RECT box;

    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_PAINT:
        pop_paint(w);
        return 0;
    case WM_LBUTTONUP:
        at.x = (short)LOWORD(lp);
        at.y = (short)HIWORD(lp);
        close_box(w, &box);
        if (!PtInRect(&box, at)) PostMessageA(pop_owner, pop_message, 0, MON_NIN_CLICK);
        DestroyWindow(w);
        return 0;
    case WM_RBUTTONUP:
    case WM_TIMER:
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, POP_TIMER);
        mon_pop_window = NULL;
        return 0;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

/* NT 3.1 has no lstrcpynA. */
static void copy(char *out, const char *text, unsigned size)
{
    unsigned n;

    for (n = 0; n + 1 < size && text[n]; ++n) out[n] = text[n];
    out[n] = 0;
}

void mon_pop_close(void)
{
    if (mon_pop_window) DestroyWindow(mon_pop_window);
}

int mon_pop_show(HINSTANCE instance, HWND owner, UINT message, const char *title, const char *text)
{
    static int registered;
    WNDCLASSA cls;
    RECT screen, work, size;
    POINT at;
    HDC dc;
    HGDIOBJ font = GetStockObject(DEFAULT_GUI_FONT), old = NULL;
    char *p = (char *)&cls;
    unsigned n;
    int width = POP_WIDTH, height;

    mon_pop_close();
    if (!registered) {
        for (n = 0; n < sizeof cls; ++n) p[n] = 0;
        cls.lpfnWndProc = pop_proc;
        cls.hInstance = instance;
        cls.hCursor = LoadCursorA(NULL, IDC_ARROW);
        cls.lpszClassName = "RdcHidNotice";
        if (!RegisterClassA(&cls)) return 0;
        registered = 1;
    }
    pop_owner = owner;
    pop_message = message;
    copy(pop_title, title, sizeof pop_title);
    copy(pop_text, text, sizeof pop_text);
    screen.left = screen.top = 0;
    screen.right = GetSystemMetrics(SM_CXSCREEN);
    screen.bottom = GetSystemMetrics(SM_CYSCREEN);
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0)) work = screen;
    if (width > work.right - work.left) width = work.right - work.left;
    dc = GetDC(NULL);
    if (font) old = SelectObject(dc, font);
    size.left = size.top = 0;
    size.right = width - 2 * POP_PAD;
    size.bottom = 0;
    DrawTextA(dc, pop_title, -1, &size, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
    title_height = size.bottom;
    size.right = width - 2 * POP_PAD - 2;
    size.bottom = 0;
    DrawTextA(dc, pop_text, -1, &size, POP_WRAP | DT_CALCRECT);
    if (old) SelectObject(dc, old);
    ReleaseDC(NULL, dc);
    /* The pads, the gap under the title and the frame. */
    height = title_height + size.bottom + 2 * POP_PAD + POP_PAD / 2 + 2;
    if (height > work.bottom - work.top) height = work.bottom - work.top;
    mon_pop_place(&screen, &work, width, height, &at);
    mon_pop_window = CreateWindowExA(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, "RdcHidNotice", "",
                                     WS_POPUP | WS_BORDER, at.x, at.y, width, height,
                                     NULL, NULL, instance, NULL);
    if (!mon_pop_window) return 0;
    /* A window that could not get its timer would never leave. */
    if (!SetTimer(mon_pop_window, POP_TIMER, POP_TIME, NULL)) {
        mon_pop_close();
        return 0;
    }
    ShowWindow(mon_pop_window, SW_SHOWNOACTIVATE);
    return 1;
}
