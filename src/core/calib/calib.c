/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calibint.h"

#define CAL_FULL 65535U
#define CAL_Q 8192L
#define CAL_LIMBS 6

typedef struct cal_wide wide;

static wide word(rdch_u32 value)
{
    wide result = {{0}, 0};

    result.limb[0] = (rdch_u16)value;
    result.limb[1] = (rdch_u16)(value >> 16);
    return result;
}

static wide signed_word(rdch_i32 value)
{
    wide result = word(value < 0 ? (rdch_u32)0 - (rdch_u32)value :
                                   (rdch_u32)value);
    result.negative = value < 0;
    return result;
}

static int magnitude_compare(wide a, wide b)
{
    unsigned i = CAL_LIMBS;

    while (i) {
        --i;
        if (a.limb[i] != b.limb[i])
            return a.limb[i] < b.limb[i] ? -1 : 1;
    }
    return 0;
}

static int is_zero(wide value)
{
    return magnitude_compare(value, word(0)) == 0;
}

static wide negate(wide value)
{
    value.negative = !value.negative && !is_zero(value);
    return value;
}

static wide magnitude_subtract(wide a, wide b)
{
    rdch_u32 borrow = 0;
    unsigned i;

    for (i = 0; i < CAL_LIMBS; ++i) {
        rdch_u32 take = (rdch_u32)b.limb[i] + borrow;
        borrow = (rdch_u32)a.limb[i] < take;
        a.limb[i] = (rdch_u16)((rdch_u32)a.limb[i] - take);
    }
    return a;
}

/* Fit bounds keep every signed intermediate below 2^86 in magnitude. */
static wide add(wide a, wide b)
{
    rdch_u32 carry = 0;
    unsigned i;
    int order;

    if (a.negative != b.negative) {
        order = magnitude_compare(a, b);
        if (order == 0)
            return word(0);
        return order > 0 ? magnitude_subtract(a, b) :
                           magnitude_subtract(b, a);
    }
    for (i = 0; i < CAL_LIMBS; ++i) {
        carry += (rdch_u32)a.limb[i] + b.limb[i];
        a.limb[i] = (rdch_u16)carry;
        carry >>= 16;
    }
    return a;
}

static wide subtract(wide a, wide b)
{
    return add(a, negate(b));
}

static wide multiply(wide a, wide b)
{
    wide result = {{0}, 0};
    unsigned i, j;

    for (i = 0; i < CAL_LIMBS; ++i) {
        rdch_u32 carry = 0;
        if (!a.limb[i])
            continue;
        for (j = 0; j < CAL_LIMBS - i; ++j) {
            /* (65535^2 + 65535 + 65535) fits one unsigned word. */
            carry += (rdch_u32)a.limb[i] * b.limb[j] + result.limb[i + j];
            result.limb[i + j] = (rdch_u16)carry;
            carry >>= 16;
        }
    }
    result.negative = (a.negative != b.negative) && !is_zero(result);
    return result;
}

static wide product(rdch_i32 a, rdch_i32 b)
{
    return multiply(signed_word(a), signed_word(b));
}

static wide divide_round(wide numerator, wide denominator)
{
    wide quotient = {{0}, 0}, remainder = {{0}, 0};
    unsigned bit = CAL_LIMBS * 16;

    while (bit) {
        rdch_u32 carry;
        unsigned i;

        --bit;
        carry = (numerator.limb[bit / 16] >> (bit % 16)) & 1U;
        for (i = 0; i < CAL_LIMBS; ++i) {
            carry |= (rdch_u32)remainder.limb[i] << 1;
            remainder.limb[i] = (rdch_u16)carry;
            carry >>= 16;
        }
        if (magnitude_compare(remainder, denominator) >= 0) {
            remainder = magnitude_subtract(remainder, denominator);
            quotient.limb[bit / 16] |= (rdch_u16)(1U << (bit % 16));
        }
    }
    if (magnitude_compare(add(remainder, remainder), denominator) >= 0)
        quotient = add(quotient, word(1));
    quotient.negative = (numerator.negative != denominator.negative) &&
                        !is_zero(quotient);
    return quotient;
}

static rdch_u32 low_word(wide value)
{
    return (rdch_u32)value.limb[0] | ((rdch_u32)value.limb[1] << 16);
}

/* Call only when the magnitude is known to fit signed 32 bits. */
static rdch_i32 narrow(wide value)
{
    rdch_i32 magnitude = (rdch_i32)low_word(value);

    return value.negative ? -magnitude : magnitude;
}

rdch_i32 cal_clip(wide value, rdch_u16 lo, rdch_u16 hi)
{
    if (value.negative || magnitude_compare(value, word(lo)) < 0)
        return lo;
    if (magnitude_compare(value, word(hi)) > 0)
        return hi;
    return value.limb[0];
}

wide cal_area(struct rdch_cal_point a, struct rdch_cal_point b,
              struct rdch_cal_point c)
{
    return subtract(product((rdch_i32)b.x - a.x, (rdch_i32)c.y - a.y),
                    product((rdch_i32)c.x - a.x, (rdch_i32)b.y - a.y));
}

wide cal_centered(rdch_u32 left, rdch_u32 right, wide products, unsigned count)
{
    return subtract(multiply(products, word(count)),
                    multiply(word(left), word(right)));
}

wide cal_interpolation_product(rdch_u16 v, rdch_u16 lo, rdch_u16 hi)
{
    return product(v, (rdch_i32)hi - lo);
}

rdch_u16 rdch_cal_interpolate(rdch_u16 v, rdch_u16 lo, rdch_u16 hi)
{
    return (rdch_u16)((rdch_i32)lo +
           narrow(divide_round(cal_interpolation_product(v, lo, hi), word(CAL_FULL))));
}

wide cal_extrapolate(rdch_i32 r0, rdch_i32 r1, rdch_u16 t0,
                     rdch_u16 t1, rdch_u16 t)
{
    return add(signed_word(r0),
               divide_round(product(r1 - r0, (rdch_i32)t - t0), word(t1 - t0)));
}

rdch_u16 rdch_cal_residual_limit(unsigned cells)
{
    rdch_u32 half = 0;

    /* Round the half-cell tolerance up to cover a partial unit. */
    if (cells && cells <= 25) {
        rdch_u32 divisor = (rdch_u32)cells * 2;
        half = (CAL_FULL + divisor - 1) / divisor;
    }
    return (rdch_u16)(half > 1311UL ? half : 1311UL);
}

static rdch_u16 get16(const rdch_u8 *p)
{
    return (rdch_u16)((rdch_u16)p[0] | ((rdch_u16)p[1] << 8));
}

static rdch_u32 get32(const rdch_u8 *p)
{
    return (rdch_u32)get16(p) | ((rdch_u32)get16(p + 2) << 16);
}

static void put16(rdch_u8 *p, rdch_u16 value)
{
    p[0] = (rdch_u8)value;
    p[1] = (rdch_u8)(value >> 8);
}

static void put32(rdch_u8 *p, rdch_u32 value)
{
    put16(p, (rdch_u16)value);
    put16(p + 2, (rdch_u16)(value >> 16));
}

int rdch_cal_encode(rdch_u8 *bytes, rdch_u32 len,
                    const struct rdch_cal_record *record)
{
    rdch_u8 payload[RDCH_CAL_BYTES];
    unsigned i;

    if (len != RDCH_CAL_BYTES && len != RDCH_SEAL_BYTES)
        return 0;
    put16(payload, 1);
    put16(payload + 2, RDCH_CAL_BYTES);
    put16(payload + 4, record->mode);
    put16(payload + 6, record->points);
    for (i = 0; i < 6; ++i)
        put32(payload + 8 + 4 * i, (rdch_u32)record->q[i]);
    for (i = 0; i < 4; ++i) {
        put16(payload + 32 + 2 * i, record->raw[i]);
        put16(payload + 40 + 2 * i, record->touch[i]);
    }
    put16(payload + 48, record->flags);
    put16(payload + 50, record->protocol);
    put16(payload + 52, record->rotation);
    put16(payload + 54, 0);
    put32(payload + 56, record->verified);
    put32(payload + 60, record->revision);
    if (len == RDCH_SEAL_BYTES)
        return rdch_seal_encode(bytes, payload);
    return rdch_seal_decode(bytes, payload, RDCH_CAL_BYTES, 1);
}

enum rdch_seal_health rdch_cal_decode(struct rdch_cal_record *record,
                                     const rdch_u8 *bytes, rdch_u32 len,
                                     int allow_unsealed)
{
    rdch_u8 payload[RDCH_CAL_BYTES];
    enum rdch_seal_health health;
    unsigned i;

    health = rdch_seal_classify(payload, bytes, len, allow_unsealed);
    if (health != RDCH_SEAL_VALID)
        return health;
    record->mode = get16(payload + 4);
    record->points = get16(payload + 6);
    for (i = 0; i < 6; ++i) {
        rdch_u32 value = get32(payload + 8 + 4 * i);
        /* The seal validator has already limited each signed coefficient. */
        record->q[i] = value & 0x80000000UL ?
                       -(rdch_i32)((rdch_u32)0 - value) : (rdch_i32)value;
    }
    for (i = 0; i < 4; ++i) {
        record->raw[i] = get16(payload + 32 + 2 * i);
        record->touch[i] = get16(payload + 40 + 2 * i);
    }
    record->flags = get16(payload + 48);
    record->protocol = get16(payload + 50);
    record->rotation = get16(payload + 52);
    record->verified = get32(payload + 56);
    record->revision = get32(payload + 60);
    return health;
}

int rdch_cal_matches_port(const struct rdch_cal_record *record,
                          unsigned protocol, rdch_u32 baud)
{
    if (!protocol)
        return !record->protocol && !record->verified;
    return record->protocol == protocol && baud && record->verified == baud;
}

static int bound_rotation(unsigned rotation)
{
    return rotation == 0 || rotation == 90 || rotation == 180 || rotation == 270;
}

int rdch_cal_rotation_mismatch(const struct rdch_cal_record *record,
                               unsigned current)
{
    return record->mode == 2 && bound_rotation(record->rotation) &&
           bound_rotation(current) && record->rotation != current;
}

/* Individual products fit one signed word; partial sums can exceed it.
 * The validated corner bounds also bound all interior final sums. */
rdch_i32 cal_affine_sum(const rdch_i32 *q, struct rdch_cal_point point)
{
    rdch_i32 terms[3];
    rdch_u32 lo = 0, hi = 0;
    unsigned i;

    terms[0] = q[0] * point.x;
    terms[1] = q[1] * point.y;
    terms[2] = q[2] * (rdch_i32)CAL_FULL;
    for (i = 0; i < 3; ++i) {
        rdch_u32 next = lo + (rdch_u32)terms[i];
        if (terms[i] < 0)
            --hi;
        if (next < lo)
            ++hi;
        lo = next;
    }
    return hi ? -(rdch_i32)((rdch_u32)0 - lo) : (rdch_i32)lo;
}

static rdch_u16 affine_axis(const rdch_i32 *q, struct rdch_cal_point point)
{
    rdch_i32 sum = cal_affine_sum(q, point);
    rdch_i32 rounded;

    if (sum <= 0)
        return 0;
    rounded = (sum + CAL_Q / 2) / CAL_Q;
    return rounded > (rdch_i32)CAL_FULL ? CAL_FULL : (rdch_u16)rounded;
}

void rdch_cal_apply_affine(const rdch_i32 q[6], struct rdch_cal_point in,
                           struct rdch_cal_point *out)
{
    out->x = affine_axis(q, in);
    out->y = affine_axis(q + 3, in);
}

/* This is the truncating range map used by the arrived tw_cal_scale. */
static rdch_u16 scale(rdch_u16 value, rdch_u16 lo, rdch_u16 hi)
{
    if (value <= lo)
        return 0;
    if (value >= hi)
        return CAL_FULL;
    return (rdch_u16)((rdch_u32)(value - lo) * CAL_FULL / (hi - lo));
}

static rdch_u16 normalize(rdch_u16 value, rdch_u16 lo, rdch_u16 hi)
{
    if (value <= lo)
        return 0;
    if (value >= hi)
        return CAL_FULL;
    /* The product plus half the span fits an unsigned word. */
    return (rdch_u16)(((rdch_u32)(value - lo) * CAL_FULL + (hi - lo) / 2) /
                      (hi - lo));
}

static struct rdch_cal_point raw_normalize(const rdch_u16 *raw,
                                           struct rdch_cal_point in)
{
    struct rdch_cal_point out;

    out.x = normalize(in.x, raw[0], raw[1]);
    out.y = normalize(in.y, raw[2], raw[3]);
    return out;
}

static rdch_u16 orient_axis(rdch_u16 value, unsigned invert)
{
    return invert ? CAL_FULL - value : value;
}

int rdch_cal_apply(const struct rdch_cal_record *record,
                   struct rdch_cal_point in, struct rdch_cal_point *out)
{
    struct rdch_cal_point p;

    switch (record->mode) {
    case 0:
        *out = in;
        return 1;
    case 2:
        rdch_cal_apply_affine(record->q, in, out);
        return 1;
    case 4:
        if (!record->points)
            return 0;
        p = raw_normalize(record->raw, in);
        if (record->flags & RDCH_CAL_SWAP) {
            rdch_u16 x = p.x;
            p.x = p.y;
            p.y = x;
        }
        p.x = orient_axis(p.x, record->flags & RDCH_CAL_INVERT_X);
        p.y = orient_axis(p.y, record->flags & RDCH_CAL_INVERT_Y);
        out->x = scale(p.x, record->touch[0], record->touch[1]);
        out->y = scale(p.y, record->touch[2], record->touch[3]);
        return 1;
    default:
        return 0;
    }
}

/* Centered normal equations for one axis of the destination. Omitting one
 * point gives the three-point solution used to rank retries. */
static int fit_axis(const struct rdch_cal_point *source,
                    const struct rdch_cal_point *target, unsigned axis,
                    unsigned omit, rdch_i32 *q)
{
    wide xx = {{0}, 0}, xy = {{0}, 0}, yy = {{0}, 0};
    wide xt = {{0}, 0}, yt = {{0}, 0};
    wide det, intercept;
    rdch_u32 sx = 0, sy = 0, st = 0;
    unsigned i, count = 0;

    for (i = 0; i < 4; ++i) {
        rdch_u32 x, y, t;
        if (i == omit)
            continue;
        x = source[i].x;
        y = source[i].y;
        t = axis ? target[i].y : target[i].x;
        sx += x;
        sy += y;
        st += t;
        xx = add(xx, word(x * x));
        xy = add(xy, word(x * y));
        yy = add(yy, word(y * y));
        xt = add(xt, word(x * t));
        yt = add(yt, word(y * t));
        ++count;
    }
    xx = cal_centered(sx, sx, xx, count);
    xy = cal_centered(sx, sy, xy, count);
    yy = cal_centered(sy, sy, yy, count);
    xt = cal_centered(sx, st, xt, count);
    yt = cal_centered(sy, st, yt, count);
    det = subtract(multiply(xx, yy), multiply(xy, xy));
    if (is_zero(det))
        return 0;
    q[0] = narrow(divide_round(multiply(word(CAL_Q),
                       subtract(multiply(xt, yy), multiply(yt, xy))), det));
    q[1] = narrow(divide_round(multiply(word(CAL_Q),
                       subtract(multiply(yt, xx), multiply(xt, xy))), det));
    intercept = subtract(subtract(word(st * CAL_Q), product(q[0], sx)),
                         product(q[1], sy));
    q[2] = narrow(divide_round(intercept, word((rdch_u32)count * CAL_FULL)));
    return 1;
}

static rdch_u32 distance(rdch_i32 a, rdch_i32 b)
{
    return a >= b ? (rdch_u32)a - (rdch_u32)b : (rdch_u32)b - (rdch_u32)a;
}

static rdch_u32 leave_one_out(const struct rdch_cal_point *source,
                              const struct rdch_cal_point *target,
                              unsigned omit, unsigned axis)
{
    rdch_i32 q[3], prediction;
    wide sum;

    /* The triangle bound has already qualified each three-point system.
     * Its slopes and intercept still fit s32, even for a rejected mapping. */
    if (!fit_axis(source, target, axis, omit, q))
        return 0;
    sum = add(add(product(q[0], source[omit].x), product(q[1], source[omit].y)),
              product(q[2], CAL_FULL));
    prediction = narrow(divide_round(sum, word(CAL_Q)));
    return distance(prediction, axis ? target[omit].y : target[omit].x);
}

static int check_residual(const struct rdch_cal_record *record,
                          const struct rdch_cal_point source[4],
                          const struct rdch_cal_point target[4],
                          unsigned xcells, unsigned ycells, unsigned *retry)
{
    rdch_u16 xlimit = rdch_cal_residual_limit(xcells);
    rdch_u16 ylimit = rdch_cal_residual_limit(ycells);
    rdch_u32 largest = 0;
    int fail = 0;
    unsigned i;

    for (i = 0; i < 4; ++i) {
        struct rdch_cal_point mapped = {0, 0};
        rdch_u32 dx, dy, error;

        rdch_cal_apply(record, source[i], &mapped);
        dx = distance(mapped.x, target[i].x);
        dy = distance(mapped.y, target[i].y);
        if (dx > xlimit || dy > ylimit)
            fail = 1;
        error = dx > dy ? dx : dy;
        if (record->mode == 4 && (i == 0 || error > largest)) {
            largest = error;
            *retry = i;
        }
    }
    if (!fail) {
        *retry = RDCH_CAL_NO_RETRY;
        return 1;
    }
    if (record->mode == 2) {
        for (i = 0; i < 4; ++i) {
            rdch_u32 dx = leave_one_out(source, target, i, 0);
            rdch_u32 dy = leave_one_out(source, target, i, 1);
            rdch_u32 error = dx > dy ? dx : dy;
            if (i == 0 || error > largest) {
                largest = error;
                *retry = i;
            }
        }
    }
    return 0;
}

enum rdch_cal_fit_result rdch_cal_fit_affine(
    struct rdch_cal_record *record, const struct rdch_cal_point source[4],
    const struct rdch_cal_point target[4], unsigned xcells, unsigned ycells,
    unsigned *retry)
{
    static const unsigned triangles[4][3] = {
        {0, 1, 2}, {0, 1, 3}, {0, 2, 3}, {1, 2, 3}
    };
    struct rdch_cal_record fit = {0};
    rdch_u8 bytes[RDCH_CAL_BYTES];
    unsigned i;

    *retry = RDCH_CAL_NO_RETRY;
    for (i = 0; i < 4; ++i) {
        const unsigned *index = triangles[i];
        wide area = cal_area(source[index[0]], source[index[1]], source[index[2]]);
        if (magnitude_compare(area, word(67106817UL)) < 0)
            return RDCH_CAL_FIT_GEOMETRY;
    }
    fit.mode = 2;
    fit.points = 4;
    if (!fit_axis(source, target, 0, 4, fit.q) ||
        !fit_axis(source, target, 1, 4, fit.q + 3))
        return RDCH_CAL_FIT_GEOMETRY;
    /* Qualify the geometry through the same bounds used for stored fits.
     * The revision is assigned by the caller when committing the record. */
    fit.revision = 1;
    if (!rdch_cal_encode(bytes, sizeof bytes, &fit))
        return RDCH_CAL_FIT_BOUNDS;
    if (!check_residual(&fit, source, target, xcells, ycells, retry))
        return RDCH_CAL_FIT_RESIDUAL;
    fit.rotation = record->rotation;
    fit.protocol = record->protocol;
    fit.verified = record->verified;
    fit.revision = record->revision;
    *record = fit;
    return RDCH_CAL_FIT_OK;
}

static rdch_u16 mean(rdch_u16 a, rdch_u16 b)
{
    return (rdch_u16)(((rdch_u32)a + b + 1) / 2);
}

static int tuple_axis(const rdch_u16 native[2], const rdch_u16 edge[2],
                      rdch_u16 t0, rdch_u16 t1, unsigned invert,
                      rdch_u16 raw[2], rdch_u16 touch[2])
{
    rdch_i32 r0 = edge[0], r1 = edge[1];
    wide lo, hi;
    rdch_i32 mirror = (rdch_i32)native[0] + native[1];

    if (t0 >= t1)
        return 0;
    lo = cal_extrapolate(r0, r1, t0, t1, 0);
    hi = cal_extrapolate(r0, r1, t0, t1, CAL_FULL);
    if (invert) {
        wide original_lo = lo;
        lo = subtract(word(mirror), hi);
        hi = subtract(word(mirror), original_lo);
    }
    raw[0] = (rdch_u16)cal_clip(lo, native[0], native[1]);
    raw[1] = (rdch_u16)cal_clip(hi, native[0], native[1]);
    if (raw[0] >= raw[1])
        return 0;

    /* Normalize the rounded means in native coordinates for the second pass. */
    if (invert) {
        r0 = mirror - r0;
        r1 = mirror - r1;
    }
    r0 = orient_axis(normalize((rdch_u16)r0, raw[0], raw[1]), invert);
    r1 = orient_axis(normalize((rdch_u16)r1, raw[0], raw[1]), invert);
    touch[0] = (rdch_u16)cal_clip(cal_extrapolate(r0, r1, t0, t1, 0), 0, CAL_FULL);
    touch[1] = (rdch_u16)cal_clip(cal_extrapolate(r0, r1, t0, t1, CAL_FULL),
                                 0, CAL_FULL);
    return touch[0] < touch[1];
}

enum rdch_cal_fit_result rdch_cal_fit_tuple(
    struct rdch_cal_record *record, const struct rdch_cal_point source[4],
    const struct rdch_cal_point target[4], const rdch_u16 native[4],
    unsigned xcells, unsigned ycells, unsigned *retry)
{
    static const unsigned edge_index[2][4] = {{0, 2, 1, 3}, {0, 1, 2, 3}};
    struct rdch_cal_record fit = {0};
    struct rdch_cal_point sample[4];
    rdch_u16 raw[2][4], edges[2], t[2][2];
    rdch_i32 delta[2][2];
    unsigned i, axis, dominant[2], invert;

    *retry = RDCH_CAL_NO_RETRY;
    if (native[0] >= native[1] || native[2] >= native[3])
        return RDCH_CAL_FIT_BOUNDS;
    if (target[0].x != target[2].x || target[1].x != target[3].x ||
        target[0].y != target[1].y || target[2].y != target[3].y ||
        target[0].x >= target[1].x || target[0].y >= target[2].y)
        return RDCH_CAL_FIT_GEOMETRY;
    t[0][0] = target[0].x;
    t[0][1] = target[1].x;
    t[1][0] = target[0].y;
    t[1][1] = target[2].y;
    for (i = 0; i < 4; ++i) {
        raw[0][i] = rdch_cal_interpolate(source[i].x, native[0], native[1]);
        raw[1][i] = rdch_cal_interpolate(source[i].y, native[2], native[3]);
        sample[i].x = raw[0][i];
        sample[i].y = raw[1][i];
    }
    for (axis = 0; axis < 2; ++axis) {
        const unsigned *e = edge_index[axis];
        for (i = 0; i < 2; ++i)
            delta[axis][i] = (rdch_i32)raw[i][e[2]] + raw[i][e[3]] -
                             raw[i][e[0]] - raw[i][e[1]];
        if (distance(delta[axis][0], 0) == distance(delta[axis][1], 0))
            return RDCH_CAL_FIT_GEOMETRY;
        dominant[axis] = distance(delta[axis][1], 0) > distance(delta[axis][0], 0);
    }
    if (dominant[0] == dominant[1])
        return RDCH_CAL_FIT_GEOMETRY;
    fit.mode = 4;
    fit.points = 4;
    fit.flags = dominant[0] ? RDCH_CAL_SWAP : 0;
    for (axis = 0; axis < 2; ++axis) {
        const unsigned *e = edge_index[axis];
        unsigned selected = dominant[axis];
        const rdch_u16 *bounds = native + 2 * selected;
        rdch_u32 mirror = (rdch_u32)bounds[0] + bounds[1];
        rdch_u16 oriented[4];

        invert = delta[axis][selected] < 0;
        if (invert)
            fit.flags |= RDCH_CAL_INVERT_X << axis;
        /* Reflection and a rounded mean do not commute for an odd sum. */
        for (i = 0; i < 4; ++i) {
            rdch_u16 value = raw[selected][e[i]];
            oriented[i] = invert ? (rdch_u16)(mirror - value) : value;
        }
        edges[0] = mean(oriented[0], oriented[1]);
        edges[1] = mean(oriented[2], oriented[3]);
        if (!tuple_axis(bounds, edges, t[axis][0], t[axis][1],
                        invert, fit.raw + 2 * selected, fit.touch + 2 * axis))
            return RDCH_CAL_FIT_BOUNDS;
    }
    if (!check_residual(&fit, sample, target, xcells, ycells, retry))
        return RDCH_CAL_FIT_RESIDUAL;
    fit.protocol = record->protocol;
    fit.verified = record->verified;
    fit.revision = record->revision;
    *record = fit;
    return RDCH_CAL_FIT_OK;
}
