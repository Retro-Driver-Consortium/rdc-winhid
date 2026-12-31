/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "uikit.h"

int ui_dpi = 96;
DWORD (*ui_colors)(int);
const char *ui_face_name;

DWORD ui_sys(int which)
{
    return ui_colors ? ui_colors(which) : GetSysColor(which);
}

int ui_px(int v)
{
    return v >= 0 ? (v * ui_dpi + 48) / 96 : -((-v * ui_dpi + 48) / 96);
}

int ui_unpx(int v)
{
    return v >= 0 ? (v * 96 + ui_dpi / 2) / ui_dpi : -((-v * 96 + ui_dpi / 2) / ui_dpi);
}

static HFONT make_font(const char *face, int height, int weight)
{
    return CreateFontA(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, ANSI_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                       VARIABLE_PITCH | FF_SWISS, face);
}

int ui_fonts(HDC dc, int dpi, HFONT *font, HFONT *bold)
{
    DWORD version = GetVersion();
    const char *face = ui_face_name ? ui_face_name : !(version & 0x80000000UL) && LOBYTE(LOWORD(version)) >= 5 ? "Tahoma" :
                       "MS Sans Serif";
    int height = (11 * dpi + 48) / 96;

    (void)dc;
    *font = make_font(face, height, FW_NORMAL);
    *bold = make_font(face, height, FW_BOLD);
    return *font && *bold;
}

COLORREF ui_face(void)
{
    return ui_sys(COLOR_BTNFACE);
}

static COLORREF ink(enum ui_ink kind)
{
    COLORREF grey;

    switch (kind) {
    case UI_INK_GREY:
        grey = ui_sys(COLOR_GRAYTEXT);
        /* 0 where the display has no grey to give. */
        return grey || !ui_face() ? grey : ui_sys(COLOR_BTNTEXT);
    case UI_INK_WARN: return UI_RED;
    case UI_INK_CHOSEN: return ui_sys(COLOR_HIGHLIGHTTEXT);
    case UI_INK_FAINT: return UI_GREY;
    }
    return ui_sys(COLOR_BTNTEXT);
}

/* The text without its & and where the underlined letter starts, -1 none. */
#define UI_LONGEST 400
static int plain(const char *text, char *out)
{
    int n = 0, mark = -1;

    for (; *text && n < UI_LONGEST - 1; ++text) {
        if (*text == '&' && text[1] && mark < 0) {
            mark = n;
            continue;
        }
        out[n++] = *text;
    }
    out[n] = 0;
    return mark;
}

static int measure(const struct ui_paint *p, const char *text, int length, int bold)
{
    HGDIOBJ old = SelectObject(p->dc, bold ? p->bold : p->font);
    SIZE size;

    if (!GetTextExtentPointA(p->dc, text, length, &size)) size.cx = 7 * length;
    SelectObject(p->dc, old);
    return size.cx;
}

int ui_text_width(const struct ui_paint *p, const char *text, int bold)
{
    char out[UI_LONGEST];

    plain(text, out);
    return ui_unpx(measure(p, out, lstrlenA(out), bold));
}

static void put(const struct ui_paint *p, int x, int y, const char *text, int length, int mark,
                COLORREF color, int bold)
{
    HGDIOBJ old = SelectObject(p->dc, bold ? p->bold : p->font);
    HGDIOBJ pen, before;
    SIZE a, b;

    SetBkMode(p->dc, TRANSPARENT);
    SetTextColor(p->dc, color);
    TextOutA(p->dc, x, y, text, length);
    if (mark >= 0 && mark < length && GetTextExtentPointA(p->dc, text, mark, &a) &&
        GetTextExtentPointA(p->dc, text + mark, 1, &b)) {
        pen = CreatePen(PS_SOLID, 1, color);
        if (pen) {
            before = SelectObject(p->dc, pen);
            MoveToEx(p->dc, x + (mark ? a.cx : 0), y + ui_px(12), NULL);
            LineTo(p->dc, x + (mark ? a.cx : 0) + b.cx - 1, y + ui_px(12));
            SelectObject(p->dc, before);
            DeleteObject(pen);
        }
    }
    SelectObject(p->dc, old);
}

/* x in device pixels. */
static void text_at(const struct ui_paint *p, int x, int y, const char *text, enum ui_ink kind,
                    int bold, int room)
{
    char out[UI_LONGEST];
    int mark = plain(text, out), length = lstrlenA(out), top = ui_px(y);

    if (p->seen)
        p->seen(p->context, out, x, top, measure(p, out, length, bold), ui_px(UI_LINE),
                room ? ui_px(room) : 0);
    /* A name of the device can be longer than its place. */
    while (room && length > 1 && measure(p, out, length, bold) > ui_px(room)) --length;
    if (kind == UI_INK_GREY && ui_sys(COLOR_BTNHIGHLIGHT) != ui_face())
        put(p, x + 1, top + 1, out, length, mark, ui_sys(COLOR_BTNHIGHLIGHT), bold);
    put(p, x, top, out, length, mark, ink(kind), bold);
}

void ui_text(const struct ui_paint *p, int x, int y, const char *text, enum ui_ink kind, int bold,
             int room)
{
    text_at(p, ui_px(x), y, text, kind, bold, room);
}

void ui_text_right(const struct ui_paint *p, int x, int y, const char *text, enum ui_ink kind,
                   int bold)
{
    char out[UI_LONGEST];

    plain(text, out);
    text_at(p, ui_px(x) - measure(p, out, lstrlenA(out), bold), y, text, kind, bold, 0);
}

void ui_text_center(const struct ui_paint *p, int x, int y, const char *text, enum ui_ink kind,
                    int room)
{
    char out[UI_LONGEST];

    plain(text, out);
    text_at(p, ui_px(x) - measure(p, out, lstrlenA(out), 0) / 2, y, text, kind, 0, room);
}

int ui_para(const struct ui_paint *p, int x, int y, int w, const char *text, enum ui_ink kind,
            int draw)
{
    char line[UI_LONGEST];
    int top = y, n, fits, room = ui_px(w);

    while (*text) {
        for (n = fits = 0; ; ++n) {
            if (text[n] && text[n] != ' ' && text[n] != '\n') continue;
            if (n >= UI_LONGEST - 1 || (fits && measure(p, text, n, 0) > room)) break;
            fits = n;
            if (!text[n] || text[n] == '\n') break;
        }
        if (fits >= UI_LONGEST) fits = UI_LONGEST - 1;
        /* Setup links this without a C runtime: no memcpy. */
        for (n = 0; n < fits; ++n) line[n] = text[n];
        line[fits] = 0;
        if (draw) ui_text(p, x, y, line, kind, 0, w);
        y += UI_LINE;
        text += fits;
        if (*text) ++text;
    }
    return y - top;
}

/* ---- shapes ---- */
void ui_fill(const struct ui_paint *p, int x0, int y0, int x1, int y1, COLORREF color)
{
    HBRUSH brush;
    RECT r;

    r.left = ui_px(x0);
    r.top = ui_px(y0);
    r.right = ui_px(x1);
    r.bottom = ui_px(y1);
    if (r.right <= r.left || r.bottom <= r.top) return;
    brush = CreateSolidBrush(color);
    if (!brush) return;
    FillRect(p->dc, &r, brush);
    DeleteObject(brush);
}

struct ink {
    HGDIOBJ pen, brush, old_pen, old_brush;
};

static void begin(const struct ui_paint *p, struct ink *i, COLORREF line, int width, COLORREF fill)
{
    i->pen = CreatePen(PS_SOLID, width > 1 ? ui_px(width) : 1, line);
    i->brush = CreateSolidBrush(fill);
    i->old_pen = SelectObject(p->dc, i->pen ? i->pen : GetStockObject(BLACK_PEN));
    i->old_brush = SelectObject(p->dc, i->brush ? i->brush : GetStockObject(WHITE_BRUSH));
}

static void end(const struct ui_paint *p, struct ink *i)
{
    SelectObject(p->dc, i->old_pen);
    SelectObject(p->dc, i->old_brush);
    if (i->pen) DeleteObject(i->pen);
    if (i->brush) DeleteObject(i->brush);
}

void ui_frame(const struct ui_paint *p, int x0, int y0, int x1, int y1, COLORREF line,
              COLORREF fill)
{
    struct ink i;

    begin(p, &i, line, 1, fill);
    Rectangle(p->dc, ui_px(x0), ui_px(y0), ui_px(x1), ui_px(y1));
    end(p, &i);
}

void ui_oval(const struct ui_paint *p, int x0, int y0, int x1, int y1, COLORREF line,
             COLORREF fill)
{
    struct ink i;

    begin(p, &i, line, 1, fill);
    Ellipse(p->dc, ui_px(x0), ui_px(y0), ui_px(x1), ui_px(y1));
    end(p, &i);
}

void ui_round(const struct ui_paint *p, int x0, int y0, int x1, int y1, int r, COLORREF line,
              COLORREF fill)
{
    struct ink i;

    begin(p, &i, line, 1, fill);
    RoundRect(p->dc, ui_px(x0), ui_px(y0), ui_px(x1), ui_px(y1), ui_px(2 * r), ui_px(2 * r));
    end(p, &i);
}

void ui_line(const struct ui_paint *p, int x0, int y0, int x1, int y1, COLORREF color, int width)
{
    struct ink i;

    begin(p, &i, color, width, color);
    MoveToEx(p->dc, ui_px(x0), ui_px(y0), NULL);
    LineTo(p->dc, ui_px(x1), ui_px(y1));
    end(p, &i);
}

void ui_poly(const struct ui_paint *p, const short *xy, unsigned points, int dx, int dy,
             COLORREF line, COLORREF fill)
{
    POINT at[16];
    struct ink i;
    unsigned n;

    for (n = 0; n < points && n < 16; ++n) {
        at[n].x = ui_px(dx + xy[2 * n]);
        at[n].y = ui_px(dy + xy[2 * n + 1]);
    }
    begin(p, &i, line, 1, fill);
    Polygon(p->dc, at, (int)n);
    end(p, &i);
}

/* Two lines of a rectangle in device pixels, set in by inset. */
static void edge(const struct ui_paint *p, int x0, int y0, int x1, int y1, int inset, COLORREF tl,
                 COLORREF br)
{
    HBRUSH a = CreateSolidBrush(tl), b = CreateSolidBrush(br);
    RECT r;
    int l = ui_px(x0) + inset, t = ui_px(y0) + inset, rr = ui_px(x1) - inset, bb = ui_px(y1) - inset;

    if (a && b) {
        r.left = l; r.top = t; r.right = rr; r.bottom = t + 1;
        FillRect(p->dc, &r, a);
        r.right = l + 1; r.bottom = bb;
        FillRect(p->dc, &r, a);
        r.left = l; r.top = bb - 1; r.right = rr;
        FillRect(p->dc, &r, b);
        r.left = rr - 1; r.top = t;
        FillRect(p->dc, &r, b);
    }
    if (a) DeleteObject(a);
    if (b) DeleteObject(b);
}

static COLORREF dark(void)
{
    return ui_sys(COLOR_BTNSHADOW) == UI_GREY ? UI_BLACK : RGB(0x71, 0x6f, 0x64);
}

void ui_sunken(const struct ui_paint *p, int x0, int y0, int x1, int y1, COLORREF fill)
{
    ui_fill(p, x0, y0, x1, y1, fill);
    edge(p, x0, y0, x1, y1, 0, ui_sys(COLOR_BTNSHADOW), ui_sys(COLOR_BTNHIGHLIGHT));
    edge(p, x0, y0, x1, y1, 1, dark(), ui_face());
}

void ui_raised(const struct ui_paint *p, int x0, int y0, int x1, int y1, int down)
{
    COLORREF hi = ui_sys(COLOR_BTNHIGHLIGHT), low = ui_sys(COLOR_BTNSHADOW);

    ui_fill(p, x0, y0, x1, y1, ui_face());
    if (down) {
        edge(p, x0, y0, x1, y1, 0, dark(), dark());
        edge(p, x0, y0, x1, y1, 1, low, low);
    } else {
        edge(p, x0, y0, x1, y1, 0, hi, dark());
        edge(p, x0, y0, x1, y1, 1, ui_face(), low);
    }
}

void ui_etched(const struct ui_paint *p, int x0, int y0, int x1, int y1)
{
    COLORREF hi = ui_sys(COLOR_BTNHIGHLIGHT), low = ui_sys(COLOR_BTNSHADOW);

    edge(p, x0, y0, x1, y1, 0, low, hi);
    edge(p, x0, y0, x1, y1, 1, hi, low);
}

void ui_rule(const struct ui_paint *p, int x0, int x1, int y)
{
    ui_line(p, x0, y, x1, y, ui_sys(COLOR_BTNSHADOW), 1);
    y = ui_px(y) + 1;
    {
        struct ink i;

        begin(p, &i, ui_sys(COLOR_BTNHIGHLIGHT), 1, 0);
        MoveToEx(p->dc, ui_px(x0), y, NULL);
        LineTo(p->dc, ui_px(x1), y);
        end(p, &i);
    }
}

void ui_dotted(const struct ui_paint *p, int x0, int y0, int x1, int y1)
{
    int l = ui_px(x0), t = ui_px(y0), r = ui_px(x1) - 1, b = ui_px(y1) - 1, x, y;

    for (x = l; x <= r; ++x) {
        if (!((x + t) & 1)) SetPixel(p->dc, x, t, UI_BLACK);
        if (!((x + b) & 1)) SetPixel(p->dc, x, b, UI_BLACK);
    }
    for (y = t; y <= b; ++y) {
        if (!((l + y) & 1)) SetPixel(p->dc, l, y, UI_BLACK);
        if (!((r + y) & 1)) SetPixel(p->dc, r, y, UI_BLACK);
    }
}

void ui_arrowhead(const struct ui_paint *p, int x, int y, char way, COLORREF color)
{
    static const short down[] = { 0, 0, 6, 0, 3, 3 }, up[] = { 0, 3, 6, 3, 3, 0 };
    static const short right[] = { 0, 0, 0, 6, 3, 3 }, left[] = { 3, 0, 3, 6, 0, 3 };

    ui_poly(p, way == 'd' ? down : way == 'u' ? up : way == 'r' ? right : left, 3, x, y, color,
            color);
}

/* ---- controls ---- */
void ui_button(const struct ui_paint *p, int x, int y, int w, int h, const char *text,
               int is_default, int off, int focus, int down)
{
    if (is_default) {
        edge(p, x, y, x + w, y + h, 0, UI_BLACK, UI_BLACK);
        ui_raised(p, x + 1, y + 1, x + w - 1, y + h - 1, down);
    } else {
        ui_raised(p, x, y, x + w, y + h, down);
    }
    ui_text_center(p, x + w / 2 + (down != 0), y + (h - UI_LINE) / 2 + (down != 0), text,
                   off ? UI_INK_GREY : UI_INK_TEXT, w - 8);
    if (focus) ui_dotted(p, x + 4, y + 4, x + w - 4, y + h - 4);
}

static void label(const struct ui_paint *p, int x, int y, const char *text, int off, int focus,
                  int room)
{
    ui_text(p, x, y, text, off ? UI_INK_GREY : UI_INK_TEXT, 0, room);
    if (focus) ui_dotted(p, x - 2, y - 1, x + ui_text_width(p, text, 0) + 2, y + 14);
}

void ui_tick(const struct ui_paint *p, int x, int y, const char *text, int on, int off, int focus,
             int room)
{
    COLORREF color = off ? UI_GREY : UI_BLACK;

    ui_sunken(p, x, y, x + 13, y + 13, off ? ui_face() : ui_sys(COLOR_WINDOW));
    if (on) {
        ui_line(p, x + 3, y + 5, x + 5, y + 7, color, 2);
        ui_line(p, x + 5, y + 7, x + 9, y + 3, color, 2);
        ui_line(p, x + 3, y + 6, x + 5, y + 8, color, 2);
        ui_line(p, x + 5, y + 8, x + 9, y + 4, color, 2);
    }
    label(p, x + 18, y, text, off, focus, room);
}

void ui_radio(const struct ui_paint *p, int x, int y, const char *text, int on, int off, int focus,
              int room)
{
    ui_oval(p, x, y, x + 12, y + 12, ui_sys(COLOR_BTNSHADOW),
            off ? ui_face() : ui_sys(COLOR_WINDOW));
    ui_oval(p, x + 1, y + 1, x + 11, y + 11, off ? UI_GREY : UI_BLACK,
            off ? ui_face() : ui_sys(COLOR_WINDOW));
    if (on) ui_oval(p, x + 4, y + 4, x + 8, y + 8, off ? UI_GREY : UI_BLACK, off ? UI_GREY : UI_BLACK);
    label(p, x + 18, y - 1, text, off, focus, room);
}

void ui_combo(const struct ui_paint *p, int x, int y, int w, const char *text, int off, int focus)
{
    ui_sunken(p, x, y, x + w, y + 21, off ? ui_face() : ui_sys(COLOR_WINDOW));
    ui_raised(p, x + w - 18, y + 2, x + w - 2, y + 19, 0);
    ui_arrowhead(p, x + w - 14, y + 8, 'd', off ? UI_GREY : UI_BLACK);
    if (focus) ui_fill(p, x + 3, y + 3, x + w - 19, y + 18, ui_sys(COLOR_HIGHLIGHT));
    ui_text(p, x + 5, y + 4, text, focus ? UI_INK_CHOSEN : off ? UI_INK_GREY : UI_INK_TEXT, 0,
            w - 26);
}

int ui_thumb(int x, int w, int position, int steps)
{
    return x + 5 + (steps > 0 ? (w - 21) * position / steps : 0);
}

int ui_slide(int x, int w, int at, int steps)
{
    int run = w - 21;
    int position = run > 0 ? ((at - x - 10) * steps + run / 2) / run : 0;

    return position < 0 ? 0 : position > steps ? steps : position;
}

void ui_slider(const struct ui_paint *p, int x, int y, int w, int position, int steps,
               const char *low, const char *high, int off, int focus)
{
    int at = ui_thumb(x, w, position, steps), i, mark;

    ui_fill(p, x + 5, y + 8, x + w - 5, y + 12, ui_sys(COLOR_BTNHIGHLIGHT));
    ui_fill(p, x + 5, y + 8, x + w - 6, y + 11, ui_sys(COLOR_BTNSHADOW));
    if (!off) ui_fill(p, x + 6, y + 9, x + w - 6, y + 10, UI_BLACK);
    for (i = 0; i <= 10; ++i) {
        mark = x + 10 + i * (w - 21) / 10;
        ui_line(p, mark, y + 22, mark, y + 25, ui_sys(COLOR_BTNSHADOW), 1);
    }
    ui_raised(p, at, y + 1, at + 11, y + 20, 0);
    if (focus) ui_dotted(p, x, y - 1, x + w, y + 27);
    ui_text(p, x + 2, y + 28, low, off ? UI_INK_GREY : UI_INK_TEXT, 0, 0);
    ui_text_right(p, x + w - 2, y + 28, high, off ? UI_INK_GREY : UI_INK_TEXT, 0);
}

void ui_group(const struct ui_paint *p, int x0, int y0, int x1, int y1, const char *text)
{
    ui_etched(p, x0, y0 + 6, x1, y1);
    ui_fill(p, x0 + 7, y0, x0 + 13 + ui_text_width(p, text, 1), y0 + 13, ui_face());
    ui_text(p, x0 + 10, y0, text, UI_INK_TEXT, 1, x1 - x0 - 16);
}

void ui_lamp(const struct ui_paint *p, int x, int y, int w, const char *text, int on)
{
    ui_frame(p, x, y, x + w, y + 17, UI_BLACK, on ? UI_NAVY : UI_WHITE);
    if (on) {
        /* White on the dark ground whatever the chosen colours are. */
        char out[UI_LONGEST];
        int at, top = ui_px(y + 2);

        plain(text, out);
        at = ui_px(x + w / 2) - measure(p, out, lstrlenA(out), 0) / 2;
        if (p->seen)
            p->seen(p->context, out, at, top, measure(p, out, lstrlenA(out), 0), ui_px(UI_LINE),
                    ui_px(w - 4));
        put(p, at, top, out, lstrlenA(out), -1, UI_WHITE, 0);
    } else {
        ui_text_center(p, x + w / 2, y + 2, text, UI_INK_FAINT, w - 4);
    }
}

void ui_bar(const struct ui_paint *p, int x, int y, int w, DWORD at, DWORD of)
{
    ui_sunken(p, x, y, x + w, y + 15, UI_WHITE);
    if (!of) return;
    if (at > of) at = of;
    while (of > 0xffff) {
        at >>= 1;
        of >>= 1;
    }
    ui_fill(p, x + 2, y + 2, x + 2 + (int)((DWORD)(w - 4) * at / of), y + 13, UI_NAVY);
}

void ui_scrollbar(const struct ui_paint *p, int x, int y0, int y1, int top, int seen, int all)
{
    int run = y1 - y0 - 32, size;

    ui_fill(p, x, y0, x + 16, y1, ui_sys(COLOR_BTNHIGHLIGHT));
    ui_raised(p, x, y0, x + 16, y0 + 16, 0);
    ui_arrowhead(p, x + 4, y0 + 6, 'u', UI_BLACK);
    ui_raised(p, x, y1 - 16, x + 16, y1, 0);
    ui_arrowhead(p, x + 4, y1 - 10, 'd', UI_BLACK);
    if (run < 13 || all <= seen) return;
    size = run * seen / all;
    if (size < 8) size = 8;
    y0 += 16 + (run - size) * top / (all - seen);
    ui_raised(p, x, y0, x + 16, y0 + size, 0);
}
