/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * alps_v6.c - ALPS v6 set-up and packets, record 0027 section 4.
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

#if PS2_FAM_ALPS_V6

/* one nibble in the v6 encoding (alps_v6_nibble_commands) */
static BOOLEAN V6Nibble(PS2PAD *P, const PS2PAD_IO *Io, int N)
{
    static const UCHAR rate[7] = { 0x0A, 0x14, 0x28, 0x3C, 0x50, 0x64, 0xC8 };
    UCHAR r[3];

    switch (N) {
    case 0: return Ps2Cmd(Io, 0xF4);
    case 8: return Ps2ReadReply(P, Io, 0xF2, r, 1);
    case 9: return Ps2ReadStatus(P, Io, r);
    case 14: return Ps2Cmd(Io, 0xE7);
    case 15: return Ps2Cmd(Io, 0xE6);
    default:
        if (N < 8) return Ps2Arg(Io, 0xF3, rate[N - 1]);
        return Ps2Arg(Io, 0xE8, (UCHAR)(N - 10));
    }
}

/* the twelve valid bits of a word, lowest nibble first */
static BOOLEAN V6Word(PS2PAD *P, const PS2PAD_IO *Io, int Word)
{
    int i;

    for (i = 0; i <= 8; i += 4) {
        if (!V6Nibble(P, Io, (Word >> i) & 0x0F)) return FALSE;
    }
    return TRUE;
}

/* alps_monitor_mode_write_reg; 0A0 is the command to write a word */
static BOOLEAN V6WriteReg(PS2PAD *P, const PS2PAD_IO *Io, int Addr, int Val)
{
    return (BOOLEAN)(Ps2Cmd(Io, 0xF4) && V6Word(P, Io, 0x0A0) && V6Word(P, Io, Addr) &&
                     V6Word(P, Io, Val) && Ps2Cmd(Io, 0xF5));
}

/* alps_absolute_mode_v6 */
static BOOLEAN V6Absolute(PS2PAD *P, const PS2PAD_IO *Io)
{
    UCHAR r[3];
    BOOLEAN ok;

    /* EC E9 F5 F5 E7 E6 E7 E9 enters the monitor mode, EC leaves it */
    if (!Ps2Cmd(Io, 0xEC) || !Ps2ReadStatus(P, Io, r) || !Ps2Cmd(Io, 0xF5) || !Ps2Cmd(Io, 0xF5) ||
        !Ps2Cmd(Io, 0xE7) || !Ps2Cmd(Io, 0xE6) || !Ps2Cmd(Io, 0xE7) || !Ps2ReadStatus(P, Io, r)) return FALSE;
    ok = V6WriteReg(P, Io, 0x000, 0x181);
    return (BOOLEAN)(!P->Probe.reply_missing && Ps2Cmd(Io, 0xEC) && ok);
}

/* alps_hw_init_v6. The last register write turned reporting off (F5). */
BOOLEAN Ps2AlpsV6Setup(PS2PAD *P, const PS2PAD_IO *Io)
{
    BOOLEAN ok;

    P->Byte0 = P->Mask0 = 0xFF;
    P->AFlags = ALPS_DUALPOINT;
    P->MaxX = 2047; P->MaxY = 1535;
    P->AlpsSync = TRUE;
    /* the stick behind the pad goes to its 6-byte format first */
    if (!Ps2AlpsV2Pass(Io, 0xE7)) return FALSE;
    ok = (BOOLEAN)(Ps2Cmd(Io, 0xE6) && Ps2Cmd(Io, 0xE6) && Ps2Cmd(Io, 0xE6) &&
                   Ps2Arg(Io, 0xF3, 0xC8) && Ps2Arg(Io, 0xF3, 0x14));
    if (!Ps2AlpsV2Pass(Io, 0xE6) || !ok) return FALSE;
    return V6Absolute(P, Io);
}

/* alps_process_packet_v6 */
void Ps2AlpsV6(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    int z = p[5];
    PTP_TOUCH t;

    if (z == 0x7F) {                                    /* the stick; a pad reports 00 to 7E */
        LONG x = p[1] | ((p[3] & 0x20) << 2);
        LONG y = p[2] | ((p[3] & 0x40) << 1);

        if (x == 0x7F && y == 0x7F && p[4] == 0x7F) x = y = 0;      /* a lifted finger */
        Ps2Stick(P, (UCHAR)(p[3] & 7), (signed char)x / 4, -((signed char)y / 4));
        return;
    }
    P->Pressure = (UCHAR)z;
    if (z > 30) P->Touching = TRUE;
    if (z < 25) P->Touching = FALSE;
    t.Id = 0;
    t.X = p[1] | ((p[3] & 0x78) << 4);
    t.Y = p[2] | ((p[4] & 0x78) << 4);
    /* Both packet kinds carry the same buttons, which Linux reports on the
       stick; the pad has no middle button. */
    Ps2StickButtons(P, (UCHAR)(p[3] & 3));
    Ps2Frame(P, &t, P->Touching, P->Touching, 0);
}
#endif
