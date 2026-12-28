/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s9x_run: the engine's entry (record 0033 section 3). Switches, the folder
   check, the facts, the plan and consent, the lock, the recheck under the
   lock, the apply and the result code of record 0011 section 3.2. */
#include "s9xeng.h"

#ifdef S9X_FAMILY_95
#define WRONG_FOLDER "This Setup is for Windows 95. On Windows 98 or Me run 98-me\\SETUP.EXE, " \
                     "on Windows NT 3.1 to 4.0 nt3-4\\SETUP.EXE."
#else
#define WRONG_FOLDER "This Setup is for Windows 98 and Me. On Windows 95 run 95\\SETUP.EXE, " \
                     "on Windows NT 3.1 to 4.0 nt3-4\\SETUP.EXE."
#endif

#define CHANGED "The system changed; review the plan again."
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

static int o_reg_set(void *ctx, const char *key, const char *value, unsigned long type,
                     const unsigned char *data, unsigned long size)
{
    reg_dirty = 1;
    return under->reg_set(ctx, key, value, type, data, size);
}

static int o_reg_delete_value(void *ctx, const char *key, const char *value)
{
    reg_dirty = 1;
    return under->reg_delete_value(ctx, key, value);
}

static int o_reg_delete_tree(void *ctx, const char *key)
{
    reg_dirty = 1;
    return under->reg_delete_tree(ctx, key);
}

static int o_reg_create_key(void *ctx, const char *key)
{
    reg_dirty = 1;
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
    return settle_reg(ctx) ? under->file_write(ctx, path, data, len) : S9X_FAIL;
}

static int o_file_copy(void *ctx, const char *src, const char *dst)
{
    return settle_reg(ctx) ? under->file_copy(ctx, src, dst) : S9X_FAIL;
}

static int o_file_rename(void *ctx, const char *src, const char *dst)
{
    return settle_reg(ctx) ? under->file_rename(ctx, src, dst) : S9X_FAIL;
}

static int o_file_delete(void *ctx, const char *path)
{
    return settle_reg(ctx) ? under->file_delete(ctx, path) : S9X_FAIL;
}

static int o_file_create_new(void *ctx, const char *path)
{
    return settle_reg(ctx) ? under->file_create_new(ctx, path) : S9X_FAIL;
}

static int o_file_patch(void *ctx, const char *path, const void *data, unsigned long len)
{
    return settle_reg(ctx) ? under->file_patch(ctx, path, data, len) : S9X_FAIL;
}

static int o_make_dir(void *ctx, const char *path)
{
    return settle_reg(ctx) ? under->make_dir(ctx, path) : S9X_FAIL;
}

static int o_shortcut_create(void *ctx, const char *link, const char *target, const char *args,
                             const char *workdir, const char *desc)
{
    return settle_reg(ctx) ? under->shortcut_create(ctx, link, target, args, workdir, desc) : S9X_FAIL;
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

static int conflicting(const struct s9x_options *o)
{
    int kinds = o->sw.seen_add || o->sw.seen_drop;
    if (o->uninstall == 1 && (o->upgrade == 1 || o->vxdonly == 1 || kinds)) return 1;
    if (o->verify == 1 && (o->uninstall == 1 || o->upgrade == 1 || o->vxdonly == 1 ||
                           o->list == 1 || o->purge == 1 || kinds))
        return 1;
    if (o->purge == 1 && o->uninstall != 1 && !o->sw.seen_drop) return 1;
    return 0;
}

static int refuse(struct s9x_eng *e, const char *text, int code)
{
    say(e->ui, text);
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
    if (e->sys->make_dir(e->sys->ctx, e->instdir) != S9X_OK) return S9X_FAIL;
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

static void report(struct s9x_eng *e, int code)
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
    if (e->ui && e->ui->window) {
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
    s9x_log(e->sys, b.failed || e->manual.len || e->named.len ? "Result: " : "", b.failed ? "" : b.data, 0);
    s9x_buf_free(&b);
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

/* The choice again from the facts there are now, then the plan. */
static int choose_and_plan(struct s9x_eng *e)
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
    say(e->ui, e->plan_text.data);
    return refuse(e, e->plan->message ? e->plan->message :
                     "A saved original is missing or does not match; nothing was changed.",
                  e->plan_result == RDCHUP_REFUSE_OLD_PLATFORM ? 5 : 1);
}

static int run(struct s9x_eng *e)
{
    const struct s9x_options *opt = e->opt;
    const char *why;
    int code, ask, verify = opt->verify == 1;
    int returns = 0, agreed_rows = 0; /* agreed_rows: straight to the Summary */
    char shown_facts[65], facts[65];

    if (conflicting(opt)) return refuse(e, "These switches cannot be used together.", 1);
    if (!s9x_folder_ok(e->env->version_number, &e->edition)) return refuse(e, WRONG_FOLDER, 1);
    e->uninstall = opt->uninstall == 1;
    if (!s9x_facts(e)) return refuse(e, "Setup could not read this system's settings.", 1);
    s9x_logf(e->sys, "Start: ", e->rec.exists ? "installed version " : "no earlier installation",
             e->rec.exists ? (e->rec.version ? e->rec.version : "unknown") : 0);
    if ((e->uninstall || verify || opt->upgrade == 1) && !e->rec.exists)
        return refuse(e, "No RDC WinHID installation was found.", 1);
    /* A reduced retry has no choice of its own (record 0011 3.5.8). */
    if (opt->vxdonly == 1 && e->rec.exists && (opt->sw.seen_add || opt->sw.seen_drop))
        return refuse(e, "These switches cannot be used together.", 1);

    if (verify) {
        if (opt->list == 1) return 0;
        code = take_lock(e);
        if (code != S9X_OK) return refuse_lock(e, code);
        /* The record as it is under the lock (record 0033 section 4). */
        if (!s9x_refacts(e) || !e->rec.exists) {
            drop_lock(e);
            return refuse(e, CHANGED, 1);
        }
        s9x_verify(e, 1);
        drop_lock(e);
        code = s9x_result(&e->out);
        report(e, code);
        /* What the check changed can take effect at the next start only. */
        if (e->out.restart && !e->helper_pending && code >= 2 && code <= 4) say(e->ui, S9X_TEXT_RESTART);
        return code;
    }

    code = s9x_queue_clash(e);
    if (code < 0) return refuse(e, "Setup could not read this system's settings.", 1);
    if (code) return refuse(e, S9X_TEXT_QUEUED, 1);
    if (!choose_and_plan(e)) return refuse(e, "Setup could not read this system's settings.", 1);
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
        say(e->ui, e->plan_text.data);
        return refuse(e, "The package is incomplete or damaged; extract the whole package again.", 1);
    }
    if (e->plan_result != RDCHUP_OK) return refuse_plan(e);
    if (!e->uninstall) s9x_log_found(e);
    /* Only the Devices page starts clear: a run that does not ask, and one
       whose switches name the choice, select as they are told. */
    ask = !e->uninstall && opt->yes != 1 && opt->list != 1 && opt->vxdonly != 1 && e->ui && e->ui->choose;
    if (ask) s9x_conn_start(e);
again:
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
                    if (!e->ui->choose(e->ui->ctx, e)) return refuse(e, "Cancelled; nothing was changed.", 1);
                    s9x_conn_accept(e);
                    if (!plan_all(e)) return refuse(e, "Setup could not read this system's settings.", 1);
                }
            }
            agreed_rows = 0;
            if ((why = s9x_choice_refusal(e)) != 0) {
                say(e->ui, e->plan_text.data);
                return refuse(e, why, 1);
            }
            /* No row left over an install is its removal (record 0011 3.5.9). */
            if (e->kinds.status == RK_REMOVE_ALL) {
                e->uninstall = e->all_off = 1;
                if (!s9x_refacts(e) || !choose_and_plan(e))
                    return refuse(e, "Setup could not read this system's settings.", 1);
            }
            if (e->plan_result != RDCHUP_OK) return refuse_plan(e);
        }
        if (opt->list == 1) {
            say(e->ui, e->plan_text.data);
            return 0;
        }
        if (!s9x_fingerprint(e, shown_facts)) return refuse(e, "Setup could not read this system's settings.", 1);
        /* Unattended runs still show what they apply (record 0011 3.1). */
        if (opt->yes == 1) say(e->ui, e->plan_text.data);
        if (opt->yes != 1)
            answer = e->ui && e->ui->confirm ? e->ui->confirm(e->ui->ctx, e->plan_text.data) : 0;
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
                if (!s9x_refacts(e) || !choose_and_plan(e))
                    return refuse(e, "Setup could not read this system's settings.", 1);
            }
            continue;
        }
        if (answer != 1) return refuse(e, "Cancelled; nothing was changed.", 1);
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
        planned = s9x_refacts(e) && !s9x_queue_clash(e) && choose_and_plan(e) && e->plan_result == RDCHUP_OK;
        written = planned && shown.len == e->plan_text.len && s9x_meq(shown.data, e->plan_text.data, shown.len);
        same = written && s9x_fingerprint(e, facts) && s9x_ieq(facts, shown_facts) &&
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
        /* Unattended: the text written is the plan there is now. */
        if (!same && planned && written && opt->yes == 1 && (e->uninstall || !s9x_choice_refusal(e))) {
            s9x_logf(e->sys, "Again: the plan is the one written; going on", 0, 0);
            same = 1;
        }
        if (!same) {
            drop_lock(e);
            /* The folder made for the lock of a first install goes; one with
               anything in it stays. */
            if (!e->rec.exists) e->sys->remove_dir(e->sys->ctx, e->instdir);
            if (!planned || opt->yes == 1 || returns == MOST_RETURNS) return refuse(e, CHANGED, 1);
            returns++;
            s9x_logf(e->sys, "Again: back to the plan: ", CHANGED, 0);
            if (e->ui && e->ui->tell) e->ui->tell(e->ui->ctx, CHANGED);
            else say(e->ui, CHANGED);
            /* A removal the empty choice asked for is asked for anew. */
            if (e->all_off) {
                e->uninstall = e->all_off = 0;
                if (!s9x_refacts(e) || !choose_and_plan(e) || !e->kit.readable ||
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
    if (e->uninstall) {
        if (s9x_uninstall(e)) {
            /* The lock and the folder go past the ordered table. A flush that
               fails is tried once more here; the one at the end judges. */
            if (!settle_reg(e->sys->ctx)) settle_reg(e->sys->ctx);
            drop_lock(e);
            drop_instdir(e);
        }
    } else {
        s9x_install(e);
    }
    /* Nothing is left in memory when Setup says it is done. */
    if (!e->helper_pending && !settle_reg(e->sys->ctx)) e->out.failed = 1;
    drop_lock(e);
    code = s9x_result(&e->out);
    report(e, code);
    /* A run that failed or left something over (2, 4) keeps what it did do,
       and that takes effect at the restart as after any other run.  A failed
       step that was undone completely has taken its own mark back.  A device
       given back has its old driver take over at the restart. */
    if (code == 3 || ((e->given_back || e->out.restart) && (code == 2 || code == 4) && !e->helper_pending)) {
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
    if (o->untried_touch == 1) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /untried-touch");
    if (o->untried_apple == 1) s9x_copy(text + s9x_len(text), (unsigned)(sizeof(text) - s9x_len(text)), " /untried-apple");
    s9x_logf(e->sys, "Start: switches", text[0] ? text : " none", 0);
    s9x_logf(e->sys, "Start: run from ", e->env->kitdir, 0);
}

int s9x_run(const struct s9x_sys *raw, const struct s9x_env *env,
            const struct s9x_options *opt, const struct s9x_ui *ui)
{
    struct s9x_sys ordered, logged;
    const struct s9x_sys *sys = &logged;
    unsigned long began;
    struct s9x_eng *e;
    int code;

    e = s9x_alloc(raw, sizeof(*e));

    if (!e) return 2;
    /* A console opened later would change SYSTEM.INI between the plan and
       the check under the lock. */
    if (ui && ui->open) ui->open(ui->ctx);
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
    log_start(e);
    s9x_log(sys, "RDC WinHID Setup " RDCH_PRODUCT_VERSION " (" S9X_FOLDER ") on ", env->version_number, 0);
    code = run(e);
    drop_lock(e);
    {
        char took[24], d[12];
        unsigned long s = sys->ticks ? (sys->ticks(sys->ctx) - began) / 1000UL : 0;
        unsigned k = sizeof(d) - 1;
        d[k] = 0;
        do {
            d[--k] = (char)('0' + s % 10);
            s /= 10;
        } while (s);
        s9x_copy(took, sizeof(took), d + k);
        d[0] = (char)('0' + code % 10);
        d[1] = 0;
        s9x_logf(sys, "End: result ", d, e->out.restart ? ", restart needed" : ", no restart needed");
        s9x_logf(sys, "End: seconds taken ", took, 0);
    }
    s9x_log_end();
    s9x_eng_free(e);
    s9x_free(sys, e);
    return code;
}
