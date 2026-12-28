/* winfix.h - the file-name and WIN4G ownership checks of winsetup.c, shared with the host
   test (test/winfix.c). Static, so each user compiles its own copy. */
#ifndef WINFIX_H
#define WINFIX_H

/* the file name component of a path (drive and directory part stripped) */
static const char *base(const char *p)
{
    const char *b = p;
    for (; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            b = p + 1;
    return b;
}

#include "platid.h"
#if !defined(UNINST) && !defined(WINFIX_TEST)
#define SETUP_PS2_EXPORT
#endif
#include "ps2reg.h"

/* Insert an entry in [rename], preserving the other bytes. Return the new
   length, the old length for a duplicate, or 0 if the entry will not fit. */
static size_t wininit_add_rename(char *text, size_t len, size_t capacity,
                                const char *entry)
{
    static const char section[] = "[rename]\r\n";
    const char *line = text, *end = memchr(text, '\x1A', len);
    size_t entry_len = strlen(entry), pos, header, separator, extra;
    int in_rename = 0;

    if (!end) end = text + len;
    while (line < end) {
        const char *first = line, *next = memchr(line, '\n', end - line);
        const char *last = next ? next : end;
        while (first < last && (*first == ' ' || *first == '\t')) first++;
        while (last > first && (last[-1] == '\r' || last[-1] == ' ' || last[-1] == '\t'))
            last--;
        if (first < last && *first == '[' && last[-1] == ']') {
            if (in_rename) break;
            in_rename = last - first == sizeof(section) - 3 &&
                        !strnicmp(first, section, sizeof(section) - 3);
        } else if (in_rename && last - first == entry_len && !strnicmp(first, entry, entry_len)) {
            return len;
        }
        line = next ? next + 1 : end;
    }

    pos = line - text;
    header = in_rename ? 0 : sizeof(section) - 1;
    separator = pos && text[pos - 1] != '\n' ? (text[pos - 1] == '\r' ? 1 : 2) : 0;
    extra = separator + header + entry_len + 2;
    if (len > capacity || extra > capacity - len) return 0;
    memmove(text + pos + extra, text + pos, len - pos);
    memcpy(text + pos, "\r\n" + 2 - separator, separator);
    pos += separator;
    memcpy(text + pos, section, header);
    pos += header;
    memcpy(text + pos, entry, entry_len);
    memcpy(text + pos + entry_len, "\r\n", 2);
    return len + extra;
}

/* Return -1 for a truncated read, 0 at EOF, 1 for a complete line.
   Return 2 for a complete line whose value exceeded the buffer. */
static int ps2_scan_line(FILE *file, char *line, unsigned size)
{
    char *end;
    int c;
    if (!fgets(line, size, file)) return ferror(file) ? -1 : 0;
    end = strchr(line, '\n');
    if (!end) {
        do { c = fgetc(file); } while (c != EOF && c != '\n');
        if (c == EOF || line[0] == '[') return -1;
        return 2;
    } else {
        if (end > line && end[-1] == '\r') end--;
        *end = 0;
    }
    return 1;
}

#if !defined(UNINST) || defined(WINFIX_TEST)
enum ps2_preinstall_action { PS2_SETUP_DISABLED, PS2_SETUP_SKIP, PS2_SETUP_EXPORT };

static enum ps2_preinstall_action ps2_preinstall_action(int enabled, int is_9x,
                                                       const char *selected, const char *running)
{
    if (!enabled || !is_9x) return PS2_SETUP_DISABLED;
    return running && ps2_key_is(selected, running) ? PS2_SETUP_EXPORT : PS2_SETUP_SKIP;
}

struct ps2_enum_mouse {
    char id[200], driver[11], desc_line[280], mfg_line[280];
};

static int ps2_mouse_id(const char *s)
{
    static const char *const ids[] = {
        "PNP0F03", "PNP0F0B", "PNP0F0E", "PNP0F12", "PNP0F13", "PNP0F19", "PNP0F1C"
    };
    unsigned i;
    if (*s == '*') s++;
    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++)
        if (ps2_key_is(s, ids[i])) return 1;
    return 0;
}

static int ps2_mouse_ids(char *s)
{
    char *part;
    while ((part = strchr(s, ',')) != NULL) {
        *part = 0;
        if (ps2_mouse_id(s)) return 1;
        s = part + 1;
        while (*s == ' ') s++;
    }
    return ps2_mouse_id(s);
}

static int ps2_hex_digit(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* REGEDIT4 can also emit a multi-string ID as bytes on continued lines. */
static int ps2_multi_ids(FILE *file, const char *rhs)
{
    char continuation[128], ids[256];
    unsigned n = 0, i, step = 1;
    int too_long = 0;
    if (strncmp(rhs, "hex(7):", 7)) return 0;
    rhs += 7;
    while (*rhs) {
        int hi, lo;
        while (*rhs == ' ' || *rhs == '\t') rhs++;
        if (*rhs == '\\' && !rhs[1]) {
            char *end;
            if (!fgets(continuation, sizeof(continuation), file)) return -1;
            end = strchr(continuation, '\n');
            if (!end) return -1;
            if (end > continuation && end[-1] == '\r') end--;
            *end = 0;
            rhs = continuation;
            continue;
        }
        hi = ps2_hex_digit((unsigned char)*rhs++);
        if (hi < 0) return 0;
        lo = ps2_hex_digit((unsigned char)*rhs++);
        if (lo < 0) return 0;
        if (n < sizeof(ids) - 1) ids[n++] = (char)(hi * 16 + lo);
        else too_long = 1;
        if (!*rhs) break;
        if (*rhs++ != ',') return 0;
    }
    if (too_long || n < 2 || ids[n - 1] || ids[n - 2]) return 0;
    if (n >= 4 && ids[0] && !ids[1] && ids[2] && !ids[3]) step = 2;
    for (i = 0; i < n; i += step) {
        if (step == 2 && (i + 1 >= n || ids[i + 1])) return 0;
        ids[i / step] = ids[i] ? ids[i] : ',';
    }
    ids[n / step] = 0;
    return ps2_mouse_ids(ids);
}

/* Scan complete Enum sections. Require an exact Mouse class instance in
   the same section as the accepted hardware or compatible ID. */
static int ps2_enum_find(FILE *file, struct ps2_enum_mouse *mouse)
{
    char line[1024], value[512];
    int matches = 0;
    memset(mouse, 0, sizeof(*mouse));
    for (;;) {
        long pos = ftell(file);
        char *end, *id;
        const char *rhs;
        if (pos < 0) return -1;
        if (!fgets(line, sizeof(line), file)) {
            if (ferror(file) || pos == 0) return -1;
            return matches && mouse->driver[0];
        }
        end = strchr(line, '\n');
        if (!end) {
            int c;
            do { c = fgetc(file); } while (c != EOF && c != '\n');
            if (c == EOF || pos == 0) return -1;
            if (mouse->id[0] && ps2_reg_rhs(line, "Mfg"))
                strcpy(mouse->mfg_line, "\"Mfg\"=hex:00");
            if (line[0] == '[') {
                mouse->id[0] = 0;
                matches = 0;
            }
            continue;
        }
        if (end > line && end[-1] == '\r') end--;
        *end = 0;
        if (pos == 0 && strcmp(line, "REGEDIT4")) return -1;
        if (line[0] == '[') {
            if (matches && mouse->driver[0])
                return fseek(file, pos, SEEK_SET) ? -1 : 1;
            matches = 0;
            memset(mouse, 0, sizeof(*mouse));
            if (!ps2_key_prefix(line + 1, PS2_ENUM_KEY) || end[-1] != ']') continue;
            end[-1] = 0;
            id = line + sizeof(PS2_ENUM_KEY);
            if (!strchr(id, '\\') || strlen(id) >= sizeof(mouse->id)) continue;
            strcpy(mouse->id, id);
        } else if (mouse->id[0]) {
            rhs = ps2_reg_rhs(line, "Driver");
            if (rhs && ps2_reg_string(rhs, value, sizeof(value)) && ps2_class_instance(value))
                strcpy(mouse->driver, value);
            rhs = ps2_reg_rhs(line, "DeviceDesc");
            if (rhs && strlen(line) < sizeof(mouse->desc_line)) strcpy(mouse->desc_line, line);
            rhs = ps2_reg_rhs(line, "Mfg");
            if (rhs) strcpy(mouse->mfg_line, strlen(line) < sizeof(mouse->mfg_line) ?
                                            line : "\"Mfg\"=hex:00");
            rhs = ps2_reg_rhs(line, "HardwareID");
            if (!rhs) rhs = ps2_reg_rhs(line, "CompatibleIDs");
            if (rhs) {
                int matched = *rhs == '"' ? ps2_reg_string(rhs, value, sizeof(value)) && ps2_mouse_ids(value) :
                                            ps2_multi_ids(file, rhs);
                if (matched < 0) return -1;
                if (matched) matches = 1;
            }
        }
    }
}

enum ps2_pre_finish { PS2_PRE_FAILED, PS2_PRE_EMPTY, PS2_PRE_EXISTING, PS2_PRE_PUBLISH };

static enum ps2_pre_finish ps2_make_pre_finish(int scan, int saved, int already)
{
    if (scan != 0) return PS2_PRE_FAILED;
    if (saved) return PS2_PRE_PUBLISH;
    return already ? PS2_PRE_EXISTING : PS2_PRE_EMPTY;
}

/* Retain only tracked values. A binary placeholder distinguishes an oversized
   optional value from an absent one in the PRE. */
static int ps2_read_class_export(FILE *file, const char *key, char *text, unsigned size)
{
    char line[320];
    unsigned i, len;
    int rc, in_key = 0;
    if (ps2_scan_line(file, line, sizeof(line)) != 1 || strcmp(line, "REGEDIT4") ||
        strlen(key) + 14 >= size) return 0;
    len = sprintf(text, "REGEDIT4\r\n[%s]\r\n", key);
    while ((rc = ps2_scan_line(file, line, sizeof(line))) > 0) {
        if (line[0] == '[') {
            char *end = line + strlen(line) - 1;
            if (*end != ']') return 0;
            *end = 0;
            in_key = ps2_key_is(line + 1, key);
        }
        if (!in_key) continue;
        for (i = 0; i < PS2_VALUE_COUNT; i++) {
            if (ps2_enum_value(i) || !ps2_reg_rhs(line, ps2_value_names[i])) continue;
            if (rc == 2) {
                if (i <= PS2_DEVICE_DESC) return 0;
                sprintf(line, "\"%s\"=hex:00", ps2_value_names[i]);
            }
            if (len + strlen(line) + 2 >= size) return 0;
            len += sprintf(text + len, "%s\r\n", line);
            break;
        }
    }
    return !rc;
}

enum ps2_pre_result { PS2_PRE_REFUSE = -1, PS2_PRE_SAVE, PS2_PRE_ALREADY_PLAT };

static enum ps2_pre_result ps2_pre_result(const char *text, const struct ps2_enum_mouse *mouse)
{
    static struct ps2_pre_values values;
    if (!ps2_parse(text, mouse->driver, mouse->id, 0, &values)) return PS2_PRE_REFUSE;
    if ((values.present & (1U << PS2_LOADER)) &&
        ps2_key_is(values.value[PS2_LOADER], "PLAT.VXD")) return PS2_PRE_ALREADY_PLAT;
    return PS2_PRE_SAVE;
}
#endif

#if !defined(UNINST) || defined(WINFIX_TEST)
static int win4g_add_line(int file_exists, int line_present)
{
    return file_exists && !line_present;
}
#endif

/* An open file can also report INT 24h FAIL after a sharing violation. */
static int win9x_defer_delete(int live, int result, int dos_error)
{
    return live && result == -1 &&
           (dos_error == 5 || dos_error == 32 || dos_error == 33 || dos_error == 83);
}

#if defined(UNINST) || defined(WINFIX_TEST)
/* Keep WIN4G for WINUSB, WINDISK and WINAUDIO, or when PLAT has no
   ownership record. OldWin4G=0 records an added device line. */
static int win4g_remove_line(const char *old_line, int other)
{
    return old_line && !strcmp(old_line, "0") && !other;
}

static int win4g_remove(int was_there, int other)
{
    return !was_there && !other;
}

enum ps2_box_restore {
    PS2_BOX_NO_RESTORE, PS2_BOX_RESTORED, PS2_BOX_STAND_IN, PS2_BOX_REFUSE, PS2_BOX_FORCE
};

/* Real-mode REGEDIT imports plain string assignments. Keep the backup
   untouched, and prepare a second import that clears the bookkeeping. */
static int ps2_import_cleanup(FILE *out)
{
    unsigned i;
    if (fputs("\"PlatBackup\"=\"\"\r\n"
              "\"PlatBackupWritten\"=\"\"\r\n\"PlatOldMissing\"=\"\"\r\n"
              "\"PlatHadOptions\"=\"\"\r\n", out) == EOF) return 0;
    for (i = 0; i < PS2_VALUE_COUNT; i++)
        if (fprintf(out, "\"PlatOld%s\"=\"\"\r\n", ps2_value_names[i]) < 0) return 0;
    /* Leave the node adoptable only after its backup fields are clear. */
    return fputs("\"" PS2_ADOPT_MARKER "\"=\"\"\r\n", out) != EOF;
}

static int ps2_prepare_import(FILE *in, FILE *out, FILE *cleanup, int *stand_in)
{
    char line[320], value[128];
    unsigned i, required = 0;
    int section = 0, classes = 0, enums = 0;
    *stand_in = 0;
    if (!fgets(line, sizeof(line), in) || strcmp(line, "REGEDIT4\n") ||
        fputs("REGEDIT4\r\n", out) == EOF ||
        fputs("REGEDIT4\r\n", cleanup) == EOF) return 0;
    while (fgets(line, sizeof(line), in)) {
        char *end = strchr(line, '\n');
        const char *mark;
        if (!end) return 0;
        *end = 0;
        if (line[0] == '[') {
            if (end == line + 1 || end[-1] != ']' ||
                (section == 1 && required != 3)) return 0;
            end[-1] = 0;
            section = 0;
            if (ps2_key_prefix(line + 1, PS2_CLASS_KEY)) {
                if (ps2_class_instance(line + sizeof(PS2_CLASS_KEY))) {
                    if (classes != enums || fprintf(cleanup, "\r\n%s]\r\n", line) < 0 ||
                        !ps2_import_cleanup(cleanup)) return 0;
                    section = 1;
                    required = 0;
                    classes++;
                }
            } else if (ps2_key_prefix(line + 1, PS2_ENUM_KEY)) {
                if (classes != enums + 1) return 0;
                section = 2;
                enums++;
            }
            if (section && fprintf(out, "\r\n%s]\r\n", line) < 0) return 0;
            /* Set this before any driver value so an interrupted import blocks adoption. */
            if (section == 1 &&
                fputs("\"" PS2_ADOPT_MARKER "\"=\"" PS2_ADOPT_RESTORE_REAL "\"\r\n", out) == EOF) return 0;
            continue;
        }
        mark = ps2_reg_rhs(line, "PlatBackup");
        if ((mark && !strcmp(mark, "\"stand-in\"")) || !strcmp(line, PS2_LEGACY_STAND_IN))
            *stand_in = 1;
        if (!section) continue;
        for (i = 0; i < PS2_VALUE_COUNT; i++) {
            const char *rhs;
            if ((section == 2) != ps2_enum_value(i)) continue;
            rhs = ps2_reg_rhs(line, ps2_value_names[i]);
            if (!rhs) continue;
            if (i == PS2_LOADER || i == PS2_DRIVER_DESC) required |= 1U << i;
            if (!strcmp(rhs, "-")) {
                if (fprintf(out, "\"%s\"=\"%s\"\r\n", ps2_value_names[i], ps2_default(i)) < 0) return 0;
            } else if (!ps2_reg_string(rhs, value, sizeof(value)) ||
                       fprintf(out, "%s\r\n", line) < 0) return 0;
        }
    }
    return !ferror(in) && classes && classes == enums;
}

static int win9x_uninstall_allowed(int live, int is_9x, const char *selected,
                                 const char *running)
{
    return !live || !is_9x || (running && ps2_key_is(selected, running));
}

/* Finish the PS/2 restore before editing CONFIG.SYS or the INI files. */
static int win9x_restore_ready(int is_9x, const char *selected,
                              int (*restore)(const char *))
{
    return !is_9x || restore(selected) == 0;
}

static unsigned ps2_mouse_index(const char *key)
{
    return (key[6] - '0') * 1000U + (key[7] - '0') * 100U +
           (key[8] - '0') * 10U + (key[9] - '0');
}

/* Scan each scoped export once. Only referenced Mouse instances can keep the PRE. */
static int ps2_pre_is_stale(FILE *classes, FILE *enumeration)
{
    static unsigned char loaders[10000 / 8];
    char line[512], value[128];
    unsigned index = 10000;
    int rc, have_class = 0, have_enum = 0, in_enum = 0;
    memset(loaders, 0, sizeof(loaders));
    if (ps2_scan_line(classes, line, sizeof(line)) != 1 || strcmp(line, "REGEDIT4")) return 0;
    while ((rc = ps2_scan_line(classes, line, sizeof(line))) > 0) {
        const char *rhs;
        if (line[0] == '[') {
            char *end = line + strlen(line) - 1;
            if (*end != ']') return 0;
            *end = 0;
            index = 10000;
            if (ps2_key_is(line + 1, PS2_CLASS_KEY "Mouse")) have_class = 1;
            if (ps2_key_prefix(line + 1, PS2_CLASS_KEY) &&
                ps2_class_instance(line + sizeof(PS2_CLASS_KEY))) {
                index = ps2_mouse_index(line + sizeof(PS2_CLASS_KEY));
                have_class = 1;
            }
        }
        if (index == 10000) continue;
        rhs = ps2_reg_rhs(line, "DevLoader");
        if (rhs && rc == 1 && ps2_reg_string(rhs, value, sizeof(value)) &&
            ps2_key_is(value, "PLAT.VXD"))
            loaders[index / 8] |= 1U << (index % 8);
    }
    if (rc || !have_class || ps2_scan_line(enumeration, line, sizeof(line)) != 1 ||
        strcmp(line, "REGEDIT4")) return 0;
    while ((rc = ps2_scan_line(enumeration, line, sizeof(line))) > 0) {
        const char *rhs;
        if (line[0] == '[') {
            char *end = line + strlen(line) - 1;
            if (*end != ']') return 0;
            *end = 0;
            in_enum = ps2_key_prefix(line + 1, PS2_ENUM_KEY);
            if (in_enum || ps2_key_is(line + 1, "HKEY_LOCAL_MACHINE\\Enum")) have_enum = 1;
        }
        if (!in_enum || rc != 1) continue;
        rhs = ps2_reg_rhs(line, "Driver");
        if (rhs && ps2_reg_string(rhs, value, sizeof(value)) && ps2_class_instance(value)) {
            index = ps2_mouse_index(value);
            if (loaders[index / 8] & (1U << (index % 8))) return 0;
        }
    }
    return !rc && have_enum;
}

/* Only function 4's positive count confirms restoration. */
static enum ps2_box_restore ps2_box_result(unsigned long ent, unsigned res,
                                          int have_backup, int force)
{
    if (ent && res == PLAT_PS2_STAND_IN) return PS2_BOX_STAND_IN;
    if (ent && res && res < PLAT_PS2_STAND_IN) return PS2_BOX_RESTORED;
    if (!have_backup && (!ent || !res || res == 0xFFFF)) return PS2_BOX_NO_RESTORE;
    return force ? PS2_BOX_FORCE : PS2_BOX_REFUSE;
}
#endif

#endif
