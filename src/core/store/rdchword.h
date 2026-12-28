/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHWORD_H
#define RDCHWORD_H

#include <limits.h>

#if CHAR_BIT != 8 || USHRT_MAX != 0xffffU
#error Store records require eight-bit bytes and a sixteen-bit short
#endif

typedef unsigned char rdch_u8;
typedef unsigned short rdch_u16;

#if ULONG_MAX == 0xffffffffUL && LONG_MAX == 0x7fffffffL
typedef unsigned long rdch_u32;
typedef long rdch_i32;
#elif UINT_MAX == 0xffffffffUL && INT_MAX == 0x7fffffffL
typedef unsigned int rdch_u32;
typedef int rdch_i32;
#else
#error Store records require a thirty-two-bit integer type
#endif

#endif
