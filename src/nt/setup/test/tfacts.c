/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include "../facthash.h"

static int check(const char *message, unsigned length, const unsigned char *expected)
{
    struct fact_hash hash;
    unsigned char digest[32];
    unsigned i;
    hash_begin(&hash);
    for (i = 0; i < length; ++i)
        hash_add(&hash, message + i, 1);
    hash_end(&hash, digest);
    return memcmp(digest, expected, sizeof(digest)) == 0;
}

static int hash_facts(void)
{
    static const unsigned char abc[32] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea,
        0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c,
        0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad
    };
    static const unsigned char boundary[32] = {
        0x24, 0x8d, 0x6a, 0x61, 0xd2, 0x06, 0x38, 0xb8,
        0xe5, 0xc0, 0x26, 0x93, 0x0c, 0x3e, 0x60, 0x39,
        0xa3, 0x3c, 0xe4, 0x59, 0x64, 0xff, 0x21, 0x67,
        0xf6, 0xec, 0xed, 0xd4, 0x19, 0xdb, 0x06, 0xc1
    };
    static const char message[] =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    return check("abc", 3, abc) && check(message, sizeof(message) - 1, boundary);
}

#ifndef TEST_REAL_FACTS
int main(void)
{
    return !hash_facts();
}
#else
#include <stdio.h>
#include "../setupreal.h"
#include "../setupdevs.h"

static const char bus_file[] = "System32\\Drivers\\PlatBus.sys";

enum bus_case {
    BUS_READY, BUS_ABSENT, BUS_DISABLED, BUS_WRONG_TYPE, BUS_NO_IMAGE,
    BUS_UNREADABLE, BUS_IMAGE_UNREADABLE, BUS_START_UNREADABLE, BUS_COMBINED,
    BUS_WRONG_ORDER, BUS_BAD_IMAGE, BUS_RELATIVE_IMAGE, BUS_ABSOLUTE_IMAGE, BUS_SCM_ABSENT, BUS_STOPPED
};

enum client_case {
    CLIENT_ABSENT, CLIENT_DISABLED, CLIENT_RUNNING, CLIENT_ENABLED,
    CLIENT_UNKNOWN, CLIENT_CONFIG_UNKNOWN, CLIENT_START_UNKNOWN, CLIENT_PENDING, CLIENT_ENABLED_RUNNING
};

struct i2c_case {
    const char *name;
    enum bus_case bus;
    enum client_case client;
    int ready, clear;
};

static enum setup_status fixture_bytes(struct setup_snapshot *s, unsigned type,
                                       const void *bytes, unsigned length)
{
    s->presence = STATE_PRESENT;
    s->type = type;
    s->length = length;
    memcpy(s->bytes, bytes, length);
    return PORT_OK;
}

static enum setup_status fixture_dword(struct setup_snapshot *s, unsigned char value)
{
    unsigned char bytes[4] = { 0 };
    bytes[0] = value;
    return fixture_bytes(s, SETUP_DWORD, bytes, sizeof(bytes));
}

static unsigned bus_config_reads;
static int independent, rdc_start = -1, rdc_running;

static int enabled_client(enum client_case client)
{
    return client == CLIENT_ENABLED || client == CLIENT_ENABLED_RUNNING;
}

static enum setup_status i2c_config(void *ctx, const struct setup_object *o,
                                    struct setup_snapshot *s)
{
    const struct i2c_case *c = ctx;
    static const char bus[] = "\1\1\1plati2c\0Base\0\\SystemRoot\\System32\\Drivers\\PlatBus.sys\0\0";
    static const char relative[] = "\1\1\1plati2c\0Base\0System32\\Drivers\\PlatBus.sys\0\0";
    static const char absolute[] = "\1\1\1plati2c\0Base\0C:\\WINNT\\System32\\Drivers\\PlatBus.sys\0\0";
    static const char bad[] = "\1\1\1plati2c\0Base\0";
    if (!strcmp(o->name, "plati2c")) {
        if (o->kind == OBJ_SERVICE)
            ++bus_config_reads;
        if (c->bus == BUS_ABSENT)
            return PORT_NO_CHANGE;
        if (c->bus == BUS_UNREADABLE || (c->bus == BUS_START_UNREADABLE && o->kind == OBJ_START))
            return PORT_FAILURE;
        if (o->kind == OBJ_START)
            return fixture_dword(s, (unsigned char)(c->bus == BUS_DISABLED ? 4 : 1));
        if (c->bus == BUS_BAD_IMAGE)
            return fixture_bytes(s, SETUP_SERVICE_DATA, bad, sizeof(bad));
        if (c->bus == BUS_RELATIVE_IMAGE)
            return fixture_bytes(s, SETUP_SERVICE_DATA, relative, sizeof(relative));
        if (c->bus == BUS_ABSOLUTE_IMAGE)
            return fixture_bytes(s, SETUP_SERVICE_DATA, absolute, sizeof(absolute));
        fixture_bytes(s, c->bus == BUS_WRONG_TYPE ? SETUP_SZ : SETUP_SERVICE_DATA,
                      bus, sizeof(bus));
        if (c->bus == BUS_DISABLED)
            s->bytes[0] = 4;
        return PORT_OK;
    }
    if (!strcmp(o->name, "plathidi") && c->client != CLIENT_ABSENT) {
        static const char client[] = "\4\1\1plathidi\0Pointer Port\0System32\\Drivers\\plathidi.sys\0plati2c\0";
        unsigned char start = enabled_client(c->client) ? 1 : 4;
        if (c->client == CLIENT_CONFIG_UNKNOWN && o->kind == OBJ_SERVICE)
            return PORT_FAILURE;
        if (o->kind == OBJ_START)
            return c->client == CLIENT_START_UNKNOWN ? PORT_FAILURE : fixture_dword(s, start);
        fixture_bytes(s, SETUP_SERVICE_DATA, client, sizeof(client));
        s->bytes[0] = start;
        return PORT_OK;
    }
    if (independent && o->kind == OBJ_START &&
        (!strcmp(o->name, "i8042prt") || !strcmp(o->name, "Kbdclass") ||
         !strcmp(o->name, "Mouclass")))
        return fixture_dword(s, 1);
    if (!strcmp(o->name, "RDCHIDI") && rdc_start >= 0) {
        static const char rdc[] = "\4\1\1RDCHIDI\0Pointer Port\0System32\\Drivers\\RDCHIDI.SYS\0\0";
        fixture_bytes(s, SETUP_SERVICE_DATA, rdc, sizeof(rdc));
        s->bytes[0] = (unsigned char)rdc_start;
        return PORT_OK;
    }
    if (!strcmp(o->name, "platnt") && c->bus == BUS_COMBINED) {
        static const char combined[] = "\4\1\1platnt\0Base\0System32\\Drivers\\platnt.sys\0\0";
        if (o->kind == OBJ_START)
            return fixture_dword(s, 4);
        return fixture_bytes(s, SETUP_SERVICE_DATA, combined, sizeof(combined));
    }
    return PORT_NO_CHANGE;
}

static enum setup_status i2c_live(void *ctx, const struct setup_object *o,
                                  struct setup_snapshot *s)
{
    const struct i2c_case *c = ctx;
    if (!strcmp(o->name, "plathidi") && c->client != CLIENT_ABSENT) {
        if (c->client == CLIENT_UNKNOWN)
            return PORT_FAILURE;
        if (c->client == CLIENT_RUNNING || c->client == CLIENT_ENABLED_RUNNING)
            return fixture_dword(s, SERVICE_RUNNING);
        if (c->client == CLIENT_PENDING)
            return fixture_dword(s, SERVICE_STOP_PENDING);
        return fixture_dword(s, SERVICE_STOPPED);
    }
    if (!strcmp(o->name, "plati2c") && c->bus != BUS_ABSENT && c->bus != BUS_SCM_ABSENT)
        return fixture_dword(s, (unsigned char)(c->bus == BUS_STOPPED ? SERVICE_STOPPED : SERVICE_RUNNING));
    if (!strcmp(o->name, "platnt") && c->bus == BUS_COMBINED)
        return fixture_dword(s, SERVICE_STOPPED);
    if (independent && (!strcmp(o->name, "i8042prt") || !strcmp(o->name, "Kbdclass") ||
         !strcmp(o->name, "Mouclass")))
        return fixture_dword(s, SERVICE_RUNNING);
    if (!strcmp(o->name, "RDCHIDI") && rdc_start >= 0)
        return fixture_dword(s, (unsigned char)(rdc_running ? SERVICE_RUNNING : SERVICE_STOPPED));
    s->presence = STATE_ABSENT;
    return PORT_OK;
}

static enum setup_status i2c_registry(void *ctx, const struct setup_object *o,
                                      struct setup_snapshot *s)
{
    const struct i2c_case *c = ctx;
    static const char order[] = "Base\0Pointer Port\0";
    static const char reversed[] = "Pointer Port\0Base\0";
    if (!strcmp(o->name, "Services\\RDCHIDI\\Parameters") && !strcmp(o->value, "DisableKeyboard"))
        return fixture_dword(s, 1);
    if (strcmp(o->name, "Control\\ServiceGroupOrder") || strcmp(o->value, "List"))
        return PORT_NO_CHANGE;
    return fixture_bytes(s, SETUP_MULTI_SZ, c->bus == BUS_WRONG_ORDER ? reversed : order,
                         sizeof(order));
}

static enum setup_status i2c_image(void *ctx, const struct setup_object *o,
                                   struct setup_snapshot *s)
{
    const struct i2c_case *c = ctx;
    static const unsigned char token = 17;
    if (strcmp(o->name, bus_file) || c->bus == BUS_NO_IMAGE)
        return PORT_NO_CHANGE;
    if (c->bus == BUS_IMAGE_UNREADABLE)
        return PORT_FAILURE;
    return fixture_bytes(s, SETUP_BACKUP, &token, sizeof(token));
}

static enum setup_status i2c_enumerate(void *ctx, const struct setup_object *o,
                                      unsigned index, struct setup_entry *entry)
{
    (void)ctx;
    (void)o;
    (void)index;
    (void)entry;
    return PORT_NO_CHANGE;
}

/* The walk of a Parameters key, against RDCSMB.SYS's own volatile key. */
struct walk_item {
    enum setup_kind kind;
    const char *name, *value;
    unsigned type;
};

static enum setup_status walk_items(void *ctx, const struct setup_object *o,
                                    unsigned index, struct setup_entry *entry)
{
    const struct walk_item *item = (const struct walk_item *)ctx + index;
    (void)o;
    if (!item->name)
        return PORT_NO_CHANGE;
    memset(entry, 0, sizeof(*entry));
    entry->object = object(item->kind, item->name, item->value);
    entry->live.presence = STATE_PRESENT;
    entry->live.type = item->type;
    entry->live.length = 4;
    return PORT_OK;
}

#define SMB_KEY "Services\\RDCSMB\\Parameters"
#define PS2_KEY "Services\\RDCPS2\\Parameters"
#define SMB_MARK SMB_KEY "\\F03Quiet"
static int f03_mark_facts(void)
{
    static const struct walk_item mark[] = {
        { OBJ_VALUE, SMB_KEY, "DebugLevel", REG_DWORD }, { OBJ_SUBTREE, SMB_MARK, "", 0 },
        { OBJ_VALUE, SMB_MARK, "Quiet", REG_DWORD }, { OBJ_VALUE, NULL, NULL, 0 } };
    static const struct walk_item other[] = {
        { OBJ_SUBTREE, SMB_KEY "\\Other", "", 0 },
        { OBJ_VALUE, SMB_KEY "\\Other", "Quiet", REG_DWORD }, { OBJ_VALUE, NULL, NULL, 0 } };
    static const struct walk_item empty_other[] = {
        { OBJ_SUBTREE, SMB_KEY "\\Other", "", 0 }, { OBJ_VALUE, NULL, NULL, 0 } };
    static const struct walk_item elsewhere[] = {
        { OBJ_SUBTREE, PS2_KEY "\\F03Quiet", "", 0 },
        { OBJ_VALUE, PS2_KEY "\\F03Quiet", "Quiet", REG_DWORD }, { OBJ_VALUE, NULL, NULL, 0 } };
    static const struct walk_item foreign[] = {
        { OBJ_SUBTREE, SMB_MARK, "", 0 }, { OBJ_VALUE, SMB_MARK, "Other", REG_DWORD },
        { OBJ_VALUE, NULL, NULL, 0 } };
    static const struct walk_item mistyped[] = {
        { OBJ_SUBTREE, SMB_MARK, "", 0 }, { OBJ_VALUE, SMB_MARK, "Quiet", REG_SZ },
        { OBJ_VALUE, NULL, NULL, 0 } };
    static const struct walk_item below[] = {
        { OBJ_SUBTREE, SMB_MARK, "", 0 }, { OBJ_SUBTREE, SMB_MARK "\\Below", "", 0 },
        { OBJ_VALUE, NULL, NULL, 0 } };
    static const struct {
        const char *label, *key;
        const struct walk_item *items;
        int complete;
        unsigned entries;
    } cases[] = {
        { "own F03 mark", SMB_KEY, mark, 1, 1 },
        { "another subkey", SMB_KEY, other, 1, 1 },
        { "another empty subkey", SMB_KEY, empty_other, 1, 1 },
        { "F03 mark of another service", PS2_KEY, elsewhere, 1, 1 },
        { "foreign value in the F03 mark", SMB_KEY, foreign, 1, 1 },
        { "mistyped F03 mark", SMB_KEY, mistyped, 1, 1 },
        { "subkey under the F03 mark", SMB_KEY, below, 1, 1 }
    };
    static struct setup_system s;
    static struct setup_entry entries[8];
    struct setup_ports p;
    unsigned i, failed = 0;
    memset(&p, 0, sizeof(p));
    p.registry.enumerate = walk_items;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        memset(&s, 0, sizeof(s));
        s.inventory_complete = 1;
        p.context = (void *)cases[i].items;
        enumerate_values(&s, entries, &p, cases[i].key, 1);
        if (s.inventory_complete != cases[i].complete || s.entry_count != cases[i].entries) {
            printf("FAIL %s: complete %d, entries %u\n", cases[i].label,
                   s.inventory_complete, s.entry_count);
            ++failed;
        }
    }
    return failed;
}

static enum setup_status i2c_boot(void *ctx, unsigned long *boot, unsigned long *control_set)
{
    (void)ctx;
    *boot = *control_set = 1;
    return PORT_OK;
}

static int i2c_plan_from_ports(struct real_system *r, struct setup_ports *p,
                               struct i2c_case *c, struct setup_system *system)
{
    static struct setup_entry media[LENGTH(payloads)];
    struct setup_request selected;
    struct setup_plan displayed;
    struct setup_apply_port reader_port;
    unsigned i;
    unsigned char byte = 1;
    int approved;
    memset(&reader_port, 0, sizeof(reader_port));
    reader_port.targets = p;
    reader_port.read = read_store;
    reader_port.facts = inspect_facts;
    state.apply = &reader_port;
    r->shell = SHELL_PROGRAM_MANAGER;
    r->fs = FS_NTFS;
    p->shell.read = i2c_image;
    approved = real_gather_facts(r, p, system) == PORT_OK && system->inventory_complete;
    state.apply = NULL;
    if (!approved)
        return 0;
    memset(&selected, 0, sizeof(selected));
    selected.family = SETUP_NT34;
    selected.operation = SETUP_INSTALL;
    selected.mode = SETUP_INTERACTIVE;
    selected.selected = CMP_HIDI;
    memset(&displayed, 0, sizeof(displayed));
    displayed.steps = steps;
    displayed.capacity = SETUP_LIMIT;
    /* Synthetic media and qualified write routes isolate admission from
     * the retail file metadata and service collateral gates. */
    for (i = 0; i < LENGTH(payloads); ++i) {
        if (r->os < payloads[i].min_os || r->os > payloads[i].max_os)
            continue;
        media[system->source_count].object = object(OBJ_FILE, payloads[i].target, "");
        fixture_bytes(&media[system->source_count++].live, SETUP_BACKUP, &byte, 1);
    }
    system->sources = media;
    system->source = system->manifest = 1;
    system->source_ok = system->prompt_free = 1;
    system->exact_routes = (1U << OBJ_START) | (1U << OBJ_SERVICE) |
                           (1U << OBJ_VALUE) | (1U << OBJ_SHELL);
    setup_plan(system, &selected, &displayed);
    if (c->client != CLIENT_ABSENT) {
        if (displayed.selected || displayed.count || displayed.consent ||
            displayed.blocked != CMP_HIDI || displayed.reason != REASON_OLD_PLATFORM_INPUT)
            return 0;
        if (enabled_client(c->client) && (!independent || r->os == OS_NT31)) {
            /* Check the earlier transaction gate independently of the new refusal. */
            system->old_platform_input = 0;
            setup_plan(system, &selected, &displayed);
            return !displayed.selected && !displayed.count && displayed.blocked == CMP_HIDI;
        }
        return 1;
    }
    return displayed.selected == CMP_HIDI && displayed.count && !displayed.consent;
}

static unsigned takeover_checks(struct real_system *r, struct setup_ports *p)
{
    static const struct {
        const char *name;
        enum bus_case bus;
        enum client_case client;
        unsigned from;
        int input;
        enum setup_status want;
    } checks[] = {
        { "pending release", BUS_READY, CLIENT_ENABLED_RUNNING, 0, 1, PORT_OK },
        { "pending release without bus", BUS_STOPPED, CLIENT_ENABLED_RUNNING, 0, 1, PORT_CONFLICT },
        { "completed release still running", BUS_READY, CLIENT_RUNNING, 2, 1, PORT_CONFLICT },
        { "completed release still enabled", BUS_READY, CLIENT_ENABLED, 2, 1, PORT_CONFLICT },
        { "completed release client absent", BUS_READY, CLIENT_ABSENT, 2, 1, PORT_CONFLICT },
        { "completed release", BUS_READY, CLIENT_DISABLED, 2, 1, PORT_OK },
        { "completed release without image", BUS_NO_IMAGE, CLIENT_DISABLED, 2, 1, PORT_CONFLICT },
        { "completed release without independent input", BUS_READY, CLIENT_DISABLED, 2, 0, PORT_CONFLICT }
    };
    static struct setup_step triple[3];
    struct setup_plan candidate;
    struct setup_apply_port reader;
    struct i2c_case c;
    unsigned i, inverse, failed = 0;
    memset(&candidate, 0, sizeof(candidate));
    memset(&reader, 0, sizeof(reader));
    memset(&c, 0, sizeof(c));
    candidate.steps = triple;
    candidate.count = 3;
    candidate.selected = CMP_HIDI;
    candidate.control_set = 1;
    triple[0].object = object(OBJ_START, "plathidi", "");
    triple[0].action = STEP_WRITE;
    triple[0].ownership = 1;
    triple[0].component = CMP_HIDI;
    fixture_dword(&triple[0].intended, 4);
    fixture_dword(&triple[0].inverse, 1);
    triple[1].action = STEP_RESTART;
    triple[1].i2c_verify = VERIFY_I2C_STOOD_DOWN;
    triple[1].inverse_i2c_verify = VERIFY_PLATFORM_I2C;
    triple[2].object = object(OBJ_SERVICE, "RDCHIDI", "");
    triple[2].action = STEP_WRITE;
    triple[2].ownership = 1;
    triple[2].component = CMP_HIDI;
    fixture_bytes(&triple[2].intended, SETUP_SERVICE_DATA, "\1\1\1", 3);
    p->context = &c;
    reader.targets = p;
    reader.read = read_store;
    state.apply = &reader;
    state.ports = p;
    state.locked = 1;
    fixture_pending = 1;
    for (i = 0; i < LENGTH(checks); ++i) {
        c.bus = checks[i].bus;
        c.client = checks[i].client;
        independent = checks[i].input;
        if (revalidate(r, &candidate, checks[i].from) != checks[i].want) {
            printf("FAIL %s: takeover revalidation\n", checks[i].name);
            ++failed;
        }
    }
    fixture_pending = 0;
    for (inverse = 0; inverse <= 1; ++inverse) {
        rdc_start = 4;
        rdc_running = 1;
        if (guard(r, &triple[0], inverse) != PORT_CONFLICT) {
            printf("FAIL running RDCHIDI: plathidi Start guard, inverse %u\n", inverse);
            ++failed;
        }
        rdc_start = 1;
        rdc_running = 0;
        if (guard(r, &triple[0], inverse) != PORT_CONFLICT) {
            printf("FAIL enabled RDCHIDI: plathidi Start guard, inverse %u\n", inverse);
            ++failed;
        }
        rdc_start = 4;
        if (guard(r, &triple[0], inverse) != PORT_OK) {
            printf("FAIL disabled RDCHIDI: plathidi Start guard, inverse %u\n", inverse);
            ++failed;
        }
        rdc_start = -1;
        if (guard(r, &triple[0], inverse) != PORT_OK) {
            printf("FAIL absent RDCHIDI: plathidi Start guard, inverse %u\n", inverse);
            ++failed;
        }
    }
    state.locked = 0;
    state.ports = NULL;
    state.apply = NULL;
    return failed;
}

/* Names under Services\RDCTSER as the registry port lists them. */
static const char *const *tser_keys, *const *tser_values;
static int tser_unread;

static enum setup_status tser_names(void *context, const struct setup_object *scope,
                                    unsigned index, char *name, unsigned size)
{
    const char *const *list = scope->kind == OBJ_KEY ? tser_keys : tser_values;
    (void)context;
    if (strcmp(scope->name, SETUP_TSER_KEY) || (tser_unread && scope->kind == OBJ_VALUE))
        return PORT_FAILURE;
    while (index-- && list && *list)
        ++list;
    if (!list || !*list)
        return PORT_NO_CHANGE;
    if (strlen(*list) >= size)
        return PORT_FAILURE;
    strcpy(name, *list);
    return PORT_OK;
}

static unsigned serial_key_facts(struct real_system *r, const struct setup_ports *p)
{
    static const char *const own_keys[] = { "Parameters", "Diagnostics", "Enum", "security", NULL };
    static const char *const own_values[] = { "Type", "Start", "ErrorControl", "ImagePath",
                                              "DisplayName", "Group", NULL };
    static const char *const vendor_key[] = { "Parameters", "Vendor", NULL };
    static const char *const vendor_value[] = { "Start", "VendorData", NULL };
    struct setup_step removal;
    unsigned failed = 0;
    r->fact_subkey = tser_names;
    memset(&removal, 0, sizeof(removal));
    removal.object = object(OBJ_SERVICE, "RDCTSER", "");
    removal.component = CMP_SERIAL;
    removal.action = STEP_WRITE;
    removal.intended.presence = STATE_ABSENT;
    removal.inverse.presence = STATE_PRESENT;
    tser_keys = tser_values = NULL;
    if (serial_key_state(r, p)) {
        printf("FAIL absent serial service key: content\n");
        ++failed;
    }
    tser_keys = own_keys;
    tser_values = own_values;
    if (serial_key_state(r, p) != SERIAL_KEY_PRESENT ||
        serial_deletion(r, p, &removal, 0) != PORT_OK) {
        printf("FAIL own serial service key: held\n");
        ++failed;
    }
    tser_values = vendor_value;
    if (!(serial_key_state(r, p) & SERIAL_KEY_FOREIGN) ||
        serial_deletion(r, p, &removal, 0) != PORT_PENDING) {
        printf("FAIL foreign value under the serial service: deletion\n");
        ++failed;
    }
    tser_values = own_values;
    tser_keys = vendor_key;
    removal.intended.presence = STATE_PRESENT;
    removal.inverse.presence = STATE_ABSENT;
    if (serial_deletion(r, p, &removal, 0) != PORT_OK ||
        serial_deletion(r, p, &removal, 1) != PORT_PENDING) {
        printf("FAIL foreign subkey under the serial service: inverse deletion\n");
        ++failed;
    }
    tser_keys = own_keys;
    tser_unread = 1;
    if (!(serial_key_state(r, p) & SERIAL_KEY_UNREAD) ||
        serial_deletion(r, p, &removal, 1) != PORT_PENDING) {
        printf("FAIL unread serial service key: deletion\n");
        ++failed;
    }
    tser_unread = 0;
    {
        /* The guest readings of NT 3.1, 3.5, 3.51 and 4.0 with the system's
         * serial driver: value Serial0 with data COM1, and COM1 linked to
         * \Device\Serial0. Other drivers may write a full path. */
        char device[SETUP_SERIAL_NAME];
        if (!serial_device_name("Serial0", device, sizeof(device)) ||
            strcmp(device, "\\Device\\Serial0")) {
            printf("FAIL bare SERIALCOMM name: device\n");
            ++failed;
        }
        if (!serial_device_name("\\Device\\Serial1", device, sizeof(device)) ||
            strcmp(device, "\\Device\\Serial1")) {
            printf("FAIL full SERIALCOMM name: device\n");
            ++failed;
        }
        if (serial_device_name("", device, sizeof(device)) ||
            serial_device_name("Serial0", device, 15) ||
            !serial_device_name("Serial0", device, 16)) {
            printf("FAIL SERIALCOMM name limits: accepted\n");
            ++failed;
        }
    }
    r->fact_subkey = NULL;
    return failed;
}

/* The host's own service against the start hosted touch needs. */
static enum setup_status early_status;
static int early_answer;

static enum setup_status early_group(void *context, const char *group, int *early)
{
    (void)context;
    *early = early_answer && (!strcmp(group, "Pointer Port") || !strcmp(group, "SCSI miniport"));
    return early_status;
}

static enum setup_status device_names(void *context, const struct setup_object *scope,
                                      unsigned index, char *name, unsigned size)
{
    (void)context;
    if (scope->kind != OBJ_KEY || strcmp(scope->name, "Services\\WDMHOST\\Devices") || index > 1)
        return PORT_NO_CHANGE;
    if (!index)
        return PORT_FAILURE;
    if (size < 40)
        return PORT_FAILURE;
    strcpy(name, "USB#VID_0430&PID_056A#1A2B3C4D&1");
    return PORT_OK;
}

static enum setup_status driver_names(void *context, const struct setup_object *scope,
                                      unsigned index, char *name, unsigned size)
{
    static const char *const names[] = { "rdcuxhci", "RDCTOUCH", "vendor" };
    (void)context;
    if (strcmp(scope->name, "Services\\WDMHOST\\Drivers") || index >= LENGTH(names) || size < 16)
        return PORT_NO_CHANGE;
    strcpy(name, names[index]);
    return PORT_OK;
}

static int vendor_claims;

static enum setup_status driver_ids(void *context, const struct setup_object *ids,
                                    int (*test)(const struct setup_system *, const char *),
                                    const struct setup_system *system, int *found)
{
    (void)context;
    *found = vendor_claims && !strcmp(ids->name, "Services\\WDMHOST\\Drivers\\vendor") &&
             !strcmp(ids->value, "HardwareIds") && test(system, "USB\\VID_0430&PID_056A");
    return PORT_OK;
}

/* Another driver of the host that lists the panel is named; a list that
 * cannot be read leaves the question open. */
static unsigned host_claim_facts(struct real_system *r, const struct setup_ports *p)
{
    static struct setup_system s;
    unsigned failed = 0, i;
    r->fact_subkey = driver_names;
    for (i = 0; i < 3; ++i) {
        memset(&s, 0, sizeof(s));
        r->fact_id_list = i == 2 ? NULL : driver_ids;
        vendor_claims = i == 1;
        host_claims(r, &s, p);
        if (s.hosted_claims_known != (i != 2) ||
            strcmp(s.hosted_claim[0].name, i == 1 ? "Services\\WDMHOST\\Drivers\\vendor" : "")) {
            printf("FAIL host driver lists: case %u\n", i);
            ++failed;
        }
    }
    r->fact_id_list = NULL;
    r->fact_subkey = NULL;
    return failed;
}

static unsigned host_order_facts(struct real_system *r, const struct setup_ports *p)
{
    static const char grouped[] = "\1\1\1WDMHOST\0Pointer Port\0System32\\Drivers\\WDMHOST.SYS\0\0";
    static const char boot[] = "\0\1\1WDMHOST\0SCSI miniport\0System32\\Drivers\\WDMHOST.SYS\0\0";
    static const char alone[] = "\1\1\1WDMHOST\0\0System32\\Drivers\\WDMHOST.SYS\0\0";
    static const struct setup_system none;
    struct setup_snapshot config;
    unsigned failed = 0;
    r->fact_group_early = early_group;
    early_status = PORT_OK;
    early_answer = 1;
    fixture_bytes(&config, SETUP_SERVICE_DATA, grouped, sizeof(grouped));
    if (!host_early(r, p, &config)) {
        printf("FAIL host in an early group: late\n");
        ++failed;
    }
    /* A system that starts from a hosted USB disk. */
    fixture_bytes(&config, SETUP_SERVICE_DATA, boot, sizeof(boot));
    if (!host_early(r, p, &config)) {
        printf("FAIL boot start host: late\n");
        ++failed;
    }
    fixture_bytes(&config, SETUP_SERVICE_DATA, grouped, sizeof(grouped));
    config.bytes[0] = 3;
    if (host_early(r, p, &config)) {
        printf("FAIL host on demand: early\n");
        ++failed;
    }
    config.bytes[0] = 1;
    early_answer = 0;
    if (host_early(r, p, &config)) {
        printf("FAIL host in a late group: early\n");
        ++failed;
    }
    early_answer = 1;
    early_status = PORT_FAILURE;
    if (host_early(r, p, &config)) {
        printf("FAIL unread group order: early\n");
        ++failed;
    }
    early_status = PORT_OK;
    fixture_bytes(&config, SETUP_SERVICE_DATA, alone, sizeof(alone));
    if (host_early(r, p, &config)) {
        printf("FAIL host without a group: early\n");
        ++failed;
    }
    r->fact_group_early = NULL;
    r->fact_subkey = device_names;
    if (!hosted_device(r, &none, p)) {
        printf("FAIL panel after an unreadable record: absent\n");
        ++failed;
    }
    r->fact_subkey = NULL;
    if (hosted_device(r, &none, p)) {
        printf("FAIL no device records: panel\n");
        ++failed;
    }
    return failed + host_claim_facts(r, p);
}

/* The host's image, its Drivers key and HIDCLASS.SYS. */
static int drivers_present;

static enum setup_status host_config(void *context, const struct setup_object *o,
                                     struct setup_snapshot *s)
{
    static const char host[] = "\1\1\1WDMHOST\0Pointer Port\0System32\\Drivers\\WDMHOST.SYS\0\0";
    (void)context;
    return strcmp(o->name, "WDMHOST") ? PORT_NO_CHANGE :
           fixture_bytes(s, SETUP_SERVICE_DATA, host, sizeof(host));
}

static enum setup_status host_registry(void *context, const struct setup_object *o,
                                       struct setup_snapshot *s)
{
    (void)context;
    if (!drivers_present || o->kind != OBJ_KEY || strcmp(o->name, "Services\\WDMHOST\\Drivers"))
        return PORT_NO_CHANGE;
    s->presence = STATE_PRESENT;
    return PORT_OK;
}

static enum setup_status host_file(void *context, const struct setup_object *o,
                                   struct setup_snapshot *s)
{
    (void)context;
    (void)o;
    s->presence = STATE_PRESENT;
    return PORT_OK;
}

static int stand_in_pads;

/* Keys with nothing below them: no device record, no other host entry. */
static enum setup_status no_keys(void *context, const struct setup_object *o, unsigned index,
                                 char *name, unsigned size)
{
    (void)context;
    (void)o;
    (void)index;
    (void)name;
    (void)size;
    return PORT_NO_CHANGE;
}

static int host_pads(void *context)
{
    (void)context;
    return stand_in_pads;
}

/* HID game pads, as the class stand-in tells of them: found and ticked where
 * it shows one, to be ticked by hand where it shows none, untold without it. */
static unsigned hid_pad_facts(struct real_system *r, const struct setup_ports *q)
{
    static struct setup_system s;
    static struct setup_entry entries[SETUP_LIMIT];
    unsigned failed = 0;

    r->fact_hid_pads = host_pads;
    r->fact_subkey = no_keys;
    r->fact_group_early = early_group;
    early_answer = 1;
    early_status = PORT_OK;
    for (stand_in_pads = -1; stand_in_pads < 2; ++stand_in_pads) {
        memset(&s, 0, sizeof(s));
        memset(entries, 0, sizeof(entries));
        s.root = "C:\\WINNT";
        drivers_present = 1;
        s.touch_route = 1;
        hosted_facts(r, &s, entries, q);
        if (setup_hosted_reason(&s) != REASON_NONE ||
            !!(s.device_found & CMP_PAD) != (stand_in_pads == 1) ||
            !!(s.hosted_found & CMP_PAD) != (stand_in_pads == 1) ||
            !!(s.pad_by_hand & CMP_PAD) != (stand_in_pads == 0)) {
            printf("FAIL HID pads at %d: found %u, by hand %u, reason %d\n", stand_in_pads,
                   s.device_found, s.pad_by_hand, setup_hosted_reason(&s));
            ++failed;
        }
    }
    r->fact_hid_pads = NULL;
    r->fact_subkey = NULL;
    r->fact_group_early = NULL;
    return failed;
}

static unsigned host_ready_facts(struct real_system *r, const struct setup_ports *p)
{
    static struct setup_system s;
    static struct setup_entry entries[SETUP_LIMIT];
    struct setup_ports q = *p;
    unsigned failed = 0;
    q.services.configuration = host_config;
    q.registry.read = host_registry;
    q.files.inspect = host_file;
    for (drivers_present = 0; drivers_present < 2; ++drivers_present) {
        memset(&s, 0, sizeof(s));
        memset(entries, 0, sizeof(entries));
        s.root = "C:\\WINNT";
        hosted_facts(r, &s, entries, &q);
        if (s.hosted_ready != drivers_present) {
            printf("FAIL host without its Drivers key: ready %d\n", s.hosted_ready);
            ++failed;
        }
    }
    return failed + hid_pad_facts(r, &q);
}

/* SERIALCOMM rows, serial controllers by bus, and BOOT.INI. */
static const char *const *port_rows;
static unsigned port_buses, port_units;

static enum setup_status port_map(void *context, const struct setup_object *scope,
                                  unsigned index, struct setup_entry *item)
{
    (void)context;
    (void)scope;
    if (!port_rows[2 * index])
        return PORT_NO_CHANGE;
    item->object = object(OBJ_VALUE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", port_rows[2 * index]);
    return fixture_bytes(&item->live, SETUP_SZ, port_rows[2 * index + 1],
                         strlen(port_rows[2 * index + 1]) + 1);
}

static enum setup_status port_registry(void *context, const struct setup_object *o,
                                       struct setup_snapshot *s)
{
    (void)context;
    return o->kind == OBJ_VALUE && !strcmp(o->value, "Identifier") ?
           fixture_bytes(s, SETUP_SZ, "COM1", 5) : PORT_NO_CHANGE;
}

static enum setup_status port_config(void *context, const struct setup_object *o,
                                     struct setup_snapshot *s)
{
    (void)context; (void)o; (void)s;
    return PORT_NO_CHANGE;
}

static enum setup_status port_subkey(void *context, const struct setup_object *scope,
                                     unsigned index, char *name, unsigned size)
{
    const char *leaf = strrchr(scope->name, '\\') + 1;
    (void)context;
    if (size < 4 || index >= (!strcmp(leaf, "MultifunctionAdapter") ? port_buses :
                              !strcmp(leaf, "SerialController") ? port_units : 0))
        return PORT_NO_CHANGE;
    sprintf(name, "%u", index);
    return PORT_OK;
}

static unsigned port_debug(const struct setup_system *s, const char *com)
{
    unsigned i;
    for (i = 0; i < s->serial_link_count; ++i)
        if (!strcmp(s->serial_links[i].com, com))
            return s->serial_links[i].flags & SERIAL_DEBUGGER;
    return 0;
}

static unsigned serial_port_facts(const struct real_system *r, const struct setup_ports *p)
{
#define BOOT_LINES "[boot loader]\r\ntimeout=30\r\n[operating systems]\r\n"
    static const char plain[] = BOOT_LINES "multi(0)disk(0)rdisk(0)partition(1)\\WINNT=\"NT\" /sos\r\n";
    static const char joined[] = BOOT_LINES "C:\\WINNT=\"NT\" /sos/DEBUG/DEBUGPORT=COM2\r\n";
    static const char titled[] = BOOT_LINES "D:\\WINNT=\"NT /NODEBUG/rescue\" /DEBUGPORT=COM2\r\n";
    static const char quoted_switch[] = BOOT_LINES "D:\\WINNT=\"NT /DEBUG\" /sos\r\n";
    static const char open_title[] = BOOT_LINES "D:\\WINNT=\"NT /sos\r\n";
    static const char first_port[] = BOOT_LINES "D:\\WINNT=\"NT\" /debugport=com1\r\n";
    static const char *const one[] = { "Serial0", "COM1", NULL };
    static const char *const other[] = { "Vendor0", "MODEM", "Serial0", "COM1", NULL };
    static const char *const nine[] = {
        "Serial0", "COM1", "Serial1", "COM2", "Serial2", "COM3", "Serial3", "COM4", "Serial4", "COM5",
        "Serial5", "COM6", "Serial6", "COM7", "Serial7", "COM8", "Serial8", "COM9", NULL
    };
    static const struct {
        const char *name;
        const char *const *rows;
        const char *own, *system;       /* BOOT.INI on D: and on C: */
        unsigned buses, units;
        DWORD denied;
        int known;
        unsigned devices, com1, com2;
        const char *third;              /* and on E: */
    } cases[] = {
        { "plain serial port", one, NULL, plain, 1, 1, 0, 1, 1, 0, 0 },
        { "boot.ini switches without a blank", one, NULL, joined, 1, 1, 0, 1, 1, 0, 1 },
        { "debugger in the boot.ini of C:", one, plain, first_port, 1, 1, 0, 1, 1, 1, 0 },
        { "debugger in the boot.ini of the Windows drive", one, first_port, plain, 1, 1, 0, 1, 1, 1, 0 },
        { "unreadable boot.ini of C:", one, plain, NULL, 1, 1, ERROR_ACCESS_DENIED, 0, 1, 0, 0 },
        { "no disk in C:", one, plain, NULL, 1, 1, ERROR_NOT_READY, 1, 1, 0, 0 },
        { "switch words in a title", one, NULL, titled, 1, 1, 0, 1, 1, 0, 1 },
        { "debug word in a title", one, NULL, quoted_switch, 1, 1, 0, 1, 1, 0, 0 },
        { "title without its end", one, NULL, open_title, 1, 1, 0, 0, 1, 0, 0 },
        { "loader file on a third drive", one, plain, plain, 1, 1, 0, 1, 1, 1, 0, first_port },
        { "only file on a third drive", one, NULL, NULL, 1, 1, 0, 1, 1, 0, 0, plain },
        { "no boot.ini", one, NULL, NULL, 1, 1, 0, 0, 1, 0, 0 },
        { "SERIALCOMM row without a COM name", other, NULL, plain, 1, 1, 0, 1, 1, 0, 0 },
        { "nine serial ports", nine, NULL, plain, 1, 1, 0, 0, 8, 0, 0 },
        { "sixteen controllers", one, NULL, plain, 1, 16, 0, 1, 1, 0, 0 },
        { "seventeen controllers", one, NULL, plain, 1, 17, 0, 0, 1, 0, 0 },
        { "seventeen buses", one, NULL, plain, 17, 1, 0, 0, 1, 0, 0 }
    };
    static struct setup_system s;
    struct real_system d = *r;
    struct setup_ports q = *p;
    unsigned i, failed = 0;
    strcpy(d.system_root, "D:\\WINNT");
    d.fact_subkey = port_subkey;
    q.services.configuration = port_config;
    q.registry.read = port_registry;
    q.registry.enumerate = port_map;
    port_facts = 1;
    for (i = 0; i < LENGTH(cases); ++i) {
        memset(&s, 0, sizeof(s));
        port_rows = cases[i].rows;
        boot_text[0] = cases[i].own;
        boot_text[1] = cases[i].system;
        boot_text[2] = cases[i].third;
        boot_denied = cases[i].denied;
        port_buses = cases[i].buses;
        port_units = cases[i].units;
        serial_facts(&d, &s, &q);
        if (s.serial_known != cases[i].known || s.serial_device_count != cases[i].devices ||
            (s.serial_known && (!port_debug(&s, "COM1") != !cases[i].com1 ||
                                !port_debug(&s, "COM2") != !cases[i].com2))) {
            printf("FAIL %s: known %d devices %u\n", cases[i].name, s.serial_known,
                   s.serial_device_count);
            ++failed;
        }
    }
    port_facts = 0;
    return failed;
#undef BOOT_LINES
}

/* The package's first missing or changed file is named, by its path in it. */
static unsigned missing_file_checks(void)
{
    static struct real_system r;
    static struct setup_system facts;
    static const struct setup_ports ports;
    static struct setup_entry sources[64];
    struct setup_request request;
    char root[SETUP_ROOT];
    unsigned failed = 0;
    DWORD written, n = GetTempPathA(sizeof(root), root);
    HANDLE file;
    char path[SETUP_ROOT];
    static const char line[] =
        "0000000000000000000000000000000000000000000000000000000000000000  nt3-4/SETUP.EXE\r\n";

    if (!n || n + 64 >= sizeof(root))
        return 1;
    lstrcatA(root, "rdch-missing");
    CreateDirectoryA(root, 0);
    lstrcpyA(r.package_dir, root);
    lstrcatA(r.package_dir, "\\nt3-4");
    CreateDirectoryA(r.package_dir, 0);
    r.family = SETUP_NT34;
    r.os = OS_NT40;
    memset(&request, 0, sizeof(request));
    request.operation = SETUP_INSTALL;
    request.selected = CMP_PS2;
    lstrcpyA(path, root);
    lstrcatA(path, "\\SHA256.TXT");
    DeleteFileA(path);
    memset(&facts, 0, sizeof(facts));
    package_facts(&r, &ports, &request, &facts, sources);
    failed += facts.source_ok || strcmp(facts.missing_file, "SHA256.TXT");
    file = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    WriteFile(file, line, sizeof(line) - 1, &written, 0);
    CloseHandle(file);
    memset(&facts, 0, sizeof(facts));
    package_facts(&r, &ports, &request, &facts, sources);
    failed += facts.source_ok || strcmp(facts.missing_file, "nt3-4/SETUP.EXE");
    DeleteFileA(path);
    RemoveDirectoryA(r.package_dir);
    RemoveDirectoryA(root);
    if (failed)
        printf("FAIL missing file: %s\n", facts.missing_file);
    return failed;
}

/* The Devices page's rows: every kind listed, a missing one as not found. */
static unsigned device_rows_checks(void)
{
    static struct setup_system facts;
    static struct setup_devices rows;
    unsigned failed = 0;
    memset(&facts, 0, sizeof(facts));
    facts.device_missing = CMP_HIDI | CMP_SMB;
    facts.device_found = CMP_HOSTED;
    setup_device_rows(&facts, CMP_PS2 | CMP_HOSTED, &rows);
    failed += rows.count != 6;
    failed += rows.row[0].kind != DEVICE_PS2 || !rows.row[0].found || !rows.row[0].selected ||
              strcmp(rows.row[0].driver, "i8042prt");
    failed += rows.row[2].kind != DEVICE_I2C || rows.row[2].found || rows.row[2].selected ||
              rows.row[2].can_leave || !rows.row[2].name[0];
    failed += !rows.row[5].found || !rows.row[5].selected || rows.row[5].instance[0];
    setup_device_rows(&facts, CMP_PS2, &rows);
    failed += !rows.row[5].found || rows.row[5].selected || !rows.row[5].can_leave;
    /* No game pad found, but one could be served: the row can be ticked. */
    failed += rows.row[3].kind != DEVICE_USB_PAD || rows.row[3].found || rows.row[3].by_hand ||
              rows.row[3].can_leave;
    facts.pad_by_hand = CMP_PAD;
    setup_device_rows(&facts, CMP_PS2, &rows);
    failed += rows.row[3].found || !rows.row[3].by_hand || !rows.row[3].can_leave ||
              rows.row[3].selected || rows.row[5].by_hand;
    setup_device_rows(&facts, CMP_PAD, &rows);
    failed += rows.row[3].found || !rows.row[3].selected;
    if (failed)
        printf("FAIL device rows: %u\n", failed);
    return failed;
}

static int i2c_facts(void)
{
    static struct setup_system system;
    static const struct i2c_case cases[] = {
        { "enabled bus and absent client", BUS_READY, CLIENT_ABSENT, 1, 1 },
        { "unrecorded disabled stopped client", BUS_READY, CLIENT_DISABLED, 1, 1 },
        { "relative bus image", BUS_RELATIVE_IMAGE, CLIENT_ABSENT, 1, 1 },
        { "absolute bus image under SystemRoot", BUS_ABSOLUTE_IMAGE, CLIENT_ABSENT, 1, 1 },
        { "SCM contradicts bus registration", BUS_SCM_ABSENT, CLIENT_ABSENT, 0, 1 },
        { "stopped bus", BUS_STOPPED, CLIENT_ABSENT, 0, 1 },
        { "absent bus", BUS_ABSENT, CLIENT_ABSENT, 0, 1 },
        { "disabled bus", BUS_DISABLED, CLIENT_ABSENT, 0, 1 },
        { "wrong bus configuration type", BUS_WRONG_TYPE, CLIENT_ABSENT, 0, 1 },
        { "missing bus image", BUS_NO_IMAGE, CLIENT_ABSENT, 0, 1 },
        { "unreadable bus configuration", BUS_UNREADABLE, CLIENT_ABSENT, 0, 1 },
        { "unreadable bus image", BUS_IMAGE_UNREADABLE, CLIENT_ABSENT, 0, 1 },
        { "unreadable bus Start", BUS_START_UNREADABLE, CLIENT_ABSENT, 0, 1 },
        { "combined service present", BUS_COMBINED, CLIENT_ABSENT, 0, 1 },
        { "reversed group order", BUS_WRONG_ORDER, CLIENT_ABSENT, 0, 1 },
        { "malformed bus image field", BUS_BAD_IMAGE, CLIENT_ABSENT, 0, 1 },
        { "disabled running client", BUS_READY, CLIENT_RUNNING, 1, 0 },
        { "enabled stopped client", BUS_READY, CLIENT_ENABLED, 1, 0 },
        { "enabled running client", BUS_READY, CLIENT_ENABLED_RUNNING, 1, 0 },
        { "unknown client state", BUS_READY, CLIENT_UNKNOWN, 1, 0 },
        { "unknown client configuration", BUS_READY, CLIENT_CONFIG_UNKNOWN, 1, 0 },
        { "unknown client Start", BUS_READY, CLIENT_START_UNKNOWN, 1, 0 },
        { "client stop pending", BUS_READY, CLIENT_PENDING, 1, 0 }
    };
    struct real_system r;
    struct setup_ports p;
    unsigned i, j, failed = 0;
    memset(&r, 0, sizeof(r));
    memset(&p, 0, sizeof(p));
    r.os = OS_NT40;
    r.family = SETUP_NT34;
    r.arch = ARCH_X86;
    r.fact_access = access;
    strcpy(r.system_root, "C:\\WINNT");
    p.services.configuration = i2c_config;
    p.services.live = i2c_live;
    p.registry.read = i2c_registry;
    p.registry.enumerate = i2c_enumerate;
    p.files.inspect = i2c_image;
    p.restart.boot = i2c_boot;
    failed += f03_mark_facts();
    failed += serial_key_facts(&r, &p);
    failed += host_order_facts(&r, &p);
    failed += host_ready_facts(&r, &p);
    failed += serial_port_facts(&r, &p);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        struct i2c_case c = cases[i];
        int observed = 0;
        p.context = &c;
        bus_config_reads = 0;
        if (real_gather_facts(&r, &p, &system) != PORT_OK) {
            printf("FAIL %s: gather\n", c.name);
            ++failed;
            continue;
        }
        for (j = 0; j < system.entry_count; ++j)
            if (system.entries[j].object.kind == OBJ_FILE &&
                !strcmp(system.entries[j].object.name, bus_file) &&
                system.entries[j].live.presence == STATE_PRESENT)
                observed = 1;
        if (c.ready && c.client == CLIENT_ABSENT && system.i2c_input.kind != OBJ_DEVICE) {
            printf("FAIL %s: no legacy I2C route identity\n", c.name);
            ++failed;
        }
        if (enabled_client(c.client) && !(system.takeover & system.handback_ready & CMP_HIDI)) {
            printf("FAIL %s: no takeover facts\n", c.name);
            ++failed;
        }
        if (system.i2c_bus_ready != c.ready || system.i2c_owner_clear != c.clear ||
            system.i2c_client_released != c.clear ||
            (c.ready && !observed)) {
            printf("FAIL %s: bus %d/%d, client %d/%d, image observed %d\n",
                   c.name, system.i2c_bus_ready, c.ready, system.i2c_owner_clear, c.clear, observed);
            ++failed;
        }
    }
    if (bus_config_reads != 1) {
        printf("FAIL bus configuration read %u times\n", bus_config_reads);
        ++failed;
    }
    {
        struct i2c_case c = { "activation recheck", BUS_READY, CLIENT_ABSENT, 1, 1 };
        struct setup_step activation;
        memset(&activation, 0, sizeof(activation));
        activation.object = object(OBJ_SERVICE, "RDCHIDI", "");
        activation.component = CMP_HIDI;
        activation.ownership = 1;
        activation.action = STEP_WRITE;
        activation.intended.presence = STATE_PRESENT;
        activation.intended.type = SETUP_SERVICE_DATA;
        activation.intended.length = 3;
        activation.intended.bytes[0] = 1;
        p.context = &c;
        state.ports = &p;
        state.locked = 1;
        if (guard(&r, &activation, 0) != PORT_OK) {
            printf("FAIL activation recheck: qualified fresh activation held\n");
            ++failed;
        }
        /* The turn of joystick= to the other DLL name is an ownership write
         * that no port depends on. */
        {
            struct setup_step turn;
            unsigned routes;
            memset(&turn, 0, sizeof(turn));
            turn.object = object(OBJ_VALUE, SETUP_DRIVERS32, "joystick");
            turn.component = CMP_PAD;
            turn.ownership = 1;
            turn.action = STEP_WRITE;
            turn.expected.presence = turn.intended.presence = STATE_PRESENT;
            turn.inverse = turn.expected;
            /* Registry values are a qualified route on a real system. */
            routes = r.fact_exact_routes;
            r.fact_exact_routes |= 1U << OBJ_VALUE;
            if (guard(&r, &turn, 0) != PORT_OK || guard(&r, &turn, 1) != PORT_OK) {
                printf("FAIL joystick line turn held\n");
                ++failed;
            }
            r.fact_exact_routes = routes;
        }
        c.bus = BUS_NO_IMAGE;
        if (guard(&r, &activation, 0) != PORT_CONFLICT) {
            printf("FAIL activation recheck: removed bus image\n");
            ++failed;
        }
        c.bus = BUS_READY;
        c.client = CLIENT_ENABLED;
        if (guard(&r, &activation, 0) != PORT_CONFLICT) {
            printf("FAIL activation recheck: owner returned\n");
            ++failed;
        }
        state.locked = 0;
        state.ports = NULL;
    }
    {
        struct i2c_case c = { "planner admission", BUS_READY, CLIENT_ABSENT, 1, 1 };
        p.context = &c;
        if (!i2c_plan_from_ports(&r, &p, &c, &system)) {
            printf("FAIL planner admission: fresh I2C route\n");
            ++failed;
        }
        independent = 1;
        c.client = CLIENT_ENABLED;
        if (!i2c_plan_from_ports(&r, &p, &c, &system)) {
            printf("FAIL planner admission: enabled platform owner\n");
            ++failed;
        }
        c.client = CLIENT_ENABLED_RUNNING;
        if (!i2c_plan_from_ports(&r, &p, &c, &system)) {
            printf("FAIL enabled running client: planner refusal\n");
            ++failed;
        }
        independent = 0;
        if (!i2c_plan_from_ports(&r, &p, &c, &system)) {
            printf("FAIL takeover without independent input: planner admitted takeover\n");
            ++failed;
        }
        independent = 1;
        r.os = OS_NT31;
        if (!i2c_plan_from_ports(&r, &p, &c, &system)) {
            printf("FAIL NT 3.1 takeover: planner admitted takeover\n");
            ++failed;
        }
        if (!system.self_rename_ready) {
            printf("FAIL NT 3.1: the running Setup is not moved aside\n");
            ++failed;
        }
        r.os = OS_NT40;
        independent = 0;
        c.client = CLIENT_DISABLED;
        if (!i2c_plan_from_ports(&r, &p, &c, &system)) {
            printf("FAIL disabled client admission: planner refusal\n");
            ++failed;
        }
        c.client = CLIENT_UNKNOWN;
        if (!i2c_plan_from_ports(&r, &p, &c, &system)) {
            printf("FAIL planner admission: unknown owner was not write-free\n");
            ++failed;
        }
    }
    {
        struct real_input_ports keys;
        int wrong = 0;
        memset(&keys, 0, sizeof(keys));
        keys.read = 1;
        wrong |= !real_ps2_keyboard_gone(&keys);
        keys.other = 1;
        wrong |= !real_ps2_keyboard_gone(&keys);
        keys.stock = 1;
        wrong |= real_ps2_keyboard_gone(&keys);
        keys.stock = 0;
        keys.rdc = 1;
        wrong |= real_ps2_keyboard_gone(&keys);
        keys.rdc = keys.other = 0;
        keys.hidi = 1;
        wrong |= !real_ps2_keyboard_gone(&keys);
        keys.hidi = 0;
        keys.stock = 1;
        keys.read = 0;
        wrong |= !real_ps2_keyboard_gone(&keys);
        if (wrong) {
            printf("FAIL NT 3.1 PS/2 keyboard: a mouse stands for it\n");
            ++failed;
        }
    }
    failed += takeover_checks(&r, &p);
    failed += device_rows_checks();
    failed += missing_file_checks();
    printf("I2C facts: %u cases, %u failures\n",
           (unsigned)(sizeof(cases) / sizeof(cases[0])), failed);
    return failed != 0 || !hash_facts();
}
#endif
