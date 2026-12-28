/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SERIAL_TEST_CORE_H
#define SERIAL_TEST_CORE_H
#include <string.h>
#include "rdchdiag.h"
#ifndef __WATCOMC__
#define __cdecl
#endif
typedef rdch_u32 u32;
typedef unsigned char u8;
#define OPT_DEBUG 0x20
#define OPT_COM1 0x200
u32 irq_save(void);
void irq_restore(u32 flags);
u32 plat_ms(void);
void *kmalloc(u32 size);
void kfree(void *p);
void plat_mouse_abs(int x, int y, int dz, int dw, int buttons);
void plat_key(const u8 *scan, int n);
int ksnprintf(char *out, u32 size, const char *fmt, ...);
#endif
