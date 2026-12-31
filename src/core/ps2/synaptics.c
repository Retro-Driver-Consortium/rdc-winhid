/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * synaptics.c - native protocols of PS/2 touch pads, after Linux
 * (drivers/input/mouse/synaptics.c, elantech.c, alps.c, psmouse-base.c):
 *
 *   Synaptics  identify / model / capabilities / extended capability
 *              queries, the older absolute format (synold.c),
 *              absolute mode with W mode (finger count, palm width),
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
 * pads are in the files of record 0027.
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

/* ------------------------------------------------------------------ */
/* Synaptics                                                          */
/* ------------------------------------------------------------------ */
#define SYN_MAJOR(i)        ((i) & 0x0F)
#define SYN_FULL(i)         ((((i) & 0x0F) << 8) | (((i) >> 16) & 0xFF))
#define SYN_NEWABS          BIT(7)      /* 0x03 */
#define SYN_EXTENDED        BIT(23)
#define SYN_MIDDLE          BIT(18)
#define SYN_PASS            BIT(7)
#define SYN_MULTIFINGER     BIT(1)
#define SYN_X_CLICKPAD      BIT(20)     /* 0x0c */
#define SYN_X_CLICKPAD2     BIT(8)      /* 0x0c: two button ClickPad */
#define SYN_X_ADV_GESTURE   BIT(19)
#define SYN_X_MAX           BIT(17)
#define SYN_X_MIN           BIT(13)
#define SYN_X_IMAGE         BIT(11)
#define SYN_X10_STICK_BTNS  BIT(16)     /* 0x10 */

static BOOLEAN SynQuery(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Q, UCHAR *R)
{
    if (P->Probe.reply_missing || !Ps2Sliced(Io, Q) || !Ps2ReadStatus(P, Io, R)) return FALSE;
#ifdef PS2_DOS9X
    Ps2DosSynQuery(Q, R);
#endif
    return TRUE;
}

int Ps2Synaptics(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    UCHAR r[3];
    ULONG req, flags = 0;
    int i;

    for (i = 0; i < 4; i++) {
        if (!Ps2Arg(Io, 0xE8, 0)) return PS2PAD_NONE;
    }
    if (!Ps2ReadStatus(P, Io, r) || r[1] != 0x47) {
        return PS2PAD_NONE;
    }
    P->Probe.family = PS2PAD_SYNAPTICS;
    P->Probe.version = (wh_u8)SYN_MAJOR(Ps2Be3(r));
    P->Probe.identity = Ps2Be3(r);
    P->Probe.status = WH_IO;
#ifdef PS2_DOS9X
    Ps2DosSynIdentify(Ps2Be3(r));
#endif
    if (!Ps2ProbeReset(P, Io) || !SynQuery(P, Io, 0x00, r) || r[1] != 0x47)
        return PS2PAD_NONE;
    P->Ident = Ps2Be3(r);
    Ps2PadName(P, "Synaptics");
    if (!SynQuery(P, Io, 0x03, r)) return PS2PAD_NONE;
    P->Model = Ps2Be3(r);
    if (SYN_FULL(P->Ident) >= 0x705 && SynQuery(P, Io, 0x01, r) && (r[0] & 0x02) && SynQuery(P, Io, 0x10, r)) {
        P->Ext10 = Ps2Be3(r);
    }
    if (!SynQuery(P, Io, 0x02, r)) return PS2PAD_NONE;
    P->Caps = Ps2Be3(r);
    if (SYN_FULL(P->Ident) < 0x705 && r[1] != 0x47) return PS2PAD_NONE;
    if (!(P->Caps & SYN_EXTENDED)) P->Caps = 0;
#ifdef PS2_DOS9X
    Ps2DosSynEvidence(P);
#endif
    req = (P->Caps & SYN_EXTENDED) ? (P->Caps >> 20) & 7 : 0;
    if (req >= 1 && SynQuery(P, Io, 0x09, r)) {
        P->ExtCap = Ps2Be3(r);
        if (((P->ExtCap >> 12) & 0x0F) > 8) P->ExtCap &= ~0xF000UL;
    }
    if (req >= 4 && SynQuery(P, Io, 0x0C, r)) {
        P->Ext0C = Ps2Be3(r);
    }
    /* Linux asks for the resolution from version 4 on; before it, only the
       pads with the new format are asked here. */
    if (!P->Probe.synchronized && (SYN_MAJOR(P->Ident) >= 4 || (P->Model & SYN_NEWABS)) &&
        SynQuery(P, Io, 0x08, r) &&
        r[0] && (r[1] & 0x80) && r[2]) {
        P->XRes = r[0];
        P->YRes = r[2];
    }
    P->MinX = 1472; P->MaxX = 5472;
    P->MinY = 1408; P->MaxY = 4448;
    if (SYN_MAJOR(P->Ident) >= 4) {
        if (req >= 5 && (P->Ext0C & SYN_X_MAX) && SynQuery(P, Io, 0x0D, r)) {
            LONG mx = ((LONG)r[0] << 5) | ((r[1] & 0x0F) << 1);
            LONG my = ((LONG)r[2] << 5) | ((r[1] & 0xF0) >> 3);
            P->MaxX = mx;
            P->MaxY = my;
        }
        if ((P->Ext0C & SYN_X_MIN) && (req >= 7 || SYN_FULL(P->Ident) == 0x801) && SynQuery(P, Io, 0x0F, r)) {
            LONG mx = ((LONG)r[0] << 5) | ((r[1] & 0x0F) << 1);
            LONG my = ((LONG)r[2] << 5) | ((r[1] & 0xF0) >> 3);
            P->MinX = mx;
            P->MinY = my;
        }
        if (P->MinX >= P->MaxX) {
            P->MinX = 1472;
            P->MaxX = 5472;
        }
        if (P->MinY >= P->MaxY) {
            P->MinY = 1408;
            P->MaxY = 4448;
        }
    }
    if (P->Probe.reply_missing) return PS2PAD_NONE;
    P->Agm = (UCHAR)((P->Ext0C & (SYN_X_ADV_GESTURE | SYN_X_IMAGE)) != 0);
    P->ClickPad = (UCHAR)((P->Ext0C & (SYN_X_CLICKPAD | SYN_X_CLICKPAD2)) != 0);
    if (P->Ext0C & 0x4000UL) P->CompanionAddress = 0x2C;
#ifdef PS2_DOS9X
    Ps2DosSynRange(P);
#else
    UsbFormat(P->Info, sizeof(P->Info), "Synaptics %u.%u, model %06x, caps %06x/%06x/%06x/%06x, x %d..%d y %d..%d",
           SYN_MAJOR(P->Ident), (P->Ident >> 16) & 0xFF, P->Model, P->Caps, P->ExtCap, P->Ext0C, P->Ext10,
           P->MinX, P->MaxX, P->MinY, P->MaxY);
#endif
    if (!(P->Model & SYN_NEWABS)) {
#if PS2_FAM_SYN_OLD
        if (!Ps2SynOldSetup(P, Io)) {
            UsbFormat(P->Info, sizeof(P->Info), "Synaptics with the old absolute format: set-up failed, relative mode");
            return PS2PAD_NONE;
        }
        P->Proto = PS2PAD_SYNAPTICS;
#ifndef PS2_DOS9X
        Ps2PadName(P, "Synaptics TouchPad");
#endif
        Ps2PadStart(P, PTP_PAD_ONEFINGER, Out, Ctx);
        return P->Proto;
#else
#ifdef PS2_DOS9X
        Ps2DosSynRefused(P);
#endif
        P->Probe.status = WH_UNSUPPORTED;
        UsbFormat(P->Info, sizeof(P->Info), "Synaptics with the old absolute format: relative mode");
        return PS2PAD_NONE;
#endif
    }
    /* Absolute mode, 80 packets/s, W mode when supported. */
    P->SynMode = 0x80 | 0x40;
    if (SYN_MAJOR(P->Ident) >= 4) P->SynMode |= 0x04;
    if (P->Caps & SYN_EXTENDED) P->SynMode |= 0x01;
    if (!Ps2Sliced(Io, P->SynMode) || !Ps2Arg(Io, 0xF3, 0x14)) {
        return PS2PAD_NONE;
    }
#ifdef PS2_DOS9X
    Ps2DosSynMode(P->SynMode);
#endif
    if (P->Agm && (!Ps2Sliced(Io, 0x03) || !Ps2Arg(Io, 0xF3, 0xC8))) {
        P->Agm = 0;
    }
    P->Stick = (UCHAR)((P->Caps & SYN_PASS) != 0);
    if (P->ClickPad) flags |= PTP_PAD_CLICKPAD;
    if (!(P->Caps & SYN_MULTIFINGER) && !P->Agm) flags |= PTP_PAD_ONEFINGER;
    if (P->Agm && !(P->Ext0C & SYN_X_IMAGE)) flags |= PTP_PAD_SEMIMT;
    P->Proto = PS2PAD_SYNAPTICS;
#ifndef PS2_DOS9X
    Ps2PadName(P, P->ClickPad ? "Synaptics ClickPad" : "Synaptics TouchPad");
#endif
    Ps2PadStart(P, flags, Out, Ctx);
    return P->Proto;
}

BOOLEAN Ps2SynValid(const PS2PAD *P, int I)
{
#if PS2_FAM_SYN_OLD
    if (P->Ver == PS2_SYN_OLDABS) return Ps2SynOldValid(P, I);
#endif
    if (I == 0) return (BOOLEAN)((P->Pkt[0] & 0xC0) == 0x80);
    if (I == 3) return (BOOLEAN)((P->Pkt[3] & 0xC0) == 0xC0);
    return TRUE;
}

#ifndef PS2_DOS9X
void Ps2SynGuestResult(PS2PAD *P, wh_s32 status)
{
    P->GuestEnableStatus = status;
    /* The guest's acknowledgement is the evidence of a stick (0013 s14.3).
       Windows can hold the interrupt that brings it back for longer than the
       wait: a TrackPoint that told its kind just before is there all the same.
       One that refuses its Enable does not report. */
    P->StickGuest = (UCHAR)(status == WH_OK || (status == WH_TIMEOUT && P->GuestNamed));
    if (!P->StickGuest)
        UsbFormat(P->Info, sizeof(P->Info), "pass-through port does not answer");
}
#endif

void Ps2SynPacket(PS2PAD *P)
{
    const UCHAR *b = P->Pkt;
    PTP_TOUCH t[4];
    LONG x, y;
    int z, w, n = 0;
    UCHAR btn, mid;

    w = ((b[0] & 0x30) >> 2) | ((b[0] & 0x04) >> 1) | ((b[3] & 0x04) >> 2);
    if ((b[0] & 0xFC) == 0x84 && (b[3] & 0xCC) == 0xC4) {
        if (P->Stick) {
#ifdef PS2_DOS9X
            if (PS2_STICK_FLAGS_VALID(b[1])) Ps2DosReport(b, 6);
#else
            if (P->GuestEnableStatus == WH_PENDING) {
                if (b[1] == 0xFA) Ps2SynGuestResult(P, WH_OK);
                else if (b[1] == 0xFC || b[1] == 0xFE) Ps2SynGuestResult(P, WH_NACK);
            } else if (P->GuestNamed && P->GuestEnableStatus == WH_TIMEOUT &&
                       (b[1] == 0xFC || b[1] == 0xFE)) {
                Ps2SynGuestResult(P, WH_NACK);          /* the late answer of a named stick */
            } else if (P->GuestNamed && P->GuestEnableStatus != WH_OK &&
                       (b[1] == 0xFA || PS2_STICK_FLAGS_VALID(b[1]))) {
                Ps2SynGuestResult(P, WH_OK);            /* one that moves is there, whatever it said */
            }
#endif
            Ps2StickPacket(P, b[1], b[4], b[5]);
            return;
        }
#ifdef PS2_DOS9X
    } else {
        Ps2DosReport(b, 6);
#endif
    }
    if (P->Agm && w == 2) {
        int type = (b[5] & 0x30) >> 4;
        if (type == 1) {
            P->AgmX = (LONG)((((b[4] & 0x0F) << 8) | b[1]) << 1);
            P->AgmY = (LONG)((((b[4] & 0xF0) << 4) | b[2]) << 1);
#ifndef PS2_DOS9X
            P->PendingEpoch = P->PacketEpoch;
#endif
            P->AgmValid = 1;
        } else if (type == 2) {
#ifndef PS2_DOS9X
            P->AgmCountEpoch = P->PacketEpoch;
#endif
            P->AgmCount = b[1];
        }
        return;
    }
    x = ((b[3] & 0x10) << 8) | ((b[1] & 0x0F) << 8) | b[4];
    y = ((b[3] & 0x20) << 7) | ((b[1] & 0xF0) << 4) | b[5];
    z = b[2];
    P->Pressure = (UCHAR)z;
    mid = (UCHAR)((b[0] ^ b[3]) & 0x01);
    btn = (UCHAR)(b[0] & 0x03);
    if (P->ClickPad) {
        /* the one button ClickPad's button comes as the middle bit, a two button one's as left /
           right; some report it in the left bit too */
        btn = (UCHAR)((b[0] & 0x03) | mid);
    } else if (P->Caps & SYN_MIDDLE) {
        btn |= (UCHAR)(mid << 2);
    }
    if (((P->ExtCap >> 12) & 0x0F) > 0 && ((b[0] ^ b[3]) & 0x02) && (P->Ext10 & SYN_X10_STICK_BTNS)) {
        /* trackpoint buttons wired to the pad */
        ULONG bits = ((((P->ExtCap >> 12) & 0x0F) + 1) >> 1), mask = (1UL << bits) - 1;
        ULONG eb = (b[4] & mask) | ((b[5] & mask) << bits);
        Ps2StickButtons(P, (UCHAR)((eb & 1) | ((eb & 4) >> 1) | ((eb & 2) << 1)));
    }
    if (x > 8176) x -= 8192; else if (x == 8176) x = 6143;
    if (y > 8176) y -= 8192; else if (y == 8176) y = 6143;
    /* An invalid primary coordinate ends the contact even in image mode. */
#ifdef PS2_DOS9X
    P->Touching = (UCHAR)(x > 1 && z >= (P->Touching ? 25 : 30));
#else
    P->Touching = (UCHAR)(x > 1 && z >= (P->Touching ? 25 : 31));
#endif
    if (P->Touching) {
        if (P->Ext0C & SYN_X_IMAGE)
            n = w >= 4 ? 1 : w == 0 ? 2 : w == 1 ? (P->AgmCount ? P->AgmCount : 3) : 4;
        else if ((P->Caps & SYN_EXTENDED) && w <= 1 && ((P->Caps & SYN_MULTIFINGER) || P->Agm))
            n = w + 2;
        else
            n = 1;
    }
#ifndef PS2_DOS9X
    if ((P->Ext0C & SYN_X_IMAGE) && P->Touching && w == 1 && P->AgmCount &&
        P->AgmCountEpoch != P->PacketEpoch)
        P->PacketEpoch = 0;
#endif
    if (n < 2) {
        P->AgmValid = 0;
        P->AgmCount = 0;
    }
    if (n > 4) n = 4;
    t[0].Id = 0;
    t[0].X = x;
    t[0].Y = P->MaxY + P->MinY - y;                     /* Synaptics: y grows upwards */
    if (n >= 2) {
        int i = 1;

        if (P->Agm && P->AgmValid) {
#ifndef PS2_DOS9X
            if (P->PendingEpoch != P->PacketEpoch) P->PacketEpoch = 0;
#endif
            P->AgmValid = 0;
            t[i].Id = 1;
            t[i].X = P->AgmX;
            t[i].Y = P->MaxY + P->MinY - P->AgmY;
            i++;
        }
        for (; i < n; i++) {
            t[i] = t[i - 1];
            t[i].Id = (ULONG)(2 + i);
        }
    }
    Ps2Frame(P, t, (ULONG)n, (ULONG)n, btn);
}
