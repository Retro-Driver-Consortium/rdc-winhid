/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include "../../core/twcore.h"
#include "../../host/touchhost.h"

/* HID Usage Tables sections 4 and 16; HID 1.11 section 6.2.2.
 * Four finger slots per packet, ten per frame. Continuation counts are zero.
 */
#define FINGER 0x05, 0x0D, 0x09, 0x22, 0xA1, 2, \
    0x09, 0x42, 0x09, 0x47, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 2, 0x81, 2, \
    0x95, 6, 0x81, 1, \
    0x09, 0x51, 0x25, 127, 0x75, 8, 0x95, 1, 0x81, 2, \
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x0F, \
    0x75, 16, 0x95, 2, 0x81, 2, \
    0x05, 0x0D, 0x09, 0x48, 0x09, 0x49, 0x81, 2, 0xC0
static const tw_u8 descriptor[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 1, 0x85, 1,
    FINGER, FINGER, FINGER, FINGER,
    0x09, 0x56, 0x27, 0xFF, 0xFF, 0, 0, 0x95, 1, 0x81, 2,
    0x09, 0x54, 0x25, 10, 0x75, 8, 0x81, 2,
    0x85, 2, 0x09, 0x55, 0xB1, 2,
    0xC0,
    0x09, 0x0E, 0xA1, 1, 0x85, 3,
    0x09, 0x23, 0xA1, 2,
    0x09, 0x52, 0x25, 2, 0xB1, 2,
    0x09, 0x53, 0x25, 127, 0xB1, 2,
    0xC0, 0xC0,
    0x05, 0x0D, 0x09, 0x02, 0xA1, 1, 0x85, 4,
    0x09, 0x32, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 1, 0x81, 2,
    0x75, 7, 0x81, 1, 0x05, 1, 0x09, 0x30, 0x09, 0x31,
    0x25, 127, 0x75, 8, 0x95, 2, 0x81, 2, 0xC0
};

static int checks, failures;
#define CHECK(x) do { \
    checks++; \
    if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); failures++; } \
} while (0)

static void packet(tw_u8 *r, unsigned first, unsigned count, int low_conf)
{
    unsigned i;
    r[0] = 1;
    for (i = 0; i < 4; i++) {
        tw_u8 *finger = r + 1 + 10 * i;
        unsigned j;
        for (j = 0; j < 10; j++) finger[j] = 0;
        finger[0] = (tw_u8)((int)i == low_conf ? 1 : 3);
        finger[1] = (tw_u8)(first + i);
        finger[2] = (tw_u8)(first + i);
        finger[4] = 100;
        finger[6] = 9;
        finger[8] = 12;
    }
    r[41] = 0x34;
    r[42] = 0x12;
    r[43] = (tw_u8)count;
}

static tw_u32 gate_epoch;
static unsigned gate_cut;
static unsigned gate_frames;
static int gate_consumes = 1;
static union { tw_u32 align; unsigned char bytes[65536]; } host;

static void sink(void *ctx, const struct touchhost_event *event) { (void)ctx; (void)event; }

static int gate(void *ctx, const struct tw_frame *frame)
{
    (void)ctx;
    gate_cut = (frame->physical_flags & TW_CF_CUT) != 0;
    gate_epoch = TouchHostGateEpoch(host.bytes);
    ++gate_frames;
    return gate_consumes;
}

/* A frame begun before a capture boundary completes marked; a new frame
 * that replaces it does not. Its epoch is kept. */
static void boundary(void)
{
    tw_u8 r[44], mode[70], id;
    tw_u32 epoch = 0;

    CHECK(TouchHostSize() <= sizeof(host));
    CHECK(TouchHostInit(host.bytes, descriptor, sizeof(descriptor), NULL, sink, NULL,
                        mode, sizeof(mode), &id) > 0);
    TouchHostSetGate(host.bytes, gate, NULL);
    packet(r, 11, 8, -1);
    TouchHostReportEpoch(host.bytes, r, sizeof(r), 10, 5, &epoch);
    TouchHostBreakPartial(host.bytes);
    packet(r, 15, 0, -1);
    TouchHostReportEpoch(host.bytes, r, sizeof(r), 20, 5, &epoch);
    CHECK(gate_frames == 1 && gate_cut && gate_epoch == 5);
    packet(r, 31, 10, -1);
    TouchHostReportEpoch(host.bytes, r, sizeof(r), 30, 5, &epoch);
    TouchHostBreakPartial(host.bytes);
    packet(r, 50, 2, -1);
    TouchHostReportEpoch(host.bytes, r, sizeof(r), 40, 5, &epoch);
    CHECK(gate_frames == 2 && !gate_cut && gate_epoch == 5);
    /* A consumed pen frame leaves the finger's activity; a consumed finger
     * frame ends it. */
    gate_consumes = 0;
    packet(r, 60, 4, -1);
    TouchHostReportEpoch(host.bytes, r, sizeof(r), 50, 5, &epoch);
    CHECK(TouchHostActivity(host.bytes) & TOUCHHOST_FINGER_DOWN);
    gate_consumes = 1;
    {
        tw_u8 pen[] = {4, 1, 10, 20};
        TouchHostReportEpoch(host.bytes, pen, sizeof(pen), 60, 5, &epoch);
    }
    CHECK(TouchHostActivity(host.bytes) & TOUCHHOST_FINGER_DOWN);
    packet(r, 60, 4, -1);
    TouchHostReportEpoch(host.bytes, r, sizeof(r), 70, 5, &epoch);
    CHECK(!TouchHostActivity(host.bytes));
}

int main(void)
{
    struct tw_hid h;
    struct tw_frame f;
    tw_u8 r[44], mode[3], max[] = {2, 10};
    unsigned i;
    CHECK(tw_hid_parse(&h, descriptor, sizeof(descriptor)) == 2);
    CHECK(h.d[0].app == TW_APP_TOUCHSCREEN);
    CHECK(h.d[0].nslots == 4 && h.d[0].inbits == 43 * 8);
    CHECK(tw_hid_feature_len(&h, h.maxc_id) == 2);
    CHECK(tw_hid_maxc_value(&h, max, sizeof(max)) == 10);
    CHECK(tw_hid_mode_report(&h, 2, mode, sizeof(mode)) == 3);
    CHECK(mode[0] == 3 && mode[1] == 2 && mode[2] == 0);

    packet(r, 11, 8, 1);
    CHECK(tw_hid_get(r + 1, sizeof(r) - 1, &h.d[0].scan) == 0x1234);
    CHECK(!tw_hid_input(&h, r, sizeof(r), &f));
    packet(r, 15, 0, -1);
    CHECK(tw_hid_input(&h, r, sizeof(r), &f));
    CHECK(f.n == 7);
    for (i = 0; i < 7; i++)
        CHECK(f.c[i].id == 11 + i + (i != 0));

    packet(r, 31, 10, -1);
    CHECK(!tw_hid_input(&h, r, sizeof(r), &f));
    packet(r, 35, 0, -1);
    CHECK(!tw_hid_input(&h, r, sizeof(r), &f));
    packet(r, 39, 0, -1);
    CHECK(tw_hid_input(&h, r, sizeof(r), &f));
    CHECK(f.n == 10);
    for (i = 0; i < 10; i++) {
        CHECK(f.c[i].id == 31 + i);
        CHECK((f.c[i].flags & (TW_CF_TIP | TW_CF_NOCONF)) == TW_CF_TIP);
        CHECK(f.c[i].x == (31 + i) * 65535UL / 4095);
        CHECK(f.c[i].y == 100 * 65535UL / 4095);
        CHECK(f.c[i].w == 9 * 65535UL / 4095 && f.c[i].h == 12 * 65535UL / 4095);
    }
    for (i = 0; i < 2; i++) {
        tw_u8 pen[] = {4, 0, 10, 20};
        unsigned j;
        pen[1] = (tw_u8)i;
        packet(r, 51, 8, -1);
        CHECK(!tw_hid_input(&h, r, sizeof(r), &f));
        CHECK(tw_hid_input(&h, pen, sizeof(pen), &f));
        CHECK(f.app == TW_APP_PEN && f.n == i);
        packet(r, 55, 0, -1);
        CHECK(tw_hid_input(&h, r, sizeof(r), &f));
        CHECK(f.app == TW_APP_TOUCHSCREEN && f.n == 8);
        for (j = 0; j < f.n; j++) CHECK(f.c[j].id == 51 + j);
    }
    boundary();
    printf("%d hybrid touch checks, %d failures\n", checks, failures);
    return failures != 0;
}
