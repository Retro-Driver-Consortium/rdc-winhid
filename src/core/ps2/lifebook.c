/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * lifebook.c - Fujitsu Lifebook and Panasonic CF PS/2 touch screens with the
 * touch pad behind them, record 0027 section 6.4. The system table, the mode
 * command and the packets follow Linux v6.12 drivers/input/mouse/lifebook.c
 * and lifebook.h, with that driver's notice:
 *
 * Fujitsu B-series Lifebook PS/2 TouchScreen driver
 *
 * Copyright (c) 2005 Vojtech Pavlik <vojtech@suse.cz>
 * Copyright (c) 2005 Kenan Esau <kenan.esau@conan.de>
 *
 * TouchScreen detection, absolute mode setting and packet layout is taken from
 * Harald Hoyer's description of the device.
 *
 * The framing with resynchronisation and the delivery are this repository's.
 */
#include "ps2priv.h"

/* lifebook_dmi_table: each entry's fields must all hold the text somewhere,
   as DMI_MATCH compares. */
#define LB_SIX          1       /* lifebook_set_6byte_proto */
#define LB_MUX          2       /* lifebook_limit_serio3: only behind an active multiplexing port */

static const struct {
    const char *Maker, *Product, *Board;
    UCHAR Flags;
} LbSystems[] = {
    { NULL, "FLORA-ie 55mi", NULL, 0 },
    { NULL, "Lifebook B Series", NULL, 0 },
    { NULL, "LifeBook B Series", NULL, 0 },
    { NULL, "LIFEBOOK B Series", NULL, 0 },
    { NULL, NULL, "ZEPHYR", 0 },                        /* Lifebook B-2130 */
    { NULL, "LifeBook B2131/B2133/B2150", NULL, 0 },
    { NULL, "ZEPHYR", NULL, 0 },
    { NULL, "CF-18", NULL, LB_MUX },
    { "Matsushita", "CF-28", NULL, LB_SIX },
    { "Matsushita", "CF-29", NULL, LB_SIX },
    { NULL, "CF-72", NULL, LB_SIX },
    { NULL, "LifeBook B142", NULL, 0 }
};
#define LB_SYSTEMS      ((int)(sizeof(LbSystems) / sizeof(LbSystems[0])))

/* DMI_MATCH; a NULL Part always matches */
BOOLEAN Ps2TextHolds(const char *Text, const char *Part)
{
    int k;

    if (!Part) return TRUE;
    for (; *Text; Text++) {
        for (k = 0; Part[k] && Text[k] == Part[k]; k++) {}
        if (!Part[k]) return TRUE;
    }
    return FALSE;
}

/* The flags of the first matching entry, or -1. */
static int LbSystem(const WH_PS2_IDENTITY *Id)
{
    int i;

    for (i = 0; i < LB_SYSTEMS; i++) {
        if (Ps2TextHolds(Id->manufacturer, LbSystems[i].Maker) &&
            Ps2TextHolds(Id->product, LbSystems[i].Product) &&
            Ps2TextHolds(Id->board, LbSystems[i].Board)) return LbSystems[i].Flags;
    }
    return -1;
}

BOOLEAN Ps2LifebookListed(const WH_PS2_IDENTITY *Id)
{
    return (BOOLEAN)(LbSystem(Id) >= 0);
}

#if PS2_FAM_LIFEBOOK

#define LB_GAP_MS       40

int Ps2Lifebook(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx, const WH_PS2_IDENTITY *Id)
{
    int system = LbSystem(Id);
    UCHAR six;

    if (system < 0) return PS2PAD_NONE;
    six = (UCHAR)(system & LB_SIX);
    P->Probe.family = PS2PAD_LIFEBOOK;
    P->Probe.version = (UCHAR)(six ? 6 : 3);
    Ps2PadName(P, "Lifebook touch screen");
    if (system & LB_MUX) {
        /* The adapters drive one aux port. */
        UsbFormat(P->Info, sizeof(P->Info), "Lifebook touch screen: on a multiplexed port, not served");
        return PS2PAD_NONE;
    }
    if (!Out || !P->OutAbs) {
        UsbFormat(P->Info, sizeof(P->Info), "Lifebook touch screen: no absolute pointer on this system");
        return PS2PAD_NONE;
    }
    /* lifebook_absolute_mode: the device takes the mode and refuses the
       command all the same. The rate, resolution and scaling Linux sets
       afterwards are the reset defaults. */
    if (!Ps2ProbeReset(P, Io)) return PS2PAD_NONE;
    (void)Ps2Arg(Io, 0xE8, (UCHAR)(six ? 0x08 : 0x07));
    P->MaxX = P->MaxY = six ? 4096 : 1024;
    P->Ver = P->Probe.version;
    P->Proto = PS2PAD_LIFEBOOK;
    P->PktSize = 3;
    P->Count = 0;
    P->Out = Out;
    P->OutCtx = Ctx;
    UsbFormat(P->Info, sizeof(P->Info), "Lifebook touch screen: %u-byte packets", (unsigned)P->Ver);
    return P->Proto;
}

/* Uncalibrated, 0 - 65535 over the device's range. */
static ULONG LbScale(LONG V, LONG Max)
{
    if (V < 0) V = 0;
    if (V > Max) V = Max;
    return (ULONG)V * 65535UL / (ULONG)Max;
}

static UCHAR LbButtons(const PS2PAD *P)
{
    return (UCHAR)(P->Fam.Lifebook.Buttons | P->Fam.Lifebook.Touch);
}

/* Both devices drive one pointer: the touch presses the left button, next to
   the buttons of the touch pad, which every packet carries. */
static void LbPacket(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    UCHAR touch = (UCHAR)((p[0] >> 2) & 1), buttons = (UCHAR)(p[0] & 3);
    UCHAR before = LbButtons(P);
    LONG x, y;

    P->WirePackets++;
    P->Fam.Lifebook.Buttons = buttons;
    if (p[0] & 0x08) {                  /* the relative device */
        x = (LONG)p[1] - (p[0] & 0x10 ? 256 : 0);
        y = (p[0] & 0x20 ? 256 : 0) - (LONG)p[2];
        /* psmouse_report_standard_motion gives a lone sign bit no motion */
        if (!p[1]) x = 0;
        if (!p[2]) y = 0;
        if (x || y || LbButtons(P) != before) wh_emit_pointer(P, x, y, 0, 0, LbButtons(P));
        return;
    }
    if (!touch && !P->Fam.Lifebook.Touch) {
        /* Only the buttons: the position belongs to a touch. */
        if (LbButtons(P) != before) wh_emit_pointer(P, 0, 0, 0, 0, LbButtons(P));
        return;
    }
    if (touch) {
        if (P->Ver == 6) {
            x = ((LONG)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            y = 4096 - (((LONG)(p[4] & 0x3F) << 6) | (p[5] & 0x3F));
        } else {
            x = p[1] | ((LONG)(p[0] & 0x30) << 4);
            y = 1024 - (p[2] | ((LONG)(p[0] & 0xC0) << 2));
        }
        P->Fam.Lifebook.X = (wh_u32)LbScale(x, P->MaxX);
        P->Fam.Lifebook.Y = (wh_u32)LbScale(y, P->MaxY);
    }
    /* A lift keeps the last touched position. */
    P->Fam.Lifebook.Touch = touch;
    P->OutAbs(P->OutAbsCtx, LbButtons(P), P->Fam.Lifebook.X, P->Fam.Lifebook.Y, 0);
}

/* lifebook_process_byte: only the 6-byte form has constant bits. */
static BOOLEAN LbByteOk(const PS2PAD *P, int I)
{
    const UCHAR *p = P->Pkt;

    if (P->Ver != 6 || (p[0] & 0x08)) return TRUE;
    switch (I) {
    case 0: return (BOOLEAN)((p[0] & 0xF8) == 0x00);
    case 2: return (BOOLEAN)(((p[2] & 0x30) << 2) == (p[2] & 0xC0));
    case 3: return (BOOLEAN)((p[3] & 0xF8) == 0xC0);
    case 4: return (BOOLEAN)((p[4] & 0xC0) == (p[2] & 0xC0));
    case 5: return (BOOLEAN)(((p[5] & 0x30) << 2) == (p[5] & 0xC0) && (p[5] & 0xC0) == (p[1] & 0xC0));
    default: return TRUE;
    }
}

/* The lost bytes may have been the lift, which the screen reports once and
   the touch pad's packets do not repeat. The press ends here, because the next
   packet of either device finds no touch to release; a finger still down
   presses again with its next report. */
void Ps2LifebookLost(PS2PAD *P)
{
    UCHAR before = LbButtons(P);

    P->Fam.Lifebook.Touch = 0;
    if (LbButtons(P) != before) wh_emit_pointer(P, 0, 0, 0, 0, LbButtons(P));
}

void Ps2LifebookByte(PS2PAD *P, UCHAR B, ULONG Now)
{
    int i, k, size;

    if (Now - P->LastByteMs > LB_GAP_MS && P->Count) {
        P->Count = 0;
        P->WireErrors++;
        Ps2LifebookLost(P);
    }
    P->LastByteMs = Now;
    P->Pkt[P->Count++] = B;
    while (P->Count) {
        size = P->Ver == 6 && !(P->Pkt[0] & 0x08) ? 6 : 3;
        for (i = 0; i < P->Count && i < size && LbByteOk(P, i); i++) {}
        if (i < P->Count && i < size) {
            size = 1;                   /* resynchronise by one byte */
            P->WireErrors++;
            P->Resyncs++;
            Ps2LifebookLost(P);
        } else if (P->Count < size) {
            return;
        } else {
            LbPacket(P);
        }
        P->Count = (UCHAR)(P->Count - size);
        for (k = 0; k < P->Count; k++) P->Pkt[k] = P->Pkt[k + size];
    }
}
#endif
