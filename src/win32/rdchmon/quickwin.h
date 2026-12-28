/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_QUICKWIN_H
#define RDCH_QUICKWIN_H
#include <windows.h>
#include "monquick.h"

struct quick_child {
    HANDLE read, process, stop;
    DWORD flags;
    char path[MAX_PATH];
};

void mon_quick_child_run(struct mon_quick *, struct quick_child *);
void mon_quick_child_reap(struct mon_quick *, struct quick_child *, int exiting);
#endif
