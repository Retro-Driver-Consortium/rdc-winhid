/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Record 0037, section 8: one set of joystick numbers over the pad image's
 * table (XP_BRIDGE) and the HID class stand-in's (rdcuphpt.h). Plain C for
 * RDCUPJOY.DLL, RDCUPAD.VXD and the host tests; no C library.
 */
#ifndef RDCUPMRG_H
#define RDCUPMRG_H

#include "rdcuphpt.h"

#define XP_MERGE_IDS (XP_BR_SLOTS + XP_HID_PADS)

#define XP_MERGE_NONE 0UL
#define XP_MERGE_PAD  1UL       /* the pad image's */
#define XP_MERGE_HID  2UL       /* the stand-in's */

typedef struct XP_MERGE_ID {
    XU32 Src;                   /* XP_MERGE_* */
    XU32 Slot;                  /* where it is in its table */
    XU32 Vid, Pid;
    XU32 Serial;                /* the stand-in's pads */
} XP_MERGE_ID;

/* All zero to start. */
typedef struct XP_MERGE {
    XU32 Mixed;                 /* a HID pad has been seen */
    XP_MERGE_ID Id[XP_MERGE_IDS];   /* by joystick number */
} XP_MERGE;

/* old and hid: the two tables as last read, or NULL where the state is not
 * known, which keeps that source's numbers and shows none of its pads.
 * shown: the joysticks a program reaches. out: the first XP_BR_SLOTS numbers
 * as a table. */
void XpMerge(XP_MERGE *m, const XP_BRIDGE *old, const XP_HID_PAD *hid,
             unsigned shown, XP_BRIDGE *out);

#endif
