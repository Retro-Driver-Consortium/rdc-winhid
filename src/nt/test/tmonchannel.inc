/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../../win32/rdchmon/test/tmondispatch.h"

#undef IoAcquireCancelSpinLock
#undef IoReleaseCancelSpinLock
#define IoAcquireCancelSpinLock FakeAcquireCancel
#define IoReleaseCancelSpinLock FakeReleaseCancel
static void NTAPI FakeAcquireCancel(PKIRQL old) { *old = PASSIVE_LEVEL; }
static void NTAPI FakeReleaseCancel(KIRQL old) { (void)old; }

/* The linker also resolves the input port entry points outside the channel. */
#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#undef KeRaiseIrql
#undef KeLowerIrql
#undef ObReferenceObject
#undef InterlockedIncrement
#undef InterlockedDecrement
#undef InterlockedExchange
#define KeAcquireSpinLock FakeAcquireSpin
#define KeReleaseSpinLock FakeReleaseSpin
#define KeRaiseIrql FakeRaiseIrql
#define KeLowerIrql FakeReleaseCancel
#define ObReferenceObject FakeReference
#define InterlockedIncrement FakeIncrement
#define InterlockedDecrement FakeDecrement
#define InterlockedExchange FakeExchange

static void NTAPI FakeAcquireSpin(PKSPIN_LOCK lock, PKIRQL old)
{ (void)lock; *old = PASSIVE_LEVEL; }
static void NTAPI FakeReleaseSpin(PKSPIN_LOCK lock, KIRQL old)
{ (void)lock; (void)old; }
static void NTAPI FakeRaiseIrql(KIRQL level, PKIRQL old)
{ (void)level; *old = PASSIVE_LEVEL; }
static void FakeReference(PVOID object) { (void)object; }
static LONG FakeIncrement(volatile LONG *value) { return ++*value; }
static LONG FakeDecrement(volatile LONG *value) { return --*value; }
static LONG FakeExchange(volatile LONG *value, LONG replacement)
{
    LONG old = *value;
    *value = replacement;
    return old;
}

#define MmGetSystemRoutineAddress FakeSystemRoutine
static PVOID NTAPI FakeSystemRoutine(PUNICODE_STRING Name)
{ (void)Name; return NULL; }

#include "ntinput.c"

VOID KeInitializeSpinLock(PKSPIN_LOCK lock) { *lock = 0; }
void OsWakeWorker(void) {}
ULONG OsGetConfig(const char *name, ULONG fallback) { (void)name; return fallback; }
PDRIVER_OBJECT NtRefDriver(const WCHAR *name, BOOLEAN *absent)
{ (void)name; (void)absent; return NULL; }
BOOLEAN MmIsAddressValid(PVOID address) { (void)address; return FALSE; }
NTSTATUS IoGetDeviceObjectPointer(PUNICODE_STRING name, ACCESS_MASK access,
                                  PFILE_OBJECT *file, PDEVICE_OBJECT *device)
{
    (void)name; (void)access; (void)file; (void)device;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
NTSTATUS NTAPI IoGetRequestorSessionId(PIRP irp, PULONG session)
{ (void)irp; *session = 0; return STATUS_SUCCESS; }

PVOID NtKernelExport(const char *name) { (void)name; return NULL; }
static ULONG MonitorNow;
static RDC_MOUSE_ROUTE MonitorButtons;

ULONG OsTimeMs(void) { return MonitorNow; }

void MonTestAdvance(unsigned long elapsed) { MonitorNow += elapsed; }

unsigned short MonTestButtons(unsigned short flags)
{
    LONG pan = 0;

    NtChannelMouse(&MonitorButtons, &flags, 0, &pan);
    return flags;
}

typedef struct {
    IRP Irp;
    IO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK Completion;
    ULONG Buffer[sizeof(RDCHMON_MOUSE) / sizeof(ULONG)];
} MON_TEST_IRP;
static MON_TEST_IRP MonitorRequests[6];
static FILE_OBJECT MonitorFiles[2];

void MonTestCheck(int ok, const char *what) { Check(ok, what); }

static void MonitorIrp(MON_TEST_IRP *request, unsigned file, UCHAR major)
{
    memset(request, 0, sizeof(*request));
    request->Completion.Status = STATUS_PENDING;
    request->Irp.UserIosb = &request->Completion;
    request->Irp.Tail.Overlay.CurrentStackLocation = &request->Stack;
    request->Irp.AssociatedIrp.SystemBuffer = request->Buffer;
    request->Irp.RequestorMode = UserMode;
    request->Stack.MajorFunction = major;
    request->Stack.FileObject = &MonitorFiles[file];
}

long MonTestOpen(unsigned file, int write)
{
    MON_TEST_IRP request;

    MonitorIrp(&request, file, IRP_MJ_CREATE);
    ModelOpen(FILE_READ_DATA | (write ? FILE_WRITE_DATA : 0), write ? 1 : 0, OpenWdm);
    request.Stack.Parameters.Create.SecurityContext = &Context;
    return Driver.MajorFunction[IRP_MJ_CREATE](&Device, &request.Irp);
}

long MonTestClose(unsigned file, int cleanup)
{
    MON_TEST_IRP request;
    UCHAR major = cleanup ? IRP_MJ_CLEANUP : IRP_MJ_CLOSE;

    MonitorIrp(&request, file, major);
    return Driver.MajorFunction[major](&Device, &request.Irp);
}

long MonTestIoctl(unsigned file, unsigned slot, unsigned long access, unsigned long code,
                  const void *in, unsigned long inBytes, unsigned long outBytes)
{
    MON_TEST_IRP *r = &MonitorRequests[slot];
    ULONG required = (code >> 14) & 3;

    if (inBytes > sizeof(r->Buffer) || outBytes > sizeof(r->Buffer))
        return STATUS_INVALID_PARAMETER;
    MonitorIrp(r, file, IRP_MJ_DEVICE_CONTROL);
    /* The I/O manager checks the handle's grant before dispatch. */
    if ((access & required) != required) {
        r->Completion.Status = STATUS_ACCESS_DENIED;
        return STATUS_ACCESS_DENIED;
    }
    if (inBytes) memcpy(r->Buffer, in, inBytes);
    r->Stack.Parameters.DeviceIoControl.IoControlCode = code;
    r->Stack.Parameters.DeviceIoControl.InputBufferLength = inBytes;
    r->Stack.Parameters.DeviceIoControl.OutputBufferLength = outBytes;
    return Driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](&Device, &r->Irp);
}

static void MonTestUnmarkedGrab(void)
{
    MON_TEST_IRP request;
    ULONG cap = RDCHMON_CAP_MIDDLE | RDCHMON_CAP_GRAB, observed = 0, got = 0;
    ACCESS_MASK access;

    MonitorIrp(&request, 0, IRP_MJ_CREATE);
    ModelOpen(MAXIMUM_ALLOWED, 0, OpenLegacy);
    request.Stack.Parameters.Create.SecurityContext = &Context;
    Check(Driver.MajorFunction[IRP_MJ_CREATE](&Device, &request.Irp) == STATUS_SUCCESS &&
          MonitorFiles[0].FsContext == NULL, "maximum allowed open has no write mark");
    access = Access.PreviouslyGrantedAccess;
    Check(access & FILE_WRITE_DATA, "legacy maximum allowed gives the handle write access");
    Check(MonTestIoctl(0, 0, access, RDCHCTL_MOUSE_GRAB, &cap, sizeof(cap), sizeof(cap)) ==
          STATUS_ACCESS_DENIED, "809h rejects an unmarked file despite handle write access");
    Check(MonTestIoctl(0, 0, access, RDCHCTL_MOUSE_CAPTURE, &cap, sizeof(cap), sizeof(cap)) ==
          STATUS_SUCCESS &&
          MonTestResult(0, &observed, &got) == STATUS_SUCCESS &&
          got == sizeof(observed) && observed == RDCHMON_CAP_MIDDLE &&
          MonTestButtons(UMOU_MIDDLE_DOWN) == UMOU_MIDDLE_DOWN,
          "808h observes the middle press without suppressing it on the unmarked file");
    MonTestButtons(UMOU_MIDDLE_UP);
    MonTestClose(0, TRUE);
}

long MonTestResult(unsigned slot, void *out, unsigned long *got)
{
    MON_TEST_IRP *r = &MonitorRequests[slot];

    *got = r->Completion.Information;
    if (*got && out) memcpy(out, r->Buffer, *got);
    return r->Completion.Status;
}

void MonTestPs2Zoom(short detents) { RdcAgentPinchZoom(detents); }
