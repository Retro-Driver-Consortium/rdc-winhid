/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PARITY_CORE_H
#define PARITY_CORE_H

#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef short s16;
typedef unsigned int u32;
typedef int s32;

u32 plat_ms(void);
u32 irq_save(void);
void irq_restore(u32 flags);
void plat_mouse(int dx, int dy, int wheel, int pan, int buttons);
void kprintf(const char *format, ...);
#define DBG2 kprintf

#endif
