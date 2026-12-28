/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tvtest.c - host tests of the vendor packet touch panel decoders (tvendor.c) and their start
 * programs (tvstart.c): synthetic packets built from each family's format (down, move, up,
 * corners, clamping), split packets for the multi-packet families, skipped diagnostic and
 * command packets, truncated, oversized and garbage reads, and the start steps against the
 * request values of the Linux init functions.
 */
#include <stdio.h>
#include <string.h>
#include "../tvendor.h"
#include "../tvstart.h"

static int passes, fails;

static void check(int ok, const char *name, int line)
{
    if (ok) {
        passes++;
        printf("PASS %s\n", name);
    } else {
        fails++;
        printf("FAIL %s (line %d)\n", name, line);
    }
}
#define CHECK(c, name) check((c) ? 1 : 0, name, __LINE__)

/* the expected scaling, written independently of tv_scale */
static unsigned norm(unsigned long v, unsigned long max)
{
    if (v >= max) return 65535u;
    return (unsigned)(v * 65535UL / max);
}

/* ---- encoders: one packet of a family for raw x, y, touch t, pressure p ---- */
static int enc(int fam, unsigned long x, unsigned long y, int t, unsigned p, tw_u8 *b)
{
    memset(b, 0, 16);
    switch (fam) {
    case TV_EGALAX:
        b[0] = (tw_u8)(0x80 | (t ? 1 : 0));
        b[1] = (tw_u8)((y >> 7) & 0x0F); b[2] = (tw_u8)(y & 0x7F);
        b[3] = (tw_u8)((x >> 7) & 0x0F); b[4] = (tw_u8)(x & 0x7F);
        return 5;
    case TV_ETOUCH:
        b[0] = (tw_u8)(0x80 | (t ? 1 : 0));
        b[1] = (tw_u8)((x >> 7) & 0x1F); b[2] = (tw_u8)(x & 0x7F);
        b[3] = (tw_u8)((y >> 7) & 0x1F); b[4] = (tw_u8)(y & 0x7F);
        return 5;
    case TV_PANJIT:
    case TV_TC45:
        b[0] = (tw_u8)(t ? 1 : 0);
        b[1] = (tw_u8)x; b[2] = (tw_u8)((x >> 8) & 0x0F);
        b[3] = (tw_u8)y; b[4] = (tw_u8)((y >> 8) & 0x0F);
        return fam == TV_PANJIT ? 8 : 5;
    case TV_MTOUCH:
        b[2] = (tw_u8)(t ? 0x40 : 0);
        b[3] = 0x11; b[4] = 0x22; b[5] = 0x33; b[6] = 0x44;      /* the hwcalib_xy bytes: not read */
        b[7] = (tw_u8)x; b[8] = (tw_u8)(x >> 8);
        b[9] = (tw_u8)y; b[10] = (tw_u8)(y >> 8);
        return 11;
    case TV_ITM:
        b[0] = (tw_u8)((x >> 7) & 0x1F); b[3] = (tw_u8)(x & 0x7F);
        b[1] = (tw_u8)((y >> 7) & 0x1F); b[4] = (tw_u8)(y & 0x7F);
        b[2] = (tw_u8)((p >> 7) & 1); b[5] = (tw_u8)(p & 0x7F);
        b[7] = (tw_u8)(t ? 0 : 0x20);
        return 8;
    case TV_ETURBO: {
        unsigned long rx = x << 3, ry = y << 3;                 /* resolution bits 3: shift 3 */
        b[0] = (tw_u8)(0x80 | (t ? 0x10 : 0) | 3);
        b[1] = (tw_u8)((ry >> 7) & 0x7F); b[2] = (tw_u8)(ry & 0x7F);
        b[3] = (tw_u8)((rx >> 7) & 0x7F); b[4] = (tw_u8)(rx & 0x7F);
        return 5;
    }
    case TV_GUNZE:
        b[0] = (tw_u8)(0x80 | (t ? 0x20 : 0) | ((x >> 7) & 0x1F));
        b[1] = (tw_u8)((y >> 7) & 0x1F);
        b[2] = (tw_u8)(x & 0x7F); b[3] = (tw_u8)(y & 0x7F);
        return 4;
    case TV_DMC:
        b[0] = (tw_u8)(t ? 1 : 0);
        b[1] = (tw_u8)x; b[2] = (tw_u8)((x >> 8) & 3);
        b[3] = (tw_u8)y; b[4] = (tw_u8)((y >> 8) & 3);
        return 5;
    case TV_IRTOUCH:
    case TV_IRTOUCH_HIRES:
        b[1] = (tw_u8)(t ? 1 : 0);
        b[2] = (tw_u8)x; b[3] = (tw_u8)(x >> 8);
        b[4] = (tw_u8)y; b[5] = (tw_u8)(y >> 8);
        return 8;
    case TV_IDEALTEK:
        b[0] = (tw_u8)(0x88 | (t ? 0x40 : 0));
        b[1] = (tw_u8)(x >> 5); b[2] = (tw_u8)((x & 0x1F) << 2);
        b[3] = (tw_u8)(y >> 5); b[4] = (tw_u8)((y & 0x1F) << 2);
        return 5;
    case TV_GTOUCH:
        b[0] = (tw_u8)(t ? 1 : 0);
        b[1] = (tw_u8)x; b[2] = (tw_u8)(x >> 8);
        b[3] = (tw_u8)y; b[4] = (tw_u8)(y >> 8);
        b[5] = (tw_u8)p;
        return 7;
    case TV_GOTOP:
        b[0] = (tw_u8)(t ? 1 : 0);
        b[1] = (tw_u8)((((x >> 7) & 7) << 3) | ((y >> 7) & 7));
        b[2] = (tw_u8)(x & 0x7F); b[3] = (tw_u8)(y & 0x7F);
        return 4;
    case TV_JASTEC:
        b[0] = (tw_u8)((t ? 0x40 : 0) | ((x >> 6) & 0x3F));
        b[1] = (tw_u8)((y >> 6) & 0x3F);
        b[2] = (tw_u8)(x & 0x3F); b[3] = (tw_u8)(y & 0x3F);
        return 4;
    case TV_E2I: {
        unsigned long w = 0xA000UL + (t ? p : 0);
        b[0] = (tw_u8)(w >> 8); b[1] = (tw_u8)w;
        b[2] = (tw_u8)(x >> 8); b[3] = (tw_u8)x;
        b[4] = (tw_u8)(y >> 8); b[5] = (tw_u8)y;
        return 6;
    }
    case TV_ZYTRONIC:
        b[0] = (tw_u8)(t ? 0xC0 : 0x80);
        b[1] = (tw_u8)(x & 0x7F); b[2] = (tw_u8)((x >> 7) & 7);
        b[3] = (tw_u8)(y & 0x7F); b[4] = (tw_u8)((y >> 7) & 7);
        return 5;
    case TV_ELO:
        b[2] = (tw_u8)x; b[3] = (tw_u8)(x >> 8);
        b[4] = (tw_u8)y; b[5] = (tw_u8)(y >> 8);
        b[6] = (tw_u8)(t ? (p ? p : 1) : 0);
        return 8;
    }
    return 0;
}

static struct tw_frame fr[64];
static struct tv_sample sm[64];

static int feed(struct tv_state *s, const tw_u8 *b, int n)
{
    memset(fr, 0xA5, sizeof(fr));
    memset(sm, 0xA5, sizeof(sm));
    return tv_input(s, b, (tw_u32)n, fr, sm, 64);
}

static int is_down(const struct tw_frame *f, unsigned x, unsigned y)
{
    return f->app == TW_APP_TOUCHSCREEN && f->n == 1 && f->c[0].id == 0 &&
           f->c[0].flags == (TW_CF_TIP | TW_CF_RANGE) && f->c[0].x == x && f->c[0].y == y;
}

static int is_up(const struct tw_frame *f)
{
    return f->app == TW_APP_TOUCHSCREEN && f->n == 0;
}

static const int all_coord[] = {
    TV_EGALAX, TV_ETOUCH, TV_PANJIT, TV_MTOUCH, TV_ITM, TV_ETURBO, TV_GUNZE, TV_DMC,
    TV_IRTOUCH, TV_IRTOUCH_HIRES, TV_IDEALTEK, TV_GTOUCH, TV_GOTOP, TV_JASTEC, TV_E2I,
    TV_ZYTRONIC, TV_TC45, TV_ELO
};

/* down, move, corners, up for every family with a fixed range */
static void test_families(void)
{
    char name[96];
    unsigned i;
    for (i = 0; i < sizeof(all_coord) / sizeof(all_coord[0]); i++) {
        const struct tv_family *f = tv_family_of(all_coord[i]);
        struct tv_state s;
        tw_u8 b[16];
        int n, l;
        unsigned long mx = f->xmax, my = f->ymax;
        unsigned long x1 = mx / 3, y1 = my / 5, x2 = mx / 2 + 7, y2 = my - 9;

        tv_reset(&s, f);
        l = enc(f->id, x1, y1, 1, 40, b);
        n = feed(&s, b, l);
        sprintf(name, "%s down", f->name);
        CHECK(n == 1 && is_down(&fr[0], norm(x1, mx), norm(y1, my)), name);
        CHECK(s.x == x1 && s.y == y1, name);
        sprintf(name, "%s down sample", f->name);
        CHECK(sm[0].x == x1 && sm[0].y == y1 &&
              sm[0].has_pressure == ((f->flags & TV_FF_PRESSURE) ? 1 : 0), name);

        l = enc(f->id, x2, y2, 1, 41, b);
        n = feed(&s, b, l);
        sprintf(name, "%s move", f->name);
        CHECK(n == 1 && is_down(&fr[0], norm(x2, mx), norm(y2, my)), name);

        /* corners: the raw extremes give 0 and 65535 */
        l = enc(f->id, 0, 0, 1, 42, b);
        n = feed(&s, b, l);
        sprintf(name, "%s corner 0", f->name);
        CHECK(n == 1 && is_down(&fr[0], 0, 0), name);
        l = enc(f->id, mx, my, 1, 43, b);
        n = feed(&s, b, l);
        sprintf(name, "%s corner max", f->name);
        CHECK(n == 1 && is_down(&fr[0], 65535u, 65535u), name);
        l = enc(f->id, 0, my, 1, 43, b);
        n = feed(&s, b, l);
        sprintf(name, "%s corner 0 max", f->name);
        CHECK(n == 1 && is_down(&fr[0], 0, 65535u), name);

        l = enc(f->id, x2, y2, 0, 0, b);
        n = feed(&s, b, l);
        sprintf(name, "%s up", f->name);
        CHECK(n == 1 && is_up(&fr[0]), name);

        /* a read shorter than the decoder needs is dropped */
        l = enc(f->id, x1, y1, 1, 40, b);
        tv_reset(&s, f);
        n = feed(&s, b, f->multi ? 0 : (int)f->need - 1);
        sprintf(name, "%s truncated read", f->name);
        CHECK(n == 0 && (f->multi || s.dropped == 1), name);
        if (f->multi) {
            /* a lone partial packet gives nothing until it is completed */
            n = feed(&s, b, 3);
            CHECK(n == 0 && s.buf_len == 3, name);
        }
    }
}

/* raw values past the family range are clamped to 65535 */
static void test_clamp(void)
{
    static const int fams[] = { TV_MTOUCH, TV_E2I, TV_IRTOUCH, TV_GTOUCH, TV_ELO };
    char name[96];
    unsigned i;
    struct tv_state s;
    tw_u8 b[16];
    int n, l;
    for (i = 0; i < sizeof(fams) / sizeof(fams[0]); i++) {
        const struct tv_family *f = tv_family_of(fams[i]);
        tv_reset(&s, f);
        l = enc(f->id, 0xFFFF, (unsigned long)f->ymax + 1, 1, 9, b);
        n = feed(&s, b, l);
        sprintf(name, "%s clamps past the range", f->name);
        CHECK(n == 1 && is_down(&fr[0], 65535u, 65535u), name);
    }
    /* IdealTEK: x = p1 << 5 | p2 >> 2 reaches 8223 for a 12-bit range */
    tv_reset(&s, tv_find("idealtek"));
    b[0] = 0xC8; b[1] = 0xFF; b[2] = 0xFF; b[3] = 0x10; b[4] = 0x00;
    n = feed(&s, b, 5);
    CHECK(n == 1 && fr[0].c[0].x == 65535u && fr[0].c[0].y == norm(0x200, 0xfff), "idealtek clamps past the range");
    CHECK(tv_scale(5, 10, 20) == 0 && tv_scale(25, 10, 20) == 65535u && tv_scale(15, 10, 20) == 32767u,
          "tv_scale offsets and clamps");
    CHECK(tv_scale(5, 10, 10) == 0 && tv_scale(70000UL, 0, 140000UL) == 32767u, "tv_scale empty and wide ranges");
}

/* family specifics */
static void test_specifics(void)
{
    struct tv_state s;
    tw_u8 b[64];
    int n, l;

    /* names */
    CHECK(tv_find("egalax") && tv_find("egalax")->id == TV_EGALAX && !tv_find("eGalax") && !tv_find("") &&
          !tv_find(NULL) && !tv_find("egalaxx") && tv_find("elo")->id == TV_ELO, "tv_find names");
    CHECK(tv_family_of(-1) == NULL && tv_family_of(TV_NFAMILIES) == NULL, "tv_family_of bounds");
    /* the Linux device infos */
    CHECK(tv_find("egalax")->rept_size == 16 && tv_find("etouch")->rept_size == 16 && tv_find("eturbo")->rept_size == 8 &&
          tv_find("idealtek")->rept_size == 8 && tv_find("mtouch")->rept_size == 11 && tv_find("mtouch")->xmax == 0x4000 &&
          tv_find("nexio")->rept_size == 1024 && tv_find("e2i")->xmax == 0x7fff && tv_find("irtouch-hires")->xmax == 0x7fff &&
          tv_find("gtouch")->rept_size == 7 && tv_find("dmc")->xmax == 0x3ff && tv_find("zytronic")->xmax == 0x3ff,
          "device infos as usbtouchscreen.c");
    CHECK(tv_find("egalax")->multi && tv_find("etouch")->multi && tv_find("eturbo")->multi && tv_find("idealtek")->multi &&
          !tv_find("panjit")->multi && !tv_find("nexio")->multi, "multi-packet families");
    CHECK((tv_find("itm")->flags & TV_FF_PRESSURE) && tv_find("itm")->pmax == 0xff && (tv_find("elo")->flags & TV_FF_PRESSURE) &&
          !(tv_find("gtouch")->flags & TV_FF_PRESSURE) && (tv_find("zytronic")->flags & TV_FF_IRQ_ALWAYS) &&
          (tv_find("nexio")->flags & TV_FF_BULK), "pressure, irq_always and bulk flags");

    /* eGalax: report 81h touching, 80h lifted; any other type skipped byte by byte */
    tv_reset(&s, tv_find("egalax"));
    l = enc(TV_EGALAX, 1000, 300, 1, 0, b);
    b[0] = 0x82;                                            /* 82h & FEh is 82h: not a report */
    n = feed(&s, b, l);
    CHECK(n == 0, "egalax other packet type skipped");

    /* eGalax: a diagnostic packet (0Ah, length, bytes) before a report is skipped */
    tv_reset(&s, tv_find("egalax"));
    b[0] = 0x0A; b[1] = 1; b[2] = 'A';
    { tw_u8 t[16]; enc(TV_EGALAX, 1000, 300, 1, 0, t); memcpy(b + 3, t, 5); }
    n = feed(&s, b, 8);
    CHECK(n == 1 && is_down(&fr[0], norm(1000, 0x7ff), norm(300, 0x7ff)), "egalax diagnostic packet skipped");
    /* a diagnostic packet whose bytes look like a report is not decoded */
    b[0] = 0x0A; b[1] = 5; b[2] = 0x81; b[3] = 1; b[4] = 2; b[5] = 3; b[6] = 4;
    n = feed(&s, b, 7);
    CHECK(n == 0 && s.buf_len == 0, "egalax diagnostic payload not decoded");

    /* EasyTouch: the second report type B0h */
    tv_reset(&s, tv_find("etouch"));
    enc(TV_ETOUCH, 2000, 100, 1, 0, b);
    b[0] = 0xB1;
    n = feed(&s, b, 5);
    CHECK(n == 1 && is_down(&fr[0], norm(2000, 0x7ff), norm(100, 0x7ff)), "etouch report type B0h");
    b[0] = 0x0A; b[1] = 2; b[2] = 0x80; b[3] = 0x80;
    n = feed(&s, b, 4);
    CHECK(n == 0, "etouch diagnostic packet skipped");

    /* 3M: the hwcalib bytes 3 to 6 are not read */
    tv_reset(&s, tv_find("mtouch"));
    enc(TV_MTOUCH, 0x1234, 0x0567, 1, 0, b);
    n = feed(&s, b, 11);
    CHECK(n == 1 && s.x == 0x1234 && s.y == 0x0567, "mtouch takes bytes 7 to 10, low byte first");

    /* ITM: the lift is reported once, then nothing until touched again; pressure kept */
    tv_reset(&s, tv_find("itm"));
    l = enc(TV_ITM, 100, 200, 1, 0xC5, b);
    n = feed(&s, b, l);
    CHECK(n == 1 && s.press == 0xC5, "itm pressure kept in the state");
    l = enc(TV_ITM, 0xfff, 0xfff, 0, 0, b);
    n = feed(&s, b, l);
    CHECK(n == 1 && is_up(&fr[0]) && s.x == 100 && s.y == 200, "itm lift once with the last position");
    n = feed(&s, b, l);
    CHECK(n == 0, "itm no reports while not touched");

    /* eTurboTouch: the resolution bits set the shift; 01h packets of 3 bytes are skipped */
    tv_reset(&s, tv_find("eturbo"));
    b[0] = 0x01; b[1] = 0x81; b[2] = 0x81;
    { tw_u8 t[16]; enc(TV_ETURBO, 1500, 700, 1, 0, t); memcpy(b + 3, t, 5); }
    n = feed(&s, b, 8);
    CHECK(n == 1 && is_down(&fr[0], norm(1500, 0x7ff), norm(700, 0x7ff)), "eturbo 01h packet skipped");
    b[0] = 0x80 | 0x10 | 0;                                 /* shift 6 */
    b[1] = 0x00; b[2] = 0x40; b[3] = 0x7F; b[4] = 0x7F;
    n = feed(&s, b, 5);
    CHECK(n == 1 && s.x == (((0x7FUL << 7) | 0x7F) >> 6) && s.y == (0x40UL >> 6), "eturbo resolution shift");

    /* Gunze: a byte with bit 7 after the first is not a packet */
    tv_reset(&s, tv_find("gunze"));
    enc(TV_GUNZE, 10, 10, 1, 0, b);
    b[2] |= 0x80;
    n = feed(&s, b, 4);
    CHECK(n == 0, "gunze bad sync rejected");

    /* IdealTEK: MT emulation mode 98h; ASCII packets (01h) take the rest of the read */
    tv_reset(&s, tv_find("idealtek"));
    b[0] = 0xD8; b[1] = (tw_u8)((0x345 & 0x1F) << 2); b[2] = (tw_u8)(0x345 >> 5);
    b[3] = (tw_u8)((0x123 & 0x1F) << 2); b[4] = (tw_u8)(0x123 >> 5);
    n = feed(&s, b, 5);
    CHECK(n == 1 && s.x == 0x345 && s.y == 0x123 && fr[0].n == 1, "idealtek MT emulation mode");
    b[0] = 0x01; b[1] = 'O'; b[2] = 'K'; b[3] = 0xC8; b[4] = 1; b[5] = 2; b[6] = 3; b[7] = 4;
    n = feed(&s, b, 8);
    CHECK(n == 0 && s.buf_len == 0, "idealtek ASCII packet takes the rest of the read");
    b[0] = 0xA0; b[1] = 1; b[2] = 2; b[3] = 3; b[4] = 4;     /* sync but neither mode */
    n = feed(&s, b, 5);
    CHECK(n == 0, "idealtek unknown mode skipped");

    /* Zytronic: command responses give nothing */
    tv_reset(&s, tv_find("zytronic"));
    b[0] = 0x3A; b[1] = 7; b[2] = 0; b[3] = 0; b[4] = 0;
    n = feed(&s, b, 5);
    CHECK(n == 0, "zytronic command response skipped");
    b[0] = 0x55;
    n = feed(&s, b, 5);
    CHECK(n == 0, "zytronic unknown packet skipped");

    /* e2i: pressure from the first word, touch when above A000h */
    tv_reset(&s, tv_find("e2i"));
    l = enc(TV_E2I, 0x100, 0x200, 1, 0x321, b);
    n = feed(&s, b, l);
    CHECK(n == 1 && s.press == 0x321 && s.touch == 1, "e2i pressure from the first word");
    b[0] = 0x90; b[1] = 0x00;
    n = feed(&s, b, l);
    CHECK(n == 1 && is_up(&fr[0]) && s.press == 0, "e2i below A000h is lifted");

    /* ELO and General Touch: pressure in the state */
    tv_reset(&s, tv_find("elo"));
    l = enc(TV_ELO, 0x800, 0x400, 1, 0x7E, b);
    n = feed(&s, b, l);
    CHECK(n == 1 && s.press == 0x7E, "elo pressure kept in the state");
    tv_reset(&s, tv_find("gtouch"));
    l = enc(TV_GTOUCH, 0x800, 0x400, 1, 0x3C, b);
    n = feed(&s, b, l);
    CHECK(n == 1 && s.press == 0x3C, "gtouch pressure byte kept in the state");

    /* oversized reads of a single-packet family: the first packet is decoded */
    tv_reset(&s, tv_find("panjit"));
    memset(b, 0x5A, sizeof(b));
    enc(TV_PANJIT, 0x0abc, 0x0def, 1, 0, b);
    n = feed(&s, b, 64);
    CHECK(n == 1 && s.x == 0x0abc && s.y == 0x0def, "panjit oversized read decodes the first packet");

    /* no output array: nothing written, the frame counted as lost */
    tv_reset(&s, tv_find("panjit"));
    n = tv_input(&s, b, 8, NULL, NULL, 4);
    CHECK(n == 0 && s.lost == 1, "no output array");
    n = tv_input(&s, b, 0, fr, sm, 4);
    CHECK(n == 0, "empty read");
    tv_reset(&s, tv_find("panjit"));
    enc(TV_PANJIT, 0x0123, 0x0456, 1, 0, b);
    n = tv_input(&s, b, 8, fr, NULL, 4);
    CHECK(n == 1 && is_down(&fr[0], norm(0x123, 0xfff), norm(0x456, 0xfff)), "no sample array");

    /* pressure in the sample: ITM and ELO report it, the lift keeps the last position */
    tv_reset(&s, tv_find("elo"));
    l = enc(TV_ELO, 0x800, 0x400, 1, 0x7E, b);
    n = feed(&s, b, l);
    CHECK(n == 1 && sm[0].press == 0x7E && sm[0].has_pressure == 1 && sm[0].x == 0x800, "elo sample pressure");
    tv_reset(&s, tv_find("itm"));
    l = enc(TV_ITM, 100, 200, 1, 0xC5, b);
    feed(&s, b, l);
    l = enc(TV_ITM, 0xfff, 0xfff, 0, 0x11, b);
    n = feed(&s, b, l);
    CHECK(n == 1 && is_up(&fr[0]) && sm[0].x == 100 && sm[0].y == 200 && sm[0].press == 0x11 &&
          sm[0].has_pressure == 1, "itm lift sample");
}

/* the multi-packet assembler */
static void test_multi(void)
{
    static const int fams[] = { TV_EGALAX, TV_ETOUCH, TV_ETURBO, TV_IDEALTEK };
    char name[96];
    unsigned i;
    int cut, n, n2, l;
    struct tv_state s;
    tw_u8 p[16], q[16], b[64];

    for (i = 0; i < sizeof(fams) / sizeof(fams[0]); i++) {
        const struct tv_family *f = tv_family_of(fams[i]);
        unsigned long x = f->xmax / 3 + 5, y = f->ymax / 4 + 3;
        /* every split of one packet across two reads */
        for (cut = 1; cut < 5; cut++) {
            tv_reset(&s, f);
            l = enc(f->id, x, y, 1, 0, p);
            n = feed(&s, p, cut);
            n2 = feed(&s, p + cut, l - cut);
            sprintf(name, "%s split at %d", f->name, cut);
            CHECK(n == 0 && n2 == 1 && is_down(&fr[0], norm(x, f->xmax), norm(y, f->ymax)) && s.buf_len == 0, name);
        }
        /* split over three reads */
        tv_reset(&s, f);
        l = enc(f->id, x, y, 1, 0, p);
        n = feed(&s, p, 1);
        n += feed(&s, p + 1, 2);
        n2 = feed(&s, p + 3, l - 3);
        sprintf(name, "%s split over three reads", f->name);
        CHECK(n == 0 && n2 == 1 && is_down(&fr[0], norm(x, f->xmax), norm(y, f->ymax)), name);
        /* several packets in one read, and a packet split between two reads with others */
        tv_reset(&s, f);
        l = enc(f->id, x, y, 1, 0, p);
        enc(f->id, y, x, 1, 0, q);
        memcpy(b, p, (size_t)l); memcpy(b + l, q, (size_t)l); memcpy(b + 2 * l, p, 2);
        n = feed(&s, b, 2 * l + 2);
        sprintf(name, "%s packets in one read", f->name);
        CHECK(n == 2 && is_down(&fr[0], norm(x, f->xmax), norm(y, f->ymax)) &&
              is_down(&fr[1], norm(y, f->xmax), norm(x, f->ymax)) && s.buf_len == 2, name);
        sprintf(name, "%s distinct samples per frame", f->name);
        CHECK(sm[0].x == x && sm[0].y == y && sm[1].x == y && sm[1].y == x &&
              sm[2].has_pressure == 0xA5 && s.x == y, name);
        memcpy(b, p + 2, (size_t)(l - 2)); memcpy(b + l - 2, q, (size_t)l);
        n = feed(&s, b, 2 * l - 2);
        sprintf(name, "%s completes a packet then decodes the next", f->name);
        CHECK(n == 2 && is_down(&fr[0], norm(x, f->xmax), norm(y, f->ymax)) &&
              is_down(&fr[1], norm(y, f->xmax), norm(x, f->ymax)), name);
        /* junk bytes before a packet are skipped */
        tv_reset(&s, f);
        b[0] = 0x00; b[1] = 0x7F; b[2] = 0x02;
        memcpy(b + 3, p, (size_t)l);
        n = feed(&s, b, 3 + l);
        sprintf(name, "%s skips junk bytes", f->name);
        CHECK(n == 1 && is_down(&fr[0], norm(x, f->xmax), norm(y, f->ymax)), name);
        /* the frames beyond the caller's array are counted, not written */
        tv_reset(&s, f);
        memcpy(b, p, (size_t)l); memcpy(b + l, p, (size_t)l); memcpy(b + 2 * l, p, (size_t)l);
        memset(fr, 0xA5, sizeof(fr));
        memset(sm, 0xA5, sizeof(sm));
        n = tv_input(&s, b, (tw_u32)(3 * l), fr, sm, 2);
        sprintf(name, "%s frames beyond the array", f->name);
        CHECK(n == 2 && s.lost == 1 && s.packets == 3 && fr[2].app == 0xA5 && sm[2].has_pressure == 0xA5, name);
    }

    /* eGalax: a diagnostic packet split after its type byte, then a report in the same read
       (usbtouch_process_multi would resume one byte late here) */
    tv_reset(&s, tv_find("egalax"));
    b[0] = 0x0A;
    n = feed(&s, b, 1);
    CHECK(n == 0 && s.buf_len == 1, "egalax diagnostic type byte kept");
    b[0] = 2; b[1] = 'A'; b[2] = 0x81;       /* a payload byte that looks like a report */
    enc(TV_EGALAX, 77, 88, 1, 0, p); memcpy(b + 3, p, 5);
    n = feed(&s, b, 8);
    CHECK(n == 1 && is_down(&fr[0], norm(77, 0x7ff), norm(88, 0x7ff)) && s.buf_len == 0,
          "egalax report after a split diagnostic packet");
    /* a split diagnostic packet that does not fit the 16-byte buffer is flushed with the
       rest of the read that finds it out */
    tv_reset(&s, tv_find("egalax"));
    b[0] = 0x0A; b[1] = 200; memset(b + 2, 0x11, 10);
    n = feed(&s, b, 12);
    CHECK(n == 0 && s.buf_len == 12 && s.dropped == 0, "egalax long diagnostic packet start kept");
    enc(TV_EGALAX, 5, 6, 1, 0, p);
    n = feed(&s, p, 5);
    CHECK(n == 0 && s.buf_len == 0 && s.dropped == 1, "egalax long diagnostic packet flushed");
    n = feed(&s, p, 5);
    CHECK(n == 1 && is_down(&fr[0], norm(5, 0x7ff), norm(6, 0x7ff)), "egalax decodes again after a flush");
    tv_reset(&s, tv_find("egalax"));
    b[0] = 0x0A; b[1] = 200; memset(b + 2, 0x11, 30);
    n = feed(&s, b, 32);
    CHECK(n == 0 && s.buf_len == 0 && s.dropped == 1, "egalax unbufferable remainder flushed");
    b[0] = 0x0A; b[1] = 10; memset(b + 2, 0x11, 4);
    tv_reset(&s, tv_find("egalax"));
    n = feed(&s, b, 6);
    CHECK(n == 0 && s.buf_len == 6, "egalax short diagnostic packet kept");
    memset(b, 0x11, 6);
    enc(TV_EGALAX, 5, 6, 1, 0, p); memcpy(b + 6, p, 5);
    n = feed(&s, b, 11);
    CHECK(n == 1 && is_down(&fr[0], norm(5, 0x7ff), norm(6, 0x7ff)), "egalax report after a completed diagnostic packet");
    /* a split diagnostic packet of exactly 16 bytes fits the buffer; the report after it in
       the same read is decoded */
    tv_reset(&s, tv_find("egalax"));
    b[0] = 0x0A; b[1] = 14; memset(b + 2, 0x11, 8);
    n = feed(&s, b, 10);
    CHECK(n == 0 && s.buf_len == 10, "egalax exact-fit diagnostic packet kept");
    memset(b, 0x22, 6);
    enc(TV_EGALAX, 321, 654, 1, 0, p); memcpy(b + 6, p, 5);
    n = feed(&s, b, 11);
    CHECK(n == 1 && is_down(&fr[0], norm(321, 0x7ff), norm(654, 0x7ff)) && s.dropped == 0,
          "egalax report after an exact-fit diagnostic packet");
    /* one byte more is flushed with the rest of the read, as Linux does */
    tv_reset(&s, tv_find("egalax"));
    b[0] = 0x0A; b[1] = 15; memset(b + 2, 0x11, 8);
    feed(&s, b, 10);
    memset(b, 0x22, 7);
    memcpy(b + 7, p, 5);
    n = feed(&s, b, 12);
    CHECK(n == 0 && s.dropped == 1 && s.buf_len == 0, "egalax diagnostic packet one byte too long flushed");

    /* a whole long diagnostic packet in one read is skipped */
    tv_reset(&s, tv_find("egalax"));
    b[0] = 0x0A; b[1] = 30; memset(b + 2, 0x81, 30);
    enc(TV_EGALAX, 9, 8, 0, 0, p); memcpy(b + 32, p, 5);
    n = feed(&s, b, 37);
    CHECK(n == 1 && is_up(&fr[0]), "egalax long diagnostic packet in one read skipped");
}

/* NEXIO: the IR sensor frame */
static int nexio_pkt(tw_u8 *b, tw_u8 flags, unsigned data_len, unsigned x_len, unsigned y_len)
{
    memset(b, 0, 64);
    b[0] = flags;
    b[1] = (tw_u8)(data_len >> 8); b[2] = (tw_u8)data_len;
    b[3] = (tw_u8)(x_len >> 8); b[4] = (tw_u8)x_len;
    b[5] = (tw_u8)(y_len >> 8); b[6] = (tw_u8)y_len;
    return 7 + (int)data_len;
}

static void test_nexio(void)
{
    struct tv_state s;
    tw_u8 b[64];
    int n, l;

    tv_reset(&s, tv_find("nexio"));
    l = nexio_pkt(b, 0xe1, 18, 10, 8);
    b[7 + 3] = 80; b[7 + 4] = 90; b[7 + 5] = 70;            /* X elements 3 to 5 */
    b[7 + 10 + 2] = 99; b[7 + 10 + 3] = 60;                 /* Y elements 2 to 3 */
    n = feed(&s, b, l);
    /* begin_x 3, end_x 5, w 2: x 8; begin_y 2, end_y 3, h 1: y 5; range 0 - 20, 0 - 16 */
    CHECK(n == 1 && s.x == 8 && s.y == 5 && s.dxmax == 20 && s.dymax == 16 && s.ack == 1 &&
          is_down(&fr[0], norm(8, 20), norm(5, 16)), "nexio touch");
    s.ack = 0;
    b[0] = 0xe0;
    n = feed(&s, b, l);
    CHECK(n == 1 && is_up(&fr[0]) && s.ack == 1, "nexio release");
    /* a lift packet with no beam broken releases too */
    b[0] = 0xe1;
    n = feed(&s, b, l);
    l = nexio_pkt(b, 0xe0, 18, 10, 8);
    n = feed(&s, b, l);
    CHECK(n == 1 && is_up(&fr[0]), "nexio empty release");
    b[0] = 0xe1;
    b[7 + 3] = 80; b[7 + 4] = 90; b[7 + 5] = 70;
    b[7 + 10 + 2] = 99; b[7 + 10 + 3] = 60;
    /* the range is kept from the first packet */
    s.ack = 0;
    l = nexio_pkt(b, 0xe1, 26, 14, 12);
    b[7 + 1] = 80; b[7 + 14 + 1] = 80;
    n = feed(&s, b, l);
    CHECK(n == 1 && s.dxmax == 20 && s.x == 2 && s.y == 2, "nexio range from the first packet");
    /* not touch data: no frame, no acknowledgement */
    s.ack = 0;
    b[0] = 0x83;
    n = feed(&s, b, l);
    CHECK(n == 0 && s.ack == 0, "nexio other packet skipped");
    /* a frame whose lengths exceed the read: only the bytes read are looked at */
    tv_reset(&s, tv_find("nexio"));
    nexio_pkt(b, 0xe1, 0x01F0, 0x0130, 0x0100);
    memset(b + 7, 80, 57);
    n = feed(&s, b, 64);
    CHECK(n == 0 && s.ack == 1 && s.dxmax == 0 && s.dropped == 1, "nexio lengths past the read");
    /* a cut first packet sets no range; the next whole one does */
    tv_reset(&s, tv_find("nexio"));
    l = nexio_pkt(b, 0xe1, 18, 30, 8);              /* a range of 60 if latched */
    n = feed(&s, b, 12);
    CHECK(n == 0 && s.dxmax == 0 && s.dymax == 0 && s.ack == 1, "nexio cut first packet sets no range");
    l = nexio_pkt(b, 0xe1, 18, 10, 8);
    b[7 + 3] = 80; b[7 + 4] = 90; b[7 + 5] = 70;
    b[7 + 10 + 2] = 99; b[7 + 10 + 3] = 60;
    n = feed(&s, b, l);
    CHECK(n == 1 && s.dxmax == 20 && s.dymax == 16 && is_down(&fr[0], norm(8, 20), norm(5, 16)),
          "nexio range from the first whole packet");
    /* a packet with one axis length 0 (either order), or axes past its data, sets no range */
    {
        static const unsigned lens[3][3] = { { 18, 10, 0 }, { 18, 0, 8 }, { 18, 10, 9 } };
        int k;
        for (k = 0; k < 3; k++) {
            tv_reset(&s, tv_find("nexio"));
            l = nexio_pkt(b, 0xe1, lens[k][0], lens[k][1], lens[k][2]);
            memset(b + 7, 80, 18);
            n = feed(&s, b, l);
            CHECK(n == 0 && s.dxmax == 0 && s.dymax == 0 && s.dropped == 1, "nexio packet without both axes sets no range");
            l = nexio_pkt(b, 0xe1, 18, 10, 8);
            b[7 + 3] = 80; b[7 + 4] = 90; b[7 + 5] = 70;
            b[7 + 10 + 2] = 99; b[7 + 10 + 3] = 60;
            n = feed(&s, b, l);
            CHECK(n == 1 && s.dxmax == 20 && s.dymax == 16 && is_down(&fr[0], norm(8, 20), norm(5, 16)),
                  "nexio range from the valid packet after one without both axes");
        }
    }
    n = feed(&s, b, 5);
    CHECK(n == 0 && s.dropped == 2, "nexio truncated header dropped");
    CHECK(tv_nexio_ack[0] == 0xaa && tv_nexio_ack[1] == 0x02, "nexio acknowledgement bytes");
}

/* garbage: every family, random reads of every length; nothing outside the buffers (the
   build runs this under the address and undefined behaviour sanitizers) */
static void test_garbage(void)
{
    unsigned long seed = 12345;
    int fam, round, ok = 1;
    static tw_u8 b[1100];
    for (fam = 0; fam < TV_NFAMILIES; fam++) {
        struct tv_state s;
        tv_reset(&s, tv_family_of(fam));
        for (round = 0; round < 3000; round++) {
            unsigned len, k;
            int n, j;
            seed = seed * 1103515245UL + 12345UL;
            len = (unsigned)((seed >> 16) % (round % 50 == 0 ? 1100 : 40));
            for (k = 0; k < len; k++) {
                seed = seed * 1103515245UL + 12345UL;
                b[k] = (tw_u8)(seed >> 16);
                if ((round & 3) == 0 && (k % 5) == 0) b[k] = (tw_u8)(0x80 | (b[k] & 0x1F));
                if ((round & 7) == 1 && k == 0) b[k] = 0x0A;
            }
            n = tv_input(&s, b, len, fr, (round & 1) ? sm : NULL, 8);
            if (n < 0 || n > 8 || s.buf_len > TV_BUFMAX) ok = 0;
            for (j = 0; j < n; j++)
                if (fr[j].n > 1 || fr[j].app != TW_APP_TOUCHSCREEN) ok = 0;
        }
    }
    CHECK(ok, "garbage reads stay in bounds");
}

/* ---- the start programs: their fields against usbtouchscreen.c, then tb_run against a
   scripted device ---- */
static int step(const struct tb_step *t, int kind, int rt, int req, int flags,
                unsigned v, unsigned ix, unsigned len, int retries, int replay)
{
    return t->kind == kind && t->bmRequestType == rt && t->bRequest == req && t->flags == flags &&
           t->wValue == v && t->wIndex == ix && t->length == len && t->retries == retries &&
           t->replay == replay;
}

/* one expected transfer and the device's answer */
struct exp {
    int bulk, in;
    tw_u8 rt, req;
    tw_u16 v, ix, len;
    int st;                         /* TB_IO_* returned */
    const tw_u8 *bytes;             /* IN: the reply; OUT: the bytes that must be sent */
    tw_u16 nbytes;
};

struct fake {
    const struct exp *e;
    int n, at, bad;
    tw_u32 waited;
    int ncap;
    tw_u8 captag[8];
    tw_u8 cap[8][20];
    tw_u32 caplen[8];
};

static int fk_next(struct fake *f, int bulk, int in, tw_u8 rt, tw_u8 req, tw_u16 v, tw_u16 ix,
                   tw_u32 len, const tw_u8 *data)
{
    const struct exp *e;
    tw_u32 k;
    if (f->at >= f->n) { f->bad++; return -1; }
    e = &f->e[f->at++];
    if (e->bulk != bulk || e->in != in || e->len != len ||
        (!bulk && (e->rt != rt || e->req != req || e->v != v || e->ix != ix))) {
        f->bad++;
        return -1;
    }
    if (!in && e->bytes)
        for (k = 0; k < e->nbytes; k++)
            if (k >= len || data[k] != e->bytes[k]) { f->bad++; return -1; }
    return f->at - 1;
}

static int fk_reply(struct fake *f, int i, tw_u8 *data, tw_u32 len, tw_u32 *done)
{
    const struct exp *e = &f->e[i];
    tw_u32 k;
    *done = 0;
    if (e->st != TB_IO_OK) return e->st;
    if (e->in) {
        for (k = 0; k < e->nbytes && k < len; k++) data[k] = e->bytes[k];
        *done = k;
    } else {
        *done = len;
    }
    return TB_IO_OK;
}

static int fk_control(void *ctx, tw_u8 rt, tw_u8 req, tw_u16 v, tw_u16 ix, tw_u8 *data,
                      tw_u16 length, tw_u16 timeout_ms, tw_u32 *done)
{
    struct fake *f = (struct fake *)ctx;
    int i = fk_next(f, 0, (rt & 0x80) != 0, rt, req, v, ix, length, data);
    (void)timeout_ms;
    if (i < 0) { *done = 0; return TB_IO_ERROR; }
    return fk_reply(f, i, data, length, done);
}

static int fk_bulk(void *ctx, int in, tw_u8 *data, tw_u32 length, tw_u16 timeout_ms, tw_u32 *done)
{
    struct fake *f = (struct fake *)ctx;
    int i = fk_next(f, 1, in, 0, 0, 0, 0, length, data);
    (void)timeout_ms;
    if (i < 0) { *done = 0; return TB_IO_ERROR; }
    return fk_reply(f, i, data, length, done);
}

static void fk_wait(void *ctx, tw_u32 ms) { ((struct fake *)ctx)->waited += ms; }
static int fk_gone(void *ctx) { (void)ctx; return 0; }

static void fk_capture(void *ctx, int stepi, tw_u8 keep, const tw_u8 *reply, tw_u32 len)
{
    struct fake *f = (struct fake *)ctx;
    tw_u32 k;
    (void)stepi;
    if (f->ncap >= 8) return;
    f->captag[f->ncap] = keep;
    for (k = 0; k < len && k < 20; k++) f->cap[f->ncap][k] = reply[k];
    f->caplen[f->ncap++] = len;
}

static const struct tb_io fk_io = { fk_control, fk_bulk, fk_wait, fk_gone, NULL, fk_capture };
static tw_u8 runbuf[TV_START_BUFSIZE];

/* run a family's program in mode against the script; the run status, *f as it ended */
static int run(const char *name, int mode, const struct exp *e, int n, struct fake *f,
               struct tb_run_result *r)
{
    const struct tv_program *p = tv_start_find(name);
    memset(f, 0, sizeof(*f));
    f->e = e;
    f->n = n;
    memset(r, 0, sizeof(*r));
    r->buf = runbuf;
    r->bufsize = sizeof(runbuf);
    memset(runbuf, 0x5A, sizeof(runbuf));
    return tb_run(p->steps, p->nsteps, mode, &fk_io, f, r);
}

/* the script ran to its end with every transfer as expected */
#define DONE(f) ((f).bad == 0 && (f).at == (f).n)

static const tw_u8 b_egalax[3] = { 0x0A, 0x01, 'A' };
static const tw_u8 b_mtid[16] = { 0, 0, 0, 0x05, 0x12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
static const tw_u8 b_06[2] = { 0x06, 0x00 };
static const tw_u8 b_1501[2] = { 0x15, 0x01 };
static const tw_u8 b_1500[2] = { 0x15, 0x00 };
static const tw_u8 b_00[2] = { 0x00, 0x00 };
static const tw_u8 b_nxinit[4] = { 0x82, 0x04, 0x0a, 0x0f };
static const tw_u8 b_nxfw[5] = { 0x83, 5, 'V', '1', 0 };
static const tw_u8 b_nxname[4] = { 0x84, 4, 'N', 'X' };
static const tw_u8 b_nxodd[3] = { 0x84, 9, 'Z' };

#define C_OUT(rt, req, v, ix, len, st, b, nb) { 0, 0, rt, req, v, ix, len, st, b, nb }
#define C_IN(rt, req, v, ix, len, st, b, nb)  { 0, 1, rt, req, v, ix, len, st, b, nb }
#define B_OUT(len, st, b, nb)                 { 1, 0, 0, 0, 0, 0, len, st, b, nb }
#define B_IN(len, st, b, nb)                  { 1, 1, 0, 0, 0, 0, len, st, b, nb }

static void test_start(void)
{
    const struct tv_program *p;
    const struct tb_step *t;
    struct fake f;
    struct tb_run_result r;
    int i, empty = 1, st;

    /* ---- the fields ---- */
    p = tv_start_find("egalax");
    t = p->steps;
    CHECK(p->nsteps == 1 && p->transport == TB_TRANSPORT_VENDOR &&
          step(&t[0], TB_STEP_VENDOR_OUT, 0x40, 0, TB_SF_REQUIRED | TB_SF_RETRY_STALL, 0, 0, 3, 2, TB_REPLAY_WHOLE) &&
          t[0].ndata == 3 && t[0].data[0] == 0x0A && t[0].data[1] == 1 && t[0].data[2] == 'A', "start egalax fields");
    p = tv_start_find("mtouch");
    t = p->steps;
    CHECK(p->nsteps == 4 &&
          step(&t[0], TB_STEP_VENDOR_IN, 0xC0, 10, TB_SF_REQUIRED | TB_SF_EXACT, 0, 0, 16, 0, TB_REPLAY_WHOLE) &&
          t[0].keep == TV_KEEP_MTOUCH_FW &&
          step(&t[1], TB_STEP_VENDOR_OUT, 0x40, 7, TB_SF_REQUIRED, 1, 0, 0, 0, TB_REPLAY_WHOLE) &&
          t[2].kind == TB_STEP_WAIT && t[2].delay_ms == 150 && t[2].replay == TB_REPLAY_WHOLE &&
          step(&t[3], TB_STEP_VENDOR_OUT, 0x40, 1, TB_SF_REQUIRED | TB_SF_RETRY_STALL | TB_SF_STALL_OK, 1, 1, 0, 2,
               TB_REPLAY_WHOLE),
          "start mtouch fields");
    p = tv_start_find("e2i");
    t = p->steps;
    CHECK(p->nsteps == 1 && step(&t[0], TB_STEP_STANDARD_OUT, 0x02, 0x01, TB_SF_REQUIRED, 0, 0x0081, 0, 0, TB_REPLAY_ALWAYS),
          "start e2i fields");
    p = tv_start_find("dmc");
    t = p->steps;
    CHECK(p->nsteps == 7 &&
          step(&t[0], TB_STEP_VENDOR_IN, 0xC0, 0x55, TB_SF_REQUIRED, 0, 0, 2, 0, TB_REPLAY_WHOLE) &&
          t[0].ndata == 2 && t[0].data[0] == 0xFF && t[0].data[1] == 0xFF &&
          t[1].kind == TB_STEP_CHECK && t[1].ndata == 1 && t[1].data[0] == 0x06 && t[1].flags == TB_SF_REQUIRED &&
          t[2].kind == TB_STEP_WAIT && t[2].delay_ms == 150 &&
          step(&t[3], TB_STEP_VENDOR_IN, 0xC0, 0x05, TB_SF_REQUIRED, 0x45, 0, 2, 0, TB_REPLAY_WHOLE) &&
          t[4].flags == (TB_SF_REQUIRED | TB_SF_ALT) && t[4].ndata == 1 && t[4].data[0] == 0x06 &&
          t[5].flags == TB_SF_REQUIRED && t[5].ndata == 2 && t[5].data[0] == 0x15 && t[5].data[1] == 0x01 &&
          step(&t[6], TB_STEP_VENDOR_OUT, 0x40, 0x01, TB_SF_REQUIRED, 0, 0, 0, 0, TB_REPLAY_WHOLE), "start dmc fields");
    p = tv_start_find("nexio");
    t = p->steps;
    CHECK(p->nsteps == 6 && p->transport == TB_TRANSPORT_VENDOR_BULK &&
          t[0].kind == TB_STEP_BULK_IN && t[0].length == 1024 && t[0].timeout_ms == 5000 && t[0].flags == TB_SF_REQUIRED &&
          t[1].kind == TB_STEP_BULK_IN && t[1].flags == TB_SF_REQUIRED &&
          t[0].replay == TB_REPLAY_START && t[1].replay == TB_REPLAY_START && t[2].replay == TB_REPLAY_ALWAYS &&
          t[2].kind == TB_STEP_BULK_OUT && t[2].length == 4 && t[2].ndata == 4 && t[2].data[0] == 0x82 &&
          t[2].data[3] == 0x0f && t[3].flags == TB_SF_SELFLEN && t[3].len_offset == 1 &&
          t[3].keep == TV_KEEP_NEXIO_INFO && t[5].flags == TB_SF_SELFLEN && t[5].replay == TB_REPLAY_ALWAYS,
          "start nexio fields");
    for (i = 0; i < TV_NFAMILIES; i++) {
        p = tv_start_of(i);
        if (!p || p->family != i || !tv_find(p->name) || tv_find(p->name)->id != i) empty = 0;
        else if (i != TV_EGALAX && i != TV_MTOUCH && i != TV_E2I && i != TV_DMC && i != TV_NEXIO) {
            if (p->nsteps != 0 || p->steps != NULL) empty = 0;
            else if (run(p->name, TB_MODE_START, NULL, 0, &f, &r) != TB_RUN_OK || f.at) empty = 0;
        }
    }
    CHECK(empty && tv_start_of(-1) == NULL && tv_start_of(TV_NFAMILIES) == NULL && tv_start_find("x") == NULL,
          "start programs of the other families are empty");

    /* ---- eGalax ---- */
    {
        static const struct exp ok[] = { C_OUT(0x40, 0, 0, 0, 3, TB_IO_OK, b_egalax, 3) };
        static const struct exp stall2[] = { C_OUT(0x40, 0, 0, 0, 3, TB_IO_STALL, b_egalax, 3),
                                             C_OUT(0x40, 0, 0, 0, 3, TB_IO_STALL, b_egalax, 3),
                                             C_OUT(0x40, 0, 0, 0, 3, TB_IO_OK, b_egalax, 3) };
        static const struct exp stall3[] = { C_OUT(0x40, 0, 0, 0, 3, TB_IO_STALL, b_egalax, 3),
                                             C_OUT(0x40, 0, 0, 0, 3, TB_IO_STALL, b_egalax, 3),
                                             C_OUT(0x40, 0, 0, 0, 3, TB_IO_STALL, b_egalax, 3) };
        static const struct exp err[] = { C_OUT(0x40, 0, 0, 0, 3, TB_IO_ERROR, b_egalax, 3) };
        st = run("egalax", TB_MODE_START, ok, 1, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start egalax");
        st = run("egalax", TB_MODE_START, stall2, 3, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start egalax two stalls then sent");
        st = run("egalax", TB_MODE_START, stall3, 3, &f, &r);
        CHECK(st == TB_RUN_FAILED && r.step == 0 && r.io_status == TB_IO_STALL && DONE(f), "start egalax three stalls refuse");
        st = run("egalax", TB_MODE_START, err, 1, &f, &r);
        CHECK(st == TB_RUN_FAILED && DONE(f), "start egalax no retry after another error");
        st = run("egalax", TB_MODE_RECOVERY_WHOLE, ok, 1, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start egalax recovery whole");
        /* a required whole step: not admitted on a function node, nothing is sent */
        st = run("egalax", TB_MODE_RECOVERY_FUNCTION, NULL, 0, &f, &r);
        CHECK(st == TB_RUN_BAD_STEP && f.at == 0 && f.bad == 0 && f.waited == 0,
              "start egalax refused on a function node");
        st = run("egalax", TB_MODE_START_FUNCTION, NULL, 0, &f, &r);
        CHECK(st == TB_RUN_BAD_STEP && f.at == 0 && f.bad == 0 && f.waited == 0,
              "start egalax refused at a function start");
    }

    /* ---- 3M ---- */
    {
        static const struct exp ok[] = { C_IN(0xC0, 10, 0, 0, 16, TB_IO_OK, b_mtid, 16),
                                         C_OUT(0x40, 7, 1, 0, 0, TB_IO_OK, NULL, 0),
                                         C_OUT(0x40, 1, 1, 1, 0, TB_IO_STALL, NULL, 0),
                                         C_OUT(0x40, 1, 1, 1, 0, TB_IO_OK, NULL, 0) };
        static const struct exp stall3[] = { C_IN(0xC0, 10, 0, 0, 16, TB_IO_OK, b_mtid, 16),
                                             C_OUT(0x40, 7, 1, 0, 0, TB_IO_OK, NULL, 0),
                                             C_OUT(0x40, 1, 1, 1, 0, TB_IO_STALL, NULL, 0),
                                             C_OUT(0x40, 1, 1, 1, 0, TB_IO_STALL, NULL, 0),
                                             C_OUT(0x40, 1, 1, 1, 0, TB_IO_STALL, NULL, 0) };
        static const struct exp asyncerr[] = { C_IN(0xC0, 10, 0, 0, 16, TB_IO_OK, b_mtid, 16),
                                               C_OUT(0x40, 7, 1, 0, 0, TB_IO_OK, NULL, 0),
                                               C_OUT(0x40, 1, 1, 1, 0, TB_IO_ERROR, NULL, 0) };
        static const struct exp shortid[] = { C_IN(0xC0, 10, 0, 0, 16, TB_IO_OK, b_mtid, 15) };
        st = run("mtouch", TB_MODE_START, ok, 4, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f) && f.waited == 150 && f.ncap == 1 && f.captag[0] == TV_KEEP_MTOUCH_FW &&
              f.caplen[0] == 16 && f.cap[0][3] == 0x05 && f.cap[0][4] == 0x12, "start mtouch");
        st = run("mtouch", TB_MODE_START, stall3, 5, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start mtouch async report three stalls succeed");
        st = run("mtouch", TB_MODE_START, asyncerr, 3, &f, &r);
        CHECK(st == TB_RUN_FAILED && r.step == 3 && r.io_status == TB_IO_ERROR && DONE(f),
              "start mtouch async report error refuses");
        st = run("mtouch", TB_MODE_START, shortid, 1, &f, &r);
        CHECK(st == TB_RUN_FAILED && r.step == 0 && r.io_status == TB_IO_SHORT && f.ncap == 0 && DONE(f),
              "start mtouch short controller id refuses");
        st = run("mtouch", TB_MODE_RECOVERY_WHOLE, ok, 4, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f) && f.waited == 150, "start mtouch recovery whole");
        /* a required whole step: not admitted on a function node, nothing is sent */
        st = run("mtouch", TB_MODE_RECOVERY_FUNCTION, NULL, 0, &f, &r);
        CHECK(st == TB_RUN_BAD_STEP && f.at == 0 && f.bad == 0 && f.waited == 0,
              "start mtouch refused on a function node");
        st = run("mtouch", TB_MODE_START_FUNCTION, NULL, 0, &f, &r);
        CHECK(st == TB_RUN_BAD_STEP && f.at == 0 && f.bad == 0 && f.waited == 0,
              "start mtouch refused at a function start");
    }

    /* ---- e2i: the endpoint request replays on every node ---- */
    {
        static const struct exp ok[] = { C_OUT(0x02, 0x01, 0, 0x0081, 0, TB_IO_OK, NULL, 0) };
        static const struct exp err[] = { C_OUT(0x02, 0x01, 0, 0x0081, 0, TB_IO_STALL, NULL, 0) };
        st = run("e2i", TB_MODE_START, ok, 1, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start e2i");
        st = run("e2i", TB_MODE_RECOVERY_FUNCTION, ok, 1, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f) && r.skipped_whole == 0, "start e2i recovery function");
        st = run("e2i", TB_MODE_START_FUNCTION, ok, 1, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start e2i function start");
        st = run("e2i", TB_MODE_START, err, 1, &f, &r);
        CHECK(st == TB_RUN_FAILED && DONE(f), "start e2i failure refuses");
    }

    /* ---- DMC TSC-10 ---- */
    {
        static const struct exp ok[] = { C_IN(0xC0, 0x55, 0, 0, 2, TB_IO_OK, b_06, 2),
                                         C_IN(0xC0, 0x05, 0x45, 0, 2, TB_IO_OK, b_06, 1),
                                         C_OUT(0x40, 0x01, 0, 0, 0, TB_IO_OK, NULL, 0) };
        static const struct exp alt[] = { C_IN(0xC0, 0x55, 0, 0, 2, TB_IO_OK, b_06, 2),
                                          C_IN(0xC0, 0x05, 0x45, 0, 2, TB_IO_OK, b_1501, 2),
                                          C_OUT(0x40, 0x01, 0, 0, 0, TB_IO_OK, NULL, 0) };
        static const struct exp badrate[] = { C_IN(0xC0, 0x55, 0, 0, 2, TB_IO_OK, b_06, 2),
                                              C_IN(0xC0, 0x05, 0x45, 0, 2, TB_IO_OK, b_1500, 2) };
        static const struct exp badreset[] = { C_IN(0xC0, 0x55, 0, 0, 2, TB_IO_OK, b_00, 2) };
        static const struct exp noreply[] = { C_IN(0xC0, 0x55, 0, 0, 2, TB_IO_OK, b_06, 0) };
        st = run("dmc", TB_MODE_START, ok, 3, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f) && f.waited == 150, "start dmc");
        st = run("dmc", TB_MODE_START, alt, 3, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start dmc rate reply 15h 01h");
        st = run("dmc", TB_MODE_START, badrate, 2, &f, &r);
        CHECK(st == TB_RUN_MISMATCH && r.step == 4 && DONE(f), "start dmc rate reply 15h 00h refuses");
        st = run("dmc", TB_MODE_START, badreset, 1, &f, &r);
        CHECK(st == TB_RUN_MISMATCH && r.step == 1 && DONE(f), "start dmc reset reply refuses");
        st = run("dmc", TB_MODE_START, noreply, 1, &f, &r);
        CHECK(st == TB_RUN_MISMATCH && r.step == 1 && DONE(f), "start dmc empty reply leaves FFh and refuses");
        st = run("dmc", TB_MODE_RECOVERY_WHOLE, ok, 3, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start dmc recovery whole");
        /* a required whole step: not admitted on a function node, nothing is sent */
        st = run("dmc", TB_MODE_RECOVERY_FUNCTION, NULL, 0, &f, &r);
        CHECK(st == TB_RUN_BAD_STEP && f.at == 0 && f.bad == 0 && f.waited == 0,
              "start dmc refused on a function node");
        st = run("dmc", TB_MODE_START_FUNCTION, NULL, 0, &f, &r);
        CHECK(st == TB_RUN_BAD_STEP && f.at == 0 && f.bad == 0 && f.waited == 0,
              "start dmc refused at a function start");
    }

    /* ---- NEXIO ---- */
    {
        static const struct exp ok[] = { B_IN(1024, TB_IO_OK, NULL, 0), B_IN(1024, TB_IO_OK, NULL, 0),
                                         B_OUT(4, TB_IO_OK, b_nxinit, 4),
                                         B_IN(1024, TB_IO_OK, b_nxfw, 5), B_IN(1024, TB_IO_OK, b_nxname, 4),
                                         B_IN(1024, TB_IO_OK, b_nxodd, 3) };
        static const struct exp timeout[] = { B_IN(1024, TB_IO_TIMEOUT, NULL, 0) };
        static const struct exp lost[] = { B_IN(1024, TB_IO_OK, NULL, 0), B_IN(1024, TB_IO_OK, NULL, 0),
                                           B_OUT(4, TB_IO_OK, b_nxinit, 4), B_IN(1024, TB_IO_TIMEOUT, NULL, 0),
                                           B_IN(1024, TB_IO_TIMEOUT, NULL, 0), B_IN(1024, TB_IO_TIMEOUT, NULL, 0) };
        st = run("nexio", TB_MODE_START, ok, 6, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f) && f.ncap == 2 && f.captag[0] == TV_KEEP_NEXIO_INFO && f.cap[0][0] == 0x83 &&
              f.caplen[0] == 5 && f.cap[1][0] == 0x84 && r.optional_failures == 1 && r.failed_mask == 0x20,
              "start nexio");
        st = run("nexio", TB_MODE_START, timeout, 1, &f, &r);
        CHECK(st == TB_RUN_FAILED && r.step == 0 && DONE(f), "start nexio first read refuses");
        st = run("nexio", TB_MODE_START, lost, 6, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f) && f.ncap == 0 && r.optional_failures == 3, "start nexio replies optional");
        /* a recovery begins with the command: a started panel may leave the empty reads waiting */
        st = run("nexio", TB_MODE_RECOVERY_FUNCTION, ok + 2, 4, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f) && r.skipped_whole == 0, "start nexio recovery function");
        st = run("nexio", TB_MODE_RECOVERY_WHOLE, ok + 2, 4, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f), "start nexio recovery whole");
        st = run("nexio", TB_MODE_START_FUNCTION, ok, 6, &f, &r);
        CHECK(st == TB_RUN_OK && DONE(f) && f.ncap == 2, "start nexio function start");
    }
}

int main(void)
{
    test_families();
    test_clamp();
    test_specifics();
    test_multi();
    test_nexio();
    test_garbage();
    test_start();
    printf("%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
