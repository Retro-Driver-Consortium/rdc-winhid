/* SPDX-License-Identifier: GPL-2.0-or-later */
/* winusbnt.h - what a 32-bit host gives the USB touch pad units (usbpad, engine/nt,
   hid/nt/hidparse.c, built with USB_HARNESS): the NT type names and these calls. The
   Windows driver has its own header of this name. */
#ifndef WUNT_CORE_HOST_H
#define WUNT_CORE_HOST_H

#include <stddef.h>

typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef short SHORT;
typedef unsigned long ULONG;
typedef long LONG;
typedef int OS_IRQL;

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define USB_OK 0
#define USB_ERR_PARAM (-1)

ULONG OsTimeMs(void);                               /* milliseconds; may wrap */
ULONG OsGetConfig(const char *name, ULONG fallback); /* a stored setting, or fallback */
OS_IRQL OsLock(void);                               /* serializes the engine's state */
void OsUnlock(OS_IRQL old);
void UsbMemSet(void *dst, int value, ULONG len);
void UsbMemCpy(void *dst, const void *src, ULONG len);
void UsbLog(ULONG level, const char *format, ...);

#endif
