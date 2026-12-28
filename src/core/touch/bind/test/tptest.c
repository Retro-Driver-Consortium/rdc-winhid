/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tptest.c - host tests of tpass.c (record 0030, sections 6.1 and 11.1): the layouts admitted
 * and refused, the reconstructed collections byte by byte, the parse-back check against altered
 * descriptors, the report lengths and the input queue.
 */
#include <stdio.h>
#include <string.h>
#include "../tpass.h"
#include "../../core/descbuild.h"

/* descbuild.c's keyboard encoder, unused here, takes it from twcfg.c. */
tw_u8 tw_key_usage(int key)
{
    return (tw_u8)key;
}

static int failures, group_failures;

#define CHECK(e) do { if (!(e)) { failures++; group_failures++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

static void begin(void)
{
    group_failures = 0;
}

static void end(const char *name)
{
    if (!group_failures) printf("PASS %s\n", name);
    else printf("FAIL %s\n", name);
}

/* RDCTOUCH's vendor collection: it sets no physical range and no unit. */
static const tw_u8 vendor[] = {
    0x06, 0x54, 0xFF, 0x09, 0x57, 0xA1, 0x01,
    0x85, 0xF0, 0x09, 0x02, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 64, 0xB1, 0x02,
    0x85, 0xF1, 0x09, 0x03, 0x95, 16, 0xB1, 0x02,
    0x85, 0xF2, 0x09, 0x04, 0x95, 32, 0xB1, 0x02,
    0xC0
};

/* A touch screen with one contact in report 1, physical range and unit left set. */
#define TOUCH \
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01, \
    0x09, 0x22, 0xA1, 0x02, 0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, \
    0x95, 0x07, 0x81, 0x03, 0x05, 0x01, 0x26, 0xFF, 0x0F, 0x46, 0x58, 0x02, 0x65, 0x11, 0x55, 0x0E, \
    0x75, 0x10, 0x95, 0x01, 0x09, 0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02, 0xC0, 0xC0

#define KEYBOARD_BODY \
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, \
    0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x95, 0x05, 0x91, 0x02, 0x95, 0x03, 0x91, 0x03, \
    0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x25, 0x65, 0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0xC0

#define CONSUMER(id) \
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, (id), 0x19, 0x00, 0x2A, 0x3C, 0x02, \
    0x15, 0x00, 0x26, 0x3C, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0

/* A System Control collection with a feature and an output of different lengths. */
#define SYSTEM(id) \
    0x05, 0x01, 0x09, 0x80, 0xA1, 0x01, 0x85, (id), 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, \
    0x09, 0x02, 0x95, 0x03, 0xB1, 0x02, 0x09, 0x03, 0x95, 0x05, 0x91, 0x02, 0xC0

#define VENDOR_PAGE(id) \
    0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01, 0x85, (id), 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, \
    0x09, 0x02, 0x95, 0x03, 0x81, 0x02, 0xC0

#define MOUSE(id) \
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, (id), 0x09, 0x01, 0xA1, 0x00, \
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02, \
    0x95, 0x05, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, \
    0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xC0, 0xC0

#define CONFIG(id) \
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, (id), 0x09, 0x52, 0x15, 0x00, 0x25, 0x0A, \
    0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0

static tw_u8 generated[512], out[0x10000];
static tw_u32 generated_len;
static struct tp_map map;
static struct tp_work work;
static struct tp_in in;

static int build(const tw_u8 *rd, tw_u32 len, int mode)
{
    int first, second;
    in.rd = rd;
    in.rdlen = len;
    in.base = generated;
    in.baselen = generated_len;
    in.vendor = vendor;
    in.vendorlen = sizeof(vendor);
    in.mode = mode;
    first = tp_build(&in, NULL, 0xFFFFUL, &map, &work);
    if (first != TP_OK) {
        CHECK(!map.len && !map.ids && !map.collections);
        CHECK(tp_build(&in, out, 0xFFFFUL, &map, &work) == first);
        return first;
    }
    {
        tw_u32 counted = map.len;
        memset(out, 0xEE, sizeof(out));
        second = tp_build(&in, out, counted, &map, &work);
        CHECK(second != TP_OK || map.len == counted);
        CHECK(out[counted] == 0xEE);
    }
    return second;
}
#define BUILD(rd, mode) build(rd, (tw_u32)sizeof(rd), mode)

/* What stands between the generated collections and the vendor collection's reset. */
static int passed_is(const tw_u8 *want, tw_u32 len)
{
    static const tw_u8 neutral[] = { 0x35, 0, 0x45, 0, 0x55, 0, 0x65, 0 };
    tw_u32 at = generated_len + len;
    return map.len == at + sizeof(neutral) + sizeof(vendor) &&
        !memcmp(out, generated, generated_len) && !memcmp(out + generated_len, want, len) &&
        !memcmp(out + at, neutral, sizeof(neutral)) &&
        !memcmp(out + at + sizeof(neutral), vendor, sizeof(vendor));
}

static const tw_u8 composite[] = {
    TOUCH,
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x02, KEYBOARD_BODY,
    CONSUMER(3), CONFIG(5), SYSTEM(9)
};

static void test_composite(void)
{
    /* The keyboard inherits the touch screen's physical range, unit, size and count. */
    static const tw_u8 want[] = {
        0x05, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x0F, 0x35, 0x00, 0x46, 0x58, 0x02, 0x55, 0x0E,
        0x65, 0x11, 0x75, 0x10, 0x95, 0x01, 0x0B, 0x06, 0x00, 0x01, 0x00, 0xA1, 0x01,
        0x85, 0x04, KEYBOARD_BODY,
        0x05, 0x0C, 0x15, 0x00, 0x25, 0x65, 0x35, 0x00, 0x46, 0x58, 0x02, 0x55, 0x0E,
        0x65, 0x11, 0x75, 0x08, 0x95, 0x06, 0x0B, 0x01, 0x00, 0x0C, 0x00, 0xA1, 0x01,
        0x85, 0x05, 0x19, 0x00, 0x2A, 0x3C, 0x02, 0x15, 0x00, 0x26, 0x3C, 0x02,
        0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0,
        0x05, 0x01, 0x15, 0x00, 0x25, 0x0A, 0x35, 0x00, 0x46, 0x58, 0x02, 0x55, 0x0E,
        0x65, 0x11, 0x75, 0x08, 0x95, 0x01, 0x0B, 0x80, 0x00, 0x01, 0x00, 0xA1, 0x01,
        0x85, 0x06, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x09, 0x02, 0x95, 0x03, 0xB1, 0x02,
        0x09, 0x03, 0x95, 0x05, 0x91, 0x02, 0xC0
    };
    begin();
    CHECK(BUILD(composite, 1) == TP_OK);
    CHECK(passed_is(want, sizeof(want)));
    CHECK(map.collections == 3 && map.ids == 3);
    CHECK(map.up[2] == 4 && map.up[3] == 5 && map.up[9] == 6 && !map.up[1] && !map.up[5]);
    CHECK(map.down[4] == 2 && map.down[5] == 3 && map.down[6] == 9 && !map.down[2]);
    CHECK(map.bytes[TP_INPUT][4] == 8 && map.bytes[TP_OUTPUT][4] == 2 && !map.bytes[TP_FEATURE][4]);
    CHECK(map.bytes[TP_INPUT][5] == 3 && !map.bytes[TP_OUTPUT][5]);
    CHECK(map.bytes[TP_FEATURE][6] == 4 && map.bytes[TP_OUTPUT][6] == 6 && !map.bytes[TP_INPUT][6]);
    CHECK(map.release[4] && map.release[5] && !map.release[6]);
    CHECK(tp_presented(&map, TP_INPUT, 2) == 4 && !tp_presented(&map, TP_INPUT, 9) &&
          tp_presented(&map, TP_FEATURE, 9) == 6 && !tp_presented(&map, TP_INPUT, 1));
    CHECK(tp_stride(&map) == 8);
    end("a keyboard with its lights, a consumer and a system collection beside a touch screen");

    begin();
    in.vendorlen = 0;
    CHECK(tp_build(&in, out, 0xFFFFUL, &map, &work) == TP_OK);
    CHECK(map.len == generated_len + sizeof(want));
    end("no vendor collection");
}

static void test_state(void)
{
    static const tw_u8 before[] = {
        TOUCH, 0x85, 0x07, 0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, KEYBOARD_BODY
    };
    static const tw_u8 before_unused[] = {
        TOUCH, 0x85, 0x07, 0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x08, KEYBOARD_BODY
    };
    /* Nothing global but the usage page, id and logical range is set inside. */
    static const tw_u8 carried[] = {
        TOUCH, 0x05, 0x0C, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x85, 0x04,
        0x09, 0x01, 0xA1, 0x01, 0x19, 0xB0, 0x29, 0xB7, 0x81, 0x02, 0xC0
    };
    static const tw_u8 first[] = {
        0x05, 0x01, 0x09, 0x80, 0xA1, 0x01, 0x85, 0x03, 0x19, 0x81, 0x29, 0x83, 0x25, 0x01,
        0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xC0, TOUCH
    };
    static const tw_u8 first_want[] = {
        0x05, 0x01, 0x15, 0x00, 0x25, 0x00, 0x35, 0x00, 0x45, 0x00, 0x55, 0x00, 0x65, 0x00,
        0x0B, 0x80, 0x00, 0x01, 0x00, 0xA1, 0x01, 0x85, 0x04, 0x19, 0x81, 0x29, 0x83, 0x25, 0x01,
        0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xC0
    };
    /* The device never sets a Report Size, so its field has none; the copy would inherit one. */
    static const tw_u8 sizeless[] = {
        0x05, 0x01, 0x09, 0x80, 0xA1, 0x01, 0x85, 0x03, 0x19, 0x81, 0x29, 0x83, 0x25, 0x01,
        0x95, 0x08, 0x81, 0x02, 0xC0, TOUCH
    };
    static const tw_u8 extended[] = {
        TOUCH, 0x05, 0x0D, 0x0B, 0x01, 0x00, 0x0C, 0x00, 0xA1, 0x01, 0x85, 0x04, 0x15, 0x00,
        0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x0B, 0xE9, 0x00, 0x0C, 0x00, 0x81, 0x02, 0xC0
    };
    begin();
    CHECK(BUILD(before, 0) == TP_OK);
    CHECK(map.up[7] == 4 && map.bytes[TP_INPUT][4] == 8);
    CHECK(out[generated_len + 20] == 0x85 && out[generated_len + 21] == 0x04);
    end("a report id set before the collection");
    begin();
    CHECK(BUILD(before_unused, 0) == TP_OK);
    CHECK(map.ids == 1 && !map.up[7] && map.up[8] == 4);
    end("a report id set before the collection and not used in it");
    begin();
    CHECK(BUILD(carried, 0) == TP_OK);
    CHECK(map.bytes[TP_INPUT][4] == 2);
    end("global state carried into a collection");
    begin();
    CHECK(BUILD(first, 0) == TP_OK);
    CHECK(passed_is(first_want, sizeof(first_want)));
    end("state the device never set is written as its default");
    begin();
    CHECK(BUILD(sizeless, 0) == TP_MISMATCH);
    end("a report size the device never set is refused");
    begin();
    CHECK(BUILD(extended, 0) == TP_OK);
    end("extended usages");
}

static void test_push(void)
{
    static const tw_u8 inside[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x15, 0x00, 0x25, 0x01,
        0x75, 0x01, 0x95, 0x08, 0xA4, 0x85, 0x04, 0x75, 0x08, 0x95, 0x01, 0x09, 0xE9, 0x81, 0x02,
        0xB4, 0x09, 0xEA, 0x81, 0x02, 0xC0
    };
    static const tw_u8 outside_pop[] = {
        TOUCH, 0xA4, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x15, 0x00, 0x25, 0x01,
        0x75, 0x01, 0x95, 0x08, 0x09, 0xE9, 0x81, 0x02, 0xB4, 0xC0
    };
    /* The stack ends as deep as it began. */
    static const tw_u8 pop_and_push[] = {
        TOUCH, 0xA4, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x15, 0x00, 0x25, 0x01,
        0x75, 0x01, 0x95, 0x08, 0x09, 0xE9, 0x81, 0x02, 0xB4, 0xA4, 0xC0, 0xB4
    };
    static const tw_u8 open_push[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x15, 0x00, 0x25, 0x01,
        0x75, 0x01, 0x95, 0x08, 0x09, 0xE9, 0x81, 0x02, 0xA4, 0xC0, 0xB4
    };
    static const tw_u8 around[] = { TOUCH, 0xA4, CONSUMER(3), 0xB4 };
    begin();
    CHECK(BUILD(inside, 0) == TP_OK);
    CHECK(map.up[3] == 4 && map.up[4] == 5);
    CHECK(map.bytes[TP_INPUT][4] == 2 && map.bytes[TP_INPUT][5] == 2);
    end("Push and Pop inside a collection");
    begin();
    CHECK(BUILD(outside_pop, 0) == TP_PUSH_POP);
    CHECK(BUILD(pop_and_push, 0) == TP_PUSH_POP);
    end("a Pop of state pushed outside the collection is refused");
    begin();
    CHECK(BUILD(open_push, 0) == TP_PUSH_POP);
    end("a Push left open at the collection's end is refused");
    begin();
    CHECK(BUILD(around, 0) == TP_OK);
    end("Push and Pop around a collection");
}

static void test_ids(void)
{
    static const tw_u8 two[] = { TOUCH, CONSUMER(3), SYSTEM(3) };
    static const tw_u8 same_type[] = { TOUCH, CONSUMER(3), MOUSE(3) };
    static const tw_u8 with_touch[] = { TOUCH, CONSUMER(1) };
    static const tw_u8 other_type[] = { TOUCH, SYSTEM(1) };
    static const tw_u8 with_config[] = { TOUCH, CONFIG(9), SYSTEM(9) };
    static const tw_u8 unnumbered[] = {
        0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x15, 0x00, 0x25, 0x01, 0x75, 0x08, 0x95, 0x01,
        0x09, 0x42, 0x81, 0x02, 0xC0, 0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, KEYBOARD_BODY
    };
    static const tw_u8 alone[] = { TOUCH, CONFIG(5) };
    static tw_u8 many[0x4000];
    unsigned n, id, count;
    begin();
    CHECK(BUILD(two, 0) == TP_OK);
    CHECK(map.ids == 1 && map.bytes[TP_INPUT][4] == 3 && map.bytes[TP_FEATURE][4] == 4);
    end("one id for different report types of two passing collections");
    begin();
    CHECK(BUILD(same_type, 0) == TP_SHARED_ID);
    CHECK(BUILD(with_touch, 0) == TP_SHARED_ID);
    CHECK(BUILD(with_config, 0) == TP_SHARED_ID);
    end("a shared report id is refused");
    begin();
    CHECK(BUILD(other_type, 0) == TP_SHARED_ID);
    end("an id a served collection uses for another report type is refused");
    begin();
    CHECK(BUILD(unnumbered, 0) == TP_UNNUMBERED);
    CHECK(BUILD(alone, 1) == TP_NONE);
    end("an unnumbered descriptor, and one with nothing to pass");

    for (count = 236; count <= 237; count++) {
        static const tw_u8 touch[] = { TOUCH };
        static const tw_u8 open[] = { 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x15, 0x00,
                                      0x25, 0x7F, 0x75, 0x08, 0x95, 0x01 };
        memcpy(many, touch, sizeof(touch));
        n = sizeof(touch);
        memcpy(many + n, open, sizeof(open));
        n += sizeof(open);
        for (id = 0; id < count; id++) {
            many[n++] = 0x85;
            many[n++] = (tw_u8)(id + 2);
            many[n++] = 0x09;
            many[n++] = 0x02;
            many[n++] = 0xB1;
            many[n++] = 0x02;
        }
        many[n++] = 0xC0;
        begin();
        CHECK(build(many, n, 0) == (count == 236 ? TP_OK : TP_IDS));
        if (count == 236) CHECK(map.up[237] == TP_ID_LAST);
        end(count == 236 ? "236 report ids fill the range" : "one report id too many is refused");
    }
}

/* A consumer collection with so many input reports of one byte, from report id 2. */
static int inputs(unsigned count)
{
    static const tw_u8 head[] = { TOUCH, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x15, 0x00,
                                  0x25, 0x7F, 0x75, 0x08, 0x95, 0x01 };
    static tw_u8 rd[1024];
    unsigned n = sizeof(head), id;
    memcpy(rd, head, sizeof(head));
    for (id = 2; id < 2 + count; id++) {
        rd[n++] = 0x85;
        rd[n++] = (tw_u8)id;
        rd[n++] = 0x09;
        rd[n++] = 0xE9;
        rd[n++] = 0x81;
        rd[n++] = 0x02;
    }
    rd[n++] = 0xC0;
    return build(rd, n, 0);
}

static void test_room(void)
{
    tw_u32 len;
    begin();
    CHECK(BUILD(composite, 1) == TP_OK);
    len = map.len;
    CHECK(tp_build(&in, NULL, len - 1, &map, &work) == TP_ROOM && !map.len && !map.up[2]);
    memset(out, 0xEE, sizeof(out));
    CHECK(tp_build(&in, out, len - 1, &map, &work) == TP_ROOM && out[len - 1] == 0xEE);
    CHECK(tp_build(&in, out, len, &map, &work) == TP_OK);
    end("a presented descriptor past the limit is refused and nothing is written past it");
}

static void test_mouse(void)
{
    static const tw_u8 mouse[] = { TOUCH, MOUSE(3) };
    static const tw_u8 pointer[] = {
        TOUCH, 0x05, 0x01, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x30, 0x75, 0x08, 0x95, 0x01,
        0x81, 0x06, 0xC0
    };
    begin();
    CHECK(BUILD(mouse, 0) == TP_OK);
    CHECK(map.bytes[TP_INPUT][4] == 4 && !map.release[4]);
    end("a mouse passes on a device with no mode feature");
    begin();
    CHECK(BUILD(mouse, 1) == TP_NONE);
    CHECK(BUILD(pointer, 0) == TP_NONE);
    end("the mouse of a device with a mode feature stays with the engine");
}

static void test_vendor(void)
{
    static const tw_u8 alone[] = { TOUCH, VENDOR_PAGE(3), VENDOR_PAGE(4) };
    static const tw_u8 beside[] = { TOUCH, VENDOR_PAGE(3), CONSUMER(4) };
    static const tw_u8 shared[] = { TOUCH, VENDOR_PAGE(4), CONSUMER(4) };
    begin();
    CHECK(BUILD(alone, 0) == TP_NONE);
    CHECK(BUILD(beside, 0) == TP_OK);
    CHECK(map.collections == 1 && map.up[4] == 4 && !map.up[3]);
    CHECK(BUILD(shared, 0) == TP_SHARED_ID);
    end("vendor collections are not presented");
}

static void test_malformed(void)
{
    static const tw_u8 long_item[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0xFE, 0x01, 0x10, 0x00, 0x15, 0x00,
        0x25, 0x01, 0x75, 0x08, 0x95, 0x01, 0x09, 0xE9, 0x81, 0x02, 0xC0
    };
    static const tw_u8 long_outside[] = { TOUCH, 0xFE, 0x01, 0x10, 0x00, CONSUMER(3) };
    static const tw_u8 two_usages[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x03, 0xC0
    };
    static const tw_u8 page_after[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0x05, 0x01, 0xA1, 0x01, 0x85, 0x03, 0xC0
    };
    static const tw_u8 zero_id[] = { TOUCH, CONSUMER(0) };
    static const tw_u8 overflow[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x77, 0, 0, 1, 0, 0x97, 0, 0, 1, 0,
        0x09, 0xE9, 0x81, 0x02, 0xC0
    };
    tw_u32 n;
    begin();
    CHECK(BUILD(long_item, 0) == TP_ITEM);
    CHECK(BUILD(long_outside, 0) == TP_OK);
    CHECK(BUILD(two_usages, 0) == TP_ITEM);
    CHECK(BUILD(page_after, 0) == TP_ITEM);
    CHECK(BUILD(zero_id, 0) == TP_ITEM);
    CHECK(BUILD(overflow, 0) == TP_ITEM);
    end("long, ambiguous, zero id and overflowing items are refused");
    begin();
    for (n = 0; n < sizeof(composite); n++) {
        /* Exact-size copies, so a read past the end is one the sanitizer sees. */
        static tw_u8 cut[sizeof(composite)];
        tw_u8 *at = cut + sizeof(cut) - n;
        int st;
        memcpy(at, composite, n);
        st = build(at, n, 1);
        CHECK(st == TP_ITEM || st == TP_NONE || (st == TP_OK && map.collections < 3));
    }
    end("a descriptor cut at every byte");
}

/* One altered byte of a good presented descriptor. */
static int altered(tw_u32 at, tw_u8 value)
{
    tw_u8 old = out[at];
    int st;
    out[at] = value;
    st = tp_check(&in, out, map.len, &map, &work);
    out[at] = old;
    return st;
}

static void test_check(void)
{
    tw_u32 at, i, missed = 0;
    tw_u8 old;
    begin();
    CHECK(BUILD(composite, 1) == TP_OK);
    CHECK(tp_check(&in, out, map.len, &map, &work) == TP_OK);
    at = generated_len;
    CHECK(out[at + 18] == 0x95 && out[at + 21] == 0x06 && out[at + 26] == 0x01);
    CHECK(altered(at + 21, 0x07) == TP_MISMATCH);       /* the opening usage */
    CHECK(altered(at + 26, 0x02) == TP_MISMATCH);       /* the collection type */
    CHECK(altered(at + 10, 0x59) == TP_MISMATCH);        /* Physical Maximum */
    CHECK(altered(at + 14, 0x66) == TP_MISMATCH);       /* Unit, now of two bytes */
    CHECK(altered(at + 13, 0x0D) == TP_MISMATCH);       /* Unit Exponent */
    CHECK(altered(at + 32, 0xE1) == TP_MISMATCH);       /* a usage range */
    CHECK(altered(at + 44, 0x06) == TP_MISMATCH);       /* main item flags */
    CHECK(altered(2, 0x03) == TP_MISMATCH || altered(3, 0x03) == TP_MISMATCH);
    CHECK(altered(map.len - 2, 0x03) == TP_MISMATCH);   /* the vendor collection's last flags */
    CHECK(tp_check(&in, out, map.len - 1, &map, &work) == TP_MISMATCH);
    end("altered fields do not parse back equal");

    /* The reset in front of the vendor collection. */
    begin();
    CHECK(BUILD(composite, 1) == TP_OK);
    at = map.len - sizeof(vendor) - 8;
    CHECK(altered(at + 3, 1) == TP_MISMATCH && altered(at + 7, 0x11) == TP_MISMATCH);
    end("state leaking into the vendor collection is found");

    /* A keyboard under the generated keyboard's id 2 differs by its bit positions alone. */
    begin();
    CHECK(out[generated_len + 27] == 0x85 && out[generated_len + 28] == 4);
    old = map.up[2];
    map.up[2] = 2;
    CHECK(altered(generated_len + 28, 2) == TP_MISMATCH);
    map.up[2] = old;
    end("a field at another bit position is found");

    /* Every bit of the passed part: an alteration may only pass when it is a rewrite with the
     * same meaning, and those are few: state no field uses before it is set again. */
    begin();
    for (at = generated_len; at < map.len; at++)
        for (i = 0; i < 8; i++)
            if (altered(at, (tw_u8)(out[at] ^ (1 << i))) == TP_OK) missed++;
    printf("     %lu of %lu single-bit alterations parse back equal\n", (unsigned long)missed,
           (unsigned long)(map.len - generated_len) * 8);
    CHECK(missed * 4 < (map.len - generated_len) * 8);
    end("single-bit alterations");
}

static void put(struct tp_queue *q, tw_u8 id, tw_u8 value, int want)
{
    tw_u8 report[8];
    memset(report, 0, sizeof(report));
    report[0] = id;
    report[1] = value;
    CHECK(tp_queue_put(q, &map, report, map.bytes[TP_INPUT][map.up[id]]) == want);
}

/* Every held id is released by one reset, whatever number tp_build admits. */
static void test_all_held(void)
{
    static tw_u8 data[TP_SLOTS * 2];
    struct tp_queue q;
    const tw_u8 *r;
    tw_u32 len;
    unsigned id, admitted = 0;
    begin();
    for (id = 1; id <= 60 && inputs(id) == TP_OK; id++) admitted = id;
    CHECK(admitted == TP_QLEN);
    if (admitted != TP_QLEN) return;
    CHECK(inputs(admitted + 1) == TP_IDS);
    CHECK(inputs(admitted) == TP_OK && tp_stride(&map) == 2);
    tp_queue_init(&q, data, 2);
    for (id = 2; id < 2 + admitted; id++) {
        put(&q, (tw_u8)id, 1, 0);
        tp_queue_pop(&q, &map);
    }
    CHECK(q.holding == admitted);
    for (id = 2; id < 2 + admitted; id++) put(&q, (tw_u8)id, 1, 0);
    tp_queue_reset(&q, &map);
    CHECK(q.count == admitted);
    while ((r = tp_queue_peek(&q, &len)) != NULL) {
        CHECK(len == 2 && !r[1]);
        tp_queue_pop(&q, &map);
    }
    CHECK(!q.holding);
    end("a reset releases every id that can be held");
}

/* Reports of a mouse: buttons, X, Y. */
static void move(struct tp_queue *q, int buttons, int x, int y)
{
    tw_u8 report[4];
    report[0] = 3;
    report[1] = (tw_u8)buttons;
    report[2] = (tw_u8)x;
    report[3] = (tw_u8)y;
    CHECK(tp_queue_put(q, &map, report, sizeof(report)) >= 0);
    CHECK(q->count - q->kept <= TP_QLEN);
}

/* Deliver everything: the motion in all, and the buttons last seen. */
static int drain(struct tp_queue *q, int *x, int *y)
{
    const tw_u8 *r;
    tw_u32 len;
    int buttons = -1;
    *x = *y = 0;
    while ((r = tp_queue_peek(q, &len)) != NULL) {
        if (r[0] == map.up[3]) {
            buttons = r[1];
            *x += (signed char)r[2];
            *y += (signed char)r[3];
        }
        tp_queue_pop(q, &map);
    }
    return buttons;
}

static void test_motion(void)
{
    static const tw_u8 mouse[] = { TOUCH, MOUSE(3), CONSUMER(4) };
    static tw_u8 data[TP_SLOTS * 4];
    struct tp_queue q;
    tw_u32 len;
    int i, x, y;
    begin();
    CHECK(BUILD(mouse, 0) == TP_OK);
    CHECK(map.rels == 2 && map.rel[0].off == 8 && map.rel[1].off == 16 && map.rel[0].size == 8 &&
          map.rel[0].lo == -127 && map.rel[0].hi == 127 && map.rel[0].id == map.up[3]);
    tp_queue_init(&q, data, tp_stride(&map));
    for (i = 0; i < 1000; i++) move(&q, 0, 1, i & 1 ? -3 : 1);
    CHECK(drain(&q, &x, &y) == 0);
    CHECK(x == 1000 && y == -1000);
    end("a full queue adds relative motion together");

    begin();
    for (i = 0; i < 101; i++) move(&q, i & 1, 5, -2);
    CHECK(drain(&q, &x, &y) == 0 && x == 505 && y == -202);
    /* A press among the motion stays while reports of the same buttons can be joined. */
    for (i = 0; i < 100; i++) move(&q, i >= 50 && i < 60, 1, 0);
    for (i = 0; q.count && !tp_queue_peek(&q, &len)[1]; i++) tp_queue_pop(&q, &map);
    CHECK(q.count != 0);
    drain(&q, &x, &y);
    end("motion is kept when the buttons change with every report");

    begin();
    for (i = 0; i < 40; i++) move(&q, i == 39, 127, -127);
    CHECK(q.count == TP_QLEN);
    CHECK(drain(&q, &x, &y) == 1 && x == TP_QLEN * 127 && y == -TP_QLEN * 127);
    /* Nothing is left over: not for the next report, and none is added. */
    CHECK(!q.count);
    move(&q, 0, 0, 0);
    CHECK(q.count == 1 && drain(&q, &x, &y) == 0 && !x && !y);
    end("a sum past the logical range is cut off at it, with nothing left over");

    /* Something else can make room: the consumer's older states, before any motion is cut. */
    begin();
    for (i = 0; i < 20; i++) {
        put(&q, 4, (tw_u8)(i + 1), q.count == TP_QLEN);
        move(&q, i & 1, 127, 0);
    }
    CHECK(drain(&q, &x, &y) == 1 && x == 20 * 127);
    end("older states give way before motion does");
}

/* A field from 0 to 255 whose maximum is the one byte FFh. */
static void test_unsigned(void)
{
    static const tw_u8 dial[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x09, 0xE0, 0x15, 0x00, 0x25, 0xFF,
        0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0xC0
    };
    static tw_u8 data[TP_SLOTS * 2];
    struct tp_queue q;
    const tw_u8 *r;
    tw_u32 len, total = 0;
    int i;
    begin();
    CHECK(BUILD(dial, 0) == TP_OK);
    CHECK(map.rels == 1 && map.rel[0].lo == 0 && map.rel[0].hi == 255);
    tp_queue_init(&q, data, tp_stride(&map));
    for (i = 0; i <= TP_QLEN; i++) put(&q, 3, 100, i == TP_QLEN);
    r = tp_queue_peek(&q, &len);
    CHECK(r && r[1] == 200);
    while ((r = tp_queue_peek(&q, &len)) != NULL) {
        total += r[1];
        tp_queue_pop(&q, &map);
    }
    CHECK(total == 100UL * (TP_QLEN + 1));
    end("an unsigned relative field adds up to its own maximum");
}

/* One 32-bit relative field from 0 to FFFFFFFFh. */
static void test_full_width(void)
{
    static const tw_u8 wide[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x09, 0xE0, 0x15, 0x00,
        0x27, 0xFF, 0xFF, 0xFF, 0xFF, 0x75, 0x20, 0x95, 0x01, 0x81, 0x06, 0xC0
    };
    static const struct { tw_u8 a, b, sum, low; } at[] = {
        { 0x40, 0x40, 0x80, 0x00 }, { 0x80, 0x10, 0x90, 0x00 }, { 0xC0, 0x80, 0xFF, 0xFF }
    };
    static tw_u8 data[TP_SLOTS * 5];
    struct tp_queue q;
    const tw_u8 *r;
    tw_u8 report[5];
    tw_u32 len;
    unsigned i, k;
    begin();
    CHECK(BUILD(wide, 0) == TP_OK);
    CHECK(map.rels == 1 && map.rel[0].lo == 0 && map.rel[0].hi == 0xFFFFFFFFUL);
    for (k = 0; k < sizeof(at) / sizeof(at[0]); k++) {
        tp_queue_init(&q, data, tp_stride(&map));
        memset(report, 0, sizeof(report));
        report[0] = 3;
        for (i = 0; i <= TP_QLEN; i++) {
            /* The later ones are at the top already, so only the first two can be joined whole. */
            memset(report + 1, i < 2 ? 0 : 0xFF, 4);
            if (i < 2) report[4] = i ? at[k].b : at[k].a;
            CHECK(tp_queue_put(&q, &map, report, 5) == (i == TP_QLEN));
        }
        r = tp_queue_peek(&q, &len);
        CHECK(r && len == 5 && r[4] == at[k].sum && r[1] == at[k].low && r[3] == at[k].low);
        for (i = 0; i < TP_QLEN; i++) tp_queue_pop(&q, &map);
        CHECK(!q.count);
    }
    end("a full-width unsigned field never turns negative");
}

/* The releases of a reset stay, whatever the device sends before they are read. */
static void test_releases_kept(void)
{
    static tw_u8 data[TP_SLOTS * 2];
    struct tp_queue q;
    const tw_u8 *r;
    tw_u32 len;
    unsigned id, i;
    begin();
    CHECK(inputs(TP_QLEN) == TP_OK);
    tp_queue_init(&q, data, 2);
    for (id = 2; id < 2 + TP_QLEN; id++) {
        put(&q, (tw_u8)id, 1, 0);
        tp_queue_pop(&q, &map);
    }
    tp_queue_reset(&q, &map);
    for (i = 0; i < 3 * TP_QLEN; i++) put(&q, (tw_u8)(2 + i % TP_QLEN), 1, i >= TP_QLEN);
    for (id = 2; id < 2 + TP_QLEN; id++) {
        r = tp_queue_peek(&q, &len);
        CHECK(r && r[0] == map.up[id] && !r[1]);
        tp_queue_pop(&q, &map);
    }
    CHECK(!q.holding && !q.kept && q.count == TP_QLEN);
    for (id = 2; id < 2 + TP_QLEN; id++) {
        r = tp_queue_peek(&q, &len);
        CHECK(r && r[0] == map.up[id] && r[1] == 1);
        tp_queue_pop(&q, &map);
    }
    end("a reset's releases are delivered before anything the device sends after it");
}

/* More relative fields than the map holds, beside a keyboard. */
static void test_many_relative(void)
{
    static const tw_u8 wheels[] = {
        TOUCH, 0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x02, KEYBOARD_BODY, MOUSE(3),
        0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x04, 0x09, 0xE0, 0x15, 0x81, 0x25, 0x7F,
        0x75, 0x08, 0x95, 0x1F, 0x81, 0x06, 0xC0
    };
    static tw_u8 data[TP_SLOTS * 32];
    struct tp_queue q;
    const tw_u8 *r;
    tw_u8 report[32];
    tw_u32 len;
    int i, x, y;
    begin();
    CHECK(BUILD(wheels, 0) == TP_OK);
    CHECK(map.bytes[TP_INPUT][map.up[2]] == 8 && map.release[map.up[2]]);
    CHECK(map.rels == 2 && map.unsummed[map.up[4]] && !map.unsummed[map.up[3]]);
    if (!map.len) return;
    tp_queue_init(&q, data, tp_stride(&map));
    memset(report, 0, sizeof(report));
    report[0] = 4;
    for (i = 0; i < 20; i++) {
        report[1] = (tw_u8)(i + 1);
        CHECK(tp_queue_put(&q, &map, report, 32) >= 0);
        move(&q, i & 1, 1, 0);
    }
    /* The mouse's motion is added up before a report of the other is dropped. */
    for (i = 0; (r = tp_queue_peek(&q, &len)) != NULL && r[0] == map.up[4] && r[1] == i + 1; i++) {
        tp_queue_pop(&q, &map);
        while ((r = tp_queue_peek(&q, &len)) != NULL && r[0] == map.up[3]) tp_queue_pop(&q, &map);
    }
    CHECK(i == 20 && !q.count);
    for (i = 0; i < 50; i++) {
        report[1] = (tw_u8)(i + 1);
        CHECK(tp_queue_put(&q, &map, report, 32) == (i >= TP_QLEN));
    }
    CHECK(q.count == TP_QLEN);
    while (q.count > 1) tp_queue_pop(&q, &map);
    r = tp_queue_peek(&q, &len);
    CHECK(r && r[1] == 50);
    drain(&q, &x, &y);
    end("too many relative fields leave the keyboard presented");
}

static void test_queue(void)
{
    static tw_u8 data[TP_SLOTS * 8];
    static const tw_u8 listed[] = {
        TOUCH, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x15, 0x00, 0x25, 0x01,
        0x09, 0xE9, 0x09, 0xEA, 0x75, 0x08, 0x95, 0x01, 0x81, 0x00, 0xC0
    };
    struct tp_queue q;
    const tw_u8 *r;
    tw_u8 bad[9];
    tw_u32 len;
    unsigned i;

    begin();
    CHECK(BUILD(composite, 1) == TP_OK);
    tp_queue_init(&q, data, tp_stride(&map));
    CHECK(!tp_queue_peek(&q, &len));
    put(&q, 2, 0x55, 0);
    put(&q, 3, 0x66, 0);
    r = tp_queue_peek(&q, &len);
    CHECK(r && len == 8 && r[0] == 4 && r[1] == 0x55);
    tp_queue_pop(&q, &map);
    r = tp_queue_peek(&q, &len);
    CHECK(r && len == 3 && r[0] == 5 && r[1] == 0x66);
    tp_queue_pop(&q, &map);
    CHECK(!tp_queue_peek(&q, &len));
    memset(bad, 0, sizeof(bad));
    bad[0] = 1;
    CHECK(tp_queue_put(&q, &map, bad, 6) == -1);        /* the touch screen's */
    bad[0] = 9;
    CHECK(tp_queue_put(&q, &map, bad, 6) == -1);        /* no input report */
    bad[0] = 2;
    CHECK(tp_queue_put(&q, &map, bad, 7) == -1 && tp_queue_put(&q, &map, bad, 9) == -1);
    CHECK(tp_queue_put(&q, &map, bad, 0) == -1 && !q.count);
    end("input reports take their presented id and keep their order");

    begin();
    tp_queue_init(&q, data, tp_stride(&map));
    put(&q, 3, 0, 0);                                   /* the consumer's only report: a release */
    for (i = 1; i < TP_QLEN; i++) put(&q, 2, (tw_u8)i, 0);
    put(&q, 2, 0, 1);
    put(&q, 2, 0x77, 1);
    CHECK(q.count == TP_QLEN);
    r = tp_queue_peek(&q, &len);
    CHECK(r && r[0] == 5);
    tp_queue_pop(&q, &map);
    for (i = 3; i < TP_QLEN; i++) {
        r = tp_queue_peek(&q, &len);
        CHECK(r && r[0] == 4 && r[1] == i);
        tp_queue_pop(&q, &map);
    }
    r = tp_queue_peek(&q, &len);
    CHECK(r && r[1] == 0);
    tp_queue_pop(&q, &map);
    r = tp_queue_peek(&q, &len);
    CHECK(r && r[1] == 0x77);
    tp_queue_pop(&q, &map);
    CHECK(!q.count);
    end("a full queue keeps the last report of each id");

    begin();
    tp_queue_init(&q, data, tp_stride(&map));
    put(&q, 2, 4, 0);
    put(&q, 3, 5, 0);
    tp_queue_pop(&q, &map);                                   /* the key is delivered, the consumer not */
    tp_queue_reset(&q, &map);
    r = tp_queue_peek(&q, &len);
    CHECK(q.count == 1 && r && len == 8 && r[0] == 4 && !r[1] && !r[7]);
    tp_queue_reset(&q, &map);
    CHECK(q.count == 1);                                /* still owed until delivered */
    tp_queue_pop(&q, &map);
    tp_queue_reset(&q, &map);
    CHECK(!q.count);
    end("a reset ends a held key once and drops what was not delivered");

    begin();
    CHECK(BUILD(listed, 0) == TP_OK);
    CHECK(tp_stride(&map) == 2 && !map.release[4]);
    tp_queue_init(&q, data, tp_stride(&map));
    put(&q, 3, 1, 0);
    tp_queue_pop(&q, &map);
    tp_queue_reset(&q, &map);
    CHECK(!q.count);
    end("no all-zero report where zero names a control");
}

int main(void)
{
    int i, j;
    generated_len = TouchBuildDescriptor(generated, sizeof(generated));
    CHECK(generated_len != 0);
    for (i = 0; i < TP_RESULTS; i++)
        for (j = 0; j < i; j++) CHECK(strcmp(tp_reason(i), tp_reason(j)));
    test_composite();
    test_state();
    test_push();
    test_ids();
    test_room();
    test_mouse();
    test_vendor();
    test_malformed();
    test_check();
    test_queue();
    test_all_held();
    test_motion();
    test_unsigned();
    test_full_width();
    test_releases_kept();
    test_many_relative();
    printf("%d failures\n", failures);
    return failures != 0;
}
