/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include "../../core/twcore.h"
#include "../../core/twproto.h"

/* The CF-F3's own report descriptor from the maintainers' dump. */
static const tw_u8 cf_f3_desc[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x09, 0x20, 0xA1, 0x00, 0x09, 0x42,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07,
    0x81, 0x03, 0x05, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x3F, 0x55, 0x0E, 0x65,
    0x11, 0x35, 0x00, 0x46, 0x61, 0x0A, 0x75, 0x10, 0x95, 0x01, 0x09, 0x30,
    0x81, 0x02, 0x46, 0xC9, 0x07, 0x75, 0x10, 0x95, 0x01, 0x09, 0x31, 0x81,
    0x02, 0xC0, 0x05, 0x0D, 0x55, 0x0C, 0x66, 0x01, 0x10, 0x47, 0xFF, 0xFF,
    0x00, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0x75, 0x10, 0x95, 0x01, 0x09,
    0x56, 0x81, 0x02, 0x06, 0x00, 0xFF, 0x09, 0xC5, 0x15, 0x00, 0x26, 0xFF,
    0x00, 0x75, 0x08, 0x96, 0x00, 0x01, 0xB1, 0x02, 0xC0,
};

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
    exit(1); \
} } while (0)

#define REPORT_MS 10UL   /* Endpoint bInterval from the dump. */
#define AXIS_MAX 16383U
#define SCREEN_MAX 65535U

struct output {
    struct tw_out last;
    unsigned count;
};

static void emit(void *ctx, const struct tw_out *o)
{
    struct output *out = (struct output *)ctx;
    out->last = *o;
    out->count++;
}

static unsigned normalized(unsigned v)
{
    return v * 65535UL / AXIS_MAX;
}

static unsigned mapped(unsigned v, unsigned lo, unsigned hi)
{
    if (v <= lo) return 0;
    if (v >= hi) return SCREEN_MAX;
    return (v - lo) * 65535UL / (hi - lo);
}

static void sample(struct tw_hid *hid, struct tw_engine *engine,
                   tw_u32 now, unsigned down, unsigned x, unsigned y)
{
    /* Scan Time in 100 us units, wrapping independently of host time.
     * Nonzero padding must not turn a lift into a contact.
     */
    unsigned scan = (65450UL + now * 10) & 0xFFFFU;
    tw_u8 report[7];
    struct tw_frame frame;

    report[0] = (tw_u8)(0xFE | down);
    report[1] = (tw_u8)x;
    report[2] = (tw_u8)(x >> 8);
    report[3] = (tw_u8)y;
    report[4] = (tw_u8)(y >> 8);
    report[5] = (tw_u8)scan;
    report[6] = (tw_u8)(scan >> 8);
    CHECK(tw_hid_input(hid, report, sizeof(report), &frame) == 1);
    CHECK(frame.app == TW_APP_TOUCHSCREEN && !frame.rel && frame.n == down);
    CHECK(!frame.buttons);
    if (down) {
        CHECK(frame.c[0].id == 0 && frame.c[0].flags == (TW_CF_RANGE | TW_CF_TIP));
        CHECK(frame.c[0].x == normalized(x) && frame.c[0].y == normalized(y));
    }
    tw_engine_frame(engine, &frame, now);
}

static void descriptor(struct tw_hid *hid)
{
    const struct tw_digi *d = &hid->d[0];
    const struct tw_slot *s = &d->s[0];
    tw_u8 feature[256] = {0};

    CHECK(sizeof(cf_f3_desc) == 105);
    CHECK(tw_hid_parse(hid, cf_f3_desc, sizeof(cf_f3_desc)) == 1);
    CHECK(tw_hid_is_touch(hid));
    CHECK(d->app == TW_APP_TOUCHSCREEN && !d->rel && d->nslots == 1);
    CHECK(!hid->anyid && !d->repid && d->inbits == 56);
    CHECK(s->tip.off == 0 && s->tip.size == 1 && s->tip.lmin == 0 && s->tip.lmax == 1);
    CHECK(s->range.off < 0);
    CHECK(s->x.off == 8 && s->y.off == 24 && s->x.size == 16 && s->y.size == 16);
    CHECK(s->x.lmin == 0 && s->y.lmin == 0 &&
          s->x.lmax == AXIS_MAX && s->y.lmax == AXIS_MAX);
    CHECK(d->scan.off == 40 && d->scan.size == 16 && d->scan.lmax == 65535L);
    /* Startup GET_REPORT is gated on maxc. Input programming uses the
     * mode and selection builders. Give them room for the full feature.
     */
    CHECK(tw_hid_feature_len(hid, 0) == sizeof(feature));
    CHECK(hid->maxc.off < 0 && tw_hid_maxc_value(hid, feature, sizeof(feature)) == 0);
    CHECK(tw_hid_mode_report(hid, 2, feature, sizeof(feature)) == 0);
    CHECK(tw_hid_select_report(hid, feature, sizeof(feature)) == 0);
}

static void perimeter(struct tw_hid *hid)
{
    static const unsigned points[][2] = {
        {0, 0}, {8192, 0}, {AXIS_MAX, 0}, {AXIS_MAX, AXIS_MAX}, {0, AXIS_MAX}
    };
    struct tw_engine engine;
    struct tw_config cfg;
    struct tw_info info;
    struct output out = {0};
    unsigned i;

    tw_config_default(&cfg);
    tw_engine_init(&engine, &cfg, emit, NULL, &out);
    for (i = 0; i < sizeof(points) / sizeof(points[0]); i++) {
        unsigned x = points[i][0], y = points[i][1];
        sample(hid, &engine, i * REPORT_MS, 1, x, y);
        CHECK(out.count && out.last.flags == TW_OUT_ABS);
        CHECK(out.last.buttons == (i ? TW_BTN_LEFT : 0));
        CHECK(out.last.x == normalized(x) && out.last.y == normalized(y));
    }
    sample(hid, &engine, i * REPORT_MS, 0, 123, 456);
    CHECK(!out.last.buttons && engine.state == TWS_IDLE);
    tw_info_fill(&info, &engine);
    CHECK(info.drags == 1 && info.frames == i + 1);
    CHECK(!info.rawdown);
    CHECK(info.rawx == 0 && info.rawy == SCREEN_MAX);
}

static void calibration(struct tw_hid *hid, unsigned orientation, unsigned inset)
{
    static const unsigned targets[][2] = {
        {3041, 4087}, {12981, 4087}, {12981, 11679}, {3041, 11679}
    };
    struct tw_config cfg;
    struct tw_engine engine;
    struct tw_info info;
    struct output pointer = {0};
    unsigned i;
    unsigned xmin = inset ? 16000 : 0, xmax = inset ? 49000 : SCREEN_MAX;
    unsigned ymin = inset ? 21000 : 0, ymax = inset ? 51000 : SCREEN_MAX;

    tw_config_default(&cfg);
    CHECK(tw_config_set(&cfg, "SwapXY", (orientation & 1) != 0));
    CHECK(tw_config_set(&cfg, "InvertX", (orientation & 2) != 0));
    CHECK(tw_config_set(&cfg, "InvertY", (orientation & 4) != 0));
    CHECK(tw_config_set(&cfg, "XMin", xmin));
    CHECK(tw_config_set(&cfg, "XMax", xmax));
    CHECK(tw_config_set(&cfg, "YMin", ymin));
    CHECK(tw_config_set(&cfg, "YMax", ymax));
    tw_engine_init(&engine, &cfg, emit, NULL, &pointer);

    for (i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
        unsigned x = targets[i][0], y = targets[i][1];
        unsigned rawx = normalized((orientation & 1) ? y : x);
        unsigned rawy = normalized((orientation & 1) ? x : y);
        tw_u32 now = 100 + i * 1000UL;
        tw_u32 seq;
        if (orientation & 2) rawx = SCREEN_MAX - rawx;
        if (orientation & 4) rawy = SCREEN_MAX - rawy;

        /* Model the target sampler polling fresh tip-down data in order.
         * The current pointer position (including clipping) is irrelevant.
         */
        tw_info_fill(&info, &engine);
        CHECK(!info.rawdown);
        seq = info.rawseq;
        sample(hid, &engine, now, 1, x, y);
        sample(hid, &engine, now + REPORT_MS, 1, x, y);
        tw_info_fill(&info, &engine);
        CHECK(info.rawdown && info.rawseq == seq + 2);
        CHECK(info.rawx == rawx && info.rawy == rawy);
        CHECK(info.scrx == mapped(rawx, xmin, xmax) && info.scry == mapped(rawy, ymin, ymax));
        CHECK(pointer.last.x == info.scrx && pointer.last.y == info.scry);

        sample(hid, &engine, now + 2 * REPORT_MS, 0, 0, 0);
        tw_info_fill(&info, &engine);
        CHECK(!info.rawdown && info.rawseq == seq + 2);
        CHECK(info.rawx == rawx && info.rawy == rawy);
        CHECK(pointer.last.buttons == TW_BTN_LEFT && info.taps == i + 1);
        tw_engine_tick(&engine, now + 500);
        CHECK(!pointer.last.buttons);
    }
}

static void absolute_mouse(void)
{
    struct tw_frame frame = {0};
    struct tw_engine engine;
    struct tw_config cfg;
    struct tw_info info;

    /* An absolute mouse sibling of a digitizer can still own the engine. */
    tw_config_default(&cfg);
    CHECK(tw_config_set(&cfg, "XMin", 1000));
    tw_engine_init(&engine, &cfg, NULL, NULL, NULL);
    frame.app = TW_APP_MOUSE;
    frame.n = 1;
    frame.buttons = TW_BTN_LEFT;
    frame.c[0].flags = TW_CF_RANGE | TW_CF_TIP;
    frame.c[0].x = 1000;
    frame.c[0].y = 2345;
    tw_engine_frame(&engine, &frame, 0);
    tw_info_fill(&info, &engine);
    CHECK(info.rawdown && info.rawseq == 1);
    CHECK(info.rawx == 1000 && info.rawy == 2345 && info.scrx == 0 && info.scry == 2345);
    frame.buttons = 0;
    frame.c[0].flags = TW_CF_RANGE;
    tw_engine_frame(&engine, &frame, REPORT_MS);
    tw_info_fill(&info, &engine);
    CHECK(!info.rawdown && info.rawseq == 1);
}

int main(void)
{
    struct tw_hid hid;
    unsigned orientation, inset;

    descriptor(&hid);
    perimeter(&hid);
    puts("PASS CF-F3 descriptor, feature selection, corners, drag and lift at simulated 100 Hz");
    for (inset = 0; inset < 2; inset++)
        for (orientation = 0; orientation < 8; orientation++)
            calibration(&hid, orientation, inset);
    puts("PASS CF-F3 calibration tap sampling across 16 mappings");
    absolute_mouse();
    puts("PASS absolute mouse sibling calibration samples");
    return 0;
}
