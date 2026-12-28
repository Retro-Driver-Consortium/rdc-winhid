/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tatest.c - host tests of the Apple USB trackpad decoders and mode switches (record 0032,
 * section 11.1). The packets are built here from the formats of Linux v6.12
 * drivers/input/mouse/bcm5974.c (struct tp_finger, the TYPE1 to TYPE4 layouts,
 * report_bt_state) and drivers/hid/hid-magicmouse.c (the Magic Trackpad 2 USB report of
 * magicmouse_raw_event and magicmouse_emit_touch); no Linux code is copied. The mode switch
 * requests are compared byte for byte.
 */
#include <stdio.h>
#include <string.h>

#include "../tapple.h"

static int failures;

static void check(const char *name, int ok)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) failures++;
}

/* ---- bcm5974 packets ---- */

struct finger {
    int origin, x, y, tool_major, tool_minor, orientation, touch_major, touch_minor;
};

static void put16(unsigned char *p, int v)
{
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
}

/* The TYPE1 to TYPE4 layouts as the HEADER_, BUTTON_, FSIZE_ and DELTA_ macros of
   bcm5974.c give them, kept apart from the decoder's table so that a fault there shows. */
static const struct layout {
    int header, button, fsize, delta;
} layouts[4] = { { 26, 0, 28, 0 }, { 30, 15, 28, 0 }, { 38, 23, 28, 0 }, { 46, 31, 30, 2 } };

/* a trackpad packet of family c with n fingers; button: the integrated button byte */
static unsigned long bcm_packet(const struct ta_bcm_config *c, unsigned char *buf,
                                const struct finger *f, int n, int button)
{
    const struct layout *l = &layouts[c->tp_type & 3];
    unsigned long len = l->header + (unsigned long)n * l->fsize;
    int i;
    memset(buf, 0, len);
    if (c->caps & TA_HAS_INTEGRATED_BUTTON) buf[l->button] = (unsigned char)button;
    for (i = 0; i < n; i++) {
        unsigned char *p = buf + l->header + l->delta + i * l->fsize;
        put16(p + 0, f[i].origin);
        put16(p + 2, f[i].x);
        put16(p + 4, f[i].y);
        put16(p + 10, f[i].tool_major);
        put16(p + 12, f[i].tool_minor);
        put16(p + 14, f[i].orientation);
        put16(p + 16, f[i].touch_major);
        put16(p + 18, f[i].touch_minor);
        put16(p + 24, 0x5a5a);          /* pressure: Linux does not report it */
        put16(p + 26, 0x1234);          /* multi */
    }
    return len;
}

static const struct finger F1 = { 1, -100, 200, 600, 500, 16000, 50, 40 };
static const struct finger F2 = { 1, 3000, -150, 700, 600, 16384, 60, 45 };
static const struct finger F3 = { 1, -4000, 5000, 800, 700, 100, 70, 50 };

static int contact_is(const struct ta_bcm_config *c, const struct ta_frame *fr, int i,
                      const struct finger *f)
{
    return fr->t[i].x == f->x && fr->t[i].y == (long)c->y.min + c->y.max - f->y &&
           fr->s[i].touch_major == f->touch_major * 2 &&
           fr->s[i].touch_minor == f->touch_minor * 2 &&
           fr->s[i].width_major == f->tool_major * 2 &&
           fr->s[i].width_minor == f->tool_minor * 2 &&
           fr->s[i].orientation == 16384 - f->orientation &&
           fr->s[i].pressure == 0;
}

static const struct ta_bcm_config *family(const char *name)
{
    char d[32];
    sprintf(d, "bcm5974-%s", name);
    return ta_bcm_find(d, 0);
}

static void test_table(void)
{
    int n, i, ok = 1;
    const struct ta_bcm_config *t = ta_bcm_configs(&n);
    static const unsigned short ids[] = {
        0x0223, 0x0224, 0x0225, 0x0230, 0x0231, 0x0232, 0x0236, 0x0237, 0x0238,
        0x023f, 0x0240, 0x0241, 0x0242, 0x0243, 0x0244, 0x0245, 0x0246, 0x0247,
        0x0249, 0x024a, 0x024b, 0x024c, 0x024d, 0x024e, 0x0252, 0x0253, 0x0254,
        0x0262, 0x0263, 0x0264, 0x0259, 0x025a, 0x025b, 0x0290, 0x0291, 0x0292,
        0x0272, 0x0273, 0x0274 };
    const struct ta_bcm_config *c;

    check("table has 13 families", n == 13);
    for (i = 0; i < (int)(sizeof(ids) / sizeof(ids[0])); i++) {
        c = ta_bcm_config_of(ids[i]);
        if (!c || (c->ansi != ids[i] && c->iso != ids[i] && c->jis != ids[i])) ok = 0;
    }
    check("table every bcm5974_table id has its family", ok);
    check("table unknown id has none", !ta_bcm_config_of(0x0265) && !ta_bcm_config_of(0x027a));

    c = ta_bcm_config_of(0x0224);
    check("table wellspring type1", c && c == t && c->tp_type == TA_TYPE1 && c->caps == 0 &&
          c->bt_ep == 0x84 && c->bt_datalen == 4 && c->tp_ep == 0x81 && c->tp_header == 26 &&
          c->tp_fsize == 28 && c->tp_delta == 0 && c->tp_datalen == 474 &&
          c->x.min == -4824 && c->x.max == 5342 && c->y.min == -172 && c->y.max == 5820 &&
          c->p.max == 256 && c->w.max == 2048 && c->o.min == -16384 && c->o.max == 16384);
    c = ta_bcm_config_of(0x0230);
    check("table wellspring2 ranges", c && c->tp_type == TA_TYPE1 && c->x.max == 4824 &&
          c->y.max == 4290);
    c = ta_bcm_config_of(0x0237);
    check("table wellspring3 type2", c && c->tp_type == TA_TYPE2 &&
          c->caps == TA_HAS_INTEGRATED_BUTTON && c->tp_header == 30 && c->tp_button == 15 &&
          c->tp_datalen == 478 && c->tp_ep == 0x81 && c->x.min == -4460 && c->y.max == 6700 &&
          c->p.max == 300);
    c = ta_bcm_config_of(0x0292);
    check("table wellspring8 type3", c && c->tp_type == TA_TYPE3 && c->bt_ep == 0 &&
          c->tp_ep == 0x83 && c->tp_header == 38 && c->tp_button == 23 && c->tp_datalen == 486);
    c = ta_bcm_config_of(0x0272);
    check("table wellspring9 type4", c && c->tp_type == TA_TYPE4 && c->tp_ep == 0x83 &&
          c->tp_header == 46 && c->tp_button == 31 && c->tp_fsize == 30 && c->tp_delta == 2 &&
          c->tp_datalen == 526 && c->um_size == 2 && c->um_req_val == 0x302 &&
          c->um_req_idx == 2 && c->um_switch_idx == 1 && c->um_switch_on == 1 &&
          c->um_switch_off == 0 && c->x.min == -4828 && c->x.max == 5345 &&
          c->y.min == -203 && c->y.max == 6803);
    ok = 1;
    for (i = 0; i < n; i++)
        if (t[i].tp_type != TA_TYPE4 && (t[i].um_size != 8 || t[i].um_req_val != 0x300 ||
            t[i].um_req_idx != 0 || t[i].um_switch_idx != 0 || t[i].um_switch_on != 1 ||
            t[i].um_switch_off != 8))
            ok = 0;
    check("table usbmsg type1 to type3", ok);
    c = ta_bcm_config_of(0x0259);
    check("table wellspring7a", c && !strcmp(c->name, "wellspring7a") && c->x.min == -4750);

    check("find by product id", ta_bcm_find("bcm5974", 0x0236) == ta_bcm_config_of(0x0236));
    check("find by family name", family("wellspring9") == ta_bcm_config_of(0x0273) &&
          family("wellspring4a") == ta_bcm_config_of(0x0243));
    check("find refuses unknown names", !family("wellspring10") && !family("") &&
          !ta_bcm_find("bcm5974x", 0x0236) && !ta_bcm_find("magictrackpad2", 0x0236) &&
          !ta_bcm_find("bcm5974", 0x0265) && !ta_bcm_find(NULL, 0x0236));
    check("interface class 3 protocol 2", ta_match_interface(3, 2) && !ta_match_interface(3, 1) &&
          !ta_match_interface(0xff, 2) && !ta_match_interface(3, 0));
}

static void test_raw2int(void)
{
    static const unsigned char a[2] = { 0xff, 0xff }, b[2] = { 0x00, 0x80 },
                               c[2] = { 0xff, 0x7f }, d[2] = { 0x34, 0x12 };
    check("raw2int", ta_raw2int(a) == -1 && ta_raw2int(b) == -32768L &&
          ta_raw2int(c) == 32767 && ta_raw2int(d) == 0x1234);
}

static void test_layout(const char *name, const char *label)
{
    const struct ta_bcm_config *c = family(name);
    struct ta_state s;
    struct ta_frame fr;
    struct finger f[TA_BCM_MAX_FINGERS];
    unsigned char buf[600];
    char what[80];
    unsigned long len;
    int r, i;

    if (!c) {
        sprintf(what, "bcm %s family", label);
        check(what, 0);
        return;
    }
    ta_bcm_reset(&s, c);

    f[0] = F1;
    len = bcm_packet(c, buf, f, 1, 0);
    r = ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    sprintf(what, "bcm %s one finger", label);
    check(what, r == 1 && fr.n == 1 && contact_is(c, &fr, 0, &F1) && fr.buttons == 0);

    f[1] = F2;
    len = bcm_packet(c, buf, f, 2, 0);
    r = ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    sprintf(what, "bcm %s two fingers", label);
    check(what, r == 1 && fr.n == 2 && contact_is(c, &fr, 0, &F1) && contact_is(c, &fr, 1, &F2) &&
          fr.t[0].id != fr.t[1].id);

    f[2] = F3;
    len = bcm_packet(c, buf, f, 3, 1);
    r = ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    sprintf(what, "bcm %s three fingers", label);
    check(what, r == 1 && fr.n == 3 && contact_is(c, &fr, 2, &F3) &&
          fr.t[2].id != fr.t[0].id && fr.t[2].id != fr.t[1].id);
    sprintf(what, "bcm %s button", label);
    check(what, fr.buttons == (c->caps & TA_HAS_INTEGRATED_BUTTON ? 1 : 0));

    /* a finger whose touch_major is 0 is skipped */
    f[1].touch_major = 0;
    len = bcm_packet(c, buf, f, 3, 0);
    r = ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    sprintf(what, "bcm %s skips touch_major 0", label);
    check(what, r == 1 && fr.n == 2 && contact_is(c, &fr, 0, &F1) && contact_is(c, &fr, 1, &F3));

    /* lift: the header alone */
    len = bcm_packet(c, buf, f, 0, 0);
    r = ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    sprintf(what, "bcm %s lift", label);
    check(what, r == 1 && fr.n == 0 && fr.pressure == 0 && fr.width == 0);

    /* malformed and truncated reads */
    f[1] = F2;
    len = bcm_packet(c, buf, f, 2, 0);
    s.dropped = 0;
    i = ta_bcm_input(&s, c->tp_ep, buf, c->tp_header - 1, &fr) +
        ta_bcm_input(&s, c->tp_ep, buf, len - 1, &fr) +
        ta_bcm_input(&s, c->tp_ep, buf, c->tp_header + 5, &fr) +
        ta_bcm_input(&s, c->tp_ep, buf, (unsigned long)c->tp_datalen + c->tp_fsize, &fr) +
        ta_bcm_input(&s, (unsigned char)(c->tp_ep + 1), buf, len, &fr) +
        ta_bcm_input(&s, c->tp_ep, NULL, len, &fr);
    sprintf(what, "bcm %s malformed reads dropped", label);
    check(what, i == 0 && s.dropped == 6);

    /* the 2-byte control response */
    s.ignored = 0;
    r = ta_bcm_input(&s, c->tp_ep, buf, 2, &fr);
    sprintf(what, "bcm %s control response ignored", label);
    check(what, r == 0 && s.ignored == 1);

    /* all sixteen finger blocks, eleven of them touching: ten contacts, one lost */
    for (i = 0; i < TA_BCM_MAX_FINGERS; i++) {
        f[i] = F1;
        f[i].x = -4000 + i * 500;
        f[i].touch_major = i < 11 ? 30 : 0;
    }
    len = bcm_packet(c, buf, f, TA_BCM_MAX_FINGERS, 0);
    s.lost = 0;
    r = ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    sprintf(what, "bcm %s full packet", label);
    check(what, len == c->tp_datalen && r == 1 && fr.n == TA_MAX_CONTACTS && s.lost == 1 &&
          fr.t[9].x == -4000 + 9 * 500);
}

static void test_type1_button(void)
{
    const struct ta_bcm_config *c = family("wellspring");
    struct ta_state s;
    struct ta_frame fr;
    struct finger f[1];
    unsigned char buf[600], bt[5] = { 0x01, 0x01, 0x00, 0x00, 0x00 };
    unsigned long len;
    int r;

    ta_bcm_reset(&s, c);
    f[0] = F1;
    len = bcm_packet(c, buf, f, 1, 0);
    r = ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    r += ta_bcm_input(&s, c->bt_ep, bt, 4, &fr);
    check("bcm type1 button endpoint", r == 2 && fr.buttons == 1 && fr.n == 1 &&
          contact_is(c, &fr, 0, &F1));
    r = ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("bcm type1 button held on trackpad packets", r == 1 && fr.buttons == 1);
    bt[1] = 0;
    r = ta_bcm_input(&s, c->bt_ep, bt, 4, &fr);
    check("bcm type1 button release", r == 1 && fr.buttons == 0 && fr.n == 1);
    s.dropped = 0;
    r = ta_bcm_input(&s, c->bt_ep, bt, 3, &fr) + ta_bcm_input(&s, c->bt_ep, bt, 5, &fr);
    check("bcm type1 button wrong length dropped", r == 0 && s.dropped == 2);

    /* a later type does not read the button endpoint */
    c = family("wellspring3");
    ta_bcm_reset(&s, c);
    bt[1] = 1;
    r = ta_bcm_input(&s, 0x84, bt, 4, &fr);
    check("bcm type2 has no button endpoint", r == 0 && s.dropped == 1);
}

static void test_synaptics(void)
{
    const struct ta_bcm_config *c = family("wellspring3");
    struct ta_state s;
    struct ta_frame fr;
    struct finger f[2];
    unsigned char buf[600];
    unsigned long len;

    ta_bcm_reset(&s, c);
    f[0] = F1;
    f[0].touch_major = 150;
    f[0].tool_major = 1024;
    f[1] = F2;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("bcm synaptics pressure and width", fr.pressure == 128 && fr.width == 8);
    f[0].touch_major = 600;
    f[0].tool_major = 5000;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("bcm synaptics clamped", fr.pressure == 255 && fr.width == 15);
    f[0].origin = 0;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("bcm synaptics origin 0", fr.pressure == 0 && fr.width == 0 && fr.n == 2);
}

static void test_tracking(void)
{
    const struct ta_bcm_config *c = family("wellspring5");
    struct ta_state s;
    struct ta_frame fr;
    struct finger f[4];
    unsigned char buf[600];
    unsigned long len, a, b, d, e;
    int ok;

    ta_bcm_reset(&s, c);
    f[0] = F1;
    f[0].x = 0;
    f[0].y = 1000;
    len = bcm_packet(c, buf, f, 1, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    a = fr.t[0].id;

    /* a second finger arrives ahead of the first in the packet */
    f[1] = f[0];
    f[1].x = 10;
    f[1].y = 1010;
    f[0].x = 3000;
    f[0].y = 4000;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    ok = fr.n == 2 && fr.t[1].id == a && fr.t[0].id != a;
    b = fr.t[0].id;
    check("track a second finger arrives", ok);

    /* both move; the order in the packet changes */
    f[2] = f[0];
    f[0] = f[1];
    f[0].x = 60;
    f[1] = f[2];
    f[1].x = 2900;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track moving fingers keep their ids", fr.n == 2 && fr.t[0].id == a && fr.t[1].id == b);

    /* the first lifts and another arrives where it was in the same frame */
    f[0].x = 70;
    f[0].y = 3000;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track no distance limit, nearest pairs first", fr.n == 2 && fr.t[1].id == b && fr.t[0].id == a);

    f[0] = f[1];
    len = bcm_packet(c, buf, f, 1, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track a finger leaves", fr.n == 1 && fr.t[0].id == b);

    len = bcm_packet(c, buf, f, 0, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    f[0].x = 2900;
    len = bcm_packet(c, buf, f, 1, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    d = fr.t[0].id;
    check("track a new touch gets a new id", fr.n == 1 && d != a && d != b);

    /* two fingers 100 apart both move 60 the same way: a pair-by-pair nearest match would
       pair 60 with 100 first and then 160 with 0, trading the identifiers */
    ta_bcm_reset(&s, c);
    f[0] = F1;
    f[0].y = 2000;
    f[1] = f[0];
    f[0].x = 0;
    f[1].x = 100;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    a = fr.t[0].id;
    b = fr.t[1].id;
    f[0].x = 60;
    f[1].x = 160;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track two fingers moving together keep their ids", fr.n == 2 && a != b &&
          fr.t[0].id == a && fr.t[1].id == b);
    /* back at 0 and 100, then both move 120 together: the sums of the axis distances tie
       (240 kept, 240 swapped); the identifiers stay */
    f[0].x = 0;
    f[1].x = 100;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    f[0].x = 120;
    f[1].x = 220;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track parallel motion at an axis-sum tie keeps ids", fr.n == 2 &&
          fr.t[0].id == a && fr.t[1].id == b);
    /* and back, listed in the other order */
    f[2] = f[0];
    f[0] = f[1];
    f[1] = f[2];
    f[0].x = 100;
    f[1].x = 0;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track parallel motion back, reordered", fr.n == 2 &&
          fr.t[0].id == b && fr.t[1].id == a);
    /* back to 60 and 160 for the cases below: 60 nearest the old 0 (a), 160 the old 100 */
    f[0].x = 60;
    f[1].x = 160;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track parallel motion, again in order", fr.n == 2 && fr.t[0].id == a &&
          fr.t[1].id == b);

    /* three fingers move right together, listed in another order; one more arrives */
    f[2] = f[0];
    f[2].x = 300;
    len = bcm_packet(c, buf, f, 3, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    d = fr.t[2].id;
    f[3] = f[2];
    f[3].x = 340;
    f[2] = f[0];
    f[2].x = 100;
    f[0] = f[1];
    f[0].x = 200;
    f[1] = f[3];
    len = bcm_packet(c, buf, f, 3, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    ok = fr.n == 3 && fr.t[2].id == a && fr.t[0].id == b && fr.t[1].id == d;
    f[3] = f[0];
    f[3].x = 2000;
    len = bcm_packet(c, buf, f, 4, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track a whole frame reordered, then an arrival", ok && fr.n == 4 &&
          fr.t[2].id == a && fr.t[0].id == b && fr.t[1].id == d &&
          fr.t[3].id != a && fr.t[3].id != b && fr.t[3].id != d);

    /* fewer contacts than before: the two that stay keep theirs */
    f[0] = f[2];
    f[1] = f[3];
    len = bcm_packet(c, buf, f, 2, 0);
    e = fr.t[3].id;
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track fingers leaving a whole frame", fr.n == 2 && fr.t[0].id == a && fr.t[1].id == e);

    /* a long parallel move across the pad: -1000 and 0 to 3000 and 4000 (kept 32000000,
       swapped 34000000); with the axes clamped to 4095 the swap would cost less */
    ta_bcm_reset(&s, c);
    f[0] = F1;
    f[0].y = 2000;
    f[1] = f[0];
    f[0].x = -1000;
    f[1].x = 0;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    a = fr.t[0].id;
    b = fr.t[1].id;
    f[0].x = 3000;
    f[1].x = 4000;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track a long parallel move keeps ids", fr.n == 2 && fr.t[0].id == a &&
          fr.t[1].id == b);
    /* the corners of the range, diagonally, both ways round */
    f[0].x = c->x.min;
    f[0].y = c->y.min;
    f[1].x = c->x.max;
    f[1].y = c->y.max;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    a = fr.t[0].id;
    b = fr.t[1].id;
    f[2] = f[0];
    f[0] = f[1];
    f[1] = f[2];
    f[0].x -= 10;
    f[1].x += 10;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track opposite corners keep ids", fr.n == 2 && fr.t[0].id == b && fr.t[1].id == a);
    /* contacts past the range are held to it: no overflow, the identifiers stay */
    f[0].x = 30000;
    f[1].x = -30000;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track contacts past the range", fr.n == 2 && fr.t[0].id == b && fr.t[1].id == a &&
          fr.t[0].x == 30000);

    /* two still contacts beyond the same limit (x.max 5050), then listed the other way:
       their distinct positions keep their identifiers */
    ta_bcm_reset(&s, c);
    f[0] = F1;
    f[0].y = 2000;
    f[1] = f[0];
    f[0].x = 5200;
    f[1].x = 5300;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    a = fr.t[0].id;
    b = fr.t[1].id;
    f[0].x = 5300;
    f[1].x = 5200;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track still contacts beyond one limit keep ids", fr.n == 2 && fr.t[0].id == b &&
          fr.t[1].id == a);
    /* the extremes of raw2int on both axes: exact costs past 2^32 */
    f[0].x = -32768;
    f[0].y = -32768;
    f[1].x = 32767;
    f[1].y = 32767;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    a = fr.t[0].id;
    b = fr.t[1].id;
    f[2] = f[0];
    f[0] = f[1];
    f[1] = f[2];
    f[0].x -= 1;
    f[1].x += 1;
    len = bcm_packet(c, buf, f, 2, 0);
    ta_bcm_input(&s, c->tp_ep, buf, len, &fr);
    check("track the raw2int extremes keep ids", fr.n == 2 && fr.t[0].id == b && fr.t[1].id == a);
}

/* ---- Magic Trackpad 2 reports ---- */

struct point {
    int id, x, y, major, minor, size, pressure, orient, state;
};

/* the inverse of the magicmouse_emit_touch formulas: x 13-bit, y negated 13-bit */
static void mt2_block(unsigned char *t, const struct point *p)
{
    int x = p->x & 0x1fff, y = (-p->y) & 0x1fff;
    t[0] = (unsigned char)(x & 0xff);
    t[1] = (unsigned char)(((x >> 8) & 0x1f) | ((y & 7) << 5));
    t[2] = (unsigned char)((y >> 3) & 0xff);
    t[3] = (unsigned char)(((y >> 11) & 3) | p->state);
    t[4] = (unsigned char)p->major;
    t[5] = (unsigned char)p->minor;
    t[6] = (unsigned char)p->size;
    t[7] = (unsigned char)p->pressure;
    t[8] = (unsigned char)((p->id & 0xf) | ((p->orient & 7) << 5));
}

static unsigned long mt2_report(unsigned char *buf, const struct point *p, int n, int clicks)
{
    int i;
    memset(buf, 0, 12);
    buf[0] = 0x02;
    buf[1] = (unsigned char)clicks;
    for (i = 0; i < n; i++) mt2_block(buf + 12 + i * 9, &p[i]);
    return 12 + (unsigned long)n * 9;
}

static int point_is(const struct ta_frame *fr, int i, const struct point *p)
{
    return fr->t[i].id == (unsigned long)p->id && fr->t[i].x == p->x && fr->t[i].y == p->y &&
           fr->s[i].touch_major == p->major * 4 && fr->s[i].touch_minor == p->minor * 4 &&
           fr->s[i].pressure == p->pressure && fr->s[i].orientation == -(p->orient - 4) &&
           fr->s[i].width_major == 0;
}

static const struct point P1 = { 3, -3678, -2478, 40, 30, 20, 100, 4, 0x80 };
static const struct point P2 = { 7, 3934, 2587, 50, 35, 25, 253, 7, 0x80 };
static const struct point P3 = { 12, 0, 0, 60, 40, 30, 0, 0, 0x80 };

static void test_mt2(void)
{
    struct ta_state s;
    struct ta_frame fr[3];
    struct point p[16];
    unsigned char buf[400];
    /* one block by hand: x = 1234h as signed 13 bits = -3532; y = -(ABh << 4) = -2736;
       id 5; orientation (3 - 4) reported as 1; down (81h & C0h = 80h) */
    static const unsigned char fixed[21] = {
        0x02, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x34, 0x12, 0x56, 0x81, 0x20, 0x10, 0x30, 0x40, 0x65 };
    unsigned long len, l1;
    struct ta_range r;
    int n, i;

    ta_mt2_reset(&s);
    n = ta_mt2_input(&s, fixed, sizeof(fixed), fr, 3);
    check("mt2 fixed block", n == 1 && fr[0].n == 1 && fr[0].t[0].id == 5 &&
          fr[0].t[0].x == -3532 && fr[0].t[0].y == -2736 && fr[0].s[0].orientation == 1 &&
          fr[0].s[0].touch_major == 128 && fr[0].s[0].touch_minor == 64 &&
          fr[0].s[0].pressure == 64 && fr[0].buttons == 1);

    p[0] = P1;
    len = mt2_report(buf, p, 1, 0);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 one contact at the low corner", n == 1 && fr[0].n == 1 && point_is(&fr[0], 0, &P1) &&
          fr[0].buttons == 0);
    p[1] = P2;
    len = mt2_report(buf, p, 2, 0);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 two contacts, high corner", n == 1 && fr[0].n == 2 && point_is(&fr[0], 0, &P1) &&
          point_is(&fr[0], 1, &P2));
    p[2] = P3;
    len = mt2_report(buf, p, 3, 1);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 three contacts and the button", n == 1 && fr[0].n == 3 &&
          point_is(&fr[0], 2, &P3) && fr[0].buttons == 1);
    len = mt2_report(buf, p, 3, 0xfe);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 button is clicks bit 0", n == 1 && fr[0].buttons == 0);

    /* not down: state 40h (near) and C0h */
    p[1].state = 0x40;
    p[2].state = 0xC0;
    len = mt2_report(buf, p, 3, 0);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 contacts not down are left out", n == 1 && fr[0].n == 1 && point_is(&fr[0], 0, &P1));

    /* lift: the prefix alone */
    len = mt2_report(buf, p, 0, 0);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 lift", n == 1 && fr[0].n == 0);

    /* duplicate identifiers: the first is kept */
    p[1] = P2;
    p[1].id = P1.id;
    s.lost = 0;
    len = mt2_report(buf, p, 2, 0);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 duplicate id keeps the first", n == 1 && fr[0].n == 1 && point_is(&fr[0], 0, &P1) &&
          s.lost == 1);

    /* fifteen points, all down: ten contacts, five lost */
    for (i = 0; i < 15; i++) {
        p[i] = P3;
        p[i].id = i;
        p[i].x = -3000 + i * 100;
    }
    s.lost = 0;
    len = mt2_report(buf, p, 15, 0);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 fifteen points", n == 1 && fr[0].n == TA_MAX_CONTACTS && s.lost == 5 &&
          fr[0].t[9].x == -3000 + 900);

    /* malformed: sixteen points, a partial block, a short prefix, other report ids */
    s.dropped = 0;
    p[15] = P3;
    len = mt2_report(buf, p, 16, 0);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    len = mt2_report(buf, p, 2, 0);
    n += ta_mt2_input(&s, buf, len - 1, fr, 3);
    n += ta_mt2_input(&s, buf, 11, fr, 3);
    buf[0] = 0x01;                                  /* a mouse mode report */
    n += ta_mt2_input(&s, buf, len, fr, 3);
    buf[0] = 0x31;                                  /* TRACKPAD2_BT_REPORT_ID */
    n += ta_mt2_input(&s, buf, len, fr, 3);
    n += ta_mt2_input(&s, NULL, len, fr, 3);
    n += ta_mt2_input(&s, buf, 0, fr, 3);
    check("mt2 malformed reports dropped", n == 0 && s.dropped == 7);

    /* the double report */
    p[0] = P1;
    p[1] = P2;
    buf[0] = 0xf7;
    l1 = mt2_report(buf + 2, p, 1, 0);
    buf[1] = (unsigned char)l1;
    len = 2 + l1 + mt2_report(buf + 2 + l1, p, 2, 1);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 double report", n == 2 && fr[0].n == 1 && point_is(&fr[0], 0, &P1) &&
          fr[0].buttons == 0 && fr[1].n == 2 && point_is(&fr[1], 1, &P2) && fr[1].buttons == 1);
    s.lost = 0;
    n = ta_mt2_input(&s, buf, len, fr, 1);
    check("mt2 double report into one frame", n == 1 && s.lost == 1 && fr[0].n == 1);
    s.dropped = 0;
    buf[1] = (unsigned char)(len - 1);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 double report first length past the read", n == 0 && s.dropped == 1);
    buf[1] = (unsigned char)(len - 2);
    n = ta_mt2_input(&s, buf, len, fr, 3);
    check("mt2 double report with an empty second part", n == 0 && s.dropped == 3);
    /* nested double report */
    s.dropped = 0;
    memmove(buf + 2, buf, len);
    buf[0] = 0xf7;
    buf[1] = (unsigned char)len;
    buf[2] = 0xf7;
    buf[3] = (unsigned char)l1;
    n = ta_mt2_input(&s, buf, len + 2, fr, 3);
    check("mt2 nested double report dropped", n == 0 && s.dropped == 2);
    s.dropped = 0;
    n = ta_mt2_input(&s, buf, 1, fr, 3);
    check("mt2 double report without its length", n == 0 && s.dropped == 1);

    ta_range_of(&s, &r);
    check("mt2 range", r.minx == -3678 && r.maxx == 3934 && r.miny == -2478 && r.maxy == 2587 &&
          r.flags == TA_PAD_CLICKPAD && r.xres == 47 && r.yres == 44);
    ta_bcm_reset(&s, family("wellspring"));
    ta_range_of(&s, &r);
    check("bcm type1 range", r.minx == -4824 && r.maxx == 5342 && r.miny == -172 &&
          r.maxy == 5820 && r.flags == 0 && r.xres == 0);
    ta_bcm_reset(&s, family("wellspring9"));
    ta_range_of(&s, &r);
    check("bcm type4 range", r.minx == -4828 && r.maxy == 6803 && r.flags == TA_PAD_CLICKPAD);
    n = ta_mt2_input(&s, fixed, sizeof(fixed), fr, 3) +
        ta_bcm_input(NULL, 0x83, fixed, sizeof(fixed), fr);
    ta_bcm_reset(&s, NULL);
    n += ta_bcm_input(&s, 0x83, fixed, sizeof(fixed), fr);
    check("decoders refuse the wrong state", n == 0);
}

/* ---- mode switches ---- */

static int is_ctl(const struct ta_ctl *t, int rt, int req, int val, int idx, int len)
{
    return t->bmRequestType == rt && t->bRequest == req && t->wValue == val &&
           t->wIndex == idx && t->wLength == len;
}

static void test_mode(void)
{
    static const unsigned char cfg8[8] = { 0x08, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77 };
    static const unsigned char cfg2[2] = { 0x02, 0x00 };
    static const unsigned char on2[2] = { 0x02, 0x01 };
    const struct ta_bcm_config *c;
    struct ta_ctl t;

    c = family("wellspring");
    check("mode wellspring read", ta_bcm_mode_read(c, &t) == 1 &&
          is_ctl(&t, 0xA1, 1, 0x300, 0, 8));
    check("mode wellspring on", ta_bcm_mode_write(c, cfg8, 8, 1, &t) == 1 &&
          is_ctl(&t, 0x21, 9, 0x300, 0, 8) && t.data[0] == 0x01 &&
          !memcmp(t.data + 1, cfg8 + 1, 7));
    check("mode wellspring off", ta_bcm_mode_write(c, cfg8, 8, 0, &t) == 1 &&
          t.data[0] == 0x08 && !memcmp(t.data + 1, cfg8 + 1, 7));

    c = family("wellspring9");
    check("mode wellspring9 read", ta_bcm_mode_read(c, &t) == 1 &&
          is_ctl(&t, 0xA1, 1, 0x302, 2, 2));
    check("mode wellspring9 on", ta_bcm_mode_write(c, cfg2, 2, 1, &t) == 1 &&
          is_ctl(&t, 0x21, 9, 0x302, 2, 2) && t.data[0] == 0x02 && t.data[1] == 0x01);
    check("mode wellspring9 off", ta_bcm_mode_write(c, on2, 2, 0, &t) == 1 &&
          t.data[0] == 0x02 && t.data[1] == 0x00);

    c = family("wellspring8");
    check("mode wellspring8 needs none", ta_bcm_mode_read(c, &t) == 0 &&
          ta_bcm_mode_write(c, cfg8, 8, 1, &t) == 0);

    c = family("wellspring3");
    check("mode short reply refused", ta_bcm_mode_write(c, cfg8, 7, 1, &t) == -1);

    ta_mt2_mode(1, &t);
    check("mode mt2", is_ctl(&t, 0x21, 9, 0x0302, 1, 2) && t.data[0] == 0x02 &&
          t.data[1] == 0x01);
    check("mode mt2 accepted", ta_mt2_mode_verdict(TA_XFER_OK) == TA_MODE_OK);
    check("mode mt2 stall tolerated",
          ta_mt2_mode_verdict(TA_XFER_STALL) == TA_MODE_TOLERATED);
    check("mode mt2 failure refused",
          ta_mt2_mode_verdict(TA_XFER_FAILED) == TA_MODE_REFUSE);
}

/* the confirmation of touch mode after a tolerated stall */
static void test_mt2_confirm(void)
{
    struct ta_state s;
    struct ta_frame fr[2];
    static const unsigned char mouse[4] = { 0x01, 0x00, 0x05, 0xfb };
    unsigned char buf[40];
    struct point p[1];
    unsigned long len;
    int i, early;

    /* the device switched after all: its first touch report confirms */
    ta_mt2_reset(&s);
    for (i = 0; i < 3; i++) ta_mt2_input(&s, mouse, sizeof(mouse), fr, 2);
    p[0] = P1;
    len = mt2_report(buf, p, 1, 0);
    ta_mt2_input(&s, buf, len, fr, 2);
    for (i = 0; i < 2 * TA_MT2_CONFIRM_REPORTS; i++) ta_mt2_input(&s, mouse, sizeof(mouse), fr, 2);
    check("mt2 stall then touch reports: confirmed", !ta_mt2_unconfirmed(&s));

    /* the device stayed in mouse mode */
    ta_mt2_reset(&s);
    early = 0;
    for (i = 0; i < TA_MT2_CONFIRM_REPORTS; i++) {
        early |= ta_mt2_unconfirmed(&s);
        ta_mt2_input(&s, mouse, sizeof(mouse), fr, 2);
    }
    check("mt2 stall and mouse mode: not confirmed", !early && ta_mt2_unconfirmed(&s) &&
          s.frames == 0 && s.foreign == TA_MT2_CONFIRM_REPORTS);
    ta_bcm_reset(&s, family("wellspring3"));
    check("mt2 confirmation needs a Magic Trackpad 2 state", !ta_mt2_unconfirmed(&s) &&
          !ta_mt2_unconfirmed(NULL));
}

int main(void)
{
    test_table();
    test_raw2int();
    test_layout("wellspring2", "type1");
    test_layout("wellspring3", "type2");
    test_layout("wellspring8", "type3");
    test_layout("wellspring9", "type4");
    test_type1_button();
    test_synaptics();
    test_tracking();
    test_mt2();
    test_mode();
    test_mt2_confirm();
    if (failures) {
        printf("FAIL %d checks\n", failures);
        return 1;
    }
    printf("PASS all Apple trackpad checks\n");
    return 0;
}
