/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "descbuild.h"

/* HID short items for the translate-mode contract in record 0002, 5.3. */
#define PAGE(p)         0x05, (p)
#define USAGE(u)        0x09, (u)
#define USAGE16(u)      0x0a, ((u) & 0xff), ((u) >> 8)
#define USAGE_RANGE(a,b) 0x19, (a), 0x29, (b)
#define RANGE(a,b)      0x15, (a), 0x25, (b)
#define FIELDS(w,n)     0x75, (w), 0x95, (n)
#define INPUT(f)        0x81, (f)
#define APPLICATION    0xa1, 0x01
#define PHYSICAL       0xa1, 0x00
#define END_COLLECTION 0xc0
#define REPORT_ID(n)   0x85, (n)

#define ARRAY          0x00
#define VARIABLE       0x02
#define PADDING        0x03
#define RELATIVE       0x06

#define POINTER(id) \
    PAGE(0x01), USAGE(0x02), APPLICATION, REPORT_ID(id), \
    USAGE(0x01), PHYSICAL, \
    PAGE(0x09), USAGE_RANGE(1, 3), RANGE(0, 1), \
    FIELDS(1, 3), INPUT(VARIABLE), FIELDS(1, 5), INPUT(PADDING), \
    PAGE(0x01), USAGE(0x30), USAGE(0x31)

#define KEYBOARD \
    PAGE(0x01), USAGE(0x06), APPLICATION, REPORT_ID(TOUCH_REPORT_KEYBOARD), \
    PAGE(0x07), USAGE_RANGE(0xe0, 0xe7), RANGE(0, 1), \
    FIELDS(1, 8), INPUT(VARIABLE), FIELDS(8, 1), INPUT(PADDING), \
    USAGE_RANGE(0, 0x65), RANGE(0, 0x65), FIELDS(8, 6), INPUT(ARRAY), \
    END_COLLECTION

static const tw_u8 descriptor[] = {
    POINTER(TOUCH_REPORT_ABSOLUTE),
        /* 0 to 32767 in two bytes: positive in signed readers, and Windows XP's
           mouse path scales a 0 to 65535 range twice over. */
        0x15, 0, 0x26, 0xff, 0x7f,
        /* Windows 98 MOUHID divides by the axes' physical span. */
        0x35, 0, 0x46, 0xff, 0x7f, FIELDS(16, 2), INPUT(VARIABLE), 0x45, 0,
        USAGE(0x38), RANGE(0x81, 127), FIELDS(8, 1), INPUT(RELATIVE),
        PAGE(0x0c), USAGE16(0x0238), INPUT(RELATIVE),
    END_COLLECTION, END_COLLECTION,

    KEYBOARD,

    POINTER(TOUCH_REPORT_RELATIVE),
        USAGE(0x38), RANGE(0x81, 127), FIELDS(8, 3), INPUT(RELATIVE),
        PAGE(0x0c), USAGE16(0x0238), FIELDS(8, 1), INPUT(RELATIVE),
    END_COLLECTION, END_COLLECTION
};

unsigned TouchBuildDescriptor(tw_u8 *buf, unsigned capacity)
{
    unsigned i;

    if (buf == NULL)
        return sizeof(descriptor);
    if (capacity < sizeof(descriptor))
        return 0;
    for (i = 0; i < sizeof(descriptor); i++)
        buf[i] = descriptor[i];
    return sizeof(descriptor);
}

int TouchUnclaimRelative(tw_u8 *buf, unsigned length)
{
    static const tw_u8 head[] = { PAGE(0x01), USAGE(0x02), APPLICATION, REPORT_ID(TOUCH_REPORT_RELATIVE) };
    unsigned i, k;

    for (i = 0; i + sizeof(head) <= length; i++) {
        for (k = 0; k < sizeof(head) && buf[i + k] == head[k]; k++) ;
        if (k == sizeof(head)) {
            buf[i + 3] = 0x00;          /* Generic Desktop, Undefined */
            return 1;
        }
    }
    return 0;
}

static tw_u8 take_signed_byte(tw_s16 *pending)
{
    tw_s16 value = *pending;

    if (value > 127)
        value = 127;
    if (value < -127)
        value = -127;
    *pending -= value;
    return (tw_u8)value;
}

unsigned TouchEncodePointer(struct tw_out *out, tw_u8 *buf)
{
    buf[1] = (tw_u8)(out->buttons & (TW_BTN_LEFT | TW_BTN_RIGHT | TW_BTN_MIDDLE));
    if (out->flags & TW_OUT_REL) {
        buf[0] = TOUCH_REPORT_RELATIVE;
        buf[2] = take_signed_byte(&out->dx);
        buf[3] = take_signed_byte(&out->dy);
        buf[4] = take_signed_byte(&out->wheel);
        buf[5] = take_signed_byte(&out->hwheel);
        return TOUCH_RELATIVE_BYTES;
    }
    buf[0] = TOUCH_REPORT_ABSOLUTE;
    /* the engine's 0 to 65535 is halved to the descriptor's 0 to 32767 */
    buf[2] = (tw_u8)(out->x >> 1);
    buf[3] = (tw_u8)(out->x >> 9);
    buf[4] = (tw_u8)(out->y >> 1);
    buf[5] = (tw_u8)(out->y >> 9);
    buf[6] = take_signed_byte(&out->wheel);
    buf[7] = take_signed_byte(&out->hwheel);
    return TOUCH_ABSOLUTE_BYTES;
}

/* Windows 98 and 98 SE read an absolute pointer report in their own way:
   MOUHID.VXD leaves its wheel out, so the wheel follows in relative reports
   without motion. On the first edition the absolute service of VMOUSE.VXD
   also takes bit 3 as the right button and bit 4 as the middle one, while
   MOUHID hands button 2 over as bit 4 and button 3 as bit 3: there the two
   buttons change places here. 98 SE's takes them right.
   VMOUSE has no horizontal wheel at all. The driver ends a wheel step with a
   report at rest, as VMOUSE repeats the last one with every absolute report. */
unsigned TouchEncodePointer98(struct tw_out *out, tw_u8 *buf, int first_edition)
{
    tw_s16 wheel = out->wheel;
    unsigned bytes;

    if (out->flags & TW_OUT_REL)
        return TouchEncodePointer(out, buf);
    out->wheel = out->hwheel = 0;
    bytes = TouchEncodePointer(out, buf);
    if (first_edition)
        buf[1] = (tw_u8)((buf[1] & TW_BTN_LEFT) | (buf[1] & TW_BTN_RIGHT ? TW_BTN_MIDDLE : 0) |
                         (buf[1] & TW_BTN_MIDDLE ? TW_BTN_RIGHT : 0));
    if (wheel) {
        out->flags = (tw_u8)((out->flags & ~TW_OUT_ABS) | TW_OUT_REL);
        out->dx = out->dy = 0;
        out->buttons = 0;
        out->wheel = wheel;
    }
    return bytes;
}

unsigned TouchEncodeKeyboard(const struct tw_out *out, tw_u8 *buf)
{
    unsigned i;

    buf[0] = TOUCH_REPORT_KEYBOARD;
    buf[1] = out->keys;
    buf[2] = 0;
    buf[3] = tw_key_usage(out->key);
    for (i = 4; i < TOUCH_KEYBOARD_BYTES; i++)
        buf[i] = 0;
    return TOUCH_KEYBOARD_BYTES;
}

static const tw_u8 keyboard_descriptor[] = { KEYBOARD };

unsigned TouchBuildKeyboardDescriptor(tw_u8 *buf, unsigned capacity)
{
    unsigned i;

    if (buf == NULL)
        return sizeof(keyboard_descriptor);
    if (capacity < sizeof(keyboard_descriptor))
        return 0;
    for (i = 0; i < sizeof(keyboard_descriptor); i++)
        buf[i] = keyboard_descriptor[i];
    return sizeof(keyboard_descriptor);
}
