/*
 * twcfg.c - TOUCHWIN settings (names shared by SYSTEM.INI / WIN.INI on Windows 3.x and the
 * registry on Windows 95 / 98 / ME and NT), calibration math and small text helpers.
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#include <stdarg.h>
#include "twcore.h"
#include "calib.h"

void tw_config_default(struct tw_config *c)
{
    c->flags = TWF_DEFAULT;
    c->hold_ms = 900;
    c->twotap_ms = 350;
    c->tap_ms = 220;
    c->dbl_ms = 500;
    c->slop = 1000;
    c->dbl_slop = 2500;
    c->scroll_step = 2600;
    c->zoom_pct = 15;
    c->pad_speed = 1600;
    c->rotate = 0;
    c->swap = c->invx = c->invy = 0;
    c->xmin = c->ymin = 0;
    c->xmax = c->ymax = 65535;
    c->ctrl_hold = 0;
    c->tap3 = TWA_MIDDLE;
    c->tap4 = TWA_NONE;
    c->sw3[TWD_LEFT] = TWA_PREVAPP;
    c->sw3[TWD_RIGHT] = TWA_NEXTAPP;
    c->sw3[TWD_UP] = TWA_START;
    c->sw3[TWD_DOWN] = TWA_DESKTOP;
    c->sw4[TWD_LEFT] = TWA_BACK;
    c->sw4[TWD_RIGHT] = TWA_FORWARD;
    c->sw4[TWD_UP] = TWA_NONE;
    c->sw4[TWD_DOWN] = TWA_NONE;
}

const char *const tw_config_names[] = {
    "HoldTime", "TwoFingerTapTime", "TapTime", "DoubleTapTime", "TapSlop", "DoubleTapSlop",
    "ScrollStep", "ZoomStep", "PadSpeed", "Rotation", "SwapXY", "InvertX", "InvertY",
    "XMin", "XMax", "YMin", "YMax",
    "RightClickHold", "TwoFingerTap", "TwoFingerScroll", "PinchZoom", "NaturalScroll",
    "HorizontalScroll", "DoubleTapSnap", "Native", "PenHold", "MultiFinger", "Feedback",
    "ZoomCtrlHold",
    "ThreeFingerTap", "FourFingerTap",
    "ThreeFingerLeft", "ThreeFingerRight", "ThreeFingerUp", "ThreeFingerDown",
    "FourFingerLeft", "FourFingerRight", "FourFingerUp", "FourFingerDown",
    NULL
};

static const tw_u16 flagbits[] = {
    TWF_HOLD, TWF_TWOTAP, TWF_SCROLL, TWF_ZOOM, TWF_NATURAL, TWF_HSCROLL, TWF_DBLSNAP, TWF_NATIVE, TWF_PENHOLD,
    TWF_MULTI, TWF_FEEDBACK
};
#define FIRSTFLAG 17
#define NFLAGS (sizeof(flagbits) / sizeof(flagbits[0]))
#define ACTIONS ((int)(FIRSTFLAG + NFLAGS + 1)) /* ThreeFingerTap ... FourFingerDown: TWA_* */

static tw_u8 *action(struct tw_config *c, int k)
{
    if (k == 0) return &c->tap3;
    if (k == 1) return &c->tap4;
    if (k < 6) return &c->sw3[k - 2];
    return &c->sw4[k - 6];
}

/* ---- keys ---- */
static const tw_u8 usages[] = { 0, 0x2B, 0x29, 0x50, 0x4F, 0x52, 0x51, 0x07, 0x3D };
static const tw_u16 scans[] = { 0, 0x0F, 0x01, 0x14B, 0x14D, 0x148, 0x150, 0x20, 0x3E };
static const tw_u8 vks[] = { 0, 0x09, 0x1B, 0x25, 0x27, 0x26, 0x28, 0x44, 0x73 };

tw_u8 tw_key_usage(int k) { return (k > 0 && k <= TW_K_F4) ? usages[k] : 0; }
tw_u16 tw_key_scan(int k) { return (k > 0 && k <= TW_K_F4) ? scans[k] : 0; }
tw_u8 tw_key_vk(int k) { return (k > 0 && k <= TW_K_F4) ? vks[k] : 0; }
tw_u16 tw_mod_scan(int m)
{
    return m == TW_KEY_CTRL ? 0x1D : m == TW_KEY_SHIFT ? 0x2A : m == TW_KEY_ALT ? 0x38 : m == TW_KEY_WIN ? 0x15B : 0;
}
tw_u8 tw_mod_vk(int m)
{
    return m == TW_KEY_CTRL ? 0x11 : m == TW_KEY_SHIFT ? 0x10 : m == TW_KEY_ALT ? 0x12 : m == TW_KEY_WIN ? 0x5B : 0;
}

int tw_stricmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return x - y;
        if (!x) return 0;
    }
}

static tw_u16 clampu(tw_s32 v, tw_u16 lo, tw_u16 hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return (tw_u16)v;
}

int tw_config_set(struct tw_config *c, const char *name, tw_s32 v)
{
    int i;
    for (i = 0; tw_config_names[i]; i++)
        if (!tw_stricmp(tw_config_names[i], name)) break;
    if (!tw_config_names[i]) return 0;
    switch (i) {
    case 0: c->hold_ms = clampu(v, 200, 5000); break;
    case 1: c->twotap_ms = clampu(v, 50, 2000); break;
    case 2: c->tap_ms = clampu(v, 50, 2000); break;
    case 3: c->dbl_ms = clampu(v, 100, 2000); break;
    case 4: c->slop = clampu(v, 50, 20000); break;
    case 5: c->dbl_slop = clampu(v, 0, 20000); break;
    case 6: c->scroll_step = clampu(v, 200, 30000); break;
    case 7: c->zoom_pct = clampu(v, 2, 200); break;
    case 8: c->pad_speed = clampu(v, 100, 20000); break;
    case 9: c->rotate = (tw_u8)((v >= 90 ? v / 90 : v) & 3); break;
    case 10: c->swap = v != 0; break;
    case 11: c->invx = v != 0; break;
    case 12: c->invy = v != 0; break;
    case 13: c->xmin = clampu(v, 0, 65535); break;
    case 14: c->xmax = clampu(v, 0, 65535); break;
    case 15: c->ymin = clampu(v, 0, 65535); break;
    case 16: c->ymax = clampu(v, 0, 65535); break;
    case FIRSTFLAG + NFLAGS: c->ctrl_hold = clampu(v, 0, 10000); break;
    default:
        if (i >= ACTIONS) { *action(c, i - ACTIONS) = (tw_u8)clampu(v, 0, TWA_LAST); break; }
        if (v) c->flags |= flagbits[i - FIRSTFLAG];
        else c->flags &= (tw_u16)~flagbits[i - FIRSTFLAG];
        break;
    }
    return 1;
}

tw_s32 tw_config_get(const struct tw_config *c, const char *name)
{
    int i;
    for (i = 0; tw_config_names[i]; i++)
        if (!tw_stricmp(tw_config_names[i], name)) break;
    switch (i) {
    case 0: return c->hold_ms;
    case 1: return c->twotap_ms;
    case 2: return c->tap_ms;
    case 3: return c->dbl_ms;
    case 4: return c->slop;
    case 5: return c->dbl_slop;
    case 6: return c->scroll_step;
    case 7: return c->zoom_pct;
    case 8: return c->pad_speed;
    case 9: return c->rotate * 90L;
    case 10: return c->swap;
    case 11: return c->invx;
    case 12: return c->invy;
    case 13: return c->xmin;
    case 14: return c->xmax;
    case 15: return c->ymin;
    case 16: return c->ymax;
    case FIRSTFLAG + NFLAGS: return c->ctrl_hold;
    }
    if (!tw_config_names[i]) return -1;
    if (i >= ACTIONS) return *action((struct tw_config *)c, i - ACTIONS);
    return (c->flags & flagbits[i - FIRSTFLAG]) != 0;
}

int tw_cal_set_fit(struct tw_engine *e, const struct rdch_cal_record *record)
{
    rdch_u8 bytes[RDCH_CAL_BYTES];
    unsigned i;

    if (!record || (record->mode != 0 && record->mode != 2) ||
        !rdch_cal_encode(bytes, sizeof bytes, record))
        return 0;
    for (i = 0; i < 6; ++i)
        e->fit_q[i] = record->q[i];
    e->fit_mode = record->mode;
    return 1;
}

void tw_cal_map(struct tw_engine *e, tw_u16 *x, tw_u16 *y)
{
    if (e->fit_mode == 2) {
        struct rdch_cal_point source, mapped;

        e->st.rawx = source.x = *x;
        e->st.rawy = source.y = *y;
        rdch_cal_apply_affine(e->fit_q, source, &mapped);
        *x = mapped.x;
        *y = mapped.y;
        return;
    }

    tw_cal_orient(&e->cfg, x, y);
    e->st.rawx = *x;
    e->st.rawy = *y;
    tw_cal_scale(&e->cfg, x, y);
}

/* rotation (clockwise, the screen turned), axes swapped, inverted */
void tw_cal_orient(const struct tw_config *c, tw_u16 *px, tw_u16 *py)
{
    tw_u16 x = *px, y = *py, t;
    if (c->swap) { t = x; x = y; y = t; }
    if (c->invx) x = (tw_u16)(65535U - x);
    if (c->invy) y = (tw_u16)(65535U - y);
    switch (c->rotate & 3) {
    case 1: t = x; x = (tw_u16)(65535U - y); y = t; break;
    case 2: x = (tw_u16)(65535U - x); y = (tw_u16)(65535U - y); break;
    case 3: t = x; x = y; y = (tw_u16)(65535U - t); break;
    }
    *px = x;
    *py = y;
}

static int axis_fit_valid(tw_u16 lo, tw_u16 hi)
{
    return lo != hi;
}

int tw_cal_fit_valid(const struct tw_config *c)
{
    return axis_fit_valid(c->xmin, c->xmax) && axis_fit_valid(c->ymin, c->ymax);
}

static tw_u16 lin(tw_u16 v, tw_u16 lo, tw_u16 hi)
{
    tw_u32 r;
    if (!axis_fit_valid(lo, hi)) return v;
    if (hi > lo) {
        if (v <= lo) return 0;
        if (v >= hi) return 65535U;
        r = (tw_u32)(v - lo) * 65535UL / (tw_u32)(hi - lo);
    } else {                        /* a range given the other way round: inverted */
        if (v >= lo) return 0;
        if (v <= hi) return 65535U;
        r = (tw_u32)(lo - v) * 65535UL / (tw_u32)(lo - hi);
    }
    return (tw_u16)(r > 65535UL ? 65535UL : r);
}

void tw_cal_scale(const struct tw_config *c, tw_u16 *x, tw_u16 *y)
{
    *x = lin(*x, c->xmin, c->xmax);
    *y = lin(*y, c->ymin, c->ymax);
}

/* targets at inset and 65535 - inset on the screen, measured at r0 and r1: the raw values
   at the screen's edges, extrapolated */
static void edges(tw_u16 r0, tw_u16 r1, tw_u16 inset, tw_u16 *lo, tw_u16 *hi)
{
    tw_s32 span = (tw_s32)r1 - (tw_s32)r0;            /* raw units between the targets */
    tw_s32 sspan = 65535L - 2L * inset;               /* screen units between them */
    tw_s32 ext, l, h;
    if (sspan <= 0 || span == 0) { *lo = 0; *hi = 65535U; return; }
    /* raw units of the inset: span * inset / sspan, without overflow */
    ext = (tw_s32)(((span < 0 ? -span : span) / 16) * (tw_s32)inset / (sspan / 16));
    if (span < 0) ext = -ext;
    l = (tw_s32)r0 - ext;
    h = (tw_s32)r1 + ext;
    if (l < 0) l = 0;
    if (l > 65535L) l = 65535L;
    if (h < 0) h = 0;
    if (h > 65535L) h = 65535L;
    *lo = (tw_u16)l;
    *hi = (tw_u16)h;
}

void tw_cal_compute(struct tw_config *c, tw_u16 rx0, tw_u16 ry0, tw_u16 rx1, tw_u16 ry1, tw_u16 inset)
{
    edges(rx0, rx1, inset, &c->xmin, &c->xmax);
    edges(ry0, ry1, inset, &c->ymin, &c->ymax);
}

/* ---- text ---- */
static int put(char *b, int i, int max, char ch)
{
    if (i < max - 1) b[i] = ch;
    return i + 1;
}

int tw_fmt(char *b, int max, const char *f, ...)
{
    va_list ap;
    int i = 0;
    va_start(ap, f);
    for (; *f; f++) {
        char tmp[12];
        int n = 0, w = 0, neg = 0;
        unsigned long v;
        const char *s;
        if (*f != '%') { i = put(b, i, max, *f); continue; }
        f++;
        while (*f >= '0' && *f <= '9') w = w * 10 + (*f++ - '0');
        switch (*f) {
        case 'd': {
            long sv = va_arg(ap, long);
            if (sv < 0) { neg = 1; v = (unsigned long)-sv; } else v = (unsigned long)sv;
            do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
            if (neg) tmp[n++] = '-';
            break;
        }
        case 'u':
            v = va_arg(ap, unsigned long);
            do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
            break;
        case 'x':
            v = va_arg(ap, unsigned long);
            do { tmp[n++] = "0123456789ABCDEF"[v & 15]; v >>= 4; } while (v);
            while (n < w && n < 8) tmp[n++] = '0';
            break;
        case 's':
            s = va_arg(ap, const char *);
            while (s && *s) i = put(b, i, max, *s++);
            continue;
        case 'c':
            i = put(b, i, max, (char)va_arg(ap, int));
            continue;
        default:
            i = put(b, i, max, *f);
            continue;
        }
        while (n < w) tmp[n++] = ' ';
        while (n) i = put(b, i, max, tmp[--n]);
    }
    va_end(ap);
    if (max > 0) b[i < max ? i : max - 1] = 0;
    return i;
}

/* ---- the control program's view ---- */
#include "twproto.h"

void tw_info_fill(struct tw_info *i, const struct tw_engine *e)
{
    const struct tw_stats *s = &e->st;
    tw_u8 *b = (tw_u8 *)i;
    unsigned k;
    for (k = 0; k < sizeof(*i); k++) b[k] = 0;
    i->magic = TW_MAGIC;
    i->vmaj = TW_VERSION_MAJOR;
    i->vmin = TW_VERSION_MINOR;
    i->state = (tw_u8)e->state;
    i->rawdown = s->rawdown;
    i->rawx = s->rawx;
    i->rawy = s->rawy;
    i->scrx = s->scrx;
    i->scry = s->scry;
    i->frames = s->frames;
    i->taps = s->taps;
    i->dbltaps = s->dbltaps;
    i->holds = s->holds;
    i->twotaps = s->twotaps;
    i->drags = s->drags;
    i->scrolls = s->scrolls;
    i->zooms = s->zooms;
    i->notches = s->notches;
    i->rawseq = s->rawseq;
}
