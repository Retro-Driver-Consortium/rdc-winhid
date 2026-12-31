/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The PC behind the settings window. */
#ifndef UIREAL_H
#define UIREAL_H
#include "uiwin.h"

/* user: 0 when the person at the window is another one than the program's. */
const struct ui_env *ui_real_env(int user);
/* The version, the system and the files of the About page. */
void ui_real_about(struct ui_start *);
unsigned ui_real_recall(unsigned device_kind);
void ui_real_keep(unsigned device_kind, unsigned page);
/* 1 when an old direction was put back, -1 when it could not be, 0 none. */
int ui_real_recovered(void);

/* window.c: what the buttons do. 1: the window waits for ui_action_done. */
int cf_ui_action(void *, HWND, unsigned action, const struct ui_device *, unsigned page);
/* rdchmon/monlogic.c's answer in three: 1 keys, 0 none, -1 wrong. */
int cf_ui_keys(const char *);
#endif
