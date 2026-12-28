/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Host test of the legacy pad image's Plug and Play start (record 0037,
 * section 3; rdcupbrk.c): on NT the class driver's whole start runs on a
 * thread of its own, elsewhere on the caller's. The thread here runs when
 * the caller waits for it. Built and run by ../padtest.py.
 */
#define XP_WITH_BRIDGE
#include <stdio.h>
#include "../../rdcupbrk.c"

static int failures, checks;

static void Check(int ok, int line, const char *expression)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL %s:%d: %s\n", __FILE__, line, expression);
    }
}

#define CHECK(c) Check((c) != 0, __LINE__, #c)

static int Nt, NoAnchor, NoThread, OnThread, ClassCalls, ClassOnThread, Ended, Closed;
static NTSTATUS ClassStatus;
static VOID (*Routine)(PVOID);
static PVOID RoutineContext;
static DEVICE_OBJECT Anchor;

int __stdcall RdcuPlatIsNt(void) { return Nt; }
int XpBr95Host(void) { return !Nt; }
void XpBr95Send(const XP_BRIDGE *br) { (void)br; }
void KeInitializeSpinLock(KSPIN_LOCK *l) { l->Held = 0; }
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql) { l->Held++; *irql = 0; }
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql) { (void)irql; l->Held--; }
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state) { (void)type; e->Signalled = state; }
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait) { (void)inc; (void)wait; e->Signalled = 1; return 0; }
void KeClearEvent(PKEVENT e) { e->Signalled = 0; }
void KeInitializeTimer(PKTIMER t) { t->Set = 0; }
void KeInitializeDpc(PKDPC d, VOID (*routine)(PKDPC, PVOID, PVOID, PVOID), PVOID context)
{
    (void)routine; (void)context;
    d->Queued = 0;
}
BOOLEAN KeSetTimer(PKTIMER t, LARGE_INTEGER due, PKDPC d) { (void)due; (void)d; t->Set = 1; return FALSE; }
BOOLEAN KeCancelTimer(PKTIMER t) { t->Set = 0; return TRUE; }
NTSTATUS KeWaitForSingleObject(PVOID e, int reason, int mode, BOOLEAN alertable, LARGE_INTEGER *timeout)
{
    VOID (*routine)(PVOID) = Routine;

    (void)reason; (void)mode; (void)alertable; (void)timeout;
    if (routine) {
        Routine = NULL;
        OnThread = 1;
        routine(RoutineContext);
        OnThread = 0;
    }
    CHECK(((PKEVENT)e)->Signalled);
    return STATUS_SUCCESS;
}
NTSTATUS PsCreateSystemThread(HANDLE *thread, ULONG access, PVOID at, HANDLE process, PVOID client,
                              VOID (*routine)(PVOID), PVOID context)
{
    (void)access; (void)at; (void)process; (void)client;
    if (NoThread)
        return STATUS_NOT_SUPPORTED;
    Routine = routine;
    RoutineContext = context;
    *thread = (HANDLE)&Routine;
    return STATUS_SUCCESS;
}
NTSTATUS PsTerminateSystemThread(NTSTATUS status) { Ended++; return status; }
NTSTATUS ZwClose(HANDLE h) { CHECK(h == (HANDLE)&Routine); Closed++; return STATUS_SUCCESS; }
NTSTATUS ZwOpenKey(HANDLE *k, ULONG a, POBJECT_ATTRIBUTES o) { (void)k; (void)a; (void)o; return STATUS_NOT_SUPPORTED; }
void RtlInitUnicodeString(PUNICODE_STRING s, PCWSTR p) { s->Buffer = p; s->Length = s->MaximumLength = 0; }
NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *device)
{
    (void)driver; (void)extension; (void)name; (void)characteristics; (void)exclusive;
    if (NoAnchor)
        return STATUS_INSUFFICIENT_RESOURCES;
    Anchor.DeviceType = type;
    *device = &Anchor;
    return STATUS_SUCCESS;
}
void IoDeleteDevice(PDEVICE_OBJECT device) { (void)device; }
NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING link, PUNICODE_STRING name) { (void)link; (void)name; return STATUS_SUCCESS; }
NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING link) { (void)link; return STATUS_SUCCESS; }
void IoCompleteRequest(PIRP irp, CCHAR boost) { (void)boost; irp->Completed++; }

static DEVICE_OBJECT Pad;
static IRP Irp;

static NTSTATUS Class(PDEVICE_OBJECT device, PIRP irp)
{
    CHECK(device == &Pad && irp == &Irp);
    ClassCalls++;
    ClassOnThread = OnThread;
    /* A class driver that keeps the request answers it later. */
    if (ClassStatus != STATUS_PENDING) {
        irp->IoStatus.Status = ClassStatus;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
    }
    return ClassStatus;
}

static NTSTATUS Send(int nt, UCHAR minor, NTSTATUS answer)
{
    static DRIVER_OBJECT driver;
    int i;

    Nt = nt;
    ClassStatus = answer;
    ClassCalls = ClassOnThread = Ended = Closed = 0;
    BrKept = FALSE;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        driver.MajorFunction[i] = Class;
    XpBrDriver(&driver, NULL);
    memset(&Irp, 0, sizeof(Irp));
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp.Stack[0].MajorFunction = IRP_MJ_PNP;
    Irp.Stack[0].MinorFunction = minor;
    Pad.DeviceType = FILE_DEVICE_UNKNOWN;
    return driver.MajorFunction[IRP_MJ_PNP](&Pad, &Irp);
}

int main(void)
{
    static const NTSTATUS answers[] = { STATUS_SUCCESS, STATUS_DEVICE_DATA_ERROR, STATUS_PENDING };
    int i;

    for (i = 0; i < 3; i++) {
        /* NT: on the thread, once, and the class driver's answer comes back. */
        CHECK(Send(1, IRP_MN_START_DEVICE, answers[i]) == answers[i]);
        CHECK(ClassCalls == 1 && ClassOnThread && Ended == 1 && Closed == 1 && !Routine);
        CHECK(Irp.Completed == (answers[i] != STATUS_PENDING));
        /* Elsewhere, and for any other request, on the caller's. */
        CHECK(Send(0, IRP_MN_START_DEVICE, answers[i]) == answers[i]);
        CHECK(ClassCalls == 1 && !ClassOnThread && !Ended);
        CHECK(Send(1, IRP_MN_REMOVE_DEVICE, answers[i]) == answers[i]);
        CHECK(ClassCalls == 1 && !ClassOnThread && !Ended);
        Routine = NULL;
    }
    /* No thread: the start fails, answered once, and the class driver never sees it. */
    NoThread = 1;
    CHECK(Send(1, IRP_MN_START_DEVICE, STATUS_SUCCESS) == STATUS_NOT_SUPPORTED);
    CHECK(!ClassCalls && !Closed && Irp.Completed == 1 && Irp.IoStatus.Status == STATUS_NOT_SUPPORTED);
    NoThread = 0;
    /* An image that may be unloaded starts no thread. */
    NoAnchor = 1;
    CHECK(Send(1, IRP_MN_START_DEVICE, STATUS_SUCCESS) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(!ClassCalls && Irp.Completed == 1 && Irp.IoStatus.Status == STATUS_INSUFFICIENT_RESOURCES);
    NoAnchor = 0;

    if (failures) {
        printf("FAIL: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS: %d checks, 0 failures\n", checks);
    return 0;
}
