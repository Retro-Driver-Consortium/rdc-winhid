/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tapple.c - the Apple USB trackpads of record 0032: the bcm5974 families and the Magic
 * Trackpad 2 over USB, their packet decoders and mode switches.
 *
 * Ported from Linux v6.12 drivers/input/mouse/bcm5974.c: bcm5974_config_table with the
 * HEADER_, BUTTON_, FSIZE_, DELTA_, USBMSG_ and DATAFORMAT macros and struct tp_finger,
 * bcm5974_get_config, raw2int, report_bt_state, report_tp_state, report_finger_data,
 * report_synaptics_data and bcm5974_wellspring_mode (its read, switch byte and write; the
 * order of bcm5974_start_traffic and bcm5974_pause_traffic is the host's, record 0032
 * section 6.1).
 *
 * Ported from Linux v6.12 drivers/hid/hid-magicmouse.c: the TRACKPAD2_* constants,
 * magicmouse_raw_event for TRACKPAD2_USB_REPORT_ID and DOUBLE_REPORT_ID, the
 * USB_DEVICE_ID_APPLE_MAGICTRACKPAD2 branch of magicmouse_emit_touch, and the USB bytes of
 * magicmouse_enable_multitouch (feature_mt_trackpad2_usb).
 *
 * The input_report_* calls become ta_frame fields. Not in the Linux drivers, and written
 * here: the bounds of each read (below, at each place), and the bcm5974 contact tracker
 * (track()), which keeps the engine's stable contact identifiers where Linux calls
 * input_mt_assign_slots of drivers/input/input-mt.c, not a file of this port.
 *
 * From bcm5974.c:
 *
 * Apple USB BCM5974 (Macbook Air and Penryn Macbook Pro) multitouch driver
 *
 * Copyright (C) 2008	   Henrik Rydberg (rydberg@euromail.se)
 * Copyright (C) 2015      John Horan (knasher@gmail.com)
 *
 * The USB initialization and package decoding was made by
 * Scott Shawcroft as part of the touchd user-space driver project:
 * Copyright (C) 2008	   Scott Shawcroft (scott.shawcroft@gmail.com)
 *
 * The BCM5974 driver is based on the appletouch driver:
 * Copyright (C) 2001-2004 Greg Kroah-Hartman (greg@kroah.com)
 * Copyright (C) 2005      Johannes Berg (johannes@sipsolutions.net)
 * Copyright (C) 2005	   Stelian Pop (stelian@popies.net)
 * Copyright (C) 2005	   Frank Arnold (frank@scirocco-5v-turbo.de)
 * Copyright (C) 2005	   Peter Osterlund (petero2@telia.com)
 * Copyright (C) 2005	   Michael Hanselmann (linux-kernel@hansmi.ch)
 * Copyright (C) 2006	   Nicolas Boichat (nicolas@boichat.ch)
 *
 * From hid-magicmouse.c:
 *
 *   Apple "Magic" Wireless Mouse driver
 *
 *   Copyright (c) 2010 Michael Poole <mdpoole@troilus.org>
 *   Copyright (c) 2010 Chase Douglas <chase.douglas@canonical.com>
 */
#include "tapple.h"

/* trackpad finger data offsets, le16-aligned */
#define HEADER_TYPE1        (13 * 2)
#define HEADER_TYPE2        (15 * 2)
#define HEADER_TYPE3        (19 * 2)
#define HEADER_TYPE4        (23 * 2)

/* trackpad button data offsets */
#define BUTTON_TYPE1        0
#define BUTTON_TYPE2        15
#define BUTTON_TYPE3        23
#define BUTTON_TYPE4        31

/* trackpad finger data block size */
#define FSIZE_TYPE1         (14 * 2)
#define FSIZE_TYPE2         (14 * 2)
#define FSIZE_TYPE3         (14 * 2)
#define FSIZE_TYPE4         (15 * 2)

/* offset from header to finger struct */
#define DELTA_TYPE1         (0 * 2)
#define DELTA_TYPE2         (0 * 2)
#define DELTA_TYPE3         (0 * 2)
#define DELTA_TYPE4         (1 * 2)

/* usb control message mode switch data */
#define USBMSG_TYPE1        8, 0x300, 0, 0, 0x1, 0x8
#define USBMSG_TYPE2        8, 0x300, 0, 0, 0x1, 0x8
#define USBMSG_TYPE3        8, 0x300, 0, 0, 0x1, 0x8
#define USBMSG_TYPE4        2, 0x302, 2, 1, 0x1, 0x0

/* Wellspring initialization constants */
#define BCM5974_WELLSPRING_MODE_READ_REQUEST_ID     1
#define BCM5974_WELLSPRING_MODE_WRITE_REQUEST_ID    9

/* struct tp_finger: byte offsets of its le16 fields */
#define F_ORIGIN            0       /* zero when switching track finger */
#define F_ABS_X             2
#define F_ABS_Y             4
#define F_TOOL_MAJOR        10
#define F_TOOL_MINOR        12
#define F_ORIENTATION       14      /* 16384 when point, else 15 bit angle */
#define F_TOUCH_MAJOR       16
#define F_TOUCH_MINOR       18
#define F_SIZE              28      /* sizeof(struct tp_finger) */

#define MAX_FINGERS         TA_BCM_MAX_FINGERS
#define MAX_FINGER_ORIENTATION 16384

#define BT_DATALEN          4       /* sizeof(struct bt_data) */

#define DATAFORMAT(type)                            \
    TA_##type,                                      \
    HEADER_##type,                                  \
    HEADER_##type + (MAX_FINGERS) * (FSIZE_##type), \
    BUTTON_##type,                                  \
    FSIZE_##type,                                   \
    DELTA_##type,                                   \
    USBMSG_##type

/* logical signal quality */
#define SN_PRESSURE         45      /* pressure signal-to-noise ratio */
#define SN_WIDTH            25      /* width signal-to-noise ratio */
#define SN_COORD            250     /* coordinate signal-to-noise ratio */
#define SN_ORIENT           10      /* orientation signal-to-noise ratio */

#define ORIENT_LIMITS       { SN_ORIENT, -MAX_FINGER_ORIENTATION, MAX_FINGER_ORIENTATION }

/* device constants (bcm5974_config_table; the comments are the families of bcm5974_table) */
static const struct ta_bcm_config configs[] = {
    {   "wellspring",   0x0223, 0x0224, 0x0225,     /* MacbookAir1.1 */
        0,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE1),
        { SN_PRESSURE, 0, 256 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4824, 5342 },
        { SN_COORD, -172, 5820 },
        ORIENT_LIMITS },
    {   "wellspring2",  0x0230, 0x0231, 0x0232,     /* MacbookProPenryn */
        0,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE1),
        { SN_PRESSURE, 0, 256 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4824, 4824 },
        { SN_COORD, -172, 4290 },
        ORIENT_LIMITS },
    {   "wellspring3",  0x0236, 0x0237, 0x0238,     /* Macbook5,1 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4460, 5166 },
        { SN_COORD, -75, 6700 },
        ORIENT_LIMITS },
    {   "wellspring4",  0x023f, 0x0240, 0x0241,     /* MacbookAir3,2 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4620, 5140 },
        { SN_COORD, -150, 6600 },
        ORIENT_LIMITS },
    {   "wellspring4a", 0x0242, 0x0243, 0x0244,     /* MacbookAir3,1 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4616, 5112 },
        { SN_COORD, -142, 5234 },
        ORIENT_LIMITS },
    {   "wellspring5",  0x0245, 0x0246, 0x0247,     /* MacbookPro8 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4415, 5050 },
        { SN_COORD, -55, 6680 },
        ORIENT_LIMITS },
    {   "wellspring6",  0x024c, 0x024d, 0x024e,     /* MacbookAir4,2 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4620, 5140 },
        { SN_COORD, -150, 6600 },
        ORIENT_LIMITS },
    {   "wellspring5a", 0x0252, 0x0253, 0x0254,     /* MacbookPro8,2 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4750, 5280 },
        { SN_COORD, -150, 6730 },
        ORIENT_LIMITS },
    {   "wellspring6a", 0x0249, 0x024a, 0x024b,     /* MacbookAir4,1 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4620, 5140 },
        { SN_COORD, -150, 6600 },
        ORIENT_LIMITS },
    {   "wellspring7",  0x0262, 0x0263, 0x0264,     /* MacbookPro10,1 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4750, 5280 },
        { SN_COORD, -150, 6730 },
        ORIENT_LIMITS },
    {   "wellspring7a", 0x0259, 0x025a, 0x025b,     /* MacbookPro10,2 */
        TA_HAS_INTEGRATED_BUTTON,
        0x84, BT_DATALEN,
        0x81, DATAFORMAT(TYPE2),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4750, 5280 },
        { SN_COORD, -150, 6730 },
        ORIENT_LIMITS },
    {   "wellspring8",  0x0290, 0x0291, 0x0292,     /* MacbookAir6,2 */
        TA_HAS_INTEGRATED_BUTTON,
        0, BT_DATALEN,
        0x83, DATAFORMAT(TYPE3),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4620, 5140 },
        { SN_COORD, -150, 6600 },
        ORIENT_LIMITS },
    {   "wellspring9",  0x0272, 0x0273, 0x0274,     /* MacbookPro12,1 */
        TA_HAS_INTEGRATED_BUTTON,
        0, BT_DATALEN,
        0x83, DATAFORMAT(TYPE4),
        { SN_PRESSURE, 0, 300 },
        { SN_WIDTH, 0, 2048 },
        { SN_COORD, -4828, 5345 },
        { SN_COORD, -203, 6803 },
        ORIENT_LIMITS }
};

#define NCONFIGS ((int)(sizeof(configs) / sizeof(configs[0])))

static void clear(void *p, tw_u32 n)
{
    tw_u8 *b = (tw_u8 *)p;
    while (n--) *b++ = 0;
}

const struct ta_bcm_config *ta_bcm_configs(int *n)
{
    if (n) *n = NCONFIGS;
    return configs;
}

/* bcm5974_get_config. Linux falls back to the first entry for an id it does not know (it is
   only reached through its own id table); here an unknown id has no family, because the
   profile table, not this table, decides what is bound. */
const struct ta_bcm_config *ta_bcm_config_of(tw_u16 pid)
{
    int i;
    for (i = 0; i < NCONFIGS; i++)
        if (configs[i].ansi == pid || configs[i].iso == pid || configs[i].jis == pid)
            return &configs[i];
    return NULL;
}

/* the decoder names of record 0032, section 5.1 */
static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

const struct ta_bcm_config *ta_bcm_find(const char *decoder, tw_u16 pid)
{
    static const char prefix[] = "bcm5974";
    const char *p = decoder;
    int i;
    if (!decoder) return NULL;
    for (i = 0; prefix[i]; i++, p++)
        if (*p != prefix[i]) return NULL;
    if (!*p) return ta_bcm_config_of(pid);
    if (*p++ != '-') return NULL;
    for (i = 0; i < NCONFIGS; i++)
        if (same(p, configs[i].name)) return &configs[i];
    return NULL;
}

int ta_match_interface(tw_u8 cls, tw_u8 protocol)
{
    /* USB_INTERFACE_CLASS_HID, USB_INTERFACE_PROTOCOL_MOUSE */
    return cls == 3 && protocol == 2;
}

/* convert 16-bit little endian to signed integer */
tw_s32 ta_raw2int(const tw_u8 *p)
{
    tw_s32 v = (tw_s32)p[0] | ((tw_s32)p[1] << 8);
    if (v & 0x8000L) v -= 0x10000L;
    return v;
}

void ta_bcm_reset(struct ta_state *s, const struct ta_bcm_config *c)
{
    if (!s) return;
    clear(s, sizeof(*s));
    s->kind = (tw_u8)(c ? TA_KIND_BCM5974 : TA_KIND_NONE);
    s->cfg = c;
}

void ta_mt2_reset(struct ta_state *s)
{
    if (!s) return;
    clear(s, sizeof(*s));
    s->kind = TA_KIND_MT2;
}

void ta_range_of(const struct ta_state *s, struct ta_range *r)
{
    if (!r) return;
    clear(r, sizeof(*r));
    if (!s) return;
    if (s->kind == TA_KIND_BCM5974 && s->cfg) {
        /* setup_events_to_report: ABS_MT_POSITION_X and _Y from cfg->x and cfg->y; the
           integrated button sets INPUT_PROP_BUTTONPAD. No resolution is given. */
        r->minx = s->cfg->x.min;
        r->maxx = s->cfg->x.max;
        r->miny = s->cfg->y.min;
        r->maxy = s->cfg->y.max;
        if (s->cfg->caps & TA_HAS_INTEGRATED_BUTTON) r->flags = TA_PAD_CLICKPAD;
    } else if (s->kind == TA_KIND_MT2) {
        /* magicmouse_setup_input: INPUT_PROP_BUTTONPAD; TRACKPAD2_RES_X and _Y as the
           integers input_abs_set_res receives */
        r->minx = TA_MT2_MIN_X;
        r->maxx = TA_MT2_MAX_X;
        r->miny = TA_MT2_MIN_Y;
        r->maxy = TA_MT2_MAX_Y;
        r->flags = TA_PAD_CLICKPAD;
        r->xres = ((tw_s32)TA_MT2_MAX_X - TA_MT2_MIN_X) * 100L / TA_MT2_DIM_X;
        r->yres = ((tw_s32)TA_MT2_MAX_Y - TA_MT2_MIN_Y) * 100L / TA_MT2_DIM_Y;
    }
}

static tw_s32 clamp(tw_s32 v, tw_s32 lo, tw_s32 hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* A signed 64-bit value as two 32-bit halves (two's complement), so that the pairing costs
   and the assignment's sums and potentials are exact without 64-bit arithmetic. tw_u32 may
   be wider than 32 bits on a host; every half is held to 32 bits. */
#define M32 0xffffffffUL

#define wide ta_wide

static void wset(struct wide *r, tw_u32 v)
{
    r->hi = 0;
    r->lo = v & M32;
}

static void wadd(struct wide *r, const struct wide *a)
{
    tw_u32 lo = (r->lo + a->lo) & M32;
    r->hi = (r->hi + a->hi + (lo < r->lo ? 1 : 0)) & M32;
    r->lo = lo;
}

static void wsub(struct wide *r, const struct wide *a)
{
    tw_u32 borrow = r->lo < a->lo ? 1 : 0;
    r->lo = (r->lo - a->lo) & M32;
    r->hi = (r->hi - a->hi - borrow) & M32;
}

static int wlt(const struct wide *a, const struct wide *b)
{
    tw_u32 ah = a->hi ^ 0x80000000UL, bh = b->hi ^ 0x80000000UL;
    return ah < bh || (ah == bh && a->lo < b->lo);
}

/* r += a * a, a below 2^32, by 16-bit halves */
static void wsquare_add(struct wide *r, tw_u32 a)
{
    tw_u32 a0 = a & 0xffffUL, a1 = (a >> 16) & 0xffffUL, x;
    struct wide t;
    wset(&t, a0 * a0);
    wadd(r, &t);
    x = (a1 * a0) & M32;            /* twice this at 2^16: once at 2^17 */
    t.hi = (x >> 15) & M32;
    t.lo = (x << 17) & M32;
    wadd(r, &t);
    t.hi = (a1 * a1) & M32;
    t.lo = 0;
    wadd(r, &t);
}

/* Written here: the cost of pairing two contacts, the exact squared distance of the
   positions the decoder gives (no clamp, no scale), so that the order of costs holds over
   the whole accepted range: two raw2int values, and two values of y.min + y.max - abs_y,
   differ by less than 2^17, so a cost is below 2^35 and ten of them below 2^39. A squared cost,
   unlike the sum of the axis distances, makes two fingers that move together in parallel
   cheaper to keep than to swap (0 and 100 moving to 120 and 220: 28800 kept, 48800 swapped;
   the axis sums tie at 240). */
static void dist(struct wide *r, const struct ta_touch *a, const struct ta_touch *b)
{
    tw_s32 dx = a->x - b->x, dy = a->y - b->y;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    wset(r, 0);
    wsquare_add(r, (tw_u32)dx);
    wsquare_add(r, (tw_u32)dy);
}

/* Written here (not in bcm5974.c): the assignment of rows to columns of cost[][] (rows <= cols,
   both at most TA_MAX_CONTACTS) whose total cost is least, by the Hungarian method with
   potentials; col_of[r] receives the column of row r. The whole frame is considered at once,
   so two fingers moving together never trade identifiers. The infinity is 2^62, far above
   any total of ten costs below 2^39. */
static void assign(struct wide cost[TA_MAX_CONTACTS][TA_MAX_CONTACTS], int rows, int cols,
                   int *col_of)
{
    struct wide u[TA_MAX_CONTACTS + 1], v[TA_MAX_CONTACTS + 1], minv[TA_MAX_CONTACTS + 1];
    struct wide inf;
    int p[TA_MAX_CONTACTS + 1], way[TA_MAX_CONTACTS + 1];
    tw_u8 used[TA_MAX_CONTACTS + 1];
    int i, j;
    inf.hi = 0x40000000UL;
    inf.lo = 0;
    for (j = 0; j <= cols; j++) { wset(&v[j], 0); p[j] = 0; way[j] = 0; }
    for (i = 0; i <= rows; i++) wset(&u[i], 0);
    for (i = 1; i <= rows; i++) {
        int j0 = 0, j1 = 0;
        p[0] = i;
        for (j = 0; j <= cols; j++) { minv[j] = inf; used[j] = 0; }
        do {
            int i0 = p[j0];
            struct wide delta = inf;
            used[j0] = 1;
            for (j = 1; j <= cols; j++) {
                struct wide cur;
                if (used[j]) continue;
                cur = cost[i0 - 1][j - 1];
                wsub(&cur, &u[i0]);
                wsub(&cur, &v[j]);
                if (wlt(&cur, &minv[j])) { minv[j] = cur; way[j] = j0; }
                if (wlt(&minv[j], &delta)) { delta = minv[j]; j1 = j; }
            }
            for (j = 0; j <= cols; j++) {
                if (used[j]) { wadd(&u[p[j]], &delta); wsub(&v[j], &delta); }
                else wsub(&minv[j], &delta);
            }
            j0 = j1;
        } while (p[j0] != 0);
        do {
            j1 = way[j0];
            p[j0] = p[j1];
            j0 = j1;
        } while (j0);
    }
    for (j = 1; j <= cols; j++)
        if (p[j]) col_of[p[j] - 1] = j - 1;
}

/* Written here (not in bcm5974.c): give each contact of f the identifier of a contact of the
   previous frame so that the sum of the pair costs (dist) is least over the whole frame,
   as input_mt_assign_slots assigns over the whole frame, with no distance limit, as
   bcm5974 calls it with dmax 0. A contact left over gets a new identifier, never one the
   frame holds or the previous frame held. */
static void track(struct ta_state *s, struct ta_frame *f)
{
    const struct ta_frame *prev = &s->last;
    struct wide (*cost)[TA_MAX_CONTACTS] = s->cost;
    int match[TA_MAX_CONTACTS];
    tw_u8 done[TA_MAX_CONTACTS];
    int i, j, n = f->n, m = prev->n;
    for (i = 0; i < TA_MAX_CONTACTS; i++) { done[i] = 0; match[i] = -1; }
    if (n && m) {
        if (n <= m) {
            /* rows: the new contacts */
            for (i = 0; i < n; i++)
                for (j = 0; j < m; j++) dist(&cost[i][j], &f->t[i], &prev->t[j]);
            assign(cost, n, m, match);
            for (i = 0; i < n; i++) {
                f->t[i].id = prev->t[match[i]].id;
                done[i] = 1;
            }
        } else {
            /* rows: the previous contacts */
            for (j = 0; j < m; j++)
                for (i = 0; i < n; i++) dist(&cost[j][i], &f->t[i], &prev->t[j]);
            assign(cost, m, n, match);
            for (j = 0; j < m; j++) {
                f->t[match[j]].id = prev->t[j].id;
                done[match[j]] = 1;
            }
        }
    }
    for (i = 0; i < n; i++) {
        int clash;
        if (done[i]) continue;
        do {
            tw_u32 id = s->next_id++;
            clash = 0;
            for (j = 0; j < n; j++)
                if (done[j] && f->t[j].id == id) clash = 1;
            for (j = 0; j < m; j++)
                if (prev->t[j].id == id) clash = 1;
            if (!clash) f->t[i].id = id;
        } while (clash);
        done[i] = 1;
    }
}

/* report_bt_state */
static int bcm_button(struct ta_state *s, const tw_u8 *data, tw_u32 len, struct ta_frame *out)
{
    if (len != s->cfg->bt_datalen) {
        s->dropped++;
        return 0;
    }
    /* struct bt_data: unknown1, button, rel_x, rel_y */
    s->bt_button = (tw_u8)(data[1] ? 1 : 0);
    s->last.buttons = s->bt_button;
    *out = s->last;
    s->frames++;
    return 1;
}

/* report_tp_state, report_finger_data and report_synaptics_data */
static int bcm_trackpad(struct ta_state *s, const tw_u8 *data, tw_u32 len, struct ta_frame *out)
{
    const struct ta_bcm_config *c = s->cfg;
    struct ta_frame *f = &s->work;
    tw_u32 raw_n, i;

    /* bcm5974_irq_trackpad: control response ignored */
    if (len == 2) {
        s->ignored++;
        return 0;
    }
    /* Bound not in Linux, whose buffer is tp_datalen long: a longer read is malformed. */
    if (len < c->tp_header || (len - c->tp_header) % c->tp_fsize != 0 || len > c->tp_datalen) {
        s->dropped++;
        return 0;
    }
    clear(f, sizeof(*f));
    raw_n = (len - c->tp_header) / c->tp_fsize;

    for (i = 0; i < raw_n; i++) {
        /* get_tp_finger: finger i at tp_header + tp_delta + i * tp_fsize; its 28 bytes end
           within the read, as tp_delta + F_SIZE <= tp_fsize */
        const tw_u8 *fp = data + c->tp_header + c->tp_delta + i * c->tp_fsize;
        if (ta_raw2int(fp + F_TOUCH_MAJOR) == 0)
            continue;
        if (f->n >= TA_MAX_CONTACTS) {
            s->lost++;
            continue;
        }
        f->t[f->n].x = ta_raw2int(fp + F_ABS_X);
        f->t[f->n].y = (tw_s32)c->y.min + c->y.max - ta_raw2int(fp + F_ABS_Y);
        /* report_finger_data: the areas shifted left by one, the orientation turned */
        f->s[f->n].touch_major = ta_raw2int(fp + F_TOUCH_MAJOR) * 2;
        f->s[f->n].touch_minor = ta_raw2int(fp + F_TOUCH_MINOR) * 2;
        f->s[f->n].width_major = ta_raw2int(fp + F_TOOL_MAJOR) * 2;
        f->s[f->n].width_minor = ta_raw2int(fp + F_TOOL_MINOR) * 2;
        f->s[f->n].orientation = MAX_FINGER_ORIENTATION - ta_raw2int(fp + F_ORIENTATION);
        f->n++;
    }

    track(s, f);

    /* report_synaptics_data, from finger 0 of the packet */
    if (raw_n) {
        const tw_u8 *f0 = data + c->tp_header + c->tp_delta;
        tw_s32 p = ta_raw2int(f0 + F_TOUCH_MAJOR);
        tw_s32 w = ta_raw2int(f0 + F_TOOL_MAJOR);
        if (p > 0 && ta_raw2int(f0 + F_ORIGIN)) {
            f->pressure = (tw_u8)clamp(256L * p / c->p.max, 0, 255);
            f->width = (tw_u8)clamp(16L * w / c->w.max, 0, 15);
        }
    }

    /* later types report button events via integrated button only */
    if (c->caps & TA_HAS_INTEGRATED_BUTTON)
        f->buttons = (tw_u8)(data[c->tp_button] ? 1 : 0);
    else
        f->buttons = s->bt_button;

    s->last = *f;
    *out = *f;
    s->frames++;
    return 1;
}

int ta_bcm_input(struct ta_state *s, tw_u8 ep, const tw_u8 *data, tw_u32 len,
                 struct ta_frame *out)
{
    if (!s || !out || s->kind != TA_KIND_BCM5974 || !s->cfg) return 0;
    if (!data && len) {
        s->dropped++;
        return 0;
    }
    /* only TYPE1 reads a button endpoint (bcm5974_probe allocates bt_urb for TYPE1 alone) */
    if (s->cfg->tp_type == TA_TYPE1 && ep == s->cfg->bt_ep)
        return bcm_button(s, data, len, out);
    if (ep != s->cfg->tp_ep) {
        s->dropped++;
        return 0;
    }
    return bcm_trackpad(s, data, len, out);
}

/* sign-extend a 13-bit value */
static tw_s32 s13(tw_s32 v)
{
    v &= 0x1fffL;
    if (v & 0x1000L) v -= 0x2000L;
    return v;
}

/* magicmouse_raw_event, case TRACKPAD2_USB_REPORT_ID, with magicmouse_emit_touch for the
   Magic Trackpad 2. One report of len bytes; 1 frame, or 0. */
static int mt2_report(struct ta_state *s, const tw_u8 *data, tw_u32 len, struct ta_frame *out,
                      int max)
{
    struct ta_frame *f = &s->work;
    tw_u32 npoints, ii;
    int j;

    if (!len) {
        s->dropped++;
        return 0;
    }
    if (data[0] != TA_MT2_USB_REPORT_ID) {
        /* a mouse mode, battery or other report: the confirmation of section 6.2 counts it */
        s->dropped++;
        s->foreign++;
        return 0;
    }
    /* Expect twelve bytes of prefix and N*9 bytes of touch data. */
    if (len < 12 || ((len - 12) % 9) != 0) {
        s->dropped++;
        return 0;
    }
    npoints = (len - 12) / 9;
    if (npoints > TA_MT2_MAX_POINTS) {
        s->dropped++;
        return 0;
    }
    if (max <= 0) {
        s->lost++;
        return 0;
    }
    clear(f, sizeof(*f));
    for (ii = 0; ii < npoints; ii++) {
        const tw_u8 *t = data + ii * 9 + 12;
        tw_u32 id = t[8] & 0xf;
        /* Linux shifts into the sign bit of an int: x is the signed 13-bit value of
           t[0] and the low five bits of t[1]; y the negated signed 13-bit value of the top
           three bits of t[1], t[2] and the low two bits of t[3]. */
        tw_s32 x = s13((tw_s32)t[0] | ((tw_s32)(t[1] & 0x1f) << 8));
        tw_s32 y = -s13((tw_s32)(t[1] >> 5) | ((tw_s32)t[2] << 3) | ((tw_s32)(t[3] & 0x03) << 11));
        tw_s32 orientation = (tw_s32)(t[8] >> 5) - 4;
        int down = (t[3] & 0xC0) == 0x80;
        int dup = 0;
        if (!down) continue;
        /* Linux writes slot id twice; the engine needs one contact per identifier: the
           first is kept. */
        for (j = 0; j < f->n; j++)
            if (f->t[j].id == id) dup = 1;
        if (dup || f->n >= TA_MAX_CONTACTS) {
            s->lost++;
            continue;
        }
        f->t[f->n].id = id;
        f->t[f->n].x = x;
        f->t[f->n].y = y;
        f->s[f->n].touch_major = (tw_s32)t[4] << 2;
        f->s[f->n].touch_minor = (tw_s32)t[5] << 2;
        f->s[f->n].orientation = -orientation;
        f->s[f->n].pressure = t[7];
        f->n++;
    }
    /* clicks = data[1]; BTN_MOUSE is clicks & 1 */
    f->buttons = (tw_u8)(data[1] & 1);
    s->foreign = 0;
    s->last = *f;
    *out = *f;
    s->frames++;
    return 1;
}

int ta_mt2_input(struct ta_state *s, const tw_u8 *data, tw_u32 len, struct ta_frame *out,
                 int max)
{
    tw_u32 first;
    int n;
    if (!s || !out || s->kind != TA_KIND_MT2) return 0;
    if (!data || !len) {
        s->dropped++;
        return 0;
    }
    if (data[0] != TA_DOUBLE_REPORT_ID)
        return mt2_report(s, data, len, out, max);
    /* DOUBLE_REPORT_ID: two touch reports in one packet, the first data[1] bytes long from
       byte 2. Bounds not in Linux: a first length past the read drops the read; a part
       that is itself a double report is dropped (mt2_report takes report 02h only). */
    if (len < 2 || (tw_u32)data[1] > len - 2) {
        s->dropped++;
        return 0;
    }
    first = data[1];
    n = mt2_report(s, data + 2, first, out, max);
    n += mt2_report(s, data + 2 + first, len - 2 - first, out + n, max - n);
    return n;
}

/* ---- mode switches: bcm5974_wellspring_mode ---- */

/* "could not read from device": a read of another length than um_size fails the switch */
int ta_bcm_mode_read(const struct ta_bcm_config *c, struct ta_ctl *ctl)
{
    /* Type 3 does not require a mode switch */
    if (!c || !ctl || c->tp_type == TA_TYPE3) return 0;
    clear(ctl, sizeof(*ctl));
    ctl->bmRequestType = 0xA1;     /* USB_DIR_IN | USB_TYPE_CLASS | USB_RECIP_INTERFACE */
    ctl->bRequest = BCM5974_WELLSPRING_MODE_READ_REQUEST_ID;
    ctl->wValue = c->um_req_val;
    ctl->wIndex = c->um_req_idx;
    ctl->wLength = c->um_size;
    return 1;
}

int ta_bcm_mode_write(const struct ta_bcm_config *c, const tw_u8 *reply, tw_u32 reply_len,
                      int on, struct ta_ctl *ctl)
{
    tw_u32 i;
    if (!c || !ctl || c->tp_type == TA_TYPE3) return 0;
    if (!reply || reply_len != c->um_size || c->um_size > TA_CTL_MAX) return -1;
    clear(ctl, sizeof(*ctl));
    ctl->bmRequestType = 0x21;     /* USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE */
    ctl->bRequest = BCM5974_WELLSPRING_MODE_WRITE_REQUEST_ID;
    ctl->wValue = c->um_req_val;
    ctl->wIndex = c->um_req_idx;
    ctl->wLength = c->um_size;
    for (i = 0; i < c->um_size; i++) ctl->data[i] = reply[i];
    /* apply the mode switch */
    ctl->data[c->um_switch_idx] = (tw_u8)(on ? c->um_switch_on : c->um_switch_off);
    return 1;
}

/* ---- mode switch: magicmouse_enable_multitouch over USB ---- */

void ta_mt2_mode(tw_u8 iface, struct ta_ctl *ctl)
{
    static const tw_u8 mt2[2] = { 0x02, 0x01 };    /* feature_mt_trackpad2_usb */

    clear(ctl, sizeof(*ctl));
    ctl->bmRequestType = 0x21;
    ctl->bRequest = 0x09;           /* HID_REQ_SET_REPORT */
    ctl->wValue = (tw_u16)(0x0300 | mt2[0]);        /* HID_FEATURE_REPORT, buf[0] */
    ctl->wIndex = iface;
    ctl->wLength = sizeof(mt2);
    ctl->data[0] = mt2[0];
    ctl->data[1] = mt2[1];
}

int ta_mt2_mode_verdict(int xfer)
{
    if (xfer == TA_XFER_OK) return TA_MODE_OK;
    return xfer == TA_XFER_STALL ? TA_MODE_TOLERATED : TA_MODE_REFUSE;
}

int ta_mt2_unconfirmed(const struct ta_state *s)
{
    return s && s->kind == TA_KIND_MT2 && !s->frames && s->foreign >= TA_MT2_CONFIRM_REPORTS;
}
