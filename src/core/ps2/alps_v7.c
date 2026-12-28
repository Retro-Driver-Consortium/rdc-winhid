/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * alps_v7.c - native protocols of PS/2 touch pads, after Linux
 * (drivers/input/mouse/synaptics.c, elantech.c, alps.c, psmouse-base.c):
 *
 *   Synaptics  identify / model / capabilities / extended capability
 *              queries, absolute mode with W mode (finger count, palm width),
 *              advanced gesture mode (a second contact: semi-mt, or the real
 *              position on image sensors), ClickPads, the pass-through port
 *              (trackpoint), stick buttons wired to the pad
 *   Elantech   hardware versions 2 (semi-mt), 3 (two contacts, head / tail
 *              packets) and 4 (five contacts, status / head / motion
 *              packets), ClickPads ("buttonpads"), trackpoint packets
 *   ALPS       v2 (one contact), v3 (Pinnacle, Rushmore) and v5 (Dolphin)
 *              with two-finger bitmap packets (semi-mt), v7 (two contacts,
 *              button pads), trackstick packets, bare PS/2
 *              packets of a v2 DualPoint stick or an external mouse
 *
 * Detection order as in psmouse-base.c: Synaptics, ALPS, Elantech.  Other
 * pads (ALPS v9, Elantech v1, Synaptics with the old
 * absolute format, Focaltech, Cypress, Sentelic, Lifebook) are not switched:
 * they stay plain (IntelliMouse) mice.
 *
 * Contacts go to the touch pad engine (ptp.c: pointer, taps, two finger and
 * edge scrolling, ClickPad buttons); trackpoint motion is relative, the
 * middle button with motion scrolls, a middle press without motion clicks.
 *
 * Detection may run at the interrupt level of the controller (the Windows
 * 2000 / XP filter): nothing here logs or allocates; what was found is in
 * P->Info for the caller's log.
 */
#include "ps2priv.h"

#if PS2_FAM_ALPS_V7

void Ps2AlpsV7(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    PTP_TOUCH t[4];
    LONG mx[2], my[2];
    int id, fingers, have = 0, i;
    UCHAR btn;

    if (p[0] == 0x48 && (p[4] & 0x47) == 0x06) {
        LONG x = (p[2] & 0xBF) | ((p[3] & 0x10) << 2), y = (p[3] & 0x07) | (p[4] & 0xB8) | ((p[3] & 0x20) << 1);
        if (P->Stick) Ps2Stick(P, (UCHAR)(p[1] & 7), (signed char)x, -(LONG)(signed char)y);
        return;
    }
    /* packet id */
    if (p[4] & 0x40) id = 1;                            /* one or two fingers */
    else if (p[4] & 0x01) id = 2;                       /* three or more */
    else if ((p[0] & 0x10) && !(p[4] & 0x43)) return;   /* "new": a discontinuity, ignored as Linux does */
    else if (p[1] == 0x00 && p[4] == 0x00) id = 0;      /* idle */
    else return;
    if (id == 0) {
        Ps2Frame(P, NULL, 0, 0, 0);
        return;
    }
    mx[0] = ((p[2] & 0x80) << 4) | ((p[2] & 0x3F) << 5) | ((p[3] & 0x30) >> 1) | (p[3] & 0x07);
    my[0] = (p[1] << 3) | (p[0] & 0x07);
    mx[1] = ((p[3] & 0x80) << 4) | ((p[4] & 0x80) << 3) | ((p[4] & 0x3F) << 4);
    my[1] = ((p[5] & 0x80) << 3) | ((p[5] & 0x3F) << 4);
    if (id == 1) {
        mx[1] &= ~0x000F;
        my[1] |= 0x000F;
        if (my[1] == 0x7FF && mx[1] == 0xFF0) mx[1] = 0;
    } else {
        mx[1] &= ~0x003F;
        my[1] &= ~0x0020;
        my[1] |= (p[4] & 0x02) << 4;
        my[1] |= 0x001F;
    }
    my[0] = 0x7FF - my[0];
    my[1] = 0x7FF - my[1];
    for (i = 0; i < 2; i++) {
        if (mx[i] != 0 || my[i] != 0) have++;
    }
    fingers = id == 1 ? have : 3 + (p[5] & 0x03);
    btn = (UCHAR)((p[0] & 0x80) >> 7);
    if (P->AFlags & ALPS_BUTTONPAD) {
        if (p[0] & 0x20) fingers++;
        if (p[0] & 0x10) fingers++;
    } else {
        btn |= (UCHAR)(((p[0] & 0x20) >> 4) | ((p[0] & 0x10) >> 2));
    }
    if (fingers == 1 && mx[0] == 0 && my[0] == 0) {
        mx[0] = mx[1]; my[0] = my[1];
        mx[1] = my[1] = 0;
    }
    have = 0;
    for (i = 0; i < 2; i++) {
        if (mx[i] != 0 || my[i] != 0) {
            t[have].Id = (ULONG)i;
            t[have].X = mx[i];
            t[have].Y = my[i];
            have++;
        }
    }
    if (fingers < have) fingers = have;
    Ps2Frame(P, t, (ULONG)fingers, (ULONG)have, btn);
}
#endif
