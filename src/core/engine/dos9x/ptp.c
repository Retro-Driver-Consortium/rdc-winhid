/* ptp.c - precision touchpads (HID digitizer "Touch Pad" collection) over USB and I2C, and the
   gesture engine of the touchpads that report their contacts in their own protocols (PS/2
   Synaptics and ELAN, RMI4 and ELAN over SMBus: ptp_new_abs / ptp_contacts).
   The touchpad is switched from mouse mode to touchpad mode (feature "Input Mode" = 3),
   then the contacts are turned into mouse events:
     one finger moves the pointer, a short tap clicks (two fingers: right, three: middle);
     tap and touch again at once: the left button stays down while the finger moves (drag),
     two quick taps: a double click; with drag lock the button of a drag that moved stays
     down for the tap time after the lift, and a finger that comes back drags on;
     two fingers moving up or down turn the wheel, sideways the horizontal wheel;
     two fingers moving apart or together: Ctrl and the wheel, when that is switched on;
     three fingers swiping sideways: back (to the right) and forward (to the left);
     the pad's button clicks left, right with two fingers on the pad; separate buttons beside
     or below the pad (ptp_set_buttons) click as they are. */
#ifndef USB_H
#include "usb.h"
#endif
#include "hidtrace.h"
#include "ptpcfg.h"
#include "ptpgain.h"
#ifdef HID_LIVE
#include "vxdlive.h"
#endif

#ifdef RDCH_DOS_MODULE
/* This image serves only the I2C client's four device slots. */
#define MAXPTP      4
#else
#define MAXPTP      6
#endif
#define MAXSLOT     10
#define MAXCONTACT  10
#define CPMM        8           /* pointer counts per millimetre */
#define SCROLL_UM   2500        /* finger travel per wheel notch, micrometres */
#define TAP_UM      3000        /* a tap: the finger never this far from where it touched (micrometres) */
#define CLICK_MS    50
#define SWIPE_UM    12000       /* three-finger travel sideways for back / forward */

struct pfield {
    s16 off;                    /* bit offset after the report ID, -1: none */
    u8 size, sign;
    s32 lmin, lmax;
};

struct pslot {
    struct pfield tip, conf, id, x, y;
};

struct contact {
    u8 id, tip, conf;
    s32 x, y;
};

struct ptp {
    u8 used;
    u8 repid;                   /* input report of the touchpad collection */
    int nslot;
    struct pslot s[MAXSLOT];
    struct pfield count, btn[3], scan;
    u16 lastscan;
    u32 devms;                  /* device time from the scan time field (100 us units) */
    /* feature reports: input mode, selective reporting */
    u8 modeid, selid;
    struct pfield mode, surface, button;
    int modebits, selbits;      /* lengths of those reports in bits */
    u8 typeid;                  /* the ID of the Pad Type report */
    struct pfield padtype;
    int typebits;
    /* geometry */
    s32 xrange, yrange;
    s32 xmin, ymin;             /* the smallest positions the pad reports */
    u32 xum, yum;               /* pad size in micrometres */
    /* frame being collected (hybrid reporting: contacts over several reports) */
    struct contact cur[MAXCONTACT];
    int ncur, expect, seen;      /* expect: contact count of the frame, -1 unknown */
    u8 curbtn;
    /* previous frame */
    struct contact prev[MAXCONTACT];
    int nprev;
    /* gesture state */
    u32 t_down;
    int maxn;
    u32 travel;                 /* the farthest the touch got from where it began, micrometres */
    s32 netx, nety;             /* where it is now from there, micrometres */
    s32 kx, ky;                 /* pointer counts across the whole pad */
    s32 nx, ny;                 /* wheel notches across the whole pad, * 16 */
    s32 rx, ry;                 /* pointer remainders: units * kx, ky */
    s32 sx, sy;                 /* scroll remainders: units * nx, ny */
    s32 acc[4], frac[4];        /* the speed settings: pointer x, y, wheel, pan */
    int btnheld;                /* button bits held by the pad button */
    int lastb;                  /* the buttons of the last event sent */
    u8 realbtn;                 /* separate buttons, not a clickpad: each one is itself */
    int clicked;                /* the current touch no longer qualifies as a tap */
    int tapbtn;
    s32 tdx, tdy;               /* pointer counts of this touch (debug log) */
    u32 tapup;                  /* plat_ms() when the tap click ends */
    u8 dragging;                /* tap and drag: the left button is held for this touch */
    u8 dragmoved;               /* the drag has moved the pointer, though it may be back */
    u8 locked;                  /* drag lock: the finger is up and the button still held */
    u8 resumed;                 /* this drag goes on from such a hold */
    u8 two;                     /* the last frame was one of two fingers that pinch or scroll */
    u8 pinchmode;               /* 0 undecided, 1 scrolls, 2 pinches */
    u8 ctrl;                    /* Ctrl is down for a pinch: 1 no wheel step yet, 2 one went out */
    s32 dist, pinchsum, scrollsum, zoomacc;     /* micrometres */
    int zoom;                   /* wheel steps that wait for Ctrl */
    u32 zoom_ms;                /* since when they wait */
    u32 ctrl_ms;                /* plat_ms() of the last of them */
    u8 swiped;                  /* back / forward given for this touch */
    s32 swx;                    /* three-finger sideways travel of this touch, micrometres */
    struct ptp_cfg cfg;         /* the settings this touch began with */
    void (*sink)(void *, int, int, int, int, int, int);
    void *sink_ctx;
    void (*out)(int dx, int dy, int dz, int dw, int buttons);
#ifdef HID_LIVE
    struct rdch_live_data live;
#endif
};

static struct ptp ptps[MAXPTP];

struct ptp_cfg ptp_cfg = PTP_CFG_DEFAULTS;
int (*ptp_ctrl)(int what);

/* A speed setting over counts made at 100 percent: 'whole' of them and the remainder
   'part' of 'range'. At 100 percent the counts go out as they are. Nothing here can
   overflow for any pad range: the speed is not put into the pad's own arithmetic. */
static s32 scaled(s32 whole, s32 part, s32 range, u32 percent, s32 *acc, s32 *frac)
{
    s32 f, out;

    if (percent == 100) return whole;
    while (range > 1000000L) {
        range >>= 4;
        part /= 16;
    }
    f = part * (s32)percent / range;
    *acc += whole * (s32)percent + f - *frac;
    *frac = f;
    out = *acc / 100;
    *acc -= out * 100;
    return out;
}

/* The same at a speed that changes from report to report, in thousandths. 'was' is the
   remainder before this report's motion. */
static s32 gained(s32 whole, s32 was, s32 part, s32 range, u32 permille, s32 *acc)
{
    s32 out;

    while (range > 90000L) {
        range >>= 4;
        part /= 16;
        was /= 16;
    }
    *acc += whole * (s32)permille + part * (s32)permille / range - was * (s32)permille / range;
    out = *acc / 1000;
    *acc -= out * 1000;
    return out;
}

/* The finger's speed in counts of a 1600 count wide pad, 33 at most. Both axes by the
   pad's width, as the NT engine takes them. */
static u32 finger_counts(s32 dx, s32 dy, s32 range, u32 speed)
{
    u32 x = (u32)(dx < 0 ? -dx : dx), y = (u32)(dy < 0 ? -dy : dy), r = (u32)range, v;

    while (r > 1000000UL) {
        r >>= 4;
        x >>= 4;
        y >>= 4;
    }
    if (x > r / 4 || y > r / 4) return 33;      /* at the lowest speed too */
    speed *= 16;
    v = x * speed / r + y * speed / r + (x * speed % r + y * speed % r >= r);
    return v > 33 ? 33 : v;
}

static s32 bits(const u8 *d, u32 len, const struct pfield *f)
{
    u32 v = 0, i;
    if (f->off < 0 || !f->size) return 0;
    for (i = 0; i < f->size && i < 32; i++) {
        u32 b = (u32)f->off + i;
        if (b / 8 >= len) break;
        if (d[b / 8] & (1 << (b % 8))) v |= 1UL << i;
    }
    if (f->sign && f->size < 32 && (v & (1UL << (f->size - 1)))) v |= ~((1UL << f->size) - 1);
    return (s32)v;
}

static void putbits(u8 *d, const struct pfield *f, u32 v)
{
    u32 i;
    if (f->off < 0) return;
    for (i = 0; i < f->size && i < 32; i++) {
        u32 b = (u32)f->off + i;
        if (v & (1UL << i)) d[b / 8] |= (u8)(1 << (b % 8));
        else d[b / 8] &= (u8)~(1 << (b % 8));
    }
}

/* ---------------------------------------------------------------- descriptor */

#define MAXIDS 16

struct roff {
    u8 id;
    s32 in, feat;
};

/* physical size in micrometres from the physical range, unit and exponent */
static u32 phys_um(s32 pmin, s32 pmax, u32 unit, u32 uexp)
{
    s32 v = pmax - pmin;
    u32 mult;
    int e = (int)(uexp & 15);
    if (e >= 8) e -= 16;
    if (v <= 0) return 0;
    if ((unit & 0xFFFF) == 0x0011) mult = 10000;            /* centimetre */
    else if ((unit & 0xFFFF) == 0x0013) mult = 25400;       /* inch */
    else return 0;
    if (e > 0) {
        while (e--) v *= 10;
        return (u32)v * mult;
    }
    {
        u32 um = (u32)v * mult;
        while (e++ < 0) um /= 10;
        return um;
    }
}

static int parse(struct ptp *p, const u8 *d, int n)
{
    u32 upage = 0, unit = 0, uexp = 0, rsize = 0, rcount = 0, usages[16], umin = 0, umax = 0;
    s32 lmin = 0, lmax = 0, pmin = 0, pmax = 0;
    u32 stack[4][10];
    int sp = 0, nus = 0, depth = 0, tpdepth = -1, slot = -1, i, tpid = -1;
    u8 id = 0;
    struct roff ro[MAXIDS];
    int nro = 1;
    memset(ro, 0, sizeof(ro));
    p->scan.off = p->count.off = p->mode.off = p->surface.off = p->button.off = p->padtype.off = -1;
    for (i = 0; i < 3; i++) p->btn[i].off = -1;
    for (i = 0; i < MAXSLOT; i++)
        p->s[i].tip.off = p->s[i].conf.off = p->s[i].id.off = p->s[i].x.off = p->s[i].y.off = -1;
    while (n > 0) {
        u8 b = *d++;
        u32 sz = b & 3, v = 0, k;
        u8 tag = (u8)(b >> 4), type = (u8)((b >> 2) & 3);
        n--;
        if (b == 0xFE) {
            if (n < 2) break;
            k = d[0];
            d += 2 + k;
            n -= 2 + (int)k;
            continue;
        }
        if (sz == 3) sz = 4;
        if ((int)sz > n) break;
        for (k = 0; k < sz; k++) v |= (u32)d[k] << (8 * k);
        d += sz;
        n -= (int)sz;
        if (type == 1) {
            s32 sv = (s32)v;
            if (sz && sz < 4 && (v & (1UL << (sz * 8 - 1)))) sv = (s32)(v | ~((1UL << (sz * 8)) - 1));
            switch (tag) {
            case 0: upage = v; break;
            case 1: lmin = sv; break;
            case 2: lmax = (lmin < 0) ? sv : (s32)v; break;
            case 3: pmin = sv; break;
            case 4: pmax = (pmin < 0) ? sv : (s32)v; break;
            case 5: uexp = v; break;
            case 6: unit = v; break;
            case 7: rsize = v; break;
            case 8:
                id = (u8)v;
                for (i = 0; i < nro && ro[i].id != id; i++) ;
                if (i == nro && nro < MAXIDS) {
                    ro[nro].id = id;
                    nro++;
                }
                break;
            case 9: rcount = v; break;
            case 10:                                    /* push */
                if (sp < 4) {
                    u32 *s = stack[sp++];
                    s[0] = upage; s[1] = (u32)lmin; s[2] = (u32)lmax; s[3] = (u32)pmin; s[4] = (u32)pmax;
                    s[5] = uexp; s[6] = unit; s[7] = rsize; s[8] = rcount; s[9] = id;
                }
                break;
            case 11:                                    /* pop */
                if (sp > 0) {
                    u32 *s = stack[--sp];
                    upage = s[0]; lmin = (s32)s[1]; lmax = (s32)s[2]; pmin = (s32)s[3]; pmax = (s32)s[4];
                    uexp = s[5]; unit = s[6]; rsize = s[7]; rcount = s[8]; id = (u8)s[9];
                }
                break;
            }
        } else if (type == 2) {
            u32 u = sz == 4 ? v : (upage << 16) | v;
            if (tag == 0 && nus < 16) usages[nus++] = u;
            if (tag == 1) umin = u;
            if (tag == 2) umax = u;
        } else if (type == 0) {
            if (tag == 0x0A) {                          /* collection */
                u32 cu = nus ? usages[0] : 0;
                if (v == 1 && cu == 0x000D0005UL && tpdepth == -1) {
                    tpdepth = depth;                    /* application: touch pad */
                    tpid = -1;
                }
                if (tpdepth >= 0 && cu == 0x000D0022UL && slot + 1 < MAXSLOT) slot++;   /* finger */
                depth++;
            } else if (tag == 0x0C) {
                depth--;
                if (depth == tpdepth) tpdepth = -2;     /* only the first touch pad collection */
            } else if (tag == 0x08 || tag == 0x0B) {    /* input, feature */
                struct roff *r;
                u32 f;
                for (i = 0; i < nro && ro[i].id != id; i++) ;
                if (i == nro) i = 0;
                r = &ro[i];
                for (f = 0; f < rcount; f++) {
                    u32 u = 0;
                    struct pfield fl;
                    s32 *off = tag == 0x08 ? &r->in : &r->feat;
                    if (!(v & 1)) {
                        if (nus) u = usages[f < (u32)nus ? f : (u32)nus - 1];
                        else if (umin) u = umin + f <= umax || !umax ? umin + f : umax;
                    }
                    fl.off = (s16)*off;
                    fl.size = (u8)rsize;
                    fl.sign = lmin < 0;
                    fl.lmin = lmin;
                    fl.lmax = lmax;
                    *off += (s32)rsize;
                    if (tag == 0x0B) {
                        if (u == 0x000D0052UL && p->mode.off < 0) {
                            p->mode = fl;
                            p->modeid = id;
                        } else if (u == 0x000D0057UL && p->surface.off < 0) {
                            p->surface = fl;
                            p->selid = id;
                        } else if (u == 0x000D0058UL && p->button.off < 0) {
                            p->button = fl;
                            p->selid = id;
                        } else if (u == 0x000D0059UL && tpdepth >= 0 && p->padtype.off < 0) {
                            p->padtype = fl;
                            p->typeid = id;
                        }
                        continue;
                    }
                    if (tpdepth < 0 || tag != 0x08) continue;
                    if (tpid < 0) tpid = id;            /* the first input report of the collection */
                    p->repid = (u8)tpid;
                    if (id != tpid || !u) continue;
                    if (u == 0x000D0054UL) p->count = fl;
                    else if (u == 0x000D0056UL) p->scan = fl;
                    else if (u >= 0x00090001UL && u <= 0x00090003UL) p->btn[u - 0x00090001UL] = fl;
                    else if (slot >= 0) {
                        struct pslot *s = &p->s[slot];
                        if (u == 0x000D0042UL) s->tip = fl;
                        else if (u == 0x000D0047UL) s->conf = fl;
                        else if (u == 0x000D0051UL) s->id = fl;
                        else if (u == 0x00010030UL) {
                            s->x = fl;
                            if (!p->xrange) {
                                p->xmin = lmin;
                                p->xrange = lmax - lmin;
                                p->xum = phys_um(pmin, pmax, unit, uexp);
                            }
                        } else if (u == 0x00010031UL) {
                            s->y = fl;
                            if (!p->yrange) {
                                p->ymin = lmin;
                                p->yrange = lmax - lmin;
                                p->yum = phys_um(pmin, pmax, unit, uexp);
                            }
                        }
                    }
                }
            }
            if (tag == 0x08 || tag == 0x09 || tag == 0x0A || tag == 0x0B || tag == 0x0C) {
                nus = 0;
                umin = umax = 0;
            }
        }
    }
    for (i = 0; i < nro; i++) {
        if (ro[i].id == p->modeid) p->modebits = (int)ro[i].feat;
        if (ro[i].id == p->selid) p->selbits = (int)ro[i].feat;
        if (ro[i].id == p->typeid) p->typebits = (int)ro[i].feat;
    }
    /* finger slots with a position */
    for (i = 0; i <= slot && i < MAXSLOT; i++)
        if (p->s[i].x.off < 0 || p->s[i].y.off < 0 || p->s[i].tip.off < 0) break;
    p->nslot = i;
    if (p->xrange <= 0) p->xrange = 1000;
    if (p->yrange <= 0) p->yrange = 1000;
    if (p->xum < 20000 || p->xum > 400000) p->xum = 100000;     /* unknown: 100 x 60 mm */
    if (p->yum < 15000 || p->yum > 300000) p->yum = 60000;
    p->kx = (s32)(p->xum * CPMM / 1000);
    p->ky = (s32)(p->yum * CPMM / 1000);
    p->nx = (s32)(p->xum * 16 / SCROLL_UM);
    p->ny = (s32)(p->yum * 16 / SCROLL_UM);
    return p->nslot ? 0 : -1;
}

/* ---------------------------------------------------------------- interface */

int ptp_is_touchpad(const u8 *rd, int n)
{
    int i;
    for (i = 0; i + 3 < n; i++)
        if (rd[i] == 0x05 && rd[i + 1] == 0x0D && rd[i + 2] == 0x09 && rd[i + 3] == 0x05) return 1;
    return 0;
}

struct ptp *ptp_new(const u8 *rd, int n)
{
    int i;
    struct ptp *p;
    for (i = 0; i < MAXPTP && ptps[i].used; i++) ;
    if (i == MAXPTP) return NULL;
    p = &ptps[i];
    memset(p, 0, sizeof(*p));
    if (parse(p, rd, n)) return NULL;
    p->out = plat_mouse;
    p->used = 1;
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ptp: touchpad, %d contact slot(s), %lu x %lu mm, report %u%s\n", p->nslot, p->xum / 1000, p->yum / 1000,
            p->repid, p->mode.off >= 0 ? "" : ", no input mode feature"));
    return p;
}

void ptp_set_sink(struct ptp *p, void (*sink)(void *, int, int, int, int, int, int), void *ctx)
{
    p->sink = sink;
    p->sink_ctx = ctx;
}

static void ctrl_up(struct ptp *p);

void ptp_free(struct ptp *p)
{
    if (!p) return;
    ctrl_up(p);
    p->used = 0;
}

/* feature report 'which' (0: input mode = touchpad, 1: surface and button reporting on);
   buf[0] = report ID; returns the length or 0 */
int ptp_feature(struct ptp *p, int which, u8 *buf, int max)
{
    int len = 1 + ((which ? p->selbits : p->modebits) + 7) / 8;
    if (which ? (p->surface.off < 0 && p->button.off < 0) : p->mode.off < 0) return 0;
    if (len > max) return 0;
    memset(buf, 0, (u32)len);
    buf[0] = which ? p->selid : p->modeid;
    if (!which) {
        putbits(buf + 1, &p->mode, 3);
    } else {
        putbits(buf + 1, &p->surface, 1);
        putbits(buf + 1, &p->button, 1);
    }
    return len;
}

/* The feature report that says the Pad Type: its length without the report ID
   (0: the pad has none) and that ID. */
int ptp_type_report(const struct ptp *p, u8 *id)
{
    *id = p->typeid;
    /* a descriptor can claim any length: one no reply could hold, or less than none, is not asked for */
    if (p->padtype.off < 0 || p->typebits <= 0 || p->typebits > 8 * 70) return 0;
    return (p->typebits + 7) / 8;
}

/* That report as read, without its ID. Pad Type 2: button 1 is separate, so the
   pad's buttons click as they are, as in the NT engine. */
void ptp_set_type(struct ptp *p, const u8 *d, int n)
{
    if (bits(d, (u32)n, &p->padtype) == 2) p->realbtn = 1;
}

/* ---------------------------------------------------------------- gestures */

static s32 to_um(struct ptp *p, s32 d, int y)
{
    return d * (s32)((y ? p->yum : p->xum) / 10) / (y ? p->yrange : p->xrange) * 10;
}

/* the same for a distance as long as the pad; to_um is for the motion of one report */
static s32 length_um(s32 d, s32 range, u32 um)
{
    if (d < 0) d = -d;
    while (range > 50000L) {
        range >>= 4;
        d >>= 4;
    }
    if (d > range) d = range;
    return d * (s32)(um / 10) / range * 10;
}

static int cur_buttons(struct ptp *p)
{
    return p->btnheld | (p->tapup ? p->tapbtn : 0) | (p->dragging ? 1 : 0);
}

static void emit(struct ptp *p, s32 dx, s32 dy, int dz, int dw)
{
    int b = cur_buttons(p);
    p->lastb = b;
#ifdef HID_LIVE
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, &p->live, plat_ms(), (rdch_u32)b, dx, dy, dz, dw);
#endif
    if (p->sink) p->sink(p->sink_ctx, 0, (int)dx, (int)dy, dz, dw, b);
    else p->out((int)dx, (int)dy, dz, dw, b);
}

static int ctrl_pads;           /* one key for all pads: the last one lets it go */

/* A PS/2 pad's report can interrupt another pad: the count and the key go together. */
static void ctrl_up(struct ptp *p)
{
    u32 f = irq_save();

    p->zoom = 0;
    if (p->ctrl) {
        p->ctrl = 0;
        if (!--ctrl_pads && ptp_ctrl) ptp_ctrl(PTP_CTRL_UP);
    }
    irq_restore(f);
}

static int ctrl_down(struct ptp *p)
{
    u32 f = irq_save();
    int taken = ctrl_pads || ptp_ctrl(PTP_CTRL_DOWN);

    if (taken) {
        ctrl_pads++;
        p->ctrl = 1;
    }
    irq_restore(f);
    return taken;
}

/* The wheel steps of a pinch, once Ctrl has arrived: the key and the wheel go two ways. */
static void zoom_out(struct ptp *p)
{
    int zoom = p->zoom;

    if (!zoom) return;
    if (plat_ms() - p->zoom_ms >= PTP_CTRL_MS) {    /* too late for these fingers */
        p->zoom = 0;
        if (p->ctrl != 2) ctrl_up(p);               /* else it stays for the step that went out */
        return;
    }
    if (!p->ctrl && !ctrl_down(p)) {
        p->zoom = 0;
        return;
    }
    if (ptp_ctrl(PTP_CTRL_WAITS)) return;
    p->zoom = 0;
    p->ctrl = 2;
    p->ctrl_ms = plat_ms();
    emit(p, 0, 0, zoom, 0);             /* fingers apart: the wheel turns away from the user */
}

#ifdef RDCH_DOS_RESIDENT
/* The relative decoder already published this level. Compare the first
   absolute frame to it, even when that frame has no contact or motion. */
void ptp_seed_buttons(struct ptp *p, int buttons)
{
    if (p) p->lastb = buttons;
}
#endif

int ptp_physical_buttons(struct ptp *p)
{
    return p->btnheld;
}

/* Separate physical buttons reported with relative motion on a shared port. */
void ptp_relative(struct ptp *p, int b, int dx, int dy, int dz)
{
    if (b && b != p->btnheld) p->clicked = 1;
    p->curbtn = p->btnheld = b;
    if (dx || dy || dz || cur_buttons(p) != p->lastb)
        emit(p, dx, dy, dz, 0);
}

void ptp_cancel_tap(struct ptp *p)
{
    p->clicked = 1;
}

void ptp_release_buttons(struct ptp *p)
{
    ctrl_up(p);
    p->tapup = 0;
    p->dragging = 0;
    p->btnheld = 0;
    emit(p, 0, 0, 0, 0);
}

/* Forget the touch without completing a gesture or changing the mapped
   physical buttons. The next frame reconciles the published buttons. */
void ptp_reset_touch(struct ptp *p)
{
    ctrl_up(p);
    p->two = 0;
    p->ncur = p->nprev = 0;
    p->expect = 0;
    p->seen = 0;
    p->curbtn = 0;
    p->clicked = 1;
    p->swiped = 0;
    p->maxn = 0;
    p->rx = p->ry = p->sx = p->sy = 0;
    p->tapup = 0;
    p->dragging = 0;
}

void ptp_reset(struct ptp *p)
{
    ptp_reset_touch(p);
    ptp_release_buttons(p);
}

/* a pad without buttons of its own: its button is the pad, with a button area */
static int has_area(const struct ptp *p)
{
    return !p->realbtn && p->btn[1].off < 0 && p->btn[2].off < 0;
}

/* a clickpad's button area: the bottom 18 % of the pad, as in the NT engine. A pad with
   buttons of its own has none: its rule for a resting finger, the bottom sixth, stays. */
static int in_buttons(const struct ptp *p, const struct contact *c)
{
    if (!has_area(p)) return c->y - p->ymin > p->yrange - p->yrange / 6;
    /* in two parts: a 32 bit axis times 18 would not fit */
    return c->y - p->ymin >= p->yrange - (p->yrange / 100 * 18 + p->yrange % 100 * 18 / 100);
}

/* Two fingers: a pinch or a scroll, whichever they did more of first, with the NT engine's
   limits. 0: this report gives no wheel, 1: its motion counts for a scroll that is not yet
   decided, 2: it scrolls. */
static int two_fingers(struct ptp *p, int known, s32 ux, s32 uy)
{
    const struct contact *c = p->cur;
    s32 d, dz;

    if (!p->cfg.pinch || !ptp_ctrl) return p->cfg.scroll ? 2 : 0;
    d = length_um(c[0].x - c[1].x, p->xrange, p->xum) + length_um(c[0].y - c[1].y, p->yrange, p->yum);
    dz = d - p->dist;
    p->dist = d;
    if (!p->two || !known) {
        p->pinchmode = 0;
        p->pinchsum = p->scrollsum = p->zoomacc = 0;
        p->sx = p->sy = 0;
        p->two = 1;
        return 0;
    }
    if (!p->pinchmode) {
        s32 sum;

        p->pinchsum += dz;
        p->scrollsum += (ux < 0 ? -ux : ux) + (uy < 0 ? -uy : uy);
        sum = p->pinchsum < 0 ? -p->pinchsum : p->pinchsum;
        if (sum > PTP_PINCH_MM10 * 100L && sum > p->scrollsum) {
            p->pinchmode = 2;
            p->zoomacc = p->pinchsum - dz;
        } else if (p->scrollsum > PTP_PAN_MM10 * 100L) {
            p->pinchmode = 1;
        }
    }
    if (p->pinchmode == 2) {
        p->zoomacc += dz;
        if (!p->zoom) p->zoom_ms = plat_ms();
        p->zoom += (int)(p->zoomacc / (PTP_ZOOM_MM10 * 100L));
        p->zoomacc %= PTP_ZOOM_MM10 * 100L;
        p->clicked = 1;
        return 0;
    }
    if (!p->cfg.scroll) return 0;
    return p->pinchmode ? 2 : 1;
}

static void frame(struct ptp *p)
{
    struct contact *c = p->cur;
    int n = p->ncur, i, k, matched = 0;
    s32 mx = 0, my = 0, bx = 0, by = 0, best = -1;
    u32 now = p->scan.off >= 0 ? p->devms : plat_ms();   /* reports may arrive in bursts */
    s32 dx = 0, dy = 0;
    int dz = 0, dw = 0, point, wheel = 0, still;

    /* Changed settings begin with a touch, never in one (record 0048, section 4). */
    if (!p->nprev && !p->btnheld && !p->tapup && !p->dragging) p->cfg = ptp_cfg;
    /* movement of the contacts that were there before (bx, by: the one that moved most) */
    for (i = 0; i < n && i < MAXCONTACT; i++)
        for (k = 0; k < p->nprev; k++)
            if (p->prev[k].id == c[i].id) {
                s32 ex = c[i].x - p->prev[k].x, ey = c[i].y - p->prev[k].y;
                s32 m = (ex < 0 ? -ex : ex) + (ey < 0 ? -ey : ey);
                if (i < 2) {
                    mx += ex;
                    my += ey;
                    matched++;
                }
                if (m > best) {
                    best = m;
                    bx = ex;
                    by = ey;
                }
                break;
            }
    /* A second finger on the drag of a tap. Before the drag has moved the pointer, the
       touch is a two finger tap or scroll, as in the NT engine, and the first tap's click
       ends; before the motion is given out, since this frame's is that gesture's already.
       A drag that has moved goes on, so that nothing is dropped, and ends without the
       click of a second tap. */
    if (p->dragging && n >= 2) {
        int up = 0;
        for (i = 0; i < n && i < MAXCONTACT; i++)
            if (!has_area(p) || !in_buttons(p, &c[i])) up++;
        if (up >= 2) {
            if (!p->dragmoved) p->dragging = 0;
            else p->clicked = 1;
        }
    }
    /* One finger moves the pointer. So does the moving finger while a button is held (the
       thumb on the button, or on the button area at the bottom of a clickpad, is a second
       contact that must not turn the motion into scrolling or halve it). */
    point = n == 1 || (n >= 2 && (p->curbtn || p->btnheld || p->dragging));
    if (!point && n == 2 && matched == 2) {
        for (i = 0; i < 2; i++)
            if (in_buttons(p, &c[i])) {
                s32 ex = 0, ey = 0;
                for (k = 0; k < p->nprev; k++)
                    if (p->prev[k].id == c[i].id) ex = c[i].x - p->prev[k].x, ey = c[i].y - p->prev[k].y;
                if ((ex < 0 ? -ex : ex) + (ey < 0 ? -ey : ey) <= p->xrange / 200) point = 1;
            }
    }
    if (n && !p->nprev) {                           /* touch begins */
        /* right after a single tap, whose click is still held: tap and drag (maxn is still
           that touch's: two fingers can give a left click too, which only ends here) */
        if (p->tapup && p->tapbtn == 1) {
            p->tapup = 0;
            p->dragmoved = p->resumed = 0;
            if (n == 1 && p->maxn < 2 && p->cfg.tapdrag) {
                p->dragging = 1;
                p->dragmoved = p->resumed = p->locked;
            } else emit(p, 0, 0, 0, 0);   /* more fingers, or no tap and drag: the click ends now */
        }
        p->locked = 0;
        ctrl_up(p);
        p->swiped = 0;
        p->swx = 0;
        p->t_down = now;
        p->maxn = 0;
        p->travel = 0;
        p->netx = p->nety = 0;
        p->rx = p->ry = p->sx = p->sy = 0;
        memset(p->acc, 0, sizeof(p->acc));
        memset(p->frac, 0, sizeof(p->frac));
        p->tdx = p->tdy = 0;
        p->clicked = 0;
    }
    if (n > p->maxn) p->maxn = n;
    if (n != p->nprev) {                            /* finger count changed: new gesture */
        p->sx = p->sy = 0;
        p->acc[2] = p->acc[3] = p->frac[2] = p->frac[3] = 0;
    }
    if (point || n != 2) p->two = 0;
    else wheel = two_fingers(p, matched == 2, matched ? to_um(p, mx / matched, 0) : 0,
                             matched ? to_um(p, my / matched, 1) : 0);
    if (p->curbtn) ctrl_up(p);                      /* a click is no Ctrl and click */
    if (matched) {
        s32 ux = to_um(p, mx / matched, 0), uy = to_um(p, my / matched, 1);
        u32 dist;
        /* the distance from where the touch began, not the path: the small jitter of a
           finger at rest must not make a tap a movement */
        p->netx += ux;
        p->nety += uy;
        dist = (u32)(p->netx < 0 ? -p->netx : p->netx) + (u32)(p->nety < 0 ? -p->nety : p->nety);
        if (dist > p->travel) p->travel = dist;
        /* exact: remainders kept in units times the scale */
        if (point) {
            s32 rx = p->rx, ry = p->ry;
            p->rx += bx * p->kx;
            p->ry += by * p->ky;
            dx = p->rx / p->xrange;
            dy = p->ry / p->yrange;
            p->rx -= dx * p->xrange;
            p->ry -= dy * p->yrange;
            if (p->cfg.accel) {
                u32 gain = finger_counts(bx, by, p->xrange, p->cfg.speed);

                gain = p->cfg.speed * PTP_GAIN(gain) / 10;
                dx = gained(dx, rx, p->rx, p->xrange, gain, &p->acc[0]);
                dy = gained(dy, ry, p->ry, p->yrange, gain, &p->acc[1]);
            } else {
                dx = scaled(dx, p->rx, p->xrange, p->cfg.speed, &p->acc[0], &p->frac[0]);
                dy = scaled(dy, p->ry, p->yrange, p->cfg.speed, &p->acc[1], &p->frac[1]);
            }
        } else if (n >= 3 && p->cfg.swipe) {
            /* three fingers sideways: back / forward once per touch */
            p->swx += ux;
            if (!p->swiped && (p->swx > SWIPE_UM || p->swx < -SWIPE_UM)) {
                p->swiped = 1;
                p->tapbtn = p->swx > 0 ? 8 : 16;
                p->tapup = plat_ms() + CLICK_MS;
                if (!p->tapup) p->tapup = 1;
                HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ptp: three-finger swipe, button %d\n", p->tapbtn));
            }
        } else if (n == 2 && wheel) {
            p->sx += mx / matched * p->nx;
            p->sy += my / matched * p->ny;
        }
        if (n == 2 && !point && wheel == 2) {
            s32 ux16 = p->xrange * 16, uy16 = p->yrange * 16;
            /* fingers down: the page goes down (wheel towards the user) */
            dz = -(int)(p->sy / uy16);
            dw = (int)(p->sx / ux16);
            p->sy += dz * uy16;
            p->sx -= dw * ux16;
            /* the wheel counts towards the user: its remainder is -sy */
            dz = (int)scaled(dz, -(p->sy / 16), p->yrange, p->cfg.scroll_speed, &p->acc[2], &p->frac[2]);
            dw = (int)scaled(dw, p->sx / 16, p->xrange, p->cfg.scroll_speed, &p->acc[3], &p->frac[3]);
            if (p->cfg.scroll == 1) {              /* natural: the content follows */
                dz = -dz;
                dw = -dw;
            }
        }
    }
    /* pad button: left, right when two fingers rest on the pad. On a clickpad a finger in the
       button area is the one that presses, and it decides: right in the right half, else left
       (another finger may rest or drag anywhere). A pad whose reports have a second or third
       button has buttons of its own. */
    if (p->realbtn) {
        /* buttons of their own (below or beside the pad): left, right and middle as pressed */
        if (p->curbtn && p->curbtn != p->btnheld) {
            p->clicked = 1;
            HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ptp: buttons %d\n", p->curbtn));
        }
        p->btnheld = p->curbtn;
    } else if (p->curbtn && !p->btnheld) {
        int up = 0, area = 0, right = 0;
        for (i = 0; i < n && i < MAXCONTACT; i++)
            if (!in_buttons(p, &c[i])) up++;
            else {
                area = 1;
                if (c[i].x - p->xmin >= p->xrange / 2) right = 1;
            }
        if (area && !(p->curbtn & 6) && has_area(p))
            p->btnheld = right && p->cfg.corner_right ? 2 : 1;
        else
            p->btnheld = (p->curbtn & 2) || (up >= 2 && p->cfg.two_right) ? 2 : (p->curbtn & 4) ? 4 : 1;
        p->clicked = 1;
        HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ptp: pad button, button %d\n", p->btnheld));
    }
    if (!p->curbtn && p->btnheld) {
        p->btnheld = 0;
        HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ptp: pad button up, %d contact(s)\n", n));
    }
    /* tap: short touch without travel and without the pad button */
    still = p->cfg.tap && now - p->t_down < p->cfg.tap_ms && p->travel < TAP_UM;
    if (still && !n && p->nprev && !p->clicked && !p->curbtn && !p->swiped && !(p->dragging && p->resumed)) {
        if (p->dragging) {
            /* the second tap of a double tap: release, then the second click */
            p->dragging = 0;
            emit(p, 0, 0, 0, 0);
            p->tapbtn = 1;
            p->tapup = plat_ms() + CLICK_MS;
        } else {
            p->tapbtn = p->maxn >= 3 ? 4 : p->maxn == 2 && p->cfg.two_right ? 2 : 1;
            /* a single tap holds its click a little longer: a touch meanwhile drags */
            p->tapup = plat_ms() + (p->maxn == 1 && p->cfg.tapdrag ? p->cfg.drag_ms : CLICK_MS);   /* ptp_tick ends it */
        }
        if (!p->tapup) p->tapup = 1;
        HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ptp: tap, button %d\n", p->tapbtn));
    }
    if (!n && p->nprev && p->dragging) {
        p->dragging = 0;                            /* drag ends with the touch */
        /* or a moment later with drag lock, when it moved; a tap then only drops it */
        if (p->cfg.draglock && p->maxn < 2 && !still && (p->resumed || p->travel >= TAP_UM)) {
            p->locked = 1;
            p->tapbtn = 1;
            p->tapup = plat_ms() + p->cfg.tap_ms;
            if (!p->tapup) p->tapup = 1;
        }
        HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ptp: drag ends\n"));
    }
    if (dz || dw) HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ptp: wheel %d %d\n", dz, dw));
    if (p->dragging && (dx || dy)) p->dragmoved = 1;
    /* the log's totals of one touch: a very long one wraps */
    p->tdx = (s32)((u32)p->tdx + (u32)dx);
    p->tdy = (s32)((u32)p->tdy + (u32)dy);
    if (!n && p->nprev) HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "ptp: touch ends, %d finger(s), pointer %ld %ld\n", p->maxn, p->tdx, p->tdy));
    /* also when only the buttons changed: a release with the finger still (or none on the
       pad, separate buttons) must not wait for the next motion */
    if (dx || dy || dz || dw || p->tapup || n != p->nprev || p->curbtn || cur_buttons(p) != p->lastb)
        emit(p, dx, dy, dz, dw);
    zoom_out(p);
    memcpy(p->prev, c, sizeof(p->cur));
    p->nprev = n;
#ifdef HID_LIVE
    if (RDCH_LIVE_ON(&rdch_live)) rdch_live_touch(&rdch_live, &p->live, plat_ms(), (rdch_u32)n);
#endif
}

#if defined(PKG_HID) || defined(TEST_VXD_ENTRY)
#ifdef WIN9X
int ptp_touching(const struct ptp *p)
{
    return p->nprev != 0;
}
#endif

int ptp_report_id(const struct ptp *p)
{
    return p->repid;
}

#endif

/* one input report (with the report ID when the device uses IDs). Hybrid reporting:
   the first report of a frame carries the contact count, the others count 0 */
#if defined(PKG_HID) || defined(TEST_VXD_ENTRY)
#define PTP_REPORT_RESULT(value) value
static int ptp_report(struct ptp *p, const u8 *r, u32 len)
#else
#define PTP_REPORT_RESULT(value)
void ptp_input(struct ptp *p, const u8 *r, u32 len)
#endif
{
    int i, cnt;
    if (p->repid) {
        if (!len || r[0] != p->repid) return PTP_REPORT_RESULT(0);
        r++;
        len--;
    }
    cnt = p->count.off >= 0 ? (int)bits(r, len, &p->count) : -1;
    if (p->scan.off >= 0) {
        u16 sc = (u16)bits(r, len, &p->scan), d = (u16)(sc - p->lastscan);
        if (cnt != 0) p->devms += d / 10 > 1000 ? 10 : d / 10U;
        p->lastscan = sc;
    }
    if (!cnt && p->expect <= 0) return PTP_REPORT_RESULT(0);                 /* the rest of a frame whose start was lost */
    if (cnt != 0) {
        p->ncur = p->seen = 0;
        p->curbtn = 0;
        p->expect = cnt;
    }
    for (i = 0; i < 3; i++)
        if (bits(r, len, &p->btn[i])) p->curbtn |= (u8)(1 << i);
    for (i = 0; i < p->nslot && p->expect != 0; i++) {
        struct pslot *s = &p->s[i];
        struct contact c;
        if (p->expect > 0 && p->seen >= p->expect) break;
        p->seen++;
        c.tip = (u8)bits(r, len, &s->tip);
        c.conf = s->conf.off >= 0 ? (u8)bits(r, len, &s->conf) : 1;
        c.id = (u8)(s->id.off >= 0 ? bits(r, len, &s->id) : i);
        c.x = bits(r, len, &s->x);
        c.y = bits(r, len, &s->y);
        if (c.tip && c.conf && p->ncur < MAXCONTACT) p->cur[p->ncur++] = c;   /* not lifted, not a palm */
    }
    if (p->expect > 0 && p->seen < p->expect) return PTP_REPORT_RESULT(1);   /* more contacts follow */
    p->expect = 0;
    frame(p);
#if defined(PKG_HID) || defined(TEST_VXD_ENTRY)
    return 1;
#endif
}
#undef PTP_REPORT_RESULT

#if defined(PKG_HID) || defined(TEST_VXD_ENTRY)
void ptp_input(struct ptp *p, const u8 *r, u32 len)
{
    ptp_report(p, r, len);
}

int ptp_input_checked(struct ptp *p, const u8 *r, u32 len)
{
    return ptp_report(p, r, len);
}
#endif

/* Changed settings wait for a touch, a click or a drag to end (record 0048). */
int ptp_settings_wait(void)
{
    int i;

    for (i = 0; i < MAXPTP; i++)
        if (ptps[i].used && (ptps[i].nprev || ptps[i].btnheld || ptps[i].tapup || ptps[i].dragging)) return 1;
    return 0;
}

int ptp_pending(const struct ptp *p)
{
    return p && (p->tapup != 0 || p->ctrl);
}

/* tap clicks end a moment later (PS/2 touchpads report at interrupt time: interrupts off) */
void ptp_tick(void)
{
    int i;
    u32 now = plat_ms();
    for (i = 0; i < MAXPTP; i++) {
        struct ptp *p = &ptps[i];
        u32 f;
        if (!p->used) continue;
        if (p->ctrl) {
            f = irq_save();
            if (p->ctrl) zoom_out(p);
            if (p->ctrl && !p->zoom && plat_ms() - p->ctrl_ms >= PTP_CTRL_9X_MS) ctrl_up(p);
            irq_restore(f);
        }
        if (!p->tapup || (s32)(now - p->tapup) < 0) continue;
        f = irq_save();
        if (p->tapup && (s32)(now - p->tapup) >= 0) {
            p->tapup = 0;
            emit(p, 0, 0, 0, 0);
        }
        irq_restore(f);
    }
}

/* ---------------------------------------------------------------- contacts of other protocols */

/* a touchpad whose positions run from min to max (y downwards) over a pad of xum x yum
   micrometres (0: unknown); its events go to 'out' (NULL: plat_mouse) */
struct ptp *ptp_new_abs(s32 xmin, s32 xmax, s32 ymin, s32 ymax, u32 xum, u32 yum,
                        void (*out)(int dx, int dy, int dz, int dw, int buttons))
{
    int i;
    struct ptp *p;
    for (i = 0; i < MAXPTP && ptps[i].used; i++) ;
    if (i == MAXPTP) return NULL;
    p = &ptps[i];
    memset(p, 0, sizeof(*p));
    p->scan.off = p->count.off = p->mode.off = p->surface.off = p->button.off = -1;
    for (i = 0; i < 3; i++) p->btn[i].off = -1;
    p->xmin = xmin;
    p->ymin = ymin;
    p->xrange = xmax - xmin > 0 ? xmax - xmin : 1000;
    p->yrange = ymax - ymin > 0 ? ymax - ymin : 1000;
    p->xum = xum;
    p->yum = yum;
    if (p->xum < 20000 || p->xum > 400000) p->xum = 100000;
    if (p->yum < 15000 || p->yum > 300000) p->yum = 60000;
    p->kx = (s32)(p->xum * CPMM / 1000);
    p->ky = (s32)(p->yum * CPMM / 1000);
    p->nx = (s32)(p->xum * 16 / SCROLL_UM);
    p->ny = (s32)(p->yum * 16 / SCROLL_UM);
    p->out = out ? out : plat_mouse;
    p->used = 1;
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "ptp: touchpad %ld x %ld, %lu x %lu mm\n", p->xrange, p->yrange, p->xum / 1000, p->yum / 1000));
    return p;
}

/* the pad has separate buttons (not a clickpad): they give left, right and middle as they
   are, whatever the fingers on the pad do */
void ptp_set_buttons(struct ptp *p, int separate)
{
    if (p) p->realbtn = (u8)(separate != 0);
}

/* one frame: the fingers on the pad (a protocol that knows fewer positions than fingers
   repeats a position under another id) and the buttons (bit 0 the pad / left button, 1 right,
   2 middle) */
void ptp_contacts(struct ptp *p, const struct ptp_contact *c, int n, int buttons)
{
    int i;
    if (!p) return;
    if (n > MAXCONTACT) n = MAXCONTACT;
    for (i = 0; i < n; i++) {
        p->cur[i].id = c[i].id;
        p->cur[i].tip = p->cur[i].conf = 1;
        p->cur[i].x = c[i].x;
        p->cur[i].y = c[i].y;
    }
    p->ncur = n;
    p->curbtn = (u8)(buttons & 7);
    frame(p);
}

#ifdef HID_LIVE
void ptp_live(const struct ptp *p, struct rdch_live_row *row, int active, rdch_u32 now)
{
    int i, k;

    rdch_live_fill(row, &rdch_live, &p->live, now);
    row->x_min = p->xmin;
    row->x_max = p->xmin + p->xrange;
    row->y_min = p->ymin;
    row->y_max = p->ymin + p->yrange;
    row->flags |= RDCH_LV_S_RANGE | RDCH_LV_S_CONTACTS | RDCH_LV_S_HW_BUTTONS;
    if (has_area(p)) row->flags |= RDCH_LV_S_CLICKPAD;
    row->hw_buttons = p->curbtn;
    row->max_contacts = (rdch_u16)(p->nslot ? p->nslot : MAXCONTACT);
    row->width_mm10 = (rdch_u16)(p->xum / 100);
    row->height_mm10 = (rdch_u16)(p->yum / 100);
    if (!active) return;
    for (i = 0; i < p->nprev; i++) {
        const struct contact *c = &p->prev[i];

        ++row->fingers;
        /* A pad that only counts names one place for each finger. */
        for (k = 0; k < row->contacts; k++)
            if (row->c[k].x == c->x && row->c[k].y == c->y) break;
        if (k < row->contacts || k == (int)RDCH_LV_CONTACTS) continue;
        row->c[k].x = c->x;
        row->c[k].y = c->y;
        row->c[k].id = c->id;
        row->c[k].flags = RDCH_LV_C_TOUCH | RDCH_LV_C_NO_SCREEN;
        ++row->contacts;
    }
}
#endif
