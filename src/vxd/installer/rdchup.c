/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchup.h"
#include "platid.h"

static const char *const backup_names[] = { "RDCHPS.REG", "RDCHPS.BAK", "RDCHPS.PRE", 0 };
static const char *const pointer_files[] = { "RDCMOU.DRV", "RDCWHL.EXE", 0 };
static const char *const system_files[] = { "RDCMOU.DRV", "RDCWHL.EXE", "RDCHID.VXD", 0 };
static const char enum_root[] = "HKEY_LOCAL_MACHINE\\Enum\\";
static const char class_root[] = "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\";
static const char backup_section[] = "RDCHID";
static const char new_wheel_load[] = "NewWheelLoad";
static const char *const mouse_sections[] = { "boot", "boot.description", "386Enh" };
static const char *const mouse_keys[] = { "mouse.drv", "mouse.drv", "mouse" };
static const char *const mouse_saves[] = { "OldMouse", "OldMouseDesc", "Old386Mouse" };
static const char *const mouse_values[] = {
    "rdcmou.drv", "PS/2 Pointing Device (RDC)", "*vmouse, msmouse.vxd"
};

/* Both device INFs write DevLoader and DriverDesc in [RDC.Device].
   Setup also writes class and Enum metadata when applying the binding. */
static const struct rdchup_registry_deletes binding_values = {
    { "DevLoader", "DriverDesc", "InfPath", "InfSection", "ProviderName",
      "DriverDate", "MatchingDeviceId", 0 },
    { "Driver", "DeviceDesc", "Mfg", "Class", "ClassGUID", 0 }
};

struct ini_value {
    struct rdchup_text line, raw, value;
};

struct device_state {
    int ps2_error, smbus_error;
    struct rdchup_node ps2_nodes[RDCHUP_MAX_PS2];
};

static char lower(char ch)
{
    return ch >= 'A' && ch <= 'Z' ? (char)(ch + ('a' - 'A')) : ch;
}

static int is_space(char ch)
{
    return ch == ' ' || ch == '\t';
}

static struct rdchup_text span(const char *data, unsigned len)
{
    struct rdchup_text text;
    text.data = data;
    text.length = len;
    return text;
}

static struct rdchup_text string(const char *data)
{
    const char *end = data;
    while (*end) end++;
    return span(data, (unsigned)(end - data));
}

static struct rdchup_text trim(const char *start, const char *end)
{
    while (start < end && is_space(*start)) start++;
    while (start < end && is_space(end[-1])) end--;
    return span(start, (unsigned)(end - start));
}

static int is_text(struct rdchup_text text, const char *name)
{
    unsigned i;
    for (i = 0; i < text.length && name[i]; i++)
        if (lower(text.data[i]) != lower(name[i])) return 0;
    return i == text.length && !name[i];
}

static struct rdchup_text file_name(struct rdchup_text path)
{
    unsigned i, base = 0;

    if (!path.length) return path;
    for (i = 0; i < path.length; i++)
        if (path.data[i] == '\\' || path.data[i] == '/' || path.data[i] == ':')
            base = i + 1;
    return trim(path.data + base, path.data + path.length);
}

static int is_quote(char ch)
{
    return ch == '"' || ch == '\'';
}

static struct rdchup_text unquote(struct rdchup_text value)
{
    if (!value.length) return value;
    value = trim(value.data, value.data + value.length);
    if (value.length >= 2 && is_quote(value.data[0]) &&
        value.data[0] == value.data[value.length - 1])
        value = trim(value.data + 1, value.data + value.length - 1);
    return value;
}

static struct rdchup_text binding_filename(struct rdchup_text value)
{
    return file_name(unquote(value));
}

static int winhid_file(struct rdchup_text name)
{
    name = binding_filename(name);
    return is_text(name, "RDCHID.VXD") || is_text(name, "RDCMOU.DRV") ||
           is_text(name, "RDCMOU.INF") || is_text(name, "RDCSMBD.INF") ||
           is_text(name, "RDCWHL.EXE") || is_text(name, "RDCWHL");
}

static int platform_file(struct rdchup_text name)
{
    name = binding_filename(name);
    return is_text(name, "PLAT.VXD") || is_text(name, "PLATMOU.DRV") ||
           is_text(name, "PLATMOU.INF") || is_text(name, "PLATDEV.INF") ||
           is_text(name, "PLATWHL.EXE") || is_text(name, "PLATWHL");
}

static int original_file(struct rdchup_text name, int missing_platform)
{
    return !winhid_file(name) && (!missing_platform || !platform_file(name));
}

static int mouse_value_is(struct rdchup_text value, unsigned index)
{
    value = unquote(value);
    if (index == 0) value = file_name(value);
    return is_text(value, mouse_values[index]);
}

static struct ini_value ini_get(const char *ini, const char *section, const char *key)
{
    static const struct ini_value absent = { { 0, 0 }, { 0, 0 }, { 0, 0 } };
    struct ini_value match;
    const char *line, *end, *p, *separator;
    int in_section = 0;

    while (*ini) {
        line = ini;
        while (*ini && *ini != '\r' && *ini != '\n') ini++;
        end = ini;
        if (*ini == '\r') ini++;
        if (*ini == '\n') ini++;
        p = line;
        while (p < end && is_space(*p)) p++;
        if (p == end || *p == ';') continue;
        if (*p == '[') {
            if (in_section) break;
            separator = ++p;
            while (separator < end && *separator != ']') separator++;
            in_section = separator != end && is_text(trim(p, separator), section);
        } else if (in_section) {
            separator = p;
            while (separator < end && *separator != '=') separator++;
            if (separator != end && is_text(trim(p, separator), key)) {
                match.line = span(line, (unsigned)(end - line));
                match.raw = span(separator + 1, (unsigned)(end - separator - 1));
                match.value = trim(separator + 1, end);
                return match;
            }
        }
    }
    return absent;
}

static struct rdchup_text next_program(struct rdchup_text, unsigned *);

static int mouse_list_valid(struct rdchup_text list, int missing_platform)
{
    struct rdchup_text entry;
    unsigned offset = 0;

    while ((entry = next_program(list, &offset)).length)
        if (!original_file(entry, missing_platform)) return 0;
    return 1;
}

static int mouse_backup_valid(const char *ini, int missing_platform)
{
    struct ini_value mouse = ini_get(ini, backup_section, mouse_saves[0]);
    struct ini_value enh = ini_get(ini, backup_section, mouse_saves[2]);
    struct rdchup_text name = binding_filename(mouse.value);

    if (name.length <= 4 || !enh.line.data) return 0;
    return is_text(span(name.data + name.length - 4, 4), ".drv") &&
           !is_text(name, "platmou.drv") && original_file(mouse.value, missing_platform) &&
           mouse_list_valid(enh.value, missing_platform);
}

static void add_edit(struct rdchup_plan *plan, const char *section, const char *key,
                     enum rdchup_ini_op op, struct rdchup_text text)
{
    struct rdchup_ini_edit *edit = &plan->edits[plan->edit_count++];
    edit->section = section;
    edit->key = key;
    edit->op = op;
    edit->text = text;
}

static void clear_edit(struct rdchup_plan *plan, const char *section, const char *key)
{
    add_edit(plan, section, key, RDCHUP_DELETE, span(0, 0));
}

/* A bound original needs its INF; the loader is optional, since an INF
   such as MACHINE.INF binds a System-class SMBus controller with no
   DevLoader (docs/using/rdchid-install.md: such a controller is bound,
   and its INF saved and applied again on removal). */
static int valid_smbus_binding(const struct rdchup_smbus_binding *b, int missing_platform)
{
    if (b->state == RDCHUP_SMBUS_UNBOUND)
        return (!b->inf || !*b->inf) && (!b->driver || !*b->driver);
    return b->state == RDCHUP_SMBUS_BOUND && b->inf && *b->inf &&
           original_file(string(b->inf), missing_platform) &&
           (!b->driver || !*b->driver || original_file(string(b->driver), missing_platform));
}

static int reduced_platform(const struct rdchup_input *in)
{
    const unsigned long high = PLAT_FIRST_REDUCED_FILE_VERSION >> 32;
    const unsigned long low = PLAT_FIRST_REDUCED_FILE_VERSION & 0xffffffffUL;

    return in->platform_present &&
           (in->platform.high > high ||
            (in->platform.high == high && in->platform.low >= low));
}

static int obsolete_smbus_binding(const struct rdchup_smbus_binding *b)
{
    return (b->driver && is_text(binding_filename(string(b->driver)), "plat.vxd")) ||
           (b->inf && is_text(binding_filename(string(b->inf)), "platdev.inf"));
}

static void absent_values(const char *const *values, unsigned present, const char **out)
{
    unsigned i;

    for (i = 0; values[i]; i++)
        if (!(present & (1U << i))) *out++ = values[i];
    *out = 0;
}

static const char *live_class(const struct rdchup_node *node)
{
    if (node->class_driver) return node->class_driver;
    return node->kind == RDCHUP_PS2_MOUSE ? node->ps2_driver : 0;
}

static int plan_smbus(const struct rdchup_input *in, struct rdchup_plan *plan,
                      const struct rdchup_node *node, int restore)
{
    const struct rdchup_smbus_binding *backup = 0, *entry;
    struct rdchup_smbus_target *target;
    static const struct rdchup_smbus_binding unbound = { 0, RDCHUP_SMBUS_UNBOUND, 0, 0 };
    unsigned i;
    struct rdchup_text loader = node->devloader ? string(node->devloader) : span(0, 0);
    int own = is_text(loader, "rdchid.vxd");
    int missing_platform = restore && !in->platform_present;
    /* A removal cleared it for its saved original and did not see that bound:
       whatever is there now, it still gets it. */
    int handback = restore && node->handback;

    /* Foreign owners do not need a backup or a binding change. */
    if (!own && !handback && (restore || loader.length))
        return 1;
    if (!node->smbus.instance || !*node->smbus.instance ||
        (!own && !restore && !valid_smbus_binding(&node->smbus, 0)) ||
        (in->smbus_backup_count && !in->smbus_backup)) return 0;
    for (i = 0; i < in->smbus_backup_count; i++) {
        entry = &in->smbus_backup[i];
        if (!entry->instance || !is_text(string(node->smbus.instance), entry->instance))
            continue;
        if (backup || !valid_smbus_binding(entry,
                missing_platform && !obsolete_smbus_binding(entry))) return 0;
        backup = entry;
    }
    if (restore && !own && (!backup || backup->state != RDCHUP_SMBUS_BOUND ||
                            obsolete_smbus_binding(backup)))
        return 1;
    if (own && !backup) {
        if (!reduced_platform(in)) return 0;
        if (!restore) {
            if (plan->smbus_count == RDCHUP_MAX_SMBUS) return 0;
            plan->smbus[plan->smbus_count] = unbound;
            plan->smbus[plan->smbus_count++].instance = node->smbus.instance;
            return 1;
        }
        backup = &unbound;
    }
    if (!restore && own) return 1;
    if (plan->smbus_target_count == RDCHUP_MAX_SMBUS) return 0;
    for (i = 0; i < plan->smbus_target_count; i++)
        if (is_text(string(node->smbus.instance), plan->smbus_targets[i].instance))
            return 0;
    target = &plan->smbus_targets[plan->smbus_target_count++];
    target->instance = node->smbus.instance;
    target->live_class = live_class(node);
    if (!restore && backup) return 1;
    if (!restore) backup = &node->smbus;
    if (plan->smbus_count == RDCHUP_MAX_SMBUS) return 0;
    plan->smbus[plan->smbus_count] =
        restore && obsolete_smbus_binding(backup) ? unbound : *backup;
    plan->smbus[plan->smbus_count].instance = node->smbus.instance;
    if (restore) {
        /* The saved INF and loader describe a rebind, with no value export
           to merge. Clear the current binding metadata before applying it. */
        plan->smbus_delete[plan->smbus_count] = binding_values;
    }
    plan->smbus_count++;
    return 1;
}

static int read_node(const struct rdchup_registry *reg, unsigned index, struct rdchup_node *node)
{
    static const struct rdchup_node empty = { 0 };

    *node = empty;
    return reg->node(reg->context, index, node);
}

static enum rdchup_result preflight_devices(const struct rdchup_registry *reg, int restore)
{
    struct rdchup_node node;
    unsigned i;
    int rc, inconsistent = 0;

    for (i = 0; (rc = read_node(reg, i, &node)) > 0; i++) {
        struct rdchup_text loader = string(node.devloader ? node.devloader : "");
        struct rdchup_text driver = string(node.smbus.driver ? node.smbus.driver : "");

        if (!restore &&
            (((node.kind == RDCHUP_PS2_MOUSE || node.kind == RDCHUP_SMBUS) &&
              is_text(binding_filename(loader), "plat.vxd")) ||
             (node.kind == RDCHUP_SMBUS && is_text(binding_filename(driver), "plat.vxd"))))
            return RDCHUP_REFUSE_OLD_PLATFORM;
        if (node.kind != RDCHUP_SMBUS || (restore && node.handback)) continue;
        if ((loader.length && driver.length && !is_text(loader, node.smbus.driver)) ||
            (node.smbus.state == RDCHUP_SMBUS_UNBOUND &&
             (loader.length || !valid_smbus_binding(&node.smbus, 0))) ||
            (node.smbus.state == RDCHUP_SMBUS_BOUND &&
             ((loader.length && !driver.length) || !node.smbus.inf || !*node.smbus.inf)) ||
            (!loader.length && is_text(binding_filename(driver), "rdchid.vxd")))
            inconsistent = 1;
    }
    if (rc < 0) return RDCHUP_READ_ERROR;
    return inconsistent ? RDCHUP_BACKUP_ERROR : RDCHUP_OK;
}

static enum rdchup_result read_devices(const struct rdchup_input *in, struct rdchup_plan *plan,
                                       struct device_state *state, int restore)
{
    const struct rdchup_registry *reg = &in->registry;
    struct rdchup_node node;
    unsigned i, j;
    int rc;
    static const struct device_state empty = { 0 };

    *state = empty;
    for (i = 0; (rc = read_node(reg, i, &node)) > 0; i++) {
        struct rdchup_text loader = node.devloader ? string(node.devloader) : span(0, 0);

        if (node.kind == RDCHUP_PS2_MOUSE) {
            int own = is_text(loader, "rdchid.vxd");

            if (!own && (restore || (loader.length && !is_text(loader, "*vmouse"))))
                continue;
            if (!node.ps2_instance || !*node.ps2_instance ||
                plan->ps2_count == RDCHUP_MAX_PS2) {
                state->ps2_error = 1;
                continue;
            }
            for (j = 0; j < plan->ps2_count; j++)
                if (is_text(string(node.ps2_instance), plan->ps2[j].instance)) break;
            if (j == plan->ps2_count) {
                state->ps2_nodes[j] = node;
                plan->ps2[plan->ps2_count++].instance = node.ps2_instance;
            } else {
                state->ps2_error = 1;
            }
        } else if (node.kind == RDCHUP_SMBUS) {
            if (!plan_smbus(in, plan, &node, restore)) state->smbus_error = 1;
        }
    }
    return rc < 0 ? RDCHUP_READ_ERROR : RDCHUP_OK;
}

static unsigned backup_slot(const struct rdchup_text *files)
{
    unsigned i;
    for (i = 0; i < RDCHUP_BACKUPS; i++)
        if (files[i].length) break;
    return i;
}

static int save_mouse(const struct rdchup_input *in, struct rdchup_plan *plan)
{
    struct ini_value old;
    unsigned i;

    for (i = 0; i < sizeof(mouse_keys) / sizeof(mouse_keys[0]); i++) {
        old = ini_get(in->system_ini, mouse_sections[i], mouse_keys[i]);
        if (i == 2 && !mouse_list_valid(old.value, 0)) return 0;
        /* An empty backup tells uninstall to remove the installed value. */
        add_edit(plan, backup_section, mouse_saves[i], RDCHUP_SET,
                 old.raw.data ? old.raw : string(""));
    }
    return 1;
}

static int reg_line(const char **cursor, const char *end, struct rdchup_text *line)
{
    const char *start = *cursor, *p = start;

    while (p < end && ((unsigned char)*p >= ' ' || *p == '\t')) p++;
    *line = trim(start, p);
    if (p < end && *p == '\r') p++;
    if (p == end || *p != '\n') return 0;
    *cursor = p + 1;
    return 1;
}

static const char *reg_quoted(const char *p, const char *end)
{
    if (p == end || *p++ != '"') return 0;
    while (p < end) {
        if (*p == '"') return p + 1;
        if (*p++ == '\\') {
            if (p == end || (*p != '\\' && *p != '"')) return 0;
            p++;
        }
    }
    return 0;
}

static const char *reg_digits(const char *p, const char *end)
{
    while (p < end && ((*p >= '0' && *p <= '9') || (lower(*p) >= 'a' && lower(*p) <= 'f'))) p++;
    return p;
}

static int reg_hex(const char *p, const char *end, const char **cursor, const char *limit)
{
    struct rdchup_text line;
    const char *next;

    if (p == end) return 1;
    for (;;) {
        next = reg_digits(p, end);
        if (next - p != 2) return 0;
        if (next == end) return 1;
        if (*next++ != ',') return 0;
        while (next < end && is_space(*next)) next++;
        if (end - next == 1 && *next == '\\') {
            if (!reg_line(cursor, limit, &line)) return 0;
            p = line.data;
            end = p + line.length;
        } else {
            p = next;
        }
    }
}

struct reg_value {
    struct rdchup_text name, quoted;
    int deleted;
};

static int reg_value(struct rdchup_text line, const char **cursor, const char *limit,
                     struct reg_value *value)
{
    const char *p = line.data, *end = p + line.length, *name_end, *digits;
    name_end = *p == '@' ? p + 1 : reg_quoted(p, end);
    if (!name_end) return 0;
    value->name = *p == '@' ? span(0, 0) : span(p + 1, (unsigned)(name_end - p - 2));
    value->quoted = span(0, 0);
    value->deleted = 0;
    p = name_end;
    while (p < end && is_space(*p)) p++;
    if (p == end || *p++ != '=') return 0;
    while (p < end && is_space(*p)) p++;
    if (p == end) return 0;
    if (*p == '"') {
        if (reg_quoted(p, end) != end) return 0;
        value->quoted = span(p + 1, (unsigned)(end - p - 2));
        return 1;
    }
    if (*p == '-') {
        value->deleted = 1;
        return end - p == 1;
    }
    if (end - p >= 6 && is_text(span(p, 6), "dword:"))
        return end - p == 14 && reg_digits(p + 6, end) == end;
    if (end - p < 4 || !is_text(span(p, 3), "hex")) return 0;
    p += 3;
    if (*p == '(') {
        digits = ++p;
        p = reg_digits(p, end);
        if (p == digits || p == end || *p++ != ')') return 0;
    }
    return p < end && *p == ':' && reg_hex(p + 1, end, cursor, limit);
}

static int reg_root(struct rdchup_text key)
{
    static const char *const roots[] = {
        "HKEY_LOCAL_MACHINE", "HKEY_CLASSES_ROOT", "HKEY_CURRENT_USER",
        "HKEY_USERS", "HKEY_CURRENT_CONFIG", "HKEY_DYN_DATA"
    };
    unsigned i, n = 0;

    while (n < key.length && key.data[n] != '\\') n++;
    for (i = 0; i < sizeof(roots) / sizeof(roots[0]); i++)
        if (is_text(span(key.data, n), roots[i])) return 1;
    return 0;
}

static int reg_heading(struct rdchup_text line, struct rdchup_text *key)
{
    if (line.length < 3 || line.data[line.length - 1] != ']') return 0;
    *key = span(line.data + 1, line.length - 2);
    return reg_root(*key);
}

static unsigned reg_depth(struct rdchup_text key)
{
    unsigned i, depth = 1;

    for (i = 0; i < key.length; i++)
        if (key.data[i] == '\\') depth++;
    return depth;
}

/* A class instance is class\instance, excluding its subkeys. */
static int class_instance(struct rdchup_text name)
{
    unsigned i;

    for (i = 0; i < name.length && name.data[i] != '\\'; i++) {}
    if (!i || i + 1 >= name.length) return 0;
    for (i++; i < name.length; i++)
        if (name.data[i] == '\\') return 0;
    return 1;
}

static int reg_name_is(struct rdchup_text key, struct rdchup_text name, int escaped)
{
    unsigned i, j;

    for (i = 0, j = 0; i < name.length && j < key.length; i++, j++) {
        if (escaped && name.data[i] == '\\') {
            /* reg_quoted has already validated the escape. */
            if (++i == name.length) return 0;
        }
        if (lower(name.data[i]) != lower(key.data[j])) return 0;
    }
    return i == name.length && j == key.length;
}

struct reg_match {
    struct rdchup_text section, key, driver;
    unsigned count, present;
    int platform_reference;
};

enum reg_lookup { REG_ENUM, REG_CLASS, REG_CLASS_ESCAPED };

static int record_value(struct reg_match *match, enum reg_lookup lookup,
                        const struct reg_value *value)
{
    const char *const *names = lookup == REG_ENUM ? binding_values.enum_values :
                                                   binding_values.class_values;
    unsigned i;

    for (i = 0; names[i]; i++) {
        if (!is_text(value->name, names[i])) continue;
        if (value->deleted)
            match->present &= ~(1U << i);
        else
            match->present |= 1U << i;
        break;
    }
    if (lookup == REG_ENUM && is_text(value->name, "Driver")) {
        if (match->driver.data || !value->quoted.data) return 0;
        match->driver = value->quoted;
    }
    if (lookup != REG_ENUM && !value->deleted &&
        (is_text(value->name, "DevLoader") || is_text(value->name, "InfPath"))) {
        /* REGEDIT4 exports these binding values as strings. Reject other
           encodings so a loader name cannot evade the original check. */
        if (!value->quoted.data || winhid_file(value->quoted)) return 0;
        if (platform_file(value->quoted)) match->platform_reference = 1;
    }
    return 1;
}

/* Return 0 for a missing key and -1 for an invalid export. */
static int reg_find(struct rdchup_text file, enum reg_lookup lookup,
                    struct rdchup_text name, struct reg_match *match)
{
    static const struct reg_match empty = { 0 };
    struct reg_value value;
    struct rdchup_text line, key;
    const char *p = file.data, *end, *start;
    const char *prefix = lookup == REG_ENUM ? enum_root : class_root;
    unsigned prefix_len = string(prefix).length;
    unsigned enum_depth = lookup == REG_ENUM ? reg_depth(name) : 0;
    int in_key = 0, selected = 0;

    if (!file.length) return 0;
    if (!p) return -1;
    end = p + file.length;
    if (!reg_line(&p, end, &line) || !is_text(line, "REGEDIT4")) return -1;
    *match = empty;
    while (p < end) {
        start = p;
        if (!reg_line(&p, end, &line)) return -1;
        if (!line.length || line.data[0] == ';') continue;
        if (line.data[0] == '[') {
            if (selected) match->section.length = (unsigned)(start - match->section.data);
            if (!reg_heading(line, &key)) return -1;
            in_key = 1;
            selected = 0;
            if (key.length <= prefix_len || !is_text(span(key.data, prefix_len), prefix))
                continue;
            key = span(key.data + prefix_len, key.length - prefix_len);
            /* Ancestors and descendants do not make a legacy pair ambiguous. */
            if (lookup == REG_ENUM ? reg_depth(key) != enum_depth : !class_instance(key))
                continue;
            match->count++;
            if (name.data && !reg_name_is(key, name, lookup == REG_CLASS_ESCAPED)) continue;
            if (match->section.data) {
                if (name.data) return -1;
                continue;
            }
            selected = 1;
            match->section.data = start;
            match->key = key;
        } else if (!in_key || !reg_value(line, &p, end, &value) ||
                   (selected && !record_value(match, lookup, &value))) {
            return -1;
        }
    }
    if (selected) match->section.length = (unsigned)(end - match->section.data);
    return match->section.data != 0;
}

static struct rdchup_text reg_subkey(struct rdchup_text key, const char *root,
                                     unsigned root_len, struct rdchup_text parent)
{
    if (key.length <= root_len || !is_text(span(key.data, root_len), root))
        return span(0, 0);
    key = span(key.data + root_len, key.length - root_len);
    if (key.length <= parent.length || key.length - parent.length < 2 ||
        key.data[parent.length] != '\\' ||
        !reg_name_is(span(key.data, parent.length), parent, 0))
        return span(0, 0);
    return span(key.data + parent.length + 1, key.length - parent.length - 1);
}

int rdchup_ps2_next_subkey(const struct rdchup_ps2_restore *pair, unsigned *offset,
                           struct rdchup_ps2_subkey *subkey)
{
    struct rdchup_text file = pair->export_text, instance, line, key, relative;
    const char *p, *end, *start, *section = 0;

    if (*offset >= file.length) return 0;
    instance = string(pair->instance);
    p = file.data + *offset;
    end = file.data + file.length;
    /* The planner validated the export. Iterate its sections without
       requiring descendants to be contiguous or copying their values. */
    while (p < end) {
        start = p;
        if (!reg_line(&p, end, &line)) return 0;
        if (!line.length || line.data[0] != '[') continue;
        if (section) {
            p = start;
            break;
        }
        if (!reg_heading(line, &key)) return 0;
        relative = reg_subkey(key, class_root, sizeof(class_root) - 1, pair->class_key);
        subkey->in_class = relative.data != 0;
        if (!relative.data)
            relative = reg_subkey(key, enum_root, sizeof(enum_root) - 1, instance);
        if (relative.data) {
            subkey->relative = relative;
            section = start;
        }
    }
    *offset = (unsigned)(p - file.data);
    if (!section) return 0;
    subkey->section = span(section, (unsigned)(p - section));
    return 1;
}

/* A missing record can be captured. An invalid or duplicate record must
   stay an error, since the live binding may no longer be the original. */
static int saved_ps2(const struct rdchup_input *in, struct rdchup_text instance,
                     struct rdchup_text *file)
{
    const struct rdchup_ps2_backup *entry;
    unsigned i;

    *file = span(0, 0);
    if (in->ps2_backup_count && !in->ps2_backup) return -1;
    for (i = 0; i < in->ps2_backup_count; i++) {
        entry = &in->ps2_backup[i];
        if (!entry->instance || !is_text(instance, entry->instance)) continue;
        if (file->length || !entry->contents.data || !entry->contents.length) return -1;
        *file = entry->contents;
    }
    return file->length != 0;
}

static int plan_ps2_instance(const struct rdchup_input *in, struct rdchup_ps2_restore *entry,
                             const struct rdchup_node *node, struct rdchup_text legacy,
                             int bind_ps2)
{
    struct rdchup_text instance = string(entry->instance), file = legacy;
    struct rdchup_text loader = node->devloader ? string(node->devloader) : span(0, 0);
    struct reg_match enumeration, class;
    const char *driver = live_class(node);
    int own = is_text(loader, "rdchid.vxd");
    int allow_missing_driver = bind_ps2 && !own, live_export = 0;
    int found = reg_find(file, REG_ENUM, instance, &enumeration);

    if (found < 0) return 0;
    if (!found) {
        found = saved_ps2(in, instance, &file);
        if (found < 0) return 0;
        if (found) {
            allow_missing_driver = 0;
        } else {
            if (!bind_ps2 || own) return 0;
            if (!in->registry.export_ps2 ||
                in->registry.export_ps2(in->registry.context, node, &file) != 1) return 0;
            allow_missing_driver = 0;
            live_export = 1;
            entry->save_pair = 1;
        }
        if (reg_find(file, REG_ENUM, instance, &enumeration) != 1) return 0;
    }
    if (enumeration.driver.data) {
        if (reg_find(file, REG_CLASS_ESCAPED, enumeration.driver, &class) != 1) return 0;
    } else {
        if (!allow_missing_driver) return 0;
        /* Legacy exports can omit Driver. The live value can identify the
           original class when the export contains more than one pair. */
        if (enumeration.count != 1 || reg_find(file, REG_CLASS, span(0, 0), &class) != 1 ||
            class.count != 1) {
            if (!driver || reg_find(file, REG_CLASS, string(driver), &class) != 1)
                return 0;
        }
        entry->driver_to_save = class.key;
    }
    if (class.platform_reference && (live_export || (!bind_ps2 && !in->platform_present)))
        return 0;
    if (!bind_ps2) {
        absent_values(binding_values.class_values, class.present, entry->deletes.class_values);
        absent_values(binding_values.class_values, class.present, entry->destination_class_values);
        absent_values(binding_values.enum_values, enumeration.present, entry->deletes.enum_values);
        /* RDCMOU.INF [RDC.IRQ] adds a hardware resource configuration.
           A merge alone would keep installed entries the original omits. */
        entry->replace_enum_subkey = "LogConfig";
    }
    entry->export_text = file;
    entry->enum_section = enumeration.section;
    entry->class_section = class.section;
    entry->class_key = class.key;
    return 1;
}

static int plan_ps2(const struct rdchup_input *in, struct rdchup_plan *plan,
                    const struct device_state *devices, int bind_ps2)
{
    struct rdchup_text legacy = { 0, 0 };
    struct rdchup_ps2_restore *entry;
    const char *backup_name = 0;
    unsigned i, slot = backup_slot(in->rdchps);

    /* Lower-priority legacy files never supply pairs missing from the
       selected generation. New pairs belong to the instance-keyed set. */
    if (slot != RDCHUP_BACKUPS) {
        legacy = in->rdchps[slot];
        backup_name = backup_names[slot];
    }
    for (i = 0; i < plan->ps2_count; i++) {
        entry = &plan->ps2[i];
        if (!plan_ps2_instance(in, entry, &devices->ps2_nodes[i], legacy, bind_ps2))
            return 0;
        if (!entry->save_pair && entry->driver_to_save.data) plan->ps2_backup_name = backup_name;
    }
    return 1;
}

static enum rdchup_result plan_class_keys(const struct rdchup_registry *reg,
                                          struct rdchup_plan *plan,
                                          const struct device_state *devices, int restore)
{
    struct rdchup_node node;
    struct rdchup_ps2_restore *pair;
    struct rdchup_smbus_target *target;
    struct rdchup_text key;
    const char *driver, *current;
    unsigned n, i, j;
    int rc;

    if (!plan->ps2_count && !plan->smbus_target_count) return RDCHUP_OK;
    /* Skipped nodes can own either a saved destination or a live key that
       would otherwise be cleaned or rebound in place. */
    for (n = 0; (rc = read_node(reg, n, &node)) > 0; n++) {
        driver = live_class(&node);
        if (!driver || !*driver) continue;
        key = string(driver);
        for (i = 0; i < plan->ps2_count; i++) {
            pair = &plan->ps2[i];
            if (node.kind == RDCHUP_PS2_MOUSE && node.ps2_instance &&
                is_text(string(node.ps2_instance), pair->instance)) continue;
            current = live_class(&devices->ps2_nodes[i]);
            if (current && is_text(key, current)) {
                if (restore)
                    pair->deletes.class_values[0] = 0;
                else
                    pair->allocate_class = 1;
            }
            if (restore && reg_name_is(pair->class_key, key, 0))
                pair->allocate_class = 1;
        }
        for (i = 0; i < plan->smbus_target_count; i++) {
            target = &plan->smbus_targets[i];
            if (!target->live_class || !is_text(key, target->live_class)) continue;
            if (node.kind == RDCHUP_SMBUS && node.smbus.instance &&
                is_text(string(node.smbus.instance), target->instance)) continue;
            if (restore) plan->smbus_delete[i].class_values[0] = 0;
            target->allocate_class = !restore || plan->smbus[i].state == RDCHUP_SMBUS_BOUND;
        }
    }
    if (rc < 0) return RDCHUP_READ_ERROR;

    /* A pair displaced by a live owner cannot reserve its saved key ahead
       of the live owner or of any other pair that can use that key. */
    if (restore) {
        for (i = 0; i < plan->ps2_count; i++) {
            pair = &plan->ps2[i];
            if (pair->allocate_class) continue;
            for (j = 0; j < i; j++) {
                if (!plan->ps2[j].allocate_class &&
                    reg_name_is(plan->ps2[j].class_key, pair->class_key, 0)) {
                    pair->allocate_class = 1;
                    break;
                }
            }
        }
    }
    return RDCHUP_OK;
}

static int list_delimiter(char ch)
{
    return is_space(ch) || ch == ',';
}

static struct rdchup_text next_program(struct rdchup_text list, unsigned *offset)
{
    unsigned i = *offset, start, close;

    while (i < list.length && list_delimiter(list.data[i])) i++;
    start = i;
    if (i < list.length && is_quote(list.data[i])) {
        close = i + 1;
        while (close < list.length && list.data[close] != list.data[start]) close++;
        if (close < list.length &&
            (close + 1 == list.length || list_delimiter(list.data[close + 1])))
            i = close + 1;
    }
    while (i < list.length && !list_delimiter(list.data[i])) i++;
    *offset = i;
    return start == i ? span(0, 0) : span(list.data + start, i - start);
}

static int path_separator(char ch)
{
    return ch == '\\' || ch == '/';
}

static int program_is(struct rdchup_text entry, const char *name,
                      struct rdchup_text directory)
{
    struct rdchup_text file;
    unsigned folder_length, i;

    entry = unquote(entry);
    file = file_name(entry);
    if (file.length > 4 && is_text(span(file.data + file.length - 4, 4), ".exe"))
        file.length -= 4;
    if (!is_text(file, name)) return 0;
    if (entry.data == file.data) return 1;

    /* A drive-relative or root-relative path cannot identify a file in
       the system directory just by its basename. */
    folder_length = (unsigned)(file.data - entry.data) - 1;
    if (!directory.length || !path_separator(entry.data[folder_length])) return 0;
    while (directory.length && path_separator(directory.data[directory.length - 1]))
        directory.length--;
    if (folder_length != directory.length) return 0;
    for (i = 0; i < folder_length; i++) {
        if (path_separator(entry.data[i]) && path_separator(directory.data[i])) continue;
        if (lower(entry.data[i]) != lower(directory.data[i])) return 0;
    }
    return 1;
}

static int list_starts(struct rdchup_text list, const char *name,
                       struct rdchup_text directory)
{
    struct rdchup_text entry;
    unsigned offset = 0;

    while ((entry = next_program(list, &offset)).length)
        if (program_is(entry, name, directory)) return 1;
    return 0;
}

static int append_text(char *buffer, unsigned capacity, unsigned *used,
                       struct rdchup_text text)
{
    unsigned i;

    if (text.length >= capacity - *used) return 0;
    for (i = 0; i < text.length; i++) buffer[(*used)++] = text.data[i];
    return 1;
}

static int edit_wheel_list(struct rdchup_text list, const char *remove,
                           struct rdchup_text directory, struct rdchup_text append_directory,
                           char *buffer, unsigned capacity, struct rdchup_text *out)
{
    struct rdchup_text entry, separator = { 0, 0 };
    unsigned offset = 0, used = 0, before;
    int skipping = 0;

    if (!append_directory.data && (!remove || !list_starts(list, remove, directory)))
        return 1;
    if (!list.data) list = string("");
    for (;;) {
        before = offset;
        entry = next_program(list, &offset);
        if (!entry.length) break;
        if (!skipping)
            separator = span(list.data + before,
                             (unsigned)(entry.data - (list.data + before)));
        if (remove && program_is(entry, remove, directory)) {
            skipping = 1;
            continue;
        }
        /* Keep the delimiter before a removed run of entries when it
           still separates two programs. */
        if ((!skipping || used) && !append_text(buffer, capacity, &used, separator)) return 0;
        if (!append_text(buffer, capacity, &used, entry)) return 0;
        skipping = 0;
    }
    if (!skipping && !append_text(buffer, capacity, &used, span(list.data + before, offset - before)))
        return 0;
    if (append_directory.data) {
        if (used && !list_delimiter(buffer[used - 1]) &&
            !append_text(buffer, capacity, &used, string(" "))) return 0;
        if (!append_text(buffer, capacity, &used, append_directory)) return 0;
        if (append_directory.length &&
            !path_separator(append_directory.data[append_directory.length - 1]) &&
            !append_text(buffer, capacity, &used, string("\\"))) return 0;
        if (!append_text(buffer, capacity, &used, string("RDCWHL.EXE"))) return 0;
    }
    buffer[used] = 0;
    *out = span(buffer, used);
    return 1;
}

static int plan_wheel(const struct rdchup_input *in, struct rdchup_plan *plan,
                      int installing)
{
    struct rdchup_text load = ini_get(in->win_ini, "windows", "load").raw;
    struct rdchup_text run = ini_get(in->win_ini, "windows", "run").raw;
    struct rdchup_text directory = string(in->system_directory ? in->system_directory : "");
    struct rdchup_text absent = { 0, 0 }, append_directory = absent;
    struct ini_value created = ini_get(in->system_ini, backup_section, new_wheel_load);
    const char *remove = installing ? 0 : "RDCWHL";
    int append = installing && !list_starts(load, "RDCWHL", directory) &&
                 !list_starts(run, "RDCWHL", directory);
    unsigned i;

    if (append) {
        if (!directory.length) return 0;
        append_directory = directory;
        for (i = 0; i < directory.length; i++) {
            if (!list_delimiter(directory.data[i])) continue;
            /* Win9x searches the system directory for bare load= names. */
            append_directory = string("");
            break;
        }
    }
    if (!edit_wheel_list(run, remove, directory, absent,
                         plan->win_run_buffer, sizeof(plan->win_run_buffer), &plan->win_run) ||
        !edit_wheel_list(load, remove, directory, append_directory,
                         plan->win_load_buffer, sizeof(plan->win_load_buffer), &plan->win_load))
        return 0;
    plan->set_win_load = plan->win_load.data != 0;
    plan->set_win_run = plan->win_run.data != 0;
    if (installing) {
        if (append && !load.data && !created.line.data)
            add_edit(plan, backup_section, new_wheel_load, RDCHUP_SET, string("1"));
    } else {
        if (is_text(created.value, "1") && plan->set_win_load && !plan->win_load.length) {
            plan->set_win_load = 0;
            plan->delete_win_load = 1;
        }
        if (created.line.data) clear_edit(plan, backup_section, new_wheel_load);
    }
    return 1;
}

static enum rdchup_result error(struct rdchup_plan *plan, enum rdchup_result result,
                                const char *message)
{
    static const struct rdchup_plan empty = { 0 };
    *plan = empty;
    plan->message = message;
    return result;
}

int rdchup_foreign_mouse(const char *system_ini)
{
    struct rdchup_text name =
        binding_filename(ini_get(system_ini, mouse_sections[0], mouse_keys[0]).value);
    return !is_text(name, "mouse.drv") && !is_text(name, mouse_values[0]);
}

/* With [386Enh] mouse=*vmd 98 SE loads an old VMD with three services, on
   which its HID mouse driver stops Windows, and Me loads none at all. */
static int is_vmd(struct rdchup_text value)
{
    return is_text(unquote(value), "*vmd");
}

/* Windows' own line for a HID pointer without the RDC mouse driver. The caller has
   seen that mouse.drv is Windows' or ours: only they register with VMOUSE, and
   without that Windows writes *vmd back and restarts. */
static void right_mouse_line(const struct rdchup_input *in, struct rdchup_plan *plan)
{
    struct ini_value line = ini_get(in->system_ini, mouse_sections[2], mouse_keys[2]);

    if (!is_vmd(line.value)) return;
    if (!ini_get(in->system_ini, backup_section, mouse_saves[2]).line.data)
        add_edit(plan, backup_section, mouse_saves[2], RDCHUP_SET, line.raw);
    add_edit(plan, mouse_sections[2], mouse_keys[2], RDCHUP_SET, string(mouse_values[2]));
}

enum rdchup_result rdchup_install(const struct rdchup_input *in, struct rdchup_plan *plan)
{
    struct device_state devices;
    struct ini_value mouse, current;
    struct rdchup_text name;
    int old_platform, own_mouse, saved, static_only;
    enum rdchup_result result;
    unsigned i, targets = 0;

    error(plan, RDCHUP_OK, 0);
    mouse = ini_get(in->system_ini, mouse_sections[0], mouse_keys[0]);
    name = binding_filename(mouse.value);
    old_platform = in->platform_present && !reduced_platform(in);
    own_mouse = is_text(name, mouse_values[0]);
    /* Without the pointer driver, there is no reason to take over devices. */
    static_only = rdchup_foreign_mouse(in->system_ini);
    result = RDCHUP_REFUSE_OLD_PLATFORM;
    if (!old_platform && !is_text(name, "platmou.drv"))
        result = preflight_devices(&in->registry, 0);
    if (result == RDCHUP_REFUSE_OLD_PLATFORM)
        return error(plan, result, "Remove the older platform input drivers first.");
    if (result != RDCHUP_OK) return error(plan, result, 0);
    if (in->vxd_only && !static_only) {
        plan->install_vxd = 1;
        if (in->hid_mouse) right_mouse_line(in, plan);
        return RDCHUP_OK;
    }
    if (static_only) {
        plan->install_vxd = 1;
        plan->message = "The mouse driver in SYSTEM.INI (%s) is not Windows' own; "
                        "it was left as it is, and the RDC mouse driver was not installed.";
        plan->message_mouse = mouse.value.data ? mouse.value : string("");
        return RDCHUP_OK;
    }
    result = read_devices(in, plan, &devices, 0);
    if (result != RDCHUP_OK) return error(plan, result, 0);
    saved = ini_get(in->system_ini, backup_section, mouse_saves[0]).line.data != 0;
    if (own_mouse && !mouse_backup_valid(in->system_ini, 0))
        return error(plan, RDCHUP_BACKUP_ERROR, 0);
    if (!in->win_ini || !plan_wheel(in, plan, 1))
        return error(plan, RDCHUP_READ_ERROR, 0);

    if (devices.ps2_error || devices.smbus_error)
        return error(plan, RDCHUP_BACKUP_ERROR, 0);
    plan->install_vxd = 1;
    if (plan->smbus_target_count) {
        plan->smbus_inf = "RDCSMBD.INF";
        plan->smbus_id = "PCI\\CC_0C05";
    }

    if ((!own_mouse && saved && !mouse_backup_valid(in->system_ini, 0)) ||
        (!saved && !save_mouse(in, plan)) ||
        !plan_ps2(in, plan, &devices, 1))
        return error(plan, RDCHUP_BACKUP_ERROR, 0);

    result = plan_class_keys(&in->registry, plan, &devices, 0);
    if (result != RDCHUP_OK) return error(plan, result, 0);
    /* Validate the original even for an owned instance, but applying
       its INF again would overwrite the live binding's metadata. */
    for (i = 0; i < plan->ps2_count; i++) {
        if (devices.ps2_nodes[i].devloader &&
            is_text(string(devices.ps2_nodes[i].devloader), "rdchid.vxd")) continue;
        plan->ps2[targets++] = plan->ps2[i];
    }
    plan->ps2_count = targets;
    if (plan->ps2_count)
        plan->mouse_inf = "RDCMOU.INF";
    else
        plan->copy_system_files = pointer_files;
    for (i = 0; i < sizeof(mouse_keys) / sizeof(mouse_keys[0]); i++) {
        current = ini_get(in->system_ini, mouse_sections[i], mouse_keys[i]);
        if (!mouse_value_is(current.value, i))
            add_edit(plan, mouse_sections[i], mouse_keys[i], RDCHUP_SET, string(mouse_values[i]));
    }
    return RDCHUP_OK;
}

enum rdchup_result rdchup_uninstall(const struct rdchup_input *in, struct rdchup_plan *plan)
{
    struct device_state devices;
    struct ini_value mouse, old, current;
    enum rdchup_result result;
    int own_mouse, was_windows;
    unsigned i;

    error(plan, RDCHUP_OK, 0);
    was_windows = is_text(binding_filename(ini_get(in->system_ini, backup_section, mouse_saves[0]).value),
                          "mouse.drv");
    result = preflight_devices(&in->registry, 1);
    if (result != RDCHUP_OK) return error(plan, result, 0);
    if (!in->win_ini || !plan_wheel(in, plan, 0))
        return error(plan, RDCHUP_READ_ERROR, 0);
    result = read_devices(in, plan, &devices, 1);
    if (result != RDCHUP_OK) return error(plan, result, 0);
    if (devices.ps2_error || devices.smbus_error)
        return error(plan, RDCHUP_BACKUP_ERROR, 0);
    if (!plan_ps2(in, plan, &devices, 0)) return error(plan, RDCHUP_BACKUP_ERROR, 0);
    result = plan_class_keys(&in->registry, plan, &devices, 1);
    if (result != RDCHUP_OK) return error(plan, result, 0);
    plan->remove_vxd_key = "System\\CurrentControlSet\\Services\\VxD\\RDCHID";
    plan->remove_system_files = system_files;
    plan->remove_ps2_backups = backup_names;
    plan->remove_smbus_backup = 1;
    plan->remove_diagnostics_key = "Software\\RDC\\WinHid\\Diagnostics";
    if (in->remove_settings) plan->remove_settings_key = "Software\\RDC\\WinHid";
    mouse = ini_get(in->system_ini, mouse_sections[0], mouse_keys[0]);
    own_mouse = mouse_value_is(mouse.value, 0);
    if (own_mouse && !mouse_backup_valid(in->system_ini, !in->platform_present))
        return error(plan, RDCHUP_BACKUP_ERROR, 0);
    for (i = 0; i < sizeof(mouse_keys) / sizeof(mouse_keys[0]); i++) {
        old = ini_get(in->system_ini, backup_section, mouse_saves[i]);
        if (!old.line.data) continue;
        current = ini_get(in->system_ini, mouse_sections[i], mouse_keys[i]);
        /* Windows 98 and Me write *vmd over the line themselves, and so did
           the value written here before: that goes back to what was saved,
           the line or its absence. A saved *vmd does not: beside Windows'
           own mouse driver, which comes back here, it stops every USB mouse
           and the screen that goes back to Windows. */
        if (own_mouse && (mouse_value_is(current.value, i) || (i == 2 && is_vmd(current.value)))) {
            if (i == 2 && in->hid_mouse && is_vmd(old.value) && was_windows)
                add_edit(plan, mouse_sections[i], mouse_keys[i], RDCHUP_SET, string(mouse_values[i]));
            else if (old.raw.length)
                add_edit(plan, mouse_sections[i], mouse_keys[i], RDCHUP_SET, old.raw);
            else
                clear_edit(plan, mouse_sections[i], mouse_keys[i]);
        }
        clear_edit(plan, backup_section, mouse_saves[i]);
    }
    return RDCHUP_OK;
}
