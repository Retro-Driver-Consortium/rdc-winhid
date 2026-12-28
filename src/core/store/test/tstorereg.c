/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "recover.h"
/* The common test runner links only fakestore.c as a separate fixture. */
#include "storereg_fake.c"

static struct rdch_reg_fake fake;
static struct rdch_reg_os os;
static struct rdch_reg_path path;
static struct rdch_reg_request request;
static struct rdch_reg_result result;
static rdch_u8 old[RDCH_CAL_BYTES], next[RDCH_CAL_BYTES];
static unsigned applied, cancelled, flags, authorized, apply_reply, replace_on_apply;
static rdch_u32 revision;
static enum rdch_reg_auth identity_status, authorization_status;

static enum rdch_reg_auth identity(void *ctx, const struct rdch_reg_path *p,
                                   rdch_u32 *out)
{
    assert(ctx == &fake && p == &path && fake.held);
    *out = revision;
    return identity_status;
}

static enum rdch_reg_auth authorize(void *ctx, unsigned flag,
    const rdch_u8 *record, rdch_u32 *token)
{
    assert(ctx == &fake && fake.held && record[60] > revision);
    ++authorized;
    flags = flag;
    if (authorization_status == RDCH_REG_AUTH_OK)
        *token = 42;
    return authorization_status;
}

static unsigned apply(void *ctx, rdch_u32 token)
{
    rdch_u8 record[RDCH_CAL_BYTES], seal[RDCH_SEAL_BYTES];

    assert(ctx == &fake && token == 42 && fake.held);
    assert(!memcmp(fake.store.durable.value[FAKE_C].bytes + 8,
                   fake.store.working.value[FAKE_C].bytes + 8, RDCH_CAL_BYTES));
    ++applied;
    if (replace_on_apply) {
        memcpy(record, old, sizeof(record));
        record[60] = (rdch_u8)replace_on_apply;
        assert(rdch_seal_encode(seal, record));
        assert(fake_reg_set(&fake.store, FAKE_C, seal, sizeof(seal)) == FAKE_OK);
        assert(fake_reg_flush(&fake.store) == FAKE_OK);
    }
    return apply_reply;
}

static void cancel(void *ctx, rdch_u32 token)
{
    assert(ctx == &fake && token == 42 && fake.held);
    ++cancelled;
}

static void seed(FakeValue value, enum rdch_recover_class state)
{
    rdch_u8 seal[RDCH_SEAL_BYTES];

    if (state == RDCH_A)
        return;
    assert(rdch_seal_encode(seal, old));
    if (state == RDCH_D)
        seal[0] = 0;
    if (state == RDCH_U)
        fake.unreadable[value] = 1;
    assert(fake_reg_set(&fake.store, value, seal, sizeof(seal)) == FAKE_OK);
}

static void setup(enum rdch_recover_class c, enum rdch_recover_class b)
{
    memset(&fake, 0, sizeof(fake));
    fake_init(&fake.store);
    fake.key = 1;
    os.win9x = 0;
    os.major = 4;
    os.terminal_server = 0;
    path.key = "Installed binding";
    path.route = RDCH_REG_KERNEL;
    path.view = RDCH_REG_DEFAULT;
    memset(&request, 0, sizeof(request));
    applied = cancelled = flags = authorized = 0;
    apply_reply = 9;
    replace_on_apply = 0;
    revision = 10;
    identity_status = authorization_status = RDCH_REG_AUTH_OK;
    old[0] = 1;
    old[2] = RDCH_CAL_BYTES;
    old[50] = 1;
    old[60] = 8;
    memcpy(next, old, sizeof(next));
    next[50] = 0;
    seed(FAKE_C, c);
    seed(FAKE_B, b);
    assert(fake_reg_flush(&fake.store) == FAKE_OK);
    fake_restart(&fake.store);
}

static void live(void)
{
    request.producer.context = &fake;
    request.producer.identity = identity;
    request.producer.authorize = authorize;
    request.producer.apply = apply;
    request.producer.cancel = cancel;
}

static enum rdch_reg_terminal run(void)
{
    struct rdch_reg_gate gate;
    enum rdch_reg_terminal status;

    status = rdch_reg_acquire(&gate, &rdch_reg_fake_ops, &fake, &os);
    if (status == RDCH_REG_CURRENT) {
        status = rdch_reg_run(&gate, &path, &request, &result);
        rdch_reg_release(&gate);
        assert(!fake.held && !fake.open);
    }
    return status;
}

struct value_snapshot {
    int present;
    rdch_u32 length;
    rdch_u8 bytes[RDCH_SEAL_BYTES];
};

static struct value_snapshot snapshot(const FakeData *data)
{
    struct value_snapshot value = { 0 };

    value.present = data->present;
    if (data->present) {
        assert(data->length <= sizeof(value.bytes));
        value.length = data->length;
        memcpy(value.bytes, data->bytes, data->length);
    }
    return value;
}

static void check_value(const FakeData *data, const struct value_snapshot *value)
{
    assert(data->present == value->present);
    if (value->present) {
        assert(data->length == value->length);
        assert(!memcmp(data->bytes, value->bytes, value->length));
    }
}

static void check_pair(FakeValue which, const struct value_snapshot *value)
{
    check_value(&fake.store.working.value[which], value);
    check_value(&fake.store.durable.value[which], value);
}

enum pair_authority { NO_SCOPE, DENIED, UNKNOWN, GRANTED };

static void pair_setup(enum rdch_recover_class c, enum rdch_recover_class b,
                       enum pair_authority authority)
{
    setup(c, b);
    live();
    request.repair = authority != NO_SCOPE;
    if (authority == DENIED)
        authorization_status = RDCH_REG_AUTH_DENIED;
    if (authority == UNKNOWN)
        identity_status = RDCH_REG_AUTH_UNKNOWN;
}

static void pair_case(enum rdch_recover_class c, enum rdch_recover_class b,
                      enum pair_authority authority)
{
    enum rdch_reg_terminal expected, after_cut;
    struct value_snapshot canon, backup, restored;
    rdch_u8 record[RDCH_CAL_BYTES];
    unsigned row, edge, total, fault, repair, survived, commit;

    pair_setup(c, b, authority);
    canon = snapshot(&fake.store.durable.value[FAKE_C]);
    backup = snapshot(&fake.store.durable.value[FAKE_B]);
    if (c == RDCH_U || b == RDCH_U) {
        expected = RDCH_REG_UNAVAILABLE;
        row = 16;
    } else if (c == RDCH_V) {
        expected = RDCH_REG_CURRENT;
        row = 17;
    } else if (c == RDCH_A && b == RDCH_A) {
        expected = RDCH_REG_EMPTY;
        row = 18;
    } else {
        row = b == RDCH_V ? 19 : (authority == NO_SCOPE ? 21 : 20);
        expected = authority == GRANTED ? RDCH_REG_CURRENT :
                   authority == UNKNOWN ? RDCH_REG_UNCONFIRMED : RDCH_REG_DAMAGED;
    }
    repair = expected == RDCH_REG_CURRENT && c != RDCH_V;
    restored = canon;
    if (repair) {
        memset(record, 0, sizeof(record));
        record[0] = 1;
        record[2] = RDCH_CAL_BYTES;
        if (b == RDCH_V)
            memcpy(record, old, sizeof(record));
        record[60] = 11;
        restored.present = 1;
        restored.length = RDCH_SEAL_BYTES;
        assert(rdch_seal_encode(restored.bytes, record));
    }

    assert(run() == expected && result.row == row);
    assert(result.repaired == (int)repair && applied == repair);
    if (repair)
        assert(!memcmp(result.record, record, sizeof(record)) && flags == 3);
    check_pair(FAKE_C, &restored);
    check_pair(FAKE_B, &backup);
    total = fake.calls;
    commit = fake.flush_call;

    for (fault = FAKE_CUT; fault <= FAKE_DROP; ++fault)
        for (edge = 0; edge <= total; ++edge) {
            pair_setup(c, b, authority);
            if (edge) {
                fake.cut_call = edge;
                fake.cut_fault = (FakeFault)fault;
            } else {
                fake_arm_cut(&fake.store, 0, (FakeFault)fault);
            }
            after_cut = run();
            assert(fake.store.crashed);
            assert(after_cut == RDCH_REG_UNAVAILABLE ||
                   after_cut == RDCH_REG_UNCONFIRMED);
            assert(!result.wrote && !result.repaired && !applied);
            check_value(&fake.store.durable.value[FAKE_B], &backup);
            survived = repair &&
                (edge > commit || (edge == commit && fault != FAKE_DROP));
            check_value(&fake.store.durable.value[FAKE_C],
                        survived ? &restored : &canon);

            fake_restart(&fake.store);
            fake.cut_call = 0;
            assert(run() == expected);
            assert(result.row == (survived ? 17U : row));
            assert(result.repaired == (int)(repair && !survived));
            assert(applied == (repair && !survived));
            check_pair(FAKE_C, &restored);
            check_pair(FAKE_B, &backup);
            assert(run() == expected && !result.wrote && !result.repaired);
            assert(result.row == (repair ? 17U : row));
            assert(applied == (repair && !survived));
            check_pair(FAKE_C, &restored);
            check_pair(FAKE_B, &backup);
        }
}

static void pairs(void)
{
    enum rdch_recover_class c, b;
    enum pair_authority authority;

    for (authority = NO_SCOPE; authority <= GRANTED; ++authority)
        for (c = RDCH_A; c <= RDCH_U; ++c)
            for (b = RDCH_A; b <= RDCH_U; ++b)
                pair_case(c, b, authority);
}

static void denied_delivery(void)
{
    struct value_snapshot canon, backup;
    rdch_u8 delivered[RDCH_CAL_BYTES];

    pair_setup(RDCH_D, RDCH_V, DENIED);
    canon = snapshot(&fake.store.durable.value[FAKE_C]);
    backup = snapshot(&fake.store.durable.value[FAKE_B]);
    assert(run() == RDCH_REG_DAMAGED && result.row == 19);
    assert(!result.wrote && !result.repaired && !result.apply_called);
    assert(!applied && authorized == 1 && flags == 3 && !cancelled);
    check_pair(FAKE_C, &canon);
    check_pair(FAKE_B, &backup);
    /* Delivery validates a separate snapshot without claiming durability. */
    assert(!rdch_seal_decode(delivered, canon.bytes, canon.length, 1));
    backup = snapshot(&fake.store.working.value[FAKE_B]);
    assert(backup.present);
    assert(rdch_seal_decode(delivered, backup.bytes, backup.length, 0));
    assert(!memcmp(delivered, old, sizeof(delivered)));
}

static void gates(void)
{
    struct rdch_reg_gate first, second;

    setup(RDCH_D, RDCH_V);
    os.terminal_server = 1;
    fake.abandoned = 1;
    assert(rdch_reg_acquire(&first, &rdch_reg_fake_ops, &fake, &os) ==
           RDCH_REG_CURRENT);
    assert(!strcmp(fake.name, "Global\\RdcHidCalStore") && fake.nt);
    assert(!fake.abandoned);
    assert(rdch_reg_acquire(&second, &rdch_reg_fake_ops, &fake, &os) ==
           RDCH_REG_BUSY);
    assert(fake.held && fake.open == 1 && !fake.calls);
    assert(rdch_reg_run(&first, &path, &request, &result) == RDCH_REG_DAMAGED);
    rdch_reg_release(&first);
    assert(!fake.held && !fake.open);

    fake.held = 1;
    assert(run() == RDCH_REG_BUSY && fake.held && !fake.open);
    fake.inaccessible = 1;
    assert(run() == RDCH_REG_UNAVAILABLE);
    fake.inaccessible = fake.held = 0;
    os.terminal_server = -1;
    assert(run() == RDCH_REG_UNAVAILABLE);
    os.major = 5;
    assert(run() == RDCH_REG_DAMAGED);
    assert(!strcmp(fake.name, "Global\\RdcHidCalStore"));
    os.win9x = 1;
    assert(run() == RDCH_REG_DAMAGED);
    assert(!strcmp(fake.name, "RdcHidCalStore") && !fake.nt);
}

static void repair(void)
{
    setup(RDCH_D, RDCH_V);
    request.repair = 1;
    live();
    identity_status = RDCH_REG_AUTH_UNKNOWN;
    assert(run() == RDCH_REG_UNCONFIRMED && !applied && !authorized);
    identity_status = RDCH_REG_AUTH_OK;
    assert(run() == RDCH_REG_CURRENT && result.repaired && applied == 1);
    assert(flags == 3 && result.record[60] == 11 && result.apply_result == 9);
    assert(fake.store.durable.value[FAKE_B].bytes[68] == 8);

    setup(RDCH_D, RDCH_D);
    request.repair = 1;
    live();
    assert(run() == RDCH_REG_CURRENT && result.repaired && applied == 1);
    assert(flags == 3 && result.record[4] == 0 && result.record[60] == 11);
    assert(fake.store.durable.value[FAKE_B].bytes[0] == 0);
}

static void write_request(void)
{
    request.command = RDCH_REG_WRITE;
    request.baseline = old;
    request.record = next;
    live();
}

static void retry(void)
{
    struct value_snapshot prior, candidate;
    rdch_u8 record[RDCH_CAL_BYTES];

    setup(RDCH_V, RDCH_A);
    prior = snapshot(&fake.store.durable.value[FAKE_C]);
    write_request();
    fake_fail(&fake.store, FAKE_OP_REG_FLUSH, 4, FAKE_IO);
    assert(run() == RDCH_REG_UNCONFIRMED && !applied && cancelled == 1);
    candidate = snapshot(&fake.store.working.value[FAKE_C]);
    memcpy(record, next, sizeof(record));
    record[60] = 11;
    assert(candidate.length == RDCH_SEAL_BYTES);
    assert(rdch_seal_encode(candidate.bytes, record));
    check_value(&fake.store.working.value[FAKE_C], &candidate);
    check_value(&fake.store.durable.value[FAKE_C], &prior);

    fake_fail(&fake.store, FAKE_OP_REG_FLUSH, 1, FAKE_IO);
    assert(run() == RDCH_REG_UNCONFIRMED && !result.wrote &&
           !result.apply_called && !applied && cancelled == 1);
    assert(authorized == 1);
    check_value(&fake.store.working.value[FAKE_C], &candidate);
    check_value(&fake.store.durable.value[FAKE_C], &prior);

    assert(run() == RDCH_REG_STALE && !applied);
    check_pair(FAKE_C, &candidate);
    request.command = RDCH_REG_RECOVER_ONLY;
    assert(run() == RDCH_REG_CURRENT && !result.apply_called);
    assert(!memcmp(result.record, record, sizeof(record)));
}

static void cuts(void)
{
    unsigned edge, total;
    unsigned fault;
    unsigned saved;

    setup(RDCH_V, RDCH_A);
    write_request();
    assert(run() == RDCH_REG_CURRENT && result.wrote && applied == 1);
    total = fake.calls;
    for (fault = FAKE_CUT; fault <= FAKE_DROP; ++fault)
        for (edge = 0; edge <= total; ++edge) {
            setup(RDCH_V, RDCH_A);
            write_request();
            if (edge) {
                fake.cut_call = edge;
                fake.cut_fault = (FakeFault)fault;
            } else {
                fake_arm_cut(&fake.store, 0, (FakeFault)fault);
            }
            assert(run() != RDCH_REG_CURRENT && !applied);
            fake_restart(&fake.store);
            fake.cut_call = 0;
            request.command = RDCH_REG_RECOVER_ONLY;
            assert(run() == RDCH_REG_CURRENT);
            saved = result.record[60];
            assert(saved == 8 || saved == 11);
            if (saved == 11)
                assert(fake.store.durable.value[FAKE_B].bytes[68] == 8);
            assert(run() == RDCH_REG_CURRENT && result.record[60] == saved);
            if (saved == 8) {
                write_request();
                assert(run() == RDCH_REG_CURRENT && result.record[60] == 11);
            }
        }
}

static void uncertain_actions(void)
{
    unsigned i;
    static const unsigned write_errors[] = { 1, 4, 6, 7, 9, 10 };
    static const unsigned repair_errors[] = { 4, 6 };
    static const unsigned purge_errors[] = { 6, 7, 9, 10 };

    for (i = 0; i < sizeof(write_errors) / sizeof(write_errors[0]); ++i) {
        setup(RDCH_V, RDCH_A);
        write_request();
        fake.error_after = write_errors[i];
        assert(run() == RDCH_REG_UNCONFIRMED && !result.wrote && !applied);
        assert(fake.calls == fake.error_after + 2);
        assert(fake.previous == 'C' && fake.last == 'B');
    }
    for (i = 0; i < sizeof(repair_errors) / sizeof(repair_errors[0]); ++i) {
        pair_setup(RDCH_D, RDCH_V, GRANTED);
        fake.error_after = repair_errors[i];
        assert(run() == RDCH_REG_UNCONFIRMED && !result.wrote && !applied);
        assert(fake.calls == fake.error_after + 2);
        assert(fake.previous == 'C' && fake.last == 'B');
        assert(fake.store.working.value[FAKE_C].bytes[68] == 11);
    }
    for (i = 0; i < sizeof(purge_errors) / sizeof(purge_errors[0]); ++i) {
        setup(RDCH_V, RDCH_V);
        request.command = RDCH_REG_PURGE;
        fake.error_after = purge_errors[i];
        assert(run() == RDCH_REG_UNCONFIRMED && !result.wrote && !applied);
        assert(fake.calls == fake.error_after + 2);
        assert(fake.previous == 'C' && fake.last == 'B');
        assert(!fake.store.working.value[FAKE_B].present);
        assert(fake.store.working.value[FAKE_C].present ==
               (fake.error_after < 9));
    }
}

static void readback_and_apply(void)
{
    setup(RDCH_V, RDCH_A);
    write_request();
    fake_fail(&fake.store, FAKE_OP_REG_READ, 4, FAKE_IO);
    assert(run() == RDCH_REG_UNCONFIRMED && !result.wrote && !applied);
    assert(fake.store.durable.value[FAKE_C].bytes[68] == 8);
    assert(fake.store.durable.value[FAKE_B].bytes[68] == 8);

    setup(RDCH_V, RDCH_A);
    write_request();
    fake_fail(&fake.store, FAKE_OP_REG_READ, 5, FAKE_IO);
    assert(run() == RDCH_REG_UNCONFIRMED && !result.wrote && !applied);
    assert(fake.store.durable.value[FAKE_C].bytes[68] == 11);

    setup(RDCH_V, RDCH_A);
    write_request();
    apply_reply = 6;
    assert(run() == RDCH_REG_CURRENT && result.wrote && applied == 1);
    assert(cancelled == 1 && result.apply_result == 6);

    setup(RDCH_V, RDCH_A);
    write_request();
    apply_reply = 7;
    replace_on_apply = 12;
    assert(run() == RDCH_REG_SUPERSEDED && !result.wrote && cancelled == 1);

    setup(RDCH_V, RDCH_A);
    write_request();
    apply_reply = 6;
    replace_on_apply = 11;
    assert(run() == RDCH_REG_UNCONFIRMED && !result.wrote && cancelled == 1);

    setup(RDCH_V, RDCH_A);
    write_request();
    apply_reply = 7;
    replace_on_apply = 8;
    assert(run() == RDCH_REG_FAILED && !result.wrote && cancelled == 1);

    setup(RDCH_V, RDCH_A);
    write_request();
    apply_reply = 7;
    fake_fail(&fake.store, FAKE_OP_REG_FLUSH, 5, FAKE_IO);
    assert(run() == RDCH_REG_UNCONFIRMED && !result.wrote && cancelled == 1);
}

static void routes_and_purge(void)
{
    setup(RDCH_A, RDCH_A);
    path.route = RDCH_REG_HOSTED;
    assert(run() == RDCH_REG_EMPTY);
    assert(fake.path.key == path.key && fake.path.route == RDCH_REG_HOSTED);
    assert(fake.path.view == RDCH_REG_DEFAULT && fake.calls);
    path.route = RDCH_REG_SERIAL;
    path.view = RDCH_REG_NATIVE64;
    request.command = RDCH_REG_WRITE;
    request.record = next;
    assert(run() == RDCH_REG_CURRENT && !fake.store.durable.value[FAKE_B].present);
    assert(fake.path.view == RDCH_REG_NATIVE64 && fake.path.route == RDCH_REG_SERIAL);

    setup(RDCH_V, RDCH_V);
    request.command = RDCH_REG_PURGE;
    fake_fail(&fake.store, FAKE_OP_REG_FLUSH, 4, FAKE_IO);
    assert(run() == RDCH_REG_UNCONFIRMED);
    assert(!fake.store.durable.value[FAKE_B].present);
    assert(fake.store.durable.value[FAKE_C].present);
    assert(run() == RDCH_REG_EMPTY && !fake.store.durable.value[FAKE_C].present);

    setup(RDCH_A, RDCH_A);
    fake.key = 0;
    assert(run() == RDCH_REG_UNAVAILABLE && fake.calls == 1);

    setup(RDCH_A, RDCH_A);
    fake_fail(&fake.store, FAKE_OP_REG_FLUSH, 1, FAKE_IO);
    assert(run() == RDCH_REG_UNCONFIRMED && fake.calls == 3);
    assert(run() == RDCH_REG_EMPTY);
}

static void legacy_and_types(void)
{
    setup(RDCH_A, RDCH_A);
    assert(fake_reg_set(&fake.store, FAKE_C, old, sizeof(old)) == FAKE_OK);
    write_request();
    assert(run() == RDCH_REG_CURRENT && applied == 1);
    assert(fake.store.durable.value[FAKE_B].length == RDCH_SEAL_BYTES);
    assert(!memcmp(fake.store.durable.value[FAKE_B].bytes + 8, old, sizeof(old)));

    setup(RDCH_V, RDCH_A);
    fake.wrong_type[FAKE_C] = 1;
    assert(fake_reg_set(&fake.store, FAKE_B, old, sizeof(old)) == FAKE_OK);
    assert(run() == RDCH_REG_DAMAGED && result.row == 21);
}

int main(void)
{
    uncertain_actions();
    pairs();
    denied_delivery();
    gates();
    repair();
    retry();
    cuts();
    readback_and_apply();
    routes_and_purge();
    legacy_and_types();
    puts("storereg: registry recovery, gating and publication passed");
    return 0;
}
