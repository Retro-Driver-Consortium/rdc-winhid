/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of the gesture engine of RDCHID.VXD (../ptp.c). Built with altered
 * copies by build.sh. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "usb.h"
#include "hidtrace.h"
#undef HID_LOG
#undef HID_LOG_DEBUG2
#define HID_LOG(level, arguments) ((void)0)
#define HID_LOG_DEBUG2(level, arguments) ((void)0)
#include "ptp-under-test.inc"

u32 irq_save(void) { return 0; }
void irq_restore(u32 f) { (void)f; }

static u32 now_ms = 10000;
static struct { int dx, dy, dz, dw, buttons, calls; } out;
static int fails, checks;

u32 plat_ms(void) { return now_ms; }
void plat_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    out.dx += dx;
    out.dy += dy;
    out.dz += dz;
    out.dw += dw;
    out.buttons = buttons;
    out.calls++;
}

static void chk(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s\n", what);
    }
}

/* A pad of 1000 x 600 units over 100 x 60 mm: a unit is 0.1 mm. */
static struct ptp *pad(void)
{
    struct ptp *p = ptp_new_abs(100, 1100, 50, 650, 100000, 60000, NULL);

    memset(&out, 0, sizeof(out));
    now_ms += 5000;
    return p;
}

static void at(struct ptp *p, int n, int x1, int y1, int x2, int y2, int buttons)
{
    struct ptp_contact c[2];

    c[0].id = 1, c[0].x = x1, c[0].y = y1;
    c[1].id = 2, c[1].x = x2, c[1].y = y2;
    now_ms += 10;
    ptp_contacts(p, c, n, buttons);
    ptp_tick();
}

static void wait_ms(u32 ms)
{
    now_ms += ms;
    ptp_tick();
}

/* Record 0047. */
static void test_live(void)
{
    struct rdch_live_row row;
    struct ptp *p = pad();
    int x;

    rdch_live.on = 0;
    at(p, 1, 500, 300, 0, 0, 0);
    at(p, 0, 0, 0, 0, 0, 0);
    wait_ms(500);
    chk(!p->live.events, "live: nothing is collected unasked");
    rdch_live_row(&row, 1, 1, RDCH_LV_KIND_PAD, 1);
    rdch_live_ask(&rdch_live, now_ms, 1);
    ptp_live(p, &row, 0, now_ms);
    chk(row.x_min == 100 && row.x_max == 1100 && row.y_min == 50 && row.y_max == 650 && row.width_mm10 == 1000 &&
        row.height_mm10 == 600 && (row.flags & RDCH_LV_S_RANGE) && row.max_contacts, "live: the pad's place and size");
    chk(!row.contacts && !(row.flags & RDCH_LV_S_DATA), "live: a pad at rest");
    for (x = 0; x < 10; x++) at(p, 2, 500 + x, 300, 800, 300, x > 5);
    rdch_live_row(&row, 1, 1, RDCH_LV_KIND_PAD, 1);
    ptp_live(p, &row, 1, now_ms);
    chk(row.contacts == 2 && row.fingers == 2 && row.c[0].x == 509 && row.c[0].y == 300 && row.c[0].id == 1 && row.c[1].x == 800 &&
        (row.c[0].flags & RDCH_LV_C_TOUCH), "live: two fingers and their places");
    chk(row.hw_buttons == 1 && row.touches == 1 && row.sent_buttons && row.presses[1] == 1, "live: the pad's button and what it gave");
    rdch_live_row(&row, 1, 1, RDCH_LV_KIND_PAD, 1);
    ptp_live(p, &row, 0, now_ms);
    chk(!row.contacts && !row.fingers, "live: Status says at rest");
    at(p, 2, 500, 300, 500, 300, 0);
    rdch_live_row(&row, 1, 1, RDCH_LV_KIND_PAD, 1);
    ptp_live(p, &row, 1, now_ms);
    chk(row.contacts == 1 && row.fingers == 2, "live: a pad that counts names one place");
    at(p, 0, 0, 0, 0, 0, 0);
    rdch_live_row(&row, 1, 1, RDCH_LV_KIND_PAD, 1);
    ptp_live(p, &row, 1, now_ms);
    chk(row.lifts == 1 && !row.contacts, "live: they leave");
    wait_ms(2000);
    at(p, 1, 500, 300, 0, 0, 0);
    chk(!rdch_live.on, "live: nobody asks any more");
    at(p, 0, 0, 0, 0, 0, 0);
    wait_ms(1000);
    ptp_free(p);
}

/* Record 0048, section 4: settings read again in a touch begin with the next one. */
static void test_reload(void)
{
    static const struct ptp_cfg plain = PTP_CFG_DEFAULTS;
    struct ptp *p;
    int x, before;

    ptp_cfg = plain;
    p = pad();
    for (x = 0; x < 5; x++) at(p, 1, 400 + x * 10, 300, 0, 0, 0);
    before = out.dx;
    ptp_cfg.speed = 200;
    for (; x < 9; x++) at(p, 1, 400 + x * 10, 300, 0, 0, 0);
    chk(before > 0 && out.dx == 2 * before, "reload: a finger that moves keeps its speed");
    at(p, 0, 0, 0, 0, 0, 0);
    wait_ms(1000);
    out.dx = 0;
    for (x = 0; x < 5; x++) at(p, 1, 400 + x * 10, 300, 0, 0, 0);
    chk(out.dx == 2 * before, "reload: the next one has the new speed");
    at(p, 0, 0, 0, 0, 0, 0);
    wait_ms(1000);
    ptp_cfg = plain;
    /* a tap's click pending: its drag is what the tap began */
    at(p, 1, 400, 300, 0, 0, 0);
    at(p, 0, 0, 0, 0, 0, 0);
    chk(out.buttons == 1 && ptp_settings_wait(), "reload: a tap is held");
    ptp_cfg.tapdrag = 0;
    for (x = 0; x < 9; x++) at(p, 1, 400 + x * 10, 300, 0, 0, 0);
    chk(out.buttons == 1, "reload: a drag stays one");
    at(p, 0, 0, 0, 0, 0, 0);
    wait_ms(1000);
    chk(!out.buttons && !ptp_settings_wait(), "reload: and ends");
    ptp_cfg = plain;
    ptp_free(p);
}

static int ctrl, ctrl_calls, ctrl_late, ctrl_refused, zoomed_plain;

static int key(int what)
{
    if (what == PTP_CTRL_WAITS) return ctrl_late;
    ctrl_calls++;
    if (what == PTP_CTRL_DOWN && ctrl_refused) return 0;
    ctrl = what;
    return 1;
}

/* Two fingers this far apart around the middle, in units of 0.1 mm. */
static void spread(struct ptp *p, int apart, int y)
{
    int before = out.dz;

    at(p, 2, 600 - apart / 2, y, 600 + apart / 2, y, 0);
    if (out.dz != before && !ctrl) zoomed_plain++;
}

static struct ptp *pinch_pad(void)
{
    ptp_cfg.pinch = 1;
    ptp_ctrl = key;
    ctrl = ctrl_calls = ctrl_late = ctrl_refused = zoomed_plain = 0;
    return pad();
}

static void test_pinch(void)
{
    static const struct ptp_cfg plain = PTP_CFG_DEFAULTS;
    struct ptp *p = pinch_pad(), *q;
    int i;

    /* 30 mm apart in 1 mm steps: 5 mm a wheel step */
    for (i = 0; i <= 30; i++) spread(p, 300 + i * 10, 300);
    chk(out.dz == 6 && !out.dw && ctrl == 1 && ctrl_calls == 1, "pinch: apart zooms in with Ctrl");
    for (; i >= 0; i--) spread(p, 300 + i * 10, 300);
    chk(out.dz >= -1 && out.dz <= 1, "pinch: together zooms out again");
    chk(ctrl == 1 && ctrl_calls == 1 && !zoomed_plain, "pinch: Ctrl stays between the steps");
    at(p, 0, 0, 0, 0, 0, 0);
    chk(ctrl == 1, "pinch: Ctrl stays for the last step");
    wait_ms(1400);
    chk(ctrl == 1, "pinch: while the wheel is on its way");
    wait_ms(150);
    chk(!ctrl && ctrl_calls == 2 && !out.buttons, "pinch: Ctrl goes up, and no tap");
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    at(p, 0, 0, 0, 0, 0, 0);
    chk(ctrl == 1 && !out.buttons, "pinch: a quick one is no tap");
    at(p, 1, 400, 300, 0, 0, 0);
    chk(!ctrl, "pinch: the next touch ends it at once");
    at(p, 0, 0, 0, 0, 0, 0);
    wait_ms(1000);
    ptp_free(p);

    p = pinch_pad();
    for (i = 0; i <= 8; i++) spread(p, 300 + i * 10, 300);
    chk(!out.dz && !ctrl_calls, "pinch: 8 mm is none yet");
    at(p, 0, 0, 0, 0, 0, 0);
    ptp_free(p);

    /* a scroll whose fingers drift apart a little stays one, and loses nothing */
    p = pinch_pad();
    for (i = 0; i <= 20; i++) spread(p, 300 + i * 2, 200 + i * 10);
    chk(out.dz == -8 && !ctrl_calls, "pinch: a scroll stays a scroll");
    for (i = 0; i <= 20; i++) spread(p, 340 + i * 10, 400);
    chk(out.dz == -8 && !ctrl_calls, "pinch: and never turns into a pinch");
    at(p, 0, 0, 0, 0, 0, 0);
    ptp_free(p);

    /* both limits in one report: they went further than they parted */
    p = pinch_pad();
    spread(p, 300, 100);
    spread(p, 300, 100);
    spread(p, 390, 250);
    chk(out.dz == -6 && !ctrl_calls, "pinch: what they did more of");
    at(p, 0, 0, 0, 0, 0, 0);
    ptp_free(p);

    /* fingers that also drift: nothing scrolls before it is decided */
    p = pinch_pad();
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300 + i * 4);
    chk(out.dz == 2 && ctrl == 1, "pinch: the drift of its beginning is no scroll");
    at(p, 0, 0, 0, 0, 0, 0);
    ptp_free(p);

    /* the key is slower than the wheel */
    p = pinch_pad();
    ctrl_late = 1;
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    chk(!out.dz && ctrl == 1, "pinch: the wheel waits for Ctrl");
    ctrl_late = 0;
    ptp_tick();
    chk(out.dz == 2 && ctrl == 1, "pinch: then it turns");
    ctrl_late = 1;
    for (; i <= 17; i++) spread(p, 300 + i * 10, 300);
    wait_ms(200);
    chk(ctrl == 1 && out.dz == 2, "pinch: a key that never arrives gives no wheel, and the step before it keeps Ctrl");
    ctrl_late = 0;
    wait_ms(200);
    chk(out.dz == 2, "pinch: nor later");
    /* the key arrives behind the time, and before anything looked */
    at(p, 0, 0, 0, 0, 0, 0);
    ctrl_late = 1;
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    now_ms += 200;
    ctrl_late = 0;
    ptp_tick();
    chk(!ctrl && out.dz == 2, "pinch: a key behind the time gives no wheel and lets Ctrl go");
    /* a step long after the one before it has its own time */
    at(p, 0, 0, 0, 0, 0, 0);
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    chk(out.dz == 4, "pinch: again");
    wait_ms(1000);
    ctrl_late = 1;
    for (; i <= 17; i++) spread(p, 300 + i * 10, 300);
    ctrl_late = 0;
    ptp_tick();
    chk(out.dz == 5 && ctrl == 1, "pinch: a step after a pause");
    at(p, 0, 0, 0, 0, 0, 0);
    ptp_free(p);

    /* two pads, one key */
    p = pinch_pad();
    q = ptp_new_abs(100, 1100, 50, 650, 100000, 60000, NULL);
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    at(p, 0, 0, 0, 0, 0, 0);
    wait_ms(1000);
    for (i = 0; i <= 12; i++) spread(q, 300 + i * 10, 300);
    chk(ctrl_calls == 1 && out.dz == 4, "pinch: a second pad has the same Ctrl");
    wait_ms(600);
    chk(ctrl == 1 && !p->ctrl && q->ctrl, "pinch: the first one leaves it down");
    ptp_free(q);
    chk(!ctrl && ctrl_calls == 2, "pinch: the last one does not");
    ptp_free(p);

    p = pinch_pad();
    ctrl_refused = 1;
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    chk(!out.dz && !ctrl, "pinch: no key, no wheel");
    ptp_free(p);

    /* what ends it */
    p = pinch_pad();
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    at(p, 2, 500, 300, 700, 300, 1);
    chk(!ctrl && out.buttons, "pinch: a click is no Ctrl and click");
    at(p, 0, 0, 0, 0, 0, 0);
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    chk(ctrl == 1, "pinch: once more");
    ptp_reset(p);
    chk(!ctrl, "pinch: a reset lets Ctrl go");
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    ptp_free(p);
    chk(!ctrl, "pinch: so does the pad's end");

    p = pinch_pad();
    ptp_cfg.scroll = 0;
    for (i = 0; i <= 20; i++) spread(p, 300, 200 + i * 10);
    chk(!out.dz, "pinch: scrolling off stays off");
    at(p, 0, 0, 0, 0, 0, 0);
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    chk(out.dz == 2, "pinch: and the pinch works without it");
    ptp_free(p);

    ptp_cfg = plain;
    p = pad();
    for (i = 0; i <= 30; i++) spread(p, 300 + i * 10, 300);
    chk(!out.dz && !ctrl, "pinch: off");
    at(p, 0, 0, 0, 0, 0, 0);
    for (i = 0; i <= 20; i++) spread(p, 300, 200 + i * 10);
    chk(out.dz == -8, "pinch: off, it scrolls");
    ptp_free(p);
    ptp_cfg.pinch = 1;
    ptp_ctrl = NULL;
    p = pad();
    for (i = 0; i <= 20; i++) spread(p, 300, 200 + i * 10);
    chk(out.dz == -8, "pinch: without a way for the key it scrolls");
    at(p, 0, 0, 0, 0, 0, 0);
    for (i = 0; i <= 12; i++) spread(p, 300 + i * 10, 300);
    chk(out.dz == -8, "pinch: and gives no wheel for a pinch");
    ptp_free(p);
    ptp_cfg = plain;
}

static void tap(struct ptp *p)
{
    at(p, 1, 400, 300, 0, 0, 0);
    at(p, 0, 0, 0, 0, 0, 0);
}

static void test_draglock(void)
{
    static const struct ptp_cfg plain = PTP_CFG_DEFAULTS;
    struct ptp *p;
    int i, lock;

    for (lock = 0; lock < 2; lock++) {
        ptp_cfg = plain;
        ptp_cfg.draglock = (u8)lock;
        p = pad();
        tap(p);
        for (i = 0; i < 10; i++) at(p, 1, 400 + i * 10, 300, 0, 0, 0);
        at(p, 0, 0, 0, 0, 0, 0);
        chk(out.buttons == lock, "drag lock: the button after the lift");
        wait_ms(200);
        chk(out.buttons == lock, "drag lock: a moment later");
        for (i = 0; i < 10; i++) at(p, 1, 300 + i * 10, 300, 0, 0, 0);
        chk(out.buttons == lock, "drag lock: the finger comes back");
        at(p, 0, 0, 0, 0, 0, 0);
        wait_ms(299);
        chk(out.buttons == lock, "drag lock: and again");
        if (lock) {
            /* a tap lets go, and is no click of its own */
            at(p, 1, 400, 300, 0, 0, 0);
            chk(out.buttons == 1, "drag lock: a finger comes down");
            at(p, 0, 0, 0, 0, 0, 0);
            i = out.calls;
            chk(!out.buttons, "drag lock: a tap drops it");
            wait_ms(1000);
            chk(!out.buttons && out.calls == i, "drag lock: without a click");
        }
        tap(p);
        for (i = 0; i < 10; i++) at(p, 1, 400 + i * 10, 300, 0, 0, 0);
        at(p, 0, 0, 0, 0, 0, 0);
        wait_ms(301);
        chk(!out.buttons, "drag lock: the tap time ends it");
        /* the next touch is a plain one */
        for (i = 0; i < 10; i++) at(p, 1, 400 + i * 10, 300, 0, 0, 0);
        chk(!out.buttons, "drag lock: then the pointer moves alone");
        at(p, 0, 0, 0, 0, 0, 0);
        wait_ms(500);
        /* a double tap stays one */
        tap(p);
        tap(p);
        chk(out.buttons == 1, "drag lock: the second click");
        wait_ms(60);
        chk(!out.buttons, "drag lock: is short");
        wait_ms(1000);
        /* held still: nothing was dragged */
        tap(p);
        for (i = 0; i < 50; i++) at(p, 1, 400, 300, 0, 0, 0);
        at(p, 0, 0, 0, 0, 0, 0);
        chk(!out.buttons, "drag lock: a drag that did not move ends");
        wait_ms(1000);
        ptp_free(p);
    }
    /* a second finger in the drag: no lock behind it */
    p = pad();
    tap(p);
    for (i = 0; i < 10; i++) at(p, 1, 400 + i * 10, 300, 0, 0, 0);
    at(p, 2, 490, 300, 700, 300, 0);
    at(p, 0, 0, 0, 0, 0, 0);
    chk(!out.buttons, "drag lock: two fingers end it");
    wait_ms(1000);
    ptp_free(p);
    ptp_cfg = plain;
}

/* The pointer's way for one finger that goes 'step' units a report. */
static int travel(int step, int reports)
{
    struct ptp *p = pad();
    int i, before;

    for (i = 0; i < reports; i++) at(p, 1, 110 + i * step, 300, 0, 0, 0);
    before = out.dx;
    chk(!out.dy, "accel: straight");
    at(p, 0, 0, 0, 0, 0, 0);
    wait_ms(1000);
    ptp_free(p);
    return before;
}

static void test_accel(void)
{
    static const struct ptp_cfg plain = PTP_CFG_DEFAULTS;
    int step, v, off, on, percent;

    /* 1 unit of 1000 is 1.6 counts of the 1600, and 0.8 pointer counts */
    for (step = 1; step < 40; step++) {
        ptp_cfg = plain;
        off = travel(step, 21);
        ptp_cfg.accel = 1;
        on = travel(step, 21);
        v = step * 1600 / 1000;
        percent = v >= 33 ? 220 : v < 3 ? 70 + v * 10 : 100 + (v - 3) * 4;
        chk(off >= step * 16 - 1 && off <= step * 16, "accel: linear without it");
        chk(on >= step * 16 * percent / 100 - 1 && on <= step * 16 * percent / 100 + 1, "accel: the NT table");
    }
    /* the speed setting counts for the table too, as on NT */
    ptp_cfg.speed = 200;
    on = travel(10, 21);
    chk(on >= 320 * 216 / 100 - 1 && on <= 320 * 216 / 100 + 1, "accel: with a speed");
    ptp_cfg.speed = 1000;
    chk(travel(40, 21) == 6400 * 22 / 10, "accel: fastest");
    ptp_cfg = plain;
    chk(finger_counts(250001, 0, 1000000, 10) == 33 && finger_counts(268436, 0, 1000000, 1000) == 33 && finger_counts(100000000, -1, 1000000000, 1000) == 33 &&
        finger_counts(0, 1000000, 1000000, 1000) == 33 && finger_counts(-10, 0, 1000, 100) == 16 &&
        finger_counts(3, 7, 1000, 100) == 16, "accel: any pad's range");
}

int main(void)
{
    test_pinch();
    test_draglock();
    test_accel();
    test_reload();
    test_live();
    printf("tptp9: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
