/* SPDX-License-Identifier: GPL-2.0-or-later */
/* No C runtime: both Setups link without one. */
#include <windows.h>
#include "setupwiz.h"
#ifdef SETUPWIZ_RAISE_BOXES
#include "wizraise.h"
#endif
#include "wizradio.h"

#define WIZ_SHOW (WM_USER + 100)
#define WIZ_CLOSE (WM_USER + 101)
#define WIZ_TEXT 32768
#define WIZ_TEMPLATE 8192
/* The progress bar's messages, the same in every common control library. */
#define WIZ_PBM_SETRANGE (WM_USER + 1)
#define WIZ_PBM_SETPOS (WM_USER + 2)

#define SETUPWIZ_HOMES (SETUPWIZ_DEVICES_LAST - SETUPWIZ_DEVICES_FIRST + 1)

static struct {
    HANDLE thread, ready, done;
    HWND window, bar;
    const struct setupwiz_request *request;
    struct wizflow flow;
    int answer;
    int step;            /* the progress bar's place */
    int focus_text;
    int homed;
    char face[16];
    HFONT bold;
    unsigned rows, top;
    int height[SETUPWIZ_ROWS];       /* of each row, in pixels */
    RECT list;                       /* where the rows lie */
    /* The Setup's own controls below the rows, at their template places. */
    POINT home[SETUPWIZ_HOMES];
    unsigned char gone[SETUPWIZ_DEVICES_LAST - SETUPWIZ_DEVICES_FIRST + 1];
    unsigned points;
    unsigned long style;
} wiz;

static char wiz_shown[WIZ_TEXT];
static unsigned char wiz_dialog[WIZ_TEMPLATE];
static struct setupwiz_row wiz_row[SETUPWIZ_ROWS];

static const unsigned char *load_template(int id, unsigned *length)
{
    HRSRC found = FindResourceA(NULL, MAKEINTRESOURCEA(id), MAKEINTRESOURCEA(5));
    HGLOBAL loaded = found ? LoadResource(NULL, found) : NULL;

    if (!loaded)
        return NULL;
    *length = (unsigned)SizeofResource(NULL, found);
    return (const unsigned char *)LockResource(loaded);
}

/* The dialog font and the look of this Windows. */
static void choose_look(void)
{
    DWORD version = GetVersion();
    unsigned major = LOBYTE(LOWORD(version)), minor = HIBYTE(LOWORD(version));
    int nt = !(version & 0x80000000UL);
    const char *face = "MS Sans Serif";

    wiz.points = 8;
    if (nt && major >= 6 && GetSystemMetrics(SM_CYSCREEN) >= 600) {
        face = "Segoe UI";
        wiz.points = 9;
    } else if (nt && major >= 5)
        face = "Tahoma";
    {
        unsigned i = 0;
        do
            wiz.face[i] = face[i];
        while (face[i++]);
    }
    /* DS_3DLOOK: these images run as version 3.10 programs, which Windows 95
     * and later otherwise draw as Windows 3.1 did. */
    wiz.style = major >= 4 ? 4UL : 0UL;
    /* The manifest of XP and later names common controls 6; they theme the
     * buttons once their library is in the process. */
    if (nt && (major > 5 || (major == 5 && minor))) {
        HMODULE controls = LoadLibraryA("comctl32.dll");
        FARPROC init = controls ? GetProcAddress(controls, "InitCommonControls") : NULL;
        if (init)
            ((void (WINAPI *)(void))init)();
    }
}

static void centre(HWND window)
{
    RECT own, area;

    GetWindowRect(window, &own);
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &area, 0)) {
        area.left = area.top = 0;
        area.right = GetSystemMetrics(SM_CXSCREEN);
        area.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    own.right -= own.left;
    own.bottom -= own.top;
    own.left = area.left + (area.right - area.left - own.right) / 2;
    own.top = area.top + (area.bottom - area.top - own.bottom) / 2;
    SetWindowPos(window, NULL, own.left < 0 ? 0 : own.left, own.top < 0 ? 0 : own.top,
                 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

static void show_control(HWND dialog, int id, int visible)
{
    HWND control = GetDlgItem(dialog, id);

    ShowWindow(control, visible ? SW_SHOW : SW_HIDE);
    EnableWindow(control, visible);
}

static void show_devices(HWND dialog, int visible)
{
    HWND child;

    for (child = GetWindow(dialog, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        int id = GetDlgCtrlID(child);
        if (id >= SETUPWIZ_DEVICES_FIRST && id <= SETUPWIZ_DEVICES_LAST)
            ShowWindow(child, visible && !wiz.gone[id - SETUPWIZ_DEVICES_FIRST] ? SW_SHOW : SW_HIDE);
    }
}

/* The controls are filled once for each request, so that what the user ticked
 * stays through the other pages; the ones it hides stay hidden. */
static void remember_hidden(HWND dialog)
{
    HWND child;

    for (child = GetWindow(dialog, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        int id = GetDlgCtrlID(child);
        if (id >= SETUPWIZ_DEVICES_FIRST && id <= SETUPWIZ_DEVICES_LAST)
            wiz.gone[id - SETUPWIZ_DEVICES_FIRST] = !(GetWindowLongA(child, GWL_STYLE) & WS_VISIBLE);
    }
}

static void fill_rows(HWND dialog, const struct setupwiz_devices *devices, int fresh);

/* The template's Devices controls, ids from SETUPWIZ_DEVICES_FIRST: where the
 * template put them, and then moved by "up" pixels, so that they follow the
 * last row. */
static void move_below(HWND dialog, int up, int remember)
{
    int i;

    for (i = 0; i < SETUPWIZ_HOMES; ++i) {
        HWND control = GetDlgItem(dialog, SETUPWIZ_DEVICES_FIRST + i);

        if (!control)
            continue;
        if (remember) {
            RECT r;
            GetWindowRect(control, &r);
            MapWindowPoints(NULL, dialog, (LPPOINT)&r, 2);
            wiz.home[i].x = r.left;
            wiz.home[i].y = r.top;
        } else
            SetWindowPos(control, NULL, wiz.home[i].x, wiz.home[i].y - up, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void fill_devices(HWND dialog, const struct setupwiz_devices *devices)
{
    unsigned i;

    for (i = 0; i < sizeof(wiz.gone); ++i)
        wiz.gone[i] = 0;
    if (!wiz.homed) {
        move_below(dialog, 0, 1);
        wiz.homed = 1;
    }
    show_devices(dialog, 1);
    devices->init(dialog, devices->context);
    remember_hidden(dialog);
    fill_rows(dialog, devices, 1);
}

static void default_button(HWND dialog, int id)
{
    static const int buttons[] = { IDOK, IDCANCEL, IDC_WIZ_BACK };
    unsigned i;

    SendMessageA(dialog, DM_SETDEFID, id, 0);
    for (i = 0; i < 3; ++i)
        SendDlgItemMessageA(dialog, buttons[i], BM_SETSTYLE,
                            buttons[i] == id ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON, TRUE);
}

static int units(HWND dialog, int y)
{
    RECT r;

    r.left = r.top = r.right = 0;
    r.bottom = y;
    MapDialogRect(dialog, &r);
    return r.bottom;
}

static void place(HWND dialog, int id, int x, int y, int width, int height, int visible)
{
    HWND control = GetDlgItem(dialog, id);

    MoveWindow(control, x, y, width, height, TRUE);
    ShowWindow(control, visible ? SW_SHOW : SW_HIDE);
}

/* Rows out of view are put far to the left rather than hidden, so that Tab
 * still reaches them; the one with the focus is brought into view. */
static void lay_rows(HWND dialog, int visible)
{
    int width = wiz.list.right - wiz.list.left, room = wiz.list.bottom - wiz.list.top;
    int y = wiz.list.top, bar = GetSystemMetrics(SM_CXVSCROLL), total = 0;
    unsigned i, fit, last;

    for (i = 0; i < wiz.rows; ++i)
        total += wiz.height[i];
    move_below(dialog, total < room ? room - total : 0, 0);
    if (total > room)
        width -= bar + 4;
    else
        wiz.top = 0;
    fit = wiz_rows_fit(wiz.height, wiz.rows, wiz.top, room);
    for (i = 0; i < wiz.rows; ++i) {
        int in = i >= wiz.top && i < wiz.top + fit;
        int x = in ? wiz.list.left : -20000;
        int line = units(dialog, 10);

        place(dialog, IDC_WIZ_ROW + i, x, in ? y : 0, width * 23 / 30, line, visible);
        place(dialog, IDC_WIZ_STATE + i, x + width * 23 / 30 + 4, in ? y + 1 : 0,
              width - width * 23 / 30 - 4, line - 1, visible);
        place(dialog, IDC_WIZ_DETAIL + i, x + units(dialog, 9), in ? y + line : 0,
              width - units(dialog, 9), wiz.height[i] - line - 1,
              visible && wiz_row[i].detail[0]);
        if (in)
            y += wiz.height[i];
    }
    last = 0;
    while (last + 1 < wiz.rows && last + wiz_rows_fit(wiz.height, wiz.rows, last, room) < wiz.rows)
        ++last;
    place(dialog, IDC_WIZ_SCROLL, wiz.list.right - bar, wiz.list.top, bar, room,
          visible && total > room);
    SetScrollRange(GetDlgItem(dialog, IDC_WIZ_SCROLL), SB_CTL, 0, (int)last, FALSE);
    SetScrollPos(GetDlgItem(dialog, IDC_WIZ_SCROLL), SB_CTL, (int)wiz.top, TRUE);
}

/* The height a row's second lines take when wrapped to the list's width, less
 * the room a scroll bar may want. */
static int detail_height(HWND dialog, const char *text)
{
    HDC dc;
    HGDIOBJ old;
    RECT r;

    if (!text[0])
        return 0;
    r.left = r.top = r.bottom = 0;
    r.right = wiz.list.right - wiz.list.left - units(dialog, 9) -
              GetSystemMetrics(SM_CXVSCROLL) - 4;
    dc = GetDC(dialog);
    if (!dc)
        return units(dialog, 9);
    old = SelectObject(dc, (HGDIOBJ)SendMessageA(dialog, WM_GETFONT, 0, 0));
    DrawTextA(dc, text, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_LEFT);
    SelectObject(dc, old);
    ReleaseDC(dialog, dc);
    return r.bottom;
}

static HWND make(HWND dialog, const char *class_name, DWORD style, int id, HWND *after)
{
    HWND control = CreateWindowExA(0, class_name, "", WS_CHILD | style, 0, 0, 0, 0, dialog,
                                   (HMENU)(UINT_PTR)id, GetModuleHandleA(NULL), NULL);

    SendMessageA(control, WM_SETFONT, SendMessageA(dialog, WM_GETFONT, 0, 0), FALSE);
    /* Tab goes through the rows from the top. */
    SetWindowPos(control, *after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    *after = control;
    return control;
}

/* The rows' texts and ticks; their controls are made where the count is new. */
static void fill_rows(HWND dialog, const struct setupwiz_devices *devices, int fresh)
{
    unsigned i, count = devices->rows(devices->context, wiz_row, SETUPWIZ_ROWS);

    if (fresh || count != wiz.rows) {
        HWND after = GetDlgItem(dialog, IDC_WIZ_SUB);

        for (i = 0; i < SETUPWIZ_ROWS; ++i) {
            DestroyWindow(GetDlgItem(dialog, IDC_WIZ_ROW + i));
            DestroyWindow(GetDlgItem(dialog, IDC_WIZ_STATE + i));
            DestroyWindow(GetDlgItem(dialog, IDC_WIZ_DETAIL + i));
        }
        DestroyWindow(GetDlgItem(dialog, IDC_WIZ_SCROLL));
        for (i = 0; i < count; ++i) {
            make(dialog, "BUTTON", BS_AUTOCHECKBOX | WS_TABSTOP, IDC_WIZ_ROW + i, &after);
            make(dialog, "STATIC", SS_LEFT | SS_NOPREFIX, IDC_WIZ_STATE + i, &after);
            make(dialog, "STATIC", SS_LEFT | SS_NOPREFIX, IDC_WIZ_DETAIL + i, &after);
        }
        /* A tab stop: the arrow keys reach rows that take no focus. */
        make(dialog, "SCROLLBAR", SBS_VERT | WS_TABSTOP, IDC_WIZ_SCROLL, &after);
        wiz.rows = count;
        wiz.top = 0;
        GetWindowRect(GetDlgItem(dialog, IDC_WIZ_LIST), &wiz.list);
        MapWindowPoints(NULL, dialog, (LPPOINT)&wiz.list, 2);
    }
    if (fresh)
        move_below(dialog, 0, 0);
    for (i = 0; i < count; ++i) {
        const struct setupwiz_row *row = &wiz_row[i];
        wiz.height[i] = units(dialog, 11) + detail_height(dialog, row->detail);
        /* A row taller than the list would never be shown: it is cut. */
        if (wiz.height[i] > wiz.list.bottom - wiz.list.top)
            wiz.height[i] = wiz.list.bottom - wiz.list.top;
        SetDlgItemTextA(dialog, IDC_WIZ_ROW + i, row->name);
        SetDlgItemTextA(dialog, IDC_WIZ_STATE + i, row->state);
        SetDlgItemTextA(dialog, IDC_WIZ_DETAIL + i, row->detail);
        CheckDlgButton(dialog, IDC_WIZ_ROW + i, row->on != 0);
        EnableWindow(GetDlgItem(dialog, IDC_WIZ_ROW + i), row->enabled);
    }
}

static void show_rows(HWND dialog, int visible)
{
    if (wiz.rows)
        lay_rows(dialog, visible);
}

static void scroll(HWND dialog, int code, int thumb)
{
    int top = (int)wiz.top, least, most;

    GetScrollRange(GetDlgItem(dialog, IDC_WIZ_SCROLL), SB_CTL, &least, &most);
    if (code == SB_LINEUP || code == SB_PAGEUP)
        --top;
    else if (code == SB_LINEDOWN || code == SB_PAGEDOWN)
        ++top;
    else if (code == SB_TOP)
        top = least;
    else if (code == SB_BOTTOM)
        top = most;
    else if (code == SB_THUMBTRACK || code == SB_THUMBPOSITION)
        top = thumb;
    else
        return;
    wiz.top = (unsigned)(top < least ? least : top > most ? most : top);
    lay_rows(dialog, 1);
}

/* After a key or a click: the row with the focus is in view. */
static void follow_focus(HWND dialog)
{
    int id;
    unsigned top;

    if (wiz.flow.page != WIZ_DEVICES || !wiz.rows || !GetFocus())
        return;
    id = GetDlgCtrlID(GetFocus()) - IDC_WIZ_ROW;
    if (id < 0 || id >= (int)wiz.rows)
        return;
    top = wiz_rows_top(wiz.height, wiz.rows, wiz.top, (unsigned)id,
                       wiz.list.bottom - wiz.list.top);
    if (top != wiz.top) {
        wiz.top = top;
        lay_rows(dialog, 1);
    }
}

/* The bar where Windows has no common controls. */
static void draw_bar(HWND dialog)
{
    HWND bar = GetDlgItem(dialog, IDC_WIZ_BAR);
    HDC dc = GetDC(bar);
    RECT area, block;

    if (!dc)
        return;
    GetClientRect(bar, &area);
    FillRect(dc, &area, (HBRUSH)(COLOR_WINDOW + 1));
    block = area;
    block.left = area.right * wiz.step / 100;
    block.right = block.left + area.right / 5;
    if (block.right > area.right)
        block.right = area.right;
    FillRect(dc, &block, (HBRUSH)(COLOR_HIGHLIGHT + 1));
    ReleaseDC(bar, dc);
}

static void make_bar(HWND dialog)
{
    HMODULE controls = LoadLibraryA("comctl32.dll");
    FARPROC init = controls ? GetProcAddress(controls, "InitCommonControls") : NULL;
    RECT area;

    if (!init)
        return;
    ((void (WINAPI *)(void))init)();
    GetWindowRect(GetDlgItem(dialog, IDC_WIZ_BAR), &area);
    MapWindowPoints(NULL, dialog, (LPPOINT)&area, 2);
    wiz.bar = CreateWindowExA(0, "msctls_progress32", "", WS_CHILD, area.left, area.top,
                              area.right - area.left, area.bottom - area.top, dialog, NULL,
                              GetModuleHandleA(NULL), NULL);
    if (wiz.bar)
        SendMessageA(wiz.bar, WIZ_PBM_SETRANGE, 0, MAKELPARAM(0, 100));
}

static void set_body(HWND dialog, const char *text, int height)
{
    RECT place;
    HWND body = GetDlgItem(dialog, IDC_WIZ_BODY);

    place.left = 6;
    place.top = 26;
    place.right = 308;
    place.bottom = 26 + height;
    MapDialogRect(dialog, &place);
    MoveWindow(body, place.left, place.top, place.right - place.left, place.bottom - place.top, TRUE);
    wiz_crlf(text, wiz_shown, sizeof(wiz_shown));
    SetWindowTextA(body, wiz_shown);
    SendMessageA(body, EM_SETSEL, 0, 0);
    {
        HDC dc = GetDC(body);
        HGDIOBJ old = SelectObject(dc, (HGDIOBJ)SendMessageA(body, WM_GETFONT, 0, 0));
        TEXTMETRICA metric;
        RECT area;

        GetTextMetricsA(dc, &metric);
        SelectObject(dc, old);
        ReleaseDC(body, dc);
        GetClientRect(body, &area);
        ShowScrollBar(body, SB_VERT,
                      SendMessageA(body, EM_GETLINECOUNT, 0, 0) * metric.tmHeight >
                      area.bottom - area.top);
    }
}

/* On the Devices page "Next >" waits for a tick: a row, or the serial box. */
static void ready_next(HWND dialog)
{
    const struct setupwiz_devices *devices = wiz.request->devices;
    int ready;
    unsigned i;

    if (wiz.flow.page != WIZ_DEVICES || !devices)
        return;
    ready = devices->serial_box && IsDlgButtonChecked(dialog, devices->serial_box) == 1;
    for (i = 0; !ready && i < wiz.rows; ++i)
        ready = IsDlgButtonChecked(dialog, IDC_WIZ_ROW + i) == 1;
    EnableWindow(GetDlgItem(dialog, IDOK), ready);
}

static void show_page(HWND dialog)
{
    const struct setupwiz_request *r = wiz.request;
    int page = wiz.flow.page;
    int devices = page == WIZ_DEVICES, finish = page == WIZ_FINISH, busy = page == WIZ_PROGRESS;
    int body = page == WIZ_SUMMARY || page == WIZ_NOTE || finish;
    int cancel = wizflow_has_cancel(&wiz.flow);
    int focus = IDOK;
    const char *heading = "", *sub = "", *next = "&Next >";

    switch (page) {
    case WIZ_WELCOME:
        /* Draft */
        heading = "Welcome to RDC WinHID Setup";
        break;
    case WIZ_DEVICES:
        heading = "Devices";
        sub = "Choose what to install.";
        break;
    case WIZ_SUMMARY:
        /* Draft */
        heading = "Summary";
        if (!wiz.flow.question)
            next = "OK";
        else if (r->install)
            next = "&Install";
        break;
    case WIZ_NOTE:
        next = "OK";
        break;
    case WIZ_PROGRESS:
        /* Draft */
        heading = "Progress";
        sub = "Setup is working. Please wait.";
        break;
    default:
        /* Draft */
        heading = "Finish";
        next = "&Finish";
        break;
    }
    SetDlgItemTextA(dialog, IDC_WIZ_HEADING, heading);
    SetDlgItemTextA(dialog, IDC_WIZ_SUB, sub);
    SetDlgItemTextA(dialog, IDOK, next);
    /* Draft */
    SetDlgItemTextA(dialog, IDC_WIZ_INTRO,
                    "Setup installs the RDC WinHID drivers for keyboards, mice, touch pads, touch screens and game pads.\r\n\r\nSelect Next to continue.");
    show_control(dialog, IDC_WIZ_INTRO, page == WIZ_WELCOME);
    show_control(dialog, IDC_WIZ_BODY, body);
    if (body)
        set_body(dialog, r->text, finish && r->restart ? 144 : 170);
    show_control(dialog, IDC_WIZ_NOW, finish && r->restart);
    show_control(dialog, IDC_WIZ_LATER, finish && r->restart);
    if (finish && r->restart)
        CheckRadioButton(dialog, IDC_WIZ_NOW, IDC_WIZ_LATER, IDC_WIZ_NOW);
    show_devices(dialog, devices);
    show_rows(dialog, devices && r->devices);
    show_control(dialog, IDC_WIZ_BACK, wizflow_has_back(&wiz.flow));
    show_control(dialog, IDC_WIZ_BAR, busy && !wiz.bar);
    if (wiz.bar)
        ShowWindow(wiz.bar, busy ? SW_SHOW : SW_HIDE);
    show_control(dialog, IDOK, !busy);
    show_control(dialog, IDCANCEL, cancel);
    EnableMenuItem(GetSystemMenu(dialog, FALSE), SC_CLOSE,
                   MF_BYCOMMAND | (busy ? MF_GRAYED : MF_ENABLED));
    if (busy) {
        wiz.step = 0;
        SetTimer(dialog, 1, 150, NULL);
    } else
        KillTimer(dialog, 1);
    /* On NT 3.x Program Manager lies over the wizard after Setup has made its
       icons through it, and Enter would then start one of them. */
    if (wizflow_takes_front(page))
        SetForegroundWindow(dialog);
    if (devices) {
        HWND first = GetNextDlgTabItem(dialog, GetDlgItem(dialog, IDC_WIZ_SUB), FALSE);
        default_button(dialog, IDOK);
        ready_next(dialog);
        /* With no row to tick, Enter must not leave the page. */
        if (!IsWindowEnabled(GetDlgItem(dialog, IDOK)) && first == GetDlgItem(dialog, IDC_WIZ_BACK))
            first = GetDlgItem(dialog, IDCANCEL);
        SetFocus(first);
    } else if (!busy) {
        if (page == WIZ_SUMMARY && cancel && r->default_cancel && !r->install)
            focus = IDCANCEL;
        default_button(dialog, focus);
        SetFocus(GetDlgItem(dialog, finish && r->restart ? IDC_WIZ_NOW : focus));
    }
}

static void answer(HWND dialog, int value)
{
    wiz.answer = value;
    /* Nothing is taken until the next request: a second click must not answer
     * it. The progress page is on the screen before the caller goes on. */
    wiz.flow.page = WIZ_PROGRESS;
    show_page(dialog);
    UpdateWindow(dialog);
    SetEvent(wiz.done);
}

static void pressed(HWND dialog, int value)
{
    if (value == SETUPWIZ_STAY)
        show_page(dialog);
    else
        answer(dialog, value);
}

static void cancel(HWND dialog)
{
    if (wiz.flow.page == WIZ_PROGRESS)
        return;
    if (wiz.flow.page == WIZ_NOTE || (wiz.flow.page == WIZ_SUMMARY && !wiz.flow.question)) {
        answer(dialog, SETUPWIZ_OK);
        return;
    }
    if (wiz.flow.page == WIZ_FINISH) {
        answer(dialog, SETUPWIZ_OK);
        return;
    }
    /* Draft */
    if (wiz.flow.touched &&
        MessageBoxA(dialog, "Cancel Setup? Nothing has been changed yet.", wiz.request->title,
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    answer(dialog, SETUPWIZ_CANCEL);
}

/* The program's own icon for the title bar and the taskbar. A dialog has none
 * until it is told; Windows before 4.0 ignores the message. The templates have
 * no DS_MODALFRAME: with it Windows 2000 draws no icon at all. */
void setupwiz_icon(HWND dialog)
{
    HICON icon = LoadIconA(GetModuleHandleA(NULL), MAKEINTRESOURCEA(1));

    if (icon) {
        SendMessageA(dialog, 0x0080 /* WM_SETICON */, 1 /* big */, (LPARAM)icon);
        SendMessageA(dialog, 0x0080, 0 /* small */, (LPARAM)icon);
    }
}

static BOOL CALLBACK wizard_proc(HWND dialog, UINT message, WPARAM w, LPARAM l)
{
    const struct setupwiz_request *r = wiz.request;
    int id = (int)LOWORD(w);

    switch (message) {
    case WM_INITDIALOG:
        setupwiz_icon(dialog);
        make_bar(dialog);
        return FALSE;
    case WIZ_SHOW: {
        int value;
        wiz.request = r = (const struct setupwiz_request *)l;
        SetWindowTextA(dialog, r->title);
        if (!wiz.bold) {
            LOGFONTA font;
            HGDIOBJ own = (HGDIOBJ)SendMessageA(dialog, WM_GETFONT, 0, 0);
            if (own && GetObjectA(own, sizeof(font), &font)) {
                font.lfWeight = FW_BOLD;
                wiz.bold = CreateFontIndirectA(&font);
            }
            if (wiz.bold)
                SendDlgItemMessageA(dialog, IDC_WIZ_HEADING, WM_SETFONT, (WPARAM)wiz.bold, TRUE);
        }
        ResetEvent(wiz.done);
        value = wizflow_enter(&wiz.flow, r->kind, r->question, r->can_back);
        if (r->devices)
            fill_devices(dialog, r->devices);
        show_page(dialog);
        /* NT 3.x can leave the window of a program started from Program
         * Manager behind it, where no taskbar shows it. */
        ShowWindow(dialog, SW_SHOW);
        SetForegroundWindow(dialog);
        if (value != SETUPWIZ_STAY)
            answer(dialog, value);
        return TRUE;
    }
    case WIZ_CLOSE:
        DestroyWindow(dialog);
        PostQuitMessage(0);
        return TRUE;
    case WM_VSCROLL:
        if ((HWND)l && (HWND)l == GetDlgItem(dialog, IDC_WIZ_SCROLL) && r && r->devices)
            scroll(dialog, LOWORD(w), (short)HIWORD(w));
        return TRUE;
    case WM_TIMER:
        wiz.step = (wiz.step + 4) % 100;
        if (wiz.bar)
            SendMessageA(wiz.bar, WIZ_PBM_SETPOS, wiz.step, 0);
        else
            draw_bar(dialog);
#ifdef SETUPWIZ_RAISE_BOXES
        wiz_drop_behind_box(dialog);
#endif
        return TRUE;
    case WM_CLOSE:
        cancel(dialog);
        return TRUE;
    case WM_COMMAND:
        if (!r)
            break;
        if (id >= IDC_WIZ_ROW && id < IDC_WIZ_ROW + SETUPWIZ_ROWS) {
            if (wiz.flow.page == WIZ_DEVICES && r->devices && HIWORD(w) == BN_CLICKED) {
                r->devices->toggle(r->devices->context, id - IDC_WIZ_ROW,
                                   IsDlgButtonChecked(dialog, id) == 1);
                wiz.flow.touched = 1;
                fill_rows(dialog, r->devices, 0);
                lay_rows(dialog, 1);
                ready_next(dialog);
            }
            return TRUE;
        }
        if (id >= SETUPWIZ_DEVICES_FIRST && id <= SETUPWIZ_DEVICES_LAST) {
            if (wiz.flow.page == WIZ_DEVICES && r->devices) {
                r->devices->command(dialog, id, HIWORD(w), r->devices->context);
                /* A click can bring a control up or take it away. */
                remember_hidden(dialog);
            }
            if (wiz.flow.page == WIZ_DEVICES && (HIWORD(w) == BN_CLICKED || HIWORD(w) == CBN_SELCHANGE)) {
                wiz.flow.touched = 1;
                /* A choice below the list can change what a row says. */
                if (r->devices) {
                    fill_rows(dialog, r->devices, 0);
                    lay_rows(dialog, 1);
                    ready_next(dialog);
                }
            }
            return TRUE;
        }
        if (id == IDCANCEL) {
            cancel(dialog);
            return TRUE;
        }
        if (wiz.flow.page == WIZ_PROGRESS)
            return TRUE;
        if (id == IDOK) {
            int changed = 0;
            /* Windows before 4.0 can send Enter to a greyed default button. */
            if (!IsWindowEnabled(GetDlgItem(dialog, IDOK)))
                return TRUE;
            if (wiz.flow.page == WIZ_DEVICES && r->devices) {
                changed = r->devices->changed(dialog, r->devices->context);
                if (changed < 0)
                    return TRUE;
            }
            if (wiz.flow.page == WIZ_FINISH && r->restart &&
                IsDlgButtonChecked(dialog, IDC_WIZ_NOW) == 1) {
                answer(dialog, SETUPWIZ_RESTART);
                return TRUE;
            }
            pressed(dialog, wizflow_next(&wiz.flow, changed));
            return TRUE;
        }
        if (id == IDC_WIZ_BACK) {
            pressed(dialog, wizflow_back(&wiz.flow));
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static DWORD WINAPI wizard_thread(LPVOID unused)
{
    const unsigned char *found;
    unsigned length = 0;
    MSG message;

    (void)unused;
    choose_look();
    found = load_template(IDD_SETUPWIZ, &length);
    if (found && wiz_template(found, length, wiz_dialog, sizeof(wiz_dialog),
                              wiz.face, wiz.points, wiz.style))
        wiz.window = CreateDialogIndirectParamA(GetModuleHandleA(NULL),
                                                (LPCDLGTEMPLATEA)wiz_dialog, NULL,
                                                (DLGPROC)wizard_proc, 0);
    if (wiz.window)
        centre(wiz.window);
    SetEvent(wiz.ready);
    while (wiz.window && GetMessageA(&message, NULL, 0, 0) > 0)
        {
            if (!IsDialogMessageA(wiz.window, &message)) {
                TranslateMessage(&message);
                DispatchMessageA(&message);
            }
            follow_focus(wiz.window);
            /* "Restart &now" and "Restart &later". */
            wiz_key_selects(wiz.window, &message, IDC_WIZ_NOW, IDC_WIZ_LATER, "nl");
        }
    return 0;
}

static int start(void)
{
    DWORD id;

    if (wiz.window)
        return 1;
    wiz.ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    wiz.done = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!wiz.ready || !wiz.done)
        return 0;
    wiz.thread = CreateThread(NULL, 0, wizard_thread, NULL, 0, &id);
    if (!wiz.thread)
        return 0;
    WaitForSingleObject(wiz.ready, INFINITE);
    return wiz.window != NULL;
}

int setupwiz_show(const struct setupwiz_request *request)
{
    MSG message;

    if (!start())
        return SETUPWIZ_ERROR;
    SendMessageA(wiz.window, WIZ_SHOW, 0, (LPARAM)request);
    /* What is sent to this thread's own windows is answered meanwhile. */
    while (MsgWaitForMultipleObjects(1, &wiz.done, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageA(&message);
    return wiz.answer;
}

HWND setupwiz_window(void)
{
    return wiz.window;
}

void setupwiz_close(void)
{
    if (!wiz.window)
        return;
    SendMessageA(wiz.window, WIZ_CLOSE, 0, 0);
    WaitForSingleObject(wiz.thread, 5000);
    CloseHandle(wiz.thread);
    CloseHandle(wiz.ready);
    CloseHandle(wiz.done);
    wiz.window = wiz.bar = NULL;
}
