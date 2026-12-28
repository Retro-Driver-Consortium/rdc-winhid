/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The bridge's portable part (record 0037, section 2): a pad's report read
 * as Windows 98 SE's HID joystick driver reads it, and the slot table. The
 * report itself comes from rdcupdrp.c, so the axes, hat and buttons have one
 * source.
 */
#include "rdcupbr.h"

/* HID Generic Desktop usages. */
#define U_X      0x30
#define U_Y      0x31
#define U_Z      0x32
#define U_RZ     0x35
#define U_SLIDER 0x36
#define U_DIAL   0x37

/* The report's 0..32767 (centre 16384) as WinMM's 0..65535. */
static XU32 Full(XU32 v)
{
    return (v * 65535UL) / 32767UL;
}

void XpJoyOf(const XP_OPTIONS *opt, const XP_PAD *pad, XP_JOY *joy)
{
    XP_OPTIONS o = *opt;
    XP_LAYOUT lay;
    XU8 report[XP_REPORT_MAX], hat;
    unsigned i;
    XU32 v;

    o.Win9x = 1;
    XpLayoutOf(&o, &lay);
    XpBuildReport(&o, pad, 0, report, sizeof(report));

    joy->Axes = 0;
    joy->NumButtons = lay.NumButtons;
    joy->X = joy->Y = joy->Z = joy->R = joy->U = joy->V = 32768UL;
    for (i = 0; i < lay.NumAxes; i++) {
        v = Full((XU32)report[2 * i] | ((XU32)report[2 * i + 1] << 8));
        switch (lay.AxisUsage[i]) {
        case U_X: joy->X = v; break;
        case U_Y: joy->Y = v; break;
        case U_Z: joy->Z = v; joy->Axes |= XP_JOY_HASZ; break;
        case U_RZ: joy->R = v; joy->Axes |= XP_JOY_HASR; break;
        case U_SLIDER: joy->U = v; joy->Axes |= XP_JOY_HASU; break;
        case U_DIAL: joy->V = v; joy->Axes |= XP_JOY_HASV; break;
        }
    }
    hat = (XU8)(report[2 * lay.NumAxes] & 0x0F);
    joy->Pov = hat < 8 ? hat * 4500UL : XP_JOY_CENTRED;
    joy->Buttons = (XU32)report[2 * lay.NumAxes + 1] |
                   ((XU32)report[2 * lay.NumAxes + 2] << 8);
}

void XpBrInit(XP_BRIDGE *br)
{
    XU8 *p = (XU8 *)br;
    unsigned i;

    for (i = 0; i < sizeof(*br); i++)
        p[i] = 0;
    br->Size = sizeof(*br);
    br->Version = XP_BR_VERSION;
}

static int SlotOf(const void **keys, const void *key)
{
    int i;

    for (i = 0; i < XP_BR_SLOTS; i++)
        if (keys[i] == key)
            return i;
    return -1;
}

void XpBrRelease(XP_BRIDGE *br, const void **keys, const void *key)
{
    int i = SlotOf(keys, key);

    if (i < 0)
        return;
    keys[i] = 0;
    br->Pad[i].Present = 0;
}

/* A pad no program reaches moves into a free shown slot, once; a pad in a
 * shown slot never moves. */
void XpBrFill(XP_BRIDGE *br, const void **keys)
{
    int i, k;

    for (i = 0; i < XP_BR_SHOWN; i++) {
        if (keys[i])
            continue;
        for (k = XP_BR_SHOWN; k < XP_BR_SLOTS; k++)
            if (keys[k]) {
                keys[i] = keys[k];
                br->Pad[i] = br->Pad[k];
                keys[k] = 0;
                br->Pad[k].Present = 0;
                break;
            }
    }
}

void XpBrRemove(XP_BRIDGE *br, const void **keys, const void *key)
{
    XpBrRelease(br, keys, key);
    XpBrFill(br, keys);
}

int XpBrUpdate(XP_BRIDGE *br, const void **keys, const void *key, int present,
               XU32 vid, XU32 pid, const XP_OPTIONS *opt, const XP_PAD *pad)
{
    int i;

    if (!present) {
        XpBrRemove(br, keys, key);
        return -1;
    }
    i = SlotOf(keys, key);
    if (i < 0) {
        i = SlotOf(keys, 0);
        if (i < 0)
            return -1;
        keys[i] = key;
    }
    br->Pad[i].Vid = vid;
    br->Pad[i].Pid = pid;
    XpJoyOf(opt, pad, &br->Pad[i].Joy);
    br->Pad[i].Present = 1;
    return i;
}
