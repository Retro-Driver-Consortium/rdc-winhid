/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "setupreal.h"
#include "setupdevs.h"
#include "facthash.h"
#include "realenc.h"

#define LENGTH(a) (sizeof(a) / sizeof((a)[0]))
#define RETAINED "Software\\RDC\\WinHid\\Retained\\"
#define ADD_REMOVE "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID"
#define REPARSE_ATTRIBUTE 0x400UL

static struct fact_state {
    const struct setup_apply_port *apply;
    const struct setup_ports *ports;
    const struct setup_system *inspection;
    int locked, i2c_stood_down, i2c_bus_planned, hidi_owner_switch;
    unsigned long control_set, boot, previous_control_set;
    enum setup_status (*write_store)(void *, enum setup_store, const void *, unsigned);
    char launch_dir[SETUP_ROOT];
    unsigned char manifest_digest[32];
    int source_valid;
} state;

static struct setup_entry default_entries[SETUP_LIMIT], default_sources[SETUP_LIMIT];
static struct setup_affected effects[SETUP_LIMIT], runtime_set, identity_set;

struct source_record {
    unsigned long version, source, manifest;
    char directory[SETUP_ROOT];
    unsigned char digest[32];
};

static void package_facts(const struct real_system *, const struct setup_ports *,
                          const struct setup_request *, struct setup_system *, struct setup_entry *);
static enum setup_status describe_set(const struct real_system *, const struct setup_step *,
                                      int, struct setup_affected *);

/* NT 3.1 to 4.0 keep their shell items on the separate simple list. */
static int simple_route(const struct real_system *r)
{
    return r->os >= OS_NT31 && r->os <= OS_NT40;
}

static const struct {
    const char *service, *file, *parameters, *retained, *diagnostics, *platform;
    unsigned component;
} drivers[] = {
    { "RDCPS2", "System32\\Drivers\\RDCPS2.SYS", "Services\\RDCPS2\\Parameters",
      RETAINED "RDCPS2", "Services\\RDCPS2\\Diagnostics", "Services\\platps2\\Parameters", CMP_PS2 },
    { "RDCSMB", "System32\\Drivers\\RDCSMB.SYS", "Services\\RDCSMB\\Parameters",
      RETAINED "RDCSMB", "Services\\RDCSMB\\Diagnostics", "Services\\platsmb\\Parameters", CMP_SMB },
    { "RDCHIDI", "System32\\Drivers\\RDCHIDI.SYS", "Services\\RDCHIDI\\Parameters",
      RETAINED "RDCHIDI", "Services\\RDCHIDI\\Diagnostics", "Services\\plathidi\\Parameters", CMP_HIDI },
    { "RDCTSER", SETUP_TSER_IMAGE, "Services\\RDCTSER\\Parameters",
      RETAINED "RDCTSER", "Services\\RDCTSER\\Diagnostics", "", CMP_SERIAL }
};

static const struct {
    const char *row, *target;
    unsigned component;
    enum setup_os min_os, max_os;
} payloads[] = {
    { "nt3-4/SETUP.EXE", "RDCHID\\SETUP.EXE", CMP_COMMON, OS_NT31, OS_NT40 },
    { "nt3-4/RDCHMON.EXE", "RDCHID\\RDCHMON.EXE", CMP_COMMON, OS_NT31, OS_NT40 },
    { "readme.txt", "RDCHID\\README.TXT", CMP_COMMON, OS_NT31, OS_NT40 },
    { "SETTINGS.TXT", "RDCHID\\SETTINGS.TXT", CMP_COMMON, OS_NT31, OS_NT40 },
    { "nt3-4/RDCHCFN.EXE", "RDCHID\\RDCHCFN.EXE", CMP_COMMON, OS_NT31, OS_NT35 },
    { "tools/RDCHCF32.EXE", "RDCHID\\RDCHCF32.EXE", CMP_COMMON, OS_NT351, OS_NT40 },
    { "nt3-4/RDCHID.CPL", "System32\\RDCHID.CPL", CMP_COMMON, OS_NT351, OS_NT40 },
    { "nt3-4/RDCPS2.SYS", "System32\\Drivers\\RDCPS2.SYS", CMP_PS2, OS_NT31, OS_NT40 },
    { "nt3-4/RDCSMB.SYS", "System32\\Drivers\\RDCSMB.SYS", CMP_SMB, OS_NT31, OS_NT40 },
    { "nt3-4/RDCHIDI.SYS", "System32\\Drivers\\RDCHIDI.SYS", CMP_HIDI, OS_NT31, OS_NT40 },
    { "nt3-4/PLATI2C.SYS", SETUP_BUS_IMAGE, CMP_HIDI, OS_NT31, OS_NT40 },
    /* Record 0011 section 7.6.9: one package image, two generation names. */
    { "nt3-4/RDCTSER.SYS", SETUP_TSER_IMAGE, CMP_SERIAL, OS_NT31, OS_NT40 },
    { "nt3-4/RDCTSER.SYS", SETUP_TSER_IMAGE_B, CMP_SERIAL, OS_NT31, OS_NT40 },
    { "nt3-4/RDCTOUCH.SYS", SETUP_TOUCH_IMAGE, CMP_HOSTED, OS_NT31, OS_NT40 },
    { "nt3-4/RDCTOUCH.SYS", SETUP_TOUCH_IMAGE_B, CMP_HOSTED, OS_NT31, OS_NT40 },
    { "nt3-4/RDCUPAD.SYS", SETUP_PAD_IMAGE, CMP_PAD, OS_NT31, OS_NT40 },
    { "nt3-4/RDCUPAD.SYS", SETUP_PAD_IMAGE_B, CMP_PAD, OS_NT31, OS_NT40 },
    { "nt3-4/RDCUPJOY.DLL", SETUP_PAD_LIBRARY, CMP_PAD, OS_NT31, OS_NT40 },
    { "nt3-4/RDCUPJOY.DLL", SETUP_PAD_LIBRARY_B, CMP_PAD, OS_NT31, OS_NT40 },
    { "nt3-4/RDCUTPAD.SYS", SETUP_TPAD_IMAGE, CMP_TOUCHPAD, OS_NT31, OS_NT40 },
    { "nt3-4/RDCUTPAD.SYS", SETUP_TPAD_IMAGE_B, CMP_TOUCHPAD, OS_NT31, OS_NT40 }
};

static void clear(void *data, unsigned size)
{
    unsigned char *p = data;
    while (size--)
        *p++ = 0;
}

static unsigned text_length(const char *s, unsigned limit)
{
    unsigned length = 0;
    while (length < limit && s[length])
        ++length;
    return length;
}

static char fold(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

static int same_text(const char *a, const char *b)
{
    while (*a && fold(*a) == fold(*b)) {
        ++a;
        ++b;
    }
    return fold(*a) == fold(*b);
}

static int starts_with(const char *text, const char *prefix)
{
    while (*prefix && fold(*text) == fold(*prefix)) {
        ++prefix;
        ++text;
    }
    return !*prefix;
}

static int missing_path(DWORD error);

static int same_bytes(const void *a, const void *b, unsigned size)
{
    const unsigned char *left = a, *right = b;
    while (size--)
        if (*left++ != *right++)
            return 0;
    return 1;
}

static void copy(char *to, const char *from)
{
    while ((*to++ = *from++) != 0)
        ;
}

static struct setup_object object(enum setup_kind kind, const char *name, const char *value)
{
    struct setup_object o;
    clear(&o, sizeof(o));
    o.kind = kind;
    copy(o.name, name);
    copy(o.value, value);
    return o;
}

static int same_object(const struct setup_object *a, const struct setup_object *b)
{
    return a->kind == b->kind && same_text(a->name, b->name) && same_text(a->value, b->value);
}

static int dword(const struct setup_snapshot *s, unsigned long *value)
{
    unsigned i;
    *value = 0;
    if (s->presence != STATE_PRESENT || s->type != SETUP_DWORD || s->length != 4)
        return 0;
    for (i = 0; i < 4; ++i)
        *value |= (unsigned long)s->bytes[i] << (i * 8);
    return 1;
}

static void access_facts(const struct real_system *r, struct setup_system *s)
{
    typedef BOOL (WINAPI *token_query)(HANDLE, TOKEN_INFORMATION_CLASS, LPVOID, DWORD, PDWORD);
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    const int vista = r->os_major >= 6;
    HANDLE token;
    PSID admins;
    DWORD size = 0, i, elevated, virtualized;
    TOKEN_GROUPS *groups = 0;
    token_query query = GetTokenInformation;

    /* An unqueried modern token fails closed for both callers of the core. */
    s->virtualized = vista;
    if (vista)
        query = (token_query)real_resolve("advapi32.dll", "GetTokenInformation", OS_NT31);
    if (!query || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return;
    if (vista) {
        /* TOKEN_INFORMATION_CLASS values used by the Vista SDK. */
        if (!query(token, (TOKEN_INFORMATION_CLASS)20, &elevated, sizeof(elevated), &size) ||
            size != sizeof(elevated) ||
            !query(token, (TOKEN_INFORMATION_CLASS)24, &virtualized, sizeof(virtualized), &size) ||
            size != sizeof(virtualized))
            goto done;
        s->elevated = elevated != 0;
        s->virtualized = virtualized != 0;
        if (!s->elevated || s->virtualized)
            goto done;
    }
    size = 0;
    if (query(token, TokenGroups, 0, 0, &size) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || !size)
        goto done;
    groups = VirtualAlloc(0, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (groups && query(token, TokenGroups, groups, size, &size) &&
        AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admins)) {
        for (i = 0; i < groups->GroupCount; ++i)
            if ((groups->Groups[i].Attributes & SE_GROUP_ENABLED) &&
                EqualSid(groups->Groups[i].Sid, admins)) {
                s->administrator = 1;
                break;
            }
        FreeSid(admins);
    }
    if (!vista)
        s->elevated = s->administrator;
done:
    if (groups)
        VirtualFree(groups, 0, MEM_RELEASE);
    CloseHandle(token);
}

int real_setup_access(const struct real_system *r, struct setup_system *s)
{
    SYSTEM_INFO system;
    if (r->fact_access)
        r->fact_access((void *)r, s);
    else {
        GetSystemInfo(&system);
        /* A 32-bit process on x64 is told that the processor is an x86. */
        s->native_view = (r->arch == ARCH_X86 &&
                          system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL) ||
                         (r->arch == ARCH_AMD64 && system.wProcessorArchitecture == 9);
        access_facts(r, s);
    }
    return s->administrator && s->native_view && !s->virtualized && s->elevated;
}

static int facts_family(const struct real_system *r)
{
    return r->family == SETUP_NT34 && r->os >= OS_NT31 && r->os <= OS_NT40;
}

static setup_read reader(const struct setup_ports *p, enum setup_kind kind)
{
    switch (kind) {
    case OBJ_VALUE:
    case OBJ_KEY:
    case OBJ_SUBTREE: return p->registry.read;
    case OBJ_SERVICE:
    case OBJ_START: return p->services.configuration;
    case OBJ_FILE: return p->files.inspect;
    case OBJ_DEFERRED: return p->files.read_deferred;
    case OBJ_SHELL: return p->shell.read;
    case OBJ_PACKAGE: return p->inf.inspect;
    case OBJ_DEVICE: return p->inf.binding;
    default: return 0;
    }
}

static enum setup_status read_live(const struct setup_ports *p, const struct setup_object *o,
                                   struct setup_snapshot *s)
{
    setup_read read = reader(p, o->kind);
    enum setup_status status;
    clear(s, sizeof(*s));
    if (!read)
        return PORT_FAILURE;
    status = read(p->context, o, s);
    if (status == PORT_NO_CHANGE) {
        clear(s, sizeof(*s));
        s->presence = STATE_ABSENT;
        return PORT_OK;
    }
    if (status == PORT_OK && s->length <= SETUP_DATA &&
        (s->presence == STATE_PRESENT || s->presence == STATE_ABSENT))
        return PORT_OK;
    clear(s, sizeof(*s));
    return status == PORT_OK ? PORT_FAILURE : status;
}

static struct setup_entry *add(struct setup_system *s, struct setup_entry *entries,
                               const struct setup_object *o)
{
    struct setup_entry *e;
    unsigned i;
    for (i = 0; i < s->entry_count; ++i)
        if (same_object(&entries[i].object, o))
            return &entries[i];
    if (s->entry_count == SETUP_LIMIT) {
        s->inventory_complete = 0;
        return 0;
    }
    e = &entries[s->entry_count++];
    clear(e, sizeof(*e));
    e->object = *o;
    return e;
}

static enum setup_presence observe(struct setup_system *s, struct setup_entry *entries,
                                   const struct setup_ports *p, enum setup_kind kind,
                                   const char *name, const char *value)
{
    struct setup_object o = object(kind, name, value);
    struct setup_entry *e = add(s, entries, &o);
    if (!e)
        return STATE_UNKNOWN;
    read_live(p, &o, &e->live);
    return e->live.presence;
}

#ifndef SETUP_INF_ENGINE
/* RDCSMB.SYS marks its TrackPoint commands in a volatile key of its own
 * (nt/rdcf03.c), with the one value Quiet. The key goes with the service key
 * at a removal. */
static int own_mark(const struct setup_entry *item, const char *key)
{
    if (!same_text(key, "Services\\RDCSMB\\Parameters") ||
        !same_text(item->object.name, "Services\\RDCSMB\\Parameters\\F03Quiet"))
        return 0;
    return item->object.kind == OBJ_SUBTREE ||
           (item->object.kind == OBJ_VALUE && same_text(item->object.value, "Quiet") &&
            item->live.type == REG_DWORD && item->live.length == 4);
}
#endif

static void enumerate_values(struct setup_system *s, struct setup_entry *entries,
                             const struct setup_ports *p, const char *key, int calibration)
{
    struct setup_object o = object(OBJ_SUBTREE, key, "");
    struct setup_entry item, *e;
    enum setup_status status;
    char path[SETUP_NAME];
    unsigned i, j;
    if (p->registry.enumerate)
        for (i = 0; i <= SETUP_LIMIT; ++i) {
            clear(&item, sizeof(item));
            status = p->registry.enumerate(p->context, &o, i, &item);
            if (status == PORT_NO_CHANGE)
                return;
            if (status != PORT_OK ||
                text_length(item.object.name, sizeof(item.object.name)) >= sizeof(item.object.name) ||
                text_length(item.object.value, sizeof(item.object.value)) >= sizeof(item.object.value) ||
                item.live.presence != STATE_PRESENT || item.live.length > SETUP_DATA)
                break;
#ifndef SETUP_INF_ENGINE
            if (own_mark(&item, key))
                continue;
            /* A value in a subkey that is not a calibration: the subkey's own
             * entry stops the removal of that driver, by its name. One that
             * does not belong in RDCSMB's mark needs an entry of its own. */
            if (calibration && item.object.kind == OBJ_VALUE && starts_with(item.object.name, key) &&
                item.object.name[text_length(key, SETUP_NAME)] == '\\' &&
                !setup_calibration_peer(item.object.name, key, key, path)) {
                if (!same_text(item.object.name, "Services\\RDCSMB\\Parameters\\F03Quiet"))
                    continue;
            } else
#endif
            if (calibration && item.object.kind == OBJ_SUBTREE &&
                starts_with(item.object.name, key)) {
                const char *suffix = item.object.name + text_length(key, SETUP_NAME);
                if (same_text(suffix, "\\Calibration"))
                    continue;
                if (setup_calibration_peer(item.object.name, key, key, path)) {
                    for (j = 0; j < s->entry_count; ++j)
                        if (entries[j].object.kind == OBJ_VALUE &&
                            (entries[j].flags & (ENTRY_OWNED | ENTRY_CALIBRATION)) ==
                            (ENTRY_OWNED | ENTRY_CALIBRATION) &&
                            same_text(entries[j].object.name, item.object.name))
                            break;
                    if (j < s->entry_count)
                        continue;
                }
                /* An unowned subtree can prevent safe service retirement. */
            } else if (item.object.kind != OBJ_VALUE ||
                       (!same_text(item.object.name, key) &&
                        !(calibration && setup_calibration_peer(item.object.name, key, key, path)))) {
                break;
            }
            e = add(s, entries, &item.object);
            if (!e)
                break;
            if (e->live.presence == STATE_UNKNOWN ||
                !same_text(item.object.name, "Services\\RDCHIDI\\Parameters") ||
                !same_text(item.object.value, "DisableKeyboard"))
                e->live = item.live;
        }
    s->inventory_complete = 0;
}

static enum setup_status inspect_facts(void *ctx, struct setup_system *s)
{
    (void)ctx;
    *s = *state.inspection;
    return PORT_OK;
}

static enum setup_status source_record(const struct setup_ports *ports,
                                       struct source_record *record, int write)
{
    unsigned offset, part, n;
    unsigned char *bytes = (unsigned char *)record;
    if (!ports->files.read_private || (write && !ports->files.write_private))
        return PORT_FAILURE;
    for (offset = 0, part = 0; offset < sizeof(*record); offset += n, ++part) {
        struct setup_object o = object(OBJ_FILE, "SOURCE0", "");
        struct setup_snapshot snap;
        enum setup_status status;
        o.name[6] = (char)('0' + part);
        n = sizeof(*record) - offset;
        if (n > SETUP_DATA)
            n = SETUP_DATA;
        if (write) {
            unsigned i;
            clear(&snap, sizeof(snap));
            snap.presence = STATE_PRESENT;
            snap.type = SETUP_BACKUP;
            snap.length = n;
            for (i = 0; i < n; ++i)
                snap.bytes[i] = bytes[offset + i];
            status = ports->files.write_private(ports->context, &o, &snap);
            if (status != PORT_OK)
                return status;
        }
        status = ports->files.read_private(ports->context, &o, &snap);
        if (status != PORT_OK)
            return status;
        if (snap.presence != STATE_PRESENT || snap.type != SETUP_BACKUP || snap.length != n)
            return PORT_CONFLICT;
        if (write) {
            if (!same_bytes(bytes + offset, snap.bytes, n))
                return PORT_CONFLICT;
        } else {
            unsigned i;
            for (i = 0; i < n; ++i)
                bytes[offset + i] = snap.bytes[i];
        }
    }
    return PORT_OK;
}

static void recover_source(struct real_system *r, const struct setup_ports *ports,
                           const struct setup_plan *plan, struct setup_system *s,
                           struct setup_entry *sources)
{
    struct source_record record;
    unsigned n, i;
    if (!plan->source || !plan->manifest ||
        source_record(ports, &record, 0) != PORT_OK)
        return;
    n = text_length(record.directory, SETUP_ROOT);
    if (record.version != 1 || record.source != plan->source ||
        record.manifest != plan->manifest || n < 4 || n == SETUP_ROOT ||
        fold(record.directory[0]) < 'a' || fold(record.directory[0]) > 'z' ||
        record.directory[1] != ':' || record.directory[2] != '\\')
        return;
    for (i = 3; i < n; ++i) {
        char c = record.directory[i];
        if (c < ' ' || c > '~' || c == ':' || c == '/' ||
            (c == '.' && (i == 3 || record.directory[i - 1] == '\\') &&
             (i + 1 == n || record.directory[i + 1] == '.' ||
              record.directory[i + 1] == '\\')))
            return;
    }
    copy(r->package_dir, record.directory);
    package_facts(r, ports, &plan->request, s, sources);
    if (s->source_ok && s->source == plan->source && s->manifest == plan->manifest &&
        same_bytes(state.manifest_digest, record.digest, sizeof(record.digest)))
        return;
    copy(r->package_dir, state.launch_dir);
    state.source_valid = s->source_ok = s->prompt_free = 0;
    s->source = s->manifest = s->source_count = 0;
}

static void hidi_saved_plan(struct real_system *, const struct setup_saved_plan *);

static enum setup_status write_store(void *ctx, enum setup_store slot, const void *data,
                                     unsigned size)
{
    struct real_system *r = ctx;
    if (slot == STORE_PLAN && size == sizeof(struct setup_saved_plan)) {
        const struct setup_saved_plan *saved = data;
        if (saved->plan.source && saved->plan.manifest) {
            struct source_record record;
            unsigned i;
            enum setup_status status;
            if (!state.source_valid)
                return PORT_CONFLICT;
            clear(&record, sizeof(record));
            record.version = 1;
            record.source = saved->plan.source;
            record.manifest = saved->plan.manifest;
            copy(record.directory, r->package_dir);
            for (i = 0; i < sizeof(record.digest); ++i)
                record.digest[i] = state.manifest_digest[i];
            /* Publish and verify source evidence before the saved plan
             * can become active. The store lock excludes other setups. */
            status = source_record(state.ports, &record, 1);
            if (status != PORT_OK)
                return status;
        }
        if (r->legacy_hidi_exact)
            hidi_saved_plan(r, saved);
    }
    return state.write_store(ctx, slot, data, size);
}

static int hidi_restarts_owners(const struct setup_step *steps, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i)
        if (steps[i].action == STEP_RESTART &&
            (steps[i].i2c_verify == VERIFY_PLATFORM_I2C ||
             steps[i].inverse_i2c_verify == VERIFY_PLATFORM_I2C))
            return 1;
    return 0;
}

static void hidi_saved_plan(struct real_system *r, const struct setup_saved_plan *plan)
{
    unsigned i, j;
    state.hidi_owner_switch = hidi_restarts_owners(plan->steps, plan->plan.count);
    for (i = 0; i < plan->plan.count; ++i)
        for (j = 0; j < plan->steps[i].related_count; ++j) {
            const struct setup_effect *e = &plan->steps[i].related[j];
            if (e->object.kind == OBJ_KEY && same_text(e->object.name, SETUP_HIDI_KEY) &&
                e->intended.type == SETUP_KEY_CREATION) {
                r->hidi_root_tag = e->intended;
                return;
            }
        }
}

static void record_facts(struct real_system *r, struct setup_system *s,
                         struct setup_entry *entries, struct setup_entry *sources,
                         const struct setup_ports *ports)
{
    struct setup_workspace *w;
    struct setup_apply_port reader_port;
    struct setup_stamp stamp;
    struct setup_result result;
    unsigned i;

    clear(&r->hidi_root_tag, sizeof(r->hidi_root_tag));
    state.hidi_owner_switch = 0;
    s->record_present = s->identity != 0;
    if (!state.apply || !state.apply->read || state.apply->targets != ports) {
        s->previous_control_set = 0;
        s->inventory_complete = 0;
        return;
    }
    w = VirtualAlloc(0, sizeof(*w), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!w) {
        s->previous_control_set = 0;
        s->inventory_complete = 0;
        return;
    }
    /* Reuse the local record validator with the already gathered facts.
     * The outer operation handles peer discovery and writer exclusion. */
    reader_port = *state.apply;
    reader_port.peer_record = NULL;
    reader_port.facts = inspect_facts;
    state.inspection = s;
    result = setup_inspect(&reader_port, w, &stamp);
    state.inspection = 0;
    s->previous_control_set = 0;
    if (result.code == EXIT_REFUSED) {
        if (result.reason == REASON_RECORD)
            s->record_present = 1;
        else
            s->inventory_complete = 0;
    } else {
        s->pending = stamp.sequence != 0;
        s->generation = w->inventory.generation;
        s->record_valid = s->generation != 0;
        s->record_present = (s->record_valid && !w->inventory.removal_marker) ||
                            (s->record_present && !s->pending);
        s->recorded_components = w->inventory.components;
        {
            unsigned i, kept = 0;
            for (i = 0; i < w->inventory.count; ++i)
                if (w->inventory.entries[i].flags & ENTRY_KEPT_COPY)
                    kept |= w->inventory.entries[i].owners;
            s->kept_components = kept & w->inventory.components & ~(unsigned)CMP_COMMON;
        }
        s->record_control_set = w->inventory.control_set;
        s->record_identity = w->inventory.identity;
        s->handback_verified = w->inventory.handback_verified;
        s->previous_control_set = w->facts.previous_control_set;
        if (s->pending)
            recover_source(r, ports, &w->saved.plan, s, sources);
        if (s->record_valid) {
            s->record_root = s->root;
            s->entry_count = w->inventory.count;
            for (i = 0; i < s->entry_count; ++i) {
                const struct setup_entry *entry = &w->inventory.entries[i];
                if (r->legacy_hidi_exact && entry->object.kind == OBJ_KEY &&
                    same_text(entry->object.name, SETUP_HIDI_KEY) &&
                    (entry->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
                    entry->owners == CMP_HIDI)
                    r->hidi_root_tag = entry->installed;
                entries[i] = *entry;
                entries[i].flags &= ~(ENTRY_LOADED | ENTRY_DIAG_WRITER | ENTRY_REPLACEABLE);
                /* Legacy owner facts refresh the platform client Start. */
                if (r->family != SETUP_NT34 || entries[i].object.kind != OBJ_START ||
                    !same_text(entries[i].object.name, "plathidi"))
                    read_live(ports, &entries[i].object, &entries[i].live);
            }
        }
    }
    if (s->pending && r->legacy_hidi_exact)
        hidi_saved_plan(r, &w->saved);
    VirtualFree(w, 0, MEM_RELEASE);
}

static HANDLE open_source(const char *path)
{
    DWORD attr = GetFileAttributesA(path);
    if (attr == (DWORD)-1 || (attr & (FILE_ATTRIBUTE_DIRECTORY | REPARSE_ATTRIBUTE)))
        return INVALID_HANDLE_VALUE;
    return CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
                       FILE_FLAG_SEQUENTIAL_SCAN, 0);
}

static int file_digest(const char *path, unsigned char *digest)
{
    HANDLE file = open_source(path);
    struct fact_hash hash;
    unsigned char buffer[4096];
    DWORD size;
    BOOL ok;
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    hash_begin(&hash);
    while ((ok = ReadFile(file, buffer, sizeof(buffer), &size, 0)) != 0 && size)
        hash_add(&hash, buffer, size);
    CloseHandle(file);
    if (ok)
        hash_end(&hash, digest);
    return ok != 0;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

static int manifest_row(char *line, unsigned length, unsigned char *expected)
{
    unsigned i;
    if (length < 68 || line[length - 1] != '\r' || line[64] != ' ' || line[65] != ' ')
        return 0;
    for (i = 0; i < 32; ++i) {
        int hi = hex_digit(line[2 * i]), lo = hex_digit(line[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return 0;
        expected[i] = (unsigned char)(hi * 16 + lo);
    }
    line[length - 1] = 0;
    return 1;
}

static int package_path(char *path, const char *root, const char *relative)
{
    unsigned n = text_length(root, SETUP_ROOT);
    if (n + 1 + text_length(relative, SETUP_ROOT) >= SETUP_ROOT)
        return 0;
    copy(path, root);
    path[n++] = '\\';
    while (*relative) {
        path[n++] = *relative == '/' ? '\\' : *relative;
        ++relative;
    }
    path[n] = 0;
    return 1;
}

static unsigned long digest_id(const unsigned char *digest)
{
    unsigned long id = 0;
    unsigned i;
    for (i = 0; i < 32; ++i)
        id = id * 33UL + digest[i];
    return id ? id : 1;
}

static int source_row(const struct real_system *r, const struct setup_ports *p,
                      const char *root, unsigned index, const unsigned char *expected,
                      struct setup_entry *sources, unsigned *count)
{
    char path[SETUP_ROOT];
    unsigned char actual[32];
    struct setup_entry *e;
    if (!package_path(path, root, payloads[index].row) ||
        !file_digest(path, actual) || !same_bytes(actual, expected, sizeof(actual)))
        return 0;
    if (r->source_snapshot) {
        e = &sources[*count];
        clear(e, sizeof(*e));
        e->object = object(OBJ_FILE, payloads[index].target, "");
        if (r->source_snapshot(p->context, &e->object, path, actual, &e->live) != PORT_OK ||
            e->live.presence != STATE_PRESENT || e->live.type != SETUP_BACKUP ||
            !e->live.length || e->live.length > SETUP_DATA)
            return 0;
        ++*count;
    }
    return 1;
}

static void package_facts(const struct real_system *r, const struct setup_ports *p,
                          const struct setup_request *request, struct setup_system *s,
                          struct setup_entry *sources)
{
    char root[SETUP_ROOT], path[SETUP_ROOT], line[SETUP_ROOT + 68];
    unsigned used = 0, total = 0, required = 0, common = 0, seen = 0, left = 0, selected, i, j;
    unsigned char buffer[4096], digest[32], expected[32];
    struct fact_hash hash;
    HANDLE file;
    DWORD size;
    BOOL ok;
    if (r->family != SETUP_NT34 || !request || request->operation == SETUP_UNINSTALL)
        return;
    i = text_length(r->package_dir, SETUP_ROOT);
    if (i == SETUP_ROOT)
        return;
    while (i && r->package_dir[i - 1] != '\\')
        --i;
    if (i < 3 || !same_text(r->package_dir + i, "nt3-4"))
        return;
    copy(root, r->package_dir);
    root[i - 1] = 0;
    if (!package_path(path, root, "SHA256.TXT"))
        return;
    file = open_source(path);
    if (file == INVALID_HANDLE_VALUE) {
        copy(s->missing_file, "SHA256.TXT");
        return;
    }
    selected = request->selected;
    if (!selected)
        selected = s->record_valid ? s->recorded_components : CMP_PS2 | CMP_SMB | CMP_HIDI;
    for (i = 0; i < LENGTH(payloads); ++i)
        if (r->os >= payloads[i].min_os && r->os <= payloads[i].max_os &&
            (payloads[i].component & (selected | CMP_COMMON))) {
            required |= 1U << i;
            if (payloads[i].component == CMP_COMMON)
                common |= 1U << i;
        }
    hash_begin(&hash);
    while ((ok = ReadFile(file, buffer, sizeof(buffer), &size, 0)) != 0 && size) {
        hash_add(&hash, buffer, size);
        for (j = 0; j < size; ++j) {
            if (buffer[j] != '\n') {
                if (used == sizeof(line) || !buffer[j] || buffer[j] > 127)
                    goto done;
                line[used++] = (char)buffer[j];
                continue;
            }
            if (!manifest_row(line, used, expected))
                goto done;
            used = 0;
            for (i = 0; i < LENGTH(payloads); ++i)
                if ((required & (1U << i)) && same_text(line + 66, payloads[i].row)) {
                    if ((seen | left) & (1U << i))
                        goto done;
                    if (source_row(r, p, root, i, expected, sources, &total))
                        seen |= 1U << i;
                    else if (common & (1U << i)) {
                        copy(s->missing_file, payloads[i].row);
                        goto done;
                    } else
                        left |= 1U << i;
                }
        }
    }
    /* A driver whose file is missing or changed is left out by the plan. */
    if (ok && !used && required && (seen & common) == common) {
        hash_end(&hash, digest);
        for (i = 0; i < sizeof(digest); ++i)
            state.manifest_digest[i] = digest[i];
        state.source_valid = r->source_snapshot && p->files.read_private &&
                             p->files.write_private;
        s->manifest = digest_id(digest);
        hash_begin(&hash);
        hash_add(&hash, digest, sizeof(digest));
        hash_add(&hash, root, text_length(root, SETUP_ROOT));
        hash_end(&hash, digest);
        s->source = digest_id(digest);
        s->source_count = total;
        s->source_ok = s->prompt_free = state.source_valid;
    }
done:
    CloseHandle(file);
    if (s->source_ok || s->missing_file[0])
        return;
    /* A needed file the list leaves out, else the list itself. */
    for (i = 0; i < LENGTH(payloads); ++i)
        if ((common & ~seen) & (1U << i)) {
            copy(s->missing_file, payloads[i].row);
            return;
        }
    copy(s->missing_file, "SHA256.TXT");
}

static int group_order(const struct setup_snapshot *list)
{
    unsigned at = 0, end, base = 0, pointer = 0;
    if (list->presence == STATE_PRESENT && list->type == SETUP_GROUP_ORDER)
        return list->length == 33 && list->bytes[0] == 1;
    if (list->presence != STATE_PRESENT || list->type != SETUP_MULTI_SZ ||
        list->length < 2 || list->bytes[list->length - 1] || list->bytes[list->length - 2])
        return 0;
    while (at + 1 < list->length && list->bytes[at]) {
        const char *name = (const char *)list->bytes + at;
        end = at + text_length(name, list->length - at);
        if (end >= list->length - 1)
            return 0;
        if (same_text(name, "Base")) {
            if (base)
                return 0;
            base = at + 1;
        } else if (same_text(name, "Pointer Port")) {
            if (pointer)
                return 0;
            pointer = at + 1;
        }
        at = end + 1;
    }
    return at == list->length - 1 && base && pointer && base < pointer;
}

static int enabled(const struct setup_snapshot *start)
{
    unsigned long value;
    return dword(start, &value) && value <= 3;
}

/* The file port observes canonical names relative to SystemRoot. */
static const char *root_relative(const struct setup_system *s, const char *image)
{
    unsigned root = text_length(s->root, SETUP_ROOT);
    if (starts_with(image, "\\SystemRoot\\"))
        image += sizeof("\\SystemRoot\\") - 1;
    else if (starts_with(image, "%SystemRoot%\\"))
        image += sizeof("%SystemRoot%\\") - 1;
    else if (root && root < SETUP_ROOT && starts_with(image, s->root) && image[root] == '\\')
        image += root + 1;
    if (!*image || *image == '\\' || image[1] == ':' ||
        text_length(image, SETUP_NAME) == SETUP_NAME)
        return 0;
    return image;
}

static int bus_image_present(struct setup_system *s, struct setup_entry *entries,
                             const struct setup_ports *p, const struct setup_snapshot *config,
                             const struct setup_snapshot *start)
{
    struct real_service_data service;
    const char *image;
    unsigned long value;
    if (!real_decode_service(config, &service) ||
        !dword(start, &value) || value > 1 || service.start != value ||
        service.type != SERVICE_KERNEL_DRIVER || !same_text(service.group, "Base"))
        return 0;
    image = root_relative(s, service.image);
    return image && observe(s, entries, p, OBJ_FILE, image, "") == STATE_PRESENT;
}

static int i2c_client_stood_down(const struct setup_snapshot *config,
                                 const struct setup_snapshot *start, int absent, int stopped)
{
    struct real_service_data service;
    unsigned long value;
    if (absent)
        return config->presence == STATE_ABSENT && start->presence == STATE_ABSENT;
    return stopped && real_decode_service(config, &service) && service.start == SERVICE_DISABLED &&
           dword(start, &value) && value == SERVICE_DISABLED;
}

static int same_snapshot(const struct setup_snapshot *, const struct setup_snapshot *);

static int as_recorded(const struct setup_entry *e)
{
    return e && (e->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
           e->live.presence == STATE_PRESENT && same_snapshot(&e->live, &e->installed);
}

/* Record 0019 section 4: with a record of the platform's own Setup, its
 * files are neither changed nor removed. */
static int platform_setup(const struct real_system *r, const struct setup_ports *p)
{
    struct setup_object scope = object(OBJ_KEY, SETUP_PROVIDER_KEY, "");
    char name[SETUP_NAME];
    return !r->fact_subkey ||
           r->fact_subkey(p->context, &scope, 0, name, sizeof(name)) != PORT_NO_CHANGE;
}

static void owner_facts(struct setup_system *s, struct setup_entry *entries,
                        const struct setup_ports *p)
{
    static const char * const services[] = {
        "platnt", "plati2c", "platps2", "platsmb", "plathidi", "i8042prt", "Kbdclass", "Mouclass"
    };
    struct setup_snapshot config[LENGTH(services)], start[LENGTH(services)], order, live;
    unsigned long running = 0, known = 0, absent = 0, status;
    struct setup_object o;
    struct setup_entry *client = NULL, *bus = NULL;
    struct setup_object bus_file = object(OBJ_FILE, SETUP_BUS_IMAGE, "");
    struct real_service_data service;
    static const struct {
        unsigned service, components;
        const char *image;
    } old_input[] = {
        {0, CMP_PS2 | CMP_SMB | CMP_HIDI, "System32\\Drivers\\platnt.sys"},
        {2, CMP_PS2, "System32\\Drivers\\platps2.sys"},
        {3, CMP_SMB, "System32\\Drivers\\platsmb.sys"},
        {4, CMP_HIDI, "System32\\Drivers\\plathidi.sys"}
    };
    unsigned i;
    for (i = 0; i < LENGTH(services); ++i) {
        o = object(OBJ_SERVICE, services[i], "");
        read_live(p, &o, &config[i]);
        clear(&live, sizeof(live));
        if (p->services.live && p->services.live(p->context, &o, &live) == PORT_OK) {
            if (live.presence == STATE_ABSENT) {
                absent |= 1UL << i;
                known |= 1UL << i;
            } else if (dword(&live, &status) && status == SERVICE_STOPPED)
                known |= 1UL << i;
            else if (dword(&live, &status) && status == SERVICE_RUNNING) {
                known |= 1UL << i;
                running |= 1UL << i;
            }
        }
        if (i == 1)
            s->i2c_bus_live = live;
        else if (i == 4)
            s->i2c_client_live = live;
        {
            struct setup_entry *e = add(s, entries, &o);
            if (e)
                e->live = config[i];
            if (i == 1)
                bus = e;
        }
        o.kind = OBJ_START;
        read_live(p, &o, &start[i]);
        {
            struct setup_entry *e = add(s, entries, &o);
            if (e)
                e->live = start[i];
            if (i == 4)
                client = e;
        }
    }
    for (i = 0; i < LENGTH(old_input); ++i) {
        unsigned index = old_input[i].service;
        enum setup_presence image = observe(s, entries, p, OBJ_FILE, old_input[i].image, "");
        if (config[index].presence == STATE_PRESENT || start[index].presence == STATE_PRESENT ||
            ((known & ~absent) & (1UL << index)) || image == STATE_PRESENT) {
            s->old_platform_input |= old_input[i].components;
            if (index == 0)
                s->old_platform_combined = 1;
        }
    }
    s->platnt_absent = config[0].presence == STATE_ABSENT && start[0].presence == STATE_ABSENT &&
                       (absent & 1UL);
    s->platform_clear = s->platnt_absent;
    s->platform_ports = enabled(&start[2]) || (running & (1UL << 2));
    if (!(known & (1UL << 2)) || start[2].presence == STATE_UNKNOWN ||
        config[2].presence == STATE_UNKNOWN)
        s->competing |= CMP_PS2;
    if (!(known & (1UL << 3)) || start[3].presence == STATE_UNKNOWN ||
        config[3].presence == STATE_UNKNOWN)
        s->competing |= CMP_SMB;
    if (!(known & (1UL << 4)) || start[4].presence == STATE_UNKNOWN ||
        config[4].presence == STATE_UNKNOWN)
        s->competing |= CMP_HIDI;
    /* Without a pointer port Mouclass has nothing to serve and may stop. */
    s->stock_ports = (running & 0x60UL) == 0x60UL &&
                     enabled(&start[5]) && enabled(&start[6]) && enabled(&start[7]);
    o = object(OBJ_VALUE, "Control\\ServiceGroupOrder", "List");
    read_live(p, &o, &order);
    {
        struct setup_entry *e = add(s, entries, &o);
        if (e)
            e->live = order;
    }
    s->base_before_pointer = group_order(&order);
    s->i2c_bus_ready = s->platnt_absent && s->base_before_pointer &&
                       (running & (1UL << 1)) &&
                       bus_image_present(s, entries, p, &config[1], &start[1]);
    s->i2c_bus_staged = s->platnt_absent && s->base_before_pointer &&
                        ((known & ~running) & (1UL << 1)) &&
                        bus_image_present(s, entries, p, &config[1], &start[1]);
    s->i2c_bus_offer = s->os >= OS_NT31 && s->os <= OS_NT40 && s->platnt_absent &&
                       s->base_before_pointer && !s->platform_setup && bus &&
                       (((absent & (1UL << 1)) && config[1].presence == STATE_ABSENT &&
                         start[1].presence == STATE_ABSENT) ||
                        (as_recorded(bus) && as_recorded(add(s, entries, &bus_file))));
    s->i2c_owner_clear = i2c_client_stood_down(&config[4], &start[4], (absent & (1UL << 4)) != 0,
                                              ((known & ~running) & (1UL << 4)) != 0);
    s->i2c_client_released = s->i2c_owner_clear;
    if (client && (known & (1UL << 4))) {
        if ((client->flags & ENTRY_OWNED) && (client->owners & CMP_HIDI)) {
            s->takeover |= CMP_HIDI;
            if (!(client->flags & ENTRY_SHARED) &&
                enabled(&client->original) &&
                same_snapshot(&client->live, &client->installed))
                s->handback_ready |= CMP_HIDI;
        } else if (!(absent & (1UL << 4)) && enabled(&start[4]) &&
                   real_decode_service(&config[4], &service) &&
                   service.start == start[4].bytes[0] &&
                   service.type == SERVICE_KERNEL_DRIVER) {
            s->takeover |= CMP_HIDI;
            s->handback_ready |= CMP_HIDI;
        }
    }
    if (s->i2c_bus_ready || s->i2c_bus_offer || s->i2c_bus_staged) {
        struct setup_snapshot keyboard;
        unsigned long disabled;
        s->i2c_input = object(OBJ_DEVICE, "PLATI2C\\HID", "");
        o = object(OBJ_VALUE, "Services\\RDCHIDI\\Parameters", "DisableKeyboard");
        read_live(p, &o, &keyboard);
        {
            struct setup_entry *e = add(s, entries, &o);
            if (e)
                e->live = keyboard;
        }
        /* Legacy RDCHIDI publishes a keyboard port unless explicitly disabled. */
        s->i2c_keyboard = !dword(&keyboard, &disabled) || disabled != 1;
        /* On NT 3.1 a driver that is absent or disabled, with no setting, has
         * no keyboard port now. */
        o = object(OBJ_SERVICE, "RDCHIDI", "");
        read_live(p, &o, &live);
        if (s->os == OS_NT31 && keyboard.presence == STATE_ABSENT &&
            (live.presence == STATE_ABSENT ||
             (real_decode_service(&live, &service) && service.start == SERVICE_DISABLED)))
            s->i2c_keyboard = 0;
        /* The keyboard behind the controller serves the next boot under
         * either driver; within one plan the switch comes first. */
        o = object(OBJ_SERVICE, "RDCPS2", "");
        read_live(p, &o, &live);
        s->independent_input = (running & (1UL << 6)) && enabled(&start[6]) &&
                               (((running & (1UL << 5)) && enabled(&start[5])) ||
                                (real_decode_service(&live, &service) && service.start <= 1));
        s->nt31_i2c_keyboard = s->os == OS_NT31 && s->i2c_keyboard;
    }
}

void real_input_ports(void *ctx, setup_list list, int pointer, struct real_input_ports *out)
{
    const struct setup_object map = object(OBJ_SUBTREE, pointer ?
        "HARDWARE\\DEVICEMAP\\PointerPort" : "HARDWARE\\DEVICEMAP\\KeyboardPort", "");
    struct setup_entry item;
    enum setup_status status;
    char owner[SETUP_DATA + 1];
    unsigned i, k, n;
    clear(out, sizeof(*out));
    for (i = 0; list && i < 64; ++i) {
        clear(&item, sizeof(item));
        status = list(ctx, &map, i, &item);
        /* A map nobody wrote to is an answer: there is no such port. */
        if (status == PORT_NO_CHANGE) {
            out->read = 1;
            return;
        }
        if (status != PORT_OK || item.object.kind != OBJ_VALUE ||
            item.live.presence != STATE_PRESENT || item.live.type != SETUP_SZ ||
            item.live.length > SETUP_DATA)
            return;
        /* The data is the publishing service's registry path, which some
         * port drivers store without the final NUL. */
        for (k = n = 0; k < item.live.length && item.live.bytes[k]; ++k) {
            owner[n++] = (char)item.live.bytes[k];
            if (item.live.bytes[k] == '\\')
                n = 0;
        }
        owner[n] = 0;
        if (!n)
            return;
        if (same_text(owner, "i8042prt"))
            ++out->stock;
        else if (same_text(owner, "RDCPS2"))
            ++out->rdc;
        else if (same_text(owner, "RDCTSER"))
            ++out->serial;
        else if (same_text(owner, "RDCHIDI"))
            ++out->hidi;
        else if (same_text(owner, "RDCSMB"))
            ++out->smb;
        else
            ++out->other;
    }
}

/* RDCTSER, RDCHIDI and RDCSMB from Setup's own record still have their ports
 * when their removal is planned. One registered by hand counts as any other
 * driver. */
int real_ports_shared(const struct real_input_ports *ports, unsigned recorded)
{
    return ports->other || (ports->serial && !(recorded & CMP_SERIAL)) ||
           (ports->hidi && !(recorded & CMP_HIDI)) || (ports->smb && !(recorded & CMP_SMB));
}

static int stock_image(struct setup_system *s, struct setup_entry *entries,
                       const struct setup_ports *p, const char *service, const char *usual)
{
    struct setup_object path = object(OBJ_VALUE, service, "ImagePath");
    struct setup_snapshot value;
    const char *image = usual;
    if (read_live(p, &path, &value) != PORT_OK)
        return 0;
    if (value.presence == STATE_PRESENT) {
        if (!value.length || value.length == SETUP_DATA)
            return 0;
        value.bytes[value.length] = 0;
        image = root_relative(s, (const char *)value.bytes);
    }
    return image && observe(s, entries, p, OBJ_FILE, image, "") == STATE_PRESENT;
}

/* RDCPS2 must drive the controller and publish both ports with the settings
 * it will read: Ps2 on, the two Disable values off, or the value absent. A
 * setting kept from an earlier installation comes back with the driver. */
static int serving_setting(const struct setup_ports *p, const char *name, int on)
{
    static const char *const keys[] = { "Services\\RDCPS2\\Parameters", RETAINED "RDCPS2" };
    struct setup_snapshot value;
    unsigned long number;
    unsigned i;
    for (i = 0; i < LENGTH(keys); ++i) {
        struct setup_object o = object(OBJ_VALUE, keys[i], name);
        if (read_live(p, &o, &value) != PORT_OK ||
            (value.presence != STATE_ABSENT && (!dword(&value, &number) || (number != 0) != on)))
            return 0;
    }
    return 1;
}

static int class_row(const struct setup_ports *p, const char *key)
{
    struct setup_object o = object(OBJ_VALUE, key, "ConnectMultiplePorts");
    struct setup_snapshot value;
    unsigned long number;
    return read_live(p, &o, &value) == PORT_OK &&
           (value.presence == STATE_ABSENT || dword(&value, &number));
}

/* A driver started by hand or by a program is no way back: the next boot
 * would not load it. */
static int boot_start(const struct setup_system *s, const struct setup_entry *entries,
                      const char *service)
{
    struct setup_object start = object(OBJ_START, service, "");
    unsigned long value;
    unsigned i;
    for (i = 0; i < s->entry_count; ++i)
        if (same_object(&entries[i].object, &start))
            return dword(&entries[i].live, &value) && value <= SERVICE_SYSTEM_START;
    return 0;
}

/* RDCHIDI needs the platform's I2C bus driver, and RDCSMB a pad that says
 * it has an SMBus side. Only the running PS/2 driver can ask the pad. */
static void device_facts(struct setup_system *s, const struct setup_ports *p, int i2c_bus)
{
    int smbus = 0;
    /* A removal needs both names also when the pad or the bus is gone. */
    s->smb_input = object(OBJ_DEVICE, "RDCPS2\\Pad", "");
    s->i2c_input = object(OBJ_DEVICE, "PLATI2C\\HID", "");
    if (!i2c_bus)
        s->device_missing |= CMP_HIDI;
    s->smbus_asked = p->pad_smbus && p->pad_smbus(p->context, &smbus) == PORT_OK;
    if (s->smbus_asked && smbus)
        s->device_found |= CMP_SMB;
    else
        s->device_missing |= CMP_SMB;
}

/* Record 0011 section 7.1 on NT 3.1 to 4.0. Before the switch i8042prt must
 * serve the keyboard in this boot. After it, the record decides: removal
 * must stay possible when RDCPS2 did not start. */
/* rdc-usb-windows serves its USB keyboard and mouse through the driver host
 * (its older driver was rdcuusb), and their ports are there only while a
 * device is attached: the class rows are needed while such a driver is
 * installed to start. A start that cannot be read counts as installed; a 1
 * left in place does no harm to a single keyboard. */
static int usb_installed(const struct setup_ports *p)
{
    static const char *const services[] = { "WDMHOST", "rdcuusb" };
    unsigned i;
    for (i = 0; i < sizeof(services) / sizeof(services[0]); ++i) {
        struct setup_object o = object(OBJ_START, services[i], "");
        struct setup_snapshot start;
        if (read_live(p, &o, &start) != PORT_OK || enabled(&start))
            return 1;
    }
    return 0;
}

#ifndef SETUP_INF_ENGINE
/* No PS/2 keyboard port is read: i8042prt may then run for a PS/2 mouse
 * alone. */
int real_ps2_keyboard_gone(const struct real_input_ports *k)
{
    return !k->read || (!k->stock && !k->rdc);
}
#endif

static void ps2_facts(struct setup_system *s, struct setup_entry *entries,
                      const struct setup_ports *p)
{
    struct setup_object start = object(OBJ_START, "i8042prt", "");
    struct real_input_ports keyboard, pointer;
    const struct setup_entry *stock = NULL;
    unsigned i;
    int taken, files, usb;
    s->ps2_refusal = PS2_ADMITTED;
    for (i = 0; i < s->entry_count; ++i)
        if (same_object(&entries[i].object, &start))
            stock = &entries[i];
    taken = stock && (stock->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
            (stock->owners & CMP_PS2) && enabled(&stock->original);
    real_input_ports(p->context, p->registry.enumerate, 0, &keyboard);
    real_input_ports(p->context, p->registry.enumerate, 1, &pointer);
#ifndef SETUP_INF_ENGINE
    /* NT 3.1 takes an I2C keyboard, and lets one go, only beside a PS/2
     * keyboard. */
    if (s->os == OS_NT31 && real_ps2_keyboard_gone(&keyboard))
        s->independent_input = 0;
#endif
    usb = usb_installed(p);
    s->keyboard_shared = usb || real_ports_shared(&keyboard, s->recorded_components);
    s->pointer_shared = usb || real_ports_shared(&pointer, s->recorded_components);
    s->stock_pointer = pointer.read && pointer.stock;
    /* A keyboard port of RDCHIDI is an I2C keyboard, also where its bus
     * cannot be read. */
    if (s->os == OS_NT31 && keyboard.hidi)
        s->nt31_i2c_keyboard = 1;
    /* RDCPS2 sets both class rows when it starts, so Setup records them
     * first and can give them back. With ConnectMultiplePorts 1 the class
     * drivers read every port, on NT 3.1 as on later ones, so a USB or other
     * second keyboard does not stand against RDCPS2. */
    s->keyboard_additional |= CMP_PS2 | CMP_HIDI;
    s->pointer_additional |= CMP_PS2;
    if (s->os > OS_NT31) {
        /* The driver host's pointer port is one more beside the controller's. */
        s->pointer_additional |= CMP_HOSTED | CMP_TOUCHPAD;
    }
    /* RDCSMB and RDCHIDI add a pointer port beside RDCPS2's. */
    s->pointer_additional |= CMP_SMB | CMP_HIDI;
    s->class_safe = class_row(p, "Services\\Kbdclass\\Parameters") &&
                    class_row(p, "Services\\Mouclass\\Parameters");
    if (!s->class_safe)
        s->ps2_refusal = PS2_CLASS_UNREAD;
    if (keyboard.read && pointer.read)
        s->class_restore_safe |= CMP_PS2 | CMP_SMB | CMP_HIDI | CMP_HOSTED | CMP_TOUCHPAD;
    files = stock_image(s, entries, p, "Services\\i8042prt", "System32\\Drivers\\i8042prt.sys");
    files &= stock_image(s, entries, p, "Services\\Kbdclass", "System32\\Drivers\\kbdclass.sys");
    files &= stock_image(s, entries, p, "Services\\Mouclass", "System32\\Drivers\\mouclass.sys");
    s->stock_files = files;
    if (!files)
        s->ps2_refusal = PS2_STOCK_FILES;
    if (taken) {
        s->stock_ports = s->stock_guard = 1;
        return;
    }
    s->stock_guard = serving_setting(p, "Ps2", 1) && serving_setting(p, "DisableKeyboard", 0) &&
                     serving_setting(p, "DisableMouse", 0);
    if (!s->stock_guard)
        s->ps2_refusal = PS2_SETTINGS;
    if (!keyboard.read || !pointer.read)
        s->ps2_refusal = PS2_PORTS_UNREAD;
    else if (!keyboard.stock || !s->stock_ports || !boot_start(s, entries, "i8042prt") ||
             !boot_start(s, entries, "Kbdclass") || !boot_start(s, entries, "Mouclass"))
        s->ps2_refusal = PS2_STOCK_NOT_SERVING;
}

/* Each write between the two owners leaves one of them able to serve the
 * next boot: i8042prt is disabled only behind an enabled RDCPS2, and
 * RDCPS2 changes only while i8042prt is enabled. */
static enum setup_status ps2_guard(const struct setup_ports *p, const struct setup_step *step,
                                   int inverse)
{
    static const struct setup_object stock = { OBJ_START, "i8042prt", "" };
    static const struct setup_object rdc = { OBJ_SERVICE, "RDCPS2", "" };
    static const struct setup_object image = { OBJ_FILE, "System32\\Drivers\\RDCPS2.SYS", "" };
    const struct setup_snapshot *to = inverse ? &step->inverse : &step->intended;
    struct setup_snapshot live, file;
    struct real_service_data service;
    unsigned long start;
    enum setup_status status;
    if (same_object(&step->object, &stock)) {
        if (!dword(to, &start))
            return PORT_CONFLICT;
        if (start <= 3)
            return PORT_OK;
        status = read_live(p, &rdc, &live);
        if (status == PORT_OK)
            status = read_live(p, &image, &file);
        if (status != PORT_OK)
            return status;
        return real_decode_service(&live, &service) && service.start <= 3 &&
               file.presence == STATE_PRESENT ? PORT_OK : PORT_CONFLICT;
    }
    if (!same_object(&step->object, &rdc))
        return PORT_CONFLICT;
    status = read_live(p, &stock, &live);
    if (status != PORT_OK)
        return status;
    return enabled(&live) ? PORT_OK : PORT_CONFLICT;
}

static int driver_loaded(const struct real_system *r, const struct setup_ports *p,
                         const struct setup_object *file)
{
    struct setup_snapshot live, config;
    struct setup_object service;
    unsigned i, at;
    unsigned long status;
    const char *image, *name = same_text(file->name, SETUP_BUS_IMAGE) ? SETUP_BUS_NAME : NULL;
    char full[SETUP_ROOT];
    for (i = 0; !name && i < LENGTH(drivers); ++i)
        if (same_text(file->name, drivers[i].file) ||
            (drivers[i].component == CMP_SERIAL && same_text(file->name, SETUP_TSER_IMAGE_B)))
            name = drivers[i].service;
    if (!name || !p->services.live)
        return 0;
    service = object(OBJ_SERVICE, name, "");
    if (p->services.live(p->context, &service, &live) != PORT_OK ||
        !dword(&live, &status) || status != SERVICE_RUNNING ||
        read_live(p, &service, &config) != PORT_OK ||
        config.presence != STATE_PRESENT || config.type != SETUP_SERVICE_DATA)
        return 0;
    at = 3;
    for (i = 0; i < 2 && at < config.length; ++i)
        at += 1 + text_length((const char *)config.bytes + at, config.length - at);
    if (at >= config.length)
        return 0;
    image = (const char *)config.bytes + at;
    if (text_length(image, config.length - at) == config.length - at)
        return 0;
    if (same_text(image, file->name) ||
        (starts_with(image, "\\SystemRoot\\") &&
         same_text(image + sizeof("\\SystemRoot\\") - 1, file->name)))
        return 1;
    return package_path(full, r->system_root, file->name) && same_text(image, full);
}

/* Record 0011 section 7.6.9: the early-NT serial and hosted touch facts. */
static int touch_route(const struct real_system *r)
{
    return r->family == SETUP_NT34 && r->os >= OS_NT31 && r->os <= OS_NT40;
}

static void set_path(char *out, unsigned long set, const char *tail)
{
    static const char head[] = "ControlSet";
    unsigned n = 0;
    while (head[n]) {
        out[n] = head[n];
        ++n;
    }
    out[n++] = (char)('0' + set / 100);
    out[n++] = (char)('0' + set / 10 % 10);
    out[n++] = (char)('0' + set % 10);
    while (*tail)
        out[n++] = *tail++;
    out[n] = 0;
}

/* Current, Default and LastKnownGood, each read in its own set. */
static unsigned touch_reference_facts(const struct setup_ports *p, int *read)
{
    /* The sets the loader can boot. Failed stays set after a Last Known
     * Good boot but is never booted itself. */
    static const char *const selects[] = { "Current", "Default", "LastKnownGood" };
    struct setup_touch_set sets[4];
    unsigned long numbers[4];
    unsigned count = 0, i, k, route;
    *read = 1;
    for (i = 0; i < LENGTH(selects); ++i) {
        struct setup_object value = object(OBJ_VALUE, "SYSTEM\\Select", selects[i]);
        struct setup_snapshot snapshot;
        unsigned long number;
        if (read_live(p, &value, &snapshot) != PORT_OK) {
            *read = 0;
            continue;
        }
        /* An absent Failed or LastKnownGood names no set; zero is none. */
        if (snapshot.presence == STATE_ABSENT)
            continue;
        if (!dword(&snapshot, &number) || number > 999) {
            *read = 0;
            continue;
        }
        if (!number)
            continue;
        for (k = 0; k < count && numbers[k] != number; ++k)
            ;
        if (k < count)
            continue;
        numbers[count] = number;
        for (route = 0; route < 1 + SETUP_HOSTED_COUNT; ++route) {
            char name[SETUP_NAME];
            struct setup_object o;
            set_path(name, number, "\\");
            copy(name + text_length(name, SETUP_NAME),
                 route ? setup_hosted[route - 1].key : SETUP_TSER_KEY);
            o = object(OBJ_VALUE, name, "Start");
            if (read_live(p, &o, &sets[count].start[route]) != PORT_OK)
                sets[count].start[route].presence = STATE_UNKNOWN;
            o = object(OBJ_VALUE, name, "ImagePath");
            if (read_live(p, &o, &sets[count].path[route]) != PORT_OK)
                sets[count].path[route].presence = STATE_UNKNOWN;
        }
        ++count;
    }
    if (!count)
        *read = 0;
    return setup_touch_references(sets, count, read);
}

static int host_image(struct setup_system *s, struct setup_entry *entries,
                      const struct setup_ports *p, const struct setup_snapshot *config)
{
    struct real_service_data host;
    const char *image;
    enum setup_presence seen;
    unsigned root = text_length(s->root, SETUP_ROOT);
    if (!real_decode_service(config, &host) || host.start > 3)
        return 0;
    image = host.image;
    if (starts_with(image, "\\SystemRoot\\"))
        image += sizeof("\\SystemRoot\\") - 1;
    else if (root && root < SETUP_ROOT && starts_with(image, s->root) && image[root] == '\\')
        image += root + 1;
    if (!*image || *image == '\\' || image[1] == ':' ||
        text_length(image, SETUP_NAME) == SETUP_NAME)
        return 0;
    seen = observe(s, entries, p, OBJ_FILE, image, "");
    return seen == STATE_PRESENT;
}

/* The capability hosted touch waits for, read from the host's own service:
 * it starts with the system in a load order group before both input class
 * groups. Neither the host's version nor who set it matters. */
static int host_early(const struct real_system *r, const struct setup_ports *p,
                      const struct setup_snapshot *config)
{
    struct real_service_data host;
    int early = 0;
    return real_decode_service(config, &host) && host.start <= 1 && *host.group &&
           r->fact_group_early && r->fact_group_early(p->context, host.group, &early) == PORT_OK &&
           early;
}

/* The host keeps a key for each device it has started. The components of the
 * hosted table that have one. */
static unsigned hosted_device(const struct real_system *r, const struct setup_system *s,
                              const struct setup_ports *p)
{
    struct setup_object devices = object(OBJ_KEY, SETUP_TOUCH_HOST "\\Devices", "");
    char name[SETUP_NAME];
    unsigned i, k, found = 0;
    for (i = 0; r->fact_subkey && i < 1024; ++i) {
        enum setup_status status = r->fact_subkey(p->context, &devices, i, name, sizeof(name));
        if (status == PORT_NO_CHANGE)
            break;
        /* A name too long for the buffer is another device's. */
        for (k = 0; status == PORT_OK && k < SETUP_HOSTED_COUNT; ++k)
            if (setup_hosted_device(s, &setup_hosted[k], name))
                found |= setup_hosted[k].component;
    }
    return found;
}

/* Every other Drivers entry's HardwareIds against the shipped IDs. */
static void host_claims(struct real_system *r, struct setup_system *s, const struct setup_ports *p)
{
    struct setup_object drivers_key = object(OBJ_KEY, SETUP_TOUCH_HOST "\\Drivers", "");
    char name[SETUP_NAME];
    unsigned i;
    s->hosted_claims_known = 1;
    for (i = 0; i < 64; ++i) {
        enum setup_status status = r->fact_subkey ?
            r->fact_subkey(p->context, &drivers_key, i, name, sizeof(name)) : PORT_FAILURE;
        struct setup_object ids;
        unsigned k;
        int claimed;
        if (status == PORT_NO_CHANGE)
            return;
        if (status != PORT_OK ||
            text_length(drivers_key.name, SETUP_NAME) + 1 + text_length(name, SETUP_NAME) >= SETUP_NAME)
            break;
        ids = object(OBJ_VALUE, drivers_key.name, "HardwareIds");
        ids.name[text_length(ids.name, SETUP_NAME)] = '\\';
        copy(ids.name + text_length(drivers_key.name, SETUP_NAME) + 1, name);
        for (k = 0; k < SETUP_HOSTED_COUNT; ++k) {
            if (same_text(name, setup_hosted[k].name))
                continue;
            if (!r->fact_id_list ||
                r->fact_id_list(p->context, &ids, setup_hosted[k].lists, s, &claimed) != PORT_OK)
                break;
            if (claimed && !s->hosted_claim[k].name[0]) {
                s->hosted_claim[k] = ids;
                s->hosted_claim[k].kind = OBJ_KEY;
                s->hosted_claim[k].value[0] = 0;
            }
        }
        if (k < SETUP_HOSTED_COUNT)
            break;
    }
    s->hosted_claims_known = 0;
}

/* WDMHOST Start 0 to 3 with its image and Drivers key, HIDCLASS.SYS, and
 * the claims. */
static void hosted_facts(struct real_system *r, struct setup_system *s,
                         struct setup_entry *entries, const struct setup_ports *p)
{
    struct setup_object host = object(OBJ_SERVICE, "WDMHOST", "");
    struct setup_entry *e = add(s, entries, &host);
    struct setup_object off = object(OBJ_VALUE, SETUP_TOUCH_HOST "\\EarlyStart", "UserOff");
    struct setup_object note = object(OBJ_VALUE, SETUP_HOST_NOTE_KEY, SETUP_HOST_NOTE);
    struct setup_object drivers_key = object(OBJ_KEY, SETUP_TOUCH_HOST "\\Drivers", "");
    struct setup_snapshot value;
    unsigned long number;
    s->host_class = observe(s, entries, p, OBJ_FILE, "System32\\Drivers\\HIDCLASS.SYS", "") ==
                    STATE_PRESENT;
    if (read_live(p, &note, &value) == PORT_OK && dword(&value, &number))
        s->host_note = (unsigned)number & (HOST_REGISTER | HOST_EARLY | HOST_WAS_OFF);
    if (e && read_live(p, &host, &e->live) == PORT_OK) {
        s->host_present = e->live.presence == STATE_PRESENT;
        s->hosted_early = host_early(r, p, &e->live);
        /* Setup writes below the host's Drivers key and never makes it. */
        s->hosted_ready = host_image(s, entries, p, &e->live) && s->host_class &&
            read_live(p, &drivers_key, &value) == PORT_OK && value.presence == STATE_PRESENT;
        if (r->fact_host_kit && !s->hosted_early) {
            s->host_fix = r->fact_host_kit(p->context, s->host_present, &s->host_kit);
            if ((s->host_fix & HOST_EARLY) && read_live(p, &off, &value) == PORT_OK &&
                dword(&value, &number) && number)
                s->host_fix |= HOST_WAS_OFF;
        }
    }
    s->hosted_found = hosted_device(r, s, p);
    host_claims(r, s, p);
    if (setup_hosted_reason(s) == REASON_NONE) {
        /* A HID game pad has no record under the host's Devices key: its
         * class stand-in tells of it. */
        int pads = r->fact_hid_pads ? r->fact_hid_pads(p->context) : -1;

        if (pads > 0)
            s->hosted_found |= CMP_PAD;
        else if (!pads && !(s->hosted_found & CMP_PAD))
            s->pad_by_hand = CMP_PAD;
        s->device_found |= s->hosted_found;
    }
}

typedef DWORD (WINAPI *dos_query)(LPCSTR, LPSTR, DWORD);

static struct setup_serial_link *serial_link_for(struct setup_system *s, const char *com)
{
    unsigned i;
    for (i = 0; i < s->serial_link_count; ++i)
        if (same_text(s->serial_links[i].com, com))
            return &s->serial_links[i];
    if (s->serial_link_count == SETUP_SERIAL_LINKS || text_length(com, 8) >= 8)
        return NULL;
    clear(&s->serial_links[s->serial_link_count], sizeof(s->serial_links[0]));
    copy(s->serial_links[s->serial_link_count].com, com);
    return &s->serial_links[s->serial_link_count++];
}

static int com_name(const char *text)
{
    unsigned i = 3;
    if (!starts_with(text, "COM") || text[3] < '1' || text[3] > '9')
        return 0;
    while (text[i] >= '0' && text[i] <= '9')
        ++i;
    return !text[i] && i <= 6;
}

/* boot.ini: /DEBUGPORT=COMn reserves that port, /DEBUG or /CRASHDEBUG
 * without it reserves COM1 and COM2, /NODEBUG none. Every entry counts.
 * The quoted title of an entry is text, not switches.
 * 1 read, 0 not on this drive, -1 unreadable. */
static int boot_file_ports(struct setup_system *s, char drive)
{
    char path[16], line[512], word[64];
    HANDLE file;
    DWORD got;
    unsigned used = 0, i, n;
    int ok = 1, in_systems = 0, more = 1;
    unsigned char c;
    path[0] = drive;
    copy(path + 1, ":\\BOOT.INI");
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        /* The loader read its file from a drive that has a disk. */
        return missing_path(error) || error == ERROR_NOT_READY ? 0 : -1;
    }
    while (more) {
        if (!ReadFile(file, &c, 1, &got, NULL)) {
            ok = 0;
            break;
        }
        if (got && c != '\n' && c != '\r') {
            if (used == sizeof(line) - 1 || !c) {
                ok = 0;
                break;
            }
            /* A localized description may carry any byte; switches are ASCII. */
            line[used++] = c > 127 ? '?' : (char)c;
            continue;
        }
        more = got != 0;
        line[used] = 0;
        if (line[0] == '[')
            in_systems = starts_with(line, "[operating systems]");
        else if (in_systems && used) {
            int debug = 0, nodebug = 0;
            char port[8];
            port[0] = 0;
            for (i = 0; line[i] && line[i] != '=' && line[i] != '"'; ++i)
                ;
            while (line[i] == '=' || line[i] == ' ' || line[i] == '\t')
                ++i;
            if (line[i] == '"') {
                for (++i; line[i] && line[i] != '"'; ++i)
                    ;
                if (!line[i])
                    ok = 0;
            }
            while (line[i]) {
                if (line[i] != '/') {
                    ++i;
                    continue;
                }
                /* The next switch can follow without a blank. */
                for (n = 0; line[i] && line[i] != ' ' && line[i] != '\t' && (!n || line[i] != '/') &&
                            n < sizeof(word) - 1; ++i)
                    word[n++] = line[i];
                word[n] = 0;
                if (same_text(word, "/DEBUG") || same_text(word, "/CRASHDEBUG") ||
                    starts_with(word, "/BAUDRATE="))
                    debug = 1;
                else if (same_text(word, "/NODEBUG"))
                    nodebug = 1;
                /* A debugger on FireWire or USB takes no COM port. */
                else if (same_text(word, "/DEBUGPORT=1394") || same_text(word, "/DEBUGPORT=USB"))
                    nodebug = 1;
                else if (starts_with(word, "/DEBUGPORT=")) {
                    if (!com_name(word + sizeof("/DEBUGPORT=") - 1)) {
                        ok = 0;
                        break;
                    }
                    copy(port, word + sizeof("/DEBUGPORT=") - 1);
                }
            }
            if (!nodebug && (debug || port[0])) {
                struct setup_serial_link *a = serial_link_for(s, port[0] ? port : "COM1");
                struct setup_serial_link *b = port[0] ? a : serial_link_for(s, "COM2");
                if (!a || !b)
                    ok = 0;
                else {
                    a->flags |= SERIAL_DEBUGGER;
                    b->flags |= SERIAL_DEBUGGER;
                }
            }
        }
        used = 0;
    }
    CloseHandle(file);
    return ok ? 1 : -1;
}

/* The loader's file is on the system partition, which can be any fixed
 * drive. Nothing tells it from an old one, so all of them count. */
int setup_boot_debug_ports(struct setup_system *s, const char *root)
{
    char drive[4];
    DWORD drives = GetLogicalDrives();
    int read, found = 0;
    if (!root[0] || root[1] != ':')
        return 0;
    copy(drive, "C:\\");
    for (; drive[0] <= 'Z'; ++drive[0]) {
        /* The drive of Windows and C: are looked at whatever they are. */
        if (fold(drive[0]) != fold(root[0]) && drive[0] != 'C' &&
            (!(drives & (1UL << (drive[0] - 'A'))) || GetDriveTypeA(drive) != DRIVE_FIXED))
            continue;
        read = boot_file_ports(s, drive[0]);
        if (read < 0)
            return 0;
        found |= read;
    }
    return found;
}

/* HARDWARE\DESCRIPTION\System\{MultifunctionAdapter,EisaAdapter}\n\
 * SerialController\k with its Identifier and any PointerController or
 * PointerPeripheral below it. */
static int pointer_facts(struct real_system *r, struct setup_system *s, const struct setup_ports *p)
{
    static const char *const adapters[] = {
        "HARDWARE\\DESCRIPTION\\System\\MultifunctionAdapter",
        "HARDWARE\\DESCRIPTION\\System\\EisaAdapter"
    };
    char bus[16], unit[16], name[SETUP_NAME];
    unsigned a, i, k;
    enum setup_status status;
    for (a = 0; a < LENGTH(adapters); ++a)
        for (i = 0; ; ++i) {
            struct setup_object scope = object(OBJ_KEY, adapters[a], "");
            status = r->fact_subkey ? r->fact_subkey(p->context, &scope, i, bus, sizeof(bus)) :
                     PORT_FAILURE;
            if (status == PORT_NO_CHANGE)
                break;
            if (status != PORT_OK || i == 16)
                return 0;
            for (k = 0; ; ++k) {
                struct setup_object id, pointer;
                struct setup_snapshot text, live;
                struct setup_serial_link *link;
                unsigned length = text_length(adapters[a], SETUP_NAME);
                if (length + text_length(bus, 16) + 40 >= SETUP_NAME)
                    return 0;
                copy(name, adapters[a]);
                name[length] = '\\';
                copy(name + length + 1, bus);
                length = text_length(name, SETUP_NAME);
                copy(name + length, "\\SerialController");
                scope = object(OBJ_KEY, name, "");
                status = r->fact_subkey(p->context, &scope, k, unit, sizeof(unit));
                if (status == PORT_NO_CHANGE)
                    break;
                if (status != PORT_OK || k == 16)
                    return 0;
                length = text_length(name, SETUP_NAME);
                if (length + 1 + text_length(unit, sizeof(unit)) + 20 >= SETUP_NAME)
                    return 0;
                name[length] = '\\';
                copy(name + length + 1, unit);
                id = object(OBJ_VALUE, name, "Identifier");
                if (read_live(p, &id, &text) != PORT_OK || text.presence != STATE_PRESENT ||
                    text.type != SETUP_SZ || !text.length || text.bytes[text.length - 1] ||
                    !com_name((const char *)text.bytes))
                    continue; /* A controller without a COM name stays unknown. */
                link = serial_link_for(s, (const char *)text.bytes);
                if (!link)
                    return 0;
                link->flags |= SERIAL_CONTROLLER;
                length = text_length(name, SETUP_NAME);
                copy(name + length, "\\PointerController");
                pointer = object(OBJ_KEY, name, "");
                if (read_live(p, &pointer, &live) != PORT_OK)
                    return 0;
                if (live.presence != STATE_PRESENT) {
                    copy(name + length, "\\PointerPeripheral");
                    pointer = object(OBJ_KEY, name, "");
                    if (read_live(p, &pointer, &live) != PORT_OK)
                        return 0;
                }
                if (live.presence == STATE_PRESENT)
                    link->flags |= SERIAL_POINTER;
            }
        }
    return 1;
}

/* The serial driver of NT 3.1 to 4.0 names its SERIALCOMM values Serial0 and Serial1,
 * while the COM link leads to \Device\Serial0. A name without a leading
 * backslash is a device name; a full path stays as it is. */
static int serial_device_name(const char *value, char *device, unsigned size)
{
    static const char prefix[] = "\\Device\\";
    unsigned at = value[0] == '\\' ? 0 : sizeof(prefix) - 1;
    if (!value[0] || at + text_length(value, SETUP_NAME) >= size)
        return 0;
    if (at)
        copy(device, prefix);
    copy(device + at, value);
    return 1;
}

static void serial_facts(struct real_system *r, struct setup_system *s, const struct setup_ports *p)
{
    struct setup_object map = object(OBJ_SUBTREE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", "");
    struct setup_object sermouse = object(OBJ_START, "Sermouse", "");
    struct setup_snapshot start;
    struct setup_entry item;
    dos_query query = (dos_query)real_resolve("kernel32.dll", "QueryDosDeviceA", OS_NT31);
    unsigned i;
    int ok = query && p->registry.enumerate;
    for (i = 0; ok; ++i) {
        enum setup_status status;
        unsigned n = s->serial_device_count;
        clear(&item, sizeof(item));
        status = p->registry.enumerate(p->context, &map, i, &item);
        if (status == PORT_NO_CHANGE)
            break;
        if (status != PORT_OK || i == SETUP_LIMIT || item.object.kind != OBJ_VALUE ||
            item.live.type != SETUP_SZ || !item.live.length ||
            item.live.bytes[item.live.length - 1]) {
            ok = 0;
            break;
        }
        /* A port without a COM name cannot be chosen. */
        if (!com_name((const char *)item.live.bytes))
            continue;
        if (n == SETUP_SERIAL_DEVICES ||
            !serial_device_name(item.object.value, s->serial_devices[n].device,
                                sizeof(s->serial_devices[n].device))) {
            ok = 0;
            break;
        }
        copy(s->serial_devices[n].com, (const char *)item.live.bytes);
        s->serial_device_count = n + 1;
        if (!serial_link_for(s, s->serial_devices[n].com))
            ok = 0;
    }
    for (i = 1; ok && i <= 9; ++i) {
        char com[5];
        com[0] = 'C';
        com[1] = 'O';
        com[2] = 'M';
        com[3] = (char)('0' + i);
        com[4] = 0;
        if (!serial_link_for(s, com))
            ok = 0;
    }
    for (i = 0; ok && i < s->serial_link_count; ++i) {
        struct setup_serial_link *l = &s->serial_links[i];
        char target[SETUP_SERIAL_NAME + 1];
        if (query(l->com, target, sizeof(target)) && target[0] &&
            text_length(target, sizeof(target)) < SETUP_SERIAL_NAME)
            copy(l->target, target);
    }
    if (ok && read_live(p, &sermouse, &start) == PORT_OK) {
        unsigned long value;
        s->sermouse_enabled = start.presence != STATE_ABSENT &&
                              (!dword(&start, &value) || value < 4);
    } else
        ok = 0;
    s->serial_known = ok && setup_boot_debug_ports(s, r->system_root) && pointer_facts(r, s, p);
}

/* The immediate names under Services\RDCTSER. SCM deletes the whole key, so
 * a name that is not SCM's, Setup's or the driver's is foreign content.
 * Parameters and Diagnostics are tracked objects with checks of their own. */
static unsigned serial_key_state(struct real_system *r, const struct setup_ports *p)
{
    static const char *const values[] = {
        "Type", "Start", "ErrorControl", "Tag", "ImagePath", "DisplayName", "Group",
        "DependOnService", "DependOnGroup", "ObjectName", "DeleteFlag"
    };
    static const char *const keys[] = { "Parameters", "Diagnostics", "Enum", "Security" };
    unsigned route, i, k, state = 0;
    for (route = 0; route < 2; ++route) {
        struct setup_object scope = object(route ? OBJ_VALUE : OBJ_KEY, SETUP_TSER_KEY, "");
        const char *const *known = route ? values : keys;
        unsigned count = route ? LENGTH(values) : LENGTH(keys);
        for (i = 0; i < SETUP_LIMIT; ++i) {
            char name[SETUP_NAME];
            enum setup_status status = r->fact_subkey ?
                r->fact_subkey(p->context, &scope, i, name, sizeof(name)) : PORT_FAILURE;
            if (status == PORT_NO_CHANGE)
                break;
            if (status != PORT_OK)
                return state | SERIAL_KEY_UNREAD;
            state |= SERIAL_KEY_PRESENT;
            for (k = 0; k < count && !same_text(name, known[k]); ++k)
                ;
            if (k == count)
                state |= SERIAL_KEY_FOREIGN;
        }
        if (i == SETUP_LIMIT)
            return state | SERIAL_KEY_UNREAD;
    }
    return state;
}

/* The writes that put a touch driver into use: RDCTSER's service, and the
 * host entry's class, image and start. */
static int touch_switch(const struct setup_step *step)
{
    const struct setup_hosted *h = setup_hosted_of(step->component);
    unsigned i;
    if (step->component == CMP_SERIAL)
        return step->object.kind == OBJ_SERVICE && same_text(step->object.name, "RDCTSER");
    if (!h || step->object.kind != OBJ_VALUE)
        return 0;
    if (same_text(step->object.name, h->key))
        return same_text(step->object.value, "Start") || same_text(step->object.value, "ImagePath");
    /* The turn of the library's line to its other name (record 0037). */
    if (h->program && same_text(step->object.name, SETUP_DRIVERS32))
        return same_text(step->object.value, h->program);
    for (i = 0; i < h->class_count; ++i)
        if (same_text(step->object.name, h->class_keys[i]))
            return same_text(step->object.value, "Class");
    return ((h->component == CMP_TOUCHPAD && starts_with(step->object.name, SETUP_TPAD_KEY "\\AddReg\\")) ||
            (h->component == CMP_HOSTED && starts_with(step->object.name, SETUP_TOUCH_KEY "\\AddReg\\"))) &&
           same_text(step->object.value, "Class");
}

/* The SCM deletion of RDCTSER, forward or inverse, waits while its key
 * holds content that would go with it. */
static enum setup_status serial_deletion(struct real_system *r, const struct setup_ports *p,
                                         const struct setup_step *step, int inverse)
{
    const struct setup_snapshot *to = inverse ? &step->inverse : &step->intended;
    if (!touch_route(r) || step->object.kind != OBJ_SERVICE || to->presence != STATE_ABSENT ||
        !same_text(step->object.name, "RDCTSER"))
        return PORT_OK;
    return serial_key_state(r, p) & (SERIAL_KEY_FOREIGN | SERIAL_KEY_UNREAD) ?
           PORT_PENDING : PORT_OK;
}

/* The touch pads and touch screens: the IDs an earlier installation wrote stay,
 * and those the host has seen since come after them. */
static void hid_facts(struct real_system *r, const struct setup_ports *p, const char *key,
                      struct setup_snapshot *list, void (*seen)(void *, struct setup_snapshot *))
{
    struct setup_object ids = object(OBJ_VALUE, key, "HardwareIds");
    (void)r;
    if (read_live(p, &ids, list) != PORT_OK || list->presence != STATE_PRESENT ||
        list->type != SETUP_MULTI_SZ || list->length < 2 || list->bytes[list->length - 1] ||
        list->bytes[list->length - 2]) {
        clear(list, sizeof(*list));
        list->presence = STATE_ABSENT;
    }
    if (seen)
        seen(p->context, list);
}

static void touch_facts(struct real_system *r, struct setup_system *s,
                        struct setup_entry *entries, const struct setup_ports *p)
{
    char key[SETUP_NAME];
    unsigned i, k;
    int read;
    if (!touch_route(r))
        return;
    s->touch_route = 1;
    s->touch_qualified = setup_touch_qualified(r->os);
    /* The Mouclass row returns to its pre-install state: RDCTSER only adds
     * a pointer port beside the one the system had. */
    s->class_restore_safe |= CMP_SERIAL;
    s->touch_references = touch_reference_facts(p, &read);
    s->touch_references_known = read;
    hid_facts(r, p, SETUP_TPAD_KEY, &s->touchpad_ids, r->fact_touchpads);
    hid_facts(r, p, SETUP_TOUCH_KEY, &s->screen_ids, r->fact_screens);
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i) {
        const struct setup_hosted *h = &setup_hosted[i];
        observe(s, entries, p, OBJ_KEY, h->service, "");
        observe(s, entries, p, OBJ_KEY, h->key, "");
        observe(s, entries, p, OBJ_VALUE, h->key, "Start");
        observe(s, entries, p, OBJ_VALUE, h->key, "ImagePath");
        observe(s, entries, p, OBJ_VALUE, h->key, "HardwareIds");
        for (k = 0; setup_hosted_class(setup_hosted_ids(s, h), h, k, key); ++k)
            observe(s, entries, p, OBJ_VALUE, key, "Class");
        if (h->library) {
            observe(s, entries, p, OBJ_FILE, h->library, "");
            if (h->library_b)
                observe(s, entries, p, OBJ_FILE, h->library_b, "");
            observe(s, entries, p, OBJ_VALUE, SETUP_DRIVERS32, h->program);
        }
        enumerate_values(s, entries, p, h->parameters, 1);
        enumerate_values(s, entries, p, h->retained, 1);
    }
    hosted_facts(r, s, entries, p);
    serial_facts(r, s, p);
    s->serial_key = serial_key_state(r, p);
}

/* The reference rule at the deletion itself: no bootable set may still
 * name the generation with a Start below 4, and it must not be loaded. */
static enum setup_status touch_deletion(const struct real_system *r, const struct setup_ports *p,
                                        const struct setup_step *step, int inverse)
{
    const struct setup_snapshot *to = inverse ? &step->inverse : &step->intended;
    unsigned i, refs, bit;
    int read;
    if (!touch_route(r) || step->object.kind != OBJ_FILE || to->presence != STATE_ABSENT)
        return PORT_OK;
    bit = same_text(step->object.name, SETUP_TSER_IMAGE) ? TOUCH_REF_TSER :
          same_text(step->object.name, SETUP_TSER_IMAGE_B) ? TOUCH_REF_TSER_B : 0;
    for (i = 0; !bit && i < 2 * SETUP_HOSTED_COUNT; ++i)
        if (same_text(step->object.name, setup_hosted[i / 2].image[i % 2]))
            bit = setup_hosted[i / 2].reference[i % 2];
    if (!bit)
        return PORT_OK;
    refs = touch_reference_facts(p, &read);
    if (!read || (refs & bit) || driver_loaded(r, p, &step->object))
        return PORT_PENDING;
    return PORT_OK;
}

static int hidi_image(const struct setup_step *step)
{
    return step->component == CMP_HIDI && step->object.kind == OBJ_FILE &&
           !step->object.value[0] && same_text(step->object.name, SETUP_HIDI_IMAGE);
}

static enum setup_status hidi_stopped(const struct real_system *r, const struct setup_ports *p,
                                      const struct setup_object *image)
{
    struct setup_object service = object(OBJ_SERVICE, "RDCHIDI", "");
    struct setup_snapshot live;
    unsigned long service_status;
    int loaded = 1;
    enum setup_status status;
    if (!p->services.live)
        return PORT_FAILURE;
    status = p->services.live(p->context, &service, &live);
    if (status != PORT_OK)
        return status;
    if ((live.presence != STATE_ABSENT &&
         (!dword(&live, &service_status) || service_status != SERVICE_STOPPED)) ||
        !r->fact_file_load || r->fact_file_load(p->context, image, &loaded) != PORT_OK || loaded)
        return PORT_CONFLICT;
    return PORT_OK;
}

#define HIDI_NAME(s) s,
static const char *const hidi_names[] = { SETUP_HIDI_VALUES(HIDI_NAME) };
#undef HIDI_NAME

static int hidi_timed_takeover(const struct real_system *r, const struct setup_ports *p)
{
    return r->fact_hidi_timed &&
           r->fact_hidi_timed(p->context, VERIFY_RDC_I2C) == PORT_OK &&
           r->fact_hidi_timed(p->context, VERIFY_PLATFORM_I2C) == PORT_OK;
}

static int hidi_root_clean(const struct setup_ports *p)
{
    static const struct setup_object root = { OBJ_SUBTREE, SETUP_HIDI_KEY, "" };
    unsigned i, j;
    if (!p->registry.enumerate)
        return 0;
    for (i = 0; i < SETUP_LIMIT; ++i) {
        struct setup_entry e;
        enum setup_status status = p->registry.enumerate(p->context, &root, i, &e);
        if (status == PORT_NO_CHANGE)
            return 1;
        if (status != PORT_OK)
            return 0;
        if (same_text(e.object.name, SETUP_HIDI_KEY) && e.object.kind == OBJ_VALUE) {
            for (j = 0; j < LENGTH(hidi_names); ++j)
                if (same_text(e.object.value, hidi_names[j]))
                    break;
            if (j == LENGTH(hidi_names))
                return 0;
        } else if (!same_text(e.object.name, SETUP_HIDI_KEY "\\Parameters") &&
                   !starts_with(e.object.name, SETUP_HIDI_KEY "\\Parameters\\") &&
                   !same_text(e.object.name, SETUP_HIDI_KEY "\\Diagnostics") &&
                   !starts_with(e.object.name, SETUP_HIDI_KEY "\\Diagnostics\\"))
            return 0;
    }
    return 0;
}

static void hidi_registration_facts(struct setup_system *s, struct setup_entry *entries,
                                    const struct setup_ports *p)
{
    unsigned i;
    observe(s, entries, p, OBJ_KEY, SETUP_HIDI_KEY, "");
    for (i = 0; i < LENGTH(hidi_names); ++i)
        observe(s, entries, p, OBJ_VALUE, SETUP_HIDI_KEY, hidi_names[i]);
}

static void target_facts(const struct real_system *r, struct setup_system *s,
                         struct setup_entry *entries, const struct setup_ports *p)
{
    const char *group = "Program Manager\\RDC WinHID", *startup = "Program Manager\\Startup";
    struct setup_object o;
    struct setup_entry *e;
    unsigned i;
    observe(s, entries, p, OBJ_VALUE, "Services\\Kbdclass\\Parameters", "ConnectMultiplePorts");
    observe(s, entries, p, OBJ_VALUE, "Services\\Mouclass\\Parameters", "ConnectMultiplePorts");
    observe(s, entries, p, OBJ_VALUE, "SYSTEM\\Select", "Current");
    observe(s, entries, p, OBJ_VALUE, "SYSTEM\\Select", "Failed");
    for (i = 0; i < LENGTH(drivers); ++i) {
        observe(s, entries, p, OBJ_SERVICE, drivers[i].service, "");
        observe(s, entries, p, OBJ_START, drivers[i].service, "");
        observe(s, entries, p, OBJ_SUBTREE, drivers[i].diagnostics, "");
        enumerate_values(s, entries, p, drivers[i].parameters, 1);
        enumerate_values(s, entries, p, drivers[i].retained, 1);
        if (drivers[i].platform[0])
            enumerate_values(s, entries, p, drivers[i].platform, 0);
    }
    for (i = 0; i < LENGTH(payloads); ++i)
        if (r->os >= payloads[i].min_os && r->os <= payloads[i].max_os)
            observe(s, entries, p, OBJ_FILE, payloads[i].target, "");
    if (setup_start_menu_items(simple_route(r), r->os, r->shell)) {
        group = "Start Menu\\RDC WinHID";
        startup = "Start Menu\\Startup";
    }
    if (r->shell != SHELL_UNKNOWN) {
        observe(s, entries, p, OBJ_SHELL, group, "RDC WinHID Settings");
        observe(s, entries, p, OBJ_SHELL, group, "Read Me");
        observe(s, entries, p, OBJ_SHELL, group, "Uninstall RDC WinHID");
        observe(s, entries, p, OBJ_SHELL, group, "Touchpad settings");
        observe(s, entries, p, OBJ_SHELL, group, "Calibrate touch screen");
        observe(s, entries, p, OBJ_SHELL, startup, "RDCHMON");
    }
    if (r->os == OS_NT40) {
        observe(s, entries, p, OBJ_VALUE, ADD_REMOVE, "DisplayName");
        observe(s, entries, p, OBJ_VALUE, ADD_REMOVE, "UninstallString");
    }
    for (i = 0; i < s->entry_count; ++i) {
        int loaded = 0;
        e = &entries[i];
        if (e->object.kind != OBJ_FILE || e->live.presence != STATE_PRESENT)
            continue;
        if (same_text(e->object.name, "RDCHID\\SETUP.EXE") && !r->other_launch_image &&
            same_text(state.launch_dir, r->install_dir)) {
            s->launched_installed_setup = 1;
            loaded = 1;
        } else if (p->agent_read && same_text(e->object.name, "RDCHID\\RDCHMON.EXE")) {
            enum setup_status agent = p->agent_read(p->context, &s->agent_running);
            s->agent_stop_ready = agent == PORT_OK;
            s->agent_held = agent == PORT_PENDING;
            loaded = s->agent_running || s->agent_held;
        }
        else if (driver_loaded(r, p, &e->object))
            loaded = 1;
        else if (r->fact_file_load && !same_text(e->object.name, "RDCHID\\README.TXT") &&
                 !same_text(e->object.name, "RDCHID\\SETTINGS.TXT") &&
                 r->fact_file_load(p->context, &e->object, &loaded) != PORT_OK)
            loaded = 0;
        if (loaded)
            e->flags |= ENTRY_LOADED;
        if (loaded && s->deferred_files) {
            o = e->object;
            observe(s, entries, p, OBJ_DEFERRED, o.name, o.value);
        }
    }
}

static int same_snapshot(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    return a->presence == b->presence && a->type == b->type &&
           a->length == b->length && a->length <= SETUP_DATA &&
           same_bytes(a->bytes, b->bytes, a->length);
}

static void affected_facts(struct real_system *r, const struct setup_request *request,
                           struct setup_system *s, struct setup_entry *entries)
{
    struct setup_plan *plan;
    struct setup_step *steps;
    unsigned i, j, slot;
    struct setup_request candidate;
    if (!request || s->pending)
        return;
    plan = VirtualAlloc(0, sizeof(*plan) + SETUP_LIMIT * sizeof(*steps),
                        MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!plan) {
        s->inventory_complete = 0;
        return;
    }
    steps = (struct setup_step *)(plan + 1);
    plan->steps = steps;
    plan->capacity = SETUP_LIMIT;
    /* Discover the exact candidate transitions using the planner's own
     * payloads and inverses. A route bit only authorizes this first pass.
     * The public plan must receive the exact declarations. */
    candidate = *request;
    if (s->record_valid && candidate.operation == SETUP_UNINSTALL)
        candidate.previous = s->recorded_components;
    s->exact_routes = r->fact_exact_routes;
    s->legacy_hidi_discovery = s->legacy_hidi_exact;
    setup_plan(s, &candidate, plan);
    s->legacy_hidi_discovery = 0;
    s->exact_routes = 0;
    s->affected = effects;
    for (i = 0; i < plan->count; ++i) {
        const struct setup_step *step = &steps[i];
        struct setup_affected *set = &effects[s->affected_count];
        enum setup_status status;
        if (step->action != STEP_WRITE ||
            (step->object.kind == OBJ_SHELL && !(r->fact_exact_routes & (1U << OBJ_SHELL))))
            continue;
        if (step->object.kind == OBJ_VALUE &&
            starts_with(step->object.name, "Services\\")) {
            const char *service = step->object.name + sizeof("Services\\") - 1;
            for (j = 0; j < i; ++j) {
                const struct setup_step *prior = &steps[j];
                unsigned length = text_length(prior->object.name, SETUP_NAME);
                if (prior->object.kind == OBJ_SERVICE &&
                    prior->expected.presence == STATE_ABSENT &&
                    prior->intended.presence == STATE_PRESENT &&
                    starts_with(service, prior->object.name) && service[length] == '\\') {
                    r->fact_staged_service = prior->object.name;
                    break;
                }
            }
        }
        /* The host's own key comes from HOSTCTL host register, before the plan runs. */
        if ((s->host_fix & HOST_REGISTER) && !r->fact_staged_service &&
            starts_with(step->object.name, SETUP_TOUCH_HOST "\\"))
            r->fact_staged_service = "WDMHOST";
        status = describe_set(r, step, 0, set);
        r->fact_staged_service = 0;
        if (status != PORT_OK) {
            if (step->object.kind == OBJ_FILE && !(s->legacy_hidi_exact && hidi_image(step)))
                s->inventory_complete = 0;
            continue;
        }
        for (j = 0; j < set->count; ++j) {
            struct setup_entry *entry = add(s, entries, &set->related[j].object);
            if (!entry || read_live(state.ports, &entry->object, &entry->live) != PORT_OK)
                break;
        }
        if (j != set->count)
            continue;
        for (slot = 0; slot < s->affected_count; ++slot)
            if (same_object(&effects[slot].primary.object, &step->object) &&
                same_snapshot(&effects[slot].primary.expected, &step->expected) &&
                same_snapshot(&effects[slot].primary.intended, &step->intended))
                break;
        if (slot == s->affected_count)
            ++s->affected_count;
    }
    if (plan->count && !s->identity) {
        struct setup_step *identity = steps;
        clear(identity, sizeof(*identity));
        identity->action = STEP_WRITE;
        identity->object = object(OBJ_VALUE, "Software\\RDC\\WinHid", "InstallationIdentity");
        identity->expected.presence = identity->inverse.presence = STATE_ABSENT;
        identity->intended.presence = STATE_PRESENT;
        identity->intended.type = SETUP_DWORD;
        identity->intended.length = 4;
        identity->intended.bytes[0] = 1;
        if (describe_set(r, identity, 0, &identity_set) != PORT_OK)
            s->inventory_complete = 0;
        else
            s->identity_keys = &identity_set;
    }
    VirtualFree(plan, 0, MEM_RELEASE);
}

static unsigned long observation(const struct setup_system *s)
{
    struct fact_hash hash;
    unsigned char digest[32];
    unsigned i;
    /* The structures are cleared before observation. Hash the facts only,
     * excluding addresses, then their inventories and stable root. */
    struct setup_system value = *s;
    value.root = value.record_root = 0;
    value.entries = value.sources = 0;
    value.affected = value.identity_keys = 0;
    hash_begin(&hash);
    hash_add(&hash, &value, sizeof(value));
    hash_add(&hash, s->root, text_length(s->root, SETUP_ROOT));
    for (i = 0; i < s->entry_count; ++i) {
        struct setup_entry entry = s->entries[i];
        /* A shell item is rechecked at its own write boundary. */
        if (entry.object.kind == OBJ_SHELL && entry.object.value[0])
            clear(&entry.live, sizeof(entry.live));
        hash_add(&hash, &entry, sizeof(entry));
    }
    hash_add(&hash, s->sources, s->source_count * sizeof(*s->sources));
    hash_add(&hash, s->affected, s->affected_count * sizeof(*s->affected));
    if (s->identity_keys)
        hash_add(&hash, s->identity_keys, sizeof(*s->identity_keys));
    if (s->source_ok)
        hash_add(&hash, state.manifest_digest, sizeof(state.manifest_digest));
    hash_end(&hash, digest);
    return digest_id(digest);
}


int real_provider_record(struct real_system *s, const char *id)
{
    struct setup_object identity;
    char path[SETUP_NAME];
    const char *canonical;
    if (!id || !*id || !setup_record_identity(id, &identity) ||
        !setup_provider_directory(s->system_root, id, path))
        return 0;
    canonical = identity.name + sizeof(SETUP_PROVIDER_KEY);
    lstrcpyA(s->provider_id, canonical);
    lstrcpyA(s->record_dir, path);
    lstrcpyA(s->install_dir, path);
    return 1;
}

static int missing_path(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

/* The shell list is not journal content: a list left by a reversed
 * install neither proves nor contradicts a driver record. */
static int shell_list_leaf(const char *name)
{
    return !lstrcmpiA(name, "SHELL0.BIN") || !lstrcmpiA(name, "SHELL1.BIN");
}

static int hex_digits(const char *text)
{
    int n = 0;
    while ((text[n] >= '0' && text[n] <= '9') || (text[n] >= 'A' && text[n] <= 'F') ||
           (text[n] >= 'a' && text[n] <= 'f'))
        ++n;
    return n;
}

/* What a power cut leaves of a record write before its rename: the file
 * GetTempFileName names, or the temporary of a saved image or a proof. It
 * was never part of the record. */
static int torn_leaf(const char *name)
{
    int n;
    if (starts_with(name, "RDC")) {
        n = hex_digits(name + 3);
        if (n >= 1 && n <= 4 && !lstrcmpiA(name + 3 + n, ".TMP"))
            return 1;
    }
    return hex_digits(name) == 8 &&
           (!lstrcmpiA(name + 8, ".BA$") || !lstrcmpiA(name + 8, ".RP$"));
}

static int record_leaf(const char *name)
{
    static const char *const stores[] = {
        "PLAN.BIN", "PROG0.BIN", "PROG1.BIN", "GEN0.BIN", "GEN1.BIN", "HEAD0.BIN",
        "HEAD1.BIN", "SETUP.EXE"
    };
    unsigned i;
    for (i = 0; i < sizeof(stores) / sizeof(stores[0]); ++i)
        if (!lstrcmpiA(name, stores[i]))
            return 1;
    if (lstrlenA(name) != 12 ||
        (lstrcmpiA(name + 8, ".BAK") && lstrcmpiA(name + 8, ".RPL")))
        return 0;
    for (i = 0; i < 8; ++i) {
        char c = name[i];
        if (!(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'F') &&
            !(c >= 'a' && c <= 'f'))
            return 0;
    }
    return 1;
}

static int directory_pattern(const char *path, char *pattern)
{
    DWORD attributes = GetFileAttributesA(path);
    if (attributes == (DWORD)-1)
        return missing_path(GetLastError()) ? 0 : -1;
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) || (attributes & 0x4c00) ||
        lstrlenA(path) + 3 > SETUP_ROOT)
        return -1;
    lstrcpyA(pattern, path);
    lstrcatA(pattern, "\\*");
    return 1;
}

static int record_contents(const char *path)
{
    WIN32_FIND_DATAA entry;
    char pattern[SETUP_ROOT];
    HANDLE find;
    int content = directory_pattern(path, pattern);
    if (content <= 0)
        return content;
    find = FindFirstFileA(pattern, &entry);
    if (find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
    content = 0;
    do {
        if (!lstrcmpA(entry.cFileName, ".") || !lstrcmpA(entry.cFileName, ".."))
            continue;
        if ((entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | 0x4c00)) ||
            (!record_leaf(entry.cFileName) && !shell_list_leaf(entry.cFileName) &&
             !torn_leaf(entry.cFileName))) {
            content = -1;
            break;
        }
        if (record_leaf(entry.cFileName))
            content = 1;
    } while (FindNextFileA(find, &entry));
    if (content >= 0 && GetLastError() != ERROR_NO_MORE_FILES)
        content = -1;
    if (!FindClose(find))
        return -1;
    return content;
}

static enum setup_status inspect_peer(const struct real_system *r, const char *owner,
                                      const struct setup_system *facts, struct setup_workspace *w)
{
    struct real_system peer = *r;
    struct setup_system s;
    struct setup_apply_port port;
    struct setup_object id;
    struct setup_snapshot snap;
    int content = 0;

    clear(&s, sizeof(s));
    s.root = r->system_root;
    s.control_set = facts->control_set;
    if (!setup_record_identity(owner, &id))
        return PORT_FAILURE;
    if (*owner) {
        if (!real_provider_record(&peer, owner))
            return PORT_FAILURE;
        content = record_contents(peer.record_dir);
        if (content < 0)
            return PORT_FAILURE;
    } else {
        peer.provider_id[0] = 0;
        if (lstrlenA(r->system_root) + sizeof("\\RDCHID\\Record") > sizeof(peer.record_dir))
            return PORT_FAILURE;
        lstrcpyA(peer.record_dir, r->system_root);
        lstrcatA(peer.record_dir, "\\RDCHID\\Record");
    }
    if (state.ports->registry.read(&peer, &id, &snap) != PORT_OK ||
        (snap.presence != STATE_ABSENT && (!dword(&snap, &s.identity) || !s.identity)))
        return PORT_FAILURE;
    s.record_present = s.identity != 0;
    /* Platform S3a owes an independent peer manifest and row mapping.
     * The core holds nonempty provider records without that evidence. */
    if (!*owner && !s.record_present) {
        content = record_contents(peer.record_dir);
        if (content < 0)
            return PORT_FAILURE;
    }
    port = *state.apply;
    port.context = &peer;
    return setup_probe_record(&port, w, &s, owner, content);
}

static void observe_peer(const struct real_system *r, const char *current, const char *id,
                         const struct setup_system *facts, struct setup_workspace *w,
                         enum setup_status *status, char *owner, struct setup_entry *entries)
{
    enum setup_status next;
    struct setup_object identity;
    if (!setup_record_identity(id, &identity) || !*id) {
        *status = PORT_FAILURE;
        owner[0] = 0;
        return;
    }
    if (!lstrcmpiA(current, id)) {
        char path[SETUP_NAME];
        next = setup_provider_directory(r->system_root, id, path) && record_contents(path) >= 0 ?
               PORT_OK : PORT_FAILURE;
    } else {
        next = inspect_peer(r, id, facts, w);
        if (next == PORT_OK && entries)
            setup_mark_peer_references(entries, facts->entry_count, facts->control_set, &w->inventory);
    }
    if (next != PORT_OK && (*status == PORT_OK || next == PORT_FAILURE)) {
        *status = next;
        lstrcpyA(owner, id);
    }
}

static enum setup_status scan_peer_records(void *ctx, const struct setup_system *facts,
                                           char *owner, struct setup_entry *entries)
{
    struct real_system *r = ctx;
    const char *current = facts->provider ? facts->provider->id : r->provider_id;
    struct setup_workspace *w;
    char path[SETUP_ROOT], pattern[SETUP_ROOT];
    char id[SETUP_PROVIDER_ID];
    WIN32_FIND_DATAA entry;
    HKEY key;
    HANDLE find;
    LONG error;
    DWORD i, n;
    int present;
    enum setup_status status = PORT_OK;

    owner[0] = 0;
    if (!state.apply || !facts->control_set || !state.ports || !state.ports->registry.read ||
        !r->system_root[0])
        return PORT_FAILURE;
    w = VirtualAlloc(0, sizeof(*w), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!w)
        return PORT_FAILURE;
    if (*current) {
        status = inspect_peer(r, "", facts, w);
        if (status != PORT_OK)
            lstrcpyA(owner, "WINHID");
        else if (entries)
            setup_mark_peer_references(entries, facts->entry_count, facts->control_set, &w->inventory);
    }
    error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, SETUP_PROVIDER_KEY, 0,
                          KEY_ENUMERATE_SUB_KEYS, &key);
    if (error == ERROR_SUCCESS) {
        for (i = 0; status != PORT_FAILURE; ++i) {
            n = sizeof(id);
            error = RegEnumKeyExA(key, i, id, &n, NULL, NULL, NULL, NULL);
            if (error != ERROR_SUCCESS)
                break;
            observe_peer(r, current, id, facts, w, &status, owner, entries);
        }
        if (RegCloseKey(key) != ERROR_SUCCESS ||
            (error != ERROR_NO_MORE_ITEMS && error != ERROR_SUCCESS)) {
            status = PORT_FAILURE;
            owner[0] = 0;
        }
    } else if (!missing_path(error)) {
        status = PORT_FAILURE;
        owner[0] = 0;
    }

    if (lstrlenA(r->system_root) + sizeof(SETUP_PROVIDER_DIR) + 1 > sizeof(path))
        status = PORT_FAILURE;
    if (status != PORT_FAILURE) {
        lstrcpyA(path, r->system_root);
        if (path[lstrlenA(path) - 1] != '\\')
            lstrcatA(path, "\\");
        lstrcatA(path, "RDCPLAT");
        /* Check the outer directory independently before following Setup. */
        present = directory_pattern(path, pattern);
        if (present > 0) {
            lstrcatA(path, "\\Setup");
            present = directory_pattern(path, pattern);
        }
        if (present > 0) {
            find = FindFirstFileA(pattern, &entry);
            if (find != INVALID_HANDLE_VALUE) {
                do {
                    if (!lstrcmpA(entry.cFileName, ".") || !lstrcmpA(entry.cFileName, ".."))
                        continue;
                    observe_peer(r, current, entry.cFileName, facts, w, &status, owner, entries);
                } while (status != PORT_FAILURE && FindNextFileA(find, &entry));
                if (status != PORT_FAILURE && GetLastError() != ERROR_NO_MORE_FILES)
                    status = PORT_FAILURE;
                if (!FindClose(find))
                    status = PORT_FAILURE;
            } else if (GetLastError() != ERROR_FILE_NOT_FOUND)
                status = PORT_FAILURE;
        } else if (present < 0)
            status = PORT_FAILURE;
    }
    VirtualFree(w, 0, MEM_RELEASE);
    return status;
}

static enum setup_status peer_records(void *ctx, const struct setup_system *facts, char *owner)
{
    return scan_peer_records(ctx, facts, owner, NULL);
}

static void initialize_facts(const struct real_system *r, struct setup_system *s)
{
    clear(s, sizeof(*s));
    s->family = r->family;
    s->os = r->os;
    s->arch = r->arch;
    s->shell = r->shell;
    s->simple_shell = simple_route(r);
    s->fs = r->fs;
    s->legacy_hidi_exact = r->legacy_hidi_exact;
    s->root = r->system_root;
    s->entries = r->fact_entries ? r->fact_entries : default_entries;
    s->sources = r->fact_sources ? r->fact_sources : default_sources;
    s->os_major = r->os_major;
    s->os_minor = r->os_minor;
    s->os_build = r->os_build;
}

static unsigned long select_number(const struct setup_ports *p, const char *name)
{
    struct setup_object value = object(OBJ_VALUE, "SYSTEM\\Select", name);
    struct setup_snapshot snapshot;
    unsigned long number;
    return read_live(p, &value, &snapshot) == PORT_OK &&
           dword(&snapshot, &number) && number <= 999 ? number : 0;
}

static unsigned long failed_control_set(const struct setup_ports *p, unsigned long current)
{
    unsigned long failed = select_number(p, "Failed");
    return failed && failed != current &&
           select_number(p, "Current") == current ? failed : 0;
}

static enum setup_status gather_locked(struct real_system *r, const struct setup_ports *p,
                                       const struct setup_request *request, struct setup_system *s)
{
    struct setup_entry *entries = r->fact_entries ? r->fact_entries : default_entries;
    struct setup_entry *sources = r->fact_sources ? r->fact_sources : default_sources;
    struct setup_object identity = object(OBJ_VALUE, "Software\\RDC\\WinHid", "InstallationIdentity");
    struct setup_snapshot id;
    enum setup_status status;
    state.previous_control_set = 0;
    initialize_facts(r, s);
    if (!facts_family(r) || !real_setup_access(r, s))
        return PORT_OK;
    if (!p->restart.boot)
        return PORT_NO_CHANGE;
    status = p->restart.boot(p->context, &s->boot, &s->control_set);
    if (status != PORT_OK)
        return status;
    if (!s->boot || !s->control_set)
        return PORT_FAILURE;
    state.control_set = s->control_set;
    state.boot = s->boot;
    s->inventory_complete = 1;
    read_live(p, &identity, &id);
    if (id.presence == STATE_UNKNOWN ||
        (id.presence == STATE_PRESENT && (!dword(&id, &s->identity) || !s->identity)))
        s->inventory_complete = 0;
    state.source_valid = 0;
    copy(r->package_dir, state.launch_dir);
    s->previous_control_set = failed_control_set(p, s->control_set);
    record_facts(r, s, entries, sources, p);
    state.previous_control_set = s->previous_control_set;
    s->deferred_files = r->os >= OS_NT35 && r->fact_deferred_files &&
                        p->files.read_deferred &&
                        p->files.write_deferred && p->files.flush_deferred;
    s->self_rename_ready = r->os >= OS_NT31;
    s->self_remove_ready = s->deferred_files && r->fact_self_remove_ready &&
                           state.apply && state.apply->trigger;
    s->platform_setup = platform_setup(r, p);
    owner_facts(s, entries, p);
    if (r->fact_owners && r->fact_owner_guard) {
        status = r->fact_owners(p->context, s);
        if (status != PORT_OK)
            return status;
    } else {
        struct setup_object bus = object(OBJ_SERVICE, "plati2c", "");
        const struct setup_entry *e = add(s, entries, &bus);
        ps2_facts(s, entries, p);
        /* An unreadable bus driver stays offered and is refused by name. */
        device_facts(s, p, !e || e->live.presence != STATE_ABSENT);
    }
    target_facts(r, s, entries, p);
    touch_facts(r, s, entries, p);
    if (r->legacy_hidi_exact) {
        struct setup_object image = object(OBJ_FILE, SETUP_HIDI_IMAGE, "");
        s->legacy_hidi_stopped = hidi_stopped(r, p, &image) == PORT_OK;
        s->legacy_hidi_timed_takeover = hidi_timed_takeover(r, p);
        s->legacy_hidi_runtime_ready = r->fact_legacy_hidi &&
            r->fact_legacy_hidi(p->context, NULL, 0) == PORT_OK;
        s->legacy_hidi_ready = s->legacy_hidi_runtime_ready && hidi_root_clean(p);
        hidi_registration_facts(s, entries, p);
        if (state.apply && state.apply->read && r->hidi_root_tag.type != SETUP_KEY_CREATION) {
            static const struct setup_object root = { OBJ_KEY, SETUP_HIDI_KEY, "" };
            struct setup_snapshot tag, live;
            if (state.apply->read(r, STORE_HIDI_ROOT, &tag, sizeof(tag)) == PORT_OK &&
                tag.presence == STATE_PRESENT && tag.type == SETUP_KEY_CREATION &&
                tag.length == KEY_TAG_BYTES && read_live(p, &root, &live) == PORT_OK &&
                same_snapshot(&live, &tag)) {
                r->hidi_root_tag = tag;
                s->legacy_hidi_retained_root = 1;
            }
        }
    }
    if (!s->pending)
        package_facts(r, p, request, s, sources);
    s->observation = 1;
    affected_facts(r, request, s, entries);
    if (state.apply && state.ports && state.ports->registry.read) {
        enum setup_status peer = scan_peer_records(r, s, s->pending_owner, entries);
        s->peer_invalid = peer != PORT_OK && peer != PORT_PENDING;
    }
    s->observation = observation(s);
    return PORT_OK;
}

static enum setup_status lock_core(void *ctx)
{
    enum setup_status status;
    if (state.locked)
        return PORT_CONFLICT;
    state.i2c_stood_down = state.i2c_bus_planned = 0;
    status = real_lock(ctx);
    if (status == PORT_OK || status == PORT_PENDING)
        state.locked = 1;
    return status;
}

static void unlock_core(void *ctx)
{
    if (state.locked) {
        state.locked = 0;
        real_unlock(ctx);
    }
}

static enum setup_status lock_apply(void *ctx)
{
    struct real_system *r = ctx;
    enum setup_status status = lock_core(ctx);
    if (status != PORT_OK && status != PORT_PENDING)
        return status;
    if (r->calibration_lock && r->calibration_lock(r, 1) != PORT_OK) {
        unlock_core(ctx);
        return PORT_CONFLICT;
    }
    /* Hold the store gate across paired exports, deletions and their inverse.
     * The calibration child runs after Setup releases these locks. */
    if (r->calibration_store_lock && r->calibration_store_lock(1) != PORT_OK) {
        if (r->calibration_lock)
            r->calibration_lock(r, 0);
        unlock_core(ctx);
        return PORT_CONFLICT;
    }
    return status;
}

static void unlock_apply(void *ctx)
{
    struct real_system *r = ctx;
    if (r->calibration_store_lock)
        r->calibration_store_lock(0);
    if (r->calibration_lock)
        r->calibration_lock(r, 0);
    unlock_core(ctx);
}

enum setup_status real_gather_facts(struct real_system *r, const struct setup_ports *p,
                                    struct setup_system *s)
{
    enum setup_status status;
    if (!facts_family(r) || (r->request && r->request->mode == SETUP_PREVIEW)) {
        status = gather_locked(r, p, r->request, s);
        if (status == PORT_OK && s->control_set && state.apply && state.apply->peer_record) {
            enum setup_status peer = state.apply->peer_record(r, s, s->pending_owner);
            s->peer_invalid = peer != PORT_OK && peer != PORT_PENDING;
        }
        return status;
    }
    if (p->restart.prepare_boot) {
        initialize_facts(r, s);
        if (!real_setup_access(r, s))
            return PORT_OK;
    }
    status = lock_core(r);
    if (status != PORT_OK && status != PORT_PENDING) {
        initialize_facts(r, s);
        real_setup_access(r, s);
        s->concurrent = 1;
        return PORT_OK;
    }
    status = PORT_OK;
    if (r->request && p->restart.prepare_boot)
        status = p->restart.prepare_boot(p->context);
    if (status == PORT_OK)
        status = gather_locked(r, p, r->request, s);
    if (status == PORT_OK && s->control_set && state.apply && state.apply->peer_record) {
        enum setup_status peer = state.apply->peer_record(r, s, s->pending_owner);
        s->peer_invalid = peer != PORT_OK && peer != PORT_PENDING;
    }
    unlock_core(r);
    return status;
}

static enum setup_status apply_facts(void *ctx, struct setup_system *s)
{
    struct real_system *r = ctx;
    return gather_locked(r, state.ports, r->request, s);
}

static int i2c_activation(const struct setup_step *step, const struct setup_snapshot *to)
{
    if (step->action == STEP_WRITE && step->ownership && step->component == CMP_HIDI &&
        step->object.kind == OBJ_VALUE && same_text(step->object.name, SETUP_HIDI_KEY) &&
        same_text(step->object.value, "Start")) {
        unsigned long start;
        return dword(to, &start) && start <= 3;
    }
    return step->action == STEP_WRITE && step->ownership && step->component == CMP_HIDI &&
           step->object.kind == OBJ_SERVICE && same_text(step->object.name, "RDCHIDI") &&
           to->presence == STATE_PRESENT && to->type == SETUP_SERVICE_DATA &&
           to->length >= 3 && to->bytes[0] <= 3;
}

/* The plan's own bus driver is registered for the restart that starts both. */
static int i2c_bus_usable(const struct setup_system *s)
{
    return s->i2c_bus_ready || (state.i2c_bus_planned && s->i2c_bus_staged);
}

static int plans_bus(const struct setup_plan *plan)
{
    unsigned i;
    for (i = 0; i < plan->count; ++i)
        if (plan->steps[i].action == STEP_WRITE && plan->steps[i].ownership &&
            plan->steps[i].object.kind == OBJ_SERVICE &&
            same_text(plan->steps[i].object.name, SETUP_BUS_NAME))
            return 1;
    return 0;
}

static int i2c_activation_ready(const struct setup_system *s, int takeover)
{
    return s->i2c_client_released &&
           (!takeover || (s->independent_input && !(s->os == OS_NT31 && s->stock_ports))) &&
           (!s->i2c_keyboard || s->independent_input);
}

static int source_listed(const struct setup_system *s, const struct setup_object *o)
{
    unsigned i;
    for (i = 0; i < s->source_count && !same_object(&s->sources[i].object, o); ++i)
        ;
    return i < s->source_count;
}

static enum setup_status revalidate(void *ctx, const struct setup_plan *plan, unsigned from)
{
    struct setup_system s;
    enum setup_status status;
    unsigned i, active = plan->selected | plan->removed;
    int release_pending = 0, stood_down = 0;
    if (!state.locked || from > plan->count)
        return PORT_CONFLICT;
    status = gather_locked(ctx, state.ports, &plan->request, &s);
    if (status != PORT_OK)
        return status;
    if (!s.administrator || !s.elevated || s.virtualized || !s.native_view ||
        !s.inventory_complete || !s.platnt_absent || !s.platform_clear ||
        (s.competing & active) || (s.platform_ports && (active & CMP_PS2)) ||
        (s.record_present && !s.record_valid && !s.pending) ||
        (s.control_set != plan->control_set &&
         (s.previous_control_set != plan->control_set || s.boot == plan->boot)))
        return PORT_CONFLICT;
    state.i2c_bus_planned = plans_bus(plan);
    state.hidi_owner_switch = s.legacy_hidi_exact && hidi_restarts_owners(plan->steps, plan->count);
    if (state.hidi_owner_switch && !s.legacy_hidi_timed_takeover)
        return PORT_CONFLICT;
    if (!s.pending)
        return s.observation == plan->observation && s.generation == plan->generation ?
               PORT_OK : PORT_CONFLICT;
    /* Root cleanliness is checked by the guard before pending mutations.
     * A durable retirement may only need readback and journal completion. */
    if (s.legacy_hidi_exact && (active & CMP_HIDI) && !s.legacy_hidi_runtime_ready)
        return PORT_CONFLICT;
    /* APPLY owns the verified journal, step readback and identity check.
     * Source evidence is still required for forward file writes. */
    for (i = 0; i < from; ++i)
        if (plan->steps[i].action == STEP_RESTART &&
            plan->steps[i].i2c_verify == VERIFY_I2C_STOOD_DOWN &&
            plan->steps[i].inverse_i2c_verify == VERIFY_PLATFORM_I2C)
            stood_down = 1;
    state.i2c_stood_down = stood_down;
    for (i = from; i < plan->count; ++i) {
        const struct setup_step *step = &plan->steps[i];
        if (step->action == STEP_RESTART && step->i2c_verify == VERIFY_I2C_STOOD_DOWN &&
            step->inverse_i2c_verify == VERIFY_PLATFORM_I2C)
            release_pending = 1;
        if (i2c_activation(step, &step->intended) &&
            ((!s.i2c_bus_ready && !state.i2c_bus_planned) ||
             (!release_pending && (!i2c_activation_ready(&s, stood_down) ||
                                   (stood_down && s.i2c_client_live.presence != STATE_PRESENT)))))
            return PORT_CONFLICT;
        if ((step->action == STEP_WRITE || step->action == STEP_DEFER_FILE) &&
            step->object.kind == OBJ_FILE && step->intended.presence == STATE_PRESENT &&
            !step->retirement &&
            (!s.source_ok || s.source != plan->source || s.manifest != plan->manifest ||
             (s.source_count && !source_listed(&s, &step->object))))
            return PORT_CONFLICT;
    }
    return PORT_OK;
}

static enum setup_status qualify_set(void *, const struct setup_step *, int);

static int hidi_root_attributed(const struct setup_ports *p, const struct setup_step *step,
                                const struct setup_snapshot *tag)
{
    struct setup_object key = object(OBJ_KEY, SETUP_HIDI_KEY, "");
    struct setup_snapshot live;
    unsigned i;
    if (tag->type != SETUP_KEY_CREATION || read_live(p, &key, &live) != PORT_OK)
        return 0;
    if (same_snapshot(&live, tag))
        return 1;
    /* The initial Start write declares the key creation. Its inverse can
     * also find the key already absent after an interrupted removal. */
    for (i = 0; live.presence == STATE_ABSENT && i < step->related_count; ++i)
        if (same_object(&step->related[i].object, &key) &&
            same_snapshot(&step->related[i].intended, tag))
            return 1;
    return 0;
}

static int hidi_registration_absent(const struct setup_ports *p, struct real_system *r,
                                    int retirement)
{
    static const struct setup_object root = { OBJ_KEY, SETUP_HIDI_KEY, "" };
    struct setup_snapshot live, tag;
    unsigned i;
    for (i = 0; i < LENGTH(hidi_names); ++i) {
        struct setup_object value = object(OBJ_VALUE, SETUP_HIDI_KEY, hidi_names[i]);
        if (read_live(p, &value, &live) != PORT_OK || live.presence != STATE_ABSENT)
            return 0;
    }
    if (read_live(p, &root, &live) != PORT_OK)
        return 0;
    if (live.presence == STATE_ABSENT)
        return 1;
    if (retirement)
        tag = r->hidi_root_tag;
    else if (!state.apply || !state.apply->read ||
             state.apply->read(r, STORE_HIDI_ROOT, &tag, sizeof(tag)) != PORT_OK)
        return 0;
    return tag.type == SETUP_KEY_CREATION && tag.length == KEY_TAG_BYTES &&
           same_snapshot(&live, &tag) && (retirement || hidi_root_clean(p));
}

static int hidi_rdc_released(const struct setup_ports *p, const struct setup_snapshot *tag,
                             int inverse)
{
    static const struct setup_object service = { OBJ_SERVICE, "RDCHIDI", "" };
    static const struct setup_object root = { OBJ_KEY, SETUP_HIDI_KEY, "" };
    static const struct setup_object start = { OBJ_VALUE, SETUP_HIDI_KEY, "Start" };
    struct setup_snapshot config, live, key, typed;
    struct real_service_data data;
    unsigned long current;
    if (p->services.live(p->context, &service, &live) != PORT_OK ||
        read_live(p, &service, &config) != PORT_OK ||
        read_live(p, &start, &typed) != PORT_OK || read_live(p, &root, &key) != PORT_OK)
        return 0;
    if (inverse && typed.presence == STATE_ABSENT &&
        (key.presence == STATE_ABSENT ||
         (tag->type == SETUP_KEY_CREATION && same_snapshot(&key, tag))))
        return (live.presence == STATE_ABSENT ||
                (dword(&live, &current) && current == SERVICE_STOPPED)) &&
               (config.presence == STATE_ABSENT ||
                (real_decode_service(&config, &data) && data.start == SERVICE_DISABLED));
    return tag->type == SETUP_KEY_CREATION && same_snapshot(&key, tag) &&
           i2c_client_stood_down(&config, &typed, 0,
                                 dword(&live, &current) && current == SERVICE_STOPPED);
}

static int hidi_platform_released(const struct setup_ports *p)
{
    static const struct setup_object service = { OBJ_SERVICE, "plathidi", "" };
    static const struct setup_object start = { OBJ_VALUE, "Services\\plathidi", "Start" };
    struct setup_snapshot config, typed, live;
    unsigned long current;
    return read_live(p, &service, &config) == PORT_OK &&
           read_live(p, &start, &typed) == PORT_OK &&
           p->services.live(p->context, &service, &live) == PORT_OK &&
           i2c_client_stood_down(&config, &typed, live.presence == STATE_ABSENT,
                                 dword(&live, &current) && current == SERVICE_STOPPED);
}

static enum setup_status guard(void *ctx, const struct setup_step *step, int inverse)
{
    const struct setup_ports *p = state.ports;
    struct real_system *r = ctx;
    struct setup_object combined = object(OBJ_SERVICE, "platnt", "");
    struct setup_snapshot live;
    unsigned long boot, control, service_status;
    enum setup_status status;
    if (!state.locked || !p->restart.boot)
        return PORT_FAILURE;
    /* The agent inverse drops the gate for its child and checkpoints
     * that result before another mutation can contend for the gate. */
    if (r->calibration_store_lock && r->calibration_store_lock(1) != PORT_OK)
        return PORT_CONFLICT;
    status = p->restart.boot(p->context, &boot, &control);
    if (status != PORT_OK)
        return status;
    if (!boot || !control)
        return PORT_FAILURE;
    if (boot != state.boot || control != state.control_set)
        return PORT_CONFLICT;
    if (step->action == STEP_WRITE &&
        (step->object.kind == OBJ_PACKAGE || step->object.kind == OBJ_DEVICE))
        return qualify_set(ctx, step, inverse);
    status = touch_deletion(r, p, step, inverse);
    if (status == PORT_OK)
        status = serial_deletion(r, p, step, inverse);
    if (status != PORT_OK)
        return status;
    /* A record of the platform's Setup made since the plan keeps the bus
     * driver. After the restart only the deletion of a stopped one is left. */
    if (!inverse && step->action == STEP_WRITE && step->ownership &&
        step->object.kind == OBJ_SERVICE && same_text(step->object.name, SETUP_BUS_NAME) &&
        step->intended.presence == STATE_PRESENT && step->intended.bytes[0] == SERVICE_DISABLED &&
        platform_setup(r, p))
        return PORT_CONFLICT;
    status = read_live(p, &combined, &live);
    if (status != PORT_OK)
        return status;
    if (live.presence != STATE_ABSENT)
        return PORT_CONFLICT;
    combined.kind = OBJ_START;
    status = read_live(p, &combined, &live);
    if (status != PORT_OK)
        return status;
    if (live.presence != STATE_ABSENT)
        return PORT_CONFLICT;
    if (!p->services.live)
        return PORT_FAILURE;
    combined.kind = OBJ_SERVICE;
    status = p->services.live(p->context, &combined, &live);
    if (status != PORT_OK)
        return status;
    if (live.presence != STATE_ABSENT)
        return PORT_CONFLICT;
    if (r->legacy_hidi_exact && step->action == STEP_WRITE && step->component == CMP_HIDI &&
        ((step->object.kind == OBJ_START && same_text(step->object.name, "plathidi")) ||
         (state.hidi_owner_switch && step->ownership && step->object.kind == OBJ_VALUE &&
          same_text(step->object.name, SETUP_HIDI_KEY) && same_text(step->object.value, "Start"))) &&
        !hidi_timed_takeover(r, p))
        return PORT_CONFLICT;
    if (r->legacy_hidi_exact && !inverse && step->action == STEP_WRITE &&
        step->ownership && step->component == CMP_HIDI &&
        dword(&step->intended, &service_status) && service_status == SERVICE_DISABLED) {
        if (step->object.kind == OBJ_START && same_text(step->object.name, "plathidi") &&
            (!r->fact_legacy_hidi || r->fact_legacy_hidi(p->context, NULL, 0) != PORT_OK))
            return PORT_CONFLICT;
        if (step->object.kind == OBJ_START && same_text(step->object.name, "plathidi") &&
            !hidi_registration_absent(p, r, 0))
            return PORT_CONFLICT;
        if (!state.hidi_owner_switch && step->object.kind == OBJ_VALUE &&
            same_text(step->object.name, SETUP_HIDI_KEY) && same_text(step->object.value, "Start") &&
            !hidi_platform_released(p))
            return PORT_CONFLICT;
    }
    if (r->legacy_hidi_exact && step->action == STEP_WRITE && step->ownership &&
        step->component == CMP_HIDI && step->object.kind == OBJ_START &&
        same_text(step->object.name, "plathidi") &&
        dword(inverse ? &step->inverse : &step->intended, &service_status) &&
        service_status < SERVICE_DISABLED &&
        !hidi_rdc_released(p, &r->hidi_root_tag, inverse))
        return PORT_CONFLICT;
    if (r->legacy_hidi_exact && step->component == CMP_HIDI &&
        (same_text(step->object.name, SETUP_HIDI_KEY) ||
         starts_with(step->object.name, SETUP_HIDI_KEY "\\") ||
         hidi_image(step))) {
        const struct setup_snapshot *to = inverse ? &step->inverse : &step->intended;
        /* Final key retirement and inverse cleanup report retained keys
         * after the owned mutations. Foreign collateral cannot block retention. */
        if (!r->fact_legacy_hidi || r->fact_legacy_hidi(p->context, NULL, inverse) != PORT_OK ||
            (!inverse && !(step->action == STEP_WRITE && step->retirement &&
                           step->object.kind == OBJ_KEY) &&
             !hidi_root_clean(p)))
            return PORT_CONFLICT;
        if (i2c_activation(step, to)) {
            struct setup_system facts;
            if (inverse && !hidi_root_clean(p))
                return PORT_CONFLICT;
            status = gather_locked(r, p, NULL, &facts);
            if (status != PORT_OK)
                return status;
            if (!i2c_bus_usable(&facts) || !i2c_activation_ready(&facts, state.i2c_stood_down))
                return PORT_CONFLICT;
        }
        if (step->object.kind == OBJ_VALUE && step->action == STEP_WRITE) {
            if (!hidi_root_attributed(p, step, &r->hidi_root_tag))
                return PORT_CONFLICT;
            if (!inverse && step->expected.presence == STATE_ABSENT &&
                same_text(step->object.name, SETUP_HIDI_KEY) &&
                same_text(step->object.value, "Start") &&
                dword(to, &service_status) && service_status == SERVICE_DISABLED) {
                static const struct setup_object service = { OBJ_SERVICE, "RDCHIDI", "" };
                /* A retained root's tag does not establish SCM absence. */
                if (read_live(p, &service, &live) != PORT_OK || live.presence != STATE_ABSENT ||
                    p->services.live(p->context, &service, &live) != PORT_OK ||
                    live.presence != STATE_ABSENT)
                    return PORT_CONFLICT;
            }
        }
        if (hidi_image(step)) {
            if (!inverse && step->retirement && to->presence == STATE_ABSENT &&
                !hidi_registration_absent(p, r, 1))
                return PORT_CONFLICT;
            if (step->intended.presence == STATE_PRESENT &&
                (step->expected.presence == STATE_PRESENT || step->action == STEP_WRITE)) {
                struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
                struct setup_object root = object(OBJ_KEY, SETUP_HIDI_KEY, "");
                int vanished = inverse && state.previous_control_set &&
                               failed_control_set(p, control) == state.previous_control_set &&
                               read_live(p, &root, &live) == PORT_OK &&
                               live.presence == STATE_ABSENT && hidi_registration_absent(p, r, 0);
                if (!vanished &&
                    (!hidi_root_attributed(p, step, &r->hidi_root_tag) ||
                     read_live(p, &start, &live) != PORT_OK ||
                     !dword(&live, &service_status) || service_status != SERVICE_DISABLED))
                    return PORT_CONFLICT;
            }
            status = hidi_stopped(r, p, &step->object);
            if (status != PORT_OK)
                return status;
            if (step->action == STEP_WRITE) {
                if (!inverse && r->fact_legacy_hidi(p->context, step, 1) != PORT_OK)
                    return PORT_CONFLICT;
                return r->fact_legacy_hidi(p->context, step, inverse);
            }
            if (step->action == STEP_DEFER_FILE) {
                status = r->fact_legacy_hidi(p->context, step, inverse);
                if (status != PORT_OK)
                    return status;
            }
        }
    } else if (!r->fact_owner_guard && step->ownership && step->component == CMP_HIDI &&
        (step->object.kind == OBJ_SERVICE || step->object.kind == OBJ_START)) {
        const struct setup_snapshot *to = inverse ? &step->inverse : &step->intended;
        if (i2c_activation(step, to)) {
            struct setup_system facts;
            status = gather_locked(r, p, NULL, &facts);
            if (status != PORT_OK)
                return status;
            /* An inverse gives RDCHIDI back as it was, bus driver or not. */
            if (!inverse && (!i2c_bus_usable(&facts) ||
                             !i2c_activation_ready(&facts, state.i2c_stood_down)))
                return PORT_CONFLICT;
        } else if (step->object.kind == OBJ_START) {
            struct setup_object rdc = object(OBJ_SERVICE, "RDCHIDI", "");
            struct real_service_data config;
            status = p->services.live(p->context, &rdc, &live);
            if (status != PORT_OK)
                return status;
            if (live.presence != STATE_ABSENT &&
                (!dword(&live, &service_status) || service_status != SERVICE_STOPPED))
                return PORT_CONFLICT;
            status = read_live(p, &rdc, &live);
            if (status != PORT_OK)
                return status;
            if (live.presence != STATE_ABSENT &&
                (!real_decode_service(&live, &config) || config.start != SERVICE_DISABLED))
                return PORT_CONFLICT;
        }
    } else if (!r->fact_owner_guard && step->ownership && step->component == CMP_PS2) {
        status = ps2_guard(p, step, inverse);
        if (status != PORT_OK)
            return status;
    } else if (!r->fact_owner_guard && step->ownership && step->component == CMP_SMB) {
        /* RDCSMB takes no port from another driver: RDCPS2 lends it the pad
         * and has it back when RDCSMB does not start. */
        static const struct setup_object smb = { OBJ_SERVICE, "RDCSMB", "" };
        if (!same_object(&step->object, &smb))
            return PORT_CONFLICT;
    } else if (!r->fact_owner_guard && step->ownership && touch_switch(step)) {
        /* Neither touch driver takes a port from another driver. The plan
         * holds a serial port in use and a panel another driver lists. The
         * list is read again before the entry is put into use. */
        static struct setup_system fresh;
        const struct setup_hosted *hosted = setup_hosted_of(step->component);
        unsigned long off;
        status = PORT_OK;
        if (!inverse && hosted && !same_text(step->object.name, SETUP_DRIVERS32) &&
            !(same_text(step->object.value, "Start") && dword(&step->intended, &off) &&
              off == SERVICE_DISABLED)) {
            clear(&fresh, sizeof(fresh));
            /* The IDs that this change has written by now. */
            hid_facts(r, p, SETUP_TPAD_KEY, &fresh.touchpad_ids, NULL);
            hid_facts(r, p, SETUP_TOUCH_KEY, &fresh.screen_ids, NULL);
            host_claims(r, &fresh, p);
            if (fresh.hosted_claim[hosted - setup_hosted].name[0])
                return PORT_CONFLICT;
            if (!fresh.hosted_claims_known)
                return PORT_PENDING;
        }
    } else if (step->ownership || (step->action == STEP_STOP_AGENT &&
                                   (r->fact_owner_guard || !p->agent_read))) {
        if (!r->fact_owner_guard)
            return PORT_PENDING;
        status = r->fact_owner_guard(p->context, step, inverse);
        if (status != PORT_OK)
            return status;
    }
    if (step->action == STEP_DEFER_FILE)
        return r->os >= OS_NT35 && r->fact_deferred_files && p->files.read_deferred &&
               p->files.write_deferred && p->files.flush_deferred &&
               (!step->final_deferred || r->fact_self_remove_ready) ?
               PORT_OK : PORT_CONFLICT;
    if (step->action == STEP_WRITE && step->object.kind == OBJ_VALUE && !step->related_count)
        return qualify_set(ctx, step, inverse);
    if (step->action == STEP_WRITE && step->object.kind == OBJ_FILE)
        return describe_set(r, step, inverse, &runtime_set);
    return PORT_OK;
}

static enum setup_status describe_set(const struct real_system *r, const struct setup_step *step,
                                      int inverse, struct setup_affected *set)
{
    const struct setup_ports *p = state.ports;
    setup_list list = 0;
    struct setup_entry effect;
    enum setup_status status;
    unsigned i, j, seen = 0;
    const unsigned kind = (unsigned)step->object.kind;
    int legacy_image = r->legacy_hidi_exact && hidi_image(step);
    clear(set, sizeof(*set));
    if (kind > OBJ_PROCESS ||
        (!(kind == OBJ_SHELL && step->component == CMP_COMMON &&
           step->object.value[0] && !step->provider.owner[0]) &&
         !(r->fact_exact_routes & (1U << kind))))
        return PORT_CONFLICT;
    if (kind == OBJ_SHELL && step->component == CMP_COMMON && step->object.value[0] &&
        (r->shell == SHELL_UNKNOWN ||
         !(setup_start_menu_items(simple_route(r), r->os, r->shell) ?
           starts_with(step->object.name, "Start Menu\\") :
           starts_with(step->object.name, "Program Manager\\"))))
        return PORT_CONFLICT;
    if (legacy_image && (!r->fact_legacy_hidi || !r->fact_file_load))
        return PORT_PENDING;
    if (legacy_image) {
        /* The image takes the common file route, so it meets that route's
         * file effects first: a read-only present image is held here. */
        status = r->fact_file_effects ? r->fact_file_effects(p->context, step) : PORT_PENDING;
        if (status != PORT_OK)
            return status;
        status = r->fact_legacy_hidi(p->context, step, inverse);
        if (status != PORT_OK)
            return status;
        /* An admitted image also needs a qualified inverse. */
        if (!inverse && r->fact_legacy_hidi(p->context, step, 1) != PORT_OK)
            return PORT_CONFLICT;
    } else if (r->fact_effects) {
        status = r->fact_effects(p->context, step, inverse, set);
        if (status != PORT_OK)
            return status;
    }
    if (set->count > SETUP_EFFECT_LIMIT(kind) ||
        (set->count && !(kind == OBJ_VALUE ? p->registry.remove_key != NULL :
                         r->fact_undo != NULL)))
        return PORT_CONFLICT;
    for (i = 0; i < set->count; ++i) {
        const struct setup_effect *e = &set->related[i];
        if ((unsigned)e->object.kind > OBJ_KEY || !e->object.name[0] ||
            text_length(e->object.name, sizeof(e->object.name)) == sizeof(e->object.name) ||
            text_length(e->object.value, sizeof(e->object.value)) == sizeof(e->object.value) ||
            same_object(&e->object, &step->object) ||
            e->expected.presence == STATE_UNKNOWN || e->intended.presence == STATE_UNKNOWN ||
            e->intended.length > SETUP_DATA || !same_snapshot(&e->expected, &e->inverse))
            return PORT_CONFLICT;
        for (j = 0; j < i; ++j)
            if (same_object(&e->object, &set->related[j].object))
                return PORT_CONFLICT;
    }
    set->primary.object = step->object;
    set->primary.expected = step->expected;
    set->primary.intended = step->intended;
    set->primary.inverse = step->inverse;
    if (kind == OBJ_SERVICE || kind == OBJ_START)
        list = p->services.affected;
    else if (kind == OBJ_PACKAGE || kind == OBJ_DEVICE)
        list = p->inf.enumerate;
    else if (kind == OBJ_SHELL)
        list = p->shell.affected;
    else if (kind == OBJ_FILE || kind == OBJ_VALUE || kind == OBJ_SUBTREE)
        return !set->count || kind != OBJ_FILE ? PORT_OK : PORT_CONFLICT;
    if (!list)
        return PORT_CONFLICT;
    for (i = 0; i <= set->count; ++i) {
        clear(&effect, sizeof(effect));
        status = list(p->context, &step->object, i, &effect);
        if (status == PORT_NO_CHANGE)
            return i == set->count ? PORT_OK : PORT_CONFLICT;
        if (status != PORT_OK)
            return status;
        for (j = 0; j < set->count; ++j)
            if (same_object(&effect.object, &set->related[j].object))
                break;
        if (j == set->count || (seen & (1U << j)))
            return PORT_CONFLICT;
        seen |= 1U << j;
    }
    return PORT_CONFLICT;
}

static enum setup_status qualify_set(void *ctx, const struct setup_step *step, int inverse)
{
    const struct setup_affected *set = &runtime_set;
    enum setup_status status;
    unsigned i, j;
    if (!state.locked)
        return PORT_CONFLICT;
    status = describe_set(ctx, step, inverse, &runtime_set);
    if (status != PORT_OK)
        return status;
    if (step->related_count != set->count)
        return PORT_CONFLICT;
    for (i = 0; i < step->related_count; ++i) {
        const struct setup_effect *durable = &step->related[i];
        for (j = 0; j < set->count; ++j)
            if (same_object(&durable->object, &set->related[j].object))
                break;
        if (j == set->count || !same_snapshot(&durable->expected, &set->related[j].expected) ||
            (step->object.kind == OBJ_VALUE ?
             (durable->intended.presence != set->related[j].intended.presence ||
              durable->intended.type != set->related[j].intended.type) :
             !same_snapshot(&durable->intended, &set->related[j].intended)) ||
            !same_snapshot(&durable->inverse, &set->related[j].inverse))
            return PORT_CONFLICT;
    }
    return PORT_OK;
}

static enum setup_status undo_partial(void *ctx, const struct setup_step *step)
{
    struct real_system *r = ctx;
    enum setup_status status = qualify_set(ctx, step, 1);
    if (status != PORT_OK)
        return status;
    /* The lower port must attribute partial state before restoring it.
     * An empty affected set does not prove attribution of the primary. */
    return r->fact_undo ? r->fact_undo(state.ports->context, step) : PORT_CONFLICT;
}

void real_fill_coordination(struct real_system *r, struct setup_apply_port *apply,
                            const struct setup_ports *ports)
{
    state.apply = apply;
    state.ports = ports;
    apply->context = r;
    apply->targets = ports;
    apply->peer_record = peer_records;
    apply->lock = real_lock;
    apply->unlock = real_unlock;
}

void real_fill_apply_core(struct real_system *r, struct setup_apply_port *apply,
                          const struct setup_ports *ports)
{
    clear(&state, sizeof(state));
    copy(state.launch_dir, r->package_dir);
    real_fill_coordination(r, apply, ports);
    state.write_store = apply->write;
    if (apply->write)
        apply->write = write_store;
    r->facts_priv = &state;
    apply->lock = lock_apply;
    apply->unlock = unlock_apply;
    apply->facts = apply_facts;
    apply->revalidate = revalidate;
    apply->guard = guard;
    apply->qualify_set = qualify_set;
    apply->undo_partial = undo_partial;
}

/* Record 0011: the Devices page on NT 3.1 to 4.0. The system tells neither
 * IDs nor makers of these devices, only which components have one. */
void setup_device_rows(const struct setup_system *s, unsigned selected, struct setup_devices *out)
{
    static const struct {
        enum setup_device_kind kind;
        unsigned component;
        const char *name, *driver;      /* the present driver where Setup knows it */
    } rows[] = {
        { DEVICE_PS2, CMP_PS2, "PS/2 touch pad or mouse", "i8042prt" },
        { DEVICE_SMBUS, CMP_SMB, "SMBus touch pad", "" },
        { DEVICE_I2C, CMP_HIDI, "I2C touch pad, touch screen or keyboard", "" },
        { DEVICE_USB_PAD, CMP_PAD, "USB game pad", "" },
        { DEVICE_USB_TOUCHPAD, CMP_TOUCHPAD, "USB touch pad", "" },
        { DEVICE_USB_SCREEN, CMP_HOSTED, "USB touch screen", "" }
    };
    unsigned i, found;
    out->count = 0;
    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        struct setup_device_row *row = &out->row[out->count++];
        unsigned n;
        for (n = 0; n < sizeof(*row); ++n)
            ((char *)row)[n] = 0;
        row->kind = rows[i].kind;
        lstrcpyA(row->name, rows[i].name);
        found = rows[i].component == CMP_PS2 ||
                (rows[i].component == CMP_HIDI ? !(s->device_missing & CMP_HIDI) :
                 (s->device_found & rows[i].component) != 0);
        if (!found) {
            if (s->pad_by_hand & rows[i].component) {
                row->by_hand = row->can_leave = 1;
                row->selected = (selected & rows[i].component) != 0;
            }
            continue;
        }
        row->found = 1;
        row->can_leave = 1;
        row->selected = (selected & rows[i].component) != 0;
        lstrcpyA(row->driver, rows[i].driver);
    }
}
