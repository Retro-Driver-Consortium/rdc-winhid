/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A pretend engine: every state of the Setup window with made-up facts. It
 * installs nothing and reads nothing. */
#ifndef RDC_PRETEND_H
#define RDC_PRETEND_H
#include "../wizpage.h"

enum pretend_box { PB_NONE, PB_DETAILS, PB_PLAN, PB_CANCEL, PB_CHANGED, PB_BROWSE };
struct pretend {
    int mode;                   /* enum wz_mode */
    int box;
    void *data;
    struct wz_view view;        /* for a page drawn without the window */
    struct wz_work work;
    int asks, line, open;       /* Windows asks; the row with the focus; the third group is open */
};
unsigned pretend_count(void);
const char *pretend_name(unsigned);
/* The state. What data points to stays until the next call. */
void pretend_make(unsigned, struct pretend *);
/* The whole way through a Setup, as an engine would call the window. */
void pretend_run(const char *kind);
#endif
