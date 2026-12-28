/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALIB_H
#define RDCH_CALIB_H

#include "inifmt.h"

#define RDCH_CAL_UNBOUND 65535U
#define RDCH_CAL_SWAP 1U
#define RDCH_CAL_INVERT_X 2U
#define RDCH_CAL_INVERT_Y 4U
#define RDCH_CAL_NO_RETRY 4U

struct rdch_cal_point {
    rdch_u16 x, y;
};

struct rdch_cal_record {
    rdch_u16 mode, points;
    rdch_i32 q[6];
    rdch_u16 raw[4], touch[4]; /* xmin, xmax, ymin, ymax */
    rdch_u16 flags, protocol, rotation;
    rdch_u32 verified, revision;
};

enum rdch_cal_fit_result {
    RDCH_CAL_FIT_OK, RDCH_CAL_FIT_GEOMETRY, RDCH_CAL_FIT_BOUNDS,
    RDCH_CAL_FIT_RESIDUAL
};

int rdch_cal_encode(rdch_u8 *bytes, rdch_u32 len,
                    const struct rdch_cal_record *record);
enum rdch_seal_health rdch_cal_decode(struct rdch_cal_record *record,
                                     const rdch_u8 *bytes, rdch_u32 len,
                                     int allow_unsealed);

/* Sources are normalized, including tuple samples normalized against native
 * Begin bounds. Points are ordered TL, TR, BL, BR. Zero cells means graphics
 * on that axis. On residual failure retry is a target index; otherwise it is
 * RDCH_CAL_NO_RETRY. Fits update the geometry only on success. The caller
 * supplies protocol, verified baud, revision, and affine rotation. */
enum rdch_cal_fit_result rdch_cal_fit_affine(
    struct rdch_cal_record *record, const struct rdch_cal_point source[4],
    const struct rdch_cal_point target[4], unsigned xcells, unsigned ycells,
    unsigned *retry);
enum rdch_cal_fit_result rdch_cal_fit_tuple(
    struct rdch_cal_record *record, const struct rdch_cal_point source[4],
    const struct rdch_cal_point target[4], const rdch_u16 native[4],
    unsigned xcells, unsigned ycells, unsigned *retry);

/* Affine and identity take normalized input. Tuples take native input.
 * Use a validated record with matching credentials. A blank tuple returns
 * zero without changing the output, as delivery waits for a fit. */
int rdch_cal_apply(const struct rdch_cal_record *record,
                   struct rdch_cal_point in, struct rdch_cal_point *out);
/* Apply the coefficients of a validated mode 2 record. */
void rdch_cal_apply_affine(const rdch_i32 q[6], struct rdch_cal_point in,
                           struct rdch_cal_point *out);
int rdch_cal_matches_port(const struct rdch_cal_record *record,
                          unsigned protocol, rdch_u32 baud);
/* The caller supplies a readable fit and current rotation, or UNBOUND. */
int rdch_cal_rotation_mismatch(const struct rdch_cal_record *record,
                               unsigned current);
rdch_u16 rdch_cal_interpolate(rdch_u16 v, rdch_u16 lo, rdch_u16 hi);
rdch_u16 rdch_cal_residual_limit(unsigned cells);

#endif
