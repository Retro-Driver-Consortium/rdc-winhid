/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALUI_H
#define RDCH_CALUI_H
#include "../client.h"
#include "calui_logic.h"

#define CAL_TITLE "RDC WinHID Calibration " RDCH_PRODUCT_VERSION
#define CAL_TRACE_MAX 256

struct cal_window {
    HWND handle;
    unsigned width, height, rotation, target, count;
    int changed, starting, retry, preview, lift;
    enum cal_key key;
    struct rdch_cal_point trace[CAL_TRACE_MAX];
    const char *const *choices;
    const char *heading;
    unsigned choice_count, selected;
    rdch_u32 fronted;                   /* when the front was last looked at */
    unsigned hot;                       /* hot keys registered at the start prompt */
};

void cal_dpi_aware(void);
unsigned cal_display_rotation(void);
int cal_window_open(struct cal_window *, struct cal_ui *, struct cal_clock *);
void cal_window_close(struct cal_window *);
enum cal_key cal_window_ready(struct cal_window *, int retry);
int cal_window_choose(const char *, const char *const *, unsigned);
#endif
