/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcupad: the original Xbox pads (XID interface 58/42/00).
 *
 * The report layout is that of xpad_process_packet of Linux
 * drivers/input/joystick/xpad.c ("Xbox gamepad driver"), torvalds/linux
 * v6.12. That file's notice:
 *
 * Copyright (c) 2002 Marko Friedemann <mfr@bmx-chemnitz.de>
 *               2004 Oliver Schwartz <Oliver.Schwartz@gmx.de>,
 *                    Steven Toth <steve@toth.demon.co.uk>,
 *                    Franz Lehner <franz@caos.at>,
 *                    Ivan Hawkes <blackhawk@ivanhawkes.com>
 *               2005 Dominic Cerquetti <binary1230@yahoo.com>
 *               2006 Adam Buchbinder <adam.buchbinder@gmail.com>
 *               2007 Jan Kratochvil <honza@jikos.cz>
 *               2010 Christoph Fritz <chf.fritz@googlemail.com>
 *
 * The pad has no bumpers and no Guide button; White and Black take the
 * places of the left and right bumpers, where the Xbox 360 pad that
 * followed has them. Its face buttons are analog: any pressure counts, as
 * in Linux. The pad needs no start packet.
 */
#include "rdcupdco.h"

/* data[0] 0x00, data[1] the length, 20 bytes in all. */
#define XID_LEN 20

static XS16 Le16(const XU8 *p)
{
    return (XS16)(XU16)(p[0] | ((XU16)p[1] << 8));
}

unsigned XpXidParse(const XU8 *data, unsigned len, XP_PAD *pad)
{
    XU16 b = 0;
    if (len < XID_LEN || data[0] != 0x00)
        return 0;
    pad->Dpad = (XU8)(data[2] & 0x0F);
    if (data[2] & 0x10) b |= XP_B_START;
    if (data[2] & 0x20) b |= XP_B_BACK;
    if (data[2] & 0x40) b |= XP_B_LS;
    if (data[2] & 0x80) b |= XP_B_RS;
    if (data[4]) b |= XP_B_A;
    if (data[5]) b |= XP_B_B;
    if (data[6]) b |= XP_B_X;
    if (data[7]) b |= XP_B_Y;
    if (data[8]) b |= XP_B_RB;      /* Black */
    if (data[9]) b |= XP_B_LB;      /* White */
    pad->Buttons = b;
    pad->LT = data[10];
    pad->RT = data[11];
    pad->TriggerMax = 255;
    pad->LX = Le16(data + 12);
    pad->LY = (XS16)~Le16(data + 14);
    pad->RX = Le16(data + 16);
    pad->RY = (XS16)~Le16(data + 18);
    pad->Present = 1;
    return XP_EV_DATA;
}
