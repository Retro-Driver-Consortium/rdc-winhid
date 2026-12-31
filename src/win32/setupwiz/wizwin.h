/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The one window of the three Setups. It lives on a thread of its own, so that
 * it stays painted while Setup works. Each call shows a page and blocks until
 * the user has answered; wiz_step and wiz_windows_asks return at once. What a
 * call was given is still painted after its answer, so it has to stay where it
 * is until the next page is shown or the window is closed. */
#ifndef RDC_WIZWIN_H
#define RDC_WIZWIN_H
#include "wizdata.h"

enum wiz_answer { WA_ERROR = -1, WA_CANCEL, WA_NEXT, WA_BACK, WA_LOOK, WA_RESTART, WA_RETRY, WA_REMOVE };

/* title with the version. asked: Cancel asks first once the user has chosen. */
int wiz_open(const char *title);
int wiz_start(struct wiz_state *);
void wiz_look(void);                    /* "Setup looks for your devices" */
void wiz_look_waits(int);               /* Windows is still installing a device */
int wiz_choose(struct wiz_devices *);
int wiz_folder(struct wiz_folder *);
int wiz_check(struct wiz_plan *);
void wiz_changed(void);                 /* the box that sends the user back to the plan */
void wiz_work(int task, unsigned steps /* 1 << enum wiz_step */);
void wiz_step(int step, int kind, int twin);     /* kind -1: no device */
void wiz_windows_asks(int);
int wiz_calibrate(void);                /* WA_NEXT: now */
int wiz_finish(struct wiz_result *);
int wiz_stop(struct wiz_stop *);
int wiz_pointer(int what);
HWND wiz_window(void);
void wiz_close(void);
#endif
