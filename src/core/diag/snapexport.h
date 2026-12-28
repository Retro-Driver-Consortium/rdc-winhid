/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_SNAPEXPORT_H
#define RDCH_SNAPEXPORT_H
#include "hiddump.h"

int rdch_sn_report_length_valid(unsigned length, unsigned flags, unsigned expected);

struct rdch_sn_export {
    struct rdch_hid hid;
};

rdch_u32 rdch_sn_reserialize(struct rdch_sn_export *, rdch_u8 *, rdch_u32,
                             const rdch_u8 *, rdch_u32);
#define RDCH_SN_FIT_ERROR ((unsigned)-1)
/* Zero means no blocks kept. Producers use prepare before writing the answer. */
unsigned rdch_sn_fit(struct rdch_snapshot *, struct rdch_snapshot_block *,
                     unsigned count, unsigned *dropped);
unsigned rdch_sn_prepare(struct rdch_snapshot *, struct rdch_snapshot_block *,
                         unsigned count, unsigned *dropped, struct rdch_hid *);
rdch_u32 rdch_sn_reserialize_level(struct rdch_sn_export *, rdch_u8 *, rdch_u32,
                                   const rdch_u8 *, rdch_u32, rdch_u32);

#endif
