/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcutpub.c - rdcutpad.sys, the USB side (design record 0034, section 3): the one HID
 * interface's descriptors and configuration, the start and stop requests, the interrupt IN
 * kept armed, the engine's tick, power. The descriptor and configuration part is the game
 * pad driver's (../pad/rdcupdub.c): driver-owned IRPs and plain USBD URBs. The mode switch
 * follows USBWIN 1.3's attach (SET_IDLE, then Input Mode 3 by SET_REPORT).
 *
 * One thread per started device does everything that waits: the start, the power-down, the
 * work after a return to D0 or a failed read, and the stop. So no two of them overlap, and
 * none needs the caller's stack, which is short under rdc-winwdm's host on Windows NT 3.51.
 *
 * Outstanding counts what is in flight: the transfer, the timer, and each routine that works
 * for one of them until it is done with the device. It only rises from 0 while the gate is
 * open (Open below), under the lock. The gate is closed by a stop, a power-down or a
 * deactivation; after the first two only the worker opens it again.
 */
#include "rdcutpdv.h"

#define UT_CONFIG_MAX   1024
#define UT_RDESC_MAX    4096
#define UT_TURNS        8       /* reads completed at once before the worker takes over */

static NTSTATUS InComplete(PDEVICE_OBJECT unused, PIRP irp, PVOID context);

/* Lock held: input may be asked for and is worth reading. */
static BOOLEAN Open(const UT_DEV *dev)
{
    return (BOOLEAN)(dev->Started && !dev->Stopping && !dev->PoweredDown && !dev->Inactive);
}

/* Lock held: a read is worth sending down. */
static BOOLEAN Reading(const UT_DEV *dev)
{
    return (BOOLEAN)(Open(dev) && !dev->Gone);
}

static BOOLEAN SaysGone(NTSTATUS status, USBD_STATUS usb)
{
    return (BOOLEAN)(status == STATUS_DEVICE_NOT_CONNECTED || status == STATUS_NO_SUCH_DEVICE ||
                     status == STATUS_DELETE_PENDING || usb == USBD_STATUS_DEVICE_GONE);
}

/* A control request that failed on the bus. A stall, or more or less data than asked for, is
   an answer. Windows 98 SE calls an unplugged pad's failures a transfer error, never gone. */
static BOOLEAN NoAnswer(USBD_STATUS usb)
{
    return (BOOLEAN)(!USBD_SUCCESS(usb) && usb != USBD_STATUS_STALL_PID && usb != USBD_STATUS_DATA_OVERRUN &&
                     usb != USBD_STATUS_DATA_UNDERRUN);
}

/* Lock held: the pad was unplugged, its removal is on the way. TRUE the first time: the caller
   then delivers the release and ends the waiting reads. */
static BOOLEAN GoneLocked(UT_DEV *dev)
{
    if (dev->Gone)
        return FALSE;
    dev->Gone = TRUE;
    dev->Retry = FALSE;
    upad_release(dev->Pad);
    return TRUE;
}

/* Lock held. */
static VOID HoldLocked(UT_DEV *dev)
{
    if (dev->Outstanding++ == 0)
        KeClearEvent(&dev->IoIdle);
}

/* The event is set under the lock, so that whoever waited for it and then takes the lock
   knows that this routine is done with the device. */
static VOID Drop(UT_DEV *dev)
{
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (--dev->Outstanding == 0)
        KeSetEvent(&dev->IoIdle, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&dev->Lock, irql);
}

/* PASSIVE_LEVEL. */
static VOID Pause(ULONG ms)
{
    LARGE_INTEGER time;
    KEVENT never;

    time.QuadPart = -(LONG)(ms * 10000);
    KeInitializeEvent(&never, NotificationEvent, FALSE);
    KeWaitForSingleObject(&never, Executive, KernelMode, FALSE, &time);
}

/* PASSIVE_LEVEL: waits for an event set under the lock, and for its setter to leave. */
static VOID WaitIdle(UT_DEV *dev, PKEVENT event)
{
    KIRQL irql;

    KeWaitForSingleObject(event, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&dev->Lock, &irql);
    KeReleaseSpinLock(&dev->Lock, irql);
}

/* ---- synchronous URBs, PASSIVE_LEVEL only ---- */

static NTSTATUS SyncDone(PDEVICE_OBJECT unused, PIRP irp, PVOID context)
{
    UNREFERENCED_PARAMETER(unused);
    UNREFERENCED_PARAMETER(irp);
    KeSetEvent((PKEVENT)context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* No further request now: the pad is gone, or a recovery has to make way for a stop or a
   power-down, or had no answer. The transfer in flight can be aborted all the same. */
static BOOLEAN Refused(UT_DEV *dev, USHORT function)
{
    BOOLEAN refused;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (dev->Recovering)
        refused = (BOOLEAN)(dev->Gone || dev->Silent || dev->Stopping || dev->PowerIrp);
    else
        refused = (BOOLEAN)(dev->Gone && function != URB_FUNCTION_ABORT_PIPE);
    KeReleaseSpinLock(&dev->Lock, irql);
    return refused;
}

/* An unplugged pad can leave a request unanswered for seconds (read on 98 SE), and its removal
   must not wait for that: a request of a recovery is taken back as soon as a stop waits. */
static NTSTATUS SyncUrb(UT_DEV *dev, PURB urb)
{
    USHORT function = urb->UrbHeader.Function;
    ULONG left = (dev->Started && !dev->Patient ? UT_LATER_MS : UT_ANSWER_MS) / UT_LOOK_MS;
    PIRP irp;
    PIO_STACK_LOCATION s;
    KEVENT done;
    LARGE_INTEGER look;
    NTSTATUS status;
    BOOLEAN gone;
    KIRQL irql;

    if (Refused(dev, function))
        return STATUS_DEVICE_NOT_READY;
    irp = IoAllocateIrp(dev->Lower->StackSize, FALSE);
    if (!irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    s = IoGetNextIrpStackLocation(irp);
    s->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    s->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    s->Parameters.Others.Argument1 = urb;
    IoSetCompletionRoutine(irp, SyncDone, &done, TRUE, TRUE, TRUE);
    (void)IoCallDriver(dev->Lower, irp);
    look.QuadPart = -(LONG)(UT_LOOK_MS * 10000);
    do
        status = KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, &look);
    while (status == STATUS_TIMEOUT && --left && !Refused(dev, function));
    if (status == STATUS_TIMEOUT) {
        if (!left)
            dev->Silent = TRUE;
        IoCancelIrp(irp);
        /* The stack still owns the IRP and URB until it completes. */
        KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        status = irp->IoStatus.Status == STATUS_CANCELLED ? STATUS_IO_TIMEOUT : irp->IoStatus.Status;
    } else {
        status = irp->IoStatus.Status;
    }
    if (SaysGone(status, urb->UrbHeader.Status)) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        gone = (BOOLEAN)(dev->Started && GoneLocked(dev));
        KeReleaseSpinLock(&dev->Lock, irql);
        if (gone) {
            UtDeliver(dev);
            UtFailReads(dev, STATUS_DEVICE_NOT_CONNECTED);
        }
        status = STATUS_DEVICE_NOT_CONNECTED;
    } else if (function == URB_FUNCTION_CLASS_INTERFACE && NoAnswer(urb->UrbHeader.Status)) {
        dev->Silent = TRUE;
    }
    if (NT_SUCCESS(status) && !USBD_SUCCESS(urb->UrbHeader.Status))
        status = STATUS_DEVICE_DATA_ERROR;
    IoFreeIrp(irp);
    return status;
}

/* A descriptor of the device (iface < 0) or of the interface. */
static NTSTATUS GetDescriptor(UT_DEV *dev, int iface, UCHAR type, PVOID buf, ULONG len, ULONG *got)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST u;
    NTSTATUS status;

    RtlZeroMemory(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = (USHORT)(iface < 0 ? URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE
                                        : URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE);
    u.DescriptorType = type;
    u.LanguageId = (USHORT)(iface < 0 ? 0 : iface);
    u.TransferBuffer = buf;
    u.TransferBufferLength = len;
    status = SyncUrb(dev, (PURB)&u);
    *got = NT_SUCCESS(status) ? u.TransferBufferLength : 0;
    return status;
}

/* One class request to an interface. got: the bytes moved; stalled: the device answered
   with a stall. */
static NTSTATUS ClassRequest(UT_DEV *dev, UCHAR type, UCHAR request, USHORT value, USHORT index,
                             PVOID data, ULONG len, ULONG *got, BOOLEAN *stalled)
{
    struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST u;
    NTSTATUS status;

    RtlZeroMemory(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = URB_FUNCTION_CLASS_INTERFACE;
    u.TransferFlags = (type & 0x80)
        ? USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK : USBD_TRANSFER_DIRECTION_OUT;
    u.TransferBuffer = len ? data : NULL;
    u.TransferBufferLength = len;
    u.Request = request;
    u.Value = value;
    u.Index = index;
    status = SyncUrb(dev, (PURB)&u);
    if (got)
        *got = NT_SUCCESS(status) ? u.TransferBufferLength : 0;
    if (stalled)
        *stalled = (BOOLEAN)(u.Hdr.Status == USBD_STATUS_STALL_PID);
    return status;
}

/* The same to the pad's own interface. */
static NTSTATUS SimpleRequest(UT_DEV *dev, UCHAR type, UCHAR request, USHORT value,
                              PVOID data, ULONG len, ULONG *got)
{
    return ClassRequest(dev, type, request, value, dev->Interface, data, len, got, NULL);
}

static VOID PipeRequest(UT_DEV *dev, USHORT function)
{
    struct _URB_PIPE_REQUEST u;

    RtlZeroMemory(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = function;
    u.PipeHandle = dev->InPipe;
    (void)SyncUrb(dev, (PURB)&u);
}

static VOID Unconfigure(UT_DEV *dev)
{
    struct _URB_SELECT_CONFIGURATION u;

    RtlZeroMemory(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    u.ConfigurationDescriptor = NULL;
    (void)SyncUrb(dev, (PURB)&u);
}

#define IF_SIZE(n) (FIELD_OFFSET(USBD_INTERFACE_INFORMATION, Pipes) + (n) * sizeof(USBD_PIPE_INFORMATION))

static NTSTATUS SelectConfig(UT_DEV *dev, PUCHAR cfg, UCHAR endpoints)
{
    ULONG size = FIELD_OFFSET(struct _URB_SELECT_CONFIGURATION, Interface) + IF_SIZE(endpoints);
    struct _URB_SELECT_CONFIGURATION *u;
    PUSBD_INTERFACE_INFORMATION info;
    NTSTATUS status;
    ULONG p;

    u = ExAllocatePoolWithTag(NonPagedPool, size, UT_TAG);
    if (!u)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(u, size);
    u->Hdr.Length = (USHORT)size;
    u->Hdr.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    u->ConfigurationDescriptor = (PUSB_CONFIGURATION_DESCRIPTOR)cfg;
    info = &u->Interface;
    info->Length = (USHORT)IF_SIZE(endpoints);
    info->InterfaceNumber = dev->Interface;
    info->AlternateSetting = 0;
    info->NumberOfPipes = endpoints;
    for (p = 0; p < endpoints; p++)
        info->Pipes[p].MaximumTransferSize = PAGE_SIZE;    /* no report is longer */
    status = SyncUrb(dev, (PURB)u);
    if (NT_SUCCESS(status) && !u->ConfigurationHandle)
        status = STATUS_DEVICE_CONFIGURATION_ERROR;
    if (NT_SUCCESS(status)) {
        dev->ConfigHandle = u->ConfigurationHandle;
        for (p = 0; p < info->NumberOfPipes && p < endpoints; p++) {
            if (info->Pipes[p].EndpointAddress == dev->InAddr)
                dev->InPipe = info->Pipes[p].PipeHandle;
        }
        if (!dev->InPipe)
            status = STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    ExFreePool(u);
    return status;
}

/* ---- the start and stop requests (the worker alone, PASSIVE_LEVEL) ---- */

/* A family's mode requests (ufam.h), one after the other. The result is that of the whole:
   a failed start is asked for again as a pad's Input Mode is. */
static NTSTATUS FamilyProgram(UT_DEV *dev, int op)
{
    struct ufam_setup s;
    UCHAR data[UFAM_DATA_MAX];
    ULONG got, replyLen = 0;
    BOOLEAN stalled, ok;
    NTSTATUS status;
    int step, r;

    for (step = 0; step < UT_FAMILY_STEPS; step++) {
        RtlZeroMemory(&s, sizeof(s));
        /* data still holds the reply of the step before, which ctl reads before it writes */
        r = dev->Family->ctl(dev->FamState, op, step, replyLen ? data : NULL, replyLen, &s, data);
        if (r == 0)
            return STATUS_SUCCESS;
        if (r < 0 || s.wLength > UFAM_DATA_MAX)
            break;
        if (s.flags & UFAM_SF_OWN_IFACE)
            s.wIndex = dev->Interface;
        got = 0;
        status = ClassRequest(dev, s.bmRequestType, s.bRequest, s.wValue, s.wIndex, data,
                              s.wLength, &got, &stalled);
        ok = (BOOLEAN)(NT_SUCCESS(status) && got == s.wLength);
        if (!ok && stalled && (s.flags & UFAM_SF_STALL_OK))
            ok = TRUE;
        if (!ok && !(s.flags & UFAM_SF_OPTIONAL))
            return NT_SUCCESS(status) ? STATUS_DEVICE_DATA_ERROR : status;
        replyLen = ok && !stalled && (s.bmRequestType & 0x80) ? got : 0;
    }
    return STATUS_DEVICE_DATA_ERROR;
}

/* A precision touch pad: Input Mode 3 at start, 0 (mouse) at stop, so that whatever drives
   the pad next, or a warm restart, finds a mouse. The result is that of the mode. It fails
   no start: a pad that refuses stays in mouse mode, its mouse reports are passed on, and the
   worker asks it some more times. */
static NTSTATUS Program(UT_DEV *dev, BOOLEAN start)
{
    UCHAR buf[32], id;
    ULONG n, got, i, skip;

    if (dev->Family)
        return FamilyProgram(dev, start ? UFAM_START : UFAM_STOP);
    if (start) {
        (void)SimpleRequest(dev, 0x21, 0x0A, 0, NULL, 0, NULL);             /* SET_IDLE 0 */
        if (dev->SubClass == 1)
            (void)SimpleRequest(dev, 0x21, 0x0B, 1, NULL, 0, NULL);         /* report protocol */
        n = upad_pad_type_report(dev->Pad, &id);
        if (n != 0 && n <= sizeof(buf)) {
            RtlZeroMemory(buf, sizeof(buf));
            skip = id ? 0 : 1;      /* without a report ID the reply starts at the data */
            if (NT_SUCCESS(SimpleRequest(dev, 0xA1, 0x01, (USHORT)(0x0300 | id),
                                         buf + skip, n - skip, &got)) && got == n - skip) {
                KIRQL irql;

                KeAcquireSpinLock(&dev->Lock, &irql);
                upad_pad_type(dev->Pad, buf, n);
                KeReleaseSpinLock(&dev->Lock, irql);
            }
        }
    }
    n = upad_mode_report(dev->Pad, buf, sizeof(buf));
    if (n == 0)
        return STATUS_SUCCESS;
    if (!start) {
        for (i = 1; i < n; i++)
            buf[i] = 0;
    }
    skip = buf[0] ? 0 : 1;
    return SimpleRequest(dev, 0x21, 0x09, (USHORT)(0x0300 | buf[0]), buf + skip, n - skip, NULL);
}

/* ---- the wish for work ---- */

/* Lock held: the worker is to put the mode back and arm the read, after a pipe reset when
   one is asked for. */
static VOID WakeLocked(UT_DEV *dev, BOOLEAN reset)
{
    if (reset)
        dev->ResetWanted = TRUE;
    dev->WorkWanted = TRUE;
    KeSetEvent(&dev->Work, IO_NO_INCREMENT, FALSE);
}

/* ---- the interrupt IN ---- */

/* Lock held, so that no cancellation meets a half-made IRP. */
static VOID PrepareLocked(UT_DEV *dev)
{
    UT_XFER *x = &dev->In;
    CCHAR stack = dev->Lower->StackSize;
    PIO_STACK_LOCATION s;

    RtlZeroMemory(&x->Urb, sizeof(x->Urb));
    x->Urb.Hdr.Length = sizeof(x->Urb);
    x->Urb.Hdr.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    x->Urb.PipeHandle = dev->InPipe;
    x->Urb.TransferFlags = USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK;
    x->Urb.TransferBuffer = x->Buf;
    x->Urb.TransferBufferLength = dev->ReadLen;
    IoInitializeIrp(x->Irp, IoSizeOfIrp(stack), stack);
    x->Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    s = IoGetNextIrpStackLocation(x->Irp);
    s->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    s->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    s->Parameters.Others.Argument1 = &x->Urb;
    IoSetCompletionRoutine(x->Irp, InComplete, dev, TRUE, TRUE, TRUE);
}

/* The transfer is Busy and counted. The completion routine does not submit again while this
   routine is still in IoCallDriver: it leaves word (Again) and the loop here goes on, so a
   lower driver that completes at once cannot nest the calls. */
static VOID SendIn(UT_DEV *dev)
{
    UT_XFER *x = &dev->In;
    BOOLEAN sent = FALSE;
    ULONG turns;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    HoldLocked(dev);
    for (turns = 0; !sent && turns < UT_TURNS && Reading(dev); turns++) {
        PrepareLocked(dev);
        x->Submitting = TRUE;
        x->Again = FALSE;
        KeReleaseSpinLock(&dev->Lock, irql);
        (void)IoCallDriver(dev->Lower, x->Irp);
        KeAcquireSpinLock(&dev->Lock, &irql);
        x->Submitting = FALSE;
        sent = (BOOLEAN)!x->Again;
    }
    if (!sent)
        x->Busy = FALSE;
    /* An open gate still wants input, and the worker may have looked already and found this
       routine at work. A slow retry keeps its pace. */
    if (!x->Busy && Reading(dev) && !dev->Retry)
        WakeLocked(dev, FALSE);
    KeReleaseSpinLock(&dev->Lock, irql);
    if (!sent)
        Drop(dev);                      /* the transfer's own count */
    Drop(dev);
}

/* PASSIVE_LEVEL: the transfer is started when it is idle. */
static VOID Arm(UT_DEV *dev)
{
    BOOLEAN send = FALSE;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (Reading(dev) && !dev->In.Busy && !dev->In.Submitting) {
        dev->In.Busy = TRUE;
        HoldLocked(dev);
        send = TRUE;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (send)
        SendIn(dev);
}

/* Lock held. */
VOID UtArmTimerLocked(UT_DEV *dev)
{
    LARGE_INTEGER due;

    if (dev->TimerArmed || !Open(dev) || !upad_busy(dev->Pad))
        return;
    dev->TimerArmed = TRUE;
    HoldLocked(dev);
    due.QuadPart = -(LONG)(UT_TICK_MS * 10000);
    KeSetTimer(&dev->Timer, due, &dev->Dpc);
}

static VOID TickDpc(PKDPC dpc, PVOID context, PVOID a, PVOID b)
{
    UT_DEV *dev = context;
    KIRQL irql;

    UNREFERENCED_PARAMETER(dpc);
    UNREFERENCED_PARAMETER(a);
    UNREFERENCED_PARAMETER(b);
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->TimerArmed = FALSE;
    if (Open(dev)) {
        upad_tick(dev->Pad);
        UtArmTimerLocked(dev);
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    UtDeliver(dev);
    Drop(dev);
}

static NTSTATUS InComplete(PDEVICE_OBJECT unused, PIRP irp, PVOID context)
{
    UT_DEV *dev = context;
    UT_XFER *x = &dev->In;
    BOOLEAN send = FALSE, drop = FALSE, gone = FALSE;
    KIRQL irql;

    UNREFERENCED_PARAMETER(unused);
    KeAcquireSpinLock(&dev->Lock, &irql);
    HoldLocked(dev);                    /* for this routine, whoever has the transfer then */
    if (NT_SUCCESS(irp->IoStatus.Status) && USBD_SUCCESS(x->Urb.Hdr.Status)) {
        ULONG len = x->Urb.TransferBufferLength;

        if (len > dev->ReadLen)
            len = dev->ReadLen;
        dev->Errors = 0;
        dev->Retry = FALSE;
        dev->Reports++;
        if (dev->Unheard) {
            dev->Unheard = FALSE;       /* it lives: the worker may set the mode again */
            KeSetEvent(&dev->Work, IO_NO_INCREMENT, FALSE);
        }
        if (Reading(dev)) {             /* after the pad is gone no report could release it */
            UtLiveReport();
            if (dev->Family)
                dev->Family->input(dev->Pad, dev->FamState, x->Buf, len);
            else
                upad_input(dev->Pad, x->Buf, len);
            upad_live_input(dev->Pad);
            UtArmTimerLocked(dev);
            send = TRUE;
        }
    } else if (SaysGone(irp->IoStatus.Status, x->Urb.Hdr.Status)) {
        gone = GoneLocked(dev);
    } else if (Reading(dev)) {
        /* The first errors are answered at once, a pad that keeps failing once a second. */
        if (++dev->Errors < UT_ERROR_LIMIT) {
            WakeLocked(dev, TRUE);
        } else {
            dev->Errors = UT_ERROR_LIMIT;
            dev->Retry = TRUE;
            KeSetEvent(&dev->Work, IO_NO_INCREMENT, FALSE);
        }
    }
    if (!send) {
        x->Busy = FALSE;
        drop = TRUE;
    } else if (x->Submitting) {
        x->Again = TRUE;
        send = FALSE;
    }
    KeReleaseSpinLock(&dev->Lock, irql);

    UtDeliver(dev);
    if (gone)
        UtFailReads(dev, STATUS_DEVICE_NOT_CONNECTED);
    if (send)
        SendIn(dev);                    /* still counted from the transfer before */
    if (drop)
        Drop(dev);
    Drop(dev);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The worker, the gate closed: nothing is in flight afterwards. No one sets the IRP up again
   before the worker opens the gate, so it may be cancelled at any moment, and again when a
   lower driver overlooked it. */
static VOID Drain(UT_DEV *dev)
{
    LARGE_INTEGER second;
    BOOLEAN cancel;
    KIRQL irql;

    if (KeCancelTimer(&dev->Timer)) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        dev->TimerArmed = FALSE;
        KeReleaseSpinLock(&dev->Lock, irql);
        Drop(dev);
    }
    second.QuadPart = -10000000;
    for (;;) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        cancel = dev->In.Busy;
        KeReleaseSpinLock(&dev->Lock, irql);
        if (cancel)
            IoCancelIrp(dev->In.Irp);
        if (KeWaitForSingleObject(&dev->IoIdle, Executive, KernelMode, FALSE, &second) != STATUS_TIMEOUT)
            break;
        /* the stack's other way to end it; its memory stays until it has */
        if (dev->InPipe)
            PipeRequest(dev, URB_FUNCTION_ABORT_PIPE);
    }
    WaitIdle(dev, &dev->IoIdle);
}

/* ---- start, stop, power ---- */

VOID UtUsbFree(UT_DEV *dev)
{
    if (dev->In.Irp)
        ExFreePool(dev->In.Irp);
    if (dev->In.Buf)
        ExFreePool(dev->In.Buf);
    RtlZeroMemory(&dev->In, sizeof(dev->In));
    if (dev->Pad)
        ExFreePool(dev->Pad);
    dev->Pad = NULL;
    if (dev->FamState)
        ExFreePool(dev->FamState);
    dev->FamState = NULL;
    dev->Family = NULL;
}

/* The one interface of this device node, its HID descriptor's report length and its
   interrupt IN endpoint. */
static NTSTATUS ParseConfig(UT_DEV *dev, const UCHAR *cfg, ULONG len, UCHAR *endpoints,
                            ULONG *rdesc)
{
    ULONG at, interfaces = 0;
    BOOLEAN inside = FALSE;
    UCHAR cls = 0;

    *endpoints = 0;
    *rdesc = 0;
    dev->InAddr = 0;
    for (at = 0; at + 2 <= len && cfg[at] >= 2 && at + cfg[at] <= len; at += cfg[at]) {
        const UCHAR *d = cfg + at;

        if (d[1] == USB_INTERFACE_DESCRIPTOR_TYPE && d[0] >= 9) {
            inside = (BOOLEAN)(d[3] == 0);
            if (inside) {
                interfaces++;
                dev->Interface = d[2];
                *endpoints = d[4];
                cls = d[5];
                dev->SubClass = d[6];
                dev->Protocol = d[7];
            }
        } else if (inside && d[1] == 0x21 && d[0] >= 9 && d[6] == 0x22) {
            *rdesc = d[7] | ((ULONG)d[8] << 8);
        } else if (inside && d[1] == USB_ENDPOINT_DESCRIPTOR_TYPE && d[0] >= 7 &&
                   (d[2] & 0x80) && (d[3] & 3) == 3 && !dev->InAddr) {
            dev->InAddr = d[2];
        }
    }
    /* a composite device bound whole would lose its other functions (record 0034) */
    if (interfaces != 1 || cls != 3 || !dev->InAddr || !*endpoints)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    return STATUS_SUCCESS;
}

/* The family the device's ids name for this interface, or NULL. */
static const struct ufam *FindFamily(const UT_DEV *dev)
{
    ULONG i;

    for (i = 0; UpadFamilies[i]; i++) {
        if (UpadFamilies[i]->match(dev->DevDesc.idVendor, dev->DevDesc.idProduct, 3,
                                   dev->SubClass, dev->Protocol))
            return UpadFamilies[i];
    }
    return NULL;
}

/* What the driver presents for an opened pad, and how much it reads at a time. */
static NTSTATUS Present(UT_DEV *dev, ULONG readLen)
{
    dev->ReadLen = readLen;
    if (dev->ReadLen == 0 || dev->ReadLen > UT_RDESC_MAX)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    dev->Pad->Gap = (UCHAR)(!UtOnNt() && UtHosted());     /* Windows 95 */
    dev->ReportDescLen = (USHORT)upad_report_descriptor(dev->Pad, dev->ReportDesc,
                                                        sizeof(dev->ReportDesc));
    return dev->ReportDescLen ? STATUS_SUCCESS : STATUS_INTERNAL_ERROR;
}

/* A family's pad: its report descriptor says nothing of the contacts, only of the mouse
   mode. Without it the family goes by the usual layouts, so a failed read fails nothing. */
static NTSTATUS OpenFamily(UT_DEV *dev, const struct ufam *family, ULONG rdesc)
{
    PUCHAR desc;
    ULONG got;

    dev->FamState = ExAllocatePoolWithTag(NonPagedPool, family->state_size, UT_TAG);
    if (!dev->FamState)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(dev->FamState, family->state_size);
    if (family->open(dev->Pad, dev->FamState, dev->DevDesc.idVendor, dev->DevDesc.idProduct) != 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    dev->Family = family;
    if (rdesc != 0 && rdesc <= UT_RDESC_MAX) {
        desc = ExAllocatePoolWithTag(NonPagedPool, rdesc, UT_TAG);
        if (desc) {
            if (NT_SUCCESS(GetDescriptor(dev, dev->Interface, 0x22, desc, rdesc, &got)))
                upad_family_mouse(dev->Pad, desc, got);
            ExFreePool(desc);
        }
    }
    return Present(dev, family->read_len_of ? family->read_len_of(dev->FamState) : family->read_len);
}

/* A family's pad by its ids, else a precision touch pad by its report descriptor, or a plain
   mouse. */
static NTSTATUS OpenPad(UT_DEV *dev, ULONG rdesc)
{
    const struct ufam *family = FindFamily(dev);
    PUCHAR desc;
    ULONG got;
    UCHAR other;
    NTSTATUS status;

    dev->Pad = ExAllocatePoolWithTag(NonPagedPool, sizeof(*dev->Pad), UT_TAG);
    if (!dev->Pad)
        return STATUS_INSUFFICIENT_RESOURCES;
    UtLoadSettings(dev->Pdo);
    dev->Gestures = (BOOLEAN)(OsGetConfig("TouchpadGestures", 1) != 0);
    if (family)
        return OpenFamily(dev, family, rdesc);
    if (rdesc == 0 || rdesc > UT_RDESC_MAX)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    desc = ExAllocatePoolWithTag(NonPagedPool, rdesc, UT_TAG);
    if (!desc)
        return STATUS_INSUFFICIENT_RESOURCES;
    status = GetDescriptor(dev, dev->Interface, 0x22, desc, rdesc, &got);
    if (NT_SUCCESS(status) && upad_open(dev->Pad, desc, got) != 0)
        status = STATUS_DEVICE_CONFIGURATION_ERROR;     /* neither a touch pad nor a mouse */
    if (NT_SUCCESS(status)) {
        /* This driver would silence the interface's other input, so it is left to the system's
           driver. A hosted system reads only keyboards and pointers there. */
        other = upad_other_input(desc, got);
        if (UtHosted())
            other &= UPAD_OTHER_KEYBOARD;
        if (other)
            status = STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    ExFreePool(desc);
    if (!NT_SUCCESS(status))
        return status;
    return Present(dev, dev->Pad->InputLen);
}

/* The worker's first act. */
static NTSTATUS StartUsb(UT_DEV *dev)
{
    UCHAR header[9], endpoints = 0;
    PUCHAR cfg = NULL;
    ULONG got, total, rdesc = 0;
    CCHAR stack = dev->Lower->StackSize;
    NTSTATUS status;

    UtUsbFree(dev);
    dev->ConfigHandle = NULL;
    dev->InPipe = NULL;
    dev->Errors = 0;
    status = GetDescriptor(dev, -1, USB_DEVICE_DESCRIPTOR_TYPE, &dev->DevDesc, sizeof(dev->DevDesc), &got);
    if (NT_SUCCESS(status) && got != sizeof(dev->DevDesc))
        status = STATUS_DEVICE_DATA_ERROR;
    if (!NT_SUCCESS(status))
        return status;
    status = GetDescriptor(dev, -1, USB_CONFIGURATION_DESCRIPTOR_TYPE, header, sizeof(header), &got);
    if (!NT_SUCCESS(status))
        return status;
    total = header[2] | ((ULONG)header[3] << 8);
    if (got != sizeof(header) || total < sizeof(header) || total > UT_CONFIG_MAX)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    cfg = ExAllocatePoolWithTag(NonPagedPool, total, UT_TAG);
    if (!cfg)
        return STATUS_INSUFFICIENT_RESOURCES;
    status = GetDescriptor(dev, -1, USB_CONFIGURATION_DESCRIPTOR_TYPE, cfg, total, &got);
    if (NT_SUCCESS(status) && got != total)
        status = STATUS_DEVICE_CONFIGURATION_ERROR;
    if (NT_SUCCESS(status))
        status = ParseConfig(dev, cfg, total, &endpoints, &rdesc);
    /* configured first: a pad may stall requests to an unconfigured interface */
    if (NT_SUCCESS(status))
        status = SelectConfig(dev, cfg, endpoints);
    if (NT_SUCCESS(status))
        status = OpenPad(dev, rdesc);
    ExFreePool(cfg);
    if (NT_SUCCESS(status)) {
        dev->In.Irp = ExAllocatePoolWithTag(NonPagedPool, IoSizeOfIrp(stack), UT_TAG);
        dev->In.Buf = ExAllocatePoolWithTag(NonPagedPool, dev->ReadLen, UT_TAG);
        if (!dev->In.Irp || !dev->In.Buf)
            status = STATUS_INSUFFICIENT_RESOURCES;
        else
            IoInitializeIrp(dev->In.Irp, IoSizeOfIrp(stack), stack);
    }
    if (!NT_SUCCESS(status)) {
        if (dev->ConfigHandle) {
            Unconfigure(dev);
            dev->ConfigHandle = NULL;
        }
        dev->InPipe = NULL;
        UtUsbFree(dev);
        return status;
    }
    dev->ModeTries = NT_SUCCESS(Program(dev, TRUE)) ? 0 : UT_MODE_TRIES;
    return STATUS_SUCCESS;
}

/* Lets go of every held button and Ctrl, and hands the release to a waiting read. */
static VOID Release(UT_DEV *dev)
{
    ULONG left;
    BOOLEAN owed;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    upad_release(dev->Pad);
    KeReleaseSpinLock(&dev->Lock, irql);
    UtDeliver(dev);
    /* On Windows 95 the release has a gap to wait, and a step to follow it. The timer does not
       tick a closed gate, and what stops the pad fails the reads next; reads are taken until
       then (Releasing), but not from an inactive device. */
    for (left = 4 * UPAD_GAP_MS / UT_TICK_MS; left; left--) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        owed = (BOOLEAN)(upad_owed(dev->Pad) && !(dev->Inactive && upad_pending(dev->Pad)));
        KeReleaseSpinLock(&dev->Lock, irql);
        if (!owed)
            break;
        Pause(UT_TICK_MS);
        KeAcquireSpinLock(&dev->Lock, &irql);
        upad_tick(dev->Pad);
        KeReleaseSpinLock(&dev->Lock, irql);
        UtDeliver(dev);
    }
}

/* ---- the worker ---- */

static BOOLEAN Asleep(UT_DEV *dev)
{
    BOOLEAN asleep;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    asleep = dev->Asleep;
    KeReleaseSpinLock(&dev->Lock, irql);
    return asleep;
}

/* The power-down's way back up. A lower stack that refused it leaves a device that was in D0
   there, and the input goes on. */
static NTSTATUS DownDone(PDEVICE_OBJECT unused, PIRP irp, PVOID context)
{
    UT_DEV *dev = context;
    KIRQL irql;

    UNREFERENCED_PARAMETER(unused);
    if (irp->PendingReturned)
        IoMarkIrpPending(irp);
    KeAcquireSpinLock(&dev->Lock, &irql);
    if (NT_SUCCESS(irp->IoStatus.Status)) {
        dev->Asleep = TRUE;
    } else if (!dev->Asleep && !dev->Stopping) {
        dev->Resume = TRUE;
        KeSetEvent(&dev->Work, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    PoStartNextPowerIrp(irp);
    UtDrop(dev);
    return STATUS_SUCCESS;
}

static VOID SendDown(UT_DEV *dev, PIRP irp)
{
    IoCopyCurrentIrpStackLocationToNext(irp);
    IoSetCompletionRoutine(irp, DownDone, dev, TRUE, TRUE, TRUE);
    (void)PoCallDriver(dev->Lower, irp);
}

/* Puts the mouse mode back. A family's pad left switched may move nothing under the system's
   driver, so it is tried more than once. */
static VOID PutBack(UT_DEV *dev)
{
    ULONG tries = 1;

    while (!NT_SUCCESS(Program(dev, FALSE)) && dev->Family && tries++ < UT_BACK_TRIES)
        Pause(UT_BACK_MS);
}

/* The gate is closed. The pad is put back into mouse mode, a shutdown's power-down
   included, and the IRP goes on. */
static VOID PowerDown(UT_DEV *dev, PIRP irp)
{
    Release(dev);                       /* first: a transfer that is slow to end holds no button */
    Drain(dev);
    /* a family's pad is asked even after a request without an answer: left switched, it may
       move nothing under the system's driver */
    if (!Asleep(dev) && (!dev->Silent || dev->Family))
        PutBack(dev);
    SendDown(dev, irp);
}

/* The gate is closed for good. The pad is spoken to only after every request from above is
   through, a power IRP in the lower stack above all, and only when it is awake: asleep it
   went to mouse mode before. */
static VOID StopUsb(UT_DEV *dev)
{
    KIRQL irql;

    Release(dev);
    Drain(dev);
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Releasing = FALSE;
    KeReleaseSpinLock(&dev->Lock, irql);
    UtFailReads(dev, STATUS_DEVICE_NOT_CONNECTED);
    WaitIdle(dev, &dev->HeldIdle);
    if (dev->Present && !Asleep(dev)) {
        PutBack(dev);
        Unconfigure(dev);
    }
}

/* No work item of the systems served is on Windows 98 SE, so this is a thread. */
static VOID Worker(PVOID context)
{
    UT_DEV *dev = context;
    LARGE_INTEGER second;
    NTSTATUS waited;
    BOOLEAN quit, resume, work, reset, mode, slow, woken = FALSE;
    ULONG reports;
    PIRP power;
    KIRQL irql;

    if (UtOnNt()) {
        dev->Thread = KeGetCurrentThread();
        ObReferenceObject(dev->Thread);
    }
    second.QuadPart = -10000000;
    dev->StartStatus = StartUsb(dev);
    if (!NT_SUCCESS(dev->StartStatus)) {
        KeSetEvent(&dev->StartDone, IO_NO_INCREMENT, FALSE);
        PsTerminateSystemThread(STATUS_SUCCESS);
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Started = TRUE;
    dev->Silent = FALSE;
    KeReleaseSpinLock(&dev->Lock, irql);
    KeSetEvent(&dev->StartDone, IO_NO_INCREMENT, FALSE);
    Arm(dev);
    slow = (BOOLEAN)(dev->ModeTries != 0);
    for (;;) {
        waited = KeWaitForSingleObject(&dev->Work, Executive, KernelMode, FALSE, slow ? &second : NULL);
        KeAcquireSpinLock(&dev->Lock, &irql);
        quit = dev->Stopping;
        power = dev->PowerIrp;
        dev->PowerIrp = NULL;
        if (power || quit) {
            /* the wishes of before are over, or are asked for again afterwards */
            resume = work = reset = mode = FALSE;
            dev->WorkWanted = dev->ResetWanted = dev->Retry = FALSE;
        } else {
            resume = dev->Resume;
            if (slow && waited == STATUS_TIMEOUT && dev->Retry) {
                dev->Retry = FALSE;
                dev->WorkWanted = dev->ResetWanted = TRUE;
            }
            work = (BOOLEAN)(dev->WorkWanted && !dev->PoweredDown && !dev->Gone);
            mode = (BOOLEAN)(!dev->Gone && slow && waited == STATUS_TIMEOUT && dev->ModeTries && !dev->Unheard && !dev->PoweredDown);
            reset = dev->ResetWanted;
            dev->WorkWanted = dev->ResetWanted = FALSE;
            if (resume)
                dev->Retry = FALSE;
            if (resume || work)
                dev->Unheard = FALSE;
        }
        reports = dev->Reports;
        slow = (BOOLEAN)(!dev->Gone && (dev->Retry || (dev->ModeTries && !dev->Unheard)));
        KeReleaseSpinLock(&dev->Lock, irql);

        if (power) {
            PowerDown(dev, power);
            KeSetEvent(&dev->Work, IO_NO_INCREMENT, FALSE);     /* look again: a stop may be waiting */
            continue;
        }
        if (quit)
            break;
        if (!resume && !work && !mode)
            continue;                   /* what is known of the pad's silence stays */
        dev->Recovering = TRUE;
        dev->Silent = FALSE;
        /* An awakened pad, and one whose reports come, are there: they get the time of a start. */
        woken = (BOOLEAN)(woken || resume);
        if (resume)
            waited = STATUS_SUCCESS;    /* a second that ran out before it counts for nothing */
        dev->Patient = (BOOLEAN)(woken || !work);
        if (!resume && !work) {
            dev->ModeTries = NT_SUCCESS(Program(dev, TRUE)) ? 0 : dev->ModeTries - 1;
            dev->Recovering = dev->Patient = FALSE;
            if (dev->Silent) {          /* the tries left wait for a report */
                KeAcquireSpinLock(&dev->Lock, &irql);
                dev->Unheard = (BOOLEAN)(dev->Reports == reports);
                KeReleaseSpinLock(&dev->Lock, irql);
            }
            continue;
        }
        if (reset) {
            /* reports were lost, a lifted finger's among them */
            KeAcquireSpinLock(&dev->Lock, &irql);
            upad_release(dev->Pad);
            KeReleaseSpinLock(&dev->Lock, irql);
            UtDeliver(dev);
            PipeRequest(dev, URB_FUNCTION_ABORT_PIPE);
            PipeRequest(dev, URB_FUNCTION_RESET_PIPE);
        }
        dev->ModeTries = NT_SUCCESS(Program(dev, TRUE)) ? 0 : UT_MODE_TRIES;
        dev->Recovering = dev->Patient = FALSE;
        slow = (BOOLEAN)(slow || dev->ModeTries);
        if (resume) {
            /* A power-down that came meanwhile took the wish back, and the gate stays shut. */
            KeAcquireSpinLock(&dev->Lock, &irql);
            if (dev->Resume) {
                dev->Resume = FALSE;
                dev->PoweredDown = FALSE;
                UtWheelGateLocked(dev);
                dev->Errors = 0;
            }
            KeReleaseSpinLock(&dev->Lock, irql);
        }
        if (dev->Silent) {
            /* No answer: asked again in a second. Then it is read all the same, and that read
               is left alone: it may be one request alone that the pad never answers. */
            BOOLEAN again = (BOOLEAN)(waited != STATUS_TIMEOUT);

            KeAcquireSpinLock(&dev->Lock, &irql);
            dev->Retry = (BOOLEAN)(again && !dev->Gone);
            dev->Unheard = (BOOLEAN)!again;
            KeReleaseSpinLock(&dev->Lock, irql);
            if (again) {
                slow = TRUE;
                continue;
            }
        }
        woken = FALSE;
        Arm(dev);
    }
    StopUsb(dev);
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Quit = TRUE;
    power = dev->LateIrp;
    dev->LateIrp = NULL;
    if (power)
        UtHoldLocked(dev);
    KeReleaseSpinLock(&dev->Lock, irql);
    if (power) {
        SendDown(dev, power);
        WaitIdle(dev, &dev->HeldIdle);
    }
    KeSetEvent(&dev->WorkerEnded, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* The thread has said that it is done, and still runs to its end inside this image. On
   Windows NT its object says when that is over. On Windows 95, 98 and Me the thread's object is
   left alone: nothing documents a wait on it, on 98 SE one never ended, and on 98 first edition
   one faulted. The image stays loaded there (UtKeepImage), the thread uses nothing of the device any more, and it gets time to end. */
static VOID JoinWorker(UT_DEV *dev)
{
    if (dev->Thread) {
        KeWaitForSingleObject(dev->Thread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(dev->Thread);
        dev->Thread = NULL;
        return;
    }
    Pause(10);
}

/* ---- start, stop, power as the HID side asks for them ---- */

/* PASSIVE_LEVEL: START_DEVICE. */
NTSTATUS UtUsbStart(UT_DEV *dev)
{
    HANDLE thread;
    NTSTATUS status;

    UtUsbFree(dev);
    dev->Stopping = dev->Quit = dev->Asleep = dev->PoweredDown = dev->Resume = dev->Inactive = FALSE;
    dev->WorkWanted = dev->ResetWanted = dev->Retry = FALSE;
    dev->Gone = dev->Recovering = dev->Silent = dev->Patient = dev->Unheard = FALSE;
    dev->TimerArmed = FALSE;
    dev->Outstanding = 0;
    dev->PowerIrp = dev->LateIrp = NULL;
    KeInitializeEvent(&dev->IoIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&dev->Work, SynchronizationEvent, FALSE);
    KeInitializeEvent(&dev->StartDone, NotificationEvent, FALSE);
    KeInitializeEvent(&dev->WorkerEnded, NotificationEvent, FALSE);
    KeInitializeTimer(&dev->Timer);
    KeInitializeDpc(&dev->Dpc, TickDpc, dev);
    if (!UtOnNt()) {
        status = UtKeepImage();
        if (!NT_SUCCESS(status))
            return status;
    }
    /* NTKERN of Windows 98 SE refuses object attributes and SYNCHRONIZE as the access. */
    status = PsCreateSystemThread(&thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, Worker, dev);
    if (!NT_SUCCESS(status))
        return status;
    ZwClose(thread);
    KeWaitForSingleObject(&dev->StartDone, Executive, KernelMode, FALSE, NULL);
    status = dev->StartStatus;
    if (!NT_SUCCESS(status))
        JoinWorker(dev);
    return status;
}

/* PASSIVE_LEVEL: STOP_DEVICE, SURPRISE_REMOVAL, REMOVE_DEVICE. */
VOID UtUsbStop(UT_DEV *dev, BOOLEAN present)
{
    KIRQL irql;

    if (!dev->Started)
        return;
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Stopping = TRUE;
    dev->Releasing = (BOOLEAN)dev->Pad->Gap;
    dev->Resume = FALSE;
    dev->Present = present;
    KeSetEvent(&dev->Work, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&dev->Lock, irql);
    KeWaitForSingleObject(&dev->WorkerEnded, Executive, KernelMode, FALSE, NULL);
    JoinWorker(dev);
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Started = FALSE;
    dev->InPipe = NULL;
    KeReleaseSpinLock(&dev->Lock, irql);
}

/* Lock held: a request from above is on its way, and UtDrop is owed. */
VOID UtHoldLocked(UT_DEV *dev)
{
    if (dev->Held++ == 0)
        KeClearEvent(&dev->HeldIdle);
}

/* Any IRQL up to DISPATCH_LEVEL, as UtDrop. FALSE: the device is not started. */
BOOLEAN UtHold(UT_DEV *dev)
{
    BOOLEAN held;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    held = (BOOLEAN)(dev->Started && !dev->Stopping);
    if (held)
        UtHoldLocked(dev);
    KeReleaseSpinLock(&dev->Lock, irql);
    return held;
}

VOID UtDrop(UT_DEV *dev)
{
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (--dev->Held == 0)
        KeSetEvent(&dev->HeldIdle, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&dev->Lock, irql);
}

/* The device is back in D0, before the next power IRP is let in. The gate opens when the
   worker has set the mode again. */
VOID UtUsbResume(UT_DEV *dev)
{
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Asleep = FALSE;
    dev->Gone = FALSE;                  /* asked anew: it can have been away meanwhile */
    if (dev->PoweredDown && !dev->Stopping) {
        dev->Resume = TRUE;
        KeSetEvent(&dev->Work, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&dev->Lock, irql);
}

/* The device leaves D0: the worker takes the IRP, or FALSE. It is counted as UtHold counts,
   but during a stop the worker only sends it on when it is through with the pad. A device
   has one power IRP at a time (PoStartNextPowerIrp lets in the next); one that came all the
   same while the worker still has to take the first goes straight on. */
BOOLEAN UtUsbPowerDown(UT_DEV *dev, PIRP irp)
{
    PIRP *place = &dev->PowerIrp;
    BOOLEAN taken;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (dev->Stopping)
        place = &dev->LateIrp;
    taken = (BOOLEAN)(dev->Started && !dev->Quit && !*place);
    if (taken) {
        IoMarkIrpPending(irp);
        *place = irp;
        if (!dev->Stopping) {
            UtHoldLocked(dev);
            dev->PoweredDown = TRUE;
            dev->Resume = FALSE;
            UtWheelGateLocked(dev);
        }
        KeSetEvent(&dev->Work, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    return taken;
}

/* PASSIVE_LEVEL: IOCTL_HID_DEACTIVATE_DEVICE and IOCTL_HID_ACTIVATE_DEVICE. The transfer in
   flight is left alone: what it brings is not read while the gate is closed. */
VOID UtUsbActivate(UT_DEV *dev, BOOLEAN active)
{
    BOOLEAN started;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Inactive = (BOOLEAN)!active;
    started = (BOOLEAN)(dev->Started && !dev->Stopping);
    if (started && active)
        WakeLocked(dev, FALSE);
    if (started && !active)
        UtHoldLocked(dev);              /* a stop waits for what follows */
    KeReleaseSpinLock(&dev->Lock, irql);
    if (started && !active) {
        Release(dev);
        UtFailReads(dev, STATUS_CANCELLED);
        UtDrop(dev);
    }
}
