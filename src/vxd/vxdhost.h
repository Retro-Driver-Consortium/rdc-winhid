/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WINHID_VXDHOST_H
#define WINHID_VXDHOST_H

/* SMBus also uses this header without a VxD host. */
#ifdef VXD_H
#include "ps2vxd.h"
#endif

/* Winhid's 9x host forks supply these interfaces beyond the shared vxd.h. */
u32 __cdecl vmm_global_event(void *func, u32 ref);
void __cdecl vpicd_mask(u32 handle);
u32 __cdecl vkd_force_keys(u8 *scan, u32 count);
u32 __cdecl vkd_kbd_owner(void);

/* The PS/2 route's touch screen position, 0 - 65535 (record 0027 section 7);
   its buttons are those of vxd_ps2_mouse. */
void vxd_ps2_mouse_abs(int x, int y, int dz, int dw, int buttons);
/* The next ps2_start serves another mouse devnode (ps2tp.c). */
void ps2tp_new_device(void);
int ps2_start(int irq);
void ps2_stop(void);
void ps2_release(void);
int ps2_held(void);
int ps2_is_irq(u32 handle);
u32 ps2_hwint(u32 handle);
u32 ps2_status(void);
void ps2_reclaim(void);
void vxd_mouse_update(void);
void vxd_mouse_stop(void);
void vxd_mouse_release(void);

int pnp_smbus_allowed(u32 bdf, u16 port);
void pnp_smbus_mouse(void);
int pnp_poll_due(u32 now);
void ps2_recover_smbus(int reprobe, int grant);
int ps2_recover_due(int reprobe, int grant);
void smbtp_retire_owner(u32 bdf);
int vxd_platmou_selected(void);
int vxd_platmou_running(void);
int pnp_ps2_register(void);
void pnp_ps2_suspended(void);
void pnp_input_tick(int mouse_registered);

#ifndef PKG_HID
#define WINHID_MOVE_CAPS (PLAT_CAP_VALID | PLAT_CAP_INPUT | PLAT_CAP_BUS | PLAT_CAP_INTREE_I2C)
#endif

#endif
