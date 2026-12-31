/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s9x_run: the engine's entry (record 0033 section 3). Switches, the folder
   check, the facts, the plan and consent, the lock, the recheck under the
   lock, the apply and the result code of record 0011 section 3.2. */
#include "s9xview.h"

#ifdef S9X_FAMILY_95
#define WRONG_FOLDER "This Setup is for Windows 95. On Windows 98 or Me run 98-me\\SETUP.EXE, " \
                     "on Windows NT 3.1 to 4.0 nt3-4\\SETUP.EXE."
#else
#define WRONG_FOLDER "This Setup is for Windows 98 and Me. On Windows 95 run 95\\SETUP.EXE, " \
                     "on Windows NT 3.1 to 4.0 nt3-4\\SETUP.EXE."
#endif

#define CHANGED "The system changed; review the plan again."
#define CANCELLED "Cancelled; nothing was changed."
#define MOST_RETURNS 3 /* to the Summary, after a change, in one run */

/* ---- the order of registry and file changes ----

   Windows keeps registry changes in memory and writes them later. A file
   the registry on the disk still names must not go before that write, and
   a record or INI file must not say what the registry on the disk does
   not. So the engine's table is this one: a file change, or a helper job,
   first flushes the registry changes made before it, and fails when they
   cannot be flushed (record 0033 section 6.2). The disk cache follows, so
   that the registry's write is not passed by the file change; a system that
   refuses that is logged and Setup goes on. Files are on the disk when
   their function returns, so a registry change after one needs nothing. */
static const struct s9x_sys *under;
static int reg_dirty;
static int cache_refused;

static int settle_reg(void *ctx)
{
    if (!reg_dirty) return 1;
    if (under->reg_flush(ctx) != S9X_OK) {
        s9x_log(under, "The registry could not be written to the disk", 0, 0);
        return 0;
    }
    if (under->disk_flush && under->disk_flush(ctx) != S9X_OK && !cache_refused) {
        s9x_log(under, "The disk cache could not be written to the disk", 0, 0);
        cache_refused = 1;
    }
    reg_dirty = 0;
    return 1;
}

/* ---- the restart owed (record 0033 section 6.1) ----

   Every change passes the table below. One that is not known to be harmless
   owes a restart: Windows and the drivers read files, INI files and the
   registry when they start. So a step added later owes without a word. */
static struct s9x_eng *payer;

void s9x_owe(struct s9x_eng *e, const char *why, const char *what)
{
    if (!e->why[0]) {
        s9x_copy(e->why, sizeof(e->why), why);
        if (what) s9x_copy(e->why + s9x_len(e->why), (unsigned)(sizeof(e->why) - s9x_len(e->why)), what);
    }
    e->changes = 1;
}

static void owe(const char *why, const char *what)
{
    if (payer) s9x_owe(payer, why, what);
}

/* name is want, or the copy of it that Setup stages beside it (NAME.~XT,
   NAME.~00); gens: or a generation of s9x_write_safe. */
static int is_name(const char *name, const char *want, int gens)
{
    unsigned long n = 0;
    if (s9x_ieq(name, want)) return 1;
    while (want[n] && want[n] != '.') n++;
    return s9x_ieqn(name, want, n) && name[n] == '.' &&
           (name[n + 1] == '~' || (gens && (s9x_ieq(name + n, ".NEW") || s9x_ieq(name + n, ".OLD"))));
}

/* What only Setup or a program the user starts reads: neither Windows nor a
   driver loads it at a start. Not here: RDCHMON.EXE and its item, as Windows
   starts it from the Startup folder, and what is written only beside a change
   that owes by itself (SAVE, the older RDCHPS files, the touch pads' INF text). */
static int harmless_file(const char *path)
{
    static const struct { const char *name; int gens; } own[] = {
        { S9X_RECORD, 1 },          /* Setup */
        { S9X_RDCHPS_SET, 1 },      /* Setup: the saved PS/2 bindings */
        { S9X_SMBUS_SET, 1 },       /* Setup: the saved SMBus bindings */
        { "SETUP.EXE", 0 },         /* the user, Add/Remove, the check */
        { "RDCHDI.EXE", 0 },        /* Setup */
        { "RDCHCF32.EXE", 0 },      /* the user: the settings program */
        { "README.TXT", 0 },        /* the user: the texts it opens */
        { "SETTINGS.TXT", 0 }
    };
    const struct s9x_eng *e = payer;
    unsigned long n, fl = s9x_len(S9X_FOLDER);
    unsigned i;

    if (s9x_app_item(path)) return 1;
    n = s9x_len(e->instdir);
    if (!n || !s9x_ieqn(path, e->instdir, n) || path[n] != '\\') return 0;
    path += n + 1;
    /* The package's copy, which Setup and Have Disk read. */
    if (s9x_istarts(path, "PKG\\")) {
        for (i = 0; i < e->kit.count; i++) {
            const char *rel = e->kit.v[i].rel;
            if (s9x_ieqn(rel, S9X_FOLDER, fl) && (rel[fl] == '/' || rel[fl] == '\\') &&
                is_name(path + 4, rel + fl + 1, 0))
                return 1;
        }
        return 0;
    }
    for (i = 0; i < sizeof(own) / sizeof(own[0]); i++)
        if (is_name(path, own[i].name, own[i].gens)) return 1;
    return 0;
}

static void owe_file(const char *path)
{
    if (payer && !harmless_file(path)) owe("file: ", path);
}

/* Only Windows' list of programs and the check itself read these. */
static int harmless_value(const char *key, const char *value)
{
    return s9x_ieq(key, S9X_UNINSTALL_KEY) || s9x_ieq(key, S9X_FOLDER_KEY) || s9x_ieq(key, "Software\\RDC") ||
           (value && s9x_ieq(value, S9X_RUNONCE_VALUE) && (s9x_ieq(key, S9X_RUN_KEY) || s9x_ieq(key, S9X_RUNONCE_KEY))) ||
           (value && s9x_ieq(value, S9X_RMDIR_VALUE) && s9x_ieq(key, S9X_RUNONCE_KEY));
}

/* The value there has this type and these bytes already. */
static int same_value(void *ctx, const char *key, const char *value, unsigned long type,
                      const unsigned char *data, unsigned long size)
{
    unsigned char now[1024];
    unsigned long t = 0, n = sizeof(now);
    return size <= sizeof(now) && under->reg_get(ctx, S9X_HKLM, key, value, &t, now, &n) == S9X_OK &&
           t == type && n == size && s9x_meq((const char *)now, (const char *)data, size);
}

/* The restart an earlier run owed is not known to have come: its record says
   so, or says nothing (an older one), and the mark of that start is still
   there or was never made. */
int s9x_owed_earlier(struct s9x_eng *e)
{
    const char *p = e->rec.restart, *phase = e->rec.phase;

    if (!e->rec.exists) return 0;
    if (!p || !phase || s9x_ieq(phase, "applying") || s9x_ieq(phase, "removing") || s9x_ieq(phase, "failed"))
        return 1;
    return !s9x_ieq(p, "none") && (e->marked || !s9x_ieq(p, "owed"));
}

/* A restart owed from here on: the mark first, then what the record says. */
static int owed_now(struct s9x_eng *e, char **field)
{
    int marked = e->sys->start_mark && e->sys->start_mark(e->sys->ctx, 1);
    return s9x_set(e->sys, field, marked ? "owed" : "unmarked");
}

/* The record's line for a record of this phase. */
int s9x_debt_line(struct s9x_eng *e, const char *phase)
{
    if (e->uninstall || e->changes || e->owed || e->out.restart || e->earlier ||
        (!s9x_ieq(phase, "done") && !s9x_ieq(phase, "pending")))
        return owed_now(e, &e->rec.restart);
    return s9x_set(e->sys, &e->rec.restart, "none");
}

/* The record on the disk, whatever else it says, names a restart owed now.
   1 also where there is no record: the next run is a first install then. */
int s9x_keep_debt(struct s9x_eng *e)
{
    struct s9x_rec r;
    int rc = s9x_rec_read(e->sys, e->recpath, &r), ok;
    ok = rc == S9X_ABSENT ||
         (rc == S9X_OK && owed_now(e, &r.restart) && s9x_rec_write(e->sys, e->recpath, &r) == S9X_OK);
    s9x_rec_free(e->sys, &r);
    if (!ok) s9x_name(e, "Could not write: ", e->recpath);
    return ok;
}

/* At the end of an install: 1 when something waits for the next start, of
   this run, an earlier one, another program or Windows itself. */
int s9x_debt(struct s9x_eng *e)
{
    char dst[S9X_PATH], src[S9X_PATH];
    unsigned long off = 0;
    struct s9x_devs now;
    unsigned i;
    int rc = s9x_wininit_next(e->sys, e->env->windir, &off, dst, src, sizeof(dst));

    if (rc) s9x_owe(e, rc > 0 ? "WININIT.INI still has work for: " : "WININIT.INI could not be read",
                    rc < 0 ? 0 : s9x_ieq(dst, "NUL") ? src : dst);
    /* As they are now: one can have come while Setup ran. */
    if (s9x_devs_read(e->sys, &e->ps2_ids, &now) == S9X_OK) {
        for (i = 0; i < now.count; i++)
            if (now.v[i].present && now.v[i].problem == 14)
                s9x_owe(e, "Windows waits to start a device (code 14): ", now.v[i].path);
        s9x_devs_free(e->sys, &now);
    } else {
        s9x_owe(e, "the devices could not be read", 0);
    }
    return e->changes || e->owed || e->out.restart || e->earlier;
}

/* One line in the log on every run that got as far as a result. */
static void log_restart(struct s9x_eng *e)
{
    if (e->asks)
        s9x_logf(e->sys, "Restart: needed: ",
                 e->uninstall && e->out.changed && !e->out.failed ? "a removal ends with one" : e->changes ? e->why :
                 e->earlier ? "an earlier run's restart is not known to have come" :
                 "a file or a device takes its change at the next start", 0);
    else if (e->helper_pending)
        s9x_logf(e->sys, "Restart: not asked: a device job may still run, and its message says what to do", 0, 0);
    else if (e->earlier)
        s9x_logf(e->sys, "Restart: not asked by this run: an earlier run's restart is not known to have come", 0, 0);
    else
        s9x_logf(e->sys, "Restart: not needed: ", e->why[0] ? "what was changed was undone" :
                 "nothing that waits for one was changed or found", 0);
}

static int o_reg_set(void *ctx, const char *key, const char *value, unsigned long type,
                     const unsigned char *data, unsigned long size)
{
    reg_dirty = 1;
    if (!harmless_value(key, value) && !same_value(ctx, key, value, type, data, size)) owe("registry: ", key);
    return under->reg_set(ctx, key, value, type, data, size);
}

static int o_reg_delete_value(void *ctx, const char *key, const char *value)
{
    int rc;
    reg_dirty = 1;
    rc = under->reg_delete_value(ctx, key, value);
    if (rc != S9X_ABSENT && !harmless_value(key, value)) owe("registry: ", key);
    return rc;
}

static int o_reg_delete_tree(void *ctx, const char *key)
{
    int rc;
    reg_dirty = 1;
    rc = under->reg_delete_tree(ctx, key);
    if (rc != S9X_ABSENT && !harmless_value(key, 0)) owe("registry: ", key);
    return rc;
}

static int o_reg_create_key(void *ctx, const char *key)
{
    reg_dirty = 1;
    if (!harmless_value(key, 0) && !s9x_key_exists(under, key)) owe("registry: ", key);
    return under->reg_create_key(ctx, key);
}

static int o_helper(void *ctx, const char *helper_dir, const char *job, char *result, unsigned size)
{
    if (!settle_reg(ctx)) return S9X_FAIL;
    reg_dirty = 1; /* the device installer writes keys too */
    return under->helper(ctx, helper_dir, job, result, size);
}

static int o_file_write(void *ctx, const char *path, const void *data, unsigned long len)
{
    if (!settle_reg(ctx)) return S9X_FAIL;
    owe_file(path);
    return under->file_write(ctx, path, data, len);
}

static int o_file_copy(void *ctx, const char *src, const char *dst)
{
    if (!settle_reg(ctx)) return S9X_FAIL;
    owe_file(dst);
    return under->file_copy(ctx, src, dst);
}

static int o_file_rename(void *ctx, const char *src, const char *dst)
{
    if (!settle_reg(ctx)) return S9X_FAIL;
    owe_file(src);
    owe_file(dst);
    return under->file_rename(ctx, src, dst);
}

static int o_file_delete(void *ctx, const char *path)
{
    int rc;
    if (!settle_reg(ctx)) return S9X_FAIL;
    rc = under->file_delete(ctx, path);
    if (rc != S9X_ABSENT) owe_file(path);
    return rc;
}

static int o_file_create_new(void *ctx, const char *path)
{
    int rc;
    if (!settle_reg(ctx)) return S9X_FAIL;
    rc = under->file_create_new(ctx, path);
    if (rc != S9X_EXISTS) owe_file(path);
    return rc;
}

static int o_file_patch(void *ctx, const char *path, const void *data, unsigned long len)
{
    if (!settle_reg(ctx)) return S9X_FAIL;
    owe_file(path);
    return under->file_patch(ctx, path, data, len);
}

static int o_make_dir(void *ctx, const char *path)
{
    return settle_reg(ctx) ? under->make_dir(ctx, path) : S9X_FAIL;
}

static int o_shortcut_create(void *ctx, const char *link, const char *target, const char *args,
                             const char *workdir, const char *desc)
{
    if (!settle_reg(ctx)) return S9X_FAIL;
    owe_file(link);
    return under->shortcut_create(ctx, link, target, args, workdir, desc);
}

static void in_order(const struct s9x_sys *sys, struct s9x_sys *o)
{
    *o = *sys;
    under = sys;
    reg_dirty = 0;
    cache_refused = 0;
    o->reg_set = o_reg_set;
    o->reg_delete_value = o_reg_delete_value;
    o->reg_delete_tree = o_reg_delete_tree;
    if (sys->reg_create_key) o->reg_create_key = o_reg_create_key;
    if (sys->helper) o->helper = o_helper;
    o->file_write = o_file_write;
    o->file_copy = o_file_copy;
    o->file_rename = o_file_rename;
    o->file_delete = o_file_delete;
    o->file_create_new = o_file_create_new;
    o->file_patch = o_file_patch;
    o->make_dir = o_make_dir;
    if (sys->shortcut_create) o->shortcut_create = o_shortcut_create;
}

/* Record 0011 section 3.2: an apply failure first, then requested work
   still unresolved; with changes, deferred work, then restart; with none,
   a blocking owner, then a refusal, then restart. */
int s9x_result(const struct s9x_outcome *o)
{
    if (o->failed) return 2;
    if (o->pending) return 4;
    if (o->changed) {
        if (o->deferred_work) return 4;
        if (o->restart) return 3;
        return 0;
    }
    if (o->blocked) return 5;
    if (o->refused) return 1;
    if (o->restart) return 3;
    return 0;
}

static void say(const struct s9x_ui *ui, const char *text)
{
    if (ui && ui->out && text && *text) ui->out(ui->ctx, text);
}

/* The plan for a page or a console: said, or asked about where ask is set.
   The window gets it with the devices' names. */
static int plan_out(struct s9x_eng *e, int ask)
{
    struct s9x_buf page;
    const char *text = e->plan_text.data;
    int answer = 0;
    s9x_buf_init(&page, e->sys);
    if (text && s9x_windowed(e)) {
        s9x_describe_page(e, &page);
        if (!page.failed && page.data) text = page.data;
    }
    if (!ask) say(e->ui, text);
    else if (e->ui && e->ui->asks) e->ui->asks(e->ui->ctx, !e->uninstall && !e->takes_back);
    if (ask && e->ui && e->ui->confirm) answer = e->ui->confirm(e->ui->ctx, text);
    s9x_buf_free(&page);
    return answer;
}

static int conflicting(const struct s9x_options *o)
{
    int kinds = o->sw.seen_add || o->sw.seen_drop;
    if (o->folder[0] && (o->uninstall == 1 || o->verify == 1)) return 1;
    if (o->uninstall == 1 && (o->upgrade == 1 || o->vxdonly == 1 || kinds)) return 1;
    if (o->verify == 1 && (o->uninstall == 1 || o->upgrade == 1 || o->vxdonly == 1 ||
                           o->list == 1 || o->purge == 1 || kinds))
        return 1;
    if (o->purge == 1 && o->uninstall != 1 && !o->sw.seen_drop) return 1;
    return 0;
}

static int refuse(struct s9x_eng *e, const char *text, int code)
{
    /* A window the user closed has said all. */
    if (!e->ui || !e->ui->pages || (!s9x_ieq(text, CANCELLED) && !s9x_talk_stop(e, text))) say(e->ui, text);
    s9x_log(e->sys, "Refused: ", text, 0);
    if (code == 5) e->out.blocked = 1;
    else e->out.refused = 1;
    return s9x_result(&e->out);
}

/* The table's lock tells a running Setup from a lock file one that
   stopped left behind (a crash, a power cut), which is taken over: the
   record says what that run left, and this run completes or cleans it
   up. S9X_PENDING: a helper job of an earlier run may still run. */
static int take_lock(struct s9x_eng *e)
{
    int rc;
    if (e->sys->make_dir(e->sys->ctx, e->instdir) != S9X_OK || !s9x_folder_made(e)) return S9X_FAIL;
    rc = e->sys->lock ? e->sys->lock(e->sys->ctx, e->lockpath, 1)
                      : e->sys->file_create_new(e->sys->ctx, e->lockpath);
    if (rc == S9X_OK) e->lock_held = 1;
    return rc;
}

static void drop_lock(struct s9x_eng *e)
{
    if (e->lock_held) {
        if (e->sys->lock) e->sys->lock(e->sys->ctx, e->lockpath, 0);
        else e->sys->file_delete(e->sys->ctx, e->lockpath);
    }
    e->lock_held = 0;
}

/* The install folder, at the end of a removal. When Setup runs from it,
   SETUP.EXE stays until the next start, and WININIT.INI removes files only:
   COMMAND.COM then removes the folder after that start. RD leaves a folder
   with anything in it, whoever put it there. */
static void drop_instdir(struct s9x_eng *e)
{
    static const char mid[] = " /c rd ";
    char cmd[S9X_PATH];
    int rc = e->sys->remove_dir(e->sys->ctx, e->instdir);
    if (rc == S9X_OK || rc == S9X_ABSENT) return;
    if (!s9x_join(cmd, sizeof(cmd), e->env->windir, "COMMAND.COM") ||
        s9x_len(cmd) + sizeof(mid) + s9x_len(e->instdir) > sizeof(cmd))
        return;
    s9x_mcopy(cmd + s9x_len(cmd), mid, sizeof(mid));
    s9x_mcopy(cmd + s9x_len(cmd), e->instdir, s9x_len(e->instdir) + 1);
    if (s9x_reg_set_string(e->sys, S9X_RUNONCE_KEY, S9X_RMDIR_VALUE, cmd) != S9X_OK)
        s9x_name(e, "Could not write: ", S9X_RMDIR_VALUE);
}

static int refuse_lock(struct s9x_eng *e, int rc)
{
    if (rc != S9X_PENDING && rc != S9X_EXISTS && rc != S9X_INUSE) {
        char text[S9X_PATH + 60];
        s9x_copy(text, sizeof(text), S9X_TEXT_FOLDER_WRITE);
        s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), e->instdir);
        return refuse(e, text, 1);
    }
    return refuse(e, rc == S9X_PENDING ? "An earlier RDC WinHID Setup may still be installing a device; "
                                         "restart Windows, then run Setup again."
                                       : "Another RDC WinHID Setup is running.", 1);
}

const char *s9x_result_page(int code)
{
    switch (code) {
    case 0: return "RDC WinHID Setup has finished.\r\n";
    case 2: return "Setup could not finish.\r\n";
    case 3: return "RDC WinHID Setup is almost finished.\r\nRestart Windows to finish.\r\n";
    case 4: return "Part of the work is left.\r\n";
    }
    return "Setup did not make the change.\r\n";
}

#define RUN_ANEW 100            /* run: begin again with the folder the page named */
#define REPORT_SHOW 1
#define REPORT_LOG 2
static void report_to(struct s9x_eng *e, int code, int where)
{
    struct s9x_buf b;
    s9x_buf_init(&b, e->sys);
    if (e->manual.len) {
        s9x_buf_line(&b, "Manual steps:");
        s9x_buf_add(&b, e->manual.data, e->manual.len);
    }
    if (e->named.len) s9x_buf_add(&b, e->named.data, e->named.len);
    s9x_buf_str(&b, "Result: ");
    s9x_buf_dec(&b, (unsigned long)code);
    s9x_buf_add(&b, "\r\n", 2);
    /* The window says it in words; the log and the console keep the number. */
    if (!(where & REPORT_SHOW)) {
    } else if (e->ui && e->ui->window) {
        /* Piece by piece: nothing is allocated that could lose the steps. */
        if (e->manual.len) {
            say(e->ui, "Manual steps:\r\n");
            say(e->ui, e->manual.data);
        }
        if (e->named.len) say(e->ui, e->named.data);
        say(e->ui, s9x_result_page(code));
    } else if (!b.failed)
        say(e->ui, b.data);
    /* With nothing else to say the text begins with that word itself. */
    if (where & REPORT_LOG)
        s9x_log(e->sys, b.failed || e->manual.len || e->named.len ? "Result: " : "", b.failed ? "" : b.data, 0);
    s9x_buf_free(&b);
}

/* What follows the devices to take out by hand: Setup again, and before the
   restart, except where files wait for one: it would refuse to run. The check at
   a start leaves everything installed. */
static void after_take_out(struct s9x_eng *e, int check)
{
    if (!e->take_out) return;
    e->take_out = check ? 0 : s9x_queue_clash(e) ? 2 : 1;
    if (check) {
        s9x_buf_line(&e->manual, "  Then restart Windows.");
        return;
    }
    s9x_buf_str(&e->manual, e->take_out == 1 ? "  Then " : "  Restart Windows first and ");
    s9x_buf_str(&e->manual, e->uninstall ? "remove RDC WinHID again" : "run Setup again");
    s9x_buf_line(&e->manual, e->take_out == 1 ? ", before Windows restarts." : ": Setup names what is left.");
}

static void report(struct s9x_eng *e, int code)
{
    report_to(e, code, REPORT_SHOW | REPORT_LOG);
}

static int plan_all(struct s9x_eng *e)
{
    s9x_buf_free(&e->plan_text);
    s9x_buf_init(&e->plan_text, e->sys);
    s9x_buf_free(&e->retire_text);
    s9x_buf_init(&e->retire_text, e->sys);
    if (!e->uninstall && e->retire) {
        if (!s9x_plan_retire(e)) return 0;
        if (e->plan_result == RDCHUP_OK) s9x_describe_retire(e, &e->retire_text);
    } else {
        e->plan_result = RDCHUP_OK;
    }
    if (e->plan_result == RDCHUP_OK && !s9x_plan_pointing(e, e->uninstall)) return 0;
    s9x_describe(e, &e->plan_text);
    return !e->plan_text.failed && !e->retire_text.failed;
}

int s9x_plan_now(struct s9x_eng *e)
{
    s9x_components(e);
    if (!e->uninstall) s9x_solve(e);
    return plan_all(e);
}

/* 1 when the Devices page would show nothing ticked. */
static int nothing_on(struct s9x_eng *e)
{
    static struct s9x_conn row;
    static char port[8], controller[16];
    int i, on, usable;

    for (i = 0; i < s9x_conn_count(e); i++) {
        s9x_conn_row(e, i, &row);
        if (row.on) return 0;
    }
    s9x_serial_row(e, &on, &usable, port, controller);
    return !on;
}

static int refuse_plan(struct s9x_eng *e)
{
    plan_out(e, 0);
    return refuse(e, e->plan->message ? e->plan->message :
                     "A saved original is missing or does not match; nothing was changed.",
                  e->plan_result == RDCHUP_REFUSE_OLD_PLATFORM ? 5 : 1);
}

/* The check of a start has nothing it can check: it says so once and comes no
   more, or it would at every logon. */
static int no_check(struct s9x_eng *e, int by_start, const char *text)
{
    if (by_start) s9x_no_next_check(e);
    return refuse(e, text, 1);
}

static int run(struct s9x_eng *e)
{
    const struct s9x_options *opt = e->opt;
    const char *why;
    char said[S9X_FOLDER_SAID];
    enum setup_folder_code folder;
    int code, ask, verify = opt->verify == 1, by_start = verify && opt->nopause == 1 && opt->list != 1;
    int returns = 0, agreed_rows = 0; /* agreed_rows: straight to the Summary */
    char shown_facts[65], facts[65];

    if (conflicting(opt)) return refuse(e, "These switches cannot be used together.", 1);
    /* The check of a start, at a logon in the start in which Setup or a
       check has run already: it waits for the next one, and says nothing.
       Without a mark a second check would not know the start either. */
    if (by_start && (e->marked || !e->sys->start_mark || !e->sys->start_mark(e->sys->ctx, 1))) {
        s9x_logf(e->sys, "Check: left to the next start of Windows", 0, 0);
        return 0;
    }
    if (!s9x_folder_ok(e->env->version_number, &e->edition)) return no_check(e, by_start, WRONG_FOLDER);
    e->uninstall = opt->uninstall == 1;
    /* One more look, as this check comes no more then. */
    if (!s9x_facts(e) && !(by_start && (e->sys->wait_ms(e->sys->ctx, S9X_CHECK_WAIT_MS), s9x_refacts(e))))
        return no_check(e, by_start, "Setup could not read this system's settings.");
    s9x_logf(e->sys, "Start: ", e->rec.exists ? "installed version " : "no earlier installation",
             e->rec.exists ? (e->rec.version ? e->rec.version : "unknown") : 0);
    if (e->folder_state != FOLDER_TAKEN) {
        s9x_folder_say(e, e->folder_state, said, sizeof(said));
        return no_check(e, by_start, said);
    }
    if ((e->uninstall || verify || opt->upgrade == 1) && !e->rec.exists)
        return no_check(e, by_start, "No RDC WinHID installation was found.");
    /* A reduced retry has no choice of its own (record 0011 3.5.8). */
    if (opt->vxdonly == 1 && e->rec.exists && (opt->sw.seen_add || opt->sw.seen_drop))
        return refuse(e, "These switches cannot be used together.", 1);

    if (!e->uninstall && !verify && (folder = s9x_folder_refusal(e)) != FOLDER_TAKEN) {
        s9x_folder_say(e, folder, said, sizeof(said));
        return refuse(e, said, 1);
    }

    if (verify) {
        if (opt->list == 1) return 0;
        /* Refused from here on, another Setup is at work: the check comes
           again at the next start. */
        code = take_lock(e);
        if (code != S9X_OK) return refuse_lock(e, code);
        /* The record as it is under the lock (record 0033 section 4). */
        if (!s9x_refacts(e) || !e->rec.exists) {
            drop_lock(e);
            return refuse(e, CHANGED, 1);
        }
        s9x_verify(e, 1);
        /* What it changed, also where it ended before its record. */
        if (!e->helper_pending && (e->changes || e->owed || e->out.restart)) s9x_keep_debt(e);
        if (e->changes) e->out.restart = 1;
        drop_lock(e);
        code = s9x_result(&e->out);
        after_take_out(e, 1);
        report(e, code);
        /* What the check changed can take effect at the next start only. */
        e->asks = e->out.restart && code >= 2 && code <= 4;
        /* With a job still running its own notice says to restart. */
        if (e->asks && !e->helper_pending) say(e->ui, S9X_TEXT_RESTART);
        e->asks |= code == 3;
        return code;
    }

    code = s9x_queue_clash(e);
    if (code < 0) return refuse(e, "Setup could not read this system's settings.", 1);
    if (code) {
        s9x_owe(e, "WININIT.INI still has work of an earlier change", 0);
        e->asks = 1;        /* the message says it, no question is put */
        return refuse(e, S9X_TEXT_QUEUED, 1);
    }
    if (!s9x_plan_now(e)) return refuse(e, "Setup could not read this system's settings.", 1);
    if (!e->uninstall && (!e->kit.readable || !e->comp[S9X_C_POINTING].available)) {
        /* The window says no file name; the log names the first one. */
        if (!e->kit.readable || e->kit_failure) {
            char line[S9X_PATH];
            s9x_copy(line, sizeof(line), "Missing or changed file: ");
            if (e->kit.readable)
                s9x_copy(line + s9x_len(line), (unsigned)(sizeof(line) - s9x_len(line)), S9X_FOLDER "/");
            s9x_copy(line + s9x_len(line), (unsigned)(sizeof(line) - s9x_len(line)),
                     e->kit.readable ? e->kit_failure : "SHA256.TXT");
            e->sys->log(e->sys->ctx, line);
        }
        /* The installed copy has no package beside it: it only removes and checks. */
        if (s9x_ieq(e->env->kitdir, e->instdir) || s9x_ieq(e->env->kitdir, e->folder))
            return refuse(e, "This copy of Setup only removes RDC WinHID (/uninstall) and checks it (/verify). "
                             "To install or change it, run SETUP.EXE from the package.", 1);
        plan_out(e, 0);
        return refuse(e, "The package is incomplete or damaged; extract the whole package again.", 1);
    }
    if (e->plan_result != RDCHUP_OK) return refuse_plan(e);
    if (!e->uninstall) s9x_log_found(e);
    /* Only the Devices page starts clear: a run that does not ask, and one
       whose switches name the choice, select as they are told. */
    ask = !e->uninstall && opt->yes != 1 && opt->list != 1 && opt->vxdonly != 1 && e->ui && e->ui->choose;
    if (ask && !e->ui->pages) s9x_conn_start(e);
again:
    if (e->ui && e->ui->pages) {
        const char *text;
        int answer = s9x_talk(e, returns != 0, &text);
        opt = e->opt;
        if (answer == S9X_TALK_ANEW) return RUN_ANEW;
        if (answer < 0) return refuse(e, text ? text : "Setup could not read this system's settings.", 1);
        if (!answer) return refuse(e, CANCELLED, 1);
        if (!s9x_fingerprint(e, shown_facts)) return refuse(e, "Setup could not read this system's settings.", 1);
        if (!e->uninstall) s9x_log_chosen(e, " (by the user)");
        s9x_log_lines(e->sys, "Plan: ", e->plan_text.data);
        s9x_talk_work(e);
    } else
    for (;;) {
        int rows = 0, answer = 1;
        if (!e->uninstall) {
            /* /DROP that leaves an installation no device is a removal of
               what it drops: the page could not be left with nothing ticked.
               A first install has nothing to remove: its page is shown, and
               the user ticks or cancels. /DROP asks for that removal; a
               user who would choose something else runs Setup without it. */
            if (ask && !(opt->sw.seen_drop && e->rec.exists && nothing_on(e))) {
                rows = 1;
                if (!agreed_rows) {
                    if (!e->ui->choose(e->ui->ctx, e)) return refuse(e, CANCELLED, 1);
                    s9x_conn_accept(e);
                    /* The page's folder can have work of an earlier removal. */
                    code = s9x_queue_clash(e);
                    if (code < 0) return refuse(e, "Setup could not read this system's settings.", 1);
                    if (code) {
                        s9x_owe(e, "WININIT.INI still has work of an earlier change", 0);
                        e->asks = 1;
                        return refuse(e, S9X_TEXT_QUEUED, 1);
                    }
                    if (!plan_all(e)) return refuse(e, "Setup could not read this system's settings.", 1);
                }
            }
            agreed_rows = 0;
            if ((why = s9x_choice_refusal(e)) != 0) {
                plan_out(e, 0);
                return refuse(e, why, 1);
            }
            /* No row left over an install is its removal (record 0011 3.5.9). */
            if (e->kinds.status == RK_REMOVE_ALL) {
                e->uninstall = e->all_off = 1;
                if (!s9x_refacts(e) || !s9x_plan_now(e))
                    return refuse(e, "Setup could not read this system's settings.", 1);
            }
            if (e->plan_result != RDCHUP_OK) return refuse_plan(e);
        }
        if (opt->list == 1) {
            plan_out(e, 0);
            return 0;
        }
        if (!s9x_fingerprint(e, shown_facts)) return refuse(e, "Setup could not read this system's settings.", 1);
        /* Unattended runs still show what they apply (record 0011 3.1). */
        if (opt->yes == 1) {
            plan_out(e, 0);
            if (!e->uninstall) s9x_asked_missing(e);
        }
        if (opt->yes != 1)
            answer = plan_out(e, 1);
        /* Once, for the answer that stands: going back adds nothing. */
        if (answer != S9X_BACK) {
            if (!e->uninstall)
                s9x_log_chosen(e, rows ? " (by the user)" :
                                  opt->sw.seen_add || opt->sw.seen_drop ? " (by a switch)" : " (by Setup)");
            s9x_log_lines(e->sys, "Plan: ", e->plan_text.data);
        }
        if (answer == S9X_BACK && (rows || e->all_off)) {
            /* Back to the rows: a removal the empty choice asked for is off. */
            if (e->all_off) {
                e->uninstall = e->all_off = 0;
                if (!s9x_refacts(e) || !s9x_plan_now(e))
                    return refuse(e, "Setup could not read this system's settings.", 1);
            }
            continue;
        }
        if (answer != 1) return refuse(e, CANCELLED, 1);
        break;
    }

    code = take_lock(e);
    if (code != S9X_OK) return refuse_lock(e, code);
    /* Under the lock every fact is read again from nothing and the plan
       made again: a different plan text, or the same text made from a
       different record, backup, original, device binding, platform or
       kit, is not the plan the user agreed to (record 0033 section 4). */
    {
        struct s9x_buf shown = e->plan_text;
        int same, planned, written;
        s9x_buf_init(&e->plan_text, e->sys);
        s9x_logf(e->sys, "Again: the system is read once more before the first change", 0, 0);
        planned = s9x_refacts(e) && !s9x_queue_clash(e) && s9x_plan_now(e) && e->plan_result == RDCHUP_OK;
        written = planned && shown.len == e->plan_text.len && s9x_meq(shown.data, e->plan_text.data, shown.len);
        same = written && e->folder_state == FOLDER_TAKEN && s9x_fingerprint(e, facts) && s9x_ieq(facts, shown_facts) &&
               /* A port taken since the choice, before the first digest. */
               !(e->uninstall ? 0 : s9x_serial_refusal(e));
        if (!same) {
            /* What the plan says now, to set beside the one above. */
            s9x_logf(e->sys, "Again: the system or the plan changed", 0, 0);
            s9x_log_lines(e->sys, "Again: now ", e->plan_text.data);
        }
        s9x_buf_free(&shown);
        /* Whether a run can still be made of what is there now. */
        if ((e->uninstall || opt->upgrade == 1) && !e->rec.exists) planned = 0;
        if (!e->uninstall && (!e->kit.readable || !e->comp[S9X_C_POINTING].available)) planned = 0;
        /* A reduced retry has no choice of its own (record 0011 3.5.8). */
        if (opt->vxdonly == 1 && e->rec.exists && (opt->sw.seen_add || opt->sw.seen_drop)) planned = 0;
        /* Unattended: the text written is the plan there is now. A removal,
           of the whole or of a part (/DROP), restores saved values the text does not
           show, so it goes on only where nothing changed. */
        if (!same && planned && written && opt->yes == 1 && !e->uninstall && !e->retire &&
            !opt->sw.seen_drop &&
            !s9x_choice_refusal(e)) {
            s9x_logf(e->sys, "Again: the plan is the one written; going on", 0, 0);
            same = 1;
        }
        /* Another Setup can have put something in it before the lock. */
        if (!e->uninstall && s9x_folder_refusal(e) != FOLDER_TAKEN) planned = same = 0;
        if (!same) {
            drop_lock(e);
            /* The folder made for the lock of a first install goes; one with
               anything in it stays. */
            if (!e->rec.exists) e->sys->remove_dir(e->sys->ctx, e->instdir);
            if (!planned || opt->yes == 1 || returns == MOST_RETURNS) return refuse(e, CHANGED, 1);
            returns++;
            s9x_logf(e->sys, "Again: back to the plan: ", CHANGED, 0);
            if (e->ui && e->ui->pages) e->ui->pages->changed();
            else if (e->ui && e->ui->tell) e->ui->tell(e->ui->ctx, CHANGED);
            else say(e->ui, CHANGED);
            /* A removal the empty choice asked for is asked for anew. */
            if (e->all_off && !e->ui->pages) {
                e->uninstall = e->all_off = 0;
                if (!s9x_refacts(e) || !s9x_plan_now(e) || !e->kit.readable ||
                    !e->comp[S9X_C_POINTING].available)
                    return refuse(e, CHANGED, 1);
            }
            /* A choice that can no longer be taken is made on the page. */
            agreed_rows = !e->uninstall && !s9x_choice_refusal(e);
            if (!e->uninstall) s9x_log_found(e);
            goto again;
        }
    }
    s9x_log_snapshot();
    s9x_step(e, e->uninstall ? WZ_BACK : WZ_KEEP, -1);
    if (e->uninstall) {
        if (s9x_uninstall(e)) {
            /* The lock and the folder go past the ordered table. A flush that
               fails is tried once more here; the one at the end judges. */
            if (!settle_reg(e->sys->ctx)) settle_reg(e->sys->ctx);
            drop_lock(e);
            drop_instdir(e);
            /* The record's deletion is on the disk before the registry forgets
               the folder: after a power cut a record that is back whole would
               not be found any more. A cache that cannot be written is as for
               every other change. */
            if (s9x_folder_other(e) && e->sys->disk_flush) e->sys->disk_flush(e->sys->ctx);
            if (!s9x_folder_forget(e)) s9x_name(e, "Could not write: ", S9X_FOLDER_KEY);
        }
    } else if (!s9x_folder_note(e)) {
        s9x_name(e, "Could not write: ", S9X_FOLDER_KEY);
        e->out.failed = 1;
    } else {
        s9x_install(e);
    }
    s9x_step(e, WZ_DISK, -1);
    /* Nothing is left in memory when Setup says it is done. */
    if (!e->helper_pending && !settle_reg(e->sys->ctx)) e->out.failed = 1;
    drop_lock(e);
    /* A removal that did not end keeps what it did do. */
    if (e->owed || (e->uninstall && e->changes)) e->out.restart = 1;
    code = s9x_result(&e->out);
    after_take_out(e, 0);
    if (!e->ui || !e->ui->pages) report(e, code);
    /* A run that failed or left something over (2, 4) keeps what it did do,
       and that takes effect at the restart as after any other run.  A failed
       step that was undone completely has taken its own mark back. */
    /* With a job still running its own notice says to restart, and no
       question is put. */
    e->asks = code == 3 || (e->out.restart && (code == 2 || code == 4));
    if (e->ui && e->ui->pages) {
        report_to(e, code, REPORT_LOG);
        if (s9x_talk_finish(e, code)) return code;
        report_to(e, code, REPORT_SHOW);
    }
    if (e->asks && e->take_out != 1 && (code == 3 || !e->helper_pending)) {
        if (code != 3) say(e->ui, S9X_TEXT_RESTART);
        if (opt->yes != 1 && e->ui && e->ui->ask_restart) e->ui->ask_restart(e->ui->ctx, S9X_TEXT_RESTART);
    }
    return code;
}

/* What the run started on. */
static void log_start(const struct s9x_eng *e)
{
    const struct s9x_options *o = e->opt;
    char when[24], machine[200], text[400];
    static const struct { int off; const char *name; } sw[] = {
        { 0, " /list" }, { 1, " /yes" }, { 2, " /uninstall" }, { 3, " /upgrade" }, { 4, " /vxdonly" },
        { 5, " /purge" }, { 6, " /verify" }, { 7, " /nopause" }
    };
    int on[8], i;

    when[0] = machine[0] = 0;
    if (e->sys->host_info)
        e->sys->host_info(e->sys->ctx, when, sizeof(when), machine, sizeof(machine));
    s9x_logf(e->sys, "---- RDC WinHID Setup run ----", 0, 0);
    s9x_logf(e->sys, "Start: version " RDCH_PRODUCT_VERSION " (" S9X_FOLDER "), ", when, 0);
    s9x_logf(e->sys, "Start: Windows ", e->env->version_number, machine);
    on[0] = o->list;
    on[1] = o->yes;
    on[2] = o->uninstall;
    on[3] = o->upgrade;
    on[4] = o->vxdonly;
    on[5] = o->purge;
    on[6] = o->verify;
    on[7] = o->nopause;
    text[0] = 0;
    for (i = 0; i < 8; i++)
        if (on[i] == 1) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), sw[i].name);
    if (o->sw.seen_add) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /add:");
    if (o->sw.seen_drop) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /drop:");
    if (o->serial == 1) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /serial=");
    if (o->noserial == 1) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /noserial");
    if (o->untried_touch == 1) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /panels");
    if (o->untried_apple == 1) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /apple");
    if (o->folder[0]) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /dir=");
    s9x_logf(e->sys, "Start: switches", text[0] ? text : " none", 0);
    s9x_logf(e->sys, "Start: run from ", e->env->kitdir, 0);
}

static int run_once(const struct s9x_sys *raw, const struct s9x_env *env,
                    const struct s9x_options *opt, const struct s9x_ui *ui, char *folder)
{
    struct s9x_sys ordered, logged;
    const struct s9x_sys *sys = &logged;
    unsigned long began;
    struct s9x_eng *e;
    int code;

    e = s9x_alloc(raw, sizeof(*e));

    if (!e) return 2;
    in_order(raw, &ordered);
    s9x_log_wrap(&ordered, &logged, env->windir, env->kitroot);
    began = sys->ticks ? sys->ticks(sys->ctx) : 0;
    e->sys = sys;
    e->env = env;
    e->opt = opt;
    e->serial = opt->serial == 1 ? 1 : opt->noserial == 1 ? -1 : 0;
    if (e->serial > 0) s9x_copy(e->serial_choice, sizeof(e->serial_choice), opt->serial_choice);
    e->ui = ui;
    s9x_buf_init(&e->plan_text, sys);
    s9x_buf_init(&e->retire_text, sys);
    s9x_buf_init(&e->manual, sys);
    s9x_buf_init(&e->named, sys);
    payer = e;
    e->marked = sys->start_mark && sys->start_mark(sys->ctx, 0);
    log_start(e);
    s9x_log(sys, "RDC WinHID Setup " RDCH_PRODUCT_VERSION " (" S9X_FOLDER ") on ", env->version_number, 0);
    code = run(e);
    drop_lock(e);
    if (code == RUN_ANEW) {
        s9x_copy(folder, S9X_FOLDER_SIZE, e->folder);
        s9x_logf(sys, "Again: an earlier installation is in ", folder, 0);
    } else {
        char took[24], d[12];
        unsigned long s = sys->ticks ? (sys->ticks(sys->ctx) - began) / 1000UL : 0;
        unsigned k = sizeof(d) - 1;
        d[k] = 0;
        do {
            d[--k] = (char)('0' + s % 10);
            s /= 10;
        } while (s);
        s9x_copy(took, sizeof(took), d + k);
        log_restart(e);
        d[0] = (char)('0' + code % 10);
        d[1] = 0;
        s9x_logf(sys, "End: result ", d, e->asks ? ", restart needed" : e->earlier ? "" : ", no restart needed");
        s9x_logf(sys, "End: seconds taken ", took, 0);
    }
    s9x_log_end();
    payer = 0;
    s9x_eng_free(e);
    s9x_free(sys, e);
    return code;
}

int s9x_run(const struct s9x_sys *raw, const struct s9x_env *env,
            const struct s9x_options *opt, const struct s9x_ui *ui)
{
    static struct s9x_options named;
    int code;

    /* A console opened later would change SYSTEM.INI between the plan and
       the check under the lock. */
    if (ui && ui->open) ui->open(ui->ctx);
    named = *opt;
    code = run_once(raw, env, opt, ui, named.folder);
    /* With the folder given it is found before the first page. */
    while (code == RUN_ANEW) code = run_once(raw, env, &named, ui, named.folder);
    return code;
}
