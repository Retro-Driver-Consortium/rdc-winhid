/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * alps_v1.c - ALPS v1 packets, record 0027 section 4.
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

#if PS2_FAM_ALPS_V1

/* The v1 half of alps_process_packet_v1_v2. The set-up is the one of v2
   (alps.c), and the only v1 model has no stick and no extra buttons. With
   hardware tapping off, the gesture and finger bits are unused. */
void Ps2AlpsV1(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    UCHAR buttons = (UCHAR)(((p[2] & 0x10) ? 1 : 0) | ((p[2] & 0x08) ? 2 : 0));
    int z = p[5];
    PTP_TOUCH t;

    P->Pressure = (UCHAR)z;
    if (z > 30) P->Touching = TRUE;
    if (z < 25) P->Touching = FALSE;
    t.Id = 0;
    t.X = p[1] | ((p[0] & 0x07) << 7);
    t.Y = p[4] | ((p[3] & 0x07) << 7);
    Ps2AlpsFrame(P, &t, buttons, 0, 0);
}
#endif
