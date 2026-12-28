/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcutpos.c - what the pad core and the gesture engine ask of the system (winusbnt.h), and
 * the settings. The engine reads its settings while the device lock is held, so the values
 * are read from the registry at each start and looked up in memory after that. Every pad of
 * the machine shares them, those of the pad started last on Windows 95, 98 and Me.
 */
#include "rdcutpdv.h"
#include "rdchsetrd.h"

static const struct {
    const char *Name;
    PCWSTR Value;
} Names[] = {
    { "TouchpadGestures",    L"TouchpadGestures" },
    { "TouchpadTap",         L"TouchpadTap" },
    { "TouchpadTapTime",     L"TouchpadTapTime" },
    { "TouchpadScroll",      L"TouchpadScroll" },
    { "TouchpadEdgeScroll",  L"TouchpadEdgeScroll" },
    { "TouchpadSpeed",       L"TouchpadSpeed" },
    { "TouchpadAccel",       L"TouchpadAccel" },
    { "TouchpadScrollSpeed", L"TouchpadScrollSpeed" },
    { "TouchpadSwipe",       L"TouchpadSwipe" },
    { "TouchpadTwoFingerRight", L"TouchpadTwoFingerRight" },
    { "TouchpadCornerRight", L"TouchpadCornerRight" },
    { "TouchpadTapDrag",     L"TouchpadTapDrag" },
    { "TouchpadDragLock",    L"TouchpadDragLock" },
    { "TouchpadPinch",       L"TouchpadPinch" },
    { "WheelMode",           L"WheelMode" },
    { "HostedWheel",         L"HostedWheel" },
};
#define NAMES (sizeof(Names) / sizeof(Names[0]))

typedef struct {
    ULONG Values[NAMES];
    UCHAR Present[NAMES];
} SETTINGS;

static SETTINGS Now, Read;
static KSPIN_LOCK SettingsLock;
static KEVENT ReadGate;             /* one reader of the registry at a time */

/* <the driver's registry path>\Parameters; empty where the path is not an NT one. */
static WCHAR Service[260];

/* DriverEntry. Windows 2000 and later give a full path, as rdc-winwdm's host does on NT;
   Windows 98 and Me give their own form, and keep the settings in the driver key alone. */
void UtSettingsInit(PUNICODE_STRING path)
{
    static const WCHAR tail[] = L"\\Parameters";

    KeInitializeSpinLock(&SettingsLock);
    KeInitializeEvent(&ReadGate, SynchronizationEvent, TRUE);
    Service[0] = 0;
    if (path == NULL || path->Length == 0 || path->Buffer[0] != L'\\' ||
        path->Length > sizeof(Service) - sizeof(tail))
        return;
    RtlCopyMemory(Service, path->Buffer, path->Length);
    RtlCopyMemory(Service + path->Length / sizeof(WCHAR), tail, sizeof(tail));
}

/* Windows NT, 2000 and later, or rdc-winwdm's host on NT: they give a full path. */
BOOLEAN UtOnNt(void)
{
    return (BOOLEAN)(Service[0] != 0);
}

/* Under rdc-winwdm's host on Windows 95 and NT 3.1 to 4.0: the packages for those systems say
   so. Known once a pad's start has read the settings. */
BOOLEAN UtHosted(void)
{
    return (BOOLEAN)(OsGetConfig("HostedWheel", 0) == 1);
}

static BOOLEAN Same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (BOOLEAN)(*a == *b);
}

static void ReadKey(HANDLE key)
{
    ULONG i, got;

    for (i = 0; i < NAMES; i++) {
        UNICODE_STRING name;
        UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
        PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;

        RtlInitUnicodeString(&name, Names[i].Value);
        if (!NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation, v, sizeof(buf), &got)))
            continue;
        /* REG_DWORD, or the 4-byte REG_BINARY a 9x INF writes. */
        if ((v->Type == REG_DWORD || v->Type == REG_BINARY) && v->DataLength == sizeof(ULONG)) {
            Read.Values[i] = v->Data[0] | ((ULONG)v->Data[1] << 8) | ((ULONG)v->Data[2] << 16) |
                        ((ULONG)v->Data[3] << 24);
            Read.Present[i] = 1;
        }
    }
}

static void ReadService(void)
{
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING name;
    HANDLE key;

    if (Service[0] == 0)
        return;
    RtlInitUnicodeString(&name, Service);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&key, KEY_READ, &attributes))) {
        ReadKey(key);
        ZwClose(key);
    }
}

/* DriverEntry, before any pad: rdc-winwdm's host on NT, by the service's own settings. */
BOOLEAN UtHostedNt(void)
{
    ULONG i;

    RtlZeroMemory(&Read, sizeof(Read));
    ReadService();
    for (i = 0; i < NAMES; i++) {
        if (Read.Present[i] && Same(Names[i].Name, "HostedWheel"))
            return (BOOLEAN)(Read.Values[i] == 1);
    }
    return FALSE;
}

/* PASSIVE_LEVEL. The driver key, where the 9x INF writes, then the service's Parameters key,
   where the NT INF writes. */
void UtLoadSettings(PDEVICE_OBJECT pdo)
{
    HANDLE key;
    KIRQL irql;

    KeWaitForSingleObject(&ReadGate, Executive, KernelMode, FALSE, NULL);
    RtlZeroMemory(&Read, sizeof(Read));
    if (NT_SUCCESS(IoOpenDeviceRegistryKey(pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key))) {
        ReadKey(key);
        ZwClose(key);
    }
    ReadService();
    /* whole at once: another pad's engine may be reading them */
    KeAcquireSpinLock(&SettingsLock, &irql);
    Now = Read;
    KeReleaseSpinLock(&SettingsLock, irql);
    KeSetEvent(&ReadGate, IO_NO_INCREMENT, FALSE);
}

ULONG OsGetConfig(const char *name, ULONG fallback)
{
    KIRQL irql;
    ULONG i;

    KeAcquireSpinLock(&SettingsLock, &irql);
    for (i = 0; i < NAMES; i++) {
        if (Now.Present[i] && Same(name, Names[i].Name)) {
            fallback = Now.Values[i];
            break;
        }
    }
    KeReleaseSpinLock(&SettingsLock, irql);
    return fallback;
}

ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    return OsGetConfig(Name, Default);
}

/* Milliseconds, to the tick, wrapping at 2^32 as the engine's differences expect: a whole
   number of milliseconds a tick, with no 64-bit arithmetic. */
ULONG OsTimeMs(void)
{
    LARGE_INTEGER ticks;

    KeQueryTickCount(&ticks);
    return ticks.LowPart * ((KeQueryTimeIncrement() + 5000) / 10000);
}

/* ptp.c locks only around its own notices; its callers here already hold the device lock. */
OS_IRQL OsLock(void)
{
    return PASSIVE_LEVEL;
}

void OsUnlock(OS_IRQL old)
{
    UNREFERENCED_PARAMETER(old);
}

void UsbMemSet(void *dst, int value, ULONG len)
{
    RtlFillMemory(dst, len, (UCHAR)value);
}

void UsbMemCpy(void *dst, const void *src, ULONG len)
{
    RtlCopyMemory(dst, src, len);
}

void UsbLog(ULONG level, const char *format, ...)
{
    UNREFERENCED_PARAMETER(level);
    UNREFERENCED_PARAMETER(format);
}
