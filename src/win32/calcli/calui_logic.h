/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALUI_LOGIC_H
#define RDCH_CALUI_LOGIC_H
#include "calcore.h"

enum cal_command {
    CAL_CMD_NONE, CAL_CMD_USAGE, CAL_CMD_CAPTURE, CAL_CMD_REPAIR, CAL_CMD_RESET,
    CAL_CMD_INVALID_SETUP
};
enum cal_handoff { CAL_SETUP_NONE, CAL_SETUP_QUERY, CAL_SETUP_RUN, CAL_SETUP_FIRST_USE };
enum cal_route {
    CAL_ROUTE_NONE, CAL_ROUTE_DOS, CAL_ROUTE_WINREAL, CAL_ROUTE_WINENH,
    CAL_ROUTE_WIN9X, CAL_ROUTE_NT
};
struct cal_args {
    enum cal_command command;
    int elevated, setup;
    enum cal_handoff handoff;
    enum cal_route route;
    const char *target; /* Borrows the quoted path from the input, without quotes. */
    unsigned target_length;
    rdch_u32 attempt;
};

/* Capture screen measures, in pixels. A target reaches CAL_TARGET_ARM from
   its centre; CAL_POINTER_REACH covers the cross pointer at the screen centre,
   where it can rest while a capture holds input. */
#define CAL_TARGET_ARM 25
#define CAL_POINTER_REACH 32
#define CAL_PROMPT_HEIGHT 24
/* The caller restores input when a pending child completes. */
enum { CAL_MODAL_PENDING = -2 };
int cal_run_modal(void *ctx, void (*enable)(void *, int), int (*start)(void *));
struct cal_args cal_parse(const char *);
enum cal_key cal_key_from_vk(unsigned, int starting);
unsigned cal_unit_to_pixel(rdch_u16, unsigned);
/* Top of the instruction line: clear of the centre pointer and every target. */
unsigned cal_prompt_top(unsigned height);
rdch_u16 cal_pixel_to_unit(unsigned, unsigned);
int cal_display_differs(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned);
#endif
