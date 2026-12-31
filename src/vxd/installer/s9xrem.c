/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Removal (record 0033 section 8) in its order: the USB rows, the I2C bus
   row, the planner's uninstall plan, the application files and the
   Add/Remove entry, then the install directory. Also the post-install
   check and /verify (section 7). */
#include "s9xview.h"

#define BACKUP_SECTION "RDCHID"
#define OWN_LOADER "RDCHID.VXD"

static int delete_values(struct s9x_eng *e, const char *key, const char *const *names)
{
    unsigned i;
    for (i = 0; names[i]; i++) {
        int rc = e->sys->reg_delete_value(e->sys->ctx, key, names[i]);
        if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    }
    return 1;
}

static int journal_dev(struct s9x_eng *e, const char *path, const char *driver)
{
    char key[S9X_PATH];
    if (!s9x_join(key, sizeof(key), S9X_ENUM, path) || !s9x_undo_tree(e, key)) return 0;
    if (driver && (!s9x_join(key, sizeof(key), S9X_CLASS, driver) || !s9x_undo_tree(e, key)))
        return 0;
    return 1;
}

/* 1 with the path of the INF name in Windows' INF folders, 0 neither has
   it, -1 one could not be looked at. */
int s9x_find_inf(struct s9x_eng *e, const char *name, char *out, unsigned size)
{
    unsigned long sz;
    const char *b, *dir[2];
    int i, rc;
    if (!name || !*name) return 0;
    b = s9x_base(name);
    dir[0] = e->infdir;
    dir[1] = e->infother;
    for (i = 0; i < 2; i++) {
        if (!s9x_join(out, size, dir[i], b)) return -1;
        rc = e->sys->file_size(e->sys->ctx, out, &sz);
        if (rc != S9X_ABSENT) return rc == S9X_OK ? 1 : -1;
    }
    return 0;
}

/* The live keys still show what Setup applied (record 0033 sections 6.2
   and 8): the class key, the INF name and section read back after the
   install, and the loaders the installed INF writes. */
/* Without case or surrounding blanks: the record is INI text, which
   keeps neither. */
static int same_value(const char *a, const char *b)
{
    struct s9x_span x, y;
    x = s9x_trim(a ? a : "", a ? s9x_len(a) : 0);
    y = s9x_trim(b ? b : "", b ? s9x_len(b) : 0);
    return x.n == y.n && s9x_ieqn(x.p, y.p, x.n);
}

static int applied_is(const struct s9x_obj *o, const struct s9x_dev *d)
{
    const char *inf = S9X_APPLIED_INF(o), *live = d->infpath;
    return d->driver && same_value(d->driver, S9X_APPLIED_CLASS(o)) &&
           same_value(inf ? s9x_base(inf) : 0, live ? s9x_base(live) : 0) &&
           same_value(S9X_APPLIED_SECTION(o), d->infsection);
}

/* On the driver the row says it had: the same section of the same INF. */
static int on_prior(const struct s9x_obj *o, const struct s9x_dev *d)
{
    const char *inf = o->prior[2], *live = d->infpath;
    return !o->prior_none && inf && live && s9x_ieq(s9x_base(inf), s9x_base(live)) &&
           same_value(o->prior[3], d->infsection);
}

static int job_row(const struct s9x_obj *o)
{
    return o->pending && s9x_ieq(o->pending, S9X_PENDING_JOB);
}

/* The INF the live class key was written from: 1 the row's (Windows' copy
   of the INF it names holds the same bytes, whatever name the copy has),
   0 another INF or section, the binding of another driver even with the
   same loader names, -1 Windows has no copy of the INF it names or only
   the beginning of the row's: a stop while it copied it. */
int s9x_from_our_inf(struct s9x_eng *e, const struct s9x_obj *o, const struct s9x_dev *d)
{
    char live[S9X_PATH], *ours, *copy;
    const struct s9x_obj *copied;
    unsigned long n, m;
    int rc = 0;
    if (!d->driver || !d->infpath || !o->inf || (o->section && !same_value(o->section, d->infsection)))
        return 0;
    /* Windows names its copy as the INF, some editions with the maker's
       name before it: any other name is another INF. */
    n = s9x_len(s9x_base(d->infpath));
    m = s9x_len(s9x_base(o->inf));
    if (!s9x_find_inf(e, d->infpath, live, sizeof(live)))
        return n >= m && s9x_ieqn(s9x_base(d->infpath) + n - m, s9x_base(o->inf), m) ? -1 : 0;
    /* Windows' copy of an INF that an upgrade has replaced since. */
    copied = s9x_rec_find(&e->rec, S9X_OBJ_INF, live);
    if (copied && s9x_ieq(copied->component, o->component) && s9x_file_matches(e, live, copied->sha)) return 1;
    if (s9x_read(e->sys, o->inf, &ours, &n) != S9X_OK) return 0;
    if (s9x_read(e->sys, live, &copy, &m) == S9X_OK) {
        if (m <= n && s9x_meq(copy, ours, m)) rc = m == n ? 1 : -1;
        s9x_free(e->sys, copy);
    }
    s9x_free(e->sys, ours);
    return rc;
}

/* The live binding is the one this row wrote, and not another INF's with the
   same loaders. A row written ahead of its job has nothing to compare yet. */
int s9x_row_live(struct s9x_eng *e, const struct s9x_obj *o, const struct s9x_dev *d)
{
    int inf;
    if (S9X_APPLIED_CLASS(o) && !job_row(o) && !applied_is(o, d)) return 0;
    if (S9X_APPLIED_CLASS(o) && !o->pending) return 1;
    inf = s9x_from_our_inf(e, o, d);
    return inf > 0 || (inf < 0 && job_row(o));
}

/* What the job applied, read back from the live class key. */
static int adopt_live(struct s9x_eng *e, struct s9x_obj *o, const struct s9x_dev *d)
{
    return s9x_set(e->sys, &S9X_APPLIED_CLASS(o), d->driver) &&
           s9x_set(e->sys, &S9X_APPLIED_INF(o), d->infpath) &&
           s9x_set(e->sys, &S9X_APPLIED_SECTION(o), d->infsection);
}

/* A row written ahead of its job (record 0033 section 6.2) whose run
   stopped before the readback: the live class key was written from the
   row's INF, so the job ran and what it applied is read back now. The
   job was Setup's own, so a stop before Windows had copied all of the INF, with
   the row's loaders (the caller's check) and section, is no other
   driver's. */
static int adopt_job(struct s9x_eng *e, struct s9x_obj *o, const struct s9x_dev *d)
{
    return job_row(o) && s9x_from_our_inf(e, o, d) && adopt_live(e, o, d);
}

/* SETUPX writes the loaders before the name of the INF. A stop in between
   leaves the row's loaders (the caller's check) under the name the key had
   before, or under none: no job but Setup's own does that. For the removal
   alone; an install and the check go on taking the device for one that is
   not bound yet. */
static int adopt_part(struct s9x_eng *e, struct s9x_obj *o, const struct s9x_dev *d)
{
    if (!job_row(o) || !d->driver) return 0;
    if (d->infpath && *d->infpath &&
        (o->prior_none || !same_value(o->prior[2], d->infpath) || !same_value(o->prior[3], d->infsection)))
        return 0;
    return adopt_live(e, o, d);
}

/* 1 the loaders are the INF's, 0 they are not, -1 the INF cannot be read.
   (Defined below; the job rows need it first.) */
static int loaders_are(struct s9x_eng *e, const char *inf_path, const struct s9x_dev *d);

/* Rows an earlier run wrote ahead of a job and stopped before the
   readback (record 0033 section 6.2), settled from the live keys before
   this run plans its device installs: a device bound by the row's INF
   is the job's, read back now; a row never read back whose device is
   not bound by it is a job that never ran, and goes. An INF that cannot
   be read leaves the row as it is. 0 when memory runs out. */
int s9x_settle_jobs(struct s9x_eng *e)
{
    struct s9x_obj *o, *next;
    for (o = e->rec.objs; o; o = next) {
        struct s9x_dev d;
        int ours;
        next = o->next;
        if (o->kind != S9X_OBJ_DEVICE || !job_row(o)) continue;
        if (s9x_dev_reread(e->sys, o->path, &d) != S9X_OK) continue;
        /* Only this row says whose the part is: it stays until the next job
           has written its own. */
        if (s9x_bind_was_cut(e, &d)) {
            s9x_dev_free(e->sys, &d);
            continue;
        }
        ours = loaders_are(e, o->inf, &d);
        if (ours > 0 && adopt_job(e, o, &d)) {
            if (!s9x_set(e->sys, &o->pending, 0)) {
                s9x_dev_free(e->sys, &d);
                return 0;
            }
            s9x_log(e->sys, "Read back an interrupted device install: ", o->path, 0);
        } else if (ours == 0 && !S9X_APPLIED_CLASS(o)) {
            /* The stop can have come after its collections were changed. They
               go back for good, not with this run's journal: the row that
               says so goes too. */
            struct s9x_undo *mark = e->undo;
            if (s9x_istarts(o->path, "USB\\") &&
                !s9x_hid_parts(e, o->path, !d.driver || on_prior(o, &d) ? 0 : S9X_PARTS_KEEP)) {
                s9x_undo_to(e, mark);
                s9x_dev_free(e->sys, &d);
                return 0;
            }
            s9x_undo_drop(e, mark);
            s9x_log(e->sys, "A device install that never ran: ", o->path, 0);
            s9x_rec_drop(e->sys, &e->rec, o);
        }
        s9x_dev_free(e->sys, &d);
    }
    return s9x_rec_ahead(e);
}

/* 1 the loaders are the INF's, 0 they are not, -1 the INF cannot be read. */
static int loaders_are(struct s9x_eng *e, const char *inf_path, const struct s9x_dev *d)
{
    char want[S9X_PATH], *text;
    unsigned long len;
    int ours;
    if (!inf_path || s9x_read(e->sys, inf_path, &text, &len) != S9X_OK) return -1;
    ours = d->devloader && s9x_inf_hkr(e->sys, text, "DevLoader", want, sizeof(want)) == S9X_OK &&
           s9x_ieq(want, d->devloader);
    if (ours && s9x_inf_hkr(e->sys, text, "NTMPDriver", want, sizeof(want)) == S9X_OK)
        ours = s9x_str_eq_null(want, d->ntmpdriver);
    s9x_free(e->sys, text);
    return ours;
}

/* The class key names an INF, and not under the row's name. */
static int other_inf(const struct s9x_obj *o, const struct s9x_dev *d)
{
    unsigned long n, m;
    if (!d->infpath || !*d->infpath || !o->inf) return 0;
    n = s9x_len(s9x_base(d->infpath));
    m = s9x_len(s9x_base(o->inf));
    return !(n >= m && s9x_ieqn(s9x_base(d->infpath) + n - m, s9x_base(o->inf), m));
}

static void still_to_do(struct s9x_eng *e, const char *what, const char *path)
{
    s9x_name(e, what, path);
    e->out.pending = 1;
}

static void still_unverified(struct s9x_eng *e, const char *path)
{
    char what[S9X_PATH + 80];
    s9x_copy(what, sizeof(what), "Not handed back yet (run ");
    s9x_copy(what + s9x_len(what), (unsigned)(sizeof(what) - s9x_len(what)), e->instdir);
    s9x_copy(what + s9x_len(what), (unsigned)(sizeof(what) - s9x_len(what)),
             "\\SETUP.EXE /verify, then remove again): ");
    still_to_do(e, what, path);
}

/* The same for a device the user is asked to change: named in full, as two of
   one kind must be told apart. */
static void still_used(struct s9x_eng *e, const char *path)
{
    s9x_buf_str(&e->named, "Still used by a device; change its driver in Device Manager, then remove again: ");
    s9x_buf_line(&e->named, path);
    s9x_view_note(e, "Still used by a device", path);
    e->out.pending = 1;
}

/* A hand-back that did not come through: a device still on our driver gets
   the names of its collections again, from what was kept before they went. */
static void names_again(struct s9x_eng *e, const struct s9x_obj *o, struct s9x_undo *mark)
{
    struct s9x_dev d;
    /* A helper that still runs may write there: nothing is changed then. */
    if (e->helper_pending || s9x_dev_reread(e->sys, o->path, &d) != S9X_OK) return;
    if (loaders_are(e, o->inf, &d) > 0 && !s9x_undo_to(e, mark)) s9x_name(e, "Not put back as it was: ", o->path);
    s9x_dev_free(e->sys, &d);
}

/* When a USB device goes back at once, Windows installs its collections as they
   appear, on Me with CMDNINST.EXE. The next job of the helper then waits in
   SETUPX.DLL for the lock of the Configuration Manager and does not come back
   (read on Me). A removal ends with a restart anyway, so the old driver takes
   over there. The check after a restart gives back what does not start, to be
   used at once. On Windows 95 the collections have no nodes. */
static unsigned back_flag(const struct s9x_eng *e, const struct s9x_obj *o)
{
#ifdef S9X_FAMILY_95
    (void)e;
    (void)o;
    return 0;
#else
    return e->opt->verify != 1 && s9x_istarts(o->path, "USB\\") ? S9X_JOB_RESTART : 0U;
#endif
}

/* The minidriver the device had is no longer on the system, though its INF
   is: the product it came with was removed first. */
static int prior_gone(struct s9x_eng *e, const struct s9x_obj *o)
{
    const char *dirs[3], *name = o->prior[4];
    char path[S9X_PATH];
    unsigned long size;
    unsigned i;
    if (!name || !*name) return 0;
    dirs[0] = e->drvdir;
    dirs[1] = e->env->sysdir;
    dirs[2] = e->wdmdir;
    for (i = 0; i < 3; i++)
        if (dirs[i][0] && (!s9x_join(path, sizeof(path), dirs[i], s9x_base(name)) ||
                           e->sys->file_size(e->sys->ctx, path, &size) != S9X_ABSENT))
            return 0;
    return 1;
}

/* With /purge the settings the touch pads' INF wrote leave the class key, which
   Windows keeps for the driver the pad goes back to. A key that another device
   names by now, as after a removal in Device Manager, is left to it. */
static int purge_pad(struct s9x_eng *e, const struct s9x_obj *o)
{
    static const char *const values[] = {
        "TouchpadGestures", "TouchpadTap", "TouchpadTapTime", "TouchpadScroll", "TouchpadEdgeScroll",
        "TouchpadSpeed", "TouchpadAccel", "TouchpadScrollSpeed", "TouchpadSwipe", "TouchpadTapDrag",
        "TouchpadTwoFingerRight", "TouchpadCornerRight",
        "TouchpadDragLock", "TouchpadPinch", "HostedWheel"
    };
    char key[S9X_PATH];
    unsigned i;
    int ok = 1, shared;
    if (e->opt->purge != 1 || !s9x_ieq(o->component, "touchpads") || !S9X_APPLIED_CLASS(o) ||
        !s9x_join(key, sizeof(key), S9X_CLASS, S9X_APPLIED_CLASS(o)))
        return 1;
    if (s9x_class_in_use(e->sys, S9X_APPLIED_CLASS(o), o->path, &shared) != S9X_OK) return 0;
    if (shared) return 1;
    for (i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        int rc = e->sys->reg_delete_value(e->sys->ctx, key, values[i]);
        if (rc != S9X_OK && rc != S9X_ABSENT) ok = 0;
    }
    return ok;
}

/* The device back to its prior binding through the helper, or removed so
   Windows detects it again at the next start (record 0033 section 8).
   1 settled, 2 settled as another driver has it by now, 0 failed, -1 stays
   for later (named, result 4). */
static int class_in_use(struct s9x_eng *e, const char *cls, const char *except);

/* RDCTOUCH.SYS's value out of the screen's key; 0 it stays there. */
static int drop_refusal(struct s9x_eng *e, const char *cls)
{
    int rc = cls[0] ? e->sys->reg_delete_value(e->sys->ctx, cls, "RdcHidRefusal") : S9X_ABSENT;
    if (rc == S9X_OK || rc == S9X_ABSENT) return 1;
    s9x_name(e, "Could not write: ", cls);
    return 0;
}

static int handback(struct s9x_eng *e, struct s9x_obj *o)
{
    struct s9x_dev d;
    struct s9x_jobres r;
    struct s9x_jobguard g;
    char inf[S9X_PATH], cls[S9X_PATH];
    struct s9x_undo *mark;
    int restart = 0, rc, ours, done = 0, prior;

    if (s9x_dev_reread(e->sys, o->path, &d) != S9X_OK) return 0;
    if (!d.driver && !d.devloader) {
        s9x_dev_free(e->sys, &d);
        return 1;
    }
    /* Ownership needs the INF Setup installed: unreadable keeps the row. */
    ours = loaders_are(e, o->inf, &d);
    if (ours < 0 && other_inf(o, &d)) {
        /* A removal that stopped after the handback and after it deleted
           the INF, before the record: the device is out of Setup's hands. */
        s9x_log(e->sys, "Bound from another INF by now: ", o->path, 0);
        rc = on_prior(o, &d) ? 1 : 2;
        s9x_dev_free(e->sys, &d);
        return rc;
    }
    if (ours < 0) {
        s9x_dev_free(e->sys, &d);
        still_to_do(e, "Not handed back yet (the INF Setup installed cannot be read): ", o->path);
        return -1;
    }
    if (job_row(o) && ours) {
        /* The applied values a row had before its job are no proof now. */
        if (!adopt_job(e, o, &d) && !adopt_part(e, o, &d)) {
            s9x_dev_free(e->sys, &d);
            still_unverified(e, o->path);
            return -1;
        }
    } else if (!S9X_APPLIED_CLASS(o)) {
        /* No readback of an install: a Have Disk step not verified, an
           older record, or a job that never ran. */
        rc = on_prior(o, &d) ? 1 : 2;
        s9x_dev_free(e->sys, &d);
        if (!ours) return rc;
        still_unverified(e, o->path);
        return -1;
    }
    if (!ours || !applied_is(o, &d)) {
        s9x_name(e, "Kept (binding changed since Setup installed it): ", o->path);
        /* Back on the driver it had: a removal that stopped half way. */
        rc = on_prior(o, &d) ? 1 : 2;
        s9x_dev_free(e->sys, &d);
        return rc;
    }
    if (!e->helper_ok) {
        /* An instruction names the device in full: two of one kind must be
           told apart. At a restart before the removal has gone on, Windows
           would find the device again and take Setup's INF for it. */
        s9x_buf_str(&e->manual, "  ");
        s9x_buf_str(&e->manual, o->path);
        s9x_buf_line(&e->manual, ": remove the device in Device Manager");
        e->take_out = 1;
        e->out.pending = 1;
        s9x_dev_free(e->sys, &d);
        return -1;
    }
    /* Journalled before the jobs run (record 0033 section 6.1). */
    prior = o->prior_none ? 0 : s9x_find_inf(e, o->prior[2], inf, sizeof(inf));
    if (prior < 0) {
        s9x_dev_free(e->sys, &d);
        still_to_do(e, "Not handed back yet (the INF of its original driver cannot be read): ", o->path);
        return -1;
    }
    mark = e->undo;
    cls[0] = 0;
    if (d.driver && d.ntmpdriver && s9x_ieq(d.ntmpdriver, S9X_TOUCH_SYS) &&
        !class_in_use(e, d.driver, o->path) && !s9x_join(cls, sizeof(cls), S9X_CLASS, d.driver))
        cls[0] = 0;
    if (!journal_dev(e, o->path, d.driver) || !s9x_guard_begin(e, &g, d.driver, prior ? inf : 0)) {
        s9x_dev_free(e->sys, &d);
        return 0;
    }
    /* What earlier steps settled is recorded before each job, and the
       binding is read once more as the last thing before it. */
    if (!s9x_rec_ahead(e) || !s9x_binding_still(e, o->path, &d)) {
        s9x_undo_drop(e, mark);
        s9x_guard_free(e, &g);
        s9x_dev_free(e->sys, &d);
        return 0;
    }
    s9x_dev_free(e->sys, &d);
    /* What RDCTOUCH.SYS wrote there goes with it (record 0006), before the
       jobs: a stopped run does not come back to it. */
    if (!drop_refusal(e, cls)) {
        if (!s9x_undo_to(e, mark)) s9x_name(e, "Not put back as it was: ", o->path);
        s9x_guard_free(e, &g);
        return 0;
    }
    /* Before the job: the driver it had shows its collections at once, and
       Windows goes by what their names say then. */
    if (s9x_istarts(o->path, "USB\\") && !s9x_hid_parts(e, o->path, 0)) {
        if (!s9x_undo_to(e, mark)) s9x_name(e, "Not put back as it was: ", o->path);
        s9x_guard_free(e, &g);
        return 0;
    }
    if (prior) {
        rc = s9x_helper_job(e, "install", o->path, inf, o->prior[3], S9X_JOB_QUIET | back_flag(e, o), &r);
        done = rc == S9X_OK && s9x_job_installed(&r, &restart);
        if (!e->helper_pending && !done && prior_gone(e, o)) {
            /* It would fail at every run, and Setup's files stay as long: the
               node goes, and Windows looks for a driver again. What the job
               wrote goes first: a node that stays after all would pass for
               one that has its driver back. */
            s9x_guard_settle(e, &g, o->path);
            rc = s9x_undo_to(e, mark);
            rc = s9x_guard_rollback(e, &g) && rc;
            s9x_guard_free(e, &g);
            s9x_name(e, "Its original driver is no longer installed: ", o->path);
            mark = e->undo;
            if (!rc || !journal_dev(e, o->path, S9X_APPLIED_CLASS(o)) ||
                !s9x_guard_begin(e, &g, S9X_APPLIED_CLASS(o), 0)) {
                s9x_name(e, "Could not hand back: ", o->path);
                return 0;
            }
        } else if (!e->helper_pending && !done && !(rc == S9X_OK && s9x_ieq(r.verdict, "not-present"))) {
            /* An unplugged device goes by the remove job: Windows detects
               it anew when it is back, with Setup's INF gone by then. Of
               any other its original driver is there but could not be installed:
               the binding stays Setup's, with its row and files, for the
               next run. A node removed here could be given to another
               driver than the one it had. */
            s9x_guard_settle(e, &g, o->path);
            rc = s9x_undo_to(e, mark);
            if (!s9x_guard_rollback(e, &g) || !rc)
                s9x_name(e, "Not put back as it was: ", o->path);
            s9x_guard_free(e, &g);
            s9x_name(e, "Could not hand back: ", o->path);
            return 0;
        }
    }
    if (e->helper_pending) {
        s9x_guard_free(e, &g);
        return 0;
    }
    if (!done) {
        if (!s9x_rec_ahead(e)) {
            names_again(e, o, mark);
            s9x_guard_free(e, &g);
            return 0;
        }
        drop_refusal(e, cls);      /* the undo above may have brought it back */
        rc = s9x_helper_job(e, "remove", o->path, 0, 0, 0, &r);
        done = rc == S9X_OK && (s9x_job_removed(&r, &restart) || s9x_ieq(r.verdict, "not-found"));
    }
    s9x_guard_settle(e, &g, o->path);
    s9x_guard_commit(e, &g);
    s9x_guard_free(e, &g);
    if (!done) {
        names_again(e, o, mark);
        s9x_name(e, "Could not hand back: ", o->path);
        return 0;
    }
    /* Once more: a failed prior install puts the key back as it was. One that
       stays now is named: the device is handed back. */
    drop_refusal(e, cls);
    e->out.changed = 1;
    e->out.restart = 1;
    return 1;
}

int s9x_device_handback(struct s9x_eng *e, struct s9x_obj *o)
{
    int rc = handback(e, o);
    /* Gone back, in this run or one that stopped before this. With another
       driver (2) the class key is that driver's. */
    if (rc == 1 && !purge_pad(e, o)) {
        /* The row stays, so that the next removal tries again. */
        still_to_do(e, "Not undone: registry key ", S9X_APPLIED_CLASS(o));
        return -1;
    }
    /* Out of Setup's hands, however it came to that. The collections of one
       that the user gave another driver keep what they have by now. */
    if (rc > 0 && s9x_istarts(o->path, "USB\\") && !s9x_hid_parts(e, o->path, rc == 2 ? S9X_PARTS_KEEP : 0)) return 0;
    return rc > 0 ? 1 : rc;
}

/* A file's row leaves the record; the copy of its first original stays
   named there, so the end of the removal deletes that copy and no other
   file in RDCHID\SAVE. An install that takes files out with a cleared
   kind keeps their rows until its end: a power cut can bring a deleted
   file back, and the rerun then still knows it (record 0033 section 6.2). */
void s9x_file_done(struct s9x_eng *e, struct s9x_obj *o)
{
    if (!e->uninstall) {
        o->gone = 2;
        return;
    }
    if (o->original && o->original_sha) {
        struct s9x_obj *b = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_BACKUP, o->original);
        if (!b || !s9x_set(e->sys, &b->sha, o->original_sha))
            s9x_log(e->sys, "Left behind: ", o->original, 0);
    }
    s9x_rec_drop(e->sys, &e->rec, o);
}

void s9x_drop_gone(struct s9x_eng *e)
{
    struct s9x_obj *o, *next;
    int uninstall = e->uninstall;
    e->uninstall = 1;
    for (o = e->rec.objs; o; o = next) {
        next = o->next;
        if (o->gone == 2) s9x_file_done(e, o);
        else o->gone = 0;
    }
    e->uninstall = uninstall;
}

static int is_copy(const struct s9x_eng *e, const char *path);

/* A device plugged in after Setup ran is bound by Windows itself, from the
   INF Setup staged, and no row names it. Taking the INF and the driver away
   would leave it without any driver, so it gets a row here, with no binding
   before, and goes the way of the others: Windows finds it anew. */
int s9x_adopt_later(struct s9x_eng *e, const char *id, const struct s9x_devs *devs)
{
    const struct s9x_obj *inf;
    unsigned i;
    int any = 0;
    /* Every INF the component staged: the USB touch row can have two. */
    for (inf = e->rec.objs; inf; inf = inf->next) {
    unsigned long n = s9x_len(inf->path);
    if ((inf->kind != S9X_OBJ_FILE && inf->kind != S9X_OBJ_INF) || !s9x_ieq(inf->component, id) ||
        n <= 4 || !s9x_ieq(inf->path + n - 4, ".INF") || is_copy(e, inf->path))
        continue;
    any = 1;
    for (i = 0; i < devs->count; i++) {
        const struct s9x_dev *d = &devs->v[i];
        struct s9x_obj *o;
        if (!d->driver || !d->ntmpdriver || s9x_rec_find(&e->rec, S9X_OBJ_DEVICE, d->path) ||
            loaders_are(e, inf->path, d) <= 0)
            continue;
        o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_DEVICE, d->path);
        if (!o || !s9x_set(e->sys, &o->inf, inf->path) || !s9x_set(e->sys, &o->component, id)) return 0;
        if (s9x_from_our_inf(e, o, d) <= 0) {
            s9x_rec_drop(e->sys, &e->rec, o);
            continue;
        }
        o->prior_none = 1;
        if (!s9x_set(e->sys, &o->section, d->infsection) || !s9x_set(e->sys, &S9X_APPLIED_CLASS(o), d->driver) ||
            !s9x_set(e->sys, &S9X_APPLIED_INF(o), d->infpath) ||
            !s9x_set(e->sys, &S9X_APPLIED_SECTION(o), d->infsection))
            return 0;
        s9x_log(e->sys, "Bound by Windows from Setup's INF: ", d->path, 0);
    }
    }
    return !any || s9x_rec_ahead(e);
}

/* The name of Windows' own copy number n of an INF. */
static int copy_path(const struct s9x_eng *e, unsigned n, char *out, unsigned size)
{
    char name[] = "OEM000.INF";
    unsigned at = 3;
    if (n >= 100) name[at++] = (char)('0' + n / 100);
    if (n >= 10) name[at++] = (char)('0' + n / 10 % 10);
    name[at++] = (char)('0' + n % 10);
    s9x_copy(name + at, sizeof(name) - at, ".INF");
    return s9x_join(out, size, e->infdir, name);
}

static int inf_of(const struct s9x_obj *o, const char *id)
{
    unsigned long n = s9x_len(o->path);
    return (o->kind == S9X_OBJ_FILE || o->kind == S9X_OBJ_INF) && s9x_ieq(o->component, id) && n > 4 &&
           s9x_ieq(o->path + n - 4, ".INF");
}

static int is_copy(const struct s9x_eng *e, const char *path)
{
    char oem[S9X_PATH];
    unsigned n;
    for (n = 0; n < S9X_INF_COPIES; n++)
        if (copy_path(e, n, oem, sizeof(oem)) && s9x_ieq(oem, path)) return 1;
    return 0;
}

/* 1 for a copy of an earlier text of the touch pads' INF: one Windows made while
   the staged file waited for a restart to be replaced has a hash that no row holds
   any more. Its text differs from the staged one in the pads it names alone. */
static int earlier_text(struct s9x_eng *e, const char *id, const char *copy)
{
    const struct s9x_obj *o;
    char *a = 0, *b = 0;
    unsigned long n;
    int same = 0;

    if (!s9x_ieq(id, "touchpads")) return 0;
    for (o = e->rec.objs; o && !(inf_of(o, id) && !is_copy(e, o->path)); o = o->next) {}
    if (o && s9x_file_matches(e, o->path, o->sha) && s9x_read(e->sys, copy, &a, &n) == S9X_OK &&
        s9x_read(e->sys, o->path, &b, &n) == S9X_OK)
        same = s9x_inf_same(a, b, "RDCUTPAD");
    s9x_free(e->sys, a);
    s9x_free(e->sys, b);
    return same;
}

/* Windows 95 copies an INF the user names from a disk to INF\OEMn.INF, n the
   lowest number free, and binds from that copy: the first release asks so for
   a device plugged in after Setup ran. A copy that stays behind would bind the
   device to a driver that is gone. One whose bytes are all those of an INF
   that Setup placed for the component (Sha256; LiveSha256 can be the hash of
   somebody else's file) gets a row and goes with it. A row whose file has
   become another such copy is renewed; one whose file is anything else stays
   as it is, and the removal keeps the file. Called before an upgrade replaces
   the INF too: the older copy would match nothing later. A copy that cannot be
   read, or has a number above 255, is left. 0 when memory runs out or the
   record cannot be written. */
int s9x_adopt_copies(struct s9x_eng *e, const char *id)
{
    char path[S9X_PATH], hex[65];
    struct s9x_obj *o, *had;
    unsigned long size;
    unsigned n;
    int changed = 0;

    if (!s9x_ieq(id, "usb") && !s9x_ieq(id, "pads") && !s9x_ieq(id, "touchpads")) return 1;
    for (o = e->rec.objs; o && !inf_of(o, id); o = o->next) {}
    if (!o) return 1;
    for (n = 0; n < S9X_INF_COPIES; n++) {
        if (!copy_path(e, n, path, sizeof(path)) || e->sys->file_size(e->sys->ctx, path, &size) != S9X_OK ||
            !size || s9x_hash_file(e->sys, path, hex) != S9X_OK)
            continue;
        had = s9x_rec_find(&e->rec, S9X_OBJ_INF, path);
        if (had && had->sha && s9x_ieq(had->sha, hex)) continue;
        for (o = e->rec.objs; o && !(inf_of(o, id) && o->sha && s9x_ieq(o->sha, hex)); o = o->next) {}
        /* One in the record that has other bytes now was changed by somebody. */
        if (!o && (had || !earlier_text(e, id, path))) continue;
        o = had ? had : s9x_rec_add(e->sys, &e->rec, S9X_OBJ_INF, path);
        if (!o || !s9x_set(e->sys, &o->sha, hex) || !s9x_set(e->sys, &o->component, id)) return 0;
        changed = 1;
    }
    return !changed || s9x_rec_ahead(e);
}

/* A device whose class key names one of the component's drivers would lose
   it with the file, whichever INF bound it. Each is named. */
static int driver_users(struct s9x_eng *e, const char *id, const struct s9x_devs *devs)
{
    const struct s9x_obj *o;
    unsigned i;
    int n = 0;
    for (i = 0; i < devs->count; i++) {
        const struct s9x_dev *d = &devs->v[i];
        if (!d->ntmpdriver || !d->devloader ||
            (!s9x_ieq(d->devloader, "*ntkern") && !s9x_ieq(d->devloader, "*WDMKIT")))
            continue;
        for (o = e->rec.objs; o; o = o->next)
            if (o->kind == S9X_OBJ_FILE && s9x_ieq(o->component, id) &&
                s9x_ieq(s9x_base(o->path), s9x_base(d->ntmpdriver)))
                break;
        if (!o) continue;
        still_used(e, d->path);
        n++;
    }
    return n;
}

/* The ids an INF names; none when it is not there. */
static int ids_in(struct s9x_eng *e, const char *path, struct s9x_idlist *ids)
{
    char *text;
    unsigned long len;
    int rc = s9x_read(e->sys, path, &text, &len), ok;
    ids->id = 0;
    ids->count = 0;
    if (rc != S9X_OK) return rc == S9X_ABSENT;
    ok = s9x_inf_models(e->sys, text, 0, ids) == S9X_OK;
    s9x_free(e->sys, text);
    return ok;
}

static int names(const struct s9x_idlist *ids, const char *id)
{
    unsigned i;
    for (i = 0; i < ids->count; i++)
        if (s9x_ieq(ids->id[i], id)) return 1;
    return 0;
}

/* Windows 95's copies of an earlier text of the touch pads' INF: one that names
   a pad the staged INF does not name any more goes. A pad bound from it keeps
   its driver, which its class key names. Only copies in the record, unchanged. */
int s9x_stale_copies(struct s9x_eng *e, const char *staged)
{
    struct s9x_idlist now, old;
    struct s9x_obj *o, *next;
    unsigned i;
    int ok = ids_in(e, staged, &now);

    for (o = e->rec.objs; ok && o; o = next) {
        next = o->next;
        if (o->kind != S9X_OBJ_INF || !s9x_ieq(o->component, "touchpads") || !is_copy(e, o->path) ||
            !s9x_file_matches(e, o->path, o->sha))
            continue;
        ok = ids_in(e, o->path, &old);
        for (i = 0; ok && i < old.count && names(&now, old.id[i]); i++) {}
        if (ok && i < old.count) {
            unsigned long size;
            ok = s9x_undo_file(e, o->path) && s9x_delete_or_defer(e, o->path);
            /* One held open goes at the next start, and stays known until then. */
            if (ok && e->sys->file_size(e->sys->ctx, o->path, &size) == S9X_ABSENT) s9x_rec_drop(e->sys, &e->rec, o);
        }
        s9x_idlist_free(e->sys, &old);
    }
    s9x_idlist_free(e->sys, &now);
    return ok && s9x_rec_ahead(e);
}

/* 1 when neither the staged INF nor a copy Windows made of it names the pad. One
   that is held open still does; a copy that somebody changed is theirs. */
static int pad_unnamed(struct s9x_eng *e, const char *staged, const char *id)
{
    const struct s9x_obj *o;
    struct s9x_idlist ids;
    int ok = ids_in(e, staged, &ids) && !names(&ids, id);

    s9x_idlist_free(e->sys, &ids);
    for (o = e->rec.objs; ok && o; o = o->next) {
        if (o->kind != S9X_OBJ_INF || !s9x_ieq(o->component, "touchpads") || !is_copy(e, o->path) ||
            !s9x_file_matches(e, o->path, o->sha))
            continue;
        ok = ids_in(e, o->path, &ids) && !names(&ids, id);
        s9x_idlist_free(e->sys, &ids);
    }
    return ok;
}

/* Before the touch pads of a component go back: the staged INF names none of them
   any more, or Windows would give one it finds anew this driver, whose file goes
   next. 1 done, or nothing to do; -1 Windows holds the INF open, so they wait. A
   stopped job's row still needs the INF it was written from, and an INF that
   somebody changed stays as it is. */
static int unname_all(struct s9x_eng *e, const struct s9x_devs *devs)
{
    char staged[S9X_PATH], pkg[S9X_PATH], id[S9X_MAX_NAME];
    const struct s9x_obj *o;
    unsigned long size;
    unsigned i;
    int here = 0, rc, wait = 0;

    for (o = e->rec.objs; o; o = o->next) {
        if (o->kind != S9X_OBJ_DEVICE || !s9x_ieq(o->component, "touchpads")) continue;
        if (job_row(o)) return 1;
        for (i = 0; i < devs->count; i++)
            if (devs->v[i].present && s9x_ieq(devs->v[i].path, o->path)) here = 1;
    }
    if (!here || !s9x_join(pkg, sizeof(pkg), e->pkgdir, S9X_TPAD_INF) ||
        e->sys->file_size(e->sys->ctx, pkg, &size) != S9X_OK || !size)
        return 1;
    rc = s9x_stage_pads(e, 0, devs, "", staged, sizeof(staged));
    if (rc < 0) return 1;
    if (!rc || !s9x_stale_copies(e, staged)) return 0;
    for (o = e->rec.objs; o; o = o->next) {
        if (o->kind != S9X_OBJ_DEVICE || !s9x_ieq(o->component, "touchpads") ||
            !s9x_pad_id(o->path, id, sizeof(id)) || pad_unnamed(e, staged, id))
            continue;
        still_to_do(e, "Could not hand back: ", o->path);
        wait = 1;
    }
    return wait ? -1 : 1;
}

/* One component's devices, then its files; settled and foreign objects
   leave the record. 1 done, 0 failed, -1 work left for later. */
int s9x_remove_component(struct s9x_eng *e, const char *id)
{
    struct s9x_obj *o, *next;
    struct s9x_devs devs;
    int failed = 0, later = 0, r;
    unsigned round;

    /* Read now: a device can have come since the plan was made. */
    if (s9x_devs_read(e->sys, &e->ps2_ids, &devs) != S9X_OK) return 0;
    r = s9x_adopt_copies(e, id) && s9x_adopt_later(e, id, &devs);
    if (r && s9x_ieq(id, "touchpads")) r = unname_all(e, &devs);
    s9x_devs_free(e->sys, &devs);
    if (r <= 0) return r;
    for (o = e->rec.objs; o && !e->helper_pending; o = next) {
        next = o->next;
        if (o->kind != S9X_OBJ_DEVICE || !s9x_ieq(o->component, id)) continue;
        r = s9x_device_handback(e, o);
        if (r > 0) s9x_rec_drop(e->sys, &e->rec, o);
        else if (r == 0) failed = 1;
        else later = 1;
    }
    /* A device still bound needs its INF and driver file for the retry. */
    if (failed) return 0;
    if (later) return -1;
    if (e->helper_pending) return 0;
    /* The devices once more, for one that came meanwhile, or that another INF
       gave the same driver file: before Windows' copies of the INF go, before
       the INF that Setup staged, and after it, when no further device can come
       to the driver. Then the driver files: a stop never leaves an INF that
       names a driver which is gone. */
    for (round = 0; round < 3; round++) {
        if (s9x_devs_read(e->sys, &e->ps2_ids, &devs) != S9X_OK) return 0;
        r = driver_users(e, id, &devs);
        s9x_devs_free(e->sys, &devs);
        if (r) return -1;
#ifdef S9X_FAMILY_95
        /* Nothing names RDCUPAD.VXD when it goes. */
        if (round == 1 && !s9x_joy_remove(e, id)) return 0;
#endif
        for (o = e->rec.objs; o; o = next) {
            next = o->next;
            if (o->kind != (round ? S9X_OBJ_FILE : S9X_OBJ_INF) || !s9x_ieq(o->component, id) ||
                (round == 1 && !inf_of(o, id)))
                continue;
            if (s9x_remove_owned_file(e, o) == S9X_REM_FAILED) {
                failed = 1;
                continue;
            }
            if (o->pnf) s9x_name(e, "Kept (not checked): ", o->pnf);
            s9x_file_done(e, o);
        }
        /* An INF that stays can bring one still. */
        if (failed) return 0;
    }
    return 1;
}

int s9x_remove_i2c(struct s9x_eng *e)
{
    struct s9x_obj *o, *next;
    int own = s9x_platform_owner(e), r;

    if (own < 0) {
        still_to_do(e, "Left as it is (the platform's Setup record cannot be read): ",
                    "I2C bus driver");
        return -1;
    }
    if (own > 0) {
        for (o = e->rec.objs; o; o = next) {
            next = o->next;
            if (s9x_ieq(o->component, "i2c")) {
                s9x_name(e, "Left to the platform's Setup: ", o->path);
                s9x_file_done(e, o);
            }
        }
        return 1;
    }
    r = s9x_remove_component(e, "i2c");
    return r > 0 ? 1 : r;
}

/* ---- PS/2 pairs ---- */

static char *text_dup(struct s9x_eng *e, struct rdchup_text t)
{
    return t.data ? s9x_dupn(e->sys, t.data, t.length) : 0;
}

/* Read live, not from the planning snapshot: 1 in use, 0 free, -1 the
   Enum branch could not be read (every caller takes that as in use). */
static int class_in_use(struct s9x_eng *e, const char *cls, const char *except)
{
    int in_use;
    if (s9x_class_in_use(e->sys, cls, except, &in_use) != S9X_OK) return -1;
    return in_use;
}

int s9x_fresh_class(struct s9x_eng *e, char *out, unsigned size,
                    const char *const *reserved, unsigned reserved_count,
                    const char *instance)
{
    unsigned n, i;
    char key[S9X_PATH], own[S9X_PATH];
    /* The instance's own live key is free for it when no other node names
       it: restore_ps2 empties it before the import. */
    own[0] = 0;
    if (!instance || !s9x_join(key, sizeof(key), S9X_ENUM, instance) ||
        s9x_reg_string(e->sys, key, "Driver", own, sizeof(own)) != S9X_OK)
        own[0] = 0;
    for (n = 0; n < 10000; n++) {
        char name[16];
        int skip = 0;
        name[0] = 'M';
        name[1] = 'o';
        name[2] = 'u';
        name[3] = 's';
        name[4] = 'e';
        name[5] = '\\';
        name[6] = (char)('0' + n / 1000);
        name[7] = (char)('0' + n / 100 % 10);
        name[8] = (char)('0' + n / 10 % 10);
        name[9] = (char)('0' + n % 10);
        name[10] = 0;
        for (i = 0; i < reserved_count; i++)
            if (reserved[i] && s9x_ieq(reserved[i], name)) skip = 1;
        /* The instance's own reference is the one being replaced. */
        if (skip || class_in_use(e, name, instance) != 0) continue;
        if (!s9x_join(key, sizeof(key), S9X_CLASS, name) ||
            (s9x_key_exists(e->sys, key) && !s9x_ieq(name, own)))
            continue;
        return s9x_copy(out, size, name);
    }
    return 0;
}

static int sub_key(char *out, unsigned size, const char *base, const char *name,
                   struct rdchup_text rel)
{
    unsigned long n;
    if (!s9x_join(out, size, base, name)) return 0;
    n = s9x_len(out);
    if (n + 1 + rel.length + 1 > size) return 0;
    out[n] = '\\';
    s9x_mcopy(out + n + 1, rel.data, rel.length);
    out[n + 1 + rel.length] = 0;
    return 1;
}

int s9x_import_pair(struct s9x_eng *e, const struct rdchup_ps2_restore *r, const char *dest)
{
    struct s9x_span sec;
    struct rdchup_ps2_subkey sk;
    char cls[S9X_PATH], key[S9X_PATH];
    unsigned off = 0;

    if (!s9x_join(cls, sizeof(cls), S9X_CLASS, dest)) return 0;
    /* Just before the import: no other instance uses the destination, then
       the binding values the saved section omits go (rdchup.h). */
    if (class_in_use(e, dest, r->instance) != 0) {
        s9x_name(e, "Class key now in use by another device: ", dest);
        return 0;
    }
    if (!s9x_undo_tree(e, cls) || !delete_values(e, cls, r->destination_class_values)) return 0;
    sec.p = r->enum_section.data;
    sec.n = r->enum_section.length;
    if (s9x_reg_import_section(e->sys, sec, 0, dest) != S9X_OK) return 0;
    sec.p = r->class_section.data;
    sec.n = r->class_section.length;
    if (s9x_reg_import_section(e->sys, sec, cls, 0) != S9X_OK) return 0;
    while (rdchup_ps2_next_subkey(r, &off, &sk)) {
        if (sk.in_class) {
            if (!sub_key(key, sizeof(key), S9X_CLASS, dest, sk.relative)) return 0;
        } else if (!sub_key(key, sizeof(key), S9X_ENUM, r->instance, sk.relative)) {
            return 0;
        }
        sec.p = sk.section.data;
        sec.n = sk.section.length;
        if (s9x_reg_import_section(e->sys, sec, key, 0) != S9X_OK) return 0;
    }
    return 1;
}

static int key_empty(struct s9x_eng *e, const char *key)
{
    struct s9x_tree t;
    int empty;
    if (s9x_tree_capture(e->sys, S9X_HKLM, key, &t) != S9X_OK) return 0;
    empty = t.present && t.keys && !t.keys->next && !t.keys->values;
    s9x_tree_free(e->sys, &t);
    return empty;
}

static int owned_now(struct s9x_eng *e, const char *path, struct s9x_dev *d)
{
    if (s9x_dev_reread(e->sys, path, d) != S9X_OK) return -1;
    if (d->devloader && s9x_ieq(s9x_base(d->devloader), OWN_LOADER)) return 1;
    s9x_name(e, "Kept (no longer bound to RDCHID.VXD): ", path);
    return 0;
}

static int restore_ps2(struct s9x_eng *e)
{
    const struct rdchup_plan *p = e->plan;
    char *dest[RDCHUP_MAX_PS2];
    int owned[RDCHUP_MAX_PS2];
    const char *reserved[RDCHUP_MAX_PS2 * 2];
    unsigned i, nres = 0;
    int ok = 1;

    for (i = 0; i < p->ps2_count; i++) {
        dest[i] = 0;
        owned[i] = 0;
    }
    for (i = 0; ok && i < p->ps2_count; i++) {
        struct s9x_dev d;
        int own = owned_now(e, p->ps2[i].instance, &d);
        if (own < 0) ok = 0;
        else owned[i] = own;
        if (own >= 0) s9x_dev_free(e->sys, &d);
    }
    for (i = 0; ok && i < p->ps2_count; i++)
        if (!p->ps2[i].allocate_class) {
            dest[i] = text_dup(e, p->ps2[i].class_key);
            if (!dest[i]) ok = 0;
            reserved[nres++] = dest[i];
        }
    /* Fresh destinations are reserved before anything changes, so a
       failure to find one leaves the system as it was (record 0033 8). */
    for (i = 0; ok && i < p->ps2_count; i++) {
        char fresh[S9X_PATH];
        if (!owned[i] || dest[i]) continue;
        ok = s9x_fresh_class(e, fresh, sizeof(fresh), reserved, nres, p->ps2[i].instance) &&
             (dest[i] = s9x_dup(e->sys, fresh)) != 0;
        if (ok) reserved[nres++] = dest[i];
    }
    /* The live cleanup of every pair first (rdchup.h). */
    for (i = 0; ok && i < p->ps2_count; i++) {
        const struct rdchup_ps2_restore *r = &p->ps2[i];
        struct s9x_dev d;
        char key[S9X_PATH];
        int own;
        if (!owned[i]) continue;
        own = owned_now(e, r->instance, &d);
        if (own <= 0) {
            if (own == 0) s9x_dev_free(e->sys, &d);
            ok = 0;
            break;
        }
        ok = journal_dev(e, r->instance, d.driver) &&
             s9x_join(key, sizeof(key), S9X_ENUM, r->instance) &&
             delete_values(e, key, r->deletes.enum_values);
        if (ok && r->replace_enum_subkey) {
            char sub[S9X_PATH];
            int rc;
            ok = s9x_join(sub, sizeof(sub), key, r->replace_enum_subkey);
            rc = ok ? e->sys->reg_delete_tree(e->sys->ctx, sub) : S9X_FAIL;
            ok = rc == S9X_OK || rc == S9X_ABSENT;
        }
        if (ok && d.driver && (!s9x_ieq(dest[i], d.driver) || r->allocate_class)) {
            /* Read live just before the cleanup: a key another node names
               now (or an Enum branch that cannot be read) is left whole. */
            if (class_in_use(e, d.driver, r->instance) != 0) {
                s9x_name(e, "Kept (class key now in use by another device): ", d.driver);
            } else {
                ok = s9x_join(key, sizeof(key), S9X_CLASS, d.driver) &&
                     delete_values(e, key, r->deletes.class_values);
                /* The live key held only RDCHID's binding and the pair goes
                   elsewhere: it goes, so no orphan RDCHID.VXD binding stays
                   and a fresh key can take its place. */
                if (ok && (r->allocate_class || (r->deletes.class_values[0] && key_empty(e, key))))
                    ok = e->sys->reg_delete_tree(e->sys->ctx, key) == S9X_OK;
            }
        }
        e->out.changed = e->owed = 1;
        s9x_dev_free(e->sys, &d);
    }
    for (i = 0; ok && i < p->ps2_count; i++) {
        if (!owned[i]) continue;
        ok = s9x_import_pair(e, &p->ps2[i], dest[i]);
        if (!ok) s9x_name(e, "Could not restore the PS/2 device: ", p->ps2[i].instance);
    }
    for (i = 0; i < p->ps2_count; i++) s9x_free(e->sys, dest[i]);
    return ok;
}

/* The binding's values out of a class key no node names any more, DevLoader,
   the first of them, last: a stopped removal's next one knows the key by it.
   One left with nothing in it was the binding's own. */
static int clear_class(struct s9x_eng *e, const char *driver, const char *const *values)
{
    char cls[S9X_PATH];
    unsigned n;
    if (!values[0]) return 1;
    if (!s9x_join(cls, sizeof(cls), S9X_CLASS, driver)) return 0;
    for (n = 0; values[n]; n++) {}
    while (n--) {
        int rc = e->sys->reg_delete_value(e->sys->ctx, cls, values[n]);
        if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    }
    return !key_empty(e, cls) || e->sys->reg_delete_tree(e->sys->ctx, cls) == S9X_OK;
}

/* The INF a node names is the file at path, under its own name or a copy of
   Windows' (OEMn.INF). */
static int same_inf(struct s9x_eng *e, const char *name, const char *path)
{
    char live[S9X_PATH], a[65], b[65];
    if (s9x_ieq(s9x_base(name), s9x_base(path))) return 1;
    return s9x_find_inf(e, name, live, sizeof(live)) == 1 &&
           s9x_hash_file(e->sys, live, a) == S9X_OK && s9x_hash_file(e->sys, path, b) == S9X_OK &&
           s9x_ieq(a, b);
}

/* The write-ahead row says the job may have run; the loader, the INF's name
   or both are not there, and what is there is ours. */
int s9x_bind_was_cut(struct s9x_eng *e, const struct s9x_dev *d)
{
    const struct s9x_obj *o = s9x_rec_find(&e->rec, S9X_OBJ_DEVICE, d->path);
    char inf[S9X_PATH];
    int loader = d->devloader && *d->devloader, named = d->infpath && *d->infpath;
    return o && o->planner && job_row(o) && d->driver && !(loader && named) &&
           (!loader || s9x_ieq(s9x_base(d->devloader), OWN_LOADER)) &&
           (!named || (s9x_join(inf, sizeof(inf), e->pkgdir, "RDCSMBD.INF") && same_inf(e, d->infpath, inf)));
}

/* The controller has its saved bound original, whole. A saved binding
   without a loader takes the one its INF gives. */
static int bound_as(struct s9x_eng *e, const struct s9x_dev *d,
                    const struct rdchup_smbus_binding *b, const char *section)
{
    char inf[S9X_PATH];
    if (!d->infpath || (section && !s9x_str_eq_null(d->infsection, section)) ||
        (d->devloader && s9x_ieq(s9x_base(d->devloader), OWN_LOADER)) ||
        (b->driver && !(d->devloader && s9x_ieq(s9x_base(d->devloader), s9x_base(b->driver)))))
        return 0;
    return s9x_ieq(s9x_base(d->infpath), s9x_base(b->inf)) ||
           (s9x_find_inf(e, b->inf, inf, sizeof(inf)) == 1 && same_inf(e, d->infpath, inf));
}

/* A loader or INF that neither the job for the saved original nor the
   removal before it wrote, or another section of that INF: someone else's
   driver. */
static int another_on(struct s9x_eng *e, const struct s9x_dev *d,
                      const struct rdchup_smbus_binding *b, const char *section)
{
    char inf[S9X_PATH], ours[S9X_PATH];
    if (b->driver && d->devloader && !s9x_ieq(s9x_base(d->devloader), OWN_LOADER) &&
        !s9x_ieq(s9x_base(d->devloader), s9x_base(b->driver)))
        return 1;
    /* A driver names its INF: a loader alone is a binding written in part. */
    if (!d->infpath || !*d->infpath) return 0;
    /* Under its own INF only: a clearing cut short leaves our section name
       behind the INF's. */
    if (s9x_ieq(s9x_base(d->infpath), s9x_base(b->inf)) ||
        (s9x_find_inf(e, b->inf, inf, sizeof(inf)) == 1 && same_inf(e, d->infpath, inf)))
        return section && d->infsection && *d->infsection && !s9x_ieq(d->infsection, section);
    return !s9x_ieq(s9x_base(d->infpath), "RDCSMBD.INF") &&
           !(s9x_join(ours, sizeof(ours), e->pkgdir, "RDCSMBD.INF") && same_inf(e, d->infpath, ours));
}

/* The controller, read again after the job, has the original: a job's
   "installed" alone is not the registry. */
static int took_original(struct s9x_eng *e, const char *path,
                         const struct rdchup_smbus_binding *b, const char *section)
{
    struct s9x_dev d;
    int ok;
    if (s9x_dev_reread(e->sys, path, &d) != S9X_OK) return 0;
    ok = d.driver && bound_as(e, &d, b, section);
    s9x_dev_free(e->sys, &d);
    return ok;
}

/* The hand-back of a controller is seen done. */
static int unmark(struct s9x_eng *e, const char *key)
{
    int rc = e->sys->reg_delete_value(e->sys->ctx, key, RDCHUP_HANDBACK);
    if (rc == S9X_OK || rc == S9X_ABSENT) return 1;
    s9x_name(e, "Could not write: ", key);
    return 0;
}

/* The job asks for the saved SMBus driver to take over at the restart, which
   the removal asks for (record 0033 section 8). */
#define SMBUS_BACK_FLAGS (S9X_JOB_QUIET | S9X_JOB_RESTART)

/* The class key's value is the one Setup read back, or gone. */
static int still_said(struct s9x_eng *e, const char *key, const char *value, const char *was)
{
    char v[S9X_PATH];
    int rc = s9x_reg_string(e->sys, key, value, v, sizeof(v));
    return rc == S9X_ABSENT || (rc == S9X_OK && was && s9x_ieq(v, was));
}

/* A stopped removal took a controller off its class key and left the key. */
static int drop_left_class(struct s9x_eng *e)
{
    static const char *const values[] = { "DevLoader", "DriverDesc", "InfPath", "InfSection", "ProviderName",
                                          "DriverDate", "MatchingDeviceId", 0 };
    const struct s9x_obj *o;
    char key[S9X_PATH], v[S9X_PATH];
    for (o = e->rec.objs; o; o = o->next) {
        if (o->kind != S9X_OBJ_DEVICE || !o->planner || !o->inf || !s9x_ieq(s9x_base(o->inf), "RDCSMBD.INF") ||
            !S9X_APPLIED_CLASS(o) || !s9x_join(key, sizeof(key), S9X_ENUM, o->path) ||
            s9x_reg_string(e->sys, key, "Driver", v, sizeof(v)) != S9X_ABSENT ||
            !s9x_join(key, sizeof(key), S9X_CLASS, S9X_APPLIED_CLASS(o)) ||
            (!key_empty(e, key) && (s9x_reg_string(e->sys, key, "DevLoader", v, sizeof(v)) != S9X_OK ||
                                    !s9x_ieq(s9x_base(v), OWN_LOADER))) ||
            !still_said(e, key, "InfPath", S9X_APPLIED_INF(o)) ||
            !still_said(e, key, "InfSection", S9X_APPLIED_SECTION(o)) ||
            class_in_use(e, S9X_APPLIED_CLASS(o), o->path))
            continue;
        if (!s9x_undo_tree(e, key) || !clear_class(e, S9X_APPLIED_CLASS(o), values)) return 0;
        e->out.changed = 1;
    }
    return 1;
}

/* 1 done, 0 failed, -1 a controller keeps its binding until its saved
   original can be bound (the helper did not run): nothing of it changed,
   and the remover, the record and the originals stay. */
static int restore_smbus(struct s9x_eng *e)
{
    const struct rdchup_plan *p = e->plan;
    unsigned i, j;
    int held = 0;

    if (!drop_left_class(e)) return 0;
    for (i = 0; i < p->smbus_count; i++) {
        const struct rdchup_smbus_binding *b = &p->smbus[i];
        const struct rdchup_smbus_target *t = &p->smbus_targets[i];
        struct s9x_dev d;
        struct s9x_jobguard g;
        char key[S9X_PATH], inf[S9X_PATH], mark[8];
        const char *section = 0, *const *ours = p->smbus_delete[i].enum_values;
        int own, ok, rebind, back, shared, marked = S9X_ABSENT;
        unsigned n;

        if (s9x_dev_reread(e->sys, t->instance, &d) != S9X_OK) return 0;
        own = (d.devloader && s9x_ieq(s9x_base(d.devloader), OWN_LOADER)) || s9x_bind_was_cut(e, &d);
        /* A stopped removal cleared it and its saved original is not bound
           yet: that is still to do. */
        if (!s9x_join(key, sizeof(key), S9X_ENUM, t->instance)) {
            s9x_dev_free(e->sys, &d);
            return 0;
        }
        /* One marked by a stopped removal still waits for its original. */
        if (!own && b->state == RDCHUP_SMBUS_BOUND)
            marked = s9x_reg_string(e->sys, key, RDCHUP_HANDBACK, mark, sizeof(mark));
        if (marked != S9X_OK && marked != S9X_ABSENT) {
            s9x_name(e, "Could not read: ", key);
            s9x_dev_free(e->sys, &d);
            return 0;
        }
        if (!own && marked != S9X_OK) {
            s9x_name(e, "Kept (no longer bound to RDCHID.VXD): ", t->instance);
            s9x_dev_free(e->sys, &d);
            continue;
        }
        /* The plan cleans the class key it read; a node that names another
           one now is not the binding the plan describes. */
        if (t->live_class && !s9x_str_eq_null(d.driver, t->live_class)) {
            s9x_name(e, "Changed since it was read: ", t->instance);
            s9x_dev_free(e->sys, &d);
            return 0;
        }
        for (j = 0; j < e->smbus_count; j++)
            if (e->smbus[j].instance && s9x_ieq(e->smbus[j].instance, t->instance))
                section = e->smbus_sections[j];
        rebind = b->state == RDCHUP_SMBUS_BOUND ? s9x_find_inf(e, b->inf, inf, sizeof(inf)) : 0;
        if (rebind < 0) {
            still_to_do(e, "Not handed back yet (the INF of its original driver cannot be read): ",
                        t->instance);
            held = 1;
            s9x_dev_free(e->sys, &d);
            continue;
        }
        /* The stop came after the original was bound, another driver was put
           on since, or the INF is gone: what the controller has is left. */
        back = marked == S9X_OK && rebind && bound_as(e, &d, b, section);
        if (marked == S9X_OK && (!rebind || back || another_on(e, &d, b, section))) {
            /* Bound by the stopped run: it takes over at the restart. */
            if (back) e->out.changed = e->owed = 1;
            s9x_dev_free(e->sys, &d);
            if (!unmark(e, key)) return 0;
            continue;
        }
        if (rebind && !e->helper_ok) {
            s9x_buf_str(&e->manual, "  ");
            s9x_buf_str(&e->manual, t->instance);
            s9x_buf_str(&e->manual, ": its original driver could not be bound now; run ");
            s9x_buf_str(&e->manual, e->instdir);
            s9x_buf_str(&e->manual, "\\SETUP.EXE /uninstall again, or in Device Manager choose Update Driver, Have "
                                    "Disk and give the folder of ");
            s9x_buf_line(&e->manual, inf);
            e->out.pending = 1;
            held = 1;
            s9x_dev_free(e->sys, &d);
            continue;
        }
        ok = journal_dev(e, t->instance, d.driver) &&
             (!rebind || (s9x_reg_set_string(e->sys, key, RDCHUP_HANDBACK, "1") == S9X_OK &&
                          /* on the disk before anything is cleared; a cache that
                             cannot be written is as for every other change */
                          e->sys->reg_flush(e->sys->ctx) == S9X_OK &&
                          (!e->sys->disk_flush || (e->sys->disk_flush(e->sys->ctx), 1))));
        /* The name and class are written over Setup's, never deleted: the
           device installer, the job below too, does not find a node without
           them. Driver goes last, so that a stopped removal still knows the
           controller as Setup's until its node is whole. */
        ok = ok && s9x_smbus_describe(e, t->instance, 1);
        for (n = 0; ours[n]; n++) {}
        while (ok && n--) {
            int rc = s9x_smbus_is_look(ours[n]) ? S9X_ABSENT : e->sys->reg_delete_value(e->sys->ctx, key, ours[n]);
            ok = rc == S9X_OK || rc == S9X_ABSENT;
        }
        /* Another node names the key now: it is that one's too and stays
           whole, and this node gets a fresh one. */
        shared = ok && d.driver ? class_in_use(e, d.driver, t->instance) : 1;
        ok = ok && shared >= 0;
        if (ok && !shared) ok = clear_class(e, d.driver, p->smbus_delete[i].class_values);
        if (ok && rebind) ok = s9x_guard_begin(e, &g, d.driver, inf);
        s9x_dev_free(e->sys, &d);
        if (!ok) return 0;
        e->out.changed = e->owed = 1;
        if (rebind) {
            struct s9x_jobres r;
            int restart = 0, rc;
            if (!s9x_rec_ahead(e)) {
                s9x_guard_free(e, &g);
                return 0;
            }
            rc = s9x_helper_job(e, "install", t->instance, inf, section, SMBUS_BACK_FLAGS, &r);
            if (rc == S9X_PENDING) {
                s9x_guard_free(e, &g);
                return 0;
            }
            s9x_guard_settle(e, &g, t->instance);
            s9x_guard_commit(e, &g);
            /* A controller that is not there (another board, a BIOS setting)
               keeps no binding: Windows detects it when it is back. */
            ok = !g.overflow && rc == S9X_OK &&
                 ((s9x_ieq(r.verdict, "not-present") && s9x_dev_present(e->sys, t->instance) == 0) ||
                  (s9x_job_installed(&r, &restart) && took_original(e, t->instance, b, section)));
            s9x_guard_free(e, &g);
            if (!ok) {
                s9x_name(e, "Could not restore the SMBus controller: ", t->instance);
                return 0;
            }
            if (!unmark(e, key)) return 0;
        }
        /* With the saved INF gone the cleared binding is redetected. */
    }
    return held ? -1 : 1;
}

/* The I2C bus files' copies go with their own component, after the check
   whether the platform's Setup owns them. only: one component's. */
static int retire_inf_copies(struct s9x_eng *e, const char *only)
{
    struct s9x_obj *o, *next;
    for (o = e->rec.objs; o; o = next) {
        char live[65];
        int rc;
        next = o->next;
        if (o->kind != S9X_OBJ_INF || s9x_ieq(o->component, "i2c") ||
            (only && !s9x_ieq(o->component, only)))
            continue;
        rc = s9x_hash_file(e->sys, o->path, live);
        if (rc == S9X_OK && !(o->sha && s9x_ieq(live, o->sha))) {
            s9x_name(e, "Kept (changed since Windows copied it): ", o->path);
        } else if (rc == S9X_OK) {
            if (!s9x_undo_file(e, o->path) || !s9x_delete_or_defer(e, o->path)) return 0;
            e->out.changed = 1;
        } else if (rc != S9X_ABSENT) {
            s9x_name(e, "Could not read: ", o->path);
            return 0;
        }
        if (o->pnf) s9x_name(e, "Kept (not checked): ", o->pnf);
        s9x_file_done(e, o);
    }
    return 1;
}

static int remove_listed_files(struct s9x_eng *e, const char *const *files)
{
    unsigned i;
    char path[S9X_PATH];
    for (i = 0; files && files[i]; i++) {
        struct s9x_obj *o;
        unsigned long sz;
        if (!s9x_join(path, sizeof(path), e->env->sysdir, files[i])) return 0;
        o = s9x_rec_find(&e->rec, S9X_OBJ_FILE, path);
        if (!o) {
            /* An empty one is Setup's own, back after a power cut. */
            if (e->sys->file_size(e->sys->ctx, path, &sz) != S9X_OK) continue;
            if (sz) {
                /* In use at an earlier removal, it goes at the restart. */
                if (s9x_wininit_has(e, "NUL", path) != 1)
                    s9x_name(e, "Kept (not placed by Setup): ", path);
            } else if (!s9x_undo_file(e, path) || !s9x_delete_or_defer(e, path))
                return 0;
            continue;
        }
        /* A changed file stays and is named; one still Setup's that could
           not be handled keeps its row and fails the step. */
        if (s9x_remove_owned_file(e, o) == S9X_REM_FAILED) return 0;
        s9x_file_done(e, o);
    }
    return 1;
}

/* One of Setup's published sets: an interrupted save is settled first,
   so no .NEW or .OLD generation is left to read as the set later. */
static int delete_published(struct s9x_eng *e, const char *name)
{
    char path[S9X_PATH];
    return s9x_join(path, sizeof(path), e->instdir, name) && s9x_safe_settle(e->sys, path) &&
           s9x_undo_file(e, path) && s9x_delete_or_defer(e, path);
}

/* Live devices still bound to RDCHID.VXD, each named; -1 unreadable. */
static int vxd_users(struct s9x_eng *e)
{
    struct s9x_devs devs;
    unsigned i;
    int n = 0;

    devs.v = 0;
    devs.count = 0;
    if (s9x_devs_read(e->sys, &e->ps2_ids, &devs) != S9X_OK) {
        s9x_devs_free(e->sys, &devs);
        return -1;
    }
    for (i = 0; i < devs.count; i++) {
        if (!devs.v[i].devloader || !s9x_ieq(s9x_base(devs.v[i].devloader), "RDCHID.VXD")) continue;
        still_used(e, devs.v[i].path);
        n++;
    }
    s9x_devs_free(e->sys, &devs);
    return n;
}

static int drop_key(struct s9x_eng *e, const char *key)
{
    int rc;
    if (!key) return 1;
    if (!s9x_undo_tree(e, key)) return 0;
    rc = e->sys->reg_delete_tree(e->sys->ctx, key);
    return rc == S9X_OK || rc == S9X_ABSENT;
}

/* The driver's registration, its files and its Diagnostics, once no
   device uses it: 1 done, 0 failed, -1 a device still does. The settings
   Setup changed for a kind left out come back with it. */
static int driver_out(struct s9x_eng *e, const char *const *files, const char *only)
{
    const struct rdchup_plan *p = e->plan;
    /* A device this removal does not know came to use the driver (its
       class key was shared, or the user bound it): without RDCHID.VXD it
       would stop at the next start. */
    int rc = vxd_users(e);
    if (rc) return rc < 0 ? 0 : -1;
    if (!retire_inf_copies(e, only) || !s9x_exclusions(e, 0, 0) || !drop_key(e, p->remove_vxd_key) ||
        !remove_listed_files(e, files) || !drop_key(e, p->remove_diagnostics_key))
        return 0;
    /* With /purge its settings too, and the RDC key the INFs created when
       nothing else is in it. */
    return !p->remove_settings_key ||
           (drop_key(e, p->remove_settings_key) &&
            (!key_empty(e, "Software\\RDC") || drop_key(e, "Software\\RDC")));
}

static void drop_planner_rows(struct s9x_eng *e, const char *inf)
{
    struct s9x_obj *o, *next;
    for (o = e->rec.objs; o; o = next) {
        next = o->next;
        if (o->kind == S9X_OBJ_DEVICE && o->planner && o->inf && s9x_ieq(s9x_base(o->inf), inf))
            s9x_rec_drop(e->sys, &e->rec, o);
    }
}

/* The pointing parts no selected kind needs (e->retire), by the removal's
   own steps in the removal's order. The first originals stay saved for
   the kinds to come back or for the removal (record 0033 section 6.4).
   1 done, 0 failed, -1 a controller keeps the driver until its original
   can be bound, or another device uses it. */
int s9x_retire_pointing(struct s9x_eng *e)
{
    const char *files[3];
    unsigned n = 0;
    int rc, held = 0;

    if (!s9x_plan_retire(e) || e->plan_result != RDCHUP_OK) return 0;
    if ((e->retire & S9X_P_MOUSE) && !s9x_apply_ini_edits(e, 0, 1)) return 0;
    if ((e->retire & S9X_P_WHEEL) && !s9x_apply_win_ini(e)) return 0;
    if (e->retire & S9X_P_PS2) {
        if (!restore_ps2(e)) return 0;
        drop_planner_rows(e, "RDCMOU.INF");
    }
    if (e->retire & S9X_P_SMBUS) {
        rc = restore_smbus(e);
        if (!rc) return 0;
        if (rc > 0) drop_planner_rows(e, "RDCSMBD.INF");
        else held = 1;
    }
    if (!s9x_rec_ahead(e)) return 0;
    if (e->retire & S9X_P_MOUSE) files[n++] = "RDCMOU.DRV";
    if (e->retire & S9X_P_WHEEL) files[n++] = "RDCWHL.EXE";
    files[n] = 0;
    if (!remove_listed_files(e, files)) return 0;
    if ((e->retire & S9X_P_VXD) && !held) {
        files[0] = "RDCHID.VXD";
        files[1] = 0;
        rc = driver_out(e, files, "pointing");
        if (!rc) return 0;
        if (rc < 0) held = 1;
    }
    e->out.changed = 1;
    e->out.restart = 1;
    return held ? -1 : 1;
}

/* 1 done, 0 failed, -1 held: a controller keeps RDCHID.VXD until its
   original can be bound, so the driver, its registration, the backups
   and the remover stay for the next run. */
static int pointing_removal(struct s9x_eng *e)
{
    const struct rdchup_plan *p = e->plan;
    unsigned i;
    int rc;

    if (!s9x_apply_ini_edits(e, 0, 1) || !s9x_apply_win_ini(e)) return 0;
    if (!restore_ps2(e)) return 0;
    rc = restore_smbus(e);
    if (rc <= 0) return rc;
    rc = driver_out(e, p->remove_system_files, 0);
    if (rc <= 0) return rc;
    /* The rollback values and saved originals go only now (rdchup.h). */
    if (!s9x_apply_ini_edits(e, 1, 0)) return 0;
    for (i = 0; p->remove_ps2_backups && p->remove_ps2_backups[i]; i++) {
        char path[S9X_PATH];
        /* The earlier installers' copies in the system directory go too. */
        if (!s9x_join(path, sizeof(path), e->instdir, p->remove_ps2_backups[i]) ||
            !s9x_delete_rdchps(e, path) ||
            !s9x_join(path, sizeof(path), e->env->sysdir, p->remove_ps2_backups[i]) ||
            !s9x_delete_rdchps(e, path))
            return 0;
    }
    if (p->remove_ps2_backups && !delete_published(e, S9X_RDCHPS_SET)) return 0;
    if (p->remove_smbus_backup && !delete_published(e, S9X_SMBUS_SET)) return 0;
    e->out.changed = 1;
    return 1;
}

/* The saved originals, all put back by now: each only while it is the
   copy the record names. Any other file there stays, with the folder. */
static void remove_saved(struct s9x_eng *e)
{
    struct s9x_obj *o;
    for (o = e->rec.objs; o; o = o->next)
        if (o->kind == S9X_OBJ_BACKUP && s9x_file_matches(e, o->path, o->sha))
            e->sys->file_delete(e->sys->ctx, o->path);
}

static int rem_fail(struct s9x_eng *e, const char *step)
{
    s9x_name(e, "Step failed: ", step);
    e->out.failed = 1;
    if (e->helper_pending) {
        s9x_undo_forget(e);
        return 0;
    }
    /* A complete undo puts the record back as it was; otherwise it names
       what this run left, for the retry. */
    if (!s9x_undo_run(e)) {
        if (!e->undo_stuck) e->owed = 0;        /* the binds went with the rest */
        if (e->undo_stuck || e->live_job) s9x_keep_debt(e);
        else e->changes = 0;
        if (e->earlier) e->out.restart = 1;     /* still to come */
    } else {
        s9x_log(e->sys, "Some changes of the failed step stay", 0, 0);
        s9x_write_record(e, "removing");
    }
    return 0;
}

/* Work that stays: what was done is kept (the undo journal is dropped),
   the record names what is left, and the result is 2 when a step failed
   and 4 when the rest waits for a later run (record 0033 section 8). */
static int rem_left(struct s9x_eng *e, int failed)
{
    s9x_undo_forget(e);
    if (failed) e->out.failed = 1;
    else e->out.pending = 1;
    if (!e->helper_pending && !s9x_write_record(e, "removing")) e->out.failed = 1;
    return 0;
}

int s9x_uninstall(struct s9x_eng *e)
{
    static const char *const usb[] = { "usb", "pads", "touchpads" };
    int rc, i, failed = 0, later = 0;

    if (!s9x_undo_file(e, e->recpath) || !s9x_write_record(e, "removing"))
        return rem_fail(e, "record");
    /* The installed helper serves removal (record 0011 section 3). */
    {
        char path[S9X_PATH];
        unsigned long sz;
        if (s9x_join(path, sizeof(path), e->instdir, "RDCHDI.EXE") &&
            e->sys->file_size(e->sys->ctx, path, &sz) == S9X_OK)
            s9x_copy(e->helper_dir, sizeof(e->helper_dir), e->instdir);
    }
    s9x_probe(e);
    /* The helper of another version refuses this Setup: its own does it. */
    if (!e->helper_ok && !e->helper_pending && !s9x_ieq(e->helper_dir, e->env->kitdir)) {
        s9x_copy(e->helper_dir, sizeof(e->helper_dir), e->env->kitdir);
        s9x_probe(e);
    }
    if (e->helper_pending) return rem_left(e, 1);
    /* USB rows, then RDCHID.VXD with its bindings, then the I2C bus its
       client used (record 0019 section 4: the client first); a helper job
       that did not end stops the removal where it is. */
    for (i = 0; i < 3; i++) {
        rc = e->helper_pending ? 0 : s9x_remove_component(e, usb[i]);
        if (rc == 0) failed = 1;
        if (rc < 0) later = 1;
    }
    if (failed || later) return rem_left(e, failed);
    rc = pointing_removal(e);
    if (rc < 0) return rem_left(e, 0);
    if (!rc) return rem_fail(e, "pointing devices");
    /* Devices bound through the planner are settled by its restores. */
    {
        struct s9x_obj *o, *next;
        for (o = e->rec.objs; o; o = next) {
            next = o->next;
            if (o->kind == S9X_OBJ_DEVICE && o->planner) s9x_rec_drop(e->sys, &e->rec, o);
        }
    }
    rc = s9x_remove_i2c(e);
    if (rc <= 0) return rem_left(e, !rc);
    s9x_step(e, WZ_FILES, -1);
    if (!s9x_app_remove(e, "app") || !s9x_app_remove(e, "status")) return rem_fail(e, "application files");
    if (s9x_remove_component(e, "pointing") <= 0) return rem_fail(e, "pointing files");
    rc = e->sys->reg_delete_tree(e->sys->ctx, S9X_UNINSTALL_KEY);
    if (rc != S9X_OK && rc != S9X_ABSENT) return rem_fail(e, "Add/Remove entry");
    e->sys->reg_delete_value(e->sys->ctx, S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE);
    e->sys->reg_delete_value(e->sys->ctx, S9X_RUN_KEY, S9X_RUNONCE_VALUE);
    if (s9x_remove_component(e, "setup") <= 0) return rem_fail(e, "install directory");
    s9x_undo_forget(e);
    /* The install directory last; the running copy goes at the restart. */
    remove_saved(e);
    e->sys->file_delete(e->sys->ctx, e->recpath);
    rc = e->sys->remove_dir(e->sys->ctx, e->savedir);
    if (rc != S9X_OK && rc != S9X_ABSENT) s9x_name(e, "Copies Setup made of files it did not know stay in: ", e->savedir);
    e->sys->remove_dir(e->sys->ctx, e->pkgdir);
    {
        static const char *const ours[] = { "RDCHID.VXD", "RDCMOU.DRV", "RDCWHL.EXE", "RDCHID.CPL" };
        char path[S9X_PATH];
        for (i = 0; i < 4; i++)
            if (s9x_join(path, sizeof(path), e->env->sysdir, ours[i])) s9x_drop_empty_stages(e, path);
    }
    s9x_app_folders(e);
    e->out.changed = 1;
    e->out.restart = 1;
    return 1;
}

/* ---- the post-install check and /verify (record 0033 section 7) ---- */

/* After the install (this_run_only) a staged copy that matches waits for
   its rename; at /verify the destination itself must read back as the
   package's, and a rename still to run keeps the row pending. A device
   reads back with the INF's loaders and, once Setup has read back what
   an install applied, the same class key, INF and section. */
int s9x_check_installed(struct s9x_eng *e, int this_run_only)
{
    struct s9x_obj *o;
    unsigned i;
    int ok = 1;

    for (o = e->rec.objs; o; o = o->next) {
        /* What this run took out is not there to be checked. */
        if (this_run_only && (!o->run || o->gone == 2)) continue;
        if (o->kind == S9X_OBJ_FILE || o->kind == S9X_OBJ_INF) {
            unsigned long sz;
            if (o->pending && e->sys->file_size(e->sys->ctx, o->pending, &sz) == S9X_OK) {
                if (!s9x_file_matches(e, o->pending, o->sha)) {
                    s9x_name(e, "Does not match the package: ", o->pending);
                    ok = 0;
                } else if (!this_run_only && s9x_wininit_has(e, o->path, o->pending) != 1) {
                    /* A run stopped before it queued the copy: no start
                       will put it in place. */
                    s9x_name(e, "Not finished; run Setup again: ", o->path);
                    ok = 0;
                } else if (!this_run_only) {
                    s9x_name(e, "Still to be replaced at the next start: ", o->path);
                    e->out.pending = 1;
                }
                continue;
            }
            /* Windows' own copy, only there to be removed: gone, or its
               number used again for another INF, is no fault. */
            if (o->kind == S9X_OBJ_INF && is_copy(e, o->path)) continue;
            if (!s9x_file_matches(e, o->path, o->sha)) {
                s9x_name(e, "Does not match the package: ", o->path);
                ok = 0;
            } else if (o->pending) {
                /* WININIT.INI ran. */
                if (!s9x_set(e->sys, &o->pending, 0) || !s9x_set(e->sys, &o->live_sha, 0)) ok = 0;
            }
#ifdef S9X_FAMILY_95
        } else if (o->kind == S9X_OBJ_JOYSTICK) {
            if (!s9x_joy_check(e, o)) ok = 0;
#endif
        } else if (o->kind == S9X_OBJ_DEVICE) {
            struct s9x_dev d;
            char want[S9X_PATH], *text;
            unsigned long len;
            int good = 0;
            if (this_run_only && o->pending) continue; /* Have Disk still to do */
            if (s9x_dev_reread(e->sys, o->path, &d) != S9X_OK) {
                s9x_name(e, "Could not read: ", o->path);
                ok = 0;
                continue;
            }
            if (d.driver && d.devloader && o->inf && s9x_read(e->sys, o->inf, &text, &len) == S9X_OK) {
                good = s9x_inf_hkr(e->sys, text, "DevLoader", want, sizeof(want)) != S9X_OK ||
                       s9x_ieq(want, d.devloader);
                if (good && s9x_inf_hkr(e->sys, text, "NTMPDriver", want, sizeof(want)) == S9X_OK)
                    good = s9x_str_eq_null(want, d.ntmpdriver);
                s9x_free(e->sys, text);
            }
            if (good) good = s9x_row_live(e, o, &d);
            if (!good) {
                s9x_name(e, "Not bound as the INF writes it: ", o->path);
                ok = 0;
            } else if (o->pending || !S9X_APPLIED_CLASS(o)) {
                /* A Have Disk install the user did, a job whose run
                   stopped before its readback, or a row of an older record
                   without one: what it applied is read back now, so
                   removal can prove it is Setup's. */
                if (!s9x_set(e->sys, &o->pending, 0) ||
                    !s9x_set(e->sys, &S9X_APPLIED_CLASS(o), d.driver) ||
                    !s9x_set(e->sys, &S9X_APPLIED_INF(o), d.infpath) ||
                    !s9x_set(e->sys, &S9X_APPLIED_SECTION(o), d.infsection))
                    ok = 0;
            }
            if (good && !this_run_only) {
                /* Of a Have Disk install only now, and where a repair before
                   failed: the collections get their drivers at the next start. */
                struct s9x_undo *mark = e->undo;
                if (!s9x_own_parts(e, o->component, o->path)) {
                    s9x_undo_to(e, mark); /* whole again for the next check */
                    ok = 0;
                }
            }
            s9x_dev_free(e->sys, &d);
        }
    }
#ifdef S9X_FAMILY_95
    if (!this_run_only && !s9x_joy_begun(e)) ok = 0;
#endif
    /* Files Setup kept rather than placed are still the bytes it decided
       to use (record 0033 section 7). */
    for (i = 0; this_run_only && i < e->kept_count; i++) {
        if (!s9x_file_matches(e, e->kept[i].path, e->kept[i].hex)) {
            s9x_name(e, "Changed while Setup ran: ", e->kept[i].path);
            ok = 0;
        }
    }
    return ok;
}

/* The Configuration Manager's problems of a driver that cannot be loaded (2
   and 8), started (10) or added (31). */
static int not_started(unsigned long problem)
{
    return problem == 2 || problem == 8 || problem == 10 || problem == 31;
}

/* A USB device's row, whose driver the check looks at. */
static int usb_row(const struct s9x_obj *o)
{
    return o->kind == S9X_OBJ_DEVICE && (s9x_ieq(o->component, "usb") || s9x_ieq(o->component, "touchpads") ||
                                         s9x_ieq(o->component, "pads"));
}

/* A touch pad about to go back to Windows: no INF of Setup's may name it, or
   Windows takes this driver again. 0: it keeps the driver until the next check. */
static int unname_pad(struct s9x_eng *e, const struct s9x_obj *pad, const struct s9x_devs *devs)
{
    char staged[S9X_PATH], id[S9X_MAX_NAME];

    if (!s9x_ieq(pad->component, "touchpads") || !s9x_pad_id(pad->path, id, sizeof(id))) return 1;
    return s9x_adopt_copies(e, "touchpads") && s9x_stage_pads(e, 0, devs, pad->path, staged, sizeof(staged)) &&
           s9x_stale_copies(e, staged) && pad_unnamed(e, staged, id);
}

int s9x_failed_starts(struct s9x_eng *e)
{
    struct s9x_obj *o, *next;
    struct s9x_devs devs;
    static const char *const kinds[] = { "usb", "touchpads", "pads" };
    int ok = 1, probed = 0;
    unsigned i;

    if (s9x_devs_read(e->sys, &e->ps2_ids, &devs) != S9X_OK) return 0;
    /* One that Windows bound from Setup's INF since, a device handed back by
       removing it among them, is looked at too. It is not looked at again at
       every start: each time it would be removed and found again. */
    for (i = 0; ok && i < sizeof(kinds) / sizeof(kinds[0]); i++) ok = s9x_adopt_later(e, kinds[i], &devs);
    for (o = e->rec.objs; o && !usb_row(o); o = o->next) {}
    for (; o && ok; o = next) {
        next = o->next;
        if (!usb_row(o)) continue;
        for (i = 0; i < devs.count && !s9x_ieq(devs.v[i].path, o->path); i++) {}
        if (i == devs.count || !devs.v[i].present || loaders_are(e, o->inf, &devs.v[i]) <= 0) continue;
        /* Windows starts it at the restart: looked at again then. */
        if (devs.v[i].problem == 14 && e->opt->verify == 1) {
            e->out.pending = 1;
            s9x_owe(e, "Windows waits to start a device (code 14): ", o->path);
        }
        if (!not_started(devs.v[i].problem)) continue;
        s9x_name(e, "The driver did not start: ", o->path);
        if (!e->helper_ok && !probed) {
            s9x_probe(e);
            probed = 1;
            if (e->helper_pending) break;
        }
        i = (unsigned)unname_pad(e, o, &devs);
        next = o->next; /* rows can have gone */
        if (i && s9x_device_handback(e, o) > 0) {
            char phase[32];
            s9x_rec_drop(e->sys, &e->rec, o);
            /* Saved at once: what the check finds later may end it early. */
            s9x_copy(phase, sizeof(phase), e->rec.phase ? e->rec.phase : "restart");
            if (e->opt->verify == 1 && !s9x_write_record(e, phase)) {
                /* The other devices are looked at all the same, and the next
                   check saves it. */
                s9x_name(e, "Could not write: ", e->recpath);
                e->out.failed = e->out.pending = 1;
            }
        }
        else if (e->opt->verify == 1) e->out.pending = 1; /* again at the next start */
        else ok = 0;
        if (e->helper_pending) break;
    }
    s9x_devs_free(e->sys, &devs);
    return ok;
}

/* No check at the next start any more. One run by hand before the start that
   is still owed leaves that start its own. */
int s9x_no_next_check(struct s9x_eng *e)
{
    int rc = S9X_OK;
    if (e->earlier && e->by_hand) return 1;
    /* Windows may still be going through the Run values by their number, and
       one that goes meanwhile makes it pass over the next. */
    if (!e->by_hand) e->sys->wait_ms(e->sys->ctx, S9X_CHECK_WAIT_MS);
    rc = e->sys->reg_delete_value(e->sys->ctx, S9X_RUN_KEY, S9X_RUNONCE_VALUE);
    if (rc == S9X_OK || rc == S9X_ABSENT) return 1;
    s9x_name(e, "Could not write: ", S9X_RUNONCE_VALUE);
    e->out.failed = 1;
    return 0;
}

/* This check wants the next start's too. Only one has that: whatever is still
   waiting at the second, the user has read it twice, and it comes no more.
   Before the record is written. */
static int one_more(struct s9x_eng *e)
{
    if (e->by_hand) return 1;
    if (e->rec.checked) {
        (void)s9x_set(e->sys, &e->rec.checked, 0);
        return s9x_no_next_check(e);
    }
    return s9x_set(e->sys, &e->rec.checked, "1");
}

/* What the driver serves, once it had the time to find a pointer. */
static void wait_for_pointer(struct s9x_eng *e)
{
    unsigned i;
    s9x_app_facts(e);
    for (i = 0; i < S9X_POINTER_WAIT_S && s9x_no_pointer(e); i++) {
        e->sys->wait_ms(e->sys->ctx, 1000);
        s9x_app_facts(e);
    }
}

/* No pointer was found. back: a check is still to come that gives the device
   back by itself. */
static void say_no_pointer(struct s9x_eng *e, int back)
{
    s9x_buf_str(&e->named, S9X_TEXT_NO_POINTER);
    s9x_buf_str(&e->named, back ? S9X_TEXT_NO_POINTER_BACK : S9X_TEXT_NO_POINTER_KEPT);
    s9x_buf_str(&e->named, S9X_TEXT_NO_POINTER_END);
    s9x_buf_str(&e->named, e->instdir);
    s9x_buf_line(&e->named, S9X_TEXT_NO_POINTER_RUN);
    e->out.pending = 1;                 /* result 4: the user has to act */
}

/* The hand-back failed: the next start tries once more, and only that one.
   Counted in the record on the disk, which the undoing left as it was. */
static int hand_back_again(struct s9x_eng *e)
{
    struct s9x_rec r;
    int more = s9x_rec_read(e->sys, e->recpath, &r) == S9X_OK && !r.checked &&
               s9x_set(e->sys, &r.checked, "1") && s9x_rec_write(e->sys, e->recpath, &r) == S9X_OK;
    s9x_rec_free(e->sys, &r);
    if (!more) s9x_no_next_check(e);
    return more;
}

/* The record's phase, for a record written again with the same one. */
static const char *was_phase(const struct s9x_eng *e, char *out, unsigned size)
{
    s9x_copy(out, size, e->rec.phase);
    return out;
}

int s9x_verify(struct s9x_eng *e, int after_restart)
{
    char phase[32];
    int ok, owed, renames, lost, again;
    (void)after_restart;
    /* Its Run value says /nopause; s9x_run has seen to it that this is the
       first such check since Windows started. */
    e->by_hand = e->opt->nopause != 1;
    /* Before anything else: when a job does not end, nothing may be written,
       and what this check changes needs the next one to finish it. */
    if (!s9x_next_check(e)) {
        s9x_name(e, "Could not write: ", S9X_RUNONCE_VALUE);
        e->out.failed = 1;
        return 0;
    }
    ok = s9x_failed_starts(e);
    /* The helper may still change the system: the record stays as it is, and
       this check comes again at the next start. */
    if (e->helper_pending) {
        s9x_undo_forget(e);
        e->out.pending = 1;
        return 0;
    }
    owed = e->out.pending;
    e->out.pending = 0;
    if (!s9x_check_installed(e, 0)) ok = 0;
    renames = e->out.pending;
    if (renames) s9x_owe(e, "WININIT.INI still has work of Setup's", 0);
    e->out.pending = owed || renames;
    /* The next check stays registered as long as one is owed. */
    if (!ok) {
        e->out.failed = 1;
        s9x_buf_line(&e->named, "Run Setup again to repair, or remove RDC WinHID with /uninstall.");
        /* A device not handed back yet and a rename still to run come again
           all the same. */
        if (!e->out.pending) s9x_no_next_check(e);
        else if (!one_more(e) || !e->rec.phase || !s9x_write_record(e, was_phase(e, phase, sizeof(phase))))
            s9x_name(e, "Could not write: ", e->recpath);
        return 0;
    }
    if (e->out.pending) {
        /* A rename still to run: the check comes again at the next start. */
        if (!one_more(e) || !s9x_write_record(e, "restart")) {
            e->out.failed = 1;
            s9x_name(e, "Could not write: ", e->recpath);
        }
        /* With the driver in place it is only a USB device that is owed, and
           the user may have no pointer until then. */
        if (!renames) {
            wait_for_pointer(e);
            if (s9x_no_pointer(e)) say_no_pointer(e, s9x_ps2_alone(e));
        }
        return 0;
    }
    if (e->rec.unresolved) {
        /* A selected component the install could not finish: only another
           run can, so this check neither says done nor comes again. */
        s9x_buf_line(&e->named, S9X_TEXT_UNRESOLVED);
        e->out.pending = 1;
        (void)s9x_set(e->sys, &e->rec.checked, 0);
        if (!s9x_write_record(e, "pending")) {
            e->out.failed = 1;
            s9x_name(e, "Could not write: ", e->recpath);
        }
        s9x_no_next_check(e);
        return 0;
    }
    /* After the restart the driver says what it found: the Start menu
       items the first run could not know come now. */
    wait_for_pointer(e);
    if (!s9x_app_links(e)) e->out.failed = 1;
    /* The first check without a pointer says so and comes once more, so that
       a device that was only late keeps the driver; the second hands the
       PS/2 device back to Windows. */
    lost = s9x_no_pointer(e);
    again = lost && s9x_ps2_alone(e);
    (void)s9x_set(e->sys, &e->rec.checked, 0);
    if (again && e->rec.unserved && !e->by_hand) {
        again = 0;
        e->retire = S9X_P_PS2 | S9X_P_MOUSE | S9X_P_WHEEL;
        /* The restart is owed from the first change on, also where this
           check is stopped. */
        if (!s9x_keep_debt(e) || s9x_retire_pointing(e) <= 0) {
            (void)s9x_undo_run(e);
            e->out.failed = 1;
            s9x_buf_line(&e->named, "Run Setup again to repair, or remove RDC WinHID with /uninstall.");
            /* With a job still running nothing is written, and the check
               comes again. */
            say_no_pointer(e, e->helper_pending || hand_back_again(e));
            return 0;
        }
        /* The files that went are no longer this installation's. */
        s9x_drop_gone(e);
        s9x_buf_line(&e->named, S9X_TEXT_HANDED_BACK);
        lost = 0;
    }
    /* A check run by hand does not count. */
    if (!s9x_set(e->sys, &e->rec.unserved, again && (!e->by_hand || e->rec.unserved) ? "1" : 0) ||
        !s9x_write_record(e, "done")) {
        e->out.failed = 1;
        s9x_name(e, "Could not write: ", e->recpath);
    }
    if (!again) s9x_no_next_check(e);
    if (lost) say_no_pointer(e, s9x_ps2_alone(e));
    return !e->out.failed;
}
