/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tserfmt.c - host fixtures for the older serial touch formats of twser.c: ELO legacy 6-, 4- and
 * 3-byte packets and PenMount 6000 and 3000 packets. The packet layouts follow Linux v6.12
 * drivers/input/touchscreen/elo.c (Copyright (c) 2004 Vojtech Pavlik) and penmount.c
 * (Copyright (c) 2006 Rick Koch <n1gp@hotmail.com>, Copyright (c) 2011 John Sung
 * <penmount.touch@gmail.com>).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../core/twcore.h"

#define CHECK(x) do { if (!(x)) { \
    printf("check failed at line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static struct tw_frame last;
static int frames;

static void feed(struct tw_ser *s, const tw_u8 *b, int n)
{
    int i;
    struct tw_frame f;
    for (i = 0; i < n; i++)
        if (tw_ser_byte(s, b[i], &f)) { last = f; frames++; }
}

static int norm(unsigned v, unsigned max)
{
    return (int)((unsigned long)v * 65535UL / max);
}

/* ELO legacy: bytes 0 - 3 with sync bits 11, 10, 01, 00 and 6-bit halves of 12-bit X / Y */
static int pk_elo_legacy(tw_u8 *p, unsigned x, unsigned y)
{
    p[0] = (tw_u8)(0xC0 | ((x >> 6) & 0x3F));
    p[1] = (tw_u8)(0x80 | (x & 0x3F));
    p[2] = (tw_u8)(0x40 | ((y >> 6) & 0x3F));
    p[3] = (tw_u8)(y & 0x3F);
    return 4;
}
static int pk_elo6(tw_u8 *p, unsigned x, unsigned y, unsigned z)
{
    pk_elo_legacy(p, x, y);
    p[4] = 0;
    p[5] = (tw_u8)z;
    return 6;
}
static int pk_elo3(tw_u8 *p, unsigned x, unsigned y, int touch, int lead)
{
    p[0] = (tw_u8)lead;
    p[1] = (tw_u8)(touch ? x & 0x7F : x | 0x80);
    p[2] = (tw_u8)y;
    return 3;
}
/* PenMount 6000 / 3000: the lead byte, X / Y little-endian, the complement of the sum */
static int pk_pm(tw_u8 *p, unsigned lead, unsigned x, unsigned y)
{
    unsigned total;
    p[0] = (tw_u8)lead;
    p[1] = (tw_u8)x; p[2] = (tw_u8)(x >> 8);
    p[3] = (tw_u8)y; p[4] = (tw_u8)(y >> 8);
    total = p[0] + p[1] + p[2] + p[3] + p[4];
    p[5] = (tw_u8)~(total & 0xFF);
    return 6;
}

static void ids_and_names(void)
{
    /* the existing ids stay */
    CHECK(TW_SER_AUTO == 0 && TW_SER_ELO == 1 && TW_SER_MTOUCH == 2 && TW_SER_PENMOUNT == 3 &&
          TW_SER_EGALAX == 4);
    CHECK(TW_SER_ELO6B == 5 && TW_SER_ELO4B == 6 && TW_SER_ELO3B == 7 && TW_SER_PM6000 == 8 &&
          TW_SER_PM3000 == 9 && TW_SER_N == 10);
    CHECK(tw_ser_proto("elo6b") == TW_SER_ELO6B && tw_ser_baud(TW_SER_ELO6B) == 9600);
    CHECK(tw_ser_proto("ELO4B") == TW_SER_ELO4B && tw_ser_baud(TW_SER_ELO4B) == 9600);
    CHECK(tw_ser_proto("Elo3b") == TW_SER_ELO3B && tw_ser_baud(TW_SER_ELO3B) == 9600);
    CHECK(tw_ser_proto("PenMount6000") == TW_SER_PM6000 && tw_ser_baud(TW_SER_PM6000) == 19200);
    CHECK(tw_ser_proto("penmount3000") == TW_SER_PM3000 && tw_ser_baud(TW_SER_PM3000) == 38400);
    CHECK(tw_ser_proto("penmount") == TW_SER_PENMOUNT && tw_ser_baud(TW_SER_PENMOUNT) == 19200);
    CHECK(!strcmp(tw_ser_name(TW_SER_PM3000), "penmount3000") && !strcmp(tw_ser_name(10), "?"));
    CHECK(tw_ser_proto("elo6") < 0 && tw_ser_proto("penmount300") < 0);
}

static void elo6b(void)
{
    struct tw_ser s;
    tw_u8 b[32];
    int n;
    tw_ser_init(&s, TW_SER_ELO6B);
    frames = 0;
    /* sync: a stray byte, then a packet; pressure 9: touching */
    b[0] = 0x13;
    n = 1 + pk_elo6(b + 1, 1000, 3000, 9);
    feed(&s, b, n);
    CHECK(frames == 1 && last.n == 1 && s.bad == 1);
    CHECK(last.c[0].x == norm(1000, 4095) && last.c[0].y == norm(3000, 4095));
    /* byte 5 with its high bits set: the touch stays as it was */
    n = pk_elo6(b, 1100, 3000, 0x20);
    feed(&s, b, n);
    CHECK(frames == 2 && last.n == 1 && last.c[0].x == norm(1100, 4095));
    /* byte 4 not 0: a 5-byte packet, the position only; the next packet follows at once */
    pk_elo6(b, 1200, 3000, 0);
    b[4] = 0x01;
    n = 5 + pk_elo6(b + 5, 1300, 3000, 5);
    feed(&s, b, n);
    CHECK(frames == 4 && last.n == 1 && last.c[0].x == norm(1300, 4095) && s.bad == 1);
    /* pressure 0: lifted */
    n = pk_elo6(b, 1300, 3000, 0);
    feed(&s, b, n);
    CHECK(frames == 5 && last.n == 0 && !s.down);
    /* ... and byte 5 with its high bits set keeps it lifted */
    n = pk_elo6(b, 1400, 3000, 0x20);
    feed(&s, b, n);
    CHECK(frames == 6 && last.n == 0 && !s.down);
    /* framing: byte 2 with the wrong sync bits, the packet is dropped and the next one counts */
    n = pk_elo6(b, 2000, 2000, 3);
    b[2] &= 0x3F;
    n += pk_elo6(b + n, 2048, 1024, 3);
    feed(&s, b, n);
    CHECK(frames == 7 && last.n == 1 && last.c[0].x == norm(2048, 4095) &&
          last.c[0].y == norm(1024, 4095) && s.bad >= 2);
    /* the lift lost: the controller goes quiet */
    CHECK(tw_ser_idle(&s, &last) && last.n == 0 && !tw_ser_idle(&s, &last));
}

static void elo4b(void)
{
    struct tw_ser s;
    tw_u8 b[32];
    int n;
    unsigned long bad;
    tw_ser_init(&s, TW_SER_ELO4B);
    frames = 0;
    b[0] = 0x00; b[1] = 0x55;
    n = 2 + pk_elo_legacy(b + 2, 4095, 0);
    feed(&s, b, n);
    CHECK(frames == 1 && last.n == 1 && last.c[0].x == 65535 && last.c[0].y == 0 && s.bad == 2);
    n = pk_elo_legacy(b, 96, 4000);
    feed(&s, b, n);
    CHECK(frames == 2 && last.n == 1 && last.c[0].x == norm(96, 4095) &&
          last.c[0].y == norm(4000, 4095));
    /* framing: byte 3 with a sync bit, the packet is dropped; the byte after it resynchronises */
    bad = s.bad;
    n = pk_elo_legacy(b, 500, 500);
    b[3] |= 0x40;
    n += pk_elo_legacy(b + n, 600, 700);
    feed(&s, b, n);
    CHECK(frames == 3 && last.c[0].x == norm(600, 4095) && last.c[0].y == norm(700, 4095) &&
          s.bad > bad);
    /* the lift is the controller going quiet */
    CHECK(s.down && tw_ser_idle(&s, &last) && last.n == 0 && !s.down);
}

static void elo3b(void)
{
    struct tw_ser s;
    tw_u8 b[32];
    int n;
    tw_ser_init(&s, TW_SER_ELO3B);
    frames = 0;
    b[0] = 0x7E;
    n = 1 + pk_elo3(b + 1, 0x40, 0xC0, 1, 0x01);
    feed(&s, b, n);
    CHECK(frames == 1 && last.n == 1 && s.bad == 1);
    CHECK(last.c[0].x == norm(0x40, 255) && last.c[0].y == norm(0xC0, 255));
    n = pk_elo3(b, 0x10, 0x20, 1, 0x81);
    feed(&s, b, n);
    CHECK(frames == 2 && last.n == 1 && last.c[0].x == norm(0x10, 255));
    n = pk_elo3(b, 0x10, 0x20, 0, 0x01);
    feed(&s, b, n);
    CHECK(frames == 3 && last.n == 0 && !s.down);
    /* framing: bytes before a lead byte are thrown away */
    b[0] = 0x02; b[1] = 0x7F;
    n = 2 + pk_elo3(b + 2, 0x30, 0x30, 1, 0x01);
    feed(&s, b, n);
    CHECK(frames == 4 && last.n == 1 && last.c[0].x == norm(0x30, 255) && s.bad == 3);
}

static void pm6000(void)
{
    struct tw_ser s;
    tw_u8 b[32];
    int n;
    tw_ser_init(&s, TW_SER_PM6000);
    frames = 0;
    b[0] = 0x80;
    n = 1 + pk_pm(b + 1, 0x70, 256, 768);
    feed(&s, b, n);
    CHECK(frames == 1 && last.n == 1 && s.bad == 1);
    CHECK(last.c[0].x == norm(256, 1023) && last.c[0].y == norm(768, 1023));
    /* checksum: a wrong one drops the packet; the next good one counts */
    n = pk_pm(b, 0x70, 512, 512);
    b[5] ^= 0x01;
    n += pk_pm(b + n, 0x70, 1023, 0);
    feed(&s, b, n);
    CHECK(frames == 2 && last.n == 1 && last.c[0].x == 65535 && last.c[0].y == 0 && s.bad >= 2);
    n = pk_pm(b, 0x30, 1023, 0);
    feed(&s, b, n);
    CHECK(frames == 3 && last.n == 0 && !s.down);
    /* a 9000 lead byte is not a 6000 one */
    n = pk_pm(b, 0xC0, 100, 100);
    feed(&s, b, n);
    CHECK(frames == 3);
}

static void pm3000(void)
{
    struct tw_ser s;
    tw_u8 b[64];
    int n;
    tw_ser_init(&s, TW_SER_PM3000);
    frames = 0;
    /* slot 0 touches: the pointer */
    b[0] = 0x00;
    n = 1 + pk_pm(b + 1, 0x70, 1024, 512);
    feed(&s, b, n);
    CHECK(frames == 1 && last.n == 1 && s.bad == 1);
    CHECK(last.c[0].x == norm(1024, 2047) && last.c[0].y == norm(512, 2047));
    /* slot 1 touches too: the pointer stays on slot 0 */
    n = pk_pm(b, 0x71, 2047, 2047);
    feed(&s, b, n);
    CHECK(frames == 2 && last.n == 1 && last.c[0].x == norm(1024, 2047));
    /* slot 0 lifts: slot 1 is the pointer now */
    n = pk_pm(b, 0x40, 1024, 512);
    feed(&s, b, n);
    CHECK(frames == 3 && last.n == 1 && last.c[0].x == 65535 && last.c[0].y == 65535);
    /* checksum: a wrong one is dropped */
    n = pk_pm(b, 0x71, 100, 100);
    b[5] ^= 0x80;
    feed(&s, b, n);
    CHECK(frames == 3 && s.bad >= 2);
    /* slot 1 lifts: nothing touches */
    n = pk_pm(b, 0x41, 100, 100);
    feed(&s, b, n);
    CHECK(frames == 4 && last.n == 0 && !s.down);
    /* framing: bits 1 - 3 of the lead byte set, not a lead byte */
    n = pk_pm(b, 0x72, 100, 100);
    feed(&s, b, n);
    CHECK(frames == 4);
    /* the controller goes quiet while touching: both slots are cleared */
    n = pk_pm(b, 0x70, 300, 300);
    n += pk_pm(b + n, 0x71, 400, 400);
    feed(&s, b, n);
    CHECK(frames == 6 && last.n == 1 && last.c[0].x == norm(300, 2047));
    CHECK(tw_ser_idle(&s, &last) && last.n == 0);
    n = pk_pm(b, 0x40, 300, 300);
    feed(&s, b, n);
    CHECK(frames == 7 && last.n == 0);
}

/* AUTO keeps its candidates: the newer formats are set by name */
static void auto_unchanged(void)
{
    static const int protos[] = { TW_SER_ELO6B, TW_SER_ELO4B, TW_SER_ELO3B, TW_SER_PM6000,
                                  TW_SER_PM3000 };
    int k, i, n;
    tw_u8 b[16];
    for (k = 0; k < 5; k++) {
        struct tw_ser s;
        tw_ser_init(&s, TW_SER_AUTO);
        frames = 0;
        for (i = 0; i < 8; i++) {
            switch (protos[k]) {
            case TW_SER_ELO6B: n = pk_elo6(b, 1000 + i, 1000, 5); break;
            case TW_SER_ELO4B: n = pk_elo_legacy(b, 1000 + i, 1000); break;
            case TW_SER_ELO3B: n = pk_elo3(b, 0x20 + i, 0x20, 1, 0x01); break;
            case TW_SER_PM6000: n = pk_pm(b, 0x70, 300 + i, 300); break;
            default: n = pk_pm(b, 0x70, 300 + i, 300); break;
            }
            feed(&s, b, n);
        }
        CHECK(s.proto == TW_SER_AUTO && !frames);
    }
}

static int mt(tw_u8 *p, int touch)
{
    p[0] = (tw_u8)(touch ? 0xC0 : 0x80);
    p[1] = 0x10; p[2] = 0x20; p[3] = 0x30; p[4] = 0x40;
    return 5;
}
static int eg(tw_u8 *p, int touch)
{
    p[0] = (tw_u8)(touch ? 0x81 : 0x80);
    p[1] = 0x01; p[2] = 0x02; p[3] = 0x03; p[4] = 0x04;
    return 5;
}
static int has_mask;
static int has_fit(void *ctx, int proto)
{
    (void)ctx;
    return (has_mask >> proto) & 1;
}

/* The controller found before: one touching packet of it is enough, a short
 * first touch is not used up, and another controller is still found. */
static void remembered(void)
{
    struct tw_ser s;
    tw_u8 b[32];
    int i;

    has_mask = 0;
    CHECK(tw_ser_remembered(has_fit, NULL) == TW_SER_AUTO);
    has_mask = 1 << TW_SER_MTOUCH;
    CHECK(tw_ser_remembered(has_fit, NULL) == TW_SER_MTOUCH);
    has_mask |= 1 << TW_SER_ELO;
    CHECK(tw_ser_remembered(has_fit, NULL) == TW_SER_AUTO);

    tw_ser_init(&s, TW_SER_AUTO);
    frames = 0;
    feed(&s, b, mt(b, 1));
    CHECK(!frames && s.proto == TW_SER_AUTO);

    tw_ser_init(&s, TW_SER_AUTO);
    tw_ser_prefer(&s, TW_SER_MTOUCH);
    b[0] = 0x13;
    feed(&s, b, 1 + mt(b + 1, 1));
    /* one packet may be a piece of another controller's */
    CHECK(!frames && s.proto == TW_SER_AUTO);
    feed(&s, b, mt(b, 1));
    CHECK(frames == 1 && last.n == 1 && s.proto == TW_SER_MTOUCH && s.detected);
    feed(&s, b, mt(b, 0));
    CHECK(frames == 2 && !last.n);

    /* Its lift alone names nothing: eGalax lifts with the same first byte. */
    tw_ser_init(&s, TW_SER_AUTO);
    tw_ser_prefer(&s, TW_SER_MTOUCH);
    frames = 0;
    feed(&s, b, eg(b, 0));
    feed(&s, b, eg(b, 0));
    CHECK(!frames && s.proto == TW_SER_AUTO);
    for (i = 0; i < 3; i++) feed(&s, b, eg(b, 1));
    CHECK(s.proto == TW_SER_EGALAX);

    tw_ser_init(&s, TW_SER_AUTO);
    tw_ser_prefer(&s, TW_SER_EGALAX);
    for (i = 0; i < 3; i++) feed(&s, b, mt(b, 1));
    CHECK(s.proto == TW_SER_MTOUCH);

    /* An ELO packet holds bytes that read as a MicroTouch touch: they are
     * not at the start of what was heard. */
    {
        static const tw_u8 el[] = {0x55, 0x54, 0x01, 0xC0, 0x00, 0x20, 0x00, 0x20, 0x00, 0x54};

        tw_ser_init(&s, TW_SER_AUTO);
        tw_ser_prefer(&s, TW_SER_MTOUCH);
        frames = 0;
        for (i = 0; i < 3; i++) feed(&s, el, sizeof el);
        CHECK(s.proto == TW_SER_ELO);

        /* The port opened inside such a packet. */
        tw_ser_init(&s, TW_SER_AUTO);
        tw_ser_prefer(&s, TW_SER_MTOUCH);
        frames = 0;
        feed(&s, el + 3, sizeof el - 3);
        for (i = 0; i < 3; i++) feed(&s, el, sizeof el);
        CHECK(s.proto == TW_SER_ELO);
    }

    /* a controller named by the setting takes no preference */
    tw_ser_init(&s, TW_SER_ELO);
    tw_ser_prefer(&s, TW_SER_MTOUCH);
    feed(&s, b, mt(b, 1));
    CHECK(s.proto == TW_SER_ELO);
}

int main(void)
{
    ids_and_names();
    elo6b();
    elo4b();
    elo3b();
    pm6000();
    pm3000();
    auto_unchanged();
    remembered();
    printf("PASS serial formats: ELO 6-, 4- and 3-byte, PenMount 6000 and 3000\n");
    return 0;
}
