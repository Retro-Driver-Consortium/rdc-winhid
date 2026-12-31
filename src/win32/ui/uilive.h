/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The live part of a page: what one driver's answers say of one device. */
#ifndef UILIVE_H
#define UILIVE_H
#include "uipages.h"

struct ui_live_track {
    struct ui_live shown;
    struct rdch_live_row before;
    rdch_u32 period;            /* of the last answer with the row */
    int based;                  /* before is of this period */
    DWORD answered;             /* tick of the last good answer */
    DWORD first_events;         /* a keyboard's count when the page opened */
};

void ui_live_start(struct ui_live_track *, const struct ui_device *, DWORD now);
/* One answer (size 0: none came). 1 when the picture changed. */
int ui_live_answer(struct ui_live_track *, const struct ui_device *, const BYTE *bytes, DWORD size,
                   DWORD now);
const char *ui_live_says(int state);
#endif
