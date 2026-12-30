/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "setupcore.h"
#include "../../../include/rdchver.h"
#ifndef PLAN_ONLY
#include "fakesys.h"
#endif

static struct setup_system sys;
static struct setup_request req;
static struct setup_plan plan;
static struct setup_step steps[SETUP_LIMIT];
static struct setup_entry live[SETUP_LIMIT], source[32];
#ifndef PLAN_ONLY
static struct fake_system fake;
static struct setup_ports ports;
#define NO_PORT_CALLS (!fake.calls)
#else
#define NO_PORT_CALLS 1
#endif
static unsigned checks, failures;

#define CHECK(x) do { ++checks; if (!(x)) { ++failures; \
    printf("FAIL line %u: %s\n", (unsigned)__LINE__, #x); } } while (0)

static struct setup_snapshot number(unsigned long n)
{
    struct setup_snapshot s = { STATE_PRESENT, SETUP_DWORD, 4, { 0 } };
    unsigned i;
    for (i = 0; i < 4; ++i)
        s.bytes[i] = (unsigned char)(n >> (8 * i));
    return s;
}

static struct setup_entry *entry(enum setup_kind kind, const char *name,
                                 const char *value, struct setup_snapshot s)
{
    struct setup_entry *e = &live[sys.entry_count++];
    e->object.kind = kind;
    strcpy(e->object.name, name);
    strcpy(e->object.value, value);
    e->live = s;
    return e;
}

static const char *const files[] = {
    "System32\\Drivers\\RDCPS2.SYS", "System32\\Drivers\\RDCSMB.SYS",
    "System32\\Drivers\\RDCHIDI.SYS", "RDCHID\\SETUP.EXE",
    "RDCHID\\RDCHMON.EXE", "RDCHID\\README.TXT", "RDCHID\\SETTINGS.TXT",
    "RDCHID\\RDCHCFN.EXE", "RDCHID\\RDCHCF32.EXE", "System32\\RDCHID.CPL"
};
static const char ps2_params[] = "Services\\RDCPS2\\Parameters";
static const char retained[] = "Software\\RDC\\WinHid\\Retained\\RDCPS2";
static struct setup_snapshot absent = { STATE_ABSENT, 0, 0, { 0 } };

static void seed(void)
{
    unsigned i;
    memset(&sys, 0, sizeof(sys));
    memset(&req, 0, sizeof(req));
    memset(&plan, 0, sizeof(plan));
    memset(live, 0, sizeof(live));
    memset(source, 0, sizeof(source));
#ifndef PLAN_ONLY
    memset(&fake, 0, sizeof(fake));
    fake_ports(&fake, &ports);
#endif
    plan.steps = steps;
    plan.capacity = sizeof(steps) / sizeof(steps[0]);
    sys.root = "C:\\PrivateNT";
    sys.identity = 11;
    sys.source = 12;
    sys.manifest = 13;
    sys.observation = 14;
    sys.boot = 15;
    sys.control_set = 1;
    sys.arch = ARCH_X86;
    sys.os = OS_NT351;
    sys.fs = FS_NTFS;
    sys.shell = SHELL_PROGRAM_MANAGER;
    sys.native_view = sys.administrator = 1;
    sys.source_ok = sys.prompt_free = sys.inventory_complete = 1;
    sys.platnt_absent = sys.platform_clear = sys.stock_ports = 1;
    sys.stock_guard = sys.class_safe = sys.stock_files = 1;
    sys.i2c_bus_ready = sys.base_before_pointer = 1;
    sys.i2c_owner_clear = sys.agent_stop_ready = sys.self_remove_ready = 1;
    sys.smb_input.kind = OBJ_DEVICE;
    strcpy(sys.smb_input.name, "PCI\\FixtureSMBus");
    sys.i2c_input.kind = OBJ_DEVICE;
    strcpy(sys.i2c_input.name, "I2C\\FixtureKeyboard");
    sys.class_restore_safe = CMP_PS2 | CMP_SMB | CMP_HIDI;
    sys.exact_routes = (1U << OBJ_SERVICE) | (1U << OBJ_START) |
                       (1U << OBJ_SHELL) | (1U << OBJ_SUBTREE) | (1U << OBJ_VALUE);
    sys.entries = live;
    sys.sources = source;
    sys.source_count = sizeof(files) / sizeof(files[0]);
    for (i = 0; i < sys.source_count; ++i) {
        source[i].object.kind = OBJ_FILE;
        strcpy(source[i].object.name, files[i]);
        source[i].live = number(i + 1);
        source[i].live.type = SETUP_BACKUP;
    }
    req.selected = CMP_PS2;
    entry(OBJ_START, "i8042prt", "", number(1));
}

static const struct setup_step *find(enum setup_kind kind, const char *name,
                                     const char *value, unsigned from)
{
    unsigned i;
    for (i = from; i < plan.count; ++i)
        if (plan.steps[i].object.kind == kind &&
            !strcmp(plan.steps[i].object.name, name) &&
            !strcmp(plan.steps[i].object.value, value))
            return &plan.steps[i];
    return 0;
}

/* Build the next observed inventory explicitly from a successful plan.
 * No port execution or transaction behavior is inferred from this. */
static void committed(void)
{
    unsigned i, j;
    for (i = 0; i < plan.count; ++i) {
        const struct setup_step *s = &plan.steps[i];
        struct setup_entry *e;
        if (s->action == STEP_RESTART || s->action == STEP_STOP_AGENT) {
            sys.handback_verified |= s->handback;
            continue;
        }
        for (j = 0; j < sys.entry_count; ++j)
            if (live[j].object.kind == s->object.kind &&
                !strcmp(live[j].object.name, s->object.name) &&
                !strcmp(live[j].object.value, s->object.value))
                break;
        if (j == sys.entry_count)
            entry(s->object.kind, s->object.name, s->object.value, s->expected);
        e = &live[j];
        e->live = e->installed = s->intended;
        e->original = s->first_original;
        e->owners = s->owners_after;
        e->flags = s->owners_after ? ENTRY_OWNED |
            (s->entry_flags & (ENTRY_SETTING | ENTRY_CALIBRATION | ENTRY_EFFECT |
                               ENTRY_PREEXISTING | ENTRY_DIAG_BASELINE)) : 0;
        if (s->shipped_default.presence == STATE_PRESENT)
            e->old_default = s->shipped_default;
    }
    sys.record_present = sys.record_valid = 1;
    sys.record_root = sys.root;
    sys.record_identity = sys.identity;
    sys.record_control_set = sys.control_set;
    sys.generation = 17;
    sys.handback_verified &= ~plan.removed;
    req.previous = (req.previous & ~plan.removed) | plan.selected;
    sys.recorded_components = req.previous;
}

static void preflight(void)
{
    struct setup_decision d;
    /* I1, I6. Preview, cancellation, stale and concurrent admission. */
    seed();
    req.mode = SETUP_PREVIEW;
    req.log_requested = req.yes_requested = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_DONE && plan.preview && plan.count);
    d.displayed = &plan;
    d.request = req;
    d.observation = sys.observation;
    d.generation = sys.generation;
    d.selected = req.selected;
    d.consent = 0;
    d.accepted = 1;
    d.plan_digest = setup_plan_digest(&plan);
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) != REASON_NONE);
    req.mode = SETUP_UNATTENDED;
    d.request = req;
    setup_plan(&sys, &req, &plan);
    d.plan_digest = setup_plan_digest(&plan);
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_NONE);
    plan.steps[0].intended.bytes[0] ^= 1;
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_STALE);
    plan.steps[0].intended.bytes[0] ^= 1;
    d.accepted = 0;
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_CANCELLED);
    d.accepted = 1;
    CHECK(setup_authorize(&plan, &d, sys.observation + 1, sys.generation) == REASON_STALE);
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation + 1) == REASON_STALE);
    d.request.purge = 1;
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_STALE);
    d.request = req;
    sys.concurrent = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_REFUSED && !plan.count);
    sys.concurrent = 0;
    req.family = SETUP_NT_X86;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_FAMILY && !plan.count);
    req.family = SETUP_NT34;
    sys.os = OS_OTHER;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_FAMILY && !plan.count);
    sys.os = OS_NT40;
    sys.arch = ARCH_AMD64;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_FAMILY && !plan.count);
    seed();
    plan.capacity = 2;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_CAPACITY && !plan.count && NO_PORT_CALLS);
    seed();
    sys.administrator = 0;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_ACCESS && !plan.count && NO_PORT_CALLS);
}

static struct setup_entry *diagnostic_entry(struct setup_snapshot image)
{
    const char *path = "Services\\RDCPS2\\Diagnostics";
    unsigned i;
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == OBJ_SUBTREE && !strcmp(live[i].object.name, path)) {
            live[i].live = image;
            return &live[i];
        }
    return entry(OBJ_SUBTREE, path, "", image);
}

static void stock(void)
{
    const struct setup_step *stage, *enable, *disable, *retire;
    unsigned i, boundary = 0;
    /* I2, I3, I4, I6. Stock S0-S4, exact inverse and restart gates. */
    seed();
    setup_plan(&sys, &req, &plan);
    stage = find(OBJ_SERVICE, "RDCPS2", "", 0);
    enable = stage ? find(OBJ_SERVICE, "RDCPS2", "", stage->id) : 0;
    disable = find(OBJ_START, "i8042prt", "", 0);
    CHECK(stage && stage->intended.bytes[0] == 4 && stage->inverse.presence == STATE_ABSENT);
    CHECK(enable && disable && stage->id < enable->id && enable->id < disable->id);
    CHECK(enable && enable->intended.bytes[0] == 1 && enable->inverse.bytes[0] == 4 &&
          enable->first_original.presence == STATE_ABSENT);
    CHECK(disable && disable->intended.bytes[0] == 4 && disable->inverse.bytes[0] == 1);
    CHECK(plan.restart && plan.steps[plan.count - 1].verify == VERIFY_RDC_INPUT);
    CHECK(enable && plan.steps[plan.count - 1].inverse_verify == VERIFY_STOCK_INPUT &&
          plan.steps[plan.count - 1].inverse_after == enable->id);
    CHECK(find(OBJ_VALUE, ps2_params, "DebugLevel", 0) != 0);
    CHECK(find(OBJ_VALUE, ps2_params, "DebugPort", 0) != 0);
    CHECK(find(OBJ_FILE, files[7], "", 0) == 0);
    CHECK(find(OBJ_FILE, files[8], "", 0) != 0);
    committed();
    setup_plan(&sys, &req, &plan);
    CHECK(plan.count == 0 && plan.result == EXIT_DONE);
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    {
        struct setup_entry *diag = diagnostic_entry(number(3));
        diag->live.type = SETUP_BACKUP;
        diag->flags = ENTRY_OWNED;
        diag->owners = CMP_PS2;
        diag->original = absent;
        diag->installed = diag->live;
    }
    setup_plan(&sys, &req, &plan);
    enable = find(OBJ_START, "i8042prt", "", 0);
    disable = find(OBJ_SERVICE, "RDCPS2", "", 0);
    retire = find(OBJ_FILE, files[0], "", 0);
    for (i = 0; i < plan.count; ++i)
        if (steps[i].verify == VERIFY_STOCK_INPUT)
            boundary = steps[i].id;
    CHECK(enable && disable && enable->id < disable->id && disable->id < boundary);
    CHECK(enable && enable->intended.bytes[0] == 1 && enable->inverse.bytes[0] == 4 &&
          enable->first_original.presence == STATE_PRESENT);
    CHECK(retire && boundary < retire->id && retire->retirement);
    retire = find(OBJ_SUBTREE, "Services\\RDCPS2\\Diagnostics", "", 0);
    CHECK(retire && boundary < retire->id && retire->intended.presence == STATE_ABSENT &&
          retire->inverse.type == SETUP_BACKUP && retire->inverse.bytes[0] == 3);
    ++sys.control_set;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_RECORD && plan.count == 0);
}

/* An upgrade over drivers that Windows has loaded, where no replacement at
 * the next start is qualified, as on NT 3.1 to 4.0. */
static void loaded_upgrade(void)
{
    const struct setup_step *s;
    struct setup_entry *bus;
    unsigned i, component;
    for (component = CMP_PS2; component <= CMP_HIDI; component <<= 1) {
        const char *image = files[component == CMP_PS2 ? 0 : component == CMP_SMB ? 1 : 2];
        seed();
        req.selected = component;
        if (component == CMP_HIDI) {
            sys.i2c_bus_offer = 1;
            source[sys.source_count] = source[2];
            strcpy(source[sys.source_count].object.name, SETUP_BUS_IMAGE);
            source[sys.source_count++].live.bytes[0] = 90;
        }
        setup_plan(&sys, &req, &plan);
        CHECK(!plan.blocked && find(OBJ_FILE, image, "", 0));
        committed();
        bus = 0;
        for (i = 0; i < sys.entry_count; ++i)
            if (live[i].object.kind == OBJ_FILE &&
                (!strcmp(live[i].object.name, image) || !strcmp(live[i].object.name, SETUP_BUS_IMAGE))) {
                live[i].flags |= ENTRY_LOADED;
                if (!strcmp(live[i].object.name, SETUP_BUS_IMAGE))
                    bus = &live[i];
            }
        CHECK(component != CMP_HIDI || bus);
        req.operation = SETUP_UPGRADE;
        for (i = 0; i < sys.source_count; ++i)
            if (!strcmp(source[i].object.name, image) ||
                !strcmp(source[i].object.name, SETUP_BUS_IMAGE))
                source[i].live.bytes[0] ^= 0x40;
        setup_plan(&sys, &req, &plan);
        s = find(OBJ_FILE, image, "", 0);
        CHECK(!plan.blocked && s && s->action == STEP_WRITE && plan.restart);
        CHECK(plan.count && plan.steps[plan.count - 1].action == STEP_RESTART);
        /* The bus driver that Setup put there stays. */
        CHECK(!find(OBJ_FILE, SETUP_BUS_IMAGE, "", 0));
        /* The next run finds nothing to replace. */
        committed();
        setup_plan(&sys, &req, &plan);
        CHECK(!plan.blocked && !plan.restart && !find(OBJ_FILE, image, "", 0));
        /* A file another one put there is not taken. */
        for (i = 0; i < sys.entry_count; ++i)
            if (live[i].object.kind == OBJ_FILE && !strcmp(live[i].object.name, image))
                live[i].live.bytes[0] ^= 1;
        setup_plan(&sys, &req, &plan);
        CHECK(plan.blocked && !find(OBJ_FILE, image, "", 0));
    }
}

/* NT 4.0: an upgrade renames the Add/Remove Programs entry of an installation
 * whose name carries no version, under the same key. */
static void arp_name(void)
{
    static const char key[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID";
    static const char name[] = "RDC WinHID " RDCH_PRODUCT_VERSION;
    const struct setup_step *s;
    unsigned i;
    seed();
    sys.os = OS_NT40;
    setup_plan(&sys, &req, &plan);
    committed();
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, key) && !strcmp(live[i].object.value, "DisplayName")) {
            memset(live[i].live.bytes, 0, sizeof(live[i].live.bytes));
            strcpy((char *)live[i].live.bytes, "RDC WinHID");
            live[i].live.length = sizeof("RDC WinHID");
            live[i].installed = live[i].live;
        }
    req.operation = SETUP_UPGRADE;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_VALUE, key, "DisplayName", 0);
    CHECK(s && s->action == STEP_WRITE && s->intended.length == sizeof(name) &&
          !memcmp(s->intended.bytes, name, sizeof(name)) && !plan.restart);
}

static void settings(void)
{
    const struct setup_step *s;
    unsigned i;
    /* I2, I3. First originals, foreign data, default migration and retention. */
    seed();
    entry(OBJ_VALUE, ps2_params, "MouseSpeed", number(80));
    entry(OBJ_FILE, "RDCHID\\foreign.wnu", "", number(99));
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_VALUE, ps2_params, "MouseSpeed", 0));
    committed();
    for (i = 0; i < sys.entry_count; ++i) {
        if (!strcmp(live[i].object.value, "TouchpadTapTime"))
            live[i].live = live[i].old_default = number(200);
        if (!strcmp(live[i].object.value, "DebugLevel"))
            live[i].live = number(2);
        if (!strcmp(live[i].object.value, "DebugPort"))
            live[i].live = absent;
        if (live[i].object.kind == OBJ_FILE && !strcmp(live[i].object.name, files[0]))
            live[i].flags |= ENTRY_LOADED;
    }
    req.operation = SETUP_UPGRADE;
    sys.deferred_files = 1;
    source[0].live.bytes[0] = 22;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_FILE, files[0], "", 0);
    CHECK(s && s->action == STEP_DEFER_FILE && s->first_original.presence == STATE_ABSENT &&
          s->inverse.bytes[0] == 1 && plan.restart);
    s = find(OBJ_VALUE, ps2_params, "TouchpadTapTime", 0);
    CHECK(s && s->intended.bytes[0] == 250 && s->inverse.bytes[0] == 200);
    CHECK(find(OBJ_VALUE, ps2_params, "DebugPort", 0) != 0);
    CHECK(find(OBJ_VALUE, ps2_params, "DebugLevel", 0) == 0);
    CHECK(find(OBJ_FILE, "RDCHID\\foreign.wnu", "", 0) == 0);
    req.selected = 0; /* Upgrade deselection uses handback. */
    s = 0;
    {
        struct setup_entry *cal = entry(OBJ_VALUE, ps2_params, "CalibrationFixture", number(33));
        cal->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
        cal->owners = CMP_PS2;
        cal->original = absent;
        cal->installed = cal->live;
        cal = entry(OBJ_VALUE, "Services\\RDCPS2\\Parameters\\Calibration\\USB_FIXTURE",
                    "TouchCalData", number(34));
        cal->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
        cal->owners = CMP_PS2;
        cal->original = absent;
        cal->installed = cal->live;
        cal = entry(OBJ_VALUE, "Services\\RDCPS2\\Parameters\\Calibration\\USB_FIXTURE",
                    "TouchCalBackup", number(35));
        cal->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
        cal->owners = CMP_PS2;
        cal->original = absent;
        cal->installed = cal->live;
        /* Remove the foreign test setting before exercising owned retention. */
        live[1].live = absent;
        sys.deferred_files = 1;
    }
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_VALUE, retained, "CalibrationFixture", 0);
    CHECK(s && s->intended.bytes[0] == 33);
    s = find(OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2\\Calibration\\USB_FIXTURE",
             "TouchCalBackup", 0);
    CHECK(s && s->intended.bytes[0] == 35);
    if (s) {
        const struct setup_step *canonical = find(OBJ_VALUE,
            "Services\\RDCPS2\\Parameters\\Calibration\\USB_FIXTURE", "TouchCalData", 0);
        const struct setup_step *backup = find(OBJ_VALUE,
            "Services\\RDCPS2\\Parameters\\Calibration\\USB_FIXTURE", "TouchCalBackup", 0);
        CHECK(canonical && backup && s < backup && backup < canonical);
    }
    s = find(OBJ_VALUE, retained, "DebugLevel", 0);
    CHECK(s && s->intended.bytes[0] == 2);
    req.purge = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_VALUE, retained, "CalibrationFixture", 0));
    req.purge = 0;
    {
        static const char path[] = "Software\\RDC\\WinHid\\Retained\\RDCPS2\\Calibration\\USB_FIXTURE";
        struct setup_entry *saved = entry(OBJ_VALUE, path, "TouchCalBackup", number(99));
        saved->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
        saved->owners = CMP_PS2;
        saved->original = absent;
        saved->installed = saved->live;
        setup_plan(&sys, &req, &plan);
        CHECK(plan.blocked & CMP_PS2);
        CHECK(!find(OBJ_VALUE, path, "TouchCalBackup", 0));
        saved->live = number(35);
        saved = entry(OBJ_VALUE, retained, "CalibrationFixture", number(98));
        saved->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
        saved->owners = CMP_PS2;
        saved->original = absent;
        saved->installed = saved->live;
        setup_plan(&sys, &req, &plan);
        CHECK(plan.blocked & CMP_PS2);
        CHECK(!find(OBJ_VALUE, retained, "CalibrationFixture", 0));
        CHECK(!find(OBJ_VALUE, ps2_params, "CalibrationFixture", 0));
    }
    req.purge = 1;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_VALUE, retained, "CalibrationFixture", 0);
    CHECK(s && s->intended.presence == STATE_ABSENT);
    CHECK(!find(OBJ_VALUE, ps2_params, "MouseSpeed", 0));
    seed();
    {
        struct setup_entry *saved = entry(OBJ_VALUE, retained, "DebugLevel", number(2));
        saved->flags = ENTRY_OWNED;
        saved->original = absent;
    }
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    CHECK(s && s->intended.bytes[0] == 2);
    s = find(OBJ_VALUE, retained, "DebugLevel", 0);
    CHECK(s && s->intended.presence == STATE_ABSENT);
}

static void original_file(void)
{
    const struct setup_step *s;
    struct setup_snapshot original = number(0x78563412UL);
    /* I2, I3. Keep the first displaced file across an image upgrade. */
    seed();
    original.type = SETUP_BACKUP;
    entry(OBJ_FILE, files[0], "", original)->flags = ENTRY_REPLACEABLE;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_FILE, files[0], "", 0);
    CHECK(s && s->first_original.bytes[0] == 0x12 && s->first_original.bytes[3] == 0x78);
    committed();
    req.operation = SETUP_UPGRADE;
    source[0].live.bytes[0] = 22;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_FILE, files[0], "", 0);
    CHECK(s && s->inverse.bytes[0] == 1 && s->first_original.bytes[0] == 0x12);
    committed();
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_FILE, files[0], "", 0);
    CHECK(s && s->intended.type == SETUP_BACKUP && s->intended.length == 4 &&
          !memcmp(s->intended.bytes, original.bytes, 4) && s->inverse.bytes[0] == 22);
}

/* Exercise the same filtered data for display and log projections. */
static void render_step(const struct setup_step_event *step, char *line)
{
    sprintf(line, "%u %u %d %d %d %d %d", step->id, step->component,
            step->action, step->verify, step->subject, step->ownership, step->retirement);
}

/* NT 3.1: an I2C keyboard beside a PS/2 or a USB one. Both class rows of
 * the keyboard are set, RDCHIDI keeps its keyboard port, and a removal gives
 * the class value back. */
static void nt31_i2c_keyboard(void)
{
    const char *kbd = "Services\\Kbdclass\\Parameters";
    const struct setup_step *step;
    unsigned ps2, shared;
    for (ps2 = 0; ps2 < 2; ++ps2)
        for (shared = 0; shared < 2; ++shared) {
            seed();
            sys.os = OS_NT31;
            sys.nt31_i2c_keyboard = sys.i2c_keyboard = sys.independent_input = 1;
            sys.keyboard_shared = shared;
            sys.keyboard_additional = CMP_PS2 | CMP_HIDI;
            entry(OBJ_VALUE, kbd, "ConnectMultiplePorts", number(0));
            req.selected = (ps2 ? CMP_PS2 : 0) | CMP_HIDI;
            setup_plan(&sys, &req, &plan);
            CHECK(plan.selected == req.selected);
            step = find(OBJ_VALUE, kbd, "ConnectMultiplePorts", 0);
            CHECK(step && step->intended.bytes[0] == 1 &&
                  step->expected.bytes[0] == 0 && (step->owners_after & CMP_HIDI));
            step = find(OBJ_VALUE, "Services\\RDCHIDI\\Parameters", "DisableKeyboard", 0);
            CHECK(step && step->intended.bytes[0] == 0);
            committed();
            req.operation = SETUP_UNINSTALL;
            req.selected = 0;
            setup_plan(&sys, &req, &plan);
            step = find(OBJ_VALUE, kbd, "ConnectMultiplePorts", 0);
            CHECK(shared || (step && step->intended.bytes[0] == 0));
        }
    /* A USB keyboard alone: the I2C devices install as before, without the
     * keyboard port. */
    seed();
    sys.os = OS_NT31;
    sys.stock_ports = 0;
    req.selected = CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, "Services\\RDCHIDI\\Parameters", "DisableKeyboard", 0);
    CHECK(plan.selected == CMP_HIDI && step && step->intended.bytes[0] == 1);
}

static void owners_and_output(void)
{
    struct setup_decision d;
    struct setup_event event, other;
    struct setup_step_event action, changed_action;
    char rendered[100], changed_rendered[100];
    unsigned i;
    /* I1, I3, I5, I6. Held owners, separate consent, foreign root and typed output. */
    seed();
    sys.platform_ports = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_OWNER && plan.reason == REASON_PLATFORM_PORT && !plan.count);
    sys.platform_ports = 0;
    sys.takeover = CMP_PS2;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_OWNER && plan.reason == REASON_PLATFORM_PORT && !plan.count);
    sys.takeover = 0;
    sys.class_safe = 0;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_CLASS && !plan.count);
    sys.class_safe = 1;
    sys.os = OS_NT31;
    sys.nt31_i2c_keyboard = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == CMP_PS2);
    sys.os = OS_NT351;
    sys.nt31_i2c_keyboard = 0;
    req.mode = SETUP_UNATTENDED;
    req.selected = CMP_SMB;
    sys.takeover = CMP_SMB;
    entry(OBJ_START, "platsmb", "", number(1));
    setup_plan(&sys, &req, &plan);
    d.displayed = &plan;
    d.plan_digest = setup_plan_digest(&plan);
    d.request = req;
    d.observation = sys.observation;
    d.generation = sys.generation;
    d.selected = req.selected;
    d.accepted = 1;
    d.consent = 0;
    CHECK(plan.consent == CMP_SMB);
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_CONSENT);
    d.consent = CMP_SMB;
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_CONSENT);
    req.mode = SETUP_INTERACTIVE;
    setup_plan(&sys, &req, &plan);
    d.request = req;
    d.plan_digest = setup_plan_digest(&plan);
    d.consent = 0;
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_CONSENT);
    d.consent = CMP_SMB;
    CHECK(setup_authorize(&plan, &d, sys.observation, sys.generation) == REASON_NONE);
    committed();
    sys.root = "C:\\OtherNT";
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_RECORD && !plan.count);
    sys.root = sys.record_root;
    ++sys.identity;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_RECORD && !plan.count);
    seed();
    sys.os = OS_NT40;
    sys.shell = SHELL_START_MENU;
    sys.fs = FS_FAT;
    req.selected |= CMP_HIDI;
    sys.i2c_bus_ready = 0;
    entry(OBJ_FILE, "SecretPath", "keybytes", number(0x12345678UL));
    setup_plan(&sys, &req, &plan);
    memset(&event, 0, sizeof(event));
    setup_event(&plan, &event);
    CHECK(event.selected == CMP_PS2 && event.blocked == CMP_HIDI && event.physical_access);
    CHECK(event.result == EXIT_PENDING && event.reason == REASON_PLATFORM_BUS);
    CHECK(event.steps == plan.count && event.restart && NO_PORT_CALLS);
    sys.root = "C:\\DifferentPrivateRoot";
    live[1].live = number(0x87654321UL);
    setup_plan(&sys, &req, &plan);
    memset(&other, 0, sizeof(other));
    setup_event(&plan, &other);
    CHECK(!memcmp(&event, &other, sizeof(event)));
    for (i = 0; i < plan.count; ++i) {
        memset(&action, 0, sizeof(action));
        memset(&changed_action, 0, sizeof(changed_action));
        if (steps[i].object.kind != OBJ_VALUE)
            continue;
        CHECK(setup_step_event(&plan, i, &action));
        strcpy(steps[i].object.name, "PrivateRoot");
        strcpy(steps[i].object.value, "KeyBytes");
        steps[i].intended = number(0x12345678UL);
        CHECK(setup_step_event(&plan, i, &changed_action));
        CHECK(!memcmp(&action, &changed_action, sizeof(action)));
        render_step(&action, rendered);
        render_step(&changed_action, changed_rendered);
        CHECK(!strcmp(rendered, changed_rendered) && !strstr(changed_rendered, "PrivateRoot") &&
              !strstr(changed_rendered, "KeyBytes"));
        break;
    }
    CHECK(i < plan.count && !setup_step_event(&plan, plan.count, &action));
}

static void families(void)
{
    const struct setup_step *s, *k, *u;
    enum setup_os os;
    /* I2, I4, I6. Manifest rows, class staging, SCM and source-free removal. */
    for (os = OS_NT31; os <= OS_NT40; ++os) {
        seed();
        sys.os = os;
        if (os == OS_NT40)
            sys.shell = SHELL_START_MENU;
        req.selected = CMP_SMB | CMP_HIDI;
        if (os != OS_NT31)
            sys.keyboard_additional = sys.pointer_additional = CMP_HIDI;
        setup_plan(&sys, &req, &plan);
        s = find(OBJ_SERVICE, "RDCHIDI", "", 0);
        CHECK(s && s->intended.type == SETUP_SERVICE_DATA &&
              s->intended.bytes[0] == 4 && s->intended.bytes[1] == 1 &&
              s->intended.bytes[2] == 1 &&
              !memcmp(s->intended.bytes + s->intended.length - 3, "\0\0", 3));
        CHECK(find(OBJ_FILE, files[os <= OS_NT35 ? 7 : 8], "", 0) != 0);
        CHECK(!!find(OBJ_FILE, files[9], "", 0) == (os >= OS_NT351));
        CHECK(!!find(OBJ_VALUE, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID",
                     "UninstallString", 0) == (os == OS_NT40));
        /* The core's name for the command; the registry port stores the path. */
        u = find(OBJ_VALUE, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID",
                 "UninstallString", 0);
        CHECK(!u || (u->intended.type == SETUP_COMMAND &&
                     !strcmp((const char *)u->intended.bytes, "SETUP.EXE /uninstall")));
        k = find(OBJ_VALUE, "Services\\Kbdclass\\Parameters", "ConnectMultiplePorts", 0);
        CHECK(os == OS_NT31 ? !k :
              (k && s && k->id > s->id && find(OBJ_SERVICE, "RDCHIDI", "", k->id) != 0));
        committed();
        req.operation = SETUP_UNINSTALL;
        req.selected = 0;
        sys.sources = 0;
        sys.source_count = 0;
        sys.source_ok = 0;
        setup_plan(&sys, &req, &plan);
        CHECK(plan.result == EXIT_RESTART && plan.count != 0);
    }
    seed();
    req.selected = CMP_HIDI;
    sys.i2c_keyboard = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_RECOVERY && !plan.count);
    seed();
    req.selected = CMP_SMB;
    sys.takeover = CMP_SMB;
    entry(OBJ_START, "platsmb", "", number(2));
    entry(OBJ_VALUE, "Services\\platsmb\\Parameters", "MouseSpeed", number(76));
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_VALUE, "Services\\RDCSMB\\Parameters", "MouseSpeed", 0);
    CHECK(s && s->intended.bytes[0] == 76 && s->shipped_default.bytes[0] == 100);
    k = find(OBJ_START, "platsmb", "", 0);
    CHECK(k && k->intended.bytes[0] == 4 && k->inverse.bytes[0] == 2);
}

#ifndef PLAN_ONLY
static void fake_fixture(void)
{
    struct setup_object o = { OBJ_FILE, "RDCHID\\journal", "" };
    struct setup_object backup = { OBJ_FILE, "RDCHID\\backup", "" };
    struct setup_object deferred = { OBJ_DEFERRED, "System32\\Drivers\\RDCPS2.SYS", "" };
    struct setup_object target = { OBJ_FILE, "System32\\Drivers\\RDCPS2.SYS", "" };
    struct setup_snapshot s = number(7), readback;
    /* I2, I4. Fake durability and failure injection, before APPLY exists. */
    seed();
    CHECK(ports.files.write_private(&fake, &o, &s) == PORT_OK);
    fake_power_loss(&fake);
    CHECK(ports.files.read_private(&fake, &o, &readback) == PORT_OK &&
          readback.presence == STATE_ABSENT);
    CHECK(ports.files.write_private(&fake, &o, &s) == PORT_OK);
    CHECK(ports.files.flush_file(&fake, &o) == PORT_OK);
    CHECK(ports.restart.request(&fake) == PORT_OK && fake.restarts == 1);
    CHECK(ports.files.read_private(&fake, &o, &readback) == PORT_OK &&
          readback.bytes[0] == 7);
    fake.fail_write = fake.writes + 1;
    CHECK(ports.files.write_private(&fake, &o, &absent) == PORT_FAILURE);
    fake.fail_read = fake.reads + 1;
    CHECK(ports.files.read_private(&fake, &o, &readback) == PORT_FAILURE);
    CHECK(fake.trace[0].call == FAKE_WRITE && fake.trace[0].kind == OBJ_FILE);
    CHECK(ports.files.write_private(&fake, &backup, &s) == PORT_OK);
    fake.fail_flush = fake.flushes + 1;
    CHECK(ports.files.flush_file(&fake, &backup) == PORT_FAILURE);
    CHECK(ports.files.write_deferred(&fake, &deferred, &s) == PORT_OK);
    CHECK(ports.files.flush_deferred(&fake, &deferred) == PORT_OK);
    CHECK(ports.restart.request(&fake) == PORT_OK && fake.restarts == 2);
    CHECK(ports.files.read_private(&fake, &backup, &readback) == PORT_OK &&
          readback.presence == STATE_ABSENT);
    CHECK(ports.files.inspect(&fake, &target, &readback) == PORT_OK &&
          readback.presence == STATE_PRESENT && readback.bytes[0] == 7);
}


#endif

static void review_regressions(void)
{
    const struct setup_step *step;
    struct setup_entry *e;
    seed();
    req.selected = CMP_HIDI;
    sys.os = OS_NT31;
    sys.nt31_i2c_keyboard = sys.i2c_keyboard = sys.independent_input = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == CMP_HIDI);
    sys.os = OS_NT35;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.restart && plan.steps[plan.count - 1].i2c_verify == VERIFY_RDC_I2C);
    sys.i2c_bus_ready = 0;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_REFUSED && plan.reason == REASON_PLATFORM_BUS);
    seed();
    req.selected = CMP_HIDI;
    sys.takeover = CMP_HIDI;
    sys.i2c_owner_clear = 0;
    sys.handback_ready = CMP_HIDI;
    e = entry(OBJ_START, "plathidi", "", number(4));
    e->flags = ENTRY_OWNED;
    e->owners = CMP_HIDI;
    e->installed = e->live;
    e->original = number(1);
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_SERVICE, "RDCHIDI", "", 0) && plan.reason == REASON_STAND_DOWN);

    seed();
    sys.deferred_files = 1;
    e = entry(OBJ_FILE, files[0], "", number(27));
    e->live.type = SETUP_BACKUP;
    e->flags = ENTRY_LOADED | ENTRY_REPLACEABLE;
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_START, "i8042prt", "", 0));
    CHECK(!find(OBJ_SERVICE, "RDCPS2", "", 0));
    CHECK(plan.restart && !plan.selected && plan.result == EXIT_PENDING);
    committed();
    setup_plan(&sys, &req, &plan);
    CHECK(find(OBJ_START, "i8042prt", "", 0) &&
          find(OBJ_SERVICE, "RDCPS2", "", 0));

    seed();
    req.selected = CMP_PS2 | CMP_SMB | CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    committed();
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.count > 256 && plan.result == EXIT_RESTART);

    seed();
    setup_plan(&sys, &req, &plan);
    committed();
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    e = diagnostic_entry(number(27));
    e->flags = 0;
    e->live.type = SETUP_BACKUP;
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_SUBTREE, e->object.name, "", 0));
    CHECK(!find(OBJ_START, "i8042prt", "", 0));
    CHECK(plan.result == EXIT_PENDING);
    e->flags = ENTRY_OWNED | ENTRY_SHARED;
    e->original = absent;
    e->installed = e->live;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_PENDING && !plan.count);
    e->flags = ENTRY_OWNED;
    e->owners = CMP_PS2;
    entry(OBJ_VALUE, "Services\\RDCPS2\\Diagnostics\\Foreign", "Other", number(1));
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_PENDING && !plan.count &&
          plan.blocked_targets[0].object.kind == OBJ_VALUE);

    seed();
    setup_plan(&sys, &req, &plan);
    committed();
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.deferred_files = 1;
    for (e = live; e < live + sys.entry_count; ++e)
        if (!strcmp(e->object.name, files[3]))
            e->flags |= ENTRY_LOADED;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_FILE, files[3], "", 0);
    CHECK(step && step->action == STEP_DEFER_FILE && step->id == plan.count);

    seed();
    e = entry(OBJ_VALUE, retained, "DebugLevel", number(7));
    e->flags = ENTRY_OWNED | ENTRY_SHARED;
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_VALUE, retained, "DebugLevel", 0));
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    CHECK(step && step->intended.bytes[0] == 1);

    seed();
    memset(live[0].object.value, 'x', sizeof(live[0].object.value));
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_EVIDENCE && !plan.count);
}


static struct setup_entry *inventory(enum setup_kind kind, const char *key, const char *name)
{
    unsigned i;
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == kind && !strcmp(live[i].object.name, key) &&
            !strcmp(live[i].object.value, name))
            return &live[i];
    return 0;
}

static void lifecycle(void)
{
    const char *mou = "Services\\Mouclass\\Parameters";
    const char *kbd = "Services\\Kbdclass\\Parameters";
    const char *connect = "ConnectMultiplePorts";
    const struct setup_step *step, *startup, *agent;
    struct setup_entry *e, *image;
    unsigned i;
    seed();
    req.selected = CMP_SMB;
    sys.pointer_additional = CMP_SMB | CMP_HIDI;
    entry(OBJ_VALUE, mou, connect, number(2));
    setup_plan(&sys, &req, &plan);
    committed();
    req.operation = SETUP_UPGRADE;
    req.selected |= CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, mou, connect, 0);
    CHECK(step && step->action == STEP_INVENTORY &&
          step->owners_after == (CMP_SMB | CMP_HIDI));
    committed();
    req.selected = CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, mou, connect, 0);
    CHECK(step && step->action == STEP_INVENTORY && step->owners_after == CMP_HIDI);
    committed();
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.class_restore_safe = 0;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_PENDING && !plan.count && plan.reason == REASON_CLASS);
    sys.class_restore_safe = CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, mou, connect, 0);
    for (i = 0; i < plan.count && steps[i].action != STEP_RESTART; ++i)
        ;
    CHECK(step && i < plan.count && step->id < steps[i].id && !step->owners_after &&
          step->intended.bytes[0] == 2 && step->inverse.bytes[0] == 1);

    seed();
    req.selected = CMP_PS2 | CMP_SMB;
    setup_plan(&sys, &req, &plan);
    committed();
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    image = inventory(OBJ_FILE, files[0], "");
    image->flags |= ENTRY_SHARED;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.removed == CMP_SMB && plan.result == EXIT_PENDING &&
          !find(OBJ_START, "i8042prt", "", 0) && !find(OBJ_FILE, files[3], "", 0));
    committed();
    /* Simulate a committed handback with cleanup still pending, and with
     * the restored Start no longer tracked as a mutation. */
    image->flags &= ~ENTRY_SHARED;
    e = inventory(OBJ_START, "i8042prt", "");
    e->live = e->original;
    e->owners = e->flags = 0;
    e = inventory(OBJ_SERVICE, "RDCPS2", "");
    e->live.bytes[0] = e->installed.bytes[0] = 4;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_PENDING && !plan.count);
    sys.handback_verified = CMP_PS2;
    sys.deferred_files = 1;
    inventory(OBJ_FILE, files[3], "")->flags |= ENTRY_LOADED;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.removed == CMP_PS2 && !find(OBJ_START, "i8042prt", "", 0));
    agent = find(OBJ_PROCESS, files[4], "", 0);
    startup = find(OBJ_SHELL, "Program Manager\\Startup", "RDCHMON", 0);
    step = find(OBJ_FILE, files[4], "", 0);
    CHECK(agent && startup && step && agent->action == STEP_STOP_AGENT &&
          agent->id < startup->id && startup->id < step->id);
    step = find(OBJ_FILE, files[3], "", 0);
    CHECK(step && step->id == plan.count && step->final_deferred && step->related_count == 1 &&
          step->related[0].expected.presence == STATE_ABSENT &&
          step->related[0].intended.presence == STATE_PRESENT &&
          step->related[0].intended.type == SETUP_DELETE &&
          step->related[0].inverse.presence == STATE_ABSENT);
    CHECK(!find(OBJ_VALUE, kbd, connect, 0));
    sys.self_remove_ready = 0;
    e = inventory(OBJ_FILE, files[3], "");
    e->original = number(77);
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_PENDING && plan.removed == CMP_PS2 &&
          !find(OBJ_FILE, files[3], "", 0) &&
          !find(OBJ_SHELL, "Program Manager\\RDC WinHID", "Uninstall RDC WinHID", 0));
    e->original = absent;
    committed();
    sys.self_remove_ready = 1;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_FILE, files[3], "", 0);
    CHECK(!req.previous && step && step->final_deferred && step->id == plan.count);

    seed();
    setup_plan(&sys, &req, &plan);
    committed();
    e = inventory(OBJ_SHELL, "Program Manager\\Startup", "RDCHMON");
    e->original = number(42);
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_SHELL, e->object.name, e->object.value, 0);
    CHECK(step && step->intended.bytes[0] == 42 && !step->owners_after);
}

/* Items per device type: the SMBus pad gets the touch pad entry point, a
 * plan without it gets none, and an upgrade that drops it retires the
 * item Setup created. */
static void device_type_items(void)
{
    const char *group = "Program Manager\\RDC WinHID";
    const struct setup_step *s;
    unsigned i;
    seed();
    req.selected = CMP_PS2;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.count && !find(OBJ_SHELL, group, "Touchpad settings", 0) &&
          !find(OBJ_SHELL, group, "Calibrate touch screen", 0));
    /* An I2C HID device can be a touch screen; only the driver knows. */
    seed();
    req.selected = CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_SHELL, group, "Calibrate touch screen", 0);
    CHECK(s && !s->retirement && !strcmp((const char *)s->intended.bytes, "RDCHCF32.EXE /calibrate"));
    CHECK(!find(OBJ_SHELL, group, "Touchpad settings", 0));
    seed();
    req.selected = CMP_SMB;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_SHELL, group, "Touchpad settings", 0);
    CHECK(s && !s->retirement && !strcmp((const char *)s->intended.bytes, "RDCHCF32.EXE /touchpad"));
    CHECK(!find(OBJ_SHELL, group, "Calibrate touch screen", 0));
    committed();
    req.operation = SETUP_UPGRADE;
    req.previous = CMP_SMB;
    req.selected = CMP_PS2;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_SHELL, group, "Touchpad settings", 0);
    CHECK(s && s->retirement && !s->owners_after);
    /* The SMBus driver of an earlier install is held in the upgrade of the
     * PS/2 driver: it stays, and so does its item. */
    seed();
    req.selected = CMP_PS2 | CMP_SMB;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == (CMP_PS2 | CMP_SMB));
    committed();
    req.operation = SETUP_UPGRADE;
    req.previous = req.selected;
    sys.competing = CMP_SMB;
    source[0].live.bytes[0] = 77;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == CMP_PS2 && plan.blocked == CMP_SMB && plan.count);
    s = find(OBJ_SHELL, group, "Touchpad settings", 0);
    CHECK(!s || !s->retirement);
    /* Its removal is asked for and held: another program changed its service. */
    sys.competing = 0;
    req.selected = CMP_PS2;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_SHELL, group, "Touchpad settings", 0);
    CHECK(plan.removed == CMP_SMB && s && s->retirement);
    for (i = 0; i < sys.entry_count; ++i)
        if (live[i].object.kind == OBJ_SERVICE && !strcmp(live[i].object.name, "RDCSMB"))
            live[i].live.bytes[live[i].live.length - 2] ^= 1;
    setup_plan(&sys, &req, &plan);
    s = find(OBJ_SHELL, group, "Touchpad settings", 0);
    CHECK(plan.selected == CMP_PS2 && plan.blocked == CMP_SMB && !plan.removed && plan.count);
    CHECK(!s || !s->retirement);
}

static void selected_plan_consent(void)
{
    struct setup_decision decision;
    unsigned long default_digest, selected_digest;
    struct setup_entry *existing;

    seed();
    sys.os = OS_NT40;
    existing = entry(OBJ_VALUE, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID",
                     "DisplayName", number(42));
    existing->flags = ENTRY_REPLACEABLE;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.consent & CMP_COMMON);
    default_digest = setup_plan_digest(&plan);

    req.selected = CMP_SMB;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == CMP_SMB && plan.count && plan.consent == CMP_COMMON);
    selected_digest = setup_plan_digest(&plan);

    memset(&decision, 0, sizeof(decision));
    decision.displayed = &plan;
    decision.request = plan.request;
    decision.observation = sys.observation;
    decision.generation = sys.generation;
    decision.selected = plan.selected;
    decision.plan_digest = default_digest;
    decision.accepted = 1;

    setup_plan(&sys, &req, &plan);
    CHECK(setup_authorize(&plan, &decision, sys.observation, sys.generation) == REASON_STALE);
    decision.plan_digest = selected_digest;
    decision.accepted = 0;
    CHECK(setup_authorize(&plan, &decision, sys.observation, sys.generation) == REASON_CANCELLED);
    decision.accepted = 1;
    CHECK(setup_authorize(&plan, &decision, sys.observation, sys.generation) == REASON_CONSENT);
    decision.consent = CMP_COMMON;
    CHECK(setup_authorize(&plan, &decision, sys.observation, sys.generation) == REASON_NONE);
}

static void defaults_and_conflicts(void)
{
    struct setup_entry *e, *saved;
    const struct setup_step *step, *consume;
    seed();
    setup_plan(&sys, &req, &plan);
    committed();
    e = inventory(OBJ_VALUE, ps2_params, "DebugLevel");
    e->live = e->installed = e->old_default = number(2);
    saved = entry(OBJ_VALUE, retained, "DebugLevel", number(1));
    saved->old_default = number(2);
    saved->flags = ENTRY_OWNED | ENTRY_SETTING;
    saved->owners = CMP_PS2;
    saved->original = absent;
    req.operation = SETUP_UPGRADE;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    consume = find(OBJ_VALUE, retained, "DebugLevel", 0);
    CHECK(step && consume && consume->after >= step->id &&
          step->shipped_default.bytes[0] == 1 && step->inverse.bytes[0] == 2);
    committed();
    CHECK(e->old_default.bytes[0] == 1 && !(saved->flags & ENTRY_OWNED));
    e->live = number(5);
    saved->flags = ENTRY_OWNED | ENTRY_SETTING;
    saved->owners = CMP_PS2;
    saved->live = saved->old_default = number(1);
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_VALUE, ps2_params, "DebugLevel", 0) &&
          !find(OBJ_VALUE, retained, "DebugLevel", 0));
    e->live = number(1);
    saved->live = number(2);
    saved->old_default = number(2);
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    consume = find(OBJ_VALUE, retained, "DebugLevel", 0);
    CHECK(step && consume && step->action == STEP_INVENTORY && consume->after >= step->id);
    e->flags |= ENTRY_SHARED;
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_VALUE, ps2_params, "DebugLevel", 0) && plan.result == EXIT_PENDING);
    req.selected = 0;
    req.purge = 1;
    saved->flags |= ENTRY_SHARED;
    setup_plan(&sys, &req, &plan);
    CHECK(!plan.count && plan.result == EXIT_PENDING && plan.blocked_count >= 2);
    e->flags &= ~ENTRY_SHARED;
    saved->flags &= ~ENTRY_SHARED;
    e = entry(OBJ_VALUE, ps2_params, "UnownedCalibration", number(8));
    e->flags = ENTRY_CALIBRATION;
    e->original = absent;
    setup_plan(&sys, &req, &plan);
    CHECK(!plan.count && plan.result == EXIT_PENDING);
}

static void boundaries_and_evidence(void)
{
    static struct setup_affected affected;
    struct setup_entry *e;
    const struct setup_step *step;
    unsigned i, mask = 0;
    seed();
    req.selected = CMP_PS2 | CMP_HIDI;
    sys.i2c_keyboard = sys.independent_input = 1;
    sys.takeover = CMP_HIDI;
    e = entry(OBJ_START, "plathidi", "", number(4));
    e->flags = ENTRY_OWNED;
    e->owners = CMP_HIDI;
    e->installed = e->live;
    e->original = number(1);
    sys.handback_ready = CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    step = plan.count ? &steps[plan.count - 1] : 0;
    CHECK(step && step->verify == VERIFY_RDC_INPUT && step->i2c_verify == VERIFY_RDC_I2C &&
          step->inverse_verify == VERIFY_STOCK_INPUT &&
          step->inverse_i2c_verify == VERIFY_RELEASED_I2C &&
          !strcmp(step->i2c_input.name, sys.i2c_input.name));
    committed();
    sys.handback_ready = CMP_HIDI;
    req.selected = CMP_SMB;
    req.operation = SETUP_UPGRADE;
    setup_plan(&sys, &req, &plan);
    for (i = 0; i < plan.count; ++i)
        if (steps[i].handback)
            break;
    if (i < plan.count) {
        struct setup_step_event event;
        CHECK(setup_step_event(&plan, i, &event) && event.inverse_after == steps[i].inverse_after &&
              event.inverse_action == INVERSE_RESTART && event.i2c_timed &&
              event.inverse_verify == VERIFY_RDC_INPUT && event.i2c_verify == VERIFY_PLATFORM_I2C &&
              event.inverse_i2c_verify == VERIFY_I2C_STOOD_DOWN);
    }
    CHECK(i < plan.count && steps[i].handback == (CMP_PS2 | CMP_HIDI) &&
          steps[i].verify == VERIFY_STOCK_INPUT && steps[i].i2c_verify == VERIFY_PLATFORM_I2C &&
          steps[i].inverse_i2c_verify == VERIFY_I2C_STOOD_DOWN && steps[i].inverse_after < steps[i].id);
    sys.competing = CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.removed == CMP_PS2 && plan.selected == CMP_SMB &&
          plan.result == EXIT_PENDING && !find(OBJ_START, "plathidi", "", 0));

    seed();
    req.selected = CMP_PS2 | CMP_SMB | CMP_HIDI | CMP_HOSTED | CMP_SERIAL;
    sys.competing = CMP_SMB;
    sys.base_before_pointer = 0;
    setup_plan(&sys, &req, &plan);
    for (i = 0; i < plan.blocked_count; ++i) {
        struct setup_blocked_event event;
        const struct setup_blocked_target *target = &plan.blocked_targets[i];
        CHECK(setup_blocked_event(&plan, i, &event) && event.id == i + 1 &&
              event.component == target->component && event.reason == target->reason);
        if ((target->component == CMP_SMB && target->reason == REASON_OWNER) ||
            (target->component == CMP_HIDI && target->reason == REASON_PLATFORM_BUS) ||
            /* No adapter here qualifies the early-NT touch routes. */
            (target->component == CMP_HOSTED && target->reason == REASON_UNQUALIFIED) ||
            (target->component == CMP_SERIAL && target->reason == REASON_UNQUALIFIED))
            mask |= target->component;
    }
    CHECK(mask == (CMP_SMB | CMP_HIDI | CMP_HOSTED | CMP_SERIAL) &&
          plan.selected == CMP_PS2 && plan.result == EXIT_PENDING);
    req.mode = SETUP_PREVIEW;
    sys.pending = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.recovery_required && plan.result == EXIT_DONE && !plan.count);

    seed();
    e = entry(OBJ_VALUE, "Services\\Fixture", "Effect", absent);
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_SERVICE, "RDCPS2", "", 0);
    CHECK(step != 0);
    if (step) {
        memset(&affected, 0, sizeof(affected));
        affected.primary.object = step->object;
        affected.primary.expected = step->expected;
        affected.primary.intended = step->intended;
        affected.primary.inverse = step->inverse;
        affected.count = 1;
        affected.related[0].object = e->object;
        affected.related[0].expected = affected.related[0].inverse = absent;
        affected.related[0].intended = number(55);
        sys.affected = &affected;
        sys.affected_count = 1;
        setup_plan(&sys, &req, &plan);
        step = find(OBJ_SERVICE, "RDCPS2", "", 0);
        CHECK(step && step->related_count == 1 && step->related[0].intended.bytes[0] == 55);
        e->flags = ENTRY_SHARED;
        setup_plan(&sys, &req, &plan);
        CHECK(plan.reason == REASON_OWNER && !plan.count);
    }
    seed();
    sys.exact_routes &= ~(1U << OBJ_SHELL);
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason != REASON_UNQUALIFIED && plan.count);
    seed();
    sys.exact_routes &= ~(1U << OBJ_SERVICE);
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_UNQUALIFIED && !plan.count);
    seed();
    sys.entries = 0;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_EVIDENCE && !plan.count);
    seed();
    plan.steps = 0;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_EVIDENCE && !plan.count);
    seed();
    e = entry(OBJ_VALUE, "Unused", "", number(5));
    memset(e->object.name, 'a', SETUP_NAME - 1);
    memset(e->object.value, 'b', sizeof(e->object.value) - 1);
    e->live.length = SETUP_DATA;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_RESTART);
    e->live.length++;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.reason == REASON_EVIDENCE && !plan.count);
    seed();
    sys.stock_ports = 0;
    sys.os = OS_NT31;
    sys.i2c_keyboard = sys.independent_input = 1;
    req.selected = CMP_HIDI;
    sys.stock_ports = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == CMP_HIDI);
    sys.stock_ports = 0;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.result == EXIT_RESTART && plan.selected == CMP_HIDI &&
          plan.steps[plan.count - 1].i2c_timed);
}



static void related_primary(void)
{
    static struct setup_affected affected;
    struct setup_entry *e;
    const struct setup_step *step;
    seed();
    e = entry(OBJ_VALUE, ps2_params, "DebugLevel", number(15));
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_SERVICE, "RDCPS2", "", 0);
    CHECK(step != 0);
    if (!step)
        return;
    memset(&affected, 0, sizeof(affected));
    affected.primary.object = step->object;
    affected.primary.expected = affected.primary.inverse = step->expected;
    affected.primary.intended = step->intended;
    affected.count = 1;
    affected.related[0].object = e->object;
    affected.related[0].expected = affected.related[0].inverse = e->live;
    affected.related[0].intended = affected.related[0].first_original = absent;
    affected.related[0].track = 1;
    affected.related[0].owners_after = CMP_HIDI;
    sys.affected = &affected;
    sys.affected_count = 1;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_SERVICE, "RDCPS2", "", 0);
    CHECK(step && step->related_count == 1 && step->related[0].owners_after == CMP_PS2 &&
          step->related[0].first_original.bytes[0] == 15);
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    CHECK(step && step->expected.presence == STATE_ABSENT && step->first_original.bytes[0] == 15 &&
          step->owners_after == CMP_PS2 && (step->entry_flags & ENTRY_EFFECT));
}

static void owner_collateral(void)
{
    static struct setup_affected affected;
    const struct setup_step *step;
    unsigned alias;
    for (alias = 0; alias < 2; ++alias) {
        struct setup_entry *raw;
        seed();
        req.selected = CMP_SMB;
        raw = alias ? entry(OBJ_VALUE, "Services\\i8042prt", "Start", number(1)) : &live[0];
        setup_plan(&sys, &req, &plan);
        step = find(OBJ_SERVICE, "RDCSMB", "", 0);
        CHECK(step != 0);
        if (!step)
            return;
        memset(&affected, 0, sizeof(affected));
        affected.primary.object = step->object;
        affected.primary.expected = affected.primary.inverse = step->expected;
        affected.primary.intended = step->intended;
        affected.count = 1;
        affected.related[0].object = raw->object;
        affected.related[0].expected = affected.related[0].inverse = raw->live;
        affected.related[0].intended = number(4);
        affected.related[0].track = 1;
        affected.related[0].first_original = raw->live;
        sys.affected = &affected;
        sys.affected_count = 1;
        setup_plan(&sys, &req, &plan);
        CHECK(plan.blocked == CMP_SMB && !plan.selected && !plan.count);
    }
}

static void shared_parameters(void)
{
    struct setup_entry *e;
    const struct setup_step *step;
    seed();
    req.selected = CMP_PS2 | CMP_SMB;
    setup_plan(&sys, &req, &plan);
    committed();
    e = inventory(OBJ_VALUE, ps2_params, "DebugLevel");
    CHECK(e != 0);
    if (!e)
        return;
    e->owners |= CMP_SMB;
    e->flags |= ENTRY_EFFECT;
    req.operation = SETUP_UPGRADE;
    req.selected = CMP_SMB;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    CHECK(step && step->action == STEP_INVENTORY && step->owners_after == CMP_SMB);
    CHECK(!find(OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2", "DebugLevel", 0));
    committed();

    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    CHECK(step && step->intended.presence == STATE_ABSENT && !step->owners_after);
}

/* A refused device left Diagnostics, which the product can only see. */
static void diagnostics_seen_only(int service_was_there)
{
    struct setup_entry *e, *svc;
    unsigned i, writes = 0;
    seed();
    setup_plan(&sys, &req, &plan);
    committed();
    svc = inventory(OBJ_SERVICE, "RDCPS2", "");
    if (service_was_there) {
        svc->original = svc->installed;
        svc->original.bytes[0] = 4;
        svc->original.bytes[2] = 2;
    }
    e = diagnostic_entry(number(7));
    e->live.type = e->live.length = 0;
    memset(&e->installed, 0, sizeof(e->installed));
    e->installed.presence = STATE_ABSENT;
    e->original = e->installed;
    e->flags = ENTRY_OWNED | ENTRY_DIAG_BASELINE;
    e->owners = CMP_PS2;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    setup_plan(&sys, &req, &plan);
    for (i = 0; i < plan.count; ++i)
        writes += steps[i].object.kind == OBJ_SUBTREE && steps[i].action == STEP_WRITE &&
                  !strcmp(steps[i].object.name, e->object.name);
    CHECK(!writes);
    if (service_was_there)
        CHECK(plan.blocked_count);
    else
        CHECK((plan.removed & CMP_PS2) && !plan.blocked_count);
}

static void diagnostics_collateral(void)
{
    static struct setup_affected affected;
    struct setup_entry *e, *svc;
    const struct setup_step *restore;
    unsigned i;
    seed();
    setup_plan(&sys, &req, &plan);
    committed();
    svc = inventory(OBJ_SERVICE, "RDCPS2", "");
    svc->original = svc->installed;
    svc->original.bytes[0] = 4;
    svc->original.bytes[2] = 2;
    e = diagnostic_entry(number(7));
    e->live.type = SETUP_BACKUP;
    e->installed = e->original = e->live;
    e->original.bytes[0] = 8;
    e->flags = ENTRY_OWNED;
    e->owners = CMP_PS2;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    setup_plan(&sys, &req, &plan);
    for (i = 0; i < plan.count && !steps[i].handback; ++i)
        ;
    restore = find(OBJ_SERVICE, svc->object.name, "", i + 1);
    CHECK(restore && restore->intended.bytes[2] == 2);
    if (!restore)
        return;
    memset(&affected, 0, sizeof(affected));
    affected.primary.object = svc->object;
    affected.primary.expected = affected.primary.inverse = restore->expected;
    affected.primary.intended = restore->intended;
    affected.count = 1;
    affected.related[0].object = e->object;
    affected.related[0].expected = affected.related[0].inverse = e->original;
    affected.related[0].intended = absent;
    sys.affected = &affected;
    sys.affected_count = 1;
    setup_plan(&sys, &req, &plan);
    CHECK(!plan.removed && plan.blocked_count == 1 &&
          plan.blocked_targets[0].object.kind == OBJ_SUBTREE);
}

static void effect_retirement(void)
{
    struct setup_entry *e;
    const struct setup_step *step;
    seed();
    setup_plan(&sys, &req, &plan);
    committed();
    e = entry(OBJ_VALUE, "Services\\Fixture", "Effect", number(56));
    e->original = number(15);
    e->installed = e->live;
    e->owners = CMP_PS2;
    /* An inventory written before independent effects were marked. */
    e->flags = ENTRY_OWNED;
    req.selected = 0;
    req.operation = SETUP_UNINSTALL;
    sys.source_count = sys.source_ok = 0;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, e->object.name, e->object.value, 0);
    CHECK(step && step->intended.bytes[0] == 15 && step->inverse.bytes[0] == 56 &&
          step->retirement && !step->owners_after);
    e->live = number(88);
    setup_plan(&sys, &req, &plan);
    CHECK(!plan.count && plan.blocked_count == 1 && plan.blocked == CMP_PS2 &&
          !strcmp(plan.blocked_targets[0].object.value, "Effect"));
}

static void review_round(void)
{
    const struct setup_step *step, *enable, *disable;
    struct setup_entry *e;
    unsigned i;
    seed();
    setup_plan(&sys, &req, &plan);
    committed();
    req.operation = SETUP_UPGRADE;
    req.selected = CMP_SMB | CMP_HIDI;
    entry(OBJ_SERVICE, "RDCSMB", "", number(1));
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == CMP_HIDI && plan.removed == CMP_PS2 &&
          plan.blocked == CMP_SMB && plan.blocked_targets[0].object.kind == OBJ_SERVICE);
    --sys.entry_count;
    source[1].live = absent;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == CMP_HIDI && plan.removed == CMP_PS2 &&
          plan.blocked == CMP_SMB && plan.blocked_targets[0].reason == REASON_SOURCE &&
          plan.blocked_targets[0].object.kind == OBJ_FILE);

    req.selected = CMP_PS2;
    e = inventory(OBJ_VALUE, ps2_params, "DebugLevel");
    e->old_default = number(2);
    e->live = number(9);
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    CHECK(step && step->action == STEP_INVENTORY && step->intended.bytes[0] == 9 &&
          step->shipped_default.bytes[0] == 1);
    committed();
    e->live = number(2);
    setup_plan(&sys, &req, &plan);
    CHECK(!find(OBJ_VALUE, ps2_params, "DebugLevel", 0));

    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.deferred_files = 1;
    inventory(OBJ_FILE, files[0], "")->flags |= ENTRY_LOADED;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_FILE, files[0], "", 0);
    CHECK(step && step->action == STEP_DEFER_FILE && step->related_count == 1 &&
          step->related[0].intended.type == SETUP_DELETE && step->id < plan.count);

    e = diagnostic_entry(number(7));
    e->live.type = SETUP_BACKUP;
    e->installed = e->original = e->live;
    e->original.bytes[0] = 8;
    e->flags = ENTRY_OWNED;
    e->owners = CMP_PS2;
    setup_plan(&sys, &req, &plan);
    CHECK(!plan.removed && plan.blocked == CMP_PS2 &&
          !find(OBJ_SUBTREE, e->object.name, "", 0));
    inventory(OBJ_SERVICE, "RDCPS2", "")->original =
        inventory(OBJ_SERVICE, "RDCPS2", "")->installed;
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_SUBTREE, e->object.name, "", 0);
    CHECK(step && step->intended.bytes[0] == 8 && step->inverse.bytes[0] == 7);
    e->live.bytes[0] = 9;
    setup_plan(&sys, &req, &plan);
    CHECK(!plan.removed && plan.blocked == CMP_PS2);

    seed();
    req.selected = CMP_HIDI;
    sys.takeover = CMP_HIDI;
    sys.handback_ready = CMP_HIDI;
    e = entry(OBJ_START, "plathidi", "", number(4));
    setup_plan(&sys, &req, &plan);
    CHECK(!plan.selected && plan.blocked == CMP_HIDI);
    e->flags = ENTRY_OWNED;
    e->owners = CMP_HIDI;
    e->installed = e->live;
    e->original = number(1);
    setup_plan(&sys, &req, &plan);
    step = plan.count ? &steps[plan.count - 1] : 0;
    CHECK(step && step->i2c_verify == VERIFY_RDC_I2C &&
          step->inverse_i2c_verify == VERIFY_RELEASED_I2C);
    e->installed = e->live = absent;
    setup_plan(&sys, &req, &plan);
    CHECK(plan.selected == CMP_HIDI && !plan.blocked_count);
    committed();
    req.selected = 0;
    req.operation = SETUP_UNINSTALL;
    setup_plan(&sys, &req, &plan);
    disable = find(OBJ_SERVICE, "RDCHIDI", "", 0);
    enable = find(OBJ_START, "plathidi", "", 0);
    for (i = 0; i < plan.count && steps[i].action != STEP_RESTART; ++i)
        ;
    CHECK(enable && enable->action == STEP_INVENTORY && !enable->owners_after &&
          enable->expected.presence == STATE_ABSENT &&
          enable->intended.presence == STATE_ABSENT &&
          !find(OBJ_START, "plathidi", "", enable->id));
    CHECK(disable && enable && i < plan.count && disable->id < steps[i].id &&
          enable->id < steps[i].id && steps[i].handback == CMP_HIDI &&
          steps[i].i2c_verify == VERIFY_RELEASED_I2C);

    e->installed = e->live = number(4);
    setup_plan(&sys, &req, &plan);
    disable = find(OBJ_SERVICE, "RDCHIDI", "", 0);
    enable = find(OBJ_START, "plathidi", "", 0);
    for (i = 0; i < plan.count && steps[i].action != STEP_RESTART; ++i)
        ;
    CHECK(disable && enable && i < plan.count && disable->id < steps[i].id &&
          steps[i].id < enable->id && !steps[i].handback &&
          steps[i].i2c_verify == VERIFY_I2C_STOOD_DOWN);

    seed();
    req.selected = CMP_HIDI;
    sys.i2c_keyboard = sys.independent_input = 1;
    setup_plan(&sys, &req, &plan);
    committed();
    req.selected = 0;
    req.operation = SETUP_UNINSTALL;
    setup_plan(&sys, &req, &plan);
    for (i = 0; i < plan.count && !steps[i].handback; ++i)
        ;
    CHECK(i < plan.count && steps[i].i2c_verify == VERIFY_RELEASED_I2C &&
          steps[i].inverse_i2c_verify == VERIFY_RDC_I2C);
}

static void full_capacity(void)
{
    const char *const names[] = { "RDCPS2", "RDCSMB", "RDCHIDI" };
    unsigned driver, i, count, exports = 0, restores = 0;
    char key[SETUP_NAME], name[32];
    seed();
    req.selected = CMP_PS2 | CMP_SMB | CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    committed();
    for (driver = 0; driver < 3; ++driver) {
        sprintf(key, "Services\\%s\\Parameters", names[driver]);
        count = 0;
        for (i = 0; i < sys.entry_count; ++i)
            if (!strcmp(live[i].object.name, key)) {
                live[i].live.bytes[0] ^= 0x80;
                ++count;
            }
        for (; count < 125; ++count) {
            struct setup_entry *e;
            sprintf(name, "Calibration%u", count);
            e = entry(OBJ_VALUE, key, name, number(count));
            e->flags = ENTRY_OWNED | ENTRY_CALIBRATION;
            e->owners = 1U << driver;
            e->installed = e->live;
            e->original = absent;
        }
    }
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    setup_plan(&sys, &req, &plan);
    for (i = 0; i < plan.count; ++i)
        if (steps[i].object.kind == OBJ_VALUE) {
            exports += strstr(steps[i].object.name, "\\Retained\\") != 0;
            restores += strstr(steps[i].object.name, "\\Parameters") != 0;
        }
    CHECK(plan.result == EXIT_RESTART && plan.removed == req.previous &&
          exports == 375 && restores == 375 && plan.count > 750);
    if (plan.result != EXIT_RESTART)
        return;
    printf("Full removal: %u steps, %u exports, %u Parameters removals\n",
           plan.count, exports, restores);
    committed();
    req.operation = SETUP_INSTALL;
    req.selected = CMP_PS2 | CMP_SMB | CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    restores = exports = 0;
    for (i = 0; i < plan.count; ++i)
        if (steps[i].object.kind == OBJ_VALUE) {
            exports += strstr(steps[i].object.name, "\\Retained\\") != 0;
            restores += strstr(steps[i].object.name, "\\Parameters") != 0;
        }
    CHECK(plan.result == EXIT_RESTART && plan.selected == req.selected &&
          exports == 375 && restores == 375 && plan.count > 750);
}

static int snapshots_equal(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    return a->presence == b->presence && a->type == b->type && a->length == b->length &&
           !memcmp(a->bytes, b->bytes, a->length);
}

static void parity(void)
{
    const char *const names[] = { "RDCPS2", "RDCSMB", "RDCHIDI" };
    const char *const classes[] = { "Services\\Kbdclass\\Parameters",
                                    "Services\\Mouclass\\Parameters" };
    enum setup_os os;
    unsigned driver, i, j, mask;
    for (os = OS_NT31; os <= OS_NT40; ++os)
        for (driver = 0; driver < 3; ++driver) {
            const struct setup_step *staged, *enabled;
            struct setup_snapshot defaults[2], originals[2], on, off;
            seed();
            sys.os = os;
            req.selected = mask = 1U << driver;
            if (os != OS_NT31) {
                if (mask != CMP_SMB)
                    sys.keyboard_additional = mask;
                sys.pointer_additional = mask;
            }
            originals[0] = number(7);
            originals[1] = absent;
            entry(OBJ_VALUE, classes[0], "ConnectMultiplePorts", originals[0]);
            setup_plan(&sys, &req, &plan);
            staged = find(OBJ_SERVICE, names[driver], "", 0);
            enabled = staged ? find(OBJ_SERVICE, names[driver], "", staged->id) : 0;
            CHECK(staged && enabled);
            if (!staged || !enabled)
                continue;
            CHECK(snapshots_equal(&staged->inverse, &absent) &&
                  snapshots_equal(&enabled->inverse, &staged->intended) &&
                  snapshots_equal(&enabled->first_original, &absent));
            CHECK(staged->intended.length == enabled->intended.length &&
                  staged->intended.bytes[0] == 4 &&
                  !memcmp(staged->intended.bytes + 1, enabled->intended.bytes + 1,
                          enabled->intended.length - 1));
            on = enabled->intended;
            off = staged->intended;
            printf("PARITY %u %s %u ", (unsigned)os, names[driver], enabled->intended.type);
            for (j = 0; j < enabled->intended.length; ++j)
                printf("%02x", (unsigned)enabled->intended.bytes[j]);
            for (i = 0; i < 2; ++i) {
                const struct setup_step *c = find(OBJ_VALUE, classes[i], "ConnectMultiplePorts", 0);
                defaults[i] = c ? c->intended : absent;
                printf(" %u ", defaults[i].type);
                if (!c)
                    printf("-");
                else
                    for (j = 0; j < defaults[i].length; ++j)
                        printf("%02x", (unsigned)defaults[i].bytes[j]);
            }
            printf("\n");
            for (i = 0; i < plan.count; ++i) {
                const struct setup_step *s = &plan.steps[i];
                if (s->object.kind != OBJ_VALUE ||
                    s->shipped_default.presence != STATE_PRESENT)
                    continue;
                printf("PARAM %u %s %s %u ", (unsigned)os,
                       s->object.name, s->object.value, s->intended.type);
                for (j = 0; j < s->intended.length; ++j)
                    printf("%02x", (unsigned)s->intended.bytes[j]);
                printf(" %u ", s->shipped_default.type);
                for (j = 0; j < s->shipped_default.length; ++j)
                    printf("%02x", (unsigned)s->shipped_default.bytes[j]);
                printf("\n");
            }
            for (i = 0; i < 2; ++i) {
                const struct setup_step *c = find(OBJ_VALUE, classes[i], "ConnectMultiplePorts", 0);
                if (c)
                    CHECK(c->id > staged->id && c->id < enabled->id && snapshots_equal(&c->inverse, &originals[i]));
            }
            committed();
            req.operation = SETUP_UNINSTALL;
            req.selected = 0;
            setup_plan(&sys, &req, &plan);
            staged = find(OBJ_SERVICE, names[driver], "", 0);
            enabled = staged ? find(OBJ_SERVICE, names[driver], "", staged->id) : 0;
            CHECK(staged && enabled && snapshots_equal(&staged->inverse, &on) &&
                  snapshots_equal(&staged->intended, &off) &&
                  snapshots_equal(&enabled->inverse, &off) &&
                  snapshots_equal(&enabled->intended, &absent));
            for (i = 0; i < 2; ++i) {
                const struct setup_step *c = find(OBJ_VALUE, classes[i], "ConnectMultiplePorts", 0);
                CHECK(defaults[i].presence == STATE_ABSENT ? !c :
                      (c && snapshots_equal(&c->intended, &originals[i]) &&
                       snapshots_equal(&c->inverse, &defaults[i])));
            }
        }
}

static struct setup_affected key_path;
static const struct setup_object shallow_key = {
    OBJ_KEY, "Services\\RDCPS2", ""
};
static const struct setup_object deep_key = {
    OBJ_KEY, "Services\\RDCPS2\\Parameters", ""
};

static void declare_fixture_keys(const struct setup_step *step, int preexisting)
{
    unsigned i;
    memset(&key_path, 0, sizeof(key_path));
    key_path.primary.object = step->object;
    key_path.primary.expected = step->expected;
    key_path.primary.intended = step->intended;
    key_path.primary.inverse = step->inverse;
    key_path.count = preexisting ? 1 : 2;
    for (i = 0; i < key_path.count; ++i) {
        struct setup_effect *e = &key_path.related[i];
        e->object = (i || preexisting) ? deep_key : shallow_key;
        e->expected = e->inverse = e->first_original = absent;
        e->intended.presence = STATE_PRESENT;
        e->intended.type = SETUP_KEY_CREATION;
        e->track = 1;
        e->owners_after = CMP_PS2;
    }
    sys.affected = &key_path;
    sys.affected_count = 1;
}

static void created_key_plan(void)
{
    const struct setup_step *step;
    seed();
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    CHECK(step != 0);
    if (!step)
        return;
    declare_fixture_keys(step, 0);
    setup_plan(&sys, &req, &plan);
    step = find(OBJ_VALUE, ps2_params, "DebugLevel", 0);
    CHECK(step && step->related_count == 2);
    CHECK(step && step->related[0].object.kind == OBJ_KEY &&
          !strcmp(step->related[0].object.name, shallow_key.name));
    CHECK(step && !strcmp(step->related[1].object.name, deep_key.name) &&
          step->related[1].track && step->related[1].owners_after == CMP_PS2 &&
          step->related[1].first_original.presence == STATE_ABSENT);
}

static void i2c_stand_down_plan(void)
{
    const struct setup_step *off, *enable;
    unsigned i;
    seed();
    req.selected = CMP_HIDI;
    sys.takeover = sys.handback_ready = CMP_HIDI;
    sys.i2c_owner_clear = 0;
    sys.independent_input = 1;
    entry(OBJ_START, "plathidi", "", number(2));
    setup_plan(&sys, &req, &plan);
    off = find(OBJ_START, "plathidi", "", 0);
    CHECK(off && off->first_original.bytes[0] == 2 && off->intended.bytes[0] == 4);
    for (i = 0; i < plan.count; ++i)
        if (steps[i].action == STEP_RESTART && steps[i].i2c_verify == VERIFY_I2C_STOOD_DOWN)
            break;
    CHECK(off && i < plan.count && off->id < steps[i].id);
    enable = find(OBJ_SERVICE, "RDCHIDI", "", i + 1);
    if (enable && !enable->ownership)
        enable = find(OBJ_SERVICE, "RDCHIDI", "", enable->id);
    CHECK(enable && enable->ownership && enable->intended.bytes[0] == 1);
    CHECK(plan.selected == CMP_HIDI && plan.consent == CMP_HIDI);

    sys.competing = CMP_HIDI;
    setup_plan(&sys, &req, &plan);
    CHECK(!plan.selected && !plan.count);
}

int main(void)
{
    i2c_stand_down_plan();
    preflight();
    device_type_items();
    stock();
    settings();
    loaded_upgrade();
    arp_name();
    original_file();
    owners_and_output();
    nt31_i2c_keyboard();
    families();
#ifndef PLAN_ONLY
    fake_fixture();
#endif
    review_regressions();
    lifecycle();
    selected_plan_consent();
    defaults_and_conflicts();
    boundaries_and_evidence();
    related_primary();
    created_key_plan();
    owner_collateral();
    shared_parameters();
    diagnostics_collateral();
    diagnostics_seen_only(0);
    diagnostics_seen_only(1);
    effect_retirement();
    review_round();
    full_capacity();
    parity();
    printf("%u checks, %u failures\n", checks, failures);
    return failures != 0;
}
