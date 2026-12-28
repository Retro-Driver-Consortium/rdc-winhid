/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_USBDUMP_H
#define RDCH_USBDUMP_H
#include "rptout.h"

/* The configuration bytes stay live while selecting an input route. */
struct rdch_usb {
    const rdch_u8 *config;
    unsigned length;
};

struct rdch_usb_input {
    unsigned packet, report_length;
    int setting_unknown;
};

int rdch_usb_dump(struct rdch_out *, struct rdch_usb *, const rdch_u8 *,
                  unsigned, const rdch_u8 *, unsigned, unsigned);
/* The hub reader has already checked the complete layout and interface pairs. */
void rdch_usb_dump_verified(struct rdch_out *, struct rdch_usb *, const rdch_u8 *,
                            const rdch_u8 *, unsigned);
void rdch_usb_select(const struct rdch_usb *, struct rdch_usb_input *,
                     const struct rdch_snapshot_block *identity);
#endif
