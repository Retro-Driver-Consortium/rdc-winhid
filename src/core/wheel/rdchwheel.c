/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdchwheel.c - the wheel queue of a hosted driver; see rdchwheel.h. */
#include <wdm.h>
#include "rdchctl.h"
#include "rdchwheel.h"

#define IDLE_MS     2000        /* a claim without a waiting request lasts this long */
#define MOST        50          /* detents kept, either way, as the NT input drivers keep */

static struct {
    KSPIN_LOCK Lock;            /* taken inside a device's lock, never around one */
    LONG Devices;               /* started ones */
    LONG Awake;                 /* those of them whose input is open */
    BOOLEAN Asleep;             /* the last of them went to sleep: the wait is to end */
    PFILE_OBJECT Owner;
    PIRP Wait;
    ULONG Room;                 /* LONGs the last wait had room for: vertical, horizontal, zoom */
    LONG Vertical, Horizontal, Zoom;
    ULONG AnsweredMs;           /* when the last wait ended */
    ULONG MaxWaitMs;
    ULONG DueMs;                /* when the present wait has lasted that long */
    KTIMER Timer;
    KDPC Dpc;
} Q;

static ULONG NowMs(void)
{
    LARGE_INTEGER ticks;

    KeQueryTickCount(&ticks);
    return ticks.LowPart * ((KeQueryTimeIncrement() + 5000) / 10000);
}

static NTSTATUS Finish(PIRP Irp, NTSTATUS Status, ULONG Bytes)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Bytes;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static void ForgetLocked(void)
{
    Q.Vertical = Q.Horizontal = Q.Zoom = 0;
}

static void SetTimerLocked(ULONG Ms)
{
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)(LONG)Ms * 10000;
    KeSetTimer(&Q.Timer, due, &Q.Dpc);
}

/* The waiting request is no longer that. */
static void EndWaitLocked(void)
{
    Q.Wait = NULL;
    Q.Asleep = FALSE;
    Q.AnsweredMs = NowMs();
    if (Q.MaxWaitMs != 0)
        KeCancelTimer(&Q.Timer);
}

/* The waiting request, or NULL: none, or its cancel routine is on its way and completes it. */
static PIRP TakeWaitLocked(void)
{
    PIRP irp = Q.Wait;

    if (irp == NULL)
        return NULL;
    EndWaitLocked();
    return IoSetCancelRoutine(irp, NULL) != NULL ? irp : NULL;
}

/* A reader that does not come back loses the wheel. */
static BOOLEAN OwnedLocked(void)
{
    if (Q.Owner != NULL && Q.Wait == NULL && NowMs() - Q.AnsweredMs >= IDLE_MS) {
        Q.Owner = NULL;
        ForgetLocked();
    }
    return (BOOLEAN)(Q.Owner != NULL);
}

/* Something the reader has room for. */
static BOOLEAN DetentsLocked(void)
{
    return (BOOLEAN)(Q.Vertical || (Q.Room >= 2 && Q.Horizontal) || (Q.Room >= 3 && Q.Zoom));
}

/* The bytes of the answer. The request is the caller's: no cancellation can take the detents
   with it. */
static ULONG AnswerLocked(PIRP Irp)
{
    PLONG out = (PLONG)Irp->AssociatedIrp.SystemBuffer;

    out[0] = Q.Vertical;
    Q.Vertical = 0;
    if (Q.Room >= 2) {
        out[1] = Q.Horizontal;
        Q.Horizontal = 0;
    }
    if (Q.Room >= 3) {
        out[2] = Q.Zoom;
        Q.Zoom = 0;
    }
    return Q.Room * sizeof(LONG);
}

/* The longest wait is over, unless this is the timer of an earlier one. */
static VOID WaitOver(PKDPC Dpc, PVOID Context, PVOID A, PVOID B)
{
    PIRP irp = NULL;
    LONG left;
    KIRQL irql;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(A);
    UNREFERENCED_PARAMETER(B);
    KeAcquireSpinLock(&Q.Lock, &irql);
    if (Q.Wait != NULL) {
        left = (LONG)(Q.DueMs - NowMs());
        if (left > 0)
            SetTimerLocked((ULONG)left);
        else
            irp = TakeWaitLocked();
    }
    KeReleaseSpinLock(&Q.Lock, irql);
    if (irp != NULL)
        Finish(irp, STATUS_SUCCESS, 0);
}

static VOID CancelWait(PDEVICE_OBJECT Device, PIRP Irp)
{
    KIRQL irql;

    UNREFERENCED_PARAMETER(Device);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&Q.Lock, &irql);
    if (Q.Wait == Irp)
        EndWaitLocked();
    KeReleaseSpinLock(&Q.Lock, irql);
    Finish(Irp, STATUS_CANCELLED, 0);
}

void RdchWheelInit(ULONG MaxWaitMs)
{
    RtlZeroMemory(&Q, sizeof(Q));
    Q.MaxWaitMs = MaxWaitMs;
    KeInitializeSpinLock(&Q.Lock);
    KeInitializeTimer(&Q.Timer);
    KeInitializeDpc(&Q.Dpc, WaitOver, NULL);
}

void RdchWheelDevice(BOOLEAN Started)
{
    PIRP irp = NULL;
    KIRQL irql;

    KeAcquireSpinLock(&Q.Lock, &irql);
    Q.Devices += Started ? 1 : -1;
    if (Q.Devices == 0) {
        irp = TakeWaitLocked();
        ForgetLocked();
        Q.Owner = NULL;
    }
    KeReleaseSpinLock(&Q.Lock, irql);
    if (irp != NULL)
        Finish(irp, STATUS_DEVICE_NOT_CONNECTED, 0);
}

void RdchWheelAwake(BOOLEAN Awake)
{
    KIRQL irql;

    KeAcquireSpinLock(&Q.Lock, &irql);
    Q.Awake += Awake ? 1 : -1;
    if (Q.Awake == 0) {
        ForgetLocked();
        Q.Asleep = (BOOLEAN)(Q.Wait != NULL);
    }
    KeReleaseSpinLock(&Q.Lock, irql);
}

void RdchWheelDeliver(void)
{
    PIRP irp = NULL;
    ULONG bytes = 0;
    KIRQL irql;

    KeAcquireSpinLock(&Q.Lock, &irql);
    if (Q.Asleep || DetentsLocked()) {
        irp = TakeWaitLocked();
        if (irp != NULL && DetentsLocked())
            bytes = AnswerLocked(irp);
    }
    KeReleaseSpinLock(&Q.Lock, irql);
    if (irp != NULL)
        Finish(irp, STATUS_SUCCESS, bytes);
}

NTSTATUS RdchWheelWait(PIRP Irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
    ULONG length = s->Parameters.DeviceIoControl.OutputBufferLength;
    PFILE_OBJECT file = s->FileObject;
    NTSTATUS status = STATUS_PENDING;
    BOOLEAN pending = FALSE, mine;
    PFILE_OBJECT owner;
    ULONG bytes = 0, room;
    KIRQL irql;

    KeAcquireSpinLock(&Q.Lock, &irql);
    if (length < sizeof(LONG)) {
        status = STATUS_BUFFER_TOO_SMALL;
    } else if (Q.Devices == 0) {
        status = STATUS_DEVICE_NOT_CONNECTED;
    } else if (Irp->Cancel || file == NULL || file->FsContext2 == (PVOID)&Q) {
        status = STATUS_CANCELLED;          /* or the handle is being closed */
    } else if ((OwnedLocked() && Q.Owner != file) || Q.Wait != NULL) {
        status = STATUS_DEVICE_BUSY;
    } else {
        owner = Q.Owner;
        room = Q.Room;
        Q.Owner = file;
        Q.Room = length >= 3 * sizeof(LONG) ? 3 : length / sizeof(LONG);
        if (DetentsLocked()) {
            bytes = AnswerLocked(Irp);
            Q.AnsweredMs = NowMs();
            status = STATUS_SUCCESS;
        } else {
            pending = TRUE;
            IoMarkIrpPending(Irp);
            Q.Wait = Irp;
            IoSetCancelRoutine(Irp, CancelWait);
            if (Irp->Cancel) {
                /* cancelled meanwhile: it claims nothing; the cancel routine completes it when
                   it is on its way already */
                mine = (BOOLEAN)(TakeWaitLocked() != NULL);
                Q.Owner = owner;
                Q.Room = room;
                if (mine)
                    status = STATUS_CANCELLED;
            } else if (Q.MaxWaitMs != 0) {
                Q.DueMs = NowMs() + Q.MaxWaitMs;
                SetTimerLocked(Q.MaxWaitMs);
            }
        }
    }
    KeReleaseSpinLock(&Q.Lock, irql);
    if (status != STATUS_PENDING)
        Finish(Irp, status, bytes);
    return pending ? STATUS_PENDING : status;
}

void RdchWheelCleanup(PFILE_OBJECT File)
{
    PIRP irp = NULL;
    KIRQL irql;

    KeAcquireSpinLock(&Q.Lock, &irql);
    File->FsContext2 = (PVOID)&Q;
    if (Q.Owner == File) {
        irp = TakeWaitLocked();
        ForgetLocked();
        Q.Owner = NULL;
    }
    KeReleaseSpinLock(&Q.Lock, irql);
    if (irp != NULL)
        Finish(irp, STATUS_CANCELLED, 0);
}

static LONG Sum(LONG Kept, LONG More)
{
    Kept += More;
    return Kept > MOST ? MOST : Kept < -MOST ? -MOST : Kept;
}

ULONG RdchWheelEvent(LONG Vertical, LONG Horizontal)
{
    ULONG taken = 0;
    KIRQL irql;

    KeAcquireSpinLock(&Q.Lock, &irql);
    if (OwnedLocked()) {
        taken = RDCH_WHEEL_VERTICAL;
        Q.Vertical = Sum(Q.Vertical, Vertical);
        if (Q.Room >= 2) {
            taken |= RDCH_WHEEL_HORIZONTAL;
            Q.Horizontal = Sum(Q.Horizontal, Horizontal);
        }
    }
    KeReleaseSpinLock(&Q.Lock, irql);
    return taken;
}

BOOLEAN RdchWheelZoom(LONG Detents)
{
    BOOLEAN owned;
    KIRQL irql;

    KeAcquireSpinLock(&Q.Lock, &irql);
    owned = (BOOLEAN)(OwnedLocked() && Q.Room >= 3);
    if (owned)
        Q.Zoom = Sum(Q.Zoom, Detents);
    KeReleaseSpinLock(&Q.Lock, irql);
    return owned;
}

/* The first digit in a text value, 0 without one. */
static WCHAR Digit(HANDLE key, PCWSTR value)
{
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 64 * sizeof(WCHAR)) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    PWCHAR text = (PWCHAR)v->Data;
    UNICODE_STRING name;
    ULONG i, got;

    RtlInitUnicodeString(&name, value);
    if (!NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation, v, sizeof(buf), &got)))
        return 0;
    for (i = 0; i < v->DataLength / sizeof(WCHAR); i++) {
        if (text[i] >= L'0' && text[i] <= L'9')
            return text[i];
    }
    return 0;
}

BOOLEAN RdchWheelNative(void)
{
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING name;
    WCHAR version = 0, pack = 0;
    HANDLE key;

    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion");
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&key, KEY_READ, &attributes))) {
        version = Digit(key, L"CurrentVersion");
        pack = Digit(key, L"CSDVersion");
        ZwClose(key);
    }
    return (BOOLEAN)(version == L'4' && pack >= L'3');
}
