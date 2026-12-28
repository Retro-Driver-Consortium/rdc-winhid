/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include "../../core/descbuild.h"
#include "../../../../include/touch.h"

struct field_run {
    int id, offset, width, count, flags;
    long min, max;
    unsigned nusage;
    unsigned long usage[3];
};

static const struct field_run expected[] = {
    {1,  0,  1, 3, 2,    0,     1, 2, {0x090001, 0x090003}},
    {1,  3,  1, 5, 3,    0,     1, 0, {0}},
    {1,  8, 16, 2, 2,    0, 32767, 2, {0x010030, 0x010031}},
    {1, 40,  8, 1, 6, -127,   127, 1, {0x010038}},
    {1, 48,  8, 1, 6, -127,   127, 1, {0x0c0238}},
    {2,  0,  1, 8, 2,    0,     1, 2, {0x0700e0, 0x0700e7}},
    {2,  8,  8, 1, 3,    0,     1, 0, {0}},
    {2, 16,  8, 6, 0,    0,   101, 2, {0x070000, 0x070065}},
    {3,  0,  1, 3, 2,    0,     1, 2, {0x090001, 0x090003}},
    {3,  3,  1, 5, 3,    0,     1, 0, {0}},
    {3,  8,  8, 3, 6, -127,   127, 3, {0x010030, 0x010031, 0x010038}},
    {3, 32,  8, 1, 6, -127,   127, 1, {0x0c0238}}
};

#define ABS_AXES 2
#define REL_AXES_WHEEL 10
#define REL_PAN 11
#define RUNS (sizeof(expected) / sizeof(expected[0]))

static struct field_run parsed[RUNS];
static struct {
    long min, max;
} physical[RUNS];
static int checks, failures;
#define CHECK(test) do { \
    checks++; \
    if (!(test)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #test); } \
} while (0)

static unsigned long little_endian(const tw_u8 *p, unsigned size)
{
    unsigned i;
    unsigned long value = 0;

    for (i = 0; i < size; i++)
        value |= (unsigned long)p[i] << (8 * i);
    return value;
}

static long signed_value(unsigned long value, unsigned bits)
{
    unsigned long sign = 1UL << (bits - 1);

    if (value & sign)
        return -1L - (long)((sign - 1) ^ (value & (sign - 1)));
    return (long)value;
}

static void signed_limits(void)
{
    static const tw_u8 minimum[] = {0, 0, 0, 0x80};
    static const tw_u8 maximum[] = {0xff, 0xff, 0xff, 0x7f};
    static const tw_u8 minus_one[] = {0xff, 0xff, 0xff, 0xff};

    CHECK(signed_value(little_endian(minimum, 4), 32) == -2147483647L - 1L);
    CHECK(signed_value(little_endian(maximum, 4), 32) == 2147483647L);
    CHECK(signed_value(little_endian(minus_one, 4), 32) == -1L);
}

/* Walk the short items used by the translated device. The core parser
 * does not expose the keyboard or Consumer page fields for inspection.
 */
static int parse(const tw_u8 *d, unsigned len)
{
    static const unsigned long app[] = {0, 0x010002, 0x010006, 0x010002};
    static const int payload[] = {0, 56, 64, 40};
    unsigned long page = 0, usage[8];
    unsigned i = 0, fields = 0, nusage = 0;
    int depth = 0, app_count = 0, id = 0, offset = 0, width = 0, count = 0;
    long min = 0, max = 0, physical_min = 0, physical_max = 0;

    while (i < len) {
        unsigned item = d[i++], size = item & 3;
        unsigned long v;

        if (size == 3)
            size = 4;
        if (size > len - i || (size == 0 && item != 0xc0))
            return 0;
        v = little_endian(d + i, size);
        i += size;
        switch (item & 0xfc) {
        case 0x04: page = v << 16; break;
        case 0x14: min = signed_value(v, size * 8); break;
        case 0x24: max = signed_value(v, size * 8); break;
        case 0x34: physical_min = signed_value(v, size * 8); break;
        case 0x44: physical_max = signed_value(v, size * 8); break;
        case 0x74: width = (int)v; break;
        case 0x94: count = (int)v; break;
        case 0x08:
        case 0x18:
        case 0x28:
            if (nusage == sizeof(usage) / sizeof(usage[0]))
                return 0;
            usage[nusage++] = page | v;
            break;
        case 0x84:
            if (depth != 1 || v != (unsigned long)app_count || id)
                return 0;
            id = (int)v;
            offset = 0;
            break;
        case 0xa0:
            if (depth == 0) {
                if (++app_count > 3 || v != 1 || nusage != 1 ||
                    usage[0] != app[app_count])
                    return 0;
            } else if (depth != 1 || !id || id == 2 || v != 0 ||
                       nusage != 1 || usage[0] != 0x010001) {
                return 0;
            }
            depth++;
            nusage = 0;
            break;
        case 0xc0:
            if (!depth)
                return 0;
            if (--depth == 0) {
                if (!id || offset != payload[id])
                    return 0;
                id = 0;
            }
            nusage = 0;
            break;
        case 0x80: {
            const struct field_run *e;
            struct field_run *p;
            unsigned u;

            if (!id || depth != (id == 2 ? 1 : 2) || fields == RUNS)
                return 0;
            e = &expected[fields];
            physical[fields].min = physical_min;
            physical[fields].max = physical_max;
            p = &parsed[fields++];
            p->id = id;
            p->offset = offset;
            p->width = width;
            p->count = count;
            p->flags = (int)v;
            p->min = min;
            p->max = max;
            CHECK(p->id == e->id && p->offset == e->offset);
            CHECK(p->width == e->width && p->count == e->count);
            CHECK(p->flags == e->flags);
            if (fields - 1 != ABS_AXES)
                CHECK(p->min == e->min && p->max == e->max);
            CHECK(nusage == e->nusage);
            for (u = 0; u < nusage && u < e->nusage; u++)
                CHECK(usage[u] == e->usage[u]);
            if (p->width != e->width || p->count != e->count || p->offset != e->offset)
                return 0;
            offset += width * count;
            nusage = 0;
            break;
        }
        default:
            return 0;
        }
    }
    return depth == 0 && app_count == 3 && fields == RUNS;
}

static int valid_absolute_axes(void)
{
    const struct field_run *axes = &parsed[ABS_AXES];

    /* X and Y share this logical range. */
    return axes->min == 0 && axes->max == 32767L;
}

/* twhid exposes logical limits only. Check the Physical globals in the
 * short-item walk, including fields that twhid does not expose.
 */
static int absolute_physical_range(void)
{
    return physical[ABS_AXES].min == 0 && physical[ABS_AXES].max == 32767L;
}

static int other_physical_ranges_unset(void)
{
    unsigned i;

    for (i = 0; i < RUNS; i++)
        if (i != ABS_AXES && (physical[i].min != 0 || physical[i].max != 0))
            return 0;
    return 1;
}

static void check_maximum_item(const tw_u8 *descriptor, unsigned len)
{
    unsigned i;

    /* The two-byte item 26 FF 7F is the axes' logical maximum, and no four-byte
       65535 item is left. */
    for (i = 0; i + 2 < len; i++)
        if (descriptor[i] == 0x26 && descriptor[i + 1] == 0xff && descriptor[i + 2] == 0x7f)
            break;
    CHECK(i + 2 < len);
    for (i = 0; i + 4 < len; i++)
        CHECK(!(descriptor[i] == 0x27 && descriptor[i + 1] == 0xff && descriptor[i + 2] == 0xff));
}

static void arrived_parser(const tw_u8 *descriptor, unsigned len)
{
    struct tw_hid hid;
    const struct tw_digi *mouse;
    int i;

    CHECK(tw_hid_parse(&hid, descriptor, len) == 2);
    i = tw_hid_find(&hid, TW_APP_MOUSE);
    CHECK(i >= 0 && hid.anyid);
    if (i < 0)
        return;

    mouse = &hid.d[i];
    CHECK(mouse->repid == TOUCH_REPORT_ABSOLUTE && !mouse->rel);
    CHECK(mouse->nslots == 1 && mouse->inbits == (TOUCH_ABSOLUTE_BYTES - 1) * 8);
    for (i = 0; i < 3; i++)
        CHECK(mouse->btn[i].off == i && mouse->btn[i].size == 1);
    CHECK(mouse->s[0].x.off == 8 && mouse->s[0].x.size == 16);
    CHECK(mouse->s[0].y.off == 24 && mouse->s[0].y.size == 16);
    CHECK(mouse->s[0].x.lmin == 0 && mouse->s[0].x.lmax == 32767L);
    CHECK(mouse->s[0].y.lmin == 0 && mouse->s[0].y.lmax == 32767L);
    CHECK(mouse->wheel.off == 40 && mouse->wheel.size == 8);
}

static long decode(const tw_u8 *report, unsigned run, int field)
{
    const struct field_run *f = &parsed[run];
    int offset = f->offset + f->width * field;
    unsigned long value = 0;
    int i;

    for (i = 0; i < f->width; i++, offset++) {
        if (report[1 + offset / 8] & (1u << (offset % 8)))
            value |= 1UL << i;
    }
    return f->min < 0 ? signed_value(value, f->width) : (long)value;
}

static void reports(void)
{
    static const tw_u8 usages[] = {0, 0x2b, 0x29, 0x50, 0x4f, 0x52, 0x51, 7, 0x3d};
    struct tw_out out = {0};
    tw_u8 report[TOUCH_KEYBOARD_BYTES + 1];
    unsigned key;
    int i;

    out.buttons = TW_BTN_LEFT | TW_BTN_MIDDLE | 0x80;
    out.flags = TW_OUT_ABS;
    out.x = 65535U;
    out.y = 0x80a5;
    out.wheel = -17;
    out.hwheel = 31;
    report[8] = 0xa5;
    CHECK(TouchEncodePointer(&out, report) == 8 && report[0] == 1);
    CHECK(decode(report, 0, 0) == 1 && decode(report, 0, 1) == 0 &&
          decode(report, 0, 2) == 1);
    for (i = 0; i < 5; i++)
        CHECK(decode(report, 1, i) == 0);
    CHECK(decode(report, 2, 0) == (out.x >> 1) && decode(report, 2, 1) == (out.y >> 1));
    CHECK(decode(report, 3, 0) == -17 && decode(report, 4, 0) == 31);
    CHECK(out.wheel == 0 && out.hwheel == 0);
    CHECK(report[8] == 0xa5);

    out.flags = 0;
    out.buttons = 0;
    out.x = 0;
    out.y = 65535U;
    out.wheel = 200;
    out.hwheel = -256;
    CHECK(TouchEncodePointer(&out, report) == 8 && report[0] == 1);
    CHECK(report[1] == 0 && decode(report, 2, 0) == 0 && decode(report, 2, 1) == 32767);
    CHECK(decode(report, 3, 0) == 127 && decode(report, 4, 0) == -127);
    CHECK(out.wheel == 73 && out.hwheel == -129);
    CHECK(TouchEncodePointer(&out, report) == 8 && report[0] == 1);
    CHECK(decode(report, 3, 0) == 73 && decode(report, 4, 0) == -127);
    CHECK(TouchEncodePointer(&out, report) == 8 && report[0] == 1);
    CHECK(decode(report, 3, 0) == 0 && decode(report, 4, 0) == -2);
    CHECK(report[1] == 0 && decode(report, 2, 0) == 0 && decode(report, 2, 1) == 32767);
    CHECK(out.wheel == 0 && out.hwheel == 0);

    out.flags = TW_OUT_REL;
    out.buttons = TW_BTN_RIGHT;
    out.dx = -37;
    out.dy = 65;
    out.wheel = -5;
    out.hwheel = 39;
    report[TOUCH_RELATIVE_BYTES] = 0xa5;
    CHECK(TouchEncodePointer(&out, report) == TOUCH_RELATIVE_BYTES && report[0] == 3);
    CHECK(decode(report, 8, 0) == 0 && decode(report, 8, 1) == 1 &&
          decode(report, 8, 2) == 0);
    for (i = 0; i < 5; i++)
        CHECK(decode(report, 9, i) == 0);
    CHECK(decode(report, REL_AXES_WHEEL, 0) == -37 && decode(report, REL_AXES_WHEEL, 1) == 65 &&
          decode(report, REL_AXES_WHEEL, 2) == -5);
    CHECK(decode(report, REL_PAN, 0) == 39);
    CHECK(out.dx == 0 && out.dy == 0 && out.wheel == 0 && out.hwheel == 0);
    CHECK(report[TOUCH_RELATIVE_BYTES] == 0xa5);

    /* Windows 98 first edition: right and middle change places in the
       absolute report, and the wheel follows in relative ones. */
    for (i = 0; i < 8; i++) {
        out.flags = TW_OUT_ABS;
        out.buttons = (tw_u8)i;
        out.x = 65535U;
        out.y = 0x80a5;
        out.wheel = (tw_s16)(i == 7 ? -200 : 0);
        out.hwheel = 0;
        CHECK(TouchEncodePointer98(&out, report, 1) == TOUCH_ABSOLUTE_BYTES && report[0] == 1);
        CHECK(decode(report, 0, 0) == (i & 1) && decode(report, 0, 1) == ((i >> 2) & 1) &&
              decode(report, 0, 2) == ((i >> 1) & 1));
        CHECK(decode(report, 2, 0) == 32767 && decode(report, 2, 1) == (0x80a5 >> 1));
        CHECK(decode(report, 3, 0) == 0 && decode(report, 4, 0) == 0);
        CHECK(out.flags == (i == 7 ? TW_OUT_REL : TW_OUT_ABS) && out.wheel == (i == 7 ? -200 : 0));
    }
    CHECK(TouchEncodePointer98(&out, report, 1) == TOUCH_RELATIVE_BYTES && report[0] == 3 && !report[1]);
    CHECK(decode(report, REL_AXES_WHEEL, 0) == 0 && decode(report, REL_AXES_WHEEL, 1) == 0 &&
          decode(report, REL_AXES_WHEEL, 2) == -127 && out.wheel == -73);
    CHECK(TouchEncodePointer98(&out, report, 1) == TOUCH_RELATIVE_BYTES &&
          decode(report, REL_AXES_WHEEL, 2) == -73 && out.wheel == 0);
    out.buttons = TW_BTN_RIGHT;
    CHECK(TouchEncodePointer98(&out, report, 1) == TOUCH_RELATIVE_BYTES &&
          decode(report, 8, 1) == 1 && decode(report, 8, 2) == 0);
    /* 98 SE: the buttons keep their places, the wheel follows as well. */
    out.flags = TW_OUT_ABS;
    out.wheel = 3;
    CHECK(TouchEncodePointer98(&out, report, 0) == TOUCH_ABSOLUTE_BYTES && decode(report, 0, 1) == 1 &&
          decode(report, 0, 2) == 0 && decode(report, 3, 0) == 0 && out.flags == TW_OUT_REL && out.wheel == 3);

    for (key = 0; key < sizeof(usages); key++) {
        out.keys = key ? TW_KEY_CTRL | TW_KEY_SHIFT | TW_KEY_ALT | TW_KEY_WIN : 0;
        out.key = (tw_u8)key;
        report[9] = 0xa5;
        CHECK(TouchEncodeKeyboard(&out, report) == 9 && report[0] == 2);
        for (i = 0; i < 8; i++)
            CHECK(decode(report, 5, i) == ((out.keys >> i) & 1));
        CHECK(decode(report, 6, 0) == 0);
        CHECK(decode(report, 7, 0) == usages[key]);
        for (i = 1; i < 6; i++)
            CHECK(decode(report, 7, i) == 0);
        CHECK(report[9] == 0xa5);
    }
}

static void relative_chunks(void)
{
    struct tw_out pending = {0};
    tw_u8 report[TOUCH_POINTER_BYTES + 1];
    long x = 0, y = 0, wheel = 0, pan = 0;
    unsigned n = 0;

    pending.flags = TW_OUT_REL;
    pending.buttons = TW_BTN_RIGHT;
    pending.dx = -32767 - 1;
    pending.dy = 32767;
    pending.wheel = -128;
    pending.hwheel = 255;
    report[TOUCH_RELATIVE_BYTES] = 0xa5;
    do {
        long dx, dy, w, h;

        CHECK(TouchEncodePointer(&pending, report) == TOUCH_RELATIVE_BYTES);
        CHECK(report[0] == TOUCH_REPORT_RELATIVE && report[1] == TW_BTN_RIGHT);
        dx = decode(report, REL_AXES_WHEEL, 0);
        dy = decode(report, REL_AXES_WHEEL, 1);
        w = decode(report, REL_AXES_WHEEL, 2);
        h = decode(report, REL_PAN, 0);
        CHECK(dx >= -127 && dx <= 0 && dy >= 0 && dy <= 127 &&
              w >= -127 && w <= 0 && h >= 0 && h <= 127);
        CHECK(report[TOUCH_RELATIVE_BYTES] == 0xa5);
        x += dx;
        y += dy;
        wheel += w;
        pan += h;
    } while (++n < 259 && (pending.dx || pending.dy || pending.wheel || pending.hwheel));
    CHECK(n == 259 && pending.dx == 0 && pending.dy == 0 &&
          pending.wheel == 0 && pending.hwheel == 0);
    CHECK(x == -32768L && y == 32767L && wheel == -128L && pan == 255L);

    /* Pan alone can require another report after all other fields are drained. */
    pending.hwheel = -128;
    CHECK(TouchEncodePointer(&pending, report) == TOUCH_RELATIVE_BYTES);
    CHECK(decode(report, REL_PAN, 0) == -127 && pending.hwheel == -1);
    CHECK(TouchEncodePointer(&pending, report) == TOUCH_RELATIVE_BYTES);
    CHECK(decode(report, REL_PAN, 0) == -1 && pending.hwheel == 0);
}

static void save_buttons(void *ctx, const TOUCH_OUTPUT *out)
{
    *(tw_u8 *)ctx = out->buttons;
}

static void contact_interface(void)
{
    TOUCH_STATE state;
    TOUCH_FRAME frame = {0};
    TOUCH_OUT callback = save_buttons;
    tw_u8 buttons = 0;

    TouchInit(&state, NULL, callback, NULL, &buttons);
    frame.app = TW_APP_TOUCHSCREEN;
    frame.n = 1;
    frame.c[0].flags = TW_CF_TIP;
    TouchFrame(&state, &frame, 0);
    frame.n = 0;
    TouchFrame(&state, &frame, 10);
    CHECK(buttons == TW_BTN_LEFT && tw_engine_busy(&state));
    TouchTick(&state, 20);
    TouchTick(&state, 30);
    CHECK(buttons == TW_BTN_LEFT && tw_engine_busy(&state));
    TouchTick(&state, 40);
    CHECK(buttons == 0 && !tw_engine_busy(&state));
}

int main(void)
{
    tw_u8 descriptor[256];
    unsigned i, len = TouchBuildDescriptor(NULL, 0);
    int valid;

    CHECK(len > 0 && len < sizeof(descriptor));
    if (len == 0 || len >= sizeof(descriptor))
        return 1;
    for (i = 0; i < sizeof(descriptor); i++)
        descriptor[i] = 0xa5;
    CHECK(TouchBuildDescriptor(descriptor, len - 1) == 0);
    for (i = 0; i < sizeof(descriptor) && descriptor[i] == 0xa5; i++)
        ;
    CHECK(i == sizeof(descriptor));
    CHECK(TouchBuildDescriptor(descriptor, len) == len && descriptor[len] == 0xa5);
    valid = parse(descriptor, len);
    CHECK(valid);
    CHECK(valid && valid_absolute_axes());
    signed_limits();
    if (valid) {
        arrived_parser(descriptor, len);
        CHECK(absolute_physical_range());
        CHECK(other_physical_ranges_unset());
        if (!failures) {
            reports();
            relative_chunks();
            check_maximum_item(descriptor, len);
        }
    }
    contact_interface();
    printf("descriptor and contact interface: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
