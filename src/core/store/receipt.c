/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "receipt.h"
#include "rdchcrc.h"

/*
 * Record 0013 section 9.3 and record 0011 section 7.6.2.
 * Version 1 is little endian: u16 version, u16 length, then u32 sequence,
 * generation, attempt, phase (1 Claimed, 2 Result), outcome, restart
 * boundary, and CRC of the preceding bytes. Claimed zeros both result
 * fields. Fixed offsets keep padding and target word size off disk.
 */
#define RECEIPT_VERSION 1
#define CRC_OFFSET 28

struct receipt_scan {
    struct rdch_receipt matching;
    rdch_u32 newest;
    unsigned newest_slot;
    unsigned matching_slot;
    enum rdch_receipt_status state;
};

static rdch_u32 get32(const rdch_u8 *bytes)
{
    return (rdch_u32)bytes[0] | ((rdch_u32)bytes[1] << 8) |
        ((rdch_u32)bytes[2] << 16) | ((rdch_u32)bytes[3] << 24);
}

static void put32(rdch_u8 *bytes, rdch_u32 word)
{
    bytes[0] = (rdch_u8)word;
    bytes[1] = (rdch_u8)(word >> 8);
    bytes[2] = (rdch_u8)(word >> 16);
    bytes[3] = (rdch_u8)(word >> 24);
}

static int result_fields_valid(rdch_u32 outcome, rdch_u32 boundary)
{
    return outcome <= 6 && ((outcome == 4) == (boundary != 0));
}

static int same_key(const struct rdch_receipt_key *a,
    const struct rdch_receipt_key *b)
{
    return a->generation == b->generation && a->attempt == b->attempt;
}

static void encode(rdch_u8 *bytes, const struct rdch_receipt *record)
{
    bytes[0] = RECEIPT_VERSION;
    bytes[1] = 0;
    bytes[2] = RDCH_RECEIPT_SIZE;
    bytes[3] = 0;
    put32(bytes + 4, record->sequence);
    put32(bytes + 8, record->key.generation);
    put32(bytes + 12, record->key.attempt);
    put32(bytes + 16, record->phase == RDCH_RECEIPT_CLAIMED ? 1 : 2);
    put32(bytes + 20, record->outcome);
    put32(bytes + 24, record->restart_boundary);
    put32(bytes + CRC_OFFSET, rdch_crc32(0, bytes, CRC_OFFSET));
}

static enum rdch_receipt_status read_record(const struct rdch_receipt_io *io,
    void *ctx, unsigned slot, rdch_u8 *bytes, struct rdch_receipt *record)
{
    unsigned length = 0;
    rdch_u32 phase;
    enum rdch_receipt_read state = io->read_slot(ctx, slot, bytes, &length);

    if (state == RDCH_RECEIPT_MISSING)
        return RDCH_RECEIPT_ABSENT;
    if (state != RDCH_RECEIPT_PRESENT)
        return RDCH_RECEIPT_INDETERMINATE;
    /* A future schema need not use the current slot length or CRC. */
    if (length >= 2 && (bytes[0] != RECEIPT_VERSION || bytes[1] != 0))
        return RDCH_RECEIPT_INCOMPATIBLE;
    if (length != RDCH_RECEIPT_SIZE ||
        bytes[2] != RDCH_RECEIPT_SIZE || bytes[3] != 0 ||
        get32(bytes + CRC_OFFSET) != rdch_crc32(0, bytes, CRC_OFFSET))
        return RDCH_RECEIPT_INDETERMINATE;
    record->sequence = get32(bytes + 4);
    record->key.generation = get32(bytes + 8);
    record->key.attempt = get32(bytes + 12);
    phase = get32(bytes + 16);
    record->outcome = get32(bytes + 20);
    record->restart_boundary = get32(bytes + 24);
    if (!record->sequence)
        return RDCH_RECEIPT_INDETERMINATE;
    if (phase == 1 && !record->outcome && !record->restart_boundary)
        record->phase = RDCH_RECEIPT_CLAIMED;
    else if (phase == 2 &&
        result_fields_valid(record->outcome, record->restart_boundary))
        record->phase = RDCH_RECEIPT_RESULT;
    else
        return RDCH_RECEIPT_INDETERMINATE;
    return record->phase;
}

static void scan(const struct rdch_receipt_io *io, void *ctx,
    const struct rdch_receipt_key *key, rdch_u8 *bytes,
    struct receipt_scan *found)
{
    struct rdch_receipt record;
    enum rdch_receipt_status state;
    int uncertain = 0;
    unsigned slot;

    found->newest = 0;
    found->newest_slot = 0;
    found->matching.sequence = 0;
    found->state = RDCH_RECEIPT_ABSENT;
    for (slot = 0; slot < 2; ++slot) {
        state = read_record(io, ctx, slot, bytes, &record);
        if (state == RDCH_RECEIPT_INCOMPATIBLE) {
            found->state = state;
            return;
        }
        if (state == RDCH_RECEIPT_INDETERMINATE)
            uncertain = 1;
        if (state != RDCH_RECEIPT_CLAIMED && state != RDCH_RECEIPT_RESULT)
            continue;
        if (record.sequence > found->newest) {
            found->newest = record.sequence;
            found->newest_slot = slot;
        }
        if (!same_key(&record.key, key))
            continue;
        if (record.sequence == found->matching.sequence) {
            found->state = RDCH_RECEIPT_INDETERMINATE;
            return;
        }
        if (record.sequence > found->matching.sequence) {
            found->matching = record;
            found->matching_slot = slot;
            found->state = state;
        }
    }
    if (!found->matching.sequence && uncertain)
        found->state = RDCH_RECEIPT_INDETERMINATE;
}

enum rdch_receipt_status rdch_receipt_lookup(const struct rdch_receipt_io *io,
    void *ctx, const struct rdch_receipt_key *key, rdch_u8 *bytes,
    struct rdch_receipt *record)
{
    struct receipt_scan found;

    scan(io, ctx, key, bytes, &found);
    if (found.state == RDCH_RECEIPT_CLAIMED || found.state == RDCH_RECEIPT_RESULT)
        *record = found.matching;
    return found.state;
}

static int flush_and_verify(const struct rdch_receipt_io *io, void *ctx,
    unsigned slot, rdch_u8 *bytes, const struct rdch_receipt *expected)
{
    struct rdch_receipt actual;

    return io->flush_slot(ctx, slot) &&
        read_record(io, ctx, slot, bytes, &actual) == expected->phase &&
        actual.sequence == expected->sequence &&
        same_key(&actual.key, &expected->key) &&
        actual.outcome == expected->outcome &&
        actual.restart_boundary == expected->restart_boundary;
}

static enum rdch_receipt_status publish(const struct rdch_receipt_io *io,
    void *ctx, unsigned slot, rdch_u8 *bytes, struct rdch_receipt *record,
    rdch_u32 newest)
{
    if (newest == 0xffffffffUL)
        return RDCH_RECEIPT_REFUSED;
    record->sequence = newest + 1;
    encode(bytes, record);
    if (!io->write_slot(ctx, slot, bytes, RDCH_RECEIPT_SIZE) ||
        !flush_and_verify(io, ctx, slot, bytes, record))
        return RDCH_RECEIPT_IO_ERROR;
    return RDCH_RECEIPT_OK;
}

enum rdch_receipt_status rdch_receipt_claim(const struct rdch_receipt_io *io,
    void *ctx, const struct rdch_receipt_key *key, rdch_u8 *bytes)
{
    struct receipt_scan found;
    struct rdch_receipt record;
    unsigned slot;

    scan(io, ctx, key, bytes, &found);
    if (found.state != RDCH_RECEIPT_ABSENT)
        return found.state;
    slot = found.newest ? 1 - found.newest_slot : 0;
    record.key = *key;
    record.phase = RDCH_RECEIPT_CLAIMED;
    record.outcome = 0;
    record.restart_boundary = 0;
    return publish(io, ctx, slot, bytes, &record, found.newest);
}

enum rdch_receipt_status rdch_receipt_result(const struct rdch_receipt_io *io,
    void *ctx, const struct rdch_receipt_key *key, rdch_u32 outcome,
    rdch_u32 boundary, rdch_u8 *bytes)
{
    struct receipt_scan found;
    struct rdch_receipt record;

    if (!result_fields_valid(outcome, boundary))
        return RDCH_RECEIPT_REFUSED;
    scan(io, ctx, key, bytes, &found);
    if (found.state == RDCH_RECEIPT_ABSENT)
        return RDCH_RECEIPT_REFUSED;
    if (found.state != RDCH_RECEIPT_CLAIMED)
        return found.state;
    record.key = *key;
    record.phase = RDCH_RECEIPT_RESULT;
    record.outcome = outcome;
    record.restart_boundary = boundary;
    /* Keep Claim independently readable if the Result write tears. */
    return publish(io, ctx, 1 - found.matching_slot, bytes, &record,
        found.newest);
}

enum rdch_receipt_status rdch_receipt_finish(const struct rdch_receipt_io *io,
    void *ctx, const struct rdch_receipt_key *key, int already_closed,
    rdch_receipt_checkpoint checkpoint, void *progress, rdch_u8 *bytes)
{
    struct receipt_scan found;
    const struct rdch_receipt *record = 0;
    unsigned slot, length;

    scan(io, ctx, key, bytes, &found);
    if (found.state == RDCH_RECEIPT_INCOMPATIBLE)
        return found.state;
    if (!already_closed) {
        if (found.state == RDCH_RECEIPT_ABSENT)
            return found.state;
        if (found.state == RDCH_RECEIPT_CLAIMED ||
            found.state == RDCH_RECEIPT_RESULT) {
            /* A failed Run flush can leave a visible, volatile receipt. */
            if (!flush_and_verify(io, ctx, found.matching_slot, bytes,
                &found.matching))
                return RDCH_RECEIPT_IO_ERROR;
            record = &found.matching;
        }
        if (!checkpoint(progress, found.state, record))
            return RDCH_RECEIPT_IO_ERROR;
    }
    for (slot = 0; slot < 2; ++slot) {
        length = 0;
        if (!io->delete_slot(ctx, slot) || !io->flush_slot(ctx, slot) ||
            io->read_slot(ctx, slot, bytes, &length) != RDCH_RECEIPT_MISSING)
            return RDCH_RECEIPT_IO_ERROR;
    }
    return RDCH_RECEIPT_OK;
}
