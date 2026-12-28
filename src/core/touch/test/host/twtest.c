/*
 * twtest.c - host unit tests of TOUCHWIN's portable core (src/core): the report descriptor
 * parser and frame assembly (with the descriptor of the QEMU test device, a hybrid mode
 * descriptor, a single-touch screen, a pen and a precision touch pad), the gesture engine
 * (tap, double tap, drag, press and hold, two-finger tap, scroll, pinch, edge cases), and
 * calibration. Build and run: sh build.sh
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../core/twcore.h"
#include "../../core/twproto.h"

#include "calib.h"

#include "mtdesc.inc"                   /* mt_report_desc, pen_report_desc (from dev-mtouch.c) */

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- output recorder ---- */
#define MAXEV 512
static struct tw_out ev[MAXEV];
static int nev;
static int verbose;
static FILE *legacy_output;

static void emit(void *ctx, const struct tw_out *o)
{
    (void)ctx;
    if (legacy_output && fwrite(o, sizeof(*o), 1, legacy_output) != 1)
        CHECK(0);
    if (nev < MAXEV) ev[nev++] = *o;
    if (verbose)
        printf("  out %s x=%u y=%u dx=%d dy=%d b=%u k=%u w=%d hw=%d\n", o->flags & TW_OUT_REL ? "rel" : "abs",
               o->x, o->y, o->dx, o->dy, o->buttons, o->keys, o->wheel, o->hwheel);
}

static void logl(void *ctx, const char *s)
{
    (void)ctx;
    if (verbose) printf("  log: %s\n", s);
}

/* clicks of a button: the number of 0 -> b -> 0 transitions */
static int clicks(tw_u8 b)
{
    int i, n = 0;
    tw_u8 last = 0;
    for (i = 0; i < nev; i++) {
        if ((ev[i].buttons & b) && !(last & b)) n++;
        last = ev[i].buttons;
    }
    return n;
}

static int wheel_sum(int h, int ctrl)
{
    int i, s = 0;
    for (i = 0; i < nev; i++) {
        if (ctrl >= 0 && ((ev[i].keys & TW_KEY_CTRL) != 0) != ctrl) continue;
        s += h ? ev[i].hwheel : ev[i].wheel;
    }
    return s;
}

static int last_buttons(void)
{
    return nev ? ev[nev - 1].buttons : 0;
}

static int last_keys(void)
{
    return nev ? ev[nev - 1].keys : 0;
}

/* ---- frames by hand ---- */
static struct tw_frame fr;
static void fbegin(void) { memset(&fr, 0, sizeof(fr)); fr.app = TW_APP_TOUCHSCREEN; }
static void fadd(int id, int x, int y)
{
    struct tw_contact *c = &fr.c[fr.n++];
    c->id = (tw_u16)id; c->flags = TW_CF_TIP | TW_CF_RANGE; c->x = (tw_u16)x; c->y = (tw_u16)y;
}

static struct tw_engine eng;
static tw_u32 now;

static void reset_engine(void)
{
    struct tw_config c;
    tw_config_default(&c);
    tw_engine_init(&eng, &c, emit, logl, NULL);
    nev = 0;
    now = 100000;
}

static void send(void) { tw_engine_frame(&eng, &fr, now); }
static void up(void) { fbegin(); send(); }
static void wait_ms(int ms)
{
    int i;
    for (i = 0; i < ms; i += 10) { now += 10; tw_engine_tick(&eng, now); }
}

/* ---- the QEMU device's report layout ---- */
static int mtrep(tw_u8 *r, int n, const int *ids, const int *xs, const int *ys, int count, int tipoff)
{
    int i;
    memset(r, 0, 24);
    r[0] = 1;
    for (i = 0; i < n; i++) {
        tw_u8 *c = r + 1 + i * 10;
        c[0] = (tw_u8)((tipoff ? 0 : 1) | 6);
        c[1] = (tw_u8)ids[i];
        c[2] = (tw_u8)xs[i]; c[3] = (tw_u8)(xs[i] >> 8);
        c[4] = (tw_u8)ys[i]; c[5] = (tw_u8)(ys[i] >> 8);
        c[6] = 0x58; c[7] = 2; c[8] = 0x58; c[9] = 2;
    }
    r[23] = (tw_u8)count;
    return 24;
}

static void test_parse_mt(void)
{
    struct tw_hid h;
    struct tw_frame f;
    tw_u8 r[32], fb[16];
    int n, ids[2], xs[2], ys[2], d;
    printf("parser: QEMU usb-mtouch descriptor (%u bytes)\n", (unsigned)sizeof(mt_report_desc));
    n = tw_hid_parse(&h, mt_report_desc, sizeof(mt_report_desc));
    CHECK(n == 2);                              /* touch screen + mouse */
    CHECK(tw_hid_is_touch(&h));
    d = tw_hid_find(&h, TW_APP_TOUCHSCREEN);
    CHECK(d == 0);
    CHECK(h.d[0].repid == 1);
    CHECK(h.d[0].nslots == 2);
    CHECK(h.d[0].count.off == 8 * 22);
    CHECK(h.d[0].s[0].tip.off == 0);
    CHECK(h.d[0].s[0].conf.off == 1);
    CHECK(h.d[0].s[0].id.off == 8);
    CHECK(h.d[0].s[0].x.off == 16 && h.d[0].s[0].x.size == 16 && h.d[0].s[0].x.lmax == 32767);
    CHECK(h.d[0].s[1].x.off == 96);
    CHECK(h.d[0].inbits == 23 * 8);
    CHECK(tw_hid_find(&h, TW_APP_MOUSE) == 1 && h.d[1].repid == 4);
    CHECK(h.maxc_id == 2 && h.maxc.off == 0 && h.maxc.size == 8);
    CHECK(h.mode_id == 3 && h.mode.off == 0 && h.devid.off == 8);
    CHECK(tw_hid_feature_len(&h, 3) == 3);
    CHECK(tw_hid_feature_len(&h, 2) == 2);
    n = tw_hid_mode_report(&h, 2, fb, sizeof(fb));
    CHECK(n == 3 && fb[0] == 3 && fb[1] == 2 && fb[2] == 0);
    fb[0] = 2; fb[1] = 5;
    CHECK(tw_hid_maxc_value(&h, fb, 2) == 5);
    /* one frame, two contacts */
    ids[0] = 3; ids[1] = 7; xs[0] = 0; xs[1] = 32767; ys[0] = 16384; ys[1] = 100;
    n = mtrep(r, 2, ids, xs, ys, 2, 0);
    CHECK(tw_hid_input(&h, r, (tw_u32)n, &f) == 1);
    CHECK(f.app == TW_APP_TOUCHSCREEN && f.n == 2);
    CHECK(f.c[0].id == 3 && f.c[0].x == 0 && f.c[0].y > 32760 && f.c[0].y < 32780);
    CHECK(f.c[1].id == 7 && f.c[1].x == 65535);
    /* hybrid: three contacts in two reports */
    ids[0] = 1; ids[1] = 2; xs[0] = 1000; xs[1] = 2000; ys[0] = ys[1] = 3000;
    n = mtrep(r, 2, ids, xs, ys, 3, 0);
    CHECK(tw_hid_input(&h, r, (tw_u32)n, &f) == 0);
    ids[0] = 9; xs[0] = 30000;
    n = mtrep(r, 1, ids, xs, ys, 0, 0);
    CHECK(tw_hid_input(&h, r, (tw_u32)n, &f) == 1);
    CHECK(f.n == 3 && f.c[2].id == 9);
    /* lifted contacts: tip off, not in the frame */
    n = mtrep(r, 1, ids, xs, ys, 1, 1);
    CHECK(tw_hid_input(&h, r, (tw_u32)n, &f) == 1);
    CHECK(f.n == 0);
    /* the mouse report of mouse mode */
    memset(r, 0, 8);
    r[0] = 4; r[1] = 1; r[2] = 0xFF; r[3] = 0x3F; r[4] = 0; r[5] = 0x40;
    CHECK(tw_hid_input(&h, r, 6, &f) == 1);
    CHECK(f.app == TW_APP_MOUSE && f.buttons == 1 && f.n == 1 && f.c[0].x > 32700 && f.c[0].x < 32800);
    /* a report of another id: nothing */
    r[0] = 9;
    CHECK(tw_hid_input(&h, r, 6, &f) == 0);
}

static void test_parse_pen(void)
{
    struct tw_hid h;
    struct tw_frame f;
    tw_u8 r[8] = { 5, 0x13, 0x00, 0x40, 0x00, 0x20, 0x00, 0x02 };
    printf("parser: pen descriptor\n");
    CHECK(tw_hid_parse(&h, pen_report_desc, sizeof(pen_report_desc)) == 1);
    CHECK(h.d[0].app == TW_APP_PEN && h.d[0].repid == 5);
    CHECK(tw_hid_input(&h, r, 8, &f) == 1);
    CHECK(f.app == TW_APP_PEN && f.n == 1);
    CHECK((f.c[0].flags & (TW_CF_TIP | TW_CF_RANGE | TW_CF_BARREL)) == (TW_CF_TIP | TW_CF_RANGE | TW_CF_BARREL));
    CHECK(f.c[0].x > 32700 && f.c[0].x < 32800);
    r[1] = 0x10;                                /* hovering */
    CHECK(tw_hid_input(&h, r, 8, &f) == 1 && f.n == 1 && !(f.c[0].flags & TW_CF_TIP));
}

/* an eGalax-like single touch screen: no report id, no contact id, 12-bit axes */
static const tw_u8 single_desc[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x09, 0x22, 0xA1, 0x00,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x95, 0x07, 0x81, 0x03,
    0x05, 0x01, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x95, 0x01, 0x09, 0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02,
    0xC0, 0xC0
};

/* a hybrid-mode screen with one contact per report and no Finger collection fields repeated
   without collections (two contacts declared one after the other) */
static const tw_u8 flat_desc[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x0A,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x95, 0x07, 0x81, 0x03, 0x09, 0x51, 0x25, 0x0F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02,
    0x05, 0x0D, 0x09, 0x42, 0x25, 0x01, 0x75, 0x01, 0x81, 0x02, 0x95, 0x07, 0x81, 0x03,
    0x09, 0x51, 0x25, 0x0F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02,
    0x05, 0x0D, 0x09, 0x54, 0x25, 0x0A, 0x75, 0x08, 0x81, 0x02,
    0x09, 0x55, 0x25, 0x0A, 0xB1, 0x02,
    0xC0
};

/* a precision touch pad (two fingers, button, Input Mode in its configuration collection) */
static const tw_u8 pad_desc[] = {
    0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    0x09, 0x22, 0xA1, 0x02, 0x09, 0x47, 0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x25, 0x05, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x26, 0xE8, 0x03, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02, 0x26, 0xBC, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0,
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x47, 0x09, 0x42, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x25, 0x05, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x26, 0xE8, 0x03, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02, 0x26, 0xBC, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0,
    0x05, 0x0D, 0x09, 0x54, 0x25, 0x05, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x09, 0x09, 0x01, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07, 0x81, 0x03,
    0x05, 0x0D, 0x85, 0x02, 0x09, 0x55, 0x25, 0x05, 0x75, 0x08, 0xB1, 0x02, 0xC0,
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x52, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0,
    0x09, 0x22, 0xA1, 0x00, 0x85, 0x04, 0x09, 0x57, 0x09, 0x58, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0xB1, 0x02,
    0x95, 0x06, 0xB1, 0x03, 0xC0, 0xC0
};

static void test_parse_other(void)
{
    struct tw_hid h;
    struct tw_frame f;
    tw_u8 r[16], fb[8];
    printf("parser: single touch, flat hybrid, touch pad\n");
    CHECK(tw_hid_parse(&h, single_desc, sizeof(single_desc)) == 1);
    CHECK(!h.anyid && h.d[0].nslots == 1 && h.d[0].s[0].id.off < 0 && h.d[0].count.off < 0);
    r[0] = 1; r[1] = 0xFF; r[2] = 0x0F; r[3] = 0; r[4] = 0;
    CHECK(tw_hid_input(&h, r, 5, &f) == 1 && f.n == 1 && f.c[0].x == 65535 && f.c[0].y == 0 && f.c[0].id == 0);
    r[0] = 0;
    CHECK(tw_hid_input(&h, r, 5, &f) == 1 && f.n == 0);

    CHECK(tw_hid_parse(&h, flat_desc, sizeof(flat_desc)) == 1);
    CHECK(h.d[0].nslots == 2 && h.d[0].s[1].x.off == 64 && h.d[0].count.off == 96);
    CHECK(h.maxc.off >= 0 && h.mode.off < 0);
    memset(r, 0, sizeof(r));
    r[0] = 0x0A; r[1] = 1; r[2] = 4; r[3] = 0x00; r[4] = 0x08; r[5] = 0; r[6] = 0;
    r[7] = 1; r[8] = 5; r[9] = 0xFF; r[10] = 0x0F; r[11] = 0; r[12] = 0; r[13] = 2;
    CHECK(tw_hid_input(&h, r, 14, &f) == 1 && f.n == 2 && f.c[0].id == 4 && f.c[1].id == 5);

    CHECK(tw_hid_parse(&h, pad_desc, sizeof(pad_desc)) == 1);
    CHECK(h.d[0].app == TW_APP_TOUCHPAD && h.d[0].nslots == 2 && h.d[0].btn[0].off >= 0);
    CHECK(h.mode_id == 3 && h.sel_id == 4);
    CHECK(tw_hid_mode_report(&h, 3, fb, sizeof(fb)) == 2 && fb[0] == 3 && fb[1] == 3);
    CHECK(tw_hid_select_report(&h, fb, sizeof(fb)) == 2 && fb[0] == 4 && fb[1] == 3);
}

static void test_tap(void)
{
    printf("gestures: tap, double tap\n");
    reset_engine();
    fbegin(); fadd(1, 20000, 30000); send();
    CHECK(nev == 1 && ev[0].x == 20000 && ev[0].y == 30000 && ev[0].buttons == 0);
    now += 80; fbegin(); fadd(1, 20100, 30050); send();
    now += 20; up();
    CHECK(clicks(TW_BTN_LEFT) == 1 && last_buttons() == TW_BTN_LEFT && tw_engine_busy(&eng));
    wait_ms(TW_CLICK_MS);                       /* the button stays down for a click's time */
    CHECK(clicks(TW_BTN_LEFT) == 1 && clicks(TW_BTN_RIGHT) == 0 && last_buttons() == 0 && !tw_engine_busy(&eng));
    CHECK(eng.st.taps == 1);
    /* a second tap 200 ms later, 600 units away: lands where the first one did */
    nev = 0;
    now += 200; fbegin(); fadd(2, 20600, 30200); send();
    now += 60; up();
    CHECK(clicks(TW_BTN_LEFT) == 1 && eng.st.dbltaps == 1);
    CHECK(ev[nev - 1].x == 20000 && ev[nev - 1].y == 30000);
    /* a third one far away: no snapping */
    nev = 0;
    now += 200; fbegin(); fadd(3, 50000, 10000); send();
    now += 60; up();
    CHECK(clicks(TW_BTN_LEFT) == 1 && ev[nev - 1].x == 50000);
}

static void test_drag(void)
{
    int i;
    printf("gestures: drag\n");
    reset_engine();
    fbegin(); fadd(1, 10000, 10000); send();
    for (i = 1; i <= 10; i++) { now += 10; fbegin(); fadd(1, 10000 + i * 500, 10000); send(); }
    CHECK(last_buttons() == TW_BTN_LEFT);
    CHECK(ev[nev - 1].x == 15000);
    /* the button went down at the starting place */
    for (i = 0; i < nev && !(ev[i].buttons & 1); i++) ;
    CHECK(i < nev && ev[i].x == 10000);
    wait_ms(1500);                              /* no hold during a drag */
    now += 10; up();
    CHECK(last_buttons() == 0 && clicks(TW_BTN_LEFT) == 1 && clicks(TW_BTN_RIGHT) == 0 && eng.st.drags == 1);
}

enum rig_hold { RIG_DRAG, RIG_SLOW, RIG_STARVED };

static void test_rig_held_drag(const char *path, enum rig_hold mode)
{
    FILE *data;
    char line[128];
    int ms, x, y, start_x = 0, start_y = 0, start_ms = 0, prev_ms = 0;
    int first = 1, down = 0, press_ms = 0, drags = 0, releases = 0, lifts = 0;
    int i, old_nev, was_down, moved_after_hold = 0;
    int rejected = mode == RIG_SLOW;

    printf("gestures: Step A replay (%s)\n", path);
    data = fopen(path, "r");
    CHECK(data != NULL);
    if (!data) return;
    CHECK(fgets(line, sizeof(line), data) != NULL);
    reset_engine();
    while (fgets(line, sizeof(line), data)) {
        if (sscanf(line, "%d,%d,%d", &ms, &x, &y) != 3 ||
            ms < prev_ms || ms % 10 != 0 ||
            (x == -1 ? y != -1 : (x < 0 || x > 65535 || y < 0 || y > 65535))) {
            CHECK(0);
            break;
        }
        old_nev = nev;
        was_down = down;
        wait_ms(ms - prev_ms);
        prev_ms = ms;
        if (first && x >= 0) {
            start_x = x; start_y = y; start_ms = ms;
            first = 0;
        }
        if (x < 0) {
            lifts++;
            if (rejected && lifts == 2) {
                CHECK(eng.state == TWS_HELD && last_buttons() == 0);
                CHECK(clicks(TW_BTN_LEFT) == 0 && clicks(TW_BTN_RIGHT) == 0);
                break;
            }
            if (mode == RIG_DRAG)
                CHECK(down && eng.state == TWS_DRAG && moved_after_hold);
            up();
            if (rejected) {
                /* The opening tap is separate from the rejected second contact. */
                wait_ms(TW_CLICK_MS);
                CHECK(clicks(TW_BTN_LEFT) == 1 && last_buttons() == 0);
                nev = 0;
                first = 1;
                prev_ms += TW_CLICK_MS;
            }
        } else {
            fbegin(); fadd(1, x, y); send();
        }
        if (rejected) continue;
        for (i = old_nev; i < nev; i++) {
            int left = (ev[i].buttons & TW_BTN_LEFT) != 0;
            CHECK((ev[i].buttons & TW_BTN_RIGHT) == 0);
            if (left && !down) {
                drags++;
                press_ms = ms;
                CHECK(x >= 0 && ev[i].x == start_x && ev[i].y == start_y);
                CHECK(ms - start_ms < eng.cfg.hold_ms);
            } else if (!left && down) {
                releases++;
                CHECK(x == -1);
            }
            down = left;
        }
        if (x >= 0 && drags) CHECK(down && eng.state == TWS_DRAG);
        if (x >= 0 && was_down) {
            int moved = nev > old_nev && last_buttons() == TW_BTN_LEFT &&
                (ev[nev - 1].x != ev[old_nev - 1].x || ev[nev - 1].y != ev[old_nev - 1].y);
            CHECK(moved);
            if (moved && ms - press_ms > eng.cfg.hold_ms)
                moved_after_hold = 1;
        }
    }
    CHECK(fclose(data) == 0);
    if (mode == RIG_STARVED) {
        CHECK(lifts == 0 && eng.state == TWS_HELD && eng.st.drags == 0);
        CHECK(last_buttons() == 0 && clicks(TW_BTN_LEFT) == 0 && clicks(TW_BTN_RIGHT) == 0);
    } else if (rejected) {
        CHECK(lifts == 2);
    } else {
        wait_ms(TW_CLICK_MS);
        CHECK(lifts == 1 && drags == 1 && releases == 1 && !down);
        CHECK(last_buttons() == 0 && clicks(TW_BTN_LEFT) == 1 && clicks(TW_BTN_RIGHT) == 0);
    }
}

static void test_hold(void)
{
    printf("gestures: press and hold\n");
    reset_engine();
    fbegin(); fadd(1, 40000, 20000); send();
    wait_ms(500);
    CHECK(eng.state == TWS_PEND);
    wait_ms(500);
    CHECK(eng.state == TWS_HELD);
    CHECK(clicks(TW_BTN_RIGHT) == 0);           /* on release, as Windows 7 */
    now += 10; fbegin(); fadd(1, 40200, 20100); send();   /* a little jitter */
    now += 10; up();
    wait_ms(TW_CLICK_MS);
    CHECK(clicks(TW_BTN_RIGHT) == 1 && clicks(TW_BTN_LEFT) == 0 && last_buttons() == 0);
    CHECK(ev[nev - 1].x == 40000 && ev[nev - 1].y == 20000);
    /* hold off: a long touch is a tap */
    reset_engine();
    eng.cfg.flags &= ~TWF_HOLD;
    fbegin(); fadd(1, 40000, 20000); send();
    wait_ms(1500);
    now += 10; up();
    CHECK(clicks(TW_BTN_RIGHT) == 0 && clicks(TW_BTN_LEFT) == 1);
    /* reports that keep coming while the finger rests also reach the hold (no timer) */
    reset_engine();
    {
        int i;
        for (i = 0; i < 100; i++) { fbegin(); fadd(1, 30000, 30000); send(); now += 10; }
    }
    CHECK(eng.state == TWS_HELD);
    up();
    CHECK(clicks(TW_BTN_RIGHT) == 1);
}

static void test_twotap(void)
{
    printf("gestures: two-finger tap\n");
    reset_engine();
    fbegin(); fadd(1, 30000, 30000); send();
    now += 30; fbegin(); fadd(1, 30000, 30000); fadd(2, 36000, 30000); send();
    now += 120; fbegin(); fadd(2, 36000, 30000); send();     /* one goes first */
    now += 40; up();
    CHECK(clicks(TW_BTN_RIGHT) == 1 && clicks(TW_BTN_LEFT) == 0 && eng.st.twotaps == 1);
    CHECK(ev[nev - 1].x == 30000);
    /* too long: nothing */
    reset_engine();
    fbegin(); fadd(1, 30000, 30000); fadd(2, 36000, 30000); send();
    wait_ms(800);
    now += 10; up();
    CHECK(clicks(TW_BTN_RIGHT) == 0 && clicks(TW_BTN_LEFT) == 0);
}

static void test_scroll(void)
{
    int i;
    printf("gestures: two-finger scroll\n");
    reset_engine();
    fbegin(); fadd(1, 30000, 20000); fadd(2, 36000, 20000); send();
    for (i = 1; i <= 20; i++) {
        now += 15;
        fbegin(); fadd(1, 30000, 20000 + i * 1000); fadd(2, 36000, 20000 + i * 1000); send();
    }
    /* 20000 units down at 2600 a notch: 7 notches up (natural) */
    CHECK(eng.state == TWS_SCROLL);
    CHECK(wheel_sum(0, -1) == 7);
    CHECK(wheel_sum(1, -1) == 0);
    CHECK(clicks(TW_BTN_LEFT) == 0 && clicks(TW_BTN_RIGHT) == 0 && last_keys() == 0);
    now += 10; up();
    CHECK(clicks(TW_BTN_RIGHT) == 0 && clicks(TW_BTN_LEFT) == 0);
    /* sideways, not natural */
    reset_engine();
    eng.cfg.flags &= ~TWF_NATURAL;
    fbegin(); fadd(1, 30000, 20000); fadd(2, 30000, 26000); send();
    for (i = 1; i <= 10; i++) {
        now += 15;
        fbegin(); fadd(1, 30000 + i * 600, 20000); fadd(2, 30000 + i * 600, 26000); send();
    }
    CHECK(wheel_sum(1, -1) == 2 && wheel_sum(0, -1) == 0);
    up();
}

static void test_zoom(void)
{
    int i, k;
    printf("gestures: pinch zoom\n");
    reset_engine();
    fbegin(); fadd(1, 30000, 30000); fadd(2, 34000, 30000); send();
    for (i = 1; i <= 10; i++) {
        now += 15;
        fbegin(); fadd(1, 30000 - i * 400, 30000); fadd(2, 34000 + i * 400, 30000); send();
    }
    CHECK(wheel_sum(0, -1) == 0);               /* the notches wait for Ctrl to settle */
    wait_ms(TW_CTRL_SETTLE);
    /* 4000 -> 12000: x3, 15 % a notch: 7 notches */
    CHECK(eng.state == TWS_ZOOM);
    CHECK(last_keys() == TW_KEY_CTRL);
    CHECK(wheel_sum(0, 1) == 7);
    CHECK(wheel_sum(0, 0) == 0);                /* no wheel without Ctrl */
    /* Ctrl went down before the first notch */
    for (k = 0; k < nev && !ev[k].wheel; k++) ;
    CHECK(k < nev && k > 0 && (ev[k - 1].keys & TW_KEY_CTRL));
    /* back together: zoom out */
    nev = 0;
    for (i = 9; i >= 0; i--) {
        now += 15;
        fbegin(); fadd(1, 30000 - i * 400, 30000); fadd(2, 34000 + i * 400, 30000); send();
    }
    CHECK(wheel_sum(0, 1) <= -6);
    now += 10; up();
    CHECK(last_keys() == 0 && last_buttons() == 0);
    CHECK(clicks(TW_BTN_RIGHT) == 0);
}

static void test_zoom_ctrl_hold(void)
{
    struct tw_config c;
    int i;
    printf("gestures: pinch zoom, Ctrl held after it (ZoomCtrlHold, Windows 3.x / 9x)\n");
    reset_engine();
    tw_config_default(&c);
    CHECK(tw_config_set(&c, "ZoomCtrlHold", 1000) && tw_config_get(&c, "ZoomCtrlHold") == 1000);
    tw_engine_config(&eng, &c);
    fbegin(); fadd(1, 30000, 30000); fadd(2, 34000, 30000); send();
    for (i = 1; i <= 10; i++) {
        now += 15;
        fbegin(); fadd(1, 30000 - i * 400, 30000); fadd(2, 34000 + i * 400, 30000); send();
    }
    wait_ms(TW_CTRL_SETTLE);
    CHECK(wheel_sum(0, 1) == 7);
    now += 10; up();
    CHECK(last_keys() == TW_KEY_CTRL);          /* still down after the fingers went */
    CHECK(tw_engine_busy(&eng));                /* the platform keeps ticking */
    wait_ms(500);
    CHECK(last_keys() == TW_KEY_CTRL);
    wait_ms(600);
    CHECK(last_keys() == 0);
    CHECK(!tw_engine_busy(&eng));
    /* a touch before the time is up: Ctrl goes up first, the tap is a plain click */
    nev = 0;
    fbegin(); fadd(1, 30000, 30000); fadd(2, 34000, 30000); send();
    for (i = 1; i <= 10; i++) {
        now += 15;
        fbegin(); fadd(1, 30000 - i * 400, 30000); fadd(2, 34000 + i * 400, 30000); send();
    }
    wait_ms(TW_CTRL_SETTLE);
    now += 10; up();
    CHECK(last_keys() == TW_KEY_CTRL);
    now += 100;
    nev = 0;
    fbegin(); fadd(3, 10000, 10000); send();
    CHECK(nev > 0 && ev[0].keys == 0);
    now += 60; up();
    wait_ms(50);
    CHECK(clicks(TW_BTN_LEFT) == 1 && last_keys() == 0);
    for (i = 0; i < nev; i++) if (ev[i].buttons) CHECK(ev[i].keys == 0);
}

static void test_edges(void)
{
    int i;
    printf("gestures: edge cases\n");
    /* three fingers without TWF_MULTI: the first two count, no click */
    reset_engine();
    eng.cfg.flags &= (tw_u16)~TWF_MULTI;
    fbegin(); fadd(1, 10000, 10000); fadd(2, 20000, 10000); fadd(3, 30000, 10000); send();
    for (i = 1; i <= 10; i++) {
        now += 15;
        fbegin(); fadd(1, 10000, 10000 + i * 800); fadd(2, 20000, 10000 + i * 800); fadd(3, 30000, 10000); send();
    }
    CHECK(eng.state == TWS_SCROLL && wheel_sum(0, -1) == 3);
    up();
    CHECK(eng.state == TWS_IDLE && last_buttons() == 0);
    /* the first finger of a drag lifts while another touches: the drag ends, nothing more */
    reset_engine();
    fbegin(); fadd(1, 10000, 10000); send();
    now += 10; fbegin(); fadd(1, 14000, 10000); send();
    CHECK(eng.state == TWS_DRAG);
    now += 10; fbegin(); fadd(1, 14000, 10000); fadd(2, 40000, 40000); send();
    now += 10; fbegin(); fadd(2, 40000, 40000); send();
    CHECK(last_buttons() == 0 && eng.state == TWS_WAIT);
    now += 10; up();
    CHECK(clicks(TW_BTN_LEFT) == 1 && clicks(TW_BTN_RIGHT) == 0 && eng.state == TWS_IDLE);
    /* a palm (not confident) is no contact: covered by the parser; reset while dragging */
    reset_engine();
    fbegin(); fadd(1, 10000, 10000); send();
    now += 10; fbegin(); fadd(1, 15000, 10000); send();
    CHECK(eng.st.rawdown);
    tw_engine_reset(&eng);
    CHECK(!eng.st.rawdown);
    CHECK(last_buttons() == 0 && eng.state == TWS_IDLE);
    /* contact ids reused at once (a new finger with the old id in the next frame): one gesture */
    reset_engine();
    fbegin(); fadd(0, 10000, 10000); send();
    now += 50; up();
    now += 10; fbegin(); fadd(0, 50000, 50000); send();
    now += 50; up();
    CHECK(clicks(TW_BTN_LEFT) == 2);
}

static void test_pen_pad(void)
{
    struct tw_contact *c;
    int i;
    printf("gestures: pen, touch pad\n");
    reset_engine();
    memset(&fr, 0, sizeof(fr)); fr.app = TW_APP_PEN; fr.n = 1; c = &fr.c[0];
    c->flags = TW_CF_RANGE; c->x = 1000; c->y = 2000; send();
    CHECK(nev == 1 && ev[0].buttons == 0 && ev[0].x == 1000);
    c->flags = TW_CF_RANGE | TW_CF_TIP; send();
    CHECK(last_buttons() == TW_BTN_LEFT);
    c->flags = TW_CF_RANGE; send();
    c->flags = TW_CF_RANGE | TW_CF_TIP | TW_CF_BARREL; send();
    CHECK(last_buttons() == TW_BTN_RIGHT);
    fr.n = 0; send();
    CHECK(last_buttons() == 0 && clicks(TW_BTN_LEFT) == 1 && clicks(TW_BTN_RIGHT) == 1);

    reset_engine();
    memset(&fr, 0, sizeof(fr)); fr.app = TW_APP_TOUCHPAD;
    fadd(1, 10000, 10000); send();
    for (i = 1; i <= 8; i++) { now += 10; fr.c[0].x = (tw_u16)(10000 + i * 4096); send(); }
    {
        int sx = 0, k;
        for (k = 0; k < nev; k++) if (ev[k].flags & TW_OUT_REL) sx += ev[k].dx;
        CHECK(sx == 800);                       /* half the pad at 1600 mickeys a width */
    }
    now += 10; fr.n = 0; send();
    CHECK(clicks(TW_BTN_LEFT) == 0);            /* moved: no tap */
    nev = 0;
    fadd(2, 20000, 20000); send(); now += 80; fr.n = 0; send();
    CHECK(clicks(TW_BTN_LEFT) == 1);
}

static void test_cal(void)
{
    struct tw_config c;
    tw_u16 x, y;
    printf("calibration\n");
    tw_config_default(&c);
    x = 1000; y = 2000; tw_cal_orient(&c, &x, &y); CHECK(x == 1000 && y == 2000);
    c.swap = 1; x = 1000; y = 2000; tw_cal_orient(&c, &x, &y); CHECK(x == 2000 && y == 1000);
    c.swap = 0; c.invx = 1; x = 1000; y = 2000; tw_cal_orient(&c, &x, &y); CHECK(x == 64535 && y == 2000);
    c.invx = 0; c.rotate = 1; x = 1000; y = 2000; tw_cal_orient(&c, &x, &y); CHECK(x == 63535 && y == 1000);
    c.rotate = 2; x = 1000; y = 2000; tw_cal_orient(&c, &x, &y); CHECK(x == 64535 && y == 63535);
    c.rotate = 3; x = 1000; y = 2000; tw_cal_orient(&c, &x, &y); CHECK(x == 2000 && y == 64535);
    tw_config_default(&c);
    c.xmin = 5000; c.xmax = 60000; c.ymin = 60000; c.ymax = 5000;
    x = 5000; y = 60000; tw_cal_scale(&c, &x, &y); CHECK(x == 0 && y == 0);
    x = 60000; y = 5000; tw_cal_scale(&c, &x, &y); CHECK(x == 65535 && y == 65535);
    x = 32500; y = 32500; tw_cal_scale(&c, &x, &y); CHECK(x > 32700 && x < 32840 && y > 32700 && y < 32840);
    /* targets at 1/8 and 7/8 of the screen measured on a digitizer that covers 4000 - 61535 */
    tw_config_default(&c);
    tw_cal_compute(&c, 11192, 11192, 54343, 54343, 8192);
    CHECK(c.xmin > 3900 && c.xmin < 4100 && c.xmax > 61400 && c.xmax < 61650);
    CHECK(c.ymin == c.xmin && c.ymax == c.xmax);
    /* settings by name */
    tw_config_default(&c);
    CHECK(tw_config_set(&c, "holdtime", 1200) && c.hold_ms == 1200);
    CHECK(tw_config_set(&c, "Rotation", 270) && c.rotate == 3);
    CHECK(tw_config_set(&c, "PinchZoom", 0) && !(c.flags & TWF_ZOOM));
    CHECK(tw_config_get(&c, "PinchZoom") == 0 && tw_config_get(&c, "TwoFingerScroll") == 1);
    CHECK(tw_config_get(&c, "Rotation") == 270);
    CHECK(!tw_config_set(&c, "Bogus", 1));
    {
        char b[40];
        tw_fmt(b, sizeof(b), "a%ub%dc%4xd%se", 12UL, -5L, 0xABUL, "zz");
        CHECK(!strcmp(b, "a12b-5c00ABdzze"));
    }
}

/* ---- serial controllers (twser.c) ---- */
static int pk_elo(tw_u8 *p, int x, int y, int touch)
{
    int i;
    tw_u8 sum = 0xAA;
    p[0] = 'U'; p[1] = 'T'; p[2] = (tw_u8)(touch ? 0x01 : 0x04);
    p[3] = (tw_u8)x; p[4] = (tw_u8)(x >> 8); p[5] = (tw_u8)y; p[6] = (tw_u8)(y >> 8); p[7] = 0x80; p[8] = 0;
    for (i = 0; i < 9; i++) sum = (tw_u8)(sum + p[i]);
    p[9] = sum;
    return 10;
}
static int pk_mt(tw_u8 *p, int x, int y, int touch)
{
    p[0] = (tw_u8)(touch ? 0xC0 : 0x80);
    p[1] = (tw_u8)(x & 0x7F); p[2] = (tw_u8)(x >> 7); p[3] = (tw_u8)(y & 0x7F); p[4] = (tw_u8)(y >> 7);
    return 5;
}
static int pk_pm(tw_u8 *p, int x, int y, int touch)
{
    p[0] = (tw_u8)(touch ? 0xC0 : 0x80);
    p[1] = (tw_u8)(x / 128); p[2] = (tw_u8)(x % 128); p[3] = (tw_u8)(y / 128); p[4] = (tw_u8)(y % 128);
    return 5;
}
static int pk_eg(tw_u8 *p, int x, int y, int touch)
{
    p[0] = (tw_u8)(0x80 | (0 << 1) | (touch ? 1 : 0));          /* 11 bits */
    x <<= 3; y <<= 3;
    p[1] = (tw_u8)(x >> 7); p[2] = (tw_u8)(x & 0x7F); p[3] = (tw_u8)(y >> 7); p[4] = (tw_u8)(y & 0x7F);
    return 5;
}

static int ser_feed(struct tw_ser *s, const tw_u8 *b, int n, struct tw_frame *last, int *frames)
{
    int i;
    struct tw_frame f;
    for (i = 0; i < n; i++)
        if (tw_ser_byte(s, b[i], &f)) { *last = f; (*frames)++; }
    return 0;
}

static void test_serial(void)
{
    static const struct { int proto; int (*pk)(tw_u8 *, int, int, int); int max; } P[] = {
        { TW_SER_ELO, pk_elo, 4095 }, { TW_SER_MTOUCH, pk_mt, 16383 }, { TW_SER_PENMOUNT, pk_pm, 1023 },
        { TW_SER_EGALAX, pk_eg, 2047 }
    };
    int k;
    printf("serial controllers: ELO, MicroTouch, PenMount, eGalax\n");
    for (k = 0; k < 4; k++) {
        struct tw_ser s;
        struct tw_frame f;
        tw_u8 b[16];
        int n, frames = 0;
        tw_ser_init(&s, P[k].proto);
        /* a stray byte first: out of step, then in step again */
        b[0] = 0x13;
        ser_feed(&s, b, 1, &f, &frames);
        n = P[k].pk(b, P[k].max / 4, P[k].max * 3 / 4, 1);
        ser_feed(&s, b, n, &f, &frames);
        CHECK(frames == 1 && f.n == 1);
        CHECK(f.c[0].x > 16000 && f.c[0].x < 17000 && f.c[0].y > 49000 && f.c[0].y < 49300);
        n = P[k].pk(b, P[k].max / 4, P[k].max * 3 / 4, 0);
        ser_feed(&s, b, n, &f, &frames);
        CHECK(frames == 2 && f.n == 0);
        CHECK(!tw_ser_idle(&s, &f));
        n = P[k].pk(b, P[k].max, 0, 1);
        ser_feed(&s, b, n, &f, &frames);
        CHECK(frames == 3 && f.c[0].x == 65535 && f.c[0].y == 0);
        CHECK(tw_ser_idle(&s, &f) && f.n == 0);         /* the untouch packet lost */
    }
    /* auto: ELO, MicroTouch and eGalax are told apart by their packets */
    for (k = 0; k < 4; k++) {
        struct tw_ser s;
        struct tw_frame f;
        tw_u8 b[16];
        int i, n, frames = 0;
        if (P[k].proto == TW_SER_PENMOUNT) continue;
        tw_ser_init(&s, TW_SER_AUTO);
        for (i = 0; i < 6; i++) {
            n = P[k].pk(b, 100 + i * 10, 200, 1);
            ser_feed(&s, b, n, &f, &frames);
        }
        CHECK(s.proto == P[k].proto && s.detected);
        CHECK(frames >= 2);
    }
    /* a frame drives the engine: a tap on the serial screen is a click */
    {
        struct tw_ser s;
        struct tw_frame f;
        tw_u8 b[16];
        int n;
        reset_engine();
        tw_ser_init(&s, TW_SER_ELO);
        n = pk_elo(b, 2048, 2048, 1);
        for (k = 0; k < n; k++) if (tw_ser_byte(&s, b[k], &f)) tw_engine_frame(&eng, &f, now);
        now += 60;
        n = pk_elo(b, 2048, 2048, 0);
        for (k = 0; k < n; k++) if (tw_ser_byte(&s, b[k], &f)) tw_engine_frame(&eng, &f, now);
        wait_ms(50);
        CHECK(clicks(TW_BTN_LEFT) == 1 && last_buttons() == 0);
    }
    CHECK(tw_ser_proto("PenMount") == TW_SER_PENMOUNT && tw_ser_baud(TW_SER_PENMOUNT) == 19200);
}

/* the key combinations in ev[]: each step (keys | key << 8) after the first one with a key */
static int combo_seen(tw_u8 mods, tw_u8 key)
{
    int i, down = 0, up_ = 0;
    for (i = 0; i < nev; i++) {
        if (ev[i].keys == mods && ev[i].key == key) down = 1;
        if (down && ev[i].keys == 0 && ev[i].key == 0) up_ = 1;
    }
    return down && up_;
}

static void three(int x, int y, int dx, int dy, int fingers)
{
    int k;
    fbegin();
    for (k = 0; k < fingers; k++) fadd(10 + k, x + k * 3000 + dx, y + dy);
    send();
}

static void test_multi(void)
{
    int i;
    struct tw_touch t;
    printf("gestures: three / four fingers\n");
    /* three-finger tap: a middle click */
    reset_engine();
    three(20000, 20000, 0, 0, 3);
    now += 100; up();
    CHECK(clicks(TW_BTN_MIDDLE) == 1 && clicks(TW_BTN_LEFT) == 0 && clicks(TW_BTN_RIGHT) == 0);
    CHECK(eng.st.multis == 1 && eng.ev == TWE_MULTI && eng.evn == 3 && eng.evact == TWA_MIDDLE);
    /* two first, then the third: still three */
    reset_engine();
    fbegin(); fadd(1, 20000, 20000); fadd(2, 23000, 20000); send();
    now += 40; three(20000, 20000, 0, 0, 3);
    now += 100; up();
    CHECK(clicks(TW_BTN_MIDDLE) == 1 && clicks(TW_BTN_RIGHT) == 0);
    /* three-finger swipe right: Alt + Tab, the steps TW_KEY_MS apart */
    reset_engine();
    for (i = 0; i <= 10; i++) { three(10000, 30000, i * 800, 0, 3); now += 15; }
    CHECK(eng.st.multis == 1 && eng.evact == TWA_NEXTAPP);
    wait_ms(200);
    CHECK(combo_seen(TW_KEY_ALT, TW_K_TAB));
    CHECK(last_keys() == 0 && ev[nev - 1].key == 0);
    up();
    CHECK(eng.st.multis == 1 && clicks(TW_BTN_MIDDLE) == 0 && clicks(TW_BTN_LEFT) == 0);
    /* left: Alt + Shift + Tab; up: Ctrl + Esc; down: Windows + D */
    reset_engine();
    for (i = 0; i <= 10; i++) { three(30000, 30000, -i * 800, 0, 3); now += 15; }
    wait_ms(200); up();
    CHECK(combo_seen(TW_KEY_ALT | TW_KEY_SHIFT, TW_K_TAB));
    reset_engine();
    for (i = 0; i <= 10; i++) { three(20000, 40000, 0, -i * 800, 3); now += 15; }
    wait_ms(200); up();
    CHECK(combo_seen(TW_KEY_CTRL, TW_K_ESC));
    reset_engine();
    for (i = 0; i <= 10; i++) { three(20000, 20000, 0, i * 800, 3); now += 15; }
    wait_ms(200); up();
    CHECK(combo_seen(TW_KEY_WIN, TW_K_D));
    /* four fingers left: back (Alt + Left) */
    reset_engine();
    for (i = 0; i <= 10; i++) { three(30000, 30000, -i * 800, 0, 4); now += 15; }
    wait_ms(200); up();
    CHECK(combo_seen(TW_KEY_ALT, TW_K_LEFT) && eng.evn == 4);
    /* off: three fingers as two (the first two count) */
    reset_engine();
    eng.cfg.flags &= (tw_u16)~TWF_MULTI;
    three(20000, 20000, 0, 0, 3);
    now += 100; up();
    CHECK(clicks(TW_BTN_RIGHT) == 1 && clicks(TW_BTN_MIDDLE) == 0);
    /* the settings by name */
    {
        struct tw_config c;
        tw_config_default(&c);
        CHECK(tw_config_set(&c, "ThreeFingerUp", TWA_CLOSE) && c.sw3[TWD_UP] == TWA_CLOSE);
        CHECK(tw_config_get(&c, "FourFingerRight") == TWA_FORWARD);
        CHECK(tw_config_set(&c, "MultiFinger", 0) && !(c.flags & TWF_MULTI));
        CHECK(tw_config_get(&c, "Feedback") == 1 && tw_config_get(&c, "ZoomCtrlHold") == 0);
        CHECK(tw_config_set(&c, "ZoomCtrlHold", 700) && c.ctrl_hold == 700);
        CHECK(tw_config_get(&c, "PenHold") == 0 && tw_config_get(&c, "ThreeFingerTap") == TWA_MIDDLE);
    }
    /* the feedback's view: press and hold progress, contacts, events */
    reset_engine();
    fbegin(); fadd(5, 30000, 30000); send();
    wait_ms(450);
    tw_touch_fill(&t, &eng, now);
    CHECK(t.n == 1 && t.p[0].id == 5 && t.p[0].x == 30000 && (t.p[0].flags & TWT_DOWN));
    CHECK(t.hold >= 450 && t.hold <= 560);
    wait_ms(500);
    tw_touch_fill(&t, &eng, now);
    CHECK(t.hold == 1000 && t.ev == TWE_HELD);
    now += 10; up();
    tw_touch_fill(&t, &eng, now);
    CHECK(t.n == 0 && t.ev == TWE_RCLICK && t.evseq == 2 && t.magic == TW_MAGIC);
    /* key codes */
    CHECK(tw_key_usage(TW_K_TAB) == 0x2B && tw_key_scan(TW_K_LEFT) == 0x14B && tw_key_vk(TW_K_D) == 'D');
    CHECK(tw_mod_scan(TW_KEY_WIN) == 0x15B && tw_mod_vk(TW_KEY_ALT) == 0x12);
}

static void test_affine(void)
{
    static const rdch_i32 q[][6] = {
        { 8192, 0, 0, 0, 8192, 0 },
        { -8192, 0, 8192, 0, 8192, 0 },
        { 0, 8192, 0, 8192, 0, 0 },
        { -6144, 0, 7168, 0, 6144, 1024 },
        { 0, 6144, 1024, 6144, 0, 1024 },
        { 8192, 0, -1024, 0, 8192, 1024 }
    };
    static const tw_u16 mapped[][2][2] = {
        { { 0, 65535 }, { 65535, 0 } },
        { { 65535, 65535 }, { 0, 0 } },
        { { 65535, 0 }, { 0, 65535 } },
        { { 57343, 57343 }, { 8192, 8192 } },
        { { 57343, 8192 }, { 8192, 57343 } },
        { { 0, 65535 }, { 57343, 8192 } }
    };
    static const int apps[] = { TW_APP_TOUCHSCREEN, TW_APP_PEN, TW_APP_MOUSE };
    struct rdch_cal_record record, tuple;
    rdch_u8 bytes[RDCH_CAL_BYTES];
    tw_u16 x, y, rawx, rawy;
    unsigned app, fit, sample, term;

    memset(&tuple, 0, sizeof(tuple));
    tuple.mode = 4;
    tuple.protocol = 1;
    tuple.touch[1] = tuple.touch[3] = 65535U;
    tuple.revision = 1;
    CHECK(rdch_cal_encode(bytes, sizeof(bytes), &tuple));

    for (app = 0; app < sizeof(apps) / sizeof(apps[0]); ++app) {
        reset_engine();
        eng.cfg.rotate = 1;
        eng.cfg.swap = eng.cfg.invx = eng.cfg.invy = 1;
        eng.cfg.xmin = 5000; eng.cfg.xmax = 60000;
        eng.cfg.ymin = 60000; eng.cfg.ymax = 5000;
        for (fit = 0; fit < sizeof(q) / sizeof(q[0]); ++fit) {
            memset(&record, 0, sizeof(record));
            record.mode = 2;
            record.points = 4;
            record.rotation = RDCH_CAL_UNBOUND;
            record.revision = 1;
            for (term = 0; term < 6; ++term)
                record.q[term] = q[fit][term];
            CHECK(tw_cal_set_fit(&eng, &record));

            record.q[0] = 32768L;
            CHECK(!tw_cal_set_fit(&eng, &record));
            CHECK(!tw_cal_set_fit(&eng, &tuple));
            for (sample = 0; sample < 2; ++sample) {
                x = sample ? 65535U : 0;
                y = sample ? 0 : 65535U;
                tw_engine_reset(&eng);
                nev = 0;
                fbegin();
                fr.app = apps[app];
                fadd(1, x, y);
                send();
                CHECK(eng.st.rawx == x && eng.st.rawy == y);
                CHECK(eng.st.scrx == mapped[fit][sample][0] &&
                      eng.st.scry == mapped[fit][sample][1]);
                CHECK(nev && ev[0].x == mapped[fit][sample][0] &&
                      ev[0].y == mapped[fit][sample][1]);
            }
        }

        memset(&record, 0, sizeof(record));
        record.revision = 1;
        CHECK(tw_cal_set_fit(&eng, &record));
        fbegin();
        fr.app = apps[app];
        fadd(1, 32500, 2000);
        send();
        rawx = fr.c[0].x; rawy = fr.c[0].y;
        tw_cal_orient(&eng.cfg, &rawx, &rawy);
        x = rawx; y = rawy;
        tw_cal_scale(&eng.cfg, &x, &y);
        CHECK(eng.st.rawx == rawx && eng.st.rawy == rawy);
        CHECK(eng.st.scrx == x && eng.st.scry == y);
    }
}

/* ---- a changed setting changes the output ---- */
/* The other value first, so that a setter that ignores the asked one is seen. */
static void set_over(const char *name, long other, long value)
{
    CHECK(tw_config_set(&eng.cfg, name, other));
    CHECK(tw_config_set(&eng.cfg, name, value));
    CHECK(tw_config_get(&eng.cfg, name) == value);
}

static int wheel_events(void)
{
    int i, n = 0;
    for (i = 0; i < nev; i++) if (ev[i].wheel || ev[i].hwheel) n++;
    return n;
}

static void two_taps_for(const char *name, long other, long value, int down_ms)
{
    reset_engine();
    set_over(name, other, value);
    fbegin(); fadd(1, 30000, 30000); fadd(2, 36000, 30000); send();
    now += down_ms; up();
}

static void two_drag(long value)
{
    int i;
    reset_engine();
    set_over("TwoFingerScroll", !value, value);
    fbegin(); fadd(1, 30000, 20000); fadd(2, 36000, 20000); send();
    for (i = 1; i <= 20; i++) {
        now += 15;
        fbegin(); fadd(1, 30000, 20000 + i * 1000); fadd(2, 36000, 20000 + i * 1000); send();
    }
    now += 10; up();
}

static void test_two_finger_settings(void)
{
    int i;
    printf("settings: two fingers\n");
    two_taps_for("TwoFingerTap", 0, 1, 120);           /* the default */
    CHECK(clicks(TW_BTN_RIGHT) == 1);
    two_taps_for("TwoFingerTap", 1, 0, 120);
    CHECK(clicks(TW_BTN_RIGHT) == 0 && clicks(TW_BTN_LEFT) == 0 && clicks(TW_BTN_MIDDLE) == 0);
    two_taps_for("TwoFingerTapTime", 50, 350, 200);     /* the default */
    CHECK(clicks(TW_BTN_RIGHT) == 1);
    two_taps_for("TwoFingerTapTime", 1000, 350, 600);
    CHECK(clicks(TW_BTN_RIGHT) == 0);
    two_taps_for("TwoFingerTapTime", 350, 1000, 600);
    CHECK(clicks(TW_BTN_RIGHT) == 1);
    two_taps_for("TwoFingerTapTime", 350, 50, 200);
    CHECK(clicks(TW_BTN_RIGHT) == 0);
    two_drag(1);                                    /* the default */
    CHECK(wheel_sum(0, -1) == 7);
    two_drag(0);
    CHECK(wheel_events() == 0);
    /* neither switch touches the other */
    reset_engine();
    set_over("TwoFingerScroll", 1, 0);
    fbegin(); fadd(1, 30000, 30000); fadd(2, 36000, 30000); send();
    now += 120; up();
    CHECK(clicks(TW_BTN_RIGHT) == 1);
    reset_engine();
    set_over("TwoFingerTap", 1, 0);
    fbegin(); fadd(1, 30000, 20000); fadd(2, 36000, 20000); send();
    for (i = 1; i <= 20; i++) {
        now += 15;
        fbegin(); fadd(1, 30000, 20000 + i * 1000); fadd(2, 36000, 20000 + i * 1000); send();
    }
    now += 10; up();
    CHECK(wheel_sum(0, -1) == 7);
}

/* The output of one action, and no click or key chord beside it. */
static void check_action(long action)
{
    static const struct { long action; tw_u8 mods, key; } chord[] = {
        {TWA_NEXTAPP, TW_KEY_ALT, TW_K_TAB}, {TWA_PREVAPP, TW_KEY_ALT | TW_KEY_SHIFT, TW_K_TAB},
        {TWA_START, TW_KEY_CTRL, TW_K_ESC}, {TWA_DESKTOP, TW_KEY_WIN, TW_K_D},
        {TWA_BACK, TW_KEY_ALT, TW_K_LEFT}, {TWA_FORWARD, TW_KEY_ALT, TW_K_RIGHT},
        {TWA_CLOSE, TW_KEY_ALT, TW_K_F4}, {TWA_TASKVIEW, TW_KEY_WIN, TW_K_TAB}
    };
    int i, j, states = 0, want = -1;
    tw_u8 mods = 0;
    tw_u8 seq[8][2];
    for (i = 0; i < (int)(sizeof(chord) / sizeof(chord[0])); i++) {
        if (chord[i].action == action) want = i;
    }
    if (want >= 0) mods = chord[want].mods;
    /* the changes of the key state, in order: a repeated report is the same state */
    for (i = 0; i < nev; i++) {
        tw_u8 k = ev[i].keys, c = ev[i].key;
        if (states ? k == seq[states - 1][0] && c == seq[states - 1][1] : !k && !c) continue;
        if (states < 8) { seq[states][0] = k; seq[states][1] = c; states++; }
    }
    CHECK(states == (want >= 0 ? 4 : 0));
    if (want >= 0 && states == 4) {
        /* modifiers down, key down, key up, modifiers up */
        for (j = 0; j < 4; j++) {
            CHECK(seq[j][0] == (j < 3 ? mods : 0));
            CHECK(seq[j][1] == (j == 1 ? chord[want].key : 0));
        }
    }
    CHECK(last_keys() == 0 && last_buttons() == 0 && (!nev || !ev[nev - 1].key));
    CHECK(wheel_events() == 0);
    CHECK(clicks(TW_BTN_MIDDLE) == (action == TWA_MIDDLE));
    CHECK(clicks(TW_BTN_RIGHT) == (action == TWA_RIGHT));
    CHECK(clicks(TW_BTN_LEFT) == 0);
}

static void test_finger_actions(void)
{
    static const struct { const char *name; int fingers, dx, dy; long def, other; } slot[] = {
        {"ThreeFingerTap",   3,    0,    0, TWA_MIDDLE,  TWA_CLOSE},
        {"ThreeFingerLeft",  3, -800,    0, TWA_PREVAPP, TWA_FORWARD},
        {"ThreeFingerRight", 3,  800,    0, TWA_NEXTAPP, TWA_TASKVIEW},
        {"ThreeFingerUp",    3,    0, -800, TWA_START,   TWA_MIDDLE},
        {"ThreeFingerDown",  3,    0,  800, TWA_DESKTOP, TWA_RIGHT},
        {"FourFingerTap",    4,    0,    0, TWA_NONE,    TWA_TASKVIEW},
        {"FourFingerLeft",   4, -800,    0, TWA_BACK,    TWA_CLOSE},
        {"FourFingerRight",  4,  800,    0, TWA_FORWARD, TWA_DESKTOP},
        {"FourFingerUp",     4,    0, -800, TWA_NONE,    TWA_START},
        {"FourFingerDown",   4,    0,  800, TWA_NONE,    TWA_BACK}
    };
    const int slots = (int)(sizeof(slot) / sizeof(slot[0]));
    int s, v, t, i;
    printf("settings: three / four finger actions\n");
    for (s = 0; s < slots; s++) {
        for (v = 0; v < 3; v++) {
            long action = v == 0 ? TWA_NONE : v == 1 ? slot[s].def : slot[s].other;
            struct tw_config changed;
            reset_engine();
            set_over(slot[s].name, action == slot[s].other ? TWA_NONE : slot[s].other, action);
            changed = eng.cfg;
            /* every gesture: the changed slot does the new action, the rest their own */
            for (t = 0; t < slots; t++) {
                int before = fails;
                reset_engine();
                eng.cfg = changed;
                if (!slot[t].dx && !slot[t].dy) {
                    three(20000, 20000, 0, 0, slot[t].fingers);
                    now += 100;
                } else {
                    for (i = 0; i <= 10; i++) {
                        three(25000, 30000, i * slot[t].dx, i * slot[t].dy, slot[t].fingers);
                        now += 15;
                    }
                    wait_ms(200);
                }
                up();
                wait_ms(200);
                check_action(t == s ? action : slot[t].def);
                if (fails != before)
                    printf("  %s = %ld, gesture %s\n", slot[s].name, action, slot[t].name);
            }
        }
    }
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--legacy-output")) {
        legacy_output = fopen(argv[2], "wb");
        if (!legacy_output) {
            perror(argv[2]);
            return 1;
        }
    } else {
        verbose = argc > 1 && argv[1][0] == '-';
    }
    test_parse_mt();
    test_parse_pen();
    test_parse_other();
    test_tap();
    test_drag();
    if (!legacy_output) {
        const char *hold = getenv("TW_RIG_HOLD");
        const char *slow = getenv("TW_RIG_REJECTED_HOLD");
        const char *starved = getenv("TW_RIG_STARVED_HOLD");
        if (hold) test_rig_held_drag(hold, RIG_DRAG);
        if (slow) test_rig_held_drag(slow, RIG_SLOW);
        if (starved) test_rig_held_drag(starved, RIG_STARVED);
    }
    test_hold();
    test_twotap();
    test_scroll();
    test_zoom();
    test_zoom_ctrl_hold();
    test_edges();
    test_pen_pad();
    test_cal();
    test_serial();
    test_multi();
    test_two_finger_settings();
    test_finger_actions();
    if (legacy_output) {
        CHECK(fclose(legacy_output) == 0);
    } else {
        test_affine();
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
