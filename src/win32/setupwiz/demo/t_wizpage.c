/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Builds and draws every state without a window, with the texts measured:
 * nothing may be cut, lie over another text or outside, and no letter may
 * stand for two things. t_wizpage DIR also saves the pictures. */
#include <stdio.h>
#include <string.h>
#include "pretend.h"
#include "../wizbrowse.h"

static struct { RECT r; char text[400]; } seen[300];
static unsigned texts, faults;
static const char *state;
static int wide, high;

static void fault(const char *what, const char *a, const char *b)
{
    printf("%s: %s: %s | %s\n", state, what, a, b);
    ++faults;
}

static void look(void *unused, const char *text, int x, int y, int w, int h, int room)
{
    unsigned i;
    RECT r, both;

    (void)unused;
    if (!text[0]) return;
    if (room && w > room) fault("cut", text, "");
    r.left = x;
    r.top = y + 1;
    r.right = x + w;
    r.bottom = y + h - 1;
    if (x < 0 || y < 0 || r.right > ui_px(wide) || r.bottom > ui_px(high)) fault("outside", text, "");
    for (i = 0; i < texts; ++i)
        if (IntersectRect(&both, &r, &seen[i].r)) fault("over", text, seen[i].text);
    if (texts < 300) {
        seen[texts].r = r;
        strncpy(seen[texts].text, text, 399);
        ++texts;
    }
}

static void letters(const struct wz_page *g)
{
    char *owner[256];
    unsigned i;
    const char *s;

    memset(owner, 0, sizeof(owner));
    for (i = 0; i < g->items; ++i) {
        int t = g->item[i].type, c;

        if (t != WZ_LABEL && t != WZ_TICK && t != WZ_RADIO && t != WZ_BUTTON) continue;
        s = strchr(g->item[i].text, '&');
        if (!s) continue;
        c = s[1] | 32;
        if (owner[c]) fault("letter twice", owner[c], g->item[i].text);
        owner[c] = (char *)g->item[i].text;
    }
}

static void save(HDC dc, HBITMAP bitmap, const char *folder, int w, int h)
{
    char path[300];
    BITMAPFILEHEADER head;
    BITMAPINFO info;
    static BYTE bits[2000 * 1400 * 3];
    FILE *f;

    memset(&head, 0, sizeof(head));
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 24;
    GetDIBits(dc, bitmap, 0, h, bits, &info, DIB_RGB_COLORS);
    head.bfType = 0x4d42;
    head.bfOffBits = 54;
    head.bfSize = 54 + ((w * 3 + 3) & ~3) * h;
    sprintf(path, "%s\\%s.bmp", folder, state);
    f = fopen(path, "wb");
    if (!f) return;
    fwrite(&head, 14, 1, f);
    fwrite(&info.bmiHeader, 40, 1, f);
    fwrite(bits, ((w * 3 + 3) & ~3) * h, 1, f);
    fclose(f);
}

static void build(struct pretend *p, struct wz_page *g)
{
    struct wz_view *v = &p->view;

    switch (p->mode) {
    case WZ_START: wz_build_start(g, v, p->data); break;
    case WZ_SEARCH: wz_build_search(g, v); break;
    case WZ_CHOOSE: wz_build_devices(g, v, p->data); break;
    case WZ_FOLDER: wz_build_folder(g, v, p->data); break;
    case WZ_CHECK: wz_build_check(g, v, p->data); break;
    case WZ_WORK_PAGE: wz_build_work(g, v, &p->work); break;
    case WZ_CALIBRATE: wz_build_calibrate(g); break;
    case WZ_FINISH: wz_build_finish(g, v, p->data); break;
    case WZ_STOP: wz_build_stop(g, p->data); break;
    case WZ_POINTER: wz_build_pointer(g, *(int *)p->data); break;
    }
}

static int box(struct pretend *p, struct wz_page *g)
{
    struct wz_row row[WIZ_ROWS + 3];
    struct wiz_devices *d = p->data;

    switch (p->box) {
    case PB_DETAILS:
        wz_list(&p->view, d, row, WIZ_ROWS + 3);
        wz_build_details(g, &d->row[row[p->view.list_line].row], &wide, &high);
        return 1;
    case PB_PLAN: wz_build_plan_text(g, ((struct wiz_plan *)p->data)->details, &wide, &high); return 1;
    case PB_CANCEL: wz_build_cancel(g, &wide, &high); return 1;
    case PB_CHANGED: wz_build_changed(g, &wide, &high); return 1;
    case PB_BROWSE:
        wz_build_browse(g, "D:", "WinHID", ui_face_name[0] == 'M' ? "D:\\Tools\\WinHID" :
                        "D:\\A folder with a long name\\another folder with a long name\\a third folder with a long name\\and the last folder with a long name\\WinHID",
                        &wide, &high);
        return 1;
    }
    return 0;
}

static DWORD xp_colors(int which)
{
    switch (which) {
    case COLOR_BTNFACE: return RGB(0xec, 0xe9, 0xd8);
    case COLOR_BTNSHADOW: case COLOR_GRAYTEXT: return RGB(0xac, 0xa8, 0x99);
    case COLOR_HIGHLIGHT: return RGB(0x31, 0x6a, 0xc5);
    case COLOR_BTNHIGHLIGHT: case COLOR_WINDOW: case COLOR_HIGHLIGHTTEXT: return RGB(255, 255, 255);
    }
    return 0;
}

static DWORD old_colors(int which)
{
    switch (which) {
    case COLOR_BTNFACE: return RGB(192, 192, 192);
    case COLOR_BTNSHADOW: case COLOR_GRAYTEXT: return RGB(128, 128, 128);
    case COLOR_HIGHLIGHT: return RGB(0, 0, 128);
    case COLOR_BTNHIGHLIGHT: case COLOR_WINDOW: case COLOR_HIGHLIGHTTEXT: return RGB(255, 255, 255);
    }
    return 0;
}

static void draw(struct pretend *p, struct wz_page *g, const char *folder, int boxed)
{
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap;
    HGDIOBJ old;
    struct ui_paint paint;
    unsigned i;
    char name[40];

    memset(&paint, 0, sizeof(paint));
    paint.dc = dc;
    paint.dpi = ui_dpi;
    ui_fonts(dc, ui_dpi, &paint.font, &paint.bold);
    g->p = &paint;
    wide = UI_WIDTH;
    high = UI_HEIGHT;
    if (boxed) box(p, g);
    else build(p, g);
    if (g->overflow) fault("too much for the page", "", "");
    letters(g);
    p->view.doc_most = 0;
    for (i = 0; i < g->items; ++i)
        if (g->item[i].type == WZ_DOC && g->item[i].h < 60) fault("the box is too low", "", "");
    for (i = 0; i < g->items; ++i)
        if (g->item[i].type == WZ_DOC && wz_doc_height(&paint, g, &g->item[i], 0) > g->item[i].h) {
            p->view.doc_most = wz_doc_height(&paint, g, &g->item[i], 1) - g->item[i].h + UI_LINE;
            printf("%s: note: the box scrolls\n", state);
        }
    bitmap = CreateCompatibleBitmap(screen, ui_px(wide), ui_px(high));
    old = SelectObject(dc, bitmap);
    ui_fill(&paint, 0, 0, wide, high, ui_face());
    texts = 0;
    paint.seen = look;
    wz_draw(&paint, g, &p->view, p->mode == WZ_CHOOSE && !boxed ? p->data : NULL, g->focus, 0);
    if (folder) {
        if (boxed) {
            sprintf(name, "%s-box", state);
            state = name;
        }
        save(dc, bitmap, folder, ui_px(wide), ui_px(high));
    }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteObject(paint.font);
    DeleteObject(paint.bold);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
}

/* A folder in one whose path has the most letters there may be. */
static void long_folder(void)
{
    static struct wiz_browse b;
    unsigned n;

    state = "long folder";
    for (n = 0; n < WIZ_LONG - 1; ++n) b.base[n] = 'a';
    memcpy(b.base, "C:\\", 3);
    b.count = 1;
    b.child[0] = "below";
    wiz_browse_named(&b, "new");
    wiz_browse_choose(&b, wiz_browse_rows(&b) - 1, 8);
    if (strlen(b.result) >= WIZ_LONG) fault("too long", b.result, "");
    wiz_browse_open(&b);
    if (b.count != 1 || strlen(b.base) != WIZ_LONG - 1) fault("opened", b.base, "");
    strcpy(b.base, "C:\\1\\2\\3\\4\\5\\6\\7\\8\\9");
    b.count = 0;
    wiz_browse_choose(&b, 9, WIZ_BROWSE_FIT);
    wiz_browse_open(&b);
    if (b.chosen != 9 || b.top != 2) fault("not in sight", b.base, "");
}

/* A plan with more lines than there is room for, and one with long lines. */
static void long_plan(struct wz_page *g)
{
    static char text[8000];
    unsigned i, sum = 0;

    state = "long plan";
    for (i = 0; i < 600; ++i) strcpy(text + i * 9, "Install\r\n");
    wz_build_plan_text(g, text, &wide, &high);
    if (g->overflow || g->lines != WZ_LINES || strncmp(g->line[WZ_LINES - 1].text, "There is more", 13))
        fault("no word about the rest", "", "");
    for (i = 0; i < 700; ++i) text[i] = i % 8 == 7 ? ' ' : 'a';
    text[700] = 0;
    wz_build_plan_text(g, text, &wide, &high);
    for (i = 0; i < g->lines; ++i) sum += (unsigned)strlen(g->line[i].text);
    if (sum != 700) fault("cut", "", "");
}

/* Many installed devices leave the choices below them alone. */
static void many_installed(struct pretend *p, struct wz_page *g)
{
    struct wiz_state *s;
    unsigned n;

    for (n = 0; strcmp(pretend_name(n), "32"); ++n) {}
    pretend_make(n, p);
    state = "many installed";
    s = p->data;
    for (n = 0; n < 24; ++n) {
        s->item[n].what = (BYTE)(n > 11);
        s->item[n].thing = WH_DEVICE;
        s->item[n].kind = (BYTE)(n % 3 ? WK_SCREEN : WK_I2C);
        s->item[n].twin = (BYTE)n;
        s->item[n].text[0] = 0;
    }
    s->items = 24;
    draw(p, g, NULL, 0);
}

int main(int count, char **argument)
{
    static const int sizes[] = { 96, 120, 144 };
    static struct wz_page g;
    static struct pretend p;
    unsigned n, k, look_of, total = 0;

    long_folder();
    long_plan(&g);
    for (look_of = 0; look_of < 2; ++look_of) {
        ui_colors = look_of ? xp_colors : old_colors;
        ui_face_name = look_of ? "Tahoma" : "MS Sans Serif";
        for (k = 0; k < (look_of ? 3U : 2U); ++k) {
            ui_dpi = sizes[k];
            many_installed(&p, &g);
            for (n = 0; n < pretend_count(); ++n, ++total) {
                const char *folder = count > 1 && !k && !look_of ? argument[1] : NULL;

                state = pretend_name(n);
                pretend_make(n, &p);
                draw(&p, &g, folder, 0);
                state = pretend_name(n);
                if (p.box) draw(&p, &g, folder, 1);
            }
        }
    }
    printf("%u pages drawn, %u faults\n", total, faults);
    return faults != 0;
}
