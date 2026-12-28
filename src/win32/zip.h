/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_ZIP_H
#define CF_ZIP_H
#include "report.h"

struct cf_zip_entry {
    const char *name;
    rdch_u32 size, crc, offset;
};

/* Read exactly count bytes at offset. A member may be read twice, in
   consecutive chunks starting at zero each time. Zero count checks an empty member. */
typedef int (*cf_zip_read_fn)(void *, unsigned member, rdch_u32 offset, void *, unsigned count);
rdch_u32 cf_crc_update(rdch_u32, const void *, unsigned);
int cf_zip(struct cf_output *, struct cf_zip_entry *, unsigned, rdch_u32 dos_time,
           cf_zip_read_fn, void *);
#endif
