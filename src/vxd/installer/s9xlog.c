/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What a run writes to RDCHINST.LOG beyond its refusals: what it started
   on, the plan, each change as it is made, and how it ended. Logging only:
   every call goes to the table underneath and returns what that returns.

   A line carries no instance id of a device (it may hold a serial number)
   and no profile folder name (the user's name). */
#include "s9xeng.h"

static const struct s9x_sys *under;
/* SYSTEM.INI and WIN.INI as last logged, so that a change names its lines. */
static struct {
    char path[S9X_PATH];
    char *text;
    unsigned long len;
} inis[2];
/* The package's folder: where the user put it may name them. */
static char package[S9X_PATH];

/* ---- lines ---- */

/* Copies in to out: an Enum path keeps its enumerator and device id, a
   profile's folder name becomes '*', and the package's folder keeps only its
   drive. */
void s9x_log_clean(const char *in, char *out, unsigned size)
{
    static const char *const buses[] = { "BIOS\\", "ACPI\\", "PCI\\", "USB\\", "HID\\", "Root\\", "SERENUM\\",
                                         "ISAPNP\\", "FDC\\", "LPTENUM\\", 0 };
    unsigned n = 0, i = 0;

    while (in[i] && n + 1 < size) {
        int k, cut = 0;
        if (package[0] && s9x_istarts(in + i, package)) {
            const char *p = package[1] == ':' ? in + i : "\\\\";
            for (k = 0; k < 2 && p[k] && n + 1 < size; k++) out[n++] = p[k];
            for (p = "\\..."; *p && n + 1 < size;) out[n++] = *p++;
            i += (unsigned)s9x_len(package);
            continue;
        }
        if (s9x_istarts(in + i, "Profiles\\")) {
            const char *p = "Profiles\\*";
            while (*p && n + 1 < size) out[n++] = *p++;
            for (i += 9; in[i] && in[i] != '\\' && in[i] != '/'; i++) {}
            continue;
        }
        for (k = 0; buses[k] && !cut; k++) {
            unsigned long m = s9x_len(buses[k]);
            unsigned j;
            if (!s9x_ieqn(in + i, buses[k], m) || (i && in[i - 1] != '\\' && in[i - 1] != ' ')) continue;
            /* The device id, then nothing of the instance. */
            for (j = i; j < i + m && n + 1 < size; j++) out[n++] = in[j];
            for (; in[j] && in[j] != '\\' && in[j] != ' ' && in[j] != ',' && n + 1 < size; j++) out[n++] = in[j];
            if (in[j] == '\\')
                for (j++; in[j] && in[j] != '\\' && in[j] != ' ' && in[j] != ',' && in[j] != ']'; j++) {}
            i = j;
            cut = 1;
        }
        if (!cut) out[n++] = in[i++];
    }
    out[n] = 0;
}

void s9x_logf(const struct s9x_sys *sys, const char *a, const char *b, const char *c)
{
    char line[512], clean[512];
    unsigned n = 0, i;
    const char *part[3];

    part[0] = a;
    part[1] = b;
    part[2] = c;
    for (i = 0; i < 3; i++) {
        const char *s = part[i];
        while (s && *s && n + 1 < sizeof(line)) line[n++] = *s++;
    }
    line[n] = 0;
    s9x_log_clean(line, clean, sizeof(clean));
    if (sys->log) sys->log(sys->ctx, clean);
}

static void add(char *line, unsigned size, const char *s)
{
    unsigned long n = s9x_len(line);
    s9x_copy(line + n, (unsigned)(size - n), s);
}

static void add_num(char *line, unsigned size, unsigned long v)
{
    char d[12];
    unsigned n = sizeof(d) - 1;
    d[n] = 0;
    do {
        d[--n] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    add(line, size, d + n);
}

/* ": OK", or what the call gave. */
static void outcome(char *line, unsigned size, int rc)
{
    if (rc == S9X_OK) add(line, size, ": OK");
    else if (rc == S9X_ABSENT) add(line, size, ": not there");
    else if (rc == S9X_INUSE) add(line, size, ": in use");
    else add(line, size, ": failed");
    s9x_logf(under, line, 0, 0);
}

/* A plan or other text of lines, each behind tag. */
void s9x_log_lines(const struct s9x_sys *sys, const char *tag, const char *text)
{
    char one[400];
    while (text && *text) {
        unsigned n = 0;
        while (*text && *text != '\n') {
            if (*text != '\r' && n + 1 < sizeof(one)) one[n++] = *text;
            text++;
        }
        if (*text) text++;
        one[n] = 0;
        if (n) s9x_logf(sys, tag, one, 0);
    }
}

/* ---- the INI files ---- */

static int has_line(const char *text, const char *line, unsigned long n)
{
    while (text && *text) {
        unsigned long m = 0;
        while (text[m] && text[m] != '\r' && text[m] != '\n') m++;
        if (m == n && s9x_meq(text, line, n)) return 1;
        text += m;
        while (*text == '\r' || *text == '\n') text++;
    }
    return 0;
}

/* "load" or "run" when the line sets that key, with or without spaces
   around it, else 0. */
static const char *program_line(const char *a)
{
    static const char *const keys[] = { "load", "run" };
    int i;
    while (*a == ' ' || *a == '\t') a++;
    for (i = 0; i < 2; i++) {
        unsigned long n = s9x_len(keys[i]);
        const char *p;
        if (!s9x_ieqn(a, keys[i], n)) continue;
        for (p = a + n; *p == ' ' || *p == '\t'; p++) {}
        if (*p == '=') return keys[i];
    }
    return 0;
}

/* The lines of a that b has not. Each line of a is looked up in all of b:
   these files are small, and the lines that differ are few. */
static void only_in(const char *path, const char *mark, const char *a, const char *b)
{
    char line[400];
    unsigned shown = 0;
    while (a && *a && shown < 20) {
        unsigned long m = 0, k;
        while (a[m] && a[m] != '\r' && a[m] != '\n') m++;
        if (m && !has_line(b, a, m)) {
            line[0] = 0;
            add(line, sizeof(line), "INI: ");
            add(line, sizeof(line), s9x_base(path));
            add(line, sizeof(line), mark);
            k = s9x_len(line);
            if (program_line(a)) {
                /* The programs on these lines are the user's own, and their
                   folders may name him. */
                add(line, sizeof(line), program_line(a));
                add(line, sizeof(line), "= (programs not shown)");
            } else {
                /* A long line is cut; m stays, to pass all of it. */
                unsigned long n = m > sizeof(line) - 1 - k ? sizeof(line) - 1 - k : m;
                s9x_mcopy(line + k, a, n);
                line[k + n] = 0;
            }
            s9x_logf(under, line, 0, 0);
            shown++;
        }
        a += m;
        while (*a == '\r' || *a == '\n') a++;
    }
}

static void ini_look(const char *touched, int say)
{
    unsigned i;
    for (i = 0; i < 2; i++) {
        char *now;
        unsigned long len;
        if (!inis[i].path[0] || (touched && !s9x_ieq(s9x_base(touched), s9x_base(inis[i].path)))) continue;
        if (s9x_read(under, inis[i].path, &now, &len) != S9X_OK) continue;
        if (say && inis[i].text) {
            only_in(inis[i].path, " removed: ", inis[i].text, now);
            only_in(inis[i].path, " added: ", now, inis[i].text);
        }
        s9x_free(under, inis[i].text);
        inis[i].text = now;
        inis[i].len = len;
    }
}

/* ---- the changes ---- */

/* The registry lines are of the keys Setup itself reads or changes, whose
   values are the detail the log is for; names and folders of the user are
   taken out of them as of every line (s9x_log_clean). */
static void reg_value(char *line, unsigned size, unsigned long type, const unsigned char *data,
                      unsigned long n)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned long i;
    char two[4];

    if (type == S9X_REG_SZ || type == S9X_REG_EXPAND_SZ) {
        char s[160];
        for (i = 0; i < n && i + 1 < sizeof(s) && data[i]; i++) s[i] = (char)data[i];
        s[i] = 0;
        add(line, size, "\"");
        add(line, size, s);
        add(line, size, "\"");
        return;
    }
    add(line, size, type == S9X_REG_DWORD ? "dword" : "binary");
    for (i = 0; i < n && i < 16; i++) {
        two[0] = ' ';
        two[1] = digits[data[i] >> 4];
        two[2] = digits[data[i] & 15];
        two[3] = 0;
        add(line, size, two);
    }
    if (n > 16) add(line, size, " ...");
}

static void reg_name(char *line, unsigned size, const char *what, const char *key, const char *value)
{
    line[0] = 0;
    add(line, size, what);
    add(line, size, "HKLM\\");
    add(line, size, key);
    if (value) {
        add(line, size, " [");
        add(line, size, value);
        add(line, size, "]");
    }
}

static void reg_old(char *line, unsigned size, const char *key, const char *value)
{
    unsigned char data[256];
    unsigned long type = 0, n = sizeof(data);
    int rc = under->reg_get(under->ctx, S9X_HKLM, key, value, &type, data, &n);

    add(line, size, " was ");
    if (rc == S9X_OK) reg_value(line, size, type, data, n);
    else add(line, size, rc == S9X_SMALL ? "(long)" : "absent");
}

static int l_reg_set(void *ctx, const char *key, const char *value, unsigned long type,
                     const unsigned char *data, unsigned long size)
{
    char line[480];
    int rc;
    reg_name(line, sizeof(line), "Registry: set ", key, value);
    reg_old(line, sizeof(line), key, value);
    add(line, sizeof(line), ", now ");
    reg_value(line, sizeof(line), type, data, size);
    rc = under->reg_set(ctx, key, value, type, data, size);
    outcome(line, sizeof(line), rc);
    return rc;
}

static int l_reg_delete_value(void *ctx, const char *key, const char *value)
{
    char line[480];
    int rc;
    reg_name(line, sizeof(line), "Registry: delete value ", key, value);
    reg_old(line, sizeof(line), key, value);
    rc = under->reg_delete_value(ctx, key, value);
    if (rc != S9X_ABSENT) outcome(line, sizeof(line), rc);
    return rc;
}

static int l_reg_delete_tree(void *ctx, const char *key)
{
    char line[480];
    int rc;
    reg_name(line, sizeof(line), "Registry: delete key ", key, 0);
    rc = under->reg_delete_tree(ctx, key);
    if (rc != S9X_ABSENT) outcome(line, sizeof(line), rc);
    return rc;
}

/* The install record and its passing copies are saved after every step and
   would bury the steps. */
static int own_record(const char *path)
{
    return s9x_istarts(s9x_base(path), "RDCH9X.");
}

static int is_link(const char *path)
{
    unsigned long n = s9x_len(path);
    return n > 4 && s9x_ieq(path + n - 4, ".LNK");
}

/* "path (1.2.3.4, 5678 bytes)" */
static void file_facts(char *line, unsigned size, const char *path)
{
    unsigned long bytes, ms, ls;

    add(line, size, path);
    if (under->file_size(under->ctx, path, &bytes) != S9X_OK) return;
    add(line, size, " (");
    if (under->file_version(under->ctx, path, &ms, &ls) == S9X_OK) {
        add_num(line, size, ms >> 16);
        add(line, size, ".");
        add_num(line, size, ms & 0xFFFFUL);
        add(line, size, ".");
        add_num(line, size, ls >> 16);
        add(line, size, ".");
        add_num(line, size, ls & 0xFFFFUL);
        add(line, size, ", ");
    }
    add_num(line, size, bytes);
    add(line, size, " bytes)");
}

static int l_file_copy(void *ctx, const char *src, const char *dst)
{
    char line[600];
    int rc;
    line[0] = 0;
    add(line, sizeof(line), "Copy: ");
    file_facts(line, sizeof(line), src);
    add(line, sizeof(line), " to ");
    add(line, sizeof(line), dst);
    rc = under->file_copy(ctx, src, dst);
    outcome(line, sizeof(line), rc);
    ini_look(dst, 1);
    return rc;
}

static int l_file_write(void *ctx, const char *path, const void *data, unsigned long len)
{
    char line[400];
    int rc;
    if (own_record(path)) return under->file_write(ctx, path, data, len);
    line[0] = 0;
    add(line, sizeof(line), "Write: ");
    add(line, sizeof(line), path);
    add(line, sizeof(line), ", ");
    add_num(line, sizeof(line), len);
    add(line, sizeof(line), " bytes");
    rc = under->file_write(ctx, path, data, len);
    outcome(line, sizeof(line), rc);
    ini_look(path, 1);
    return rc;
}

static int l_file_patch(void *ctx, const char *path, const void *data, unsigned long len)
{
    char line[400];
    int rc;
    line[0] = 0;
    add(line, sizeof(line), "Write over the start of: ");
    add(line, sizeof(line), path);
    rc = under->file_patch(ctx, path, data, len);
    outcome(line, sizeof(line), rc);
    ini_look(path, 1);
    return rc;
}

static int l_file_rename(void *ctx, const char *src, const char *dst)
{
    char line[600];
    int rc;
    if (own_record(dst)) return under->file_rename(ctx, src, dst);
    line[0] = 0;
    add(line, sizeof(line), "Rename: ");
    add(line, sizeof(line), src);
    add(line, sizeof(line), " to ");
    add(line, sizeof(line), dst);
    rc = under->file_rename(ctx, src, dst);
    outcome(line, sizeof(line), rc);
    ini_look(dst, 1);
    return rc;
}

static int l_file_delete(void *ctx, const char *path)
{
    char line[400];
    int rc;
    if (own_record(path)) return under->file_delete(ctx, path);
    line[0] = 0;
    add(line, sizeof(line), "Delete: ");
    add(line, sizeof(line), is_link(path) ? s9x_base(path) : path);
    rc = under->file_delete(ctx, path);
    if (rc != S9X_ABSENT) outcome(line, sizeof(line), rc);
    return rc;
}

static int l_shortcut_create(void *ctx, const char *link, const char *target, const char *args,
                             const char *workdir, const char *desc)
{
    char line[600];
    int rc;
    line[0] = 0;
    /* The Start menu and Startup folders may have been moved anywhere. */
    add(line, sizeof(line), "Shortcut: ");
    add(line, sizeof(line), s9x_base(link));
    add(line, sizeof(line), " to ");
    add(line, sizeof(line), s9x_base(target));
    if (args && *args) {
        add(line, sizeof(line), " ");
        add(line, sizeof(line), args);
    }
    rc = under->shortcut_create(ctx, link, target, args, workdir, desc);
    outcome(line, sizeof(line), rc);
    return rc;
}

/* Every line of the run goes through the cleaner, the older messages too. */
static void l_log(void *ctx, const char *line)
{
    char clean[1024];
    s9x_log_clean(line, clean, sizeof(clean));
    under->log(ctx, clean);
}

/* The table that logs each change made through sys, and the INI files it
   names lines of. */
void s9x_log_wrap(const struct s9x_sys *sys, struct s9x_sys *out, const char *windir, const char *kitroot)
{
    package[0] = 0;
    if (s9x_len(kitroot) > 3) s9x_copy(package, sizeof(package), kitroot);
    *out = *sys;
    under = sys;
    if (sys->log) out->log = l_log;
    out->reg_set = l_reg_set;
    out->reg_delete_value = l_reg_delete_value;
    out->reg_delete_tree = l_reg_delete_tree;
    out->file_copy = l_file_copy;
    out->file_write = l_file_write;
    out->file_patch = l_file_patch;
    out->file_rename = l_file_rename;
    out->file_delete = l_file_delete;
    if (sys->shortcut_create) out->shortcut_create = l_shortcut_create;
    inis[0].text = inis[1].text = 0;
    if (!s9x_join(inis[0].path, sizeof(inis[0].path), windir, "SYSTEM.INI")) inis[0].path[0] = 0;
    if (!s9x_join(inis[1].path, sizeof(inis[1].path), windir, "WIN.INI")) inis[1].path[0] = 0;
}

/* Once before the first change: what the INI files hold. */
void s9x_log_snapshot(void)
{
    ini_look(0, 0);
}

void s9x_log_end(void)
{
    unsigned i;
    for (i = 0; i < 2; i++) {
        if (inis[i].text) s9x_free(under, inis[i].text);
        inis[i].text = 0;
    }
}
