/*
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * fampad_core.c - the device side of the PS/2 touch pad families of
 * fampad_core.h.  The wire behaviour inverts the Linux v6.12 decoders named
 * there; the notices of those files are in fampad_core.h.  Plain C89: no
 * allocation, no I/O, no floating point.
 * This file is distributed under the GNU GPL, version 2 only.
 */
#include <string.h>
#include "fampad_core.h"

#define ACK     0xFA
#define RESEND  0xFE
#define ERROR   0xFC

static const char *const fam_names[FAM_COUNT] = {
    "plain", "alps-v1", "alps-v3", "alps-v3r", "alps-v4", "alps-v5",
    "alps-v6", "alps-v7", "alps-v8", "syn-old", "elan-v1", "focaltech",
    "cypress", "sentelic", "lifebook", "byd"
};

int fam_family(const char *name)
{
    int i;

    for (i = 0; i < FAM_COUNT; i++) {
        if (name && strcmp(name, fam_names[i]) == 0) {
            return i;
        }
    }
    return -1;
}

const char *fam_family_name(int family)
{
    return family >= 0 && family < FAM_COUNT ? fam_names[family] : "";
}

static int is_alps(const FamDev *d)
{
    return d->family >= FAM_ALPS_V1 && d->family <= FAM_ALPS_V8;
}

/* ALPS generations with the register command mode of Linux alps.c */
static int alps_has_cmd_mode(const FamDev *d)
{
    switch (d->family) {
    case FAM_ALPS_V3: case FAM_ALPS_V3R: case FAM_ALPS_V4:
    case FAM_ALPS_V5: case FAM_ALPS_V7: case FAM_ALPS_V8:
        return 1;
    default:
        return 0;
    }
}

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int scale(int pm, int lo, int hi)
{
    pm = clamp(pm, 0, 1000);
    return lo + (int)((long)pm * (hi - lo) / 1000);
}

/* ---- output ---- */

static void put(FamDev *d, int b)
{
    if (d->count < FAM_OUT_SIZE) {
        d->out[(d->head + d->count) % FAM_OUT_SIZE] = (unsigned char)b;
        d->count++;
    }
}

/* ---- the fault switch ---- */

/* the pad has just answered as what it is */
static void identified(FamDev *d)
{
    switch (d->family) {
    case FAM_ELAN_V1:
    case FAM_SENTELIC:
    case FAM_FOCALTECH:
        if (d->fail_stage == 3) {
            return;
        }
        d->fail_stage = 3;
        break;
    default:
        /* the host resets a pad of these families and asks once more */
        if (d->fail_stage != 0 && d->fail_stage != 2) {
            return;
        }
        d->fail_stage++;
        break;
    }
    d->fail_count = 0;
}

int fam_fail(FamDev *d, unsigned at, int silent)
{
    if (d->family == FAM_PLAIN || d->family == FAM_LIFEBOOK) {
        return 0;
    }
    d->fail_at = at;
    d->fail_silent = silent;
    d->fail_stage = d->fail_on = 0;
    d->fail_count = 0;
    return 1;
}

/* a transmission; data without ack is a packet or a bare reply */
static void send(FamDev *d, int ack, const unsigned char *data, unsigned len)
{
    unsigned i;

    if (ack) {
        put(d, ACK);
    }
    for (i = 0; i < len; i++) {
        put(d, data[i]);
    }
    if (len) {
        if (len > FAM_REPLY) {
            len = FAM_REPLY;
        }
        memcpy(d->last, data, len);
        d->last_len = len;
    } else {
        d->last[0] = ACK;
        d->last_len = 1;
    }
}

static void send_byte(FamDev *d, int b)
{
    unsigned char c = (unsigned char)b;

    send(d, 0, &c, 1);
}

static void ack(FamDev *d)
{
    send(d, 1, NULL, 0);
}

static void ack3(FamDev *d, int a, int b, int c)
{
    unsigned char r[3];

    r[0] = (unsigned char)a;
    r[1] = (unsigned char)b;
    r[2] = (unsigned char)c;
    send(d, 1, r, 3);
}

int fam_read(FamDev *d)
{
    int b;

    if (!d->count) {
        return -1;
    }
    b = d->out[d->head];
    d->head = (d->head + 1) % FAM_OUT_SIZE;
    d->count--;
    return b;
}

unsigned fam_pending(const FamDev *d)
{
    return d->count;
}

/* ---- the command history ---- */

static void record(FamDev *d, int cmd, int arg, int has_arg)
{
    FamOp *op;

    if (d->nhist == FAM_HIST) {
        memmove(d->hist, d->hist + 1, (FAM_HIST - 1) * sizeof(d->hist[0]));
        d->nhist--;
    }
    op = &d->hist[d->nhist++];
    op->cmd = (unsigned char)cmd;
    op->arg = (unsigned char)arg;
    op->has_arg = (unsigned char)has_arg;
}

/* the k-th completed command from the newest (0) */
static const FamOp *op_at(const FamDev *d, unsigned k)
{
    return k < d->nhist ? &d->hist[d->nhist - 1 - k] : NULL;
}

static int op_is(const FamDev *d, unsigned k, int cmd)
{
    const FamOp *op = op_at(d, k);

    return op && op->cmd == cmd;
}

static int op_arg(const FamDev *d, unsigned k, int cmd, int arg)
{
    const FamOp *op = op_at(d, k);

    return op && op->cmd == cmd && op->has_arg && op->arg == arg;
}

/* four Set Resolution commands at k (newest) to k + 3; *v in sliced order */
static int e8_run(const FamDev *d, unsigned k, unsigned *v)
{
    unsigned i, value = 0;

    for (i = 0; i < 4; i++) {
        const FamOp *op = op_at(d, k + 3 - i);

        if (!op || op->cmd != 0xE8 || !op->has_arg) {
            return 0;
        }
        value = (value << 2) | (op->arg & 3);
    }
    *v = value;
    return 1;
}

/* ps2_sliced_command: E6 then four E8 */
static int slice_at(const FamDev *d, unsigned k, unsigned *v)
{
    return op_is(d, k + 4, 0xE6) && e8_run(d, k, v);
}

/* alps_rpt_cmd: the same command three times */
static int last_three(const FamDev *d, int cmd)
{
    return op_is(d, 0, cmd) && op_is(d, 1, cmd) && op_is(d, 2, cmd);
}

/* ---- registers ---- */

static FamReg *reg_find(FamDev *d, unsigned addr, int create)
{
    int i;

    for (i = 0; i < FAM_REGS; i++) {
        if (d->regs[i].used && d->regs[i].addr == addr) {
            return &d->regs[i];
        }
    }
    if (!create) {
        return NULL;
    }
    for (i = 0; i < FAM_REGS; i++) {
        if (!d->regs[i].used) {
            d->regs[i].used = 1;
            d->regs[i].addr = (unsigned short)addr;
            d->regs[i].value = 0;
            return &d->regs[i];
        }
    }
    return NULL;
}

static unsigned reg_get(FamDev *d, unsigned addr)
{
    FamReg *r = reg_find(d, addr, 0);

    return r ? r->value : 0;
}

unsigned fam_size(void)
{
    return (unsigned)sizeof(FamDev);
}

int fam_reg(const FamDev *d, unsigned addr)
{
    int i;

    for (i = 0; i < FAM_REGS; i++) {
        if (d->regs[i].used && d->regs[i].addr == addr) {
            return d->regs[i].value;
        }
    }
    return is_alps(d) || d->family == FAM_ELAN_V1 ||
           d->family == FAM_SENTELIC ? 0 : -1;
}

static void set_native(FamDev *d, int native)
{
    if (d->native != native) {
        d->modesets++;
    }
    d->native = native;
    d->v4_frag = 0;
    d->lift_pending = 0;
    d->byd_down = 0;
    d->sent_buttons = d->buttons;
}

static void reg_set(FamDev *d, unsigned addr, unsigned value)
{
    FamReg *r = reg_find(d, addr, 1);

    if (r) {
        r->value = (unsigned short)value;
    }
    switch (d->family) {
    case FAM_ALPS_V3:
        if (addr == 0x0004 && (value & 0x06) == 0x06) {
            set_native(d, 1);
        }
        break;
    case FAM_ALPS_V4:
        if (addr == 0x0004 && (value & 0x02)) {
            set_native(d, 1);
        }
        break;
    case FAM_ALPS_V3R:
    case FAM_ALPS_V7:
        if (addr == 0xC2C4 && (value & 0x02)) {
            set_native(d, 1);
        }
        break;
    case FAM_ALPS_V6:
        if (addr == 0x8000 && value == 0x181) {
            set_native(d, 1);
        }
        break;
    case FAM_ELAN_V1:
        if (addr == 0x10) {
            set_native(d, (value & 0x04) != 0);
        }
        break;
    case FAM_SENTELIC:
        if (addr == 0x90 && d->fw >= 0xE0) {
            set_native(d, (value & 0x01) != 0);
        }
        break;
    }
}

/* ---- power-on state ---- */

static void mouse_defaults(FamDev *d)
{
    d->enabled = 0;
    d->remote = 0;
    d->scale21 = 0;
    d->rate = 100;
    d->res = 2;
    d->pending = 0;
    d->retry = 0;
}

static void family_defaults(FamDev *d)
{
    int dual = (d->opts & FAM_OPT_DUALPOINT) != 0;

    memset(d->regs, 0, sizeof(d->regs));
    switch (d->family) {
    case FAM_ALPS_V3:
        reg_set(d, 0x0008, dual ? 0x80 : 0x00);
        break;
    case FAM_ALPS_V3R:
    case FAM_ALPS_V7:
        reg_set(d, 0xC2C8, dual ? 0x80 : 0x00);
        break;
    case FAM_ALPS_V5:
        /* 19 x and 9 y electrodes: 1152 x 512 (Linux alps.c example) */
        reg_set(d, 0x0033, 0x8B);
        break;
    case FAM_SENTELIC:
        reg_set(d, 0x00, 0x01);
        reg_set(d, 0x01, (unsigned)d->fw);
        reg_set(d, 0x04, 0x01);
        break;
    }
}

void fam_power_on(FamDev *d)
{
    mouse_defaults(d);
    d->wrap = 0;
    d->id = 0;
    d->knock[0] = d->knock[1] = d->knock[2] = 0;
    d->nhist = 0;
    d->native = 0;
    d->submode = 0;
    d->cmd_mode = 0;
    d->nib_state = 0;
    d->mon_active = 0;
    d->passthrough = 0;
    d->mode &= (unsigned char)~0x80;
    d->fsp_stage = d->fsp_read = d->fsp_latch = 0;
    d->fsp_write = d->fsp_page_write = 0;
    d->fsp_page = 0x82;
    d->byd_session = 0;
    d->v4_frag = 0;
    d->lift_pending = 0;
    d->byd_down = 0;
    d->sent_buttons = d->buttons;
    family_defaults(d);
}

void fam_init(FamDev *d, int family, unsigned opts, unsigned long fw)
{
    memset(d, 0, sizeof(*d));
    d->family = family;
    d->opts = opts;
    if (!fw) {
        switch (family) {
        case FAM_SYN_OLD: fw = 0x024713; break;     /* TouchPad 3.2, model 1 */
        case FAM_ELAN_V1: fw = 0x020000; break;
        case FAM_CYPRESS: fw = 0x8A; break;         /* firmware 10, metrics */
        case FAM_SENTELIC: fw = 0xE0; break;        /* STL3888 C0 */
        }
    }
    d->fw = fw;
    fam_power_on(d);
}

/* ---- ranges ---- */

void fam_range(const FamDev *d, int *xmin, int *xmax, int *ymin, int *ymax)
{
    int x0 = 0, x1 = 1023, y0 = 0, y1 = 767;

    switch (d->family) {
    case FAM_ALPS_V3: case FAM_ALPS_V3R: case FAM_ALPS_V4:
        x1 = 2000; y1 = 1400; break;
    case FAM_ALPS_V5:
        x1 = 1152; y1 = 512; break;
    case FAM_ALPS_V6:
        x1 = 2047; y1 = 1535; break;
    case FAM_ALPS_V7:
        x1 = 0xFFF; y1 = 0x7FF; break;
    case FAM_ALPS_V8:
        if (d->opts & FAM_OPT_SS5) {
            x1 = 3840; y1 = 2048;
        } else {
            x1 = 5120; y1 = 2816;
        }
        break;
    case FAM_SYN_OLD:
        x0 = 1472; x1 = 5472; y0 = 1408; y1 = 4448; break;
    case FAM_ELAN_V1:
        x0 = 32; x1 = 544; y0 = 32; y1 = 352; break;
    case FAM_FOCALTECH:
        x1 = 24 * 128; y1 = 13 * 128; break;
    case FAM_CYPRESS:
        x1 = 1600; y1 = 900; break;
    case FAM_SENTELIC:
        x1 = 967; y1 = 711; break;
    case FAM_LIFEBOOK:
        if (d->submode) {
            x1 = 4095; y0 = 1; y1 = 4096;
        } else {
            y0 = 1; y1 = 1024;
        }
        break;
    case FAM_BYD:
        x1 = 255 * 44; y1 = 255 * 26; break;
    }
    *xmin = x0;
    *xmax = x1;
    *ymin = y0;
    *ymax = y1;
}

static int nat_x(const FamDev *d, int pm)
{
    int x0, x1, y0, y1;

    fam_range(d, &x0, &x1, &y0, &y1);
    return scale(pm, x0, x1);
}

static int nat_y(const FamDev *d, int pm)
{
    int x0, x1, y0, y1;

    fam_range(d, &x0, &x1, &y0, &y1);
    return scale(pm, y0, y1);
}

int fam_period_ms(const FamDev *d)
{
    int period;

    if (d->family == FAM_SYN_OLD && d->native) {
        return (d->mode & 0x40) ? 12 : 25;
    }
    period = d->rate ? 1000 / d->rate : 10;
    return period < 5 ? 5 : period;
}

int fam_streaming(const FamDev *d)
{
    return d->enabled && !d->remote && !d->wrap && !d->pending &&
           !d->cmd_mode && !d->fsp_stage;
}

int fam_native(const FamDev *d)
{
    return d->native;
}

/* ---- relative packets ---- */

static void rel_packet(FamDev *d, int dx, int dy, int buttons, int tag)
{
    unsigned char p[4];

    dx = clamp(dx, -255, 255);
    dy = clamp(dy, -255, 255);
    p[0] = (unsigned char)(tag | (buttons & 7) | (dx < 0 ? 0x10 : 0) |
                           (dy < 0 ? 0x20 : 0));
    p[1] = (unsigned char)dx;
    p[2] = (unsigned char)dy;
    p[3] = 0;
    send(d, 0, p, d->id >= 3 ? 4 : 3);
    d->packets++;
}

static int rel_report(FamDev *d, int poll)
{
    int dx = 0, dy = 0;

    if (d->fingers) {
        dx = clamp(d->x[0] - d->rel_x, -255, 255);
        dy = clamp(d->rel_y - d->y[0], -255, 255);
        d->rel_x += dx;
        d->rel_y -= dy;
    }
    if (!poll && !dx && !dy && d->buttons == d->sent_buttons) {
        d->lift_pending = 0;
        return 0;
    }
    rel_packet(d, dx, dy, d->buttons, 0x08);
    d->sent_buttons = d->buttons;
    d->lift_pending = 0;
    return 1;
}

/* ---- two-finger bitmaps (alps_process_bitmap inverted) ---- */

static unsigned long bitmap(int pos, int max, int bits)
{
    int i;
    unsigned long map;

    if (max <= 0 || bits < 3) {
        return 0;
    }
    i = (int)(((long)clamp(pos, 0, max) * (bits - 1) + max / 2) / max);
    if (i > bits - 2) {
        i = bits - 2;
    }
    map = 3UL << i;
    return map;
}

static void alps_maps(FamDev *d, int xbits, int ybits, int xmax, int ymax,
                      int xrev, int yrev, unsigned long *xm, unsigned long *ym)
{
    int i, n = d->fingers < 2 ? d->fingers : 2;

    *xm = *ym = 0;
    for (i = 0; i < n; i++) {
        int x = nat_x(d, d->x[i]), y = nat_y(d, d->y[i]);

        *xm |= bitmap(xrev ? xmax - x : x, xmax, xbits);
        *ym |= bitmap(yrev ? ymax - y : y, ymax, ybits);
    }
}

/* ---- ALPS packets ---- */

static int alps_z(const FamDev *d, int hi)
{
    int z = d->fingers ? clamp(d->z, 1, hi) : 0;

    if (z == 0x3F && hi >= 0x3F && (d->family == FAM_ALPS_V3 ||
                                    d->family == FAM_ALPS_V3R)) {
        z = 0x3E;                    /* 3Fh marks a v3 trackstick packet */
    }
    return z;
}

static unsigned alps_v1(FamDev *d, unsigned char *p)
{
    int x = d->fingers ? nat_x(d, d->x[0]) : 0;
    int y = d->fingers ? nat_y(d, d->y[0]) : 0;
    int b = d->buttons;

    p[0] = (unsigned char)(0x88 | ((x >> 7) & 7));
    p[1] = (unsigned char)(x & 0x7F);
    p[2] = (unsigned char)(((b & 1) ? 0x10 : 0) | ((b & 2) ? 0x08 : 0) |
                           (d->fingers ? 0x02 : 0));
    p[3] = (unsigned char)((y >> 7) & 7);
    p[4] = (unsigned char)(y & 0x7F);
    p[5] = (unsigned char)alps_z(d, 126);
    return 6;
}

/* v3 Pinnacle and Rushmore position packet (alps_decode_pinnacle) */
static void alps_v3_pos(FamDev *d, unsigned char *p, int x, int y, int z, int first_mp)
{
    p[0] = (unsigned char)(0x8F | ((x & 3) << 4));
    p[1] = (unsigned char)((x >> 4) & 0x7F);
    p[2] = (unsigned char)((y >> 4) & 0x7F);
    p[3] = (unsigned char)(d->buttons & 7);
    p[4] = (unsigned char)((((x >> 2) & 3) << 4) | (y & 0x0F) | (first_mp ? 0x40 : 0));
    p[5] = (unsigned char)z;
}

static unsigned alps_v3(FamDev *d, unsigned char *p)
{
    int rushmore = d->family == FAM_ALPS_V3R;
    int x = d->fingers ? nat_x(d, d->x[0]) : 0;
    int y = d->fingers ? nat_y(d, d->y[0]) : 0;
    int z = alps_z(d, rushmore ? 0x3E : 0x7F);
    unsigned long xm, ym;

    if (d->fingers < 2) {
        alps_v3_pos(d, p, x, y, z, 0);
        return 6;
    }
    alps_v3_pos(d, p, x, y, z, 1);
    alps_maps(d, rushmore ? 16 : 15, rushmore ? 12 : 11, 2000, 1400, 0, !rushmore,
              &xm, &ym);
    p += 6;
    p[0] = (unsigned char)(0x8F | (rushmore ? 0 : 0x40) | ((xm & 3) << 4));
    p[1] = (unsigned char)((xm >> 2) & 0x7F);
    p[2] = (unsigned char)((ym >> 1) & 0x7F);
    p[3] = (unsigned char)(((ym >> 8) & 7) << 4);
    p[4] = (unsigned char)(((xm >> 8) & 0x7E) | (ym & 1));
    p[5] = (unsigned char)((d->fingers - 1 > 3 ? 3 : d->fingers - 1));
    if (rushmore) {
        p[5] |= (unsigned char)(0x40 | (((xm >> 15) & 1) << 4) | (((ym >> 11) & 1) << 5));
    }
    return 12;
}

static unsigned alps_v4(FamDev *d, unsigned char *p)
{
    int x = d->fingers ? nat_x(d, d->x[0]) : 0;
    int y = d->fingers ? nat_y(d, d->y[0]) : 0;
    unsigned long xm, ym;
    unsigned char md[6];
    int k = d->v4_frag;

    alps_maps(d, 15, 11, 2000, 1400, 0, 1, &xm, &ym);
    md[0] = (unsigned char)((xm >> 2) & 0x3F);
    md[1] = (unsigned char)(((xm & 3) << 5) | (ym & 0x1F));
    md[2] = (unsigned char)((xm >> 10) & 0x1F);
    md[3] = (unsigned char)((((xm >> 8) & 3) << 5) | ((ym >> 5) & 0x1F));
    md[4] = 0;
    md[5] = (unsigned char)((ym >> 10) & 1);
    p[0] = (unsigned char)(0x8F | ((x & 3) << 4));
    p[1] = (unsigned char)((x >> 4) & 0x7F);
    p[2] = (unsigned char)((y >> 4) & 0x7F);
    p[3] = (unsigned char)((((x >> 2) & 3) << 4) | (y & 0x0F));
    p[4] = (unsigned char)(d->buttons & 3);
    p[5] = (unsigned char)alps_z(d, 0x7F);
    p[6] = (unsigned char)(md[2 * k] | (k == 0 ? 0x40 : 0));
    p[7] = md[2 * k + 1];
    d->v4_frag = (k + 1) % 3;
    if (!d->submode) {
        /* Before alps_hw_init_v4's F3 C8, F3 64, F3 50, F2 the pad sends 9
           bytes; Linux has no decoder for them and the layout is not
           public, so the model adds a zero ninth byte. */
        p[8] = 0;
        return 9;
    }
    return 8;
}

static unsigned alps_v5(FamDev *d, unsigned char *p)
{
    int x = d->fingers ? nat_x(d, d->x[0]) : 0;
    int y = d->fingers ? nat_y(d, d->y[0]) : 0;
    int z = alps_z(d, 0x7F);
    unsigned reg = reg_get(d, 0x0033);
    int xbits = 8 + (reg & 0x0F), ybits = 1 + ((reg >> 4) & 0x0F);
    unsigned long xm, ym, palm;
    int f;

    p[0] = (unsigned char)(0xC8 | (d->fingers >= 2 ? 0x02 : 0) | (z ? 0 : 0x04));
    p[1] = (unsigned char)(x & 0x7F);
    p[2] = (unsigned char)(y & 0x7F);
    p[3] = (unsigned char)(d->buttons & 7);
    p[4] = (unsigned char)(((x >> 7) & 0x0F) | (((y >> 7) & 0x0F) << 4));
    p[5] = (unsigned char)z;
    if (d->fingers < 2) {
        return 6;
    }
    alps_maps(d, xbits, ybits, (xbits - 1) * 64, (ybits - 1) * 64, 1, 0, &xm, &ym);
    palm = ym | (xm << ybits);
    f = d->fingers > 3 ? 3 : d->fingers;
    p += 6;
    p[0] = (unsigned char)(0xC8 | 0x20 | ((f & 3) << 1));
    p[1] = (unsigned char)(palm & 0x7F);
    p[2] = (unsigned char)((palm >> 7) & 0x7F);
    p[3] = (unsigned char)(((palm >> 28) & 7) | (((palm >> 31) & 7) << 4));
    p[4] = (unsigned char)((palm >> 14) & 0x7F);
    p[5] = (unsigned char)((palm >> 21) & 0x7F);
    return 12;
}

static unsigned alps_v6(FamDev *d, unsigned char *p)
{
    int x = d->fingers ? nat_x(d, d->x[0]) : 0;
    int y = d->fingers ? nat_y(d, d->y[0]) : 0;

    p[0] = 0xFF;
    p[1] = (unsigned char)(x & 0xFF);
    p[2] = (unsigned char)(y & 0xFF);
    p[3] = (unsigned char)(((x >> 4) & 0x78) | (d->buttons & 3));
    p[4] = (unsigned char)((y >> 4) & 0x78);
    p[5] = (unsigned char)alps_z(d, 0x7E);
    return 6;
}

static unsigned alps_v7(FamDev *d, unsigned char *p)
{
    int n = d->fingers < 2 ? d->fingers : 2;
    int x0 = 0, r0 = 0x7FF, x1 = 0, r1 = 0x7FF, b = d->buttons;

    if (n >= 1) {
        x0 = nat_x(d, d->x[0]);
        r0 = 0x7FF - nat_y(d, d->y[0]);
    }
    if (n >= 2) {
        x1 = nat_x(d, d->x[1]);
        r1 = 0x7FF - nat_y(d, d->y[1]);
    }
    p[0] = (unsigned char)(0x48 | ((b & 1) << 7) | (r0 & 7));
    if (!(d->opts & FAM_OPT_BUTTONPAD)) {
        p[0] |= (unsigned char)(((b & 2) ? 0x20 : 0) | ((b & 4) ? 0x10 : 0));
    }
    p[1] = (unsigned char)((r0 >> 3) & 0xFF);
    p[2] = (unsigned char)(0x40 | (((x0 >> 11) & 1) << 7) | ((x0 >> 5) & 0x3F));
    p[3] = (unsigned char)(0x48 | (((x1 >> 11) & 1) << 7) | (((x0 >> 3) & 3) << 4) | (x0 & 7));
    p[4] = (unsigned char)(0x40 | (((x1 >> 10) & 1) << 7) | ((x1 >> 4) & 0x3F));
    p[5] = (unsigned char)((((r1 >> 10) & 1) << 7) | ((r1 >> 4) & 0x3F));
    return 6;
}

static unsigned alps_v8(FamDev *d, unsigned char *p)
{
    int ss5 = (d->opts & FAM_OPT_SS5) != 0, pad = (d->opts & FAM_OPT_BUTTONPAD) != 0;
    int b = pad ? (d->buttons & 1) : (d->buttons & 7);
    int i;

    if (!d->fingers && !b) {
        p[0] = 0x18; p[1] = 0x10; p[2] = 0x00;
        p[3] = 0x08; p[4] = 0x10; p[5] = 0x00;
        return 6;
    }
    if (d->fingers < 2) {
        int x = d->fingers ? nat_x(d, d->x[0]) : 0;
        int y = d->fingers ? nat_y(d, d->y[0]) : 0;
        int z = d->fingers ? clamp(d->z / 2, 1, 63) : 0;

        p[0] = (unsigned char)(0x18 | (b << 5) | (x & 7));
        p[1] = (unsigned char)(((x >> 3) & 0x0F) | (((x >> 7) & 7) << 5));
        p[2] = (unsigned char)((((x >> 10) & 7) << 5) | (y & 0x0F));
        p[3] = (unsigned char)(0x08 | (((y >> 4) & 3) << 6));
        p[4] = (unsigned char)(((y >> 6) & 0x0F) | (((y >> 10) & 3) << 5) | (z & 0x80));
        p[5] = (unsigned char)((z & 0x0F) | (((z >> 4) & 7) << 5));
        return 6;
    }
    memset(p, 0, 6);
    for (i = 0; i < 2; i++) {
        int x = nat_x(d, d->x[i]), y = nat_y(d, d->y[i]);
        unsigned char *q = p + 3 * i;

        if (ss5) {
            q[0] = (unsigned char)((x >> 4) & 7);
            q[1] = (unsigned char)(((x >> 7) & 0x1F) << 3);
            if (pad) {
                q[0] |= (unsigned char)(((x >> 3) & 1) << 7);
            }
        } else {
            q[0] = (unsigned char)((x >> 5) & 7);
            q[1] = (unsigned char)(((x >> 8) & 0x1F) << 3);
            if (pad) {
                q[0] |= (unsigned char)(((x >> 4) & 1) << 7);
            }
        }
        if (pad) {
            q[0] |= (unsigned char)(((y >> 3) & 1) << 6);
        }
        q[1] |= (unsigned char)(((y >> 4) & 1) << 1);
        q[2] = (unsigned char)(((y >> 5) & 0x0F) | (((y >> 9) & 7) << 5));
    }
    p[0] |= (unsigned char)(0x18 | (b << 5));
    p[1] |= 0x01;                       /* SS4_MF_Z_V2: a pressure */
    p[3] |= 0x18;                       /* the two-finger id and bit 3 */
    return 6;
}

/* ---- the other families ---- */

static int parity(int v)
{
    int n = 0;

    while (v) {
        n += v & 1;
        v >>= 1;
    }
    return !(n & 1);
}

static unsigned syn_old(FamDev *d, unsigned char *p)
{
    int x = d->fingers ? nat_x(d, d->x[0]) : 0;
    int y = d->fingers ? 1408 + 4448 - nat_y(d, d->y[0]) : 0;
    int z = d->fingers ? clamp(d->z, 1, 255) : 0;

    p[0] = (unsigned char)(0xC0 | (((z >> 6) & 3) << 4) | (d->buttons & 3));
    p[1] = (unsigned char)((x >> 8) & 0x1F);
    p[2] = (unsigned char)(x & 0xFF);
    p[3] = (unsigned char)(0x80 | (z & 0x3F));
    p[4] = (unsigned char)((y >> 8) & 0x1F);
    p[5] = (unsigned char)(y & 0xFF);
    return 6;
}

static unsigned elan_v1(FamDev *d, unsigned char *p)
{
    int f = d->fingers > 3 ? 3 : d->fingers;
    int x = f ? nat_x(d, d->x[0]) : 0;
    int y = f ? 352 - nat_y(d, d->y[0]) : 0;

    p[2] = (unsigned char)(x & 0xFF);
    p[3] = (unsigned char)(y & 0xFF);
    if (d->fw < 0x020000) {
        p[1] = (unsigned char)((f ? 0x80 : 0) | ((f > 1 ? f - 1 : 0) << 4) |
                               (((x >> 8) & 3) << 2) | ((y >> 8) & 3));
        p[0] = (unsigned char)(0x08 | (d->buttons & 3) | (parity(p[1]) << 5) |
                               (parity(p[2]) << 4) | (parity(p[3]) << 2));
    } else {
        p[1] = (unsigned char)((((x >> 8) & 3) << 2) | ((y >> 8) & 3));
        p[0] = (unsigned char)((f << 6) | (parity(p[2]) << 5) | (parity(p[1]) << 4) |
                               0x08 | (parity(p[3]) << 2) | (d->buttons & 3));
    }
    return 4;
}

static unsigned focaltech(FamDev *d, unsigned char *p)
{
    int i, n = d->fingers, pressed = d->buttons & 1;
    unsigned len = 6;

    memset(p, 0, 6);
    p[0] = (unsigned char)(0x03 | (pressed << 4));
    p[1] = (unsigned char)((1 << n) - 1);
    for (i = 0; i < n; i++) {
        int x = nat_x(d, d->x[i]), y = 13 * 128 - nat_y(d, d->y[i]);
        unsigned char *q = p + len;

        q[0] = (unsigned char)(0x06 | (pressed << 4));
        q[1] = (unsigned char)(((i + 1) << 4) | ((x >> 8) & 0x0F));
        q[2] = (unsigned char)(x & 0xFF);
        q[3] = (unsigned char)((y >> 8) & 0xFF);
        q[4] = (unsigned char)(y & 0xFF);
        q[5] = (unsigned char)(((d->z >> 4) & 0x0F) << 4);
        len += 6;
    }
    return len;
}

static unsigned cypress(FamDev *d, unsigned char *p)
{
    int f = d->fingers > 3 ? 3 : d->fingers;
    int pressure = d->submode == 0;
    int x, y, z = clamp(d->z, 1, 255);
    unsigned len;

    if (!f) {
        p[0] = (unsigned char)(d->buttons & 3);
        return 1;
    }
    x = nat_x(d, d->x[0]);
    y = nat_y(d, d->y[0]);
    p[0] = (unsigned char)((f << 6) | (d->buttons & 3));
    p[1] = (unsigned char)((((x >> 8) & 7) << 4) | ((y >> 8) & 7));
    p[2] = (unsigned char)(x & 0xFF);
    p[3] = (unsigned char)(y & 0xFF);
    len = 4;
    if (pressure) {
        p[len++] = (unsigned char)z;
    }
    if (f == 2) {
        x = nat_x(d, d->x[1]);
        y = nat_y(d, d->y[1]);
        p[len++] = (unsigned char)((((x >> 8) & 0x0F) << 4) | ((y >> 8) & 0x0F));
        p[len++] = (unsigned char)(x & 0xFF);
        p[len++] = (unsigned char)(y & 0xFF);
    }
    return len;
}

static void fsp_abs(FamDev *d, unsigned char *p, int x, int y, int flags)
{
    int b = d->buttons & 3;

    p[0] = (unsigned char)(0x48 | flags | b | (b ? 0x10 : 0));
    p[1] = (unsigned char)(x >> 2);
    p[2] = (unsigned char)(y >> 2);
    p[3] = (unsigned char)(((x & 3) << 2) | (y & 3));
}

static unsigned sentelic(FamDev *d, unsigned char *p)
{
    if (!d->fingers) {
        fsp_abs(d, p, 0, 0, 0);
        return 4;
    }
    if (d->fingers < 2) {
        fsp_abs(d, p, nat_x(d, d->x[0]), nat_y(d, d->y[0]), 0);
        return 4;
    }
    fsp_abs(d, p, nat_x(d, d->x[0]), nat_y(d, d->y[0]), 0x20);
    fsp_abs(d, p + 4, nat_x(d, d->x[1]), nat_y(d, d->y[1]), 0x20 | 0x04);
    return 8;
}

static unsigned lifebook(FamDev *d, unsigned char *p)
{
    int t = d->fingers ? 0x04 : 0, b = d->buttons & 3;
    int x = d->fingers ? nat_x(d, d->x[0]) : 0;
    int y = d->fingers ? (d->submode ? 4096 : 1024) - nat_y(d, d->y[0]) : 0;

    if (!d->submode) {
        p[0] = (unsigned char)((((y >> 8) & 3) << 6) | (((x >> 8) & 3) << 4) | t | b);
        p[1] = (unsigned char)(x & 0xFF);
        p[2] = (unsigned char)(y & 0xFF);
        return 3;
    }
    p[0] = (unsigned char)(t | b);
    p[1] = (unsigned char)(((x >> 6) & 0x3F) | (((y >> 4) & 3) << 6));
    p[2] = (unsigned char)((x & 0x3F) | (((x >> 4) & 3) << 6));
    p[3] = (unsigned char)(0xC0 | t | b);
    p[4] = (unsigned char)(((y >> 6) & 0x3F) | (((x >> 4) & 3) << 6));
    p[5] = (unsigned char)((y & 0x3F) | (((y >> 4) & 3) << 6));
    return 6;
}

static int byd_report(FamDev *d, int poll)
{
    unsigned char p[4];
    int b = d->buttons & 3;

    if (d->fingers && !d->byd_down) {
        int x = nat_x(d, d->x[0]), y = nat_y(d, d->y[0]);

        p[0] = (unsigned char)(0x08 | b);
        p[1] = (unsigned char)(x / 44);
        p[2] = (unsigned char)(255 - y / 26);
        p[3] = 0xF8;
        d->byd_down = 1;
        d->byd_x = (x / 44) * 44;
        d->byd_y = (y / 26) * 26;
    } else {
        int dx = 0, dy = 0;

        if (d->fingers) {
            dx = clamp((nat_x(d, d->x[0]) - d->byd_x) / 11, -255, 255);
            dy = clamp((d->byd_y - nat_y(d, d->y[0])) / 11, -255, 255);
            d->byd_x += dx * 11;
            d->byd_y -= dy * 11;
        } else {
            d->byd_down = 0;
        }
        if (!poll && !dx && !dy && d->buttons == d->sent_buttons) {
            return 0;
        }
        p[0] = (unsigned char)(0x08 | b | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0));
        p[1] = (unsigned char)dx;
        p[2] = (unsigned char)dy;
        p[3] = 0x00;
    }
    send(d, 0, p, 4);
    d->packets++;
    d->sent_buttons = d->buttons;
    return 1;
}

static int native_report(FamDev *d, int poll)
{
    unsigned char p[48];
    unsigned len = 0;

    if (d->family == FAM_BYD) {
        d->lift_pending = 0;
        return byd_report(d, poll);
    }
    if (!poll && !d->fingers && !d->lift_pending && d->buttons == d->sent_buttons) {
        return 0;
    }
    switch (d->family) {
    case FAM_ALPS_V1: len = alps_v1(d, p); break;
    case FAM_ALPS_V3: case FAM_ALPS_V3R: len = alps_v3(d, p); break;
    case FAM_ALPS_V4: len = alps_v4(d, p); break;
    case FAM_ALPS_V5: len = alps_v5(d, p); break;
    case FAM_ALPS_V6: len = alps_v6(d, p); break;
    case FAM_ALPS_V7: len = alps_v7(d, p); break;
    case FAM_ALPS_V8: len = alps_v8(d, p); break;
    case FAM_SYN_OLD: len = syn_old(d, p); break;
    case FAM_ELAN_V1: len = elan_v1(d, p); break;
    case FAM_FOCALTECH: len = focaltech(d, p); break;
    case FAM_CYPRESS: len = cypress(d, p); break;
    case FAM_SENTELIC: len = sentelic(d, p); break;
    case FAM_LIFEBOOK: len = lifebook(d, p); break;
    default: return rel_report(d, poll);
    }
    send(d, 0, p, len);
    d->packets++;
    d->lift_pending = 0;
    d->sent_buttons = d->buttons;
    return 1;
}

static int emit(FamDev *d, int poll)
{
    return d->native ? native_report(d, poll) : rel_report(d, poll);
}

int fam_report(FamDev *d)
{
    if (!fam_streaming(d) || d->count) {
        return 0;
    }
    return emit(d, 0);
}

void fam_touch(FamDev *d, int fingers, const int *xy, int pairs, int z, int buttons)
{
    int i, was = d->fingers;

    fingers = clamp(fingers, 0, FAM_FINGERS);
    for (i = 0; i < fingers; i++) {
        int k = i < pairs ? i : pairs - 1;

        if (k >= 0) {
            d->x[i] = clamp(xy[2 * k], 0, 1000);
            d->y[i] = clamp(xy[2 * k + 1], 0, 1000);
        }
    }
    d->fingers = fingers;
    d->z = z > 0 ? clamp(z, 1, 255) : 60;
    d->buttons = buttons & 7;
    if (fingers && !was) {
        d->rel_x = d->x[0];
        d->rel_y = d->y[0];
    }
    if (!fingers && was) {
        d->lift_pending = 1;
    }
}

int fam_move(FamDev *d, int dx, int dy, int buttons)
{
    if (!fam_streaming(d) || d->count) {
        return 0;
    }
    if (d->native && d->family != FAM_LIFEBOOK) {
        return 0;
    }
    if (d->native) {
        unsigned char p[3];

        dx = clamp(dx, -255, 255);
        dy = clamp(dy, -255, 255);
        p[0] = (unsigned char)(0x08 | (buttons & 3) | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0));
        p[1] = (unsigned char)dx;
        p[2] = (unsigned char)dy;
        send(d, 0, p, 3);
        d->packets++;
        return 1;
    }
    rel_packet(d, dx, dy, buttons, 0x08);
    return 1;
}

int fam_stick(FamDev *d, int dx, int dy, int buttons)
{
    unsigned char p[6];
    int dual = (d->opts & FAM_OPT_DUALPOINT) != 0, b = buttons & 7;

    if (!fam_streaming(d) || d->count) {
        return 0;
    }
    if (!d->native) {
        rel_packet(d, dx, dy, buttons, 0x08);
        return 1;
    }
    if (!dual) {
        return 0;
    }
    switch (d->family) {
    case FAM_ALPS_V3:
    case FAM_ALPS_V3R: {
        int x = clamp(dx * 8, -128, 127), y = clamp(dy * 8, -128, 127);

        p[0] = (unsigned char)(0xCF | (((x >> 7) & 1) << 5) | (((y >> 7) & 1) << 4));
        p[1] = (unsigned char)(x & 0x7F);
        p[2] = (unsigned char)(y & 0x7F);
        p[3] = (unsigned char)b;
        p[4] = 0x20;
        p[5] = 0x3F;
        break;
    }
    case FAM_ALPS_V6: {
        int x = clamp(dx * 4, -128, 127), y = clamp(dy * 4, -128, 127);

        p[0] = 0xFF;
        p[1] = (unsigned char)(x & 0xFF);
        p[2] = (unsigned char)(y & 0xFF);
        p[3] = (unsigned char)((((x >> 7) & 1) << 5) | (((y >> 7) & 1) << 6) | (b & 7));
        p[4] = 0x20;
        p[5] = 0x7F;
        break;
    }
    case FAM_ALPS_V7: {
        int x = clamp(dx, -128, 127) & 0xFF, y = clamp(dy, -128, 127) & 0xFF, z = 0x20;

        p[0] = 0x48;
        p[1] = (unsigned char)b;
        p[2] = (unsigned char)(0x40 | (x & 0xBF));
        p[3] = (unsigned char)(0x48 | (((x >> 6) & 1) << 4) | (((y >> 6) & 1) << 5) |
                               (y & 7) | (((z >> 6) & 1) << 7));
        p[4] = (unsigned char)(0x06 | (y & 0xB8));
        p[5] = (unsigned char)(z & 0x3F);
        break;
    }
    case FAM_ALPS_V8: {
        int x = clamp(dx, -128, 127) & 0xFF, y = clamp(dy, -128, 127) & 0xFF;

        if (!(d->opts & FAM_OPT_SS5)) {
            return 0;
        }
        p[0] = (unsigned char)(0x18 | (b << 5) | ((x >> 7) & 1));
        p[1] = (unsigned char)(x & 0x7F);
        p[2] = (unsigned char)(y & 0x7F);
        p[3] = (unsigned char)(0x28 | ((y >> 7) & 1));
        p[4] = 0x20;
        p[5] = 0x00;
        break;
    }
    default:
        return 0;
    }
    send(d, 0, p, 6);
    d->packets++;
    return 1;
}

int fam_gesture(FamDev *d, int code)
{
    unsigned char p[4];

    if (d->family != FAM_BYD || !d->native || !fam_streaming(d) || d->count) {
        return 0;
    }
    p[0] = (unsigned char)(0x08 | (d->buttons & 3));
    p[1] = 0;
    p[2] = 0;
    p[3] = (unsigned char)code;
    send(d, 0, p, 4);
    d->packets++;
    return 1;
}

/* ---- identification replies ---- */

static void status(FamDev *d)
{
    int b = d->buttons;

    ack3(d, (d->remote ? 0x40 : 0) | (d->enabled ? 0x20 : 0) | (d->scale21 ? 0x10 : 0) |
            ((b & 1) ? 0x04 : 0) | ((b & 4) ? 0x02 : 0) | ((b & 2) ? 0x01 : 0),
         d->res, d->rate);
}

static const unsigned char alps_e7[][3] = {
    { 0x00, 0x00, 0x00 },
    { 0x33, 0x02, 0x0A },       /* v1: UMAX-530T, alps_model_data */
    { 0x73, 0x02, 0x64 },       /* v3 Pinnacle */
    { 0x73, 0x02, 0x64 },       /* v3 Rushmore */
    { 0x73, 0x02, 0x64 },       /* v4 */
    { 0x73, 0x03, 0x50 },       /* v5 Dolphin */
    { 0x73, 0x00, 0x14 },       /* v6: Dell XT2, alps_model_data */
    { 0x73, 0x03, 0x0A },       /* v7 */
    { 0x73, 0x03, 0x14 },       /* v8 SS4 */
};

static const unsigned char alps_ec[][3] = {
    { 0x00, 0x00, 0x00 },
    { 0x00, 0x00, 0x0A },
    { 0x88, 0x07, 0x9D },
    { 0x88, 0x08, 0x1D },
    { 0x88, 0x07, 0x8A },
    { 0x73, 0x02, 0x0A },
    { 0x00, 0x00, 0x64 },
    { 0x88, 0xBA, 0x22 },
    { 0x73, 0x03, 0x0A },
};

static void alps_report(FamDev *d, int which)
{
    int v = d->family - FAM_ALPS_V1 + 1;
    const unsigned char *r;

    if (which == 0xE6) {
        ack3(d, 0x00, 0x00, d->family == FAM_ALPS_V1 ? 0x0A : 0x64);
        return;
    }
    if (which == 0xE7) {
        r = alps_e7[v];
        if (d->family == FAM_ALPS_V8 && (d->opts & FAM_OPT_SS5)) {
            ack3(d, 0x73, 0x03, 0x28);
            return;
        }
        ack3(d, r[0], r[1], r[2]);
        return;
    }
    d->fail_ec = 1;
    r = alps_ec[v];
    if (d->family == FAM_ALPS_V7 && (d->opts & FAM_OPT_BUTTONPAD)) {
        ack3(d, 0x88, 0xB3, 0x22);
        return;
    }
    ack3(d, r[0], r[1], r[2]);
}

/* the Status Request of an ALPS pad outside its command mode */
static int alps_e9(FamDev *d)
{
    int ss5 = (d->opts & FAM_OPT_SS5) != 0;

    if (d->family == FAM_ALPS_V6 && op_is(d, 0, 0xE7) && op_is(d, 1, 0xE6) &&
        op_is(d, 2, 0xE7) && op_is(d, 3, 0xF5) && op_is(d, 4, 0xF5) &&
        op_is(d, 5, 0xE9) && op_is(d, 6, 0xEC)) {
        /* alps_monitor_mode: EC E9 F5 F5 E7 E6 E7 E9 */
        status(d);
        d->cmd_mode = 2;
        d->mon_active = 0;
        return 1;
    }
    if (last_three(d, 0xE6) || last_three(d, 0xE7)) {
        alps_report(d, op_at(d, 0)->cmd);
        return 1;
    }
    if (last_three(d, 0xEC)) {
        alps_report(d, 0xEC);
        if (alps_has_cmd_mode(d)) {
            d->cmd_mode = 1;
            d->nib_state = 0;
        }
        return 1;
    }
    if (d->family == FAM_ALPS_V8 && op_is(d, 0, 0xF0) && op_is(d, 1, 0xF0)) {
        /* alps_get_otp_values_ss4_v2, index 1 */
        if (ss5) {
            ack3(d, (d->opts & FAM_OPT_BUTTONPAD) ? 0x02 : 0x00, 0x00, 0x00);
        } else {
            ack3(d, 0x5E, (d->opts & FAM_OPT_BUTTONPAD) ? 0x08 : 0x00, 0x00);
        }
        return 1;
    }
    if (d->family == FAM_ALPS_V8 && op_is(d, 0, 0xEA) && op_is(d, 1, 0xEA)) {
        /* index 0 */
        if (ss5) {
            ack3(d, (d->opts & FAM_OPT_DUALPOINT) ? 0x10 : 0x00, 0x00, 0xCF);
        } else {
            ack3(d, 0x00, 0x00, 0x00);
        }
        return 1;
    }
    return 0;
}

static void syn_query(FamDev *d, unsigned q)
{
    unsigned long v = d->fw;

    switch (q) {
    case 0x00: identified(d); break;
    case 0x01: v = 0x3B4700UL | d->mode; break;
    case 0x02: v = 0x004700UL; break;           /* not extended, submodel 47h */
    case 0x03: v = 0x010001UL; break;           /* no new absolute format */
    case 0x08: v = 0x558040UL; break;
    }
    ack3(d, (int)(v >> 16) & 0xFF, (int)(v >> 8) & 0xFF, (int)v & 0xFF);
}

static void elan_query(FamDev *d, unsigned q)
{
    switch (q) {
    case 0x01:
        ack3(d, (int)(d->fw >> 16) & 0xFF, (int)(d->fw >> 8) & 0xFF, (int)d->fw & 0xFF);
        identified(d);
        break;
    default:
        ack3(d, 0x00, 0x00, 0x00);
        break;
    }
}

static int cypress_e9(FamDev *d)
{
    unsigned cmd, a0, a1, a2, a3;
    unsigned char m[8];

    if (!e8_run(d, 0, &cmd)) {
        return 0;
    }
    /* cypress_send_ext_cmd sends DD first: the oldest E8 holds bits 1:0 */
    a0 = op_at(d, 3)->arg & 3;
    a1 = op_at(d, 2)->arg & 3;
    a2 = op_at(d, 1)->arg & 3;
    a3 = op_at(d, 0)->arg & 3;
    cmd = (a3 << 6) | (a2 << 4) | (a1 << 2) | a0;
    switch (cmd) {
    case 0x00:
        ack3(d, 0x33, 0xCC, (int)(d->fw & 0xFF));
        identified(d);
        return 1;
    case 0x01:
        m[0] = 1600 & 0xFF; m[1] = 1600 >> 8;
        m[2] = 900 & 0xFF; m[3] = 900 >> 8;
        m[4] = 0; m[5] = 255; m[6] = 0; m[7] = 0;
        send(d, 1, m, 8);
        return 1;
    case 0x10:
    case 0x11:
        d->submode = cmd == 0x10;
        set_native(d, 1);
        break;
    case 0x20:
        set_native(d, 0);
        break;
    }
    status(d);
    return 1;
}

static int family_e9(FamDev *d)
{
    unsigned v, r;

    if (is_alps(d)) {
        return alps_e9(d);
    }
    switch (d->family) {
    case FAM_SYN_OLD:
        if (e8_run(d, 0, &v)) {
            syn_query(d, v);
            return 1;
        }
        break;
    case FAM_ELAN_V1:
        if (op_is(d, 0, 0xE6) && op_is(d, 1, 0xE6) && op_is(d, 2, 0xE6)) {
            ack3(d, 0x3C, 0x03, 0xC8);          /* the magic knock */
            return 1;
        }
        if (slice_at(d, 0, &r) && slice_at(d, 5, &v) && v == 0x10) {
            ack3(d, (int)reg_get(d, r) & 0xFF, 0x00, 0x00);
            return 1;
        }
        if (e8_run(d, 0, &v)) {
            elan_query(d, v);
            return 1;
        }
        break;
    case FAM_FOCALTECH:
        if (op_is(d, 0, 0xE8) && op_arg(d, 1, 0xE8, 0) && op_arg(d, 2, 0xE8, 0) &&
            op_arg(d, 3, 0xE8, 0) && op_is(d, 4, 0xE6)) {
            /* focaltech_read_register; register 2 is the size */
            if (op_at(d, 0)->arg == 2) {
                ack3(d, 0x00, 24, 13);
                identified(d);
            } else {
                ack3(d, 0x00, 0x00, 0x00);
            }
            return 1;
        }
        break;
    case FAM_CYPRESS:
        return cypress_e9(d);
    case FAM_BYD:
        if (e8_run(d, 0, &v) && v == 0xFF && d->rate == 100) {
            identified(d);                  /* byd_detect */
        }
        break;
    case FAM_SENTELIC:
        if (d->fsp_latch) {
            d->fsp_latch = 0;
            ack3(d, (d->remote ? 0x40 : 0) | (d->enabled ? 0x20 : 0) |
                    (d->scale21 ? 0x10 : 0), d->res, d->fsp_value);
            if (d->fsp_addr_read == 0x00) {
                identified(d);
            }
            return 1;
        }
        break;
    }
    return 0;
}

/* ---- ALPS command mode and v6 monitor mode ---- */

static int nibble_rate(int rate)
{
    static const unsigned char rates[] = { 0x0A, 0x14, 0x28, 0x3C, 0x50, 0x64, 0xC8 };
    int i;

    for (i = 0; i < 7; i++) {
        if (rates[i] == rate) {
            return i;
        }
    }
    return -1;
}

static void nibble(FamDev *d, int n)
{
    if (d->cmd_mode == 2) {
        if (d->mon_active && d->mon_count < 9) {
            d->mon_nib[d->mon_count++] = (unsigned char)n;
        }
        return;
    }
    if (d->nib_state == 1) {
        d->nib_word = (d->nib_word << 4) | (unsigned)n;
        if (++d->nib_count == 4) {
            d->addr = d->nib_word & 0xFFFF;
            d->nib_state = 2;
            d->nib_count = 0;
            d->nib_word = 0;
        }
    } else if (d->nib_state == 2) {
        d->nib_word = (d->nib_word << 4) | (unsigned)n;
        if (++d->nib_count == 2) {
            reg_set(d, d->addr, d->nib_word & 0xFF);
            d->nib_count = 0;
            d->nib_word = 0;
        }
    }
}

static void monitor_end(FamDev *d)
{
    const unsigned char *n = d->mon_nib;

    if (d->mon_count == 9) {
        unsigned w = n[0] | (n[1] << 4) | ((unsigned)n[2] << 8);
        unsigned a = n[3] | (n[4] << 4) | ((unsigned)n[5] << 8);
        unsigned v = n[6] | (n[7] << 4) | ((unsigned)n[8] << 8);

        if (w == 0x0A0) {
            reg_set(d, 0x8000 | a, v);
        }
    }
    d->mon_active = 0;
    d->mon_count = 0;
}

static int alps_cmd(FamDev *d, int b)
{
    int v4 = d->family == FAM_ALPS_V4, n = -1;

    if (d->cmd_mode == 2) {
        if (b == 0xEC) {
            d->cmd_mode = 0;
            d->mon_active = 0;
            ack(d);
            record(d, b, 0, 0);
            return 1;
        }
        if (!d->mon_active) {
            if (b != 0xF4) {
                return 0;
            }
            d->mon_active = 1;
            d->mon_count = 0;
            ack(d);
            record(d, b, 0, 0);
            return 1;
        }
        switch (b) {
        case 0xF5:
            monitor_end(d);
            ack(d);
            record(d, b, 0, 0);
            return 1;
        case 0xF4: n = 0; ack(d); break;
        case 0xF2: {
            unsigned char z = 0;

            n = 8;
            send(d, 1, &z, 1);
            break;
        }
        case 0xE9: n = 9; status(d); break;
        case 0xE7: n = 14; ack(d); break;
        case 0xE6: n = 15; ack(d); break;
        case 0xE8: case 0xF3:
            ack(d);
            d->pending = b;
            return 1;
        default:
            return 0;
        }
        nibble(d, n);
        record(d, b, 0, 0);
        return 1;
    }
    if (b == 0xEA) {
        d->cmd_mode = 0;
        d->nib_state = 0;
        ack(d);
        if (d->fail_ec) {
            identified(d);                  /* alps_identify is over */
        }
        record(d, b, 0, 0);
        return 1;
    }
    if (b == (v4 ? 0xF5 : 0xEC)) {
        d->nib_state = 1;
        d->nib_count = 0;
        d->nib_word = 0;
        ack(d);
        record(d, b, 0, 0);
        return 1;
    }
    switch (b) {
    case 0xE9:
        if (d->nib_state == 2) {
            ack3(d, (int)(d->addr >> 8), (int)(d->addr & 0xFF), (int)reg_get(d, d->addr) & 0xFF);
        } else if (last_three(d, 0xEC)) {
            alps_report(d, 0xEC);
        } else {
            status(d);
        }
        record(d, b, 0, 0);
        return 1;
    case 0xF0: if (v4) return 0; n = 0; break;
    case 0xF4: if (!v4) return 0; n = 0; break;
    case 0xF6: n = 1; break;
    case 0xE7: n = 2; break;
    case 0xE6: n = 15; break;
    case 0xF2: {
        unsigned char z = 0;

        send(d, 1, &z, 1);              /* ALPS_CMD_NIBBLE_10: one byte */
        nibble(d, 10);
        record(d, b, 0, 0);
        return 1;
    }
    case 0xE8: case 0xF3:
        ack(d);
        d->pending = b;
        return 1;
    default:
        return 0;
    }
    ack(d);
    nibble(d, n);
    record(d, b, 0, 0);
    return 1;
}

static int alps_arg(FamDev *d, int cmd, int arg)
{
    int n;

    if (cmd == 0xE8 && arg >= 0 && arg <= 3) {
        n = d->cmd_mode == 2 ? 10 + arg : 11 + arg;
    } else if (cmd == 0xF3 && (n = nibble_rate(arg)) >= 0) {
        n += d->cmd_mode == 2 ? 1 : 3;
    } else {
        return 0;
    }
    d->pending = 0;
    d->retry = 0;
    ack(d);
    nibble(d, n);
    record(d, cmd, arg, 1);
    return 1;
}

/* ---- Sentelic register access (fsp_reg_read, fsp_reg_write) ---- */

static int fsp_first(int b)
{
    switch (b) {
    case 0x66: case 0xCC: case 0x68: case 0x83: case 0x55: case 0x77:
    case 0x74: case 0x38: case 0x33: case 0x44: case 0x47:
        return 1;
    default:
        return 0;
    }
}

static unsigned char fsp_swap(unsigned char v)
{
    return (unsigned char)((v >> 4) | (v << 4));
}

static void fsp_latch_reg(FamDev *d, unsigned char addr)
{
    if (d->fsp_page == 0x0B && addr >= 0x40 && addr <= 0x42) {
        static const unsigned char sn[3] = { 0x12, 0x34, 0x56 };

        d->fsp_value = sn[addr - 0x40];
    } else {
        d->fsp_value = (unsigned char)reg_get(d, addr);
    }
    d->fsp_addr_read = addr;
    d->fsp_latch = 1;
    d->fsp_read = 0;
}

static void fsp_pair(FamDev *d, unsigned char a, unsigned char b)
{
    unsigned char v;

    switch (a) {
    case 0x66:
        if (d->fsp_read) {
            fsp_latch_reg(d, b);
        } else if (b == 0x88) {
            d->fsp_read = 1;
        }
        return;
    case 0xCC:
    case 0x68:
        if (d->fsp_read) {
            fsp_latch_reg(d, (unsigned char)(a == 0xCC ? fsp_swap(b) : ~b));
        }
        return;
    case 0x83:
        if (d->fsp_read && b == 0x88) {
            d->fsp_value = d->fsp_page;
            d->fsp_addr_read = 0xFF;
            d->fsp_latch = 1;
            d->fsp_read = 0;
        }
        return;
    case 0x55: case 0x77: case 0x74:
        d->fsp_addr = (unsigned char)(a == 0x55 ? b : a == 0x77 ? fsp_swap(b) : ~b);
        d->fsp_write = 1;
        d->fsp_read = 0;
        return;
    case 0x38:
        if (b == 0x88) {
            d->fsp_page_write = 1;
        }
        d->fsp_read = 0;
        return;
    default:
        v = (unsigned char)(a == 0x33 ? b : a == 0x44 ? fsp_swap(b) : ~b);
        if (d->fsp_write) {
            reg_set(d, d->fsp_addr, v);
            d->fsp_write = 0;
        } else if (d->fsp_page_write) {
            d->fsp_page = v;
            d->fsp_page_write = 0;
        }
        d->fsp_read = 0;
        return;
    }
}

/* ---- the family layer ---- */

static int family_cmd(FamDev *d, int b)
{
    if (d->cmd_mode && is_alps(d)) {
        return alps_cmd(d, b);
    }
    switch (d->family) {
    case FAM_FOCALTECH:
        if (b == 0xF8) {
            ack(d);
            d->pending = b;
            return 1;
        }
        break;
    case FAM_BYD:
        if ((b >= 0xC0 && b <= 0xDF) || b == 0xE0 || b == 0xE2 || b == 0xE3 ||
            b == 0xE4 || b == 0xE5 || (b == 0xE1 && d->byd_session)) {
            ack(d);
            d->pending = b;
            return 1;
        }
        break;
    }
    return 0;
}

static int family_arg(FamDev *d, int cmd, int arg)
{
    if (d->cmd_mode && is_alps(d)) {
        return alps_arg(d, cmd, arg);
    }
    switch (d->family) {
    case FAM_SENTELIC:
        if (cmd != 0xF3) {
            break;
        }
        if (d->fsp_stage) {
            d->fsp_stage = 0;
            d->pending = 0;
            d->retry = 0;
            send_byte(d, ERROR);
            fsp_pair(d, d->fsp_first, (unsigned char)arg);
            return 1;
        }
        if (fsp_first(arg)) {
            d->fsp_first = (unsigned char)arg;
            d->fsp_stage = 1;
            send_byte(d, RESEND);
            return 1;
        }
        break;
    case FAM_LIFEBOOK:
        if (cmd == 0xE8) {
            if (arg == 0x07) {
                d->submode = 0;
                set_native(d, 1);
            } else if (arg == 0x08 && (d->opts & FAM_OPT_LIFEBOOK6)) {
                d->submode = 1;
                set_native(d, 1);
            } else if (arg == 0x06) {
                set_native(d, 0);
            }
        }
        break;
    case FAM_FOCALTECH:
    case FAM_BYD:
        if (cmd == 0xE8 || cmd == 0xF3) {
            break;
        }
        d->pending = 0;
        d->retry = 0;
        if (cmd == 0xE0 && arg == 0x01) {
            static const unsigned char r[4] = { 0x08, 0x41, 0x3C, 0x2A };

            send(d, 1, r, 4);
        } else {
            ack(d);
        }
        record(d, cmd, arg, 1);
        if (d->family == FAM_FOCALTECH) {
            if (op_arg(d, 0, 0xF8, 1) && op_arg(d, 1, 0xF8, 0) &&
                op_arg(d, 2, 0xF8, 0) && op_arg(d, 3, 0xF8, 0)) {
                set_native(d, 1);
            }
        } else if (cmd == 0xD1) {
            set_native(d, arg == 0x02);
        } else if (cmd == 0xE2) {
            d->byd_session = arg == 0x00;
        }
        return 1;
    }
    return 0;
}

/* after each completed command outside the ALPS command modes */
static void family_after(FamDev *d)
{
    unsigned v, a, r;

    switch (d->family) {
    case FAM_ALPS_V1:
    case FAM_ALPS_V6:
        if (op_is(d, 0, 0xF5) && op_is(d, 1, 0xE7) && op_is(d, 2, 0xE7) && op_is(d, 3, 0xE7)) {
            d->passthrough = 1;
        } else if (op_is(d, 0, 0xF5) && op_is(d, 1, 0xE6) && op_is(d, 2, 0xE6) &&
                   op_is(d, 3, 0xE6)) {
            d->passthrough = 0;
        }
        if (d->family == FAM_ALPS_V1 && op_is(d, 0, 0xF4) && op_is(d, 1, 0xF5) &&
            op_is(d, 2, 0xF5) && op_is(d, 3, 0xF5) && op_is(d, 4, 0xF5)) {
            set_native(d, 1);               /* alps_absolute_mode_v1_v2 */
        }
        break;
    case FAM_ALPS_V5:
        if (op_arg(d, 0, 0xF3, 0x28) && op_arg(d, 1, 0xF3, 0x64) && op_is(d, 2, 0xEA)) {
            set_native(d, 1);               /* alps_hw_init_dolphin_v1 */
        }
        break;
    case FAM_ALPS_V4:
        if (op_arg(d, 0, 0xF3, 0x50) && op_arg(d, 1, 0xF3, 0x64) && op_arg(d, 2, 0xF3, 0xC8)) {
            d->submode = 1;                 /* alps_hw_init_v4: 8-byte packets */
            d->v4_frag = 0;
        }
        break;
    case FAM_ALPS_V8:
        if (op_arg(d, 0, 0xF3, 0x28) && op_arg(d, 1, 0xF3, 0x64) && op_is(d, 2, 0xEA) &&
            op_is(d, 3, 0xEA)) {
            set_native(d, 1);               /* alps_hw_init_ss4_v2 */
        }
        break;
    case FAM_SYN_OLD:
        if (op_arg(d, 0, 0xF3, 0x14) && e8_run(d, 1, &v)) {
            d->mode = (unsigned char)v;     /* synaptics_mode_cmd */
            d->modesets++;
            d->native = (v & 0x80) != 0;
            d->lift_pending = 0;
            d->sent_buttons = d->buttons;
        }
        break;
    case FAM_ELAN_V1:
        /* elantech_write_reg, hardware version 1 */
        if (op_is(d, 0, 0xE6) && slice_at(d, 1, &v) && slice_at(d, 6, &r) &&
            slice_at(d, 11, &a) && a == 0x11) {
            reg_set(d, r, v);
        }
        break;
    }
}

/* ---- the PS/2 command layer ---- */

static int valid_rate(int rate)
{
    return rate == 10 || rate == 20 || rate == 40 || rate == 60 ||
           rate == 80 || rate == 100 || rate == 200;
}

static void knock(FamDev *d, int rate)
{
    d->knock[0] = d->knock[1];
    d->knock[1] = d->knock[2];
    d->knock[2] = (unsigned char)rate;
    if (d->knock[0] == 200 && d->knock[2] == 80) {
        if (d->knock[1] == 100 && !(d->opts & FAM_OPT_NO_IMPS) && d->id == 0) {
            d->id = 3;
        } else if (d->knock[1] == 200 && d->family == FAM_SENTELIC) {
            d->id = 4;                      /* fsp_activate_protocol */
        }
    }
}

static void argument(FamDev *d, int b)
{
    int cmd = d->pending;

    if (family_arg(d, cmd, b)) {
        if (!d->pending && !d->cmd_mode) {
            family_after(d);
        }
        return;
    }
    if ((cmd == 0xE8 && b > 3) || (cmd == 0xF3 && !valid_rate(b))) {
        if (!d->retry) {
            d->retry = 1;
            send_byte(d, RESEND);
        } else {
            d->retry = 0;
            d->pending = 0;
            send_byte(d, ERROR);
        }
        return;
    }
    d->pending = 0;
    d->retry = 0;
    if (cmd == 0xE8) {
        d->res = b;
    } else if (cmd == 0xF3) {
        d->rate = b;
        knock(d, b);
    }
    ack(d);
    record(d, cmd, b, 1);
    family_after(d);
}

/* 1 when the fault switch has taken the byte */
static int fail_byte(FamDev *d, int b)
{
    if (!d->fail_at) {
        return 0;
    }
    if (!d->fail_on) {
        if (d->fail_stage != 3 || (b == 0xFF && !d->pending) || ++d->fail_count < d->fail_at) {
            return 0;
        }
        d->fail_on = 1;
        d->failures++;
        d->pending = d->retry = d->fsp_stage = d->wrap = 0;
    } else if (b == 0xFF) {
        return 0;
    }
    if (!d->fail_silent) {
        send_byte(d, RESEND);
    }
    return 1;
}

void fam_write(FamDev *d, int b)
{
    b &= 0xFF;
    d->commands++;
    /* a host byte ends the packet being sent */
    d->head = d->count = 0;
    if (fail_byte(d, b)) {
        return;
    }
    if (d->wrap && b != 0xEC && b != 0xFF) {
        send_byte(d, b);
        return;
    }
    if (d->pending) {
        argument(d, b);
        return;
    }
    if (b == 0xFE) {
        if (d->last_len) {
            unsigned i;

            for (i = 0; i < d->last_len; i++) {
                put(d, d->last[i]);
            }
        } else {
            put(d, RESEND);
        }
        return;
    }
    if (d->family == FAM_SENTELIC && b != 0xF3 && b != 0xE9) {
        /* another command ends a register access in progress */
        d->fsp_read = d->fsp_write = d->fsp_page_write = 0;
    }
    if (family_cmd(d, b)) {
        return;
    }
    switch (b) {
    case 0xE6:
        d->scale21 = 0;
        ack(d);
        break;
    case 0xE7:
        d->scale21 = 1;
        ack(d);
        break;
    case 0xE8:
    case 0xF3:
        ack(d);
        d->pending = b;
        return;
    case 0xE9:
        if (!family_e9(d)) {
            status(d);
        }
        break;
    case 0xEA:
        d->remote = 0;
        ack(d);
        if (d->fail_ec) {
            identified(d);                  /* ALPS v1, v6: alps_identify is over */
        }
        break;
    case 0xEB:
        put(d, ACK);
        emit(d, 1);
        break;
    case 0xEC:
        d->wrap = 0;
        ack(d);
        break;
    case 0xEE:
        d->wrap = 1;
        ack(d);
        break;
    case 0xF0:
        d->remote = 1;
        ack(d);
        break;
    case 0xF2: {
        unsigned char id = (unsigned char)d->id;

        send(d, 1, &id, 1);
        break;
    }
    case 0xF4:
        d->enabled = 1;
        d->sent_buttons = d->buttons;
        ack(d);
        break;
    case 0xF5:
        d->enabled = 0;
        ack(d);
        break;
    case 0xF6:
        mouse_defaults(d);
        if (d->family == FAM_SYN_OLD) {
            d->mode &= (unsigned char)~0x80;
            d->native = 0;
        }
        ack(d);
        break;
    case 0xFF: {
        static const unsigned char bat[2] = { 0xAA, 0x00 };

        /* the reset between the identifications, the one before BYD's set-up,
           or a new start */
        d->fail_stage = d->fail_stage == 1 && !d->fail_on ? (d->family == FAM_BYD ? 3 : 2) :
                        d->fail_stage == 2 ? 2 : 0;
        d->fail_count = 0;
        d->fail_on = d->fail_ec = 0;

        d->resets++;
        fam_power_on(d);
        send(d, 1, bat, 2);
        return;
    }
    default:
        send_byte(d, RESEND);
        return;
    }
    record(d, b, 0, 0);
    if (!d->cmd_mode) {
        family_after(d);
    }
}
