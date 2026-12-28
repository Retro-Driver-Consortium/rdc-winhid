/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcupad: the DualShock 3 / Sixaxis on USB.
 *
 * The start sequence and the reports follow Linux drivers/hid/hid-sony.c
 * v6.12 (sixaxis_set_operational_usb, sixaxis_keymap, sixaxis_absmap,
 * sixaxis_mapping and struct sixaxis_output_report with its default
 * contents), which is GPL-2.0-or-later. That file's notice:
 *
 * Copyright (c) 1999 Andreas Gal
 * Copyright (c) 2000-2005 Vojtech Pavlik <vojtech@suse.cz>
 * Copyright (c) 2005 Michael Haboustak <mike-@cinci.rr.com> for Concept2, Inc
 * Copyright (c) 2008 Jiri Slaby
 * Copyright (c) 2012 David Dillow <dave@thedillows.org>
 * Copyright (c) 2006-2013 Jiri Kosina
 * Copyright (c) 2013 Colin Leitner <colin.leitner@gmail.com>
 * Copyright (c) 2014-2016 Frank Praznik <frank.praznik@gmail.com>
 * Copyright (c) 2018 Todd Kelner
 * Copyright (c) 2020-2021 Pascal Giard <pascal.giard@etsmtl.ca>
 * Copyright (c) 2020 Sanjay Govind <sanjay.govind9@gmail.com>
 * Copyright (c) 2021 Daniel Nguyen <daniel.nguyen.1@ens.etsmtl.ca>
 *
 * The pad sends no input on USB until the host has read feature reports
 * 0xF2 and 0xF5 (a Sony pad then also waits for its PS button). Once input
 * arrives, the output report lights the player's LED with the motors off.
 * As in Linux it goes by SET_REPORT on the control pipe without its report
 * id: the Sony pad does not take it on the interrupt endpoint.
 */
#include "rdcupdco.h"

/* Input report 0x01, 49 bytes; this reads up to byte 19. */
#define DS3_IN_LEN 49

/* A stick byte, 128 at rest, down and right positive. */
static XS16 Stick8(XU8 v)
{
    if (v >= 128)
        return (XS16)(((XS32)(v - 128) * 32767L) / 127);
    return (XS16)(((XS32)v - 128) * 256L);
}

unsigned XpDs3Parse(const XU8 *data, unsigned len, XP_PAD *pad)
{
    XU16 b = 0;
    XU8 d = 0, k;
    /* A second byte of 0xFF marks a report with nothing in it. */
    if (len < DS3_IN_LEN || data[0] != 0x01 || data[1] == 0xFF)
        return 0;
    k = data[2];
    if (k & 0x01) b |= XP_B_BACK;       /* Select */
    if (k & 0x02) b |= XP_B_LS;
    if (k & 0x04) b |= XP_B_RS;
    if (k & 0x08) b |= XP_B_START;
    if (k & 0x10) d |= XP_D_UP;
    if (k & 0x20) d |= XP_D_RIGHT;
    if (k & 0x40) d |= XP_D_DOWN;
    if (k & 0x80) d |= XP_D_LEFT;
    k = data[3];                        /* L2 and R2 are read as axes */
    if (k & 0x04) b |= XP_B_LB;         /* L1 */
    if (k & 0x08) b |= XP_B_RB;         /* R1 */
    if (k & 0x10) b |= XP_B_Y;          /* triangle */
    if (k & 0x20) b |= XP_B_B;          /* circle */
    if (k & 0x40) b |= XP_B_A;          /* cross */
    if (k & 0x80) b |= XP_B_X;          /* square */
    if (data[4] & 0x01) b |= XP_B_GUIDE;    /* PS */
    pad->Buttons = b;
    pad->Dpad = d;
    pad->LX = Stick8(data[6]);
    pad->LY = Stick8(data[7]);
    pad->RX = Stick8(data[8]);
    pad->RY = Stick8(data[9]);
    pad->LT = data[18];
    pad->RT = data[19];
    pad->TriggerMax = 255;
    pad->Present = 1;
    return XP_EV_DATA;
}

/* Output report 0x01 less its id byte: motors off, LED (player mod 4) lit. */
unsigned XpDs3Out(XU8 *out, unsigned player)
{
    static const XU8 led[5] = { 0xFF, 0x27, 0x10, 0x00, 0x32 };
    unsigned i;
    for (i = 0; i < XP_DS3_OUT_LEN; i++)
        out[i] = 0;
    out[0] = 0x01;          /* motor durations; both forces 0 */
    out[1] = 0xFF;
    out[3] = 0xFF;
    out[9] = (XU8)(0x02 << (player % 4));
    for (i = 0; i < 20; i++)
        out[10 + i] = led[i % 5];
    return XP_DS3_OUT_LEN;
}
