/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <setjmp.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include "ntdrv.h"
#include "platimg.h"
#include "rdchctl.h"
#include "rdchdiag.h"
#include "../../core/status/rdchstat.c"
#define zero live_zero
#define put16 live_put16
#define put32 live_put32
#define get16 live_get16
#define get32 live_get32
#include "../../core/status/rdchlive.c"
#undef zero
#undef put16
#undef put32
#undef get16
#undef get32
#define put16 reload_put16
#define put32 reload_put32
#define get16 reload_get16
#define get32 reload_get32
#include "../../core/status/rdchreload.c"
#undef put16
#undef put32
#undef get16
#undef get32
#include "../../win32/rdchmon/rdchmon_ioctl.h"

#undef NTSYSAPI
#define NTSYSAPI
#undef IoCompleteRequest
#define IoCompleteRequest FakeComplete
#undef ObDereferenceObject
#define ObDereferenceObject FakeDereference
#define KeGetCurrentIrql FakeIrql
#undef KeRaiseIrql
#undef KeLowerIrql
#define KeRaiseIrql FakeRaise
#define KeLowerIrql FakeLower
static void FakeRaise(KIRQL To, KIRQL *Old);
static void FakeLower(KIRQL To);
#define RtlInitUnicodeString FakeInitString
#define ZwOpenKey FakeOpenKey
#define ZwQueryValueKey FakeQuery
#define ZwClose FakeClose
#define IoCreateDevice FakeCreateDevice
#define IoDeleteDevice FakeDeleteDevice
#define IoCreateSymbolicLink FakeCreateLink
#define IoDeleteSymbolicLink FakeDeleteLink
#define IoRegisterShutdownNotification FakeShutdown
#define IoUnregisterShutdownNotification FakeUnregister
#define RtlCreateSecurityDescriptor FakeCreateSecurity
#define RtlSetOwnerSecurityDescriptor FakeSetOwner
#define RtlSetGroupSecurityDescriptor FakeSetGroup
#define RtlSetDaclSecurityDescriptor FakeSetDacl
#define RtlCreateAcl FakeCreateAcl
#define RtlAddAccessAllowedAce FakeAddAce
#define RtlMapGenericMask FakeMap
#define SeLockSubjectContext FakeLockSubject
#define SeUnlockSubjectContext FakeUnlockSubject
#define SeAccessCheck FakeAccess
#define SeFreePrivileges FakeFreePrivileges
#define ExAllocatePoolWithTag FakeAlloc
#define ExFreePool FakeFree
#define IoGetAttachedDeviceReference FakeTop
#define PsCreateSystemThread FakeCreateThread
#define PsTerminateSystemThread FakeTerminateThread
#define ZwWaitForSingleObject FakeJoinThread
#define KeInitializeMutex FakeInitMutex
#define KeReleaseMutex FakeReleaseMutex
#define KeInitializeEvent FakeInitEvent
#define KeWaitForSingleObject FakeWait
#define KeSetEvent FakeSetEvent
#define PoStartNextPowerIrp FakeNextPower
#define ObOpenObjectByPointer FakeOpenObject
#define ZwSetSecurityObject FakeSetSecurity

static DRIVER_OBJECT Driver;
static PDRIVER_OBJECT EntryObject = &Driver;
static DEVICE_OBJECT Device, SharedDevice;
static ULONG Ext[8];
static NT_EXT SharedExtension;
static FILE_OBJECT File;
static ACCESS_STATE Access;
static IO_SECURITY_CONTEXT Context;
static unsigned Checks, Failures, Completions, SharedCalls, WrongShared, PowerCalls;
static unsigned UnlinkCompletions;
static unsigned Refusals, Logs, Creates, Deletes, AceCount, AclBytes, AccessChecks, Frees;
static unsigned HoldName, Linked, Secured, ShutdownRegistrations, KeyReads;
static unsigned FailLink, FailSecurity, FailEntry;
static ACCESS_MASK EveryoneMask, AdminMask, SystemMask;
static PSECURITY_SUBJECT_CONTEXT SubjectLock;
static PSECURITY_DESCRIPTOR Descriptor;
static NTSTATUS RefusalStatus;
static ULONG Result[RDCH_LV_MAX_BLOCK / sizeof(ULONG)], Info;
static UCHAR SharedMajor;
static IO_STATUS_BLOCK Completed;     /* as the completion found it */
static unsigned PlacedEntries = IRP_MJ_MAXIMUM_FUNCTION + 1;

/* A page of the host process with nothing readable behind it. */
__declspec(dllimport) void *__stdcall VirtualAlloc(void *, unsigned long, unsigned long, unsigned long);

#if TEST_IMAGE == 1
#define EXPECT_DEVICE L"\\Device\\RdcPs2"
#define EXPECT_LINK L"\\DosDevices\\RDCPS2"
#define EXPECT_CAP RDCHCAP_PS2
#define EXPECT_CODE RDCH_DRV_PS2
#elif TEST_IMAGE == 2
#define EXPECT_DEVICE L"\\Device\\RdcSmb"
#define EXPECT_LINK L"\\DosDevices\\RDCSMB"
#define EXPECT_CAP RDCHCAP_SMBUS
#define EXPECT_CODE RDCH_DRV_SMBUS
#else
#define EXPECT_DEVICE L"\\Device\\RdcHidi"
#define EXPECT_LINK L"\\DosDevices\\RDCHIDI"
#define EXPECT_CAP RDCHCAP_I2C_HID
#define EXPECT_CODE RDCH_DRV_I2CHID
#endif

static void Check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        printf("FAIL ctl: %s\n", what);
        Failures++;
    }
}

static KIRQL CurrentIrql;
static PKEVENT StatusEvent;
static BOOLEAN StatusSignaled;
static unsigned StatusCalls;
static void (*AfterStatusSample)(void);
static KIRQL FakeIrql(void) { return CurrentIrql; }
static void FakeRaise(KIRQL To, KIRQL *Old) { *Old = CurrentIrql; CurrentIrql = To; }
static void FakeLower(KIRQL To) { CurrentIrql = To; }

static VOID InitStatusEvent(PKEVENT E, EVENT_TYPE Type)
{
    Check(Type == SynchronizationEvent, "initialize passive Status gate");
    StatusEvent = E;
    StatusSignaled = TRUE;
}

static LONG SetStatusEvent(void)
{
    Check(!StatusSignaled && CurrentIrql == PASSIVE_LEVEL, "release held Status gate");
    StatusSignaled = TRUE;
    return 0;
}

static NTSTATUS WaitStatusEvent(PLARGE_INTEGER Timeout)
{
    Check(StatusSignaled && CurrentIrql == PASSIVE_LEVEL && !Timeout,
          "acquire Status gate at passive level");
    StatusSignaled = FALSE;
    return STATUS_SUCCESS;
}
static VOID FakeComplete(PIRP Irp, CCHAR Boost)
{
    (void)Boost;
#ifdef TEST_MON_DISPATCH
    if (Irp->UserIosb) *Irp->UserIosb = Irp->IoStatus;
#endif
    Completed = Irp->IoStatus;
    Completions++;
}
static VOID FakeInitString(PUNICODE_STRING Name, PCWSTR Text)
{ Name->Buffer = (PWSTR)Text; Name->Length = (USHORT)(wcslen(Text) * sizeof(WCHAR)); }
static NTSTATUS FakeOpenKey(PHANDLE Key, ACCESS_MASK Mask, POBJECT_ATTRIBUTES Attr)
{ (void)Mask; (void)Attr; *Key = (HANDLE)1; return STATUS_SUCCESS; }
static NTSTATUS FakeClose(HANDLE Handle)
{ Check(Handle == (HANDLE)1 || Handle == (HANDLE)78, "close opened handle"); return STATUS_SUCCESS; }
static ULONG ReloadInput;
static BOOLEAN ReloadFails, InvertStored, PadStored;        /* record 0048 */
static NTSTATUS FakeQuery(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class,
                          PVOID Data, ULONG Length, PULONG Used)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = Data;

    (void)Key; (void)Class; (void)Length;
    if (ReloadFails) return STATUS_ACCESS_DENIED;
    if ((InvertStored && !wcscmp(Name->Buffer, L"MouseSwapButtons")) || (PadStored && !wcscmp(Name->Buffer, L"TouchpadAccel"))) {
        value->Type = REG_DWORD;
        value->DataLength = sizeof(ULONG);
        *(PULONG)value->Data = InvertStored;
        *Used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (wcscmp(Name->Buffer, L"DebugLevel") != 0) return STATUS_OBJECT_NAME_NOT_FOUND;
    KeyReads++;
    value->Type = REG_DWORD;
    value->DataLength = sizeof(ULONG);
    *(PULONG)value->Data = 1;
    *Used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG);
    return STATUS_SUCCESS;
}

static NTSTATUS FakeCreateDevice(PDRIVER_OBJECT Object, ULONG Bytes, PUNICODE_STRING Name,
                                DEVICE_TYPE Type, ULONG Characteristics, BOOLEAN Exclusive,
                                PDEVICE_OBJECT *New)
{
    Check(Object == EntryObject && Bytes <= sizeof(Ext) && wcscmp(Name->Buffer, EXPECT_DEVICE) == 0 &&
          Type == FILE_DEVICE_UNKNOWN && !Exclusive, "named control device");
    (void)Characteristics;
    if (HoldName || Linked) return STATUS_OBJECT_NAME_COLLISION;
    Creates++;
    memset(Ext, 0, sizeof(Ext));
    Device.DeviceExtension = Ext;
    Device.DriverObject = Object;
    Device.Flags = DO_DEVICE_INITIALIZING;
    Secured = 0;
    *New = &Device;
    return STATUS_SUCCESS;
}

static VOID FakeDeleteDevice(PDEVICE_OBJECT Old)
{
    Check(Old == &Device && !Linked, "delete after removing link");
    Deletes++;
}

static NTSTATUS FakeCreateLink(PUNICODE_STRING Link, PUNICODE_STRING Name)
{
    Check(wcscmp(Link->Buffer, EXPECT_LINK) == 0 && wcscmp(Name->Buffer, EXPECT_DEVICE) == 0,
          "expected DOS link");
    Check((Device.Flags & DO_DEVICE_INITIALIZING) != 0 && AceCount == 3,
          "link made after ACL construction and before clearing initializing");
#ifdef USB_WDM
    Check(Secured, "device DACL installed before publication");
#endif
    if (FailLink) return STATUS_UNSUCCESSFUL;
    Linked = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS FakeShutdown(PDEVICE_OBJECT Dev)
{
    Check(Dev == &Device, "own shutdown registration");
    ShutdownRegistrations++;
    return STATUS_SUCCESS;
}
static VOID FakeUnregister(PDEVICE_OBJECT Dev)
{ Check(Dev == &Device, "unregister shutdown on failure"); ShutdownRegistrations--; }

static NTSTATUS FakeCreateSecurity(PSECURITY_DESCRIPTOR Sd, ULONG Revision)
{
    Descriptor = Sd;
    Check(Revision == SECURITY_DESCRIPTOR_REVISION, "security revision");
    return FailSecurity ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static NTSTATUS FakeCreateAcl(PACL Acl, ULONG Bytes, ULONG Rev)
{
    (void)Acl;
    Check(Rev == ACL_REVISION, "ACL revision");
    AceCount = 0;
    AclBytes = Bytes - sizeof(ACL);
    return STATUS_SUCCESS;
}

static NTSTATUS FakeSetDacl(PSECURITY_DESCRIPTOR Sd, BOOLEAN Present, PACL Acl, BOOLEAN Defaulted)
{
    Check(Sd == Descriptor && Present && Acl != NULL && !Defaulted, "attach the built ACL");
    return STATUS_SUCCESS;
}

static VOID FakeMap(PACCESS_MASK Desired, PGENERIC_MAPPING Map)
{
    ACCESS_MASK desired = *Desired;

    Check(Map->GenericRead == FILE_GENERIC_READ && Map->GenericWrite == FILE_GENERIC_WRITE &&
          Map->GenericExecute == FILE_GENERIC_EXECUTE && Map->GenericAll == FILE_ALL_ACCESS,
          "file generic mapping");
    if (desired & GENERIC_READ) desired |= Map->GenericRead;
    if (desired & GENERIC_WRITE) desired |= Map->GenericWrite;
    if (desired & GENERIC_EXECUTE) desired |= Map->GenericExecute;
    if (desired & GENERIC_ALL) desired |= Map->GenericAll;
    *Desired = desired & ~(GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL);
}

typedef enum { OpenNoState, OpenUnchecked, OpenLegacy, OpenWdm } OPEN_ACCESS;

static void ModelOpen(ACCESS_MASK Requested, unsigned Token, OPEN_ACCESS DeviceAccess)
{
    GENERIC_MAPPING mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
    ACCESS_MASK remaining = Requested, granted = 0;

    memset(&Access, 0, sizeof(Access));
    Access.SubjectSecurityContext.PrimaryToken = (PACCESS_TOKEN)Token;
    /* Leave generics in the original mask to exercise the driver's mapping. */
    Access.OriginalDesiredAccess = Requested;
    Context.AccessState = DeviceAccess == OpenNoState ? NULL : &Access;
    if (Context.AccessState != NULL)
        FakeMap(&remaining, &mapping);
    if (DeviceAccess == OpenLegacy || DeviceAccess == OpenWdm) {
        ACCESS_MASK mask = DeviceAccess == OpenLegacy || Token ? FILE_ALL_ACCESS : FILE_GENERIC_READ;

        if (!(remaining & ~(mask | MAXIMUM_ALLOWED))) {
            granted = (remaining & MAXIMUM_ALLOWED) ? mask : remaining;
            remaining &= ~(granted | MAXIMUM_ALLOWED);
        }
    }
    Access.PreviouslyGrantedAccess = granted;
    Access.RemainingDesiredAccess = remaining;
    Context.DesiredAccess = remaining;
}

static VOID FakeFreePrivileges(PPRIVILEGE_SET Privileges)
{ Check(Privileges != NULL && SubjectLock == NULL, "free privileges after unlock"); Frees++; }

static VOID FakeLockSubject(PSECURITY_SUBJECT_CONTEXT Subject)
{
    Check(Subject == &Access.SubjectSecurityContext && !SubjectLock, "lock the create subject");
    SubjectLock = Subject;
}

static VOID FakeUnlockSubject(PSECURITY_SUBJECT_CONTEXT Subject)
{
    Check(Subject == SubjectLock, "unlock the checked subject");
    SubjectLock = NULL;
}

static BOOLEAN FakeAccess(PSECURITY_DESCRIPTOR Sd, PSECURITY_SUBJECT_CONTEXT Subject,
                          BOOLEAN Locked, ACCESS_MASK Desired, ACCESS_MASK Previous,
                          PPRIVILEGE_SET *Privileges, PGENERIC_MAPPING Map,
                          KPROCESSOR_MODE Mode, PACCESS_MASK Granted, PNTSTATUS Status)
{
    static PRIVILEGE_SET privilege;
    ACCESS_MASK mask = EveryoneMask;

    Check(Sd == Descriptor && Subject == &Access.SubjectSecurityContext &&
          Subject == SubjectLock && Locked && Previous == 0 && Mode == UserMode, "check the locked requester");
    if (Subject->PrimaryToken == (PACCESS_TOKEN)1) mask |= AdminMask;
    if (Subject->PrimaryToken == (PACCESS_TOKEN)2) mask |= SystemMask;
    Check(!(Desired & (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL)),
          "map requested access before checking the token");
    FakeMap(&Desired, Map);
    AccessChecks++;
    *Privileges = &privilege;
    *Granted = (Desired & MAXIMUM_ALLOWED) ? mask : Desired & mask;
    *Status = (Desired & ~(mask | MAXIMUM_ALLOWED)) ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
    return NT_SUCCESS(*Status);
}

ULONG UsbDebugLevel;

void UsbMemCpy(void *Dst, const void *Src, ULONG Size)
{ memcpy(Dst, Src, Size); }
void UsbLog(ULONG Level, const char *Format, ...)
{ (void)Level; (void)Format; }
int UsbFormat(char *Buffer, int Size, const char *Format, ...)
{
    int result;
    va_list args;
    va_start(args, Format);
    result = _vsnprintf(Buffer, Size, Format, args);
    va_end(args);
    return result;
}
void OsLogStr(const char *String)
{
    Check(strstr(String, "nt: the control device was not created (") == String &&
          strstr(String, "); the log cannot be read\n") != NULL, "level 1 failure line");
    Logs++;
}
#if defined(USB_WDM) && !defined(TEST_MON_DISPATCH)
static unsigned ThreadFailureReports;
#endif

void RdcRefuseControl(ULONG Reason, ULONG Detail, NTSTATUS Status)
{
    Check(Reason == 99 && Detail == 1, "control refusal code");
    Refusals++;
    RefusalStatus = Status;
#if defined(USB_WDM) && !defined(TEST_MON_DISPATCH)
    if (Status == STATUS_NO_MEMORY) ThreadFailureReports++;
#endif
}

const PLAT_IMAGE PlatImage = { "fixture" };

#ifdef USB_WDM
static DRIVER_EXTENSION DriverExtension;
static DEVICE_OBJECT Pdo, Pdo2, Fdo, Fdo2;
static NT_EXT FdoExt, Fdo2Ext;
static PKSTART_ROUTINE ThreadEntry;
static PVOID ThreadContext;
static jmp_buf Parked;
static unsigned Joined, Terminated, TimedWaits, TimeoutTicks;
#ifndef TEST_MON_DISPATCH
static unsigned ThreadAttempts, FailThread;
#endif
static PVOID Mutex, Event;
static unsigned Locked, Signaled, Unloads, NoAttach;
static unsigned FailTracking, RemoveHandled;
static unsigned TopReferences;

static NTSTATUS FakeOpenObject(PVOID Object, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Mask,
                               POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    Check(Object == &Device && Attributes == OBJ_KERNEL_HANDLE && !State && !Type &&
          Mask == WRITE_DAC && Mode == KernelMode, "open control object to set DACL");
    *Handle = (HANDLE)1;
    return STATUS_SUCCESS;
}

static NTSTATUS FakeSetSecurity(HANDLE Handle, SECURITY_INFORMATION Security, PSECURITY_DESCRIPTOR Sd)
{
    Check(Handle == (HANDLE)1 && Security == DACL_SECURITY_INFORMATION && Sd == Descriptor,
          "set the device DACL");
    Secured = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS Send(PDEVICE_OBJECT Dev, UCHAR Major, UCHAR Minor, KPROCESSOR_MODE Mode,
                     ULONG Code, ULONG Length, NTSTATUS Initial);

static NTSTATUS FakeDeleteLink(PUNICODE_STRING Link)
{
    Check(Linked && wcscmp(Link->Buffer, EXPECT_LINK) == 0 && RemoveHandled,
          "unlink the published device after shared remove");
    Check(Send(&Device, IRP_MJ_DEVICE_CONTROL, 0, KernelMode, RDCHCTL_GET_VERSION, 8, STATUS_SUCCESS)
          == STATUS_DELETE_PENDING, "mark deleted before unlinking");
    UnlinkCompletions++;
    Linked = 0;
    return STATUS_SUCCESS;
}

static PVOID FakeAlloc(POOL_TYPE Pool, SIZE_T Bytes, ULONG Tag)
{ (void)Pool; (void)Tag; return FailTracking ? NULL : malloc(Bytes); }
static VOID FakeFree(PVOID Memory) { free(Memory); }

static PDEVICE_OBJECT FakeTop(PDEVICE_OBJECT Dev)
{
    TopReferences++;
    while (Dev->AttachedDevice != NULL) Dev = Dev->AttachedDevice;
    return Dev;
}

static VOID FakeDereference(PVOID Object)
{ (void)Object; TopReferences--; }

static NTSTATUS NTAPI FakeCreateThread(PHANDLE Thread, ULONG Access, POBJECT_ATTRIBUTES Attr,
                                     HANDLE Process, PCLIENT_ID Id, PKSTART_ROUTINE Start, PVOID Context)
{
    Check(Access == SYNCHRONIZE && Attr->Attributes == OBJ_KERNEL_HANDLE && !Process && !Id,
          "create a joinable kernel retry thread");
#ifndef TEST_MON_DISPATCH
    ThreadAttempts++;
    if (FailThread) {
        FailThread = 0;
        return STATUS_NO_MEMORY;
    }
#endif
    ThreadEntry = Start;
    ThreadContext = Context;
    *Thread = (HANDLE)78;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FakeTerminateThread(NTSTATUS Status)
{
    Check(Status == STATUS_SUCCESS && !Locked, "retry thread terminates outside the mutex");
    Terminated++;
    return STATUS_SUCCESS;
}

static void RunRetry(unsigned Ticks)
{
    TimeoutTicks = Ticks;
    if (setjmp(Parked) == 0)
        ThreadEntry(ThreadContext);
}

static NTSTATUS NTAPI FakeJoinThread(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    Check(Handle == (HANDLE)78 && !Alertable && Timeout == NULL && !Locked && Signaled,
          "unload joins the signalled thread outside the mutex");
    RunRetry(0);
    Check(Terminated == 1, "retry thread stopped before unload");
    Joined++;
    return STATUS_SUCCESS;
}

static VOID FakeInitMutex(PKMUTEX Lock, ULONG Level)
{ (void)Level; Mutex = Lock; }
static LONG FakeReleaseMutex(PKMUTEX Lock, BOOLEAN Wait)
{ Check(Lock == Mutex && Locked && !Wait, "release lifetime mutex"); Locked = 0; return 0; }
static VOID FakeInitEvent(PKEVENT E, EVENT_TYPE Type, BOOLEAN State)
{
    if (State) InitStatusEvent(E, Type);
    else {
        Check(Type == SynchronizationEvent, "initialize retry wake event");
        Event = E;
        Signaled = State;
    }
}
static LONG FakeSetEvent(PKEVENT E, KPRIORITY Priority, BOOLEAN Wait)
{
    (void)Priority; (void)Wait;
    if (E == StatusEvent) return SetStatusEvent();
    Check(Event == E && Locked, "signal retry with mutex held");
    Signaled = 1;
    return 0;
}
static NTSTATUS FakeWait(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode,
                         BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable;
    if (Object == StatusEvent) return WaitStatusEvent(Timeout);
    if (Object == Mutex) {
        Check(!Locked, "lifetime mutex is not reentered");
        Locked = 1;
        return STATUS_SUCCESS;
    }
    Check(Object == Event && !Locked, "retry waits outside the mutex");
    if (Signaled) {
        Signaled = 0;
        return STATUS_SUCCESS;
    }
    if (Timeout != NULL) {
        Check(Timeout->QuadPart == -10000000, "retry delay is one second");
        TimedWaits++;
        if (TimeoutTicks != 0) {
            TimeoutTicks--;
            return STATUS_TIMEOUT;
        }
    }
    longjmp(Parked, 1);
    return STATUS_SUCCESS;
}

static VOID FakeNextPower(PIRP Irp) { (void)Irp; PowerCalls++; }

static NTSTATUS NTAPI SharedAdd(PDRIVER_OBJECT Object, PDEVICE_OBJECT Physical)
{
    PDEVICE_OBJECT functional = Physical == &Pdo ? &Fdo : &Fdo2;

    if (!NoAttach) {
        functional->DriverObject = Object;
        functional->DeviceExtension = Physical == &Pdo ? &FdoExt : &Fdo2Ext;
        Physical->AttachedDevice = functional;
    }
    return STATUS_SUCCESS;
}

static VOID NTAPI SharedUnload(PDRIVER_OBJECT Object)
{
    Check(Object == &Driver && Joined == 1 && Terminated == 1 && !Linked,
          "shared unload follows work rundown");
    Unloads++;
}

BOOLEAN RdcRefusePlatNt(const char *Image) { (void)Image; return FALSE; }
BOOLEAN RdcPs2FilterConflict(PDEVICE_OBJECT Physical) { (void)Physical; return FALSE; }
void RdcRefuse(ULONG Reason, ULONG Detail, const char *Peer, const char *Image)
{ (void)Reason; (void)Detail; (void)Peer; (void)Image; }

#ifdef PLAT_SMB_WDM
static unsigned SmbCalls;
static PDRIVER_DISPATCH HostPnpFixture;
static NTSTATUS NTAPI SmbPnpFixture(PDEVICE_OBJECT Dev, PIRP Irp)
{
    SmbCalls++;
    return HostPnpFixture(Dev, Irp);
}
void RdcImageEntry(PDRIVER_OBJECT Object)
{
    HostPnpFixture = Object->MajorFunction[IRP_MJ_PNP];
    Object->MajorFunction[IRP_MJ_PNP] = SmbPnpFixture;
}
#endif

#endif

#ifndef USB_WDM
static VOID FakeInitEvent(PKEVENT E, EVENT_TYPE Type, BOOLEAN State)
{ Check(State, "initialize signaled Status event"); InitStatusEvent(E, Type); }
static LONG FakeSetEvent(PKEVENT E, KPRIORITY Priority, BOOLEAN Wait)
{ (void)Priority; (void)Wait; Check(E == StatusEvent, "release Status event"); return SetStatusEvent(); }
static NTSTATUS FakeWait(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode,
                         BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable;
    Check(Object == StatusEvent, "wait for Status event");
    return WaitStatusEvent(Timeout);
}
#endif

#ifndef TEST_MON_DISPATCH
#undef KeInitializeSpinLock
#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#define KeInitializeSpinLock FakeInitSpin
#define KeAcquireSpinLock FakeLockSpin
#define KeReleaseSpinLock FakeUnlockSpin
static VOID FakeInitSpin(PKSPIN_LOCK Lock) { *Lock = 0; }
static VOID FakeLockSpin(PKSPIN_LOCK Lock, PKIRQL Old) { (void)Lock; *Old = PASSIVE_LEVEL; }
static VOID FakeUnlockSpin(PKSPIN_LOCK Lock, KIRQL Old) { (void)Lock; (void)Old; }
#ifdef RDC_WDM_PINCH
#undef ObReferenceObject
#define ObReferenceObject FakeReference
#define IoAcquireRemoveLockEx FakeAcquireRemove
#define IoReleaseRemoveLockEx FakeReleaseRemove

static VOID FakeReference(PVOID Object) { (void)Object; }

static NTSTATUS FakeAcquireRemove(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size)
{ (void)Lock; (void)Tag; (void)File; (void)Line; (void)Size; return STATUS_SUCCESS; }

static VOID FakeReleaseRemove(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{ (void)Lock; (void)Tag; (void)Size; }

void NtInputPinchPowerStart(PDEVICE_OBJECT Dev, ULONG_PTR Request, BOOLEAN System, BOOLEAN Down)
{ (void)Dev; (void)Request; (void)System; (void)Down; }

void NtInputPinchPowerDone(PDEVICE_OBJECT Dev, ULONG_PTR Request, BOOLEAN System, BOOLEAN Down,
                           NTSTATUS Status)
{ (void)Dev; (void)Request; (void)System; (void)Down; (void)Status; }
#endif
#endif

#include "rdchset.c"
#ifndef RDC_NT_SERIAL
volatile ULONG RdcSetSerial;
#endif
static unsigned Reloads;
static BOOLEAN MouseHeldNow;
void NtReload(struct rdch_reload *R)
{
    Reloads++;
    rdch_reload_wait(R, "StickImage", 0, RDCH_RL_WAIT_RESTART);
}
#if !defined(TEST_MON_DISPATCH) || !defined(RDC_NT_STATUS)     /* else ntinput.c's */
BOOLEAN NtMouseHeld(void) { return MouseHeldNow; }
#endif
#ifdef TEST_MON_DISPATCH
#include "tmonchannel.inc"
#else
static unsigned ChannelStarts, ChannelStops, ChannelCleanups;
#ifdef USB_WDM
void NtChannelInit(void) {}
void NtStatusStop(void) {}
#endif
void NtChannelStart(PDEVICE_OBJECT Dev)
{ Check(Dev == &Device, "start channel on control device"); ChannelStarts++; }
void NtChannelStop(PDEVICE_OBJECT Dev)
{ Check(Dev == &Device, "stop channel on control device"); ChannelStops++; }
void NtChannelCleanup(PDEVICE_OBJECT Dev, PFILE_OBJECT Owner)
{ Check(Dev == &Device && Owner == &File, "cleanup channel file"); ChannelCleanups++; }
BOOLEAN NtChannelZoom(LONG Detents)
{ (void)Detents; return FALSE; }
NTSTATUS NtChannelIoctl(PDEVICE_OBJECT Dev, PIRP Irp, BOOLEAN CanGrab)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    Check(Dev == &Device && sp->FileObject == &File, "channel IOCTL on control handle");
    if (sp->Parameters.DeviceIoControl.IoControlCode == RDCHCTL_MOUSE_GRAB &&
        sp->Parameters.DeviceIoControl.InputBufferLength >= sizeof(ULONG) && CanGrab) {
        Irp->IoStatus.Information = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (sp->Parameters.DeviceIoControl.OutputBufferLength == 136) return STATUS_PENDING;
    return STATUS_BUFFER_TOO_SMALL;
}
#endif
#ifndef TEST_MON_DISPATCH
static BOOLEAN StatusActive = TRUE;
#endif
static ULONG StatusCount;
static struct rdch_st_row StatusRow = { 1, 7, RDCH_ST_KIND_PAD, 0x87, 0, 0, 0, 0 };

#if RDC_SET_IMAGE == RDC_SET_IMAGE_PS2 && !defined(USB_WDM)
static ULONG PortState;
ULONG NtPs2PortState(void) { return PortState; }
#endif

ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count = StatusCount;
    ++StatusCalls;
    Check(!StatusSignaled, "provider called with Status gate held");
    if (count && Max) Rows[0] = StatusRow;
    if (AfterStatusSample) AfterStatusSample();
    return count;
}

static ULONG LiveCount, LiveCalls, LivePeriod, LiveEpoch = 1, LiveEpochAfter;
#ifdef TEST_MON_DISPATCH
#define LiveClock MonitorNow        /* the channel's part has the clock */
#else
static ULONG LiveClock = 5000;
ULONG OsTimeMs(void) { return LiveClock; }
#endif
ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    ULONG i;

    ++LiveCalls;
    LivePeriod = rdch_live.period;
    Check(!StatusSignaled, "Live rows are gathered under the Status gate");
    Check(rdch_live.on && rdch_live.asked == LiveClock, "a request is noted before its rows");
    for (i = 0; i < LiveCount && i < Max; i++) {
        rdch_live_row(&Rows[i], i + 1, 7, RDCH_LV_KIND_PAD, 1);
        Rows[i].hw_buttons = i + 1;
    }
    if (LiveEpochAfter) LiveEpoch = LiveEpochAfter;
    return i;
}

#ifndef TEST_MON_DISPATCH
void NtStatusStart(PDRIVER_OBJECT Driver) { (void)Driver; }
ULONG NtStatusConsoleEpoch(PULONG Session) { if (Session) *Session = 0; return LiveEpoch; }
BOOLEAN NtStatusCallerActive(PIRP Irp, ULONG Console)
{
    (void)Irp;
    (void)Console;
    return StatusActive;
}
#endif

static BOOLEAN CalLease, CalHeld;
#ifdef RDC_NT_CAL
/* The producer has its own suite; here only what the control device says. */
#include "calnt.h"
NTSTATUS NtCalIoctl(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    (void)Irp; (void)Stack;
    return STATUS_INVALID_DEVICE_REQUEST;
}
void NtCalCleanup(PFILE_OBJECT File) { (void)File; }
BOOLEAN NtCalReload(BOOLEAN Begins)
{
    if (Begins && CalLease) return FALSE;
    CalHeld = Begins;
    return TRUE;
}
#define EXPECT_STATUS_FLAGS 3 /* Status and the capture ABI */
#define EXPECT_CAL_CAP RDCHCAP_CALIB
#else
#define EXPECT_STATUS_FLAGS 1
#define EXPECT_CAL_CAP 0
#endif

#include "rdchctl.c"
#define HostAddDevice EntryHostAddDevice
#include "rdchentry.c"
#undef HostAddDevice

static NTSTATUS FakeAddAce(PACL Acl, ULONG Rev, ACCESS_MASK Mask, PSID Sid)
{
    const CTL_SID *id = Sid;
    const UCHAR prefix[] = { 0, 0, 0, 0, 0 };
    unsigned bytes = 16 + 4 * id->Count;

    (void)Acl;
    Check(Rev == ACL_REVISION && id->Revision == 1 &&
          memcmp(prefix, id->Authority, sizeof(prefix)) == 0 && AclBytes >= bytes,
          "valid fixed SID and room for ACE");
    if (id->Authority[5] == 1 && id->Count == 1 && id->SubAuthority[0] == 0)
        EveryoneMask = Mask;
    else if (id->Authority[5] == 5 && id->Count == 2 && id->SubAuthority[0] == 32 &&
             id->SubAuthority[1] == 544)
        AdminMask = Mask;
    else if (id->Authority[5] == 5 && id->Count == 1 && id->SubAuthority[0] == 18)
        SystemMask = Mask;
    else
        Check(0, "expected Everyone, Administrators or SYSTEM SID");
    AclBytes -= bytes;
    AceCount++;
    return STATUS_SUCCESS;
}

static NTSTATUS FakeSetOwner(PSECURITY_DESCRIPTOR Sd, PSID Sid, BOOLEAN Defaulted)
{ Check(Sd == Descriptor && Sid == &System && !Defaulted, "descriptor owner"); return STATUS_SUCCESS; }
static NTSTATUS FakeSetGroup(PSECURITY_DESCRIPTOR Sd, PSID Sid, BOOLEAN Defaulted)
{ Check(Sd == Descriptor && Sid == &Admins && !Defaulted, "descriptor group"); return STATUS_SUCCESS; }

static NTSTATUS NTAPI Shared(PDEVICE_OBJECT Dev, PIRP Irp)
{
    SharedCalls++;
    if (Dev == &Device || SharedMajor != IoGetCurrentIrpStackLocation(Irp)->MajorFunction)
        WrongShared++;
#ifdef USB_WDM
    if (SharedMajor == IRP_MJ_PNP &&
        IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE) {
        if (Dev == &Fdo) Pdo.AttachedDevice = NULL;
        if (Dev == &Fdo2) Pdo2.AttachedDevice = NULL;
        RemoveHandled = 1;
        return STATUS_UNSUCCESSFUL;
    }
#endif
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS NTAPI SharedLast(PDEVICE_OBJECT Dev, PIRP Irp)
{
    Shared(Dev, Irp);
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS NTAPI PlatDriverEntry(PDRIVER_OBJECT Object, PUNICODE_STRING Path)
{
    unsigned i;
    (void)Path;
    Check(KeyReads != 0, "settings were read before the shared entry");
    if (FailEntry) return STATUS_UNSUCCESSFUL;
    UsbDebugLevel = 1;
    for (i = 0; i < PlacedEntries; i++)
        Object->MajorFunction[i] = i == IRP_MJ_MAXIMUM_FUNCTION ? SharedLast : Shared;
#ifdef USB_WDM
    Object->DriverExtension = &DriverExtension;
    DriverExtension.AddDevice = SharedAdd;
    Object->DriverUnload = SharedUnload;
#endif
    return STATUS_SUCCESS;
}

static NTSTATUS SendWithFlags(PDEVICE_OBJECT Dev, UCHAR Major, UCHAR Minor, KPROCESSOR_MODE Mode,
                              ULONG Code, ULONG Length, NTSTATUS Initial, UCHAR Flags)
{
    IRP irp = { 0 };
    IO_STACK_LOCATION stack = { 0 };
    NTSTATUS status;
    unsigned before = Completions - UnlinkCompletions;

    SharedMajor = Major;
    irp.IoStatus.Status = Initial;
    irp.IoStatus.Information = 99;
    irp.Tail.Overlay.CurrentStackLocation = &stack;
    irp.RequestorMode = Mode;
    irp.AssociatedIrp.SystemBuffer = Result;
    stack.MajorFunction = Major;
    stack.MinorFunction = Minor;
    stack.Flags = Flags;
    stack.FileObject = &File;
    if (Major == IRP_MJ_CREATE)
        stack.Parameters.Create.SecurityContext = &Context;
    else if (Major == IRP_MJ_DEVICE_CONTROL) {
        stack.Parameters.DeviceIoControl.IoControlCode = Code;
        stack.Parameters.DeviceIoControl.InputBufferLength = Code == RDCHCTL_STATUS || Code == RDCHCTL_RELOAD ? ReloadInput : Length;
        stack.Parameters.DeviceIoControl.OutputBufferLength = Length;
    }
    status = Driver.MajorFunction[Major](Dev, &irp);
    Info = (ULONG)irp.IoStatus.Information;
    if (Dev == &Device) {
        if (status == STATUS_PENDING)
            Check(Completions - UnlinkCompletions == before, "pending control IRP stays pending");
        else
        {
            Check(Completions - UnlinkCompletions == before + 1 && irp.IoStatus.Status == status,
                  "complete control IRP exactly once");
            Check(Completed.Status == status, "control IRP has its status at the completion");
        }
    } else
        Check(Completions - UnlinkCompletions == before && irp.IoStatus.Status == Initial && Info == 99,
              "shared request passed unchanged");
    return status;
}

static NTSTATUS Send(PDEVICE_OBJECT Dev, UCHAR Major, UCHAR Minor, KPROCESSOR_MODE Mode,
                     ULONG Code, ULONG Length, NTSTATUS Initial)
{
    if (Major == IRP_MJ_CREATE)
        ModelOpen(FILE_READ_DATA, 0, OpenUnchecked);
    return SendWithFlags(Dev, Major, Minor, Mode, Code, Length, Initial, 0);
}

static NTSTATUS Open(ACCESS_MASK Requested, unsigned Token, OPEN_ACCESS DeviceAccess,
                     KPROCESSOR_MODE Mode, UCHAR Flags)
{
    ModelOpen(Requested, Token, DeviceAccess);
    return SendWithFlags(&Device, IRP_MJ_CREATE, 0, Mode, 0, 0, STATUS_SUCCESS, Flags);
}

static NTSTATUS Ioctl(ULONG Code, ULONG Length)
{ return Send(&Device, IRP_MJ_DEVICE_CONTROL, 0, UserMode, Code, Length, STATUS_SUCCESS); }

static void CheckOpen(ACCESS_MASK Requested, unsigned Token, OPEN_ACCESS DeviceAccess,
                      KPROCESSOR_MODE Mode, UCHAR Flags, NTSTATUS Expected, BOOLEAN Write)
{
    unsigned checks = AccessChecks, failures = Failures;
    NTSTATUS status = Open(Requested, Token, DeviceAccess, Mode, Flags);
    BOOLEAN checked = DeviceAccess != OpenNoState && (Mode == UserMode || (Flags & SL_FORCE_ACCESS_CHECK));

    Check(status == Expected, "create returns the expected status");
    Check((File.FsContext != NULL) == Write, "create sets the expected write mark");
    Check(AccessChecks == checks + checked, "create checks the opener when required");
    if (Expected == STATUS_SUCCESS) {
        NTSTATUS access = Write ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;

        /* Dispatch directly, as if both IOCTLs passed the handle's access gate. */
        Result[0] = 1;
        Check(Ioctl(RDCHCTL_SET_LEVEL, sizeof(ULONG)) == access && !Info,
              "Set level follows the write mark");
        Result[0] = RDCHMON_CAP_GRAB;
        Check(Ioctl(RDCHCTL_MOUSE_GRAB, sizeof(ULONG)) == access &&
              Info == (Write ? sizeof(ULONG) : 0) && Result[0] == RDCHMON_CAP_GRAB,
              "809h follows the write mark");
        Send(&Device, IRP_MJ_CLEANUP, 0, Mode, 0, 0, STATUS_SUCCESS);
    }
    if (Failures != failures)
        printf("  device access %u, token %u, requested %08lx, mode %u, flags %02x\n",
               (unsigned)DeviceAccess, Token, Requested, (unsigned)Mode, (unsigned)Flags);
}

static void TestOpenAccess(void)
{
    static const ACCESS_MASK writes[] = { GENERIC_WRITE, FILE_WRITE_DATA, MAXIMUM_ALLOWED };
    static const ACCESS_MASK reads[] = { FILE_READ_DATA, GENERIC_READ, MAXIMUM_ALLOWED };
    static const OPEN_ACCESS devices[] = { OpenLegacy, OpenWdm };
    unsigned i, j, token;

    for (i = 0; i < sizeof(devices) / sizeof(devices[0]); i++) {
        OPEN_ACCESS device = devices[i];

        for (token = 1; token <= 2; token++)
            for (j = 0; j < sizeof(writes) / sizeof(writes[0]); j++)
                CheckOpen(writes[j], token, device, UserMode, 0, STATUS_SUCCESS, TRUE);

        /* Exercise the create check even for a write the WDM DACL would reject first. */
        CheckOpen(GENERIC_WRITE, 0, device, UserMode, 0, STATUS_ACCESS_DENIED, FALSE);
        CheckOpen(GENERIC_READ | GENERIC_WRITE, 0, device, UserMode, 0, STATUS_ACCESS_DENIED, FALSE);
        CheckOpen(GENERIC_WRITE, 0, device, KernelMode, SL_FORCE_ACCESS_CHECK,
                  STATUS_ACCESS_DENIED, FALSE);
        for (j = 0; j < sizeof(reads) / sizeof(reads[0]); j++) {
            CheckOpen(reads[j], 0, device, UserMode, 0, STATUS_SUCCESS, FALSE);
            CheckOpen(reads[j], 0, device, KernelMode, SL_FORCE_ACCESS_CHECK, STATUS_SUCCESS, FALSE);
        }
        CheckOpen(GENERIC_WRITE, 1, device, KernelMode, SL_FORCE_ACCESS_CHECK, STATUS_SUCCESS, TRUE);

        /* A caller supplying an access state can already have a partial grant. */
        CheckOpen(GENERIC_WRITE, 0, device, KernelMode, 0, STATUS_SUCCESS, TRUE);
        CheckOpen(MAXIMUM_ALLOWED, 0, device, KernelMode, 0, STATUS_SUCCESS, TRUE);
    }
    CheckOpen(GENERIC_WRITE, 0, OpenNoState, KernelMode, 0, STATUS_SUCCESS, TRUE);
    CheckOpen(MAXIMUM_ALLOWED, 0, OpenNoState, KernelMode, 0, STATUS_SUCCESS, TRUE);
    CheckOpen(MAXIMUM_ALLOWED, 0, OpenNoState, KernelMode, SL_FORCE_ACCESS_CHECK,
              STATUS_ACCESS_DENIED, FALSE);
    CheckOpen(MAXIMUM_ALLOWED, 0, OpenNoState, UserMode, 0, STATUS_ACCESS_DENIED, FALSE);
}

#ifndef TEST_MON_DISPATCH
static void TestDispatch(void)
{
    UCHAR i;
    NTSTATUS expected;
    unsigned calls;

    Check(Linked && (Device.Flags & (DO_BUFFERED_IO | DO_DEVICE_INITIALIZING)) == DO_BUFFERED_IO,
          "published control device is initialized and buffered");
    Check(Ext[0] == 'RHCD' && Ext[1] == EXPECT_CODE, "tag and image identity in extension");
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        calls = SharedCalls;
        expected = i == IRP_MJ_MAXIMUM_FUNCTION ? STATUS_UNSUCCESSFUL : STATUS_NOT_SUPPORTED;
        Check(Send(&SharedDevice, i, 0, KernelMode, 0, 0, STATUS_NOT_IMPLEMENTED) == expected &&
              SharedCalls == calls + 1, "shared major reaches saved routine");
        expected = STATUS_INVALID_DEVICE_REQUEST;
        if (i == IRP_MJ_CREATE || i == IRP_MJ_CLOSE || i == IRP_MJ_CLEANUP)
            expected = STATUS_SUCCESS;
        if (i == IRP_MJ_PNP || i == IRP_MJ_POWER) expected = STATUS_NOT_IMPLEMENTED;
        if (i == IRP_MJ_SHUTDOWN) expected = STATUS_SUCCESS;
        Check(Send(&Device, i, 0, KernelMode, 0, 0, STATUS_NOT_IMPLEMENTED) == expected &&
              Info == 0 && SharedCalls == calls + 1, "control major is handled locally");
    }
    Check(!WrongShared, "shared host never receives control requests");
    Check(ChannelStarts && ChannelStops && ChannelCleanups, "control start, shutdown and cleanup reach channel");
#ifdef USB_WDM
    Check(PowerCalls == 1, "control power IRP advances before completion");
#ifdef PLAT_SMB_WDM
    Check(SmbCalls == 1, "shared PnP request reaches the SMBus image wrapper");
#endif
#else
    Check(PowerCalls == 0 && ShutdownRegistrations == 1, "legacy shutdown registration");
#endif
}


static void ExpectStatus(ULONG Capacity, NTSTATUS Expected, const UCHAR *Bytes, ULONG Size,
                         const char *What)
{
    UCHAR *data = (UCHAR *)Result;
    ULONG i;
    NTSTATUS status;

    memset(Result, 0xa5, sizeof(Result));
    status = Ioctl(RDCHCTL_STATUS, Capacity);
    Check(status == Expected && Info == Size &&
          (Size == 0 || memcmp(data, Bytes, Size) == 0), What);
    for (i = Size; i < sizeof(Result); ++i)
        if (data[i] != 0xa5) break;
    Check(i == sizeof(Result), "Status leaves bytes past Information untouched");
}

static void TestStatus(void)
{
    static const UCHAR empty[] = { 1,0, 16,0, 16,0, 24,0, EXPECT_STATUS_FLAGS,0, 0,0, 1,0,0,0 };
    UCHAR pad[] = {
        1,0, 16,0, 40,0, 24,0, EXPECT_STATUS_FLAGS,0, 1,0, 2,0,0,0,
        1,0,0,0, 7,0,0,0, 1,0, 0,0, 0x87,0,0,0, 0,0,0,0, 0,0, 0,0
    };

    Check(RDCHCTL_STATUS == 0x8d422050UL, "Status uses buffered any-access IOCTL");
    Check(Open(0, 0, OpenWdm, UserMode, 0) == STATUS_SUCCESS &&
          !File.FsContext, "Status handle opens with zero desired access");
    ExpectStatus(sizeof(Result), STATUS_SUCCESS, empty, sizeof(empty), "empty Status layout");
    StatusCount = 1;
    StatusCalls = 0;
    CurrentIrql = DISPATCH_LEVEL;
    ExpectStatus(40, STATUS_INVALID_DEVICE_STATE, NULL, 0, "raised IRQL rejects Status");
    CurrentIrql = PASSIVE_LEVEL;
    Check(StatusCalls == 0, "raised IRQL never calls the Status provider");
    ExpectStatus(0, STATUS_BUFFER_TOO_SMALL, NULL, 0, "zero capacity returns no header");
    ExpectStatus(15, STATUS_BUFFER_TOO_SMALL, NULL, 0, "Status requires a 16-byte header");
    ExpectStatus(16, STATUS_SUCCESS, pad, 16, "Status short answer is header only");
    ExpectStatus(39, STATUS_SUCCESS, pad, 16, "one byte short returns header only");
    ExpectStatus(40, STATUS_SUCCESS, pad, sizeof(pad), "exact capacity returns complete pad row");
    ExpectStatus(sizeof(Result), STATUS_SUCCESS, pad, sizeof(pad), "Status stable revision");

    StatusRow.state &= ~RDCH_ST_S_TOUCHING;
    pad[12] = 3;
    pad[28] = 0x83;
    ExpectStatus(sizeof(Result), STATUS_SUCCESS, pad, sizeof(pad), "Status activity changes active revision");
    StatusActive = FALSE;
    pad[8] = EXPECT_STATUS_FLAGS | 4; /* withheld */
    pad[12] = 2;
    pad[15] = 0x80;
    ExpectStatus(sizeof(Result), STATUS_SUCCESS, pad, sizeof(pad), "withheld Status has separate revision");
    StatusRow.state |= RDCH_ST_S_TOUCHING;
    ExpectStatus(sizeof(Result), STATUS_SUCCESS, pad, sizeof(pad), "withheld Status hides activity");
    StatusActive = TRUE;
    pad[8] = EXPECT_STATUS_FLAGS;
    pad[15] = 0;
    pad[12] = 4;
    pad[28] = 0x87;
    StatusRow.generation = 0;
    ExpectStatus(sizeof(Result), STATUS_DEVICE_DATA_ERROR, NULL, 0, "Status rejects invalid provider rows");
    StatusRow.generation = 7;
    ExpectStatus(sizeof(Result), STATUS_SUCCESS, pad, sizeof(pad), "invalid provider rows preserve Status state");
    StatusRow.generation = 8;
    pad[12] = 5;
    pad[20] = 8;
    ExpectStatus(sizeof(Result), STATUS_SUCCESS, pad, sizeof(pad), "Status changes revision on a new generation");
}

/* Record 0047, sections 1, 3 and 4. */
static void TestLive(void)
{
#ifndef TEST_MON_DISPATCH
    struct rdch_live_head head;
    struct rdch_live_row row;
    UCHAR *data = (UCHAR *)Result;
    ULONG period, calls;

    Check(RDCHCTL_LIVE == 0x8d422078UL, "Live uses a buffered any-access IOCTL");
    Check(Ioctl(RDCHCTL_GET_VERSION, 12) == STATUS_SUCCESS && (Result[1] & RDCHCAP_LIVE), "Live capability");
    Check(!rdch_live.on, "nothing is collected before a request");
    CurrentIrql = DISPATCH_LEVEL;
    Check(Ioctl(RDCHCTL_LIVE, sizeof(Result)) == STATUS_INVALID_DEVICE_STATE && !Info, "raised IRQL rejects Live");
    CurrentIrql = PASSIVE_LEVEL;
    Check(Ioctl(RDCHCTL_LIVE, RDCH_LV_HEADER_SIZE - 1) == STATUS_BUFFER_TOO_SMALL && !Info, "Live requires its header");
    StatusActive = FALSE;
    memset(Result, 0xa5, sizeof(Result));
    Check(Ioctl(RDCHCTL_LIVE, sizeof(Result)) == STATUS_SUCCESS && Info == RDCH_LV_HEADER_SIZE &&
          rdch_live_head(&head, data, Info) && (head.flags & RDCH_LV_F_WITHHELD) && !head.count && !head.period &&
          data[Info] == 0xa5, "withheld Live is a header alone");
    Check(!rdch_live.on && !LiveCalls, "a withheld Live starts no collection");
    StatusActive = TRUE;
    LiveCount = 2;
    Check(Ioctl(RDCHCTL_LIVE, sizeof(Result)) == STATUS_SUCCESS && Info == RDCH_LV_HEADER_SIZE + 2 * RDCH_LV_ENTRY_SIZE &&
          rdch_live_head(&head, data, Info) && head.count == 2 && head.period && head.now_ms == LiveClock &&
          rdch_live_read(&row, data, Info, 1) && row.id == 2 && row.generation == 7 && row.hw_buttons == 2,
          "Live gives the provider's rows");
    period = head.period;
    Check(Ioctl(RDCHCTL_LIVE, RDCH_LV_HEADER_SIZE + RDCH_LV_ENTRY_SIZE) == STATUS_SUCCESS && Info == RDCH_LV_HEADER_SIZE,
          "Live without room for all rows is its header");
    LiveClock += 999;
    Check(Ioctl(RDCHCTL_LIVE, sizeof(Result)) == STATUS_SUCCESS && LivePeriod == period, "a program that keeps asking keeps the period");
    LiveClock += 1000;
    Check(Ioctl(RDCHCTL_LIVE, sizeof(Result)) == STATUS_SUCCESS && LivePeriod != period, "one that paused starts another");
    period = LivePeriod;
    LiveEpochAfter = 2;
    Check(Ioctl(RDCHCTL_LIVE, sizeof(Result)) == STATUS_SUCCESS && rdch_live_head(&head, data, Info) &&
          (head.flags & RDCH_LV_F_WITHHELD) && Info == RDCH_LV_HEADER_SIZE, "a console that changed meanwhile gets nothing");
    LiveEpochAfter = 0;
    calls = LiveCalls;
    Check(Ioctl(RDCHCTL_LIVE, sizeof(Result)) == STATUS_SUCCESS && LiveCalls == calls + 1 && LivePeriod != period,
          "the new console starts its own period");
    LiveEpoch = 1;
    LiveCount = 0;
    LiveCalls = 0;
    rdch_live.on = 0;
#endif
}

/* Record 0048: the request, its rule and its answer; the settings are trdcset.c's. */
static void TestReload(void)
{
#ifndef TEST_MON_DISPATCH
    static const WCHAR text[] = L"\\Registry\\Machine\\Test";
    struct rdch_reload_head head;
    UNICODE_STRING path;
    char name[RDCH_RL_NAME_SIZE];
    UCHAR *data = (UCHAR *)Result;
    unsigned reads;
    ULONG state = StatusRow.state, count = StatusCount;

    FakeInitString(&path, text);
    RdcSetLoad(&path, L"TEST");
    Check(RDCHCTL_RELOAD == 0x8d42a07cUL, "Reload uses a buffered write-access IOCTL");
    Check(Open(GENERIC_READ, 1, OpenWdm, UserMode, 0) == STATUS_SUCCESS && !File.FsContext, "a read open");
    reads = KeyReads;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_ACCESS_DENIED && !Info && KeyReads == reads && !Reloads,
          "Reload follows the write mark");
    Check(Open(GENERIC_WRITE, 1, OpenWdm, UserMode, 0) == STATUS_SUCCESS && File.FsContext, "a write open");
    CurrentIrql = DISPATCH_LEVEL;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_INVALID_DEVICE_STATE && !Info, "raised IRQL rejects Reload");
    CurrentIrql = PASSIVE_LEVEL;
    ReloadInput = 4;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_INVALID_PARAMETER && !Info, "Reload takes no input");
    ReloadInput = 0;
    Check(Ioctl(RDCHCTL_RELOAD, RDCH_RL_HEADER_SIZE - 1) == STATUS_BUFFER_TOO_SMALL && !Info && !Reloads, "Reload requires its header");
    StatusCount = 1;
    StatusRow.state = RDCH_ST_S_PRESENT | RDCH_ST_S_CALIBRATING;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_DEVICE_BUSY && !Info && !Reloads, "a calibration keeps its lease");
    StatusRow.state = RDCH_ST_S_PRESENT;
    if (EXPECT_CAL_CAP) {
        CalLease = TRUE;
        Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_DEVICE_BUSY && !Info && !Reloads && !CalHeld, "one that begins just now, too");
        CalLease = FALSE;
    }
    ReloadFails = TRUE;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_UNSUCCESSFUL && !Info && !Reloads, "a failed read reaches no device");
    ReloadFails = FALSE;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_SUCCESS && rdch_reload_head(&head, data, Info) && !head.changed &&
          head.waiting == 1 && rdch_reload_read(name, data, Info, 0) == RDCH_RL_WAIT_RESTART && !strcmp(name, "StickImage") &&
          !(head.flags & RDCH_RL_F_LATER) && Reloads == 1, "the image's own names are in the answer");
    InvertStored = TRUE;
    StatusRow.state |= RDCH_ST_S_TOUCHING;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_SUCCESS && rdch_reload_head(&head, data, Info) && head.changed == 1 &&
          !(head.flags & RDCH_RL_F_LATER) && (head.groups & RDCH_RL_G_MOUSE) && RdcGetConfig("MouseSwapButtons", 0) == 1,
          "a mouse's change does not wait for a touch");
    InvertStored = FALSE;
    PadStored = TRUE;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_SUCCESS && rdch_reload_head(&head, data, Info) && head.changed == 2 &&
          (head.flags & RDCH_RL_F_LATER) && !RdcGetConfig("TouchpadAccel", 1), "a pad's change in a touch takes effect behind it");
    PadStored = FALSE;
    InvertStored = TRUE;
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_SUCCESS && rdch_reload_head(&head, data, Info) && head.changed == 2,
          "both back");
    Check(Ioctl(RDCHCTL_RELOAD, sizeof(Result)) == STATUS_SUCCESS && rdch_reload_head(&head, data, Info) && !head.changed &&
          !(head.flags & RDCH_RL_F_LATER), "nothing changed, nothing waits for the touch");
    StatusRow.state &= ~RDCH_ST_S_TOUCHING;
    InvertStored = FALSE;
    MouseHeldNow = TRUE;
    Check(Ioctl(RDCHCTL_RELOAD, RDCH_RL_HEADER_SIZE) == STATUS_SUCCESS && Info == RDCH_RL_HEADER_SIZE &&
          !rdch_reload_head(&head, data, Info) && head.total == RDCH_RL_HEADER_SIZE + RDCH_RL_ENTRY_SIZE &&
          (head.flags & RDCH_RL_F_LATER), "a held mouse button, and an answer without room");
    MouseHeldNow = FALSE;
    Check(!CalHeld, "calibration is free again");
    StatusRow.state = state;
    StatusCount = count;
#endif
}

#ifdef RDC_NT_CAL
static void TestAccessAndIoctls(void);
/* The control device's own answers for a screen, for tcaloffer.c to give to
 * the calibration client's offer. */
static void WriteOffer(void)
{
    struct rdch_st_row saved = StatusRow;
    FILE *out = fopen("offer.bin", "wb");
    ULONG length;

    StatusRow.kind = RDCH_ST_KIND_SCREEN;
    StatusRow.state = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED;
    StatusRow.caps = RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET;
    Check(out != NULL, "offer answers can be written");
    if (out != NULL) {
        Check(Ioctl(RDCHCTL_GET_VERSION, 12) == STATUS_SUCCESS && Info == 12, "offer version");
        length = (ULONG)Info;
        fwrite(&length, sizeof(length), 1, out);
        fwrite(Result, 1, length, out);
        Check(Ioctl(RDCHCTL_STATUS, sizeof(Result)) == STATUS_SUCCESS && Info > 16, "offer Status");
        length = (ULONG)Info;
        fwrite(&length, sizeof(length), 1, out);
        fwrite(Result, 1, length, out);
        fclose(out);
    }
    StatusRow = saved;
}
#endif

static void TestAccessAndIoctls(void)
{
    unsigned level;
    unsigned reads = KeyReads;
    unsigned checks = AccessChecks;
    const ULONG version[] = { PLAT_FILE_VERSION };
    const ULONG later[] = { RDCHCTL_GET_DIAGNOSTICS, RDCHCTL_GET_LOG, RDCHCTL_LIST_DEVICES, RDCHCTL_GET_SNAPSHOT };

    File.FileName.Length = sizeof(WCHAR);
    Check(Open(FILE_READ_DATA, 0, OpenUnchecked, UserMode, 0) ==
          STATUS_OBJECT_NAME_NOT_FOUND && AccessChecks == checks, "relative name refused before access check");
    File.FileName.Length = 0;

    Check(Open(MAXIMUM_ALLOWED, 0, OpenLegacy, UserMode, 0) == STATUS_SUCCESS &&
          !File.FsContext, "standard user can open for reading");
    Check(Ioctl(RDCHCTL_MOUSE_CAPTURE, 4) == STATUS_BUFFER_TOO_SMALL,
          "808h reaches the channel on the unmarked maximum-allowed file object");

    Check(Open(GENERIC_WRITE, 1, OpenWdm, UserMode, 0) == STATUS_SUCCESS &&
          File.FsContext, "administrator write open is marked");
    Result[0] = 3;
    Check(Ioctl(RDCHCTL_SET_LEVEL, 4) == STATUS_INVALID_PARAMETER && UsbDebugLevel == 2,
          "level 3 refused without changing level");
    Check(Ioctl(RDCHCTL_SET_LEVEL, 3) == STATUS_BUFFER_TOO_SMALL, "short level buffer refused");
    for (level = 0; level <= 2; level++) {
        Result[0] = level;
        Check(Ioctl(RDCHCTL_SET_LEVEL, 4) == STATUS_SUCCESS && !Info &&
              UsbDebugLevel == 2 * level && RdcLogLevel() == level, "set level uses shared mapping");
    }
    TestOpenAccess();
    Check(KeyReads == reads && Frees == AccessChecks, "runtime setting uses memory and frees privileges");

    Result[2] = 0xffffffffUL;
    Check(Ioctl(RDCHCTL_GET_VERSION, 7) == STATUS_BUFFER_TOO_SMALL && !Info, "short version buffer refused");
    Check(Ioctl(RDCHCTL_GET_VERSION, 8) == STATUS_SUCCESS && Info == 8 &&
          Result[0] == ((version[0] << 8) | version[1]) &&
          Result[1] == (RDCHCAP_VALID | EXPECT_CAP | EXPECT_CAL_CAP | RDCHCAP_SET_LEVEL | RDCHCAP_LIVE | RDCHCAP_RELOAD | 0x00370000UL) && Result[2] == 0xffffffffUL,
          "8-byte version and capability answer");
    Check((Result[1] & 0x00170000UL) == 0x00170000UL, "channel capability bits");
    Check(Ioctl(RDCHCTL_WHEEL_WAIT, 3) == STATUS_BUFFER_TOO_SMALL, "short wheel wait");
    Check(Ioctl(RDCHCTL_MOUSE_WAIT, 8) == STATUS_BUFFER_TOO_SMALL, "short mouse wait");
    Check(Ioctl(RDCHCTL_MOUSE_CAPTURE, 0) == STATUS_BUFFER_TOO_SMALL, "short mouse capture");
    checks = Completions;
    Check(Ioctl(RDCHCTL_MOUSE_WAIT, 136) == STATUS_PENDING && Completions == checks,
          "control leaves channel pending IRP to its owner");
    Check(Ioctl(RDCHCTL_GET_VERSION, 12) == STATUS_SUCCESS && Info == 12 &&
          Result[2] == EXPECT_CODE, "12-byte version includes driver code");

#if RDC_SET_IMAGE == RDC_SET_IMAGE_PS2 && !defined(USB_WDM)
    PortState = 2;
    Check(Ioctl(RDCHCTL_GET_VERSION, 16) == STATUS_SUCCESS && Info == 16 &&
          Result[2] == EXPECT_CODE && Result[3] == 2, "16-byte version carries the served ports");
    PortState = 3;
    Check(Ioctl(RDCHCTL_GET_VERSION, 15) == STATUS_SUCCESS && Info == 12 && Result[3] == 2,
          "15-byte version leaves the ports out");
#endif
    for (level = 0; level < sizeof(later) / sizeof(later[0]); level++)
        Check(Ioctl(later[level], 12) == STATUS_NOT_IMPLEMENTED && !Info, "diagnostic slice IOCTL reserved");

}

#ifdef USB_WDM
static NTSTATUS Add(PDEVICE_OBJECT Physical) { return DriverExtension.AddDevice(&Driver, Physical); }

static void Remove(PDEVICE_OBJECT Dev)
{
    RemoveHandled = 0;
    Check(Send(Dev, IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE, KernelMode, 0, 0, STATUS_SUCCESS)
          == STATUS_UNSUCCESSFUL, "shared PnP remove status preserved");
}

static void TestTrackingFailure(void);

static void RemoveSampledInstance(void)
{
    AfterStatusSample = NULL;
    Remove(&Fdo);
    StatusCount = 0;
}

static void TestLifetime(void)
{
    unsigned stops;
    UCHAR i;
    unsigned attempts;

    NoAttach = 1;
    Check(Add(&Pdo) == STATUS_SUCCESS && !Linked && !Creates && !ThreadAttempts,
          "retry thread is lazy even across a no-op add");
    NoAttach = 0;
    HoldName = 1;
    Check(Add(&Pdo) == STATUS_SUCCESS && !Linked && ThreadAttempts == 1 && !ThreadEntry,
          "retry thread creation failure leaves the first instance running");
    Check(ThreadFailureReports == 1 && Logs == 2 && Refusals == 2 &&
          RefusalStatus == STATUS_OBJECT_NAME_COLLISION, "retry thread creation failure is reported");
    HoldName = 0;
    NoAttach = 1;
    Check(Add(&Pdo) == STATUS_SUCCESS && Linked && Creates == 1 && ThreadAttempts == 2 && ThreadEntry,
          "retry thread is created at the next publication attempt");
    if (ThreadEntry == NULL) return;
    NoAttach = 0;
    Refusals = 0;
    TestDispatch();
    TestAccessAndIoctls();
    TestStatus();
    TestLive();
    TestReload();
#ifdef RDC_NT_CAL
    WriteOffer();
#endif
    Check(Add(&Pdo2) == STATUS_SUCCESS && Creates == 1, "second instance reuses control");
    Remove(&SharedDevice);
    AfterStatusSample = RemoveSampledInstance;
    Check(Ioctl(RDCHCTL_STATUS, 40) == STATUS_SUCCESS && Info == 40,
          "in-flight Status publishes its sample before the next reader");
    Check(Linked && !Deletes && Ioctl(RDCHCTL_STATUS, 40) == STATUS_SUCCESS &&
          Info == RDCH_ST_HEADER_SIZE, "same open control reads the remaining census after removal");
    HoldName = 1;
    stops = ChannelStops;
    Remove(&Fdo2);
    Check(!Linked && Deletes == 1, "last remove deletes control after shared handling");
    Check(ChannelStops == stops + 1 && !ShutdownRegistrations, "delete stops channel and unregisters shutdown");

    ExpectStatus(sizeof(Result), STATUS_DELETE_PENDING, NULL, 0, "stale handle returns no Status");
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        Check(Send(&Device, i, 0, KernelMode, RDCHCTL_GET_VERSION, 8, STATUS_SUCCESS) ==
              ((i == IRP_MJ_CLOSE || i == IRP_MJ_CLEANUP) ? STATUS_SUCCESS : STATUS_DELETE_PENDING),
              "still-open deleted device rejects everything except close and cleanup");
    Check(Add(&Pdo) == STATUS_SUCCESS && !Linked && Refusals == 1 &&
          RefusalStatus == STATUS_OBJECT_NAME_COLLISION, "name collision leaves instance running");
    RunRetry(1);
    Check(!Linked && Refusals == 1 && TimedWaits == 2, "retry while open leaves control absent without repeating the record");
    HoldName = 0;
    RunRetry(1);
    Check(Linked && Creates == 2, "control retry recreates device with host service suppressed");
    HoldName = 1;
    Remove(&Fdo);
    Check(Add(&Pdo2) == STATUS_SUCCESS && !Linked, "second collision also leaves instance running");
    HoldName = 0;
    NoAttach = 1;
    Check(Add(&Pdo) == STATUS_SUCCESS && Linked && Creates == 3, "later add retries even without another attachment");
    NoAttach = 0;
    HoldName = 1;
    Remove(&Fdo2);
    Check(!Linked, "no-op add was not counted");
    Check(Add(&Pdo) == STATUS_SUCCESS && !Linked, "collision before unload");
    attempts = Creates;
    Remove(&Fdo);
    i = TimedWaits;
    RunRetry(1);
    Check(TimedWaits == i, "last remove disarms the control retry");
    TestTrackingFailure();
    Driver.DriverUnload(&Driver);
    Check(Joined == 1 && Terminated == 1 && Creates == attempts && Unloads == 1 &&
          TopReferences == 0, "unload joins retry after last remove without recreating control");
}

static void TestTrackingFailure(void)
{
    HoldName = 0;
    FailTracking = 1;
    Check(Add(&Pdo) == STATUS_SUCCESS && !Linked && RefusalStatus == STATUS_INSUFFICIENT_RESOURCES,
          "instance tracking allocation failure leaves input running");
    Remove(&Fdo);
}
#endif

#endif

#if !defined(USB_WDM) && !defined(TEST_MON_DISPATCH)
/* The driver objects of NT 3.1 and 3.5 and of 3.51 end before this kit's last
   entry. The shared entry has put its routine in every place, so one that the
   wrapper changed past the end is a write to the next pool block. */
static void TestShortObject(PUNICODE_STRING Path, USHORT Size, unsigned Entries)
{
    static DRIVER_OBJECT object;
    IRP irp = { 0 };
    IO_STACK_LOCATION stack = { 0 };
    unsigned i, before, calls, kept = 0, wrapped = 0;

    object.Size = Size;
    EntryObject = &object;
    FailLink = 1;
    Check(DriverEntry(&object, Path) == STATUS_SUCCESS, "entry accepts an older driver object");
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        BOOLEAN own = (BOOLEAN)(object.MajorFunction[i] != Shared && object.MajorFunction[i] != SharedLast);

        if (i < Entries) wrapped += own;
        else kept += !own;
    }
    Check(wrapped == Entries, "every entry of an older driver object is wrapped");
    Check(kept == IRP_MJ_MAXIMUM_FUNCTION + 1 - Entries, "nothing is written past an older driver object");
    irp.Tail.Overlay.CurrentStackLocation = &stack;
    /* The places past the end hold the shared routine: had the wrapper read
       one, the request would reach it. */
    for (i = Entries; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        stack.MajorFunction = (UCHAR)i;
        irp.IoStatus.Status = STATUS_SUCCESS;
        irp.IoStatus.Information = 99;
        before = Completions;
        calls = SharedCalls;
        Check(object.MajorFunction[0](&SharedDevice, &irp) == STATUS_INVALID_DEVICE_REQUEST &&
              Completed.Status == STATUS_INVALID_DEVICE_REQUEST && Completed.Information == 0 &&
              Completions == before + 1 && SharedCalls == calls,
              "a request without an entry is refused");
    }
    EntryObject = &Driver;
    FailLink = 0;
    Creates = Deletes = Refusals = Logs = 0;
}

/* The same object at the end of a page: any access past it ends in a fault,
   also a read whose value is thrown away. */
static void TestObjectAtPageEnd(PUNICODE_STRING Path, USHORT Size, unsigned Entries)
{
    static UCHAR *page;
    PDRIVER_OBJECT object;
    int kept = 0;

    /* Two pages reserved, the first one committed for reading and writing. */
    if (page == NULL) page = VirtualAlloc(NULL, 0x2000, 0x2000, 1);
    if (page == NULL || VirtualAlloc(page, 0x1000, 0x1000, 4) == NULL) {
        Check(0, "a page with nothing behind it");
        return;
    }
    object = (PDRIVER_OBJECT)(page + 0x1000 - Size);
    memset(object, 0, Size);
    object->Size = Size;
    EntryObject = object;
    FailLink = 1;
    PlacedEntries = Entries;
    __try {
        kept = DriverEntry(object, Path) == STATUS_SUCCESS;
    } __except (1) {
        kept = 0;
    }
    Check(kept, "nothing is read or written past an older driver object");
    PlacedEntries = IRP_MJ_MAXIMUM_FUNCTION + 1;
    EntryObject = &Driver;
    FailLink = 0;
    Creates = Deletes = Refusals = Logs = 0;
}
#endif

int __cdecl main(void)
{
    UNICODE_STRING path;
    FakeInitString(&path, L"Service");
    Driver.Size = sizeof(Driver);
    /* The shared PnP probe is not a pinch keyboard port. */
    SharedExtension.Kind = EXT_MOUSE;
    SharedDevice.DeviceExtension = &SharedExtension;

#ifdef TEST_MON_DISPATCH
    Check(DriverEntry(&Driver, &path) == STATUS_SUCCESS &&
          DriverExtension.AddDevice(&Driver, &Pdo) == STATUS_SUCCESS && Linked,
          "PS/2 image publishes the control device");
    TestOpenAccess();
    MonTestUnmarkedGrab();
    MonTestRun();
    printf("RESULT tmondispatch %s (%u checks)\n", Failures ? "FAIL" : "PASS", Checks);
#else
#ifndef USB_WDM
    TestShortObject(&path, 0x90, 22);
    TestShortObject(&path, 0x98, 24);
    TestObjectAtPageEnd(&path, 0x90, 22);
    TestObjectAtPageEnd(&path, 0x98, 24);
#endif
    FailEntry = 1;
    Check(DriverEntry(&Driver, &path) == STATUS_UNSUCCESSFUL && Refusals == 0 && !Creates,
          "shared entry failure is propagated");
    FailEntry = 0;
#ifdef USB_WDM
    FailSecurity = 1;
#else
    FailLink = 1;
#endif
    Check(DriverEntry(&Driver, &path) == STATUS_SUCCESS && !Linked &&
          Refusals == 1 && Logs == 1 && RefusalStatus == STATUS_UNSUCCESSFUL,
          "post-shared-entry failure logs and calls refusal hook without failing entry");
#ifndef USB_WDM
    Check(Creates == 1 && Deletes == 1 && !ShutdownRegistrations, "rollback unpublished legacy device");
    Creates = Deletes = 0;
#endif
    FailSecurity = FailLink = 0;
    Refusals = Logs = 0;
#ifdef USB_WDM
    FailThread = 1;
#endif
    Check(DriverEntry(&Driver, &path) == STATUS_SUCCESS && UsbDebugLevel == 2, "entry applies configured level");
    Check(Driver.MajorFunction[IRP_MJ_MAXIMUM_FUNCTION] != SharedLast, "last major is wrapped");
#ifdef USB_WDM
    Check(!Linked && !Creates, "WDM entry leaves control device uncreated");
    TestLifetime();
#else
    Check(Linked, "entry creates the legacy control device");
    TestDispatch();
    TestAccessAndIoctls();
    TestStatus();
    TestLive();
    TestReload();
    ((CTL_EXTENSION *)Device.DeviceExtension)->Deleted = TRUE;
    ExpectStatus(sizeof(Result), STATUS_DELETE_PENDING, NULL, 0, "stale legacy handle returns no Status");
#endif
    printf("RESULT tcontrol %s (%u checks)\n", Failures ? "FAIL" : "PASS", Checks);
#endif
    return Failures != 0;
}
