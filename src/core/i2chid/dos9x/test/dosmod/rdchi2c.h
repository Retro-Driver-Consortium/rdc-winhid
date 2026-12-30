/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What i2c.c asks of the DOS module that hosts it, for the host test alone: the module and
   its own header are rdc-usb-dos's. */
#ifndef RDCHI2C_H
#define RDCHI2C_H

#include <stdint.h>

int rdch_mod_owner_held(uint32_t id);
void rdch_mod_mouse_abs(unsigned source, int x, int y, int dz, int dw, int buttons);
void rdch_mod_device_snapshot(unsigned index, const u8 *hid, u32 step, u32 status);

#endif
