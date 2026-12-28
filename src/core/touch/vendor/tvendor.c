/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tvendor.c - the vendor packet USB touch panels (record 0030, section 8.2): each family's
 * packet decoder, its raw range and report size, and the shared multi-packet assembler.
 *
 * Ported from Linux v6.12 drivers/input/touchscreen/usbtouchscreen.c: the device infos
 * (e2i_dev_info, egalax_dev_info, etouch_dev_info, panjit_dev_info, mtouch_dev_info,
 * itm_dev_info, eturbo_dev_info, gunze_dev_info, dmc_tsc10_dev_info, irtouch_dev_info,
 * irtouch_hires_dev_info, tc45usb_dev_info, idealtek_dev_info, general_touch_dev_info,
 * gotop_dev_info, jastec_dev_info, zytronic_dev_info, nexio_dev_info, elo_dev_info), every
 * family's *_read_data and *_get_pkt_len, usbtouch_process_pkt and usbtouch_process_multi.
 * The input_report_* calls become tw_frame fields; the swap_xy and hwcalib_xy module
 * parameters are not carried (record 0030, section 8.2): the 3M decoder takes the Linux
 * default (hwcalib_xy off): X from bytes 7 and 8, Y from bytes 9 and 10, 0 to 4000h.
 *
 * From usbtouchscreen.c:
 *
 * Copyright (C) 2004-2007 by Daniel Ritz <daniel.ritz@gmx.ch>
 * Copyright (C) by Todd E. Johnson (mtouchusb.c)
 *
 * Driver is based on touchkitusb.c
 * - ITM parts are from itmtouch.c
 * - 3M parts are from mtouchusb.c
 * - PanJit parts are from an unmerged driver by Lanslott Gish
 * - DMC TSC 10/25 are from Holger Schurig, with ideas from an unmerged
 *   driver from Marius Vollmer
 *
 * Bounds (not in the Linux driver, which reads a buffer of rept_size whatever the transfer
 * length was): a read shorter than the bytes a family's decoder takes is dropped; a longer
 * read of a single-packet family is decoded from its first rept_size bytes; the assembler
 * never reads past the read nor writes past its TV_BUFMAX-byte buffer.
 */
#include "tvendor.h"

#define EGALAX_PKT_TYPE_MASK        0xFE
#define EGALAX_PKT_TYPE_REPT        0x80
#define EGALAX_PKT_TYPE_DIAG        0x0A

#define ETOUCH_PKT_TYPE_MASK        0xFE
#define ETOUCH_PKT_TYPE_REPT        0x80
#define ETOUCH_PKT_TYPE_REPT2       0xB0
#define ETOUCH_PKT_TYPE_DIAG        0x0A

#define NEXIO_THRESHOLD             50
#define NEXIO_HDR                   7       /* struct nexio_touch_packet before data[] */

const tw_u8 tv_nexio_ack[2] = { 0xaa, 0x02 };   /* nexio_ack_pkt */

static const struct tv_family families[TV_NFAMILIES] = {
    /* name             id                flags                            xmin xmax   ymin ymax   pmax  rept multi need */
    { "egalax",         TV_EGALAX,        0,                               0, 0x07ff, 0, 0x07ff, 0,    16,  1, 5 },
    { "etouch",         TV_ETOUCH,        0,                               0, 0x07ff, 0, 0x07ff, 0,    16,  1, 5 },
    { "panjit",         TV_PANJIT,        0,                               0, 0x0fff, 0, 0x0fff, 0,    8,   0, 5 },
    { "mtouch",         TV_MTOUCH,        0,                               0, 0x4000, 0, 0x4000, 0,    11,  0, 11 },
    { "itm",            TV_ITM,           TV_FF_PRESSURE,                  0, 0x0fff, 0, 0x0fff, 0xff, 8,   0, 8 },
    { "eturbo",         TV_ETURBO,        0,                               0, 0x07ff, 0, 0x07ff, 0,    8,   1, 5 },
    { "gunze",          TV_GUNZE,         0,                               0, 0x0fff, 0, 0x0fff, 0,    4,   0, 4 },
    { "dmc",            TV_DMC,           0,                               0, 0x03ff, 0, 0x03ff, 0,    5,   0, 5 },
    { "irtouch",        TV_IRTOUCH,       0,                               0, 0x0fff, 0, 0x0fff, 0,    8,   0, 6 },
    { "irtouch-hires",  TV_IRTOUCH_HIRES, 0,                               0, 0x7fff, 0, 0x7fff, 0,    8,   0, 6 },
    { "idealtek",       TV_IDEALTEK,      0,                               0, 0x0fff, 0, 0x0fff, 0,    8,   1, 5 },
    { "gtouch",         TV_GTOUCH,        0,                               0, 0x7fff, 0, 0x7fff, 0,    7,   0, 6 },
    { "gotop",          TV_GOTOP,         0,                               0, 0x03ff, 0, 0x03ff, 0,    4,   0, 4 },
    { "jastec",         TV_JASTEC,        0,                               0, 0x0fff, 0, 0x0fff, 0,    4,   0, 4 },
    { "e2i",            TV_E2I,           0,                               0, 0x7fff, 0, 0x7fff, 0,    6,   0, 6 },
    { "zytronic",       TV_ZYTRONIC,      TV_FF_IRQ_ALWAYS,                0, 0x03ff, 0, 0x03ff, 0,    5,   0, 5 },
    { "tc45",           TV_TC45,          0,                               0, 0x0fff, 0, 0x0fff, 0,    5,   0, 5 },
    { "nexio",          TV_NEXIO,         TV_FF_BULK | TV_FF_IRQ_ALWAYS | TV_FF_DYNRANGE,
                                                                           0, 0,      0, 0,      0,    1024, 0, 1 },
    { "elo",            TV_ELO,           TV_FF_PRESSURE,                  0, 0x0fff, 0, 0x0fff, 0xff, 8,   0, 7 }
};

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

const struct tv_family *tv_find(const char *name)
{
    int i;
    if (!name) return NULL;
    for (i = 0; i < TV_NFAMILIES; i++)
        if (same(families[i].name, name)) return &families[i];
    return NULL;
}

const struct tv_family *tv_family_of(int id)
{
    return id >= 0 && id < TV_NFAMILIES ? &families[id] : NULL;
}

void tv_reset(struct tv_state *s, const struct tv_family *f)
{
    int i;
    tw_u8 *z = (tw_u8 *)s;
    for (i = 0; i < (int)sizeof(*s); i++) z[i] = 0;
    s->f = f;
}

tw_u16 tv_scale(tw_u32 v, tw_u32 min, tw_u32 max)
{
    tw_u32 r, d;
    if (max <= min || v <= min) return 0;
    if (v >= max) return 0xFFFF;
    r = max - min;
    d = v - min;
    while (r > 0xFFFFUL) { r >>= 1; d >>= 1; }      /* keeps d * 65535 within 32 bits */
    if (!r) return 0;
    return (tw_u16)(d * 65535UL / r);
}

/* ---- the packet decoders: 1 a position report in s, 0 none (*_read_data) ---- */

static tw_u32 be16(const tw_u8 *p) { return ((tw_u32)p[0] << 8) | p[1]; }

/* e2i_read_data */
static int rd_e2i(struct tv_state *s, const tw_u8 *pkt)
{
    tw_s32 tmp = (tw_s32)(((tw_u32)pkt[0] << 8) | pkt[1]);
    s->x = ((tw_u32)pkt[2] << 8) | pkt[3];
    s->y = ((tw_u32)pkt[4] << 8) | pkt[5];
    tmp = tmp - 0xA000L;
    s->touch = (tw_u8)(tmp > 0);
    s->press = (tw_u32)(tmp > 0 ? tmp : 0);
    return 1;
}

/* egalax_read_data */
static int rd_egalax(struct tv_state *s, const tw_u8 *pkt, tw_u32 len)
{
    if ((pkt[0] & EGALAX_PKT_TYPE_MASK) != EGALAX_PKT_TYPE_REPT)
        return 0;
    if (len < 5) return 0;
    s->x = ((tw_u32)(pkt[3] & 0x0F) << 7) | (pkt[4] & 0x7F);
    s->y = ((tw_u32)(pkt[1] & 0x0F) << 7) | (pkt[2] & 0x7F);
    s->touch = (tw_u8)(pkt[0] & 0x01);
    return 1;
}

/* egalax_get_pkt_len */
static int len_egalax(const tw_u8 *buf, tw_u32 len)
{
    switch (buf[0] & EGALAX_PKT_TYPE_MASK) {
    case EGALAX_PKT_TYPE_REPT:
        return 5;
    case EGALAX_PKT_TYPE_DIAG:
        if (len < 2)
            return -1;
        return buf[1] + 2;
    }
    return 0;
}

/* etouch_read_data */
static int rd_etouch(struct tv_state *s, const tw_u8 *pkt, tw_u32 len)
{
    if ((pkt[0] & ETOUCH_PKT_TYPE_MASK) != ETOUCH_PKT_TYPE_REPT &&
        (pkt[0] & ETOUCH_PKT_TYPE_MASK) != ETOUCH_PKT_TYPE_REPT2)
        return 0;
    if (len < 5) return 0;
    s->x = ((tw_u32)(pkt[1] & 0x1F) << 7) | (pkt[2] & 0x7F);
    s->y = ((tw_u32)(pkt[3] & 0x1F) << 7) | (pkt[4] & 0x7F);
    s->touch = (tw_u8)(pkt[0] & 0x01);
    return 1;
}

/* etouch_get_pkt_len */
static int len_etouch(const tw_u8 *buf, tw_u32 len)
{
    switch (buf[0] & ETOUCH_PKT_TYPE_MASK) {
    case ETOUCH_PKT_TYPE_REPT:
    case ETOUCH_PKT_TYPE_REPT2:
        return 5;
    case ETOUCH_PKT_TYPE_DIAG:
        if (len < 2)
            return -1;
        return buf[1] + 2;
    }
    return 0;
}

/* panjit_read_data; tc45usb_read_data is the same */
static int rd_panjit(struct tv_state *s, const tw_u8 *pkt)
{
    s->x = ((tw_u32)(pkt[2] & 0x0F) << 8) | pkt[1];
    s->y = ((tw_u32)(pkt[4] & 0x0F) << 8) | pkt[3];
    s->touch = (tw_u8)(pkt[0] & 0x01);
    return 1;
}

/* mtouch_read_data, hwcalib_xy off: bytes 7 to 10, low byte first, 0 to 4000h */
static int rd_mtouch(struct tv_state *s, const tw_u8 *pkt)
{
    s->x = ((tw_u32)pkt[8] << 8) | pkt[7];
    s->y = ((tw_u32)pkt[10] << 8) | pkt[9];
    s->touch = (tw_u8)((pkt[2] & 0x40) ? 1 : 0);
    return 1;
}

/* itm_read_data: invalid X / Y while not touched; the lift is reported once with the last
   position, then nothing until touched again */
static int rd_itm(struct tv_state *s, const tw_u8 *pkt)
{
    int touch;
    s->press = ((tw_u32)(pkt[2] & 0x01) << 7) | (pkt[5] & 0x7F);
    touch = ~pkt[7] & 0x20;
    if (!touch) {
        if (s->touch) {
            s->touch = 0;
            return 1;
        }
        return 0;
    }
    s->x = ((tw_u32)(pkt[0] & 0x1F) << 7) | (pkt[3] & 0x7F);
    s->y = ((tw_u32)(pkt[1] & 0x1F) << 7) | (pkt[4] & 0x7F);
    s->touch = 1;
    return 1;
}

/* eturbo_read_data */
static int rd_eturbo(struct tv_state *s, const tw_u8 *pkt, tw_u32 len)
{
    unsigned int shift;
    if (!(pkt[0] & 0x80))
        return 0;
    if (len < 5) return 0;
    shift = (unsigned int)(6 - (pkt[0] & 0x03));
    s->x = (((tw_u32)pkt[3] << 7) | pkt[4]) >> shift;
    s->y = (((tw_u32)pkt[1] << 7) | pkt[2]) >> shift;
    s->touch = (tw_u8)((pkt[0] & 0x10) ? 1 : 0);
    return 1;
}

/* eturbo_get_pkt_len */
static int len_eturbo(const tw_u8 *buf, tw_u32 len)
{
    (void)len;
    if (buf[0] & 0x80)
        return 5;
    if (buf[0] == 0x01)
        return 3;
    return 0;
}

/* gunze_read_data */
static int rd_gunze(struct tv_state *s, const tw_u8 *pkt)
{
    if (!(pkt[0] & 0x80) || ((pkt[1] | pkt[2] | pkt[3]) & 0x80))
        return 0;
    s->x = ((tw_u32)(pkt[0] & 0x1F) << 7) | (pkt[2] & 0x7F);
    s->y = ((tw_u32)(pkt[1] & 0x1F) << 7) | (pkt[3] & 0x7F);
    s->touch = (tw_u8)((pkt[0] & 0x20) ? 1 : 0);
    return 1;
}

/* dmc_tsc10_read_data */
static int rd_dmc(struct tv_state *s, const tw_u8 *pkt)
{
    s->x = ((tw_u32)(pkt[2] & 0x03) << 8) | pkt[1];
    s->y = ((tw_u32)(pkt[4] & 0x03) << 8) | pkt[3];
    s->touch = (tw_u8)(pkt[0] & 0x01);
    return 1;
}

/* irtouch_read_data (both ranges) */
static int rd_irtouch(struct tv_state *s, const tw_u8 *pkt)
{
    s->x = ((tw_u32)pkt[3] << 8) | pkt[2];
    s->y = ((tw_u32)pkt[5] << 8) | pkt[4];
    s->touch = (tw_u8)((pkt[1] & 0x03) ? 1 : 0);
    return 1;
}

/* idealtek_get_pkt_len */
static int len_idealtek(const tw_u8 *buf, tw_u32 len)
{
    if (buf[0] & 0x80)
        return 5;
    if (buf[0] == 0x01)
        return (int)len;
    return 0;
}

/* idealtek_read_data */
static int rd_idealtek(struct tv_state *s, const tw_u8 *pkt, tw_u32 len)
{
    switch (pkt[0] & 0x98) {
    case 0x88:
        /* touch data in IdealTEK mode */
        if (len < 5) return 0;
        s->x = ((tw_u32)pkt[1] << 5) | (pkt[2] >> 2);
        s->y = ((tw_u32)pkt[3] << 5) | (pkt[4] >> 2);
        s->touch = (tw_u8)((pkt[0] & 0x40) ? 1 : 0);
        return 1;
    case 0x98:
        /* touch data in MT emulation mode */
        if (len < 5) return 0;
        s->x = ((tw_u32)pkt[2] << 5) | (pkt[1] >> 2);
        s->y = ((tw_u32)pkt[4] << 5) | (pkt[3] >> 2);
        s->touch = (tw_u8)((pkt[0] & 0x40) ? 1 : 0);
        return 1;
    default:
        return 0;
    }
}

/* general_touch_read_data */
static int rd_gtouch(struct tv_state *s, const tw_u8 *pkt)
{
    s->x = ((tw_u32)pkt[2] << 8) | pkt[1];
    s->y = ((tw_u32)pkt[4] << 8) | pkt[3];
    s->press = pkt[5] & 0xff;
    s->touch = (tw_u8)(pkt[0] & 0x01);
    return 1;
}

/* gotop_read_data */
static int rd_gotop(struct tv_state *s, const tw_u8 *pkt)
{
    s->x = ((tw_u32)(pkt[1] & 0x38) << 4) | pkt[2];
    s->y = ((tw_u32)(pkt[1] & 0x07) << 7) | pkt[3];
    s->touch = (tw_u8)(pkt[0] & 0x01);
    return 1;
}

/* jastec_read_data */
static int rd_jastec(struct tv_state *s, const tw_u8 *pkt)
{
    s->x = ((tw_u32)(pkt[0] & 0x3f) << 6) | (pkt[2] & 0x3f);
    s->y = ((tw_u32)(pkt[1] & 0x3f) << 6) | (pkt[3] & 0x3f);
    s->touch = (tw_u8)((pkt[0] & 0x40) >> 6);
    return 1;
}

/* zytronic_read_data: 3Ah command responses and unknown packets give nothing */
static int rd_zytronic(struct tv_state *s, const tw_u8 *pkt)
{
    switch (pkt[0]) {
    case 0xC0: /* down */
        s->x = (pkt[1] & 0x7f) | ((tw_u32)(pkt[2] & 0x07) << 7);
        s->y = (pkt[3] & 0x7f) | ((tw_u32)(pkt[4] & 0x07) << 7);
        s->touch = 1;
        return 1;
    case 0x80: /* up */
        s->x = (pkt[1] & 0x7f) | ((tw_u32)(pkt[2] & 0x07) << 7);
        s->y = (pkt[3] & 0x7f) | ((tw_u32)(pkt[4] & 0x07) << 7);
        s->touch = 0;
        return 1;
    }
    return 0;
}

/* nexio_read_data: the state of the IR sensors on X and Y, one "darkness" byte (0 - 100)
   per element; the first run above the threshold on each axis is the touch. The range is
   0 - 2 * x_len (y_len), set by the first whole touch packet. Every touch packet asks for an
   acknowledgement (s->ack). Only the bytes of the read are looked at. */
static int rd_nexio(struct tv_state *s, const tw_u8 *pkt, tw_u32 len)
{
    tw_u32 data_len, x_len, y_len, xl, dl;
    tw_s32 x, y, begin_x, begin_y, end_x, end_y, w, h;
    const tw_u8 *data;

    /* got touch data? */
    if ((pkt[0] & 0xe0) != 0xe0)
        return 0;
    if (len < NEXIO_HDR) { s->dropped++; return 0; }
    data_len = be16(pkt + 1);
    x_len = be16(pkt + 3);
    y_len = be16(pkt + 5);
    if (data_len > 0xff)
        data_len -= 0x100;
    if (x_len > 0xff)
        x_len -= 0x80;

    s->ack = 1;                                 /* send ACK */

    /* A read that ends inside the payload is not decoded and sets no range: Linux reads a
       1024-byte buffer whatever arrived, and would latch the range of a cut packet. */
    if (data_len > len - NEXIO_HDR) { s->dropped++; return 0; }
    /* Nor does a packet without both axes inside its data: a zero length would set a range of
       0 (Linux latches it and every later position on that axis is 0). */
    if (!x_len || !y_len || x_len + y_len > data_len) { s->dropped++; return 0; }

    if (!s->dxmax) {
        s->dxmax = 2 * x_len;
        s->dymax = 2 * y_len;
    }
    data = pkt + NEXIO_HDR;
    xl = x_len < len - NEXIO_HDR ? x_len : len - NEXIO_HDR;
    dl = data_len < len - NEXIO_HDR ? data_len : len - NEXIO_HDR;

    begin_x = end_x = begin_y = end_y = -1;
    for (x = 0; (tw_u32)x < xl; x++) {
        if (begin_x == -1 && data[x] > NEXIO_THRESHOLD) {
            begin_x = x;
            continue;
        }
        if (end_x == -1 && begin_x != -1 && data[x] < NEXIO_THRESHOLD) {
            end_x = x - 1;
            for (y = (tw_s32)x_len; (tw_u32)y < dl; y++) {
                if (begin_y == -1 && data[y] > NEXIO_THRESHOLD) {
                    begin_y = y - (tw_s32)x_len;
                    continue;
                }
                if (end_y == -1 && begin_y != -1 && data[y] < NEXIO_THRESHOLD) {
                    end_y = y - 1 - (tw_s32)x_len;
                    w = end_x - begin_x;
                    h = end_y - begin_y;
                    /* single touch */
                    s->x = (tw_u32)(2 * begin_x + w);
                    s->y = (tw_u32)(2 * begin_y + h);
                    s->touch = (tw_u8)(pkt[0] & 0x01);
                    return 1;
                }
            }
            begin_x = end_x = -1;
        }
    }
    /* A lift packet with no beam broken: release where the finger was last. */
    if (!(pkt[0] & 0x01) && s->touch) {
        s->touch = 0;
        return 1;
    }
    return 0;
}

/* elo_read_data */
static int rd_elo(struct tv_state *s, const tw_u8 *pkt)
{
    s->x = ((tw_u32)pkt[3] << 8) | pkt[2];
    s->y = ((tw_u32)pkt[5] << 8) | pkt[4];
    s->touch = (tw_u8)(pkt[6] > 0);
    s->press = pkt[6];
    return 1;
}

/* the family's read_data on one packet of len bytes; len >= the family's need for the
   single-packet families, any length for the multi-packet ones (their decoders check) */
static int read_data(struct tv_state *s, const tw_u8 *p, tw_u32 len)
{
    switch (s->f->id) {
    case TV_E2I:            return rd_e2i(s, p);
    case TV_EGALAX:         return rd_egalax(s, p, len);
    case TV_ETOUCH:         return rd_etouch(s, p, len);
    case TV_PANJIT:
    case TV_TC45:           return rd_panjit(s, p);
    case TV_MTOUCH:         return rd_mtouch(s, p);
    case TV_ITM:            return rd_itm(s, p);
    case TV_ETURBO:         return rd_eturbo(s, p, len);
    case TV_GUNZE:          return rd_gunze(s, p);
    case TV_DMC:            return rd_dmc(s, p);
    case TV_IRTOUCH:
    case TV_IRTOUCH_HIRES:  return rd_irtouch(s, p);
    case TV_IDEALTEK:       return rd_idealtek(s, p, len);
    case TV_GTOUCH:         return rd_gtouch(s, p);
    case TV_GOTOP:          return rd_gotop(s, p);
    case TV_JASTEC:         return rd_jastec(s, p);
    case TV_ZYTRONIC:       return rd_zytronic(s, p);
    case TV_NEXIO:          return rd_nexio(s, p, len);
    case TV_ELO:            return rd_elo(s, p);
    }
    return 0;
}

/* the family's get_pkt_len: > 0 the packet length, 0 skip one byte, < 0 that many bytes
   more are needed */
static int get_pkt_len(const struct tv_state *s, const tw_u8 *p, tw_u32 len)
{
    switch (s->f->id) {
    case TV_EGALAX:         return len_egalax(p, len);
    case TV_ETOUCH:         return len_etouch(p, len);
    case TV_ETURBO:         return len_eturbo(p, len);
    case TV_IDEALTEK:       return len_idealtek(p, len);
    }
    return 0;
}

struct sink {
    struct tw_frame *out;
    struct tv_sample *smp;          /* NULL: not wanted */
    int max, n;
};

/* usbtouch_process_pkt: the report as a frame */
static void process_pkt(struct tv_state *s, const tw_u8 *pkt, tw_u32 len, struct sink *k)
{
    const struct tv_family *f = s->f;
    struct tw_frame *fr;
    tw_u32 xmin, xmax, ymin, ymax;
    int i;
    tw_u8 *z;

    if (!read_data(s, pkt, len))
        return;
    s->packets++;
    if (k->n >= k->max) { s->lost++; return; }
    if (k->smp) {
        struct tv_sample *m = &k->smp[k->n];
        m->x = s->x;
        m->y = s->y;
        m->press = s->press;
        m->has_pressure = (tw_u8)((f->flags & TV_FF_PRESSURE) ? 1 : 0);
    }
    fr = &k->out[k->n++];
    z = (tw_u8 *)fr;
    for (i = 0; i < (int)sizeof(*fr); i++) z[i] = 0;
    fr->app = TW_APP_TOUCHSCREEN;
    if (!s->touch) return;                      /* lifted: no contact (twser.c) */
    if (f->flags & TV_FF_DYNRANGE) {
        xmin = 0; xmax = s->dxmax; ymin = 0; ymax = s->dymax;
    } else {
        xmin = f->xmin; xmax = f->xmax; ymin = f->ymin; ymax = f->ymax;
    }
    fr->n = 1;
    fr->c[0].id = 0;
    fr->c[0].flags = TW_CF_TIP | TW_CF_RANGE;
    fr->c[0].x = tv_scale(s->x, xmin, xmax);
    fr->c[0].y = tv_scale(s->y, ymin, ymax);
}

/* usbtouch_process_multi. Two changes keep it within the read and the buffer: the bytes
   taken from the read to learn a packet's size are counted once (Linux copies them again
   and resumes that many bytes late), and a packet the read does not complete stays in the
   buffer for the next read (Linux copies past the end of the read). A third: a packet of
   exactly rept bytes fits the buffer (Linux's ">= rept_size" tests flush it, and the rest of
   the read with it, though its buffer holds rept_size bytes). */
static void process_multi(struct tv_state *s, const tw_u8 *pkt, tw_u32 len, struct sink *k)
{
    const tw_u8 *buffer;
    tw_u32 pos, buf_len, used, rept, rem, i;
    int pkt_len;
    tw_s32 tmp;

    rept = s->f->rept_size;
    if (rept > TV_BUFMAX) rept = TV_BUFMAX;

    /* process buffer */
    if (s->buf_len) {
        /* try to get size */
        pkt_len = get_pkt_len(s, s->buf, s->buf_len);

        /* drop? */
        if (!pkt_len)
            goto out_flush_buf;

        used = 0;
        /* need to append -pkt_len bytes before able to get size */
        if (pkt_len < 0) {
            tw_u32 append = (tw_u32)-pkt_len;
            if (append > len)
                append = len;
            if (s->buf_len + append > rept)
                goto out_flush_buf;
            for (i = 0; i < append; i++) s->buf[s->buf_len + i] = pkt[i];
            s->buf_len = (tw_u16)(s->buf_len + append);
            used = append;

            pkt_len = get_pkt_len(s, s->buf, s->buf_len);
            if (pkt_len < 0)
                return;
            if (!pkt_len)
                goto out_flush_buf;
        }

        /* append */
        tmp = (tw_s32)pkt_len - (tw_s32)s->buf_len;
        if (tmp < 0 || s->buf_len + (tw_u32)tmp > rept)
            goto out_flush_buf;
        if ((tw_u32)tmp > len - used) {
            /* still not whole: keep it for the next read */
            for (i = 0; i < len - used; i++) s->buf[s->buf_len + i] = pkt[used + i];
            s->buf_len = (tw_u16)(s->buf_len + (len - used));
            return;
        }
        for (i = 0; i < (tw_u32)tmp; i++) s->buf[s->buf_len + i] = pkt[used + i];
        s->buf_len = 0;
        process_pkt(s, s->buf, (tw_u32)pkt_len, k);

        buffer = pkt + used + (tw_u32)tmp;
        buf_len = len - used - (tw_u32)tmp;
    } else {
        buffer = pkt;
        buf_len = len;
    }

    /* loop over the received packet, process */
    pos = 0;
    while (pos < buf_len) {
        /* get packet len */
        pkt_len = get_pkt_len(s, buffer + pos, buf_len - pos);

        /* unknown packet: skip one byte */
        if (!pkt_len) {
            pos++;
            continue;
        }

        /* full packet: process */
        if (pkt_len > 0 && (tw_u32)pkt_len <= buf_len - pos) {
            process_pkt(s, buffer + pos, (tw_u32)pkt_len, k);
        } else {
            /* incomplete packet: save in buffer */
            rem = buf_len - pos;
            if (rem > rept)
                goto out_flush_buf;
            for (i = 0; i < rem; i++) s->buf[i] = buffer[pos + i];
            s->buf_len = (tw_u16)rem;
            return;
        }
        pos += (tw_u32)pkt_len;
    }
    s->buf_len = 0;
    return;

out_flush_buf:
    s->buf_len = 0;
    s->dropped++;
}

int tv_input(struct tv_state *s, const tw_u8 *data, tw_u32 len, struct tw_frame *out,
             struct tv_sample *samples, int max)
{
    struct sink k;
    if (!s || !s->f || !data || !len) return 0;
    k.out = out;
    k.smp = samples;
    k.max = out ? max : 0;
    if (k.max < 0) k.max = 0;
    k.n = 0;
    if (s->f->multi) {
        process_multi(s, data, len, &k);
    } else {
        if (len < s->f->need) { s->dropped++; return 0; }
        if (len > s->f->rept_size) len = s->f->rept_size;
        process_pkt(s, data, len, &k);
    }
    return k.n;
}
