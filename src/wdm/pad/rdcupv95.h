/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The legacy pad image's side of record 0037, section 5: hand the joystick
 * table to RDCUPAD.VXD, the VJOYD mini-driver, on Windows 95.
 */
#ifndef RDCUPV95_H
#define RDCUPV95_H

#include "rdcupbr.h"

/* The private system control message of RDCUPAD.VXD; ESI is the table,
 * read during the call only. pad95.asm has the same number. */
#define XP_95_MSG 0x70000837UL

/*
 * Call after every change of the table, and now and then while a pad is
 * there (VJOYD may load the VxD after the pad arrived). IRQL up to
 * DISPATCH_LEVEL. Does nothing on Windows NT or with no VxD loaded.
 */
void XpBr95Send(const XP_BRIDGE *br);

/* Nonzero on the Windows 9x VMM. */
int XpBr95Host(void);

#endif
