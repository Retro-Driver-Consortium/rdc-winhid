/* SPDX-License-Identifier: GPL-2.0-only */
/* The TrackPoint behind a touch pad's pass-through port, set up by the NT
 * drivers (record 0001, section 19.4; record 0027, section 9). */
#ifndef RDC_TPGUEST_H
#define RDC_TPGUEST_H

#include "ps2.h"
#include "tpoint.h"

/* Called with the pad enabled in its native mode, before Ps2PadStarted, over
 * the same synchronous transport. A pad without a stick on such a port gets
 * no byte. Guest->Variant and P->GuestNamed stay 0 when no TrackPoint answered. FALSE: the
 * guest may still wait for an argument, so its Enable must not follow. The
 * pad itself goes on. */
BOOLEAN Ps2StickSetup(PS2PAD *P, const PS2PAD_IO *Io, const TP_SETTINGS *Settings,
                      TP_INFO *Guest);

#endif
