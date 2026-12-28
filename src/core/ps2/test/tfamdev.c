/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfamdev.c - self-check of the scripted PS/2 pads (famdev.c and the fampad
 * engine).  The host side here repeats the command sequences of Linux v6.12
 * drivers/input/mouse (psmouse-base.c, synaptics.c, alps.c, elantech.c,
 * focaltech.c, cypress_ps2.c, sentelic.c, lifebook.c, byd.c and
 * trackpoint.c) and decodes the packets with their formulas, so a pass says
 * that the device side answers what those drivers expect.
 *
 *   gcc -std=c89 -Isrc/include -Isrc/core/ps2/test \
 *       src/core/ps2/test/tfamdev.c src/core/ps2/test/famdev.c -o tfamdev
 *
 * A failed check prints "FAIL <check>"; the program then exits with 1.
 */
#include <stdio.h>
#include <string.h>
#include "famdev.h"

static int Fails, Checks;

static void check(int ok, const char *what, const char *family)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s (%s)\n", what, family);
        Fails++;
    }
}

/* ---- a libps2 ps2_command over the device ---- */

static FAMDEV T;

static int ps2_command(unsigned char *param, int cmd, int arg, int nresp)
{
    int i, b;

    famdev_drop(&T);
    famdev_write(&T, cmd);
    if (famdev_byte(&T) != 0xFA) {
        famdev_drop(&T);
        return -1;
    }
    if (arg >= 0) {
        famdev_write(&T, arg);
        if (famdev_byte(&T) != 0xFA) {
            famdev_drop(&T);
            return -1;
        }
    }
    for (i = 0; i < nresp; i++) {
        b = famdev_byte(&T);
        if (b < 0) {
            return -1;
        }
        param[i] = (unsigned char)b;
    }
    return 0;
}

/* ps2_sendbyte: the byte and its reply, whatever it is */
static int sendbyte(int byte)
{
    famdev_drop(&T);
    famdev_write(&T, byte);
    return famdev_byte(&T);
}

#define CMD(c) ps2_command(NULL, (c), -1, 0)
#define ARG(c, a) ps2_command(NULL, (c), (a), 0)
#define GETINFO(p) ps2_command((p), 0xE9, -1, 3)

static int sliced(int c)
{
    int i;

    if (CMD(0xE6)) {
        return -1;
    }
    for (i = 6; i >= 0; i -= 2) {
        if (ARG(0xE8, (c >> i) & 3)) {
            return -1;
        }
    }
    return 0;
}

static int reset(void)
{
    unsigned char p[2];

    return ps2_command(p, 0xFF, -1, 2) || p[0] != 0xAA || p[1] != 0x00 ? -1 : 0;
}

/* ---- the detection functions ---- */

static int synaptics_detect(unsigned char *p)
{
    ARG(0xE8, 0); ARG(0xE8, 0); ARG(0xE8, 0); ARG(0xE8, 0);
    p[0] = p[1] = p[2] = 0;
    GETINFO(p);
    return p[1] == 0x47;
}

static int alps_rpt(int init, int cmd, unsigned char *p)
{
    if (init && ARG(0xE8, 0)) {
        return -1;
    }
    if (CMD(cmd) || CMD(cmd) || CMD(cmd)) {
        return -1;
    }
    p[0] = p[1] = p[2] = 0xFF;
    return GETINFO(p);
}

/* alps_identify: the protocol version (0x100 ... 0x800) or 0 */
static int alps_identify(unsigned char *e7out, unsigned char *ecout)
{
    unsigned char e6[3], e7[3], ec[3];

    if (alps_rpt(1, 0xE6, e6)) {
        return 0;
    }
    if ((e6[0] & 0xF8) != 0 || e6[1] != 0 || (e6[2] != 10 && e6[2] != 100)) {
        return 0;
    }
    if (alps_rpt(1, 0xE7, e7) || alps_rpt(1, 0xEC, ec) || CMD(0xEA)) {
        return 0;
    }
    if (e7out) {
        memcpy(e7out, e7, 3);
        memcpy(ecout, ec, 3);
    }
    if (e7[0] == 0x33 && e7[1] == 0x02 && e7[2] == 0x0A) return 0x100;
    if (e7[0] == 0x73 && e7[1] == 0x00 && e7[2] == 0x14) return 0x600;
    if (e7[0] == 0x73 && e7[1] == 0x02 && e7[2] == 0x64 && ec[2] == 0x8A) return 0x400;
    if (e7[0] == 0x73 && e7[1] == 0x03 && e7[2] == 0x50 && ec[0] == 0x73 &&
        (ec[1] == 0x01 || ec[1] == 0x02)) return 0x500;
    if (ec[0] == 0x88 && ((ec[1] & 0xF0) == 0xB0 || (ec[1] & 0xF0) == 0xC0)) return 0x700;
    if (ec[0] == 0x88 && ec[1] == 0x08) return 0x310;
    if (ec[0] == 0x88 && ec[1] == 0x07 && ec[2] >= 0x90 && ec[2] <= 0x9D) return 0x300;
    if (e7[0] == 0x73 && e7[1] == 0x03 && (e7[2] == 0x14 || e7[2] == 0x28)) return 0x800;
    return 0;
}

static int elantech_detect(unsigned char *ver)
{
    unsigned char p[3];

    CMD(0xF6);
    if (CMD(0xF5) || CMD(0xE6) || CMD(0xE6) || CMD(0xE6) || GETINFO(p)) {
        return 0;
    }
    if (p[0] != 0x3C || p[1] != 0x03 || (p[2] != 0xC8 && p[2] != 0x00)) {
        return 0;
    }
    if (sliced(0x01) || GETINFO(p)) {
        return 0;
    }
    memcpy(ver, p, 3);
    if (p[0] == 0) {
        return 0;
    }
    if (p[1] == 0) {
        return 1;
    }
    return p[2] != 200 && p[2] != 100 && p[2] != 80 && p[2] != 60 && p[2] != 40 &&
           p[2] != 20 && p[2] != 10;
}

static int cypress_cmd(int cmd, unsigned char *p, int n)
{
    if (ARG(0xE8, cmd & 3) || ARG(0xE8, (cmd >> 2) & 3) ||
        ARG(0xE8, (cmd >> 4) & 3) || ARG(0xE8, (cmd >> 6) & 3)) {
        return -1;
    }
    return ps2_command(p, 0xE9, -1, n);
}

static int cypress_detect(void)
{
    unsigned char p[3];

    return !cypress_cmd(0x00, p, 3) && p[0] == 0x33 && p[1] == 0xCC;
}

static int fsp_reg_read(int reg, int *val)
{
    unsigned char p[3];
    int addr = reg;

    if (sendbyte(0xF3) != 0xFA) {
        return -1;
    }
    sendbyte(0x66);
    sendbyte(0x88);
    if (sendbyte(0xF3) != 0xFA) {
        return -1;
    }
    if (reg == 0xE9 || reg == 0xEE || reg == 0xF2 || reg == 0xFF) {
        addr = ~reg & 0xFF;
        sendbyte(0x68);
    } else if (reg == 10 || reg == 20 || reg == 40 || reg == 60 || reg == 80 ||
               reg == 100 || reg == 200) {
        addr = ((reg >> 4) | (reg << 4)) & 0xFF;
        sendbyte(0xCC);
    } else {
        sendbyte(0x66);
    }
    sendbyte(addr);
    if (GETINFO(p)) {
        return -1;
    }
    *val = p[2];
    return 0;
}

static int fsp_code(int v, int invert, int swap, int plain, int *out)
{
    if (v == 0xE9 || v == 0xEE || v == 0xF2 || v == 0xFF) {
        *out = ~v & 0xFF;
        return invert;
    }
    if (v == 10 || v == 20 || v == 40 || v == 60 || v == 80 || v == 100 || v == 200) {
        *out = ((v >> 4) | (v << 4)) & 0xFF;
        return swap;
    }
    *out = v;
    return plain;
}

/* fsp_reg_write with its address and value encodings */
static void fsp_reg_write(int reg, int val)
{
    int v;

    sendbyte(0xF3);
    sendbyte(fsp_code(reg, 0x74, 0x77, 0x55, &v));
    sendbyte(v);
    sendbyte(0xF3);
    sendbyte(fsp_code(val, 0x47, 0x44, 0x33, &v));
    sendbyte(v);
}

static int fsp_detect(void)
{
    int id = 0;

    return !fsp_reg_read(0x00, &id) && id == 0x01;
}

static int byd_detect(void)
{
    unsigned char p[3];

    if (ARG(0xE8, 3) || ARG(0xE8, 3) || ARG(0xE8, 3) || ARG(0xE8, 3) || GETINFO(p)) {
        return 0;
    }
    return p[1] == 0x03 && p[2] == 0x64;
}

static int trackpoint_detect(void)
{
    unsigned char p[2];

    return !ps2_command(p, 0xE1, -1, 2) && p[0] >= 1 && p[0] <= 7;
}

static int intellimouse_detect(void)
{
    unsigned char p[1];

    ARG(0xF3, 200); ARG(0xF3, 100); ARG(0xF3, 80);
    return !ps2_command(p, 0xF2, -1, 1) && p[0] == 3;
}

/* ---- packets ---- */

static unsigned char Pkt[96];
static int NPkt;

static void drain(void)
{
    int b;

    NPkt = 0;
    while ((b = famdev_byte(&T)) >= 0 && NPkt < (int)sizeof(Pkt)) {
        Pkt[NPkt++] = (unsigned char)b;
    }
}

static int expect_x(int pm)
{
    int x0, x1, y0, y1;

    fam_range(&T.dev, &x0, &x1, &y0, &y1);
    return x0 + (int)((long)pm * (x1 - x0) / 1000);
}

static int expect_y(int pm)
{
    int x0, x1, y0, y1;

    fam_range(&T.dev, &x0, &x1, &y0, &y1);
    return y0 + (int)((long)pm * (y1 - y0) / 1000);
}

static int touch(int fingers, int x, int y, int z, int buttons)
{
    int r = famdev_touch(&T, fingers, x, y, z, buttons);

    drain();
    return r;
}

static int touch2(int x0, int y0, int x1, int y1, int buttons)
{
    int r = famdev_touch2(&T, x0, y0, x1, y1, 60, buttons);

    drain();
    return r;
}

/* the Elantech parity table: 1 for an even number of set bits */
static int even_bits(int v)
{
    int n = 0;

    for (; v; v >>= 1) {
        n ^= v & 1;
    }
    return !n;
}

/* runs of set bits of a bitmap (alps_get_bitmap_points) */
static int runs(unsigned long map)
{
    int n = 0, prev = 0;

    while (map) {
        if ((map & 1) && !prev) {
            n++;
        }
        prev = (int)(map & 1);
        map >>= 1;
    }
    return n;
}

/* ---- per family ---- */

static const char *Name;

static void start(int family, unsigned opts, unsigned long fw)
{
    famdev_init(&T, family, opts, fw);
    Name = fam_family_name(family);
    check(!reset(), "reset answers FA AA 00", Name);
}

static void probe_matrix(int family, unsigned opts)
{
    unsigned char p[3];
    int alps;

    start(family, opts, 0);
    check(synaptics_detect(p) == (family == FAM_SYN_OLD), "synaptics_detect", Name);
    reset();
    alps = alps_identify(NULL, NULL);
    check((alps != 0) == (family >= FAM_ALPS_V1 && family <= FAM_ALPS_V8),
          "alps_identify", Name);
    reset();
    check(cypress_detect() == (family == FAM_CYPRESS), "cypress_detect", Name);
    reset();
    check(elantech_detect(p) == (family == FAM_ELAN_V1), "elantech_detect", Name);
    reset();
    check(!trackpoint_detect(), "TP_READ_ID refused", Name);
    reset();
    check(fsp_detect() == (family == FAM_SENTELIC), "fsp_detect", Name);
    reset();
    /* byd_detect accepts any mouse that reports resolution 3 and rate 100
       (Linux v6.12 does not run it unasked); only the Synaptics identify
       and the Elantech query replies differ */
    check(byd_detect() == (family != FAM_SYN_OLD && family != FAM_ELAN_V1),
          "byd_detect matches plain status replies", Name);
    reset();
    check(intellimouse_detect(), "IntelliMouse knock gives ID 3", Name);
    reset();
    check(!fam_native(&T.dev), "probes leave the device relative", Name);
    /* relative packets until switched */
    CMD(0xF4);
    touch(1, 500, 500, 60, 0);
    touch(1, 520, 490, 60, 0);
    check(NPkt == 3 && (Pkt[0] & 0x08) && Pkt[1] == 20 && Pkt[2] == 10,
          "relative packet before the mode switch", Name);
    touch(0, 0, 0, 0, 0);
}

static void alps_open(int expect)
{
    unsigned char e7[3], ec[3];
    int v;

    v = alps_identify(e7, ec);
    check(v == expect, "alps_identify protocol", Name);
    reset();
    check(alps_identify(e7, ec) == expect, "alps_identify after reset", Name);
}

static int cmd_mode(int v4)
{
    unsigned char p[3];

    if (alps_rpt(0, 0xEC, p)) {
        return -1;
    }
    (void)v4;
    return p[0] == 0x73 || (p[0] == 0x88 && (p[1] == 0x07 || p[1] == 0x08 ||
                                            (p[1] & 0xF0) == 0xB0 || (p[1] & 0xF0) == 0xC0)) ? 0 : -1;
}

static int nibble(int v4, int n)
{
    static const int v3[16][2] = {
        { 0xF0, -1 }, { 0xF6, -1 }, { 0xE7, -1 }, { 0xF3, 0x0A }, { 0xF3, 0x14 },
        { 0xF3, 0x28 }, { 0xF3, 0x3C }, { 0xF3, 0x50 }, { 0xF3, 0x64 }, { 0xF3, 0xC8 },
        { 0xF2, -2 }, { 0xE8, 0 }, { 0xE8, 1 }, { 0xE8, 2 }, { 0xE8, 3 }, { 0xE6, -1 }
    };
    unsigned char p[3];
    int c = v3[n][0], a = v3[n][1];

    if (v4 && n == 0) {
        c = 0xF4;
    }
    if (a == -2) {
        return ps2_command(p, c, -1, 1);
    }
    return ps2_command(NULL, c, a, 0);
}

static int set_addr(int v4, int addr)
{
    int i;

    if (CMD(v4 ? 0xF5 : 0xEC)) {
        return -1;
    }
    for (i = 12; i >= 0; i -= 4) {
        if (nibble(v4, (addr >> i) & 0xF)) {
            return -1;
        }
    }
    return 0;
}

static int read_reg(int v4, int addr)
{
    unsigned char p[3];

    if (set_addr(v4, addr) || GETINFO(p) || ((p[0] << 8) | p[1]) != addr) {
        return -1;
    }
    return p[2];
}

static int write_val(int v4, int value)
{
    return nibble(v4, (value >> 4) & 0xF) || nibble(v4, value & 0xF);
}

static void alps_v3_family(int family)
{
    int rushmore = family == FAM_ALPS_V3R, base = rushmore ? 0xC2C0 : 0x0000, r;
    int x, y, xmap, ymap;

    start(family, FAM_OPT_DUALPOINT, 0);
    alps_open(rushmore ? 0x310 : 0x300);
    check(!cmd_mode(0), "enter command mode", Name);
    r = read_reg(0, base + 0x08);
    check(r >= 0 && (r & 0x80), "trackstick present bit", Name);
    check(!CMD(0xEA), "exit command mode", Name);
    check(!cmd_mode(0), "enter command mode again", Name);
    if (rushmore) {
        check(read_reg(0, 0xC2D9) >= 0, "read C2D9", Name);
        check(!set_addr(0, 0xC2CB) && !write_val(0, 0x00), "write C2CB", Name);
        r = read_reg(0, 0xC2C4);
        check(r >= 0 && !write_val(0, r | 0x02), "absolute bit C2C4", Name);
    } else {
        r = read_reg(0, 0x0004);
        check(r >= 0 && !write_val(0, r | 0x06), "absolute bits 0004", Name);
        r = read_reg(0, 0x0006);
        check(r >= 0 && !write_val(0, r | 0x01), "register 0006", Name);
        check(read_reg(0, 0x0006) == 0x01, "register read back", Name);
    }
    check(!CMD(0xEA), "exit command mode", Name);
    check(fam_native(&T.dev), "native after the register write", Name);
    ARG(0xF3, 0x64);
    CMD(0xF4);
    touch(1, 300, 600, 50, 1);
    check(NPkt == 6, "one position packet", Name);
    x = ((Pkt[1] & 0x7F) << 4) | ((Pkt[4] & 0x30) >> 2) | ((Pkt[0] & 0x30) >> 4);
    y = ((Pkt[2] & 0x7F) << 4) | (Pkt[4] & 0x0F);
    check((Pkt[0] & 0x8F) == 0x8F && !(Pkt[0] & 0x40), "v3 first byte", Name);
    check(!(Pkt[1] & 0x80) && !(Pkt[2] & 0x80) && !(Pkt[3] & 0x80) && !(Pkt[4] & 0x80) &&
          !(Pkt[5] & 0x80), "v3 bit 7 clear", Name);
    check(x == expect_x(300) && y == expect_y(600), "v3 position", Name);
    check((Pkt[5] & 0x7F) == 50 && (Pkt[3] & 1), "v3 pressure and left", Name);
    touch2(200, 300, 800, 700, 0);
    check(NPkt == 12 && (Pkt[4] & 0x40), "v3 position then bitmap", Name);
    if (rushmore) {
        check((Pkt[11] & 0x40) && !(Pkt[6] & 0x40), "rushmore bitmap marker", Name);
        xmap = ((Pkt[11] & 0x10) << 11) | ((Pkt[10] & 0x7E) << 8) | ((Pkt[7] & 0x7F) << 2) |
               ((Pkt[6] & 0x30) >> 4);
        ymap = ((Pkt[11] & 0x20) << 6) | ((Pkt[9] & 0x70) << 4) | ((Pkt[8] & 0x7F) << 1) |
               (Pkt[10] & 1);
    } else {
        check(Pkt[6] & 0x40, "pinnacle bitmap marker", Name);
        xmap = ((Pkt[10] & 0x7E) << 8) | ((Pkt[7] & 0x7F) << 2) | ((Pkt[6] & 0x30) >> 4);
        ymap = ((Pkt[9] & 0x70) << 4) | ((Pkt[8] & 0x7F) << 1) | (Pkt[10] & 1);
    }
    check(runs((unsigned long)xmap) == 2 && runs((unsigned long)ymap) == 2, "v3 two fingers", Name);
    check(Pkt[11] != 0x3F, "bitmap is not a stick packet", Name);
    check(fam_stick(&T.dev, 2, -3, 0), "stick packet accepted", Name);
    drain();
    check(NPkt == 6 && Pkt[5] == 0x3F && (Pkt[0] & 0x40), "v3 stick packet", Name);
    x = (signed char)(((Pkt[0] & 0x20) << 2) | (Pkt[1] & 0x7F));
    y = (signed char)(((Pkt[0] & 0x10) << 3) | (Pkt[2] & 0x7F));
    check(x / 8 == 2 && -(y / 8) == 3, "v3 stick motion", Name);
    touch(0, 0, 0, 0, 0);
    check(NPkt == 6 && !Pkt[5], "v3 lift packet", Name);
}

static void alps_v4_family(void)
{
    int r, k, xmap, ymap;
    unsigned char md[6], p[1];

    start(FAM_ALPS_V4, 0, 0);
    alps_open(0x400);
    check(!cmd_mode(1), "enter command mode", Name);
    r = read_reg(1, 0x0004);
    check(r >= 0 && !write_val(1, r | 0x02), "absolute bit 0004", Name);
    check(!set_addr(1, 0x0007) && !write_val(1, 0x8C), "write 0007", Name);
    check(read_reg(1, 0x0007) == 0x8C, "read 0007", Name);
    CMD(0xEA);
    check(fam_native(&T.dev), "native before the 8-byte switch", Name);
    ARG(0xF3, 0x64);
    CMD(0xF4);
    touch(1, 500, 500, 60, 0);
    check(NPkt == 9 && !(Pkt[8] & 0x80), "v4 9-byte packet without the 8-byte switch", Name);
    touch(0, 0, 0, 0, 0);
    CMD(0xF5);
    ARG(0xF3, 0xC8); ARG(0xF3, 0x64); ARG(0xF3, 0x50);
    ps2_command(p, 0xF2, -1, 1);
    ARG(0xF3, 0x64);
    CMD(0xF4);
    check(fam_native(&T.dev), "native", Name);
    memset(md, 0, sizeof(md));
    for (k = 0; k < 3; k++) {
        touch2(200, 300, 800, 700, 0);
        check(NPkt == 8, "v4 8-byte packet", Name);
        check(((Pkt[6] & 0x40) != 0) == (k == 0), "v4 bitmap sync", Name);
        md[2 * k] = Pkt[6];
        md[2 * k + 1] = Pkt[7];
    }
    r = ((Pkt[1] & 0x7F) << 4) | ((Pkt[3] & 0x30) >> 2) | ((Pkt[0] & 0x30) >> 4);
    check(r == expect_x(200), "v4 position", Name);
    xmap = ((md[2] & 0x1F) << 10) | ((md[3] & 0x60) << 3) | ((md[0] & 0x3F) << 2) |
           ((md[1] & 0x60) >> 5);
    ymap = ((md[5] & 0x01) << 10) | ((md[3] & 0x1F) << 5) | (md[1] & 0x1F);
    check(runs((unsigned long)xmap) == 2 && runs((unsigned long)ymap) == 2, "v4 two fingers", Name);
}

static void alps_v5_family(void)
{
    unsigned char p[3];
    int x, y, xbits, ybits;
    unsigned long palm;

    start(FAM_ALPS_V5, 0, 0);
    alps_open(0x500);
    check(!cmd_mode(0), "enter command mode", Name);
    check(!CMD(0xEC) && !CMD(0xF0) && !CMD(0xF0) && !ARG(0xF3, 0x0A) && !ARG(0xF3, 0x0A) &&
          !GETINFO(p), "dolphin device area", Name);
    xbits = 8 + (p[2] & 0x0F);
    ybits = 1 + ((p[2] >> 4) & 0x0F);
    check((xbits - 1) * 64 == 1152 && (ybits - 1) * 64 == 512, "dolphin range", Name);
    CMD(0xEA);
    CMD(0xEA); ARG(0xF3, 0x64); ARG(0xF3, 0x28);
    check(fam_native(&T.dev), "native", Name);
    CMD(0xF4);
    touch(1, 250, 750, 40, 0);
    check(NPkt == 6 && (Pkt[0] & 0xD8) == 0xC8, "v5 first byte", Name);
    x = (Pkt[1] & 0x7F) | ((Pkt[4] & 0x0F) << 7);
    y = (Pkt[2] & 0x7F) | ((Pkt[4] & 0xF0) << 3);
    check(x == expect_x(250) && y == expect_y(750) && (Pkt[5] & 0x7F) == 40, "v5 position", Name);
    touch2(200, 300, 800, 700, 0);
    check(NPkt == 12 && (Pkt[0] & 0x02) && (Pkt[6] & 0x20), "v5 position then bitmap", Name);
    palm = (Pkt[7] & 0x7F) | ((unsigned long)(Pkt[8] & 0x7F) << 7) |
           ((unsigned long)(Pkt[10] & 0x7F) << 14) | ((unsigned long)(Pkt[11] & 0x7F) << 21) |
           ((unsigned long)(Pkt[9] & 0x07) << 28);
    check(runs(palm & ((1UL << ybits) - 1)) == 2 &&
          runs((palm >> ybits) & ((1UL << xbits) - 1)) == 2, "v5 two fingers", Name);
}

static void alps_v1_v6_family(int family)
{
    int x, y;

    start(family, family == FAM_ALPS_V6 ? FAM_OPT_DUALPOINT : 0, 0);
    alps_open(family == FAM_ALPS_V1 ? 0x100 : 0x600);
    if (family == FAM_ALPS_V1) {
        unsigned char p[3];

        /* alps_tap_mode and alps_absolute_mode_v1_v2 */
        GETINFO(p); CMD(0xF5); CMD(0xF5); ARG(0xF3, 0x0A);
        alps_rpt(0, 0xF5, p);
        CMD(0xF5); CMD(0xF5); CMD(0xF5); CMD(0xF5); CMD(0xF4);
        CMD(0xF0);
        CMD(0xEA);
    } else {
        unsigned char p[3];
        int i, w[3];

        CMD(0xE7); CMD(0xE7); CMD(0xE7); CMD(0xF5);
        CMD(0xE6); CMD(0xE6); CMD(0xE6); ARG(0xF3, 0xC8); ARG(0xF3, 0x14);
        CMD(0xE6); CMD(0xE6); CMD(0xE6); CMD(0xF5);
        /* alps_monitor_mode and alps_monitor_mode_write_reg(0, 0x181) */
        CMD(0xEC); GETINFO(p); CMD(0xF5); CMD(0xF5); CMD(0xE7); CMD(0xE6); CMD(0xE7);
        GETINFO(p);
        CMD(0xF4);
        w[0] = 0x0A0; w[1] = 0x000; w[2] = 0x181;
        for (i = 0; i < 9; i++) {
            static const int tab[16][2] = {
                { 0xF4, -1 }, { 0xF3, 0x0A }, { 0xF3, 0x14 }, { 0xF3, 0x28 },
                { 0xF3, 0x3C }, { 0xF3, 0x50 }, { 0xF3, 0x64 }, { 0xF3, 0xC8 },
                { 0xF2, -2 }, { 0xE9, -3 }, { 0xE8, 0 }, { 0xE8, 1 }, { 0xE8, 2 },
                { 0xE8, 3 }, { 0xE7, -1 }, { 0xE6, -1 }
            };
            int n = (w[i / 3] >> (4 * (i % 3))) & 0xF;

            if (tab[n][1] == -2) {
                ps2_command(p, tab[n][0], -1, 1);
            } else if (tab[n][1] == -3) {
                GETINFO(p);
            } else {
                ps2_command(NULL, tab[n][0], tab[n][1], 0);
            }
        }
        CMD(0xF5);
        CMD(0xEC);
        check(fam_reg(&T.dev, 0x8000) == 0x181, "monitor register 000", Name);
    }
    check(fam_native(&T.dev), "native", Name);
    CMD(0xF4);
    touch(1, 400, 300, 70, 2);
    if (family == FAM_ALPS_V1) {
        check(NPkt == 6 && (Pkt[0] & 0xF8) == 0x88, "v1 first byte", Name);
        x = Pkt[1] | ((Pkt[0] & 0x07) << 7);
        y = Pkt[4] | ((Pkt[3] & 0x07) << 7);
        check(x == expect_x(400) && y == expect_y(300) && Pkt[5] == 70, "v1 position", Name);
        check((Pkt[2] & 0x08) && (Pkt[2] & 0x02) && !(Pkt[2] & 0x10), "v1 right and finger", Name);
    } else {
        check(NPkt == 6 && Pkt[0] == 0xFF && Pkt[5] != 0x7F, "v6 touch packet", Name);
        x = Pkt[1] | ((Pkt[3] & 0x78) << 4);
        y = Pkt[2] | ((Pkt[4] & 0x78) << 4);
        check(x == expect_x(400) && y == expect_y(300) && Pkt[5] == 70, "v6 position", Name);
        check((Pkt[3] & 3) == 2, "v6 right", Name);
        check(fam_stick(&T.dev, 5, 6, 0), "stick accepted", Name);
        drain();
        x = Pkt[1] | ((Pkt[3] & 0x20) << 2);
        y = Pkt[2] | ((Pkt[3] & 0x40) << 1);
        check(NPkt == 6 && Pkt[5] == 0x7F && (signed char)x / 4 == 5 && -((signed char)y / 4) == -6,
              "v6 stick packet", Name);
    }
}

static void alps_v7_family(unsigned opts)
{
    int r, x0, y0, x1, y1;

    start(FAM_ALPS_V7, opts, 0);
    alps_open(0x700);
    check(!cmd_mode(0), "enter command mode", Name);
    check(read_reg(0, 0xC2D9) >= 0, "read C2D9", Name);
    check(read_reg(0, 0xC397) >= 0 && read_reg(0, 0xC398) >= 0, "resolution registers", Name);
    check(!set_addr(0, 0xC2C9) && !write_val(0, 0x64), "write C2C9", Name);
    r = read_reg(0, 0xC2C4);
    check(r >= 0 && !write_val(0, r | 0x02), "absolute bit", Name);
    CMD(0xEA);
    CMD(0xF4);
    check(fam_native(&T.dev), "native", Name);
    touch2(100, 200, 900, 800, 1);
    check(NPkt == 6 && (Pkt[0] & 0x48) == 0x48 && (Pkt[2] & 0x40) && (Pkt[3] & 0x48) == 0x48 &&
          !(Pkt[5] & 0x40), "v7 validity bits", Name);
    check((Pkt[4] & 0x40) != 0, "v7 two-finger id", Name);
    x0 = ((Pkt[2] & 0x80) << 4) | ((Pkt[2] & 0x3F) << 5) | ((Pkt[3] & 0x30) >> 1) | (Pkt[3] & 0x07);
    y0 = 0x7FF - ((Pkt[1] << 3) | (Pkt[0] & 0x07));
    x1 = (((Pkt[3] & 0x80) << 4) | ((Pkt[4] & 0x80) << 3) | ((Pkt[4] & 0x3F) << 4)) & ~0x0F;
    y1 = 0x7FF - (((Pkt[5] & 0x80) << 3) | ((Pkt[5] & 0x3F) << 4) | 0x0F);
    check(x0 == expect_x(100) && y0 == expect_y(200), "v7 first contact", Name);
    check((x1 & ~0xF) == (expect_x(900) & ~0xF) && y1 >= expect_y(800) - 16 &&
          y1 <= expect_y(800) + 16, "v7 second contact", Name);
    check((Pkt[0] & 0x80) != 0, "v7 left", Name);
    touch(0, 0, 0, 0, 0);
    x0 = ((Pkt[2] & 0x80) << 4) | ((Pkt[2] & 0x3F) << 5) | ((Pkt[3] & 0x30) >> 1) | (Pkt[3] & 0x07);
    y0 = 0x7FF - ((Pkt[1] << 3) | (Pkt[0] & 0x07));
    check(NPkt == 6 && !x0 && !y0, "v7 lift has no contact", Name);
}

static void alps_v8_family(unsigned opts)
{
    int ss5 = (opts & FAM_OPT_SS5) != 0, pad = (opts & FAM_OPT_BUTTONPAD) != 0;
    unsigned char otp[2][3];
    int x, y, z, x1, nx, ny;

    start(FAM_ALPS_V8, opts, 0);
    alps_open(0x800);
    /* alps_get_otp_values_ss4_v2: index 1, then 0 */
    check(!CMD(0xF0) && !CMD(0xF0) && !GETINFO(otp[1]), "otp 1", Name);
    check(!CMD(0xEA) && !CMD(0xEA) && !GETINFO(otp[0]), "otp 0", Name);
    if (ss5) {
        nx = 16 + (otp[0][2] & 0x0F);
        ny = 5 + ((otp[0][2] >> 4) & 0x0F);
        check((nx - 1) * 128 == 3840 && (ny - 1) * 128 == 2048, "ss5 device area", Name);
        check(((otp[1][0] >> 1) & 1) == pad, "ss5 button pad bit", Name);
        check(((otp[0][0] >> 4) & 1) == ((opts & FAM_OPT_DUALPOINT) != 0), "ss5 dual bit", Name);
    } else {
        nx = 7 + (otp[1][0] & 0x0F);
        ny = 7 + ((otp[1][0] >> 4) & 0x0F);
        check((nx - 1) * 256 == 5120 && (ny - 1) * 256 == 2816, "ss4 device area", Name);
        check(((otp[1][1] >> 3) & 1) == pad, "ss4 button pad bit", Name);
    }
    /* alps_hw_init_ss4_v2 */
    CMD(0xEA); CMD(0xEA); ARG(0xF3, 0x64); ARG(0xF3, 0x28);
    check(fam_native(&T.dev), "native", Name);
    CMD(0xEA);
    check(!cmd_mode(0) && !set_addr(0, 0x001D) && !write_val(0, 0x20), "write 001D", Name);
    CMD(0xEA);
    CMD(0xF4);
    touch(0, 0, 0, 0, 0);
    touch(1, 600, 400, 80, 0);
    check(NPkt == 6 && (Pkt[0] & 0x18) == 0x18 && (Pkt[3] & 0x08) && !(Pkt[5] & 0x10),
          "v8 validity bits", Name);
    check((Pkt[3] & 0x30) == 0x00, "v8 one-finger id", Name);
    x = (Pkt[0] & 7) | ((Pkt[1] << 3) & 0x78) | ((Pkt[1] << 2) & 0x380) | ((Pkt[2] << 5) & 0x1C00);
    y = (Pkt[2] & 0x0F) | ((Pkt[3] >> 2) & 0x30) | ((Pkt[4] << 6) & 0x3C0) | ((Pkt[4] << 5) & 0xC00);
    z = (Pkt[5] & 0x0F) | ((Pkt[5] >> 1) & 0x70) | (Pkt[4] & 0x80);
    check(x == expect_x(600) && y == expect_y(400) && ((z * 2) & 0x7F) == 80, "v8 one finger", Name);
    touch2(200, 300, 800, 700, 1);
    check(NPkt == 6 && (Pkt[3] & 0x30) == 0x10 && !(Pkt[2] & 0x10), "v8 two-finger id", Name);
    if (ss5) {
        x = ((Pkt[0] << 4) & 0x70) | ((Pkt[1] << 4) & 0xF80);
        x1 = ((Pkt[3] << 4) & 0x70) | ((Pkt[4] << 4) & 0xF80);
        if (pad) {
            x |= (Pkt[0] >> 4) & 0x08;
            x1 |= (Pkt[3] >> 4) & 0x08;
        }
    } else {
        x = ((Pkt[0] << 5) & 0xE0) | ((Pkt[1] << 5) & 0x1F00);
        x1 = ((Pkt[3] << 5) & 0xE0) | ((Pkt[4] << 5) & 0x1F00);
        if (pad) {
            x |= (Pkt[0] >> 3) & 0x10;
            x1 |= (Pkt[3] >> 3) & 0x10;
        }
    }
    y = ((Pkt[1] << 3) & 0x10) | ((Pkt[2] << 5) & 0x1E0) | ((Pkt[2] << 4) & 0xE00);
    if (pad) {
        y |= (Pkt[0] >> 3) & 0x08;
    }
    check(x == (expect_x(200) & (ss5 ? (pad ? ~7 : ~0xF) : (pad ? ~0xF : ~0x1F))) &&
          x1 == (expect_x(800) & (ss5 ? (pad ? ~7 : ~0xF) : (pad ? ~0xF : ~0x1F))) &&
          y == (expect_y(300) & (pad ? ~7 : ~0xF)), "v8 two fingers", Name);
    check(((Pkt[1] & 1) | ((Pkt[1] >> 1) & 2)) != 0, "v8 two-finger pressure flag", Name);
    check(((Pkt[0] >> 5) & 1) == 1, "v8 left button", Name);
    touch(0, 0, 0, 0, 0);
    check(NPkt == 6 && Pkt[0] == 0x18 && Pkt[1] == 0x10 && Pkt[3] == 0x08 && Pkt[4] == 0x10,
          "v8 idle packet", Name);
    if (ss5 && (opts & FAM_OPT_DUALPOINT)) {
        check(fam_stick(&T.dev, -4, 9, 0), "stick accepted", Name);
        drain();
        x = (signed char)(((Pkt[0] & 1) << 7) | (Pkt[1] & 0x7F));
        y = -(signed char)(((Pkt[3] & 1) << 7) | (Pkt[2] & 0x7F));
        check(NPkt == 6 && (Pkt[3] & 0x30) == 0x20 && x == -4 && y == -9, "v8 stick packet", Name);
    }
}

static void syn_old_family(void)
{
    unsigned char p[3];
    unsigned long id, cap, model;
    int x, y, z, i;

    start(FAM_SYN_OLD, 0, 0);
    check(synaptics_detect(p), "synaptics_detect", Name);
    reset();
    check(!sliced(0x00) && !GETINFO(p), "identify", Name);
    id = ((unsigned long)p[0] << 16) | (p[1] << 8) | p[2];
    check((id & 0xFF00) == 0x4700 && (id & 0x0F) < 4, "identity is a 3.x pad", Name);
    check(!sliced(0x03) && !GETINFO(p), "model", Name);
    model = ((unsigned long)p[0] << 16) | (p[1] << 8) | p[2];
    check(!(model & 0x80), "old absolute format (no NEWABS)", Name);
    check(!sliced(0x0A) && !GETINFO(p), "firmware id query answered", Name);
    check(!sliced(0x02) && !GETINFO(p), "capabilities", Name);
    cap = ((unsigned long)p[0] << 16) | (p[1] << 8) | p[2];
    check(((cap >> 8) & 0xFF) == 0x47, "submodel 47h", Name);
    /* synaptics_set_mode: absolute, high rate, no W mode */
    check(!sliced(0xC0) && !ARG(0xF3, 0x14), "mode byte", Name);
    check(fam_native(&T.dev) && fam_period_ms(&T.dev) == 12, "absolute at 80 packets/s", Name);
    CMD(0xF4);
    touch(1, 100, 900, 200, 3);
    check(NPkt == 6, "6-byte packet", Name);
    for (i = 0; i < 5; i++) {
        static const unsigned char mask[5] = { 0xC0, 0x60, 0x00, 0xC0, 0x60 };
        static const unsigned char rslt[5] = { 0xC0, 0x00, 0x00, 0x80, 0x00 };

        check((Pkt[i] & mask[i]) == rslt[i], "SYN_OLDABS validation", Name);
    }
    x = ((Pkt[1] & 0x1F) << 8) | Pkt[2];
    y = ((Pkt[4] & 0x1F) << 8) | Pkt[5];
    z = ((Pkt[0] & 0x30) << 2) | (Pkt[3] & 0x3F);
    check(x == expect_x(100) && 4448 + 1408 - y == expect_y(900) && z == 200, "old position", Name);
    check((Pkt[0] & 3) == 3, "old buttons", Name);
    sliced(0x00);
    ARG(0xF3, 0x14);
    check(!fam_native(&T.dev), "synaptics_reset: relative", Name);
}

static void elan_v1_family(unsigned long fw)
{
    unsigned char p[3];
    int x, y, f, old;

    start(FAM_ELAN_V1, 0, fw);
    old = T.dev.fw < 0x020000;
    check(elantech_detect(p), "elantech_detect", Name);
    check(((unsigned long)p[0] << 16 | p[1] << 8 | p[2]) < 0x020030, "hardware version 1", Name);
    check(!sliced(0x02) && !GETINFO(p), "capabilities", Name);
    /* elantech_set_absolute_mode, version 1, and the read back */
    sliced(0x11); sliced(0x10); sliced(0x16); CMD(0xE6);
    sliced(0x11); sliced(0x11); sliced(0x8F); CMD(0xE6);
    sliced(0x10); sliced(0x10);
    check(!GETINFO(p) && (p[0] & 0x04), "register 10 absolute bit", Name);
    check(fam_native(&T.dev), "native", Name);
    CMD(0xF4);
    touch(2, 700, 200, 0, 1);
    check(NPkt == 4 && (Pkt[0] & 0x08), "4-byte packet", Name);
    if (old) {
        check(((Pkt[0] >> 5) & 1) == even_bits(Pkt[1]) && ((Pkt[0] >> 4) & 1) == even_bits(Pkt[2]),
              "v1 parity (firmware 1.x)", Name);
        f = ((Pkt[1] & 0x80) >> 7) + ((Pkt[1] & 0x30) >> 4);
    } else {
        check(((Pkt[0] >> 4) & 1) == even_bits(Pkt[1]) && ((Pkt[0] >> 5) & 1) == even_bits(Pkt[2]),
              "v1 parity (firmware 2.x)", Name);
        f = (Pkt[0] & 0xC0) >> 6;
    }
    check(((Pkt[0] >> 2) & 1) == even_bits(Pkt[3]), "v1 parity p3", Name);
    x = ((Pkt[1] & 0x0C) << 6) | Pkt[2];
    y = 352 - (((Pkt[1] & 0x03) << 8) | Pkt[3]);
    check(f == 2 && x == expect_x(700) && y == expect_y(200), "v1 contact", Name);
    check((Pkt[0] & 1), "v1 left", Name);
}

static void focaltech_family(void)
{
    unsigned char p[3];
    int x, y;

    start(FAM_FOCALTECH, 0, 0);
    /* focaltech_init: reset, focaltech_read_size, focaltech_switch_protocol */
    CMD(0xF6);
    reset();
    check(!CMD(0xE6) && !ARG(0xE8, 0) && !ARG(0xE8, 0) && !ARG(0xE8, 0) && !ARG(0xE8, 2) &&
          !GETINFO(p), "read register 2", Name);
    check(p[1] * 128 == 3072 && p[2] * 128 == 1664, "pad size", Name);
    check(!ARG(0xF8, 0) && !ARG(0xF8, 0) && !ARG(0xF8, 0) && !ARG(0xF8, 1) && !CMD(0xE6) &&
          !CMD(0xF4), "switch protocol", Name);
    check(fam_native(&T.dev), "native", Name);
    touch2(250, 250, 750, 750, 1);
    check(NPkt == 18 && (Pkt[0] & 0x0F) == 3 && Pkt[1] == 0x03, "touch then two abs packets", Name);
    check((Pkt[6] & 0x0F) == 6 && (Pkt[6] & 0x10) && (Pkt[7] >> 4) == 1 && (Pkt[13] >> 4) == 2,
          "abs packets per finger", Name);
    x = ((Pkt[13] & 0x0F) << 8) | Pkt[14];
    y = 1664 - ((Pkt[15] << 8) | Pkt[16]);
    check(x == expect_x(750) && y == expect_y(750), "second finger position", Name);
    check(ps2_command(NULL, 0xF8, -1, 0) == 0, "F8 accepted", Name);
    famdev_write(&T, 0);
    famdev_drop(&T);
    start(FAM_PLAIN, 0, 0);
    check(ps2_command(NULL, 0xF8, -1, 0) == -1, "plain mouse refuses F8", Name);
}

static void cypress_family(void)
{
    unsigned char p[8];
    int x, y;

    start(FAM_CYPRESS, 0, 0);
    check(!cypress_cmd(0x00, p, 3) && p[0] == 0x33 && p[1] == 0xCC, "read cypress id", Name);
    check((p[2] & 0x80) && (p[2] & 0x7F) < 11, "metrics supported", Name);
    check(!cypress_cmd(0x01, p, 8), "tp metrics", Name);
    check(((p[1] << 8) | p[0]) == 1600 && ((p[3] << 8) | p[2]) == 900 && p[5] == 255,
          "metrics values", Name);
    check(!cypress_cmd(0x11, p, 3), "absolute with pressure", Name);
    check((~p[0] & 0x88) == 0x88 && !(p[0] & 0x40) && p[1] <= 3 && p[2] == 100,
          "cypress_verify_cmd_state", Name);
    CMD(0xF4);
    touch(1, 500, 500, 90, 0);
    check(NPkt == 5 && (Pkt[0] >> 6) == 1 && !(Pkt[0] & 0x08), "one contact 5 bytes", Name);
    x = ((Pkt[1] & 0x70) << 4) | Pkt[2];
    y = ((Pkt[1] & 0x07) << 8) | Pkt[3];
    check(x == expect_x(500) && y == expect_y(500) && Pkt[4] == 90, "cypress contact", Name);
    touch2(100, 100, 900, 800, 2);
    check(NPkt == 8 && (Pkt[0] >> 6) == 2 && (Pkt[0] & 2), "two contacts 8 bytes", Name);
    x = ((Pkt[5] & 0xF0) << 4) | Pkt[6];
    y = ((Pkt[5] & 0x0F) << 8) | Pkt[7];
    check(x == expect_x(900) && y == expect_y(800), "second contact", Name);
    touch(0, 0, 0, 0, 0);
    check(NPkt == 1 && (Pkt[0] & 0xFC) == 0, "finger leave byte", Name);
}

static void sentelic_family(void)
{
    unsigned char p[1];
    int v = 0, x, y;

    start(FAM_SENTELIC, 0, 0);
    check(sendbyte(0xF3) == 0xFA && sendbyte(0x66) == 0xFE && sendbyte(0x88) == 0xFC,
          "register access replies FE then FC", Name);
    CMD(0xF5);
    check(fsp_detect(), "fsp_detect", Name);
    check(!fsp_reg_read(0x01, &v) && v == 0xE0, "version register", Name);
    ARG(0xF3, 200); ARG(0xF3, 200); ARG(0xF3, 80);
    check(!ps2_command(p, 0xF2, -1, 1) && p[0] == 0x04, "4-byte packet format", Name);
    fsp_reg_write(0x90, 0x1D);
    check(!fsp_reg_read(0x90, &v) && v == 0x1D, "SWC1 read back", Name);
    fsp_reg_write(0x0A, 0x64);
    check(fam_reg(&T.dev, 0x0A) == 0x64, "swapped register write", Name);
    check(!fsp_reg_read(0x0A, &v) && v == 0x64, "swapped address read", Name);
    fsp_reg_write(0xF2, 0xE9);
    check(fam_reg(&T.dev, 0xF2) == 0xE9 && !fsp_reg_read(0xF2, &v) && v == 0xE9,
          "inverted register access", Name);
    check(fam_native(&T.dev), "absolute coordinates on", Name);
    CMD(0xF4);
    touch(1, 300, 700, 0, 1);
    check(NPkt == 4 && (Pkt[0] >> 6) == 1 && (Pkt[0] & 0x08) && (Pkt[0] & 0x10), "abs packet", Name);
    x = (Pkt[1] << 2) | ((Pkt[3] >> 2) & 3);
    y = (Pkt[2] << 2) | (Pkt[3] & 3);
    check(x == expect_x(300) && y == expect_y(700), "fsp position", Name);
    touch2(200, 200, 800, 800, 0);
    check(NPkt == 8 && (Pkt[0] & 0x20) && !(Pkt[0] & 0x04) && (Pkt[4] & 0x24) == 0x24,
          "two-finger MFMC packets", Name);
    touch(0, 0, 0, 0, 0);
    check(NPkt == 4 && Pkt[0] == 0x48 && !Pkt[1] && !Pkt[2], "finger up packet", Name);
    start(FAM_PLAIN, 0, 0);
    check(sendbyte(0xF3) == 0xFA && sendbyte(0x66) == 0xFE && sendbyte(0x88) == 0xFC,
          "plain mouse refuses the same bytes", Name);
}

static void lifebook_family(int six)
{
    int x, y;

    start(FAM_LIFEBOOK, six ? FAM_OPT_LIFEBOOK6 : 0, 0);
    reset();
    check(ARG(0xE8, six ? 0x08 : 0x07) == -1, "lifebook_absolute_mode fails as Linux says", Name);
    famdev_write(&T, six ? 0x08 : 0x07);  /* libps2 retry: FC */
    famdev_drop(&T);
    check(fam_native(&T.dev), "absolute", Name);
    CMD(0xF4);
    touch(1, 450, 550, 0, 1);
    if (!six) {
        check(NPkt == 3 && !(Pkt[0] & 0x08) && (Pkt[0] & 0x04), "3-byte absolute", Name);
        x = Pkt[1] | ((Pkt[0] & 0x30) << 4);
        y = 1024 - (Pkt[2] | ((Pkt[0] & 0xC0) << 2));
    } else {
        check(NPkt == 6 && (Pkt[0] & 0xF8) == 0x00 && ((Pkt[2] & 0x30) << 2) == (Pkt[2] & 0xC0) &&
              (Pkt[3] & 0xF8) == 0xC0 && (Pkt[4] & 0xC0) == (Pkt[2] & 0xC0) &&
              ((Pkt[5] & 0x30) << 2) == (Pkt[5] & 0xC0) && (Pkt[5] & 0xC0) == (Pkt[1] & 0xC0),
              "6-byte validation", Name);
        x = ((Pkt[1] & 0x3F) << 6) | (Pkt[2] & 0x3F);
        y = 4096 - (((Pkt[4] & 0x3F) << 6) | (Pkt[5] & 0x3F));
    }
    check(x == expect_x(450) && y == expect_y(550) && (Pkt[0] & 1), "lifebook position", Name);
    check(fam_move(&T.dev, 4, -2, 0), "touch pad motion", Name);
    drain();
    check(NPkt == 3 && (Pkt[0] & 0x08) && Pkt[1] == 4 && Pkt[2] == 0xFE, "relative packet", Name);
}

static void byd_family(void)
{
    static const int seq[][2] = {
        { 0xE2, 0x00 }, { 0xE0, 0x02 }, { 0xD3, 0x01 }, { 0xD0, 0x04 }, { 0xD4, 0x02 },
        { 0xD7, 0x04 }, { 0xD8, 0x04 }, { 0xDB, 0x01 }, { 0xDE, 0x00 }, { 0xE3, 0x02 },
        { 0xD2, 0x04 }, { 0xE5, 0x04 }, { 0xDC, 0x00 }, { 0xDD, 0x00 }, { 0xDF, 0x00 },
        { 0xE1, 0x00 }, { 0xD1, 0x02 }, { 0xE0, 0x00 }, { 0xE2, 0x01 }
    };
    unsigned char p[4];
    unsigned i;
    int ok = 1;

    start(FAM_BYD, 0, 0);
    check(byd_detect(), "byd_detect", Name);
    reset();
    /* byd_reset_touchpad */
    ARG(0xF3, 0xC8); ARG(0xF3, 0x64); ARG(0xF3, 0x50);
    check(!ps2_command(p, 0xF2, -1, 1) && p[0] == 3, "IntelliMouse ID", Name);
    CMD(0xF4);
    for (i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        ok &= !ARG(seq[i][0], seq[i][1]);
        if (i == 1) {
            ok &= !ps2_command(p, 0xE0, 0x01, 4);
        }
    }
    check(ok, "BYD set-up commands accepted", Name);
    check(fam_native(&T.dev), "absolute mode", Name);
    touch(1, 500, 250, 0, 0);
    check(NPkt == 4 && Pkt[3] == 0xF8 && (Pkt[0] & 0x08), "absolute packet", Name);
    check(Pkt[1] * 44 == (expect_x(500) / 44) * 44 && (255 - Pkt[2]) * 26 == (expect_y(250) / 26) * 26,
          "absolute position", Name);
    touch(1, 520, 230, 0, 0);
    check(NPkt == 4 && Pkt[3] == 0x00 && Pkt[1] > 0 && Pkt[1] < 0x80 && Pkt[2] > 0 &&
          Pkt[2] < 0x80, "relative packet follows", Name);
    check(fam_gesture(&T.dev, 0xCA), "gesture packet", Name);
    drain();
    check(NPkt == 4 && Pkt[3] == 0xCA, "region scroll up code", Name);
    start(FAM_BYD, 0, 0);
    check(ps2_command(p, 0xE1, -1, 2) == -1, "E1 outside the BYD set-up is refused", Name);
}

static void ps2_layer(void)
{
    unsigned char p[3];

    start(FAM_PLAIN, 0, 0);
    check(ps2_command(NULL, 0xE8, 4, 0) == -1, "E8 4 refused", Name);
    check(sendbyte(4) == 0xFC, "second bad resolution gives FC", Name);
    check(!GETINFO(p) && p[1] == 2 && p[2] == 100, "resolution kept", Name);
    check(sendbyte(0xFE) == 0x00 && famdev_byte(&T) == 2 && famdev_byte(&T) == 100,
          "host resend repeats the payload", Name);
    CMD(0xEE);
    check(sendbyte(0x55) == 0x55, "wrap mode echoes", Name);
    CMD(0xEC);
    CMD(0xF0);
    touch(1, 100, 100, 60, 0);
    check(NPkt == 0, "remote mode does not stream", Name);
    check(!ps2_command(p, 0xEB, -1, 3), "read data in remote mode", Name);
    check(sendbyte(0xD9) == 0xFE, "unknown command gets resend", Name);
    {
        PS2PAD_IO io;

        start(FAM_PLAIN, 0, 0);
        famdev_io(&T, &io);
        check(io.Send(io.Ctx, 0xF2) == 1 && io.Read(io.Ctx, 50) == 0 && io.Read(io.Ctx, 50) == -1,
              "famdev Send consumes the ACK", Name);
        check(io.Send(io.Ctx, 0xD9) == 0 && T.refused == 1 && io.Read(io.Ctx, 50) == -1,
              "famdev Send consumes a refusal", Name);
        check(famdev_sent_at(&T, 0xF2, 0) == 1 && famdev_sent_at(&T, 0xD9, 0) == 2 &&
              famdev_sent_at(&T, 0xD9, 1) == -1, "famdev host byte log", Name);
    }
}

/* ---- the fault switch ---- */

/* the pad identified as Linux and this repository's drivers do it, up to the
   first byte of its set-up */
static int up_to_setup(int family)
{
    unsigned char p[3];

    switch (family) {
    case FAM_SYN_OLD:
        return synaptics_detect(p) && !reset() && synaptics_detect(p);
    case FAM_CYPRESS:
        /* the Synaptics identify is the Cypress ID command too */
        return !synaptics_detect(p) && cypress_detect() && !reset() && cypress_detect();
    case FAM_ELAN_V1:
        return elantech_detect(p);
    case FAM_SENTELIC:
        return fsp_detect();
    case FAM_FOCALTECH:
        CMD(0xF6);
        return !reset() && !CMD(0xE6) && !ARG(0xE8, 0) && !ARG(0xE8, 0) && !ARG(0xE8, 0) && !ARG(0xE8, 2) &&
               !GETINFO(p) && p[1] == 24;
    case FAM_BYD:
        return byd_detect() && !reset();
    default:
        /* the drivers ask an ALPS pad for a TrackPoint in between */
        return alps_identify(NULL, NULL) && !trackpoint_detect() && !reset() && alps_identify(NULL, NULL);
    }
}

static int plain_mouse(void)
{
    if (reset() || fam_native(&T.dev) || !intellimouse_detect() || CMD(0xF4)) {
        return 0;
    }
    touch(1, 500, 500, 60, 0);
    touch(1, 520, 490, 60, 0);
    return NPkt == 4 && (Pkt[0] & 0x08) && Pkt[1] == 20 && Pkt[2] == 10;
}

static void fault_switch(int family)
{
    static const int foc[] = { 0xF8, 0, 0xF8, 0, 0xF8, 0, 0xF8, 1, 0xE6 };
    int silent, at, i, ok;

    start(family, 0, 0);
    if (family == FAM_PLAIN || family == FAM_LIFEBOOK) {
        check(!fam_fail(&T.dev, 1, 0) && !T.dev.fail_at, "fault switch not for this pad", Name);
        return;
    }
    ok = up_to_setup(family);
    for (i = 0; i < 40; i++) {
        ok &= sendbyte(0xE6) == 0xFA;
    }
    check(ok && !T.dev.failures, "fault switch off by default", Name);
    for (silent = 0; silent < 2; silent++) {
        int no = silent ? -1 : 0xFE;

        for (at = 1; at < 12; at += 5) {
            start(family, 0, 0);
            check(fam_fail(&T.dev, (unsigned)at, silent), "fault switch taken", Name);
            check(up_to_setup(family) && !T.dev.failures, "fault switch spares the identification", Name);
            for (i = 1, ok = 1; i < at; i++) {
                ok &= sendbyte(0xE6) == 0xFA;
            }
            check(ok && !T.dev.failures && sendbyte(0xE6) == no && T.dev.failures == 1,
                  "fault switch stops at its byte", Name);
            check(sendbyte(0xE6) == no && sendbyte(0xF4) == no && sendbyte(0xF6) == no && sendbyte(0xF2) == no &&
                  T.dev.failures == 1, "fault switch stops everything after it", Name);
            check(plain_mouse(), "plain mouse after the reset", Name);
        }
        /* an argument is a byte of its own, and a reset gets through behind it */
        start(family, 0, 0);
        fam_fail(&T.dev, 2, silent);
        check(up_to_setup(family) && sendbyte(0xF3) == 0xFA && sendbyte(100) == no && !T.dev.pending && plain_mouse(),
              "fault switch counts arguments", Name);
        /* the next round of the same driver meets it again */
        check(!reset() && up_to_setup(family) && sendbyte(0xE6) == 0xFA && sendbyte(0xE6) == no && T.dev.failures == 2,
              "fault switch works again after a reset", Name);
        for (at = 1; family == FAM_FOCALTECH && at <= 9; at++) {
            start(family, 0, 0);
            fam_fail(&T.dev, (unsigned)at, silent);
            ok = up_to_setup(family);
            for (i = 0; i < 9; i++) {
                ok &= sendbyte(foc[i]) == (i + 1 < at ? 0xFA : no);
            }
            check(ok && plain_mouse(), "native switch fails, the reset works", Name);
        }
    }
}

int main(void)
{
    int f;

    for (f = 0; f < FAM_COUNT; f++) {
        probe_matrix(f, 0);
    }
    for (f = 0; f < FAM_COUNT; f++) {
        fault_switch(f);
    }
    ps2_layer();
    alps_v1_v6_family(FAM_ALPS_V1);
    alps_v3_family(FAM_ALPS_V3);
    alps_v3_family(FAM_ALPS_V3R);
    alps_v4_family();
    alps_v5_family();
    alps_v1_v6_family(FAM_ALPS_V6);
    alps_v7_family(0);
    alps_v7_family(FAM_OPT_BUTTONPAD);
    alps_v8_family(0);
    alps_v8_family(FAM_OPT_BUTTONPAD);
    alps_v8_family(FAM_OPT_SS5);
    alps_v8_family(FAM_OPT_SS5 | FAM_OPT_BUTTONPAD | FAM_OPT_DUALPOINT);
    syn_old_family();
    elan_v1_family(0);
    elan_v1_family(0x010000);
    focaltech_family();
    cypress_family();
    sentelic_family();
    lifebook_family(0);
    lifebook_family(1);
    byd_family();
    printf("%d of %d fampad checks passed\n", Checks - Fails, Checks);
    return Fails != 0;
}
