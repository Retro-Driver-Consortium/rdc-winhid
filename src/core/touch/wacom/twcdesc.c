/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * twcdesc.c - see twcdesc.h. HID 1.11 section 6.2.2 and the digitizer usages (page 0Dh) of
 * the HID usage tables. X and Y are logical 0 to 32767; the tablet's size in units is not
 * known for every model, so no physical extent is given.
 */
#include "twcdesc.h"

struct out {
    tw_u8 *p;
    int n, max;
};

static void put(struct out *o, const tw_u8 *b, int len)
{
    int i;
    for (i = 0; i < len; i++, o->n++)
        if (o->p && o->n < o->max) o->p[o->n] = b[i];
}

#define PUT(o, a) put(o, a, (int)sizeof(a))

static const tw_u8 pen_head[] = {
    0x05, 0x0D, 0x09, 0x02, 0xA1, 0x01,             /* Digitizers, Pen, application */
    0x85, TWC_ID_PEN,
    0x09, 0x20, 0xA1, 0x00,                         /*   Stylus, physical */
    0x09, 0x42, 0x09, 0x44, 0x09, 0x45, 0x09, 0x3C, 0x09, 0x32,   /* tip, barrel, eraser, invert, in range */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x05, 0x81, 0x02,
    0x95, 0x03, 0x81, 0x03,                         /*     padding */
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x7F,         /* X, Y */
    0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0x05, 0x0D, 0x09, 0x30                          /*     Tip Pressure */
};

static const tw_u8 pen_tail[] = {
    0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0xC0, 0xC0,
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,             /* Generic Desktop, Mouse, application */
    0x85, TWC_ID_MOUSE,
    0x09, 0x01, 0xA1, 0x00,                         /*   Pointer, physical */
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x03, 0x81, 0x02,
    0x95, 0x05, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, /*     X, Y, Wheel, relative */
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
    0xC0, 0xC0
};

static const tw_u8 touch_head[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01,             /* Digitizers, Touch Screen, application */
    0x85, TWC_ID_TOUCH
};

static const tw_u8 finger[] = {
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,             /*   Finger, logical */
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, /*     Tip Switch, In Range */
    0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03,
    0x09, 0x51, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02,   /* Contact Id */
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0xFF, 0x7F,         /* X, Y */
    0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0xC0
};

int twc_desc(const struct twc_state *s, tw_u8 *buf, int max)
{
    struct out o;
    o.p = buf;
    o.n = 0;
    o.max = max;
    if (s->is_touch) {
        int i;
        tw_u8 tail[] = {
            0x05, 0x0D, 0x09, 0x54, 0x25, 0x7F,     /*   Contact Count */
            0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
            0x85, TWC_ID_MAXIMUM, 0x09, 0x55, 0x25, 0x00, 0xB1, 0x02,   /* Contact Count Maximum */
            0xC0
        };
        tail[17] = s->ncontacts;
        PUT(&o, touch_head);
        for (i = 0; i < s->ncontacts; i++) PUT(&o, finger);
        PUT(&o, tail);
    } else {
        tw_u8 range[3];
        range[0] = 0x26;                            /* Logical Maximum: the pressure's */
        range[1] = (tw_u8)s->pmax;
        range[2] = (tw_u8)(s->pmax >> 8);
        PUT(&o, pen_head);
        PUT(&o, range);
        PUT(&o, pen_tail);
    }
    return o.n <= max || !buf ? o.n : -1;
}

static void put16(tw_u8 *p, tw_u32 v)
{
    p[0] = (tw_u8)v;
    p[1] = (tw_u8)(v >> 8);
}

/* raw 0 to max as logical 0 to 32767; raw is 16 bits, so the product fits 32 */
static tw_u32 scale(tw_u32 v, tw_u32 max)
{
    if (!max) return 0;
    if (v > max) v = max;
    return v * 32767UL / max;
}

static int touch_report(const struct twc_state *s, const struct twc_contact *c, int n,
                        int up, tw_u8 *r)
{
    int i, len = 2 + 7 * s->ncontacts;
    for (i = 0; i < len; i++) r[i] = 0;
    r[0] = TWC_ID_TOUCH;
    if (n > s->ncontacts) n = s->ncontacts;
    for (i = 0; i < n; i++) {
        tw_u8 *p = r + 1 + 7 * i;
        p[0] = (tw_u8)(c[i].down && !up ? 3 : 0);
        put16(p + 1, c[i].id);
        put16(p + 3, scale(c[i].x, s->xmax));
        put16(p + 5, scale(c[i].y, s->ymax));
    }
    r[len - 1] = (tw_u8)n;
    return len;
}

static int pen_report(const struct twc_state *s, tw_u8 flags, tw_u32 x, tw_u32 y, tw_u32 press,
                      tw_u8 *r)
{
    r[0] = TWC_ID_PEN;
    r[1] = flags;
    put16(r + 2, scale(x, s->xmax));
    put16(r + 4, scale(y, s->ymax));
    put16(r + 6, press > s->pmax ? s->pmax : press);
    return TWC_PEN_BYTES;
}

int twc_report(const struct twc_state *s, int kind, const struct twc_out *o, int native,
               tw_u8 *report)
{
    tw_u8 flags = 0;
    if (kind == TWC_TOUCH) return touch_report(s, o->c, o->n, 0, report);
    if (o->barrel) flags |= 0x02;
    if (o->rubber) {
        if (o->tip) flags |= native ? 0x04 : 0x05;
        if (o->range) flags |= 0x08;
    } else if (o->tip)
        flags |= 0x01;
    if (o->range) flags |= 0x10;
    return pen_report(s, flags, o->x, o->y, o->tip ? o->press : 0, report);
}

static tw_u8 clamp8(int v)
{
    return (tw_u8)(v < -127 ? -127 : v > 127 ? 127 : v);
}

int twc_mouse_report(const struct tw_frame *f, tw_u8 *report)
{
    report[0] = TWC_ID_MOUSE;
    report[1] = (tw_u8)(f->buttons & 7);
    report[2] = clamp8(f->dx);
    report[3] = clamp8(f->dy);
    report[4] = clamp8(f->wheel);
    return TWC_MOUSE_BYTES;
}

int twc_release(const struct twc_state *s, tw_u8 *report)
{
    if (s->is_touch)
        return s->nlast ? touch_report(s, s->last, s->nlast, 1, report) : 0;
    return s->seen ? pen_report(s, 0, s->x, s->y, 0, report) : 0;
}
