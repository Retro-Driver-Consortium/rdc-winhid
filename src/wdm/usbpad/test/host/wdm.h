/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * wdm.h - the kernel of the host test tdrv.c: the types and calls rdcutpad.sys uses, over
 * POSIX threads. Written here from the DDK documentation; no kit header is used. Waits,
 * spin locks and completions check the rules that matter to the driver: no wait and no
 * completion under a spin lock.
 */
#ifndef UT_FAKE_WDM_H
#define UT_FAKE_WDM_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#define VOID void
#define NTAPI
#define NTKERNELAPI
/* The kernel is this file, not an image with an export table: tkexp.c tests that search. */
#define _WIN64 1
extern unsigned char SharedPage[0x300];
#define UT_SHARED SharedPage
#define IN
#define OUT
#define FALSE 0
#define TRUE 1
typedef unsigned char UCHAR, BOOLEAN, *PUCHAR;
typedef char CCHAR;
typedef unsigned short USHORT, WCHAR, *PWCHAR;
typedef const WCHAR *PCWSTR;
typedef short SHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG, NTSTATUS, *PLONG;
typedef long long LONGLONG;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID, *HANDLE;
typedef UCHAR KIRQL;
typedef union { LONGLONG QuadPart; struct { ULONG LowPart; LONG HighPart; }; } LARGE_INTEGER;
typedef struct { USHORT Length, MaximumLength; PWCHAR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct LIST_ENTRY { struct LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;

#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS                      0
#define STATUS_TIMEOUT                      0x102
#define STATUS_PENDING                      0x103
#define STATUS_UNSUCCESSFUL                 ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER            ((NTSTATUS)0xC000000D)
#define STATUS_NO_SUCH_DEVICE               ((NTSTATUS)0xC000000E)
#define STATUS_DELETE_PENDING               ((NTSTATUS)0xC0000056)
#define STATUS_INVALID_DEVICE_REQUEST       ((NTSTATUS)0xC0000010)
#define STATUS_DEVICE_BUSY                  ((NTSTATUS)0x80000011)
#define STATUS_MORE_PROCESSING_REQUIRED     ((NTSTATUS)0xC0000016)
#define STATUS_BUFFER_OVERFLOW              ((NTSTATUS)0x80000005)
#define STATUS_BUFFER_TOO_SMALL             ((NTSTATUS)0xC0000023)
#define STATUS_DEVICE_DATA_ERROR            ((NTSTATUS)0xC000009C)
#define STATUS_DEVICE_NOT_CONNECTED         ((NTSTATUS)0xC000009D)
#define STATUS_INSUFFICIENT_RESOURCES       ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_NOT_READY             ((NTSTATUS)0xC00000A3)
#define STATUS_IO_TIMEOUT                   ((NTSTATUS)0xC00000B5)
#define STATUS_NOT_SUPPORTED                ((NTSTATUS)0xC00000BB)
#define STATUS_INTERNAL_ERROR               ((NTSTATUS)0xC00000E5)
#define STATUS_CANCELLED                    ((NTSTATUS)0xC0000120)
#define STATUS_DEVICE_CONFIGURATION_ERROR   ((NTSTATUS)0xC0000182)
#define STATUS_INVALID_BUFFER_SIZE          ((NTSTATUS)0xC0000206)

#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define PAGE_SIZE 4096
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184L)
KIRQL KeGetCurrentIrql(void);

void RtlZeroMemory(void *, size_t);
void RtlFillMemory(void *, size_t, UCHAR);
void RtlCopyMemory(void *, const void *, size_t);
void RtlInitUnicodeString(PUNICODE_STRING, PCWSTR);

#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
#define IsListEmpty(h) ((h)->Flink == (h))
static inline void RemoveEntryList(PLIST_ENTRY e)
{
    e->Blink->Flink = e->Flink;
    e->Flink->Blink = e->Blink;
}
static inline PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h)
{
    PLIST_ENTRY e = h->Flink;
    RemoveEntryList(e);
    return e;
}
static inline void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e)
{
    e->Flink = h;
    e->Blink = h->Blink;
    h->Blink->Flink = e;
    h->Blink = e;
}

/* dispatcher objects: an event, a timer and a thread begin with the same head */
typedef struct { int Signalled, Synchronization; } KEVENT, *PKEVENT, *PRKEVENT;
typedef struct { pthread_mutex_t Mutex; } KSPIN_LOCK;
struct KDPC;
typedef VOID (*PKDEFERRED_ROUTINE)(struct KDPC *, PVOID, PVOID, PVOID);
typedef struct KDPC { PKDEFERRED_ROUTINE Routine; PVOID Context; } KDPC, *PKDPC;
typedef struct KTIMER { KEVENT Head; struct KTIMER *Next; int Set; LONGLONG Due; PKDPC Dpc; } KTIMER;
typedef struct KTHREAD { KEVENT Head; LONG References; } KTHREAD, *PKTHREAD;
enum { NotificationEvent, SynchronizationEvent };
enum { Executive, KernelMode, NonPagedPool };
#define IO_NO_INCREMENT 0
#define THREAD_ALL_ACCESS 0

VOID KeInitializeEvent(PKEVENT, int, BOOLEAN);
LONG KeSetEvent(PKEVENT, LONG, BOOLEAN);
VOID KeClearEvent(PKEVENT);
NTSTATUS KeWaitForSingleObject(PVOID, int, int, BOOLEAN, LARGE_INTEGER *);
VOID KeInitializeSpinLock(KSPIN_LOCK *);
VOID KeAcquireSpinLock(KSPIN_LOCK *, KIRQL *);
VOID KeReleaseSpinLock(KSPIN_LOCK *, KIRQL);
VOID KeInitializeTimer(KTIMER *);
VOID KeInitializeDpc(PKDPC, PKDEFERRED_ROUTINE, PVOID);
BOOLEAN KeSetTimer(KTIMER *, LARGE_INTEGER, PKDPC);
BOOLEAN KeCancelTimer(KTIMER *);
VOID KeQueryTickCount(LARGE_INTEGER *);
ULONG KeQueryTimeIncrement(void);
PKTHREAD KeGetCurrentThread(void);
NTSTATUS PsCreateSystemThread(HANDLE *, ULONG, PVOID, HANDLE, PVOID, VOID (*)(PVOID), PVOID);
NTSTATUS PsTerminateSystemThread(NTSTATUS);
VOID ObReferenceObject(PVOID);
VOID ObDereferenceObject(PVOID);
PVOID ExAllocatePoolWithTag(int, size_t, ULONG);
VOID ExFreePool(PVOID);

/* registry: what the test puts there */
typedef struct { PUNICODE_STRING Name; } OBJECT_ATTRIBUTES;
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION,
    *PKEY_VALUE_PARTIAL_INFORMATION;
#define InitializeObjectAttributes(a, n, f, r, s) ((a)->Name = (n))
enum { KeyValuePartialInformation, PLUGPLAY_REGKEY_DRIVER, PLUGPLAY_REGKEY_DEVICE };
#define KEY_READ 0
#define KEY_QUERY_VALUE 1
#define REG_MULTI_SZ 7
#define STATUS_OBJECT_NAME_NOT_FOUND        ((NTSTATUS)0xC0000034)
#define STATUS_OBJECT_PATH_NOT_FOUND        ((NTSTATUS)0xC000003A)
#define OBJ_CASE_INSENSITIVE 0
#define REG_DWORD 4
#define REG_BINARY 3
struct DEVICE_OBJECT;
NTSTATUS ZwOpenKey(HANDLE *, ULONG, OBJECT_ATTRIBUTES *);
NTSTATUS ZwQueryValueKey(HANDLE, PUNICODE_STRING, int, PVOID, ULONG, ULONG *);
NTSTATUS ZwClose(HANDLE);
NTSTATUS IoOpenDeviceRegistryKey(struct DEVICE_OBJECT *, ULONG, ULONG, HANDLE *);

/* I/O */
#define DO_DEVICE_INITIALIZING 0x80
typedef struct DEVICE_OBJECT { CCHAR StackSize; ULONG Flags; PVOID DeviceExtension; ULONG DeviceType; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PVOID FsContext2; } FILE_OBJECT, *PFILE_OBJECT;
struct IRP;
typedef VOID (*PDRIVER_CANCEL)(PDEVICE_OBJECT, struct IRP *);
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(PDEVICE_OBJECT, struct IRP *, PVOID);
enum { SystemPowerState, DevicePowerState };
enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 };
typedef struct { BOOLEAN SurpriseRemovalOK; } DEVICE_CAPABILITIES;
typedef struct {
    UCHAR MajorFunction, MinorFunction;
    union {
        struct { ULONG OutputBufferLength, InputBufferLength, IoControlCode; PVOID Type3InputBuffer; } DeviceIoControl;
        struct { PVOID Argument1; } Others;
        struct { int Type; union { int DeviceState; } State; } Power;
        struct { DEVICE_CAPABILITIES *Capabilities; } DeviceCapabilities;
    } Parameters;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    PIO_COMPLETION_ROUTINE Completion;
    PVOID Context;
    BOOLEAN Pending;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;
#define IRP_STACK 3
typedef struct IRP {
    struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus;
    PVOID UserBuffer;
    struct { PVOID SystemBuffer; } AssociatedIrp;
    BOOLEAN Cancel, PendingReturned;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    int Top, At;                        /* the issuer's location, the current one */
    IO_STACK_LOCATION Stack[IRP_STACK + 1];
    struct { struct { LIST_ENTRY ListEntry; } Overlay; } Tail;
    KEVENT Done;
    int Completions;
} IRP, *PIRP;
#define IoSizeOfIrp(n) sizeof(IRP)
#define IRP_MJ_PNP 1
#define IRP_MJ_POWER 2
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 3
#define IRP_MJ_CREATE 4
#define IRP_MJ_CLEANUP 5
#define IRP_MJ_CLOSE 6
#define IRP_MJ_DEVICE_CONTROL 7
#define IRP_MJ_MAXIMUM_FUNCTION 7
enum { IRP_MN_START_DEVICE, IRP_MN_STOP_DEVICE, IRP_MN_SURPRISE_REMOVAL, IRP_MN_REMOVE_DEVICE,
       IRP_MN_QUERY_CAPABILITIES, IRP_MN_QUERY_STOP_DEVICE, IRP_MN_CANCEL_STOP_DEVICE,
       IRP_MN_QUERY_REMOVE_DEVICE, IRP_MN_CANCEL_REMOVE_DEVICE, IRP_MN_SET_POWER };
PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP);
PIO_STACK_LOCATION IoGetNextIrpStackLocation(PIRP);
VOID IoCopyCurrentIrpStackLocationToNext(PIRP);
VOID IoSkipCurrentIrpStackLocation(PIRP);
VOID IoSetCompletionRoutine(PIRP, PIO_COMPLETION_ROUTINE, PVOID, BOOLEAN, BOOLEAN, BOOLEAN);
VOID IoMarkIrpPending(PIRP);
NTSTATUS IoCallDriver(PDEVICE_OBJECT, PIRP);
#define PoCallDriver IoCallDriver
VOID PoStartNextPowerIrp(PIRP);
VOID IoCompleteRequest(PIRP, CCHAR);
PIRP IoAllocateIrp(CCHAR, BOOLEAN);
VOID IoInitializeIrp(PIRP, USHORT, CCHAR);
VOID IoFreeIrp(PIRP);
BOOLEAN IoCancelIrp(PIRP);
VOID IoReleaseCancelSpinLock(KIRQL);
PDRIVER_CANCEL IoSetCancelRoutine(PIRP, PDRIVER_CANCEL);

struct DRIVER_OBJECT;
typedef NTSTATUS (*PDRIVER_DISPATCH)(PDEVICE_OBJECT, PIRP);
typedef struct { NTSTATUS (*AddDevice)(struct DRIVER_OBJECT *, PDEVICE_OBJECT); } DRIVER_EXTENSION;
typedef struct DRIVER_OBJECT {
    PDRIVER_DISPATCH MajorFunction[8];
    DRIVER_EXTENSION *DriverExtension;
    VOID (*DriverUnload)(struct DRIVER_OBJECT *);
} DRIVER_OBJECT, *PDRIVER_OBJECT;
#define FILE_DEVICE_UNKNOWN 0x22
NTSTATUS IoCreateDevice(PDRIVER_OBJECT, ULONG, PUNICODE_STRING, ULONG, ULONG, BOOLEAN, PDEVICE_OBJECT *);
VOID IoDeleteDevice(PDEVICE_OBJECT);
NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING, PUNICODE_STRING);
NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING);

#endif
