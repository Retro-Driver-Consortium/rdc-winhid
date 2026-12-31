/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_PROGDDE_H
#define RDC_PROGDDE_H
#include <windows.h>
#include <ddeml.h>
/* A DDE conversation with Program Manager's own window. The functions are
 * called as those of DDEML with the same names, for one client that speaks to
 * one window; DdeConnect of DDEML asks every top window of the desktop and
 * waits for each without a limit. */
void *progdde_resolve(const char *name);
/* The last connect gave up because Program Manager did not answer in
 * PROGDDE_CONNECT_WAIT. */
int progdde_timed_out(void);
#define PROGDDE_CONNECT_WAIT 120000
#endif
