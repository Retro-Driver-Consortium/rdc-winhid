/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * focaltech.c - FocalTech PS/2 touch pads, record 0027 sections 3.2 and 6.1.
 * The commands, packet layouts and finger state follow Linux v6.12
 * drivers/input/mouse/focaltech.c and focaltech.h, with that driver's notice:
 *
 * Focaltech TouchPad PS/2 mouse driver
 *
 * Copyright (c) 2014 Red Hat Inc.
 * Copyright (c) 2014 Mathias Gottschlag <mgottschlag@gmail.com>
 *
 * Red Hat authors:
 *
 * Hans de Goede <hdegoede@redhat.com>
 *
 * The probe gate, the bare set-up, the framing and the delivery to the touch
 * pad engine are this repository's.
 */
#include "ps2priv.h"

/* Section 3.2: FLT0101, FLT0102 or FLT0103 among the aux device's PnP ids
   (focaltech_pnp_ids; psmouse_matches_pnp_id ignores case). */
BOOLEAN Ps2FocalTechListed(const WH_PS2_IDENTITY *Id)
{
    static const char prefix[] = "FLT010";
    int i, k;

    for (i = 0; i < WH_PS2_PNP_IDS; i++) {
        const char *s = Id->pnp[i];

        for (k = 0; prefix[k]; k++) {
            char c = s[k];

            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            if (c != prefix[k]) break;
        }
        if (!prefix[k] && s[k] >= '1' && s[k] <= '3' && !s[k + 1]) return TRUE;
    }
    return FALSE;
}

UCHAR Ps2GateOf(const WH_PS2_IDENTITY *Id)
{
    if (!Ps2FocalTechListed(Id)) return PS2_GATE_OPEN;
#if PS2_FAM_FOCALTECH
    return PS2_GATE_FOCALTECH;
#else
    return PS2_GATE_BARE;
#endif
}

void Ps2ResetWatch(PS2_RESET_WATCH *W, UCHAR B, ULONG Now)
{
    if (B == 0xAA && Now - W->Ms > 40) W->Pair = 1;
    else W->Pair = (UCHAR)(W->Pair == 1 && B == 0 ? 2 : 0);
    W->Ms = Now;
}

BOOLEAN Ps2ResetSeen(PS2_RESET_WATCH *W, ULONG Now)
{
    if (W->Pair != 2 || Now - W->Ms <= 300) return FALSE;
    W->Pair = 0;
    return TRUE;
}

UCHAR Ps2PadGate(PS2PAD *P, ULONG Port)
{
    WH_PS2_IDENTITY id;

    if (P->Gate != PS2_GATE_UNREAD) return P->Gate;
    UsbMemSet(&id, 0, sizeof(id));
    P->Gate = wh_ps2_identity(Port, &id) == WH_OK ? Ps2GateOf(&id) : PS2_GATE_OPEN;
    return P->Gate;
}

UCHAR Ps2BareStart(PS2PAD *P, const PS2PAD_IO *Io)
{
    WH_PS2_RESET reset;

    if (P->Gate == PS2_GATE_FOCALTECH) P->Gate = PS2_GATE_OWNED_BARE;
    /* The rest of a size read cut short must not stand in for the replies. */
    wh_ps2_settle_status(Io, &P->Probe.reply_missing);
    if (wh_ps2_reset(Io, &reset) != WH_OK) {
        if (reset.ack != WH_OK) return PS2_BARE_NO_RESET;
        return (UCHAR)(reset.bat != WH_OK ? PS2_BARE_NO_BAT : PS2_BARE_NO_ID);
    }
    /* The reset ended every earlier transaction. */
    P->Probe.reset_failed = P->Probe.route_uncertain = 0;
    return (UCHAR)(Ps2Cmd(Io, 0xF4) ? PS2_BARE_OK : PS2_BARE_NO_ENABLE);
}

#if PS2_FAM_FOCALTECH

/* Packet types - the numbers are not consecutive, so Linux may be missing
   some. */
#define FOC_TOUCH       0x3     /* bitmap of the active fingers */
#define FOC_ABS         0x6     /* absolute position of one finger */
#define FOC_REL         0x9     /* relative position of one or two fingers */
#define FOC_FINGERS     5
#define FOC_GAP_MS      40

/* focaltech_read_register: the only Status Request of the family. */
static BOOLEAN FocReadRegister(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Reg, UCHAR *R)
{
    return (BOOLEAN)(Ps2Cmd(Io, 0xE6) && Ps2Arg(Io, 0xE8, 0) && Ps2Arg(Io, 0xE8, 0) &&
                     Ps2Arg(Io, 0xE8, 0) && Ps2Arg(Io, 0xE8, Reg) && Ps2ReadStatus(P, Io, R));
}

/* focaltech_switch_protocol. Its last command, Enable, is the caller's F4,
   which follows at once. */
static BOOLEAN FocSwitch(const PS2PAD_IO *Io)
{
    return (BOOLEAN)(Ps2Arg(Io, 0xF8, 0) && Ps2Arg(Io, 0xF8, 0) && Ps2Arg(Io, 0xF8, 0) &&
                     Ps2Arg(Io, 0xF8, 1) && Ps2Cmd(Io, 0xE6));
}

/* Behind PS2_GATE_FOCALTECH only, which holds the claim by PnP id. */
int Ps2FocalTech(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    UCHAR r[3];

    P->Probe.family = PS2PAD_FOCALTECH;
    Ps2PadName(P, "FocalTech");
    /* focaltech_reset: Set Defaults (Linux ignores its failure), then a full
       reset. */
    (void)Ps2Cmd(Io, 0xF6);
    if (!Ps2ProbeReset(P, Io)) return PS2PAD_NONE;
    if (!FocReadRegister(P, Io, 2, r) || !r[1] || !r[2]) {
        UsbFormat(P->Info, sizeof(P->Info), "FocalTech touch pad: size not read");
        return PS2PAD_NONE;
    }
    if (!FocSwitch(Io)) {
        UsbFormat(P->Info, sizeof(P->Info), "FocalTech touch pad: mode switch refused");
        return PS2PAD_NONE;
    }
    P->MaxX = (LONG)r[1] * 128;         /* focaltech_read_size */
    P->MaxY = (LONG)r[2] * 128;
    P->ClickPad = 1;
    UsbFormat(P->Info, sizeof(P->Info), "FocalTech touch pad: %u x %u", (unsigned)P->MaxX, (unsigned)P->MaxY);
    P->Proto = PS2PAD_FOCALTECH;
    Ps2PadStart(P, PTP_PAD_CLICKPAD, Out, Ctx);
    return P->Proto;
}

static LONG FocClamp(LONG V, LONG Max)
{
    return V < 0 ? 0 : V > Max ? Max : V;
}

/* focaltech_report_state: a contact is shown once it is down and has had an
   absolute position. The pad counts Y from the bottom. */
static void FocReport(PS2PAD *P)
{
    PTP_TOUCH t[FOC_FINGERS];
    ULONG n = 0;
    int i;

    for (i = 0; i < FOC_FINGERS; i++) {
        if (!(P->Fam.FocalTech.Active & P->Fam.FocalTech.Valid & (1 << i))) continue;
        t[n].Id = (ULONG)i;
        t[n].X = FocClamp(P->Fam.FocalTech.X[i], P->MaxX);
        t[n].Y = P->MaxY - FocClamp(P->Fam.FocalTech.Y[i], P->MaxY);
        n++;
    }
    Ps2EngineFrame(P, t, n, P->Fam.FocalTech.Pressed);
}

/* Finger is the packet's finger number, from 1; 0 and 6 or 7 name none. */
static void FocMove(PS2PAD *P, unsigned Finger, UCHAR Dx, UCHAR Dy)
{
    if (Finger - 1U >= FOC_FINGERS) return;
    P->Fam.FocalTech.X[Finger - 1] += Dx & 0x80 ? (wh_s32)Dx - 256 : (wh_s32)Dx;
    P->Fam.FocalTech.Y[Finger - 1] += Dy & 0x80 ? (wh_s32)Dy - 256 : (wh_s32)Dy;
}

static void FocPacket(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    unsigned finger;

    P->WirePackets++;
    switch (p[0] & 0x0F) {
    case FOC_TOUCH:
        P->Fam.FocalTech.Pressed = (UCHAR)((p[0] >> 4) & 1);
        P->Fam.FocalTech.Active = (UCHAR)(p[1] & ((1 << FOC_FINGERS) - 1));
        /* A finger that comes down again waits for its first position. */
        P->Fam.FocalTech.Valid &= P->Fam.FocalTech.Active;
        break;
    case FOC_ABS:
        finger = (unsigned)(p[1] >> 4) - 1U;
        if (finger >= FOC_FINGERS) {
            P->WireErrors++;            /* a position without a finger changes nothing */
            break;
        }
        P->Fam.FocalTech.Pressed = (UCHAR)((p[0] >> 4) & 1);
        P->Fam.FocalTech.X[finger] = ((wh_s32)(p[1] & 0x0F) << 8) | p[2];
        P->Fam.FocalTech.Y[finger] = ((wh_s32)p[3] << 8) | p[4];
        P->Fam.FocalTech.Valid |= (UCHAR)(1 << finger);
        break;
    default:                            /* FOC_REL, by the framing below */
        P->Fam.FocalTech.Pressed = (UCHAR)(p[0] >> 7);
        finger = (unsigned)((p[0] >> 4) & 7);
        if (finger - 1U >= FOC_FINGERS) P->WireErrors++;
        FocMove(P, finger, p[1], p[2]);
        /* An odd finger count leaves the second half without a finger. */
        FocMove(P, (unsigned)((p[3] >> 4) & 7), p[4], p[5]);
        break;
    }
    FocReport(P);
}

/* A hole in the stream may have held a lift, and relative packets build on
   the last absolute position: every finger waits for the next bitmap that
   names it and for a position. The pad may stay quiet behind the hole, so what
   was reported down goes up here; a button still down is in the next packet.
   The finger may still rest there: its end here is no tap. */
void Ps2FocalTechLost(PS2PAD *P)
{
    UCHAR shown = (UCHAR)(P->Fam.FocalTech.Pressed | (P->Fam.FocalTech.Active & P->Fam.FocalTech.Valid));

    P->Fam.FocalTech.Active = P->Fam.FocalTech.Valid = P->Fam.FocalTech.Pressed = 0;
    if (!shown) return;
#ifdef PS2_DOS9X
    Ps2DosCancelTap(P);
#else
    P->Ptp.TapPossible = 0;
#endif
    FocReport(P);
}

/* The type of the first byte is the packet's only constant part; Linux knows
   no other check. */
static BOOLEAN FocType(UCHAR B)
{
    B &= 0x0F;
    return (BOOLEAN)(B == FOC_TOUCH || B == FOC_ABS || B == FOC_REL);
}

void Ps2FocalTechByte(PS2PAD *P, UCHAR B, ULONG Now)
{
    if (Now - P->LastByteMs > FOC_GAP_MS && P->Count) {
        P->Count = 0;
        P->WireErrors++;
        Ps2FocalTechLost(P);
    }
    P->LastByteMs = Now;
    if (!P->Count && !FocType(B)) {
        P->WireErrors++;
        P->Resyncs++;
        Ps2FocalTechLost(P);
        return;
    }
#ifndef PS2_DOS9X
    /* The frame's epoch is that of its bytes, or none when they differ. */
    if (!P->Count) P->PacketEpoch = P->ByteEpoch;
    else if (P->PacketEpoch != P->ByteEpoch) P->PacketEpoch = 0;
#endif
    P->Pkt[P->Count++] = B;
    if (P->Count < 6) return;
    P->Count = 0;
    FocPacket(P);
}
#endif
