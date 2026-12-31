/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The page test links the pretend engine without the window it calls. */
#include "../wizwin.h"

int wiz_start(struct wiz_state *s) { (void)s; return WA_CANCEL; }
void wiz_look(void) {}
int wiz_choose(struct wiz_devices *d) { (void)d; return WA_CANCEL; }
int wiz_folder(struct wiz_folder *f) { (void)f; return WA_CANCEL; }
int wiz_check(struct wiz_plan *p) { (void)p; return WA_CANCEL; }
void wiz_work(int task, unsigned steps) { (void)task; (void)steps; }
void wiz_step(int step, int kind, int twin) { (void)step; (void)kind; (void)twin; }
void wiz_windows_asks(int on) { (void)on; }
int wiz_finish(struct wiz_result *r) { (void)r; return WA_CANCEL; }
