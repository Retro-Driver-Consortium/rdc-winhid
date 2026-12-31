/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The Setup window: its thread, keyboard, mouse and boxes. No C runtime: the
 * Setups link without one. */
#include "wizpage.h"
#include "wizraise.h"
#include "wizbrowse.h"

#define WM_ASK (WM_USER + 200)      /* wParam: enum wz_mode; lParam: its data */
#define WM_SHOW_STEP (WM_USER + 201)
#define WM_ASKING (WM_USER + 202)
#define WM_END (WM_USER + 203)
#define WM_TELL_CHANGED (WM_USER + 204)
#define WM_TAKE (WM_USER + 205)     /* the open list has been answered */
#define BAR_TIMER 1

enum box { BOX_NONE, BOX_DETAILS, BOX_PLAN, BOX_CANCEL, BOX_CHANGED, BOX_BROWSE };

/* The window and the box in front of it work alike. */
struct panel {
    HWND w, edit;
    struct wz_page page;
    struct wz_view view;
    WORD focus, down;
    BYTE down_in, dragging;
    int grab, grab_y;               /* where the thumb was taken, or -1 */
    int width, height;
};

static struct {
    HANDLE thread, ready, done;
    DWORD thread_id;
    char title[96];
    HFONT font, bold;
    struct panel main, front;
    enum box box;
    int box_w, box_h;
    int mode;
    void *data;
    int waiting;                    /* the caller waits for an answer */
    int answer;
    BYTE only_add, listed;
    struct wz_work work;
    HWND drop;                      /* the open list of a combo box */
    WORD drop_id;
    struct panel *drop_of;
    struct wiz_browse browse;
    WNDPROC edit_proc, list_proc;
} wiz;

#ifdef _WIN64
#define SET_PROC(w, proc) ((WNDPROC)SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)(proc)))
#else
#define SET_PROC(w, proc) ((WNDPROC)SetWindowLongA(w, GWL_WNDPROC, (LONG)(proc)))
#endif

static const char main_class[] = "RdcSetupWindow", box_class[] = "RdcSetupBox";

static void rebuild(struct panel *);
static void show_pointer(void);
static void press(struct panel *, WORD id);
static void close_drop(int take);

static void zero(void *data, unsigned size)
{
    BYTE *b = data;

    while (size--) *b++ = 0;
}

static struct panel *panel_of(HWND w)
{
    return w == wiz.front.w ? &wiz.front : &wiz.main;
}

static void make_paint(struct ui_paint *p, HDC dc)
{
    zero(p, sizeof(*p));
    p->dc = dc;
    p->dpi = ui_dpi;
    p->font = wiz.font;
    p->bold = wiz.bold;
}

static struct wiz_devices *devices(void)
{
    return wiz.mode == WZ_CHOOSE ? wiz.data : NULL;
}

/* A label has the id of what it names. */
static struct wz_item *find(struct panel *m, WORD id)
{
    unsigned i;

    for (i = 0; id && i < m->page.items; ++i)
        if (m->page.item[i].id == id && m->page.item[i].type != WZ_LABEL) return &m->page.item[i];
    return NULL;
}

/* Whether Tab stops here. Radio buttons are one stop, at the chosen one. */
static int stops(struct panel *m, const struct wz_item *i)
{
    const struct wz_item *q;

    if (!i->id || (i->flags & WZF_OFF)) return 0;
    switch (i->type) {
    case WZ_TICK: case WZ_BUTTON: case WZ_EDIT: case WZ_COMBO: case WZ_LIST: case WZ_FOLDERS:
        return 1;
    case WZ_DOC:
        return m->view.doc_most > 0;
    case WZ_RADIO:
        if (i->flags & WZF_ON) return 1;
        for (q = m->page.item; q < m->page.item + m->page.items; ++q)
            if (q->type == WZ_RADIO && (q->flags & WZF_ON)) return 0;
        for (q = m->page.item; q->type != WZ_RADIO; ++q) {}
        return q == i;
    }
    return 0;
}

static void item_rect(const struct wz_item *i, RECT *r)
{
    r->left = ui_px(i->x - 6);
    r->top = ui_px(i->y - 6);
    r->right = ui_px(i->x + i->w + 6);
    r->bottom = ui_px(i->y + i->h + 6);
}

static void redraw(struct panel *m, WORD id)
{
    struct wz_item *i = find(m, id);
    RECT r;

    if (!i) return;
    item_rect(i, &r);
    InvalidateRect(m->w, &r, FALSE);
}

static void focus_on(struct panel *m, WORD id)
{
    struct wz_item *i = find(m, id);

    if (!i || !stops(m, i)) return;
    redraw(m, m->focus);
    m->focus = id;
    redraw(m, id);
    if (i->type == WZ_EDIT) {
        if (m->edit && GetFocus() != m->edit) {
            SetFocus(m->edit);
            SendMessageA(m->edit, EM_SETSEL, 0, -1);
        }
    } else if (GetFocus() == m->edit)
        SetFocus(m->w);
}

static void tab(struct panel *m, int back)
{
    int n = (int)m->page.items, at = 0, i, k;

    if (!n) return;
    for (i = 0; i < n; ++i)
        if (m->page.item[i].id == m->focus && m->page.item[i].type != WZ_LABEL) at = i;
    for (k = 1; k <= n; ++k) {
        i = back ? (at - k % n + n) % n : (at + k) % n;
        if (stops(m, &m->page.item[i])) {
            focus_on(m, m->page.item[i].id);
            return;
        }
    }
}

/* ---- the text field ---- */
static LRESULT CALLBACK edit_keys(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    HWND up = GetParent(w);

    if (m == WM_KEYDOWN && (wp == VK_TAB || wp == VK_RETURN || wp == VK_ESCAPE)) {
        SendMessageA(up, m, wp, lp);
        return 0;
    }
    if (m == WM_CHAR && (wp == '\t' || wp == '\r' || wp == 27)) return 0;
    if (m == WM_SYSCHAR && wp != ' ') return SendMessageA(up, m, wp, lp);
    /* After the answer the folder is settled. */
    if (up == wiz.main.w && !wiz.waiting && (m == WM_CHAR || m == WM_KEYDOWN || m == WM_PASTE || m == WM_CUT ||
                                             m == WM_CLEAR || m == WM_UNDO || m == EM_UNDO)) return 0;
    if (m == WM_SETFOCUS) {
        struct panel *panel = panel_of(up);
        struct wz_item *i = find(panel, panel->focus);

        if (i && i->type != WZ_EDIT)
            for (i = panel->page.item; i < panel->page.item + panel->page.items; ++i)
                if (i->type == WZ_EDIT) {
                    redraw(panel, panel->focus);
                    panel->focus = i->id;
                }
    }
    return CallWindowProcA(wiz.edit_proc, w, m, wp, lp);
}

static void edit_for(struct panel *m)
{
    struct wz_item *i = NULL;
    unsigned n;

    for (n = 0; n < m->page.items; ++n)
        if (m->page.item[n].type == WZ_EDIT) i = &m->page.item[n];
    if (!i) {
        if (m->edit) {
            HWND old = m->edit;

            m->edit = NULL;
            if (GetFocus() == old) SetFocus(m->w);
            DestroyWindow(old);
        }
        return;
    }
    if (m->edit) return;
    m->edit = CreateWindowExA(0, "EDIT", i->text, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                              ui_px(i->x + 4), ui_px(i->y + 4), ui_px(i->w - 8), ui_px(i->h - 6), m->w,
                              (HMENU)(UINT_PTR)i->id, GetModuleHandleA(NULL), NULL);
    if (!m->edit) return;
    SendMessageA(m->edit, WM_SETFONT, (WPARAM)wiz.font, FALSE);
    SendMessageA(m->edit, EM_LIMITTEXT, WIZ_LONG - 1, 0);
    wiz.edit_proc = SET_PROC(m->edit, edit_keys);
}

/* ---- building ---- */
static void build_main(struct panel *m)
{
    struct wz_page *g = &m->page;
    struct wz_view *v = &m->view;

    switch (wiz.mode) {
    case WZ_START: wz_build_start(g, v, wiz.data); break;
    case WZ_SEARCH: wz_build_search(g, v); break;
    case WZ_CHOOSE: wz_build_devices(g, v, wiz.data); break;
    case WZ_FOLDER: wz_build_folder(g, v, wiz.data); break;
    case WZ_CHECK: wz_build_check(g, v, wiz.data); break;
    case WZ_WORK_PAGE: wz_build_work(g, v, &wiz.work); break;
    case WZ_CALIBRATE: wz_build_calibrate(g); break;
    case WZ_FINISH: wz_build_finish(g, v, wiz.data); break;
    case WZ_STOP: wz_build_stop(g, wiz.data); break;
    case WZ_POINTER: wz_build_pointer(g, *(int *)wiz.data); break;
    }
}

static void build_box(struct panel *m)
{
    struct wz_row row[WIZ_ROWS + 3];
    struct wiz_devices *d;
    const struct wiz_plan *plan;
    char disk[8];
    unsigned n;

    switch (wiz.box) {
    case BOX_DETAILS:
        d = devices();
        n = d ? wz_list(&wiz.main.view, d, row, WIZ_ROWS + 3) : 0;
        if (wiz.main.view.list_line < n && row[wiz.main.view.list_line].row >= 0)
            wz_build_details(&m->page, &d->row[row[wiz.main.view.list_line].row], &wiz.box_w, &wiz.box_h);
        break;
    case BOX_PLAN:
        plan = wiz.data;
        wz_build_plan_text(&m->page, plan->details, &wiz.box_w, &wiz.box_h);
        break;
    case BOX_CANCEL: wz_build_cancel(&m->page, &wiz.box_w, &wiz.box_h); break;
    case BOX_CHANGED: wz_build_changed(&m->page, &wiz.box_w, &wiz.box_h); break;
    case BOX_BROWSE:
        lstrcpyA(disk, "C:");
        disk[0] = wiz.browse.base[0];
        wz_build_browse(&m->page, disk, wiz.browse.name, wiz_browse_result(&wiz.browse), &wiz.box_w, &wiz.box_h);
        break;
    default: break;
    }
}

static void build(struct panel *m, HDC dc)
{
    struct ui_paint p;
    unsigned i;
    int all;

    make_paint(&p, dc);
    m->page.p = &p;
    if (m == &wiz.main) build_main(m);
    else build_box(m);
    m->view.doc_most = 0;
    for (i = 0; i < m->page.items; ++i) {
        const struct wz_item *q = &m->page.item[i];

        if (q->type != WZ_DOC || !q->id) continue;
        all = wz_doc_height(&p, &m->page, q, 0);
        if (all > q->h) m->view.doc_most = wz_doc_height(&p, &m->page, q, 1) - q->h + UI_LINE;
        if (m->view.doc_most < 0) m->view.doc_most = 0;
        if (m->view.doc_top > m->view.doc_most) m->view.doc_top = m->view.doc_most;
    }
    m->page.p = NULL;
}

static void rebuild(struct panel *m)
{
    HDC dc = GetDC(m->w);
    struct wz_item *i;

    build(m, dc);
    ReleaseDC(m->w, dc);
    edit_for(m);
    i = find(m, m->focus);
    if (!i || !stops(m, i)) {
        m->focus = m->page.focus;
        i = find(m, m->focus);
        if (!i || !stops(m, i)) tab(m, 0);
    }
    InvalidateRect(m->w, NULL, FALSE);
    if (m == &wiz.main)
        EnableMenuItem(GetSystemMenu(m->w, FALSE), SC_CLOSE,
                       MF_BYCOMMAND | (m->page.closed ? MF_GRAYED : MF_ENABLED));
}

/* A page is shown for the first time: the focus goes where it starts. */
static void show(struct panel *m)
{
    m->focus = 0;
    m->down = 0;
    m->down_in = m->dragging = 0;
    if (GetCapture() == m->w) ReleaseCapture();
    m->view.doc_top = 0;
    if (m->edit) {
        HWND old = m->edit;

        m->edit = NULL;
        if (GetFocus() == old) SetFocus(m->w);
        DestroyWindow(old);
    }
    rebuild(m);
    if (GetActiveWindow() == m->w) {
        struct wz_item *i = find(m, m->focus);

        SetFocus(m->w);
        if (i && i->type == WZ_EDIT) focus_on(m, m->focus);
    }
}

/* ---- painting ---- */
static void draw_folders(const struct ui_paint *p, struct panel *m)
{
    struct wz_item *i = find(m, ID_FOLDERS);
    int rows = wiz_browse_rows(&wiz.browse), y, n, fit, x, w, bar, level;
    const char *s;

    if (!i) return;
    fit = (i->h - 6) / 16;
    bar = rows > fit;
    for (n = wiz.browse.top, y = i->y + 4; n < rows && n < wiz.browse.top + fit; ++n, y += 16) {
        s = wiz_browse_name(&wiz.browse, n, &level);
        x = i->x + 6 + 18 * level;
        if (x > i->x + i->w - 100) x = i->x + i->w - 100;
        wz_draw_folder(p, x, y);
        w = wz_name_width(p, s);
        if (w > i->x + i->w - x - 40) w = i->x + i->w - x - 40;
        if (n == wiz.browse.chosen) {
            ui_fill(p, x + 16, y, x + 22 + w, y + 15, ui_sys(COLOR_HIGHLIGHT));
            if (m->focus == ID_FOLDERS) ui_dotted(p, x + 16, y, x + 22 + w, y + 15);
        }
        wz_draw_name(p, x + 19, y + 1, s, n == wiz.browse.chosen, i->x + i->w - x - 40);
    }
    if (bar) ui_scrollbar(p, i->x + i->w - 18, i->y + 2, i->y + i->h - 2, wiz.browse.top, fit, rows);
}

static void draw(struct panel *m, const struct ui_paint *p)
{
    ui_fill(p, 0, 0, m->width + 100, m->height + 100, ui_face());
    wz_draw(p, &m->page, &m->view, m == &wiz.main ? devices() : NULL, m->focus,
            (WORD)(m->down_in ? m->down : 0));
    if (m == &wiz.front && wiz.box == BOX_BROWSE) draw_folders(p, m);
}

static void paint(struct panel *m)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(m->w, &ps), mem;
    HBITMAP bitmap = NULL;
    HGDIOBJ old = NULL;
    struct ui_paint p;
    int w = ui_px(m->width), h = ui_px(m->height);

    mem = CreateCompatibleDC(dc);
    if (mem) bitmap = CreateCompatibleBitmap(dc, w, h);
    if (bitmap) old = SelectObject(mem, bitmap);
    make_paint(&p, bitmap ? mem : dc);
    draw(m, &p);
    if (bitmap) {
        BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
               ps.rcPaint.bottom - ps.rcPaint.top, mem, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bitmap);
    }
    if (mem) DeleteDC(mem);
    EndPaint(m->w, &ps);
}

/* ---- the answer ---- */
/* The mouse need not move for the hourglass to come or go. */
static void show_pointer(void)
{
    POINT at;
    RECT r;

    GetCursorPos(&at);
    if (WindowFromPoint(at) != wiz.main.w) return;
    ScreenToClient(wiz.main.w, &at);
    GetClientRect(wiz.main.w, &r);
    /* The title bar works at all times. */
    SetCursor(LoadCursorA(NULL, wiz.waiting || !PtInRect(&r, at) ? IDC_ARROW : IDC_WAIT));
}

static void answer(int value)
{
    if (!wiz.waiting) return;
    wiz.waiting = 0;
    wiz.answer = value;
    show_pointer();
    SetEvent(wiz.done);
}

/* ---- boxes ---- */
static void close_box(void)
{
    enum box was = wiz.box;
    HWND w = wiz.front.w;

    if (!w) return;
    close_drop(0);
    if (was == BOX_BROWSE) wiz_browse_end(&wiz.browse);
    wiz.box = BOX_NONE;
    EnableWindow(wiz.main.w, TRUE);
    wiz.front.w = wiz.front.edit = NULL;
    DestroyWindow(w);
    SetActiveWindow(wiz.main.w);
    {
        struct wz_item *i = find(&wiz.main, wiz.main.focus);

        SetFocus(i && i->type == WZ_EDIT && wiz.main.edit ? wiz.main.edit : wiz.main.w);
    }
    if (was == BOX_CHANGED) answer(WA_NEXT);
}

static void set_icon(HWND w)
{
    HICON icon = LoadIconA(GetModuleHandleA(NULL), MAKEINTRESOURCEA(1));

    /* Windows before 4.0 ignores it. */
    if (icon) {
        SendMessageA(w, 0x0080 /* WM_SETICON */, 1, (LPARAM)icon);
        SendMessageA(w, 0x0080, 0, (LPARAM)icon);
    }
}

static void open_box(enum box which)
{
    struct panel *m = &wiz.front;
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    HDC dc;
    RECT r, up;

    if (m->w) return;
    zero(m, sizeof(*m));
    wiz.box = which;
    dc = GetDC(wiz.main.w);
    build(m, dc);
    ReleaseDC(wiz.main.w, dc);
    m->width = wiz.box_w;
    m->height = wiz.box_h;
    r.left = r.top = 0;
    r.right = ui_px(m->width);
    r.bottom = ui_px(m->height);
    AdjustWindowRectEx(&r, style, FALSE, 0);
    r.right -= r.left;
    r.bottom -= r.top;
    GetWindowRect(wiz.main.w, &up);
    r.left = (up.left + up.right - r.right) / 2;
    r.top = (up.top + up.bottom - r.bottom) / 2;
    m->w = CreateWindowExA(0, box_class, m->page.title ? m->page.title : wiz.title, style,
                           r.left < 0 ? 0 : r.left, r.top < 0 ? 0 : r.top, r.right, r.bottom,
                           wiz.main.w, NULL, GetModuleHandleA(NULL), NULL);
    if (!m->w) {
        wiz.box = BOX_NONE;
        if (which == BOX_CHANGED) answer(WA_NEXT);
        return;
    }
    rebuild(m);
    EnableWindow(wiz.main.w, FALSE);
    ShowWindow(m->w, SW_SHOW);
    SetActiveWindow(m->w);
    SetFocus(m->w);
}

/* ---- the open list of a combo box ---- */
static LRESULT CALLBACK list_keys(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    LRESULT r;

    if (m == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) {
        PostMessageA(wiz.drop_of->w, WM_TAKE, wp != VK_ESCAPE, (LPARAM)w);
        return 0;
    }
    if (m == WM_CHAR && (wp == '\r' || wp == 27 || wp == '\t')) return 0;
    if (m == WM_SYSKEYDOWN && (wp == VK_UP || wp == VK_DOWN)) {
        PostMessageA(wiz.drop_of->w, WM_TAKE, 1, (LPARAM)w);
        return 0;
    }
    r = CallWindowProcA(wiz.list_proc, w, m, wp, lp);
    if (m == WM_LBUTTONUP && wiz.drop == w) {
        RECT area;

        GetClientRect(w, &area);
        if ((short)LOWORD(lp) >= 0 && (short)LOWORD(lp) < area.right && (short)HIWORD(lp) >= 0 &&
            (short)HIWORD(lp) < area.bottom)
            PostMessageA(wiz.drop_of->w, WM_TAKE, 1, (LPARAM)w);
    }
    if (m == WM_KILLFOCUS && wiz.drop == w) PostMessageA(wiz.drop_of->w, WM_TAKE, 0, (LPARAM)w);
    return r;
}

static unsigned combo_count(WORD id)
{
    return id == ID_PORT ? (devices() ? devices()->ports : 0) : id == ID_CONTROLLER ? wiz_controller_count() :
           wiz.browse.disks;
}

static unsigned combo_now(WORD id)
{
    unsigned i;

    if (id == ID_PORT) return devices() ? devices()->port : 0;
    if (id == ID_CONTROLLER) return devices() ? devices()->controller : 0;
    for (i = 0; i < wiz.browse.disks; ++i)
        if (wiz.browse.disk[i] == wiz.browse.base[0]) return i;
    return 0;
}

static void combo_set(struct panel *m, WORD id, unsigned n)
{
    struct wiz_devices *d = devices();

    if (n >= combo_count(id) || n == combo_now(id) || (m == &wiz.main && !wiz.waiting)) return;
    if (id == ID_DISK) {
        wiz_browse_disk(&wiz.browse, wiz.browse.disk[n]);
    } else if (d) {
        if (id == ID_PORT) d->port = n;
        else d->controller = n;
        if (id == ID_PORT && d->port_chosen) d->port_chosen(d);
        m->view.touched = 1;
    }
    rebuild(m);
}

static void close_drop(int take)
{
    HWND w = wiz.drop;
    struct panel *m = wiz.drop_of;
    LRESULT n;

    if (!w) return;
    wiz.drop = NULL;
    n = SendMessageA(w, LB_GETCURSEL, 0, 0);
    DestroyWindow(w);
    if (GetActiveWindow() == NULL || GetFocus() == NULL) SetFocus(m->w);
    if (take && n >= 0) combo_set(m, wiz.drop_id, (unsigned)n);
}

static void open_drop(struct panel *m, struct wz_item *i)
{
    unsigned n, count = combo_count(i->id), rows;
    char disk[4];
    POINT at;
    int high;

    if (wiz.drop || !count || (m == &wiz.main && !wiz.waiting)) return;
    rows = count > 8 ? 8 : count;
    at.x = ui_px(i->x);
    at.y = ui_px(i->y + i->h);
    ClientToScreen(m->w, &at);
    wiz.drop_of = m;
    wiz.drop_id = i->id;
    wiz.drop = CreateWindowExA(0, "LISTBOX", "", WS_POPUP | WS_BORDER | (count > rows ? WS_VSCROLL : 0) |
                               LBS_NOINTEGRALHEIGHT, at.x, at.y, ui_px(i->w), 20, m->w, NULL,
                               GetModuleHandleA(NULL), NULL);
    if (!wiz.drop) return;
    SendMessageA(wiz.drop, WM_SETFONT, (WPARAM)wiz.font, FALSE);
    for (n = 0; n < count; ++n) {
        const char *s = i->id == ID_PORT ? devices()->port_name[n] : i->id == ID_CONTROLLER ? wz_controller_name(n) : disk;

        if (s == disk) {
            disk[0] = wiz.browse.disk[n];
            disk[1] = ':';
            disk[2] = 0;
        }
        SendMessageA(wiz.drop, LB_ADDSTRING, 0, (LPARAM)s);
    }
    SendMessageA(wiz.drop, LB_SETCURSEL, combo_now(i->id), 0);
    high = (int)SendMessageA(wiz.drop, LB_GETITEMHEIGHT, 0, 0) * (int)rows + 2;
    if (at.y + high > GetSystemMetrics(SM_CYSCREEN)) at.y -= high + ui_px(i->h);
    SetWindowPos(wiz.drop, HWND_TOP, at.x, at.y, ui_px(i->w), high, SWP_NOACTIVATE);
    wiz.list_proc = SET_PROC(wiz.drop, list_keys);
    ShowWindow(wiz.drop, SW_SHOW);
    SetFocus(wiz.drop);
}

/* ---- the list of devices ---- */
static unsigned list_rows(struct panel *m, struct wz_row *row)
{
    struct wiz_devices *d = devices();

    return d ? wz_list(&m->view, d, row, WIZ_ROWS + 3) : 0;
}

static void set_row(struct wiz_devices *d, unsigned n, int on)
{
    d->row[n].on = (BYTE)on;
    if (d->ticked) d->ticked(d, n);
    if (d->row[n].kind == WK_SERIAL && d->row[n].on && d->port_chosen) d->port_chosen(d);
}

static void list_act(struct panel *m)
{
    struct wz_row row[WIZ_ROWS + 3];
    unsigned n = list_rows(m, row), at = m->view.list_line;
    struct wiz_devices *d = devices();

    if (at >= n) return;
    if (row[at].row < 0) {
        m->view.shut[row[at].group] = !m->view.shut[row[at].group];
    } else {
        struct wiz_row *q = &d->row[row[at].row];

        if (!wz_can_tick(q)) {
            MessageBeep(0);
            return;
        }
        m->view.touched = 1;
        set_row(d, (unsigned)row[at].row, !q->on);
    }
    rebuild(m);
}

static void list_to(struct panel *m, int at)
{
    struct wz_row row[WIZ_ROWS + 3];
    int n = (int)list_rows(m, row);

    if (at >= n) at = n - 1;
    m->view.list_line = at < 0 ? 0 : (unsigned)at;
    rebuild(m);
}

static int list_key(struct panel *m, WPARAM key)
{
    struct wz_row row[WIZ_ROWS + 3];
    int n = (int)list_rows(m, row), at = (int)m->view.list_line, group;

    switch (key) {
    case VK_UP: list_to(m, at - 1); return 1;
    case VK_DOWN: list_to(m, at + 1); return 1;
    case VK_PRIOR: list_to(m, at - 5); return 1;
    case VK_NEXT: list_to(m, at + 5); return 1;
    case VK_HOME: list_to(m, 0); return 1;
    case VK_END: list_to(m, n - 1); return 1;
    case VK_SPACE: list_act(m); return 1;
    case VK_LEFT:
    case VK_RIGHT:
        if (at >= n) return 1;
        group = row[at].group;
        if (key == VK_LEFT && row[at].row >= 0) {
            while (at && row[at].row >= 0) --at;
            list_to(m, at);
        } else if (row[at].row < 0 && m->view.shut[group] == (key == VK_RIGHT)) {
            m->view.shut[group] = key == VK_LEFT;
            rebuild(m);
        }
        return 1;
    }
    return 0;
}

static void select_all(struct panel *m)
{
    struct wiz_devices *d = devices();
    unsigned i;

    if (!d) return;
    for (i = 0; i < d->rows; ++i) {
        struct wiz_row *q = &d->row[i];

        if (q->found == WF_FOUND && wz_can_tick(q) && !q->apart && !q->on) set_row(d, i, 1);
    }
    m->view.touched = 1;
    rebuild(m);
}

/* ---- folders ---- */
static void folder_text(void)
{
    struct wiz_folder *f = wiz.data;
    struct wz_view *v = &wiz.main.view;
    char now[WIZ_LONG];

    /* What is typed after the answer is not looked at any more. */
    if (wiz.mode != WZ_FOLDER || !wiz.main.edit || !wiz.waiting) return;
    GetWindowTextA(wiz.main.edit, now, sizeof(now));
    if (!lstrcmpA(now, f->path)) return;
    lstrcpyA(f->path, now);
    v->touched = 1;
    v->folder_code = WD_GOOD;
    f->risk = 0;
    rebuild(&wiz.main);
}

static void folder_is(const char *path)
{
    wiz.main.focus = ID_NEXT;
    SetWindowTextA(wiz.main.edit, path);
    folder_text();
}

static void browse_to(struct panel *m, int at)
{
    struct wz_item *i = find(m, ID_FOLDERS);

    if (i) wiz_browse_choose(&wiz.browse, at, WIZ_BROWSE_FIT);
    rebuild(m);
}

static int browse_key(struct panel *m, WPARAM key)
{
    int at = wiz.browse.chosen;

    switch (key) {
    case VK_UP: browse_to(m, at - 1); return 1;
    case VK_DOWN: browse_to(m, at + 1); return 1;
    case VK_PRIOR: browse_to(m, at - 7); return 1;
    case VK_NEXT: browse_to(m, at + 7); return 1;
    case VK_HOME: browse_to(m, 0); return 1;
    case VK_END: browse_to(m, wiz_browse_rows(&wiz.browse) - 1); return 1;
    case VK_SPACE:
    case VK_RIGHT:
        wiz_browse_open(&wiz.browse);
        browse_to(m, wiz.browse.chosen);
        return 1;
    case VK_LEFT:
        wiz_browse_up(&wiz.browse);
        browse_to(m, wiz.browse.chosen);
        return 1;
    }
    return 0;
}

/* ---- what the buttons do ---- */
static void view_log(const char *path)
{
    char command[WIZ_PATH + 32];
    HANDLE file;
    DWORD size = 0;

    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        size = GetFileSize(file, NULL);
        CloseHandle(file);
    }
    /* Notepad of 95 to Me takes 64 KB. */
    lstrcpyA(command, (GetVersion() & 0x80000000UL) && size > 60000UL ? "write.exe " : "notepad.exe ");
    lstrcatA(command, path);
    WinExec(command, SW_SHOWNORMAL);
}

static void ask_cancel(void)
{
    if (wiz.mode == WZ_FINISH || wiz.mode == WZ_STOP || wiz.mode == WZ_POINTER ||
        wiz.mode == WZ_CALIBRATE || !wiz.main.view.touched ||
        (wiz.mode == WZ_CHECK && ((struct wiz_plan *)wiz.data)->nothing))
        answer(WA_CANCEL);
    else
        open_box(BOX_CANCEL);
}

static void press_box(struct panel *m, WORD id)
{
    switch (id) {
    case ID_CANCEL:
        close_box();
        break;
    case ID_NEXT:
        if (wiz.box == BOX_CANCEL) {
            close_box();
            answer(WA_CANCEL);
        } else if (wiz.box == BOX_BROWSE) {
            char path[WIZ_LONG];

            wiz_copy(path, wiz_browse_result(&wiz.browse), sizeof(path));
            close_box();
            folder_is(path);
            focus_on(&wiz.main, ID_NEXT);
        }
        break;
    case ID_DISK:
        open_drop(m, find(m, id));
        break;
    }
}

static void next(struct panel *m)
{
    struct wz_view *v = &m->view;
    struct wiz_state *s;
    struct wiz_folder *f;

    switch (wiz.mode) {
    case WZ_START:
        s = wiz.data;
        if (v->task_count == 1) s->task = v->task[0];
        answer(WA_NEXT);
        break;
    case WZ_FOLDER:
        f = wiz.data;
        folder_text();
        SetCursor(LoadCursorA(NULL, IDC_WAIT));
        v->folder_code = f->judge ? f->judge(f, f->path) : WD_GOOD;
        if (v->folder_code == WD_GOOD || (v->folder_code == WD_SHARED && f->risk)) {
            v->folder_code = WD_GOOD;
            answer(WA_NEXT);
        } else {
            m->focus = 0;
            rebuild(m);
            focus_on(m, m->page.focus);
            show_pointer();
        }
        break;
    case WZ_STOP:
        answer(((struct wiz_stop *)wiz.data)->restart ? WA_RESTART : WA_RETRY);
        break;
    case WZ_POINTER: answer(WA_RESTART); break;
    default: answer(WA_NEXT); break;
    }
}

static void press_main(struct panel *m, WORD id)
{
    struct wz_view *v = &m->view;

    if (id >= ID_TASK && id < ID_TASK + v->task_count) {
        ((struct wiz_state *)wiz.data)->task = v->task[id - ID_TASK];
        v->touched = 1;
        rebuild(m);
        return;
    }
    switch (id) {
    case ID_BACK: answer(wiz.mode == WZ_POINTER ? WA_REMOVE : WA_BACK); return;
    case ID_NEXT: next(m); return;
    case ID_CANCEL:
        if (wiz.mode == WZ_FINISH) {
            struct wiz_result *r = wiz.data;
            answer(r->restart && !v->later ? WA_RESTART : WA_CANCEL);
        } else
            ask_cancel();
        return;
    case ID_LEFT:
        view_log(wiz.mode == WZ_FINISH ? ((struct wiz_result *)wiz.data)->log :
                 ((struct wiz_stop *)wiz.data)->log_path);
        return;
    case ID_LIST: list_act(m); return;
    case ID_SELECT: select_all(m); return;
    case ID_LOOK: answer(WA_LOOK); return;
    case ID_DETAILS: open_box(wiz.mode == WZ_CHECK ? BOX_PLAN : BOX_DETAILS); return;
    case ID_PORT:
    case ID_CONTROLLER: open_drop(m, find(m, id)); return;
    case ID_BROWSE:
        wiz_browse_begin(&wiz.browse, ((struct wiz_folder *)wiz.data)->path);
        open_box(BOX_BROWSE);
        return;
    case ID_SUGGESTED: folder_is(((struct wiz_folder *)wiz.data)->suggested); return;
    case ID_RISK: ((struct wiz_folder *)wiz.data)->risk ^= 1; break;
    case ID_AGREE_MAKER: v->agree_maker ^= 1; break;
    case ID_AGREE_SPARE: v->agree_spare ^= 1; break;
    case ID_PURGE: ((struct wiz_plan *)wiz.data)->purge ^= 1; break;
    case ID_NOW: v->later = 0; break;
    case ID_LATER: v->later = 1; break;
    case ID_OPEN: ((struct wiz_result *)wiz.data)->open ^= 1; break;
    default: return;
    }
    v->touched = 1;
    rebuild(m);
}

static void press(struct panel *m, WORD id)
{
    struct wz_item *i = find(m, id);

    if (!i || (i->flags & WZF_OFF)) return;
    if (m == &wiz.front) {
        press_box(m, id);
        return;
    }
    if (!wiz.waiting || wiz.front.w) return;
    press_main(m, id);
}

/* ---- keyboard ---- */
static void scroll_doc(struct panel *m, int by)
{
    int top = m->view.doc_top + by;

    if (top > m->view.doc_most) top = m->view.doc_most;
    m->view.doc_top = top < 0 ? 0 : top;
    redraw(m, ID_DOC);
}

static void move_radio(struct panel *m, int by)
{
    int n = (int)m->page.items, i, k;

    for (i = 0; i < n && m->page.item[i].id != m->focus; ++i) {}
    for (k = 1; k <= n; ++k) {
        i = (i + by + n) % n;
        if (m->page.item[i].type == WZ_RADIO && !(m->page.item[i].flags & WZF_OFF)) {
            WORD id = m->page.item[i].id;

            press(m, id);
            focus_on(m, id);
            return;
        }
    }
}

static void enter(struct panel *m)
{
    struct wz_item *i = find(m, m->focus);
    unsigned n;

    if (i && i->type == WZ_FOLDERS && wiz.browse.chosen != wiz_browse_depth(&wiz.browse)) {
        browse_key(m, VK_SPACE);
        return;
    }
    if (i && i->type == WZ_BUTTON) {
        press(m, i->id);
        return;
    }
    for (n = 0; n < m->page.items; ++n)
        if (m->page.item[n].flags & WZF_DEFAULT) {
            press(m, m->page.item[n].id);
            return;
        }
}

static void escape(struct panel *m)
{
    if (m == &wiz.front) {
        close_box();
        return;
    }
    if (m->page.closed || !wiz.waiting || wiz.front.w) return;
    ask_cancel();           /* on the last page: Close, without a restart */
}

static void key_down(struct panel *m, WPARAM key)
{
    struct wz_item *i = find(m, m->focus);
    int forward = key == VK_DOWN || key == VK_RIGHT;

    switch (key) {
    case VK_TAB: tab(m, GetKeyState(VK_SHIFT) < 0); return;
    case VK_RETURN: enter(m); return;
    case VK_ESCAPE: escape(m); return;
    }
    if (!i || (m == &wiz.main && !wiz.waiting)) return;
    switch (i->type) {
    case WZ_LIST: list_key(m, key); return;
    case WZ_FOLDERS: browse_key(m, key); return;
    case WZ_DOC:
        if (key == VK_UP || key == VK_DOWN) scroll_doc(m, key == VK_UP ? -UI_LINE : UI_LINE);
        if (key == VK_PRIOR || key == VK_NEXT) scroll_doc(m, key == VK_PRIOR ? -i->h + 26 : i->h - 26);
        if (key == VK_HOME) scroll_doc(m, -m->view.doc_most);
        if (key == VK_END) scroll_doc(m, m->view.doc_most);
        return;
    case WZ_RADIO:
        if (forward || key == VK_UP || key == VK_LEFT) move_radio(m, forward ? 1 : -1);
        return;
    case WZ_COMBO:
        if (key == VK_SPACE || key == VK_F4) open_drop(m, i);
        else if (forward) combo_set(m, i->id, combo_now(i->id) + 1);
        else if ((key == VK_UP || key == VK_LEFT) && combo_now(i->id)) combo_set(m, i->id, combo_now(i->id) - 1);
        return;
    case WZ_TICK:
    case WZ_BUTTON:
        if (key == VK_SPACE) press(m, i->id);
        else if (forward) tab(m, 0);
        else if (key == VK_UP || key == VK_LEFT) tab(m, 1);
        return;
    }
}

static int letter_of(const char *text)
{
    for (; text && *text; ++text)
        if (text[0] == '&' && text[1]) return text[1] | 32;
    return 0;
}

static int letter(struct panel *m, WPARAM c)
{
    unsigned n;

    if (m == &wiz.main && (!wiz.waiting || wiz.front.w)) return 0;
    for (n = 0; n < m->page.items; ++n) {
        const struct wz_item *i = &m->page.item[n];

        if (i->type != WZ_LABEL && i->type != WZ_TICK && i->type != WZ_RADIO && i->type != WZ_BUTTON) continue;
        if ((i->flags & WZF_OFF) || letter_of(i->text) != (int)(c | 32)) continue;
        if (i->type == WZ_LABEL) focus_on(m, i->id);
        else {
            WORD id = i->id;

            focus_on(m, id);
            press(m, id);
        }
        return 1;
    }
    return 0;
}

/* ---- mouse ---- */
static struct wz_item *item_at(struct panel *m, int x, int y)
{
    unsigned n;

    for (n = 0; n < m->page.items; ++n) {
        struct wz_item *i = &m->page.item[n];

        if (i->id && i->type != WZ_LABEL && !(i->flags & WZF_OFF) && x >= i->x && x < i->x + i->w &&
            y >= i->y && y < i->y + i->h)
            return i;
    }
    return NULL;
}

/* What the scroll bar beside something shows, as ui_scrollbar draws it. */
struct bar { int top, seen, all, y, run, thumb, size; };

static void bar_of(struct panel *m, const struct wz_item *i, struct bar *b)
{
    struct wz_row row[WIZ_ROWS + 3];

    if (i->type == WZ_DOC) {
        b->top = m->view.doc_top;
        b->seen = i->h;
        b->all = m->view.doc_most + i->h;
    } else if (i->type == WZ_FOLDERS) {
        b->top = wiz.browse.top;
        b->seen = WIZ_BROWSE_FIT;
        b->all = wiz_browse_rows(&wiz.browse);
    } else {
        b->all = (int)list_rows(m, row);
        b->top = (int)m->view.list_top;
        b->seen = b->all - (int)wz_list_most(row, (unsigned)b->all, i->h - 6);
    }
    b->y = i->y + 18;
    b->run = i->h - 36;
    b->size = 0;
    if (b->run >= 13 && b->all > b->seen) {
        b->size = b->run * b->seen / b->all;
        if (b->size < 8) b->size = 8;
    }
    b->thumb = b->y + (b->size ? (b->run - b->size) * b->top / (b->all - b->seen) : 0);
}

static void bar_to(struct panel *m, const struct wz_item *i, const struct bar *b, int top)
{
    struct wz_row row[WIZ_ROWS + 3];
    unsigned n, fit;

    if (top > b->all - b->seen) top = b->all - b->seen;
    if (top < 0) top = 0;
    if (top == b->top) return;
    if (i->type == WZ_DOC) scroll_doc(m, top - b->top);
    else if (i->type == WZ_FOLDERS) {
        wiz.browse.top = top;
        redraw(m, i->id);
    } else {
        /* Its line stays in sight. */
        n = list_rows(m, row);
        fit = wz_list_fit(row, n, (unsigned)top, i->h - 6);
        if (!fit) fit = 1;
        m->view.list_top = (unsigned)top;
        if (m->view.list_line < (unsigned)top) m->view.list_line = (unsigned)top;
        if (m->view.list_line >= (unsigned)top + fit) m->view.list_line = (unsigned)top + fit - 1;
        rebuild(m);
    }
}

static void bar_down(struct panel *m, const struct wz_item *i, int y)
{
    struct bar b;
    int one = i->type == WZ_DOC ? UI_LINE : 1, page;

    bar_of(m, i, &b);
    page = b.seen > one ? b.seen - one : one;
    m->grab = -1;
    m->grab_y = y;
    if (y < b.y) bar_to(m, i, &b, b.top - one);
    else if (y >= b.y + b.run) bar_to(m, i, &b, b.top + one);
    else if (b.size && y >= b.thumb && y < b.thumb + b.size) m->grab = y - b.thumb;
    else bar_to(m, i, &b, y < b.thumb ? b.top - page : b.top + page);
}

static void bar_drag(struct panel *m, const struct wz_item *i, int y)
{
    struct bar b;
    int most;

    bar_of(m, i, &b);
    most = b.run - b.size;
    if (m->grab < 0 || !b.size || most < 1 || y == m->grab_y) return;
    m->grab_y = y;
    y -= m->grab + b.y;
    if (y < 0) y = 0;
    if (y > most) y = most;
    bar_to(m, i, &b, (y * (b.all - b.seen) + most / 2) / most);
}

static void list_click(struct panel *m, struct wz_item *i, int x, int y, int twice)
{
    struct wz_row row[WIZ_ROWS + 3];
    unsigned n = list_rows(m, row), at = m->view.list_top, last;
    int top = i->y + 4;

    last = at + wz_list_fit(row, n, at, i->h - 6);
    for (; at < last; top += wz_list_height(&row[at++])) {
        if (y >= top + wz_list_height(&row[at])) continue;
        m->view.list_line = at;
        if (row[at].row < 0 ? x < i->x + 20 || twice : x < i->x + 40 || twice) list_act(m);
        else rebuild(m);
        return;
    }
}

static int has_bar(struct panel *m, const struct wz_item *i)
{
    struct wz_row row[WIZ_ROWS + 3];
    unsigned n;

    if (i->type == WZ_DOC) return m->view.doc_most > 0;
    if (i->type == WZ_FOLDERS) return wiz_browse_rows(&wiz.browse) > (i->h - 6) / 16;
    if (i->type != WZ_LIST) return 0;
    n = list_rows(m, row);
    return m->view.list_top || wz_list_fit(row, n, 0, i->h - 6) < n;
}

static void mouse_down(struct panel *m, int x, int y, int twice)
{
    struct wz_item *i = item_at(m, x, y);
    int n;

    if (!i || (m == &wiz.main && !wiz.waiting)) return;
    if (has_bar(m, i) && x >= i->x + i->w - 18) {
        focus_on(m, i->id);
        i = find(m, m->focus);
        if (!i) return;
        m->down = i->id;
        m->dragging = 1;
        SetCapture(m->w);
        bar_down(m, i, y);
        return;
    }
    if (i->type == WZ_DOC) {
        focus_on(m, i->id);
        return;
    }
    focus_on(m, i->id);
    switch (i->type) {
    case WZ_LIST: list_click(m, i, x, y, twice); return;
    case WZ_FOLDERS:
        n = (y - i->y - 4) / 16;
        if (n >= WIZ_BROWSE_FIT || wiz.browse.top + n >= wiz_browse_rows(&wiz.browse)) return;
        browse_to(m, wiz.browse.top + n);
        if (twice) browse_key(m, VK_SPACE);
        return;
    case WZ_COMBO: open_drop(m, i); return;
    case WZ_EDIT: return;
    }
    m->down = i->id;
    m->down_in = 1;
    SetCapture(m->w);
    redraw(m, m->down);
}

static void mouse_move(struct panel *m, int x, int y)
{
    struct wz_item *i = find(m, m->down);
    int in;

    if (!i) return;
    if (m->dragging) {
        bar_drag(m, i, y);
        return;
    }
    in = item_at(m, x, y) == i;
    if (in == m->down_in) return;
    m->down_in = (BYTE)in;
    redraw(m, m->down);
}

static void mouse_up(struct panel *m)
{
    WORD id = m->down;
    int in = m->down_in;

    if (!id) return;
    m->down = 0;
    m->down_in = m->dragging = 0;
    if (GetCapture() == m->w) ReleaseCapture();
    redraw(m, id);
    if (in) press(m, id);
}

/* ---- messages ---- */
static void ask(int mode, void *data)
{
    struct panel *m = &wiz.main;
    struct wz_view *v = &m->view;
    struct wiz_devices *d;
    struct wiz_state *s;
    unsigned i;

    close_box();
    wiz.mode = mode;
    wiz.data = data;
    v->asks = 0;
    switch (mode) {
    case WZ_START:
        s = data;
        v->from_start = 1;
        wiz.only_add = s->only_add;
        wiz.listed = 0;
        break;
    case WZ_CHOOSE:
        d = data;
        if (!wiz.listed) {
            v->list_line = 1;
            v->list_top = 0;
            v->shut[0] = v->shut[1] = 0;
            v->shut[2] = 1;
            wiz.listed = 1;
        }
        v->only_add = wiz.only_add;
        for (v->again = 0, i = 0; i < d->rows; ++i) v->again |= d->row[i].was;
        break;
    case WZ_FOLDER: v->folder_code = WD_GOOD; break;
    case WZ_CHECK: v->agree_maker = v->agree_spare = 0; break;
    case WZ_FINISH: v->later = ((struct wiz_result *)data)->restart_later; break;
    }
    show(m);
    /* The first choice of a list that offers what the engine did not name. */
    if (mode == WZ_START && v->task_count) {
        s = data;
        for (i = 0; i < v->task_count && v->task[i] != s->task; ++i) {}
        if (i == v->task_count) {
            s->task = v->task[0];
            show(m);
        }
    }
    if (mode == WZ_SEARCH || mode == WZ_WORK_PAGE) SetTimer(m->w, BAR_TIMER, 150, NULL);
    else KillTimer(m->w, BAR_TIMER);
    if (!IsWindowVisible(m->w)) {
        ShowWindow(m->w, SW_SHOW);
        SetForegroundWindow(m->w);
        SetFocus(m->w);
    } else if (mode == WZ_FINISH || mode == WZ_STOP || mode == WZ_CALIBRATE)
        /* Program Manager or a window of Windows can lie over it by now. */
        SetForegroundWindow(m->w);
    UpdateWindow(m->w);
}

static void timer(struct panel *m)
{
    struct ui_paint p;
    HDC dc = GetDC(m->w);

    m->view.at = (m->view.at + 4) % 100;
    make_paint(&p, dc);
    wz_draw_bar(&p, &m->page, &m->view);
    ReleaseDC(m->w, dc);
    wiz_drop_behind_box(m->w);
}

static LRESULT CALLBACK panel_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    struct panel *panel = panel_of(w);
    int x = ui_unpx((short)LOWORD(lp)), y = ui_unpx((short)HIWORD(lp));

    if (w != panel->w) return DefWindowProcA(w, m, wp, lp);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(panel); return 0;
    case WM_ASK:
        wiz.waiting = 0;
        ask((int)wp, (void *)lp);
        wiz.waiting = wp != WZ_SEARCH && wp != WZ_WORK_PAGE;
        show_pointer();
        return 0;
    case WM_TELL_CHANGED:
        wiz.waiting = 1;
        open_box(BOX_CHANGED);
        return 0;
    case WM_SHOW_STEP:
        if (wiz.mode != WZ_WORK_PAGE) return 0;
        if (LOWORD(wp) == WZ_UNDO && wiz.work.now != WZ_UNDO) wiz.work.failed = wiz.work.now;
        wiz.work.now = (int)LOWORD(wp);
        wiz.work.kind = (short)LOWORD(lp);
        wiz.work.twin = HIWORD(lp);
        rebuild(panel);
        UpdateWindow(w);
        return 0;
    case WM_ASKING:
        if (panel->view.asks == (BYTE)wp) return 0;
        panel->view.asks = (BYTE)wp;
        rebuild(panel);
        return 0;
    case WM_TAKE:
        if ((HWND)lp == wiz.drop) close_drop((int)wp);
        return 0;
    case WM_TIMER: timer(panel); return 0;
    case WM_KEYDOWN: key_down(panel, wp); return 0;
    case WM_SYSKEYDOWN:
        if (wp == VK_DOWN || wp == VK_UP) {
            struct wz_item *i = find(panel, panel->focus);
            if (i && i->type == WZ_COMBO) {
                open_drop(panel, i);
                return 0;
            }
        }
        break;
    case WM_SYSCHAR:
        if (wp != ' ' && letter(panel, wp)) return 0;
        break;
    case WM_CHAR:
        if (wp > ' ') letter(panel, wp);
        return 0;
    case WM_LBUTTONDOWN: mouse_down(panel, x, y, 0); return 0;
    case WM_LBUTTONDBLCLK: mouse_down(panel, x, y, 1); return 0;
    case WM_MOUSEMOVE:
        /* Windows NT 3.1 does not say that the mouse was taken away. */
        if (panel->down && !(wp & MK_LBUTTON)) SendMessageA(w, WM_CAPTURECHANGED, 0, 0);
        mouse_move(panel, x, y);
        return 0;
    case WM_LBUTTONUP: mouse_up(panel); return 0;
    case WM_CAPTURECHANGED:
        if (panel->down) {
            WORD id = panel->down;

            panel->down = 0;
            panel->down_in = panel->dragging = 0;
            redraw(panel, id);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && w == wiz.main.w && !wiz.waiting) {
            SetCursor(LoadCursorA(NULL, IDC_WAIT));
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (lp && (HWND)lp == panel->edit) {
            if (HIWORD(wp) == EN_CHANGE) {
                if (panel == &wiz.main) folder_text();
                else {
                    char name[WIZ_LONG];
                    GetWindowTextA(panel->edit, name, sizeof(name));
                    wiz_browse_named(&wiz.browse, name);
                    rebuild(panel);
                }
            }
            return 0;
        }
        /* What a test sends. */
        if (!lp) press(panel, LOWORD(wp));
        return 0;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        break;
    case WM_ACTIVATE:
        if (!LOWORD(wp) || HIWORD(wp)) break;
        SetFocus(w);
        return 0;
    case WM_SETFOCUS: {
        struct wz_item *i = find(panel, panel->focus);
        if (i && i->type == WZ_EDIT && panel->edit) SetFocus(panel->edit);
        else redraw(panel, panel->focus);
        return 0;
    }
    case WM_CLOSE: escape(panel); return 0;
    case WM_QUERYENDSESSION:
        /* Not in the middle of the work. */
        return !(w == wiz.main.w && wiz.mode == WZ_WORK_PAGE);
    case WM_SYSCOLORCHANGE: InvalidateRect(w, NULL, FALSE); return 0;
    case WM_END:
        close_box();
        DestroyWindow(w);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

/* ---- the thread ---- */
static void work_area(RECT *area)
{
    /* NT 3.1 has none to ask for: the screen is it. */
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, area, 0)) {
        area->left = area->top = 0;
        area->right = GetSystemMetrics(SM_CXSCREEN);
        area->bottom = GetSystemMetrics(SM_CYSCREEN);
    }
}

static void make_window(void)
{
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    struct panel *m = &wiz.main;
    WNDCLASSA c;
    RECT r, area;
    HDC dc;

    zero(&c, sizeof(c));
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = panel_proc;
    c.hInstance = GetModuleHandleA(NULL);
    c.hCursor = LoadCursorA(NULL, IDC_ARROW);
    c.hIcon = LoadIconA(c.hInstance, MAKEINTRESOURCEA(1));
    c.lpszClassName = main_class;
    if (!RegisterClassA(&c)) return;
    c.lpszClassName = box_class;
    if (!RegisterClassA(&c)) return;
    work_area(&area);
    area.right -= area.left;
    area.bottom -= area.top;
    m->width = UI_WIDTH;
    m->height = UI_HEIGHT;
    dc = GetDC(NULL);
    ui_dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (ui_dpi < 96) ui_dpi = 96;
    for (;;) {
        r.left = r.top = 0;
        r.right = ui_px(UI_WIDTH);
        r.bottom = ui_px(UI_HEIGHT);
        AdjustWindowRectEx(&r, style, FALSE, 0);
        r.right -= r.left;
        r.bottom -= r.top;
        if (ui_dpi == 96 || (r.right <= area.right && r.bottom <= area.bottom)) break;
        ui_dpi = 96;
    }
    if (ui_fonts(dc, ui_dpi, &wiz.font, &wiz.bold))
        m->w = CreateWindowExA(0, main_class, wiz.title, style,
                               r.right < area.right ? area.left + (area.right - r.right) / 2 : 0,
                               r.bottom < area.bottom ? area.top + (area.bottom - r.bottom) / 2 : 0,
                               r.right, r.bottom, NULL, NULL, c.hInstance, NULL);
    if (dc) ReleaseDC(NULL, dc);
    if (m->w) set_icon(m->w);
}

static DWORD WINAPI window_thread(LPVOID unused)
{
    MSG message;

    (void)unused;
    make_window();
    SetEvent(wiz.ready);
    while (wiz.main.w && GetMessageA(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
    if (wiz.font) DeleteObject(wiz.font);
    if (wiz.bold) DeleteObject(wiz.bold);
    wiz.font = wiz.bold = NULL;
    UnregisterClassA(box_class, GetModuleHandleA(NULL));
    UnregisterClassA(main_class, GetModuleHandleA(NULL));
    return 0;
}

int wiz_open(const char *title)
{
    if (wiz.main.w) return 1;
    wiz_copy(wiz.title, title, sizeof(wiz.title));
    zero(&wiz.main.view, sizeof(wiz.main.view));
    wiz.mode = WZ_NONE;
    wiz.waiting = 0;
    if (!wiz.ready) wiz.ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!wiz.done) wiz.done = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!wiz.ready || !wiz.done) return 0;
    wiz.thread = CreateThread(NULL, 0, window_thread, NULL, 0, &wiz.thread_id);
    if (!wiz.thread) return 0;
    WaitForSingleObject(wiz.ready, INFINITE);
    return wiz.main.w != NULL;
}

/* Until the answer; what is sent to the caller's own windows is let through. */
static int wait_answer(void)
{
    MSG message;

    while (MsgWaitForMultipleObjects(1, &wiz.done, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
    return wiz.answer;
}

static int page(int mode, void *data)
{
    if (!wiz.main.w) return WA_ERROR;
    ResetEvent(wiz.done);
    SendMessageA(wiz.main.w, WM_ASK, (WPARAM)mode, (LPARAM)data);
    return wait_answer();
}

int wiz_start(struct wiz_state *s) { return page(WZ_START, s); }
int wiz_choose(struct wiz_devices *d) { return page(WZ_CHOOSE, d); }
int wiz_folder(struct wiz_folder *f) { return page(WZ_FOLDER, f); }
int wiz_check(struct wiz_plan *p) { return page(WZ_CHECK, p); }
int wiz_calibrate(void) { return page(WZ_CALIBRATE, NULL); }
int wiz_finish(struct wiz_result *r) { return page(WZ_FINISH, r); }
int wiz_stop(struct wiz_stop *s) { return page(WZ_STOP, s); }
int wiz_pointer(int what) { return page(WZ_POINTER, &what); }

void wiz_look(void)
{
    if (wiz.main.w) SendMessageA(wiz.main.w, WM_ASK, WZ_SEARCH, 0);
}

void wiz_look_waits(int on)
{
    if (wiz.main.w) PostMessageA(wiz.main.w, WM_ASKING, on != 0, 0);
}

void wiz_changed(void)
{
    if (!wiz.main.w) return;
    ResetEvent(wiz.done);
    SendMessageA(wiz.main.w, WM_TELL_CHANGED, 0, 0);
    wait_answer();
}

void wiz_work(int task, unsigned steps)
{
    if (!wiz.main.w) return;
    wiz.work.task = (BYTE)task;
    wiz.work.steps = steps;
    wiz.work.now = wiz.work.kind = wiz.work.failed = -1;
    SendMessageA(wiz.main.w, WM_ASK, WZ_WORK_PAGE, 0);
}

void wiz_step(int step, int kind, int twin)
{
    if (wiz.main.w)
        PostMessageA(wiz.main.w, WM_SHOW_STEP, (WPARAM)step, MAKELPARAM((WORD)kind, (WORD)twin));
}

void wiz_windows_asks(int on)
{
    if (wiz.main.w) PostMessageA(wiz.main.w, WM_ASKING, on != 0, 0);
}

HWND wiz_window(void)
{
    return wiz.main.w;
}

void wiz_close(void)
{
    if (!wiz.main.w) return;
    PostMessageA(wiz.main.w, WM_END, 0, 0);
    WaitForSingleObject(wiz.thread, 5000);
    CloseHandle(wiz.thread);
    wiz.thread = NULL;
    wiz.main.w = NULL;
}
