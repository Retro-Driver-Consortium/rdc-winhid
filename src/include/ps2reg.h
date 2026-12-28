/* The REGEDIT4 subset used for the PS/2 pre-install export. */
#ifndef PS2REG_H
#define PS2REG_H

#define PS2_CLASS_KEY "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\"
#define PS2_ENUM_KEY "HKEY_LOCAL_MACHINE\\Enum\\"
#define PS2_BACKUP_NODES 4
/* Four nodes with a full set of escaped strings plus their key paths. */
#define PS2_REG_MAX 16384
#define PS2_BACKUP_META "\\PLATPS"
#define PS2_LEGACY_STAND_IN ";PLAT: stand-in values, the previous driver was not seen"

/* PlatAdoptPending on the Mouse class key:
   absent, "", "0"  No pending adoption (including legacy "0").
   "1"              Adoption staged.
   "2"              Real-value restore cleanup pending.
   "3"              Stand-in restore cleanup pending.
   The VxD deletes the marker last. Real-mode REGEDIT clears it to "". */
#define PS2_ADOPT_MARKER "PlatAdoptPending"
#define PS2_ADOPT_STAGED "1"
#define PS2_ADOPT_RESTORE_REAL "2"
#define PS2_ADOPT_RESTORE_STAND_IN "3"

enum { PS2_LOADER, PS2_DRIVER_DESC, PS2_INF_PATH, PS2_INF_SECTION,
       PS2_OPTIONS, PS2_DEVICE_DESC, PS2_MOUSE_DRIVER, PS2_MOUSE_TYPE, PS2_COM_INFO,
       PS2_MFG, PS2_PROVIDER, PS2_DRIVER_DATE, PS2_MATCHING_ID, PS2_VALUE_COUNT };
static const char *const ps2_value_names[] = {
    "DevLoader", "DriverDesc", "InfPath", "InfSection", "Options", "DeviceDesc",
    "MouseDriver", "MouseType", "ComInfo", "Mfg", "ProviderName", "DriverDate",
    "MatchingDeviceId"
};

struct ps2_pre_values {
    unsigned present, missing, skipped, stand_in;
    char value[PS2_VALUE_COUNT][128];
};

static int ps2_key_prefix(const char *s, const char *prefix)
{
    while (*prefix) {
        unsigned a = (unsigned char)*s++, b = (unsigned char)*prefix++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return 1;
}

static int ps2_key_is(const char *s, const char *name)
{
    return ps2_key_prefix(s, name) && !s[strlen(name)];
}

/* Return the text after an exact quoted value name, or NULL. */
static const char *ps2_reg_rhs(const char *line, const char *name)
{
    unsigned n = strlen(name);
    if (*line == '"' && ps2_key_prefix(line + 1, name) &&
        line[n + 1] == '"' && line[n + 2] == '=') return line + n + 3;
    return NULL;
}

static int ps2_reg_string(const char *s, char *out, unsigned max)
{
    unsigned n = 0;
    if (*s++ != '"') return 0;
    while (*s && *s != '"') {
        if (*s == '\\') {
            s++;
            if (*s != '\\' && *s != '"') return 0;
        }
        if (n + 1 >= max || (unsigned char)*s < 32) return 0;
        out[n++] = *s++;
    }
    if (*s != '"' || s[1]) return 0;
    out[n] = 0;
    return 1;
}

static int ps2_enum_value(unsigned i)
{
    return i == PS2_DEVICE_DESC || i == PS2_MFG;
}

#if !defined(SETUP_PS2_EXPORT)
static const char *ps2_default(unsigned i)
{
    static const char *const defaults[] = {
        "*vmouse", "Standard PS/2 Port Mouse", "MSMOUSE.INF", "StdPS2", "",
        "Standard PS/2 Port Mouse"
    };
    return i < sizeof(defaults) / sizeof(defaults[0]) ? defaults[i] : "";
}

#endif

static int ps2_class_instance(const char *s)
{
    unsigned i;
    if (strlen(s) != 10 || !ps2_key_prefix(s, "Mouse\\")) return 0;
    for (i = 6; i < 10; i++)
        if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}

#if !defined(UNINST) || defined(WINFIX_TEST)
/* Setup writes each Mouse class export immediately before its Enum section.
   A NULL driver allows that pair to match after Have Disk changes the key.
   Restore exports follow the same layout and may include a metadata subkey. */
static int ps2_parse(const char *text, const char *driver, const char *id,
                     int recovery, struct ps2_pre_values *values)
{
    static char line[320];
    const char *end;
    const unsigned required = (1U << PS2_LOADER) | (1U << PS2_DRIVER_DESC);
    unsigned len, section = 0, i;
    int long_line;
    int candidate = 0, matched = 0, exact_seen = 0;
    values->present = values->missing = values->skipped = values->stand_in = 0;
    if (!strncmp(text, "REGEDIT4\r\n", 10)) text += 10;
    else if (!strncmp(text, "REGEDIT4\n", 9)) text += 9;
    else return 0;
    while (*text) {
        end = text;
        while (*end && *end != '\n') end++;
        if (!*end) return 0;
        len = (unsigned)(end - text);
        if (len && text[len - 1] == '\r') len--;
        long_line = len >= sizeof(line);
        if (long_line) {
            if (*text == '[') {
                section = 0;
                text = end + 1;
                continue;
            }
            len = sizeof(line) - 1;
        }
        memcpy(line, text, len);
        line[len] = 0;
        text = end + 1;
        if (line[0] == '[') {
            section = 0;
            if (len < 2 || line[len - 1] != ']') return 0;
            line[len - 1] = 0;
            if (ps2_key_prefix(line + 1, PS2_CLASS_KEY)) {
                char *key = line + sizeof(PS2_CLASS_KEY);
                if (ps2_class_instance(key)) {
                    if (matched) {
                        if (driver && ps2_key_is(key, driver)) return 0;
                        continue;
                    }
                    candidate = !driver || ps2_key_is(key, driver);
                    if (!candidate) continue;
                    if (driver && exact_seen++) return 0;
                    values->present = values->missing = values->skipped = values->stand_in = 0;
                    section = 1;
                } else if (recovery && candidate && !matched && strlen(key) > 10 &&
                           ps2_key_is(key + 10, PS2_BACKUP_META)) {
                    section = 3;
                }
            } else if (ps2_key_prefix(line + 1, PS2_ENUM_KEY)) {
                if (ps2_key_is(line + sizeof(PS2_ENUM_KEY), id)) {
                    if (matched) return 0;
                    if (candidate) {
                        section = 2;
                        matched = 1;
                    }
                }
                candidate = 0;
            }
        } else if (section) {
            const char *mark = recovery && section != 2 ? ps2_reg_rhs(line, "PlatBackup") : NULL;
            if (mark && ps2_key_is(mark, "\"stand-in\"")) values->stand_in = 1;
            if (section == 3) continue;
            for (i = 0; i < PS2_VALUE_COUNT; i++) {
                const char *rhs;
                if ((section == 2) != ps2_enum_value(i)) continue;
                rhs = ps2_reg_rhs(line, ps2_value_names[i]);
                if (!rhs) continue;
                if ((values->present | values->missing | values->skipped) & (1U << i)) return 0;
                if (recovery && (rhs[0] == '-' && !rhs[1])) values->missing |= 1U << i;
                else {
                    if (!long_line && ps2_reg_string(rhs, values->value[i], sizeof(values->value[i])))
                        values->present |= 1U << i;
                    else if (i > PS2_DEVICE_DESC)
                        values->skipped |= 1U << i;
                    else return 0;
                }
            }
        }
    }
    return matched && (values->present & required) == required;
}
#endif
#endif
