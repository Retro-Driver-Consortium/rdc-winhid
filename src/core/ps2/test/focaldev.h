/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * focaldev.h - a scripted aux device for the FocalTech and Lifebook fixtures
 * and for the adapters' gate transactions (record 0027 section 3.2), and a
 * Sentelic pad for their single send (section 6.3). It
 * answers the standard mouse commands as a PS/2 mouse with a wheel does, and
 * on top of them the commands Linux v6.12 sends in
 * drivers/input/mouse/focaltech.c, lifebook.c and sentelic.c, whose layouts the packet
 * builders follow. It shares nothing with the fampad model.
 *
 * Every command of the adapter is recorded and judged: fd_forbidden() counts
 * the ones section 3.2 keeps away from a FocalTech pad.
 */
#ifndef FOCALDEV_H
#define FOCALDEV_H

#include <string.h>

#define FD_MOUSE    0           /* IntelliMouse Explorer */
#define FD_FOCAL    1
#define FD_LIFEBOOK 2           /* E8 07, 3-byte packets */
#define FD_LIFE6    3           /* E8 08, 6-byte packets */
#define FD_SENTELIC 4           /* hardware E0: absolute packets */

#define FD_QUEUE    512
#define FD_LOG      1024

typedef struct {
    int family;
    unsigned char q[FD_QUEUE];
    unsigned head, tail;
    unsigned char cmd;                  /* waits for its argument */
    unsigned char id, rates[3], native, enabled, stage;
    unsigned regs;                      /* E8 0, 0, 0, 2 seen after E6 */
    /* the adapter's bytes; a command's argument is stored as 0x100 | value */
    unsigned short sent[FD_LOG];
    unsigned nsent, writes, resets, bad;
    int owner;                          /* bytes of i8042prt: not judged */
    int fail_at, fail_how;              /* the write that fails: FD_FAIL_* */
    int size_x, size_y;
    /* Sentelic: the first byte of a refused pair, the register addressed and the
       value the next status request reports, -1 for none */
    unsigned char fsp_first, fsp_reg[256];
    int fsp_read, fsp_write, fsp_value;
} FOCALDEV;

#define FD_FAIL_SILENT  1               /* no reply at all */
#define FD_FAIL_REFUSE  2               /* FC in place of the acknowledgement */
#define FD_FAIL_TAIL    3               /* acknowledged, the reply bytes missing */
#define FD_FAIL_BAT     4               /* a reset answered FA FC */
#define FD_FAIL_ID      5               /* a reset answered FA AA 03 */
#define FD_FAIL_AGAIN   6               /* FE, the byte wanted again */

static void fd_init(FOCALDEV *d, int family)
{
    memset(d, 0, sizeof(*d));
    d->family = family;
    d->fail_at = -1;
    d->size_x = 24;
    d->size_y = 13;
    d->fsp_write = d->fsp_value = -1;
    d->fsp_reg[0x00] = 0x01;                    /* fsp_detect */
    d->fsp_reg[0x01] = 0xE0;                    /* FSP_VER_STL3888_C0 */
}

static void fd_put(FOCALDEV *d, int b)
{
    d->q[d->head++ % FD_QUEUE] = (unsigned char)b;
}

static int fd_get(FOCALDEV *d)
{
    return d->tail == d->head ? -1 : d->q[d->tail++ % FD_QUEUE];
}

static void fd_reset_state(FOCALDEV *d)
{
    d->cmd = d->id = d->native = d->enabled = d->stage = 0;
    d->regs = 0;
}

/* What section 3.2 allows on the way to a FocalTech pad: the reset, Set
   Defaults, Enable, Get Device ID and the family's own set-up, whose E8 and
   E9 only exist inside its register read. */
static void fd_judge(FOCALDEV *d, int b, int arg)
{
    unsigned n = d->nsent;

    if (d->owner) return;
    if (n < FD_LOG) d->sent[n] = (unsigned short)((arg ? 0x100 : 0) | b);
    d->nsent++;
    if (arg) return;
    switch (b) {
    case 0xFF: case 0xF6: case 0xF4: case 0xF2: case 0xE6: case 0xF8:
        return;
    case 0xE8:
        if (d->family == FD_FOCAL && d->regs >= 1 && d->regs <= 4) return;
        break;
    case 0xE9:
        if (d->family == FD_FOCAL && d->regs == 5) return;
        break;
    }
    d->bad++;
}

/* fsp_reg_read and fsp_reg_write: after F3 a pair that is no sample rate, its
   first byte refused with FE and its second with FC. The device takes what
   comes second as the second byte, also when it is the first one repeated. */
static int fd_sentelic(FOCALDEV *d, int b)
{
    int first = d->fsp_first;

    if (!first) {
        if (b != 0x66 && b != 0x55 && b != 0x33 && b != 0x44 && b != 0x47) return 0;
        d->fsp_first = (unsigned char)b;
        fd_put(d, 0xFE);
        return 1;
    }
    d->fsp_first = 0;
    d->cmd = 0;
    fd_put(d, 0xFC);
    if (first == 0x66) {
        d->fsp_write = -1;
        if (!d->fsp_read) d->fsp_read = b == 0x88;
        else {
            d->fsp_read = 0;
            d->fsp_value = d->fsp_reg[b];
        }
    } else {
        d->fsp_read = 0;
        if (first == 0x55) d->fsp_write = b;
        else if (d->fsp_write >= 0) {
            if (first == 0x44) b = (b >> 4) | ((b << 4) & 0xF0);
            if (first == 0x47) b = ~b & 0xFF;
            d->fsp_reg[d->fsp_write] = (unsigned char)b;
            if (d->fsp_write == 0x90 && b == 0x1D) d->native = 1;
            d->fsp_write = -1;
        }
    }
    return 1;
}

static void fd_write(FOCALDEV *d, int b)
{
    int at = (int)d->writes++, how = at == d->fail_at ? d->fail_how : 0;
    int cmd = d->cmd;

    b &= 0xFF;
    fd_judge(d, b, cmd != 0 && b != 0xFF);
    if (how == FD_FAIL_SILENT) return;
    if (how == FD_FAIL_REFUSE) {
        fd_put(d, 0xFC);
        d->cmd = 0;
        return;
    }
    if (how == FD_FAIL_AGAIN) {
        fd_put(d, 0xFE);
        return;
    }
    if (d->family == FD_SENTELIC) {
        if (cmd == 0xF3 && fd_sentelic(d, b)) return;
        if (!cmd && b != 0xF3 && b != 0xE9) {
            d->fsp_read = 0;
            d->fsp_write = d->fsp_value = -1;
        }
        if (b == 0xFF) d->fsp_first = 0;
    }
    if (b == 0xFF) {
        fd_reset_state(d);
        d->resets++;
        fd_put(d, 0xFA);
        if (how == FD_FAIL_TAIL) return;
        fd_put(d, how == FD_FAIL_BAT ? 0xFC : 0xAA);
        if (how != FD_FAIL_BAT) fd_put(d, how == FD_FAIL_ID ? 3 : 0);
        return;
    }
    if (cmd) {
        d->cmd = 0;
        if (cmd == 0xF3) {
            d->rates[0] = d->rates[1];
            d->rates[1] = d->rates[2];
            d->rates[2] = (unsigned char)b;
        }
        if (cmd == 0xE8 && d->regs) d->regs = d->regs < 4 ? (b ? 0 : d->regs + 1) : (b == 2 ? 5 : 0);
        if (cmd == 0xF8) d->stage = (unsigned char)(b == 0 ? d->stage + 1 : b == 1 && d->stage >= 3 ? 9 : 0);
        if (cmd == 0xE8 && b > 3) {
            /* lifebook_absolute_mode: taken, and refused all the same */
            if ((d->family == FD_LIFEBOOK && b == 7) || (d->family == FD_LIFE6 && b == 8)) d->native = 1;
            fd_put(d, 0xFC);
            return;
        }
        fd_put(d, 0xFA);
        return;
    }
    switch (b) {
    case 0xF8:
        if (d->family != FD_FOCAL) {
            fd_put(d, 0xFC);
            return;
        }
        /* fall through */
    case 0xE8: case 0xF3:
        d->cmd = (unsigned char)b;
        break;
    case 0xE6:
        d->regs = 1;
        if (d->stage == 9) d->native = 1;       /* focaltech_switch_protocol */
        break;
    case 0xF6:
        fd_reset_state(d);
        break;
    case 0xF4: d->enabled = 1; break;
    case 0xF5: d->enabled = 0; break;
    }
    fd_put(d, 0xFA);
    if (how == FD_FAIL_TAIL) return;
    if (b == 0xF2) {
        if (d->rates[0] == 200 && d->rates[2] == 80) {
            if (d->rates[1] == 100) d->id = 3;
            if (d->rates[1] == 200 && (d->id == 3 || d->family == FD_SENTELIC)) d->id = 4;
        }
        fd_put(d, d->id);
    }
    if (b == 0xE9) {
        if (d->regs == 5) {
            fd_put(d, 0);
            fd_put(d, d->size_x);
            fd_put(d, d->size_y);
        } else {
            fd_put(d, d->enabled ? 0x20 : 0);
            fd_put(d, 2);
            fd_put(d, d->fsp_value >= 0 ? d->fsp_value : 100);
        }
        d->fsp_value = -1;
        d->regs = 0;
    }
    if (b == 0xE1) {
        fd_put(d, 0);
        fd_put(d, 0);
    }
}

/* A mouse report in the device's present mode; 0 when it sends none. */
static int fd_motion(FOCALDEV *d, int dx, int dy, int buttons)
{
    if (!d->enabled || d->native) return 0;
    fd_put(d, 0x08 | buttons | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0));
    fd_put(d, dx & 0xFF);
    fd_put(d, dy & 0xFF);
    if (d->id) fd_put(d, 0x01);         /* a wheel step: visible when misframed */
    return 1;
}

/* the device resets itself */
static void fd_self_reset(FOCALDEV *d)
{
    fd_reset_state(d);
    fd_put(d, 0xAA);
    fd_put(d, 0x00);
}

/* fsp_process_byte, one finger in the absolute mode */
static void fsp_abs(unsigned char *p, int x, int y, int pressed)
{
    p[0] = (unsigned char)(0x48 | (pressed ? 0x11 : 0));
    p[1] = (unsigned char)(x >> 2);
    p[2] = (unsigned char)(y >> 2);
    p[3] = (unsigned char)(((x & 3) << 2) | (y & 3));
}

/* n-th command or argument sent, -1 past the end */
static int fd_sent(const FOCALDEV *d, unsigned n)
{
    return n < d->nsent && n < FD_LOG ? d->sent[n] : -1;
}

/* the adapter's bytes since from are exactly these */
static int fd_sent_is(const FOCALDEV *d, unsigned from, const unsigned short *want, unsigned n)
{
    unsigned i;

    if (d->nsent - from != n) return 0;
    for (i = 0; i < n; i++) if (fd_sent(d, from + i) != want[i]) return 0;
    return 1;
}

/* where the adapter's bytes hold these, -1 nowhere */
static int fd_sent_at(const FOCALDEV *d, const unsigned short *want, unsigned n)
{
    unsigned i, k;

    for (i = 0; i + n <= d->nsent && i + n <= FD_LOG; i++) {
        for (k = 0; k < n && d->sent[i + k] == want[k]; k++) {}
        if (k == n) return (int)i;
    }
    return -1;
}
/* the read of register 0, every byte once */
static const unsigned short FspRead0[] = { 0xF3, 0x166, 0x188, 0xF3, 0x166, 0x100, 0xE9 };

/* only resets and enables since from, at least one reset with its enable */
static int fd_only_bare(const FOCALDEV *d, unsigned from)
{
    unsigned i, resets = 0;

    for (i = from; i < d->nsent; i++) {
        if (fd_sent(d, i) == 0xFF) resets++;
        else if (fd_sent(d, i) != 0xF4 || !resets) return 0;
    }
    return resets != 0 && fd_sent(d, d->nsent - 1) == 0xF4;
}

/* focaltech_process_touch_packet: the bitmap of the fingers, the button in bit 4 */
static void foc_touch(unsigned char *p, int bitmap, int pressed)
{
    p[0] = (unsigned char)(0x03 | (pressed << 4));
    p[1] = (unsigned char)bitmap;
    p[2] = p[3] = p[4] = p[5] = 0;
}

/* focaltech_process_abs_packet: finger from 1, 12 bits of X, 16 of Y from the
   bottom, the width in the last byte's upper half */
static void foc_abs(unsigned char *p, int finger, int x, int y, int width, int pressed)
{
    p[0] = (unsigned char)(0x06 | (pressed << 4));
    p[1] = (unsigned char)((finger << 4) | (x >> 8));
    p[2] = (unsigned char)x;
    p[3] = (unsigned char)(y >> 8);
    p[4] = (unsigned char)y;
    p[5] = (unsigned char)(width << 4);
}

/* focaltech_process_rel_packet: two fingers, the button in bit 7 */
static void foc_rel(unsigned char *p, int f1, int dx1, int dy1, int f2, int dx2, int dy2, int pressed)
{
    p[0] = (unsigned char)(0x09 | (f1 << 4) | (pressed << 7));
    p[1] = (unsigned char)dx1;
    p[2] = (unsigned char)dy1;
    p[3] = (unsigned char)(f2 << 4);
    p[4] = (unsigned char)dx2;
    p[5] = (unsigned char)dy2;
}

/* lifebook_process_byte, 3-byte form: raw Y is 1024 - y */
static void life3(unsigned char *p, int x, int raw_y, int touch, int buttons)
{
    p[0] = (unsigned char)(((raw_y >> 8) << 6) | ((x >> 8) << 4) | (touch << 2) | buttons);
    p[1] = (unsigned char)x;
    p[2] = (unsigned char)raw_y;
}

/* 6-byte form: raw Y is 4096 - y. Bits 6 and 7 of bytes 3 and 6 repeat bits 4
   and 5, byte 5 repeats those of byte 3, byte 2 those of byte 6. */
static void life6(unsigned char *p, int x, int raw_y, int touch, int buttons)
{
    int xl = x & 0x3F, yl = raw_y & 0x3F, xt = (xl & 0x30) << 2, yt = (yl & 0x30) << 2;

    p[0] = (unsigned char)((touch << 2) | buttons);
    p[1] = (unsigned char)((x >> 6) | yt);
    p[2] = (unsigned char)(xl | xt);
    p[3] = (unsigned char)(0xC0 | (touch << 2) | buttons);
    p[4] = (unsigned char)((raw_y >> 6) | xt);
    p[5] = (unsigned char)(yl | yt);
}

#endif
