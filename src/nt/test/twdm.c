/* Real WDM dispatch with deterministic lower stacks and worker scheduling. */
#define RDC_SET_IMAGE TEST_WDM_IMAGE
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "../wdm/wdm.h"
#include "rdcpinch.h"
#include "platsmb.h"

#ifndef RTL_NUMBER_OF
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#endif

#ifndef OBJ_KERNEL_HANDLE
#define OBJ_KERNEL_HANDLE 0x00000200L
#endif

static int Checks, Failures;
static ULONG Now, Inventory, Inits, Passes, Suspends, Resumes, Shutdowns;
static ULONG DeviceSuspends, DeviceResumes, StopCalls, Completions, LowerPnp, LowerCalls;
static KIRQL Irql;
static BOOLEAN InMouseTeardown;
static PDEVICE_OBJECT HeldMouseWorkDevice;
static PKMUTEX WdmMutex;
static unsigned WdmMutexDepth;
static ULONG SmbSetting = 1;
static BOOLEAN LowerFails, UseSmb, UsePs2, LowerD0, TestFch;
static BOOLEAN UseI2c, UseHidi, HidShutdownTest;
static BOOLEAN CreateFails, AttachFails, AllocFails, PropertyFails;
static ULONG NextPower, RemoveWaits, PowerStates, Disconnects, LiveDevices;
static ULONG LowerD3, LowerSystemPower, PowerRequests;
static PDEVICE_OBJECT PowerPdo, PowerPort, PowerFilter;
static ULONG FilterPowerCalls;
static PIO_REMOVE_LOCK TrackedRemoveLock;
static ULONG TrackedRemoveCount, PinchPowerTouches;
static BOOLEAN RejectRemoveLock, PinchDeviceSleep, PinchSystemSleep;
static NTSTATUS PinchPowerResult;
static BOOLEAN FailBelowPinch;
static PIRP LatePinchIrp;
static PDEVICE_OBJECT LatePinchDevice;
static const WDM_ROLE *SmbTestRole(PDEVICE_OBJECT Pdo);
static PDEVICE_OBJECT Fdos[8];
static ULONG NumFdos, LastExtensionBytes;
static DRIVER_OBJECT DriverObject;
static DRIVER_EXTENSION Extension;
static PDRIVER_DISPATCH *Dispatch = DriverObject.MajorFunction;
static WDM_ROLE FixtureRoles[2];
static const WDM_ROLE *ImageRoles;
static ULONG Starts;
static const WCHAR *SkewFilters;
static ULONG SkewFilterBytes, SkewFilterType;
static PDEVICE_OBJECT SkewMouse;
static BOOLEAN PlatNtPresent, PlatNtLoaded;
static DRIVER_OBJECT SkewDriver;
static FILE_OBJECT SkewFile;
static ULONG SkewKeys;
#define SKEW_INSTANCE_KEY ((HANDLE)8)
#define SKEW_PARAMETERS_KEY ((HANDLE)9)
#define SKEW_ENUM_KEY ((HANDLE)10)
#define SKEW_DEVICE_KEY ((HANDLE)11)
#define SKEW_SIBLING_KEY ((HANDLE)12)
static const WCHAR SkewDeviceId[] = L"ACPI\\PNP0F13";
static const WCHAR SkewInstance[] = L"4&12345678&0";
static const WCHAR SkewSibling[] = L"4&12345678&1";
static const WCHAR SkewDriverKey[] = L"{4d36e96f-e325-11ce-bfc1-08002be10318}\\0001";
static const WCHAR SkewSiblingDriverKey[] = L"{4d36e96f-e325-11ce-bfc1-08002be10318}\\0002";
static DEVICE_OBJECT SkewSiblingPdo, SkewTop;
static PVOID SkewIdBuffer;
static ULONG SkewIrps;
static PCM_RESOURCE_LIST Given;

static void Check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        Failures++;
        printf("FAIL %s\n", what);
        fflush(stdout);
    }
}

#undef IoCallDriver
#undef IoCompleteRequest
#undef KeRaiseIrql
#undef KeLowerIrql
#define IoCallDriver FakeCall
#define PoCallDriver FakeCall
#define IoCompleteRequest FakeComplete
#define KeRaiseIrql FakeRaise
#define KeLowerIrql FakeLower
#define KeSetEvent FakeSetEvent
#define KeInitializeEvent FakeInitializeEvent
#define KeWaitForSingleObject FakeWait
#define KeInitializeMutex FakeInitializeMutex
#define KeReleaseMutex FakeReleaseMutex
#define KeGetCurrentThread FakeCurrentThread
#define RtlInitUnicodeString FakeInitString
#define IoCreateDevice FakeCreateDevice
#define IoAttachDeviceToDeviceStack FakeAttach
#define IoDetachDevice FakeDetach
#define IoDeleteDevice FakeDelete
#define IoInitializeRemoveLockEx FakeInitRemove
#define IoAcquireRemoveLockEx FakeAcquireRemove
#define IoReleaseRemoveLockEx FakeReleaseRemove
#define IoReleaseRemoveLockAndWaitEx FakeRemoveWait
#define IoRegisterShutdownNotification FakeRegisterShutdown
#define IoUnregisterShutdownNotification FakeUnregisterShutdown
#define PsCreateSystemThread FakeCreateThread
#define PsTerminateSystemThread FakeTerminateThread
#define ZwWaitForSingleObject FakeWaitHandle
#define ZwClose FakeClose
#define IoAllocateWorkItem FakeAllocWork
#define IoFreeWorkItem FakeFreeWork
#define IoQueueWorkItem FakeQueueWork
#define PoStartNextPowerIrp FakeNextPower
#define PoSetPowerState FakePowerState
#define PoRequestPowerIrp FakeRequestPower
#define KeInitializeTimerEx FakeInitTimer
#define KeWaitForMultipleObjects FakeWaitObjects
#define KeSetTimer FakeSetTimer
#define ExQueueWorkItem FakeQueueSystemWork

static VOID FakeInitString(PUNICODE_STRING Dst, PCWSTR Src);
static NTSTATUS FakeProviderQuery(PIRP Irp, PIO_STACK_LOCATION Next);
static NTSTATUS FakeCall(PDEVICE_OBJECT Dev, PIRP Irp);
static NTSTATUS FakeRequestPower(PDEVICE_OBJECT Dev, UCHAR Minor, POWER_STATE State,
                                 PREQUEST_POWER_COMPLETE Done, PVOID Ctx, PIRP *Irp);
static VOID FakeNextPower(PIRP Irp) { (void)Irp; NextPower++; }
static VOID FakePowerState(PDEVICE_OBJECT Dev, POWER_STATE_TYPE Type, POWER_STATE State)
{ (void)Dev; (void)Type; (void)State; PowerStates++; }
static VOID FakeComplete(PIRP Irp, CCHAR Boost)
{ (void)Irp; (void)Boost; Completions++; }
static VOID FakeRaise(KIRQL New, PKIRQL Old) { *Old = Irql; Irql = New; }
static ULONG TimersSet, SystemWork, RemovalLogs, RestoreErrors, SelectorErrors;
static KEVENT SmbGate;
static BOOLEAN SmbGateHeld, WdmLockHeld, InSmbWork;
static KMUTEX Lock;
static PDEVICE_OBJECT ClaimWorkDevice, DiscoveryDevice, RetryReference;
static PKTIMER RetryTimer;
static BOOLEAN RetrySignaled;
static PIO_WORKITEM_ROUTINE ClaimWorkRoutine;
static PVOID ClaimWorkContext;
static BOOLEAN ClaimDeletePending;
static VOID FakeInitTimer(PKTIMER Timer, TIMER_TYPE Type)
{
    Check(Type == SynchronizationTimer, "retry timer consumes one signal");
    RetryTimer = Timer;
    RetrySignaled = FALSE;
}
static BOOLEAN FakeSetTimer(PKTIMER Timer, LARGE_INTEGER Due, PKDPC Dpc)
{
    Check(Timer == RetryTimer && Due.QuadPart == -10000000 && !Dpc,
          "arms the one-second retry timer without a DPC");
    TimersSet++;
    return FALSE;
}
static NTSTATUS FakeWaitObjects(ULONG Count, PVOID *Objects, WAIT_TYPE Type,
                                KWAIT_REASON Reason, KPROCESSOR_MODE Mode,
                                BOOLEAN Alertable, PLARGE_INTEGER Timeout,
                                PKWAIT_BLOCK Blocks)
{
    (void)Reason; (void)Mode; (void)Timeout; (void)Blocks;
    Check(Count == 2 && Objects[0] == RetryTimer && Type == WaitAny &&
          !Alertable && !WdmLockHeld && !SmbGateHeld,
          "image thread waits on the retry timer outside both locks");
    if (!RetrySignaled) return STATUS_WAIT_1;
    RetrySignaled = FALSE;
    return STATUS_WAIT_0;
}
static PWORK_QUEUE_ITEM QueuedWork;
static VOID FakeQueueSystemWork(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Queue)
{
    (void)Queue;
    Check(QueuedWork == NULL && ClaimWorkRoutine == NULL, "queues one SMBus worker");
    SystemWork++;
    QueuedWork = Item;
}
static VOID FakeLower(KIRQL Old) { Irql = Old; }
static LONG FakeSetEvent(PKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    (void)Increment; (void)Wait;
    if (Event == &SmbGate) {
        Check(SmbGateHeld, "releases the acquired SMBus gate");
        SmbGateHeld = FALSE;
    }
    return 0;
}
static VOID FakeInitializeEvent(PKEVENT Event, EVENT_TYPE Type, BOOLEAN State)
{ (void)Event; (void)Type; (void)State; }
static NTSTATUS FakeWait(PVOID O, KWAIT_REASON R, KPROCESSOR_MODE M, BOOLEAN A, PLARGE_INTEGER T)
{
    Check(!InMouseTeardown || O == WdmMutex || O == &SmbGate, "PnP teardown does not wait for mouse discovery");
    if (O == WdmMutex) WdmMutexDepth++;
    if (LatePinchIrp != NULL && O != WdmMutex) {
        PIRP irp = LatePinchIrp;
        PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(irp);

        Check(O == next->Context, "pinch host waits for the lower completion");
        LatePinchIrp = NULL;
        irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
        next->CompletionRoutine(LatePinchDevice, irp, next->Context);
    }
    (void)R; (void)M; (void)A; (void)T;
    if (O == &SmbGate) {
        Check(!SmbGateHeld, "acquires the available SMBus gate");
        SmbGateHeld = TRUE;
    }
    if (O == &Lock) {
        Check(!WdmLockHeld, "acquires the available WDM mutex");
        WdmLockHeld = TRUE;
    }
    Check(Irql <= APC_LEVEL, "waits run below DISPATCH_LEVEL");
    return STATUS_SUCCESS;
}
static VOID FakeInitializeMutex(PKMUTEX Mutex, ULONG Level)
{ WdmMutex = Mutex; (void)Level; }
static LONG FakeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    if (Mutex == WdmMutex) WdmMutexDepth--;
    (void)Wait;
    Check(Mutex == &Lock && WdmLockHeld, "releases the acquired WDM mutex");
    WdmLockHeld = FALSE;
    return 0;
}
static PKTHREAD FakeCurrentThread(void) { return NULL; }

static NTSTATUS FakeCreateDevice(PDRIVER_OBJECT Drv, ULONG Bytes, PUNICODE_STRING Name, DEVICE_TYPE Type,
                                 ULONG Flags, BOOLEAN Exclusive, PDEVICE_OBJECT *Dev)
{
    (void)Name;
    (void)Exclusive;
    if (CreateFails)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Dev = (PDEVICE_OBJECT)calloc(1, sizeof(**Dev));
    (*Dev)->DeviceExtension = calloc(1, Bytes);
    LastExtensionBytes = Bytes;
    (*Dev)->DriverObject = Drv;
    (*Dev)->DeviceType = Type;
    (*Dev)->Characteristics = Flags;
    (*Dev)->StackSize = 1;
    (*Dev)->Flags = DO_DEVICE_INITIALIZING;
    Fdos[NumFdos++] = *Dev;
    LiveDevices++;
    return STATUS_SUCCESS;
}

static PDEVICE_OBJECT FakeAttach(PDEVICE_OBJECT Fdo, PDEVICE_OBJECT Pdo)
{
    if (AttachFails) return NULL;
    while (Pdo->AttachedDevice != NULL) Pdo = Pdo->AttachedDevice;
    Fdo->StackSize = (CCHAR)(Pdo->StackSize + 1);
    Pdo->AttachedDevice = Fdo;
    return Pdo;
}
static VOID FakeDetach(PDEVICE_OBJECT Dev) { Dev->AttachedDevice = NULL; }
static VOID FakeDelete(PDEVICE_OBJECT Dev)
{
    ULONG i;

    if (Dev == ClaimWorkDevice || Dev == DiscoveryDevice || Dev == RetryReference) {
        ClaimDeletePending = TRUE;
        return;
    }
    for (i = 0; i < NumFdos; i++) {
        if (Fdos[i] == Dev) {
            Fdos[i] = NULL;
            break;
        }
    }
    LiveDevices--;
    free(Dev->DeviceExtension);
    if (Dev == HeldMouseWorkDevice)
        Dev->DeviceExtension = (PVOID)1;
    else
        free(Dev);
}
static VOID FakeInitRemove(PIO_REMOVE_LOCK L, ULONG T, ULONG M, ULONG W, ULONG Bytes)
{ (void)L; (void)T; (void)M; (void)W; (void)Bytes; }
static NTSTATUS FakeAcquireRemove(PIO_REMOVE_LOCK L, PVOID Tag, PCSTR File, ULONG Line, ULONG Bytes)
{
    (void)Tag; (void)File; (void)Line; (void)Bytes;
    if (L == TrackedRemoveLock) {
        if (RejectRemoveLock) return STATUS_DELETE_PENDING;
        TrackedRemoveCount++;
    }
    return STATUS_SUCCESS;
}
static VOID FakeReleaseRemove(PIO_REMOVE_LOCK L, PVOID Tag, ULONG Bytes)
{
    (void)Tag; (void)Bytes;
    if (L == TrackedRemoveLock) TrackedRemoveCount--;
}
static VOID FakeRemoveWait(PIO_REMOVE_LOCK L, PVOID Tag, ULONG Bytes)
{ (void)L; (void)Tag; (void)Bytes; RemoveWaits++; }
static NTSTATUS FakeRegisterShutdown(PDEVICE_OBJECT Dev)
{ (void)Dev; return STATUS_SUCCESS; }
static VOID FakeUnregisterShutdown(PDEVICE_OBJECT Dev) { (void)Dev; }
static NTSTATUS FakeCreateThread(PHANDLE H, ACCESS_MASK Access, POBJECT_ATTRIBUTES Oa, HANDLE Process,
                                 PCLIENT_ID Id, PKSTART_ROUTINE Fn, PVOID Ctx)
{
    (void)H; (void)Access; (void)Oa; (void)Process; (void)Id; (void)Fn; (void)Ctx;
    return STATUS_SUCCESS;
}
static VOID FakeTerminateThread(NTSTATUS St) { (void)St; }
NTSTATUS FakeWaitHandle(HANDLE H, BOOLEAN A, PLARGE_INTEGER T)
{ (void)H; (void)A; (void)T; return STATUS_SUCCESS; }
static NTSTATUS FakeClose(HANDLE H)
{
    if (H == SKEW_INSTANCE_KEY || H == SKEW_PARAMETERS_KEY || H == SKEW_ENUM_KEY ||
        H == SKEW_DEVICE_KEY || H == SKEW_SIBLING_KEY)
        SkewKeys--;
    return STATUS_SUCCESS;
}
static PIO_WORKITEM FakeAllocWork(PDEVICE_OBJECT D) { return (PIO_WORKITEM)D; }
static VOID FakeFreeWork(PIO_WORKITEM W) { (void)W; }
static VOID FakeQueueWork(PIO_WORKITEM W, PIO_WORKITEM_ROUTINE Fn, WORK_QUEUE_TYPE Q, PVOID Ctx)
{ (void)Q; Fn((PDEVICE_OBJECT)W, Ctx); }

static const PLAT_IMAGE *SelectedImage;
extern const WCHAR *const SmbEnumerators[];
#define PlatImage (*SelectedImage)
#define WdmRoles ImageRoles
#define DriverEntry PlatDriverEntry
#include "../wdm/wdmmain.c"
#undef DriverEntry
NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT Drv, PUNICODE_STRING Path);
#undef WdmRoles
#undef PlatImage

static BOOLEAN RunService(ULONG now)
{
    BOOLEAN poll;

    WdmLock();
    poll = Service(now);
    WdmUnlock();
    return poll;
}

static NTSTATUS FakeCall(PDEVICE_OBJECT Dev, PIRP Irp)
{
    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(Irp);
    PIO_STACK_LOCATION current = IoGetCurrentIrpStackLocation(Irp);
    PIO_COMPLETION_ROUTINE completion = next->CompletionRoutine;
    NTSTATUS st = LowerFails ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;

    if (PowerFilter != NULL && Dev == PowerFilter && current->MajorFunction == IRP_MJ_POWER) {
        FilterPowerCalls++;
        Dev = PowerPdo;
    }

    if (Dev == PowerPdo && current->MajorFunction == IRP_MJ_POWER && FailBelowPinch) {
        Check(completion != NULL, "pinch pending failure has host completion");
        LatePinchIrp = Irp;
        LatePinchDevice = Dev;
        return STATUS_PENDING;
    }

    if (Dev == PowerPdo && current->MajorFunction == IRP_MJ_POWER) {
        Check(TrackedRemoveCount > 0, "pinch host holds the remove lock while forwarding power");
        if (!((WDM_EXT *)PowerPort->DeviceExtension)->Gone)
            Check(current->Parameters.Power.Type == SystemPowerState ? PinchSystemSleep : PinchDeviceSleep,
                  "pinch remains blocked while power reaches its PDO");
        next->DeviceObject = Dev;
        Irp->Tail.Overlay.CurrentStackLocation = next;
        Irp->CurrentLocation--;
        st = Dispatch[IRP_MJ_POWER](Dev, Irp);
        Irp->CurrentLocation++;
        Irp->Tail.Overlay.CurrentStackLocation = current;
        PinchPowerResult = st;
        if (completion != NULL)
            completion(Dev, Irp, next->Context);
        return st;
    }

    LowerCalls++;
    if (current->MajorFunction == IRP_MJ_PNP) {
        LowerPnp++;
        if (current->MinorFunction == IRP_MN_QUERY_ID) {
            Check(Dev == &SkewTop && Irql == PASSIVE_LEVEL && Irp->RequestorMode == KernelMode &&
                  Irp->IoStatus.Status == STATUS_NOT_SUPPORTED &&
                  current->Parameters.QueryId.IdType == BusQueryDeviceID,
                  "query the device ID at PASSIVE_LEVEL through the mouse stack");
            if (NT_SUCCESS(st)) {
                PVOID id = malloc(sizeof(SkewDeviceId));

                memcpy(id, SkewDeviceId, sizeof(SkewDeviceId));
                Irp->IoStatus.Information = (ULONG_PTR)id;
                Check(SkewIdBuffer == NULL, "previous mouse ID was freed");
                SkewIdBuffer = id;
            }
        }
        if (UseHidi && current->MinorFunction == IRP_MN_QUERY_INTERFACE)
            st = FakeProviderQuery(Irp, next);
    }
    if (current->MajorFunction == IRP_MJ_POWER &&
        current->Parameters.Power.Type == SystemPowerState)
        LowerSystemPower++;
    if (current->MajorFunction == IRP_MJ_POWER &&
        current->Parameters.Power.Type == DevicePowerState &&
        Running && current->MinorFunction == IRP_MN_SET_POWER) {
        if (current->Parameters.Power.State.DeviceState == PowerDeviceD0) {
            LowerD0 = NT_SUCCESS(st);
        } else {
            Check(Paused, "worker paused before lower device powers down");
            LowerD0 = FALSE;
            LowerD3++;
        }
    }
    Irp->IoStatus.Status = st;
    if (completion != NULL)
        completion(Dev, Irp, next->Context);
    return st;
}

static NTSTATUS Send(PDEVICE_OBJECT Dev, UCHAR Major, UCHAR Minor, ULONG PowerType, ULONG State,
                      PCM_RESOURCE_LIST Resources)
{
    IRP irp;
    IO_STACK_LOCATION frames[4];
    CM_RESOURCE_LIST translated;

    memset(&irp, 0, sizeof(irp));
    memset(frames, 0, sizeof(frames));
    irp.Tail.Overlay.CurrentStackLocation = &frames[2];
    irp.CurrentLocation = 3;
    irp.StackCount = 3;
    frames[2].DeviceObject = Dev;
    frames[2].MajorFunction = Major;
    frames[2].MinorFunction = Minor;
    if (Major == IRP_MJ_POWER) {
        frames[2].Parameters.Power.Type = (POWER_STATE_TYPE)PowerType;
        frames[2].Parameters.Power.State.DeviceState = (DEVICE_POWER_STATE)State;
    } else if (Minor == IRP_MN_START_DEVICE) {
        frames[2].Parameters.StartDevice.AllocatedResources = Resources;
        frames[2].Parameters.StartDevice.AllocatedResourcesTranslated = Resources;
        if (UseI2c && Resources != NULL) {
            translated = *Resources;
            translated.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart =
                0xC1000000;
            frames[2].Parameters.StartDevice.AllocatedResourcesTranslated = &translated;
        }
    }
    return Dispatch[Major](Dev, &irp);
}

static NTSTATUS FakeRequestPower(PDEVICE_OBJECT Dev, UCHAR Minor, POWER_STATE State,
                                 PREQUEST_POWER_COMPLETE Done, PVOID Ctx, PIRP *Irp)
{
    IO_STATUS_BLOCK status = { STATUS_SUCCESS };
    ULONG i;

    (void)Irp;
    PowerRequests++;
    for (i = 0; i < NumFdos; i++) {
        WDM_EXT *x = Fdos[i] != NULL ? (WDM_EXT *)Fdos[i]->DeviceExtension : NULL;
        if (x != NULL && x->Pdo == Dev) {
            Send(Fdos[i], IRP_MJ_POWER, Minor, DevicePowerState, State.DeviceState, NULL);
            Done(Dev, Minor, State, Ctx, &status);
            return STATUS_PENDING;
        }
    }
    return STATUS_NO_SUCH_DEVICE;
}

KEVENT NtWorkerEvent;
PKTHREAD NtWorkerThread;
UNICODE_STRING NtRegistryPath;
ULONG UsbDebugLevel;
void NtOsInit(PUNICODE_STRING Path, const WCHAR *Name) { (void)Path; (void)Name; }
static ULONG InvertWheel, TouchpadOff, StickScrollOff, StickSpeedSet;
ULONG OsGetConfig(const char *Name, ULONG Default)
{
    if (!strcmp(Name, "Smbus")) return SmbSetting;
    if (TouchpadOff && !strcmp(Name, "Ps2Touchpad")) return 0;
    return !strcmp(Name, "MouseInvertWheel") ? InvertWheel : Default;
}
BOOLEAN NtMouseInvertWheel(void) { return (BOOLEAN)(InvertWheel != 0); }
static BOOLEAN PinchSetting;
volatile ULONG RdcSetSerial;
ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    if (StickScrollOff && !strcmp(Name, "StickMiddleScroll")) return 0;
    if (StickSpeedSet && !strcmp(Name, "StickSpeed")) return StickSpeedSet;
    return strcmp(Name, "TouchpadPinch") == 0 ? PinchSetting : Default;
}
static PDEVICE_OBJECT ConnectedPinchPort;
static BOOLEAN RejectPinchMake, ChildCtrlDown;
static void RecordPinch(char Event);
void NtInputRetryPinchBreak(PDEVICE_OBJECT Dev) { (void)Dev; }
BOOLEAN NtInputPortPinch(PDEVICE_OBJECT Dev, const USB_KEY_EVENT *Event)
{
    if (Dev == NULL || Dev != ConnectedPinchPort) return FALSE;
    if (Event != NULL) {
        BOOLEAN down = (BOOLEAN)(Event->Flags == KEY_MAKE);
        if (down && (RejectPinchMake || PinchDeviceSleep || PinchSystemSleep)) return FALSE;
        if (ChildCtrlDown != down) RecordPinch((char)(down ? 'M' : 'B'));
        ChildCtrlDown = down;
    }
    return TRUE;
}
static BOOLEAN PinchWasSleeping[2];
static ULONG_PTR PinchPowerRequest[2];

void NtInputPinchPowerStart(PDEVICE_OBJECT Dev, ULONG_PTR Request, BOOLEAN System, BOOLEAN Down)
{
    const USB_KEY_EVENT release = { 0x1D, KEY_BREAK };

    BOOLEAN *sleeping = System ? &PinchSystemSleep : &PinchDeviceSleep;

    if (Dev != ConnectedPinchPort) return;
    PinchPowerTouches++;
    Check(TrackedRemoveCount > 0, "pinch power start holds the port remove lock");
    PinchPowerRequest[System] = Request;
    if (Down) {
        PinchWasSleeping[System] = *sleeping;
        *sleeping = TRUE;
        NtInputPortPinch(Dev, &release);
    }
}

void NtInputPinchPowerDone(PDEVICE_OBJECT Dev, ULONG_PTR Request, BOOLEAN System, BOOLEAN Down,
                           NTSTATUS Status)
{
    BOOLEAN *sleeping = System ? &PinchSystemSleep : &PinchDeviceSleep;

    if (Dev != ConnectedPinchPort || Request != PinchPowerRequest[System]) return;
    Check(TrackedRemoveCount > 0, "pinch power completion holds the port remove lock");
    PinchPowerTouches++;
    PinchPowerRequest[System] = 0;
    if (NT_SUCCESS(Status) && !Down) *sleeping = FALSE;
    if (!NT_SUCCESS(Status) && Down) *sleeping = PinchWasSleeping[System];
}
void OsWakeWorker(void) {}
ULONG OsTimeMs(void) { return Now; }
void *OsAlloc(ULONG Size) { return AllocFails ? NULL : calloc(1, Size); }
void OsFree(void *Ptr) { free(Ptr); }
static ULONG HistoryLogs;
static unsigned MouseDiscoveryLogs, FunctionDrainLogs;
static char MouseDiscoveryLine[128];
static unsigned HeldLogs;
void UsbLog(ULONG Level, const char *Fmt, ...)
{
    if (Level == LOG_ERR && strstr(Fmt, "keyboard controller is not free")) HeldLogs++;
    if (strstr(Fmt, "mouse discovery:")) {
        va_list args;

        va_start(args, Fmt);
        _vsnprintf(MouseDiscoveryLine, sizeof(MouseDiscoveryLine), Fmt, args);
        va_end(args);
        Check(Level == LOG_INFO && Irql == PASSIVE_LEVEL, "mouse IDs log is passive at level 1");
        MouseDiscoveryLogs++;
    }
    if (strstr(Fmt, "function removal: mouse ID work finished")) {
        Check(Level == LOG_INFO && Irql == PASSIVE_LEVEL, "mouse IDs drain log is passive at level 1");
        FunctionDrainLogs++;
    }
    if (Level == LOG_DBG && strstr(Fmt, "hook bytes")) HistoryLogs++;
    if (strstr(Fmt, "I/O range is not reserved; restart Windows to use it")) RemovalLogs++;
    if (strstr(Fmt, "claim could not be restored")) RestoreErrors++;
    if (Level == LOG_ERR && strstr(Fmt, "neither PM selector path is usable")) SelectorErrors++;
}
void NtInputInitPort(PDEVICE_OBJECT Dev, NT_PORT_STATE *Port)
{ ((NT_EXT *)Dev->DeviceExtension)->InputPort = Port; }
void NtInputDisconnect(ULONG Kind, PDEVICE_OBJECT Dev)
{
    const USB_KEY_EVENT release = { 0x1D, KEY_BREAK };

    if (Kind == EXT_KBD && Dev == ConnectedPinchPort)
        NtInputPortPinch(Dev, &release);
    Disconnects++;
}
void NtInputEnable(ULONG Kind, BOOLEAN Enable, PDEVICE_OBJECT Dev)
{ (void)Kind; (void)Enable; (void)Dev; }

NTSTATUS RegistryPdoRole(PDEVICE_OBJECT Pdo, const WDM_ROLE **Matched);

ULONG WdmCandidateCount(void)
{
    return Inventory;
}
NTSTATUS WdmPdoRole(PDEVICE_OBJECT Pdo, const WDM_ROLE **Matched)
{
    if (UsePs2 || UseI2c || UseHidi)
        return RegistryPdoRole(Pdo, Matched);
    *Matched = UseSmb ? SmbTestRole(Pdo) : (Pdo->DeviceType == FILE_DEVICE_MOUSE ? FixtureRoles : NULL);
    return *Matched != NULL ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE;
}


#undef ExAllocatePoolWithTag
#undef ExFreePool
#undef ObDereferenceObject
#undef ObReferenceObject
#define ExAllocatePoolWithTag FakePool
#define ExFreePool FakeFree
#define ObDereferenceObject FakeDeref
#define ObReferenceObject FakeRef
#define IoInvalidateDeviceRelations FakeInvalidate
#define RtlEqualUnicodeString FakeEqualString

static LONG References;
static ULONG Invalidations;

static PVOID FakePool(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{ (void)Type; (void)Tag; return calloc(1, Size); }
static VOID FakeFree(PVOID P)
{
    if (P == SkewIdBuffer) SkewIdBuffer = NULL;
    free(P);
}
static VOID FakeRef(PVOID Object) { (void)Object; References++; }
static VOID FakeDeref(PVOID Object)
{
    References--;
    if (Object == DiscoveryDevice || Object == RetryReference) {
        if (Object == DiscoveryDevice) DiscoveryDevice = NULL;
        if (Object == RetryReference) {
            Check(!SmbGateHeld, "releases the retry reference outside the SMBus gate");
            RetryReference = NULL;
        }
        if (ClaimDeletePending && Object != ClaimWorkDevice && Object != RetryReference) {
            ClaimDeletePending = FALSE;
            FakeDelete(Object);
        }
    }
}
static VOID FakeInvalidate(PDEVICE_OBJECT Dev, DEVICE_RELATION_TYPE Type)
{ (void)Dev; Check(Type == BusRelations, "bus invalidates its child relations"); Invalidations++; }
static VOID FakeInitString(PUNICODE_STRING Dst, PCWSTR Src)
{
    Dst->Buffer = (PWSTR)Src;
    Dst->Length = (USHORT)(2 * wcslen(Src));
    Dst->MaximumLength = (USHORT)(Dst->Length + 2);
}
static BOOLEAN FakeEqualString(PUNICODE_STRING A, PUNICODE_STRING B, BOOLEAN IgnoreCase)
{
    ULONG n = A->Length / sizeof(WCHAR);
    if (A->Length != B->Length)
        return FALSE;
    return (BOOLEAN)((IgnoreCase ? _wcsnicmp(A->Buffer, B->Buffer, n) : wcsncmp(A->Buffer, B->Buffer, n)) == 0);
}

#include "../wdm/wdmbus.c"


#define IoGetDeviceProperty FakeDeviceProperty
#define ZwOpenKey FakeOpenKey
#define ZwEnumerateKey FakeEnumerateKey
#define ZwQueryValueKey FakeQueryValueKey

static const WCHAR MouseIds[] = L"*PNP0F13\0";

static NTSTATUS FakeDeviceProperty(PDEVICE_OBJECT Dev, DEVICE_REGISTRY_PROPERTY Property,
                                   ULONG Size, PVOID Data, PULONG Length)
{
    if (Property == DevicePropertyDriverKeyName) {
        const WCHAR *key;

        if (SkewMouse != NULL && Dev == SkewMouse)
            key = SkewDriverKey;
        else if (Dev == &SkewSiblingPdo)
            key = SkewSiblingDriverKey;
        else
            return STATUS_OBJECT_NAME_NOT_FOUND;
        *Length = (ULONG)((wcslen(key) + 1) * sizeof(WCHAR));
        if (Size < *Length) return STATUS_BUFFER_TOO_SMALL;
        memcpy(Data, key, *Length);
        return STATUS_SUCCESS;
    }
    if ((UseI2c || UseHidi) && Property == DevicePropertyHardwareID) {
        const WCHAR *id = UseI2c ? L"ACPI\\INT33C2" : L"PLATI2C\\HID";

        if (Dev->DriverObject == &DriverObject)
            id = ((WDM_EXT *)Dev->DeviceExtension)->ChildId;
        *Length = (ULONG)((wcslen(id) + 1) * sizeof(WCHAR));
        if (Size < *Length) return STATUS_BUFFER_TOO_SMALL;
        memcpy(Data, id, *Length);
        return STATUS_SUCCESS;
    }
    if (Property == DevicePropertyClassGuid && Dev->DeviceType == FILE_DEVICE_KEYBOARD) {
        static const WCHAR keyboard[] = L"{4D36E96B-E325-11CE-BFC1-08002BE10318}";
        *Length = sizeof(keyboard);
        if (Size < *Length) return STATUS_BUFFER_TOO_SMALL;
        memcpy(Data, keyboard, *Length);
        return STATUS_SUCCESS;
    }
    if (UseSmb && (Property == DevicePropertyBusNumber || Property == DevicePropertyAddress)) {
        *Length = sizeof(ULONG);
        if (Size < *Length) return STATUS_BUFFER_TOO_SMALL;
        *(ULONG *)Data = Property == DevicePropertyBusNumber ? (TestFch ? 0 : 3) : Dev->Characteristics;
        return STATUS_SUCCESS;
    }
    if (Property != DevicePropertyCompatibleIDs || (Dev != NULL && Dev->DeviceType != FILE_DEVICE_MOUSE))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Length = sizeof(MouseIds);
    if (Size < *Length)
        return STATUS_BUFFER_TOO_SMALL;
    if (PropertyFails)
        return STATUS_UNSUCCESSFUL;
    memcpy(Data, MouseIds, *Length);
    return STATUS_SUCCESS;
}

static BOOLEAN KeyNameIs(POBJECT_ATTRIBUTES Attr, const WCHAR *Path)
{
    UNICODE_STRING name;

    FakeInitString(&name, Path);
    return FakeEqualString(Attr->ObjectName, &name, TRUE);
}

static NTSTATUS FakeOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attr)
{
    HANDLE parent = Attr->RootDirectory;
    WCHAR first = Attr->ObjectName->Buffer[0];

    if (Access == KEY_ENUMERATE_SUB_KEYS && parent == NULL &&
        KeyNameIs(Attr, L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum"))
        *Key = SKEW_ENUM_KEY;
    else if (parent == SKEW_ENUM_KEY && KeyNameIs(Attr, SkewDeviceId))
        *Key = SKEW_DEVICE_KEY;
    else if (parent == SKEW_DEVICE_KEY && KeyNameIs(Attr, SkewInstance))
        *Key = SKEW_INSTANCE_KEY;
    else if (parent == SKEW_DEVICE_KEY && KeyNameIs(Attr, SkewSibling))
        *Key = SKEW_SIBLING_KEY;
    else if (parent == SKEW_ENUM_KEY || parent == SKEW_DEVICE_KEY)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    else if (parent == NULL)
        *Key = (HANDLE)1;
    else if (parent == (HANDLE)1 && first == (UseSmb ? L'P' : L'A'))
        *Key = (HANDLE)2;
    else if (parent == (HANDLE)2)
        *Key = (HANDLE)3;
    else if (parent == (HANDLE)3)
        *Key = (HANDLE)(4 + first - L'0');
    else
        return STATUS_OBJECT_NAME_NOT_FOUND;

    if (*Key == SKEW_ENUM_KEY || *Key == SKEW_DEVICE_KEY ||
        *Key == SKEW_INSTANCE_KEY || *Key == SKEW_SIBLING_KEY) {
        Check(Irql == PASSIVE_LEVEL &&
              (Attr->Attributes & (OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE)) ==
                  (OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE) &&
              Access == (ACCESS_MASK)(parent == SKEW_DEVICE_KEY ? KEY_QUERY_VALUE : KEY_ENUMERATE_SUB_KEYS),
              "open the mouse Enum path at PASSIVE_LEVEL with read-only kernel access");
        SkewKeys++;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS FakeEnumerateKey(HANDLE Key, ULONG Index, KEY_INFORMATION_CLASS Class,
                                 PVOID Data, ULONG Size, PULONG Length)
{
    PKEY_BASIC_INFORMATION info = (PKEY_BASIC_INFORMATION)Data;

    (void)Class;
    (void)Size;
    if (Key == SKEW_DEVICE_KEY) {
        const WCHAR *name = Index == 0 ? SkewSibling : SkewInstance;

        if (Index >= 2) return STATUS_NO_MORE_ENTRIES;
        info->NameLength = (ULONG)(wcslen(name) * sizeof(WCHAR));
        *Length = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + info->NameLength;
        if (Size < *Length) return STATUS_BUFFER_TOO_SMALL;
        memcpy(info->Name, name, info->NameLength);
        return STATUS_SUCCESS;
    }
    if (Index >= (Key == (HANDLE)2 ? 1UL : 4UL))
        return STATUS_NO_MORE_ENTRIES;
    info->NameLength = sizeof(WCHAR);
    info->Name[0] = (WCHAR)(L'0' + Index);
    *Length = sizeof(*info);
    return STATUS_SUCCESS;
}

static NTSTATUS FakeQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class,
                                  PVOID Data, ULONG Size, PULONG Length)
{
    static const WCHAR ours[] = L"other\0RDCPS2\0";
    static const WCHAR foreign[] = L"rdcps2extra\0";
    static const WCHAR smbId[] = L"PCI\\CC_0C05\0";
    static const WCHAR busService[] = L"RDCSMB";
    static const WCHAR otherBusService[] = L"rdcsmbextra";
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)Data;
    const WCHAR *source = MouseIds;
    ULONG bytes = sizeof(MouseIds), type = REG_MULTI_SZ;

    (void)Class;
    if (Key == SKEW_PARAMETERS_KEY)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Key == SKEW_INSTANCE_KEY || Key == SKEW_SIBLING_KEY) {
        Check(Irql == PASSIVE_LEVEL, "read the mouse instance at PASSIVE_LEVEL");
        if (wcscmp(Name->Buffer, L"Driver") == 0) {
            source = Key == SKEW_INSTANCE_KEY ? SkewDriverKey : SkewSiblingDriverKey;
            bytes = (ULONG)((wcslen(source) + 1) * sizeof(WCHAR));
            type = REG_SZ;
        } else if (Key == SKEW_INSTANCE_KEY && SkewFilters != NULL &&
                   wcscmp(Name->Buffer, L"UpperFilters") == 0) {
            source = SkewFilters;
            bytes = SkewFilterBytes;
            type = SkewFilterType;
        } else {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        *Length = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + bytes;
        if (Size < *Length) return STATUS_BUFFER_TOO_SMALL;
    } else if (UseSmb) {
        source = smbId;
        bytes = sizeof(smbId);
        if (Name->Buffer[0] == L'S') {
            if (Key == (HANDLE)5)
                return STATUS_OBJECT_NAME_NOT_FOUND;
            type = Key == (HANDLE)7 ? REG_MULTI_SZ : REG_SZ;
            source = Key == (HANDLE)6 ? otherBusService : busService;
            bytes = Key == (HANDLE)6 ? sizeof(otherBusService) : sizeof(busService);
        }
    } else if (Name->Buffer[0] == L'U') {
        if (Key == (HANDLE)5)
            return STATUS_OBJECT_NAME_NOT_FOUND;
        source = Key == (HANDLE)6 ? foreign : ours;
        bytes = Key == (HANDLE)6 ? sizeof(foreign) : sizeof(ours);
    } else if (Key == (HANDLE)7 && Name->Buffer[0] == L'H') {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    value->Type = type;
    value->DataLength = bytes;
    memcpy(value->Data, source, bytes);
    *Length = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + bytes;
    return STATUS_SUCCESS;
}

#define WdmCandidateCount RegistryCandidateCount
#define WdmPdoRole RegistryPdoRole
#define PlatImage (*SelectedImage)
#define WdmRoles ImageRoles
#define WdmEnumerators (UseSmb ? SmbEnumerators : WdmEnumerators)
#include "../wdm/wdmids.c"
#undef WdmEnumerators
#undef WdmRoles
#undef PlatImage
#undef WdmCandidateCount
#undef WdmPdoRole

static NTSTATUS OnStart(WDM_EXT *X)
{
    Starts++;
    if (Given != NULL) {
        Check(X->Raw != Given && X->Translated != Given, "resources survive the start IRP");
        Check(X->Raw->List[0].PartialResourceList.PartialDescriptors[0].u.Port.Length == 8 &&
              X->Translated->List[0].PartialResourceList.PartialDescriptors[0].u.Port.Length == 8,
              "raw and translated descriptors were copied");
    }
    return STATUS_SUCCESS;
}

static void OnStop(WDM_EXT *X) { (void)X; StopCalls++; }
static void SuspendDevice(WDM_EXT *X)
{ Check(X->Sleeping, "suspend only that devnode"); DeviceSuspends++; }
static void ResumeDevice(WDM_EXT *X)
{ Check(!X->Sleeping, "resume after the devnode returns to D0"); DeviceResumes++; }
static void OnInit(PDRIVER_OBJECT Drv)
{ Check(Drv == &DriverObject, "shared image receives its driver object"); Inits++; }
static void OnService(BOOLEAN Boot) { (void)Boot; Passes++; }
static void OnSuspend(void) { Suspends++; }
static void OnResume(void) { Resumes++; }
static void OnShutdown(void) { Shutdowns++; }

static const PLAT_IMAGE FixtureImage = {
    "test", "0", L"test", NULL, NULL, OnInit, OnService, NULL,
    OnSuspend, OnResume, OnShutdown, NULL, NULL
};


static void SetupWithEntry(ULONG Kind, NTSTATUS (NTAPI *Entry)(PDRIVER_OBJECT, PUNICODE_STRING))
{
    WDM_ROLE *role = FixtureRoles;

    memset(&DriverObject, 0, sizeof(DriverObject));
    memset(role, 0, sizeof(*role));
    DriverObject.DriverExtension = &Extension;
    role->Id = L"fixture";
    role->Kind = Kind;
    ImageRoles = FixtureRoles;
    role->Start = OnStart;
    role->Stop = OnStop;
    role->Suspend = SuspendDevice;
    role->Resume = ResumeDevice;
    SelectedImage = &FixtureImage;
    UseSmb = UsePs2 = UseI2c = UseHidi = HidShutdownTest = LowerD0 = LowerFails = FALSE;
    NextPower = RemoveWaits = PowerStates = Disconnects = 0;
    References = 0;
    Invalidations = 0;
    LowerD3 = LowerSystemPower = PowerRequests = 0;
    Now = FirstStart = Attached = Started = Sleeping = Queries = 0;
    NumFdos = LowerPnp = Completions = 0;
    Inventory = 2;
    Inits = Passes = Suspends = Resumes = Shutdowns = Starts = 0;
    DeviceSuspends = DeviceResumes = StopCalls = 0;
    Barrier = Running = Paused = Stopping = RestartRequired = ShutdownNotified = FALSE;
    WdmMutexDepth = 0;
    Check(NT_SUCCESS(Entry(&DriverObject, NULL)), "DriverEntry");
}

#define Setup(Kind) SetupWithEntry(Kind, DriverEntry)

static PDEVICE_OBJECT Add(PDEVICE_OBJECT Pdo)
{
    Pdo->DeviceType = FILE_DEVICE_MOUSE;
    Pdo->StackSize = 1;
    Check(NT_SUCCESS(Extension.AddDevice(&DriverObject, Pdo)), "AddDevice attaches for the matching role");
    Check((Fdos[NumFdos - 1]->Flags & DO_DEVICE_INITIALIZING) == 0, "filter is published");
    return Fdos[NumFdos - 1];
}

static void Remove(PDEVICE_OBJECT Fdo)
{
    ULONG waits = RemoveWaits;
    BOOLEAN isPdo = ((NT_EXT *)Fdo->DeviceExtension)->Kind == WDM_CHILD_PDO;

    Send(Fdo, IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE, 0, 0, NULL);
    if (!isPdo)
        Check(RemoveWaits == waits + 1, "FDO remove waits for the remove lock");
}


#undef READ_PORT_UCHAR
#undef WRITE_PORT_UCHAR
#define READ_PORT_UCHAR FakeReadPort
#define WRITE_PORT_UCHAR FakeWritePort
#undef InterlockedExchange
#define InterlockedExchange FakeExchange
#define KeStallExecutionProcessor FakeStall
#define KeSynchronizeExecution FakeSynchronize
#define PlatImage Ps2Image
#define Service Ps2Service
#define Init Ps2Init
#define Shutdown Ps2Shutdown

static const UCHAR *AuxScript;
static ULONG AuxLeft, AuxWrites, AuxResets;
static UCHAR OwnerWrites[32];
static unsigned OwnerWriteCount;
static BOOLEAN RecordOwnerWrites;
/* The keyboard's side of the controller (issue 0009): its interface and a byte of
   its own in the output buffer, which only i8042prt may read. */
static BOOLEAN KbdShut, KbdJams;
static unsigned KbdShuts, KbdOpens, KbdRead;
static int KbdWaiting = -1;
static BOOLEAN ControllerBusy;
static ULONG BusyReads, BusyAfterScript;          /* a stall that ends by itself */
static ULONG StallAfterShut;                      /* one behind ADh */
static UCHAR FakeReadPort(PUCHAR Port)
{
    if (Port == (PUCHAR)0x64) {
        if (ControllerBusy) return 0x02;
        if (BusyReads) {
            BusyReads--;
            return 0x02;
        }
        if (KbdWaiting >= 0) return 0x01;
        return AuxLeft ? 0x21 : 0;
    }
    if (KbdWaiting >= 0) {
        UCHAR b = (UCHAR)KbdWaiting;

        KbdWaiting = -1;
        KbdRead++;
        return b;
    }
    if (!AuxLeft) return 0;
    AuxLeft--;
    if (!AuxLeft && BusyAfterScript) {
        BusyReads = BusyAfterScript;
        BusyAfterScript = 0;
    }
    return *AuxScript++;
}
static void FakeWritePort(PUCHAR Port, UCHAR Value)
{
    if (ControllerBusy) return;                     /* a busy controller takes nothing */
    if (Port == (PUCHAR)0x64) {
        if (Value == 0xAD && StallAfterShut) {
            BusyReads = StallAfterShut;
            StallAfterShut = 0;
        }
        if (Value == 0xAD) {
            KbdShut = TRUE;
            KbdShuts++;
            if (KbdJams) ControllerBusy = TRUE;     /* from here on nothing is taken */
        }
        if (Value == 0xAE) {
            KbdShut = FALSE;
            KbdOpens++;
        }
        return;
    }
    if (Port != (PUCHAR)0x60) return;
    AuxWrites++;
    if (RecordOwnerWrites && OwnerWriteCount < sizeof(OwnerWrites))
        OwnerWrites[OwnerWriteCount++] = Value;
    if (Value == 0xFF) AuxResets++;
}
static LONG FakeExchange(volatile LONG *P, LONG V) { LONG old = *P; *P = V; return old; }
static ULONG StalledUs;
static void FakeStall(ULONG Delay) { StalledUs += Delay; }
static ULONG Synchronizations, HookCalls;
static BOOLEAN FakeSynchronize(PKINTERRUPT Int, PKSYNCHRONIZE_ROUTINE Fn, PVOID Ctx)
{ (void)Int; Synchronizations++; return Fn(Ctx); }

void RdcApplyLevel(void) {}
void RdcInitLevel(void) {}
void RdcCtlInstall(PDRIVER_OBJECT Driver) { (void)Driver; }
BOOLEAN NtChannelZoom(LONG Detents)
{ (void)Detents; return FALSE; }
static unsigned ChannelMouseCalls;
static USHORT ChannelMouseFlags;
static LONG ChannelWheel, ChannelPan;
#include "rdchctl_nt.h"

void NtChannelMouse(RDC_MOUSE_ROUTE *Route, USHORT *Flags, LONG Wheel, LONG *Pan)
{
    (void)Route;
    ChannelWheel = Wheel;
    ChannelPan = *Pan;
    ChannelMouseCalls++;
    ChannelMouseFlags = *Flags;
}
void RdcSetLoad(PUNICODE_STRING Path, const WCHAR *ServiceName)
{ (void)Path; (void)ServiceName; }

#define IoGetDeviceObjectPointer FakeSkewPointer
#define IoOpenDeviceRegistryKey FakeDeviceKey
#define IoGetAttachedDeviceReference FakeSkewTop
#define IoAllocateIrp FakeAllocateIrp
#define IoFreeIrp FakeFreeIrp

static PDEVICE_OBJECT FakeSkewTop(PDEVICE_OBJECT Pdo)
{
    Check(Pdo == SkewMouse || Pdo == &SkewSiblingPdo, "reference the queried mouse stack");
    SkewTop.StackSize = Pdo->StackSize + 1;
    References++;
    return &SkewTop;
}

static PIRP FakeAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota)
{
    PIRP irp = calloc(1, sizeof(IRP) + StackSize * sizeof(IO_STACK_LOCATION));

    (void)ChargeQuota;
    if (irp != NULL) {
        irp->Tail.Overlay.CurrentStackLocation = (PIO_STACK_LOCATION)(irp + 1) + StackSize;
        irp->CurrentLocation = (CCHAR)(StackSize + 1);
        SkewIrps++;
    }
    return irp;
}

static VOID FakeFreeIrp(PIRP Irp)
{
    SkewIrps--;
    free(Irp);
}
static NTSTATUS FakeSkewPointer(PUNICODE_STRING Name, ACCESS_MASK Access,
                                PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    (void)Access;
    Check(Irql == PASSIVE_LEVEL && wcscmp(Name->Buffer, L"\\Device\\PlatNt") == 0,
          "WDM probes platnt at PASSIVE_LEVEL");
    if (!PlatNtPresent) return STATUS_OBJECT_NAME_NOT_FOUND;
    *File = &SkewFile;
    *Device = NULL;
    References++;
    return STATUS_SUCCESS;
}

NTSTATUS FakeDeviceKey(PDEVICE_OBJECT Pdo, ULONG Type, ACCESS_MASK Access, PHANDLE Key)
{
    Check(Irql == PASSIVE_LEVEL && Type == PLUGPLAY_REGKEY_DEVICE && Access == KEY_QUERY_VALUE,
          "open the current PDO hardware key for read at PASSIVE_LEVEL");
    if (Pdo != SkewMouse || !SkewFilters) return STATUS_OBJECT_NAME_NOT_FOUND;
    SkewKeys++;
    *Key = SKEW_PARAMETERS_KEY;
    return STATUS_SUCCESS;
}

static LONG FakeStatusIncrement(volatile LONG *Value) { return ++*Value; }
#undef InterlockedIncrement
#define InterlockedIncrement FakeStatusIncrement
#define RDC_NT_STATUS
#define PS2_NT_CLOCK_TEST
#ifdef TEST_STATUS_INTEGRATION
#define Ps2PadDetectSynchronized FakeDetectSynchronized
#define Ps2PadStarted FakePadStarted
#define wh_diag FakePadDiag
#define Ps2PadEvent FakePadEvent
#endif
ULONG TwdmStatusConsoleEpoch(PULONG Session);
ULONG TwdmStatusIsrEpoch(void);
#define NtStatusIsrEpoch TwdmStatusIsrEpoch
#define NtStatusConsoleEpoch TwdmStatusConsoleEpoch
/* wdmps2.c locks its hook against its worker; this fixture runs one thread */
#undef KeInitializeSpinLock
#undef KeAcquireSpinLockAtDpcLevel
#undef KeReleaseSpinLockFromDpcLevel
#define KeInitializeSpinLock(lock) ((void)(*(lock) = 0))
#define KeAcquireSpinLockAtDpcLevel(lock) ((void)(lock))
#define KeReleaseSpinLockFromDpcLevel(lock) ((void)(lock))
#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#define KeAcquireSpinLock(lock, irql) ((void)(lock), *(irql) = 0)
#define KeReleaseSpinLock(lock, irql) ((void)(lock), (void)(irql))
#include "wdmps2.c"
#undef NtStatusConsoleEpoch
#undef NtStatusIsrEpoch
#undef PS2_NT_CLOCK_TEST
#undef RDC_NT_STATUS
#include "../../../status/test/livestub.h"
#ifndef TEST_STATUS_INTEGRATION
struct rdch_live_data Ps2StickLive;
UCHAR Ps2InStick;
BOOLEAN Ps2LiveEpochs;
BOOLEAN Ps2LiveCounts(const PS2PAD *P) { return (BOOLEAN)(RDCH_LIVE_ON(&rdch_live) && P->PacketEpoch == rdch_live.epoch); }
BOOLEAN Ps2PadHasPressure(const PS2PAD *P) { return (BOOLEAN)(P->Pressure != 0); }
#endif
#undef InterlockedIncrement

ULONG NtStatusAppendRefusal(struct rdch_st_row *Rows, ULONG Max, ULONG Count)
{ (void)Rows; (void)Max; return Count; }
ULONG TwdmConsoleEpoch = 1;
ULONG TwdmStatusIsrEpoch(void) { return TwdmConsoleEpoch; }
ULONG TwdmStatusConsoleEpoch(PULONG Session)
{ if (Session) *Session = 0; return TwdmConsoleEpoch; }
#undef IoFreeIrp
#undef IoAllocateIrp

#undef Shutdown
#undef Init
#undef Service
#undef PlatImage

/* Exercise HID power dispatch here and SMBus PnP and power in its fixture. */
static void FakeMouseInitLock(PKSPIN_LOCK Lock);
static void FakeMouseLock(PKSPIN_LOCK Lock, PKIRQL Old);
static void FakeMouseUnlock(PKSPIN_LOCK Lock, KIRQL Old);
#undef KeInitializeSpinLock
#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#define KeInitializeSpinLock FakeMouseInitLock
#define KeAcquireSpinLock FakeMouseLock
#define KeReleaseSpinLock FakeMouseUnlock
#define PlatImage (*SelectedImage)
#undef PLAT_SMB_WDM
#define PLAT_HIDI_WDM
#define RdcAgentPinchRoute EntryAgentPinchRoute
#define RdcAgentPinchZoom EntryAgentPinchZoom
#include "rdchentry.c"
#undef RdcAgentPinchRoute
#undef RdcAgentPinchZoom
#undef PLAT_HIDI_WDM
#define PLAT_SMB_WDM 1
#include "rdcrefuse.c"
#undef PlatImage

static BOOLEAN TestProbeReset;
int Ps2PadDetectSynchronized(PS2PAD *Pad, const PS2PAD_IO *Io, PTP_OUT Callback, void *Ctx)
{
    WH_PS2_RESET reset;

    (void)Callback;
    (void)Ctx;
    if (TestProbeReset && wh_ps2_reset(Io, &reset) != WH_OK) Pad->Probe.reset_failed = 1;
    return PS2PAD_NONE;
}
wh_s32 wh_diag(const PS2PAD *pad, wh_u16 event_id, wh_diag_sink publish, void *host)
{
    return publish(host, event_id, pad->Probe.status, 0);
}
void Ps2PadStarted(PS2PAD *Pad, const PS2PAD_IO *Io) { (void)Pad; (void)Io; }
#ifndef TEST_STATUS_INTEGRATION
BOOLEAN Ps2StickSetup(PS2PAD *p, const PS2PAD_IO *io, const TP_SETTINGS *s, TP_INFO *guest)
{
    (void)p; (void)io; (void)s;
    guest->Variant = 0;
    return TRUE;
}
void Ps2PadInputLost(PS2PAD *p, ULONG count)
{
    p->Count = 0;
    p->ElanHeadPending = 0;
    p->WireErrors += count;
}
static BOOLEAN PadStatusPackets, PadStatusPending, PadStatusFlush;
void Ps2PadByteEpoch(PS2PAD *Pad, UCHAR Byte, ULONG NowMs, ULONG Epoch)
{
    (void)NowMs;
    if (PadStatusPackets && Byte == 3) {
        PadStatusPending = TRUE;
        Pad->PendingEpoch = Epoch;
    }
    else if (PadStatusPackets && Byte != 2) {
        ++Pad->Packets;
        Pad->FrameEpoch = Epoch;
        Pad->Ptp.PrevN = Byte != 0;
    }
}
void Ps2PadTickAt(PS2PAD *Pad, ULONG NowMs)
{
    (void)NowMs;
    if (PadStatusPending && PadStatusFlush) {
        PadStatusPending = FALSE;
        ++Pad->Packets;
        Pad->FrameEpoch = Pad->PendingEpoch;
        Pad->Ptp.PrevN = 1;
    }
}
BOOLEAN Ps2PadBusy(const PS2PAD *Pad) { (void)Pad; return PadStatusPending; }
/* Record 0013, section 14: the stick evidence and window of the PS/2 core. */
static BOOLEAN TestPadStick, TestStickTouching;
BOOLEAN Ps2PadHasStick(const PS2PAD *Pad) { (void)Pad; return TestPadStick; }
BOOLEAN Ps2StickTouching(PS2PAD *Pad, ULONG NowMs)
{
    (void)Pad;
    (void)NowMs;
    return TestStickTouching;
}
UCHAR Ps2PadGate(PS2PAD *Pad, ULONG Port)
{ (void)Port; if (Pad->Gate == PS2_GATE_UNREAD) Pad->Gate = PS2_GATE_OPEN; return Pad->Gate; }
UCHAR Ps2BareStart(PS2PAD *Pad, const PS2PAD_IO *Io)
{ (void)Pad; (void)Io; return PS2_BARE_NO_RESET; }
BOOLEAN Ps2LifebookListed(const WH_PS2_IDENTITY *Id) { (void)Id; return FALSE; }
BOOLEAN Ps2VmwareListed(const WH_PS2_IDENTITY *Id) { (void)Id; return FALSE; }
void Ps2PadService(PS2PAD *Pad) { (void)Pad; }
void Ps2PadStop(PS2PAD *Pad) { (void)Pad; }
UCHAR Ps2GateOf(const WH_PS2_IDENTITY *Id) { (void)Id; return PS2_GATE_OPEN; }
void Ps2ResetWatch(PS2_RESET_WATCH *W, UCHAR B, ULONG Now) { (void)W; (void)B; (void)Now; }
BOOLEAN Ps2ResetSeen(PS2_RESET_WATCH *W, ULONG Now) { (void)W; (void)Now; return FALSE; }
#endif
BOOLEAN Ps2PadEvent(UCHAR *Prev, UCHAR Buttons, LONG X, LONG Y, SHORT Wheel, SHORT Pan, USB_MOUSE_EVENT *E)
{
    (void)Prev; (void)Buttons; (void)X; (void)Y;
    E->ButtonFlags = UMOU_WHEEL | UMOU_MIDDLE_DOWN;
    E->Wheel = Wheel;
    E->Pan = Pan;
    return TRUE;
}
#ifdef TEST_STATUS_INTEGRATION
#undef Ps2PadDetectSynchronized
#undef Ps2PadStarted
#undef wh_diag
#undef Ps2PadEvent
#endif
int UsbFormat(char *Buf, int Size, const char *Fmt, ...)
{ (void)Size; (void)Fmt; *Buf = 0; return 0; }

#ifdef TEST_STATUS_INTEGRATION
static BOOLEAN MouseByte(PINTERNAL_I8042_HOOK_MOUSE Hook, UCHAR Byte, PMOUSE_STATE State);

static void FeedPs2(PINTERNAL_I8042_HOOK_MOUSE Hook, const UCHAR *Bytes, ULONG Length)
{
    ULONG i;
    for (i = 0; i < Length; ++i) MouseByte(Hook, Bytes[i], NULL);
}

static void CheckPs2FrameEpochs(PFLT *Filter, PINTERNAL_I8042_HOOK_MOUSE Hook)
{
    static const UCHAR down[] = {0xEF, 0x2D, 0x10, 0x20, 0x7D, 42};
    static const UCHAR delayed[] = {0xDF, 0x2C, 0x10, 0x2F, 0x7C, 42};
    struct rdch_st_row row;
    PS2PAD *pad = &Filter->Pad;

    memset(pad, 0, sizeof(*pad));
    pad->Proto = PS2PAD_ALPS;
    pad->Ver = 2;
    pad->PktSize = 6;
    pad->Byte0 = pad->Mask0 = 0xCF;
    pad->AFlags = 0x80;    /* ALPS v2 interleaved PS/2 */
    pad->MaxX = 1023;
    pad->MaxY = 767;
    PtpInitPad(&pad->Ptp, 0, 1023, 0, 767, 0, NULL, NULL);
    Filter->Tail = Filter->Head;
    Filter->DropsSeen = Filter->Drops;
    FeedPs2(Hook, down, sizeof(down));
    ++TwdmConsoleEpoch;
    Poll();
    Check(pad->Packets == 1 && pad->Ptp.PrevN && NtStatusRows(&row, 1) == 1 &&
          !(row.state & RDCH_ST_S_TOUCHING), "PS/2 queued down keeps its pre-handoff epoch");

    FeedPs2(Hook, down, 3);
    Poll();
    ++TwdmConsoleEpoch;
    FeedPs2(Hook, down + 3, 3);
    Poll();
    Check(pad->Packets == 2 && pad->Ptp.PrevN && NtStatusRows(&row, 1) == 1 &&
          !(row.state & RDCH_ST_S_TOUCHING), "PS/2 frame split across polls withholds mixed-epoch activity");

    FeedPs2(Hook, down, sizeof(down));
    Poll();
    Check(pad->Packets == 3 && NtStatusRows(&row, 1) == 1 && (row.state & RDCH_ST_S_TOUCHING),
          "PS/2 fresh down in one epoch admits activity");
    FeedPs2(Hook, delayed, sizeof(delayed));
    Poll();
    ++TwdmConsoleEpoch;
    Now += 25;
    FeedPs2(Hook, (const UCHAR *)"\x80", 1);
    Poll();
    Check(pad->Packets == 4 && !pad->Count && NtStatusRows(&row, 1) == 1 &&
          !(row.state & RDCH_ST_S_TOUCHING), "PS/2 expired ALPS frame keeps its epoch when the next byte is rejected");
    FeedPs2(Hook, delayed, sizeof(delayed));
    Poll();
    Now += 25;
    Poll();
    Check(pad->Packets == 5 && NtStatusRows(&row, 1) == 1 && (row.state & RDCH_ST_S_TOUCHING),
          "PS/2 timer flush admits an ALPS frame from the current epoch");

    FeedPs2(Hook, delayed, sizeof(delayed));
    Poll();
    ++TwdmConsoleEpoch;
    FeedPs2(Hook, down, 1);
    Poll();
    Check(pad->Packets == 6 && pad->Count == 1 && NtStatusRows(&row, 1) == 1 &&
          !(row.state & RDCH_ST_S_TOUCHING), "PS/2 ALPS lookahead completes the previous frame in its own epoch");
    FeedPs2(Hook, down + 1, sizeof(down) - 1);
    Poll();
    Check(pad->Packets == 7 && NtStatusRows(&row, 1) == 1 && (row.state & RDCH_ST_S_TOUCHING),
          "PS/2 ALPS lookahead keeps the new header in the next frame's epoch");
    {
        /* Live data (record 0047). */
        static const UCHAR lift[] = {0xEF, 0x2D, 0x10, 0x20, 0x7D, 0};
        struct rdch_live_row live[2];

        Check(NtLiveRows(live, 0) == 0, "live: no more rows than asked for");
        Check(NtLiveRows(live, 2) == 1 && live[0].id == row.id && live[0].generation == row.generation &&
              live[0].kind == RDCH_LV_KIND_PAD && LiveTouched && !live[0].events, "live: the pad's row, with nothing collected unasked");
        rdch_live_ask(&rdch_live, OsTimeMs(), TwdmConsoleEpoch);
        FeedPs2(Hook, lift, sizeof(lift));
        Poll();
        FeedPs2(Hook, down, sizeof(down));
        Poll();
        Out(Filter, 1, 4, -2, 1, 0);
        Ps2InStick = 1;
        Out(Filter, 2, 100, 100, 0, 0);
        Ps2InStick = 0;
        /* the finger that was there counts too */
        Check(NtLiveRows(live, 2) == 1 && live[0].touches == 2 && live[0].lifts == 1 && live[0].sum_x == 4 && live[0].sum_y == -2 &&
              live[0].wheel == 1 && live[0].presses[0] == 1 && !live[0].presses[1],
              "live: a touch and what was sent for the pad alone");
        /* queued for one session, decoded behind the first request of the next */
        FeedPs2(Hook, lift, sizeof(lift));
        ++TwdmConsoleEpoch;
        rdch_live_ask(&rdch_live, OsTimeMs(), TwdmConsoleEpoch);
        Poll();
        Out(Filter, 0, 9, 9, 0, 0);
        Check(NtLiveRows(live, 2) == 1 && !live[0].events && !live[0].sum_x, "live: queued bytes of another session");
        FeedPs2(Hook, down, sizeof(down));
        Poll();
        FeedPs2(Hook, down, sizeof(down));
        Poll();
        Check(NtLiveRows(live, 2) == 1 && live[0].touches == 1, "live: its own count");
        --TwdmConsoleEpoch;
        rdch_live_ask(&rdch_live, OsTimeMs(), TwdmConsoleEpoch);
        FeedPs2(Hook, down, sizeof(down));
        Poll();
        Out(Filter, 0, 4, -2, 0, 0);
        pad->Stick = 1;
        pad->StickButtons = 4;
        rdch_live_pointer(&rdch_live, &Ps2StickLive, OsTimeMs(), 4, 7, 8, 0, 0);
        Check(NtLiveRows(live, 2) == 2 && live[1].kind == RDCH_LV_KIND_STICK && live[1].id == row.id &&
              live[1].sum_x == 7 && live[1].hw_buttons == 4 && live[0].sum_x == 4, "live: the stick beside the pad");
        pad->Stick = pad->StickButtons = 0;
        rdch_live.on = 0;
    }
}
#endif

static void CheckPs2OwnerRecovery(PFLT *f)
{
    static const UCHAR failed[] = {0xFA, 0, 0xFA, 0x20, 2, 100, 0xFA, 0xFC};
    /* a plain mouse refuses the TrackPoint read-ID behind its ID */
    static const UCHAR restored[] = {0xFA, 0xAA, 0, 0xFC, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA};
    ULONG old = AuxResets, stalled = StalledUs;

    Check(wh_stall_us(PS2PAD_AUX_PORT, 10000) != WH_OK && StalledUs == stalled,
          "filter readiness delay never busy-stalls the controller interrupt");
    Check(wh_stall_us(PS2PAD_AUX_PORT + 1, 10000) == WH_INVALID,
          "filter readiness delay rejects a foreign port");

    AuxLeft = 0;
    f->Pad.Info[0] = 'X';
    Check(!Detect(f) && AuxResets == old && !f->Pad.Info[0],
          "missing owner ID forbids reset and clears stale probe details");
    AuxScript = failed;
    AuxLeft = sizeof(failed);
    Check(!Detect(f) && AuxResets == old + 1,
          "failed BAT does not immediately issue another reset");
    f->Pending = 0;
    f->QuietSince = Now;
    AuxScript = restored;
    AuxLeft = sizeof(restored);
    Ps2Service(FALSE);
    Check(AuxResets == old + 1, "failed reset remains quarantined during owner recovery");
    Now += 501;
    Ps2Service(FALSE);
    Check(AuxResets == old + 2 && !AuxLeft && !f->Native,
          "synchronized recovery restores the saved mouse and enables reporting");
    f->LogDue = 0;
}

static void CheckPs2ResetBudget(PFLT *f)
{
    static const UCHAR probe[] = {0xFA, 0, 0xFA, 0x20, 2, 100,
                                  0xFA, 0xAA, 0, 0xFA, 0xAA};
    static const UCHAR wrong_bat[] = {0xFA, 0xFC};
    static const UCHAR silent[] = {0xFA};
    PFLT copy = *f;

    f->RestorePending = 0;
    TestProbeReset = TRUE;
    AuxScript = probe;
    AuxLeft = sizeof(probe);
    StalledUs = 0;
    FakeSynchronize(f->Int, Detect, f);
    Check(!AuxLeft && StalledUs == 200000,
          "synchronized nested probe reset spends only its historical ID budget");
    TestProbeReset = FALSE;
    *f = copy;
    f->RestorePending = 1;

    AuxScript = wrong_bat;
    AuxLeft = sizeof(wrong_bat);
    StalledUs = 0;
    FakeSynchronize(f->Int, Detect, f);
    Check(!AuxLeft && StalledUs == 0, "bad BAT spends no failure-tail budget");

    AuxScript = silent;
    AuxLeft = sizeof(silent);
    StalledUs = 0;
    FakeSynchronize(f->Int, Detect, f);
    Check(!AuxLeft && StalledUs == 2500000, "silent BAT spends at most its historical budget");
    *f = copy;
}

static void CheckPs2LostResetAck(PFLT *f)
{
    static const UCHAR owner[] = {0xFA, 0, 0xFA, 0x20, 2, 100};
    /* a plain mouse refuses the TrackPoint read-ID behind its ID */
    static const UCHAR restored[] = {0xFA, 0xAA, 0, 0xFC, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA};
    PFLT copy = *f;
    ULONG writes;
    BOOLEAN pass;
    UCHAR late;

    f->RestorePending = 0;
    AuxScript = owner;
    AuxLeft = sizeof(owner);
    Check(!Detect(f) && f->RestorePending && !AuxLeft, "lost FF ACK enters owner recovery");
    Ps2Service(FALSE);
    writes = AuxWrites;
    Now += 501;
    Ps2Service(FALSE);
    Check(AuxWrites == writes, "lost FF ACK quarantines the separate owner restore transaction");

    late = 0xAA;
    pass = TRUE;
    IsrHook(f, NULL, NULL, 0x20, &late, &pass, NULL, NULL);
    Check(!pass, "late reset BAT stays out of the owner decoder");
    Now += 501;
    Ps2Service(FALSE);
    Check(AuxWrites == writes, "BAT alone does not discharge reset debt");
    late = 0;
    pass = TRUE;
    IsrHook(f, NULL, NULL, 0, &late, &pass, NULL, NULL);
    Now += 501;
    Ps2Service(FALSE);
    Check(AuxWrites == writes, "unqualified ID cannot discharge reset debt");
    pass = TRUE;
    IsrHook(f, NULL, NULL, 0x20, &late, &pass, NULL, NULL);
    Ps2Service(FALSE);
    Now += 501;
    AuxScript = restored;
    AuxLeft = sizeof(restored);
    Ps2Service(FALSE);
    Check(!f->RestorePending && !AuxLeft, "late BAT and ID permit a fresh restore");
    *f = copy;
}

static void CheckPs2RestoreBudget(PFLT *f)
{
    /* The historical restore made one wheel and one Explorer knock. A
       missing Explorer ID could spend its 100 ms ID slot only once. */
    static const UCHAR request[] = {
        0xFF, 0xF3, 200, 0xF3, 100, 0xF3, 80, 0xF2,
        0xF3, 200, 0xF3, 200, 0xF3, 80, 0xF2
    };
    static const UCHAR response[] = {
        0xFA, 0xAA, 0,
        0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 3,
        0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA
    };
    PFLT copy = *f;

    f->Id = 4;
    f->RestorePending = 1;
    f->ResetDebt = 0;
    RecordOwnerWrites = TRUE;
    OwnerWriteCount = 0;
    StalledUs = 0;
    AuxScript = response;
    AuxLeft = sizeof(response);
    FakeSynchronize(f->Int, Detect, f);
    Check(f->RestorePending && !f->Native && !AuxLeft && StalledUs == 100000 &&
          OwnerWriteCount == sizeof(request) && !memcmp(OwnerWrites, request, sizeof(request)),
          "failed Explorer restore does not exceed the historical synchronized knock");
    RecordOwnerWrites = FALSE;
    *f = copy;
}

/* Record 0027, section 9: a restore replays the TrackPoint set-up before the
   owner's rate and resolution, and writes only the settings that are set. */
static void CheckPs2RestoreStick(PFLT *f)
{
    static const UCHAR request[] = {
        0xFF, 0xE1, 0xE2, 0x4B, 0xE2, 0x2D, 0xE2, 0x20, 0xE2, 0x23,
        0xE2, 0x81, 0x60, 0x90, 0xF3, 100, 0xE8, 2, 0xF4
    };
    static const UCHAR response[] = {
        0xFA, 0xAA, 0, 0xFA, 1, 0x0E, 0xFA, 0xFA, 0x33, 0xFA, 0xFA, 0, 0xFA, 0xFA, 0, 0xFA, 0xFA, 0,
        0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA
    };
    PFLT copy = *f;

    f->Id = 0;
    f->Rate = 100;
    f->Res = 2;
    f->RestorePending = 1;
    f->ResetDebt = 0;
    f->StickSet.Present = TP_PRESENT(TP_SET_SPEED);
    f->StickSet.Value[TP_SET_SPEED] = 0x90;
    RecordOwnerWrites = TRUE;
    OwnerWriteCount = 0;
    AuxScript = response;
    AuxLeft = sizeof(response);
    FakeSynchronize(f->Int, Detect, f);
    Check(!f->RestorePending && !AuxLeft && f->StickStatus != 0 && f->StickTp.Variant == TP_VARIANT_IBM && f->StickTp.Applied == 1 &&
          OwnerWriteCount == sizeof(request) && !memcmp(OwnerWrites, request, sizeof(request)),
          "restore replays the TrackPoint settings that are set");
    RecordOwnerWrites = FALSE;
    *f = copy;
}

/* Issue 0009: the probe shuts the keyboard interface and opens it on every way
   out; it never reads a byte of the keyboard. */
static void CheckPs2Keyboard(PFLT *f)
{
    static const UCHAR failed[] = {0xFA, 0, 0xFA, 0x20, 2, 100, 0xFA, 0xFC};
    static const UCHAR restored[] = {0xFA, 0xAA, 0, 0xFC, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA};
    static const struct { const UCHAR *script; ULONG length; BOOLEAN restore; const char *what; } ways[] = {
        { NULL, 0, FALSE, "0009 no mouse ID: the keyboard is shut and opened again" },
        { failed, sizeof(failed), FALSE, "0009 failed reset: the keyboard is shut and opened again" },
        { restored, sizeof(restored), TRUE, "0009 restore: the keyboard is shut and opened again" },
        { NULL, 0, TRUE, "0009 failed restore: the keyboard is shut and opened again" },
    };
    PFLT copy;
    unsigned i, shuts, opens, writes;

    for (i = 0; i < sizeof(ways) / sizeof(ways[0]); i++) {
        copy = *f;
        f->ResetDebt = 0;
        f->RestorePending = ways[i].restore;
        AuxScript = ways[i].script;
        AuxLeft = ways[i].length;
        shuts = KbdShuts;
        opens = KbdOpens;
        FakeSynchronize(f->Int, Detect, f);
        Check(KbdShuts == shuts + 1 && KbdOpens == opens + 1 && !KbdShut, ways[i].what);
        AuxLeft = 0;
        *f = copy;
    }
    /* the controller stalls behind ADh and takes no AEh until later */
    copy = *f;
    f->ResetDebt = 0;
    f->Pending = 0;
    KbdJams = TRUE;
    writes = AuxWrites;
    FakeSynchronize(f->Int, Detect, f);
    KbdJams = FALSE;
    Check(KbdShut && f->Pending && AuxWrites == writes,
          "0009 a stalled controller: no probe, it is owed, and AEh is not taken");
    f->Pending = 0;
    Ps2Service(FALSE);
    Check(KbdShut, "0009 nothing is taken while it stays busy");
    ControllerBusy = FALSE;
    opens = KbdOpens;
    Ps2Service(FALSE);
    Check(!KbdShut && KbdOpens == opens + 1, "0009 the worker opens the keyboard once the controller takes it");
    Ps2Service(FALSE);
    Check(KbdOpens == opens + 1, "0009 opened once");
    /* a controller that does not take ADh: no probe, and it is tried again */
    f->Pending = 0;
    f->ResetDebt = 0;
    ControllerBusy = TRUE;
    writes = AuxWrites;
    FakeSynchronize(f->Int, Detect, f);
    ControllerBusy = FALSE;
    Check(AuxWrites == writes && f->Pending && !KbdShut, "0009 no probe with the keyboard open");
    /* a short stall of 25 ms behind ADh */
    f->ResetDebt = 0;
    f->RestorePending = TRUE;
    f->Pending = 0;
    AuxScript = restored;
    AuxLeft = sizeof(restored);
    StallAfterShut = 25000;
    FakeSynchronize(f->Int, Detect, f);
    Check(!f->RestorePending && !KbdShut, "0009 a short stall behind ADh: the probe still runs");
    BusyReads = 0;
    *f = copy;

    /* a key byte that waits is i8042prt's: no probe until it has gone */
    copy = *f;
    f->ResetDebt = 0;
    f->RestorePending = TRUE;
    f->Pending = 0;
    AuxScript = restored;
    AuxLeft = sizeof(restored);
    KbdWaiting = 0xAA;                              /* a Shift release, typed just before */
    KbdRead = 0;
    writes = AuxWrites;
    FakeSynchronize(f->Int, Detect, f);
    Check(KbdWaiting == 0xAA && !KbdRead && AuxWrites == writes && f->Pending && f->RestorePending && !KbdShut,
          "0009 a waiting key byte is left to i8042prt and the probe is put off");
    KbdWaiting = -1;                                /* its interrupt has taken it */
    FakeSynchronize(f->Int, Detect, f);
    Check(!f->RestorePending && !AuxLeft && !KbdShut, "0009 the probe runs once the byte has gone");
    AuxLeft = 0;
    *f = copy;

    /* keys keep coming: a byte waits now and then, and the probe runs in between */
    copy = *f;
    f->ResetDebt = 0;
    f->RestorePending = TRUE;
    AuxLeft = 0;
    for (i = 0; i < 19; i++) {
        KbdWaiting = 0x1E;
        FakeSynchronize(f->Int, Detect, f);
    }
    KbdWaiting = -1;
    AuxScript = restored;
    AuxLeft = sizeof(restored);
    FakeSynchronize(f->Int, Detect, f);
    Check(!f->RestorePending && !AuxLeft && !KbdShut && !f->PutOff,
          "0009 keys that keep coming only put the probe off, and the count starts again");
    AuxLeft = 0;
    *f = copy;

    /* nobody takes the byte: given up after a bounded number, said in the log */
    copy = *f;
    f->ResetDebt = 0;
    f->RestorePending = TRUE;
    f->Pending = 0;
    AuxLeft = 0;
    KbdWaiting = 0x1E;
    HeldLogs = 0;
    for (i = 0; i < 20; i++) FakeSynchronize(f->Int, Detect, f);
    Check(!f->Pending && !KbdShut, "0009 a byte nobody takes: the probe is given up with the keyboard open");
    shuts = KbdShuts;
    for (i = 0; i < 4; i++) {
        Now += 501;
        Ps2Service(FALSE);
    }
    Check(KbdShuts == shuts && HeldLogs == 1, "0009 a given up probe is not tried again, and is logged once");
    KbdWaiting = -1;
    *f = copy;
}

/* Ps2Touchpad=0 turns the pad detection off and not the lone stick's set-up. */
static void CheckPs2StickAlone(WDM_EXT *x, PFLT *f)
{
    static const UCHAR request[] = {
        0xF2, 0xE9, 0xFF, 0xE1, 0xE2, 0x81, 0x4A, 0x55, 0xF3, 100, 0xE8, 2, 0xF4
    };
    static const UCHAR response[] = {
        0xFA, 0, 0xFA, 0x20, 2, 100, 0xFA, 0xAA, 0, 0xFA, 2, 0x0E, 0xFA, 0xFA, 0xFA, 0xFA,
        0xFA, 0xFA, 0xFA, 0xFA, 0xFA
    };
    PFLT copy = *f;

    TouchpadOff = 1;
    FilterAttach(x);
    Check(f->Want && !f->Touchpad, "stick alone: the hook is wanted without the pad detection");
    StickScrollOff = 1;
    FilterAttach(x);
    Check(!f->Want, "stick alone: a mouse with nothing to set up is left alone");
    StickSpeedSet = 0x90;
    FilterAttach(x);
    Check(f->Want, "stick alone: a set register wants the hook");
    TouchpadOff = StickScrollOff = StickSpeedSet = 0;
    *f = copy;

    f->Touchpad = FALSE;
    f->RestorePending = 0;
    f->ResetDebt = 0;
    f->StickSet.Present = TP_PRESENT(TP_SET_SENSITIVITY);
    f->StickSet.Value[TP_SET_SENSITIVITY] = 0x55;
    TestProbeReset = RecordOwnerWrites = TRUE;
    OwnerWriteCount = 0;
    AuxScript = response;
    AuxLeft = sizeof(response);
    FakeSynchronize(f->Int, Detect, f);
    Check(!f->RestorePending && !AuxLeft && f->StickTp.Variant == TP_VARIANT_ALPS && f->StickTp.Applied == 1 &&
          !f->Native && OwnerWriteCount == sizeof(request) && !memcmp(OwnerWrites, request, sizeof(request)),
          "stick alone: identified and set up with no pad probe");
    TestProbeReset = RecordOwnerWrites = FALSE;
    *f = copy;
}

/* A stick that takes nothing any more in the middle of a register write gets
   no command of the owner's set-up: the quarantine stays, a reset comes next. */
static void CheckPs2RestoreLost(PFLT *f)
{
    static const UCHAR request[] = {0xFF, 0xE1, 0xE2, 0x81, 0x4A, 0x55, 0xE1, 0xFF};
    static const UCHAR response[] = {0xFA, 0xAA, 0, 0xFA, 2, 0x0E, 0xFA, 0xFA, 0xFC, 0xFC, 0xFC, 0xFC,
                                     0xFC, 0xFC, 0xFC, 0xFC};      /* the write repeated */
    /* eight bytes for the drain of late replies, the module's reset with a
       stray byte for its self test (FC would settle it, this one leaves the
       reset owed), then the filter's own */
    static const UCHAR answered[] = {0xFA, 0xAA, 0, 0xFA, 2, 0x0E, 0xFA, 0xFA, 0xFC, 0xFC, 0xFC,
                                     0xFC, 0xFC, 0xFC, 0xFC,
                                     1, 1, 1, 1, 1, 1, 1, 1,
                                     0xFC, 0xFA, 0x55, 0xFA, 0xAA, 0, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA};
    static const UCHAR plain[] = {0xFF, 0xF3, 100, 0xE8, 2, 0xF4};
    static const UCHAR plain_acks[] = {0xFA, 0xAA, 0, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA};
    PFLT copy = *f;

    f->Id = 0;
    f->Rate = 100;
    f->Res = 2;
    f->RestorePending = 1;
    f->ResetDebt = 0;
    f->StickSet.Present = TP_PRESENT(TP_SET_SENSITIVITY);
    f->StickSet.Value[TP_SET_SENSITIVITY] = 0x55;
    RecordOwnerWrites = TRUE;
    OwnerWriteCount = 0;
    AuxScript = response;
    AuxLeft = sizeof(response);
    FakeSynchronize(f->Int, Detect, f);
    /* the location once more, the value, the write repeated, the value, the
       read-ID and the reset */
    Check(f->RestorePending && f->StickTp.Start == (TP_START_FAILED | TP_START_LOST) &&
          OwnerWriteCount == 14 && !memcmp(OwnerWrites, request, 5) && OwnerWrites[5] == 0x4A &&
          OwnerWrites[6] == 0x55 && !memcmp(OwnerWrites + 7, request + 2, 3) &&
          !memcmp(OwnerWrites + 10, request + 5, 3) && OwnerWrites[13] == 0xFF,
          "stick alone: a lost stick gets no owner command");

    /* the next restore does without the set-up, the one after it does not */
    f->ResetDebt = 0;
    OwnerWriteCount = 0;
    AuxScript = plain_acks;
    AuxLeft = sizeof(plain_acks);
    FakeSynchronize(f->Int, Detect, f);
    Check(!f->RestorePending && !AuxLeft && !f->StickTp.Variant && !f->ResetDebt &&
          OwnerWriteCount == sizeof(plain) && !memcmp(OwnerWrites, plain, sizeof(plain)),
          "stick alone: after a lost set-up the mouse comes back without it");
    f->RestorePending = 1;
    OwnerWriteCount = 0;
    AuxLeft = 0;
    AuxScript = response;
    AuxLeft = sizeof(response);
    FakeSynchronize(f->Int, Detect, f);
    Check(OwnerWriteCount > 1 && OwnerWrites[1] == 0xE1, "stick alone: a later reset sets the stick up again");

    f->StickTp.Start = 0;
    f->RestorePending = 1;
    f->ResetDebt = 0;
    OwnerWriteCount = 0;
    AuxScript = answered;
    AuxLeft = sizeof(answered);
    FakeSynchronize(f->Int, Detect, f);
    Check(!f->RestorePending && !AuxLeft && !f->ResetDebt && f->StickTp.Variant == TP_VARIANT_ALPS &&
          f->StickTp.Start == TP_START_FAILED && OwnerWriteCount == 19 && OwnerWrites[12] == 0xFF &&
          !memcmp(OwnerWrites + 13, plain, sizeof(plain)),
          "stick alone: a lost stick that takes the second reset reports at once");
    RecordOwnerWrites = FALSE;
    *f = copy;
}

static void CheckPs2RestoreFaults(PFLT *f)
{
    static const UCHAR request[] = {0xFF, 0xE1, 0xF3, 100, 0xE8, 2, 0xF4};
    static const UCHAR response[] = {0xFA, 0xAA, 0, 0xFC, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA};
    static const unsigned ack_index[] = {0, 3, 4, 5, 6, 7, 8};
    static const char *failure[] = {
        "restore retains owner quarantine on FF refusal",
        NULL,                           /* a plain mouse refuses the read-ID */
        "restore retains owner quarantine on F3 refusal",
        "restore retains owner quarantine on rate refusal",
        "restore retains owner quarantine on E8 refusal",
        "restore retains owner quarantine on resolution refusal",
        "restore retains owner quarantine on F4 refusal"
    };
    UCHAR fault[sizeof(response)];
    ULONG before;
    unsigned i;

    RecordOwnerWrites = TRUE;
    for (i = 0; i < sizeof(request); ++i) {
        if (failure[i] == NULL) continue;
        memcpy(fault, response, sizeof(fault));
        fault[ack_index[i]] = 0xFC;
        AuxScript = fault;
        AuxLeft = ack_index[i] + 1;
        f->Id = 0;
        f->Rate = 100;
        f->Res = 2;
        f->RestorePending = 1;
        f->LogDue = 0;
        OwnerWriteCount = 0;
        Check(!Detect(f) && f->RestorePending && !f->LogDue && !f->Native &&
              OwnerWriteCount == i + 1 && !memcmp(OwnerWrites, request, i + 1) &&
              !AuxLeft, failure[i]);

        before = AuxWrites;
        Ps2Service(FALSE);
        Check(AuxWrites == before, "restore fault starts quiet window");
        Now += 499;
        Ps2Service(FALSE);
        Check(AuxWrites == before, "restore fault stays quarantined before quiet deadline");
        Now++;
        OwnerWriteCount = 0;
        AuxScript = response;
        AuxLeft = sizeof(response);
        Ps2Service(FALSE);
        Check(!f->RestorePending && f->LogDue && !f->Native && !AuxLeft &&
              OwnerWriteCount == sizeof(request) && !memcmp(OwnerWrites, request, sizeof(request)),
              "restore retry restores owner mode, rate, resolution and reporting");
    }
    RecordOwnerWrites = FALSE;
    f->LogDue = 0;
}

static void CheckPs2Roles(void)
{
    ULONG i;
    BOOLEAN standard = FALSE;
    const WDM_ROLE *matched;

    ImageRoles = WdmRoles;
    for (i = 0; WdmRoles[i].Id != NULL; i++) {
        const WDM_ROLE *role = &WdmRoles[i];
        Check(role->Kind == WDM_FILTER && role->ExtensionBytes == sizeof(PFLT) &&
              role->Ioctl != NULL && role->Suspend != NULL && role->Resume != NULL,
              "each rdcps2 id installs a mouse filter with per-device power");
        if (memcmp(role->Id, L"*PNP0F13", sizeof(L"*PNP0F13")) == 0)
            standard = TRUE;
    }
    Check(WdmFindRole(L"bogus\0*pnp0f13\0", sizeof(L"bogus\0*pnp0f13\0")) == &WdmRoles[0],
          "PDO matching searches a multi-string and ignores case");
    Check(WdmFindRole(L"*PNP0F13", sizeof(L"*PNP0F13") - sizeof(WCHAR)) == NULL,
          "a truncated property cannot match");
    Check(RegistryPdoRole(NULL, &matched) == STATUS_SUCCESS && matched == &WdmRoles[0],
          "real AddDevice matching falls back to compatible IDs");
    {
        PLAT_IMAGE identity = Ps2Image;
        /* The shared fixture also builds under the SMBus and I2C version headers. */
        identity.ServiceName = L"rdcps2";
        SelectedImage = &identity;
        Check(RegistryCandidateCount() == 2, "filter inventory requires the exact service in UpperFilters");
        SelectedImage = &Ps2Image;
    }
    Check(i == 7 && standard, "rdcps2 matches the seven PS/2 mouse IDs");
    Check(Ps2Image.ControlIoctl == NULL && Ps2Image.InputIoctl == NULL,
          "rdcps2 has neither pad hand-over nor a separate class port");
}


static NTSTATUS MouseIoctlMode(PDEVICE_OBJECT Dev, ULONG Code, PVOID Data, ULONG Length,
                                UCHAR Major, KPROCESSOR_MODE Mode)
{
    IRP irp = { 0 };
    IO_STACK_LOCATION frames[4] = { 0 };     /* a skipped location stays inside the array */
    PIO_STACK_LOCATION sp = &frames[2];

    irp.RequestorMode = Mode;
    irp.Tail.Overlay.CurrentStackLocation = sp;
    irp.CurrentLocation = 3;
    irp.StackCount = 3;
    irp.AssociatedIrp.SystemBuffer = Data;
    sp->MajorFunction = Major;
    irp.RequestorMode = Mode;
    sp->Parameters.DeviceIoControl.IoControlCode = Code;
    sp->Parameters.DeviceIoControl.Type3InputBuffer = Data;
    sp->Parameters.DeviceIoControl.InputBufferLength = Length;
    sp->Parameters.DeviceIoControl.OutputBufferLength = Length;
    return Dispatch[Major](Dev, &irp);
}

static NTSTATUS MouseIoctl(PDEVICE_OBJECT Dev, ULONG Code, PVOID Data, ULONG Length)
{
    return MouseIoctlMode(Dev, Code, Data, Length, IRP_MJ_INTERNAL_DEVICE_CONTROL, KernelMode);
}

static ULONG UpperConsumes = 1;
static SHORT UpperWheel[2];
static USHORT UpperTaken[16];           /* the button flags of every packet the class took */
static unsigned UpperTakenCount;

static void UpperClassService(PDEVICE_OBJECT Dev, PVOID Start, PVOID End, PULONG Consumed)
{
    ULONG count = (ULONG)((PMOUSE_INPUT_DATA)End - (PMOUSE_INPUT_DATA)Start), taken;

    (void)Dev;
    if (count > 0) UpperWheel[0] = (SHORT)((PMOUSE_INPUT_DATA)Start)[0].ButtonData;
    if (count > 1) UpperWheel[1] = (SHORT)((PMOUSE_INPUT_DATA)Start)[1].ButtonData;
    if (UpperConsumes) *Consumed = count < UpperConsumes ? count : UpperConsumes;
    if (UpperConsumes < count) count = UpperConsumes;
    for (taken = 0; taken < count && UpperTakenCount < 16; taken++)
        UpperTaken[UpperTakenCount++] = ((PMOUSE_INPUT_DATA)Start)[taken].ButtonFlags;
}

/* As i8042prt: the batch, then what the class left of it, until it has all.
   The class takes nothing of the first Declines calls and then Step packets a call. */
static ULONG StickBatch(PDEVICE_OBJECT Dev, PMOUSE_INPUT_DATA Batch, ULONG Count, ULONG Declines, ULONG Step)
{
    ULONG done = 0, rounds, consumed;

    for (rounds = 0; done < Count && rounds < 32; rounds++) {
        consumed = 0;
        UpperConsumes = rounds < Declines ? 0 : Step;
        FltService(Dev, Batch + done, Batch + Count, &consumed);
        done += consumed;
    }
    UpperConsumes = 1;
    return done;
}

/* A middle click of a lone TrackPoint: press and release both arrive, once
   and behind the packets before them, whatever the class takes at a time. */
static void CheckPs2StickClick(PDEVICE_OBJECT Dev, PFLT *f)
{
    static const USHORT want[] = { UMOU_LEFT_DOWN, 0, UMOU_LEFT_UP, UMOU_MIDDLE_DOWN, UMOU_MIDDLE_UP, UMOU_RIGHT_DOWN };
    MOUSE_INPUT_DATA batch[5];
    PFLT copy = *f;
    ULONG declines, step;
    unsigned calls = 0;

    f->Native = 0;
    f->InvertWheel = FALSE;
    f->Pad.StickNoScroll = 0;
    f->StickTp.Variant = TP_VARIANT_IBM;
    for (step = 1; step <= 5; step++) for (declines = 0; declines < 4; declines++) {
        memset(batch, 0, sizeof(batch));
        batch[0].ButtonFlags = UMOU_LEFT_DOWN;
        batch[1].ButtonFlags = UMOU_MIDDLE_DOWN;
        batch[2].ButtonFlags = UMOU_LEFT_UP;
        batch[3].ButtonFlags = UMOU_MIDDLE_UP;
        batch[4].ButtonFlags = UMOU_RIGHT_DOWN;
        UpperTakenCount = 0;
        ChannelMouseCalls = 0;
        Check(StickBatch(Dev, batch, 5, declines, step) == 5 && UpperTakenCount == 6 &&
              memcmp(UpperTaken, want, sizeof(want)) == 0, "stick click: press and release in order, once");
        if (calls == 0) calls = ChannelMouseCalls;
        Check(ChannelMouseCalls == calls && calls == 6, "stick click: the channel sees each packet once");
        Check(!f->Scroll.Held && f->Routed == 0, "stick click: nothing is left behind");
    }

    /* the class declines between the press and its release only */
    memset(batch, 0, sizeof(batch));
    batch[0].ButtonFlags = UMOU_MIDDLE_DOWN;
    UpperTakenCount = 0;
    ChannelMouseCalls = 0;
    StickBatch(Dev, batch, 1, 0, 1);
    batch[1].ButtonFlags = UMOU_MIDDLE_UP;
    Check(StickBatch(Dev, batch + 1, 1, 2, 1) == 1 && UpperTakenCount == 3 &&
          UpperTaken[1] == UMOU_MIDDLE_DOWN && UpperTaken[2] == UMOU_MIDDLE_UP,
          "stick click: a declined press is offered again");
    Check(ChannelMouseCalls == 3, "stick click: the channel sees a declined press once");
    /* a press that scrolled is no click */
    memset(batch, 0, sizeof(batch));
    batch[0].ButtonFlags = UMOU_MIDDLE_DOWN;
    batch[1].LastY = -2 * STICK_SCROLL_STEP;
    batch[2].ButtonFlags = UMOU_MIDDLE_UP;
    UpperTakenCount = 0;
    Check(StickBatch(Dev, batch, 3, 0, 5) == 3 && UpperTakenCount == 3 && UpperTaken[1] == UMOU_WHEEL &&
          (SHORT)batch[1].ButtonData == 240 && batch[1].LastY == 0 && UpperTaken[0] == 0 && UpperTaken[2] == 0,
          "stick click: a press that scrolled gives the wheel and no click");
    *f = copy;
}

/* Record 0048: a changed StickMiddleScroll waits for the middle button. */
static void CheckPs2StickReload(PFLT *f)
{
    static struct rdch_reload r;
    PFLT copy = *f, *active = ActivePad;

    ActivePad = f;
    f->Prev = 0;
    f->Pad.StickButtons = 0;
    f->Pad.StickMid = 0;
    f->PressRouted = FALSE;
    f->Routed = 0;
    f->Pad.StickNoScroll = 0;
    f->Scroll.Held = 1;
    StickScrollOff = 1;
    RdcSetSerial += 2;
    FilterSettingsAgain(f);
    rdch_reload_init(&r, 0);
    r.took = RDCH_RL_G_STICK;
    NtReload(&r);
    Check(!f->Pad.StickNoScroll && (r.flags & RDCH_RL_F_LATER), "stick reload: a held middle button keeps its meaning");
    rdch_reload_init(&r, 0);
    r.took = RDCH_RL_G_PAD;
    NtReload(&r);
    Check(!(r.flags & RDCH_RL_F_LATER), "stick reload: nothing of the stick changed");
    f->Scroll.Held = 0;
    FilterSettingsAgain(f);
    rdch_reload_init(&r, 0);
    r.took = RDCH_RL_G_STICK;
    NtReload(&r);
    Check(f->Pad.StickNoScroll && !(r.flags & RDCH_RL_F_LATER), "stick reload: then the new value is there");
    StickScrollOff = 0;
    RdcSetSerial += 2;
    FilterSettingsAgain(f);
    Check(!f->Pad.StickNoScroll, "stick reload: and back");
    ActivePad = active;
    *f = copy;
}

static BOOLEAN UpperHook(PVOID Ctx, PMOUSE_INPUT_DATA Input, POUTPUT_PACKET Output, UCHAR Status,
                         PUCHAR Byte, PBOOLEAN Continue, PMOUSE_STATE State, PMOUSE_RESET_SUBSTATE Reset)
{
    (void)Input; (void)Output; (void)Status; (void)Byte; (void)Continue; (void)State; (void)Reset;
    if (Ctx == &HookCalls)
        HookCalls++;
    return TRUE;
}

static BOOLEAN MouseByte(PINTERNAL_I8042_HOOK_MOUSE Hook, UCHAR Byte, PMOUSE_STATE State)
{
    BOOLEAN pass = TRUE;

    Hook->IsrRoutine(Hook->Context, NULL, NULL, 0, &Byte, &pass, State, NULL);
    return pass;
}

#ifdef TEST_STATUS_INTEGRATION
DECLSPEC_IMPORT PVOID NTAPI ConvertThreadToFiber(PVOID);
DECLSPEC_IMPORT PVOID NTAPI CreateFiber(ULONG, VOID (NTAPI *)(PVOID), PVOID);
DECLSPEC_IMPORT VOID NTAPI SwitchToFiber(PVOID);
DECLSPEC_IMPORT VOID NTAPI DeleteFiber(PVOID);

#include "rdchstat.c"

typedef struct {
    BOOLEAN Deleted;
} CTL_EXTENSION;

typedef struct {
    IRP Irp;
    UCHAR Buffer[RDCH_ST_HEADER_SIZE + RDCH_ST_ENTRY_SIZE];
    ULONG Session;
    BOOLEAN Done;
} STATUS_READER;

static STATUS_READER StatusReaders[2];
static KEVENT StatusGate;
static struct rdch_st_state StatusState;
static PVOID StatusMain;
static BOOLEAN StatusHolding, StatusSampled, StatusWaiting;
static ULONG TestConsole;

static ULONG ConsoleSession(void) { return TestConsole; }

static NTSTATUS NTAPI StatusRequestor(PIRP Irp, PULONG Session)
{
    *Session = StatusReaders[Irp == &StatusReaders[1].Irp].Session;
    return STATUS_SUCCESS;
}

#define IoGetRequestorSessionId StatusRequestor
static ULONG NextConsoleEpoch(ULONG Epoch) { return ++Epoch ? Epoch : 1; }
static BOOLEAN StatusNotificationsArmed(void) { return TRUE; }
#include "statussession.inc"
#undef IoGetRequestorSessionId

static NTSTATUS StatusWait(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode,
                           BOOLEAN Alert, PLARGE_INTEGER Timeout)
{
    Check(Object == &StatusGate && Reason == Executive && Mode == KernelMode &&
          !Alert && !Timeout && Irql == PASSIVE_LEVEL && !WdmMutexDepth,
          "Status gate wait precedes provider lock");
    while (StatusHolding) {
        StatusWaiting = TRUE;
        SwitchToFiber(StatusMain);
    }
    StatusHolding = TRUE;
    return STATUS_SUCCESS;
}

static LONG StatusRelease(PKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    Check(Event == &StatusGate && StatusHolding && !Increment && !Wait && !WdmMutexDepth,
          "Status releases gate after dropping provider lock");
    StatusHolding = FALSE;
    return 0;
}

static ULONG StatusSampleRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count = NtStatusRows(Rows, Max);

    Check(StatusHolding && !WdmMutexDepth, "real provider sampled under the Status gate");
    if (!StatusSampled) {
        StatusSampled = TRUE;
        SwitchToFiber(StatusMain);
    }
    return count;
}

#undef KeWaitForSingleObject
#undef KeSetEvent
#undef KeGetCurrentIrql
#define KeWaitForSingleObject StatusWait
#define KeSetEvent StatusRelease
#define KeGetCurrentIrql() Irql
#define UsbMemCpy memcpy
#define NtStatusRows StatusSampleRows
#include "statusdispatch.inc"
#undef NtStatusRows
#undef UsbMemCpy
#undef KeGetCurrentIrql
#undef KeSetEvent
#undef KeWaitForSingleObject
#define KeSetEvent FakeSetEvent
#define KeWaitForSingleObject FakeWait

static VOID NTAPI ReadRealStatus(PVOID Arg)
{
    STATUS_READER *reader = Arg;
    const CTL_EXTENSION ext = { FALSE };

    reader->Irp.AssociatedIrp.SystemBuffer = reader->Buffer;
    Check(ControlStatus(&reader->Irp, sizeof(reader->Buffer), &ext) == STATUS_SUCCESS,
          "real provider Status read succeeds");
    reader->Done = TRUE;
    SwitchToFiber(StatusMain);
}

static void StopWithStatusReaders(PDEVICE_OBJECT Dev)
{
    PVOID first, second;

    rdch_st_init(&StatusState, 0);
    memset(StatusReaders, 0, sizeof(StatusReaders));
    TestConsole = StatusReaders[0].Session = 1;
    StatusReaders[1].Session = 2;
    StatusSampled = StatusWaiting = FALSE;
    StatusMain = ConvertThreadToFiber(NULL);
    first = CreateFiber(0, ReadRealStatus, &StatusReaders[0]);
    second = CreateFiber(0, ReadRealStatus, &StatusReaders[1]);
    Check(StatusMain && first && second, "create two Status readers");
    if (StatusMain && first && second) {
        SwitchToFiber(first);
        Check(StatusSampled && !StatusReaders[0].Done && StatusHolding,
              "first reader holds the gate after real provider sampling");
        SwitchToFiber(second);
        Check(StatusWaiting && !StatusReaders[1].Done, "second reader waits for publication");
        TestConsole = 2;
        Send(Dev, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
        Check(!ActivePad && !WdmMutexDepth, "real filter stops while the first reader holds the gate");
        SwitchToFiber(first);
        Check(StatusReaders[0].Done && !StatusHolding &&
              StatusReaders[0].Irp.IoStatus.Information == sizeof(StatusReaders[0].Buffer) &&
              (StatusReaders[0].Buffer[8] & RDCH_ST_F_WITHHELD),
              "sampled row publishes first and handoff withholds its activity");
        SwitchToFiber(second);
        Check(StatusReaders[1].Done && StatusReaders[1].Irp.IoStatus.Information ==
              RDCH_ST_HEADER_SIZE && !(StatusReaders[1].Buffer[8] & RDCH_ST_F_WITHHELD),
              "active second reader publishes the post-stop census");
    } else {
        Send(Dev, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    }
    if (first) DeleteFiber(first);
    if (second) DeleteFiber(second);
}
#endif
/* The class and i8042 requests carry pointers: neither kept nor passed down
   unless they are internal device control from kernel mode. */
static void CheckFilterRefusals(PDEVICE_OBJECT dev, PFLT *f, PDEVICE_OBJECT pdo)
{
    static const ULONG codes[] = {
        IOCTL_INTERNAL_MOUSE_CONNECT, IOCTL_INTERNAL_MOUSE_DISCONNECT, IOCTL_INTERNAL_MOUSE_ENABLE,
        IOCTL_INTERNAL_MOUSE_DISABLE, IOCTL_INTERNAL_I8042_HOOK_MOUSE,
        IOCTL_INTERNAL_I8042_MOUSE_START_INFORMATION,
        CTL_CODE(FILE_DEVICE_MOUSE, 0x0FFE, METHOD_NEITHER, FILE_ANY_ACCESS),   /* one no table names */
    };
    static const char *names[] = {
        "CONNECT", "DISCONNECT", "ENABLE", "DISABLE", "ISR hook", "start information",
        "unlisted METHOD_NEITHER request",
    };
    static const struct { UCHAR major; KPROCESSOR_MODE mode; NTSTATUS expected; const char *how; } ways[] = {
        { IRP_MJ_DEVICE_CONTROL, UserMode, STATUS_ACCESS_DENIED, "user device control" },
        { IRP_MJ_DEVICE_CONTROL, KernelMode, STATUS_INVALID_DEVICE_REQUEST, "kernel device control" },
        { IRP_MJ_INTERNAL_DEVICE_CONTROL, UserMode, STATUS_ACCESS_DENIED, "user-mode internal request" },
    };
    CONNECT_DATA connect;
    INTERNAL_I8042_HOOK_MOUSE hook;
    INTERNAL_I8042_START_INFORMATION info;
    PVOID buffer;
    ULONG length;
    MOUSE_ATTRIBUTES a;
    char what[160];
    ULONG i, w, calls, done;

    for (i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        for (w = 0; w < sizeof(ways) / sizeof(ways[0]); w++) {
            connect.ClassDeviceObject = pdo;
            connect.ClassService = (PVOID)UpperClassService;
            hook.Context = &HookCalls;
            hook.IsrRoutine = UpperHook;
            info.Size = sizeof(info);
            info.InterruptObject = (PKINTERRUPT)pdo;
            buffer = i == 4 ? (PVOID)&hook : i == 5 ? (PVOID)&info : (PVOID)&connect;
            length = i == 4 ? sizeof(hook) : i == 5 ? sizeof(info) : sizeof(connect);
            calls = LowerCalls;
            done = Completions;
            sprintf(what, "filter: %s %s is refused, completed once, kept nowhere and not passed down",
                    ways[w].how, names[i]);
            Check(MouseIoctlMode(dev, codes[i], buffer, length, ways[w].major, ways[w].mode) == ways[w].expected &&
                  LowerCalls == calls && Completions == done + 1 && f->Upper.ClassService == NULL && f->Upper.ClassDeviceObject == NULL &&
                  f->UpperIsr == NULL && f->UpperCtx == NULL && !f->Hooked && f->Int == NULL &&
                  connect.ClassDeviceObject == pdo && connect.ClassService == (PVOID)UpperClassService &&
                  hook.IsrRoutine == UpperHook && hook.Context == &HookCalls,
                  what);
        }
    }
    calls = LowerCalls;
    Check(MouseIoctlMode(dev, IOCTL_MOUSE_QUERY_ATTRIBUTES, &a, sizeof(a),
                         IRP_MJ_INTERNAL_DEVICE_CONTROL, UserMode) == STATUS_SUCCESS && LowerCalls == calls + 1,
          "filter: mouclass's buffered attribute query for a user-mode caller still goes down");
    for (i = 1; i <= 3; i++) {
        calls = LowerCalls;
        done = Completions;
        sprintf(what, "filter: kernel internal %s goes down to i8042prt and is not completed by the filter", names[i]);
        Check(MouseIoctl(dev, codes[i], NULL, 0) == STATUS_SUCCESS && LowerCalls == calls + 1 &&
              Completions == done &&
              f->Upper.ClassService == NULL && !f->Hooked, what);
    }
}

static void CheckPs2Dispatch(void)
{
    DEVICE_OBJECT pdo = { 0 };
    INTERNAL_I8042_HOOK_MOUSE hook = { 0 };
    INTERNAL_I8042_START_INFORMATION info = { 0 };
    CONNECT_DATA connect, again;
    MOUSE_STATE state = MouseResetting;
    PDEVICE_OBJECT dev;
    WDM_EXT *x;
    PFLT *f;
    ULONG head, consumed;
    MOUSE_INPUT_DATA packet = { 0 }, batch[4] = { 0 };
    DEVICE_OBJECT secondPdo = { 0 };
    PDEVICE_OBJECT second;
    struct rdch_st_row row;

    Setup(WDM_FILTER);
    UsePs2 = TRUE;
    SelectedImage = &Ps2Image;
    ImageRoles = WdmRoles;
    pdo.DeviceType = FILE_DEVICE_MOUSE;
    PropertyFails = TRUE;
    Check(Extension.AddDevice(&DriverObject, &pdo) == STATUS_SUCCESS && NumFdos == 0,
          "filter AddDevice skips a property read failure");
    PropertyFails = FALSE;
    AllocFails = TRUE;
    Check(Extension.AddDevice(&DriverObject, &pdo) == STATUS_SUCCESS && NumFdos == 0,
          "filter AddDevice skips an ID allocation failure");
    AllocFails = FALSE;
    CreateFails = TRUE;
    Check(Extension.AddDevice(&DriverObject, &pdo) == STATUS_SUCCESS && NumFdos == 0,
          "filter AddDevice skips a device creation failure");
    CreateFails = FALSE;
    AttachFails = TRUE;
    Check(Extension.AddDevice(&DriverObject, &pdo) == STATUS_SUCCESS && LiveDevices == 0 && Attached == 0,
          "filter AddDevice deletes the unattached FDO");
    AttachFails = FALSE;
    InvertWheel = 1;
    dev = Add(&pdo);
    x = (WDM_EXT *)dev->DeviceExtension;
    f = (PFLT *)(x + 1);

    connect.ClassDeviceObject = &pdo;
    connect.ClassService = (PVOID)UpperClassService;
    again = connect;
    CheckFilterRefusals(dev, f, &pdo);
    Check(MouseIoctl(dev, IOCTL_INTERNAL_MOUSE_CONNECT, &connect, sizeof(connect)) == STATUS_SUCCESS &&
          connect.ClassDeviceObject == dev && connect.ClassService == (PVOID)FltService,
          "first CONNECT installs the real filter class callback");
    Check(MouseIoctl(dev, IOCTL_INTERNAL_MOUSE_CONNECT, &again, sizeof(again)) == STATUS_SHARING_VIOLATION &&
          again.ClassDeviceObject == &pdo && f->Upper.ClassDeviceObject == &pdo,
          "second CONNECT is refused without replacing the first connection");
    ChannelMouseCalls = 0;
    Out(f, 0, 0, 0, 1, -2);
    Check(ChannelMouseCalls == 1 && ChannelMouseFlags == (UMOU_WHEEL | UMOU_MIDDLE_DOWN),
          "PS2 channel receives native pad wheel and buttons");
    Check(ChannelWheel == -1 && ChannelPan == 2 && UpperWheel[0] == -120 && UpperWheel[1] == 240,
          "PS2 channel inverts native pad wheel and pan before helper and class routing");
    packet.ButtonFlags = UMOU_WHEEL | UMOU_B4_DOWN;
    packet.ButtonData = 120;
    FltService(dev, &packet, &packet + 1, &consumed);
    Check(ChannelMouseCalls == 2 && ChannelMouseFlags == (UMOU_WHEEL | UMOU_B4_DOWN),
          "PS2 channel receives filter service wheel and buttons");
    Check(ChannelWheel == -1 && UpperWheel[0] == -120,
          "PS2 channel inverts the i8042prt wheel before helper and class routing");

    packet.Flags = MOUSE_MOVE_ABSOLUTE;
    packet.ButtonFlags = UMOU_WHEEL;
    packet.ButtonData = 120;
    FltService(dev, &packet, &packet + 1, &consumed);
    Check(ChannelWheel == 1 && UpperWheel[0] == 120,
          "PS2 channel leaves an absolute packet's wheel alone");

    packet.Flags = MOUSE_MOVE_RELATIVE;
    packet.ButtonFlags = MOUSE_HWHEEL;
    packet.ButtonData = (USHORT)(SHORT)-150;
    FltService(dev, &packet, &packet + 1, &consumed);
    Check(ChannelPan == 1 && UpperWheel[0] == 150,
          "PS2 channel inverts i8042prt pan before helper and class routing");

    ChannelMouseCalls = 0;
    batch[0].ButtonFlags = UMOU_B4_UP;
    batch[0].ButtonData = 7;
    batch[1].ButtonFlags = UMOU_MIDDLE_DOWN | MOUSE_HWHEEL;
    batch[1].ButtonData = (USHORT)(SHORT)-150;
    batch[2].ButtonFlags = UMOU_MIDDLE_UP;
    batch[3].ButtonFlags = UMOU_B4_DOWN;
    FltService(dev, batch, batch + 3, &consumed);
    Check(consumed == 1 && ChannelMouseCalls == 3, "PS2 channel retry first batch routes every packet once");
    Check(UpperWheel[0] == 7 && UpperWheel[1] == 150,
          "PS2 channel inverts the full i8042prt pan delta and leaves non-wheel data alone");
    UpperConsumes = 0;
    FltService(dev, batch + 1, batch + 3, &consumed);
    Check(consumed == 0 && ChannelMouseCalls == 3, "PS2 channel retry full class queue retains the routed prefix");
    UpperConsumes = 1;
    FltService(dev, batch + 1, batch + 2, &consumed);
    Check(consumed == 1 && ChannelMouseCalls == 3, "PS2 channel retry short prefix does not repeat its transition");
    Check(UpperWheel[0] == 150, "PS2 channel retry does not invert the unconsumed pan again");
    UpperConsumes = 2;
    FltService(dev, batch + 2, batch + 4, &consumed);
    Check(consumed == 2 && ChannelMouseCalls == 4 && ChannelMouseFlags == UMOU_B4_DOWN,
          "PS2 channel retry remaining tail routes only the new transition");
    UpperConsumes = 1;
    InvertWheel = 0;
    CheckPs2StickClick(dev, f);
    CheckPs2StickReload(f);

    hook.Context = &HookCalls;
    hook.IsrRoutine = UpperHook;
    Check(MouseIoctl(dev, IOCTL_INTERNAL_I8042_HOOK_MOUSE, &hook, sizeof(hook)) == STATUS_SUCCESS &&
          hook.IsrRoutine == IsrHook && hook.Context == f, "hook IOCTL installs the real ISR hook");
    Check(MouseIoctl(dev, IOCTL_INTERNAL_I8042_HOOK_MOUSE, &hook, sizeof(hook)) == STATUS_SUCCESS &&
          f->UpperIsr == UpperHook, "a repeated hook retains the original ISR");
    secondPdo.DeviceType = FILE_DEVICE_MOUSE;
    second = Add(&secondPdo);
    Inventory = 2;
    Send(dev, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    Send(second, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    Check(((WDM_EXT *)second->DeviceExtension)->RoleStarted, "second PS/2 filter enters the host list");
    Check(!RunService(Now) && Running && ActivePad == f, "plain mouse runs without fast polling");

    Now = 501;
    RunService(Now);
    Check(f->Kick && !f->Detections, "Windows 2000 worker requests an ACK");
    Check(!MouseByte(&hook, 0xFA, NULL) && !f->Kick && f->Detections == 1 && HookCalls == 1,
          "active kick ACK runs detection and chains the upper ISR");
    HistoryLogs = 0;
    UsbDebugLevel = LOG_DBG;
    RunService(Now);
    Check(HistoryLogs == 0, "relative detection omits the empty debug history");
    f->Native = 1;
    Check(RunService(Now), "native pad requests fast polling");
    Check(!MouseByte(&hook, 0x08, NULL) && f->Head == 1 && f->Ring[0] == 0x08,
          "active native ISR queues a byte");
    f->Tail = (f->Head + 1) % RING;
    Check(!MouseByte(&hook, 0x09, NULL) && f->Head == 1, "full native ring drops the new byte");
    f->Tail = f->Head;
    Check(f->NHist == 0, "PS2 history excludes bytes without a proven AUX source");
    {
        BOOLEAN pass = TRUE;
        UCHAR byte = 0x08;

        hook.IsrRoutine(hook.Context, NULL, NULL, 0x20, &byte, &pass, NULL, NULL);
        Check(!pass && f->NHist == 1 && (f->Hist[0] & 0xFF) == 0x08,
              "PS2 history retains proven native AUX data");
    }

    {
        BOOLEAN pass = TRUE;
        UCHAR byte = 0x09;

        f->NHist = (ULONG)-1;
        hook.IsrRoutine(hook.Context, NULL, NULL, 0x20, &byte, &pass, NULL, NULL);
        f->LogDue = 1;
        RunService(Now);
        Check(f->NHist == 0 && HistoryLogs == 1 && (f->Hist[15] & 0xFF) == 9,
              "debug history survives the total byte count wrapping");
        UsbDebugLevel = 0;
    }

    info.Size = sizeof(info);
    info.InterruptObject = (PKINTERRUPT)&pdo;
    Check(MouseIoctl(dev, IOCTL_INTERNAL_I8042_MOUSE_START_INFORMATION, &info, sizeof(info)) == STATUS_SUCCESS &&
          f->Int == info.InterruptObject, "start information stores the XP interrupt object");
    Send(dev, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    Check(NextPower == 1 && PowerStates == 0, "filter D3 advances the power IRP without publishing a power state");
    Check(x->Sleeping && f->Int == info.InterruptObject && !RunService(Now),
          "D3 pauses fast polling and retains the interrupt object");
    head = f->Head;
    Check(!MouseByte(&hook, 0x08, NULL) && f->Head == head, "sleeping native ISR keeps the ring unchanged");
    f->Kick = 1;                       /* ACK races suspend after the ISR observes Kick */
    Check(!MouseByte(&hook, 0xFA, NULL) && !f->Kick && f->Detections == 1,
          "late kick ACK does not detect while sleeping");

    Send(dev, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    Check(NextPower == 2 && PowerStates == 0, "filter D0 advances the power IRP without publishing a power state");
    f->StickStatus = 7;                /* as a stick alone had been identified */
    Check(MouseByte(&hook, 0xAA, &state) && !f->Native && !f->Kick && f->Pending && f->Head == head,
          "MouseResetting returns to relative mode and schedules detection");
    Check(!f->StickStatus, "a mouse reset drops the Status row of a stick alone");
    RunService(Now);
    Now += 501;
    {
        /* the suspend and the resume took the lock too */
        ULONG before = Synchronizations;

        Check(!RunService(Now) && Synchronizations == before + 1 && f->Detections == 2 && !f->Kick,
              "XP reuses the interrupt object for synchronized detection after D0");
    }

    CheckPs2OwnerRecovery(f);
    CheckPs2RestoreBudget(f);
    CheckPs2Keyboard(f);
    CheckPs2RestoreStick(f);
    CheckPs2StickAlone(x, f);
    CheckPs2RestoreLost(f);
    CheckPs2RestoreFaults(f);
    CheckPs2ResetBudget(f);
    CheckPs2LostResetAck(f);

    x->Gone = TRUE;                    /* removal has marked the devnode before stop takes the mutex */
    DeviceSleep(x);
    Check(!x->Sleeping && Sleeping == 0 && !Paused, "a gone, still-started devnode cannot enter sleep");
    x->Gone = FALSE;
    RecordPadDetection(f, FALSE);
    rdch_live.on = 0;
    Check(NtStatusRows(&row, 1) == 1, "Status sees the selected live PS/2 filter");
    f->RestorePending = f->ResetDebt = 0;
    f->Native = TRUE;
#ifdef TEST_STATUS_INTEGRATION
    CheckPs2FrameEpochs(f, &hook);
#else
    PadStatusPackets = TRUE;
    MouseByte(&hook, 1, NULL);
    RunService(Now);
    Check(NtStatusRows(&row, 1) == 1 &&
          (row.state & (RDCH_ST_S_ENABLED | RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING)) ==
          (RDCH_ST_S_ENABLED | RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING),
          "PS/2 Status sees a decoded down");
    ++TwdmConsoleEpoch;
    RunService(Now);
    MouseByte(&hook, 2, NULL);
    RunService(Now);
    Check(NtStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_TOUCHING),
          "PS/2 idle and partial input cannot renew activity after handoff");
    MouseByte(&hook, 1, NULL);
    RunService(Now);
    Check(NtStatusRows(&row, 1) == 1 && (row.state & RDCH_ST_S_TOUCHING),
          "PS/2 new decoded frame admits activity after handoff");
    MouseByte(&hook, 0, NULL);
    RunService(Now);
    Check(NtStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_TOUCHING),
          "PS/2 decoded lift clears activity");
    MouseByte(&hook, 3, NULL);
    RunService(Now);
    PadStatusFlush = TRUE;
    RunService(Now);
    Check(NtStatusRows(&row, 1) == 1 && (row.state & RDCH_ST_S_TOUCHING),
          "PS/2 delayed ALPS frame publishes activity in its wire epoch");
    PadStatusFlush = FALSE;
    MouseByte(&hook, 3, NULL);
    RunService(Now);
    ++TwdmConsoleEpoch;
    PadStatusFlush = TRUE;
    RunService(Now);
    Check(NtStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_TOUCHING),
          "PS/2 delayed ALPS frame cannot cross a console handoff");
    PadStatusPackets = PadStatusFlush = FALSE;
    {
        struct rdch_st_row rows[2];
        TestPadStick = TRUE;
        Check(NtStatusRows(rows, 2) == 2 && rows[0].kind == RDCH_ST_KIND_PAD &&
              rows[1].kind == RDCH_ST_KIND_STICK && rows[1].id == rows[0].id &&
              rows[1].generation == rows[0].generation &&
              (rows[1].state & RDCH_ST_S_ENABLED) && !(rows[1].state & RDCH_ST_S_TOUCHING) &&
              !rows[1].caps && !rows[1].fit_required, "PS/2 Status adds the stick beside its pad");
        Check(NtStatusRows(rows, 1) == 1 && rows[0].kind == RDCH_ST_KIND_PAD,
              "a one-row Status buffer keeps the pad row");
        TestStickTouching = TRUE;
        f->Pad.StickEpoch = TwdmStatusConsoleEpoch(NULL);
        Check(NtStatusRows(rows, 2) == 2 && (rows[1].state & RDCH_ST_S_TOUCHING) &&
              !(rows[0].state & RDCH_ST_S_TOUCHING), "PS/2 stick motion is its own activity");
        /* A detection in flight: the last coherent rows, without activity. */
        f->DetectSeq = 1;
        Check(NtStatusRows(rows, 2) == 2 && rows[0].kind == RDCH_ST_KIND_PAD &&
              rows[1].kind == RDCH_ST_KIND_STICK && !(rows[1].state & RDCH_ST_S_TOUCHING),
              "a Status read during detection repeats the last coherent pad and stick");
        f->DetectSeq = 0;
        f->Pad.StickEpoch = 0;
        Check(NtStatusRows(rows, 2) == 2 && !(rows[1].state & RDCH_ST_S_TOUCHING),
              "PS/2 stick activity cannot cross a console handoff");
        f->Pad.StickEpoch = TwdmStatusConsoleEpoch(NULL);
        f->RestorePending = 1;
        Check(NtStatusRows(rows, 2) == 2 && !(rows[1].state & (RDCH_ST_S_ENABLED | RDCH_ST_S_TOUCHING)) &&
              (rows[1].reason & RDCH_ST_R_DEVICE_FAULT), "the stick shares its pad's route fault");
        f->RestorePending = 0;
        TestPadStick = FALSE;
        Check(NtStatusRows(rows, 2) == 1, "no stick evidence publishes no stick row");
        TestStickTouching = FALSE;
    }
#endif
    f->RestorePending = 1;
    Check(NtStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_ENABLED) &&
          (row.reason & RDCH_ST_R_DEVICE_FAULT), "PS/2 restore pending reports a disabled fault");
    f->RestorePending = 0;
    f->ResetDebt = 1;
    Check(NtStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_ENABLED) &&
          (row.reason & RDCH_ST_R_DEVICE_FAULT), "PS/2 reset debt reports a disabled fault");
    f->ResetDebt = 0;
    {
        /* A TrackPoint alone: no touch pad was detected (PadStatus 0). */
        ULONG status = f->PadStatus, alone = f->StickStatus;
        BOOLEAN native = (BOOLEAN)(f->Native != 0);
        UCHAR variant = f->StickTp.Variant, start = f->StickTp.Start;

        f->PadStatus = 0;
        f->Native = 0;
        f->StickTp.Variant = 0;
        f->StickStatus = 0;
        Check(NtStatusRows(&row, 1) == 0, "a plain PS/2 mouse publishes no row");
        {
            struct rdch_live_row live[2];
            MOUSE_INPUT_DATA packet;

            RtlZeroMemory(&packet, sizeof(packet));
            packet.ButtonFlags = 1;
            packet.LastX = 9;
            rdch_live.on = 0;
            LivePacket(&packet);
            Check(NtLiveRows(live, 2) == 1 && live[0].kind == RDCH_LV_KIND_MOUSE && live[0].id == RDCH_LV_ID_MOUSE &&
                  !live[0].events && !live[0].hw_buttons, "live: a plain mouse has a row, and nothing unasked");
            rdch_live_ask(&rdch_live, OsTimeMs(), TwdmConsoleEpoch);
            LivePacket(&packet);
            packet.ButtonFlags = 4;
            packet.LastX = -2;
            LivePacket(&packet);
            Check(NtLiveRows(live, 2) == 1 && live[0].hw_buttons == 3 && live[0].sum_x == 7 && live[0].dx == -2 &&
                  live[0].presses[0] == 1 && live[0].presses[1] == 1, "live: a mouse's buttons and motion");
            packet.ButtonFlags = 2;
            packet.LastX = 0;
            LivePacket(&packet);
            Check(NtLiveRows(live, 2) == 1 && live[0].hw_buttons == 2, "live: a button let go");
            x->Gone = TRUE;
            Check(NtLiveRows(live, 2) == 0, "live: a gone mouse has no row");
            x->Gone = FALSE;
            rdch_live.on = 0;
        }
        f->StickTp.Variant = TP_VARIANT_IBM;
        f->StickTp.Start = 0;
        f->StickStatus = 3;
        Check(NtStatusRows(&row, 1) == 1 && row.kind == RDCH_ST_KIND_STICK && row.id == 1 &&
              row.generation == 3 && (row.state & RDCH_ST_S_ENABLED) &&
              !(row.state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_ACTIVITY_AVAILABLE)) &&
              (row.reason & RDCH_ST_R_ACTIVITY_UNAVAILABLE) && !row.caps && !row.fit_required,
              "a stick alone publishes one stick row");
        {
            struct rdch_live_row live[2];

            Check(NtLiveRows(live, 2) == 1 && live[0].kind == RDCH_LV_KIND_STICK && live[0].generation == 3 &&
                  (live[0].flags & RDCH_LV_S_IBM_STICK), "live: a stick alone has its Status row and no mouse");
        }
        Check(NtStatusRows(&row, 0) == 0, "a stick alone with no room publishes nothing");
        x->Gone = TRUE;
        Check(NtStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_ENABLED), "a gone stick is not enabled");
        x->Gone = FALSE;
        f->RestorePending = 1;
        Check(NtStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_ENABLED) &&
              (row.reason & RDCH_ST_R_DEVICE_FAULT), "a stick being restored is a fault");
        f->RestorePending = 0;
        f->StickTp.Start = TP_START_LOST;
        Check(NtStatusRows(&row, 1) == 0, "a stick lost in its set-up publishes no row");
        f->PadStatus = status;
        f->StickStatus = alone;
        f->Native = native;
        f->StickTp.Variant = variant;
        f->StickTp.Start = start;
    }
#ifdef TEST_STATUS_INTEGRATION
    StopWithStatusReaders(dev);
#else
    Send(dev, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
#endif
    Check(f->Int == NULL && Running, "filter stop discards the interrupt object while the image runs");
    Check(!ActivePad && NtStatusRows(&row, 1) == 0, "Status drops the selection as it leaves the list");
    Remove(dev);
    Check(!ActivePad && NtStatusRows(&row, 1) == 0 && LiveDevices == 1,
          "Status drops the removed selection while a second PS/2 filter remains");
    f = (PFLT *)((WDM_EXT *)second->DeviceExtension + 1);
    f->Int = info.InterruptObject;
    Send(second, IRP_MJ_SHUTDOWN, 0, 0, 0, NULL);
    Send(second, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Check(f->Int == NULL, "filter stop discards the interrupt object");
    Remove(second);
    Check(LiveDevices == 0, "PS/2 dispatch leaves no FDO");
}

static void ChildIrp(PIRP Irp, PIO_STACK_LOCATION Stack, UCHAR Minor)
{
    memset(Irp, 0, sizeof(*Irp));
    memset(Stack, 0, 3 * sizeof(*Stack));
    Irp->Tail.Overlay.CurrentStackLocation = Stack + 1;
    Irp->CurrentLocation = 2;
    Stack[1].MajorFunction = IRP_MJ_PNP;
    Stack[1].MinorFunction = Minor;
}

static void CheckOrderlyRemoval(PDEVICE_OBJECT Parent, PDEVICE_OBJECT *Children, ULONG Count, ULONG Unreported)
{
    LONG refs = References;
    ULONG i, live = LiveDevices, invalidations = Invalidations;

    Check(Send(Parent, IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE, 0, 0, NULL) == STATUS_SUCCESS,
          "idle bus accepts orderly QUERY_REMOVE");
    for (i = 0; i < Count; i++) {
        Check(Send(Children[i], IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE, 0, 0, NULL) == STATUS_SUCCESS,
              "child accepts orderly QUERY_REMOVE");
        Remove(Children[i]);
    }
    Check(References == refs && LiveDevices == live, "child REMOVE keeps PDOs on the orderly path");
    Remove(Parent);
    Check(References == refs - (LONG)(Count + Unreported) && LiveDevices == live - Count - Unreported - 1 &&
          Invalidations == invalidations, "parent REMOVE deletes every child without invalidating relations");
}

static void CheckChildren(BOOLEAN Surprise)
{
    DEVICE_OBJECT pdo = { 0 };
    PDEVICE_OBJECT parent, kbd, mouse, children[2], unreported;
    PDEVICE_RELATIONS rel;
    IO_STACK_LOCATION stack[3];
    IRP irp;
    ULONG i;
    NTSTATUS st;

    Setup(WDM_BUS);
    parent = Add(&pdo);
    st = WdmCreateChild((WDM_EXT *)parent->DeviceExtension, L"PLATTEST\\Keyboard",
                        FILE_DEVICE_KEYBOARD, &kbd);
    Check(NT_SUCCESS(st), "bus creates a keyboard child");
    Check(NT_SUCCESS(st) && (kbd->Characteristics & FILE_AUTOGENERATED_DEVICE_NAME) != 0,
          "keyboard PDO requests an autogenerated name");
    st = WdmCreateChild((WDM_EXT *)parent->DeviceExtension, L"PLATTEST\\Mouse",
                        FILE_DEVICE_MOUSE, &mouse);
    Check(NT_SUCCESS(st) && Invalidations == 2 && References == 2, "bus creates an independent mouse child");
    Check(NT_SUCCESS(st) && (mouse->Characteristics & FILE_AUTOGENERATED_DEVICE_NAME) != 0,
          "mouse PDO requests an autogenerated name");
    ChildIrp(&irp, stack, IRP_MN_QUERY_DEVICE_RELATIONS);
    stack[1].Parameters.QueryDeviceRelations.Type = BusRelations;
    Check(NT_SUCCESS(Dispatch[IRP_MJ_PNP](parent, &irp)), "bus relations reach the lower stack");
    rel = (PDEVICE_RELATIONS)irp.IoStatus.Information;
    Check(rel != NULL && rel->Count == 2 && rel->Objects[0] == kbd && rel->Objects[1] == mouse,
          "bus relations expose both children");
    for (i = 0; i < rel->Count; i++)
        FakeDeref(rel->Objects[i]);
    FakeFree(rel);

    ChildIrp(&irp, stack, IRP_MN_QUERY_ID);
    stack[1].Parameters.QueryId.IdType = BusQueryHardwareIDs;
    Check(NT_SUCCESS(Dispatch[IRP_MJ_PNP](kbd, &irp)) && irp.IoStatus.Information &&
          memcmp((PVOID)irp.IoStatus.Information, L"PLATTEST\\Keyboard\0",
                 sizeof(L"PLATTEST\\Keyboard\0")) == 0, "keyboard reports its private hardware ID");
    FakeFree((PVOID)irp.IoStatus.Information);
    stack[1].Parameters.QueryId.IdType = BusQueryCompatibleIDs;
    Check(NT_SUCCESS(Dispatch[IRP_MJ_PNP](mouse, &irp)) && irp.IoStatus.Information == 0,
          "mouse PDO exposes no compatible IDs");

    if (!Surprise) {
        Check(NT_SUCCESS(WdmCreateChild((WDM_EXT *)parent->DeviceExtension, L"PLATTEST\\Unreported",
                                      FILE_DEVICE_MOUSE, &unreported)), "bus creates an unreported child");
        children[0] = kbd;
        children[1] = mouse;
        CheckOrderlyRemoval(parent, children, RTL_NUMBER_OF(children), 1);
        return;
    }
    Send(parent, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, 0, 0, NULL);
    Check(Invalidations == 3 && References == 2, "reported children live until their remove IRPs");
    Remove(kbd);
    Remove(mouse);
    Check(References == 0, "removing both children releases the parent references");
    Remove(parent);
}


/* Exercise the real rdcsmb image with fake PCI properties and module calls. */
#ifndef CM_RESOURCE_PORT_IO
#define CM_RESOURCE_PORT_IO 1
#endif

#include "smbtp.h"
static UCHAR Mmio[32], FchPmMmio[0x100];
static ULONG FchReports, FchRanges, FchRefuseCount;
static BOOLEAN RefuseEmpty, ChangeDevicesOnReport, RemoveDiscoveryPeer;
static BOOLEAN ChangeCommandDuringFirstReport, FchCommandChanged;
static BOOLEAN FchImcCleared, LoseProvisionalIdentity;
static BOOLEAN ChangeBaseDuringCycle, ChangeImcDuringFullReport;
static BOOLEAN LoseSelectorDuringFullReport;
static BOOLEAN FailAdmissionSelector, ChangeIdentityOnPmTranslate, FchIdentityChanged;
static ULONG AdmissionSelectorReads, ProvisionalSelectorReads;
static UCHAR FchPmIndex;
static BOOLEAN FailRepeatMmioSelector;
static ULONG DiscoveryMmioSelectorReads;
#define FIXTURE_PM_INDEX_PORT (0xcd6 + 0x10)
static ULONG FchBindCalls, FchBindBase;
static BOOLEAN FchBindImc;
static PDEVICE_OBJECT CycleDevice;

static void CycleFch(PDEVICE_OBJECT device, BOOLEAN ChangeBase)
{
    WDM_EXT *x = (WDM_EXT *)device->DeviceExtension;

    Send(device, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    Check(x->Sleeping, "FCH enters D3 before admission");
    if (ChangeBase) FchPmMmio[1] = 0x0c;
    Send(device, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    Check(!x->Sleeping, "FCH returns to D0 before admission");
}

static void ChangeDiscoveryDevices(void);
static PDEVICE_OBJECT DiscoveryPdo, DiscoveryStart;
static PDEVICE_OBJECT RemoveDuringReport, SleepDuringReport;

static VOID FakeQueueClaim(PIO_WORKITEM Work, PIO_WORKITEM_ROUTINE Fn,
                           WORK_QUEUE_TYPE Queue, PVOID Context)
{
    (void)Queue;
    Check(!QueuedWork && !ClaimWorkRoutine && !ClaimWorkDevice, "queues one referenced claim worker");
    ClaimWorkDevice = (PDEVICE_OBJECT)Work;
    ClaimWorkRoutine = Fn;
    ClaimWorkContext = Context;
    References++;
}
static CM_PARTIAL_RESOURCE_DESCRIPTOR FchReport[3];

static NTSTATUS FakeReportResources(PUNICODE_STRING Class, PDRIVER_OBJECT Drv,
                                    PCM_RESOURCE_LIST List, ULONG Bytes,
                                    PDEVICE_OBJECT Dev, PCM_RESOURCE_LIST DevList,
                                    ULONG DevBytes, BOOLEAN Override, PBOOLEAN Conflict)
{
    static CM_PARTIAL_RESOURCE_DESCRIPTOR seen[RTL_NUMBER_OF(FchReport)];
    PCM_FULL_RESOURCE_DESCRIPTOR full = List->List;
    ULONG count = 0, lists, i;

    (void)Class;
    Check(!SmbGateHeld && Irql == PASSIVE_LEVEL, "reports from passive context outside the SMBus gate");
    Check(!WdmLockHeld, "reports outside the WDM mutex");
    if (SleepDuringReport) {
        PDEVICE_OBJECT device = SleepDuringReport;

        SleepDuringReport = NULL;
        Send(device, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    }
    if (RemoveDuringReport) {
        PDEVICE_OBJECT device = RemoveDuringReport;

        RemoveDuringReport = NULL;
        Check(DiscoveryDevice == device, "discovery references the FDO across PnP removal");
        Remove(device);
    }
    Check(Drv == &DriverObject && Dev == NULL && DevList == NULL && !DevBytes && !Override,
          "FCH reports exclusive claims in the driver list without override");
    Check(List->Count <= 1, "only one fixed FCH claim can be reported");
    for (lists = 0; lists < List->Count; lists++) {
        PCM_PARTIAL_RESOURCE_LIST ranges = &full->PartialResourceList;

        Check(full->InterfaceType == PCIBus && full->BusNumber == 0 && ranges->Count != 0, "each claim list names a PCI bus");
        for (i = 0; i < ranges->Count && count < RTL_NUMBER_OF(seen); i++) {
            seen[count++] = ranges->PartialDescriptors[i];
        }
        full = (PCM_FULL_RESOURCE_DESCRIPTOR)&ranges->PartialDescriptors[ranges->Count];
    }
    Check((ULONG)((PUCHAR)(List->Count ? (PVOID)full :
                           (PVOID)&List->List[0].PartialResourceList.PartialDescriptors[0]) -
                  (PUCHAR)List) == Bytes,
          "FCH reports a complete resource list");
    FchReports++;
    *Conflict = (BOOLEAN)(count ? count == FchRefuseCount : RefuseEmpty);
    if (!*Conflict) {
        FchRanges = count;
        memcpy(FchReport, seen, count * sizeof(FchReport[0]));
    }
    if (!*Conflict && count == 1 && FchReports == 1 && ChangeCommandDuringFirstReport) {
        ChangeCommandDuringFirstReport = FALSE;
        FchCommandChanged = TRUE;
    }
    if (!*Conflict && count == 3) {
        if (LoseSelectorDuringFullReport) {
            LoseSelectorDuringFullReport = FALSE;
            FchPmMmio[4] = 0xff;
        }
        if (CycleDevice) {
            PDEVICE_OBJECT device = CycleDevice;

            CycleDevice = NULL;
            CycleFch(device, ChangeBaseDuringCycle);
        }
        if (ChangeImcDuringFullReport) {
            ChangeImcDuringFullReport = FALSE;
            FchImcCleared = TRUE;
        }
    }
    if (ChangeDevicesOnReport && DiscoveryDevice) ChangeDiscoveryDevices();
    return STATUS_SUCCESS;
}

static BOOLEAN FakeTranslate(INTERFACE_TYPE BusType, ULONG Bus, PHYSICAL_ADDRESS Raw,
                             PULONG Space, PPHYSICAL_ADDRESS Translated)
{
    Check(BusType == PCIBus && Bus == 0 && FchRanges != 0,
          "FCH translates bus-zero windows after claiming them");
    if (ChangeIdentityOnPmTranslate && Raw.QuadPart == 0xfed80300UL) {
        ChangeIdentityOnPmTranslate = FALSE;
        FchIdentityChanged = TRUE;
    }
    Translated->QuadPart = Raw.QuadPart + (*Space == 0 ? 0x1000 : 0x10);
    return TRUE;
}
static ULONG Maps, Unmaps, SmbHardware, PrimaryHardware, LastSmbPort;
static BOOLEAN PaceEnabled, FineClock;
static ULONG ClockUs;
static HANDLE PaceWaiting, PaceResume, PaceThread;
static ULONG DrainWaits;
static PLAT_SMB_WINDOW PaceWindow;
static int PaceStatus;
static UCHAR PaceWire, PaceUsed, PaceRead;
HANDLE __stdcall CreateEventA(PVOID Attributes, LONG Manual, LONG Initial, const char *Name);
HANDLE __stdcall CreateThread(PVOID Attributes, SIZE_T Stack, ULONG (__stdcall *Entry)(PVOID),
                              PVOID Argument, ULONG Flags, PULONG Id);
ULONG __stdcall WaitForSingleObject(HANDLE Object, ULONG Milliseconds);
LONG __stdcall SetEvent(HANDLE Event);
LONG __stdcall CloseHandle(HANDLE Object);
static ULONG FixtureSmbPci(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Off, int Size);
KIRQL KeGetCurrentIrql(void) { return Irql; }
void OsSleepMs(ULONG ms)
{
    Now += ms;
    if (PaceThread != NULL) {
        DrainWaits++;
        Check(Maps > Unmaps, "withdrawal waits with the paced mapping still present");
        SetEvent(PaceResume);
        Check(WaitForSingleObject(PaceThread, 5000) == 0, "paced caller drains during stop");
    }
}
ULONGLONG OsTimeUs(void) { return ClockUs += 3; }
BOOLEAN OsTimeUsFine(void) { return FineClock; }
static ULONG Sections;
ULONG OsEnterHigh(void)
{
    ULONG old = Irql;
    Check(Irql <= HIGH_LEVEL - 1, "the deadline section raises from below HIGH_LEVEL");
    Irql = HIGH_LEVEL;
    Sections++;
    return old | 0x100;
}
void OsLeaveHigh(ULONG saved)
{
    Check(Irql == HIGH_LEVEL && (saved & 0x100), "the deadline section restores IRQL and interrupts");
    Irql = (KIRQL)(saved & 0xff);
}
void OsStallUs(ULONG us)
{
    FakeStall(us);
    /* Pause a paced caller only outside its deadline section, as the
       held gate keeps withdrawal out of the section itself. */
    if (PaceEnabled && Irql < HIGH_LEVEL) {
        SetEvent(PaceWaiting);
        WaitForSingleObject(PaceResume, 5000);
    }
}
UCHAR OsIn8(ULONG port)
{
    LastSmbPort = port;
    SmbHardware++;
    if (TestFch && port == FIXTURE_PM_INDEX_PORT + 1)
        return FchPmMmio[FchPmIndex];
    return 0;
}
void OsOut8(ULONG port, UCHAR value)
{
    SmbHardware++;
    if (TestFch && port == FIXTURE_PM_INDEX_PORT) FchPmIndex = value;
}
static void ChangeProvisionalFacts(void);
UCHAR OsMmioRd8(const volatile void *p)
{
    SmbHardware++;
    if (!TestFch) PrimaryHardware++;
    if (LoseProvisionalIdentity && p == FchPmMmio + 4)
        ChangeProvisionalFacts();
    if (FailAdmissionSelector && p == FchPmMmio + 4) {
        if (FchRanges == 3) {
            ++AdmissionSelectorReads;
            return 0xff;
        }
        ++ProvisionalSelectorReads;
    }
    if (FailRepeatMmioSelector && FchReports == 1 && p == FchPmMmio + 4 &&
        ++DiscoveryMmioSelectorReads > 1) return 0xff;
    return *(const volatile UCHAR *)p;
}
void OsMmioWr8(volatile void *p, UCHAR v)
{
    SmbHardware++;
    if (!TestFch) PrimaryHardware++;
    if (p == Mmio) Mmio[0] &= (UCHAR)~v;
    else {
        *(volatile UCHAR *)p = v;
        /* A paced START (in the deadline section) reports its first byte. */
        if (p == Mmio + 2 && (v & 0x40)) Mmio[0] = (UCHAR)(Irql == HIGH_LEVEL ? 0x81 : 1);
    }
}
static PVOID FakeMap(PHYSICAL_ADDRESS Address, SIZE_T Bytes, MEMORY_CACHING_TYPE Type)
{
    (void)Type;
    SmbHardware++;
    if (TestFch) {
        Check(Address.QuadPart == 0xFED81300 && Bytes == sizeof(FchPmMmio),
              "FCH maps translated PM MMIO");
        Maps++;
        return FchPmMmio;
    }
    Check(Address.HighPart == 1 && Address.LowPart == 0x80000000 && Bytes == sizeof(Mmio),
          "SMBus maps only the assigned translated MMIO window");
    Maps++;
    return Mmio;
}

static VOID FakeUnmap(PVOID Address, SIZE_T Bytes)
{
    Check(TestFch ? Address == FchPmMmio && Bytes == sizeof(FchPmMmio) :
                    Address == Mmio && Bytes == sizeof(Mmio), "SMBus releases the mapped window");
    Unmaps++;
}

#define IoReportResourceUsage FakeReportResources
#define HalTranslateBusAddress FakeTranslate
#define MmMapIoSpace FakeMap
#define MmUnmapIoSpace FakeUnmap
#define PlatImage SmbImage
#define WdmRoles SmbRoles
#define WdmEnumerators SmbEnumerators
#define MouseId SmbMouseId
#define Service SmbService
#undef MmioRd8
#undef MmioWr8
#define MmioRd8 OsMmioRd8
#define MmioWr8 OsMmioWr8
#define PlatSmbOwner UnqualifiedSmbOwner
static VOID RefClaimDevice(PVOID object)
{
    if (InSmbWork) {
        Check(!RetryReference && object == ClaimWorkDevice,
              "takes one reference to the work item's device for retries");
        RetryReference = object;
    } else {
        Check(!DiscoveryDevice, "one FDO reference covers discovery");
        DiscoveryDevice = object;
    }
    FakeRef(object);
}
#undef ObReferenceObject
#define ObReferenceObject RefClaimDevice
#include "twdmsmbids.inc"
#undef ObReferenceObject
#define ObReferenceObject FakeRef
#undef IoQueueWorkItem
#define IoQueueWorkItem FakeQueueWork
#undef PlatSmbOwner

static void ChangeProvisionalFacts(void)
{
    SMB_OWNER *owner = FchOwner();

    LoseProvisionalIdentity = FALSE;
    Check(owner && owner->Published && owner->Preparing && owner->Mapping[PLAT_SMB_PM_MMIO].Owner,
          "case (e) changes identity inside the mapped provisional lease");
    /* Distinguish the desired snapshot from the allocator's accepted one. */
    if (owner) owner->Claim.Imc = TRUE;
    FchCommandChanged = TRUE;
}

static void RunReportWork(void)
{
    PWORK_QUEUE_ITEM work = QueuedWork;
    PIO_WORKITEM_ROUTINE claim = ClaimWorkRoutine;

    QueuedWork = NULL;
    ClaimWorkRoutine = NULL;
    InSmbWork = TRUE;
    if (work) work->WorkerRoutine(work->Parameter);
    if (claim) {
        PDEVICE_OBJECT dev = ClaimWorkDevice;

        claim(dev, ClaimWorkContext);
        ClaimWorkDevice = NULL;
        References--;
        if (ClaimDeletePending && dev != RetryReference) {
            ClaimDeletePending = FALSE;
            FakeDelete(dev);
        }
    }
    InSmbWork = FALSE;
}

static void FireReserveTimer(void)
{
    Check(!QueuedWork && !ClaimWorkRoutine && ReserveArmed, "only one reservation timer is pending");
    RetrySignaled = TRUE;
    WdmSmbWait(&NtWorkerEvent, NULL);
    Check(ClaimWorkRoutine && !QueuedWork && ClaimWorkDevice == RetryReference && References == 2,
          "timer hands the retry to a device-referenced callback");
    RunReportWork();
}

const PLAT_SMB_OWNER_HOOKS PlatSmbOwner = {
    SmbLock, SmbUnlock, SmbContext, SmbClaim, SmbCurrent, SmbPciRead, SmbPciWrite,
    SmbMap, SmbUnmap, SmbRead8, SmbWrite8, SmbNowUs, SmbDelayUs, SmbPacedReady,
    SmbEnter, SmbLeave, SmbSectionRead8, SmbSectionWrite8,
    OsAlloc, OsFree, SmbFinish, SmbRetain, SmbOpenFchPciId
};

static ULONG __stdcall PacedCaller(PVOID unused)
{
    (void)unused;
    PaceStatus = PlatSmbPacedBlock(PaceWindow, 0x2c, 0, NULL, 0, &PaceRead, 1, &PaceWire, &PaceUsed);
    return 0;
}
#undef HalTranslateBusAddress
#undef IoReportResourceUsage
#undef Service
#undef MouseId
#undef WdmEnumerators
#undef WdmRoles
#undef PlatImage

struct _SMB_HOST { ULONG Key; NT_SMB_BINDING Binding; };
static SMB_HOST FakeHosts[2];
int SmbHostCount;
static ULONG SmbKeys[SMB_OWNED_MAX], SmbCount, SmbPasses, SmbDrops;
static ULONG SmbSuspended, SmbResumed, SmbFirstHostD0, StopDrains;
static BOOLEAN PadAttached, DrainFchOnStop, TestPiix4;

static ULONG FixtureSmbPci(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Off, int Size)
{
    (void)Size;
    SmbHardware++;
    if (Bus == 3 && Dev == 2 && Fn == 5) PrimaryHardware++;
    if (TestFch && Bus == 0 && Dev == 0x14 && Fn == 3) {
        if (Off == 0) return 0x790e1022UL;
        if (Off == 8) return 0x06010000UL;
        if (Off == 0x40) return FchImcCleared ? 0 : 0x80;
    }
    if (TestPiix4 && Bus == 3 && Dev == 3 && Fn == 1) {
        if (Off == 0) return 0x71138086UL;
        if (Off == 0x90) return 0x1021;
    }
    if (Off == 0 && TestFch && Dev == 0x14)
        return FchIdentityChanged ? 0x780b1022UL : 0x790b1022UL;
    if (Off == 0) return 0x24438086UL;
    if (TestFch && Dev == 0x14 && Off == 4 && FchCommandChanged) return 0;
    if (Off == 4 || Off == 0x40) return 1;
    if (Off == 6) return 0;
    if (Off == 8) return 0x51;
    if (Off == 0x20) return Dev == 2 && Fn == 5 ? 0x1001 : 0x1021;
    return MAXULONG;
}
static PDEVICE_OBJECT DeliveredTo;

static const WDM_ROLE *SmbRoleFor(const WCHAR *Id)
{
    const WDM_ROLE *role;
    UNICODE_STRING candidate, id;

    FakeInitString(&id, Id);
    for (role = SmbRoles; role->Id != NULL; role++) {
        FakeInitString(&candidate, role->Id);
        if (FakeEqualString(&candidate, &id, TRUE))
            return role;
    }
    return NULL;
}

static const WDM_ROLE *SmbTestRole(PDEVICE_OBJECT Pdo)
{
    if (Pdo->DriverObject == &DriverObject) {
        WDM_EXT *x = (WDM_EXT *)Pdo->DeviceExtension;
        return SmbRoleFor(x->ChildId);
    }
    return SmbRoleFor(L"PCI\\CC_0C05");
}

void NtInputRegisterOps(const NT_INPUT_OPS *Ops) { (void)Ops; }
NTSTATUS NtInputIoctl(PDEVICE_OBJECT Dev, PIRP Irp)
{ (void)Dev; (void)Irp; return STATUS_NOT_SUPPORTED; }
void NtInputPortZoom(PDEVICE_OBJECT Dev, SHORT Detents)
{
    Check(Dev->DeviceType == FILE_DEVICE_MOUSE && Detents != 0 && ChildCtrlDown,
          "pinch direct wheel reaches a mouse port while Ctrl is held");
    RecordPinch('W');
}

void NtInputPortMouse(PDEVICE_OBJECT Dev, const USB_MOUSE_EVENT *Event)
{ (void)Event; DeliveredTo = Dev; }
BOOLEAN HidMouseHasWheel(void) { return TRUE; }
ULONG HidMouseButtons(void) { return 3; }
void HidTick(void) {}
BOOLEAN SmbusPadAttached(void) { return PadAttached; }
void HidService(void) {}
void SmbusSetOwned(const ULONG *Keys, ULONG Count)
{
    SmbCount = Count;
    memcpy(SmbKeys, Keys, Count * sizeof(*Keys));
}

void SmbusInit(void)
{
    ULONG i;
    for (i = 0; i < SmbCount; i++) {
        NT_SMB_BINDING binding;
        PLAT_SMB_HOST other;
        ULONG id = FixtureSmbPci((UCHAR)(SmbKeys[i] >> 8), (UCHAR)((SmbKeys[i] >> 3) & 31),
                                 (UCHAR)(SmbKeys[i] & 7), 0, 4);

        if (SmbProfile(id) == SMB_OWNER_FCH) {
            SMB_OWNER *owner = FindOwner(SmbKeys[i]);

            FchBindCalls++;
            FchBindBase = owner ? owner->Claim.Base : 0;
            FchBindImc = (BOOLEAN)(owner && owner->Claim.Imc);
        }
        if (WdmSmbBind(SmbKeys[i], id, &binding) != PLAT_SMB_OK) continue;
        Check(PlatSmbOpenHost(SmbKeys[i], PLAT_SMB_CLAIM_LEGACY, &other) == PLAT_SMB_DENIED,
              "WDM refuses the legacy source");
        Check(PlatSmbPciWrite(binding.Host, SmbKeys[i], 4, 2, 0) == PLAT_SMB_DENIED,
              "PCI bus owns WDM decode");
        FakeHosts[SmbHostCount].Binding = binding;
        FakeHosts[SmbHostCount++].Key = SmbKeys[i];
    }
}

ULONG SmbHostKey(const SMB_HOST *Host) { return Host->Key; }
SMB_HOST *SmbHostGet(int Index) { return &FakeHosts[Index]; }
void SmbusService(void) { SmbPasses++; }
void SmbusSuspendHost(SMB_HOST *Host)
{
    UCHAR status;

    if (!Paused) {
        /* Orderly stop and image shutdown drain before withdrawal. */
        if (DrainFchOnStop)
            Check(PlatSmbRead8(Host->Binding.Registers, 0, &status) == PLAT_SMB_OK,
                  "FCH buffered drain runs under the live grant");
        DrainFchOnStop = FALSE;
        StopDrains++;
        return;
    }
    Check(!LowerD3, "SMBus drains its controller before forwarding D3");
    SmbSuspended++;
}
void SmbusResumeHost(SMB_HOST *Host)
{
    Check(LowerD0 && Paused, "SMBus resumes after lower D0 with worker paused");
    SmbFirstHostD0 = Host->Key;
    SmbResumed++;
}
void SmbusAbandon(SMB_HOST *Host)
{
    if (Host == NULL) {
        SmbDrops++;
        SmbHostCount = 0;
    } else {
        Check(Maps == Unmaps, "stop drains leases before freeing SMBus hosts");
        SmbHostCount--;
    }
}

static void CheckSmb(void)
{
    DEVICE_OBJECT pci = { 0 }, other = { 0 }, late = { 0 };
    PDEVICE_OBJECT parent, otherFdo, lateFdo, child, port;
    WDM_EXT *ctrl;
    PDEVICE_RELATIONS rel;
    CM_RESOURCE_LIST io = { 0 };
    CM_PARTIAL_RESOURCE_DESCRIPTOR *range = io.List[0].PartialResourceList.PartialDescriptors;
    IO_STACK_LOCATION stack[3];
    IRP irp;
    USB_MOUSE_EVENT event = { 0 };
    DEVICE_CAPABILITIES caps = { 0 };
    PFLT ps2 = { 0 };
    PLAT_SMB_HOST missing = 0;
    ULONG after, reports = FchReports, logs = RemovalLogs;
    UCHAR value = 0;
    NT_SMB_BINDING rebound;
    SMB_OWNER *quarantined, *held;
    const WDM_ROLE *role;
    ULONG count = 0, disconnects;
    PLAT_IMAGE image = SmbImage;

    for (role = SmbRoles; role->Id != NULL; role++) {
        if (role->Kind == WDM_BUS) {
            Check(role->Start == FunctionStart && role->Stop == FunctionStop &&
                  role->Suspend == FunctionSuspend && role->Resume == FunctionResume,
                  "SMBus function ID has the controller lifecycle");
            count++;
        }
    }
    Check(count == 70 && SmbRoleFor(L"PCI\\VEN_8086&DEV_1C22") != NULL &&
          SmbRoleFor(L"PCI\\VEN_1022&DEV_780B") != NULL &&
          SmbRoleFor(L"PCI\\VEN_1D94&DEV_790B") != NULL &&
          SmbRoleFor(L"PCI\\VEN_1002&DEV_4385") != NULL &&
          SmbRoleFor(L"RDCSMB\\Mouse")->Kind == WDM_INPUT_PORT,
          "rdcsmb matches the class ID, known PCI IDs and private Mouse child");

    Setup(WDM_BUS);
    UseSmb = TRUE;
    image.ServiceName = L"RDCSMB";
    SelectedImage = &image;
    ImageRoles = SmbRoles;
    Check(RegistryCandidateCount() == 1, "SMBus inventory counts only the exact REG_SZ service");
    Check(!SmbImage.Poll(), "SMBus worker idles when no pad is attached");
    PadAttached = TRUE;
    Check(SmbImage.Poll(), "SMBus worker polls fast when a pad is attached");
    PadAttached = FALSE;
    pci.Characteristics = (2 << 16) | 5;
    TestPiix4 = TRUE;
    other.Characteristics = (3 << 16) | 1;
    late.Characteristics = (4 << 16);
    parent = Add(&pci);
    otherFdo = Add(&other);
    io.Count = io.List[0].PartialResourceList.Count = 1;
    range->Type = CmResourceTypePort;
    range->Flags = CM_RESOURCE_PORT_IO;
    range->u.Port.Start.LowPart = 0x1000;
    range->u.Port.Length = 32;
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, &io);
    ctrl = (WDM_EXT *)parent->DeviceExtension;
    range = ctrl->Translated->List[0].PartialResourceList.PartialDescriptors;
    range->Type = CmResourceTypeMemory;
    range->u.Memory.Start.HighPart = 1;
    range->u.Memory.Start.LowPart = 0x80000000;
    range = io.List[0].PartialResourceList.PartialDescriptors;
    range->u.Port.Start.LowPart = 0x1020;
    Send(otherFdo, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, &io);
    range = ((WDM_EXT *)otherFdo->DeviceExtension)->Translated->List[0].PartialResourceList.PartialDescriptors;
    range->u.Port.Start.LowPart = 0x2020;
    RunService(Now);
    Check(SmbCount == 2 && SmbKeys[0] == 0x315 && SmbKeys[1] == 0x319 && SmbHostCount == 2,
          "only started functions populate SmbOwned using their PCI addresses");
    Check(PlatSmbRead8(FakeHosts[1].Binding.Registers, 3, &value) == PLAT_SMB_OK &&
          LastSmbPort == 0x2023, "register access uses the translated port");
    lateFdo = Add(&late);
    Send(lateFdo, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, &io);
    Check(SmbCount == 2 && PlatSmbOpenHost(0x320, PLAT_SMB_CLAIM_WDM_TRANSLATED, &missing) == PLAT_SMB_DENIED &&
          PlatSmbClaimWindow(FakeHosts[0].Binding.Host, 0x315, PLAT_SMB_IO, 0x1001, 32, &missing) == PLAT_SMB_DENIED, "rejects late and out-of-range windows");

    ChildIrp(&irp, stack, IRP_MN_QUERY_DEVICE_RELATIONS);
    stack[1].Parameters.QueryDeviceRelations.Type = BusRelations;
    Dispatch[IRP_MJ_PNP](parent, &irp);
    rel = (PDEVICE_RELATIONS)irp.IoStatus.Information;
    child = rel->Objects[0];
    Check(rel->Count == 1 && Invalidations == 2 && References == 3, "one SMBus Mouse PDO per controller");
    FakeDeref(child);
    FakeFree(rel);
    ChildIrp(&irp, stack, IRP_MN_QUERY_ID);
    stack[1].Parameters.QueryId.IdType = BusQueryHardwareIDs;
    Dispatch[IRP_MJ_PNP](child, &irp);
    Check(irp.IoStatus.Information != 0 &&
          memcmp((PVOID)irp.IoStatus.Information, L"RDCSMB\\Mouse\0", sizeof(L"RDCSMB\\Mouse\0")) == 0,
          "SMBus mouse reports its private hardware ID");
    FakeFree((PVOID)irp.IoStatus.Information);
    ChildIrp(&irp, stack, IRP_MN_QUERY_ID);
    stack[1].Parameters.QueryId.IdType = BusQueryCompatibleIDs;
    Check(NT_SUCCESS(Dispatch[IRP_MJ_PNP](child, &irp)) && irp.IoStatus.Information == 0,
          "SMBus mouse has no compatible IDs");

    caps.Version = 1;
    caps.Size = sizeof(caps);
    caps.UniqueID = TRUE;
    ChildIrp(&irp, stack, IRP_MN_QUERY_CAPABILITIES);
    stack[1].Parameters.DeviceCapabilities.Capabilities = &caps;
    Check(NT_SUCCESS(Dispatch[IRP_MJ_PNP](child, &irp)) && !caps.UniqueID,
          "Mouse instance ID is unique within its parent only");

    port = Add(child);
    Send(port, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    WdmSmbMouse(&FakeHosts[0], &event);
    Check(DeliveredTo == port, "SMBus input is sent to its child port");
    WdmSmbMouse(&FakeHosts[1], &event);
    Check(DeliveredTo == port, "another controller cannot deliver to that port");

    Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    Check(PlatSmbOpenHost(0x315, PLAT_SMB_CLAIM_WDM_TRANSLATED, &missing) == PLAT_SMB_NOT_READY,
          "SMBus refuses even a cached window while the function sleeps");
    RunService(Now);
    Check(SmbSuspended == 1 && SmbPasses == 1, "SMBus worker is paused in D3");
    Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    RunService(Now);
    Check(NextPower == 2 && PowerStates == 2, "function power transitions publish D3 and D0 and advance both IRPs");
    Check(SmbResumed == 1 && SmbFirstHostD0 == 0x315 && SmbPasses == 2,
          "D0 restores only that SMBus controller before worker service");

    Send(port, IRP_MJ_POWER, IRP_MN_QUERY_POWER, SystemPowerState, PowerSystemSleeping3, NULL);
    Send(port, IRP_MJ_POWER, IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3, NULL);
    Check(LowerSystemPower == 2 && !PowerRequests && NextPower == 4 && PowerStates == 2,
          "Mouse port forwards system power without requesting device power");
    Send(port, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    Check(((WDM_EXT *)port->DeviceExtension)->Sleeping && Paused,
          "Mouse port still handles D3 and pauses the worker");
    Send(port, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    Check(!((WDM_EXT *)port->DeviceExtension)->Sleeping && !Paused && PowerStates == 4,
          "Mouse port handles D0 and resumes the worker");

    Remove(port);
    DeliveredTo = NULL;
    WdmSmbMouse(&FakeHosts[0], &event);
    Check(DeliveredTo == NULL, "SMBus delivers nothing after the Mouse port is removed");
    port = Add(child);
    Send(port, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);

    ps2.LogDue = 1;
    ActivePad = &ps2;
    PaceWindow = FakeHosts[0].Binding.Registers;
    Check(PlatSmbPacedBlock(PaceWindow, 0x2c, 0, NULL, 0, &value, 1, &PaceWire, &PaceUsed) ==
          PLAT_SMB_NOT_READY && Mmio[2] == 0, "WDM pacing without a fine clock refuses before START");
    FineClock = TRUE;
    Irql = DISPATCH_LEVEL;
    Check(!SmbPacedReady(&FindOwner(0x315)->Grant), "WDM pacing needs task context");
    Irql = PASSIVE_LEVEL;
    Check(SmbPacedReady(&FindOwner(0x315)->Grant), "WDM pacing is qualified by the fine clock");
    PaceWaiting = CreateEventA(NULL, TRUE, FALSE, NULL);
    PaceResume = CreateEventA(NULL, TRUE, FALSE, NULL);
    PaceEnabled = TRUE;
    Mmio[5] = 1; /* a one-byte block read */
    PaceThread = CreateThread(NULL, 0, PacedCaller, NULL, 0, NULL);
    /* The fake never reports terminal status, so the section KILLs and the
       caller pauses in the abort outside it, where the gate is free. */
    Check(PaceThread != NULL && WaitForSingleObject(PaceWaiting, 5000) == 0 && Mmio[2] == 2 &&
          Sections == 1 && Irql == PASSIVE_LEVEL,
          "fixture pauses a paced caller after its deadline section");
    after = PrimaryHardware;
    /* The other controller's withdrawal leaves an unresolved transfer. */
    WdmSmbUnwind(0x319, SMB_RETAIN_BUSY);
    WdmSmbUnwind(0x315, SMB_RETAIN_BUSY);
    Send(parent, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, 0, 0, NULL);
    Check(DrainWaits == 1 && PaceStatus == PLAT_SMB_NOT_READY && !PaceWire && !PaceUsed,
          "surprise withdrawal drains the paced caller and discards its reply");
    Check(PlatSmbRead8(PaceWindow, 0, &value) == PLAT_SMB_NOT_READY && PrimaryHardware == after,
          "withdrawal and late tokens make zero hardware accesses");
    CloseHandle(PaceThread);
    CloseHandle(PaceWaiting);
    CloseHandle(PaceResume);
    PaceThread = NULL;
    PaceEnabled = FineClock = FALSE;
    RunReportWork();
    Check(FchReports == reports && RemovalLogs == logs + 1 && !ReserveArmed,
          "retained i801 surprise removal logs once without reporting");
    quarantined = FindOwner(0x315);
    Check(quarantined != NULL && !quarantined->Device && quarantined->Retained &&
          quarantined->Grant.Range[PLAT_SMB_IO].Base == 0x1000 &&
          quarantined->Aperture[PLAT_SMB_IO].Address.HighPart == 1 &&
          quarantined->Aperture[PLAT_SMB_IO].Address.LowPart == 0x80000000 &&
          DriverObject.DriverUnload == NULL, "quarantine retains the original raw and translated tuple");
    Check(WdmSmbBind(0x315, 0x24438086UL, &rebound) == PLAT_SMB_NOT_READY && PrimaryHardware == after,
          "a rebind at the original BDF is blocked before configuration access");
    RunService(Now);
    Ps2Image.Service(FALSE);
    Check(SmbDrops == 1 && SmbPasses == 2 && !ps2.LogDue && ActivePad == &ps2,
          "SMBus surprise removal stops its worker and leaves the PS/2 image serving");
    ActivePad = NULL;
    Check(References == 2 && Unmaps == 1 && Maps == 1, "reported child retains its parent after surprise removal");
    disconnects = Disconnects;
    Send(port, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, 0, 0, NULL);
    Check(Disconnects == disconnects + 1, "input-port surprise removal disconnects mouclass immediately");
    Remove(port);
    Remove(child);
    Check(References == 1, "removing the mouse stack releases its SMBus parent");
    Remove(parent);
    Check(FchReports == reports && RemovalLogs == logs + 1,
          "final i801 removal does not repeat the log or report");
    ChildIrp(&irp, stack, IRP_MN_QUERY_DEVICE_RELATIONS);
    stack[1].Parameters.QueryDeviceRelations.Type = BusRelations;
    Dispatch[IRP_MJ_PNP](otherFdo, &irp);
    rel = (PDEVICE_RELATIONS)irp.IoStatus.Information;
    Check(rel->Count == 1, "remaining SMBus parent reports its Mouse PDO");
    child = rel->Objects[0];
    FakeDeref(child);
    FakeFree(rel);
    held = FindOwner(0x319);
    Send(otherFdo, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, 0, 0, NULL);
    RunReportWork();
    Check(held && held->Grant.Profile == SMB_OWNER_PIIX4 &&
          FchReports == reports && RemovalLogs == logs + 2 && !ReserveArmed &&
          WdmSmbBind(0x319, 0x71138086UL, &rebound) == PLAT_SMB_NOT_READY,
          "retained PIIX4 surprise removal logs once without reporting and blocks rebind");
    Remove(child);
    Remove(otherFdo);
    Check(FchReports == reports && RemovalLogs == logs + 2,
          "final PIIX4 removal does not repeat the log or report");
    if (held) {
        SMB_OWNER **link;

        for (link = &Owners; *link != held; link = &(*link)->Next) {}
        *link = held->Next;
        OsFree(held);
    } /* Simulate a reset that proves the state clear. */
    Remove(lateFdo);
    Check(References == 0 && LiveDevices == 0 && SmbDrops == 1,
          "orderly removal of the remaining SMBus function leaves no devices or references");
    if (quarantined) {
        Owners = quarantined->Next;
        OsFree(quarantined);
    } /* Simulate reset before the next independent scenario. */
    Check(Owners == NULL, "reset clears the retained test owners");
    TestPiix4 = FALSE;
}

static void CheckEarlyMouse(void)
{
    DEVICE_OBJECT pci = { 0 };
    PDEVICE_OBJECT parent, child, port;
    NTSTATUS st;

    Setup(WDM_BUS);
    UseSmb = TRUE;
    SelectedImage = &SmbImage;
    ImageRoles = SmbRoles;
    parent = Add(&pci);
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    st = WdmCreateChild((WDM_EXT *)parent->DeviceExtension, SmbMouseId,
                        FILE_DEVICE_MOUSE, &child);
    Check(NT_SUCCESS(st), "create Mouse fixture before the barrier");
    Check(NT_SUCCESS(st) && (child->Characteristics & FILE_AUTOGENERATED_DEVICE_NAME) != 0,
          "SMBus mouse PDO requests an autogenerated name");
    port = Add(child);
    Check(Send(port, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL) == STATUS_NO_SUCH_DEVICE,
          "Mouse port start fails before its parent is admitted by the barrier");
    Remove(port);
    Remove(parent);
}

static void CheckSmbDisabled(void)
{
    DEVICE_OBJECT pci = { 0 };
    PDEVICE_OBJECT parent;
    ULONG after;
    PLAT_SMB_HOST token;

    Setup(WDM_BUS);
    UseSmb = TRUE;
    SelectedImage = &SmbImage;
    ImageRoles = SmbRoles;
    Inventory = 1;
    pci.Characteristics = (2 << 16) | 5;
    SmbSetting = 0;
    after = SmbHardware;
    parent = Add(&pci);
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunService(Now);
    Check(SmbCount == 0 && PlatSmbOpenHost(0x315, PLAT_SMB_CLAIM_WDM_TRANSLATED, &token) ==
          PLAT_SMB_NOT_READY && SmbHardware == after, "Smbus=0 gates discovery and grant access");
    Remove(parent);
    Check(SmbHardware == after, "disabled SMBus accesses no hardware at removal");
    SmbSetting = 1;
}

static void CheckSmbWithoutTranslation(void)
{
    DEVICE_OBJECT pci = { 0 };
    PDEVICE_OBJECT parent;
    PLAT_SMB_HOST token;
    ULONG maps = Maps, port = LastSmbPort;

    Setup(WDM_BUS);
    UseSmb = TRUE;
    SelectedImage = &SmbImage;
    ImageRoles = SmbRoles;
    Inventory = 1;
    pci.Characteristics = (2 << 16) | 5;
    parent = Add(&pci);
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunService(Now);
    Check(!SmbHostCount && Maps == maps && LastSmbPort == port &&
          PlatSmbOpenHost(0x315, PLAT_SMB_CLAIM_WDM_TRANSLATED, &token) == PLAT_SMB_DENIED,
          "a PCI BAR alone does not authorize a transaction window");
    Remove(parent);
}

static void StartDiscoveryPeer(PDEVICE_OBJECT Fdo)
{
    CM_RESOURCE_LIST io = { 0 };
    CM_PARTIAL_RESOURCE_DESCRIPTOR *range = io.List[0].PartialResourceList.PartialDescriptors;

    io.Count = io.List[0].PartialResourceList.Count = 1;
    range->Type = CmResourceTypePort;
    range->Flags = CM_RESOURCE_PORT_IO;
    range->u.Port.Start.LowPart = 0x1020;
    range->u.Port.Length = 32;
    Check(Send(Fdo, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, &io) == STATUS_SUCCESS,
          "peer START completes");
}

static void CheckRetainedQueries(BOOLEAN Piix4)
{
    DEVICE_OBJECT pci = { 0 };
    PDEVICE_OBJECT parent;
    WDM_EXT *ctrl;
    ULONG bdf = 0x319;
    ULONG before;

    Setup(WDM_BUS);
    UseSmb = TRUE;
    TestPiix4 = Piix4;
    SelectedImage = &SmbImage;
    ImageRoles = SmbRoles;
    Inventory = 1;
    pci.Characteristics = (3 << 16) | 1;
    parent = Add(&pci);
    /* Both fixture profiles at this address use the 0x1020 window. */
    StartDiscoveryPeer(parent);
    RunService(Now);
    ctrl = (WDM_EXT *)parent->DeviceExtension;
    Check(Running && ctrl->Started && FindOwner(bdf) &&
          FindOwner(bdf)->Grant.Profile == (Piix4 ? SMB_OWNER_PIIX4 : SMB_OWNER_I801) &&
          DriverObject.DriverUnload != NULL, "fixture starts with an unloadable controller");
    WdmSmbUnwind(bdf, SMB_RETAIN_BUSY);
    StopImage();
    Check(!Running && !RestartRequired && ctrl->Started && !ctrl->Gone,
          "retained query fixture stops only the image");
    before = LowerPnp;
    Check(Send(parent, IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE, 0, 0, NULL) == STATUS_DEVICE_BUSY &&
          LowerPnp == before, Piix4 ? "retained PIIX4 vetoes query-stop with the image stopped" :
                                     "retained i801 vetoes query-stop with the image stopped");
    before = LowerPnp;
    Check(Send(parent, IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE, 0, 0, NULL) == STATUS_DEVICE_BUSY &&
          LowerPnp == before, Piix4 ? "retained PIIX4 vetoes query-remove with the image stopped" :
                                     "retained i801 vetoes query-remove with the image stopped");
    Check(DriverObject.DriverUnload == NULL, Piix4 ? "retained PIIX4 independently pins the image" :
                                                    "retained i801 independently pins the image");
    Remove(parent);
    if (Owners) FreeOwner(Owners);
    TestPiix4 = FALSE;
}

static void ChangeDiscoveryDevices(void)
{
    ChangeDevicesOnReport = FALSE;
    if (DiscoveryPdo) DiscoveryStart = Add(DiscoveryPdo);
    else {
        StartDiscoveryPeer(DiscoveryStart);
        if (RemoveDiscoveryPeer) {
            Send(DiscoveryStart, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
            Remove(DiscoveryStart);
            DiscoveryStart = NULL;
        }
    }
}

static PDEVICE_OBJECT SetupFch(DEVICE_OBJECT *Pci)
{
    PDEVICE_OBJECT parent;

    Setup(WDM_BUS);
    UseSmb = TestFch = TRUE;
    SelectedImage = &SmbImage;
    ImageRoles = SmbRoles;
    Inventory = 1;
    FchBindCalls = FchBindBase = 0;
    FchBindImc = FchImcCleared = FALSE;
    FchCommandChanged = FALSE;
    FchReports = FchRanges = 0;
    memset(FchPmMmio, 0, sizeof(FchPmMmio));
    FchPmMmio[0] = 0x10;
    FchPmMmio[1] = 0x0b;
    FchPmMmio[4] = 2;
    Maps = Unmaps = 0;
    Pci->Characteristics = 0x14 << 16;
    parent = Add(Pci);
    Check(Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL) == STATUS_SUCCESS,
          "BAR-less SMBus function starts successfully");
    return parent;
}

static void CheckDiscoveryPeerRemoval(void)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci);

    peer.Characteristics = (3 << 16) | 1;
    DiscoveryStart = Add(&peer);
    Now += 30000;
    ChangeDevicesOnReport = RemoveDiscoveryPeer = TRUE;
    RunService(Now);
    Check(!DiscoveryStart && StagedFch(FindOwner(0xa0)) &&
          FchReports == 2 && FchRanges == 3,
          "unrelated START and removal leave FCH staged in the same discovery pass");
    RunService(Now);
    Check(Running && SmbHostCount == 1 && FchReports == 2,
          "start barrier recheck reuses the accepted FCH claim");
    RemoveDiscoveryPeer = FALSE;
    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Remove(parent);
    TestFch = FALSE;
}

static void CheckDiscoveryBarrier(BOOLEAN AttachDuringReport)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci);

    peer.Characteristics = (3 << 16) | 1;
    if (AttachDuringReport) {
        DiscoveryPdo = &peer;
    } else {
        DiscoveryStart = Add(&peer);
        Now += 30000;
    }
    ChangeDevicesOnReport = TRUE;
    RunService(Now);
    Check(!ChangeDevicesOnReport && Attached == 2, "peer changes during the discovery report");
    if (AttachDuringReport) {
        RunService(Now);
        Check(!Running && Started == 1, "attachment during discovery reopens the start barrier");
        StartDiscoveryPeer(DiscoveryStart);
    }
    RunService(Now);
    Check(Running && SmbCount == 2 && SmbHostCount == 2,
          "image initialization admits both functions after the peer START");
    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Remove(parent);
    Send(DiscoveryStart, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(DiscoveryStart);
    DiscoveryPdo = DiscoveryStart = NULL;
    TestFch = FALSE;
}

static void CheckFchDiscoveryRetry(BOOLEAN Sleep)
{
    DEVICE_OBJECT pci = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci);

    FchRefuseCount = Sleep ? 0 : 3;
    if (Sleep) SleepDuringReport = parent;
    RunService(Now);
    Check(!Running && FchReports == (Sleep ? 1UL : 2UL) && FchRanges == 1 &&
          ClaimWorkRoutine, "interrupted discovery leaves the provisional claim for cleanup");
    RunReportWork();
    Check(!Running && !FchRanges && !AcceptedFch.Pm && !Owners && !References,
          "cleanup drops the provisional claim before discovery retries");
    FchRefuseCount = 0;
    if (Sleep) {
        RunService(Now);
        Check(!Running && FchReports == 2, "sleeping candidate still defers initialization after cleanup");
        Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    } else {
        Check(Send(parent, IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE, 0, 0, NULL) == STATUS_SUCCESS,
              "query-stop succeeds after refused claim cleanup");
        Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
        Check(Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL) == STATUS_SUCCESS,
              "the same function starts again before discovery");
    }
    RunService(Now);
    Check(Running && SmbHostCount == 1 && FchRanges == 3 &&
          FchReports == (Sleep ? 4UL : 5UL),
          Sleep ? "D0 after discovery cleanup admits the FCH candidate" :
                  "a fresh START after refusal cleanup admits the FCH candidate");
    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Remove(parent);
    Check(!Owners && !FchRanges && !References && !LiveDevices,
          "retried discovery leaves no outstanding claim on stop");
    TestFch = FALSE;
}

static void CheckFchAdmission(char Case)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci), stable = NULL;
    ULONG ranges = Case == 'f' ? 2 : 3;
    ULONG base = Case == 'f' || Case == 'c' ? 0xb00 : 0xc00;

    if (Case == 'a' || Case == 'c') {
        CycleDevice = parent;
        ChangeBaseDuringCycle = (BOOLEAN)(Case == 'a');
    }
    if (Case == 'f') ChangeImcDuringFullReport = TRUE;
    if (Case == 'b') {
        peer.Characteristics = (3 << 16) | 1;
        DiscoveryPdo = &peer;
        ChangeDevicesOnReport = TRUE;
        RunService(Now);
        stable = DiscoveryStart;
        DiscoveryPdo = DiscoveryStart = NULL;
        Check(stable && !Running && StagedFch(FchOwner()) && FchReports == 2 && !FchBindCalls,
              "FCH waits staged for the peer START");
        CycleFch(parent, TRUE);
        StartDiscoveryPeer(stable);
    }
    RunService(Now);
    if (Case == 'c') {
        Check(Running && SmbHostCount == 1 && FchReports == 2 && !ClaimWorkRoutine,
              "case (c) unchanged facts admit in the same pass without another report");
    } else {
        Check(!Running && !FchBindCalls && PendingDrop(FchOwner()) && FchReports == 2 && ClaimWorkRoutine,
              Case == 'a' ? "case (a) changed report-time decode defers Bind for the drop" :
              Case == 'b' ? "case (b) changed barrier-time decode defers Bind for the drop" :
                            "case (f) changed LPC IMC defers Bind for the drop");
        RunReportWork();
        Check(!FchOwner() && !AcceptedFch.Pm && !FchRanges && FchReports == 3,
              "admission mismatch drops the old claim before restaging");
        RunService(Now);
        Check(Running && FchReports == 5 && SmbHostCount == (stable ? 2 : 1),
              "next pass restages and starts after the empty report");
    }
    Check(FchBindCalls == 1 && FchBindBase == base && FchBindImc == (Case != 'f') &&
          FchRanges == ranges && FchReport[1].u.Generic.Start.QuadPart == base,
          "only the current FCH tuple reaches Bind");
    /* A baseline or control can have bound the old tuple. Restore those
       facts for orderly teardown so one failed case cannot affect another. */
    if (Running && FchBindBase) {
        FchPmMmio[1] = (UCHAR)(FchBindBase >> 8);
        FchImcCleared = (BOOLEAN)!FchBindImc;
    }
    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Remove(parent);
    if (stable) {
        Send(stable, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
        Remove(stable);
    }
    Check(!Owners && !References && !LiveDevices && Maps == Unmaps, "admission fixture cleans up");
    CycleDevice = NULL;
    TestFch = FALSE;
}

static void CheckFchSelectorLoss(BOOLEAN Live)
{
    DEVICE_OBJECT pci = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci);
    SMB_OWNER *owner;
    UCHAR status;

    FchPmMmio[4] = 0;
    LoseSelectorDuringFullReport = (BOOLEAN)!Live;
    RunService(Now);
    if (!Live) {
        owner = FchOwner();
        Check(!Running && !FchBindCalls && PendingDrop(owner) &&
              owner->FchOutcome == FCH_TRANSIENT && !owner->Retained &&
              FchRanges == 3 && !AcceptedFch.PmMemory && AcceptedFch.Base == 0xb00 &&
              ClaimWorkRoutine && DriverObject.DriverUnload != NULL,
              "unreadable indexed PM selector defers Bind for the drop");
        RunReportWork();
        Check(!FchOwner() && !AcceptedFch.Pm && !FchRanges && !References,
              "selector mismatch drops the accepted claim before restaging");
        FchPmMmio[4] = 0;
        RunService(Now);
    }

    owner = FchOwner();
    Check(Running && SmbHostCount == 1 && FchBindCalls == 1 && FchBindBase == 0xb00 &&
          owner && owner->FchOutcome == FCH_ADMITTED && owner->Published &&
          !owner->MmioDecode && !owner->Claim.PmMemory &&
          FchReport[0].Type == CmResourceTypePort &&
          FchReport[0].u.Generic.Start.QuadPart == 0xcd6,
          "readable disabled selector admits the indexed PM claim");
    if (Live && SmbHostCount == 1 && owner) {
        Check(PlatSmbRead8(FakeHosts[0].Binding.Registers, 0, &status) == PLAT_SMB_OK,
              "indexed PM grant is live before selector loss");
        FchPmMmio[4] = 0xff;
        Check(PlatSmbRead8(FakeHosts[0].Binding.Registers, 0, &status) == PLAT_SMB_NOT_READY &&
              owner->FchOutcome == FCH_TERMINAL_RETAINED &&
              (owner->Retained & SMB_RETAIN_LOST) && SameClaim(&owner->Claim, &AcceptedFch) &&
              DriverObject.DriverUnload == NULL,
              "unreadable indexed PM selector revokes the live grant and retains the claim");
    }

    FchPmMmio[4] = 0;
    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Remove(parent);
    owner = FchOwner();
    if (owner) FreeOwner(owner);
    Check(!Owners && !References && !LiveDevices && Maps == Unmaps,
          "selector loss fixture cleans up");
    TestFch = FALSE;
}

static void CheckFchSelectorUnavailable(void)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci), stable;
    SMB_OWNER *owner;
    ULONG errors = SelectorErrors;

    peer.Characteristics = (3 << 16) | 1;
    stable = Add(&peer);
    StartDiscoveryPeer(stable);
    FchPmMmio[4] = 0xff;
    RunService(Now);
    owner = FchOwner();
    Check(!Running && !SmbHostCount && !FchBindCalls && PendingDrop(owner) &&
          !owner->Retained && ClaimWorkRoutine && FchReports == 3 &&
          FchRanges == 1 && AcceptedFch.Pm == 0xcd6 && !AcceptedFch.PmMemory,
          "unreadable selectors hold the stable peer behind the indexed PM drop");
    Check(Controller((WDM_EXT *)parent->DeviceExtension)->FchOutcome == FCH_REFUSED_THIS_START,
          "unreadable selectors at discovery refuse the function for this START");
    Check(SelectorErrors == errors + 1, "discovery refusal logs the unusable PM selectors");
    RunReportWork();
    Check(!FchOwner() && !AcceptedFch.Pm && !FchRanges && !References && FchReports == 4,
          "discovery refusal drops the provisional claim");
    RunService(Now);
    Check(Running && SmbHostCount == 1 && FakeHosts[0].Key == 0x19,
          "stable peer binds after the discovery drop");
    Check(!FchOwner() && FchReports == 4,
          "the next pass skips discovery of the refused function");
    Check(SelectorErrors == errors + 1, "the next pass leaves the selector diagnostic count at one");

    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Remove(parent);
    Send(stable, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(stable);
    Check(!Owners && !References && !LiveDevices && Maps == Unmaps,
          "discovery refusal fixture cleans up");
    TestFch = FALSE;
}

static void CheckFchAdmissionLimit(void)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci), stable;
    SMB_DEVICE *dev = Controller((WDM_EXT *)parent->DeviceExtension);
    SMB_OWNER *owner;
    ULONG attempt;

    peer.Characteristics = (3 << 16) | 1;
    stable = Add(&peer);
    StartDiscoveryPeer(stable);
    AdmissionSelectorReads = ProvisionalSelectorReads = 0;
    FailAdmissionSelector = TRUE;
    for (attempt = 1; attempt <= 2; ++attempt) {
        RunService(Now);
        owner = FchOwner();
        Check(!Running && !SmbHostCount && !FchBindCalls &&
              PendingDrop(owner) && !owner->Published && !owner->Retained &&
              AdmissionSelectorReads == attempt && ProvisionalSelectorReads == attempt,
              "each failed admission queues a drop without publishing the FCH claim");
        Check(dev->FchOutcome == (attempt == 1 ? FCH_TRANSIENT : FCH_REFUSED_THIS_START),
              "the second consecutive admission failure refuses the function for this START");
        RunReportWork();
        Check(!FchOwner() && !AcceptedFch.Pm && !FchRanges && !References &&
              FchReports == 3 * attempt,
              "each failed admission drops the accepted claim before the next pass");
    }
    RunService(Now);
    Check(Running && SmbHostCount == 1 && FakeHosts[0].Key == 0x19 &&
          !FchOwner() && !FchBindBase && FchReports == 6 &&
          AdmissionSelectorReads == 2 && ProvisionalSelectorReads == 2,
          "the stable i801 peer starts after exactly two failed FCH admissions");
    StopImage();
    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Check(Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL) == STATUS_SUCCESS,
          "the refused FCH function completes a new START");
    RunService(Now);
    Check(PendingDrop(FchOwner()) && dev->FchOutcome == FCH_TRANSIENT &&
          AdmissionSelectorReads == 3 && ProvisionalSelectorReads == 3,
          "the first admission failure after a new START is transient again");
    FailAdmissionSelector = FALSE;
    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Remove(parent);
    Send(stable, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(stable);
    Check(!Owners && !References && !LiveDevices && Maps == Unmaps,
          "admission limit fixture cleans up");
    TestFch = FALSE;
}

static void CheckFchSingleMmioSample(void)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci), stable;
    SMB_OWNER *owner;

    peer.Characteristics = (3 << 16) | 1;
    stable = Add(&peer);
    StartDiscoveryPeer(stable);
    /* The indexed selector remains readable. A repeated MMIO read
       during the provisional claim would return 0xff. */
    DiscoveryMmioSelectorReads = 0;
    FailRepeatMmioSelector = TRUE;
    RunService(Now);
    FailRepeatMmioSelector = FALSE;
    owner = FchOwner();
    Check(DiscoveryMmioSelectorReads == 1, "discovery samples the MMIO selector once");
    Check(Running && owner && owner->FchOutcome == FCH_ADMITTED &&
          owner->MmioDecode && owner->Claim.PmMemory && FchReports == 2 &&
          SmbHostCount == 2 && FchBindCalls == 1 && FchBindBase == 0xb00,
          "the first MMIO sample admits the FCH controller and its stable peer");

    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    RunReportWork();
    Remove(parent);
    Send(stable, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(stable);
    Check(!Owners && !References && !LiveDevices && Maps == Unmaps,
          "single selector sample fixture cleans up");
    TestFch = FALSE;
}

static void CheckFchStagedStop(void)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci), stable;
    SMB_OWNER *owner;

    peer.Characteristics = (3 << 16) | 1;
    DiscoveryPdo = &peer;
    ChangeDevicesOnReport = TRUE;
    RunService(Now);
    stable = DiscoveryStart;
    DiscoveryPdo = DiscoveryStart = NULL;
    owner = FchOwner();
    Check(stable && !Running && StagedFch(owner), "FCH is staged before STOP");
    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Check(PendingDrop(owner) && owner->FchOutcome == FCH_TRANSIENT,
          "STOP retires the staged FCH owner as transient");
    Remove(parent);
    StartDiscoveryPeer(stable);
    RunService(Now);
    Check(!Running && PendingDrop(FchOwner()), "the peer waits for the retired claim to drop");
    RunReportWork();
    RunService(Now);
    Check(Running && SmbHostCount == 1 && FakeHosts[0].Key == 0x19 && !FchOwner(),
          "the stable peer starts after the retired claim drops");
    Send(stable, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(stable);
    Check(!Owners && !References && !LiveDevices && Maps == Unmaps,
          "staged STOP fixture cleans up");
    TestFch = FALSE;
}

static void CheckFchIdentityLoss(BOOLEAN Provisional)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci), stable;
    SMB_OWNER *owner;

    peer.Characteristics = (3 << 16) | 1;
    stable = Add(&peer);
    StartDiscoveryPeer(stable);
    LoseProvisionalIdentity = Provisional;
    ChangeCommandDuringFirstReport = (BOOLEAN)!Provisional;
    RunService(Now);
    owner = FchOwner();
    if (Provisional) {
        Check(owner && owner->FchOutcome == FCH_TERMINAL_RETAINED &&
              (owner->Retained & SMB_RETAIN_LOST) && SameClaim(&owner->Claim, &AcceptedFch) &&
              AcceptedFch.Pm && !AcceptedFch.Imc && FchRanges == 1 && FchReports == 1 &&
              !owner->ClaimWork && !owner->RetryDevice && !References &&
              DriverObject.DriverUnload == NULL && Maps == Unmaps,
              "case (e) unresolved provisional loss retains the accepted claim and pins the image");
        RunService(Now);
        Check(Running && SmbHostCount == 1 && FakeHosts[0].Key == 0x19,
              "case (e) terminal retention allows the stable peer to bind");
    } else {
        Check(!Running && owner && !owner->Retained && PendingDrop(owner) &&
              DriverObject.DriverUnload != NULL && ClaimWorkRoutine && References == 1,
              "case (d) pre-publication identity loss queues a drop without retention or pin");
        RefuseEmpty = PendingDrop(owner);
        RunReportWork();
        RunService(Now);
        Check(!Running && !SmbHostCount && PendingDrop(FchOwner()) && ReserveArmed &&
              FchReports == 2 && FchRanges == 1 && References == 1,
              "case (d) refused empty report keeps stable peers behind the drop barrier");
        RefuseEmpty = FALSE;
        if (ReserveArmed) FireReserveTimer();
        Check(!FchOwner() && !Owners && !AcceptedFch.Pm && !FchRanges &&
              FchReports == 3 && !RetryReference && !References && DriverObject.DriverUnload != NULL,
              "case (d) accepted empty report frees the owner and releases its reference");
        Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
        Remove(parent);
        parent = NULL;
        RunService(Now);
        Check(Running && SmbHostCount == 1 && FakeHosts[0].Key == 0x19,
              "case (d) stable peer starts after cleanup");
    }
    Send(stable, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(stable);
    if (parent) Remove(parent);
    RunReportWork();
    owner = FchOwner();
    if (owner) FreeOwner(owner);
    Check(!Owners && !References && !LiveDevices, "identity loss fixture cleans up");
    TestFch = FALSE;
}

static void CheckFchIdentityLossAtOpen(void)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci), stable;
    SMB_DEVICE *dev = Controller((WDM_EXT *)parent->DeviceExtension);
    SMB_OWNER *owner;

    peer.Characteristics = (3 << 16) | 1;
    stable = Add(&peer);
    StartDiscoveryPeer(stable);
    /* Translation follows the report comparison and precedes OpenHost. */
    ChangeIdentityOnPmTranslate = TRUE;
    RunService(Now);
    owner = FchOwner();
    Check(FchIdentityChanged && !ChangeIdentityOnPmTranslate && FchReports == 1 &&
          !Maps && !Running && !FchBindCalls && PendingDrop(owner) && !owner->Retained &&
          dev->FchOutcome == FCH_TRANSIENT && DriverObject.DriverUnload != NULL,
          "identity loss before the lease opens is transient and does not pin the image");
    RunReportWork();
    Check(!FchOwner() && !Owners && !AcceptedFch.Pm && !FchRanges &&
          !References && FchReports == 2 && DriverObject.DriverUnload != NULL,
          "the empty report clears the pre-lease FCH exclusion");

    Send(parent, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(parent);
    FchIdentityChanged = FALSE;
    RunService(Now);
    Check(Running && SmbHostCount == 1 && FakeHosts[0].Key == 0x19,
          "the stable peer starts after pre-lease cleanup");
    Send(stable, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(stable);
    owner = FchOwner();
    if (owner) FreeOwner(owner);
    Check(!Owners && !References && !LiveDevices && Maps == Unmaps,
          "pre-lease identity loss fixture cleans up");
    TestFch = FALSE;
}

static void CheckFchDiscoveryExhaustion(void)
{
    DEVICE_OBJECT pci = { 0 }, peer = { 0 }, second = { 0 };
    PDEVICE_OBJECT parent = SetupFch(&pci), stable, candidate;
    SMB_OWNER *owner;
    ULONG i, errors = RestoreErrors;

    peer.Characteristics = (3 << 16) | 1;
    stable = Add(&peer);
    StartDiscoveryPeer(stable);
    FchRefuseCount = 3;
    RefuseEmpty = TRUE;
    RunService(Now);
    RunReportWork();
    owner = FindOwner(0xa0);
    for (i = 0; i < 120 && ReserveArmed; i++) FireReserveTimer();
    Check(!Running && i == 120 && FchReports == 123 && FchRanges == 1 &&
          AcceptedFch.Pm == 0xfed80300UL && owner &&
          owner->FchOutcome == FCH_TERMINAL_RETAINED && owner->Retained && !PendingDrop(owner) &&
          !ClaimWorkRoutine && !ReserveArmed && !RetryReference && !References &&
          DriverObject.DriverUnload == NULL && RestoreErrors == errors + 1,
          "discovery exhausts cleanup with its provisional claim, quarantine and pin intact");
    Check(Send(parent, IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE, 0, 0, NULL) == STATUS_DEVICE_BUSY,
          "terminal discovery owner vetoes query-remove before image initialization");

    second.Characteristics = (0x14 << 16) | 1;
    candidate = Add(&second);
    Check(Send(candidate, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL) == STATUS_SUCCESS,
          "a second FCH candidate starts before image initialization");
    FchRefuseCount = 0;
    RefuseEmpty = FALSE;
    RunService(Now);
    Check(Running && SmbHostCount == 1 && FakeHosts[0].Key == 0x19 &&
          FindOwner(0x19) && FindOwner(0x19)->Grant.Profile == SMB_OWNER_I801,
          "exhausted discovery cleanup allows the stable i801 peer to bind");
    Check(FindOwner(0xa0) == owner && !FindOwner(0xa1) && FchReports == 123 &&
          FchRanges == 1 && AcceptedFch.Pm == 0xfed80300UL && RestoreErrors == errors + 1 &&
          DriverObject.DriverUnload == NULL,
          "peer admission preserves the terminal claim and excludes a second FCH owner");
    Send(stable, IRP_MJ_PNP, IRP_MN_STOP_DEVICE, 0, 0, NULL);
    Remove(stable);
    Remove(candidate);
    Remove(parent);
    RunReportWork();
    if (owner) FreeOwner(owner);
    Check(!Owners && !References && !LiveDevices, "exhaustion fixture releases its test devices");
    TestFch = FALSE;
}

static void CheckFchLifecycle(ULONG ConflictAt, UCHAR RemoveMinor, ULONG FailRelease,
                              BOOLEAN RaceDiscovery)
{
    DEVICE_OBJECT pci = { 0 };
    PDEVICE_OBJECT parent;
    WDM_EXT *ctrl;
    ULONG reports, maps;
    PLAT_SMB_WINDOW window;

    parent = SetupFch(&pci);
    FchRefuseCount = ConflictAt;
    ctrl = (WDM_EXT *)parent->DeviceExtension;
    if (RaceDiscovery) RemoveDuringReport = parent;
    RunService(Now);
    if (RaceDiscovery) {
        Check(FchReports == 1 && FchRanges == 1 && FindOwner(0xa0),
              "detach leaves the accepted provisional claim for the drop worker");
        RunReportWork();
        Check(!RemoveDuringReport && !Running && !LiveDevices && !SmbHostCount &&
              FchReports == 2 && !FchRanges && !Maps && !Owners && !References,
              "discovery detach drops the accepted claim and frees the owner");
        TestFch = FALSE;
        return;
    }
    if (ConflictAt == 3) {
        Check(!Running && !SmbHostCount && FchReports == 2 && FchRanges == 1 &&
              PendingDrop(FindOwner(0xa0)),
              "the pass queuing the drop defers image initialization");
        RunService(Now);
        Check(!Running && FchReports == 2, "pending drop blocks subsequent discovery passes");
    }
    RunReportWork();
    if (ConflictAt != 0) {
        RunService(Now);
        RunService(Now);
        Check(ctrl->Started && Running && !SmbHostCount && !FchRanges && Maps == Unmaps &&
              IsListEmpty(&ctrl->Children),
              "FCH conflict leaves devnode started with no host, children, claims or mappings");
        Check(FchReports == (ConflictAt == 1 ? 2UL : 3UL),
              "refused FCH report preserves the accepted list until provisional ranges are withdrawn");
    } else {
        Check(SmbHostCount == 1 && FchReports == 2 && FchRanges == 3 &&
              FchReport[0].Type == CmResourceTypeMemory &&
              FchReport[0].u.Generic.Start.QuadPart == 0xFED80300 &&
              FchReport[0].u.Generic.Length == sizeof(FchPmMmio) &&
              FchReport[1].Type == CmResourceTypePort &&
              FchReport[1].u.Generic.Start.QuadPart == 0xB00 &&
              FchReport[1].u.Generic.Length == 32 &&
              FchReport[2].Type == CmResourceTypePort &&
              FchReport[2].u.Generic.Start.QuadPart == 0x3E &&
              FchReport[2].u.Generic.Length == 2, "FCH replacement list reports PM, SMBus and IMC");
        reports = FchReports;
        maps = Maps;
        Check(PlatSmbClaimWindow(FakeHosts[0].Binding.Host, SmbKeys[0], PLAT_SMB_IO,
                                0xB00, 16, &window) == PLAT_SMB_DENIED,
              "FCH grant has an exact transaction extent");
        Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
        Check(PlatSmbOpenHost(SmbKeys[0], PLAT_SMB_CLAIM_WDM_TRANSLATED, &window) ==
              PLAT_SMB_NOT_READY && FchReports == reports && Maps == maps,
              "sleeping FCH closes admission");
        Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    }
    DrainFchOnStop = !ConflictAt && RemoveMinor == IRP_MN_STOP_DEVICE;
    reports = FchReports;
    Send(parent, IRP_MJ_PNP, RemoveMinor, 0, 0, NULL);
    Check(FchReports == reports, "PnP teardown makes no resource report");
    if (!ConflictAt && RemoveMinor == IRP_MN_STOP_DEVICE) {
        Check(ClaimWorkDevice == parent && DriverObject.DriverUnload != NULL,
              "the queued empty report pins a normally unloadable image");
        Remove(parent);
        Check(ClaimDeletePending && References == 1, "remove leaves the queued claim worker's reference");
    }
    RefuseEmpty = (BOOLEAN)(FailRelease != 0);
    RunReportWork();
    if (FailRelease) {
        ULONG timers = TimersSet, errors = RestoreErrors, i;
        SMB_OWNER *owner = FindOwner(0xa0);

        Check(PendingDrop(owner) &&
              !Attached && RetryReference == parent && References == 1 &&
              DriverObject.DriverUnload == Unload &&
              FchRanges == 3 && AcceptedFch.Pm && ReserveArmed,
              "failed empty report keeps the accepted claim and schedules a retry");
        if (FailRelease == 1) {
            RefuseEmpty = FALSE;
            if (ReserveArmed) FireReserveTimer();
            Check(!Owners && !AcceptedFch.Pm && !FchRanges && FchReports == reports + 2 &&
                  !ReserveArmed && !ReserveTries && !RetryReference && !References && !LiveDevices &&
                  DriverObject.DriverUnload == Unload,
                  "successful retry releases the claim, detached owner and temporary reference");
        } else {
            for (i = 0; i < 120 && ReserveArmed; i++) FireReserveTimer();
            Check(i == 120 && TimersSet == timers + 119 && !ReserveArmed &&
                  FchReports == reports + 121 && FindOwner(0xa0) == owner &&
                  FchRanges == 3 && RestoreErrors == errors + 1 && !RetryReference && !References &&
                  DriverObject.DriverUnload == NULL,
                  "failed empty report exhausts the retry budget and logs once");
            KickReport();
            RunReportWork();
            Check(FchReports == reports + 121 && RestoreErrors == errors + 1,
                  "later kicks do not restart exhausted retries");
        }
    }
    RefuseEmpty = FALSE;
    Check(!DrainFchOnStop, "orderly FCH stop drains the engine before withdrawing");
    DrainFchOnStop = FALSE;
    Check(!SmbHostCount && Maps == Unmaps, "FCH teardown retires host and mappings");
    Check(FchRanges == (!ConflictAt && (FailRelease == 2 || RemoveMinor != IRP_MN_STOP_DEVICE) ? 3UL : 0UL),
          "FCH releases clean claims and retains forced-loss claims");
    if (RemoveMinor == IRP_MN_SURPRISE_REMOVAL) Remove(parent);
    Check(Maps == Unmaps && !LiveDevices && !References,
          "FCH leaves no mapping or device reference after removal");
    if (!ConflictAt && RemoveMinor != IRP_MN_STOP_DEVICE) {
        NT_SMB_BINDING rebound;
        ULONG after = SmbHardware;

        Check(WdmSmbBind(0xa0, 0x790b1022UL, &rebound) == PLAT_SMB_NOT_READY &&
              SmbHardware == after && FchReport[1].u.Generic.Start.QuadPart == 0xB00,
              "forced FCH removal keeps the original transaction claim across rebind");
    }
    while (Owners != NULL) {
        SMB_OWNER *old = Owners;
        Owners = old->Next;
        OsFree(old);
    }
    TestFch = FALSE;
}

#include "twdmi2c.inc"

static void CheckSkew(void)
{
#if RDC_SET_IMAGE == RDC_SET_IMAGE_PS2
    const NTSTATUS expected = STATUS_SUCCESS;
    static const WCHAR matching[] = L"RDCPS2\0other\0pLaTpS2\0";
    static const WCHAR prefix[] = L"RDCPS2\0platps2extra\0";
    DEVICE_OBJECT mouse = { 0 };
    PDEVICE_OBJECT fdo;
    const ULONG kind = WDM_FILTER;
    const PLAT_IMAGE *image = &Ps2Image;
#elif RDC_SET_IMAGE == RDC_SET_IMAGE_SMB
    const PLAT_IMAGE *image = &SmbImage;
#elif RDC_SET_IMAGE == RDC_SET_IMAGE_HIDI
    const PLAT_IMAGE *image = &HidiImage;
#endif
#if RDC_SET_IMAGE != RDC_SET_IMAGE_PS2
    const NTSTATUS expected = STATUS_UNSUCCESSFUL;
    const ULONG kind = WDM_FUNCTION;
    DEVICE_OBJECT mouse = { 0 };
#endif

    Setup(kind);
    SelectedImage = image;
    mouse.DeviceType = FILE_DEVICE_MOUSE;
    mouse.StackSize = 1;
    PlatNtPresent = TRUE;
    Check(Extension.AddDevice(&DriverObject, &mouse) == expected,
          "platnt AddDevice status for the built WDM image");
    Check(!NumFdos && !LiveDevices && !References, "platnt blocks FDO creation");
    PlatNtPresent = FALSE;
    if (LiveDevices) Remove(Fdos[NumFdos - 1]);

    Setup(kind);
    SelectedImage = image;
    PlatNtLoaded = TRUE;
    Check(Extension.AddDevice(&DriverObject, &mouse) == expected,
          "anonymous platnt AddDevice status for the built WDM image");
    Check(!NumFdos && !LiveDevices && !References, "anonymous platnt blocks FDO creation");
    PlatNtLoaded = FALSE;
    if (LiveDevices) Remove(Fdos[NumFdos - 1]);

#if RDC_SET_IMAGE == RDC_SET_IMAGE_PS2
    Setup(WDM_FILTER);
    SelectedImage = image;
    SkewMouse = &mouse;
    SkewFilters = matching;
    SkewFilterBytes = sizeof(matching);
    SkewFilterType = REG_MULTI_SZ;
    Check(Extension.AddDevice(&DriverObject, &mouse) == STATUS_SUCCESS &&
          !NumFdos && !LiveDevices, "platps2 blocks only the matching mouse");
    Check(!SkewKeys && !SkewIdBuffer && !SkewIrps && !References,
          "refused mouse lookup releases its handles, ID, IRP and device reference");
    if (NumFdos) Remove(Fdos[NumFdos - 1]);
    fdo = Add(&SkewSiblingPdo);
    Remove(fdo);

    SkewFilters = prefix;
    SkewFilterBytes = sizeof(prefix);
    fdo = Add(&mouse);
    Remove(fdo);
    SkewFilters = matching;
    SkewFilterBytes = sizeof(matching);
    SkewFilterType = REG_SZ;
    fdo = Add(&mouse);
    Remove(fdo);
    Check(!LiveDevices && !SkewKeys && !SkewIdBuffer && !SkewIrps && !References,
          "non-conflicting WDM attaches release all resources");
    SkewMouse = NULL;
    SkewFilters = NULL;
#endif
}

#include "ptp.c"

static BOOLEAN AgentAttached;

BOOLEAN RdcAgentPinchRoute(const USB_KEY_EVENT *Event)
{
    (void)Event;
    return AgentAttached;
}

void RdcAgentPinchZoom(SHORT Detents)
{
    if (AgentAttached && Detents) RecordPinch('Z');
}

void HidExtMouse(void *H, UCHAR B, LONG X, LONG Y, SHORT W, SHORT P)
{ (void)H; (void)B; (void)X; (void)Y; (void)W; (void)P; }

LONG HidGetField(const UCHAR *Report, ULONG Length, const HID_FIELD *Field, ULONG Index)
{ (void)Report; (void)Length; (void)Field; (void)Index; return 0; }

static char PinchOrder[16];
static ULONG PinchEvents;

static void RecordPinch(char Event)
{
    if (PinchEvents + 1 < sizeof(PinchOrder)) {
        PinchOrder[PinchEvents++] = Event;
        PinchOrder[PinchEvents] = 0;
    }
}

static BOOLEAN DelayPinchHelper;
static ULONG DelayedPinchWheel;

static void PinchWheel(void *Ctx, UCHAR B, LONG X, LONG Y, SHORT Wheel, SHORT Pan)
{
    (void)Ctx; (void)B; (void)X; (void)Y; (void)Pan;
    if (Wheel && DelayPinchHelper) DelayedPinchWheel++;
    else if (Wheel) RecordPinch('W');
}

static void CheckChildGesture(BOOLEAN (*Route)(void *, const USB_KEY_EVENT *),
                              void (*Zoom)(void *, SHORT), void *Context)
{
    PTP_STATE pad = { 0 };
    PTP_TOUCH fingers[2] = { { 1, 1000, 1000 }, { 2, 2000, 1000 } };

    PinchEvents = 0;
    PinchOrder[0] = 0;
    PtpInitPad(&pad, 0, 3000, 0, 2000, 0, PinchWheel, NULL);
    DelayPinchHelper = TRUE;
    DelayedPinchWheel = 0;
    pad.PinchKey = Route;
    pad.PinchWheel = Zoom;
    pad.PinchContext = Context;
    PtpFrame(&pad, fingers, 2, 0);
    Now += 150;
    PtpTick(&pad, NULL);
    Check(!PinchEvents && !ChildCtrlDown, "pinch resting fingers never press Ctrl");

    RejectPinchMake = TRUE;
    fingers[0].X = 850;
    fingers[1].X = 2150;
    PtpFrame(&pad, fingers, 2, 0);
    Check(!PinchEvents && !ChildCtrlDown, "pinch rejected make suppresses zoom wheel");
    RejectPinchMake = FALSE;
    fingers[0].X = 775;
    fingers[1].X = 2225;
    PtpFrame(&pad, fingers, 2, 0);
    Check(!strcmp(PinchOrder, "MW") && ChildCtrlDown, "pinch child make precedes wheel");
    Now += 100;
    fingers[0].X = 700;
    fingers[1].X = 2300;
    PtpFrame(&pad, fingers, 2, 0);
    Now += 149;
    PtpTick(&pad, NULL);
    Check(!strcmp(PinchOrder, "MWW") && ChildCtrlDown, "pinch last detent extends the hold");
    Now++;
    PtpTick(&pad, NULL);
    Check(!strcmp(PinchOrder, "MWWB") && !ChildCtrlDown, "pinch resting after zoom breaks Ctrl at 150 ms");
    PtpFrame(&pad, fingers, 2, 0);
    Check(!strcmp(PinchOrder, "MWWB"), "pinch resting after timeout does not make Ctrl again");

    fingers[0].X = 625;
    fingers[1].X = 2375;
    PtpFrame(&pad, fingers, 2, 0);
    PtpFrame(&pad, NULL, 0, 0);
    Check(!strcmp(PinchOrder, "MWWBMWB") && !ChildCtrlDown, "pinch lost contact breaks Ctrl immediately");
    fingers[0].X = 1000;
    fingers[1].X = 2000;
    PtpFrame(&pad, fingers, 2, 0);
    fingers[0].X = 850;
    fingers[1].X = 2150;
    PtpFrame(&pad, fingers, 2, 0);
    PtpFrame(&pad, fingers, 1, 0);
    Check(!strcmp(PinchOrder, "MWWBMWBMWB") && !ChildCtrlDown, "pinch end breaks Ctrl immediately");

    PinchEvents = 0;
    PinchOrder[0] = 0;
    PtpFrame(&pad, fingers, 2, 0);
    fingers[0].X -= 150;
    fingers[1].X += 150;
    PtpFrame(&pad, fingers, 2, 0);
    PtpInitPad(&pad, 0, 3000, 0, 2000, 0, PinchWheel, NULL);
    Check(!strcmp(PinchOrder, "MWB") && !ChildCtrlDown, "pinch pad reinit breaks Ctrl");
    Check(!DelayedPinchWheel, "pinch keyboard-child detents bypass the delayed WheelMode 2 helper");
    DelayPinchHelper = FALSE;
}

static void CheckAgentPinch(void)
{
    PTP_STATE pad = { 0 };
    PTP_TOUCH fingers[2] = { { 1, 1000, 1000 }, { 2, 2000, 1000 } };

    PinchSetting = TRUE;
    PinchEvents = 0;
    PinchOrder[0] = 0;
    PtpInitPad(&pad, 0, 3000, 0, 2000, 0, PinchWheel, NULL);
    PtpFrame(&pad, fingers, 2, 0);
    fingers[0].X = 850;
    fingers[1].X = 2150;
    PtpFrame(&pad, fingers, 2, 0);
    Check(!PinchEvents, "pinch without a child or agent sends no zoom");
    PtpFrame(&pad, NULL, 0, 0);

    AgentAttached = TRUE;
    PtpFrame(&pad, fingers, 2, 0);
    fingers[0].X = 700;
    fingers[1].X = 2300;
    PtpFrame(&pad, fingers, 2, 0);
    Now += 150;
    PtpTick(&pad, NULL);
    Check(!strcmp(PinchOrder, "Z"), "pinch attached agent can serve a pad without a child");
    AgentAttached = PinchSetting = FALSE;
}

static BOOLEAN SmbPinchPortsEmpty(void);

static void CheckPinchChild(BOOLEAN Hid, BOOLEAN Enabled, BOOLEAN Unload)
{
    DEVICE_OBJECT pdo = { 0 };
    DEVICE_OBJECT lowerFilter = { 0 };
    DRIVER_OBJECT lowerDriver = { 0 };
    PDEVICE_OBJECT parent, children[2], kbd = NULL, mouse = NULL;
    ULONG i, count;
    WDM_EXT *x;
    CM_RESOURCE_LIST resources = { 0 };
    PCM_PARTIAL_RESOURCE_DESCRIPTOR range = resources.List[0].PartialResourceList.PartialDescriptors;
    BOOLEAN (*route)(void *, const USB_KEY_EVENT *);
    void *context;

    PinchSetting = Enabled;
    if (Hid) {
        Setup(WDM_BUS);
        UseHidi = TRUE;
        ImageRoles = HidiRoles;
        SelectedImage = &HidiImage;
        BusAvailable = ProbeReady = PadWithoutKeyboard = TRUE;
        ProbeDeclined = BadBusVersion = FALSE;
    } else {
        SetupSmb();
        SmbHostCount = 0;
        pdo.Characteristics = (2 << 16) | 5;
    }
    Inventory = 1;
    resources.Count = resources.List[0].PartialResourceList.Count = 1;
    range->Type = CmResourceTypePort;
    range->Flags = CM_RESOURCE_PORT_IO;
    range->u.Port.Start.LowPart = Hid ? 0x1020 : 0x1000;
    range->u.Port.Length = 32;
    parent = Add(&pdo);
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, &resources);
    x = (WDM_EXT *)parent->DeviceExtension;
    if (!Hid) x->Translated->List[0].PartialResourceList.PartialDescriptors[0].u.Port.Start.LowPart = 0x2020;
    RunService(Now);
    count = I2cRelations(parent, children, RTL_NUMBER_OF(children));
    Check(count == (Enabled ? 2UL : 1UL), Hid ? "pinch HID pad keyboard child follows the setting" :
                                               "pinch SMBus keyboard child follows the setting");
    route = Hid ? WdmHidPinch : WdmSmbPinch;
    context = Hid ? (void *)HidDevice(x) : Controller(x)->Host;
    Check(!route(context, NULL), "pinch child route is absent before class connection");
    for (i = 0; i < count && i < RTL_NUMBER_OF(children); i++) {
        if (children[i]->DeviceType == FILE_DEVICE_MOUSE) {
            Check(NT_SUCCESS(Extension.AddDevice(&DriverObject, children[i])),
                  "pinch child mouse port attaches");
            mouse = Fdos[NumFdos - 1];
            Send(mouse, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
        }
    }
    for (i = 0; i < count && i < RTL_NUMBER_OF(children); i++) {
        if (children[i]->DeviceType == FILE_DEVICE_KEYBOARD) {
            const USB_KEY_EVENT down = { 0x1D, KEY_MAKE };
            WDM_EXT *port;

            if (Unload) {
                lowerFilter.DriverObject = &lowerDriver;
                lowerFilter.DeviceType = FILE_DEVICE_KEYBOARD;
                lowerFilter.StackSize = children[i]->StackSize + 1;
                children[i]->AttachedDevice = &lowerFilter;
            }
            Check(NT_SUCCESS(Extension.AddDevice(&DriverObject, children[i])),
                  "pinch child keyboard port attaches");
            kbd = Fdos[NumFdos - 1];
            port = (WDM_EXT *)kbd->DeviceExtension;
            Check(port->Nt.InputPort != NULL &&
                  RdcPinchOf(kbd) == (RDC_PINCH_PORT *)(port->Nt.InputPort + 1),
                  "pinch role storage follows the port state installed by the host");
            Check(port->Role != NULL &&
                  port->Role->ExtensionBytes >= sizeof(RDC_PINCH_PORT) &&
                  LastExtensionBytes >= port->Role->ExtensionBytes &&
                  (UCHAR *)RdcPinchOf(kbd) ==
                      (UCHAR *)port + LastExtensionBytes - port->Role->ExtensionBytes,
                  "pinch role storage matches the role bytes in the host allocation");
            Send(kbd, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
            Check(!route(context, NULL), "pinch child port start alone does not connect the class");
            ConnectedPinchPort = kbd;
            Check(route(context, NULL), "pinch child route uses the connected port");
            CheckChildGesture(route, Hid ? WdmHidPinchWheel : WdmSmbPinchWheel, context);
            Check(route(context, &down) && ChildCtrlDown, "pinch make accepted before keyboard power-down");
            {
                WDM_EXT *child = (WDM_EXT *)children[i]->DeviceExtension;
                ULONG touches;

                PowerPdo = children[i];
                PowerPort = kbd;
                PowerFilter = Unload ? &lowerFilter : NULL;
                FilterPowerCalls = 0;
                TrackedRemoveLock = &port->RemoveLock;
                PinchSystemSleep = PinchDeviceSleep = FALSE;
                if (Unload) {
                    Check(port->Lower == &lowerFilter && PowerPdo->AttachedDevice == &lowerFilter,
                          "pinch power fixture attaches above a lower filter");
                    Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3, NULL);
                    Check(!ChildCtrlDown && !route(context, &down),
                          "pinch S3 through lower filter releases Ctrl and blocks new makes");
                    Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, SystemPowerState, PowerSystemWorking, NULL);
                    Check(FilterPowerCalls == 2 && PinchPowerResult == STATUS_SUCCESS && route(context, &down),
                          "pinch S0 through lower filter reopens the route");
                    PinchSystemSleep = FALSE;       /* isolate the following D-state checks */
                }
                Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
                Check(!ChildCtrlDown && !route(context, &down),
                      "pinch D3 releases Ctrl and blocks new makes");
                child->Gone = TRUE;
                Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
                Check(PinchPowerResult == STATUS_NO_SUCH_DEVICE && !route(context, &down),
                      "pinch PDO failure on D0 keeps makes blocked");
                child->Gone = FALSE;
                Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
                Check(PinchPowerResult == STATUS_SUCCESS && route(context, &down),
                      Unload ? "pinch D0 through lower filter reopens the route" :
                               "pinch PDO success on D0 reopens the route");
                if (Unload) Check(FilterPowerCalls == 5, "pinch D0 and D3 traverse the lower filter");
                child->Gone = TRUE;
                Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
                Check(PinchPowerResult == STATUS_NO_SUCH_DEVICE && !ChildCtrlDown &&
                      route(context, &down), "pinch PDO failure on D3 restores the awake state");
                child->Gone = FALSE;
                FailBelowPinch = TRUE;
                Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
                FailBelowPinch = FALSE;
                Check(LatePinchIrp == NULL && !TrackedRemoveCount && !ChildCtrlDown && !route(context, &down),
                      "pinch pended D3 failure without a PDO result keeps makes blocked");
                Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
                Check(route(context, &down), "pinch confirmed D0 reopens after failure before PDO");
                AllocFails = TRUE;
                Check(Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL) ==
                      STATUS_INSUFFICIENT_RESOURCES && !ChildCtrlDown && route(context, &down),
                      "pinch host failure before forwarding restores the awake state");
                AllocFails = FALSE;
                touches = PinchPowerTouches;
                RejectRemoveLock = TRUE;
                Check(Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL) ==
                      STATUS_DELETE_PENDING && touches == PinchPowerTouches && ChildCtrlDown,
                      "pinch remove-lock failure allows no port or class access");
                RejectRemoveLock = FALSE;
                port->Gone = TRUE;
                touches = PinchPowerTouches;
                Send(kbd, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
                Check(touches == PinchPowerTouches && ChildCtrlDown,
                      "pinch power on a gone port allows no port or class access");
                port->Gone = FALSE;
                PowerFilter = PowerPort = PowerPdo = NULL;
                Check(!TrackedRemoveCount, "pinch power releases every remove lock");
                TrackedRemoveLock = NULL;
                PinchDeviceSleep = FALSE;
            }
            Check(route(context, &down) && ChildCtrlDown, "pinch make accepted before mouse power-down");
            Send(mouse, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
            Check(!ChildCtrlDown, "pinch child releases Ctrl before mouse power-down");
            Send(mouse, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
            if (Unload) {
                Check(route(context, &down) && ChildCtrlDown, "pinch make accepted before unload");
                StopImage();
                Check(!ChildCtrlDown, "pinch unload releases Ctrl");
            } else {
                Check(route(context, &down) && ChildCtrlDown, "pinch make accepted before child removal");
            }
            Remove(kbd);
            Check(Hid ? IsListEmpty(&PinchPorts) : SmbPinchPortsEmpty(),
                  "pinch keyboard removal unlinks the PDO association");
            Check(!ChildCtrlDown, "pinch child removal releases Ctrl");
            Check(!route(context, NULL), "pinch child route clears at port removal");
            ConnectedPinchPort = NULL;
        }
    }
    Check((kbd != NULL) == Enabled, "pinch child has the keyboard device type only when enabled");
    if (mouse != NULL) Remove(mouse);
    Send(parent, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, 0, 0, NULL);
    for (i = 0; i < count && i < RTL_NUMBER_OF(children); i++) Remove(children[i]);
    Remove(parent);
    if (!Hid) {
        SMB_OWNER *owner = FindOwner(0x315);

        /* Each pinch case starts after a fresh boot of the controller. */
        if (owner != NULL) FreeOwner(owner);
    }
    PinchSetting = PadWithoutKeyboard = FALSE;
}

int __cdecl main(int argc, char **argv)
{
    DEVICE_OBJECT pdo1 = { 0 }, pdo2 = { 0 }, foreign = { 0 };
    PDEVICE_OBJECT a, b;
    CM_RESOURCE_LIST list = { 0 };
    ULONG before;
    WDM_EXT *x;

    CheckSkew();
    if (argc == 2 && strcmp(argv[1], "skew") == 0) goto report;
    CheckPs2Roles();
    CheckPs2Dispatch();
    if (argc == 2 && strlen(argv[1]) == 1 && argv[1][0] >= 'a' && argv[1][0] <= 'k') {
        char which = argv[1][0];

        if (which == 'd' || which == 'e') CheckFchIdentityLoss((BOOLEAN)(which == 'e'));
        else if (which == 'g' || which == 'h') CheckFchSelectorLoss((BOOLEAN)(which == 'h'));
        else if (which == 'i') CheckFchSelectorUnavailable();
        else if (which == 'j') CheckFchSingleMmioSample();
        else if (which == 'k') CheckFchStagedStop();
        else CheckFchAdmission(which);
        printf("twdm case (%c): %d checks, %d failures\n", which, Checks, Failures);
        return Failures != 0;
    }

    Setup(WDM_FILTER);
    Check(Extension.AddDevice(&DriverObject, &foreign) == STATUS_SUCCESS && NumFdos == 0,
          "filter AddDevice succeeds without creating a device for an unmatched PDO");
    a = Add(&pdo1);
    b = Add(&pdo2);
    list.Count = list.List[0].PartialResourceList.Count = 1;
    list.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypePort;
    list.List[0].PartialResourceList.PartialDescriptors[0].u.Port.Length = 8;
    Given = &list;
    Check(NT_SUCCESS(Send(a, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, &list)), "first start");
    Given = NULL;
    RunService(Now);
    Check(Starts == 1 && Inits == 0, "first start waits for the other attached devnode");
    LowerFails = TRUE;
    Check(!NT_SUCCESS(Send(b, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL)),
          "failed lower start does not enter the barrier");
    LowerFails = FALSE;
    Check(NT_SUCCESS(Send(b, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL)), "second start");
    RunService(Now);
    Check(Inits == 1 && Passes == 1, "all matching devices start the image immediately");
    before = LowerPnp;
    Check(Send(a, IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE, 0, 0, NULL) == STATUS_DEVICE_BUSY &&
          Send(a, IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE, 0, 0, NULL) == STATUS_DEVICE_BUSY &&
          LowerPnp == before, "query stop and query remove are refused above i8042prt");
    Check(Send(a, IRP_MJ_POWER, IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3, NULL) == STATUS_SUCCESS &&
          Suspends == 0, "PS/2 system power passes to the owner");
    Send(a, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    Send(b, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    RunService(Now);
    Check(Suspends == 1 && DeviceSuspends == 2 && Passes == 1, "one image suspend, two device suspends");
    LowerFails = TRUE;
    Send(a, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    LowerFails = FALSE;
    Check(DeviceResumes == 0, "a failed lower D0 leaves the device suspended");
    Send(a, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    RunService(Now);
    Check(DeviceResumes == 1 && Resumes == 0 && Passes == 1, "first D0 resumes its device only");
    Send(b, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    RunService(Now);
    Check(DeviceResumes == 2 && Resumes == 1 && Passes == 2, "worker resumes after the last D0");
    LowerFails = TRUE;
    Send(b, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    LowerFails = FALSE;
    Check(DeviceResumes == 3 && Resumes == 2 && Sleeping == 0, "failed sleep restores the previously powered device");
    Send(a, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, 0, 0, NULL);
    RunService(Now);
    Check(Shutdowns == 1 && StopCalls == 1 && Passes == 2 && RestartRequired,
          "surprise removal stops module and worker service");
    Remove(a);
    Remove(b);
    Check(Shutdowns == 1 && StopCalls == 2, "final removal releases both stacks once");

    Setup(WDM_FUNCTION);
    Check(Extension.AddDevice(&DriverObject, &foreign) == STATUS_NO_SUCH_DEVICE && NumFdos == 0,
          "function image reports an unmatched PDO as an error");
    a = Add(&pdo1);
    LowerFails = TRUE;
    Check(Send(a, IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE, 0, 0, NULL) == STATUS_UNSUCCESSFUL &&
          Queries == 0 && !((WDM_EXT *)a->DeviceExtension)->QueryPending,
          "failed lower query releases the start barrier reservation");
    LowerFails = FALSE;
    Now = 0xFFFFFF00UL;
    Send(a, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    Now += 29999;
    RunService(Now);
    Check(Inits == 0, "a matching devnode without AddDevice still holds the barrier");
    Now++;
    RunService(Now);
    Check(Inits == 1 && Passes == 1, "deadline starts with the available device across clock wrap");
    b = Add(&pdo2);
    Send(b, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    x = (WDM_EXT *)b->DeviceExtension;
    Check(x->Started && !x->Active && Starts == 1, "late device is deferred until reboot");
    Send(a, IRP_MJ_POWER, IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3, NULL);
    Check(Suspends == 1 && DeviceSuspends == 1 && Paused, "function policy requests device D3");
    Send(a, IRP_MJ_POWER, IRP_MN_SET_POWER, SystemPowerState, PowerSystemWorking, NULL);
    Check(DeviceResumes == 1 && Resumes == 1 && !Paused, "function policy requests device D0");
    Remove(b);
    Remove(a);

    Setup(WDM_FILTER);
    Inventory = 1;
    a = Add(&pdo1);
    Send(a, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    Check(NT_SUCCESS(Send(a, IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE, 0, 0, NULL)),
          "query can succeed before the image starts");
    RunService(Now);
    Check(Inits == 0, "successful query reserves the stop before module init");
    Send(a, IRP_MJ_PNP, IRP_MN_CANCEL_STOP_DEVICE, 0, 0, NULL);
    RunService(Now);
    Check(Inits == 1, "cancel-stop releases the start barrier");
    Remove(a);
    CheckChildren(TRUE);
    CheckChildren(FALSE);
    CheckEarlyMouse();
    CheckSmb();
    CheckMouseDiscovery();
    CheckRetainedQueries(FALSE);
    CheckRetainedQueries(TRUE);
    CheckSmbDisabled();
    CheckSmbWithoutTranslation();
    CheckDiscoveryPeerRemoval();
    CheckDiscoveryBarrier(TRUE);
    CheckDiscoveryBarrier(FALSE);
    CheckFchDiscoveryRetry(TRUE);
    CheckFchDiscoveryRetry(FALSE);
    CheckFchAdmission('a');
    CheckFchAdmission('b');
    CheckFchAdmission('c');
    CheckFchIdentityLoss(FALSE);
    CheckFchIdentityLoss(TRUE);
    CheckFchIdentityLossAtOpen();
    CheckFchAdmission('f');
    CheckFchSelectorLoss(FALSE);
    CheckFchSelectorLoss(TRUE);
    CheckFchSelectorUnavailable();
    CheckFchAdmissionLimit();
    CheckFchSingleMmioSample();
    CheckFchStagedStop();
    CheckFchDiscoveryExhaustion();
    CheckFchLifecycle(0, IRP_MN_STOP_DEVICE, FALSE, FALSE);
    CheckFchLifecycle(0, IRP_MN_STOP_DEVICE, 1, FALSE);
    CheckFchLifecycle(0, IRP_MN_STOP_DEVICE, 2, FALSE);
    CheckFchLifecycle(0, IRP_MN_STOP_DEVICE, FALSE, TRUE);
    CheckFchLifecycle(0, IRP_MN_SURPRISE_REMOVAL, FALSE, FALSE);
    CheckFchLifecycle(0, IRP_MN_REMOVE_DEVICE, FALSE, FALSE);
    CheckFchLifecycle(1, IRP_MN_REMOVE_DEVICE, FALSE, FALSE);
    CheckGpioClaims();
    CheckFchLifecycle(3, IRP_MN_REMOVE_DEVICE, FALSE, FALSE);
    CheckI2cStart(FALSE, FALSE, FALSE);
    CheckI2cStart(TRUE, FALSE, FALSE);
    CheckI2cStart(TRUE, TRUE, FALSE);
    CheckI2cStart(TRUE, FALSE, TRUE);
    CheckHidiStart(TRUE);
    CheckHidiDecline();
    CheckHidiStart(FALSE);
    CheckPinchChild(FALSE, FALSE, FALSE);
    CheckPinchChild(FALSE, TRUE, FALSE);
    CheckPinchChild(TRUE, FALSE, FALSE);
    CheckPinchChild(TRUE, TRUE, FALSE);
    CheckPinchChild(FALSE, TRUE, TRUE);
    CheckPinchChild(TRUE, TRUE, TRUE);
    CheckAgentPinch();
report:
    printf("twdm: %d checks, %d failures\n", Checks, Failures);
    printf("RESULT twdm %s (%d checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}

/* Compile the discovery fixture's SMBus entry after the per-image checks. */
#define PlatImage SmbImage
#undef RDC_SET_IMAGE
#define RDC_SET_IMAGE RDC_SET_IMAGE_SMB
#define DriverEntry SmbDriverEntry
#define HostAddDevice SmbHostAddDevice
#define AddInputDevice SmbAddInputDevice
#define RdcAgentPinchRoute SmbEntryAgentPinchRoute
#define RdcAgentPinchZoom SmbEntryAgentPinchZoom
#define PinchPortPower SmbPinchPortPower
#define PortPower SmbPortPower
#define PortPnp SmbPortPnp
#define PinchPortsLock SmbPinchPortsLock
#define PinchPorts SmbPinchPorts
#define PinchPortPnp SmbPinchPortPnp
#define PinchPortForPdo SmbPinchPortForPdo
#include "rdchentry.c"
#undef RdcAgentPinchZoom
#undef PortPower
#undef PortPnp
#undef PinchPortsLock
#undef PinchPorts
#undef PinchPortPnp
#undef PinchPortForPdo
#undef PinchPortPower
#undef RdcAgentPinchRoute
#undef AddInputDevice
#undef HostAddDevice
#undef DriverEntry
#undef PlatImage
#undef RDC_SET_IMAGE

static BOOLEAN SmbPinchPortsEmpty(void)
{
    return IsListEmpty(&SmbPinchPorts);
}

/* vmwhost.c: the look for the VMware Tools mouse driver, tvmwtools.c */
void VmwHostStart(void) {}
