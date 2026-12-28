/* contract.c - the header contract check (record 0001, section 9). Every symbol of
   section 2 is assigned to a pointer of WINUSB 1.4's exact prototype, one line each;
   a mismatch is a compile error under -we. Compiled with the real core.h, the host's
   usb.h and vxd.h; never linked or run, so the pointers need no targets. */
#include <stddef.h>
#include "core.h"
#include "usb.h"
#include "ps2vxd.h"
#include "vxdhost.h"
#include "../../dos/dosaux.h"

/* The DOS loader and mouse driver use these offsets in assembly. */
typedef char cb_size_contract[(sizeof(struct wincb) == WIN_CBSIZE) ? 1 : -1];
typedef char cb_entry_contract[(offsetof(struct wincb, vxd_entry) == 8) ? 1 : -1];
typedef char cb_caps_contract[(offsetof(struct wincb, caps) == 16 &&
                               sizeof(((struct wincb *)0)->caps) == 4 &&
                               offsetof(struct wincb, opts) == 20) ? 1 : -1];
typedef char cb_mailbox_contract[(offsetof(struct wincb, mb_dx) == 304) ? 1 : -1];
typedef char cb_path_contract[(offsetof(struct wincb, vxdpath) == 356) ? 1 : -1];
typedef char cb_kq_contract[(offsetof(struct wincb, kq) == 2002) ? 1 : -1];
typedef char cb_opts2_contract[(offsetof(struct wincb, opts2) == 2046) ? 1 : -1];
typedef char dos_options_contract[(offsetof(struct core_params, options_lin) == 32) ? 1 : -1];

/* declared in ps2.c / platvxd.c, not in vxd.h */
extern u32 __cdecl vxd_int15(u32 vm, struct crs *c);

/* ---- 2.1 platform services (core.h) ---- */
u32 (*const p_plat_ms)(void) = plat_ms;
void (*const p_plat_udelay)(u32 us) = plat_udelay;
void *(*const p_plat_mmio)(u32 phys, u32 len) = plat_mmio;
void (*const p_plat_putc)(char c) = plat_putc;
void (*const p_plat_mouse)(int dx, int dy, int dz, int dw, int buttons) = plat_mouse;
void (*const p_plat_mouse_abs)(int x, int y, int dz, int dw, int buttons) = plat_mouse_abs;
void (*const p_plat_key)(const u8 *sc, int n) = plat_key;
u32 *const p_plat_mode = &plat_mode;
struct wincb **const p_cb = &cb;
u32 *const p_dbg_level = &dbg_level;
void (*const p_mouse_speed)(int *dx, int *dy) = mouse_speed;

/* DOS host hooks (dosaux.h) */
int (*const p_plat_aux_irq)(void) = plat_aux_irq;
void (*const p_plat_aux_poll)(void) = plat_aux_poll;

/* ---- 2.2 HID mouse (usb.h) ---- */
struct hiddev *(*const p_hid_mouse_new)(const u8 *rd, int n) = hid_mouse_new;
void (*const p_hid_mouse_input)(struct hiddev *h, const u8 *r, u32 len) = hid_mouse_input;
void (*const p_hid_mouse_free)(struct hiddev *h) = hid_mouse_free;

/* ---- 2.3 gesture engine and module entries (usb.h, core.h) ---- */
int (*const p_ptp_is_touchpad)(const u8 *rd, int n) = ptp_is_touchpad;
struct ptp *(*const p_ptp_new)(const u8 *rd, int n) = ptp_new;
struct ptp *(*const p_ptp_new_abs)(s32 xmin, s32 xmax, s32 ymin, s32 ymax, u32 xum, u32 yum,
                                   void (*out)(int dx, int dy, int dz, int dw, int buttons)) = ptp_new_abs;
void (*const p_ptp_free)(struct ptp *p) = ptp_free;
int (*const p_ptp_feature)(struct ptp *p, int which, u8 *buf, int max) = ptp_feature;
void (*const p_ptp_input)(struct ptp *p, const u8 *r, u32 len) = ptp_input;
void (*const p_ptp_contacts)(struct ptp *p, const struct ptp_contact *c, int n, int buttons) = ptp_contacts;
void (*const p_ptp_reset)(struct ptp *p) = ptp_reset;
void (*const p_ptp_set_buttons)(struct ptp *p, int separate) = ptp_set_buttons;
void (*const p_ptp_tick)(void) = ptp_tick;
int (*const p_ps2tp_probe)(const struct ps2io *io, void (*out)(int dx, int dy, int dz, int dw, int buttons)) = ps2tp_probe;
int (*const p_ps2tp_reprogram)(const struct ps2io *io) = ps2tp_reprogram;
int (*const p_ps2tp_active)(void) = ps2tp_active;
int (*const p_ps2tp_kind)(u8 *smbaddr) = ps2tp_kind;
const char *(*const p_ps2tp_name)(void) = ps2tp_name;
void (*const p_ps2tp_off)(void) = ps2tp_off;
void (*const p_ps2tp_byte)(u8 b) = ps2tp_byte;
u32 (*const p_ps2tp_stats)(u32 *bad) = ps2tp_stats;
void (**const p_kbc_stray)(u8 b) = &kbc_stray;
void (**const p_kbc_kbd_sink)(const u8 *b, int n) = &kbc_kbd_sink;
const struct ps2io *const p_kbc_io = &kbc_io;
int (*const p_kbc_wait_in)(void) = kbc_wait_in;
int (*const p_kbc_cmd)(u8 c) = kbc_cmd;
int (*const p_kbc_write)(u8 c, u8 d) = kbc_write;
int (*const p_kbc_read)(int aux, u32 ms) = kbc_read;
void (*const p_kbc_flush)(void) = kbc_flush;
void (*const p_kbc_kbd_restore)(void) = kbc_kbd_restore;
void (*const p_kbc_kbd_forget)(void) = kbc_kbd_forget;
int (*const p_kbc_begin)(u8 *ccb) = kbc_begin;
void (*const p_kbc_end)(u8 ccb, int aux_int) = kbc_end;
int (*const p_aux_cmd)(u8 c) = aux_cmd;
int (*const p_aux_read)(u32 ms) = aux_read;
int (*const p_smbtp_start)(int kind, u8 addr, void (*out)(int dx, int dy, int dz, int dw, int buttons)) = smbtp_start;
void (*const p_smbtp_stop)(void) = smbtp_stop;
void (*const p_smbtp_poll)(void) = smbtp_poll;
int (*const p_smbtp_active)(void) = smbtp_active;
int (*const p_smbtp_reached)(void) = smbtp_reached;
void (*const p_i2c_start)(struct pcidev *pcis, int n) = i2c_start;
void (*const p_i2c_poll)(void) = i2c_poll;
void (*const p_i2c_shutdown)(void) = i2c_shutdown;

/* ---- 2.4 the VxD layer ps2.c uses (vxd.h, ps2.c) ---- */
u32 (__cdecl *const p_vpicd_virtualize)(struct vid *v) = vpicd_virtualize;
void (__cdecl *const p_vpicd_unmask)(u32 h) = vpicd_unmask;
void (__cdecl *const p_vpicd_mask)(u32 h) = vpicd_mask;
void (__cdecl *const p_vpicd_phys_eoi)(u32 h) = vpicd_phys_eoi;
void (__cdecl *const p_vpicd_force_default)(u32 h) = vpicd_force_default;
void (__cdecl *const p_thk_hwint)(void) = thk_hwint;
u32 (__cdecl *const p_vmm_hook_v86_int)(u32 n, void *f) = vmm_hook_v86_int;
void (__cdecl *const p_thk_int15)(void) = thk_int15;
u32 (__cdecl *const p_vmm_sys_vm)(void) = vmm_sys_vm;
void (*const p_vxd_input_init)(void) = vxd_input_init;
void (*const p_vxd_ps2_mouse)(int dx, int dy, int dz, int dw, int buttons) = vxd_ps2_mouse;
void (*const p_vxd_ps2_mouse_abs)(int x, int y, int dz, int dw, int buttons) = vxd_ps2_mouse_abs;
int (*const p_ps2_start)(int irq) = ps2_start;
void (*const p_ps2_stop)(void) = ps2_stop;
void (*const p_ps2_reclaim)(void) = ps2_reclaim;
int (*const p_ps2_is_irq)(u32 h) = ps2_is_irq;
u32 (*const p_ps2_hwint)(u32 h) = ps2_hwint;
u32 (*const p_ps2_status)(void) = ps2_status;
u32 (__cdecl *const p_vxd_int15)(u32 vm, struct crs *c) = vxd_int15;
