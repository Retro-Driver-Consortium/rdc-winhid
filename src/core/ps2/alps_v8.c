/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * alps_v8.c - ALPS v8 (SS4, SS5) set-up and packets, record 0027 section 4.
 * Ported from Linux v6.12 drivers/input/mouse/alps.c and alps.h, whose notice is:
 *
 * ALPS touchpad PS/2 mouse driver
 *
 * Copyright (c) 2003 Neil Brown <neilb@cse.unsw.edu.au>
 * Copyright (c) 2003-2005 Peter Osterlund <petero2@telia.com>
 * Copyright (c) 2004 Dmitry Torokhov <dtor@mail.ru>
 * Copyright (c) 2005 Vojtech Pavlik <vojtech@suse.cz>
 * Copyright (c) 2009 Sebastian Kapfer <sebastian_kapfer@gmx.net>
 *
 * ALPS detection, tap switching and status querying info is taken from
 * tpconfig utility (by C. Scott Ananian and Bruce Kall).
 */
#include "ps2priv.h"

#if PS2_FAM_ALPS_V8

/* alps_get_otp_values_ss4_v2, alps_update_device_area_ss4_v2 and
   alps_update_btn_info_ss4_v2 */
static BOOLEAN V8Geometry(PS2PAD *P, const PS2PAD_IO *Io, BOOLEAN Ss5, BOOLEAN *Dual)
{
    UCHAR otp0[3], otp1[3];
    LONG nx, ny, count, xpitch, ypitch;

    if (!Ps2Cmd(Io, 0xF0) || !Ps2Cmd(Io, 0xF0) || !Ps2ReadStatus(P, Io, otp1) ||
        !Ps2Cmd(Io, 0xEA) || !Ps2Cmd(Io, 0xEA) || !Ps2ReadStatus(P, Io, otp0)) return FALSE;
    if (Ss5) {
        nx = 16 + (otp0[2] & 0x0F);
        ny = 5 + ((otp0[2] >> 4) & 0x0F);
        count = 128;
        xpitch = (otp0[1] & 0x0F) + 37;                 /* 0.1 mm */
        ypitch = ((otp0[1] >> 4) & 0x0F) + 37;
        if ((otp1[0] >> 1) & 0x01) P->AFlags |= ALPS_BUTTONPAD;
        *Dual = (BOOLEAN)((otp0[0] >> 4) & 0x01);
    } else {
        nx = 7 + (otp1[0] & 0x0F);
        ny = 7 + ((otp1[0] >> 4) & 0x0F);
        count = 256;
        xpitch = ((otp1[2] >> 2) & 0x07) + 50;
        ypitch = ((otp1[2] >> 5) & 0x07) + 50;
        if ((otp1[1] >> 3) & 0x01) P->AFlags |= ALPS_BUTTONPAD;
        *Dual = FALSE;
    }
    P->MaxX = (nx - 1) * count;
    P->MaxY = (ny - 1) * count;
    P->XRes = P->MaxX * 10 / (xpitch * (nx - 1));       /* units/mm */
    P->YRes = P->MaxY * 10 / (ypitch * (ny - 1));
    return TRUE;
}

/* The ThinkPad L and E sticks show in register 00D7 only
   (alps_update_dual_info_ss4_v2). An unreadable register with a clean exit
   means no stick. The F4 that follows it in Linux is left to the caller, as
   everywhere here, because reports would mix with the replies below. */
static BOOLEAN V8HiddenStick(PS2PAD *P, const PS2PAD_IO *Io, BOOLEAN *Dual)
{
    int v = 0;

    if (Ps2AlpsExit(P, Io) && Ps2AlpsEnter(P, Io)) v = Ps2AlpsReadReg(P, Io, 0x00D7);
    if (!Ps2AlpsExit(P, Io)) {
        P->Probe.route_uncertain = 1;
        return FALSE;
    }
    *Dual = (BOOLEAN)(v == 0x0C || v == 0x1D);
    return TRUE;
}

BOOLEAN Ps2AlpsV8Setup(PS2PAD *P, const PS2PAD_IO *Io)
{
    BOOLEAN ss5 = (BOOLEAN)(P->Probe.identity == ALPS_E7_SS5), dual, ok;

    P->Byte0 = P->Mask0 = 0x18;
    P->AlpsSync = TRUE;
    if (!V8Geometry(P, Io, ss5, &dual)) return FALSE;
    if (ss5 && !dual && !V8HiddenStick(P, Io, &dual)) return FALSE;
    if (dual) P->AFlags |= ALPS_DUALPOINT;

    /* alps_hw_init_ss4_v2: absolute mode, then register 001D against noise packets */
    if (!Ps2Cmd(Io, 0xEA) || !Ps2Cmd(Io, 0xEA) || !Ps2Arg(Io, 0xF3, 0x64) || !Ps2Arg(Io, 0xF3, 0x28))
        return FALSE;
    ok = (BOOLEAN)(Ps2AlpsExit(P, Io) && Ps2AlpsEnter(P, Io) && Ps2AlpsWriteReg(P, Io, 0x001D, 0x20));
    return (BOOLEAN)(Ps2AlpsExit(P, Io) && ok);
}

typedef struct _V8_F {
    LONG    X[4], Y[4];
    int     Fingers;
    UCHAR   FirstMp, IsMp, Buttons;
} V8_F;

#define V8_ONE      0x00                /* one finger, buttons only, or idle */
#define V8_TWO      0x10                /* the first two contacts */
#define V8_STICK    0x20
#define V8_MULTI    0x30                /* the third and fourth contact */
#define V8_KIND(p)  ((p)[3] & 0x30)

static BOOLEAN V8Idle(const UCHAR *p)
{
    return (BOOLEAN)(p[0] == 0x18 && p[1] == 0x10 && p[2] == 0x00 && (p[3] & 0x88) == 0x08 &&
                     p[4] == 0x10 && p[5] == 0x00);
}

/* one contact of a two-contact packet; q is its three bytes
   (SS4_STD_MF, SS4_BTL_MF and their SS4_PLUS forms) */
static void V8Contact(const PS2PAD *P, const UCHAR *q, LONG *X, LONG *Y)
{
    BOOLEAN pad = (BOOLEAN)((P->AFlags & ALPS_BUTTONPAD) != 0);

    if (P->Probe.identity == ALPS_E7_SS5) {
        *X = ((q[0] << 4) & 0x0070) | ((q[1] << 4) & 0x0F80);
        if (pad) *X |= (q[0] >> 4) & 0x0008;
    } else {
        *X = ((q[0] << 5) & 0x00E0) | ((q[1] << 5) & 0x1F00);
        if (pad) *X |= (q[0] >> 3) & 0x0010;
    }
    *Y = ((q[1] << 3) & 0x0010) | ((q[2] << 5) & 0x01E0) | ((q[2] << 4) & 0x0E00);
    if (pad) *Y |= (q[0] >> 3) & 0x0008;
}

/* alps_decode_ss4_v2; a multi-contact packet and the one before it are
   decoded into the same fields, the later one first */
static void V8Decode(const PS2PAD *P, V8_F *F, const UCHAR *p)
{
    BOOLEAN pad = (BOOLEAN)((P->AFlags & ALPS_BUTTONPAD) != 0);
    LONG nox, noy;

    switch (V8_KIND(p)) {
    case V8_ONE:
        if (V8Idle(p)) {
            UsbMemSet(F, 0, sizeof(*F));
            break;
        }
        F->X[0] = (p[0] & 0x0007) | ((p[1] << 3) & 0x0078) | ((p[1] << 2) & 0x0380) | ((p[2] << 5) & 0x1C00);
        F->Y[0] = (p[2] & 0x000F) | ((p[3] >> 2) & 0x0030) | ((p[4] << 6) & 0x03C0) | ((p[4] << 5) & 0x0C00);
        /* A held button without a touch reports no pressure: no contact. */
        F->Fingers = (((p[5] & 0x0F) | ((p[5] >> 1) & 0x70) | (p[4] & 0x80)) * 2) & 0x7F ? 1 : 0;
        F->FirstMp = F->IsMp = 0;
        break;
    case V8_TWO:
        V8Contact(P, p, &F->X[0], &F->Y[0]);
        V8Contact(P, p + 3, &F->X[1], &F->Y[1]);
        F->FirstMp = (UCHAR)((p[2] & 0x10) != 0);       /* more contacts follow */
        if (!F->FirstMp) F->Fingers = 2;
        F->IsMp = 0;
        break;
    case V8_MULTI:
        V8Contact(P, p, &F->X[2], &F->Y[2]);
        V8Contact(P, p + 3, &F->X[3], &F->Y[3]);
        F->FirstMp = 0;
        F->IsMp = 1;
        /* the marks of an absent fourth contact */
        if (P->Probe.identity == ALPS_E7_SS5) nox = pad ? 4088 : 4080;
        else nox = pad ? 8176 : 8160;
        noy = pad ? 4088 : 4080;
        if (p[2] & 0x10) {
            F->Fingers = 5;
        } else if (F->X[3] == nox && F->Y[3] == noy) {
            F->X[3] = F->Y[3] = 0;
            F->Fingers = 3;
        } else {
            F->Fingers = 4;
        }
        break;
    default:                                            /* the stick, see Ps2AlpsV8 */
        F->FirstMp = F->IsMp = 0;
        return;
    }
    F->Buttons = (UCHAR)((p[0] >> 5) & (pad ? 0x01 : 0x07));
}

/* alps_process_packet_ss4_v2 */
void Ps2AlpsV8(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    V8_F f;
    PTP_TOUCH t[4];
    int i, have;

    UsbMemSet(&f, 0, sizeof(f));
    V8Decode(P, &f, p);
    if (P->MultiPacket) {
        P->MultiPacket = 0;
        if (f.IsMp) {
            V8Decode(P, &f, P->MultiData);
            f.FirstMp = 0;
#ifndef PS2_DOS9X
            if (P->PendingEpoch != P->PacketEpoch) P->PacketEpoch = 0;
#endif
        }
    }
    if (f.IsMp) return;                                 /* a later packet without its first one */
    if (f.FirstMp) {
#ifndef PS2_DOS9X
        P->PendingEpoch = P->PacketEpoch;
#endif
        P->MultiPacket = 1;
        UsbMemCpy(P->MultiData, p, 6);
        return;
    }
    if (V8_KIND(p) == V8_STICK) {
        if (P->Stick) Ps2Stick(P, (UCHAR)((p[0] >> 5) & 7),
                               (signed char)(((p[0] & 0x01) << 7) | (p[1] & 0x7F)),
                               -(LONG)(signed char)(((p[3] & 0x01) << 7) | (p[2] & 0x7F)));
        return;
    }
    have = f.Fingers < 4 ? f.Fingers : 4;
    for (i = 0; i < have; i++) {
        t[i].Id = (ULONG)i;
        t[i].X = f.X[i];
        t[i].Y = f.Y[i];
    }
    Ps2Frame(P, t, (ULONG)f.Fingers, (ULONG)have, f.Buttons);
}
#endif
