/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_PS2_MOUSE_H
#define RDC_PS2_MOUSE_H

#include "ps2.h"
#include "wh_host.h"

typedef struct _PS2_MOUSE {
    WH_PS2_MOUSE_RX rx;
    wh_u8 id, buttons;
} PS2_MOUSE;

int Ps2MouseIdentify(const PS2PAD_IO *io);
BOOLEAN Ps2MouseReadParameters(const PS2PAD_IO *io, wh_u8 *rate, wh_u8 *resolution);
wh_s32 Ps2MouseSetup(const PS2PAD_IO *io, wh_u8 goal,
                     wh_ps2_relative_parameters parameters, void *host, wh_u8 *id);
wh_s32 Ps2MouseFeed(PS2_MOUSE *mouse, wh_u32 now, wh_u8 byte, PS2PAD *sink);
#ifndef PS2_DOS9X
BOOLEAN Ps2MouseEvent(UCHAR *previous, UCHAR buttons, LONG x, LONG y, SHORT wheel,
                      SHORT pan, USB_MOUSE_EVENT *event);
#endif

#endif
