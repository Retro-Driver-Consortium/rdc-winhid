/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The host test's stand-in for the types and calls ptp.c, hidparse.c and upad.c use. */
#ifndef UPAD_TEST_WINUSBNT_H
#define UPAD_TEST_WINUSBNT_H

#include <stddef.h>

typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef short SHORT;
typedef unsigned int ULONG;
typedef int LONG;
typedef int OS_IRQL;

#define TRUE 1
#define FALSE 0
#define USB_OK 0
#define USB_ERR_PARAM (-1)

ULONG OsTimeMs(void);
ULONG OsGetConfig(const char *name, ULONG fallback);
OS_IRQL OsLock(void);
void OsUnlock(OS_IRQL old);
void UsbMemSet(void *dst, int value, ULONG len);
void UsbMemCpy(void *dst, const void *src, ULONG len);
void UsbLog(ULONG level, const char *format, ...);

#endif
