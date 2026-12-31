/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Font, colours and the drawn controls (record 0049, section 3). Places are in
 * pixels of 96 to the inch; the kit multiplies them for another font size. */
#ifndef UIKIT_H
#define UIKIT_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define UI_WIDTH 592
#define UI_HEIGHT 380
#define UI_LINE 13

enum ui_ink { UI_INK_TEXT, UI_INK_GREY, UI_INK_WARN, UI_INK_CHOSEN, UI_INK_FAINT };

struct ui_paint {
    HDC dc;
    int dpi;
    HFONT font, bold;
    /* The tests': every text with its place in device pixels and the width it
     * has room for (0: not limited). */
    void (*seen)(void *, const char *text, int x, int y, int w, int h, int room);
    void *context;
};

extern int ui_dpi;
int ui_px(int);                     /* to device pixels */
int ui_unpx(int);
int ui_fonts(HDC, int dpi, HFONT *font, HFONT *bold);
COLORREF ui_face(void);
DWORD ui_sys(int);                  /* GetSysColor */
/* The demo's: other colours and another font. */
extern DWORD (*ui_colors)(int);
extern const char *ui_face_name;

int ui_text_width(const struct ui_paint *, const char *, int bold);     /* 96 to the inch */
void ui_text(const struct ui_paint *, int x, int y, const char *, enum ui_ink, int bold, int room);
void ui_text_right(const struct ui_paint *, int x, int y, const char *, enum ui_ink, int bold);
void ui_text_center(const struct ui_paint *, int x, int y, const char *, enum ui_ink, int room);
/* Wrapped text; the height. With draw 0 only the height. */
int ui_para(const struct ui_paint *, int x, int y, int w, const char *, enum ui_ink, int draw);

void ui_fill(const struct ui_paint *, int x0, int y0, int x1, int y1, COLORREF);
void ui_frame(const struct ui_paint *, int x0, int y0, int x1, int y1, COLORREF line, COLORREF fill);
void ui_line(const struct ui_paint *, int x0, int y0, int x1, int y1, COLORREF, int width);
void ui_oval(const struct ui_paint *, int x0, int y0, int x1, int y1, COLORREF line, COLORREF fill);
void ui_round(const struct ui_paint *, int x0, int y0, int x1, int y1, int r, COLORREF line,
              COLORREF fill);
void ui_poly(const struct ui_paint *, const short *xy, unsigned points, int dx, int dy,
             COLORREF line, COLORREF fill);
void ui_sunken(const struct ui_paint *, int x0, int y0, int x1, int y1, COLORREF fill);
void ui_raised(const struct ui_paint *, int x0, int y0, int x1, int y1, int down);
void ui_etched(const struct ui_paint *, int x0, int y0, int x1, int y1);
void ui_rule(const struct ui_paint *, int x0, int x1, int y);
void ui_dotted(const struct ui_paint *, int x0, int y0, int x1, int y1);
void ui_arrowhead(const struct ui_paint *, int x, int y, char way, COLORREF);

#define UI_BLACK RGB(0, 0, 0)
#define UI_WHITE RGB(255, 255, 255)
#define UI_NAVY RGB(0, 0, 128)
#define UI_GREY RGB(128, 128, 128)
#define UI_SILVER RGB(192, 192, 192)
#define UI_RED RGB(128, 0, 0)
#define UI_BLUE RGB(0, 0, 255)

void ui_button(const struct ui_paint *, int x, int y, int w, int h, const char *, int is_default,
               int off, int focus, int down);
void ui_tick(const struct ui_paint *, int x, int y, const char *, int on, int off, int focus,
             int room);
void ui_radio(const struct ui_paint *, int x, int y, const char *, int on, int off, int focus,
              int room);
void ui_combo(const struct ui_paint *, int x, int y, int w, const char *, int off, int focus);
void ui_slider(const struct ui_paint *, int x, int y, int w, int position, int steps,
               const char *low, const char *high, int off, int focus);
/* The thumb's place in 96ths, and the position under a place. */
int ui_thumb(int x, int w, int position, int steps);
int ui_slide(int x, int w, int at, int steps);
void ui_group(const struct ui_paint *, int x0, int y0, int x1, int y1, const char *);
void ui_lamp(const struct ui_paint *, int x, int y, int w, const char *, int on);
void ui_bar(const struct ui_paint *, int x, int y, int w, DWORD at, DWORD of);
void ui_scrollbar(const struct ui_paint *, int x, int y0, int y1, int top, int seen, int all);

/* uiart.c */
enum ui_art {
    UI_ART_NONE, ART_TAP, ART_TAPDRAG, ART_DRAGLOCK, ART_TWO, ART_TIME, ART_SCROLL, ART_EDGE,
    ART_SPEED, ART_ACCEL, ART_CORNER, ART_SWIPE, ART_PINCH, ART_GESTURE, ART_STICK,
    ART_STICKPRESS, ART_STICKMID, ART_STICKOWN, ART_HOLD, ART_PEN, ART_SNAP, ART_STWO,
    ART_SSCROLL, ART_SZOOM, ART_THREE, ART_CALIB, ART_ROTATE, ART_SOUND, ART_PORT, ART_FINE,
    ART_MSPEED, ART_MSWAP, ART_MWHEEL, ART_MMID, ART_MSIDE, ART_GAMEPAD, ART_TRAY, ART_LOG,
    ART_COUNT
};
void ui_draw_art(const struct ui_paint *, int x, int y, enum ui_art);
#endif
