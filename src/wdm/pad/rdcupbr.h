/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The joystick bridge of record 0037: what the legacy pad driver gives
 * RDCUPJOY.DLL (Windows NT 3.1 to 4.0) and RDCUPAD.VXD (Windows 95).
 * Plain C for the driver, the DLL and the host test.
 */
#ifndef RDCUPBR_H
#define RDCUPBR_H

#include "rdcupdco.h"

#define XP_BR_VERSION 1UL
#define XP_BR_SLOTS 4
#define XP_BR_SHOWN 2                   /* the slots WinMM reaches on NT */

#define XP_JOY_HASZ 0x0001UL
#define XP_JOY_HASR 0x0002UL
#define XP_JOY_HASU 0x0004UL
#define XP_JOY_HASV 0x0008UL
#define XP_JOY_HASPOV 0x0010UL          /* set by the merge (rdcupmrg.h) */
#define XP_JOY_CENTRED 0xFFFFUL         /* JOY_POVCENTERED */

/* One pad in WinMM's terms: axes 0..65535, the point of view in hundredths
 * of a degree. */
typedef struct XP_JOY {
    XU32 Axes;                  /* XP_JOY_HAS* */
    XU32 NumButtons;
    XU32 X, Y, Z, R, U, V;
    XU32 Pov;
    XU32 Buttons;
} XP_JOY;

typedef struct XP_BR_PAD {
    XU32 Present;
    XU32 Vid, Pid;
    XP_JOY Joy;
} XP_BR_PAD;

typedef struct XP_BRIDGE {
    XU32 Size;                  /* sizeof(XP_BRIDGE) */
    XU32 Version;               /* XP_BR_VERSION */
    XP_BR_PAD Pad[XP_BR_SLOTS];
} XP_BRIDGE;

/* FILE_DEVICE 0x8370, function 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS */
#define XP_BR_DEVICE_TYPE 0x8370UL
#define IOCTL_RDCUPAD_BRIDGE ((XP_BR_DEVICE_TYPE << 16) | (0x800UL << 2))

void XpJoyOf(const XP_OPTIONS *opt, const XP_PAD *pad, XP_JOY *joy);

void XpBrInit(XP_BRIDGE *br);
/* keys[] says which channel owns each slot; it is the writer's own. Returns
 * the slot, or -1 when the channel holds none (no pad, or no slot free). */
int XpBrUpdate(XP_BRIDGE *br, const void **keys, const void *key, int present,
               XU32 vid, XU32 pid, const XP_OPTIONS *opt, const XP_PAD *pad);
void XpBrRemove(XP_BRIDGE *br, const void **keys, const void *key);
/* Several channels going at once: release each, then fill, so that no pad
 * moves through a slot of one that is going too. */
void XpBrRelease(XP_BRIDGE *br, const void **keys, const void *key);
void XpBrFill(XP_BRIDGE *br, const void **keys);

#endif
