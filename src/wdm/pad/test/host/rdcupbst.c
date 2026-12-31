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
static KIRQL Irql;
static int Touched;             /* locks taken and waits begun */
KIRQL KeGetCurrentIrql(void) { return Irql; }
void KeInitializeSpinLock(KSPIN_LOCK *l) { l->Held = 0; }
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql) { Touched++; l->Held++; *irql = 0; }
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
    Touched++;
    CHECK(Irql == PASSIVE_LEVEL);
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
/* An answer nobody expects is one of Terminal Server's (rdchproduct.h). */
static NTSTATUS OpenStatus = STATUS_NOT_SUPPORTED;
NTSTATUS ZwOpenKey(HANDLE *k, ULONG a, POBJECT_ATTRIBUTES o) { (void)k; (void)a; (void)o; return OpenStatus; }
NTSTATUS ZwQueryValueKey(HANDLE k, PUNICODE_STRING n, int c, PVOID b, ULONG l, ULONG *g)
{
    (void)k; (void)n; (void)c; (void)b; (void)l; (void)g;
    return STATUS_NOT_SUPPORTED;
}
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

static UCHAR Answer[RDCH_LV_MAX_BLOCK];
static NTSTATUS Ask(DRIVER_OBJECT *driver, ULONG code, ULONG room)
{
    memset(&Irp, 0, sizeof(Irp));
    memset(Answer, 0xA5, sizeof(Answer));
    Irp.Stack[0].MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Irp.Stack[0].Parameters.DeviceIoControl.IoControlCode = code;
    Irp.Stack[0].Parameters.DeviceIoControl.OutputBufferLength = room;
    Irp.AssociatedIrp.SystemBuffer = Answer;
    return driver->MajorFunction[IRP_MJ_DEVICE_CONTROL](BrControl, &Irp);
}

/* Live data (record 0047): the pads as WinMM would show them. */
static void Live(void)
{
    static DRIVER_OBJECT driver;
    static XP_DEV dev;
    struct rdch_live_head head;
    struct rdch_live_row row;
    XP_JOY joy;
    int i;

    Nt = 1;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        driver.MajorFunction[i] = Class;
    XpBrDriver(&driver, NULL);
    OpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    XpBrDeviceAdded(&driver);
    CHECK(BrControl != NULL);
    CHECK(Ask(&driver, RDCHCTL_GET_VERSION, 7) == STATUS_BUFFER_TOO_SMALL);
    CHECK(Ask(&driver, RDCHCTL_GET_VERSION, 8) == STATUS_SUCCESS && Irp.IoStatus.Information == 8 &&
          (((ULONG *)Answer)[1] & RDCHCAP_LIVE));
    /* Refused at any raised level, before a lock or a wait. */
    for (Irql = APC_LEVEL; Irql <= DISPATCH_LEVEL; ++Irql) {
        Touched = 0;
        CHECK(Ask(&driver, RDCHCTL_LIVE, sizeof(Answer)) == STATUS_INVALID_DEVICE_STATE &&
              !Irp.IoStatus.Information && !Touched);
    }
    Irql = PASSIVE_LEVEL;
    CHECK(Ask(&driver, RDCHCTL_LIVE, RDCH_LV_HEADER_SIZE - 1) == STATUS_BUFFER_TOO_SMALL && !Irp.IoStatus.Information);
    CHECK(Ask(&driver, RDCHCTL_LIVE, sizeof(Answer)) == STATUS_SUCCESS);
    CHECK(rdch_live_head(&head, Answer, (rdch_u32)Irp.IoStatus.Information) && head.count == 0);
    XpOptionsUnset(&dev.Options);
    XpOptionsResolve(&dev.Options, 0);
    dev.Family = XP_FAM_X360;
    dev.Chan[0].Pad.Present = 1;
    dev.Chan[0].Pad.Buttons = XP_B_A;
    dev.Chan[0].Pad.LX = 32767;
    dev.Chan[0].Pad.Dpad = XP_D_RIGHT;
    XpBrPublish(&dev, &dev.Chan[0]);
    XpJoyOf(&dev.Options, &dev.Chan[0].Pad, &joy);
    CHECK(Ask(&driver, RDCHCTL_LIVE, sizeof(Answer)) == STATUS_SUCCESS);
    CHECK(rdch_live_head(&head, Answer, (rdch_u32)Irp.IoStatus.Information) && head.count == 1);
    CHECK(rdch_live_read(&row, Answer, (rdch_u32)Irp.IoStatus.Information, 0));
    CHECK(row.kind == RDCH_LV_KIND_GAMEPAD && row.id == 1 && row.hw_buttons == joy.Buttons && row.hw_buttons);
    CHECK(row.axes[0] == joy.X && row.axes[0] == 65535 && row.axes[1] == joy.Y && row.axes[2] == joy.Z &&
          row.axes[3] == joy.R && row.axes[4] == joy.U && row.axes[5] == joy.V && row.pov == 9000);
    CHECK((row.axis_mask & 3) == 3 && !(row.axis_mask & 4) == !(joy.Axes & XP_JOY_HASZ) &&
          !(row.axis_mask & 8) == !(joy.Axes & XP_JOY_HASR) && !(row.axis_mask & 16) == !(joy.Axes & XP_JOY_HASU) &&
          !(row.axis_mask & 32) == !(joy.Axes & XP_JOY_HASV));
    XpBrDrop(&dev);
    CHECK(Ask(&driver, RDCHCTL_LIVE, sizeof(Answer)) == STATUS_SUCCESS);
    CHECK(rdch_live_head(&head, Answer, (rdch_u32)Irp.IoStatus.Information) && head.count == 0);
    XpBrDeviceRemoved();
    /* Terminal Server: who has the console is not known. */
    OpenStatus = STATUS_NOT_SUPPORTED;
    XpBrDeviceAdded(&driver);
    XpBrPublish(&dev, &dev.Chan[0]);
    CHECK(Ask(&driver, RDCHCTL_LIVE, sizeof(Answer)) == STATUS_SUCCESS);
    CHECK(rdch_live_head(&head, Answer, (rdch_u32)Irp.IoStatus.Information) && (head.flags & RDCH_LV_F_WITHHELD) && !head.count);
    XpBrDeviceRemoved();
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

    Live();

    if (failures) {
        printf("FAIL: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS: %d checks, 0 failures\n", checks);
    return 0;
}
