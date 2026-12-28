/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>

#include "rdchstat.h"

#define CHECK(expr) do { \
    if (!(expr)) { \
        printf("  line %d: %s\n", __LINE__, #expr); \
        return 0; \
    } \
} while (0)

static const rdch_u8 empty[] = {
    1, 0, 16, 0, 16, 0, 24, 0, 3, 0, 0, 0, 1, 0, 0, 0
};

static const rdch_u8 pair[] = {
    1, 0, 16, 0, 64, 0, 24, 0, 3, 0, 2, 0, 2, 0, 0, 0,
    0x78, 0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x89, 2, 0, 0, 0,
    0xff, 0, 0, 0, 0xfd, 2, 0, 0, 1, 0, 0x7f, 0,
    0x78, 0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x89, 3, 0, 0, 0,
    0x09, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0x08, 0
};

static const struct rdch_st_row screen = {
    0x12345678UL, 0x89abcdefUL, 2, 0xffUL, 0x2fdUL, 1, 0, 0x7f
};
static const struct rdch_st_row pen = {
    0x12345678UL, 0x89abcdefUL, 3, 0x09UL, 0, 0, 1, 0x08
};

static rdch_u32 get32(const rdch_u8 *p)
{
    return (rdch_u32)p[0] | ((rdch_u32)p[1] << 8) |
           ((rdch_u32)p[2] << 16) | ((rdch_u32)p[3] << 24);
}

static int empty_layout(void)
{
    struct rdch_st_state s;
    rdch_u8 out[17];

    memset(out, 0xa5, sizeof(out));
    rdch_st_init(&s, 0xffffU);
    CHECK(rdch_st_answer(&s, 1, out, sizeof(out)) == sizeof(empty));
    CHECK(memcmp(out, empty, sizeof(empty)) == 0 && out[16] == 0xa5);
    CHECK(rdch_st_answer(&s, 0, out, sizeof(out)) == sizeof(empty));
    CHECK(out[8] == 7 && get32(out + 12) == 0x80000001UL);
    return 1;
}

static int pair_layout(void)
{
    struct rdch_st_state s;
    struct rdch_st_row rows[2];
    rdch_u8 out[65];

    memset(out, 0xa5, sizeof(out));
    rdch_st_init(&s, 2);
    rows[0] = pen;
    rows[1] = screen;
    CHECK(rdch_st_update(&s, rows, 2) == 0);
    CHECK(rows[0].kind == 2 && rows[1].kind == 3);
    CHECK(rdch_st_answer(&s, 1, out, sizeof(out)) == sizeof(pair));
    CHECK(memcmp(out, pair, sizeof(pair)) == 0 && out[64] == 0xa5);
    return 1;
}

static int rejects(struct rdch_st_row row, int expected)
{
    struct rdch_st_state s;
    struct rdch_st_row rows[2];
    rdch_u8 before[2][64], after[64];
    int active;

    rdch_st_init(&s, 0);
    rows[0] = screen;
    rows[1] = pen;
    CHECK(rdch_st_update(&s, rows, 2) == 0);
    for (active = 0; active <= 1; ++active)
        CHECK(rdch_st_answer(&s, active, before[active], 64) == 64);
    rows[0] = row;
    rows[1] = screen;
    CHECK(rdch_st_update(&s, rows, 2) == expected);
    for (active = 0; active <= 1; ++active) {
        CHECK(rdch_st_answer(&s, active, after, 64) == 64);
        CHECK(memcmp(before[active], after, 64) == 0);
    }
    return 1;
}

static int overflow_and_capacity(void)
{
    struct rdch_st_state s;
    struct rdch_st_row rows[33];
    rdch_u8 full[785], out[785];
    unsigned i, capacity;
    int active;

    rdch_st_init(&s, 0);
    for (i = 0; i < 33; ++i) {
        rows[i] = screen;
        rows[i].id = 33 - i;
    }
    CHECK(rdch_st_update(&s, rows + 1, 32) == 0);
    CHECK(rdch_st_answer(&s, 1, full, sizeof(full)) == 784);
    CHECK(full[8] == 1 && full[10] == 32 && full[11] == 0);
    CHECK(get32(full + 12) == 2);
    CHECK(rdch_st_update(&s, rows, 33) == 0);
    for (i = 0; i < 33; ++i)
        CHECK(rows[i].id == i + 1);
    for (active = 0; active <= 1; ++active) {
        memset(full, 0xa5, sizeof(full));
        CHECK(rdch_st_answer(&s, active, full, sizeof(full)) == 784);
        CHECK(full[4] == 0x10 && full[5] == 3 && full[10] == 32);
        CHECK(full[8] == (active ? 9 : 13) && get32(full + 12) == (active ? 3UL : 0x80000003UL));
        CHECK(full[784] == 0xa5);
        for (i = 0; i < 32; ++i)
            CHECK(get32(full + 16 + 24 * i) == i + 1);

        for (capacity = 0; capacity < 784; ++capacity) {
            memset(out, 0xa5, sizeof(out));
            if (capacity < 16) {
                CHECK(rdch_st_answer(&s, active, out, capacity) == 0);
                CHECK(out[0] == 0xa5);
            } else {
                CHECK(rdch_st_answer(&s, active, out, capacity) == 16);
                CHECK(memcmp(out, full, 16) == 0 && out[16] == 0xa5);
            }
        }
    }
    rows[32].generation = 0;
    CHECK(rdch_st_update(&s, rows, 33) == RDCH_ST_E_GENERATION);
    rows[32].generation = 42;
    CHECK(rdch_st_update(&s, rows, 33) == 0);
    CHECK(rdch_st_answer(&s, 1, out, sizeof(out)) == 784);
    CHECK(memcmp(out, full, 784) == 0);
    CHECK(rdch_st_update(&s, rows, 32) == 0);
    CHECK(rdch_st_answer(&s, 1, out, sizeof(out)) == 784);
    CHECK(out[8] == 1 && get32(out + 12) == 4);
    return 1;
}

static int views_and_revisions(void)
{
    struct rdch_st_state s;
    struct rdch_st_row row = screen;
    rdch_u8 full[40], withheld[40], out[40];

    rdch_st_init(&s, 0);
    CHECK(rdch_st_update(&s, &row, 1) == 0);
    CHECK(rdch_st_answer(&s, 1, full, 40) == 40);
    CHECK(rdch_st_answer(&s, 0, withheld, 40) == 40);
    CHECK(full[8] == 1 && get32(full + 12) == 2);
    CHECK(withheld[8] == 5 && get32(withheld + 12) == 0x80000002UL);
    CHECK(get32(full + 28) == 0xff && get32(withheld + 28) == 0xf3);

    row.state ^= 4;
    CHECK(rdch_st_update(&s, &row, 1) == 0);
    CHECK(rdch_st_answer(&s, 1, out, 40) == 40);
    CHECK(get32(out + 12) == 3 && get32(out + 28) == 0xfb);
    CHECK(rdch_st_answer(&s, 0, out, 40) == 40);
    CHECK(memcmp(out, withheld, 40) == 0);

    row.state ^= 8;
    CHECK(rdch_st_update(&s, &row, 1) == 0);
    CHECK(rdch_st_answer(&s, 1, out, 40) == 40);
    CHECK(get32(out + 12) == 4 && get32(out + 28) == 0xf3);
    CHECK(rdch_st_answer(&s, 0, out, 40) == 40);
    CHECK(memcmp(out, withheld, 40) == 0);
    CHECK(rdch_st_answer(&s, 1, full, 40) == 40);
    CHECK(memcmp(full + 16, out + 16, 24) == 0);
    CHECK(get32(full + 12) != get32(out + 12));

    row.state ^= 2;
    CHECK(rdch_st_update(&s, &row, 1) == 0);
    CHECK(rdch_st_answer(&s, 1, out, 40) == 40);
    CHECK(get32(out + 12) == 5 && get32(out + 28) == 0xf1);
    CHECK(rdch_st_answer(&s, 0, out, 40) == 40);
    CHECK(get32(out + 12) == 0x80000003UL && get32(out + 28) == 0xf1);
    return 1;
}

static int wrap_and_remove(void)
{
    struct rdch_st_state s;
    struct rdch_st_row row = screen;
    rdch_u8 out[40];
    int active;

    rdch_st_init(&s, 0);
    s.revision = 0x7fffffffUL;
    s.withheld_revision = 0xffffffffUL;
    CHECK(rdch_st_update(&s, &row, 1) == 0);
    for (active = 0; active <= 1; ++active) {
        CHECK(rdch_st_answer(&s, active, out, 40) == 40);
        CHECK(get32(out + 12) == (active ? 1UL : 0x80000001UL));
    }
    CHECK(rdch_st_update(&s, NULL, 0) == 0);
    CHECK(rdch_st_update(&s, NULL, 0) == 0);
    for (active = 0; active <= 1; ++active) {
        CHECK(rdch_st_answer(&s, active, out, 40) == 16);
        CHECK(out[4] == 16 && out[10] == 0 && get32(out + 12) == (active ? 2UL : 0x80000002UL));
    }
    return 1;
}

static int determinism(void)
{
    struct rdch_st_state a, b;
    struct rdch_st_row rows[2];
    rdch_u8 expected[64], out[64];
    int active;

    rdch_st_init(&a, 0);
    rdch_st_init(&b, 0);
    rows[0] = screen;
    rows[0].kind = 1;
    rows[0].fit_required = 0;
    rows[0].caps = 2;
    rows[1] = pen;
    rows[1].id = 1;
    rows[1].kind = 4;
    CHECK(rdch_st_update(&a, rows, 2) == 0);
    CHECK(rows[0].id == 1 && rows[1].kind == 1);
    CHECK(rdch_st_update(&b, rows, 2) == 0);
    CHECK(rdch_st_update(&b, rows, 2) == 0);
    for (active = 0; active <= 1; ++active) {
        CHECK(rdch_st_answer(&a, active, expected, 64) == 64);
        CHECK(rdch_st_answer(&b, active, out, 64) == 64);
        CHECK(memcmp(out, expected, 64) == 0);
        CHECK(out[60] == 0 && out[61] == 0 && out[62] == 2);
    }
    return 1;
}

/* Record 0013, section 14.1: a pad and its stick share ID and generation. */
static int pad_and_stick(void)
{
    struct rdch_st_state s;
    struct rdch_st_row rows[2];
    rdch_u8 out[64];

    rdch_st_init(&s, 0);
    memset(rows, 0, sizeof(rows));
    rows[0].id = rows[1].id = 1;
    rows[0].generation = rows[1].generation = 7;
    rows[0].kind = RDCH_ST_KIND_STICK;
    rows[0].state = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED | RDCH_ST_S_TOUCHING;
    rows[1].kind = RDCH_ST_KIND_PAD;
    rows[1].state = RDCH_ST_S_PRESENT;
    CHECK(rdch_st_update(&s, rows, 2) == 0);
    CHECK(rows[0].kind == RDCH_ST_KIND_PAD && rows[1].kind == RDCH_ST_KIND_STICK);
    CHECK(rdch_st_answer(&s, 1, out, sizeof(out)) == 64);
    CHECK(out[24] == RDCH_ST_KIND_PAD && out[48] == RDCH_ST_KIND_STICK);
    CHECK(get32(out + 44) == 7 && out[52] == 7);
    CHECK(rdch_st_answer(&s, 0, out, sizeof(out)) == 64);
    CHECK(out[52] == 3);
    return 1;
}

static void put_row(rdch_u8 *p, rdch_u32 id, rdch_u16 kind, rdch_u32 state)
{
    memset(p, 0, 24);
    p[0] = (rdch_u8)id; p[1] = (rdch_u8)(id >> 8);
    p[2] = (rdch_u8)(id >> 16); p[3] = (rdch_u8)(id >> 24);
    p[4] = 1;
    p[8] = (rdch_u8)kind; p[9] = (rdch_u8)(kind >> 8);
    p[12] = (rdch_u8)state;
}

static unsigned block(rdch_u8 *out, unsigned count)
{
    unsigned size = 16 + 24 * count;
    memset(out, 0, 16);
    out[0] = 1; out[2] = 16; out[4] = (rdch_u8)size; out[5] = (rdch_u8)(size >> 8);
    out[6] = 24; out[8] = 1; out[10] = (rdch_u8)count; out[12] = 9;
    return size;
}

/* Section 14.2: unknown kinds are dropped after the structure checks. */
static int reader_rule(void)
{
    struct rdch_st_reply r;
    rdch_u8 b[16 + 24 * 4];
    unsigned size = block(b, 4);

    put_row(b + 16, 1, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED);
    put_row(b + 40, 1, RDCH_ST_KIND_STICK, RDCH_ST_S_PRESENT);
    put_row(b + 64, 1, 6, 0xffUL);
    put_row(b + 88, 2, 0x7fff, 0);
    b[88 + 20] = 9;
    CHECK(rdch_st_decode(&r, b, size) == 1);
    CHECK(r.count == 2 && r.rows[0].kind == RDCH_ST_KIND_PAD &&
          r.rows[1].kind == RDCH_ST_KIND_STICK);
    CHECK(r.unknown == 2 && r.unknown_id[0] == 1 && r.unknown_kind[0] == 6 &&
          r.unknown_id[1] == 2 && r.unknown_kind[1] == 0x7fff);
    /* An unknown row between known rows leaves them in order. */
    put_row(b + 88, 2, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT);
    CHECK(rdch_st_decode(&r, b, size) == 1 && r.count == 3 && r.unknown == 1 &&
          r.rows[2].id == 2 && r.rows[2].kind == RDCH_ST_KIND_SCREEN);
    /* A malformed unknown row after an eligible screen refuses the reply. */
    put_row(b + 64, 2, 6, 0);
    put_row(b + 88, 2, 9, 0);
    b[88 + 4] = 0;
    CHECK(rdch_st_decode(&r, b, size) == 0);
    put_row(b + 64, 1, 6, 0xffUL);
    put_row(b + 88, 2, 0x7fff, 0);
    b[88 + 20] = 9;
    CHECK(r.flags == 1 && r.revision == 9);

    /* Structure still applies to an unknown row. */
    b[64 + 4] = 0;
    CHECK(rdch_st_decode(&r, b, size) == 0 && r.count == 0 && r.unknown == 0);
    b[64 + 4] = 1;
    b[64 + 10] = 1;
    CHECK(rdch_st_decode(&r, b, size) == 0);
    b[64 + 10] = 0;
    put_row(b + 64, 1, 5, 0);
    CHECK(rdch_st_decode(&r, b, size) == 0);
    put_row(b + 64, 0, 6, 0);
    CHECK(rdch_st_decode(&r, b, size) == 0);
    put_row(b + 64, 3, 6, 0);
    CHECK(rdch_st_decode(&r, b, size) == 0);
    put_row(b + 64, 1, 6, 0);
    CHECK(rdch_st_decode(&r, b, size) == 1);

    /* Kind zero is malformed; a known row is still validated. */
    put_row(b + 16, 1, 0, 0);
    CHECK(rdch_st_decode(&r, b, size) == 0);
    put_row(b + 16, 1, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT);
    b[40 + 22] = 2;
    CHECK(rdch_st_decode(&r, b, size) == 0);
    b[40 + 22] = 0;

    /* Header checks are unchanged. */
    b[0] = 2;
    CHECK(rdch_st_decode(&r, b, size) == 0);
    b[0] = 1;
    CHECK(rdch_st_decode(&r, b, size - 1) == 0);
    b[8] = 0x11;
    CHECK(rdch_st_decode(&r, b, size) == 0);
    b[8] = 5;
    put_row(b + 40, 1, RDCH_ST_KIND_STICK, RDCH_ST_S_PRESENT | RDCH_ST_S_TOUCHING);
    CHECK(rdch_st_decode(&r, b, size) == 1 && r.rows[1].state == RDCH_ST_S_PRESENT);
    return 1;
}

static int stick_accepted(void)
{
    struct rdch_st_state s;
    struct rdch_st_row row;

    memset(&row, 0, sizeof(row));
    row.id = 1;
    row.generation = 1;
    row.kind = RDCH_ST_KIND_STICK;
    row.state = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED | RDCH_ST_S_TOUCHING |
                RDCH_ST_S_FAULT_OR_REFUSED | RDCH_ST_S_ACTIVITY_AVAILABLE;
    row.reason = RDCH_ST_R_DEVICE_FAULT;
    rdch_st_init(&s, 0);
    CHECK(rdch_st_update(&s, &row, 1) == 0);
    return 1;
}

static int failures;

static void report(const char *name, int passed)
{
    printf("%s %s\n", passed ? "PASS" : "FAIL", name);
    if (!passed)
        ++failures;
}

#define REJECT(field, value, error) do { \
    row = pen; \
    row.field = value; \
    report(#field " = " #value, rejects(row, RDCH_ST_E_##error)); \
} while (0)

int main(void)
{
    struct rdch_st_row row;

    report("empty layout", empty_layout());
    report("two-row layout and sort by kind", pair_layout());
    REJECT(id, 0, ID);
    REJECT(generation, 0, GENERATION);
    REJECT(kind, 0, KIND);
    REJECT(kind, RDCH_ST_KIND_LAST + 1, KIND);
    REJECT(kind, 2, DUPLICATE);
    REJECT(state, 0x100UL, STATE);
    REJECT(reason, 0x400UL, REASON);
    REJECT(reason, 2UL, REASON);
    REJECT(reason, RDCH_ST_R_DISPLAY_BINDING_MISMATCH, REASON);
    REJECT(caps, 0x80, CAPS);
    REJECT(fit_required, 2, BOOLEAN);
    REJECT(cal_valid, 2, BOOLEAN);

    row = pen;
    row.kind = 1;
    row.caps = 0;
    report("pad rejects calibration valid", rejects(row, RDCH_ST_E_PAD));
    row.cal_valid = 0;
    row.fit_required = 1;
    report("pad rejects fit required", rejects(row, RDCH_ST_E_PAD));
    row.fit_required = 0;
    row.caps = 3;
    report("pad rejects calibration capability", rejects(row, RDCH_ST_E_PAD));

    report("stick accepted", stick_accepted());
    row = pen;
    row.kind = RDCH_ST_KIND_STICK;
    row.state = RDCH_ST_S_PRESENT;
    row.cal_valid = 0;
    row.caps = RDCH_ST_CAP_MANUAL_PAD_TOGGLE;
    report("stick rejects capabilities", rejects(row, RDCH_ST_E_STICK));
    row.caps = 0;
    row.fit_required = 1;
    report("stick rejects fit required", rejects(row, RDCH_ST_E_STICK));
    row.fit_required = 0;
    row.cal_valid = 1;
    report("stick rejects calibration valid", rejects(row, RDCH_ST_E_STICK));
    row.cal_valid = 0;
    row.state = RDCH_ST_S_PRESENT | RDCH_ST_S_PEN_IN_RANGE;
    report("stick rejects pen in range", rejects(row, RDCH_ST_E_STICK));
    row.state = RDCH_ST_S_PRESENT | RDCH_ST_S_CALIBRATING;
    report("stick rejects calibrating", rejects(row, RDCH_ST_E_STICK));
    row.state = RDCH_ST_S_PRESENT | RDCH_ST_S_NATIVE;
    report("stick rejects native", rejects(row, RDCH_ST_E_STICK));
    report("pad and stick rows", pad_and_stick());
    report("reader drops unknown kinds", reader_rule());

    report("overflow and capacity", overflow_and_capacity());
    report("views and revisions", views_and_revisions());
    report("revision wrap and row removal", wrap_and_remove());
    report("determinism and valid pad", determinism());
    return failures != 0;
}
