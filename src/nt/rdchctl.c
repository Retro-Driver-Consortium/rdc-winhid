/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ntdrv.h"
#include "platver.h"
#include "rdchctl.h"
#include "rdchdiag.h"
#include "rdchset.h"
#include "rdchsetrd.h"
#include "rdcrefuse.h"
#include "rdchctl_nt.h"
#ifdef RDC_NT_SERIAL
#include "rdctser.h"
#endif
#include "../core/status/rdchstat.h"
#include "../core/status/rdchlive.h"
#include "../core/status/rdchreload.h"
/* The images that own a touch screen have the calibration calls. */
#if defined(RDC_NT_CAL) && \
    (RDC_SET_IMAGE == RDC_SET_IMAGE_HIDI || RDC_SET_IMAGE == RDC_SET_IMAGE_TSER)
#define CTL_CAL
#include "calnt.h"
#endif

/* The DDKs leave these declarations in the IFS interface. */
NTSYSAPI NTSTATUS NTAPI RtlCreateAcl(PACL Acl, ULONG Length, ULONG Revision);
NTSYSAPI NTSTATUS NTAPI RtlAddAccessAllowedAce(PACL Acl, ULONG Revision, ACCESS_MASK Mask, PSID Sid);
NTSYSAPI NTSTATUS NTAPI RtlSetOwnerSecurityDescriptor(PSECURITY_DESCRIPTOR Sd, PSID Owner, BOOLEAN Defaulted);
NTSYSAPI NTSTATUS NTAPI RtlSetGroupSecurityDescriptor(PSECURITY_DESCRIPTOR Sd, PSID Group, BOOLEAN Defaulted);
#if !defined(USB_WDM) || defined(_BLDR_)
NTKERNELAPI VOID NTAPI SeLockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject);
NTKERNELAPI VOID NTAPI SeUnlockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject);
#endif
NTKERNELAPI VOID NTAPI SeFreePrivileges(PPRIVILEGE_SET Privileges);
#ifdef USB_WDM
NTKERNELAPI NTSTATUS NTAPI ObOpenObjectByPointer(PVOID Object, ULONG Attributes,
    PACCESS_STATE AccessState, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PHANDLE Handle);
#ifndef ZwWaitForSingleObject
NTSYSAPI NTSTATUS NTAPI ZwWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout);
#endif
NTSYSAPI NTSTATUS NTAPI ZwSetSecurityObject(HANDLE Handle, SECURITY_INFORMATION Information,
    PSECURITY_DESCRIPTOR Descriptor);
#endif

#if RDC_SET_IMAGE == RDC_SET_IMAGE_PS2
#define CTL_DEVICE L"\\Device\\RdcPs2"
#define CTL_LINK L"\\DosDevices\\RDCPS2"
#define CTL_CAP RDCHCAP_PS2
#define CTL_DRIVER RDCH_DRV_PS2
#elif RDC_SET_IMAGE == RDC_SET_IMAGE_SMB
#define CTL_DEVICE L"\\Device\\RdcSmb"
#define CTL_LINK L"\\DosDevices\\RDCSMB"
#define CTL_CAP RDCHCAP_SMBUS
#define CTL_DRIVER RDCH_DRV_SMBUS
#elif RDC_SET_IMAGE == RDC_SET_IMAGE_HIDI
#define CTL_DEVICE L"\\Device\\RdcHidi"
#define CTL_LINK L"\\DosDevices\\RDCHIDI"
#define CTL_CAP RDCHCAP_I2C_HID
#define CTL_DRIVER RDCH_DRV_I2CHID
#elif RDC_SET_IMAGE == RDC_SET_IMAGE_TSER
#define CTL_DEVICE L"\\Device\\RdcTser"
#define CTL_LINK L"\\DosDevices\\RDCTSER"
#define CTL_CAP (RDCHCAP_SERIAL_TOUCH | RDCHCAP_GET_LOG | RDCHCAP_GET_DIAGNOSTICS | \
                 RDCHCAP_LIST_DEVICES | RDCHCAP_TOUCH_FUNCTIONS)
#define CTL_DRIVER RDCH_DRV_TSER
static PDEVICE_OBJECT SerialControl;
#else
#error Select an NT input image
#endif

#define CTL_TAG 'RHCD'
#define CTL_WRITE (FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES | WRITE_DAC | WRITE_OWNER | DELETE)

typedef struct {
    ULONG Tag;
    ULONG Driver;
    volatile ULONG Deleted;
} CTL_EXTENSION;

/* Absolute descriptor and fixed SIDs in the public WinNT.h layout.
   Keeping the SIDs in initialized storage avoids RtlInitializeSid on NT 3.1. */
typedef struct {
    UCHAR Revision;
    UCHAR Sbz1;
    USHORT Control;
    PSID Owner, Group;
    PACL Sacl, Dacl;
} CTL_SECURITY;

typedef struct {
    UCHAR Revision, Count;
    UCHAR Authority[6];
    ULONG SubAuthority[2];
} CTL_SID;

static CTL_SID Everyone = { 1, 1, { 0, 0, 0, 0, 0, 1 }, { 0, 0 } };
static CTL_SID System = { 1, 1, { 0, 0, 0, 0, 0, 5 }, { 18, 0 } };
static CTL_SID Admins = { 1, 2, { 0, 0, 0, 0, 0, 5 }, { 32, 544 } };
static CTL_SECURITY Security;
static union {
    ACL Header;
    ULONG Buffer[18];  /* ACL header and three allow ACEs with the SIDs above. */
} Acl;
static const ULONG Version[] = { PLAT_FILE_VERSION };
static const UCHAR WriteOpen;
static struct rdch_st_state StatusState;
/* Acquired before the image provider lock. Retirement takes the same gate. */
static KEVENT StatusGate;
static PDRIVER_DISPATCH HostDispatch[IRP_MJ_MAXIMUM_FUNCTION + 1];

static BOOLEAN IsWriteOpen(PFILE_OBJECT File)
{
    return (BOOLEAN)(File != NULL && File->FsContext == &WriteOpen);
}

static NTSTATUS BuildSecurity(void)
{
    NTSTATUS status;

    status = RtlCreateSecurityDescriptor(&Security, SECURITY_DESCRIPTOR_REVISION);
    if (!NT_SUCCESS(status)) return status;
    status = RtlCreateAcl(&Acl.Header, sizeof(Acl), ACL_REVISION);
    if (!NT_SUCCESS(status)) return status;
    status = RtlAddAccessAllowedAce(&Acl.Header, ACL_REVISION, FILE_GENERIC_READ, &Everyone);
    if (!NT_SUCCESS(status)) return status;
    status = RtlAddAccessAllowedAce(&Acl.Header, ACL_REVISION, FILE_ALL_ACCESS, &Admins);
    if (!NT_SUCCESS(status)) return status;
    status = RtlAddAccessAllowedAce(&Acl.Header, ACL_REVISION, FILE_ALL_ACCESS, &System);
    if (!NT_SUCCESS(status)) return status;
    status = RtlSetOwnerSecurityDescriptor(&Security, &System, FALSE);
    if (!NT_SUCCESS(status)) return status;
    status = RtlSetGroupSecurityDescriptor(&Security, &Admins, FALSE);
    if (!NT_SUCCESS(status)) return status;
    return RtlSetDaclSecurityDescriptor(&Security, TRUE, &Acl.Header, FALSE);
}

static void ReportFailure(NTSTATUS Status)
{
    if (RdcLogLevel() >= 1) {
        char line[80];

        UsbFormat(line, sizeof(line), "nt: the control device was not created (%08x); the log cannot be read\n",
                  (ULONG)Status);
        OsLogStr(line);
    }
    RdcRefuseControl(99, 1, Status);
}

static NTSTATUS CreateControl(PDRIVER_OBJECT Driver, PDEVICE_OBJECT *Control)
{
    UNICODE_STRING name, link;
    PDEVICE_OBJECT dev;
    CTL_EXTENSION *ext;
    NTSTATUS status;
#ifdef USB_WDM
    HANDLE handle;
#endif

    RtlInitUnicodeString(&name, CTL_DEVICE);
    status = IoCreateDevice(Driver, sizeof(*ext), &name, FILE_DEVICE_UNKNOWN,
#ifdef USB_WDM
                            FILE_DEVICE_SECURE_OPEN,
#else
                            0,
#endif
                            FALSE, &dev);
    if (!NT_SUCCESS(status)) return status;
    ext = dev->DeviceExtension;
    ext->Tag = CTL_TAG;
    ext->Driver = CTL_DRIVER;
    ext->Deleted = FALSE;
    dev->Flags |= DO_BUFFERED_IO;
#ifdef USB_WDM
    status = ObOpenObjectByPointer(dev, OBJ_KERNEL_HANDLE, NULL, WRITE_DAC, NULL, KernelMode, &handle);
    if (NT_SUCCESS(status)) {
        status = ZwSetSecurityObject(handle, DACL_SECURITY_INFORMATION, &Security);
        ZwClose(handle);
    }
#else
    /* Old kernels use the create dispatch check, with the ACL built above. */
    status = STATUS_SUCCESS;
#endif
    if (NT_SUCCESS(status)) status = IoRegisterShutdownNotification(dev);
    if (NT_SUCCESS(status)) {
        RtlInitUnicodeString(&link, CTL_LINK);
        status = IoCreateSymbolicLink(&link, &name);
        if (NT_SUCCESS(status)) {
            KeWaitForSingleObject(&StatusGate, Executive, KernelMode, FALSE, NULL);
#ifdef CTL_CAL
            /* Without this flag a client offers no calibration. */
            rdch_st_init(&StatusState, RDCH_ST_F_CAPTURE_ABI);
#else
            rdch_st_init(&StatusState, 0);
#endif
            KeSetEvent(&StatusGate, 0, FALSE);
            *Control = dev;
            NtChannelStart(dev);
            dev->Flags &= ~DO_DEVICE_INITIALIZING;
            return STATUS_SUCCESS;
        }
        IoUnregisterShutdownNotification(dev);
    }
    IoDeleteDevice(dev);
    return status;
}

static NTSTATUS ControlCreate(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PFILE_OBJECT file = Stack->FileObject;
    PIO_SECURITY_CONTEXT context = Stack->Parameters.Create.SecurityContext;
    ACCESS_MASK desired, granted = 0;
    GENERIC_MAPPING mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
    PSECURITY_SUBJECT_CONTEXT subject;
    PPRIVILEGE_SET privileges = NULL;
    NTSTATUS status;
    BOOLEAN allowed;
    BOOLEAN kernelOpen = Irp->RequestorMode == KernelMode && !(Stack->Flags & SL_FORCE_ACCESS_CHECK);

    if (file == NULL) return STATUS_INVALID_PARAMETER;
    if (file->FileName.Length != 0) return STATUS_OBJECT_NAME_NOT_FOUND;
    file->FsContext = NULL;
    file->FsContext2 = NULL;
    if (context == NULL || (!kernelOpen && context->AccessState == NULL))
        return STATUS_ACCESS_DENIED;
    /* The device access check may already have consumed the request. */
    desired = context->AccessState != NULL ? context->AccessState->OriginalDesiredAccess :
                                           context->DesiredAccess;
    RtlMapGenericMask(&desired, &mapping);
    if (kernelOpen) {
        granted = (desired & MAXIMUM_ALLOWED) ? FILE_ALL_ACCESS : desired;
    } else {
        subject = &context->AccessState->SubjectSecurityContext;
        SeLockSubjectContext(subject);
        allowed = SeAccessCheck(&Security, subject, TRUE, desired, 0, &privileges,
                                &mapping, UserMode, &granted, &status);
        SeUnlockSubjectContext(subject);
        if (privileges != NULL) SeFreePrivileges(privileges);
        if (!allowed && (desired & CTL_WRITE)) return STATUS_ACCESS_DENIED;
        if (!allowed) granted = 0;
    }
    if (granted & FILE_WRITE_DATA) file->FsContext = (PVOID)&WriteOpen;
    return STATUS_SUCCESS;
}

/* Binding can be refused before discovery identifies the device. */
ULONG NtStatusRefusal(struct rdch_st_row *Rows, ULONG Max)
{
    const struct rdch_st_row row = { 0xffffffffUL, 1, RDCH_ST_KIND_REFUSAL,
                                   RDCH_ST_S_FAULT_OR_REFUSED,
                                   RDCH_ST_R_BINDING_REFUSED, 0, 0, 0 };

    if (Max == 0) return 0;
    Rows[0] = row;
    return 1;
}

#ifdef USB_WDM
static volatile BOOLEAN StatusBindingRefused;

void NtStatusNoteRefusal(void)
{
    StatusBindingRefused = TRUE;
}

ULONG NtStatusAppendRefusal(struct rdch_st_row *Rows, ULONG Max, ULONG Count)
{
    if (StatusBindingRefused && Count < Max)
        Count += NtStatusRefusal(Rows + Count, Max - Count);
    return Count;
}
#endif

static NTSTATUS ControlStatus(PIRP Irp, ULONG Capacity, const CTL_EXTENSION *Ext)
{
    struct rdch_st_row rows[RDCH_ST_MAX_ROWS + 1];
    UCHAR answer[RDCH_ST_MAX_BLOCK];
    ULONG count, bytes = 0;
    BOOLEAN active;
    ULONG epoch, console;
    NTSTATUS status = STATUS_SUCCESS;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (Capacity < RDCH_ST_HEADER_SIZE) return STATUS_BUFFER_TOO_SMALL;
    KeWaitForSingleObject(&StatusGate, Executive, KernelMode, FALSE, NULL);
    if (Ext->Deleted) {
        status = STATUS_DELETE_PENDING;
    } else {
        epoch = NtStatusConsoleEpoch(&console);
        active = NtStatusCallerActive(Irp, console);
        count = NtStatusRows(rows, RDCH_ST_MAX_ROWS + 1);
        if (count > RDCH_ST_MAX_ROWS + 1 || rdch_st_update(&StatusState, rows, count) != 0)
            status = STATUS_DEVICE_DATA_ERROR;
        else {
            ULONG publishEpoch = NtStatusConsoleEpoch(NULL);
            bytes = rdch_st_answer(&StatusState, active && epoch == publishEpoch, answer, Capacity);
        }
    }
    if (NT_SUCCESS(status)) {
        UsbMemCpy(Irp->AssociatedIrp.SystemBuffer, answer, bytes);
        Irp->IoStatus.Information = bytes;
    }
    KeSetEvent(&StatusGate, 0, FALSE);
    return status;
}

/* Record 0047. The same gate and the same caller rule as Status. A caller
 * without the right starts no collection. */
static NTSTATUS ControlLive(PIRP Irp, ULONG Capacity, const CTL_EXTENSION *Ext)
{
    static struct rdch_live_row rows[RDCH_LV_MAX_ROWS + 1];     /* too large for the stack */
    UCHAR *out = Irp->AssociatedIrp.SystemBuffer;
    ULONG count, bytes = 0, console, epoch, now;
    NTSTATUS status = STATUS_SUCCESS;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (Capacity < RDCH_LV_HEADER_SIZE) return STATUS_BUFFER_TOO_SMALL;
    KeWaitForSingleObject(&StatusGate, Executive, KernelMode, FALSE, NULL);
    if (Ext->Deleted) {
        status = STATUS_DELETE_PENDING;
    } else {
        epoch = NtStatusConsoleEpoch(&console);
        if (NtStatusCallerActive(Irp, console)) {
            now = OsTimeMs();
            rdch_live_ask(&rdch_live, now, epoch);
            count = NtLiveRows(rows, RDCH_LV_MAX_ROWS + 1);
            /* The console may have gone to another session meanwhile. */
            if (epoch == NtStatusConsoleEpoch(NULL))
                bytes = rdch_live_answer(rows, count, &rdch_live, now, out, Capacity);
        }
        if (bytes == 0) bytes = rdch_live_withheld(out, Capacity);
        Irp->IoStatus.Information = bytes;
    }
    KeSetEvent(&StatusGate, 0, FALSE);
    return status;
}

/* Record 0048. The writer's rule is the caller's. */
static NTSTATUS ControlReload(PIRP Irp, ULONG In, ULONG Capacity, const CTL_EXTENSION *Ext)
{
    static struct rdch_reload reload;
    static struct rdch_st_row rows[RDCH_ST_MAX_ROWS + 1];
    ULONG count, i, state = 0, pad = 0;
    NTSTATUS status = STATUS_SUCCESS;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (In) return STATUS_INVALID_PARAMETER;
    if (Capacity < RDCH_RL_HEADER_SIZE) return STATUS_BUFFER_TOO_SMALL;
    KeWaitForSingleObject(&StatusGate, Executive, KernelMode, FALSE, NULL);
    count = NtStatusRows(rows, RDCH_ST_MAX_ROWS + 1);
    for (i = 0; i < count; i++) {
        state |= rows[i].state;
        if (rows[i].kind == RDCH_ST_KIND_PAD) pad |= rows[i].state;
    }
    if (Ext->Deleted) {
        status = STATUS_DELETE_PENDING;
    } else if (state & RDCH_ST_S_CALIBRATING) {
        status = STATUS_DEVICE_BUSY;
#ifdef CTL_CAL
    } else if (!NtCalReload(TRUE)) {
        status = STATUS_DEVICE_BUSY;
#endif
    } else if (!RdcSetReload(&reload)) {
        status = STATUS_UNSUCCESSFUL;
    } else {
        NtReload(&reload);
        /* The pad's wait for its touch or button, the swap for the mouse's. The image
           says it of its stick. The rest is in force. */
        if (((reload.took & RDCH_RL_G_PAD) && (pad & RDCH_ST_S_TOUCHING)) ||
            ((reload.took & (RDCH_RL_G_PAD | RDCH_RL_G_MOUSE)) && NtMouseHeld()))
            reload.flags |= RDCH_RL_F_LATER;
        Irp->IoStatus.Information = rdch_reload_answer(&reload, Irp->AssociatedIrp.SystemBuffer, Capacity);
    }
#ifdef CTL_CAL
    if (status != STATUS_DEVICE_BUSY) (void)NtCalReload(FALSE);
#endif
    KeSetEvent(&StatusGate, 0, FALSE);
    return status;
}

static NTSTATUS ControlIoctl(PDEVICE_OBJECT Device, PIRP Irp, PIO_STACK_LOCATION Stack, CTL_EXTENSION *Ext)
{
    PULONG data = Irp->AssociatedIrp.SystemBuffer;

    switch (Stack->Parameters.DeviceIoControl.IoControlCode) {
    case RDCHCTL_GET_VERSION:
        if (Stack->Parameters.DeviceIoControl.OutputBufferLength < 2 * sizeof(ULONG))
            return STATUS_BUFFER_TOO_SMALL;
        data[0] = (Version[0] << 8) | Version[1];
        data[1] = RDCHCAP_VALID | CTL_CAP | RDCHCAP_SET_LEVEL | RDCHCAP_STATUS | RDCHCAP_LIVE |
                  RDCHCAP_RELOAD |
#ifdef RDC_NT_SERIAL
                  0;
#else
                  RDCHCAP_WHEEL_WAIT | RDCHCAP_MOUSE_WAIT | RDCHCAP_MOUSE_CAPTURE | RDCHCAP_WHEEL_ZOOM;
#endif
#ifdef CTL_CAL
        data[1] |= RDCHCAP_CALIB;
#endif
        Irp->IoStatus.Information = 2 * sizeof(ULONG);
        if (Stack->Parameters.DeviceIoControl.OutputBufferLength >= 3 * sizeof(ULONG)) {
            data[2] = Ext->Driver;
            Irp->IoStatus.Information = 3 * sizeof(ULONG);
        }
#if RDC_SET_IMAGE == RDC_SET_IMAGE_PS2 && !defined(USB_WDM)
        if (Stack->Parameters.DeviceIoControl.OutputBufferLength >= 4 * sizeof(ULONG)) {
            data[3] = NtPs2PortState();
            Irp->IoStatus.Information = 4 * sizeof(ULONG);
        }
#endif
        return STATUS_SUCCESS;
    case RDCHCTL_STATUS:
        return ControlStatus(Irp, Stack->Parameters.DeviceIoControl.OutputBufferLength, Ext);
    case RDCHCTL_LIVE:
        return ControlLive(Irp, Stack->Parameters.DeviceIoControl.OutputBufferLength, Ext);
    case RDCHCTL_RELOAD:
        if (!IsWriteOpen(Stack->FileObject)) return STATUS_ACCESS_DENIED;
        return ControlReload(Irp, Stack->Parameters.DeviceIoControl.InputBufferLength,
                             Stack->Parameters.DeviceIoControl.OutputBufferLength, Ext);
#ifdef CTL_CAL
    case RDCHCTL_CAL_BEGIN:
    case RDCHCTL_CAL_READ:
    case RDCHCTL_CAL_END:
    case RDCHCTL_CAL_SAVE:
    case RDCHCTL_CAL_IDENTITY:
    case RDCHCTL_CAL_STREAM:
    case RDCHCTL_CAL_APPLY:
        if (!IsWriteOpen(Stack->FileObject)) return STATUS_ACCESS_DENIED;
        return NtCalIoctl(Irp, Stack);
#endif
#ifdef RDC_NT_SERIAL
    case RDCHCTL_TOUCH_811:
    case RDCHCTL_SET_LEVEL:
        if (!IsWriteOpen(Stack->FileObject)) return STATUS_ACCESS_DENIED;
        /* Fall through to the serial image's buffered requests. */
    case RDCHCTL_TOUCH_810:
    case RDCHCTL_TOUCH_812:
    case RDCHCTL_GET_DIAGNOSTICS:
    case RDCHCTL_GET_LOG:
    case RDCHCTL_LIST_DEVICES:
        return RdcSerialIoctl(Stack->Parameters.DeviceIoControl.IoControlCode, (UCHAR *)data,
                             Stack->Parameters.DeviceIoControl.InputBufferLength,
                             Stack->Parameters.DeviceIoControl.OutputBufferLength,
                             &Irp->IoStatus.Information);
#else
    case RDCHCTL_SET_LEVEL:
        if (!IsWriteOpen(Stack->FileObject))
            return STATUS_ACCESS_DENIED;
        if (Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG))
            return STATUS_BUFFER_TOO_SMALL;
        if (*data > RDC_SET_DebugLevel_MAX) return STATUS_INVALID_PARAMETER;
        RdcSetLevel(*data);
        return STATUS_SUCCESS;
    case RDCHCTL_WHEEL_WAIT:
    case RDCHCTL_MOUSE_WAIT:
    case RDCHCTL_MOUSE_CAPTURE:
        return NtChannelIoctl(Device, Irp, FALSE);
    case RDCHCTL_MOUSE_GRAB:
        /* Legacy MAXIMUM_ALLOWED can grant the handle more than Create did. */
        if (!IsWriteOpen(Stack->FileObject))
            return STATUS_ACCESS_DENIED;
        return NtChannelIoctl(Device, Irp, TRUE);
    case RDCHCTL_GET_DIAGNOSTICS:
    case RDCHCTL_GET_LOG:
    case RDCHCTL_LIST_DEVICES:
#endif
    case RDCHCTL_GET_SNAPSHOT:
        return STATUS_NOT_IMPLEMENTED;
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}

#ifdef USB_WDM
typedef struct _CTL_INSTANCE {
    LIST_ENTRY Link;
    PDEVICE_OBJECT Device;
} CTL_INSTANCE;

static LIST_ENTRY Instances;
static ULONG InstanceCount;
static PDEVICE_OBJECT ControlDevice;
static PDRIVER_ADD_DEVICE HostAddDevice;
static PDRIVER_UNLOAD HostUnload;
static KMUTEX ControlLock;
static KEVENT RetryWake;
static HANDLE RetryThread;
static BOOLEAN Unloading, TrackingFailed;
static NTSTATUS CreateStatus;

static void LockControl(void)
{
    KeWaitForSingleObject(&ControlLock, Executive, KernelMode, FALSE, NULL);
}

static void UnlockControl(void)
{
    KeReleaseMutex(&ControlLock, FALSE);
}

static void DeleteControl(void)
{
    UNICODE_STRING link;
    CTL_EXTENSION *ext;

    if (ControlDevice == NULL) return;
    ext = ControlDevice->DeviceExtension;
    KeWaitForSingleObject(&StatusGate, Executive, KernelMode, FALSE, NULL);
    ext->Deleted = TRUE;
    KeSetEvent(&StatusGate, 0, FALSE);
    NtChannelStop(ControlDevice);
    IoUnregisterShutdownNotification(ControlDevice);
    RtlInitUnicodeString(&link, CTL_LINK);
    IoDeleteSymbolicLink(&link);
    IoDeleteDevice(ControlDevice);
    ControlDevice = NULL;
}

static VOID NTAPI ControlRetryThread(PVOID Context);

static void TryControl(PDRIVER_OBJECT Driver)
{
    NTSTATUS previous = CreateStatus;

    if (ControlDevice != NULL || IsListEmpty(&Instances) || TrackingFailed || Unloading) return;
    if (RetryThread == NULL) {
        OBJECT_ATTRIBUTES attributes;
        HANDLE thread;
        NTSTATUS status;

        InitializeObjectAttributes(&attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
        status = PsCreateSystemThread(&thread, SYNCHRONIZE, &attributes, NULL, NULL,
                                      ControlRetryThread, Driver);
        if (NT_SUCCESS(status))
            RetryThread = thread;
        else
            ReportFailure(status);
    }
    CreateStatus = CreateControl(Driver, &ControlDevice);
    if (!NT_SUCCESS(CreateStatus) && CreateStatus != previous) {
        ReportFailure(CreateStatus);
        if (CreateStatus == STATUS_OBJECT_NAME_COLLISION)
            KeSetEvent(&RetryWake, IO_NO_INCREMENT, FALSE);
    }
}

static VOID NTAPI ControlRetryThread(PVOID Context)
{
    PDRIVER_OBJECT driver = Context;
    LARGE_INTEGER delay;
    NTSTATUS wake = STATUS_SUCCESS;

    delay.QuadPart = -10000000;
    for (;;) {
        BOOLEAN armed;

        LockControl();
        if (Unloading) {
            UnlockControl();
            break;
        }
        if (wake == STATUS_TIMEOUT && CreateStatus == STATUS_OBJECT_NAME_COLLISION)
            TryControl(driver);
        armed = (BOOLEAN)(CreateStatus == STATUS_OBJECT_NAME_COLLISION &&
                         !TrackingFailed && !IsListEmpty(&Instances));
        UnlockControl();
        wake = KeWaitForSingleObject(&RetryWake, Executive, KernelMode, FALSE, armed ? &delay : NULL);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS NTAPI ControlAddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT before, after;
    NTSTATUS status;
    CTL_INSTANCE *instance;

    before = IoGetAttachedDeviceReference(Pdo);
    status = HostAddDevice(Driver, Pdo);
    if (NT_SUCCESS(status)) {
        after = IoGetAttachedDeviceReference(Pdo);
        LockControl();
        if (after != before && after->DriverObject == Driver && !TrackingFailed) {
            instance = ExAllocatePoolWithTag(NonPagedPool, sizeof(*instance), CTL_TAG);
            if (instance != NULL) {
                instance->Device = after;
                InsertTailList(&Instances, &instance->Link);
                InstanceCount++;
            } else {
                /* Without the instance record, the last remove is unknowable. */
                TrackingFailed = TRUE;
                DeleteControl();
                ReportFailure(STATUS_INSUFFICIENT_RESOURCES);
            }
        }
        if (CreateStatus == STATUS_SUCCESS || CreateStatus == STATUS_OBJECT_NAME_COLLISION)
            TryControl(Driver);
        UnlockControl();
        ObDereferenceObject(after);
    }
    ObDereferenceObject(before);
    return status;
}

static NTSTATUS RemoveInstance(PDEVICE_OBJECT Device, PIRP Irp)
{
    PLIST_ENTRY link;
    CTL_INSTANCE *removed = NULL;
    NTSTATUS status;

    LockControl();
    for (link = Instances.Flink; link != &Instances; link = link->Flink) {
        CTL_INSTANCE *instance = CONTAINING_RECORD(link, CTL_INSTANCE, Link);

        if (instance->Device == Device) {
            removed = instance;
            RemoveEntryList(link);
            if (IsListEmpty(&Instances))
                KeSetEvent(&RetryWake, IO_NO_INCREMENT, FALSE);
            break;
        }
    }
    UnlockControl();
    status = HostDispatch[IRP_MJ_PNP](Device, Irp);
    if (removed != NULL) {
        ExFreePool(removed);
        LockControl();
        if (--InstanceCount == 0) {
            DeleteControl();
            CreateStatus = STATUS_SUCCESS;
        }
        UnlockControl();
    }
    return status;
}

static VOID NTAPI ControlUnload(PDRIVER_OBJECT Driver)
{
    LockControl();
    Unloading = TRUE;
    KeSetEvent(&RetryWake, IO_NO_INCREMENT, FALSE);
    UnlockControl();
    if (RetryThread != NULL) {
        ZwWaitForSingleObject(RetryThread, FALSE, NULL);
        ZwClose(RetryThread);
    }
    NtStatusStop();
    HostUnload(Driver);
}
#endif

static NTSTATUS NTAPI ControlDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    CTL_EXTENSION *ext = Device->DeviceExtension;
    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    UCHAR major = stack->MajorFunction;
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;

    if (ext == NULL || ext->Tag != CTL_TAG) {
#ifdef USB_WDM
        if (major == IRP_MJ_PNP && stack->MinorFunction == IRP_MN_REMOVE_DEVICE)
            return RemoveInstance(Device, Irp);
#endif
#ifndef USB_WDM
        /* The serial image sets no routine for every request, and an older
           driver object has no entry for the later ones. */
        if (HostDispatch[major] != NULL)
#endif
            return HostDispatch[major](Device, Irp);
#ifndef USB_WDM
        Irp->IoStatus.Status = status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;
#endif
    }
#ifdef USB_WDM
    if (major == IRP_MJ_POWER) PoStartNextPowerIrp(Irp);
#endif
    Irp->IoStatus.Information = 0;
    if (major == IRP_MJ_CLOSE || major == IRP_MJ_CLEANUP) {
        NtChannelCleanup(Device, stack->FileObject);
#ifdef CTL_CAL
        if (major == IRP_MJ_CLEANUP) NtCalCleanup(stack->FileObject);
#endif
        status = STATUS_SUCCESS;
    } else if (ext->Deleted) {
        status = STATUS_DELETE_PENDING;
    } else {
        switch (major) {
        case IRP_MJ_CREATE:
            status = ControlCreate(Irp, stack);
            break;
        case IRP_MJ_DEVICE_CONTROL:
            status = ControlIoctl(Device, Irp, stack, ext);
            if (status == STATUS_PENDING) return status;
            break;
        case IRP_MJ_PNP:
        case IRP_MJ_POWER:
            status = Irp->IoStatus.Status;
            break;
        case IRP_MJ_SHUTDOWN:
            NtChannelStop(Device);
            status = STATUS_SUCCESS;
            break;
        }
    }
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

/* The I/O manager's driver object ends with its MajorFunction table, and older
   ones are shorter than this kit's: 22 entries on NT 3.1 and 3.5, 24 on 3.51,
   28 from 4.0. Writing the rest damages the pool block that follows it. */
static ULONG MajorCount(PDRIVER_OBJECT Driver)
{
    ULONG size = (USHORT)Driver->Size;
    ULONG count;

    if (size <= FIELD_OFFSET(DRIVER_OBJECT, MajorFunction)) return 0;
    count = (size - FIELD_OFFSET(DRIVER_OBJECT, MajorFunction)) / sizeof(PDRIVER_DISPATCH);
    return count > IRP_MJ_MAXIMUM_FUNCTION + 1 ? IRP_MJ_MAXIMUM_FUNCTION + 1 : count;
}

void RdcCtlInstall(PDRIVER_OBJECT Driver)
{
    NTSTATUS status;
    ULONG count;
    ULONG i;
#ifndef USB_WDM
    PDEVICE_OBJECT control;
#endif

#ifdef USB_WDM
    NtChannelInit();
#endif
    status = BuildSecurity();
    if (!NT_SUCCESS(status)) {
        ReportFailure(status);
        return;
    }
    NtStatusStart(Driver);
    KeInitializeEvent(&StatusGate, SynchronizationEvent, TRUE);
    count = MajorCount(Driver);
    for (i = 0; i < count; i++) {
        HostDispatch[i] = Driver->MajorFunction[i];
        Driver->MajorFunction[i] = ControlDispatch;
    }
#ifdef USB_WDM
    InitializeListHead(&Instances);
    KeInitializeMutex(&ControlLock, 0);
    KeInitializeEvent(&RetryWake, SynchronizationEvent, FALSE);
    HostAddDevice = Driver->DriverExtension->AddDevice;
    Driver->DriverExtension->AddDevice = ControlAddDevice;
    HostUnload = Driver->DriverUnload;
    Driver->DriverUnload = ControlUnload;
#else
    status = CreateControl(Driver, &control);
    if (!NT_SUCCESS(status)) ReportFailure(status);
#ifdef RDC_NT_SERIAL
    else SerialControl = control;
#endif
#endif
}

#ifdef RDC_NT_SERIAL
void RdcCtlRemove(void)
{
    UNICODE_STRING link;

    if (SerialControl == NULL) return;
    NtChannelStop(SerialControl);
    IoUnregisterShutdownNotification(SerialControl);
    RtlInitUnicodeString(&link, CTL_LINK);
    IoDeleteSymbolicLink(&link);
    IoDeleteDevice(SerialControl);
    SerialControl = NULL;
}
#endif
