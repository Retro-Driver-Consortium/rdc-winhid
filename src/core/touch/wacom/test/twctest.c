/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Host tests of the Wacom decoders, their mode program and the presented descriptors. The
 * packets are built from the formats of wacom_wac.c (wacom_graphire_irq, wacom_bpt_pen,
 * wacom_tpc_pen, wacom_tpc_single_touch, wacom_tpc_mt_touch, wacom_mt_touch); the reports
 * are read back through the touch core's parser.
 */
#include <stdio.h>
#include <string.h>
#include "../twacom.h"
#include "../twcdesc.h"

static int failed, checks;
#define CHECK(x, name) do { checks++; if (!(x)) { failed++; \
    printf("FAIL %s (line %d)\n", name, __LINE__); } } while (0)

/* the placeholder descriptor of a pen tablet: a boot-like mouse and the mode feature */
static const tw_u8 mouse_rd[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03,
    0x81, 0x02, 0x95, 0x05, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08,
    0x95, 0x03, 0x81, 0x06, 0xC0,
    0x85, 0x02, 0x06, 0x00, 0xFF, 0x09, 0x01, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0
};

/* a Tablet PC pen function: a stylus with X 0..26000, Y 0..16000, pressure 0..255 */
static const tw_u8 tpc_pen_rd[] = {
    0x05, 0x0D, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x20, 0xA1, 0x00,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x26, 0x90, 0x65, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x26, 0x80, 0x3E, 0x81, 0x02,
    0x05, 0x0D, 0x09, 0x30, 0x26, 0xFF, 0x00, 0x81, 0x02, 0xC0, 0xC0
};

/* its touch function: X and Y 0..4095, with feature report 3 of 2 bytes */
static const tw_u8 tpc_touch_rd[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0xC0,
    0x85, 0x03, 0x06, 0x00, 0xFF, 0x09, 0x01, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0
};

static struct tw_hid dev, shown;
static struct twc_state st;
static struct twc_out o;
static tw_u8 desc[TWC_DESC_MAX], rep[TWC_REPORT_MAX];
static struct tw_frame f;

static int start(tw_u16 pid, tw_u16 bcd, tw_u16 vid, const tw_u8 *rd, int n)
{
    const struct twc_model *m = twc_find(vid, pid, bcd);
    int len;
    tw_hid_parse(&dev, rd, n);
    if (!m || !twc_start(&st, m, &dev, 9)) return 0;
    len = twc_desc(&st, desc, sizeof(desc));
    if (len <= 0) return 0;
    tw_hid_parse(&shown, desc, len);
    return 1;
}

/* decode a packet and read the report it gives back through the parser */
static int feed(const tw_u8 *d, int n, int native)
{
    int kind = twc_input(&st, d, (tw_u32)n, &o), len;
    if (kind != TWC_PEN && kind != TWC_TOUCH) return kind;
    len = twc_report(&st, kind, &o, native, rep);
    memset(&f, 0, sizeof(f));
    if (!tw_hid_input(&shown, rep, (tw_u32)len, &f)) return -1;
    return kind;
}

static int near(int a, int b) { return a - b <= 2 && b - a <= 2; }

static void graphire8(tw_u8 *p, tw_u8 flags, int x, int y, int press)
{
    p[0] = 2; p[1] = flags; p[2] = (tw_u8)x; p[3] = (tw_u8)(x >> 8);
    p[4] = (tw_u8)y; p[5] = (tw_u8)(y >> 8); p[6] = (tw_u8)press; p[7] = (tw_u8)(press >> 8);
}

static void test_graphire(void)
{
    tw_u8 p[8];
    CHECK(start(9, 0x100, 0x1209, mouse_rd, sizeof(mouse_rd)), "graphire start");
    CHECK(!st.is_touch && st.xmax == 10206 && st.pmax == 511, "graphire ranges");
    CHECK(st.mouse_id == 1 && st.mouse_len == 5, "placeholder mouse found");
    CHECK(tw_hid_find(&shown, TW_APP_PEN) >= 0 && tw_hid_find(&shown, TW_APP_MOUSE) >= 0,
          "pen and mouse collections");
    graphire8(p, 0x80, 10206, 0, 0);
    CHECK(feed(p, 8, 0) == TWC_PEN && f.n == 1 && f.c[0].flags == TW_CF_RANGE &&
          f.c[0].x == 65535 && f.c[0].y == 0, "graphire hover at the right edge");
    graphire8(p, 0x81, 5103, 7422, 300);
    CHECK(feed(p, 8, 0) == TWC_PEN && (f.c[0].flags & TW_CF_TIP) && near(f.c[0].x, 32767) &&
          f.c[0].y == 65535, "graphire tip");
    CHECK(rep[6] == (300 & 255) && rep[7] == 1, "graphire pressure");
    graphire8(p, 0x83, 100, 100, 10);
    CHECK(feed(p, 8, 0) == TWC_PEN && (f.c[0].flags & TW_CF_BARREL), "graphire side switch");
    graphire8(p, 0xA1, 100, 100, 10);
    CHECK(feed(p, 8, 0) == TWC_PEN && (f.c[0].flags & TW_CF_ERASER) &&
          (f.c[0].flags & TW_CF_TIP), "graphire eraser, translate");
    CHECK(feed(p, 8, 1) == TWC_PEN && (f.c[0].flags & TW_CF_ERASER) &&
          !(f.c[0].flags & TW_CF_TIP), "graphire eraser, native");
    graphire8(p, 0x00, 0, 0, 0);
    CHECK(feed(p, 8, 0) == TWC_PEN && f.n == 0 && o.x == 100, "graphire leaves range");
    CHECK(feed(p, 8, 0) == TWC_NONE, "out of range once");
    {
        static const tw_u8 mouse[5] = { 1, 1, 10, 0xF6, 1 };
        struct tw_frame m;
        tw_u8 r[TWC_MOUSE_BYTES];
        CHECK(twc_input(&st, mouse, 5, &o) == TWC_MOUSE, "mouse mode report");
        CHECK(tw_hid_input(&dev, mouse, 5, &m) && m.dx == 10 && m.dy == -10, "mouse parsed");
        CHECK(twc_mouse_report(&m, r) == 5 && tw_hid_input(&shown, r, 5, &f) &&
              f.app == TW_APP_MOUSE && f.buttons == 1 && f.dx == 10 && f.dy == -10 &&
              f.wheel == 1, "mouse re-encoded");
    }
    graphire8(p, 0x81, 100, 100, 100);
    CHECK(twc_input(&st, p, 7, &o) == TWC_NONE && st.dropped == 1, "short graphire packet");
    p[0] = 7;
    CHECK(twc_input(&st, p, 8, &o) == TWC_NONE && st.dropped == 2, "unknown report");
}

static void test_bamboo(void)
{
    tw_u8 p[10] = { 2, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    CHECK(start(9, 0x101, 0x1209, mouse_rd, sizeof(mouse_rd)) && st.xmax == 14720,
          "bamboo start");
    p[1] = 0x80;                        /* in range but not near: nothing yet */
    CHECK(feed(p, 10, 0) == TWC_NONE, "bamboo far");
    p[1] = 0xC0; p[2] = 0x80; p[3] = 0x39; p[4] = 0xF8; p[5] = 0x23;    /* 14720, 9208 */
    CHECK(feed(p, 10, 0) == TWC_PEN && f.c[0].flags == TW_CF_RANGE && f.c[0].x == 65535 &&
          f.c[0].y == 65535, "bamboo hover, clamped");
    p[1] = 0xE1; p[6] = 0xFF; p[7] = 0x03;
    CHECK(feed(p, 10, 0) == TWC_PEN && (f.c[0].flags & TW_CF_TIP) && rep[6] == 0xFF &&
          rep[7] == 3, "bamboo tip and pressure");
    p[1] = 0xE4;
    CHECK(feed(p, 10, 0) == TWC_PEN && (f.c[0].flags & TW_CF_BARREL), "bamboo second switch");
    p[1] = 0xE9;
    CHECK(feed(p, 9, 0) == TWC_PEN && (f.c[0].flags & TW_CF_ERASER), "bamboo eraser, 9 bytes");
    p[1] = 0x00;
    CHECK(feed(p, 10, 0) == TWC_PEN && f.n == 0, "bamboo leaves");
    CHECK(feed(p, 10, 0) == TWC_NONE, "bamboo gone once");
    CHECK(twc_input(&st, p, 20, &o) == TWC_NONE, "bamboo touch packet ignored");
}

static void test_tpc_pen(void)
{
    tw_u8 p[8];
    CHECK(start(9, 0x102, 0x1209, tpc_pen_rd, sizeof(tpc_pen_rd)) && !st.is_touch,
          "tablet pc pen start");
    CHECK(st.xmax == 26000 && st.ymax == 16000 && st.pmax == 255, "ranges from the descriptor");
    graphire8(p, 0x21, 13000, 16000, 200);
    CHECK(feed(p, 8, 0) == TWC_PEN && (f.c[0].flags & TW_CF_TIP) && near(f.c[0].x, 32767) &&
          f.c[0].y == 65535 && rep[6] == 200, "tpc tip and pressure");
    p[1] = 0x22;
    CHECK(feed(p, 8, 0) == TWC_PEN && (f.c[0].flags & TW_CF_BARREL), "tpc side switch");
    p[1] = 0x00;
    CHECK(feed(p, 8, 0) == TWC_PEN && f.n == 0, "tpc leaves");
    p[1] = 0x28;                                    /* inverted on entry: the eraser */
    CHECK(feed(p, 8, 1) == TWC_PEN && (f.c[0].flags & TW_CF_ERASER), "tpc eraser hover");
    p[1] = 0x25;
    CHECK(feed(p, 8, 0) == TWC_PEN && (f.c[0].flags & (TW_CF_TIP | TW_CF_ERASER)) ==
          (TW_CF_TIP | TW_CF_ERASER), "tpc erasing");
    CHECK(twc_release(&st, rep) == TWC_PEN_BYTES && rep[1] == 0, "pen release");
}

static void test_tpc_single(void)
{
    tw_u8 p[10] = { 1, 0xFF, 0x0F, 0, 0, 0, 0, 0, 0, 0 };
    CHECK(start(9, 0x102, 0x1209, tpc_touch_rd, sizeof(tpc_touch_rd)) && st.is_touch &&
          st.xmax == 4095 && st.ncontacts == 1, "single touch start");
    CHECK(tw_hid_find(&shown, TW_APP_TOUCHSCREEN) >= 0 && shown.maxc_id == TWC_ID_MAXIMUM,
          "touch collection and maximum");
    CHECK(feed(p, 5, 0) == TWC_TOUCH && f.n == 1 && f.c[0].x == 65535 && f.c[0].y == 0,
          "5 byte touch");
    p[0] = 0;
    CHECK(feed(p, 5, 0) == TWC_TOUCH && f.n == 0 && rep[1] == 0 && rep[8] == 1, "5 byte lift");
    CHECK(feed(p, 5, 0) == TWC_NONE, "lift once");
    {
        static const tw_u8 b[10] = { 6, 0, 1, 0xFF, 0x0F, 0xFF, 0x0F, 0, 0, 0 };
        static const tw_u8 other[10] = { 9, 0, 1, 0xFF, 0x0F, 0xFF, 0x0F, 0, 0, 0 };
        static const tw_u8 id[8] = { 6, 1, 0, 0, 0xFF, 0x0F, 0, 0 };
        CHECK(feed(b, 10, 0) == TWC_TOUCH && f.c[0].y == 65535, "10 byte touch");
        CHECK(feed(id, 8, 0) == TWC_TOUCH && f.c[0].x == 0 && f.c[0].y == 65535,
              "report 6 touch");
        CHECK(twc_input(&st, other, 10, &o) == TWC_NONE, "unknown 10 byte report");
        CHECK(twc_release(&st, rep) == 9 && rep[1] == 0, "touch release");
    }
}

static void test_tpc_two(void)
{
    tw_u8 p[14] = { 13, 3, 0xFF, 0x0F, 0, 0, 0, 0, 0xFF, 0x0F, 0, 0, 0, 0 };
    CHECK(start(9, 0x103, 0x1209, tpc_touch_rd, sizeof(tpc_touch_rd)) && st.ncontacts == 2,
          "two finger start");
    CHECK(feed(p, 14, 0) == TWC_TOUCH && f.n == 2 && f.c[0].x == 65535 && f.c[0].y == 0 &&
          f.c[1].x == 0 && f.c[1].y == 65535 && f.c[1].id == 1, "two fingers");
    p[1] = 2;
    CHECK(feed(p, 14, 0) == TWC_TOUCH && f.n == 1 && f.c[0].id == 1, "first finger lifts");
    p[1] = 0;
    CHECK(feed(p, 14, 0) == TWC_TOUCH && f.n == 0, "both lifted");
    CHECK(feed(p, 14, 0) == TWC_NONE, "nothing more");
}

static void test_mt(void)
{
    /* MTTPC: status, id, x, y; seven bytes, five to a packet */
    tw_u8 a[64], b[64];
    int i;
    memset(a, 0, sizeof(a));
    memset(b, 0, sizeof(b));
    a[0] = b[0] = 13;
    a[2] = 6;
    for (i = 0; i < 6; i++) {
        tw_u8 *c = (i < 5 ? a + 3 + 7 * i : b + 3);
        c[0] = 1;
        c[1] = (tw_u8)(10 + i);
        c[3] = (tw_u8)(100 * i);
        c[4] = (tw_u8)((100 * i) >> 8);
    }
    CHECK(start(0x100, 0, 0x056A, tpc_touch_rd, sizeof(tpc_touch_rd)) && st.ncontacts == 10,
          "mttpc start");
    CHECK(feed(a, 38, 0) == TWC_NONE, "first packet waits");
    CHECK(feed(b, 38, 0) == TWC_TOUCH && f.n == 6 && f.c[0].id == 10 && f.c[5].id == 15 &&
          f.c[5].x == (tw_u16)(((500u * 32767 / 4095) * 65535u + 16383) / 32767) , "six contacts");
    CHECK(twc_input(&st, a, 9, &o) == TWC_NONE && st.dropped == 1 && !st.left,
          "short multi packet");
}

/* ---- the mode switch ---- */
struct script {
    tw_u8 mode[4];
    int sets, gets, stick;
};

static int control(void *ctx, tw_u8 type, tw_u8 req, tw_u16 value, tw_u16 index, tw_u8 *data,
                   tw_u16 len, tw_u16 ms, tw_u32 *done)
{
    struct script *s = (struct script *)ctx;
    (void)ms;
    if (index != 1 || (value >> 8) != 3 || len < 2) return TB_IO_ERROR;
    if (type == 0x21 && req == 9) {
        s->sets++;
        memcpy(s->mode, data, 2);
    } else if (type == 0xA1 && req == 1) {
        s->gets++;
        data[0] = (tw_u8)value;
        data[1] = s->stick ? 0 : s->mode[1];
    } else
        return TB_IO_ERROR;
    *done = len;
    return TB_IO_OK;
}

static void nowait(void *c, tw_u32 ms) { (void)c; (void)ms; }
static int notgone(void *c) { (void)c; return 0; }

static void test_program(void)
{
    static const struct tb_io io = { control, NULL, nowait, notgone, NULL, NULL };
    struct tb_step steps[TWC_PROGRAM_MAX];
    struct tb_run_result r;
    struct script s;
    tw_u8 buf[64];
    int n;
    CHECK(start(9, 0x100, 0x1209, mouse_rd, sizeof(mouse_rd)), "start for the program");
    n = twc_program(&st, steps, TWC_PROGRAM_MAX, 1);
    CHECK(n == 3, "pen mode program");
    memset(&s, 0, sizeof(s));
    memset(&r, 0, sizeof(r));
    r.buf = buf;
    r.bufsize = sizeof(buf);
    CHECK(tb_run(steps, n, TB_MODE_START_FUNCTION, &io, &s, &r) == TB_RUN_OK && s.sets == 1 &&
          s.gets == 1 && s.mode[0] == 2 && s.mode[1] == 2 && !r.optional_failures,
          "mode set and read back");
    memset(&s, 0, sizeof(s));
    s.stick = 1;
    memset(&r, 0, sizeof(r));
    r.buf = buf;
    r.bufsize = sizeof(buf);
    CHECK(tb_run(steps, n, TB_MODE_RECOVERY_FUNCTION, &io, &s, &r) == TB_RUN_OK &&
          s.sets == 6 && s.gets == 6 && r.optional_failures == 1,
          "six mismatches end as an optional failure");
    CHECK(start(9, 0x102, 0x1209, tpc_pen_rd, sizeof(tpc_pen_rd)) &&
          twc_program(&st, steps, TWC_PROGRAM_MAX, 1) == 0, "no mode for a tablet pc pen");
    CHECK(start(9, 0x103, 0x1209, tpc_touch_rd, sizeof(tpc_touch_rd)) &&
          twc_program(&st, steps, TWC_PROGRAM_MAX, 1) == 3 && steps[0].wValue == 0x0303 &&
          st.mode[1] == 4, "multitouch mode 4 in report 3");
}

/* a frame of n MTTPC contacts, ids from 10, the one at index up lifted */
static int frame(int n, int up, int first)
{
    tw_u8 p[64];
    int i, sent = 0, kind = TWC_NONE;
    while (sent < n) {
        memset(p, 0, sizeof(p));
        p[0] = 13;
        if (!sent) p[2] = (tw_u8)n;
        for (i = 0; i < 5 && sent < n; i++, sent++) {
            tw_u8 *c = p + 3 + 7 * i;
            c[0] = (tw_u8)(sent != up);
            c[1] = (tw_u8)(first + sent);
        }
        kind = twc_input(&st, p, 38, &o);
    }
    return kind;
}

static void test_recovery(void)
{
    CHECK(start(0x100, 0, 0x056A, tpc_touch_rd, sizeof(tpc_touch_rd)), "mt start");
    CHECK(frame(2, -1, 10) == TWC_TOUCH, "two down");
    {
        tw_u8 p[38] = { 13, 0, 7 };
        p[3] = 1;
        p[4] = 99;                              /* a new frame, not finished */
        twc_input(&st, p, 38, &o);
    }
    CHECK(twc_release(&st, rep) && rep[72 - 1] == 2 && rep[2] == 11 && rep[9] == 10 && !rep[1],
          "the lift after a partial frame names the contacts left down");
    twc_reset(&st);
    CHECK(frame(1, -1, 30) == TWC_TOUCH, "one down");
    /* twelve contacts, the one that was down last and lifted */
    CHECK(frame(12, 11, 19) == TWC_TOUCH && o.n == 10, "twelve contacts");
    {
        int i, seen = 0;
        for (i = 0; i < o.n; i++)
            if (o.c[i].id == 30 && !o.c[i].down) seen = 1;
        CHECK(seen, "the lift of a contact beyond the tenth is kept");
    }
    CHECK(start(9, 0x100, 0x1209, mouse_rd, sizeof(mouse_rd)), "mouse start");
    st.mouse_id = 0;
    st.mouse_len = 4;
    {
        static const tw_u8 m[4] = { 1, 2, 3, 0 };
        CHECK(twc_input(&st, m, 4, &o) == TWC_MOUSE, "an unnumbered mouse report");
    }
    st.mouse_id = 2;
    st.mouse_len = 5;
    {
        static const tw_u8 m[5] = { 2, 1, 3, 3, 0 };
        CHECK(twc_input(&st, m, 5, &o) == TWC_MOUSE, "a mouse report 2 shorter than a pen's");
    }
    {
        const struct twc_model *m = twc_find(0x056A, 0xD1, 0);
        tw_hid_parse(&dev, mouse_rd, sizeof(mouse_rd));
        CHECK(m && !twc_start(&st, m, &dev, 20) && !twc_start(&st, m, &dev, 64) &&
              twc_start(&st, m, &dev, 10), "a Bamboo touch interface is refused");
    }
}

static void test_lifts(void)
{
    CHECK(start(0x100, 0, 0x056A, tpc_touch_rd, sizeof(tpc_touch_rd)), "mt start again");
    {
        tw_u8 p[38] = { 13, 0, 1, 1, 5, 0, 200, 0, 100, 0 };
        CHECK(twc_input(&st, p, 38, &o) == TWC_TOUCH, "one down");
        p[3] = 0;
        p[6] = p[8] = 0;                        /* a lift with no position */
        CHECK(twc_input(&st, p, 38, &o) == TWC_TOUCH && !o.c[0].down && o.c[0].x == 200 &&
              o.c[0].y == 100, "a lift keeps its place");
        CHECK(twc_release(&st, rep) && rep[2] == 5 && !rep[1],
              "a release after a decoded lift still names it");
        p[3] = 1;
        p[4] = 6;
        CHECK(twc_input(&st, p, 38, &o) == TWC_TOUCH, "another down");
        CHECK(twc_release(&st, rep) && rep[2] == 6 && rep[9] == 5 && rep[71] == 2,
              "a release names the earlier contact too");
    }
    CHECK(start(9, 0x100, 0x1209, mouse_rd, sizeof(mouse_rd)), "mouse start again");
    st.mouse_id = 2;
    st.mouse_len = 9;
    {
        static const tw_u8 p[9] = { 2, 0x81, 100, 0, 100, 0, 0, 0, 0 };
        CHECK(twc_input(&st, p, 9, &o) == TWC_PEN, "a 9 byte pen report is the pen's");
    }
}

static void test_table(void)
{
    CHECK(twc_find(0x056A, 0x10, 0x123) && twc_find(0x056A, 0xD4, 0)->family == TWC_BAMBOO,
          "shipped models by any revision");
    CHECK(!twc_find(0x056A, 0x20, 0) && !twc_find(0x1209, 9, 0x200), "unknown models");
    CHECK(twc_family("wacom-tpc") == TWC_TPC && twc_family("egalax") < 0, "decoder names");
    CHECK(start(0x90, 0, 0x056A, tpc_pen_rd, sizeof(tpc_pen_rd)), "pen only tablet pc");
    CHECK(!start(0x90, 0, 0x056A, tpc_touch_rd, sizeof(tpc_touch_rd)), "it has no touch");
}

int main(void)
{
    test_graphire();
    test_bamboo();
    test_tpc_pen();
    test_tpc_single();
    test_tpc_two();
    test_mt();
    test_program();
    test_recovery();
    test_lifts();
    test_table();
    printf("%s %d checks, %d failed\n", failed ? "FAILED" : "PASS", checks, failed);
    return failed ? 1 : 0;
}
