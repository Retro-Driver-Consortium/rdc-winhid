/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * famdev.h - scripted PS/2 touch pads for the host fixtures: the device side
 * of qemu-models/hw/input/fampad_core.c (the QEMU fampad model's engine)
 * behind a PS2PAD_IO transaction, so a fixture meets the same
 * identification replies and packets as a guest on the fampad model.  The
 * wire behaviour follows Linux v6.12 (see fampad_core.h for the files and
 * their notices).
 *
 *   FAMDEV t;
 *   PS2PAD_IO io;
 *   famdev_init(&t, FAM_ALPS_V8, FAM_OPT_SS5, 0);
 *   famdev_io(&t, &io);
 *   ... Ps2PadDetect(&pad, &io, ...) ...
 *   famdev_touch(&t, 1, 500, 400, 60, 0);   one contact, per mille, y down
 *   while ((b = famdev_byte(&t)) >= 0) Ps2PadByte(&pad, (UCHAR)b);
 *
 * The host bytes written since famdev_init are kept in t.sent (the first
 * FAMDEV_LOG of them) for probe-order checks.
 */
#ifndef FAMDEV_H
#define FAMDEV_H

#include "wh_transport.h"
#include "../../../../qemu-models/hw/input/fampad_core.h"

#define FAMDEV_LOG 1024

typedef struct {
    FamDev dev;
    unsigned char sent[FAMDEV_LOG];
    unsigned nsent;             /* all bytes written, also past FAMDEV_LOG */
    unsigned refused;           /* Send calls not answered with ACK */
} FAMDEV;

void famdev_init(FAMDEV *t, int family, unsigned opts, unsigned long fw);
/* a transaction on the device: Send writes one byte and consumes the ACK
 * (any other first reply byte is consumed and Send returns 0); Read returns
 * the next byte or -1 */
void famdev_io(FAMDEV *t, PS2PAD_IO *io);
/* host byte without the ACK handling */
void famdev_write(FAMDEV *t, int byte);
int famdev_byte(FAMDEV *t);
void famdev_drop(FAMDEV *t);
/* one contact (fingers 0 lifts), then one stream report; 1 if queued */
int famdev_touch(FAMDEV *t, int fingers, int x, int y, int z, int buttons);
/* two contacts, then one stream report */
int famdev_touch2(FAMDEV *t, int x0, int y0, int x1, int y1, int z, int buttons);
/* the position of the n-th occurrence (from 0) of byte in t.sent, or -1 */
int famdev_sent_at(const FAMDEV *t, int byte, unsigned n);

#endif
