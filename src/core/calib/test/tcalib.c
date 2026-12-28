/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "calibint.h"
#include "rdchcrc.h"

static unsigned failures;
#define CHECK(x) do { if (!(x)) { \
    printf("FAIL line %u: %s\n", (unsigned)__LINE__, #x); ++failures; \
} } while (0)

static const struct rdch_cal_point full[4] = {
    {0, 0}, {65535U, 0}, {0, 65535U}, {65535U, 65535U}
};
static const struct rdch_cal_point inset[4] = {
    {8192, 8192}, {57343, 8192}, {8192, 57343}, {57343, 57343}
};

static int wide_is(struct cal_wide n, unsigned sign, rdch_u32 low,
                   unsigned high)
{
    return n.negative == sign && n.limb[0] == (rdch_u16)low &&
           n.limb[1] == (rdch_u16)(low >> 16) && n.limb[2] == high &&
           !n.limb[3] && !n.limb[4] && !n.limb[5];
}

static void fixtures(void)
{
    /*
     * | Fixture | Expected |
     * |---|---|
     * | Triangle (0,0), (65535,0), (0,65535) | Doubled area 4294836225 |
     * | Triangle (0,0), (65535,0), (65535,1000) | 65535000, below 67106817: reject |
     * | Four full-domain identity corners | Cxx = Cyy = 17179344900, Cxy = 0, Q13 (8192, 0, 0, 0, 8192, 0); X sum at (65535,65535) = 536862720 |
     * | Inverted X, source and destination corners at 0 and 65535 as in the full-domain identity | Accept; Q13 (a, b, c, d, e, f) = (-8192, 0, 8192, 0, 8192, 0) |
     * | Swapped axes, source and destination corners at 0 and 65535 as in the full-domain identity | Accept; Q13 (a, b, c, d, e, f) = (0, 8192, 0, 8192, 0, 0) |
     * | Inverted X, source corners at 0 and 65535, destination corners at 8192 and 57343 | Accept; Q13 (-6144, 0, 7168, 0, 6144, 1024) |
     * | Swapped axes, source corners at 0 and 65535, destination corners at 8192 and 57343 | Accept; Q13 (0, 6144, 1024, 6144, 0, 1024) |
     * | Interpolation v = 65535, lo = 65535, hi = 0 | Product -4294836225, quotient -65535, result 0 |
     * | Tuple r0 = 65535, r1 = 0, t0 = 0, t1 = 1, t = 65535 | Sum -4294770690, clipped to 0 |
     * | DOS text, 20 cells on one axis | Half cell 1639; residual 1500 passes, 1640 fails |
     */
    static const rdch_i32 expected[5][6] = {
        {8192, 0, 0, 0, 8192, 0}, {-8192, 0, 8192, 0, 8192, 0},
        {0, 8192, 0, 8192, 0, 0}, {-6144, 0, 7168, 0, 6144, 1024},
        {0, 6144, 1024, 6144, 0, 1024}
    };
    struct rdch_cal_record record = {0};
    struct rdch_cal_point target[4], p = {65535U, 1000};
    struct cal_wide product;
    unsigned row, i, retry = 0;

    product = cal_area(full[0], full[1], full[2]);
    CHECK(wide_is(product, 0, 4294836225UL, 0));
    CHECK(wide_is(cal_area(full[0], full[1], p), 0, 65535000UL, 0));
    memcpy(target, full, sizeof target);
    target[2] = p;
    CHECK(rdch_cal_fit_affine(&record, target, full, 0, 0, &retry) ==
          RDCH_CAL_FIT_GEOMETRY);
    CHECK(retry == RDCH_CAL_NO_RETRY);
    product.limb[2] = 1;
    product.limb[1] = 65532U;
    product.limb[0] = 2;
    for (i = 0; i < 2; ++i)
        CHECK(wide_is(cal_centered(131070UL, 131070UL, product, 4),
                      0, 4294443012UL, 3));
    product = cal_area(full[0], full[1], full[2]);
    CHECK(wide_is(cal_centered(131070UL, 131070UL, product, 4), 0, 0, 0));

    for (row = 0; row < 5; ++row) {
        const struct rdch_cal_point *domain = row < 3 ? full : inset;
        for (i = 0; i < 4; ++i) {
            target[i] = domain[i];
            if (row == 1 || row == 3)
                target[i].x = domain[i ^ 1].x;
            if (row == 2 || row == 4) {
                target[i].x = domain[i].y;
                target[i].y = domain[i].x;
            }
        }
        CHECK(rdch_cal_fit_affine(&record, full, target, 0, 0, &retry) ==
              RDCH_CAL_FIT_OK);
        CHECK(retry == RDCH_CAL_NO_RETRY);
        for (i = 0; i < 6; ++i)
            CHECK(record.q[i] == expected[row][i]);
        if (!row)
            CHECK(cal_affine_sum(record.q, full[3]) == 536862720L);
    }
    CHECK(wide_is(cal_interpolation_product(65535U, 65535U, 0),
                  1, 4294836225UL, 0));
    CHECK(rdch_cal_interpolate(65535U, 65535U, 0) == 0);
    product = cal_extrapolate(65535L, 0, 0, 1, 65535U);
    CHECK(wide_is(product, 1, 4294770690UL, 0));
    CHECK(cal_clip(product, 0, 65535U) == 0);
    CHECK(wide_is(cal_extrapolate(100, 103, 0, 2, 1), 0, 102, 0));
    CHECK(wide_is(cal_extrapolate(100, 103, 1, 3, 0), 0, 98, 0));
}

static void affine_boundaries(void)
{
    static const struct rdch_cal_point sheared[4] = {
        {15000, 10000}, {45000, 14000}, {20000, 45000}, {50000, 49000}
    };
    static const rdch_i32 expected[6] = {13682, -1955, -1809, -1564, 11728, -408};
    static const struct rdch_cal_point skewed[4] = {
        {6000, 8000}, {54000, 12000}, {14000, 57000}, {44000, 48000}
    };
    static const struct rdch_cal_point reversed[4] = {
        {44000, 48000}, {14000, 57000}, {54000, 12000}, {6000, 8000}
    };
    static const struct rdch_cal_point half_source[4] = {
        {0, 0}, {32768U, 0}, {0, 65535U}, {32768U, 65535U}
    };
    static const struct rdch_cal_point half_target[4] = {
        {30000, 0}, {21806, 0}, {30000, 65535U}, {21806, 65535U}
    };
    struct rdch_cal_point area[4] = {
        {1, 0}, {65535U, 1}, {0, 1024}, {65534U, 1025}
    };
    struct rdch_cal_point interior = {30000, 25000}, mapped = {0, 0};
    struct rdch_cal_record r = {0};
    rdch_u8 seal[76];
    unsigned i, retry;

    CHECK(wide_is(cal_area(area[0], area[1], area[2]), 0, 67106817UL, 0));
    CHECK(rdch_cal_fit_affine(&r, area, area, 0, 0, &retry) == RDCH_CAL_FIT_OK);
    CHECK(retry == RDCH_CAL_NO_RETRY);
    ++area[2].x;
    ++area[3].x;
    CHECK(wide_is(cal_area(area[0], area[1], area[2]), 0, 67106816UL, 0));
    retry = 0;
    CHECK(rdch_cal_fit_affine(&r, area, area, 0, 0, &retry) ==
          RDCH_CAL_FIT_GEOMETRY);
    CHECK(retry == RDCH_CAL_NO_RETRY);

    r.revision = 1;
    r.q[4] = 1024;
    for (i = 0; i < 2; ++i) {
        r.q[0] = 1024;
        CHECK(rdch_cal_encode(seal, sizeof seal, &r));
        r.q[0] = 1023;
        CHECK(!rdch_cal_encode(seal, sizeof seal, &r));
        r.q[4] = -r.q[4];
    }

    /* Centered Cxy is 1180000000 in this fit. */
    CHECK(rdch_cal_fit_affine(&r, sheared, inset, 0, 0, &retry) ==
          RDCH_CAL_FIT_OK);
    for (i = 0; i < 6; ++i)
        CHECK(r.q[i] == expected[i]);
    CHECK(rdch_cal_apply(&r, interior, &mapped));
    CHECK(mapped.x == 29667 && mapped.y == 26800);

    /* The exact X slope in Q13 is -2048.5. */
    CHECK(rdch_cal_fit_affine(&r, half_source, half_target, 0, 0, &retry) ==
          RDCH_CAL_FIT_OK);
    CHECK(r.q[0] == -2049);
    interior.x = 16384;
    CHECK(rdch_cal_apply(&r, interior, &mapped) && mapped.x == 25902);

    /* TL has the largest leave-one-out error, BR the largest forward error. */
    CHECK(rdch_cal_fit_affine(&r, skewed, inset, 0, 0, &retry) ==
          RDCH_CAL_FIT_RESIDUAL);
    CHECK(retry == 0);
    CHECK(rdch_cal_fit_affine(&r, reversed, inset, 0, 0, &retry) ==
          RDCH_CAL_FIT_RESIDUAL);
    CHECK(retry == 3);
}

static void affine_residual_boundary(void)
{
    struct rdch_cal_record r = {0};
    struct rdch_cal_point target[4], mapped = {0, 0};
    unsigned i, retry;

    /* A checkerboard X error leaves the affine fit unchanged. */
    memcpy(target, inset, sizeof target);
    target[0].x += 1311;
    target[1].x -= 1311;
    target[2].x -= 1311;
    target[3].x += 1311;
    CHECK(rdch_cal_fit_affine(&r, full, target, 0, 0, &retry) ==
          RDCH_CAL_FIT_OK);
    CHECK(retry == RDCH_CAL_NO_RETRY);
    for (i = 0; i < 4; ++i) {
        CHECK(rdch_cal_apply(&r, full[i], &mapped));
        CHECK(mapped.x == inset[i].x && mapped.y == inset[i].y);
    }

    ++target[0].x;
    --target[1].x;
    --target[2].x;
    ++target[3].x;
    CHECK(rdch_cal_fit_affine(&r, full, target, 0, 0, &retry) ==
          RDCH_CAL_FIT_RESIDUAL);
}

static void tuple_boundaries(void)
{
    static const rdch_u16 native[4] = {0, 65535U, 0, 65535U};
    static const struct rdch_cal_point inverted[4] = {
        {50000U, 8192}, {15000, 8192}, {50001U, 57343U}, {15001, 57343U}
    };
    static const rdch_u16 mapped_x[4] = {8192, 57343U, 8190, 57342U};
    static const struct rdch_cal_point narrow_source[4] = {
        {32760, 8192}, {32770U, 8192}, {32760, 57343U}, {32770U, 57343U}
    };
    static const struct rdch_cal_point narrow_target[4] = {
        {32767, 8192}, {32768U, 8192}, {32767, 57343U}, {32768U, 57343U}
    };
    static const rdch_u16 unit_x[4] = {1000, 1001, 0, 65535U};
    static const struct rdch_cal_point collapsed[4] = {
        {0, 8192}, {65535U, 8192}, {65535U, 57343U}, {65535U, 57343U}
    };
    struct rdch_cal_record r = {0};
    rdch_u8 saved[sizeof r];
    struct rdch_cal_point samples[4], mapped = {0, 0};
    unsigned axis, i, retry;

    r.revision = 0x12345678UL;
    r.protocol = 1;
    r.verified = 9600;
    CHECK(rdch_cal_fit_tuple(&r, inverted, inset, native, 0, 0, &retry) ==
          RDCH_CAL_FIT_OK);
    CHECK(retry == RDCH_CAL_NO_RETRY);
    CHECK(r.flags == RDCH_CAL_INVERT_X);
    CHECK(r.raw[0] == 9167 && r.raw[1] == 55833U);
    CHECK(r.touch[0] == 0 && r.touch[1] == 65535U);
    for (i = 0; i < 4; ++i) {
        CHECK(rdch_cal_apply(&r, inverted[i], &mapped));
        CHECK(mapped.x == mapped_x[i] && mapped.y == inset[i].y);
    }

    /* The first X extrapolates are -294910 and 360440 before clipping. */
    CHECK(rdch_cal_fit_tuple(&r, narrow_source, narrow_target, native, 0, 0,
                             &retry) == RDCH_CAL_FIT_OK);
    CHECK(r.raw[0] == 0 && r.raw[1] == 65535U);
    CHECK(r.touch[0] == 0 && r.touch[1] == 65535U);

    memcpy(saved, &r, sizeof saved);
    /* The distinct X edge sums both round to the native upper bound. */
    CHECK(rdch_cal_fit_tuple(&r, collapsed, inset, unit_x, 0, 0, &retry) ==
          RDCH_CAL_FIT_BOUNDS);
    CHECK(retry == RDCH_CAL_NO_RETRY && !memcmp(&r, saved, sizeof saved));

    memcpy(samples, inset, sizeof samples);
    samples[3].x += 6000;
    CHECK(rdch_cal_fit_tuple(&r, samples, inset, native, 0, 0, &retry) ==
          RDCH_CAL_FIT_RESIDUAL);
    CHECK(retry == 3 && !memcmp(&r, saved, sizeof saved));

    memcpy(samples, inset, sizeof samples);
    samples[1].x += 2000;
    samples[3].x += 2000;
    CHECK(rdch_cal_fit_tuple(&r, samples, inset, native, 0, 0, &retry) ==
          RDCH_CAL_FIT_RESIDUAL);
    CHECK(retry == 1 && !memcmp(&r, saved, sizeof saved));

    memcpy(samples, inset, sizeof samples);
    samples[3].x += 1312;
    CHECK(rdch_cal_fit_tuple(&r, samples, inset, native, 0, 20, &retry) ==
          RDCH_CAL_FIT_RESIDUAL);
    CHECK(retry == 3 && !memcmp(&r, saved, sizeof saved));

    for (axis = 0; axis < 3; ++axis) {
        unsigned ycells = axis == 2 ? 20 : 0;
        rdch_u16 limit = ycells ? 1639 : 1311;
        rdch_u16 *edge = axis ? &samples[3].y : &samples[3].x;

        memcpy(samples, inset, sizeof samples);
        *edge += limit;
        CHECK(rdch_cal_fit_tuple(&r, samples, inset, native, 0, ycells,
                                 &retry) == RDCH_CAL_FIT_OK);
        CHECK(retry == RDCH_CAL_NO_RETRY);
        CHECK(rdch_cal_apply(&r, samples[3], &mapped));
        CHECK(mapped.x == samples[3].x && mapped.y == samples[3].y);
        ++*edge;
        CHECK(rdch_cal_fit_tuple(&r, samples, inset, native, 0, ycells,
                                 &retry) == RDCH_CAL_FIT_RESIDUAL);
        CHECK(retry == 3);
    }
}

static void codec(void)
{
    struct rdch_cal_record r = {0}, decoded = {0};
    rdch_u8 record[64] = {0}, seal[77] = {0}, copy[64] = {0};
    unsigned i;
    static const unsigned invalid[][2] = {
        {0, 2}, {2, 63}, {4, 1}, {4, 3}, {6, 4}, {8, 1},
        {32, 1}, {40, 1}, {48, 1}, {50, 10}, {52, 1}, {54, 1}, {56, 1}
    };

    r.revision = 0xffffffffUL;
    CHECK(rdch_cal_encode(record, 64, &r));
    CHECK(rdch_cal_encode(seal, 76, &r));
    CHECK(memcmp(seal, "RDC1\001\000\100\000", 8) == 0);
    CHECK(memcmp(seal + 8, record, 64) == 0);
    CHECK(memcmp(seal + 72, "\365\073\206\074", 4) == 0);
    CHECK(rdch_cal_decode(&decoded, seal, 76, 0) == RDCH_SEAL_VALID);
    CHECK(rdch_cal_encode(copy, 64, &decoded) && !memcmp(copy, record, 64));
    CHECK(rdch_cal_decode(&decoded, record, 64, 0) == RDCH_SEAL_BAD_FRAME);
    CHECK(rdch_cal_decode(&decoded, record, 64, 1) == RDCH_SEAL_VALID);
    CHECK(!rdch_cal_encode(copy, 63, &r));
    CHECK(rdch_cal_decode(&decoded, seal, 75, 1) == RDCH_SEAL_BAD_FRAME);
    CHECK(rdch_cal_decode(&decoded, seal, 77, 1) == RDCH_SEAL_BAD_FRAME);
    seal[4] = 2;
    CHECK(rdch_cal_decode(&decoded, seal, 76, 1) == RDCH_SEAL_BAD_FRAME);
    seal[4] = 1;
    seal[6] = 63;
    CHECK(rdch_cal_decode(&decoded, seal, 76, 1) == RDCH_SEAL_BAD_FRAME);
    seal[6] = 64;
    seal[70] ^= 1;
    CHECK(rdch_cal_decode(&decoded, seal, 76, 0) == RDCH_SEAL_BAD_CRC);
    CHECK(decoded.revision == r.revision);
    for (i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        memcpy(copy, record, 64);
        copy[invalid[i][0]] = (rdch_u8)invalid[i][1];
        CHECK(rdch_cal_decode(&decoded, copy, 64, 1) == RDCH_SEAL_BAD_RECORD);
    }

    r.revision = 0;
    CHECK(!rdch_cal_encode(record, 64, &r));
    r.revision = 1;
    r.mode = 4;
    r.protocol = 3;
    r.touch[1] = r.touch[3] = 65535U;
    CHECK(rdch_cal_encode(seal, 76, &r));
    CHECK(rdch_cal_decode(&decoded, seal, 76, 0) == RDCH_SEAL_VALID);
    CHECK(!rdch_cal_matches_port(&decoded, 3, 19200));
    r.verified = 19200;
    CHECK(rdch_cal_encode(seal, 76, &r));
    CHECK(rdch_cal_decode(&decoded, seal, 76, 0) == RDCH_SEAL_VALID);
    CHECK(rdch_cal_matches_port(&decoded, 3, 19200));
    CHECK(!rdch_cal_matches_port(&decoded, 2, 19200));
    r.raw[1] = 1;
    CHECK(!rdch_cal_encode(seal, 76, &r));
    r.raw[3] = 1;
    r.points = 4;
    r.flags = 7;
    CHECK(rdch_cal_encode(seal, 76, &r));
    r.flags = 8;
    CHECK(!rdch_cal_encode(seal, 76, &r));
    r.flags = 7;
    r.touch[1] = 0;
    CHECK(!rdch_cal_encode(seal, 76, &r));
}

static void codec_modes(void)
{
    /* CRCs independently computed with zlib over each first 72 bytes. */
    static const rdch_u8 golden[2][76] = {
        {
            0x52, 0x44, 0x43, 0x31, 0x01, 0x00, 0x40, 0x00,
            0x01, 0x00, 0x40, 0x00, 0x02, 0x00, 0x04, 0x00,
            0x01, 0x20, 0x00, 0x00, 0xff, 0xfe, 0xff, 0xff,
            0xff, 0xfd, 0xff, 0xff, 0x81, 0x01, 0x00, 0x00,
            0x01, 0x1f, 0x00, 0x00, 0x01, 0x03, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x03, 0x00, 0x0e, 0x01, 0x00, 0x00,
            0x00, 0x4b, 0x00, 0x00, 0xcd, 0xab, 0x34, 0x12,
            0x86, 0x09, 0x29, 0xfd
        }, {
            0x52, 0x44, 0x43, 0x31, 0x01, 0x00, 0x40, 0x00,
            0x01, 0x00, 0x40, 0x00, 0x04, 0x00, 0x04, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x23, 0x01, 0x67, 0x45, 0x34, 0x02, 0x78, 0x56,
            0x45, 0x03, 0x89, 0x67, 0x56, 0x04, 0x9a, 0x78,
            0x05, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x80, 0x25, 0x00, 0x00, 0xef, 0xcd, 0xab, 0x89,
            0x5f, 0x7b, 0x54, 0xd6
        }
    };
    static const struct rdch_cal_record fitted[2] = {
        {2, 4, {8193, -257, -513, 385, 7937, 769}, {0}, {0},
         0, 3, 270, 19200, 0x1234abcdUL},
        {4, 4, {0}, {0x123, 0x4567, 0x234, 0x5678},
         {0x345, 0x6789, 0x456, 0x789a}, 5, 2, 0, 9600, 0x89abcdefUL}
    };
    enum { AFFINE, TUPLE, BLANK };
    static const struct {
        unsigned base, offset, value;
    } invalid[] = {
        {AFFINE, 4, 1}, {AFFINE, 4, 3},
        {AFFINE, 6, 0}, {AFFINE, 6, 1}, {AFFINE, 6, 3},
        {AFFINE, 32, 1}, {AFFINE, 40, 1}, {AFFINE, 48, 1},
        {AFFINE, 52, 45}, {AFFINE, 54, 1},
        {TUPLE, 4, 1}, {TUPLE, 4, 3},
        {TUPLE, 6, 0}, {TUPLE, 6, 1}, {TUPLE, 6, 3},
        {TUPLE, 8, 1}, {TUPLE, 28, 1}, {TUPLE, 48, 8},
        {TUPLE, 50, 0}, {TUPLE, 52, 90}, {TUPLE, 54, 1},
        {TUPLE, 34, 0x123}, {TUPLE, 38, 0x233},
        {TUPLE, 42, 0x345}, {TUPLE, 46, 0x455},
        {BLANK, 6, 4}, {BLANK, 32, 1}, {BLANK, 38, 1},
        {BLANK, 40, 1}, {BLANK, 42, 65534U}, {BLANK, 44, 1},
        {BLANK, 46, 65534U}, {BLANK, 48, 1}
    };
    struct rdch_cal_record blank = {0}, decoded = {0};
    struct rdch_cal_point out = {1234, 5678};
    rdch_u8 seal[76] = {0}, blank_seal[76] = {0}, saved[sizeof decoded];
    unsigned i, j;

    for (i = 0; i < 2; ++i) {
        const struct rdch_cal_record *r = &fitted[i];

        CHECK(rdch_cal_encode(seal, sizeof seal, r));
        CHECK(!memcmp(seal, golden[i], sizeof seal));
        CHECK(rdch_cal_decode(&decoded, golden[i], sizeof seal, 0) ==
              RDCH_SEAL_VALID);
        CHECK(decoded.mode == r->mode && decoded.points == r->points);
        for (j = 0; j < 6; ++j)
            CHECK(decoded.q[j] == r->q[j]);
        for (j = 0; j < 4; ++j) {
            CHECK(decoded.raw[j] == r->raw[j]);
            CHECK(decoded.touch[j] == r->touch[j]);
        }
        CHECK(decoded.flags == r->flags && decoded.protocol == r->protocol);
        CHECK(decoded.rotation == r->rotation && decoded.verified == r->verified);
        CHECK(decoded.revision == r->revision);
    }

    blank.mode = 4;
    blank.revision = 1;
    blank.protocol = 3;
    blank.touch[1] = blank.touch[3] = 65535U;
    CHECK(rdch_cal_encode(blank_seal, sizeof blank_seal, &blank));
    CHECK(rdch_cal_decode(&decoded, blank_seal, sizeof blank_seal, 0) ==
          RDCH_SEAL_VALID);
    CHECK(!rdch_cal_apply(&decoded, full[3], &out));
    CHECK(out.x == 1234 && out.y == 5678);

    CHECK(rdch_cal_decode(&decoded, golden[AFFINE], sizeof seal, 0) ==
          RDCH_SEAL_VALID);
    memcpy(saved, &decoded, sizeof saved);
    for (i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        unsigned base = invalid[i].base;
        unsigned at = 8 + invalid[i].offset;
        unsigned value = invalid[i].value;
        rdch_u32 crc;

        memcpy(seal, base == BLANK ? blank_seal : golden[base], sizeof seal);
        seal[at] = (rdch_u8)value;
        seal[at + 1] = (rdch_u8)(value >> 8);
        CHECK(rdch_cal_decode(&decoded, seal, sizeof seal, 0) ==
              RDCH_SEAL_BAD_CRC);
        CHECK(!memcmp(&decoded, saved, sizeof saved));

        crc = rdch_crc32(0, seal, 72);
        for (j = 0; j < 4; ++j)
            seal[72 + j] = (rdch_u8)(crc >> (8 * j));
        CHECK(rdch_cal_decode(&decoded, seal, sizeof seal, 0) ==
              RDCH_SEAL_BAD_RECORD);
        CHECK(!memcmp(&decoded, saved, sizeof saved));
    }
}

static void fit_and_bounds(void)
{
    static const rdch_u16 native[4] = {1000, 21000, 5000, 45000};
    static const struct rdch_cal_point serial[4] = {
        {18500, 10000}, {18500, 40000}, {3500, 10000}, {3500, 40000}
    };
    struct rdch_cal_record r = {0}, decoded = {0};
    struct rdch_cal_point p, target[4];
    rdch_u8 seal[76] = {0};
    rdch_u32 next, seen = 0xffffffffUL;
    unsigned i, retry;

    r.revision = 1;
    r.rotation = 90;
    CHECK(rdch_cal_fit_affine(&r, full, inset, 0, 0, &retry) == RDCH_CAL_FIT_OK);
    CHECK(rdch_cal_encode(seal, 76, &r));
    CHECK(rdch_cal_decode(&decoded, seal, 76, 0) == RDCH_SEAL_VALID);
    CHECK(rdch_cal_rotation_mismatch(&decoded, 180));
    CHECK(!rdch_cal_rotation_mismatch(&decoded, 90));
    CHECK(!rdch_cal_rotation_mismatch(&decoded, RDCH_CAL_UNBOUND));
    r.rotation = RDCH_CAL_UNBOUND;
    CHECK(!rdch_cal_rotation_mismatch(&r, 180));
    r.rotation = 45;
    CHECK(!rdch_cal_encode(seal, 76, &r));
    r.rotation = 0;
    r.q[0] = 16384;
    r.q[1] = 0;
    r.q[2] = 0;
    CHECK(rdch_cal_encode(seal, 76, &r));
    CHECK(rdch_cal_apply(&r, full[3], &p) && p.x == 65535U);
    r.q[0] = 16385;
    CHECK(!rdch_cal_encode(seal, 76, &r));
    r.q[0] = -16384;
    CHECK(rdch_cal_encode(seal, 76, &r));
    CHECK(rdch_cal_apply(&r, full[3], &p) && p.x == 0);
    r.q[0] = -16385;
    CHECK(!rdch_cal_encode(seal, 76, &r));
    r.q[0] = -32768L;
    CHECK(!rdch_cal_encode(seal, 76, &r));
    r.q[0] = -2147483647L - 1;
    CHECK(!rdch_cal_encode(seal, 76, &r));
    r.q[0] = 1;
    CHECK(!rdch_cal_encode(seal, 76, &r));
    r.q[0] = 32767;
    r.q[2] = -16384;
    CHECK(rdch_cal_encode(seal, 76, &r));
    CHECK(rdch_cal_apply(&r, full[0], &p) && p.x == 0);

    p = full[0];
    p.x = 40000;
    CHECK(rdch_cal_apply(&r, p, &p) && p.x == 28925);

    memcpy(target, inset, sizeof target);
    target[3].x += 6000;
    CHECK(rdch_cal_fit_affine(&r, full, target, 0, 0, &retry) ==
          RDCH_CAL_FIT_RESIDUAL);
    CHECK(retry == 0);
    CHECK(r.q[0] == 32767 && r.q[2] == -16384);
    CHECK(rdch_cal_fit_affine(&r, full, target, 20, 0, &retry) == RDCH_CAL_FIT_OK);
    CHECK(retry == RDCH_CAL_NO_RETRY);
    target[3].x += 564;
    CHECK(rdch_cal_fit_affine(&r, full, target, 20, 0, &retry) ==
          RDCH_CAL_FIT_RESIDUAL);
    r.protocol = 1;
    r.verified = 9600;
    memcpy(target, serial, sizeof target);
    for (i = 0; i < 4; ++i) {
        target[i].x = (rdch_u16)(((serial[i].x - 1000UL) * 65535UL + 10000UL) /
                                 20000UL);
        target[i].y = (rdch_u16)(((serial[i].y - 5000UL) * 65535UL + 20000UL) /
                                 40000UL);
    }
    CHECK(rdch_cal_fit_tuple(&r, target, inset, native, 0, 0, &retry) ==
          RDCH_CAL_FIT_OK);
    CHECK(retry == RDCH_CAL_NO_RETRY);
    CHECK(r.flags == (RDCH_CAL_SWAP | RDCH_CAL_INVERT_Y));
    CHECK(rdch_cal_encode(seal, 76, &r));
    CHECK(rdch_cal_apply(&r, serial[0], &p));
    CHECK(p.x >= 8190 && p.x <= 8194 && p.y >= 8190 && p.y <= 8194);
    target[1] = target[0];
    target[3] = target[2];
    CHECK(rdch_cal_fit_tuple(&r, target, inset, native, 0, 0, &retry) ==
          RDCH_CAL_FIT_GEOMETRY);
    CHECK(rdch_revision_next(&seen, 1, 0, &next) && next == 1);
    CHECK(!rdch_revision_next(&seen, 1, 0x7fffffffUL, &next));
}

int main(void)
{
    fixtures();
    affine_boundaries();
    affine_residual_boundary();
    tuple_boundaries();
    codec();
    codec_modes();
    fit_and_bounds();
    if (failures)
        return 1;
    puts("PASS calibration fixtures");
    return 0;
}
