/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * wdm.h - the declarations src/nt/wdm/wdmps2.c takes from the WDM host and the
 * kernel, reduced for the host fixture tfltgate.c, which defines them.
 * Build with -fshort-wchar.
 */
#ifndef PLAT_WDM_H
#define PLAT_WDM_H

#include <stddef.h>
#include <string.h>
#include "winusbnt.h"
#include "usbinput.h"

#define NTAPI
#define VOID void
#define UNREFERENCED(a) (void)(a)
typedef void *PVOID, *HANDLE, **PHANDLE;
typedef char CHAR, CCHAR;
typedef UCHAR *PUCHAR;
typedef BOOLEAN *PBOOLEAN;
typedef ULONG *PULONG, ACCESS_MASK, KIRQL;
typedef LONG *PLONG;
typedef LONG NTSTATUS;
typedef __WCHAR_TYPE__ WCHAR;
typedef WCHAR *PWSTR;
typedef void *PKINTERRUPT;
typedef size_t ULONG_PTR, KSPIN_LOCK, *PKSPIN_LOCK;
typedef BOOLEAN (*PKSYNCHRONIZE_ROUTINE)(PVOID);

#define STATUS_SUCCESS 0
#define STATUS_BUFFER_TOO_SMALL (-1)
#define STATUS_BUFFER_OVERFLOW (-2)
#define STATUS_OBJECT_NAME_NOT_FOUND (-3)
#define STATUS_ACCESS_DENIED (-4)
#define STATUS_INVALID_DEVICE_REQUEST (-5)
#define STATUS_SHARING_VIOLATION (-6)
#define STATUS_NOT_SUPPORTED (-7)
#define NT_SUCCESS(s) ((s) >= 0)
#define DISPATCH_LEVEL 2

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
#define IsListEmpty(h) ((h)->Flink == (h))
#define InsertTailList(h, e) ((e)->Flink = (h), (e)->Blink = (h)->Blink, (h)->Blink->Flink = (e), (h)->Blink = (e))
#define RemoveEntryList(e) ((e)->Blink->Flink = (e)->Flink, (e)->Flink->Blink = (e)->Blink)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define FIELD_OFFSET(t, f) ((LONG)offsetof(t, f))
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))

typedef struct { unsigned short Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { HANDLE Root; PUNICODE_STRING Name; } OBJECT_ATTRIBUTES;
#define InitializeObjectAttributes(o, n, a, r, s) ((o)->Name = (n), (o)->Root = (r))
#define OBJ_CASE_INSENSITIVE 0
#define OBJ_KERNEL_HANDLE 0
#define KEY_QUERY_VALUE 1
#define KEY_ENUMERATE_SUB_KEYS 8
#define REG_SZ 1
#define REG_MULTI_SZ 7
typedef enum { KeyValuePartialInformation } KEY_VALUE_INFORMATION_CLASS;
typedef enum { KeyBasicInformation } KEY_INFORMATION_CLASS;
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION,
    *PKEY_VALUE_PARTIAL_INFORMATION;
typedef struct { ULONG NameLength; WCHAR Name[1]; } KEY_BASIC_INFORMATION;
typedef enum { DevicePropertyHardwareID, DevicePropertyCompatibleIDs, DevicePropertyDriverKeyName }
    DEVICE_REGISTRY_PROPERTY;

typedef struct _DRIVER_OBJECT { int Unused; } *PDRIVER_OBJECT;
typedef struct _DEVICE_OBJECT { void *DeviceExtension; CCHAR StackSize; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { UCHAR MajorFunction, MinorFunction;
    struct { struct { ULONG IoControlCode; PVOID Type3InputBuffer; ULONG InputBufferLength; } DeviceIoControl;
             struct { int IdType; } QueryId; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct _IRP { IO_STACK_LOCATION Stack; int RequestorMode, PendingReturned;
    struct { NTSTATUS Status; size_t Information; } IoStatus;
    struct { PVOID SystemBuffer; } AssociatedIrp; } IRP, *PIRP;
enum { KernelMode, UserMode };
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 15
#define IRP_MJ_PNP 27
#define IRP_MN_QUERY_ID 19
#define BusQueryDeviceID 0
#define METHOD_NEITHER 3
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoSetNextIrpStackLocation(i) ((void)(i))
#define IoCopyCurrentIrpStackLocationToNext(i) ((void)(i))
#define IoSetCompletionRoutine(i, r, c, a, b, d) ((void)(r), (void)(c))
#define IoMarkIrpPending(i) ((void)(i))

#define WDM_FILTER 14
typedef int IO_REMOVE_LOCK;
#define IoAcquireRemoveLock(l, i) ((void)(l), (void)(i), STATUS_SUCCESS)
#define IoReleaseRemoveLock(l, i) ((void)(l), (void)(i))
typedef struct _WDM_EXT WDM_EXT;
typedef struct _WDM_ROLE {
    const WCHAR *Id;
    ULONG Kind, ExtensionBytes;
    NTSTATUS (*Attach)(WDM_EXT *X);
    NTSTATUS (*Start)(WDM_EXT *X);
    void (*Stop)(WDM_EXT *X);
    void (*Suspend)(WDM_EXT *X);
    void (*Resume)(WDM_EXT *X);
    NTSTATUS (*Ioctl)(WDM_EXT *X, PIRP Irp);
} WDM_ROLE;
struct _WDM_EXT {
    struct { PDEVICE_OBJECT Self; } Nt;
    PDEVICE_OBJECT Lower, Pdo;
    IO_REMOVE_LOCK RemoveLock;
    volatile BOOLEAN Active, Sleeping, Gone;
};
typedef struct _PLAT_IMAGE {
    const char *Name, *Version;
    const WCHAR *ServiceName, *DeviceName, *SymbolicName;
    void (*Init)(PDRIVER_OBJECT);
    void (*Service)(BOOLEAN);
    BOOLEAN (*Poll)(void);
    void (*Suspend)(void);
    void (*Resume)(void);
    void (*Shutdown)(void);
    NTSTATUS (*InputIoctl)(PDEVICE_OBJECT, PIRP);
    NTSTATUS (*ControlIoctl)(PIRP);
} PLAT_IMAGE;

enum { LOG_ERR, LOG_INFO, LOG_DBG };
extern ULONG UsbDebugLevel;
void *OsAlloc(ULONG Size);
void OsFree(void *Ptr);

UCHAR READ_PORT_UCHAR(PUCHAR Port);
void WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value);
void KeStallExecutionProcessor(ULONG Us);
BOOLEAN KeSynchronizeExecution(PKINTERRUPT Int, PKSYNCHRONIZE_ROUTINE Fn, PVOID Ctx);
LONG InterlockedExchange(PLONG P, LONG V);
#define HIGH_LEVEL 31
void KeInitializeSpinLock(PKSPIN_LOCK Lock);
void KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK Lock);
void KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK Lock);
void OsSleepMs(ULONG Ms);
void KeRaiseIrql(KIRQL New, KIRQL *Old);
void KeLowerIrql(KIRQL Old);
void WdmLock(void);
void WdmUnlock(void);
NTSTATUS WdmComplete(PIRP Irp, NTSTATUS St, ULONG Info);
NTSTATUS WdmPass(WDM_EXT *X, PIRP Irp);
NTSTATUS WdmForwardSync(PDEVICE_OBJECT Lower, PIRP Irp);
NTSTATUS IoCallDriver(PDEVICE_OBJECT Dev, PIRP Irp);
PDEVICE_OBJECT IoGetAttachedDeviceReference(PDEVICE_OBJECT Dev);
PIRP IoAllocateIrp(CCHAR Stack, BOOLEAN Quota);
void IoFreeIrp(PIRP Irp);
void ObDereferenceObject(PVOID Object);
void ExFreePool(PVOID P);
NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT Pdo, DEVICE_REGISTRY_PROPERTY Property, ULONG Size, PVOID Data,
                             PULONG Length);
void RtlInitUnicodeString(PUNICODE_STRING Dst, const WCHAR *Src);
BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING A, PUNICODE_STRING B, BOOLEAN IgnoreCase);
NTSTATUS ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, OBJECT_ATTRIBUTES *Attr);
NTSTATUS ZwEnumerateKey(HANDLE Key, ULONG Index, KEY_INFORMATION_CLASS Class, PVOID Data, ULONG Size, PULONG Length);
NTSTATUS ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Data, ULONG Size,
                         PULONG Length);
NTSTATUS ZwClose(HANDLE Key);

#endif
