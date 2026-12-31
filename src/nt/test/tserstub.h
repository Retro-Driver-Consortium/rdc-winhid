/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef TSERSTUB_H
#define TSERSTUB_H
#include <windows.h>
#undef SERIAL_LSRMST_ESCAPE
#undef SERIAL_LSRMST_LSR_DATA
#undef SERIAL_LSRMST_LSR_NODATA
#undef SERIAL_LSRMST_MST
#include <ntddser.h>

typedef LONG NTSTATUS;
typedef struct { HANDLE Handle; } KEVENT;
typedef HANDLE PKTHREAD;
typedef struct { WCHAR *Buffer; USHORT Length, MaximumLength; } UNICODE_STRING, *PUNICODE_STRING;
typedef UCHAR KIRQL;
typedef struct {
    ULONG Flags;
    PWSTR Name;
    PVOID EntryContext;
    ULONG DefaultType;
    PVOID DefaultData;
    ULONG DefaultLength;
} RTL_QUERY_REGISTRY_TABLE, *PRTL_QUERY_REGISTRY_TABLE;
typedef struct { PUNICODE_STRING Name; HANDLE Root; } OBJECT_ATTRIBUTES;
typedef struct { ULONG Information; NTSTATUS Status; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION;
typedef void *PFILE_OBJECT;
typedef struct {
    UCHAR MajorFunction;
    struct {
        struct { ULONG IoControlCode, InputBufferLength, OutputBufferLength; } DeviceIoControl;
    } Parameters;
    PFILE_OBJECT FileObject;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct {
    IO_STATUS_BLOCK IoStatus;
    IO_STACK_LOCATION Stack;
    struct { void *SystemBuffer; } AssociatedIrp;
} IRP, *PIRP;
typedef KEY_VALUE_PARTIAL_INFORMATION *PKEY_VALUE_PARTIAL_INFORMATION;
typedef struct { LARGE_INTEGER LastWriteTime; ULONG TitleIndex, NameLength; WCHAR Name[1]; }
    KEY_BASIC_INFORMATION, *PKEY_BASIC_INFORMATION;
typedef void *PDEVICE_OBJECT;
typedef NTSTATUS (NTAPI *DISPATCH)(PDEVICE_OBJECT, PIRP);
typedef struct _DRIVER_OBJECT {
    VOID (NTAPI *DriverUnload)(struct _DRIVER_OBJECT *);
    DISPATCH MajorFunction[32];
    PDEVICE_OBJECT DeviceObject;
} DRIVER_OBJECT, *PDRIVER_OBJECT;
typedef struct { USHORT MakeCode, Flags; } USB_KEY_EVENT;
typedef struct { USHORT ButtonFlags; SHORT Wheel, Pan; UCHAR Absolute, Pad; LONG X, Y; } USB_MOUSE_EVENT;
typedef struct { void *Unused[6]; BOOLEAN (*Wheel)(void); void *Buttons; } NT_INPUT_OPS;

#define UKEY_MAKE 0
#define UKEY_BREAK 1
#define UKEY_E0 2
#define UMOU_WHEEL 0x400
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_CANCELLED ((NTSTATUS)0xc0000120)
#define RTL_REGISTRY_ABSOLUTE 0
#define RTL_QUERY_REGISTRY_DIRECT 0x20
#define NonPagedPool 0
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xc0000023)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xc000000d)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xc0000010)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xc0000184)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xc00000b5)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xc00000a3)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xc00000bb)
#define RTL_REGISTRY_SERVICES 2
#define KeyBasicInformation 0
#define STATUS_NO_MORE_ENTRIES ((NTSTATUS)0x8000001a)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xc0000022)
#define STATUS_SHARING_VIOLATION ((NTSTATUS)0xc0000043)
#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
#define InsertTailList(h, e) ((e)->Flink = (h), (e)->Blink = (h)->Blink, \
                              (h)->Blink->Flink = (e), (h)->Blink = (e))
#define RemoveEntryList(e) ((e)->Blink->Flink = (e)->Flink, (e)->Flink->Blink = (e)->Blink)
NTSTATUS ZwEnumerateKey(HANDLE, ULONG, int, void *, ULONG, ULONG *);
NTSTATUS ZwQueryKey(HANDLE, int, void *, ULONG, ULONG *);
BOOLEAN RtlEqualUnicodeString(const UNICODE_STRING *, const UNICODE_STRING *, BOOLEAN);
ULONG NtStatusConsoleEpoch(PULONG);
BOOLEAN NtStatusCallerActive(PIRP, ULONG);
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xc0000034)
#define STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xc000003a)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xc000000e)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xc000009c)
#define STATUS_PARITY_ERROR ((NTSTATUS)0xc000002b)
#define STATUS_DATA_OVERRUN ((NTSTATUS)0xc000003c)
#define STATUS_DATA_ERROR ((NTSTATUS)0xc000003e)
#define STATUS_CRC_ERROR ((NTSTATUS)0xc000003f)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xc000009a)
#define OBJ_CASE_INSENSITIVE 0x40
#define FILE_SYNCHRONOUS_IO_NONALERT 0x20
#define KeyValuePartialInformation 2
#define NotificationEvent 0
#define SynchronizationEvent 1
#define Executive 0
#define KernelMode 0
#define IO_NO_INCREMENT 0
#define MAXULONG 0xffffffffUL
#define IRP_MJ_CREATE 0
#define IRP_MJ_CLOSE 2
#define IRP_MJ_CLEANUP 18
#define IRP_MJ_DEVICE_CONTROL 14
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 15
#define IRP_MJ_SHUTDOWN 16
#define LOG_INFO 2

#define InitializeObjectAttributes(a, n, f, r, s) ((a)->Name = (n), (a)->Root = (r))
#define IoGetCurrentIrpStackLocation(irp) (&(irp)->Stack)
#define IoCompleteRequest(irp, increment) ((void)0)
void RtlInitUnicodeString(PUNICODE_STRING, const WCHAR *);

void KeInitializeEvent(KEVENT *, int, BOOLEAN);
NTSTATUS KeWaitForSingleObject(void *, int, int, BOOLEAN, LARGE_INTEGER *);
void KeSetEvent(KEVENT *, int, BOOLEAN);
PKTHREAD KeGetCurrentThread(void);
NTSTATUS ObReferenceObjectByPointer(void *, ULONG, void *, int);
void ObDereferenceObject(void *);
NTSTATUS PsCreateSystemThread(HANDLE *, ULONG, void *, void *, void *,
                              VOID (NTAPI *)(PVOID), PVOID);
void PsTerminateSystemThread(NTSTATUS);
NTSTATUS ZwOpenFile(HANDLE *, ULONG, OBJECT_ATTRIBUTES *, PIO_STATUS_BLOCK, ULONG, ULONG);
NTSTATUS ZwDeviceIoControlFile(HANDLE, HANDLE, void *, void *, PIO_STATUS_BLOCK,
                               ULONG, void *, ULONG, void *, ULONG);
NTSTATUS ZwReadFile(HANDLE, HANDLE, void *, void *, PIO_STATUS_BLOCK,
                    void *, ULONG, void *, void *);
NTSTATUS ZwClose(HANDLE);
NTSTATUS NtCreateEvent(HANDLE *, ULONG, OBJECT_ATTRIBUTES *, int, BOOLEAN);
NTSTATUS NtWaitForSingleObject(HANDLE, BOOLEAN, LARGE_INTEGER *);
NTSTATUS RtlQueryRegistryValues(ULONG, const WCHAR *, PRTL_QUERY_REGISTRY_TABLE, PVOID, PVOID);
void KeInitializeSpinLock(KSPIN_LOCK *);
void KeAcquireSpinLock(KSPIN_LOCK *, KIRQL *);
void KeReleaseSpinLock(KSPIN_LOCK *, KIRQL);
void *ExAllocatePool(int, ULONG);
ULONG KeQueryTimeIncrement(void);
void WRITE_PORT_UCHAR(PUCHAR, UCHAR);
UCHAR READ_PORT_UCHAR(PUCHAR);
void DbgPrint(const char *, const char *);
ULONG OsLogRead(char *, ULONG);
NTSTATUS ZwOpenKey(HANDLE *, ULONG, OBJECT_ATTRIBUTES *);
NTSTATUS ZwQueryValueKey(HANDLE, UNICODE_STRING *, int, void *, ULONG, ULONG *);
NTSTATUS NtInputCreate(PDRIVER_OBJECT);
NTSTATUS NtInputIoctl(PDEVICE_OBJECT, PIRP);
void NtInputRegisterOps(const NT_INPUT_OPS *);
void NtInputService(void);
NTSTATUS IoRegisterShutdownNotification(PDEVICE_OBJECT);
void IoUnregisterShutdownNotification(PDEVICE_OBJECT);
void NtOsInit(PUNICODE_STRING, const WCHAR *);
void NtKernelInit(PDRIVER_OBJECT);
void RdcSetLoad(PUNICODE_STRING, const WCHAR *);
ULONG OsGetConfig(const char *, ULONG);
ULONG OsTimeMs(void);
void *OsAlloc(ULONG);
void OsFree(void *);
void OsKbdInput(const USB_KEY_EVENT *, ULONG);
void OsMouseInput(const USB_MOUSE_EVENT *);
ULONG RdcLevelRead(void);
ULONG RdcLogLevel(void);
void RdcSetLevel(ULONG);
void RdcCtlInstall(PDRIVER_OBJECT);
void RdcCtlRemove(void);
void OsLogStr(const char *);
#define UsbFormat _snprintf
NTSTATUS RtlCreateRegistryKey(ULONG, WCHAR *);
NTSTATUS RtlWriteRegistryValue(ULONG, WCHAR *, WCHAR *, ULONG, void *, ULONG);
extern ULONG UsbDebugLevel;
extern UNICODE_STRING NtRegistryPath;
#endif
