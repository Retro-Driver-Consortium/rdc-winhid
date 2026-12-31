/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the engine of 95, 98 and Me tells the Setup window (wizdata.h). Each
   call clears the structure and fills it from the engine's facts and plan. */
#ifndef RDC_S9XVIEW_H
#define RDC_S9XVIEW_H
#include "s9xeng.h"
#include "wizwin.h"

void s9x_view_start(struct s9x_eng *, struct wiz_state *);
/* Afterwards the window's thread may call ticked and port_chosen, while the
   engine waits. */
void s9x_view_devices(struct s9x_eng *, struct wiz_devices *);
/* The port and the controller as the page was left. */
void s9x_view_port(struct s9x_eng *, const struct wiz_devices *);
void s9x_view_folder(struct s9x_eng *, struct wiz_folder *);
void s9x_view_plan(struct s9x_eng *, struct wiz_plan *);
/* The steps of the plan, 1 << enum wiz_step. */
unsigned s9x_view_steps(const struct s9x_eng *);
/* code: the result of the run. plan: what the user agreed to. */
void s9x_view_result(struct s9x_eng *, int code, const struct wiz_plan *plan, struct wiz_result *);
/* text: why Setup went no further, as s9xrun.c refuses. */
void s9x_view_stop(struct s9x_eng *, const char *text, struct wiz_stop *);

/* The calls of wizwin.h, so that the tests answer in its place. */
struct s9x_pages {
    int (*start)(struct wiz_state *);
    void (*look)(void);
    int (*choose)(struct wiz_devices *);
    int (*folder)(struct wiz_folder *);
    int (*check)(struct wiz_plan *);
    void (*changed)(void);
    void (*work)(int task, unsigned steps);
    void (*step)(int step, int kind, int twin);
    void (*windows_asks)(int on);
    int (*finish)(struct wiz_result *);
    int (*stop)(struct wiz_stop *);
    /* After a restart was chosen, or the settings program. */
    void (*restart)(void *ctx);
    void (*settings)(void *ctx, const char *folder);
};
/* s9xtalk.c: from the first page to "Install". again: the plan is asked about
   once more. 1 go on, 0 the user left, -1 the system cannot be read; text gets
   why when the engine refuses. */
#define S9X_TALK_ANEW (-2)      /* the run begins again with e->folder */
int s9x_talk(struct s9x_eng *, int again, const char **text);
void s9x_talk_work(struct s9x_eng *);
/* 1 shown. */
int s9x_talk_finish(struct s9x_eng *, int code);
int s9x_talk_stop(struct s9x_eng *, const char *text);

/* Outcome and cause of a line of the report; 0 for a line without a code. */
int s9x_view_line(const char *what, unsigned char *is, unsigned char *cause);
#endif
