/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALSTAT_H
#define RDCH_CALSTAT_H
#include "callink.h"
#include "rdchstat.h"

struct cal_status {
    struct rdch_st_row rows[RDCH_ST_MAX_ROWS];
    unsigned count, flags;
    /* Rows of kinds this client does not define (record 0013, section 14.2). */
    rdch_u32 unknown_id[RDCH_ST_MAX_ROWS];
    rdch_u16 unknown_kind[RDCH_ST_MAX_ROWS];
    unsigned unknown;
};

int cal_status_decode(struct cal_status *, const rdch_u8 *, unsigned);
int cal_status_read(struct cal_status *, enum cal_source, HANDLE *);
int cal_offered(const struct rdch_st_row *);
int cal_needed(const struct rdch_st_row *, const struct rdch_cal_record *, unsigned);
#endif
