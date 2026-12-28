/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * twacom.c - Wacom protocol tablets and Tablet PC digitizers on USB (record 0030, section
 * 8.4): the model table, the packet decoders and the mode switch, ported from Linux v6.12
 * drivers/hid/wacom_wac.c and wacom_sys.c.
 *
 * From wacom_wac.h, wacom_wac.c and wacom_sys.c:
 *
 *  Copyright (c) 2000-2004 Vojtech Pavlik	<vojtech@ucw.cz>
 *  Copyright (c) 2000 Andreas Bach Aaen	<abach@stofanet.dk>
 *  Copyright (c) 2000 Clifford Wolf		<clifford@clifford.at>
 *  Copyright (c) 2000 Sam Mosel		<sam.mosel@computer.org>
 *  Copyright (c) 2000 James E. Blair		<corvus@gnu.org>
 *  Copyright (c) 2000 Daniel Egger		<egger@suse.de>
 *  Copyright (c) 2001 Frederic Lepied		<flepied@mandrakesoft.com>
 *  Copyright (c) 2004 Panagiotis Issaris	<panagiotis.issaris@mech.kuleuven.ac.be>
 *  Copyright (c) 2002-2011 Ping Cheng		<pingc@wacom.com>
 *  Copyright (c) 2014 Benjamin Tissoires	<benjamin.tissoires@redhat.com>
 *
 * Bytes in, samples out: no allocation, no C library, no floating point, no 64-bit arithmetic.
 */
#include "twacom.h"

/* wacom_features_0x.. of wacom_wac.c: the ids of the three pen families this driver serves.
   The 1209:0009 rows are the QEMU usb-wacom model's. The Intuos, Cintiq and DTU families
   are not here: their packets have decoders of their own. */
static const struct twc_model models[] = {
    { 0x056A, 0x0010, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 10206, 7422, 511 },
    { 0x056A, 0x0011, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 10206, 7422, 511 },
    { 0x056A, 0x0012, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 13918, 10206, 511 },
    { 0x056A, 0x0013, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 10208, 7424, 511 },
    { 0x056A, 0x0014, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 16704, 12064, 511 },
    { 0x056A, 0x0015, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 10208, 7424, 511 },
    { 0x056A, 0x0016, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 16704, 12064, 511 },
    { 0x056A, 0x0017, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 14760, 9225, 511 },
    { 0x056A, 0x0018, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 21648, 13530, 511 },
    { 0x056A, 0x0019, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 16704, 12064, 511 },
    { 0x056A, 0x0060, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 5104, 3712, 511 },
    { 0x056A, 0x0061, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 3250, 2320, 255 },
    { 0x056A, 0x0062, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 5104, 3712, 511 },
    { 0x056A, 0x0063, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 3248, 2320, 511 },
    { 0x056A, 0x0064, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 3250, 2320, 511 },
    { 0x056A, 0x0065, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 14760, 9225, 511 },
    { 0x056A, 0x0069, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 5104, 3712, 511 },
    { 0x056A, 0x006A, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 14760, 9225, 1023 },
    { 0x056A, 0x006B, 0x0000, TWC_GRAPHIRE, TWC_T_NONE, 0, 21648, 13530, 1023 },
    { 0x056A, 0x00D1, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x056A, 0x00D2, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x056A, 0x00D3, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21648, 13700, 1023 },
    { 0x056A, 0x00D4, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x056A, 0x00D5, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21648, 13700, 1023 },
    { 0x056A, 0x00D6, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x056A, 0x00D7, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x056A, 0x00D8, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21648, 13700, 1023 },
    { 0x056A, 0x00DA, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x056A, 0x00DB, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21648, 13700, 1023 },
    { 0x056A, 0x00DD, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x056A, 0x00DE, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x056A, 0x00DF, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21648, 13700, 1023 },
    { 0x056A, 0x0300, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9225, 1023 },
    { 0x056A, 0x0301, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21648, 13530, 1023 },
    { 0x056A, 0x0302, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 15200, 9500, 1023 },
    { 0x056A, 0x0303, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21600, 13500, 1023 },
    { 0x056A, 0x030E, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 15200, 9500, 1023 },
    { 0x056A, 0x0323, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21600, 13500, 1023 },
    { 0x056A, 0x037A, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 15200, 9500, 2047 },
    { 0x056A, 0x037B, 0x0000, TWC_BAMBOO, TWC_T_NONE, 0, 21600, 13500, 2047 },
    { 0x056A, 0x0090, 0x0000, TWC_TPC, TWC_T_NONE, 0, 26202, 16325, 255 },
    { 0x056A, 0x0093, 0x0000, TWC_TPC, TWC_T_SINGLE, 0, 26202, 16325, 255 },
    { 0x056A, 0x0097, 0x0000, TWC_TPC, TWC_T_NONE, 0, 26202, 16325, 511 },
    { 0x056A, 0x009A, 0x0000, TWC_TPC, TWC_T_SINGLE, 0, 26202, 16325, 255 },
    { 0x056A, 0x009F, 0x0000, TWC_TPC, TWC_T_SINGLE, 0, 26202, 16325, 255 },
    { 0x056A, 0x00E2, 0x0000, TWC_TPC, TWC_T_2FG, 1, 26202, 16325, 255 },
    { 0x056A, 0x00E3, 0x0000, TWC_TPC, TWC_T_2FG, 1, 26202, 16325, 255 },
    { 0x056A, 0x00E5, 0x0000, TWC_TPC, TWC_T_MT, 1, 26202, 16325, 255 },
    { 0x056A, 0x00E6, 0x0000, TWC_TPC, TWC_T_2FG, 1, 27760, 15694, 255 },
    { 0x056A, 0x00EC, 0x0000, TWC_TPC, TWC_T_NONE, 0, 25710, 14500, 255 },
    { 0x056A, 0x00ED, 0x0000, TWC_TPC, TWC_T_SINGLE, 1, 26202, 16325, 255 },
    { 0x056A, 0x00EF, 0x0000, TWC_TPC, TWC_T_NONE, 0, 26202, 16325, 255 },
    { 0x056A, 0x0100, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 26202, 16325, 255 },
    { 0x056A, 0x0101, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 26202, 16325, 255 },
    { 0x056A, 0x010D, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 26202, 16325, 255 },
    { 0x056A, 0x010E, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 27760, 15694, 255 },
    { 0x056A, 0x010F, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 27760, 15694, 255 },
    { 0x056A, 0x0116, 0x0000, TWC_TPC, TWC_T_SINGLE, 1, 26202, 16325, 255 },
    { 0x056A, 0x012C, 0x0000, TWC_TPC, TWC_T_NONE, 0, 27848, 15752, 2047 },
    { 0x056A, 0x4001, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 26202, 16325, 255 },
    { 0x056A, 0x4004, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 11060, 6220, 255 },
    { 0x056A, 0x5000, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 27848, 15752, 1023 },
    { 0x056A, 0x5002, 0x0000, TWC_TPC, TWC_T_MTTPC, 1, 29576, 16724, 1023 },
    { 0x056A, 0x6004, 0x0000, TWC_TPC, TWC_T_NONE, 0, 12800, 8000, 255 },
    { 0x1209, 0x0009, 0x0100, TWC_GRAPHIRE, TWC_T_NONE, 0, 10206, 7422, 511 },
    { 0x1209, 0x0009, 0x0101, TWC_BAMBOO, TWC_T_NONE, 0, 14720, 9200, 1023 },
    { 0x1209, 0x0009, 0x0102, TWC_TPC, TWC_T_SINGLE, 0, 26202, 16325, 255 },
    { 0x1209, 0x0009, 0x0103, TWC_TPC, TWC_T_2FG, 1, 26202, 16325, 255 },
};

#define LE16(p)     ((tw_u16)((p)[0] | ((p)[1] << 8)))

const struct twc_model *twc_find(tw_u16 vid, tw_u16 pid, tw_u16 bcd)
{
    int i;
    for (i = 0; i < (int)(sizeof(models) / sizeof(models[0])); i++)
        if (models[i].vid == vid && models[i].pid == pid && (!models[i].bcd || models[i].bcd == bcd))
            return &models[i];
    return NULL;
}

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

int twc_family(const char *decoder)
{
    if (same(decoder, "wacom-graphire")) return TWC_GRAPHIRE;
    if (same(decoder, "wacom-bamboo")) return TWC_BAMBOO;
    if (same(decoder, "wacom-tpc")) return TWC_TPC;
    return -1;
}

static void zero(void *p, int n)
{
    tw_u8 *b = (tw_u8 *)p;
    while (n--) *b++ = 0;
}

static int pen_shaped(const struct twc_state *s, tw_u32 len)
{
    if (s->m->family == TWC_BAMBOO) return len == 9 || len == 10;
    return len == 8 || (s->m->family == TWC_GRAPHIRE && len == 9);      /* BambooFun */
}

int twc_start(struct twc_state *s, const struct twc_model *m, const struct tw_hid *device,
              tw_u32 longest)
{
    int i, pen = -1, touch = -1;
    zero(s, (int)sizeof(*s));
    if (m->family == TWC_BAMBOO && (longest == 20 || longest == 64)) return 0;
    s->m = m;
    s->xmax = m->xmax;
    s->ymax = m->ymax;
    s->pmax = m->pmax;
    for (i = 0; i < device->ndigi; i++) {
        const struct tw_digi *d = &device->d[i];
        if (d->app == TW_APP_PEN) pen = i;
        else if (d->app == TW_APP_TOUCHSCREEN) touch = i;
        else if (d->app == TW_APP_MOUSE) {
            s->mouse_id = d->repid;
            s->mouse_len = (tw_u8)((d->inbits + 7) / 8 + (device->anyid ? 1 : 0));
        }
    }
    /* As wacom_usage_mapping decides it: a function with finger fields and no pen ones is
       the touch function. */
    s->is_touch = (tw_u8)(m->family == TWC_TPC && touch >= 0 && pen < 0);
    if (s->is_touch) {
        const struct tw_slot *f = &device->d[touch].s[0];
        if (m->touch == TWC_T_NONE || f->x.lmax <= 0 || f->x.lmax > 0xFFFF ||
            f->y.lmax <= 0 || f->y.lmax > 0xFFFF)
            return 0;
        s->xmax = (tw_u16)f->x.lmax;
        s->ymax = (tw_u16)f->y.lmax;
        s->pmax = 0;
        s->ncontacts = m->touch == TWC_T_SINGLE ? 1 : m->touch == TWC_T_2FG ? 2 : TWC_MAXCONTACTS;
        s->mode[0] = 3;
        s->mode[1] = 4;
    } else if (pen >= 0) {
        const struct tw_slot *f = &device->d[pen].s[0];
        if (f->x.lmax > 0 && f->x.lmax <= 0xFFFF && f->y.lmax > 0 && f->y.lmax <= 0xFFFF) {
            s->xmax = (tw_u16)f->x.lmax;
            s->ymax = (tw_u16)f->y.lmax;
        }
        if (f->press.off >= 0 && f->press.lmax > 0 && f->press.lmax <= 0x7FFF)
            s->pmax = (tw_u16)f->press.lmax;
    }
    /* A mouse report that cannot be told from a pen packet: not served. */
    if (!s->is_touch && s->mouse_len && s->mouse_id == TWC_PEN_REPORT && pen_shaped(s, s->mouse_len))
        return 0;
    if (!s->is_touch) s->mode[0] = s->mode[1] = TWC_PEN_REPORT;
    i = tw_hid_feature_len(device, s->mode[0]);
    s->mode_len = (tw_u8)(i >= 2 && i <= (int)sizeof(s->mode) ? i : 2);
    return 1;
}

void twc_reset(struct twc_state *s)
{
    s->range = s->rubber = s->down = 0;
    s->left = s->got = 0;
}

tw_u32 twc_packet(const struct twc_state *s)
{
    if (!s->is_touch) return s->m->family == TWC_BAMBOO ? 10 : 8;
    return s->m->touch == TWC_T_SINGLE ? 5 : s->m->touch == TWC_T_2FG ? 14 : TWC_RAW_MAX;
}

/* to the front of the contacts seen down, as many as the function presents */
static void remember(struct twc_state *s, const struct twc_contact *c)
{
    int i;
    for (i = 0; i < s->nlast && s->last[i].id != c->id; i++) {}
    if (i == s->nlast) {
        if (s->nlast < s->ncontacts) s->nlast++;
        else i--;
    }
    for (; i > 0; i--) s->last[i] = s->last[i - 1];
    s->last[0] = *c;
}

static void pen_out(const struct twc_state *s, struct twc_out *o)
{
    o->x = s->x;
    o->y = s->y;
}

/* wacom_graphire_irq */
static int graphire(struct twc_state *s, const tw_u8 *d, tw_u32 len, struct twc_out *o)
{
    tw_u8 prox;
    if (len < 8 || d[0] != TWC_PEN_REPORT) return -1;
    prox = (tw_u8)((d[1] & 0x80) != 0);
    if (!prox && !s->range) return TWC_NONE;
    if (prox) {
        unsigned tool = (d[1] >> 5) & 3;    /* pen, rubber, puck with and without wheel */
        s->rubber = (tw_u8)(tool == 1);
        s->x = LE16(d + 2);
        s->y = LE16(d + 4);
        o->tip = (tw_u8)(d[1] & 0x01);
        if (tool >= 2) {
            o->barrel = (tw_u8)((d[1] & 0x02) != 0);
        } else {
            o->press = (tw_u16)(d[6] | ((d[7] & 0x03) << 8));
            o->barrel = (tw_u8)((d[1] & 0x06) != 0);
        }
    }
    s->range = prox;
    o->range = prox;
    o->rubber = s->rubber;
    pen_out(s, o);
    return TWC_PEN;
}

/* wacom_bpt_pen; the other lengths of these devices are their touch pad's */
static int bamboo(struct twc_state *s, const tw_u8 *d, tw_u32 len, struct twc_out *o)
{
    int range, prox, ready;
    if ((len != 9 && len != 10) || d[0] != TWC_PEN_REPORT) return -1;
    range = (d[1] & 0x80) != 0;
    prox = (d[1] & 0x40) != 0;
    ready = (d[1] & 0x20) != 0;
    if (prox) {
        s->x = LE16(d + 2);
        s->y = LE16(d + 4);
        s->rubber = (tw_u8)((d[1] & 0x08) != 0);
        s->range = 1;
    }
    if (!s->range) return TWC_NONE;         /* not yet near enough to report */
    if (!range) s->range = 0;
    else if (ready) {
        o->press = LE16(d + 6);
        o->tip = (tw_u8)(d[1] & 0x01);
        o->barrel = (tw_u8)((d[1] & 0x06) != 0);
    }
    o->range = (tw_u8)range;
    o->rubber = s->rubber;
    pen_out(s, o);
    return TWC_PEN;
}

/* wacom_tpc_pen */
static int tpc_pen(struct twc_state *s, const tw_u8 *d, tw_u32 len, struct twc_out *o)
{
    tw_u8 prox;
    if (len < 8 || (len != 8 && d[0] != TWC_PEN_REPORT)) return -1;
    prox = (tw_u8)((d[1] & 0x20) != 0);
    if (!prox && !s->range) return TWC_NONE;
    if (!s->range) s->rubber = (tw_u8)((d[1] & 0x0C) != 0);    /* the tool is set on entry */
    s->range = prox;
    if (prox) {
        s->x = LE16(d + 2);
        s->y = LE16(d + 4);
        o->press = (tw_u16)(((d[7] & 0x07) << 8) | d[6]);
        o->tip = (tw_u8)((d[1] & 0x05) != 0);
        o->barrel = (tw_u8)((d[1] & 0x12) != 0);
    }
    o->range = prox;
    o->rubber = s->rubber;
    pen_out(s, o);
    return TWC_PEN;
}

/* wacom_tpc_single_touch: prox and the position at the given offset */
static int single(struct twc_state *s, int down, const tw_u8 *xy, struct twc_out *o)
{
    if (s->m->touch != TWC_T_SINGLE) return -1;
    if (!down && !s->down) return TWC_NONE;
    if (down) {
        s->gather[0].x = LE16(xy);
        s->gather[0].y = LE16(xy + 2);
    }
    s->down = (tw_u8)down;
    o->n = 1;
    o->c[0] = s->gather[0];
    o->c[0].id = 0;
    o->c[0].down = (tw_u8)down;
    return TWC_TOUCH;
}

/* wacom_tpc_mt_touch: two contacts in fixed places */
static int two(struct twc_state *s, const tw_u8 *d, struct twc_out *o)
{
    int i;
    if (s->m->touch != TWC_T_2FG) return -1;
    for (i = 0; i < 2; i++) {
        tw_u8 down = (tw_u8)((d[1] >> i) & 1);
        if (down) {
            s->gather[i].x = (tw_u16)(LE16(d + 2 + 2 * i) & 0x7FFF);
            s->gather[i].y = (tw_u16)(LE16(d + 6 + 2 * i) & 0x7FFF);
        } else if (!(s->down & (1 << i)))
            continue;
        o->c[o->n] = s->gather[i];
        o->c[o->n].id = (tw_u16)i;
        o->c[o->n++].down = down;
        s->down = (tw_u8)((s->down & ~(1 << i)) | (down << i));
    }
    return o->n ? TWC_TOUCH : TWC_NONE;
}

static int was_down(const struct twc_state *s, tw_u16 id)
{
    int i;
    for (i = 0; i < s->nlast; i++)
        if (s->last[i].id == id) return 1;
    return 0;
}

static void last_position(const struct twc_state *s, struct twc_contact *c)
{
    int i;
    for (i = 0; i < s->nlast; i++)
        if (s->last[i].id == c->id) {
            c->x = s->last[i].x;
            c->y = s->last[i].y;
        }
}

/* wacom_mt_touch: a frame of up to five contacts a packet, the first packet with the count */
static int many(struct twc_state *s, const tw_u8 *d, tw_u32 len, struct twc_out *o)
{
    tw_u32 stride, xat, i;
    if (s->m->touch != TWC_T_MT && s->m->touch != TWC_T_MTTPC) return -1;
    stride = s->m->touch == TWC_T_MT ? 11 : 7;
    xat = s->m->touch == TWC_T_MT ? 7 : 3;
    if (len < 3) return -1;
    if (d[2]) {
        s->left = d[2];
        s->got = 0;
    }
    if (!s->left) return TWC_NONE;
    for (i = 0; i < 5 && s->left; i++, s->left--) {
        const tw_u8 *c = d + 3 + stride * i;
        if (3 + stride * i + xat + 4 > len) {
            s->left = 0;
            return -1;
        }
        {
            struct twc_contact *g = NULL;
            tw_u16 id = LE16(c + 1);
            if (s->got < TWC_MAXCONTACTS)
                g = &s->gather[s->got++];
            else if (was_down(s, id)) {
                /* Its lift must not be lost: it takes the place of one never seen. */
                int k;
                for (k = 0; k < TWC_MAXCONTACTS && !g; k++)
                    if (!was_down(s, s->gather[k].id)) g = &s->gather[k];
            }
            if (g) {
                g->down = (tw_u8)(c[0] & 1);
                g->id = id;
                g->x = LE16(c + xat);
                g->y = LE16(c + xat + 2);
                if (!g->down) last_position(s, g);      /* wacom_mt_touch reads none */
            }
        }
    }
    if (s->left) return TWC_NONE;
    for (o->n = 0; o->n < s->got; o->n++) o->c[o->n] = s->gather[o->n];
    return TWC_TOUCH;
}

/* wacom_tpc_irq for the touch function: by length first, then by report id */
static int tpc_touch(struct twc_state *s, const tw_u8 *d, tw_u32 len, struct twc_out *o)
{
    if (len == 5) return single(s, d[0] & 1, d + 1, o);
    if (len == 14) return two(s, d, o);
    switch (d[0]) {
    case 6: case 15: case 16: case 18:      /* TPC1FG, TPCHID, TPCST, TPC1FGE */
        if (len == 10) return single(s, d[2] & 1, d + 3, o);
        return len >= 6 && len < 14 ? single(s, d[1] & 1, d + 2, o) : -1;
    case 13: case 3:                        /* TPCMT, TPCMT2 */
        return many(s, d, len, o);
    }
    return -1;
}

int twc_input(struct twc_state *s, const tw_u8 *data, tw_u32 len, struct twc_out *o)
{
    int got;
    zero(o, (int)sizeof(*o));
    if (!len || len > TWC_RAW_MAX) got = -1;
    else if (!s->is_touch && s->mouse_len && len == s->mouse_len &&
             (!s->mouse_id || data[0] == s->mouse_id) &&
             !(data[0] == TWC_PEN_REPORT && pen_shaped(s, len))) {
        s->moused = 1;
        return TWC_MOUSE;
    }
    else if (s->is_touch) got = tpc_touch(s, data, len, o);
    else if (s->m->family == TWC_GRAPHIRE) got = graphire(s, data, len, o);
    else if (s->m->family == TWC_BAMBOO) got = bamboo(s, data, len, o);
    else got = tpc_pen(s, data, len, o);
    if (got < 0) {
        s->dropped++;
        return TWC_NONE;
    }
    if (got != TWC_NONE) s->packets++;
    if (got == TWC_PEN) s->seen = 1;
    if (got == TWC_TOUCH) {
        int i;
        for (i = 0; i < o->n; i++)
            if (o->c[i].down) remember(s, &o->c[i]);
    }
    return got;
}

/* _wacom_query_tablet_data: the pen tablets' mode is report 2 value 2, the multitouch Tablet
   PC touch function's report 3 value 4; wacom_set_device_mode writes and reads it back up to
   six times. */
int twc_program(const struct twc_state *s, struct tb_step *steps, int max, tw_u8 iface)
{
    int i, need = s->is_touch ? s->m->mtmode : s->m->family != TWC_TPC;
    if (!need) return 0;
    if (max < 3 || !s->mode_len) return -1;
    zero(steps, 3 * (int)sizeof(*steps));
    for (i = 0; i < 3; i++) steps[i].replay = TB_REPLAY_ALWAYS;
    steps[0].kind = TB_STEP_CLASS_SET_FEATURE;
    steps[0].bmRequestType = 0x21;
    steps[0].bRequest = 0x09;                                   /* SET_REPORT */
    steps[0].wValue = (tw_u16)(0x0300 | s->mode[0]);
    steps[0].wIndex = iface;
    steps[0].length = steps[0].ndata = s->mode_len;
    steps[0].data = s->mode;
    steps[1] = steps[0];
    steps[1].kind = TB_STEP_CLASS_GET_FEATURE;
    steps[1].bmRequestType = 0xA1;
    steps[1].bRequest = 0x01;                                   /* GET_REPORT */
    steps[1].ndata = 0;
    steps[1].data = NULL;
    steps[2].kind = TB_STEP_CHECK;
    steps[2].check_offset = 1;
    steps[2].ndata = 1;
    steps[2].data = s->mode + 1;
    steps[2].retries = 5;
    return 3;
}
