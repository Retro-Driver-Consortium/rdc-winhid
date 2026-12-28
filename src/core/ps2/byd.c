/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * byd.c - BYD touch pads, record 0027 section 6.5: never probed, used only
 * when the device's setting names the family (P->Select).
 * The set-up and the packets are ported from Linux v6.12
 * drivers/input/mouse/byd.c, with that driver's notice:
 *
 * BYD TouchPad PS/2 mouse driver
 *
 * Copyright (C) 2015 Chris Diamand <chris@diamand.org>
 * Copyright (C) 2015 Richard Pospesel
 * Copyright (C) 2015 Tai Chi Minh Ralph Eastwood
 * Copyright (C) 2015 Martin Wimpress
 * Copyright (C) 2015 Jay Kuri
 *
 * The framing and the delivery to the touch pad engine are this repository's.
 */
#include "ps2priv.h"

#if PS2_FAM_BYD

/* Absolute packets have one byte per axis; the pad is 101.6 x 60.1 mm. */
#define BYD_MAX_X       11264
#define BYD_MAX_Y       6656
#define BYD_RES         111
#define BYD_DT          11          /* pad units per count of a relative packet */
#define BYD_TOUCH_MS    64
#define BYD_GAP_MS      40

/* byd_detect: true of nearly every PS/2 mouse, so it only confirms the setting */
static BOOLEAN BydDetect(PS2PAD *P, const PS2PAD_IO *Io)
{
    UCHAR r[3];

    return (BOOLEAN)(Ps2Arg(Io, 0xE8, 3) && Ps2Arg(Io, 0xE8, 3) && Ps2Arg(Io, 0xE8, 3) && Ps2Arg(Io, 0xE8, 3) &&
                     Ps2ReadStatus(P, Io, r) && r[1] == 3 && r[2] == 100);
}

/* byd_init and byd_reset_touchpad */
static BOOLEAN BydSetup(PS2PAD *P, const PS2PAD_IO *Io)
{
    static const UCHAR seq[][2] = {
        { 0xF3, 200 }, { 0xF3, 100 }, { 0xF3, 80 },     /* the wheel knock: four-byte packets */
        { 0xF2, 0 }, { 0xF4, 0 },
        { 0xE2, 0x00 }, { 0xE0, 0x02 }, { 0xE0, 0x01 }, /* the last answers with four bytes */
        { 0xD3, 0x01 },                                 /* right handed */
        { 0xD0, 0x04 },                                 /* physical buttons as they are */
        { 0xD4, 0x02 },                                 /* tap off */
        { 0xD7, 0x04 }, { 0xD8, 0x04 },                 /* one-finger scrolling off */
        { 0xDB, 0x01 },                                 /* edge motion off */
        { 0xDE, 0x00 },                                 /* palm check */
        { 0xE3, 0x02 },                                 /* multitouch gestures off */
        { 0xD2, 0x04 }, { 0xE5, 0x04 },                 /* two-finger scrolling off */
        { 0xDC, 0x00 }, { 0xDD, 0x00 }, { 0xDF, 0x00 }, { 0xE1, 0x00 }, /* edge regions */
        { 0xD1, 0x02 },                                 /* absolute mode */
        { 0xE0, 0x00 }, { 0xE2, 0x01 }
    };
    UCHAR r[4];
    unsigned i;

    if (!Ps2ProbeReset(P, Io)) return FALSE;
    for (i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        UCHAR c = seq[i][0], a = seq[i][1];
        BOOLEAN ok;

        if (c == 0xF2) ok = Ps2ReadReply(P, Io, c, r, 1);
        else if (c == 0xF4) ok = Ps2Cmd(Io, c);
        else if (c == 0xE0 && a == 0x01) ok = (BOOLEAN)(Ps2Cmd(Io, c) && Ps2ReadReply(P, Io, a, r, 4));
        else ok = Ps2Arg(Io, c, a);
        if (!ok) return FALSE;
    }
    return Ps2Cmd(Io, 0xF5);                            /* the caller turns reporting on */
}

static void BydFrame(PS2PAD *P)
{
    PTP_TOUCH t;

    t.Id = 0;
    t.X = P->Fam.Byd.X;
    t.Y = P->Fam.Byd.Y;
    Ps2EngineFrame(P, &t, P->Fam.Byd.Touch, P->Fam.Byd.Buttons);
}

/* byd_clear_touch: the pad does not report a lift. The next touch without a
   start packet begins at the centre. */
void Ps2BydTick(PS2PAD *P, ULONG Now)
{
    if (!P->Fam.Byd.Touch || (LONG)(Now - P->Fam.Byd.LastTouch) < BYD_TOUCH_MS) return;
    P->Fam.Byd.Touch = 0;
#ifndef PS2_DOS9X
    P->PacketEpoch = 0;
#endif
    BydFrame(P);
    P->Fam.Byd.X = BYD_MAX_X / 2;
    P->Fam.Byd.Y = BYD_MAX_Y / 2;
}

static void BydPacket(PS2PAD *P, ULONG Now)
{
    const UCHAR *p = P->Pkt;

    if (p[3] == 0xF8) {
        /* An absolute packet counts at the start of a touch only. One that
           follows the last touch too closely moves without touching. */
        if (!P->Fam.Byd.Touch) {
            P->Fam.Byd.Touch = (UCHAR)(!P->Fam.Byd.Seen || (LONG)(Now - P->Fam.Byd.LastTouch) > BYD_TOUCH_MS);
            P->Fam.Byd.X = (LONG)p[1] * (BYD_MAX_X / 256);
            P->Fam.Byd.Y = (LONG)(255 - p[2]) * (BYD_MAX_Y / 256);
        }
    } else {
        P->Fam.Byd.X += ((LONG)p[1] - (p[0] & 0x10 ? 256 : 0)) * BYD_DT;
        P->Fam.Byd.Y -= ((LONG)p[2] - (p[0] & 0x20 ? 256 : 0)) * BYD_DT;
        P->Fam.Byd.Touch = 1;
    }
    P->Fam.Byd.Buttons = (UCHAR)(p[0] & 3);
    BydFrame(P);
    if (P->Fam.Byd.Touch) {
        P->Fam.Byd.Seen = 1;
        P->Fam.Byd.LastTouch = Now;
    }
}

/* The gesture, edge and corner packets. Linux drops them. */
static BOOLEAN BydGesture(UCHAR Code)
{
    static const UCHAR code[] = {
        0xD8, 0x28, 0x29, 0xD7, 0x2A, 0x2B, 0xD5, 0xD6, 0x2C, 0x2D, 0xD3, 0xD4, 0x33, 0xCD,
        0x35, 0x36, 0xCA, 0xCB, 0xD2, 0x2E, 0x2F, 0x37, 0x30, 0xD0, 0xC9
    };
    unsigned i;

    for (i = 0; i < sizeof(code) && code[i] != Code; i++) {}
    return (BOOLEAN)(i < sizeof(code));
}

/* A touch ends by time alone, so nothing here pairs packets. */
void Ps2BydLost(PS2PAD *P)
{
    (void)P;
}

/* Bit 3 of the first byte is set, and the last byte names the packet. */
void Ps2BydByte(PS2PAD *P, UCHAR B, ULONG Now)
{
    unsigned i;

    Ps2BydTick(P, Now);
    if (Now - P->LastByteMs > BYD_GAP_MS && P->Count) {
        P->Count = 0;
        P->WireErrors++;
    }
    P->LastByteMs = Now;
#ifndef PS2_DOS9X
    P->PktEpoch[P->Count] = P->ByteEpoch;
#endif
    P->Pkt[P->Count++] = B;
    while (P->Count && (!(P->Pkt[0] & 0x08) || (P->Count == 4 && P->Pkt[3] != 0xF8 && P->Pkt[3] != 0x00 &&
                                                !BydGesture(P->Pkt[3])))) {
        P->WireErrors++;
        P->Resyncs++;
        P->Count--;
        for (i = 0; i < P->Count; i++) {
            P->Pkt[i] = P->Pkt[i + 1];
#ifndef PS2_DOS9X
            P->PktEpoch[i] = P->PktEpoch[i + 1];
#endif
        }
    }
    if (P->Count < 4) return;
    P->Count = 0;
#ifndef PS2_DOS9X
    /* The frame's epoch is that of its bytes, or none when they differ. */
    P->PacketEpoch = P->PktEpoch[0];
    for (i = 1; i < 4; i++) {
        if (P->PktEpoch[i] != P->PacketEpoch) P->PacketEpoch = 0;
    }
#endif
    P->WirePackets++;
#ifdef PS2_DOS9X
    Ps2DosReport(P->Pkt, 4);
#endif
    if (P->Pkt[3] == 0xF8 || P->Pkt[3] == 0x00) BydPacket(P, Now);
}
#endif

/* The set-up of a device whose setting names BYD. Whatever the outcome, no
   other probe follows. */
int Ps2Byd(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    P->Probe.family = PS2PAD_BYD;
    Ps2PadName(P, "BYD");
#if PS2_FAM_BYD
    if (BydDetect(P, Io) && BydSetup(P, Io)) {
        P->MaxX = BYD_MAX_X;
        P->MaxY = BYD_MAX_Y;
        P->XRes = P->YRes = BYD_RES;
        UsbFormat(P->Info, sizeof(P->Info), "BYD touch pad (selected)");
        P->Proto = PS2PAD_BYD;
        Ps2PadStart(P, PTP_PAD_ONEFINGER, Out, Ctx);
        if (P->Proto == PS2PAD_NONE) P->Probe.status = WH_NO_MEMORY;
        return P->Proto;
    }
    UsbFormat(P->Info, sizeof(P->Info), "BYD touch pad (selected): set-up failed, plain mouse");
#else
    (void)Io; (void)Out; (void)Ctx;
    UsbFormat(P->Info, sizeof(P->Info), "BYD touch pad (selected): not built in, plain mouse");
#endif
    if (P->Probe.status == WH_ABSENT) P->Probe.status = WH_UNSUPPORTED;
    return PS2PAD_NONE;
}
