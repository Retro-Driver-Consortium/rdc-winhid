/* SPDX-License-Identifier: GPL-2.0-or-later */
#define main planner_fixtures
#include "tplan.c"
#undef main
#include <setjmp.h>
#include <stddef.h>

static struct private_store {
    unsigned char plan[sizeof(struct setup_saved_plan)];
    unsigned char progress[2][sizeof(struct setup_progress)];
    unsigned char generation[2][sizeof(struct setup_generation)];
    unsigned char header[2][sizeof(struct setup_header)];
    unsigned length[7];
} volatile_store, durable_store, other_store;
static unsigned char *storage(struct private_store *s, enum setup_store k)
{
    if (k == STORE_PLAN)
        return s->plan;
    if (k <= STORE_PROGRESS1)
        return s->progress[k - STORE_PROGRESS0];
    if (k <= STORE_GENERATION1)
        return s->generation[k - STORE_GENERATION0];
    return s->header[k - STORE_HEADER0];
}

static struct setup_workspace work;
static struct setup_apply_port apply;
static struct setup_decision decision;
static struct setup_resume resume;
static unsigned events, cut, private_writes, denied, corrupt, blocked_guard;
/* The token byte of RDCPS2.SYS whose saved copy is not good, or 0. */
static unsigned lost_copy;
static unsigned cut_on_stock_flush, stock_written, guard_after_barrier;
static unsigned cut_on_queue_flush, queue_written;
static const char *fixture;
static struct setup_affected group;
static int qualify_group, foreign_group, group_call, bad_trigger, reject_qualification;
static unsigned group_undo;
static int cut_on_agent, cut_on_fat, competing_on_smb_stage;
static unsigned cut_calibration;
static const struct setup_object *cut_after_calibration_flush;
static int calibration_flush_seen;
static unsigned cut_after_smb_enable, cut_progress_phase, cut_progress_flushes;
static struct setup_object group_value = { OBJ_VALUE, "Services\\Fixture", "Effect" };
#undef CHECK
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; \
    printf("FAIL fixture %s line %u: %s\n", fixture, (unsigned)__LINE__, #x); } } while (0)
static int locked, reject_stale, tear_header;
static int drop_controller_after_plan;
static int swap_provider_on_lock, deny_provider_after_intent, swap_source_after_start;
static unsigned predicate_configures, incomplete_configures;
static int verify_owner, incomplete_children;
static unsigned provider_verify_calls;
static enum setup_provider_status child_denial;
static unsigned child_forward, child_inverse, denied_child;
static int tear_record, check_intent_pair;
static unsigned order[12], order_count, fail_image_readback, fail_intent_flush, fail_backup_flush;
static unsigned start_events, upgrade_events, removal_events, recovery_events, publication_events;
static unsigned reverse_boot_events, removal_start_events, deferred_events;
static jmp_buf power;
static struct setup_object displaced = { OBJ_FILE, "System32\\Drivers\\RDCPS2.SYS", "" };
static struct setup_object stock_port = { OBJ_START, "i8042prt", "" };
static struct setup_object trigger_item = { OBJ_SHELL, "ContinuationFixture", "" };

static void checkpoint(void)
{
    if (cut && ++events == cut)
        longjmp(power, 1);
    if (!cut)
        ++events;
}

static enum setup_status lock_machine(void *ctx)
{
    (void)ctx;
    if (locked || denied)
        return PORT_CONFLICT;
    locked = 1;
    if (swap_provider_on_lock)
        sys.nt_i2c_candidate.image = 42;
    return PORT_OK;
}

static void unlock_machine(void *ctx)
{
    (void)ctx;
    locked = 0;
}

static enum setup_status facts(void *ctx, struct setup_system *s)
{
    (void)ctx;
    *s = sys;
    if (predicate_configures && fake.sc_config_writes >= predicate_configures)
        s->provider_predicates = 0;
    if (incomplete_configures && fake.sc_config_writes >= incomplete_configures)
        s->inventory_complete = 0;
    if (incomplete_children && child_forward)
        s->inventory_complete = 0;
    if (!sys.identity) {
        struct setup_object o;
        struct setup_snapshot identity;
        unsigned i;
        if (!setup_record_identity(sys.provider ? sys.provider->id : "", &o))
            return PORT_FAILURE;
        ports.registry.read(&fake, &o, &identity);
        if (identity.presence == STATE_PRESENT && identity.length == 4)
            for (i = 0; i < 4; ++i)
                s->identity |= (unsigned long)identity.bytes[i] << (8 * i);
    }
    s->boot = fake.boot;
    s->control_set = fake.control_set;
    s->previous_control_set = fake.previous_control_set;
    return PORT_OK;
}

static enum setup_status revalidate(void *ctx, const struct setup_plan *p, unsigned from)
{
    unsigned active = p->selected | p->removed;
    (void)ctx;
    (void)from;
    return !reject_stale &&
        ((p->provider.owner[0] && p->request.operation == SETUP_UNINSTALL) ||
         (p->source == sys.source && p->manifest == sys.manifest)) &&
        !(sys.platform_ports && (active & CMP_PS2)) &&
        !(sys.competing & active) ? PORT_OK : PORT_CONFLICT;
}

/* Record 0011 section 7.6.9: the image generations a bootable control set
 * still names with a Start below 4, as the adapter's guard reads them. */
static unsigned touch_refs_live;
/* The guard found content that is not Setup's under Services\RDCTSER. */
static int serial_key_foreign;

static unsigned touch_image_ref(const struct setup_object *o)
{
    static const char *const names[] = {
        SETUP_TSER_IMAGE, SETUP_TSER_IMAGE_B, SETUP_TOUCH_IMAGE, SETUP_TOUCH_IMAGE_B
    };
    unsigned i;
    for (i = 0; o->kind == OBJ_FILE && i < 4; ++i)
        if (!strcmp(o->name, names[i]))
            return 1U << i;
    return 0;
}

static enum setup_status guard(void *ctx, const struct setup_step *s, int inverse)
{
    const struct setup_snapshot *desired = inverse ? &s->inverse : &s->intended;
    if (desired->presence == STATE_ABSENT && (touch_refs_live & touch_image_ref(&s->object)))
        return PORT_PENDING;
    if (serial_key_foreign && desired->presence == STATE_ABSENT &&
        s->object.kind == OBJ_SERVICE && !strcmp(s->object.name, "RDCTSER"))
        return PORT_PENDING;
    if (s->ownership && s->component == CMP_SMB && s->object.kind == OBJ_SERVICE &&
        desired->presence == STATE_PRESENT && desired->bytes[0] == 1) {
        struct setup_object platform = { OBJ_START, "platsmb", "" };
        struct setup_snapshot owner;
        enum setup_status status = ports.services.configuration(ctx, &platform, &owner);
        if (status != PORT_OK)
            return status;
        if (owner.presence == STATE_PRESENT && owner.bytes[0] < 4)
            return PORT_CONFLICT;
    }
    if (inverse && guard_after_barrier && s->object.kind == OBJ_FILE &&
        !strcmp(s->object.name, "RDCHID\\SETUP.EXE") && fake.barriers >= guard_after_barrier)
        return PORT_CONFLICT;
    return locked && (!blocked_guard || blocked_guard != s->id) ? PORT_OK : PORT_CONFLICT;
}

static enum setup_status image(void *ctx, const struct setup_object *o,
                                const struct setup_snapshot *s)
{
    unsigned i;
    (void)ctx;
    if (corrupt && s->type == SETUP_BACKUP)
        return PORT_FAILURE;
    if (lost_copy && s->type == SETUP_BACKUP && s->bytes[0] == lost_copy &&
        !strcmp(o->name, displaced.name))
        return PORT_FAILURE;
    if (s->type == SETUP_BACKUP && s->bytes[0] == 0x12 && !strcmp(o->name, displaced.name)) {
        if (fake.backup_durable.presence == STATE_PRESENT &&
            !memcmp(fake.backup_durable.bytes, s->bytes, s->length))
            return PORT_OK;
        for (i = 0; i < fake.count; ++i)
            if (fake.slots[i].object.kind == OBJ_FILE &&
                !strcmp(fake.slots[i].object.name, o->name) &&
                fake.slots[i].durable.presence == STATE_PRESENT &&
                !memcmp(fake.slots[i].durable.bytes, s->bytes, s->length))
                return PORT_OK;
        return PORT_FAILURE;
    }
    return PORT_OK;
}

static enum setup_status save(void *ctx, const struct setup_step *s)
{
    (void)ctx;
    checkpoint();
    if (s->inverse.type == SETUP_BACKUP && s->inverse.bytes[0] == 0x12 &&
        !strcmp(s->object.name, displaced.name)) {
        fake.backup_live = s->inverse;
        checkpoint();
        if (fail_backup_flush)
            return PORT_FAILURE;
        fake.backup_durable = fake.backup_live;
    }
    return PORT_OK;
}

static enum setup_status load_store(void *ctx, enum setup_store k, void *p, unsigned len)
{
    (void)ctx;
    checkpoint();
    if (!volatile_store.length[k])
        return PORT_NO_CHANGE;
    if (volatile_store.length[k] != len) {
        unsigned prefix = sizeof(((struct setup_progress *)0)->version);
        if (volatile_store.length[k] >= prefix && len >= prefix)
            memcpy(p, storage(&volatile_store, k), prefix);
        return PORT_CONFLICT;
    }
    memcpy(p, storage(&volatile_store, k), len);
    return PORT_OK;
}

static enum setup_status write_store(void *ctx, enum setup_store k, const void *p, unsigned len)
{
    (void)ctx;
    checkpoint();
    if (!locked || len > sizeof(struct setup_saved_plan))
        return PORT_FAILURE;
    if (cut_after_smb_enable && (k == STORE_PROGRESS0 || k == STORE_PROGRESS1)) {
        const struct setup_progress *j = p;
        if (j->cursor == cut_after_smb_enable && !j->inflight) {
            cut_after_smb_enable = 0;
            longjmp(power, 1);
        }
    }
    if (cut_calibration == 1 && (k == STORE_PROGRESS0 || k == STORE_PROGRESS1) &&
        ((const struct setup_progress *)p)->calibration.stage == 2)
        longjmp(power, 1);
    ++private_writes;
    if (deny_provider_after_intent && k == STORE_PLAN)
        sys.platform_clear = 0;
    if (drop_controller_after_plan && k == STORE_PLAN)
        sys.provider_wdm_count = 0;
    volatile_store.length[k] = len;
    memcpy(storage(&volatile_store, k), p, len);
    return PORT_OK;
}

static enum setup_status flush_store(void *ctx, enum setup_store k)
{
    (void)ctx;
    checkpoint();
    if (fail_intent_flush && (k == STORE_PROGRESS0 || k == STORE_PROGRESS1))
        return PORT_FAILURE;
    if (cut_calibration == 2 && (k == STORE_PROGRESS0 || k == STORE_PROGRESS1))
        longjmp(power, 1);
    durable_store.length[k] = volatile_store.length[k];
    memcpy(storage(&durable_store, k), storage(&volatile_store, k), volatile_store.length[k]);
    if (cut_calibration == 3 && (k == STORE_PROGRESS0 || k == STORE_PROGRESS1))
        longjmp(power, 1);
    if (tear_record == (int)k + 1 && durable_store.length[k]) {
        --durable_store.length[k];
        --volatile_store.length[k];
        tear_record = 0;
    }
    if (cut_progress_flushes && (k == STORE_PROGRESS0 || k == STORE_PROGRESS1)) {
        struct setup_progress j;
        memcpy(&j, storage(&durable_store, k), sizeof(j));
        if (j.phase == cut_progress_phase && !--cut_progress_flushes)
            longjmp(power, 1);
    }
    if (tear_header && (k == STORE_HEADER0 || k == STORE_HEADER1)) {
        storage(&durable_store, k)[0] ^= 1;
        volatile_store = durable_store;
        return PORT_FAILURE;
    }
    return PORT_OK;
}

static enum setup_status retire(void *ctx, const struct setup_entry *entries, unsigned count)
{
    struct setup_header a, b;
    unsigned i;
    (void)ctx;
    checkpoint();
    if (durable_store.length[STORE_HEADER0] != sizeof(a) ||
        durable_store.length[STORE_HEADER1] != sizeof(b))
        return PORT_FAILURE;
    memcpy(&a, storage(&durable_store, STORE_HEADER0), sizeof(a));
    memcpy(&b, storage(&durable_store, STORE_HEADER1), sizeof(b));
    if (a.generation != b.generation || a.digest != b.digest || a.bank != b.bank)
        return PORT_FAILURE;
    for (i = 0; i < count; ++i)
        if (entries[i].original.type == SETUP_BACKUP &&
            !memcmp(&entries[i].original, &fake.backup_durable, sizeof(fake.backup_durable)))
            return PORT_OK;
    fake.backup_live = fake.backup_durable = absent;
    return PORT_OK;
}

static enum setup_status erase_store(void *ctx, enum setup_store k)
{
    (void)ctx;
    checkpoint();
    volatile_store.length[k] = 0;
    return PORT_OK;
}

static int cut_next_barrier;

static enum setup_status barrier(void *ctx)
{
    if (cut_next_barrier) {
        cut_next_barrier = 0;
        longjmp(power, 1);
    }
    checkpoint();
    return fake_barrier(ctx);
}

static enum setup_status trigger(void *ctx, unsigned long id, enum setup_operation op,
                                  struct setup_object *o, struct setup_snapshot *s)
{
    (void)ctx;
    (void)op;
    *o = trigger_item;
    if (bad_trigger)
        memset(o->name, 'X', sizeof(o->name));
    *s = number(id);
    return PORT_OK;
}

static unsigned long new_identity(void *ctx)
{
    (void)ctx;
    return 303;
}

static int cut_on_readme;

static void observe(enum fake_call call, const struct setup_object *o)
{
    if (cut_on_readme && call == FAKE_WRITE && o->kind == OBJ_FILE &&
        !strcmp(o->name, "RDCHID\\README.TXT")) {
        cut_on_readme = 0;
        longjmp(power, 1);
    }
    if (competing_on_smb_stage && call == FAKE_FLUSH && o->kind == OBJ_SERVICE &&
        !strcmp(o->name, "RDCSMB")) {
        struct setup_object platform = { OBJ_START, "platsmb", "" };
        struct setup_snapshot enabled = number(1);
        competing_on_smb_stage = 0;
        ports.services.configure(&fake, &platform, &enabled);
        ports.services.flush_hive(&fake, &platform);
    }
    if (check_intent_pair && call == FAKE_WRITE && o->kind == OBJ_FILE &&
        !strcmp(o->name, displaced.name)) {
        struct setup_progress a, b;
        memcpy(&a, durable_store.progress[0], sizeof(a));
        memcpy(&b, durable_store.progress[1], sizeof(b));
        CHECK(a.inflight && a.inflight == b.inflight && a.cursor == b.cursor);
        check_intent_pair = 0;
    }
    if (cut_after_calibration_flush && o->kind == OBJ_VALUE &&
        !strcmp(o->name, cut_after_calibration_flush->name) &&
        !strcmp(o->value, cut_after_calibration_flush->value)) {
        /* The flush hook fires before the fake persists the target. */
        if (call == FAKE_READ && calibration_flush_seen) {
            cut_after_calibration_flush = NULL;
            longjmp(power, 1);
        }
        if (call == FAKE_FLUSH)
            calibration_flush_seen = 1;
    }
    if (cut_on_fat && call == FAKE_FLUSH && o->kind == OBJ_FILE &&
        !strcmp(o->name, fake.fat_target.name)) {
        cut_on_fat = 0;
        longjmp(power, 1);
    }
    if (cut_on_agent && call == FAKE_WRITE && o->kind == OBJ_PROCESS) {
        cut_on_agent = 0;
        longjmp(power, 1);
    }
    if (cut_on_queue_flush && o->kind == OBJ_DEFERRED && !strcmp(o->name, displaced.name)) {
        if (call == FAKE_READ && queue_written) {
            cut_on_queue_flush = queue_written = 0;
            longjmp(power, 1);
        }
        if (call == FAKE_WRITE)
            cut_on_queue_flush = 2;
        if (call == FAKE_FLUSH && cut_on_queue_flush == 2)
            queue_written = 1;
    }
    if (cut_on_stock_flush && o->kind == OBJ_START && !strcmp(o->name, stock_port.name)) {
        if (call == FAKE_READ && stock_written) {
            cut_on_stock_flush = stock_written = 0;
            longjmp(power, 1);
        }
        if (call == FAKE_FLUSH)
            stock_written = 1;
    } else if (stock_written) {
        cut_on_stock_flush = stock_written = 0;
        longjmp(power, 1);
    }
    if (call == FAKE_WRITE && order_count < sizeof(order) / sizeof(order[0])) {
        if (o->kind == OBJ_START)
            order[order_count++] = 1;
        if (o->kind == OBJ_SERVICE)
            order[order_count++] = 2;
    }
    if (call == FAKE_FLUSH && fail_image_readback && o->kind == OBJ_FILE &&
        !strcmp(o->name, displaced.name)) {
        fake.corrupt_readback = fake.reads + 1;
        fail_image_readback = 0;
    }
}

static setup_write ordinary_configure;
static setup_flush ordinary_registry_flush;
static int fail_group_inverse;

static enum setup_status flush_group_failure(void *ctx, const struct setup_object *o)
{
    if (!strcmp(o->name, group_value.name) && !strcmp(o->value, group_value.value))
        return PORT_FAILURE;
    return ordinary_registry_flush(ctx, o);
}

static int is_group(const struct setup_object *o)
{
    return group_call && o->kind == OBJ_SERVICE && !strcmp(o->name, group.primary.object.name);
}

static enum setup_status qualify_fixture(void *ctx, const struct setup_step *s, int inverse)
{
    group_call = qualify_group && s->related_count &&
                 s->object.kind == OBJ_SERVICE && !strcmp(s->object.name, group.primary.object.name);
    return reject_qualification ? PORT_CONFLICT : guard(ctx, s, inverse);
}

static enum setup_status group_affected(void *ctx, const struct setup_object *o,
                                        unsigned index, struct setup_entry *e)
{
    (void)ctx;
    if (index || !is_group(o))
        return PORT_NO_CHANGE;
    e->object = group_value;
    if (foreign_group)
        strcpy(e->object.value, "Foreign");
    return PORT_OK;
}

static enum setup_status undo_group(void *ctx, const struct setup_step *s)
{
    struct setup_snapshot now;
    struct setup_snapshot partial = s->intended;
    partial.bytes[0] ^= 0x80;
    if (!is_group(&s->object) ||
        ports.services.configuration(ctx, &s->object, &now) != PORT_OK ||
        (memcmp(&now, &partial, sizeof(now)) && memcmp(&now, &s->intended, sizeof(now))) ||
        ports.registry.read(ctx, &group_value, &now) != PORT_OK ||
        memcmp(&now, &s->related[0].intended, sizeof(now)))
        return PORT_CONFLICT;
    ++group_undo;
    if (ordinary_configure(ctx, &s->object, &s->inverse) != PORT_OK || fail_group_inverse)
        return PORT_FAILURE;
    return ports.registry.write(ctx, &group_value, &s->related[0].inverse);
}

static enum setup_status held_configure(void *ctx, const struct setup_object *o,
                                        const struct setup_snapshot *s)
{
    if (is_group(o) && !memcmp(s, &group.primary.intended, sizeof(*s))) {
        enum setup_status status = ordinary_configure(ctx, o, s);
        if (ports.registry.write(ctx, &group_value, &group.related[0].intended) != PORT_OK)
            return PORT_FAILURE;
        return status;
    }
    return ordinary_configure(ctx, o, s);
}

static void arrange(void)
{
    struct setup_snapshot original = number(0x78563412UL);
    seed();
    original.type = SETUP_BACKUP;
    entry(OBJ_FILE, displaced.name, "", original)->flags = ENTRY_REPLACEABLE;
    ports.files.replace(&fake, &displaced, &original);
    ports.files.flush_file(&fake, &displaced);
    ports.services.configure(&fake, &stock_port, &live[0].live);
    ports.services.flush_hive(&fake, &stock_port);
    fake.boot = sys.boot;
    fake.control_set = sys.control_set;
    fake.input_ok = fake.stock_input_ok = 1;
    fake.checkpoint = checkpoint;
    fake.observe = observe;
    fake.split_file_flush = 1;
    fake_power_loss(&fake);
    events = cut = private_writes = denied = corrupt = blocked_guard = lost_copy = 0;
    locked = reject_stale = tear_header = tear_record = check_intent_pair = 0;
    swap_provider_on_lock = deny_provider_after_intent = swap_source_after_start = 0;
    drop_controller_after_plan = 0;
    predicate_configures = incomplete_configures = 0;
    verify_owner = incomplete_children = 0;
    provider_verify_calls = 0;
    child_forward = child_inverse = denied_child = 0;
    child_denial = PROVIDER_OWNER;
    cut_on_stock_flush = stock_written = guard_after_barrier = 0;
    cut_on_queue_flush = queue_written = 0;
    cut_progress_phase = cut_progress_flushes = 0;
    order_count = fail_image_readback = fail_intent_flush = fail_backup_flush = 0;
    touch_refs_live = 0;
    serial_key_foreign = 0;
    memset(&work, 0, sizeof(work));
    memset(&resume, 0, sizeof(resume));
    memset(&volatile_store, 0, sizeof(volatile_store));
    memset(&durable_store, 0, sizeof(durable_store));
    apply.context = &fake;
    apply.targets = &ports;
    apply.lock = lock_machine;
    apply.unlock = unlock_machine;
    apply.facts = facts;
    apply.revalidate = revalidate;
    apply.guard = guard;
    apply.qualify_set = qualify_fixture;
    apply.undo_partial = undo_group;
    apply.reconcile_inf = NULL;
    apply.file_intermediate = fake_file_intermediate;
    ports.services.affected = group_affected;
    qualify_group = foreign_group = group_call = bad_trigger = reject_qualification = 0;
    fail_group_inverse = 0;
    group_undo = 0;
    cut_on_agent = cut_on_fat = competing_on_smb_stage = cut_after_smb_enable = 0;
    apply.image = image;
    apply.save = save;
    apply.retire = retire;
    ordinary_configure = ports.services.configure;
    ports.services.configure = held_configure;
    apply.read = load_store;
    apply.write = write_store;
    apply.flush = flush_store;
    apply.erase = erase_store;
    apply.barrier = barrier;
    apply.arm_retirement = NULL;
    apply.trigger = trigger;
    apply.new_identity = new_identity;
    apply.calibration_scope = 0;
}

static void display(void)
{
    setup_plan(&sys, &req, &plan);
    decision.displayed = &plan;
    decision.plan_digest = setup_plan_digest(&plan);
    decision.request = req;
    decision.observation = sys.observation;
    decision.generation = sys.generation;
    decision.selected = plan.selected;
    decision.consent = plan.consent;
    decision.accepted = 1;
}

static struct setup_result start(void)
{
    return setup_apply(&apply, &work, &plan, &decision);
}

static struct setup_result next_run(enum setup_mode mode)
{
    struct setup_result r;
    memset(&work, 0, sizeof(work));
    r = setup_inspect(&apply, &work, &resume.displayed);
    if (r.code == EXIT_FAILED || r.code == EXIT_REFUSED || !resume.displayed.sequence)
        return r;
    resume.operation = req.operation;
    resume.mode = mode;
    resume.accepted = 1;
    return setup_continue(&apply, &work, &resume);
}

static unsigned long fixture_crc(const void *, unsigned);
static struct setup_result finish_restarts(struct setup_result);

static unsigned state(const struct setup_object *o)
{
    struct setup_snapshot s;
    ports.registry.read(&fake, o, &s);
    return s.presence == STATE_PRESENT ? s.bytes[0] : 0;
}

static void lose_power(void)
{
    cut = 0;
    locked = 0;
    volatile_store = durable_store;
    fake_power_loss(&fake);
    memset(&work, 0xA5, sizeof(work));
}

static void admission(void)
{
    unsigned writes;
    /* I1, I6. A displayed decision, current facts and the lock precede writes. */
    arrange();
    writes = fake.writes;
    req.mode = SETUP_PREVIEW;
    req.log_requested = req.yes_requested = 1;
    display();
    CHECK(start().code == EXIT_DONE && !private_writes && fake.writes == writes);
    req.mode = SETUP_INTERACTIVE;
    display();
    decision.accepted = 0;
    CHECK(start().reason == REASON_CANCELLED && !private_writes);
    decision.accepted = 1;
    ++decision.observation;
    CHECK(start().reason == REASON_STALE && !private_writes);
    display();
    denied = 1;
    CHECK(start().reason == REASON_CONCURRENT && !private_writes);
    denied = 0;
    reject_stale = 1;
    CHECK(start().reason == REASON_STALE && !private_writes);
    reject_stale = 0;
    sys.arch = ARCH_AMD64;
    CHECK(start().reason == REASON_FAMILY && !private_writes);
    sys.arch = ARCH_X86;
    sys.platform_ports = 1;
    display();
    CHECK(start().code == EXIT_OWNER && !private_writes && fake.writes == writes);
    arrange();
    req.selected = CMP_SMB;
    sys.takeover = CMP_SMB;
    entry(OBJ_START, "platsmb", "", number(1));
    display();
    decision.consent = 0;
    CHECK(start().reason == REASON_CONSENT && !private_writes);
    req.mode = SETUP_UNATTENDED;
    req.yes_requested = 1;
    display();
    {
        struct setup_result r = start();
        CHECK(r.code == EXIT_OWNER && r.reason == REASON_CONSENT && !private_writes);
    }
    arrange();
    req.selected |= CMP_HIDI;
    sys.i2c_bus_ready = 0;
    display();
    {
        struct setup_result r = start();
        CHECK(r.code == EXIT_PENDING && r.restart && (r.unresolved & CMP_HIDI));
        CHECK(r.target_count == plan.count + plan.blocked_count && plan.blocked_count &&
              r.targets[plan.count].blocked_id == 1 &&
              r.targets[plan.count].reason == REASON_PLATFORM_BUS);
    }
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING && state(&stock_port) == 4);
}

static int installed(void)
{
    struct setup_stamp stamp;
    unsigned i, j;
    if (setup_inspect(&apply, &work, &stamp).code != EXIT_DONE || stamp.sequence ||
        !work.inventory.generation)
        return 0;
    memset(live, 0, sizeof(live));
    sys.entry_count = work.inventory.count;
    if (sys.entry_count >= sizeof(live) / sizeof(live[0]))
        return 0;
    for (i = 0; i < sys.entry_count; ++i) {
        live[i] = work.inventory.entries[i];
        ports.registry.read(&fake, &live[i].object, &live[i].live);
    }
    for (i = 0; i < fake.count; ++i) {
        const struct fake_slot *s = &fake.slots[i];
        if (s->live.presence != STATE_PRESENT)
            continue;
        for (j = 0; j < sys.entry_count; ++j)
            if (live[j].object.kind == s->object.kind &&
                !strcmp(live[j].object.name, s->object.name) &&
                !strcmp(live[j].object.value, s->object.value))
                break;
        if (j == sys.entry_count) {
            struct setup_entry *e = entry(s->object.kind, s->object.name, s->object.value, s->live);
            if (s->object.kind == OBJ_FILE && !strcmp(s->object.name, displaced.name))
                e->flags = ENTRY_REPLACEABLE;
        }
    }
    sys.boot = fake.boot;
    sys.agent_running = fake.agent.presence == STATE_PRESENT;
    sys.record_present = sys.record_valid = 1;
    sys.handback_verified = work.inventory.handback_verified;
    sys.record_root = sys.root;
    sys.record_identity = sys.identity;
    sys.record_control_set = work.inventory.control_set;
    sys.generation = work.inventory.generation;
    req.previous = sys.recorded_components = work.inventory.components;
    return 1;
}

static void apply_lifecycle(void)
{
    struct setup_snapshot restored;
    unsigned writes;
    /* I2, I3, I4. Upgrade preserves the first exact original; handback gates removal. */
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART && state(&stock_port) == 4);
    CHECK(state(&trigger_item) != 0 && fake.restarts == 0);
    CHECK(order_count == 3 && order[0] == 2 && order[1] == 2 && order[2] == 1);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_UNATTENDED).code == EXIT_PENDING);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(&trigger_item) == 0);
    CHECK(installed());
    writes = fake.writes;
    display();
    CHECK(!plan.count && start().code == EXIT_DONE && fake.writes == writes);
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    display();
    CHECK(start().code == EXIT_DONE && state(&displaced) == 22);
    CHECK(installed());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    sys.sources = 0;
    sys.source_count = 0;
    sys.source_ok = 0;
    display();
    CHECK(start().code == EXIT_RESTART && state(&stock_port) == 1 && state(&displaced) == 22);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(&displaced) == 0x12);
    CHECK(installed() && !work.inventory.components);
    CHECK(ports.files.inspect(&fake, &displaced, &restored) == PORT_OK &&
          restored.type == SETUP_BACKUP && restored.length == 4 &&
          restored.bytes[0] == 0x12 && restored.bytes[1] == 0x34 &&
          restored.bytes[2] == 0x56 && restored.bytes[3] == 0x78);
    CHECK(!durable_store.length[STORE_GENERATION0] ||
          !durable_store.length[STORE_GENERATION1]);
}

static int reverse_restart(struct setup_result r)
{
    return r.code == EXIT_FAILED && r.restart;
}

/* A logon before the restart of an undo: the continuation is made again, and
 * nothing is undone before that restart. */
static void reversal_logon(void)
{
    static const struct setup_snapshot used = { STATE_ABSENT, 0, 0, { 0 } };
    struct setup_stamp stamp;
    unsigned before;
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    fake.input_ok = 0;
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)) && state(&trigger_item) > 1);
    ports.registry.write(&fake, &trigger_item, &used);
    ports.registry.flush(&fake, &trigger_item);
    memset(&work, 0, sizeof(work));
    setup_inspect(&apply, &work, &stamp);
    CHECK(stamp.sequence && setup_undo_waits(&work) && !setup_finishable(&work));
    before = state(&stock_port);
    apply.trigger_unattended = 1;
    CHECK(reverse_restart(next_run(SETUP_UNATTENDED)) && state(&trigger_item) > 1 && state(&stock_port) == before);
    apply.trigger_unattended = 0;
    ports.restart.request(&fake);
    memset(&work, 0, sizeof(work));
    setup_inspect(&apply, &work, &stamp);
    CHECK(stamp.sequence && !setup_undo_waits(&work));
    fake.input_ok = 1;
}

static void reversal(void)
{
    struct setup_object rdc = { OBJ_SERVICE, "RDCPS2", "" };
    /* I2, I4. A failed post-boot input check reverses in safe order and
     * requires verification of stock before dropping staged files. */
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    fake.input_ok = 0;
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)));
    CHECK(state(&stock_port) == 1 && state(&rdc) == 4 && state(&displaced) == 1);
    CHECK(order_count == 5 && order[3] == 1 && order[4] == 2);
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)));
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && fake.last_verify == VERIFY_STOCK_INPUT);
    CHECK(state(&rdc) == 0 && state(&displaced) == 0x12);
}

static void foreign_and_slots(void)
{
    struct setup_stamp stamp;
    static struct fake_system first_root;
    static const char root2[] = "C:\\SecondNT";
    /* I2, I3, I5. No foreign undo; either valid slot can be read after retirement. */
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    other_store = durable_store;
    sys.root = root2;
    CHECK(next_run(SETUP_INTERACTIVE).reason == REASON_RECORD);
    first_root = fake;
    arrange();
    sys.root = root2;
    sys.identity = 71;
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    CHECK(work.inventory.identity == 71 && !strcmp(work.inventory.root, root2));
    seed();
    fake = first_root;
    durable_store = other_store;
    lose_power();
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
    CHECK(!durable_store.length[STORE_PLAN]);
    other_store = durable_store;
    storage(&durable_store, STORE_HEADER0)[0] ^= 1;
    lose_power();
    CHECK(installed() && work.inventory.generation == 1);
    durable_store = other_store;
    storage(&durable_store, STORE_HEADER1)[0] ^= 1;
    lose_power();
    CHECK(installed() && work.inventory.generation == 1);
    storage(&durable_store, STORE_HEADER0)[0] ^= 1;
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
}

static int finish_install(void)
{
    arrange();
    display();
    if (start().code != EXIT_RESTART)
        return 0;
    ports.restart.request(&fake);
    return next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed();
}

static void damaged_or_failed(void)
{
    unsigned writes;
    struct setup_result r, s;
    struct setup_target_result projected;
    /* I2, I3, I5. Failed intent/backup verification cannot write a target.
     * Failed readback reverses, including when error text could contain data. */
    arrange();
    display();
    writes = fake.writes;
    corrupt = 1;
    CHECK(start().reason == REASON_EVIDENCE && fake.writes == writes);
    corrupt = 0;
    fail_backup_flush = 1;
    CHECK(start().code == EXIT_FAILED && state(&displaced) == 0x12);
    arrange();
    display();
    writes = fake.writes;
    fail_intent_flush = 1;
    CHECK(start().code == EXIT_FAILED && fake.writes == writes);
    arrange();
    display();
    fail_image_readback = 1;
    r = start();
    CHECK(r.code == EXIT_FAILED && state(&displaced) == 1 && state(&stock_port) == 1);
    CHECK(r.targets && r.target_count && r.targets[0].step_id == 1);
    if (r.targets && r.target_count) {
        projected = r.targets[0];
        arrange();
        strcpy(live[1].object.value, "");
        source[0].live.bytes[0] = 0xAD;
        display();
        fail_image_readback = 1;
        s = start();
        CHECK(s.code == r.code && s.reason == r.reason && s.targets &&
              !memcmp(&projected, s.targets, sizeof(projected)));
    }
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    storage(&durable_store, STORE_PLAN)[0] ^= 1;
    lose_power();
    writes = fake.writes;
    CHECK(next_run(SETUP_INTERACTIVE).reason == REASON_RECORD && fake.writes == writes);
    CHECK(durable_store.length[STORE_PLAN] > 0);
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    corrupt = 1;
    resume.cancel = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(durable_store.length[STORE_PLAN] > 0);
}

static void admission_boundaries(void)
{
    struct setup_object id = { OBJ_VALUE, "Software\\RDC\\WinHid", "InstallationIdentity" };
    struct setup_stamp stamp;
    unsigned writes;
    arrange();
    sys.identity = 0;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.registry.write(&fake, &id, &absent);
    ports.registry.flush(&fake, &id);
    writes = fake.writes;
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
    CHECK(fake.writes == writes);

    arrange();
    display();
    ports.files.flush_namespace = 0;
    CHECK(start().code == EXIT_FAILED && state(&displaced) == 0x12);
}

static enum setup_status containing_group(void *ctx, const struct setup_object *o,
                                           unsigned index, struct setup_entry *e)
{
    (void)ctx;
    if (index || strcmp(o->name, trigger_item.name))
        return PORT_NO_CHANGE;
    e->object.kind = OBJ_SHELL;
    strcpy(e->object.name, "StartupFixture");
    e->object.value[0] = 0;
    return PORT_OK;
}

static void unqualified_trigger(void)
{
    arrange();
    ports.shell.affected = containing_group;
    display();
    CHECK(start().code == EXIT_FAILED && !state(&trigger_item));
}

static void continuation(void)
{
    unsigned writes;
    struct setup_result r;
    /* I1, I4, I6. Trigger and continuation are bound to the recorded operation,
     * administrator, boot, and accepted display. An unrelated item survives. */
    arrange();
    sys.identity = 0;
    display();
    CHECK(start().code == EXIT_RESTART);
    r = setup_inspect(&apply, &work, &resume.displayed);
    CHECK(r.code == EXIT_PENDING && work.facts.identity == 303);
    resume.accepted = 1;
    resume.operation = SETUP_UNINSTALL;
    CHECK(setup_continue(&apply, &work, &resume).reason == REASON_STALE);
    resume.operation = SETUP_INSTALL;
    ++resume.displayed.checksum;
    CHECK(setup_continue(&apply, &work, &resume).reason == REASON_STALE);
    sys.administrator = 0;
    writes = fake.writes;
    CHECK(next_run(SETUP_INTERACTIVE).reason == REASON_ACCESS && fake.writes == writes);
    sys.administrator = 1;
    ++fake.control_set;
    CHECK(next_run(SETUP_INTERACTIVE).reason == REASON_RECORD && fake.writes == writes);
    --fake.control_set;
    /* A logon without the restart uses the continuation up, as NT 4.0's
     * RunOnce does: the run it starts makes another one for the restart. */
    {
        static const struct setup_snapshot used = { STATE_ABSENT, 0, 0, { 0 } };
        ports.registry.write(&fake, &trigger_item, &used);
        ports.registry.flush(&fake, &trigger_item);
        CHECK(!state(&trigger_item));
        CHECK(next_run(SETUP_INTERACTIVE).restart && state(&trigger_item) > 1);
        ports.registry.write(&fake, &trigger_item, &used);
        ports.registry.flush(&fake, &trigger_item);
        apply.trigger_unattended = 1;
        CHECK(next_run(SETUP_UNATTENDED).restart && state(&trigger_item) > 1);
        apply.trigger_unattended = 0;
    }
    ports.registry.write(&fake, &trigger_item, &live[0].live);
    ports.registry.flush(&fake, &trigger_item);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(&trigger_item) == 1);
    arrange();
    ports.shell.write(&fake, &trigger_item, &live[0].live);
    ports.shell.flush(&fake, &trigger_item);
    display();
    CHECK(start().restart && state(&trigger_item) == 1);
    CHECK(next_run(SETUP_INTERACTIVE).restart && state(&trigger_item) == 1);
    resume.cancel = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && !r.restart && state(&trigger_item) == 1 && state(&stock_port) == 1);
    arrange();
    req.mode = SETUP_UNATTENDED;
    display();
    CHECK(start().code == EXIT_RESTART && state(&trigger_item) == 0);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_UNATTENDED).code == EXIT_PENDING);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
}

static void deferred_and_retained(void)
{
    struct setup_object debug = { OBJ_VALUE, "Services\\RDCPS2\\Parameters", "DebugLevel" };
    struct setup_object retained_debug = { OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2", "DebugLevel" };
    struct setup_object diagnostic = { OBJ_SUBTREE, "Services\\RDCPS2\\Diagnostics", "" };
    struct setup_object cal = { OBJ_VALUE, "Services\\RDCPS2\\Parameters", "CalibrationFixture" };
    struct setup_snapshot edited = number(2), migrated;
    struct setup_object tap = { OBJ_VALUE, "Services\\RDCPS2\\Parameters", "TouchpadTapTime" };
    unsigned i;
    /* I2, I3, I4. A loaded image is deferred, user settings survive upgrade,
     * and deselection flushes retained settings before Diagnostics cleanup. */
    arrange();
    display();
    for (i = 0; i < plan.count; ++i)
        if (!strcmp(steps[i].object.value, tap.value))
            steps[i].shipped_default = steps[i].intended = number(200);
    decision.plan_digest = setup_plan_digest(&plan);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    for (i = 0; i < sys.entry_count; ++i) {
        if (!strcmp(live[i].object.name, displaced.name))
            live[i].flags |= ENTRY_LOADED;
        if (!strcmp(live[i].object.value, debug.value))
            live[i].live = edited;
    }
    ports.registry.write(&fake, &debug, &edited);
    ports.registry.flush(&fake, &debug);
    sys.deferred_files = 1;
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    display();
    CHECK(start().code == EXIT_RESTART && state(&displaced) == 1 && state(&debug) == 2);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(&displaced) == 22);
    CHECK(ports.registry.read(&fake, &tap, &migrated) == PORT_OK &&
          migrated.type == SETUP_DWORD && migrated.length == 4 && migrated.bytes[0] == 250);
    CHECK(installed());
    {
        struct setup_snapshot tree = edited;
        struct setup_entry *e;
        tree.type = SETUP_BACKUP;
        ports.registry.write(&fake, &diagnostic, &tree);
        ports.registry.flush(&fake, &diagnostic);
        CHECK(installed());
        for (i = 0; i < sys.entry_count; ++i)
            if (live[i].object.kind == OBJ_SUBTREE &&
                !strcmp(live[i].object.name, diagnostic.name))
                break;
        CHECK(i < sys.entry_count && (live[i].flags & ENTRY_DIAG_BASELINE) &&
              live[i].original.presence == STATE_ABSENT);
        if (i == sys.entry_count)
            return;
        req.selected = 0;
        display();
        CHECK(plan.blocked == CMP_PS2);
        tree.bytes[0] = 3;
        ports.registry.write(&fake, &diagnostic, &tree);
        ports.registry.flush(&fake, &diagnostic);
        live[i].live = tree;
        live[i].flags |= ENTRY_DIAG_WRITER;
        e = entry(OBJ_VALUE, cal.name, cal.value, edited);
        e->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
        e->original = absent;
        e->owners = CMP_PS2;
    }
    ports.registry.write(&fake, &cal, &edited);
    ports.registry.flush(&fake, &cal);
    ports.registry.flush(&fake, &diagnostic);
    req.selected = 0;
    display();
    CHECK(start().code == EXIT_RESTART && state(&diagnostic) == 3);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(&diagnostic) == 0);
    CHECK(state(&retained_debug) == 2 && state(&displaced) == 0x12);
    CHECK(installed());
    req.operation = SETUP_INSTALL;
    req.selected = CMP_PS2;
    display();
    CHECK(start().code == EXIT_RESTART && state(&debug) == 2 && state(&retained_debug) == 0);
    CHECK(state(&cal) == 2);
}

static struct setup_result continue_after_token_deletion(const struct setup_object *file)
{
    struct setup_object queue = *file;
    struct setup_snapshot queued, image, current;
    struct setup_result result;
    unsigned count = fake.durable_queued;
    unsigned restarts = fake.restarts;

    queue.kind = OBJ_DEFERRED;
    CHECK(ports.files.read_deferred(&fake, &queue, &queued) == PORT_OK &&
          queued.presence == STATE_PRESENT);
    CHECK(ports.files.inspect(&fake, file, &image) == PORT_OK &&
          image.presence == STATE_PRESENT);

    /* APPLY recreated the deleted key. The session manager has not run. */
    ++fake.boot;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(fake.restarts == restarts && fake.durable_queued == count);
    CHECK(ports.files.read_deferred(&fake, &queue, &current) == PORT_OK &&
          !memcmp(&current, &queued, sizeof(current)));
    CHECK(ports.files.inspect(&fake, file, &current) == PORT_OK &&
          !memcmp(&current, &image, sizeof(current)));
    return result;
}

static void deferred_reversal(void)
{
    struct setup_object foreign_defer = displaced;
    unsigned i;
    /* I2, I4. A consumed replacement of a loaded file has an exact
     * deferred inverse, with its own boot before recovery completes. */
    CHECK(finish_install());
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, displaced.name))
            live[i].flags |= ENTRY_LOADED;
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    sys.deferred_files = 1;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    fake.input_ok = 0;
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)) && state(&displaced) == 22);
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)));
    CHECK(reverse_restart(continue_after_token_deletion(&displaced)));
    ports.restart.request(&fake);
    fake.input_ok = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && state(&displaced) == 1);
    CHECK(installed() && work.inventory.generation == 1);
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, displaced.name))
            live[i].flags |= ENTRY_LOADED;
    foreign_defer.kind = OBJ_DEFERRED;
    ports.files.write_deferred(&fake, &foreign_defer, &source[0].live);
    ports.files.flush_deferred(&fake, &foreign_defer);
    display();
    CHECK(start().code == EXIT_FAILED && state(&foreign_defer) == 22 && state(&displaced) == 1);
}

static void early_inverse_boot(void)
{
    unsigned i;
    CHECK(finish_install());
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, displaced.name))
            live[i].flags |= ENTRY_LOADED;
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    sys.deferred_files = 1;
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    fake.input_ok = 0;
    cut_on_queue_flush = 1;
    if (!setjmp(power)) {
        next_run(SETUP_INTERACTIVE);
        CHECK(0);
        return;
    }
    lose_power();
    CHECK(state(&displaced) == 22);
    ports.restart.request(&fake);
    fake.input_ok = 1;
    i = fake.verify_calls;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED &&
          fake.verify_calls > i && state(&displaced) == 1);
    CHECK(installed() && work.inventory.generation == 1);
}

static enum setup_status blocked_flush(void *ctx, const struct setup_object *o)
{
    (void)ctx;
    (void)o;
    return PORT_FAILURE;
}

static void held_service(void)
{
    /* I2, I3. Pending SCM deletion preserves the installed record and
     * recovery evidence until the SCM releases the service. */
    CHECK(finish_install());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    fake.hold_delete = 1;
    {
        struct setup_result pending = next_run(SETUP_INTERACTIVE);
        CHECK(pending.code == EXIT_PENDING && fake.hold_delete);
        CHECK(pending.restart && state(&trigger_item));
    }
    CHECK(durable_store.length[STORE_PLAN] > 0 && state(&displaced) == 1);
    {
        setup_flush prior = ports.services.flush_hive;
        struct setup_result held;
        ports.services.flush_hive = blocked_flush;
        held = next_run(SETUP_INTERACTIVE);
        CHECK(held.code == EXIT_FAILED && !held.restart && state(&displaced) == 1);
        ports.services.flush_hive = prior;
    }
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING);
    ports.restart.request(&fake);
    fake.live_service_pending = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING && state(&displaced) == 1);
    fake.live_service_pending = 0;
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(&stock_port) == 1);
    CHECK(installed() && !work.inventory.components && state(&displaced) == 0x12);
}

static void unattended_scm(void)
{
    struct setup_result r;
    arrange();
    req.selected = CMP_SMB;
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    req.operation = SETUP_UNINSTALL;
    req.mode = SETUP_UNATTENDED;
    req.selected = 0;
    display();
    CHECK(start().restart && !state(&trigger_item));
    ports.restart.request(&fake);
    fake.hold_delete = 1;
    r = next_run(SETUP_UNATTENDED);
    CHECK(r.code == EXIT_PENDING && r.restart && !state(&trigger_item));
}

static setup_flush ordinary_file_flush;

static enum setup_status block_unlink_flush(void *ctx, const struct setup_object *o)
{
    if (!strcmp(o->name, files[5]))
        return PORT_FAILURE;
    return ordinary_file_flush(ctx, o);
}

static void unlink_durability(void)
{
    struct setup_object readme = { OBJ_FILE, "RDCHID\\README.TXT", "" };
    struct setup_result r;
    CHECK(finish_install());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    ordinary_file_flush = ports.files.flush_file;
    ports.files.flush_file = block_unlink_flush;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && !r.restart && state(&readme) != 0);
}

static setup_write ordinary_file_write;

/* The file port holds a write of held_file before changing anything and an
 * injected flush failure of that object follows: the run ends pending with
 * the image unchanged and asks for no flush after the hold. */
static const struct setup_object *held_file = &displaced;
static unsigned held_writes, held_flushes;

static enum setup_status hold_file_write(void *ctx, const struct setup_object *o,
                                         const struct setup_snapshot *s)
{
    if (!strcmp(o->name, held_file->name)) {
        ++held_writes;
        return PORT_PENDING;
    }
    return ordinary_file_write(ctx, o, s);
}

static enum setup_status fail_held_flush(void *ctx, const struct setup_object *o)
{
    if (!strcmp(o->name, held_file->name) && held_writes) {
        ++held_flushes;
        return PORT_FAILURE;
    }
    return ordinary_file_flush(ctx, o);
}

static void hold_file(const struct setup_object *o)
{
    held_file = o;
    held_writes = held_flushes = 0;
    ordinary_file_write = ports.files.replace;
    ordinary_file_flush = ports.files.flush_file;
    ports.files.replace = hold_file_write;
    ports.files.flush_file = fail_held_flush;
}

/* The held run ended: the whole image is as before, in memory and after a
 * power loss that leaves the journal's own record, and the port writes
 * again. */
static void held_file_kept(struct setup_result r, const struct setup_snapshot *before)
{
    struct setup_snapshot now;
    ports.files.replace = ordinary_file_write;
    ports.files.flush_file = ordinary_file_flush;
    CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING && held_writes == 1 && !held_flushes);
    CHECK(ports.files.inspect(&fake, held_file, &now) == PORT_OK && !memcmp(&now, before, sizeof(now)));
    lose_power();
    CHECK(ports.files.inspect(&fake, held_file, &now) == PORT_OK && !memcmp(&now, before, sizeof(now)));
    CHECK(durable_store.length[STORE_PLAN] > 0);
}

/* A reader that shares delete keeps the name of the unlinked target. */
static int reader_open;
static setup_read ordinary_file_inspect;

static enum setup_status unlink_beside_reader(void *ctx, const struct setup_object *o,
                                              const struct setup_snapshot *s)
{
    static const struct setup_snapshot gone = { STATE_ABSENT, 0, 0, { 0 } };
    if (reader_open != 1 || strcmp(o->name, displaced.name))
        return ordinary_file_write(ctx, o, s);
    if (ordinary_file_write(ctx, o, &gone) != PORT_OK)
        return PORT_FAILURE;
    fake.fat_target = *o;
    fake.fat_intermediate = gone;
    reader_open = 2;
    return PORT_PENDING;
}

static enum setup_status inspect_beside_reader(void *ctx, const struct setup_object *o,
                                               struct setup_snapshot *s)
{
    return reader_open == 2 && !strcmp(o->name, displaced.name) ? PORT_PENDING :
           ordinary_file_inspect(ctx, o, s);
}

/* A resumed upgrade before its restart is undone from the journal, whatever
 * the hold left under the name, and the upgrade can then be made. */
static void upgrade_after_hold(unsigned before)
{
    struct setup_result r = finish_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_FAILED && r.undone && state(&displaced) == before && installed());
    CHECK(!durable_store.length[STORE_PLAN]);
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE && state(&displaced) == 22 && installed());
}

/* The unlink waits for the reader, Setup is run again beside it, the reader
 * closes, and the next run puts the old image back. In the second pass power fails before
 * the unlink is on the disk, and the old image is back. */
static void unlink_waits_for_reader(void)
{
    struct setup_result r;
    unsigned lost, before;
    for (lost = 0; lost < 2; ++lost) {
        CHECK(finish_install());
        before = state(&displaced);
        req.operation = SETUP_UPGRADE;
        source[0].live.bytes[0] = 22;
        display();
        ordinary_file_write = ports.files.replace;
        ordinary_file_inspect = ports.files.inspect;
        ports.files.replace = unlink_beside_reader;
        ports.files.inspect = inspect_beside_reader;
        reader_open = 1;
        r = start();
        CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING && reader_open == 2);
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING);
        reader_open = 0;
        if (lost)
            lose_power();
        CHECK(state(&displaced) == (lost ? before : 0U));
        upgrade_after_hold(before);
        ports.files.replace = ordinary_file_write;
        ports.files.inspect = ordinary_file_inspect;
    }
}

static void held_file_write(void)
{
    unsigned i;
    static const struct setup_object readme = { OBJ_FILE, "RDCHID\\README.TXT", "" };
    struct setup_snapshot before;
    struct setup_result r;
    CHECK(finish_install());
    CHECK(ports.files.inspect(&fake, &displaced, &before) == PORT_OK);
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    display();
    hold_file(&displaced);
    held_file_kept(start(), &before);
    upgrade_after_hold(before.bytes[0]);

    /* The removal of a file Setup placed first. */
    CHECK(finish_install());
    CHECK(ports.files.inspect(&fake, &readme, &before) == PORT_OK &&
          before.presence == STATE_PRESENT);
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    hold_file(&readme);
    held_file_kept(next_run(SETUP_INTERACTIVE), &before);
    r = finish_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && !state(&readme) && state(&displaced) == 0x12 && installed());

    /* The undo of the same first placement. */
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    CHECK(ports.files.inspect(&fake, &readme, &before) == PORT_OK &&
          before.presence == STATE_PRESENT);
    hold_file(&readme);
    resume.cancel = 1;
    resume.recovery_consent = CMP_PS2;
    r = next_run(SETUP_INTERACTIVE);
    /* Bounded, as finish_restarts is: an undo that asks for a restart without
     * end fails here and does not hang the run. */
    for (i = 0; i < 8 && r.restart && !held_writes; ++i) {
        ports.restart.request(&fake);
        r = next_run(SETUP_INTERACTIVE);
    }
    CHECK(!r.restart || held_writes);
    held_file_kept(r, &before);
    r = finish_restarts(next_run(SETUP_INTERACTIVE));
    resume.cancel = 0;
    CHECK(r.code == EXIT_FAILED && !state(&readme) && state(&displaced) == 0x12);
    CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE &&
          !resume.displayed.sequence);
}

/* A saved original that is gone, damaged or cannot be read at undo time (the
 * image port says only that it is not good), and a file that never frees, on
 * each NT from 3.1 to 4.0: the undo fails or waits with the ports given back,
 * and asks for the restart that loads them until there was one, not at every
 * start. With the original readable again, a later run finishes. */
static void undo_restarts_end(void)
{
    static const struct setup_object readme = { OBJ_FILE, "RDCHID\\README.TXT", "" };
    static const enum setup_os systems[] = { OS_NT31, OS_NT35, OS_NT351, OS_NT40 };
    struct setup_result r;
    unsigned i, k, held, port;
    enum setup_os before = sys.os;
    for (k = 0; k < 4; ++k)
        for (held = 0; held < 2; ++held) {
            sys.os = systems[k];
            arrange();
            display();
            CHECK(start().code == EXIT_RESTART);
            port = state(&stock_port);
            ports.restart.request(&fake);
            if (held)
                hold_file(&readme);
            else
                corrupt = 1;
            resume.cancel = 1;
            resume.recovery_consent = CMP_PS2;
            r = next_run(SETUP_INTERACTIVE);
            CHECK(r.restart);
            /* The port that was taken out of use is on again. */
            CHECK(port == 4 && state(&stock_port) != 4);
            /* Run again, and after a power cut, before the restart was
             * made: it is still asked for. */
            r = next_run(SETUP_INTERACTIVE);
            CHECK(r.restart);
            lose_power();
            r = next_run(SETUP_INTERACTIVE);
            CHECK(r.restart);
            for (i = 0; i < 8 && r.restart; ++i) {
                ports.restart.request(&fake);
                r = next_run(SETUP_INTERACTIVE);
            }
            CHECK(i == 1 && !r.restart && r.code == (held ? EXIT_PENDING : EXIT_FAILED));
            r = next_run(SETUP_INTERACTIVE);
            CHECK(!r.restart);
            ports.restart.request(&fake);
            r = next_run(SETUP_INTERACTIVE);
            CHECK(!r.restart && state(&stock_port) != 4);
            if (held) {
                ports.files.replace = ordinary_file_write;
                ports.files.flush_file = ordinary_file_flush;
            }
            corrupt = 0;
            for (i = 0; i < 8; ++i) {
                r = next_run(SETUP_INTERACTIVE);
                if (!r.restart)
                    break;
                ports.restart.request(&fake);
            }
            resume.cancel = 0;
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE &&
                  !resume.displayed.sequence);
        }
    /* Setup cut at every point of that undo, before its request is out, and
     * run again in the same boot: the restart is still asked for, and after
     * it no more. */
    for (k = 0; k < 4; ++k) {
        static unsigned at;
        for (at = 1;; ++at) {
            sys.os = systems[k];
            arrange();
            display();
            CHECK(start().code == EXIT_RESTART);
            ports.restart.request(&fake);
            corrupt = 1;
            resume.cancel = 1;
            resume.recovery_consent = CMP_PS2;
            events = 0;
            cut = at;
            if (!setjmp(power)) {
                next_run(SETUP_INTERACTIVE);
                cut = 0;
                break;
            }
            lose_power();
            r = next_run(SETUP_INTERACTIVE);
            CHECK(r.restart && state(&stock_port) != 4);
            ports.restart.request(&fake);
            r = next_run(SETUP_INTERACTIVE);
            CHECK(!r.restart && r.code == EXIT_FAILED);
        }
        CHECK(at > 1);
        corrupt = 0;
        resume.cancel = 0;
    }
    sys.os = before;
}

/* Record 0011 section 7.6.2: an upgrade undone with the saved copy of the
 * earlier driver file lost. Setup's newer file is kept and marked, the record
 * closes, and the removal of that driver then gives Windows' driver back.
 * The upgrade is cut at every write and undone after it. */
static void lost_copy_release(void)
{
    static const enum setup_os systems[] = { OS_NT31, OS_NT35, OS_NT351, OS_NT40 };
    static unsigned at, released;
    struct setup_result r;
    enum setup_os before = sys.os;
    unsigned k, i;
    for (k = 0; k < 4; ++k) {
        released = 0;
        for (at = 1;; ++at) {
            int done = 0;
            sys.os = systems[k];
            CHECK(finish_install());
            req.operation = SETUP_UPGRADE;
            source[0].live.bytes[0] = 22;
            display();
            events = 0;
            cut = at;
            if (!setjmp(power)) {
                start();
                cut = 0;
                done = 1;
            }
            if (done)
                break;
            lose_power();
            if (!setup_inspect(&apply, &work, &resume.displayed).code &&
                !resume.displayed.sequence)
                continue;
            if (!resume.displayed.sequence || !durable_store.length[STORE_PLAN])
                continue;
            lost_copy = 1;
            resume.cancel = 1;
            resume.recovery_consent = CMP_PS2;
            r = next_run(SETUP_INTERACTIVE);
            for (i = 0; i < 8 && r.restart; ++i) {
                ports.restart.request(&fake);
                r = next_run(SETUP_INTERACTIVE);
            }
            resume.cancel = 0;
            if (r.undone && r.kept_components) {
                const struct setup_entry *e = NULL;
                ++released;
                CHECK(r.kept_components == CMP_PS2 && state(&displaced) == 22);
                CHECK(!durable_store.length[STORE_PLAN]);
                CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE &&
                      !resume.displayed.sequence);
                for (i = 0; i < work.inventory.count; ++i)
                    if (!strcmp(work.inventory.entries[i].object.name, displaced.name))
                        e = &work.inventory.entries[i];
                CHECK(e && (e->flags & ENTRY_KEPT_COPY) && e->installed.bytes[0] == 22);
                CHECK(installed());
                req.operation = SETUP_UNINSTALL;
                req.selected = 0;
                req.purge = 0;
                display();
                r = finish_restarts(start());
                CHECK(r.code == EXIT_DONE && state(&displaced) == 0x12 && state(&stock_port) != 4);
            } else {
                /* The copy was not needed, or the file is not whole. */
                /* Or the upgrade had come through before the cut. */
                CHECK(state(&displaced) != 22 || r.code == EXIT_DONE);
            }
            lost_copy = 0;
        }
        CHECK(released > 0);
    }
    /* A lost original of the file that was there before Setup stays open. */
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    lost_copy = 0x12;
    resume.cancel = 1;
    resume.recovery_consent = CMP_PS2;
    r = finish_restarts(next_run(SETUP_INTERACTIVE));
    resume.cancel = 0;
    CHECK(r.code == EXIT_FAILED && !r.undone && !r.kept_components);
    CHECK(durable_store.length[STORE_PLAN] > 0);
    lost_copy = 0;
    sys.os = before;
}

static void group_effects(void)
{
    const struct setup_step *step;
    struct setup_object svc = { OBJ_SERVICE, "RDCPS2", "" };
    unsigned i;
    arrange();
    display();
    step = find(OBJ_SERVICE, svc.name, "", 0);
    CHECK(step != 0);
    if (!step)
        return;
    memset(&group, 0, sizeof(group));
    group.primary.object = svc;
    group.primary.expected = group.primary.inverse = step->expected;
    group.primary.intended = step->intended;
    group.count = 1;
    group.related[0].object = group_value;
    group.related[0].expected = group.related[0].inverse = group.related[0].first_original = absent;
    group.related[0].intended = number(55);
    group.related[0].track = 1;
    group.related[0].owners_after = CMP_PS2;
    sys.affected = &group;
    sys.affected_count = 1;
    qualify_group = 1;
    display();
    step = find(OBJ_SERVICE, svc.name, "", 0);
    CHECK(step && step->related_count == 1);
    if (!step)
        return;
    fake.partial_write = fake.writes + 1;
    for (i = 0; i < step->after; ++i)
        if (steps[i].action == STEP_WRITE)
            ++fake.partial_write;
    CHECK(start().code == EXIT_FAILED && group_undo == 1);
    CHECK(state(&svc) == 0 && state(&group_value) == 0 && state(&displaced) == 0x12);

    arrange();
    sys.affected = &group;
    sys.affected_count = qualify_group = 1;
    display();
    ordinary_registry_flush = ports.registry.flush;
    ports.registry.flush = flush_group_failure;
    {
        struct setup_result held = start();
        CHECK(held.code == EXIT_FAILED && !group_undo && state(&group_value) == 55);
        CHECK(held.target_count > plan.count &&
              held.targets[held.target_count - 1].member_id == 1 &&
              held.targets[held.target_count - 1].status == PORT_FAILURE);
    }

    arrange();
    sys.affected = &group;
    sys.affected_count = qualify_group = 1;
    display();
    step = find(OBJ_SERVICE, svc.name, "", 0);
    if (!step) {
        CHECK(0);
        return;
    }
    fake.partial_write = fake.writes + 1;
    for (i = 0; i < step->after; ++i)
        if (steps[i].action == STEP_WRITE)
            ++fake.partial_write;
    fail_group_inverse = 1;
    CHECK(start().code == EXIT_FAILED && group_undo == 1);
    lose_power();
    CHECK(!state(&svc) && state(&group_value) == 55);

    arrange();
    sys.affected = &group;
    sys.affected_count = 1;
    qualify_group = foreign_group = 1;
    display();
    CHECK(start().code == EXIT_FAILED && state(&svc) == 0 && state(&group_value) == 0);
    arrange();
    sys.affected = &group;
    sys.affected_count = 1;
    qualify_group = 1;
    display();
    for (i = 0; i < plan.count; ++i)
        if (steps[i].object.kind == OBJ_SERVICE && steps[i].intended.bytes[0] == 1)
            steps[i].intended.bytes[2] = 2;
    i = fake.writes;
    CHECK(start().reason == REASON_STALE && fake.writes == i);
    decision.plan_digest = setup_plan_digest(&plan);
    CHECK(start().code == EXIT_RESTART && state(&group_value) == 55 && fake.sc_live_calls);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    for (i = 0; i < work.inventory.count; ++i)
        if (!strcmp(work.inventory.entries[i].object.value, group_value.value))
            break;
    CHECK(i < work.inventory.count && work.inventory.entries[i].owners == CMP_PS2);
    req.operation = SETUP_UPGRADE;
    sys.affected_count = 0;
    display();
    step = find(OBJ_SERVICE, svc.name, "", 0);
    CHECK(step != 0);
    if (!step)
        return;
    group.primary.expected = group.primary.inverse = step->expected;
    group.primary.intended = step->intended;
    group.related[0].expected = group.related[0].inverse = number(55);
    group.related[0].intended = number(56);
    group.related[0].first_original = number(99);
    group.related[0].owners_after = CMP_SMB;
    sys.affected_count = 1;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    {
        const struct setup_entry *e = inventory(OBJ_VALUE, group_value.name, group_value.value);
        CHECK(e && e->owners == CMP_PS2 && e->original.presence == STATE_ABSENT &&
              e->installed.bytes[0] == 56);
    }
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.affected_count = sys.source_count = sys.source_ok = 0;
    display();
    step = find(OBJ_VALUE, group_value.name, group_value.value, 0);
    CHECK(step && step->expected.bytes[0] == 56 && step->intended.presence == STATE_ABSENT);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed() &&
          !work.inventory.components && !state(&group_value) &&
          !inventory(OBJ_VALUE, group_value.name, group_value.value));
}

static void upgrade_agent(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    const struct setup_step *stop, *replace;
    struct setup_entry *monitor;
    unsigned i;
    CHECK(finish_install());
    monitor = inventory(image.kind, image.name, "");
    CHECK(monitor != NULL);
    if (!monitor)
        return;
    monitor->flags |= ENTRY_LOADED;
    sys.agent_running = 1;
    fake.agent = monitor->live;
    for (i = 0; i < sys.source_count; ++i)
        if (!strcmp(source[i].object.name, image.name))
            break;
    CHECK(i < sys.source_count);
    if (i == sys.source_count)
        return;
    source[i].live.bytes[0] ^= 1;
    req.operation = SETUP_UPGRADE;
    display();
    stop = find(OBJ_PROCESS, image.name, "", 0);
    replace = find(OBJ_FILE, image.name, "", 0);
    CHECK(stop && replace && stop->id < replace->id && replace->action == STEP_WRITE);
    CHECK(start().code == EXIT_DONE && fake.agent.presence == STATE_ABSENT);
    CHECK(state(&image) == source[i].live.bytes[0]);
}

/* The status program did not run when the plan was made and starts before its
 * step, as from its Startup entry after the restart of an uninstall. */
static void late_agent(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    const struct setup_step *stop;
    struct setup_entry *monitor;
    unsigned i;
    CHECK(finish_install());
    monitor = inventory(image.kind, image.name, "");
    CHECK(monitor != NULL);
    for (i = 0; i < sys.source_count; ++i)
        if (!strcmp(source[i].object.name, image.name))
            break;
    CHECK(i < sys.source_count);
    if (!monitor || i == sys.source_count)
        return;
    source[i].live.bytes[0] ^= 1;
    monitor->flags |= ENTRY_LOADED;
    sys.agent_running = 0;
    fake.agent = absent;
    req.operation = SETUP_UPGRADE;
    display();
    stop = find(OBJ_PROCESS, image.name, "", 0);
    CHECK(stop && stop->expected.presence == STATE_ABSENT);
    fake.agent = monitor->live;
    CHECK(start().code == EXIT_DONE && fake.agent.presence == STATE_ABSENT);
    CHECK(state(&image) == source[i].live.bytes[0]);
}

/* A power cut in an upgrade after the status program's file was written: after
 * the start the program runs again from its Startup entry and keeps its file.
 * The next run stops it again and finishes, forward or back, instead of
 * leaving part of the work each time. */
static void cut_after_agent(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_object readme = { OBJ_FILE, "RDCHID\\README.TXT", "" };
    struct setup_result result;
    struct setup_entry *monitor;
    struct setup_snapshot now;
    unsigned i, m = 0, n = 0, original;
    CHECK(finish_install());
    monitor = inventory(image.kind, image.name, "");
    CHECK(monitor != NULL);
    if (!monitor)
        return;
    monitor->flags |= ENTRY_LOADED;
    sys.agent_running = 1;
    fake.agent = monitor->live;
    fake.agent_holds = 1;
    for (i = 0; i < sys.source_count; ++i) {
        if (!strcmp(source[i].object.name, image.name))
            m = i;
        if (!strcmp(source[i].object.name, readme.name))
            n = i;
    }
    original = state(&image);
    source[m].live.bytes[0] ^= 1;
    source[n].live.bytes[0] ^= 1;
    req.operation = SETUP_UPGRADE;
    display();
    CHECK(find(OBJ_PROCESS, image.name, "", 0) && find(OBJ_FILE, readme.name, "", 0) &&
          find(OBJ_FILE, image.name, "", 0)->id < find(OBJ_FILE, readme.name, "", 0)->id);
    cut_on_readme = 1;
    if (!setjmp(power)) {
        start();
        CHECK(0);
        return;
    }
    lose_power();
    ports.restart.request(&fake);
    ports.registry.read(&fake, &image, &now);
    fake.agent = now;
    result = next_run(SETUP_INTERACTIVE);
    if (result.code == EXIT_RESTART) {
        ports.restart.request(&fake);
        result = next_run(SETUP_INTERACTIVE);
    }
    /* Undone as a whole: nothing is left to go on with. */
    CHECK(result.code == EXIT_FAILED && result.reason == REASON_RECOVERY);
    CHECK(state(&image) == original && fake.agent.presence == STATE_PRESENT);
    memset(&work, 0, sizeof(work));
    result = setup_inspect(&apply, &work, &resume.displayed);
    CHECK(!resume.displayed.sequence);
}

/* The same in a first installation, which has no stop step: "Undo it" stops the
 * program, takes its file back and ends in one run. */
static void undo_with_agent(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_result result;
    struct setup_snapshot now;
    unsigned holds, i;
    for (holds = 0; holds < 5; ++holds) {
        arrange();
        display();
        CHECK(!find(OBJ_PROCESS, image.name, "", 0));
        cut_on_readme = 1;
        if (!setjmp(power)) {
            start();
            CHECK(0);
            return;
        }
        lose_power();
        ports.restart.request(&fake);
        ports.registry.read(&fake, &image, &now);
        CHECK(now.presence == STATE_PRESENT);
        if (holds == 4) {
            /* A program put in its place since then is not Setup's to stop. */
            now.bytes[0] ^= 1;
            for (i = 0; i < fake.count; ++i)
                if (fake.slots[i].object.kind == image.kind &&
                    !strcmp(fake.slots[i].object.name, image.name))
                    fake.slots[i].live = fake.slots[i].durable = now;
        }
        fake.agent = now;
        fake.agent_holds = 1;
        /* One that does not end leaves its file, and the undo, to a later run. */
        fake.agent_pending = holds == 1;
        /* One that ends without letting go of the keys needs a restart. */
        fake.agent_owed = holds == 2;
        /* So does one that is still there. */
        fake.agent_timeout = holds == 3;
        resume.cancel = 1;
        result = next_run(SETUP_INTERACTIVE);
        if (holds == 4) {
            CHECK(fake.agent.presence == STATE_PRESENT && state(&image) == now.bytes[0]);
            resume.cancel = 0;
            fake.agent_holds = 0;
            break;
        }
        if (holds == 1 || holds == 3) {
            CHECK(result.code == EXIT_PENDING && fake.agent.presence == STATE_PRESENT &&
                  result.restart == (holds == 3));
            if (holds == 3)
                ports.restart.request(&fake);
            result = next_run(SETUP_INTERACTIVE);
        }
        CHECK(result.reason == REASON_RECOVERY && result.undone && result.restart == (holds == 2));
        CHECK(!state(&image) && fake.agent.presence == STATE_ABSENT);
        resume.cancel = 0;
        fake.agent_holds = 0;
        memset(&work, 0, sizeof(work));
        setup_inspect(&apply, &work, &resume.displayed);
        CHECK(!resume.displayed.sequence);
    }
}

static struct setup_result held;
static int owed_stop, timed_stop;

static int pending_stop(unsigned *source_index)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_entry *monitor;
    unsigned i;
    if (!finish_install())
        return 0;
    monitor = inventory(image.kind, image.name, "");
    if (!monitor)
        return 0;
    monitor->flags |= ENTRY_LOADED;
    sys.agent_running = 1;
    fake.agent = monitor->live;
    for (i = 0; i < sys.source_count; ++i)
        if (!strcmp(source[i].object.name, image.name))
            break;
    if (i == sys.source_count)
        return 0;
    source[i].live.bytes[0] ^= 1;
    *source_index = i;
    req.operation = SETUP_UPGRADE;
    display();
    if (!find(OBJ_PROCESS, image.name, "", 0))
        return 0;
    if (owed_stop)
        fake.agent_owed = 1;
    else if (timed_stop)
        fake.agent_timeout = 1;
    else
        fake.agent_pending = 1;
    held = start();
    return held.code == EXIT_PENDING &&
           fake.agent.presence == (owed_stop ? STATE_ABSENT : STATE_PRESENT);
}

static void stop_pending_continues(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_result result;
    unsigned i = 0, starts;
    int pending = pending_stop(&i);
    CHECK(pending && held.agent_held == 1 && !held.restart);
    if (!pending)
        return;
    /* The monitor ends its own close sequence before the next run. */
    fake.agent = absent;
    starts = fake.agent_starts;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && fake.agent.presence == STATE_ABSENT &&
          fake.agent_starts == starts);
    CHECK(state(&image) == source[i].live.bytes[0]);

    /* A monitor still closing at the next run keeps the stop pending. */
    pending = pending_stop(&i);
    CHECK(pending);
    if (!pending)
        return;
    fake.agent_pending = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING &&
          fake.agent.presence == STATE_PRESENT);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && fake.agent.presence == STATE_ABSENT);
    CHECK(state(&image) == source[i].live.bytes[0]);
}

static void stop_owed_waits_for_restart(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_result result;
    unsigned i = 0;
    unsigned char original;
    int pending;
    owed_stop = 1;
    pending = pending_stop(&i);
    owed_stop = 0;
    CHECK(pending && held.agent_held == 2 && held.restart);
    if (!pending)
        return;
    original = (unsigned char)(source[i].live.bytes[0] ^ 1);
    /* The monitor is gone, but its cleanup is not confirmed in this boot. */
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.agent_held == 2 && result.restart &&
          state(&image) == original);
    ports.restart.request(&fake);
    /* After the restart the monitor has not started again. */
    fake.agent = absent;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && fake.agent.presence == STATE_ABSENT &&
          state(&image) == source[i].live.bytes[0]);
}

static void stop_timeout_then_unconfirmed_exit(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_result result;
    unsigned i = 0, calls;
    unsigned char original;
    int pending;
    timed_stop = 1;
    pending = pending_stop(&i);
    timed_stop = 0;
    CHECK(pending && held.agent_held == 2 && held.restart);
    if (!pending)
        return;
    original = (unsigned char)(source[i].live.bytes[0] ^ 1);
    /* A retry in this boot would find the monitor without its window. */
    fake.agent_pending = 1;
    calls = fake.agent_calls;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.agent_held == 2 && fake.agent_calls == calls &&
          state(&image) == original);
    fake.agent_pending = 0;
    /* It then ends with nothing to show its release. */
    fake.agent = absent;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.agent_held == 2 && result.restart &&
          state(&image) == original);
    ports.restart.request(&fake);
    fake.agent = absent;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && state(&image) == source[i].live.bytes[0]);
}

static void stop_replacement_after_close(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_result result;
    unsigned i = 0, calls;
    unsigned char original;
    int pending;
    struct setup_snapshot running;
    owed_stop = 1;
    pending = pending_stop(&i);
    owed_stop = 0;
    CHECK(pending && fake.agent.presence == STATE_ABSENT);
    if (!pending)
        return;
    original = (unsigned char)(source[i].live.bytes[0] ^ 1);
    running = inventory(image.kind, image.name, "")->live;
    /* The instance that received the close ended unconfirmed; a distinct
     * new instance of the same installed image now runs. Its clean exit
     * would say nothing about the first. */
    fake.agent = running;
    fake.agent_instance = 2;
    calls = fake.agent_calls;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.agent_held == 2 && fake.agent_calls == calls &&
          fake.agent.presence == STATE_PRESENT && fake.agent_instance == 2 &&
          state(&image) == original);
}

static void stop_cancel_after_unconfirmed(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_result result;
    unsigned i = 0, starts;
    unsigned char original;
    int pending;
    owed_stop = 1;
    pending = pending_stop(&i);
    owed_stop = 0;
    CHECK(pending);
    if (!pending)
        return;
    original = (unsigned char)(source[i].live.bytes[0] ^ 1);
    starts = fake.agent_starts;
    resume.cancel = 1;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.restart && fake.agent_starts == starts &&
          fake.agent.presence == STATE_ABSENT && state(&image) == original);
    /* Only what the journal has on disk carries the request further. */
    lose_power();
    /* Setup started again in this boot still finds the hold. */
    resume.cancel = 0;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.agent_held == 2 && state(&image) == original);
    /* The run after the restart reverses without being asked again. */
    ports.restart.request(&fake);
    fake.agent = absent;
    lose_power();
    next_run(SETUP_INTERACTIVE);
    CHECK(fake.agent_starts == starts + 1 && fake.agent.presence == STATE_PRESENT &&
          state(&image) == original);
    CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE &&
          !resume.displayed.sequence && !durable_store.length[STORE_PLAN]);
}

/* A held reversal whose step names a journal slot that does not exist. */
static void stop_cancel_bad_index(void)
{
    static struct setup_saved_plan saved;
    struct setup_progress progress;
    enum setup_store slot;
    unsigned i = 0, used;
    int pending;
    owed_stop = 1;
    pending = pending_stop(&i);
    owed_stop = 0;
    CHECK(pending);
    if (!pending)
        return;
    resume.cancel = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING);
    resume.cancel = 0;
    memcpy(&saved, storage(&durable_store, STORE_PLAN), sizeof(saved));
    for (i = 0; i < saved.plan.count; ++i)
        if (saved.steps[i].action == STEP_STOP_AGENT)
            saved.steps[i].after = 0x70000000;
    used = offsetof(struct setup_saved_plan, steps) + saved.plan.count * sizeof(saved.steps[0]);
    saved.checksum = fixture_crc(&saved, used);
    memcpy(storage(&durable_store, STORE_PLAN), &saved, sizeof(saved));
    for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
        if (durable_store.length[slot] != sizeof(progress))
            continue;
        memcpy(&progress, storage(&durable_store, slot), sizeof(progress));
        progress.plan_checksum = saved.checksum;
        progress.checksum = fixture_crc(&progress, sizeof(progress));
        memcpy(storage(&durable_store, slot), &progress, sizeof(progress));
    }
    volatile_store = durable_store;
    CHECK(setup_inspect(&apply, &work, &resume.displayed).reason == REASON_RECORD &&
          !resume.displayed.sequence);
}

static void stop_interrupted_after_close(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_entry *monitor;
    struct setup_result result;
    unsigned i;
    unsigned char original;
    CHECK(finish_install());
    monitor = inventory(image.kind, image.name, "");
    CHECK(monitor != NULL);
    if (!monitor)
        return;
    monitor->flags |= ENTRY_LOADED;
    sys.agent_running = 1;
    fake.agent = monitor->live;
    for (i = 0; i < sys.source_count; ++i)
        if (!strcmp(source[i].object.name, image.name))
            break;
    CHECK(i < sys.source_count);
    if (i == sys.source_count)
        return;
    original = source[i].live.bytes[0];
    source[i].live.bytes[0] ^= 1;
    req.operation = SETUP_UPGRADE;
    display();
    /* Setup stops after the close and before it records the result. */
    cut_on_agent = 1;
    if (!setjmp(power)) {
        start();
        CHECK(0);
        return;
    }
    lose_power();
    CHECK(fake.agent.presence == STATE_ABSENT);
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.agent_held == 2 && state(&image) == original);
}

static void stop_unconfirmed_twice(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_result result;
    unsigned i = 0;
    unsigned char original;
    int pending;
    owed_stop = 1;
    pending = pending_stop(&i);
    owed_stop = 0;
    CHECK(pending);
    if (!pending)
        return;
    original = (unsigned char)(source[i].live.bytes[0] ^ 1);
    ports.restart.request(&fake);
    /* The monitor started at logon also ends without confirming release. */
    fake.agent_owed = 1;
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.agent_held == 2 && state(&image) == original);
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_PENDING && result.agent_held == 2 && fake.agent.presence == STATE_ABSENT &&
          state(&image) == original);
    ports.restart.request(&fake);
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && state(&image) == source[i].live.bytes[0]);
}

static void stop_pending_cancelled(void)
{
    struct setup_object image = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    unsigned i = 0;
    unsigned char original;
    int pending = pending_stop(&i);
    CHECK(pending);
    if (!pending)
        return;
    original = (unsigned char)(source[i].live.bytes[0] ^ 1);
    resume.cancel = 1;
    next_run(SETUP_INTERACTIVE);
    resume.cancel = 0;
    CHECK(fake.agent.presence == STATE_PRESENT && state(&image) == original);
}

static void other_loaded_setup(void)
{
    CHECK(finish_install());
    inventory(OBJ_FILE, "RDCHID\\SETUP.EXE", "")->flags |= ENTRY_LOADED;
    sys.self_remove_ready = 0;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    CHECK(!find(OBJ_FILE, "RDCHID\\SETUP.EXE", "", 0));
}

static void leftover_setup(void)
{
    struct setup_object worker = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
    struct setup_result result;
    const struct setup_step *step;
    struct setup_snapshot live_worker;
    unsigned i;
    CHECK(finish_install());
    inventory(worker.kind, worker.name, "")->flags |= ENTRY_LOADED;
    sys.launched_installed_setup = 1;
    sys.self_remove_ready = 0;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    step = find(worker.kind, worker.name, "", 0);
    CHECK(step && step->action == STEP_INVENTORY && !step->owners_after);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    result = next_run(SETUP_INTERACTIVE);
    CHECK(result.code == EXIT_DONE && result.retained && !strcmp(result.retained->name, worker.name));
    CHECK(ports.files.inspect(&fake, &worker, &live_worker) == PORT_OK &&
          live_worker.presence == STATE_PRESENT);
    CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE &&
          !resume.displayed.sequence);
    for (i = 0; i < work.inventory.count; ++i)
        if (work.inventory.entries[i].object.kind == worker.kind &&
            !strcmp(work.inventory.entries[i].object.name, worker.name))
            break;
    CHECK(i == work.inventory.count);
}

/* Started from Add/Remove Programs: the installed Setup that runs goes too. */
static void running_setup(void)
{
    struct setup_object worker = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
    struct setup_result result;
    const struct setup_step *step;
    struct setup_snapshot live_worker;
    CHECK(finish_install());
    inventory(worker.kind, worker.name, "")->flags |= ENTRY_LOADED;
    sys.launched_installed_setup = 1;
    sys.self_remove_ready = 0;
    sys.self_rename_ready = 1;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    step = find(worker.kind, worker.name, "", 0);
    CHECK(step && step->action == STEP_WRITE);
    result = finish_restarts(start());
    CHECK(result.code == EXIT_DONE && !result.retained);
    CHECK(ports.files.inspect(&fake, &worker, &live_worker) == PORT_OK &&
          live_worker.presence == STATE_ABSENT);
}

static void agent_recovery(void)
{
    const struct setup_step *stop;
    int ready = finish_install();
    CHECK(ready);
    if (!ready)
        return;
    sys.agent_running = 1;
    fake.agent = inventory(OBJ_FILE, files[4], "")->live;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    stop = find(OBJ_PROCESS, files[4], "", 0);
    CHECK(stop && stop->inverse.presence == STATE_PRESENT &&
          stop->intended.presence == STATE_ABSENT);
    /* Exercise the agent inverse in a reversible synthetic transaction.
     * The retirement sweep separately checks the forward-only handback. */
    {
        unsigned i;
        for (i = 0; i < plan.count; ++i)
            steps[i].handback = 0;
    }
    decision.plan_digest = setup_plan_digest(&plan);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    cut_on_agent = 1;
    if (!setjmp(power)) {
        next_run(SETUP_INTERACTIVE);
        CHECK(0);
        return;
    }
    lose_power();
    CHECK(fake.agent.presence == STATE_ABSENT);
    /* The interrupted stop may have posted its close, so cancellation in
     * this boot waits for a restart; after it the cancelled run takes the
     * inverse. */
    resume.cancel = 1;
    {
        struct setup_result held_cancel = next_run(SETUP_INTERACTIVE);
        CHECK(held_cancel.code == EXIT_PENDING && held_cancel.restart &&
              fake.agent.presence == STATE_ABSENT);
    }
    ports.restart.request(&fake);
    fake.agent = absent;
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)) && fake.agent.presence == STATE_PRESENT);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && installed() &&
          work.inventory.components == CMP_PS2 && fake.agent.presence == STATE_PRESENT);
    resume.cancel = 0;

    /* A qualified but already stopped agent remains stopped on rollback. */
    sys.agent_running = 0;
    fake.agent = absent;
    display();
    stop = find(OBJ_PROCESS, files[4], "", 0);
    CHECK(stop && stop->expected.presence == STATE_ABSENT && stop->inverse.presence == STATE_ABSENT);
}

static void independent_components(void)
{
    struct setup_object smb = { OBJ_SERVICE, "RDCSMB", "" };
    struct setup_snapshot competing = number(45);
    CHECK(finish_install());
    entry(smb.kind, smb.name, "", competing);
    ports.services.configure(&fake, &smb, &competing);
    ports.services.flush_hive(&fake, &smb);
    req.operation = SETUP_UPGRADE;
    req.selected = CMP_SMB | CMP_HIDI;
    display();
    CHECK(plan.selected == CMP_HIDI && plan.removed == CMP_PS2 && plan.blocked == CMP_SMB);
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING && installed() &&
          work.inventory.components == CMP_HIDI && state(&smb) == 45);
}

static void committed_defaults(void)
{
    const struct setup_step *step;
    struct setup_entry *e;
    struct setup_object debug = { OBJ_VALUE, "Services\\RDCPS2\\Parameters", "DebugLevel" };
    struct setup_snapshot edit = number(9);
    arrange();
    display();
    step = find(OBJ_VALUE, debug.name, debug.value, 0);
    CHECK(step != 0);
    if (!step)
        return;
    steps[step->id - 1].intended = steps[step->id - 1].shipped_default = number(2);
    decision.plan_digest = setup_plan_digest(&plan);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    ports.registry.write(&fake, &debug, &edit);
    ports.registry.flush(&fake, &debug);
    CHECK(installed());
    req.operation = SETUP_UPGRADE;
    display();
    CHECK(start().code == EXIT_DONE && state(&debug) == 9 && installed());
    e = inventory(OBJ_VALUE, debug.name, debug.value);
    CHECK(e && e->old_default.bytes[0] == 1 && e->installed.bytes[0] == 2);
    edit = number(2);
    ports.registry.write(&fake, &debug, &edit);
    ports.registry.flush(&fake, &debug);
    CHECK(installed());
    display();
    CHECK(start().code == EXIT_DONE && state(&debug) == 2 &&
          !find(OBJ_VALUE, debug.name, debug.value, 0));
}

static void competing_owner(void)
{
    struct setup_object platform = { OBJ_START, "platsmb", "" };
    struct setup_object rdc = { OBJ_SERVICE, "RDCSMB", "" };
    struct setup_result r;
    arrange();
    req.selected = CMP_SMB;
    display();
    CHECK(plan.selected == CMP_SMB && !state(&platform));
    competing_on_smb_stage = 1;
    r = start();
    CHECK(r.code == EXIT_FAILED && !r.restart && state(&platform) == 1 && !state(&rdc));
    ports.restart.request(&fake);
    CHECK(fake.boot_platform_smb && !fake.boot_rdc_smb);
}

static void absent_i2c_handback(void)
{
    struct setup_object i2c = { OBJ_SERVICE, "RDCHIDI", "" };
    struct setup_object old = { OBJ_START, "plathidi", "" };
    struct setup_entry *handoff;
    unsigned i;

    arrange();
    req.selected = sys.takeover = sys.handback_ready = CMP_HIDI;
    handoff = entry(old.kind, old.name, "", absent);
    handoff->installed = absent;
    handoff->original = number(1);
    handoff->owners = CMP_HIDI;
    handoff->flags = ENTRY_OWNED;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    CHECK(start().code == EXIT_RESTART && state(&i2c) == 4 && !state(&old));
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed() &&
          !work.inventory.components && !state(&i2c) && !state(&old) &&
          fake.last_verify == VERIFY_RELEASED_I2C);
    for (i = 0; i < work.inventory.count; ++i)
        CHECK(strcmp(work.inventory.entries[i].object.name, old.name) != 0);
}

static void reverse_only_booted_range(void)
{
    struct setup_object rdc = { OBJ_SERVICE, "RDCSMB", "" };
    struct setup_object platform = { OBJ_START, "platsmb", "" };
    struct setup_snapshot original = number(1);
    struct setup_result r;

    arrange();
    req.selected = sys.takeover = sys.handback_ready = CMP_SMB;
    entry(platform.kind, platform.name, "", original);
    ports.services.configure(&fake, &platform, &original);
    ports.services.flush_hive(&fake, &platform);
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    {
        const struct setup_step *enable = find(OBJ_SERVICE, rdc.name, "", 0);
        while (enable && enable->intended.bytes[0] != 1)
            enable = find(OBJ_SERVICE, rdc.name, "", enable->id);
        CHECK(enable != NULL);
        if (!enable)
            return;
        cut_after_smb_enable = enable->id;
    }
    if (!setjmp(power)) {
        next_run(SETUP_INTERACTIVE);
        CHECK(0);
        return;
    }
    lose_power();
    CHECK(!fake.boot_rdc_smb && !fake.boot_platform_smb && state(&rdc) == 1);
    resume.recovery_consent = CMP_SMB;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(reverse_restart(r) && !state(&rdc) && state(&platform) == 1);
    if (r.restart)
        ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && !r.restart && fake.restarts == 2 &&
          fake.boot_platform_smb && !fake.boot_rdc_smb);
}

static setup_flush platform_flush;

static enum setup_status cut_after_platform_flush(void *ctx, const struct setup_object *o)
{
    enum setup_status status = platform_flush(ctx, o);
    if (status == PORT_OK && o->kind == OBJ_START && !strcmp(o->name, "platsmb"))
        longjmp(power, 1);
    return status;
}

static void reverse_intent_boot(void)
{
    struct setup_object platform = { OBJ_START, "platsmb", "" };
    struct setup_snapshot original = number(1);
    struct setup_result r;
    static unsigned n;

    for (n = 1; n <= 3; ++n) {
        arrange();
        req.selected = sys.takeover = sys.handback_ready = CMP_SMB;
        entry(platform.kind, platform.name, "", original);
        ports.services.configure(&fake, &platform, &original);
        ports.services.flush_hive(&fake, &platform);
        fake.boot_platform_smb = 1;
        display();
        CHECK(start().code == EXIT_RESTART && state(&platform) == 4);
        resume.cancel = 1;
        resume.recovery_consent = CMP_SMB;
        if (n == 3) {
            platform_flush = ports.services.flush_hive;
            ports.services.flush_hive = cut_after_platform_flush;
        } else {
            cut_progress_phase = 6; /* REVERSE */
            cut_progress_flushes = n;
        }
        if (!setjmp(power)) {
            next_run(SETUP_INTERACTIVE);
            CHECK(0);
            return;
        }
        if (n == 3)
            ports.services.flush_hive = platform_flush;
        lose_power();
        CHECK(state(&platform) == (n == 3 ? 1U : 4U) && fake.boot_platform_smb);
        CHECK(ports.restart.request(&fake) == PORT_OK);
        CHECK(fake.boot_platform_smb == (n == 3) && !fake.boot_rdc_smb);
        resume.cancel = 0;
        r = next_run(SETUP_INTERACTIVE);
        if (n == 3) {
            CHECK(r.code == EXIT_FAILED && !r.restart && state(&platform) == 1 &&
                  fake.boot_platform_smb && !fake.boot_rdc_smb && fake.restarts == 1 &&
                  fake.last_verify == VERIFY_PLATFORM_SMB);
            continue;
        }
        CHECK(reverse_restart(r) && state(&platform) == 1);
        if (r.restart)
            ports.restart.request(&fake);
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_FAILED && !r.restart && fake.boot_platform_smb &&
              !fake.boot_rdc_smb && fake.restarts == 2 &&
              fake.last_verify == VERIFY_PLATFORM_SMB);
    }
}

static void input_owners(void)
{
    struct setup_object smb = { OBJ_SERVICE, "RDCSMB", "" };
    struct setup_object old_smb = { OBJ_START, "platsmb", "" };
    struct setup_object i2c = { OBJ_SERVICE, "RDCHIDI", "" };
    struct setup_object old_i2c = { OBJ_START, "plathidi", "" };
    struct setup_entry *handoff;
    struct setup_snapshot original = number(1), off = number(4);
    struct setup_step_event event;
    unsigned i;
    arrange();
    req.selected = sys.takeover = sys.handback_ready = CMP_SMB;
    entry(old_smb.kind, old_smb.name, "", original);
    ports.services.configure(&fake, &old_smb, &original);
    ports.services.flush_hive(&fake, &old_smb);
    display();
    CHECK(setup_step_event(&plan, plan.count - 1, &event) &&
          event.smb_verify == VERIFY_RDC_SMB && event.inverse_smb_verify == VERIFY_RELEASED_SMB);
    CHECK(start().code == EXIT_RESTART && state(&old_smb) == 4 && !state(&smb));
    ports.restart.request(&fake);
    decision.consent = 0;
    CHECK(next_run(SETUP_UNATTENDED).code == EXIT_RESTART &&
          !fake.boot_rdc_smb && !fake.boot_platform_smb && state(&smb) == 1);
    decision.consent = CMP_SMB;
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    CHECK(start().code == EXIT_RESTART && state(&smb) == 4 && state(&old_smb) == 4);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_RESTART &&
          !fake.boot_rdc_smb && !fake.boot_platform_smb && state(&old_smb) == 1);
    ports.restart.request(&fake);
    fake.wrong_smb_owner = 1;
    {
        unsigned writes = fake.writes;
        CHECK(next_run(SETUP_INTERACTIVE).reason == REASON_CONSENT &&
              fake.writes == writes && state(&smb) == 4 && state(&old_smb) == 1);
        CHECK(setup_inverse_consent(&work) == CMP_SMB);
    }
    resume.recovery_consent = CMP_SMB;
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)) &&
          state(&smb) == 4 && state(&old_smb) == 4);
    ports.restart.request(&fake);
    fake.wrong_smb_owner = 0;
    resume.recovery_consent = 0;
    {
        unsigned writes = fake.writes;
        CHECK(next_run(SETUP_INTERACTIVE).reason == REASON_CONSENT &&
              fake.writes == writes && state(&smb) == 4 && state(&old_smb) == 4);
    }
    resume.recovery_consent = CMP_SMB;
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)) &&
          state(&smb) == 1 && state(&old_smb) == 4);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && installed() &&
          work.inventory.components == CMP_SMB && fake.last_verify == VERIFY_RDC_SMB);
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed() &&
          !work.inventory.components && fake.last_verify == VERIFY_PLATFORM_SMB);

    arrange();
    req.selected = sys.takeover = sys.handback_ready = CMP_HIDI;
    handoff = entry(old_i2c.kind, old_i2c.name, "", off);
    handoff->installed = off;
    handoff->original = original;
    handoff->owners = CMP_HIDI;
    handoff->flags = ENTRY_OWNED;
    ports.services.configure(&fake, &old_i2c, &off);
    ports.services.flush_hive(&fake, &old_i2c);
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_UNATTENDED).code == EXIT_DONE && installed() &&
          fake.last_verify == VERIFY_RDC_I2C);
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    CHECK(start().code == EXIT_RESTART && state(&i2c) == 4 && state(&old_i2c) == 4);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_RESTART &&
          fake.last_verify == VERIFY_I2C_STOOD_DOWN &&
          !fake.boot_rdc_i2c && !fake.boot_platform_i2c &&
          state(&i2c) == 4 && state(&old_i2c) == 1);
    ports.restart.request(&fake);
    fake.wrong_i2c_owner = 1;
    resume.recovery_consent = CMP_HIDI;
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)) &&
          state(&i2c) == 4 && state(&old_i2c) == 4);
    fake.wrong_i2c_owner = 0;
    ports.restart.request(&fake);
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)) && state(&i2c) == 1 &&
          state(&old_i2c) == 4 && fake.last_verify == VERIFY_I2C_STOOD_DOWN);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && installed() &&
          work.inventory.components == CMP_HIDI && fake.last_verify == VERIFY_RDC_I2C);
    display();
    CHECK(start().code == EXIT_RESTART);
    for (i = 0; i < 2; ++i) {
        ports.restart.request(&fake);
        if (!i)
            CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_RESTART);
        else
            CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed() &&
                  !work.inventory.components && fake.last_verify == VERIFY_PLATFORM_I2C);
    }
}

static void journal_capacity(void)
{
    struct setup_stamp stamp;
    struct setup_result r;
    struct setup_object cal = { OBJ_VALUE, "Services\\RDCPS2\\Parameters", "" };
    struct setup_object extra = { OBJ_VALUE, "Software\\RDC\\WinHid", "" };
    struct setup_snapshot sample = number(77);
    struct setup_entry *e;
    unsigned i, count, fill, kept = 0;
    arrange();
    req.selected = CMP_PS2 | CMP_SMB | CMP_HIDI;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    count = plan.count;
    /* The settings this removal keeps, as its own plan lists them. */
    for (i = 0; i < count; ++i)
        kept += steps[i].object.kind == OBJ_VALUE && strstr(steps[i].object.name, "\\Retained\\");
    CHECK(count > 260 && count < SETUP_LIMIT && kept);
    if (count < 260 || count >= SETUP_LIMIT)
        return;
    fill = (SETUP_LIMIT - count - 8) / 2;
    for (i = 0; i < fill; ++i) {
        sprintf(cal.value, "JournalCalibration%u", i);
        e = entry(cal.kind, cal.name, cal.value, sample);
        e->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
        e->owners = CMP_PS2;
        e->original = absent;
        e->installed = sample;
        ports.registry.write(&fake, &cal, &sample);
        ports.registry.flush(&fake, &cal);
    }
    for (i = count + 2 * fill; i < SETUP_LIMIT; ++i) {
        sprintf(extra.value, "RemovalRecord%u", i);
        e = entry(extra.kind, extra.name, extra.value, sample);
        e->flags = ENTRY_OWNED;
        e->owners = CMP_COMMON;
        e->original = absent;
        e->installed = sample;
        ports.registry.write(&fake, &extra, &sample);
        ports.registry.flush(&fake, &extra);
    }
    display();
    CHECK(plan.count == SETUP_LIMIT);
    {
        unsigned j, writes = fake.writes;
        fixture = "cleanup_total_capacity";
        for (i = 0; i < sys.entry_count; ++i)
            for (j = 0; j < SETUP_RELATED_LIMIT; ++j)
                sprintf(live[i].peer_cleanup_owner[j], "C%u", i * SETUP_RELATED_LIMIT + j);
        r = start();
        CHECK(r.reason == REASON_CAPACITY && fake.writes == writes);
        for (i = 0; i < sys.entry_count; ++i)
            memset(live[i].peer_cleanup_owner, 0, sizeof(live[i].peer_cleanup_owner));
        fixture = "journal_capacity";
    }
    CHECK(start().code == EXIT_RESTART &&
          durable_store.length[STORE_PLAN] == sizeof(struct setup_saved_plan));
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).code != EXIT_FAILED && stamp.sequence &&
          work.saved.plan.count == SETUP_LIMIT && work.saved.steps[SETUP_LIMIT - 1].id == SETUP_LIMIT);
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.target_count == SETUP_LIMIT &&
          r.targets[0].status == PORT_OK && r.targets[SETUP_LIMIT - 1].status == PORT_OK);
    CHECK(r.code == EXIT_DONE && r.verified == SETUP_LIMIT - 1 && installed() &&
          work.inventory.generation == 2 && !work.inventory.components && !state(&cal));
    CHECK(work.inventory.count == kept + fill && !state(&extra));
    req.operation = SETUP_INSTALL;
    req.selected = CMP_PS2 | CMP_SMB | CMP_HIDI;
    display();
    count = plan.count;
    CHECK(count >= SETUP_LIMIT - 16 && count <= SETUP_LIMIT && start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.target_count == count && count &&
          r.targets[0].status == PORT_OK && r.targets[count - 1].status == PORT_OK);
    CHECK(r.code == EXIT_DONE && r.verified == count - 1 && installed() &&
          work.inventory.generation == 3 && work.inventory.components == req.selected &&
          state(&cal) == 77);
    printf("Storage bytes: step %u, plan %u, progress %u, generation %u, workspace %u\n",
           (unsigned)sizeof(struct setup_step), (unsigned)sizeof(struct setup_saved_plan),
           (unsigned)sizeof(struct setup_progress), (unsigned)sizeof(struct setup_generation),
           (unsigned)sizeof(struct setup_workspace));
    printf("Journal capacity: %u removal and %u reinstall steps; %u retained calibration values, %u kept settings\n",
           SETUP_LIMIT, count, fill, kept);
}

static void early_boot_case(int input_ok)
{
    struct setup_result r;
    arrange();
    display();
    cut_on_stock_flush = 1;
    if (!setjmp(power)) {
        start();
        CHECK(0);
        return;
    }
    lose_power();
    CHECK(state(&stock_port) == 4 && !fake.verify_calls);
    fake.input_ok = input_ok;
    if (!input_ok)
        fake.next_control_set = fake.control_set + 1;
    ports.restart.request(&fake);
    if (input_ok) {
        unsigned writes = fake.writes;
        fake.input_timeout = 1;
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_PENDING && !r.restart && fake.writes == writes);
        fake.input_timeout = 0;
        fake.verifier_failure = 1;
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_FAILED && !r.restart && fake.writes == writes &&
              state(&stock_port) == 4);
        fake.verifier_failure = 0;
        if (state(&stock_port) != 4)
            return;
    }
    r = next_run(SETUP_INTERACTIVE);
    CHECK(fake.verify_calls && fake.last_verify == VERIFY_RDC_INPUT && reverse_restart(r));
    CHECK(state(&stock_port) == 1 && state(&displaced) == 1);
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && !r.restart && fake.last_verify == VERIFY_STOCK_INPUT);
    CHECK(r.target_count && r.targets[0].status == PORT_OK && r.targets[0].reason == REASON_NONE);
}

static void early_boot(void)
{
    early_boot_case(1);
    early_boot_case(0);
}

static void self_removal(void)
{
    struct setup_object worker = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
    struct setup_object queue = worker;
    struct setup_snapshot got;
    struct setup_result r;
    unsigned i;
    queue.kind = OBJ_DEFERRED;
    CHECK(finish_install());
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, worker.name))
            live[i].flags |= ENTRY_LOADED;
    fake.reject_loaded = 1;
    sys.deferred_files = 1;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    CHECK(plan.count && steps[plan.count - 1].final_deferred);
    CHECK(start().restart);
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && r.restart &&
          state(&worker) == 4 && state(&trigger_item) && fake.deferred_flushes);
    CHECK(ports.files.read_deferred(&fake, &queue, &got) == PORT_OK &&
          got.presence == STATE_PRESENT && got.type == SETUP_DELETE);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && r.restart);
    r = continue_after_token_deletion(&worker);
    CHECK(r.code == EXIT_PENDING && r.restart && state(&trigger_item));
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && !state(&worker) && !state(&trigger_item));
    CHECK(installed() && !work.inventory.components && !work.inventory.count &&
          fake.backup_durable.presence == STATE_ABSENT);

    arrange();
    display();
    for (i = 0; i < plan.count; ++i)
        if (steps[i].object.kind == OBJ_FILE &&
            !strcmp(steps[i].object.name, worker.name)) {
            struct setup_effect *q = &steps[i].related[0];
            steps[i].action = STEP_DEFER_FILE;
            q->object = queue;
            q->expected = q->inverse = absent;
            q->intended = steps[i].intended;
            steps[i].related_count = 1;
        }
    ports.files.flush_deferred = 0;
    decision.plan_digest = setup_plan_digest(&plan);
    CHECK(start().code == EXIT_FAILED && !state(&worker) && !fake.deferred_flushes);
}

static void durable_gates(void)
{
    struct setup_object worker = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
    struct setup_result r;
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    fake.fail_barrier = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED &&
          durable_store.length[STORE_PLAN] && !durable_store.length[STORE_HEADER0]);

    arrange();
    display();
    fail_image_readback = 1;
    guard_after_barrier = 1;
    r = start();
    CHECK(r.code == EXIT_FAILED && state(&displaced) == 1 &&
          state(&worker) == 4 && durable_store.length[STORE_PLAN]);

    arrange();
    display();
    CHECK(start().restart);
    guard_after_barrier = 1;
    resume.cancel = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && state(&worker) == 4 && durable_store.length[STORE_PLAN]);
}

static unsigned long fixture_crc(const void *data, unsigned size)
{
    const unsigned char *bytes = data;
    unsigned long crc = 0xffffffffUL;
    const unsigned first = offsetof(struct setup_header, checksum);
    unsigned i, b;
    for (i = 0; i < size; ++i) {
        if (i < first || i >= first + sizeof(unsigned long))
            crc ^= bytes[i];
        for (b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ (crc & 1 ? 0xedb88320UL : 0);
    }
    return crc ^ 0xffffffffUL;
}

static void store_v3_progress(enum setup_store slot)
{
    struct setup_progress j;
    unsigned char *bytes = storage(&durable_store, slot);
    unsigned prefix = offsetof(struct setup_progress, retirement_armed);
    unsigned suffix = offsetof(struct setup_progress, key_residuals) -
                      offsetof(struct setup_progress, trigger);
    unsigned members = sizeof(j.member_step) + 4; /* Version 3 member slots. */

    CHECK(prefix + suffix + members == 1348);
    memcpy(&j, bytes, sizeof(j));
    j.version = 3;
    j.length = prefix + suffix + members;
    memcpy(bytes, &j, prefix);
    memcpy(bytes + prefix, &j.trigger, suffix);
    memcpy(bytes + prefix + suffix, &j.member_step, members);
    j.checksum = fixture_crc(bytes, (unsigned)j.length);
    memcpy(bytes + offsetof(struct setup_progress, checksum), &j.checksum, sizeof(j.checksum));
    durable_store.length[slot] = (unsigned)j.length;
}

/* Build the committed wire prefix independently of the current member offsets. */
static unsigned historical_progress(unsigned char *bytes, const struct setup_progress *j,
                                    unsigned version, unsigned core_length)
{
    unsigned prefix = offsetof(struct setup_progress, forward_only) + sizeof(j->forward_only);
    unsigned omitted = version >= 8 ? 0 : 2 * sizeof(unsigned);
    unsigned members = offsetof(struct setup_progress, member_status);
    unsigned finish = offsetof(struct setup_progress, calibration);
    unsigned growth = version >= 9 ? 0 : finish - members - 4;
    struct setup_progress header = *j;
    header.version = version;
    header.length = core_length - omitted - growth;
    memcpy(bytes, &header, prefix);
    memcpy(bytes + prefix, (const unsigned char *)j + prefix + omitted,
           finish - prefix - omitted - growth);
    memcpy(bytes + finish - omitted - growth, (const unsigned char *)j + finish,
           core_length - finish);
    header.checksum = fixture_crc(bytes, (unsigned)header.length);
    memcpy(bytes + offsetof(struct setup_progress, checksum), &header.checksum, sizeof(header.checksum));
    return (unsigned)header.length;
}

static void legacy_finish_progress(void)
{
    struct setup_progress j;
    struct setup_stamp stamp;
    enum setup_store slot;
    unsigned length = offsetof(struct setup_progress, calibration);

    static const unsigned long versions[] = { 6, 8, SETUP_PROGRESS_FORMAT };
    unsigned i;

    for (i = 0; i < sizeof(versions) / sizeof(versions[0]); ++i) {
        CHECK(finish_install() && !durable_store.length[STORE_PLAN]);
        for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
            unsigned char *bytes = storage(&durable_store, slot);
            memcpy(&j, bytes, sizeof(j));
            durable_store.length[slot] = historical_progress(bytes, &j, versions[i], length);
        }

        lose_power();
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE);
        CHECK(work.inventory.generation == 1 && !stamp.sequence &&
              !work.progress[work.active].calibration.stage &&
              !work.progress[work.active].reservation.stage);
    }
}

static void malformed_historical_progress(void)
{
    struct setup_progress j;
    struct setup_stamp stamp;
    enum setup_store slot;
    unsigned version, corrupt_crc;

    for (version = 6; version <= 7; ++version)
        for (corrupt_crc = 0; corrupt_crc < 2; ++corrupt_crc) {
            unsigned limit = version == 6 ? offsetof(struct setup_progress, calibration) :
                                            offsetof(struct setup_progress, calibration_waiting);
            CHECK(finish_install());
            j = work.progress[work.active];
            for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
                unsigned char *bytes = storage(&durable_store, slot);
                /* A stamped current prefix is not a historical wire record. */
                durable_store.length[slot] = historical_progress(bytes, &j, corrupt_crc ? version : SETUP_PROGRESS_FORMAT, limit);
                if (corrupt_crc) {
                    bytes[offsetof(struct setup_progress, checksum)] ^= 1;
                } else {
                    j.version = version;
                    j.length = limit;
                    j.checksum = fixture_crc(&j, limit);
                    memcpy(bytes, &j, limit);
                }
            }
            lose_power();
            CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
        }
}

static void premerge_progress(void)
{
    struct setup_progress j;
    struct setup_stamp stamp;
    enum setup_store slot;
    unsigned prefix = offsetof(struct setup_progress, retirement_armed);
    unsigned gap = sizeof(j.retirement_armed) + sizeof(j.scm_cancel);
    unsigned finish = offsetof(struct setup_progress, calibration);
    unsigned growth = finish - offsetof(struct setup_progress, member_status) - 4;

    CHECK(finish_install());
    j = work.progress[work.active];
    j.version = 8;
    j.length = sizeof(j) - gap - growth;
    for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
        unsigned char *bytes = storage(&durable_store, slot);
        ++j.sequence;
        memcpy(bytes, &j, prefix);
        memcpy(bytes + prefix, (unsigned char *)&j + prefix + gap,
               finish - prefix - gap - growth);
        memcpy(bytes + finish - gap - growth, (unsigned char *)&j + finish,
               sizeof(j) - finish);
        j.checksum = fixture_crc(bytes, (unsigned)j.length);
        memcpy(bytes + offsetof(struct setup_progress, checksum), &j.checksum, sizeof(j.checksum));
        durable_store.length[slot] = (unsigned)j.length;
    }
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
}

static void historical_pending_progress(void)
{
    struct setup_progress j;
    struct setup_stamp stamp;
    enum setup_store slot;
    unsigned version;
    for (version = 6; version <= 7; ++version) {
        unsigned long scope = version == 7 ? (unsigned long)CMP_HIDI : 0;
        unsigned limit = version == 6 ? offsetof(struct setup_progress, calibration) :
                                        offsetof(struct setup_progress, calibration_waiting);
        arrange();
        req.selected = CMP_HIDI;
        apply.calibration_scope = (unsigned)scope;
        display();
        CHECK(start().code == EXIT_RESTART && durable_store.length[STORE_PLAN]);
        for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
            unsigned char *bytes = storage(&durable_store, slot);
            memcpy(&j, bytes, sizeof(j));
            durable_store.length[slot] = historical_progress(bytes, &j, version, limit);
        }
        lose_power();
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence);
        CHECK(work.progress[work.active].reservation.scope == scope);
        ports.restart.request(&fake);
        CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
        CHECK(work.inventory.generation == 1 &&
              work.progress[work.active].calibration.scope == scope);
    }
}

static void calibration_progress(void)
{
    struct setup_stamp stamp;
    struct setup_calibration next;
    struct setup_progress *j;
    static unsigned cut_at;

    for (cut_at = 1; cut_at <= 3; ++cut_at) {
        arrange();
        req.selected = CMP_HIDI;
        apply.calibration_scope = CMP_HIDI;
        display();
        CHECK(start().code == EXIT_RESTART);
        CHECK(!work.progress[work.active].calibration.stage &&
              work.progress[work.active].reservation.scope == CMP_HIDI);
        ports.restart.request(&fake);
        CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
        j = &work.progress[work.active];
        CHECK(j->calibration.stage == 1 && j->calibration.generation == 1 &&
              j->calibration.scope == CMP_HIDI && !j->reservation.stage);
        stamp.sequence = j->sequence;
        stamp.checksum = j->checksum;
        CHECK(setup_calibration_installed(&work));
        --work.headers[1 - work.published].generation;
        CHECK(!setup_calibration_installed(&work));
        ++work.headers[1 - work.published].generation;
        work.inventory.removal_marker = 1;
        CHECK(!setup_calibration_installed(&work));
        work.inventory.removal_marker = 0;
        work.facts.control_set++;
        CHECK(!setup_calibration_installed(&work));
        work.facts.control_set--;
        next = j->calibration;
        next.stage = 2;
        cut_calibration = cut_at;
        if (!setjmp(power)) {
            setup_calibration_checkpoint(&apply, &work, &stamp, &next, 0);
            CHECK(0);
        }
        cut_calibration = 0;
        lose_power();
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE);
        j = &work.progress[work.active];
        CHECK(j->calibration.stage == (cut_at < 3 ? 1UL : 2UL));
        CHECK(work.inventory.generation == 1 && !stamp.sequence);
    }

    next = j->calibration;
    CHECK(next.stage == 2 && !setup_calibration_permitted(&work, fake.boot));
    next.stage = 3;
    next.permit = ++next.last_attempt;
    stamp.sequence = j->sequence;
    stamp.checksum = j->checksum;
    CHECK(!setup_calibration_checkpoint(&apply, &work, &stamp, &next, 0));
    CHECK(setup_calibration_checkpoint(&apply, &work, &stamp, &next, fake.boot + 2));
    CHECK(setup_calibration_permitted(&work, fake.boot + 2));
    CHECK(!setup_calibration_permitted(&work, fake.boot));
    CHECK(!setup_calibration_permitted(&work, fake.boot + 3));
    CHECK(!setup_calibration_permitted(&work, 0));
    ++work.progress[1 - work.active].boot;
    CHECK(!setup_calibration_permitted(&work, fake.boot + 2));
    --work.progress[1 - work.active].boot;
    work.progress[1 - work.active].calibration.permit = 0;
    CHECK(!setup_calibration_permitted(&work, fake.boot + 2));
    work.progress[1 - work.active].calibration.permit = next.permit;
    work.progress[work.active].calibration.generation = 2;
    CHECK(!setup_calibration_installed(&work) && !setup_calibration_permitted(&work, fake.boot + 2));
}

static void write_finish_fixture(struct setup_progress *j, unsigned version, unsigned length)
{
    enum setup_store slot;
    j->version = version;
    j->length = length;
    for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
        ++j->sequence;
        j->checksum = fixture_crc(j, length);
        memcpy(storage(&durable_store, slot), j, length);
        durable_store.length[slot] = length;
    }
    lose_power();
}

static void queued_finish_progress(void)
{
    struct setup_progress j;
    struct setup_stamp stamp;
    struct setup_result r;
    static unsigned i;
    unsigned writes;

    CHECK(finish_install());
    j = work.progress[work.active];
    j.calibration.generation = 1;
    j.calibration.scope = CMP_HIDI;
    j.calibration.stage = 1;
    {
        enum setup_store slot;
        for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
            ++j.sequence;
            durable_store.length[slot] = historical_progress(storage(&durable_store, slot), &j,
                7, offsetof(struct setup_progress, calibration_waiting));
        }
        lose_power();
    }
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE &&
          work.progress[work.active].calibration.generation == 1 &&
          !work.progress[work.active].calibration_waiting[0].stage);

    /* A full list refuses a new reservation before a journal or target write. */
    for (i = 0; i < SETUP_CALIBRATION_LIMIT - 1; ++i) {
        j.calibration_waiting[i] = j.calibration;
        j.calibration_waiting[i].generation = i + 2;
        j.calibration_waiting[i].scope = CMP_SERIAL;
    }
    write_finish_fixture(&j, SETUP_PROGRESS_FORMAT, sizeof(j));
    req.operation = SETUP_UPGRADE;
    req.selected |= CMP_HIDI;
    apply.calibration_scope = CMP_HIDI;
    display();
    writes = private_writes;
    r = start();
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_CALIBRATION_CAPACITY && writes == private_writes);

    /* Promote a queued obligation through cuts before and after the first
     * flushed checkpoint. The outstanding producer never disappears. */
    arrange();
    req.selected = CMP_HIDI;
    apply.calibration_scope = CMP_HIDI;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    j = work.progress[work.active];
    j.calibration_waiting[0] = j.calibration;
    j.calibration_waiting[0].stage = 1;
    j.calibration_waiting[0].generation = 2;
    /* Keep the real install generation and place the older completed
     * obligation before the current one for the promotion fixture. */
    {
        struct setup_header h;
        enum setup_store slot;
        struct setup_generation *g = &work.candidate;
        for (slot = STORE_HEADER0; slot <= STORE_HEADER1; ++slot) {
            memcpy(&h, storage(&durable_store, slot), sizeof(h));
            memcpy(g, storage(&durable_store, STORE_GENERATION0 + h.bank), sizeof(*g));
            g->generation = 2;
            g->components |= CMP_SERIAL;
            g->checksum = fixture_crc(g, offsetof(struct setup_generation, entries) +
                                      g->count * sizeof(g->entries[0]));
            h.generation = 2;
            h.digest = g->checksum;
            h.checksum = fixture_crc(&h, sizeof(h));
            memcpy(storage(&durable_store, STORE_GENERATION0 + h.bank), g, sizeof(*g));
            memcpy(storage(&durable_store, slot), &h, sizeof(h));
        }
    }
    j.calibration_waiting[0].scope = CMP_SERIAL;
    write_finish_fixture(&j, SETUP_PROGRESS_FORMAT, sizeof(j));
    CHECK(setup_calibration_read(&apply, &work));
    CHECK(!setup_calibration_first_use(&work));
#ifdef REAL_FINISH_FIXTURE
    {
        int calibration_finish_fixture(const struct setup_apply_port *,
            struct setup_workspace *, int);
        struct setup_progress single = j;
        memset(single.calibration_waiting, 0, sizeof(single.calibration_waiting));
        write_finish_fixture(&single, SETUP_PROGRESS_FORMAT, sizeof(single));
        CHECK(setup_calibration_read(&apply, &work));
        CHECK(calibration_finish_fixture(&apply, &work, 0));
        write_finish_fixture(&single, SETUP_PROGRESS_FORMAT, sizeof(single));
        CHECK(setup_calibration_read(&apply, &work));
        CHECK(calibration_finish_fixture(&apply, &work, 2));
        write_finish_fixture(&j, SETUP_PROGRESS_FORMAT, sizeof(j));
        CHECK(setup_calibration_read(&apply, &work));
        CHECK(calibration_finish_fixture(&apply, &work, 1));
        write_finish_fixture(&j, SETUP_PROGRESS_FORMAT, sizeof(j));
        CHECK(setup_calibration_read(&apply, &work));
    }
#endif
    stamp.sequence = work.progress[work.active].sequence;
    stamp.checksum = work.progress[work.active].checksum;
    j.calibration.stage = 5;
    j.calibration.outcome = 1;
    j.calibration.ordinary_first_use = 1;
    CHECK(setup_calibration_checkpoint(&apply, &work, &stamp, &j.calibration, 0));
    for (i = 2; i <= 3; ++i) {
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE);
        CHECK(setup_calibration_installed(&work));
        stamp.sequence = work.progress[work.active].sequence;
        stamp.checksum = work.progress[work.active].checksum;
        cut_calibration = i;
        if (!setjmp(power)) {
            setup_calibration_advance(&apply, &work, &stamp);
            CHECK(0);
        }
        cut_calibration = 0;
        lose_power();
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE);
        CHECK(work.progress[work.active].calibration.generation == (i == 2 ? 1UL : 2UL));
        CHECK((i == 2 ? work.progress[work.active].calibration_waiting[0].scope :
               work.progress[work.active].calibration.scope) == CMP_SERIAL);
    }
    CHECK(!setup_calibration_first_use(&work));
    stamp.sequence = work.progress[work.active].sequence;
    stamp.checksum = work.progress[work.active].checksum;
    j.calibration = work.progress[work.active].calibration;
    sys.family = SETUP_NT_X86;
    sys.os = OS_OTHER;
    sys.os_major = 5;
    fake.boot = 0;
    j.calibration.stage = 5;
    j.calibration.outcome = 1;
    j.calibration.ordinary_first_use = 1;
    CHECK(setup_calibration_checkpoint(&apply, &work, &stamp, &j.calibration, 0));
    CHECK(setup_calibration_first_use(&work));
}

static void refuse_progress(void)
{
    struct setup_stamp stamp;
    struct setup_result r;
    unsigned writes = fake.writes, records = private_writes, flushes = fake.flushes;

    lose_power();
    r = setup_inspect(&apply, &work, &stamp);
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_RECORD && !stamp.sequence);
    r = start();
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_RECORD);
    r = setup_continue(&apply, &work, &resume);
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_RECORD);
    CHECK(fake.writes == writes && private_writes == records && fake.flushes == flushes);
}

static void progress_version(void)
{
    unsigned active, both;

    for (active = 0; active <= 1; ++active) {
        for (both = 0; both <= 1; ++both) {
            CHECK(finish_install() && !durable_store.length[STORE_PLAN]);
            req.operation = active ? SETUP_UNINSTALL : SETUP_UPGRADE;
            req.selected = active ? 0 : req.selected;
            display();
            if (active)
                CHECK(start().code == EXIT_RESTART && durable_store.length[STORE_PLAN]);
            store_v3_progress(STORE_PROGRESS0);
            if (both)
                store_v3_progress(STORE_PROGRESS1);
            refuse_progress();
        }
    }
}

static void cut_arrange(void)
{
    cut_progress_phase = 6;
    cut_progress_flushes = 2;
    arrange();
    CHECK(!cut_progress_phase && !cut_progress_flushes);
}

static void tear_progress_prefix(enum setup_store slot)
{
    durable_store.length[slot] = sizeof(unsigned long) - 1;
    memset(storage(&durable_store, slot), 0, durable_store.length[slot]);
}

static void record_tears(void)
{
    struct setup_stamp stamp;
    enum setup_store k;
    unsigned damage;
    unsigned long version = 3;

    arrange();
    display();
    check_intent_pair = 1;
    CHECK(start().code == EXIT_RESTART && !check_intent_pair);

    arrange();
    display();
    tear_record = STORE_PLAN + 1;
    CHECK(start().code == EXIT_FAILED && !state(&trigger_item));
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);

    for (k = STORE_GENERATION0; k <= STORE_HEADER1; ++k) {
        if (k == STORE_GENERATION1)
            continue;
        arrange();
        display();
        CHECK(start().code == EXIT_RESTART);
        ports.restart.request(&fake);
        tear_record = k + 1;
        CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && !tear_record);
        if (k == STORE_GENERATION0)
            CHECK(!durable_store.length[STORE_HEADER0] && !durable_store.length[STORE_HEADER1]);
        if (k == STORE_HEADER1)
            CHECK(!durable_store.length[STORE_HEADER0]);
        CHECK(fake.backup_durable.presence == STATE_PRESENT);
    }

    for (damage = 0; damage < 6; ++damage) {
        unsigned char *slot = storage(&durable_store, STORE_PROGRESS0);

        arrange();
        display();
        CHECK(start().code == EXIT_RESTART);
        switch (damage) {
        case 0:
            durable_store.length[STORE_PROGRESS0] /= 2;
            break;
        case 1:
            tear_progress_prefix(STORE_PROGRESS0);
            break;
        case 2:
            durable_store.length[STORE_PROGRESS0] = sizeof(version) - 1;
            break;
        case 3:
            /* Current length with a damaged version and stale checksum. */
            memcpy(slot, &version, sizeof(version));
            break;
        case 4:
            /* Foreign length and version with a damaged checksum. */
            store_v3_progress(STORE_PROGRESS0);
            slot[offsetof(struct setup_progress, checksum)] ^= 1;
            break;
        case 5:
            store_v3_progress(STORE_PROGRESS0);
            --durable_store.length[STORE_PROGRESS0];
            break;
        }
        lose_power();
        ports.restart.request(&fake);
        if (damage < 3)
            CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
        else
            CHECK(next_run(SETUP_INTERACTIVE).reason == REASON_RECORD);
    }
}

static void last_known_good(void)
{
    struct setup_result r;
    unsigned writes;
    arrange();
    display();
    CHECK(start().restart);
    fake.next_control_set = fake.control_set + 1;
    fake.lkg_object = stock_port;
    fake.lkg_value = number(2);
    ports.restart.request(&fake);
    CHECK(fake.boot_stock && state(&stock_port) == 2);
    writes = fake.writes;
    r = next_run(SETUP_INTERACTIVE);
    /* The selected set holds a stock Start on neither recorded side. */
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_EVIDENCE && !r.restart &&
          state(&stock_port) == 2);
    CHECK(fake.writes == writes && !durable_store.length[STORE_HEADER0]);

    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    fake.next_control_set = fake.control_set + 1;
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    if (work.inventory.control_set != fake.control_set) {
        CHECK(0);
        return;
    }

    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    fake.next_control_set = fake.control_set + 1;
    ports.restart.request(&fake);
    sys.boot = fake.boot;
    sys.control_set = fake.control_set;
    sys.previous_control_set = fake.previous_control_set;
    /* With no open journal, a switch to another set cannot qualify the
     * committed generation, so Setup keeps it and changes nothing. */
    writes = fake.writes;
    display();
    r = start();
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_RECORD && !r.restart &&
          fake.writes == writes &&
          (durable_store.length[STORE_HEADER0] || durable_store.length[STORE_HEADER1]));
}

static void retirement_gate(void)
{
    struct setup_object rdc = { OBJ_SERVICE, "RDCPS2", "" };
    struct setup_result r;
    CHECK(finish_install());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    reject_stale = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && state(&stock_port) == 1);
    reject_stale = 0;
    reject_qualification = 1;
    resume.cancel = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && state(&rdc) == 4);
    reject_qualification = 0;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_DONE && state(&stock_port) == 1 && !state(&rdc));
}

static enum setup_status prepared_legacy_boot(void *ctx)
{
    (void)ctx;
    return PORT_OK;
}

static void deferred_retirement_run(int legacy)
{
    struct setup_object queue = displaced;
    struct setup_snapshot queued, current;
    struct setup_result r;
    unsigned i;
    CHECK(finish_install());
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, displaced.name))
            live[i].flags |= ENTRY_LOADED;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    sys.deferred_files = 1;
    display();
    /* A legacy port prepares a token that APPLY can replace. */
    ports.restart.prepare_boot = legacy ? prepared_legacy_boot : NULL;
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).restart);
    if (legacy) {
        /* A replaced token alone leaves the queue and the image as they were. */
        queue.kind = OBJ_DEFERRED;
        CHECK(ports.files.read_deferred(&fake, &queue, &queued) == PORT_OK &&
              queued.presence == STATE_PRESENT);
        ++fake.boot;
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING && r.restart &&
              state(&displaced) == 1 && state(&stock_port) == 1);
        CHECK(ports.files.read_deferred(&fake, &queue, &current) == PORT_OK &&
              !memcmp(&current, &queued, sizeof(current)));
    }
    /* The boot consumes the entry and leaves the image unchanged. */
    fake.fail_boot_entry = 1;
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.restart && state(&stock_port) == 1 && state(&displaced) == 1);
    if (r.restart) {
        ports.restart.request(&fake);
        CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(&displaced) == 0x12);
    }
}

static void deferred_retirement_retry(void)
{
    deferred_retirement_run(0);
}

static void legacy_deferred_retirement(void)
{
    deferred_retirement_run(1);
}

static void deferred_queue_failure(void)
{
    struct setup_object queue = { OBJ_DEFERRED, "ForeignFixture", "" };
    struct setup_snapshot foreign = number(78);
    struct setup_result r;
    unsigned i;

    CHECK(finish_install());
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, displaced.name))
            live[i].flags |= ENTRY_LOADED;
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    sys.deferred_files = 1;
    ports.files.write_deferred(&fake, &queue, &foreign);
    ports.files.flush_deferred(&fake, &queue);
    display();
    CHECK(start().code == EXIT_RESTART);
    resume.cancel = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(reverse_restart(r) && state(&queue) == 78);
    fake.fail_boot_entry = 2;
    ports.restart.request(&fake);
    resume.cancel = 0;
    queue.kind = OBJ_FILE;
    r = next_run(SETUP_INTERACTIVE);
    if (r.restart) {
        ports.restart.request(&fake);
        r = next_run(SETUP_INTERACTIVE);
    }
    CHECK(r.code == EXIT_FAILED && !r.restart && state(&queue) == 78 &&
          state(&displaced) == 1 && installed());
}

static void fake_platform_edges(void)
{
    struct setup_object rdc = { OBJ_SERVICE, "RDCPS2", "" };
    struct setup_object queue = { OBJ_DEFERRED, "ForeignFixture", "" };
    struct setup_object other = { OBJ_DEFERRED, "SecondFixture", "" };
    struct setup_object value = { OBJ_VALUE, "Services", "LazyFixture" };
    struct setup_object sibling = { OBJ_VALUE, "Services", "HiveFixture" };
    struct setup_snapshot one = number(1), two = number(2);
    arrange();
    ports.services.configure(&fake, &rdc, &one);
    ports.services.flush_hive(&fake, &rdc);
    ports.restart.request(&fake);
    CHECK(ports.restart.verify(&fake, VERIFY_STOCK_INPUT, CMP_PS2, NULL, 0, 1) == PORT_OK);
    CHECK(ports.restart.verify(&fake, VERIFY_RDC_INPUT, CMP_PS2, NULL, 0, 1) == PORT_CONFLICT);

    ports.registry.write(&fake, &value, &one);
    lose_power();
    CHECK(!state(&value));
    fake.lazy_registry = 1;
    ports.registry.write(&fake, &value, &one);
    lose_power();
    CHECK(state(&value) == 1);
    fake.lazy_registry = 0;
    fake.hive_flush = 1;
    ports.registry.write(&fake, &sibling, &two);
    ports.registry.flush(&fake, &value);
    lose_power();
    CHECK(state(&sibling) == 2);

    CHECK(ports.files.write_deferred(&fake, &queue, &one) == PORT_OK);
    CHECK(ports.files.write_deferred(&fake, &other, &two) == PORT_OK);
    CHECK(ports.files.write_deferred(&fake, &queue, &absent) == PORT_CONFLICT);
    CHECK(ports.files.flush_deferred(&fake, &other) == PORT_OK);
    lose_power();
    CHECK(state(&queue) == 1 && state(&other) == 2);
    fake.deferred_per_boot = 1;
    fake.fail_boot_entry = 1;
    ports.restart.request(&fake);
    CHECK(!state(&queue) && state(&other) == 2);
    ports.restart.request(&fake);
    queue.kind = other.kind = OBJ_FILE;
    CHECK(!state(&queue) && state(&other) == 2);
}

static unsigned checked_file_calls;

static enum setup_status checked_file_write(void *ctx, const struct setup_object *o,
                                            const struct setup_snapshot *wanted,
                                            const struct setup_snapshot *before)
{
    struct setup_snapshot live;
    if (ports.files.inspect(ctx, o, &live) != PORT_OK ||
        live.presence != before->presence ||
        (live.presence == STATE_PRESENT &&
         (live.type != before->type || live.length != before->length ||
          memcmp(live.bytes, before->bytes, live.length))))
        return PORT_CONFLICT;
    if (!strcmp(o->name, displaced.name)) {
        struct setup_progress journal;
        enum setup_store slot;
        ++checked_file_calls;
        if (wanted->presence == STATE_PRESENT && wanted->bytes[0] != 0x12)
            for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
                CHECK(durable_store.length[slot] == sizeof(journal));
                memcpy(&journal, storage(&durable_store, slot), sizeof(journal));
                CHECK(journal.inflight != 0);
            }
    }
    return ports.files.replace(ctx, o, wanted);
}

static void interrupted_file_replace(void)
{
    unsigned fault;
    for (fault = 1; fault <= 2; ++fault) {
        arrange();
        display();
        fake.fat_fault = fault;
        checked_file_calls = 0;
        ports.files.replace_checked = checked_file_write;
        cut_on_fat = 1;
        if (!setjmp(power)) {
            start();
            CHECK(0);
            return;
        }
        lose_power();
        ports.restart.request(&fake);
        CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
        CHECK(state(&displaced) == 0x12 && !state(&trigger_item));
        CHECK(checked_file_calls != 0);
        ports.files.replace_checked = NULL;
    }
}

#ifdef REAL_FILE_FIXTURE
int model_route_attach(struct setup_ports *, struct setup_apply_port *,
                       const struct setup_object *, int);
int model_route_install(const struct setup_object *, unsigned char, struct setup_snapshot *);
int model_route_source(const struct setup_object *, unsigned char, struct setup_snapshot *);
void model_route_cut(unsigned);
void model_route_window(unsigned *, unsigned *);
void model_route_mark(void);
int model_route_power(int);
int model_route_state(const struct setup_object *, struct setup_snapshot *);
unsigned model_route_litter(void);

static int same_image(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    return a->presence == b->presence && a->type == b->type && a->length == b->length &&
           a->length <= SETUP_DATA && !memcmp(a->bytes, b->bytes, a->length);
}

/* The displaced driver image goes through the real file port and the
 * private stores on the modeled volume. Cut at every modeled effect from
 * the step's first image save through its last write, both as observed
 * and as at the last volume flush. Recover through APPLY to a closed
 * journal and require either exact image with nothing left behind. */
static void real_file_route(void)
{
    unsigned ntfs, n, run, i, first = 0, last = 0;
    for (ntfs = 0; ntfs < 2; ++ntfs) {
        for (n = 0; !n || first + (n - 1) / 2 <= last + 8; ++n) {
            struct setup_snapshot original, wanted, now;
            struct setup_stamp stamp;
            unsigned at = n ? first + (n - 1) / 2 : 0;
            arrange();
            if (!model_route_attach(&ports, &apply, &displaced, (int)ntfs) ||
                !model_route_install(&displaced, 0x12, &original) ||
                !model_route_source(&displaced, 22, &wanted)) {
                CHECK(0);
                return;
            }
            for (i = 0; i < sys.entry_count; ++i)
                if (live[i].object.kind == OBJ_FILE && !strcmp(live[i].object.name, displaced.name))
                    live[i].live = original;
            for (i = 0; i < sys.source_count; ++i)
                if (!strcmp(source[i].object.name, displaced.name))
                    source[i].live = wanted;
            display();
            model_route_cut(at);
            start();
            if (!n) {
                model_route_window(&first, &last);
                CHECK(first && first < last);
                if (!first || first >= last)
                    return;
            }
            lose_power();
            CHECK(model_route_power(n && (n & 1)));
            for (run = 0; run < 8; ++run) {
                if (setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence)
                    break;
                ports.restart.request(&fake);
                next_run(SETUP_INTERACTIVE);
            }
            CHECK(run < 8);
            CHECK(model_route_state(&displaced, &now) &&
                  (same_image(&now, &original) || same_image(&now, &wanted)));
            CHECK(n || same_image(&now, &wanted));
            CHECK(!model_route_litter());
            if (failures)
                return;
        }
    }
}

/* The planner's view of the displaced image is the modeled volume's. */
static void route_live(struct setup_snapshot *now)
{
    unsigned i;
    CHECK(model_route_state(&displaced, now));
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == OBJ_FILE && !strcmp(live[i].object.name, displaced.name)) {
            live[i].live = *now;
            if (now->presence == STATE_ABSENT)
                live[i].flags = 0;
        }
}

/* The deletion of an image Setup placed first, by an uninstall and by the
 * undo of the install, with the same cuts: a reload of the journal always
 * ends without the file, with the exact image before that. */
static void real_file_deletion(int undo)
{
    unsigned ntfs, n, run, i, first = 0, last = 0;
    fixture = undo ? "real file undo" : "real file uninstall";
    for (ntfs = 0; ntfs < 2; ++ntfs) {
        for (n = 0; !n || first + (n - 1) / 2 <= last + 8; ++n) {
            struct setup_snapshot wanted, now;
            struct setup_stamp stamp;
            unsigned at = n ? first + (n - 1) / 2 : 0;
            arrange();
            if (!model_route_attach(&ports, &apply, &displaced, (int)ntfs) ||
                !model_route_source(&displaced, 22, &wanted)) {
                CHECK(0);
                return;
            }
            for (i = 0; i < sys.source_count; ++i)
                if (!strcmp(source[i].object.name, displaced.name))
                    source[i].live = wanted;
            route_live(&now);
            CHECK(now.presence == STATE_ABSENT);
            display();
            CHECK(start().code == EXIT_RESTART);
            CHECK(model_route_state(&displaced, &now) && same_image(&now, &wanted));
            if (undo) {
                resume.cancel = 1;
                resume.recovery_consent = CMP_PS2;
            } else {
                ports.restart.request(&fake);
                CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
                route_live(&now);
                req.operation = SETUP_UNINSTALL;
                req.selected = 0;
                req.purge = 1;
                display();
                CHECK(start().code == EXIT_RESTART);
            }
            ports.restart.request(&fake);
            model_route_mark();
            model_route_cut(at);
            next_run(SETUP_INTERACTIVE);
            for (run = 0; !n && run < 4 && fake.boot && model_route_state(&displaced, &now) &&
                          now.presence == STATE_PRESENT; ++run) {
                ports.restart.request(&fake);
                next_run(SETUP_INTERACTIVE);
            }
            if (!n) {
                model_route_window(&first, &last);
                CHECK(first && first <= last);
                if (!first || first > last)
                    return;
            }
            lose_power();
            CHECK(model_route_power(n && (n & 1)));
            CHECK(model_route_state(&displaced, &now) &&
                  (now.presence == STATE_ABSENT || same_image(&now, &wanted)));
            for (run = 0; run < 8; ++run) {
                if (setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence)
                    break;
                ports.restart.request(&fake);
                next_run(SETUP_INTERACTIVE);
            }
            resume.cancel = 0;
            CHECK(run < 8);
            CHECK(model_route_state(&displaced, &now) && now.presence == STATE_ABSENT);
            CHECK(!model_route_litter());
            if (failures)
                return;
        }
        printf("%s: effects %u to %u cut\n", fixture, first, last);
    }
}
#endif

static void first_progress_tear(void)
{
    struct setup_stamp stamp;
    unsigned identity;
    unsigned long version = SETUP_PROGRESS_FORMAT;
    for (identity = 0; identity <= 1; ++identity) {
        arrange();
        if (!identity)
            sys.identity = 0;
        display();
        durable_store.length[STORE_PROGRESS1] = sizeof(struct setup_progress) / 2;
        memcpy(storage(&durable_store, STORE_PROGRESS1), &version, sizeof(version));
        lose_power();
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
        CHECK(start().code == EXIT_RESTART);
    }
}

static void record_validation(void)
{
    struct setup_header h;
    struct setup_progress progress;
    struct setup_stamp stamp;
    struct setup_generation *g = &work.candidate;
    unsigned i;
    CHECK(finish_install());
    for (i = STORE_HEADER0; i <= STORE_HEADER1; ++i) {
        memcpy(&h, storage(&durable_store, i), sizeof(h));
        h.digest ^= 1;
        h.checksum = fixture_crc(&h, sizeof(h));
        memcpy(storage(&durable_store, i), &h, sizeof(h));
    }
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);

    arrange();
    display();
    CHECK(start().restart);
    for (i = STORE_PROGRESS0; i <= STORE_PROGRESS1; ++i) {
        memcpy(&progress, storage(&durable_store, i), sizeof(progress));
        progress.phase = 6; /* REVERSE, with an impossible queued inverse. */
        progress.cursor = progress.inflight = progress.boundary = 0;
        progress.queued_inverse = 1;
        progress.checksum = fixture_crc(&progress, sizeof(progress));
        memcpy(storage(&durable_store, i), &progress, sizeof(progress));
    }
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);

    CHECK(finish_install());
    memcpy(&h, storage(&durable_store, STORE_HEADER0), sizeof(h));
    memcpy(g, storage(&durable_store, STORE_GENERATION0 + h.bank), sizeof(*g));
    if (g->count) {
        memset(g->entries[0].object.name, 'X', sizeof(g->entries[0].object.name));
        g->checksum = fixture_crc(g, offsetof(struct setup_generation, entries) +
                                  g->count * sizeof(g->entries[0]));
        memcpy(storage(&durable_store, STORE_GENERATION0 + h.bank), g, sizeof(*g));
        for (i = STORE_HEADER0; i <= STORE_HEADER1; ++i) {
            memcpy(&h, storage(&durable_store, i), sizeof(h));
            h.digest = g->checksum;
            h.checksum = fixture_crc(&h, sizeof(h));
            memcpy(storage(&durable_store, i), &h, sizeof(h));
        }
        lose_power();
        CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
    } else
        CHECK(0);

    arrange();
    display();
    CHECK(start().restart);
    for (i = STORE_PROGRESS0; i <= STORE_PROGRESS1; ++i) {
        memcpy(&progress, storage(&durable_store, i), sizeof(progress));
        memset(progress.trigger.value, 'X', sizeof(progress.trigger.value));
        progress.checksum = fixture_crc(&progress, sizeof(progress));
        memcpy(storage(&durable_store, i), &progress, sizeof(progress));
    }
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);

    arrange();
    display();
    bad_trigger = 1;
    CHECK(start().code == EXIT_FAILED && !state(&trigger_item));

    arrange();
    display();
    plan.capacity = plan.count - 1;
    CHECK(start().reason == REASON_EVIDENCE && !private_writes);
    plan.capacity = SETUP_LIMIT;
    plan.steps = NULL;
    CHECK(start().reason == REASON_EVIDENCE && !private_writes);
    plan.steps = steps;
    steps[0].shipped_default.length = SETUP_DATA + 1;
    CHECK(start().reason == REASON_EVIDENCE && !private_writes);
}

static void inventory_membership(void)
{
    struct setup_object value = { OBJ_VALUE, "Services\\Kbdclass\\Parameters", "ConnectMultiplePorts" };
    struct setup_snapshot enabled = number(1);
    unsigned i, pass;
    unsigned members[] = { CMP_PS2, CMP_PS2 | CMP_HIDI, CMP_HIDI, 0 };
    CHECK(finish_install());
    ports.registry.write(&fake, &value, &enabled);
    ports.registry.flush(&fake, &value);
    req.operation = SETUP_UPGRADE;
    for (pass = 0; pass < sizeof(members) / sizeof(members[0]); ++pass) {
        display();
        memset(&steps[0], 0, sizeof(steps[0]));
        plan.count = 1;
        steps[0].id = 1;
        steps[0].component = CMP_PS2;
        steps[0].action = STEP_INVENTORY;
        steps[0].object = value;
        steps[0].expected = steps[0].inverse = steps[0].intended = enabled;
        steps[0].first_original = enabled;
        steps[0].shipped_default = absent;
        steps[0].owners_after = members[pass];
        decision.plan_digest = setup_plan_digest(&plan);
        CHECK(start().code == EXIT_DONE && installed());
        for (i = 0; i < work.inventory.count; ++i)
            if (!strcmp(work.inventory.entries[i].object.value, value.value))
                break;
        CHECK(members[pass] ? (i < work.inventory.count &&
              work.inventory.entries[i].owners == members[pass]) : i == work.inventory.count);
        CHECK(state(&value) == 1);
    }
}

static void torn_publication(void)
{
    /* I2, I3. A torn first selector leaves an uncommitted transaction.
     * A torn upgrade selector leaves its previous generation selectable. */
    arrange();
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    tear_header = 1;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    tear_header = 0;
    lose_power();
    CHECK(reverse_restart(next_run(SETUP_INTERACTIVE)));
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && state(&displaced) == 0x12);
    CHECK(finish_install());
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    display();
    tear_header = 1;
    CHECK(start().code == EXIT_FAILED);
    tear_header = 0;
    lose_power();
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED && state(&displaced) == 1);
    CHECK(installed() && work.inventory.generation == 1);
}

static struct fake_system initial_targets, completed_targets;
static unsigned long completed_digest;

static const struct setup_snapshot *durable_image(const struct fake_system *f,
                                                   const struct setup_object *o)
{
    unsigned i;
    for (i = 0; i < f->count; ++i)
        if (f->slots[i].object.kind == o->kind && !strcmp(f->slots[i].object.name, o->name) &&
            !strcmp(f->slots[i].object.value, o->value))
            return &f->slots[i].durable;
    return &absent;
}

static int durable_snapshots_equal(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    return a->presence == b->presence && (a->presence == STATE_ABSENT ||
           (a->type == b->type && a->length == b->length && !memcmp(a->bytes, b->bytes, a->length)));
}

static int durable_equals(const struct fake_system *a, const struct fake_system *b)
{
    unsigned i;
    for (i = 0; i < a->count; ++i)
        if (!durable_snapshots_equal(&a->slots[i].durable, durable_image(b, &a->slots[i].object)))
            return 0;
    return 1;
}

static int complete_state(const struct fake_system *expected, unsigned long digest)
{
    struct setup_stamp stamp;
    unsigned i;
    if (setup_inspect(&apply, &work, &stamp).code != EXIT_DONE || stamp.sequence ||
        work.inventory.checksum != digest ||
        !durable_equals(&fake, expected) || !durable_equals(expected, &fake))
        return 0;
    for (i = 0; i < work.inventory.count; ++i)
        if (!durable_snapshots_equal(&work.inventory.entries[i].installed,
            durable_image(&fake, &work.inventory.entries[i].object)))
            return 0;
    return 1;
}

static int bootable(void)
{
    struct setup_object rdc = { OBJ_SERVICE, "RDCPS2", "" };
    const struct setup_snapshot *stock = durable_image(&fake, &stock_port);
    const struct setup_snapshot *driver = durable_image(&fake, &rdc);
    return (stock->presence == STATE_PRESENT && stock->bytes[0] < 4) ||
           (driver->presence == STATE_PRESENT && driver->bytes[0] < 4 &&
            durable_image(&fake, &displaced)->presence == STATE_PRESENT);
}

static struct setup_result finish_restarts(struct setup_result r)
{
    unsigned i;
    for (i = 0; i < 3 && r.restart; ++i) {
        CHECK(bootable());
        ports.restart.request(&fake);
        r = next_run(SETUP_INTERACTIVE);
    }
    CHECK(!r.restart);
    return r;
}

static void split_deferred_boot(void)
{
    const struct setup_step *step;
    struct setup_object other = { OBJ_FILE, "RDCHID\\README.TXT", "" };
    unsigned i;
    CHECK(finish_install());
    sys.deferred_files = 1;
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, displaced.name) || !strcmp(live[i].object.name, other.name))
            live[i].flags |= ENTRY_LOADED;
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    source[5].live.bytes[0] = 23;
    display();
    step = find(OBJ_FILE, other.name, "", 0);
    CHECK(step && step->action == STEP_DEFER_FILE);
    if (!step)
        return;
    CHECK(start().restart && fake.deferred_flushes >= 2);
    {
        struct setup_result pending = continue_after_token_deletion(&other);
        CHECK(pending.code == EXIT_PENDING && pending.restart &&
              state(&displaced) == 1 && state(&other) != 23);
    }
    fake.deferred_per_boot = 1;
    ports.restart.request(&fake);
    CHECK((state(&displaced) == 22) != (state(&other) == 23));
    {
        struct setup_result pending = next_run(SETUP_INTERACTIVE);
        CHECK(pending.code == EXIT_PENDING && pending.restart);
    }
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE &&
          state(&displaced) == 22 && state(&other) == 23);
}

static void staged_and_preexisting(void)
{
    struct setup_object svc = { OBJ_SERVICE, "RDCPS2", "" };
    unsigned i;
    arrange();
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == displaced.kind && !strcmp(live[i].object.name, displaced.name))
            live[i].flags |= ENTRY_LOADED;
    sys.deferred_files = 1;
    display();
    CHECK(start().restart && !plan.selected && !state(&svc));
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING && installed() &&
          !work.inventory.components && state(&displaced) == 1);
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    display();
    CHECK(start().code == EXIT_DONE && state(&displaced) == 0x12 && !state(&svc));

    arrange();
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == displaced.kind && !strcmp(live[i].object.name, displaced.name))
            live[i].live = source[0].live;
    ports.files.replace(&fake, &displaced, &source[0].live);
    ports.files.flush_file(&fake, &displaced);
    ports.files.flush_namespace(&fake, &displaced);
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(&displaced) == 1 && !state(&svc));
}

static void legacy_staged_deferred(void)
{
    struct setup_result r;
    unsigned i;
    /* A staged install with a loaded file has a boot-only boundary before
     * any hand-back. Applied files there do not show the loaded drivers. */
    arrange();
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == displaced.kind && !strcmp(live[i].object.name, displaced.name))
            live[i].flags |= ENTRY_LOADED;
    sys.deferred_files = 1;
    display();
    ports.restart.prepare_boot = prepared_legacy_boot;
    CHECK(start().restart && !plan.selected);
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING && !installed());
    ports.restart.prepare_boot = NULL;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING && installed() &&
          !work.inventory.components && state(&displaced) == 1);
}

static void purge_retired(void)
{
    struct setup_object calibration = { OBJ_VALUE, "Services\\RDCPS2\\Parameters", "CalibrationFixture" };
    struct setup_object saved = { OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2",
                                  "CalibrationFixture" };
    struct setup_snapshot value = number(9);
    struct setup_entry *e;
    CHECK(finish_install());
    e = entry(calibration.kind, calibration.name, calibration.value, value);
    e->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
    e->owners = CMP_PS2;
    e->original = absent;
    ports.registry.write(&fake, &calibration, &value);
    ports.registry.flush(&fake, &calibration);
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed() && state(&saved) == 9);
    req.purge = 1;
    display();
    CHECK(start().code == EXIT_DONE && !state(&saved));
}

static void retain_calibration_pair(void)
{
    static const struct setup_object source_pair[] = {
        { OBJ_VALUE, "Services\\RDCPS2\\Parameters\\Calibration\\FIXTURE", "TouchCalData" },
        { OBJ_VALUE, "Services\\RDCPS2\\Parameters\\Calibration\\FIXTURE", "TouchCalBackup" }
    };
    static const struct setup_object retained_pair[] = {
        { OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2\\Calibration\\FIXTURE", "TouchCalData" },
        { OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2\\Calibration\\FIXTURE", "TouchCalBackup" }
    };
    struct setup_result r;
    struct setup_entry *e;
    struct setup_snapshot value;
    unsigned i, writes;

    CHECK(finish_install());
    for (i = 0; i < 2; ++i) {
        value = number(i + 9);
        e = entry(source_pair[i].kind, source_pair[i].name, source_pair[i].value, value);
        e->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
        e->owners = CMP_PS2;
        e->original = absent;
        ports.registry.write(&fake, &source_pair[i], &value);
        ports.registry.flush(&fake, &source_pair[i]);
    }
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    writes = fake.writes;
    denied = 1;
    r = start();
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_CONCURRENT && fake.writes == writes);
    denied = 0;
    calibration_flush_seen = 0;
    cut_after_calibration_flush = &retained_pair[1];
    if (!setjmp(power)) {
        finish_restarts(start());
        CHECK(0);
    }
    CHECK(!cut_after_calibration_flush);
    cut_after_calibration_flush = NULL;
    calibration_flush_seen = 0;
    lose_power();
    CHECK(state(&source_pair[0]) == 9 && state(&source_pair[1]) == 10 &&
          state(&retained_pair[0]) == 9 && state(&retained_pair[1]) == 10);
    r = finish_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && !state(&source_pair[0]) && !state(&source_pair[1]) &&
          state(&retained_pair[0]) == 9 && state(&retained_pair[1]) == 10);
    CHECK(installed());
    req.operation = SETUP_INSTALL;
    req.selected = CMP_PS2;
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE &&
          state(&source_pair[0]) == 9 && state(&source_pair[1]) == 10 &&
          !state(&retained_pair[0]) && !state(&retained_pair[1]));
}

static void interruptions(void)
{
    static unsigned n, limit;
    struct setup_result r;
    /* I2, I3, I4. Cut at both edges of each port call. Reload only durable
     * storage and confirm either planned continuation or exact reversal. */
    arrange();
    display();
    initial_targets = fake;
    events = 0;
    r = start();
    CHECK(r.code == EXIT_RESTART);
    limit = events;
    CHECK(limit > 20);
    CHECK(finish_restarts(r).code == EXIT_DONE);
    completed_targets = fake;
    completed_digest = work.inventory.checksum;
    for (n = 1; n <= limit + 1; ++n) {
        arrange();
        display();
        events = 0;
        cut = n;
        if (!setjmp(power))
            start();
        if (n == limit + 1)
            tear_progress_prefix(STORE_PROGRESS0);
        lose_power();
        CHECK(bootable());
        CHECK(ports.restart.request(&fake) == PORT_OK);
        r = finish_restarts(next_run(SETUP_INTERACTIVE));
        CHECK(r.code == EXIT_DONE || r.code == EXIT_FAILED);
        CHECK(complete_state(&initial_targets, 0) ||
              complete_state(&completed_targets, completed_digest));
        ++start_events;
    }
    printf("%u first-install power cuts\n", start_events);
}

static struct fake_system saved_fake;
static struct private_store saved_store;

static struct setup_result stage(unsigned phase)
{
    if (phase == 0 || phase == 5 || phase == 6)
        return start();
    return next_run(SETUP_INTERACTIVE);
}

static void later_cuts(unsigned phase, unsigned *count)
{
    static unsigned n, limit;
    struct setup_result r;
    unsigned long initial_digest;
    /* I2-I4. The same edge sweep covers upgrade publication, removal
     * retirement and interrupted rollback with a reverse boot boundary. */
    unsigned i;
    if (phase < 2 || phase >= 5) {
        if (!finish_install()) {
            CHECK(0);
            return;
        }
        initial_targets = fake;
        initial_digest = work.inventory.checksum;
        if (phase == 0 || phase == 6) {
            if (phase == 6) {
                sys.deferred_files = 1;
                for (i = 0; i < sys.entry_count; ++i)
                    if (!strcmp(live[i].object.name, displaced.name))
                        live[i].flags |= ENTRY_LOADED;
            }
            req.operation = SETUP_UPGRADE;
            source[0].live.bytes[0] = 22;
            display();
        } else {
            req.operation = SETUP_UNINSTALL;
            req.selected = 0;
            req.purge = 1;
            display();
            if (phase == 1) {
                if (start().code != EXIT_RESTART) {
                    CHECK(0);
                    return;
                }
                ports.restart.request(&fake);
            }
        }
    } else {
        arrange();
        initial_targets = fake;
        initial_digest = 0;
        display();
        if (start().code != EXIT_RESTART) {
            CHECK(0);
            return;
        }
        ports.restart.request(&fake);
        fake.input_ok = phase == 3;
        if (phase == 4) {
            if (!reverse_restart(next_run(SETUP_INTERACTIVE))) {
                CHECK(0);
                return;
            }
            fake.input_ok = 1;
            ports.restart.request(&fake);
        }
    }
    saved_fake = fake;
    saved_store = durable_store;
    events = 0;
    r = stage(phase);
    CHECK(r.code == (phase >= 5 ? EXIT_RESTART :
                     phase == 2 ? EXIT_FAILED :
                     phase == 4 ? EXIT_FAILED : EXIT_DONE));
    limit = events;
    CHECK(limit > 20);
    r = finish_restarts(r);
    CHECK(r.code == (phase == 2 || phase == 4 ? EXIT_FAILED : EXIT_DONE));
    completed_targets = fake;
    completed_digest = work.inventory.checksum;
    if (phase == 1)
        fixture = "retirement_cuts";
    for (n = 1; n <= limit + 1; ++n) {
        fake = saved_fake;
        volatile_store = durable_store = saved_store;
        locked = 0;
        events = 0;
        cut = n;
        if (!setjmp(power))
            stage(phase);
        lose_power();
        CHECK(bootable());
        CHECK(ports.restart.request(&fake) == PORT_OK);
        r = finish_restarts(next_run(SETUP_INTERACTIVE));
        CHECK(r.code == EXIT_DONE || r.code == EXIT_FAILED);
        if (phase == 1)
            CHECK(state(&stock_port) == 1 && fake.boot_stock);
        CHECK(complete_state(&completed_targets, completed_digest) ||
              (phase != 1 && complete_state(&initial_targets, initial_digest)));
        ++*count;
    }
    fixture = "later_cuts";
}

static const struct setup_object bootstrap_key = {
    OBJ_KEY, "Software\\RDC\\WinHid", ""
};

static const struct setup_object bootstrap_parent = {
    OBJ_KEY, "Software\\RDC", ""
};
static const struct setup_object bootstrap_identity = {
    OBJ_VALUE, "Software\\RDC\\WinHid", "InstallationIdentity"
};

static void arrange_key_path(int preexisting)
{
    const struct setup_step *step;
    struct setup_snapshot prior = number(91);
    arrange();
    display();
    step = find(OBJ_VALUE, ps2_params, "Ps2", 0);
    if (!step)
        return;
    declare_fixture_keys(step, preexisting);
    fake.key_paths = 1;
    if (preexisting) {
        ports.registry.write(&fake, &shallow_key, &prior);
        ports.registry.flush(&fake, &shallow_key);
    }
    display();
}

static void key_path_inverse(void)
{
    struct setup_object foreign_value = { OBJ_VALUE, "Services\\RDCPS2\\Parameters", "Foreign" };
    struct setup_object foreign_child = { OBJ_KEY, "Services\\RDCPS2\\Parameters\\Foreign", "" };
    struct setup_snapshot foreign = number(91), other_tag;
    struct setup_result r;
    unsigned variant;
    static const char *const cases[] = {
        "key_path_inverse", "key_path_preexisting", "key_path_foreign_value",
        "key_path_subkey", "key_path_replaced", "key_path_other_creation"
    };
    for (variant = 0; variant < sizeof(cases) / sizeof(cases[0]); ++variant) {
        fixture = cases[variant];
        arrange_key_path(variant == 1);
        CHECK(start().code == EXIT_RESTART && state(&deep_key) == 47);
        if (variant == 2)
            ports.registry.write(&fake, &foreign_value, &foreign);
        if (variant == 3)
            ports.registry.write(&fake, &foreign_child, &foreign);
        if (variant == 4)
            ports.registry.write(&fake, &deep_key, &foreign);
        if (variant == 5) {
            unsigned i;
            CHECK(ports.registry.read(&fake, &shallow_key, &other_tag) == PORT_OK);
            for (i = 0; i < fake.count; ++i)
                if (fake.slots[i].object.kind == OBJ_KEY &&
                    !strcmp(fake.slots[i].object.name, deep_key.name)) {
                    fake.slots[i].live = other_tag;
                    break;
                }
            CHECK(i < fake.count);
        }
        ports.registry.flush(&fake, &foreign_value);
        ports.registry.flush(&fake, &foreign_child);
        ports.registry.flush(&fake, &deep_key);
        ports.restart.request(&fake);
        fake.input_ok = 0;
        r = next_run(SETUP_INTERACTIVE);
        if (r.restart) {
            ports.restart.request(&fake);
            r = next_run(SETUP_INTERACTIVE);
        }
        CHECK(r.code == EXIT_FAILED && !r.restart && state(&displaced) == 0x12);
        if (!variant)
            CHECK(!state(&shallow_key) && !state(&deep_key));
        else if (variant == 1)
            CHECK(state(&shallow_key) == 91 && !state(&deep_key));
        else if (variant == 2)
            CHECK(state(&foreign_value) == 91 && state(&deep_key) == 47 && r.unresolved);
        else if (variant == 3)
            CHECK(state(&foreign_child) == 91 && state(&deep_key) == 47 && r.unresolved);
        else if (variant == 4)
            CHECK(state(&deep_key) == 91 && r.unresolved);
        else
            CHECK(state(&deep_key) == 47 && r.unresolved);
    }
}

static void identity_key_path(void)
{
    arrange_key_path(0);
    sys.identity = 0;
    display();
    CHECK(start().code == EXIT_RESTART && state(&bootstrap_key));
}

static void key_path_commit(void)
{
    unsigned i, count = 0;
    arrange_key_path(0);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
    for (i = 0; i < work.inventory.count; ++i) {
        const struct setup_entry *e = &work.inventory.entries[i];
        if (e->object.kind == OBJ_KEY) {
            ++count;
            CHECK(e->original.presence == STATE_ABSENT && e->owners == CMP_PS2 &&
                  e->installed.type == SETUP_KEY_CREATION && (e->flags & ENTRY_EFFECT));
        }
    }
    CHECK(count == 2);
}

static void install_key_paths(void)
{
    arrange_key_path(0);
    sys.identity = 0;
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE);
    CHECK(state(&bootstrap_parent) && state(&bootstrap_key) && state(&bootstrap_identity));
}

static void display_key_uninstall(int purge)
{
    CHECK(installed());
    sys.identity = sys.record_identity = work.inventory.identity;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = purge;
    display();
    sys.identity = 0;
}

static void key_path_uninstall(int purge, int replaced)
{
    const struct setup_object saved = {
        OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2", "DebugLevel"
    };
    struct setup_snapshot image;
    struct setup_result r;
    unsigned i, residual = 0;
    install_key_paths();
    if (replaced) {
        struct setup_snapshot foreign = number(91);
        ports.registry.write(&fake, &deep_key, &foreign);
        ports.registry.flush(&fake, &deep_key);
    }
    display_key_uninstall(purge);
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE);
    if (purge) {
        if (replaced)
            CHECK(state(&deep_key) == 91 && state(&shallow_key) && (r.unresolved & CMP_PS2));
        else
            CHECK(!state(&deep_key) && !state(&shallow_key));
        CHECK(!state(&bootstrap_identity));
        CHECK(!state(&bootstrap_key));
        CHECK(!state(&bootstrap_parent));
    } else {
        CHECK(ports.registry.read(&fake, &saved, &image) == PORT_OK &&
              image.presence == STATE_PRESENT);
        for (i = 0; i < r.target_count; ++i) {
            const struct setup_target_result *t = &r.targets[i];
            if (t->step_id && t->status == PORT_CONFLICT &&
                !strcmp(work.saved.steps[t->step_id - 1].object.name, bootstrap_key.name))
                residual = 1;
        }
        CHECK(state(&bootstrap_key) && residual && (r.unresolved & CMP_COMMON));
        display_key_uninstall(1);
        CHECK(finish_restarts(start()).code == EXIT_DONE);
        CHECK(!state(&saved) && !state(&bootstrap_identity) &&
              !state(&bootstrap_key) && !state(&bootstrap_parent));
    }
}

static void check_key_image(const struct setup_effect *e)
{
    struct setup_snapshot actual;
    CHECK(ports.registry.read(&fake, &e->object, &actual) == PORT_OK &&
          actual.presence == STATE_PRESENT && actual.type == SETUP_KEY_CREATION &&
          actual.length == e->intended.length &&
          !memcmp(actual.bytes, e->intended.bytes, actual.length));
}

static unsigned key_cut_first, key_cut_last;

static void observe_key_creation(enum fake_call call, const struct setup_object *o)
{
    if (o->kind == OBJ_KEY && (call == FAKE_WRITE || call == FAKE_FLUSH)) {
        if (!key_cut_first)
            key_cut_first = events + 1;
        key_cut_last = events + 1;
    }
    observe(call, o);
}

static void key_purge_cuts(void)
{
    static unsigned n, first, last;
    struct setup_stamp stamp;
    install_key_paths();
    display_key_uninstall(1);
    CHECK(start().restart);
    ports.restart.request(&fake);
    saved_fake = fake;
    saved_store = durable_store;
    key_cut_first = key_cut_last = 0;
    events = 0;
    fake.observe = observe_key_creation;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
    first = key_cut_first;
    last = key_cut_last;
    CHECK(first && last > first);
    for (n = first; first && n <= last + 1; ++n) {
        fake = saved_fake;
        volatile_store = durable_store = saved_store;
        events = 0;
        cut = n;
        if (!setjmp(power)) {
            next_run(SETUP_INTERACTIVE);
            CHECK(0);
        }
        lose_power();
        CHECK(finish_restarts(next_run(SETUP_INTERACTIVE)).code == EXIT_DONE);
        CHECK(!state(&bootstrap_identity) && !state(&bootstrap_key) &&
              !state(&bootstrap_parent) && !state(&shallow_key) && !state(&deep_key));
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
    }
    printf("%u key purge power cuts\n", first ? last - first + 2 : 0);
}

/* Exercise the recovery contract after a verified handback has made
 * continuation mandatory, independently of the key creation operation. */
static void forward_only_cut(void)
{
    enum setup_store slot;
    for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
        struct setup_progress j;
        unsigned char *bytes = storage(&durable_store, slot);
        if (durable_store.length[slot] != sizeof(j))
            continue;
        memcpy(&j, bytes, sizeof(j));
        if (j.checksum != fixture_crc(bytes, sizeof(j)))
            continue;
        j.forward_only = 1;
        memcpy(bytes, &j, sizeof(j));
        j.checksum = fixture_crc(bytes, sizeof(j));
        memcpy(bytes, &j, sizeof(j));
    }
    volatile_store = durable_store;
}

static void key_creation_cuts(int cancel)
{
    unsigned i, first, last;
    arrange_key_path(0);
    sys.identity = 0;
    display();
    key_cut_first = key_cut_last = 0;
    fake.observe = observe_key_creation;
    CHECK(start().code == EXIT_RESTART);
    first = key_cut_first;
    last = key_cut_last;
    CHECK(first && last > first);
    if (!first)
        return;
    for (i = first; i <= last; ++i) {
        struct setup_result r;
        arrange_key_path(0);
        sys.identity = 0;
        display();
        cut = i;
        if (!setjmp(power)) {
            start();
            CHECK(0);
            continue;
        }
        lose_power();
        if (!cancel)
            forward_only_cut();
        ports.restart.request(&fake);
        resume.cancel = cancel;
        r = next_run(SETUP_INTERACTIVE);
        if (r.restart) {
            ports.restart.request(&fake);
            r = next_run(SETUP_INTERACTIVE);
        }
        if (cancel) {
            CHECK(!r.restart && !state(&deep_key) && !state(&shallow_key) &&
                  !state(&bootstrap_key) && state(&displaced) == 0x12);
        } else {
            unsigned j, k, count = 0;
            struct setup_object value = { OBJ_VALUE, "Services\\RDCPS2\\Parameters", "Ps2" };
            CHECK(r.code == EXIT_DONE && !r.restart && state(&bootstrap_identity));
            {
                struct setup_snapshot actual;
                CHECK(ports.registry.read(&fake, &value, &actual) == PORT_OK &&
                      actual.presence == STATE_PRESENT);
            }
            for (j = 0; j <= work.saved.plan.count; ++j) {
                const struct setup_step *step = j == work.saved.plan.count ?
                    &work.saved.bootstrap : &work.saved.steps[j];
                for (k = 0; k < step->related_count; ++k)
                    if (step->related[k].object.kind == OBJ_KEY) {
                        check_key_image(&step->related[k]);
                        ++count;
                    }
            }
            CHECK(count == 4);
        }
    }
    printf("%u key creation reboot cuts (cancel %d)\n", last - first + 1, cancel);
}

#define FIXTURE_PROVIDER_BIT 0x00010000U

static enum setup_provider_status fixture_provider_validate(
    const struct setup_provider_manifest *m, const struct setup_provider_row *r,
    const struct setup_system *s, const struct setup_plan *a)
{
    if (a->request.operation == SETUP_UNINSTALL)
        return PROVIDER_OK;
    return s->nt_i2c_candidate.manifest == m->identity &&
           s->nt_i2c_candidate.image == 41 && s->nt_i2c_candidate.transport == r->pairing ?
           PROVIDER_OK : PROVIDER_PREREQUISITE;
}

static enum setup_provider_status fixture_provider_start(
    const struct setup_provider_manifest *m, const struct setup_provider_row *r,
    const struct setup_system *s, const struct setup_plan *a)
{
    if (swap_source_after_start)
        source[0].live.bytes[0] = 82;
    return fixture_provider_validate(m, r, s, a);
}

static enum setup_provider_status fixture_provider_guard(
    const struct setup_provider_manifest *m, const struct setup_provider_row *r,
    const struct setup_system *s, const struct setup_step *step, int inverse)
{
    (void)m;
    (void)r;
    (void)step;
    (void)inverse;
    return s->platform_clear ? PROVIDER_OK : PROVIDER_OWNER;
}

static enum setup_provider_status fixture_provider_child(
    const struct setup_provider_manifest *m, const struct setup_provider_row *r,
    const struct setup_system *s, const struct setup_step *step, unsigned child, int inverse)
{
    if (inverse)
        child_inverse |= 1U << child;
    else {
        child_forward |= 1U << child;
        if (denied_child == child + 1)
            return child_denial;
    }
    return fixture_provider_guard(m, r, s, step, inverse);
}

static enum setup_provider_status fixture_provider_verify(
    const struct setup_provider_manifest *m, const struct setup_provider_row *r,
    const struct setup_system *s, const struct setup_plan *a,
    const struct setup_step *boundary, int inverse)
{
    (void)r;
    (void)boundary;
    ++provider_verify_calls;
    if (verify_owner)
        return PROVIDER_OWNER;
    if (inverse || a->request.operation == SETUP_UNINSTALL)
        return PROVIDER_OK;
    return s->nt_i2c_live.manifest == m->identity && s->nt_i2c_live.image == 41 ?
           PROVIDER_OK : PROVIDER_PREREQUISITE;
}

static const struct setup_provider_checks fixture_provider_checks = {
    fixture_provider_validate, fixture_provider_start, fixture_provider_guard,
    fixture_provider_child, fixture_provider_verify
};
static const struct setup_provider_component fixture_provider_components[] = {
    { "BUS", FIXTURE_PROVIDER_BIT }, { "OTHER-OS", FIXTURE_PROVIDER_BIT << 2 }
};
static const struct setup_provider_object fixture_provider_objects[] = {
    { "BUS-IMAGE", FIXTURE_PROVIDER_BIT, 7,
      { { OBJ_FILE, "System32\\Drivers\\FIXBUS.SYS", "" },
        { STATE_PRESENT, SETUP_BACKUP, 1, { 41 } }, 1, PROVIDER_CONTROL_SET, "FIXBUS.SYS" },
      0, 0, 0, { { { OBJ_VALUE, "", "" }, { STATE_ABSENT, 0, 0, { 0 } },
                    0, PROVIDER_INSTANCE, 0 } }, 0, 0, 0, 0, 0, 0, 0 }
};
static const struct setup_provider_row fixture_provider_rows[] = {
    { "NT351", SETUP_NT34, ARCH_X86, 3, 51, 1057, PROVIDER_SCM, FIXTURE_PROVIDER_BIT, 1, 1,
      PROVIDER_IOCTL, 1, fixture_provider_objects, 1 },
    { "WDM-X86", SETUP_NT_X86, ARCH_X86, 5, 1, 2600, PROVIDER_WDM, FIXTURE_PROVIDER_BIT, 1, 1,
      PROVIDER_CHILD_QUERY, 1, fixture_provider_objects, 1 }
};
static const struct setup_provider_manifest fixture_provider_manifest = {
    SETUP_PROVIDER_SCHEMA, SETUP_PROVIDER_RULE_VERSION, "Fixture", 13, 12,
    fixture_provider_components, sizeof(fixture_provider_components) / sizeof(fixture_provider_components[0]),
    fixture_provider_rows, sizeof(fixture_provider_rows) / sizeof(fixture_provider_rows[0]),
    &fixture_provider_checks
};

static enum setup_status idle_peer_record(void *ctx, const struct setup_system *facts,
                                          char *owner)
{
    (void)ctx;
    (void)facts;
    owner[0] = 0;
    return PORT_OK;
}

static const char *fixture_source_paths[SETUP_LIMIT];
static struct setup_provider_wdm_evidence fixture_wdm[2];

static void provider_arrange(int wdm)
{
    const struct setup_provider_row *row = &fixture_provider_rows[wdm];
    arrange();
    req.selected = FIXTURE_PROVIDER_BIT;
    sys.provider = &fixture_provider_manifest;
    apply.peer_record = idle_peer_record;
    sys.provider_predicates = 1;
    req.family = sys.family = row->family;
    sys.os_major = row->major;
    sys.os_minor = row->minor;
    sys.os_build = row->build;
    sys.stock_ports = sys.stock_guard = sys.class_safe = sys.i2c_bus_ready = 0;
    sys.shell = SHELL_UNKNOWN;
    fixture_source_paths[0] = "FIXBUS.SYS";
    sys.provider_source_paths = fixture_source_paths;
    memset(fixture_wdm, 0, sizeof(fixture_wdm));
    sys.provider_wdm = fixture_wdm;
    source[0].object = fixture_provider_objects[0].primary.object;
    source[0].live = fixture_provider_objects[0].primary.desired;
    sys.source_count = 1;
}

static void provider_owner_bits(void)
{
    struct setup_result r;
    unsigned writes;
    provider_arrange(0);
    writes = fake.writes;
    req.selected = CMP_PS2;
    display();
    r = start();
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_REQUEST);
    CHECK(fake.writes == writes && !private_writes);
    provider_arrange(0);
    req.selected |= FIXTURE_PROVIDER_BIT << 1;
    display();
    CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_REQUEST);
    provider_arrange(0);
    req.selected |= FIXTURE_PROVIDER_BIT << 2;
    display();
    CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_REQUEST);
    provider_arrange(0);
    req.previous = CMP_COMMON;
    display();
    CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_REQUEST);
    provider_arrange(0);
    entry(OBJ_SERVICE, "OTHER", "", absent)->owners = CMP_PS2;
    display();
    CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_REQUEST);
    arrange();
    req.selected = FIXTURE_PROVIDER_BIT;
    display();
    CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_REQUEST);
}

static void provider_disabled_platnt(void)
{
    unsigned writes;
    provider_arrange(0);
    entry(OBJ_START, "platnt", "", number(4));
    sys.platnt_absent = 0;
    writes = fake.writes;
    display();
    CHECK(plan.result == EXIT_OWNER && plan.reason == REASON_OWNER);
    CHECK(fake.writes == writes && !private_writes);
}

static void provider_pairing_evidence(int wdm, int candidate, int live_transport)
{
    sys.nt_i2c_candidate.manifest = candidate ? sys.manifest : 0;
    sys.nt_i2c_candidate.image = candidate ? 41 : 0;
    sys.nt_i2c_candidate.transport = candidate ?
        fixture_provider_rows[candidate == 2 ? !wdm : wdm].pairing : PROVIDER_NO_TRANSPORT;
    sys.nt_i2c_live.manifest = live_transport < 0 ? 0 : sys.manifest;
    sys.nt_i2c_live.image = live_transport < 0 ? 0 : 41;
    sys.nt_i2c_live.transport = live_transport < 0 ? PROVIDER_NO_TRANSPORT :
        fixture_provider_rows[live_transport].pairing;
}

static void provider_reload_held_row(void)
{
    struct setup_provider_manifest replacement = fixture_provider_manifest;
    struct setup_stamp stamp;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    display();
    CHECK(start().code == EXIT_RESTART);
    sys.provider_predicates = 0;
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence);
    sys.provider_predicates = 1;
    ++replacement.identity;
    ++replacement.source;
    sys.provider = &replacement;
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence);
}

static void provider_requires_peer_port(void)
{
    struct setup_result r;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    display();
    apply.peer_record = NULL;
    r = start();
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_RECORD && !private_writes);
}

static void provider_pairing(void)
{
    struct setup_result r;
    unsigned writes, records;
    int wdm;
    for (wdm = 0; wdm < 2; ++wdm) {
        provider_arrange(wdm);
        provider_pairing_evidence(wdm, 0, -1);
        writes = fake.writes;
        display();
        CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_EVIDENCE);
        CHECK(start().reason == REASON_EVIDENCE && !private_writes && fake.writes == writes);
        provider_pairing_evidence(wdm, 2, -1);
        display();
        CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_EVIDENCE);
        CHECK(start().reason == REASON_EVIDENCE && !private_writes && fake.writes == writes);
        provider_pairing_evidence(wdm, 1, -1);
        display();
        CHECK(plan.result == EXIT_DONE && plan.count && plan.restart);
        swap_provider_on_lock = 1;
        CHECK(start().reason == REASON_EVIDENCE && !private_writes && fake.writes == writes);
        swap_provider_on_lock = 0;
        provider_pairing_evidence(wdm, 1, -1);
        writes = fake.writes;
        r = start();
        CHECK(r.code == EXIT_RESTART && fake.writes > writes);
        ports.restart.request(&fake);
        writes = fake.writes;
        records = private_writes;
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_REFUSED && r.reason == REASON_EVIDENCE);
        CHECK(fake.writes == writes && private_writes == records);
        provider_pairing_evidence(wdm, 1, !wdm);
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_REFUSED && r.reason == REASON_EVIDENCE);
        CHECK(fake.writes == writes && private_writes == records);
        {
            struct setup_stamp stamp;
            CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence);
        }
        provider_pairing_evidence(wdm, 1, wdm);
        CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
        CHECK(installed());
        sys.recorded_provider = work.inventory.provider;
        {
            struct setup_provider_manifest other = fixture_provider_manifest;
            struct setup_stamp stamp;
            other.id = "OTHER";
            sys.provider = &other;
            CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
            sys.provider = &fixture_provider_manifest;
            strcpy(sys.recorded_provider.owner, "OTHER");
            display();
            CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_REQUEST);
            CHECK(installed());
            sys.recorded_provider = work.inventory.provider;
        }
        provider_pairing_evidence(wdm, 0, -1);
        req.operation = SETUP_UNINSTALL;
        req.selected = 0;
        req.previous = FIXTURE_PROVIDER_BIT;
        sys.source_ok = 0;
        sys.source = sys.manifest = 0;
        sys.sources = 0;
        sys.source_count = 0;
        display();
        CHECK(plan.result == EXIT_DONE && plan.count);
        CHECK(start().code == EXIT_RESTART);
        ports.restart.request(&fake);
        CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
        CHECK(state(&fixture_provider_objects[0].primary.object) == 0);
        CHECK(state(&stock_port) == 1 && state(&trigger_item) == 0);
    }
}

static void provider_closed_rules(void)
{
    struct setup_provider_manifest m = fixture_provider_manifest;
    struct setup_provider_row rows[2];
    struct setup_provider_object row = fixture_provider_objects[0];
    provider_arrange(0);
    provider_pairing_evidence(0, 1, -1);
    sys.provider = &m;
    m.rule_version = 3;
    display();
    CHECK(plan.reason == REASON_REQUEST);
    m.rule_version = SETUP_PROVIDER_RULE_VERSION;
    m.id = "NINECHARS";
    display();
    CHECK(plan.reason == REASON_REQUEST);
    m.id = fixture_provider_manifest.id;
    rows[0] = rows[1] = fixture_provider_rows[0];
    rows[1].id = "OVERLAP";
    m.rows = rows;
    display();
    CHECK(plan.reason == REASON_FAMILY);
    m.row_count = 1;
    rows[0].qualified = 0;
    display();
    CHECK(plan.reason == REASON_UNQUALIFIED);
    rows[0].qualified = 1;
    rows[0].objects = &row;
    row.primary.object.kind = OBJ_SERVICE;
    row.primary.verified_source = 0;
    row.primary.source_path = 0;
    strcpy(row.primary.object.name, "I8042PRT");
    display();
    CHECK(plan.reason == REASON_REQUEST);
}

static void provider_forbidden_effects(void)
{
    static const struct setup_object forbidden[] = {
        { OBJ_START, "I8042PRT", "" },
        { OBJ_VALUE, "SYSTEM\\ControlSet001\\Services\\FIXBUS\\Parameters", "Pointer Port" },
        { OBJ_VALUE, "SYSTEM\\ControlSet001\\Services\\FIXBUS\\Parameters", "ConnectMultiplePorts" },
        { OBJ_VALUE, "SYSTEM\\ControlSet001\\Services\\FIXBUS\\Parameters", "UpperFilters" },
        { OBJ_VALUE, "Software\\Microsoft\\Windows\\CurrentVersion\\Run", "RDCHMON" }
    };
    struct setup_provider_manifest manifest = fixture_provider_manifest;
    struct setup_provider_row row = fixture_provider_rows[0];
    struct setup_provider_object object = fixture_provider_objects[0];
    struct setup_provider_image related;
    struct setup_stamp stamp;
    struct setup_progress progress;
    enum setup_store slot;
    unsigned i, writes, records, used;
    unsigned char *saved_bytes;

    provider_arrange(0);
    provider_pairing_evidence(0, 1, -1);
    manifest.rows = &row;
    manifest.row_count = 1;
    row.objects = &object;
    sys.provider = &manifest;
    memset(&related, 0, sizeof(related));
    related.sharing = PROVIDER_INSTANCE;
    related.desired = number(1);
    writes = fake.writes;
    for (i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); ++i) {
        related.object = forbidden[i];
        object.related[0] = related;
        object.related_count = 1;
        display();
        CHECK(plan.reason == REASON_REQUEST && !plan.count);
        CHECK(start().reason == REASON_REQUEST && fake.writes == writes && !private_writes);
    }
    object.related_count = 0;
    display();
    CHECK(plan.reason == REASON_NONE && plan.count);
    steps[0].action = STEP_STOP_AGENT;
    decision.plan_digest = setup_plan_digest(&plan);
    CHECK(start().reason == REASON_REQUEST && fake.writes == writes && !private_writes);

    display();
    strcpy(steps[0].object.name, "System32\\Drivers\\RDCHMON.SYS");
    decision.plan_digest = setup_plan_digest(&plan);
    CHECK(start().reason == REASON_REQUEST && fake.writes == writes && !private_writes);

    display();
    CHECK(start().code == EXIT_RESTART);
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence);
    CHECK(setup_pending_verification(&work));
    saved_bytes = storage(&durable_store, STORE_PLAN);
    memcpy(&work.saved, saved_bytes, sizeof(work.saved));
    used = offsetof(struct setup_saved_plan, steps) +
           work.saved.plan.count * sizeof(work.saved.steps[0]);
    CHECK(work.saved.checksum == fixture_crc(&work.saved, used));
    strcpy(work.saved.steps[0].object.name, "System32\\Drivers\\RDCHMON.SYS");
    work.saved.checksum = fixture_crc(&work.saved, used);
    memcpy(saved_bytes, &work.saved, sizeof(work.saved));
    for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
        if (durable_store.length[slot] != sizeof(progress))
            continue;
        memcpy(&progress, storage(&durable_store, slot), sizeof(progress));
        progress.plan_checksum = work.saved.checksum;
        progress.checksum = fixture_crc(&progress, sizeof(progress));
        memcpy(storage(&durable_store, slot), &progress, sizeof(progress));
    }
    volatile_store = durable_store;
    writes = fake.writes;
    records = private_writes;
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD && !stamp.sequence);
    CHECK(next_run(SETUP_INTERACTIVE).reason == REASON_RECORD &&
          fake.writes == writes && private_writes == records);
}

static void provider_unattended_refusal(void)
{
    unsigned writes;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, -1);
    req.mode = SETUP_UNATTENDED;
    writes = fake.writes;
    sys.prompt_free = 0;
    display();
    CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_SOURCE);
    CHECK(start().code == EXIT_REFUSED && !private_writes && fake.writes == writes);
    sys.prompt_free = 1;
    sys.platform_clear = 0;
    display();
    CHECK(plan.result == EXIT_OWNER && plan.reason == REASON_OWNER);
    CHECK(start().code == EXIT_OWNER && !private_writes && fake.writes == writes);
}

static void provider_guard_refusal(void)
{
    struct setup_result r;
    unsigned writes;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, -1);
    display();
    writes = fake.writes;
    deny_provider_after_intent = 1;
    r = start();
    CHECK(r.code == EXIT_OWNER && r.reason == REASON_OWNER && fake.writes == writes);
    CHECK(state(&fixture_provider_objects[0].primary.object) == 0);
}


static struct setup_workspace peer_workspace;
static struct setup_system peer_facts;
static int probe_peer;

static enum setup_status read_peer_store(void *ctx, enum setup_store k, void *p, unsigned len)
{
    unsigned version = sizeof(((struct setup_progress *)0)->version);
    (void)ctx;
    if (!other_store.length[k])
        return PORT_NO_CHANGE;
    if (other_store.length[k] == len) {
        memcpy(p, storage(&other_store, k), len);
        return PORT_OK;
    }
    if ((k == STORE_PROGRESS0 || k == STORE_PROGRESS1) &&
        len >= version && other_store.length[k] >= version)
        memcpy(p, storage(&other_store, k), version);
    return PORT_CONFLICT;
}

static enum setup_status peer_status;
static unsigned peer_reads;

static enum setup_status peer_record(void *ctx, const struct setup_system *facts, char *peer)
{
    const char *owner = facts->provider ? facts->provider->id : "";
    (void)ctx;
    ++peer_reads;
    if (probe_peer) {
        struct setup_apply_port reader = apply;
        reader.read = read_peer_store;
        peer_status = setup_probe_record(&reader, &peer_workspace, &peer_facts,
                                         peer_facts.provider ? "FIXTURE" : "", 1);
    }
    if (peer_status == PORT_PENDING)
        strcpy(peer, probe_peer ? (peer_facts.provider ? "FIXTURE" : "WINHID") :
                     (*owner ? "WINHID" : "FIXTURE"));
    return peer_status;
}

static void provider_cross_record_pending(void)
{
    unsigned provider;
    for (provider = 0; provider < 3; ++provider) {
        struct setup_provider_manifest other = fixture_provider_manifest;
        struct setup_result r;
        struct setup_stamp stamp;
        unsigned writes;
        if (provider != 1) {
            provider_arrange(0);
            provider_pairing_evidence(0, 1, -1);
        } else
            arrange();
        display();
        CHECK(start().restart);
        CHECK(facts(&fake, &peer_facts) == PORT_OK);
        other_store = saved_store = durable_store;
        if (provider) {
            provider_arrange(0);
            provider_pairing_evidence(0, 1, -1);
            if (provider == 2) {
                other.id = "OTHER";
                sys.provider = &other;
            }
        } else
            arrange();
        display();
        writes = fake.writes;
        peer_reads = 0;
        probe_peer = 1;
        apply.peer_record = peer_record;
        locked = 1;
        CHECK(start().reason == REASON_CONCURRENT && !peer_reads);
        r = setup_inspect(&apply, &work, &stamp);
        CHECK(r.code == EXIT_DONE && r.reason == REASON_PENDING && !stamp.sequence);
        locked = 0;
        r = start();
        CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING);
        r = setup_continue(&apply, &work, &resume);
        CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING);
        CHECK(!strcmp(r.other_owner, provider == 1 ? "WINHID" : "FIXTURE"));
        CHECK(fake.writes == writes && !private_writes);
        CHECK(!memcmp(&other_store, &saved_store, sizeof(other_store)));
        apply.peer_record = 0;
        probe_peer = 0;
    }
}

static void provider_record_discovery(void)
{
    struct setup_object id = {
        OBJ_VALUE, "Software\\RDC\\Platform\\Setup\\FIXTURE", "InstallationIdentity"
    };
    struct setup_result r;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, -1);
    sys.identity = 0;
    display();
    r = start();
    CHECK(r.code == EXIT_RESTART && state(&id));
    CHECK(!state(&bootstrap_identity));
    {
        struct setup_apply_port reader = apply;
        struct setup_resume cancel;
        struct setup_stamp stamp;
        unsigned writes = fake.writes;
        reader.read = read_peer_store;
        memset(&other_store, 0, sizeof(other_store));
        CHECK(facts(&fake, &peer_facts) == PORT_OK);
        peer_facts.identity = 0;
        CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts, "FIXTURE", 0) == PORT_OK);
        CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts, "FIXTURE", 1) == PORT_FAILURE);
        other_store = durable_store;
        CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts, "FIXTURE", 1) == PORT_FAILURE);
        CHECK(facts(&fake, &peer_facts) == PORT_OK);
        CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts, "FIXTURE", 1) == PORT_PENDING);
        CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts, "OTHER", 1) == PORT_FAILURE);
        CHECK(fake.writes == writes);
        memset(&cancel, 0, sizeof(cancel));
        CHECK(setup_inspect(&apply, &work, &cancel.displayed).code == EXIT_PENDING);
        cancel.mode = SETUP_INTERACTIVE;
        cancel.operation = SETUP_INSTALL;
        cancel.accepted = cancel.cancel = 1;
        r = setup_continue(&apply, &work, &cancel);
        CHECK(!r.restart && !state(&id) && !state(&fixture_provider_objects[0].primary.object));
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
    }
}

static void provider_bootstrap_cut(void)
{
    struct setup_apply_port reader;
    struct setup_stamp stamp;
    struct setup_resume cancel;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, -1);
    sys.identity = 0;
    display();
    cut_progress_phase = 1; /* BOOTSTRAP */
    cut_progress_flushes = 2;
    if (!setjmp(power)) {
        start();
        CHECK(0);
        return;
    }
    lose_power();
    other_store = durable_store;
    reader = apply;
    reader.read = read_peer_store;
    CHECK(facts(&fake, &peer_facts) == PORT_OK && !peer_facts.identity);
    CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts, "FIXTURE", 1) == PORT_PENDING);
    CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts, "OTHER", 1) == PORT_FAILURE);
    memset(&cancel, 0, sizeof(cancel));
    CHECK(setup_inspect(&apply, &work, &cancel.displayed).code == EXIT_PENDING);
    cancel.operation = SETUP_INSTALL;
    cancel.mode = SETUP_INTERACTIVE;
    cancel.accepted = cancel.cancel = 1;
    CHECK(!setup_continue(&apply, &work, &cancel).restart);
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
}

static void provider_plan_only_bootstrap(void)
{
    struct setup_apply_port reader;
    struct setup_stamp stamp;
    struct setup_resume cancel;
    struct setup_result r;
    unsigned owner, writes, stale;
    for (owner = 0; owner < 2; ++owner) {
        if (owner) {
            provider_arrange(0);
            provider_pairing_evidence(0, 1, -1);
        } else
            arrange();
        sys.identity = 0;
        display();
        fail_intent_flush = 1;
        writes = fake.writes;
        CHECK(start().code == EXIT_FAILED && fake.writes == writes);
        CHECK(durable_store.length[STORE_PLAN] == sizeof(struct setup_saved_plan));
        CHECK(!durable_store.length[STORE_PROGRESS0] && !durable_store.length[STORE_PROGRESS1]);
        fail_intent_flush = 0;
        lose_power();
        other_store = durable_store;
        reader = apply;
        reader.read = read_peer_store;
        CHECK(facts(&fake, &peer_facts) == PORT_OK && !peer_facts.identity);
        CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts,
                                 owner ? "FIXTURE" : "", 1) == PORT_PENDING);
        CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts,
                                 "OTHER", 1) == PORT_FAILURE);
        memset(&cancel, 0, sizeof(cancel));
        CHECK(setup_inspect(&apply, &work, &cancel.displayed).code == EXIT_PENDING);
        cancel.operation = SETUP_INSTALL;
        cancel.mode = SETUP_INTERACTIVE;
        cancel.accepted = cancel.cancel = 1;
        r = setup_continue(&apply, &work, &cancel);
        CHECK(r.reason == REASON_RECOVERY && r.undone == 2 && !r.kept_components);
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
        CHECK(fake.writes == writes && !durable_store.length[STORE_PLAN]);
    }

    for (stale = 0; stale < 2; ++stale) {
        arrange();
        sys.identity = 0;
        display();
        fail_intent_flush = 1;
        writes = fake.writes;
        CHECK(start().code == EXIT_FAILED && fake.writes == writes);
        CHECK(durable_store.length[STORE_PLAN] == sizeof(struct setup_saved_plan) &&
              !durable_store.length[STORE_PROGRESS0] && !durable_store.length[STORE_PROGRESS1]);
        fail_intent_flush = 0;
        lose_power();
        reject_stale = stale;
        r = next_run(SETUP_INTERACTIVE);
        if (stale) {
            CHECK(r.code == EXIT_REFUSED && r.reason == REASON_STALE && r.recover_own);
            CHECK(fake.writes == writes && durable_store.length[STORE_PLAN]);
        } else {
            CHECK(r.code == EXIT_RESTART && state(&stock_port) == 4);
            CHECK(ports.restart.request(&fake) == PORT_OK);
            CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
        }
    }
}

static void provider_owner_escape(void)
{
    struct setup_stamp stamp;
    struct setup_result r;
    unsigned writes, records;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    sys.recorded_provider = work.inventory.provider;
    req.operation = SETUP_UNINSTALL;
    req.previous = FIXTURE_PROVIDER_BIT;
    req.selected = 0;
    strcpy(sys.dependency_owner, "WINHID");
    display();
    CHECK(plan.result == EXIT_OWNER && plan.reason == REASON_OWNER);
    CHECK(start().code == EXIT_OWNER && !strcmp(plan.other_owner, "WINHID"));
    sys.dependency_owner[0] = 0;
    display();
    CHECK(start().restart);
    strcpy(sys.dependency_owner, "WINHID");
    writes = fake.writes;
    records = private_writes;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && r.reason == REASON_OWNER && r.recover_own &&
          !strcmp(r.other_owner, "WINHID"));
    CHECK(fake.writes == writes && private_writes == records);
    resume.cancel = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(!r.restart && state(&fixture_provider_objects[0].primary.object));
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
    resume.cancel = 0;
    sys.dependency_owner[0] = 0;
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
}

static void provider_durable_cuts(void)
{
    struct setup_stamp stamp;
    unsigned long foreign = 77;
    enum setup_store slot;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, -1);
    display();
    CHECK(start().restart);
    slot = work.active ? STORE_PROGRESS0 : STORE_PROGRESS1;
    memcpy(storage(&durable_store, slot), &foreign, sizeof(foreign));
    durable_store.length[slot] = 2 * sizeof(foreign);
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
}


static void provider_zero_progress(void)
{
    struct setup_stamp stamp;
    unsigned long version = 0;
    enum setup_store slot;
    unsigned i;
    for (i = 0; i < 2; ++i) {
        provider_arrange(0);
        provider_pairing_evidence(0, 1, -1);
        display();
        CHECK(start().restart);
        slot = work.active ? STORE_PROGRESS0 : STORE_PROGRESS1;
        memcpy(storage(&durable_store, slot), &version, sizeof(version));
        if (i)
            durable_store.length[slot] = sizeof(version);
        lose_power();
        CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
    }
}

static void provider_path_aliases(void)
{
    char path[SETUP_NAME];
    struct setup_provider_manifest m = fixture_provider_manifest;
    struct setup_provider_row row = fixture_provider_rows[0];
    struct setup_provider_object object = fixture_provider_objects[0];
    const struct setup_provider_row *selected;

    CHECK(setup_provider_directory("C:\\WINNT", "ABCD1234", path));
    CHECK(!setup_provider_directory("C:\\WINNT", "ABCD12345", path));
    CHECK(!setup_provider_directory("C:\\WINNT", "wInHiD", path));
    CHECK(!setup_provider_directory("C:\\WINNT", "cOm1", path));
    provider_arrange(0);
    m.rows = &row;
    m.row_count = 1;
    row.objects = &object;
    sys.provider = &m;
    m.id = "WINHID";
    CHECK(setup_provider_row(&sys, &selected) == REASON_REQUEST);
    m.id = fixture_provider_manifest.id;
    object.primary.source_path = "PAYLOAD\\AUX.SYS";
    CHECK(setup_provider_row(&sys, &selected) == REASON_REQUEST);
    provider_arrange(1);
    sys.provider = &m;
    row = fixture_provider_rows[1];
    row.objects = &object;
    object.primary.object.kind = OBJ_DEVICE;
    strcpy(object.primary.object.name, "PCI\\BUS\\INSTANCE\\EXTRA");
    object.primary.source_path = 0;
    object.primary.verified_source = 0;
    object.hardware_ids = "PCI\\BUS";
    object.inf_section = "Install";
    object.inf = object.catalog = object.binary = 1;
    CHECK(setup_provider_row(&sys, &selected) == REASON_REQUEST);
}

static struct setup_generation sharing_peer;
static struct setup_provider_manifest route_manifest;
static struct setup_provider_row route_row;
static struct setup_provider_object route_objects[2];

static void provider_wdm_evidence(unsigned i)
{
    const struct setup_provider_object *o = &route_objects[i];
    struct setup_provider_wdm_evidence *e = &fixture_wdm[i];
    e->object = o->primary.object;
    e->hardware_ids = o->hardware_ids;
    e->inf_section = o->inf_section;
    e->inf = o->inf;
    e->catalog = o->catalog;
    e->binary = o->binary;
    e->controller = 1;
    sys.provider_wdm_count = i + 1;
}

static void provider_route_fixture(int wdm, enum setup_kind kind, const char *name)
{
    provider_arrange(wdm);
    provider_pairing_evidence(wdm, 1, wdm);
    route_manifest = fixture_provider_manifest;
    route_row = fixture_provider_rows[wdm];
    route_row.restart = 0;
    route_row.pairing = PROVIDER_NO_TRANSPORT;
    sys.nt_i2c_candidate.transport = PROVIDER_NO_TRANSPORT;
    route_row.objects = route_objects;
    route_manifest.rows = &route_row;
    route_manifest.row_count = 1;
    sys.provider = &route_manifest;
    route_objects[0] = fixture_provider_objects[0];
    route_objects[0].primary.object.kind = kind;
    strcpy(route_objects[0].primary.object.name, name);
    route_objects[0].primary.verified_source = 0;
    route_objects[0].primary.source_path = NULL;
    route_objects[0].primary.desired = number(41);
    route_objects[0].hardware_ids = "PCI\\VEN_1234&DEV_4321";
    route_objects[0].inf_section = "Bus";
    route_objects[0].inf = 21;
    route_objects[0].catalog = 22;
    route_objects[0].binary = 23;
    if (wdm && (kind == OBJ_PACKAGE || kind == OBJ_DEVICE))
        provider_wdm_evidence(0);
}

static void provider_uninstall_fixture(void)
{
    sys.recorded_provider = work.inventory.provider;
    req.operation = SETUP_UNINSTALL;
    req.previous = FIXTURE_PROVIDER_BIT;
    req.selected = 0;
    sys.source_ok = 0;
    sys.sources = NULL;
    sys.source_count = 0;
}

static void provider_scm_lifecycle(void)
{
    const struct setup_object *service;
    struct setup_entry *prior;
    struct setup_snapshot original;
    provider_route_fixture(0, OBJ_SERVICE, "FIXBUS");
    service = &route_objects[0].primary.object;
    display();
    CHECK(plan.count == 1 && plan.steps[0].object.kind == OBJ_SERVICE);
    CHECK(start().code == EXIT_DONE && fake.sc_live_calls && fake.sc_config_writes == 2 && state(service) == 41);
    CHECK(installed());
    provider_uninstall_fixture();
    fake.hold_delete = 1;
    display();
    CHECK(start().code == EXIT_PENDING && state(service) == 41);
    ports.restart.request(&fake);
    fake.hold_delete = 0;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && !state(service));

    provider_route_fixture(0, OBJ_SERVICE, "FIXBUS");
    original = number(17);
    prior = entry(OBJ_SERVICE, service->name, "", original);
    prior->flags = ENTRY_REPLACEABLE;
    ports.services.configure(&fake, service, &original);
    ports.services.flush_hive(&fake, service);
    display();
    CHECK(start().code == EXIT_DONE && state(service) == 41 && installed());
    sys.recorded_provider = work.inventory.provider;
    req.operation = SETUP_UPGRADE;
    route_objects[0].primary.desired = number(42);
    display();
    CHECK(start().code == EXIT_DONE && state(service) == 42 && installed());
    provider_uninstall_fixture();
    display();
    CHECK(start().code == EXIT_DONE && state(service) == 17);
}

static void provider_shared_package(void)
{
    const struct setup_object *package, *device;
    struct setup_entry *prior;
    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    sys.exact_routes |= (1U << OBJ_PACKAGE) | (1U << OBJ_DEVICE);
    package = &route_objects[0].primary.object;
    route_row.object_count = 2;
    route_objects[1] = route_objects[0];
    route_objects[1].rule = "BUS-DEVICE";
    device = &route_objects[1].primary.object;
    route_objects[1].primary.object.kind = OBJ_DEVICE;
    strcpy(route_objects[1].primary.object.name, "PCI\\VEN_1234&DEV_4321\\0");
    provider_wdm_evidence(1);
    prior = entry(device->kind, device->name, "", number(17));
    prior->flags = ENTRY_REPLACEABLE;
    ports.inf.bind(&fake, device, &prior->live);
    ports.inf.flush(&fake, device);
    display();
    CHECK(plan.count == 2 && plan.steps[1].inverse.bytes[0] == 17);
    CHECK(start().code == EXIT_DONE && state(package) == 41 && state(device) == 41 && fake.inf_writes == 3);
    if (work.inventory.generation) {
        CHECK(installed());
        provider_uninstall_fixture();
        display();
        CHECK(start().code == EXIT_DONE && !state(package) && state(device) == 17 &&
              fake.inf_writes == 5);
    }

    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    route_objects[0].primary.sharing = PROVIDER_SHARED;
    sys.exact_routes |= 1U << OBJ_PACKAGE;
    prior = entry(OBJ_PACKAGE, package->name, "", number(41));
    ports.inf.publish(&fake, package, &prior->live);
    ports.inf.flush(&fake, package);
    memset(&sharing_peer, 0, sizeof(sharing_peer));
    sharing_peer.count = 1;
    sharing_peer.entries[0] = *prior;
    sharing_peer.entries[0].owners = CMP_HIDI;
    setup_mark_peer_references(live, sys.entry_count, sys.control_set, &sharing_peer);
    CHECK(prior->flags & ENTRY_SHARED);
    display();
    CHECK(start().code == EXIT_DONE && fake.inf_writes == 1 && installed());
    provider_uninstall_fixture();
    sharing_peer.entries[0].flags = ENTRY_CLEANUP_CLAIM;
    strcpy(sharing_peer.provider.owner, "PUBLISH");
    setup_mark_peer_references(live, sys.entry_count, sys.control_set, &sharing_peer);
    strcpy(sharing_peer.provider.owner, "SECOND");
    setup_mark_peer_references(live, sys.entry_count, sys.control_set, &sharing_peer);
    display();
    {
        struct setup_result r = start();
        static const char cleanup[] = "\"C:\\PrivateNT\\RDCPLAT\\Setup\\PUBLISH\\SETUP.EXE\" /UNINSTALL";
        CHECK(r.code == EXIT_DONE && state(package) == 41 && fake.inf_writes == 1);
        CHECK(r.removal_command.type == SETUP_COMMAND &&
              !strcmp((const char *)r.removal_command.bytes, cleanup));
        CHECK(r.cleanup_count == 2 &&
              !strcmp((const char *)r.cleanup_notices[0].command.bytes, cleanup) &&
              strstr((const char *)r.cleanup_notices[1].command.bytes, "\\SECOND\\SETUP.EXE"));
    }
}

static void provider_package_association(void)
{
    struct setup_result r;
    unsigned writes;
    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    sys.exact_routes |= 1U << OBJ_PACKAGE;
    ports.inf.association = NULL;
    writes = fake.writes;
    display();
    r = start();
    CHECK(r.code == EXIT_REFUSED && r.reason == REASON_UNQUALIFIED &&
          fake.writes == writes && !private_writes);

    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    sys.exact_routes |= 1U << OBJ_PACKAGE;
    display();
    CHECK(start().code == EXIT_DONE && installed());
    CHECK(work.inventory.count == 1 && !strcmp(work.inventory.entries[0].oem_name, "OEM41.INF"));
}

static void provider_wdm_missing_controller(void)
{
    const struct setup_object *target = &route_objects[0].primary.object;
    struct setup_result r;
    struct setup_stamp stamp;
    unsigned writes;

    provider_route_fixture(1, OBJ_DEVICE, "PCI\\VEN_1234&DEV_4321\\0");
    sys.exact_routes |= 1U << OBJ_DEVICE;
    route_row.restart = 1;
    display();
    CHECK(start().code == EXIT_RESTART && state(target) == 41);
    sys.provider_wdm_count = 0;
    lose_power();
    resume.cancel = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.reason == REASON_RECOVERY && !state(target));
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);

    provider_route_fixture(1, OBJ_DEVICE, "PCI\\VEN_1234&DEV_4321\\0");
    sys.exact_routes |= 1U << OBJ_DEVICE;
    display();
    CHECK(start().code == EXIT_DONE && installed() && state(target) == 41);
    provider_uninstall_fixture();
    sys.provider_wdm_count = 0;
    display();
    CHECK(plan.count && plan.reason == REASON_NONE);
    CHECK(start().code == EXIT_DONE && !state(target));
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);

    provider_route_fixture(1, OBJ_DEVICE, "PCI\\VEN_1234&DEV_4321\\0");
    sys.exact_routes |= 1U << OBJ_DEVICE;
    sys.provider_wdm_count = 0;
    writes = fake.writes;
    display();
    CHECK(plan.reason == REASON_EVIDENCE);
    CHECK(start().reason == REASON_EVIDENCE && fake.writes == writes && !private_writes);

    provider_route_fixture(1, OBJ_DEVICE, "PCI\\VEN_1234&DEV_4321\\0");
    sys.exact_routes |= 1U << OBJ_DEVICE;
    display();
    CHECK(plan.count && plan.reason == REASON_NONE);
    drop_controller_after_plan = 1;
    r = start();
    CHECK(r.reason == REASON_EVIDENCE && !state(target) && !work.inventory.generation);
}

static void legacy_token_boundary(void)
{
    struct setup_result r;
    unsigned i, plain = 0;
    /* A provider route has no I2C or SMBus verifier beside the boot check. */
    provider_route_fixture(0, OBJ_SERVICE, "FIXBUS");
    route_row.restart = 1;
    display();
    for (i = 0; i < plan.count; ++i)
        if (steps[i].action == STEP_RESTART && steps[i].verify == VERIFY_BOOT &&
            steps[i].i2c_verify == VERIFY_OBJECT && steps[i].smb_verify == VERIFY_OBJECT)
            ++plain;
    CHECK(plain == 1);
    CHECK(start().code == EXIT_RESTART);
    /* APPLY replaced a deleted legacy key. No boot has run. */
    ports.restart.prepare_boot = prepared_legacy_boot;
    ++fake.boot;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING && !work.inventory.generation);
    /* After a real boot the replaceable token is still the only evidence. */
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING && !work.inventory.generation);
    /* Boot evidence that APPLY cannot replace completes the boundary. */
    ports.restart.prepare_boot = NULL;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && work.inventory.generation);
}

static void provider_boot_readback(void)
{
    struct setup_result r;
    struct setup_stamp stamp;
    const struct setup_object *target = &route_objects[0].primary.object;
    struct setup_snapshot wrong = number(73);

    provider_route_fixture(0, OBJ_SERVICE, "FIXBUS");
    route_row.restart = 1;
    display();
    CHECK(start().code == EXIT_RESTART);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_RESTART && !work.inventory.generation);
    ports.restart.request(&fake);
    fake.live_service_pending = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && !work.inventory.generation);
    fake.live_service_pending = 0;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && work.inventory.generation);

    provider_route_fixture(1, OBJ_DEVICE, "PCI\\VEN_1234&DEV_4321\\0");
    route_row.restart = 1;
    sys.exact_routes |= 1U << OBJ_DEVICE;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    ports.inf.bind(&fake, target, &wrong);
    ports.inf.flush(&fake, target);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code != EXIT_DONE && !work.inventory.generation && state(target) == 73);
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence);

    provider_route_fixture(1, OBJ_DEVICE, "PCI\\VEN_1234&DEV_4321\\0");
    route_row.restart = 1;
    sys.exact_routes |= 1U << OBJ_DEVICE;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && state(target) == 41 &&
          work.inventory.generation);
}

static int stale_effective_device;
static unsigned effective_reads;

static enum setup_status effective_device(void *ctx, const struct setup_object *target,
                                          struct setup_snapshot *got)
{
    ++effective_reads;
    if (!stale_effective_device)
        return ports.inf.binding(ctx, target, got);
    return PORT_PENDING;
}

static void inf_apply_effective_callback(void)
{
    struct setup_result r;
    const struct setup_object *target = &route_objects[0].primary.object;
    provider_route_fixture(1, OBJ_DEVICE, "PCI\\VEN_1234&DEV_4321\\0");
    route_row.restart = 1;
    sys.exact_routes |= 1U << OBJ_DEVICE;
    ports.inf.effective = effective_device;
    stale_effective_device = 1;
    effective_reads = 0;
    display();
    CHECK(start().code == EXIT_RESTART);
    CHECK(state(target) == 41 && !effective_reads);
    CHECK(next_run(SETUP_UNATTENDED).code == EXIT_RESTART && !effective_reads);
    ports.restart.request(&fake);
    r = next_run(SETUP_UNATTENDED);
    CHECK(r.code == EXIT_PENDING && effective_reads && !work.inventory.generation);
    if (r.code != EXIT_PENDING)
        return;
    stale_effective_device = 0;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && work.inventory.generation);
}

static unsigned long retirement_entry_generation;

static enum setup_status arm_fixture_retirement(void *ctx, const char *owner,
                                                unsigned long transaction)
{
    (void)ctx;
    if (strcmp(owner, "FIXTURE"))
        return PORT_CONFLICT;
    if (retirement_entry_generation != transaction) {
        retirement_entry_generation = transaction;
        checkpoint();
    }
    return PORT_OK;
}

static void provider_worker_source(void)
{
    sys.provider_registration = 1;
    sys.provider_retirement_ready = 1;
    retirement_entry_generation = 0;
    apply.arm_retirement = arm_fixture_retirement;
    source[1].object.kind = OBJ_FILE;
    strcpy(source[1].object.name, "RDCPLAT\\Setup\\FIXTURE\\SETUP.EXE");
    source[1].live = source[0].live;
    sys.source_count = 2;
}

static int fixture_registration_image(const struct setup_snapshot *snapshot,
                                      struct setup_registration_image *image)
{
    if (snapshot->type != SETUP_BACKUP || snapshot->length != 2)
        return 0;
    image->foreign = snapshot->bytes[1];
    image->security = snapshot->bytes[0] == 44 ? 2 : 1;
    if (snapshot->bytes[0] == 19)
        return 1;
    if (!setup_provider_removal_command(sys.root, "FIXTURE", &image->uninstall))
        return 0;
    strcpy(image->display_name, snapshot->bytes[0] == 43 ? "Other" : "Fixture");
    if (snapshot->bytes[0] == 42)
        image->uninstall.bytes[0] = '!';
    return 1;
}

static setup_write registration_file_write;
static unsigned long retirement_generation;
static unsigned retirement_writes;

static enum setup_status check_worker_retirement(void *ctx, const struct setup_object *object,
                                                 const struct setup_snapshot *image)
{
    if (image->presence == STATE_ABSENT && !strcmp(object->name, source[1].object.name)) {
        enum setup_store slot;
        ++retirement_writes;
        CHECK(retirement_entry_generation == retirement_generation);
        for (slot = STORE_HEADER0; slot <= STORE_HEADER1; ++slot) {
            struct setup_header header;
            CHECK(durable_store.length[slot] == sizeof(header));
            memcpy(&header, storage(&durable_store, slot), sizeof(header));
            CHECK(header.generation == retirement_generation);
        }
    }
    return registration_file_write(ctx, object, image);
}

static void provider_registration_commit_order(void)
{
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    provider_worker_source();
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    retirement_generation = work.inventory.generation + 1;
    retirement_writes = 0;
    retirement_entry_generation = 0;
    provider_uninstall_fixture();
    registration_file_write = ports.files.replace;
    ports.files.replace = check_worker_retirement;
    display();
    CHECK(start().code == EXIT_RESTART && state(&source[1].object) == 41);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE &&
          retirement_writes == 1 && !state(&source[1].object));
    ports.files.replace = registration_file_write;
}

static void provider_registration_children(void)
{
    unsigned i;
    int worker = 0, command = 0, add_remove = 0;
    struct setup_entry *foreign;
    struct setup_snapshot readback;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    provider_worker_source();
    display();
    for (i = 0; i < plan.count; ++i) {
        const struct setup_step *step = &plan.steps[i];
        unsigned j;
        for (j = 0; j < step->related_count; ++j) {
            const struct setup_effect *child = &step->related[j];
            worker |= child->object.kind == OBJ_FILE &&
                      !strcmp(child->object.name, "RDCPLAT\\Setup\\FIXTURE\\SETUP.EXE");
            command |= child->object.kind == OBJ_VALUE && child->intended.type == SETUP_COMMAND;
            add_remove |= child->object.kind == OBJ_SUBTREE &&
                          child->intended.presence == STATE_ABSENT;
        }
    }
    CHECK(worker && command && add_remove);
    if (plan.count) {
        unsigned writes = fake.writes;
        plan.steps[0].related[1].intended.bytes[0] = '!';
        decision.plan_digest = setup_plan_digest(&plan);
        CHECK(start().reason == REASON_REQUEST && fake.writes == writes);
        display();
    }
    denied_child = 2;
    if (plan.count) {
        CHECK(start().code != EXIT_DONE && !state(&source[1].object));
        CHECK(child_forward == 3 && child_inverse == 1);
    }
    denied_child = 0;
    child_forward = child_inverse = 0;
    display();
    CHECK(start().code == EXIT_RESTART && state(&source[1].object) == 41 && child_forward == 3);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    sys.provider_retirement_ready = 0;
    display();
    CHECK(plan.reason == REASON_UNQUALIFIED && state(&source[1].object) == 41);
    sys.provider_retirement_ready = 1;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && !state(&source[1].object));

    provider_arrange(0);
    route_manifest = fixture_provider_manifest;
    route_row = fixture_provider_rows[0];
    route_row.major = 4;
    sys.os_major = 4;
    sys.os = OS_NT40;
    sys.provider = &route_manifest;
    route_manifest.rows = &route_row;
    route_manifest.row_count = 1;
    provider_pairing_evidence(0, 1, 0);
    provider_worker_source();
    source[2].object.kind = OBJ_SUBTREE;
    strcpy(source[2].object.name,
           "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCPlatform-FIXTURE");
    source[2].live = source[0].live;
    source[2].live.length = 2;
    source[2].live.bytes[1] = 73;
    sys.source_count = 3;
    foreign = entry(OBJ_SUBTREE, source[2].object.name, "", source[2].live);
    foreign->live.bytes[0] = 19;
    ports.registry.write(&fake, &foreign->object, &foreign->live);
    ports.registry.flush(&fake, &foreign->object);
    display();
    CHECK(plan.result == EXIT_OWNER && plan.reason == REASON_OWNER && !private_writes);
    foreign->flags = ENTRY_REPLACEABLE;
    sys.provider_display_name = "Fixture";
    sys.registration_image = fixture_registration_image;
    for (i = 42; i <= 44; ++i) {
        source[2].live.bytes[0] = (unsigned char)i;
        display();
        CHECK(plan.reason == REASON_REQUEST && !private_writes);
    }
    source[2].live.bytes[0] = 41;
    source[2].live.bytes[1] = 74;
    display();
    CHECK(plan.reason == REASON_REQUEST && !private_writes);
    source[2].live.bytes[1] = 73;
    display();
    CHECK(start().code == EXIT_RESTART);
    CHECK(ports.registry.read(&fake, &source[2].object, &readback) == PORT_OK &&
          readback.bytes[0] == 41 && readback.bytes[1] == 73);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
    CHECK(ports.registry.read(&fake, &source[2].object, &readback) == PORT_OK &&
          readback.bytes[0] == 19 && readback.bytes[1] == 73);
}

enum cleanup_reading { CLEANUP_MATCH, CLEANUP_STALE, CLEANUP_REINSTALL };

static void provider_cleanup_claim(enum cleanup_reading reading)
{
    static const char command[] =
"\"C:\\PrivateNT\\RDCPLAT\\Setup\\FIXTURE\\SETUP.EXE\" /UNINSTALL";
    unsigned i;
    const struct setup_object *file = &fixture_provider_objects[0].primary.object;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    route_manifest = fixture_provider_manifest;
    route_row = fixture_provider_rows[0];
    route_objects[0] = fixture_provider_objects[0];
    route_objects[0].primary.sharing = PROVIDER_SHARED;
    route_row.objects = route_objects;
    route_manifest.rows = &route_row;
    route_manifest.row_count = 1;
    sys.provider = &route_manifest;
    provider_worker_source();
    display();
    CHECK(start().restart);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == file->kind && !strcmp(live[i].object.name, file->name))
            live[i].flags |= ENTRY_SHARED;
    display();
    CHECK(plan.result == EXIT_DONE && plan.count && plan.steps[0].action == STEP_INVENTORY);
    {
        struct setup_result r = start();
        CHECK(r.code == EXIT_DONE && state(file) == 41 && r.retained != NULL);
        CHECK(r.removal_command.type == SETUP_COMMAND &&
              !strcmp((const char *)r.removal_command.bytes, command));
    }
    CHECK(installed() && state(&source[1].object) == 41);

    if (reading == CLEANUP_STALE) {
        struct setup_snapshot replacement = source[0].live;
        replacement.bytes[0] = 82;
        ports.files.replace(&fake, file, &replacement);
        ports.files.flush_file(&fake, file);
        ports.files.flush_namespace(&fake, file);
        CHECK(installed());
        display();
        CHECK(start().code == EXIT_DONE && state(file) == 82 && !state(&source[1].object));
        return;
    }
    {
        struct setup_entry consumer;
        memset(&consumer, 0, sizeof(consumer));
        consumer.object = *file;
        setup_mark_peer_references(&consumer, 1, sys.control_set, &work.inventory);
        CHECK(!(consumer.flags & ENTRY_SHARED));
    }
    if (reading == CLEANUP_REINSTALL) {
        sys.sources = source;
        sys.source_ok = 1;
        sys.source_count = 2;
        req.operation = SETUP_INSTALL;
        req.selected = FIXTURE_PROVIDER_BIT;
        display();
        CHECK(start().code == EXIT_DONE && installed());
        provider_uninstall_fixture();
    }
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && !state(file) &&
          !state(&source[1].object));
}


static void provider_registration_cut_arrange(int inverse)
{
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    provider_worker_source();
    display();
    if (inverse) {
        CHECK(start().code == EXIT_RESTART);
        resume.cancel = 1;
    }
    events = 0;
}

static void provider_cleanup_final_reference(void)
{
    struct setup_entry *image;
    struct setup_stamp stamp;
    struct setup_result r;
    unsigned long generation;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    image = live;
    while (image < live + sys.entry_count && image->object.kind != OBJ_FILE)
        ++image;
    CHECK(image < live + sys.entry_count);
    if (image == live + sys.entry_count)
        return;
    generation = work.inventory.generation;
    display();
    CHECK(start().code == EXIT_RESTART);
    image->flags |= ENTRY_SHARED;
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && r.reason == REASON_OWNER && r.recover_own);
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING && stamp.sequence &&
          work.inventory.generation == generation);
}

static void provider_reload_membership(void)
{
    struct setup_generation *g = &work.candidate;
    struct setup_apply_port reader;
    struct setup_header h;
    struct setup_stamp stamp;
    enum setup_store slot, bank;
    unsigned fault;
    for (fault = 0; fault < 6; ++fault) {
        provider_arrange(0);
        provider_pairing_evidence(0, 1, 0);
        display();
        CHECK(start().code == EXIT_RESTART);
        ports.restart.request(&fake);
        CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
        memcpy(&h, storage(&durable_store, STORE_HEADER0), sizeof(h));
        bank = (enum setup_store)(STORE_GENERATION0 + h.bank);
        memcpy(g, storage(&durable_store, bank), sizeof(*g));
        CHECK(g->count == 1);
        reader = apply;
        reader.read = read_peer_store;
        other_store = durable_store;
        CHECK(facts(&fake, &peer_facts) == PORT_OK);
        CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts,
                                 "FIXTURE", 1) == PORT_OK);
        if (fault == 0)
            strcpy(g->entries[0].object.name, "System32\\Drivers\\OTHER.SYS");
        if (fault == 1)
            g->entries[0].owners = CMP_COMMON;
        if (fault == 2) {
            strcpy(g->provider.row, "BAD ROW");
            CHECK(!setup_provider_binding_valid(&g->provider, "FIXTURE"));
        }
        if (fault == 3)
            g->entries[0].owners = g->components = FIXTURE_PROVIDER_BIT << 1;
        if (fault == 4)
            strcpy(g->provider.row, "OTHER");
        if (fault == 5)
            g->components |= FIXTURE_PROVIDER_BIT << 1;
        g->checksum = fixture_crc(g, offsetof(struct setup_generation, entries) +
                                  g->count * sizeof(g->entries[0]));
        memcpy(storage(&durable_store, bank), g, sizeof(*g));
        for (slot = STORE_HEADER0; slot <= STORE_HEADER1; ++slot) {
            memcpy(&h, storage(&durable_store, slot), sizeof(h));
            h.digest = g->checksum;
            h.checksum = fixture_crc(&h, sizeof(h));
            memcpy(storage(&durable_store, slot), &h, sizeof(h));
        }
        lose_power();
        if (fault < 2)
            CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
        {
            other_store = durable_store;
            reader = apply;
            reader.read = read_peer_store;
            CHECK(facts(&fake, &peer_facts) == PORT_OK);
            CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts,
                                     "FIXTURE", 1) == PORT_FAILURE);
        }
    }
}

static void provider_late_child_status(void)
{
    static const enum setup_provider_status statuses[] = {
        PROVIDER_SCHEMA, PROVIDER_PREREQUISITE, PROVIDER_OWNER
    };
    static const enum setup_reason reasons[] = {
        REASON_RECORD, REASON_EVIDENCE, REASON_OWNER
    };
    unsigned i;
    for (i = 0; i < sizeof(statuses) / sizeof(statuses[0]); ++i) {
        struct setup_result r;
        struct setup_stamp stamp;
        provider_registration_cut_arrange(0);
        denied_child = 2;
        child_denial = statuses[i];
        r = start();
        CHECK(r.code == (i == 2 ? EXIT_FAILED : EXIT_REFUSED) && r.reason == reasons[i]);
        CHECK(child_forward == 3 && child_inverse == 1 && !state(&source[1].object));
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
    }
}

static void provider_conflicting_rules(void)
{
    struct setup_provider_manifest m = fixture_provider_manifest;
    struct setup_provider_row row = fixture_provider_rows[0];
    struct setup_provider_object objects[2];
    const struct setup_provider_row *selected;
    provider_arrange(0);
    sys.provider = &m;
    m.rows = &row;
    m.row_count = 1;
    row.objects = objects;
    row.object_count = 2;
    objects[0] = objects[1] = fixture_provider_objects[0];
    objects[1].rule = "SECOND";
    strcpy(objects[1].primary.object.name, "System32\\Drivers\\SECOND.SYS");
    objects[0].related_count = 1;
    objects[0].related[0] = objects[1].primary;
    objects[0].related[0].verified_source = 0;
    objects[0].related[0].source_path = 0;
    CHECK(setup_provider_row(&sys, &selected) == REASON_REQUEST);
    strcpy(objects[0].related[0].object.name, "System32\\Drivers\\SHARED.SYS");
    objects[1].related[0] = objects[0].related[0];
    objects[1].related_count = 1;
    CHECK(setup_provider_row(&sys, &selected) == REASON_REQUEST);
}

static void provider_apply_membership(void)
{
    provider_arrange(0);
    provider_pairing_evidence(0, 1, -1);
    display();
    CHECK(plan.count > 1 && setup_provider_plan_valid(&sys, &plan));
    plan.count = 0;
    CHECK(!setup_provider_plan_valid(&sys, &plan));
    display();
    steps[0].owners_after = 0;
    CHECK(!setup_provider_plan_valid(&sys, &plan));
    provider_registration_cut_arrange(0);
    CHECK(plan.count > 1 && steps[0].action == STEP_PROVIDER_REGISTRATION);
    ++plan.steps;
    --plan.count;
    CHECK(!setup_provider_plan_valid(&sys, &plan));
}

static void provider_verified_images(void)
{
    unsigned i, writes;
    for (i = 0; i < 2; ++i) {
        struct setup_snapshot *intended;
        provider_registration_cut_arrange(0);
        intended = i ? &steps[0].related[0].intended : &steps[1].intended;
        CHECK(intended->type == SETUP_BACKUP);
        intended->bytes[0] = 82;
        decision.plan_digest = setup_plan_digest(&plan);
        writes = fake.writes;
        CHECK(start().reason == REASON_REQUEST && fake.writes == writes && !private_writes);
    }
    provider_registration_cut_arrange(0);
    swap_source_after_start = 1;
    writes = fake.writes;
    CHECK(start().reason == REASON_EVIDENCE && fake.writes == writes && !private_writes);
}

static enum setup_status refuse_service_restore(void *ctx, const struct setup_object *object,
                                                 const struct setup_snapshot *image)
{
    if (object->kind == OBJ_SERVICE && image->presence == STATE_PRESENT)
        return PORT_FAILURE;
    return held_configure(ctx, object, image);
}

static void provider_cancel_pending_delete(void)
{
    const struct setup_object *service;
    struct setup_result r;
    struct setup_stamp stamp;
    provider_route_fixture(0, OBJ_SERVICE, "FIXBUS");
    service = &route_objects[0].primary.object;
    display();
    CHECK(start().code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    fake.hold_delete = 1;
    display();
    CHECK(start().code == EXIT_PENDING);
    resume.cancel = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && r.recover_own && state(service) == 41);
    resume.cancel = 0;
    ports.restart.request(&fake);
    fake.hold_delete = 0;
    ports.services.configure = refuse_service_restore;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && r.recover_own && !state(service));
    ports.services.configure = held_configure;
    resume.cancel = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(!r.restart && state(service) == 41);
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
}

static void provider_uninstall_membership(void)
{
    unsigned writes;
    provider_registration_cut_arrange(0);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    display();
    CHECK(plan.count == 3 && steps[2].action == STEP_PROVIDER_REGISTRATION);
    --plan.count;
    decision.plan_digest = setup_plan_digest(&plan);
    writes = fake.writes;
    CHECK(start().code == EXIT_REFUSED && fake.writes == writes);
}

static void provider_fresh_predicates(void)
{
    unsigned writes;
    provider_route_fixture(0, OBJ_SERVICE, "FIXBUS");
    route_row.required = 0;
    route_objects[0].forward_predicates = 1;
    display();
    CHECK(plan.count && setup_provider_plan_valid(&sys, &plan));
    sys.provider_predicates = 0;
    CHECK(!setup_provider_plan_valid(&sys, &plan));
    writes = fake.writes;
    CHECK(start().code == EXIT_REFUSED && fake.writes == writes && !private_writes);
}

static void provider_review_payloads(void)
{
    unsigned i, writes;
    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    writes = fake.writes;
    fixture_source_paths[0] = "OTHER.SYS";
    display();
    CHECK(plan.reason == REASON_SOURCE);
    CHECK(start().reason == REASON_SOURCE && fake.writes == writes && !private_writes);

    for (i = 0; i < 3; ++i) {
        provider_route_fixture(1, OBJ_DEVICE, i == 2 ?
                               "HID\\VID_1234&PID_4321\\0" : "PCI\\VEN_1234&DEV_4321\\0");
        sys.exact_routes |= 1U << OBJ_DEVICE;
        writes = fake.writes;
        if (i == 0)
            fixture_wdm[0].inf_section = "Wrong";
        else if (i == 1)
            ++fixture_wdm[0].catalog;
        else
            fixture_wdm[0].controller = 0;
        display();
        CHECK(plan.reason == REASON_EVIDENCE);
        CHECK(start().reason == REASON_EVIDENCE && fake.writes == writes && !private_writes);
    }
}

static void provider_review_guards(void)
{
    struct setup_result r;
    unsigned scenario;
    for (scenario = 0; scenario < 2; ++scenario) {
        provider_route_fixture(0, OBJ_SERVICE, "FIRST");
        route_row.object_count = 2;
        route_objects[1] = route_objects[0];
        route_objects[1].rule = "LATER";
        strcpy(route_objects[1].primary.object.name, "LATER");
        display();
        if (scenario)
            incomplete_configures = fake.sc_config_writes + 1;
        else
            predicate_configures = fake.sc_config_writes + 1;
        r = start();
        CHECK(r.code == EXIT_FAILED && r.recover_own &&
              r.reason == (scenario ? REASON_EVIDENCE : REASON_UNQUALIFIED));
        CHECK(state(&route_objects[0].primary.object) == 41 &&
              !state(&route_objects[1].primary.object));
        if (!scenario) {
            resume.cancel = 1;
            CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED &&
                  !state(&route_objects[0].primary.object));
        }
    }

    for (scenario = 0; scenario < 2; ++scenario) {
        provider_arrange(0);
        provider_pairing_evidence(0, 1, 0);
        display();
        CHECK(start().code == EXIT_RESTART);
        if (scenario) {
            resume.cancel = 1;
            sys.platform_clear = 0;
            strcpy(sys.dependency_owner, "WINHID");
        } else {
            CHECK(ports.restart.request(&fake) == PORT_OK);
            verify_owner = 1;
        }
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_FAILED && r.reason == REASON_OWNER && r.recover_own &&
              !strcmp(r.other_owner, scenario ? "WINHID" : "FIXTURE"));
        CHECK(state(&fixture_provider_objects[0].primary.object) == 41);
    }
}

static void provider_review_incomplete_hooks(void)
{
    struct setup_result r;
    provider_registration_cut_arrange(0);
    incomplete_children = 1;
    r = start();
    CHECK(r.reason == REASON_EVIDENCE && child_forward == 1);

    provider_arrange(0);
    provider_pairing_evidence(0, 1, 0);
    display();
    CHECK(start().code == EXIT_RESTART);
    CHECK(ports.restart.request(&fake) == PORT_OK);
    sys.inventory_complete = 0;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.reason == REASON_EVIDENCE && !provider_verify_calls && !work.inventory.generation);
}

static void provider_review_preparation(void)
{
    unsigned stale, writes;
    struct setup_result r;
    for (stale = 0; stale < 2; ++stale) {
        provider_arrange(0);
        provider_pairing_evidence(0, 1, 0);
        sys.identity = 0;
        display();
        fail_intent_flush = 1;
        CHECK(start().code == EXIT_FAILED);
        CHECK(durable_store.length[STORE_PLAN] &&
              !durable_store.length[STORE_PROGRESS0] && !durable_store.length[STORE_PROGRESS1]);
        fail_intent_flush = 0;
        lose_power();
        if (stale)
            sys.nt_i2c_candidate.image = 0;
        writes = fake.writes;
        r = next_run(SETUP_INTERACTIVE);
        if (stale)
            CHECK(r.code == EXIT_REFUSED && r.reason == REASON_EVIDENCE && fake.writes == writes);
        else
            CHECK(r.code == EXIT_RESTART && state(&fixture_provider_objects[0].primary.object) == 41);
    }
}

static void provider_runtime_predicates(void)
{
    struct setup_result r;
    provider_route_fixture(0, OBJ_SERVICE, "FIRST");
    route_row.required = 0;
    route_row.object_count = 2;
    route_objects[0].inverse_predicates = 1;
    route_objects[1] = route_objects[0];
    route_objects[1].rule = "LATER";
    route_objects[1].forward_predicates = 1;
    strcpy(route_objects[1].primary.object.name, "LATER");
    display();
    predicate_configures = fake.sc_config_writes + 1;
    r = start();
    CHECK(r.code == EXIT_FAILED && r.reason == REASON_EVIDENCE && r.recover_own);
    CHECK(state(&route_objects[0].primary.object) == 41 &&
          !state(&route_objects[1].primary.object));
    resume.cancel = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.reason == REASON_EVIDENCE && state(&route_objects[0].primary.object) == 41);
    predicate_configures = 0;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED &&
          !state(&route_objects[0].primary.object));
}

static void provider_saved_uninstall_original(void)
{
    enum setup_store slot;
    struct setup_stamp stamp;
    struct setup_saved_plan *saved = &work.saved;
    struct setup_effect *worker;
    provider_registration_cut_arrange(0);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    display();
    CHECK(start().code == EXIT_RESTART);
    memcpy(saved, storage(&durable_store, STORE_PLAN), sizeof(*saved));
    worker = &saved->steps[saved->plan.count - 1].related[0];
    worker->first_original = worker->intended = worker->expected;
    saved->checksum = fixture_crc(saved, offsetof(struct setup_saved_plan, steps) +
                                  saved->plan.count * sizeof(saved->steps[0]));
    memcpy(storage(&durable_store, STORE_PLAN), saved, sizeof(*saved));
    for (slot = STORE_PROGRESS0; slot <= STORE_PROGRESS1; ++slot) {
        struct setup_progress progress;
        memcpy(&progress, storage(&durable_store, slot), sizeof(progress));
        progress.plan_checksum = saved->checksum;
        progress.checksum = fixture_crc(&progress, sizeof(progress));
        memcpy(storage(&durable_store, slot), &progress, sizeof(progress));
    }
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD && !stamp.sequence);
}

static enum setup_status prompted_configure(void *ctx, const struct setup_object *object,
                                             const struct setup_snapshot *image)
{
    if (image->presence == STATE_PRESENT && ordinary_configure(ctx, object, image) == PORT_OK)
        return PORT_PROMPT;
    return ordinary_configure(ctx, object, image);
}

static void provider_unexpected_prompt(void)
{
    struct setup_result r;
    provider_route_fixture(0, OBJ_SERVICE, "FIXBUS");
    req.mode = SETUP_UNATTENDED;
    ports.services.configure = prompted_configure;
    display();
    r = start();
    CHECK(r.code == EXIT_FAILED && r.recover_own && r.prompt_interrupted);
    CHECK(state(&route_objects[0].primary.object) == 41);
    CHECK(next_run(SETUP_UNATTENDED).code == EXIT_FAILED &&
          !state(&route_objects[0].primary.object));
}

static void provider_claim_dependency(void)
{
    static const char *const dependencies[] = { "BASE" };
    const struct setup_object *file;
    unsigned i;
    provider_route_fixture(0, OBJ_FILE, "System32\\Drivers\\FIXBUS.SYS");
    route_objects[1] = route_objects[0];
    route_objects[0].rule = "BASE";
    route_objects[0].primary.object.kind = OBJ_SERVICE;
    strcpy(route_objects[0].primary.object.name, "BASE");
    route_objects[1].primary.desired = source[0].live;
    route_objects[1].primary.sharing = PROVIDER_SHARED;
    route_objects[1].dependencies = dependencies;
    route_objects[1].dependency_count = 1;
    route_row.object_count = 2;
    file = &route_objects[1].primary.object;
    display();
    CHECK(start().code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == OBJ_FILE)
            live[i].flags |= ENTRY_SHARED;
    display();
    CHECK(start().code == EXIT_DONE && state(file) == 41 && installed());
    CHECK(!req.previous);
    display();
    CHECK(plan.result == EXIT_DONE && plan.count == 1);
    CHECK(start().code == EXIT_DONE && !state(file));
}

static void provider_independent_cleanup(void)
{
    static struct private_store consumer_store;
    static struct setup_generation consumer_generation;
    struct setup_provider_manifest consumer_manifest;
    struct setup_system publisher, consumer;
    const struct setup_object *service;
    struct setup_result r;
    provider_route_fixture(0, OBJ_SERVICE, "FIXBUS");
    service = &route_objects[0].primary.object;
    route_objects[0].primary.sharing = PROVIDER_SHARED;
    provider_worker_source();
    display();
    CHECK(start().code == EXIT_DONE && installed());
    sharing_peer = work.inventory;
    other_store = durable_store;
    publisher = sys;
    consumer_manifest = route_manifest;
    consumer_manifest.id = "CONSUMER";
    sys.provider = &consumer_manifest;
    sys.provider_registration = 0;
    sys.record_present = 0;
    sys.generation = sys.identity = sys.record_identity = sys.recorded_components = 0;
    sys.entry_count = 0;
    memset(live, 0, sizeof(live));
    entry(service->kind, service->name, service->value, number(41));
    setup_mark_peer_references(live, sys.entry_count, sys.control_set, &sharing_peer);
    memset(&durable_store, 0, sizeof(durable_store));
    volatile_store = durable_store;
    req.previous = 0;
    display();
    CHECK(start().code == EXIT_DONE && installed() && state(service) == 41);
    sys.identity = sys.record_identity = work.inventory.identity;
    consumer_generation = work.inventory;
    consumer_store = durable_store;
    consumer = sys;

    sys = publisher;
    volatile_store = durable_store = other_store;
    CHECK(installed());
    setup_mark_peer_references(live, sys.entry_count, sys.control_set, &consumer_generation);
    provider_uninstall_fixture();
    display();
    r = start();
    CHECK(r.code == EXIT_DONE && r.cleanup_count == 1 && state(service) == 41 && installed());
    CHECK(state(&source[1].object) == 41 && !work.inventory.components);
    sharing_peer = work.inventory;
    other_store = durable_store;
    publisher = sys;

    sys = consumer;
    volatile_store = durable_store = consumer_store;
    CHECK(installed());
    setup_mark_peer_references(live, sys.entry_count, sys.control_set, &sharing_peer);
    provider_uninstall_fixture();
    display();
    r = start();
    CHECK(r.code == EXIT_DONE && r.cleanup_count == 1 && state(service) == 41);
    CHECK(strstr((const char *)r.removal_command.bytes, "\\FIXTURE\\SETUP.EXE"));

    sys = publisher;
    volatile_store = durable_store = other_store;
    CHECK(installed());
    sys.recorded_provider = work.inventory.provider;
    display();
    CHECK(start().code == EXIT_DONE && !state(service) && !state(&source[1].object));
}

static void cleanup_owner_capacity(void)
{
    unsigned i, writes;
    arrange();
    CHECK(finish_install());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    memset(&sharing_peer, 0, sizeof(sharing_peer));
    sharing_peer.count = sys.entry_count;
    for (i = 0; i < sys.entry_count; ++i) {
        sharing_peer.entries[i] = live[i];
        sharing_peer.entries[i].flags |= ENTRY_CLEANUP_CLAIM;
        sharing_peer.entries[i].owners = FIXTURE_PROVIDER_BIT;
    }
    strcpy(sharing_peer.provider.owner, "PEER0");
    for (i = 0; i <= SETUP_RELATED_LIMIT; ++i) {
        sharing_peer.provider.owner[4] = (char)('0' + i);
        setup_mark_peer_references(live, sys.entry_count, sys.control_set, &sharing_peer);
    }
    CHECK(live[0].flags & ENTRY_CLEANUP_OVERFLOW);
    writes = fake.writes;
    CHECK(start().reason == REASON_CAPACITY && fake.writes == writes);
}

static void provider_retirement_cut_arrange(void)
{
    provider_arrange(0);
    route_manifest = fixture_provider_manifest;
    route_row = fixture_provider_rows[0];
    route_row.major = sys.os_major = 4;
    sys.os = OS_NT40;
    sys.provider = &route_manifest;
    route_manifest.rows = &route_row;
    route_manifest.row_count = 1;
    provider_pairing_evidence(0, 1, 0);
    provider_worker_source();
    source[2].object.kind = OBJ_SUBTREE;
    strcpy(source[2].object.name,
           "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCPlatform-FIXTURE");
    source[2].live = source[0].live;
    source[2].live.length = 2;
    source[2].live.bytes[1] = 0;
    sys.source_count = 3;
    sys.provider_display_name = "Fixture";
    sys.registration_image = fixture_registration_image;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE && installed());
    provider_uninstall_fixture();
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    events = 0;
}

static void provider_retirement_cuts(void)
{
    static unsigned point, total;
    struct setup_stamp stamp;
    provider_retirement_cut_arrange();
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
    total = events;
    for (point = 1; point <= total; ++point) {
        provider_retirement_cut_arrange();
        if (!setjmp(power)) {
            cut = point;
            (void)next_run(SETUP_INTERACTIVE);
        }
        lose_power();
        CHECK(state(&source[1].object) || retirement_entry_generation == 2);
        if (!state(&source[1].object)) {
            struct setup_apply_port reader = apply;
            reader.read = read_peer_store;
            other_store = durable_store;
            CHECK(facts(&fake, &peer_facts) == PORT_OK);
            CHECK(setup_probe_record(&reader, &peer_workspace, &peer_facts,
                                     "OTHER", 1) == PORT_FAILURE);
        }
        {
            unsigned retry;
            int worker_missing = !state(&source[1].object);
            struct setup_result r;
            for (retry = 0; retry < 4; ++retry) {
                r = next_run(SETUP_INTERACTIVE);
                if (!r.restart)
                    break;
                CHECK(ports.restart.request(&fake) == PORT_OK);
            }
            if (worker_missing)
                CHECK(r.code == EXIT_DONE && !state(&source[1].object));
            CHECK(state(&source[1].object) == state(&source[2].object));
            CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
            CHECK(work.inventory.generation == (state(&source[1].object) ? 1UL : 2UL));
        }
    }
    printf("%u provider registration retirement interruption points\n", total);
}

static void provider_registration_cuts(int inverse)
{
    static unsigned point, total;
    struct setup_stamp stamp;

    provider_registration_cut_arrange(inverse);
    if (inverse) {
        unsigned long transaction = work.saved.transaction;
        (void)next_run(SETUP_INTERACTIVE);
        total = events;
        CHECK(!state(&source[1].object) && transaction &&
              retirement_entry_generation == transaction);
    } else {
        CHECK(start().code == EXIT_RESTART);
        total = events;
    }
    for (point = 1; point <= total; ++point) {
        provider_registration_cut_arrange(inverse);
        if (!setjmp(power)) {
            cut = point;
            if (inverse)
                (void)next_run(SETUP_INTERACTIVE);
            else
                (void)start();
        }
        lose_power();
        if (inverse) {
            struct setup_result pending;
            sys.source_ok = 0;
            sys.sources = NULL;
            sys.source_count = 0;
            pending = setup_inspect(&apply, &work, &stamp);
            CHECK(pending.code == EXIT_DONE ||
                  (pending.code == EXIT_PENDING &&
                   (state(&source[1].object) || retirement_entry_generation)));
        }
        resume.cancel = 1;
        (void)next_run(SETUP_INTERACTIVE);
        CHECK(!state(&source[1].object) &&
              !state(&fixture_provider_objects[0].primary.object));
        CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
    }
    printf("%u provider registration %s interruption points\n", total,
           inverse ? "reversal" : "apply");
}

static setup_write s5_publish;
static struct setup_affected s5_effects;

static enum setup_status s5_enumerate(void *ctx, const struct setup_object *object,
                                     unsigned index, struct setup_entry *entry)
{
    (void)ctx; (void)object;
    if (index >= s5_effects.count)
        return PORT_NO_CHANGE;
    entry->object = s5_effects.related[index].object;
    return PORT_OK;
}

static enum setup_status s5_publish_effects(void *ctx, const struct setup_object *object,
                                           const struct setup_snapshot *image)
{
    unsigned i;
    enum setup_status status = s5_publish(ctx, object, image);
    for (i = 0; status == PORT_OK && i < s5_effects.count; ++i) {
        const struct setup_effect *effect = &s5_effects.related[i];
        status = ports.registry.write(ctx, &effect->object,
                                      image->presence == STATE_PRESENT ?
                                      &effect->intended : &effect->inverse);
    }
    return status;
}

static void s5_discovery_preview(void)
{
    static const unsigned versions[][3] = {
        {6, 0, 0}, {6, 1, 0}, {6, 2, 0}, {6, 3, 0},
        {10, 0, 19045}, {10, 0, 26100}, {11, 0, 0}
    };
    static const enum setup_operation mutations[] = {
        SETUP_INSTALL, SETUP_UPGRADE, SETUP_UNINSTALL
    };
    unsigned i, j;
    for (i = 0; i < sizeof(versions) / sizeof(versions[0]); ++i) {
        arrange();
        sys.family = req.family = SETUP_NT_X86;
        sys.os = OS_OTHER;
        sys.os_major = versions[i][0];
        sys.os_minor = versions[i][1];
        sys.os_build = versions[i][2];
        sys.elevated = sys.inf_discovery = 1;
        sys.inventory_complete = 0;
        req.selected = CMP_PS2 | CMP_HIDI;
        req.mode = SETUP_PREVIEW;
        display();
        CHECK(plan.result == EXIT_DONE && plan.reason != REASON_FAMILY &&
              plan.blocked == req.selected && !plan.count);
        req.mode = SETUP_INTERACTIVE;
        for (j = 0; j < sizeof(mutations) / sizeof(mutations[0]); ++j) {
            req.operation = mutations[j];
            req.selected = req.operation == SETUP_UNINSTALL ? 0 : CMP_PS2 | CMP_HIDI;
            display();
            CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_UNQUALIFIED &&
                  !plan.count);
        }
        req.operation = SETUP_INSTALL;
        req.selected = CMP_PS2 | CMP_HIDI;
        req.mode = SETUP_PREVIEW;
        sys.elevated = 0;
        display();
        CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_ACCESS && !plan.count);
    }
}

static const struct setup_object s5_new_instance = {OBJ_DEVICE, "PCI\\REDETECTED\\1", ""};
static int s5_unexpected_members;

static enum setup_status s5_redetected_members(void *ctx, const struct setup_object *object,
                                              unsigned index, struct setup_entry *entry)
{
    (void)ctx;
    if (index || object->kind != OBJ_PACKAGE ||
        !(s5_unexpected_members == 1 ? state(object) : state(&s5_new_instance)))
        return PORT_NO_CHANGE;
    entry->object = s5_new_instance;
    return PORT_OK;
}

static void s5_redetection_residual(void)
{
    const struct setup_object *package;
    struct setup_stamp stamp;
    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    sys.exact_routes |= 1U << OBJ_PACKAGE;
    package = &route_objects[0].primary.object;
    s5_unexpected_members = 1;
    ports.inf.enumerate = s5_redetected_members;
    display();
    CHECK(plan.count == 1 && !steps[0].related_count);
    CHECK(start().code == EXIT_FAILED);
    CHECK(state(package) == 41 && fake.inf_writes == 1);
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(state(package) == 41 && fake.inf_writes == 1);
}

static void s5_redetection_after_boot(void)
{
    const struct setup_object *package;
    struct setup_stamp stamp;
    struct setup_snapshot binding = number(41);
    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    sys.exact_routes |= 1U << OBJ_PACKAGE;
    route_row.restart = 1;
    package = &route_objects[0].primary.object;
    s5_unexpected_members = 0;
    ports.inf.enumerate = s5_redetected_members;
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(ports.inf.bind(&fake, &s5_new_instance, &binding) == PORT_OK);
    CHECK(ports.inf.flush(&fake, &s5_new_instance) == PORT_OK);
    lose_power();
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING);
    CHECK(state(package) == 41 && state(&s5_new_instance) == 41);
}

static enum setup_status s5_redetect_inverse_write(void *ctx, const struct setup_object *object,
                                                   const struct setup_snapshot *image)
{
    struct setup_snapshot binding = number(41);
    enum setup_status status = s5_publish(ctx, object, image);
    if (status != PORT_OK || image->presence == STATE_PRESENT)
        return PORT_FAILURE;
    CHECK(ports.inf.bind(ctx, &s5_new_instance, &binding) == PORT_OK);
    CHECK(ports.inf.flush(ctx, &s5_new_instance) == PORT_OK);
    return PORT_OK;
}

static void s5_redetection_on_inverse(void)
{
    const struct setup_object *package;
    struct setup_stamp stamp;
    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    sys.exact_routes |= 1U << OBJ_PACKAGE;
    package = &route_objects[0].primary.object;
    s5_unexpected_members = 0;
    s5_publish = ports.inf.publish;
    ports.inf.publish = s5_redetect_inverse_write;
    ports.inf.enumerate = s5_redetected_members;
    display();
    CHECK(start().code == EXIT_FAILED);
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(!state(package) && state(&s5_new_instance) == 41);
    CHECK(fake.inf_writes == 3);
}


static struct s5_move_record {
    struct setup_object package, device;
    struct setup_snapshot original, installed;
    unsigned long transaction;
} s5_live_log, s5_durable_log;
static unsigned s5_restores;
static int s5_skip_log, s5_cut_restore, s5_extra_move;
static const struct setup_object s5_foreign_instance = {OBJ_DEVICE, "PCI\\REDETECTED\\2", ""};

static enum setup_status s5_publish_with_move(void *ctx, const struct setup_object *object,
                                              const struct setup_snapshot *image)
{
    enum setup_status status;
    if (image->presence == STATE_ABSENT)
        return s5_publish(ctx, object, image);
    s5_live_log.package = *object;
    s5_live_log.device = s5_new_instance;
    if (ports.inf.binding(ctx, &s5_live_log.device, &s5_live_log.original) != PORT_OK)
        return PORT_FAILURE;
    s5_live_log.installed = *image;
    if (!s5_skip_log) {
        memcpy(&s5_live_log.transaction,
               durable_store.plan + offsetof(struct setup_saved_plan, transaction),
               sizeof(s5_live_log.transaction));
        checkpoint();
        s5_durable_log = s5_live_log;
        checkpoint();
    }
    status = s5_publish(ctx, object, image);
    if (status != PORT_OK || ports.inf.flush(ctx, object) != PORT_OK)
        return PORT_FAILURE;
    if (ports.inf.bind(ctx, &s5_live_log.device, &s5_live_log.installed) != PORT_OK ||
        ports.inf.flush(ctx, &s5_live_log.device) != PORT_OK)
        return PORT_FAILURE;
    return PORT_FAILURE;
}

static enum setup_status s5_move_members(void *ctx, const struct setup_object *object,
                                         unsigned index, struct setup_entry *entry)
{
    struct setup_snapshot live;
    if (object->kind != OBJ_PACKAGE)
        return PORT_NO_CHANGE;
    if (ports.inf.binding(ctx, &s5_new_instance, &live) != PORT_OK)
        return PORT_FAILURE;
    if (live.presence != STATE_PRESENT || live.bytes[0] != 12) {
        if (!index) {
            entry->object = s5_new_instance;
            return PORT_OK;
        }
        --index;
    }
    if (index || !s5_extra_move)
        return PORT_NO_CHANGE;
    if (ports.inf.binding(ctx, &s5_foreign_instance, &live) != PORT_OK)
        return PORT_FAILURE;
    if (live.presence != STATE_PRESENT)
        return PORT_NO_CHANGE;
    entry->object = s5_foreign_instance;
    return PORT_OK;
}

static enum setup_status s5_reconcile_move(void *ctx, const struct setup_step *step,
                                           unsigned long transaction)
{
    const struct s5_move_record *log = &s5_durable_log;
    struct setup_snapshot live;
    if (!locked || !transaction || log->transaction != transaction || !log->package.name[0] || (step->object.kind != log->package.kind ||
         strcmp(step->object.name, log->package.name)) ||
        log->original.presence != STATE_PRESENT ||
        ports.inf.binding(ctx, &log->device, &live) != PORT_OK)
        return PORT_CONFLICT;
    if (memcmp(&live, &log->original, sizeof(live))) {
        if (memcmp(&live, &log->installed, sizeof(live)))
            return PORT_CONFLICT;
        ++s5_restores;
        if (ports.inf.bind(ctx, &log->device, &log->original) != PORT_OK)
            return PORT_FAILURE;
        if (s5_cut_restore == 1)
            longjmp(power, 1);
        if (s5_cut_restore == 3)
            return PORT_FAILURE;
    }
    if (ports.inf.flush(ctx, &log->device) != PORT_OK)
        return PORT_FAILURE;
    if (s5_cut_restore == 2)
        longjmp(power, 1);
    if (ports.inf.binding(ctx, &log->device, &live) != PORT_OK ||
        memcmp(&live, &log->original, sizeof(live)))
        return PORT_FAILURE;
    return PORT_OK;
}

static void s5_move_arrange(int no_log)
{
    const struct setup_snapshot original = number(12);
    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    sys.exact_routes |= 1U << OBJ_PACKAGE;
    memset(&s5_live_log, 0, sizeof(s5_live_log));
    memset(&s5_durable_log, 0, sizeof(s5_durable_log));
    s5_skip_log = no_log;
    s5_cut_restore = s5_extra_move = 0;
    s5_publish = ports.inf.publish;
    ports.inf.publish = s5_publish_with_move;
    ports.inf.enumerate = s5_move_members;
    apply.reconcile_inf = s5_reconcile_move;
    CHECK(ports.inf.bind(&fake, &s5_new_instance, &original) == PORT_OK);
    CHECK(ports.inf.flush(&fake, &s5_new_instance) == PORT_OK);
    s5_restores = 0;
    display();
    CHECK(plan.count == 1 && !steps[0].related_count);
}

static void s5_move_power_loss(void)
{
    lose_power();
    memset(&s5_live_log, 0, sizeof(s5_live_log));
}

static void s5_recorded_move(void)
{
    const struct setup_object *package = &route_objects[0].primary.object;
    struct setup_stamp stamp;
    const struct setup_snapshot foreign = number(41);
    int point;

    s5_move_arrange(0);
    CHECK(start().code == EXIT_FAILED);
    s5_move_power_loss();
    CHECK(state(package) == 41 && state(&s5_new_instance) == 41);
    (void)next_run(SETUP_INTERACTIVE);
    CHECK(s5_restores == 1 && !state(package) && state(&s5_new_instance) == 12);
    s5_move_power_loss();
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);

    s5_move_arrange(0);
    CHECK(start().code == EXIT_FAILED);
    ++s5_durable_log.transaction;
    s5_move_power_loss();
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(!s5_restores && state(package) == 41 && state(&s5_new_instance) == 41);

    s5_move_arrange(1);
    CHECK(start().code == EXIT_FAILED);
    s5_move_power_loss();
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(!s5_restores && state(package) == 41 && state(&s5_new_instance) == 41);

    s5_move_arrange(0);
    CHECK(start().code == EXIT_FAILED);
    s5_move_power_loss();
    s5_cut_restore = 3;
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(state(package) == 41);
    s5_move_power_loss();
    CHECK(state(&s5_new_instance) == 41);

    s5_move_arrange(0);
    CHECK(start().code == EXIT_FAILED);
    CHECK(ports.inf.bind(&fake, &s5_foreign_instance, &foreign) == PORT_OK);
    CHECK(ports.inf.flush(&fake, &s5_foreign_instance) == PORT_OK);
    s5_extra_move = 1;
    s5_move_power_loss();
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(s5_restores == 1 && state(package) == 41 && state(&s5_new_instance) == 12 &&
          state(&s5_foreign_instance) == 41);
    s5_move_power_loss();
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_FAILED);
    CHECK(s5_restores == 1 && state(package) == 41 && state(&s5_foreign_instance) == 41);

    s5_move_arrange(0);
    CHECK(start().code == EXIT_FAILED);
    s5_move_power_loss();
    for (point = 1; point <= 2; ++point) {
        s5_cut_restore = point;
        if (!setjmp(power))
            CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_PENDING);
        s5_move_power_loss();
        CHECK(s5_restores == (unsigned)point && state(package) == 41 &&
              state(&s5_new_instance) == (point == 1 ? 41U : 12U));
    }
    s5_cut_restore = 0;
    (void)next_run(SETUP_INTERACTIVE);
    CHECK(s5_restores == 2 && !state(package) && state(&s5_new_instance) == 12);
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_DONE && !stamp.sequence);
}

static void s5_journal_schema(void)
{
    const struct setup_object *package;
    struct setup_stamp stamp;
    unsigned i;
    CHECK(SETUP_PLAN_FORMAT == 12 && SETUP_PROGRESS_FORMAT == 9 &&
          SETUP_GENERATION_FORMAT == 10);
    provider_route_fixture(1, OBJ_PACKAGE, "FIXBUS.INF");
    sys.exact_routes |= 1U << OBJ_PACKAGE;
    package = &route_objects[0].primary.object;
    if (sizeof(route_objects[0].related) / sizeof(route_objects[0].related[0]) < 6) {
        CHECK(sizeof(route_objects[0].related) / sizeof(route_objects[0].related[0]) >= 6);
        return;
    }
    memset(&s5_effects, 0, sizeof(s5_effects));
    s5_effects.primary.object = *package;
    s5_effects.primary.expected.presence = STATE_ABSENT;
    s5_effects.primary.inverse = s5_effects.primary.expected;
    s5_effects.primary.intended = route_objects[0].primary.desired;
    s5_effects.count = route_objects[0].related_count = 6;
    sys.affected_count = 1;
    sys.affected = &s5_effects;
    s5_publish = ports.inf.publish;
    ports.inf.publish = s5_publish_effects;
    ports.inf.enumerate = s5_enumerate;
    for (i = 0; i < route_objects[0].related_count; ++i) {
        struct setup_provider_image *effect = &route_objects[0].related[i];
        effect->object.kind = OBJ_VALUE;
        strcpy(effect->object.name, "SYSTEM\\ControlSet001\\Services\\FIXBUS\\Parameters");
        sprintf(effect->object.value, "Member%u", i);
        effect->desired = number(i + 1);
        effect->sharing = PROVIDER_CONTROL_SET;
        s5_effects.related[i].object = effect->object;
        s5_effects.related[i].expected.presence = STATE_ABSENT;
        s5_effects.related[i].inverse = s5_effects.related[i].expected;
        s5_effects.related[i].intended = effect->desired;
        s5_effects.related[i].track = 1;
    }
    display();
    CHECK(plan.count == 1 && steps[0].related_count == 6);
    if (plan.count != 1 || steps[0].related_count != 6)
        return;
    route_row.restart = 1;
    display();
    CHECK(start().code == EXIT_RESTART);
    lose_power();
    CHECK(setup_inspect(&apply, &work, &stamp).code == EXIT_PENDING);
    CHECK(work.saved.steps[0].related_count == 6);
    CHECK(!memcmp(&work.saved.steps[0].related[5].intended,
                  &s5_effects.related[5].intended, sizeof(struct setup_snapshot)));
    CHECK(state(&s5_effects.related[5].object) == 6);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
    lose_power();
    CHECK(installed());
    for (i = 0; i < work.inventory.count; ++i)
        if (work.inventory.entries[i].object.kind == OBJ_PACKAGE)
            break;
    CHECK(i < work.inventory.count &&
          !strcmp(work.inventory.entries[i].oem_name, "OEM41.INF"));
    CHECK(state(package) == 41);
    {
        struct setup_header header;
        unsigned char *record = storage(&durable_store, STORE_HEADER0);
        memcpy(&header, record, sizeof(header));
        CHECK(header.version == 10);
        header.version = 9;
        header.checksum = fixture_crc(&header, sizeof(header));
        memcpy(record, &header, sizeof(header));
        lose_power();
        CHECK(setup_inspect(&apply, &work, &stamp).reason == REASON_RECORD);
    }
}

static const struct setup_object shell_readme = { OBJ_SHELL, "Program Manager\\RDC WinHID", "Read Me" };
static const struct setup_object shell_startup = { OBJ_SHELL, "Program Manager\\Startup", "RDCHMON" };
static enum setup_status shell_outcome;
static setup_write ordinary_shell_write;
static unsigned shell_attempts;
static const struct setup_object shell_uninstall = {
    OBJ_SHELL, "Program Manager\\RDC WinHID", "Uninstall RDC WinHID"
};
static const struct setup_object installed_setup = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
static const struct setup_object add_remove_command = {
    OBJ_VALUE, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID", "UninstallString"
};
static const struct setup_object shell_settings = {
    OBJ_SHELL, "Program Manager\\RDC WinHID", "RDC WinHID Settings"
};
static int shell_retirement, shell_publish, reject_shell_item, shell_read_absent, shell_read_fail;
static setup_read ordinary_shell_read;
static int shell_unsettled, shell_cut, shell_cut_after_settle;
static const struct setup_snapshot *shell_settle_late;
static unsigned shell_settled, late_settled, target_writes, late_writes;
static const struct setup_object *shell_target = &shell_readme;

static enum setup_status shell_fixture_write(void *context, const struct setup_object *o,
                                            const struct setup_snapshot *value)
{
    if (strcmp(o->name, trigger_item.name))
        ++shell_attempts;
    target_writes += !strcmp(o->value, shell_target->value);
    if (shell_cut && !strcmp(o->value, shell_target->value) &&
        (value->presence == STATE_ABSENT) == shell_retirement) {
        /* Power fails after the write reaches the disk, before readback,
         * or while the request is still outstanding. */
        int outstanding = shell_cut == 2;
        shell_cut = 0;
        if (!outstanding && ordinary_shell_write(context, o, value) == PORT_OK)
            ports.shell.flush(context, o);
        longjmp(power, 1);
    }
    if (!strcmp(o->value, shell_target->value) &&
        (value->presence == STATE_ABSENT) == shell_retirement &&
        shell_outcome != PORT_OK) {
        /* A qualified port can publish the item before it reports pending. */
        if (shell_publish && (ordinary_shell_write(context, o, value) != PORT_OK ||
                              ports.shell.flush(context, o) != PORT_OK))
            return PORT_FAILURE;
        return shell_outcome;
    }
    return ordinary_shell_write(context, o, value);
}

/* A port that cannot rule out an earlier write publishing later. */
static enum setup_status shell_fixture_settle(void *context, const struct setup_object *o)
{
    if (shell_cut_after_settle && !shell_unsettled && !strcmp(o->value, shell_target->value)) {
        /* Power fails at the next barrier after this settlement. */
        shell_cut_after_settle = 0;
        cut_next_barrier = 1;
    }
    if (shell_settle_late && !strcmp(o->value, shell_target->value)) {
        /* The earlier write completes while the port settles it. */
        const struct setup_snapshot *late = shell_settle_late;
        shell_settle_late = NULL;
        late_settled = shell_settled;
        late_writes = target_writes;
        if (ordinary_shell_write(context, o, late) != PORT_OK ||
            ports.shell.flush(context, o) != PORT_OK)
            return PORT_FAILURE;
    }
    if (shell_unsettled && !strcmp(o->value, shell_target->value))
        return PORT_PENDING;
    shell_settled += !strcmp(o->value, shell_target->value);
    return PORT_OK;
}

/* An unqualified namespace can answer a read without the exact item. */
static enum setup_status shell_fixture_read(void *context, const struct setup_object *o,
                                           struct setup_snapshot *value)
{
    if (!strcmp(o->value, shell_target->value) && (shell_read_absent || shell_read_fail)) {
        memset(value, 0, sizeof(*value));
        value->presence = shell_read_fail ? STATE_UNKNOWN : STATE_ABSENT;
        return shell_read_fail ? PORT_FAILURE : PORT_OK;
    }
    return ordinary_shell_read(context, o, value);
}

static void shell_hooks(void)
{
    ordinary_shell_write = ports.shell.write;
    ports.shell.write = shell_fixture_write;
    ordinary_shell_read = ports.shell.read;
    ports.shell.read = shell_fixture_read;
    ports.shell.settle = shell_fixture_settle;
    shell_read_absent = shell_read_fail = shell_publish = reject_shell_item = shell_unsettled = 0;
    shell_cut = shell_cut_after_settle = cut_next_barrier = 0;
    shell_settle_late = NULL;
}

static struct setup_entry *observed_entry(const struct setup_object *o)
{
    unsigned i;
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == o->kind && !strcmp(live[i].object.name, o->name) &&
            !strcmp(live[i].object.value, o->value))
            return &live[i];
    return NULL;
}

static int holds_command(const struct setup_object *o, const char *command)
{
    struct setup_snapshot now;
    return ports.registry.read(&fake, o, &now) == PORT_OK && now.presence == STATE_PRESENT &&
           now.length >= strlen(command) && !memcmp(now.bytes, command, strlen(command));
}

static enum setup_status shell_fixture_qualify(void *ctx, const struct setup_step *s, int inverse)
{
    if (reject_shell_item && s->object.kind == OBJ_SHELL &&
        !strcmp(s->object.value, shell_readme.value))
        return PORT_CONFLICT;
    return qualify_fixture(ctx, s, inverse);
}

static const struct setup_entry *recorded(const struct setup_object *o)
{
    unsigned i;
    for (i = 0; i < work.inventory.count; ++i) {
        const struct setup_entry *e = &work.inventory.entries[i];
        if (e->object.kind == o->kind && !strcmp(e->object.name, o->name) &&
            !strcmp(e->object.value, o->value))
            return e;
    }
    return NULL;
}

static int shell_readme_owned(void)
{
    const struct setup_entry *e = recorded(&shell_readme);
    return e && (e->flags & ENTRY_OWNED) && e->owners == CMP_COMMON;
}

static int shell_readme_intent(void)
{
    const struct setup_entry *e = recorded(&shell_readme);
    return e && (e->flags & ENTRY_SHELL_INTENT) && e->owners == CMP_COMMON;
}

static unsigned shell_readme_step(void)
{
    unsigned i;
    for (i = 0; i < plan.count; ++i)
        if (plan.steps[i].object.kind == OBJ_SHELL &&
            !strcmp(plan.steps[i].object.name, shell_readme.name) &&
            !strcmp(plan.steps[i].object.value, shell_readme.value))
            return plan.steps[i].id;
    return 0;
}

static unsigned shell_removals;
static int fail_after_shell;
static enum setup_status reverse_outcome;

static enum setup_shell_work last_shell_work;
static int cut_in_shell;
static unsigned long last_shell_transaction, created_transaction;

static enum setup_status simple_shell_fixture(void *context, const struct setup_plan *p,
                                              enum setup_shell_work work,
                                              unsigned long transaction)
{
    enum setup_status status = shell_outcome;
    int remove = work != SHELL_LIST_CREATE;
    (void)context;
    (void)p;
    ++shell_attempts;
    shell_removals += remove != 0;
    last_shell_work = work;
    last_shell_transaction = transaction;
    if (!remove)
        created_transaction = transaction;
    if (cut_in_shell && !remove) {
        cut_in_shell = 0;
        longjmp(power, 1);
    }
    if (fail_after_shell && !remove) {
        /* The next driver write fails, so the install reverses past the list. */
        fake.fail_write = fake.writes + 1;
        fail_after_shell = 0;
        shell_outcome = reverse_outcome;
    }
    return status;
}

static int worker_present(void)
{
    static const struct setup_object worker = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
    return state(&worker) != 0;
}

static void simple_shell_rollback(void)
{
    static const enum setup_status outcomes[] = { PORT_OK, PORT_PENDING };
    struct setup_result r;
    unsigned id, mode;
    for (mode = 0; mode < 2; ++mode) {
        fixture = mode ? "simple shell rollback reports pending cleanup" :
                         "simple shell rollback removes the list";
        arrange();
        sys.simple_shell = 1;
        apply.simple_shell = simple_shell_fixture;
        shell_attempts = shell_removals = 0;
        shell_outcome = PORT_OK;
        reverse_outcome = outcomes[mode];
        fail_after_shell = 1;
        display();
        id = shell_readme_step();
        r = finish_restarts(start());
        fake.fail_write = 0;
        CHECK(r.code != EXIT_DONE && !installed() && !worker_present());
        CHECK(shell_attempts == 2 && shell_removals == 1);
        CHECK(id && id <= r.target_count &&
              r.targets[id - 1].status == (mode ? PORT_PENDING : PORT_NO_CHANGE));
        CHECK(!(r.unresolved & CMP_COMMON) == !mode);
    }

    fixture = "simple shell cancelled install keeps the list pending until reversed";
    arrange();
    sys.simple_shell = 1;
    apply.simple_shell = simple_shell_fixture;
    shell_attempts = shell_removals = 0;
    shell_outcome = PORT_OK;
    display();
    id = shell_readme_step();
    r = start();
    CHECK(r.code == EXIT_RESTART && r.restart && shell_attempts == 1);
    CHECK(ports.restart.request(&fake) == PORT_OK);
    resume.cancel = 1;
    resume.recovery_consent = CMP_PS2;
    r = next_run(SETUP_INTERACTIVE);
    resume.cancel = 0;
    CHECK(r.restart && !shell_removals);
    CHECK(id && id <= r.target_count && r.targets[id - 1].status == PORT_PENDING);
    r = finish_restarts(r);
    CHECK(shell_removals == 1 && !installed() && !worker_present());
    CHECK(id && id <= r.target_count && r.targets[id - 1].status == PORT_NO_CHANGE);

    /* A failed upgrade reverses only what its own plan added to the list. */
    fixture = "simple shell failed upgrade reverses only its additions";
    arrange();
    sys.simple_shell = 1;
    apply.simple_shell = simple_shell_fixture;
    shell_outcome = PORT_OK;
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE && installed());
    {
        unsigned long installed_by = created_transaction;
        req.operation = SETUP_UPGRADE;
        req.previous = req.selected;
        shell_attempts = shell_removals = 0;
        /* The run ends during the list work; the cancelled continuation
         * reverses the started step with the upgrade's own transaction. */
        cut_in_shell = 1;
        display();
        if (!setjmp(power))
            start();
        lose_power();
        CHECK(!cut_in_shell && shell_attempts == 1);
        resume.cancel = 1;
        resume.recovery_consent = CMP_PS2;
        r = finish_restarts(next_run(SETUP_INTERACTIVE));
        resume.cancel = 0;
        CHECK(shell_attempts == 2 && shell_removals == 1 && installed());
        CHECK(last_shell_work == SHELL_LIST_REVERSE && last_shell_transaction &&
              last_shell_transaction == created_transaction &&
              created_transaction != installed_by);
    }
}

static void simple_shell_items(void)
{
    struct setup_result r;
    unsigned id, i;
    fixture = "simple shell failure keeps drivers";
    arrange();
    sys.simple_shell = 1;
    sys.shell = SHELL_UNKNOWN;
    apply.simple_shell = simple_shell_fixture;
    shell_attempts = 0;
    shell_outcome = PORT_FAILURE;
    display();
    id = shell_readme_step();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && shell_attempts == 1 && state(&stock_port) == 4);
    CHECK(id && id <= r.target_count && r.targets[id - 1].status == PORT_FAILURE &&
          (r.unresolved & CMP_COMMON));
    CHECK(installed());
    for (i = 0; i < work.inventory.count; ++i)
        CHECK(work.inventory.entries[i].object.kind != OBJ_SHELL);

    /* NT 3.x schedules the items for the first logon: the install completes
     * with the item pending, and a later uninstall still removes the list. */
    fixture = "simple shell scheduled install completes pending";
    arrange();
    sys.simple_shell = 1;
    apply.simple_shell = simple_shell_fixture;
    shell_attempts = shell_removals = 0;
    shell_outcome = PORT_PENDING;
    display();
    id = shell_readme_step();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && shell_attempts == 1 && installed());
    CHECK(id && id <= r.target_count && r.targets[id - 1].status == PORT_PENDING &&
          (r.unresolved & CMP_COMMON));
    for (i = 0; i < work.inventory.count; ++i)
        CHECK(work.inventory.entries[i].object.kind != OBJ_SHELL);
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    shell_outcome = PORT_OK;
    display();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && shell_attempts == 2 && shell_removals == 1 &&
          last_shell_work == SHELL_LIST_REMOVE && !work.inventory.count && !worker_present());

    fixture = "simple shell success has no generation";
    arrange();
    sys.simple_shell = 1;
    apply.simple_shell = simple_shell_fixture;
    shell_attempts = 0;
    shell_outcome = PORT_OK;
    display();
    id = shell_readme_step();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && shell_attempts == 1 && installed());
    CHECK(id && id <= r.target_count && r.targets[id - 1].status == PORT_OK);
    for (i = 0; i < work.inventory.count; ++i)
        CHECK(work.inventory.entries[i].object.kind != OBJ_SHELL);

    fixture = "simple shell pending cleanup retains Setup";
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    shell_attempts = 0;
    shell_outcome = PORT_PENDING;
    display();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && shell_attempts == 1 && (r.unresolved & CMP_COMMON));
    CHECK(installed() && !req.previous);
    {
        static const struct setup_object worker = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
        CHECK(state(&worker));
    }
    shell_outcome = PORT_OK;
    display();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && shell_attempts == 2 && !(r.unresolved & CMP_COMMON));

    fixture = "simple shell kept item does not hold removal";
    arrange();
    sys.simple_shell = 1;
    apply.simple_shell = simple_shell_fixture;
    shell_outcome = PORT_OK;
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE && installed());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    shell_attempts = shell_removals = 0;
    shell_outcome = PORT_CONFLICT;
    display();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && shell_attempts == 1 && shell_removals == 1);
    CHECK((r.unresolved & CMP_COMMON) && !worker_present() && !work.inventory.count);
    for (i = 0; i < r.target_count; ++i)
        if (r.targets[i].step_id && plan.steps[r.targets[i].step_id - 1].object.kind == OBJ_SHELL)
            CHECK(r.targets[i].status == PORT_CONFLICT);

    fixture = "simple shell retirement follows the step";
    arrange();
    sys.simple_shell = 1;
    apply.simple_shell = simple_shell_fixture;
    shell_outcome = PORT_OK;
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE && installed());
    req.operation = SETUP_UPGRADE;
    req.previous = req.selected;
    req.selected = 0;
    req.purge = 0;
    shell_attempts = shell_removals = 0;
    display();
    for (id = 0, i = 0; i < plan.count; ++i)
        if (plan.steps[i].object.kind == OBJ_SHELL && plan.steps[i].retirement)
            ++id;
    CHECK(id == 1);
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && shell_attempts == 1 && shell_removals == 1);

    /* Power fails in the list work of a transaction that can only go
     * forward: the list only creates what it lacks, so it is asked again. */
    fixture = "simple shell forward-only resume repeats the list";
    arrange();
    sys.simple_shell = 1;
    apply.simple_shell = simple_shell_fixture;
    shell_attempts = shell_removals = 0;
    shell_outcome = PORT_OK;
    cut_in_shell = 1;
    display();
    if (!setjmp(power)) {
        start();
        CHECK(0);
    }
    lose_power();
    CHECK(!cut_in_shell && shell_attempts == 1);
    forward_only_cut();
    {
        unsigned long begun = created_transaction;
        r = finish_restarts(next_run(SETUP_INTERACTIVE));
        CHECK(r.code == EXIT_DONE && shell_attempts == 2 && !shell_removals && installed());
        CHECK(last_shell_work == SHELL_LIST_CREATE && created_transaction == begun);
    }
    simple_shell_rollback();
}

static void shell_items(void)
{
    unsigned mode, i, id, os;
    struct setup_result r;
    for (mode = 0; mode < 2; ++mode) {
        fixture = mode ? "shell pending" : "shell create fails";
        arrange();
        ordinary_shell_write = ports.shell.write;
        ports.shell.write = shell_fixture_write;
        shell_attempts = 0;
        shell_retirement = 0;
        shell_outcome = mode ? PORT_PENDING : PORT_FAILURE;
        display();
        id = shell_readme_step();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && shell_attempts == 4 && state(&stock_port) == 4);
        CHECK(id && id <= r.target_count && r.targets[id - 1].status == shell_outcome &&
              r.targets[id - 1].reason != REASON_NONE && (r.unresolved & CMP_COMMON));
        CHECK(installed() && !shell_readme_owned() && shell_readme_intent());
    }

    fixture = "shell exact plan";
    arrange();
    sys.exact_routes &= ~(1U << OBJ_SHELL);
    display();
    CHECK(plan.count && plan.reason != REASON_UNQUALIFIED);
    for (id = 0, i = 0; i < plan.count; ++i)
        if (plan.steps[i].object.kind == OBJ_SHELL)
            ++id;
    CHECK(id == 4);

    fixture = "shell missing on removal";
    arrange();
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE);
    CHECK(installed());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    CHECK(ports.shell.write(&fake, &shell_startup, &absent) == PORT_OK);
    CHECK(ports.shell.flush(&fake, &shell_startup) == PORT_OK);
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && !(r.unresolved & CMP_COMMON) && !state(&shell_readme));

    fixture = "shell replaced before removal";
    arrange();
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE);
    {
        struct setup_snapshot replacement = number(99);
        CHECK(ports.shell.write(&fake, &shell_readme, &replacement) == PORT_OK);
        CHECK(ports.shell.flush(&fake, &shell_readme) == PORT_OK);
    }
    CHECK(installed() && shell_readme_owned());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    id = shell_readme_step();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && state(&shell_readme) == 99 && !state(&shell_startup));
    CHECK(id && id <= r.target_count && r.targets[id - 1].status == PORT_CONFLICT &&
          r.targets[id - 1].reason == REASON_OWNER && (r.unresolved & CMP_COMMON));

    for (os = 0; os < 2; ++os) {
        fixture = os ? "shell retry entry" : "shell retirement retry";
        arrange_key_path(0);
        sys.identity = 0;
        if (os)
            sys.os = OS_NT40;
        display();
        CHECK(finish_restarts(start()).code == EXIT_DONE);
        CHECK(!!state(&add_remove_command) == (int)os);
        ordinary_shell_write = ports.shell.write;
        ports.shell.write = shell_fixture_write;
        shell_retirement = 1;
        shell_publish = 0;
        for (mode = 0; mode < 3; ++mode) {
            int held;
            shell_outcome = mode == 0 ? PORT_PENDING : mode == 1 ? PORT_FAILURE : PORT_OK;
            held = shell_outcome != PORT_OK;
            display_key_uninstall(1);
            CHECK(shell_readme_owned());
            id = shell_readme_step();
            r = finish_restarts(start());
            CHECK(r.code == EXIT_DONE && !state(&shell_startup));
            CHECK(id && id <= r.target_count && r.targets[id - 1].status == shell_outcome);
            CHECK(!!(r.unresolved & CMP_COMMON) == held);
            lose_power();
            CHECK(installed());
            CHECK(!req.previous);
            CHECK(shell_readme_owned() == held);
            CHECK(!!state(&shell_readme) == held);
            CHECK(!!state(&bootstrap_identity) == held);
            CHECK(!!state(&bootstrap_key) == held);
            CHECK(!!state(&bootstrap_parent) == held);
            /* The retry starts from the installed command and its entry. */
            CHECK(!!state(&installed_setup) == held && !!recorded(&installed_setup) == held);
            CHECK(!!state(&shell_uninstall) == held && !!recorded(&shell_uninstall) == held);
            CHECK(!!state(&add_remove_command) == (held && os) &&
                  !!recorded(&add_remove_command) == (held && os));
        }
    }

    fixture = "shell retry route order";
    arrange_key_path(0);
    sys.identity = 0;
    sys.os = OS_NT40;
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE);
    ordinary_shell_write = ports.shell.write;
    ports.shell.write = shell_fixture_write;
    shell_target = &shell_uninstall;
    shell_retirement = 1;
    for (mode = 0; mode < 2; ++mode) {
        shell_outcome = mode ? PORT_OK : PORT_PENDING;
        display_key_uninstall(1);
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && !!(r.unresolved & CMP_COMMON) == !mode);
        lose_power();
        CHECK(installed() && !state(&shell_readme));
        CHECK(!!state(&shell_uninstall) == !mode && !!state(&add_remove_command) == !mode &&
              !!recorded(&add_remove_command) == !mode && !!state(&installed_setup) == !mode);
    }
    shell_target = &shell_readme;

    fixture = "shell qualification retry";
    install_key_paths();
    apply.qualify_set = shell_fixture_qualify;
    for (mode = 0; mode < 2; ++mode) {
        reject_shell_item = !mode;
        display_key_uninstall(1);
        CHECK(shell_readme_owned());
        id = shell_readme_step();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && !state(&shell_startup));
        CHECK(id && id <= r.target_count &&
              r.targets[id - 1].status == (mode ? PORT_OK : PORT_FAILURE) &&
              r.targets[id - 1].reason != REASON_OWNER);
        CHECK(!!(r.unresolved & CMP_COMMON) == !mode);
        lose_power();
        CHECK(installed());
        CHECK(shell_readme_owned() == !mode && !!state(&shell_readme) == !mode);
        CHECK(!!state(&bootstrap_identity) == !mode && !!state(&installed_setup) == !mode);
    }
    reject_shell_item = 0;

    for (mode = 0; mode < 4; ++mode) {
        /* Published, never published, claimed by a later install, replaced. */
        fixture = "shell pending published";
        arrange();
        ordinary_shell_write = ports.shell.write;
        ports.shell.write = shell_fixture_write;
        shell_retirement = 0;
        shell_publish = mode != 1;
        shell_outcome = PORT_PENDING;
        display();
        id = shell_readme_step();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && id && r.targets[id - 1].status == PORT_PENDING);
        CHECK(r.targets[id - 1].shell_item &&
              !strcmp(r.targets[id - 1].shell_item->name, shell_readme.name) &&
              !strcmp(r.targets[id - 1].shell_item->value, shell_readme.value));
        CHECK(!!state(&shell_readme) == (mode != 1));
        lose_power();
        shell_outcome = PORT_OK;
        CHECK(installed() && !shell_readme_owned() && shell_readme_intent());
        if (mode == 2) {
            display();
            r = finish_restarts(start());
            CHECK(r.code == EXIT_DONE && !(r.unresolved & CMP_COMMON));
            CHECK(installed() && shell_readme_owned() && !shell_readme_intent());
        }
        if (mode == 3) {
            struct setup_snapshot replacement = number(99);
            CHECK(ports.shell.write(&fake, &shell_readme, &replacement) == PORT_OK);
            CHECK(ports.shell.flush(&fake, &shell_readme) == PORT_OK);
            CHECK(installed() && shell_readme_intent());
        }
        req.operation = SETUP_UNINSTALL;
        req.selected = 0;
        req.purge = 1;
        display();
        id = shell_readme_step();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && !state(&shell_startup) &&
              state(&shell_readme) == (mode == 3 ? 99U : 0U));
        CHECK(id && id <= r.target_count &&
              r.targets[id - 1].status == (mode == 3 ? PORT_CONFLICT :
                                           PORT_OK));
        CHECK(!!(r.unresolved & CMP_COMMON) == (mode == 3));
        CHECK(installed() && !recorded(&shell_readme));
    }

    fixture = "shell unqualified absent read";
    install_key_paths();
    shell_hooks();
    apply.qualify_set = shell_fixture_qualify;
    for (mode = 0; mode < 2; ++mode) {
        reject_shell_item = shell_read_absent = !mode;
        display_key_uninstall(1);
        id = shell_readme_step();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && id && id <= r.target_count &&
              r.targets[id - 1].status == (mode ? PORT_OK : PORT_FAILURE));
        reject_shell_item = shell_read_absent = 0;
        lose_power();
        CHECK(installed());
        CHECK(shell_readme_owned() == !mode && !!state(&shell_readme) == !mode);
        CHECK(!!state(&installed_setup) == !mode && !!state(&shell_uninstall) == !mode);
    }

    for (os = 0; os < 3; ++os) {
    /* The item then holds its first image, the user deleted it, or the
     * pending image publishes late. */
    fixture = "shell update retry";
    arrange();
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE);
    {
        struct setup_snapshot first, second, late;
        const struct setup_entry *e;
        struct setup_entry *seen;
        CHECK(ports.registry.read(&fake, &shell_settings, &first) == PORT_OK &&
              first.presence == STATE_PRESENT);
        shell_hooks();
        shell_target = &shell_settings;
        shell_retirement = 0;
        shell_outcome = PORT_PENDING;
        /* The NT 3.5 client name changes the Settings command. */
        sys.os = OS_NT35;
        CHECK(installed());
        display();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && (r.unresolved & CMP_COMMON));
        lose_power();
        CHECK(installed());
        e = recorded(&shell_settings);
        CHECK(e && (e->flags & ENTRY_OWNED) && (e->flags & ENTRY_SHELL_INTENT) &&
              snapshots_equal(&e->old_default, &first) && !snapshots_equal(&e->installed, &first));
        second = late = e ? e->installed : first;
        /* The route cannot read the item when applying, or when planning
         * too, and the NT 3.51 client name asks for the first command again.
         * A plan that sees the first image still writes no new command. */
        sys.os = OS_NT351;
        CHECK(installed());
        seen = observed_entry(&shell_settings);
        CHECK(seen != NULL);
        if (seen && os != 2)
            seen->live.presence = STATE_UNKNOWN;
        shell_read_fail = 1;
        display();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && (r.unresolved & CMP_COMMON));
        shell_read_fail = 0;
        lose_power();
        CHECK(installed());
        e = recorded(&shell_settings);
        CHECK(e && (e->flags & ENTRY_OWNED) && snapshots_equal(&e->old_default, &first) &&
              snapshots_equal(&e->installed, &second));
        CHECK(ports.registry.read(&fake, &shell_settings, &second) == PORT_OK &&
              snapshots_equal(&second, &first));
        if (os == 2) {
            /* A readable retry completes the recorded write, not the new
             * command, so the late publication matches what is owned. */
            shell_outcome = PORT_OK;
            display();
            r = finish_restarts(start());
            CHECK(r.code == EXIT_DONE && !(r.unresolved & CMP_COMMON));
            lose_power();
            CHECK(installed());
            e = recorded(&shell_settings);
            CHECK(e && (e->flags & ENTRY_OWNED) && !(e->flags & ENTRY_SHELL_INTENT) &&
                  snapshots_equal(&e->installed, &late));
            CHECK(ordinary_shell_write(&fake, &shell_settings, &late) == PORT_OK &&
                  ports.shell.flush(&fake, &shell_settings) == PORT_OK);
            CHECK(installed() && state(&shell_settings));
        }
        if (os == 1) {
            CHECK(ordinary_shell_write(&fake, &shell_settings, &absent) == PORT_OK &&
                  ports.shell.flush(&fake, &shell_settings) == PORT_OK);
            /* An absent read after an unseen plan is not a replacement. */
            CHECK(installed());
            seen = observed_entry(&shell_settings);
            if (seen)
                seen->live.presence = STATE_UNKNOWN;
            display();
            for (id = 0, i = 0; i < plan.count; ++i)
                if (plan.steps[i].object.kind == OBJ_SHELL &&
                    !strcmp(plan.steps[i].object.value, shell_settings.value))
                    id = plan.steps[i].id;
            r = finish_restarts(start());
            CHECK(r.code == EXIT_DONE && id && id <= r.target_count &&
                  r.targets[id - 1].status == PORT_FAILURE &&
                  r.targets[id - 1].reason != REASON_OWNER);
            lose_power();
            CHECK(installed());
            e = recorded(&shell_settings);
            CHECK(e && (e->flags & ENTRY_SHELL_INTENT) &&
                  snapshots_equal(&e->old_default, &first));
        }
        req.operation = SETUP_UNINSTALL;
        req.selected = 0;
        req.purge = 1;
        shell_outcome = PORT_OK;
        display();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && !(r.unresolved & CMP_COMMON) && !state(&shell_settings));
        CHECK(installed() && !recorded(&shell_settings));
    }
    shell_target = &shell_readme;
    }

    fixture = "shell late publication";
    arrange();
    shell_hooks();
    shell_retirement = 0;
    shell_outcome = PORT_PENDING;
    display();
    CHECK(finish_restarts(start()).code == EXIT_DONE && !state(&shell_readme));
    lose_power();
    CHECK(installed() && shell_readme_intent());
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    shell_retirement = 1;
    display();
    id = shell_readme_step();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && id && r.targets[id - 1].status == PORT_PENDING &&
          (r.unresolved & CMP_COMMON));
    lose_power();
    CHECK(installed() && shell_readme_intent());
    {
        /* An install that cannot see the item and then reads it absent does
         * not take the absence as a replacement. */
        struct setup_entry *seen = observed_entry(&shell_readme);
        CHECK(seen != NULL);
        if (seen)
            seen->live.presence = STATE_UNKNOWN;
        req.operation = SETUP_INSTALL;
        req.selected = CMP_PS2;
        req.purge = 0;
        shell_retirement = 0;
        display();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && (r.unresolved & CMP_COMMON));
        lose_power();
        CHECK(installed() && shell_readme_intent() && !state(&shell_readme));
        req.operation = SETUP_UNINSTALL;
        req.selected = 0;
        req.purge = 1;
        shell_retirement = 1;
    }
    {
        /* The port publishes the creation after the first removal attempt. */
        const struct setup_entry *e = recorded(&shell_readme);
        CHECK(e && ordinary_shell_write(&fake, &shell_readme, &e->installed) == PORT_OK &&
              ports.shell.flush(&fake, &shell_readme) == PORT_OK);
    }
    CHECK(installed() && state(&shell_readme));
    shell_outcome = PORT_OK;
    display();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && !(r.unresolved & CMP_COMMON) && !state(&shell_readme));
    CHECK(installed() && !recorded(&shell_readme));

    for (mode = 0; mode < 2; ++mode) {
        /* A completed removal write, or a foreign item, does not end a
         * pending creation until the port settles it. */
        struct setup_snapshot foreign = number(99);
        fixture = "shell unsettled removal";
        arrange();
        shell_hooks();
        shell_retirement = 0;
        shell_outcome = PORT_PENDING;
        display();
        CHECK(finish_restarts(start()).code == EXIT_DONE && !state(&shell_readme));
        lose_power();
        shell_outcome = PORT_OK;
        if (mode)
            CHECK(ordinary_shell_write(&fake, &shell_readme, &foreign) == PORT_OK &&
                  ports.shell.flush(&fake, &shell_readme) == PORT_OK);
        CHECK(installed() && shell_readme_intent());
        req.operation = SETUP_UNINSTALL;
        req.selected = 0;
        req.purge = 1;
        shell_retirement = 1;
        shell_unsettled = 1;
        display();
        id = shell_readme_step();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && id && r.targets[id - 1].status == PORT_PENDING &&
              (r.unresolved & CMP_COMMON) && state(&shell_readme) == (mode ? 99U : 0U));
        lose_power();
        CHECK(installed() && shell_readme_intent() && state(&installed_setup));
        if (!mode) {
            /* The creation publishes after the completed removal write. */
            const struct setup_entry *e = recorded(&shell_readme);
            CHECK(e && ordinary_shell_write(&fake, &shell_readme, &e->installed) == PORT_OK &&
                  ports.shell.flush(&fake, &shell_readme) == PORT_OK);
            CHECK(installed() && state(&shell_readme));
        }
        shell_unsettled = 0;
        display();
        id = shell_readme_step();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && id &&
              r.targets[id - 1].status == (mode ? PORT_CONFLICT : PORT_OK) &&
              !!(r.unresolved & CMP_COMMON) == (int)mode &&
              state(&shell_readme) == (mode ? 99U : 0U));
        CHECK(installed() && !recorded(&shell_readme));
    }

    for (mode = 0; mode < 3; ++mode) {
        /* An unresolved creation: the earlier write publishes while the port
         * settles a removal, an install replays it while the first request
         * is still outstanding, or power fails during the removal write. */
        struct setup_snapshot recorded_image;
        static const char *const names[] = {
            "shell settled during removal", "shell replay outstanding", "shell removal power cut"
        };
        const struct setup_entry *e;
        fixture = names[mode];
        arrange();
        shell_hooks();
        shell_retirement = 0;
        shell_outcome = PORT_PENDING;
        /* The creation of mode 2 has published; its removal is the write
         * that power interrupts. */
        shell_publish = mode == 2;
        display();
        CHECK(finish_restarts(start()).code == EXIT_DONE && !state(&shell_readme) == (mode != 2));
        lose_power();
        shell_publish = 0;
        shell_outcome = PORT_OK;
        CHECK(installed() && shell_readme_intent());
        e = recorded(&shell_readme);
        recorded_image = e ? e->installed : absent;
        if (mode == 1) {
            shell_unsettled = 1;
            display();
            id = shell_readme_step();
            r = finish_restarts(start());
            CHECK(r.code == EXIT_DONE && id && r.targets[id - 1].status == PORT_PENDING &&
                  (r.unresolved & CMP_COMMON) && !state(&shell_readme));
            lose_power();
            CHECK(installed() && shell_readme_intent() && !shell_readme_owned());
            shell_unsettled = 0;
            display();
            r = finish_restarts(start());
            CHECK(r.code == EXIT_DONE && !(r.unresolved & CMP_COMMON) && state(&shell_readme));
            CHECK(installed() && shell_readme_owned() && !shell_readme_intent());
            continue;
        }
        req.operation = SETUP_UNINSTALL;
        req.selected = 0;
        req.purge = 1;
        shell_retirement = 1;
        display();
        id = shell_readme_step();
        if (mode == 0) {
            shell_settle_late = &recorded_image;
            shell_settled = 0;
            target_writes = 0;
            late_writes = 1;
            r = finish_restarts(start());
            /* The creation published inside the first settlement, before the
             * port had answered it and before any removal write. */
            CHECK(!shell_settle_late && !late_settled && !late_writes);
        } else {
            /* The removal request is outstanding when power fails. */
            shell_cut = 2;
            if (!setjmp(power)) {
                finish_restarts(start());
                CHECK(0);
            }
            CHECK(!shell_cut);
            lose_power();
            shell_unsettled = 1;
            r = finish_restarts(next_run(SETUP_INTERACTIVE));
        }
        CHECK(r.code == EXIT_DONE && id && id <= r.target_count &&
              r.targets[id - 1].status != PORT_OK && (r.unresolved & CMP_COMMON));
        lose_power();
        CHECK(installed() && shell_readme_intent() && state(&installed_setup));
        if (mode == 2) {
            /* The interrupted removal takes effect late, while the port
             * still answers that it can. */
            CHECK(shell_unsettled && state(&shell_readme));
            CHECK(ordinary_shell_write(&fake, &shell_readme, &absent) == PORT_OK &&
                  ports.shell.flush(&fake, &shell_readme) == PORT_OK);
            CHECK(installed());
        }
        CHECK(!state(&shell_readme) == (mode == 2));
        shell_unsettled = 0;
        display();
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && !(r.unresolved & CMP_COMMON) && !state(&shell_readme));
        CHECK(installed() && !recorded(&shell_readme));
    }

    for (mode = 0; mode < 5; ++mode) {
        /* Power fails while an install shortcut request is outstanding, and
         * the cancelled run rolls back. The journal keeps the item until the
         * port settles it and a qualified readback confirms its removal: a
         * failed read or a pending removal keeps the rollback pending too.
         * A removal not yet on disk is flushed before the checkpoint, and a
         * route that cannot qualify proves no absence. */
        struct setup_snapshot wanted;
        static const char *const names[] = {
            "shell rollback power cut", "shell rollback unreadable", "shell rollback removal pending",
            "shell rollback not durable", "shell rollback unqualified"
        };
        fixture = names[mode];
        arrange();
        shell_hooks();
        shell_retirement = 0;
        shell_outcome = PORT_OK;
        display();
        id = shell_readme_step();
        wanted = id ? plan.steps[id - 1].intended : absent;
        shell_cut = mode == 4 ? 1 : 2;
        if (!setjmp(power)) {
            finish_restarts(start());
            CHECK(0);
        }
        CHECK(!shell_cut);
        lose_power();
        shell_unsettled = mode != 4;
        resume.cancel = 1;
        if (mode == 4) {
            /* The item is on disk; the route refuses and reads it absent. */
            CHECK(state(&shell_readme));
            apply.qualify_set = shell_fixture_qualify;
            reject_shell_item = shell_read_absent = 1;
        }
        r = next_run(SETUP_INTERACTIVE);
        for (i = 0; i < 3 && r.restart; ++i) {
            ports.restart.request(&fake);
            r = next_run(SETUP_INTERACTIVE);
        }
        CHECK(r.code == EXIT_PENDING && id && id <= r.target_count &&
              r.targets[id - 1].status == PORT_PENDING && (r.unresolved & CMP_COMMON));
        lose_power();
        reject_shell_item = shell_read_absent = 0;
        CHECK(ordinary_shell_write(&fake, &shell_readme, &wanted) == PORT_OK &&
              ports.shell.flush(&fake, &shell_readme) == PORT_OK && state(&shell_readme));
        if (mode == 3) {
            /* The shell removed the item but has not yet written it out. */
            CHECK(ordinary_shell_write(&fake, &shell_readme, &absent) == PORT_OK);
            shell_cut_after_settle = 1;
        }
        shell_unsettled = 0;
        if (mode == 1 || mode == 2) {
            shell_read_fail = mode == 1;
            shell_retirement = 1;
            shell_outcome = mode == 2 ? PORT_PENDING : PORT_OK;
            r = next_run(SETUP_INTERACTIVE);
            CHECK(r.code == EXIT_PENDING && (r.unresolved & CMP_COMMON));
            shell_read_fail = 0;
            shell_outcome = PORT_OK;
            lose_power();
            CHECK(state(&shell_readme));
        }
        if (mode == 3) {
            if (!setjmp(power)) {
                next_run(SETUP_INTERACTIVE);
                CHECK(0);
            }
            CHECK(!cut_next_barrier && !shell_cut_after_settle);
            lose_power();
        }
        r = next_run(SETUP_INTERACTIVE);
        for (i = 0; i < 3 && r.restart; ++i) {
            ports.restart.request(&fake);
            r = next_run(SETUP_INTERACTIVE);
        }
        resume.cancel = 0;
        CHECK(r.code == EXIT_FAILED && !r.restart && !state(&shell_readme));
        lose_power();
        CHECK(!state(&shell_readme));
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE &&
              !resume.displayed.sequence);
        apply.qualify_set = qualify_fixture;
    }

    {
        /* Power fails during the first removal of an owned item. */
        fixture = "shell first removal power cut";
        install_key_paths();
        shell_hooks();
        shell_retirement = 1;
        shell_outcome = PORT_OK;
        display_key_uninstall(1);
        shell_cut = 1;
        if (!setjmp(power)) {
            finish_restarts(start());
            CHECK(0);
        }
        CHECK(!shell_cut);
        lose_power();
        shell_unsettled = 1;
        r = finish_restarts(next_run(SETUP_INTERACTIVE));
        CHECK(r.code == EXIT_DONE && (r.unresolved & CMP_COMMON));
        lose_power();
        CHECK(installed() && shell_readme_owned() && state(&installed_setup));
        shell_unsettled = 0;
        display_key_uninstall(1);
        r = finish_restarts(start());
        CHECK(r.code == EXIT_DONE && !(r.unresolved & CMP_COMMON) && !state(&shell_readme));
        CHECK(installed() && !recorded(&shell_readme));
    }

    for (mode = 0; mode < 2; ++mode) {
        /* The retry runs from the retained installed Setup, which removes
         * itself at restart or stays behind for a launch from its folder. */
        struct setup_object queue = installed_setup;
        struct setup_snapshot got;
        struct setup_entry *worker;
        unsigned held, attempt;
        fixture = "shell retry through the installed Setup";
        queue.kind = OBJ_DEFERRED;
        CHECK(finish_install());
        shell_hooks();
        shell_retirement = 1;
        for (attempt = 0; attempt < 2; ++attempt) {
            held = !attempt;
            shell_outcome = held ? PORT_PENDING : PORT_OK;
            CHECK(installed());
            CHECK(holds_command(&shell_uninstall, "SETUP.EXE /uninstall"));
            worker = observed_entry(&installed_setup);
            CHECK(worker != NULL);
            if (worker)
                worker->flags |= ENTRY_LOADED;
            fake.reject_loaded = 1;
            sys.deferred_files = mode == 0;
            sys.launched_installed_setup = mode == 1;
            sys.self_remove_ready = mode == 0;
            req.operation = SETUP_UNINSTALL;
            req.selected = 0;
            req.purge = 1;
            display();
            CHECK(plan.count && (mode ? find(OBJ_FILE, installed_setup.name, "", 0) &&
                                        find(OBJ_FILE, installed_setup.name, "", 0)->action ==
                                        STEP_INVENTORY :
                                        steps[plan.count - 1].final_deferred));
            r = finish_restarts(start());
            if (!held)
                break;
            CHECK(r.code == EXIT_DONE && !r.restart && (r.unresolved & CMP_COMMON) && !r.retained);
            CHECK(ports.files.read_deferred(&fake, &queue, &got) == PORT_OK &&
                  got.presence == STATE_ABSENT && !state(&trigger_item));
            lose_power();
            CHECK(installed() && shell_readme_owned() && recorded(&installed_setup) &&
                  state(&installed_setup) && state(&shell_uninstall));
        }
        CHECK(!state(&shell_readme));
        if (mode)
            CHECK(r.code == EXIT_DONE && r.retained &&
                  !strcmp(r.retained->name, installed_setup.name));
        else
            CHECK(r.code == EXIT_DONE && !state(&installed_setup) && !state(&trigger_item));
        fake.reject_loaded = 0;
    }

    fixture = "shell foreign item";
    arrange();
    {
        struct setup_snapshot foreign = number(99);
        entry(OBJ_SHELL, shell_readme.name, shell_readme.value, foreign)->flags = ENTRY_REPLACEABLE;
        CHECK(ports.shell.write(&fake, &shell_readme, &foreign) == PORT_OK);
        CHECK(ports.shell.flush(&fake, &shell_readme) == PORT_OK);
    }
    display();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && state(&shell_readme) == 99 && (r.unresolved & CMP_COMMON));
    CHECK(installed() && !recorded(&shell_readme));
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    r = finish_restarts(start());
    CHECK(r.code == EXIT_DONE && state(&shell_readme) == 99 && !state(&shell_startup));
}

#include "ttouch.inc"

#ifndef APPLY_MAIN
#define APPLY_MAIN main                 /* tlogflow.c includes this file */
#endif
int APPLY_MAIN(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "legacy-touch")) {
        legacy_touch();
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "file-route")) {
        fixture = "interrupted_file_replace";
        interrupted_file_replace();
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "shell-items")) {
        shell_items();
        simple_shell_items();
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "agent-bad-index")) {
        fixture = "stop_cancel_bad_index";
        stop_cancel_bad_index();
        return failures != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "agent-cleanup")) {
        fixture = "upgrade_agent";
        upgrade_agent();
        arrange();
        fixture = "late_agent";
        late_agent();
        cut_after_agent();
        fixture = "undo_with_agent";
        undo_with_agent();
        fixture = "stop_pending_continues";
        stop_pending_continues();
        fixture = "stop_pending_cancelled";
        stop_pending_cancelled();
        fixture = "stop_owed_waits_for_restart";
        stop_owed_waits_for_restart();
        fixture = "stop_timeout_then_unconfirmed_exit";
        stop_timeout_then_unconfirmed_exit();
        fixture = "stop_replacement_after_close";
        stop_replacement_after_close();
        fixture = "stop_cancel_after_unconfirmed";
        stop_cancel_after_unconfirmed();
        fixture = "stop_cancel_bad_index";
        stop_cancel_bad_index();
        fixture = "stop_interrupted_after_close";
        stop_interrupted_after_close();
        fixture = "stop_unconfirmed_twice";
        stop_unconfirmed_twice();
        fixture = "leftover_setup";
        leftover_setup();
        fixture = "running_setup";
        running_setup();
        fixture = "other_loaded_setup";
        other_loaded_setup();
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "deleted-boot-token")) {
        fixture = "split_deferred_boot";
        split_deferred_boot();
        fixture = "deferred_reversal";
        deferred_reversal();
        fixture = "self_removal";
        self_removal();
        fixture = "legacy_token_boundary";
        legacy_token_boundary();
        fixture = "legacy_deferred_retirement";
        legacy_deferred_retirement();
        fixture = "legacy_staged_deferred";
        legacy_staged_deferred();
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
    fixture = "s5_recorded_move";
    s5_recorded_move();
    fixture = "s5_journal_schema";
    s5_journal_schema();
    fixture = "s5_discovery_preview";
    s5_discovery_preview();
    fixture = "s5_redetection_residual";
    s5_redetection_residual();
    fixture = "s5_redetection_after_boot";
    s5_redetection_after_boot();
    fixture = "s5_redetection_on_inverse";
    s5_redetection_on_inverse();
    if (argc == 2 && !strcmp(argv[1], "s5-schema"))
        return failures != 0;
    if (argc == 2 && !strcmp(argv[1], "registration-inverse")) {
        fixture = "provider_registration_inverse_cuts";
        provider_registration_cuts(1);
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
#ifdef REAL_FILE_FIXTURE
    if (argc == 2 && !strcmp(argv[1], "real-file-route")) {
        fixture = "real_file_route";
        real_file_route();
        real_file_deletion(0);
        real_file_deletion(1);
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
#endif
#ifdef REAL_FINISH_FIXTURE
    if (argc == 2 && !strcmp(argv[1], "calibration-finish")) {
        fixture = "queued_finish_progress";
        queued_finish_progress();
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
#endif
    if (argc == 2 && !strcmp(argv[1], "retirement")) {
        fixture = "provider_retirement_cuts";
        provider_retirement_cuts();
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
    fixture = "provider_review_payloads";
    provider_review_payloads();
    fixture = "provider_review_guards";
    provider_review_guards();
    fixture = "provider_review_incomplete_hooks";
    provider_review_incomplete_hooks();
    fixture = "provider_review_preparation";
    provider_review_preparation();
    fixture = "provider_cross_record_pending";
    provider_cross_record_pending();
    fixture = "provider_record_discovery";
    provider_record_discovery();
    provider_bootstrap_cut();
    fixture = "provider_plan_only_bootstrap";
    provider_plan_only_bootstrap();
    fixture = "provider_owner_escape";
    provider_owner_escape();
    fixture = "provider_durable_cuts";
    provider_durable_cuts();
    fixture = "provider_zero_progress";
    provider_zero_progress();
    fixture = "provider_path_aliases";
    provider_path_aliases();
    fixture = "provider_cleanup_final_reference";
    provider_cleanup_final_reference();
    fixture = "provider_reload_membership";
    provider_reload_membership();
    fixture = "provider_late_child_status";
    provider_late_child_status();
    fixture = "provider_conflicting_rules";
    provider_conflicting_rules();
    fixture = "provider_apply_membership";
    provider_apply_membership();
    fixture = "provider_reload_held_row";
    provider_reload_held_row();
    fixture = "provider_independent_cleanup";
    provider_independent_cleanup();
    fixture = "cleanup_owner_capacity";
    cleanup_owner_capacity();
    fixture = "provider_claim_dependency";
    provider_claim_dependency();
    fixture = "provider_verified_images";
    provider_verified_images();
    fixture = "provider_cancel_pending_delete";
    provider_cancel_pending_delete();
    fixture = "provider_uninstall_membership";
    provider_uninstall_membership();
    fixture = "provider_unexpected_prompt";
    provider_unexpected_prompt();
    fixture = "provider_runtime_predicates";
    provider_runtime_predicates();
    fixture = "provider_saved_uninstall_original";
    provider_saved_uninstall_original();
    fixture = "provider_fresh_predicates";
    provider_fresh_predicates();
    fixture = "provider_requires_peer_port";
    provider_requires_peer_port();
    fixture = "provider_owner_bits";
    provider_owner_bits();
    fixture = "provider_disabled_platnt";
    provider_disabled_platnt();
    fixture = "provider_pairing";
    provider_pairing();
    fixture = "provider_closed_rules";
    provider_closed_rules();
    fixture = "provider_forbidden_effects";
    provider_forbidden_effects();
    fixture = "provider_unattended_refusal";
    provider_unattended_refusal();
    fixture = "provider_guard_refusal";
    provider_guard_refusal();
    fixture = "provider_registration_commit_order";
    provider_registration_commit_order();
    fixture = "provider_registration_children";
    provider_registration_children();
    fixture = "provider_scm_lifecycle";
    provider_scm_lifecycle();
    fixture = "provider_shared_package";
    provider_shared_package();
    fixture = "provider_package_association";
    provider_package_association();
    fixture = "provider_wdm_missing_controller";
    provider_wdm_missing_controller();
    fixture = "provider_boot_readback";
    provider_boot_readback();
    fixture = "legacy_token_boundary";
    legacy_token_boundary();
    fixture = "inf_apply_effective_callback";
    inf_apply_effective_callback();
    fixture = "provider_cleanup_claim";
    provider_cleanup_claim(CLEANUP_MATCH);
    fixture = "provider_claim_stale";
    provider_cleanup_claim(CLEANUP_STALE);
    fixture = "provider_claim_reinstall";
    provider_cleanup_claim(CLEANUP_REINSTALL);
    if (argc == 2 && !strcmp(argv[1], "provider")) {
        printf("%u checks, %u failures\n", checks, failures);
        return failures != 0;
    }
    fixture = "admission";
    admission();
    fixture = "apply_lifecycle";
    apply_lifecycle();
    fixture = "reversal";
    reversal();
    fixture = "foreign_and_slots";
    foreign_and_slots();
    fixture = "damaged_or_failed";
    damaged_or_failed();
    fixture = "admission_boundaries";
    admission_boundaries();
    fixture = "unqualified_trigger";
    unqualified_trigger();
    fixture = "reversal_logon";
    reversal_logon();
    fixture = "continuation";
    continuation();
    fixture = "deferred_and_retained";
    deferred_and_retained();
    fixture = "purge_retired";
    purge_retired();
    fixture = "retain_calibration_pair";
    retain_calibration_pair();
    fixture = "staged_and_preexisting";
    staged_and_preexisting();
    fixture = "unlink_durability";
    unlink_durability();
    fixture = "held_file_write";
    held_file_write();
    fixture = "undo_restarts_end";
    undo_restarts_end();
    fixture = "lost_copy_release";
    lost_copy_release();
    fixture = "unlink_waits_for_reader";
    unlink_waits_for_reader();
    fixture = "key_path_inverse";
    key_path_inverse();
    fixture = "key_path_commit";
    key_path_commit();
    fixture = "key_path_purge";
    key_path_uninstall(1, 0);
    fixture = "key_path_replaced_on_purge";
    key_path_uninstall(1, 1);
    fixture = "key_path_retention";
    key_path_uninstall(0, 0);
    fixture = "identity_key_path";
    identity_key_path();
    fixture = "group_effects";
    group_effects();
    fixture = "agent_recovery";
    agent_recovery();
    fixture = "independent_components";
    independent_components();
    fixture = "committed_defaults";
    committed_defaults();
    fixture = "competing_owner";
    competing_owner();
    fixture = "absent_i2c_handback";
    absent_i2c_handback();
    fixture = "reverse_only_booted_range";
    reverse_only_booted_range();
    fixture = "input_owners";
    input_owners();
    fixture = "journal_capacity";
    journal_capacity();
    fixture = "early_boot";
    early_boot();
    fixture = "self_removal";
    self_removal();
    fixture = "durable_gates";
    durable_gates();
    fixture = "progress_version";
    progress_version();
    fixture = "legacy_finish_progress";
    legacy_finish_progress();
    fixture = "historical_pending_progress";
    historical_pending_progress();
    fixture = "malformed_historical_progress";
    malformed_historical_progress();
    fixture = "premerge_progress";
    premerge_progress();
    fixture = "calibration_progress";
    calibration_progress();
    fixture = "queued_finish_progress";
    queued_finish_progress();
    fixture = "cut_arrange";
    cut_arrange();
    fixture = "record_tears";
    record_tears();
    fixture = "last_known_good";
    last_known_good();
    fixture = "retirement_gate";
    retirement_gate();
    fixture = "deferred_retirement_retry";
    deferred_retirement_retry();
    fixture = "legacy_deferred_retirement";
    legacy_deferred_retirement();
    fixture = "legacy_staged_deferred";
    legacy_staged_deferred();
    fixture = "deferred_queue_failure";
    deferred_queue_failure();
    fixture = "fake_platform_edges";
    fake_platform_edges();
    fixture = "interrupted_file_replace";
    interrupted_file_replace();
    fixture = "first_progress_tear";
    first_progress_tear();
    fixture = "record_validation";
    record_validation();
    fixture = "inventory_membership";
    inventory_membership();
    fixture = "early_inverse_boot";
    early_inverse_boot();
    fixture = "split_deferred_boot";
    split_deferred_boot();
    fixture = "torn_publication";
    torn_publication();
    fixture = "held_service";
    held_service();
    fixture = "unattended_scm";
    unattended_scm();
    fixture = "deferred_reversal";
    deferred_reversal();
    if (argc == 1) {
        fixture = "provider_retirement_cuts";
        provider_retirement_cuts();
        fixture = "provider_registration_cuts";
        provider_registration_cuts(0);
        fixture = "provider_registration_inverse_cuts";
        provider_registration_cuts(1);
        fixture = "key_creation_cuts";
        key_creation_cuts(1);
        fixture = "key_creation_continue";
        key_creation_cuts(0);
        fixture = "key_purge_cuts";
        key_purge_cuts();
        fixture = "interruptions";
        interruptions();
        fixture = "reverse_intent_boot";
        reverse_intent_boot();
        puts("3 SMBus reverse reboot cuts");
        fixture = "later_cuts";
        later_cuts(0, &upgrade_events);
        later_cuts(1, &removal_events);
        later_cuts(2, &recovery_events);
        later_cuts(3, &publication_events);
        later_cuts(4, &reverse_boot_events);
        later_cuts(5, &removal_start_events);
        later_cuts(6, &deferred_events);
        printf("%u removal preparation, %u deferred apply power cuts\n",
               removal_start_events, deferred_events);
        printf("%u upgrade, %u removal, %u reversal, %u publication, %u reverse boot power cuts\n",
               upgrade_events, removal_events, recovery_events, publication_events, reverse_boot_events);
    }
    printf("%u checks, %u failures\n", checks, failures);
    return failures != 0;
}
