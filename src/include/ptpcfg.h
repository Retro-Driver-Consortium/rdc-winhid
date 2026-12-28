/* SPDX-License-Identifier: GPL-2.0-only */
/* The built-in touch pad's settings on Windows 95, 98 and Me, with the names and
   meanings of src/include/rdchset.h. The host that has a registry fills them
   before a pad is set up; with nothing set they are what the engine always did. */
#ifndef RDC_PTPCFG_H
#define RDC_PTPCFG_H

struct ptp_cfg {
    u8 tap, tapdrag, swipe;
    u8 scroll;                  /* 0 off, 1 natural, 2 traditional */
    u8 edge;                    /* 0 off, 2 where the pad has it */
    u16 tap_ms;                 /* a touch shorter than this is a tap */
    u16 drag_ms;                /* how long a tap's click waits for a drag */
    u16 speed, scroll_speed;    /* percent */
    u8 two_right, corner_right; /* two fingers, and the bottom right corner of a clickpad: the right button */
};
/* TapTime absent is 300 ms here (the NT engine's is 250): unchanged behaviour */
#define PTP_CFG_DEFAULTS { 1, 1, 1, 2, 2, 300, 300, 100, 100, 1, 1 }

extern struct ptp_cfg ptp_cfg;

#endif
