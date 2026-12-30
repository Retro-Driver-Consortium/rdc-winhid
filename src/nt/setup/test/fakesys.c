/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <stdio.h>
#include "fakesys.h"

static void trace(struct fake_system *f, enum fake_call call, enum setup_kind kind)
{
    if (f->checkpoint)
        f->checkpoint();
    if (f->calls < FAKE_TRACE) {
        f->trace[f->calls].call = call;
        f->trace[f->calls].kind = kind;
    }
    ++f->calls;
}

static struct fake_slot *slot(struct fake_system *f, const struct setup_object *o)
{
    unsigned i;
    for (i = 0; i < f->count; ++i)
        if (f->slots[i].object.kind == o->kind &&
            !strcmp(f->slots[i].object.name, o->name) &&
            !strcmp(f->slots[i].object.value, o->value))
            return &f->slots[i];
    return 0;
}

static enum setup_status read_object(void *ctx, const struct setup_object *o,
                                     struct setup_snapshot *s)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    if (f->observe)
        f->observe(FAKE_READ, o);
    trace(f, FAKE_READ, o->kind);
    if (++f->reads == f->fail_read)
        return PORT_FAILURE;
    if (p)
        *s = p->live;
    else {
        memset(s, 0, sizeof(*s));
        s->presence = STATE_ABSENT;
    }
    if (f->reads == f->corrupt_readback)
        return PORT_FAILURE;
    return PORT_OK;
}

static enum setup_status write_object(void *ctx, const struct setup_object *o,
                                      const struct setup_snapshot *s)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    if (f->agent_holds && o->kind == OBJ_FILE && f->agent.presence == STATE_PRESENT &&
        !strcmp(o->name, "RDCHID\\RDCHMON.EXE"))
        return PORT_PENDING;
    if (f->observe)
        f->observe(FAKE_WRITE, o);
    trace(f, FAKE_WRITE, o->kind);
    if (f->key_paths && o->kind == OBJ_VALUE && s->presence == STATE_PRESENT &&
        (!strcmp(o->name, "Services\\RDCPS2\\Parameters") ||
         !strcmp(o->name, "Software\\RDC\\WinHid") ||
         (f->hidi_key_paths && (!strcmp(o->name, SETUP_HIDI_KEY) ||
                                !strcmp(o->name, SETUP_HIDI_KEY "\\Parameters"))))) {
        struct setup_object key = *o;
        struct fake_slot *parent;
        key.kind = OBJ_KEY;
        key.value[0] = 0;
        parent = slot(f, &key);
        if (!parent || parent->live.presence != STATE_PRESENT)
            return PORT_CONFLICT;
    }
    if (f->key_paths && o->kind == OBJ_KEY && s->type == SETUP_KEY_CREATION) {
        struct setup_object parent = *o;
        char *leaf = strrchr(parent.name, '\\');
        if (leaf) {
            struct fake_slot *above;
            *leaf = 0;
            above = slot(f, &parent);
            if ((strchr(parent.name, '\\') && (!above || above->live.presence != STATE_PRESENT)) ||
                (p && p->live.presence == STATE_PRESENT))
                return PORT_CONFLICT;
        }
    }
    if (++f->writes == f->fail_write)
        return PORT_FAILURE;
    if (f->hold_nth && s->presence == STATE_ABSENT &&
        (o->kind == OBJ_FILE || o->kind == OBJ_SERVICE)) {
        if (!f->held_object.name[0] && ++f->deletes == f->hold_nth)
            f->held_object = *o;
        if (o->kind == f->held_object.kind && !strcmp(o->name, f->held_object.name))
            return f->hold_status;
    }
    if (!p) {
        if (f->count == FAKE_LIMIT)
            return PORT_FAILURE;
        p = &f->slots[f->count++];
        p->object = *o;
        p->durable.presence = STATE_ABSENT;
    }
    if (f->reject_loaded && o->kind == OBJ_FILE &&
        !strcmp(o->name, "RDCHID\\SETUP.EXE"))
        return PORT_CONFLICT;
    if (f->fat_fault && o->kind == OBJ_FILE && p->live.presence == STATE_PRESENT) {
        p->live = *s;
        if (f->fat_fault == 1)
            p->live.length /= 2;
        else {
            memset(&p->live, 0, sizeof(p->live));
            p->live.presence = STATE_ABSENT;
        }
        f->fat_fault = 0;
        f->fat_target = *o;
        f->fat_intermediate = p->live;
        p->durable = p->file_data = p->live;
        return PORT_FAILURE;
    }
    if (o->kind == f->fat_target.kind && !strcmp(o->name, f->fat_target.name))
        f->fat_target.name[0] = 0;
    p->live = *s;
    if ((f->key_paths && o->kind == OBJ_KEY) ||
        (f->lazy_registry && (o->kind == OBJ_VALUE || o->kind == OBJ_START)))
        p->durable = p->live;
    if (f->writes == f->partial_write) {
        p->live.bytes[0] ^= 0x80;
        return PORT_FAILURE;
    }
    return PORT_OK;
}

static enum setup_status describe_keys(void *ctx, const struct setup_step *step, int inverse,
                                       struct setup_affected *set)
{
    static const struct setup_object keys[] = {
        { OBJ_KEY, "Software\\RDC", "" }, { OBJ_KEY, "Software\\RDC\\WinHid", "" }
    };
    struct fake_system *f = ctx;
    unsigned i;
    (void)inverse;
    memset(set, 0, sizeof(*set));
    if (!f->key_paths || strcmp(step->object.name, keys[1].name))
        return PORT_OK;
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        struct fake_slot *p = slot(f, &keys[i]);
        if (!p || p->live.presence == STATE_ABSENT) {
            struct setup_effect *e = &set->related[set->count++];
            e->object = keys[i];
            e->expected.presence = e->inverse.presence = e->first_original.presence = STATE_ABSENT;
            e->intended.presence = STATE_PRESENT;
            e->intended.type = SETUP_KEY_CREATION;
            e->track = 1;
        }
    }
    return PORT_OK;
}

static enum setup_status remove_key(void *ctx, const struct setup_object *o,
                                   const struct setup_snapshot *tag)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    struct setup_snapshot absent_key = { STATE_ABSENT, 0, 0, { 0 } };
    unsigned i;
    size_t n = strlen(o->name);
    if (!p || p->live.presence == STATE_ABSENT)
        return PORT_NO_CHANGE;
    if (memcmp(&p->live, tag, sizeof(*tag)))
        return PORT_CONFLICT;
    for (i = 0; i < f->count; ++i) {
        struct fake_slot *child = &f->slots[i];
        if (child != p && child->live.presence == STATE_PRESENT &&
            (child->object.kind == OBJ_KEY || child->object.kind == OBJ_VALUE) &&
            !strncmp(child->object.name, o->name, n) &&
            (child->object.name[n] == '\\' || !child->object.name[n]))
            return PORT_CONFLICT;
    }
    return write_object(ctx, o, &absent_key);
}

enum setup_status fake_file_intermediate(void *ctx, const struct setup_step *s,
                                         const struct setup_snapshot *now)
{
    struct fake_system *f = ctx;
    return f->fat_target.kind == s->object.kind &&
           !strcmp(f->fat_target.name, s->object.name) &&
           !memcmp(now, &f->fat_intermediate, sizeof(*now)) ? PORT_OK : PORT_CONFLICT;
}

/* The fake shell completes every write it accepts. */
static enum setup_status settle_object(void *ctx, const struct setup_object *o)
{
    (void)ctx;
    return o->kind == OBJ_SHELL && o->value[0] ? PORT_OK : PORT_CONFLICT;
}

static enum setup_status flush_object(void *ctx, const struct setup_object *o)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    if (f->observe)
        f->observe(FAKE_FLUSH, o);
    trace(f, FAKE_FLUSH, o->kind);
    if (++f->flushes == f->fail_flush)
        return PORT_FAILURE;
    if (p) {
        if (f->split_file_flush && o->kind == OBJ_FILE)
            p->file_data = p->live;
        else
            p->durable = p->live;
    }
    return PORT_OK;
}

static enum setup_status flush_namespace(void *ctx, const struct setup_object *o)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    if (!f->split_file_flush || o->kind != OBJ_FILE)
        return flush_object(ctx, o);
    trace(f, FAKE_FLUSH, o->kind);
    if (++f->flushes == f->fail_flush)
        return PORT_FAILURE;
    if (p)
        p->durable = p->file_data;
    return PORT_OK;
}

static enum setup_status enumerate(void *ctx, const struct setup_object *o,
                                   unsigned index, struct setup_entry *e)
{
    struct fake_system *f = ctx;
    unsigned i;
    size_t n = strlen(o->name);
    for (i = 0; i < f->count; ++i) {
        struct fake_slot *p = &f->slots[i];
        if (p->object.kind == OBJ_KEY || p->live.presence != STATE_PRESENT ||
            strncmp(o->name, p->object.name, n) ||
            (p->object.name[n] && p->object.name[n] != '\\'))
            continue;
        if (index-- == 0) {
            memset(e, 0, sizeof(*e));
            e->object = p->object;
            return read_object(ctx, &e->object, &e->live);
        }
    }
    return PORT_NO_CHANGE;
}

void fake_power_loss(struct fake_system *f)
{
    unsigned i;
    f->backup_live = f->backup_durable;
    f->queued = f->durable_queued;
    memcpy(f->staged, f->durable_staged, f->queued * sizeof(f->staged[0]));
    for (i = 0; i < f->count; ++i) {
        f->slots[i].live = f->slots[i].file_data = f->slots[i].durable;
        f->slots[i].inf_oem = f->slots[i].durable_inf_oem;
    }
}

static enum setup_status flush_deferred(void *, const struct setup_object *);

enum setup_status fake_barrier(struct fake_system *f)
{
    unsigned i;
    if (++f->barriers == f->fail_barrier)
        return PORT_FAILURE;
    for (i = 0; i < f->count; ++i) {
        struct fake_slot *s = &f->slots[i];
        if (!memcmp(&s->live, &s->durable, sizeof(s->live)))
            continue;
        if ((s->object.kind == OBJ_DEFERRED ? flush_deferred(f, &s->object) :
             flush_object(f, &s->object)) != PORT_OK)
            return PORT_FAILURE;
        if (s->object.kind == OBJ_FILE && flush_namespace(f, &s->object) != PORT_OK)
            return PORT_FAILURE;
    }
    return PORT_OK;
}

static enum setup_status write_deferred(void *ctx, const struct setup_object *o,
                                        const struct setup_snapshot *s)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    struct fake_deferred *q;
    enum setup_status written;
    if (s->presence != STATE_PRESENT || f->queued == FAKE_QUEUE ||
        (p && p->live.presence == STATE_PRESENT))
        return PORT_CONFLICT;
    written = write_object(ctx, o, s);
    if (written != PORT_OK)
        return written;
    q = &f->queue[f->queued++];
    q->slot = (unsigned)(slot(f, o) - f->slots);
    q->delete_file = s->type == SETUP_DELETE;
    f->staged[f->queued - 1] = *s;
    return PORT_OK;
}

static enum setup_status flush_hive(void *ctx, const struct setup_object *o)
{
    struct fake_system *f = ctx;
    enum setup_status status = flush_object(ctx, o);
    unsigned i;
    if (status != PORT_OK || !f->hive_flush)
        return status;
    for (i = 0; i < f->count; ++i) {
        struct fake_slot *p = &f->slots[i];
        if (p->object.kind == OBJ_VALUE || p->object.kind == OBJ_SUBTREE ||
            p->object.kind == OBJ_SERVICE || p->object.kind == OBJ_START || p->object.kind == OBJ_KEY)
            p->durable = p->live;
    }
    return PORT_OK;
}

static enum setup_status flush_deferred(void *ctx, const struct setup_object *o)
{
    struct fake_system *f = ctx;
    enum setup_status status;
    unsigned i;
    ++f->deferred_flushes;
    status = flush_hive(ctx, o);
    if (status != PORT_OK)
        return status;
    f->durable_queued = f->queued;
    memcpy(f->durable_staged, f->staged, f->queued * sizeof(f->staged[0]));
    for (i = 0; i < f->queued; ++i) {
        struct fake_slot *p = &f->slots[f->queue[i].slot];
        p->durable = p->live;
    }
    return PORT_OK;
}

static enum setup_status configuration(void *ctx, const struct setup_object *o,
                                       struct setup_snapshot *s)
{
    struct fake_slot *p = slot(ctx, o);
    if (p && p->delete_pending)
        return PORT_PENDING;
    return read_object(ctx, o, s);
}

static enum setup_status configure(void *ctx, const struct setup_object *o,
                                   const struct setup_snapshot *s)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    enum setup_status status;
    ++f->sc_config_writes;
    if (f->hold_delete && p && o->kind == OBJ_SERVICE && s->presence == STATE_ABSENT) {
        p->delete_pending = 1;
        return PORT_PENDING;
    }
    status = write_object(ctx, o, s);
    if (status == PORT_OK)
        slot(f, o)->service_live = *s;
    return status;
}

static enum setup_status service_state(void *ctx, const struct setup_object *o,
                                       struct setup_snapshot *s)
{
    struct fake_system *f = ctx;
    ++f->sc_live_calls;
    if (f->live_service_pending && o->kind == OBJ_SERVICE)
        return PORT_PENDING;
    {
        struct fake_slot *p = slot(f, o);
        enum setup_status status = read_object(ctx, o, s);
        if (status == PORT_OK && p)
            *s = p->service_live;
        return status;
    }
}

static enum setup_status agent_state(void *ctx, const struct setup_object *o,
                                     const struct setup_snapshot *image,
                                     const struct setup_snapshot *from,
                                     const struct setup_snapshot *to)
{
    struct fake_system *f = ctx;
    ++f->agent_calls;
    if (image->presence != STATE_PRESENT ||
        (memcmp(&f->agent, from, sizeof(*from)) && memcmp(&f->agent, to, sizeof(*to)) &&
         (to->presence != STATE_ABSENT || memcmp(&f->agent, image, sizeof(*image)))))
        return PORT_CONFLICT;
    /* A stop can outlast its grace time and leave the monitor running. */
    if (f->agent_pending && to->presence == STATE_ABSENT &&
        f->agent.presence == STATE_PRESENT) {
        --f->agent_pending;
        return PORT_PENDING;
    }
    /* Or it ends without confirming that its injected input was released. */
    if (f->agent_owed && to->presence == STATE_ABSENT &&
        f->agent.presence == STATE_PRESENT) {
        --f->agent_owed;
        f->agent = *to;
        return PORT_DEFERRED;
    }
    /* Or the posted close outlasts the grace time with no evidence yet. */
    if (f->agent_timeout && to->presence == STATE_ABSENT &&
        f->agent.presence == STATE_PRESENT) {
        --f->agent_timeout;
        return PORT_DEFERRED;
    }
    if (to->presence == STATE_PRESENT && f->agent.presence != STATE_PRESENT)
        ++f->agent_starts;
    f->agent = *to;
    if (f->observe)
        f->observe(FAKE_WRITE, o);
    trace(f, FAKE_WRITE, o->kind);
    return PORT_OK;
}

static int enabled(struct fake_system *f, enum setup_kind kind, const char *name)
{
    struct setup_object o = { OBJ_START, { 0 }, { 0 } };
    struct fake_slot *s;
    o.kind = kind;
    strcpy(o.name, name);
    s = slot(f, &o);
    return s && s->durable.presence == STATE_PRESENT && s->durable.bytes[0] < 4;
}

static enum setup_status restart(void *ctx)
{
    struct fake_system *f = ctx;
    unsigned i, consumed = 0;
    struct setup_object old = { OBJ_START, "i8042prt", "" };
    struct setup_object rdc = { OBJ_SERVICE, "RDCPS2", "" };
    struct setup_object logon = { OBJ_SHELL, "Program Manager\\Startup", "RDCHMON" };
    struct setup_object monitor = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct fake_slot *s, *image;
    if (f->next_control_set) {
        f->previous_control_set = f->control_set;
        f->control_set = f->next_control_set;
        f->next_control_set = 0;
        s = f->lkg_object.name[0] ? slot(f, &f->lkg_object) : NULL;
        if (s) {
            struct setup_snapshot old_value = s->durable;
            s->durable = f->lkg_value;
            f->lkg_value = old_value;
        }
    }
    ++f->boot;
    ++f->restarts;
    trace(f, FAKE_RESTART, OBJ_DEFERRED);
    fake_power_loss(f);
    for (i = 0; i < f->count; ++i) {
        s = &f->slots[i];
        if (s->delete_pending) {
            memset(&s->live, 0, sizeof(s->live));
            s->live.presence = STATE_ABSENT;
            s->durable = s->live;
            s->delete_pending = 0;
        }
        if (s->object.kind == OBJ_SERVICE || s->object.kind == OBJ_START)
            s->service_live = s->durable;
    }
    f->hold_delete = 0;
    s = slot(f, &old);
    f->boot_stock = s && s->durable.presence == STATE_PRESENT && s->durable.bytes[0] < 4;
    s = slot(f, &rdc);
    f->boot_rdc = s && s->durable.presence == STATE_PRESENT && s->durable.bytes[0] < 4;
    f->boot_rdc_i2c = enabled(f, OBJ_SERVICE, "RDCHIDI");
    f->boot_platform_i2c = enabled(f, OBJ_START, "plathidi");
    f->boot_rdc_smb = enabled(f, OBJ_SERVICE, "RDCSMB");
    f->boot_rdc_serial = enabled(f, OBJ_SERVICE, "RDCTSER");
    f->boot_platform_smb = enabled(f, OBJ_START, "platsmb");
    for (i = 0; i < f->durable_queued; ++i) {
        const struct fake_deferred *q = &f->queue[i];
        struct fake_slot *p = &f->slots[q->slot];
        struct setup_object target = p->object;
        struct fake_slot *file;
        if (f->deferred_per_boot && consumed == f->deferred_per_boot)
            break;
        ++consumed;
        trace(f, FAKE_WRITE, OBJ_DEFERRED);
        if (f->fail_boot_entry != consumed &&
            (q->delete_file || f->staged[i].presence == STATE_PRESENT)) {
            target.kind = OBJ_FILE;
            file = slot(f, &target);
            if (!file) {
                if (f->count == FAKE_LIMIT)
                    return PORT_FAILURE;
                file = &f->slots[f->count++];
                file->object = target;
            }
            file->live = f->staged[i];
            if (q->delete_file) {
                memset(&file->live, 0, sizeof(file->live));
                file->live.presence = STATE_ABSENT;
            }
            file->file_data = file->durable = file->live;
        }
        memset(&p->live, 0, sizeof(p->live));
        p->live.presence = STATE_ABSENT;
        p->durable = p->file_data = p->live;
    }
    f->queued = f->durable_queued -= consumed;
    memmove(f->queue, f->queue + consumed, f->queued * sizeof(f->queue[0]));
    memmove(f->staged, f->staged + consumed, f->queued * sizeof(f->staged[0]));
    memcpy(f->durable_staged, f->staged, f->queued * sizeof(f->staged[0]));
    f->fail_boot_entry = 0;
    memset(&f->agent, 0, sizeof(f->agent));
    f->agent.presence = STATE_ABSENT;
    s = slot(f, &logon);
    if (!s || s->durable.presence != STATE_PRESENT) {
        strcpy(logon.name, "Start Menu\\Startup");
        s = slot(f, &logon);
    }
    image = slot(f, &monitor);
    if (s && s->durable.presence == STATE_PRESENT && image)
        f->agent = image->durable;
    return PORT_OK;
}

static enum setup_status boot(void *ctx, unsigned long *id, unsigned long *control)
{
    struct fake_system *f = ctx;
    trace(f, FAKE_READ, OBJ_DEFERRED);
    *id = f->boot;
    *control = f->control_set;
    return PORT_OK;
}

static enum setup_status verify(void *ctx, enum setup_verify what,
                                 unsigned component, const struct setup_object *function,
                                 int timed, int interactive)
{
    struct fake_system *f = ctx;
    trace(f, FAKE_VERIFY, OBJ_DEFERRED);
    ++f->verify_calls;
    f->last_verify = what;
    if (timed && f->verifier_failure)
        return PORT_FAILURE;
    if (timed && (!interactive || f->input_timeout))
        return PORT_PENDING;
    if (what >= VERIFY_RDC_SERIAL) {
        if (!function || function->kind != OBJ_DEVICE || !(component & CMP_SERIAL) ||
            f->wrong_serial_port)
            return PORT_CONFLICT;
        return f->boot_rdc_serial == (what == VERIFY_RDC_SERIAL) ? PORT_OK : PORT_CONFLICT;
    }
    if (what >= VERIFY_RDC_SMB) {
        if (!function || function->kind != OBJ_DEVICE || !(component & CMP_SMB) ||
            f->wrong_smb_owner)
            return PORT_CONFLICT;
        return f->boot_rdc_smb == (what == VERIFY_RDC_SMB) &&
               f->boot_platform_smb == (what == VERIFY_PLATFORM_SMB) ?
               PORT_OK : PORT_CONFLICT;
    }
    if (what >= VERIFY_RDC_I2C) {
        if (!function || function->kind != OBJ_DEVICE || !(component & CMP_HIDI) ||
            f->wrong_i2c_owner)
            return PORT_CONFLICT;
        return f->boot_rdc_i2c == (what == VERIFY_RDC_I2C) &&
               f->boot_platform_i2c == (what == VERIFY_PLATFORM_I2C) ?
               PORT_OK : PORT_CONFLICT;
    }
    if (what == VERIFY_BOOT)
        return PORT_OK;
    if (what == VERIFY_STOCK_INPUT)
        return f->stock_input_ok && f->boot_stock ? PORT_OK : PORT_CONFLICT;
    return f->input_ok && f->boot_rdc && !f->boot_stock ? PORT_OK : PORT_CONFLICT;
}

static enum setup_status affected(void *ctx, const struct setup_object *o,
                                  unsigned index, struct setup_entry *entry)
{
    (void)ctx;
    (void)o;
    (void)index;
    (void)entry;
    return PORT_NO_CHANGE;
}

static enum setup_status inf_association(void *ctx, const struct setup_object *o,
                                         char *name, unsigned size)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    struct setup_snapshot image;
    if (read_object(ctx, o, &image) != PORT_OK)
        return PORT_FAILURE;
    if (image.presence != STATE_PRESENT)
        return PORT_NO_CHANGE;
    if (!p || !p->inf_oem || p->inf_oem != p->durable_inf_oem ||
        p->inf_oem > 99999U || size < SETUP_OEM_NAME)
        return PORT_CONFLICT;
    if (p->inf_receipt != p->durable_inf_oem) {
        if (!f->inf_log_tie || f->inf_competing_copy)
            return PORT_CONFLICT;
        p->inf_receipt = p->durable_inf_oem;
    }
    sprintf(name, "OEM%u.INF", p->inf_oem);
    return PORT_OK;
}

static enum setup_status inf_write(void *ctx, const struct setup_object *o,
                                   const struct setup_snapshot *s)
{
    struct fake_system *f = ctx;
    ++f->inf_writes;
    return write_object(ctx, o, s);
}

static enum setup_status inf_publish(void *ctx, const struct setup_object *o,
                                     const struct setup_snapshot *s)
{
    struct fake_system *f = ctx;
    struct fake_slot *p;
    enum setup_status status;
    if (s->presence == STATE_ABSENT && f->inf_consumers)
        return PORT_PENDING;
    status = inf_write(ctx, o, s);
    p = slot(f, o);
    if (p && p->live.presence == STATE_ABSENT)
        p->inf_oem = 0;
    else if (p && !p->inf_oem)
        p->inf_oem = 41 + f->inf_next_oem++;
    if (status == PORT_OK && p && s->presence == STATE_PRESENT && f->inf_lose_receipt) {
        p->durable = p->live;
        p->durable_inf_oem = p->inf_oem;
        p->inf_receipt = 0;
        if (f->inf_unplanned.name[0]) {
            status = write_object(f, &f->inf_unplanned, &f->inf_redetection);
            if (status == PORT_OK)
                status = flush_object(f, &f->inf_unplanned);
            if (status != PORT_OK)
                return status;
        }
        return PORT_FAILURE;
    }
    return status;
}

static enum setup_status inf_flush(void *ctx, const struct setup_object *o)
{
    struct fake_system *f = ctx;
    struct fake_slot *p = slot(f, o);
    enum setup_status status = flush_object(ctx, o);
    if (status == PORT_OK && p) {
        p->durable_inf_oem = p->inf_oem;
        p->inf_receipt = p->inf_oem;
    }
    return status;
}

void fake_ports(struct fake_system *f, struct setup_ports *p)
{
    memset(p, 0, sizeof(*p));
    p->context = f;
    p->registry.describe_keys = describe_keys;
    p->registry.remove_key = remove_key;
    p->registry.read = read_object;
    p->registry.enumerate = enumerate;
    p->registry.write = write_object;
    p->registry.flush = flush_hive;
    p->files.inspect = p->files.read_deferred = p->files.read_private = read_object;
    p->files.replace = p->files.write_private = write_object;
    p->files.write_deferred = write_deferred;
    p->files.flush_file = flush_object;
    p->files.flush_namespace = flush_namespace;
    p->files.flush_deferred = flush_deferred;
    p->services.configuration = configuration;
    p->services.live = service_state;
    p->services.configure = p->services.stop = configure;
    p->services.flush_hive = flush_hive;
    p->shell.read = read_object;
    p->shell.write = write_object;
    p->shell.flush = flush_object;
    p->shell.settle = settle_object;
    p->services.affected = p->shell.affected = affected;
    p->inf.inspect = p->inf.binding = read_object;
    p->inf.enumerate = affected;
    p->inf.publish = inf_publish;
    p->inf.bind = inf_write;
    p->inf.association = inf_association;
    p->inf.flush = inf_flush;
    f->agent.presence = STATE_ABSENT;
    p->agent_state = agent_state;
    p->restart.boot = boot;
    p->restart.verify = verify;
    p->restart.request = restart;
}
