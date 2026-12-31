/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Live input data, record 0047: the block, the window in which data is
 * collected, the periods, and what a keyboard gives. */
#include <stdio.h>
#include <string.h>

#include "rdchlive.h"

#define CHECK(expr) do { \
    if (!(expr)) { \
        printf("  line %d: %s\n", __LINE__, #expr); \
        return 0; \
    } \
} while (0)

static rdch_u8 block[RDCH_LV_MAX_BLOCK + 8], grown[2 * RDCH_LV_MAX_BLOCK];
static struct rdch_live_row rows[RDCH_LV_MAX_ROWS + 1], got;

static rdch_u32 u32at(const rdch_u8 *p)
{
    return (rdch_u32)p[0] | ((rdch_u32)p[1] << 8) | ((rdch_u32)p[2] << 16) | ((rdch_u32)p[3] << 24);
}

static unsigned u16at(const rdch_u8 *p) { return p[0] | (unsigned)p[1] << 8; }

static int idle(void)
{
    struct rdch_live_arm arm;
    struct rdch_live_data d;

    memset(&arm, 0, sizeof(arm));
    memset(&d, 0, sizeof(d));
    CHECK(!RDCH_LIVE_ON(&arm));
    rdch_live_ask(&arm, 5000, 7);
    CHECK(RDCH_LIVE_ON(&arm) && arm.period == 1);
    rdch_live_touch(&arm, &d, 5999, 1);
    CHECK(d.events == 1 && RDCH_LIVE_ON(&arm));
    /* a second after the last request nothing is taken, and the flag falls */
    rdch_live_touch(&arm, &d, 6000, 0);
    CHECK(d.events == 1 && d.fingers == 1 && !RDCH_LIVE_ON(&arm));
    /* a clock read just before the request */
    rdch_live_ask(&arm, 9000, 7);
    rdch_live_touch(&arm, &d, 8999, 1);
    CHECK(d.events == 1 && d.last_ms == 8999);
    return 1;
}

static int periods(void)
{
    struct rdch_live_arm arm;
    struct rdch_live_data d;

    memset(&arm, 0, sizeof(arm));
    memset(&d, 0, sizeof(d));
    rdch_live_ask(&arm, 0xfffffff0UL, 1);
    rdch_live_pointer(&arm, &d, 0xfffffff8UL, 1, 5, -3, 1, 0);
    rdch_live_ask(&arm, 40, 1);             /* the clock begins again */
    CHECK(arm.period == 1);
    rdch_live_row(&got, 1, 1, RDCH_LV_KIND_MOUSE, 1);
    rdch_live_fill(&got, &arm, &d, 40);
    CHECK((got.flags & RDCH_LV_S_DATA) && got.events == 1 && got.sum_x == 5 && got.age_ms == 48);
    /* another session at the console: nothing of the first one's */
    rdch_live_ask(&arm, 80, 2);
    CHECK(arm.period == 2);
    rdch_live_row(&got, 1, 1, RDCH_LV_KIND_MOUSE, 1);
    rdch_live_fill(&got, &arm, &d, 80);
    CHECK(!(got.flags & RDCH_LV_S_DATA) && !got.events && !got.sum_x && got.age_ms == RDCH_LV_AGE_UNKNOWN);
    rdch_live_pointer(&arm, &d, 90, 0, 1, 1, 0, 0);
    CHECK(d.events == 1 && d.sum_x == 1);
    /* a pause */
    rdch_live_ask(&arm, 80 + RDCH_LV_WINDOW_MS, 2);
    CHECK(arm.period == 3);
    arm.period = 0xffffffffUL;
    rdch_live_ask(&arm, 80 + 3 * RDCH_LV_WINDOW_MS, 2);
    CHECK(arm.period == 1);
    return 1;
}

static int counters(void)
{
    struct rdch_live_arm arm;
    struct rdch_live_data d;

    memset(&arm, 0, sizeof(arm));
    memset(&d, 0, sizeof(d));
    rdch_live_ask(&arm, 100, 1);
    rdch_live_pointer(&arm, &d, 101, 3, 2, 3, 0, 0);
    rdch_live_pointer(&arm, &d, 102, 1, 2, 3, -1, 2);
    rdch_live_pointer(&arm, &d, 103, 1 | 16, -9, 0, -1, 2);
    rdch_live_touch(&arm, &d, 104, 1);
    rdch_live_touch(&arm, &d, 105, 2);
    rdch_live_touch(&arm, &d, 106, 0);
    rdch_live_touch(&arm, &d, 107, 0);
    rdch_live_input(&arm, &d, 108);
    d.sum_y = 0x7fffffffL;
    rdch_live_pointer(&arm, &d, 109, 0, 0, 1, 0, 0);
    rdch_live_row(&got, 3, 4, RDCH_LV_KIND_PAD, 0);
    rdch_live_fill(&got, &arm, &d, 100);    /* the clock read before the lock */
    CHECK(got.presses[0] == 1 && got.presses[1] == 1 && !got.presses[2] && got.presses[4] == 1);
    CHECK(got.touches == 1 && got.lifts == 1 && got.events == 9 && got.sum_x == -5);
    CHECK(got.wheel == -2 && got.pan == 4 && got.dx == 0 && got.dy == 1 && got.age_ms == 0);
    CHECK(got.sum_y == (rdch_i32)0x80000000UL && !got.sent_buttons && got.flags == RDCH_LV_S_DATA);
    return 1;
}

static int keyboard(void)
{
    struct rdch_live_arm arm;
    struct rdch_live_data d, e;
    rdch_u32 n, size;
    unsigned i;

    memset(&arm, 0, sizeof(arm));
    memset(&d, 0, sizeof(d));
    memset(&e, 0, sizeof(e));
    rdch_live_ask(&arm, 1000, 1);
    /* one key, and nine in the same quarter of a second, are the same */
    rdch_live_key(&arm, &d, 1000);
    for (i = 0; i < 9; i++) rdch_live_key(&arm, &e, 1000 + i * 27);
    rdch_live_row(&rows[0], RDCH_LV_ID_KEYBOARD, 1, RDCH_LV_KIND_KEYBOARD, 1);
    rdch_live_fill(&rows[0], &arm, &d, 1240);
    n = rdch_live_answer(rows, 1, &arm, 1240, block, sizeof(block));
    CHECK(n == RDCH_LV_HEADER_SIZE + RDCH_LV_ENTRY_SIZE);
    rdch_live_row(&rows[0], RDCH_LV_ID_KEYBOARD, 1, RDCH_LV_KIND_KEYBOARD, 1);
    rdch_live_fill(&rows[0], &arm, &e, 1240);
    CHECK(rdch_live_answer(rows, 1, &arm, 1240, grown, sizeof(grown)) == n && !memcmp(block, grown, n));
    CHECK(!rows[0].events && !(rows[0].flags & RDCH_LV_S_DATA));        /* the step is not over */
    rdch_live_key(&arm, &e, 1250);
    CHECK(e.events == 2);
    /* when in the step it came is not told, at whatever moment a program reads */
    memset(&d, 0, sizeof(d));
    memset(&e, 0, sizeof(e));
    rdch_live_key(&arm, &d, 1501);
    for (i = 1501; i < 1900; i++) {
        if (i == 1749) rdch_live_key(&arm, &e, i);
        rdch_live_row(&rows[0], RDCH_LV_ID_KEYBOARD, 1, RDCH_LV_KIND_KEYBOARD, 1);
        rdch_live_row(&rows[1], RDCH_LV_ID_KEYBOARD, 1, RDCH_LV_KIND_KEYBOARD, 1);
        rdch_live_fill(&rows[0], &arm, &d, i);
        rdch_live_fill(&rows[1], &arm, &e, i);
        CHECK(rows[0].events == (i >= 1750) && !memcmp(&rows[0], &rows[1], sizeof(rows[0])));
    }
    /* a producer that filled in more than the count gives the count alone */
    memset(&rows[0], 0x5a, sizeof(rows[0]));
    rows[0].id = RDCH_LV_ID_KEYBOARD;
    rows[0].generation = 1;
    rows[0].kind = RDCH_LV_KIND_KEYBOARD;
    rows[0].flags = 0xffffffffUL;
    rows[0].events = 77;
    size = rdch_live_answer(rows, 1, &arm, 1240, block, sizeof(block));
    CHECK(size == n && rdch_live_read(&got, block, size, 0));
    CHECK(got.events == 77 && got.flags == (RDCH_LV_S_ENABLED | RDCH_LV_S_DATA) && !got.contacts);
    for (i = 10; i < RDCH_LV_ENTRY_SIZE; i++) {
        unsigned v = block[RDCH_LV_HEADER_SIZE + i];

        if ((i >= 12 && i < 16) || (i >= 28 && i < 32)) continue;
        CHECK(v == ((i >= 32 && i < 36) || i == 118 || i == 119 ? 0xffU : 0U));
    }
    return 1;
}

static void full_row(struct rdch_live_row *r)
{
    unsigned i;

    rdch_live_row(r, 0x01020304UL, 0x11121314UL, RDCH_LV_KIND_SCREEN, 1);
    r->flags |= RDCH_LV_S_CONTACTS | RDCH_LV_S_RANGE;
    r->contacts = 10;
    r->fingers = 11;
    r->max_contacts = 12;
    r->hw_buttons = 0x21222324UL;
    r->sent_buttons = 0x31323334UL;
    r->events = 0x41424344UL;
    r->age_ms = 0x51525354UL;
    r->touches = 0x61626364UL;
    r->lifts = 0x71727374UL;
    for (i = 0; i < 5; i++) r->presses[i] = (rdch_u16)(0x8100 + i);
    r->gesture = 0x9192;
    r->gesture_seq = 0x9394;
    r->pressure_max = 0x9596;
    r->width_mm10 = 0x9798;
    r->height_mm10 = 0x999a;
    r->x_min = -1;
    r->x_max = 0x0a0b0c0dL;
    r->y_min = -2;
    r->y_max = 0x1a1b1c1dL;
    r->dx = -3;
    r->dy = 4;
    r->sum_x = -5;
    r->sum_y = 6;
    r->wheel = -7;
    r->pan = 8;
    for (i = 0; i < RDCH_LV_AXES; i++) r->axes[i] = (rdch_u16)(0xa100 + i);
    r->axis_mask = 0x3f;
    r->pov = 9000;
    for (i = 0; i < 10; i++) {
        r->c[i].x = -(rdch_i32)i;
        r->c[i].y = 1000 + (rdch_i32)i;
        r->c[i].screen_x = (rdch_u16)(0xb000 + i);
        r->c[i].screen_y = (rdch_u16)(0xb100 + i);
        r->c[i].width = (rdch_u16)(0xb200 + i);
        r->c[i].height = (rdch_u16)(0xb300 + i);
        r->c[i].pressure = (rdch_u16)(0xb400 + i);
        r->c[i].id = (rdch_u16)(0xb500 + i);
        r->c[i].flags = (rdch_u16)i;
    }
}

static int same_row(const struct rdch_live_row *a, const struct rdch_live_row *b)
{
    /* both begin all zero, padding included */
    return !memcmp(a, b, sizeof(*a));
}

static int layout(void)
{
    struct rdch_live_arm arm;
    struct rdch_live_head head;
    rdch_u32 n;
    const rdch_u8 *e = block + RDCH_LV_HEADER_SIZE;

    CHECK(RDCH_LV_ENTRY_SIZE == 368 && RDCH_LV_MAX_BLOCK == 5920);
    memset(&arm, 0, sizeof(arm));
    memset(block, 0xa5, sizeof(block));
    rdch_live_ask(&arm, 99, 1);
    full_row(&rows[0]);
    n = rdch_live_answer(rows, 1, &arm, 0x12345678UL, block, sizeof(block));
    CHECK(n == 400 && block[400] == 0xa5);
    CHECK(u16at(block) == 1 && u16at(block + 2) == 32 && u32at(block + 4) == 400);
    CHECK(u16at(block + 8) == 368 && u16at(block + 10) == 1 && u16at(block + 12) == 1);
    CHECK(u16at(block + 14) == 128 && u16at(block + 16) == 24 && !u16at(block + 18));
    CHECK(u32at(block + 20) == 1 && u32at(block + 24) == 0x12345678UL && !u32at(block + 28));
    CHECK(u32at(e) == 0x01020304UL && u16at(e + 8) == 2 && u16at(e + 10) == 10 && u16at(e + 16) == 11);
    CHECK(u32at(e + 20) == 0x21222324UL && u32at(e + 24) == 0x31323334UL && u32at(e + 36) == 0x61626364UL);
    CHECK(u16at(e + 44) == 0x8100 && u16at(e + 54) == 0x9192 && u32at(e + 64) == 0xffffffffUL);
    CHECK(u32at(e + 100) == 8 && u16at(e + 104) == 0xa100 && u16at(e + 118) == 9000 && !u32at(e + 124));
    CHECK(u32at(e + 128 + 24) == 0xffffffffUL && u16at(e + 128 + 24 + 20) == 1 && !u16at(e + 128 + 22));
    CHECK(rdch_live_head(&head, block, n) && head.count == 1 && head.period == 1 && head.now_ms == 0x12345678UL);
    CHECK(rdch_live_read(&got, block, n, 0) && same_row(&got, &rows[0]));
    CHECK(!rdch_live_read(&got, block, n, 1));
    return 1;
}

static int sizes(void)
{
    struct rdch_live_arm arm;
    struct rdch_live_head head;
    unsigned i;

    memset(&arm, 0, sizeof(arm));
    for (i = 0; i <= RDCH_LV_MAX_ROWS; i++) rdch_live_row(&rows[i], i + 1, 1, RDCH_LV_KIND_MOUSE, 1);
    memset(block, 0xa5, sizeof(block));
    CHECK(!rdch_live_answer(rows, 1, &arm, 0, block, 31) && block[0] == 0xa5);
    CHECK(rdch_live_answer(rows, 2, &arm, 0, block, 32 + 2 * 368 - 1) == 32 && block[32] == 0xa5);
    CHECK(!rdch_live_head(&head, block, 32) && head.total == 32 + 2 * 368 && head.count == 2);
    CHECK(rdch_live_answer(rows, 17, &arm, 0, block, sizeof(block)) == RDCH_LV_MAX_BLOCK);
    CHECK((u16at(block + 12) & RDCH_LV_F_OVERFLOW) && u16at(block + 10) == 16);
    CHECK(rdch_live_answer(rows, 0, &arm, 0, block, 32) == 32 && rdch_live_head(&head, block, 32) && !head.count);
    CHECK(!rdch_live_withheld(block, 31) && rdch_live_withheld(block, 400) == 32);
    CHECK(rdch_live_head(&head, block, 32) && (head.flags & RDCH_LV_F_WITHHELD) && !head.count && !head.period);
    return 1;
}

static void put(rdch_u8 *p, unsigned v)
{
    p[0] = (rdch_u8)v;
    p[1] = (rdch_u8)(v >> 8);
}

static int forward(void)
{
    struct rdch_live_arm arm;
    struct rdch_live_head head;
    rdch_u32 n, at;
    unsigned i;

    memset(&arm, 0, sizeof(arm));
    full_row(&rows[0]);
    full_row(&rows[1]);
    rows[1].kind = RDCH_LV_KIND_PEN;
    n = rdch_live_answer(rows, 2, &arm, 0, block, sizeof(block));
    /* a later driver: header 40, fixed part 132, contacts of 28, 12 of them */
    memset(grown, 0xee, sizeof(grown));
    memcpy(grown, block, 32);
    put(grown + 2, 40);
    put(grown + 8, 132 + 12 * 28);
    put(grown + 14, 132);
    put(grown + 16, 28);
    at = 40;
    for (i = 0; i < 2; i++, at += 132 + 12 * 28) {
        unsigned k;

        memcpy(grown + at, block + 32 + i * 368, 128);
        put(grown + at + 10, 12);
        for (k = 0; k < 10; k++) memcpy(grown + at + 132 + k * 28, block + 32 + i * 368 + 128 + k * 24, 24);
    }
    put(grown + 4, at);
    CHECK(rdch_live_head(&head, grown, at) && head.count == 2);
    CHECK(rdch_live_read(&got, grown, at, 0) && same_row(&got, &rows[0]));
    CHECK(rdch_live_read(&got, grown, at, 1) && same_row(&got, &rows[1]));
    put(grown + 40 + 8, 9);                 /* a kind of a later driver */
    CHECK(!rdch_live_read(&got, grown, at, 0) && !got.id && rdch_live_read(&got, grown, at, 1));
    put(grown + 40 + 8, 4);
    CHECK(!rdch_live_read(&got, grown, at, 0));
    (void)n;
    return 1;
}

static int malformed(void)
{
    static const struct { unsigned at, value; } bad[] = {
        { 0, 2 }, { 2, 28 }, { 2, 34 }, { 8, 364 }, { 8, 100 }, { 10, 2 }, { 12, 0 }, { 14, 120 },
        { 14, 372 }, { 14, 130 }, { 16, 20 }, { 16, 26 }, { 32 + 8, 0 }, { 32 + 10, 11 }
    };
    struct rdch_live_arm arm;
    rdch_u32 n;
    unsigned i;

    memset(&arm, 0, sizeof(arm));
    full_row(&rows[0]);
    n = rdch_live_answer(rows, 1, &arm, 0, block, sizeof(block));
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        memcpy(grown, block, n);
        put(grown + bad[i].at, bad[i].value);
        if (rdch_live_read(&got, grown, n, 0)) {
            printf("  malformed %u taken\n", i);
            return 0;
        }
    }
    CHECK(!rdch_live_read(&got, block, n - 1, 0) && !rdch_live_read(&got, NULL, n, 0));
    memcpy(grown, block, n);
    memset(grown + 32, 0, 4);
    CHECK(!rdch_live_read(&got, grown, n, 0));
    memcpy(grown, block, n);
    memset(grown + 36, 0, 4);
    CHECK(!rdch_live_read(&got, grown, n, 0));
    return 1;
}

int main(void)
{
    static const struct { const char *name; int (*run)(void); } tests[] = {
        { "collected only while asked", idle }, { "periods and sessions", periods },
        { "counters", counters }, { "keyboard gives a count alone", keyboard }, { "layout", layout },
        { "sizes", sizes }, { "later drivers", forward }, { "malformed blocks", malformed }
    };
    unsigned i;
    int failed = 0;

    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int ok = tests[i].run();

        printf("%s %s\n", ok ? "PASS" : "FAIL", tests[i].name);
        if (!ok) failed = 1;
    }
    return failed;
}
