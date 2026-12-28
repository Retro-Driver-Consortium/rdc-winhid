/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * synpad: a Synaptics PS/2 TouchPad on the i8042 aux port, modelled on the
 * pad of the HP Mini 5103 netbook (Synaptics TouchPad firmware 7.4, model 1,
 * two separate buttons below the pad, no ClickPad) for driver tests.
 *
 *   -device synpad,id=tp[,profile=nav50][,clickpad=on][,imps=on]
 *          [,reset-ms=300][,trace=on][,ident=N][,model=N][,caps=N]
 *          [,ext=N][,ext0c=N][,xmax=N][,ymax=N][,fwid=N][,board=N]
 *
 * The empty profile selects the HP Mini 5103. nav50 selects the Acer Aspire
 * One NAV50 (7.2, model 1, two separate buttons, no ClickPad). Profile
 * defaults are applied at realize time. Explicit properties take precedence
 * regardless of argument order, even when set to the HP default or zero.
 * Coordinates are reported in two-unit steps by the min/max queries.
 *
 * Opt-in: without the device the emulated PS/2 mouse is unchanged.  With it
 * every byte the guest writes to the aux device comes here (the emulated
 * mouse stays silent) and the pad answers as the Synaptics TouchPad
 * Interfacing Guide (510-000080 / ACF126) describes:
 *
 *  - Relative (mouse compatible) mode after power-on, Reset (FF) and Set
 *    Defaults (F6): 3-byte packets; the firmware's own gestures (a tap is a
 *    left click, tap-and-a-half drags) unless DisGest is set in the mode byte;
 *    the physical buttons.  Read Device Type is 00h; the IntelliMouse
 *    sample-rate knock is not recognised (imps=on: it is, ID 03h, 4 bytes).
 *  - Reset (FF) and Set Defaults (F6) clear only the Absolute bit of the
 *    mode byte; the other bits (Rate, Sleep, DisGest, Wmode) stay.
 *  - Special commands: four Set Resolution (E8) commands carry an 8-bit
 *    argument; followed by Status Request (E9) it is a query (identify 00h,
 *    modes 01h, capabilities 02h, model 03h, resolution 08h, extended
 *    capabilities 09h and 0Ch, firmware ID 0Ah, maximum coordinates 0Dh),
 *    followed by Set Sample
 *    Rate (F3) 14h it sets the mode byte, F3 C8h after argument 03h turns on
 *    the advanced gesture mode (when ext0c says so). The board ID occupies
 *    the high six bits of the first byte and all of the second byte of
 *    modes query 01h. The HP profile retains its legacy 01h and 0Ah replies
 *    when board and fwid are zero.
 *  - Absolute mode: 6-byte packets (W mode when bit 0 of the mode byte is set)
 *    at 40 or 80 packets per second while the finger touches or a button
 *    changes, and for one second after the finger lifts and the buttons stop
 *    changing (Z = 0).
 *  - Invalid commands are answered with Resend (FEh), a second invalid one in
 *    a row with Error (FCh).  A command aborts a packet that is being sent.
 *  - Bytes leave at the pace of the PS/2 clock (one per millisecond) and only
 *    when the controller has taken the previous one; Reset answers ACK at once
 *    and AAh 00h after reset-ms.
 *
 * Touches (qom-set /machine/peripheral/tp touch "<frame>"):
 *   ""                    no finger
 *   "x:y [z=N] [w=N] [f=N] [b=N] [second=x:y]"
 *                         a finger at x, y in per mille of the pad (y
 *                         downwards), pressure z (default 60), width w
 *                         (default 5), f fingers (W 0 for two, 1 for three in
 *                         W mode), buttons b (bit 0 left / the ClickPad's
 *                         button, bit 1 right). Advanced gesture streaming
 *                         reports second=x:y for two or more fingers, using
 *                         the primary position if second is omitted.
 *   "b=N"                 the buttons alone, no finger
 * The pad keeps reporting the last frame at its packet rate.
 * Properties to read back: "mode" (the mode byte), "commands" (bytes written
 * by the guest), "resets" (FF commands), "queries" (E9 special queries),
 * "modesets" (mode byte writes).  trace=on logs every byte to stderr.
 *
 * A TrackPoint on the pass-through port: synpad_guest.h.
 *
 * This work is licensed under the terms of the GNU GPL, version 2 or later.
 */

#include "qemu/osdep.h"
#include "hw/core/qdev-properties.h"
#include "hw/input/ps2.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "qapi/visitor.h"
#include "qom/object.h"
#include "qemu/cutils.h"
#include "synpad_guest.h"

#define TYPE_SYNPAD "synpad"
OBJECT_DECLARE_SIMPLE_TYPE(SynPad, SYNPAD)

#define FIFO 1024

/* Coordinate bounds in the 13-bit packet and sliced query formats. */
#define XMIN 1472
#define YMIN 1408
#define COORD_MAX 8190

typedef struct SynPadProfileValue {
    uint32_t value;
    bool overridden;
} SynPadProfileValue;

struct SynPad {
    DeviceState parent_obj;
    /* properties */
    char *profile;
    bool nav50;
    SynPadProfileValue ident, caps, ext, ext0c, xmax, ymax, fwid, board;
    uint32_t model;
    bool clickpad, imps, trace;
    uint32_t reset_ms;
    uint32_t commands, resets, queries, modesets;
    /* the port */
    PS2MouseState *mouse;
    QEMUTimer *byte_timer, *pkt_timer, *bat_timer, *tap_timer;
    uint8_t fifo[FIFO];
    int fh, ft;
    int64_t next_byte;
    /* PS/2 state */
    bool in_bat;
    bool enabled, remote, wrap, scale21;
    uint8_t rate, res;
    int arg_for;                /* E8 / F3 waiting for its argument */
    int bad;                    /* the previous byte was invalid */
    int ne8;                    /* Set Resolution commands in a row */
    uint8_t e8arg;              /* their argument, two bits each */
    int last_e8arg_valid;
    uint8_t last_query;
    uint8_t knock[3];
    bool im;                    /* IntelliMouse mode (imps=on) */
    /* Synaptics */
    uint8_t mode;
    bool agm;
    /* the finger */
    bool touch;
    int x, y, z, w, f, btn;
    int second_x, second_y;
    int px, py;                 /* previous position (relative mode) */
    int sent_btn;
    int64_t touch_ms, lift_ms, change_ms;
    int travel;
    bool tap_held, tap_drag;
    /* the pass-through port */
    char *guest_name;
    SynGuest guest;
};

static SynPad *the_pad;
static int (*prev_hook)(PS2MouseState *s, int val);

static int64_t now_ms(void)
{
    return qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL);
}

static void out(SynPad *s, uint8_t b)
{
    if ((s->ft + 1) % FIFO != s->fh) {
        s->fifo[s->ft] = b;
        s->ft = (s->ft + 1) % FIFO;
    }
    if (!timer_pending(s->byte_timer)) {
        timer_mod(s->byte_timer, MAX(now_ms(), s->next_byte));
    }
}

/* one byte to the controller when it has taken the previous one, one per ms */
static void byte_tick(void *opaque)
{
    SynPad *s = opaque;
    PS2State *ps2 = PS2_DEVICE(s->mouse);

    if (s->fh == s->ft) {
        return;
    }
    if (ps2->queue.count == 0 && now_ms() >= s->next_byte) {
        ps2_queue(ps2, s->fifo[s->fh]);
        s->fh = (s->fh + 1) % FIFO;
        s->next_byte = now_ms() + 1;
    }
    if (s->fh != s->ft) {
        timer_mod(s->byte_timer, now_ms() + 1);
    }
}

static void flush_out(SynPad *s)
{
    s->fh = s->ft = 0;
}

/* ---- packets ---- */

static int pad_x(SynPad *s, int x)
{
    return XMIN + x * (s->xmax.value - XMIN) / 1000;
}

static int pad_y(SynPad *s, int y)
{
    /* Synaptics: y upwards */
    return s->ymax.value - y * (s->ymax.value - YMIN) / 1000;
}

/* A byte of the pass-through device: byte 1 of a W=3 packet. */
static void guest_packet(SynPad *s, uint8_t b1, uint8_t b4, uint8_t b5)
{
    out(s, 0x84);
    out(s, b1);
    out(s, 0x00);
    out(s, 0xc4);
    out(s, b4);
    out(s, b5);
}

static void agm_packet(SynPad *s)
{
    int x = pad_x(s, s->second_x) >> 1;
    int y = pad_y(s, s->second_y) >> 1;
    int z = (s->z & 0x7f) >> 1;

    /* W=2, AGM packet type 1 (secondary position and pressure). */
    out(s, 0x84);
    out(s, x & 0xff);
    out(s, y & 0xff);
    out(s, 0xc0 | (z & 0x30));
    out(s, ((y >> 4) & 0xf0) | (x >> 8));
    out(s, 0x10 | (z & 0x0f));
}

static void abs_packet(SynPad *s)
{
    int x = s->touch ? pad_x(s, s->x) : 0, y = s->touch ? pad_y(s, s->y) : 0, z = s->touch ? s->z : 0;
    int w = s->touch ? (s->f >= 3 ? 1 : s->f == 2 ? 0 : s->w) : 0;
    int l = s->btn & 1, r = (s->btn >> 1) & 1;
    uint8_t p[6];
    int l3 = l, r3 = r;

    if (s->clickpad) {
        /* ClickPad: the click is the XOR of the left bits of bytes 1 and 4 */
        l = (s->btn & 3) != 0;
        r = 0;
        l3 = 0;
        r3 = 0;
    }
    if (s->mode & 0x01) {
        p[0] = (uint8_t)(0x80 | ((w & 0x0C) << 2) | ((w & 0x02) << 1) | (r << 1) | l);
        p[3] = (uint8_t)(0xC0 | ((y & 0x1000) >> 7) | ((x & 0x1000) >> 8) | ((w & 1) << 2) | (r3 << 1) | l3);
    } else {
        /* no W: byte 1 bits 5, 4 are the finger / gesture bits */
        p[0] = (uint8_t)(0x80 | (z ? 0x20 : 0) | (r << 1) | l);
        p[3] = (uint8_t)(0xC0 | ((y & 0x1000) >> 7) | ((x & 0x1000) >> 8) | (r3 << 1) | l3);
    }
    p[1] = (uint8_t)(((y >> 4) & 0xF0) | ((x >> 8) & 0x0F));
    p[2] = (uint8_t)z;
    p[4] = (uint8_t)x;
    p[5] = (uint8_t)y;
    for (int i = 0; i < 6; i++) {
        out(s, p[i]);
    }
}

static void rel_packet(SynPad *s, int dx, int dy, int btn)
{
    if (dx > 255) dx = 255;
    if (dx < -255) dx = -255;
    if (dy > 255) dy = 255;
    if (dy < -255) dy = -255;
    out(s, (uint8_t)(0x08 | (btn & 7) | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0)));
    out(s, (uint8_t)dx);
    out(s, (uint8_t)dy);
    if (s->im) {
        out(s, 0);
    }
    s->sent_btn = btn;
}

static int rel_buttons(SynPad *s)
{
    int b = s->btn & 3;
    if (s->clickpad && b) {
        b = 1;
    }
    if (s->tap_held || s->tap_drag) {
        b |= 1;
    }
    return b;
}

static void tap_end(void *opaque)
{
    SynPad *s = opaque;

    if (s->tap_held && !s->tap_drag) {
        s->tap_held = false;
        if (s->enabled && !s->remote && !(s->mode & 0x80)) {
            rel_packet(s, 0, 0, rel_buttons(s));
        }
    }
}

/* the packet timer: absolute packets at the mode's rate, relative motion */
static void pkt_tick(void *opaque)
{
    SynPad *s = opaque;
    int64_t t = now_ms();
    bool absolute = (s->mode & 0x80) != 0;
    int period = absolute ? ((s->mode & 0x40) ? 12 : 25) : (s->rate ? 1000 / s->rate : 10);

    if (period < 5) {
        period = 5;
    }
    if (!s->enabled || s->remote || s->in_bat) {
        timer_mod(s->pkt_timer, t + period);
        return;
    }
    if (absolute) {
        /* while touched, and one second after the finger lifted and the buttons stopped */
        if (s->touch || t - MAX(s->lift_ms, s->change_ms) < 1000) {
            if (s->fh == s->ft) {
                if (s->agm && (s->mode & 0x01) && s->touch && s->f >= 2) {
                    agm_packet(s);
                }
                abs_packet(s);
            }
        }
    } else {
        int dx = 0, dy = 0, b = rel_buttons(s);
        if (s->touch) {
            /* about 1 count per 6 pad units: the pad is ~4000 units wide */
            int nx = pad_x(s, s->x), ny = pad_y(s, s->y);
            dx = (nx - s->px) / 6;
            dy = (ny - s->py) / 6;
            s->px += dx * 6;
            s->py += dy * 6;
        }
        if ((dx || dy || b != s->sent_btn) && s->fh == s->ft) {
            rel_packet(s, dx, dy, b);
        }
    }
    timer_mod(s->pkt_timer, t + period);
}

/* ---- commands ---- */

static void status_bytes(SynPad *s)
{
    out(s, (uint8_t)((s->remote ? 0x40 : 0) | (s->enabled ? 0x20 : 0) | (s->scale21 ? 0x10 : 0) |
                     ((s->btn & 1) ? 0x04 : 0) | ((s->btn & 2) ? 0x01 : 0)));
    out(s, s->res);
    out(s, s->rate);
}

static uint32_t query_coords(uint32_t x, uint32_t y)
{
    return ((x >> 5) << 16) | (((y >> 1) & 0xf) << 12) |
           (((x >> 1) & 0xf) << 8) | (y >> 5);
}

static void query(SynPad *s, uint8_t q)
{
    uint32_t v;

    s->queries++;
    switch (q) {
    case 0x00: v = s->ident.value; break;
    case 0x01:                                  /* modes / board ID */
        v = 0x3B4700;
        if (s->nav50 || s->board.value) {
            v = ((s->board.value & 0x3f00) << 10) |
                ((s->board.value & 0xff) << 8);
        }
        v |= s->mode;
        break;
    case 0x02: v = s->caps.value; break;
    case 0x03: v = s->model; break;
    case 0x08: v = 0x558040; break;             /* 85 x 64 units per mm */
    case 0x09: v = s->ext.value; break;
    case 0x0A:                                  /* firmware ID */
        v = s->nav50 || s->fwid.value ? s->fwid.value : s->ident.value;
        break;
    case 0x0C: v = s->ext0c.value | (s->clickpad ? 0x100000 : 0); break;
    case 0x0D: v = query_coords(s->xmax.value, s->ymax.value); break;
    case 0x0F: v = query_coords(XMIN, YMIN); break;
    default:
        v = s->ident.value;                     /* undefined queries */
        break;
    }
    out(s, (uint8_t)(v >> 16));
    out(s, (uint8_t)(v >> 8));
    out(s, (uint8_t)v);
}

static void set_defaults(SynPad *s)
{
    s->enabled = false;
    s->remote = false;
    s->scale21 = false;
    s->rate = 100;
    s->res = 2;                                 /* 4 counts per mm */
    s->mode &= (uint8_t)~0x80;                  /* only the Absolute bit */
    s->im = false;
    s->agm = false;
    s->ne8 = 0;
    s->tap_held = s->tap_drag = false;
}

static void bat_done(void *opaque)
{
    SynPad *s = opaque;

    s->in_bat = false;
    out(s, 0xAA);
    out(s, 0x00);
}

static void trace(SynPad *s, const char *what, int b)
{
    if (s->trace) {
        fprintf(stderr, "synpad: %" PRId64 " ms: %s %02x (mode %02x%s)\n", now_ms(), what, b, s->mode,
                s->enabled ? ", streaming" : "");
    }
}

static void command(SynPad *s, uint8_t b)
{
    s->commands++;
    trace(s, s->arg_for ? "arg" : "cmd", b);
    if (s->in_bat) {
        return;                                 /* no answer during the self test */
    }
    if (s->wrap && b != 0xEC && b != 0xFF) {
        out(s, b);
        return;
    }
    if (s->arg_for) {
        int c = s->arg_for;
        s->arg_for = 0;
        if (c == 0xE8) {
            if (b > 3) {
                out(s, s->bad ? 0xFC : 0xFE);
                s->bad = 1;
                s->ne8 = 0;
                return;
            }
            s->bad = 0;
            flush_out(s);
            out(s, 0xFA);
            s->res = b;
            s->e8arg = (uint8_t)((s->e8arg << 2) | b);     /* the last four count */
            if (s->ne8 < 4) {
                s->ne8++;
            }
            return;
        }
        /* F3 */
        s->bad = 0;
        flush_out(s);
        out(s, 0xFA);
        if (s->ne8 == 4) {
            /* special command: mode byte, advanced gesture mode, pass-through */
            if (b == 0x14) {
                s->mode = s->e8arg;
                s->modesets++;
                trace(s, "mode byte", s->mode);
                if (s->mode & 0x80) {
                    s->sent_btn = -1;
                }
            } else if (b == 0xC8 && s->e8arg == 0x03 &&
                       (s->ext0c.value & 0x080000)) {
                s->agm = true;
            }
            s->ne8 = 0;
            if (b == 0x28 && s->guest.variant) {
                uint8_t reply[3];
                int i, n = syn_guest_byte(&s->guest, s->e8arg, reply);

                trace(s, "guest byte", s->e8arg);
                for (i = 0; i < n; i++) {
                    guest_packet(s, reply[i], 0, 0);
                }
            }
            return;
        }
        s->ne8 = 0;
        s->rate = b;
        if (s->imps) {
            s->knock[0] = s->knock[1];
            s->knock[1] = s->knock[2];
            s->knock[2] = b;
            if (s->knock[0] == 200 && s->knock[1] == 100 && s->knock[2] == 80) {
                s->im = true;
            }
        }
        return;
    }
    switch (b) {
    case 0xE6: case 0xE7: case 0xE9: case 0xEA: case 0xEB: case 0xEC: case 0xEE:
    case 0xF0: case 0xF2: case 0xF4: case 0xF5: case 0xF6: case 0xFE: case 0xFF:
    case 0xE8: case 0xF3:
        break;
    default:
        out(s, s->bad ? 0xFC : 0xFE);
        s->bad = 1;
        s->ne8 = 0;
        return;
    }
    s->bad = 0;
    if (b == 0xFE) {
        return;                                 /* resend: nothing kept to resend here */
    }
    flush_out(s);                               /* a command ends the packet being sent */
    out(s, 0xFA);
    if (b == 0xE8 || b == 0xF3) {
        s->arg_for = b;
        return;
    }
    switch (b) {
    case 0xE6:
        s->scale21 = false;
        break;
    case 0xE7:
        s->scale21 = true;
        break;
    case 0xE9:
        if (s->ne8 == 4) {
            s->last_query = s->e8arg;
            query(s, s->e8arg);
        } else {
            status_bytes(s);
        }
        break;
    case 0xEA:
        s->remote = false;
        break;
    case 0xEB:
        if (s->mode & 0x80) {
            abs_packet(s);
        } else {
            rel_packet(s, 0, 0, rel_buttons(s));
        }
        break;
    case 0xEC:
        s->wrap = false;
        break;
    case 0xEE:
        s->wrap = true;
        break;
    case 0xF0:
        s->remote = true;
        break;
    case 0xF2:
        out(s, s->im ? 0x03 : 0x00);
        break;
    case 0xF4:
        s->enabled = true;
        s->sent_btn = rel_buttons(s);
        break;
    case 0xF5:
        s->enabled = false;
        break;
    case 0xF6:
        set_defaults(s);
        break;
    case 0xFF:
        s->resets++;
        set_defaults(s);
        s->wrap = false;
        s->in_bat = true;
        timer_mod(s->bat_timer, now_ms() + s->reset_ms);
        break;
    }
    s->ne8 = 0;
}

static int write_hook(PS2MouseState *m, int val)
{
    SynPad *s = the_pad;

    if (s == NULL || m != s->mouse) {
        return prev_hook ? prev_hook(m, val) : 0;
    }
    command(s, (uint8_t)val);
    return 1;
}

/* ---- the pass-through stick ---- */

static void set_stick(Object *obj, const char *value, Error **errp)
{
    SynPad *s = SYNPAD(obj);
    int dx, dy, buttons;
    uint8_t first;

    if (!s->guest.variant || sscanf(value, "%d,%d,%d", &dx, &dy, &buttons) != 3 ||
        dx < -256 || dx > 255 || dy < -256 || dy > 255 || buttons < 0 || buttons > 7) {
        error_setg(errp, "synpad: stick wants guest= and dx,dy,buttons");
        return;
    }
    if (!s->guest.enabled || !s->enabled) {
        return;
    }
    if (s->guest.regs[0x23] & 0x01) {
        buttons &= ~4;                          /* middle button disabled */
    }
    first = 0x08 | (buttons & 7) | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0);
    if (s->mode & 0x80) {
        guest_packet(s, first, dx & 0xff, dy & 0xff);
    } else {
        out(s, first);
        out(s, dx & 0xff);
        out(s, dy & 0xff);
    }
}

static char *get_stick_log(Object *obj, Error **errp)
{
    return g_strdup(SYNPAD(obj)->guest.log->str);
}

/* ---- touches ---- */

static void set_touch(Object *obj, const char *value, Error **errp)
{
    SynPad *s = SYNPAD(obj);
    const char *p = value;
    bool touch = false;
    int x = s->x, y = s->y, z = 60, w = 5, f = 1, btn = 0, a, b;
    int second_x = -1, second_y = -1;
    int64_t t = now_ms();
    bool was = s->touch;

    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (sscanf(p, "z=%d", &a) == 1) {
            z = a;
        } else if (sscanf(p, "w=%d", &a) == 1) {
            w = a;
        } else if (sscanf(p, "f=%d", &a) == 1) {
            f = a;
        } else if (sscanf(p, "b=%d", &a) == 1) {
            btn = a;
        } else if (sscanf(p, "second=%d:%d", &a, &b) == 2) {
            second_x = CLAMP(a, 0, 1000);
            second_y = CLAMP(b, 0, 1000);
        } else if (sscanf(p, "%d:%d", &a, &b) == 2) {
            x = CLAMP(a, 0, 1000);
            y = CLAMP(b, 0, 1000);
            touch = true;
        }
        while (*p && *p != ' ') p++;
    }
    if (btn != s->btn) {
        s->change_ms = t;
    }
    s->btn = btn;
    s->z = z;
    s->w = w;
    s->f = f;
    s->second_x = second_x < 0 ? x : second_x;
    s->second_y = second_y < 0 ? y : second_y;
    if (touch && !was) {
        s->touch_ms = t;
        s->travel = 0;
        s->x = x;
        s->y = y;
        s->px = pad_x(s, s->x);
        s->py = pad_y(s, s->y);
        if (s->tap_held) {
            s->tap_drag = true;                 /* tap-and-a-half: drag */
        }
    } else if (touch) {
        s->travel += abs(x - s->x) + abs(y - s->y);
        s->x = x;
        s->y = y;
    }
    s->touch = touch;
    if (!touch && was) {
        s->lift_ms = t;
        if (s->tap_drag) {
            s->tap_drag = false;
            s->tap_held = false;
        } else if (!(s->mode & 0x84) && t - s->touch_ms < 180 && s->travel < 30 && !s->btn) {
            /* relative mode, gestures on: a tap is a left click */
            s->tap_held = true;
            timer_mod(s->tap_timer, t + 150);
        }
    }
    /* changes go out at once in relative mode, at the next packet time in absolute mode */
    if (!(s->mode & 0x80) && s->enabled && !s->remote && !s->in_bat) {
        pkt_tick(s);
    }
}

static char *get_touch(Object *obj, Error **errp)
{
    SynPad *s = SYNPAD(obj);

    return s->touch ? g_strdup_printf("%d:%d b=%d", s->x, s->y, s->btn) : g_strdup_printf("b=%d", s->btn);
}

static void get_u8mode(Object *obj, Visitor *v, const char *name, void *opaque, Error **errp)
{
    SynPad *s = SYNPAD(obj);
    uint32_t m = s->mode;

    visit_type_uint32(v, name, &m, errp);
}

static void synpad_profile_default(SynPadProfileValue *prop, uint32_t value)
{
    if (!prop->overridden) {
        prop->value = value;
    }
}

static void synpad_realize(DeviceState *dev, Error **errp)
{
    SynPad *s = SYNPAD(dev);
    bool ambiguous = false;
    Object *m;

    m = object_resolve_path_type("", TYPE_PS2_MOUSE_DEVICE, &ambiguous);
    if (m == NULL) {
        error_setg(errp, "synpad: no PS/2 mouse (i8042) to replace");
        return;
    }
    if (the_pad != NULL) {
        error_setg(errp, "synpad: only one");
        return;
    }
    s->nav50 = g_strcmp0(s->profile, "nav50") == 0;
    if (s->nav50) {
        synpad_profile_default(&s->ident, 0x024717);
        synpad_profile_default(&s->caps, 0xD04731);
        synpad_profile_default(&s->ext, 0xA40000);
        synpad_profile_default(&s->ext0c, 0x0A0000);
        synpad_profile_default(&s->xmax, 5612);
        synpad_profile_default(&s->ymax, 4618);
        synpad_profile_default(&s->fwid, 528321);
    } else if (s->profile && *s->profile) {
        error_setg(errp, "synpad: unknown profile '%s'", s->profile);
        return;
    }
    if (s->xmax.value < XMIN || s->xmax.value > COORD_MAX ||
        s->ymax.value < YMIN || s->ymax.value > COORD_MAX) {
        error_setg(errp, "synpad: xmax must be %d..%d and ymax must be %d..%d",
                   XMIN, COORD_MAX, YMIN, COORD_MAX);
        return;
    }
    s->mouse = PS2_MOUSE_DEVICE(m);
    s->byte_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, byte_tick, s);
    s->pkt_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, pkt_tick, s);
    s->bat_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, bat_done, s);
    s->tap_timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, tap_end, s);
    if (s->guest_name && *s->guest_name) {
        unsigned i;

        for (i = 0; i < ARRAY_SIZE(syn_guest_variants); i++) {
            if (!strcmp(s->guest_name, syn_guest_variants[i])) {
                s->guest.variant = i + 1;
            }
        }
        if (!s->guest.variant) {
            error_setg(errp, "synpad: unknown guest '%s'", s->guest_name);
            return;
        }
        s->caps.value |= 0x80;                  /* pass-through capability */
    }
    syn_guest_defaults(&s->guest);
    s->mode = 0;
    set_defaults(s);
    s->sent_btn = 0;
    s->lift_ms = s->change_ms = -10000;
    the_pad = s;
    prev_hook = ps2_mouse_write_hook;
    ps2_mouse_write_hook = write_hook;
    timer_mod(s->pkt_timer, now_ms() + 10);
}

static void synpad_unrealize(DeviceState *dev)
{
    SynPad *s = SYNPAD(dev);

    ps2_mouse_write_hook = prev_hook;
    prev_hook = NULL;
    the_pad = NULL;
    timer_free(s->byte_timer);
    timer_free(s->pkt_timer);
    timer_free(s->bat_timer);
    timer_free(s->tap_timer);
}

static void synpad_init(Object *obj)
{
    SynPad *s = SYNPAD(obj);

    s->ident.value = 0x044717;
    s->caps.value = 0xD04733;
    s->ext.value = 0xE40000;
    s->ext0c.value = 0x020000;
    s->xmax.value = 5472;
    s->ymax.value = 4448;
    s->guest.log = g_string_new("");
    object_property_add_str(obj, "touch", get_touch, set_touch);
    object_property_add_str(obj, "stick", NULL, set_stick);
    object_property_add_str(obj, "stick-log", get_stick_log, NULL);
    object_property_add(obj, "mode", "uint32", get_u8mode, NULL, NULL, NULL);
}

static void synpad_get_profile_value(Object *obj, Visitor *v, const char *name,
                                     void *opaque, Error **errp)
{
    SynPadProfileValue *prop = object_field_prop_ptr(obj, opaque);

    visit_type_uint32(v, name, &prop->value, errp);
}

static void synpad_set_profile_value(Object *obj, Visitor *v, const char *name,
                                     void *opaque, Error **errp)
{
    SynPadProfileValue *prop = object_field_prop_ptr(obj, opaque);
    uint32_t value;

    if (visit_type_uint32(v, name, &value, errp)) {
        prop->value = value;
        prop->overridden = true;
    }
}

static const PropertyInfo synpad_profile_uint32 = {
    .type = "uint32",
    .get = synpad_get_profile_value,
    .set = synpad_set_profile_value,
};

#define DEFINE_SYNPAD_PROFILE_PROP(name, field) \
    DEFINE_PROP(name, SynPad, field, synpad_profile_uint32, SynPadProfileValue)

static const Property synpad_props[] = {
    DEFINE_PROP_STRING("profile", SynPad, profile),
    DEFINE_PROP_STRING("guest", SynPad, guest_name),
    DEFINE_SYNPAD_PROFILE_PROP("ident", ident),
    DEFINE_PROP_UINT32("model", SynPad, model, 0x01C0B1),
    DEFINE_SYNPAD_PROFILE_PROP("caps", caps),
    DEFINE_SYNPAD_PROFILE_PROP("ext", ext),
    DEFINE_SYNPAD_PROFILE_PROP("ext0c", ext0c),
    DEFINE_SYNPAD_PROFILE_PROP("xmax", xmax),
    DEFINE_SYNPAD_PROFILE_PROP("ymax", ymax),
    DEFINE_SYNPAD_PROFILE_PROP("fwid", fwid),
    DEFINE_SYNPAD_PROFILE_PROP("board", board),
    DEFINE_PROP_BOOL("clickpad", SynPad, clickpad, false),
    DEFINE_PROP_BOOL("imps", SynPad, imps, false),
    DEFINE_PROP_BOOL("trace", SynPad, trace, false),
    DEFINE_PROP_UINT32("reset-ms", SynPad, reset_ms, 300),
    DEFINE_PROP_UINT32("commands", SynPad, commands, 0),
    DEFINE_PROP_UINT32("resets", SynPad, resets, 0),
    DEFINE_PROP_UINT32("queries", SynPad, queries, 0),
    DEFINE_PROP_UINT32("modesets", SynPad, modesets, 0),
};

static void synpad_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = synpad_realize;
    dc->unrealize = synpad_unrealize;
    dc->desc = "Synaptics PS/2 TouchPad on the i8042 aux port";
    dc->user_creatable = true;
    device_class_set_props(dc, synpad_props);
    set_bit(DEVICE_CATEGORY_INPUT, dc->categories);
}

static const TypeInfo synpad_info = {
    .name          = TYPE_SYNPAD,
    .parent        = TYPE_DEVICE,
    .instance_size = sizeof(SynPad),
    .instance_init = synpad_init,
    .class_init    = synpad_class_init,
};

static void synpad_register_types(void)
{
    type_register_static(&synpad_info);
}

type_init(synpad_register_types)
