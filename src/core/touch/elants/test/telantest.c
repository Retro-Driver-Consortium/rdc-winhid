/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * telantest.c - host tests of the ELAN I2C touch screen decoder (telan.c, record 0031 section
 * 7): the start packets, reply checks, version and info parsers, the programs, and synthetic
 * report reads built from the packet format of elants_i2c_irq and elants_i2c_mt_event (single,
 * normal, normal2 and old-format packets, the wait and queue-header states, bad checksums,
 * types, counts and lengths, truncated reads, palms and scaling).
 */
#include <stdio.h>
#include <string.h>
#include "../telan.h"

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

/* the expected scaling, written independently of the decoder */
static unsigned norm(unsigned long v, unsigned long max)
{
    if (v >= max) return 65535u;
    return (unsigned)(v * 65535UL / max);
}

struct finger { int slot; unsigned x, y, p, w; };

/* one 10-finger packet of size bytes (55, or 40 for the old format) at pkt; count is written
   as given so that a test can disagree with the mask */
static void packet(tw_u8 *pkt, int size, const struct finger *f, int nf, int count, int finger_tool)
{
    unsigned mask = 0;
    int i;
    tw_u8 sum = 0;

    memset(pkt, 0, (size_t)size);
    pkt[0] = 0x62;
    for (i = 0; i < nf; i++) {
        tw_u8 *pos = &pkt[3 + f[i].slot * 3];
        mask |= 1u << f[i].slot;
        pos[0] = (tw_u8)(((f[i].x >> 4) & 0xF0) | ((f[i].y >> 8) & 0x0F));
        pos[1] = (tw_u8)(f[i].x & 0xFF);
        pos[2] = (tw_u8)(f[i].y & 0xFF);
        if (size == 55) {
            pkt[35 + f[i].slot] = (tw_u8)f[i].w;
            pkt[45 + f[i].slot] = (tw_u8)f[i].p;
        }
    }
    pkt[1] = (tw_u8)(mask & 0xFF);
    pkt[2] = (tw_u8)((count & 0x0F) | ((mask >> 4) & 0x30));
    pkt[33] = (tw_u8)(finger_tool ? 1 : 0);
    for (i = 0; i < 34; i++) sum = (tw_u8)(sum + pkt[i]);
    pkt[34] = sum;
}

static int contact(const struct tw_frame *f, int id)
{
    int i;
    for (i = 0; i < f->n; i++)
        if (f->c[i].id == id) return i;
    return -1;
}

static void test_start(void)
{
    static const tw_u8 bad[4] = { 0x55, 0x55, 0x55, 0x54 };
    const struct i2cs_step *s;
    int n;

    CHECK(te_hello_kind(te_hello, 4) == TE_HELLO_OK, "hello packet");
    CHECK(te_hello_kind(te_recovery, 4) == TE_HELLO_RECOVERY, "hello recovery packet");
    CHECK(te_hello_kind(bad, 4) == TE_HELLO_INVALID, "hello invalid packet");
    CHECK(te_hello_kind(te_hello, 3) == TE_HELLO_INVALID, "hello short read");
    s = te_start_try;
    CHECK(s[0].op == I2CS_WRITE && s[0].n == 4 && !memcmp(s[0].data, "\x77\x77\x77\x77", 4) &&
          s[1].op == I2CS_WAIT && s[1].len == 30 &&
          s[2].op == I2CS_WRITE && !memcmp(s[2].data, "Main", 4) &&
          s[3].op == I2CS_WAIT && s[3].len == 50 && s[4].op == I2CS_READ && s[4].len == 4 &&
          s[5].op == I2CS_END, "start try program");
    s = te_power_on;
    for (n = 0; s[n].op != I2CS_END; n++)
        if (!(s[n].flags & I2CS_F_IF_RESET)) break;
    CHECK(s[n].op == I2CS_END && n == 5 && s[2].len == 5 && s[3].op == I2CS_RESET_RELEASE && s[4].len == 20,
          "power on program");
    CHECK(te_power_off[0].op == I2CS_RESET_ASSERT && te_power_off[1].op == I2CS_SUPPLY_OFF &&
          te_power_off[3].op == I2CS_END, "power off program");
    CHECK(te_suspend[0].op == I2CS_WRITE && (te_suspend[0].flags & I2CS_F_IF_NO_RESET) &&
          !memcmp(te_suspend[0].data, "\x54\x50\x00\x01", 4), "suspend command");
    CHECK(!memcmp(te_resume_no_reset[0].data, "\x54\x58\x00\x01", 4), "resume command");
}

static void test_queries(void)
{
    static const tw_u8 r52[4] = { 0x52, 0x01, 0x23, 0x40 };
    static const tw_u8 r9b[4] = { 0x9B, 0, 0, 0 };
    static const tw_u8 r95[4] = { 0x95, 0, 0, 0 };
    static const tw_u8 ffff[4] = { 0x52, 0x0F, 0xFF, 0xF0 };
    static const tw_u8 zero[4] = { 0x52, 0x00, 0x00, 0x0F };
    static const tw_u8 rom[4] = { 0x96, 0, 0, 1 };
    const struct te_query *q;
    struct te_info inf;

    q = te_query_of(TE_Q_HW_VERSION);
    CHECK(q && q->cmd_len == 4 && !memcmp(q->cmd, "\x53\xF0\x00\x01", 4) && q->resp_len == 4 &&
          q->tries == 1 && q->repeat == 3, "query fw id");
    q = te_query_of(TE_Q_TEST_VERSION);
    CHECK(q && !memcmp(q->cmd, "\x53\xE0\x00\x01", 4) && q->tries == 3 && q->repeat == 1, "query test version");
    q = te_query_of(TE_Q_RESOLUTION);
    CHECK(q && q->cmd_len == 6 && q->cmd[0] == 0x5B && q->resp_len == 17, "query resolution");
    q = te_query_of(TE_Q_X_SIZE);
    CHECK(q && !memcmp(q->cmd, "\x53\x60\x00\x00", 4) && q->resp_len == 4, "query x size");
    CHECK(te_query_of(TE_NQUERIES) == NULL && te_query_of(-1) == NULL, "query out of range");

    CHECK(te_resp_ok(te_query_of(TE_Q_FW_VERSION)->cmd, 4, r52, 4) == 1, "reply 53 52");
    CHECK(te_resp_ok(te_query_of(TE_Q_FW_VERSION)->cmd, 4, r9b, 4) == 0, "reply 53 wrong");
    CHECK(te_resp_ok(te_query_of(TE_Q_RESOLUTION)->cmd, 6, r9b, 17) == 1, "reply 5b 9b");
    CHECK(te_resp_ok(rom, 4, r95, 4) == 1, "reply 96 95");
    CHECK(te_resp_ok(te_cmd_sleep, 4, r52, 4) == -1, "reply write command");
    CHECK(te_resp_ok(te_query_of(TE_Q_FW_VERSION)->cmd, 4, r52, 0) == 0, "reply empty");
    CHECK(te_resp_ok(te_query_of(TE_Q_FW_VERSION)->cmd, 4, r52, 1) == 0, "reply one byte");
    CHECK(te_query_reply_ok(te_query_of(TE_Q_FW_VERSION), r52, 4) == 1, "reply exact length");
    CHECK(te_query_reply_ok(te_query_of(TE_Q_OSR), r52, 4) == 0, "reply short of resp_len");
    CHECK(te_query_reply_ok(te_query_of(TE_Q_FW_VERSION), r9b, 4) == 0 &&
          te_query_reply_ok(NULL, r52, 4) == 0, "reply wrong header or no query");

    CHECK(te_version(r52) == 0x1234, "version parse");
    CHECK(!te_hw_version_ok(te_version(ffff)) && te_hw_version_ok(0x0000), "version hw ffff");
    CHECK(!te_fw_version_ok(te_version(ffff)) && !te_fw_version_ok(te_version(zero)) && te_fw_version_ok(1),
          "version fw 0 and ffff");

    te_info_init(&inf);
    te_info_bc(&inf, r52);
    CHECK(inf.bc_version == 0x12 && inf.iap_version == 0x34, "version bc and iap");
    te_info_test(&inf, r52);
    CHECK(inf.test_version == 0x12 && inf.solution_version == 0x34, "version test and solution");
}

static void test_info(void)
{
    tw_u8 res[17], osr[17], scan[17], drive[17], xs[4], ys[4];
    struct te_info inf;

    memset(res, 0, sizeof(res));
    memset(osr, 0, sizeof(osr));
    memset(scan, 0, sizeof(scan));
    memset(drive, 0, sizeof(drive));
    res[0] = 0x9B;
    res[2] = 10; res[6] = 5; res[10] = 1;          /* 16 rows */
    res[3] = 8; res[7] = 1; res[11] = 0;           /* 9 columns */
    res[16] = 7;
    osr[0] = 0x52; osr[3] = 64;
    scan[0] = 0x52; scan[2] = 0x00; scan[3] = 200;
    drive[0] = 0x52; drive[2] = 0x00; drive[3] = 100;
    te_info_init(&inf);
    CHECK(te_info_ekth(&inf, res, osr, scan, drive) == 1 && inf.valid && inf.x_max == 960 &&
          inf.y_max == 512 && inf.phy_x == 200 && inf.phy_y == 100 && inf.x_res == 5 && inf.y_res == 5 &&
          inf.major_res == 7, "info ekth");
    scan[2] = 0x01; scan[3] = 0x2C;                /* 300: big-endian */
    te_info_init(&inf);
    CHECK(te_info_ekth(&inf, res, osr, scan, drive) == 1 && inf.phy_x == 300 && inf.x_res == 3, "info ekth big-endian size");
    scan[2] = 0; scan[3] = 0;
    te_info_init(&inf);
    CHECK(te_info_ekth(&inf, res, osr, scan, drive) == 1 && inf.x_res == 0 && inf.x_max == 960, "info ekth zero size");
    res[2] = res[6] = res[10] = 0;
    te_info_init(&inf);
    CHECK(te_info_ekth(&inf, res, osr, scan, drive) == 0 && !inf.valid && inf.x_max == 0 && inf.major_res == 7,
          "info ekth zero rows");
    res[2] = 10; osr[3] = 0;
    te_info_init(&inf);
    CHECK(te_info_ekth(&inf, res, osr, scan, drive) == 0 && !inf.valid, "info ekth zero osr");

    xs[0] = 0x52; xs[1] = 0x60; xs[2] = 0x34; xs[3] = 0x12;   /* 0x134 = 308 mm */
    ys[0] = 0x52; ys[1] = 0x63; ys[2] = 0xC8; ys[3] = 0x0F;   /* the low nibble is not size */
    te_info_init(&inf);
    CHECK(te_info_ektf(&inf, xs, ys) == 1 && inf.phy_x == 308 && inf.phy_y == 200 && inf.x_max == 2239 &&
          inf.y_max == 1407 && inf.x_res == 7 && inf.y_res == 7, "info ektf");
    xs[2] = 0; xs[3] = 0;
    te_info_init(&inf);
    CHECK(te_info_ektf(&inf, xs, ys) == 1 && inf.x_res == 0 && inf.y_res == 0, "info ektf zero size");
}

static void test_reports(void)
{
    struct te_state s;
    struct tw_frame f[4];
    tw_u8 b[TE_READ_SIZE];
    struct finger two[2] = { { 0, 0x123, 0x456, 77, 12 }, { 9, 0xFFF, 0x000, 200, 40 } };
    struct finger one[1] = { { 3, 480, 256, 10, 20 } };
    struct finger three[3] = { { 0, 100, 100, 1, 1 }, { 1, 200, 200, 2, 2 }, { 2, 300, 300, 3, 3 } };
    int n, k;

    /* a single packet, 12-bit position, slots 0 and 9 (bit 9 in byte 2 bit 5) */
    te_reset(&s, TE_EKTH3500, 0, 0);
    memset(b, 0, sizeof(b));
    b[0] = 0x62; b[1] = 0; b[2] = 55;
    packet(b + 4, 55, two, 2, 2, 1);
    n = te_input(&s, b, sizeof(b), f, 4);
    k = contact(&f[0], 0);
    CHECK(n == 1 && f[0].app == TW_APP_TOUCHSCREEN && f[0].n == 2 && k >= 0 &&
          f[0].c[k].flags == (TW_CF_TIP | TW_CF_RANGE) && f[0].c[k].x == norm(0x123, 0xFFF) &&
          f[0].c[k].y == norm(0x456, 0xFFF), "elan single down");
    k = contact(&f[0], 9);
    CHECK(k >= 0 && f[0].c[k].x == 65535u && f[0].c[k].y == 0 && s.rawx[9] == 0xFFF && s.pressure[9] == 200 &&
          s.width[9] == 40 && s.pressure[0] == 77 && s.width[0] == 12, "elan 12-bit position");
    CHECK(s.packets == 1 && f[0].c[0].w == 0 && f[0].c[0].h == 0, "elan pressure and width kept in state");

    /* the panel range from the info queries */
    te_reset(&s, TE_EKTH3500, 960, 512);
    packet(b + 4, 55, one, 1, 1, 1);
    n = te_input(&s, b, 4 + 55, f, 4);
    CHECK(n == 1 && f[0].n == 1 && f[0].c[0].id == 3 && f[0].c[0].x == norm(480, 960) &&
          f[0].c[0].y == norm(256, 512), "elan range scaling");

    /* a lift: an empty mask gives an empty frame */
    packet(b + 4, 55, one, 0, 0, 1);
    n = te_input(&s, b, 4 + 55, f, 4);
    CHECK(n == 1 && f[0].n == 0, "elan lift");

    /* a palm */
    packet(b + 4, 55, one, 1, 1, 0);
    n = te_input(&s, b, 4 + 55, f, 4);
    CHECK(n == 1 && f[0].n == 1 && (f[0].c[0].flags & TW_CF_NOCONF) && (f[0].c[0].flags & TW_CF_TIP) && s.palm,
          "elan palm");

    /* the count ends the walk before the mask does */
    te_reset(&s, TE_EKTH3500, 0, 0);
    packet(b + 4, 55, three, 3, 2, 1);
    n = te_input(&s, b, 4 + 55, f, 4);
    CHECK(n == 1 && f[0].n == 2 && contact(&f[0], 2) < 0, "elan count limits the slots");

    /* a bad checksum, and a good checksum on a packet of another type */
    packet(b + 4, 55, one, 1, 1, 1);
    b[4 + 34] ^= 1;
    n = te_input(&s, b, 4 + 55, f, 4);
    CHECK(n == 0 && s.bad_checksum == 1, "elan bad checksum");
    packet(b + 4, 55, one, 1, 1, 1);
    b[4] = 0x61;
    b[4 + 34] = (tw_u8)(b[4 + 34] - 1);
    n = te_input(&s, b, 4 + 55, f, 4);
    CHECK(n == 0 && s.bad_type == 1, "elan packet type");

    /* truncated reads */
    packet(b + 4, 55, one, 1, 1, 1);
    CHECK(te_input(&s, b, 4 + 54, f, 4) == 0 && s.truncated == 1, "elan truncated single");
    CHECK(te_input(&s, b, 3, f, 4) == 0 && s.truncated == 2, "elan truncated header");
    b[2] = 54;
    CHECK(te_input(&s, b, sizeof(b), f, 4) == 0 && s.bad_length == 1, "elan single unknown length");
    b[2] = 40;
    CHECK(te_input(&s, b, sizeof(b), f, 4) == 0 && s.bad_length == 2, "elan single old length on ekth");
    b[2] = 55;

    /* normal: three packets in one read */
    te_reset(&s, TE_EKTH3500, 0, 0);
    memset(b, 0, sizeof(b));
    b[0] = 0x63; b[1] = 3; b[2] = 165;
    packet(b + 4, 55, &three[0], 1, 1, 1);
    packet(b + 4 + 55, 55, &three[1], 1, 1, 1);
    packet(b + 4 + 110, 55, &three[2], 1, 1, 1);
    n = te_input(&s, b, sizeof(b), f, 4);
    CHECK(n == 3 && f[0].c[0].id == 0 && f[1].c[0].id == 1 && f[2].c[0].id == 2 && s.packets == 3,
          "elan normal three packets");
    n = te_input(&s, b, sizeof(b), f, 2);
    CHECK(n == 2 && s.lost == 1, "elan frames that do not fit");
    n = te_input(&s, b, 4 + 110 + 10, f, 4);
    CHECK(n == 2 && s.truncated == 1, "elan normal truncated");
    b[1] = 0;
    CHECK(te_input(&s, b, sizeof(b), f, 4) == 0 && s.bad_count == 1, "elan bad count 0");
    b[1] = 4; b[2] = 220;
    CHECK(te_input(&s, b, sizeof(b), f, 4) == 0 && s.bad_count == 2, "elan bad count 4");
    b[1] = 2; b[2] = 80;
    CHECK(te_input(&s, b, sizeof(b), f, 4) == 0 && s.bad_length == 1, "elan old length on ekth");

    /* normal2: skipped on EKTH3500, normal on EKTF3624 */
    b[0] = 0x66; b[1] = 1; b[2] = 55;
    packet(b + 4, 55, one, 1, 1, 1);
    CHECK(te_input(&s, b, sizeof(b), f, 4) == 0 && s.skipped == 1, "elan normal2 on ekth");
    te_reset(&s, TE_EKTF3624, 2239, 1407);
    n = te_input(&s, b, sizeof(b), f, 4);
    CHECK(n == 1 && f[0].c[0].id == 3 && f[0].c[0].x == norm(480, 2239), "elan normal2 on ektf");

    /* the old EKTF3624 format: 4-bit widths, two per byte, used as pressure too */
    b[0] = 0x63; b[1] = 2; b[2] = 80;
    packet(b + 4, 40, &three[0], 2, 2, 1);
    b[4 + 35] = 0xAB;                               /* slot 0: A, slot 1: B */
    b[4 + 34] = 0;
    { int i; tw_u8 sum = 0; for (i = 0; i < 34; i++) sum = (tw_u8)(sum + b[4 + i]); b[4 + 34] = sum; }
    packet(b + 4 + 40, 40, &three[2], 1, 1, 1);
    b[4 + 40 + 36] = 0x00;                          /* slot 2: 0, kept nonzero (w |= !w) */
    n = te_input(&s, b, 4 + 80, f, 4);
    CHECK(n == 2 && f[0].n == 2 && s.width[0] == 0xAA && s.pressure[0] == 0xAA && s.width[1] == 0xBB &&
          s.width[2] == 1, "elan old format widths");

    /* wait: everything but a normal header is skipped, then normal goes on */
    te_reset(&s, TE_EKTH3500, 0, 0);
    memcpy(b, te_wait, 4);
    CHECK(te_input(&s, b, 4, f, 4) == 0 && s.wait_queue == 1, "elan wait packet");
    b[0] = 0x62; b[1] = 0; b[2] = 55;
    packet(b + 4, 55, one, 1, 1, 1);
    CHECK(te_input(&s, b, sizeof(b), f, 4) == 0 && s.skipped == 1 && s.wait_queue == 1,
          "elan wait skips until normal");
    b[0] = 0x63; b[1] = 1; b[2] = 55;
    CHECK(te_input(&s, b, sizeof(b), f, 4) == 1 && s.wait_queue == 0, "elan queue header normal");
    memcpy(b, te_wait, 4);
    b[3] = 0x65;
    CHECK(te_input(&s, b, 4, f, 4) == 0 && s.bad_wait == 1 && s.wait_queue == 0, "elan invalid wait packet");
    memcpy(b, te_wait, 4);
    te_input(&s, b, 4, f, 4);
    te_resume(&s);
    CHECK(s.wait_queue == 0, "elan resume clears the wait state");

    /* hello, late replies and unknown types */
    memcpy(b, te_hello, 4);
    CHECK(te_input(&s, b, 4, f, 4) == 0 && s.skipped == 2, "elan hello in the stream");
    b[0] = 0x52;
    CHECK(te_input(&s, b, 4, f, 4) == 0 && s.skipped == 3, "elan late reply");
    b[0] = 0x99;
    CHECK(te_input(&s, b, 4, f, 4) == 0 && s.unknown == 1, "elan unknown packet");
    CHECK(te_input(&s, NULL, 4, f, 4) == 0, "elan null read");
}

int main(void)
{
    test_start();
    test_queries();
    test_info();
    test_reports();
    printf("%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
