/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_SHA256_H
#define RDCH_SHA256_H
#include "rdchdiag.h"

struct rdch_sha256 {
    rdch_u32 state[8], bits_hi, bits_lo;
    rdch_u8 block[64];
    unsigned used;
};
void rdch_sha256_init(struct rdch_sha256 *);
void rdch_sha256_update(struct rdch_sha256 *, const rdch_u8 *, unsigned);
void rdch_sha256_final(struct rdch_sha256 *, rdch_u8 digest[32]);

#endif
