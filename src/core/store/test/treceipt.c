/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "receipt.h"
#include "rdchcrc.h"
#include "fakestore.h"

static FakeStore store;
static rdch_u32 checkpoint_read_edge;
static const struct rdch_receipt_key key = { 9, 3 };
static const struct rdch_receipt_key old_install = { 8, 3 };
static const struct rdch_receipt_key old_attempt = { 9, 2 };
static const char *const name[2] = {
    RDCH_RECEIPT_SLOT0, RDCH_RECEIPT_SLOT1
};

static enum rdch_receipt_read read_slot(void *ctx, unsigned slot,
    rdch_u8 *bytes, unsigned *length)
{
    rdch_u32 size, count;
    FakeResult rc = fake_size(ctx, name[slot], &size);

    if (rc == FAKE_MISSING)
        return RDCH_RECEIPT_MISSING;
    if (rc != FAKE_OK)
        return RDCH_RECEIPT_UNREADABLE;
    count = size > RDCH_RECEIPT_SIZE ? RDCH_RECEIPT_SIZE : size;
    if (count && fake_read(ctx, name[slot], 0, bytes, count) != FAKE_OK)
        return RDCH_RECEIPT_UNREADABLE;
    *length = size > RDCH_RECEIPT_SIZE ? RDCH_RECEIPT_SIZE + 1 : (unsigned)size;
    return RDCH_RECEIPT_PRESENT;
}

static int write_slot(void *ctx, unsigned slot, const rdch_u8 *bytes,
    unsigned length)
{
    rdch_u32 size;
    FakeResult rc = fake_size(ctx, name[slot], &size);

    if (rc == FAKE_OK && size > length) {
        if (fake_delete(ctx, name[slot]) != FAKE_OK)
            return 0;
        rc = FAKE_MISSING;
    }
    if (rc == FAKE_MISSING)
        rc = fake_create(ctx, name[slot]);
    return rc == FAKE_OK &&
        fake_write(ctx, name[slot], 0, bytes, length) == FAKE_OK;
}

static int flush_slot(void *ctx, unsigned slot)
{
    FakeResult rc = fake_flush_data(ctx, name[slot]);

    return (rc == FAKE_OK || rc == FAKE_MISSING) &&
        fake_namespace(ctx) == FAKE_OK;
}

static int delete_slot(void *ctx, unsigned slot)
{
    FakeResult rc = fake_delete(ctx, name[slot]);

    return rc == FAKE_OK || rc == FAKE_MISSING;
}

static const struct rdch_receipt_io io = {
    read_slot, write_slot, flush_slot, delete_slot
};

static int checkpoint(void *ctx, enum rdch_receipt_status observation,
    const struct rdch_receipt *record)
{
    rdch_u8 data[2], readback[2];
    rdch_u32 length;

    assert(!fake_image(ctx, 1)->value[FAKE_C].present);
    data[0] = (rdch_u8)observation;
    data[1] = record ? (rdch_u8)record->outcome : 255;
    if (fake_reg_set(ctx, FAKE_C, data, sizeof(data)) != FAKE_OK ||
        fake_reg_flush(ctx) != FAKE_OK)
        return 0;
    checkpoint_read_edge = fake_edges(ctx) + 1;
    return fake_reg_read(ctx, FAKE_C, readback, sizeof(readback), &length) ==
           FAKE_OK && length == sizeof(data) &&
           memcmp(data, readback, sizeof(data)) == 0;
}

static enum rdch_receipt_status lookup(const struct rdch_receipt_key *id,
    struct rdch_receipt *record)
{
    rdch_u8 buffer[RDCH_RECEIPT_SIZE];
    return rdch_receipt_lookup(&io, &store, id, buffer, record);
}

static enum rdch_receipt_status claim(const struct rdch_receipt_key *id)
{
    rdch_u8 buffer[RDCH_RECEIPT_SIZE];
    return rdch_receipt_claim(&io, &store, id, buffer);
}

static enum rdch_receipt_status result(const struct rdch_receipt_key *id,
    rdch_u32 outcome, rdch_u32 boundary)
{
    rdch_u8 buffer[RDCH_RECEIPT_SIZE];
    return rdch_receipt_result(&io, &store, id, outcome, boundary, buffer);
}

static enum rdch_receipt_status fold(void)
{
    rdch_u8 buffer[RDCH_RECEIPT_SIZE];
    int closed = fake_image(&store, 1)->value[FAKE_C].present;

    return rdch_receipt_finish(&io, &store, &key, closed, checkpoint,
        &store, buffer);
}

static void claimed(void)
{
    fake_init(&store);
    assert(claim(&key) == RDCH_RECEIPT_OK);
}

static void completed(void)
{
    claimed();
    assert(result(&key, 4, 18) == RDCH_RECEIPT_OK);
}

static void publication_cuts(int after_claim)
{
    static const FakeFault faults[] = {
        FAKE_CUT, FAKE_PREFIX, FAKE_MIXED, FAKE_SHORT, FAKE_DROP
    };
    struct rdch_receipt record;
    rdch_u32 cut, edges;
    unsigned fault;
    enum rdch_receipt_status state, rc;

    fake_init(&store);
    if (after_claim)
        claimed();
    store.count_reads = 1;
    fake_restart(&store);
    assert((after_claim ? result(&key, 4, 18) : claim(&key)) ==
        RDCH_RECEIPT_OK);
    edges = fake_edges(&store);
    for (fault = 0; fault < sizeof(faults) / sizeof(faults[0]); ++fault) {
        for (cut = 0; cut <= edges + 1; ++cut) {
            fake_init(&store);
            if (after_claim)
                claimed();
            store.count_reads = 1;
            fake_arm_cut(&store, cut, faults[fault]);
            rc = after_claim ? result(&key, 4, 18) : claim(&key);
            fake_restart(&store);
            state = lookup(&key, &record);
            if (cut == edges) {
                /* Publication is already durable at exact slot readback. */
                assert(rc == RDCH_RECEIPT_IO_ERROR);
                assert(state == (after_claim ? RDCH_RECEIPT_RESULT :
                                               RDCH_RECEIPT_CLAIMED));
            }
            if (after_claim) {
                assert(state == RDCH_RECEIPT_RESULT ||
                    state == RDCH_RECEIPT_CLAIMED);
                assert(claim(&key) == state);
                if (rc == RDCH_RECEIPT_OK)
                    assert(state == RDCH_RECEIPT_RESULT);
                assert(record.sequence ==
                    (state == RDCH_RECEIPT_RESULT ? 2U : 1U));
                assert(record.restart_boundary ==
                    (state == RDCH_RECEIPT_RESULT ? 18U : 0U));
            } else {
                assert(state == RDCH_RECEIPT_CLAIMED ||
                    state == RDCH_RECEIPT_ABSENT ||
                    state == RDCH_RECEIPT_INDETERMINATE);
                if (rc == RDCH_RECEIPT_OK)
                    assert(state == RDCH_RECEIPT_CLAIMED);
                assert(claim(&key) == (state == RDCH_RECEIPT_ABSENT ?
                    RDCH_RECEIPT_OK : state));
            }
        }
    }
}

static void progress_is(enum rdch_receipt_status state, unsigned outcome)
{
    rdch_u8 bytes[2];
    rdch_u32 length;

    assert(fake_reg_read(&store, FAKE_C, bytes, sizeof(bytes), &length) ==
           FAKE_OK);
    assert(length == sizeof(bytes) && bytes[0] == state && bytes[1] == outcome);
}

static void retirement_cuts(void)
{
    struct rdch_receipt record;
    rdch_u32 cut, edges, checkpoint_edge;
    unsigned fault;
    enum rdch_receipt_status state, rc;

    completed();
    store.count_reads = 1;
    fake_restart(&store);
    assert(fold() == RDCH_RECEIPT_OK);
    edges = fake_edges(&store);
    checkpoint_edge = checkpoint_read_edge;
    assert(checkpoint_edge < edges);
    for (fault = 0; fault < 2; ++fault) {
        for (cut = 0; cut <= edges + 1; ++cut) {
            completed();
            store.count_reads = 1;
            fake_arm_cut(&store, cut, fault ? FAKE_DROP : FAKE_CUT);
            rc = fold();
            fake_restart(&store);
            state = lookup(&key, &record);
            if (cut == checkpoint_edge) {
                assert(rc != RDCH_RECEIPT_OK);
                assert(state == RDCH_RECEIPT_RESULT);
                progress_is(RDCH_RECEIPT_RESULT, 4);
            }
            if (cut == edges) {
                assert(rc != RDCH_RECEIPT_OK);
                assert(state == RDCH_RECEIPT_ABSENT);
            }
            assert(fake_image(&store, 1)->value[FAKE_C].present ||
                state == RDCH_RECEIPT_RESULT);
            assert(fold() == RDCH_RECEIPT_OK);
            fake_restart(&store);
            progress_is(RDCH_RECEIPT_RESULT, 4);
            assert(lookup(&key, &record) == RDCH_RECEIPT_ABSENT);
            assert(fold() == RDCH_RECEIPT_OK);
        }
    }
}

static void put_bytes(unsigned slot, const rdch_u8 *bytes, rdch_u32 length)
{
    assert(fake_write(&store, name[slot], 0, bytes, length) == FAKE_OK);
    assert(flush_slot(&store, slot));
}

static void torn_result(void)
{
    struct rdch_receipt record;
    rdch_u32 flush_edge;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];

    fake_init(&store);
    assert(claim(&old_attempt) == RDCH_RECEIPT_OK);
    assert(claim(&key) == RDCH_RECEIPT_OK);
    fake_restart(&store);
    fake_fail(&store, FAKE_OP_FLUSH_DATA, 1, FAKE_IO);
    assert(result(&key, 4, 18) == RDCH_RECEIPT_IO_ERROR);
    flush_edge = fake_edges(&store);
    fake_restart(&store);
    fake_arm_cut(&store, flush_edge, FAKE_PREFIX);
    assert(result(&key, 4, 18) == RDCH_RECEIPT_IO_ERROR);
    fake_restart(&store);
    assert(fake_read(&store, name[0], 0, bytes, sizeof(bytes)) == FAKE_OK);
    assert(bytes[4] == 3 && bytes[12] == key.attempt && bytes[16] == 1);
    assert(lookup(&key, &record) == RDCH_RECEIPT_CLAIMED);
    assert(record.sequence == 2);
    assert(claim(&key) == RDCH_RECEIPT_CLAIMED);
}

static void invalid_sequences(void)
{
    struct rdch_receipt record;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];
    rdch_u32 crc;
    unsigned i;

    claimed();
    assert(fake_read(&store, name[0], 0, bytes, sizeof(bytes)) == FAKE_OK);
    assert(fake_create(&store, name[1]) == FAKE_OK);
    put_bytes(1, bytes, sizeof(bytes));
    assert(lookup(&key, &record) == RDCH_RECEIPT_INDETERMINATE);
    assert(claim(&key) == RDCH_RECEIPT_INDETERMINATE);

    claimed();
    memset(bytes + 4, 0xff, 4);
    crc = rdch_crc32(0, bytes, sizeof(bytes) - 4);
    for (i = 0; i < 4; ++i)
        bytes[sizeof(bytes) - 4 + i] = (rdch_u8)(crc >> (i * 8));
    put_bytes(0, bytes, sizeof(bytes));
    assert(lookup(&key, &record) == RDCH_RECEIPT_CLAIMED);
    assert(record.sequence == 0xffffffffUL);
    assert(result(&key, 0, 0) == RDCH_RECEIPT_REFUSED);
    assert(claim(&old_attempt) == RDCH_RECEIPT_REFUSED);

    fake_init(&store);
    fake_fail(&store, FAKE_OP_SIZE, 1, FAKE_IO);
    assert(claim(&key) == RDCH_RECEIPT_INDETERMINATE);
}

static void selection(void)
{
    struct rdch_receipt record;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];
    completed();
    assert(lookup(&old_install, &record) == RDCH_RECEIPT_ABSENT);
    assert(lookup(&old_attempt, &record) == RDCH_RECEIPT_ABSENT);
    assert(result(&old_attempt, 0, 0) == RDCH_RECEIPT_REFUSED);
    assert(claim(&old_install) == RDCH_RECEIPT_OK);
    assert(lookup(&old_install, &record) == RDCH_RECEIPT_CLAIMED);
    assert(record.sequence == 3);
    assert(lookup(&key, &record) == RDCH_RECEIPT_RESULT);
    assert(claim(&key) == RDCH_RECEIPT_RESULT);
    assert(result(&key, 0, 0) == RDCH_RECEIPT_RESULT);
    assert(lookup(&key, &record) == RDCH_RECEIPT_RESULT);
    assert(record.outcome == 4 && record.restart_boundary == 18);

    completed();
    assert(fake_read(&store, name[1], 0, bytes, sizeof(bytes)) == FAKE_OK);
    bytes[20] ^= 1;
    put_bytes(1, bytes, sizeof(bytes));
    assert(lookup(&key, &record) == RDCH_RECEIPT_CLAIMED);
    fake_fail(&store, FAKE_OP_SIZE, 1, FAKE_IO);
    assert(lookup(&key, &record) == RDCH_RECEIPT_INDETERMINATE);
    assert(fold() == RDCH_RECEIPT_OK);
    fake_restart(&store);
    progress_is(RDCH_RECEIPT_CLAIMED, 0);

    claimed();
    assert(result(&key, 7, 0) == RDCH_RECEIPT_REFUSED);
    assert(result(&key, 4, 0) == RDCH_RECEIPT_REFUSED);
    assert(result(&key, 0, 18) == RDCH_RECEIPT_REFUSED);

    fake_init(&store);
    assert(fake_create(&store, name[1]) == FAKE_OK);
    bytes[0] = 1;
    put_bytes(1, bytes, 1);
    assert(claim(&key) == RDCH_RECEIPT_INDETERMINATE);
    assert(fold() == RDCH_RECEIPT_OK);
    fake_restart(&store);
    progress_is(RDCH_RECEIPT_INDETERMINATE, 255);
}

static void version_integrity(void)
{
    struct rdch_receipt record;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE + 1], actual[sizeof(bytes)];
    rdch_u32 crc, size;
    unsigned i, length;

    completed();
    assert(fake_read(&store, name[1], 0, bytes, RDCH_RECEIPT_SIZE) == FAKE_OK);
    bytes[20] ^= 1;
    put_bytes(1, bytes, RDCH_RECEIPT_SIZE);
    fake_restart(&store);
    assert(lookup(&key, &record) == RDCH_RECEIPT_CLAIMED);
    assert(record.sequence == 1);
    assert(fold() == RDCH_RECEIPT_OK);
    fake_restart(&store);
    progress_is(RDCH_RECEIPT_CLAIMED, 0);

    completed();
    assert(fake_read(&store, name[1], 0, bytes, RDCH_RECEIPT_SIZE) == FAKE_OK);
    bytes[0] = 2;
    crc = rdch_crc32(0, bytes, RDCH_RECEIPT_SIZE - 4);
    for (i = 0; i < 4; ++i)
        bytes[RDCH_RECEIPT_SIZE - 4 + i] = (rdch_u8)(crc >> (i * 8));
    put_bytes(1, bytes, RDCH_RECEIPT_SIZE);
    fake_restart(&store);
    assert(lookup(&key, &record) == RDCH_RECEIPT_INCOMPATIBLE);
    assert(fold() == RDCH_RECEIPT_INCOMPATIBLE);
    assert(!fake_image(&store, 1)->value[FAKE_C].present);

    bytes[RDCH_RECEIPT_SIZE] = 0;
    for (length = 2; length <= sizeof(bytes); ++length) {
        if (length == RDCH_RECEIPT_SIZE)
            continue;
        claimed();
        assert(fake_create(&store, name[1]) == FAKE_OK);
        bytes[2] = (rdch_u8)length;
        put_bytes(1, bytes, length);
        fake_restart(&store);
        assert(lookup(&key, &record) == RDCH_RECEIPT_INCOMPATIBLE);
        assert(fold() == RDCH_RECEIPT_INCOMPATIBLE);
        assert(!fake_image(&store, 1)->value[FAKE_C].present);
        assert(checkpoint(&store, RDCH_RECEIPT_INDETERMINATE, NULL));
        assert(rdch_receipt_finish(&io, &store, &key, 1, checkpoint, &store,
                                   actual) == RDCH_RECEIPT_INCOMPATIBLE);
        progress_is(RDCH_RECEIPT_INDETERMINATE, 255);
        assert(fake_size(&store, name[1], &size) == FAKE_OK && size == length);
        assert(fake_read(&store, name[1], 0, actual, size) == FAKE_OK);
        assert(memcmp(actual, bytes, size) == 0);
    }
}

int main(void)
{
    assert(rdch_crc32(0, "123456789", 9) == 0xcbf43926UL);
    publication_cuts(0);
    publication_cuts(1);
    retirement_cuts();
    torn_result();
    invalid_sequences();
    selection();
    version_integrity();
    puts("receipt: all tests passed");
    return 0;
}
