/*
 * twhid.c - HID report descriptor parser for digitizers and the frame assembly of multitouch
 * reports, as Linux's hid-multitouch does it:
 *   - application collections Touch Screen (0Dh:04h), Touch Pad (05h), Pen (02h),
 *     Digitizer (01h) and the Mouse / Pointer collection of a device in mouse mode
 *   - one contact per Finger logical collection (0Dh:22h); fields of a further contact
 *     outside such collections start a new contact
 *   - Contact Count (54h): hybrid mode, a frame in several reports (the count in the first)
 *   - features: Contact Count Maximum (55h), Device Mode / Input Mode (52h) and Device
 *     Identifier (53h) of the Device Configuration collection (0Eh), Surface / Button Switch
 *     (57h, 58h) of touch pads
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#include "twcore.h"

#define U(p, u) (((tw_u32)(p) << 16) | (u))

static void field_none(struct tw_field *f)
{
    f->off = -1;
    f->size = 0;
    f->sign = 0;
    f->lmin = f->lmax = 0;
}

static void clear(void *p, unsigned n)
{
    tw_u8 *b = (tw_u8 *)p;
    while (n--) *b++ = 0;
}

static void digi_init(struct tw_digi *d)
{
    int i;
    clear(d, sizeof(*d));
    for (i = 0; i < TW_MAXSLOTS; i++) {
        struct tw_slot *s = &d->s[i];
        field_none(&s->tip); field_none(&s->range); field_none(&s->conf); field_none(&s->id);
        field_none(&s->x); field_none(&s->y); field_none(&s->w); field_none(&s->h); field_none(&s->press);
    }
    field_none(&d->count);
    field_none(&d->scan);
    field_none(&d->btn[0]); field_none(&d->btn[1]); field_none(&d->btn[2]);
    field_none(&d->wheel);
}

tw_s32 tw_hid_get(const tw_u8 *r, tw_u32 len, const struct tw_field *f)
{
    tw_u32 v = 0, i;
    if (f->off < 0 || f->size == 0) return 0;
    if (f->size >= 8 && !(f->off & 7) && !(f->size & 7)) {
        tw_u32 o = (tw_u32)f->off >> 3, nb = f->size >> 3;
        if (nb > 4) nb = 4;
        for (i = 0; i < nb && o + i < len; i++) v |= (tw_u32)r[o + i] << (8 * i);
    } else {
        for (i = 0; i < f->size && i < 32; i++) {
            tw_u32 bit = (tw_u32)f->off + i;
            if ((bit >> 3) >= len) break;
            if (r[bit >> 3] & (1 << (bit & 7))) v |= 1UL << i;
        }
    }
    if (f->sign && f->size < 32 && (v & (1UL << (f->size - 1)))) v |= ~((1UL << f->size) - 1);
    return (tw_s32)v;
}

/* a field value scaled to 0 - 65535 of its logical range */
static tw_u16 scale(const tw_u8 *r, tw_u32 len, const struct tw_field *f)
{
    tw_s32 v = tw_hid_get(r, len, f);
    tw_u32 range, x;
    int sh = 0;
    if (f->lmax <= f->lmin) {
        /* no usable range: the field's bits */
        if (f->size >= 16) return (tw_u16)(v >> (f->size - 16));
        return (tw_u16)((tw_u32)v << (16 - f->size));
    }
    if (v < f->lmin) v = f->lmin;
    if (v > f->lmax) v = f->lmax;
    range = (tw_u32)(f->lmax - f->lmin);
    x = (tw_u32)(v - f->lmin);
    while (range > 0xFFFFUL) { range >>= 1; x >>= 1; sh++; }
    if (!range) return 0;
    return (tw_u16)(x * 65535UL / range);
}

static int feat_slot(struct tw_hid *h, tw_u8 id)
{
    int i;
    for (i = 0; i < h->nfeat; i++) if (h->feat_id[i] == id) return i;
    if (h->nfeat >= TW_MAXFEAT) return -1;
    h->feat_id[h->nfeat] = id;
    h->feat_bits[h->nfeat] = 0;
    return h->nfeat++;
}

struct gstate {
    tw_u32 page, rsize, rcount;
    tw_s32 lmin, lmax;
    tw_u8  id;
};

#define MAXUS   16

/* Skip gaps in Usage Minimum/Maximum ranges without walking their fields. */
static tw_u32 next_usage(tw_u32 u, int feature)
{
    static const tw_u32 inputs[] = {
        U(1, 0x30), U(1, 0x31), U(1, 0x38), U(9, 1), U(9, 2), U(9, 3),
        U(0x0D, 0x30), U(0x0D, 0x32), U(0x0D, 0x3C), U(0x0D, 0x42),
        U(0x0D, 0x44), U(0x0D, 0x45), U(0x0D, 0x47), U(0x0D, 0x48),
        U(0x0D, 0x49), U(0x0D, 0x51), U(0x0D, 0x54), U(0x0D, 0x56)
    };
    static const tw_u32 features[] = {
        U(0x0D, 0x52), U(0x0D, 0x53), U(0x0D, 0x55), U(0x0D, 0x57), U(0x0D, 0x58)
    };
    const tw_u32 *p = feature ? features : inputs;
    unsigned n = feature ? sizeof(features) / sizeof(*p) : sizeof(inputs) / sizeof(*p);
    while (n-- != 0) {
        if (*p >= u) return *p;
        p++;
    }
    return 0;
}

int tw_hid_parse(struct tw_hid *h, const tw_u8 *p, int n)
{
    struct gstate g, stack[4];
    int sp = 0;
    tw_u32 us[MAXUS], umin = 0, umax = 0;
    int nus = 0, hasmin = 0;
    int depth = 0, appdepth = -1, fingdepth = -1, cfgdepth = -1;
    int cur = -1;                   /* the digitizer of the current application collection */
    int finger = -1;                /* the contact of the current Finger collection */
    int implicit = 0;               /* contacts outside Finger collections */
    int cfgapp = 0, pad = 0;
    tw_u16 inbits[TW_MAXDIGI];
    int i;
    clear(h, sizeof(*h));
    clear(&g, sizeof(g));
    for (i = 0; i < TW_MAXDIGI; i++) { digi_init(&h->d[i]); inbits[i] = 0; }
    field_none(&h->maxc); field_none(&h->mode); field_none(&h->devid);
    field_none(&h->surf); field_none(&h->bsw);
    while (n > 0) {
        tw_u8 b = *p++;
        tw_u32 sz = b & 3, v = 0, k;
        tw_s32 sv;
        tw_u8 tag = (tw_u8)(b >> 4), type = (tw_u8)((b >> 2) & 3);
        n--;
        if (b == 0xFE) {                        /* long item */
            if (n < 2) break;
            k = p[0];
            p += 2 + k; n -= 2 + (int)k;
            continue;
        }
        if (sz == 3) sz = 4;
        if ((int)sz > n) break;
        for (k = 0; k < sz; k++) v |= (tw_u32)p[k] << (8 * k);
        sv = (tw_s32)v;
        if (sz == 1 && (v & 0x80)) sv = (tw_s32)(v | 0xFFFFFF00UL);
        if (sz == 2 && (v & 0x8000)) sv = (tw_s32)(v | 0xFFFF0000UL);
        p += sz; n -= (int)sz;
        if (type == 1) {                        /* global */
            switch (tag) {
            case 0: g.page = v; break;
            case 1: g.lmin = sv; break;
            case 2: g.lmax = sv; break;
            case 7: g.rsize = v; break;
            case 8: g.id = (tw_u8)v; h->anyid = 1; break;
            case 9: g.rcount = v; break;
            case 10: if (sp < 4) stack[sp++] = g; break;
            case 11: if (sp > 0) g = stack[--sp]; break;
            }
            /* a logical maximum that only fits unsigned (an 8-bit FFh with minimum 0) */
            if (tag == 2 && g.lmax < g.lmin && sz < 4) g.lmax = (tw_s32)v;
            continue;
        }
        if (type == 2) {                        /* local */
            tw_u32 u = (sz == 4) ? v : U(g.page, v);
            if (tag == 0 && nus < MAXUS) us[nus++] = u;
            if (tag == 1) { umin = u; hasmin = 1; }
            if (tag == 2) umax = u;
            continue;
        }
        if (type != 0) continue;
        /* main items */
        if (tag == 0x0A) {                      /* collection */
            tw_u32 cu = nus ? us[0] : 0;
            if (depth == 0 && v == 1) {
                int app = TW_APP_NONE;
                if (cu == U(0x0D, 0x04)) app = TW_APP_TOUCHSCREEN;
                else if (cu == U(0x0D, 0x05)) app = TW_APP_TOUCHPAD;
                else if (cu == U(0x0D, 0x02) || cu == U(0x0D, 0x01)) app = TW_APP_PEN;
                else if (cu == U(0x01, 0x02) || cu == U(0x01, 0x01)) app = TW_APP_MOUSE;
                cfgapp = cu == U(0x0D, 0x0E);
                if (cfgapp) cfgdepth = depth;
                cur = -1;
                if (app != TW_APP_NONE && h->ndigi < TW_MAXDIGI) {
                    cur = h->ndigi++;
                    h->d[cur].app = (tw_u8)app;
                    if (app == TW_APP_TOUCHPAD) pad = 1;
                }
                appdepth = depth;
                implicit = 0;
                finger = -1;
            } else if (cu == U(0x0D, 0x22) && cur >= 0) {   /* a finger */
                struct tw_digi *d = &h->d[cur];
                finger = d->nslots < TW_MAXSLOTS ? d->nslots : -1;
                if (finger >= 0) d->nslots++;
                fingdepth = depth;
            }
            depth++;
        } else if (tag == 0x0C) {               /* end collection */
            if (depth > 0) depth--;
            if (depth == fingdepth) { finger = -1; fingdepth = -1; }
            if (depth == appdepth) { cur = -1; appdepth = -1; }
            if (depth == cfgdepth) { cfgapp = 0; cfgdepth = -1; }
        } else if (tag == 0x08 || tag == 0x09 || tag == 0x0B) { /* input, output, feature */
            tw_u32 f, base = 0, bits;
            int feature = tag == 0x0B, tracked = 0;
            int fs = feature ? feat_slot(h, g.id) : -1;
            struct tw_digi *d = cur >= 0 ? &h->d[cur] : NULL;
            tw_u16 *ib = cur >= 0 ? &inbits[cur] : NULL;
            if (fs >= 0) {
                base = h->feat_bits[fs];
                tracked = 1;
            }
            if (tag == 0x08 && d) {
                if (!d->repid && g.id) d->repid = g.id;
                if (g.id == d->repid) {
                    base = *ib;
                    tracked = 1;
                }
            }
            /* HID 1.11 section 6.2.2: check the total before multiplying. */
            if (tracked && g.rcount && g.rsize > (0xFFFFUL - base) / g.rcount) return 0;
            bits = tracked ? g.rsize * g.rcount : 0;
            /* Padding, Input arrays and unmapped usages only advance the length. */
            for (f = 0; f < g.rcount && g.rsize && tracked && !(v & 1) &&
                 (nus || hasmin) && (feature || (v & 2)); f++) {
                tw_u32 u, repeat;
                struct tw_field fld;
                if (nus) {
                    repeat = (tw_u32)nus - 1;
                    u = us[f < repeat ? f : repeat];
                    if (next_usage(u, feature) != u) {
                        if (f >= repeat) break;
                        continue;
                    }
                } else {
                    repeat = umax ? (umax >= umin ? umax - umin : 0) : 0xFFFFFFFFUL;
                    if (f >= repeat) {
                        u = umax;
                        if (next_usage(u, feature) != u) break;
                    } else {
                        if (f > 0xFFFFFFFFUL - umin) break;
                        u = next_usage(umin + f, feature);
                        if (!u || (umax && u > umax)) break;
                        f = u - umin;
                        if (f >= g.rcount) break;
                    }
                }
                /* A repeated usage fills at most one field per slot. A repeated item
                 * of one report item overwrites its field with the last occurrence;
                 * a later item with the same usage in the Finger keeps the first
                 * (the touch point, not the contact region).
                 */
                if (f > repeat && (feature || d->app == TW_APP_MOUSE)) break;
                /* The total is unsigned, but stored field offsets are signed. */
                if (base + f * g.rsize > 0x7FFFUL) break;
                if (f >= repeat && f - repeat >= TW_MAXSLOTS) {
                    if (finger < 0) break;
                    f = g.rcount - 1;
                    /* Skip a last occurrence the offset table cannot hold. */
                    if (base + f * g.rsize > 0x7FFFUL) break;
                }
                fld.off = (tw_s16)(base + f * g.rsize);
                fld.size = (tw_u8)(g.rsize > 32 ? 32 : g.rsize);
                fld.sign = g.lmin < 0;
                fld.lmin = g.lmin;
                fld.lmax = g.lmax;
                if (!u) continue;
                if (tag == 0x0B) {
                    if (u == U(0x0D, 0x55) && h->maxc.off < 0) { h->maxc = fld; h->maxc_id = g.id; }
                    else if (u == U(0x0D, 0x52) && h->mode.off < 0 && (cfgapp || pad)) { h->mode = fld; h->mode_id = g.id; }
                    else if (u == U(0x0D, 0x53) && h->devid.off < 0 && cfgapp) { h->devid = fld; h->devid_id = g.id; }
                    else if (u == U(0x0D, 0x57) && h->surf.off < 0) { h->surf = fld; h->sel_id = g.id; }
                    else if (u == U(0x0D, 0x58) && h->bsw.off < 0) { h->bsw = fld; h->sel_id = g.id; }
                    continue;
                }
                if (u == U(0x0D, 0x54)) { if (d->count.off < 0) d->count = fld; continue; }
                if (u == U(0x0D, 0x56)) { if (d->scan.off < 0) d->scan = fld; continue; }
                if (d->app == TW_APP_MOUSE || (d->app == TW_APP_TOUCHPAD && (u >> 16) == 9)) {
                    if ((u >> 16) == 9 && (u & 0xFFFF) >= 1 && (u & 0xFFFF) <= 3) {
                        if (d->btn[(u & 0xFFFF) - 1].off < 0) d->btn[(u & 0xFFFF) - 1] = fld;
                        continue;
                    }
                    if (d->app == TW_APP_MOUSE) {
                        if (u == U(0x01, 0x30) && d->s[0].x.off < 0) { d->s[0].x = fld; d->rel = (v & 4) != 0; }
                        else if (u == U(0x01, 0x31) && d->s[0].y.off < 0) d->s[0].y = fld;
                        else if (u == U(0x01, 0x38) && d->wheel.off < 0) d->wheel = fld;
                        if (!d->nslots) d->nslots = 1;
                        continue;
                    }
                }
                if (d->app == TW_APP_PEN) {
                    if (u == U(0x0D, 0x44) && d->btn[0].off < 0) { d->btn[0] = fld; continue; }
                    if (u == U(0x0D, 0x45) && d->btn[1].off < 0) { d->btn[1] = fld; continue; }
                    if (u == U(0x0D, 0x3C) && d->btn[2].off < 0) { d->btn[2] = fld; continue; }
                }
                {
                    struct tw_field *t = NULL;
                    struct tw_slot *s;
                    int si = finger;
                    if (si < 0) {
                        /* no Finger collection: one contact after the other */
                        if (implicit >= TW_MAXSLOTS) continue;
                        si = implicit;
                    }
                    s = &d->s[si];
                    switch (u) {
                    case U(0x0D, 0x42): t = &s->tip; break;
                    case U(0x0D, 0x32): t = &s->range; break;
                    case U(0x0D, 0x47): t = &s->conf; break;
                    case U(0x0D, 0x51): t = &s->id; break;
                    case U(0x01, 0x30): t = &s->x; break;
                    case U(0x01, 0x31): t = &s->y; break;
                    case U(0x0D, 0x48): t = &s->w; break;
                    case U(0x0D, 0x49): t = &s->h; break;
                    case U(0x0D, 0x30): t = &s->press; break;
                    }
                    if (!t) continue;
                    if (finger >= 0 && t->off >= 0 && ((tw_u32)t->off < (tw_u32)base || f <= repeat || (repeat < g.rcount && (tw_u32)t->off < (tw_u32)base + repeat * g.rsize))) continue; /* FIRST-WINS: a later item with the same usage, or a listed (not count-repeated) usage seen again, is the contact region, not the touch point */
                    if (finger < 0 && t->off >= 0) {
                        /* this contact has the field already: the next contact */
                        if (implicit + 1 >= TW_MAXSLOTS) continue;
                        implicit++;
                        s = &d->s[implicit];
                        t = (struct tw_field *)((tw_u8 *)s + ((tw_u8 *)t - (tw_u8 *)&d->s[implicit - 1]));
                    }
                    *t = fld;
                    if (finger < 0 && d->nslots < implicit + 1) d->nslots = (tw_u8)(implicit + 1);
                }
            }
            if (fs >= 0) h->feat_bits[fs] = (tw_u16)(base + bits);
            if (tag == 0x08 && tracked) *ib = (tw_u16)(base + bits);
        }
        if (tag == 0x08 || tag == 0x09 || tag == 0x0B || tag == 0x0A || tag == 0x0C) {
            nus = 0; umin = umax = 0; hasmin = 0;
        }
    }
    /* collections without position fields are dropped */
    {
        int k = 0;
        for (i = 0; i < h->ndigi; i++) {
            struct tw_digi *d = &h->d[i];
            int ok = d->s[0].x.off >= 0 && d->s[0].y.off >= 0;
            int j;
            if (!ok) continue;
            /* contacts without a position (a declared but unused finger) */
            for (j = 0; j < d->nslots; j++)
                if (d->s[j].x.off < 0 || d->s[j].y.off < 0) break;
            d->nslots = (tw_u8)j;
            d->inbits = inbits[i];
            if (k != i) h->d[k] = *d;
            k++;
        }
        h->ndigi = k;
    }
    return h->ndigi;
}

int tw_hid_find(const struct tw_hid *h, int app)
{
    int i;
    for (i = 0; i < h->ndigi; i++) if (h->d[i].app == app) return i;
    return -1;
}

int tw_hid_is_touch(const struct tw_hid *h)
{
    return tw_hid_find(h, TW_APP_TOUCHSCREEN) >= 0 || tw_hid_find(h, TW_APP_PEN) >= 0 ||
           tw_hid_find(h, TW_APP_TOUCHPAD) >= 0;
}

int tw_hid_feature_len(const struct tw_hid *h, tw_u8 id)
{
    int i;
    for (i = 0; i < h->nfeat; i++)
        if (h->feat_id[i] == id) return (h->feat_bits[i] + 7UL) / 8 + (h->anyid ? 1 : 0);
    return 0;
}

static void put_bits(tw_u8 *r, const struct tw_field *f, tw_u32 v)
{
    tw_u32 i;
    for (i = 0; i < f->size && i < 32; i++) {
        tw_u32 bit = (tw_u32)f->off + i;
        if (v & (1UL << i)) r[bit >> 3] |= (tw_u8)(1 << (bit & 7));
        else r[bit >> 3] &= (tw_u8)~(1 << (bit & 7));
    }
}

static int build(const struct tw_hid *h, tw_u8 id, tw_u8 *buf, int max)
{
    int n = tw_hid_feature_len(h, id), i;
    if (n <= 0 || n > max) return 0;
    for (i = 0; i < n; i++) buf[i] = 0;
    if (h->anyid) buf[0] = id;
    return n;
}

int tw_hid_mode_report(const struct tw_hid *h, int mode, tw_u8 *buf, int max)
{
    int n;
    if (h->mode.off < 0) return 0;
    n = build(h, h->mode_id, buf, max);
    if (!n) return 0;
    put_bits(buf + (h->anyid ? 1 : 0), &h->mode, (tw_u32)mode);
    /* Device Identifier: 0, the first (only) device of the interface */
    return n;
}

int tw_hid_select_report(const struct tw_hid *h, tw_u8 *buf, int max)
{
    int n;
    if (h->surf.off < 0 && h->bsw.off < 0) return 0;
    n = build(h, h->sel_id, buf, max);
    if (!n) return 0;
    if (h->surf.off >= 0) put_bits(buf + (h->anyid ? 1 : 0), &h->surf, 1);
    if (h->bsw.off >= 0) put_bits(buf + (h->anyid ? 1 : 0), &h->bsw, 1);
    return n;
}

int tw_hid_maxc_value(const struct tw_hid *h, const tw_u8 *rep, int len)
{
    tw_s32 v;
    if (h->maxc.off < 0 || len <= 0) return 0;
    if (h->anyid) {
        if (rep[0] != h->maxc_id) return 0;
        rep++;
        len--;
    }
    v = tw_hid_get(rep, (tw_u32)len, &h->maxc);
    /* a 4-bit field of 0: 15 contacts, as the Windows 8 rules have it */
    if (v <= 0 && h->maxc.size == 4) v = 15;
    return v > 0 && v < 256 ? (int)v : 0;
}

int tw_hid_collection(const struct tw_hid *h, tw_u8 id)
{
    int di;
    for (di = 0; di < h->ndigi; di++)
        if (!h->anyid || h->d[di].repid == id) return di;
    return -1;
}

void tw_hid_restart(struct tw_hid *h)
{
    clear(h->partial, sizeof(h->partial));
}

int tw_hid_input_epoch(struct tw_hid *h, const tw_u8 *r, tw_u32 len,
                       struct tw_frame *f, tw_u32 epoch, tw_u32 *frame_epoch)
{
    int di, k, slot0;
    struct tw_digi *d;
    struct tw_partial *partial;
    struct tw_frame *cur;
    tw_u8 id = 0;
    tw_s32 cc = -1;
    if (h->anyid) {
        if (!len) return 0;
        id = r[0];
        r++;
        len--;
    }
    di = tw_hid_collection(h, id);
    if (di < 0) return 0;
    d = &h->d[di];
    if (d->app == TW_APP_MOUSE) {
        if (frame_epoch) *frame_epoch = epoch;
        clear(f, sizeof(*f));
        f->app = TW_APP_MOUSE;
        f->rel = d->rel;
        for (k = 0; k < 3; k++) if (tw_hid_get(r, len, &d->btn[k])) f->buttons |= (tw_u8)(1 << k);
        if (d->rel) {
            struct tw_field fx = d->s[0].x, fy = d->s[0].y;
            fx.sign = fy.sign = 1;
            f->dx = (tw_s16)tw_hid_get(r, len, &fx);
            f->dy = (tw_s16)tw_hid_get(r, len, &fy);
        } else {
            f->n = 1;
            f->c[0].flags = (tw_u8)(f->buttons ? TW_CF_TIP | TW_CF_RANGE : TW_CF_RANGE);
            f->c[0].x = scale(r, len, &d->s[0].x);
            f->c[0].y = scale(r, len, &d->s[0].y);
        }
        if (d->wheel.off >= 0) {
            struct tw_field fw = d->wheel;
            fw.sign = 1;
            f->wheel = (tw_s16)tw_hid_get(r, len, &fw);
        }
        return 1;
    }
    /* Other collections can report between the packets of a hybrid frame. */
    partial = &h->partial[di];
    cur = &partial->frame;
    if (d->count.off >= 0) cc = tw_hid_get(r, len, &d->count);
    if (cc > 0 || partial->expect <= partial->got || cc < 0) {
        /* a new frame */
        clear(cur, sizeof(*cur));
        cur->app = d->app;
        partial->got = 0;
        partial->epoch = epoch;
        partial->expect = (tw_u8)(cc > 0 ? (cc > 64 ? 64 : cc) : (cc == 0 ? 0 : d->nslots));
    }
    if (partial->epoch != epoch) partial->epoch = 0;
    slot0 = partial->got;
    for (k = 0; k < d->nslots && (partial->expect == 0 || partial->got < partial->expect); k++) {
        const struct tw_slot *s = &d->s[k];
        struct tw_contact c;
        int tip, range;
        partial->got++;
        tip = s->tip.off >= 0 ? tw_hid_get(r, len, &s->tip) != 0 : -1;
        range = s->range.off >= 0 ? tw_hid_get(r, len, &s->range) != 0 : -1;
        if (tip < 0) tip = range < 0 ? 1 : range;
        if (range < 0) range = tip;
        c.flags = 0;
        if (tip) c.flags |= TW_CF_TIP;
        if (range) c.flags |= TW_CF_RANGE;
        if (s->conf.off >= 0 && !tw_hid_get(r, len, &s->conf)) c.flags |= TW_CF_NOCONF;
        if (d->app == TW_APP_PEN) {
            if (tw_hid_get(r, len, &d->btn[0])) c.flags |= TW_CF_BARREL;
            if (tw_hid_get(r, len, &d->btn[1]) || tw_hid_get(r, len, &d->btn[2])) c.flags |= TW_CF_ERASER;
        }
        c.id = (tw_u16)(s->id.off >= 0 ? tw_hid_get(r, len, &s->id) : slot0 + k);
        c.press = (tw_u8)(s->press.off >= 0 ? scale(r, len, &s->press) >> 8 : 0);
        c.x = scale(r, len, &s->x);
        c.y = scale(r, len, &s->y);
        c.w = s->w.off >= 0 ? scale(r, len, &s->w) : 0;
        c.h = s->h.off >= 0 ? scale(r, len, &s->h) : 0;
        /* Delivery filters palms, but capture still needs their physical level. */
        cur->physical_flags |= c.flags & TW_CF_ERASER;
        if (c.flags & (TW_CF_TIP | TW_CF_RANGE)) {
            cur->physical_flags |= c.flags;
            ++cur->physical_contacts;
        }
        if (!(c.flags & (TW_CF_TIP | TW_CF_RANGE)) || (c.flags & TW_CF_NOCONF)) continue;
        if (d->app != TW_APP_PEN && !(c.flags & TW_CF_TIP)) continue;
        if (cur->n < TW_MAXSLOTS) cur->c[cur->n++] = c;
    }
    if (d->app == TW_APP_TOUCHPAD)
        for (k = 0; k < 3; k++) if (tw_hid_get(r, len, &d->btn[k])) cur->buttons |= (tw_u8)(1 << k);
    if (partial->expect == 0 || partial->got >= partial->expect) {
        *f = *cur;
        if (frame_epoch) *frame_epoch = partial->epoch;
        partial->expect = partial->got = 0;
        return 1;
    }
    return 0;
}

int tw_hid_input(struct tw_hid *h, const tw_u8 *r, tw_u32 len, struct tw_frame *f)
{
    return tw_hid_input_epoch(h, r, len, f, 0, 0);
}
