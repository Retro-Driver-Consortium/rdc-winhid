/* SPDX-License-Identifier: GPL-2.0-or-later */
/* core.h - what a 32-bit host gives the units of src/core that include "core.h" or
   "usb.h" (the DOS flavour of the PS/2 code and of the gesture engine). A host has its
   own core.h; this is the part of it these units use. scripts/check_core.py and the
   example src/core/test/hostex.c build against it. */
#ifndef CORE_H
#define CORE_H

#include <stddef.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef signed char s8;
typedef signed short s16;
typedef signed long s32;

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* Interrupts off and back, around state an interrupt handler also uses. */
u32 irq_save(void);
void irq_restore(u32 flags);

/* A formatter as snprintf, for names and messages; strlcpy as in BSD. */
#ifndef __WATCOMC__
size_t strlcpy(char *out, const char *from, size_t size);
#endif
int ksnprintf(char *out, size_t size, const char *format, ...);

/* Port I/O: the 8042 binding (ps2/dos9x/kbc.c) alone. */
u8 inb(u16 port);
void outb(u16 port, u8 value);

/* Milliseconds since any fixed moment; it may wrap. */
u32 plat_ms(void);
void plat_udelay(u32 microseconds);

/* Relative pointer output: counts, wheel and horizontal wheel in notches, buttons
   bit 0 left, 1 right, 2 middle, 3 back, 4 forward. */
void plat_mouse(int dx, int dy, int dz, int dw, int buttons);

#endif
