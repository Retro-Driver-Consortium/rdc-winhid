/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "storereg.h"
#include "recover.h"

struct reg_value {
    rdch_u32 size;
    rdch_u8 bytes[RDCH_SEAL_BYTES];
    rdch_u8 record[RDCH_CAL_BYTES];
};

struct reg_run {
    const struct rdch_reg_gate *gate;
    const struct rdch_reg_path *path;
    const struct rdch_reg_request *request;
    struct rdch_reg_result *result;
    struct reg_value c, b;
    rdch_u8 record[RDCH_CAL_BYTES];
    rdch_u8 seal[RDCH_SEAL_BYTES];
    rdch_u32 token;
};

static void copy(rdch_u8 *out, const rdch_u8 *in, unsigned count)
{
    while (count--)
        *out++ = *in++;
}

static int equal(const rdch_u8 *a, const rdch_u8 *b, rdch_u32 count)
{
    while (count--)
        if (*a++ != *b++)
            return 0;
    return 1;
}

static rdch_u32 revision(const rdch_u8 *record)
{
    return (rdch_u32)record[60] | ((rdch_u32)record[61] << 8) |
           ((rdch_u32)record[62] << 16) | ((rdch_u32)record[63] << 24);
}

enum rdch_reg_terminal rdch_reg_acquire(struct rdch_reg_gate *gate,
    const struct rdch_reg_ops *ops, void *context, const struct rdch_reg_os *os)
{
    const char *name;
    enum rdch_reg_wait wait;

    gate->owned = 0;
    gate->ops = ops;
    gate->context = context;
    gate->mutex = 0;
    name = "RdcHidCalStore";
    if (!os->win9x) {
        if (os->major < 3 ||
            (os->major == 4 && os->terminal_server != 0 &&
             os->terminal_server != 1))
            return RDCH_REG_UNAVAILABLE;
        if (os->major >= 5 || (os->major == 4 && os->terminal_server == 1))
            name = "Global\\RdcHidCalStore";
    }
    if (!ops->open_mutex(context, name, !os->win9x, &gate->mutex))
        return RDCH_REG_UNAVAILABLE;
    wait = ops->wait_mutex(context, gate->mutex, 0);
    if (wait == RDCH_REG_OWNED || wait == RDCH_REG_ABANDONED) {
        gate->owned = 1;
        return RDCH_REG_CURRENT;
    }
    ops->close_mutex(context, gate->mutex);
    return wait == RDCH_REG_HELD ? RDCH_REG_BUSY : RDCH_REG_UNAVAILABLE;
}

void rdch_reg_release(struct rdch_reg_gate *gate)
{
    if (gate->owned) {
        gate->ops->release_mutex(gate->context, gate->mutex);
        gate->ops->close_mutex(gate->context, gate->mutex);
        gate->owned = 0;
    }
}

static enum rdch_reg_io flush(const struct reg_run *r)
{
    return r->gate->ops->flush(r->gate->context, r->path);
}

static enum rdch_reg_io read_value(const struct reg_run *r,
    enum rdch_reg_value value, rdch_u8 *bytes, rdch_u32 *size)
{
    return r->gate->ops->read(r->gate->context, r->path, value,
                              bytes, RDCH_SEAL_BYTES, size);
}

static enum rdch_recover_class observe(const struct reg_run *r,
    enum rdch_reg_value value, struct reg_value *v)
{
    enum rdch_reg_io io;

    io = read_value(r, value, v->bytes, &v->size);
    if (io == RDCH_REG_MISSING)
        return RDCH_A;
    if (io == RDCH_REG_BAD)
        return RDCH_D;
    if (io != RDCH_REG_OK)
        return RDCH_U;
    return rdch_seal_decode(v->record, v->bytes, v->size,
                            value == RDCH_REG_CANON) ? RDCH_V : RDCH_D;
}

static void observe_pair(struct reg_run *r,
                         struct rdch_recover_observation *o)
{
    enum rdch_recover_class c, b;

    c = observe(r, RDCH_REG_CANON, &r->c);
    b = observe(r, RDCH_REG_BACKUP, &r->b);
    if (o) {
        o->file[RDCH_INI] = c;
        o->file[RDCH_BAK] = b;
    }
}

static int matches(const struct reg_run *r, enum rdch_reg_value value,
                   const rdch_u8 *expected, rdch_u32 size)
{
    rdch_u8 bytes[RDCH_SEAL_BYTES];
    rdch_u32 length;
    enum rdch_reg_io io;

    io = read_value(r, value, bytes, &length);
    if (!expected)
        return io == RDCH_REG_MISSING;
    return io == RDCH_REG_OK && length == size && equal(bytes, expected, size);
}

static enum rdch_reg_io set_value(const struct reg_run *r,
                                  enum rdch_reg_value value)
{
    return r->gate->ops->set(r->gate->context, r->path, value,
                             r->seal, RDCH_SEAL_BYTES);
}

static int publish(struct reg_run *r, enum rdch_reg_value value)
{
    /* On 9x readback verifies only cache contents. Durability rests on flush. */
    if (set_value(r, value) != RDCH_REG_OK || flush(r) != RDCH_REG_OK) {
        observe_pair(r, 0);
        return 0;
    }
    return matches(r, value, r->seal, RDCH_SEAL_BYTES);
}

static enum rdch_recover_fact auth_fact(enum rdch_reg_auth auth)
{
    if (auth == RDCH_REG_AUTH_OK)
        return RDCH_OK;
    return auth == RDCH_REG_AUTH_DENIED ? RDCH_NO : RDCH_UNCERTAIN;
}

static enum rdch_recover_fact prepare(struct reg_run *r,
    const struct rdch_recover_observation *o, unsigned flag)
{
    const struct rdch_reg_producer *p = &r->request->producer;
    rdch_u32 seen[2], live, next;
    enum rdch_reg_auth auth;
    unsigned i;

    live = 0;
    if (p->identity) {
        auth = p->identity(p->context, r->path, &live);
        if (auth != RDCH_REG_AUTH_OK)
            return auth_fact(auth);
    }
    seen[0] = o->file[RDCH_INI] == RDCH_V ? revision(r->c.record) : 0;
    seen[1] = o->file[RDCH_BAK] == RDCH_V ? revision(r->b.record) : 0;
    if (!rdch_revision_next(seen, 2, live, &next))
        return RDCH_UNCERTAIN;
    for (i = 60; i < RDCH_CAL_BYTES; ++i) {
        r->record[i] = (rdch_u8)next;
        next >>= 8;
    }
    if (!rdch_seal_encode(r->seal, r->record))
        return RDCH_NO;
    if (p->authorize) {
        auth = p->authorize(p->context, flag, r->record, &r->token);
        if (auth != RDCH_REG_AUTH_OK)
            return auth_fact(auth);
    }
    return !p->identity || r->token ? RDCH_OK : RDCH_UNCERTAIN;
}

static void finish_write(struct reg_run *r)
{
    const struct rdch_reg_producer *p = &r->request->producer;

    copy(r->result->record, r->record, RDCH_CAL_BYTES);
    r->result->wrote = 1;
    if (r->token) {
        r->result->apply_called = 1;
        r->result->apply_result = p->apply(p->context, r->token);
        if (r->result->apply_result != 0 && r->result->apply_result != 9)
            p->cancel(p->context, r->token);
        r->token = 0;
    }
}

static void choose_repair(struct reg_run *r, unsigned action)
{
    static const rdch_u8 reset[RDCH_CAL_BYTES] = { 1, 0, RDCH_CAL_BYTES };
    const rdch_u8 *record;
    unsigned i;

    record = action == RDCH_STAGE_RESTORE ? r->b.record : r->request->reset;
    copy(r->record, record ? record : reset, RDCH_CAL_BYTES);
    /* Candidate semantics can be checked before asking for live Identity. */
    r->record[60] = 1;
    for (i = 61; i < RDCH_CAL_BYTES; ++i)
        r->record[i] = 0;
}

static void recover_read(struct reg_run *r, struct rdch_recover_observation *o,
                         const struct rdch_recover_decision *d)
{
    switch (d->arg) {
    case RDCH_READ_CANDIDATE:
        choose_repair(r, d->second);
        if ((d->second == RDCH_STAGE_RESET && (r->record[4] || r->record[5])) ||
            !rdch_seal_encode(r->seal, r->record))
            o->candidate[0] = RDCH_COMPARE_FAILED;
        else
            o->candidate[0] = RDCH_DISTINCT;
        break;
    case RDCH_READ_AUTHORIZATION:
        o->authorization = prepare(r, o, 3);
        break;
    case RDCH_READ_MATCH:
        o->match = matches(r, RDCH_REG_CANON, r->seal, RDCH_SEAL_BYTES)
                   ? RDCH_OK : RDCH_UNCERTAIN;
        if (o->match == RDCH_OK)
            o->file[RDCH_INI] = RDCH_V;
        break;
    case RDCH_READ_FINAL:
        if (o->phase == RDCH_SYNCED) {
            o->terminal_checked = matches(r, RDCH_REG_CANON, r->seal,
                                          RDCH_SEAL_BYTES);
        } else if (o->file[RDCH_INI] == RDCH_V) {
            o->terminal_checked = matches(r, RDCH_REG_CANON, r->c.bytes,
                                          r->c.size);
        } else {
            o->terminal_checked = matches(r, RDCH_REG_CANON, 0, 0) &&
                                  matches(r, RDCH_REG_BACKUP, 0, 0);
        }
        if (!o->terminal_checked)
            o->final = RDCH_UNCERTAIN;
        break;
    default:
        o->final = RDCH_UNCERTAIN;
        break;
    }
}

static enum rdch_reg_terminal recover(struct reg_run *r,
    struct rdch_recover_observation *o, int repair)
{
    struct rdch_recover_decision d;
    enum rdch_reg_io io;

    o->registry = 1;
    o->entry = o->final = RDCH_PENDING;
    o->terminal_checked = 0;
    o->file[RDCH_INI] = o->file[RDCH_BAK] = RDCH_A;
    o->phase = RDCH_NORMAL;
    o->result = o->match = o->authorization = RDCH_PENDING;
    o->candidate[0] = RDCH_UNKNOWN;
    o->binding_scope = repair ? RDCH_OK : RDCH_NO;

    for (;;) {
        d = rdch_recover(o);
        switch (d.action) {
        case RDCH_BARRIER:
            io = flush(r);
            if (io != RDCH_REG_OK &&
                (d.arg != RDCH_ENTRY || io != RDCH_REG_MISSING)) {
                /* The pair may already have changed. A snapshot cannot
                   confirm persistence after a failed barrier. */
                observe_pair(r, 0);
            }
            if (d.arg == RDCH_ENTRY) {
                if (io == RDCH_REG_MISSING)
                    o->file[RDCH_INI] = RDCH_U;
                o->entry = io == RDCH_REG_OK ? RDCH_OK : RDCH_UNCERTAIN;
                if (o->entry == RDCH_OK)
                    observe_pair(r, o);
            } else {
                o->phase = d.next;
                o->final = io == RDCH_REG_OK ? RDCH_OK : RDCH_UNCERTAIN;
            }
            break;
        case RDCH_OBSERVE:
            recover_read(r, o, &d);
            break;
        case RDCH_STAGE_RESTORE:
        case RDCH_STAGE_RESET:
            o->row = d.row;
            o->phase = d.next;
            o->result = set_value(r, RDCH_REG_CANON) == RDCH_REG_OK
                        ? RDCH_OK : RDCH_UNCERTAIN;
            if (o->result != RDCH_OK)
                observe_pair(r, 0);
            break;
        case RDCH_CANONICAL:
            if (o->phase == RDCH_SYNCED) {
                r->result->row = o->row;
                r->result->repaired = 1;
                finish_write(r);
            } else {
                r->result->row = d.row;
                copy(r->result->record, r->c.record, RDCH_CAL_BYTES);
            }
            return RDCH_REG_CURRENT;
        default:
            r->result->row = d.row;
            if (d.action == RDCH_ABSENT)
                return RDCH_REG_EMPTY;
            if (d.action == RDCH_DAMAGED)
                return RDCH_REG_DAMAGED;
            if (d.action == RDCH_UNAVAILABLE)
                return RDCH_REG_UNAVAILABLE;
            return RDCH_REG_UNCONFIRMED;
        }
    }
}

static enum rdch_reg_terminal recheck_apply(struct reg_run *r,
                                            struct rdch_recover_observation *o)
{
    unsigned row = r->result->row;
    int repaired = r->result->repaired;
    enum rdch_reg_terminal current;

    current = recover(r, o, 0);
    r->result->row = row;
    if (current == RDCH_REG_CURRENT && r->c.size == RDCH_SEAL_BYTES &&
        equal(r->c.bytes, r->seal, RDCH_SEAL_BYTES))
        return RDCH_REG_CURRENT;

    /* Registry has no staged candidate that could still become canonical. */
    r->result->wrote = r->result->repaired = 0;
    if (current == RDCH_REG_CURRENT &&
        rdch_revision_compare(revision(r->c.record), revision(r->record)) == 1)
        return RDCH_REG_SUPERSEDED;
    if (!repaired && r->request->command == RDCH_REG_WRITE &&
        ((current == RDCH_REG_EMPTY && !r->request->baseline) ||
         (current == RDCH_REG_CURRENT && r->request->baseline &&
          equal(r->c.record, r->request->baseline, RDCH_CAL_BYTES))))
        return RDCH_REG_FAILED;
    return RDCH_REG_UNCONFIRMED;
}

static int purge_value(struct reg_run *r, enum rdch_reg_value value)
{
    enum rdch_reg_io rc;

    rc = r->gate->ops->remove(r->gate->context, r->path, value);
    if ((rc != RDCH_REG_OK && rc != RDCH_REG_MISSING) ||
        flush(r) != RDCH_REG_OK) {
        observe_pair(r, 0);
        return 0;
    }
    return matches(r, value, 0, 0);
}

static enum rdch_reg_terminal write_record(struct reg_run *r,
    const struct rdch_recover_observation *o, enum rdch_reg_terminal before)
{
    const struct rdch_reg_request *q = r->request;
    rdch_u8 candidate[RDCH_SEAL_BYTES];
    enum rdch_recover_fact auth;

    if (before != RDCH_REG_CURRENT && before != RDCH_REG_EMPTY)
        return before;
    if (before == RDCH_REG_CURRENT &&
        (!q->baseline || !equal(q->baseline, r->c.record, RDCH_CAL_BYTES)))
        return RDCH_REG_STALE;
    if (before == RDCH_REG_EMPTY && q->baseline)
        return RDCH_REG_STALE;

    copy(r->record, q->record, RDCH_CAL_BYTES);
    auth = prepare(r, o, q->flag);
    if (auth != RDCH_OK)
        return auth == RDCH_NO ? RDCH_REG_UNAVAILABLE : RDCH_REG_UNCONFIRMED;
    if (before == RDCH_REG_CURRENT) {
        copy(candidate, r->seal, RDCH_SEAL_BYTES);
        if (!rdch_seal_encode(r->seal, r->c.record) ||
            !publish(r, RDCH_REG_BACKUP))
            return RDCH_REG_UNCONFIRMED;
        copy(r->seal, candidate, RDCH_SEAL_BYTES);
    }
    if (!publish(r, RDCH_REG_CANON))
        return RDCH_REG_UNCONFIRMED;
    finish_write(r);
    return RDCH_REG_CURRENT;
}

enum rdch_reg_terminal rdch_reg_run(const struct rdch_reg_gate *gate,
    const struct rdch_reg_path *path, const struct rdch_reg_request *request,
    struct rdch_reg_result *result)
{
    struct rdch_recover_observation o = { 0 };
    struct reg_run r;
    enum rdch_reg_terminal status;
    const struct rdch_reg_producer *p = &request->producer;

    result->row = 0;
    result->repaired = result->wrote = result->apply_called = 0;
    result->apply_result = 0;
    if (!gate->owned || !path->key || !*path->key ||
        path->route < RDCH_REG_KERNEL || path->route > RDCH_REG_SERIAL ||
        request->command < RDCH_REG_RECOVER_ONLY ||
        request->command > RDCH_REG_PURGE ||
        (path->view != RDCH_REG_DEFAULT &&
         (path->view != RDCH_REG_NATIVE64 || path->route != RDCH_REG_SERIAL)) ||
        (p->identity && !p->authorize) ||
        (p->authorize && (!p->apply || !p->cancel)) ||
        (request->command == RDCH_REG_WRITE &&
         (!request->record || request->flag > 2)))
        return RDCH_REG_UNAVAILABLE;

    r.gate = gate;
    r.path = path;
    r.request = request;
    r.result = result;
    r.token = 0;
    status = recover(&r, &o,
                     request->repair && request->command != RDCH_REG_PURGE);
    if (request->command == RDCH_REG_WRITE && !result->repaired)
        status = write_record(&r, &o, status);
    if (request->command == RDCH_REG_PURGE &&
        (status == RDCH_REG_CURRENT || status == RDCH_REG_DAMAGED))
        status = purge_value(&r, RDCH_REG_BACKUP) &&
                 purge_value(&r, RDCH_REG_CANON)
                 ? RDCH_REG_EMPTY : RDCH_REG_UNCONFIRMED;
    if (result->apply_called &&
        (result->apply_result == 6 || result->apply_result == 7))
        status = recheck_apply(&r, &o);
    if (r.token)
        p->cancel(p->context, r.token);
    return status;
}
