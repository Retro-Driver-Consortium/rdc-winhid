/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
/* Target drawing and window procedure adapted from TOUCHWIN 1.0 twctl.c. */
#include "calui.h"

#define CAL_CLASS "RdcHidCalibration"
#define CAL_DISPLAY_CHANGE 0x007e
#define CAL_DM_ORIENTATION 0x00000080UL
#define CAL_FRONT_MS 500
#define CAL_START_MS 250
#define CAL_HOT_ENTER 1
#define CAL_HOT_ESC 2
#define CAL_HOT_ENTER_TRIED 4
#define CAL_HOT_ESC_TRIED 8
#define CAL_WM_HOTKEY 0x0312

struct cal_display {
    unsigned width, height, rotation;
};

#ifndef CAL_NT31
typedef BOOL (WINAPI *cal_dpi_fn)(void);
typedef BOOL (WINAPI *cal_enum_fn)(LPCSTR, DWORD, DEVMODEA *);

static int windows_95(void)
{
    return app.vxd && app.os.dwMajorVersion == 4 && app.os.dwMinorVersion == 0;
}
#endif

void cal_dpi_aware(void)
{
#ifndef CAL_NT31
    HMODULE user = GetModuleHandleA("USER32.DLL");
    cal_dpi_fn aware = (cal_dpi_fn)GetProcAddress(user, "SetProcessDPIAware");
    if (aware) aware();
#endif
}

static struct cal_display display(void)
{
    struct cal_display result;
    HDC dc = GetDC(NULL);
    result.width = GetSystemMetrics(SM_CXSCREEN);
    result.height = GetSystemMetrics(SM_CYSCREEN);
    result.rotation = RDCH_CAL_UNBOUND;
    if (dc) {
        int width = GetDeviceCaps(dc, HORZRES);
        int height = GetDeviceCaps(dc, VERTRES);
        if (width > 0 && height > 0) {
            result.width = width;
            result.height = height;
        }
        ReleaseDC(NULL, dc);
    }
#ifndef CAL_NT31
    /* Width and height always come from the screen DC or the metrics: a
       display driver can report success with both size bits set and a size
       unrelated to the screen, as Windows 95 does. The enumeration supplies
       only the rotation, and Windows 95 skips it entirely. */
    if (!windows_95()) {
        HMODULE user = GetModuleHandleA("USER32.DLL");
        cal_enum_fn mode = (cal_enum_fn)GetProcAddress(user, "EnumDisplaySettingsA");
        DEVMODEA dm;
        /* The display union starts after dmFields. Its orientation DWORD
           follows POINTL, including with headers that only declare the
           original printer members of the union. */
        cf_zero(&dm, sizeof dm);
        dm.dmSize = sizeof dm;
        if (mode && mode(NULL, (DWORD)-1, &dm) && (dm.dmFields & CAL_DM_ORIENTATION) &&
            dm.dmSize >= (const BYTE *)&dm.dmFields - (const BYTE *)&dm + 16) {
            DWORD orientation = rdch_get32((const BYTE *)&dm.dmFields + 12);
            if (orientation <= 3) result.rotation = (unsigned)orientation * 90;
        }
    }
#endif
    return result;
}

unsigned cal_display_rotation(void)
{
    return display().rotation;
}

static void cal_target(HDC dc, unsigned width, unsigned height, unsigned step)
{
    int x = cal_unit_to_pixel(step & 1 ? 57343U : 8192U, width);
    int y = cal_unit_to_pixel(step & 2 ? 57343U : 8192U, height);
    HPEN pen = CreatePen(PS_SOLID, 3, RGB(200, 0, 0));
    HGDIOBJ old;
    HGDIOBJ brush;

    if (!pen) return;
    old = SelectObject(dc, pen);
    brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    MoveToEx(dc, x - CAL_TARGET_ARM, y, NULL); LineTo(dc, x + CAL_TARGET_ARM + 1, y);
    MoveToEx(dc, x, y - CAL_TARGET_ARM, NULL); LineTo(dc, x, y + CAL_TARGET_ARM + 1);
    Ellipse(dc, x - 10, y - 10, x + 11, y + 11);
    SelectObject(dc, brush);
    SelectObject(dc, old);
    DeleteObject(pen);
}

static void centered(HDC dc, const char *text, int width, int y)
{
    RECT rect;
    rect.left = 0;
    rect.right = width;
    rect.top = y;
    rect.bottom = y + CAL_PROMPT_HEIGHT;
    DrawTextA(dc, text, -1, &rect, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static void paint(HWND window, const struct cal_window *view)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(window, &ps);
    RECT rect;
    const char *prompt;
    unsigned i;

    GetClientRect(window, &rect);
    FillRect(dc, &rect, (HBRUSH)GetStockObject(WHITE_BRUSH));
    SetBkMode(dc, TRANSPARENT);
    if (view->choices) {
        unsigned start = view->selected / 8 * 8;
        centered(dc, view->heading, rect.right, rect.bottom / 4 - 32);
        for (i = start; i < view->choice_count && i < start + 8; ++i) {
            SetTextColor(dc, i == view->selected ? RGB(180, 0, 0) : RGB(0, 0, 0));
            centered(dc, view->choices[i], rect.right, rect.bottom / 4 + (i - start) * 24);
        }
        EndPaint(window, &ps);
        return;
    }
    if (view->starting)
        prompt = view->retry ? "Retry (R) or cancel (Esc)." : "Press Enter to start.";
    else if (view->preview) {
        prompt = "Check the result: draw on the screen, then choose Accept or Retry.";
        for (i = 0; i < view->count; ++i) {
            int x = cal_unit_to_pixel(view->trace[i].x, view->width);
            int y = cal_unit_to_pixel(view->trace[i].y, view->height);
            Ellipse(dc, x - 2, y - 2, x + 3, y + 3);
        }
        centered(dc, "Accept (A) / Retry (R)", rect.right, 28);
    } else {
        cal_target(dc, view->width, view->height, view->target);
        prompt = view->lift ? "Lift, then touch the next target" :
                              "Touch and hold the target until it moves. Press Esc to cancel.";
    }
    centered(dc, prompt, rect.right, view->preview ? 4 : (int)cal_prompt_top(rect.bottom));
    EndPaint(window, &ps);
}

static int changed(void *ctx)
{
    struct cal_window *view = ctx;
    struct cal_display current;

    if (view->changed) return 1;
    current = display();
    return cal_display_differs(view->width, view->height, view->rotation,
                               current.width, current.height, current.rotation);
}

/* The notification carries the new mode. By the time it is handled the mode
   can already be back at the recorded size, so sampling alone misses it. */
static int notified(const struct cal_window *view, LPARAM lp)
{
    unsigned width = LOWORD(lp), height = HIWORD(lp);
    return (width && width != view->width) || (height && height != view->height);
}

static void take_front(HWND window)
{
    SetForegroundWindow(window);
    SetFocus(window);
}

typedef BOOL (WINAPI *cal_register_fn)(HWND, int, UINT, UINT);
typedef BOOL (WINAPI *cal_unregister_fn)(HWND, int);

/* A program that came through the administrator question can be refused the
 * front: its window then has no keyboard. A hot key reaches it whichever
 * window has the keyboard, the key goes to no other window, and the program
 * that received it may take the front. Enter and Esc are hot keys only while
 * the start prompt is shown. Where the function is missing (Windows NT 3.1) or
 * another program holds the key, the keys arrive as before.
 *
 * A hot key repeats while it is held, and before Windows 7 that cannot be
 * turned off, so each is registered once its key is up: an Enter still held
 * from starting the program starts nothing. */
static void hot_keys(struct cal_window *view)
{
    cal_register_fn add = (cal_register_fn)GetProcAddress(GetModuleHandleA("USER32.DLL"),
                                                          "RegisterHotKey");

    if (!add) return;
    if (!(view->hot & CAL_HOT_ENTER_TRIED) && !(GetAsyncKeyState(VK_RETURN) & 0x8000)) {
        view->hot |= CAL_HOT_ENTER_TRIED;
        if (add(view->handle, CAL_HOT_ENTER, 0, VK_RETURN)) view->hot |= CAL_HOT_ENTER;
    }
    if (!(view->hot & CAL_HOT_ESC_TRIED) && !(GetAsyncKeyState(VK_ESCAPE) & 0x8000)) {
        view->hot |= CAL_HOT_ESC_TRIED;
        if (add(view->handle, CAL_HOT_ESC, 0, VK_ESCAPE)) view->hot |= CAL_HOT_ESC;
    }
}

static void drop_hot_keys(struct cal_window *view)
{
    cal_unregister_fn drop = (cal_unregister_fn)GetProcAddress(GetModuleHandleA("USER32.DLL"),
                                                               "UnregisterHotKey");

    if (!drop) return;
    if (view->hot & CAL_HOT_ENTER) drop(view->handle, CAL_HOT_ENTER);
    if (view->hot & CAL_HOT_ESC) drop(view->handle, CAL_HOT_ESC);
    view->hot = 0;
}

/* The taskbar and its balloons are topmost too and can be drawn over the
 * window without taking the front, so the order is asked for again. While
 * targets or their trace are shown the front is taken back as well. At the
 * start prompt only the order is restored: the keyboard stays
 * where the user put it. A window that is not in front leaves the topmost
 * windows and joins them again, which puts it above the others. */
static void keep_front(struct cal_window *view)
{
    rdch_u32 tick = GetTickCount();
    const UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;

    /* The chooser and the retry prompt are left where the user put them. */
    if (!view->handle || (view->starting && (view->retry || view->choices)) ||
        tick - view->fronted < (view->starting ? CAL_START_MS : CAL_FRONT_MS)) return;
    view->fronted = tick;
    if (view->starting && GetForegroundWindow() != view->handle)
        SetWindowPos(view->handle, HWND_NOTOPMOST, 0, 0, 0, 0, keep);
    SetWindowPos(view->handle, HWND_TOPMOST, 0, 0, 0, 0, keep);
    if (!view->starting && GetForegroundWindow() != view->handle) take_front(view->handle);
}

/* A key at the chooser, the start or retry prompt, or the targets. */
static void pressed(struct cal_window *view, unsigned vk)
{
    enum cal_key key = cal_key_from_vk(vk, view->starting && !view->retry);
    if (key == CAL_KEY_CANCEL ||
        (view->key == CAL_KEY_NONE && (view->starting || view->preview)))
        view->key = key;
}

static LRESULT CALLBACK cal_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    struct cal_window *view = (struct cal_window *)GetWindowLongA(window, GWL_USERDATA);

    if (message == WM_NCCREATE) {
        view = ((CREATESTRUCTA *)lp)->lpCreateParams;
        SetWindowLongA(window, GWL_USERDATA, (LONG)view);
    }
    if (!view) return DefWindowProcA(window, message, wp, lp);

    switch (message) {
    case WM_PAINT:
        paint(window, view);
        return 0;
    case WM_KEYDOWN:
        if (view->key == CAL_KEY_CANCEL) return 0;
        if (view->choices && (wp == VK_DOWN || wp == VK_UP || wp == VK_TAB)) {
            unsigned delta = wp == VK_UP || (wp == VK_TAB && GetKeyState(VK_SHIFT) < 0)
                           ? view->choice_count - 1 : 1;
            view->selected = (view->selected + delta) % view->choice_count;
            InvalidateRect(window, NULL, FALSE);
        } else if (!(lp & 0x40000000L) || wp == VK_ESCAPE) {
            pressed(view, (unsigned)wp);
        }
        return 0;
    case CAL_WM_HOTKEY:
        /* One still queued after the prompt has gone is not a key. */
        if (!view->hot) return 0;
        take_front(window);
        if (view->key != CAL_KEY_CANCEL)
            pressed(view, wp == CAL_HOT_ENTER ? VK_RETURN : VK_ESCAPE);
        return 0;
    case WM_LBUTTONDOWN:
        /* A program started from the background may have no keyboard. */
        take_front(window);
        return 0;
    case WM_CLOSE:
        view->key = CAL_KEY_CANCEL;
        return 0;
    case CAL_DISPLAY_CHANGE:
        if (notified(view, lp) || changed(view)) view->changed = 1;
        return 0;
    }
    return DefWindowProcA(window, message, wp, lp);
}

static void pump(struct cal_window *view)
{
    MSG msg;
    unsigned budget = 64;
    /* Dispatch paints for the disabled Settings window as well as this view. */
    while (budget-- && PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            view->key = CAL_KEY_CANCEL;
            PostQuitMessage((int)msg.wParam);
            break;
        }
        DispatchMessageA(&msg);
    }
}

static enum cal_key poll(void *ctx)
{
    struct cal_window *view = ctx;
    enum cal_key key;
    pump(view);
    keep_front(view);
    key = view->key;
    view->key = CAL_KEY_NONE;
    return key;
}

static unsigned rotation(void *ctx)
{
    (void)ctx;
    return cal_display_rotation();
}

static void target(void *ctx, unsigned index, enum cal_target_state state)
{
    struct cal_window *view = ctx;
    view->starting = view->preview = 0;
    view->target = index;
    view->lift = index != 0 || state == CAL_TARGET_REDRAW;
    InvalidateRect(view->handle, NULL, FALSE);
    UpdateWindow(view->handle);
}

static void preview(void *ctx, const struct rdch_cal_point *points, unsigned count)
{
    struct cal_window *view = ctx;
    int opening = points && !view->preview;
    if (opening) pump(view);
    view->preview = points != NULL;
    view->count = count <= CAL_TRACE_MAX ? count : CAL_TRACE_MAX;
    cf_zero(view->trace, sizeof view->trace);
    if (view->count)
        CopyMemory(view->trace, points, view->count * sizeof *points);
    InvalidateRect(view->handle, NULL, FALSE);
    if (opening) UpdateWindow(view->handle);
}

static rdch_u32 now(void *ctx)
{
    (void)ctx;
    return GetTickCount();
}

static void pause_ms(void *ctx, rdch_u32 ms)
{
    (void)ctx;
    Sleep(ms);
}

static int open_view(struct cal_window *view)
{
    static int registered;
    struct cal_display current = display();

    /* The UI thread opens both views. Windows 95 can leave last error zero
       on duplicate registration, so keep the class after the chooser closes. */
    if (!registered) {
        WNDCLASSA wc;
        cf_zero(&wc, sizeof wc);
        wc.lpfnWndProc = cal_proc;
        wc.hInstance = app.instance;
        wc.hCursor = LoadCursorA(NULL, IDC_CROSS);
        wc.lpszClassName = CAL_CLASS;
        if (!RegisterClassA(&wc)) return 0;
        registered = 1;
    }
    view->width = current.width;
    view->height = current.height;
    view->rotation = current.rotation;
    if (view->width < 2 || view->height < 2 ||
        view->width > 65536UL || view->height > 65536UL) return 0;
    view->handle = CreateWindowExA(WS_EX_TOPMOST, CAL_CLASS, CAL_TITLE,
        WS_POPUP | WS_VISIBLE, 0, 0, view->width, view->height,
        NULL, NULL, app.instance, view);
    if (!view->handle) return 0;
    view->fronted = GetTickCount();
    take_front(view->handle);
    return 1;
}

int cal_window_open(struct cal_window *view, struct cal_ui *ui, struct cal_clock *clock)
{
    cf_zero(view, sizeof *view);
    view->starting = 1;
    if (!open_view(view)) return 0;
    ui->ctx = view;
    ui->show_target = target;
    ui->show_preview = preview;
    ui->poll_key = poll;
    ui->display_rotation = rotation;
    ui->display_changed = changed;
    clock->ctx = view;
    clock->now_ms = now;
    clock->sleep_ms = pause_ms;
    return 1;
}

void cal_window_close(struct cal_window *view)
{
    if (view->handle) DestroyWindow(view->handle);
    cf_zero(view, sizeof *view);
}

enum cal_key cal_window_ready(struct cal_window *view, int retry)
{
    enum cal_key key;
    view->starting = 1;
    view->retry = retry;
    InvalidateRect(view->handle, NULL, FALSE);
    for (;;) {
        if (!retry && !view->choices) hot_keys(view);
        key = poll(view);
        /* A stale full-screen prompt closes; the caller reads the latch. The
           mode can change after open_view() sampled it and before the window
           receives the notification, so each poll also samples the display. */
        if (!view->choices && changed(view)) {
            view->changed = 1;
            key = CAL_KEY_CANCEL;
            break;
        }
        if (key == CAL_KEY_CANCEL || key == (retry ? CAL_KEY_RETRY : CAL_KEY_ACCEPT))
            break;
        Sleep(20);
    }
    drop_hot_keys(view);
    return key;
}

int cal_window_choose(const char *title, const char *const *choices, unsigned count)
{
    struct cal_window view;
    int result;
    if (count == 1) return 0;
    cf_zero(&view, sizeof view);
    view.choices = choices;
    view.choice_count = count;
    view.heading = title;
    if (!open_view(&view)) return -2;
    result = cal_window_ready(&view, 0) == CAL_KEY_ACCEPT ? (int)view.selected : -1;
    cal_window_close(&view);
    return result;
}
