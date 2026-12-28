/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calsetup.h"
#include "rdchbind.h"
#include "../rdchmon/serialwire.h"

enum cal_query_store cal_setup_hosted_publication(rdch_u32 boot, rdch_u32 revision,
    const rdch_u8 *publication, unsigned bytes, unsigned saved_size)
{
    rdch_u32 deferred;
    if (saved_size != RDCH_SEAL_BYTES || !boot || !revision || !publication || bytes != 12 ||
        rdch_get32(publication) != boot || rdch_get32(publication + 4) != revision)
        return CAL_QUERY_STORE_PENDING;
    deferred = rdch_get32(publication + 8);
    if (deferred > 1)
        return CAL_QUERY_STORE_PENDING;
    return deferred ? CAL_QUERY_STORE_RESTART : CAL_QUERY_STORE_APPLY;
}

static int query_screen(const struct cal_query_row *q)
{
    const struct rdch_st_row *r = q->status;

    return q->in_scope && q->qualified && r->fit_required &&
           (r->kind == RDCH_ST_KIND_SCREEN || r->kind == RDCH_ST_KIND_PEN) &&
           (r->state & RDCH_ST_S_PRESENT) && !(r->state & RDCH_ST_S_NATIVE) &&
           (r->caps & (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE)) ==
               (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE) &&
           !(r->caps & RDCH_ST_CAP_OPTIONAL_FIT);
}

static int query_ready(const struct cal_query_row *q)
{
    return (q->status->caps & RDCH_ST_CAP_CAPTURE_READY) ||
           (q->configured_serial && (q->status->reason & RDCH_ST_R_SERIAL_STREAM_UNVERIFIED));
}

int cal_query_offer_row(const struct cal_query_row *rows, unsigned count, unsigned index)
{
    const struct cal_query_row *q = &rows[index];
    unsigned i;

    if (!q->group || !query_screen(q) || q->store != CAL_QUERY_STORE_EMPTY || !query_ready(q))
        return 0;
    for (i = 0; i < count; ++i) {
        const struct cal_query_row *peer = &rows[i];
        if (peer->group == q->group && query_screen(peer) &&
            (peer->status->cal_valid || (i < index && query_ready(peer))))
            return 0;
    }
    return 1;
}

enum cal_exit cal_query_result(const struct cal_query_row *rows, unsigned count,
                               int context_ready, int census_complete)
{
    unsigned i, j;
    int offer = 0, usable = 0, restart = 0, apply_or_recover = 0, pending = 0;

    if (!context_ready) return CAL_UNAVAILABLE_EXIT;
    if (!census_complete) return CAL_FAIL;
    for (i = 0; i < count; ++i) {
        const struct cal_query_row *q = &rows[i];
        int live, ready;

        if (!query_screen(q)) continue;
        if (!q->group || q->store == CAL_QUERY_STORE_UNKNOWN ||
            q->store > CAL_QUERY_STORE_PENDING)
            return CAL_FAIL;
        live = q->status->cal_valid;
        ready = 0;
        for (j = 0; j < count; ++j) {
            const struct cal_query_row *peer = &rows[j];
            if (peer->group != q->group || !query_screen(peer))
                continue;
            if (peer->store != q->store) return CAL_FAIL;
            live |= peer->status->cal_valid;
            if (query_ready(peer))
                ready = 1;
        }
        apply_or_recover |= q->store == CAL_QUERY_STORE_RECOVERY ||
                            q->store == CAL_QUERY_STORE_DAMAGED ||
                            (!live && q->store == CAL_QUERY_STORE_APPLY);
        pending |= !live && q->store == CAL_QUERY_STORE_PENDING;
        restart |= !live && q->store == CAL_QUERY_STORE_RESTART;
        offer |= !live && ready && q->store == CAL_QUERY_STORE_EMPTY;
        usable |= live || q->store == CAL_QUERY_STORE_USABLE;
    }
    if (pending) return CAL_UNAVAILABLE_EXIT;
    if (apply_or_recover) return CAL_QUERY_APPLY_OR_RECOVER;
    if (restart) return CAL_RESTART;
    if (offer) return CAL_DONE;
    return usable ? CAL_ALREADY_USABLE : CAL_SKIP;
}

int cal_finish_query(struct cal_finish *s, rdch_u32 result)
{
    if (!s->generation ||
        (s->stage != CAL_FINISH_PENDING && s->stage != CAL_FINISH_OFFERED) ||
        result == CAL_UNAVAILABLE_EXIT)
        return 0;
    if (result == CAL_DONE) {
        s->stage = CAL_FINISH_OFFERED;
    } else {
        s->stage = CAL_FINISH_COMPLETE;
        s->ordinary_first_use = 1;
        s->outcome = result == CAL_CANCEL || result > CAL_QUERY_APPLY_OR_RECOVER ?
                     CAL_FAIL : (enum cal_exit)result;
    }
    return 1;
}

int cal_finish_first_use(const struct cal_finish *s)
{
    return s->stage == CAL_FINISH_NONE ||
           (s->stage == CAL_FINISH_COMPLETE && s->ordinary_first_use);
}

int cal_finish_later(struct cal_finish *s)
{
    if (s->stage != CAL_FINISH_OFFERED || !s->generation)
        return 0;
    s->stage = CAL_FINISH_COMPLETE;
    s->outcome = CAL_SKIP;
    return 1;
}

int cal_finish_issue(struct cal_finish *s)
{
    if (!s->generation || s->permit || s->last_attempt == 0xffffffffUL ||
        (s->stage != CAL_FINISH_OFFERED && s->stage != CAL_FINISH_ACCEPTED))
        return 0;
    s->stage = CAL_FINISH_ACCEPTED;
    s->permit = ++s->last_attempt;
    return 1;
}

int cal_finish_invalidate(struct cal_finish *s, enum rdch_receipt_status status)
{
    if (s->stage != CAL_FINISH_ACCEPTED || !s->permit ||
        s->permit != s->last_attempt || status != RDCH_RECEIPT_ABSENT)
        return 0;
    s->permit = 0;
    return 1;
}

int cal_finish_key(const struct cal_finish *s, rdch_u32 generation,
                   rdch_u32 attempt, struct rdch_receipt_key *out)
{
    if (s->stage != CAL_FINISH_ACCEPTED || !generation || !attempt ||
        generation != s->generation || attempt != s->permit ||
        attempt != s->last_attempt)
        return 0;
    out->generation = generation;
    out->attempt = attempt;
    return 1;
}

int cal_finish_fold(struct cal_finish *s, enum rdch_receipt_status status,
                    const struct rdch_receipt *receipt)
{
    struct rdch_receipt_key key;
    rdch_u32 outcome = CAL_FAIL, boundary = 0;

    if (!cal_finish_key(s, s->generation, s->permit, &key))
        return 0;
    if (status == RDCH_RECEIPT_CLAIMED || status == RDCH_RECEIPT_RESULT) {
        if (!receipt || receipt->phase != status ||
            receipt->key.generation != key.generation ||
            receipt->key.attempt != key.attempt)
            return 0;
        if (status == RDCH_RECEIPT_RESULT) {
            outcome = receipt->outcome;
            boundary = receipt->restart_boundary;
            if (outcome > CAL_ALREADY_USABLE || ((boundary != 0) != (outcome == CAL_RESTART)))
                return 0;
        }
    } else if (status != RDCH_RECEIPT_INDETERMINATE) {
        return 0;
    }
    s->permit = 0;
    if (outcome == CAL_UNAVAILABLE_EXIT)
        return 1;
    s->outcome = outcome == CAL_ALREADY_USABLE ? CAL_SKIP : (enum cal_exit)outcome;
    s->stage = outcome == CAL_RESTART ? CAL_FINISH_RESTART : CAL_FINISH_COMPLETE;
    s->restart_boundary = boundary;
    return 1;
}

int cal_finish_resume(struct cal_finish *s, rdch_u32 boundary)
{
    if (s->stage != CAL_FINISH_RESTART || !s->restart_boundary ||
        !boundary || boundary == s->restart_boundary)
        return 0;
    s->stage = CAL_FINISH_COMPLETE;
    return 1;
}

struct cal_publication cal_publish(enum cal_result target, enum cal_store_outcome *outcome,
    enum cal_result (*apply_peers)(void *), enum cal_store_readback (*classify)(void *),
    void *context)
{
    struct cal_publication result;
    enum cal_result peers = CAL_OK;
    enum cal_store_readback readback = CAL_STORE_AMBIGUOUS;

    if (target == CAL_OK)
        peers = apply_peers(context);
    if (target == CAL_EXPIRED || target == CAL_STALE) {
        readback = classify(context);
        if (readback == CAL_STORE_UNREADABLE || readback == CAL_STORE_AMBIGUOUS)
            *outcome = CAL_STORE_UNCONFIRMED;
    }
    result.message = 0;
    if (target == CAL_DEFERRED) {
        result.exit_code = CAL_RESTART;
    } else if (target == CAL_OK) {
        result.exit_code = CAL_DONE;
        if (peers != CAL_OK)
            result.message = "Calibration is active on the selected screen. Some other screens did not receive the saved calibration.";
    } else {
        result.exit_code = CAL_FAIL;
        if (readback == CAL_STORE_MATCHING)
            result.message = "Calibration was saved. Apply saved calibration to use it.";
        else if (readback == CAL_STORE_NEWER)
            result.message = "Another program changed the calibration.";
        else if (readback == CAL_STORE_OLD)
            result.message = "Calibration could not be saved.";
        else if (*outcome != CAL_STORE_UNCONFIRMED)
            result.message = "Calibration could not be applied.";
    }
    return result;
}

enum cal_exit cal_unavailable_exit(int started)
{
    return started ? CAL_FAIL : CAL_UNAVAILABLE_EXIT;
}

const char *cal_hosted_root(const char *path, int nt_hosted)
{
    const char *installed = nt_hosted ?
        "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCTOUCH\\Parameters" : 0;
    return cal_store_registry_root(CAL_STORE_HOSTED, installed, path);
}


int cal_setup_reserve(struct cal_finish *step, rdch_u32 generation)
{
    static const struct cal_finish initial = {0};

    if (!step || step->stage != CAL_FINISH_NONE || !generation)
        return 0;
    *step = initial;
    step->generation = generation;
    step->stage = CAL_FINISH_PENDING;
    return 1;
}

struct setup_fold {
    const struct cal_setup_ops *ops;
    void *family;
    struct cal_finish *step;
};

static int fold_checkpoint(void *context, enum rdch_receipt_status status,
                           const struct rdch_receipt *receipt)
{
    struct setup_fold *f = context;
    return cal_finish_fold(f->step, status, receipt) &&
           f->ops->checkpoint(f->family, f->step);
}

struct cal_setup_result cal_setup_continue(const struct cal_setup_ops *ops,
    void *family, void *receipts, int interactive)
{
    struct cal_setup_result result = { CAL_UNAVAILABLE_EXIT, 0, 0, 0 };
    struct cal_finish step;
    struct setup_fold fold;
    struct rdch_receipt_key key, failed_launch = {0};
    struct rdch_receipt receipt;
    enum rdch_receipt_status status;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];
    rdch_u32 boot, observation;
    int launched = 0, choice;

    if (!ops || !ops->admit(family))
        return result;
    fold.ops = ops;
    fold.family = family;
    fold.step = &step;

reload:
    if (!ops->load(family, &step, &boot) || !step.generation)
        goto done;
    if (!interactive && step.stage == CAL_FINISH_ACCEPTED)
        goto done;
    if (step.stage == CAL_FINISH_PENDING || step.stage == CAL_FINISH_OFFERED) {
        if (!interactive) {
            if (step.stage == CAL_FINISH_OFFERED)
                goto done;
            observation = CAL_SKIP;
        } else if (!boot) {
            observation = CAL_SKIP;
        } else {
            observation = ops->query(family);
            if (observation == CAL_UNAVAILABLE_EXIT) {
                if (!ops->load(family, &step, &boot) || !step.generation)
                    goto done;
                if (!boot)
                    observation = CAL_SKIP;
            }
        }
        if (!cal_finish_query(&step, observation))
            goto done;
        if (observation == CAL_RESTART) {
            step.stage = CAL_FINISH_RESTART;
            step.restart_boundary = boot;
            step.ordinary_first_use = 0;
        }
        if (!ops->checkpoint(family, &step))
            goto done;
        if (step.stage == CAL_FINISH_OFFERED) {
            choice = ops->offer(family);
            if (choice < 0)
                goto done;
            if (!choice && (!cal_finish_later(&step) || !ops->checkpoint(family, &step)))
                goto done;
        }
    }

    if (step.last_attempt && step.stage >= CAL_FINISH_ACCEPTED) {
        key.generation = step.generation;
        key.attempt = step.last_attempt;
        if (step.permit) {
            status = rdch_receipt_finish(ops->receipt, receipts, &key, 0,
                                         fold_checkpoint, &fold, bytes);
        } else {
            status = rdch_receipt_lookup(ops->receipt, receipts, &key, bytes, &receipt);
            if (status == RDCH_RECEIPT_ABSENT) {
                status = RDCH_RECEIPT_OK;
            } else if (status != RDCH_RECEIPT_INCOMPATIBLE) {
                /* A cut can leave a folded checkpoint beside an open one. */
                if (!ops->checkpoint(family, &step))
                    goto done;
                status = rdch_receipt_finish(ops->receipt, receipts, &key, 1,
                                             fold_checkpoint, &fold, bytes);
            }
        }
        if (status == RDCH_RECEIPT_ABSENT) {
            if (!interactive || !cal_finish_invalidate(&step, status))
                goto done;
            if (key.generation == failed_launch.generation && key.attempt == failed_launch.attempt) {
                step.stage = CAL_FINISH_COMPLETE;
                step.outcome = CAL_FAIL;
            }
            if (!ops->checkpoint(family, &step))
                goto done;
        } else if (status != RDCH_RECEIPT_OK)
            goto done;
    }

    if (step.stage == CAL_FINISH_ACCEPTED && !boot) {
        step.stage = CAL_FINISH_COMPLETE;
        step.outcome = CAL_SKIP;
        step.ordinary_first_use = 1;
        if (!ops->checkpoint(family, &step))
            goto done;
    }
    if (step.stage == CAL_FINISH_OFFERED || step.stage == CAL_FINISH_ACCEPTED) {
        if (!interactive || launched || !cal_finish_issue(&step) ||
            !ops->checkpoint(family, &step))
            goto done;
        ops->leave(family);
        if (!ops->launch(family, step.permit)) {
            failed_launch.generation = step.generation;
            failed_launch.attempt = step.permit;
        }
        launched = 1;
        if (!ops->admit(family))
            return result;
        goto reload;
    }
    if (step.stage == CAL_FINISH_RESTART) {
        if (cal_finish_resume(&step, boot) && !ops->checkpoint(family, &step))
            goto done;
        result.restart = step.stage == CAL_FINISH_RESTART;
    }
    if (step.stage == CAL_FINISH_COMPLETE || step.stage == CAL_FINISH_RESTART) {
        result.confirmed = 1;
        result.outcome = step.outcome;
        result.notify = !step.ordinary_first_use || step.outcome == CAL_FAIL ||
                        step.outcome == CAL_QUERY_APPLY_OR_RECOVER;
    }
done:
    ops->leave(family);
    return result;
}

enum rdch_receipt_status cal_setup_claim(const struct rdch_receipt_io *io,
    void *context, const struct cal_finish *step, rdch_u32 generation, rdch_u32 attempt,
    struct rdch_receipt_key *key)
{
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];

    if (!cal_finish_key(step, generation, attempt, key))
        return RDCH_RECEIPT_REFUSED;
    return rdch_receipt_claim(io, context, key, bytes);
}

enum cal_exit cal_setup_client(const struct cal_setup_client_ops *ops, void *family,
    void *receipts, int run, rdch_u32 attempt)
{
    struct cal_finish step;
    struct rdch_receipt_key key;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];
    rdch_u32 boot = 0;
    enum cal_exit outcome = CAL_UNAVAILABLE_EXIT;

    if ((run != 0) != (attempt != 0))
        return CAL_FAIL;
    if (run && !ops->admit(family))
        return outcome;
    if (!ops->load(family, &step, &boot))
        goto done;
    if (!run)
        return ops->observe(family);
    if (cal_setup_claim(ops->receipt, receipts, &step, step.generation, attempt, &key) != RDCH_RECEIPT_OK) {
        outcome = CAL_FAIL;
        goto done;
    }
    outcome = ops->observe(family);
    if (outcome == CAL_DONE) {
        outcome = ops->run(family);
        if (outcome == CAL_UNAVAILABLE_EXIT)
            outcome = CAL_FAIL;
    } else if (outcome == CAL_QUERY_APPLY_OR_RECOVER) {
        ops->apply_or_recover(family);
        outcome = CAL_FAIL;
    } else if (outcome == CAL_RESTART) {
        outcome = CAL_SKIP;
    }
    if (outcome > CAL_ALREADY_USABLE || (outcome == CAL_RESTART && !boot))
        outcome = CAL_FAIL;
    if (rdch_receipt_result(ops->receipt, receipts, &key, outcome,
                            outcome == CAL_RESTART ? boot : 0, bytes) != RDCH_RECEIPT_OK)
        outcome = CAL_FAIL;
done:
    if (run)
        ops->leave(family);
    return outcome;
}

enum cal_store_outcome cal_setup_migrate(struct cal_store *store, int producer_offline)
{
    if (!store || !producer_offline)
        return CAL_STORE_UNAVAILABLE;
    return cal_store_migrate_offline(store);
}


int cal_setup_serial_binding(const char *setting, char *name, unsigned capacity,
                             struct cal_store_port *port)
{
    unsigned com, protocol;
    rdch_u32 baud;

    if (!setting || !rdch_serial_parse(setting, &com, &protocol, &baud) ||
        !rdch_bind_serial(name, capacity, com, (enum rdch_bind_protocol)(protocol - 1)))
        return 0;
    port->protocol = protocol;
    port->baud = baud;
    return 1;
}

int cal_setup_serial_auto(const char *setting)
{
    unsigned com, protocol;
    rdch_u32 baud;

    return setting && rdch_serial_parse(setting, &com, &protocol, &baud) && !protocol;
}

int cal_setup_serial_port_of(const char *setting, const char *binding,
                             struct cal_store_port *port)
{
    unsigned com, protocol, candidate, i;
    rdch_u32 baud;
    char name[64];

    if (!setting || !binding || !rdch_serial_parse(setting, &com, &protocol, &baud))
        return 0;
    /* With the controller on auto the producer's binding names the one it
     * detected (record 0013, section 7.4). */
    for (candidate = 1; candidate <= RDCH_BIND_PROTOCOLS; ++candidate) {
        if ((protocol && candidate != protocol) ||
            !rdch_bind_serial(name, sizeof(name), com,
                              (enum rdch_bind_protocol)(candidate - 1)))
            continue;
        for (i = 0; name[i] && name[i] == binding[i]; ++i)
            ;
        if (name[i] == binding[i]) {
            port->protocol = candidate;
            port->baud = baud;
            return 1;
        }
    }
    return 0;
}

static int serial_at(const struct cal_setup_serial_ops *ops, void *context,
    enum cal_setup_serial_action action, const char *parent, const char *setting, int native64)
{
    char name[256];
    struct cal_store_port port;
    unsigned count, length, view = native64 ? RDCH_REG_NATIVE64 : 0;
    int next, owned;

    if (!ops || !ops->owned || !ops->edit)
        return 0;
    /* A controller on auto has no binding before it is detected: the
     * calibration program creates the key at the first save. */
    if (action == CAL_SETUP_SERIAL_PROVISION && cal_setup_serial_auto(setting))
        return 1;
    if (action == CAL_SETUP_SERIAL_PROVISION)
        return cal_setup_serial_binding(setting, name, sizeof(name), &port) &&
               ops->owned(context, name) == 1 &&
               ops->edit(context, action, parent, name, view);
    if (!ops->next || (action != CAL_SETUP_SERIAL_RETAIN && action != CAL_SETUP_SERIAL_PURGE))
        return 0;

    for (count = 0; count < 65535; ++count) {
        next = ops->next(context, parent, view, count, name, sizeof(name));
        if (next <= 0) break;
    }
    if (count == 65535 || next != 0)
        return 0;
    /* Reverse order keeps earlier indices stable when purge removes a key. */
    while (count) {
        if (ops->next(context, parent, view, --count, name, sizeof(name)) != 1)
            return 0;
        for (length = 0; length < sizeof(name) && name[length]; ++length)
            ;
        if (length == sizeof(name))
            return 0;
        if (rdch_bind_parse(name, length) != RDCH_BIND_SERIAL)
            continue;
        owned = ops->owned(context, name);
        if (owned < 0 || (owned == 1 &&
            !ops->edit(context, action, parent, name, view)))
            return 0;
    }
    return 1;
}


int cal_setup_serial(const struct cal_setup_serial_ops *ops, void *context,
    enum cal_setup_serial_action action, const char *setting, int native64)
{
    return serial_at(ops, context, action, CAL_SETUP_SERIAL_CALIBRATION, setting, native64);
}

int cal_setup_serial_purge_retained(const struct cal_setup_serial_ops *ops, void *context,
                                  int native64)
{
    return serial_at(ops, context, CAL_SETUP_SERIAL_PURGE, CAL_SETUP_SERIAL_RETAINED, 0, native64);
}

static rdch_u32 legacy_axis(rdch_u32 dword, rdch_u32 default_value)
{
    if (dword == 0xffffffffUL) return default_value;
    if (dword & 0x80000000UL) return 0;
    return dword > 65535UL ? 65535UL : dword;
}

static int same_serial_value(const struct cal_setup_serial_value *a,
                             const struct cal_setup_serial_value *b)
{
    unsigned i;
    if (a->type != b->type || a->size != b->size || a->size > sizeof(a->bytes))
        return 0;
    for (i = 0; i < a->size; ++i)
        if (a->bytes[i] != b->bytes[i])
            return 0;
    return 1;
}

static int export_serial(const struct cal_setup_serial_registry_ops *ops, void *context,
                         const char *binding, unsigned view,
                         const struct cal_setup_serial_value from[2])
{
    struct cal_setup_serial_value to[2];
    unsigned i;

    if (!ops->ensure(context, CAL_SETUP_SERIAL_RETAINED, binding, view) ||
        !ops->snapshot(context, CAL_SETUP_SERIAL_RETAINED, binding, view, to))
        return 0;
    for (i = 0; i < 2; ++i)
        if (to[i].type && !same_serial_value(&from[i], &to[i]))
            return 0;
    for (i = 0; i < 2; ++i)
        if (from[i].type && !to[i].type &&
            !ops->store(context, CAL_SETUP_SERIAL_RETAINED, binding, view, i, &from[i]))
            return 0;
    return ops->snapshot(context, CAL_SETUP_SERIAL_RETAINED, binding, view, to) &&
           same_serial_value(&from[0], &to[0]) && same_serial_value(&from[1], &to[1]);
}

int cal_setup_serial_edit(const struct cal_setup_serial_registry_ops *ops, void *context,
    enum cal_setup_serial_action action, const char *parent, const char *binding, unsigned view)
{
    struct cal_setup_serial_value from[2];

    if (action == CAL_SETUP_SERIAL_PROVISION)
        return ops->ensure(context, parent, binding, view);
    if (action == CAL_SETUP_SERIAL_PURGE)
        return ops->remove(context, parent, binding, view, 1) &&
               ops->remove(context, parent, binding, view, 0) &&
               ops->remove_empty(context, parent, binding, view);
    return action == CAL_SETUP_SERIAL_RETAIN &&
           ops->snapshot(context, parent, binding, view, from) &&
           export_serial(ops, context, binding, view, from);
}

int cal_setup_touch_configuration(const struct cal_setup_touch_settings *legacy,
    unsigned binding_index, int already_owned, struct cal_setup_touch_settings *out)
{
    rdch_u32 rotation;
    if (!legacy || !out || binding_index || already_owned)
        return 0;

    /* Match 0002's TouchRotation and the legacy tw_config_set path in
     * RDCTOUCH, including signed DWORD conversion and reversed axes. */
    rotation = legacy->rotation == 0xffffffffUL ? 0 : legacy->rotation;
    if (!(rotation & 0x80000000UL) && rotation >= 90)
        rotation /= 90;
    out->rotation = (rotation & 3) * 90;
    out->swap = legacy->swap && legacy->swap != 0xffffffffUL;
    out->invert_x = legacy->invert_x && legacy->invert_x != 0xffffffffUL;
    out->invert_y = legacy->invert_y && legacy->invert_y != 0xffffffffUL;
    out->x_min = legacy_axis(legacy->x_min, 0);
    out->x_max = legacy_axis(legacy->x_max, 65535);
    out->y_min = legacy_axis(legacy->y_min, 0);
    out->y_max = legacy_axis(legacy->y_max, 65535);
    return 1;
}

static int reserve_serial(const struct cal_setup_serial_inventory_ops *ops,
    void *context, unsigned retained, const char *parent, const char *name, unsigned view)
{
    int owned = ops->entry(context, retained, name, view);
    return (owned == 1 || (owned == 0 && ops->exists(context, parent, name, view) == 0)) &&
           ops->mark(context, retained, name, view, 1);
}

static int inventory_serial_edit(const struct cal_setup_serial_inventory_ops *ops,
    void *context, enum cal_setup_serial_action action, unsigned retained,
    const char *name, unsigned view)
{
    const char *parent = retained ? CAL_SETUP_SERIAL_RETAINED : CAL_SETUP_SERIAL_CALIBRATION;
    int owned = ops->entry(context, retained, name, view);
    if (owned != 1)
        return owned == 0;
    if (action == CAL_SETUP_SERIAL_RETAIN) {
        struct cal_setup_serial_value from[2];
        int exists = ops->exists(context, parent, name, view);
        if (exists != 1)
            return exists == 0;
        return ops->registry->snapshot(context, parent, name, view, from) &&
               reserve_serial(ops, context, 1, CAL_SETUP_SERIAL_RETAINED, name, view) &&
               export_serial(ops->registry, context, name, view, from);
    }
    return cal_setup_serial_edit(ops->registry, context, action, parent, name, view) &&
           ops->exists(context, parent, name, view) == 0 &&
           ops->mark(context, retained, name, view, 0);
}

int cal_setup_serial_inventory(const struct cal_setup_serial_inventory_ops *ops, void *context,
    enum cal_setup_serial_action action, const char *setting, int native64)
{
    unsigned view = native64 ? RDCH_REG_NATIVE64 : 0, retained, count, length;
    struct cal_store_port port;
    char name[32];
    int next;

    /* On auto, install provisions nothing and removal takes every owned
     * serial binding. */
    if (cal_setup_serial_auto(setting)) {
        if (action == CAL_SETUP_SERIAL_PROVISION)
            return 1;
        setting = 0;
    }
    if (setting && !cal_setup_serial_binding(setting, name, sizeof(name), &port))
        return 0;
    if (action == CAL_SETUP_SERIAL_PROVISION)
        return setting && reserve_serial(ops, context, 0, CAL_SETUP_SERIAL_CALIBRATION, name, view) &&
               ops->registry->ensure(context, CAL_SETUP_SERIAL_CALIBRATION, name, view);
    if (action != CAL_SETUP_SERIAL_RETAIN && action != CAL_SETUP_SERIAL_PURGE)
        return 0;
    for (retained = 0; retained <= (unsigned)(action == CAL_SETUP_SERIAL_PURGE); ++retained) {
        if (setting) {
            if (!inventory_serial_edit(ops, context, action, retained, name, view))
                return 0;
            continue;
        }
        for (count = 0; count < 65535; ++count) {
            next = ops->next(context, retained, view, count, name, sizeof(name));
            if (next <= 0)
                break;
        }
        if (count == 65535 || next != 0)
            return 0;
        while (count) {
            --count;
            /* Registry enumeration order can change after a deletion. */
            if (ops->next(context, retained, view,
                          action == CAL_SETUP_SERIAL_PURGE ? 0 : count,
                          name, sizeof(name)) != 1)
                return 0;
            for (length = 0; length < sizeof(name) && name[length]; ++length)
                ;
            if (length == sizeof(name) || rdch_bind_parse(name, length) != RDCH_BIND_SERIAL ||
                !inventory_serial_edit(ops, context, action, retained, name, view))
                return 0;
        }
        if (action == CAL_SETUP_SERIAL_PURGE &&
            ops->next(context, retained, view, 0, name, sizeof(name)) != 0)
            return 0;
    }
    return 1;
}

int cal_serial_undetected(const struct rdch_st_row *row, int serial_source)
{
    return row->fit_required && !row->cal_valid &&
           (serial_source || (row->reason & RDCH_ST_R_SERIAL_STREAM_UNVERIFIED) != 0);
}

int cal_listed(const struct rdch_st_row *row, int reset, int serial_source)
{
    /* A serial controller left on auto and not yet detected offers no Reset,
     * and the chooser is where its detection starts. */
    if (reset)
        return (row->caps & RDCH_ST_CAP_RESET) != 0 ||
               cal_serial_undetected(row, serial_source);
    return (row->caps & RDCH_ST_CAP_SAVE) != 0;
}
