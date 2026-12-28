/* tvxdstub.h - host-test stubs for the VxD life test (tvxdlife.c). The real core.h is
   not compiled in the host test: its #pragma aux port-I/O and interrupt helpers are VxD
   assembly that cannot run on the build machine. This header defines the include guard
   CORE_H so the host usb.h and vxd.h skip the real core.h, then re-declares every service
   the compiled drivers use, with the same prototypes (winapi.h is the real one). The
   drivers themselves are not changed; only the test supplies these bodies. */
#ifndef TVXDSTUB_H
#define TVXDSTUB_H

#define DDK_R0_READFILE 0xD600
#define DDK_R0_GETFILESIZE 0xD800

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef signed short s16;
typedef signed long s32;
typedef signed long long s64;

#ifndef NULL
#define NULL ((void *)0)
#endif

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define ALIGN_UP(x, a) (((x) + (a) - 1) & ~((a) - 1))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

/* skip the real core.h (its include guard); the host usb.h and vxd.h include it by name */
#define CORE_H
#include "winapi.h"

#define RD32(p) (*(volatile u32 *)(p))
#define WR32(p, v) (*(volatile u32 *)(p) = (u32)(v))
#define RD16(p) (*(volatile u16 *)(p))
#define WR16(p, v) (*(volatile u16 *)(p) = (u16)(v))
#define RD8(p) (*(volatile u8 *)(p))
#define WR8(p, v) (*(volatile u8 *)(p) = (u8)(v))

/* ---- port I/O and CPU helpers: the test supplies the bodies ---- */
u8 inb(u16 port);
u16 inw(u16 port);
u32 inl(u16 port);
void outb(u16 port, u8 v);
void outw(u16 port, u16 v);
void outl(u16 port, u32 v);
u32 irq_save(void);
void irq_restore(u32 f);
void cpu_pause(void);

/* ---- platform services (platvxd.c defines most of them) ---- */
void plat_putc(char c);
void mouse_speed(int *dx, int *dy);
void plat_screen(int on);
void plat_mouse_abs(int x, int y, int dz, int dw, int buttons);
void plat_irq_detach(int irq);
u32 plat_ms(void);
void plat_udelay(u32 us);
void *plat_mmio(u32 phys, u32 len);
void *plat_rm(u32 segoff);
void plat_key(const u8 *sc, int n);
void plat_mouse(int dx, int dy, int dz, int dw, int buttons);
int plat_irq_attach(int irq);
void plat_kick(void);
int plat_pnp_ours(u32 bdf);
extern u32 plat_mode;
#define PM_DOS 1
#define PM_VXD 2

/* ---- library (winlib.c; memset, memcpy, strlen, strcpy and strncmp come from the
   C library, whose 4-byte size parameters match core.h's u32) ---- */
void *memset(void *d, int c, u32 n);
void *memcpy(void *d, const void *s, u32 n);
u32 strlen(const char *s);
char *strcpy(char *d, const char *s);
void strlcpy(char *d, const char *s, u32 n);
void strlcat(char *d, const char *s, u32 n);
int strncmp(const char *a, const char *b, u32 n);
int ksnprintf(char *buf, u32 n, const char *fmt, ...);
void kprintf(const char *fmt, ...);
void *kmalloc(u32 size);
void kfree(void *p);
void mdelay(u32 ms);

#include "plat_smb_bus.h"

/* ---- core entry (corent.c; the test stubs the functions) ---- */
extern struct wincb *cb;
int core_init(struct core_params *p);
#define CPF_PNP 1
#define CF_STARTED 0x0004
#define CF_I2C 0x0400
#define CF_PNP 0x0800
int core_pnp_start(struct pcidev *d);
int core_pnp_stop(u32 bdf, int hw);
void core_pnp_suspend(u32 bdf);
void core_suspend(void);
void core_poll(void);
int core_irq(int irq);
int core_api(struct winapireq *r);
void core_shutdown(int how);

#endif
