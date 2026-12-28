/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdlib.h>
#include "usbinput.h"
#include "core.h"

unsigned int parity_now;

ULONG OsTimeMs(void)
{
    return parity_now;
}

ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    (void)Name;
    return Default;
}
#ifndef RDC_WDM_PINCH
BOOLEAN RdcLegacyPinchPath(void) { return TRUE; }
BOOLEAN RdcLegacyPinchKey(BOOLEAN Down) { (void)Down; return TRUE; }
void RdcLegacyPinchWheel(SHORT Detents) { (void)Detents; abort(); }
#endif
OS_IRQL OsLock(void) { return 0; }
void OsUnlock(OS_IRQL Old) { (void)Old; }
void UsbLog(ULONG Level, const char *Fmt, ...) { (void)Level; (void)Fmt; }
void OsKbdInput(const USB_KEY_EVENT *Events, ULONG Count)
{
    (void)Events;
    (void)Count;
}
ULONG OsGetConfig(const char *name, ULONG fallback)
{
    (void)name;
    return fallback;
}

void UsbMemSet(void *dst, int value, ULONG len)
{
    memset(dst, value, len);
}

void UsbMemCpy(void *dst, const void *src, ULONG len)
{
    memcpy(dst, src, len);
}

u32 plat_ms(void)
{
    return parity_now;
}

u32 irq_save(void)
{
    return 0;
}

void irq_restore(u32 flags)
{
    (void)flags;
}

void kprintf(const char *format, ...)
{
    (void)format;
}

/* The contact interfaces must deliver through the installed callbacks. */
void HidExtMouse(void *handle, UCHAR buttons, LONG dx, LONG dy, SHORT wheel, SHORT pan)
{
    (void)handle;
    (void)buttons;
    (void)dx;
    (void)dy;
    (void)wheel;
    (void)pan;
    abort();
}

LONG HidGetField(const UCHAR *report, ULONG len, const HID_FIELD *field, ULONG index)
{
    (void)report;
    (void)len;
    (void)field;
    (void)index;
    abort();
}

void plat_mouse(int dx, int dy, int wheel, int pan, int buttons)
{
    (void)dx;
    (void)dy;
    (void)wheel;
    (void)pan;
    (void)buttons;
    abort();
}
