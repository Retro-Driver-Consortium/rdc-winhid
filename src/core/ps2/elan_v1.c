/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * elan_v1.c - Elantech hardware version 1, record 0027 section 5.2.
 * Ported from Linux v6.12 drivers/input/mouse/elantech.c and elantech.h: the
 * version 1 register access, set-up and range, elantech_packet_check_v1 and
 * elantech_report_absolute_v1. The notice of those files:
 *
 * Elantech Touchpad driver (v6)
 *
 * Copyright (C) 2007-2009 Arjan Opmeer <arjan@opmeer.net>
 *
 * Trademarks are the property of their respective owners.
 */
#include "ps2priv.h"

#if PS2_FAM_ELAN_V1

#define REG_READ        0x10
#define REG_WRITE       0x11
#define R10_ABSOLUTE    0x04
#define CAP_ROCKER      0x04
#define EDGE_FUZZ       32
#define READ_TRIES      5

static BOOLEAN RegWrite(const PS2PAD_IO *Io, UCHAR Reg, UCHAR Val)
{
    return (BOOLEAN)(Ps2Sliced(Io, REG_WRITE) && Ps2Sliced(Io, Reg) &&
                     Ps2Sliced(Io, Val) && Ps2Cmd(Io, 0xE6));
}

/* A refused command is tried again after a wait. An acknowledged status
   request that stops short owns the bytes still to come, so nothing more is
   sent and Ps2ReadStatus has marked the route for the owner. */
static BOOLEAN RegRead(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Reg, UCHAR *Val)
{
    UCHAR r[3];
    int tries;

    for (tries = 0; tries < READ_TRIES; tries++) {
        if (tries && wh_stall_us(PS2PAD_AUX_PORT, 10000) != WH_OK) return FALSE;
        if (Ps2Sliced(Io, REG_READ) && Ps2Sliced(Io, Reg) && Ps2ReadStatus(P, Io, r)) {
#ifdef PS2_DOS9X
            Ps2DosQuery(3, Reg, r);
#endif
            *Val = r[0];
            return TRUE;
        }
        if (P->Probe.reply_missing) return FALSE;
    }
    return FALSE;
}

/* elantech_set_absolute_mode and the fixed range of version 1, which has no
   range query. */
BOOLEAN Ps2ElanV1Setup(PS2PAD *P, const PS2PAD_IO *Io)
{
    UCHAR val;

    P->Stick = P->ClickPad = P->Crc = 0;
    P->MinX = EDGE_FUZZ;
    P->MaxX = 576 - EDGE_FUZZ;
    P->MinY = EDGE_FUZZ;
    P->MaxY = 384 - EDGE_FUZZ;
    if (!RegWrite(Io, 0x10, 0x16) || !RegWrite(Io, 0x11, 0x8F) ||
        !RegRead(P, Io, 0x10, &val)) return FALSE;
    if (!(val & R10_ABSOLUTE)) {
        P->Probe.status = WH_UNSUPPORTED;               /* the pad refuses absolute mode */
        return FALSE;
    }
    return TRUE;
}

/* 1 for an even number of one bits */
static UCHAR Parity(UCHAR B)
{
    B ^= (UCHAR)(B >> 4);
    B ^= (UCHAR)(B >> 2);
    B ^= (UCHAR)(B >> 1);
    return (UCHAR)(~B & 1);
}

/* Byte 0 is D U p1 p2 1 p3 R L before firmware 2.0 and n1 n0 p2 p1 1 p3 R L
   from it on. */
static BOOLEAN ParityOk(const PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    UCHAR hi = (UCHAR)((p[0] >> 5) & 1), lo = (UCHAR)((p[0] >> 4) & 1);
    UCHAR p1 = P->Fw < 0x020000UL ? hi : lo, p2 = P->Fw < 0x020000UL ? lo : hi;

    return (BOOLEAN)(Parity(p[1]) == p1 && Parity(p[2]) == p2 &&
                     Parity(p[3]) == ((p[0] >> 2) & 1));
}

/* returns FALSE for a packet that is not one (resynchronise) */
BOOLEAN Ps2ElanV1Packet(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
#ifdef PS2_DOS9X
    PTP_TOUCH *t = P->DosElanContacts;
#else
    PTP_TOUCH t[4];
#endif
    UCHAR rocker = 0, before = P->StickButtons;
    int fingers;

    if (!ParityOk(P)) return FALSE;
#ifdef PS2_DOS9X
    Ps2DosReport(p, 4);
#endif
    if (P->Fw < 0x020000UL)                             /* byte 1: f 0 th tw x9 x8 y9 y8 */
        fingers = ((p[1] & 0x80) >> 7) + ((p[1] & 0x30) >> 4);
    else
        fingers = (p[0] & 0xC0) >> 6;
    /* The first two one-finger reports of these firmwares carry bogus
       positions (jumpy_cursor of elantech_set_properties). */
    if (P->Fw == 0x020022UL || P->Fw == 0x020600UL) {
        if (fingers != 1) P->Fam.ElanV1.SingleReports = 0;
        else if (P->Fam.ElanV1.SingleReports < 2) {
            P->Fam.ElanV1.SingleReports++;
            return TRUE;
        }
    }
    if (P->Fw < 0x020000UL && (P->ECap[0] & CAP_ROCKER)) {
        if (p[0] & 0x80) rocker |= 8;                   /* down: back */
        if (p[0] & 0x40) rocker |= 16;                  /* up: forward */
    }
    t[0].Id = 0;
    t[0].X = ((LONG)(p[1] & 0x0C) << 6) | p[2];
    t[0].Y = P->MaxY - (((LONG)(p[1] & 0x03) << 8) | p[3]);
    /* This hardware has no stick: its button state holds the rocker, which
       every pointer event then carries. Bit 2 of byte 0 is a parity bit, not
       a middle button. */
    P->StickButtons = rocker;
    Ps2Frame(P, t, (ULONG)fingers, fingers ? 1 : 0, (UCHAR)(p[0] & 0x03));
    if (rocker != before) Ps2Emit(P, 0, 0, 0, 0);
    return TRUE;
}
#endif
