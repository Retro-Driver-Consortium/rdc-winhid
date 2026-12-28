/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WH_TYPES_H
#define WH_TYPES_H

#include <limits.h>
#if CHAR_BIT != 8 || UCHAR_MAX != 255U || SCHAR_MIN != (-127 - 1)
#error Unsupported byte width
#endif
#if USHRT_MAX != 65535U || SHRT_MIN != (-32767 - 1)
#error Unsupported short width
#endif

typedef unsigned char wh_u8;
typedef signed char wh_s8;
typedef unsigned short wh_u16;
typedef signed short wh_s16;
#if defined(_MSC_VER) && ULONG_MAX == 4294967295UL && LONG_MIN == (-2147483647L - 1)
typedef unsigned long wh_u32;
typedef signed long wh_s32;
#elif UINT_MAX == 4294967295UL && INT_MIN == (-2147483647L - 1)
typedef unsigned int wh_u32;
typedef signed int wh_s32;
#elif ULONG_MAX == 4294967295UL && LONG_MIN == (-2147483647L - 1)
typedef unsigned long wh_u32;
typedef signed long wh_s32;
#else
#error No 32-bit integer type
#endif

typedef char wh_check_u8[sizeof(wh_u8) == 1 ? 1 : -1];
typedef char wh_check_u16[sizeof(wh_u16) == 2 ? 1 : -1];
typedef char wh_check_u32[sizeof(wh_u32) == 4 ? 1 : -1];

#define WH_OK          0
#define WH_IDLE        2
#define WH_PENDING     3
#define WH_ABSENT      6
#define WH_UNSUPPORTED -1
#define WH_INVALID   -2
#define WH_FULL       -4
#define WH_NO_MEMORY  -5
#define WH_NACK       -6
#define WH_TIMEOUT    -7
#define WH_NOT_READY -8
#define WH_NO_TARGET  -9
#define WH_DENIED    -10
#define WH_IO        -11
#define WH_BUSY      -12

#endif
