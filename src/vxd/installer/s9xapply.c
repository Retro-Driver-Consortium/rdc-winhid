/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Install in the order of record 0033 section 6.1: lock, install
   directory and PKG copy, helper probe, the planner's backups, its copy
   list, the static install, the INI edits, the device installs, the I2C
   bus row, the USB rows, the Add/Remove entry and the post-install check.
   A failed step undoes this run's steps from the journal and keeps the
   backups (section 6.1, last paragraph). */
#include "s9xview.h"

#define BACKUP_SECTION "RDCHID"
#define STATIC_INSTALL "RDC.StaticInstall"

/* The two keys the static install writes, as they were before its job. */
struct static_keys {
    struct s9x_tree vxd, settings;
    int read;
};

/* A device job owes the restart whatever it answers. The static install,
   which copies nothing, owes it only when one of its keys differs after
   it. Any other job than the probe owes too. */
static void owe_job(struct s9x_eng *e, const char *job, const char *device, const char *section,
                    unsigned flags, struct static_keys *k)
{
    k->read = 0;
    if (s9x_ieq(job, "probe")) return;
    if (s9x_ieq(job, "section") && s9x_ieq(section, STATIC_INSTALL) && (flags & S9X_JOB_NOCOPY)) {
        if (s9x_tree_capture(e->sys, S9X_HKLM, S9X_VXD_KEY, &k->vxd) != S9X_OK) {
            s9x_owe(e, "the driver's registration could not be read", 0);
            return;
        }
        if (s9x_tree_capture(e->sys, S9X_HKLM, S9X_SETTINGS_KEY, &k->settings) != S9X_OK) {
            s9x_tree_free(e->sys, &k->vxd);
            s9x_owe(e, "the driver's settings could not be read", 0);
            return;
        }
        k->read = 1;
        return;
    }
    s9x_owe(e, "a device's driver was installed or removed: ", device ? device : section);
    if (!(flags & S9X_JOB_RESTART)) e->live_job = 1;
    /* The check at a start has no phase of its own to say it. */
    if (e->opt->verify == 1) s9x_keep_debt(e);
}

static int key_changed(struct s9x_eng *e, const char *key, struct s9x_tree *was)
{
    struct s9x_tree now;
    int same = 0;
    if (s9x_tree_capture(e->sys, S9X_HKLM, key, &now) == S9X_OK) {
        same = s9x_tree_equal(was, &now);
        s9x_tree_free(e->sys, &now);
    }
    s9x_tree_free(e->sys, was);
    return !same;
}

static void owe_registry(struct s9x_eng *e, struct static_keys *k)
{
    if (!k->read) return;
    if (key_changed(e, S9X_VXD_KEY, &k->vxd)) s9x_owe(e, "registry: ", S9X_VXD_KEY);
    if (key_changed(e, S9X_SETTINGS_KEY, &k->settings)) s9x_owe(e, "registry: ", S9X_SETTINGS_KEY);
}

int s9x_helper_job(struct s9x_eng *e, const char *job, const char *device, const char *inf,
                   const char *section, unsigned flags, struct s9x_jobres *r)
{
    struct static_keys reg;
    int rc;
    r->verdict[0] = r->detail[0] = 0;
    r->complete = 0;
    if (e->helper_pending || (!e->helper_ok && !s9x_ieq(job, "probe"))) return S9X_FAIL;
    /* Owed from the moment the job is given, whatever it answers. */
    if (flags & S9X_JOB_RESTART) e->owed = 1;
    owe_job(e, job, device, section, flags, &reg);
    /* The device installer of Windows has windows of its own. */
    s9x_asks(e, 1);
    rc = s9x_job_run(e->sys, e->helper_dir, job, device, inf, section, flags, r);
    s9x_asks(e, 0);
    owe_registry(e, &reg);
    if (rc == S9X_PENDING) {
        /* It may still be changing the system: the run stops here, with
           no rollback and no record write, and a later run (after the
           restart) goes on from the record (record 0033 section 6.1). */
        e->helper_pending = 1;
        e->out.failed = 1;
        s9x_log(e->sys, "Helper job did not end: ", job, device);
        s9x_buf_line(&e->named, S9X_TEXT_HELPER_PENDING);
    }
    return rc;
}

int s9x_write_record(struct s9x_eng *e, const char *phase)
{
    struct s9x_buf b;
    unsigned i;
    int first = 1;

    /* Only a first installation can be taken back when it was cut. */
    if (s9x_ieq(phase, "applying") ? !e->rec.phase && !s9x_set(e->sys, &e->rec.first, "1")
                                   : !s9x_ieq(phase, "failed") && !s9x_ieq(phase, "removing") &&
                                         !s9x_set(e->sys, &e->rec.first, 0))
        return 0;
    if (!s9x_set(e->sys, &e->rec.version, RDCH_PRODUCT_VERSION) ||
        !s9x_set(e->sys, &e->rec.folder, S9X_FOLDER) || !s9x_set(e->sys, &e->rec.phase, phase) ||
        !s9x_debt_line(e, phase))
        return 0;
    /* /verify neither selects components nor plans: it keeps what the
       install recorded; nor does a VxD-only retry over an install (record
       0011 section 6.1 step 11: earlier components and integrations stay). */
    if (!e->uninstall && e->opt->verify != 1 &&
        !(e->opt->vxdonly == 1 && e->rec.components && e->rec.plan)) {
        s9x_buf_init(&b, e->sys);
        for (i = 0; i < S9X_C_COUNT; i++) {
            if (!e->comp[i].offered || !e->comp[i].selected) continue;
            if (!first) s9x_buf_add(&b, ",", 1);
            s9x_buf_str(&b, e->comp[i].id);
            first = 0;
        }
        if (b.failed) {
            s9x_buf_free(&b);
            return 0;
        }
        s9x_free(e->sys, e->rec.components);
        e->rec.components = s9x_buf_take(&b);
        if (!s9x_set(e->sys, &e->rec.plan, s9x_vxd_plan(e) ? "vxdonly" : "full"))
            return 0;
    }
    return s9x_rec_write(e->sys, e->recpath, &e->rec) == S9X_OK;
}

static void manual_steps(struct s9x_eng *e, const char *device)
{
    s9x_buf_str(&e->manual, "  ");
    s9x_buf_str(&e->manual, device);
    s9x_buf_str(&e->manual, ": open Device Manager, select the device, choose Update Driver "
                            "(Change Driver on Windows 95), then Have Disk, and give the folder ");
    s9x_buf_line(&e->manual, e->pkgdir);
    s9x_log(e->sys, "Manual install needed: ", device, 0);
    e->out.pending = 1;
}

/* ---- INI edits ---- */

static int ini_unchanged(struct s9x_eng *e, const char *name, const char *snapshot,
                         unsigned long len, char **live, unsigned long *live_len)
{
    char path[S9X_PATH];
    if (!s9x_join(path, sizeof(path), e->env->windir, name) ||
        s9x_read(e->sys, path, live, live_len) != S9X_OK)
        return 0;
    return *live_len == len && s9x_meq(*live, snapshot, len);
}

static int write_ini(struct s9x_eng *e, const char *name, struct s9x_buf *b, int journal,
                     char **snapshot, unsigned long *len)
{
    char path[S9X_PATH];
    if (b->failed || !s9x_join(path, sizeof(path), e->env->windir, name) ||
        (journal && !s9x_undo_file(e, path)) ||
        !s9x_replace(e, path, b->data, b->len)) {
        s9x_buf_free(b);
        return 0;
    }
    s9x_free(e->sys, *snapshot);
    *len = b->len;
    *snapshot = s9x_buf_take(b);
    e->out.changed = 1;
    return *snapshot != 0;
}

/* Planner edits of SYSTEM.INI. backup_only picks the [RDCHID] rollback
   values, published before any live value changes and cleared only after
   the restores succeed (rdchup.h). */
int s9x_apply_ini_edits(struct s9x_eng *e, int backup_only, int skip_backup)
{
    const struct rdchup_plan *p = e->plan;
    struct s9x_buf b;
    char *live = 0;
    unsigned long live_len = 0;
    unsigned i, n = 0;
    int ok;

    for (i = 0; i < p->edit_count; i++) {
        int backup = s9x_ieq(p->edits[i].section, BACKUP_SECTION);
        if ((backup_only && !backup) || (skip_backup && backup)) continue;
        n++;
    }
    if (!n) return 1;
    /* The edit was planned from this text; a change since is a reason to
       stop rather than to edit something else (record 0033 section 4). */
    ok = ini_unchanged(e, "SYSTEM.INI", e->system_ini, e->system_ini_len, &live, &live_len);
    s9x_free(e->sys, live);
    if (!ok) {
        s9x_name(e, "Changed since it was read: ", "SYSTEM.INI");
        return 0;
    }
    s9x_buf_init(&b, e->sys);
    s9x_buf_add(&b, e->system_ini, e->system_ini_len);
    for (i = 0; ok && i < p->edit_count; i++) {
        const struct rdchup_ini_edit *ed = &p->edits[i];
        int backup = s9x_ieq(ed->section, BACKUP_SECTION);
        if ((backup_only && !backup) || (skip_backup && backup)) continue;
        if (ed->op == RDCHUP_SET)
            ok = s9x_ini_set(&b, ed->section, ed->key, ed->text.data ? ed->text.data : "",
                             ed->text.length);
        else if (ed->op == RDCHUP_DELETE) {
            ok = s9x_ini_delete(&b, ed->section, ed->key);
            /* A section the edits emptied goes too, so a removal leaves
               SYSTEM.INI as it was before the install. */
            if (ok && s9x_ini_empty(b.data, ed->section)) ok = s9x_ini_drop_section(&b, ed->section);
        }
        else
            ok = s9x_ini_replace_line(&b, ed->section, ed->key, ed->text.data, ed->text.length);
    }
    if (!ok) {
        s9x_buf_free(&b);
        return 0;
    }
    /* The plan's text views borrow from the old SYSTEM.INI; it is kept
       until the run ends by writing the new text to a separate buffer. */
    {
        char path[S9X_PATH];
        if (!s9x_join(path, sizeof(path), e->env->windir, "SYSTEM.INI") ||
            (!backup_only && !s9x_undo_file(e, path)) ||
            !s9x_replace(e, path, b.data, b.len)) {
            s9x_buf_free(&b);
            return 0;
        }
    }
    e->out.changed = 1;
    /* Later edits compare against what this run wrote. */
    {
        char *old = e->system_ini;
        e->system_ini_len = b.len;
        e->system_ini = s9x_buf_take(&b);
        if (!e->system_ini) {
            e->system_ini = old;
            return 0;
        }
        /* Keep the old text alive: the plan's views point into it. */
        if (e->plan_text_keep_count < 4) e->plan_text_keep[e->plan_text_keep_count++] = old;
        else s9x_free(e->sys, old);
    }
    return 1;
}

int s9x_apply_win_ini(struct s9x_eng *e)
{
    const struct rdchup_plan *p = e->plan;
    struct s9x_buf b;
    char *live = 0;
    unsigned long live_len = 0;
    int ok = 1;

    if (!p->set_win_load && !p->delete_win_load && !p->set_win_run) return 1;
    if (!e->win_ini ||
        !ini_unchanged(e, "WIN.INI", e->win_ini, e->win_ini_len, &live, &live_len)) {
        s9x_free(e->sys, live);
        s9x_name(e, "Changed since it was read: ", "WIN.INI");
        return 0;
    }
    s9x_free(e->sys, live);
    s9x_buf_init(&b, e->sys);
    s9x_buf_add(&b, e->win_ini, e->win_ini_len);
    if (p->set_win_load)
        ok = s9x_ini_set(&b, "windows", "load", p->win_load.data, p->win_load.length);
    if (ok && p->delete_win_load) ok = s9x_ini_delete(&b, "windows", "load");
    if (ok && p->set_win_run)
        ok = s9x_ini_set(&b, "windows", "run", p->win_run.data, p->win_run.length);
    if (!ok) {
        s9x_buf_free(&b);
        return 0;
    }
    {
        char *old = e->win_ini;
        ok = write_ini(e, "WIN.INI", &b, 1, &e->win_ini, &e->win_ini_len);
        (void)old;
    }
    return ok;
}

/* ---- the planner's backups ---- */

static int esc_append(struct s9x_buf *b, const char *s, unsigned long n)
{
    unsigned long i;
    for (i = 0; i < n; i++) {
        if (s[i] == '\\' || s[i] == '"') s9x_buf_add(b, "\\", 1);
        s9x_buf_add(b, s + i, 1);
    }
    return !b->failed;
}

/* The document with "Driver"="<class key>" just after the instance's Enum
   heading (rdchup.h, driver_to_save). */
static int with_driver(struct s9x_buf *out, const char *doc, unsigned long n,
                       const char *instance, struct rdchup_text driver)
{
    unsigned long off = 0;
    char key[S9X_PATH], want[S9X_PATH];

    if (!s9x_join(want, sizeof(want), S9X_ENUM, instance)) return 0;
    while (off < n) {
        unsigned long s = off;
        struct s9x_span line;
        while (off < n && doc[off] != '\n') off++;
        if (off < n) off++;
        line = s9x_trim(doc + s, off - s);
        while (line.n && (line.p[line.n - 1] == '\r' || line.p[line.n - 1] == '\n')) line.n--;
        if (driver.data && line.n && line.p[0] == '[' && s9x_reg_heading(line, key, sizeof(key)) &&
            s9x_ieq(key, want)) {
            s9x_buf_add(out, doc, off);
            if (off == n || doc[off - 1] != '\n') s9x_buf_add(out, "\r\n", 2);
            s9x_buf_str(out, "\"Driver\"=\"");
            esc_append(out, driver.data, driver.length);
            s9x_buf_str(out, "\"\r\n");
            s9x_buf_add(out, doc + off, n - off);
            return !out->failed;
        }
    }
    return 0;
}

/* A legacy RDCHPS.* file keeps its REGEDIT4 form, which the earlier
   installers and the planner read: no trailer, and no .NEW or .OLD
   generation (record 0033 section 6.2). The new text goes to the side
   copy (s9x_rdchps_side) and is read back; only then does the file go
   and the copy take its name. A stop leaves the old file whole (a side
   copy beside it is ignored and written again), or the side copy whole
   with no file of the name, which s9x_load_backups reads in its place. */
static int legacy_write(struct s9x_eng *e, const char *path, const char *data, unsigned long len)
{
    char side[S9X_PATH], *back = 0;
    unsigned long n = 0, sz;
    int rc, same;

    if (!s9x_rdchps_side(path, side, sizeof(side))) return 0;
    /* A stop after the delete: the copy is the text the plan was read
       from, and takes the name before it is written again. */
    rc = e->sys->file_size(e->sys->ctx, path, &sz);
    if (rc == S9X_OK && !sz && e->sys->file_size(e->sys->ctx, side, &sz) == S9X_OK)
        rc = e->sys->file_delete(e->sys->ctx, path) == S9X_OK ? S9X_ABSENT : S9X_FAIL;
    if (rc == S9X_ABSENT && e->sys->file_size(e->sys->ctx, side, &sz) == S9X_OK &&
        e->sys->file_rename(e->sys->ctx, side, path) != S9X_OK)
        return 0;
    if (e->sys->file_write(e->sys->ctx, side, data, len) != S9X_OK) {
        e->sys->file_delete(e->sys->ctx, side);
        return 0;
    }
    rc = s9x_read(e->sys, side, &back, &n);
    same = rc == S9X_OK && n == len && s9x_meq(back, data, len);
    s9x_free(e->sys, back);
    if (!same) {
        e->sys->file_delete(e->sys->ctx, side);
        return 0;
    }
    rc = e->sys->file_delete(e->sys->ctx, path);
    if (rc != S9X_OK && rc != S9X_ABSENT) {
        e->sys->file_delete(e->sys->ctx, side);
        return 0;
    }
    return e->sys->file_rename(e->sys->ctx, side, path) == S9X_OK;
}

/* A legacy file goes with its side copy, the copy first: a stop between
   leaves the file, never a copy alone that would read as the file. */
int s9x_delete_rdchps(struct s9x_eng *e, const char *path)
{
    char side[S9X_PATH];
    return s9x_rdchps_side(path, side, sizeof(side)) && s9x_undo_file(e, side) &&
           s9x_delete_or_defer(e, side) && s9x_undo_file(e, path) && s9x_delete_or_defer(e, path);
}

int s9x_publish_ps2(struct s9x_eng *e)
{
    const struct rdchup_plan *p = e->plan;
    struct s9x_buf set, doc;
    char path[S9X_PATH];
    unsigned i, added = 0;

    /* A stale PRE goes before this run binds a device: once one uses
       RDCHID.VXD again it would read as that device's original (the
       platform's installer deletes it the same way, winsetup.c). */
    if (e->rdchps_stale_pre) {
        if (!s9x_join(path, sizeof(path), e->rdchps_dir, "RDCHPS.PRE") || !s9x_delete_rdchps(e, path))
            return 0;
        e->out.changed = 1;
    }
    s9x_buf_init(&set, e->sys);
    s9x_buf_line(&set, "RDCHPS-SET 1");
    for (i = 0; i < e->pair_count; i++) {
        s9x_buf_str(&set, "PAIR ");
        s9x_buf_str(&set, e->pairs[i].instance);
        s9x_buf_add(&set, " ", 1);
        s9x_buf_dec(&set, e->pairs[i].contents.length);
        s9x_buf_add(&set, "\r\n", 2);
        s9x_buf_add(&set, e->pairs[i].contents.data, e->pairs[i].contents.length);
        s9x_buf_add(&set, "\r\n", 2);
    }
    for (i = 0; i < p->ps2_count; i++) {
        const struct rdchup_ps2_restore *r = &p->ps2[i];
        if (!r->save_pair) continue;
        s9x_buf_init(&doc, e->sys);
        if (r->driver_to_save.data) {
            if (!with_driver(&doc, r->export_text.data, r->export_text.length, r->instance,
                             r->driver_to_save))
                doc.failed = 1;
        } else {
            s9x_buf_add(&doc, r->export_text.data, r->export_text.length);
        }
        s9x_buf_str(&set, "PAIR ");
        s9x_buf_str(&set, r->instance);
        s9x_buf_add(&set, " ", 1);
        s9x_buf_dec(&set, doc.len);
        s9x_buf_add(&set, "\r\n", 2);
        s9x_buf_add(&set, doc.data ? doc.data : "", doc.len);
        s9x_buf_add(&set, "\r\n", 2);
        if (doc.failed) set.failed = 1;
        s9x_buf_free(&doc);
        added++;
    }
    s9x_buf_line(&set, "END");
    if (added) {
        if (set.failed || !s9x_join(path, sizeof(path), e->instdir, S9X_RDCHPS_SET) ||
            s9x_write_safe(e->sys, path, set.data, set.len) != S9X_OK) {
            s9x_buf_free(&set);
            return 0;
        }
        e->out.changed = 1;
    }
    s9x_buf_free(&set);

    /* A legacy RDCHPS file that lacked Driver gets it before the rebind. */
    if (p->ps2_backup_name) {
        unsigned slot;
        static const char *const names[RDCHUP_BACKUPS] = { "RDCHPS.REG", "RDCHPS.BAK", "RDCHPS.PRE" };
        for (slot = 0; slot < RDCHUP_BACKUPS && !s9x_ieq(names[slot], p->ps2_backup_name); slot++) {}
        if (slot == RDCHUP_BACKUPS || !e->rdchps[slot]) return 0;
        s9x_buf_init(&doc, e->sys);
        s9x_buf_add(&doc, e->rdchps[slot], e->rdchps_len[slot]);
        for (i = 0; i < p->ps2_count; i++) {
            const struct rdchup_ps2_restore *r = &p->ps2[i];
            struct s9x_buf next;
            if (r->save_pair || !r->driver_to_save.data) continue;
            s9x_buf_init(&next, e->sys);
            if (!with_driver(&next, doc.data, doc.len, r->instance, r->driver_to_save)) {
                s9x_buf_free(&next);
                s9x_buf_free(&doc);
                return 0;
            }
            s9x_buf_free(&doc);
            doc = next;
        }
        /* Updated where it was read: a legacy file stays in its folder. */
        if (doc.failed || !s9x_join(path, sizeof(path), e->rdchps_dir, p->ps2_backup_name) ||
            !legacy_write(e, path, doc.data, doc.len)) {
            s9x_buf_free(&doc);
            return 0;
        }
        s9x_buf_free(&doc);
        e->out.changed = 1;
    }
    return 1;
}

static const char *live_section(struct s9x_eng *e, const char *instance)
{
    unsigned i;
    for (i = 0; i < e->devs.count; i++)
        if (s9x_ieq(e->devs.v[i].path, instance)) return e->devs.v[i].infsection;
    return 0;
}

/* How Windows lists a controller that has no driver: the device installer
   leaves a node without a Class out of the devices it is asked for (read on
   98 SE), and then neither Setup nor Device Manager has it any more. The
   other one is its name there. */
static const struct {
    const char *value, *plain;
} smbus_look[] = { { "DeviceDesc", "PCI System Management Bus" }, { "Class", "Unknown" } };
#define SMBUS_LOOKS (sizeof(smbus_look) / sizeof(smbus_look[0]))

/* The value RDCHSMB.INI holds for the controller. */
static int saved_look(struct s9x_eng *e, const char *instance, const char *value, char *out, unsigned size)
{
    struct s9x_span name, body, k, v;
    unsigned long off = 0;
    while (e->smbus_text && s9x_ini_section(e->smbus_text, &off, &name, &body)) {
        struct s9x_span found = { 0, 0 };
        unsigned long at = 0;
        int mine = 0;
        while (s9x_ini_entry(body, &at, &k, &v)) {
            if (s9x_span_is(k, "Instance")) mine = s9x_span_is(v, instance);
            else if (s9x_span_is(k, value)) found = v;
        }
        if (mine && found.n && found.n < size) {
            s9x_mcopy(out, found.p, found.n);
            out[found.n] = 0;
            return 1;
        }
    }
    return 0;
}

int s9x_smbus_is_look(const char *value)
{
    unsigned i;
    for (i = 0; i < SMBUS_LOOKS; i++)
        if (s9x_ieq(value, smbus_look[i].value)) return 1;
    return 0;
}

/* A controller without a driver gets its name and class, where it has none
   or in place of Setup's (over): those saved before Setup's first binding,
   else as Windows writes them. */
int s9x_smbus_describe(struct s9x_eng *e, const char *instance, int over)
{
    char key[S9X_PATH], v[S9X_PATH];
    unsigned i;
    if (!s9x_join(key, sizeof(key), S9X_ENUM, instance)) return 0;
    for (i = 0; i < SMBUS_LOOKS; i++) {
        int rc = over ? S9X_ABSENT : s9x_reg_string(e->sys, key, smbus_look[i].value, v, sizeof(v));
        /* One that is not read whole is there. */
        if (rc != S9X_ABSENT && (rc != S9X_OK || v[0])) continue;
        /* The removal has the node in its journal already. */
        if (!over && !s9x_undo_tree(e, key)) return 0;
        if (s9x_reg_set_string(e->sys, key, smbus_look[i].value,
                               saved_look(e, instance, smbus_look[i].value, v, sizeof(v))
                                   ? v : smbus_look[i].plain) != S9X_OK)
            return 0;
    }
    return 1;
}

/* One line of the set. A name that is not gets the plain one back. */
static int one_line(const char *v)
{
    while (*v && (unsigned char)*v >= ' ') v++;
    return !*v;
}

/* RDCHSMB.INI: the earlier originals as they are, then this run's. */
int s9x_publish_smbus(struct s9x_eng *e)
{
    const struct rdchup_plan *p = e->plan;
    struct s9x_buf b;
    char path[S9X_PATH], key[S9X_PATH], v[S9X_PATH];
    unsigned i, j, n = 0;

    if (!p->smbus_count) return 1;
    s9x_buf_init(&b, e->sys);
    for (i = 0; i < e->smbus_count + p->smbus_count; i++) {
        const struct rdchup_smbus_binding *s = i < e->smbus_count ? &e->smbus[i]
                                                                    : &p->smbus[i - e->smbus_count];
        const char *sec = i < e->smbus_count ? e->smbus_sections[i] : live_section(e, s->instance);
        s9x_buf_str(&b, "[SMBus");
        s9x_buf_dec(&b, ++n);
        s9x_buf_line(&b, "]");
        s9x_buf_str(&b, "Instance=");
        s9x_buf_line(&b, s->instance);
        s9x_buf_str(&b, "State=");
        s9x_buf_line(&b, s->state == RDCHUP_SMBUS_BOUND ? "bound" :
                         s->state == RDCHUP_SMBUS_UNBOUND ? "unbound" : "unknown");
        if (s->inf) {
            s9x_buf_str(&b, "Inf=");
            s9x_buf_line(&b, s->inf);
        }
        if (s->driver) {
            s9x_buf_str(&b, "Driver=");
            s9x_buf_line(&b, s->driver);
        }
        if (sec && s->state == RDCHUP_SMBUS_BOUND) {
            s9x_buf_str(&b, "Section=");
            s9x_buf_line(&b, sec);
        }
        for (j = 0; s->state == RDCHUP_SMBUS_UNBOUND && j < SMBUS_LOOKS; j++) {
            const char *value = smbus_look[j].value;
            if (i < e->smbus_count) {
                if (!saved_look(e, s->instance, value, v, sizeof(v))) continue;
            } else {
                int rc = s9x_join(key, sizeof(key), S9X_ENUM, s->instance)
                             ? s9x_reg_string(e->sys, key, value, v, sizeof(v)) : S9X_FAIL;
                /* Too long to be read is as good as none. */
                if (rc != S9X_OK || !v[0] || !one_line(v)) continue;
            }
            s9x_buf_str(&b, value);
            s9x_buf_str(&b, "=");
            s9x_buf_line(&b, v);
        }
        s9x_buf_add(&b, "\r\n", 2);
    }
    if (b.failed || !s9x_join(path, sizeof(path), e->instdir, S9X_SMBUS_SET) ||
        s9x_write_safe(e->sys, path, b.data, b.len) != S9X_OK) {
        s9x_buf_free(&b);
        return 0;
    }
    s9x_buf_free(&b);
    e->out.changed = 1;
    return 1;
}

/* ---- device installs ---- */

static int expected(struct s9x_eng *e, const char *inf_path, const char *name, char *out,
                    unsigned size)
{
    char *inf;
    unsigned long len;
    int rc;
    out[0] = 0;
    if (s9x_read(e->sys, inf_path, &inf, &len) != S9X_OK) return 0;
    rc = s9x_inf_hkr(e->sys, inf, name, out, size);
    s9x_free(e->sys, inf);
    return rc == S9X_OK;
}

/* DevLoader (and NTMPDriver for the WDM rows) as the INF writes them, and
   the driver key present (record 0033 section 7). */
static int binding_is(struct s9x_eng *e, const struct s9x_dev *d, const char *inf_path)
{
    char want[S9X_PATH];
    if (!d->driver || !d->devloader) return 0;
    if (expected(e, inf_path, "DevLoader", want, sizeof(want)) && !s9x_ieq(want, d->devloader))
        return 0;
    if (expected(e, inf_path, "NTMPDriver", want, sizeof(want)) &&
        !s9x_str_eq_null(want, d->ntmpdriver))
        return 0;
    return 1;
}

static int set_prior(struct s9x_eng *e, struct s9x_obj *o, const struct s9x_dev *d)
{
    const char *v[S9X_PRIOR_VALUES];
    unsigned i;
    v[0] = d->driver;
    v[1] = d->devloader;
    v[2] = d->infpath;
    v[3] = d->infsection;
    v[4] = d->ntmpdriver;
    o->prior_none = !d->driver && !d->devloader;
    for (i = 0; i < S9X_PRIOR_VALUES; i++)
        if (!s9x_set(e->sys, &o->prior[i], v[i])) return 0;
    return 1;
}

/* ---- the journal of one helper job ---- */

static void undo_entry_free(struct s9x_eng *e, struct s9x_undo *u)
{
    if (!u) return;
    s9x_tree_free(e->sys, &u->tree);
    s9x_free(e->sys, u->path);
    s9x_free(e->sys, u->data);
    s9x_free(e->sys, u);
}

void s9x_guard_free(struct s9x_eng *e, struct s9x_jobguard *g)
{
    unsigned i;
    /* Committed entries belong to the run's journal now. */
    if (!g->cls_used || !g->committed) undo_entry_free(e, g->cls);
    for (i = 0; i < S9X_GUARD_FILES; i++)
        if (!g->committed || i >= g->files) undo_entry_free(e, g->file[i]);
    s9x_idlist_free(e->sys, &g->before);
    s9x_idlist_free(e->sys, &g->classes);
    s9x_free(e->sys, g->prior);
    g->cls = 0;
    for (i = 0; i < S9X_GUARD_FILES; i++) g->file[i] = 0;
    g->prior = 0;
    g->files = 0;
    g->cls_used = 0;
    g->committed = 0;
}

/* Every class key there is, as Driver names them (Mouse\0000): a node
   that names one of these after a job was given it, not a new one. */
static int list_classes(struct s9x_eng *e, struct s9x_idlist *l)
{
    char cls[S9X_MAX_NAME], num[S9X_MAX_NAME], key[S9X_PATH], name[S9X_PATH];
    unsigned long i, j;
    int rc = S9X_OK;

    for (i = 0; i < 1024UL; i++) {
        rc = e->sys->reg_subkey(e->sys->ctx, S9X_HKLM, S9X_CLASS, i, cls, sizeof(cls));
        if (rc != S9X_OK) break;
        if (!s9x_join(key, sizeof(key), S9X_CLASS, cls)) return 0;
        for (j = 0; j < 10000UL; j++) {
            rc = e->sys->reg_subkey(e->sys->ctx, S9X_HKLM, key, j, num, sizeof(num));
            if (rc != S9X_OK) break;
            if (!s9x_join(name, sizeof(name), cls, num) ||
                !s9x_idlist_add(e->sys, l, name, s9x_len(name)))
                return 0;
        }
        if (rc != S9X_ABSENT) return 0;
    }
    return rc == S9X_ABSENT;
}

static int in_list(const struct s9x_idlist *l, const char *name)
{
    unsigned i;
    for (i = 0; i < l->count; i++)
        if (s9x_ieq(l->id[i], name)) return 1;
    return 0;
}

/* Everything the settle step fills is allocated here, before the job:
   the class key entry, one entry per file the job may write in
   the folder of Setup's INFs, the listing of that folder the new files are told from and
   the hash of inf, the job's, which tells the job's copy from a file
   Windows or another program put there while it ran. */
int s9x_guard_begin(struct s9x_eng *e, struct s9x_jobguard *g, const char *prior_driver,
                    const char *inf)
{
    char name[S9X_MAX_NAME];
    unsigned long i;
    unsigned j;

    g->cls = 0;
    if (!inf || s9x_hash_file(e->sys, inf, g->inf_hex) != S9X_OK) g->inf_hex[0] = 0;
    if (!inf || !s9x_copy(g->inf_name, sizeof(g->inf_name), s9x_base(inf))) g->inf_name[0] = 0;
    for (j = 0; j < S9X_GUARD_FILES; j++) g->file[j] = 0;
    g->files = 0;
    g->before.id = 0;
    g->before.count = 0;
    g->classes.id = 0;
    g->classes.count = 0;
    g->prior = 0;
    g->cls_used = g->overflow = g->listed = g->committed = 0;
    if (prior_driver && !(g->prior = s9x_dup(e->sys, prior_driver))) goto fail;
    g->cls = s9x_alloc(e->sys, sizeof(*g->cls));
    if (!g->cls || !(g->cls->tree.key = s9x_alloc(e->sys, S9X_PATH))) goto fail;
    if (!(g->cls->path = s9x_alloc(e->sys, S9X_PATH))) goto fail;
    g->cls->kind = S9X_U_TREE;
    g->cls->tree.present = 0; /* undone by deleting the key */
    for (j = 0; j < S9X_GUARD_FILES; j++) {
        g->file[j] = s9x_alloc(e->sys, sizeof(*g->file[j]));
        if (!g->file[j] || !(g->file[j]->path = s9x_alloc(e->sys, S9X_PATH))) goto fail;
        g->file[j]->kind = S9X_U_FILE; /* no data: undone by deleting the file */
    }
    if (!list_classes(e, &g->classes)) goto fail;
    if (!e->sys->dir_entry) return 1;
    for (i = 0; i < 4096UL; i++) {
        int rc = e->sys->dir_entry(e->sys->ctx, e->infput, i, name, sizeof(name));
        if (rc == S9X_ABSENT) break;
        if (rc != S9X_OK || !s9x_idlist_add(e->sys, &g->before, name, s9x_len(name))) goto fail;
    }
    if (i == 4096UL) goto fail;
    g->listed = 1;
    return 1;
fail:
    s9x_guard_free(e, g);
    return 0;
}

/* 1 when path, new in that folder, is the job's: a copy of its INF, or the
   PNF of one already told (path without its extension); hex is then the
   one reading of its bytes, which is also the hash recorded. */
static int guard_own(struct s9x_eng *e, struct s9x_jobguard *g, const char *path, int pnf, char *hex)
{
    unsigned long n = s9x_len(path);
    unsigned i;
    if (n < 4) return 0;
    if (!pnf)
        return g->inf_hex[0] && s9x_ieq(path + n - 4, ".INF") &&
               s9x_hash_file(e->sys, path, hex) == S9X_OK && s9x_ieq(hex, g->inf_hex);
    if (!s9x_ieq(path + n - 4, ".PNF")) return 0;
    for (i = 0; i < g->files; i++)
        if (s9x_len(g->file[i]->path) == n && s9x_ieqn(g->file[i]->path, path, n - 4)) {
            /* The job's by its name: unreadable, it is not told from others. */
            if (s9x_hash_file(e->sys, path, hex) == S9X_OK) return 1;
            g->overflow = 1;
            return 0;
        }
    return 0;
}

/* 1 when the class key new after the job names the job's INF: its name
   there, some editions with the maker's name before it, or Windows'
   numbered copy of it (OEMn.INF, the first Windows 95), and the bytes of
   the file it names. A key that names no INF (a job that failed early)
   or another one cannot be told from another program's and stays. */
static int class_of_job(struct s9x_eng *e, struct s9x_jobguard *g)
{
    char v[S9X_PATH], file[S9X_PATH];
    unsigned long n, m = s9x_len(g->inf_name);
    if (!m || !g->inf_hex[0] ||
        s9x_reg_string(e->sys, g->cls->tree.key, "InfPath", v, sizeof(v)) != S9X_OK)
        return 0;
    n = s9x_len(s9x_base(v));
    return ((n >= m && s9x_ieqn(s9x_base(v) + n - m, g->inf_name, m)) || s9x_ieqn(s9x_base(v), "OEM", 3)) &&
           s9x_find_inf(e, v, file, sizeof(file)) > 0 && s9x_file_matches(e, file, g->inf_hex) &&
           s9x_class_identity(e, g->cls->tree.key, g->cls->hex);
}

/* After the job, on every completion path, with no allocation: a class
   key the node did not name before, and in the folder of Setup's INFs the copies of the
   job's INF that were not there before, then their PNFs. Any other new
   file is somebody else's and is left alone. */
void s9x_guard_settle(struct s9x_eng *e, struct s9x_jobguard *g, const char *enum_path)
{
    char key[S9X_PATH], drv[S9X_PATH], name[S9X_MAX_NAME], path[S9X_PATH], hex[65];
    unsigned long i;
    int rc, pnf;

    if (s9x_join(key, sizeof(key), S9X_ENUM, enum_path)) {
        rc = s9x_reg_string(e->sys, key, "Driver", drv, sizeof(drv));
        if (rc == S9X_OK && *drv && !s9x_str_eq_null(drv, g->prior) && !in_list(&g->classes, drv) &&
            s9x_join(g->cls->tree.key, S9X_PATH, S9X_CLASS, drv)) {
            if (class_of_job(e, g) && s9x_copy(g->cls->path, S9X_PATH, enum_path))
                g->cls_used = 1;
            else
                s9x_log(e->sys, "Not claimed (not written from the job's INF): ", g->cls->tree.key, 0);
        } else if (rc != S9X_OK && rc != S9X_ABSENT)
            g->overflow = 1;
    } else {
        g->overflow = 1;
    }
    if (!g->listed) return;
    for (pnf = 0; pnf < 2; pnf++) {
        for (i = 0; i < 4096UL; i++) {
            rc = e->sys->dir_entry(e->sys->ctx, e->infput, i, name, sizeof(name));
            if (rc == S9X_ABSENT) break;
            if (rc != S9X_OK) {
                g->overflow = 1;
                return;
            }
            if (in_list(&g->before, name) || !s9x_join(path, sizeof(path), e->infput, name) ||
                !guard_own(e, g, path, pnf, hex))
                continue;
            if (g->files == S9X_GUARD_FILES || !s9x_copy(g->file[g->files]->path, S9X_PATH, path) ||
                !s9x_copy(g->file[g->files]->hex, 65, hex)) {
                g->overflow = 1;
                continue;
            }
            g->files++;
        }
        if (i == 4096UL) g->overflow = 1;
    }
}

/* The job's entries join the run's journal: a later failure undoes them. */
void s9x_guard_commit(struct s9x_eng *e, struct s9x_jobguard *g)
{
    unsigned i;
    if (g->cls_used) {
        g->cls->next = e->undo;
        e->undo = g->cls;
    }
    for (i = 0; i < g->files; i++) {
        g->file[i]->next = e->undo;
        e->undo = g->file[i];
    }
    g->committed = 1;
    /* What the journal does not know stays: the run's undo keeps the debt. */
    if (g->overflow) e->undo_stuck = 1;
}

/* Nothing of the job stays: its new class key and files go now. */
int s9x_guard_rollback(struct s9x_eng *e, struct s9x_jobguard *g)
{
    unsigned i;
    int ok = 1, rc;
    if (g->cls_used) {
        rc = s9x_undo_class(e, g->cls);
        if (rc != S9X_OK && rc != S9X_ABSENT) ok = 0;
    }
    for (i = 0; i < g->files; i++)
        if (s9x_file_matches(e, g->file[i]->path, g->file[i]->hex) &&
            !s9x_delete_or_defer(e, g->file[i]->path))
            ok = 0;
    ok = ok && !g->overflow;
    /* What stays may need the restart: the run's undo keeps the debt. */
    if (!ok) e->undo_stuck = 1;
    return ok;
}

/* The INF and PNF files this job wrote are Setup's, each with the hash
   it had when the job ended (one replaced since is somebody else's), so removal verifies each one before it deletes it (record 0033
   section 8). Call after s9x_guard_commit; the paths are kept here. */
int s9x_guard_claim(struct s9x_eng *e, struct s9x_jobguard *g, const char *component)
{
    unsigned i;
    for (i = 0; g->committed && i < g->files; i++) {
        struct s9x_obj *o;
        if (!s9x_file_matches(e, g->file[i]->path, g->file[i]->hex)) continue;
        o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_INF, g->file[i]->path);
        if (!o || !s9x_set(e->sys, &o->sha, g->file[i]->hex) || !s9x_set(e->sys, &o->component, component))
            return 0;
        o->run = 1;
    }
    return 1;
}

/* The journal entries of this job back to mark, undone now. */
int s9x_undo_to(struct s9x_eng *e, struct s9x_undo *mark)
{
    int ok = 1;
    while (e->undo && e->undo != mark) {
        struct s9x_undo *u = e->undo;
        e->undo = u->next;
        if (u->kind == S9X_U_TREE && s9x_tree_restore(e->sys, &u->tree) != S9X_OK) ok = 0;
        undo_entry_free(e, u);
    }
    /* Its entries are gone: the run's undo cannot tell later. */
    if (!ok) e->undo_stuck = 1;
    return ok;
}

/* The same entries dropped: a job refused before anything changed has
   nothing to undo, and the keys may be another program's by now. */
void s9x_undo_drop(struct s9x_eng *e, struct s9x_undo *mark)
{
    while (e->undo && e->undo != mark) {
        struct s9x_undo *u = e->undo;
        e->undo = u->next;
        undo_entry_free(e, u);
    }
}

static int record_manual(struct s9x_eng *e, struct s9x_obj **po, int fresh, const struct s9x_dev *d,
                         const char *component, const char *enum_path, const char *inf,
                         const char *section, int planner)
{
    struct s9x_obj *o = *po;
    if (fresh && (!(o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_DEVICE, enum_path)) ||
                  !set_prior(e, o, d)))
        return 0;
    *po = o;
    if (!s9x_set(e->sys, &o->inf, inf) || !s9x_set(e->sys, &o->section, section) ||
        !s9x_set(e->sys, &o->component, component) || !s9x_set(e->sys, &o->pending, "manual"))
        return 0;
    o->planner = planner;
    o->run = 1;
    /* The user binds it later, by hand. */
    s9x_owe(e, "a device is left to Have Disk: ", enum_path);
    manual_steps(e, enum_path);
    return 1;
}

/* What the job applied, read back: the handback compares it (section 8). */
static int set_applied(struct s9x_eng *e, struct s9x_obj *o, const struct s9x_dev *after)
{
    return s9x_set(e->sys, &S9X_APPLIED_CLASS(o), after->driver) &&
           s9x_set(e->sys, &S9X_APPLIED_INF(o), after->infpath) &&
           s9x_set(e->sys, &S9X_APPLIED_SECTION(o), after->infsection);
}

/* The row is written ahead of the job (record 0033 section 6.2): a stop
   while the job runs, or before the record is written again, leaves a
   record that names the device, its prior binding and the INF, so a
   rerun finishes the install and the remover hands the device back. */
static int write_ahead(struct s9x_eng *e, struct s9x_obj **po, const struct s9x_dev *d,
                       const char *component, const char *enum_path, const char *inf,
                       const char *section, int planner)
{
    struct s9x_obj *o = *po;
    if (!o && (!(o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_DEVICE, enum_path)) || !set_prior(e, o, d)))
        return 0;
    *po = o;
    if (!s9x_set(e->sys, &o->inf, inf) || !s9x_set(e->sys, &o->section, section) ||
        !s9x_set(e->sys, &o->component, component) || !s9x_set(e->sys, &o->pending, S9X_PENDING_JOB))
        return 0;
    o->planner = planner;
    return s9x_rec_ahead(e);
}

/* Takes back the row of a job that changed nothing ("not present"): a
   fresh row goes, an earlier one gets its pending state back. */
static int unwrite_ahead(struct s9x_eng *e, struct s9x_obj *o, int fresh, char **was_pending)
{
    if (!o) return 1;
    if (fresh) {
        s9x_rec_drop(e->sys, &e->rec, o);
    } else {
        s9x_free(e->sys, o->pending);
        o->pending = *was_pending;
        *was_pending = 0;
    }
    return s9x_rec_ahead(e);
}

static int same_binding(const struct s9x_dev *a, const struct s9x_dev *b)
{
    return s9x_str_eq_null(a->devloader, b->devloader) && s9x_str_eq_null(a->driver, b->driver) &&
           s9x_str_eq_null(a->infpath, b->infpath) && s9x_str_eq_null(a->infsection, b->infsection) &&
           s9x_str_eq_null(a->ntmpdriver, b->ntmpdriver);
}

/* The whole live binding is still b, the one the plan was made from or a
   job is journalled over (rdchup.h: replan if it changes before apply).
   The class key's values are compared too: another driver can be put
   into the same one. */
int s9x_binding_still(struct s9x_eng *e, const char *path, const struct s9x_dev *b)
{
    struct s9x_dev d;
    int ok;
    if (!b || s9x_dev_reread(e->sys, path, &d) != S9X_OK) return 0;
    ok = same_binding(b, &d);
    s9x_dev_free(e->sys, &d);
    if (!ok) s9x_name(e, "Changed since it was read: ", path);
    return ok;
}

static const struct s9x_dev *snapshot_dev(struct s9x_eng *e, const char *path)
{
    unsigned i;
    for (i = 0; i < e->devs.count; i++)
        if (s9x_ieq(e->devs.v[i].path, path)) return &e->devs.v[i];
    return 0;
}

/* A device known by its collections alone: the INF does not name its id. The
   check after a restart asks too, without the components. */
static const char *own_sys_of(const char *component)
{
    return s9x_ieq(component, "touchpads") ? S9X_TPAD_SYS : s9x_ieq(component, "usb") ? S9X_TOUCH_SYS : 0;
}

static int hid_parts(struct s9x_eng *e, const char *path, const char *own_sys)
{
    if (!own_sys || s9x_hid_parts(e, path, own_sys)) return 1;
    s9x_name(e, "Could not write the device's mouse: ", path);
    return 0;
}

static int hid_parts_new(struct s9x_eng *e, const char *path, const char *own_sys)
{
    if (!hid_parts(e, path, own_sys)) return 0;
    if (!own_sys || s9x_hid_unmouse(e, path, own_sys)) return 1;
    s9x_name(e, "Could not write the device's mouse: ", path);
    return 0;
}

int s9x_own_parts(struct s9x_eng *e, const char *component, const char *path)
{
    return hid_parts(e, path, own_sys_of(component));
}

static unsigned pick_flag(const struct s9x_eng *e, const char *component, const struct s9x_dev *d)
{
    const struct s9x_comp *usb = &e->comp[S9X_C_USB];
    /* an untried pad is named by its INF and installs as any device */
    if (s9x_ieq(component, e->comp[S9X_C_TPADS].id))
        return s9x_comp_untried(&e->comp[S9X_C_TPADS], d) ? 0U : S9X_JOB_PICK;
    return s9x_ieq(component, usb->id) && !s9x_dev_matches(d, &usb->models) && !s9x_comp_untried(usb, d)
               ? S9X_JOB_SCREEN : 0U;
}

/* A USB touch screen or touch pad shows new collections with our driver, and
   Windows' MSGSRV32 installs them as they appear. If that happens while the
   helper is still installing the device, SETUPX.DLL calls DEVMGR32.DLL in
   MSGSRV32, although only the helper has it loaded, and MSGSRV32 ends with a
   page fault (read on 98 SE). So the driver takes over at the restart. On
   Windows 95 the collections have no nodes.

   A PS/2 or SMBus device of the pointing part takes over at the restart on
   every family: bound without this, the PS/2 pad was dead during Setup in
   the emulator readings (that it came back at the restart was read on 98 SE
   only). That the devnode is stopped and re-added then, and that a new SMBus
   binding would load RDCHID.VXD under Setup, is read from the code and was
   not traced (record 0033 section 6.1). */
static unsigned restart_flag(const char *component)
{
    if (s9x_ieq(component, "pointing")) return S9X_JOB_RESTART;
#ifdef S9X_FAMILY_95
    return 0;
#else
    return own_sys_of(component) ? S9X_JOB_RESTART : 0U;
#endif
}

/* On 98 and Me the job binds without copying (S9X_JOB_NOCOPY), so the
   INF's copy of Windows' own HID drivers does not run. A USB touch screen
   or game pad driver loads only with them; while one is missing the device
   is left to Windows' wizard, which runs the whole INF. */
static int hid_missing(struct s9x_eng *e, const char *component)
{
#ifdef S9X_FAMILY_95
    (void)e;
    (void)component;
    return 0;
#else
    static const char *const files[] = { "HIDCLASS.SYS", "HIDPARSE.SYS" };
    char path[S9X_PATH];
    unsigned long size;
    unsigned i;
    if (!s9x_ieq(component, "usb") && !s9x_ieq(component, "pads")) return 0;
    for (i = 0; i < 2; i++)
        if (!s9x_join(path, sizeof(path), e->drvdir, files[i]) ||
            e->sys->file_size(e->sys->ctx, path, &size) != S9X_OK || !size)
            return 1;
    return 0;
#endif
}

int s9x_device_install(struct s9x_eng *e, const char *component, const char *enum_path,
                       const char *inf, const char *section, int planner, int allocate_class)
{
    struct s9x_dev d, after;
    struct s9x_jobguard g;
    struct s9x_undo *mark, *first = e->undo;
    struct s9x_obj *o;
    struct s9x_jobres r;
    char key[S9X_PATH], cls[S9X_PATH], *was_pending = 0;
    int fresh, rc, restart = 0, ok = 0, installed, owed;

    if (s9x_dev_reread(e->sys, enum_path, &d) != S9X_OK) return 0;
    {
        /* What is saved as the prior binding is the one the plan read. */
        const struct s9x_dev *s = snapshot_dev(e, enum_path);
        if (s && !same_binding(s, &d)) {
            s9x_name(e, "Changed since it was read: ", enum_path);
            s9x_dev_free(e->sys, &d);
            return 0;
        }
        /* Unplugged since the plan: nothing is written, and nothing is left
           for the user to do. */
        if (s && s->kind == RDCHUP_SMBUS && s9x_dev_present(e->sys, enum_path) == 0) {
            s9x_log(e->sys, "Not present, left as it is: ", enum_path, 0);
            s9x_dev_free(e->sys, &d);
            return 1;
        }
        /* Taken back only where the controller is gone: Have Disk needs them
           as well. */
        if (s && s->kind == RDCHUP_SMBUS && !s9x_smbus_describe(e, enum_path, 0)) {
            s9x_name(e, "Could not write: ", enum_path);
            s9x_dev_free(e->sys, &d);
            return 0;
        }
    }
    o = s9x_rec_find(&e->rec, S9X_OBJ_DEVICE, enum_path);
    fresh = !o;
    if (!e->helper_ok || hid_missing(e, component)) {
        /* Have Disk (record 0033 section 9): the record names the device so
           /verify checks the manual install. */
        ok = record_manual(e, &o, fresh, &d, component, enum_path, inf, section, planner);
        s9x_dev_free(e->sys, &d);
        return ok;
    }
    /* Journalled before the job is launched (record 0033 section 6.1,
       last paragraph): the node's keys, and room for what it creates. */
    mark = e->undo;
    if (!s9x_join(key, sizeof(key), S9X_ENUM, enum_path) || !s9x_undo_tree(e, key) ||
        (d.driver && (!s9x_join(cls, sizeof(cls), S9X_CLASS, d.driver) || !s9x_undo_tree(e, cls))) ||
        !s9x_guard_begin(e, &g, d.driver, inf)) {
        s9x_dev_free(e->sys, &d);
        return 0;
    }
    if (o && o->pending && !(was_pending = s9x_dup(e->sys, o->pending))) goto out;
    if (!write_ahead(e, &o, &d, component, enum_path, inf, section, planner)) goto out;
    /* Once more, as the last thing before the job takes the node. */
    if (!s9x_binding_still(e, enum_path, &d)) {
        /* Nor does the undo of the name and class take what is new there. */
        s9x_undo_drop(e, first);
        goto out;
    }
    /* A shared class key: the device installer writes a fresh one once the
       target's Driver is gone (record 0033 section 6.1 step 5). */
    if (allocate_class) {
        rc = e->sys->reg_delete_value(e->sys->ctx, key, "Driver");
        if (rc != S9X_OK && rc != S9X_ABSENT) {
            s9x_undo_to(e, mark);
            goto out;
        }
    }
    /* With the device in the record: a stop from here on is put right by the
       next run or the removal. */
    if (!hid_parts_new(e, enum_path, own_sys_of(component))) {
        s9x_undo_to(e, mark);
        goto out;
    }
    owed = e->owed;
    rc = s9x_helper_job(e, "install", enum_path, inf, section, S9X_JOB_NOCOPY | S9X_JOB_QUIET |
                        pick_flag(e, component, &d) | restart_flag(component), &r);
    if (rc == S9X_PENDING) goto out;
    s9x_guard_settle(e, &g, enum_path);
    installed = rc == S9X_OK && s9x_job_installed(&r, &restart);
    /* One that is there although the device installer does not list it goes
       to Have Disk below, so that the end of the run names it. */
    if (rc == S9X_OK && s9x_ieq(r.verdict, "not-present") && s9x_dev_present(e->sys, enum_path) == 0) {
        s9x_log(e->sys, "Not present, left as it is: ", enum_path, 0);
        ok = s9x_undo_to(e, first);
        ok = s9x_guard_rollback(e, &g) && ok;
        ok = unwrite_ahead(e, o, fresh, &was_pending) && ok;
        if (ok) e->owed = owed;     /* the bind is taken back */
        goto out;
    }
    if (!installed && !(rc == S9X_OK && s9x_ieq(r.verdict, "failed"))) {
        /* A refusal other than "not present", or no helper: nothing of the
           job stays, and the device goes to Have Disk. */
        ok = s9x_undo_to(e, mark);
        ok = s9x_guard_rollback(e, &g) && ok;
        if (ok) e->owed = owed;
        ok = ok &&
             record_manual(e, &o, fresh, &d, component, enum_path, inf, section, planner);
        goto out;
    }
    /* The job ran: whatever it wrote is undone with the run on failure. */
    s9x_guard_commit(e, &g);
    e->out.changed = 1;
    if (g.overflow) {
        s9x_name(e, "Could not tell what the device installer wrote: ", enum_path);
        goto out;
    }
    if (!installed) {
        s9x_name(e, "Device install failed: ", enum_path);
        goto out;
    }
    if (restart) e->out.restart = 1;
    if (s9x_dev_reread(e->sys, enum_path, &after) != S9X_OK) goto out;
    ok = binding_is(e, &after, inf);
    if (!ok) s9x_name(e, "Not bound as the INF writes it: ", enum_path);
    if (ok) ok = s9x_set(e->sys, &o->pending, 0) && set_applied(e, o, &after);
    s9x_dev_free(e->sys, &after);
    if (!ok) goto out;
    o->run = 1;
    /* The row and the files the job wrote, recorded before the next step. */
    ok = s9x_guard_claim(e, &g, component) && s9x_rec_ahead(e);
out:
    s9x_free(e->sys, was_pending);
    s9x_guard_free(e, &g);
    s9x_dev_free(e->sys, &d);
    return ok;
}

/* ---- steps ---- */

static int pkg_path(struct s9x_eng *e, const char *name, char *out, unsigned size)
{
    return s9x_join(out, size, e->pkgdir, name);
}

/* A file Setup did not place that a selected component relies on: its
   bytes now, which the post-install check reads again (record 0033
   section 7). */
static int keep_file(struct s9x_eng *e, const char *dst)
{
    struct s9x_kept *k;
    unsigned i;
    for (i = 0; i < e->kept_count; i++)
        if (s9x_ieq(e->kept[i].path, dst)) return 1;
    if (e->kept_count == S9X_MAX_KEPT) return 0;
    k = &e->kept[e->kept_count];
    if (!s9x_copy(k->path, sizeof(k->path), dst) || s9x_hash_file(e->sys, dst, k->hex) != S9X_OK)
        return 0;
    e->kept_count++;
    return 1;
}

/* kept_foreign set: the caller decides whether the foreign file serves
   (the bus files, record 0019 section 4) and calls keep_file. Without
   it a foreign file is a later change of someone else's that Setup
   keeps (record 0011 section 3.3): the component is unresolved. */
static int place_from(struct s9x_eng *e, const char *component, const char *src, const char *name,
                      const char *dir, int policy, int *kept_foreign)
{
    char dst[S9X_PATH];
    int rc;
    if (!s9x_join(dst, sizeof(dst), dir, name)) return 0;
    rc = s9x_place_file(e, component, src, dst, policy);
    if (rc == S9X_PLACE_FAILED) {
        s9x_name(e, "Could not place: ", dst);
        return 0;
    }
    if (rc == S9X_KEPT_FOREIGN) {
        s9x_name(e, "Kept (not Setup's): ", dst);
        if (kept_foreign) {
            *kept_foreign = 1;
            return 1;
        }
        e->out.pending = e->unresolved = 1;
        return 1;
    }
    if (rc == S9X_KEPT_NEWER) s9x_log(e->sys, "Kept (newer): ", dst, 0);
    if ((rc == S9X_KEPT_NEWER || rc == S9X_KEPT_SAME) && !keep_file(e, dst)) {
        s9x_name(e, "Could not read: ", dst);
        return 0;
    }
    return 1;
}

static int place(struct s9x_eng *e, const char *component, const char *name,
                 const char *dir, int policy, int *kept_foreign)
{
    char src[S9X_PATH];
    return pkg_path(e, name, src, sizeof(src)) &&
           place_from(e, component, src, name, dir, policy, kept_foreign);
}

/* Every file of the folder into RDCHID\PKG with a hash check, and the
   installed SETUP.EXE and RDCHDI.EXE in RDCHID (record 0033 6.1 step 2). */
static int step_pkg(struct s9x_eng *e)
{
    unsigned i;
    unsigned long fl = s9x_len(S9X_FOLDER);
    char src[S9X_PATH], dst[S9X_PATH];

    if (e->sys->make_dir(e->sys->ctx, e->pkgdir) != S9X_OK) return 0;
    for (i = 0; i < e->kit.count; i++) {
        const char *rel = e->kit.v[i].rel;
        int rc;
        if (s9x_len(rel) <= fl + 1 || !s9x_ieqn(rel, S9X_FOLDER, fl) ||
            (rel[fl] != '/' && rel[fl] != '\\'))
            continue;
        if (!s9x_join(src, sizeof(src), e->env->kitdir, rel + fl + 1) ||
            !s9x_join(dst, sizeof(dst), e->pkgdir, rel + fl + 1))
            return 0;
        /* A file the kit lists but lacks only makes its components
           unavailable; the copy skips it. */
        if (!s9x_file_matches(e, src, e->kit.v[i].hex)) continue;
        rc = s9x_place_file(e, "setup", src, dst, S9X_FOREIGN_REPLACE);
        if (rc == S9X_PLACE_FAILED || rc == S9X_KEPT_FOREIGN) {
            s9x_name(e, "Could not copy into the install directory: ", dst);
            return 0;
        }
        if (rc != S9X_PLACED_LATER && !s9x_file_matches(e, dst, e->kit.v[i].hex)) {
            s9x_name(e, "Copy failed its hash check: ", dst);
            return 0;
        }
    }
    if (!place(e, "setup", "SETUP.EXE", e->instdir, S9X_FOREIGN_REPLACE, 0) ||
        !place(e, "setup", "RDCHDI.EXE", e->instdir, S9X_FOREIGN_REPLACE, 0))
        return 0;
    return s9x_copy(e->helper_dir, sizeof(e->helper_dir), e->instdir);
}

int s9x_probe(struct s9x_eng *e)
{
    struct s9x_jobres r;
    e->helper_ok = 0;
    if (s9x_helper_job(e, "probe", 0, 0, 0, 0, &r) == S9X_OK && s9x_ieq(r.verdict, "probed"))
        e->helper_ok = 1;
    else
        s9x_log(e->sys, "The device-install helper did not run; Have Disk steps follow", 0, 0);
    return 1;
}

/* Record 0011 section 6.1 step 11: a VxD-only run copies RDCHID.VXD and
   writes its static registration, the rollback bookkeeping and the
   Add/Remove entry with the installed remover, nothing else; on a retry
   over a full install the earlier bindings, files, integrations and
   records stay as they are. */
static int vxd_only(struct s9x_eng *e)
{
    return e->opt->vxdonly == 1;
}

/* RDCHID.VXD for every kind it serves; RDCMOU.DRV and RDCWHL.EXE when a
   kind needs them (record 0033 section 5.1) with the full plan, the
   planner's copy list or, with mouse_inf, its CopyFiles before either INI
   names them (rdchup.h). */
static int pointing_files(struct s9x_eng *e)
{
    const struct rdchup_plan *p = e->plan;
    unsigned i;

    if (!(e->parts & S9X_P_VXD)) return 1;
    if (!place(e, "pointing", "RDCHID.VXD", e->env->sysdir, S9X_FOREIGN_REPLACE, 0)) return 0;
    if (vxd_only(e)) return 1;
    for (i = 0; p->copy_system_files && p->copy_system_files[i]; i++)
        if (!s9x_ieq(p->copy_system_files[i], "RDCHID.VXD") &&
            ((e->parts & S9X_P_WHEEL) || !s9x_ieq(p->copy_system_files[i], "RDCWHL.EXE")) &&
            !place(e, "pointing", p->copy_system_files[i], e->env->sysdir, S9X_FOREIGN_REPLACE, 0))
            return 0;
    if (p->mouse_inf) {
        char path[S9X_PATH], *inf;
        unsigned long len;
        struct s9x_idlist files;
        int ok = 1;
        files.id = 0;
        files.count = 0;
        if (!pkg_path(e, p->mouse_inf, path, sizeof(path)) ||
            s9x_read(e->sys, path, &inf, &len) != S9X_OK)
            return 0;
        if (s9x_inf_copyfiles(e->sys, inf, &files) != S9X_OK) ok = 0;
        s9x_free(e->sys, inf);
        for (i = 0; ok && i < files.count; i++)
            if (!s9x_ieq(files.id[i], "RDCHID.VXD"))
                ok = place(e, "pointing", files.id[i], e->env->sysdir, S9X_FOREIGN_REPLACE, 0);
        s9x_idlist_free(e->sys, &files);
        if (!ok) return 0;
    }
    return 1;
}

/* The driver, the mouse driver and the wheel helper talk to each other,
   so they change as one set (record 0033 section 6.2). */
static int step_copy(struct s9x_eng *e)
{
    s9x_swap_open(e);
    return pointing_files(e) && s9x_swap_commit(e) && s9x_rec_ahead(e);
}

static int step_static(struct s9x_eng *e)
{
    char inf[S9X_PATH];
    struct s9x_jobres r;
    int restart = 0, rc;

    if (!e->plan->install_vxd) return 1;
    if (!pkg_path(e, "RDCSMBD.INF", inf, sizeof(inf)) || !s9x_undo_tree(e, S9X_VXD_KEY) ||
        !s9x_undo_tree(e, S9X_SETTINGS_KEY))
        return 0;
    rc = s9x_helper_job(e, "section", 0, inf, STATIC_INSTALL, S9X_JOB_NOCOPY, &r);
    if (rc == S9X_PENDING) return 0;
    if (rc == S9X_OK) {
        if (!s9x_job_installed(&r, &restart)) {
            s9x_name(e, "Static install failed: ", r.verdict);
            return 0;
        }
    } else {
        /* Without the helper Setup writes the section's HKLM lines itself:
           the static registration has no device for Have Disk. */
        char *text;
        unsigned long len;
        if (s9x_read(e->sys, inf, &text, &len) != S9X_OK) return 0;
        rc = s9x_inf_addreg(e->sys, text, STATIC_INSTALL);
        s9x_free(e->sys, text);
        if (rc != S9X_OK) return 0;
    }
    {
        char v[S9X_PATH];
        if (s9x_reg_string(e->sys, S9X_VXD_KEY, "StaticVxD", v, sizeof(v)) != S9X_OK ||
            !s9x_ieq(s9x_base(v), "RDCHID.VXD")) {
            s9x_name(e, "Static registration missing: ", S9X_VXD_KEY);
            return 0;
        }
    }
    e->out.changed = 1;
    /* Whether it changed anything: s9x_helper_job. */
    if (restart) e->out.restart = 1;
    return 1;
}

static int step_bind(struct s9x_eng *e)
{
    const struct rdchup_plan *p = e->plan;
    char inf[S9X_PATH];
    unsigned i;

    if (vxd_only(e)) return 1;
    if (p->mouse_inf && pkg_path(e, p->mouse_inf, inf, sizeof(inf))) {
        for (i = 0; i < p->ps2_count; i++)
            if (!s9x_binding_still(e, p->ps2[i].instance, snapshot_dev(e, p->ps2[i].instance)) ||
                !s9x_device_install(e, "pointing", p->ps2[i].instance, inf, 0, 1,
                                    p->ps2[i].allocate_class))
                return 0;
    }
    if (p->smbus_inf && pkg_path(e, p->smbus_inf, inf, sizeof(inf))) {
        for (i = 0; i < p->smbus_target_count; i++)
            if (!s9x_binding_still(e, p->smbus_targets[i].instance,
                               snapshot_dev(e, p->smbus_targets[i].instance)) ||
                !s9x_device_install(e, "pointing", p->smbus_targets[i].instance, inf, 0, 1,
                                    p->smbus_targets[i].allocate_class))
                return 0;
    }
    return 1;
}

/* The node is served by this row already, or by another driver that is
   not one Windows chose by default: nothing to bind. own_sys is the USB
   row's minidriver; NULL for the bus row. */
static int bind_target(struct s9x_eng *e, const struct s9x_comp *c, const struct s9x_dev *d,
                       const char *inf_path, const char *own_sys)
{
    if (!d->present) return 0;
    if (d->devloader && binding_is(e, d, inf_path)) return 0;
    /* The bus controller is never taken from another loader (record 0019
       section 4, "Anything else ... leave it"). */
    if (!own_sys) return !d->devloader;
    /* Another vendor's driver keeps its device (record 0011 sections 8
       and 10); the generic HID binding is the usual prior one. */
    if (s9x_node_owner(e, c, d, own_sys) == S9X_OWNER_OTHER) {
        s9x_name(e, "Left alone (another driver serves it): ", d->path);
        return 0;
    }
    return 1;
}

/* 1 staged, 0 failed, -1 a foreign copy is there (left as it is). The
   PNF Windows writes beside it is claimed by the job that writes it. */
static int stage_from(struct s9x_eng *e, const char *component, const char *src, const char *name,
                      int policy, char *staged, unsigned size)
{
    int kept = 0;
    /* What earlier steps recorded is written before that folder changes. */
    if (!s9x_rec_ahead(e) || e->sys->make_dir(e->sys->ctx, e->infput) != S9X_OK ||
        !place_from(e, component, src, name, e->infput, policy, &kept) ||
        !s9x_join(staged, size, e->infput, name))
        return 0;
    return kept ? -1 : 1;
}

static int stage_inf(struct s9x_eng *e, const char *component, const char *name, int policy,
                     char *staged, unsigned size)
{
    char src[S9X_PATH];
    return pkg_path(e, name, src, sizeof(src)) ? stage_from(e, component, src, name, policy, staged, size) : 0;
}

/* The hardware id a USB node's name begins with, USB\VID_v&PID_p, with &MI_nn
   for one interface of a composite device. */
int s9x_pad_id(const char *path, char *id, unsigned size)
{
    unsigned long n = 4;
    if (!s9x_istarts(path, "USB\\VID_")) return 0;
    for (; path[n] && path[n] != '\\'; n++) {
        char c = s9x_upper(path[n]);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '&')) return 0;
    }
    if (path[n] != '\\' || n >= size) return 0;
    s9x_mcopy(id, path, n);
    id[n] = 0;
    return 1;
}

static int add_pad_id(struct s9x_eng *e, struct s9x_idlist *ids, const char *path,
                      const struct s9x_dev *d, const char *not_this)
{
    char id[S9X_MAX_NAME], *one = id;
    struct s9x_idlist own;
    if (!s9x_pad_id(path, id, sizeof(id)) || (not_this && s9x_ieq(id, not_this)) || in_list(ids, id)) return 1;
    own.id = &one;
    own.count = 1;
    /* Nor a whole composite device, whose interfaces are nodes of their own. */
    if (d && (!s9x_dev_matches(d, &own) || s9x_dev_has_id(d, "USB\\COMPOSITE"))) return 1;
    return s9x_idlist_add(e->sys, ids, id, s9x_len(id));
}

/* The INF of the touch pads as Setup stages it (record 0034 section 4): with
   the exact ids of the pads in the record that are still Setup's and, for an
   install, of those it binds now (c). So Windows gives a pad in another port,
   or a second one of the same model, the driver too. It names no other HID
   device. skip: the node of a pad that goes back to Windows, whose id must not
   bring it here again; "" for every pad. */
int s9x_stage_pads(struct s9x_eng *e, const struct s9x_comp *c, const struct s9x_devs *devs,
                   const char *skip, char *staged, unsigned size)
{
    char src[S9X_PATH], own[S9X_PATH], id[S9X_MAX_NAME], *inf = 0;
    const char *not_this = skip && s9x_pad_id(skip, id, sizeof(id)) ? id : 0;
    const struct s9x_obj *o;
    struct s9x_idlist ids;
    struct s9x_buf b;
    unsigned long len;
    unsigned i;
    int rc = 0;

    ids.id = 0;
    ids.count = 0;
    s9x_buf_init(&b, e->sys);
    for (o = skip && !*skip ? 0 : e->rec.objs; o; o = o->next) {
        const struct s9x_dev *d = 0;
        /* an untried pad's id stays in its own INF */
        if (o->kind != S9X_OBJ_DEVICE || o->gone || !s9x_ieq(o->component, "touchpads") ||
            (o->inf && s9x_ieq(s9x_base(o->inf), S9X_APPLE_INF))) continue;
        for (i = 0; i < devs->count; i++)
            if (s9x_ieq(devs->v[i].path, o->path)) d = &devs->v[i];
        if ((!d || (s9x_row_live(e, o, d) && binding_is(e, d, o->inf))) && !add_pad_id(e, &ids, o->path, d, not_this)) goto out;
    }
    for (i = 0; c && i < devs->count; i++) {
        const struct s9x_dev *d = &devs->v[i];
        if (d->present && s9x_comp_serves(c, d) && !s9x_comp_untried(c, d) && s9x_node_owner(e, c, d, S9X_TPAD_SYS) != S9X_OWNER_OTHER &&
            !add_pad_id(e, &ids, d->path, d, not_this))
            goto out;
    }
    if (!pkg_path(e, S9X_TPAD_INF, src, sizeof(src))) goto out;
    if (ids.count) {
        if (s9x_read(e->sys, src, &inf, &len) != S9X_OK ||
            !s9x_inf_with_ids(inf, S9X_PICK_ID, "RDCUTPAD", &ids, &b) ||
            !s9x_join(own, sizeof(own), e->instdir, S9X_TPAD_TEXT) ||
            !s9x_write_own(e, "touchpads", own, b.data, b.len))
            goto out;
    }
    rc = stage_from(e, "touchpads", ids.count ? own : src, S9X_TPAD_INF, S9X_FOREIGN_REPLACE, staged, size);
out:
    s9x_free(e->sys, inf);
    s9x_buf_free(&b);
    s9x_idlist_free(e->sys, &ids);
    return rc;
}

/* untried: the devices the untried INF serves, not the row's own. */
static int row_devices(struct s9x_eng *e, struct s9x_comp *c, const char *inf_path,
                       const char *own_sys, int untried)
{
    unsigned i;
    /* One that Windows bound by itself has no row yet, and its names may be
       written below. */
    if (own_sys && !s9x_adopt_later(e, c->id, &e->devs)) return 0;
    for (i = 0; i < e->devs.count; i++) {
        const struct s9x_dev *d = &e->devs.v[i];
        int shared = 0, bind;
        if (!s9x_comp_serves(c, d) || s9x_comp_untried(c, d) != untried) continue;
        bind = bind_target(e, c, d, inf_path, own_sys);
        if (!bind) {
            /* Bound already: a stop may have come between the two. */
            const struct s9x_obj *o = own_sys && d->present && binding_is(e, d, inf_path)
                                          ? s9x_rec_find(&e->rec, S9X_OBJ_DEVICE, d->path) : 0;
            if (o && s9x_row_live(e, o, d) &&
                (!s9x_binding_still(e, d->path, d) || !hid_parts_new(e, d->path, own_sys)))
                return 0;
            continue;
        }
        /* A class key another device names too keeps that device's driver. */
        if (d->driver && s9x_class_in_use(e->sys, d->driver, d->path, &shared) != S9X_OK) return 0;
        if (!s9x_binding_still(e, d->path, d) ||
            !s9x_device_install(e, c->id, d->path, inf_path, 0, 0, shared))
            return 0;
    }
    return 1;
}

/* A present controller of the bus INF's models bound as that INF binds
   it, read live: without one the I2C row is not usable yet. */
static int bus_bound(struct s9x_eng *e, struct s9x_comp *c, const char *inf_path)
{
    unsigned i;
    int found = 0;
    for (i = 0; !found && i < e->devs.count; i++) {
        const struct s9x_dev *s = &e->devs.v[i];
        struct s9x_dev d;
        if (!s->present || !s9x_dev_matches(s, &c->models)) continue;
        if (s9x_dev_reread(e->sys, s->path, &d) != S9X_OK) continue;
        found = binding_is(e, &d, inf_path);
        s9x_dev_free(e->sys, &d);
    }
    return found;
}

static int bus_present(const struct s9x_devs *ds, const struct s9x_comp *c)
{
    unsigned i;
    for (i = 0; i < ds->count; i++)
        if (ds->v[i].present && s9x_dev_matches(&ds->v[i], &c->models)) return 1;
    return 0;
}

#ifdef S9X_FAMILY_95
/* The record's own file row of the staged bus INF, while the file is
   there: a stopped run or a hand can leave the row without it. */
static struct s9x_obj *bus_inf_row(struct s9x_eng *e)
{
    char path[S9X_PATH];
    unsigned long size;
    struct s9x_obj *o = s9x_join(path, sizeof(path), e->infput, "PLATDEV.INF")
                            ? s9x_rec_find(&e->rec, S9X_OBJ_FILE, path) : 0;
    return o && o->gone != 2 && s9x_ieq(o->component, "i2c") &&
                   e->sys->file_size(e->sys->ctx, path, &size) == S9X_OK
               ? o : 0;
}

int s9x_bus_places(struct s9x_eng *e, const struct s9x_devs *ds)
{
    return bus_present(ds, &e->comp[S9X_C_I2C]) || bus_inf_row(e);
}

/* An earlier run recorded anything of the bus. */
static int bus_recorded(const struct s9x_eng *e)
{
    const struct s9x_obj *o;
    for (o = e->rec.objs; o; o = o->next)
        if (o->gone != 2 && s9x_ieq(o->component, "i2c")) return 1;
    return 0;
}

/* The controller in the device list as it is now (places: or a bus INF of
   an earlier run): -1 cannot be read. */
static int bus_listed(struct s9x_eng *e, int places)
{
    struct s9x_devs now;
    int r = -1;
    now.v = 0;
    now.count = 0;
    if (s9x_devs_read(e->sys, &e->ps2_ids, &now) == S9X_OK)
        r = places ? s9x_bus_places(e, &now) : bus_present(&now, &e->comp[S9X_C_I2C]);
    s9x_devs_free(e->sys, &now);
    return r;
}
#endif

static int no_controller(struct s9x_eng *e)
{
    s9x_name(e, "Setup found no I2C controller that it supports. "
                "Windows may list one only after a restart: restart and run Setup again. "
                "The I2C devices were not set up.", 0);
    e->out.pending = e->unresolved = e->bus_waits = 1;
    return 1;
}

static int step_i2c(struct s9x_eng *e)
{
    struct s9x_comp *c = &e->comp[S9X_C_I2C];
    char staged[S9X_PATH];
    int kept = 0, own, rc;
#ifdef S9X_FAMILY_95
    int had, had_inf, listed;
#endif

    if (!c->install) return 1;
    /* Rechecked under the lock just before the writes (record 0019 4); a
       requested row left undone is unresolved work (record 0011 3.2). */
    own = s9x_platform_owner(e);
    if (own) {
        s9x_name(e, own > 0 ? "Left to the platform's Setup: "
                            : "Left as it is (the platform's Setup record cannot be read): ",
                 "PLAT.VXD");
        e->out.pending = e->unresolved = e->bus_waits = 1;
        return 1;
    }
#ifdef S9X_FAMILY_95
    /* Windows 95 lists a controller no more once its wizard is cancelled,
       until the next start; the bus INF staged now would make it ask for
       the disk with PLAT.VXD then. What an earlier run staged stays.
       The list is read anew: the wizard can be cancelled at any time. */
    had = bus_recorded(e);
    had_inf = bus_inf_row(e) != 0;
    listed = bus_listed(e, 1);
    if (listed < 0) return 0;
    if (!listed) return no_controller(e);
#endif
    if (!place(e, "i2c", "PLAT.VXD", e->env->sysdir, S9X_FOREIGN_KEEP, &kept)) return 0;
    if (kept) {
        /* A foreign bus driver serves when its version is the client-free
           build; otherwise the I2C row alone is refused. */
        char path[S9X_PATH];
        struct rdchup_version v;
        if (!s9x_join(path, sizeof(path), e->env->sysdir, "PLAT.VXD") ||
            e->sys->file_version(e->sys->ctx, path, &v.high, &v.low) != S9X_OK || !s9x_bus_new_enough(&v)) {
            s9x_name(e, "The installed I2C bus driver is not Setup's and too old: ", path);
            e->out.pending = e->unresolved = e->bus_waits = 1;
            return 1;
        }
        if (!keep_file(e, path)) return 0;
    }
    rc = stage_inf(e, "i2c", "PLATDEV.INF", S9X_FOREIGN_KEEP, staged, sizeof(staged));
    if (!rc) return 0;
    if (rc < 0) {
        e->out.pending = e->unresolved = e->bus_waits = 1;
        return 1;
    }
    if (!row_devices(e, c, staged, 0, 0)) return 0;
    /* The files alone are not a usable bus (record 0019 section 4, Order). */
    if (!bus_bound(e, c, staged)) {
#ifdef S9X_FAMILY_95
        /* Cancelled since the INF was staged: the bus goes again. Where an
           earlier run had put something of it there, only an INF that this
           run staged goes. */
        listed = bus_listed(e, 0);
        if (listed < 0) return 0;
        if (!listed) {
            struct s9x_obj *o = had && !had_inf ? bus_inf_row(e) : 0;
            if (!had && !s9x_remove_component(e, c->id)) return 0;
            if (o) {
                if (s9x_remove_owned_file(e, o) == S9X_REM_FAILED) return 0;
                s9x_file_done(e, o);
            }
            return no_controller(e);
        }
#else
        if (!bus_present(&e->devs, c)) return no_controller(e);
#endif
        s9x_name(e, "No I2C controller is bound to the bus driver yet: ", c->name);
        e->out.pending = e->unresolved = e->bus_waits = 1;
    }
    return 1;
}

static int step_usb(struct s9x_eng *e, enum s9x_comp_id id, const char *sys_file,
                    const char *inf_name)
{
    struct s9x_comp *c = &e->comp[id];
    char staged[S9X_PATH], extra[S9X_PATH];
    int rc;

    if (!c->install) return 1;
    if (e->sys->make_dir(e->sys->ctx, e->drvdir) != S9X_OK ||
        !place(e, c->id, sys_file, e->drvdir, S9X_FOREIGN_REPLACE, 0) || !s9x_adopt_copies(e, c->id))
        return 0;
    rc = id == S9X_C_TPADS ? s9x_stage_pads(e, c, &e->devs, 0, staged, sizeof(staged))
                           : stage_inf(e, c->id, inf_name, S9X_FOREIGN_REPLACE, staged, sizeof(staged));
    if (!rc) return 0;
    if (rc < 0) {
        /* Someone else's INF of that name: named by place(), the row waits. */
        e->out.pending = e->unresolved = 1;
        return 1;
    }
    if (!row_devices(e, c, staged, sys_file, 0)) return 0;
    if (c->take_untried) {
        rc = stage_inf(e, c->id, s9x_untried_inf(id == S9X_C_TPADS ? S9X_UNT_APPLE : S9X_UNT_PANELS),
                       S9X_FOREIGN_REPLACE, extra, sizeof(extra));
        if (!rc) return 0;
        if (rc < 0) {
            e->out.pending = e->unresolved = 1;
            return 1;
        }
        if (!row_devices(e, c, extra, sys_file, 1)) return 0;
    }
    return (id != S9X_C_TPADS || s9x_stale_copies(e, staged)) && s9x_failed_starts(e);
}

#ifdef S9X_FAMILY_95
/* The way from the pads to a program's joysticks (record 0037 section 5). */
static int step_joystick(struct s9x_eng *e)
{
    char inf[S9X_PATH];
    if (!e->comp[S9X_C_PADS].install) return 1;
    return place(e, "pads", "RDCUPAD.VXD", e->env->sysdir, S9X_FOREIGN_REPLACE, 0) &&
           s9x_join(inf, sizeof(inf), e->infput, e->comp[S9X_C_PADS].inf) && s9x_joy_install(e, inf);
}
#endif

static int step_arp(struct s9x_eng *e)
{
    char cmd[S9X_PATH], v[S9X_PATH];
    /* Kept as it is on a VxD-only retry (record 0011 section 6.1 step 11). */
    if (vxd_only(e) && s9x_reg_string(e->sys, S9X_UNINSTALL_KEY, "UninstallString", v, sizeof(v)) == S9X_OK)
        return 1;
    if (!s9x_join(cmd, sizeof(cmd), e->instdir, "SETUP.EXE") || !s9x_undo_tree(e, S9X_UNINSTALL_KEY))
        return 0;
    if (s9x_len(cmd) + 12 > sizeof(cmd)) return 0;
    s9x_mcopy(cmd + s9x_len(cmd), " /uninstall", 12);
    if (s9x_reg_set_string(e->sys, S9X_UNINSTALL_KEY, "DisplayName",
                           "RDC WinHID " RDCH_PRODUCT_VERSION) != S9X_OK ||
        s9x_reg_set_string(e->sys, S9X_UNINSTALL_KEY, "UninstallString", cmd) != S9X_OK)
        return 0;
    return 1;
}

/* The check at the next start, under Run. Not RunOnce: Windows 95 to Me work
   through RunOnce until it is empty before they show the desktop, so a check
   that wanted another start would run again at once, without end. Run they
   work through once at each logon. /nopause: it shows a window only when it
   has something to say (s9xmain.c), and tells it from one run by hand. */
int s9x_next_check(struct s9x_eng *e)
{
    static const char tail[] = " /verify /nopause";
    char cmd[S9X_PATH];
    int rc;
    if (!s9x_join(cmd, sizeof(cmd), e->instdir, "SETUP.EXE") || s9x_len(cmd) + sizeof(tail) > sizeof(cmd))
        return 0;
    s9x_mcopy(cmd + s9x_len(cmd), tail, sizeof(tail));
    if (s9x_reg_set_string(e->sys, S9X_RUN_KEY, S9X_RUNONCE_VALUE, cmd) != S9X_OK) return 0;
    /* The first release's. */
    rc = e->sys->reg_delete_value(e->sys->ctx, S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE);
    return rc == S9X_OK || rc == S9X_ABSENT;
}

static int step_check(struct s9x_eng *e)
{
    return s9x_undo_tree(e, S9X_RUNONCE_KEY) && s9x_undo_tree(e, S9X_RUN_KEY) && s9x_next_check(e);
}

/* Components recorded earlier and not selected now come out first. */
static int rows_left(struct s9x_eng *e, const char *id)
{
    const struct s9x_obj *o;
    for (o = e->rec.objs; o; o = o->next)
        if (o->gone != 2 && s9x_ieq(o->component, id)) return 1;
    return 0;
}

/* What no selected kind needs any more: the USB rows, the pointing parts,
   the I2C bus after the client in RDCHID.VXD that uses it, and the
   settings program. The plan is made again from what is there then. */
static int step_deselected(struct s9x_eng *e)
{
    static const enum s9x_comp_id order[] = { S9X_C_USB, S9X_C_PADS, S9X_C_TPADS, S9X_C_POINTING, S9X_C_I2C };
    unsigned i;
    int r;
    if (!e->rec.exists || vxd_only(e)) return 1;
    for (i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
        struct s9x_comp *c = &e->comp[order[i]];
        if (order[i] == S9X_C_POINTING) {
            /* On Me RDCHID.VXD stays while a USB screen is still to be
               given back: the screen's driver needs its guard. */
            if (e->family == RK_F_ME && rows_left(e, "usb")) e->retire &= ~S9X_P_VXD;
            if (!e->retire) continue;
            r = s9x_retire_pointing(e);
            if (!r) return 0;
            if (r < 0) e->retire_held = e->out.pending = e->unresolved = 1;
            if (!s9x_rec_ahead(e) || !s9x_refresh(e) || !s9x_plan_pointing(e, 0) ||
                e->plan_result != RDCHUP_OK)
                return 0;
            continue;
        }
        /* Rows still there may be of a deselection an earlier run could
           not finish: they come out now. */
        if (!c->offered || c->selected || !rows_left(e, c->id)) continue;
        /* The bus files: the same platform Setup check as removal; an
           unreadable ownership leaves them and the run goes on (record
           0019 section 4). */
        if (order[i] == S9X_C_I2C && e->retire_held) r = -1;
        else r = order[i] == S9X_C_I2C ? s9x_remove_i2c(e) : s9x_remove_component(e, c->id);
        if (!r) return 0;
        /* Held: its rows stay in the record and /verify does not say done. */
        if (r < 0 && rows_left(e, c->id)) e->out.pending = e->unresolved = 1;
#ifdef S9X_FAMILY_95
        /* A USB screen still to be given back keeps its pointer's way, which
           comes after it in this list (record 0040). */
        if (order[i] == S9X_C_USB && rows_left(e, c->id)) e->retire &= ~(S9X_P_VXD | S9X_P_MOUSE);
#endif
    }
    if (!e->app_keep && rows_left(e, "app") && !s9x_app_remove(e, "app")) return 0;
    if (!e->mon_keep && rows_left(e, "status") && !s9x_app_remove(e, "status")) return 0;
    return s9x_rec_ahead(e);
}

/* Kinds that wait for a prerequisite, or whose binding is only held, are
   still to do (record 0011 section 3.5.6). */
static void name_missing(struct s9x_eng *e)
{
    int k;
    for (k = 0; k < RK_KIND_COUNT; k++) {
        if (!(e->kinds.missing & RK_BIT(k))) continue;
        s9x_name(e, "Not installed now: ", s9x_kind_label(k));
        e->out.pending = e->unresolved = 1;
    }
}

static int fail(struct s9x_eng *e, const char *step)
{
    int left, restart;
    s9x_log(e->sys, "Step failed: ", step, 0);
    s9x_name(e, "Step failed: ", step);
    e->out.failed = 1;
    if (e->helper_pending) {
        s9x_undo_forget(e);
        return 0;
    }
    /* Undone completely, the run leaves a restart nothing to do, but for what
       the undoing itself queues for the next start. */
    restart = e->out.restart;
    e->out.restart = 0;
    s9x_step(e, WZ_UNDO, -1);
    left = s9x_undo_run(e);
    if (left) e->out.restart |= restart;
    else if (!e->undo_stuck) {
        e->owed = 0;
        if (!e->live_job) e->changes = 0;
        /* The save of the originals is not undone, and can be queued. */
        if (s9x_queue_clash(e)) s9x_owe(e, "WININIT.INI still has work of Setup's", 0);
    }
    if (e->changes || e->earlier) e->out.restart = 1;
    s9x_app_folders(e);
    e->out.failed = 1;
    if (left) {
        /* What could not be undone stays recorded for a retry. */
        s9x_write_record(e, "failed");
    } else if (e->out.restart || e->owed) {
        /* The record that came back may say that none is owed. */
        s9x_keep_debt(e);
    }
    return 0;
}

int s9x_install(struct s9x_eng *e)
{
    const char *phase;
    unsigned i;

    /* The choice first, before anything is placed: a run without questions
       after a stop must not take what the user cleared. An earlier record
       keeps its phase and what it owes, and with this choice in it it comes
       back on undo: a failed run does not take back what the user cleared.
       A first install's goes again. */
    if (!s9x_record_ahead(e) ||
        (e->rec.phase && (!s9x_debt_line(e, "done") || s9x_rec_write(e->sys, e->recpath, &e->rec) != S9X_OK)) ||
        !s9x_undo_file(e, e->recpath) || (!e->rec.phase && !s9x_write_record(e, "applying")))
        return fail(e, "record");
    if (!step_pkg(e)) return fail(e, "install directory");
    s9x_probe(e);
    if (e->helper_pending) return fail(e, "helper probe");
    /* Step 4: backups first; they stay when a later step fails. */
    if (!vxd_only(e)) {
        if (!s9x_publish_ps2(e) || !s9x_publish_smbus(e) || !s9x_apply_ini_edits(e, 1, 0))
            return fail(e, "backups");
    }
    /* From here a stop leaves a record that says so, with the choice of the
       last finished run (record 0011 section 3.5.9). */
    if (!s9x_write_record(e, "applying")) return fail(e, "record");
    for (i = 0; s9x_screens_off(e) && i < e->devs.count; i++)
        if (e->devs.v[i].present &&
            (e->devs.v[i].touchscreen || s9x_dev_matches(&e->devs.v[i], &e->comp[S9X_C_USB].models)))
            s9x_log(e->sys, "Left to Windows (Setup does not set up USB touch screens on this version): ",
                    e->devs.v[i].path, 0);
    /* A kind served again is on before the driver of another goes, and one
       left out is off only once the devices of this run are bound: a stop
       between leaves a pointer. */
    if (!vxd_only(e) && !s9x_exclusions(e, (e->parts & S9X_P_VXD) != 0, 0)) return fail(e, "settings");
    if (!step_deselected(e)) return fail(e, "component removal");
    if (!s9x_settle_jobs(e)) return fail(e, "record");
    s9x_step(e, WZ_COPY, -1);
    if (!step_copy(e)) return fail(e, "pointing files");
    s9x_step(e, WZ_DRIVERS, -1);
    if (!step_static(e)) return fail(e, "static install");
    if (!vxd_only(e) && (!s9x_apply_ini_edits(e, 0, 1) || !s9x_apply_win_ini(e)))
        return fail(e, "INI edits");
    if (!step_bind(e)) return fail(e, "device installs");
    if (e->comp[S9X_C_I2C].install) s9x_step(e, WZ_DRIVERS, WK_I2C);
    if (!step_i2c(e)) return fail(e, "I2C bus driver");
    if (e->comp[S9X_C_USB].install) s9x_step(e, WZ_DRIVERS, WK_SCREEN);
    if (!step_usb(e, S9X_C_USB, "RDCTOUCH.SYS", e->comp[S9X_C_USB].inf)) return fail(e, "USB touch");
    if (e->comp[S9X_C_PADS].install) s9x_step(e, WZ_DRIVERS, WK_GAMEPAD);
    if (!step_usb(e, S9X_C_PADS, "RDCUPAD.SYS", e->comp[S9X_C_PADS].inf)) return fail(e, "USB game pads");
#ifdef S9X_FAMILY_95
    if (!step_joystick(e)) return fail(e, "joystick settings");
#endif
    if (e->comp[S9X_C_TPADS].install) s9x_step(e, WZ_DRIVERS, WK_TOUCHPAD);
    if (!step_usb(e, S9X_C_TPADS, S9X_TPAD_SYS, e->comp[S9X_C_TPADS].inf)) return fail(e, "USB touch pads");
    if (!vxd_only(e) && !s9x_exclusions(e, (e->parts & S9X_P_VXD) != 0, 1)) return fail(e, "settings");
    /* A port is removed beside another mouse driver too. */
    if (vxd_only(e) && e->serial < 0 &&
        (!s9x_undo_tree(e, S9X_SETTINGS_KEY) || !s9x_serial_settings(e, 1, 1)))
        return fail(e, "settings");
    /* Neither VxD-only plan places the application files (record 0011
       section 6.1 step 11). */
    s9x_step(e, WZ_PROGRAMS, -1);
    if (!s9x_vxd_plan(e) && e->app_keep && !s9x_app_install(e)) return fail(e, "application files");
    if (!s9x_vxd_plan(e) && e->mon_keep && !s9x_mon_install(e)) return fail(e, "status program");
    name_missing(e);
    if (!step_arp(e)) return fail(e, "Add/Remove entry");
    if (!s9x_check_installed(e, 1)) return fail(e, "post-install check");
    if (s9x_debt(e)) e->out.restart = 1;
    if (e->out.restart && !step_check(e)) return fail(e, "restart check");
    /* A VxD-only run looks at no component, so it settles none: what an
       earlier run left undone is still to do. */
    if (vxd_only(e) && e->rec.unresolved) {
        s9x_buf_line(&e->named, S9X_TEXT_UNRESOLVED);
        e->out.pending = e->unresolved = 1;
    }
    phase = e->out.pending ? "pending" : e->out.restart ? "restart" : "done";
    if (!s9x_set(e->sys, &e->rec.unresolved, e->unresolved ? "1" : 0) ||
        !s9x_set(e->sys, &e->rec.unserved, 0) || !s9x_set(e->sys, &e->rec.checked, 0)) return fail(e, "record");
    s9x_drop_gone(e);
    /* The record of the end names the value Setup set alone, once that is
       what is there: a run that left an earlier one's write undone keeps the
       value before. Where the record is not written, the undone run still
       knows that value as its own. */
    {
        int done = s9x_serial_done(e);
        char *from = done ? e->rec.serial_from : 0;
        /* A port handed back is Setup's no longer. */
        char *set = done && e->serial_back ? e->rec.serial_set : 0;
        char *was = set ? e->rec.serial_was : 0;
        if (from) e->rec.serial_from = 0;
        if (set) e->rec.serial_set = e->rec.serial_was = 0;
        if (!s9x_record_choice(e) || !s9x_write_record(e, phase)) {
            if (from) e->rec.serial_from = from;
            if (set) {
                e->rec.serial_set = set;
                e->rec.serial_was = was;
            }
            return fail(e, "record");
        }
        s9x_free(e->sys, from);
        s9x_free(e->sys, set);
        s9x_free(e->sys, was);
    }
    s9x_undo_forget(e);
    if (!e->app_keep) s9x_app_folders(e);
    return 1;
}
