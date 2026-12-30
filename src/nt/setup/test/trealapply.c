/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "../setupreal.h"
#include "../setupargs.h"
#include "fakesys.h"

static struct real_system real;
static struct setup_ports ports;
static struct setup_apply_port apply;
static struct setup_system facts;
static struct setup_request request;
static struct setup_plan plan;
static struct setup_workspace work;
static struct setup_step steps[SETUP_LIMIT];
static struct fake_system fake;
static unsigned locks, failures;
static int corrupt_source, monitor_on;
/* Stops of a monitor that was running. */
static unsigned monitor_stops;
/* Writes of the monitor's file, and those made while it ran. */
static unsigned monitor_writes, monitor_overwrites;
/* The removal from the package, finished first by the installed copy. A
 * running program cannot delete its own file: the file port moves it aside
 * (tfileswap). 2 is the planted fault of a port that cannot. */
static int media_removal, installed_runs;
/* The logon run is cut by a restart at its nth store or system write. Every
 * seventh point keeps the run short; 1 takes them all. */
#ifndef LOGON_CUT_STRIDE
#define LOGON_CUT_STRIDE 7
#endif
static unsigned logon_cut, logon_events;
static int logon_whole;
static jmp_buf logon_jump;

static void logon_observe(enum fake_call call, const struct setup_object *o)
{
    (void)o;
    if ((call == FAKE_WRITE || call == FAKE_FLUSH) && ++logon_events == logon_cut)
        longjmp(logon_jump, 1);
}
static setup_write fixture_replace;
static setup_checked_write fixture_replace_checked;

static int own_image(const struct setup_object *o, const struct setup_snapshot *to)
{
    return media_removal == 2 && installed_runs && to->presence == STATE_ABSENT && o->kind == OBJ_FILE &&
           !strcmp(o->name, "RDCHID\\SETUP.EXE");
}

static void watch_monitor_file(const struct setup_object *o)
{
    if (o->kind != OBJ_FILE || strcmp(o->name, "RDCHID\\RDCHMON.EXE"))
        return;
    ++monitor_writes;
    if (monitor_on)
        ++monitor_overwrites;
}

static enum setup_status replace_running(void *ctx, const struct setup_object *o,
                                         const struct setup_snapshot *to)
{
    watch_monitor_file(o);
    return own_image(o, to) ? PORT_PENDING : fixture_replace(ctx, o, to);
}

static enum setup_status replace_checked_running(void *ctx, const struct setup_object *o,
                                                 const struct setup_snapshot *to,
                                                 const struct setup_snapshot *before)
{
    watch_monitor_file(o);
    return own_image(o, to) ? PORT_PENDING : fixture_replace_checked(ctx, o, to, before);
}
static setup_read read_private, live_service;
static setup_write write_private, configure_service;

static const struct setup_object related = { OBJ_VALUE, "Services\\Fixture", "Collateral" };
static const struct setup_snapshot missing = { STATE_ABSENT, 0, 0, { 0 } };
static const struct setup_snapshot collateral = { STATE_PRESENT, SETUP_DWORD, 4, { 7 } };

#define CHECK_AS(x, description) do { if (!(x)) { ++failures; printf("FAIL line %u: %s\n", (unsigned)__LINE__, description); } } while (0)
#define CHECK(x) CHECK_AS(x, #x)

/* Stopped once, and its file written, never while it ran. */
static void check_monitor_stopped(void)
{
    CHECK_AS(!monitor_on && monitor_stops == 1, "the monitor is stopped once");
    CHECK_AS(monitor_writes && !monitor_overwrites, "the monitor's file is written only while it does not run");
}

/* The same at the end of a removal, with the file gone. */
static void check_monitor_removed(void)
{
    static const struct setup_object file = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    struct setup_snapshot now;
    check_monitor_stopped();
    CHECK_AS(ports.files.inspect(ports.context, &file, &now) == PORT_OK && now.presence == STATE_ABSENT,
             "the removal takes the monitor's file");
}

static enum setup_status calibration_store(int enter);
static enum setup_status core_status = PORT_OK, admission_status = PORT_OK, store_status = PORT_OK;
static char lock_order[16];

static void lock_event(const char *event)
{
    if (strlen(lock_order) < sizeof(lock_order) - 1)
        strcat(lock_order, event);
}

enum setup_status real_lock(void *ctx)
{
    (void)ctx;
    ++locks;
    lock_event("C");
    return core_status;
}

void real_unlock(void *ctx)
{
    (void)ctx;
    lock_event("c");
}

/* The serial port facts of tfacts.c: COM links, and BOOT.INI on D: and C:. */
static int port_facts;
static DWORD boot_denied;              /* the error of a missing file on C: */
static const char *boot_text[3];       /* D:, C: and E: */
static DWORD boot_drives = 0x1C;
static unsigned boot_file, boot_at;

static DWORD WINAPI port_query(LPCSTR com, LPSTR target, DWORD size)
{
    if (strcmp(com, "COM1") || size < 16)
        return 0;
    strcpy(target, "\\Device\\Serial0");
    return 16;
}

void *real_resolve(const char *module, const char *name, enum setup_os floor)
{
    (void)module;
    (void)floor;
    if (port_facts && !strcmp(name, "QueryDosDeviceA"))
        return (void *)port_query;
    return NULL;
}

static unsigned char records[STORE_HIDI_ROOT + 1][sizeof(struct setup_saved_plan)];
static unsigned record_sizes[STORE_HIDI_ROOT + 1], record_writes;
static int cut_before_intent, discovery;
static unsigned enumerations, closed_enumerations;

/* An unavailable route must refuse before invoking lower initializers. */
static unsigned initialized;

void real_zero(void *bytes, unsigned size)
{
    memset(bytes, 0, size);
}

/* A recorded machine takes the fake lower ports through the same calls. */
static int recorded;
static void fill_recorded(struct real_system *, struct setup_registry_port *,
                          struct setup_services_port *, struct setup_files_port *,
                          struct setup_shell_port *, struct setup_restart_port *,
                          struct setup_ports *, struct setup_apply_port *);

#define FILL(name, type, arguments) \
    void name(struct real_system *system, struct type *port) \
    { \
        (void)system; \
        (void)port; \
        ++initialized; \
        if (recorded) \
            fill_recorded arguments; \
    }
FILL(real_fill_registry, setup_registry_port, (system, port, NULL, NULL, NULL, NULL, NULL, NULL))
FILL(real_fill_services, setup_services_port, (system, NULL, port, NULL, NULL, NULL, NULL, NULL))
FILL(real_fill_files, setup_files_port, (system, NULL, NULL, port, NULL, NULL, NULL, NULL))
FILL(real_fill_stores, setup_apply_port, (system, NULL, NULL, NULL, NULL, NULL, NULL, port))
FILL(real_fill_shell, setup_shell_port, (system, NULL, NULL, NULL, port, NULL, NULL, NULL))
FILL(real_fill_trigger, setup_apply_port, (system, NULL, NULL, NULL, NULL, NULL, NULL, NULL))
FILL(real_fill_restart, setup_restart_port, (system, NULL, NULL, NULL, NULL, port, NULL, NULL))
FILL(real_fill_agent, setup_ports, (system, NULL, NULL, NULL, NULL, NULL, port, NULL))
#undef FILL

void real_registry_backups(struct real_system *system, const struct real_registry_backups *backup)
{
    (void)system;
    (void)backup;
    ++initialized;
}

static enum setup_status read_store(void *ctx, enum setup_store slot, void *out, unsigned size)
{
    (void)ctx;
    if (!record_sizes[slot])
        return PORT_NO_CHANGE;
    if (record_sizes[slot] != size)
        return PORT_CONFLICT;
    memcpy(out, records[slot], size);
    return PORT_OK;
}

static enum setup_status write_fixture_store(void *ctx, enum setup_store slot, const void *in, unsigned size)
{
    (void)ctx;
    if (size > sizeof(records[slot]) ||
        (cut_before_intent && (slot == STORE_PROGRESS0 || slot == STORE_PROGRESS1)))
        return PORT_FAILURE;
    ++record_writes;
    memcpy(records[slot], in, size);
    record_sizes[slot] = size;
    return PORT_OK;
}

static enum setup_status flush_store(void *ctx, enum setup_store slot)
{
    (void)ctx;
    (void)slot;
    return PORT_OK;
}

static enum setup_status erase_store(void *ctx, enum setup_store slot)
{
    (void)ctx;
    record_sizes[slot] = 0;
    return PORT_OK;
}

static enum setup_status barrier(void *ctx)
{
    (void)ctx;
    return fake_barrier(&fake);
}

static enum setup_status save_image(void *ctx, const struct setup_step *step)
{
    (void)ctx;
    (void)step;
    return PORT_OK;
}

static enum setup_status verify_image(void *ctx, const struct setup_object *o,
                                       const struct setup_snapshot *s)
{
    (void)ctx;
    (void)o;
    (void)s;
    return PORT_OK;
}

static unsigned long identity(void *ctx)
{
    (void)ctx;
    return 123;
}

/* The restart port reads the port maps through the registry port itself. */
enum setup_status real_registry_enumerate(void *ctx, const struct setup_object *o,
                                          unsigned index, struct setup_entry *e)
{
    (void)ctx;
    return ports.registry.enumerate(ports.context, o, index, e);
}

/* porthost.c is not part of this program. */
void real_fill_host(struct real_system *s) { (void)s; }

/* Named by portscm.c for its own registry readings, which the fake replaces. */
enum setup_status real_registry_read(void *ctx, const struct setup_object *o,
                                     struct setup_snapshot *value)
{
    (void)ctx;
    return ports.registry.read(ports.context, o, value);
}

enum setup_status real_registry_flush(void *ctx, const struct setup_object *o)
{
    (void)ctx;
    return ports.registry.flush(ports.context, o);
}

static enum setup_status source(void *ctx, const struct setup_object *o, const char *path,
                                const unsigned char *digest, struct setup_snapshot *s)
{
    (void)ctx;
    (void)o;
    (void)path;
    s->presence = STATE_PRESENT;
    s->type = SETUP_BACKUP;
    s->length = 32;
    memcpy(s->bytes, digest, 32);
    return PORT_OK;
}

static enum setup_status pending_boot(void *ctx, unsigned long *boot, unsigned long *control)
{
    (void)ctx; (void)boot; (void)control;
    return PORT_PENDING;
}

static enum setup_status failing_boot(void *ctx, unsigned long *boot, unsigned long *control)
{
    (void)ctx;
    (void)boot;
    (void)control;
    return PORT_FAILURE;
}

static unsigned boot_preparations;
static enum setup_status prepare_boot_result;

static enum setup_status prepare_boot(void *ctx)
{
    (void)ctx;
    lock_event("B");
    ++boot_preparations;
    return prepare_boot_result;
}

static unsigned flags(const char *name)
{
    unsigned i;
    for (i = 0; i < facts.entry_count; ++i)
        if (facts.entries[i].object.kind == OBJ_FILE && !strcmp(facts.entries[i].object.name, name))
            return facts.entries[i].flags;
    return ~0U;
}

/* What Windows starts for the stored uninstall command: the request is read
 * from its text, and the folder of the program it names is Setup's own. */
static int start_stored_command(void)
{
    static struct setup_args args;
    const char *command = NULL;
    char path[SETUP_ROOT], *leaf;
    unsigned i, n;
    for (i = 0; i < facts.entry_count; ++i)
        if (facts.entries[i].object.kind == OBJ_VALUE &&
            !strcmp(facts.entries[i].object.value, "UninstallString") &&
            facts.entries[i].live.presence == STATE_PRESENT)
            command = (const char *)facts.entries[i].live.bytes;
    if (!command || !setup_parse_args(command, SETUP_NT34, 0, &args))
        return 0;
    for (n = 0; command[n] && command[n] != ' '; ++n)
        ;
    /* The registry port writes the full path; the core knows its own name. */
    if (n + strlen(real.install_dir) + 2 > sizeof(path))
        return 0;
    sprintf(path, "%s\\%.*s", real.install_dir, (int)n, command);
    leaf = strrchr(path, '\\');
    *leaf = 0;
    strcpy(real.package_dir, path);
    if (strcmp(leaf + 1, "SETUP.EXE") || !setup_select(&args, facts.recorded_components, 1))
        return 0;
    request = args.request;
    return 1;
}

static void access(void *ctx, struct setup_system *s)
{
    (void)ctx;
    s->administrator = s->elevated = s->native_view = 1;
}

static enum setup_status owners(void *ctx, struct setup_system *s)
{
    (void)ctx;
    s->stock_ports = s->stock_guard = s->class_safe = s->stock_files = 1;
    s->class_restore_safe = CMP_PS2;
    s->agent_stop_ready = 1;
    s->agent_running = monitor_on;
    return PORT_OK;
}

static enum setup_status agent_fixture(void *ctx, const struct setup_object *o,
                                       const struct setup_snapshot *image,
                                       const struct setup_snapshot *from,
                                       const struct setup_snapshot *to)
{
    (void)ctx;
    (void)o;
    CHECK(image->presence == STATE_PRESENT);
    CHECK(to->presence == STATE_ABSENT);
    CHECK(from->presence == STATE_PRESENT);
    /* The monitor is asked for again before its file is written. As the
     * real port, a stop of one that does not run has nothing to do. */
    if (monitor_on)
        ++monitor_stops;
    monitor_on = 0;
    return PORT_OK;
}

static enum setup_status owner_guard(void *ctx, const struct setup_step *step, int inverse)
{
    (void)ctx;
    (void)step;
    (void)inverse;
    return PORT_OK;
}

static int grouped(const struct setup_object *o)
{
    return o->kind == OBJ_SERVICE && !strcmp(o->name, "RDCPS2");
}

static enum setup_status fixture_effects(void *ctx, const struct setup_step *step, int inverse,
                                 struct setup_affected *set)
{
    if (step->object.kind == OBJ_VALUE)
        return ports.registry.describe_keys(ctx, step, inverse, set);
    if (grouped(&step->object)) {
        set->count = 1;
        set->related[0].object = related;
        set->related[0].expected = step->expected.presence == STATE_PRESENT ? collateral : missing;
        set->related[0].intended = step->intended.presence == STATE_PRESENT ? collateral : missing;
        set->related[0].inverse = set->related[0].expected;
    }
    return PORT_OK;
}

static enum setup_status affected_service(void *ctx, const struct setup_object *o,
                                           unsigned index, struct setup_entry *e)
{
    if (index || !grouped(o))
        return PORT_NO_CHANGE;
    e->object = related;
    return ports.registry.read(ctx, &related, &e->live);
}

static enum setup_status configure_group(void *ctx, const struct setup_object *o,
                                         const struct setup_snapshot *value)
{
    enum setup_status status = configure_service(ctx, o, value);
    if (status == PORT_OK && grouped(o))
        status = ports.registry.write(ctx, &related, value->presence == STATE_PRESENT ?
                                      &collateral : &missing);
    return status;
}

static enum setup_status restore_group(void *ctx, const struct setup_step *step)
{
    struct setup_snapshot primary, effect;
    if (!grouped(&step->object) || step->related_count != 1 ||
        ports.services.configuration(ctx, &step->object, &primary) != PORT_OK ||
        ports.registry.read(ctx, &related, &effect) != PORT_OK)
        return PORT_FAILURE;
    if ((memcmp(&primary, &step->intended, sizeof(primary)) &&
         memcmp(&primary, &step->inverse, sizeof(primary))) ||
        (memcmp(&effect, &step->related[0].intended, sizeof(effect)) &&
         memcmp(&effect, &step->related[0].inverse, sizeof(effect))))
        return PORT_CONFLICT;
    return configure_group(ctx, &step->object, &step->inverse);
}

static enum setup_status private_read(void *ctx, const struct setup_object *o,
                                       struct setup_snapshot *value)
{
    enum setup_status status = read_private(ctx, o, value);
    if (status == PORT_OK && value->presence == STATE_PRESENT && corrupt_source &&
        !strcmp(o->name, "SOURCE2"))
        value->bytes[value->length - 1] ^= 1;
    return status;
}

static enum setup_status private_write(void *ctx, const struct setup_object *o,
                                        const struct setup_snapshot *value)
{
    enum setup_status status = write_private(ctx, o, value);
    if (status == PORT_OK)
        status = ports.files.flush_file(ctx, o);
    if (status == PORT_OK)
        status = ports.files.flush_namespace(ctx, o);
    return status;
}

static enum setup_status running_fixture(void *ctx, const struct setup_object *o,
                                         struct setup_snapshot *value)
{
    if (grouped(o)) {
        static const struct setup_snapshot running = { STATE_PRESENT, SETUP_DWORD, 4, { 4 } };
        *value = running;
        return PORT_OK;
    }
    return live_service(ctx, o, value);
}

static enum setup_status load_fixture(void *ctx, const struct setup_object *o, int *loaded)
{
    (void)ctx;
    *loaded = !strcmp(o->name, "RDCHID\\RDCHMON.EXE");
    return PORT_OK;
}

static void fixture(void)
{
    static const struct setup_object readme = { OBJ_FILE, "RDCHID\\README.TXT", "" };
    static const struct setup_object setup = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
    static const struct setup_object svc = { OBJ_SERVICE, "RDCPS2", "" };
    static const struct setup_object driver = { OBJ_FILE, "System32\\Drivers\\RDCPS2.SYS", "" };
    static const struct setup_object monitor = { OBJ_FILE, "RDCHID\\RDCHMON.EXE", "" };
    static const char scm_data[] = "\1\1\1RDCPS2\0Base\0\\SystemRoot\\System32\\Drivers\\RDCPS2.SYS\0\0";
    static const struct setup_snapshot file = { STATE_PRESENT, SETUP_BACKUP, 1, { 17 } };
    enum setup_family family;
    struct setup_ports excluded_ports;
    struct setup_apply_port excluded_apply;
    struct setup_step step;
    struct setup_snapshot config;
    setup_read original_live;
    enum setup_status boot_status;
    enum setup_status (*read_boot)(void *, unsigned long *, unsigned long *);
    fake_ports(&fake, &ports);
    fake.boot = fake.control_set = 1;
    real.os = OS_NT40;
    real.os_major = 4;
    real.arch = ARCH_X86;
    real.shell = SHELL_PROGRAM_MANAGER;
    real.fs = FS_NTFS;
    strcpy(real.system_root, "C:\\WINNT");
    strcpy(real.install_dir, "C:\\WINNT\\RDCHID");
    strcpy(real.package_dir, real.install_dir);
    real.request = &request;
    real.fact_exact_routes = (1U << OBJ_FILE) | (1U << OBJ_VALUE) |
                             (1U << OBJ_START) | (1U << OBJ_SHELL);
    apply.read = read_store;
    apply.write = write_fixture_store;
    apply.flush = flush_store;
    apply.erase = erase_store;
    apply.barrier = barrier;
    apply.save = save_image;
    apply.image = verify_image;
    apply.new_identity = identity;
    real.source_snapshot = source;
    real.fact_access = access;
    real.fact_owners = owners;
    real.fact_owner_guard = owner_guard;
    real.fact_exact_routes |= 1U << OBJ_SERVICE;
    real_fill_apply_core(&real, &apply, &ports);
    plan.steps = steps;
    plan.capacity = SETUP_LIMIT;
    for (family = SETUP_NT_X86; family <= SETUP_NT_X64; ++family) {
        real.family = request.family = family;
        CHECK(real_ports(&real, &excluded_ports, &excluded_apply) == REASON_UNQUALIFIED);
        CHECK(!initialized && !excluded_ports.context && !excluded_apply.write);
        CHECK(excluded_apply.calibration_scope == (CMP_HIDI | CMP_SERIAL));
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_FAMILY);
        CHECK(!locks && !fake.calls && !fake.writes);
    }
    real.family = request.family = SETUP_NT34;
    request.operation = SETUP_INSTALL;
    request.mode = SETUP_INTERACTIVE;
    request.selected = CMP_PS2;
    read_boot = ports.restart.boot;
    ports.restart.boot = pending_boot;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_PENDING);
    ports.restart.boot = NULL;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_NO_CHANGE);
    ports.restart.boot = failing_boot;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_FAILURE);
    ports.restart.boot = read_boot;
    ports.restart.prepare_boot = prepare_boot;
    boot_preparations = 0;
    prepare_boot_result = PORT_PENDING;
    lock_order[0] = 0;
    boot_status = real_gather_facts(&real, &ports, &facts);
    CHECK_AS(boot_status == PORT_PENDING && boot_preparations == 1 &&
             !facts.boot && !strcmp(lock_order, "CBc"),
             "APPLY waits for boot preparation before facts");
    request.mode = SETUP_PREVIEW;
    boot_status = real_gather_facts(&real, &ports, &facts);
    CHECK_AS(boot_status == PORT_OK && facts.boot == fake.boot && boot_preparations == 1,
             "preview gathers facts without boot preparation");
    request.mode = SETUP_INTERACTIVE;
    ports.restart.prepare_boot = NULL;
    CHECK(ports.files.replace(ports.context, &readme, &file) == PORT_OK);
    CHECK(ports.files.replace(ports.context, &setup, &file) == PORT_OK);
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    CHECK(facts.entry_count > 0);
    CHECK(!(flags(readme.name) & ENTRY_LOADED));
    CHECK(flags(setup.name) & ENTRY_LOADED);
    CHECK(facts.launched_installed_setup);
    real.other_launch_image = 1;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    CHECK(!facts.launched_installed_setup && !(flags(setup.name) & ENTRY_LOADED));
    real.other_launch_image = 0;
    CHECK(!facts.deferred_files);
    memset(&config, 0, sizeof(config));
    config.presence = STATE_PRESENT;
    config.type = SETUP_SERVICE_DATA;
    config.length = sizeof(scm_data);
    memcpy(config.bytes, scm_data, config.length);
    CHECK(ports.services.configure(ports.context, &svc, &config) == PORT_OK);
    CHECK(ports.files.replace(ports.context, &driver, &file) == PORT_OK);
    CHECK(ports.files.replace(ports.context, &monitor, &file) == PORT_OK);
    original_live = live_service = ports.services.live;
    ports.services.live = running_fixture;
    real.fact_file_load = load_fixture;
    real.fact_deferred_files = 1;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    CHECK(facts.deferred_files);
    CHECK(flags(driver.name) & ENTRY_LOADED);
    CHECK(flags(monitor.name) & ENTRY_LOADED);
    CHECK(!(flags(readme.name) & ENTRY_LOADED));
    ports.services.live = original_live;
    real.fact_deferred_files = 0;
    real.fact_file_load = NULL;

    memset(&step, 0, sizeof(step));
    step.expected = step.inverse = step.intended = file;
    step.action = STEP_WRITE;
    step.object = readme;
    CHECK(apply.lock(apply.context) == PORT_OK);
    CHECK(apply.qualify_set(apply.context, &step, 0) == PORT_OK);
    fake.fail_read = fake.reads + 1;
    CHECK(apply.guard(apply.context, &step, 0) == PORT_FAILURE);
    fake.fail_read = 0;
    ++fake.boot;
    CHECK(apply.guard(apply.context, &step, 0) == PORT_CONFLICT);
    --fake.boot;
    ports.restart.boot = failing_boot;
    CHECK(apply.guard(apply.context, &step, 0) == PORT_FAILURE);
    ports.restart.boot = read_boot;
    /* The next mutation can find the gate held after a child ran. */
    real.calibration_store_lock = calibration_store;
    store_status = PORT_CONFLICT;
    lock_order[0] = 0;
    CHECK(apply.guard(apply.context, &step, 1) == PORT_CONFLICT && !strcmp(lock_order, "S"));
    store_status = PORT_OK;
    CHECK(apply.guard(apply.context, &step, 1) == PORT_OK);
    apply.unlock(apply.context);
    real.calibration_store_lock = NULL;
}

static struct setup_result apply_displayed(void)
{
    struct setup_decision decision;
    memset(&decision, 0, sizeof(decision));
    decision.displayed = &plan;
    decision.plan_digest = setup_plan_digest(&plan);
    decision.request = plan.request;
    decision.observation = plan.observation;
    decision.generation = plan.generation;
    decision.selected = plan.selected;
    decision.consent = plan.consent;
    decision.accepted = 1;
    return setup_apply(&apply, &work, &plan, &decision);
}

static void partial_related(const struct setup_step *step)
{
    struct setup_snapshot found;
    struct setup_snapshot foreign = collateral;
    foreign.bytes[0] = 8;
    CHECK(apply.lock(apply.context) == PORT_OK);
    CHECK(ports.registry.write(ports.context, &related, &foreign) == PORT_OK);
    CHECK(apply.undo_partial(apply.context, step) == PORT_CONFLICT);
    CHECK(ports.registry.read(ports.context, &related, &found) == PORT_OK);
    CHECK(!memcmp(&foreign, &found, sizeof(found)));
    CHECK(ports.registry.write(ports.context, &related, &collateral) == PORT_OK);
    CHECK(apply.undo_partial(apply.context, step) == PORT_OK);
    CHECK(ports.registry.read(ports.context, &related, &found) == PORT_OK);
    CHECK(found.presence == STATE_ABSENT);
    apply.unlock(apply.context);
}

static enum setup_status inf_fixture_effects(void *ctx, const struct setup_step *step,
                                             int inverse, struct setup_affected *set)
{
    (void)ctx;
    (void)inverse;
    (void)step;
    set->count = 1;
    set->related[0].object = related;
    set->related[0].expected = set->related[0].inverse = missing;
    set->related[0].intended = collateral;
    return PORT_OK;
}

static enum setup_status inf_fixture_members(void *ctx, const struct setup_object *o,
                                             unsigned index, struct setup_entry *e)
{
    if (o->kind != OBJ_PACKAGE || index)
        return PORT_NO_CHANGE;
    e->object = related;
    return ports.registry.read(ctx, &related, &e->live);
}

static enum setup_status inf_fixture_undo(void *ctx, const struct setup_step *step)
{
    struct setup_snapshot live;
    if (ports.registry.read(ctx, &related, &live) != PORT_OK)
        return PORT_FAILURE;
    if (memcmp(&live, &collateral, sizeof(live)))
        return PORT_CONFLICT;
    return ports.registry.write(ctx, &related, &step->related[0].inverse);
}

static void s5_effects_inverse(void)
{
    struct setup_step step;
    memset(&step, 0, sizeof(step));
    step.object.kind = OBJ_PACKAGE;
    strcpy(step.object.name, "fixture.inf");
    step.expected = step.inverse = missing;
    step.intended = collateral;
    step.action = STEP_WRITE;
    step.related_count = 1;
    step.related[0].object = related;
    step.related[0].expected = step.related[0].inverse = missing;
    step.related[0].intended = collateral;
    real.fact_exact_routes |= 1U << OBJ_PACKAGE;
    real.fact_effects = inf_fixture_effects;
    real.fact_undo = inf_fixture_undo;
    ports.inf.enumerate = inf_fixture_members;
    ports.registry.write(ports.context, &related, &missing);
    CHECK(apply.lock(apply.context) == PORT_OK);
    CHECK(apply.qualify_set(apply.context, &step, 0) == PORT_OK);
    step.related[0].intended.bytes[0] ^= 1;
    CHECK(apply.qualify_set(apply.context, &step, 0) == PORT_CONFLICT);
    CHECK(apply.guard(apply.context, &step, 0) == PORT_CONFLICT);
    CHECK(apply.guard(apply.context, &step, 1) == PORT_CONFLICT);
    step.related[0].intended = collateral;
    CHECK(apply.guard(apply.context, &step, 0) == PORT_OK);
    CHECK(apply.guard(apply.context, &step, 1) == PORT_OK);
    apply.unlock(apply.context);
    partial_related(&step);
}

static DWORD WINAPI record_attributes(LPCSTR path)
{
    if (discovery && (!strcmp(path, "C:\\WINNT\\RDCHID\\Record") ||
        !strcmp(path, "C:\\WINNT\\RDCPLAT") || !strcmp(path, "C:\\WINNT\\RDCPLAT\\Setup") ||
        !strcmp(path, "C:\\WINNT\\RDCPLAT\\Setup\\FIXTURE")))
        return FILE_ATTRIBUTE_DIRECTORY;
    return GetFileAttributesA(path);
}

/* Optional leaves listed for the WinHID record directory. */
static const char *record_leaves[3];
static unsigned record_leaf_next;

static HANDLE WINAPI record_first(LPCSTR pattern, LPWIN32_FIND_DATAA entry)
{
    if (!discovery)
        return FindFirstFileA(pattern, entry);
    ++enumerations;
    memset(entry, 0, sizeof(*entry));
    record_leaf_next = 0;
    if (!strcmp(pattern, "C:\\WINNT\\RDCHID\\Record\\*")) {
        strcpy(entry->cFileName, record_leaves[0] ? record_leaves[0] : "PLAN.BIN");
        record_leaf_next = record_leaves[0] != NULL;
    } else if (!strcmp(pattern, "C:\\WINNT\\RDCPLAT\\Setup\\*")) {
        strcpy(entry->cFileName, "FIXTURE");
        entry->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
    } else {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    return (HANDLE)1;
}

static BOOL WINAPI record_next(HANDLE handle, LPWIN32_FIND_DATAA entry)
{
    if (!discovery)
        return FindNextFileA(handle, entry);
    if (record_leaf_next && record_leaf_next < 3 && record_leaves[record_leaf_next]) {
        memset(entry, 0, sizeof(*entry));
        strcpy(entry->cFileName, record_leaves[record_leaf_next++]);
        return TRUE;
    }
    SetLastError(ERROR_NO_MORE_FILES);
    return FALSE;
}

static BOOL WINAPI record_close(HANDLE handle)
{
    if (!discovery)
        return FindClose(handle);
    ++closed_enumerations;
    return TRUE;
}

static HANDLE WINAPI boot_create(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                 DWORD how, DWORD flags, HANDLE template_)
{
    if (!port_facts || strcmp(path + 1, ":\\BOOT.INI"))
        return CreateFileA(path, access, share, sa, how, flags, template_);
    boot_file = path[0] == 'C' ? 1 : path[0] == 'D' ? 0 : 2;
    boot_at = 0;
    if (boot_text[boot_file])
        return (HANDLE)3;
    SetLastError(boot_denied && boot_file == 1 ? boot_denied : ERROR_FILE_NOT_FOUND);
    return INVALID_HANDLE_VALUE;
}

static BOOL WINAPI boot_read(HANDLE h, LPVOID out, DWORD size, LPDWORD got, LPOVERLAPPED overlapped)
{
    if (h != (HANDLE)3)
        return ReadFile(h, out, size, got, overlapped);
    *got = size && boot_text[boot_file][boot_at];
    if (*got)
        *(char *)out = boot_text[boot_file][boot_at++];
    return TRUE;
}

static DWORD WINAPI boot_logical(void)
{
    return port_facts ? boot_drives : GetLogicalDrives();
}

/* C: to E: are fixed, F: is not. */
static UINT WINAPI boot_drive(LPCSTR root)
{
    return !port_facts ? GetDriveTypeA(root) : root[0] < 'F' ? DRIVE_FIXED : DRIVE_REMOTE;
}

static BOOL WINAPI boot_close(HANDLE h)
{
    return h == (HANDLE)3 || CloseHandle(h);
}

#define CreateFileA boot_create
#define ReadFile boot_read
#define GetLogicalDrives boot_logical
#define GetDriveTypeA boot_drive
#define CloseHandle boot_close
#define GetFileAttributesA record_attributes
#define FindFirstFileA record_first
#define FindNextFileA record_next
#define FindClose record_close
#ifndef TEST_FACTS_SOURCE
#define TEST_FACTS_SOURCE "../setupfacts.c"
#endif
static int fixture_pending;

static struct setup_result inspect_fixture(const struct setup_apply_port *port,
                                           struct setup_workspace *workspace,
                                           struct setup_stamp *stamp)
{
    struct setup_result result = setup_inspect(port, workspace, stamp);
    if (fixture_pending && result.code == EXIT_DONE)
        stamp->sequence = 1;
    return result;
}

#define setup_inspect inspect_fixture
#include TEST_FACTS_SOURCE
#undef setup_inspect
#undef CloseHandle
#undef ReadFile
#undef CreateFileA
#undef FindClose
#undef FindNextFileA
#undef FindFirstFileA
#undef GetFileAttributesA

static setup_read fixture_registry_read;
static enum setup_status read_peer_identity(void *ctx, const struct setup_object *o,
                                            struct setup_snapshot *snapshot)
{
    (void)ctx;
    return fixture_registry_read(&fake, o, snapshot);
}

static void plan_only_discovery(void)
{
    struct real_system other = real;
    struct setup_resume resume;
    struct setup_result result;
    char owner[SETUP_PROVIDER_ID];
    cut_before_intent = 1;
    result = apply_displayed();
    cut_before_intent = 0;
    CHECK(result.code == EXIT_FAILED);
    CHECK(record_sizes[STORE_PLAN] && !record_sizes[STORE_PROGRESS0] && !record_sizes[STORE_PROGRESS1]);
    CHECK(real_provider_record(&other, "FIXTURE"));
    discovery = 1;
    fixture_registry_read = ports.registry.read;
    ports.registry.read = read_peer_identity;
    enumerations = closed_enumerations = 0;
    CHECK(apply.peer_record(&other, &facts, owner) == PORT_PENDING);
    CHECK(!strcmp(owner, "WINHID") && enumerations >= 2 && closed_enumerations == 2);
    ports.registry.read = fixture_registry_read;
    discovery = 0;
    memset(&resume, 0, sizeof(resume));
    CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
    resume.operation = SETUP_INSTALL;
    resume.mode = SETUP_INTERACTIVE;
    resume.accepted = resume.cancel = 1;
    CHECK(setup_continue(&apply, &work, &resume).reason == REASON_RECOVERY);
    CHECK(!record_sizes[STORE_PLAN]);
}

static void fixture_select(const char *, unsigned long);
static void lkg_drop_service(const char *);
static struct setup_result lkg_continue_with(const struct setup_object *, enum setup_status,
                                             struct setup_resume *);

/* A shell list left by a reversed install is not driver journal content,
 * so the core census without an identity still passes. */
static void shell_list_census(void)
{
    static const char record_dir[] = "C:\\WINNT\\RDCHID\\Record";
    struct setup_object id;
    struct setup_snapshot absent_value;
    discovery = 1;
    record_leaves[0] = "SHELL0.BIN";
    record_leaves[1] = "SHELL1.BIN";
    CHECK_AS(record_contents(record_dir) == 0, "shell list is not journal content");
    record_leaves[2] = "PLAN.BIN";
    CHECK(record_contents(record_dir) == 1);
    record_leaves[2] = "OTHER.BIN";
    CHECK(record_contents(record_dir) == -1);
    /* The temporaries of a record write that power cut. */
    record_leaves[0] = "RDC1F.TMP";
    record_leaves[1] = "0000001A.BA$";
    record_leaves[2] = "0000001A.RP$";
    CHECK_AS(record_contents(record_dir) == 0, "a cut record write is not journal content");
    record_leaves[2] = "PLAN.BIN";
    CHECK(record_contents(record_dir) == 1);
    record_leaves[2] = "RDCX.TMP";
    CHECK(record_contents(record_dir) == -1);
    record_leaves[2] = "RDC12345.TMP";
    CHECK(record_contents(record_dir) == -1);
    record_leaves[0] = "SHELL0.BIN";
    record_leaves[1] = record_leaves[2] = NULL;
    CHECK(setup_record_identity("", &id));
    CHECK(ports.registry.read(ports.context, &id, &absent_value) == PORT_OK &&
          absent_value.presence == STATE_ABSENT);
    memset(record_sizes, 0, sizeof(record_sizes));
    fixture_registry_read = ports.registry.read;
    ports.registry.read = read_peer_identity;
    CHECK_AS(inspect_peer(&real, "", &facts, &work) == PORT_OK,
             "core census passes a leftover shell list");
    ports.registry.read = fixture_registry_read;
    record_leaves[0] = NULL;
    discovery = 0;
}

static unsigned simple_calls, simple_removals, simple_reversals;
/* The list the fixture's shell writer holds, and the outcome of a reverse. */
static int simple_list_left;
static enum setup_status simple_reverse_status = PORT_OK;

static enum setup_status simple_shell_fixture(void *ctx, const struct setup_plan *p,
                                              enum setup_shell_work work,
                                              unsigned long transaction)
{
    (void)ctx;
    (void)p;
    (void)transaction;
    ++simple_calls;
    simple_removals += work != SHELL_LIST_CREATE;
    simple_reversals += work == SHELL_LIST_REVERSE;
    if (work == SHELL_LIST_CREATE)
        simple_list_left = 1;
    else if (work == SHELL_LIST_REMOVE || simple_reverse_status == PORT_OK)
        simple_list_left = 0;
    if (work == SHELL_LIST_REVERSE)
        return simple_reverse_status;
    return PORT_OK;
}

/* As real_fill_trigger on NT 3.1 to 4.0: the early-NT shell list replaces
 * the exact shell item writes, so no shell item enters the inventory. */
static void legacy_apply_core(void)
{
    real_fill_apply_core(&real, &apply, &ports);
    apply.simple_shell = simple_shell_fixture;
}

static void legacy_install(const char *package, const char *upgrade, enum setup_os os, int lkg)
{
    static const struct setup_object stock = { OBJ_START, "i8042prt", "" };
    static const struct setup_object params = { OBJ_KEY, "Services\\RDCPS2\\Parameters", "" };
    static const struct setup_snapshot start = { STATE_PRESENT, SETUP_DWORD, 4, { 3 } };
    struct setup_result result;
    struct setup_resume resume;
    unsigned i, kinds = 0;
    unsigned routes = real.fact_exact_routes;
    int readme_update = 0, group_seen = 0, queue_seen = 0;
    int deferred = os >= OS_NT35;
    memset(&fake, 0, sizeof(fake));
    memset(record_sizes, 0, sizeof(record_sizes));
    memset(&request, 0, sizeof(request));
    real.os = os;
    real.os_major = os == OS_NT40 ? 4 : 3;
    request.family = SETUP_NT34;
    request.operation = SETUP_INSTALL;
    request.mode = SETUP_INTERACTIVE;
    fake_ports(&fake, &ports);
    fake.boot = fake.control_set = 1;
    read_private = ports.files.read_private;
    write_private = ports.files.write_private;
    ports.files.read_private = private_read;
    ports.files.write_private = private_write;
    configure_service = ports.services.configure;
    ports.services.configure = configure_group;
    ports.services.affected = affected_service;
    ports.agent_state = agent_fixture;
    real.fact_effects = fixture_effects;
    real.fact_undo = restore_group;
    fake.key_paths = 1;
    CHECK(ports.registry.write(ports.context, &params, &start) == PORT_OK);
    CHECK(ports.registry.flush(ports.context, &params) == PORT_OK);
    CHECK(ports.services.configure(ports.context, &stock, &start) == PORT_OK);
    CHECK(ports.services.flush_hive(ports.context, &stock) == PORT_OK);
    strcpy(real.package_dir, package);
    apply.write = write_fixture_store;
    legacy_apply_core();
    fake.input_ok = 1;
    fake.stock_input_ok = 1;
    request.selected = CMP_PS2;
    if (lkg == 2)
        real.fact_exact_routes &= ~(1U << OBJ_SHELL);
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    /* Later version rows read the shell items through their exact route. */
    real.fact_exact_routes = routes;
    setup_plan(&facts, &request, &plan);
    if (lkg == 2) {
        CHECK(plan.count && plan.reason != REASON_UNQUALIFIED);
        for (i = 0; i < plan.count; ++i)
            if (plan.steps[i].object.kind == OBJ_SHELL)
                ++kinds;
        CHECK(kinds == 4);
        return;
    }
    CHECK(plan.selected == CMP_PS2 && plan.count && facts.affected_count);
    CHECK(facts.identity_keys && facts.identity_keys->count == 2 &&
          !strcmp(facts.identity_keys->related[0].object.name, "Software\\RDC") &&
          !strcmp(facts.identity_keys->related[1].object.name, "Software\\RDC\\WinHid"));
    if (!plan.count)
        return;
    for (i = 0; i < plan.count; ++i)
        if (grouped(&plan.steps[i].object) && plan.steps[i].related_count == 1)
            group_seen = 1;
    CHECK(group_seen);
    for (i = 0; i < facts.affected_count; ++i)
        kinds |= 1U << facts.affected[i].primary.object.kind;
    CHECK(kinds & (1U << OBJ_VALUE));
    CHECK(kinds & (1U << OBJ_FILE));
    CHECK(kinds & (1U << OBJ_SHELL));
    for (i = 0; i < plan.count; ++i)
        if (plan.steps[i].object.kind == OBJ_SHELL && !plan.steps[i].retirement) {
            unsigned k;
            for (k = 0; k < facts.entry_count &&
                 !same_object(&facts.entries[k].object, &plan.steps[i].object); ++k)
                ;
            CHECK_AS(k < facts.entry_count, "facts observe the planned shell items");
        }
    for (i = 0; i < plan.count; ++i)
        if (grouped(&plan.steps[i].object) && plan.steps[i].expected.presence == STATE_ABSENT) {
            partial_related(&plan.steps[i]);
            break;
        }
    if (os == OS_NT31)
        plan_only_discovery();
    simple_calls = simple_removals = simple_reversals = 0;
    simple_list_left = 0;
    simple_reverse_status = lkg == 1 ? PORT_PENDING : PORT_OK;
    result = apply_displayed();
    CHECK(result.code == EXIT_RESTART && record_writes && fake.writes);
    CHECK_AS(simple_calls == 1 && !simple_removals, "install schedules the simple shell list once");
    CHECK(work.saved.bootstrap.related_count == 2);
    if (result.code != EXIT_RESTART)
        return;
    if (lkg) {
        struct setup_object service = object(OBJ_SERVICE, "RDCPS2", "");
        struct setup_snapshot value;
        unsigned restarts;
        for (i = 0; i < fake.count; ++i)
            if (same_object(&fake.slots[i].object, &service))
                fake.slots[i].durable = missing;
        if (lkg == 2)
            lkg_drop_service("i8042prt");
        else {
            /* The selected set predates the stand-down. */
            CHECK(ports.services.configure(ports.context, &stock, &start) == PORT_OK);
            CHECK(ports.services.flush_hive(ports.context, &stock) == PORT_OK);
        }
        fake.control_set = 2;
        fixture_select("Current", 2);
        fixture_select("Default", 2);
        fixture_select("LastKnownGood", 3);
        fixture_select("Failed", 1);
        CHECK(ports.restart.request(&fake) == PORT_OK);
        memset(&resume, 0, sizeof(resume));
        resume.operation = SETUP_INSTALL;
        resume.mode = SETUP_INTERACTIVE;
        resume.accepted = 1;
        resume.recovery_consent = CMP_PS2;
        result = setup_inspect(&apply, &work, &resume.displayed);
        CHECK(result.code == EXIT_PENDING);
        if (result.code != EXIT_PENDING)
            return;
        restarts = fake.restarts;
        result = setup_continue(&apply, &work, &resume);
        for (i = 0; result.restart && i < 2; ++i) {
            CHECK(ports.restart.request(&fake) == PORT_OK);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            if (!i && (lkg == 3 || lkg == 4)) {
                /* At the inverse boot the service key read decides whether
                 * the registration is on its inverse side. */
                static const struct setup_object root = { OBJ_KEY, "Services\\RDCPS2", "" };
                unsigned writes = record_writes, calls = fake.verify_calls;
                result = lkg_continue_with(&root, lkg == 3 ? PORT_PENDING : PORT_FAILURE, &resume);
                /* An unreadable key decides before stock input is verified. */
                CHECK_AS(fake.verify_calls == calls,
                         lkg == 3 ? "LKG reverse boot reads a pending service key before input verification" :
                                    "LKG reverse boot reads a failed service key before input verification");
                CHECK_AS(!result.restart && record_writes == writes && record_sizes[STORE_PLAN] &&
                         (lkg == 3 ? result.code == EXIT_PENDING && result.reason == REASON_PENDING :
                                     result.code == EXIT_FAILED && result.reason == REASON_RECOVERY) &&
                         setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING,
                         lkg == 3 ? "LKG reverse boot holds on a pending key read" :
                                    "LKG reverse boot holds on a failed key read");
            }
            result = setup_continue(&apply, &work, &resume);
        }
        if (lkg == 2) {
            CHECK_AS(!result.restart && result.code != EXIT_DONE && record_sizes[STORE_PLAN] &&
                     setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING &&
                     read_live(&ports, &stock, &value) == PORT_OK && value.presence == STATE_ABSENT,
                     "LKG requires the previous owner's recorded state");
            return;
        }
        CHECK_AS(fake.restarts > restarts && fake.last_verify == VERIFY_STOCK_INPUT && fake.boot_stock,
                 "LKG verifies the stock handback after the inverse boot");
        CHECK_AS(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE &&
                 read_live(&ports, &stock, &value) == PORT_OK &&
                 value.presence == STATE_PRESENT && value.bytes[0] == 3,
                 "LKG recovers an SCM service and stock Start");
        /* A pending reverse leaves its shell list: the census of the record
         * directory, which then holds only the list, still passes. A
         * completed reverse leaves nothing. */
        CHECK_AS(simple_removals == 1 && simple_reversals == 1 && !record_sizes[STORE_PLAN] &&
                 simple_list_left == (simple_reverse_status == PORT_PENDING),
                 "rollback leaves only the shell list");
        if (simple_list_left) {
            discovery = 1;
            record_leaves[0] = "SHELL1.BIN";
            fixture_registry_read = ports.registry.read;
            ports.registry.read = read_peer_identity;
            CHECK_AS(inspect_peer(&real, "", &facts, &work) == PORT_OK,
                     "census after a rollback passes the shell list");
            ports.registry.read = fixture_registry_read;
            record_leaves[0] = NULL;
            discovery = 0;
        }
        simple_reverse_status = PORT_OK;
        return;
    }
    strcpy(real.package_dir, real.install_dir);
    apply.write = write_fixture_store;
    legacy_apply_core();
    CHECK(apply.lock(apply.context) == PORT_OK);
    corrupt_source = 1;
    CHECK(apply.revalidate(apply.context, &plan, 0) == PORT_CONFLICT);
    corrupt_source = 0;
    CHECK(apply.revalidate(apply.context, &plan, 0) == PORT_OK);
    apply.unlock(apply.context);
    CHECK(ports.restart.request(ports.context) == PORT_OK);
    memset(&resume, 0, sizeof(resume));
    result = setup_inspect(&apply, &work, &resume.displayed);
    CHECK(result.code == EXIT_PENDING);
    resume.operation = SETUP_INSTALL;
    resume.mode = SETUP_INTERACTIVE;
    resume.accepted = 1;
    result = setup_continue(&apply, &work, &resume);
    CHECK(result.code == EXIT_DONE);

    if (media_removal) {
        /* The removal from the package, on NT 4.0. */
        fixture_replace = ports.files.replace;
        fixture_replace_checked = ports.files.replace_checked;
        if (fixture_replace)
            ports.files.replace = replace_running;
        if (fixture_replace_checked)
            ports.files.replace_checked = replace_checked_running;
        strcpy(real.package_dir, package);
        apply.write = write_fixture_store;
        legacy_apply_core();
        monitor_on = 1;
        monitor_stops = monitor_writes = monitor_overwrites = 0;
        real.fact_file_load = load_fixture;
        request.operation = SETUP_UNINSTALL;
        request.selected = 0;
        request.previous = CMP_PS2;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK_AS(plan.removed == CMP_PS2 && plan.count && !plan.blocked, "media removal planned");
        result = apply_displayed();
        CHECK_AS(result.code == EXIT_RESTART, "media removal asks for its restart");
        CHECK(ports.restart.request(ports.context) == PORT_OK);
        /* RunOnce starts the installed copy. The fixture's check of the
         * input passes with a user only; a guest passes it by itself. */
        installed_runs = 1;
        strcpy(real.package_dir, real.install_dir);
        apply.write = write_fixture_store;
        legacy_apply_core();
        memset(&resume, 0, sizeof(resume));
        result = setup_inspect(&apply, &work, &resume.displayed);
        resume.operation = SETUP_UNINSTALL;
        resume.mode = SETUP_INTERACTIVE;
        resume.accepted = 1;
        if (logon_cut) {
            logon_events = 0;
            /* A flush of a key writes the whole hive. */
            fake.hive_flush = 1;
            fake.observe = logon_observe;
            if (!setjmp(logon_jump)) {
                result = setup_continue(&apply, &work, &resume);
                logon_whole = 1;
            } else {
                apply.unlock(apply.context);
            }
            fake.observe = NULL;
            installed_runs = 0;
            CHECK(ports.restart.request(ports.context) == PORT_OK);
            /* Setup from the package finishes the recorded removal. */
            strcpy(real.package_dir, package);
            apply.write = write_fixture_store;
            legacy_apply_core();
            for (i = 0; i < 4; ++i) {
                result = setup_inspect(&apply, &work, &resume.displayed);
                if (!resume.displayed.sequence)
                    break;
                resume.operation = SETUP_UNINSTALL;
                resume.mode = SETUP_INTERACTIVE;
                resume.accepted = 1;
                result = setup_continue(&apply, &work, &resume);
                CHECK_AS(result.code == EXIT_DONE || result.code == EXIT_RESTART,
                         "Setup from the package goes on with the removal");
                if (result.code == EXIT_RESTART)
                    CHECK(ports.restart.request(ports.context) == PORT_OK);
            }
            result = setup_inspect(&apply, &work, &resume.displayed);
            CHECK_AS(result.code == EXIT_DONE && !resume.displayed.sequence,
                     "the cut removal ends");
            CHECK(ports.restart.request(ports.context) == PORT_OK);
            CHECK_AS(fake.boot_stock && !fake.boot_rdc, "the stock input driver starts");
            check_monitor_removed();
            real.fact_file_load = NULL;
            request.operation = SETUP_INSTALL;
            request.selected = CMP_PS2;
            request.previous = 0;
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
            request.previous = facts.recorded_components;
            setup_plan(&facts, &request, &plan);
            result = apply_displayed();
            CHECK_AS(result.code == EXIT_RESTART, "installs again after the cut");
            CHECK(ports.restart.request(ports.context) == PORT_OK);
            result = setup_inspect(&apply, &work, &resume.displayed);
            if (resume.displayed.sequence) {
                resume.operation = SETUP_INSTALL;
                resume.mode = SETUP_INTERACTIVE;
                resume.accepted = 1;
                result = setup_continue(&apply, &work, &resume);
                CHECK_AS(result.code == EXIT_DONE, "the installation ends");
            }
            CHECK_AS(fake.boot_rdc && !fake.boot_stock, "the installed driver starts");
            return;
        }
        result = setup_continue(&apply, &work, &resume);
        CHECK_AS((result.code == EXIT_DONE) == (media_removal == 1),
                 "the installed copy ends the removal at logon");
        /* The package's Setup is run again, while the logon run still shows
         * its result and so still runs. */
        strcpy(real.package_dir, package);
        apply.write = write_fixture_store;
        legacy_apply_core();
        result = setup_inspect(&apply, &work, &resume.displayed);
        if (resume.displayed.sequence)
            result = setup_continue(&apply, &work, &resume);
        CHECK_AS((result.code == EXIT_DONE && setup_inspect(&apply, &work, &resume.displayed).code ==
                  EXIT_DONE && !resume.displayed.sequence) == (media_removal == 1),
                 "the removal is over beside the open logon run");
        /* The logon run is closed. */
        installed_runs = 0;
        result = setup_inspect(&apply, &work, &resume.displayed);
        if (resume.displayed.sequence) {
            result = setup_continue(&apply, &work, &resume);
            CHECK_AS(result.code == EXIT_DONE, "the removal ends once nothing runs");
        }
        check_monitor_removed();
        real.fact_file_load = NULL;
        request.operation = SETUP_INSTALL;
        request.selected = CMP_PS2;
        request.previous = 0;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        request.previous = facts.recorded_components;
        setup_plan(&facts, &request, &plan);
        result = apply_displayed();
        CHECK_AS(result.code == EXIT_RESTART, "installs again");
        return;
    }
    if (!upgrade)
        return;
    strcpy(real.package_dir, upgrade);
    apply.write = write_fixture_store;
    legacy_apply_core();
    request.operation = SETUP_UPGRADE;
    real.fact_deferred_files = deferred;
    if (deferred)
        ports.services.live = running_fixture;
    request.previous = 0;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    CHECK(facts.record_present && facts.recorded_components == request.selected);
    CHECK(!facts.exact_routes && !facts.affected_count);
    request.previous = facts.recorded_components;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    CHECK(!facts.exact_routes && facts.affected_count);
    setup_plan(&facts, &request, &plan);
    for (i = 0; i < plan.count; ++i) {
        const struct setup_step *step = &plan.steps[i];
        if (step->object.kind == OBJ_FILE && !strcmp(step->object.name, "RDCHID\\README.TXT")) {
            readme_update = 1;
            CHECK(step->action == STEP_WRITE);
        }
        if (step->action == STEP_DEFER_FILE && !strcmp(step->object.name, "System32\\Drivers\\RDCPS2.SYS")) {
            queue_seen = 1;
            CHECK(step->related_count == 1);
            CHECK(step->related[0].expected.presence == STATE_ABSENT);
        }
    }
    CHECK(readme_update);
    CHECK(queue_seen == deferred);
    result = apply_displayed();
    if (deferred) {
        CHECK(result.code == EXIT_RESTART);
        CHECK(ports.restart.request(ports.context) == PORT_OK);
        strcpy(real.package_dir, real.install_dir);
        apply.write = write_fixture_store;
        legacy_apply_core();
        result = setup_inspect(&apply, &work, &resume.displayed);
        CHECK(result.code == EXIT_PENDING);
        resume.operation = SETUP_UPGRADE;
        result = setup_continue(&apply, &work, &resume);
    }
    CHECK(result.code == EXIT_DONE);

    ports.services.live = live_service;
    real.fact_deferred_files = 0;
    strcpy(real.package_dir, upgrade);
    apply.write = write_fixture_store;
    legacy_apply_core();
    fixture_replace = ports.files.replace;
    fixture_replace_checked = ports.files.replace_checked;
    if (fixture_replace)
        ports.files.replace = replace_running;
    if (fixture_replace_checked)
        ports.files.replace_checked = replace_checked_running;
    monitor_on = 1;
    monitor_stops = monitor_writes = monitor_overwrites = 0;
    real.fact_file_load = load_fixture;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    CHECK(!facts.launched_installed_setup);
    if (os == OS_NT40) {
        /* The stored command alone starts the removal: a new Setup opens
         * its ports and finds from its folder that it is the installed one. */
        CHECK(start_stored_command() && request.operation == SETUP_UNINSTALL && !request.selected &&
              !request.purge);
        apply.write = write_fixture_store;
        legacy_apply_core();
    } else {
        /* These have no Add/Remove entry. */
        request.operation = SETUP_UNINSTALL;
        request.selected = 0;
    }
    request.purge = 1;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    CHECK_AS(facts.launched_installed_setup == (os == OS_NT40),
             "stored command starts the installed Setup");
    setup_plan(&facts, &request, &plan);
    CHECK(plan.removed == CMP_PS2 && plan.count && !plan.blocked);
    for (i = 0; i < plan.count && strcmp(plan.steps[i].object.name, "RDCHID\\SETUP.EXE"); ++i)
        ;
    CHECK_AS(i < plan.count && plan.steps[i].action == STEP_WRITE,
             "the installed Setup that runs is removed too");
    simple_calls = simple_removals = simple_reversals = 0;
    result = apply_displayed();
    CHECK(result.code == EXIT_RESTART);
    if (result.code != EXIT_RESTART)
        return;
    CHECK(ports.restart.request(ports.context) == PORT_OK);
    result = setup_inspect(&apply, &work, &resume.displayed);
    CHECK(result.code == EXIT_PENDING);
    resume.operation = SETUP_UNINSTALL;
    result = setup_continue(&apply, &work, &resume);
    CHECK(result.code == EXIT_DONE);
    CHECK_AS(simple_calls == 1 && simple_removals == 1 && !simple_reversals,
             "uninstall removes the simple shell list once");
    check_monitor_stopped();
    real.fact_file_load = NULL;
}

#define TEST_REAL_FACTS
#include "tfacts.c"

static const struct setup_object platform_start = { OBJ_START, "plathidi", "" };
static const struct setup_object rdc_config = { OBJ_SERVICE, "RDCHIDI", "" };
static const struct setup_object rdc_file = { OBJ_FILE, "System32\\Drivers\\RDCHIDI.SYS", "" };
static setup_read takeover_config_read;
static int input_lost;
static unsigned exact_scm_start;
enum stage_presence { STAGE_ABSENT, STAGE_CONFIG, STAGE_LIVE };
static enum stage_presence late_rdc_registration;
static enum stage_presence stage_observation;
static const struct setup_object exact_start = { OBJ_VALUE, SETUP_HIDI_KEY, "Start" };

static enum setup_status takeover_config(void *ctx, const struct setup_object *o,
                                          struct setup_snapshot *value)
{
    enum setup_status status = takeover_config_read(ctx, o, value);
    if (late_rdc_registration == STAGE_CONFIG && same_object(o, &rdc_config)) {
        static const char config[] =
            "\4\1\1RDCHIDI\0Pointer Port\0System32\\Drivers\\RDCHIDI.SYS\0\0";
        fixture_bytes(value, SETUP_SERVICE_DATA, config, sizeof(config));
        return PORT_OK;
    }
    if (status == PORT_OK && exact_scm_start && same_object(o, &rdc_config)) {
        struct setup_snapshot start;
        static const char rdc[] = "\4\1\1RDCHIDI\0Pointer Port\0System32\\Drivers\\RDCHIDI.SYS\0\0";
        status = ports.registry.read(ctx, &exact_start, &start);
        if (status == PORT_OK && start.presence == STATE_PRESENT) {
            fixture_bytes(value, SETUP_SERVICE_DATA, rdc, sizeof(rdc));
            value->bytes[0] = (unsigned char)exact_scm_start;
        }
    }
    if (status == PORT_OK && o->kind == OBJ_SERVICE && !strcmp(o->name, "plathidi") &&
        value->presence == STATE_PRESENT) {
        struct setup_snapshot start;
        status = takeover_config_read(ctx, &platform_start, &start);
        if (status == PORT_OK && start.presence == STATE_PRESENT)
            value->bytes[0] = start.bytes[0];
    }
    return status;
}

static enum setup_status takeover_live(void *ctx, const struct setup_object *o,
                                        struct setup_snapshot *value)
{
    if (!strcmp(o->name, "plati2c"))
        return fixture_dword(value, SERVICE_RUNNING);
    if (!strcmp(o->name, "i8042prt") || !strcmp(o->name, "Kbdclass"))
        return fixture_dword(value, (unsigned char)(input_lost ? SERVICE_STOPPED : SERVICE_RUNNING));
    if (!strcmp(o->name, "plathidi"))
        return fixture_dword(value, (unsigned char)(fake.boot_platform_i2c ? SERVICE_RUNNING : SERVICE_STOPPED));
    if (late_rdc_registration == STAGE_LIVE && same_object(o, &rdc_config))
        return fixture_dword(value, SERVICE_STOPPED);
    if (same_object(o, &rdc_config) && exact_scm_start) {
        enum setup_status status = takeover_config(ctx, o, value);
        if (status == PORT_OK && value->presence == STATE_PRESENT)
            return fixture_dword(value, (unsigned char)(fake.boot_rdc_i2c ? SERVICE_RUNNING : SERVICE_STOPPED));
        return status;
    }
    return live_service(ctx, o, value);
}

static void takeover_seed(enum setup_kind kind, const char *name, const void *data, unsigned size)
{
    struct setup_object o = object(kind, name, "");
    struct setup_snapshot value;
    fixture_bytes(&value, kind == OBJ_START ? SETUP_DWORD : SETUP_SERVICE_DATA, data, size);
    CHECK(ports.services.configure(ports.context, &o, &value) == PORT_OK);
    CHECK(ports.services.flush_hive(ports.context, &o) == PORT_OK);
}

static enum setup_status takeover_store(void *ctx, enum setup_store slot,
                                         const void *bytes, unsigned size)
{
    if ((slot == STORE_PROGRESS0 || slot == STORE_PROGRESS1) &&
        size == sizeof(struct setup_progress)) {
        const struct setup_progress *progress = bytes;
        struct setup_snapshot old, rdc;
        /* The first stand-down boot has no RDCHIDI registration. A
         * later boundary must not arm with both registrations disabled. */
        if (progress->boundary && !progress->inflight) {
            CHECK(takeover_config_read(&fake, &platform_start, &old) == PORT_OK);
            CHECK(takeover_config_read(&fake, &rdc_config, &rdc) == PORT_OK);
            CHECK(old.presence != STATE_PRESENT || old.bytes[0] != 4 ||
                  rdc.presence == STATE_ABSENT || rdc.bytes[0] != 4);
        }
    }
    return write_fixture_store(ctx, slot, bytes, size);
}

static enum setup_status earlier_takeover_facts(void *ctx, struct setup_system *s)
{
    (void)ctx;
    s->old_platform_input = 0;
    return PORT_OK;
}

static int exact_file_held, exact_runtime_held, exact_forward_held;
static int late_platform_enable, late_guard_hit;
static int rdc_verify_passed, stage_guard_hit;
static const char *stage_conflict_assertion;

static enum setup_status late_stage_guard(void *ctx, const struct setup_step *step, int inverse)
{
    enum setup_status status;
    if (inverse || step->action != STEP_WRITE || !same_object(&step->object, &exact_start) ||
        step->expected.presence != STATE_ABSENT)
        return guard(ctx, step, inverse);
    if (!stage_guard_hit) {
        struct setup_snapshot seen;
        CHECK(guard(ctx, step, inverse) == PORT_OK);
        stage_guard_hit = 1;
        late_rdc_registration = stage_observation;
        CHECK(read_live(&ports, &exact_start, &seen) == PORT_OK && seen.presence == STATE_ABSENT);
        CHECK(ports.services.configuration(&fake, &rdc_config, &seen) == PORT_OK &&
              seen.presence == (stage_observation == STAGE_CONFIG ? STATE_PRESENT : STATE_ABSENT));
        CHECK(ports.services.live(&fake, &rdc_config, &seen) == PORT_OK &&
              seen.presence == (stage_observation == STAGE_LIVE ? STATE_PRESENT : STATE_ABSENT));
    }
    status = guard(ctx, step, inverse);
    CHECK_AS(status == PORT_CONFLICT, stage_conflict_assertion);
    return status;
}

static const struct setup_object platform_registry_start = { OBJ_VALUE, "Services\\plathidi", "Start" };

static enum setup_status late_revalidate(void *ctx, const struct setup_plan *p, unsigned from)
{
    struct setup_snapshot value;
    static const unsigned char demand[4] = { SERVICE_DEMAND_START };
    enum setup_status status = revalidate(ctx, p, from);
    if (status == PORT_OK && late_platform_enable) {
        late_guard_hit = 1;
        if (late_platform_enable != 2)
            takeover_seed(OBJ_START, "plathidi", demand, sizeof(demand));
        if (late_platform_enable != 1) {
            fixture_dword(&value, SERVICE_DEMAND_START);
            CHECK(ports.registry.write(&fake, &platform_registry_start, &value) == PORT_OK);
        }
    }
    return status;
}
static unsigned exact_cut, exact_cut_hit, exact_file_calls;
static int timed_forward, timed_handback, exact_image_loaded, lkg_timed_pending;
static enum setup_status (*exact_verify_base)(void *, enum setup_verify, unsigned, const struct setup_object *, int, int);
static enum setup_status (*exact_remove_base)(void *, const struct setup_object *,
                                              const struct setup_snapshot *);
static const struct setup_object exact_root = { OBJ_KEY, SETUP_HIDI_KEY, "" };
static const struct setup_object exact_foreign = { OBJ_VALUE, SETUP_HIDI_KEY, "Foreign" };
static const struct setup_object exact_setting = { OBJ_VALUE, SETUP_HIDI_KEY "\\Parameters", "TouchpadSpeed" };

static enum setup_status exact_remove(void *ctx, const struct setup_object *o,
                                      const struct setup_snapshot *tag)
{
    if (same_object(o, &exact_root))
        return PORT_CONFLICT;
    return exact_remove_base(ctx, o, tag);
}

enum setup_status fixture_legacy_activation(const struct setup_object *function, DWORD tag, int timed);
/* The completed installs pass timed 0: the timed input confirmation is modelled
 * as given. The real port accepts RDCHIDI's own answer, which the restart
 * port fixture checks. */
static const struct setup_object exact_tag = { OBJ_VALUE, SETUP_HIDI_KEY, "Tag" };

static enum setup_status exact_verify(void *ctx, enum setup_verify what, unsigned component,
                                      const struct setup_object *function, int timed, int interactive)
{
    enum setup_status status = exact_verify_base(ctx, what, component, function, timed, interactive);
    struct setup_snapshot value;
    if (what == VERIFY_RDC_I2C && lkg_timed_pending)
        return PORT_PENDING;
    if (what == VERIFY_RDC_I2C && status == PORT_OK) {
        /* Feed the simulated registry tag into the restart port SCM query. */
        status = ports.registry.read(ctx, &exact_tag, &value);
        if (status == PORT_OK) {
            DWORD tag = 0;
            if (value.presence == STATE_PRESENT) {
                if (value.type != SETUP_DWORD || value.length != sizeof(tag))
                    return PORT_CONFLICT;
                memcpy(&tag, value.bytes, sizeof(tag));
            }
            status = fixture_legacy_activation(function, tag, 0);
        }
        rdc_verify_passed = status == PORT_OK;
    }
    if ((exact_cut == 12 || exact_cut == 17) && !exact_cut_hit &&
        what == VERIFY_I2C_STOOD_DOWN && status == PORT_OK) {
        exact_cut_hit = 1;
        if (exact_cut == 12) {
            fixture_dword(&value, SERVICE_SYSTEM_START);
            CHECK(ports.registry.write(ctx, &exact_start, &value) == PORT_OK);
        } else {
            CHECK(read_live(&ports, &exact_root, &value) == PORT_OK && value.type == SETUP_KEY_CREATION);
            value.bytes[0] ^= 1;
            CHECK(ports.registry.write(ctx, &exact_root, &missing) == PORT_OK);
            CHECK(ports.registry.write(ctx, &exact_root, &value) == PORT_OK);
        }
    }
    return status;
}

static enum setup_status exact_load(void *ctx, const struct setup_object *o, int *loaded)
{
    if (same_object(o, &rdc_file)) {
        *loaded = exact_image_loaded;
        return PORT_OK;
    }
    return load_fixture(ctx, o, loaded);
}

static enum setup_status exact_timed(void *ctx, enum setup_verify check)
{
    (void)ctx;
    if (check == VERIFY_RDC_I2C)
        return timed_forward ? PORT_OK : PORT_PENDING;
    if (check == VERIFY_PLATFORM_I2C)
        return timed_handback ? PORT_OK : PORT_PENDING;
    return PORT_CONFLICT;
}

static const struct setup_object exact_image_path = { OBJ_VALUE, SETUP_HIDI_KEY, "ImagePath" };
static int activation_drift, activation_hit;

static void change_activation_target(const struct setup_object *target)
{
    struct setup_snapshot value;
    if (same_object(target, &rdc_file)) {
        CHECK(read_live(&ports, target, &value) == PORT_OK && value.presence == STATE_PRESENT);
        value.bytes[0] ^= 1;
        CHECK(ports.files.replace(&fake, target, &value) == PORT_OK);
        CHECK(ports.files.flush_file(&fake, target) == PORT_OK);
        CHECK(ports.files.flush_namespace(&fake, target) == PORT_OK);
    } else {
        if (same_object(target, &exact_tag)) {
            CHECK(read_live(&ports, target, &value) == PORT_OK && value.presence == STATE_ABSENT);
            fixture_dword(&value, 23);
        } else {
            fixture_bytes(&value, SETUP_SZ, "Other.sys", sizeof("Other.sys"));
        }
        CHECK(ports.registry.write(&fake, target, &value) == PORT_OK);
        CHECK(ports.registry.flush(&fake, target) == PORT_OK);
    }
}

static enum setup_status late_activation_guard(void *ctx, const struct setup_step *step, int inverse)
{
    const struct setup_snapshot *to = inverse ? &step->inverse : &step->intended;
    int drift = activation_drift;
    int enabling = same_object(&step->object, &exact_start) &&
                   to->presence == STATE_PRESENT && to->type == SETUP_DWORD &&
                   to->bytes[0] == SERVICE_SYSTEM_START;
    int replacing = same_object(&step->object, &rdc_file) &&
                    step->expected.presence == STATE_PRESENT &&
                    step->intended.presence == STATE_PRESENT;

    if (drift == 4 && enabling) {
        static const char reversed[] = "Pointer Port\0Base\0";
        struct setup_object list = object(OBJ_VALUE, "Control\\ServiceGroupOrder", "List");
        struct setup_snapshot order;
        activation_drift = 0;
        activation_hit = 1;
        fixture_bytes(&order, SETUP_MULTI_SZ, reversed, sizeof(reversed));
        CHECK(ports.registry.write(ports.context, &list, &order) == PORT_OK);
        CHECK(ports.registry.flush(ports.context, &list) == PORT_OK);
    } else if ((drift == 3 && replacing) || ((drift == 1 || drift == 2) && enabling)) {
        activation_drift = 0;
        activation_hit = 1;
        change_activation_target(drift == 1 ? &rdc_file : &exact_image_path);
    }
    return guard(ctx, step, inverse);
}

static int placement_drift, placement_hit;
static unsigned placement_writes;
static struct setup_snapshot placement_foreign;

static void observe_placement(enum fake_call call, const struct setup_object *o)
{
    if (call == FAKE_WRITE && same_object(o, &rdc_file))
        ++placement_writes;
}

static enum setup_status late_placement_guard(void *ctx, const struct setup_step *step, int inverse)
{
    if (!placement_hit && same_object(&step->object, &rdc_file) &&
        step->expected.presence == STATE_ABSENT && step->intended.presence == STATE_PRESENT) {
        const struct setup_object *target = placement_drift == 1 ? &exact_root : &exact_image_path;
        placement_hit = 1;
        if (placement_drift == 1) {
            CHECK(read_live(&ports, target, &placement_foreign) == PORT_OK &&
                  placement_foreign.type == SETUP_KEY_CREATION);
            placement_foreign.bytes[0] ^= 1;
            CHECK(ports.registry.write(&fake, target, &missing) == PORT_OK);
        } else
            fixture_bytes(&placement_foreign, SETUP_SZ, "Other.sys", sizeof("Other.sys"));
        CHECK(ports.registry.write(&fake, target, &placement_foreign) == PORT_OK);
        CHECK(ports.registry.flush(&fake, target) == PORT_OK);
    }
    return guard(ctx, step, inverse);
}

static void exact_cut_target(enum fake_call call, const struct setup_object *o)
{
    if (call == FAKE_FLUSH && (exact_cut == 14 || exact_cut == 22 || exact_cut == 23 || exact_cut == 24 || exact_cut == 27) &&
        !exact_cut_hit && same_object(o, &rdc_file)) {
        struct setup_snapshot value;
        exact_cut_hit = 1;
        if (exact_cut == 24) {
            fixture_dword(&value, SERVICE_SYSTEM_START);
            CHECK(ports.registry.write(&fake, &exact_start, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &exact_start) == PORT_OK);
            fixture_bytes(&value, SETUP_SZ, SETUP_HIDI_IMAGE, sizeof(SETUP_HIDI_IMAGE));
            CHECK(ports.registry.write(&fake, &exact_image_path, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &exact_image_path) == PORT_OK);
        } else if (exact_cut == 27) {
            struct setup_snapshot foreign = { STATE_PRESENT, SETUP_KEY_CREATION, 24, { 7 } };
            CHECK(ports.registry.write(&fake, &exact_root, &missing) == PORT_OK);
            CHECK(ports.registry.write(&fake, &exact_root, &foreign) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &exact_root) == PORT_OK);
        } else {
            fixture_dword(&value, 23);
            CHECK(ports.registry.write(&fake, &exact_foreign, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &exact_foreign) == PORT_OK);
        }
        if (exact_cut != 14)
            cut_before_intent = 1;
        if (exact_cut != 14 && exact_cut != 22)
            fake.fail_flush = fake.flushes + 1;
    }
    if (call == FAKE_WRITE && exact_cut == 11 && !exact_cut_hit &&
        !same_object(o, &platform_start)) {
        struct setup_object key = object(OBJ_KEY, SETUP_HIDI_KEY, "");
        struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
        struct setup_snapshot foreign = { STATE_PRESENT, SETUP_KEY_CREATION, 24, { 7 } };
        exact_cut_hit = 1;
        CHECK(ports.registry.write(&fake, &key, &foreign) == PORT_OK);
        fixture_dword(&foreign, SERVICE_SYSTEM_START);
        CHECK(ports.registry.write(&fake, &start, &foreign) == PORT_OK);
        CHECK(ports.services.configuration(&fake, &rdc_config, &foreign) == PORT_OK &&
              foreign.presence == STATE_ABSENT);
        return;
    }
    if (call == FAKE_WRITE && exact_cut == 8 && !same_object(o, &platform_start)) {
        exact_runtime_held = exact_cut_hit = 1;
        return;
    }
    if (call == FAKE_WRITE && exact_cut == 7 && o->kind == OBJ_VALUE &&
        same_text(o->name, SETUP_HIDI_KEY) && same_text(o->value, "Start")) {
        exact_forward_held = exact_cut_hit = 1;
        return;
    }
    if (call != FAKE_WRITE || exact_cut_hit)
        return;
    if ((exact_cut == 2 && same_object(o, &rdc_file)) ||
        (exact_cut == 3 && o->kind == OBJ_KEY && same_text(o->name, SETUP_HIDI_KEY)) ||
        ((exact_cut == 4 || exact_cut == 5 || exact_cut == 6) && o->kind == OBJ_VALUE &&
         same_text(o->name, SETUP_HIDI_KEY) && same_text(o->value, "Group"))) {
        exact_cut_hit = 1;
        cut_before_intent = 1;
    }
}
static enum setup_status (*exact_boot)(void *);
static enum setup_status exact_restart(void *ctx)
{
    struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
    struct setup_snapshot value;
    enum setup_status status = exact_boot(ctx);
    if (status == PORT_OK) {
        status = ports.registry.read(ctx, &start, &value);
        fake.boot_rdc_i2c = status == PORT_OK && value.presence == STATE_PRESENT &&
                           value.type == SETUP_DWORD && value.bytes[0] == 1;
        exact_image_loaded = fake.boot_rdc_i2c;
        exact_scm_start = status == PORT_OK && value.presence == STATE_PRESENT ?
                          value.bytes[0] : 0;
    }
    return status;
}

static enum setup_status exact_evidence(void *ctx, const struct setup_step *step, int inverse)
{
    (void)ctx;
    if (!step)
        return exact_runtime_held ? PORT_PENDING : PORT_OK;
    ++exact_file_calls;
    if (step->component != CMP_HIDI || !same_object(&step->object, &rdc_file))
        return PORT_CONFLICT;
    return (inverse ? exact_file_held : exact_forward_held) ? PORT_PENDING : PORT_OK;
}

static int exact_read_only;
static unsigned exact_route_calls;

/* The common file route's facts; a read-only present image holds. */
static enum setup_status exact_file_route(void *ctx, const struct setup_step *step)
{
    (void)ctx;
    (void)step;
    ++exact_route_calls;
    return exact_read_only ? PORT_PENDING : PORT_OK;
}

static enum setup_status exact_test_effects(void *ctx, const struct setup_step *step, int inverse,
                                           struct setup_affected *set)
{
    if (step->object.kind == OBJ_SHELL ||
        (step->object.kind == OBJ_FILE && !same_object(&step->object, &rdc_file)))
        return fixture_effects(ctx, step, inverse, set);
    return real_legacy_effects(&real, step, inverse, set);
}

static enum setup_status exact_test_keys(void *ctx, const struct setup_step *step, int inverse,
                                         struct setup_affected *set)
{
    static const char *const names[] = { SETUP_HIDI_KEY, SETUP_HIDI_KEY "\\Parameters" };
    unsigned i, count;
    ctx = ports.context;
    if (same_text(step->object.name, names[0]))
        count = 1;
    else if (same_text(step->object.name, names[1]))
        count = 2;
    else
        return ports.registry.describe_keys(ctx, step, inverse, set);
    if (inverse && step->related_count) {
        set->count = step->related_count;
        for (i = 0; i < set->count; ++i)
            set->related[i] = step->related[i];
        return PORT_OK;
    }
    for (i = 0; i < count; ++i) {
        struct setup_object key = object(OBJ_KEY, names[i], "");
        struct setup_snapshot value;
        if (ports.registry.read(ctx, &key, &value) != PORT_OK)
            return PORT_CONFLICT;
        if (value.presence == STATE_ABSENT &&
            (inverse ? step->inverse.presence : step->intended.presence) == STATE_PRESENT) {
            struct setup_effect *effect = &set->related[set->count++];
            effect->object = key;
            effect->expected = effect->inverse = effect->first_original = missing;
            effect->intended.presence = STATE_PRESENT;
            effect->intended.type = SETUP_KEY_CREATION;
            effect->track = 1;
        }
    }
    return PORT_OK;
}

static void fixture_select_raw(const char *name, unsigned type, unsigned long value, unsigned size)
{
    struct setup_object select = object(OBJ_VALUE, "SYSTEM\\Select", name);
    unsigned char bytes[8] = { 0 };
    struct setup_snapshot snapshot;
    unsigned i;
    for (i = 0; i < 4; ++i)
        bytes[i] = (unsigned char)(value >> (i * 8));
    if (size)
        fixture_bytes(&snapshot, type, bytes, size);
    else
        snapshot = missing;
    CHECK(ports.registry.write(&fake, &select, &snapshot) == PORT_OK);
    CHECK(ports.registry.flush(&fake, &select) == PORT_OK);
}

static void fixture_select(const char *name, unsigned long value)
{
    fixture_select_raw(name, SETUP_DWORD, value, 4);
}

/* SYSTEM\Select holds REG_DWORD set numbers. The loader names sets
 * ControlSet001 to ControlSet999, so other forms and numbers name none. */
static void lkg_select_formats(void)
{
    static const struct { unsigned type; unsigned long value; unsigned size; unsigned long want; }
    failed[] = {
        { SETUP_DWORD, 1, 0, 0 },          /* missing */
        { SETUP_SZ, 1, 4, 0 },             /* wrong type */
        { SETUP_DWORD, 1, 2, 0 },          /* short */
        { SETUP_DWORD, 1, 8, 0 },          /* long */
        { SETUP_DWORD, 0, 4, 0 },
        { SETUP_DWORD, 999, 4, 999 },
        { SETUP_DWORD, 1000, 4, 0 },
        { SETUP_DWORD, 0x10001, 4, 0 }     /* low byte names set 1 */
    };
    unsigned i;
    memset(&fake, 0, sizeof(fake));
    fake_ports(&fake, &ports);
    fake.key_paths = 1;
    for (i = 0; i < sizeof(failed) / sizeof(failed[0]); ++i) {
        fixture_select("Current", 2);
        fixture_select_raw("Failed", failed[i].type, failed[i].value, failed[i].size);
        CHECK_AS(failed_control_set(&ports, 2) == failed[i].want,
                 "LKG reads Select as a DWORD from 1 to 999");
    }
    fixture_select("Failed", 1);
    fixture_select_raw("Current", SETUP_SZ, 2, 4);
    CHECK_AS(!failed_control_set(&ports, 2), "LKG reads Select as a DWORD from 1 to 999");
    fixture_select_raw("Current", SETUP_DWORD, 2, 0);
    CHECK_AS(!failed_control_set(&ports, 2), "LKG reads Select as a DWORD from 1 to 999");
    fixture_select("Current", 999);
    fixture_select("Failed", 998);
    CHECK_AS(failed_control_set(&ports, 999) == 998, "LKG reads Select as a DWORD from 1 to 999");
}

enum lkg_case { LKG_VANISHED, LKG_CHANGED_VALUE, LKG_PARTIAL, LKG_STALE_FAILED,
                LKG_FAILED_CURRENT, LKG_WRONG_CURRENT, LKG_SAME_BOOT, LKG_NORMAL_REBOOT,
                LKG_OWNER_MISSING, LKG_READ_FAILED, LKG_READ_PENDING, LKG_CUT };

/* The selected set lacks a whole service key, as after a loader switch
 * to a set saved before that service was configured. */
static void lkg_drop_service(const char *service)
{
    char key[SETUP_NAME];
    unsigned i, length;
    strcpy(key, "Services\\");
    strcat(key, service);
    length = (unsigned)strlen(key);
    for (i = 0; i < fake.count; ++i) {
        struct fake_slot *slot = &fake.slots[i];
        if (((slot->object.kind == OBJ_SERVICE || slot->object.kind == OBJ_START) &&
             !_stricmp(slot->object.name, service)) ||
            (!_strnicmp(slot->object.name, key, length) &&
             (!slot->object.name[length] || slot->object.name[length] == '\\')))
            slot->live = slot->durable = slot->file_data = slot->service_live = missing;
    }
}

static struct setup_object lkg_read_object;
static enum setup_status lkg_read_status = PORT_OK;
static setup_read lkg_registry_read_base;
static enum setup_status lkg_registry_read(void *ctx, const struct setup_object *o,
                                           struct setup_snapshot *s)
{
    if (lkg_read_status != PORT_OK && same_object(o, &lkg_read_object))
        return lkg_read_status;
    return lkg_registry_read_base(ctx, o, s);
}

static struct setup_result lkg_continue_with(const struct setup_object *o, enum setup_status status,
                                             struct setup_resume *resume)
{
    struct setup_result result;
    lkg_read_object = *o;
    lkg_read_status = status;
    lkg_registry_read_base = ports.registry.read;
    ports.registry.read = lkg_registry_read;
    result = setup_continue(&apply, &work, resume);
    ports.registry.read = lkg_registry_read_base;
    lkg_read_status = PORT_OK;
    return result;
}

static void lkg_recover(struct setup_resume *resume, int changed, enum lkg_case scenario)
{
    struct setup_result result;
    struct setup_snapshot value;
    unsigned i;
    unsigned long previous = fake.control_set;
    struct setup_stamp before;

    if (scenario == LKG_CHANGED_VALUE || scenario == LKG_PARTIAL) {
        fixture_dword(&value, 23);
        CHECK(ports.registry.write(&fake, &exact_start,
                                   scenario == LKG_PARTIAL ? &missing : &value) == PORT_OK);
        CHECK(ports.registry.flush(&fake, &exact_start) == PORT_OK);
        if (scenario == LKG_PARTIAL) {
            CHECK(ports.registry.write(&fake, &exact_foreign, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &exact_foreign) == PORT_OK);
        }
    } else {
        for (i = 0; i < fake.count; ++i) {
            struct fake_slot *slot = &fake.slots[i];
            if (!strcmp(slot->object.name, SETUP_HIDI_KEY) ||
                !strncmp(slot->object.name, SETUP_HIDI_KEY "\\", sizeof(SETUP_HIDI_KEY))) {
                slot->live = slot->durable = slot->file_data = missing;
            }
        }
        if (scenario == LKG_OWNER_MISSING)
            lkg_drop_service("plathidi");
    }
    if (changed)
        ++fake.control_set;
    fixture_select("Current", scenario == LKG_WRONG_CURRENT ? 3 : fake.control_set);
    fixture_select("Default", fake.control_set);
    fixture_select("LastKnownGood", scenario == LKG_NORMAL_REBOOT ? fake.control_set : 3);
    fixture_select("Failed", scenario == LKG_FAILED_CURRENT ? fake.control_set :
                   scenario == LKG_STALE_FAILED ? 3 :
                   scenario == LKG_NORMAL_REBOOT ? 2 : previous);
    if (scenario == LKG_SAME_BOOT) {
        fake_power_loss(&fake);
        resume->cancel = 1;
    } else
        CHECK(ports.restart.request(&fake) == PORT_OK);
    result = setup_inspect(&apply, &work, &resume->displayed);
    if (scenario == LKG_STALE_FAILED || scenario == LKG_FAILED_CURRENT ||
        scenario == LKG_WRONG_CURRENT || scenario == LKG_SAME_BOOT) {
        CHECK_AS(result.code == EXIT_REFUSED && result.reason == REASON_RECORD &&
                 !work.facts.previous_control_set,
                 scenario == LKG_SAME_BOOT ? "LKG requires a new boot before accepting absence" :
                 scenario == LKG_WRONG_CURRENT ? "LKG requires matching Current" :
                 "LKG requires the selected saved set");
        return;
    }
    CHECK_AS(result.code == EXIT_PENDING && work.facts.previous_control_set == (scenario == LKG_NORMAL_REBOOT ? 0 : previous),
             "LKG attributes the failed set");
    if (result.code != EXIT_PENDING)
        return;
    if (scenario == LKG_NORMAL_REBOOT) {
        /* APPLY can stop at an earlier step. Check the inverse image guard too. */
        CHECK(lock_apply(&real) == PORT_OK);
        CHECK(apply_facts(&real, &facts) == PORT_OK);
        for (i = 0; i < work.saved.plan.count; ++i) {
            const struct setup_step *step = &work.saved.steps[i];
            if (hidi_image(step) && step->intended.presence == STATE_PRESENT &&
                (step->expected.presence == STATE_PRESENT || step->action == STEP_WRITE))
                break;
        }
        CHECK(i < work.saved.plan.count);
        if (i < work.saved.plan.count)
            CHECK_AS(apply.guard(apply.context, &work.saved.steps[i], 1) == PORT_CONFLICT,
                     "ordinary reboot does not credit a foreign registration deletion");
        unlock_apply(&real);
    }
    before = resume->displayed;
    lkg_timed_pending = scenario == LKG_VANISHED || scenario == LKG_CUT ||
                        scenario == LKG_OWNER_MISSING ||
                        scenario == LKG_READ_FAILED || scenario == LKG_READ_PENDING;
    if (scenario == LKG_READ_FAILED || scenario == LKG_READ_PENDING) {
        /* A second registration value of the vanished set is unreadable
         * while the others confirm the absence. */
        unsigned writes = record_writes;
        lkg_read_object = exact_setting;
        lkg_read_status = scenario == LKG_READ_FAILED ? PORT_FAILURE : PORT_PENDING;
        lkg_registry_read_base = ports.registry.read;
        ports.registry.read = lkg_registry_read;
        result = setup_continue(&apply, &work, resume);
        ports.registry.read = lkg_registry_read_base;
        lkg_read_status = PORT_OK;
        CHECK_AS(!result.restart && record_writes == writes && record_sizes[STORE_PLAN] &&
                 (scenario == LKG_READ_FAILED ?
                  result.code == EXIT_REFUSED && result.reason == REASON_EVIDENCE :
                  result.code == EXIT_PENDING) &&
                 setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING &&
                 resume->displayed.sequence == before.sequence,
                 scenario == LKG_READ_FAILED ? "LKG holds on unreadable evidence" :
                                               "LKG holds on pending evidence");
        /* The same journal recovers once the evidence is readable. */
        scenario = LKG_VANISHED;
    }
    result = setup_continue(&apply, &work, resume);
    lkg_timed_pending = 0;
    if (scenario == LKG_OWNER_MISSING) {
        CHECK_AS(!result.restart && result.code != EXIT_DONE && record_sizes[STORE_PLAN] &&
                 setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING &&
                 read_live(&ports, &platform_start, &value) == PORT_OK &&
                 value.presence == STATE_ABSENT,
                 "LKG requires the previous owner's recorded state");
        return;
    }
    if (scenario == LKG_NORMAL_REBOOT) {
        CHECK_AS(result.code == EXIT_FAILED && result.reason == REASON_RECOVERY &&
                 !result.restart && record_sizes[STORE_PLAN] &&
                 setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING,
                 "ordinary reboot does not credit a foreign registration deletion");
        return;
    }
    if (scenario == LKG_PARTIAL) {
        CHECK_AS(!result.restart && setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING &&
                 read_live(&ports, &exact_image_path, &value) == PORT_OK && value.presence == STATE_PRESENT &&
                 read_live(&ports, &exact_foreign, &value) == PORT_OK &&
                 value.presence == STATE_PRESENT && value.bytes[0] == 23,
                 "LKG preserves a remaining service key and its foreign value");
        return;
    }
    if (scenario == LKG_CHANGED_VALUE) {
        CHECK_AS(result.code == EXIT_REFUSED && !result.restart &&
                 setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING &&
                 resume->displayed.sequence == before.sequence &&
                 resume->displayed.checksum == before.checksum &&
                 read_live(&ports, &exact_start, &value) == PORT_OK &&
                 value.presence == STATE_PRESENT && value.bytes[0] == 23,
                 "LKG refuses a changed foreign Start");
        resume->cancel = 1;
        result = setup_continue(&apply, &work, resume);
        CHECK_AS(result.code == EXIT_REFUSED && !result.restart &&
                 read_live(&ports, &exact_start, &value) == PORT_OK &&
                 value.presence == STATE_PRESENT && value.bytes[0] == 23,
                 "LKG cancel refuses a changed foreign Start");
        return;
    }
    for (i = 0; result.restart && i < 3; ++i) {
        CHECK(ports.restart.request(&fake) == PORT_OK);
        CHECK(setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING);
        result = setup_continue(&apply, &work, resume);
    }
    CHECK_AS(!result.restart && !record_sizes[STORE_PLAN] &&
             read_live(&ports, &exact_start, &value) == PORT_OK &&
             value.presence == STATE_ABSENT,
             scenario == LKG_CUT ? "LKG rolls back after a cut before the restart checkpoint" :
                                   "LKG rolls back the vanished registration");
}

enum upgrade_case { UPGRADE_SEQUENCE, UPGRADE_CHANGED_IMAGE, UPGRADE_UNCHECKPOINTED_START,
                    UPGRADE_CHANGED_BEFORE_INVERSE, UPGRADE_CHANGED_BEFORE_REPLACEMENT,
                    UPGRADE_SAME_BOOT_IMAGE, UPGRADE_SAME_BOOT_PATH,
                    UPGRADE_WAIT_REVERSE_IMAGE, UPGRADE_WAIT_REVERSE_PATH,
                    UPGRADE_WAIT_FORWARD_IMAGE, UPGRADE_WAIT_FORWARD_PATH,
                    UPGRADE_TAG_BEFORE_INVERSE, UPGRADE_WAIT_REVERSE_TAG,
                    UPGRADE_BOOT_REVERSE_TAG, UPGRADE_FIRST_REVERSE, UPGRADE_FIRST_FORWARD,
                    UPGRADE_LKG_CANCEL, UPGRADE_LKG_CONTINUE };

static void drift_on_activation_flush(enum fake_call call, const struct setup_object *o)
{
    struct setup_snapshot start;
    if (call == FAKE_FLUSH && same_object(o, &exact_start) &&
        read_live(&ports, o, &start) == PORT_OK && start.presence == STATE_PRESENT &&
        start.type == SETUP_DWORD && start.bytes[0] == SERVICE_SYSTEM_START) {
        fake.observe = NULL;
        change_activation_target(&exact_image_path);
    }
}

static void cut_inverse_start(enum fake_call call, const struct setup_object *o)
{
    struct setup_snapshot start;
    if (call == FAKE_FLUSH && same_object(o, &exact_start) &&
        read_live(&ports, o, &start) == PORT_OK && start.presence == STATE_PRESENT &&
        start.type == SETUP_DWORD && start.bytes[0] == SERVICE_SYSTEM_START)
        cut_before_intent = 1;
}

static void drift_after_activation_checkpoint(struct setup_resume *resume,
                                              enum upgrade_case scenario)
{
    int image = scenario == UPGRADE_WAIT_REVERSE_IMAGE || scenario == UPGRADE_WAIT_FORWARD_IMAGE;
    int inverse = scenario == UPGRADE_WAIT_REVERSE_IMAGE || scenario == UPGRADE_WAIT_REVERSE_PATH;
    int tag = scenario == UPGRADE_WAIT_REVERSE_TAG;
    const struct setup_object *target = tag ? &exact_tag : image ? &rdc_file : &exact_image_path;
    const char *assertion = tag ? "foreign Tag blocks checkpointed reverse restart" : inverse ?
        (image ? "changed image blocks checkpointed reverse restart" :
                 "changed ImagePath blocks checkpointed reverse restart") :
        (image ? "changed image blocks checkpointed forward restart" :
                 "changed ImagePath blocks checkpointed forward restart");
    struct setup_snapshot changed, live;
    struct setup_result result;
    unsigned boundary, restarts = fake.restarts;

    CHECK(setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING);
    boundary = work.progress[work.active].boundary;
    CHECK(boundary && read_live(&ports, &exact_start, &live) == PORT_OK &&
          live.type == SETUP_DWORD && live.bytes[0] == SERVICE_SYSTEM_START);
    result = setup_continue(&apply, &work, resume);
    CHECK(result.restart && fake.restarts == restarts);
    CHECK(setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING);

    change_activation_target(target);
    CHECK(read_live(&ports, target, &changed) == PORT_OK);
    result = setup_continue(&apply, &work, resume);
    CHECK_AS(!result.restart && fake.restarts == restarts &&
             setup_inspect(&apply, &work, &resume->displayed).code == EXIT_PENDING &&
             work.progress[work.active].boundary == boundary &&
             read_live(&ports, target, &live) == PORT_OK && same_snapshot(&live, &changed),
             assertion);
}

static void exact_upgrade(const char *upgrade, enum upgrade_case scenario)
{
    struct setup_snapshot value;
    struct setup_resume resume;
    struct setup_result result;
    struct setup_snapshot installed, foreign;
    struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
    unsigned attempt, i;
    unsigned long generation = work.inventory.generation;
    CHECK(ports.files.inspect(&fake, &rdc_file, &installed) == PORT_OK &&
          installed.presence == STATE_PRESENT);
    request.operation = SETUP_UPGRADE;
    request.previous = CMP_HIDI;
    strcpy(real.package_dir, upgrade);
    apply.write = write_fixture_store;
    real_fill_apply_core(&real, &apply, &ports);
    memset(&resume, 0, sizeof(resume));
    resume.operation = SETUP_UPGRADE;
    resume.mode = SETUP_INTERACTIVE;
    resume.accepted = 1;
    resume.recovery_consent = CMP_HIDI;
    for (attempt = 0; attempt < 3; ++attempt) {
        exact_image_loaded = 1;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(plan.selected == CMP_HIDI && plan.restart);
        if (plan.selected != CMP_HIDI) {
            exact_image_loaded = 0;
            break;
        }
        result = apply_displayed();
        CHECK(result.restart);
        if (!result.restart) {
            exact_image_loaded = 0;
            return;
        }
        CHECK(read_live(&ports, &start, &value) == PORT_OK && value.bytes[0] == 4);
        CHECK(ports.files.inspect(&fake, &rdc_file, &value) == PORT_OK &&
              same_snapshot(&value, &installed));
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        result = setup_continue(&apply, &work, &resume);
        CHECK(result.restart);
        CHECK(ports.files.inspect(&fake, &rdc_file, &value) == PORT_OK &&
              same_snapshot(&value, &installed));
        CHECK(ports.restart.request(&fake) == PORT_OK);
        exact_image_loaded = 0;
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        resume.cancel = attempt == 0 && scenario != UPGRADE_WAIT_FORWARD_IMAGE &&
                        scenario != UPGRADE_WAIT_FORWARD_PATH && scenario < UPGRADE_LKG_CANCEL;
        if (scenario == UPGRADE_UNCHECKPOINTED_START ||
            scenario == UPGRADE_SAME_BOOT_IMAGE || scenario == UPGRADE_SAME_BOOT_PATH)
            fake.observe = cut_inverse_start;
        if (scenario == UPGRADE_CHANGED_BEFORE_INVERSE) {
            activation_drift = 1;
            activation_hit = 0;
            apply.guard = late_activation_guard;
        }
        if (scenario == UPGRADE_CHANGED_BEFORE_REPLACEMENT) {
            resume.cancel = 0;
            activation_drift = 3;
            activation_hit = 0;
            apply.guard = late_activation_guard;
        }
        if (scenario == UPGRADE_FIRST_REVERSE || scenario == UPGRADE_FIRST_FORWARD) {
            resume.cancel = scenario == UPGRADE_FIRST_REVERSE;
            fake.observe = drift_on_activation_flush;
        }
        if (scenario == UPGRADE_TAG_BEFORE_INVERSE) {
            change_activation_target(&exact_tag);
            CHECK(read_live(&ports, &exact_tag, &foreign) == PORT_OK);
        }
        result = setup_continue(&apply, &work, &resume);
        if (scenario == UPGRADE_FIRST_REVERSE || scenario == UPGRADE_FIRST_FORWARD) {
            CHECK(!fake.observe);
            fake.observe = NULL;
            CHECK_AS(!result.restart &&
                     setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING,
                     scenario == UPGRADE_FIRST_REVERSE ?
                     "changed ImagePath blocks first reverse restart" :
                     "changed ImagePath blocks first forward restart");
            return;
        }
        if (scenario >= UPGRADE_LKG_CANCEL) {
            CHECK(result.restart);
            resume.cancel = scenario == UPGRADE_LKG_CANCEL;
            lkg_recover(&resume, 1, LKG_VANISHED);
            CHECK_AS(read_live(&ports, &rdc_file, &value) == PORT_OK &&
                     same_snapshot(&value, &installed) && work.inventory.generation == generation,
                     "LKG restores the preceding image and keeps the committed generation");
            result = setup_inspect(&apply, &work, &resume.displayed);
            CHECK_AS(result.code == EXIT_REFUSED && result.reason == REASON_RECORD &&
                     !work.facts.previous_control_set,
                     "Failed alone does not qualify a committed record after journal closure");
            return;
        }
        if (scenario == UPGRADE_TAG_BEFORE_INVERSE) {
            CHECK_AS(!result.restart &&
                     read_live(&ports, &start, &value) == PORT_OK &&
                     value.presence == STATE_PRESENT && value.type == SETUP_DWORD &&
                     value.bytes[0] == SERVICE_DISABLED &&
                     read_live(&ports, &exact_tag, &value) == PORT_OK &&
                     same_snapshot(&value, &foreign) &&
                     setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING,
                     "foreign Tag blocks inverse activation");
            return;
        }
        if (scenario == UPGRADE_BOOT_REVERSE_TAG) {
            unsigned boundary, verify_calls;
            unsigned long boot = fake.boot;
            CHECK(result.restart);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            boundary = work.progress[work.active].boundary;
            CHECK(boundary);
            change_activation_target(&exact_tag);
            CHECK(read_live(&ports, &exact_tag, &foreign) == PORT_OK &&
                  foreign.presence == STATE_PRESENT && foreign.bytes[0] == 23);
            CHECK(ports.restart.request(&fake) == PORT_OK);
            CHECK(fake.boot != boot && fake.boot_rdc_i2c && !fake.boot_platform_i2c);
            CHECK(read_live(&ports, &start, &value) == PORT_OK &&
                  value.presence == STATE_PRESENT && value.type == SETUP_DWORD &&
                  value.bytes[0] == SERVICE_SYSTEM_START);
            CHECK(ports.files.inspect(&fake, &rdc_file, &value) == PORT_OK &&
                  same_snapshot(&value, &installed));
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            verify_calls = fake.verify_calls;
            result = setup_continue(&apply, &work, &resume);
            CHECK(fake.verify_calls > verify_calls && fake.last_verify == VERIFY_RDC_I2C);
            CHECK(read_live(&ports, &exact_tag, &value) == PORT_OK && same_snapshot(&value, &foreign));
            CHECK_AS(!result.restart &&
                     setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING &&
                     work.progress[work.active].boundary == boundary,
                     "foreign Tag holds recovery after reverse activation boot");
            return;
        }
        if (scenario >= UPGRADE_WAIT_REVERSE_IMAGE) {
            CHECK(result.restart);
            drift_after_activation_checkpoint(&resume, scenario);
            return;
        }
        if (scenario == UPGRADE_CHANGED_BEFORE_REPLACEMENT) {
            apply.guard = guard;
            CHECK(activation_hit);
            CHECK_AS(!result.restart && read_live(&ports, &rdc_file, &value) == PORT_OK &&
                     same_snapshot(&value, &installed), "changed registration blocks image replacement");
            return;
        }
        if (scenario == UPGRADE_CHANGED_BEFORE_INVERSE) {
            apply.guard = guard;
            CHECK(activation_hit);
            CHECK_AS(!result.restart && read_live(&ports, &start, &value) == PORT_OK &&
                     value.presence == STATE_PRESENT && value.type == SETUP_DWORD &&
                     value.bytes[0] == SERVICE_DISABLED, "changed image blocks inverse activation");
            return;
        }
        if (scenario == UPGRADE_UNCHECKPOINTED_START ||
            scenario == UPGRADE_SAME_BOOT_IMAGE || scenario == UPGRADE_SAME_BOOT_PATH) {
            CHECK(cut_before_intent && !result.restart);
            fake.observe = NULL;
            cut_before_intent = 0;
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            CHECK(!work.progress[work.active].boundary && work.progress[work.active].cursor &&
                  same_object(&work.saved.steps[work.progress[work.active].cursor - 1].object, &start));
            if (scenario == UPGRADE_SAME_BOOT_IMAGE || scenario == UPGRADE_SAME_BOOT_PATH) {
                unsigned restarts = fake.restarts;
                CHECK(read_live(&ports, &start, &value) == PORT_OK &&
                      value.presence == STATE_PRESENT && value.bytes[0] == SERVICE_SYSTEM_START);
                change_activation_target(scenario == UPGRADE_SAME_BOOT_IMAGE ?
                                         &rdc_file : &exact_image_path);
                result = setup_continue(&apply, &work, &resume);
                CHECK_AS(!result.restart && fake.restarts == restarts &&
                         setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING &&
                         !work.progress[work.active].boundary,
                         scenario == UPGRADE_SAME_BOOT_IMAGE ?
                         "same-boot image change blocks reverse restart" :
                         "same-boot ImagePath change blocks reverse restart");
                return;
            }
        } else {
            CHECK(result.restart);
        }
        CHECK(read_live(&ports, &start, &value) == PORT_OK && value.bytes[0] == 1);
        CHECK(ports.files.inspect(&fake, &rdc_file, &value) == PORT_OK &&
              same_snapshot(&value, &installed) == (attempt == 0));
        CHECK(ports.restart.request(&fake) == PORT_OK);
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        if (scenario != UPGRADE_SEQUENCE) {
            CHECK(attempt == 0 && fake.boot_rdc_i2c);
            CHECK(read_live(&ports, &rdc_file, &value) == PORT_OK && same_snapshot(&value, &installed));
            value.bytes[0] ^= 1;
            CHECK(ports.files.replace(&fake, &rdc_file, &value) == PORT_OK);
            CHECK(ports.files.flush_file(&fake, &rdc_file) == PORT_OK);
            CHECK(ports.files.flush_namespace(&fake, &rdc_file) == PORT_OK);
            rdc_verify_passed = 0;
            result = setup_continue(&apply, &work, &resume);
            CHECK(rdc_verify_passed && fake.last_verify == VERIFY_RDC_I2C);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            if (scenario == UPGRADE_UNCHECKPOINTED_START) {
                CHECK(resume.displayed.sequence && !result.restart);
                if (resume.displayed.sequence) {
                    CHECK(ports.files.replace(&fake, &rdc_file, &installed) == PORT_OK);
                    CHECK(ports.files.flush_file(&fake, &rdc_file) == PORT_OK);
                    CHECK(ports.files.flush_namespace(&fake, &rdc_file) == PORT_OK);
                    result = setup_continue(&apply, &work, &resume);
                    CHECK(!result.restart && setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE);
                }
            }
            return;
        }
        resume.cancel = attempt != 2;
        result = setup_continue(&apply, &work, &resume);
        if (attempt == 1) {
            CHECK(result.restart && read_live(&ports, &start, &value) == PORT_OK &&
                  value.bytes[0] == 4);
            CHECK(ports.files.inspect(&fake, &rdc_file, &value) == PORT_OK &&
                  !same_snapshot(&value, &installed));
            CHECK(ports.restart.request(&fake) == PORT_OK);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
            CHECK(result.restart && read_live(&ports, &start, &value) == PORT_OK &&
                  value.bytes[0] == 1);
            CHECK(ports.restart.request(&fake) == PORT_OK);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
        }
        CHECK(result.code == (attempt == 2 ? EXIT_DONE : EXIT_FAILED) &&
              !result.restart);
        resume.cancel = 0;
        CHECK(ports.files.inspect(&fake, &rdc_file, &value) == PORT_OK &&
              same_snapshot(&value, &installed) == (attempt != 2));
        CHECK(work.inventory.components & CMP_HIDI);
        CHECK(read_live(&ports, &platform_start, &value) == PORT_OK &&
              value.presence == STATE_PRESENT && value.bytes[0] == SERVICE_DISABLED);
        for (i = 0; i < work.inventory.count; ++i) {
            const struct setup_entry *entry = &work.inventory.entries[i];
            if (same_object(&entry->object, &rdc_file) || same_object(&entry->object, &start))
                CHECK(entry->original.presence == STATE_ABSENT);
            if (same_object(&entry->object, &platform_start))
                CHECK(entry->original.presence == STATE_PRESENT &&
                      entry->original.bytes[0] == SERVICE_SYSTEM_START &&
                      entry->installed.bytes[0] == SERVICE_DISABLED);
        }
    }
}

enum { EXACT_OLD_PLATFORM_INPUT = 44, EXACT_FIRST_FORWARD, EXACT_FIRST_REVERSE,
       LKG_NORMAL, LKG_CHANGED, LKG_FOREIGN,
       LKG_MISSING_START, LKG_WRONG_SELECTION, LKG_CURRENT_FAILED, LKG_CURRENT_MISMATCH, LKG_NO_REBOOT, LKG_TAKEOVER,
       LKG_UPGRADE_CANCEL, LKG_UPGRADE_CONTINUE, LKG_TAKEOVER_OWNER, LKG_FORWARD_CUT,
       LKG_UNREADABLE, LKG_UNREADY };

static int lkg_cut_hit;
/* Power is lost once the activation Start reaches the hive, before the
 * journal records the step or arms its restart. */
static void lkg_activation_cut(enum fake_call call, const struct setup_object *o)
{
    unsigned i;
    if (call != FAKE_FLUSH || lkg_cut_hit || !same_object(o, &exact_start))
        return;
    for (i = 0; i < fake.count; ++i)
        if (same_object(&fake.slots[i].object, &exact_start) &&
            fake.slots[i].live.presence == STATE_PRESENT &&
            fake.slots[i].live.bytes[0] == SERVICE_SYSTEM_START)
            lkg_cut_hit = cut_before_intent = 1;
}

static void takeover_apply(const char *package, int predisabled, int exact, const char *upgrade)
{
    static const char bus[] = "\1\1\1plati2c\0Base\0System32\\Drivers\\PlatBus.sys\0\0";
    static const char client[] = "\1\1\1plathidi\0Pointer Port\0System32\\Drivers\\plathidi.sys\0plati2c\0";
    static const char order[] = "Base\0Pointer Port\0";
    static const unsigned char on[4] = { 1 }, off[4] = { 4 };
    struct setup_object o;
    struct setup_snapshot value;
    struct setup_resume resume;
    struct setup_result result;
    unsigned i, transitions = 0, staged_start = 0, image_step = 0;
    int late_stage = exact == 18 || exact == 21;
    memset(&fake, 0, sizeof(fake));
    memset(record_sizes, 0, sizeof(record_sizes));
    memset(&request, 0, sizeof(request));
    input_lost = exact_image_loaded = exact_scm_start = 0;
    fake_ports(&fake, &ports);
    fake.boot = fake.control_set = 1;
    fake.boot_platform_i2c = !predisabled;
    fake.key_paths = 1;
    real.os = OS_NT40;
    real.os_major = 4;
    real.fact_owners = NULL;
    real.fact_owner_guard = NULL;
    real.fact_effects = fixture_effects;
    real.fact_undo = NULL;
    real.fact_exact_routes |= 1U << OBJ_SERVICE;
    if (exact) {
        fake.hidi_key_paths = 1;
        real.legacy_hidi_exact = 1;
        real.fact_exact_routes &= ~(1U << OBJ_SERVICE);
        real.fact_legacy_hidi = exact_evidence;
        real.fact_registry_value = exact_test_keys;
        real.fact_effects = exact_test_effects;
        real.fact_file_load = exact_load;
        real.fact_file_effects = exact_file_route;
        exact_boot = ports.restart.request;
        ports.restart.request = exact_restart;
        exact_verify_base = ports.restart.verify;
        ports.restart.verify = exact_verify;
        exact_remove_base = ports.registry.remove_key;
        ports.registry.remove_key = exact_remove;
        if (exact != EXACT_OLD_PLATFORM_INPUT) {
            real.fact_owners = earlier_takeover_facts;
            real.fact_owner_guard = owner_guard;
        }
    }
    live_service = ports.services.live;
    read_private = ports.files.read_private;
    write_private = ports.files.write_private;
    ports.files.read_private = private_read;
    ports.files.write_private = private_write;
    takeover_config_read = ports.services.configuration;
    ports.services.configuration = takeover_config;
    ports.services.live = takeover_live;
    takeover_seed(OBJ_SERVICE, "plati2c", bus, sizeof(bus));
    takeover_seed(OBJ_START, "plati2c", on, sizeof(on));
    takeover_seed(OBJ_SERVICE, "plathidi", client, sizeof(client));
    takeover_seed(OBJ_START, "plathidi", predisabled ? off : on, sizeof(on));
    fixture_dword(&value, (unsigned char)(predisabled ? SERVICE_DISABLED : SERVICE_SYSTEM_START));
    CHECK(ports.registry.write(&fake, &platform_registry_start, &value) == PORT_OK);
    CHECK(ports.registry.flush(&fake, &platform_registry_start) == PORT_OK);
    takeover_seed(OBJ_START, "i8042prt", on, sizeof(on));
    takeover_seed(OBJ_START, "Kbdclass", on, sizeof(on));
    o = object(OBJ_VALUE, "Control\\ServiceGroupOrder", "List");
    fixture_bytes(&value, SETUP_MULTI_SZ, order, sizeof(order));
    CHECK(ports.registry.write(ports.context, &o, &value) == PORT_OK);
    CHECK(ports.registry.flush(ports.context, &o) == PORT_OK);
    if (!predisabled && !exact) {
        o = object(OBJ_VALUE, "Services\\RDCHIDI\\Parameters", "DisableKeyboard");
        fixture_dword(&value, 1);
        CHECK(ports.registry.write(ports.context, &o, &value) == PORT_OK);
        CHECK(ports.registry.flush(ports.context, &o) == PORT_OK);
    }
    o = object(OBJ_FILE, bus_file, "");
    fixture_bytes(&value, SETUP_BACKUP, on, sizeof(on));
    CHECK(ports.files.replace(ports.context, &o, &value) == PORT_OK);
    CHECK(ports.files.flush_file(ports.context, &o) == PORT_OK);
    CHECK(ports.files.flush_namespace(ports.context, &o) == PORT_OK);
    strcpy(real.package_dir, package);
    request.family = SETUP_NT34;
    request.operation = SETUP_INSTALL;
    request.mode = SETUP_INTERACTIVE;
    request.selected = CMP_HIDI;
    apply.write = predisabled || exact ? write_fixture_store : takeover_store;
    apply.calibration_scope = CMP_HIDI | CMP_SERIAL | CMP_HOSTED;
    real_fill_apply_core(&real, &apply, &ports);
    if (late_stage) {
        struct setup_snapshot tag = { STATE_PRESENT, SETUP_KEY_CREATION, 24, { 7 } };
        CHECK(ports.registry.write(&fake, &exact_root, &tag) == PORT_OK);
        CHECK(ports.registry.flush(&fake, &exact_root) == PORT_OK);
        CHECK(write_fixture_store(&real, STORE_HIDI_ROOT, &tag, sizeof(tag)) == PORT_OK);
    }
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    if (late_stage)
        CHECK(facts.legacy_hidi_retained_root && facts.legacy_hidi_ready);
    CHECK(facts.i2c_bus_ready && facts.independent_input && facts.i2c_keyboard == (predisabled || exact));
    if (exact == EXACT_OLD_PLATFORM_INPUT) {
        real.fact_hidi_timed = exact_timed;
        timed_forward = timed_handback = 1;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        CHECK(facts.legacy_hidi_ready && facts.legacy_hidi_timed_takeover &&
              (facts.takeover & CMP_HIDI) && (facts.old_platform_input & CMP_HIDI));
        setup_plan(&facts, &request, &plan);
        CHECK_AS(plan.reason == REASON_OLD_PLATFORM_INPUT && plan.blocked == CMP_HIDI &&
                 !plan.selected && !plan.count && !plan.consent,
                 "older platform input blocks exact takeover");
        real.fact_owners = earlier_takeover_facts;
        real.fact_owner_guard = owner_guard;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(plan.selected == CMP_HIDI && plan.count);
        real.fact_owners = NULL;
        real.fact_owner_guard = NULL;
        real.fact_hidi_timed = NULL;
        return;
    }
    if (exact && !predisabled) {
        unsigned before = fake.writes;
        setup_plan(&facts, &request, &plan);
        CHECK(!plan.count && plan.reason == REASON_UNQUALIFIED);
        if (!plan.count)
            result = apply_displayed();
        CHECK(!plan.count && fake.writes == before);
        CHECK(read_live(&ports, &platform_start, &value) == PORT_OK && value.bytes[0] == 1);
        real.fact_hidi_timed = exact_timed;
        for (i = 1; i <= 3; ++i) {
            timed_forward = (i & 1) != 0;
            timed_handback = (i & 2) != 0;
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
            setup_plan(&facts, &request, &plan);
            if (i != 3) {
                CHECK(!plan.count && plan.reason == REASON_UNQUALIFIED);
            } else {
                unsigned stand_down = 0;
                unsigned j;
                CHECK(plan.selected == CMP_HIDI && plan.consent == CMP_HIDI);
                for (j = 0; j < plan.count; ++j) {
                    const struct setup_step *step = &plan.steps[j];
                    if (step->i2c_verify == VERIFY_I2C_STOOD_DOWN) {
                        CHECK(step->i2c_timed && step->inverse_i2c_verify == VERIFY_PLATFORM_I2C);
                        stand_down = step->id;
                    }
                    if (step->object.kind == OBJ_VALUE && same_text(step->object.name, SETUP_HIDI_KEY) &&
                        same_text(step->object.value, "Start") &&
                        step->expected.presence == STATE_ABSENT)
                        staged_start = step->id;
                    if (same_object(&step->object, &rdc_file))
                        image_step = step->id;
                }
                CHECK(stand_down && stand_down < staged_start && staged_start < image_step);
            }
        }
        if (exact == 8 || exact == 11) {
            exact_cut = exact;
            exact_cut_hit = 0;
            fake.observe = exact_cut_target;
            result = apply_displayed();
            fake.observe = NULL;
            if (exact == 8)
                CHECK(exact_cut_hit && timed_forward && timed_handback && !result.restart);
            else {
                struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
                CHECK(exact_cut_hit && timed_forward && timed_handback &&
                      !exact_runtime_held && !result.restart);
                CHECK(read_live(&ports, &start, &value) == PORT_OK &&
                      value.presence == STATE_PRESENT && value.bytes[0] == 1);
            }
            exact_runtime_held = exact_cut = 0;
            CHECK(read_live(&ports, &platform_start, &value) == PORT_OK && value.bytes[0] == 1);
            real.fact_hidi_timed = NULL;
            return;
        }
        result = apply_displayed();
        CHECK(result.restart);
        if (!result.restart)
            return;
        memset(&resume, 0, sizeof(resume));
        resume.operation = SETUP_INSTALL;
        resume.mode = SETUP_INTERACTIVE;
        resume.accepted = 1;
        resume.recovery_consent = CMP_HIDI;
        if (late_stage) {
            stage_observation = exact == 18 ? STAGE_CONFIG : STAGE_LIVE;
            stage_guard_hit = 0;
            stage_conflict_assertion = "takeover continuation: status == PORT_CONFLICT";
            apply.guard = late_stage_guard;
            CHECK(ports.restart.request(&fake) == PORT_OK);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
            apply.guard = guard;
            late_rdc_registration = STAGE_ABSENT;
            CHECK(stage_guard_hit);
            CHECK(read_live(&ports, &exact_start, &value) == PORT_OK && value.presence == STATE_ABSENT);
            real.fact_hidi_timed = NULL;
            return;
        }
        if (exact == 15) {
            CHECK(ports.restart.request(&fake) == PORT_OK);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            resume.cancel = 1;
            result = setup_continue(&apply, &work, &resume);
            CHECK(result.restart && read_live(&ports, &platform_start, &value) == PORT_OK &&
                  value.bytes[0] == SERVICE_SYSTEM_START);
            CHECK(read_live(&ports, &exact_root, &value) == PORT_OK && value.presence == STATE_ABSENT);
            if (result.restart) {
                CHECK(ports.restart.request(&fake) == PORT_OK);
                CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
                result = setup_continue(&apply, &work, &resume);
                CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE);
                CHECK(fake.boot_platform_i2c && !fake.boot_rdc_i2c);
            }
            real.fact_hidi_timed = NULL;
            return;
        }
        for (i = 0; i < 2; ++i) {
            CHECK(ports.restart.request(&fake) == PORT_OK);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
            if (!i && exact == LKG_TAKEOVER_OWNER) {
                CHECK(result.restart);
                lkg_recover(&resume, 1, LKG_OWNER_MISSING);
                real.fact_hidi_timed = NULL;
                return;
            }
            if (!i && exact == LKG_TAKEOVER) {
                CHECK(result.restart);
                lkg_recover(&resume, 1, LKG_VANISHED);
                CHECK_AS(read_live(&ports, &platform_start, &value) == PORT_OK &&
                         value.presence == STATE_PRESENT && value.bytes[0] == SERVICE_SYSTEM_START &&
                         fake.boot_platform_i2c, "LKG restores and verifies the platform pointer");
                real.fact_hidi_timed = NULL;
                return;
            }
            CHECK(i ? result.code == EXIT_DONE : result.restart);
        }
        CHECK(work.inventory.components & CMP_HIDI);
        if (upgrade) {
            /* The fixture stores SCM and typed registry Start separately. */
            CHECK(read_live(&ports, &platform_start, &value) == PORT_OK &&
                  value.bytes[0] == SERVICE_DISABLED);
            CHECK(ports.registry.write(&fake, &platform_registry_start, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &platform_registry_start) == PORT_OK);
            exact_upgrade(upgrade, UPGRADE_SEQUENCE);
        }
        request.operation = SETUP_UNINSTALL;
        request.previous = CMP_HIDI;
        request.selected = 0;
        for (i = 0; i < 2; ++i) {
            struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
            timed_forward = i != 0;
            timed_handback = i == 0;
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
            setup_plan(&facts, &request, &plan);
            CHECK(!plan.removed && plan.reason == REASON_UNQUALIFIED);
            if (!plan.removed)
                result = apply_displayed();
            CHECK(read_live(&ports, &start, &value) == PORT_OK && value.bytes[0] == 1);
            CHECK(read_live(&ports, &platform_start, &value) == PORT_OK && value.bytes[0] == 4);
        }
        timed_forward = timed_handback = 1;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(plan.removed == CMP_HIDI);
        if (plan.removed) {
            struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
            unsigned boundary = 0;
            CHECK(lock_apply(&real) == PORT_OK);
            CHECK(revalidate(&real, &plan, 0) == PORT_OK);
            timed_handback = 0;
            for (i = 0; i < plan.count; ++i) {
                const struct setup_step *step = &plan.steps[i];
                if (step->ownership && same_object(&step->object, &start))
                    CHECK(apply.guard(apply.context, step, 0) == PORT_CONFLICT);
                if (step->i2c_verify == VERIFY_I2C_STOOD_DOWN)
                    boundary = step->id;
            }
            CHECK(boundary);
            timed_handback = 1;
            unlock_apply(&real);
            result = apply_displayed();
            CHECK(result.restart);
            CHECK(ports.restart.request(&fake) == PORT_OK);
            resume.operation = SETUP_UNINSTALL;
            timed_forward = 0;
            CHECK(lock_apply(&real) == PORT_OK);
            CHECK(revalidate(&real, &plan, boundary) == PORT_CONFLICT);
            unlock_apply(&real);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
            CHECK(!result.restart && read_live(&ports, &platform_start, &value) == PORT_OK &&
                  value.bytes[0] == 4);
            CHECK(read_live(&ports, &start, &value) == PORT_OK && value.bytes[0] == 4);
            timed_forward = 1;
            if (exact == 12 || exact == 17) {
                exact_cut = exact;
                exact_cut_hit = 0;
                CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
                result = setup_continue(&apply, &work, &resume);
                exact_cut = 0;
                CHECK(exact_cut_hit && !fake.boot_platform_i2c && exact_scm_start == SERVICE_DISABLED);
                CHECK(read_live(&ports, &start, &value) == PORT_OK &&
                      value.bytes[0] == (exact == 12 ? SERVICE_SYSTEM_START : SERVICE_DISABLED));
                CHECK(read_live(&ports, &platform_start, &value) == PORT_OK && value.bytes[0] == 4);
                real.fact_hidi_timed = NULL;
                return;
            }
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
            CHECK(result.restart && read_live(&ports, &platform_start, &value) == PORT_OK &&
                  value.bytes[0] == 1);
            if (result.restart) {
                CHECK(ports.restart.request(&fake) == PORT_OK);
                CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
                result = setup_continue(&apply, &work, &resume);
                CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE);
                CHECK(!(work.inventory.components & CMP_HIDI));
            }
        }
        real.fact_hidi_timed = NULL;
        return;
    }
    if (exact == 1) {
        struct setup_step unrelated;
        struct setup_affected set;
        unsigned before = exact_file_calls;
        unsigned routes = real.fact_exact_routes;
        memset(&unrelated, 0, sizeof(unrelated));
        unrelated.component = CMP_COMMON;
        unrelated.object = object(OBJ_FILE, "System32\\RDCHID.CPL", "");
        real.fact_file_effects = NULL;
        CHECK(real_legacy_effects(&real, &unrelated, 0, &set) == PORT_PENDING);
        CHECK(exact_file_calls == before);
        /* Without the common route's file facts the legacy image holds. */
        {
            struct setup_step image = unrelated;
            image.component = CMP_HIDI;
            image.action = STEP_WRITE;
            image.object = rdc_file;
            CHECK_AS(describe_set(&real, &image, 0, &set) == PORT_PENDING &&
                     exact_file_calls == before,
                     "legacy image without the file route facts holds");
        }
        real.fact_file_effects = exact_file_route;
        real.fact_exact_routes &= ~(1U << OBJ_FILE);
        CHECK(describe_set(&real, &unrelated, 0, &set) == PORT_CONFLICT &&
              exact_file_calls == before);
        /* The legacy image needs the qualified file route as well: on HPFS,
         * or NTFS without the security privilege, nothing is planned. */
        {
            struct setup_step image = unrelated;
            image.component = CMP_HIDI;
            image.action = STEP_WRITE;
            image.object = rdc_file;
            CHECK_AS(describe_set(&real, &image, 0, &set) == PORT_CONFLICT &&
                     describe_set(&real, &image, 1, &set) == PORT_CONFLICT &&
                     exact_file_calls == before,
                     "legacy image without the file route is refused");
        }
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(!plan.count && plan.reason == REASON_EVIDENCE);
        real.fact_exact_routes = routes;
        CHECK_AS(describe_set(&real, &unrelated, 0, &set) == PORT_OK &&
                 exact_file_calls == before,
                 "an unrelated file takes the common file effects");
        before = exact_file_calls;
        unrelated.object = rdc_file;
        real.fact_file_effects = NULL;
        CHECK(real_legacy_effects(&real, &unrelated, 0, &set) == PORT_PENDING);
        CHECK(exact_file_calls == before);
        real.fact_file_effects = exact_file_route;
        /* A read-only legacy image is held before planning, before its own
         * evidence is read, and is admitted again once it is writable. */
        {
            struct setup_step image = unrelated;
            unsigned routes_before = exact_route_calls;
            image.component = CMP_HIDI;
            image.action = STEP_WRITE;
            exact_read_only = 1;
            CHECK_AS(describe_set(&real, &image, 0, &set) == PORT_PENDING &&
                     exact_file_calls == before && exact_route_calls > routes_before,
                     "read-only legacy image held before planning");
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
            setup_plan(&facts, &request, &plan);
            CHECK_AS(!plan.selected && (plan.blocked & CMP_HIDI),
                     "read-only legacy image blocks the plan");
            exact_read_only = 0;
            before = exact_file_calls;
        }
        exact_runtime_held = 1;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(!plan.selected && (plan.blocked & CMP_HIDI));
        exact_runtime_held = 0;
        exact_file_held = 1;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(!plan.selected && (plan.blocked & CMP_HIDI));
        exact_file_held = 0;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    }
    if (!exact) {
        setup_plan(&facts, &request, &plan);
        CHECK(plan.reason == REASON_OLD_PLATFORM_INPUT && plan.blocked == CMP_HIDI &&
              !plan.count && !plan.consent);
        /* Build a fresh plan with old_platform_input forced off, then resume
         * the transaction with the current adapter and its normal ownership checks. */
        real.fact_owners = earlier_takeover_facts;
        real.fact_owner_guard = owner_guard;
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    }
    setup_plan(&facts, &request, &plan);
    CHECK(plan.selected == CMP_HIDI && plan.count &&
          plan.consent == (predisabled ? 0U : (unsigned)CMP_HIDI));
    if (!plan.count)
        return;
    for (i = 0; i < plan.count; ++i) {
        const struct setup_step *step = &plan.steps[i];
        if (!same_object(&step->object, &rdc_config) &&
            !same_object(&step->object, &rdc_file) &&
            !(exact && step->object.kind == OBJ_VALUE && same_text(step->object.name, SETUP_HIDI_KEY)))
            continue;
        CHECK(step->action == STEP_WRITE && step->component == CMP_HIDI);
        CHECK(step->first_original.presence == STATE_ABSENT &&
              same_snapshot(&step->expected, &step->inverse));
        if (exact && step->object.kind == OBJ_VALUE &&
            same_text(step->object.value, "DependOnService")) {
            CHECK(step->intended.type == SETUP_MULTI_SZ && step->intended.length == 2 &&
                  !memcmp(step->intended.bytes, "\0", 2));
        }
        if (same_object(&step->object, &rdc_file))
            image_step = step->id;
        if (exact && step->object.kind == OBJ_VALUE && same_text(step->object.value, "Start") &&
            step->expected.presence == STATE_ABSENT) {
            staged_start = step->id;
            CHECK(step->intended.bytes[0] == 4 &&
                  (late_stage ? step->related_count == 0 :
                   step->related_count == 1 && step->related[0].object.kind == OBJ_KEY));
        }
        ++transitions;
    }
    CHECK(!exact || (staged_start && staged_start < image_step));
    CHECK(transitions == (exact ? 9U : 3U));
    if (exact == 1) {
        unsigned before = fake.writes;
        exact_runtime_held = 1;
        result = apply_displayed();
        exact_runtime_held = 0;
        CHECK(result.code == EXIT_REFUSED && fake.writes == before);
        CHECK(read_live(&ports, &rdc_file, &value) == PORT_OK && value.presence == STATE_ABSENT);
    }
    if (exact >= 30 && exact <= 33) {
        struct setup_snapshot image;
        int inverse = exact >= 32;
        const struct setup_object *target = exact % 2 == 0 ? &exact_root : &exact_image_path;
        if (inverse) {
            exact_cut = 2;
            exact_cut_hit = 0;
            fake.split_file_flush = 1;
            fake.observe = exact_cut_target;
            result = apply_displayed();
            fake.observe = NULL;
            cut_before_intent = 0;
            CHECK(exact_cut_hit && result.code != EXIT_DONE);
            fake_power_loss(&fake);
            memset(&resume, 0, sizeof(resume));
            resume.operation = SETUP_INSTALL;
            resume.mode = SETUP_INTERACTIVE;
            resume.accepted = resume.cancel = 1;
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        }
        CHECK(read_live(&ports, &rdc_file, &image) == PORT_OK &&
              image.presence == (inverse ? STATE_PRESENT : STATE_ABSENT));
        placement_hit = 0;
        placement_writes = 0;
        placement_drift = exact % 2 + 1;
        fake.observe = observe_placement;
        apply.guard = late_placement_guard;
        result = inverse ? setup_continue(&apply, &work, &resume) : apply_displayed();
        apply.guard = guard;
        fake.observe = NULL;
        CHECK(placement_hit && !result.restart);
        CHECK_AS(!placement_writes && read_live(&ports, &rdc_file, &value) == PORT_OK &&
                 same_snapshot(&value, &image),
                 inverse ? (exact == 32 ? "changed root blocks inverse placement" :
                                          "changed registration blocks inverse placement") :
                           (exact == 30 ? "changed root blocks first placement" :
                                          "changed registration blocks first placement"));
        CHECK(read_live(&ports, target, &value) == PORT_OK &&
              same_snapshot(&value, &placement_foreign));
        return;
    }
    if (exact == 7) {
        exact_cut = 7;
        exact_cut_hit = 0;
        fake.observe = exact_cut_target;
        result = apply_displayed();
        fake.observe = NULL;
        exact_forward_held = 0;
        CHECK(exact_cut_hit && !result.restart);
        CHECK(read_live(&ports, &rdc_file, &value) == PORT_OK && value.presence == STATE_ABSENT);
        return;
    }
    if (exact > 1 && exact < 9) {
        struct setup_object target = exact == 2 ? rdc_file :
            exact == 3 ? object(OBJ_KEY, SETUP_HIDI_KEY, "") :
                         object(OBJ_VALUE, SETUP_HIDI_KEY, "Group");
        struct setup_object foreign = object(OBJ_VALUE, SETUP_HIDI_KEY, "Foreign");
        unsigned tries, residual = 0;
        exact_cut = exact;
        exact_cut_hit = 0;
        fake.split_file_flush = 1;
        fake.observe = exact_cut_target;
        result = apply_displayed();
        fake.observe = NULL;
        cut_before_intent = 0;
        CHECK(exact_cut_hit && result.code != EXIT_DONE);
        fake_power_loss(&fake);
        CHECK(read_live(&ports, &target, &value) == PORT_OK && value.presence == STATE_PRESENT);
        if (exact == 5) {
            fixture_dword(&value, 23);
            CHECK(ports.registry.write(&fake, &foreign, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &foreign) == PORT_OK);
        }
        memset(&resume, 0, sizeof(resume));
        resume.operation = SETUP_INSTALL;
        resume.mode = SETUP_INTERACTIVE;
        resume.accepted = resume.cancel = 1;
        if (exact == 2) {
            exact_file_held = 1;
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
            CHECK(read_live(&ports, &rdc_file, &value) == PORT_OK && value.presence == STATE_PRESENT);
            exact_file_held = 0;
        }
        if (exact == 6) {
            struct setup_object key = object(OBJ_KEY, SETUP_HIDI_KEY, "");
            struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
            struct setup_snapshot group = value;
            CHECK(read_live(&ports, &key, &value) == PORT_OK && value.type == SETUP_KEY_CREATION);
            /* Model recreation with the same typed values under a different class tag. */
            value.bytes[0] ^= 1;
            CHECK(ports.registry.write(&fake, &key, &missing) == PORT_OK);
            CHECK(ports.registry.write(&fake, &key, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &key) == PORT_OK);
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            CHECK(lock_apply(&real) == PORT_OK);
            CHECK(apply_facts(&real, &facts) == PORT_OK);
            for (i = 0; i < plan.count; ++i)
                if (same_object(&plan.steps[i].object, &target))
                    CHECK(apply.guard(apply.context, &plan.steps[i], 0) == PORT_CONFLICT);
            unlock_apply(&real);
            result = setup_continue(&apply, &work, &resume);
            CHECK(read_live(&ports, &target, &value) == PORT_OK && same_snapshot(&value, &group));
            CHECK(read_live(&ports, &start, &value) == PORT_OK && value.presence == STATE_PRESENT);
            return;
        }
        for (tries = 0; tries < 3; ++tries) {
            result = setup_inspect(&apply, &work, &resume.displayed);
            if (result.code != EXIT_PENDING)
                break;
            result = setup_continue(&apply, &work, &resume);
            for (i = 0; i < result.target_count; ++i)
                if (result.targets[i].step_id == staged_start && result.targets[i].member_id == 1 &&
                    result.targets[i].status == PORT_CONFLICT)
                    residual = 1;
            if (result.restart)
                CHECK(ports.restart.request(&fake) == PORT_OK);
        }
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE);
        CHECK(read_live(&ports, &target, &value) == PORT_OK &&
              value.presence == (exact == 3 ? STATE_PRESENT : STATE_ABSENT));
        CHECK(read_live(&ports, &rdc_file, &value) == PORT_OK && value.presence == STATE_ABSENT);
        if (exact == 3) {
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
            CHECK(facts.legacy_hidi_retained_root);
            setup_plan(&facts, &request, &plan);
            CHECK(plan.selected == CMP_HIDI && plan.restart);
            result = apply_displayed();
            CHECK(result.restart);
            CHECK(ports.restart.request(&fake) == PORT_OK);
            resume.cancel = 0;
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
            CHECK(result.code == EXIT_DONE);
        }
        if (exact == 5) {
            struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
            CHECK(read_live(&ports, &start, &value) == PORT_OK && value.presence == STATE_ABSENT);
            CHECK(read_live(&ports, &foreign, &value) == PORT_OK &&
                  value.presence == STATE_PRESENT && value.bytes[0] == 23);
            CHECK(residual);
        }
        return;
    }
    if (late_stage) {
        stage_observation = exact == 18 ? STAGE_CONFIG : STAGE_LIVE;
        stage_guard_hit = 0;
        stage_conflict_assertion = "ordinary install: status == PORT_CONFLICT";
        apply.guard = late_stage_guard;
        result = apply_displayed();
        apply.guard = guard;
        late_rdc_registration = STAGE_ABSENT;
        CHECK(stage_guard_hit);
        CHECK(!result.restart && read_live(&ports, &exact_start, &value) == PORT_OK &&
              value.presence == STATE_ABSENT);
        return;
    }
    if (exact == 25 || exact == 26 || exact == 43) {
        activation_drift = exact == 25 ? 1 : exact == 26 ? 2 : 4;
        activation_hit = 0;
        apply.guard = late_activation_guard;
        result = apply_displayed();
        apply.guard = guard;
        CHECK(activation_hit);
        if (exact == 43)
            CHECK_AS(!result.restart && read_live(&ports, &exact_start, &value) == PORT_OK &&
                     (value.presence == STATE_ABSENT ||
                      (value.presence == STATE_PRESENT && value.type == SETUP_DWORD &&
                       value.bytes[0] == SERVICE_DISABLED)), "unready bus blocks forward activation");
        else
            CHECK_AS(!result.restart && read_live(&ports, &exact_start, &value) == PORT_OK &&
                     value.presence == STATE_PRESENT && value.type == SETUP_DWORD &&
                     value.bytes[0] == SERVICE_DISABLED, "changed staging blocks forward activation");
        return;
    }
    if (exact == LKG_FORWARD_CUT) {
        lkg_cut_hit = 0;
        fake.observe = lkg_activation_cut;
        result = apply_displayed();
        fake.observe = NULL;
        cut_before_intent = 0;
        CHECK(lkg_cut_hit && !result.restart &&
              read_live(&ports, &exact_start, &value) == PORT_OK &&
              value.presence == STATE_PRESENT && value.bytes[0] == SERVICE_SYSTEM_START);
        strcpy(real.package_dir, real.install_dir);
        memset(&resume, 0, sizeof(resume));
        resume.operation = SETUP_INSTALL;
        resume.mode = SETUP_INTERACTIVE;
        resume.accepted = 1;
        lkg_recover(&resume, 1, LKG_CUT);
        return;
    }
    result = apply_displayed();
    if (!exact) {
        real.fact_owners = NULL;
        real.fact_owner_guard = NULL;
    }
    CHECK(result.code == EXIT_RESTART);
    CHECK(ports.services.configuration(&fake, &platform_start, &value) == PORT_OK &&
          value.presence == STATE_PRESENT && value.bytes[0] == 4);
    if (exact) {
        struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
        CHECK(ports.registry.read(&fake, &start, &value) == PORT_OK &&
              value.presence == STATE_PRESENT && value.bytes[0] == 1);
    } else
        CHECK(ports.services.configuration(&fake, &rdc_config, &value) == PORT_OK &&
          (predisabled ? value.presence == STATE_PRESENT && value.bytes[0] == 1 :
                         value.presence == STATE_ABSENT));
    if (exact == 13 && result.restart) {
        struct setup_snapshot changed;
        CHECK(read_live(&ports, &rdc_file, &changed) == PORT_OK && changed.presence == STATE_PRESENT);
        changed.bytes[0] ^= 1;
        CHECK(ports.files.replace(&fake, &rdc_file, &changed) == PORT_OK);
        CHECK(ports.files.flush_file(&fake, &rdc_file) == PORT_OK);
        CHECK(ports.files.flush_namespace(&fake, &rdc_file) == PORT_OK);
        CHECK(ports.restart.request(&fake) == PORT_OK);
        memset(&resume, 0, sizeof(resume));
        resume.operation = SETUP_INSTALL;
        resume.mode = SETUP_INTERACTIVE;
        resume.accepted = 1;
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        result = setup_continue(&apply, &work, &resume);
        CHECK(fake.boot_rdc_i2c && fake.last_verify == VERIFY_RDC_I2C);
        CHECK(result.code != EXIT_DONE && !(work.inventory.components & CMP_HIDI));
        return;
    }
    if (result.code != EXIT_RESTART)
        return;
    strcpy(real.package_dir, real.install_dir);
    if (exact >= LKG_NORMAL && exact <= LKG_NO_REBOOT) {
        memset(&resume, 0, sizeof(resume));
        resume.operation = SETUP_INSTALL;
        resume.mode = SETUP_INTERACTIVE;
        resume.accepted = 1;
        resume.cancel = exact == LKG_NORMAL;
        lkg_recover(&resume, exact != LKG_NORMAL,
                    exact == LKG_FOREIGN ? LKG_CHANGED_VALUE :
                    exact == LKG_MISSING_START ? LKG_PARTIAL :
                    exact == LKG_WRONG_SELECTION ? LKG_STALE_FAILED :
                    exact == LKG_CURRENT_FAILED ? LKG_FAILED_CURRENT :
                    exact == LKG_CURRENT_MISMATCH ? LKG_WRONG_CURRENT :
                    exact == LKG_NORMAL ? LKG_NORMAL_REBOOT :
                    exact == LKG_NO_REBOOT ? LKG_SAME_BOOT : LKG_VANISHED);
        return;
    }
    if (exact == LKG_UNREADABLE || exact == LKG_UNREADY) {
        memset(&resume, 0, sizeof(resume));
        resume.operation = SETUP_INSTALL;
        resume.mode = SETUP_INTERACTIVE;
        resume.accepted = 1;
        lkg_recover(&resume, 1, exact == LKG_UNREADABLE ? LKG_READ_FAILED : LKG_READ_PENDING);
        return;
    }
    CHECK(ports.restart.request(&fake) == PORT_OK);
    memset(&resume, 0, sizeof(resume));
    resume.operation = SETUP_INSTALL;
    resume.mode = SETUP_INTERACTIVE;
    resume.accepted = 1;
    CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
    if (!predisabled)
        input_lost = 1;
    result = setup_continue(&apply, &work, &resume);
    if (!predisabled) {
        CHECK(result.code == EXIT_FAILED && result.reason == REASON_RECOVERY && !result.restart);
        CHECK(ports.services.configuration(&fake, &rdc_config, &value) == PORT_OK &&
              value.presence == STATE_ABSENT);
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        resume.cancel = 1;
        resume.recovery_consent = CMP_HIDI;
    } else {
        unsigned owned = 0;
        CHECK(result.code == EXIT_DONE);
        CHECK(work.progress[work.active].calibration.scope == CMP_HIDI);
        for (i = 0; i < work.inventory.count; ++i) {
            const struct setup_entry *entry = &work.inventory.entries[i];
            if (!same_object(&entry->object, &rdc_config) &&
                !same_object(&entry->object, &rdc_file) &&
                !(exact && entry->object.kind == OBJ_VALUE &&
                  same_text(entry->object.name, SETUP_HIDI_KEY)))
                continue;
            CHECK((entry->flags & ENTRY_OWNED) && entry->owners == CMP_HIDI);
            CHECK(entry->original.presence == STATE_ABSENT &&
                  entry->installed.presence == STATE_PRESENT);
            ++owned;
        }
        CHECK(owned == (exact ? 8U : 2U));
        CHECK(ports.files.inspect(&fake, &rdc_file, &value) == PORT_OK &&
              value.presence == STATE_PRESENT);
        if (exact && upgrade)
            exact_upgrade(upgrade, exact == 19 ? UPGRADE_CHANGED_IMAGE :
                          exact == 20 ? UPGRADE_UNCHECKPOINTED_START :
                          exact == 28 ? UPGRADE_CHANGED_BEFORE_INVERSE :
                          exact == 29 ? UPGRADE_CHANGED_BEFORE_REPLACEMENT :
                          exact == 34 ? UPGRADE_SAME_BOOT_IMAGE :
                          exact == 35 ? UPGRADE_SAME_BOOT_PATH :
                          exact == 36 ? UPGRADE_WAIT_REVERSE_IMAGE :
                          exact == 37 ? UPGRADE_WAIT_REVERSE_PATH :
                          exact == 38 ? UPGRADE_WAIT_FORWARD_IMAGE :
                          exact == 39 ? UPGRADE_WAIT_FORWARD_PATH :
                          exact == 40 ? UPGRADE_TAG_BEFORE_INVERSE :
                          exact == 41 ? UPGRADE_WAIT_REVERSE_TAG :
                          exact == 42 ? UPGRADE_BOOT_REVERSE_TAG :
                          exact == 46 ? UPGRADE_FIRST_REVERSE :
                          exact == 45 ? UPGRADE_FIRST_FORWARD :
                          exact == LKG_UPGRADE_CANCEL ? UPGRADE_LKG_CANCEL :
                          exact == LKG_UPGRADE_CONTINUE ? UPGRADE_LKG_CONTINUE : UPGRADE_SEQUENCE);
        if (exact == 19 || exact == 20 || exact == 28 || exact == 29 || exact >= 34)
            return;
        request.operation = SETUP_UNINSTALL;
        request.previous = CMP_HIDI;
        request.selected = 0;
        if (exact) {
            struct setup_object foreign = object(OBJ_VALUE, SETUP_HIDI_KEY, "Foreign");
            fixture_dword(&value, 23);
            CHECK(ports.registry.write(&fake, &foreign, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &foreign) == PORT_OK);
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
            setup_plan(&facts, &request, &plan);
            CHECK(!plan.removed && (plan.blocked & CMP_HIDI));
            CHECK(ports.registry.read(&fake, &foreign, &value) == PORT_OK &&
                  value.presence == STATE_PRESENT && value.bytes[0] == 23);
            CHECK(ports.registry.write(&fake, &foreign, &missing) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &foreign) == PORT_OK);
        }
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        if (exact) {
            struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
            unsigned before;
            takeover_seed(OBJ_START, "plathidi", on, sizeof(on));
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
            setup_plan(&facts, &request, &plan);
            before = fake.writes;
            CHECK(!plan.removed && plan.reason == REASON_STAND_DOWN);
            if (!plan.removed)
                result = apply_displayed();
            CHECK(fake.writes == before);
            CHECK(read_live(&ports, &start, &value) == PORT_OK && value.bytes[0] == 1);
            CHECK(read_live(&ports, &platform_start, &value) == PORT_OK && value.bytes[0] == 1);
            takeover_seed(OBJ_START, "plathidi", off, sizeof(off));
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        }
        if (exact == 1) {
            fixture_dword(&value, 125);
            CHECK(ports.registry.write(&fake, &exact_setting, &value) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &exact_setting) == PORT_OK);
            CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        }
        setup_plan(&facts, &request, &plan);
        CHECK(plan.removed == CMP_HIDI && plan.count && !plan.consent);
        {
            unsigned i;
            for (i = 0; i < plan.count; ++i)
                CHECK(plan.steps[i].object.kind != OBJ_START ||
                      strcmp(plan.steps[i].object.name, platform_start.name));
        }
        resume.operation = SETUP_UNINSTALL;
        if (exact == 9 || exact == 10) {
            struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
            late_platform_enable = exact - 8;
            late_guard_hit = 0;
            apply.revalidate = late_revalidate;
            result = apply_displayed();
            late_platform_enable = 0;
            apply.revalidate = revalidate;
            if (exact == 9)
                CHECK(late_guard_hit && !fake.boot_platform_i2c && !result.restart);
            else
                CHECK(late_guard_hit && !fake.boot_platform_i2c && result.restart == 0);
            CHECK(read_live(&ports, &start, &value) == PORT_OK && value.bytes[0] == 1);
            return;
        }
        result = apply_displayed();
        CHECK(result.code == EXIT_PENDING && result.restart);
        CHECK(ports.restart.request(&fake) == PORT_OK);
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
    }
    exact_cut = exact == 14 || exact == 22 || exact == 23 || exact == 24 || exact == 27 ? exact : 0;
    exact_cut_hit = 0;
    fake.observe = exact_cut_target;
    result = setup_continue(&apply, &work, &resume);
    fake.observe = NULL;
    exact_cut = 0;
    if (exact == 24 || exact == 27) {
        const struct setup_progress *progress;
        struct setup_snapshot start, path, root;
        CHECK(exact_cut_hit && cut_before_intent && !result.restart);
        cut_before_intent = 0;
        fake_power_loss(&fake);
        CHECK(read_live(&ports, &rdc_file, &value) == PORT_OK && value.presence == STATE_PRESENT);
        CHECK(read_live(&ports, &exact_start, &start) == PORT_OK &&
              start.presence == (exact == 24 ? STATE_PRESENT : STATE_ABSENT));
        CHECK(read_live(&ports, &exact_image_path, &path) == PORT_OK &&
              path.presence == start.presence);
        CHECK(read_live(&ports, &exact_root, &root) == PORT_OK && root.presence == STATE_PRESENT);
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        progress = &work.progress[work.active];
        CHECK(progress->forward_only && progress->inflight &&
              same_object(&work.saved.steps[progress->inflight - 1].object, &rdc_file));
        result = setup_continue(&apply, &work, &resume);
        CHECK_AS(!result.restart && read_live(&ports, &rdc_file, &value) == PORT_OK &&
                 value.presence == STATE_PRESENT, "changed registration blocks pending image retirement");
        CHECK(read_live(&ports, &exact_start, &value) == PORT_OK && same_snapshot(&value, &start));
        CHECK(read_live(&ports, &exact_image_path, &value) == PORT_OK && same_snapshot(&value, &path));
        CHECK(read_live(&ports, &exact_root, &value) == PORT_OK && same_snapshot(&value, &root));
        return;
    }
    if (exact == 22 || exact == 23) {
        const struct setup_progress *progress;
        struct setup_snapshot foreign;
        CHECK(exact_cut_hit && cut_before_intent && !result.restart);
        cut_before_intent = 0;
        fake_power_loss(&fake);
        fixture_dword(&foreign, 23);
        CHECK(read_live(&ports, &rdc_file, &value) == PORT_OK &&
              value.presence == (exact == 22 ? STATE_ABSENT : STATE_PRESENT));
        CHECK(read_live(&ports, &exact_start, &value) == PORT_OK && value.presence == STATE_ABSENT);
        CHECK(read_live(&ports, &exact_foreign, &value) == PORT_OK && same_snapshot(&value, &foreign));
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        progress = &work.progress[work.active];
        CHECK(progress->forward_only && progress->inflight &&
              same_object(&work.saved.steps[progress->inflight - 1].object, &rdc_file));
        if (exact == 23) {
            result = setup_continue(&apply, &work, &resume);
            CHECK_AS(read_live(&ports, &rdc_file, &value) == PORT_OK &&
                     value.presence == STATE_PRESENT, "foreign value blocks a pending image retirement");
            CHECK(read_live(&ports, &exact_foreign, &value) == PORT_OK && same_snapshot(&value, &foreign));
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            CHECK(ports.registry.write(&fake, &exact_foreign, &missing) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &exact_foreign) == PORT_OK);
        }
        result = setup_continue(&apply, &work, &resume);
        CHECK(read_live(&ports, &exact_foreign, &value) == PORT_OK &&
              same_snapshot(&value, exact == 22 ? &foreign : &missing));
    }
    if (exact == 14) {
        CHECK(exact_cut_hit && !result.restart);
        CHECK(read_live(&ports, &exact_foreign, &value) == PORT_OK && value.bytes[0] == 23);
    }
    if (result.restart) {
        CHECK(ports.services.configuration(&fake, &platform_start, &value) == PORT_OK &&
              value.presence == STATE_PRESENT && value.bytes[0] == (predisabled ? 4 : 1));
        CHECK(ports.restart.request(&fake) == PORT_OK);
        CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
        result = setup_continue(&apply, &work, &resume);
    }
    /* The fixture qualifies the driver routes. Shared monitor cleanup
     * stays held without the separate agent qualification. */
    CHECK(exact ? result.code == EXIT_PENDING && result.reason == REASON_LOADED :
          predisabled ? result.code == EXIT_PENDING && result.reason == REASON_UNQUALIFIED :
                        result.code == EXIT_FAILED && result.reason == REASON_RECOVERY);
    CHECK(!result.restart);
    if (exact == 14 || exact == 22) {
        int retained = 0;
        for (i = 0; i < result.target_count; ++i) {
            const struct setup_target_result *target = &result.targets[i];
            if (target->step_id && !target->member_id &&
                same_object(&work.saved.steps[target->step_id - 1].object, &exact_root) &&
                target->status == PORT_CONFLICT && target->reason == REASON_RECOVERY)
                retained = 1;
        }
        CHECK(retained);
    }
    result = setup_inspect(&apply, &work, &resume.displayed);
    if (exact == 22) {
        CHECK_AS(result.code == EXIT_DONE && !resume.displayed.sequence,
                 "interrupted retention closes the journal");
        if (resume.displayed.sequence)
            return;
    } else {
        CHECK(result.code == EXIT_DONE);
    }
    CHECK(!(work.inventory.components & CMP_HIDI));
    CHECK(!resume.displayed.sequence);
    CHECK(ports.services.configuration(&fake, &platform_start, &value) == PORT_OK &&
          value.presence == STATE_PRESENT && value.bytes[0] == (predisabled ? 4 : 1));
    CHECK(ports.services.configuration(&fake, &rdc_config, &value) == PORT_OK &&
          value.presence == STATE_ABSENT);
    CHECK(ports.files.inspect(&fake, &rdc_file, &value) == PORT_OK &&
          value.presence == STATE_ABSENT);
    if (exact) {
#define NAME(s) s,
        static const char *const names[] = { SETUP_HIDI_VALUES(NAME) };
#undef NAME
        struct setup_object key = object(OBJ_KEY, SETUP_HIDI_KEY, "");
        struct setup_snapshot tag;
        CHECK(read_live(&ports, &key, &tag) == PORT_OK && tag.type == SETUP_KEY_CREATION);
        for (i = 0; i < LENGTH(names); ++i) {
            struct setup_object field = object(OBJ_VALUE, SETUP_HIDI_KEY, names[i]);
            CHECK(read_live(&ports, &field, &value) == PORT_OK && value.presence == STATE_ABSENT);
        }
        if (exact == 14 || exact == 22) {
            CHECK(ports.registry.write(&fake, &exact_foreign, &missing) == PORT_OK);
            CHECK(ports.registry.flush(&fake, &exact_foreign) == PORT_OK);
        }
        request.operation = SETUP_INSTALL;
        request.previous = 0;
        request.selected = CMP_HIDI;
        value = tag;
        value.bytes[0] ^= 1;
        CHECK(ports.registry.write(&fake, &key, &missing) == PORT_OK);
        CHECK(ports.registry.write(&fake, &key, &value) == PORT_OK);
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(!(plan.selected & CMP_HIDI));
        CHECK(ports.registry.write(&fake, &key, &missing) == PORT_OK);
        CHECK(ports.registry.write(&fake, &key, &tag) == PORT_OK);
        CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
        setup_plan(&facts, &request, &plan);
        CHECK(plan.selected == CMP_HIDI && plan.restart);
        if (plan.selected == CMP_HIDI) {
            result = apply_displayed();
            CHECK(result.restart);
            CHECK(ports.restart.request(&fake) == PORT_OK);
            resume.operation = SETUP_INSTALL;
            CHECK(setup_inspect(&apply, &work, &resume.displayed).code == EXIT_PENDING);
            result = setup_continue(&apply, &work, &resume);
            CHECK(result.code == EXIT_DONE);
            CHECK(read_live(&ports, &key, &value) == PORT_OK && same_snapshot(&tag, &value));
            CHECK(read_live(&ports, &exact_start, &value) == PORT_OK &&
                  value.presence == STATE_PRESENT && value.bytes[0] == SERVICE_SYSTEM_START);
            if (exact == 1)
                CHECK(read_live(&ports, &exact_setting, &value) == PORT_OK &&
                      value.presence == STATE_PRESENT && value.bytes[0] == 125);
        }
    }
}

static enum setup_status calibration_admission(struct real_system *r, int enter)
{
    (void)r;
    lock_event(enter ? "A" : "a");
    return enter ? admission_status : PORT_OK;
}

static enum setup_status calibration_store(int enter)
{
    lock_event(enter ? "S" : "s");
    return enter ? store_status : PORT_OK;
}

static void apply_lock_composition(void)
{
    real.calibration_lock = calibration_admission;
    core_status = PORT_FAILURE;
    lock_order[0] = 0;
    CHECK(lock_apply(&real) == PORT_FAILURE && !state.locked && !strcmp(lock_order, "C"));

    core_status = PORT_PENDING;
    admission_status = PORT_CONFLICT;
    lock_order[0] = 0;
    CHECK(lock_apply(&real) == PORT_CONFLICT && !state.locked && !strcmp(lock_order, "CAc"));

    admission_status = PORT_OK;
    lock_order[0] = 0;
    CHECK(lock_apply(&real) == PORT_PENDING && state.locked && !strcmp(lock_order, "CA"));
    CHECK(lock_apply(&real) == PORT_CONFLICT && !strcmp(lock_order, "CA"));
    unlock_apply(&real);
    CHECK(!state.locked && !strcmp(lock_order, "CAac"));

    core_status = PORT_OK;
    lock_order[0] = 0;
    CHECK(lock_apply(&real) == PORT_OK && !strcmp(lock_order, "CA"));
    unlock_apply(&real);
    CHECK(!state.locked && !strcmp(lock_order, "CAac"));

    real.calibration_store_lock = calibration_store;
    store_status = PORT_CONFLICT;
    lock_order[0] = 0;
    CHECK(lock_apply(&real) == PORT_CONFLICT && !state.locked && !strcmp(lock_order, "CASac"));

    store_status = PORT_OK;
    lock_order[0] = 0;
    CHECK(lock_apply(&real) == PORT_OK && state.locked && !strcmp(lock_order, "CAS"));
    unlock_apply(&real);
    CHECK(!state.locked && !strcmp(lock_order, "CASsac"));
    real.calibration_store_lock = NULL;
    real.calibration_lock = NULL;
}

#include "trecorded.inc"

int main(int argc, char **argv)
{
    enum setup_os os;
    if (argc == 2 && !strcmp(argv[1], "facts"))
        return i2c_facts();
    if (argc != 3 && argc != 4)
        return 2;
    if (!strcmp(argv[1], "recorded")) {
        plan.steps = steps;
        plan.capacity = SETUP_LIMIT;
        recorded_machines(argv[2], argv[3]);
        printf("Recorded machines: %u failures\n", failures);
        return failures != 0;
    }
    fixture();
    if (!strcmp(argv[1], "takeover")) {
        takeover_apply(argv[2], 0, 0, NULL);
        takeover_apply(argv[2], 1, 0, NULL);
        printf("I2C apply: %u failures\n", failures);
        return failures != 0;
    }
    if (!strcmp(argv[1], "shell-items")) {
        legacy_install(argv[2], NULL, OS_NT40, 2);
        printf("Shell exact plan: %u failures\n", failures);
        return failures != 0;
    }
    if (!strcmp(argv[1], "last-known-good") && argc == 4) {
        enum setup_os os;
        lkg_select_formats();
        /* The SCM install route has facts rows for every legacy version. */
        for (os = OS_NT31; os <= OS_NT40; ++os) {
            printf("Last Known Good OS row %u\n", (unsigned)os);
            legacy_install(argv[2], NULL, os, 1);
            legacy_install(argv[2], NULL, os, 2);
            legacy_install(argv[2], NULL, os, 3);
            legacy_install(argv[2], NULL, os, 4);
        }
        takeover_apply(argv[2], 1, LKG_NORMAL, NULL);
        takeover_apply(argv[2], 1, LKG_CHANGED, NULL);
        takeover_apply(argv[2], 1, LKG_FOREIGN, NULL);
        takeover_apply(argv[2], 1, LKG_MISSING_START, NULL);
        takeover_apply(argv[2], 1, LKG_WRONG_SELECTION, NULL);
        takeover_apply(argv[2], 1, LKG_CURRENT_FAILED, NULL);
        takeover_apply(argv[2], 1, LKG_CURRENT_MISMATCH, NULL);
        takeover_apply(argv[2], 1, LKG_NO_REBOOT, NULL);
        takeover_apply(argv[2], 0, LKG_TAKEOVER, NULL);
        takeover_apply(argv[2], 0, LKG_TAKEOVER_OWNER, NULL);
        takeover_apply(argv[2], 1, LKG_FORWARD_CUT, NULL);
        takeover_apply(argv[2], 1, LKG_UNREADABLE, NULL);
        takeover_apply(argv[2], 1, LKG_UNREADY, NULL);
        takeover_apply(argv[2], 1, LKG_UPGRADE_CANCEL, argv[3]);
        takeover_apply(argv[2], 1, LKG_UPGRADE_CONTINUE, argv[3]);
        printf("Last Known Good: %u failures\n", failures);
        return failures != 0;
    }
    if (!strcmp(argv[1], "legacy-exact")) {
        unsigned cut;
        takeover_apply(argv[2], 0, EXACT_OLD_PLATFORM_INPUT, NULL);
        takeover_apply(argv[2], 0, 1, argc == 4 ? argv[3] : NULL);
        takeover_apply(argv[2], 1, 46, argc == 4 ? argv[3] : NULL);
        takeover_apply(argv[2], 1, 45, argc == 4 ? argv[3] : NULL);
        takeover_apply(argv[2], 0, 8, NULL);
        takeover_apply(argv[2], 0, 11, NULL);
        takeover_apply(argv[2], 0, 12, NULL);
        takeover_apply(argv[2], 0, 15, NULL);
        takeover_apply(argv[2], 0, 17, NULL);
        takeover_apply(argv[2], 1, 13, NULL);
        takeover_apply(argv[2], 1, 14, NULL);
        takeover_apply(argv[2], 1, 22, NULL);
        takeover_apply(argv[2], 1, 23, NULL);
        takeover_apply(argv[2], 1, 24, NULL);
        takeover_apply(argv[2], 1, 25, NULL);
        takeover_apply(argv[2], 1, 26, NULL);
        takeover_apply(argv[2], 1, 27, NULL);
        takeover_apply(argv[2], 1, 43, NULL);
        takeover_apply(argv[2], 0, 18, NULL);
        takeover_apply(argv[2], 1, 18, NULL);
        takeover_apply(argv[2], 0, 21, NULL);
        takeover_apply(argv[2], 1, 21, NULL);
        if (argc == 4) {
            takeover_apply(argv[2], 1, 19, argv[3]);
            takeover_apply(argv[2], 1, 20, argv[3]);
            takeover_apply(argv[2], 1, 28, argv[3]);
            takeover_apply(argv[2], 1, 29, argv[3]);
            takeover_apply(argv[2], 1, 34, argv[3]);
            for (cut = 35; cut <= 42; ++cut)
                takeover_apply(argv[2], 1, cut, argv[3]);
        }
        for (cut = 30; cut <= 33; ++cut)
            takeover_apply(argv[2], 1, cut, NULL);
        takeover_apply(argv[2], 1, 9, NULL);
        takeover_apply(argv[2], 1, 10, NULL);
        for (cut = 1; cut <= 7; ++cut)
            takeover_apply(argv[2], 1, cut, argc == 4 ? argv[3] : NULL);
        printf("Legacy exact apply: %u failures\n", failures);
        return failures != 0;
    }
    fake_ports(&fake, &ports);
    s5_effects_inverse();
    for (os = OS_NT31; os <= OS_NT40; ++os) {
        printf("Legacy facts OS row %u\n", (unsigned)os);
        legacy_install(argv[1], argv[2], os, 0);
    }
    shell_list_census();
    fake_ports(&fake, &ports);
    s5_effects_inverse();
    media_removal = 1;
    legacy_install(argv[1], argv[2], OS_NT40, 0);
    fake_ports(&fake, &ports);
    s5_effects_inverse();
    media_removal = 2;
    legacy_install(argv[1], argv[2], OS_NT40, 0);
    for (logon_cut = 1, logon_whole = 0; !logon_whole; logon_cut += LOGON_CUT_STRIDE) {
        unsigned before = failures;
        fake_ports(&fake, &ports);
        s5_effects_inverse();
        media_removal = 1;
        legacy_install(argv[1], argv[2], OS_NT40, 0);
        if (failures != before) {
            printf("Logon run cut at write %u\n", logon_cut);
            if (failures > 40)
                break;
        }
    }
    CHECK_AS(logon_cut > 100, "the logon run is cut at many points");
    logon_cut = 0;
    media_removal = 0;
    apply_lock_composition();
    {
        static struct setup_ports family_ports;
        static struct setup_apply_port family_apply;
        real.family = SETUP_NT34;
        CHECK(!real_ports(&real, &family_ports, &family_apply));
        CHECK(family_apply.calibration_scope == (CMP_HIDI | CMP_SERIAL | CMP_HOSTED));
    }
    printf("Real facts: %u failures\n", failures);
    return failures != 0;
}
