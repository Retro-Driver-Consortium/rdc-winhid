/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * winusbnt.h - what ptp.c, hidparse.c and upad.c take from the NT driver stack's header, for
 * the USB touch pad minidriver: the kit's WDM types, and the calls rdcutpos.c gives them.
 */
#ifndef RDCUTP_WINUSBNT_H
#define RDCUTP_WINUSBNT_H

#include <wdm.h>

#define USB_OK          0
#define USB_ERR_PARAM   (-1)

typedef KIRQL OS_IRQL;

ULONG OsTimeMs(void);
ULONG OsGetConfig(const char *name, ULONG fallback);
OS_IRQL OsLock(void);
void OsUnlock(OS_IRQL old);
void UsbMemSet(void *dst, int value, ULONG len);
void UsbMemCpy(void *dst, const void *src, ULONG len);
void UsbLog(ULONG level, const char *format, ...);

#endif
