/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * alps_v4.c - ALPS v4 set-up and packets, record 0027 section 4.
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

#if PS2_FAM_ALPS_V4

/* The v4 encoding of nibble 0 is F4, and F5 announces a register address
   (alps_v4_nibble_commands, addr_command). */
static BOOLEAN V4Nibble(PS2PAD *P, const PS2PAD_IO *Io, int N)
{
    return N ? Ps2AlpsNibble(P, Io, N) : Ps2Cmd(Io, 0xF4);
}

static BOOLEAN V4Addr(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Addr)
{
    int i;

    if (!Ps2Cmd(Io, 0xF5)) return FALSE;
    for (i = 12; i >= 0; i -= 4) {
        if (!V4Nibble(P, Io, (Addr >> i) & 0x0F)) return FALSE;
    }
    return TRUE;
}

static BOOLEAN V4Write(PS2PAD *P, const PS2PAD_IO *Io, int Val)
{
    return (BOOLEAN)(V4Nibble(P, Io, (Val >> 4) & 0x0F) && V4Nibble(P, Io, Val & 0x0F));
}

/* alps_hw_init_v4 */
static BOOLEAN V4Registers(PS2PAD *P, const PS2PAD_IO *Io)
{
    static const struct { wh_u16 Addr; UCHAR Val; } reg[] = {
        { 0x0007, 0x8C }, { 0x0149, 0x03 }, { 0x0160, 0x03 }, { 0x017F, 0x15 },
        { 0x0151, 0x01 }, { 0x0168, 0x03 }, { 0x014A, 0x03 }, { 0x0161, 0x03 }
    };
    UCHAR r[3];
    unsigned int i;

    /* absolute mode: bit 1 of register 0004 */
    if (!V4Addr(P, Io, 0x0004) || !Ps2ReadStatus(P, Io, r) || r[0] != 0x00 || r[1] != 0x04 ||
        !V4Write(P, Io, r[2] | 0x02)) return FALSE;
    for (i = 0; i < sizeof(reg) / sizeof(reg[0]); i++) {
        if (!V4Addr(P, Io, reg[i].Addr) || !V4Write(P, Io, reg[i].Val)) return FALSE;
    }
    return TRUE;
}

BOOLEAN Ps2AlpsV4Setup(PS2PAD *P, const PS2PAD_IO *Io)
{
    UCHAR id;
    BOOLEAN ok;

    P->Byte0 = P->Mask0 = 0x8F;
    P->MaxX = 2000; P->MaxY = 1400;
    P->XBits = 15; P->YBits = 11;
    P->AlpsSync = TRUE;
    ok = (BOOLEAN)(Ps2AlpsEnter(P, Io) && V4Registers(P, Io));
    /* a pad left in command mode would stay unusable until it is reset */
    if (!Ps2AlpsExit(P, Io) || !ok) return FALSE;
    /* C8, 64, 50 and Get Device ID change the reports from 9 to 8 bytes */
    return (BOOLEAN)(Ps2Arg(Io, 0xF3, 0xC8) && Ps2Arg(Io, 0xF3, 0x64) && Ps2Arg(Io, 0xF3, 0x50) &&
                     Ps2ReadReply(P, Io, 0xF2, &id, 1) && Ps2Arg(Io, 0xF3, 0x64));
}

/* The stream broke, by a gap, lost input or a refused byte: the contacts of
   the last bitmap no longer hold. Linux keeps them, and so a lifted finger,
   until the next whole bitmap. */
void Ps2AlpsV4Lost(PS2PAD *P)
{
    P->Fam.AlpsV4.Fingers = 0;
}

/* alps_process_packet_v4: three reports carry one 6-byte finger bitmap in
   their last two bytes; bit 6 of byte 6 marks the first of them. */
void Ps2AlpsV4(PS2PAD *P)
{
    const UCHAR *p = P->Pkt, *md = P->MultiData;
    ALPS_F f;
    PTP_TOUCH t[4];
    int fingers;

    if ((p[6] & 0x40) || P->MultiPacket > 2) P->MultiPacket = 0;
    P->MultiData[2 * P->MultiPacket] = p[6];
    P->MultiData[2 * P->MultiPacket + 1] = p[7];
#ifndef PS2_DOS9X
    if (!P->MultiPacket) P->PendingEpoch = P->PacketEpoch;
    else if (P->PendingEpoch != P->PacketEpoch) P->PendingEpoch = 0;
#endif

    UsbMemSet(&f, 0, sizeof(f));
    f.Buttons = (UCHAR)(p[4] & 0x03);
    f.StX = ((p[1] & 0x7F) << 4) | ((p[3] & 0x30) >> 2) | ((p[0] & 0x30) >> 4);
    f.StY = ((p[2] & 0x7F) << 4) | (p[3] & 0x0F);
    f.Pressure = p[5] & 0x7F;

    if (++P->MultiPacket > 2) {
        P->MultiPacket = 0;
        f.XMap = ((md[2] & 0x1FUL) << 10) | ((md[3] & 0x60UL) << 3) |
                 ((md[0] & 0x3FUL) << 2) | ((md[1] & 0x60UL) >> 5);
        f.YMap = ((md[5] & 0x01UL) << 10) | ((md[3] & 0x1FUL) << 5) | (md[1] & 0x1FUL);
        P->Fam.AlpsV4.Fingers = (UCHAR)Ps2AlpsBitmap(P, &f);
        P->Fam.AlpsV4.MtX[0] = f.MtX[0]; P->Fam.AlpsV4.MtY[0] = f.MtY[0];
        P->Fam.AlpsV4.MtX[1] = f.MtX[1]; P->Fam.AlpsV4.MtY[1] = f.MtY[1];
#ifndef PS2_DOS9X
        P->Fam.AlpsV4.Epoch = P->PendingEpoch;
#endif
    }

    /* As Linux, the two contacts of a bitmap are repeated until the next
       bitmap; one finger follows the position of every report. */
    fingers = P->Fam.AlpsV4.Fingers;
    if (fingers < 2) {
        t[0].X = f.StX; t[0].Y = f.StY;
        fingers = f.Pressure > 0 ? 1 : 0;
        P->SecondTouch = 0xFF;
    } else {
        t[0].X = P->Fam.AlpsV4.MtX[0]; t[0].Y = P->Fam.AlpsV4.MtY[0];
        t[1].X = P->Fam.AlpsV4.MtX[1]; t[1].Y = P->Fam.AlpsV4.MtY[1];
#ifndef PS2_DOS9X
        if (P->Fam.AlpsV4.Epoch != P->PacketEpoch) P->PacketEpoch = 0;
#endif
    }
    t[0].Id = 0;
    t[1].Id = 1;
    Ps2Frame(P, t, (ULONG)fingers, fingers >= 2 ? 2 : 1, f.Buttons);
}
#endif
