/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Record 0037, section 5. A copy of the pad image's table, and VJOYD's
 * calls answered from it. The k-th joystick id VJOYD gave this driver shows
 * slot k. Everything here runs at interrupt time: locked data, no waiting,
 * no service calls, and no C library (the fields are copied one by one).
 */
#include "pad95.h"

static XP_BRIDGE table;
static XU32 ids;                        /* bit n: VJOYD gave id n */

static void CopyJoy(XP_JOY *to, const XP_JOY *from)
{
    to->Axes = from->Axes;
    to->NumButtons = from->NumButtons;
    to->X = from->X;
    to->Y = from->Y;
    to->Z = from->Z;
    to->R = from->R;
    to->U = from->U;
    to->V = from->V;
    to->Pov = from->Pov;
    to->Buttons = from->Buttons;
}

void Pad95Reset(void)
{
    int i;

    for (i = 0; i < XP_BR_SLOTS; i++)
        table.Pad[i].Present = 0;
    ids = 0;
#ifdef PAD95_FIXED
    /* The test image: one pad at a position a reader can recognise. */
    table.Pad[0].Present = 1;
    table.Pad[0].Joy.NumButtons = 10;
    table.Pad[0].Joy.X = 0xC000;
    table.Pad[0].Joy.Y = 0x4000;
    table.Pad[0].Joy.Z = 0x2000;
    table.Pad[0].Joy.R = 0x6000;
    table.Pad[0].Joy.U = 0xA000;
    table.Pad[0].Joy.V = 0xE000;
    table.Pad[0].Joy.Pov = 9000;
    table.Pad[0].Joy.Buttons = 0x205;
#endif
}

void Pad95Table(const XP_BRIDGE *br)
{
    int i;

    if (!br || br->Size != sizeof(XP_BRIDGE) || br->Version != XP_BR_VERSION)
        return;
    for (i = 0; i < XP_BR_SLOTS; i++) {
        table.Pad[i].Present = br->Pad[i].Present;
        table.Pad[i].Vid = br->Pad[i].Vid;
        table.Pad[i].Pid = br->Pad[i].Pid;
        CopyJoy(&table.Pad[i].Joy, &br->Pad[i].Joy);
    }
}

int Pad95JoyId(XU32 id, int used)
{
    if (id >= PAD95_IDS)
        return 0;
    if (used)
        ids |= 1UL << id;
    else
        ids &= ~(1UL << id);
    return 1;
}

static const XP_BR_PAD *PadOf(XU32 id)
{
    XU32 i, slot = 0;

    if (id >= PAD95_IDS || !(ids & (1UL << id)))
        return 0;
    for (i = 0; i < id; i++)
        if (ids & (1UL << i))
            slot++;
    if (slot >= XP_BR_SLOTS || !table.Pad[slot].Present)
        return 0;
    return &table.Pad[slot];
}

int Pad95Poll(int type, PAD95_POLL *pd)
{
    const XP_BR_PAD *pad = PadOf(pd->Id);
    XU32 axis[6];
    int i;

    if (!pad || type < PAD95_POLL1 || type > PAD95_BUTTONS) {
        /* VJOYD takes a buttons-only poll's result even when it fails. */
        pd->Buttons = 0;
        pd->ButtonNumber = 0;
        return 0;
    }
    axis[0] = PAD95_RAW(pad->Joy.X);
    axis[1] = PAD95_RAW(pad->Joy.Y);
    axis[2] = PAD95_RAW(pad->Joy.Z);
    axis[3] = PAD95_RAW(pad->Joy.R);
    axis[4] = PAD95_RAW(pad->Joy.U);
    axis[5] = PAD95_RAW(pad->Joy.V);
    if (type == PAD95_POLL1) {
        /* One axis, always returned as X. */
        if (pd->Other >= 6)
            return 0;
        pd->Axis[0] = axis[pd->Other];
    } else if (type != PAD95_BUTTONS) {
        for (i = 0; i < 6; i++)
            pd->Axis[i] = axis[i];
    }
    pd->Pov = pad->Joy.Pov;
    pd->Buttons = pad->Joy.Buttons;
    /* The lowest pressed button; VJOYD's own fallback knows 1 to 4. */
    pd->ButtonNumber = 0;
    for (i = 0; i < 32; i++)
        if (pad->Joy.Buttons & (1UL << i)) {
            pd->ButtonNumber = (XU32)i + 1;
            break;
        }
    return 1;
}

int Pad95Caps(XU32 id, PAD95_CAPS *caps)
{
    const XP_BR_PAD *pad = PadOf(id);

    if (id >= PAD95_IDS)
        return 0;
    /* Asked at load, often before a pad is there: all six axes. */
    caps->MaxButtons = pad ? pad->Joy.NumButtons : 32;
    caps->MaxAxes = 6;
    caps->NumAxes = 6;
    return 1;
}
