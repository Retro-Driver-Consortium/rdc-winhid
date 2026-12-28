/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_PS2_DOS_HOST_H
#define RDC_PS2_DOS_HOST_H

#include "wh_types.h"

#ifdef PS2_DOS9X_TEST
#include <stdio.h>
#include <string.h>
#define UsbFormat snprintf
#else
#include "core.h"
#define UsbFormat ksnprintf
#endif
#define UsbMemSet memset
#define UsbMemCpy memcpy

typedef unsigned char UCHAR;
typedef unsigned char BOOLEAN;
typedef wh_u32 ULONG;
typedef wh_s32 LONG;
typedef wh_s16 SHORT;
typedef char PS2_DOS_WORD_WIDTH[(sizeof(LONG) == 4 && sizeof(SHORT) == 2) ? 1 : -1];

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif

#define PTP_PAD_CLICKPAD  0x01
#define PTP_PAD_SEMIMT    0x02
#define PTP_PAD_ONEFINGER 0x04

typedef void (*PTP_OUT)(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan);
typedef struct _PTP_TOUCH {
    ULONG Id;
    LONG X, Y;
} PTP_TOUCH;

ULONG Ps2DosTimeMs(void);
#define OsTimeMs Ps2DosTimeMs

#endif
