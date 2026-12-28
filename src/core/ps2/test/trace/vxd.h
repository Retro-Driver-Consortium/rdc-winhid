/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PS2_TRACE_VXD_H
#define PS2_TRACE_VXD_H

/* The controller fixture supplies the VMM and VPICD services called by ps2.c. */
struct vid { u16 irq, options; u32 hw_int, iret_timeout; };
struct crs { u32 eax, ebx, ecx, edx, eflags; };

#define PEF_SYSTEM_WORK 4
#define OPT2_NOPS2 1
#define OPT2_NOTP 2
#define OPT2_NOSMB 4

static void thk_hwint(void);
static void vxd_ps2_mouse(int dx, int dy, int wheel, int pan, int buttons);
void vxd_ps2_mouse_abs(int x, int y, int wheel, int pan, int buttons);
static void vxd_input_init(void);
static void vxd_mouse_release(void);
static u32 vpicd_virtualize(struct vid *v);
static void vpicd_unmask(u32 irq);
static void vpicd_phys_eoi(u32 irq);
static void vpicd_force_default(u32 irq);
static u32 vmm_version(void);
static u32 vmm_set_timeout(u32 ms, void *callback, u32 ref);
static void vmm_cancel_timeout(u32 handle);
static u32 vmm_sys_vm(void);
static u32 vmm_priority_event(u32 priority, u32 vm, u32 flags, u32 timeout,
                              void *callback, u32 ref);
static int smbtp_start(int kind, u8 addr, void (*out)(int, int, int, int, int));
static int smbtp_active(void);
static int smbtp_reached(void);
static void smbtp_stop(void);
void ps2_stop(void);
void ps2_release(void);

#endif
