/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The pages of the Setup window, put together from the engine's codes, and
 * their drawing. All sentences are Draft. */
#include "wizpage.h"
#include "wizbrowse.h"

#define LX 168
#define RE 584
#define WIDE (RE - LX)

static const char *const steps_first[] = { "Start", "Devices", "Folder", "Check", "Install", "Finish" };
static const char *const steps_change[] = { "Start", "Devices", "Check", "Change", "Finish" };
static const char *const steps_update[] = { "Start", "Check", "Update", "Finish" };
static const char *const steps_repair[] = { "Start", "Check", "Repair", "Finish" };
static const char *const steps_remove[] = { "Start", "Check", "Remove", "Finish" };
static const char *const steps_removal[] = { "Check", "Remove", "Finish" };
static const char *const steps_undo[] = { "Start", "Undo", "Finish" };
static const char *const steps_finish[] = { "Start", "Install", "Finish" };
static const char *const steps_back[] = { "Check", "Change", "Finish" };
static const char *const steps_stop[] = { "Start" };

enum { AT_START, AT_DEVICES, AT_FOLDER, AT_CHECK, AT_WORK, AT_FINISH };

/* ---- text without an underlined letter ---- */
static int width_of(const struct ui_paint *p, const char *text, int n, int bold)
{
    HGDIOBJ old = SelectObject(p->dc, bold ? p->bold : p->font);
    SIZE size;

    if (!GetTextExtentPointA(p->dc, text, n, &size)) size.cx = 7 * n;
    SelectObject(p->dc, old);
    return size.cx;
}

static int one_width(const struct ui_paint *p, const char *text, int bold)
{
    return ui_unpx(width_of(p, text, lstrlenA(text), bold));
}

static void put(const struct ui_paint *p, int x, int y, const char *text, int n, COLORREF color,
                int bold, int room)
{
    HGDIOBJ old;

    if (p->seen) {
        char out[400];
        int i;

        for (i = 0; i < n && i < 399; ++i) out[i] = text[i];
        out[i] = 0;
        p->seen(p->context, out, ui_px(x), ui_px(y), width_of(p, text, n, bold), ui_px(UI_LINE),
                room ? ui_px(room) : 0);
    }
    while (room && n > 1 && width_of(p, text, n, bold) > ui_px(room)) --n;
    old = SelectObject(p->dc, bold ? p->bold : p->font);
    SetBkMode(p->dc, TRANSPARENT);
    SetTextColor(p->dc, color);
    TextOutA(p->dc, ui_px(x), ui_px(y), text, n);
    SelectObject(p->dc, old);
}

int wz_name_width(const struct ui_paint *p, const char *text)
{
    return one_width(p, text, 0);
}

void wz_draw_name(const struct ui_paint *p, int x, int y, const char *text, int chosen, int room)
{
    put(p, x, y, text, lstrlenA(text), ui_sys(chosen ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT), 0, room);
}

/* Wrapped at blanks; a word too long for a line, such as a path, is cut where
 * the line ends. The height; with draw 0 only that. */
static int flow(const struct ui_paint *p, int x, int y, int w, const char *text, COLORREF color,
                int bold, int draw)
{
    int top = y, n, fits, room = ui_px(w);

    while (*text) {
        for (n = fits = 0; ; ++n) {
            if (text[n] && text[n] != ' ' && text[n] != '\n') continue;
            /* Setup's own lines end in CR LF: the CR has no width and is not drawn. */
            if (width_of(p, text, n - (n && text[n - 1] == '\r'), bold) > room) break;
            fits = n;
            if (!text[n] || text[n] == '\n') break;
        }
        if (!fits && text[0] != '\n' && text[0] != ' ')
            for (fits = 1; text[fits] && text[fits] != ' ' && text[fits] != '\n' &&
                 width_of(p, text, fits + 1, bold) <= room; ++fits) {}
        n = fits - (fits && text[fits - 1] == '\r');
        if (draw && n) put(p, x, y, text, n, color, bold, w);
        y += UI_LINE;
        text += fits;
        if (*text == ' ' || *text == '\n') ++text;
    }
    return y - top;
}

/* ---- putting a page together ---- */
static void clear(struct wz_page *g)
{
    const struct ui_paint *p = g->p;
    BYTE *b = (BYTE *)g;
    unsigned i;

    /* The pool needs none. */
    for (i = 0; i < (unsigned)((BYTE *)g->pool - (BYTE *)g); ++i) b[i] = 0;
    g->p = p;
}

static void add(struct wz_page *g, int type, int id, int x, int y, int w, int h, const char *text,
                int flags)
{
    struct wz_item *i;

    if (g->items == WZ_ITEMS) {
        g->overflow = 1;
        return;
    }
    i = &g->item[g->items++];
    i->type = (BYTE)type;
    i->flags = (BYTE)flags;
    i->id = (WORD)id;
    i->x = (short)x;
    i->y = (short)y;
    i->w = (short)w;
    i->h = (short)h;
    i->text = text;
}

/* Where the next thing goes. */
static int para(struct wz_page *g, int type, int x, int y, int w, const char *text)
{
    int h = flow(g->p, x, y, w, text, 0, type == WZ_BOLD, 0);

    add(g, type, 0, x, y, w, h, text, 0);
    return y + h;
}

static void group(struct wz_page *g, int y, int h, const char *text)
{
    add(g, WZ_GROUP, 0, LX, y, WIDE, h, text, 0);
}

static void tick(struct wz_page *g, int id, int x, int y, int w, const char *text, int on)
{
    add(g, WZ_TICK, id, x, y, w, 14, text, on ? WZF_ON : 0);
}

static void radio(struct wz_page *g, int id, int x, int y, int w, const char *text, int on)
{
    add(g, WZ_RADIO, id, x, y, w, 14, text, on ? WZF_ON : 0);
}

static void button(struct wz_page *g, int id, int x, int y, int w, const char *text, int flags)
{
    add(g, WZ_BUTTON, id, x, y, w, 23, text, flags);
}

static void line(struct wz_page *g, char kind, const char *text)
{
    if (g->lines == WZ_LINES) {
        g->overflow = 1;
        return;
    }
    g->line[g->lines].kind = kind;
    g->line[g->lines++].text = text;
}

static void page(struct wz_page *g, const char *const *steps, unsigned count, unsigned at,
                 const char *title, int art)
{
    clear(g);
    g->steps = steps;
    g->step_count = count;
    g->step = at;
    g->title = title;
    g->art = art;
    g->art_x = 51;
    g->art_y = 260;
}

#define STEPS(list) list, sizeof(list) / sizeof(list[0])

/* The steps of a task, and which of them this is. */
static void page_of(struct wz_page *g, int task, int at, int from_start, const char *title, int art)
{
    static const BYTE at_change[] = { 0, 1, 1, 2, 3, 4 }, at_short[] = { 0, 1, 1, 1, 2, 3 };
    static const BYTE at_removal[] = { 0, 0, 0, 0, 1, 2 };

    switch (task) {
    case WT_CHANGE: page(g, STEPS(steps_change), at_change[at], title, art); break;
    case WT_UPDATE: page(g, STEPS(steps_update), at_short[at], title, art); break;
    case WT_REPAIR: page(g, STEPS(steps_repair), at_short[at], title, art); break;
    case WT_REMOVE:
        if (from_start) page(g, STEPS(steps_remove), at_short[at], title, art);
        else page(g, STEPS(steps_removal), at_removal[at], title, art);
        break;
    case WT_UNDO: page(g, STEPS(steps_undo), at_removal[at], title, art); break;
    case WT_FINISH: page(g, STEPS(steps_finish), at_removal[at], title, art); break;
    case WT_GIVE_BACK: page(g, STEPS(steps_back), at_removal[at], title, art); break;
    default: page(g, STEPS(steps_first), at, title, art); break;
    }
}

static void buttons(struct wz_page *g, int back, const char *next, int next_flags,
                    const char *cancel, int cancel_flags)
{
    if (back) button(g, ID_BACK, 352, 350, 75, "< &Back", 0);
    if (next) button(g, ID_NEXT, 427, 350, 75, next, next_flags);
    if (cancel) button(g, ID_CANCEL, 508, 350, 75, cancel, cancel_flags);
}

static const char *number(struct wz_page *g, unsigned long n)
{
    char text[16];

    wsprintfA(text, "%lu", n);
    return wz_say(g, "%s", text, NULL);
}

/* "Touch screen, serial, on COM2" and the like. */
static const char *thing(struct wz_page *g, const struct wiz_item *i)
{
    const char *s;

    switch (i->thing) {
    case WH_DEVICE:
        s = wz_device_name(i->kind);
        if (i->twin) s = wz_say(g, "%s (%s)", s, number(g, i->twin));
        if (i->kind == WK_SERIAL && i->text[0]) s = wz_say(g, "%s, on %s", s, i->text);
        return s;
    case WH_PROGRAMS: return wz_programs();
    case WH_FOLDER: return wz_say(g, "Folder:  %s", i->text, NULL);
    case WH_JOYSTICK: return "also: Windows' own joystick driver, and a joystick for the pad";
    case WH_HOST: return "Let it start the USB drivers, before the keyboard and mouse drivers of Windows";
    case WH_SETTINGS: return "Your settings and the calibration";
    }
    return wz_say(g, "%s", i->text, NULL);
}

static char mark_of(const struct wiz_item *i, char mark)
{
    return i->thing == WH_FOLDER || i->thing == WH_SETTINGS ? 't' : i->thing == WH_JOYSTICK ? 'i' : mark;
}

/* ---- Start ---- */
static void choice(struct wz_page *g, struct wz_view *v, const struct wiz_state *s, int task,
                   const char *name, const char *what, int *y)
{
    unsigned n = v->task_count;

    if (n >= sizeof(v->task)) return;
    v->task[v->task_count++] = (BYTE)task;
    radio(g, ID_TASK + n, LX, *y, WIDE - 20, name, s->task == task);
    if (s->task == task) g->focus = (WORD)(ID_TASK + n);
    *y = para(g, WZ_TEXT, LX + 18, *y + 15, 390, what) + 9;
}

/* The devices in at most so many lines. */
static const char *joined(struct wz_page *g, const struct wiz_state *s, int what, const char *head, int lines)
{
    const char *all = head, *more;
    unsigned i, n = 0;

    for (i = 0; i < s->items; ++i) {
        if (s->item[i].what != what || s->item[i].thing != WH_DEVICE) continue;
        more = wz_say(g, n++ ? "%s;  %s" : "%s%s", all, thing(g, &s->item[i]));
        if (n > 1 && flow(g->p, 0, 0, 340, more, 0, 0, 0) > lines * UI_LINE) return wz_say(g, "%s;  and more", all, NULL);
        all = more;
    }
    return n ? all : NULL;
}

static const char intro[] = "Setup installs drivers for touch pads, pointing sticks, touch screens, pens, mice, keyboards and game pads, and a window to set them.";

static void start_first(struct wz_page *g, const struct wiz_state *s)
{
    static const char *const next[4][2] = {
        { "Devices", "You see what Setup found and tick what you want." },
        { "Folder", "You choose where the programs go." },
        { "Check", "You see what will be done. Nothing is changed before that." },
        { "Install", "Setup does it. Most PCs must be restarted afterwards." }
    };
    int i, y;

    page_of(g, WT_INSTALL, AT_START, 1, "Welcome", s->newer_windows ? WZ_ART_WARN : WZ_ART_START);
    para(g, WZ_TEXT, LX, 34, 410, intro);
    if (s->newer_windows) {
        group(g, 80, 96, "This Windows is newer than Windows 7");
        y = para(g, WZ_TEXT, LX + 10, 99, 396, "RDC WinHID is not tested much on this version of Windows. If a device stops working, remove RDC WinHID. Touch screens and I2C and SMBus devices stay with Windows' own drivers here.");
        para(g, WZ_TEXT, LX + 10, y + 5, 396, s->windows);
    } else {
        para(g, WZ_BOLD, LX, 76, WIDE, "What happens next");
        for (i = 0; i < 4; ++i) {
            para(g, WZ_TEXT, LX + 10, 96 + 18 * i, 58, next[i][0]);
            para(g, WZ_TEXT, LX + 70, 96 + 18 * i, 344, next[i][1]);
        }
        group(g, 180, 74, "This PC");
        para(g, WZ_TEXT, LX + 10, 199, 396, s->windows);
        para(g, WZ_TEXT, LX + 10, 215, 396, "RDC WinHID is not installed");
        para(g, WZ_TEXT, LX + 10, 231, 396, s->found == 1 ? "Setup found 1 device it can serve" :
             wz_say(g, "Setup found %s devices it can serve", number(g, s->found), NULL));
        para(g, WZ_TEXT, LX, 276, 410, "You can take everything out again: the drivers you have now come back.");
    }
    buttons(g, 0, "&Next >", WZF_DEFAULT, "Cancel", 0);
}

static void start_cut(struct wz_page *g, struct wz_view *v, const struct wiz_state *s)
{
    int undo = s->was == WW_CUT_UNDO, removal = s->was == WW_CUT_REMOVE, y = 170;
    unsigned i;

    page_of(g, undo ? WT_UNDO : s->task, AT_START, 1, undo ? "Setup must finish taking changes back" :
            removal ? "A removal was cut off last time" : "Setup was cut off last time", WZ_ART_WARN);
    para(g, WZ_TEXT, LX, 34, 410, undo ?
         "An earlier run failed, and Setup was taking its changes back when it was cut off. This must be finished first." :
         removal ? "RDC WinHID was being removed when that run stopped, for example because the power failed." :
         s->was == WW_CUT_UPDATE ? "An update did not end, for example because the power failed. So the installation is not complete." :
         "An earlier run did not end, for example because the power failed. So the installation is not complete.");
    line(g, 'h', undo ? "These get their earlier driver back" : removal ? "Still to be removed" :
         s->was == WW_CUT_UPDATE ? "That run was updating" : "That run was installing");
    for (i = 0; i < s->items; ++i)
        if (s->item[i].what == 2) line(g, 't', thing(g, &s->item[i]));
    add(g, WZ_DOC, ID_DOC, LX, 70, WIDE, 84, NULL, 0);
    if (s->go_on[0]) {
        y = para(g, WZ_BOLD, LX, y, 410, "What you can do") + 5;
        y = para(g, WZ_TEXT, LX, y, 410, "Only the Setup that began this can finish it. Close this window and run:") + 3;
        para(g, WZ_TEXT, LX + 18, y, 392, s->go_on);
        buttons(g, 0, NULL, 0, "&Close", WZF_DEFAULT);
        return;
    }
    if (undo) {
        y = para(g, WZ_TEXT, LX, y, 410, "After that you can run Setup again.") + 9;
        para(g, WZ_TEXT, LX, y, 410, "Windows must be restarted afterwards.");
        v->task[v->task_count++] = WT_UNDO;
        buttons(g, 0, "&Undo", WZF_DEFAULT, "Cancel", 0);
        return;
    }
    if (removal) {
        choice(g, v, s, WT_REMOVE, "&Finish the removal", "Setup removes what is left.", &y);
        choice(g, v, s, WT_CHANGE, "&Install RDC WinHID again", "You choose the devices on the next page.", &y);
    } else {
        choice(g, v, s, WT_FINISH, "&Finish it", "Setup does what is left.", &y);
        if (s->was == WW_CUT_INSTALL && !s->no_undo)
            choice(g, v, s, WT_UNDO, "&Undo it", "Setup takes back what that run did. The drivers you had before come back.", &y);
        para(g, WZ_TEXT, LX, y + 10, 410, "You can change the devices after that.");
    }
    buttons(g, 0, "&Next >", WZF_DEFAULT, "Cancel", 0);
}

void wz_build_start(struct wz_page *g, struct wz_view *v, const struct wiz_state *s)
{
    const char *text;
    int y;

    v->task_count = 0;
    if (s->was == WW_NOTHING) {
        v->task[v->task_count++] = WT_INSTALL;
        start_first(g, s);
        return;
    }
    if (s->was >= WW_CUT_INSTALL && s->was <= WW_CUT_UPDATE) {
        start_cut(g, v, s);
        return;
    }
    page_of(g, s->task, AT_START, 1, s->was == WW_OLDER ? "An older version is installed" :
            "RDC WinHID is installed", WZ_ART_START);
    group(g, 30, 86, "Installed now");
    y = para(g, WZ_TEXT, LX + 10, 48, 396, wz_say(g, "RDC WinHID %s in %s", s->version, s->folder)) + 2;
    text = joined(g, s, 0, "For:  ", 2);
    if (text) y = para(g, WZ_TEXT, LX + 10, y, 396, text) + 2;
    if (s->was == WW_OLDER)
        para(g, WZ_TEXT, LX + 10, y, 396, wz_say(g, "This package:  RDC WinHID %s", s->package, NULL));
    else if ((text = joined(g, s, 1, "New on this PC:  ", 1)) != NULL)
        para(g, WZ_TEXT, LX + 10, y, 396, text);
    para(g, WZ_BOLD, LX, 126, WIDE, "What do you want to do?");
    y = 146;
    if (s->was == WW_OLDER)
        choice(g, v, s, WT_UPDATE, wz_say(g, "&Update to version %s", s->package, NULL),
               "The devices, the folder and your settings stay as they are.", &y);
    if (s->was != WW_ONLY_REMOVE)
        choice(g, v, s, WT_CHANGE, s->only_add ? "&Add devices" : "&Add or remove devices",
               s->was == WW_OLDER ? "The update is done too." :
               s->only_add ? "Install drivers for more devices. The others stay as they are." :
               "Install a new device, or take one out. The others stay as they are.", &y);
    if (s->was == WW_SAME && !s->no_repair)
        choice(g, v, s, WT_REPAIR, "&Repair", "Put all files and drivers of RDC WinHID in place again. Your settings stay.", &y);
    choice(g, v, s, WT_REMOVE, "Re&move everything", "Take RDC WinHID out of this PC. The drivers you had before come back.", &y);
    if (s->was == WW_ONLY_REMOVE)
        para(g, WZ_TEXT, LX, y + 10, 410, "To add devices or to repair, run SETUP.EXE of the package.");
    buttons(g, 0, "&Next >", WZF_DEFAULT, "Cancel", 0);
}

void wz_build_search(struct wz_page *g, const struct wz_view *v)
{
    page_of(g, WT_INSTALL, AT_START, 1, "Setup looks for your devices", WZ_ART_START);
    para(g, WZ_TEXT, LX, 34, 410, "This takes a moment.");
    add(g, WZ_BAR, 0, LX, 58, WIDE, 18, NULL, 0);
    if (v->asks) {
        group(g, 96, 66, "Windows is still installing a device");
        para(g, WZ_TEXT, LX + 10, 115, 396, "If the Add New Hardware Wizard or New Hardware Found is open, finish it there. If it is behind this window, press Alt+Tab. Setup waits and goes on by itself.");
    }
    buttons(g, 0, "&Next >", WZF_DEFAULT | WZF_OFF, "Cancel", WZF_OFF);
    g->closed = 1;
}

/* ---- Devices ---- */
static int group_of(const struct wiz_row *r)
{
    return r->found == WF_FOUND || (r->was && r->found == WF_MISSING) || r->server == WS_OURS_AWAY ? 0 :
           r->found == WF_BLIND ? 1 : 2;
}

unsigned wz_list(const struct wz_view *v, const struct wiz_devices *d, struct wz_row *row, unsigned most)
{
    unsigned i, n = 0;
    int k, any;

    for (k = 0; k < 3; ++k) {
        for (any = 0, i = 0; i < d->rows; ++i) any += group_of(&d->row[i]) == k;
        if (!any && k) continue;
        if (n < most) {
            row[n].group = (signed char)k;
            row[n++].row = (short)(any ? -1 : -2);
        }
        if (v->shut[k]) continue;
        for (i = 0; i < d->rows; ++i)
            if (group_of(&d->row[i]) == k && n < most) {
                row[n].group = (signed char)k;
                row[n++].row = (short)i;
            }
    }
    return n;
}

/* -2: the heading with the text that nothing was found. */
int wz_list_height(const struct wz_row *r)
{
    return r->row == -2 ? 76 : r->row < 0 ? 18 : 37;
}

unsigned wz_list_fit(const struct wz_row *row, unsigned lines, unsigned top, int height)
{
    unsigned n = 0;

    while (top + n < lines && (height -= wz_list_height(&row[top + n])) >= 0) ++n;
    return n;
}

unsigned wz_list_most(const struct wz_row *row, unsigned lines, int height)
{
    while (lines && (height -= wz_list_height(&row[lines - 1])) >= 0) --lines;
    return lines;
}

unsigned wz_list_show(const struct wz_row *row, unsigned lines, unsigned top, unsigned at, int height)
{
    if (at < top) return at;
    while (top < at && at >= top + wz_list_fit(row, lines, top, height)) ++top;
    return top;
}

int wz_can_tick(const struct wiz_row *r)
{
    return !r->locked && (r->found != WF_MISSING || r->was);
}

int wz_ready(const struct wz_view *v, const struct wiz_devices *d)
{
    unsigned i;
    int any = 0;

    for (i = 0; i < d->rows; ++i) {
        const struct wiz_row *r = &d->row[i];

        if (!r->on) continue;
        if (r->kind == WK_SERIAL && !r->locked && (d->port_state != WQ_GOOD || !d->ports)) return 0;
        if (!v->only_add || !r->was) any = 1;
    }
    return any;
}

static const char *list_note(const struct wz_view *v, const struct wiz_devices *d)
{
    unsigned i;
    int apart = 0, any = 0, fixed = 0;

    for (i = 0; i < d->rows; ++i) {
        const struct wiz_row *r = &d->row[i];

        apart |= r->apart && !r->locked && !r->on && r->found == WF_FOUND;
        any |= r->on;
        fixed |= r->found == WF_FOUND && !r->on && !wz_can_tick(r);
    }
    if (v->again && v->only_add && !wz_ready(v, d))
        return "Next works once something new is ticked. To take all out: Back, Remove everything.";
    if (fixed) return "A row in grey cannot be ticked. Its second line says why.";
    if (!any)
        return v->again ? "To remove everything, go back and choose Remove everything." :
                          "Up and Down move, Space ticks. Next works once something is ticked.";
    if (apart) return "Select all found leaves out devices that Windows serves. Tick those one by one.";
    return "Choose Details to see the names, IDs and present driver of a device.";
}

#define LIST_TOP 47
void wz_build_devices(struct wz_page *g, struct wz_view *v, const struct wiz_devices *d)
{
    struct wz_row row[WIZ_ROWS + 3];
    unsigned i, n = wz_list(v, d, row, WIZ_ROWS + 3);
    int serial = 0, bottom, all = 0, room;

    page_of(g, v->again ? WT_CHANGE : WT_INSTALL, AT_DEVICES, 1, "Devices", WZ_ART_DEVICES);
    para(g, WZ_TEXT, LX, 30, 414, !v->again ? "Tick what Setup should install. Setup ticks nothing by itself." :
         v->only_add ? "Grey rows with a tick are installed. Tick what you want to add." :
         "Tick what you want to have. If you clear a tick, that driver is removed.");
    for (i = 0; i < d->rows; ++i) {
        const struct wiz_row *r = &d->row[i];

        if (r->kind == WK_SERIAL && r->on && !r->locked) serial = 1;
        if (r->found == WF_FOUND && wz_can_tick(r) && !r->apart && !r->on) all = 1;
    }
    bottom = serial ? 210 : 292;
    room = bottom - LIST_TOP - 6;
    if (v->list_line >= n) v->list_line = n ? n - 1 : 0;
    v->list_top = wz_list_show(row, n, v->list_top, v->list_line, room);
    /* No empty room at the end while lines are hidden above. */
    while (v->list_top && v->list_top - 1 + wz_list_fit(row, n, v->list_top - 1, room) >= n) --v->list_top;
    add(g, WZ_LIST, ID_LIST, LX, LIST_TOP, WIDE, bottom - LIST_TOP, NULL, 0);
    if (serial) {
        const char *port = d->port < d->ports ? d->port_name[d->port] : "";

        group(g, 216, 78, "Touch screen, serial");
        add(g, WZ_LABEL, ID_PORT, LX + 10, 236, 26, 13, "&Port", 0);
        add(g, WZ_COMBO, ID_PORT, LX + 38, 232, 80, 21, port, d->ports ? 0 : WZF_OFF);
        add(g, WZ_LABEL, ID_CONTROLLER, LX + 136, 236, 56, 13, "&Controller", 0);
        add(g, WZ_COMBO, ID_CONTROLLER, LX + 194, 232, 210, 21, wz_controller_name(d->controller), 0);
        if (d->port_state == WQ_GOOD)
            para(g, WZ_TEXT, LX + 10, 260, 396, "Choose the port the screen is plugged into. Choose the controller by name if you know it. The screen must be calibrated afterwards.");
        else if (d->port_state == WQ_NONE || !port[0])
            para(g, WZ_WARN, LX + 10, 260, 396, "Setup found no port that can be used. Clear the tick at Touch screen, serial.");
        else
            para(g, WZ_WARN, LX + 10, 260, 396, wz_say(g, "Setup could not open %s. Another driver or program may use it. Choose another port, or clear the tick at Touch screen, serial.", port, NULL));
    }
    button(g, ID_SELECT, LX, 300, 112, "&Select all found", all ? 0 : WZF_OFF);
    button(g, ID_DETAILS, LX + 120, 300, 90, "&Details...",
           v->list_line < n && row[v->list_line].row >= 0 ? 0 : WZF_OFF);
    button(g, ID_LOOK, LX + 218, 300, 90, "&Look again", 0);
    para(g, WZ_TEXT, LX, 328, 414, list_note(v, d));
    buttons(g, 1, "&Next >", WZF_DEFAULT | (wz_ready(v, d) ? 0 : WZF_OFF), "Cancel", 0);
    g->focus = ID_LIST;
}

/* ---- Folder ---- */
void wz_build_folder(struct wz_page *g, const struct wz_view *v, const struct wiz_folder *f)
{
    int code = v->folder_code, ask = code == WD_SHARED, bad = code != WD_GOOD && !ask, y;
    int same = !lstrcmpiA(f->path, f->suggested);

    page_of(g, WT_INSTALL, AT_FOLDER, 1, "Folder", code ? WZ_ART_WARN : WZ_ART_FOLDER);
    para(g, WZ_TEXT, LX, 34, 410, "Setup puts the programs in this folder. If you do not mind, leave it as it is.");
    add(g, WZ_LABEL, ID_FOLDER, LX, 60, 60, 13, "F&older", 0);
    add(g, WZ_EDIT, ID_FOLDER, LX, 76, 316, 21, f->path, 0);
    button(g, ID_BROWSE, LX + 324, 75, 92, "B&rowse...", 0);
    if (ask) {
        group(g, 104, 108, "Other users of this PC can change this folder");
        para(g, WZ_TEXT, LX + 10, 123, 396, "Someone could put another program in place of ours, and Windows would start it with administrator rights. In the suggested folder this cannot happen so easily.");
        button(g, ID_SUGGESTED, LX + 10, 164, 140, "&Use suggested folder", 0);
        tick(g, ID_RISK, LX + 10, 192, 380, "Use this folder all the same (&I know the risk)", f->risk);
        y = 222;
    } else {
        if (bad) para(g, WZ_WARN, LX, 104, 410, wz_folder_text(code));
        button(g, ID_SUGGESTED, LX, bad ? 136 : 106, 140, "&Use suggested folder", same ? WZF_OFF : 0);
        y = 172;
    }
    group(g, y, 106, "Good to know");
    y = para(g, WZ_TEXT, LX + 10, y + 19, 396, "You can use the suggested folder. Any other folder must be new or empty, on a hard disk of this PC, outside the Windows folder, and at most 80 characters long, disk included.") + 5;
    y = para(g, WZ_TEXT, LX + 10, y, 396, "The drivers go into the folders of Windows. That cannot be changed.") + 5;
    para(g, WZ_TEXT, LX + 10, y, 396, "To move the programs later, remove RDC WinHID and install it again.");
    buttons(g, 1, "&Next >", WZF_DEFAULT | (bad || (ask && !f->risk) ? WZF_OFF : 0), "Cancel", 0);
    g->focus = ask ? ID_SUGGESTED : ID_FOLDER;
}

/* ---- Check ---- */
static void drivers(struct wz_page *g, const struct wiz_plan *p, int what, const char *one,
                    const char *more, char mark)
{
    unsigned i, n = 0;

    for (i = 0; i < p->items; ++i) n += p->item[i].what == what && p->item[i].thing == WH_DEVICE;
    if (n) line(g, 'h', n > 1 ? more : one);
    for (i = 0; i < p->items; ++i) {
        const struct wiz_item *q = &p->item[i];
        const char *s;

        if (q->what != what || (q->thing != WH_DEVICE && q->thing != WH_JOYSTICK)) continue;
        s = thing(g, q);
        if (q->thing == WH_DEVICE && what == WP_NOT && q->cause)
            s = wz_say(g, "%s:  %s", s, wz_reason(q->cause));
        line(g, mark_of(q, mark), s);
    }
}

static void others(struct wz_page *g, const struct wiz_plan *p, int what, const char *head, char mark)
{
    unsigned i, n = 0;

    for (i = 0; i < p->items; ++i) {
        const struct wiz_item *q = &p->item[i];

        if (q->what != what || q->thing == WH_DEVICE || q->thing == WH_JOYSTICK || q->thing == WH_HOST)
            continue;
        if (!n++ && head) line(g, 'h', head);
        line(g, mark_of(q, mark), thing(g, q));
    }
}

static void plan_lines(struct wz_page *g, const struct wiz_plan *p)
{
    unsigned i;

    if (p->task == WT_GIVE_BACK) {
        line(g, 'h', "This driver of RDC WinHID did not start");
        for (i = 0; i < p->items; ++i)
            if (p->item[i].what == WP_REMOVE) {
                line(g, 'x', thing(g, &p->item[i]));
                if (p->item[i].text[0] && p->item[i].kind != WK_SERIAL)
                    line(g, 't', wz_say(g, "Its driver of before:  %s", p->item[i].text, NULL));
            }
        line(g, 'g', NULL);
        line(g, 'p', "Setup can give the device back to Windows. It then works with the driver it had before, some devices only after a restart. The other devices stay with RDC WinHID.");
    } else if (p->task == WT_REMOVE) {
        drivers(g, p, WP_REMOVE, "Remove the driver for", "Remove the drivers for", 'x');
        others(g, p, WP_REMOVE, "Remove the programs", 'x');
        drivers(g, p, WP_NOT, "Not possible now", "Not possible now", 'x');
        line(g, 'g', NULL);
        line(g, 'p', "The drivers you had before RDC WinHID come back.");
    } else if (p->task == WT_UPDATE || p->task == WT_REPAIR) {
        line(g, 'h', p->task == WT_REPAIR ? "Put in place again" :
             wz_say(g, "Update from %s to %s", p->from, p->to));
        for (i = 0; i < p->items; ++i)
            if (p->item[i].what == WP_AGAIN && p->item[i].thing != WH_HOST)
                line(g, mark_of(&p->item[i], 'c'), p->item[i].thing == WH_DEVICE ?
                     wz_say(g, "Driver for %s", thing(g, &p->item[i]), NULL) : thing(g, &p->item[i]));
        others(g, p, WP_STAYS, NULL, 't');
        drivers(g, p, WP_NOT, "Not possible now", "Not possible now", 'x');
        line(g, 'g', NULL);
        line(g, 'p', "Your settings and the calibration stay.");
    } else {
        drivers(g, p, WP_INSTALL, "Install the driver for", "Install the drivers for", 'c');
        drivers(g, p, WP_AGAIN, "Update the driver for", "Update the drivers for", 'c');
        drivers(g, p, WP_REMOVE, "Remove the driver for", "Remove the drivers for", 'x');
        for (i = 0; i < p->items; ++i)
            if (p->item[i].thing == WH_HOST && p->item[i].what == WP_INSTALL) {
                line(g, 'h', "Prepare rdc-winwdm");
                line(g, 'c', thing(g, &p->item[i]));
            }
        others(g, p, WP_INSTALL, "Install the programs", 'c');
        others(g, p, WP_AGAIN, "Update the programs", 'c');
        drivers(g, p, WP_STAYS, "This stays as it is", "These stay as they are", 't');
        others(g, p, WP_STAYS, NULL, 't');
        drivers(g, p, WP_NOT, "Not possible now", "Not possible now", 'x');
        if (p->task == WT_INSTALL) line(g, 'p', "Your present drivers are kept, so that they can come back.");
    }
    if (p->omitted) line(g, 'p', "There is more: Details has the whole list.");
}

static const char restart_after[] = "Windows must be restarted afterwards.";
static const char restart_maybe[] = "Windows may have to be restarted afterwards.";

static unsigned note_lines(const struct wiz_plan *p, int asks, const char **note, BYTE *loud)
{
    static const struct { DWORD bit; BYTE loud; const char *text; } all[] = {
        { WN_CD, 1, "Windows may ask for its CD. Have it ready." },
        { WN_LOGO, 1, "Windows can warn that a driver has not passed Windows Logo testing. Click \"Continue Anyway\" there." },
        { WN_ASKS, 1, "Windows can ask whether to install the driver. Choose to install it there." },
        { WN_TEST_MODE, 1, "Keep Test Mode on as long as RDC WinHID is installed. Without it Windows does not load these drivers, and your keyboard, touch pad or touch screen can stop working. To turn Test Mode off, remove RDC WinHID first." },
        { WN_MOUSE_LEFT, 1, "The mouse driver in SYSTEM.INI is of another maker. It stays, and our mouse driver is not installed." },
        { WN_LOST, 1, "The earlier settings of a device are lost. After a removal Windows uses its own driver for it." },
        { WN_SHARED, 1, "Other users of this PC can change the folder you chose." },
        { WN_NEWER, 1, "RDC WinHID is not tested much on this version of Windows." },
        { WN_RESTART, 0, restart_after },
        { WN_RESTART_MAYBE, 0, restart_maybe },
        { WN_SILENT, 1, "Your keyboard, pad or mouse may stop until Windows restarts. Connect another keyboard and mouse now and try them, if you can." },
        { WN_LATER_PAD, 0, "If you connect another USB touch pad later, run Setup again." },
        { WN_LATER_SCREEN, 0, "If you connect another USB touch screen later, run Setup again." },
        { WN_HOST_SET, 0, "Setup changes settings of rdc-winwdm. A removal takes them back, unless other drivers need them." }
    };
    unsigned i, n = 0;

    for (i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
        if (!(p->notes & all[i].bit)) continue;
        if (all[i].bit == WN_RESTART_MAYBE && (p->notes & WN_RESTART)) continue;
        if (all[i].bit == WN_SILENT && asks) continue;
        note[n] = all[i].text;
        loud[n++] = all[i].loud;
    }
    return n;
}

static void check_nothing(struct wz_page *g, const struct wz_view *v, const struct wiz_plan *p)
{
    int y;

    page_of(g, p->task, AT_CHECK, v->from_start, "Nothing to change", WZ_ART_DONE);
    y = para(g, WZ_TEXT, LX, 34, 410, "Everything is installed already and up to date. Setup has nothing to do.") + 16;
    if (p->task != WT_REPAIR && p->can_back)
        para(g, WZ_TEXT, LX, y, 410, "If a device does not work, go back to the start and choose Repair.");
    if (p->can_back) button(g, ID_BACK, 352, 350, 75, "< &Back", 0);
    button(g, ID_CANCEL, 508, 350, 75, "&Close", WZF_DEFAULT);
    if (p->details) button(g, ID_DETAILS, LX, 320, 90, "&Details...", 0);
    g->focus = ID_CANCEL;
}

void wz_build_check(struct wz_page *g, const struct wz_view *v, const struct wiz_plan *p)
{
    static const char *const go[] = { "&Install", "&Change", "&Update", "&Repair", "Re&move", "&Finish", "&Undo", "&Give back" };
    const char *note[16];
    BYTE loud[16];
    unsigned notes, i;
    int remove = p->task == WT_REMOVE, back = p->task == WT_GIVE_BACK, y, h, off, at;
    int spare = (p->notes & WN_ASK_SPARE) != 0, maker = (p->notes & WN_ASK_MAKER) != 0 && !remove && !back;
    static const char spare_tick[] = "I have another &keyboard and mouse that work";
    const char *who = p->maker[0] ? p->maker : "another maker", *next;

    if (p->nothing) {
        check_nothing(g, v, p);
        return;
    }
    page_of(g, p->task, AT_CHECK, v->from_start, remove ? "Remove RDC WinHID?" : back ?
            "Give a device back to Windows?" : "Check what Setup will do",
            remove ? WZ_ART_REMOVE : spare || maker || back ? WZ_ART_ASK : WZ_ART_CHECK);
    g->plan = 1;
    next = go[p->task < sizeof(go) / sizeof(go[0]) ? p->task : 0];
    off = (maker && !v->agree_maker) || (spare && !v->agree_spare);

    y = 316;
    if (maker && spare) {
        static const char stops[] = "The built-in touch pad, touch screen and keyboard on the I2C bus stop until Setup is done, after one or more restarts. Connect another keyboard and mouse and try them now.";
        const char *also = wz_say(g, "A device now uses the driver of %s. That driver stops working, and comes back when you remove RDC WinHID.", who, NULL);

        h = flow(g->p, 0, 0, 396, stops, 0, 0, 0) + flow(g->p, 0, 0, 396, also, 0, 0, 0) + 72;
        y -= h;
        group(g, y, h, "Setup needs your word for this");
        at = para(g, WZ_TEXT, LX + 10, y + 19, 396, stops) + 4;
        tick(g, ID_AGREE_SPARE, LX + 10, at, 380, spare_tick, v->agree_spare);
        at = para(g, WZ_TEXT, LX + 10, at + 20, 396, also) + 4;
        tick(g, ID_AGREE_MAKER, LX + 10, at, 380, wz_say(g, "&Replace the driver of %s", who, NULL), v->agree_maker);
        y -= 6;
    } else if (maker || spare) {
        static const char stops[] = "The built-in touch pad, touch screen and keyboard on the I2C bus stop working now. They work again when Setup is done, after one or more restarts. Until then you need another keyboard and mouse. Connect them and try them now.";
        static const char gone[] = "The built-in touch pad, touch screen and keyboard on the I2C bus stop working now. One that had no driver before RDC WinHID has none afterwards. For that you need another keyboard and mouse. Connect them and try them now.";
        const char *text = spare ? remove || back ? gone : stops : wz_say(g, "A device now uses the driver of %s. It cannot work together with ours. Its own program can report a fault when Windows starts. If you remove RDC WinHID, that driver comes back.", who, NULL);

        h = flow(g->p, 0, 0, 396, text, 0, 0, 0) + 49;
        y -= h;
        group(g, y, h, spare ? remove || back ? "You need another keyboard and mouse" :
              "You need another keyboard and mouse for a while" : "The driver of another maker stops working");
        at = para(g, WZ_TEXT, LX + 10, y + 19, 396, text) + 6;
        if (spare) tick(g, ID_AGREE_SPARE, LX + 10, at, 380, spare_tick, v->agree_spare);
        else tick(g, ID_AGREE_MAKER, LX + 10, at, 380, wz_say(g, "&Replace the driver of %s", who, NULL), v->agree_maker);
        y -= 6;
    }
    if (remove) {
        static const char host_back[] = "Setup also takes back what it changed in rdc-winwdm, unless other drivers need it.";

        at = 194;
        if (spare) {
            at = y - 46;
            if (p->notes & (WN_RESTART | WN_RESTART_MAYBE)) at -= 22;
            if (p->notes & WN_HOST_BACK) at -= flow(g->p, 0, 0, 410, host_back, 0, 0, 0) + 9;
        }
        y = at - 12;
        tick(g, ID_PURGE, LX, at, 390, "Also delete my &settings and the calibration", p->purge);
        para(g, WZ_TEXT, LX + 18, at + 16, 390, "Without this tick they are there again when you install RDC WinHID later.");
        at += 46;
        if (p->notes & (WN_RESTART | WN_RESTART_MAYBE))
            at = para(g, WZ_TEXT, LX, at, 410, p->notes & WN_RESTART ? restart_after : restart_maybe) + 9;
        if (p->notes & WN_HOST_BACK)
            at = para(g, WZ_TEXT, LX, at, 410, host_back) + 9;
        if (p->notes & WN_SILENT && !spare)
            para(g, WZ_TEXT, LX, at, 410, "A pad, screen or keyboard that had no driver before has none again then. Until the restart others may not answer either. Have another mouse and keyboard ready.");
    } else if (back) {
        y = 142;
        if (p->notes & WN_RESTART) para(g, WZ_TEXT, LX, 154, 410, restart_after);
    } else {
        notes = note_lines(p, spare, note, loud);
        if (notes) {
            for (h = 26, i = 0; i < notes; ++i) h += flow(g->p, 0, 0, 386, note[i], 0, 0, 0) + 4;
        }
        if (notes && y - 6 - h - 30 < 76) {
            /* No room for both: the notes stand in the box, before the plan. */
            line(g, 'h', "Please note");
            for (i = 0; i < notes; ++i) line(g, (char)(loud[i] ? '!' : 't'), note[i]);
        } else if (notes) {
            y -= h;
            group(g, y, h, "Please note");
            for (at = y + 18, i = 0; i < notes; ++i) {
                if (loud[i]) add(g, WZ_WARN, 0, LX + 10, at, 8, 13, "!", 0);
                at = para(g, WZ_TEXT, LX + 20, at, 386, note[i]) + 4;
            }
            y -= 6;
        }
    }
    if (off) para(g, WZ_TEXT, LX + 100, 325, 310, wz_say(g, "%s works when what Setup asks is ticked.", remove ? "Remove" : next + 1, NULL));
    plan_lines(g, p);
    add(g, WZ_DOC, ID_DOC, LX, 30, WIDE, y - 30, NULL, 0);
    if (p->details) button(g, ID_DETAILS, LX, 320, 90, "&Details...", 0);
    if (remove || back) {
        buttons(g, p->can_back, next, off ? WZF_OFF : 0, "Cancel", WZF_DEFAULT);
        g->focus = ID_CANCEL;
    } else {
        buttons(g, p->can_back, next, WZF_DEFAULT | (off ? WZF_OFF : 0), "Cancel", 0);
        g->focus = spare && !v->agree_spare ? ID_AGREE_SPARE : maker && !v->agree_maker ? ID_AGREE_MAKER : ID_NEXT;
    }
}

/* ---- Progress ---- */
void wz_build_work(struct wz_page *g, const struct wz_view *v, const struct wz_work *w)
{
    static const char *const steps[WZ_STEPS] = {
        "Look at the PC once more", "Keep the present drivers", "Copy the files", "Install the drivers",
        "Install the programs", "Write everything to the disk", "Bring the earlier drivers back",
        "Remove the files and the menu items", "Take the changes back"
    };
    static const BYTE order[] = { WZ_LOOK, WZ_KEEP, WZ_BACK, WZ_COPY, WZ_DRIVERS, WZ_PROGRAMS, WZ_FILES,
                                  WZ_DISK, WZ_UNDO };
    unsigned i, n = 0, at = 0, all = w->steps;
    int y, remove = w->task == WT_REMOVE, seen = 0;

    if (w->now == WZ_UNDO) all |= 1U << WZ_UNDO;
    page_of(g, w->task, AT_WORK, v->from_start, remove ? "Setup is removing RDC WinHID" :
            w->task == WT_UNDO || w->task == WT_GIVE_BACK || w->now == WZ_UNDO ? "Setup is bringing the earlier drivers back" :
            w->task == WT_UPDATE ? "Setup is updating" : w->task == WT_REPAIR ? "Setup is repairing" :
            w->task == WT_CHANGE ? "Setup is changing the installation" : "Setup is installing",
            remove ? WZ_ART_REMOVE : WZ_ART_WORK);
    para(g, WZ_TEXT, LX, 34, 410, "This can take some minutes on a slow PC. Please do not switch it off.");
    for (i = 0; i < sizeof(order); ++i) {
        if (!(all & (1U << order[i]))) continue;
        ++n;
        if (w->now == WZ_UNDO && order[i] == w->failed) {
            seen = 1;
            line(g, 'f', steps[order[i]]);
        } else if (order[i] == w->now) {
            at = n;
            seen = 1;
            line(g, '>', steps[order[i]]);
            if (w->kind >= 0)
                line(g, 'd', w->twin ? wz_say(g, "%s (%s)", wz_device_name(w->kind), number(g, (unsigned)w->twin)) :
                     wz_device_name(w->kind));
        } else
            line(g, (char)(seen || w->now < 0 || (w->now == WZ_UNDO && w->failed < 0) ? '.' : 'v'), steps[order[i]]);
    }
    y = 58 + 22 * (int)n + 26;
    add(g, WZ_DOC, 0, LX, 58, WIDE, y - 58, NULL, 0);
    add(g, WZ_BAR, 0, LX, y + 10, WIDE, 18, NULL, 0);
    if (at) para(g, WZ_TEXT, LX, y + 34, 200, wz_say(g, "Step %s of %s", number(g, at), number(g, n)));
    if (v->asks) {
        group(g, y + 54, 50, "Windows may ask something");
        para(g, WZ_TEXT, LX + 10, y + 73, 396, "If Windows opens a window, answer it there. If it asks for the Windows CD, put it in. If you do not see it, press Alt+Tab. Setup goes on by itself.");
    }
    buttons(g, 0, NULL, 0, "Cancel", WZF_OFF);
    g->closed = 1;
}

void wz_build_calibrate(struct wz_page *g)
{
    int y;

    page_of(g, WT_INSTALL, AT_WORK, 1, "Calibrate the touch screen", WZ_ART_CALIB);
    y = para(g, WZ_TEXT, LX, 34, 410, "Your touch screen needs calibrating before it can be used: Setup must learn where the corners are.") + 16;
    y = para(g, WZ_TEXT, LX, y, 410, "The whole screen turns into a page with targets. Touch them one after the other. It takes about a minute. Esc stops it.") + 16;
    para(g, WZ_TEXT, LX, y, 410, "Later: open RDC WinHID Settings, Touch screen, Calibrate. Until then the screen does not move the pointer.");
    buttons(g, 0, "&Calibrate...", WZF_DEFAULT, "&Later", 0);
    g->focus = ID_NEXT;
}

/* ---- Finish ---- */
static void results(struct wz_page *g, const struct wiz_result *r, int what, const char *head, char mark)
{
    unsigned i, n = 0;

    for (i = 0; i < r->items; ++i) {
        const struct wiz_item *q = &r->item[i];
        const char *s;

        if (q->what != what) continue;
        s = thing(g, q);
        if (!n++) line(g, 'h', head);
        if (what == WI_GIVEN_BACK && q->text[0] && q->thing == WH_DEVICE && q->kind != WK_SERIAL)
            s = wz_say(g, "%s:  the driver of %s", s, q->text);
        else if (q->cause)
            s = wz_say(g, "%s: %s", s, wz_cause(q->cause));
        line(g, mark_of(q, mark), s);
    }
}

static void advise(struct wz_page *g, const struct wiz_result *r)
{
    static const char *const one[] = {
        NULL,
        "Restart Windows and run Setup again. It does only what is left.",
        "Run Setup again. It does only what is left.",
        "Restart Windows, plug the device in and run Setup again. It does only what is left.",
        "Restart Windows. Then run Setup again and allow it, or remove RDC WinHID.",
        "1. In Device Manager choose the device, then Properties.",
        "1. If a window of Windows is open, finish it first. Then restart Windows.",
        "1. Restart Windows.",
        "Do not delete the folder of RDC WinHID. Send us the log: it says how to bring the drivers back.",
        "Restart Windows and run Setup again. If it fails again, send us the log.",
        "Do what is written above. Setup then does only what is left."
    };
    if (!r->advice || r->advice >= sizeof(one) / sizeof(one[0])) return;
    line(g, 'h', "What you can do");
    line(g, 't', r->advice == WV_ALLOW && !r->restart ? "Run Setup again and allow it." : one[r->advice]);
    if (r->advice == WV_BY_HAND) {
        line(g, 't', "2. Choose Driver, Update Driver (Windows 95: Change Driver), Have Disk.");
        line(g, 't', wz_say(g, "3. Give this folder:  %s   Then restart Windows.", r->folder, NULL));
    } else if (r->advice == WV_WAIT)
        line(g, 't', "2. Run Setup again. It finishes the work or takes it back.");
    else if (r->advice == WV_REMOVE_AGAIN)
        line(g, 't', "2. Remove RDC WinHID again. If that fails too, View log says why.");
}

void wz_build_finish(struct wz_page *g, const struct wz_view *v, const struct wiz_result *r)
{
    static const char *const heads[] = {
        "", "Part of the work is left", "One device needs your help", "Windows is still installing a device",
        "Setup was stopped", "Setup could not finish", "Setup could not finish", "Setup could not finish"
    };
    int remove = r->task == WT_REMOVE, y, bottom, room, failed = r->outcome >= WO_REFUSED;
    const char *title = heads[r->outcome <= WO_FAILED ? r->outcome : WO_FAILED];
    struct wz_item box;

    if (r->outcome == WO_DONE)
        title = remove ? "RDC WinHID is removed" : r->task == WT_UPDATE ? "RDC WinHID is updated" :
                r->task == WT_REPAIR ? "RDC WinHID is repaired" :
                r->task == WT_UNDO ? "The changes are taken back" :
                r->task == WT_GIVE_BACK ? "The device is back with Windows" :
                r->task == WT_CHANGE ? "The change is done" : "RDC WinHID is installed";
    else if (remove && r->outcome == WO_PART)
        title = "Part of RDC WinHID is still there";
    page_of(g, r->task, AT_FINISH, v->from_start, title, r->outcome == WO_DONE ? WZ_ART_DONE :
            r->outcome >= WO_UNDONE ? WZ_ART_STOP : WZ_ART_WARN);

    if (failed) {
        results(g, r, WI_NOT, "What happened", 'x');
        if (r->more && r->more[0]) line(g, 't', r->more);
        if (r->nothing_changed || r->outcome == WO_UNDONE || r->outcome == WO_UNDOING)
            line(g, 'h', "How your PC is now");
        if (r->nothing_changed) line(g, 't', "Setup has changed nothing.");
        else if (r->outcome == WO_UNDONE) line(g, 't', "Setup has undone its changes. The drivers you had are back.");
        else if (r->outcome == WO_UNDOING) line(g, 't', "Setup is taking its changes back. This ends at the next start of Windows.");
    }
    results(g, r, WI_DONE, failed ? "These have the driver of RDC WinHID" : r->task == WT_UPDATE ? "Updated" :
            r->task == WT_REPAIR ? "In place again" : "Installed", 'c');
    results(g, r, WI_WAITS, "Ready after the restart", 'c');
    results(g, r, WI_GIVEN_BACK, "These have their earlier driver again", 'c');
    results(g, r, WI_REMOVED, "Removed", 'c');
    if (!failed) results(g, r, WI_NOT, remove ? "Still there" : "Not installed", 'x');
    results(g, r, WI_LEFT, failed ? "These have their driver of before" : "Left as it is", 't');
    results(g, r, WI_KEPT, "Kept", 't');
    if (!failed && r->more && r->more[0]) line(g, 't', r->more);
    if (r->omitted) line(g, 'p', "There is more: the log has the whole list.");
    if (r->outcome == WO_DONE && !r->restart && !remove && r->task != WT_UNDO && r->task != WT_GIVE_BACK) {
        line(g, 'g', NULL);
        line(g, 'p', "You can use it now. No restart is needed.");
    }
    advise(g, r);
    if (r->test_mode) {
        line(g, 'g', NULL);
        line(g, 'p', "Keep Test Mode on as long as RDC WinHID is installed. To turn it off, remove RDC WinHID first.");
    }
    if (r->no_log) line(g, 'p', "The log could not be written.");
    if (r->outcome >= WO_UNDONE)
        line(g, 'p', r->no_log ? wz_say(g, "For a report:  result %s, reason %s", number(g, r->code), number(g, r->reason)) :
             wz_say(g, "The numbers for a report are in the log:  %s", r->log, NULL));

    /* As high as its lines, but Restart and Settings keep their place. */
    room = 342 - (r->restart ? 100 : 0) - (r->can_open ? 24 : 0);
    box.x = LX;
    box.y = 32;
    box.w = WIDE;
    box.h = 4000;
    bottom = 32 + wz_doc_height(g->p, g, &box, 0) + 12;
    if (bottom < 158) bottom = 158;
    if (bottom > room) bottom = room;
    add(g, WZ_DOC, ID_DOC, LX, 32, WIDE, bottom - 32, NULL, 0);
    y = bottom + 8;
    if (r->restart) {
        group(g, y, 92, "Restart");
        para(g, WZ_TEXT, LX + 10, y + 19, 396, "Windows must be restarted to finish this. Until then a pad, stick, screen or keyboard may not answer.");
        radio(g, ID_NOW, LX + 10, y + 50, 380, "Restart &now", !v->later);
        radio(g, ID_LATER, LX + 10, y + 68, 380, "Restart l&ater, by myself", v->later);
        y += 96;
    }
    if (r->can_open)
        tick(g, ID_OPEN, LX, y + 2, 390, r->restart ? "&Open RDC WinHID Settings after the restart" :
             "&Open RDC WinHID Settings now", r->open);
    button(g, ID_LEFT, 8, 350, 110, "&View log...", r->no_log || !r->log[0] ? WZF_OFF : 0);
    buttons(g, 0, NULL, 0, r->restart && !v->later ? "&Restart" : "&Close", WZF_DEFAULT);
    g->focus = (WORD)(r->restart ? (v->later ? ID_LATER : ID_NOW) : ID_CANCEL);
}

/* ---- Setup cannot go on ---- */
void wz_build_stop(struct wz_page *g, const struct wiz_stop *s)
{
    struct wz_stop_text t;
    const char *second = NULL, *a = s->a, *b = s->b;
    int y, i, n;

    wz_stop_say(s->code, &t);
    if (s->restart) second = "&Restart now";
    else if (s->again) second = "&Try again";
    if (s->code == WX_FOLDER) a = wz_folder_text(s->folder);
    if (s->code == WX_ORIGINAL && !a[0]) a = "a device";
    page(g, STEPS(steps_stop), 0, "Setup cannot go on",
         s->restart ? WZ_ART_RESTART : s->again ? WZ_ART_WARN : WZ_ART_STOP);
    y = para(g, WZ_BOLD, LX, 34, 414, t.head) + 7;
    if (s->code == WX_FOLDER && s->a[0]) y = para(g, WZ_TEXT, LX, y, 410, s->a) + 5;
    if (t.why[0]) y = para(g, WZ_TEXT, LX, y, 410, wz_say(g, t.why, a, b)) + 12;
    if (s->text && s->text[0]) y = para(g, WZ_TEXT, LX, y, 410, s->text) + 12;
    for (n = 0; n < 3 && t.act[n]; ++n) {}
    if (n) y = para(g, WZ_BOLD, LX, y, 410, "What you can do") + 5;
    for (i = 0; i < n; ++i) {
        if (n > 1) para(g, WZ_TEXT, LX, y, 16, wz_say(g, "%s.", number(g, (unsigned)i + 1), NULL));
        y = para(g, WZ_TEXT, LX + (n > 1 ? 18 : 0), y, 390, t.act[i]) + 5;
    }
    if (!s->changed) y = para(g, WZ_TEXT, LX, y + 8, 410, "Setup has changed nothing.");
    if (s->error && !s->log)
        para(g, WZ_TEXT, LX, y + 8, 410, wz_say(g, "For a report:  Windows error %s", number(g, s->error), NULL));
    if (s->log && s->log_path[0]) button(g, ID_LEFT, 8, 350, 110, "&View log...", 0);
    buttons(g, 0, second, WZF_DEFAULT, second && !s->restart ? "Cancel" : "&Close", second ? 0 : WZF_DEFAULT);
    g->focus = second ? ID_NEXT : ID_CANCEL;
}

void wz_build_pointer(struct wz_page *g, int what)
{
    static const char *const heads[] = {
        "The touch pad or mouse does not work yet", "The touch pad or mouse does not work yet",
        "The touch pad or mouse is back with Windows", "The touch pad or mouse has no working driver"
    };
    int y;

    clear(g);
    g->art = what == WY_NOT_BACK ? WZ_ART_STOP : WZ_ART_WARN;
    g->art_x = g->art_y = 26;
    para(g, WZ_BOLD, 112, 24, 460, heads[what & 3]);
    if (what == WY_GIVEN_BACK) {
        y = para(g, WZ_TEXT, 112, 46, 460, "RDC WinHID could not get the touch pad or mouse on the PS/2 port to work. So it has the driver of Windows again. Restart Windows to use it.") + 12;
        y = para(g, WZ_TEXT, 112, y, 460, "To try once more, run Setup again and tick Touch pad or mouse, PS/2.") + 12;
    } else if (what == WY_NOT_BACK) {
        y = para(g, WZ_TEXT, 112, 46, 460, "RDC WinHID could not get it to work and could not give it back to Windows either. Remove RDC WinHID, then restart Windows.") + 12;
        y = para(g, WZ_TEXT, 112, y, 460, "If it still does not work after that: in Device Manager remove the mouse and restart Windows once more. Windows then finds it anew.") + 12;
    } else
        y = para(g, WZ_TEXT, 112, 46, 460, what == WY_AGAIN ?
                 "RDC WinHID could not get the touch pad or mouse on the PS/2 port to work. Restart Windows. If it does not work after that, it gets the driver of Windows back by itself." :
                 "RDC WinHID could not get the touch pad or mouse on the PS/2 port to work. Restart Windows. If it does not work after that, choose Remove: the device then goes back to Windows.") + 12;
    y = para(g, WZ_BOLD, 112, y, 460, "Without a mouse") + 5;
    if (what == WY_NOT_BACK)
        para(g, WZ_TEXT, 112, y, 460, "Press Enter: Setup shows what it will remove. Tab goes to the other buttons.");
    else {
        y = para(g, WZ_TEXT, 112, y, 460, "Press Enter to restart Windows.") + 5;
        y = para(g, WZ_TEXT, 112, y, 460, "Or press Esc to close this window.") + 5;
        if (what != WY_GIVEN_BACK) para(g, WZ_TEXT, 112, y, 460, "To remove RDC WinHID: press Alt+M.");
    }
    if (what != WY_GIVEN_BACK) button(g, ID_BACK, 346, 350, 75, "Re&move", what == WY_NOT_BACK ? WZF_DEFAULT : 0);
    button(g, ID_NEXT, 427, 350, 75, "&Restart", what == WY_NOT_BACK ? 0 : WZF_DEFAULT);
    button(g, ID_CANCEL, 508, 350, 75, "&Close", 0);
    g->focus = (WORD)(what == WY_NOT_BACK ? ID_BACK : ID_NEXT);
}

/* ---- the boxes in front ---- */
static void detail(struct wz_page *g, const char *form, const char *text)
{
    if (text[0]) line(g, 't', wz_say(g, form, text, NULL));
}

void wz_build_details(struct wz_page *g, const struct wiz_row *r, int *w, int *h)
{
    clear(g);
    *w = 480;
    *h = 214;
    g->title = r->twin ? wz_say(g, "Details: %s (%s)", wz_device_name(r->kind), number(g, r->twin)) :
                         wz_say(g, "Details: %s", wz_device_name(r->kind), NULL);
    if (r->name[0] || r->id[0] || r->place[0] || r->count > 1) line(g, 'h', "The device");
    if (r->count > 1) line(g, 't', wz_say(g, "This row stands for %s devices.", number(g, r->count), NULL));
    detail(g, "Name in Windows:  %s", r->name);
    detail(g, "ID:  %s", r->id);
    detail(g, "Place:  %s", r->place);
    line(g, 'h', "Its driver now");
    line(g, 't', r->driver[0] ? r->driver : r->server == WS_OURS || r->server == WS_OURS_AWAY ? "RDC WinHID" :
         r->server == WS_WINDOWS ? "Windows" : r->maker[0] ? r->maker :
         r->server == WS_NONE && r->found == WF_FOUND ? "none" : "not known");
    if (r->files[0]) {
        line(g, 'h', "What Setup installs for it");
        line(g, 't', r->files);
    }
    if (r->why[0] || r->reason) {
        line(g, 'h', "Please note");
        line(g, 't', r->why[0] ? r->why : wz_reason(r->reason));
    }
    add(g, WZ_DOC, ID_DOC, 12, 10, 456, 166, NULL, 0);
    button(g, ID_CANCEL, 381, 184, 87, "&Close", WZF_DEFAULT);
    g->focus = ID_CANCEL;
}

void wz_build_plan_text(struct wz_page *g, const char *text, int *w, int *h)
{
    const char *at, *end;
    char part[256];
    int i, cut;

    clear(g);
    *w = 560;
    *h = 330;
    g->title = "Details";
    for (at = text; *at; at = end) {
        for (end = at; *end && *end != '\n' && end - at < 255; ++end) {}
        if (*end && *end != '\n') {
            /* A long line goes on in the next one. */
            for (cut = (int)(end - at); cut > 1 && at[cut - 1] != ' '; --cut) {}
            if (cut > 1) end = at + cut;
        }
        for (i = 0; at + i < end && at[i] != '\r'; ++i) part[i] = at[i];
        part[i] = 0;
        if (g->lines == WZ_LINES - 1 || g->used + 400 > WZ_POOL) {
            line(g, 'p', "There is more than this window can show.");
            break;
        }
        line(g, 'p', wz_say(g, "%s", i ? part : " ", NULL));
        if (*end == '\n') ++end;
    }
    add(g, WZ_DOC, ID_DOC, 12, 10, 536, 282, NULL, 0);
    button(g, ID_CANCEL, 461, 300, 87, "&Close", WZF_DEFAULT);
    g->focus = ID_CANCEL;
}

void wz_build_cancel(struct wz_page *g, int *w, int *h)
{
    clear(g);
    *w = 340;
    *h = 80;
    para(g, WZ_BOLD, 20, 10, 300, "Stop Setup?");
    para(g, WZ_TEXT, 20, 26, 300, "Nothing has been changed yet.");
    button(g, ID_NEXT, 70, 48, 95, "&Stop Setup", 0);
    button(g, ID_CANCEL, 175, 48, 95, "&Go on", WZF_DEFAULT);
    g->focus = ID_CANCEL;
}

void wz_build_changed(struct wz_page *g, int *w, int *h)
{
    clear(g);
    *w = 380;
    *h = 92;
    para(g, WZ_TEXT, 20, 10, 340, "This PC has changed, for example a device was plugged in. Nothing is installed yet. Setup has made the list anew: please read it once more.");
    button(g, ID_CANCEL, 150, 60, 80, "OK", WZF_DEFAULT);
    g->focus = ID_CANCEL;
}

void wz_build_browse(struct wz_page *g, const char *disk, const char *name,
                     const char *result, int *w, int *h)
{
    static const char head[] = "Setup will use:  %s";
    char part[WIZ_PATH + 4];
    const char *s;
    int cut;

    clear(g);
    *w = 380;
    *h = 272;
    g->title = "Choose a folder";
    add(g, WZ_LABEL, ID_DISK, 14, 14, 34, 13, "&Disk", 0);
    add(g, WZ_COMBO, ID_DISK, 50, 10, 200, 21, wz_say(g, "%s", disk, NULL), 0);
    add(g, WZ_FOLDERS, ID_FOLDERS, 14, 38, 352, 138, NULL, 0);
    add(g, WZ_LABEL, ID_NAME, 14, 190, 90, 13, "&New folder name", 0);
    add(g, WZ_EDIT, ID_NAME, 106, 186, 260, 21, name, 0);
    /* Two lines are there: of a longer path the start and the end. */
    s = wz_say(g, head, result, NULL);
    for (cut = 4; flow(g->p, 0, 0, 352, s, 0, 0, 0) > 2 * UI_LINE && result[cut]; ++cut) {
        g->used = (unsigned)(s - g->pool);
        wiz_copy(part, result, 4);
        lstrcpyA(part + 3, "...");
        wiz_copy(part + 6, result + cut, sizeof(part) - 6);
        s = wz_say(g, head, part, NULL);
    }
    para(g, WZ_TEXT, 14, 212, 352, s);
    button(g, ID_NEXT, 198, 242, 80, "OK", WZF_DEFAULT);
    button(g, ID_CANCEL, 286, 242, 80, "Cancel", 0);
    g->focus = ID_FOLDERS;
}

/* ---- drawing ---- */
static void check_mark(const struct ui_paint *p, int x, int y)
{
    int i;
    static const BYTE down[] = { 4, 5, 6, 5, 4, 3, 2, 1 };

    for (i = 0; i < 8; ++i) ui_fill(p, x + i, y + down[i], x + i + 1, y + down[i] + 3, RGB(0, 128, 0));
}

static void cross_mark(const struct ui_paint *p, int x, int y)
{
    int i;

    for (i = 0; i < 7; ++i) {
        ui_fill(p, x + i, y + i, x + i + 2, y + i + 1, UI_RED);
        ui_fill(p, x + 6 - i, y + i, x + 8 - i, y + i + 1, UI_RED);
    }
}

/* The lines of the box, from top on; top -1: no scroll bar beside them. Their
 * height with the margins. */
static int draw_doc(const struct ui_paint *p, const struct wz_page *g, const struct wz_item *i,
                    int top, int draw)
{
    int x = i->x, w = i->w, y = i->y + 6, h, left, bottom = i->y + i->h, room, bold;
    unsigned n;
    COLORREF text = ui_sys(COLOR_WINDOWTEXT);

    if (top >= 0) {
        w -= 18;
        y -= top;
    }
    for (n = 0; n < g->lines; ++n) {
        const struct wz_line *l = &g->line[n];
        int step = l->kind == '>' || l->kind == 'v' || l->kind == 'f' || l->kind == '.' ||
                   l->kind == 'd';

        if (l->kind == 'g') {
            y += 6;
            continue;
        }
        left = l->kind == 'h' || l->kind == 'p' ? 8 : l->kind == 'i' ? 40 : step ? 32 : 26;
        room = w - left - 6;
        bold = l->kind == 'h' || l->kind == '>';
        h = flow(p, 0, 0, room, l->text, 0, bold, 0);
        /* Whole lines only: nothing is cut at the edge. */
        if (draw && y >= i->y + 2 && y + h <= bottom - 1) {
            flow(p, x + left, y, room, l->text, l->kind == '.' ? UI_GREY : text, bold, 1);
            if (l->kind == 'v' || (l->kind == 'c' && !g->plan)) check_mark(p, x + 11, y + 1);
            else if (l->kind == 'c') {
                ui_fill(p, x + 12, y + 6, x + 19, y + 8, UI_NAVY);
                ui_fill(p, x + 15, y + 3, x + 17, y + 11, UI_NAVY);
            } else if (l->kind == 'x' && g->plan)
                ui_fill(p, x + 12, y + 6, x + 19, y + 8, UI_RED);
            else if (l->kind == '!') put(p, x + 14, y, "!", 1, UI_RED, 1, 0);
            else if (l->kind == 'x' || l->kind == 'f') cross_mark(p, x + 12, y + 3);
            else if (l->kind == '>') ui_arrowhead(p, x + 14, y + 3, 'r', UI_NAVY);
        }
        y += h + (l->kind == 'h' ? 4 : l->kind == 'v' || l->kind == 'f' || l->kind == '.' ? 9 : l->kind == '>' ?
                  (n + 1 < g->lines && g->line[n + 1].kind == 'd' ? 3 : 9) : l->kind == 'd' ? 5 : 3);
    }
    return y + (top > 0 ? top : 0) - i->y;
}

int wz_doc_height(const struct ui_paint *p, const struct wz_page *g, const struct wz_item *i, int bar)
{
    return draw_doc(p, g, i, bar ? 0 : -1, 0);
}

static void draw_row(const struct ui_paint *p, int x0, int r, int y, const struct wiz_row *q,
                     const struct wz_view *v, int here, int focus)
{
    const char *state = "", *use;
    char text[128];
    int w, sw, warn, can = wz_can_tick(q), x = x0 + 82;

    ui_tick(p, x0 + 20, y + 10, "", q->on, !can, 0, 0);
    wz_draw_device(p, x0 + 42, y + 1, q->kind);
    if (q->was) state = q->on ? "Installed" : "Will be removed";
    else if (v->again && q->on) state = "New, will be installed";
    else if (q->server == WS_WINDOWS) state = "Windows";
    else if (q->server == WS_MAKER) state = "Other maker";
    else if (v->again && q->found == WF_FOUND) state = "New";
    lstrcpyA(text, wz_device_name(q->kind));
    if (q->twin) wsprintfA(text + lstrlenA(text), " (%u)", (unsigned)q->twin);
    w = one_width(p, text, 1);
    sw = state[0] ? one_width(p, state, 0) : 0;
    if (here) {
        ui_fill(p, x - 3, y + 2, x + w + 4, y + 17, ui_sys(COLOR_HIGHLIGHT));
        if (focus) ui_dotted(p, x - 4, y + 1, x + w + 5, y + 18);
    }
    put(p, x, y + 3, text, lstrlenA(text), here ? ui_sys(COLOR_HIGHLIGHTTEXT) :
        can ? ui_sys(COLOR_WINDOWTEXT) : UI_GREY, 1, r - x - (sw ? sw + 10 : 0));
    if (sw) put(p, r - sw, y + 3, state, lstrlenA(state), UI_NAVY, 0, 0);
    warn = !can && !q->on;
    use = q->reason && q->reason < WR_REASONS ? wz_reason(q->reason) :
          q->found == WF_MISSING && !q->was ? "Not found. Plug it in, then choose Look again." : wz_device_use(q);
    put(p, x, y + 18, use, lstrlenA(use), warn ? UI_RED : ui_sys(COLOR_WINDOWTEXT), 0, r - x);
}

static void draw_list(const struct ui_paint *p, const struct wz_item *i, const struct wz_view *v,
                      const struct wiz_devices *d, int focus)
{
    static const char *const heads[] = {
        "Found on this PC (%u)", "Setup cannot detect these: tick what your PC has (%u)",
        "Not found on this PC (%u)"
    };
    struct wz_row row[WIZ_ROWS + 3];
    unsigned n = wz_list(v, d, row, WIZ_ROWS + 3), fit, at, k, count;
    int y = i->y + 4, bar, r;
    char text[128];

    fit = wz_list_fit(row, n, v->list_top, i->h - 6);
    bar = v->list_top || fit < n;
    r = i->x + i->w - (bar ? 22 : 6);
    if (bar)
        ui_scrollbar(p, i->x + i->w - 18, i->y + 2, i->y + i->h - 2, (int)v->list_top,
                     (int)(n - wz_list_most(row, n, i->h - 6)), (int)n);
    for (at = v->list_top; at < v->list_top + fit; y += wz_list_height(&row[at]), ++at) {
        if (row[at].row >= 0) {
            draw_row(p, i->x, r, y, &d->row[row[at].row], v, at == v->list_line, focus);
            continue;
        }
        for (count = 0, k = 0; k < d->rows; ++k) count += group_of(&d->row[k]) == row[at].group;
        wsprintfA(text, heads[row[at].group], count);
        if (count) {
            ui_frame(p, i->x + 6, y + 3, i->x + 15, y + 12, UI_GREY, UI_WHITE);
            ui_fill(p, i->x + 8, y + 7, i->x + 13, y + 8, UI_BLACK);
            if (v->shut[row[at].group]) ui_fill(p, i->x + 10, y + 5, i->x + 11, y + 10, UI_BLACK);
        }
        put(p, i->x + 20, y, text, lstrlenA(text), ui_sys(COLOR_WINDOWTEXT), 1, r - i->x - 20);
        if (at == v->list_line && focus)
            ui_dotted(p, i->x + 17, y - 1, i->x + 23 + one_width(p, text, 1), y + 15);
        if (!count)
            flow(p, i->x + 20, y + 18, i->w - 42, "Setup found no pad, mouse, stick, screen or game pad that RDC WinHID can serve. Plug the device in and choose Look again. If Windows has a yellow mark for it in Device Manager, restart Windows first.",
                 ui_sys(COLOR_WINDOWTEXT), 0, 1);
    }
}

static void draw_steps(const struct ui_paint *p, const struct wz_page *g)
{
    unsigned n;
    int y;

    ui_sunken(p, 8, 8, 158, 342, ui_sys(COLOR_WINDOW));
    for (n = 0, y = 16; n < g->step_count; ++n, y += 22) {
        COLORREF color = n > g->step ? UI_GREY : ui_sys(COLOR_WINDOWTEXT);

        if (n < g->step) check_mark(p, 17, y + 2);
        if (n == g->step) {
            color = ui_sys(COLOR_HIGHLIGHTTEXT);
            ui_fill(p, 12, y - 2, 154, y + 16, ui_sys(COLOR_HIGHLIGHT));
            ui_arrowhead(p, 18, y + 3, 'r', color);
        }
        put(p, 34, y, g->steps[n], lstrlenA(g->steps[n]), color, n == g->step, 118);
    }
    put(p, LX, 8, g->title, lstrlenA(g->title), ui_sys(COLOR_BTNTEXT), 1, 414);
    ui_rule(p, LX, RE, 24);
}

static void draw_item(const struct ui_paint *p, const struct wz_page *g, const struct wz_view *v,
                      const struct wiz_devices *d, const struct wz_item *i, int here, int down)
{
    int off = (i->flags & WZF_OFF) != 0, on = (i->flags & WZF_ON) != 0, x1 = i->x + i->w, y1 = i->y + i->h;
    COLORREF text = ui_sys(COLOR_BTNTEXT), window = ui_sys(COLOR_WINDOW);
    int more, run, a, b;

    switch (i->type) {
    case WZ_TEXT: flow(p, i->x, i->y, i->w, i->text, text, 0, 1); break;
    case WZ_BOLD: flow(p, i->x, i->y, i->w, i->text, text, 1, 1); break;
    case WZ_WARN: flow(p, i->x, i->y, i->w, i->text, UI_RED, i->text[0] == '!', 1); break;
    case WZ_LABEL: ui_text(p, i->x, i->y, i->text, UI_INK_TEXT, 0, i->w); break;
    case WZ_GROUP: ui_group(p, i->x, i->y, x1, y1, i->text); break;
    case WZ_TICK: ui_tick(p, i->x, i->y, i->text, on, off, here, i->w - 18); break;
    case WZ_RADIO: ui_radio(p, i->x, i->y + 1, i->text, on, off, here, i->w - 18); break;
    case WZ_BUTTON:
        ui_button(p, i->x, i->y, i->w, i->h, i->text, (i->flags & WZF_DEFAULT) != 0, off, here, down);
        break;
    case WZ_COMBO: ui_combo(p, i->x, i->y, i->w, i->text, off, here); break;
    case WZ_EDIT:
    case WZ_FOLDERS: ui_sunken(p, i->x, i->y, x1, y1, window); break;
    case WZ_LIST:
        ui_sunken(p, i->x, i->y, x1, y1, window);
        if (d) draw_list(p, i, v, d, here);
        break;
    case WZ_DOC:
        ui_sunken(p, i->x, i->y, x1, y1, window);
        more = i->id && v->doc_most > 0;
        draw_doc(p, g, i, more ? v->doc_top : -1, 1);
        if (more) ui_scrollbar(p, x1 - 18, i->y + 2, y1 - 2, v->doc_top, i->h, v->doc_most + i->h);
        if (here) ui_dotted(p, i->x + 3, i->y + 3, x1 - (more ? 19 : 3), y1 - 3);
        break;
    case WZ_BAR:
        ui_sunken(p, i->x, i->y, x1, y1, window);
        run = i->w - 6;
        a = run * (int)v->at / 100;
        b = a + run / 5;
        ui_fill(p, i->x + 3 + a, i->y + 3, i->x + 3 + (b > run ? run : b), y1 - 3, ui_sys(COLOR_HIGHLIGHT));
        break;
    }
}

void wz_draw(const struct ui_paint *p, const struct wz_page *g, const struct wz_view *v,
             const struct wiz_devices *d, WORD focus, WORD down)
{
    unsigned n;

    if (g->steps) draw_steps(p, g);
    if (g->art_x) {
        ui_sunken(p, g->art_x - 2, g->art_y - 2, g->art_x + 66, g->art_y + 66, UI_WHITE);
        wz_draw_art(p, g->art_x, g->art_y, g->art);
    }
    for (n = 0; n < g->items; ++n)
        draw_item(p, g, v, d, &g->item[n], g->item[n].id && g->item[n].id == focus,
                  down && down == g->item[n].id);
}

void wz_draw_bar(const struct ui_paint *p, const struct wz_page *g, const struct wz_view *v)
{
    unsigned n;

    for (n = 0; n < g->items; ++n)
        if (g->item[n].type == WZ_BAR) draw_item(p, g, v, NULL, &g->item[n], 0, 0);
}
