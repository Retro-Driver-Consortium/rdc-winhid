/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "uilive.h"

static void clear(void *data, unsigned size)
{
    BYTE *b = data;

    while (size--) *b++ = 0;
}

static unsigned live_kind(unsigned device)
{
    static const BYTE kind[] = { RDCH_LV_KIND_PAD, RDCH_LV_KIND_STICK, RDCH_LV_KIND_SCREEN,
                                 RDCH_LV_KIND_PEN, RDCH_LV_KIND_MOUSE, RDCH_LV_KIND_GAMEPAD,
                                 RDCH_LV_KIND_KEYBOARD, 0 };

    return kind[device];
}

void ui_live_start(struct ui_live_track *t, const struct ui_device *d, DWORD now)
{
    clear(t, sizeof(*t));
    t->answered = now;
    t->shown.state = d->live ? UL_WAITING : UL_NONE;
}

const char *ui_live_says(int state)
{
    static const char *const says[] = {
        "This driver gives no live data.", "No answer from the driver.",
        "Live data is not available to this session.", "Not connected.",
        "In use by a calibration.", "Switched off.", "Waiting for input."
    };

    return state < UL_DATA ? says[state] : "";
}

static void forget(struct ui_live *l)
{
    clear(&l->row, sizeof(l->row));
    l->trail = l->trail_next = 0;
    l->last[0] = 0;
    l->key_now = 0;
}

static void mark(struct ui_live *l, int x, int y)
{
    l->point[l->trail_next].x = (short)x;
    l->point[l->trail_next].y = (short)y;
    l->trail_next = (l->trail_next + 1) % UI_TRAIL;
    if (l->trail < UI_TRAIL) ++l->trail;
}

static int part_of(rdch_i32 v, rdch_i32 low, rdch_i32 high)
{
    rdch_u32 span, at;

    if (high <= low) return 0;
    if (v < low) v = low;
    if (v > high) v = high;
    span = (rdch_u32)high - (rdch_u32)low;
    at = (rdch_u32)v - (rdch_u32)low;
    while (span > 4000000UL) {
        span >>= 1;
        at >>= 1;
    }
    return span ? (int)(at * 1000 / span) : 0;
}

/* Where a contact is on the surface, 0 to 1000. */
static int place(const struct rdch_live_row *r, unsigned i, int *x, int *y)
{
    const struct rdch_live_contact *c = &r->c[i];

    if ((r->flags & RDCH_LV_S_SCREEN_POS) && !(c->flags & RDCH_LV_C_NO_SCREEN)) {
        *x = (int)((rdch_u32)c->screen_x * 1000 / 65535);
        *y = (int)((rdch_u32)c->screen_y * 1000 / 65535);
        return 1;
    }
    if (!(r->flags & RDCH_LV_S_RANGE)) return 0;
    *x = part_of(c->x, r->x_min, r->x_max);
    *y = part_of(c->y, r->y_min, r->y_max);
    return 1;
}

static void trail(struct ui_live *l, const struct rdch_live_row *before)
{
    const struct rdch_live_row *r = &l->row;
    int x, y;

    if (!r->contacts || !(r->c[0].flags & RDCH_LV_C_TOUCH)) return;
    if (!before->contacts || before->c[0].id != r->c[0].id ||
        !(before->c[0].flags & RDCH_LV_C_TOUCH) || before->touches != r->touches)
        mark(l, -1, 0);
    if (place(r, 0, &x, &y)) mark(l, x, y);
}

/* What the difference of two answers says. A button goes before a movement. */
static void last_action(struct ui_live *l, const struct rdch_live_row *before)
{
    static const char *const press[] = { "Click", "Right click", "Middle click", "Button 4",
                                         "Button 5" };
    static const char *const gesture[] = { NULL, "Tap", "Double tap", "Right click", "Held",
        "Two-finger tap", "Drag", "Scroll", "Zoom", "Three or four fingers" };
    const struct rdch_live_row *r = &l->row;
    const char *say = NULL;
    rdch_i32 wheel, pan;
    unsigned i;

    if (r->kind == RDCH_LV_KIND_GAMEPAD || r->kind == RDCH_LV_KIND_KEYBOARD) return;
    if (r->gesture_seq != before->gesture_seq && r->gesture && r->gesture < 10)
        say = gesture[r->gesture];
    for (i = 0; !say && i < 5; ++i)
        if (r->presses[i] != before->presses[i]) say = press[i];
    wheel = (rdch_i32)((rdch_u32)r->wheel - (rdch_u32)before->wheel);
    pan = (rdch_i32)((rdch_u32)r->pan - (rdch_u32)before->pan);
    if (!say && wheel) say = wheel > 0 ? "Scroll up" : "Scroll down";
    if (!say && pan) say = pan > 0 ? "Scroll right" : "Scroll left";
    if (!say && (r->sum_x != before->sum_x || r->sum_y != before->sum_y))
        say = r->sent_buttons ? "Drag" : "Move";
    if (say) lstrcpyA(l->last, say);
}

static int same(const struct rdch_live_row *a, const struct rdch_live_row *b)
{
    const BYTE *x = (const BYTE *)a, *y = (const BYTE *)b;
    unsigned n;

    for (n = 0; n < sizeof(*a); ++n)
        if (x[n] != y[n]) return 0;
    return 1;
}

int ui_live_answer(struct ui_live_track *t, const struct ui_device *d, const BYTE *bytes,
                   DWORD size, DWORD now)
{
    struct ui_live *l = &t->shown;
    struct rdch_live_head head;
    struct rdch_live_row row;
    unsigned i;
    int state = l->state, found = 0, lamp = l->key_now, moved = l->row.age_ms < 100;

    if (!d->live) return 0;
    if (!size || !rdch_live_head(&head, bytes, size)) {
        /* A header alone or a broken answer says nothing of the device. */
        if (now - t->answered < 1000 || state == UL_SILENT) return 0;
        forget(l);
        t->based = 0;
        l->state = UL_SILENT;
        return 1;
    }
    t->answered = now;
    if (head.flags & RDCH_LV_F_WITHHELD) {
        if (state == UL_WITHHELD) return 0;
        forget(l);
        t->based = 0;
        l->state = UL_WITHHELD;
        return 1;
    }
    for (i = 0; i < head.count && !found; ++i)
        found = rdch_live_read(&row, bytes, size, i) && row.id == d->id &&
                row.kind == live_kind(d->kind) && row.generation == d->generation;
    if (!found) {
        /* It may be one of those that did not fit. */
        if ((head.flags & RDCH_LV_F_OVERFLOW) || state == UL_GONE) return 0;
        forget(l);
        t->based = 0;
        l->state = UL_GONE;
        return 1;
    }
    if (!t->based || t->period != head.period) {
        DWORD keys = l->keys;

        forget(l);
        l->keys = keys;
        /* The keyboard's count goes on over a period that ended. */
        t->first_events = row.events - (row.kind == RDCH_LV_KIND_KEYBOARD ? keys : 0);
        t->before = row;
        t->based = 1;
        t->period = head.period;
        state = -1;
    } else {
        t->before = l->row;
    }
    l->row = row;
    l->state = row.flags & RDCH_LV_S_BUSY ? UL_BUSY : !(row.flags & RDCH_LV_S_ENABLED) ? UL_OFF :
               row.flags & RDCH_LV_S_DATA || row.contacts ? UL_DATA : UL_WAITING;
    if (row.kind == RDCH_LV_KIND_KEYBOARD) {
        l->keys = row.events - t->first_events;
        l->key_now = row.events != t->before.events;
        return state != l->state || row.events != t->before.events || lamp != l->key_now;
    }
    trail(l, &t->before);
    last_action(l, &t->before);
    /* The age grows with each answer and is not shown. */
    t->before.age_ms = row.age_ms;
    return state != l->state || moved != (row.age_ms < 100) || !same(&t->before, &row);
}

/* ---- drawing ---- */
static void number(char *out, rdch_i32 v)
{
    wsprintfA(out, "%ld", (long)v);
}

static void signed_number(char *out, rdch_i32 v)
{
    wsprintfA(out, v > 0 ? "+%ld" : "%ld", (long)v);
}

static void finger_at(const struct ui_paint *p, int x, int y, unsigned n)
{
    char digits[8];
    HGDIOBJ old;
    SIZE size;

    ui_oval(p, x - 8, y - 8, x + 9, y + 9, UI_BLACK, UI_NAVY);
    wsprintfA(digits, "%u", n);
    old = SelectObject(p->dc, p->bold);
    SetBkMode(p->dc, TRANSPARENT);
    SetTextColor(p->dc, UI_WHITE);
    if (GetTextExtentPointA(p->dc, digits, lstrlenA(digits), &size))
        TextOutA(p->dc, ui_px(x) - size.cx / 2, ui_px(y) - size.cy / 2, digits, lstrlenA(digits));
    SelectObject(p->dc, old);
}

static void contacts(const struct ui_paint *p, const struct ui_live *l, int x0, int y0, int x1,
                     int y1, int with_trail)
{
    unsigned i, k;
    int x, y, state, px = -1, py = 0;

    state = SaveDC(p->dc);
    IntersectClipRect(p->dc, ui_px(x0), ui_px(y0), ui_px(x1), ui_px(y1));
    if (with_trail)
        for (i = 0; i < l->trail; ++i) {
            k = (l->trail_next + UI_TRAIL - l->trail + i) % UI_TRAIL;
            x = l->point[k].x < 0 ? -1 : x0 + (x1 - x0) * l->point[k].x / 1000;
            y = y0 + (y1 - y0) * l->point[k].y / 1000;
            if (x >= 0 && px >= 0) ui_line(p, px, py, x, y, UI_BLUE, 1);
            px = x;
            py = y;
        }
    for (i = 0; i < l->row.contacts; ++i)
        if (place(&l->row, i, &x, &y)) {
            x = x0 + (x1 - x0) * x / 1000;
            y = y0 + (y1 - y0) * y / 1000;
            if (l->row.kind == RDCH_LV_KIND_PEN) {
                ui_line(p, x + 4, y - 4, x + 44, y - 44, UI_BLACK, 5);
                ui_line(p, x + 5, y - 5, x + 43, y - 43, UI_WHITE, 3);
                ui_oval(p, x - 4, y - 4, x + 5, y + 5, UI_NAVY,
                        l->row.c[i].flags & RDCH_LV_C_TOUCH ? UI_NAVY : UI_WHITE);
            } else {
                finger_at(p, x, y, i + 1);
            }
        }
    if (state) RestoreDC(p->dc, state);
}

static void says(const struct ui_paint *p, const struct ui_live *l, int x0, int y0, int x1, int y1)
{
    const char *say = ui_live_says(l->state);
    int h, w = x1 - x0 - 12;

    if (!*say) return;
    h = ui_para(p, 0, 0, w, say, UI_INK_FAINT, 0);
    ui_para(p, x0 + 6, y0 + (y1 - y0 - h) / 2, w, say, UI_INK_FAINT, 1);
}

static void surface(const struct ui_paint *p, const struct ui_live *l, int x0, int y0, int x1,
                    int y1, int screen, int with_trail)
{
    if (screen) {
        ui_raised(p, x0, y0, x1, y1, 0);
        x0 += 6;
        y0 += 6;
        x1 -= 6;
        y1 -= 6;
        ui_sunken(p, x0, y0, x1, y1, UI_WHITE);
        x0 += 2;
        y0 += 2;
        x1 -= 2;
        y1 -= 2;
    } else {
        ui_round(p, x0, y0, x1, y1, 5, UI_BLACK, UI_WHITE);
        if (l->row.flags & RDCH_LV_S_CLICKPAD) {
            int cx = x0 + (x1 - x0) * 6 / 10, cy = y0 + (y1 - y0) * 3 / 4;

            ui_line(p, cx, y1 - 1, cx, cy, UI_GREY, 1);
            ui_line(p, cx, cy, x1 - 1, cy, UI_GREY, 1);
        }
    }
    if (l->state == UL_DATA) contacts(p, l, x0, y0, x1, y1, with_trail);
    else says(p, l, x0, y0, x1, y1);
}

static void lamps(const struct ui_paint *p, int x, int y, int w, const char *const *names,
                  unsigned count, rdch_u32 on, const BYTE *bit)
{
    unsigned i;
    int a, b;

    for (i = 0; i < count; ++i) {
        a = x + (int)i * w / (int)count;
        b = x + (int)(i + 1) * w / (int)count;
        ui_lamp(p, a, y, b - a - (i + 1 < count ? 4 : 0), names[i], (int)(on >> bit[i] & 1));
    }
}

static const char *const three[] = { "Left", "Middle", "Right" };
static const char *const five[] = { "Left", "Middle", "Right", "4", "5" };
static const char *const five_short[] = { "Left", "Mid", "Right", "4", "5" };
static const BYTE buttons[] = { 0, 2, 1, 3, 4 };

static void last(const struct ui_paint *p, const struct ui_live *l, int x, int y, int w)
{
    char say[64];

    lstrcpyA(say, "Last seen:  ");
    lstrcatA(say, l->last[0] ? l->last : "-");
    ui_text(p, x, y, say, UI_INK_TEXT, 0, w);
}

/* A contact's place as numbers: a screen's in points, else the device's. */
static void contact_numbers(const struct rdch_live_row *r, unsigned i, char *x, char *y)
{
    const struct rdch_live_contact *c = &r->c[i];

    if ((r->flags & RDCH_LV_S_SCREEN_POS) && !(c->flags & RDCH_LV_C_NO_SCREEN)) {
        number(x, (rdch_i32)((rdch_u32)c->screen_x * (rdch_u32)GetSystemMetrics(SM_CXSCREEN) / 65536));
        number(y, (rdch_i32)((rdch_u32)c->screen_y * (rdch_u32)GetSystemMetrics(SM_CYSCREEN) / 65536));
    } else {
        number(x, c->x);
        number(y, c->y);
    }
}

/* Force where the device tells it, else the size of the contact. */
static void strength(const struct rdch_live_row *r, unsigned i, char *text)
{
    const struct rdch_live_contact *c = &r->c[i];

    if (r->flags & RDCH_LV_S_PRESSURE) number(text, c->pressure);
    else if (r->flags & RDCH_LV_S_SIZE) number(text, c->width > c->height ? c->width : c->height);
    else lstrcpyA(text, "-");
}

static void pad_or_screen(const struct ui_paint *p, const struct ui_item *i, const struct ui_live *l,
                          int screen)
{
    char x[16], y[16], line[80];
    int left = i->x + 2, wide = i->w - 4;

    surface(p, l, left + (screen ? 36 : 22), i->y, left + wide - (screen ? 36 : 22), i->y + 67,
            screen, 0);
    if (l->state == UL_DATA && l->row.contacts) {
        contact_numbers(&l->row, 0, x, y);
        if (l->row.kind == RDCH_LV_KIND_PEN) {
            char force[16];

            strength(&l->row, 0, force);
            wsprintfA(line, "X %s    Y %s    Force %s", x, y, force);
        } else {
            wsprintfA(line, "Fingers: %u    X %s    Y %s",
                      l->row.fingers ? l->row.fingers : l->row.contacts, x, y);
        }
    } else {
        lstrcpyA(line, l->row.kind == RDCH_LV_KIND_PEN ? "X -    Y -    Force -" :
                       "Fingers: 0    X -    Y -");
    }
    ui_text(p, left, i->y + 70, line, UI_INK_TEXT, 0, wide);
    if (l->row.kind == RDCH_LV_KIND_PEN) {
        static const char *const pen[] = { "Near", "Tip", "Button", "Eraser" };
        static const BYTE bit[] = { 0, 1, 2, 3 };
        rdch_u32 on = 0;

        if (l->state == UL_DATA && l->row.contacts)
            on = 1 | (l->row.c[0].flags & RDCH_LV_C_TOUCH ? 2 : 0) |
                 (l->row.hw_buttons & RDCH_LV_PEN_BARREL ? 4 : 0) |
                 (l->row.hw_buttons & RDCH_LV_PEN_ERASER ? 8 : 0);
        lamps(p, left, i->y + 86, wide, pen, 4, on, bit);
    } else {
        lamps(p, left, i->y + 86, wide, three, 3, l->row.sent_buttons, buttons);
    }
    last(p, l, left, i->y + 106, wide);
}

static void table(const struct ui_paint *p, const struct ui_live *l, int x, int y, unsigned rows,
                  int step)
{
    static const short at[] = { 14, 76, 112, 150 };
    char cell[4][16];
    unsigned i, c;
    const char *strong = l->row.flags & RDCH_LV_S_PRESSURE || !(l->row.flags & RDCH_LV_S_SIZE) ?
                         "Force" : "Size";

    ui_text(p, x, y, "Finger", UI_INK_TEXT, 1, 0);
    ui_text_right(p, x + 76, y, "X", UI_INK_TEXT, 1);
    ui_text_right(p, x + 112, y, "Y", UI_INK_TEXT, 1);
    ui_text_right(p, x + 154, y, strong, UI_INK_TEXT, 1);
    ui_rule(p, x, x + 154, y + 15);
    for (i = 0; i < rows; ++i) {
        wsprintfA(cell[0], "%u", i + 1);
        if (l->state == UL_DATA && i < l->row.contacts) {
            contact_numbers(&l->row, i, cell[1], cell[2]);
            strength(&l->row, i, cell[3]);
        } else {
            lstrcpyA(cell[1], "-");
            lstrcpyA(cell[2], "-");
            lstrcpyA(cell[3], "-");
        }
        for (c = 0; c < 4; ++c)
            ui_text_right(p, x + at[c], y + 18 + (int)i * step, cell[c], UI_INK_TEXT, 0);
    }
}

static void pad_big(const struct ui_paint *p, const struct ui_item *i, const struct ui_live *l)
{
    char line[64];
    unsigned rows = l->row.max_contacts && l->row.max_contacts < 5 ? l->row.max_contacts : 5;
    int x = i->x + 262, y = i->y + 2;

    surface(p, l, i->x, y, i->x + 250, y + 143, 0, 1);
    table(p, l, x, y, rows, 16);
    wsprintfA(line, "Fingers on the pad:  %u",
              l->state == UL_DATA ? l->row.fingers ? l->row.fingers : l->row.contacts : 0);
    ui_text(p, x, y + 108, line, UI_INK_TEXT, 0, 154);
    if (l->row.flags & RDCH_LV_S_BOX)
        ui_para(p, x, y + 122, 154, "The places are the corners of both fingers.", UI_INK_FAINT, 1);
    ui_text(p, i->x, y + 152, "Buttons pressed on the pad", UI_INK_TEXT, 0, 200);
    lamps(p, i->x, y + 168, 196, three, 3, l->row.hw_buttons, buttons);
    ui_text(p, i->x + 220, y + 152, "Buttons sent to Windows", UI_INK_TEXT, 0, 196);
    lamps(p, i->x + 220, y + 168, 196, three, 3, l->row.sent_buttons, buttons);
    last(p, l, i->x, y + 194, 410);
}

static void screen_big(const struct ui_paint *p, const struct ui_item *i, const struct ui_live *l)
{
    unsigned rows = l->row.max_contacts && l->row.max_contacts < 10 ? l->row.max_contacts : 10;
    int y = i->y + 2;

    surface(p, l, i->x, y, i->x + 250, y + 150, 1, 1);
    table(p, l, i->x + 262, y, rows, 13);
    ui_text(p, i->x, y + 158, "Buttons sent to Windows", UI_INK_TEXT, 0, 200);
    lamps(p, i->x, y + 174, 196, three, 3, l->row.sent_buttons, buttons);
    last(p, l, i->x + 212, y + 158, 204);
}

static void pen_big(const struct ui_paint *p, const struct ui_item *i, const struct ui_live *l)
{
    static const char *const pen[] = { "Near", "Tip", "Button", "Eraser" };
    static const char *const two[] = { "Left", "Right" };
    static const BYTE bit[] = { 0, 1, 2, 3 };
    static const char *const names[] = { "Pen", "X", "Y", "Force" };
    char value[4][32];
    rdch_u32 on = 0;
    int k, y = i->y + 2, x = i->x + 262, here = l->state == UL_DATA && l->row.contacts;

    surface(p, l, i->x, y, i->x + 250, y + 150, 1, 1);
    lstrcpyA(value[0], !here ? "away" : l->row.c[0].flags & RDCH_LV_C_TOUCH ? "touches" : "near");
    for (k = 1; k < 4; ++k) lstrcpyA(value[k], "-");
    if (here) {
        contact_numbers(&l->row, 0, value[1], value[2]);
        if (l->row.flags & RDCH_LV_S_PRESSURE)
            wsprintfA(value[3], "%u of %u", l->row.c[0].pressure, l->row.pressure_max);
        on = 1 | (l->row.c[0].flags & RDCH_LV_C_TOUCH ? 2 : 0) |
             (l->row.hw_buttons & RDCH_LV_PEN_BARREL ? 4 : 0) |
             (l->row.hw_buttons & RDCH_LV_PEN_ERASER ? 8 : 0);
    }
    for (k = 0; k < 4; ++k) {
        ui_text(p, x, y + 2 + 18 * k, names[k], UI_INK_TEXT, 0, 0);
        ui_text(p, x + 60, y + 2 + 18 * k, value[k], UI_INK_TEXT, 0, 94);
    }
    if (l->row.flags & RDCH_LV_S_PRESSURE)
        ui_bar(p, x, y + 76, 154, here ? l->row.c[0].pressure : 0, l->row.pressure_max);
    ui_text(p, i->x, y + 158, "On the pen", UI_INK_TEXT, 0, 0);
    lamps(p, i->x, y + 174, 236, pen, 4, on, bit);
    ui_text(p, i->x + 254, y + 158, "Buttons sent to Windows", UI_INK_TEXT, 0, 162);
    lamps(p, i->x + 254, y + 174, 162, two, 2, l->row.sent_buttons, bit);
}

static int root(DWORD v)
{
    DWORD r = 0;

    while ((r + 1) * (r + 1) <= v && r < 4000) ++r;
    return (int)r;
}

/* The vector dx, dy with full as the outer ring. */
static void round_stick(const struct ui_paint *p, int cx, int cy, int r, int dx, int dy, int full)
{
    int n = root((DWORD)(dx * dx + dy * dy)), x, y;

    if (n > full) {
        dx = dx * full / n;
        dy = dy * full / n;
    }
    x = cx + dx * (r - 6) / full;
    y = cy + dy * (r - 6) / full;
    ui_oval(p, cx - r, cy - r, cx + r + 1, cy + r + 1, UI_BLACK, UI_WHITE);
    ui_line(p, cx - r + 1, cy, cx + r, cy, UI_SILVER, 1);
    ui_line(p, cx, cy - r + 1, cx, cy + r, UI_SILVER, 1);
    ui_line(p, cx, cy, x, y, UI_NAVY, 3);
    ui_oval(p, x - 6, y - 6, x + 7, y + 7, UI_BLACK, UI_RED);
}

#define STICK_FULL 40           /* counts of one report at a hard push */
static void stick(const struct ui_paint *p, const struct ui_item *i, const struct ui_live *l,
                  int big)
{
    static const char *const way[3][3] = { { "left and up", "up", "right and up" },
        { "left", "at rest", "right" }, { "left and down", "down", "right and down" } };
    int moving = l->state == UL_DATA && l->row.age_ms < 100;
    int dx = moving ? (int)l->row.dx : 0, dy = moving ? (int)l->row.dy : 0, push, x, y = i->y;
    rdch_u32 on = l->row.flags & RDCH_LV_S_HW_BUTTONS ? l->row.hw_buttons : l->row.sent_buttons;
    char value[24];

    if (dx > 500) dx = 500;
    if (dx < -500) dx = -500;
    if (dy > 500) dy = 500;
    if (dy < -500) dy = -500;
    push = root((DWORD)(dx * dx + dy * dy));
    if (big) {
        round_stick(p, i->x + 76, y + 78, 74, dx, dy, STICK_FULL);
        x = i->x + 176;
        ui_text(p, x, y + 2, "Direction", UI_INK_TEXT, 0, 0);
        ui_text(p, x + 80, y + 2, l->state == UL_DATA ?
                way[1 + (dy > 0) - (dy < 0)][1 + (dx > 0) - (dx < 0)] : "-", UI_INK_TEXT, 0, 158);
        ui_text(p, x, y + 20, "X", UI_INK_TEXT, 0, 0);
        signed_number(value, dx);
        ui_text(p, x + 80, y + 20, value, UI_INK_TEXT, 0, 158);
        ui_text(p, x, y + 38, "Y", UI_INK_TEXT, 0, 0);
        signed_number(value, dy);
        ui_text(p, x + 80, y + 38, value, UI_INK_TEXT, 0, 158);
        ui_text(p, x, y + 62, "Push", UI_INK_TEXT, 0, 0);
        ui_bar(p, x + 80, y + 61, 158, (DWORD)push, STICK_FULL);
        ui_text(p, x, y + 92, "Buttons pressed now", UI_INK_TEXT, 0, 238);
        lamps(p, x, y + 108, 238, three, 3, on, buttons);
        if (l->state != UL_DATA)
            ui_text(p, x, y + 134, ui_live_says(l->state), UI_INK_FAINT, 0, 238);
        last(p, l, i->x, y + 166, 410);
        return;
    }
    round_stick(p, i->x + 42, y + 41, 36, dx, dy, STICK_FULL);
    x = i->x + 90;
    signed_number(value, dx);
    ui_text(p, x, y + 3, "X", UI_INK_TEXT, 0, 0);
    ui_text(p, x + 14, y + 3, value, UI_INK_TEXT, 0, 32);
    signed_number(value, dy);
    ui_text(p, x + 48, y + 3, "Y", UI_INK_TEXT, 0, 0);
    ui_text(p, x + 62, y + 3, value, UI_INK_TEXT, 0, 32);
    ui_text(p, x, y + 21, "Push", UI_INK_TEXT, 0, 0);
    ui_bar(p, x, y + 36, 98, (DWORD)push, STICK_FULL);
    if (l->state != UL_DATA)
        ui_para(p, x, y + 54, 98, ui_live_says(l->state), UI_INK_FAINT, 1);
    lamps(p, i->x + 2, y + 84, i->w - 4, three, 3, on, buttons);
    last(p, l, i->x + 2, y + 105, i->w - 4);
}

static void mouse_picture(const struct ui_paint *p, int x, int y, int s, rdch_u32 on)
{
    ui_round(p, x, y, x + 44 * s, y + 66 * s, 14 * s, UI_BLACK, UI_WHITE);
    if (on & 1) ui_round(p, x + 2, y + 2, x + 22 * s, y + 26 * s, 9 * s, UI_NAVY, UI_NAVY);
    if (on & 2) ui_round(p, x + 22 * s, y + 2, x + 44 * s - 2, y + 26 * s, 9 * s, UI_NAVY, UI_NAVY);
    ui_line(p, x, y + 26 * s, x + 44 * s, y + 26 * s, UI_BLACK, 1);
    ui_line(p, x + 22 * s, y, x + 22 * s, y + 26 * s, UI_BLACK, 1);
    ui_round(p, x + 19 * s, y + 7 * s, x + 26 * s, y + 20 * s, 3, UI_BLACK,
             on & 4 ? UI_NAVY : UI_SILVER);
}

static void mouse(const struct ui_paint *p, const struct ui_item *i, const struct ui_live *l,
                  int big)
{
    int here = l->state == UL_DATA && l->row.age_ms < 100, x, y = i->y;
    rdch_u32 on = l->row.flags & RDCH_LV_S_HW_BUTTONS ? l->row.hw_buttons : l->row.sent_buttons;
    char dx[16], dy[16], line[64];
    rdch_i32 wheel = l->row.wheel;

    signed_number(dx, here ? l->row.dx : 0);
    signed_number(dy, here ? l->row.dy : 0);
    if (wheel) wsprintfA(line, wheel > 0 ? "%ld up" : "%ld down", (long)(wheel > 0 ? wheel : -wheel));
    else lstrcpyA(line, "-");
    if (big) {
        mouse_picture(p, i->x + 34, y + 6, 2, on);
        x = i->x + 176;
        ui_text(p, x, y + 6, "Movement X", UI_INK_TEXT, 0, 0);
        ui_text(p, x + 110, y + 6, dx, UI_INK_TEXT, 0, 120);
        ui_text(p, x, y + 24, "Movement Y", UI_INK_TEXT, 0, 0);
        ui_text(p, x + 110, y + 24, dy, UI_INK_TEXT, 0, 120);
        ui_text(p, x, y + 42, "Wheel, in steps", UI_INK_TEXT, 0, 0);
        ui_text(p, x + 110, y + 42, line, UI_INK_TEXT, 0, 120);
        ui_text(p, x, y + 86, "Buttons pressed now", UI_INK_TEXT, 0, 238);
        lamps(p, x, y + 102, 238, five, 5, on, buttons);
        last(p, l, x, y + 128, 238);
        if (l->state != UL_DATA)
            ui_text(p, x, y + 146, ui_live_says(l->state), UI_INK_FAINT, 0, 238);
        return;
    }
    mouse_picture(p, i->x + 8, y + 4, 1, on);
    x = i->x + 68;
    ui_text(p, x, y + 6, "X", UI_INK_TEXT, 0, 0);
    ui_text(p, x + 14, y + 6, dx, UI_INK_TEXT, 0, 36);
    ui_text(p, x + 52, y + 6, "Y", UI_INK_TEXT, 0, 0);
    ui_text(p, x + 66, y + 6, dy, UI_INK_TEXT, 0, 36);
    ui_text(p, x, y + 24, "Wheel:", UI_INK_TEXT, 0, 0);
    ui_text(p, x + 42, y + 24, line, UI_INK_TEXT, 0, 78);
    if (l->state != UL_DATA)
        ui_para(p, x, y + 42, 118, ui_live_says(l->state), UI_INK_FAINT, 1);
    lamps(p, i->x + 2, y + 78, i->w - 4, five_short, 5, on, buttons);
    last(p, l, i->x + 2, y + 100, i->w - 4);
}

static void hat(const struct ui_paint *p, int x, int y, rdch_u16 pov)
{
    static const struct {
        BYTE x, y;
        char way;
        WORD from, to;
    } key[] = { { 18, 0, 'u', 29250, 6750 }, { 36, 16, 'r', 2250, 15750 },
                { 18, 32, 'd', 11250, 24750 }, { 0, 16, 'l', 20250, 33750 } };
    int i, on;

    for (i = 0; i < 4; ++i) {
        on = pov != RDCH_LV_POV_CENTRED &&
             (key[i].from > key[i].to ? pov >= key[i].from || pov <= key[i].to :
                                        pov >= key[i].from && pov <= key[i].to);
        ui_frame(p, x + key[i].x, y + key[i].y, x + key[i].x + 16, y + key[i].y + 16, UI_BLACK,
                 on ? UI_NAVY : UI_WHITE);
        ui_arrowhead(p, x + key[i].x + 5, y + key[i].y + 6, key[i].way, on ? UI_WHITE : UI_BLACK);
    }
}

/* Windows' axes; which is which follows from the layout of the pad. */
static void game(const struct ui_paint *p, const struct ui_item *i, const struct ui_live *l,
                 const struct ui_view *v, int big)
{
    static const char *const twelve[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11",
                                          "12", "13", "14", "15", "16" };
    static const BYTE bit[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    const struct ui_store *s = v->model->device[v->device].store == UI_NO_STORE ? NULL :
                               &v->model->store[v->model->device[v->device].store];
    DWORD layout = s ? s->loaded[U_LAYOUT] : 0;
    const rdch_u16 *a = l->row.axes;
    int here = l->state == UL_DATA, y = i->y, k, dx[4];
    unsigned right_x = layout == 1 ? 2 : 4, right_y = layout == 1 ? 3 : 5;
    DWORD z = 0, z2 = 0;
    char value[24];

    for (k = 0; k < 4; ++k) dx[k] = 0;
    if (here) {
        dx[0] = ((int)a[0] - 32768) / 328;
        dx[1] = ((int)a[1] - 32768) / 328;
        if (l->row.axis_mask >> right_x & 1) dx[2] = ((int)a[right_x] - 32768) / 328;
        if (l->row.axis_mask >> right_y & 1) dx[3] = ((int)a[right_y] - 32768) / 328;
        if (layout == 0) {
            /* One axis for both, the middle at rest. */
            if (a[2] > 32768) z = ((DWORD)a[2] - 32768) * 2;
            else z2 = (32768 - (DWORD)a[2]) * 2;
        } else if (layout == 2) {
            z = a[2];
            z2 = a[3];
        }
    }
    if (!big) {
        round_stick(p, i->x + 42, y + 42, 34, dx[0], dx[1], 100);
        round_stick(p, i->x + 148, y + 42, 34, dx[2], dx[3], 100);
        ui_text(p, i->x + 2, y + 83, "Triggers", UI_INK_TEXT, 0, 48);
        ui_bar(p, i->x + 54, y + 82, 62, z, 65535);
        ui_bar(p, i->x + 124, y + 82, 62, z2, 65535);
        lamps(p, i->x + 2, y + 103, i->w - 4, twelve, 6, l->row.hw_buttons, bit);
        lamps(p, i->x + 2, y + 123, i->w - 4, twelve + 6, 6, l->row.hw_buttons, bit + 6);
        return;
    }
    ui_text_center(p, i->x + 52, y + 2, "Left stick", UI_INK_TEXT, 110);
    ui_text_center(p, i->x + 176, y + 2, "Right stick", UI_INK_TEXT, 110);
    round_stick(p, i->x + 52, y + 58, 38, dx[0], dx[1], 100);
    round_stick(p, i->x + 176, y + 58, 38, dx[2], dx[3], 100);
    for (k = 0; k < 4; ++k) {
        wsprintfA(value, k & 1 ? "Y %d%%" : "X %d%%", dx[k]);
        ui_text_center(p, i->x + (k < 2 ? 52 : 176), y + (k & 1 ? 117 : 102), value, UI_INK_TEXT, 90);
    }
    if (layout == 1) {
        ui_para(p, i->x + 252, y + 2, 164, "The triggers are buttons with four axes.", UI_INK_FAINT, 1);
    } else {
        ui_text(p, i->x + 252, y + 2, "Left trigger", UI_INK_TEXT, 0, 120);
        ui_bar(p, i->x + 252, y + 18, 164, z, 65535);
        ui_text(p, i->x + 252, y + 42, "Right trigger", UI_INK_TEXT, 0, 120);
        ui_bar(p, i->x + 252, y + 58, 164, z2, 65535);
    }
    ui_text(p, i->x + 252, y + 86, "Cross", UI_INK_TEXT, 0, 0);
    hat(p, i->x + 316, y + 80, here ? l->row.pov : RDCH_LV_POV_CENTRED);
    ui_text(p, i->x, y + 144, "Buttons, as Windows counts them", UI_INK_TEXT, 0, 230);
    if (!here) ui_text(p, i->x + 240, y + 144, ui_live_says(l->state), UI_INK_FAINT, 0, 176);
    lamps(p, i->x, y + 160, 416, twelve, 8, l->row.hw_buttons, bit);
    lamps(p, i->x, y + 182, 416, twelve + 8, 8, l->row.hw_buttons, bit + 8);
}

static void keys(const struct ui_paint *p, const struct ui_item *i, const struct ui_live *l)
{
    int r, c, x = i->x, y = i->y + 2;
    char count[16];

    ui_round(p, x, y, x + 260, y + 92, 5, UI_BLACK, UI_WHITE);
    for (r = 0; r < 4; ++r)
        for (c = 0; c < 14 - r; ++c)
            ui_frame(p, x + 8 + r * 6 + c * 17, y + 8 + 16 * r, x + 22 + r * 6 + c * 17,
                     y + 21 + 16 * r, UI_GREY, UI_SILVER);
    ui_frame(p, x + 68, y + 73, x + 191, y + 85, UI_GREY, UI_SILVER);
    x += 280;
    ui_text(p, x, y + 2, "Keys arrive", UI_INK_TEXT, 0, 130);
    ui_lamp(p, x, y + 18, 60, "Now", l->key_now);
    if (l->state < UL_WAITING) {
        ui_para(p, x, y + 44, 130, ui_live_says(l->state), UI_INK_FAINT, 1);
        return;
    }
    ui_text(p, x, y + 44, "Count since you", UI_INK_TEXT, 0, 130);
    ui_text(p, x, y + 57, "opened this page:", UI_INK_TEXT, 0, 130);
    wsprintfA(count, "%lu", l->keys);
    ui_text(p, x, y + 74, count, UI_INK_TEXT, 1, 130);
}

/* The crosses of the alignment test, in 96ths from the left top of its area. */
static const short align_x[] = { 26, 126, 226 }, align_y[] = { 14, 58 };

static void align(const struct ui_paint *p, const struct ui_item *i, const struct ui_view *v)
{
    int x, y, a, b, best = 0, bx = 0, by = 0, d;
    char line[64];

    ui_sunken(p, i->x, i->y, i->x + 252, i->y + 74, ui_sys(COLOR_WINDOW));
    for (a = 0; a < 3; ++a)
        for (b = 0; b < 2; ++b) {
            x = align_x[a];
            y = align_y[b];
            ui_line(p, i->x + x - 5, i->y + y, i->x + x + 6, i->y + y, UI_RED, 1);
            ui_line(p, i->x + x, i->y + y - 5, i->x + x, i->y + y + 6, UI_RED, 1);
            d = (v->align_x - x) * (v->align_x - x) + (v->align_y - y) * (v->align_y - y);
            if ((!a && !b) || d < best) {
                best = d;
                bx = x;
                by = y;
            }
        }
    ui_para(p, i->x + 262, i->y + 2, i->w - 262,
            "Touch a cross. The dot shows where the pointer came.", UI_INK_TEXT, 1);
    if (!v->aligned) return;
    ui_oval(p, i->x + v->align_x - 3, i->y + v->align_y - 3, i->x + v->align_x + 4,
            i->y + v->align_y + 4, UI_NAVY, UI_NAVY);
    a = v->align_x - bx;
    b = v->align_y - by;
    wsprintfA(line, "Off by:  %d across, %d down", a, b);
    ui_text(p, i->x + 262, i->y + 56, line, UI_INK_TEXT, 0, i->w - 262);
}

static void port(const struct ui_paint *p, const struct ui_item *i, const struct ui_view *v,
                 const struct ui_live *l)
{
    const struct ui_device *d = &v->model->device[v->device];
    char line[64];

    wsprintfA(line, "Data arrives:  %s", l->state == UL_DATA ? "yes" : "no");
    ui_text(p, i->x + 2, i->y + 2, line, UI_INK_TEXT, 0, i->w - 4);
    wsprintfA(line, "Touches so far:  %lu", l->state == UL_DATA ? l->row.touches : 0UL);
    ui_text(p, i->x + 2, i->y + 19, line, UI_INK_TEXT, 0, i->w - 4);
    ui_text(p, i->x + 2, i->y + 36, d->calibrated ? "Calibrated:  yes" : "Calibrated:  no",
            UI_INK_TEXT, 0, i->w - 4);
    if (l->state != UL_DATA)
        ui_text(p, i->x + 2, i->y + 53, ui_live_says(l->state), UI_INK_FAINT, 0, i->w - 4);
}

void ui_draw_live(const struct ui_paint *p, const struct ui_item *i, const struct ui_view *v,
                  const struct ui_live *l)
{
    switch (i->value) {
    case LV_PAD: pad_or_screen(p, i, l, 0); break;
    case LV_PAD_BIG: pad_big(p, i, l); break;
    case LV_STICK: stick(p, i, l, 0); break;
    case LV_STICK_BIG: stick(p, i, l, 1); break;
    case LV_SCREEN: case LV_PEN: pad_or_screen(p, i, l, 1); break;
    case LV_SCREEN_BIG: screen_big(p, i, l); break;
    case LV_PEN_BIG: pen_big(p, i, l); break;
    case LV_MOUSE: mouse(p, i, l, 0); break;
    case LV_MOUSE_BIG: mouse(p, i, l, 1); break;
    case LV_GAME: game(p, i, l, v, 0); break;
    case LV_GAME_BIG: game(p, i, l, v, 1); break;
    case LV_KEYS: keys(p, i, l); break;
    case LV_ALIGN: align(p, i, v); break;
    case LV_PORT: port(p, i, v, l); break;
    }
}
