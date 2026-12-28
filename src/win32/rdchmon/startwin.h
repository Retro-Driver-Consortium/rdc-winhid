/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_STARTWIN_H
#define RDCH_STARTWIN_H
#include <windows.h>

void mon_start_begin(HANDLE stop, unsigned major, unsigned minor);
void mon_start_end(void);       /* after the stop event is set; it can be closed then */
#endif
