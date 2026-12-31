/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Facts (record 0033 section 4), components and their detection (section
   5), the planner's inputs and the plan text. Every fact is read once into
   one snapshot before planning; the apply files read again what a write
   depends on just before the write. */
#include "s9xeng.h"
#include "platid.h"
#include "untried-ids.h"
#include "apple-id.h"

#ifdef S9X_FAMILY_95
static const char *const editions[] = { "4.00.950", "4.00.1111", "4.03.1212", "4.03.1214", 0 };
#else
static const char *const editions[] = { "4.10.1998", "4.10.2222", "4.90.3000", 0 };
#endif

/* The PS/2 ids of RDCMOU.INF, for a removal whose installed copy of the
   INF is gone; the kit's INF is read whenever it is there. */
static const char *const ps2_fallback[] = {
    "*PNP0F13", "*PNP0F03", "*PNP0F0B", "*PNP0F0E", "*PNP0F12", "*PNP0F19", "*PNP0F1C", 0
};

#define WDMKIT_KEY "System\\CurrentControlSet\\Services\\VxD\\WDMKIT"
#define WDMKIT_ARP "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\WdmKit"
#define BACKUP_SECTION "RDCHID"

static const char *const rdchps_names[RDCHUP_BACKUPS] = { "RDCHPS.REG", "RDCHPS.BAK", "RDCHPS.PRE" };

int s9x_folder_ok(const char *version_number, int *edition)
{
    struct s9x_span v = s9x_trim(version_number, s9x_len(version_number));
    unsigned i;
    for (i = 0; editions[i]; i++) {
        if (s9x_span_is(v, editions[i])) {
            *edition = (int)i;
            return 1;
        }
    }
    return 0;
}

/* Whether Setup has its window: a console run keeps the IDs. */
int s9x_windowed(const struct s9x_eng *e)
{
    return e->opt->yes != 1 && e->opt->list != 1;
}

/* Windows' name as a page shows it: one line, no blanks around it, cut to
   fit S9X_PAGE_NAME with "..." between two characters. 0 where nothing is
   left. */
static int page_cut(const struct s9x_eng *e, const char *from, char *out)
{
    unsigned n = 0, i = 0, cut = 0;
    while (*from && (unsigned char)*from <= ' ') from++;
    while (from[i]) {
        unsigned wide = 1;
        if (e->sys->lead_byte && from[i + 1] &&
            e->sys->lead_byte(e->sys->ctx, (unsigned char)from[i]))
            wide = 2;
        if (i + wide <= S9X_PAGE_NAME - 4) cut = i + wide;
        i += wide;
    }
    while (i && (unsigned char)from[i - 1] <= ' ') i--;
    if (i < S9X_PAGE_NAME) cut = i;
    for (n = 0; n < cut; n++) out[n] = (unsigned char)from[n] < ' ' ? ' ' : from[n];
    if (i >= S9X_PAGE_NAME) {
        out[n++] = '.';
        out[n++] = '.';
        out[n++] = '.';
    }
    out[n] = 0;
    return n != 0;
}

/* How many of the devices named so far have this name. */
static unsigned same_name(const struct s9x_eng *e, const char *name, unsigned upto)
{
    unsigned i, n = 0;
    for (i = 0; i < upto; i++)
        if (s9x_ieq(e->paged[i].name, name)) n++;
    return n;
}

/* The plan's page is made: two of one name are numbered, and stay so. */
void s9x_set_labels(struct s9x_eng *e)
{
    unsigned i;
    for (i = 0; i < e->paged_count; i++)
        e->paged[i].number = same_name(e, e->paged[i].name, e->paged_count) > 1
                                 ? same_name(e, e->paged[i].name, i + 1)
                                 : 0;
    e->labels_set = 1;
}

/* What a page calls the device of an Enum path or instance: Windows' name,
   else other, with its number where the plan had two of one name. A device
   named later takes the next number; no label changes. NULL where there is
   neither: not a device. */
const char *s9x_page_label(struct s9x_eng *e, const char *path, const char *other,
                           char *out, unsigned size)
{
    char key[S9X_PATH], read[256], number[12];
    struct s9x_paged one, *p = 0;
    unsigned i, at;

    if (s9x_istarts(path, "Enum\\")) path += 5;
    for (i = 0; i < e->paged_count && !p; i++)
        if (s9x_ieq(e->paged[i].path, path)) p = &e->paged[i];
    if (!p) {
        if (!s9x_join(key, sizeof(key), S9X_ENUM, path) ||
            s9x_reg_string(e->sys, key, "DeviceDesc", read, sizeof(read)) != S9X_OK ||
            !page_cut(e, read, one.name)) {
            if (!other) return 0;
            s9x_copy(one.name, sizeof(one.name), other);
        }
        s9x_copy(one.path, sizeof(one.path), path);
        at = same_name(e, one.name, e->paged_count);
        one.number = e->labels_set && at ? at + 1 : 0;
        if (e->paged_count < S9X_PAGED) {
            e->paged[e->paged_count] = one;
            p = &e->paged[e->paged_count++];
        } else p = &one;
    }
    s9x_copy(out, size, p->name);
    if ((at = p->number) != 0) {
        unsigned len = s9x_len(out), digits = 0;
        do number[digits++] = (char)('0' + at % 10); while ((at /= 10) != 0);
        if (len + digits + 4 <= size) {
            out[len++] = ' ';
            out[len++] = '(';
            while (digits) out[len++] = number[--digits];
            out[len++] = ')';
            out[len] = 0;
        }
    }
    return out;
}

void s9x_name(struct s9x_eng *e, const char *what, const char *path)
{
    char id[S9X_PATH], label[S9X_LABEL];
    const char *shown = path ? s9x_shown(path, id, sizeof(id)) : "";
    if (path && s9x_windowed(e) && s9x_page_label(e, path, 0, label, sizeof(label))) shown = label;
    s9x_buf_str(&e->named, what);
    s9x_buf_line(&e->named, shown);
    s9x_log(e->sys, what, path, 0);
    s9x_view_note(e, what, path);
}

static int kit_path(struct s9x_eng *e, const char *name, char *out, unsigned size)
{
    const char *dir = e->uninstall || e->opt->verify == 1 ? e->pkgdir : e->env->kitdir;
    return s9x_join(out, size, dir, name);
}

static int read_kit_text(struct s9x_eng *e, const char *name, char **text)
{
    char path[S9X_PATH];
    unsigned long len;
    *text = 0;
    if (!kit_path(e, name, path, sizeof(path))) return S9X_FAIL;
    return s9x_read(e->sys, path, text, &len);
}

/* A file of the folder is usable when SHA256.TXT lists it and its bytes
   match (record 0033 section 4, Kit). */
static int kit_file_ok(struct s9x_eng *e, const char *name)
{
    const struct s9x_kitfile *k;
    char path[S9X_PATH];
    if (e->uninstall) return 1;
    k = s9x_kit_find(&e->kit, S9X_FOLDER, name);
    if (!k || !s9x_join(path, sizeof(path), e->env->kitdir, name) ||
        !s9x_file_matches(e, path, k->hex)) {
        if (!e->kit_failure) e->kit_failure = s9x_base(name);
        return 0;
    }
    return 1;
}

/* ---- the planner's registry callbacks ---- */

static int node_cb(void *ctx, unsigned index, struct rdchup_node *node)
{
    struct s9x_eng *e = ctx;
    if (index >= e->node_count) return 0;
    *node = e->nodes[index];
    return 1;
}

/* The pair and its descendants, read live after checking that the
   DevLoader and Driver the planner saw are still there (rdchup.h). */
static int export_cb(void *ctx, const struct rdchup_node *node, struct rdchup_text *text)
{
    struct s9x_eng *e = ctx;
    struct s9x_dev live;
    struct s9x_tree t;
    struct s9x_buf *b;
    char key[S9X_PATH];
    int ok;

    if (!node->ps2_instance || e->export_count >= RDCHUP_MAX_PS2) return -1;
    if (s9x_dev_reread(e->sys, node->ps2_instance, &live) != S9X_OK) return -1;
    ok = s9x_str_eq_null(live.devloader, node->devloader) &&
         s9x_str_eq_null(live.driver, node->ps2_driver ? node->ps2_driver : node->class_driver);
    if (!ok) {
        s9x_dev_free(e->sys, &live);
        return -1;
    }
    if (!e->exports) {
        e->exports = s9x_alloc(e->sys, RDCHUP_MAX_PS2 * sizeof(struct s9x_buf));
        if (!e->exports) {
            s9x_dev_free(e->sys, &live);
            return -1;
        }
    }
    b = &e->exports[e->export_count];
    s9x_buf_init(b, e->sys);
    s9x_buf_str(b, "REGEDIT4\r\n\r\n");
    ok = s9x_join(key, sizeof(key), S9X_ENUM, live.path) &&
         s9x_tree_capture(e->sys, S9X_HKLM, key, &t) == S9X_OK;
    if (ok) {
        ok = t.present && s9x_tree_export(&t, b);
        s9x_tree_free(e->sys, &t);
    }
    if (ok && live.driver) {
        ok = s9x_join(key, sizeof(key), S9X_CLASS, live.driver) &&
             s9x_tree_capture(e->sys, S9X_HKLM, key, &t) == S9X_OK;
        if (ok) {
            ok = s9x_tree_export(&t, b);
            s9x_tree_free(e->sys, &t);
        }
    }
    s9x_dev_free(e->sys, &live);
    if (!ok || b->failed) {
        s9x_buf_free(b);
        return -1;
    }
    e->export_count++;
    text->data = b->data;
    text->length = (unsigned)b->len;
    return 1;
}

/* Bound to the older platform input, which refuses the whole install
   whatever was chosen. */
static int old_platform(const struct s9x_dev *d)
{
    return d->devloader && s9x_ieq(s9x_base(d->devloader), "PLAT.VXD");
}

/* parts: the buses this plan is for (S9X_P_PS2, S9X_P_SMBUS). A device of
   another one is only a node whose class key is in use. */
static int build_nodes(struct s9x_eng *e, int uninstall, unsigned parts)
{
    unsigned i, n = 0;

    s9x_free(e->sys, e->nodes);
    e->nodes = s9x_alloc(e->sys, (unsigned long)(e->devs.count + 1) * sizeof(struct rdchup_node));
    if (!e->nodes) return 0;
    for (i = 0; i < e->devs.count; i++) {
        struct s9x_dev *d = &e->devs.v[i];
        struct rdchup_node *nd = &e->nodes[n];
        enum rdchup_node_kind kind = d->kind;
        /* A device not present now is never bound; its class key is
           still protected, and removal restores it wherever it is. */
        if (kind != RDCHUP_OTHER && !uninstall && !d->present) kind = RDCHUP_OTHER;
        if (((kind == RDCHUP_PS2_MOUSE && !(parts & S9X_P_PS2)) ||
             (kind == RDCHUP_SMBUS && !(parts & S9X_P_SMBUS))) && !old_platform(d))
            kind = RDCHUP_OTHER;
        if (kind == RDCHUP_OTHER && !d->driver) continue;
        nd->kind = kind;
        nd->devloader = d->devloader;
        nd->class_driver = d->driver;
        if (kind == RDCHUP_PS2_MOUSE) {
            nd->ps2_instance = d->path;
            nd->ps2_driver = d->driver;
        } else if (kind == RDCHUP_SMBUS) {
            char key[S9X_PATH], mark[8];
            int rc;
            nd->smbus.instance = d->path;
            if (!s9x_join(key, sizeof(key), S9X_ENUM, d->path)) return 0;
            rc = s9x_reg_string(e->sys, key, RDCHUP_HANDBACK, mark, sizeof(mark));
            if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
            nd->handback = rc == S9X_OK;
            if (s9x_bind_was_cut(e, d)) {
                /* Ours to take off, or a controller without a driver to an
                   install, which binds it again. */
                nd->devloader = uninstall ? "RDCHID.VXD" : 0;
                nd->smbus.state = uninstall ? RDCHUP_SMBUS_BOUND : RDCHUP_SMBUS_UNBOUND;
                nd->smbus.inf = uninstall ? "RDCSMBD.INF" : 0;
                nd->smbus.driver = nd->devloader;
            } else if (!d->devloader && !d->infpath) {
                nd->smbus.state = RDCHUP_SMBUS_UNBOUND;
            } else {
                nd->smbus.state = RDCHUP_SMBUS_BOUND;
                nd->smbus.inf = d->infpath;
                nd->smbus.driver = d->devloader;
            }
        }
        n++;
    }
    e->node_count = n;
    return 1;
}

/* ---- saved originals in the install directory ---- */

static void free_backups(struct s9x_eng *e)
{
    unsigned i;
    for (i = 0; i < RDCHUP_BACKUPS; i++) {
        s9x_free(e->sys, e->rdchps[i]);
        e->rdchps[i] = 0;
        e->rdchps_len[i] = 0;
    }
    for (i = 0; i < e->pair_count; i++) s9x_free(e->sys, (void *)e->pairs[i].instance);
    s9x_free(e->sys, e->pairs);
    s9x_free(e->sys, e->pairs_text);
    for (i = 0; i < e->smbus_count; i++) {
        s9x_free(e->sys, (void *)e->smbus[i].instance);
        s9x_free(e->sys, (void *)e->smbus[i].inf);
        s9x_free(e->sys, (void *)e->smbus[i].driver);
        if (e->smbus_sections) s9x_free(e->sys, e->smbus_sections[i]);
    }
    s9x_free(e->sys, e->smbus);
    s9x_free(e->sys, e->smbus_sections);
    s9x_free(e->sys, e->smbus_text);
    for (i = 0; i < e->lost_count; i++) s9x_free(e->sys, e->lost_text[i]);
    e->lost_count = 0;
    s9x_buf_free(&e->lost);
    e->pairs = 0;
    e->pairs_text = 0;
    e->pair_count = 0;
    e->smbus = 0;
    e->smbus_sections = 0;
    e->smbus_text = 0;
    e->smbus_count = 0;
}

/* RDCHPS.SET: "RDCHPS-SET 1", then for each pair "PAIR <instance>
   <bytes>", the REGEDIT4 document of that many bytes and a line break. */
static int parse_pairs(struct s9x_eng *e, const char *t, unsigned long n)
{
    unsigned long off = 0, cap = 0;
    if (n < 12 || !s9x_ieqn(t, "RDCHPS-SET 1", 12)) return 0;
    while (off < n && t[off] != '\n') off++;
    off++;
    while (off < n) {
        unsigned long s = off, e2, sp, bytes = 0, i;
        while (off < n && t[off] != '\n') off++;
        e2 = off;
        if (e2 > s && t[e2 - 1] == '\r') e2--;
        off++;
        if (e2 == s) continue;
        if (e2 - s == 3 && s9x_ieqn(t + s, "END", 3)) return 1;
        if (e2 - s < 8 || !s9x_ieqn(t + s, "PAIR ", 5)) return 0;
        for (sp = e2; sp > s + 5 && t[sp - 1] != ' '; sp--) {}
        if (sp <= s + 6) return 0;
        for (i = sp; i < e2; i++) {
            if (t[i] < '0' || t[i] > '9' || bytes > 0x100000UL) return 0;
            bytes = bytes * 10 + (unsigned long)(t[i] - '0');
        }
        if (bytes > n - off || e->pair_count >= 256U) return 0;
        if (e->pair_count == cap) {
            unsigned long nc = cap ? cap * 2 : 8, j;
            struct rdchup_ps2_backup *v = s9x_alloc(e->sys, nc * sizeof(*v));
            if (!v) return 0;
            for (j = 0; j < e->pair_count; j++) v[j] = e->pairs[j];
            s9x_free(e->sys, e->pairs);
            e->pairs = v;
            cap = nc;
        }
        e->pairs[e->pair_count].instance = s9x_dupn(e->sys, t + s + 5, sp - 1 - (s + 5));
        if (!e->pairs[e->pair_count].instance) return 0;
        e->pairs[e->pair_count].contents.data = t + off;
        e->pairs[e->pair_count].contents.length = (unsigned)bytes;
        e->pair_count++;
        off += bytes;
        if (off < n && t[off] == '\r') off++;
        if (off < n && t[off] == '\n') off++;
    }
    return 0;
}

static int parse_smbus(struct s9x_eng *e, const char *t)
{
    unsigned long off = 0, cap = 0;
    struct s9x_span name, body, k, v;

    while (s9x_ini_section(t, &off, &name, &body)) {
        unsigned long eo = 0;
        struct rdchup_smbus_binding b;
        char *sec = 0;
        int state = -1;
        if (!(name.n > 5 && s9x_ieqn(name.p, "SMBus", 5))) continue;
        b.instance = b.inf = b.driver = 0;
        while (s9x_ini_entry(body, &eo, &k, &v)) {
            if (s9x_span_is(k, "Instance")) b.instance = s9x_dupn(e->sys, v.p, v.n);
            else if (s9x_span_is(k, "Inf") && v.n) b.inf = s9x_dupn(e->sys, v.p, v.n);
            else if (s9x_span_is(k, "Driver") && v.n) b.driver = s9x_dupn(e->sys, v.p, v.n);
            else if (s9x_span_is(k, "Section") && v.n) sec = s9x_dupn(e->sys, v.p, v.n);
            else if (s9x_span_is(k, "State"))
                state = s9x_span_is(v, "bound") ? 1 : s9x_span_is(v, "unbound") ? 0 : -1;
        }
        if (e->smbus_count == cap) {
            unsigned long nc = cap ? cap * 2 : 8, j;
            struct rdchup_smbus_binding *nv = s9x_alloc(e->sys, nc * sizeof(*nv));
            char **ns = s9x_alloc(e->sys, nc * sizeof(char *));
            if (!nv || !ns) {
                s9x_free(e->sys, nv);
                s9x_free(e->sys, ns);
                return 0;
            }
            for (j = 0; j < e->smbus_count; j++) {
                nv[j] = e->smbus[j];
                ns[j] = e->smbus_sections[j];
            }
            s9x_free(e->sys, e->smbus);
            s9x_free(e->sys, e->smbus_sections);
            e->smbus = nv;
            e->smbus_sections = ns;
            cap = nc;
        }
        /* An invalid entry stays in the set: the planner then refuses with
           a backup error rather than taking the binding as unsaved. */
        b.state = state == 1 ? RDCHUP_SMBUS_BOUND : state == 0 ? RDCHUP_SMBUS_UNBOUND
                                                                : RDCHUP_SMBUS_UNKNOWN;
        e->smbus[e->smbus_count] = b;
        e->smbus_sections[e->smbus_count] = sec;
        e->smbus_count++;
        if (e->smbus_count > RDCHUP_MAX_SMBUS * 4) return 0;
    }
    return 1;
}

/* ---- the RDCHPS.* snapshots (rdchup.h: the caller screens them) ---- */

/* A whole REGEDIT4 text: the header, a final line end and no NUL, as
   ps2_read_export of ps2pre.h requires of every export it accepts. */
static int rdchps_complete(const char *t, unsigned long n)
{
    unsigned long i;
    if (n < 10 || !s9x_ieqn(t, "REGEDIT4", 8) || (t[8] != '\r' && t[8] != '\n') ||
        t[n - 1] != '\n')
        return 0;
    for (i = 0; i < n; i++)
        if (!t[i]) return 0;
    return 1;
}

/* Stand-in values were written when the previous driver was not seen:
   they are not Windows' originals (ps2_prepare_import of winfix.h and
   PS2_LEGACY_STAND_IN of ps2reg.h). */
static int rdchps_stand_in(const char *t, unsigned long n)
{
    static const char legacy[] = ";PLAT: stand-in values, the previous driver was not seen";
    unsigned long off = 0;
    while (off < n) {
        unsigned long s = off;
        struct s9x_span l;
        while (off < n && t[off] != '\n') off++;
        l.p = t + s;
        l.n = off - s;
        if (off < n) off++;
        if (l.n && l.p[l.n - 1] == '\r') l.n--;
        if (s9x_span_is(l, legacy)) return 1;
        if (l.n > 13 && s9x_ieqn(l.p, "\"PlatBackup\"=", 13)) {
            struct s9x_span v;
            v.p = l.p + 13;
            v.n = l.n - 13;
            if (s9x_span_is(v, "\"stand-in\"")) return 1;
        }
    }
    return 0;
}

/* The PRE is the pre-install export; once no live Enum instance names a
   Mouse class key that RDCHID.VXD loads, Windows' binding is back and the
   PRE no longer describes an owned device (ps2_pre_is_stale of winfix.h,
   with winhid's loader in place of the platform's). */
static int rdchps_pre_stale(struct s9x_eng *e)
{
    unsigned i;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (d->driver && s9x_istarts(d->driver, "Mouse\\") && d->devloader &&
            s9x_ieq(s9x_base(d->devloader), "RDCHID.VXD"))
            return 0;
    }
    return 1;
}

/* The side copy a rewrite of a legacy RDCHPS.* file goes through (record
   0033 section 6.2): the extension's first two letters after '~', so
   RDCHPS.~RE for RDCHPS.REG. Not .NEW or .OLD: those generations belong
   to RDCHPS.SET, which shares the base name. */
int s9x_rdchps_side(const char *path, char *out, unsigned size)
{
    const char *b = s9x_base(path), *dot = 0, *p;
    unsigned long n;
    for (p = b; *p; p++)
        if (*p == '.') dot = p;
    if (!dot || !dot[1] || !dot[2]) return 0;
    n = (unsigned long)(dot - path);
    if (n + 5 > size) return 0;
    s9x_mcopy(out, path, n + 1);
    out[n + 1] = '~';
    out[n + 2] = dot[1];
    out[n + 3] = dot[2];
    out[n + 4] = 0;
    return 1;
}

/* A legacy RDCHPS.* file as the planner gets it: the file, or with no
   file of the name its side copy, which a rewrite deletes the file for
   only once the copy is whole and read back. */
static int read_rdchps(struct s9x_eng *e, const char *path, char **text, unsigned long *len)
{
    char side[S9X_PATH];
    int rc = s9x_read(e->sys, path, text, len);
    if (rc == S9X_OK && !*len) { /* deleted, and back after a power cut */
        s9x_free(e->sys, *text);
        *text = 0;
        rc = S9X_ABSENT;
    }
    if (rc != S9X_ABSENT) return rc;
    if (!s9x_rdchps_side(path, side, sizeof(side))) return S9X_FAIL;
    rc = s9x_read(e->sys, side, text, len);
    if (rc == S9X_OK) s9x_log(e->sys, "Read an interrupted save: ", side, 0);
    return rc;
}

static int rdchps_there(struct s9x_eng *e, const char *dir, const char *name)
{
    char path[S9X_PATH], side[S9X_PATH];
    unsigned long sz;
    return s9x_join(path, sizeof(path), dir, name) &&
           ((e->sys->file_size(e->sys->ctx, path, &sz) == S9X_OK && sz) ||
            (s9x_rdchps_side(path, side, sizeof(side)) &&
             e->sys->file_size(e->sys->ctx, side, &sz) == S9X_OK));
}

/* Setup's own folder holds the snapshots once it has written one; the
   earlier installers kept them in the Windows system directory, the
   folder winsetup.c works in. */
static int rdchps_folder(struct s9x_eng *e)
{
    unsigned i;
    for (i = 0; i < RDCHUP_BACKUPS; i++)
        if (rdchps_there(e, e->instdir, rdchps_names[i]))
            return s9x_copy(e->rdchps_dir, sizeof(e->rdchps_dir), e->instdir);
    for (i = 0; i < RDCHUP_BACKUPS; i++)
        if (rdchps_there(e, e->env->sysdir, rdchps_names[i]))
            return s9x_copy(e->rdchps_dir, sizeof(e->rdchps_dir), e->env->sysdir);
    return s9x_copy(e->rdchps_dir, sizeof(e->rdchps_dir), e->instdir);
}

/* ---- lost originals ----

   A device bound to RDCHID.VXD whose saved original is gone (a disk that
   lost it, a removal cut short by an older Setup): the planner refuses
   without one, and neither Setup nor its remover could then finish. The
   original of a PS/2 device becomes Windows' own mouse binding, that of an
   SMBus controller none, so that Windows detects it again. Only a missing
   original: one that is there and does not match still refuses. */
static int has_enum(const char *t, unsigned long n, const char *instance)
{
    char key[S9X_PATH], want[S9X_PATH];
    unsigned long off = 0;
    if (!t || !s9x_join(want, sizeof(want), S9X_ENUM, instance)) return 0;
    while (off < n) {
        unsigned long s = off;
        struct s9x_span l;
        while (off < n && t[off] != '\n') off++;
        l = s9x_trim(t + s, off - s);
        if (off < n) off++;
        while (l.n && l.p[l.n - 1] == '\r') l.n--;
        if (l.n && l.p[0] == '[' && s9x_reg_heading(l, key, sizeof(key)) && s9x_ieq(key, want)) return 1;
    }
    return 0;
}

static void esc_str(struct s9x_buf *b, const char *s)
{
    for (; *s; s++) {
        if (*s == '\\' || *s == '"') s9x_buf_add(b, "\\", 1);
        s9x_buf_add(b, s, 1);
    }
}

/* One REGEDIT4 value line, none for an empty value. */
static void add_value(struct s9x_buf *b, const char *name, const char *value)
{
    if (!value[0]) return;
    s9x_buf_str(b, "\"");
    s9x_buf_str(b, name);
    s9x_buf_str(b, "\"=\"");
    esc_str(b, value);
    s9x_buf_str(b, "\"\r\n");
}

static int add_lost_ps2(struct s9x_eng *e, const struct s9x_dev *d)
{
    struct rdchup_ps2_backup *v;
    /* The class is the mouse's either way, so the live node's values. */
    static const char *const kept[2] = { "Class", "ClassGUID" };
    struct s9x_buf b;
    char key[S9X_PATH], value[S9X_PATH], ids[S9X_PATH], path[S9X_PATH];
    struct s9x_model m;
    char *inf = 0;
    unsigned long len = 0;
    unsigned i;

    if (e->lost_count == RDCHUP_MAX_PS2 || !s9x_join(key, sizeof(key), S9X_ENUM, d->path)) return 0;
    /* Windows' own name for this device, as its INF on this machine has it:
       the versions and languages differ. Without it, 95's and 98's name. */
    if (s9x_reg_string(e->sys, key, "HardwareID", ids, sizeof(ids)) == S9X_OK &&
        s9x_join(path, sizeof(path), e->env->windir, "INF\\MSMOUSE.INF") &&
        s9x_read(e->sys, path, &inf, &len) == S9X_OK) {
        if (!s9x_inf_desc(inf, ids, &m)) m.desc[0] = m.section[0] = m.id[0] = m.provider[0] = 0;
        s9x_free(e->sys, inf);
    } else m.desc[0] = m.section[0] = m.id[0] = m.provider[0] = 0;
    if (!m.desc[0]) s9x_copy(m.desc, sizeof(m.desc), "Standard PS/2 Port Mouse");
    s9x_buf_init(&b, e->sys);
    s9x_buf_str(&b, "REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\" S9X_CLASS "\\");
    s9x_buf_str(&b, d->driver);
    s9x_buf_str(&b, "]\r\n\"DevLoader\"=\"*vmouse\"\r\n\"DriverDesc\"=\"");
    esc_str(&b, m.desc);
    s9x_buf_str(&b, "\"\r\n\"InfPath\"=\"MSMOUSE.INF\"\r\n");
    /* What a later driver update in Device Manager goes by. */
    add_value(&b, "InfSection", m.section);
    add_value(&b, "MatchingDeviceId", m.id);
    add_value(&b, "ProviderName", m.provider);
    s9x_buf_str(&b, "\r\n[HKEY_LOCAL_MACHINE\\" S9X_ENUM "\\");
    s9x_buf_str(&b, d->path);
    s9x_buf_str(&b, "]\r\n\"Driver\"=\"");
    esc_str(&b, d->driver);
    s9x_buf_str(&b, "\"\r\n\"DeviceDesc\"=\"");
    esc_str(&b, m.desc);
    s9x_buf_str(&b, "\"\r\n\"Mfg\"=\"(Standard mouse types)\"\r\n");
    for (i = 0; i < 2; i++) {
        if (s9x_reg_string(e->sys, key, kept[i], value, sizeof(value)) != S9X_OK) continue;
        s9x_buf_str(&b, "\"");
        s9x_buf_str(&b, kept[i]);
        s9x_buf_str(&b, "\"=\"");
        esc_str(&b, value);
        s9x_buf_str(&b, "\"\r\n");
    }
    v = s9x_alloc(e->sys, (e->pair_count + 1) * sizeof(*v));
    if (b.failed || !v || !(v[e->pair_count].instance = s9x_dup(e->sys, d->path))) {
        s9x_free(e->sys, v);
        s9x_buf_free(&b);
        return 0;
    }
    for (i = 0; i < e->pair_count; i++) v[i] = e->pairs[i];
    v[e->pair_count].contents.length = (unsigned)b.len;
    v[e->pair_count].contents.data = e->lost_text[e->lost_count++] = s9x_buf_take(&b);
    s9x_free(e->sys, e->pairs);
    e->pairs = v;
    e->pair_count++;
    s9x_buf_str(&e->lost, "Its original settings are lost; removal gives it Windows' standard mouse driver: ");
    s9x_buf_line(&e->lost, d->path);
    return 1;
}

static int add_lost_smbus(struct s9x_eng *e, const struct s9x_dev *d)
{
    struct rdchup_smbus_binding *v = s9x_alloc(e->sys, (e->smbus_count + 1) * sizeof(*v));
    char **s = s9x_alloc(e->sys, (e->smbus_count + 1) * sizeof(char *));
    char *path = s9x_dup(e->sys, d->path);
    unsigned i;

    if (!v || !s || !path) {
        s9x_free(e->sys, v);
        s9x_free(e->sys, s);
        s9x_free(e->sys, path);
        return 0;
    }
    for (i = 0; i < e->smbus_count; i++) {
        v[i] = e->smbus[i];
        s[i] = e->smbus_sections[i];
    }
    v[i].instance = path;
    v[i].state = RDCHUP_SMBUS_UNBOUND;
    v[i].inf = v[i].driver = 0;
    s[i] = 0;
    s9x_free(e->sys, e->smbus);
    s9x_free(e->sys, e->smbus_sections);
    e->smbus = v;
    e->smbus_sections = s;
    e->smbus_count++;
    s9x_buf_str(&e->lost, "Its original settings are lost; after removal Windows detects it again: ");
    s9x_buf_line(&e->lost, d->path);
    return 1;
}

static int find_lost(struct s9x_eng *e)
{
    unsigned i, j, slot;

    s9x_buf_init(&e->lost, e->sys);
    for (slot = 0; slot < RDCHUP_BACKUPS && !e->rdchps_len[slot]; slot++) {}
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (!d->driver || !d->devloader || !s9x_ieq(d->devloader, "RDCHID.VXD")) continue;
        if (d->kind == RDCHUP_PS2_MOUSE) {
            if (slot < RDCHUP_BACKUPS && has_enum(e->rdchps[slot], e->rdchps_len[slot], d->path)) continue;
            for (j = 0; j < e->pair_count && !s9x_ieq(e->pairs[j].instance, d->path); j++) {}
            if (j == e->pair_count && !add_lost_ps2(e, d)) return 0;
        } else if (d->kind == RDCHUP_SMBUS) {
            for (j = 0; j < e->smbus_count &&
                        !(e->smbus[j].instance && s9x_ieq(e->smbus[j].instance, d->path)); j++) {}
            if (j == e->smbus_count && !add_lost_smbus(e, d)) return 0;
        }
    }
    return !e->lost.failed;
}

int s9x_load_backups(struct s9x_eng *e)
{
    char path[S9X_PATH];
    unsigned long len;
    unsigned i;
    int rc, screened = 0;

    free_backups(e);
    e->rdchps_stale_pre = 0;
    if (!rdchps_folder(e)) return 0;
    for (i = 0; i < RDCHUP_BACKUPS; i++) {
        const char *why = 0;
        if (!s9x_join(path, sizeof(path), e->rdchps_dir, rdchps_names[i])) return 0;
        rc = read_rdchps(e, path, &e->rdchps[i], &e->rdchps_len[i]);
        if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
        if (rc != S9X_OK) continue;
        if (!rdchps_complete(e->rdchps[i], e->rdchps_len[i]))
            why = "Not used (incomplete export): ";
        else if (rdchps_stand_in(e->rdchps[i], e->rdchps_len[i]))
            why = "Not used (stand-in values): ";
        else if (i == RDCHUP_PRE && rdchps_pre_stale(e)) {
            why = "Not used (no device uses RDCHID.VXD now): ";
            e->rdchps_stale_pre = 1;
        }
        if (why) {
            if (!(i == RDCHUP_PRE && e->rdchps_stale_pre)) screened = 1;
            s9x_log(e->sys, why, path, 0);
            s9x_free(e->sys, e->rdchps[i]);
            e->rdchps[i] = 0;
            e->rdchps_len[i] = 0;
        }
    }
    /* Setup's own sets are published generations (s9x_write_safe): a
       stop during a save leaves the old or the new set to read. */
    if (!s9x_join(path, sizeof(path), e->instdir, S9X_RDCHPS_SET)) return 0;
    rc = s9x_read_safe(e->sys, path, &e->pairs_text, &len);
    if (rc == S9X_OK && !parse_pairs(e, e->pairs_text, len)) return 0;
    if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    if (!s9x_join(path, sizeof(path), e->instdir, S9X_SMBUS_SET)) return 0;
    rc = s9x_read_safe(e->sys, path, &e->smbus_text, &len);
    if (rc == S9X_OK && !parse_smbus(e, e->smbus_text)) return 0;
    if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    /* A snapshot that is there but not used is no missing original. */
    return screened || find_lost(e);
}

/* ---- facts ---- */

static int read_ini(struct s9x_eng *e, const char *name, char **text, unsigned long *len)
{
    char path[S9X_PATH];
    if (!s9x_join(path, sizeof(path), e->env->windir, name)) return S9X_FAIL;
    s9x_free(e->sys, *text);
    *text = 0;
    return s9x_read(e->sys, path, text, len);
}

static int read_ps2_ids(struct s9x_eng *e)
{
    char *inf = 0;
    unsigned i;
    s9x_idlist_free(e->sys, &e->ps2_ids);
    if (read_kit_text(e, "RDCMOU.INF", &inf) == S9X_OK) {
        int rc = s9x_inf_models(e->sys, inf, 0, &e->ps2_ids);
        s9x_free(e->sys, inf);
        if (rc != S9X_OK) return 0;
        if (e->ps2_ids.count) return 1;
    }
    for (i = 0; ps2_fallback[i]; i++)
        if (!s9x_idlist_add(e->sys, &e->ps2_ids, ps2_fallback[i], s9x_len(ps2_fallback[i])))
            return 0;
    return 1;
}

/* Re-reads the INIs, devices and backups: the snapshot planning uses. */
int s9x_refresh(struct s9x_eng *e)
{
    if (read_ini(e, "SYSTEM.INI", &e->system_ini, &e->system_ini_len) != S9X_OK) return 0;
    if (read_ini(e, "WIN.INI", &e->win_ini, &e->win_ini_len) != S9X_OK) e->win_ini = 0;
    e->foreign_mouse = !e->uninstall && rdchup_foreign_mouse(e->system_ini);
    s9x_devs_free(e->sys, &e->devs);
    if (s9x_devs_read(e->sys, &e->ps2_ids, &e->devs) != S9X_OK) return 0;
    return s9x_load_backups(e);
}

#ifdef S9X_FAMILY_95
/* "1.7" or "1.7.1" is at least major.minor; no other text is. */
static int version_from(const char *s, unsigned major, unsigned minor)
{
    unsigned v[2] = { 0, 0 }, i;
    for (i = 0; i < 2; i++) {
        if (*s < '0' || *s > '9') return 0;
        for (; *s >= '0' && *s <= '9' && v[i] < 1000; s++) v[i] = v[i] * 10 + (unsigned)(*s - '0');
        if (i == 0 && *s++ != '.') return 0;
    }
    while (*s == '.' && s[1] >= '0' && s[1] <= '9')
        for (s++; *s >= '0' && *s <= '9'; s++) {}
    if (*s) return 0;
    return v[0] > major || (v[0] == major && v[1] >= minor);
}
#endif

int s9x_facts(struct s9x_eng *e)
{
    char path[S9X_PATH], buf[S9X_PATH], name[S9X_MAX_NAME];
    unsigned long ms = 0, ls = 0, sz;
    const struct s9x_env *env = e->env;

    if (!s9x_find_folder(e) ||
        !s9x_join(e->infdir, sizeof(e->infdir), env->windir, "INF") ||
        !s9x_join(e->infother, sizeof(e->infother), e->infdir, "OTHER") ||
        !s9x_join(e->drvdir, sizeof(e->drvdir), env->windir, "SYSTEM32\\DRIVERS") ||
        !s9x_copy(e->helper_dir, sizeof(e->helper_dir), env->kitdir))
        return 0;

    if (s9x_rec_read(e->sys, e->recpath, &e->rec) == S9X_FAIL) return 0;
    e->infput = e->infother;
#ifdef S9X_FAMILY_95
    /* The first Windows 95 looks for a new device's driver in INF alone. */
    if (e->edition == 0) e->infput = e->infdir;
#endif
    e->stopped = e->rec.phase && (s9x_ieq(e->rec.phase, "applying") || s9x_ieq(e->rec.phase, "removing"));
    e->earlier = s9x_owed_earlier(e);
    if (!e->uninstall && e->opt->verify != 1 &&
        s9x_kit_read(e->sys, env->kitroot, &e->kit) != S9X_OK)
        e->kit.readable = 0;
    if (!read_ps2_ids(e) || !s9x_refresh(e)) return 0;

    /* Platform: PLAT.VXD in the system directory and its file version. */
    e->platform_present = 0;
    /* An empty one was deleted, and is back after a power cut. */
    if (s9x_join(path, sizeof(path), env->sysdir, "PLAT.VXD") &&
        e->sys->file_size(e->sys->ctx, path, &sz) == S9X_OK && sz) {
        e->platform_present = 1;
        if (e->sys->file_version(e->sys->ctx, path, &ms, &ls) == S9X_OK) {
            e->platform.high = ms;
            e->platform.low = ls;
        }
    }
    e->platform_setup_record = s9x_platform_owner(e);
    (void)name;

#ifdef S9X_FAMILY_95
    /* rdc-winwdm (record 0011 section 8) and the OSR 2.1 USB supplement. */
    e->wdmkit_ok = e->wdmkit_pads = e->hidclass = e->wdmkit_found = 0;
    e->wdmkit_reason = "rdc-winwdm is not installed";
    /* The file is where its registration says, in rdc-winwdm's own folder,
       and has no version of its own: the kit's Add/Remove entry has it. */
    if (s9x_reg_string(e->sys, WDMKIT_KEY, "StaticVxD", buf, sizeof(buf)) == S9X_OK &&
        s9x_ieq(s9x_base(buf), "WINWDM.386") &&
        (s9x_base(buf) != buf ? buf[1] == ':' && buf[2] == '\\' && s9x_copy(path, sizeof(path), buf)
                              : s9x_join(path, sizeof(path), env->sysdir, buf)) &&
        e->sys->file_size(e->sys->ctx, path, &sz) == S9X_OK && sz &&
        s9x_reg_string(e->sys, WDMKIT_ARP, "DisplayVersion", buf, sizeof(buf)) == S9X_OK) {
        e->wdmkit_ok = version_from(buf, 1, 5);
        e->wdmkit_pads = version_from(buf, 1, 7);
        e->wdmkit_found = 1;
        if (!e->wdmkit_ok) e->wdmkit_reason = S9X_TEXT_WDMKIT_OLD;
        /* The window names no version; the log does. */
        if (!e->wdmkit_pads) {
            char line[96];
            s9x_copy(line, sizeof(line), "rdc-winwdm found: ");
            s9x_copy(line + s9x_len(line), (unsigned)(sizeof(line) - s9x_len(line)), buf);
            s9x_copy(line + s9x_len(line), (unsigned)(sizeof(line) - s9x_len(line)),
                     e->wdmkit_ok ? "; 1.7 is needed for touch pads and game pads" :
                                    "; 1.5 is needed for touch screens, 1.7 for touch pads and game pads");
            e->sys->log(e->sys->ctx, line);
        }
        /* WINWDM.386 reads libraries only from its own folder. A HIDCLASS.SYS
           in SYSTEM32\DRIVERS, where rdc-usb-windows put it before 0.2.2.0,
           is not loaded. */
        path[s9x_base(path) - path] = 0;
        s9x_copy(e->wdmdir, sizeof(e->wdmdir), path);
        e->hidclass = s9x_join(name, sizeof(name), path, "HIDCLASS.SYS") &&
                      e->sys->file_size(e->sys->ctx, name, &sz) == S9X_OK && sz;
    }
    e->ntkern = s9x_join(path, sizeof(path), env->sysdir, "VMM32\\NTKERN.VXD") &&
                e->sys->file_size(e->sys->ctx, path, &sz) == S9X_OK;
#else
    (void)buf;
#endif
    return 1;
}

int s9x_platform_owner(struct s9x_eng *e)
{
    char name[S9X_MAX_NAME];
    int rc = e->sys->reg_subkey(e->sys->ctx, S9X_HKLM, S9X_PLATFORM_SETUP_KEY, 0, name,
                                sizeof(name));
    if (rc == S9X_OK) return 1;
    return rc == S9X_ABSENT ? 0 : -1;
}

/* Under the lock (record 0033 section 4): the record, the kit, the INIs,
   the devices, the backups and the platform facts are read again from
   nothing, as the first read did. */
int s9x_refacts(struct s9x_eng *e)
{
    s9x_rec_free(e->sys, &e->rec);
    s9x_kit_free(e->sys, &e->kit);
    e->kit_failure = 0;
    e->kept_count = 0;
    return s9x_facts(e);
}

static void fp_str(struct s9x_buf *b, const char *s)
{
    s9x_buf_str(b, s ? s : "-");
    s9x_buf_add(b, "|", 1);
}

static void fp_hash(struct s9x_buf *b, const char *data, unsigned long n)
{
    char hex[65];
    if (!data) {
        fp_str(b, 0);
        return;
    }
    s9x_hash_mem(data, n, hex);
    fp_str(b, hex);
}

static void fp_file(struct s9x_eng *e, struct s9x_buf *b, const char *path)
{
    char hex[65];
    int rc = path ? s9x_hash_file(e->sys, path, hex) : S9X_ABSENT;
    fp_str(b, rc == S9X_OK ? hex : rc == S9X_ABSENT ? "absent" : "unreadable");
}

/* One of the drivers Setup binds. Other products' names may begin alike,
   rdc-usb-windows' among them. */
static int rdc_loader(const char *path)
{
    static const char *const ours[] = { "RDCHID.VXD", "RDCTOUCH.SYS", "RDCUPAD.SYS", "RDCUTPAD.SYS" };
    unsigned i;
    for (i = 0; path && i < sizeof(ours) / sizeof(ours[0]); i++)
        if (s9x_ieq(s9x_base(path), ours[i])) return 1;
    return 0;
}

/* A node a selected or installed item takes. */
static int item_node(const struct s9x_eng *e, const struct s9x_dev *d)
{
    const struct s9x_obj *o;
    int i;
    for (i = 0; i < S9X_C_COUNT; i++) {
        const struct s9x_comp *c = &e->comp[i];
        int used = c->selected;
        for (o = e->rec.objs; o && !used; o = o->next)
            used = s9x_ieq(o->component, c->id);
        if (used && s9x_comp_serves(c, d)) return 1;
    }
    return 0;
}

/* Whether the run takes something out, and so gives old bindings back. */
static int takes_out(const struct s9x_eng *e)
{
    const struct s9x_obj *o;
    int i;
    if (e->uninstall || e->retire) return 1;
    for (i = 0; i < S9X_C_COUNT; i++)
        for (o = e->rec.objs; !e->comp[i].selected && o; o = o->next)
            if (o->kind == S9X_OBJ_DEVICE && s9x_ieq(o->component, e->comp[i].id)) return 1;
    return 0;
}

/* Whether this is a node Setup binds or has bound: a PS/2 mouse or an
   SMBus controller, a node on one of our drivers, one the record names and
   one an item takes. The HID collections below such a node are not: they
   come, go and change their problem codes while a composite device
   settles. A device of a listed model is taken with whatever its
   collections are bound to, saved for the removal, so a binding made on one
   meanwhile ends as one made before the run does. */
static int rests_on(const struct s9x_eng *e, const struct s9x_dev *d)
{
    const struct s9x_obj *o;
    if (d->kind == RDCHUP_PS2_MOUSE || d->kind == RDCHUP_SMBUS) return 1;
    if (rdc_loader(d->devloader) || rdc_loader(d->ntmpdriver) || item_node(e, d)) return 1;
    /* A removal gives the collections of a recorded device their old
       bindings, so there they count. */
    if (s9x_istarts(d->path, "HID\\")) {
        for (o = e->rec.objs; takes_out(e) && o; o = o->next)
            if (o->kind == S9X_OBJ_DEVICE && s9x_hid_parent(d->path, o->path)) return 1;
        return 0;
    }
    for (o = e->rec.objs; o; o = o->next)
        if (o->kind == S9X_OBJ_DEVICE && s9x_ieq(d->path, o->path)) return 1;
    return 0;
}

/* What the user agreed to beyond the plan text, and what guards it: the
   record, the backups and the saved originals as they are now, the files
   of the record, the device nodes the run rests on, the platform and host
   facts, the kit and the component decisions. A difference after consent is
   refused (record 0033 section 4). Other device nodes and the rest of the
   INI files are not here: Windows changes its device list as devices settle
   and other programs write the INIs, and what of that matters changes the
   plan text. The run goes on from the new read. A wheel helper entry added
   to WIN.INI meanwhile goes with a removal: it starts Setup's own helper,
   whose file is being removed. */
int s9x_fingerprint(struct s9x_eng *e, char hex[65])
{
    struct s9x_buf b;
    const struct s9x_obj *o;
    unsigned i;

    s9x_buf_init(&b, e->sys);
    fp_str(&b, e->folder);
    fp_file(e, &b, e->recpath);
    /* What Setup saved in SYSTEM.INI and a removal puts back, and the
       lines it would put it back over. They are read with /vxdonly too,
       which leaves the mouse alone: a change to one there during the
       Summary only refuses the run, which installs nothing, and the next
       run goes through. */
    {
        static const char *const lines[][2] = {
            { "boot", "mouse.drv" }, { "boot.description", "mouse.drv" }, { "386Enh", "mouse" }
        };
        for (i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
            struct s9x_span v;
            if (e->system_ini && s9x_ini_get(e->system_ini, lines[i][0], lines[i][1], &v))
                fp_hash(&b, v.p, v.n);
            else
                fp_str(&b, 0);
        }
    }
    {
        static const char *const saved[] = { "OldMouse", "OldMouseDesc", "Old386Mouse", "NewWheelLoad" };
        for (i = 0; i < sizeof(saved) / sizeof(saved[0]); i++) {
            struct s9x_span v;
            if (e->system_ini && s9x_ini_get(e->system_ini, "RDCHID", saved[i], &v))
                fp_hash(&b, v.p, v.n);
            else
                fp_str(&b, 0);
        }
    }
    /* A mouse or controller that Windows moved to another class key of the
       same driver is the same: the original saved is the one there at the
       write. A removal restores through the reference read at its start,
       so there it counts. */
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        int moves = d->kind == RDCHUP_PS2_MOUSE || d->kind == RDCHUP_SMBUS;
        if (!rests_on(e, d)) continue;
        fp_str(&b, d->path);
        /* A collection gets its old ids back too. */
        if (s9x_istarts(d->path, "HID\\")) fp_str(&b, d->ids);
        fp_str(&b, d->infpath);
        fp_str(&b, d->infsection);
        fp_str(&b, d->devloader);
        /* A removal binds a marked controller again (RDCHUP_HANDBACK). */
        if (d->kind == RDCHUP_SMBUS) {
            char key[S9X_PATH], mark[8];
            fp_str(&b, s9x_join(key, sizeof(key), S9X_ENUM, d->path) &&
                       s9x_reg_string(e->sys, key, RDCHUP_HANDBACK, mark, sizeof(mark)) == S9X_OK
                           ? mark : 0);
        }
        s9x_buf_dec(&b, (unsigned long)d->present);
        s9x_buf_dec(&b, d->problem);    /* a node disabled meanwhile */
        if (moves && !takes_out(e)) continue;
        fp_str(&b, d->driver);
        fp_str(&b, d->ntmpdriver);
    }
    for (i = 0; i < RDCHUP_BACKUPS; i++) fp_hash(&b, e->rdchps[i], e->rdchps_len[i]);
    fp_hash(&b, e->pairs_text, e->pairs_text ? s9x_len(e->pairs_text) : 0);
    fp_hash(&b, e->smbus_text, e->smbus_text ? s9x_len(e->smbus_text) : 0);
    /* The exports made up for lost originals are restored like the saved. */
    for (i = 0; i < e->lost_count; i++) fp_hash(&b, e->lost_text[i], s9x_len(e->lost_text[i]));
    /* Not the folder itself, whose 8.3 form is there only once it is made. */
    fp_str(&b, s9x_istarts(e->rdchps_dir, e->instdir) ? e->rdchps_dir + s9x_len(e->instdir) : e->rdchps_dir);
    for (o = e->rec.objs; o; o = o->next) {
        fp_str(&b, o->path);
        if (o->kind == S9X_OBJ_DEVICE || o->kind == S9X_OBJ_JOYSTICK) continue;
        fp_file(e, &b, o->path);
        if (o->original) fp_file(e, &b, o->original);
        if (o->pending) fp_file(e, &b, o->pending);
    }
    s9x_buf_dec(&b, (unsigned long)e->platform_present);
    s9x_buf_hex(&b, e->platform.high, 8);
    s9x_buf_hex(&b, e->platform.low, 8);
    s9x_buf_dec(&b, (unsigned long)(e->platform_setup_record + 1));
    s9x_buf_dec(&b, (unsigned long)e->wdmkit_ok);
    s9x_buf_dec(&b, (unsigned long)e->ntkern);
#ifdef S9X_FAMILY_95
    s9x_buf_dec(&b, (unsigned long)(e->wdmkit_pads * 2 + e->hidclass));
    s9x_joy_print(e, &b);
#endif
    s9x_buf_dec(&b, (unsigned long)e->kit.readable);
    for (i = 0; i < e->kit.count; i++) {
        fp_str(&b, e->kit.v[i].rel);
        fp_str(&b, e->kit.v[i].hex);
    }
    fp_str(&b, e->kit_failure);
    for (i = 0; i < S9X_C_COUNT; i++) {
        const struct s9x_comp *c = &e->comp[i];
        s9x_buf_dec(&b, (unsigned long)(c->selected * 2 + c->install));
    }
    /* The choice and what it means now (record 0011 section 3.5.7). */
    s9x_buf_hex(&b, e->kinds.ticked, 4);
    s9x_buf_hex(&b, e->kinds.missing, 4);
    s9x_buf_hex(&b, e->kinds.comps, 8);
    s9x_buf_hex(&b, e->kinds.keep, 8);
    s9x_buf_hex(&b, e->kinds.excl, 8);
    s9x_buf_hex(&b, e->parts, 4);
    s9x_buf_hex(&b, e->retire, 4);
    s9x_buf_dec(&b, (unsigned long)(e->serial + 1));
    fp_str(&b, e->serial_choice);
    s9x_buf_dec(&b, (unsigned long)(e->i2c_row + 1));
    {
        char v[S9X_PATH];
        fp_str(&b, s9x_reg_string(e->sys, S9X_SETTINGS_KEY, "SerialTouch", v, sizeof(v)) == S9X_OK ? v : 0);
    }
    fp_str(&b, s9x_serial_refusal(e));
    s9x_buf_dec(&b, (unsigned long)e->plan_result);
    if (b.failed) {
        s9x_buf_free(&b);
        return 0;
    }
    s9x_hash_mem(b.data, b.len, hex);
    s9x_buf_free(&b);
    return 1;
}

/* ---- planning ---- */

static int plan_input(struct s9x_eng *e, int uninstall, unsigned parts)
{
    struct rdchup_input *in = &e->in;
    unsigned i;
    static const struct rdchup_input empty = { 0 };

    *in = empty;
    if (!build_nodes(e, uninstall, parts)) return 0;
    if (!e->plan) {
        e->plan = s9x_alloc(e->sys, sizeof(*e->plan));
        if (!e->plan) return 0;
    }
    /* Live exports from an earlier plan stay valid only for it. */
    for (i = 0; i < e->export_count; i++) s9x_buf_free(&e->exports[i]);
    e->export_count = 0;
    in->system_ini = e->system_ini;
    in->win_ini = e->win_ini;
    in->system_directory = e->env->sysdir;
    in->platform_present = e->platform_present;
    in->platform = e->platform;
    in->registry.context = e;
    in->registry.node = node_cb;
    in->registry.export_ps2 = export_cb;
    for (i = 0; i < RDCHUP_BACKUPS; i++) {
        in->rdchps[i].data = e->rdchps[i];
        in->rdchps[i].length = (unsigned)e->rdchps_len[i];
    }
    in->ps2_backup = e->pairs;
    in->ps2_backup_count = e->pair_count;
    in->smbus_backup = e->smbus;
    in->smbus_backup_count = e->smbus_count;
    in->remove_settings = e->opt->purge == 1;
#ifndef S9X_FAMILY_95
    in->hid_mouse = uninstall;
#endif
    return 1;
}

/* The wheel helper is out of the plan: neither started nor remembered as
   Setup's own entry. */
static void plan_no_wheel(struct rdchup_plan *p)
{
    unsigned i, n = 0;
    p->set_win_load = p->set_win_run = p->delete_win_load = 0;
    for (i = 0; i < p->edit_count; i++)
        if (!(s9x_ieq(p->edits[i].section, BACKUP_SECTION) && s9x_ieq(p->edits[i].key, "NewWheelLoad")))
            p->edits[n++] = p->edits[i];
    p->edit_count = n;
}

/* The planner's plan for the whole removal, or for the pointing parts the
   choice of kinds needs (e->parts). */
int s9x_plan_pointing(struct s9x_eng *e, int uninstall)
{
    if (!plan_input(e, uninstall, uninstall ? S9X_P_ALL : e->parts)) return 0;
    if (uninstall) {
        e->plan_result = rdchup_uninstall(&e->in, e->plan);
        return 1;
    }
    e->in.vxd_only = !(e->parts & S9X_P_MOUSE);
#ifndef S9X_FAMILY_95
    /* On 95 their pointer takes RDCMOU.DRV, or rdc-usb-windows' own way. */
    e->in.hid_mouse = e->comp[S9X_C_USB].selected || e->comp[S9X_C_TPADS].selected;
#endif
    e->plan_result = rdchup_install(&e->in, e->plan);
    if (e->plan_result == RDCHUP_OK && !(e->parts & S9X_P_WHEEL)) plan_no_wheel(e->plan);
    if (!(e->parts & S9X_P_VXD)) e->plan->install_vxd = 0;
    return 1;
}

int s9x_plan_retire(struct s9x_eng *e)
{
    if (!plan_input(e, 1, e->retire)) return 0;
    e->plan_result = rdchup_uninstall(&e->in, e->plan);
    if (e->plan_result == RDCHUP_OK && !(e->retire & S9X_P_WHEEL)) plan_no_wheel(e->plan);
    return 1;
}

/* ---- components ---- */

static void comp_init(struct s9x_comp *c, const char *id, const char *name, const char *inf)
{
    c->id = id;
    c->name = name;
    c->inf = inf;
    c->offered = 1;
    c->available = 1;
}

static int add_file(struct s9x_eng *e, struct s9x_comp *c, const char *name)
{
    return s9x_idlist_add(e->sys, &c->files, name, s9x_len(name));
}

/* A USB row is detected by a node it may bind: another vendor's driver
   keeps its device and is not offered (record 0011 sections 8 and 10). */
/* By its Enum path or by a hardware id of its own. */
static int untried_dev(const struct s9x_dev *d)
{
    unsigned i;
    if (rdc_untried_id(d->path) || rdc_apple_id(d->path)) return 1;
    for (i = 0; i < sizeof(rdc_untried_ids) / sizeof(rdc_untried_ids[0]); i++)
        if (s9x_dev_has_id(d, rdc_untried_ids[i])) return 1;
    return 0;
}

int s9x_comp_serves(const struct s9x_comp *c, const struct s9x_dev *d)
{
    /* The touch pads' own untried ids are mice by what they show. */
    if (c->touchpads)
        return (c->take_untried && s9x_dev_matches(d, &c->untried)) || (d->touchpad && !untried_dev(d));
    if (s9x_dev_matches(d, &c->models)) return 1;
    /* An untried id is taken only when asked for, whatever its parts show. */
    if (untried_dev(d)) return c->take_untried && s9x_dev_matches(d, &c->untried);
    return c->touchscreens && d->touchscreen;
}

int s9x_comp_untried(const struct s9x_comp *c, const struct s9x_dev *d)
{
    return c->take_untried && s9x_dev_matches(d, &c->untried) && !s9x_dev_matches(d, &c->models);
}

const char *s9x_untried_inf(int group)
{
    return group == S9X_UNT_APPLE ? S9X_APPLE_INF : S9X_UNTRIED_INF;
}

enum s9x_comp_id s9x_untried_comp(int group)
{
    return group == S9X_UNT_APPLE ? S9X_C_TPADS : S9X_C_USB;
}

int s9x_untried_recorded(const struct s9x_eng *e, int group)
{
    const char *id = group == S9X_UNT_APPLE ? "touchpads" : "usb";
    const struct s9x_obj *o;
    for (o = e->rec.objs; o; o = o->next)
        if (o->kind != S9X_OBJ_DEVICE && s9x_ieq(o->component, id) &&
            s9x_ieq(s9x_base(o->path), s9x_untried_inf(group)))
            return 1;
    return 0;
}

/* A driver somebody installed for a collection works with the generic HID
   driver below it, so that one stays too. Windows keeps the INFs of other
   makers in INF\OTHER. */
enum s9x_owner s9x_node_owner(const struct s9x_eng *e, const struct s9x_comp *c, const struct s9x_dev *d,
                              const char *own_sys)
{
    enum s9x_owner owner = s9x_usb_owner(d, own_sys);
    char path[S9X_PATH];
    unsigned long size;
    unsigned i;
    if (owner != S9X_OWNER_GENERIC || !c->touchscreens || s9x_dev_matches(d, &c->models)) return owner;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *h = &e->devs.v[i];
        if (h->present && h->infpath && *h->infpath && s9x_istarts(h->path, "HID\\") &&
            s9x_hid_parent(h->path, d->path) &&
            s9x_join(path, sizeof(path), e->infother, s9x_base(h->infpath)) &&
            e->sys->file_size(e->sys->ctx, path, &size) == S9X_OK)
            return S9X_OWNER_OTHER;
    }
    return owner;
}

static int any_eligible(struct s9x_eng *e, const struct s9x_comp *c, const char *own_sys)
{
    unsigned i;
    for (i = 0; i < e->devs.count; i++)
        if (e->devs.v[i].present && s9x_comp_serves(c, &e->devs.v[i]) &&
            s9x_node_owner(e, c, &e->devs.v[i], own_sys) != S9X_OWNER_OTHER)
            return 1;
    return 0;
}

static const char *usb_sys(enum s9x_comp_id id)
{
    return id == S9X_C_USB ? S9X_TOUCH_SYS : id == S9X_C_PADS ? "RDCUPAD.SYS" :
           id == S9X_C_TPADS ? S9X_TPAD_SYS : 0;
}

static void check_files(struct s9x_eng *e, struct s9x_comp *c)
{
    unsigned i;
    const char *before = e->kit_failure;
    c->files_ok = 1;
    for (i = 0; i < c->files.count; i++) {
        if (!kit_file_ok(e, c->files.id[i])) {
            c->available = c->files_ok = 0;
            c->reason = "a package file is missing or damaged";
            if (!before) before = e->kit_failure;
        }
    }
}

static void read_models(struct s9x_eng *e, struct s9x_comp *c, const char *section)
{
    char *inf = 0;
    if (read_kit_text(e, c->inf, &inf) != S9X_OK ||
        s9x_inf_models(e->sys, inf, section, &c->models) != S9X_OK) {
        c->available = c->files_ok = 0;
        c->reason = "a package file is missing or damaged";
    }
    s9x_free(e->sys, inf);
}

int s9x_bus_new_enough(const struct rdchup_version *v)
{
    const unsigned long ms = (unsigned long)(PLAT_FIRST_CLIENT_FREE_FILE_VERSION >> 32);
    const unsigned long ls = (unsigned long)(PLAT_FIRST_CLIENT_FREE_FILE_VERSION & 0xffffffffUL);
    return v->high > ms || (v->high == ms && v->low >= ls);
}

static void i2c_gate(struct s9x_eng *e, struct s9x_comp *c)
{
    char path[S9X_PATH], *inf = 0;
    struct s9x_idlist files;
    unsigned long sz;
    unsigned i;
    int ok;
    struct rdchup_version v;

    files.id = 0;
    files.count = 0;
    ok = kit_path(e, "PLAT.VXD", path, sizeof(path)) &&
         e->sys->file_version(e->sys->ctx, path, &v.high, &v.low) == S9X_OK && s9x_bus_new_enough(&v);
    /* Every file the INF copies must be in the kit (record 0033 sections
       5 and 10). */
    if (ok) ok = read_kit_text(e, "PLATDEV.INF", &inf) == S9X_OK &&
                 s9x_inf_copyfiles(e->sys, inf, &files) == S9X_OK && files.count;
    for (i = 0; ok && i < files.count; i++) {
        if (e->uninstall) break;
        ok = s9x_kit_find(&e->kit, S9X_FOLDER, files.id[i]) != 0 &&
             kit_path(e, files.id[i], path, sizeof(path)) &&
             e->sys->file_size(e->sys->ctx, path, &sz) == S9X_OK;
    }
    s9x_free(e->sys, inf);
    s9x_idlist_free(e->sys, &files);
    if (!ok && c->available) {
        c->available = 0;
        c->reason = "the package's I2C bus driver is not the client-free build";
    }
}

#ifdef S9X_FAMILY_95
/* No device is of the row's kind, but one runs the generic HID driver, whose
   older versions do not tell which it is. */
static int unmarked(const struct s9x_eng *e, enum s9x_comp_id id)
{
    unsigned i;
    int generic = 0;
    if (!e->comp[id].available || e->comp[id].detected) return 0;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        if (d->present && d->ntmpdriver && s9x_ieq(s9x_base(d->ntmpdriver), "RDCUHDU.SYS")) generic = 1;
    }
    return generic;
}

static void needs_host(const struct s9x_eng *e, struct s9x_comp *c)
{
    if (!c->available) return;
    c->reason = e->ntkern ? "the Windows 95 USB supplement (NTKERN.VXD) is installed" :
                !e->wdmkit_pads ? (e->wdmkit_found ? S9X_TEXT_WDMKIT_OLD : "rdc-winwdm is not installed") :
                !e->hidclass ? "rdc-usb-windows is not installed" : 0;
    if (c->reason) c->available = 0;
}
#endif

#ifdef S9X_FAMILY_98ME
/* The untried ids, from their own INF. A folder without it offers no row. */
static void read_untried(struct s9x_eng *e, int group)
{
    struct s9x_comp *c = &e->comp[s9x_untried_comp(group)];
    const char *name = s9x_untried_inf(group);
    /* the models section of each group's INF */
    const char *models = group == S9X_UNT_APPLE ? "Models" : "RDC";
    const char *before = e->kit_failure;
    char *inf = 0;
    e->untried_offered[group] = kit_file_ok(e, name) && read_kit_text(e, name, &inf) == S9X_OK &&
                                s9x_inf_models(e->sys, inf, models, &c->untried) == S9X_OK &&
                                c->untried.count;
    e->kit_failure = before;
    s9x_free(e->sys, inf);
}
#endif

/* The row's tick, the switch or the record puts the untried ids beside the
   listed ones; nothing else does. */
void s9x_untried_apply(struct s9x_eng *e)
{
    int g;
    for (g = 0; g < S9X_UNT_COUNT; g++) {
        enum s9x_comp_id id = s9x_untried_comp(g);
        struct s9x_comp *c = &e->comp[id];
        int asked = g == S9X_UNT_APPLE ? e->opt->untried_apple : e->opt->untried_touch;
        if (!e->untried_offered[g]) continue;
        c->take_untried = e->untried[g] || (asked == 1 && !e->untried_off[g]) ||
                          s9x_untried_recorded(e, g);
        c->detected = any_eligible(e, c, usb_sys(id));
    }
}

int s9x_screens_off(const struct s9x_eng *e)
{
#ifdef S9X_FAMILY_95
    return !e->env->usb_screens_95;
#else
    return e->edition == 2 && !e->env->usb_screens_me;
#endif
}

void s9x_components(struct s9x_eng *e)
{
    struct s9x_comp *c;
    unsigned i;

    /* Built again from nothing when the facts are read again. */
    for (i = 0; i < S9X_C_COUNT; i++) {
        static const struct s9x_comp zero = { 0 };
        s9x_idlist_free(e->sys, &e->comp[i].models);
        s9x_idlist_free(e->sys, &e->comp[i].files);
        s9x_idlist_free(e->sys, &e->comp[i].untried);
        e->comp[i] = zero;
    }
    c = &e->comp[S9X_C_POINTING];
    comp_init(c, "pointing", "Pointing devices (PS/2 and SMBus)", "RDCMOU.INF");
    c->detected = 1;
    add_file(e, c, "RDCHID.VXD");
    add_file(e, c, "RDCMOU.DRV");
    add_file(e, c, "RDCWHL.EXE");
    add_file(e, c, "RDCMOU.INF");
    add_file(e, c, "RDCSMBD.INF");
    add_file(e, c, "RDCHDI.EXE");
    add_file(e, c, "SETUP.EXE");
    check_files(e, c);

    c = &e->comp[S9X_C_USB];
    for (i = 0; i < S9X_UNT_COUNT; i++) e->untried_offered[i] = 0;
#ifdef S9X_FAMILY_95
    comp_init(c, "usb", "USB touch screens", "RDCTOUCW.INF");
    /* Its name stays: a record's rows are removed by it. */
    if (s9x_screens_off(e)) {
        read_models(e, c, "RDC");       /* for the log */
        c->offered = c->available = 0;
    } else {
        c->touchscreens = 1;
        add_file(e, c, "RDCTOUCH.SYS");
        add_file(e, c, "RDCTOUCW.INF");
        check_files(e, c);
        read_models(e, c, "RDC");
        c->detected = any_eligible(e, c, usb_sys(S9X_C_USB));
        /* Its pointer goes through RDCMOU.DRV (record 0040). */
        if (c->available && e->foreign_mouse) {
            c->available = 0;
            c->reason = "SYSTEM.INI names another mouse driver.";
        } else if (c->available && e->ntkern) {
            c->available = 0;
            c->reason = "the Windows 95 USB supplement (NTKERN.VXD) is installed";
        } else if (c->available && !e->wdmkit_ok) {
            c->available = 0;
            c->reason = e->wdmkit_reason;
        } else if (c->available && !e->hidclass) {
            c->available = 0;
            c->reason = "rdc-usb-windows is not installed";
        }
    }
#else
    comp_init(c, "usb", "USB touch screens", "RDCTCH9X.INF");
    if (s9x_screens_off(e)) {
        read_models(e, c, "RDC");       /* for the log */
        c->offered = c->available = 0;
    } else {
        c->touchscreens = 1;
        add_file(e, c, "RDCTOUCH.SYS");
        add_file(e, c, "RDCTCH9X.INF");
        check_files(e, c);
        read_models(e, c, "RDC");
        c->detected = any_eligible(e, c, usb_sys(S9X_C_USB));
#ifdef S9X_FAMILY_98ME
        read_untried(e, S9X_UNT_PANELS);
        s9x_untried_apply(e);
#endif
    }
#endif

    c = &e->comp[S9X_C_PADS];
#ifdef S9X_FAMILY_98ME
    comp_init(c, "pads", "USB game pads", "RDCUPAD9.INF");
    add_file(e, c, "RDCUPAD.SYS");
    add_file(e, c, "RDCUPAD9.INF");
    check_files(e, c);
    read_models(e, c, "Models");
    c->detected = any_eligible(e, c, usb_sys(S9X_C_PADS));
#else
    comp_init(c, "pads", "USB game pads", "RDCUPADW.INF");
    add_file(e, c, "RDCUPAD.SYS");
    add_file(e, c, "RDCUPADW.INF");
    add_file(e, c, "RDCUPAD.VXD");
    check_files(e, c);
    read_models(e, c, "Models");
    c->detected = any_eligible(e, c, usb_sys(S9X_C_PADS));
    s9x_joy_facts(e);
    needs_host(e, c);
    /* A HID game pad is not among Windows' devices under the pad driver: the
       HID class stand-in tells of it. */
    e->pads_by_hand = 0;
    if (c->available && e->sys->hid_pads) {
        int pads = e->sys->hid_pads(e->sys->ctx);
        if (pads > 0) c->detected = 1;
        else if (!pads && !c->detected) e->pads_by_hand = 1;
    }
#endif

    c = &e->comp[S9X_C_TPADS];
    comp_init(c, "touchpads", "USB touch pads", S9X_TPAD_INF);
    c->touchpads = 1;
    add_file(e, c, S9X_TPAD_SYS);
    add_file(e, c, c->inf);
    check_files(e, c);
    c->detected = any_eligible(e, c, S9X_TPAD_SYS);
#ifdef S9X_FAMILY_95
    needs_host(e, c);
#endif
#ifdef S9X_FAMILY_98ME
    read_untried(e, S9X_UNT_APPLE);
    s9x_untried_apply(e);
#endif

    c = &e->comp[S9X_C_I2C];
    comp_init(c, "i2c", "I2C bus driver", "PLATDEV.INF");
    add_file(e, c, "PLAT.VXD");
    add_file(e, c, "PLATDEV.INF");
    check_files(e, c);
    read_models(e, c, 0);
    i2c_gate(e, c);
    if (c->available && e->platform_setup_record) {
        c->available = 0;
        c->reason = e->platform_setup_record > 0 ? "the I2C bus driver is managed by the platform's Setup"
                                                 : "the platform's Setup record cannot be read";
    }
    /* The rows' models are read: the Start menu facts use them. */
    s9x_app_facts(e);
#ifdef S9X_FAMILY_98ME
    for (i = 0; i < e->devs.count; i++) {
        const char *p = e->devs.v[i].path;
        if (e->devs.v[i].present &&
            (s9x_istarts(p, "ACPI\\PNP0C50\\") || s9x_istarts(p, "ACPI\\ACPI0C50\\")))
            c->detected = 1;
    }
#endif
}

/* ---- the plan text ---- */

static void line2(struct s9x_buf *b, const char *a, const char *c)
{
    s9x_buf_str(b, "  ");
    s9x_buf_str(b, a);
    s9x_buf_line(b, c);
}

static int comp_rows(const struct s9x_eng *e, const char *id)
{
    const struct s9x_obj *o;
    for (o = e->rec.objs; o; o = o->next)
        if (s9x_ieq(o->component, id)) return 1;
    return 0;
}

/* The reduced plan of record 0011 section 6.1 step 11: /vxdonly, or the
   planner's own choice with a foreign mouse driver (record 0011 section
   6.1 step 3). Neither places the settings program or adds a Start menu
   item. */
int s9x_vxd_plan(const struct s9x_eng *e)
{
    return e->opt->vxdonly == 1 || e->foreign_mouse;
}

/* The INI lines are named only where the plan changes them. */
static void describe_ini(const struct rdchup_plan *p, struct s9x_buf *b, int mouse_goes, int wheel_goes)
{
    unsigned i;
    int mouse = 0;
    for (i = 0; i < p->edit_count; i++)
        if (s9x_ieq(p->edits[i].key, "mouse.drv") || s9x_ieq(p->edits[i].key, "mouse")) mouse = 1;
    if (mouse_goes && mouse) line2(b, "Restore the mouse driver in SYSTEM.INI", "");
    if (wheel_goes && (p->set_win_load || p->delete_win_load || p->set_win_run))
        line2(b, "Take the wheel helper out of WIN.INI", "");
}

/* Whether a removal takes this component's drivers out. */
static int comp_goes(const struct s9x_eng *e, unsigned i)
{
    /* A bus the platform's Setup manages stays. */
    if (i == S9X_C_I2C && e->platform_setup_record) return 0;
    return e->comp[i].name && comp_rows(e, e->comp[i].id);
}

/* Every part a removal takes out, by the names the other pages use. */
static void describe_removal(struct s9x_eng *e, struct s9x_buf *b)
{
    const struct rdchup_plan *p = e->plan;
    unsigned parts = s9x_parts_now(e), i;
    int devices = p->ps2_count || p->smbus_count;
    for (i = 1; i < S9X_C_COUNT; i++) devices |= comp_goes(e, i);
    if (devices) s9x_buf_line(b, "Setup removes the RDC WinHID drivers from these devices.");
    else line2(b, "Remove RDC WinHID and restore the saved originals", "");
    if (p->ps2_count) line2(b, s9x_conn_label(RK_R_PS2_POINTER), "");
    if (p->smbus_count) line2(b, s9x_conn_label(RK_R_SMB_PAD), "");
    for (i = 1; i < S9X_C_COUNT; i++)
        if (comp_goes(e, i)) line2(b, e->comp[i].name, "");
    s9x_serial_describe(e, b);
    describe_ini(p, b, 1, 1);
    if ((parts & S9X_P_VXD) || p->remove_settings_key)
        line2(b, "Remove RDCHID.VXD", p->remove_settings_key ? " and its settings" : "");
    if (comp_rows(e, "app")) line2(b, "Remove the RDC WinHID settings program (RDCHCF32.EXE)", "");
    if (comp_rows(e, "status")) line2(b, "Remove the RDC WinHID status program (RDCHMON.EXE)", "");
}

/* A device Setup binds: by its ID in the plan, by name on a page. */
static void bind_line(struct s9x_eng *e, struct s9x_buf *b, const char *plan, const char *instance,
                      int role)
{
    char label[S9X_LABEL];
    if (e->paging)
        line2(b, "Install for: ",
              s9x_page_label(e, instance, s9x_conn_label(role), label, sizeof(label)));
    else line2(b, plan, instance);
}

void s9x_describe(struct s9x_eng *e, struct s9x_buf *b)
{
    unsigned i;
    const struct rdchup_plan *p = e->plan;

    e->takes_back = e->retire_text.len != 0;
    s9x_buf_str(b, "RDC WinHID Setup " RDCH_PRODUCT_VERSION " (" S9X_FOLDER ") on Windows ");
    s9x_buf_line(b, e->env->version_number);
    if (e->lost.len) s9x_buf_add(b, e->lost.data, e->lost.len);
    if (e->all_off) s9x_buf_line(b, "No items are selected. This removes RDC WinHID. Continue?");
    if (!e->uninstall) {
        if (s9x_folder_other(e)) {
            s9x_buf_str(b, "Install in: ");
            s9x_buf_line(b, e->folder);
        }
        s9x_buf_line(b, "Drivers and programs to install:");
        s9x_describe_rows(e, b);
        {
            int on, offered;
            s9x_i2c_row(e, &on, &offered);
            if (offered && !on)
                s9x_buf_line(b, "  I2C touch pad, mouse or touch screen: Setup cannot look for one on this Windows. "
                                "To install the I2C drivers, run SETUP /ADD:TOUCHPAD,MOUSE,TOUCH.");
        }
        /* What the package or this Windows cannot have, by name. */
        for (i = 1; i < S9X_C_COUNT; i++) {
            const struct s9x_comp *c = &e->comp[i];
            if (!c->offered || c->available) continue;
            s9x_buf_str(b, "  Not available: ");
            s9x_buf_str(b, c->name);
            s9x_buf_str(b, " (");
            s9x_buf_str(b, c->reason);
            if (!c->files_ok && e->kit_failure) {
                s9x_buf_str(b, ": ");
                s9x_buf_str(b, e->kit_failure);
            }
            s9x_buf_line(b, ")");
        }
#ifdef S9X_FAMILY_95
        if (unmarked(e, S9X_C_TPADS))
            s9x_buf_line(b, "  No USB touch pad found. Plug it in, then run Setup again. "
                            "If it is plugged in, update rdc-usb-windows.");
        if (unmarked(e, S9X_C_USB))
            s9x_buf_line(b, "  No USB touch screen found. Plug it in, then run Setup again. "
                            "If it is plugged in, update rdc-usb-windows.");
#endif
    }
    if (!p) return;
    s9x_buf_line(b, "Plan:");
    if (e->plan_result != RDCHUP_OK) {
        line2(b, "Refused: ", p->message ? p->message : "a saved original is missing, ambiguous or invalid");
        return;
    }
    if (p->message && p->message_mouse.data) {
        s9x_buf_str(b, "  ");
        for (i = 0; p->message[i]; i++) {
            if (p->message[i] == '%' && p->message[i + 1] == 's') {
                s9x_buf_add(b, p->message_mouse.data, p->message_mouse.length);
                i++;
            } else {
                s9x_buf_add(b, p->message + i, 1);
            }
        }
        s9x_buf_add(b, "\r\n", 2);
    }
    if (e->uninstall) {
        describe_removal(e, b);
        return;
    }
    if (e->retire_text.len) s9x_buf_add(b, e->retire_text.data, e->retire_text.len);
    if (p->install_vxd) line2(b, "Install RDCHID.VXD and register it to start with Windows", "");
    if (e->opt->vxdonly != 1) {
        if (p->edit_count)
            line2(b, e->parts & S9X_P_MOUSE ? "Select the RDC mouse driver in SYSTEM.INI" :
                                              "Put Windows' own mouse line back in SYSTEM.INI", "");
        if (p->set_win_load) line2(b, "Start the wheel helper from WIN.INI", "");
        for (i = 0; i < p->ps2_count; i++)
            bind_line(e, b, "Bind the PS/2 device with RDCMOU.INF: ", p->ps2[i].instance, RK_R_PS2_POINTER);
        for (i = 0; i < p->smbus_target_count; i++)
            bind_line(e, b, "Bind the SMBus controller with RDCSMBD.INF: ", p->smbus_targets[i].instance,
                      RK_R_SMB_PAD);
    }
    for (i = 1; i < S9X_C_COUNT; i++) {
        const struct s9x_comp *c = &e->comp[i];
        unsigned j;
        if (!c->offered) continue;
        if (!c->selected && comp_rows(e, c->id) && e->opt->vxdonly != 1) {
            e->takes_back = 1;
            line2(b, "Remove: ", c->name);
        }
        if (!c->selected) continue;
        if (!c->install) {
            line2(b, "Kept as installed: ", c->name);
            continue;
        }
#ifdef S9X_FAMILY_95
        if (i == S9X_C_I2C && !s9x_bus_places(e, &e->devs)) continue;
#endif
        line2(b, "Install: ", c->name);
#ifdef S9X_FAMILY_95
        if (i == S9X_C_PADS) s9x_joy_describe(e, b);
#endif
        if (i == S9X_C_TPADS) line2(b, "  If you connect another USB touch pad later, run Setup again.", "");
        if (i == S9X_C_USB) line2(b, "  If you connect another USB touch screen later, run Setup again.", "");
        if (!usb_sys((enum s9x_comp_id)i)) continue;
        for (j = 0; j < e->devs.count; j++) {
            const struct s9x_dev *d = &e->devs.v[j];
            char id[S9X_PATH], label[S9X_LABEL];
            if (d->present && s9x_comp_serves(c, d) &&
                s9x_node_owner(e, c, d, usb_sys((enum s9x_comp_id)i)) == S9X_OWNER_OTHER)
                line2(b, "Left alone (another driver serves it): ",
                      e->paging ? s9x_page_label(e, d->path, c->name, label, sizeof(label))
                                : s9x_shown(d->path, id, sizeof(id)));
        }
    }
    s9x_serial_describe(e, b);
    if (!e->app_keep && comp_rows(e, "app")) {
        e->takes_back = 1;
        line2(b, "Remove the RDC WinHID settings program (RDCHCF32.EXE)", "");
    }
    if (!e->mon_keep && comp_rows(e, "status")) {
        e->takes_back = 1;
        line2(b, "Remove the RDC WinHID status program (RDCHMON.EXE)", "");
    }
    if (e->mon_install && !s9x_vxd_plan(e)) line2(b, "Install the RDC WinHID status program (RDCHMON.EXE)", "");
    if (!s9x_vxd_plan(e)) s9x_app_describe(e, b);
}

/* The plan as the window shows it: the devices by name. The first pass
   learns which names two devices share, the second writes them. The plan
   itself keeps the IDs: the consent under the lock compares it. */
void s9x_describe_page(struct s9x_eng *e, struct s9x_buf *b)
{
    struct s9x_buf first;
    s9x_buf_init(&first, e->sys);
    e->paged_count = 0;
    e->labels_set = 0;
    e->paging = 1;
    s9x_describe(e, &first);
    s9x_set_labels(e);
    s9x_describe(e, b);
    e->paging = 0;
    s9x_buf_free(&first);
}

/* What leaves with a kind that was cleared; e->plan is the plan of
   s9x_plan_retire. */
void s9x_describe_retire(struct s9x_eng *e, struct s9x_buf *b)
{
    const struct rdchup_plan *p = e->plan;
    describe_ini(p, b, (e->retire & S9X_P_MOUSE) != 0, (e->retire & S9X_P_WHEEL) != 0);
    if ((e->retire & S9X_P_PS2) && p->ps2_count) line2(b, "Restore: ", s9x_conn_label(RK_R_PS2_POINTER));
    if ((e->retire & S9X_P_SMBUS) && p->smbus_count) line2(b, "Restore: ", s9x_conn_label(RK_R_SMB_PAD));
    if (e->retire & S9X_P_VXD) line2(b, "Remove RDCHID.VXD", e->opt->purge == 1 ? " and its settings" : "");
}

void s9x_eng_free(struct s9x_eng *e)
{
    unsigned i;
    free_backups(e);
    for (i = 0; i < e->export_count; i++) s9x_buf_free(&e->exports[i]);
    s9x_free(e->sys, e->exports);
    e->exports = 0;
    e->export_count = 0;
    s9x_free(e->sys, e->nodes);
    e->nodes = 0;
    s9x_free(e->sys, e->plan);
    e->plan = 0;
    s9x_free(e->sys, e->system_ini);
    s9x_free(e->sys, e->win_ini);
    for (i = 0; i < e->plan_text_keep_count; i++) s9x_free(e->sys, e->plan_text_keep[i]);
    e->plan_text_keep_count = 0;
    e->system_ini = e->win_ini = 0;
    s9x_devs_free(e->sys, &e->devs);
    s9x_idlist_free(e->sys, &e->ps2_ids);
    for (i = 0; i < S9X_C_COUNT; i++) {
        s9x_idlist_free(e->sys, &e->comp[i].models);
        s9x_idlist_free(e->sys, &e->comp[i].files);
        s9x_idlist_free(e->sys, &e->comp[i].untried);
    }
    s9x_kit_free(e->sys, &e->kit);
    s9x_rec_free(e->sys, &e->rec);
    s9x_undo_forget(e);
    s9x_buf_free(&e->plan_text);
    s9x_buf_free(&e->retire_text);
    s9x_buf_free(&e->manual);
    s9x_buf_free(&e->named);
}
