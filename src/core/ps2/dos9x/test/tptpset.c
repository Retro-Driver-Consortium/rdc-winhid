/* SPDX-License-Identifier: GPL-2.0-only */
/* The built-in pad's settings (ptpcfg.h), each off, on and at a limit, over the
   models and helpers of ps2test.c. */
#define main ps2test_main
#include "ps2test.c"
#undef main

#ifdef PKG_HID
static const struct ptp_cfg plain_cfg = PTP_CFG_DEFAULTS;
static struct ptp *eng;

static void begin(void)
{
    if (eng) ptp_free(eng);
    eng = ptp_new_abs(0, 6000, 0, 4000, 100000, 60000, plat_mouse);
    ev_reset();
}

static void touch(int n, int x, int y)
{
    struct ptp_contact c[3];
    int i;
    for (i = 0; i < n; i++) {
        c[i].id = (u8)i;
        c[i].x = x + i * 800;
        c[i].y = y;
    }
    ptp_contacts(eng, c, n, 0);
    run(10);
}

static void lift(void) { ptp_contacts(eng, NULL, 0, 0); }

/* a tap of the given length, then long enough for its click to end */
static int tap_clicks(u32 ms)
{
    begin();
    touch(1, 3000, 2000);
    run(ms - 10);
    lift();
    run(1500);
    return ev_clicks[0];
}

/* is the tapped button still down this long after the tap? */
static int held_after_tap(u32 ms)
{
    int held;
    begin();
    touch(1, 3000, 2000);
    lift();
    run(ms);
    held = ev_btn;
    run(1500);
    return held;
}

/* tap, down again and move: the button the movement is made with */
static int drag_button(void)
{
    int i, held;
    begin();
    touch(1, 3000, 2000);
    lift();
    run(30);
    for (i = 0; i < 10; i++) touch(1, 3000 + i * 100, 2000);
    run(100);
    held = ev_btn;
    lift();
    run(1500);
    return held;
}

/* tap, down again while the tap's click is still held and move at once: the button that
   the first motion goes out with */
static int early_motion_button(void)
{
    int held;
    begin();
    touch(1, 3000, 2000);
    lift();
    run(20);
    touch(1, 3000, 2000);
    touch(1, 3300, 2000);
    held = ev_btn;
    lift();
    run(1500);
    return held;
}

static void move(int fingers, int stepx, int stepy)
{
    int i;
    begin();
    for (i = 0; i < 20; i++) touch(fingers, 1000 + i * stepx, 1000 + i * stepy);
    lift();
    run(1500);
}

/* a pad with a very wide range, the button held with two fingers down: the largest
   products the engine makes, at the fastest settings */
static void test_wide_range(void)
{
    struct ptp_contact c[2] = {{0, 100000, 500000}, {1, 600000, 500000}};

    if (eng) ptp_free(eng);
    eng = ptp_new_abs(0, 1000000, 0, 1000000, 100000, 60000, plat_mouse);
    ptp_cfg = plain_cfg;
    ptp_cfg.speed = 1000;
    ptp_contacts(eng, c, 2, 1);
    run(10);
    ev_reset();
    c[0].x += 300000;
    ptp_contacts(eng, c, 2, 1);
    CHECK(ev_dx == 2400 && !ev_dy, "wide pad at speed 1000: %d %d", ev_dx, ev_dy);
    ptp_contacts(eng, c, 0, 0);
    run(1500);
    ptp_cfg = plain_cfg;
    ptp_cfg.scroll_speed = 1000;
    ptp_contacts(eng, c, 2, 0);
    run(10);
    ev_reset();
    c[0].y += 300000;
    c[1].y += 300000;
    ptp_contacts(eng, c, 2, 0);
    CHECK(ev_dz == -72 && !ev_dw, "wide pad at scroll speed 1000: %d %d", ev_dz, ev_dw);
    ptp_contacts(eng, c, 0, 0);
    run(1500);
    ptp_cfg = plain_cfg;
    /* 268436 * 16000 is 8704 in 32 bits */
    CHECK(finger_counts(268436, 0, 1000000, 1000) == 33 && finger_counts(0, 268436, 1000000, 1000) == 33,
          "wide pad: a fast finger is fast");
}

static void test_engine_settings(void)
{
    int plain, dx, dz, dw;

    ptp_cfg = plain_cfg;
    CHECK(tap_clicks(100) == 1, "tap: on");
    ptp_cfg.tap = 0;
    CHECK(tap_clicks(100) == 0, "tap: off");

    ptp_cfg = plain_cfg;
    CHECK(tap_clicks(200) == 1 && tap_clicks(400) == 0, "tap time: 300 ms with nothing set");
    ptp_cfg.tap_ms = ptp_cfg.drag_ms = 80;
    CHECK(tap_clicks(60) == 1 && tap_clicks(100) == 0, "tap time: 80 ms");
    ptp_cfg.tap_ms = ptp_cfg.drag_ms = 1000;
    CHECK(tap_clicks(900) == 1 && tap_clicks(1100) == 0, "tap time: 1000 ms");

    ptp_cfg = plain_cfg;
    CHECK(held_after_tap(200) == 1 && held_after_tap(350) == 0, "a tap holds its click 300 ms for a drag");
    ptp_cfg.tap_ms = ptp_cfg.drag_ms = 100;
    CHECK(held_after_tap(50) == 1 && held_after_tap(200) == 0, "tap time sets the drag wait");

    ptp_cfg = plain_cfg;
    CHECK(drag_button() == 1, "tap and drag: on");
    ptp_cfg.tapdrag = 0;
    CHECK(drag_button() == 0, "tap and drag: off");
    CHECK(early_motion_button() == 0, "tap and drag off: no motion under a tap's click");
    CHECK(held_after_tap(100) == 0 && tap_clicks(100) == 1, "tap and drag off: a tap is a short click");

    ptp_cfg = plain_cfg;
    move(2, 0, 100);
    dz = ev_dz;
    CHECK(dz < 0 && !ev_dx && !ev_dy, "scroll: fingers down, wheel down, %d", ev_dz);
    move(2, 100, 0);
    dw = ev_dw;
    CHECK(dw > 0, "scroll: fingers right, %d", ev_dw);
    ptp_cfg.scroll = 1;
    move(2, 0, 100);
    CHECK(ev_dz == -dz, "natural scrolling: the wheel reversed, %d", ev_dz);
    move(2, 100, 0);
    CHECK(ev_dw == -dw, "natural scrolling: sideways reversed, %d", ev_dw);
    ptp_cfg.scroll = 0;
    move(2, 0, 100);
    CHECK(!ev_dz && !ev_dw && !ev_dx && !ev_dy, "scroll off: nothing from two fingers");

    ptp_cfg = plain_cfg;
    ptp_cfg.scroll_speed = 200;
    move(2, 0, 100);
    CHECK(ev_dz <= 2 * dz + 1 && ev_dz >= 2 * dz - 1, "scroll speed 200: %d for %d", ev_dz, dz);
    ptp_cfg.scroll_speed = 10;
    move(2, 0, 100);
    CHECK(ev_dz >= dz / 10 - 1 && ev_dz <= 0, "scroll speed 10: %d for %d", ev_dz, dz);
    ptp_cfg.scroll_speed = 1000;
    move(2, 0, 100);
    CHECK(ev_dz <= 9 * dz, "scroll speed 1000: %d for %d", ev_dz, dz);
    ptp_cfg.scroll_speed = 200;
    move(2, 100, 0);
    CHECK(ev_dw >= 2 * dw - 1 && ev_dw <= 2 * dw + 1, "scroll speed 200 sideways: %d for %d", ev_dw, dw);

    ptp_cfg = plain_cfg;
    move(1, 100, 0);
    plain = ev_dx;
    CHECK(plain > 0, "pointer: moves, %d", plain);
    ptp_cfg.speed = 200;
    move(1, 100, 0);
    dx = ev_dx;
    CHECK(dx >= 2 * plain - 2 && dx <= 2 * plain + 2, "speed 200: %d for %d", dx, plain);
    ptp_cfg.speed = 10;
    move(1, 100, 0);
    CHECK(ev_dx > 0 && ev_dx <= plain / 10 + 2, "speed 10: %d for %d", ev_dx, plain);
    ptp_cfg.speed = 1000;
    move(1, 100, 0);
    CHECK(ev_dx >= 10 * plain - 10 && ev_dx <= 10 * plain + 10, "speed 1000: %d for %d", ev_dx, plain);

    ptp_cfg = plain_cfg;
    move(3, 150, 0);
    CHECK(ev_clicks[3] == 1, "three-finger swipe: on, %d", ev_clicks[3]);
    ptp_cfg.swipe = 0;
    move(3, 150, 0);
    CHECK(!ev_clicks[3] && !ev_clicks[4] && !ev_dx && !ev_dz, "three-finger swipe: off");
    ptp_cfg = plain_cfg;
}

/* the button the pad's button gives with these fingers down ('bits' as the pad reports
   it: 1 the pad or left button, 2 right, 4 middle) */
static int press(int n, const struct ptp_contact *c, int bits)
{
    int got;
    ptp_contacts(eng, c, n, 0);
    run(10);
    ptp_contacts(eng, c, n, bits);
    run(10);
    got = ev_btn;
    ptp_contacts(eng, c, n, 0);
    run(10);
    ptp_contacts(eng, NULL, 0, 0);
    run(1500);
    return got;
}

static int press1(int x, int y)
{
    struct ptp_contact c = {0, x, y};
    return press(1, &c, 1);
}

/* a clickpad's bottom right corner: the bottom 18 %, right half */
static void test_corner(void)
{
    struct ptp_contact thumb[2] = {{0, 5000, 3800}, {1, 1500, 1000}};
    struct ptp_contact drag[2] = {{0, 1000, 3800}, {1, 2500, 1500}};
    int i, got;

    ptp_cfg = plain_cfg;
    begin();
    CHECK(press1(5000, 3800) == 2, "corner: bottom right is the right button");
    CHECK(press1(1000, 3800) == 1, "corner: bottom left is the left button");
    CHECK(press1(5000, 1000) == 1, "corner: top right is the left button");
    CHECK(press1(3000, 3280) == 2 && press1(3000, 3279) == 1 && press1(2999, 3280) == 1, "corner: its edges");
    CHECK(press(2, thumb, 1) == 2, "corner: a thumb there decides while another finger rests");
    ev_reset();
    ptp_contacts(eng, thumb, 2, 1);
    run(10);
    for (i = 0; i < 5; i++) {
        thumb[1].x += 100;
        ptp_contacts(eng, thumb, 2, 1);
        run(10);
    }
    CHECK(ev_btn == 2 && ev_dx > 0, "corner: the other finger moves, button %d dx %d", ev_btn, ev_dx);
    ptp_contacts(eng, NULL, 0, 0);
    run(1500);
    ev_reset();
    ptp_contacts(eng, drag, 2, 1);
    run(10);
    drag[1].x = 5000;
    drag[1].y = 3800;
    ptp_contacts(eng, drag, 2, 1);
    run(10);
    got = ev_btn;
    CHECK(got == 1 && ev_dx > 0, "corner: a drag held from the left half stays left, %d", got);
    ptp_contacts(eng, NULL, 0, 0);
    run(1500);
    CHECK(press(2, thumb, 2) == 2 && press(2, thumb, 4) == 4, "corner: the other buttons are themselves");
    ptp_set_buttons(eng, 1);
    CHECK(press1(5000, 3800) == 1, "corner: a pad with separate buttons clicks left");
    ptp_set_buttons(eng, 0);
    eng->btn[1].off = 0;        /* a HID pad whose reports have a second button */
    CHECK(press1(5000, 3800) == 1, "corner: a pad with a second button of its own clicks left");
    {
        /* one finger up, one just above the bottom sixth: two fingers, as before */
        struct ptp_contact both[2] = {{0, 1000, 1000}, {1, 5000, 3300}};
        CHECK(press(2, both, 1) == 2, "corner: such a pad keeps its count of fingers");
    }

    /* positions that do not begin at zero (Synaptics over PS/2) */
    ptp_free(eng);
    eng = ptp_new_abs(1000, 7000, 1000, 5000, 100000, 60000, plat_mouse);
    ev_reset();
    CHECK(press1(5000, 4700) == 2 && press1(3900, 4700) == 1 && press1(5000, 4000) == 1, "corner: offset positions");

    /* a 32 bit axis */
    ptp_free(eng);
    eng = ptp_new_abs(0, 6000, 0, 200000000L, 100000, 60000, plat_mouse);
    ev_reset();
    CHECK(press1(5000, 190000000L) == 2 && press1(5000, 100000000L) == 1, "corner: a very wide axis");
}

/* TouchpadTwoFingerRight and TouchpadCornerRight, each on and off */
static void test_right_clicks(void)
{
    struct ptp_contact two[2] = {{0, 1000, 1000}, {1, 2000, 1000}};
    struct ptp_contact corner = {0, 5000, 3800};
    int on;

    for (on = 0; on < 2; on++) {
        ptp_cfg = plain_cfg;
        ptp_cfg.two_right = (u8)on;
        begin();
        ptp_contacts(eng, two, 2, 0);
        run(10);
        lift();
        run(1500);
        CHECK(ev_clicks[1] == on && ev_clicks[0] == !on, "two-finger tap right %d: right %d left %d", on,
              ev_clicks[1], ev_clicks[0]);
        CHECK(press(2, two, 1) == (on ? 2 : 1), "two fingers pressing, right %d", on);
        ptp_cfg = plain_cfg;
        ptp_cfg.corner_right = (u8)on;
        CHECK(press(1, &corner, 1) == (on ? 2 : 1), "corner press, right %d", on);
    }
    /* a two-finger tap that is a left click does not wait for a drag */
    ptp_cfg = plain_cfg;
    ptp_cfg.two_right = 0;
    begin();
    ptp_contacts(eng, two, 2, 0);
    run(10);
    lift();
    run(100);
    CHECK(!ev_btn, "two-finger left click ends at once");
    run(1500);
    begin();
    ptp_contacts(eng, two, 2, 0);
    run(10);
    lift();
    run(10);
    touch(1, 3000, 2000);
    run(200);
    CHECK(!ev_btn, "a touch right after a two-finger left click drags nothing");
    lift();
    run(1500);
    ev_reset();
    ptp_contacts(eng, two, 2, 0);
    run(10);
    lift();
    run(10);
    touch(1, 3000, 2000);
    lift();
    run(1500);
    CHECK(ev_clicks[0] == 2, "a tap right after a two-finger left click is its own, %d", ev_clicks[0]);
    /* a tap, then a two-finger tap whose second finger lands late */
    for (on = 0; on < 2; on++) {
        ptp_cfg = plain_cfg;
        ptp_cfg.two_right = (u8)on;
        begin();
        touch(1, 3000, 2000);
        lift();
        run(20);
        touch(1, 3000, 2000);
        ev_reset();
        touch(2, 3040, 2000);           /* the first finger moves a little as the second lands */
        CHECK(!ev_dx && !ev_dy, "a late second finger moves no pointer: %d %d", ev_dx, ev_dy);
        lift();
        run(1500);
        CHECK(ev_clicks[1] == on && ev_clicks[0] == 1 - on && !ev_btn, "a late second finger, right %d: %d %d", on,
              ev_clicks[1], ev_clicks[0]);
    }
    ptp_cfg = plain_cfg;
    /* a drag that has moved 2 mm, then a second finger */
    begin();
    touch(1, 3000, 2000);
    lift();
    run(20);
    touch(1, 3000, 2000);
    touch(1, 3120, 2000);
    CHECK(ev_btn == 1 && ev_dx > 0, "a tap's drag moves: button %d dx %d", ev_btn, ev_dx);
    ev_reset();
    touch(2, 3120, 2000);
    CHECK(ev_btn == 1, "a second finger does not end a drag that has moved, %d", ev_btn);
    lift();
    run(1500);
    CHECK(!ev_btn && ev_clicks[0] == 1 && !ev_clicks[1], "it lets go once, with no second click: %d %d", ev_clicks[0],
          ev_clicks[1]);
    /* out and back again is a move too */
    begin();
    touch(1, 3000, 2000);
    lift();
    run(20);
    touch(1, 3000, 2000);
    touch(1, 3120, 2000);
    touch(1, 3000, 2000);
    CHECK(!ev_dx && ev_btn == 1, "a tap's drag out and back: dx %d button %d", ev_dx, ev_btn);
    touch(2, 3000, 2000);
    CHECK(ev_btn == 1, "a second finger does not end it either, %d", ev_btn);
    lift();
    run(1500);
    /* a pad with buttons of its own and positions that do not begin at zero */
    ptp_free(eng);
    eng = ptp_new_abs(0, 6000, 1000, 5000, 100000, 60000, plat_mouse);
    ptp_set_buttons(eng, 1);
    ev_reset();
    touch(1, 3000, 4000);
    lift();
    run(20);
    touch(1, 3000, 4000);
    touch(2, 3000, 4000);
    {
        /* one of them moves on: neither rests in the bottom sixth, so no pointer */
        struct ptp_contact on[2] = {{0, 3000, 4000}, {1, 3900, 4000}};
        ev_reset();
        ptp_contacts(eng, on, 2, 0);
        run(10);
        CHECK(!ev_dx && !ev_dy, "such a pad's bottom sixth starts at its own bottom: %d %d", ev_dx, ev_dy);
        ptp_contacts(eng, on, 2, 0);
    }
    ev_reset();
    lift();
    run(1500);
    CHECK(ev_clicks[1] == 1 && !ev_clicks[0], "a late second finger high on such a pad: %d %d", ev_clicks[1],
          ev_clicks[0]);
    /* in its bottom sixth too: it has no button area, and the finger counts */
    ev_reset();
    touch(1, 3000, 4500);
    lift();
    run(20);
    touch(1, 3000, 4500);
    touch(2, 3000, 4500);
    lift();
    run(1500);
    CHECK(ev_clicks[1] == 1 && ev_clicks[0] == 1, "a late second finger low on such a pad: %d %d", ev_clicks[1],
          ev_clicks[0]);
}

/* An I2C touch pad by its report descriptor: one finger, button 1 alone and a
   Pad Type feature report */
static const u8 pad_rd[] = {
    0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    0x09, 0x22, 0xA1, 0x02,
    0x15, 0x00, 0x25, 0x01, 0x09, 0x42, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x07, 0x81, 0x01,
    0x75, 0x08, 0x25, 0x0A, 0x09, 0x51, 0x81, 0x02,
    0x05, 0x01, 0x26, 0x70, 0x17, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02,
    0x26, 0xA0, 0x0F, 0x09, 0x31, 0x81, 0x02,
    0xC0,
    0x05, 0x0D, 0x25, 0x0A, 0x75, 0x08, 0x09, 0x54, 0x81, 0x02,
    0x05, 0x09, 0x09, 0x01, 0x25, 0x01, 0x75, 0x01, 0x81, 0x02, 0x75, 0x07, 0x81, 0x01,
    0x05, 0x0D, 0x85, 0x02, 0x09, 0x59, 0x25, 0x0F, 0x75, 0x08, 0xB1, 0x02,
    0xC0
};

/* One frame of that pad, a report for each finger: the first with the count. */
static void hid_frame(int n, int y, int button)
{
    int i;

    for (i = 0; i < n || !i; i++) {
        u8 r[9] = {1, 0, 0, 0, 0, 0, 0, 0, 0};
        int x = i ? 2000 : 5000;

        r[1] = (u8)(n != 0);
        r[2] = (u8)i;
        r[3] = (u8)x;
        r[4] = (u8)(x >> 8);
        r[5] = (u8)y;
        r[6] = (u8)(y >> 8);
        r[7] = (u8)(i ? 0 : n ? n : 1);
        r[8] = (u8)button;
        ptp_input(eng, r, sizeof(r));
    }
    run(10);
}

/* The pad of that Pad Type pressed in its bottom right corner, or with two fingers
   above the button area: the button it gives */
static int hid_press(u8 type, int two)
{
    u8 id = 0;
    int n = two ? 2 : 1, y = two ? 1000 : 3800, got;

    if (eng) ptp_free(eng);
    eng = ptp_new(pad_rd, (int)sizeof(pad_rd));
    ev_reset();
    if (!eng || ptp_type_report(eng, &id) != 1 || id != 2) return -1;
    ptp_set_type(eng, &type, 1);
    hid_frame(n, y, 0);
    hid_frame(n, y, 1);
    got = ev_btn;
    hid_frame(n, y, 0);
    hid_frame(0, 0, 0);
    run(1500);
    return got;
}

/* Another collection's Pad Type before the touch pad's, a report ID changed only
   between Push and Pop */
static int parsed_type(const u8 *extra, int extra_len, int at_end, u8 value)
{
    static u8 rd[sizeof(pad_rd) + 32];
    u8 id = 0, data[16] = {0};
    int n = 0, len;

    if (!at_end) {
        memcpy(rd, extra, (size_t)extra_len);
        n = extra_len;
        memcpy(rd + n, pad_rd, sizeof(pad_rd));
        n += (int)sizeof(pad_rd);
    } else {                            /* before the touch pad collection ends */
        memcpy(rd, pad_rd, sizeof(pad_rd) - 1);
        n = (int)sizeof(pad_rd) - 1;
        memcpy(rd + n, extra, (size_t)extra_len);
        n += extra_len;
        rd[n++] = 0xC0;
    }
    if (eng) ptp_free(eng);
    eng = ptp_new(rd, n);
    if (!eng) return -1;
    len = ptp_type_report(eng, &id);
    data[0] = value;
    if (len > 0) ptp_set_type(eng, data, len);
    return id;
}

static void test_pad_type_parse(void)
{
    static const u8 other[] = {0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x07, 0x09, 0x59, 0x25, 0x0F, 0x75, 0x08,
                               0x95, 0x01, 0xB1, 0x02, 0xC0};
    u8 pushed[sizeof(pad_rd)];
    u8 id = 0;
    int i, n = 0;

    CHECK(parsed_type(other, (int)sizeof(other), 0, 2) == 2 && eng->realbtn, "Pad Type is the touch pad's own");
    /* the pad's feature report with the ID changed and restored before the Pad Type */
    for (i = 0; i < (int)sizeof(pad_rd); i++) pushed[i] = pad_rd[i];
    {
        static u8 rd[sizeof(pad_rd) + 4];
        for (i = 0; pad_rd[i] != 0x85 || pad_rd[i + 1] != 0x02; i++) ;
        memcpy(rd, pad_rd, (size_t)i + 2);
        n = i + 2;
        rd[n++] = 0xA4;                 /* push */
        rd[n++] = 0x85;
        rd[n++] = 0x05;
        rd[n++] = 0xB4;                 /* pop */
        memcpy(rd + n, pushed + i + 2, sizeof(pad_rd) - (size_t)i - 2);
        n += (int)sizeof(pad_rd) - i - 2;
        if (eng) ptp_free(eng);
        eng = ptp_new(rd, n);
        CHECK(eng && ptp_type_report(eng, &id) == 1 && id == 2, "Push and Pop keep the report ID, %d", id);
    }
    if (eng) {
        /* bit counts no report has */
        eng->typebits = 0x7FFFFFFF;
        CHECK(!ptp_type_report(eng, &id), "a huge Pad Type report is not asked for");
        eng->typebits = -64;
        CHECK(!ptp_type_report(eng, &id), "nor a negative one");
    }
}

static void test_pad_type(void)
{
    ptp_cfg = plain_cfg;
    CHECK(hid_press(0, 0) == 2, "a HID clickpad's corner is the right button");
    CHECK(hid_press(2, 0) == 1, "Pad Type 2: its separate button stays the left one");
    CHECK(hid_press(0, 1) == 2 && hid_press(2, 1) == 1, "Pad Type 2: also with two fingers on the pad");
}

/* a pad that counts one finger only: its right edge */
static int edge_stop = -1;      /* edge scrolling is switched off before this step */

static void edge_stroke(void)
{
    int i;
    int step = (ymax - ymin) / 24;

    ev_reset();
    pointer_events = 0;
    for (i = 0; i <= 8; i++) {
        if (i == edge_stop) ptp_cfg.edge = 0;
        syn_btn(xmax - 100, 2000 + i * step, 60, 0, 0);
    }
    syn_btn(0, 0, 0, 0, 0);
    run(1500);
}

static void test_syn_edge_settings(void)
{
    int dz;

    ptp_cfg = plain_cfg;
    if (!syn_test_probe(6)) {
        CHECK(0, "single-finger pad probe");
        return;
    }
    edge_stroke();
    dz = ev_dz;
    CHECK(dz > 3 && !pointer_events, "edge scrolling: on, %d", dz);
    ptp_cfg.edge = 0;
    edge_stroke();
    CHECK(!ev_dz && pointer_events, "edge scrolling: off, the pointer moves");
    ptp_cfg = plain_cfg;
    edge_stop = 4;
    edge_stroke();
    edge_stop = -1;
    CHECK(ev_dz == dz && !pointer_events, "edge scrolling: switched off in a stroke, it goes on to its end, %d", ev_dz);
    edge_stroke();
    CHECK(!ev_dz && pointer_events, "edge scrolling: and is off then");
    ptp_cfg = plain_cfg;
    ptp_cfg.scroll = 1;
    edge_stroke();
    CHECK(ev_dz == -dz, "edge scrolling follows the direction, %d", ev_dz);
    ptp_cfg = plain_cfg;
    ptp_cfg.scroll_speed = 200;
    edge_stroke();
    CHECK(ev_dz >= 2 * dz - 2, "edge scrolling follows the speed, %d for %d", ev_dz, dz);
    ptp_cfg.scroll_speed = 1000;
    edge_stroke();
    CHECK(ev_dz >= 9 * dz, "edge scrolling at speed 1000, %d for %d", ev_dz, dz);
    ptp_cfg = plain_cfg;
}

static void alps_edge_stroke(void)
{
    int i;

    ev_reset();
    for (i = 0; i <= 8; i++) alps_frame(0xF8, 920, 500 - i * 32, 50, 0, 0);
    alps_frame(0xF8, 0, 0, 0, 0, 0);
    run(1500);
}

static void test_alps_edge_settings(void)
{
    int dz;

    ptp_cfg = plain_cfg;
    if (!alps_test_probe(0x73, 0x02, 0x0A, 0, "settings v2")) return;
    alps_edge_stroke();
    dz = ev_dz;
    CHECK(dz == 8 && !ev_dx && !ev_dy, "ALPS edge: on, %d", dz);
    ptp_cfg.edge = 0;
    alps_edge_stroke();
    CHECK(!ev_dz && ev_dy, "ALPS edge: off, the pointer moves");
    ptp_cfg = plain_cfg;
    ptp_cfg.scroll = 1;
    alps_edge_stroke();
    CHECK(ev_dz == -dz, "ALPS edge follows the direction, %d", ev_dz);
    ptp_cfg = plain_cfg;
    ptp_cfg.scroll_speed = 200;
    alps_edge_stroke();
    CHECK(ev_dz == 2 * dz, "ALPS edge follows the speed, %d", ev_dz);
    ptp_cfg.scroll_speed = 800;
    alps_edge_stroke();
    CHECK(ev_dz == 8 * dz, "ALPS edge at speed 800, %d", ev_dz);
    ptp_cfg.scroll_speed = 801;
    alps_edge_stroke();
    CHECK(ev_dz == 8 * dz, "ALPS edge: one percent more is not a quarter more, %d", ev_dz);
    ptp_cfg = plain_cfg;
}
#endif

int main(void)
{
#ifdef PKG_HID
    test_engine_settings();
    test_wide_range();
    test_corner();
    test_right_clicks();
    test_pad_type();
    test_pad_type_parse();
    test_syn_edge_settings();
    test_alps_edge_settings();
#endif
    printf("tptpset: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
