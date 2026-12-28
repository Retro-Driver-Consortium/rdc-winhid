/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef HIDID_H
#define HIDID_H

#include "platfloor.h"

#define HID_VXD_ID            0x6D42
#define HID_DDB_NAME          "RDCHID  "
#define HID_INIT_ORDER        0x15000001UL
#define HID_VERSION           0x0100

/* No released winhid predates W0, so these levels equal the first release's versions. */
/* Setup reads the DOS version at offset 4 of the INT 2Fh installation answer's control block. */
#define HID_W0_LEVEL_DOS       0x0121
/* Setup reads the 386 version in the DDB version bytes or PM function 0's answer. */
#define HID_W0_LEVEL_386       0x0100

/* First platform version whose capability word defines bit 4 (record 0017, section 4.1). */
#define HID_PLAT_CAP_MIN_VERSION PLATFLOOR_BIT4
#define HID_PLAT_386_I2C_VERSION 0x0123

#define HID_PLAT_ARRIVED      0
#define HID_GET_VERSION       1
#define HID_POINTER_DELIVER   2
/* HID_Pointer_Deliver: EAX with CF set when RDCHID is closing or not yet
   initialised; it holds no buttons of the caller (record 0007 section 2). */
#define HID_POINTER_CLOSED    0x6D428002UL

#define HID_PM_MOUSE_ASYNC    0x4D50   /* PM function 1 opt-in in BX */
#define HID_PM_MOUSE_PENDING  1        /* PM function 1 result in AX */
#define HID_MOUSE_PS2_READY   2        /* mouse callback DI, PS/2 status in BX */
#define HID_PS2_LEAVE_ALONE   0x20     /* PS/2 status in BX: another driver owns the port */
#define HID_MOUSE_ROUTE_LOST  4        /* mouse callback DI, fallback status in BX */
#define HID_MOUSE_KEYS        5        /* mouse callback DI: send the recorded back/forward keys */
#define HID_MOUSE_RAISED      0x100    /* mouse callback DI flag: from the input event */
#define HID_PM_MOUSE_KEYS     0x4B59   /* PM function 1 DI: the client answers raised calls in AH */
#define HID_PS2_STAND_IN      0xFFFC   /* V86 function 4 restored stand-in values */

#endif
