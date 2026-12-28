/*
 * twgest.c - the contact tracker and gesture engine of TOUCHWIN.
 *
 * Touch screens (absolute pointer):
 *   one finger      down: the pointer goes there; no button yet
 *                   lifted before the hold time without moving: a left click (tap); a second
 *                   tap close in time and place lands where the first one did (double click)
 *                   moved beyond the slop: the left button goes down where the finger went
 *                   down, and the pointer follows (drag)
 *                   held still for the hold time: a right click when lifted (as Windows 7)
 *   two fingers     lifted soon without moving: a right click where the first finger was
 *                   moved together: the wheel (vertical and horizontal), one notch per step
 *                   spread or pinched: Ctrl + wheel (zoom), one notch per zoom step
 *   three or four   (TWF_MULTI) a tap or a swipe left / right / up / down: the action set for
 *   fingers         it (TWA_*: a middle click, Alt + Tab, Ctrl + Esc, Windows + D, back /
 *                   forward ...), as key combinations a step every TW_KEY_MS; more than four
 *                   count as four. A third finger after the two-finger scroll or zoom began
 *                   changes nothing.
 * Every gesture leaves an event (ev, evseq) for the visual feedback of TWCTL's helper.
 * Pens: the tip is the left button (the barrel button turns it into the right one), hovering
 *   moves the pointer; press and hold only with TWF_PENHOLD.
 * Touch pads: one finger moves the pointer (relative), a short tap is a left click, the pad's
 *   button its buttons; two fingers as on a touch screen.
 * Mouse collections (a device left in mouse mode): passed through.
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#include "twcore.h"
#include "twproto.h"

static void zero(void *p, unsigned n)
{
    tw_u8 *b = (tw_u8 *)p;
    while (n--) *b++ = 0;
}

static tw_s32 iabs(tw_s32 v)
{
    return v < 0 ? -v : v;
}

/* distance without square roots (octagonal approximation, within 8 %) */
static tw_s32 dist(tw_s32 dx, tw_s32 dy)
{
    tw_s32 a = iabs(dx), b = iabs(dy);
    if (a < b) { tw_s32 t = a; a = b; b = t; }
    return a + (b * 3) / 8;
}

static void logf_(struct tw_engine *e, const char *s, long a, long b)
{
    char t[80];
    if (!e->log) return;
    tw_fmt(t, sizeof(t), s, a, b);
    e->log(e->ctx, t);
}

static void out(struct tw_engine *e, tw_u8 flags, tw_s16 dx, tw_s16 dy, tw_s16 wheel, tw_s16 hwheel)
{
    struct tw_out o;
    o.flags = flags;
    o.buttons = e->buttons;
    o.keys = e->keys;
    o.key = e->key;
    o.x = e->px;
    o.y = e->py;
    o.dx = dx;
    o.dy = dy;
    o.wheel = wheel;
    o.hwheel = hwheel;
    if (e->emit) e->emit(e->ctx, &o);
}

static void move(struct tw_engine *e, tw_u16 x, tw_u16 y)
{
    if (x == e->px && y == e->py) return;
    e->px = x;
    e->py = y;
    out(e, TW_OUT_ABS, 0, 0, 0, 0);
}

static void buttons(struct tw_engine *e, tw_u8 b)
{
    if (b == e->buttons) return;
    e->buttons = b;
    out(e, TW_OUT_ABS, 0, 0, 0, 0);
}

static void keys(struct tw_engine *e, tw_u8 k)
{
    if (k == e->keys) return;
    e->keys = k;
    out(e, TW_OUT_ABS, 0, 0, 0, 0);
}

/* the gesture event for the feedback */
static void event(struct tw_engine *e, int ev, int n, int act, tw_u16 x, tw_u16 y)
{
    e->ev = (tw_u8)ev;
    e->evn = (tw_u8)n;
    e->evact = (tw_u8)act;
    e->evx = x;
    e->evy = y;
    e->evseq++;
}

/* a key combination: the modifiers, the key with them, the key up, all up - a step each
   TW_KEY_MS (tw_engine_tick) */
static void combo(struct tw_engine *e, tw_u8 mods, tw_u8 key, tw_u32 now)
{
    e->ctrlpend = 0;
    e->kq[0] = mods;
    e->kq[1] = (tw_u16)(mods | (key << 8));
    e->kq[2] = mods;
    e->kq[3] = 0;
    e->kn = 4;
    e->ki = 0;
    e->kat = now;
}

static void key_steps(struct tw_engine *e, tw_u32 now)
{
    while (e->ki < e->kn && (tw_s32)(now - e->kat) >= 0) {
        tw_u16 s = e->kq[e->ki++];
        e->keys = (tw_u8)s;
        e->key = (tw_u8)(s >> 8);
        out(e, TW_OUT_ABS, 0, 0, 0, 0);
        e->kat = now + TW_KEY_MS;
    }
    if (e->ki >= e->kn) e->kn = e->ki = 0;
}

/* a pending click's button up, before anything else happens */
static void release_pending(struct tw_engine *e)
{
    if (!e->uppend) return;
    e->uppend = 0;
    buttons(e, 0);
}

static void click(struct tw_engine *e, tw_u8 b, tw_u16 x, tw_u16 y, tw_u32 now)
{
    release_pending(e);
    move(e, x, y);
    buttons(e, b);
    e->uppend = 1;
    e->upat = now + TW_CLICK_MS;
}

void tw_engine_config(struct tw_engine *e, const struct tw_config *c)
{
    e->cfg = *c;
}

void tw_engine_init(struct tw_engine *e, const struct tw_config *c, tw_emit_fn emit, tw_log_fn log, void *ctx)
{
    zero(e, sizeof(*e));
    if (c) e->cfg = *c;
    else tw_config_default(&e->cfg);
    e->emit = emit;
    e->log = log;
    e->ctx = ctx;
    e->p0 = e->p1 = -1;
    e->px = e->py = 32768U;
}

void tw_engine_reset(struct tw_engine *e)
{
    int i;
    e->uppend = 0;
    e->ctrlpend = 0;
    e->kn = e->ki = 0;
    if (e->key) { e->key = 0; out(e, TW_OUT_ABS, 0, 0, 0, 0); }
    if (e->keys) keys(e, 0);
    if (e->buttons) buttons(e, 0);
    for (i = 0; i < TW_MAXSLOTS; i++) e->t[i].used = 0;
    e->state = TWS_IDLE;
    e->p0 = e->p1 = -1;
    e->st.rawdown = 0;
}

int tw_engine_busy(const struct tw_engine *e)
{
    return e->state != TWS_IDLE || e->uppend || e->ctrlpend || e->kn;
}

int tw_engine_hold(const struct tw_engine *e, tw_u32 now)
{
    tw_u32 d;
    if (e->state == TWS_HELD) return 1000;
    if (e->state != TWS_PEND || !(e->cfg.flags & TWF_HOLD) || e->p0 < 0 || !e->cfg.hold_ms) return 0;
    d = now - e->tstate;
    if (d >= e->cfg.hold_ms) return 1000;
    return (int)(d * 1000UL / e->cfg.hold_ms);
}

/* the zoom's Ctrl up: now, or ZoomCtrlHold ms later (tw_engine_tick; the next touch sooner) */
static void zoom_ctrl_up(struct tw_engine *e, tw_u32 now)
{
    if (!(e->keys & TW_KEY_CTRL)) return;
    if (e->cfg.ctrl_hold) {
        e->ctrlpend = 1;
        e->ctrlat = now + e->cfg.ctrl_hold;
        return;
    }
    keys(e, (tw_u8)(e->keys & ~TW_KEY_CTRL));
}

static void ctrl_release(struct tw_engine *e)
{
    if (!e->ctrlpend) return;
    e->ctrlpend = 0;
    keys(e, (tw_u8)(e->keys & ~TW_KEY_CTRL));
}

static void setstate(struct tw_engine *e, int s, tw_u32 now)
{
    e->state = s;
    e->tstate = now;
}

static void click(struct tw_engine *e, tw_u8 b, tw_u16 x, tw_u16 y, tw_u32 now);

/* a three / four finger gesture's action at x, y */
static void act(struct tw_engine *e, int a, tw_u16 x, tw_u16 y, tw_u32 now)
{
    switch (a) {
    case TWA_MIDDLE: click(e, TW_BTN_MIDDLE, x, y, now); break;
    case TWA_RIGHT: click(e, TW_BTN_RIGHT, x, y, now); break;
    case TWA_NEXTAPP: combo(e, TW_KEY_ALT, TW_K_TAB, now); break;
    case TWA_PREVAPP: combo(e, TW_KEY_ALT | TW_KEY_SHIFT, TW_K_TAB, now); break;
    case TWA_START: combo(e, TW_KEY_CTRL, TW_K_ESC, now); break;
    case TWA_DESKTOP: combo(e, TW_KEY_WIN, TW_K_D, now); break;
    case TWA_BACK: combo(e, TW_KEY_ALT, TW_K_LEFT, now); break;
    case TWA_FORWARD: combo(e, TW_KEY_ALT, TW_K_RIGHT, now); break;
    case TWA_CLOSE: combo(e, TW_KEY_ALT, TW_K_F4, now); break;
    case TWA_TASKVIEW: combo(e, TW_KEY_WIN, TW_K_TAB, now); break;
    }
}

/* the centroid of every finger down */
static void centroid(const struct tw_engine *e, tw_s32 *x, tw_s32 *y)
{
    int i, n = 0;
    tw_s32 sx = 0, sy = 0;
    for (i = 0; i < TW_MAXSLOTS; i++)
        if (e->t[i].used) { sx += e->t[i].x; sy += e->t[i].y; n++; }
    *x = n ? sx / n : 0;
    *y = n ? sy / n : 0;
}

static int ntracks(const struct tw_engine *e);

static void multi_start(struct tw_engine *e, tw_u32 now)
{
    centroid(e, &e->cx0, &e->cy0);
    e->maxn = (tw_u8)ntracks(e);
    e->mswiped = 0;
    if (e->buttons && !e->uppend) buttons(e, 0);
    setstate(e, TWS_MULTI, now);
}

/* three or more fingers moved: far enough together, the swipe's action (once) */
static void multi_move(struct tw_engine *e, tw_u32 now)
{
    tw_s32 cx, cy, mx, my, lim = 4L * e->cfg.slop;
    int n = ntracks(e), dir, a;
    if (n > e->maxn) e->maxn = (tw_u8)n;
    if (e->mswiped || n < 3) return;
    centroid(e, &cx, &cy);
    mx = cx - e->cx0;
    my = cy - e->cy0;
    if (dist(mx, my) < lim) return;
    if (iabs(mx) >= iabs(my)) dir = mx < 0 ? TWD_LEFT : TWD_RIGHT;
    else dir = my < 0 ? TWD_UP : TWD_DOWN;
    a = e->maxn >= 4 ? e->cfg.sw4[dir] : e->cfg.sw3[dir];
    e->mswiped = 1;
    e->st.multis++;
    logf_(e, "gesture: %u-finger swipe, action %u", (long)(e->maxn >= 4 ? 4 : 3), (long)a);
    event(e, TWE_MULTI, e->maxn >= 4 ? 4 : 3, a, (tw_u16)cx, (tw_u16)cy);
    act(e, a, (tw_u16)cx, (tw_u16)cy, now);
}

/* ---- touch screens ---- */
static int moved(const struct tw_engine *e, const struct tw_track *t)
{
    return dist((tw_s32)t->x - t->x0, (tw_s32)t->y - t->y0) > e->cfg.slop;
}

static void two_start(struct tw_engine *e, tw_u32 now)
{
    struct tw_track *a = &e->t[e->p0], *b = &e->t[e->p1];
    e->d0 = e->dref = dist((tw_s32)a->x - b->x, (tw_s32)a->y - b->y);
    e->cx0 = ((tw_s32)a->x + b->x) / 2;
    e->cy0 = ((tw_s32)a->y + b->y) / 2;
    e->accx = e->accy = 0;
    setstate(e, TWS_TWO, now);
}

static void two_move(struct tw_engine *e, tw_u32 now)
{
    struct tw_track *a = &e->t[e->p0], *b = &e->t[e->p1];
    tw_s32 d = dist((tw_s32)a->x - b->x, (tw_s32)a->y - b->y);
    tw_s32 cx = ((tw_s32)a->x + b->x) / 2, cy = ((tw_s32)a->y + b->y) / 2;
    tw_s32 mx = cx - e->cx0, my = cy - e->cy0, m = dist(mx, my);
    tw_s32 dd = iabs(d - e->d0);
    const struct tw_config *c = &e->cfg;
    if (e->state == TWS_TWO) {
        /* the bigger of the two movements decides, once one is clear */
        if ((c->flags & TWF_ZOOM) && dd > 2 * (tw_s32)c->slop && dd > m) {
            setstate(e, TWS_ZOOM, now);
            e->dref = e->d0;            /* the change so far counts */
            e->st.zooms++;
            logf_(e, "gesture: zoom (distance %d)", (long)d, 0);
            event(e, TWE_ZOOM, 2, 0, (tw_u16)cx, (tw_u16)cy);
            keys(e, (tw_u8)(e->keys | TW_KEY_CTRL));
            e->tctrl = now;
        } else if ((c->flags & TWF_SCROLL) && m > c->slop && m >= dd) {
            setstate(e, TWS_SCROLL, now);
            e->st.scrolls++;
            logf_(e, "gesture: scroll", 0, 0);
            event(e, TWE_SCROLL, 2, 0, (tw_u16)cx, (tw_u16)cy);
        } else return;
    }
    if (e->state == TWS_SCROLL) {
        tw_s32 step = c->scroll_step ? c->scroll_step : 2600;
        tw_s16 wv = 0, wh = 0;
        e->accy += my;
        e->accx += mx;
        e->cx0 = cx;
        e->cy0 = cy;
        /* natural: the fingers move down, the content follows: the view goes up (wheel +) */
        while (e->accy >= step) { e->accy -= step; wv++; }
        while (e->accy <= -step) { e->accy += step; wv--; }
        while (e->accx >= step) { e->accx -= step; wh--; }
        while (e->accx <= -step) { e->accx += step; wh++; }
        if (!(c->flags & TWF_NATURAL)) { wv = (tw_s16)-wv; wh = (tw_s16)-wh; }
        if (!(c->flags & TWF_HSCROLL)) wh = 0;
        if (wv || wh) {
            e->st.notches += (tw_u32)(iabs(wv) + iabs(wh));
            logf_(e, "wheel %d hwheel %d", (long)wv, (long)wh);
            out(e, TW_OUT_ABS, 0, 0, wv, wh);
        }
    } else if (e->state == TWS_ZOOM) {
        tw_s32 pct = c->zoom_pct ? c->zoom_pct : 15;
        tw_s16 n = 0;
        if (now - e->tctrl < TW_CTRL_SETTLE) return;     /* the change waits (dref stays) */
        if (e->dref < 64) e->dref = 64;
        while (d * 100 >= e->dref * (100 + pct)) { e->dref = e->dref * (100 + pct) / 100; n++; }
        while (d * (100 + pct) <= e->dref * 100 && e->dref > 64) { e->dref = e->dref * 100 / (100 + pct); n--; }
        if (n) {
            e->st.notches += (tw_u32)iabs(n);
            logf_(e, "zoom %d (Ctrl + wheel)", (long)n, 0);
            out(e, TW_OUT_ABS, 0, 0, n, 0);
        }
    }
}

/* every finger is up: the gesture ends */
static void touch_end(struct tw_engine *e, tw_u32 now)
{
    const struct tw_config *c = &e->cfg;
    tw_u16 x = e->gx, y = e->gy;
    switch (e->state) {
    case TWS_PEND:
        if ((c->flags & TWF_DBLSNAP) && now - e->lasttap < c->dbl_ms &&
            dist((tw_s32)x - e->tapx, (tw_s32)y - e->tapy) <= c->dbl_slop) {
            x = e->tapx;
            y = e->tapy;
            e->st.dbltaps++;
            e->lasttap = 0;
            logf_(e, "gesture: double tap", 0, 0);
        } else {
            e->lasttap = now;
            e->tapx = x;
            e->tapy = y;
        }
        e->st.taps++;
        logf_(e, "gesture: tap %u,%u", (long)x, (long)y);
        event(e, e->lasttap ? TWE_TAP : TWE_DTAP, 1, 0, x, y);
        click(e, TW_BTN_LEFT, x, y, now);
        break;
    case TWS_HELD:
        logf_(e, "gesture: hold -> right click %u,%u", (long)x, (long)y);
        event(e, TWE_RCLICK, 1, 0, x, y);
        click(e, TW_BTN_RIGHT, x, y, now);
        break;
    case TWS_DRAG:
        buttons(e, 0);
        logf_(e, "gesture: drag end", 0, 0);
        break;
    case TWS_TWO:
        if ((c->flags & TWF_TWOTAP) && now - e->tstate <= c->twotap_ms) {
            e->st.twotaps++;
            logf_(e, "gesture: two-finger tap -> right click %u,%u", (long)x, (long)y);
            event(e, TWE_TWOTAP, 2, 0, x, y);
            click(e, TW_BTN_RIGHT, x, y, now);
        }
        break;
    case TWS_ZOOM:
        zoom_ctrl_up(e, now);
        break;
    case TWS_MULTI:
        /* lifted soon without a swipe: a tap of three / four fingers */
        if (!e->mswiped && now - e->tstate <= 2UL * c->twotap_ms) {
            int a = e->maxn >= 4 ? c->tap4 : c->tap3;
            tw_s32 cx = e->cx0, cy = e->cy0;
            e->st.multis++;
            logf_(e, "gesture: %u-finger tap, action %u", (long)(e->maxn >= 4 ? 4 : 3), (long)a);
            event(e, TWE_MULTI, e->maxn >= 4 ? 4 : 3, a, (tw_u16)cx, (tw_u16)cy);
            act(e, a, (tw_u16)cx, (tw_u16)cy, now);
        }
        break;
    }
    if (e->buttons && !e->uppend) buttons(e, 0);
    if (e->keys && !e->ctrlpend && !e->kn) keys(e, 0);
    e->p0 = e->p1 = -1;
    setstate(e, TWS_IDLE, now);
}

static int ntracks(const struct tw_engine *e)
{
    int i, n = 0;
    for (i = 0; i < TW_MAXSLOTS; i++) if (e->t[i].used) n++;
    return n;
}

static void touch_frame(struct tw_engine *e, tw_u32 now)
{
    int n = ntracks(e), i;
    const struct tw_config *c = &e->cfg;
    if (n > e->maxn) e->maxn = (tw_u8)n;
    if (n == 0) {
        if (e->state != TWS_IDLE) touch_end(e, now);
        return;
    }
    /* the gesture's fingers: lifted ones are dropped */
    if (e->p0 >= 0 && !e->t[e->p0].used) e->p0 = -1;
    if (e->p1 >= 0 && !e->t[e->p1].used) e->p1 = -1;
    switch (e->state) {
    case TWS_IDLE:
        release_pending(e);
        for (i = 0; i < TW_MAXSLOTS && !e->t[i].used; i++) ;
        e->p0 = i;
        e->p1 = -1;
        e->maxn = (tw_u8)n;
        e->gx = e->t[i].x0;
        e->gy = e->t[i].y0;
        move(e, e->gx, e->gy);
        setstate(e, TWS_PEND, now);
        /* more fingers in the same frame: two (or three, four) at once */
        if (n >= 3 && (c->flags & TWF_MULTI)) {
            multi_start(e, now);
        } else if (n >= 2) {
            for (i = e->p0 + 1; i < TW_MAXSLOTS && !e->t[i].used; i++) ;
            e->p1 = i;
            two_start(e, now);
        }
        return;
    case TWS_MULTI:
        multi_move(e, now);
        return;
    case TWS_PEND:
    case TWS_HELD:
        if (e->p0 < 0) {                    /* the first finger went, another stays */
            setstate(e, TWS_WAIT, now);
            return;
        }
        if (n >= 3 && (c->flags & TWF_MULTI)) {
            multi_start(e, now);
            return;
        }
        if (n >= 2) {
            for (i = 0; i < TW_MAXSLOTS && (!e->t[i].used || i == e->p0); i++) ;
            e->p1 = i;
            two_start(e, now);
            return;
        }
        if (e->state == TWS_PEND && moved(e, &e->t[e->p0])) {
            /* a drag: the button goes down where the finger went down */
            move(e, e->t[e->p0].x0, e->t[e->p0].y0);
            buttons(e, TW_BTN_LEFT);
            e->st.drags++;
            logf_(e, "gesture: drag from %u,%u", (long)e->t[e->p0].x0, (long)e->t[e->p0].y0);
            event(e, TWE_DRAG, 1, 0, e->t[e->p0].x0, e->t[e->p0].y0);
            setstate(e, TWS_DRAG, now);
            move(e, e->t[e->p0].x, e->t[e->p0].y);
        }
        return;
    case TWS_DRAG:
        if (e->p0 < 0) {
            buttons(e, 0);
            setstate(e, TWS_WAIT, now);
            return;
        }
        move(e, e->t[e->p0].x, e->t[e->p0].y);
        return;
    case TWS_TWO:
    case TWS_SCROLL:
    case TWS_ZOOM:
        /* a third finger before the two decided: three fingers */
        if (e->state == TWS_TWO && n >= 3 && (c->flags & TWF_MULTI)) {
            multi_start(e, now);
            return;
        }
        if (e->p0 < 0 || e->p1 < 0) {
            /* one of the two went: the gesture is over until all are up (a two-finger tap
               still counts when the second goes soon after the first) */
            if (e->state == TWS_TWO && (c->flags & TWF_TWOTAP) && now - e->tstate <= c->twotap_ms) return;
            if (e->state == TWS_ZOOM) zoom_ctrl_up(e, now);
            setstate(e, TWS_WAIT, now);
            return;
        }
        two_move(e, now);
        return;
    }
}

/* ---- the tracker ---- */
static void track(struct tw_engine *e, const struct tw_frame *f, tw_u32 now)
{
    int i, k;
    for (i = 0; i < TW_MAXSLOTS; i++) e->t[i].seen = 0;
    for (k = 0; k < f->n; k++) {
        const struct tw_contact *c = &f->c[k];
        struct tw_track *t = NULL;
        tw_u16 x = c->x, y = c->y;
        if (!(c->flags & TW_CF_TIP)) continue;
        tw_cal_map(e, &x, &y);
        e->st.rawdown = 1;
        e->st.scrx = x;
        e->st.scry = y;
        for (i = 0; i < TW_MAXSLOTS; i++)
            if (e->t[i].used && e->t[i].id == c->id) { t = &e->t[i]; break; }
        if (!t) {
            for (i = 0; i < TW_MAXSLOTS; i++)
                if (!e->t[i].used) { t = &e->t[i]; break; }
            if (!t) continue;
            t->used = 1;
            t->id = c->id;
            t->x0 = x;
            t->y0 = y;
            t->t0 = now;
        }
        t->seen = 1;
        t->x = x;
        t->y = y;
    }
    for (i = 0; i < TW_MAXSLOTS; i++)
        if (e->t[i].used && !e->t[i].seen) e->t[i].used = 0;
    k = ntracks(e);
    if (k) e->st.rawseq++;
    else e->st.rawdown = 0;
    if (k > e->st.maxn) e->st.maxn = (tw_u8)k;
}

/* ---- pens ---- */
static void pen_frame(struct tw_engine *e, const struct tw_frame *f, tw_u32 now)
{
    tw_u16 x, y;
    tw_u8 b = 0;
    const struct tw_contact *c = f->n ? &f->c[0] : NULL;
    if (!c || !(c->flags & (TW_CF_RANGE | TW_CF_TIP))) {
        if (e->buttons) buttons(e, 0);
        setstate(e, TWS_IDLE, now);
        e->st.rawdown = 0;
        return;
    }
    x = c->x;
    y = c->y;
    tw_cal_map(e, &x, &y);
    e->st.rawdown = (c->flags & TW_CF_TIP) != 0;
    if (e->st.rawdown) e->st.rawseq++;
    e->st.scrx = x;
    e->st.scry = y;
    if (c->flags & TW_CF_TIP) b = (c->flags & (TW_CF_BARREL | TW_CF_ERASER)) ? TW_BTN_RIGHT : TW_BTN_LEFT;
    release_pending(e);
    if (e->state != TWS_PEN) setstate(e, TWS_PEN, now);
    move(e, x, y);
    buttons(e, b);
}

/* ---- touch pads ---- */
static void pad_frame(struct tw_engine *e, const struct tw_frame *f, tw_u32 now)
{
    int n = ntracks(e);
    const struct tw_config *c = &e->cfg;
    if (e->uppend && (tw_s32)(now - e->upat) >= 0) release_pending(e);
    if (e->ctrlpend && (tw_s32)(now - e->ctrlat) >= 0) ctrl_release(e);
    if (!e->uppend && f->buttons != (e->buttons & 7) && e->state != TWS_TWO && e->state != TWS_SCROLL && e->state != TWS_ZOOM) {
        /* the pad's own button: with two fingers on the pad a right click */
        tw_u8 b = f->buttons;
        if (b == TW_BTN_LEFT && n >= 2) b = TW_BTN_RIGHT;
        buttons(e, b);
        e->padmoved = 1;
    }
    if (n == 0) {
        if (e->state == TWS_PAD && !e->padmoved && now - e->tstate <= c->tap_ms) {
            e->st.taps++;
            logf_(e, "gesture: pad tap", 0, 0);
            release_pending(e);
            buttons(e, TW_BTN_LEFT);
            e->uppend = 1;
            e->upat = now + TW_CLICK_MS;
        } else if (e->state == TWS_TWO && (c->flags & TWF_TWOTAP) && now - e->tstate <= c->twotap_ms) {
            e->st.twotaps++;
            logf_(e, "gesture: pad two-finger tap -> right click", 0, 0);
            release_pending(e);
            buttons(e, TW_BTN_RIGHT);
            e->uppend = 1;
            e->upat = now + TW_CLICK_MS;
        }
        if (e->state == TWS_ZOOM) zoom_ctrl_up(e, now);
        e->p0 = e->p1 = -1;
        setstate(e, TWS_IDLE, now);
        return;
    }
    if (e->p0 >= 0 && !e->t[e->p0].used) e->p0 = -1;
    if (e->p1 >= 0 && !e->t[e->p1].used) e->p1 = -1;
    if (e->state == TWS_IDLE || (e->state == TWS_PAD && e->p0 < 0)) {
        int i;
        for (i = 0; i < TW_MAXSLOTS && !e->t[i].used; i++) ;
        e->p0 = i;
        e->padx = e->t[i].x;
        e->pady = e->t[i].y;
        e->remx = e->remy = 0;
        if (e->state == TWS_IDLE) { e->padmoved = 0; setstate(e, TWS_PAD, now); }
    }
    if (e->state == TWS_PAD && n >= 2) {
        int i;
        for (i = 0; i < TW_MAXSLOTS && (!e->t[i].used || i == e->p0); i++) ;
        e->p1 = i;
        two_start(e, now);
        return;
    }
    if (e->state == TWS_PAD) {
        struct tw_track *t = &e->t[e->p0];
        tw_s32 dx = ((tw_s32)t->x - e->padx) * c->pad_speed + e->remx;
        tw_s32 dy = ((tw_s32)t->y - e->pady) * c->pad_speed + e->remy;
        tw_s32 mx = dx / 65536L, my = dy / 65536L;
        e->remx = dx - mx * 65536L;
        e->remy = dy - my * 65536L;
        e->padx = t->x;
        e->pady = t->y;
        if (moved(e, t)) e->padmoved = 1;
        if (mx || my) {
            struct tw_out o;
            o.flags = TW_OUT_REL;
            o.buttons = e->buttons;
            o.keys = e->keys;
            o.key = e->key;
            o.x = e->px;
            o.y = e->py;
            o.dx = (tw_s16)mx;
            o.dy = (tw_s16)my;
            o.wheel = o.hwheel = 0;
            if (e->emit) e->emit(e->ctx, &o);
        }
        return;
    }
    if (e->state == TWS_TWO || e->state == TWS_SCROLL || e->state == TWS_ZOOM) {
        if (e->p0 < 0 || e->p1 < 0) {
            if (e->state == TWS_TWO && now - e->tstate <= c->twotap_ms) return;
            if (e->state == TWS_ZOOM) zoom_ctrl_up(e, now);
            setstate(e, TWS_WAIT, now);
            return;
        }
        two_move(e, now);
    }
}

/* ---- mouse collections ---- */
static void mouse_frame(struct tw_engine *e, const struct tw_frame *f)
{
    struct tw_out o;
    tw_u16 x, y;
    e->buttons = f->buttons;
    if (f->rel) {
        o.flags = TW_OUT_REL;
        o.dx = f->dx;
        o.dy = f->dy;
    } else {
        x = f->c[0].x;
        y = f->c[0].y;
        tw_cal_map(e, &x, &y);
        e->st.rawdown = (f->c[0].flags & TW_CF_TIP) != 0;
        if (e->st.rawdown) e->st.rawseq++;
        e->st.scrx = x;
        e->st.scry = y;
        e->px = x;
        e->py = y;
        o.flags = TW_OUT_ABS;
        o.dx = o.dy = 0;
    }
    o.buttons = e->buttons;
    o.keys = e->keys;
    o.key = e->key;
    o.x = e->px;
    o.y = e->py;
    o.wheel = f->wheel;
    o.hwheel = 0;
    if (e->emit) e->emit(e->ctx, &o);
}

void tw_engine_frame(struct tw_engine *e, const struct tw_frame *f, tw_u32 now)
{
    e->st.frames++;
    switch (f->app) {
    case TW_APP_MOUSE:
        mouse_frame(e, f);
        return;
    case TW_APP_PEN:
        if (!(e->cfg.flags & TWF_PENHOLD)) {
            pen_frame(e, f, now);
            return;
        }
        /* with press and hold: as a finger (the hover is lost) */
        track(e, f, now);
        touch_frame(e, now);
        break;
    case TW_APP_TOUCHPAD:
        track(e, f, now);
        if (e->ctrlpend && ntracks(e)) ctrl_release(e);
        pad_frame(e, f, now);
        return;
    default:
        track(e, f, now);
        if (e->ctrlpend && ntracks(e) && e->state == TWS_IDLE) ctrl_release(e);   /* the next touch */
        if (e->state == TWS_WAIT && ntracks(e) == 0) {
            touch_end(e, now);
            return;
        }
        if (e->state == TWS_WAIT) return;
        touch_frame(e, now);
        break;
    }
    tw_engine_tick(e, now);
}

/* the hold time passed with the finger still: the right click comes on release */
void tw_engine_tick(struct tw_engine *e, tw_u32 now)
{
    if (e->kn) key_steps(e, now);
    if (e->uppend && (tw_s32)(now - e->upat) >= 0) release_pending(e);
    if (e->ctrlpend && (tw_s32)(now - e->ctrlat) >= 0) ctrl_release(e);
    /* zoom notches held back after Ctrl went down come now, also without new reports */
    if (e->state == TWS_ZOOM && e->p0 >= 0 && e->p1 >= 0 && e->t[e->p0].used && e->t[e->p1].used &&
        now - e->tctrl >= TW_CTRL_SETTLE)
        two_move(e, now);
    if (e->state == TWS_PEND && e->p0 >= 0 && (e->cfg.flags & TWF_HOLD) &&
        now - e->tstate >= e->cfg.hold_ms && !moved(e, &e->t[e->p0])) {
        e->st.holds++;
        logf_(e, "gesture: hold %u ms", (long)(now - e->tstate), 0);
        event(e, TWE_HELD, 1, 0, e->gx, e->gy);
        setstate(e, TWS_HELD, now);
    }
}

/* the contacts now and the feedback's view (TWCTL's helper; twproto.h) */
void tw_touch_fill(struct tw_touch *t, const struct tw_engine *e, tw_u32 now)
{
    tw_u8 *b = (tw_u8 *)t;
    unsigned k;
    int i;
    for (k = 0; k < sizeof(*t); k++) b[k] = 0;
    t->magic = TW_MAGIC;
    t->seq = (tw_u16)e->st.frames;
    t->state = (tw_u8)e->state;
    t->px = e->px;
    t->py = e->py;
    t->hold = (tw_u16)tw_engine_hold(e, now);
    t->evseq = e->evseq;
    t->ev = e->ev;
    t->evn = e->evn;
    t->evact = e->evact;
    t->evx = e->evx;
    t->evy = e->evy;
    t->time = now;
    for (i = 0; i < TW_MAXSLOTS && t->n < TW_MAXTOUCH; i++)
        if (e->t[i].used) {
            struct tw_tpoint *p = &t->p[t->n++];
            p->id = e->t[i].id;
            p->flags = TWT_DOWN;
            p->x = e->t[i].x;
            p->y = e->t[i].y;
        }
}
