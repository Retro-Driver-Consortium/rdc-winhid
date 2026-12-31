/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcutpmd.c - rdcutpad.sys, the HID minidriver: the read queue, the HID requests, PnP,
 * power and the registration with hidclass.sys. The shape is the game pad driver's
 * (../pad/rdcupdmd.c), itself written from the DDK documentation and the published
 * hidport.h.
 */
#include "rdcutpdv.h"

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath);

/* ---- the removal on 98 and Me ---- */

#define UT_CLOSE_POLLS  250     /* of 20 ms each: five seconds */
#define UT_OPENS        16

static KSPIN_LOCK DevicesLock;
static LONG Pads;                       /* added and not yet removed; under DevicesLock */
static PFILE_OBJECT Opens[UT_OPENS];    /* of the class driver's children, now; under DevicesLock */
static PDRIVER_DISPATCH ClassCreate, ClassClose;   /* set in DriverEntry alone */

static VOID CountPad(LONG step)
{
    KIRQL irql;

    KeAcquireSpinLock(&DevicesLock, &irql);
    Pads += step;
    KeReleaseSpinLock(&DevicesLock, irql);
}

/* The entry of was gets the file is: an open is noted over an empty entry, and a close empties
   its own. More opens than entries are not waited for. */
static VOID Note(PFILE_OBJECT was, PFILE_OBJECT is)
{
    KIRQL irql;
    ULONG i;

    KeAcquireSpinLock(&DevicesLock, &irql);
    for (i = 0; i < UT_OPENS; i++)
        if (Opens[i] == was) {
            Opens[i] = is;
            break;
        }
    KeReleaseSpinLock(&DevicesLock, irql);
}

/* The class driver gives its children this driver's object, so their opens and closes come
   through here. They are noted by file, and no device list is walked. */
static NTSTATUS UtCreate(PDEVICE_OBJECT device, PIRP irp)
{
    /* both before: the call may end the request */
    PFILE_OBJECT file = IoGetCurrentIrpStackLocation(irp)->FileObject;
    BOOLEAN own = UtWheelDevice(device);
    NTSTATUS status;

    /* Noted before the class has it: a removal meanwhile sees it. */
    if (!own && file)
        Note(NULL, file);
    status = ClassCreate(device, irp);
    if (!own && file && !NT_SUCCESS(status))
        Note(file, NULL);
    return status;
}

static NTSTATUS UtClose(PDEVICE_OBJECT device, PIRP irp)
{
    PFILE_OBJECT file = IoGetCurrentIrpStackLocation(irp)->FileObject;
    BOOLEAN own = UtWheelDevice(device);
    NTSTATUS status = ClassClose(device, irp);

    if (!own && file)
        Note(file, NULL);
    return status;
}

/* With a second pad there, its open child cannot be told from this one's. A pad removed
   then leaves its open noted, and the last pad's removal may wait for it: once, as the wait
   that ends without the close forgets it. forget: what is open now is waited for no more, by
   this pad or another, and its close finds no entry. */
static BOOLEAN ChildOpen(BOOLEAN forget)
{
    KIRQL irql;
    BOOLEAN open = FALSE;
    ULONG i;

    KeAcquireSpinLock(&DevicesLock, &irql);
    for (i = 0; i < UT_OPENS; i++) {
        /* One look at Pads for both: a pad added meanwhile keeps what it opened. */
        if (Pads != 1)
            break;
        if (forget)
            Opens[i] = NULL;
        else if (Opens[i])
            open = TRUE;
    }
    KeReleaseSpinLock(&DevicesLock, irql);
    return open;
}

/* Windows Me keeps the class driver's child, one more with each unplug, when the removal is
   over before whoever reads the child has closed it. So the removal waits until the child is
   closed, 250 waits of 20 ms in all (about five seconds) for a pad's two removal requests. The pad is stopped by then, so a reader that
   waits for a read to end has its answer. */
static VOID WaitClosed(UT_DEV *dev)
{
    LARGE_INTEGER time;
    KEVENT never;

    KeInitializeEvent(&never, NotificationEvent, FALSE);
    for (; dev->Polls < UT_CLOSE_POLLS; dev->Polls++) {
        if (!ChildOpen(FALSE))
            return;
        time.QuadPart = -200000;
        KeWaitForSingleObject(&never, Executive, KernelMode, FALSE, &time);
    }
    if (dev->Polls == UT_CLOSE_POLLS) {
        dev->Polls++;
        (void)ChildOpen(TRUE);
    }
}

/* ---- the read queue ---- */

/* Lock held: writes the next report into the read IRP. */
static VOID FillRead(UT_DEV *dev, PIRP irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    ULONG n = upad_take(dev->Pad, (PUCHAR)irp->UserBuffer,
                        s->Parameters.DeviceIoControl.OutputBufferLength);

    if (n && *(PUCHAR)irp->UserBuffer == UPAD_ID_MOUSE)
        UtWheelTake(dev, (PUCHAR)irp->UserBuffer);
    irp->IoStatus.Information = n;
    irp->IoStatus.Status = n ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
}

/* The end of a queued read, whichever way it took. */
static VOID EndRead(UT_DEV *dev, PIRP irp)
{
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    UtDrop(dev);
}

/* Lock held. NULL when no read waits. A read whose cancel routine is on its way is left to
   that routine, whose RemoveEntryList is made harmless. */
static PIRP TakeReadLocked(UT_DEV *dev)
{
    PLIST_ENTRY e;
    PIRP irp;

    /* RemoveHeadList is a statement macro in the 2000 DDK. */
    while (!IsListEmpty(&dev->Reads)) {
        e = RemoveHeadList(&dev->Reads);
        irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
        if (IoSetCancelRoutine(irp, NULL) != NULL)
            return irp;
        InitializeListHead(e);
    }
    return NULL;
}

/* Hands what the pad core has to the waiting reads, in its order: a second caller leaves its
   share to the first, a read that comes back from inside the completion included. The caller
   holds the device. */
VOID UtDeliver(UT_DEV *dev)
{
    PIRP irp;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (!dev->Delivering) {
        dev->Delivering = TRUE;
        while (upad_pending(dev->Pad) && (irp = TakeReadLocked(dev)) != NULL) {
            FillRead(dev, irp);
            KeReleaseSpinLock(&dev->Lock, irql);
            EndRead(dev, irp);
            KeAcquireSpinLock(&dev->Lock, &irql);
        }
        dev->Delivering = FALSE;
        UtArmTimerLocked(dev);          /* what was read may have left a gap or a step behind it */
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    UtWheelDeliver();
}

/* The reads that wait now, each once: the class driver of 98 SE and Me sends one that ended
   with STATUS_DEVICE_NOT_CONNECTED again from inside its completion. That one is queued when
   the pad is gone, and refused during a stop (ReadReport). */
VOID UtFailReads(UT_DEV *dev, NTSTATUS status)
{
    LIST_ENTRY reads;
    PLIST_ENTRY e;
    PIRP irp;
    KIRQL irql;

    InitializeListHead(&reads);
    KeAcquireSpinLock(&dev->Lock, &irql);
    while ((irp = TakeReadLocked(dev)) != NULL)
        InsertTailList(&reads, &irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&dev->Lock, irql);
    while (!IsListEmpty(&reads)) {
        e = RemoveHeadList(&reads);
        irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
        irp->IoStatus.Status = status;
        irp->IoStatus.Information = 0;
        EndRead(dev, irp);
    }
}

static VOID CancelRead(PDEVICE_OBJECT fdo, PIRP irp)
{
    UT_DEV *dev = UT_DEV_OF(fdo);
    KIRQL irql;

    IoReleaseCancelSpinLock(irp->CancelIrql);
    KeAcquireSpinLock(&dev->Lock, &irql);
    RemoveEntryList(&irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&dev->Lock, irql);
    irp->IoStatus.Status = STATUS_CANCELLED;
    irp->IoStatus.Information = 0;
    EndRead(dev, irp);
}

/* Every read is queued, and one that finds data waiting is answered from the queue. */
static NTSTATUS ReadReport(UT_DEV *dev, PIRP irp)
{
    NTSTATUS status = STATUS_PENDING;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (!dev->Started || (dev->Stopping && !dev->Releasing)) {
        /* Not STATUS_DEVICE_NOT_CONNECTED: the class driver of 98 SE and Me sends the read
           again at once on that, from inside this call. */
        status = STATUS_DEVICE_NOT_READY;
    } else if (dev->Inactive) {
        status = STATUS_DEVICE_NOT_READY;
    } else {
        IoSetCancelRoutine(irp, CancelRead);
        if (irp->Cancel && IoSetCancelRoutine(irp, NULL) != NULL) {
            status = STATUS_CANCELLED;
        } else {
            IoMarkIrpPending(irp);
            InsertTailList(&dev->Reads, &irp->Tail.Overlay.ListEntry);
            UtHoldLocked(dev);          /* the read's */
            UtHoldLocked(dev);          /* this routine's */
        }
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (status != STATUS_PENDING) {
        irp->IoStatus.Status = status;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return status;
    }
    UtDeliver(dev);
    UtDrop(dev);
    return STATUS_PENDING;
}

/* ---- HID IOCTLs ---- */

static NTSTATUS GetString(PIRP irp, PIO_STACK_LOCATION s)
{
    ULONG id = (ULONG)((ULONG_PTR)s->Parameters.DeviceIoControl.Type3InputBuffer & 0xFFFF);
    ULONG cap = s->Parameters.DeviceIoControl.OutputBufferLength / sizeof(WCHAR);
    PWCHAR out = (PWCHAR)irp->UserBuffer;
    const char *text;
    ULONG i, n = 0;

    if (id == HID_STRING_ID_IPRODUCT)
        text = "USB Touch Pad";
    else if (id == HID_STRING_ID_IMANUFACTURER)
        text = "Retro Driver Consortium";
    else
        return STATUS_INVALID_PARAMETER;
    while (text[n])
        n++;
    if (cap < n + 1)
        return STATUS_INVALID_BUFFER_SIZE;
    for (i = 0; i < n; i++)
        out[i] = (WCHAR)(UCHAR)text[i];
    out[n] = 0;
    irp->IoStatus.Information = (n + 1) * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

static NTSTATUS UtIoctl(PDEVICE_OBJECT fdo, PIRP irp)
{
    UT_DEV *dev;
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    ULONG outLen = s->Parameters.DeviceIoControl.OutputBufferLength;
    NTSTATUS status;

    if (UtWheelDevice(fdo))
        return UtWheelRefuse(irp);
    dev = UT_DEV_OF(fdo);
    irp->IoStatus.Information = 0;
    switch (s->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_HID_READ_REPORT:
        return ReadReport(dev, irp);

    case IOCTL_HID_GET_DEVICE_DESCRIPTOR: {
        PHID_DESCRIPTOR d = (PHID_DESCRIPTOR)irp->UserBuffer;
        if (outLen < sizeof(HID_DESCRIPTOR)) {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        RtlZeroMemory(d, sizeof(*d));
        d->bLength = sizeof(HID_DESCRIPTOR);
        d->bDescriptorType = HID_HID_DESCRIPTOR_TYPE;
        d->bcdHID = 0x0111;
        d->bCountry = 0;
        d->bNumDescriptors = 1;
        d->DescriptorList[0].bReportType = HID_REPORT_DESCRIPTOR_TYPE;
        d->DescriptorList[0].wReportLength = dev->ReportDescLen;
        irp->IoStatus.Information = sizeof(HID_DESCRIPTOR);
        status = STATUS_SUCCESS;
        break;
    }

    case IOCTL_HID_GET_REPORT_DESCRIPTOR:
        if (outLen < dev->ReportDescLen) {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        RtlCopyMemory(irp->UserBuffer, dev->ReportDesc, dev->ReportDescLen);
        irp->IoStatus.Information = dev->ReportDescLen;
        status = STATUS_SUCCESS;
        break;

    case IOCTL_HID_GET_DEVICE_ATTRIBUTES: {
        PHID_DEVICE_ATTRIBUTES a = (PHID_DEVICE_ATTRIBUTES)irp->UserBuffer;
        if (outLen < sizeof(HID_DEVICE_ATTRIBUTES)) {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        RtlZeroMemory(a, sizeof(*a));
        a->Size = sizeof(HID_DEVICE_ATTRIBUTES);
        a->VendorID = dev->DevDesc.idVendor;
        a->ProductID = dev->DevDesc.idProduct;
        a->VersionNumber = dev->DevDesc.bcdDevice;
        irp->IoStatus.Information = sizeof(HID_DEVICE_ATTRIBUTES);
        status = STATUS_SUCCESS;
        break;
    }

    case IOCTL_HID_GET_STRING:
        status = GetString(irp, s);
        break;

    case IOCTL_HID_ACTIVATE_DEVICE:
        UtUsbActivate(dev, TRUE);
        status = STATUS_SUCCESS;
        break;

    case IOCTL_HID_DEACTIVATE_DEVICE:
        UtUsbActivate(dev, FALSE);
        status = STATUS_SUCCESS;
        break;

    default:
        /* Write reports (the pinch keyboard's lights), feature reports, idle
         * notification and anything else. */
        status = STATUS_NOT_SUPPORTED;
        break;
    }
    irp->IoStatus.Status = status;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

/* ---- PnP ---- */

static NTSTATUS StartDone(PDEVICE_OBJECT unused, PIRP irp, PVOID context)
{
    UNREFERENCED_PARAMETER(unused);
    UNREFERENCED_PARAMETER(irp);
    KeSetEvent((PKEVENT)context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS ForwardSync(UT_DEV *dev, PIRP irp)
{
    KEVENT done;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(irp);
    IoSetCompletionRoutine(irp, StartDone, &done, TRUE, TRUE, TRUE);
    if (IoCallDriver(dev->Lower, irp) == STATUS_PENDING)
        KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
    return irp->IoStatus.Status;
}

/* The wheel channel lets go of its helper first, when this is the last pad. */
static VOID StopPad(UT_DEV *dev, BOOLEAN present)
{
    if (dev->Started)
        UtWheelPad(dev, FALSE);
    UtUsbStop(dev, present);
}

static NTSTATUS UtPnp(PDEVICE_OBJECT fdo, PIRP irp)
{
    UT_DEV *dev;
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS status;

    if (UtWheelDevice(fdo))
        return UtWheelRefuse(irp);
    dev = UT_DEV_OF(fdo);
    switch (s->MinorFunction) {
    case IRP_MN_START_DEVICE:
        status = ForwardSync(dev, irp);
        /* A start without a stop before it leaves the pad as it is: it runs. */
        if (NT_SUCCESS(status) && !dev->Started) {
            status = UtUsbStart(dev);
            if (NT_SUCCESS(status))
                UtWheelPad(dev, TRUE);
        }
        irp->IoStatus.Status = status;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return status;

    case IRP_MN_STOP_DEVICE:
        StopPad(dev, TRUE);
        irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_SURPRISE_REMOVAL:
        StopPad(dev, FALSE);
        WaitClosed(dev);
        irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_REMOVE_DEVICE:
        /* hidclass detaches and deletes its FDO; the minidriver frees only
         * its own resources. */
        StopPad(dev, FALSE);
        WaitClosed(dev);
        UtLiveRemoved(dev);
        UtUsbFree(dev);
        CountPad(-1);
        irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_QUERY_CAPABILITIES:
        /* On the way up: the device may be unplugged at any time, and
         * with SurpriseRemovalOK set 2000 does not show its "Unsafe
         * Removal of Device" dialog for it (98 SE and ME read no such
         * field). */
        status = ForwardSync(dev, irp);
        if (NT_SUCCESS(status) && s->Parameters.DeviceCapabilities.Capabilities)
            s->Parameters.DeviceCapabilities.Capabilities->SurpriseRemovalOK = TRUE;
        irp->IoStatus.Status = status;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return status;

    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    default:
        break;
    }
    IoSkipCurrentIrpStackLocation(irp);
    return IoCallDriver(dev->Lower, irp);
}

/* ---- the start under rdc-winwdm's host on NT ---- */

/* The host's thread brings a start with a good part of its kernel stack used, and on NT 3.51
   the rest has been seen to run out in the class driver's part, when transfers complete in a
   DPC on the same stack. So the whole start, the class driver's part and this driver's, runs on
   a thread of its own, and the host's thread waits. The image has no unload routine then. */
typedef struct {
    KEVENT Done;
    PDEVICE_OBJECT Device;
    PIRP Irp;
    NTSTATUS Status;
} UT_START;

static PDRIVER_DISPATCH ClassPnp;       /* the class driver's entry; set in DriverEntry alone */

static VOID StartThread(PVOID context)
{
    UT_START *start = context;

    start->Status = ClassPnp(start->Device, start->Irp);
    KeSetEvent(&start->Done, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS UtHostPnp(PDEVICE_OBJECT device, PIRP irp)
{
    UT_START start;
    HANDLE thread;
    NTSTATUS status;

    if (IoGetCurrentIrpStackLocation(irp)->MinorFunction != IRP_MN_START_DEVICE)
        return ClassPnp(device, irp);
    start.Device = device;
    start.Irp = irp;
    KeInitializeEvent(&start.Done, NotificationEvent, FALSE);
    status = PsCreateSystemThread(&thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, StartThread, &start);
    if (!NT_SUCCESS(status)) {
        /* not on this stack instead: that is what it does not take */
        irp->IoStatus.Status = status;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return status;
    }
    ZwClose(thread);
    KeWaitForSingleObject(&start.Done, Executive, KernelMode, FALSE, NULL);
    return start.Status;
}

/* ---- power (D0 and D3 only; the mode is put back on D0) ---- */

static NTSTATUS D0Done(PDEVICE_OBJECT unused, PIRP irp, PVOID context)
{
    UT_DEV *dev = context;
    UNREFERENCED_PARAMETER(unused);
    if (irp->PendingReturned)
        IoMarkIrpPending(irp);
    if (NT_SUCCESS(irp->IoStatus.Status))
        UtUsbResume(dev);
    PoStartNextPowerIrp(irp);
    UtDrop(dev);
    return STATUS_SUCCESS;
}

/* A power IRP this driver has no part in. */
static NTSTATUS PassPower(UT_DEV *dev, PIRP irp)
{
    PoStartNextPowerIrp(irp);
    IoSkipCurrentIrpStackLocation(irp);
    return PoCallDriver(dev->Lower, irp);
}

static NTSTATUS UtPower(PDEVICE_OBJECT fdo, PIRP irp)
{
    UT_DEV *dev;
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);

    if (UtWheelDevice(fdo))
        return UtWheelRefuse(irp);
    dev = UT_DEV_OF(fdo);
    if (s->MinorFunction == IRP_MN_SET_POWER && s->Parameters.Power.Type == DevicePowerState) {
        if (s->Parameters.Power.State.DeviceState != PowerDeviceD0) {
            BOOLEAN taken = UtUsbPowerDown(dev, irp);

            UtWheelDeliver();
            if (taken)
                return STATUS_PENDING;
        } else if (UtHold(dev)) {
            IoCopyCurrentIrpStackLocationToNext(irp);
            IoSetCompletionRoutine(irp, D0Done, dev, TRUE, TRUE, TRUE);
            return PoCallDriver(dev->Lower, irp);
        }
    }
    return PassPower(dev, irp);
}

/* ---- registration ---- */

static NTSTATUS UtAddDevice(PDRIVER_OBJECT driver, PDEVICE_OBJECT fdo)
{
    PHID_DEVICE_EXTENSION hid = (PHID_DEVICE_EXTENSION)fdo->DeviceExtension;
    UT_DEV *dev = (UT_DEV *)hid->MiniDeviceExtension;

    UNREFERENCED_PARAMETER(driver);
    RtlZeroMemory(dev, sizeof(*dev));
    dev->Fdo = fdo;
    dev->Lower = hid->NextDeviceObject;
    dev->Pdo = hid->PhysicalDeviceObject;
    KeInitializeSpinLock(&dev->Lock);
    KeInitializeEvent(&dev->HeldIdle, NotificationEvent, TRUE);
    InitializeListHead(&dev->Reads);
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    CountPad(1);
    UtLiveAdded(dev);
    return STATUS_SUCCESS;
}

static VOID UtUnload(PDRIVER_OBJECT driver)
{
    UNREFERENCED_PARAMETER(driver);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath)
{
    HID_MINIDRIVER_REGISTRATION reg;
    NTSTATUS status;

    UtSettingsInit(registryPath);
    KeInitializeSpinLock(&DevicesLock);
    driver->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = UtIoctl;
    driver->MajorFunction[IRP_MJ_PNP] = UtPnp;
    driver->MajorFunction[IRP_MJ_POWER] = UtPower;
    driver->DriverExtension->AddDevice = UtAddDevice;
    driver->DriverUnload = UtUnload;

    RtlZeroMemory(&reg, sizeof(reg));
    reg.Revision = HID_REVISION;
    reg.DriverObject = driver;
    reg.RegistryPath = registryPath;
    reg.DeviceExtensionSize = sizeof(UT_DEV);
    reg.DevicesArePolled = FALSE;   /* interrupt IN, not polled */
    UtWheelInit(driver);
    status = HidRegisterMinidriver(&reg);
    /* hidclass.sys has put its own unload routine over this one, and it stays: Windows 98 SE
       deletes a driver object without devices, routine or not, and the class would keep a
       pointer into it and refuse the next object at the same address. rdc-winwdm's host frees
       no driver without a routine, so there it may go (below, and in rdcutpch.c). */
    /* 98 and Me, and 95 with them, where no wait follows without an open child: the class's entries for create and close, for the removal's wait. */
    if (NT_SUCCESS(status) && !UtOnNt()) {
        ClassCreate = driver->MajorFunction[IRP_MJ_CREATE];
        ClassClose = driver->MajorFunction[IRP_MJ_CLOSE];
        driver->MajorFunction[IRP_MJ_CREATE] = UtCreate;
        driver->MajorFunction[IRP_MJ_CLOSE] = UtClose;
    }
    if (NT_SUCCESS(status) && UtHostedNt()) {
        driver->DriverUnload = NULL;
        ClassPnp = driver->MajorFunction[IRP_MJ_PNP];
        driver->MajorFunction[IRP_MJ_PNP] = UtHostPnp;
    }
    if (NT_SUCCESS(status))
        UtLiveInit(driver);
    return status;
}
