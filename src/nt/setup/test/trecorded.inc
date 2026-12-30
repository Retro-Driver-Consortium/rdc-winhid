/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Whole PCs with NT 3.1 to 4.0, read by the product's own fact adapter and
 * assembled by the product's own real_ports. No owner, guard or effect hook
 * is set: a machine is admitted only by what its registry and services say.
 * The port map values, image paths and service states follow the readings
 * in docs/testing/nt-setup-host.md. */
void product_fill_services(struct real_system *, struct setup_services_port *);

#define REC_KEYBOARDS "HARDWARE\\DEVICEMAP\\KeyboardPort"
#define REC_POINTERS "HARDWARE\\DEVICEMAP\\PointerPort"
#define REC_SERVICE "\\REGISTRY\\Machine\\System\\ControlSet001\\Services\\"
#define REC_KBD_ROW "Services\\Kbdclass\\Parameters"
#define REC_MOU_ROW "Services\\Mouclass\\Parameters"

enum recorded_change {
    REC_PLAIN, REC_NO_POINTER, REC_HOSTED, REC_NO_MAPS, REC_KEYBOARD_UNREAD, REC_POINTER_UNREAD,
    REC_OTHER_KEYBOARD, REC_CLASS_UNREAD, REC_PS2_OFF, REC_KEYBOARD_OFF, REC_KEPT_MOUSE_OFF,
    REC_NO_STOCK_FILE, REC_STOCK_DISABLED,
    REC_PS2_ON, REC_STOCK_MANUAL,
    /* rdc-usb-windows's ports and class rows, installed before Setup, installed
     * before and removed before Setup's removal, and installed after Setup. */
    REC_USB_FIRST, REC_USB_GONE, REC_USB_LATER,
    /* Installed after Setup with no device attached at the removal, and the
     * same with its driver switched off. */
    REC_USB_UNPLUGGED, REC_USB_OFF, REC_USB_OLD, REC_USB_UNREAD,
    /* A keyboard port of RDCHIDI on a bus Setup cannot read. */
    REC_I2C_KEYBOARD
};
struct recorded_case {
    const char *name;
    enum recorded_change change;
    enum setup_ps2_refusal refusal;    /* On NT 3.5 to 4.0. */
    enum setup_ps2_refusal refusal31;
};
static const struct recorded_case recorded_cases[] = {
    { "stock PC", REC_PLAIN, PS2_ADMITTED, PS2_ADMITTED },
    { "PC without a pointer", REC_NO_POINTER, PS2_ADMITTED, PS2_ADMITTED },
    { "PC with hosted HID ports", REC_HOSTED, PS2_ADMITTED, PS2_ADMITTED },
    { "USB installed first", REC_USB_FIRST, PS2_ADMITTED, PS2_ADMITTED },
    { "USB installed first, removed first", REC_USB_GONE, PS2_ADMITTED, PS2_ADMITTED },
    { "USB installed later", REC_USB_LATER, PS2_ADMITTED, PS2_ADMITTED },
    { "USB installed later, device out", REC_USB_UNPLUGGED, PS2_ADMITTED, PS2_ADMITTED },
    { "USB driver switched off", REC_USB_OFF, PS2_ADMITTED, PS2_ADMITTED },
    { "old USB driver, device out", REC_USB_OLD, PS2_ADMITTED, PS2_ADMITTED },
    { "USB driver start unread", REC_USB_UNREAD, PS2_ADMITTED, PS2_ADMITTED },
    { "live I2C keyboard", REC_I2C_KEYBOARD, PS2_ADMITTED, PS2_ADMITTED },
    { "PC without port maps", REC_NO_MAPS, PS2_STOCK_NOT_SERVING, PS2_STOCK_NOT_SERVING },
    { "unread keyboard map", REC_KEYBOARD_UNREAD, PS2_PORTS_UNREAD, PS2_PORTS_UNREAD },
    { "unread pointer map", REC_POINTER_UNREAD, PS2_PORTS_UNREAD, PS2_PORTS_UNREAD },
    { "keyboard of another driver only", REC_OTHER_KEYBOARD, PS2_STOCK_NOT_SERVING, PS2_STOCK_NOT_SERVING },
    { "unread class row", REC_CLASS_UNREAD, PS2_CLASS_UNREAD, PS2_CLASS_UNREAD },
    { "RDCPS2 switched off", REC_PS2_OFF, PS2_SETTINGS, PS2_SETTINGS },
    { "RDCPS2 with Ps2=1", REC_PS2_ON, PS2_ADMITTED, PS2_ADMITTED },
    { "RDCPS2 without its keyboard", REC_KEYBOARD_OFF, PS2_SETTINGS, PS2_SETTINGS },
    { "kept setting without the mouse", REC_KEPT_MOUSE_OFF, PS2_SETTINGS, PS2_SETTINGS },
    { "missing i8042prt.sys", REC_NO_STOCK_FILE, PS2_STOCK_FILES, PS2_STOCK_FILES },
    { "i8042prt disabled", REC_STOCK_DISABLED, PS2_STOCK_NOT_SERVING, PS2_STOCK_NOT_SERVING },
    { "i8042prt started by hand", REC_STOCK_MANUAL, PS2_STOCK_NOT_SERVING, PS2_STOCK_NOT_SERVING }
};

static struct setup_ports lower, scm;
static enum recorded_change recorded_change;
static int rec_usb;                    /* USB ports are in the maps */
static int rec_start_unread;
static setup_read rec_lower_start;

static enum setup_status rec_start(void *ctx, const struct setup_object *o, struct setup_snapshot *s)
{
    return rec_start_unread && o->kind == OBJ_START && !strcmp(o->name, "WDMHOST") ?
           PORT_FAILURE : rec_lower_start(ctx, o, s);
}
static const char *recorded_name;
static enum setup_os recorded_os;
static int recorded_pad, recorded_bus, recorded_platform;

#define RECORD(x, what) do { if (!(x)) { ++failures; \
    printf("FAIL line %u: recorded %s on NT row %u: %s\n", (unsigned)__LINE__, recorded_name, \
           (unsigned)recorded_os, what); } } while (0)

static struct setup_object rec_object(enum setup_kind kind, const char *name, const char *value)
{
    struct setup_object o;
    memset(&o, 0, sizeof(o));
    o.kind = kind;
    strcpy(o.name, name);
    strcpy(o.value, value);
    return o;
}

static struct fake_slot *rec_slot(enum setup_kind kind, const char *name, const char *value)
{
    struct setup_object o = rec_object(kind, name, value);
    unsigned i;
    for (i = 0; i < fake.count; ++i)
        if (same_object(&fake.slots[i].object, &o))
            return &fake.slots[i];
    return NULL;
}

static void rec_set(enum setup_kind kind, const char *name, const char *value,
                    unsigned type, const void *bytes, unsigned length)
{
    struct setup_object o = rec_object(kind, name, value);
    struct fake_slot *s = rec_slot(kind, name, value);
    if (!s) {
        s = &fake.slots[fake.count++];
        memset(s, 0, sizeof(*s));
        s->object = o;
    }
    memset(&s->live, 0, sizeof(s->live));
    s->live.presence = type ? STATE_PRESENT : STATE_ABSENT;
    s->live.type = type;
    s->live.length = length;
    if (length)
        memcpy(s->live.bytes, bytes, length);
    s->durable = s->file_data = s->service_live = s->live;
}

static void rec_text(const char *key, const char *value, unsigned type, const char *text)
{
    rec_set(OBJ_VALUE, key, value, type, text, strlen(text) + 1);
}

static void rec_dword(enum setup_kind kind, const char *name, const char *value, unsigned number)
{
    unsigned char bytes[4] = { 0 };
    bytes[0] = (unsigned char)number;
    rec_set(kind, name, value, SETUP_DWORD, bytes, 4);
}

static unsigned rec_number(enum setup_kind kind, const char *name, const char *value)
{
    struct fake_slot *s = rec_slot(kind, name, value);
    return s && s->live.presence == STATE_PRESENT ? s->live.bytes[0] : 99;
}

/* The port maps are volatile: each boot's drivers write them anew. */
static void rec_maps(void)
{
    static const char *const values[] = {
        "\\Device\\KeyboardPort0", "\\Device\\KeyboardPort1", "\\Device\\PointerPort0", "\\Device\\PointerPort1"
    };
    const char *owner = fake.boot_stock ? REC_SERVICE "i8042prt" :
                        fake.boot_rdc ? REC_SERVICE "RDCPS2" : NULL;
    unsigned i;
    for (i = 0; i < LENGTH(values); ++i)
        rec_set(OBJ_VALUE, i < 2 ? REC_KEYBOARDS : REC_POINTERS, values[i], 0, NULL, 0);
    if (recorded_change == REC_NO_MAPS)
        return;
    if (recorded_change == REC_OTHER_KEYBOARD)
        owner = REC_SERVICE "WDMHOST";
    if (owner) {
        /* i8042prt stores its path without the final NUL. */
        rec_set(OBJ_VALUE, REC_KEYBOARDS, values[0], SETUP_SZ, owner, strlen(owner));
        if (recorded_change != REC_NO_POINTER || fake.boot_rdc)
            rec_text(REC_POINTERS, values[2], SETUP_SZ, owner);
    }
    if (recorded_change == REC_I2C_KEYBOARD)
        rec_text(REC_KEYBOARDS, values[1], SETUP_SZ, REC_SERVICE "RDCHIDI");
    if (rec_usb) {
        rec_text(REC_KEYBOARDS, values[1], SETUP_SZ, REC_SERVICE "WDMHOST");
        rec_text(REC_POINTERS, values[3], SETUP_SZ, REC_SERVICE "WDMHOST");
    }
}

static int rec_unread(const struct setup_object *o)
{
    return (recorded_change == REC_KEYBOARD_UNREAD && !strcmp(o->name, REC_KEYBOARDS)) ||
           (recorded_change == REC_POINTER_UNREAD && !strcmp(o->name, REC_POINTERS)) ||
           (recorded_change == REC_CLASS_UNREAD && !strcmp(o->name, REC_KBD_ROW));
}

static enum setup_status rec_read(void *ctx, const struct setup_object *o, struct setup_snapshot *s)
{
    return rec_unread(o) ? PORT_FAILURE : lower.registry.read(ctx, o, s);
}

static enum setup_status rec_list(void *ctx, const struct setup_object *o, unsigned index,
                                  struct setup_entry *e)
{
    return rec_unread(o) ? PORT_FAILURE : lower.registry.enumerate(ctx, o, index, e);
}

/* Every missing key on the way to a value, up to the root SCM created. */
static enum setup_status rec_keys(void *ctx, const struct setup_step *step, int inverse,
                                  struct setup_affected *set)
{
    char name[SETUP_NAME];
    unsigned i;
    (void)ctx;
    memset(set, 0, sizeof(*set));
    if (inverse && step->related_count) {
        set->count = step->related_count;
        memcpy(set->related, step->related, sizeof(step->related[0]) * step->related_count);
        return PORT_OK;
    }
    if (step->intended.presence == STATE_ABSENT)
        return PORT_OK;
    strcpy(name, step->object.name);
    for (;;) {
        struct fake_slot *key = rec_slot(OBJ_KEY, name, "");
        struct setup_effect *e;
        if (key && key->live.presence == STATE_PRESENT)
            break;
        if (real.fact_staged_service && !strncmp(name, "Services\\", 9) &&
            !strcmp(name + 9, real.fact_staged_service))
            break;
        if (set->count == SETUP_RELATED_LIMIT || !strchr(name, '\\'))
            return PORT_CONFLICT;
        for (i = set->count++; i; --i)
            set->related[i] = set->related[i - 1];
        e = &set->related[0];
        memset(e, 0, sizeof(*e));
        e->object = rec_object(OBJ_KEY, name, "");
        e->expected.presence = e->inverse.presence = e->first_original.presence = STATE_ABSENT;
        e->intended.presence = STATE_PRESENT;
        e->intended.type = SETUP_KEY_CREATION;
        e->track = 1;
        *strrchr(name, '\\') = 0;
    }
    return PORT_OK;
}

/* A stock driver has a load order tag, which the service record cannot hold. */
static enum setup_status rec_configuration(void *ctx, const struct setup_object *o,
                                           struct setup_snapshot *s)
{
    if (o->kind == OBJ_SERVICE && !strcmp(o->name, "i8042prt"))
        return PORT_FAILURE;
    return lower.services.configuration(ctx, o, s);
}

static int rec_running(const char *name)
{
    return !strcmp(name, "i8042prt") ? fake.boot_stock :
           !strcmp(name, "Kbdclass") ? 1 :
           !strcmp(name, "Mouclass") ? recorded_change != REC_NO_POINTER :
           !strcmp(name, SETUP_BUS_NAME) ? recorded_bus :
           !strcmp(name, "RDCPS2") ? fake.boot_rdc :
           !strcmp(name, "RDCSMB") ? fake.boot_rdc_smb :
           !strcmp(name, "RDCHIDI") && fake.boot_rdc_i2c;
}

static enum setup_status rec_live(void *ctx, const struct setup_object *o, struct setup_snapshot *s)
{
    int running;
    (void)ctx;
    memset(s, 0, sizeof(*s));
    s->presence = STATE_ABSENT;
    running = rec_running(o->name);
    if (!running && strcmp(o->name, "i8042prt") && strcmp(o->name, "Mouclass")) {
        struct fake_slot *slot = rec_slot(OBJ_SERVICE, o->name, "");
        if (!slot || slot->live.presence != STATE_PRESENT)
            return PORT_OK;
    }
    s->presence = STATE_PRESENT;
    s->type = SETUP_DWORD;
    s->length = 4;
    s->bytes[0] = (unsigned char)(running ? SERVICE_RUNNING : SERVICE_STOPPED);
    return PORT_OK;
}

/* A running driver's service is only marked: SCM deletes it at the restart. */
static char rec_marked[4][16];
static unsigned rec_marks;

/* SCM keeps the service's own key and deletes everything below it. */
static int rec_platform_comes;          /* its record is made while the plan runs */

static enum setup_status rec_configure(void *ctx, const struct setup_object *o,
                                       const struct setup_snapshot *s)
{
    char root[SETUP_NAME] = "Services\\";
    enum setup_status status;
    unsigned i, n;
    if (rec_platform_comes && !strcmp(o->name, "RDCHIDI"))
        recorded_platform = 1;
    if (o->kind == OBJ_START && !rec_slot(OBJ_START, o->name, ""))
        return PORT_CONFLICT;
    if (o->kind == OBJ_SERVICE && s->presence == STATE_ABSENT && rec_running(o->name)) {
        for (i = 0; i < rec_marks; ++i)
            if (!strcmp(rec_marked[i], o->name))
                return PORT_PENDING;
        CHECK(rec_marks < LENGTH(rec_marked));
        strcpy(rec_marked[rec_marks++], o->name);
        return PORT_PENDING;
    }
    status = lower.services.configure(ctx, o, s);
    if (status != PORT_OK || o->kind != OBJ_SERVICE)
        return status;
    strcat(root, o->name);
    n = strlen(root);
    /* Start is one field of the same entry. */
    if (s->presence == STATE_PRESENT)
        rec_dword(OBJ_START, o->name, "", s->bytes[0]);
    else
        rec_set(OBJ_START, o->name, "", 0, NULL, 0);
    if (s->presence == STATE_PRESENT)
        rec_set(OBJ_KEY, root, "", SETUP_SZ, "", 1);
    else
        for (i = 0; i < fake.count; ++i)
            if (!strncmp(fake.slots[i].object.name, root, n) &&
                (!fake.slots[i].object.name[n] || fake.slots[i].object.name[n] == '\\'))
                fake.slots[i].live = fake.slots[i].durable = missing;
    return PORT_OK;
}

/* The subkeys of the platform Setup's record. */
static int rec_claim;                   /* 1: another driver of the host lists the panel, 2: unread */

static const char *rec_claim_id = "USB\\VID_0430&PID_056A";

static enum setup_status rec_ids(void *ctx, const struct setup_object *ids,
                                 int (*test)(const struct setup_system *, const char *),
                                 const struct setup_system *system, int *found)
{
    (void)ctx;
    (void)ids;
    *found = rec_claim == 1 && test(system, rec_claim_id);
    return rec_claim == 2 ? PORT_FAILURE : PORT_OK;
}

static enum setup_status rec_subkey(void *ctx, const struct setup_object *scope, unsigned index,
                                    char *name, unsigned size)
{
    (void)ctx;
    if (rec_claim && !index && !strcmp(scope->name, SETUP_TOUCH_HOST "\\Drivers") && size > 6) {
        strcpy(name, "vendor");
        return PORT_OK;
    }
    if (strcmp(scope->name, SETUP_PROVIDER_KEY) || index || !recorded_platform)
        return PORT_NO_CHANGE;
    if (recorded_platform < 0 || size < 8)
        return PORT_FAILURE;
    strcpy(name, "PLATI2C");
    return PORT_OK;
}

/* setupreal.c gives its ports the adapter's own context. */
static enum setup_status rec_effects(void *ctx, const struct setup_step *step, int inverse,
                                     struct setup_affected *set)
{
    (void)ctx;
    return real_legacy_effects(&real, step, inverse, set);
}

static enum setup_status rec_file_effects(void *ctx, const struct setup_step *step)
{
    (void)ctx;
    (void)step;
    return PORT_OK;
}

/* The drivers answer the PS/2 check, as in portrestart.c, so nobody has to
 * be there. trestartport.c covers the answers themselves. */
static enum setup_status rec_verify(void *ctx, enum setup_verify what, unsigned component,
                                    const struct setup_object *function, int timed, int interactive)
{
    (void)timed;
    return lower.restart.verify(ctx, what, component, function, 0, interactive);
}

static enum setup_status rec_agent(void *ctx, int *running)
{
    (void)ctx;
    *running = 0;
    return PORT_OK;
}

/* RDCPS2 can be asked only while it runs. */
static enum setup_status rec_pad(void *ctx, int *smbus)
{
    (void)ctx;
    *smbus = recorded_pad;
    return fake.boot_rdc ? PORT_OK : PORT_PENDING;
}

static void fill_recorded(struct real_system *r, struct setup_registry_port *registry,
                          struct setup_services_port *services, struct setup_files_port *files,
                          struct setup_shell_port *shell, struct setup_restart_port *restart,
                          struct setup_ports *agent, struct setup_apply_port *stores)
{
    if (registry) {
        *registry = lower.registry;
        registry->read = rec_read;
        registry->enumerate = rec_list;
        registry->describe_keys = rec_keys;
        r->fact_registry_value = rec_keys;
        r->fact_subkey = rec_subkey;
        r->fact_id_list = rec_ids;
    }
    if (services) {
        product_fill_services(r, &scm.services);
        *services = lower.services;
        services->configuration = rec_configuration;
        services->live = rec_live;
        services->configure = rec_configure;
        services->affected = scm.services.affected;
    }
    if (files) {
        *files = lower.files;
        files->read_private = private_read;
        files->write_private = private_write;
        r->source_snapshot = source;
        r->fact_file_effects = rec_file_effects;
        r->fact_exact_routes |= 1U << OBJ_FILE;
    }
    if (shell)
        *shell = lower.shell;
    if (restart) {
        *restart = lower.restart;
        restart->verify = rec_verify;
    }
    if (agent) {
        agent->agent_read = rec_agent;
        agent->agent_state = lower.agent_state;
        agent->pad_smbus = rec_pad;
    }
    if (stores) {
        stores->read = read_store;
        stores->write = write_fixture_store;
        stores->flush = flush_store;
        stores->erase = erase_store;
        stores->barrier = barrier;
        stores->save = save_image;
        stores->image = verify_image;
        stores->new_identity = identity;
        stores->simple_shell = simple_shell_fixture;
    }
}

static void rec_open(const char *package)
{
    memset(&real, 0, sizeof(real));
    memset(&ports, 0, sizeof(ports));
    memset(&apply, 0, sizeof(apply));
    real.family = SETUP_NT34;
    real.os = recorded_os;
    real.os_major = recorded_os == OS_NT40 ? 4 : 3;
    real.arch = ARCH_X86;
    real.shell = recorded_os == OS_NT40 ? SHELL_START_MENU : SHELL_PROGRAM_MANAGER;
    real.fs = FS_FAT;
    strcpy(real.system_root, "C:\\WINNT");
    strcpy(real.install_dir, "C:\\WINNT\\RDCHID");
    strcpy(real.package_dir, package);
    real.request = &request;
    real.fact_access = access;
    recorded = 1;
    CHECK(!real_ports(&real, &ports, &apply));
    recorded = 0;
    ports.context = &fake;
    rec_lower_start = ports.services.configuration;
    ports.services.configuration = rec_start;
    real.fact_effects = rec_effects;
    read_private = lower.files.read_private;
    write_private = lower.files.write_private;
}

static void rec_machine(void)
{
    static const char kbd[] = "System32\\DRIVERS\\kbdclass.sys";
    static const unsigned char image = 17;
    static const char order[] = "Base\0Pointer Port\0Keyboard Port\0Pointer Class\0Keyboard Class\0";
    memset(&fake, 0, sizeof(fake));
    memset(record_sizes, 0, sizeof(record_sizes));
    fake_ports(&fake, &lower);
    fake.boot = fake.control_set = 1;
    fake.key_paths = fake.hive_flush = 1;
    fake.input_ok = fake.stock_input_ok = 1;
    fake.boot_stock = recorded_change != REC_STOCK_DISABLED;
    rec_dword(OBJ_VALUE, "SYSTEM\\Select", "Current", 1);
    rec_dword(OBJ_VALUE, "SYSTEM\\Select", "Default", 1);
    rec_dword(OBJ_VALUE, "SYSTEM\\Select", "Failed", 0);
    rec_dword(OBJ_VALUE, "SYSTEM\\Select", "LastKnownGood", 2);
    rec_set(OBJ_VALUE, "Control\\ServiceGroupOrder", "List", SETUP_MULTI_SZ, order, sizeof(order));
    rec_dword(OBJ_START, "i8042prt", "",
              recorded_change == REC_STOCK_MANUAL ? 3 : fake.boot_stock ? 1 : 4);
    rec_dword(OBJ_START, "Kbdclass", "", 1);
    rec_dword(OBJ_START, "Mouclass", "", 1);
    if (recorded_os == OS_NT40) {
        rec_text("Services\\i8042prt", "ImagePath", 2, "System32\\DRIVERS\\i8042prt.sys");
        rec_text("Services\\Kbdclass", "ImagePath", 2, kbd);
        rec_text("Services\\Mouclass", "ImagePath", 2, "System32\\DRIVERS\\mouclass.sys");
    }
    if (recorded_change != REC_NO_STOCK_FILE)
        rec_set(OBJ_FILE, recorded_os == OS_NT40 ? "System32\\DRIVERS\\i8042prt.sys" :
                "System32\\Drivers\\i8042prt.sys", "", SETUP_BACKUP, &image, 1);
    rec_set(OBJ_FILE, recorded_os == OS_NT40 ? kbd : "System32\\Drivers\\kbdclass.sys", "",
            SETUP_BACKUP, &image, 1);
    rec_set(OBJ_FILE, recorded_os == OS_NT40 ? "System32\\DRIVERS\\mouclass.sys" :
            "System32\\Drivers\\mouclass.sys", "", SETUP_BACKUP, &image, 1);
    rec_set(OBJ_KEY, "Software", "", SETUP_SZ, "", 1);
    rec_set(OBJ_KEY, "Software\\Microsoft\\Windows\\CurrentVersion", "", SETUP_SZ, "", 1);
    rec_set(OBJ_KEY, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", "", SETUP_SZ, "", 1);
    rec_set(OBJ_KEY, REC_KBD_ROW, "", SETUP_SZ, "", 1);
    rec_set(OBJ_KEY, REC_MOU_ROW, "", SETUP_SZ, "", 1);
    rec_dword(OBJ_VALUE, REC_KBD_ROW, "ConnectMultiplePorts", 0);
    if (recorded_os != OS_NT35)
        rec_dword(OBJ_VALUE, REC_MOU_ROW, "ConnectMultiplePorts", 0);
    if (recorded_change == REC_PS2_OFF || recorded_change == REC_PS2_ON) {
        rec_set(OBJ_KEY, "Services\\RDCPS2\\Parameters", "", SETUP_SZ, "", 1);
        rec_dword(OBJ_VALUE, "Services\\RDCPS2\\Parameters", "Ps2", recorded_change == REC_PS2_ON);
    }
    if (recorded_change == REC_KEYBOARD_OFF)
        rec_dword(OBJ_VALUE, "Services\\RDCPS2\\Parameters", "DisableKeyboard", 1);
    if (recorded_change == REC_KEPT_MOUSE_OFF)
        rec_dword(OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2", "DisableMouse", 1);
    rec_start_unread = 0;
    rec_usb = recorded_change == REC_HOSTED || recorded_change == REC_USB_FIRST ||
              recorded_change == REC_USB_GONE;
    if (recorded_change == REC_USB_FIRST || recorded_change == REC_USB_GONE) {
        rec_dword(OBJ_START, "WDMHOST", "", 1);
        rec_dword(OBJ_VALUE, REC_KBD_ROW, "ConnectMultiplePorts", 1);
        rec_dword(OBJ_VALUE, REC_MOU_ROW, "ConnectMultiplePorts", 1);
    }
    rec_maps();
}

static struct setup_result rec_continue(enum setup_operation operation)
{
    struct setup_resume resume;
    struct setup_result result;
    CHECK(lower.restart.request(&fake) == PORT_OK);
    while (rec_marks) {
        struct setup_object gone = rec_object(OBJ_SERVICE, rec_marked[--rec_marks], "");
        CHECK(!rec_running(gone.name) && rec_configure(&fake, &gone, &missing) == PORT_OK);
    }
    rec_maps();
    memset(&resume, 0, sizeof(resume));
    result = setup_inspect(&apply, &work, &resume.displayed);
    RECORD(result.code == EXIT_PENDING, "the restart leaves the transaction open");
    resume.operation = operation;
    resume.mode = SETUP_UNATTENDED;
    resume.accepted = 1;
    return setup_continue(&apply, &work, &resume);
}

static void rec_lifecycle(const char *package, const struct recorded_case *c)
{
    enum setup_ps2_refusal wanted = recorded_os == OS_NT31 ? c->refusal31 : c->refusal;
    struct setup_result result;
    unsigned i;
    int asked = 0;
    recorded_change = c->change;
    recorded_name = c->name;
    rec_machine();
    rec_open(package);
    memset(&request, 0, sizeof(request));
    request.family = SETUP_NT34;
    request.operation = SETUP_INSTALL;
    request.mode = SETUP_UNATTENDED;
    request.selected = CMP_PS2 | CMP_SMB;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    setup_plan(&facts, &request, &plan);
    RECORD(facts.inventory_complete && facts.source_ok, "the facts and the package are read");
    RECORD(facts.ps2_refusal == wanted, "the PS/2 driver is admitted or refused for the right reason");
    RECORD(plan.selected == (wanted == PS2_ADMITTED ? (unsigned)CMP_PS2 : 0U),
           "the plan follows the reading");
    /* Both keyboard ports are read only with the class row set. */
    if (c->change == REC_I2C_KEYBOARD) {
        for (i = 0; i < plan.count &&
             !(plan.steps[i].action == STEP_WRITE && plan.steps[i].object.kind == OBJ_VALUE &&
               !strcmp(plan.steps[i].object.name, REC_KBD_ROW) &&
               !strcmp(plan.steps[i].object.value, "ConnectMultiplePorts") &&
               plan.steps[i].intended.bytes[0] == 1); ++i)
            ;
        RECORD(i < plan.count, "the keyboard class is to read both keyboard ports");
    }
    if (plan.selected != CMP_PS2) {
        RECORD(!plan.count || wanted == PS2_ADMITTED, "a refused PC gets no steps");
        for (i = 0; wanted == PS2_ADMITTED && i < plan.blocked_count; ++i)
            printf("  blocked %u reason %u\n", plan.blocked_targets[i].component,
                   (unsigned)plan.blocked_targets[i].reason);
        if (wanted == PS2_ADMITTED)
            printf("  plan reason %u refusal %u\n", (unsigned)plan.reason, (unsigned)facts.ps2_refusal);
        return;
    }
    for (i = 0; i < plan.count; ++i)
        if (plan.steps[i].action == STEP_RESTART && plan.steps[i].object.kind == OBJ_DEVICE)
            asked = 1;
    RECORD((asked != 0) == (c->change != REC_NO_POINTER), "the check boot asks for the pointer there was");
    RECORD(!(facts.pointer_additional & CMP_HOSTED) == (recorded_os == OS_NT31), "hosted touch gets its class row");
    result = apply_displayed();
    RECORD(result.restart, "the install asks for a restart");
    RECORD(rec_number(OBJ_SERVICE, "RDCPS2", "") == 1 && rec_number(OBJ_START, "i8042prt", "") == 4,
           "RDCPS2 is enabled and i8042prt disabled");
    RECORD(rec_number(OBJ_VALUE, REC_KBD_ROW, "ConnectMultiplePorts") == 1 &&
           rec_number(OBJ_VALUE, REC_MOU_ROW, "ConnectMultiplePorts") == 1,
           "Setup writes the class rows before the driver does");
    if (!result.restart) {
        printf("  code %u reason %u\n", (unsigned)result.code, (unsigned)result.reason);
        return;
    }
    result = rec_continue(SETUP_INSTALL);
    RECORD(!result.restart && fake.boot_rdc && !fake.boot_stock && !record_sizes[STORE_PLAN],
           "the check boot completes the install");
    if (record_sizes[STORE_PLAN])
        printf("  code %u reason %u\n", (unsigned)result.code, (unsigned)result.reason);
    if (c->change == REC_USB_GONE) {
        /* Its removal takes its service and leaves the rows. */
        rec_usb = 0;
        rec_set(OBJ_START, "WDMHOST", "", 0, NULL, 0);
    } else if (c->change >= REC_USB_LATER && c->change <= REC_USB_UNREAD) {
        rec_usb = c->change == REC_USB_LATER;
        rec_dword(OBJ_START, c->change == REC_USB_OLD ? "rdcuusb" : "WDMHOST", "",
                  c->change == REC_USB_OFF ? 4 : 1);
        rec_start_unread = c->change == REC_USB_UNREAD;
        rec_dword(OBJ_VALUE, REC_KBD_ROW, "ConnectMultiplePorts", 1);
        rec_dword(OBJ_VALUE, REC_MOU_ROW, "ConnectMultiplePorts", 1);
    }
    rec_maps();
    request.operation = SETUP_UNINSTALL;
    request.selected = 0;
    request.previous = CMP_PS2;
    rec_open(package);
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    RECORD(facts.recorded_components == (unsigned)CMP_PS2 && facts.stock_ports, "the record keeps the way back");
    RECORD(facts.smbus_asked && !facts.device_found, "a pad without an SMBus side is not offered one");
    /* Another driver needs the class rows. */
    i = c->change == REC_HOSTED || c->change == REC_USB_FIRST || c->change == REC_USB_LATER ||
        c->change == REC_USB_UNPLUGGED || c->change == REC_USB_OLD ||
        c->change == REC_USB_UNREAD || c->change == REC_I2C_KEYBOARD;
    RECORD(facts.keyboard_shared == (int)i && (c->change == REC_I2C_KEYBOARD || facts.pointer_shared == (int)i),
           "the class rows are needed by another driver exactly then");
    setup_plan(&facts, &request, &plan);
    RECORD(plan.removed == CMP_PS2 && plan.count, "the uninstall is planned");
    for (i = 0; i < plan.blocked_count; ++i)
        printf("  blocked %u reason %u kind %u %s %s\n", plan.blocked_targets[i].component,
               (unsigned)plan.blocked_targets[i].reason, (unsigned)plan.blocked_targets[i].object.kind,
               plan.blocked_targets[i].object.name, plan.blocked_targets[i].object.value);
    if (plan.removed != CMP_PS2)
        return;
    result = apply_displayed();
    RECORD(result.restart && rec_number(OBJ_SERVICE, "RDCPS2", "") == 4 &&
           rec_number(OBJ_START, "i8042prt", "") == 1, "the uninstall gives the ports back and restarts");
    if (!result.restart) {
        printf("  code %u reason %u\n", (unsigned)result.code, (unsigned)result.reason);
        return;
    }
    result = rec_continue(SETUP_UNINSTALL);
    RECORD(!result.restart && fake.boot_stock && !fake.boot_rdc && !record_sizes[STORE_PLAN],
           "the second check boot completes the uninstall");
    if (record_sizes[STORE_PLAN])
        printf("  code %u reason %u\n", (unsigned)result.code, (unsigned)result.reason);
    RECORD(rec_number(OBJ_SERVICE, "RDCPS2", "") == 99 &&
           rec_number(OBJ_FILE, "System32\\Drivers\\RDCPS2.SYS", "") == 99, "driver and service are gone");
    RECORD(c->change != REC_PS2_ON || rec_number(OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCPS2", "Ps2") == 1,
           "a setting from before the install is kept");
    /* The rows stay at 1 while USB needs them, and go back to what USB had set
     * even when it left first. */
    i = c->change == REC_HOSTED || (c->change >= REC_USB_FIRST && c->change != REC_USB_OFF);
    rec_start_unread = 0;
    RECORD(rec_number(OBJ_VALUE, REC_KBD_ROW, "ConnectMultiplePorts") == i &&
           rec_number(OBJ_VALUE, REC_MOU_ROW, "ConnectMultiplePorts") ==
           (i && c->change != REC_I2C_KEYBOARD ? 1U : recorded_os == OS_NT35 ? 99U : 0U),
           "the class rows return unless another driver's port needs them");
}

/* RDCPS2 starts but does not serve the ports it took: Setup gives them back,
 * and the run after the restart says that nothing is left to do. */
static void rec_undone(const char *package)
{
    struct setup_result result;
    recorded_change = REC_PLAIN;
    recorded_name = "driver that does not serve";
    rec_machine();
    rec_open(package);
    memset(&request, 0, sizeof(request));
    request.family = SETUP_NT34;
    request.operation = SETUP_INSTALL;
    request.mode = SETUP_UNATTENDED;
    request.selected = CMP_PS2;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    setup_plan(&facts, &request, &plan);
    result = apply_displayed();
    RECORD(result.restart && !result.undone, "the install asks for a restart");
    fake.input_ok = 0;
    result = rec_continue(SETUP_INSTALL);
    RECORD(result.restart && !result.undone && record_sizes[STORE_PLAN] &&
           rec_number(OBJ_START, "i8042prt", "") == 1 && rec_number(OBJ_SERVICE, "RDCPS2", "") != 1,
           "i8042prt gets the ports back and a restart is asked for");
    result = rec_continue(SETUP_INSTALL);
    RECORD(result.code == EXIT_FAILED && result.undone && !result.restart &&
           !record_sizes[STORE_PLAN] && fake.boot_stock && !fake.boot_rdc,
           "the undone install closes its journal and says so");
    RECORD(rec_number(OBJ_SERVICE, "RDCPS2", "") == 99 &&
           rec_number(OBJ_FILE, "System32\\Drivers\\RDCPS2.SYS", "") == 99, "no driver or service stays");
    fake.input_ok = 1;
}

/* A touch pad with an SMBus side: the first install cannot know, the run after
 * it offers the driver, and one uninstall takes both away. */
static void rec_smbus(const char *package)
{
    struct setup_result result;
    recorded_change = REC_PLAIN;
    recorded_name = "SMBus touch pad";
    recorded_pad = 1;
    rec_machine();
    rec_open(package);
    memset(&request, 0, sizeof(request));
    request.family = SETUP_NT34;
    request.operation = SETUP_INSTALL;
    request.mode = SETUP_UNATTENDED;
    request.selected = CMP_PS2;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    RECORD(facts.device_missing == (CMP_SMB | CMP_HIDI) && !facts.device_found && !facts.smbus_asked,
           "the first install leaves SMBus and I2C out");
    setup_plan(&facts, &request, &plan);
    RECORD(!plan.blocked_count, "a computer without I2C holds nothing back");
    result = apply_displayed();
    RECORD(result.code == EXIT_RESTART, "the first install only asks for a restart");
    result = rec_continue(SETUP_INSTALL);
    RECORD(result.code == EXIT_DONE, "the first install is complete after it");
    rec_open(package);
    request.previous = CMP_PS2;
    request.selected = CMP_PS2 | CMP_SMB;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    RECORD(facts.smbus_asked && facts.device_found == CMP_SMB,
           "the running PS/2 driver tells of the pad's SMBus side");
    setup_plan(&facts, &request, &plan);
    RECORD(plan.selected == (CMP_PS2 | CMP_SMB) && !plan.blocked_count, "the SMBus driver is planned");
    result = apply_displayed();
    if (!result.restart) {
        printf("  code %u reason %u\n", (unsigned)result.code, (unsigned)result.reason);
        for (result.unresolved = 0; result.unresolved < plan.blocked_count; ++result.unresolved)
            printf("  blocked %u reason %u %s %s\n", plan.blocked_targets[result.unresolved].component,
                   (unsigned)plan.blocked_targets[result.unresolved].reason,
                   plan.blocked_targets[result.unresolved].object.name,
                   plan.blocked_targets[result.unresolved].object.value);
    }
    RECORD(result.code == EXIT_RESTART && rec_number(OBJ_SERVICE, "RDCSMB", "") == 1 &&
           rec_number(OBJ_SERVICE, "RDCPS2", "") == 1, "RDCSMB is enabled beside RDCPS2");
    result = rec_continue(SETUP_INSTALL);
    RECORD(result.code == EXIT_DONE && fake.boot_rdc_smb && fake.boot_rdc,
           "the SMBus driver is verified");
    request.operation = SETUP_UNINSTALL;
    request.selected = 0;
    request.previous = CMP_PS2 | CMP_SMB;
    rec_open(package);
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    setup_plan(&facts, &request, &plan);
    RECORD(plan.removed == (CMP_PS2 | CMP_SMB), "one uninstall plans both");
    result = apply_displayed();
    RECORD(result.restart && rec_number(OBJ_SERVICE, "RDCSMB", "") == 4 &&
           rec_number(OBJ_SERVICE, "RDCPS2", "") == 4 && rec_number(OBJ_START, "i8042prt", "") == 1,
           "both drivers stand down for i8042prt");
    result = rec_continue(SETUP_UNINSTALL);
    RECORD(!result.restart && !record_sizes[STORE_PLAN] && fake.boot_stock &&
           rec_number(OBJ_SERVICE, "RDCSMB", "") == 99 && rec_number(OBJ_SERVICE, "RDCPS2", "") == 99 &&
           rec_number(OBJ_FILE, "System32\\Drivers\\RDCSMB.SYS", "") == 99,
           "both drivers are gone");
    request.previous = 0;
    recorded_pad = 0;
}

/* A PC whose platform bus driver runs: the first install takes the PS/2 and
 * the I2C driver together, and one uninstall gives both back. */
static void rec_i2c(const char *package)
{
    static const char bus[] = "\1\1\1plati2c\0Base\0System32\\Drivers\\plati2c.sys\0\0";
    static const unsigned char image = 17;
    struct setup_result result;
    unsigned i;
    recorded_change = REC_PLAIN;
    recorded_name = "PC with an I2C bus driver";
    recorded_bus = 1;
    rec_machine();
    rec_set(OBJ_SERVICE, "plati2c", "", SETUP_SERVICE_DATA, bus, sizeof(bus));
    rec_dword(OBJ_START, "plati2c", "", 1);
    rec_set(OBJ_FILE, "System32\\Drivers\\plati2c.sys", "", SETUP_BACKUP, &image, 1);
    rec_open(package);
    memset(&request, 0, sizeof(request));
    request.family = SETUP_NT34;
    request.operation = SETUP_INSTALL;
    request.mode = SETUP_UNATTENDED;
    request.selected = CMP_PS2 | CMP_HIDI;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    RECORD(!(facts.device_missing & CMP_HIDI), "the running bus driver offers I2C");
    setup_plan(&facts, &request, &plan);
    RECORD(plan.selected == (CMP_PS2 | CMP_HIDI) && !plan.blocked_count, "both drivers are planned");
    for (i = 0; i < plan.blocked_count; ++i)
        printf("  blocked %u reason %u %s %s\n", plan.blocked_targets[i].component,
               (unsigned)plan.blocked_targets[i].reason, plan.blocked_targets[i].object.name,
               plan.blocked_targets[i].object.value);
    result = apply_displayed();
    RECORD(result.code == EXIT_RESTART, "the install only asks for a restart");
    for (i = 0; result.code != EXIT_RESTART && i < result.target_count; ++i)
        if (result.targets[i].reason != REASON_NONE)
            printf("  code %u step %u status %u reason %u %s %s\n", (unsigned)result.code,
                   result.targets[i].step_id, (unsigned)result.targets[i].status,
                   (unsigned)result.targets[i].reason,
                   plan.steps[result.targets[i].step_id - 1].object.name,
                   plan.steps[result.targets[i].step_id - 1].object.value);
    result = rec_continue(SETUP_INSTALL);
    RECORD(result.code == EXIT_DONE && fake.boot_rdc_i2c && fake.boot_rdc, "both drivers are verified");
    if (result.code != EXIT_DONE)
        printf("  code %u reason %u\n", (unsigned)result.code, (unsigned)result.reason);
    request.operation = SETUP_UNINSTALL;
    request.selected = 0;
    request.previous = CMP_PS2 | CMP_HIDI;
    recorded_bus = 0; /* The platform's own Setup has taken the bus driver away. */
    recorded_platform = 1;
    rec_set(OBJ_SERVICE, "plati2c", "", 0, NULL, 0);
    rec_set(OBJ_START, "plati2c", "", 0, NULL, 0);
    rec_open(package);
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    setup_plan(&facts, &request, &plan);
    RECORD(plan.removed == (CMP_PS2 | CMP_HIDI), "one uninstall plans both");
    for (i = 0; i < plan.blocked_count; ++i)
        printf("  blocked %u reason %u %s %s\n", plan.blocked_targets[i].component,
               (unsigned)plan.blocked_targets[i].reason, plan.blocked_targets[i].object.name,
               plan.blocked_targets[i].object.value);
    result = apply_displayed();
    for (i = 0; result.restart && i < 4; ++i)
        result = rec_continue(SETUP_UNINSTALL);
    RECORD(!record_sizes[STORE_PLAN] && fake.boot_stock && !fake.boot_rdc && !fake.boot_rdc_i2c &&
           rec_number(OBJ_SERVICE, "RDCPS2", "") == 99 &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 99 &&
           rec_number(OBJ_FILE, "System32\\Drivers\\RDCHIDI.SYS", "") == 99, "both drivers are gone");
    if (record_sizes[STORE_PLAN])
        printf("  code %u reason %u\n", (unsigned)result.code, (unsigned)result.reason);
    request.previous = 0;
    recorded_bus = recorded_platform = 0;
}

static unsigned rec_step(enum setup_kind kind, const char *name, unsigned from)
{
    unsigned i;
    for (i = from; i < plan.count; ++i)
        if (plan.steps[i].action == STEP_WRITE && plan.steps[i].object.kind == kind &&
            !strcmp(plan.steps[i].object.name, name))
            return i;
    return plan.count;
}

static void rec_bus_plan(const char *package, enum setup_operation operation, unsigned selected,
                         unsigned previous)
{
    rec_open(package);
    memset(&request, 0, sizeof(request));
    request.family = SETUP_NT34;
    request.operation = operation;
    request.mode = SETUP_UNATTENDED;
    request.selected = selected;
    request.previous = previous;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    setup_plan(&facts, &request, &plan);
}

static int rec_bus_blocked(enum setup_reason reason)
{
    unsigned i;
    for (i = 0; i < plan.blocked_count; ++i)
        if (plan.blocked_targets[i].component == CMP_HIDI && plan.blocked_targets[i].reason == reason)
            return !(plan.selected & CMP_HIDI) &&
                   rec_step(OBJ_SERVICE, SETUP_BUS_NAME, 0) == plan.count &&
                   rec_step(OBJ_FILE, SETUP_BUS_IMAGE, 0) == plan.count;
    return 0;
}

static struct setup_result rec_bus_install(const char *package)
{
    struct setup_result result;
    rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | CMP_HIDI, 0);
    result = apply_displayed();
    recorded_bus = 1;
    return result.restart ? rec_continue(SETUP_INSTALL) : result;
}

static struct setup_result rec_bus_remove(const char *package)
{
    struct setup_result result;
    rec_bus_plan(package, SETUP_UNINSTALL, 0, CMP_PS2 | CMP_HIDI);
    result = apply_displayed();
    recorded_bus = rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1;
    return result.restart ? rec_continue(SETUP_UNINSTALL) : result;
}

static void rec_targets(const struct setup_result *result)
{
    unsigned i;
    printf("  code %u reason %u\n", (unsigned)result->code, (unsigned)result->reason);
    for (i = 0; i < result->target_count; ++i)
        if (result->targets[i].reason != REASON_NONE && result->targets[i].step_id)
            printf("  step %u status %u reason %u %s\n", result->targets[i].step_id,
                   (unsigned)result->targets[i].status, (unsigned)result->targets[i].reason,
                   plan.steps[result->targets[i].step_id - 1].object.name);
}

/* Record 0019 section 4: Setup brings the I2C bus driver itself. */
static void rec_bus(const char *package, const char *newer)
{
    static const char other[] = "\1\1\1plati2c\0Base\0System32\\Drivers\\other.sys\0\0";
    static const unsigned char image = 17;
    struct setup_result result;
    struct setup_snapshot kit;
    unsigned file, off, on, rdc;
    recorded_change = REC_PLAIN;
    recorded_name = "PC without an I2C bus driver";
    recorded_bus = recorded_platform = 0;
    rec_machine();
    rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | CMP_HIDI, 0);
    RECORD(facts.device_missing & CMP_HIDI, "I2C is not offered by itself");
    RECORD(plan.selected == (CMP_PS2 | CMP_HIDI) && !plan.blocked_count, "the bus driver is planned with I2C");
    file = rec_step(OBJ_FILE, SETUP_BUS_IMAGE, 0);
    off = rec_step(OBJ_SERVICE, SETUP_BUS_NAME, 0);
    on = rec_step(OBJ_SERVICE, SETUP_BUS_NAME, off + 1);
    rdc = rec_step(OBJ_SERVICE, "RDCHIDI", rec_step(OBJ_SERVICE, "RDCHIDI", 0) + 1);
    RECORD(file < off && off < on && on < rdc && rdc < plan.count &&
           plan.steps[off].intended.bytes[0] == 4 && plan.steps[on].intended.bytes[0] == 1,
           "file, service off, bus driver on, I2C driver on");
    result = apply_displayed();
    RECORD(result.code == EXIT_RESTART && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1 &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 1, "one run registers both for one restart");
    if (result.code != EXIT_RESTART) {
        rec_targets(&result);
        return;
    }
    recorded_bus = 1;
    result = rec_continue(SETUP_INSTALL);
    RECORD(result.code == EXIT_DONE && fake.boot_rdc_i2c, "both drivers run after it");
    RECORD(rec_number(OBJ_VALUE, "Services\\RDCHIDI\\Parameters", "DisableKeyboard") == 0,
           "the I2C keyboard port stays beside the PS/2 keyboard");
    kit = rec_slot(OBJ_FILE, SETUP_BUS_IMAGE, "")->live;

    rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | CMP_HIDI, CMP_PS2 | CMP_HIDI);
    RECORD(!plan.blocked_count && rec_step(OBJ_SERVICE, SETUP_BUS_NAME, 0) == plan.count &&
           rec_step(OBJ_FILE, SETUP_BUS_IMAGE, 0) == plan.count, "a second run leaves the bus driver alone");
    /* The bus driver Setup put there stays as it is, and I2C goes on. */
    rec_bus_plan(newer, SETUP_UPGRADE, CMP_PS2 | CMP_HIDI, CMP_PS2 | CMP_HIDI);
    RECORD(!plan.blocked_count && (plan.selected & CMP_HIDI) && !(plan.removed & CMP_HIDI) &&
           rec_step(OBJ_SERVICE, SETUP_BUS_NAME, 0) == plan.count &&
           rec_step(OBJ_FILE, SETUP_BUS_IMAGE, 0) == plan.count,
           "a running bus driver is not replaced by an upgrade");
    /* One that someone else put there since holds I2C. */
    rec_slot(OBJ_FILE, SETUP_BUS_IMAGE, "")->live.bytes[0] ^= 1;
    rec_bus_plan(newer, SETUP_UPGRADE, CMP_PS2 | CMP_HIDI, CMP_PS2 | CMP_HIDI);
    RECORD(rec_step(OBJ_FILE, SETUP_BUS_IMAGE, 0) == plan.count &&
           rec_step(OBJ_SERVICE, SETUP_BUS_NAME, 0) == plan.count && !(plan.removed & CMP_HIDI),
           "another one's bus driver is not replaced by an upgrade");
    rec_slot(OBJ_FILE, SETUP_BUS_IMAGE, "")->live = kit;

    rec_bus_plan(package, SETUP_UNINSTALL, 0, CMP_PS2 | CMP_HIDI);
    rdc = rec_step(OBJ_SERVICE, "RDCHIDI", 0);
    off = rec_step(OBJ_SERVICE, SETUP_BUS_NAME, 0);
    RECORD(rdc < off && off < plan.count &&
           rec_step(OBJ_SERVICE, "RDCHIDI", rdc + 1) < rec_step(OBJ_SERVICE, SETUP_BUS_NAME, off + 1) &&
           rec_step(OBJ_SERVICE, SETUP_BUS_NAME, off + 1) < rec_step(OBJ_FILE, SETUP_BUS_IMAGE, 0) &&
           rec_step(OBJ_FILE, SETUP_BUS_IMAGE, 0) < plan.count,
           "the removal takes the bus driver after the I2C driver");
    result = apply_displayed();
    RECORD(result.restart && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 4 &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 4, "the uninstall switches both off for one restart");
    recorded_bus = 0;
    result = rec_continue(SETUP_UNINSTALL);
    RECORD(!record_sizes[STORE_PLAN] && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 99 &&
           rec_number(OBJ_FILE, SETUP_BUS_IMAGE, "") == 99 &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 99, "bus driver and I2C driver are gone");

    recorded_name = "PC whose first start with the drivers fails";
    rec_machine();
    rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | CMP_HIDI, 0);
    result = apply_displayed();
    recorded_bus = 1;
    fake.input_ok = 0;
    result = rec_continue(SETUP_INSTALL);
    recorded_bus = 0;
    RECORD(result.restart && record_sizes[STORE_PLAN] && rec_number(OBJ_START, "i8042prt", "") == 1 &&
           rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") != 1 && rec_number(OBJ_SERVICE, "RDCHIDI", "") != 1,
           "bus driver and I2C driver are switched off again");
    result = rec_continue(SETUP_INSTALL);
    RECORD(result.undone && !record_sizes[STORE_PLAN] &&
           rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 99 && rec_number(OBJ_FILE, SETUP_BUS_IMAGE, "") == 99 &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 99, "the undone install leaves neither");
    fake.input_ok = 1;

    recorded_name = "PC with the kit's bus file";
    rec_machine();
    rec_set(OBJ_FILE, SETUP_BUS_IMAGE, "", kit.type, kit.bytes, kit.length);
    result = rec_bus_install(package);
    RECORD(result.code == EXIT_DONE && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1,
           "the same file is used");
    result = rec_bus_remove(package);
    RECORD(!record_sizes[STORE_PLAN] && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 99 &&
           rec_number(OBJ_FILE, SETUP_BUS_IMAGE, "") == kit.bytes[0], "a file from before the install stays");

    recorded_name = "PC with another bus file";
    recorded_bus = 0;
    rec_machine();
    rec_set(OBJ_FILE, SETUP_BUS_IMAGE, "", SETUP_BACKUP, &image, 1);
    rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | CMP_HIDI, 0);
    RECORD(rec_bus_blocked(REASON_OWNER) && plan.selected == CMP_PS2, "another file is not replaced");

    recorded_name = "PC with a stopped bus driver";
    rec_machine();
    rec_set(OBJ_SERVICE, SETUP_BUS_NAME, "", SETUP_SERVICE_DATA, other, sizeof(other));
    rec_dword(OBJ_START, SETUP_BUS_NAME, "", 1);
    rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | CMP_HIDI, 0);
    RECORD(rec_bus_blocked(REASON_PLATFORM_BUS), "another registration is not replaced");

    recorded_name = "PC with the platform Setup's record";
    for (recorded_platform = -1; recorded_platform <= 1; recorded_platform += 2) {
        rec_machine();
        rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | CMP_HIDI, 0);
        RECORD(rec_bus_blocked(REASON_PLATFORM_BUS), "Setup writes no bus driver there");
    }
    recorded_platform = 0;
    rec_machine();
    result = rec_bus_install(package);
    RECORD(result.code == EXIT_DONE, "the install before the platform Setup");
    recorded_platform = 1;
    result = rec_bus_remove(package);
    RECORD(!record_sizes[STORE_PLAN] && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1 &&
           rec_number(OBJ_FILE, SETUP_BUS_IMAGE, "") == kit.bytes[0] &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 99, "the platform Setup keeps its bus driver");

    recorded_name = "PC with a platform record made during the removal";
    recorded_platform = recorded_bus = 0;
    rec_machine();
    result = rec_bus_install(package);
    RECORD(result.code == EXIT_DONE, "the install before the removal");
    rec_bus_plan(package, SETUP_UNINSTALL, 0, CMP_PS2 | CMP_HIDI);
    rec_platform_comes = 1;
    result = apply_displayed();
    rec_platform_comes = 0;
    RECORD(rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1, "the bus driver stays on");
    if (result.restart)
        result = rec_continue(SETUP_UNINSTALL);
    RECORD(!record_sizes[STORE_PLAN] && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1,
           "the removal is undone");
    result = rec_bus_remove(package);
    RECORD(!record_sizes[STORE_PLAN] && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1 &&
           rec_number(OBJ_FILE, SETUP_BUS_IMAGE, "") == kit.bytes[0] &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 99, "the next removal keeps the bus driver");

    recorded_name = "PC with a platform input driver added by hand";
    recorded_platform = recorded_bus = 0;
    rec_machine();
    result = rec_bus_install(package);
    RECORD(result.code == EXIT_DONE, "the install before it");
    rec_dword(OBJ_START, "plathidi", "", 1);
    rec_bus_plan(package, SETUP_UNINSTALL, 0, CMP_PS2 | CMP_HIDI);
    result = apply_displayed();
    RECORD(result.restart && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1 &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 4, "the removal leaves the bus driver on for it");
    /* The I2C device is not free while that driver runs, so the removal is
     * being undone, and ends once the driver is gone. */
    for (file = 0; file < 4 && record_sizes[STORE_PLAN]; ++file) {
        result = rec_continue(SETUP_UNINSTALL);
        CHECK(rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1);
        if (file == 1)
            rec_set(OBJ_START, "plathidi", "", 0, NULL, 0);
    }
    RECORD(!record_sizes[STORE_PLAN] && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1 &&
           rec_number(OBJ_FILE, SETUP_BUS_IMAGE, "") == kit.bytes[0], "the bus driver is there afterwards");

    recorded_name = "package without the touch drivers";
    recorded_platform = recorded_bus = 0;
    rec_machine();
    for (file = CMP_SERIAL; file <= CMP_HOSTED; file <<= 1) {
        rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | file, 0);
        RECORD(facts.source_ok && plan.selected == CMP_PS2 && plan.blocked == file,
               "the other drivers go in");
    }

    /* NT 3.1 gets the I2C keyboard port only beside a PS/2 keyboard port that
     * was read: none without port maps, none with the map unreadable. */
    for (file = 0; recorded_os == OS_NT31 && file < 2; ++file) {
        unsigned i;
        recorded_change = file ? REC_KEYBOARD_UNREAD : REC_NO_MAPS;
        recorded_name = file ? "NT 3.1 PC with an unread keyboard map" : "NT 3.1 PC without port maps";
        recorded_platform = recorded_bus = 0;
        rec_machine();
        rec_bus_plan(package, SETUP_INSTALL, CMP_HIDI, 0);
        for (i = 0; i < plan.count &&
             !(plan.steps[i].action == STEP_WRITE && plan.steps[i].object.kind == OBJ_VALUE &&
               !strcmp(plan.steps[i].object.value, "DisableKeyboard") &&
               strstr(plan.steps[i].object.name, "RDCHIDI") &&
               plan.steps[i].intended.bytes[0] == 1); ++i)
            ;
        RECORD(plan.selected == CMP_HIDI && i < plan.count, "the I2C keyboard port is switched off");
    }
    recorded_change = REC_PLAIN;

    /* The I2C driver alone, beside the stock PS/2 keyboard: nothing else in
     * the plan sets the class row. */
    if (recorded_os == OS_NT31) {
        unsigned i, row = 0, port = 0;
        recorded_name = "NT 3.1 PC taking I2C alone";
        recorded_platform = recorded_bus = 0;
        rec_machine();
        rec_bus_plan(package, SETUP_INSTALL, CMP_HIDI, 0);
        for (i = 0; i < plan.count; ++i) {
            const struct setup_step *step = &plan.steps[i];
            if (step->action != STEP_WRITE || step->object.kind != OBJ_VALUE ||
                step->intended.type != SETUP_DWORD)
                continue;
            if (!strcmp(step->object.name, REC_KBD_ROW) &&
                !strcmp(step->object.value, "ConnectMultiplePorts"))
                row = step->intended.bytes[0] == 1;
            if (!strcmp(step->object.value, "DisableKeyboard") &&
                strstr(step->object.name, "RDCHIDI"))
                port = step->intended.bytes[0] == 0;
        }
        RECORD(plan.selected == CMP_HIDI && row && port,
               "the I2C keyboard port is on and the class reads both");
    }

    recorded_name = "PC with a bus driver changed since the install";
    recorded_platform = recorded_bus = 0;
    rec_machine();
    result = rec_bus_install(package);
    RECORD(result.code == EXIT_DONE, "the install before the change");
    rec_set(OBJ_FILE, SETUP_BUS_IMAGE, "", SETUP_BACKUP, &image, 1);
    rec_bus_plan(package, SETUP_INSTALL, CMP_PS2 | CMP_HIDI, CMP_PS2 | CMP_HIDI);
    RECORD(!plan.blocked_count && plan.selected == (CMP_PS2 | CMP_HIDI) &&
           rec_step(OBJ_FILE, SETUP_BUS_IMAGE, 0) == plan.count, "a running changed one is used and kept");
    result = rec_bus_remove(package);
    RECORD(!record_sizes[STORE_PLAN] && rec_number(OBJ_SERVICE, SETUP_BUS_NAME, "") == 1 &&
           rec_number(OBJ_FILE, SETUP_BUS_IMAGE, "") == image &&
           rec_number(OBJ_SERVICE, "RDCHIDI", "") == 99, "the removal leaves the changed one");
    request.previous = 0;
    recorded_bus = 0;
}

/* The same with a second driver that runs: SCM holds the deletion of its
 * service until a restart, and the ports go back before that. */
static void rec_undone_beside(const char *package)
{
    static const char bus[] = "\1\1\1plati2c\0Base\0System32\\Drivers\\plati2c.sys\0\0";
    static const unsigned char image = 17;
    struct setup_result result;
    recorded_change = REC_PLAIN;
    recorded_name = "I2C driver beside one that does not serve";
    rec_machine();
    recorded_bus = 1;
    rec_set(OBJ_SERVICE, "plati2c", "", SETUP_SERVICE_DATA, bus, sizeof(bus));
    rec_dword(OBJ_START, "plati2c", "", 1);
    rec_set(OBJ_FILE, "System32\\Drivers\\plati2c.sys", "", SETUP_BACKUP, &image, 1);
    rec_open(package);
    memset(&request, 0, sizeof(request));
    request.family = SETUP_NT34;
    request.operation = SETUP_INSTALL;
    request.mode = SETUP_UNATTENDED;
    request.selected = CMP_PS2 | CMP_HIDI;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    setup_plan(&facts, &request, &plan);
    RECORD(plan.selected == (CMP_PS2 | CMP_HIDI), "both drivers are planned");
    if (plan.selected == (CMP_PS2 | CMP_HIDI)) {
        result = apply_displayed();
        RECORD(result.restart, "the install asks for a restart");
        fake.input_ok = 0;
        result = rec_continue(SETUP_INSTALL);
        RECORD(result.restart && rec_number(OBJ_START, "i8042prt", "") == 1 &&
               rec_number(OBJ_SERVICE, "RDCPS2", "") == 4 && rec_number(OBJ_SERVICE, "RDCHIDI", "") == 4,
               "the ports go back and a restart is asked for first");
        result = rec_continue(SETUP_INSTALL);
        RECORD(result.undone && !result.restart && !record_sizes[STORE_PLAN] && fake.boot_stock &&
               rec_number(OBJ_SERVICE, "RDCPS2", "") == 99 && rec_number(OBJ_SERVICE, "RDCHIDI", "") == 99,
               "both drivers are gone after it");
    }
    fake.input_ok = 1;
    recorded_bus = 0;
}

/* Each owner write at its own moment, with the other owner in each state. */
static void rec_guards(const char *package)
{
    static const unsigned char image = 17;
    static const struct {
        unsigned component;
        enum setup_kind kind;
        const char *name, *value;
        int allowed;
    } touch[] = {
        { CMP_SERIAL, OBJ_SERVICE, "RDCTSER", "", 1 },
        { CMP_HOSTED, OBJ_VALUE, SETUP_TOUCH_KEY, "Start", 1 },
        { CMP_HOSTED, OBJ_VALUE, SETUP_TOUCH_KEY, "ImagePath", 1 },
        { CMP_HOSTED, OBJ_VALUE, SETUP_TOUCH_CLASS_KEY, "Class", 1 },
        { CMP_HOSTED, OBJ_VALUE, SETUP_TOUCH_HOST, "Start", 0 },
        { CMP_HOSTED, OBJ_VALUE, SETUP_TOUCH_KEY, "HardwareIds", 0 },
        { CMP_PAD, OBJ_VALUE, SETUP_PAD_KEY, "Start", 1 },
        { CMP_PAD, OBJ_VALUE, SETUP_PAD_KEY, "ImagePath", 1 },
        { CMP_PAD, OBJ_VALUE, SETUP_PAD_KEY, "Library", 0 },
        { CMP_PAD, OBJ_VALUE, SETUP_TOUCH_KEY, "Start", 0 },
        { CMP_SERIAL, OBJ_SERVICE, "Sermouse", "", 0 }
    };
    struct setup_step step;
    unsigned i;
    recorded_change = REC_PLAIN;
    recorded_name = "guard";
    recorded_os = OS_NT40;
    rec_machine();
    rec_open(package);
    request.selected = CMP_PS2;
    request.operation = SETUP_INSTALL;
    CHECK(real_gather_facts(&real, &ports, &facts) == PORT_OK);
    setup_plan(&facts, &request, &plan);
    CHECK(apply.lock(apply.context) == PORT_OK);
    CHECK(gather_locked(&real, &ports, &request, &facts) == PORT_OK);
    for (i = 0; i < plan.count; ++i)
        if (plan.steps[i].ownership && plan.steps[i].object.kind == OBJ_START) {
            step = plan.steps[i];
            CHECK_AS(apply.guard(apply.context, &step, 0) == PORT_CONFLICT,
                     "recorded guard: i8042prt stays while RDCPS2 cannot start");
            CHECK_AS(apply.guard(apply.context, &step, 1) == PORT_OK,
                     "recorded guard: i8042prt can always come back");
        } else if (plan.steps[i].ownership) {
            step = plan.steps[i];
            CHECK_AS(apply.guard(apply.context, &step, 0) == PORT_OK,
                     "recorded guard: RDCPS2 is enabled beside i8042prt");
            CHECK(ports.services.configure(ports.context, &step.object, &step.intended) == PORT_OK);
            rec_dword(OBJ_START, "i8042prt", "", 4);
            CHECK_AS(apply.guard(apply.context, &step, 0) == PORT_CONFLICT &&
                     apply.guard(apply.context, &step, 1) == PORT_CONFLICT,
                     "recorded guard: RDCPS2 changes only while i8042prt is enabled");
            rec_dword(OBJ_START, "i8042prt", "", 1);
        }
    rec_set(OBJ_KEY, SETUP_TOUCH_KEY, "", SETUP_SZ, "", 1);
    rec_set(OBJ_KEY, SETUP_TOUCH_CLASS_KEY, "", SETUP_SZ, "", 1);
    rec_set(OBJ_KEY, SETUP_PAD_KEY, "", SETUP_SZ, "", 1);
    rec_set(OBJ_KEY, SETUP_TOUCH_HOST, "", SETUP_SZ, "", 1);
    for (i = 0; i < LENGTH(touch); ++i) {
        memset(&step, 0, sizeof(step));
        step.action = STEP_WRITE;
        step.ownership = 1;
        step.component = touch[i].component;
        step.object = rec_object(touch[i].kind, touch[i].name, touch[i].value);
        CHECK_AS((apply.guard(apply.context, &step, 0) == PORT_OK) == touch[i].allowed &&
                 (apply.guard(apply.context, &step, 1) == PORT_OK) == touch[i].allowed,
                 "recorded guard: the touch drivers can be switched on and off");
    }
    /* Another entry that came to list the panel, a game pad or the touch pad
     * found here since the plan. */
    rec_set(OBJ_KEY, SETUP_TPAD_KEY, "", SETUP_SZ, "", 1);
    rec_set(OBJ_VALUE, SETUP_TPAD_KEY, "HardwareIds", SETUP_MULTI_SZ, "USB\\VID_1234&PID_ABCD\0", 23);
    for (i = 0; i < 18; ++i) {
        rec_claim = 1 + i % 2;
        rec_claim_id = i < 6 ? "USB\\VID_0430&PID_056A" : i < 12 ? "USB\\VID_045E&PID_0289" :
                       "USB\\VID_1234&PID_ABCD";
        memset(&step, 0, sizeof(step));
        step.action = STEP_WRITE;
        step.ownership = 1;
        step.component = i < 6 ? CMP_HOSTED : i < 12 ? CMP_PAD : CMP_TOUCHPAD;
        step.object = rec_object(OBJ_VALUE, i < 6 ? SETUP_TOUCH_KEY : i < 12 ? SETUP_PAD_KEY : SETUP_TPAD_KEY,
                                 i % 6 < 2 ? "ImagePath" : "Start");
        step.intended.presence = STATE_PRESENT;
        step.intended.type = SETUP_DWORD;
        step.intended.length = 4;
        step.intended.bytes[0] = i % 6 < 4 ? 3 : 4;
        CHECK_AS(apply.guard(apply.context, &step, 0) ==
                 (i % 6 > 3 ? PORT_OK : rec_claim == 1 ? PORT_CONFLICT : PORT_PENDING) &&
                 apply.guard(apply.context, &step, 1) == PORT_OK,
                 "recorded guard: a late claim keeps the hosted entry off");
    }
    rec_claim = 0;
    memset(&step, 0, sizeof(step));
    for (i = 0; i < plan.count; ++i)
        if (plan.steps[i].ownership)
            step = plan.steps[i];
    rec_set(OBJ_FILE, "System32\\Drivers\\RDCPS2.SYS", "", SETUP_BACKUP, &image, 1);
    CHECK_AS(apply.guard(apply.context, &step, 0) == PORT_OK,
             "recorded guard: i8042prt is disabled behind an enabled RDCPS2");
    apply.unlock(apply.context);
}

static void rec_port_owners(void)
{
    struct real_input_ports found;
    recorded_change = REC_PLAIN;
    recorded_name = "port owners";
    recorded_os = OS_NT40;
    rec_machine();
    rec_text(REC_POINTERS, "\\Device\\PointerPort1", SETUP_SZ, REC_SERVICE "RDCTSER");
    real_input_ports(&fake, lower.registry.enumerate, 1, &found);
    CHECK_AS(found.read && found.serial == 1 && !real_ports_shared(&found, CMP_PS2 | CMP_SERIAL),
             "recorded port owners: Setup's own serial port");
    CHECK_AS(real_ports_shared(&found, CMP_PS2), "recorded port owners: a serial port registered by hand");
    rec_text(REC_POINTERS, "\\Device\\PointerPort1", SETUP_SZ, REC_SERVICE "WDMHOST");
    real_input_ports(&fake, lower.registry.enumerate, 1, &found);
    CHECK_AS(real_ports_shared(&found, CMP_SERIAL | CMP_HOSTED), "recorded port owners: the driver host's port");
    /* The port of the I2C or SMBus driver is Setup's own while its removal is
     * planned: the class row goes back to its earlier value. */
    rec_text(REC_POINTERS, "\\Device\\PointerPort1", SETUP_SZ, REC_SERVICE "RDCHIDI");
    real_input_ports(&fake, lower.registry.enumerate, 1, &found);
    CHECK_AS(!real_ports_shared(&found, CMP_PS2 | CMP_HIDI), "recorded port owners: Setup's own I2C port");
    CHECK_AS(real_ports_shared(&found, CMP_PS2), "recorded port owners: an I2C port registered by hand");
    rec_text(REC_POINTERS, "\\Device\\PointerPort1", SETUP_SZ, REC_SERVICE "RDCSMB");
    real_input_ports(&fake, lower.registry.enumerate, 1, &found);
    CHECK_AS(!real_ports_shared(&found, CMP_PS2 | CMP_SMB), "recorded port owners: Setup's own SMBus port");
    CHECK_AS(real_ports_shared(&found, CMP_PS2 | CMP_HIDI), "recorded port owners: an SMBus port registered by hand");
}

static void recorded_machines(const char *package, const char *newer)
{
    unsigned i;
    for (recorded_os = OS_NT31; recorded_os <= OS_NT40; ++recorded_os)
        for (i = 0; i < LENGTH(recorded_cases); ++i)
            rec_lifecycle(package, &recorded_cases[i]);
    for (recorded_os = OS_NT31; recorded_os <= OS_NT40; ++recorded_os)
        rec_undone(package);
    for (recorded_os = OS_NT31; recorded_os <= OS_NT40; ++recorded_os)
        rec_smbus(package);
    for (recorded_os = OS_NT35; recorded_os <= OS_NT40; ++recorded_os)
        rec_i2c(package);
    for (recorded_os = OS_NT35; recorded_os <= OS_NT40; ++recorded_os)
        rec_undone_beside(package);
    for (recorded_os = OS_NT31; recorded_os <= OS_NT40; ++recorded_os)
        rec_bus(package, newer);
    rec_guards(package);
    rec_port_owners();
}
