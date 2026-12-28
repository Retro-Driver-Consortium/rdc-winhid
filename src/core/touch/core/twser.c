/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * twser.c - serial touch screen controllers: the packets of their RS-232 protocols turned into
 * single-touch frames for the gesture engine (press and hold, double tap, drag; one finger).
 *
 *   ELO      SmartSet 10-byte packets ("U", "T", status, X, Y, Z, checksum), 9600 baud:
 *            ELO 2700 IntelliTouch, 2500 / 2210 / 3000 controllers (Linux elo.c, ELO's SmartSet
 *            reference); 12-bit X / Y
 *   MTOUCH   MicroTouch / 3M "Format Tablet" 5-byte packets (sync bit 80h, touch bit 40h, 14-bit
 *            X / Y in 7-bit halves), 9600 baud (Linux mtouch.c)
 *   PENMOUNT PenMount 9000 5-byte packets (sync bit 80h, touch bit 40h, X / Y as hi * 128 + lo,
 *            10 bits), 19200 baud (Linux penmount.c)
 *   EGALAX   eGalax / TouchKit serial 5-byte packets (start bit 80h, touch bit 01h, the resolution
 *            in bits 1 - 2: 11 - 14 bits, X / Y in 7-bit halves), 9600 baud (Linux
 *            egalax_ts_serial.c)
 *   ELO6B    ELO legacy E281A-4002 6-byte packets (sync bits 11, 10, 01, 00 in bytes 0 - 3, 12-bit
 *            X / Y in 6-bit halves, byte 5 the pressure: 0 untouch), 9600 baud (Linux elo.c); a
 *            packet whose byte 4 is not 0 ends there and carries the position only
 *   ELO4B    ELO legacy E271-140 4-byte packets (bytes 0 - 3 of the 6-byte ones, touching only: the
 *            lift is the controller going quiet), 9600 baud (Linux elo.c)
 *   ELO3B    ELO legacy E261-280 3-byte packets (01h or 81h, X, Y; bit 7 of X untouch, 8-bit
 *            X / Y), 9600 baud (Linux elo.c)
 *   PENMOUNT6000  PenMount 6000 6-byte packets (30h, 70h touching; X / Y little-endian, 10 bits;
 *            checksum byte the complement of the sum of bytes 0 - 4), 19200 baud (Linux
 *            penmount.c)
 *   PENMOUNT3000  PenMount 3000 6-byte packets of two contacts (40h | slot, bits 4 - 5 active;
 *            X / Y little-endian, 11 bits; the 6000's checksum), 38400 baud (Linux penmount.c);
 *            the pointer is the contact that touched first, as Linux's pointer emulation has it
 *   AUTO     ELO's, eGalax's and MicroTouch's framing are tried on the bytes as they come (9600
 *            baud); the first one that decodes three good packets in a row is kept (PenMount's
 *            packets look like MicroTouch's, and the legacy ELO and the other PenMount packets
 *            cannot be told apart without risk: these are set by name)
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 *
 * The ELO legacy and PenMount 6000 / 3000 formats are ported from Linux v6.12
 * drivers/input/touchscreen/elo.c and penmount.c:
 *   Elo serial touchscreen driver
 *   Copyright (c) 2004 Vojtech Pavlik
 *   Penmount serial touchscreen driver
 *   Copyright (c) 2006 Rick Koch <n1gp@hotmail.com>
 *   Copyright (c) 2011 John Sung <penmount.touch@gmail.com>
 *   Based on ELO driver (drivers/input/touchscreen/elo.c)
 *   Copyright (c) 2004 Vojtech Pavlik
 */
#include "twcore.h"

static const char *const names[] = {
    "auto", "elo", "mtouch", "penmount", "egalax", "elo6b", "elo4b", "elo3b", "penmount6000",
    "penmount3000"
};
static const tw_u32 bauds[] = { 9600, 9600, 9600, 19200, 9600, 9600, 9600, 9600, 19200, 38400 };
/* AUTO's candidates, in the order they are tried */
static const tw_u8 candidates[] = { TW_SER_ELO, TW_SER_MTOUCH, TW_SER_EGALAX };

const char *tw_ser_name(int proto)
{
    return proto >= 0 && proto < TW_SER_N ? names[proto] : "?";
}

int tw_ser_proto(const char *name)
{
    int i;
    for (i = 0; i < TW_SER_N; i++)
        if (!tw_stricmp(names[i], name)) return i;
    return -1;
}

tw_u32 tw_ser_baud(int proto)
{
    return proto >= 0 && proto < TW_SER_N ? bauds[proto] : 9600;
}

static void slots_clear(struct tw_ser *s)
{
    s->act[0] = s->act[1] = 0;
    s->ptr = 0xFF;
}

void tw_ser_init(struct tw_ser *s, int proto)
{
    int i;
    s->proto = (tw_u8)(proto >= 0 && proto < TW_SER_N ? proto : TW_SER_AUTO);
    s->n = 0;
    s->down = 0;
    s->detected = 0;
    s->prefer = TW_SER_AUTO;
    s->heard = 0;
    s->good = 0;
    s->bad = 0;
    s->packets = 0;
    for (i = 0; i < TW_SER_N; i++) s->score[i] = 0;
    for (i = 0; i < 2; i++) s->sx[i] = s->sy[i] = 0;
    slots_clear(s);
}

static int candidate(int proto)
{
    int i;
    for (i = 0; i < (int)sizeof(candidates); i++)
        if (candidates[i] == proto) return 1;
    return 0;
}

void tw_ser_prefer(struct tw_ser *s, int proto)
{
    s->prefer = (tw_u8)(candidate(proto) ? proto : TW_SER_AUTO);
}

int tw_ser_remembered(int (*has)(void *ctx, int proto), void *ctx)
{
    int i, found = TW_SER_AUTO;
    for (i = 0; i < (int)sizeof(candidates); i++) {
        if (!has(ctx, candidates[i])) continue;
        if (found != TW_SER_AUTO) return TW_SER_AUTO;
        found = candidates[i];
    }
    return found;
}

static tw_u16 scale(tw_u32 v, int bits)
{
    tw_u32 max = (1UL << bits) - 1;
    if (v > max) v = max;
    return (tw_u16)(v * 65535UL / max);
}

/* the packet length of a protocol, its first byte is b (0: not a first byte); an ELO6B packet
   may end at 5 bytes (see tw_ser_byte) */
static int plen(int proto, tw_u8 b)
{
    switch (proto) {
    case TW_SER_ELO:      return b == 'U' ? 10 : 0;
    case TW_SER_MTOUCH:   return (b & 0xBF) == 0x80 ? 5 : 0;      /* 80h, C0h touching */
    case TW_SER_PENMOUNT: return (b & 0x80) ? 5 : 0;
    case TW_SER_EGALAX:   return (b & 0xF8) == 0x80 ? 5 : 0;      /* 1000 0rrt (5 bytes, no pressure) */
    case TW_SER_ELO6B:    return (b & 0xC0) == 0xC0 ? 6 : 0;
    case TW_SER_ELO4B:    return (b & 0xC0) == 0xC0 ? 4 : 0;
    case TW_SER_ELO3B:    return (b & 0x7F) == 0x01 ? 3 : 0;
    case TW_SER_PM6000:   return (b & 0xBF) == 0x30 ? 6 : 0;      /* 30h, 70h touching */
    case TW_SER_PM3000:   return (b & 0xCE) == 0x40 ? 6 : 0;      /* 01ss 000n: s active, n slot */
    }
    return 0;
}

/* PenMount 6000 / 3000: byte 5 is the complement of the sum of bytes 0 - 4 */
static int pm_sum_ok(const tw_u8 *p)
{
    unsigned total = 0;
    int i;
    for (i = 0; i < 5; i++) total += p[i];
    return p[5] == (tw_u8)~(total & 0xFF);
}

/* the legacy ELO sync bits of bytes 0 - 3 (11, 10, 01, 00) */
static int elo_legacy_ok(const tw_u8 *p)
{
    return (p[0] & 0xC0) == 0xC0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x40 &&
           !(p[3] & 0xC0);
}

/* one whole packet of proto, len bytes: 1 a touch report (*x, *y 0 - 65535, *t 1 touching, 0
   not, 2 touching as before), 0 another packet of the protocol, -1 not valid */
static int decode(int proto, const tw_u8 *p, int len, tw_u16 *x, tw_u16 *y, int *t)
{
    int i;
    tw_u8 sum;
    switch (proto) {
    case TW_SER_ELO:
        if (p[0] != 'U') return -1;
        sum = 0xAA;
        for (i = 0; i < 9; i++) sum = (tw_u8)(sum + p[i]);
        if (sum != p[9]) return -1;
        if (p[1] != 'T') return 0;                      /* an answer (ID, owner ...) */
        *x = scale((tw_u32)p[3] | ((tw_u32)p[4] << 8), 12);
        *y = scale((tw_u32)p[5] | ((tw_u32)p[6] << 8), 12);
        *t = !(p[2] & 0x04);                            /* status bit 2: untouch */
        return 1;
    case TW_SER_MTOUCH:
        for (i = 1; i < 5; i++) if (p[i] & 0x80) return -1;
        if ((p[0] & 0xBF) != 0x80) return -1;
        *x = scale((tw_u32)p[1] | ((tw_u32)p[2] << 7), 14);
        *y = scale((tw_u32)p[3] | ((tw_u32)p[4] << 7), 14);
        *t = (p[0] & 0x40) != 0;
        return 1;
    case TW_SER_PENMOUNT:
        for (i = 1; i < 5; i++) if (p[i] & 0x80) return -1;
        if (!(p[0] & 0x80)) return -1;
        *x = scale((tw_u32)p[1] * 128 + p[2], 10);
        *y = scale((tw_u32)p[3] * 128 + p[4], 10);
        *t = (p[0] & 0x40) != 0;
        return 1;
    case TW_SER_EGALAX: {
        int bits = 11 + ((p[0] >> 1) & 3);
        for (i = 1; i < 5; i++) if (p[i] & 0x80) return -1;
        if ((p[0] & 0xF8) != 0x80) return -1;
        *x = scale((((tw_u32)p[1] << 7) | p[2]) >> (14 - bits), bits);
        *y = scale((((tw_u32)p[3] << 7) | p[4]) >> (14 - bits), bits);
        *t = (p[0] & 0x01) != 0;
        return 1;
    }
    case TW_SER_ELO6B:
    case TW_SER_ELO4B:
        if (!elo_legacy_ok(p)) return -1;
        *x = scale(((tw_u32)(p[0] & 0x3F) << 6) | (p[1] & 0x3F), 12);
        *y = scale(((tw_u32)(p[2] & 0x3F) << 6) | (p[3] & 0x3F), 12);
        if (proto == TW_SER_ELO4B) *t = 1;              /* touching while it reports */
        else if (len == 5) *t = p[4] ? 2 : -1;          /* byte 4 not 0: the position only */
        else if (p[4]) *t = -1;
        else *t = (p[5] & 0xF0) ? 2 : p[5] != 0;        /* byte 5 the pressure, 0 untouch */
        return *t < 0 ? -1 : 1;
    case TW_SER_ELO3B:
        if ((p[0] & 0x7F) != 0x01) return -1;
        *x = scale(p[1], 8);
        *y = scale(p[2], 8);
        *t = !(p[1] & 0x80);                            /* bit 7 of X: untouch */
        return 1;
    case TW_SER_PM6000:
        if ((p[0] & 0xBF) != 0x30 || !pm_sum_ok(p)) return -1;
        *x = scale((tw_u32)p[2] * 256 + p[1], 10);
        *y = scale((tw_u32)p[4] * 256 + p[3], 10);
        *t = (p[0] & 0x40) != 0;
        return 1;
    case TW_SER_PM3000:
        if ((p[0] & 0xCE) != 0x40 || !pm_sum_ok(p)) return -1;
        *x = scale((tw_u32)p[2] * 256 + p[1], 11);
        *y = scale((tw_u32)p[4] * 256 + p[3], 11);
        *t = (p[0] & 0x30) != 0;                        /* this slot's contact is active */
        return 1;
    }
    return -1;
}

/* PenMount 3000: slot's contact is now x, y, t; the pointer (*x, *y, *t) is the active contact
   that touched first */
static void pm3000_pointer(struct tw_ser *s, int slot, tw_u16 *x, tw_u16 *y, int *t)
{
    s->act[slot] = (tw_u8)*t;
    s->sx[slot] = *x;
    s->sy[slot] = *y;
    if (s->ptr > 1 || !s->act[s->ptr])
        s->ptr = s->act[slot] ? (tw_u8)slot : s->act[slot ^ 1] ? (tw_u8)(slot ^ 1) : 0xFF;
    if (s->ptr > 1) { *x = s->x; *y = s->y; *t = 0; return; }
    *x = s->sx[s->ptr];
    *y = s->sy[s->ptr];
    *t = 1;
}

static void frame(struct tw_ser *s, struct tw_frame *f, tw_u16 x, tw_u16 y, int t);

/* The controller found before, when everything heard since the port opened is
 * whole packets of it, two at least, and the newest two touch: one can be a
 * piece of a packet the port opened in. A lift is not enough: the
 * candidates share first bytes of a lift. Bytes no candidate starts with are
 * skipped at the front; anything else leaves it to the three packets, as one
 * controller's packet can hold what reads as another's. */
static int preferred(struct tw_ser *s, struct tw_frame *f)
{
    int len = s->prefer == TW_SER_ELO ? 10 : 5, at = 0, t = 0, before = 0, i;
    tw_u16 x = 0, y = 0;

    if (s->heard != (tw_u32)s->n) return 0;
    for (; at < s->n; at++) {
        for (i = 0; i < (int)sizeof(candidates) && !plen(candidates[i], s->buf[at]); i++) ;
        if (i < (int)sizeof(candidates)) break;
    }
    if (s->n - at < 2 * len || (s->n - at) % len) return 0;
    for (; at < s->n; at += len)
        if (plen(s->prefer, s->buf[at]) != len ||
            (before = t, decode(s->prefer, s->buf + at, len, &x, &y, &t)) != 1)
            return 0;
    if (t != 1 || before != 1) return 0;
    s->proto = s->prefer;
    s->detected = 1;
    s->n = 0;
    s->good++;
    frame(s, f, x, y, t);
    return 1;
}

static void frame(struct tw_ser *s, struct tw_frame *f, tw_u16 x, tw_u16 y, int t)
{
    int i;
    tw_u8 *z = (tw_u8 *)f;
    for (i = 0; i < (int)sizeof(*f); i++) z[i] = 0;
    f->app = TW_APP_TOUCHSCREEN;
    if (t) {
        f->n = 1;
        f->c[0].id = 1;
        f->c[0].flags = TW_CF_TIP | TW_CF_RANGE;
        f->c[0].x = x;
        f->c[0].y = y;
    }
    s->down = (tw_u8)t;
    s->x = x;
    s->y = y;
    s->packets++;
}

/* auto: which protocol's framing fits the bytes kept in s->buf (n of them) */
static int autodetect(struct tw_ser *s)
{
    int c, p, k;
    for (c = 0; c < (int)sizeof(candidates); c++) {
        int good = 0, at = 0;
        p = candidates[c];
        while (at < s->n) {
            int l = plen(p, s->buf[at]);
            tw_u16 x, y;
            int t;
            if (!l) { at++; good = 0; continue; }
            if (at + l > s->n) break;
            if (decode(p, s->buf + at, l, &x, &y, &t) >= 0) { good++; at += l; }
            else { good = 0; at++; }
            if (good >= 3) break;
        }
        s->score[p] = (tw_u8)good;
    }
    for (c = 0, k = 0; c < (int)sizeof(candidates); c++)
        if (s->score[candidates[c]] >= 3) { k = candidates[c]; break; }
    return k;
}

int tw_ser_byte(struct tw_ser *s, tw_u8 b, struct tw_frame *f)
{
    tw_u16 x, y;
    int t, l, r;
    if (s->proto == TW_SER_AUTO) {
        /* keep the last bytes; three good packets of a protocol in them decide */
        if (s->n == (int)sizeof(s->buf)) {
            int i;
            for (i = 1; i < s->n; i++) s->buf[i - 1] = s->buf[i];
            s->n--;
        }
        s->buf[s->n++] = b;
        s->heard++;
        if (s->prefer && preferred(s, f)) return 1;
        r = autodetect(s);
        if (r) {
            s->proto = (tw_u8)r;
            s->n = 0;
            s->detected = 1;
        }
        return 0;
    }
    if (s->n == 0) {
        if (!plen(s->proto, b)) { s->bad++; return 0; }        /* out of step: until a first byte */
    }
    s->buf[s->n++] = b;
    l = plen(s->proto, s->buf[0]);
    if (s->proto == TW_SER_ELO6B && s->n >= 5 && s->buf[4]) l = 5; /* the position only */
    if (s->n < l) return 0;
    r = decode(s->proto, s->buf, l, &x, &y, &t);
    if (r < 0) {
        /* not a packet: maybe a first byte later in it */
        int i, k;
        s->bad++;
        for (i = 1; i < s->n && !plen(s->proto, s->buf[i]); i++) ;
        for (k = 0; i < s->n; i++, k++) s->buf[k] = s->buf[i];
        s->n = k;
        return 0;
    }
    if (s->proto == TW_SER_PM3000) pm3000_pointer(s, s->buf[0] & 1, &x, &y, &t);
    s->n = 0;
    s->good++;
    if (r == 0) return 0;
    if (t == 2) t = s->down;
    frame(s, f, x, y, t);
    return 1;
}

int tw_ser_quiet_lift(int proto)
{
    return proto == TW_SER_ELO4B;
}

/* the frame that lifts the finger when the controller went quiet while touching (a lost untouch
   packet; the ELO4B lift): 1 when *f is one */
int tw_ser_idle(struct tw_ser *s, struct tw_frame *f)
{
    if (!s->down) return 0;
    slots_clear(s);
    frame(s, f, s->x, s->y, 0);
    return 1;
}
