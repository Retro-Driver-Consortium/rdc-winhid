/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * RDCUPAD.VXD, the Windows 95 VJOYD mini-driver (record 0037, section 5):
 * the part with no VxD services, so that the host test builds it too.
 * pad95.asm calls these with interrupts off.
 */
#ifndef PAD95_H
#define PAD95_H

#include "rdcupmrg.h"

/* VJOYD's poll types (the Windows 95 DDK's VJOYD.H). */
#define PAD95_POLL1      0
#define PAD95_POLL6      5
#define PAD95_BUTTONS    6
/* Joystick ids VJOYD can hand out. */
#define PAD95_IDS        16
/*
 * VJOYD reads an axis with no calibration as 0..655 (MSJSTICK's
 * DEFAULT_HW), so the axes are given in that range: the Control Panel needs
 * no calibration, and a calibration records the same range.
 */
#define PAD95_RAW(v)     (((XU32)(v) * 656UL) >> 16)

typedef struct PAD95_POLL {             /* JOYOEMPOLLDATA */
    XU32 Id;
    XU32 Other;                         /* POLL1: the axis, 0..5 */
    XU32 Axis[6];                       /* X, Y, Z, R, U, V */
    XU32 Pov;
    XU32 Buttons;
    XU32 ButtonNumber;
} PAD95_POLL;

typedef struct PAD95_CAPS {             /* JOYOEMHWCAPS */
    XU32 MaxButtons;
    XU32 MaxAxes;
    XU32 NumAxes;
} PAD95_CAPS;

void Pad95Reset(void);
/* The legacy pad image's table; ignored unless size and version match. */
void Pad95Table(const XP_BRIDGE *br);
/* The HID class stand-in's table of HID pads, bytes long as its sender says;
 * ignored unless XpHidRead takes it (record 0037, section 8). */
void Pad95HidTable(const XU8 *table, XU32 bytes);
/* VJOYD gives an id to this driver, or takes it back. 0: not an id. */
int Pad95JoyId(XU32 id, int used);
/* 1: pd filled. 0: no pad for this id (the program sees it unplugged). */
int Pad95Poll(int type, PAD95_POLL *pd);
int Pad95Caps(XU32 id, PAD95_CAPS *caps);

#endif
