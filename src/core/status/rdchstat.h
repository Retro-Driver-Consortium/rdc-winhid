/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHSTAT_H
#define RDCHSTAT_H

#include "rdchdiag.h"

/* Record 0013, section 3.1. */
#define RDCH_ST_VERSION      1U
#define RDCH_ST_HEADER_SIZE  16U
#define RDCH_ST_ENTRY_SIZE   24U
#define RDCH_ST_MAX_ROWS     32U
#define RDCH_ST_MAX_BLOCK    784U

#define RDCH_ST_KIND_PAD     1U
#define RDCH_ST_KIND_SCREEN  2U
#define RDCH_ST_KIND_PEN     3U
#define RDCH_ST_KIND_REFUSAL 4U
#define RDCH_ST_KIND_STICK   5U
/* The highest kind this build defines (record 0013, section 14.2). */
#define RDCH_ST_KIND_LAST    RDCH_ST_KIND_STICK

#define RDCH_ST_F_STATUS       (1U << 0)
#define RDCH_ST_F_CAPTURE_ABI  (1U << 1)
#define RDCH_ST_F_WITHHELD     (1U << 2)
#define RDCH_ST_F_OVERFLOW     (1U << 3)

#define RDCH_ST_S_PRESENT            (1UL << 0)
#define RDCH_ST_S_ENABLED            (1UL << 1)
#define RDCH_ST_S_TOUCHING           (1UL << 2)
#define RDCH_ST_S_PEN_IN_RANGE       (1UL << 3)
#define RDCH_ST_S_CALIBRATING        (1UL << 4)
#define RDCH_ST_S_FAULT_OR_REFUSED   (1UL << 5)
#define RDCH_ST_S_NATIVE             (1UL << 6)
#define RDCH_ST_S_ACTIVITY_AVAILABLE (1UL << 7)

#define RDCH_ST_R_MANUAL_OFF               (1UL << 0)
#define RDCH_ST_R_RESERVED                 (1UL << 1)
#define RDCH_ST_R_EXTERNAL_MOUSE           (1UL << 2)
#define RDCH_ST_R_BINDING_REFUSED           (1UL << 3)
#define RDCH_ST_R_DEVICE_FAULT              (1UL << 4)
#define RDCH_ST_R_CAPTURE                   (1UL << 5)
#define RDCH_ST_R_ACTIVITY_UNAVAILABLE      (1UL << 6)
#define RDCH_ST_R_POLICY_UNAVAILABLE        (1UL << 7)
#define RDCH_ST_R_DISPLAY_BINDING_MISMATCH  (1UL << 8)
#define RDCH_ST_R_SERIAL_STREAM_UNVERIFIED  (1UL << 9)

#define RDCH_ST_CAP_CAPTURE           (1U << 0)
#define RDCH_ST_CAP_MANUAL_PAD_TOGGLE (1U << 1)
#define RDCH_ST_CAP_OPTIONAL_FIT      (1U << 2)
#define RDCH_ST_CAP_SHARED_TUPLE      (1U << 3)
#define RDCH_ST_CAP_CAPTURE_READY     (1U << 4)
#define RDCH_ST_CAP_SAVE              (1U << 5)
#define RDCH_ST_CAP_RESET             (1U << 6)

#define RDCH_ST_E_ID         (-1)
#define RDCH_ST_E_GENERATION (-2)
#define RDCH_ST_E_KIND       (-3)
#define RDCH_ST_E_DUPLICATE  (-4)
#define RDCH_ST_E_STATE      (-5)
#define RDCH_ST_E_REASON     (-6)
#define RDCH_ST_E_CAPS       (-7)
#define RDCH_ST_E_BOOLEAN    (-8)
#define RDCH_ST_E_PAD        (-9)
#define RDCH_ST_E_STICK      (-10)

/* Record 0013, section 14.2: a reader drops rows of other kinds. */
#define RDCH_ST_KNOWN_KIND(k) ((k) >= RDCH_ST_KIND_PAD && (k) <= RDCH_ST_KIND_LAST)

struct rdch_st_row {
    rdch_u32 id, generation;
    rdch_u16 kind;
    rdch_u32 state, reason;
    rdch_u8 fit_required, cal_valid;
    rdch_u16 caps;
};

struct rdch_st_state {
    struct rdch_st_row rows[RDCH_ST_MAX_ROWS];
    struct rdch_st_row withheld[RDCH_ST_MAX_ROWS];
    rdch_u16 count, header_flags;
    rdch_u8 overflow;
    rdch_u32 revision, withheld_revision;
};

void rdch_st_init(struct rdch_st_state *S, rdch_u16 header_flags);

/* Hold the producer lock. Rows is scratch space separate from S; it may
 * be null for Count zero. It can be reordered even on rejection. */
int rdch_st_update(struct rdch_st_state *S, struct rdch_st_row *Rows,
                   rdch_u32 Count);

struct rdch_st_reply {
    struct rdch_st_row rows[RDCH_ST_MAX_ROWS];
    /* Rows of kinds this build does not define, ID and kind only. */
    rdch_u32 unknown_id[RDCH_ST_MAX_ROWS];
    rdch_u16 unknown_kind[RDCH_ST_MAX_ROWS];
    rdch_u16 count, unknown, flags;
    rdch_u32 revision;
};

/* Decode a reply this code did not produce (record 0013, section 14.2):
 * the header and every row's structure are checked, rows of unknown kinds
 * are dropped and the rest validated as a producer would. Returns 1 for a
 * valid block, 0 otherwise. */
int rdch_st_decode(struct rdch_st_reply *R, const rdch_u8 *Bytes, rdch_u32 Size);

/* Use a stable snapshot and a separate output buffer. A short answer
 * includes the full required size if the header fits. */
rdch_u32 rdch_st_answer(const struct rdch_st_state *S, int Active,
                        rdch_u8 *Out, rdch_u32 Capacity);

#endif
