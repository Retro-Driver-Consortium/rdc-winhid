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
    u8 draglock, pinch, accel;
};
/* TapTime absent is 300 ms here (the NT engine's is 250): unchanged behaviour.
   accel is what the engine always did; the driver's own default is TouchpadAccel's. */
#define PTP_CFG_DEFAULTS { 1, 1, 1, 2, 2, 300, 300, 100, 100, 1, 1, 0, 0, 0 }

extern struct ptp_cfg ptp_cfg;

/* The Ctrl key of a pinch: PTP_CTRL_DOWN says whether it was taken, and
   PTP_CTRL_WAITS whether it is still on its way. NULL: a pinch scrolls. */
#define PTP_CTRL_UP     0
#define PTP_CTRL_DOWN   1
#define PTP_CTRL_WAITS  2
extern int (*ptp_ctrl)(int what);

#endif
