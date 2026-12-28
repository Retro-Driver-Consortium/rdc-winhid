/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_FINDINGS_H
#define RDCH_FINDINGS_H
#include "hiddump.h"
#include "usbdump.h"

void rdch_findings_short(struct rdch_out *, rdch_u32, rdch_u32);
void rdch_findings(struct rdch_out *, const struct rdch_hid *, unsigned length,
                   rdch_u32 declared, rdch_u32 flags, const struct rdch_usb_input *,
                   const struct rdch_snapshot_block *binding,
                   const struct rdch_snapshot_block *features);
void rdch_i2c_hid_findings(struct rdch_out *, const struct rdch_snapshot_block *);
void rdch_snapshot_drop_notes(struct rdch_out *, const struct rdch_snapshot *);
#endif
