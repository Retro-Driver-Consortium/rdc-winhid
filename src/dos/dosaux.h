/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WINHID_DOSAUX_H
#define WINHID_DOSAUX_H

/* The DOS move-check image retains the pre-Step-A 8042 delivery path. */
#define WINHID_MOVE_DOS_VERSION 0x0121
#define WINHID_MOVE_DOS_CAPS (PLAT_CAP_VALID | PLAT_CAP_INPUT | PLAT_CAP_BUS | PLAT_CAP_RING | PLAT_CAP_EXT)

int plat_aux_irq(void);
void plat_aux_poll(void);

#endif
