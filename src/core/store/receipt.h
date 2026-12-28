/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_RECEIPT_H
#define RDCH_RECEIPT_H

#include "rdchword.h"

#define RDCH_RECEIPT_SLOT0 "CALRCPT0"
#define RDCH_RECEIPT_SLOT1 "CALRCPT1"
#define RDCH_RECEIPT_SIZE 32

struct rdch_receipt_key {
    rdch_u32 generation;
    rdch_u32 attempt;
};

enum rdch_receipt_status {
    RDCH_RECEIPT_ABSENT,
    RDCH_RECEIPT_CLAIMED,
    RDCH_RECEIPT_RESULT,
    RDCH_RECEIPT_INDETERMINATE,
    RDCH_RECEIPT_INCOMPATIBLE,
    RDCH_RECEIPT_OK,
    RDCH_RECEIPT_IO_ERROR,
    RDCH_RECEIPT_REFUSED
};

struct rdch_receipt {
    struct rdch_receipt_key key;
    rdch_u32 sequence;
    enum rdch_receipt_status phase;
    rdch_u32 outcome;
    rdch_u32 restart_boundary;
};

enum rdch_receipt_read {
    RDCH_RECEIPT_MISSING,
    RDCH_RECEIPT_PRESENT,
    RDCH_RECEIPT_UNREADABLE
};

/*
 * Read copies at most RDCH_RECEIPT_SIZE bytes and reports actual length,
 * clamping longer records above RDCH_RECEIPT_SIZE if necessary. A complete
 * version field can establish an incompatible schema at any slot length.
 * MISSING means definite absence.
 * Writes replace one complete slot. Delete succeeds for an absent slot.
 * Flush must cover data and namespace (including after deletion).
 * Write, flush and delete return nonzero only on success.
 */
struct rdch_receipt_io {
    enum rdch_receipt_read (*read_slot)(void *, unsigned, rdch_u8 *,
        unsigned *);
    int (*write_slot)(void *, unsigned, const rdch_u8 *, unsigned);
    int (*flush_slot)(void *, unsigned);
    int (*delete_slot)(void *, unsigned);
};

/*
 * Call under admission with the validated record and exact current permit.
 * Use a buffer of RDCH_RECEIPT_SIZE bytes for every operation.
 * Lookup sets the record only for CLAIMED or RESULT.
 * Claim permits session work only on OK. A repeat returns CLAIMED or RESULT.
 * Only the Run that confirmed its claim may publish Result after cleanup.
 * The family supplies a nonzero restart boundary for outcome 4 and zero
 * for other outcomes. Sequence exhaustion refuses further publication.
 */
enum rdch_receipt_status rdch_receipt_lookup(const struct rdch_receipt_io *,
    void *, const struct rdch_receipt_key *, rdch_u8 *, struct rdch_receipt *);
enum rdch_receipt_status rdch_receipt_claim(const struct rdch_receipt_io *,
    void *, const struct rdch_receipt_key *, rdch_u8 *);
enum rdch_receipt_status rdch_receipt_result(const struct rdch_receipt_io *,
    void *, const struct rdch_receipt_key *, rdch_u32, rdch_u32, rdch_u8 *);

/*
 * Setup calls finish after the Run has surrendered admission or ended.
 * The checkpoint callback returns nonzero only after durable readback of
 * progress that has consumed this attempt and invalidated its permit.
 * CLAIMED and INDETERMINATE close as failure. INDETERMINATE has no record.
 * ABSENT and INCOMPATIBLE return without checkpointing or retiring.
 *
 * On retry, pass already_closed only when durable progress for this
 * attempt proves it cannot be consumed again. Keep admission throughout
 * and finish retirement before issuing any successor permit for this pair.
 * After an uncertain checkpoint write, reload durable progress before
 * another call. OK confirms both slots durably absent.
 */
typedef int (*rdch_receipt_checkpoint)(void *, enum rdch_receipt_status,
    const struct rdch_receipt *);

enum rdch_receipt_status rdch_receipt_finish(const struct rdch_receipt_io *,
    void *, const struct rdch_receipt_key *, int already_closed,
    rdch_receipt_checkpoint, void *, rdch_u8 *);

#endif
