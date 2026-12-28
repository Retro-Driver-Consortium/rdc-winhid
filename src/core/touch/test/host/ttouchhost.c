/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../host/touchhost.h"
#include "mtdesc.inc"

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { \
        fprintf(stderr, "check failed at line %d: %s\n", __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

struct capture {
    struct touchhost_event events[64];
    unsigned count;
};

struct finger {
    unsigned x, y;
};

static unsigned checks;
static void *state;
static struct capture capture;

static void sink(void *ctx, const struct touchhost_event *event)
{
    struct capture *log = ctx;
    CHECK(log->count < sizeof(log->events) / sizeof(log->events[0]));
    log->events[log->count++] = *event;
}

static void start(const struct tw_config *cfg)
{
    unsigned char mode[4] = { 0xcc, 0xcc, 0xcc, 0xcc };
    capture.count = 0;
    CHECK(TouchHostInit(state, mt_report_desc, sizeof(mt_report_desc), cfg,
                        sink, &capture, mode, sizeof(mode), NULL) == 3);
    CHECK(mode[0] == 3 && mode[1] == 2 && mode[2] == 0 && mode[3] == 0xcc);
    CHECK(!TouchHostBusy(state) && capture.count == 0);
}

static void pointer(unsigned index, unsigned x, unsigned y, unsigned buttons,
                    int wheel, int hwheel)
{
    const struct touchhost_event *e;
    CHECK(index < capture.count);
    e = &capture.events[index];
    CHECK(e->kind == TOUCHHOST_POINTER);
    CHECK(e->data.pointer.x == 65535UL * x / 32767UL);
    CHECK(e->data.pointer.y == 65535UL * y / 32767UL);
    CHECK(e->data.pointer.buttons == buttons);
    CHECK(e->data.pointer.wheel == wheel && e->data.pointer.hwheel == hwheel);
}

static void key(unsigned index, unsigned modifiers, unsigned scan, int make)
{
    const struct touchhost_event *e;
    CHECK(index < capture.count);
    e = &capture.events[index];
    CHECK(e->kind == TOUCHHOST_KEY);
    CHECK(e->data.key.modifiers == modifiers);
    CHECK(e->data.key.scan == scan && e->data.key.make == make);
}

/* The USB model sends two 10-byte contacts, scan time, and contact count. */
static void report(const struct finger *fingers, int slots, int first_id,
                   int count, tw_u32 now)
{
    unsigned char r[24] = { 1 };
    int i;
    for (i = 0; i < slots; i++) {
        unsigned char *slot = r + 1 + 10 * i;
        slot[0] = 7;
        slot[1] = (unsigned char)(first_id + i);
        slot[2] = (unsigned char)fingers[i].x;
        slot[3] = (unsigned char)(fingers[i].x >> 8);
        slot[4] = (unsigned char)fingers[i].y;
        slot[5] = (unsigned char)(fingers[i].y >> 8);
    }
    r[23] = (unsigned char)count;
    TouchHostReport(state, r, sizeof(r), now);
}

static void lift(tw_u32 now)
{
    report(NULL, 0, 0, 0, now);
}

static void test_init(void)
{
    unsigned char desc[sizeof(mt_report_desc)];
    unsigned char mode[3] = { 0xcc, 0xcc, 0xcc };
    unsigned char mouse[] = { 4, 1, 0xff, 0x7f, 0, 0 };
    unsigned char short_report[] = { 1, 7, 1 };
    struct tw_hid hid;
    unsigned i;
    static const struct finger finger = { 1000, 2000 };

    CHECK(TouchHostInit(state, mt_report_desc, sizeof(mt_report_desc), NULL,
                        sink, &capture, mode, 2, NULL) < 0);
    CHECK(mode[0] == 0xcc && mode[1] == 0xcc && mode[2] == 0xcc);
    CHECK(!TouchHostBusy(state));
    CHECK(TouchHostInit(state, mt_report_desc, sizeof(mt_report_desc), NULL,
                        sink, &capture, NULL, 3, NULL) < 0);

    memcpy(desc, mt_report_desc, sizeof(desc));
    CHECK(desc[2] == 0x09 && desc[3] == 0x04);
    desc[3] = 0x06;                 /* leave the mouse collection */
    CHECK(TouchHostInit(state, desc, sizeof(desc), NULL, sink, &capture, mode, 3, NULL) == 0);
    desc[3] = 0x05;                 /* same input fields in a Touch Pad collection */
    CHECK(TouchHostInit(state, desc, sizeof(desc), NULL, sink, &capture, mode, 3, NULL) == 0);
    CHECK(mode[0] == 0xcc && mode[1] == 0xcc && mode[2] == 0xcc);
    CHECK(TouchHostInit(state, pen_report_desc, sizeof(pen_report_desc), NULL,
                        sink, &capture, mode, 3, NULL) == TOUCHHOST_NOMODE);
    CHECK(mode[0] == 0xcc && mode[1] == 0xcc && mode[2] == 0xcc);

    memcpy(desc, mt_report_desc, sizeof(desc));
    for (i = 0; i + 1 < sizeof(desc); i++)
        if (desc[i] == 0x09 && desc[i + 1] == 0x52) break;
    CHECK(i + 1 < sizeof(desc));
    desc[i + 1] = 0x53;              /* Device Identifier instead of Device Mode */
    tw_hid_parse(&hid, desc, sizeof(desc));
    CHECK(hid.mode.off < 0 && tw_hid_find(&hid, TW_APP_MOUSE) >= 0);
    CHECK(TouchHostInit(state, desc, sizeof(desc), NULL,
                        sink, &capture, mode, sizeof(mode), NULL) < 0);

    start(NULL);
    TouchHostReport(state, mouse, sizeof(mouse), 990);
    mouse[0] = 9;
    TouchHostReport(state, mouse, sizeof(mouse), 991);
    CHECK(capture.count == 0 && !TouchHostBusy(state));
    report(&finger, 1, 1, 1, 1000);
    TouchHostReport(state, short_report, sizeof(short_report), 1020);
    CHECK(capture.count == 1 && TouchHostBusy(state));
    pointer(0, 1000, 2000, 0, 0, 0);
    TouchHostReset(state);
}

static void test_pen(void)
{
    /* Append Device Configuration to the model's pen, without report IDs. */
    static const unsigned char mode_desc[] = {
        0x05, 0x0d, 0x09, 0x0e, 0xa1, 0x01,
        0x09, 0x52, 0x15, 0x00, 0x25, 0x02, 0x75, 0x08, 0x95, 0x01,
        0xb1, 0x02, 0xc0
    };
    unsigned char desc[sizeof(pen_report_desc) - 2 + sizeof(mode_desc)];
    unsigned char rep[] = { 0x13, 0x00, 0x40, 0x00, 0x20, 0, 2 };
    unsigned char mode[1];

    CHECK(pen_report_desc[6] == 0x85);
    memcpy(desc, pen_report_desc, 6);
    desc[3] = 0x01;                 /* Digitizer application */
    memcpy(desc + 6, pen_report_desc + 8, sizeof(pen_report_desc) - 8);
    memcpy(desc + sizeof(pen_report_desc) - 2, mode_desc, sizeof(mode_desc));
    capture.count = 0;
    CHECK(TouchHostInit(state, desc, sizeof(desc), NULL, sink, &capture, mode, 1, NULL) == 1);
    CHECK(mode[0] == 2);
    TouchHostReport(state, rep, sizeof(rep), 1000);
    CHECK(capture.count == 2);
    pointer(0, 16384, 8192, 0, 0, 0);
    pointer(1, 16384, 8192, TW_BTN_RIGHT, 0, 0);
    rep[0] = 0;
    TouchHostReport(state, rep, sizeof(rep), 1020);
    CHECK(capture.count == 3 && !TouchHostBusy(state));
    pointer(2, 16384, 8192, 0, 0, 0);
}

static void test_clicks(void)
{
    static const struct finger first = { 1000, 2000 };
    static const struct finger moved = { 5000, 6000 };

    start(NULL);
    report(&first, 1, 1, 1, 1000);
    lift(1050);
    CHECK(capture.count == 2 && TouchHostBusy(state));
    pointer(0, 1000, 2000, 0, 0, 0);
    pointer(1, 1000, 2000, TW_BTN_LEFT, 0, 0);
    TouchHostTick(state, 1079);
    CHECK(capture.count == 2);
    TouchHostTick(state, 1080);
    CHECK(capture.count == 3 && !TouchHostBusy(state));
    pointer(2, 1000, 2000, 0, 0, 0);

    start(NULL);
    report(&first, 1, 1, 1, 1000);
    report(&moved, 1, 1, 1, 1020);
    CHECK(capture.count == 3);
    pointer(1, 1000, 2000, TW_BTN_LEFT, 0, 0);
    pointer(2, 5000, 6000, TW_BTN_LEFT, 0, 0);
    lift(1040);
    CHECK(capture.count == 4 && !TouchHostBusy(state));
    pointer(3, 5000, 6000, 0, 0, 0);

    start(NULL);
    CHECK(TouchHostConfigSet(state, "HoldTime", 200));
    CHECK(!TouchHostConfigSet(state, "Unknown", 1));
    report(&first, 1, 1, 1, 1000);
    TouchHostTick(state, 1200);
    CHECK(capture.count == 1 && TouchHostBusy(state));
    lift(1210);
    CHECK(capture.count == 2);
    pointer(1, 1000, 2000, TW_BTN_RIGHT, 0, 0);
    TouchHostTick(state, 1240);
    CHECK(capture.count == 3 && !TouchHostBusy(state));
    pointer(2, 1000, 2000, 0, 0, 0);

    start(NULL);
    CHECK(TouchHostConfigSet(state, "HoldTime", 0));
    report(&first, 1, 1, 1, 1000);
    TouchHostTick(state, 2000);
    lift(2010);
    CHECK(capture.count == 2);
    pointer(1, 1000, 2000, TW_BTN_LEFT, 0, 0);
    TouchHostReset(state);
}

static void test_scroll_zoom(void)
{
    static const struct finger first[] = { { 4000, 6000 }, { 9000, 6000 } };
    static const struct finger scroll[] = { { 6000, 9000 }, { 11000, 9000 } };
    static const struct finger spread[] = { { 2000, 6000 }, { 11000, 6000 } };
    struct tw_config cfg;

    start(NULL);
    report(first, 2, 1, 2, 1000);
    report(scroll, 2, 1, 2, 1020);
    lift(1040);
    CHECK(capture.count == 2 && !TouchHostBusy(state));
    pointer(1, 4000, 6000, 0, 2, -1);

    tw_config_default(&cfg);
    cfg.ctrl_hold = 80;
    start(&cfg);
    report(first, 2, 1, 2, 1000);
    report(spread, 2, 1, 2, 1020);
    CHECK(capture.count == 2 && TouchHostBusy(state));
    key(1, TW_KEY_CTRL, 0x1d, 1);
    TouchHostTick(state, 1170);
    CHECK(capture.count == 3);
    pointer(2, 4000, 6000, 0, 4, 0);
    lift(1180);
    CHECK(capture.count == 3 && TouchHostBusy(state));
    TouchHostTick(state, 1260);
    CHECK(capture.count == 4 && !TouchHostBusy(state));
    key(3, 0, 0x1d, 0);
}

static void three_down(tw_u32 now)
{
    static const struct finger pair[] = { { 3000, 6000 }, { 6000, 6000 } };
    static const struct finger third = { 9000, 6000 };
    unsigned before = capture.count;
    report(pair, 2, 1, 3, now);
    CHECK(capture.count == before);
    report(&third, 1, 3, 0, now + 1);
    CHECK(TouchHostBusy(state));
}

static void test_multi(void)
{
    start(NULL);
    three_down(1000);
    lift(1050);
    CHECK(capture.count == 3);
    pointer(2, 6000, 6000, TW_BTN_MIDDLE, 0, 0);
    TouchHostTick(state, 1080);
    CHECK(capture.count == 4 && !TouchHostBusy(state));
    pointer(3, 6000, 6000, 0, 0, 0);

    start(NULL);
    CHECK(TouchHostConfigSet(state, "ThreeFingerTap", TWA_BACK));
    three_down(1000);
    lift(1050);
    TouchHostTick(state, 1090);
    CHECK(capture.count == 3);
    key(1, TW_KEY_ALT, 0x38, 1);
    key(2, TW_KEY_ALT, TOUCHHOST_SCAN_E0 | 0x4b, 1);

    /* Replace a combo before its key-up step. One output changes both fields. */
    CHECK(TouchHostConfigSet(state, "ThreeFingerTap", TWA_TASKVIEW));
    three_down(1100);
    lift(1110);
    CHECK(capture.count == 6);
    key(3, TW_KEY_ALT, TOUCHHOST_SCAN_E0 | 0x4b, 0);
    key(4, 0, 0x38, 0);
    key(5, TW_KEY_WIN, TOUCHHOST_SCAN_E0 | 0x5b, 1);
    TouchHostTick(state, 1150);
    key(6, TW_KEY_WIN, 0x0f, 1);
    TouchHostReset(state);
    CHECK(capture.count == 9 && !TouchHostBusy(state));
    key(7, TW_KEY_WIN, 0x0f, 0);
    key(8, 0, TOUCHHOST_SCAN_E0 | 0x5b, 0);
    TouchHostTick(state, 1300);
    CHECK(capture.count == 9);

    start(NULL);
    CHECK(TouchHostConfigSet(state, "ThreeFingerTap", TWA_PREVAPP));
    three_down(1000);
    lift(1050);
    CHECK(capture.count == 3 && TouchHostBusy(state));
    key(1, TW_KEY_SHIFT, 0x2a, 1);
    key(2, TW_KEY_SHIFT | TW_KEY_ALT, 0x38, 1);
    TouchHostTick(state, 1090);
    key(3, TW_KEY_SHIFT | TW_KEY_ALT, 0x0f, 1);
    TouchHostTick(state, 1130);
    key(4, TW_KEY_SHIFT | TW_KEY_ALT, 0x0f, 0);
    TouchHostTick(state, 1170);
    CHECK(capture.count == 7 && !TouchHostBusy(state));
    key(5, TW_KEY_ALT, 0x2a, 0);
    key(6, 0, 0x38, 0);
}

static void test_reset(void)
{
    static const struct finger first = { 1000, 2000 };
    static const struct finger moved = { 5000, 6000 };
    static const struct finger pair[] = { { 3000, 6000 }, { 6000, 6000 } };

    start(NULL);
    report(&first, 1, 1, 1, 1000);
    report(&moved, 1, 1, 1, 1020);
    report(pair, 2, 1, 3, 1040);
    CHECK(capture.count == 3);
    TouchHostReset(state);
    CHECK(capture.count == 4 && !TouchHostBusy(state));
    pointer(3, 5000, 6000, 0, 0, 0);
    TouchHostReset(state);
    lift(1060);
    CHECK(capture.count == 4 && !TouchHostBusy(state));
}

struct values {
    long hold_time, rotation, scroll_step, enabled;
    int enable_found;
};

static long read_setting(void *ctx, const char *name, long dflt, int *found)
{
    const struct values *v = ctx;
    *found = 1;
    if (!strcmp(name, "TouchEnable")) {
        CHECK(dflt == 1);
        *found = v->enable_found;
        return v->enabled;
    }
    if (!strcmp(name, "TouchHoldTime")) {
        CHECK(dflt == 900);
        return v->hold_time;
    }
    if (!strcmp(name, "TouchHold")) return 1;
    if (!strcmp(name, "TouchPenHold")) return 1;
    if (!strcmp(name, "TouchRotation")) return v->rotation;
    if (!strcmp(name, "TouchScrollStep")) return v->scroll_step;
    if (!strcmp(name, "TouchFourFingerDown")) return TWA_START;
    CHECK(strcmp(name, "SerialTouch") != 0);
    *found = 0;
    return -1;
}

static void test_collection_switch(void)
{
    static const struct finger pair[] = { { 4000, 6000 }, { 9000, 6000 } };
    static const struct finger spread[] = { { 2000, 6000 }, { 11000, 6000 } };
    unsigned char desc[sizeof(mt_report_desc) + sizeof(pen_report_desc)];
    unsigned char mode[3], pen[8] = { 5, 0x10, 0, 0x40, 0, 0x20 };
    unsigned char palm[24] = { 1, 5, 1, 0, 0x10, 0, 0x20 };
    struct tw_config cfg;
    unsigned i, before;

    memcpy(desc, mt_report_desc, sizeof(mt_report_desc));
    memcpy(desc + sizeof(mt_report_desc), pen_report_desc, sizeof(pen_report_desc));
    tw_config_default(&cfg);
    cfg.ctrl_hold = 1500;
    capture.count = 0;
    CHECK(TouchHostInit(state, desc, sizeof(desc), &cfg,
                        sink, &capture, mode, sizeof(mode), NULL) == 3);
    report(pair, 2, 1, 2, 1000);
    report(spread, 2, 1, 2, 1020);
    CHECK(TouchHostScreenContacts(state) && TouchHostHasPen(state));
    CHECK(TouchHostActivity(state) == TOUCHHOST_FINGER_DOWN);
    for (i = 0; i < capture.count && capture.events[i].kind != TOUCHHOST_KEY; i++) ;
    key(i, TW_KEY_CTRL, 0x1d, 1);

    before = capture.count;
    CHECK(TouchHostReport(state, pen, sizeof(pen), 1040));
    CHECK(TouchHostActivity(state) == TOUCHHOST_PEN_IN_RANGE);
    CHECK(capture.count == before + 2);
    key(before, 0, 0x1d, 0);
    pointer(before + 1, 16384, 8192, 0, 0, 0);

    pen[1] = 0x11;
    CHECK(TouchHostReport(state, pen, sizeof(pen), 1050));
    CHECK(TouchHostActivity(state) == (TOUCHHOST_PEN_IN_RANGE | TOUCHHOST_PEN_DOWN));
    pointer(before + 2, 16384, 8192, TW_BTN_LEFT, 0, 0);
    lift(1060);
    CHECK(TouchHostBusy(state) && capture.count == before + 3);
    palm[23] = 1;
    TouchHostReport(state, palm, sizeof(palm), 1070);
    CHECK(TouchHostBusy(state) && capture.count == before + 3);
    pen[2] = 1;
    TouchHostReport(state, pen, sizeof(pen), 1080);
    pointer(before + 3, 16385, 8192, TW_BTN_LEFT, 0, 0);
    pen[1] = 0;
    TouchHostReport(state, pen, sizeof(pen), 1090);
    pointer(before + 4, 16385, 8192, 0, 0, 0);
    CHECK(!TouchHostBusy(state) && capture.count == before + 5 && !TouchHostActivity(state));
}

static void test_config(void)
{
    struct values v = { 150, 45, 30001, 0, 0 };
    struct tw_config cfg;

    TouchHostLoadConfig(&cfg, read_setting, &v);
    CHECK(cfg.hold_ms == 900 && (cfg.flags & TWF_HOLD));
    CHECK(cfg.rotate == 0 && cfg.scroll_step == 2600);
    CHECK((cfg.flags & TWF_PENHOLD) && cfg.sw4[TWD_DOWN] == TWA_START);
    CHECK(cfg.zoom_pct == 15);
    CHECK(TouchHostEnabled(read_setting, &v));
    v.enable_found = 1;
    CHECK(!TouchHostEnabled(read_setting, &v));
    v.enabled = 2;
    CHECK(TouchHostEnabled(read_setting, &v));
    CHECK(TouchHostEnabled(NULL, NULL));

    v.hold_time = 0;
    v.scroll_step = 200;
    v.rotation = 270;
    TouchHostLoadConfig(&cfg, read_setting, &v);
    CHECK(cfg.hold_ms == 900 && !(cfg.flags & TWF_HOLD));
    CHECK(cfg.rotate == 3 && cfg.scroll_step == 200);
    TouchHostLoadConfig(&cfg, NULL, NULL);
    CHECK(cfg.rotate == 0 && cfg.flags == TWF_DEFAULT);
}

static void test_frames(void)
{
    struct tw_frame frame = {0};

    TouchHostReset(state);
    capture.count = 0;
    CHECK(TouchHostInitFrames(state, NULL, sink, &capture));
    frame.app = TW_APP_TOUCHSCREEN;
    frame.n = 1;
    frame.c[0].id = 1;
    frame.c[0].flags = TW_CF_TIP | TW_CF_RANGE;
    frame.c[0].x = 12000;
    frame.c[0].y = 24000;
    TouchHostFrame(state, &frame, 100);
    CHECK(capture.count && capture.events[0].kind == TOUCHHOST_POINTER);
    CHECK(capture.events[0].data.pointer.x == 12000);
    frame.n = 0;
    TouchHostFrame(state, &frame, 150);
    TouchHostTick(state, 250);
    TouchHostTick(state, 350);
    CHECK(!TouchHostBusy(state));
}

int main(void)
{
    state = malloc(TouchHostSize());
    CHECK(state != NULL);
    test_init();
    test_pen();
    test_clicks();
    test_scroll_zoom();
    test_multi();
    test_reset();
    test_collection_switch();
    test_config();
    test_frames();
    TouchHostReset(state);
    free(state);
    printf("touch host: %u checks, 0 failed\n", checks);
    return 0;
}
