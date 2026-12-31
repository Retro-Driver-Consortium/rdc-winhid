/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcutplv.c - rdcutpad.sys, the live data of its pads (design record 0047): \\.\RdcTPadL. The HID
 * class owns the entry points of the driver's devices, so this file takes them over after
 * the registration and passes on all that is not for its own device. The device is there
 * while a pad is.
 */
#include "rdcutpdv.h"
#include "rdchctl.h"
#include "rdchlive.h"
#include "rdchreload.h"
#include "rdchset.h"
#include "rdchproduct.h"
#if !defined(_WIN64)
#include "rdckexp.h"
#endif

#define LV_TYPE     0x8D43          /* of its own: a deleted device still gets the end of its handles */
#define LV_PADS     RDCH_LV_MAX_ROWS

/* The page every process and the kernel read, whose names the 2000 DDK's wdm.h lacks: at 26Ch and
   270h the version of Windows, at 2D8h the session that has the console. */
#ifndef UT_SHARED
#if defined(_WIN64)
#define UT_SHARED   0xFFFFF78000000000ULL
#else
#define UT_SHARED   0xFFDF0000UL
#endif
#endif
#define SHARED(at)  (*(volatile ULONG *)((ULONG_PTR)UT_SHARED + (at)))

#if defined(_WIN64)
NTKERNELAPI NTSTATUS NTAPI IoGetRequestorSessionId(PIRP irp, PULONG session);
#endif
typedef NTSTATUS (NTAPI *SESSION_OF)(PIRP irp, PULONG session);

static PDRIVER_OBJECT Driver;
static PDRIVER_DISPATCH Next[IRP_MJ_MAXIMUM_FUNCTION + 1];
static PDEVICE_OBJECT Device;       /* these three under Gate */
static ULONG Names;
static BOOLEAN Withhold;            /* Terminal Server 4.0: who has the console is not known */
static KEVENT Gate;                 /* the list's changes and the answers, one at a time */
static KSPIN_LOCK ListLock;
static UT_DEV *List[LV_PADS];
static ULONG Generations[LV_PADS], Generation;
static SESSION_OF SessionOf;
static BOOLEAN HostedNt;
#if !defined(_WIN64)
static BOOLEAN Sought;              /* SessionOf, under Gate */
#endif

static NTSTATUS Finish(PIRP irp, NTSTATUS status, ULONG bytes)
{
    irp->IoStatus.Status = status;
    irp->IoStatus.Information = bytes;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

/* The session at the console, FFFFFFFFh between two. As rdctouch.c: on Windows 2000 session 0 has it. */
static ULONG AtConsole(VOID)
{
    if (SHARED(0x26C) > 5 || (SHARED(0x26C) == 5 && SHARED(0x270) >= 1))
        return SHARED(0x2D8);
    return 0;
}

/* Before a report counts, at DISPATCH_LEVEL: a session that comes and goes between two requests has
   the number of no request, so its first report ends the collection. */
VOID UtLiveReport(VOID)
{
    if (RDCH_LIVE_ON(&rdch_live) && UtOnNt() && !HostedNt && AtConsole() + 1 != rdch_live.epoch)
        rdch_live_stop(&rdch_live);
}

/* Of the console, from 1 up. FALSE: the caller is of another session, or that cannot be told. */
static BOOLEAN Console(PIRP irp, ULONG *epoch)
{
    ULONG console, session;

    *epoch = 1;
    if (!UtOnNt())
        return TRUE;                /* 95, 98 and Me have one session */
    if (HostedNt)
        return (BOOLEAN)!Withhold;
    if (!SessionOf || !NT_SUCCESS(SessionOf(irp, &session)))
        return FALSE;
    console = AtConsole();
    if (console == 0xFFFFFFFFUL)
        return FALSE;               /* between two sessions */
    *epoch = console + 1;
    return (BOOLEAN)(session == console);
}

static ULONG Rows(struct rdch_live_row *rows, ULONG now)
{
    ULONG i, count = 0;
    KIRQL irql, device;

    KeAcquireSpinLock(&ListLock, &irql);
    for (i = 0; i < LV_PADS; i++) {
        UT_DEV *dev = List[i];

        if (!dev)
            continue;
        KeAcquireSpinLock(&dev->Lock, &device);
        if (dev->Started && !dev->Stopping && dev->Pad) {
            rdch_live_row(&rows[count], i + 1, Generations[i], RDCH_LV_KIND_PAD,
                          !dev->PoweredDown && !dev->Inactive && !dev->Gone);
            upad_live(dev->Pad, &rows[count++], now);
        }
        KeReleaseSpinLock(&dev->Lock, device);
    }
    KeReleaseSpinLock(&ListLock, irql);
    return count;
}

static NTSTATUS Live(PDEVICE_OBJECT device, PIRP irp, PUCHAR out, ULONG room)
{
    static struct rdch_live_row rows[LV_PADS];      /* under Gate: too much for the stack */
    ULONG bytes = 0, count, now, epoch, after;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return Finish(irp, STATUS_INVALID_DEVICE_STATE, 0);
    if (room < RDCH_LV_HEADER_SIZE)
        return Finish(irp, STATUS_BUFFER_TOO_SMALL, 0);
    KeWaitForSingleObject(&Gate, Executive, KernelMode, FALSE, NULL);
    if (device != Device) {
        KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
        return Finish(irp, STATUS_NO_SUCH_DEVICE, 0);
    }
#if !defined(_WIN64)
    /* Looked for once, and only for a program that asks. KeSetEvent is in the kernel's first section,
       which follows its header without a gap and is always in memory. */
    if (!Sought && UtOnNt() && !HostedNt)
        SessionOf = (SESSION_OF)KexpFind((const UCHAR *)KeSetEvent, "IoGetRequestorSessionId");
    Sought = TRUE;
#endif
    /* Who may not have the data starts no collection. */
    if (Console(irp, &epoch)) {
        now = OsTimeMs();
        rdch_live_ask(&rdch_live, now, epoch);
        count = Rows(rows, now);
        if (Console(irp, &after) && after == epoch)
            bytes = rdch_live_answer(rows, count, &rdch_live, now, out, room);
    }
    if (!bytes)
        bytes = rdch_live_withheld(out, room);
    KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
    return Finish(irp, STATUS_SUCCESS, bytes);
}

/* Record 0048. The pads share their settings. No value comes with the request, and the stored
   ones are an administrator's to write, so whoever may open the device may ask. */
static NTSTATUS Reload(PDEVICE_OBJECT device, PIRP irp, ULONG in, PUCHAR out, ULONG room)
{
    static struct rdch_reload r;                    /* under Gate */
    UT_DEV *first = NULL;
    BOOLEAN gestures = FALSE, pinch = FALSE, touched = FALSE, differs;
    ULONG i, bytes;
    KIRQL irql, inner;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return Finish(irp, STATUS_INVALID_DEVICE_STATE, 0);
    if (in)
        return Finish(irp, STATUS_INVALID_PARAMETER, 0);
    if (room < RDCH_RL_HEADER_SIZE)
        return Finish(irp, STATUS_BUFFER_TOO_SMALL, 0);
    KeWaitForSingleObject(&Gate, Executive, KernelMode, FALSE, NULL);
    for (i = 0; i < LV_PADS && !first; i++)
        first = List[i];                /* the list changes under Gate alone */
    if (device != Device || !first) {
        KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
        return Finish(irp, STATUS_NO_SUCH_DEVICE, 0);
    }
    if (!UtReadAgain(first->Pdo, &r, &differs)) {
        KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
        return Finish(irp, STATUS_UNSUCCESSFUL, 0);
    }
    UtWheelMode();
    KeAcquireSpinLock(&ListLock, &irql);
    for (i = 0; i < LV_PADS; i++) {
        UT_DEV *dev = List[i];

        if (!dev)
            continue;
        KeAcquireSpinLock(&dev->Lock, &inner);
        if (dev->Started && !dev->Stopping && dev->Pad) {
            /* Its mode, and the collection that holds Ctrl, are settled at a pad's start. */
            if (dev->Gestures != (BOOLEAN)(OsGetConfig(RDC_SET_TouchpadGestures, 1) != 0))
                gestures = TRUE;
            if (!dev->Pad->Plain && !dev->Pad->Pinch && OsGetConfig(RDC_SET_TouchpadPinch, 0) != 0)
                pinch = TRUE;
            if (dev->Pad->Ptp.PrevN || dev->Pad->EngineButtons)
                touched = TRUE;
        }
        KeReleaseSpinLock(&dev->Lock, inner);
    }
    KeReleaseSpinLock(&ListLock, irql);
    if (gestures)
        rdch_reload_wait(&r, RDC_SET_TouchpadGestures, 0, RDCH_RL_WAIT_DEVICE);
    if (pinch)
        rdch_reload_wait(&r, RDC_SET_TouchpadPinch, 0, RDCH_RL_WAIT_DEVICE);
    else if (differs)
        r.changed++;
    if (touched && r.changed)
        r.flags |= RDCH_RL_F_LATER;
    bytes = rdch_reload_answer(&r, out, room);
    KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
    return Finish(irp, STATUS_SUCCESS, bytes);
}

static NTSTATUS Dispatch(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    PULONG out = (PULONG)irp->AssociatedIrp.SystemBuffer;
    ULONG room;

    if (device->DeviceType != LV_TYPE)
        return Next[s->MajorFunction](device, irp);
    switch (s->MajorFunction) {
    case IRP_MJ_CREATE:
    case IRP_MJ_CLEANUP:
    case IRP_MJ_CLOSE:
        return Finish(irp, STATUS_SUCCESS, 0);
    case IRP_MJ_POWER:
        PoStartNextPowerIrp(irp);
        break;
    case IRP_MJ_DEVICE_CONTROL:
        room = s->Parameters.DeviceIoControl.OutputBufferLength;
        switch (s->Parameters.DeviceIoControl.IoControlCode) {
        case RDCHCTL_GET_VERSION:
            if (room < 2 * sizeof(ULONG))
                return Finish(irp, STATUS_BUFFER_TOO_SMALL, 0);
            out[0] = 0x100;
            out[1] = RDCHCAP_VALID | RDCHCAP_LIVE | RDCHCAP_RELOAD;
            return Finish(irp, STATUS_SUCCESS, 2 * sizeof(ULONG));
        case RDCHCTL_LIVE:
            return Live(device, irp, (PUCHAR)out, room);
        case RDCHCTL_RELOAD:
            return Reload(device, irp, s->Parameters.DeviceIoControl.InputBufferLength, (PUCHAR)out, room);
        }
        break;
    }
    return Finish(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

/* Under Gate. A handle that is still open keeps a deleted device's name, so each has its own. */
static VOID Make(VOID)
{
    WCHAR text[] = L"\\Device\\RdcTPadL00000000";
    UNICODE_STRING name, link;
    PDEVICE_OBJECT device;
    ULONG i, n = Names++;

    /* 95, 98 and Me could free the image under an open handle. */
    if (!UtOnNt() && !NT_SUCCESS(UtKeepImage()))
        return;
    for (i = 0; i < 8; i++, n >>= 4)
        text[sizeof(text) / sizeof(text[0]) - 2 - i] = L"0123456789ABCDEF"[n & 15];
    RtlInitUnicodeString(&name, text);
    RtlInitUnicodeString(&link, L"\\DosDevices\\RdcTPadL");
    if (!NT_SUCCESS(IoCreateDevice(Driver, 0, &name, LV_TYPE, 0, FALSE, &device)))
        return;
    if (!NT_SUCCESS(IoCreateSymbolicLink(&link, &name))) {
        IoDeleteDevice(device);
        return;
    }
    Withhold = (BOOLEAN)(HostedNt && RdcLegacyWithholdStatus());
    device->Flags &= ~DO_DEVICE_INITIALIZING;
    Device = device;
}

/* PASSIVE_LEVEL, from AddDevice. A pad beyond the table has no live data. */
VOID UtLiveAdded(UT_DEV *dev)
{
    KIRQL irql;
    ULONG i;

    KeWaitForSingleObject(&Gate, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&ListLock, &irql);
    for (i = 0; i < LV_PADS && List[i]; i++)
        ;
    if (i < LV_PADS) {
        List[i] = dev;
        if (++Generation == 0)
            ++Generation;
        Generations[i] = Generation;
    }
    KeReleaseSpinLock(&ListLock, irql);
    if (!Device)
        Make();
    KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
}

/* PASSIVE_LEVEL, before the pad's memory goes. */
VOID UtLiveRemoved(UT_DEV *dev)
{
    UNICODE_STRING link;
    KIRQL irql;
    ULONG i, left = 0;

    KeWaitForSingleObject(&Gate, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&ListLock, &irql);
    for (i = 0; i < LV_PADS; i++) {
        if (List[i] == dev)
            List[i] = NULL;
        if (List[i])
            left++;
    }
    KeReleaseSpinLock(&ListLock, irql);
    if (!left && Device) {
        PDEVICE_OBJECT device = Device;

        Device = NULL;
        RtlInitUnicodeString(&link, L"\\DosDevices\\RdcTPadL");
        IoDeleteSymbolicLink(&link);
        IoDeleteDevice(device);
    }
    KeSetEvent(&Gate, IO_NO_INCREMENT, FALSE);
}

/* DriverEntry, after the registration and every other change of the entry points. */
VOID UtLiveInit(PDRIVER_OBJECT driver)
{
    ULONG i;

    Driver = driver;
    Device = NULL;
    Withhold = FALSE;
    KeInitializeEvent(&Gate, SynchronizationEvent, TRUE);
    KeInitializeSpinLock(&ListLock);
    for (i = 0; i < LV_PADS; i++)
        List[i] = NULL;
    HostedNt = UtHostedNt();
#if defined(_WIN64)
    SessionOf = IoGetRequestorSessionId;
#else
    SessionOf = NULL;
    Sought = FALSE;
#endif
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        Next[i] = driver->MajorFunction[i];
        driver->MajorFunction[i] = Dispatch;
    }
}
