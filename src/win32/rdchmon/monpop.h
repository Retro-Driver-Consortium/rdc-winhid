/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The status program's own notice at the tray corner, for where the shell
 * shows no balloon. */
#ifndef RDCH_MONPOP_H
#define RDCH_MONPOP_H
#include <windows.h>

/* A balloon's click, as the shell reports it in the icon message's lParam. */
#define MON_NIN_CLICK (WM_USER + 5)

/* The notice, NULL while none shows. */
extern HWND mon_pop_window;

/* Shows the notice without taking the focus, in place of an earlier one; a
 * click posts message to owner with MON_NIN_CLICK. It closes by itself. */
int mon_pop_show(HINSTANCE, HWND owner, UINT message, const char *title, const char *text);
void mon_pop_close(void);
/* The top left corner, in the work area beside where the taskbar is. */
void mon_pop_place(const RECT *screen, const RECT *work, int width, int height, POINT *at);
#endif
