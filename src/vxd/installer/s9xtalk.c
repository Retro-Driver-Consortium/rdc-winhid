/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The conversation with the Setup window: its pages in their order, the tasks
   of a second run, and what the window is told while Setup works. The run
   itself, its locks and its checks are s9xrun.c. */
#include "s9xview.h"

/* The window paints from them until its next page. */
static struct wiz_state state;
static struct wiz_devices devices;
static struct wiz_folder folder;
static struct wiz_plan plan;
static struct wiz_result result;
static struct wiz_stop stop;

static const struct s9x_pages *pages_of(const struct s9x_eng *e)
{
    return e->ui ? e->ui->pages : 0;
}

void s9x_step(struct s9x_eng *e, int step, int kind)
{
    if (pages_of(e)) pages_of(e)->step(step, kind, 0);
}

void s9x_asks(struct s9x_eng *e, int on)
{
    if (pages_of(e)) pages_of(e)->windows_asks(on);
}

/* The facts and the plan of the task as it is now. */
static int plan_again(struct s9x_eng *e)
{
    return s9x_refacts(e) && s9x_plan_now(e);
}

static int asked_upgrade;       /* /upgrade was given */

static int task_is(struct s9x_eng *e, int task, int purge)
{
    int uninstall = task == WT_REMOVE || task == WT_UNDO, was = e->talked.upgrade;
    e->task = task;
    e->talked.purge = uninstall && purge ? 1 : e->opt->purge;
    /* An update and a repair take the parts that are there: a device that came
       since is not one of them. */
    e->talked.upgrade = task == WT_UPDATE || task == WT_REPAIR ? 1 : asked_upgrade;
    if (e->uninstall == uninstall && !e->all_off && e->talked.upgrade == was) return 1;
    e->uninstall = uninstall;
    e->all_off = 0;
    return plan_again(e);
}

enum page { AT_START, AT_DEVICES, AT_FOLDER, AT_CHECK };

int s9x_talk(struct s9x_eng *e, int again, const char **text)
{
    const struct s9x_pages *p = pages_of(e);
    enum page at = AT_START, from;
    int answer, rows = e->rows_page, code;

    *text = 0;
    if (again) at = AT_CHECK;
    else {
        e->talked = *e->opt;
        asked_upgrade = e->opt->upgrade;
        e->opt = &e->talked;
        s9x_view_start(e, &state);
        e->task = state.task;
        /* The task a switch names needs no first page. */
        if (e->uninstall || e->opt->vxdonly == 1) at = AT_CHECK;
    }
    from = at;
    for (;;) switch (at) {
    case AT_START:
        answer = p->start(&state);
        if (answer != WA_NEXT) return 0;
        if (!task_is(e, state.task, 0)) return -1;
        if (e->talked.upgrade == 1 && !e->uninstall) {
            /* Only the connections that are installed or wait: a device that
               came since is left out, as its row is clear on Devices. */
            s9x_conn_start(e);
            if (!s9x_plan_now(e)) return -1;
        }
        from = AT_START;
        at = e->task == WT_INSTALL || e->task == WT_CHANGE ? AT_DEVICES : AT_CHECK;
        break;
    case AT_DEVICES:
        if (!rows) {
            s9x_conn_start(e);
            s9x_conn_mode(e);
            rows = 1;
        }
        s9x_view_devices(e, &devices);
        answer = p->choose(&devices);
        if (answer == WA_LOOK) {
            p->look();
            if (!s9x_refacts(e)) return -1;
            s9x_components(e);
            s9x_solve(e);
            break;
        }
        if (answer == WA_BACK) {
            at = AT_START;
            break;
        }
        if (answer != WA_NEXT) return 0;
        s9x_view_port(e, &devices);
        s9x_conn_accept(e);
        /* Nothing left of an installation is its removal. */
        if (e->kinds.status == RK_REMOVE_ALL) {
            if (!task_is(e, WT_REMOVE, 0)) return -1;
            e->all_off = 1;
            from = AT_DEVICES;
            at = AT_CHECK;
            break;
        }
        if ((*text = s9x_choice_refusal(e)) != 0) return -1;
        if (!s9x_plan_now(e)) return -1;
        from = AT_DEVICES;
        at = e->folder_bound == 1 ? AT_CHECK : AT_FOLDER;
        break;
    case AT_FOLDER:
        s9x_view_folder(e, &folder);
        answer = p->folder(&folder);
        if (answer == WA_BACK) {
            at = AT_DEVICES;
            break;
        }
        if (answer != WA_NEXT) return 0;
        /* The folder can have work of an earlier removal. */
        if (!plan_again(e) || (code = s9x_queue_clash(e)) < 0) return -1;
        if (code) {
            s9x_owe(e, "WININIT.INI still has work of an earlier change", 0);
            e->asks = 1;
            *text = S9X_TEXT_QUEUED;
            return -1;
        }
        /* An installation is in it that the registry does not know: Setup
           begins anew with it, and nothing ticked for a first one counts. */
        if (e->folder_bound == 2 && e->rec.exists) return S9X_TALK_ANEW;
        from = AT_FOLDER;
        at = AT_CHECK;
        break;
    case AT_CHECK:
        if (e->plan_result != RDCHUP_OK) {
            *text = e->plan->message ? e->plan->message :
                    "A saved original is missing or does not match; nothing was changed.";
            return -1;
        }
        plan.task = (unsigned char)e->task;
        plan.purge = (unsigned char)(e->opt->purge == 1);
        s9x_view_plan(e, &plan);
        plan.can_back = (unsigned char)(from != AT_CHECK);
        answer = p->check(&plan);
        if (answer == WA_BACK && from != AT_CHECK) {
            /* A removal of rows left clear is off again. */
            if (e->all_off && !task_is(e, WT_CHANGE, 0)) return -1;
            at = from;
            break;
        }
        if (answer != WA_NEXT) return 0;
        if (e->uninstall && plan.purge != (e->opt->purge == 1)) {
            e->talked.purge = plan.purge ? 1 : -1;
            if (!plan_again(e)) return -1;
        }
        return 1;
    }
}

void s9x_talk_work(struct s9x_eng *e)
{
    if (!pages_of(e)) return;
    pages_of(e)->work(e->task, s9x_view_steps(e));
    s9x_step(e, WZ_LOOK, -1);
}

int s9x_talk_finish(struct s9x_eng *e, int code)
{
    const struct s9x_pages *p = pages_of(e);
    int answer;
    if (!p) return 0;
    s9x_view_result(e, code, &plan, &result);
    if (e->sys->log_path) e->sys->log_path(e->sys->ctx, result.log, sizeof(result.log));
    result.no_log = (unsigned char)!result.log[0];
    answer = p->finish(&result);
    if (answer == WA_RESTART) p->restart(e->ui->ctx);
    else if (result.open) p->settings(e->ui->ctx, e->instdir);
    return answer != WA_ERROR;
}

int s9x_talk_stop(struct s9x_eng *e, const char *text)
{
    const struct s9x_pages *p = pages_of(e);
    int answer;
    if (!p) return 0;
    s9x_view_stop(e, text, &stop);
    if (e->sys->log_path) e->sys->log_path(e->sys->ctx, stop.log_path, sizeof(stop.log_path));
    stop.log = (unsigned char)(stop.log_path[0] != 0);
    answer = p->stop(&stop);
    if (answer == WA_RESTART) p->restart(e->ui->ctx);
    return answer != WA_ERROR;
}
