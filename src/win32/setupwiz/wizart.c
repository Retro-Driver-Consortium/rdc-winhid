/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The drawings of the Setup window: 64 by 64 for a step, 32 by 32 for a
 * device, in the sixteen colours of a VGA. Our own; nothing is taken from
 * another program. */
#include "wizpage.h"

#define GREEN RGB(0, 128, 0)
#define YELLOW RGB(255, 255, 0)
#define OLIVE RGB(128, 128, 0)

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

/* The last point too, which LineTo leaves out. */
static void line(int x0, int y0, int x1, int y1, COLORREF color, int width)
{
    if (width == 1) {
        if (y0 == y1) ++x1;
        else if (x0 == x1) ++y1;
    }
    ui_line(to, ox + x0, oy + y0, ox + x1, oy + y1, color, width);
}

static void ring(int x0, int y0, int x1, int y1, COLORREF edge, COLORREF fill)
{
    ui_oval(to, ox + x0, oy + y0, ox + x1 + 1, oy + y1 + 1, edge, fill);
}

static void poly(const short *at, unsigned points, COLORREF edge, COLORREF fill)
{
    ui_poly(to, at, points, ox, oy, edge, fill);
}

/* The tip is at x, y; it ends at the picture's edge. */
static void finger(int x, int y, int w, int bottom)
{
    ui_round(to, ox + x - w, oy + y, ox + x + w + 1, oy + bottom + 1, w, UI_BLACK, UI_WHITE);
    block(x - w + 1, bottom - w, x + w - 1, bottom, UI_WHITE);
    line(x - w, bottom - w, x - w, bottom, UI_BLACK, 1);
    line(x + w, bottom - w, x + w, bottom, UI_BLACK, 1);
}

static void arrow_down(int x, int y0, int y1, COLORREF color)
{
    short at[6];

    line(x, y0, x, y1 - 4, color, 2);
    at[0] = (short)(x - 4); at[1] = (short)(y1 - 4);
    at[2] = (short)(x + 4); at[3] = (short)(y1 - 4);
    at[4] = (short)x; at[5] = (short)(y1 + 1);
    poly(at, 3, color, color);
}

static void arrow_up(int x, int y0, int y1, COLORREF color)
{
    short at[6];

    line(x, y1 + 4, x, y0, color, 2);
    at[0] = (short)(x - 4); at[1] = (short)(y1 + 4);
    at[2] = (short)(x + 4); at[3] = (short)(y1 + 4);
    at[4] = (short)x; at[5] = (short)(y1 - 1);
    poly(at, 3, color, color);
}

static void tick(int x, int y, COLORREF color)
{
    line(x, y + 3, x + 3, y + 6, color, 2);
    line(x + 3, y + 6, x + 8, y, color, 2);
}

static void disk(void)
{
    rect(6, 36, 57, 54, UI_SILVER);
    block(44, 46, 52, 49, GREEN);
    line(10, 47, 34, 47, UI_BLACK, 1);
}

void wz_draw_art(const struct ui_paint *p, int x, int y, int art)
{
    static const short base[] = { 10, 34, 53, 34, 60, 54, 3, 54 };
    static const short pointer[] = { 28, 11, 28, 25, 31, 22, 34, 28, 36, 27, 34, 21, 38, 21 };
    static const short folder[] = { 5, 16, 24, 16, 29, 22, 57, 22, 57, 52, 5, 52 };
    static const short warning[] = { 32, 5, 59, 54, 5, 54 };
    static const short turn[] = { 36, 6, 48, 13, 37, 21 };
    int i, k;

    to = p;
    ox = x;
    oy = y;
    ui_fill(p, x, y, x + 64, y + 64, UI_WHITE);
    switch (art) {
    case WZ_ART_START:
        rect(10, 4, 53, 32, UI_SILVER);
        rect(14, 8, 49, 28, UI_WHITE);
        poly(base, 4, UI_BLACK, UI_SILVER);
        for (i = 38; i < 46; i += 4)
            for (k = 14; k < 50; k += 5) block(k, i, k + 2, i + 1, UI_BLACK);
        rect(23, 46, 40, 52, UI_WHITE);
        poly(pointer, 7, UI_BLACK, UI_WHITE);
        break;
    case WZ_ART_DEVICES:
        for (i = 0; i < 3; ++i) {
            rect(6, 6 + 18 * i, 18, 18 + 18 * i, UI_WHITE);
            if (i < 2) tick(8, 9 + 18 * i, UI_NAVY);
            rect(26, 6 + 18 * i, 57, 18 + 18 * i, UI_SILVER);
        }
        break;
    case WZ_ART_FOLDER:
        poly(folder, 6, UI_BLACK, YELLOW);
        line(6, 27, 56, 27, OLIVE, 1);
        arrow_down(31, 4, 40, UI_NAVY);
        break;
    case WZ_ART_CHECK:
        rect(12, 5, 50, 58, UI_WHITE);
        rect(22, 2, 40, 9, UI_SILVER);
        for (i = 16; i < 42; i += 12) {
            tick(17, i, UI_NAVY);
            line(30, i + 3, 45, i + 3, UI_GREY, 1);
        }
        break;
    case WZ_ART_WORK:
        disk();
        arrow_down(31, 6, 32, UI_NAVY);
        break;
    case WZ_ART_REMOVE:
        disk();
        arrow_up(31, 32, 6, UI_RED);
        break;
    case WZ_ART_DONE:
        ring(8, 6, 55, 53, UI_BLACK, UI_WHITE);
        line(19, 30, 28, 40, GREEN, 5);
        line(28, 40, 44, 18, GREEN, 5);
        break;
    case WZ_ART_WARN:
        poly(warning, 3, UI_BLACK, YELLOW);
        block(30, 20, 34, 38, UI_BLACK);
        block(30, 43, 34, 47, UI_BLACK);
        break;
    case WZ_ART_STOP:
        ring(7, 6, 56, 55, UI_BLACK, UI_RED);
        line(21, 20, 42, 41, UI_WHITE, 5);
        line(42, 20, 21, 41, UI_WHITE, 5);
        break;
    case WZ_ART_ASK:
        ring(7, 6, 56, 55, UI_BLACK, UI_WHITE);
        ring(21, 13, 42, 34, UI_NAVY, UI_NAVY);
        ring(26, 18, 37, 29, UI_WHITE, UI_WHITE);
        block(20, 24, 30, 36, UI_WHITE);
        block(30, 29, 34, 39, UI_NAVY);
        block(30, 43, 34, 47, UI_NAVY);
        break;
    case WZ_ART_RESTART:
        ring(10, 10, 53, 53, UI_NAVY, UI_NAVY);
        ring(15, 15, 48, 48, UI_WHITE, UI_WHITE);
        block(18, 8, 31, 17, UI_WHITE);
        poly(turn, 3, UI_NAVY, UI_NAVY);
        break;
    case WZ_ART_CALIB:
        rect(5, 5, 58, 45, UI_SILVER);
        rect(9, 9, 54, 41, UI_WHITE);
        for (i = 15; i < 50; i += 33)
            for (k = 14; k < 40; k += 22) {
                line(i - 4, k, i + 4, k, UI_RED, 1);
                line(i, k - 4, i, k + 4, UI_RED, 1);
            }
        finger(32, 28, 5, 63);
        line(28, 23, 36, 23, UI_NAVY, 1);
        line(32, 19, 32, 27, UI_NAVY, 1);
        break;
    }
}

static void screen(void)
{
    rect(3, 3, 28, 21, UI_SILVER);
    rect(5, 5, 26, 19, UI_WHITE);
    block(14, 22, 17, 23, UI_BLACK);
    line(11, 24, 20, 24, UI_BLACK, 1);
}

static void usb(void)
{
    static const short tip[] = { 9, 24, 13, 26, 9, 28 };

    line(2, 26, 10, 26, UI_NAVY, 1);
    poly(tip, 3, UI_NAVY, UI_NAVY);
    ring(0, 24, 4, 28, UI_NAVY, UI_NAVY);
}

void wz_draw_device(const struct ui_paint *p, int x, int y, int kind)
{
    static const short laptop[] = { 4, 18, 27, 18, 30, 28, 1, 28 };
    static const short plug[] = { 1, 24, 15, 24, 13, 30, 3, 30 };
    int i;

    to = p;
    ox = x;
    oy = y;
    ui_fill(p, x, y, x + 32, y + 32, UI_WHITE);
    switch (kind) {
    case WK_PS2:
        rect(1, 5, 20, 20, UI_SILVER);
        finger(9, 11, 3, 31);
        ui_round(p, x + 22, y + 11, x + 32, y + 27, 3, UI_BLACK, UI_WHITE);
        line(22, 17, 31, 17, UI_BLACK, 1);
        line(26, 11, 26, 17, UI_BLACK, 1);
        break;
    case WK_SMBUS:
        rect(2, 4, 29, 23, UI_SILVER);
        finger(10, 11, 3, 31);
        finger(20, 9, 3, 31);
        break;
    case WK_I2C:
        rect(4, 2, 27, 17, UI_SILVER);
        rect(6, 4, 25, 15, UI_WHITE);
        poly(laptop, 4, UI_BLACK, UI_SILVER);
        rect(11, 23, 20, 27, UI_WHITE);
        for (i = 7; i < 26; i += 3) block(i, 20, i + 1, 20, UI_BLACK);
        break;
    case WK_GAMEPAD:
        ui_round(p, x + 2, y + 9, x + 30, y + 24, 6, UI_BLACK, UI_SILVER);
        ring(5, 12, 12, 19, UI_BLACK, UI_WHITE);
        ring(7, 14, 10, 17, UI_NAVY, UI_NAVY);
        block(22, 11, 24, 13, UI_RED);
        block(22, 17, 24, 19, UI_RED);
        block(19, 14, 21, 16, UI_RED);
        block(25, 14, 27, 16, UI_RED);
        break;
    case WK_TOUCHPAD:
        rect(2, 3, 29, 20, UI_SILVER);
        finger(17, 9, 3, 31);
        usb();
        break;
    case WK_SCREEN:
        screen();
        finger(20, 11, 3, 31);
        block(0, 22, 12, 31, UI_WHITE);
        usb();
        break;
    case WK_PANELS:
        rect(1, 8, 26, 27, UI_SILVER);
        ui_frame(p, x + 4, y + 11, x + 24, y + 25, UI_GREY, UI_WHITE);
        line(30, 2, 15, 19, UI_BLACK, 3);
        line(29, 3, 17, 17, UI_WHITE, 1);
        break;
    case WK_APPLE:
        ui_round(p, x + 3, y + 3, x + 29, y + 25, 4, UI_BLACK, UI_WHITE);
        line(4, 19, 27, 19, UI_GREY, 1);
        finger(12, 10, 3, 31);
        finger(20, 8, 3, 31);
        break;
    case WK_ELAN:
        screen();
        finger(15, 10, 3, 31);
        break;
    case WK_SERIAL:
        screen();
        finger(21, 11, 3, 31);
        block(0, 22, 16, 31, UI_WHITE);
        poly(plug, 4, UI_BLACK, UI_SILVER);
        for (i = 4; i < 12; i += 3) {
            block(i, 26, i, 26, UI_BLACK);
            block(i + 1, 28, i + 1, 28, UI_BLACK);
        }
        break;
    }
}

void wz_draw_folder(const struct ui_paint *p, int x, int y)
{
    static const short shape[] = { 0, 3, 5, 3, 7, 5, 13, 5, 13, 12, 0, 12 };

    ui_poly(p, shape, 6, x, y, UI_BLACK, YELLOW);
}
