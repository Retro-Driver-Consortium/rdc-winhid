/*
 * Exercise the real NT entry, worker, timer and dispatch paths with fake
 * module callbacks and a deterministic kernel scheduler.
 */
#include <stdio.h>
#include <string.h>
#include "../ntdrv.h"
#include "../platimg.h"
#include "../i2cif.h"

static char Trace[64];
static unsigned Used;
static DEVICE_OBJECT Control;
static NT_EXT Extension;
static PKSTART_ROUTINE Worker;
static PKDEFERRED_ROUTINE Poll;
static unsigned Now, Waits;
static int Checks, Failures, Completions;

#ifdef TEST_BOOT_IMAGE
static ULONG RelocSetting;
static const WCHAR *ServiceName;
#endif

static void Mark(char c)
{
    if (Used < sizeof(Trace) - 1) {
        Trace[Used++] = c;
        Trace[Used] = 0;
    }
}

static void Check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s (trace %s)\n", what, Trace);
        Failures++;
    }
}

#define IoCompleteRequest TestCompleteRequest
#define ObDereferenceObject TestDereferenceObject
#define KeGetCurrentThread TestCurrentThread
#define KeInitializeDpc TestInitializeDpc
#define KeInitializeTimer TestInitializeTimer
#define KeInitializeEvent TestInitializeEvent
#define KeSetPriorityThread TestSetPriority
#define KeSetTimer TestSetTimer
#define KeCancelTimer TestCancelTimer
#define KeWaitForSingleObject TestWait
#define KeSetEvent TestSetEvent
#define RtlInitUnicodeString TestInitUnicodeString
#define ZwClose TestClose

static VOID NTAPI TestCompleteRequest(PIRP irp, CCHAR boost)
{ (void)irp; (void)boost; Completions++; }
static LONG NTAPI TestDereferenceObject(PVOID obj)
{ (void)obj; return 0; }
static PKTHREAD NTAPI TestCurrentThread(void)
{ return NULL; }
static VOID NTAPI TestInitializeDpc(PKDPC dpc, PKDEFERRED_ROUTINE routine, PVOID ctx)
{ (void)dpc; (void)ctx; Poll = routine; }
static VOID NTAPI TestInitializeTimer(PKTIMER timer)
{ (void)timer; }
static VOID NTAPI TestInitializeEvent(PKEVENT event, EVENT_TYPE type, BOOLEAN state)
{ (void)event; (void)type; (void)state; }
static KPRIORITY NTAPI TestSetPriority(PKTHREAD thread, KPRIORITY priority)
{ (void)thread; return priority; }
static BOOLEAN NTAPI TestSetTimer(PKTIMER timer, LARGE_INTEGER due, PKDPC dpc)
{
    (void)timer;
    (void)dpc;
    Check(due.LowPart == (ULONG)-80000 && due.HighPart == -1, "8 ms poll interval");
    Mark('T');
    return FALSE;
}
static BOOLEAN NTAPI TestCancelTimer(PKTIMER timer)
{ (void)timer; Mark('C'); return TRUE; }

static NTSTATUS NTAPI TestWait(PVOID obj, KWAIT_REASON reason, KPROCESSOR_MODE mode,
                              BOOLEAN alertable, PLARGE_INTEGER timeout);
static LONG NTAPI TestSetEvent(PKEVENT event, KPRIORITY increment, BOOLEAN wait)
{ (void)event; (void)increment; (void)wait; Mark('D'); return 0; }
static VOID NTAPI TestInitUnicodeString(PUNICODE_STRING dst, PCWSTR text)
{ dst->Buffer = (PWSTR)text; }
static NTSTATUS NTAPI TestClose(HANDLE thread)
{ (void)thread; return STATUS_SUCCESS; }

#include "../ntmain.c"

static NTSTATUS NTAPI TestWait(PVOID obj, KWAIT_REASON reason, KPROCESSOR_MODE mode,
                              BOOLEAN alertable, PLARGE_INTEGER timeout)
{
    (void)reason;
    (void)mode;
    (void)alertable;
    if (obj == &NtWorkerEvent && ++Waits == 3) {
        Stopping = 1;
    }
    if (obj == &WorkerDone) {
        Check(timeout == NULL, "shutdown joins the worker");
        Mark('J');
    }
    return STATUS_SUCCESS;
}

ULONG UsbDebugLevel;
#ifndef TEST_BOOT_IMAGE
ULONG UsbPollWantMs;
#endif
KEVENT NtWorkerEvent;
PKTHREAD NtWorkerThread;

void NtOsInit(PUNICODE_STRING path, const WCHAR *service)
{
    (void)path;
#ifdef TEST_BOOT_IMAGE
    Check(wcscmp(service, ServiceName) == 0, "Parameters service name");
#else
    Check(wcscmp(service, L"fixture") == 0, "Parameters service name");
#endif
}
void NtKernelInit(PDRIVER_OBJECT drv)
{ (void)drv; }
PVOID NtKernelExport(const char *name)
{ (void)name; return NULL; }
ULONG OsGetConfig(const char *name, ULONG fallback)
{
#ifdef TEST_BOOT_IMAGE
    if (strcmp(name, "BootWaitMs") == 0) return 0;
    if (strcmp(name, "PciReloc") == 0 && RelocSetting != (ULONG)-1) return RelocSetting;
#else
    (void)name;
#endif
    return fallback;
}
void UsbLog(ULONG level, const char *format, ...)
{ (void)level; (void)format; }
ULONG OsTimeMs(void)
{ return Now; }
void OsSleepMs(ULONG ms)
{ Now += ms; }
void OsWakeWorker(void)
{ Mark('W'); }
LONG NtAtomicSwap(LONG volatile *value, LONG next)
{ LONG old = *value; *value = next; return old; }

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE thread, ULONG access, POBJECT_ATTRIBUTES attrs,
                                   HANDLE process, PCLIENT_ID client, PKSTART_ROUTINE routine, PVOID ctx)
{
    (void)access; (void)attrs; (void)process; (void)client; (void)ctx;
    *thread = (HANDLE)1;
    Worker = routine;
    Mark('K');
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS status)
{ return status; }

NTSTATUS IoCreateDevice(PDRIVER_OBJECT drv, ULONG size, PUNICODE_STRING name,
                        DEVICE_TYPE type, ULONG flags, BOOLEAN exclusive, PDEVICE_OBJECT *device)
{
    (void)drv; (void)size; (void)type; (void)flags; (void)exclusive;
#ifdef TEST_BOOT_IMAGE
    Check(name == NULL, "anonymous shutdown device");
#else
    Check(name != NULL && wcscmp(name->Buffer, L"\\Device\\Fixture") == 0, "control device name");
#endif
    Control.DeviceExtension = &Extension;
    *device = &Control;
    return STATUS_SUCCESS;
}

NTSTATUS IoRegisterShutdownNotification(PDEVICE_OBJECT device)
{ (void)device; Mark('R'); return STATUS_SUCCESS; }
VOID IoDeleteDevice(PDEVICE_OBJECT device)
{ (void)device; }
NTSTATUS ObReferenceObjectByHandle(HANDLE handle, ACCESS_MASK access, POBJECT_TYPE type,
                                  KPROCESSOR_MODE mode, PVOID *object, POBJECT_HANDLE_INFORMATION info)
{
    (void)handle; (void)access; (void)type; (void)mode; (void)object; (void)info;
    return STATUS_UNSUCCESSFUL;
}

static DRIVER_OBJECT Driver;
#ifndef TEST_BOOT_IMAGE
static void Init(PDRIVER_OBJECT drv)
{ Check(drv == &Driver, "init driver argument"); Mark('I'); }
static void Service(BOOLEAN boot)
{ Mark((char)(boot ? 'B' : 'S')); }
static void Suspend(void)
{ Mark('Z'); }
static void Resume(void)
{ Mark('U'); }
static void Shutdown(void)
{ Mark('X'); }

#ifdef TEST_NULL_POLL
#define POLL_ENTRY NULL
#define POLL_TRACE "T"
#else
static void PollImage(void)
{ Mark('P'); }
#define POLL_ENTRY PollImage
#define POLL_TRACE "PT"
#endif

/* Deliberately accept every call so the test exercises the host's filter. */
static NTSTATUS ControlIoctl(PIRP irp)
{
    irp->IoStatus.Information = 1;
    return Complete(irp, STATUS_SUCCESS);
}

#ifdef TEST_MIXED_IMAGE
static NTSTATUS InputIoctl(PDEVICE_OBJECT dev, PIRP irp)
{
    NT_EXT *ext = dev->DeviceExtension;
    ULONG code = IoGetCurrentIrpStackLocation(irp)->Parameters.DeviceIoControl.IoControlCode;

    if ((ext->Kind == EXT_KBD && code == IOCTL_INTERNAL_KEYBOARD_CONNECT) ||
        (ext->Kind == EXT_MOUSE && code == IOCTL_INTERNAL_MOUSE_CONNECT)) {
        return Complete(irp, STATUS_SUCCESS);
    }
    return Complete(irp, STATUS_INVALID_DEVICE_REQUEST);
}
#endif

const PLAT_IMAGE PlatImage = {
    "fixture", "0", L"fixture", L"\\Device\\Fixture", NULL,
    Init, Service, POLL_ENTRY, Suspend, Resume, Shutdown,
#ifdef TEST_MIXED_IMAGE
    InputIoctl, ControlIoctl
#else
    NULL, ControlIoctl
#endif
};

static void CheckControl(UCHAR major, KPROCESSOR_MODE mode, ULONG code,
                         NTSTATUS expected, ULONG information, const char *what)
{
    IRP irp;
    IO_STACK_LOCATION stack;
    NTSTATUS status;
    int before = Completions;

    memset(&irp, 0, sizeof(irp));
    memset(&stack, 0, sizeof(stack));
    irp.Tail.Overlay.CurrentStackLocation = &stack;
    irp.RequestorMode = mode;
    irp.IoStatus.Information = 2;
    stack.MajorFunction = major;
    stack.Parameters.DeviceIoControl.IoControlCode = code;
    status = Driver.MajorFunction[major](&Control, &irp);
    Check(status == expected && irp.IoStatus.Status == expected &&
          irp.IoStatus.Information == information && Completions == before + 1, what);
}

static void TestControlAccess(void)
{
    CheckControl(IRP_MJ_CREATE, UserMode, 0, STATUS_ACCESS_DENIED, 0,
                 "user create on named control device is denied");
    CheckControl(IRP_MJ_CREATE, KernelMode, 0, STATUS_SUCCESS, 0,
                 "kernel create on named control device succeeds");
    CheckControl(IRP_MJ_CLOSE, UserMode, 0, STATUS_SUCCESS, 0,
                 "close on named control device succeeds");
    CheckControl(IRP_MJ_DEVICE_CONTROL, UserMode, IOCTL_PLAT_PAD_QUERY,
                 STATUS_ACCESS_DENIED, 0, "user device control is denied");
    CheckControl(IRP_MJ_INTERNAL_DEVICE_CONTROL, UserMode, IOCTL_PLAT_PAD_QUERY,
                 STATUS_ACCESS_DENIED, 0, "user internal pad query is denied");
    CheckControl(IRP_MJ_INTERNAL_DEVICE_CONTROL, KernelMode, IOCTL_PLAT_PAD_QUERY,
                 STATUS_SUCCESS, 1, "kernel internal pad query reaches the image handler");
    CheckControl(IRP_MJ_INTERNAL_DEVICE_CONTROL, KernelMode, 0,
                 STATUS_INVALID_DEVICE_REQUEST, 0, "unknown kernel IOCTL is rejected");
    CheckControl(IRP_MJ_DEVICE_CONTROL, KernelMode, IOCTL_PLAT_PAD_QUERY,
                 STATUS_INVALID_DEVICE_REQUEST, 0, "kernel pad query requires internal device control");
    CheckControl(IRP_MJ_INTERNAL_DEVICE_CONTROL, KernelMode, IOCTL_PLAT_I2C_QUERY,
                 STATUS_SUCCESS, 1, "internal kernel I2C query reaches the image handler");
    CheckControl(IRP_MJ_INTERNAL_DEVICE_CONTROL, UserMode, IOCTL_PLAT_I2C_QUERY,
                 STATUS_ACCESS_DENIED, 0, "user internal I2C query is denied");
    CheckControl(IRP_MJ_DEVICE_CONTROL, KernelMode, IOCTL_PLAT_I2C_QUERY,
                 STATUS_INVALID_DEVICE_REQUEST, 0, "kernel I2C query requires internal device control");
}

static void TestPortDispatch(void)
{
    DEVICE_OBJECT port = { 0 };
    NT_EXT ext = { 0 };
    IO_STACK_LOCATION stack = { 0 };
    IRP irp = { 0 };
    int before = Completions;

    port.DeviceExtension = &ext;
    irp.Tail.Overlay.CurrentStackLocation = &stack;
    stack.MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
#ifdef TEST_MIXED_IMAGE
    ext.Kind = EXT_KBD;
    stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_KEYBOARD_CONNECT;
    Check(Driver.MajorFunction[stack.MajorFunction](&port, &irp) == STATUS_SUCCESS &&
          irp.IoStatus.Status == STATUS_SUCCESS && Completions == before + 1 &&
          !(stack.Control & SL_PENDING_RETURNED), "keyboard connect reaches the input handler");
    ext.Kind = EXT_MOUSE;
    stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_MOUSE_CONNECT;
    Check(Driver.MajorFunction[stack.MajorFunction](&port, &irp) == STATUS_SUCCESS &&
          irp.IoStatus.Status == STATUS_SUCCESS && Completions == before + 2 &&
          !(stack.Control & SL_PENDING_RETURNED), "mouse connect reaches the input handler");
#else
    ext.Kind = EXT_KBD;
    Check(Driver.MajorFunction[stack.MajorFunction](&port, &irp) == STATUS_INVALID_DEVICE_REQUEST &&
          irp.IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST && Completions == before + 1 &&
          !(stack.Control & SL_PENDING_RETURNED), "NULL input dispatcher is skipped");
#endif
}

int __cdecl main(void)
{
    IRP irp;
    UNICODE_STRING path = { 0 };

    memset(&irp, 0, sizeof(irp));
    Check(DriverEntry(&Driver, &path) == STATUS_SUCCESS, "DriverEntry succeeds");
    Check(strcmp(Trace, "KRITBBBBBBBBBBBBBBBB") == 0, "worker creation, registration, init, timer and boot service");
    TestControlAccess();
    TestPortDispatch();
    Used = 0;
    Poll(NULL, NULL, NULL, NULL);
    Check(strcmp(Trace, POLL_TRACE) == 0, "optional poll precedes timer rearm");
    NtImageSuspend();
    NtImageResume();
    Worker(NULL);
    Check(strcmp(Trace, POLL_TRACE "ZUSSD") == 0, "suspend, resume and worker service before worker exits");
    Stopping = 0;
    Check(Driver.MajorFunction[IRP_MJ_SHUTDOWN](&Control, &irp) == STATUS_SUCCESS, "shutdown IRP");
    Check(strcmp(Trace, POLL_TRACE "ZUSSDCWJX") == 0, "cancel timer and join worker before module shutdown");
    Driver.MajorFunction[IRP_MJ_SHUTDOWN](&Control, &irp);
    Check(strcmp(Trace, POLL_TRACE "ZUSSDCWJX") == 0, "shutdown runs once");
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
#endif
