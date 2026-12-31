/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcutpch.c - rdcutpad.sys, the control device of the wheel queue (../../core/wheel, design
 * record 0034, section 7). Under rdc-winwdm's host the HID class stand-in passes no wheel on
 * below NT 4.0; there RDCHMON.EXE takes it from \\.\RdcTPad and scrolls. The setting
 * HostedWheel, which only the packages for those systems write, asks for the device: on
 * Windows 98 and later there is none, and the wheel stays in the pad's reports.
 *
 * The device is made with the first pad's start. It and the image stay after that.
 */
#include "rdcutpdv.h"
#include "rdchctl.h"
#include "rdchset.h"
#include "rdchwheel.h"

static PDRIVER_OBJECT Driver;
static PDEVICE_OBJECT Device;       /* NULL: none (yet) */
static PDEVICE_OBJECT Keep;         /* Windows 95, 98 and Me: keeps the driver object, see UtKeepImage */
static KEVENT Gate;                 /* one start at a time makes it */
static BOOLEAN NativeVertical;      /* the mouse class gives programs the vertical wheel */
static ULONG Mode;                  /* WheelMode: 0 automatic, 1 the class only, 2 the helper only */

static NTSTATUS Finish(PIRP irp, NTSTATUS status, ULONG bytes)
{
    irp->IoStatus.Status = status;
    irp->IoStatus.Information = bytes;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

/* Under the pad's lock: a mouse report on its way to the class. A reader gets its wheel. The
   wheel of a pinch stays beside its Ctrl key, which goes to the class. */
VOID UtWheelTake(UT_DEV *dev, PUCHAR report)
{
    LONG vertical = (signed char)report[6];
    LONG horizontal = (signed char)report[7];
    ULONG taken;

    if (!Device || Mode == 1 || !dev->WheelAwake || dev->Pad->SentCtrl)
        return;
    if (NativeVertical && Mode == 0)
        vertical = 0;
    if (!vertical && !horizontal)
        return;
    taken = RdchWheelEvent(vertical, horizontal);
    if (vertical && (taken & RDCH_WHEEL_VERTICAL))
        report[6] = 0;
    if (taken & RDCH_WHEEL_HORIZONTAL)
        report[7] = 0;
}

/* The pad core's, under the pad's lock: a pinch's detents. FALSE: no reader takes them. */
static UCHAR Zoom(void *context, SHORT detents)
{
    return (UCHAR)(((UT_DEV *)context)->WheelAwake && Mode != 1 && RdchWheelZoom(detents));
}

VOID UtWheelDeliver(VOID)
{
    if (Device)
        RdchWheelDeliver();
}

/* Under the pad's lock, after a change of either: the queue counts the pads that can feed it.
   UtWheelDeliver is owed. */
VOID UtWheelGateLocked(UT_DEV *dev)
{
    BOOLEAN awake = (BOOLEAN)(dev->WheelOn && !dev->PoweredDown);

    if (awake != dev->WheelAwake) {
        dev->WheelAwake = awake;
        RdchWheelAwake(awake);
    }
}

/* PASSIVE_LEVEL. */
static VOID Make(VOID)
{
    UNICODE_STRING name, link;
    PDEVICE_OBJECT device;

    RtlInitUnicodeString(&name, L"\\Device\\RdcTPad");
    RtlInitUnicodeString(&link, L"\\DosDevices\\RdcTPad");
    if (!NT_SUCCESS(IoCreateDevice(Driver, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &device)))
        return;
    if (!NT_SUCCESS(IoCreateSymbolicLink(&link, &name))) {
        IoDeleteDevice(device);
        return;
    }
    Driver->DriverUnload = NULL;
    Device = device;
    device->Flags &= ~DO_DEVICE_INITIALIZING;
}

/* PASSIVE_LEVEL, before a worker is made, on Windows 95, 98 and Me: a device of the driver's
   own, without a name and never deleted. A worker says that it is done and still has to leave this
   image, and nothing there tells when it has. So the image stays: with a device left the system
   keeps the driver object, and the class driver's entry for it stays good as well. */
NTSTATUS UtKeepImage(VOID)
{
    NTSTATUS status = STATUS_SUCCESS;
    PDEVICE_OBJECT device;

    KeWaitForSingleObject(&Gate, Executive, KernelMode, FALSE, NULL);
    if (!Keep) {
        status = IoCreateDevice(Driver, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &device);
        if (NT_SUCCESS(status)) {
            Keep = device;
            device->Flags &= ~DO_DEVICE_INITIALIZING;
        }
    }
    KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
    return status;
}

/* PASSIVE_LEVEL: a pad has started, its settings read; or is about to stop, which ends a
   reader's request when it was the last one. Without the device, as on every system that is
   not hosted, the queue never hears of the pad. */
VOID UtWheelPad(UT_DEV *dev, BOOLEAN started)
{
    KIRQL irql;

    if (started) {
        KeWaitForSingleObject(&Gate, Executive, KernelMode, FALSE, NULL);
        Mode = OsGetConfig(RDC_SET_WheelMode, RDC_SET_WheelMode_DEFAULT);
        if (!Device && UtHosted())
            Make();
        KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
    }
    if (started ? !Device : !dev->WheelOn)
        return;
    RdchWheelDevice(started);
    KeAcquireSpinLock(&dev->Lock, &irql);
    if (started) {
        dev->Pad->ZoomContext = dev;
        dev->Pad->Zoom = Zoom;
    }
    dev->WheelOn = started;
    UtWheelGateLocked(dev);
    KeReleaseSpinLock(&dev->Lock, irql);
    UtWheelDeliver();
}

VOID UtWheelMode(VOID)
{
    KeWaitForSingleObject(&Gate, Executive, KernelMode, FALSE, NULL);
    Mode = OsGetConfig(RDC_SET_WheelMode, RDC_SET_WheelMode_DEFAULT);
    KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
}

static NTSTATUS Control(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    PULONG out = (PULONG)irp->AssociatedIrp.SystemBuffer;

    if (!device || device != Device)
        return Finish(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    switch (s->MajorFunction) {
    case IRP_MJ_CREATE:
        /* By then Windows has its software keys. */
        NativeVertical = (BOOLEAN)(UtOnNt() && RdchWheelNative());
        return Finish(irp, STATUS_SUCCESS, 0);
    case IRP_MJ_CLEANUP:
        if (s->FileObject)
            RdchWheelCleanup(s->FileObject);
        return Finish(irp, STATUS_SUCCESS, 0);
    case IRP_MJ_CLOSE:
        return Finish(irp, STATUS_SUCCESS, 0);
    }
    switch (s->Parameters.DeviceIoControl.IoControlCode) {
    case RDCHCTL_GET_VERSION:
        if (s->Parameters.DeviceIoControl.OutputBufferLength < 2 * sizeof(ULONG))
            return Finish(irp, STATUS_BUFFER_TOO_SMALL, 0);
        out[0] = 0x100;
        out[1] = RDCHCAP_VALID | RDCH_WHEEL_CAPS;
        return Finish(irp, STATUS_SUCCESS, 2 * sizeof(ULONG));
    case RDCHCTL_WHEEL_WAIT:
        return RdchWheelWait(irp);
    }
    return Finish(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

BOOLEAN UtWheelDevice(PDEVICE_OBJECT device)
{
    return (BOOLEAN)(device != NULL && (device == Device || device == Keep));
}

/* What the class passes on of the requests for it: Plug and Play, power, internal ones. */
NTSTATUS UtWheelRefuse(PIRP irp)
{
    if (IoGetCurrentIrpStackLocation(irp)->MajorFunction == IRP_MJ_POWER)
        PoStartNextPowerIrp(irp);
    return Finish(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

/* DriverEntry, before the registration: a class that takes over the entry points keeps these
   for the driver's own device. */
VOID UtWheelInit(PDRIVER_OBJECT driver)
{
    Driver = driver;
    Device = Keep = NULL;
    Mode = 0;
    NativeVertical = FALSE;
    KeInitializeEvent(&Gate, SynchronizationEvent, TRUE);
    RdchWheelInit(UtOnNt() ? 0 : 1000);
    driver->MajorFunction[IRP_MJ_CREATE] = Control;
    driver->MajorFunction[IRP_MJ_CLEANUP] = Control;
    driver->MajorFunction[IRP_MJ_CLOSE] = Control;
    driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = Control;
}
