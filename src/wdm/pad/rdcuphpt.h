/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The HID game pad table of record 0037, section 8: what the HID class
 * stand-in of rdc-usb-function-drivers gives for the ordinary HID game pads
 * it hosts, and how RDCUPJOY.DLL, RDCUPAD.VXD and Setup read it. The layout
 * is an interface with another repository: see the record before a change.
 */
#ifndef RDCUPHPT_H
#define RDCUPHPT_H

#include "rdcupbr.h"

#define XP_HID_VERSION      1UL
#define XP_HID_HEAD         16UL        /* Size, Version, HeadSize, EntrySize */
#define XP_HID_ENTRY        64UL
#define XP_HID_PADS         4           /* the entries a reader of version 1 takes */
#define XP_HID_TABLE_MAX    2048UL      /* Size never exceeds it */

/* NT: \\.\RdcuHidClass. CTL_CODE(FILE_DEVICE_UNKNOWN, 0x8C1, METHOD_BUFFERED,
 * FILE_ANY_ACCESS) */
#define IOCTL_RDCUHC_PADS   0x00222304UL
/* 95: a system control message to RDCUPAD.VXD; ESI the table, EDX its bytes.
 * pad95.asm has the same number. */
#define XP_95_HIDMSG        0x70000838UL

/* An entry: XP_HID_ENTRY bytes, little endian, all 32 bits. */
typedef struct XP_HID_PAD {
    XU32 Present;               /* 1; anything else: no pad */
    XU32 Serial;                /* new at every admission, never 0 */
    XU32 Vid, Pid;
    XP_JOY Joy;                 /* Axes may carry XP_JOY_HASPOV */
} XP_HID_PAD;

/* 1: the table is taken, out filled. 0: it is not one this reader knows, or
 * not whole; out is untouched. got is the bytes the caller holds at bytes;
 * nothing past them is read. */
int XpHidRead(const XU8 *bytes, XU32 got, XP_HID_PAD out[XP_HID_PADS]);

#endif
