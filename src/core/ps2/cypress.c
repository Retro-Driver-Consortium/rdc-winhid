/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * cypress.c - Cypress PS/2 touch pads, record 0027 section 6.2.
 * The commands and packet layouts are ported from Linux v6.12
 * drivers/input/mouse/cypress_ps2.c and cypress_ps2.h, with that driver's
 * notice:
 *
 * Cypress Trackpad PS/2 mouse driver
 *
 * Copyright (c) 2012 Cypress Semiconductor Corporation.
 *
 * Author:
 *   Dudley Du <dudl@cypress.com>
 *
 * Additional contributors include:
 *   Kamal Mostafa <kamal@canonical.com>
 *   Kyle Fazzari <git@status.e4ward.com>
 *
 * The framing, the fallback to the mode without pressure and the delivery to
 * the touch pad engine are this repository's.
 */
#include "ps2priv.h"

#if PS2_FAM_CYPRESS

#define CYP_READ_ID         0x00
#define CYP_READ_METRICS    0x01
#define CYP_ABS             0x10    /* absolute without pressure */
#define CYP_ABS_PRESSURE    0x11

#define CYP_TRIES           3
#define CYP_GAP_MS          40
/* The pad's size in mm, which the metrics do not carry: Dell XPS 13. */
#define CYP_WIDTH           97
#define CYP_HEIGHT          59

/* cypress_verify_cmd_state: stream mode, no SMBus or reserved bit, and a
   resolution and rate a pad in this state can have */
static BOOLEAN CypState(const UCHAR *R)
{
    if ((R[0] & 0xC8) || R[1] > 3) return FALSE;
    return (BOOLEAN)(R[2] == 10 || R[2] == 20 || R[2] == 40 || R[2] == 60 ||
                     R[2] == 100 || R[2] == 200);
}

/* cypress_ps2_ext_cmd: E8 and two bits of the command. A pad that refuses E8
   is not ready for a command; 00, and 0A if it refuses that too, bring it back
   to where it takes the bits. The bytes go out one by one, because a Send that
   repeats a refused E8 would leave no room for them. */
static BOOLEAN CypBits(const PS2PAD_IO *Io, UCHAR Bits)
{
    int tries;

    for (tries = 0; tries < CYP_TRIES; tries++) {
        if (wh_ps2_send_once(Io, 0xE8) != WH_OK && wh_ps2_send_once(Io, 0x00) != WH_OK &&
            wh_ps2_send_once(Io, 0x0A) != WH_OK) continue;
        if (wh_ps2_send_once(Io, Bits) == WH_OK || wh_ps2_send_once(Io, Bits) == WH_OK) return TRUE;
    }
    return FALSE;
}

/* cypress_send_ext_cmd: the command two bits at a time from the bottom, then
   Status Request with N reply bytes. Bits refused to the end stop the command
   here; Linux sends the rest of it all the same and asks again. */
static BOOLEAN CypQuery(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Command, UCHAR *R, int N)
{
    int tries, s;

    for (tries = 0; tries < CYP_TRIES; tries++) {
        if (P->Probe.reply_missing) return FALSE;
        for (s = 0; s < 8; s += 2) {
            if (!CypBits(Io, (UCHAR)((Command >> s) & 3))) return FALSE;
        }
        if (!Ps2ReadReply(P, Io, 0xE9, R, N)) continue;
        if (Command == CYP_READ_ID || Command == CYP_READ_METRICS || CypState(R)) return TRUE;
    }
    return FALSE;
}

static BOOLEAN CypIdentify(PS2PAD *P, const PS2PAD_IO *Io, UCHAR *R)
{
    return (BOOLEAN)(CypQuery(P, Io, CYP_READ_ID, R, 3) && R[0] == 0x33 && R[1] == 0xCC);
}

/* The metrics are optional. A reply that stops short is asked for again once
   its tail has been read and dropped; the synchronized i8042prt probe cannot
   wait for that and leaves the debt, which ends the probe. */
static BOOLEAN CypReadMetrics(PS2PAD *P, const PS2PAD_IO *Io, UCHAR *R)
{
    wh_s32 status = P->Probe.status;
    wh_u8 uncertain = P->Probe.route_uncertain;
    int tries;

    for (tries = 0; tries < CYP_TRIES; tries++) {
        if (CypQuery(P, Io, CYP_READ_METRICS, R, 8)) return TRUE;
        if (!P->Probe.reply_missing || P->Probe.synchronized) break;
        wh_ps2_settle_status(Io, &P->Probe.reply_missing);
        P->Probe.route_uncertain = uncertain;
        P->Probe.status = status;
    }
    return FALSE;
}

/* cypress_read_tp_metrics: a pad that does not answer keeps the defaults, one
   that answers nonsense is refused. Firmware 11 (Dell XPS 12) says it has
   metrics and answers with garbage. */
static BOOLEAN CypMetrics(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Id)
{
    UCHAR r[8];

    P->MaxX = 1600;
    P->MaxY = 900;
    if ((Id & 0x80) && (Id & 0x7F) < 11 && CypReadMetrics(P, Io, r)) {
        P->MaxX = ((LONG)r[1] << 8) | r[0];
        P->MaxY = ((LONG)r[3] << 8) | r[2];
        if (!r[5] || r[5] < r[4]) return FALSE;         /* the pressure range */
    }
    P->XRes = P->MaxX / CYP_WIDTH;
    P->YRes = P->MaxY / CYP_HEIGHT;
    return (BOOLEAN)(P->XRes && P->YRes);
}

static BOOLEAN CypSetup(PS2PAD *P, const PS2PAD_IO *Io, UCHAR *R)
{
    if (!Ps2ProbeReset(P, Io) || !CypIdentify(P, Io, R) || !CypMetrics(P, Io, R[2])) return FALSE;
    P->Fam.Cypress.Pressure = 1;
    if (CypQuery(P, Io, CYP_ABS_PRESSURE, R, 3)) return TRUE;
    P->Fam.Cypress.Pressure = 0;
    return CypQuery(P, Io, CYP_ABS, R, 3);
}

int Ps2Cypress(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    UCHAR r[3];

    if (!CypIdentify(P, Io, r)) return PS2PAD_NONE;
    P->Probe.family = PS2PAD_CYPRESS;
    P->Probe.version = (wh_u8)(r[2] & 0x7F);
    P->Probe.identity = Ps2Be3(r);
    Ps2PadName(P, "Cypress");
    if (!CypSetup(P, Io, r)) {
        if (P->Probe.status == WH_ABSENT) P->Probe.status = WH_UNSUPPORTED;
        UsbFormat(P->Info, sizeof(P->Info), "Cypress touch pad (firmware %u): set-up failed, plain mouse",
                  (unsigned)P->Probe.version);
        return PS2PAD_NONE;
    }
    P->ClickPad = 1;
    UsbFormat(P->Info, sizeof(P->Info), "Cypress touch pad, firmware %u, %u x %u%s", (unsigned)P->Probe.version,
              (unsigned)P->MaxX, (unsigned)P->MaxY, P->Fam.Cypress.Pressure ? "" : ", no pressure");
    P->Proto = PS2PAD_CYPRESS;
    Ps2PadStart(P, PTP_PAD_CLICKPAD | PTP_PAD_SEMIMT, Out, Ctx);
    if (P->Proto == PS2PAD_NONE) P->Probe.status = WH_NO_MEMORY;    /* no probe after the set-up */
    return P->Proto;
}

/* cypress_get_finger_count: bit 5 adds four fingers to 0 (4) or to 2 (5) */
static unsigned CypFingers(UCHAR Header)
{
    unsigned n = Header >> 6;

    if (n == 1 || !(Header & 0x20)) return n;
    return n == 0 ? 4 : n == 2 ? 5 : 0;                 /* 3 with bit 5: a palm */
}

static void CypPacket(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    PTP_TOUCH t[4];
    unsigned n = CypFingers(p[0]), have = 0;
    UCHAR buttons = (UCHAR)(p[0] & 3);

    if (n) {
        have = 1;
        t[0].Id = 0;
        t[0].X = ((LONG)(p[1] & 0x70) << 4) | p[2];
        t[0].Y = ((LONG)(p[1] & 0x07) << 8) | p[3];
    }
    if (n == 2) {
        /* Linux never selects the mode without pressure and reads the second
           contact at the pressure mode's place; it follows the first. */
        p += P->Fam.Cypress.Pressure ? 5 : 4;
        have = 2;
        t[1].Id = 1;
        t[1].X = ((LONG)(p[0] & 0xF0) << 4) | p[1];
        t[1].Y = ((LONG)(p[0] & 0x0F) << 8) | p[2];
    }
    /* The left bit of a multi-finger tap is no click. */
    if (P->Pkt[0] & 0x04) buttons &= 2;
    P->WirePackets++;
#ifdef PS2_DOS9X
    Ps2DosReport(P->Pkt, P->PktSize);
#endif
    Ps2Frame(P, t, n, have, buttons);
}

void Ps2CypressLost(PS2PAD *P)
{
    (void)P;                                            /* every packet stands alone */
}

/* cypress_validate_byte: only the first byte has constant bits, and it says
   how long the packet is. */
void Ps2CypressByte(PS2PAD *P, UCHAR B, ULONG Now)
{
    if (Now - P->LastByteMs > CYP_GAP_MS && P->Count) {
        P->Count = 0;
        P->WireErrors++;
    }
    P->LastByteMs = Now;
    if (!P->Count) {
        if (B & 0x08) {
            P->WireErrors++;
            P->Resyncs++;
            return;
        }
#ifndef PS2_DOS9X
        P->PacketEpoch = P->ByteEpoch;
#endif
        if (!(B & 0xFC)) P->PktSize = 1;                /* the fingers left */
        else P->PktSize = (UCHAR)((CypFingers(B) == 2 ? 7 : 4) + P->Fam.Cypress.Pressure);
    }
#ifndef PS2_DOS9X
    /* The frame's epoch is that of its bytes, or none when they differ. */
    if (P->PacketEpoch != P->ByteEpoch) P->PacketEpoch = 0;
#endif
    P->Pkt[P->Count++] = B;
    if (P->Count < P->PktSize) return;
    P->Count = 0;
    CypPacket(P);
}
#endif
