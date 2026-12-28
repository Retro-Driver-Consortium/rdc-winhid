/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_RPTOUT_H
#define RDCH_RPTOUT_H

#include "rdchdiag.h"

#ifdef __I86__
#define RDCH_FARDATA __far
#else
#define RDCH_FARDATA
#endif

#define RDCH_OUT_CUT_NOTE "Cut at the size limit.\r\n"
#define RDCH_OUT_LINE 120U
#ifndef RDCH_OUT_DESCRIPTOR_CAP
#define RDCH_OUT_DESCRIPTOR_CAP (360UL * 1024UL)
#endif
#ifndef RDCH_OUT_DEVICE_CAP
#define RDCH_OUT_DEVICE_CAP (1024UL * 1024UL)
#endif
#define RDCH_OUT_REPORT_CAP (8UL * 1024UL * 1024UL)

typedef void (*rdch_out_writer)(void *, const char *, unsigned);
struct rdch_out {
    rdch_out_writer write;
    void *context;
    rdch_u32 cap, used;
    unsigned column;
    int cut, after_cr;
};

void rdch_out_init(struct rdch_out *, rdch_out_writer, void *, rdch_u32);
void rdch_out_bytes(struct rdch_out *, const char RDCH_FARDATA *, unsigned);
void rdch_out_text(struct rdch_out *, const char RDCH_FARDATA *);
void rdch_out_number(struct rdch_out *, rdch_u32);
void rdch_out_hex(struct rdch_out *, rdch_u32, unsigned);
void rdch_out_dump(struct rdch_out *, const rdch_u8 *, unsigned, unsigned);

#endif
