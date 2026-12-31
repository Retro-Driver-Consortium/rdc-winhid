/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The small drawings beside the explanations: 64 by 64, lines in the sixteen
 * colours of a VGA. Our own; nothing is taken from another program. */
#include "uikit.h"

static const struct ui_paint *to;
static int ox, oy;

static void rect(int x0, int y0, int x1, int y1, COLORREF fill)
{
    ui_frame(to, ox + x0, oy + y0, ox + x1 + 1, oy + y1 + 1, UI_BLACK, fill);
}

static void block(int x0, int y0, int x1, int y1, COLORREF fill)
{
    ui_fill(to, ox + x0, oy + y0, ox + x1 + 1, oy + y1 + 1, fill);
}

static void line(int x0, int y0, int x1, int y1, COLORREF color, int width)
{
    ui_line(to, ox + x0, oy + y0, ox + x1, oy + y1, color, width);
}

static void ring(int x, int y, int r, COLORREF edge, COLORREF fill)
{
    ui_oval(to, ox + x - r, oy + y - r, ox + x + r + 1, oy + y + r + 1, edge, fill);
}

static void pad(int x0, int y0, int x1, int y1)
{
    rect(x0, y0, x1, y1, UI_SILVER);
}

static void screen(void)
{
    static const short foot[] = { 22, 46, 41, 46, 45, 52, 18, 52 };

    rect(5, 5, 58, 45, UI_SILVER);
    rect(9, 9, 54, 41, UI_WHITE);
    ui_poly(to, foot, 4, ox, oy, UI_BLACK, UI_BLACK);
}

/* The tip is at x, y. */
static void finger(int x, int y, int w)
{
    ui_round(to, ox + x - w, oy + y, ox + x + w + 1, oy + 90, w, UI_BLACK, UI_WHITE);
    line(x - w + 3, y + 3, x + w - 2, y + 3, UI_GREY, 1);
}

static int length(int x, int y)
{
    int square = x * x + y * y, r = 0;

    while ((r + 1) * (r + 1) <= square) ++r;
    return r ? r : 1;
}

static void head(int x, int y, int dx, int dy)
{
    int n = length(dx, dy), ux = dx * 64 / n, uy = dy * 64 / n;
    short at[6];

    at[0] = (short)(x + ux * 2 / 64);
    at[1] = (short)(y + uy * 2 / 64);
    at[2] = (short)(x - (ux * 4 + uy * 4) / 64);
    at[3] = (short)(y - (uy * 4 - ux * 4) / 64);
    at[4] = (short)(x - (ux * 4 - uy * 4) / 64);
    at[5] = (short)(y - (uy * 4 + ux * 4) / 64);
    ui_poly(to, at, 3, ox, oy, UI_NAVY, UI_NAVY);
}

static void arrow(int x0, int y0, int x1, int y1, int both)
{
    line(x0, y0, x1, y1, UI_NAVY, 2);
    head(x1, y1, x1 - x0, y1 - y0);
    if (both) head(x0, y0, x0 - x1, y0 - y1);
}

static void rays(int x, int y, int r)
{
    static const signed char way[5][2] = { { -60, -22 }, { -37, -52 }, { 0, -64 }, { 37, -52 },
                                           { 60, -22 } };
    int i;

    for (i = 0; i < 5; ++i)
        line(x + way[i][0] * r / 64, y + way[i][1] * r / 64, x + way[i][0] * (r + 5) / 64,
             y + way[i][1] * (r + 5) / 64, UI_NAVY, 2);
}

static void clock(int x, int y, int r)
{
    ring(x, y, r, UI_BLACK, UI_WHITE);
    line(x, y, x, y - r + 3, UI_NAVY, 2);
    line(x, y, x + r - 4, y + 2, UI_NAVY, 2);
}

/* press: 'l', 'r' or 'w' filled, 0 none. */
static void mouse(int x, int y, char press, int w, int h)
{
    int middle = x + w / 2, k = y + (h > 30 ? 14 : 9);

    ui_round(to, ox + x, oy + y, ox + x + w + 1, oy + y + h + 1, w / 3, UI_BLACK, UI_WHITE);
    if (press == 'l') block(x + 2, y + 3, middle - 1, k - 1, UI_NAVY);
    if (press == 'r') block(middle + 1, y + 3, x + w - 2, k - 1, UI_NAVY);
    line(x, k, x + w, k, UI_BLACK, 1);
    line(middle, y, middle, k, UI_BLACK, 1);
    if (press == 'w') block(middle - 2, y + 2, middle + 2, k - 2, UI_NAVY);
}

static void pointer(int x, int y)
{
    static const short at[] = { 0, 0, 0, 14, 3, 11, 6, 17, 8, 16, 6, 10, 10, 10 };

    ui_poly(to, at, 7, ox + x, oy + y, UI_BLACK, UI_WHITE);
}

static void cross(int x, int y, COLORREF color)
{
    line(x - 4, y, x + 5, y, color, 1);
    line(x, y - 4, x, y + 5, color, 1);
}

static void stick(void)
{
    ring(32, 30, 14, UI_BLACK, UI_SILVER);
    ring(32, 30, 9, UI_BLACK, UI_RED);
}

static void draw(enum ui_art art)
{
    static const short speaker[] = { 10, 26, 20, 26, 32, 14, 32, 50, 20, 38, 10, 38 };
    static const short plug[] = { 8, 20, 56, 20, 50, 44, 14, 44 };
    static const short sheet[] = { 14, 6, 40, 6, 50, 16, 50, 58, 14, 58 };
    static const short nib[] = { 30, 31, 32, 25, 36, 28 };
    int i;

    switch (art) {
    case ART_TAP:
        pad(4, 8, 59, 46);
        rays(32, 26, 8);
        finger(32, 24, 5);
        break;
    case ART_TAPDRAG:
        pad(4, 8, 59, 46);
        ring(13, 25, 5, UI_NAVY, UI_SILVER);
        ring(13, 25, 2, UI_NAVY, UI_NAVY);
        arrow(22, 14, 50, 14, 0);
        finger(40, 24, 5);
        break;
    case ART_DRAGLOCK:
        pad(4, 28, 59, 56);
        arrow(9, 43, 23, 43, 0);
        arrow(36, 43, 52, 43, 0);
        ui_round(to, ox + 25, oy + 3, ox + 38, oy + 24, 6, UI_BLACK, UI_WHITE);
        rect(22, 13, 40, 24, UI_NAVY);
        break;
    case ART_TWO:
        pad(2, 8, 40, 46);
        rays(20, 22, 11);
        finger(14, 24, 4);
        finger(26, 22, 4);
        mouse(44, 14, 'r', 16, 22);
        break;
    case ART_TIME:
        pad(4, 8, 59, 46);
        finger(20, 24, 5);
        clock(43, 25, 13);
        break;
    case ART_SCROLL:
        pad(2, 8, 38, 50);
        arrow(20, 11, 20, 19, 0);
        finger(13, 26, 4);
        finger(26, 24, 4);
        rect(43, 8, 61, 50, UI_WHITE);
        for (i = 13; i < 48; i += 5) line(46, i, 59, i, UI_GREY, 1);
        arrow(52, 18, 52, 40, 1);
        break;
    case ART_EDGE:
        pad(4, 8, 59, 46);
        rect(47, 8, 59, 46, UI_WHITE);
        arrow(39, 14, 39, 40, 1);
        finger(53, 26, 4);
        break;
    case ART_SPEED:
        for (i = 0; i < 4; ++i) line(6, 20 + i * 8, 14 + i * 5, 20 + i * 8, UI_NAVY, 2);
        pointer(38, 18);
        break;
    case ART_ACCEL:
        block(6, 44, 8, 46, UI_NAVY);
        block(11, 38, 14, 41, UI_NAVY);
        block(18, 32, 22, 36, UI_NAVY);
        block(28, 26, 33, 31, UI_NAVY);
        pointer(42, 10);
        break;
    case ART_CORNER:
        pad(2, 8, 42, 46);
        block(26, 32, 41, 45, UI_NAVY);
        finger(34, 34, 4);
        mouse(46, 14, 'r', 15, 22);
        break;
    case ART_SWIPE:
        pad(4, 8, 59, 46);
        arrow(12, 15, 51, 15, 1);
        finger(20, 27, 4);
        finger(32, 24, 4);
        finger(44, 27, 4);
        break;
    case ART_PINCH:
        pad(2, 6, 61, 50);
        arrow(26, 32, 13, 19, 0);
        arrow(38, 25, 51, 13, 0);
        finger(19, 34, 4);
        finger(45, 28, 4);
        break;
    case ART_GESTURE:
        pad(4, 8, 59, 46);
        for (i = 18; i <= 42; i += 12) {
            ring(i, 15, 3, UI_NAVY, UI_SILVER);
            finger(i, i == 30 ? 22 : 27, 4);
        }
        break;
    case ART_STICK:
        stick();
        arrow(48, 30, 58, 30, 0);
        arrow(16, 30, 6, 30, 0);
        arrow(32, 14, 32, 5, 0);
        arrow(32, 46, 32, 56, 0);
        break;
    case ART_STICKPRESS:
        stick();
        arrow(32, 2, 32, 14, 0);
        mouse(46, 38, 'l', 15, 22);
        break;
    case ART_STICKOWN:
        stick();
        clock(50, 48, 10);
        break;
    case ART_STICKMID:
        stick();
        rect(6, 50, 57, 60, UI_WHITE);
        rect(22, 50, 41, 60, UI_NAVY);
        arrow(55, 14, 55, 44, 1);
        break;
    case ART_HOLD:
        screen();
        clock(18, 20, 7);
        finger(32, 24, 5);
        mouse(43, 14, 'r', 12, 18);
        break;
    case ART_PEN:
        screen();
        line(54, 4, 34, 26, UI_BLACK, 5);
        line(53, 5, 35, 25, UI_WHITE, 3);
        ui_poly(to, nib, 3, ox, oy, UI_NAVY, UI_NAVY);
        ring(29, 32, 6, UI_NAVY, UI_WHITE);
        ring(29, 32, 2, UI_NAVY, UI_NAVY);
        break;
    case ART_SNAP:
        screen();
        ring(25, 13, 9, UI_NAVY, UI_WHITE);
        ring(25, 13, 5, UI_NAVY, UI_WHITE);
        pointer(25, 12);
        finger(44, 26, 4);
        break;
    case ART_STWO:
        screen();
        rays(28, 24, 11);
        finger(22, 26, 4);
        finger(34, 24, 4);
        mouse(43, 14, 'r', 12, 18);
        break;
    case ART_SSCROLL:
        screen();
        for (i = 13; i < 40; i += 5) line(12, i, 34, i, UI_GREY, 1);
        arrow(44, 15, 44, 36, 1);
        finger(22, 27, 4);
        finger(32, 25, 4);
        break;
    case ART_SZOOM:
        screen();
        arrow(28, 30, 15, 17, 0);
        arrow(36, 24, 47, 14, 0);
        finger(22, 33, 4);
        finger(42, 27, 4);
        break;
    case ART_THREE:
        screen();
        arrow(46, 16, 16, 16, 0);
        finger(20, 27, 4);
        finger(31, 24, 4);
        finger(42, 27, 4);
        break;
    case ART_CALIB:
        screen();
        cross(15, 14, UI_RED);
        cross(48, 14, UI_RED);
        cross(15, 36, UI_RED);
        cross(48, 36, UI_RED);
        finger(32, 28, 5);
        cross(32, 23, UI_NAVY);
        break;
    case ART_ROTATE:
        rect(18, 18, 45, 52, UI_SILVER);
        rect(22, 22, 41, 48, UI_WHITE);
        line(6, 24, 12, 13, UI_NAVY, 2);
        line(12, 13, 24, 7, UI_NAVY, 2);
        line(24, 7, 40, 7, UI_NAVY, 2);
        arrow(40, 7, 55, 18, 0);
        break;
    case ART_SOUND:
        ui_poly(to, speaker, 6, ox, oy, UI_BLACK, UI_SILVER);
        for (i = 0; i < 3; ++i) {
            line(38 + 6 * i, 26 - 4 * i, 41 + 6 * i, 32, UI_NAVY, 2);
            line(41 + 6 * i, 32, 38 + 6 * i, 38 + 4 * i, UI_NAVY, 2);
        }
        break;
    case ART_PORT:
        ui_poly(to, plug, 4, ox, oy, UI_BLACK, UI_SILVER);
        for (i = 16; i < 52; i += 8) block(i, 27, i + 2, 29, UI_BLACK);
        for (i = 20; i < 48; i += 8) block(i, 35, i + 2, 37, UI_BLACK);
        break;
    case ART_FINE:
        for (i = 0; i < 3; ++i) {
            static const BYTE at[] = { 38, 18, 46 };

            line(8, 16 + 16 * i, 56, 16 + 16 * i, UI_BLACK, 2);
            rect(at[i], 10 + 16 * i, at[i] + 6, 22 + 16 * i, UI_NAVY);
        }
        break;
    case ART_MSPEED:
        mouse(20, 12, 0, 26, 38);
        arrow(49, 32, 59, 32, 0);
        arrow(17, 32, 5, 32, 0);
        break;
    case ART_MSWAP:
        mouse(20, 14, 'r', 26, 38);
        arrow(20, 7, 46, 7, 1);
        break;
    case ART_MWHEEL:
        mouse(20, 12, 'w', 26, 38);
        arrow(55, 12, 55, 38, 1);
        break;
    case ART_MMID:
        mouse(20, 12, 'w', 26, 38);
        ring(55, 20, 3, UI_NAVY, UI_WHITE);
        arrow(55, 28, 55, 46, 0);
        break;
    case ART_MSIDE:
        mouse(22, 12, 0, 26, 38);
        block(18, 28, 21, 34, UI_NAVY);
        block(18, 37, 21, 43, UI_NAVY);
        arrow(15, 31, 5, 31, 0);
        arrow(5, 40, 13, 40, 0);
        break;
    case ART_GAMEPAD:
        rect(12, 12, 24, 20, UI_NAVY);
        rect(40, 12, 52, 20, UI_WHITE);
        ui_round(to, ox + 6, oy + 18, ox + 59, oy + 46, 12, UI_BLACK, UI_SILVER);
        ring(19, 31, 7, UI_BLACK, UI_WHITE);
        ring(20, 30, 3, UI_NAVY, UI_NAVY);
        ring(46, 25, 2, UI_RED, UI_RED);
        ring(46, 37, 2, UI_RED, UI_RED);
        ring(40, 31, 2, UI_RED, UI_RED);
        ring(52, 31, 2, UI_RED, UI_RED);
        break;
    case ART_TRAY:
        rect(2, 36, 61, 54, UI_SILVER);
        rect(6, 39, 17, 48, UI_WHITE);
        line(6, 45, 18, 45, UI_BLACK, 1);
        block(8, 41, 15, 43, RGB(0, 128, 0));
        line(36, 45, 57, 45, UI_BLACK, 1);
        arrow(12, 12, 12, 32, 0);
        break;
    case ART_LOG:
        ui_poly(to, sheet, 5, ox, oy, UI_BLACK, UI_WHITE);
        for (i = 22; i < 54; i += 6) line(19, i, 45 - (i % 4) * 3, i, UI_NAVY, 1);
        break;
    default:
        break;
    }
}

void ui_draw_art(const struct ui_paint *p, int x, int y, enum ui_art art)
{
    int state;

    if (art == UI_ART_NONE) return;
    state = SaveDC(p->dc);
    IntersectClipRect(p->dc, ui_px(x), ui_px(y), ui_px(x + 64), ui_px(y + 64));
    to = p;
    ox = x;
    oy = y;
    ui_fill(p, x, y, x + 64, y + 64, UI_WHITE);
    draw(art);
    if (state) RestoreDC(p->dc, state);
}
