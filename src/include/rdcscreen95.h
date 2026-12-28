/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RDCTOUCH.SYS on Windows 95 under rdc-winwdm: the pointer goes to the mouse
   client of RDCHID.VXD (record 0040). */
#ifndef RDCSCREEN95_H
#define RDCSCREEN95_H

#include "hidscreen.h"

/* 1 when RDCHID.VXD is loaded and has HID_Screen_Touch. PASSIVE_LEVEL, and
   asked before the first RdcScreen95Call. */
int RdcScreen95Present(void);
/* HID_SCREEN_*. Up to DISPATCH_LEVEL. */
unsigned long RdcScreen95Call(struct hid_screen_call *request);

#endif
