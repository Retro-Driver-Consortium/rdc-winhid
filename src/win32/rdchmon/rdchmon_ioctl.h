/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHMON_IOCTL_H
#define RDCHMON_IOCTL_H

/* The layouts of record 0009, section 3. The codes are rdchctl.h's
   RDCHCTL_WHEEL_WAIT (806h), RDCHCTL_MOUSE_WAIT (807h),
   RDCHCTL_MOUSE_CAPTURE (808h) and RDCHCTL_MOUSE_GRAB (809h).
   Wheel wait: no input. One LONG (vertical detents), or with room for
   two, vertical then horizontal detents gathered since the last answer.
   With room for three and RDCHCAP_WHEEL_ZOOM, the third LONG is zoom.
   Mouse wait: no input. ULONG Count, ULONG Flags (capture flags in force),
   then room for 16 RDCHMON_MOUSE_EVENT records. A capture-loss notice
   has Count 0 and the full RDCHMON_MOUSE length.
   Mouse capture and grab: input is a ULONG of flags below. Only 809h
   accepts RDCHMON_CAP_GRAB. The optional answer is
   a ULONG with the flags now in force. */
#include "rdchctl.h"

#define RDCHMON_CAP_XBUTTONS 1 /* capture the X buttons */
#define RDCHMON_CAP_MIDDLE   2 /* capture the middle button */
#define RDCHMON_CAP_GRAB     4 /* suppress new presses until the helper turns grab off */
#define RDCHMON_EVENT_GRABBED  1
#define RDCHMON_EVENT_OBSERVED 2
#define RDCHMON_MAX_EVENTS  16

typedef struct {
    LONG Vertical;
    LONG Horizontal;
    LONG Zoom;
} RDCHMON_WHEEL;

typedef struct {
    USHORT Buttons; /* mouse class button flags */
    USHORT Grab;    /* 1 if the event was taken because grab was on */
    ULONG TimeMs;
} RDCHMON_MOUSE_EVENT;

typedef struct {
    ULONG Count;
    ULONG Flags;
    RDCHMON_MOUSE_EVENT Ev[RDCHMON_MAX_EVENTS];
} RDCHMON_MOUSE;

typedef char RdchmonWheelSize[(sizeof(RDCHMON_WHEEL) == 12) ? 1 : -1];
typedef char RdchmonEventSize[(sizeof(RDCHMON_MOUSE_EVENT) == 8) ? 1 : -1];
typedef char RdchmonMouseSize[(sizeof(RDCHMON_MOUSE) == 136) ? 1 : -1];

#endif
