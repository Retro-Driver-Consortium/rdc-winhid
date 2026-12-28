/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * alps_v3.c - native protocols of PS/2 touch pads, after Linux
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

#if PS2_FAM_ALPS_V3_V5

static BOOLEAN AlpsPassthrough(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Base, BOOLEAN On)
{
    BOOLEAN ok = (BOOLEAN)(Ps2AlpsEnter(P, Io) && Ps2AlpsModify(P, Io, (wh_u16)(Base + 8), On ? 1 : 0, On ? 0 : 1));
    return (BOOLEAN)(Ps2AlpsExit(P, Io) && ok);
}

/* trackstick behind a v3 pad: extended packets to the pad */
/* -1 means guest routing could not be verified; 0 means safely disabled. */
static int AlpsStickSetup(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Base)
{
    UCHAR r[3];
    BOOLEAN ok;

    if (!AlpsPassthrough(P, Io, Base, TRUE))
        return AlpsPassthrough(P, Io, Base, FALSE) ? 0 : -1;
    ok = (BOOLEAN)(Ps2AlpsRpt(P, Io, 0, 0xE7, r) && Ps2Cmd(Io, 0xE6) && Ps2Cmd(Io, 0xE6) && Ps2Cmd(Io, 0xE6) &&
                   Ps2Arg(Io, 0xF3, 0xC8) && Ps2Arg(Io, 0xF3, 0x14));
    if (!AlpsPassthrough(P, Io, Base, FALSE)) return -1;
    if (!ok) return 0;
    ok = (BOOLEAN)(Ps2AlpsEnter(P, Io) && Ps2AlpsModify(P, Io, (wh_u16)(Base + 8), 0x02, 0));
    if (!Ps2AlpsExit(P, Io)) return -1;
    return ok;
}

/* Record 0012a, D-PS-32: Pinnacle and Rushmore have separate register
   maps but the same guest stick setup and absolute packet geometry. */
BOOLEAN Ps2AlpsV3Mode(PS2PAD *P, const PS2PAD_IO *Io)
{
    BOOLEAN rushmore = (BOOLEAN)(P->Ver == 0x31);
    wh_u16 base = rushmore ? 0xC2C0 : 0x0000;
    int stick;
    BOOLEAN ok;

    P->Byte0 = P->Mask0 = 0x8F;
    P->MaxX = 2000; P->MaxY = 1400;
    P->XBits = (UCHAR)(rushmore ? 16 : 15);
    P->YBits = (UCHAR)(rushmore ? 12 : 11);
    stick = Ps2AlpsStickPresent(P, Io, base);
    /* As in the NT v3 setup: an unreadable presence register with a clean
       exit means no DualPoint. Only route uncertainty stops the pad. */
    if (stick == ALPS_STICK_UNREAD) stick = 0;
    if (stick > 0) stick = AlpsStickSetup(P, Io, base);
    if (stick < 0) {
        P->Probe.route_uncertain = 1;
        return FALSE;
    }
    if (stick) P->AFlags |= ALPS_DUALPOINT;

    if (!Ps2AlpsEnter(P, Io)) {
        (void)Ps2AlpsExit(P, Io);
        return FALSE;
    }
    if (rushmore) {
        ok = (BOOLEAN)(Ps2AlpsReadReg(P, Io, 0xC2D9) >= 0 && Ps2AlpsWriteReg(P, Io, 0xC2CB, 0x00) &&
                       Ps2AlpsModify(P, Io, 0xC2C6, 0, 0x02) && Ps2AlpsWriteReg(P, Io, 0xC2C9, 0x64) &&
                       Ps2AlpsModify(P, Io, 0xC2C4, 0x02, 0));
    } else {
        ok = (BOOLEAN)(Ps2AlpsModify(P, Io, 0x0004, 0x06, 0) && Ps2AlpsModify(P, Io, 0x0006, 0x01, 0) &&
                       Ps2AlpsModify(P, Io, 0x0007, 0x01, 0) && Ps2AlpsReadReg(P, Io, 0x0144) >= 0 && Ps2AlpsWriteCur(P, Io, 0x04) &&
                       Ps2AlpsReadReg(P, Io, 0x0159) >= 0 && Ps2AlpsWriteCur(P, Io, 0x03) && Ps2AlpsReadReg(P, Io, 0x0163) >= 0 &&
                       Ps2AlpsWriteReg(P, Io, 0x0163, 0x03) && Ps2AlpsReadReg(P, Io, 0x0162) >= 0 &&
                       Ps2AlpsWriteReg(P, Io, 0x0162, 0x04));
    }
    return (BOOLEAN)(Ps2AlpsExit(P, Io) && ok && (rushmore || Ps2Arg(Io, 0xF3, 0x64)));
}

static void AlpsButtonsV3(ALPS_F *F, const UCHAR *p)
{
    F->Buttons = (UCHAR)(p[3] & 0x07);
    F->Ts = (UCHAR)((p[3] >> 4) & 0x07);
}

static void AlpsDecode(const PS2PAD *P, ALPS_F *F, const UCHAR *p)
{
    if (P->Ver == 5) {
        F->FirstMp = (UCHAR)((p[0] & 0x02) != 0);
        F->IsMp = (UCHAR)((p[0] & 0x20) != 0);
        if (!F->IsMp) {
            F->StX = (p[1] & 0x7F) | ((p[4] & 0x0F) << 7);
            F->StY = (p[2] & 0x7F) | ((p[4] & 0xF0) << 3);
            F->Pressure = (p[0] & 4) ? 0 : p[5] & 0x7F;
            AlpsButtonsV3(F, p);
        } else {
            /* 35 bits of profile: y in the low YBits, x above */
            ULONG lo, hi;
            F->Fingers = ((p[0] & 0x06) >> 1) | ((p[0] & 0x10) >> 2);
            lo = (p[1] & 0x7FUL) | ((p[2] & 0x7FUL) << 7) | ((p[4] & 0x7FUL) << 14) | ((p[5] & 0x7FUL) << 21) |
                 ((p[3] & 0x07UL) << 28) | ((p[3] & 0x10UL) << 27);
            hi = ((p[3] & 0x60UL) >> 5) | ((p[0] & 0x01UL) << 2);
            F->YMap = lo & ((1UL << P->YBits) - 1);
            F->XMap = ((lo >> P->YBits) | (hi << (32 - P->YBits))) & ((1UL << P->XBits) - 1);
        }
        return;
    }
    F->FirstMp = (UCHAR)((p[4] & 0x40) != 0);
    F->IsMp = (UCHAR)(P->Ver == 0x31 ? (p[5] & 0x40) != 0 : (p[0] & 0x40) != 0);
    if (F->IsMp) {
        if (P->Ver == 0x31) {
            int a = p[5] & 3, b = (p[5] >> 2) & 3;
            F->Fingers = (a > b ? a : b) + 1;
            F->XMap = ((p[5] & 0x10UL) << 11) | ((p[4] & 0x7EUL) << 8) | ((p[1] & 0x7FUL) << 2) | ((p[0] & 0x30UL) >> 4);
            F->YMap = ((p[5] & 0x20UL) << 6) | ((p[3] & 0x70UL) << 4) | ((p[2] & 0x7FUL) << 1) | (p[4] & 0x01UL);
        } else {
            F->Fingers = (p[5] & 3) + 1;
            F->XMap = ((p[4] & 0x7EUL) << 8) | ((p[1] & 0x7FUL) << 2) | ((p[0] & 0x30UL) >> 4);
            F->YMap = ((p[3] & 0x70UL) << 4) | ((p[2] & 0x7FUL) << 1) | (p[4] & 0x01UL);
        }
    } else {
        F->StX = ((p[1] & 0x7F) << 4) | ((p[4] & 0x30) >> 2) | ((p[0] & 0x30) >> 4);
        F->StY = ((p[2] & 0x7F) << 4) | (p[4] & 0x0F);
        F->Pressure = p[5] & 0x7F;
        AlpsButtonsV3(F, p);
    }
}

#endif

#if PS2_FAM_ALPS_V3_V5 || PS2_FAM_ALPS_V4
typedef struct _ALPS_PT {
    int     Start, Bits;
} ALPS_PT;

static void AlpsPoints(ULONG Map, ALPS_PT *Low, ALPS_PT *High, int *Fingers)
{
    ALPS_PT *pt = Low;
    int i, bit, prev = 0;

    for (i = 0; Map != 0; i++, Map >>= 1) {
        bit = (int)(Map & 1);
        if (bit) {
            if (!prev) {
                pt->Start = i;
                pt->Bits = 0;
                (*Fingers)++;
            }
            pt->Bits++;
        } else if (prev) {
            pt = High;
        }
        prev = bit;
    }
}

/* the bounding box of the fingers from the bitmaps; the second touch is the corner opposite the first */
int Ps2AlpsBitmap(PS2PAD *P, ALPS_F *F)
{
    ALPS_PT xl = { 0, 0 }, xh = { 0, 0 }, yl = { 0, 0 }, yh = { 0, 0 };
    LONG cx[4], cy[4];
    int fx = 0, fy = 0, i, fingers;

    if (P->XBits < 2 || P->XBits > 23 || P->YBits < 2 || P->YBits > 16 ||
        !F->XMap || !F->YMap || (F->XMap >> P->XBits) || (F->YMap >> P->YBits)) return 0;
    AlpsPoints(F->XMap, &xl, &xh, &fx);
    AlpsPoints(F->YMap, &yl, &yh, &fy);
    fingers = fx > fy ? fx : fy;
    if (fx == 1) {
        i = (xl.Bits - 1) / 2;
        xl.Bits -= i;
        xh.Start = xl.Start + i;
        xh.Bits = i > 1 ? i : 1;
    }
    if (fy == 1) {
        i = (yl.Bits - 1) / 2;
        yl.Bits -= i;
        yh.Start = yl.Start + i;
        yh.Bits = i > 1 ? i : 1;
    }
#define AX(p) (P->MaxX * (2 * (p).Start + (p).Bits - 1) / (2 * (P->XBits - 1)))
#define AY(p) (P->MaxY * (2 * (p).Start + (p).Bits - 1) / (2 * (P->YBits - 1)))
    cx[0] = AX(xl); cy[0] = AY(yl);
    cx[1] = AX(xh); cy[1] = AY(yl);
    cx[2] = AX(xh); cy[2] = AY(yh);
    cx[3] = AX(xl); cy[3] = AY(yh);
#undef AX
#undef AY
    for (i = 0; i < 4; i++) {
        if (P->Ver == 5) cx[i] = P->MaxX - cx[i];       /* x bitmap reversed on v5 */
        if (P->Ver == 3 || P->Ver == 4) cy[i] = P->MaxY - cy[i];    /* y bitmap reversed on v3 (Pinnacle) and v4 */
    }
    if (P->SecondTouch == 0xFF) {
        LONG best = 0x7FFFFFFF;
        for (i = 0; i < 4; i++) {
            LONG dx = F->StX - cx[i], dy = F->StY - cy[i], d = dx * dx + dy * dy;
            if (d < best) {
                best = d;
                P->SecondTouch = (UCHAR)i;
            }
        }
        P->SecondTouch = (UCHAR)((P->SecondTouch + 2) % 4);
    }
    F->MtX[0] = F->StX;
    F->MtY[0] = F->StY;
    F->MtX[1] = cx[P->SecondTouch];
    F->MtY[1] = cy[P->SecondTouch];
    return fingers;
}
#endif

#if PS2_FAM_ALPS_V3_V5
void Ps2AlpsV3V5(PS2PAD *P)
{
    ALPS_F f;
    PTP_TOUCH t[4];
    int fingers = 0;

    if (P->Ver != 5 && P->Pkt[5] == 0x3F) {
        /* trackstick packet (v3) */
        const UCHAR *p = P->Pkt;
        LONG x, y;
        P->MultiPacket = 0;
        if (!P->Stick || !(p[0] & 0x40) || (p[1] == 0x7F && p[2] == 0x7F && p[4] == 0x7F)) return;
        x = (signed char)(((p[0] & 0x20) << 2) | (p[1] & 0x7F));
        y = (signed char)(((p[0] & 0x10) << 3) | (p[2] & 0x7F));
        /* a few models send the stick buttons here, not in the touch pad packets */
        if (p[3] & 0x07) P->AQuirk = 1;
        Ps2Stick(P, (UCHAR)(P->AQuirk ? p[3] & 0x07 : Ps2StickState(P)), x / 8, -(y / 8));
        return;
    }
    if (P->MaxX <= 0 || P->MaxY <= 0 ||
        (P->Ver == 5 && (P->Pkt[0] & 0x20) &&
         (P->XBits < 2 || P->XBits > 23 || P->YBits < 2 || P->YBits > 16))) {
        P->MultiPacket = 0;
        return;
    }
    UsbMemSet(&f, 0, sizeof(f));
    AlpsDecode(P, &f, P->Pkt);
    if (f.IsMp) {
        if (!P->MultiPacket) return;
#ifndef PS2_DOS9X
        if (P->PendingEpoch != P->PacketEpoch) P->PacketEpoch = 0;
#endif
        P->MultiPacket = 0;
        fingers = f.Fingers;
        AlpsDecode(P, &f, P->MultiData);
        if (Ps2AlpsBitmap(P, &f) == 0) fingers = 0;
    } else {
        P->MultiPacket = 0;
        if (f.StX > P->MaxX || f.StY > P->MaxY || (f.StX && f.StY && !f.Pressure))
            return;
        if (f.FirstMp) {
#ifndef PS2_DOS9X
            P->PendingEpoch = P->PacketEpoch;
#endif
            P->MultiPacket = 1;
            UsbMemCpy(P->MultiData, P->Pkt, 6);
            return;
        }
    }
    if (fingers < 2) {
        f.MtX[0] = f.StX;
        f.MtY[0] = f.StY;
        fingers = f.Pressure > 0 ? 1 : 0;
        P->SecondTouch = 0xFF;
    }
    if (P->Stick && !P->AQuirk) Ps2StickButtons(P, f.Ts);
    t[0].Id = 0; t[0].X = f.MtX[0]; t[0].Y = f.MtY[0];
    t[1].Id = 1; t[1].X = f.MtX[1]; t[1].Y = f.MtY[1];
    Ps2Frame(P, t, (ULONG)fingers, fingers >= 2 ? 2 : 1, f.Buttons);
}
#endif
