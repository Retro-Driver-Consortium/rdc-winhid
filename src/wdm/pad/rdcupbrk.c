/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The bridge's driver side (record 0037, section 3): the slot table and, for
 * RDCUPJOY.DLL on Windows NT 3.1 to 4.0, the control device that gives it.
 * WDM 1.0 calls alone, for rdc-winwdm's hosts.
 */
#include "rdcupdmd.h"
#include "rdcupbr.h"
#include "rdcupbrk.h"
#include "rdcuplat.h"
#include "rdcupv95.h"
#include "../../include/rdchctl.h"
#include "../../include/rdchproduct.h"
#include "../../core/status/rdchlive.h"

static KSPIN_LOCK BrLock;
static XP_BRIDGE BrTable;
static const void *BrKeys[XP_BR_SLOTS];
static PDRIVER_DISPATCH BrClass[IRP_MJ_MAXIMUM_FUNCTION + 1];
static PDEVICE_OBJECT BrControl;
static ULONG BrDevices, BrNames;
/* Plug and Play serialises one device stack, not two: the count and the
 * control device change under this. */
static KEVENT BrGate;
static BOOLEAN BrWithhold;       /* Terminal Server 4.0: who has the console is not known */
static BOOLEAN BrKept;           /* NT: the image cannot be unloaded */
static KTIMER BrTimer;
static KDPC BrDpc;
static KEVENT BrIdle;                   /* the last DPC saw the stop */
static BOOLEAN BrTicking;
static WCHAR BrPath[128];               /* the driver's key and its Parameters */

/* Windows 95 (record 0037, section 5): the table goes to RDCUPAD.VXD at each
 * change, and once a second while a pad's device exists, for a VxD that
 * VJOYD loaded after the pad arrived. Under BrLock, so the VxD sees the
 * changes in order. */
static VOID BrArm(VOID)
{
    LARGE_INTEGER due;

    due.QuadPart = -10000000;           /* one second */
    KeSetTimer(&BrTimer, due, &BrDpc);
}

static VOID BrTick(PKDPC dpc, PVOID context, PVOID a1, PVOID a2)
{
    KIRQL irql;
    BOOLEAN stop;

    UNREFERENCED_PARAMETER(dpc);
    UNREFERENCED_PARAMETER(context);
    UNREFERENCED_PARAMETER(a1);
    UNREFERENCED_PARAMETER(a2);
    /* Not the AtDpcLevel forms: Windows 98 does not export them. */
    KeAcquireSpinLock(&BrLock, &irql);
    stop = !BrTicking;
    if (!stop) {
        XpBr95Send(&BrTable);
        BrArm();
    }
    KeReleaseSpinLock(&BrLock, irql);
    /* The last thing the last DPC does. The timer is armed on Windows 95
     * alone, where the host runs a DPC to its end before the waiter goes on. */
    if (stop)
        KeSetEvent(&BrIdle, IO_NO_INCREMENT, FALSE);
}

/* Under WDMHOST.SYS a start arrives with a quarter of the thread's kernel
 * stack used. What is left was not enough on NT 3.51: the class driver reads
 * the report descriptor there, and the pad's transfers complete in a DPC on
 * the same stack. A thread of the start's own has all of one, for the class
 * driver's part of the start and for ours. The class driver's own child
 * devices start the same way. */
typedef struct BR_START {
    KEVENT Done;
    PDEVICE_OBJECT Device;
    PIRP Irp;
    NTSTATUS Status;
} BR_START;

static VOID BrStartThread(PVOID context)
{
    BR_START *start = (BR_START *)context;

    start->Status = BrClass[IRP_MJ_PNP](start->Device, start->Irp);
    KeSetEvent(&start->Done, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS BrStart(PDEVICE_OBJECT device, PIRP irp)
{
    BR_START start;
    HANDLE thread;
    NTSTATUS status = STATUS_INSUFFICIENT_RESOURCES;

    start.Device = device;
    start.Irp = irp;
    KeInitializeEvent(&start.Done, NotificationEvent, FALSE);
    /* Without one the start fails: this stack is not enough. */
    if (BrKept)
        status = PsCreateSystemThread(&thread, 0, NULL, NULL, NULL, BrStartThread, &start);
    if (!NT_SUCCESS(status)) {
        irp->IoStatus.Status = status;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return status;
    }
    ZwClose(thread);
    KeWaitForSingleObject(&start.Done, Executive, KernelMode, FALSE, NULL);
    return start.Status;
}

/* Live data (record 0047): the table as it is. Nothing is collected. */
static ULONG BrLive(UCHAR *out, ULONG room)
{
    static struct rdch_live_row rows[XP_BR_SLOTS];      /* under BrGate: too much for the stack */
    static XP_BRIDGE table;
    struct rdch_live_arm arm = { 0, 0, 1, 1 };
    ULONG i, count = 0, bytes;
    KIRQL irql;

    KeWaitForSingleObject(&BrGate, Executive, KernelMode, FALSE, NULL);
    if (BrWithhold) {
        bytes = rdch_live_withheld(out, room);
    } else {
        KeAcquireSpinLock(&BrLock, &irql);
        table = BrTable;
        KeReleaseSpinLock(&BrLock, irql);
        for (i = 0; i < XP_BR_SLOTS; i++) {
            const XP_JOY *joy = &table.Pad[i].Joy;
            struct rdch_live_row *row = &rows[count];

            if (!table.Pad[i].Present)
                continue;
            count++;
            rdch_live_row(row, i + 1, 1, RDCH_LV_KIND_GAMEPAD, 1);
            row->flags |= RDCH_LV_S_HW_BUTTONS;
            row->hw_buttons = joy->Buttons;
            row->axes[0] = (rdch_u16)joy->X;
            row->axes[1] = (rdch_u16)joy->Y;
            row->axes[2] = (rdch_u16)joy->Z;
            row->axes[3] = (rdch_u16)joy->R;
            row->axes[4] = (rdch_u16)joy->U;
            row->axes[5] = (rdch_u16)joy->V;
            /* X and Y, then the bridge's own bits from Z on */
            row->axis_mask = (rdch_u16)(3 | ((joy->Axes & (XP_JOY_HASZ | XP_JOY_HASR | XP_JOY_HASU | XP_JOY_HASV)) << 2));
            row->pov = (rdch_u16)joy->Pov;
        }
        bytes = rdch_live_answer(rows, count, &arm, 0, out, room);
    }
    KeSetEvent(&BrGate, IO_NO_INCREMENT, FALSE);
    return bytes;
}

static NTSTATUS BrDispatch(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    KIRQL irql;

    if (device->DeviceType != XP_BR_DEVICE_TYPE) {
        /* The stack is short on NT alone. */
        if (s->MajorFunction == IRP_MJ_PNP && s->MinorFunction == IRP_MN_START_DEVICE && RdcuPlatIsNt())
            return BrStart(device, irp);
        return BrClass[s->MajorFunction](device, irp);
    }

    irp->IoStatus.Information = 0;
    switch (s->MajorFunction) {
    case IRP_MJ_CREATE:
    case IRP_MJ_CLEANUP:
    case IRP_MJ_CLOSE:
        status = STATUS_SUCCESS;
        break;
    case IRP_MJ_DEVICE_CONTROL:
        if (s->Parameters.DeviceIoControl.IoControlCode == RDCHCTL_GET_VERSION) {
            ULONG *version = (ULONG *)irp->AssociatedIrp.SystemBuffer;

            if (s->Parameters.DeviceIoControl.OutputBufferLength < 2 * sizeof(ULONG)) {
                status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            version[0] = 0x100;
            version[1] = RDCHCAP_VALID | RDCHCAP_LIVE;
            irp->IoStatus.Information = 2 * sizeof(ULONG);
            status = STATUS_SUCCESS;
            break;
        }
        if (s->Parameters.DeviceIoControl.IoControlCode == RDCHCTL_LIVE) {
            if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
                status = STATUS_INVALID_DEVICE_STATE;
                break;
            }
            irp->IoStatus.Information = BrLive((UCHAR *)irp->AssociatedIrp.SystemBuffer,
                                               s->Parameters.DeviceIoControl.OutputBufferLength);
            status = irp->IoStatus.Information ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
            break;
        }
        if (s->Parameters.DeviceIoControl.IoControlCode != IOCTL_RDCUPAD_BRIDGE)
            break;
        if (s->Parameters.DeviceIoControl.OutputBufferLength < sizeof(XP_BRIDGE)) {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        KeAcquireSpinLock(&BrLock, &irql);
        *(XP_BRIDGE *)irp->AssociatedIrp.SystemBuffer = BrTable;
        KeReleaseSpinLock(&BrLock, irql);
        irp->IoStatus.Information = sizeof(XP_BRIDGE);
        status = STATUS_SUCCESS;
        break;
    }
    irp->IoStatus.Status = status;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

static VOID BrSavePath(PUNICODE_STRING registryPath)
{
    static const WCHAR tail[] = L"\\Parameters";
    ULONG n = registryPath && registryPath->Buffer ? registryPath->Length / sizeof(WCHAR) : 0;
    ULONG i;

    BrPath[0] = 0;
    if (!n || n + sizeof(tail) / sizeof(WCHAR) > sizeof(BrPath) / sizeof(WCHAR))
        return;
    for (i = 0; i < sizeof(tail) / sizeof(WCHAR); i++)
        BrPath[n + i] = tail[i];
    for (i = 0; i < n; i++)
        BrPath[i] = registryPath->Buffer[i];
}

HANDLE XpBrSettings(VOID)
{
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING name;
    HANDLE key;

    if (!BrPath[0] || !RdcuPlatIsNt())
        return NULL;
    RtlInitUnicodeString(&name, BrPath);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NT_SUCCESS(ZwOpenKey(&key, KEY_QUERY_VALUE, &attributes)) ? key : NULL;
}

VOID XpBrDriver(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath)
{
    ULONG i;

    KeInitializeSpinLock(&BrLock);
    KeInitializeEvent(&BrGate, SynchronizationEvent, TRUE);
    XpBrInit(&BrTable);
    BrSavePath(registryPath);
    /* NT: a device object nothing deletes keeps the image loaded, so that a
     * start's thread can always run to its end (as RDCTOUCH.SYS does). */
    if (RdcuPlatIsNt()) {
        PDEVICE_OBJECT anchor;

        if (NT_SUCCESS(IoCreateDevice(driver, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &anchor))) {
            anchor->Flags &= ~DO_DEVICE_INITIALIZING;
            BrKept = TRUE;
        }
    }
    KeInitializeTimer(&BrTimer);
    KeInitializeDpc(&BrDpc, BrTick, NULL);
    KeInitializeEvent(&BrIdle, SynchronizationEvent, FALSE);
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        BrClass[i] = driver->MajorFunction[i];
        driver->MajorFunction[i] = BrDispatch;
    }
}

/* The object's name carries a number: a handle still open keeps a deleted
 * device's name taken. The link programs open has none. */
static VOID BrAdded(PDRIVER_OBJECT driver)
{
    WCHAR nameText[] = L"\\Device\\RdcUsbPad00000000";
    UNICODE_STRING name, link;
    PDEVICE_OBJECT device;
    ULONG i, n;

    if (!BrDevices++ && XpBr95Host()) {
        BrTicking = TRUE;
        KeClearEvent(&BrIdle);
        BrArm();
    }
    if (BrControl)
        return;
    n = BrNames++;
    for (i = 0; i < 8; i++, n >>= 4)
        nameText[sizeof(nameText) / sizeof(WCHAR) - 2 - i] = (WCHAR)L"0123456789ABCDEF"[n & 15];
    RtlInitUnicodeString(&name, nameText);
    RtlInitUnicodeString(&link, L"\\DosDevices\\RdcUsbPad");
    if (!NT_SUCCESS(IoCreateDevice(driver, 0, &name, XP_BR_DEVICE_TYPE, 0, FALSE, &device)))
        return;
    if (!NT_SUCCESS(IoCreateSymbolicLink(&link, &name))) {
        IoDeleteDevice(device);
        return;
    }
    BrWithhold = (BOOLEAN)(RdcuPlatIsNt() && RdcLegacyWithholdStatus());
    device->Flags |= DO_BUFFERED_IO;
    device->Flags &= ~DO_DEVICE_INITIALIZING;
    BrControl = device;
}

static VOID BrRemoved(VOID)
{
    UNICODE_STRING link;
    KIRQL irql;
    BOOLEAN queued;

    if (BrDevices && --BrDevices)
        return;
    /* No DPC is left to run once the image may go. Stop and cancel under
     * the lock the DPC arms under: then the timer is either pending, and
     * cancelled here, or its DPC is queued, which sees the stop and is
     * waited for. (KeRemoveQueueDpc is not in Windows 98.) */
    KeAcquireSpinLock(&BrLock, &irql);
    queued = BrTicking && !KeCancelTimer(&BrTimer);
    BrTicking = FALSE;
    KeReleaseSpinLock(&BrLock, irql);
    if (queued)
        KeWaitForSingleObject(&BrIdle, Executive, KernelMode, FALSE, NULL);
    if (!BrControl)
        return;
    RtlInitUnicodeString(&link, L"\\DosDevices\\RdcUsbPad");
    IoDeleteSymbolicLink(&link);
    IoDeleteDevice(BrControl);
    BrControl = NULL;
}

VOID XpBrDeviceAdded(PDRIVER_OBJECT driver)
{
    KeWaitForSingleObject(&BrGate, Executive, KernelMode, FALSE, NULL);
    BrAdded(driver);
    KeSetEvent(&BrGate, IO_NO_INCREMENT, FALSE);
}

VOID XpBrDeviceRemoved(VOID)
{
    KeWaitForSingleObject(&BrGate, Executive, KernelMode, FALSE, NULL);
    BrRemoved();
    KeSetEvent(&BrGate, IO_NO_INCREMENT, FALSE);
}

VOID XpBrPublish(XP_DEV *dev, XP_CHAN *chan)
{
    KIRQL irql;

    KeAcquireSpinLock(&BrLock, &irql);
    XpBrUpdate(&BrTable, BrKeys, chan,
               dev->Family != XP_FAM_X360W || chan->Pad.Present,
               dev->DevDesc.idVendor, dev->DevDesc.idProduct, &dev->Options, &chan->Pad);
    XpBr95Send(&BrTable);
    KeReleaseSpinLock(&BrLock, irql);
}

VOID XpBrDrop(XP_DEV *dev)
{
    KIRQL irql;
    ULONG c;

    KeAcquireSpinLock(&BrLock, &irql);
    for (c = 0; c < XP_MAX_CHAN; c++)
        XpBrRelease(&BrTable, BrKeys, &dev->Chan[c]);
    XpBrFill(&BrTable, BrKeys);
    XpBr95Send(&BrTable);
    KeReleaseSpinLock(&BrLock, irql);
}
