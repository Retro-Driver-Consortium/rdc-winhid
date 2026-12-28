/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Deterministic I/O manager for SMBus mouse interface discovery. */
#include "../smbtp.h"

typedef struct _TEST_MOUSE_JOB {
    PIO_WORKITEM_ROUTINE Run;
    PDEVICE_OBJECT Device;
    PVOID Context;
} TEST_MOUSE_JOB;

static const WCHAR Ps2MouseLink[] = L"\\??\\ps2 mouse";
static const WCHAR OtherMouseLink[] = L"\\??\\other mouse";
static TEST_MOUSE_JOB MouseJob;
static BOOLEAN MouseRunning, HavePs2Mouse, OtherMouse, MouseOpenFails, MouseRelationFails;
static unsigned MouseScans, MouseOpens, MouseRelations, MousePropertyReads, RelationWaits;
static unsigned MousePool, MouseWorkItems;
static const WCHAR *MouseHardware;
static ULONG MouseHardwareBytes;
static DEVICE_OBJECT MouseTop, MousePdo;
static FILE_OBJECT MouseFile;
static IO_STACK_LOCATION MouseFrames[2];
static IRP MouseIrp;
static PIO_STATUS_BLOCK MouseIrpStatus;
static PKEVENT MouseIrpDone;

/* Decode the registry spelling independently of the driver's initializer. */
static GUID ExpectedMouseInterface(void)
{
    GUID guid;
    unsigned long data1;
    unsigned int data2, data3, bytes[8];
    unsigned i;

    if (sscanf("{378DE44C-56EF-11D1-BC8C-00A0C91405DD}",
               "{%8lx-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}",
               &data1, &data2, &data3, &bytes[0], &bytes[1], &bytes[2], &bytes[3],
               &bytes[4], &bytes[5], &bytes[6], &bytes[7]) != 11)
        abort();
    guid.Data1 = data1;
    guid.Data2 = (USHORT)data2;
    guid.Data3 = (USHORT)data3;
    for (i = 0; i < RTL_NUMBER_OF(bytes); i++) guid.Data4[i] = (UCHAR)bytes[i];
    return guid;
}

static PVOID FakeMousePool(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag)
{
    PVOID object = FakePool(Type, Bytes, Tag);

    if (object != NULL) MousePool++;
    return object;
}

static VOID FakeMouseFree(PVOID Object)
{
    MousePool--;
    FakeFree(Object);
}

static NTSTATUS FakeMouseInterfaces(const GUID *Class, PDEVICE_OBJECT Pdo, ULONG Flags, PWSTR *List)
{
    GUID expected = ExpectedMouseInterface();
    SIZE_T bytes = (HavePs2Mouse ? sizeof(Ps2MouseLink) : 0) +
                   (OtherMouse ? sizeof(OtherMouseLink) : 0);
    PWSTR link;

    Check(!memcmp(Class, &expected, sizeof(expected)), "SMBus uses GUID_DEVINTERFACE_MOUSE");
    Check(MouseRunning && !WdmMutexDepth && Irql == PASSIVE_LEVEL && !Pdo && !Flags,
          "mouse work enumerates active interfaces at PASSIVE_LEVEL outside WdmLock");
    MouseScans++;
    *List = FakeMousePool(PagedPool, bytes + sizeof(WCHAR), 0);
    if (*List == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    link = *List;
    if (OtherMouse) {
        memcpy(link, OtherMouseLink, sizeof(OtherMouseLink));
        link += RTL_NUMBER_OF(OtherMouseLink);
    }
    if (HavePs2Mouse) {
        memcpy(link, Ps2MouseLink, sizeof(Ps2MouseLink));
        link += RTL_NUMBER_OF(Ps2MouseLink);
    }
    *link = 0;
    return STATUS_SUCCESS;
}

static PIO_WORKITEM FakeMouseAllocWork(PDEVICE_OBJECT Device)
{
    Check(Irql <= DISPATCH_LEVEL, "work allocation is dispatch safe");
    return (PIO_WORKITEM)Device;
}

static VOID FakeMouseFreeWork(PIO_WORKITEM Work)
{
    if (Work != (PIO_WORKITEM)HeldMouseWorkDevice) return;
    Check(MouseRunning,
          "worker frees its work item before I/O manager drops the queued reference");
    MouseWorkItems--;
}

static VOID FakeMouseQueue(PIO_WORKITEM Work, PIO_WORKITEM_ROUTINE Run, WORK_QUEUE_TYPE Queue, PVOID Ctx)
{
    if (Ctx == NULL) {
        FakeQueueClaim(Work, Run, Queue, Ctx);
        return;
    }
    Check(!HeldMouseWorkDevice && !MouseJob.Run && !MouseRunning &&
          Queue == DelayedWorkQueue && Irql <= DISPATCH_LEVEL,
          "discovery queues at most one delayed work item");
    if (HeldMouseWorkDevice) return;
    MouseWorkItems++;
    MouseJob.Device = HeldMouseWorkDevice = (PDEVICE_OBJECT)Work;
    MouseJob.Run = Run;
    MouseJob.Context = Ctx;
    FakeRef(MouseJob.Device);
}

static void RunMouseJob(void)
{
    TEST_MOUSE_JOB job = MouseJob;

    if (!job.Run) return;
    MouseJob.Run = NULL;
    MouseRunning = TRUE;
    job.Run(job.Device, job.Context);
    MouseRunning = FALSE;
    FakeDeref(job.Device);
    if (job.Device->DeviceExtension == (PVOID)1)
        free(job.Device);
    HeldMouseWorkDevice = NULL;
}

static void RequestMouseRefresh(void)
{
    WdmLock();
    Irql = DISPATCH_LEVEL;
    WdmSmbRefreshIds();
    Check(Irql == DISPATCH_LEVEL, "refresh preserves caller IRQL");
    Irql = PASSIVE_LEVEL;
    WdmUnlock();
}

static NTSTATUS FakeMouseOpen(PUNICODE_STRING Link, ACCESS_MASK Access,
                              PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    ULONG now = Now;
    BOOLEAN ps2 = Link->Length == sizeof(Ps2MouseLink) - sizeof(WCHAR) &&
                  !memcmp(Link->Buffer, Ps2MouseLink, Link->Length);

    Check(MouseRunning && !WdmMutexDepth && Irql == PASSIVE_LEVEL,
          "mouse open runs only from passive work outside WdmLock");
    Check(Access == FILE_READ_ATTRIBUTES &&
          (ps2 || (Link->Length == sizeof(OtherMouseLink) - sizeof(WCHAR) &&
                   !memcmp(Link->Buffer, OtherMouseLink, Link->Length))),
          "mouse work opens each enumerated interface with read attributes");
    MouseOpens++;
    Now += 1000;
    RequestMouseRefresh();
    Now = now;
    Check(!MouseJob.Run && MouseWorkItems == 1, "refresh cannot queue while discovery is running");
    if (MouseOpenFails) return STATUS_OBJECT_NAME_NOT_FOUND;
    *File = &MouseFile;
    *Device = &MouseTop;
    MousePdo.DeviceType = ps2 ? FILE_DEVICE_MOUSE : FILE_DEVICE_UNKNOWN;
    FakeRef(*File);
    return STATUS_SUCCESS;
}

static PIRP FakeMouseBuild(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer,
                            ULONG Bytes, PLARGE_INTEGER Offset, PKEVENT Done, PIO_STATUS_BLOCK Result)
{
    Check(MouseRunning && !WdmMutexDepth && Irql == PASSIVE_LEVEL &&
          Major == IRP_MJ_PNP && Device == &MouseTop && !Buffer && !Bytes && !Offset,
          "mouse work builds a synchronous PnP IRP for the top of the stack");
    memset(&MouseIrp, 0, sizeof(MouseIrp));
    memset(MouseFrames, 0, sizeof(MouseFrames));
    MouseIrp.Tail.Overlay.CurrentStackLocation = &MouseFrames[1];
    MouseFrames[0].MajorFunction = (UCHAR)Major;
    MouseIrpStatus = Result;
    MouseIrpDone = Done;
    return &MouseIrp;
}

static NTSTATUS FakeMouseCall(PDEVICE_OBJECT Top, PIRP Irp)
{
    PIO_STACK_LOCATION next = IoGetNextIrpStackLocation(Irp);
    PDEVICE_RELATIONS relations;

    Check(MouseRunning && !WdmMutexDepth && Top == &MouseTop &&
          next->MajorFunction == IRP_MJ_PNP &&
          next->MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS &&
          next->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation &&
          Irp->IoStatus.Status == STATUS_NOT_SUPPORTED, "mouse work sends a TargetDeviceRelation IRP");
    MouseRelations++;
    if (MouseRelationFails) {
        MouseIrpStatus->Status = STATUS_NOT_SUPPORTED;
        /* Failed requests have no usable Information value. */
        MouseIrpStatus->Information = 1;
        return STATUS_PENDING;
    }
    relations = FakeMousePool(PagedPool, sizeof(*relations), 0);
    relations->Count = 1;
    relations->Objects[0] = &MousePdo;
    FakeRef(&MousePdo);
    MouseIrpStatus->Status = STATUS_SUCCESS;
    MouseIrpStatus->Information = (ULONG_PTR)relations;
    return STATUS_PENDING;
}

static NTSTATUS FakeMouseProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property,
                                  ULONG Size, PVOID Data, PULONG Length)
{
    static const WCHAR hardware[] = L"ACPI\\SYN3052\0";
    static const WCHAR compatible[] = L"*PNP0F13\0";
    static const WCHAR usb[] = L"*PNP0C50\0";
    const WCHAR *source;
    BOOLEAN ps2 = Device->DeviceType == FILE_DEVICE_MOUSE;

    if (Device != &MousePdo) return FakeDeviceProperty(Device, Property, Size, Data, Length);
    Check(MouseRunning && !WdmMutexDepth && Irql == PASSIVE_LEVEL,
          "mouse properties are read at PASSIVE_LEVEL outside WdmLock");
    if (Property == DevicePropertyHardwareID) {
        source = MouseHardware ? MouseHardware : hardware;
        *Length = MouseHardware ? MouseHardwareBytes : sizeof(hardware);
    } else {
        Check(Property == DevicePropertyCompatibleIDs, "reads hardware and compatible IDs from the PDO");
        source = ps2 ? compatible : usb;
        *Length = ps2 ? sizeof(compatible) : sizeof(usb);
    }
    MousePropertyReads++;
    Check(Data ? Size == *Length : Size == 0, "each property uses a size query first");
    if (Size < *Length) return STATUS_BUFFER_TOO_SMALL;
    memcpy(Data, source, *Length);
    return STATUS_SUCCESS;
}

static VOID FakeMouseInitEvent(PKEVENT Event, EVENT_TYPE Type, BOOLEAN State)
{
    if (Event == &SmbGate) {
        FakeInitializeEvent(Event, Type, State);
        return;
    }
    Check(Type == NotificationEvent, "mouse uses a notification event for the relation request");
    Event->Header.SignalState = State;
}

static NTSTATUS FakeMouseWait(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode,
                              BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (Object == &SmbGate) return FakeWait(Object, Reason, Mode, Alertable, Timeout);
    Check(MouseRunning && !InMouseTeardown && Object == MouseIrpDone &&
          Irql == PASSIVE_LEVEL && !WdmMutexDepth && !Alertable && !Timeout,
          "discovery waits only for a relation query, outside PnP teardown and WdmLock");
    if (Object == MouseIrpDone) RelationWaits++;
    return STATUS_SUCCESS;
}

static void FakeMouseInitLock(PKSPIN_LOCK Lock) { *Lock = 0; }
static void FakeMouseLock(PKSPIN_LOCK Lock, PKIRQL Old)
{
    Check(!*Lock, "mouse spin lock is acquired once");
    *Lock = 1;
    FakeRaise(DISPATCH_LEVEL, Old);
}
static void FakeMouseUnlock(PKSPIN_LOCK Lock, KIRQL Old)
{
    *Lock = 0;
    FakeLower(Old);
}

#undef KeInitializeSpinLock
#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#define KeInitializeSpinLock FakeMouseInitLock
#define KeAcquireSpinLock FakeMouseLock
#define KeReleaseSpinLock FakeMouseUnlock
#undef KeInitializeEvent
#define KeInitializeEvent FakeMouseInitEvent
#undef KeWaitForSingleObject
#define KeWaitForSingleObject FakeMouseWait
#define IoGetDeviceInterfaces FakeMouseInterfaces
#undef IoGetDeviceObjectPointer
#define IoGetDeviceObjectPointer FakeMouseOpen
#define IoBuildSynchronousFsdRequest FakeMouseBuild
#undef IoGetDeviceProperty
#define IoGetDeviceProperty FakeMouseProperty
#undef IoCallDriver
#define IoCallDriver FakeMouseCall
#undef ExAllocatePoolWithTag
#define ExAllocatePoolWithTag FakeMousePool
#undef ExFreePool
#define ExFreePool FakeMouseFree
#undef IoAllocateWorkItem
#define IoAllocateWorkItem FakeMouseAllocWork
#undef IoFreeWorkItem
#define IoFreeWorkItem FakeMouseFreeWork
#undef IoQueueWorkItem
#define IoQueueWorkItem FakeMouseQueue

#include "wdmsmb.c"
#undef IoGetDeviceInterfaces
#include "padids.c"

#undef KeInitializeEvent
#define KeInitializeEvent FakeInitializeEvent
#undef KeWaitForSingleObject
#define KeWaitForSingleObject FakeWait
#undef IoGetDeviceProperty
#define IoGetDeviceProperty FakeDeviceProperty
#undef IoCallDriver
#define IoCallDriver FakeCall
#undef ExAllocatePoolWithTag
#define ExAllocatePoolWithTag FakePool
#undef ExFreePool
#define ExFreePool FakeFree
#undef IoAllocateWorkItem
#define IoAllocateWorkItem FakeAllocWork
#undef IoFreeWorkItem
#define IoFreeWorkItem FakeFreeWork
#undef IoQueueWorkItem
#define IoQueueWorkItem FakeQueueWork
#undef IoGetDeviceObjectPointer
#define IoGetDeviceObjectPointer FakeSkewPointer

NTSTATUS NTAPI SmbDriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING RegistryPath);

static void SetupSmb(void)
{
    SetupWithEntry(WDM_BUS, SmbDriverEntry);
    UseSmb = TRUE;
    SelectedImage = &SmbImage;
    ImageRoles = SmbRoles;
}

static int ReadMouseIds(char Ids[PAD_IDS_MAX][9])
{
    int count;

    WdmLock();
    count = WdmSmbReadIds(Ids);
    WdmUnlock();
    return count;
}

static void CheckMouseTeardown(PDEVICE_OBJECT Parent, UCHAR Minor)
{
    InMouseTeardown = TRUE;
    if (Minor == IRP_MN_REMOVE_DEVICE)
        Remove(Parent);
    else
        Send(Parent, IRP_MJ_PNP, Minor, 0, 0, NULL);
    InMouseTeardown = FALSE;
}

static int HasMouseId(char Ids[PAD_IDS_MAX][9], int Count, const char *Id)
{
    int i;

    for (i = 0; i < Count; i++) {
        if (!strcmp(Ids[i], Id)) return 1;
    }
    return 0;
}

static void CheckMouseIdRefresh(PDEVICE_OBJECT Parent)
{
    static const WCHAR changedFirst[] = L"ACPI\\SYN300D\0";
    static const WCHAR generic[] = L"*PNP0F13\0";
    static const WCHAR crowded[] =
        L"VND0001\0VND0002\0*PNP0F13\0VND0003\0VND0004\0VND0005\0VND0006\0"
        L"VND0007\0*PNP0F15\0ACPI\\SYN300D\0";
    static const WCHAR full[] =
        L"VND0001\0ACPI\\SYN300D\0*PNP0F13\0VND0002\0VND0003\0VND0004\0VND0005\0VND0006\0";
    static const WCHAR extra[] =
        L"ACPI\\SYN300D\0ACPI\\SYN3052\0ACPI\\LEN0036\0ACPI\\LEN0036\0";
    static const WCHAR allGeneric[] =
        L"PNP0F10\0PNP0F11\0PNP0F12\0PNP0F13\0PNP0F14\0PNP0F15\0PNP0F16\0PNP0F17\0";
    static const WCHAR vendor[] = L"VND1234\0";
    char ids[PAD_IDS_MAX][9];
    int count;
    unsigned scans = MouseScans;
    unsigned logs = MouseDiscoveryLogs;

    MouseHardware = generic;
    MouseHardwareBytes = sizeof(generic);
    Send(Parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunMouseJob();
    Check(ReadMouseIds(ids) == 1 && !strcmp(ids[0], "PNP0F13"),
          "mouse IDs merge duplicates into one slot");
    Now += 999;
    MouseHardware = NULL;
    RequestMouseRefresh();
    Check(!MouseJob.Run && MouseScans == scans + 1,
          "mouse IDs refresh remains throttled with a generic ID");
    Now++;
    RequestMouseRefresh();
    Check(MouseJob.Run && MouseScans == scans + 1,
          "mouse IDs refresh queues without I/O when a generic ID is already known");
    RunMouseJob();
    count = ReadMouseIds(ids);
    Check(count == 2 && HasMouseId(ids, count, "PNP0F13") && HasMouseId(ids, count, "SYN3052"),
          "mouse IDs keep an early generic mouse and discover the pad on a later work item");
    Check(MouseDiscoveryLogs == logs + 2, "mouse IDs log the first pass and a changed ID count");
    Now += 1000;
    RequestMouseRefresh();
    RunMouseJob();
    Check(MouseDiscoveryLogs == logs + 2, "mouse IDs do not log an unchanged pass");

    OtherMouse = TRUE;
    Now += 1000;
    RequestMouseRefresh();
    RunMouseJob();
    Check(MouseDiscoveryLogs == logs + 3 &&
          strstr(MouseDiscoveryLine, "2 interfaces, 2 PS/2 IDs, first SYN3052"),
          "mouse IDs log a changed interface count");
    MouseHardware = changedFirst;
    MouseHardwareBytes = sizeof(changedFirst);
    Now += 1000;
    RequestMouseRefresh();
    RunMouseJob();
    Check(MouseDiscoveryLogs == logs + 4 &&
          strstr(MouseDiscoveryLine, "2 interfaces, 2 PS/2 IDs, first SYN300D"),
          "mouse IDs log a changed first ID");

    CheckMouseTeardown(Parent, IRP_MN_STOP_DEVICE);
    Send(Parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunMouseJob();
    Check(MouseDiscoveryLogs == logs + 5, "mouse IDs log the first pass of a new generation");
    CheckMouseTeardown(Parent, IRP_MN_STOP_DEVICE);
    OtherMouse = FALSE;

    MouseHardware = crowded;
    MouseHardwareBytes = sizeof(crowded);
    Send(Parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunMouseJob();
    count = ReadMouseIds(ids);
    Check(count == PAD_IDS_MAX && HasMouseId(ids, count, "SYN300D"),
          "mouse IDs keep a listed ID past the per-node limit");
    Check(!HasMouseId(ids, count, "PNP0F13") && HasMouseId(ids, count, "VND0007"),
          "mouse IDs prefer the per-node generic slot over a vendor ID");
    CheckMouseTeardown(Parent, IRP_MN_STOP_DEVICE);

    MouseHardware = full;
    MouseHardwareBytes = sizeof(full);
    Send(Parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunMouseJob();
    MouseHardware = extra;
    MouseHardwareBytes = sizeof(extra);
    Now += 1000;
    RequestMouseRefresh();
    RunMouseJob();
    count = ReadMouseIds(ids);
    Check(count == PAD_IDS_MAX && HasMouseId(ids, count, "SYN300D") &&
          HasMouseId(ids, count, "SYN3052") && HasMouseId(ids, count, "LEN0036"),
          "mouse IDs replace unlisted entries in a full snapshot and retain listed IDs");
    Check(!HasMouseId(ids, count, "PNP0F13") && HasMouseId(ids, count, "VND0006"),
          "mouse IDs prefer evicting the generic slot in a full snapshot");
    CheckMouseTeardown(Parent, IRP_MN_STOP_DEVICE);

    MouseHardware = allGeneric;
    MouseHardwareBytes = sizeof(allGeneric);
    Send(Parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunMouseJob();
    MouseHardware = vendor;
    MouseHardwareBytes = sizeof(vendor);
    Now += 1000;
    RequestMouseRefresh();
    RunMouseJob();
    count = ReadMouseIds(ids);
    Check(count == PAD_IDS_MAX && HasMouseId(ids, count, "VND1234"),
          "mouse IDs keep the vendor evidence that decides mode 2 in a full generic snapshot");
    CheckMouseTeardown(Parent, IRP_MN_STOP_DEVICE);
    Check(!MousePool && !MouseWorkItems && !References,
          "mouse IDs refresh releases references and memory");
    MouseHardware = NULL;
}

static void CheckMouseDiscovery(void)
{
    static const UCHAR removals[] = { IRP_MN_SURPRISE_REMOVAL, IRP_MN_REMOVE_DEVICE };
    DEVICE_OBJECT pci = { 0 };
    PDEVICE_OBJECT parent;
    char ids[PAD_IDS_MAX][9];
    unsigned i, reads, drains, discoveries;

    SetupSmb();
    HavePs2Mouse = OtherMouse = TRUE;
    parent = Add(&pci);
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    Check(MouseJob.Run && MouseJob.Device == parent && !MouseScans && !MouseOpens,
          "successful START queues discovery on its function device without I/O");
    discoveries = MouseDiscoveryLogs;
    drains = FunctionDrainLogs;
    RunMouseJob();
    Check(MouseDiscoveryLogs == discoveries + 1 &&
          strstr(MouseDiscoveryLine, "2 interfaces, 2 PS/2 IDs, first SYN3052"),
          "mouse IDs discovery log counts all interfaces and shows the first normalized ID");
    Check(ReadMouseIds(ids) == 2 && !strcmp(ids[0], "SYN3052") && !strcmp(ids[1], "PNP0F13") &&
          MouseScans == 1 && MouseOpens == 2 && MousePropertyReads == 8 && RelationWaits == 2,
          "multi-string discovery keeps only IDs from the PS/2 mouse");
    Check(!MousePool && !MouseWorkItems && !References, "successful discovery releases references and memory");
    CheckMouseTeardown(parent, IRP_MN_STOP_DEVICE);
    Check(!ReadMouseIds(ids), "STOP clears the last source's IDs");
    Check(FunctionDrainLogs == drains, "mouse IDs drain log is absent at STOP");

    HavePs2Mouse = FALSE;
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunMouseJob();
    Check(!ReadMouseIds(ids) && !MousePool && !MouseWorkItems && !References,
          "a node without a PNP0Fxx ID is ignored and released");
    Check(MouseDiscoveryLogs == discoveries + 1, "mouse IDs discovery log requires a PS/2 ID");
    Now = 999;
    RequestMouseRefresh();
    Check(!MouseJob.Run, "refresh is throttled before one second");
    Now = 1000;
    HavePs2Mouse = TRUE;
    RequestMouseRefresh();
    Check(MouseJob.Run && MouseJob.Device == parent, "refresh queues discovery after one second with no IDs");
    Now = 2000;
    RequestMouseRefresh();
    Check(MouseJob.Run && MouseWorkItems == 1, "refresh cannot queue while discovery is pending");
    RunMouseJob();
    Check(ReadMouseIds(ids) == 2, "rediscovery finds a mouse that appears during deferral");
    Check(!MousePool && !MouseWorkItems && !References, "rediscovery releases references and memory");
    CheckMouseTeardown(parent, IRP_MN_STOP_DEVICE);

    OtherMouse = FALSE;
    CheckMouseIdRefresh(parent);
    MouseOpenFails = TRUE;
    reads = MouseRelations;
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunMouseJob();
    MouseOpenFails = FALSE;
    Check(!ReadMouseIds(ids) && MouseRelations == reads && !MousePool && !MouseWorkItems && !References,
          "failed mouse open releases the work and interface list");
    MouseRelationFails = TRUE;
    reads = MousePropertyReads;
    Now += 1000;
    RequestMouseRefresh();
    RunMouseJob();
    MouseRelationFails = FALSE;
    Check(!ReadMouseIds(ids) && MousePropertyReads == reads && !MousePool && !MouseWorkItems && !References,
          "failed mouse relation releases the file reference and skips properties");

    Now += 1000;
    RequestMouseRefresh();
    CheckMouseTeardown(parent, IRP_MN_STOP_DEVICE);
    Check(MouseJob.Run && References == 1, "STOP returns with its work item still queued");
    Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    RunMouseJob();
    Check(!ReadMouseIds(ids) && !MousePool && !MouseWorkItems && !References,
          "work from before STOP cannot publish into a restarted source");
    CheckMouseTeardown(parent, IRP_MN_REMOVE_DEVICE);
    Check(FunctionDrainLogs == drains + 1, "mouse IDs drain log follows removal with no pending work");
    DriverObject.DriverUnload(&DriverObject);

    for (i = 0; i < RTL_NUMBER_OF(removals); i++) {
        SetupSmb();
        parent = Add(&pci);
        Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
        drains = FunctionDrainLogs;
        discoveries = MouseDiscoveryLogs;
        CheckMouseTeardown(parent, removals[i]);
        Check(MouseJob.Run && References == 1 && !MouseRunning,
              "PnP teardown returns with its queued work and device reference intact");
        if (removals[i] == IRP_MN_SURPRISE_REMOVAL)
            CheckMouseTeardown(parent, IRP_MN_REMOVE_DEVICE);
        Check(HeldMouseWorkDevice && HeldMouseWorkDevice->DeviceExtension == (PVOID)1,
              "removal poisons the extension before queued work executes");
        Check(FunctionDrainLogs == drains, "mouse IDs drain log waits for queued work");
        RunMouseJob();
        Check(FunctionDrainLogs == drains + 1 && MouseDiscoveryLogs == discoveries,
              "mouse IDs drain log follows late work cleanup without a stale discovery log");
        Check(!ReadMouseIds(ids) && !MousePool && !MouseWorkItems && !References && !LiveDevices,
              "late discovery discards IDs and releases all resources after removal");
        DriverObject.DriverUnload(&DriverObject);
    }
}
