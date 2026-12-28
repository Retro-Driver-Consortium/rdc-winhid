/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALIBINT_H
#define RDCH_CALIBINT_H

#include "calib.h"

/* Internal signed magnitude, with least significant limb first. */
struct cal_wide {
    rdch_u16 limb[6];
    unsigned negative;
};

struct cal_wide cal_area(struct rdch_cal_point a, struct rdch_cal_point b,
                         struct rdch_cal_point c);
struct cal_wide cal_centered(rdch_u32 left, rdch_u32 right,
                             struct cal_wide products, unsigned count);
struct cal_wide cal_interpolation_product(rdch_u16 v, rdch_u16 lo, rdch_u16 hi);
struct cal_wide cal_extrapolate(rdch_i32 r0, rdch_i32 r1, rdch_u16 t0,
                                rdch_u16 t1, rdch_u16 t);
rdch_i32 cal_clip(struct cal_wide value, rdch_u16 lo, rdch_u16 hi);
rdch_i32 cal_affine_sum(const rdch_i32 *q, struct rdch_cal_point point);

#endif
