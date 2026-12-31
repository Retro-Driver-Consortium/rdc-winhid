/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcutpos.c - what the pad core and the gesture engine ask of the system (winusbnt.h), and
 * the settings. The engine reads its settings while the device lock is held, so the values
 * are read from the registry at each start and looked up in memory after that. Every pad of
 * the machine shares them, those of the pad started last on Windows 95, 98 and Me.
 */
#include "rdcutpdv.h"
#include "rdchset.h"
#include "rdchsetrd.h"
#include "rdchreload.h"

static const struct {
    const char *Name;
    PCWSTR Value;
    ULONG Default;              /* what works when the value is not there */
} Names[] = {
    { "TouchpadGestures", L"TouchpadGestures", RDC_SET_TouchpadGestures_DEFAULT },
    { "TouchpadTap", L"TouchpadTap", RDC_SET_TouchpadTap_DEFAULT },
    { "TouchpadTapTime", L"TouchpadTapTime", RDC_SET_TouchpadTapTime_DEFAULT },
    { "TouchpadScroll", L"TouchpadScroll", RDC_SET_TouchpadScroll_DEFAULT },
    { "TouchpadEdgeScroll", L"TouchpadEdgeScroll", RDC_SET_TouchpadEdgeScroll_DEFAULT },
    { "TouchpadSpeed", L"TouchpadSpeed", RDC_SET_TouchpadSpeed_DEFAULT },
    { "TouchpadAccel", L"TouchpadAccel", RDC_SET_TouchpadAccel_DEFAULT },
    { "TouchpadScrollSpeed", L"TouchpadScrollSpeed", RDC_SET_TouchpadScrollSpeed_DEFAULT },
    { "TouchpadSwipe", L"TouchpadSwipe", RDC_SET_TouchpadSwipe_DEFAULT },
    { "TouchpadTwoFingerRight", L"TouchpadTwoFingerRight", RDC_SET_TouchpadTwoFingerRight_DEFAULT },
    { "TouchpadCornerRight", L"TouchpadCornerRight", RDC_SET_TouchpadCornerRight_DEFAULT },
    { "TouchpadTapDrag", L"TouchpadTapDrag", RDC_SET_TouchpadTapDrag_DEFAULT },
    { "TouchpadDragLock", L"TouchpadDragLock", RDC_SET_TouchpadDragLock_DEFAULT },
    { "TouchpadPinch", L"TouchpadPinch", RDC_SET_TouchpadPinch_DEFAULT },
    { "WheelMode", L"WheelMode", RDC_SET_WheelMode_DEFAULT },
    { "HostedWheel", L"HostedWheel", 0 },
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

/* FALSE: a value is there or not, but could not be read. */
static BOOLEAN ReadKey(HANDLE key)
{
    ULONG i, got;
    BOOLEAN whole = TRUE;

    for (i = 0; i < NAMES; i++) {
        UNICODE_STRING name;
        UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
        PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
        NTSTATUS st;

        RtlInitUnicodeString(&name, Names[i].Value);
        st = ZwQueryValueKey(key, &name, KeyValuePartialInformation, v, sizeof(buf), &got);
        if (!NT_SUCCESS(st)) {
            if (st != STATUS_OBJECT_NAME_NOT_FOUND && st != STATUS_BUFFER_OVERFLOW && st != STATUS_BUFFER_TOO_SMALL)
                whole = FALSE;
            continue;
        }
        /* REG_DWORD, or the 4-byte REG_BINARY a 9x INF writes. */
        if ((v->Type == REG_DWORD || v->Type == REG_BINARY) && v->DataLength == sizeof(ULONG)) {
            Read.Values[i] = v->Data[0] | ((ULONG)v->Data[1] << 8) | ((ULONG)v->Data[2] << 16) |
                        ((ULONG)v->Data[3] << 24);
            Read.Present[i] = 1;
        }
    }
    return whole;
}

/* Both keys may be absent; what is there must be readable. */
static BOOLEAN Absent(NTSTATUS st)
{
    return (BOOLEAN)(st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND);
}

/* *found: there is such a key. FALSE: it could not be read. */
static BOOLEAN ReadService(BOOLEAN *found)
{
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING name;
    HANDLE key;
    NTSTATUS st;
    BOOLEAN whole;

    if (Service[0] == 0)
        return TRUE;
    RtlInitUnicodeString(&name, Service);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwOpenKey(&key, KEY_READ, &attributes);
    if (!NT_SUCCESS(st))
        return Absent(st);
    whole = ReadKey(key);
    ZwClose(key);
    *found = TRUE;
    return whole;
}

/* DriverEntry, before any pad: rdc-winwdm's host on NT, by the service's own settings. */
BOOLEAN UtHostedNt(void)
{
    ULONG i;
    BOOLEAN found;

    RtlZeroMemory(&Read, sizeof(Read));
    (void)ReadService(&found);
    for (i = 0; i < NAMES; i++) {
        if (Read.Present[i] && Same(Names[i].Name, "HostedWheel"))
            return (BOOLEAN)(Read.Values[i] == 1);
    }
    return FALSE;
}

/* Under ReadGate. The driver key, where the 9x INF writes, then the service's Parameters key,
   where the NT INF writes. */
static BOOLEAN ReadAll(PDEVICE_OBJECT pdo)
{
    HANDLE key;
    BOOLEAN found = FALSE, whole;
    NTSTATUS st;

    RtlZeroMemory(&Read, sizeof(Read));
    st = IoOpenDeviceRegistryKey(pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key);
    whole = Absent(st);
    if (NT_SUCCESS(st)) {
        whole = ReadKey(key);
        ZwClose(key);
        found = TRUE;
    }
    if (!ReadService(&found))
        whole = FALSE;
    return (BOOLEAN)(found && whole);
}

/* whole at once: another pad's engine may be reading them */
static void Take(void)
{
    KIRQL irql;

    KeAcquireSpinLock(&SettingsLock, &irql);
    ++RdcSetSerial;         /* RDC_SET_READ */
    Now = Read;
    ++RdcSetSerial;
    KeReleaseSpinLock(&SettingsLock, irql);
}

/* PASSIVE_LEVEL. */
void UtLoadSettings(PDEVICE_OBJECT pdo)
{
    KeWaitForSingleObject(&ReadGate, Executive, KernelMode, FALSE, NULL);
    (void)ReadAll(pdo);
    Take();
    KeSetEvent(&ReadGate, IO_NO_INCREMENT, FALSE);
}

/* Record 0048, PASSIVE_LEVEL: the same while pads run. The engines read their set again between
   two touches. What a pad took at its start is the caller's to name, and a change of pinch
   to count. FALSE: not read, and nothing changed. */
BOOLEAN UtReadAgain(PDEVICE_OBJECT pdo, struct rdch_reload *r, BOOLEAN *pinch)
{
    BOOLEAN found;
    ULONG i;

    KeWaitForSingleObject(&ReadGate, Executive, KernelMode, FALSE, NULL);
    found = ReadAll(pdo);
    if (found) {
        rdch_reload_init(r, RDCH_RL_G_PAD | RDCH_RL_G_MOUSE);
        *pinch = FALSE;
        for (i = 0; i < NAMES; i++) {
            if ((Read.Present[i] ? Read.Values[i] : Names[i].Default) ==
                (Now.Present[i] ? Now.Values[i] : Names[i].Default) ||
                Same(Names[i].Name, RDC_SET_TouchpadGestures) || Same(Names[i].Name, "HostedWheel"))
                continue;
            if (Same(Names[i].Name, RDC_SET_TouchpadPinch))
                *pinch = TRUE;
            else
                r->changed++;
        }
        Take();
    }
    KeSetEvent(&ReadGate, IO_NO_INCREMENT, FALSE);
    return found;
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
