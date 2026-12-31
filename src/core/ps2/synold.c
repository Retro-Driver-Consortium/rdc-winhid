/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * synold.c - older Synaptics absolute format, record 0027 section 5.1.
 * Ported from Linux v6.12 drivers/input/mouse/synaptics.c: the mode command,
 * the SYN_OLDABS byte checks and the old branch of synaptics_parse_hw_state.
 * The notice of that file:
 *
 * Synaptics TouchPad PS/2 mouse driver
 *
 *   2003 Dmitry Torokhov <dtor@mail.ru>
 *     Added support for pass-through port. Special thanks to Peter Berg Larsen
 *     for explaining various Synaptics quirks.
 *
 *   2003 Peter Osterlund <petero2@telia.com>
 *     Ported to 2.5 input device infrastructure.
 *
 *   Copyright (C) 2001 Stefan Gmeiner <riddlebox@freesurf.ch>
 *     start merging tpconfig and gpm code to a xfree-input module
 *     adding some changes and extensions (ex. 3rd and 4th button)
 *
 *   Copyright (c) 1997 C. Scott Ananian <cananian@alumni.priceton.edu>
 *   Copyright (c) 1998-2000 Bruce Kalk <kall@compass.com>
 *     code for the special synaptics commands (from the tpconfig-source)
 *
 * Trademarks are the property of their respective owners.
 */
#include "ps2priv.h"

#if PS2_FAM_SYN_OLD

/* synaptics_set_mode: absolute, 80 packets/s, gestures off from version 4.
   These pads have no W mode, second contact, ClickPad button or guest port,
   whatever their capability bits say. */
BOOLEAN Ps2SynOldSetup(PS2PAD *P, const PS2PAD_IO *Io)
{
    P->Agm = P->ClickPad = P->Stick = 0;
    P->SynMode = 0x80 | 0x40;
    if ((P->Ident & 0x0F) >= 4) P->SynMode |= 0x04;
    if (!Ps2Sliced(Io, P->SynMode) || !Ps2Arg(Io, 0xF3, 0x14)) return FALSE;
#ifdef PS2_DOS9X
    Ps2DosSynMode(P->SynMode);
#endif
    P->Ver = PS2_SYN_OLDABS;
    return TRUE;
}

/* synaptics_validate_byte, SYN_OLDABS */
BOOLEAN Ps2SynOldValid(const PS2PAD *P, int I)
{
    static const UCHAR mask[] = { 0xC0, 0x60, 0x00, 0xC0, 0x60, 0x00 };
    static const UCHAR value[] = { 0xC0, 0x00, 0x00, 0x80, 0x00, 0x00 };

    return (BOOLEAN)((P->Pkt[I] & mask[I]) == value[I]);
}

/* 13-bit axis: the top values are negative positions, 8176 an unknown one
   beyond the edge */
static LONG OldAxis(UCHAR High, UCHAR Low)
{
    LONG v = ((LONG)(High & 0x1F) << 8) | Low;

    if (v > 8176) return v - 8192;
    return v == 8176 ? 6143 : v;
}

void Ps2SynOldPacket(PS2PAD *P)
{
    const UCHAR *b = P->Pkt;
    PTP_TOUCH t;
    LONG x = OldAxis(b[1], b[2]), y = OldAxis(b[4], b[5]);
    int z = ((b[0] & 0x30) << 2) | (b[3] & 0x3F);

#ifdef PS2_DOS9X
    Ps2DosReport(b, 6);
#endif
    P->Pressure = (UCHAR)z;
    P->Touching = (UCHAR)(x > 1 && z >= (P->Touching ? 25 : 31));
    t.Id = 0;
    t.X = x;
    t.Y = P->MaxY + P->MinY - y;                        /* y grows upwards */
    Ps2Frame(P, &t, P->Touching, P->Touching, (UCHAR)(b[0] & 0x03));
}
#endif
