/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * sentelic.c - Sentelic Finger Sensing Pad, record 0027 section 6.3.
 * The register access, the two set-up paths and the packet layouts are ported
 * from Linux v6.12 drivers/input/mouse/sentelic.c and sentelic.h (there
 * GPL-2.0-or-later), with that driver's notice:
 *
 * Finger Sensing Pad PS/2 mouse driver.
 *
 * Copyright (C) 2005-2007 Asia Vital Components Co., Ltd.
 * Copyright (C) 2005-2012 Tai-hwa Liang, Sentelic Corporation.
 *
 * The framing, the split of extra buttons and horizontal scrolling and the
 * delivery to the touch pad engine are this repository's.
 */
#include "ps2priv.h"

#if PS2_FAM_SENTELIC

#define FSP_DEVICE_ID       0x00
#define FSP_VERSION         0x01
#define FSP_REVISION        0x04
#define FSP_SYSCTL1         0x10
#define FSP_EN_REG_CLK      0x20
#define FSP_TMOD_STATUS     0x20
#define FSP_OPC_QDOWN       0x31
#define FSP_EN_OPC_TAG      0x80
#define FSP_SYSCTL5         0x40
#define FSP_EN_MSID6        0x02
#define FSP_EN_MSID7        0x04
#define FSP_EN_MSID8        0x08
#define FSP_EN_AUTO_MSID8   0x20
#define FSP_EN_PKT_G0       0x40
#define FSP_ONPAD_CTL       0x43
#define FSP_ONPAD_ENABLE    0x01
#define FSP_FIX_VSCR        0x08
#define FSP_FIX_HSCR        0x20
#define FSP_SWC1            0x90
#define FSP_SWC1_ABSOLUTE   0x1D    /* one and two fingers, finger up, continuous */
#define FSP_STL3888_C0      0xE0

#define FSP_GAP_MS          40

/* The pad refuses both bytes after each of these sample rate commands (FE,
   then FC), so they may be sent once only. Every register access starts here,
   so none starts while an earlier read owes reply bytes. */
static BOOLEAN FspPair(PS2PAD *P, const PS2PAD_IO *Io, UCHAR First, UCHAR Second)
{
    if (P->Probe.reply_missing || !Ps2Cmd(Io, 0xF3)) return FALSE;
    (void)wh_ps2_send_once(Io, First);
    (void)wh_ps2_send_once(Io, Second);
    return TRUE;
}

/* fsp_reg_read; reporting is off throughout the probe. Linux also disguises
   register numbers that are a sample rate or a command; none here is one. */
static BOOLEAN FspRead(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Reg, UCHAR *Value)
{
    UCHAR r[3];

    if (!FspPair(P, Io, 0x66, 0x88) || !FspPair(P, Io, 0x66, Reg) || !Ps2ReadStatus(P, Io, r)) return FALSE;
    *Value = r[2];
    return TRUE;
}

/* fsp_reg_write: a value that is a sample rate goes out with its nibbles
   swapped, one that is a command inverted */
static BOOLEAN FspWrite(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Reg, UCHAR Value)
{
    UCHAR code = 0x33;

    switch (Value) {
    case 0xE9: case 0xEE: case 0xF2: case 0xFF:
        code = 0x47;
        Value = (UCHAR)~Value;
        break;
    case 10: case 20: case 40: case 60: case 80: case 100: case 200:
        code = 0x44;
        Value = (UCHAR)((Value >> 4) | (Value << 4));
        break;
    }
    return (BOOLEAN)(FspPair(P, Io, 0x55, Reg) && FspPair(P, Io, code, Value));
}

static BOOLEAN FspSet(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Reg, UCHAR Bits)
{
    UCHAR v;

    return (BOOLEAN)(FspRead(P, Io, Reg, &v) && FspWrite(P, Io, Reg, (UCHAR)(v | Bits)));
}

/* The branch of fsp_activate_protocol for hardware before Cx: relative
   packets, on-pad clicks tagged, vertical and horizontal on-pad scrolling. */
static BOOLEAN FspRelative(PS2PAD *P, const PS2PAD_IO *Io)
{
    UCHAR mode, layout, v, clock;

    if (!FspRead(P, Io, FSP_SYSCTL5, &mode) || !FspRead(P, Io, FSP_TMOD_STATUS, &layout)) return FALSE;
    mode &= (UCHAR)~(FSP_EN_MSID7 | FSP_EN_MSID8 | FSP_EN_AUTO_MSID8 | FSP_EN_PKT_G0);
    /* fsp_get_buttons: layout 1 has three buttons and scrolls both ways */
    if ((layout & 0x30) == 0x10) mode |= FSP_EN_MSID6;
    if (!FspWrite(P, Io, FSP_SYSCTL5, mode)) return FALSE;
    /* As in Linux, a pad that refuses the rest still works. The tag register
       is written with the register clock on. */
    if (FspRead(P, Io, FSP_OPC_QDOWN, &v) && !(v & FSP_EN_OPC_TAG) && FspRead(P, Io, FSP_SYSCTL1, &clock)) {
        if (!(clock & FSP_EN_REG_CLK)) (void)FspWrite(P, Io, FSP_SYSCTL1, (UCHAR)(clock | FSP_EN_REG_CLK));
        (void)FspWrite(P, Io, FSP_OPC_QDOWN, (UCHAR)(v | FSP_EN_OPC_TAG));
        (void)FspWrite(P, Io, FSP_SYSCTL1, (UCHAR)(clock & ~FSP_EN_REG_CLK));
    }
    (void)FspSet(P, Io, FSP_ONPAD_CTL, FSP_FIX_VSCR | FSP_FIX_HSCR | FSP_ONPAD_ENABLE);
    (void)FspSet(P, Io, FSP_SYSCTL5, FSP_EN_MSID6);
    return (BOOLEAN)!P->Probe.reply_missing;
}

static BOOLEAN FspSetup(PS2PAD *P, const PS2PAD_IO *Io, UCHAR *Revision)
{
    UCHAR id;

    if (!FspRead(P, Io, FSP_VERSION, &P->Probe.version) || !FspRead(P, Io, FSP_REVISION, Revision)) return FALSE;
    /* The knock for four-byte packets. Linux looks at the resulting id only. */
    (void)Ps2Arg(Io, 0xF3, 200);
    (void)Ps2Arg(Io, 0xF3, 200);
    (void)Ps2Arg(Io, 0xF3, 80);
    if (!Ps2ReadReply(P, Io, 0xF2, &id, 1) || id != 4) return FALSE;
    P->Fam.Sentelic.Relative = (UCHAR)(P->Probe.version < FSP_STL3888_C0);
    if (P->Fam.Sentelic.Relative ? !FspRelative(P, Io) : !FspWrite(P, Io, FSP_SWC1, FSP_SWC1_ABSOLUTE)) return FALSE;
    /* psmouse_initialize */
    return (BOOLEAN)(Ps2Arg(Io, 0xF3, 100) && Ps2Arg(Io, 0xE8, 3));
}

int Ps2Sentelic(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    UCHAR v, revision = 0;

    if (!FspRead(P, Io, FSP_DEVICE_ID, &v) || v != 1) return PS2PAD_NONE;
    P->Probe.family = PS2PAD_SENTELIC;
    Ps2PadName(P, "Sentelic");
    if (!FspSetup(P, Io, &revision)) {
        if (P->Probe.status == WH_ABSENT) P->Probe.status = WH_UNSUPPORTED;
        UsbFormat(P->Info, sizeof(P->Info), "Sentelic touch pad (hardware %u.%u): set-up failed, plain mouse",
                  (unsigned)(P->Probe.version >> 4), (unsigned)(P->Probe.version & 15));
        return PS2PAD_NONE;
    }
    P->Probe.identity = ((ULONG)P->Probe.version << 8) | revision;
    /* 16 and 12 scan lines: lines * 64 - 57 */
    P->MaxX = 967;
    P->MaxY = 711;
    UsbFormat(P->Info, sizeof(P->Info), "Sentelic touch pad, hardware %u.%u.%u%s", (unsigned)(P->Probe.version >> 4),
              (unsigned)(P->Probe.version & 15), (unsigned)revision,
              P->Fam.Sentelic.Relative ? ", relative with on-pad scrolling" : "");
    P->Proto = PS2PAD_SENTELIC;
    Ps2PadStart(P, PTP_PAD_SEMIMT, Out, Ctx);
    return P->Proto;
}

/* A one-finger packet stands alone. Of two fingers each has its own packet,
   and both stay down until a packet says otherwise. */
static void FspAbsolute(PS2PAD *P)
{
    UCHAR head = P->Pkt[0], low = P->Pkt[3], down;
    PTP_TOUCH t[2];
    unsigned i, n = 0;
    LONG x, y;

    /* the position noise of a finger that leaves */
    if ((head & 0xFE) == 0x48 && !P->Pkt[1] && !P->Pkt[2]) low &= 0xF0;
    x = ((LONG)P->Pkt[1] << 2) | ((low >> 2) & 3);
    y = ((LONG)P->Pkt[2] << 2) | (low & 3);
    if (head & 0x20) {
        i = head & 0x04 ? 1 : 0;
        down = (UCHAR)(1 << i);
        /* The same finger twice: the other is up, and the firmware did not
           clear its two-finger bit. */
        if (P->Fam.Sentelic.Last != down) down |= P->Fam.Sentelic.Down;
        P->Fam.Sentelic.Last = (UCHAR)(1 << i);
    } else {
        i = 0;
        down = (UCHAR)(x && y);
        P->Fam.Sentelic.Last = 0;
        /* An on-pad click is a tap, which the engine sees itself. */
        if (!(head & 0x10)) head &= 0xFE;
    }
    P->Fam.Sentelic.X[i] = x;
    P->Fam.Sentelic.Y[i] = y;
    P->Fam.Sentelic.Down = down;
    for (i = 0; i < 2; i++) {
        if (!(down & (1 << i))) continue;
        t[n].Id = i;
        t[n].X = P->Fam.Sentelic.X[i];
        t[n].Y = P->Fam.Sentelic.Y[i];
        n++;
    }
    Ps2EngineFrame(P, t, n, (UCHAR)(head & 3));
}

/* The low nibble of the last byte is the on-pad scrolling, one step at a
   time: down, up, left, right. Bits 4 and 5 without it are the forward and
   back buttons. Linux folds both into the same two bits and so reports each
   as scrolling and as a button. */
static void FspRelativePacket(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    UCHAR buttons = (UCHAR)(p[0] & 7);
    SHORT wheel = 0, pan = 0;

    /* an on-pad click counts only where the set-up turned it on */
    if ((p[0] & 0xC0) == 0xC0 && !P->Fam.Sentelic.Relative) buttons &= 6;
    if (p[3] & 0x0F) {
        if (p[3] & 0x02) wheel = 1;
        else if (p[3] & 0x01) wheel = -1;
        pan = (SHORT)((p[3] & 0x08 ? 1 : 0) - (p[3] & 0x04 ? 1 : 0));
    } else {
        buttons |= (UCHAR)((p[3] & 0x20 ? 8 : 0) | (p[3] & 0x10 ? 16 : 0));
    }
    P->PadButtons = buttons;
    Ps2Emit(P, p[1] ? (LONG)p[1] - (p[0] & 0x10 ? 256 : 0) : 0,
            p[2] ? (LONG)(p[0] & 0x20 ? 256 : 0) - p[2] : 0, wheel, pan);
}

/* Which finger spoke last and where the other one is belong to an unbroken
   stream. */
void Ps2SentelicLost(PS2PAD *P)
{
    P->Fam.Sentelic.Last = P->Fam.Sentelic.Down = 0;
}

/* Bit 3 of the first byte (FSP_PB0_MUST_SET) is the packet's only constant. */
void Ps2SentelicByte(PS2PAD *P, UCHAR B, ULONG Now)
{
    if (Now - P->LastByteMs > FSP_GAP_MS && P->Count) {
        P->Count = 0;
        P->WireErrors++;
        Ps2SentelicLost(P);
    }
    P->LastByteMs = Now;
    if (!P->Count) {
        if (!(B & 0x08)) {
            P->WireErrors++;
            P->Resyncs++;
            Ps2SentelicLost(P);
            return;
        }
#ifndef PS2_DOS9X
        P->PacketEpoch = P->ByteEpoch;
#endif
    }
#ifndef PS2_DOS9X
    /* The frame's epoch is that of its bytes, or none when they differ. */
    if (P->PacketEpoch != P->ByteEpoch) P->PacketEpoch = 0;
#endif
    P->Pkt[P->Count++] = B;
    if (P->Count < 4) return;
    P->Count = 0;
    P->WirePackets++;
#ifdef PS2_DOS9X
    Ps2DosReport(P->Pkt, 4);
#endif
    switch (P->Pkt[0] >> 6) {
    case 1: FspAbsolute(P); break;
    case 2: break;                                      /* a notice: nothing to report */
    default: FspRelativePacket(P); break;
    }
}
#endif
