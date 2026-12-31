/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "uiwin.h"

#define TREE_X 8
#define TREE_Y 8
#define TREE_W 150
#define TREE_H 334
#define TREE_ROW 17
#define TIMER_LIVE 1
#define TIMER_ASK 2
#define TIMER_REPEAT 3
#define WM_LIVE (WM_USER + 20)
#define WM_BEGIN (WM_USER + 21)
#define EDITS 3
#define HEADER P_COUNT          /* the tree's cursor stands on a device */
#define ASK_SECONDS 15

static const char main_class[] = "RdcHidControl", drop_class[] = "RdcHidDrop",
                  ask_class[] = "RdcHidAsk";

static struct {
    HWND w, drop, ask, scroll;
    struct ui_start start;
    const struct ui_env *env;
    struct ui_model model;
    struct ui_view view;
    struct ui_page page;
    struct ui_live_track track;
    HFONT font, bold;
    unsigned focus;
    DWORD focus_value;
    unsigned cursor;            /* a topic, or HEADER */
    int closed;                 /* the device's topics are folded in */
    BYTE last[UD_KINDS];        /* the page of each kind used last */
    HWND edit[EDITS];
    WORD edit_id[EDITS];
    WNDPROC edit_proc, scroll_proc;
    unsigned bad;               /* the edit field whose number is wrong */
    unsigned down;              /* the button held */
    unsigned drag;              /* the slider whose thumb is held, ID_TREE none */
    int tree_top;
    int dx, dy;                 /* scrolled by, device pixels */
    int width, height;          /* of the whole content, device pixels */
    int busy, front, in_action, filling;
    unsigned visit;
    /* the drop-down list */
    unsigned drop_field, drop_count;
    int drop_row, drop_top;
    DWORD drop_value[UI_CHOICES + 1];
    const char *drop_name[UI_CHOICES + 1];
    /* the direction question */
    unsigned trial;
    unsigned trials;            /* a bit per store still to be asked about */
    DWORD trial_old[UI_STORES][U_FIELDS];
    DWORD ask_start;
    int ask_left, ask_focus, ask_close;
    /* the thread that asks for Live */
    HANDLE thread, wake;
    volatile int quit;
    struct ui_device asked;
    unsigned asked_visit;
    BYTE answer[RDCH_LV_MAX_BLOCK];
    DWORD answer_size;
    volatile int answered;
} win;

static void rebuild(void);
static void close_drop(int take);

static void zero(void *data, unsigned size)
{
    BYTE *b = data;

    while (size--) *b++ = 0;
}

struct ui_model *ui_window_model(void) { return &win.model; }
const struct ui_page *ui_window_page(void) { return &win.page; }
struct ui_view *ui_window_view(void) { return &win.view; }
HWND ui_ask_window(void) { return win.ask; }

static void make_paint(struct ui_paint *p, HDC dc)
{
    zero(p, sizeof(*p));
    p->dc = dc;
    p->dpi = ui_dpi;
    p->font = win.font;
    p->bold = win.bold;
}

/* ---- the list of pages ---- */
static int flat(void)
{
    /* One device beside General, or none: no level of devices. */
    return win.model.devices <= 2;
}

struct row {
    unsigned device, topic;     /* topic HEADER: the device itself */
};

static unsigned tree_rows(struct row *row, unsigned size)
{
    BYTE topic[P_COUNT];
    unsigned d, i, n = 0, count;

    for (d = 0; d < win.model.devices; ++d) {
        if (n < size) {
            row[n].device = d;
            row[n++].topic = HEADER;
        }
        if (!flat() && (d != win.view.device || win.closed)) continue;
        count = ui_topics(&win.model, d, topic);
        for (i = 0; i < count && n < size; ++i) {
            row[n].device = d;
            row[n++].topic = topic[i];
        }
    }
    return n;
}

#define TREE_SEEN ((TREE_H - 8) / TREE_ROW)
/* The cursor's row is always seen. */
static void tree_scroll(void)
{
    struct row row[64];
    int n = (int)tree_rows(row, 64), i, at = 0;

    for (i = 0; i < n; ++i)
        if (row[i].device == win.view.device && row[i].topic == win.cursor) at = i;
    if (at < win.tree_top) win.tree_top = at;
    if (at >= win.tree_top + TREE_SEEN) win.tree_top = at - TREE_SEEN + 1;
    if (win.tree_top > n - TREE_SEEN) win.tree_top = n - TREE_SEEN;
    if (win.tree_top < 0) win.tree_top = 0;
}

static void draw_tree(const struct ui_paint *p)
{
    struct row row[64];
    unsigned n = tree_rows(row, 64), i;
    int wide = TREE_W - (n > TREE_SEEN ? 18 : 0);
    int y = TREE_Y + 4, x, w, chosen, header;
    const char *s;

    ui_sunken(p, TREE_X, TREE_Y, TREE_X + TREE_W, TREE_Y + TREE_H, ui_sys(COLOR_WINDOW));
    if (n > TREE_SEEN)
        ui_scrollbar(p, TREE_X + TREE_W - 18, TREE_Y + 2, TREE_Y + TREE_H - 2, win.tree_top,
                     TREE_SEEN, (int)n);
    for (i = (unsigned)win.tree_top; i < n && i < (unsigned)win.tree_top + TREE_SEEN;
         ++i, y += TREE_ROW) {
        header = row[i].topic == HEADER;
        s = header ? win.model.device[row[i].device].name : ui_topic_name(row[i].topic);
        if (header && flat()) {
            ui_text(p, TREE_X + 6, y, s, UI_INK_TEXT, 1, wide - 12);
            continue;
        }
        x = TREE_X + (flat() ? 12 : header ? 20 : 34);
        if (header) {
            ui_frame(p, TREE_X + 6, y + 3, TREE_X + 15, y + 12, UI_GREY, UI_WHITE);
            ui_line(p, TREE_X + 8, y + 7, TREE_X + 13, y + 7, UI_BLACK, 1);
            if (row[i].device != win.view.device || win.closed)
                ui_line(p, TREE_X + 10, y + 5, TREE_X + 10, y + 10, UI_BLACK, 1);
        }
        chosen = row[i].device == win.view.device && row[i].topic == win.cursor;
        w = ui_text_width(p, s, 0);
        if (w > TREE_X + wide - x - 4) w = TREE_X + wide - x - 4;
        if (chosen) {
            ui_fill(p, x - 2, y, x + w + 3, y + 14, ui_sys(COLOR_HIGHLIGHT));
            if (win.focus == ID_TREE) ui_dotted(p, x - 2, y, x + w + 3, y + 14);
        }
        ui_text(p, x, y, s, chosen ? UI_INK_CHOSEN : UI_INK_TEXT, 0, TREE_X + wide - x - 3);
    }
}

void ui_paint_all(const struct ui_paint *p)
{
    ui_fill(p, 0, 0, UI_WIDTH + 200, UI_HEIGHT + 200, ui_face());
    draw_tree(p);
    ui_draw_items(&win.page, p, &win.view, &win.track.shown, win.focus, win.focus_value, win.down,
                  NULL);
}

static void paint(HWND w)
{
    PAINTSTRUCT ps;
    struct ui_paint p;
    HDC dc = BeginPaint(w, &ps), mem;
    HBITMAP bitmap = NULL;
    HGDIOBJ old = NULL;
    RECT r = ps.rcPaint;
    int cx = r.right - r.left, cy = r.bottom - r.top;

    if (cx > 0 && cy > 0) {
        mem = CreateCompatibleDC(dc);
        if (mem) bitmap = CreateCompatibleBitmap(dc, cx, cy);
        if (bitmap) old = SelectObject(mem, bitmap);
        make_paint(&p, bitmap ? mem : dc);
        SetViewportOrgEx(p.dc, bitmap ? -r.left - win.dx : -win.dx,
                         bitmap ? -r.top - win.dy : -win.dy, NULL);
        r.left += win.dx;
        r.right += win.dx;
        r.top += win.dy;
        r.bottom += win.dy;
        ui_fill(&p, ui_unpx(r.left) - 1, ui_unpx(r.top) - 1, ui_unpx(r.right) + 1,
                ui_unpx(r.bottom) + 1, ui_face());
        if (r.left < ui_px(TREE_X + TREE_W)) draw_tree(&p);
        ui_draw_items(&win.page, &p, &win.view, &win.track.shown, win.focus, win.focus_value,
                      win.down, &r);
        SetViewportOrgEx(p.dc, 0, 0, NULL);
        if (bitmap) {
            BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, cx, cy, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bitmap);
        }
        if (mem) DeleteDC(mem);
    }
    EndPaint(w, &ps);
}

static void item_rect(const struct ui_item *i, RECT *r)
{
    r->left = ui_px(i->x) - win.dx;
    r->top = ui_px(i->y) - win.dy;
    r->right = ui_px(i->x + i->w) - win.dx + 1;
    r->bottom = ui_px(i->y + i->h) - win.dy + 1;
}

static void redraw_live(void)
{
    unsigned i;
    RECT r;

    for (i = 0; i < win.page.items; ++i)
        if (win.page.item[i].kind == UI_LIVE) {
            item_rect(&win.page.item[i], &r);
            InvalidateRect(win.w, &r, FALSE);
        }
}

/* ---- pages ---- */
static int known(unsigned device, unsigned page)
{
    BYTE topic[P_COUNT];
    unsigned i, n = ui_topics(&win.model, device, topic);

    for (i = 0; i < n; ++i)
        if (topic[i] == page) return 1;
    return 0;
}

static unsigned page_of(unsigned device)
{
    unsigned kind = win.model.device[device].kind, page = win.last[kind];
    BYTE topic[P_COUNT];

    if (page != P_NONE && known(device, page)) return page;
    page = ui_first_topic(kind);
    if (known(device, page)) return page;
    return ui_topics(&win.model, device, topic) ? topic[0] : P_DEVICES;
}

static struct ui_store *store(void)
{
    return ui_page_store(&win.view);
}

static struct ui_item *find_item(unsigned id, DWORD value)
{
    unsigned i;

    for (i = 0; i < win.page.items; ++i)
        if (UI_CONTROL(win.page.item[i].kind) && win.page.item[i].id == id &&
            (win.page.item[i].kind != UI_RADIO || win.page.item[i].value == value))
            return &win.page.item[i];
    return NULL;
}

static void into_view(const struct ui_item *i)
{
    RECT r, c;
    int dx = win.dx, dy = win.dy;

    if (!GetClientRect(win.w, &c) || (win.width <= c.right && win.height <= c.bottom)) return;
    item_rect(i, &r);
    if (r.right > c.right) dx += r.right - c.right + 4;
    if (r.bottom > c.bottom) dy += r.bottom - c.bottom + 4;
    if (r.left < 0 || r.right - r.left > c.right) dx = ui_px(i->x) - 4;
    if (r.top < 0) dy = ui_px(i->y) - 4;
    if (dx != win.dx) SendMessageA(win.w, WM_HSCROLL, MAKELONG(SB_THUMBPOSITION, dx), 0);
    if (dy != win.dy) SendMessageA(win.w, WM_VSCROLL, MAKELONG(SB_THUMBPOSITION, dy), 0);
}

static void focus_on(unsigned id, DWORD value)
{
    unsigned i;
    int changed = id != win.focus || value != win.focus_value;

    win.focus = id;
    win.focus_value = value;
    if (changed) {
        win.view.focus = id;
        win.view.focus_value = value;
        rebuild();
        if (id != ID_TREE && find_item(id, value)) into_view(find_item(id, value));
    }
    for (i = 0; i < EDITS; ++i)
        if (win.edit[i] && win.edit_id[i] == id) {
            if (GetFocus() != win.edit[i]) SetFocus(win.edit[i]);
            return;
        }
    if (GetActiveWindow() == win.w && GetFocus() != win.w) SetFocus(win.w);
}

static void edit_text(unsigned id, char *text)
{
    struct ui_store *s = store();

    text[0] = 0;
    if (id == ID_NAME || !s) return;
    if (id >= UI_FAULT_TEXT) {
        lstrcpyA(text, s->text_now[id - UI_FAULT_TEXT]);
        return;
    }
    ui_format(text, &win.model, s, id, s->now[id]);
    /* The unit stands beside the field. */
    for (; *text; ++text)
        if (*text == ' ' || *text == '%') *text = 0;
}

static LRESULT CALLBACK edit_keys(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if ((m == WM_KEYDOWN && (wp == VK_TAB || wp == VK_RETURN || wp == VK_ESCAPE)) ||
        m == WM_SYSCHAR || (m == WM_KEYDOWN && wp == 'S' && GetKeyState(VK_CONTROL) < 0))
        return SendMessageA(GetParent(w), m, wp, lp);
    if (m == WM_CHAR && (wp == '\t' || wp == '\r' || wp == 27 || wp == 19)) return 0;
    if (m == WM_SETFOCUS) {
        unsigned i;

        for (i = 0; i < EDITS; ++i)
            if (win.edit[i] == w && win.focus != win.edit_id[i]) {
                win.focus = win.view.focus = win.edit_id[i];
                rebuild();
            }
    }
    return CallWindowProcA(win.edit_proc, w, m, wp, lp);
}

/* The list to scroll takes the keyboard when it is clicked. */
static LRESULT CALLBACK scroll_keys(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if ((m == WM_KEYDOWN && (wp == VK_TAB || wp == VK_RETURN || wp == VK_ESCAPE ||
                             (wp == 'S' && GetKeyState(VK_CONTROL) < 0))) || m == WM_SYSCHAR)
        return SendMessageA(GetParent(w), m, wp, lp);
    return CallWindowProcA(win.scroll_proc, w, m, wp, lp);
}

/* It shows whole lines. */
static void place_scroll(const RECT *r)
{
    int line = (int)SendMessageA(win.scroll, LB_GETITEMHEIGHT, 0, 0);
    int frame = 2 * GetSystemMetrics(SM_CYBORDER), high = r->bottom - r->top;

    if (line > 0 && high > line + frame) high = (high - frame) / line * line + frame;
    MoveWindow(win.scroll, r->left, r->top, r->right - r->left, high, TRUE);
}

/* Windows' own edit fields and the list to scroll, where the page has them. */
static void children(void)
{
    const struct ui_item *i;
    char text[UI_TEXT_SIZE];
    unsigned n, k;
    int want[EDITS], free, scroll = 0;
    RECT r;

    for (k = 0; k < EDITS; ++k) want[k] = 0;
    for (n = 0; n < win.page.items; ++n) {
        i = &win.page.item[n];
        item_rect(i, &r);
        if (i->kind == UI_TRY && i->value == TRY_SCROLL && i->h > 20) {
            scroll = 1;
            if (!win.scroll) {
                win.scroll = CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_BORDER | WS_VSCROLL |
                                             LBS_NOINTEGRALHEIGHT, r.left, r.top, r.right - r.left,
                                             r.bottom - r.top, win.w, NULL, win.start.instance, NULL);
                if (win.scroll) {
                    win.scroll_proc = (WNDPROC)SetWindowLongA(win.scroll, GWL_WNDPROC,
                                                              (LONG)scroll_keys);
                    SendMessageA(win.scroll, WM_SETFONT, (WPARAM)win.font, 0);
                    for (k = 1; k <= 60; ++k) {
                        wsprintfA(text, "Scroll this text. Line %u", k);
                        SendMessageA(win.scroll, LB_ADDSTRING, 0, (LPARAM)text);
                    }
                    place_scroll(&r);
                    ShowWindow(win.scroll, SW_SHOWNA);
                }
            } else {
                place_scroll(&r);
            }
            continue;
        }
        if (i->kind != UI_EDIT) continue;
        for (k = 0; k < EDITS && !(win.edit[k] && win.edit_id[k] == i->id); ++k) {}
        if (k == EDITS) {
            for (free = 0; free < EDITS && win.edit[free]; ++free) {}
            if (free == EDITS) continue;
            k = (unsigned)free;
            win.edit_id[k] = i->id;
            win.filling = 1;
            win.edit[k] = CreateWindowExA(0, "EDIT", "", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10,
                                          win.w, NULL, win.start.instance, NULL);
            if (win.edit[k]) {
                WNDPROC own = (WNDPROC)SetWindowLongA(win.edit[k], GWL_WNDPROC, (LONG)edit_keys);

                if (own) win.edit_proc = own;
                SendMessageA(win.edit[k], WM_SETFONT, (WPARAM)win.font, 0);
                SendMessageA(win.edit[k], EM_LIMITTEXT, i->id < U_FIELDS ? 8 : i->id == ID_NAME ? 60 :
                             100, 0);
                edit_text(i->id, text);
                SetWindowTextA(win.edit[k], text);
            }
            win.filling = 0;
            if (!win.edit[k]) continue;
        }
        want[k] = 1;
        MoveWindow(win.edit[k], r.left + ui_px(4), r.top + ui_px(4), r.right - r.left - ui_px(8),
                   ui_px(14), TRUE);
        EnableWindow(win.edit[k], !(i->flags & UI_F_OFF));
        ShowWindow(win.edit[k], SW_SHOWNA);
    }
    for (k = 0; k < EDITS; ++k)
        if (win.edit[k] && !want[k]) {
            HWND gone = win.edit[k];

            win.edit[k] = NULL;
            if (GetFocus() == gone) SetFocus(win.w);
            DestroyWindow(gone);
            if (win.bad == win.edit_id[k]) win.bad = 0;
        }
    if (!scroll && win.scroll) {
        DestroyWindow(win.scroll);
        win.scroll = NULL;
    }
}

/* An edit field shows its value again: another line was chosen, or the value
 * was set by a button. */
static void refill(void)
{
    char text[UI_TEXT_SIZE];
    unsigned k;

    win.filling = 1;
    for (k = 0; k < EDITS; ++k)
        if (win.edit[k] && win.edit_id[k] != ID_NAME) {
            edit_text(win.edit_id[k], text);
            SetWindowTextA(win.edit[k], text);
        }
    win.filling = 0;
    win.bad = 0;
}

static void rebuild(void)
{
    struct ui_paint p;
    HDC dc;
    unsigned n;

    if (!win.w) return;
    for (n = 0; n < UI_LISTS; ++n) {
        unsigned rows, id = ID_LIST_FINE + n;

        if ((id == ID_LIST_PROGRAMS && win.view.page != P_MOUSE_MIDDLE) ||
            (id == ID_LIST_FINE && win.view.page != P_STICK_FINE && win.view.page != P_SCREEN_FINE) ||
            (id == ID_LIST_START && win.view.page != P_START)) continue;
        rows = ui_list_rows(&win.view, id);
        if (win.view.row[n] >= (int)rows) win.view.row[n] = rows ? (int)rows - 1 : 0;
    }
    dc = GetDC(win.w);
    make_paint(&p, dc);
    ui_build(&win.page, &p, &win.view);
    ReleaseDC(win.w, dc);
    children();
    InvalidateRect(win.w, NULL, FALSE);
}

static void live_timer(void)
{
    KillTimer(win.w, TIMER_LIVE);
    if (ui_page_live(win.view.page) && !IsIconic(win.w) && win.env->live)
        SetTimer(win.w, TIMER_LIVE, win.front ? 40 : 250, NULL);
}

void ui_show_page(unsigned device, unsigned page)
{
    unsigned n;

    close_drop(0);
    win.view.device = device;
    win.view.page = page;
    win.cursor = page;
    win.closed = 0;
    tree_scroll();
    if (win.drag != ID_TREE || win.down) {
        win.drag = ID_TREE;
        if (GetCapture() == win.w) ReleaseCapture();
    }
    win.last[win.model.device[device].kind] = (BYTE)page;
    for (n = 0; n < UI_LISTS; ++n)
        if (n != ID_LIST_DEVICES - ID_LIST_FINE) win.view.row[n] = win.view.top[n] = 0;
    win.view.aligned = win.view.tried = 0;
    win.view.focus = ID_TREE;
    win.focus = ID_TREE;
    win.focus_value = 0;
    win.down = 0;
    ++win.visit;
    ui_live_start(&win.track, &win.model.device[device], GetTickCount());
    if (win.start.keep) win.start.keep(win.model.device[device].kind, page);
    /* No field of the page before stays: its value is another one now. */
    for (n = 0; n < EDITS; ++n)
        if (win.edit[n]) {
            HWND gone = win.edit[n];

            win.edit[n] = NULL;
            DestroyWindow(gone);
        }
    win.bad = 0;
    rebuild();
    live_timer();
}

void ui_show_live(const struct ui_live *l)
{
    win.track.shown = *l;
    redraw_live();
}

/* ---- live ---- */
static DWORD WINAPI live_thread(void *context)
{
    unsigned visit;

    (void)context;
    for (;;) {
        WaitForSingleObject(win.wake, INFINITE);
        if (win.quit) return 0;
        visit = win.asked_visit;
        win.answer_size = win.env->live(win.env->context, &win.asked, win.answer, sizeof(win.answer));
        /* The timer looks too: a full message queue must not end it. */
        win.answered = 1;
        if (win.quit) return 0;
        PostMessageA(win.w, WM_LIVE, visit, 0);
    }
}

static void take_live(void)
{
    if (!win.answered) {
        /* A driver that keeps the thread waiting gives no answer either. */
        if (win.busy && win.asked_visit == win.visit &&
            ui_live_answer(&win.track, &win.model.device[win.view.device], NULL, 0,
                           GetTickCount())) redraw_live();
        return;
    }
    win.answered = 0;
    win.busy = 0;
    if (win.asked_visit == win.visit &&
        ui_live_answer(&win.track, &win.model.device[win.view.device], win.answer, win.answer_size,
                       GetTickCount())) redraw_live();
}

static void ask_live(void)
{
    const struct ui_device *d = &win.model.device[win.view.device];
    DWORD id;

    if (win.busy || !d->live || win.in_action) return;
    if (!win.wake) win.wake = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!win.thread && win.wake) win.thread = CreateThread(NULL, 0, live_thread, NULL, 0, &id);
    if (!win.thread) return;
    win.busy = 1;
    win.asked = *d;
    win.asked_visit = win.visit;
    SetEvent(win.wake);
}

/* ---- Apply ---- */
void (*ui_say)(const char *);

unsigned ui_window_focus(DWORD *value)
{
    *value = win.focus_value;
    return win.focus;
}

int ui_window_in_view(void)
{
    struct ui_item *i = find_item(win.focus, win.focus_value);
    RECT r, c;

    if (win.focus == ID_TREE) return 1;
    if (!i) return 0;
    item_rect(i, &r);
    GetClientRect(win.w, &c);
    /* One that is larger than the window shows its left end. */
    return r.left >= 0 && r.top >= 0 && r.left < c.right && r.bottom <= c.bottom &&
           (r.right <= c.right || r.right - r.left > c.right);
}

static void say(const char *text, UINT icon)
{
    int before = win.in_action;

    if (ui_say) {
        ui_say(text);
        return;
    }

    win.in_action = 1;
    MessageBoxA(win.w, text, win.start.title, MB_OK | icon);
    win.in_action = before;
}

static const char *joined(const struct ui_result *r)
{
    if (r->failed) return "Some settings could not be saved. They are still on their page.";
    if (r->waits == UW_RESTART) return "Saved. Some changes take effect after you restart Windows.";
    if (r->waits == UW_REPLUG)
        return "Saved. Some changes take effect after you unplug the device and plug it in again, or restart Windows.";
    return NULL;
}

static unsigned page_with(unsigned kind, unsigned field, unsigned *device, const struct ui_store *s)
{
    struct ui_view look = win.view;
    WORD fields[U_FIELDS];
    BYTE topic[P_COUNT];
    unsigned d, i, k, n, count;

    (void)kind;
    for (d = 0; d < win.model.devices; ++d) {
        count = ui_topics(&win.model, d, topic);
        for (i = 0; i < count; ++i) {
            look.device = d;
            look.page = topic[i];
            if (ui_page_store(&look) != s) continue;
            if (field >= UI_FAULT_TEXT) {
                if (topic[i] == P_MOUSE_SIDE) {
                    *device = d;
                    return topic[i];
                }
                continue;
            }
            n = ui_page_fields(&look, fields);
            for (k = 0; k < n; ++k)
                if (fields[k] == field) {
                    *device = d;
                    return topic[i];
                }
        }
    }
    return P_NONE;
}

/* A line of a list has the field: choose it, so that its value can be seen. */
static void show_field(unsigned field)
{
    unsigned list, row;

    for (list = ID_LIST_FINE; list <= ID_LIST_START; ++list) {
        if (list == ID_LIST_PROGRAMS || list == ID_LIST_DEVICES || !find_item(list, 0)) continue;
        for (row = 0; ui_list_field(&win.view, list, row) != U_FIELDS; ++row) {
            if (ui_list_field(&win.view, list, row) == field) {
                win.view.row[list - ID_LIST_FINE] = (int)row;
                rebuild();
                break;
            }
            if (list == ID_LIST_ACTIONS && row >= 9) break;
        }
    }
    focus_on(field, store() && field < U_FIELDS ? store()->now[field] : 0);
}

/* A number that is wrong as typed is not left behind. */
static int leave(void)
{
    if (!win.bad) return 1;
    say("This number is not within the range shown beside it.", MB_ICONEXCLAMATION);
    focus_on(win.bad, 0);
    return 0;
}

static int faults(void)
{
    unsigned i, field, page, device = 0;

    if (!leave()) return 1;
    for (i = 0; i < win.model.stores; ++i) {
        field = ui_fault(&win.model, &win.model.store[i], win.env->keys);
        if (field == U_FIELDS) continue;
        page = page_with(0, field, &device, &win.model.store[i]);
        if (page != P_NONE) {
            ui_show_page(device, page);
            show_field(field);
        }
        say(field >= UI_FAULT_TEXT ? "These keys are not right. An example: Ctrl+Shift+Tab." :
            field == U_XMAX || field == U_YMAX ? "The two edges must be different numbers." :
            "This value is not within its range.", MB_ICONEXCLAMATION);
        return 1;
    }
    return 0;
}

static void next_trial(void);

static const char still_busy[] =
    "The screen is busy, with a calibration for one, and still has the new direction. Choose Apply once more to put the old one back.";

static const char still_noted[] =
    "The new direction could not be kept for good. The old one comes back when this window starts the next time.";

/* The old values of a direction are not to come back any more. */
static int forget_old(struct ui_store *s)
{
    return !win.env->trial || win.env->trial(win.env->context, &win.model, s, UI_TRIAL_FORGET);
}

/* 1: all is written; the window may close unless it asks. */
static int apply(void)
{
    struct ui_result result;
    struct ui_store *s;
    const char *text;
    unsigned i, f, turned = 0;
    int half, live, lost = 0, noted = 0;

    if (faults()) return 0;
    for (i = 0; i < win.model.stores; ++i) {
        s = &win.model.store[i];
        if (s->kind != US_TOUCH) continue;
        ui_whole_axes(s);
        for (f = 0; f < U_FIELDS; ++f)
            if (ui_direction(f) && ui_edited(s, f)) turned |= 1U << i;
        if (!(turned >> i & 1)) continue;
        if (win.env->trial && !win.env->trial(win.env->context, &win.model, s, UI_TRIAL_KEEP)) {
            while (i-- > 0)
                if (turned >> i & 1) forget_old(&win.model.store[i]);
            say("The settings could not be saved.", MB_ICONEXCLAMATION);
            return 0;
        }
        for (f = 0; f < U_FIELDS; ++f) win.trial_old[i][f] = s->loaded[f];
        /* An older direction may have come back just now, and the new edge
         * does not go with it. */
        if (ui_fault(&win.model, s, NULL) != U_FIELDS) {
            for (++i; i-- > 0; )
                if (turned >> i & 1) forget_old(&win.model.store[i]);
            faults();
            return 0;
        }
    }
    ui_apply(&win.model, win.env, &result);
    for (i = 0; i < win.model.stores; ++i) {
        if (!(turned >> i & 1)) continue;
        s = &win.model.store[i];
        for (f = half = 0; f < U_FIELDS; ++f)
            if (ui_direction(f) && ui_edited(s, f)) half = 1;
        if (!half) continue;
        /* Not all of them were written: none of them counts. The old values
         * stay kept for the next start if they cannot be put back now. */
        turned &= ~(1U << i);
        if (!ui_turn_back(&win.model, win.env, s, win.trial_old[i])) lost = 1;
        else if (!forget_old(s)) noted = 1;
    }
    /* Those that had to wait for it. */
    ui_ask_drivers(&win.model, win.env, &result);
    for (i = 0; i < win.model.stores; ++i) {
        if (!(turned >> i & 1)) continue;
        s = &win.model.store[i];
        for (f = 0, live = 1; f < U_FIELDS; ++f)
            if (ui_direction(f) && s->waits[f]) live = 0;
        /* A calibration has the screen, say: the driver would take the new
         * direction later, when nobody is asked about it. */
        if (s->ask) {
            result.failed = 1;
            if (!ui_turn_back(&win.model, win.env, s, win.trial_old[i])) lost = 1;
            else if (!forget_old(s)) noted = 1;
        } else if (live) win.trials |= 1U << i;
        else if (!forget_old(s)) noted = 1;
    }
    win.view.note = NULL;
    text = joined(&result);
    if (lost)
        text = "The direction could not be saved, nor the old one put back. Start this window again to put it back.";
    else if (noted) text = still_noted;
    for (i = 0; i < win.model.stores; ++i)
        if (win.model.store[i].goes_back && !lost) {
            /* The window stays: closed, it could not ask the driver again. */
            text = still_busy;
            result.failed = 1;
        }
    if (result.waits == UW_RESTART)
        win.view.note = "Saved. Some changes take effect after you restart Windows.";
    rebuild();
    if (text) say(text, result.failed ? MB_ICONEXCLAMATION : MB_ICONINFORMATION);
    next_trial();
    return !result.failed;
}

/* ---- the direction question ---- */
DWORD (*ui_clock)(void);

static DWORD clock_now(void)
{
    return ui_clock ? ui_clock() : GetTickCount();
}

/* The answer for the store that is asked about. */
static void trial_end(int keep)
{
    struct ui_store *s = &win.model.store[win.trial];

    win.trials &= ~(1U << win.trial);
    if (!keep && !ui_turn_back(&win.model, win.env, s, win.trial_old[win.trial])) {
        win.ask_close = 0;
        say("The old direction could not be put back. Start this window again to put it back.",
            MB_ICONEXCLAMATION);
        return;
    }
    if (!forget_old(s) && keep) {
        win.ask_close = 0;
        say(still_noted, MB_ICONEXCLAMATION);
    } else if (!keep && s->goes_back) {
        win.ask_close = 0;
        say(still_busy, MB_ICONEXCLAMATION);
    }
}

static void ask_end(int keep)
{
    HWND gone = win.ask;

    if (!gone) return;
    win.ask = NULL;
    KillTimer(gone, TIMER_ASK);
    EnableWindow(win.w, TRUE);
    DestroyWindow(gone);
    trial_end(keep);
    if (!win.start.hidden) SetForegroundWindow(win.w);
    rebuild();
    next_trial();
    if (!win.ask && win.ask_close) DestroyWindow(win.w);
}

static void next_trial(void)
{
    unsigned i;

    if (win.ask) return;
    for (i = 0; i < win.model.stores; ++i) {
        if (!(win.trials >> i & 1)) continue;
        win.trial = i;
        ui_ask_direction();
        if (win.ask) return;
        /* Without the question nobody could say no. */
        trial_end(0);
        rebuild();
    }
}

#define ASK_W 326
#define ASK_H 118
static void ask_paint(HDC dc)
{
    struct ui_paint p;
    char line[64];

    make_paint(&p, dc);
    ui_fill(&p, 0, 0, ASK_W + 40, ASK_H + 40, ui_face());
    ui_text(&p, 14, 12, "Is the direction right now?", UI_INK_TEXT, 1, 300);
    ui_para(&p, 14, 30, 300,
            "Touch the screen and see if the pointer comes to your finger. Keep it only if it does.",
            UI_INK_TEXT, 1);
    wsprintfA(line, "The old direction comes back in %d seconds.", win.ask_left);
    ui_text(&p, 14, 64, line, UI_INK_TEXT, 0, 300);
    ui_button(&p, 54, 86, 106, 23, "&Keep direction", win.ask_focus == 0, 0, win.ask_focus == 0, 0);
    ui_button(&p, 168, 86, 106, 23, "&Put it back", win.ask_focus == 1, 0, win.ask_focus == 1, 0);
}

static LRESULT CALLBACK ask_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps;
    int x, y;

    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        BeginPaint(w, &ps);
        ask_paint(ps.hdc);
        EndPaint(w, &ps);
        return 0;
    case WM_TIMER:
        /* By the clock: a busy PC holds timer messages back. */
        win.ask_left = ASK_SECONDS - (int)((clock_now() - win.ask_start) / 1000);
        if (win.ask_left <= 0) ask_end(0);
        else InvalidateRect(w, NULL, FALSE);
        return 0;
    case WM_LBUTTONUP:
        x = ui_unpx((short)LOWORD(lp));
        y = ui_unpx((short)HIWORD(lp));
        if (y >= 86 && y < 109 && x >= 54 && x < 160) ask_end(1);
        else if (y >= 86 && y < 109 && x >= 168 && x < 274) ask_end(0);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) ask_end(0);
        else if (wp == VK_RETURN || wp == VK_SPACE) ask_end(win.ask_focus == 0);
        else if (wp == VK_TAB || wp == VK_LEFT || wp == VK_RIGHT) {
            win.ask_focus ^= 1;
            InvalidateRect(w, NULL, FALSE);
        }
        return 0;
    case WM_SYSCHAR:
        if (wp == 'k' || wp == 'K') ask_end(1);
        else if (wp == 'p' || wp == 'P') ask_end(0);
        else break;
        return 0;
    case WM_CLOSE:
        ask_end(0);
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

void ui_ask_direction(void)
{
    RECT r, at;

    r.left = r.top = 0;
    r.right = ui_px(ASK_W);
    r.bottom = ui_px(ASK_H);
    AdjustWindowRect(&r, WS_POPUP | WS_CAPTION, FALSE);
    if (!GetWindowRect(win.w, &at)) at.left = at.top = 0;
    win.ask_left = ASK_SECONDS;
    win.ask_focus = 1;
    win.ask_start = clock_now();
    win.ask = CreateWindowExA(0, ask_class, win.start.title, WS_POPUP | WS_CAPTION,
                              at.left + ui_px(40), at.top + ui_px(190), r.right - r.left,
                              r.bottom - r.top, win.w, NULL, win.start.instance, NULL);
    if (!win.ask) return;
    if (!SetTimer(win.ask, TIMER_ASK, 1000, NULL)) {
        DestroyWindow(win.ask);
        win.ask = NULL;
        return;
    }
    EnableWindow(win.w, FALSE);
    if (win.start.hidden) return;
    ShowWindow(win.ask, SW_SHOW);
    SetFocus(win.ask);
}

/* ---- the drop-down list ---- */
#define DROP_ROW 15
#define DROP_MOST 12
static int drop_seen(void)
{
    return win.drop_count > DROP_MOST ? DROP_MOST : (int)win.drop_count;
}

static void close_drop(int take)
{
    HWND gone = win.drop;
    struct ui_store *s = store();
    DWORD value;

    if (!gone) return;
    win.drop = NULL;
    if (GetCapture() == gone) ReleaseCapture();
    DestroyWindow(gone);
    if (!take || !s || win.drop_row < 0 || win.drop_row >= (int)win.drop_count) return;
    value = win.drop_value[win.drop_row];
    if (value == s->now[win.drop_field]) return;
    if (win.drop_field == U_LOGDRIVER) ui_log_choose(&win.model, s, value);
    else s->now[win.drop_field] = value;
    rebuild();
}

static LRESULT CALLBACK drop_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps;
    struct ui_paint p;
    RECT c;
    int i, row, wide, inside;

    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        BeginPaint(w, &ps);
        make_paint(&p, ps.hdc);
        GetClientRect(w, &c);
        wide = ui_unpx(c.right);
        ui_fill(&p, 0, 0, wide + 1, ui_unpx(c.bottom) + 1, ui_sys(COLOR_WINDOW));
        for (i = 0; i < drop_seen(); ++i) {
            row = win.drop_top + i;
            if (row == win.drop_row)
                ui_fill(&p, 0, i * DROP_ROW, wide + 1, (i + 1) * DROP_ROW, ui_sys(COLOR_HIGHLIGHT));
            ui_text(&p, 4, i * DROP_ROW + 1, win.drop_name[row],
                    row == win.drop_row ? UI_INK_CHOSEN : UI_INK_TEXT, 0, wide - 6);
        }
        EndPaint(w, &ps);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
        GetClientRect(w, &c);
        inside = (short)LOWORD(lp) >= 0 && (short)LOWORD(lp) < c.right && (short)HIWORD(lp) >= 0 &&
                 (short)HIWORD(lp) < c.bottom;
        if (inside) {
            row = win.drop_top + ui_unpx((short)HIWORD(lp)) / DROP_ROW;
            if (row != win.drop_row && row < (int)win.drop_count) {
                win.drop_row = row;
                InvalidateRect(w, NULL, FALSE);
            }
            if (m == WM_LBUTTONUP) close_drop(1);
        } else if (m == WM_LBUTTONDOWN) {
            close_drop(0);
        }
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

static void open_drop(const struct ui_item *i)
{
    RECT r;
    POINT at;
    int h, screen = GetSystemMetrics(SM_CYSCREEN);
    unsigned k;
    struct ui_store *s = store();

    if (win.drop || !s || (i->flags & UI_F_OFF)) return;
    win.drop_field = i->id;
    win.drop_count = ui_choices(&win.model, s, i->id, win.drop_value, win.drop_name);
    if (!win.drop_count) return;
    win.drop_row = 0;
    for (k = 0; k < win.drop_count; ++k)
        if (win.drop_value[k] == s->now[i->id]) win.drop_row = (int)k;
    win.drop_top = win.drop_row >= DROP_MOST ? win.drop_row - DROP_MOST + 1 : 0;
    item_rect(i, &r);
    at.x = r.left;
    at.y = r.bottom - 1;
    ClientToScreen(win.w, &at);
    h = ui_px(drop_seen() * DROP_ROW) + 2;
    if (at.y + h > screen) at.y -= h + r.bottom - r.top - 1;
    win.drop = CreateWindowExA(0, drop_class, NULL, WS_POPUP | WS_BORDER, at.x, at.y,
                               r.right - r.left - 1, h, win.w, NULL, win.start.instance, NULL);
    if (!win.drop) return;
    ShowWindow(win.drop, SW_SHOWNOACTIVATE);
    SetCapture(win.drop);
}

static void drop_move(int by)
{
    int row = win.drop_row + by;

    if (row < 0) row = 0;
    if (row >= (int)win.drop_count) row = (int)win.drop_count - 1;
    win.drop_row = row;
    if (row < win.drop_top) win.drop_top = row;
    if (row >= win.drop_top + drop_seen()) win.drop_top = row - drop_seen() + 1;
    InvalidateRect(win.drop, NULL, FALSE);
}

/* ---- what the controls do ---- */
static void set_value(unsigned field, DWORD value)
{
    struct ui_store *s = store();

    if (!s || !ui_enabled(&win.model, s, field) || s->now[field] == value) return;
    s->now[field] = value;
    rebuild();
}

static void slide(unsigned field, int position)
{
    int steps = ui_steps(field, &win.model);
    struct ui_store *s = store();
    DWORD now;

    if (!s) return;
    if (position < 0) position = 0;
    if (position > steps) position = steps;
    now = s->now[field] == UI_UNSET ? ui_default(&win.model, s, field) : s->now[field];
    /* A thumb that has not moved leaves the value as it was. */
    if (s->now[field] != UI_UNSET && ui_position(field, &win.model, now) == position) return;
    set_value(field, ui_at(field, &win.model, position));
}

static void choose_row(const struct ui_item *i, int row)
{
    unsigned n = i->id - ID_LIST_FINE;
    int rows = (int)ui_list_rows(&win.view, i->id), seen = ui_list_seen(i);

    if (!leave()) return;
    if (row >= rows) row = rows - 1;
    if (row < 0) row = 0;
    win.view.row[n] = row;
    if (row < win.view.top[n]) win.view.top[n] = row;
    if (row >= win.view.top[n] + seen) win.view.top[n] = row - seen + 1;
    rebuild();
    if (i->id != ID_LIST_PROGRAMS) refill();
}

static void do_action(unsigned action)
{
    const struct ui_device *d = &win.model.device[win.view.device];

    if (win.view.page == P_DEVICES) {
        unsigned row = (unsigned)win.view.row[ID_LIST_DEVICES - ID_LIST_FINE];

        if (row < win.model.lines && win.model.line[row].device != UI_NO_STORE)
            d = &win.model.device[win.model.line[row].device];
    }
    win.in_action = 1;
    if (win.env->action(win.env->context, win.w, action, d, win.view.page)) {
        EnableWindow(win.w, FALSE);
        return;
    }
    win.in_action = 0;
}

void ui_action_done(void)
{
    win.in_action = 0;
    EnableWindow(win.w, TRUE);
    SetForegroundWindow(win.w);
    ui_refresh_devices();
}

/* The devices again; pending edits stay with their store. */
void ui_refresh_devices(void)
{
    static struct ui_store before;
    struct ui_device was = win.model.device[win.view.device], *n;
    unsigned page = win.view.page, d;
    const char *text;

    if (was.store != UI_NO_STORE) before = win.model.store[was.store];
    win.env->find(win.env->context, &win.model);
    text = win.start.found ? win.start.found() : NULL;
    for (d = 0; d < win.model.devices; ++d)
        if ((n = &win.model.device[d])->kind == was.kind && known(d, page) &&
            (was.store == UI_NO_STORE || n->store == UI_NO_STORE ? n->store == was.store :
             ui_same_store(&win.model.store[n->store], &before))) break;
    if (d == win.model.devices) {
        d = win.model.devices - 1;
        page = P_DEVICES;
    }
    ui_show_page(d, page);
    if (text) say(text, MB_ICONINFORMATION);
}

static void add_name(void)
{
    struct ui_store *s = store();
    char name[64], old[64];
    unsigned k, n;

    for (k = 0; k < EDITS && !(win.edit[k] && win.edit_id[k] == ID_NAME); ++k) {}
    if (k == EDITS || !s || !GetWindowTextA(win.edit[k], name, sizeof(name))) return;
    for (n = 0; name[n]; ++n)
        if (name[n] == ';' || name[n] == ',') return;
    for (n = 0; ui_names(s->text_now[UT_NOAUTO], n, old, sizeof(old)); ++n)
        if (!lstrcmpiA(old, name)) return;
    /* RDCWHL.EXE reads 255 characters. */
    if (lstrlenA(s->text_now[UT_NOAUTO]) + lstrlenA(name) + 2 >
        (ui_nt(&win.model) ? UI_TEXT_SIZE : 256)) return;
    if (s->text_now[UT_NOAUTO][0])
        lstrcatA(s->text_now[UT_NOAUTO], ui_nt(&win.model) ? ";" : ",");
    lstrcatA(s->text_now[UT_NOAUTO], name);
    win.view.row[ID_LIST_PROGRAMS - ID_LIST_FINE] = (int)n;
    SetWindowTextA(win.edit[k], "");
    rebuild();
}

static void remove_name(void)
{
    struct ui_store *s = store();

    if (!s) return;
    ui_name_cut(s->text_now[UT_NOAUTO], (unsigned)win.view.row[ID_LIST_PROGRAMS - ID_LIST_FINE]);
    rebuild();
}

static void page_defaults(void)
{
    struct ui_store *s = store();
    WORD field[U_FIELDS];
    unsigned i, n;

    if (!s || !s->writable) return;
    n = ui_page_fields(&win.view, field);
    for (i = 0; i < n; ++i)
        if (ui_enabled(&win.model, s, field[i]) || (!ui_direction(field[i]) && field[i] != U_SMBUS)) {
            s->now[field[i]] = ui_default(&win.model, s, field[i]);
            /* Also for a device whose value is not the one shown. */
            if (s->differs[field[i]]) s->force[field[i]] = 1;
        }
    if (win.view.page == P_MOUSE_SIDE) {
        lstrcpyA(s->text_now[UT_BACK], ui_text_default(&win.model, UT_BACK));
        lstrcpyA(s->text_now[UT_FORWARD], ui_text_default(&win.model, UT_FORWARD));
    }
    if (win.view.page == P_MOUSE_MIDDLE) 
        lstrcpyA(s->text_now[UT_NOAUTO], ui_text_default(&win.model, UT_NOAUTO));
    rebuild();
    refill();
}

static void press(unsigned id)
{
    static const struct {
        WORD id;
        BYTE action;
    } plain[] = {
        { ID_QUICK, UA_QUICK }, { ID_REPORT, UA_REPORT }, { ID_SNAPSHOT, UA_SNAPSHOT },
        { ID_VIEWLOG, UA_VIEWLOG }, { ID_README, UA_README }, { ID_SETTINGSLIST, UA_SETTINGSLIST },
        { ID_CALIBRATE, UA_CALIBRATE }, { ID_UNCALIBRATE, UA_UNCALIBRATE }, { ID_PLAY, UA_PLAY },
        { ID_ELEVATE, UA_ELEVATE }
    };
    struct ui_store *s = store();
    unsigned i, row, d;

    switch (id) {
    case ID_OK:
        if (apply()) {
            if (win.ask) win.ask_close = 1;
            else DestroyWindow(win.w);
        }
        return;
    case ID_CANCEL:
        DestroyWindow(win.w);
        return;
    case ID_APPLY:
        if (ui_pending(&win.model) || win.bad) apply();
        return;
    case ID_DEFAULTS:
        page_defaults();
        /* Enter then saves: the way back without a pointer. */
        if (win.view.page == P_START) focus_on(ID_OK, 0);
        return;
    case ID_RESET_SENSITIVITY:
        set_value(PADSET_SENSITIVITY, UI_UNSET);
        return;
    case ID_RESET_SPEED:
        set_value(PADSET_STICKSPEED, UI_UNSET);
        return;
    case ID_OWN:
        if (s) {
            s->now[ui_list_field(&win.view, ID_LIST_FINE, (unsigned)win.view.row[0])] = UI_UNSET;
            rebuild();
            refill();
        }
        return;
    case ID_CLEAR:
        win.track.shown.trail = win.track.shown.trail_next = 0;
        redraw_live();
        return;
    case ID_ADD:
        add_name();
        return;
    case ID_REMOVE:
        remove_name();
        return;
    case ID_GOTO:
        if (!leave()) return;
        row = (unsigned)win.view.row[ID_LIST_DEVICES - ID_LIST_FINE];
        if (row < win.model.lines && win.model.line[row].device != UI_NO_STORE) {
            d = win.model.line[row].device;
            ui_show_page(d, page_of(d));
        }
        return;
    case ID_AGAIN:
        ui_refresh_devices();
        return;
    case ID_SERIAL:
        for (d = 0; d < win.model.devices; ++d)
            if (win.model.device[d].kind == UD_SCREEN && win.model.device[d].serial) {
                ui_show_page(d, P_SCREEN_PORT);
                return;
            }
        /* None yet: a screen without a port, before General. */
        if (win.model.devices < UI_DEVICES) {
            struct ui_device *new = &win.model.device[win.model.devices];

            *new = new[-1];
            --new;
            zero(new, sizeof(*new));
            new->kind = UD_SCREEN;
            new->serial = 1;
            new->needs_calibration = 1;
            new->store = UI_NO_STORE;
            for (i = 0; i < win.model.stores; ++i)
                if (win.model.store[i].kind == US_TOUCH && win.model.store[i].serial_only)
                    new->store = (BYTE)i;
            lstrcpyA(new->name, "Serial touch screen");
            ++win.model.devices;
            ui_show_page(win.model.devices - 2, P_SCREEN_PORT);
        }
        return;
    }
    for (i = 0; i < sizeof(plain) / sizeof(plain[0]); ++i)
        if (plain[i].id == id) do_action(plain[i].action);
}

/* ---- focus and keys ---- */
static int stops(const struct ui_item *i)
{
    const struct ui_store *s = store();
    unsigned k;

    if (!UI_CONTROL(i->kind) || (i->flags & UI_F_OFF)) return 0;
    if (i->kind != UI_RADIO) return 1;
    if (!s || s->now[i->id] == i->value) return 1;
    /* None of the group is chosen: its first is the stop. */
    for (k = 0; k < win.page.items; ++k)
        if (win.page.item[k].kind == UI_RADIO && win.page.item[k].id == i->id) {
            if (s->now[i->id] == win.page.item[k].value) return 0;
            if (&win.page.item[k] == i) {
                for (; k < win.page.items; ++k)
                    if (win.page.item[k].kind == UI_RADIO && win.page.item[k].id == i->id &&
                        s->now[i->id] == win.page.item[k].value) return 0;
                return 1;
            }
            return 0;
        }
    return 1;
}

static void tab(int back)
{
    int i, n = (int)win.page.items, at = back ? n : -1;

    if (win.focus != ID_TREE)
        for (i = 0; i < n; ++i)
            if (UI_CONTROL(win.page.item[i].kind) && win.page.item[i].id == win.focus &&
                (win.page.item[i].kind != UI_RADIO || win.page.item[i].value == win.focus_value)) {
                at = i;
                break;
            }
    for (at += back ? -1 : 1; at >= 0 && at < n; at += back ? -1 : 1)
        if (stops(&win.page.item[at])) {
            focus_on(win.page.item[at].id, win.page.item[at].value);
            return;
        }
    focus_on(ID_TREE, 0);
}

static void go_row(const struct row *r)
{
    unsigned page = r->topic == HEADER ? page_of(r->device) : r->topic;
    int header = r->topic == HEADER;

    if (!leave()) return;
    ui_show_page(r->device, page);
    if (header && !flat()) win.cursor = HEADER;
    tree_scroll();
    InvalidateRect(win.w, NULL, FALSE);
}

static void tree_key(WPARAM key)
{
    struct row row[64];
    int n = (int)tree_rows(row, 64), at = 0, i, by = 0;

    for (i = 0; i < n; ++i)
        if (row[i].device == win.view.device && row[i].topic == win.cursor) at = i;
    switch (key) {
    case VK_UP: by = -1; break;
    case VK_DOWN: by = 1; break;
    case VK_HOME: case VK_PRIOR: at = -1; by = 1; break;
    case VK_END: case VK_NEXT: at = n; by = -1; break;
    case VK_LEFT:
        if (flat()) return;
        if (win.cursor != HEADER) win.cursor = HEADER;
        else win.closed = 1;
        tree_scroll();
        InvalidateRect(win.w, NULL, FALSE);
        return;
    case VK_RIGHT:
        if (flat() || win.cursor != HEADER) return;
        if (win.closed) win.closed = 0;
        else win.cursor = win.view.page;
        tree_scroll();
        InvalidateRect(win.w, NULL, FALSE);
        return;
    default: return;
    }
    for (at += by; at >= 0 && at < n; at += by)
        if (row[at].topic != HEADER || !flat()) {
            go_row(&row[at]);
            return;
        }
}

static void move_choice(const struct ui_item *i, int by)
{
    int k, at = (int)(i - win.page.item);

    for (k = at + by; k >= 0 && k < (int)win.page.items; k += by)
        if (win.page.item[k].kind == UI_RADIO) {
            if (win.page.item[k].id != i->id) return;
            set_value(i->id, win.page.item[k].value);
            focus_on(i->id, win.page.item[k].value);
            return;
        }
}

static void move_combo(const struct ui_item *i, int by)
{
    DWORD value[UI_CHOICES + 1];
    const char *name[UI_CHOICES + 1];
    struct ui_store *s = store();
    int n, k;

    if (!s) return;
    n = (int)ui_choices(&win.model, s, i->id, value, name);
    for (k = 0; k < n && value[k] != s->now[i->id]; ++k) {}
    k += by;
    if (k < 0 || k >= n) return;
    if (i->id == U_LOGDRIVER) {
        ui_log_choose(&win.model, s, value[k]);
        rebuild();
        return;
    }
    set_value(i->id, value[k]);
}

static int control_key(WPARAM key)
{
    struct ui_item *i = find_item(win.focus, win.focus_value);
    struct ui_store *s = store();
    int position, steps, page;

    if (!i) return 0;
    switch (i->kind) {
    case UI_TICK:
        if (key != VK_SPACE || !s) return 0;
        ui_tick_set(&win.model, s, i->id, !ui_ticked(s, i->id));
        rebuild();
        return 1;
    case UI_BUTTON:
        if (key != VK_SPACE) return 0;
        press(i->id);
        return 1;
    case UI_RADIO:
        if (key == VK_UP || key == VK_LEFT) move_choice(i, -1);
        else if (key == VK_DOWN || key == VK_RIGHT) move_choice(i, 1);
        else if (key == VK_SPACE) set_value(i->id, i->value);
        else return 0;
        return 1;
    case UI_COMBO:
        if (key == VK_F4 || ((key == VK_DOWN || key == VK_UP) && GetKeyState(VK_MENU) < 0))
            open_drop(i);
        else if (key == VK_UP || key == VK_LEFT) move_combo(i, -1);
        else if (key == VK_DOWN || key == VK_RIGHT) move_combo(i, 1);
        else return 0;
        return 1;
    case UI_SLIDER:
        if (!s) return 0;
        steps = ui_steps(i->id, &win.model);
        page = steps / 10 > 0 ? steps / 10 : 1;
        position = ui_position(i->id, &win.model, s->now[i->id] == UI_UNSET ?
                               ui_default(&win.model, s, i->id) : s->now[i->id]);
        switch (key) {
        case VK_LEFT: case VK_UP: --position; break;
        case VK_RIGHT: case VK_DOWN: ++position; break;
        case VK_PRIOR: position -= page; break;
        case VK_NEXT: position += page; break;
        case VK_HOME: position = 0; break;
        case VK_END: position = steps; break;
        default: return 0;
        }
        slide(i->id, position);
        return 1;
    case UI_LIST:
        position = win.view.row[i->id - ID_LIST_FINE];
        page = ui_list_seen(i) - 1;
        switch (key) {
        case VK_UP: --position; break;
        case VK_DOWN: ++position; break;
        case VK_PRIOR: position -= page; break;
        case VK_NEXT: position += page; break;
        case VK_HOME: position = 0; break;
        case VK_END: position = 10000; break;
        default: return 0;
        }
        choose_row(i, position);
        return 1;
    }
    return 0;
}

static int drop_key(WPARAM key)
{
    switch (key) {
    case VK_UP: case VK_LEFT: drop_move(-1); break;
    case VK_DOWN: case VK_RIGHT: drop_move(1); break;
    case VK_PRIOR: drop_move(-DROP_MOST); break;
    case VK_NEXT: drop_move(DROP_MOST); break;
    case VK_HOME: drop_move(-1000); break;
    case VK_END: drop_move(1000); break;
    case VK_RETURN: case VK_F4: case VK_SPACE: close_drop(1); break;
    case VK_ESCAPE: close_drop(0); break;
    case VK_TAB: close_drop(1); return 0;
    default: return 0;
    }
    return 1;
}

static void key_down(WPARAM key)
{
    struct ui_item *i;

    if (win.drop && drop_key(key)) return;
    switch (key) {
    case VK_TAB:
        tab(GetKeyState(VK_SHIFT) < 0);
        return;
    case VK_ESCAPE:
        press(ID_CANCEL);
        return;
    case VK_RETURN:
        i = find_item(win.focus, win.focus_value);
        if (i && i->kind == UI_EDIT) {
            /* The value is taken as it is typed. */
            if (i->id == ID_NAME) press(ID_ADD);
            return;
        }
        press(i && i->kind == UI_BUTTON ? i->id : ID_OK);
        return;
    case 'S':
        if (GetKeyState(VK_CONTROL) < 0) do_action(UA_REPORT);
        return;
    }
    if (win.focus == ID_TREE) tree_key(key);
    else control_key(key);
}

static int letter_of(const char *text)
{
    for (; text && *text; ++text)
        if (*text == '&' && text[1]) {
            char c = text[1];

            return c >= 'a' && c <= 'z' ? c - 32 : c;
        }
    return 0;
}

static int alt(WPARAM c)
{
    unsigned n, k;
    struct ui_item *i;

    if (c >= 'a' && c <= 'z') c -= 32;
    for (n = 0; n < win.page.items; ++n) {
        i = &win.page.item[n];
        if (letter_of(i->kind == UI_SLIDER || i->kind == UI_GROUP ? NULL : i->text) != (int)c) continue;
        /* A label's letter is that of the control after it. */
        for (k = n; k < win.page.items && !UI_CONTROL(win.page.item[k].kind); ++k) {}
        if (k == win.page.items) return 0;
        i = &win.page.item[k];
        if (i->flags & UI_F_OFF) return 1;
        if (k != n && i->kind == UI_RADIO) {
            while (k + 1 < win.page.items && !stops(&win.page.item[k])) ++k;
            i = &win.page.item[k];
        }
        focus_on(i->id, i->value);
        if (k == n && i->kind == UI_TICK) control_key(VK_SPACE);
        else if (k == n && i->kind == UI_RADIO) {
            DWORD value = i->value;

            set_value(i->id, value);
        } else if (k == n && i->kind == UI_BUTTON) {
            press(i->id);
        }
        return 1;
    }
    return 0;
}

/* ---- the mouse ---- */
static struct ui_item *item_at(int x, int y)
{
    unsigned n;
    struct ui_item *i;

    /* What is drawn last lies on top. */
    for (n = win.page.items; n-- > 0; ) {
        i = &win.page.item[n];
        if ((UI_CONTROL(i->kind) || i->kind == UI_TRY || i->kind == UI_LIVE) && x >= i->x &&
            x < i->x + i->w && y >= i->y && y < i->y + i->h) return i;
    }
    return NULL;
}

static void click_list(struct ui_item *i, int x, int y)
{
    unsigned n = i->id - ID_LIST_FINE;
    int rows = (int)ui_list_rows(&win.view, i->id), seen = ui_list_seen(i);
    int top = i->y + ui_list_heads(i->id), bottom = i->y + i->h;

    if (rows > seen && x >= i->x + i->w - 18) {
        if (y < top + 18) --win.view.top[n];
        else if (y >= bottom - 18) ++win.view.top[n];
        else win.view.top[n] += y < (top + bottom) / 2 ? -seen : seen;
        if (win.view.top[n] > rows - seen) win.view.top[n] = rows - seen;
        if (win.view.top[n] < 0) win.view.top[n] = 0;
        InvalidateRect(win.w, NULL, FALSE);
        return;
    }
    y = (y - top - 3) / UI_ROW;
    if (y >= 0 && y < seen && win.view.top[n] + y < rows) choose_row(i, win.view.top[n] + y);
}

static void mouse_down(int x, int y)
{
    struct ui_item *i;
    struct row row[64];
    unsigned n;
    int k;

    SetFocus(win.w);
    if (x >= TREE_X && x < TREE_X + TREE_W && y >= TREE_Y && y < TREE_Y + TREE_H) {
        n = tree_rows(row, 64);
        k = (y - TREE_Y - 4) / TREE_ROW;
        if (n > TREE_SEEN && x >= TREE_X + TREE_W - 18) {
            win.tree_top += y < TREE_Y + 18 ? -1 : y >= TREE_Y + TREE_H - 18 ? 1 :
                            y < TREE_Y + TREE_H / 2 ? -TREE_SEEN : TREE_SEEN;
            if (win.tree_top > (int)n - TREE_SEEN) win.tree_top = (int)n - TREE_SEEN;
            if (win.tree_top < 0) win.tree_top = 0;
            InvalidateRect(win.w, NULL, FALSE);
            return;
        }
        k += win.tree_top;
        if (k < 0 || k >= (int)n || (row[k].topic == HEADER && flat())) return;
        if (row[k].topic == HEADER && row[k].device == win.view.device && x < TREE_X + 18) {
            win.closed = !win.closed;
            win.cursor = HEADER;
            InvalidateRect(win.w, NULL, FALSE);
        } else {
            go_row(&row[k]);
        }
        return;
    }
    i = item_at(x, y);
    if (!i || (i->flags & UI_F_OFF)) return;
    if (i->kind == UI_LIVE) {
        if (i->value == LV_ALIGN) {
            win.view.align_x = x - i->x;
            win.view.align_y = y - i->y;
            win.view.aligned = win.view.align_x < 252 && win.view.align_y < 74;
            redraw_live();
        }
        return;
    }
    if (!UI_CONTROL(i->kind)) return;
    {
        WORD id = i->id;
        DWORD value = i->value;

        focus_on(id, value);
        i = find_item(id, value);
    }
    if (!i) return;
    switch (i->kind) {
    case UI_TICK: control_key(VK_SPACE); break;
    case UI_RADIO: set_value(i->id, i->value); break;
    case UI_COMBO: open_drop(i); break;
    case UI_LIST: click_list(i, x, y); break;
    case UI_BUTTON:
        win.down = i->id;
        SetCapture(win.w);
        InvalidateRect(win.w, NULL, FALSE);
        break;
    case UI_SLIDER:
        win.drag = i->id;
        SetCapture(win.w);
        slide(i->id, ui_slide(i->x, i->w, x, ui_steps(i->id, &win.model)));
        break;
    }
}

static void mouse_move(int x, int y)
{
    struct ui_item *i;
    int k;

    if (win.drag != ID_TREE) {
        i = find_item(win.drag, 0);
        if (i && i->kind == UI_SLIDER) slide(i->id, ui_slide(i->x, i->w, x, ui_steps(i->id, &win.model)));
        return;
    }
    i = item_at(x, y);
    k = 0;
    if (i && i->kind == UI_TRY && i->value == TRY_TARGETS && x >= i->x + 12)
        k = (x - i->x - 12) % 46 < 12 ? (x - i->x - 12) / 46 + 1 : 0;
    else if (!i || i->kind != UI_TRY || i->value != TRY_TARGETS) return;
    if (k > 4) k = 0;
    if (k != win.view.tried) {
        RECT r;

        win.view.tried = k;
        item_rect(i, &r);
        InvalidateRect(win.w, &r, FALSE);
    }
}

static void mouse_up(int x, int y)
{
    unsigned id = win.down;
    struct ui_item *i;

    win.drag = ID_TREE;
    win.down = 0;
    if (GetCapture() == win.w) ReleaseCapture();
    if (!id) return;
    InvalidateRect(win.w, NULL, FALSE);
    i = item_at(x, y);
    if (i && i->kind == UI_BUTTON && i->id == id) press(id);
}

/* ---- the window ---- */
static void typed(HWND edit)
{
    char text[UI_TEXT_SIZE];
    struct ui_store *s = store();
    unsigned k;
    DWORD value;

    if (win.filling || !s) return;
    for (k = 0; k < EDITS && win.edit[k] != edit; ++k) {}
    if (k == EDITS || win.edit_id[k] == ID_NAME) return;
    text[0] = 0;
    GetWindowTextA(edit, text, sizeof(text));
    if (win.edit_id[k] >= UI_FAULT_TEXT) {
        lstrcpyA(s->text_now[win.edit_id[k] - UI_FAULT_TEXT], text);
    } else if (ui_parse(s, win.edit_id[k], text, &value)) {
        s->now[win.edit_id[k]] = value;
        if (win.bad == win.edit_id[k]) win.bad = 0;
    } else {
        win.bad = win.edit_id[k];
    }
    rebuild();
}

static void scroll_to(int *at, int whole, int bar, WPARAM wp)
{
    RECT c;
    int seen, to = *at;

    GetClientRect(win.w, &c);
    seen = bar == SB_HORZ ? c.right : c.bottom;
    switch (LOWORD(wp)) {
    case SB_LINEUP: to -= 16; break;
    case SB_LINEDOWN: to += 16; break;
    case SB_PAGEUP: to -= seen / 2; break;
    case SB_PAGEDOWN: to += seen / 2; break;
    case SB_THUMBPOSITION: case SB_THUMBTRACK: to = (short)HIWORD(wp); break;
    }
    if (to > whole - seen) to = whole - seen;
    if (to < 0) to = 0;
    if (to == *at) return;
    *at = to;
    SetScrollPos(win.w, bar, to, TRUE);
    children();
    InvalidateRect(win.w, NULL, FALSE);
}

static LRESULT CALLBACK main_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    int x = ui_unpx((short)LOWORD(lp) + win.dx), y = ui_unpx((short)HIWORD(lp) + win.dy);
    struct ui_item *i;
    unsigned k;

    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint(w);
        return 0;
    case WM_SYSCOLORCHANGE:
        InvalidateRect(w, NULL, FALSE);
        return 0;
    case WM_CTLCOLOREDIT:
        break;
    case WM_ACTIVATE:
        win.front = LOWORD(wp) != WA_INACTIVE;
        if (!win.front && win.drop) close_drop(0);
        live_timer();
        break;
    case WM_SIZE:
        live_timer();
        return 0;
    case WM_SETFOCUS:
        for (k = 0; k < EDITS; ++k)
            if (win.edit[k] && win.edit_id[k] == win.focus) SetFocus(win.edit[k]);
        return 0;
    case WM_TIMER:
        if (wp == TIMER_LIVE) {
            take_live();
            ask_live();
        }
        return 0;
    case WM_LIVE:
        take_live();
        return 0;
    case WM_BEGIN:
        if (win.start.say) say(win.start.say, MB_ICONINFORMATION);
        if (win.start.action != UA_NONE) do_action(win.start.action);
        return 0;
    case WM_KEYDOWN:
        key_down(wp);
        return 0;
    case WM_SYSKEYDOWN:
        if (win.drop && (wp == VK_DOWN || wp == VK_UP)) {
            close_drop(1);
            return 0;
        }
        if ((wp == VK_DOWN || wp == VK_UP) && (i = find_item(win.focus, 0)) != NULL &&
            i->kind == UI_COMBO) {
            open_drop(i);
            return 0;
        }
        break;
    case WM_SYSCHAR:
        if (alt(wp)) return 0;
        break;
    case WM_LBUTTONDOWN:
        mouse_down(x, y);
        return 0;
    case WM_LBUTTONDBLCLK:
        i = item_at(x, y);
        if (i && i->kind == UI_TRY && i->value == TRY_DOUBLE) {
            win.view.tried = !win.view.tried;
            rebuild();
        } else if (i && i->kind == UI_LIST && i->id == ID_LIST_DEVICES) {
            press(ID_GOTO);
        } else {
            mouse_down(x, y);
        }
        return 0;
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
        if (win.drag != ID_TREE || win.down) {
            win.drag = ID_TREE;
            win.down = 0;
            InvalidateRect(w, NULL, FALSE);
        }
        break;
    case WM_MOUSEMOVE:
        mouse_move(x, y);
        return 0;
    case WM_LBUTTONUP:
        mouse_up(x, y);
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE) typed((HWND)lp);
        return 0;
    case WM_HSCROLL:
        if (!lp) scroll_to(&win.dx, win.width, SB_HORZ, wp);
        return 0;
    case WM_VSCROLL:
        if (!lp) scroll_to(&win.dy, win.height, SB_VERT, wp);
        return 0;
    case WM_CLOSE:
        if (win.in_action) return 0;
        break;
    case WM_QUERYENDSESSION:
        /* Nobody can answer the question any more. */
        if (win.ask) ask_end(0);
        return 1;
    case WM_DESTROY:
        win.quit = 1;
        if (win.wake) SetEvent(win.wake);
        if (win.thread) {
            /* A slow driver is not waited for: what the thread uses is static,
             * and the program ends now. */
            if (WaitForSingleObject(win.thread, 200) == WAIT_OBJECT_0) {
                CloseHandle(win.thread);
                CloseHandle(win.wake);
                win.thread = win.wake = NULL;
            }
        } else if (win.wake) {
            CloseHandle(win.wake);
            win.wake = NULL;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

/* The demo's: another screen than the one that is here. */
int ui_other_dpi;
RECT ui_other_area;

static void work_area(RECT *area)
{
    if (ui_other_area.right) {
        *area = ui_other_area;
        return;
    }
    /* NT 3.1 has none to ask for: the screen is it. */
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, area, 0)) {
        area->left = area->top = 0;
        area->right = GetSystemMetrics(SM_CXSCREEN);
        area->bottom = GetSystemMetrics(SM_CYSCREEN);
    }
}

static int register_all(void)
{
    WNDCLASSA c;

    zero(&c, sizeof(c));
    c.hInstance = win.start.instance;
    c.hCursor = LoadCursorA(NULL, IDC_ARROW);
    c.hIcon = LoadIconA(win.start.instance, MAKEINTRESOURCEA(1));
    if (!c.hIcon) c.hIcon = LoadIconA(NULL, IDI_APPLICATION);
    c.style = CS_DBLCLKS;
    c.lpszClassName = main_class;
    c.lpfnWndProc = main_proc;
    if (!RegisterClassA(&c)) return 0;
    c.style = 0;
    c.lpszClassName = drop_class;
    c.lpfnWndProc = drop_proc;
    if (!RegisterClassA(&c)) return 0;
    c.lpszClassName = ask_class;
    c.lpfnWndProc = ask_proc;
    return RegisterClassA(&c) != 0;
}

static void drop_fonts(void)
{
    if (win.font) DeleteObject(win.font);
    if (win.bold) DeleteObject(win.bold);
    win.font = win.bold = NULL;
}

HWND ui_open(const struct ui_start *start)
{
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r, area;
    HDC dc;
    unsigned d, k, wanted;
    int width, height, across, down;

    zero(&win, sizeof(win));
    win.drag = ID_TREE;
    win.start = *start;
    win.env = start->env;
    win.view.model = &win.model;
    win.view.version = start->version;
    win.view.windows = start->windows;
    win.view.folder = start->folder;
    win.view.files = start->files;
    win.view.file = start->file;
    if (!register_all()) return NULL;
    win.env->find(win.env->context, &win.model);
    if (start->found && start->found()) win.start.say = start->found();
    for (k = 0; k < UD_KINDS; ++k)
        win.last[k] = (BYTE)(start->recall ? start->recall(k) : P_NONE);

    work_area(&area);
    dc = GetDC(NULL);
    ui_dpi = ui_other_dpi ? ui_other_dpi : dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (ui_dpi < 96) ui_dpi = 96;
    for (;;) {
        win.width = ui_px(UI_WIDTH);
        win.height = ui_px(UI_HEIGHT);
        r.left = r.top = 0;
        r.right = win.width;
        r.bottom = win.height;
        AdjustWindowRect(&r, style, FALSE);
        width = r.right - r.left;
        height = r.bottom - r.top;
        if (ui_dpi == 96 || (width <= area.right - area.left && height <= area.bottom - area.top))
            break;
        ui_dpi = 96;
    }
    k = ui_fonts(dc, ui_dpi, &win.font, &win.bold);
    if (dc) ReleaseDC(NULL, dc);
    if (!k) {
        drop_fonts();
        return NULL;
    }
    /* A bar takes room from the other side, which may then need one too. */
    across = area.right - area.left;
    down = area.bottom - area.top;
    if (width > across) style |= WS_HSCROLL;
    if (height + (style & WS_HSCROLL ? GetSystemMetrics(SM_CYHSCROLL) : 0) > down)
        style |= WS_VSCROLL;
    if (width + (style & WS_VSCROLL ? GetSystemMetrics(SM_CXVSCROLL) : 0) > across)
        style |= WS_HSCROLL;
    if (style & WS_VSCROLL) width += GetSystemMetrics(SM_CXVSCROLL);
    if (style & WS_HSCROLL) height += GetSystemMetrics(SM_CYHSCROLL);
    if (height > down) style |= WS_VSCROLL;
    if (width > across) width = across;
    if (height > down) height = down;
    win.w = CreateWindowExA(0, main_class, start->title, style,
                            area.left + (area.right - area.left - width) / 2,
                            area.top + (area.bottom - area.top - height) / 2, width, height, NULL,
                            NULL, start->instance, NULL);
    if (!win.w) {
        drop_fonts();
        return NULL;
    }
    GetClientRect(win.w, &r);
    if (style & WS_HSCROLL) SetScrollRange(win.w, SB_HORZ, 0, win.width - r.right, FALSE);
    if (style & WS_VSCROLL) SetScrollRange(win.w, SB_VERT, 0, win.height - r.bottom, FALSE);

    d = win.model.devices - 1;
    wanted = P_NONE;
    if (start->kind < UD_KINDS) {
        for (k = 0; k < win.model.devices; ++k)
            if (win.model.device[k].kind == start->kind &&
                (start->place == 0xff || win.model.device[k].store == UI_NO_STORE ||
                 win.model.store[win.model.device[k].store].place == start->place)) break;
        if (k == win.model.devices)
            for (k = 0; k < win.model.devices && win.model.device[k].kind != start->kind; ++k) {}
        if (k < win.model.devices) {
            d = k;
            wanted = start->page;
        } else if (start->missing) {
            /* The person asked for a device: say why its page is not there. */
            win.start.say = start->missing;
        }
    } else {
        d = 0;
    }
    ui_show_page(d, wanted != P_NONE && known(d, wanted) ? wanted : page_of(d));
    if (start->hidden) return win.w;
    ShowWindow(win.w, SW_SHOWNORMAL);
    SetFocus(win.w);
    if (win.start.say || start->action != UA_NONE) PostMessageA(win.w, WM_BEGIN, 0, 0);
    return win.w;
}

HWND ui_dialog;

int ui_run(void)
{
    MSG msg;

    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (ui_dialog && (msg.hwnd == ui_dialog || IsChild(ui_dialog, msg.hwnd)) &&
            IsDialogMessageA(ui_dialog, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    drop_fonts();
    return (int)msg.wParam;
}
