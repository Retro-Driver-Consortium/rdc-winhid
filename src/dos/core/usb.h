/* usb.h - the host's interface to the HID mouse, gesture engine, ps2tp, kbc and smbtp
   modules. It holds only WINUSB's core/usb.h declarations (lines 293-345), with the
   include guard USB_H and no USB type; the modules include it by this name unchanged.
   The u8 / s32 / u32 types come from core.h, which WINUSB's usb.h included too. */
#ifndef USB_H
#define USB_H

#include "core.h"

struct hiddev;
struct hiddev *hid_mouse_new(const u8 *rd, int n);
void hid_mouse_input(struct hiddev *h, const u8 *r, u32 len);
void hid_mouse_free(struct hiddev *h);
/* ptp.c: precision touchpads */
struct ptp;
int ptp_is_touchpad(const u8 *rd, int n);
struct ptp *ptp_new(const u8 *rd, int n);
int ptp_type_report(const struct ptp *p, u8 *id);
void ptp_set_type(struct ptp *p, const u8 *d, int n);
void ptp_free(struct ptp *p);
int ptp_feature(struct ptp *p, int which, u8 *buf, int max);
#ifdef PKG_HID
int ptp_report_id(const struct ptp *p);
int ptp_input_checked(struct ptp *p, const u8 *r, u32 len);
#if defined(PKG_HID) && defined(WIN9X)
int ptp_touching(const struct ptp *p);
#endif
int hid_mouse_report_id(const struct hiddev *h);
int hid_mouse_input_checked(struct hiddev *h, const u8 *r, u32 len);
#endif
void ptp_input(struct ptp *p, const u8 *r, u32 len);
void ptp_tick(void);
int ptp_physical_buttons(struct ptp *p);
void ptp_relative(struct ptp *p, int b, int dx, int dy, int dz);
struct ptp_contact {
    u8 id;
    s32 x, y;                   /* y grows downwards */
};
struct ptp *ptp_new_abs(s32 xmin, s32 xmax, s32 ymin, s32 ymax, u32 xum, u32 yum,
                        void (*out)(int dx, int dy, int dz, int dw, int buttons));
void ptp_contacts(struct ptp *p, const struct ptp_contact *c, int n, int buttons);
void ptp_reset(struct ptp *p);
void ptp_reset_touch(struct ptp *p);
void ptp_set_buttons(struct ptp *p, int separate);
/* ps2tp.c: Synaptics / ELAN touchpads on the PS/2 aux port */
struct ps2io {
    int (*cmd)(u8 c);           /* a byte to the aux device: 0 when acknowledged */
    int (*read)(u32 ms);        /* the next aux byte, -1 after ms */
    int (*once)(u8 c);          /* cmd, but a refused byte (FEh) is not sent again */
};
int ps2tp_prepare(const struct ps2io *io);
int ps2tp_restore(const struct ps2io *io);
/* Record 0027 section 3.2: PS2_GATE_* of the device on the port, asked before
   the first extension command. ps2tp_new_device forgets the answer for
   another device instance; ps2tp_bare resets, checks and enables a FocalTech
   pad and sends nothing else, 0 when it answers. */
unsigned char ps2tp_gate(void);
int ps2tp_gate_open(void);              /* not a FocalTech pad: any command may go out */
void ps2tp_new_device(void);
int ps2tp_bare(const struct ps2io *io);
/* the pointer route for touch screen positions, 0 - 65535; without one such a
   device stays a plain mouse */
void ps2tp_set_abs(void (*out)(int x, int y, int dz, int dw, int buttons));
int ps2tp_probe(const struct ps2io *io, void (*out)(int dx, int dy, int dz, int dw, int buttons));
int ps2tp_reprogram(const struct ps2io *io);
int ps2tp_enable(void);
/* Record 0013, section 14.3: the enabled pad has a stick behind it. */
int ps2tp_stick_found(void);
int ps2tp_is_mouse(void);        /* with the VMware family alone */
void ps2tp_stop_abs(void);       /* the same */
int ps2tp_active(void);
int ps2tp_kind(u8 *smbaddr);
const char *ps2tp_name(void);
void ps2tp_off(void);
void ps2tp_byte(u8 b);
/* A byte that waited in a queue since plat_ms() was at. */
void ps2tp_byte_at(u8 b, u32 at);
void ps2tp_tick(void);
/* /NOSTICKSCROLL: a stick's middle button is an ordinary button, alone on the
   port (ps2.c) or behind a pad (ps2tp.c). The host sets it from its options. */
extern u8 ps2tp_noscroll;
extern u8 ps2tp_noscroll_next;        /* 1 + a changed one (record 0048), 0: none */
int ps2tp_no_scroll(int middle);     /* the same, after a change (record 0048); middle: that button is held */
extern u8 ps2tp_noask;
int ps2tp_enhanced(void);           /* RDCHID.386 may take this pad over */
u32 ps2tp_stats(u32 *bad);
/* kbc.c: the 8042 from the aux side (commands polled, aux interrupt off) */
extern void (*kbc_stray)(u8 b);
extern void (*kbc_kbd_sink)(const u8 *b, int n);
extern const struct ps2io kbc_io;
int kbc_wait_in(void);
int kbc_cmd(u8 c);
int kbc_write(u8 c, u8 d);
int kbc_read(int aux, u32 ms);
void kbc_flush(void);
void kbc_kbd_restore(void);
void kbc_kbd_forget(void);
int kbc_begin(u8 *ccb);
void kbc_end(u8 ccb, int aux_int);
int aux_cmd(u8 c);
int aux_read(u32 ms);
/* smbtp.c: touchpads on SMBus (Synaptics RMI4, ELAN) */
int smbtp_start(int kind, u8 addr, void (*out)(int dx, int dy, int dz, int dw, int buttons));
void smbtp_stop(void);
void smbtp_poll(void);
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
void smbtp_poll_event(void);
int smbtp_appy_wanted(void);
#endif
int smbtp_active(void);
int smbtp_reached(void);

#endif
