/*
 * wdmsmb.c - SMBus PCI function driver and private mouse port.
 */
#define PLAT_SMB_RAW_STAGING
#include "wdm/wdm.h"
#include "platsmb.h"
#include "plat_smb_host.h"
#define SMB_PCI_READ ReadSlot
#include "smbowner.h"
#include "smbtp.h"
#include "padids.h"
#include "platver.h"
#include "rdchset.h"
#include "rdchsetrd.h"
#include "rdchctl_nt.h"
#include "rdcpinch.h"

#if defined(_M_AMD64)
unsigned __int64 __readeflags(void);
#pragma intrinsic(__readeflags)
#endif

#define SMB_MAX_WINDOWS 3
#define SMB_IMC_PORT 0x3E
#define INVALID_KEY MAXULONG

typedef struct _SMB_OWNER SMB_OWNER;
typedef struct {
    PHYSICAL_ADDRESS Address;
    ULONG Length;
    BOOLEAN Memory;
} SMB_APERTURE;

typedef struct {
    SMB_OWNER *Owner;
    PVOID Address;
    UCHAR Kind;
} SMB_MAPPING;

typedef struct _SMB_CLAIM {
    ULONG Base, Pm;
    BOOLEAN PmMemory, Imc;
} SMB_CLAIM;

/* FCH discovery outcome                     Next action
   Staged (claim accepted, awaiting admission)
                                             Admit or drop and restage at admission.
                                             Two consecutive failures refuse this START.
   Admitted                                  Hand the accepted claim to the image.
   Refused this START                        Skip until FunctionStart clears it.
   Transient                                 Retry after D0 and any pending drop.
   Terminal retained                         Keep the accepted claim, pin the image,
                                             allow peers. */
typedef enum _FCH_OUTCOME {
    FCH_TRANSIENT, FCH_STAGED, FCH_ADMITTED, FCH_REFUSED_THIS_START, FCH_TERMINAL_RETAINED
} FCH_OUTCOME;

struct _SMB_OWNER {
    SMB_OWNER *Next;
    WDM_EXT *Device;
    SMB_OWNER_GRANT Grant;
    SMB_CLAIM Claim;
    SMB_APERTURE Aperture[SMB_OWNER_KINDS];
    SMB_MAPPING Mapping[SMB_OWNER_KINDS];
    ULONG Bar;
    UCHAR PowerOffset, Command, Mode, DecodeOffset;
    UCHAR Retained, Unwind;
    BOOLEAN Published, Closing, Asleep, MmioDecode;
    BOOLEAN RemovalLogged, Preparing;
    FCH_OUTCOME FchOutcome;
    UCHAR Revision;
    PIO_WORKITEM ClaimWork;
    PDEVICE_OBJECT RetryDevice;
};

typedef struct _SMB_DEVICE {
    ULONG Key;
    SMB_OWNER *Owner;
    SMB_HOST *Host;
    FCH_OUTCOME FchOutcome;
    UCHAR AdmissionFailures;
    PDEVICE_OBJECT Mouse, Keyboard;
    PDEVICE_OBJECT MouseIdDevice;
    LIST_ENTRY MouseIdLink;
    ULONGLONG MouseIdGeneration;
} SMB_DEVICE;

static SMB_OWNER *Owners;
static KEVENT SmbGate;
static PDRIVER_OBJECT SmbDriver;
static BOOLEAN Reporting;
/* There is at most one fixed FCH claim in the driver list. Keep its
   accepted contents even if concurrent PnP invalidates the snapshot. */
static SMB_CLAIM AcceptedFch;
static PDEVICE_OBJECT FchRetryRelease;

static BOOLEAN SameClaim(const SMB_CLAIM *a, const SMB_CLAIM *b)
{
    return (BOOLEAN)(a->Pm == b->Pm &&
                     (!a->Pm || (a->Base == b->Base && a->PmMemory == b->PmMemory &&
                                 a->Imc == b->Imc)));
}

static void SmbLock(void);
static void SmbUnlock(void);
static void SmbRetain(const SMB_OWNER_GRANT *grant, plat_u8 reason);


ULONG UsbPollWantMs = 0;
static BOOLEAN EnableSmbPinch;
static const WCHAR SmbKeyboardId[] = L"RDCSMB\\Keyboard";
static const WCHAR MouseId[] = L"RDCSMB\\Mouse";

static const NT_INPUT_OPS InputOps = {
    NULL, NULL, NULL, NULL,
    NULL, NULL, HidMouseHasWheel, HidMouseButtons
};

static SMB_DEVICE *Controller(WDM_EXT *X)
{
    return (SMB_DEVICE *)(X + 1);
}

static KSPIN_LOCK MouseIdsLock;
static LIST_ENTRY MouseIdSources;
static ULONGLONG NextMouseIdGeneration, MouseIdWorkGeneration;
static ULONG MouseIdLastQueued;
static ULONGLONG MouseIdLogGeneration;
static ULONG MouseIdLogInterfaces;
static int MouseIdLogCount;
static char MouseIdLogFirst[9];
static struct _MOUSE_ID_WORK *MouseIdQueued;
static int MouseIdCount;
static char CollectedMouseIds[PAD_IDS_MAX][9];
static PDRIVER_DISPATCH HostPnp;

static const GUID MouseInterface = { 0x378de44c, 0x56ef, 0x11d1,
                                     { 0xbc, 0x8c, 0x00, 0xa0, 0xc9, 0x14, 0x05, 0xdd } };

typedef struct _MOUSE_ID_WORK {
    PIO_WORKITEM Work;
    ULONGLONG Generation;
    PWSTR Links;
    PDEVICE_OBJECT Device;
    BOOLEAN RemovalComplete;
} MOUSE_ID_WORK;

/* The SMBus service holds WdmLock. Only this spin lock protects the snapshot. */
int WdmSmbReadIds(char Ids[PAD_IDS_MAX][9])
{
    KIRQL old;
    int count;

    KeAcquireSpinLock(&MouseIdsLock, &old);
    count = MouseIdCount;
    UsbMemCpy(Ids, CollectedMouseIds, count * sizeof(Ids[0]));
    KeReleaseSpinLock(&MouseIdsLock, old);
    return count;
}

static int MouseIdListed(const char *Id)
{
    return SmbPnpWhitelisted(Id) || SmbPnpForcePad(Id);
}

static BOOLEAN MergeMouseIds(char Ids[PAD_IDS_MAX][9], int Count, ULONGLONG Generation)
{
    KIRQL old;
    int i;
    BOOLEAN current;

    KeAcquireSpinLock(&MouseIdsLock, &old);
    current = (BOOLEAN)(Generation == MouseIdWorkGeneration);
    if (current) {
        for (i = 0; i < Count; i++)
            MouseIdCount = PadIdsAdd(CollectedMouseIds, MouseIdCount, Ids[i], MouseIdListed);
    }
    KeReleaseSpinLock(&MouseIdsLock, old);
    return current;
}

static int ReadMouseProperty(PDEVICE_OBJECT Pdo, DEVICE_REGISTRY_PROPERTY Property,
                             char Ids[PAD_IDS_MAX][9], int Count, int *IsPs2)
{
    ULONG bytes, actual;
    PWCHAR buffer;

    if (IoGetDeviceProperty(Pdo, Property, 0, NULL, &bytes) != STATUS_BUFFER_TOO_SMALL ||
        bytes == 0) return Count;
    buffer = ExAllocatePoolWithTag(PagedPool, bytes, 'diMS');
    if (buffer == NULL) return Count;
    if (NT_SUCCESS(IoGetDeviceProperty(Pdo, Property, bytes, buffer, &actual)) &&
        actual <= bytes && actual % sizeof(WCHAR) == 0)
        Count = PadIdsAppend(Ids, Count, buffer, actual / sizeof(WCHAR), IsPs2, MouseIdListed);
    ExFreePool(buffer);
    return Count;
}

/* Runs at PASSIVE_LEVEL on a work item. The open file holds the stack. */
static void ReadMouseStack(PDEVICE_OBJECT Top, PDRIVER_OBJECT Driver, ULONGLONG Generation,
                           int *Collected, char FirstId[9])
{
    IO_STATUS_BLOCK result = { STATUS_NOT_SUPPORTED, 0 };
    KEVENT done;
    PIRP irp;
    PIO_STACK_LOCATION next;
    PDEVICE_RELATIONS relations;
    ULONG i;
    NTSTATUS status;

    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Top, NULL, 0, NULL, &done, &result);
    if (irp == NULL) return;
    next = IoGetNextIrpStackLocation(irp);
    next->MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
    next->Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    status = IoCallDriver(Top, irp);
    if (status == STATUS_PENDING) {
        KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        status = result.Status;
    }
    if (!NT_SUCCESS(status)) return;
    relations = (PDEVICE_RELATIONS)result.Information;
    if (relations == NULL) return;
    if (relations->Count == 1 &&
        relations->Objects[0]->DriverObject != Driver) {
        PDEVICE_OBJECT pdo = relations->Objects[0];
        char ids[PAD_IDS_MAX][9];
        int isPs2 = 0;
        int count = ReadMouseProperty(pdo, DevicePropertyHardwareID, ids, 0, &isPs2);

        count = ReadMouseProperty(pdo, DevicePropertyCompatibleIDs, ids, count, &isPs2);
        if (isPs2 && count && MergeMouseIds(ids, count, Generation) && !*Collected) {
            *Collected = count;
            UsbMemCpy(FirstId, ids[0], 8);
            FirstId[8] = 0;
        }
    }
    for (i = 0; i < relations->Count; i++)
        ObDereferenceObject(relations->Objects[i]);
    ExFreePool(relations);
}

static void LogMouseIdWorkFinished(void)
{
    UsbLog(LOG_INFO, "smbus: function removal: mouse ID work finished\n");
}

static void NTAPI MouseIdWork(PDEVICE_OBJECT Device, PVOID Context)
{
    MOUSE_ID_WORK *work = (MOUSE_ID_WORK *)Context;
    PWSTR name;
    KIRQL old;
    ULONG interfaces = 0;
    int collected = 0;
    char firstId[9] = { 0 };
    BOOLEAN changed = FALSE;
    BOOLEAN removalComplete;
    SIZE_T i;

    /* The queued reference keeps the image loaded even after REMOVE. */
    if (NT_SUCCESS(IoGetDeviceInterfaces(&MouseInterface, NULL, 0, &work->Links))) {
        for (name = work->Links; *name != 0; ) {
            UNICODE_STRING link;
            PFILE_OBJECT file;
            PDEVICE_OBJECT top;

            interfaces++;
            RtlInitUnicodeString(&link, name);
            /* The next name follows the terminator in the interface list. */
            while (*name++ != 0) {}
            if (NT_SUCCESS(IoGetDeviceObjectPointer(&link, FILE_READ_ATTRIBUTES, &file, &top))) {
                ReadMouseStack(top, Device->DriverObject, work->Generation, &collected, firstId);
                ObDereferenceObject(file);
            }
        }
        ExFreePool(work->Links);
    }
    KeAcquireSpinLock(&MouseIdsLock, &old);
    if (work->Generation == MouseIdWorkGeneration) {
        for (i = 0; i < sizeof(firstId) && firstId[i] == MouseIdLogFirst[i]; i++) {}
        changed = (BOOLEAN)(MouseIdLogGeneration != work->Generation ||
                            MouseIdLogInterfaces != interfaces || MouseIdLogCount != collected ||
                            i != sizeof(firstId));
        MouseIdLogGeneration = work->Generation;
        MouseIdLogInterfaces = interfaces;
        MouseIdLogCount = collected;
        UsbMemCpy(MouseIdLogFirst, firstId, sizeof(firstId));
    }
    KeReleaseSpinLock(&MouseIdsLock, old);
    if (collected && changed)
        UsbLog(LOG_INFO, "smbus: mouse discovery: %lu interfaces, %d PS/2 IDs, first %s\n",
               interfaces, collected, firstId);
    IoFreeWorkItem(work->Work);

    KeAcquireSpinLock(&MouseIdsLock, &old);
    removalComplete = work->RemovalComplete;
    ExFreePool(work);
    MouseIdWorkGeneration = 0;
    MouseIdQueued = NULL;
    KeReleaseSpinLock(&MouseIdsLock, old);
    if (removalComplete) LogMouseIdWorkFinished();
}

/* MouseIdsLock keeps the source published until IoQueueWorkItem takes its reference. */
static void QueueMouseIds(SMB_DEVICE *Owner, ULONG Now)
{
    MOUSE_ID_WORK *work;

    MouseIdLastQueued = Now;
    work = ExAllocatePoolWithTag(NonPagedPool, sizeof(*work), 'wiMS');
    if (work == NULL) return;
    work->Work = IoAllocateWorkItem(Owner->MouseIdDevice);
    if (work->Work == NULL) {
        ExFreePool(work);
        return;
    }
    work->Generation = MouseIdWorkGeneration = Owner->MouseIdGeneration;
    work->Device = Owner->MouseIdDevice;
    work->RemovalComplete = FALSE;
    MouseIdQueued = work;
    IoQueueWorkItem(work->Work, MouseIdWork, DelayedWorkQueue, work);
}

/* Called under WdmLock by the service while DirectProbe is waiting for IDs. */
void WdmSmbRefreshIds(void)
{
    KIRQL old;
    ULONG now;

    KeAcquireSpinLock(&MouseIdsLock, &old);
    if (!MouseIdQueued && !IsListEmpty(&MouseIdSources)) {
        now = OsTimeMs();
        if (now - MouseIdLastQueued >= 1000)
            QueueMouseIds(CONTAINING_RECORD(MouseIdSources.Flink, SMB_DEVICE, MouseIdLink), now);
    }
    KeReleaseSpinLock(&MouseIdsLock, old);
}

static void StopMouseIds(SMB_DEVICE *Owner)
{
    KIRQL old;

    KeAcquireSpinLock(&MouseIdsLock, &old);
    if (Owner->MouseIdGeneration != 0) {
        if (MouseIdWorkGeneration == Owner->MouseIdGeneration)
            MouseIdWorkGeneration = 0;
        Owner->MouseIdGeneration = 0;
        RemoveEntryList(&Owner->MouseIdLink);
        if (IsListEmpty(&MouseIdSources)) MouseIdCount = 0;
    }
    KeReleaseSpinLock(&MouseIdsLock, old);
}

static void StartMouseIds(PDEVICE_OBJECT Device, SMB_DEVICE *Owner)
{
    KIRQL old;

    KeAcquireSpinLock(&MouseIdsLock, &old);
    if (Owner->MouseIdGeneration == 0) {
        if (++NextMouseIdGeneration == 0) ++NextMouseIdGeneration;
        Owner->MouseIdGeneration = NextMouseIdGeneration;
        Owner->MouseIdDevice = Device;
        InsertTailList(&MouseIdSources, &Owner->MouseIdLink);
        if (!MouseIdQueued) QueueMouseIds(Owner, OsTimeMs());
    }
    KeReleaseSpinLock(&MouseIdsLock, old);
}

static NTSTATUS NTAPI SmbPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    WDM_EXT *x = (WDM_EXT *)Device->DeviceExtension;
    UCHAR minor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    SMB_DEVICE *owner;
    NTSTATUS status;

    if (x->Nt.Kind != WDM_BUS) return HostPnp(Device, Irp);
    owner = Controller(x);
    if (minor == IRP_MN_STOP_DEVICE || minor == IRP_MN_SURPRISE_REMOVAL ||
        minor == IRP_MN_REMOVE_DEVICE)
        StopMouseIds(owner);
    if (minor == IRP_MN_REMOVE_DEVICE) {
        ULONGLONG generation = 0;
        BOOLEAN workerPending;
        KIRQL old;

        /* Record the job before the host deletes this device. The worker
           can send mouse-stack PnP requests, so removal cannot wait for it. */
        KeAcquireSpinLock(&MouseIdsLock, &old);
        if (MouseIdQueued != NULL && MouseIdQueued->Device == Device)
            generation = MouseIdQueued->Generation;
        KeReleaseSpinLock(&MouseIdsLock, old);
        status = HostPnp(Device, Irp);

        KeAcquireSpinLock(&MouseIdsLock, &old);
        workerPending = (BOOLEAN)(MouseIdQueued != NULL && MouseIdQueued->Generation == generation);
        if (workerPending) MouseIdQueued->RemovalComplete = TRUE;
        KeReleaseSpinLock(&MouseIdsLock, old);
        if (!workerPending) LogMouseIdWorkFinished();
        return status;
    }
    status = HostPnp(Device, Irp);
    if (minor == IRP_MN_START_DEVICE && NT_SUCCESS(status) && x->RoleStarted)
        StartMouseIds(Device, owner);
    return status;
}

void RdcImageEntry(PDRIVER_OBJECT Driver)
{
    KeInitializeSpinLock(&MouseIdsLock);
    InitializeListHead(&MouseIdSources);
    HostPnp = Driver->MajorFunction[IRP_MJ_PNP];
    Driver->MajorFunction[IRP_MJ_PNP] = SmbPnp;
}

static BOOLEAN ReadProperty(WDM_EXT *X, DEVICE_REGISTRY_PROPERTY Property, ULONG *Value)
{
    ULONG bytes;
    NTSTATUS st = IoGetDeviceProperty(X->Pdo, Property, sizeof(*Value), Value, &bytes);

    return (BOOLEAN)(NT_SUCCESS(st) && bytes == sizeof(*Value));
}

static NTSTATUS FunctionStart(WDM_EXT *X)
{
    SMB_DEVICE *dev = Controller(X);
    ULONG bus, address;

    dev->Key = INVALID_KEY;
    dev->FchOutcome = FCH_TRANSIENT;
    dev->AdmissionFailures = 0;
    if (OsGetConfig("Smbus", 1) == 0) return STATUS_SUCCESS;
    if (ReadProperty(X, DevicePropertyBusNumber, &bus) && bus < 256 &&
        ReadProperty(X, DevicePropertyAddress, &address) &&
        (address >> 16) < 32 && (address & 0xFFFF) < 8) {
        dev->Key = (bus << 8) | ((address >> 16) << 3) | (address & 7);
    } else {
        UsbLog(LOG_INFO, "smbus: PCI function has no usable PCI address\n");
    }
    return STATUS_SUCCESS;
}

static BOOLEAN TranslateWindow(WDM_EXT *X, ULONG Base, ULONG Length, BOOLEAN Memory, SMB_APERTURE *Window)
{
    PCM_FULL_RESOURCE_DESCRIPTOR raw = X->Raw->List, translated = X->Translated->List;
    ULONG i, j;

    if (X->Raw->Count != X->Translated->Count) return FALSE;
    for (i = 0; i < X->Raw->Count; i++) {
        PCM_PARTIAL_RESOURCE_LIST r = &raw->PartialResourceList;
        PCM_PARTIAL_RESOURCE_LIST t = &translated->PartialResourceList;

        if (r->Count != t->Count) return FALSE;
        for (j = 0; j < r->Count; j++) {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR from = &r->PartialDescriptors[j];
            PCM_PARTIAL_RESOURCE_DESCRIPTOR to = &t->PartialDescriptors[j];
            PHYSICAL_ADDRESS address;
            ULONG offset;

            if (from->Type != (Memory ? CmResourceTypeMemory : CmResourceTypePort) ||
                from->u.Generic.Start.HighPart != 0 || Base < from->u.Generic.Start.LowPart)
                continue;
            offset = Base - from->u.Generic.Start.LowPart;
            if (offset > from->u.Generic.Length || Length > from->u.Generic.Length - offset ||
                (to->Type != CmResourceTypeMemory && to->Type != CmResourceTypePort) ||
                offset > to->u.Generic.Length || Length > to->u.Generic.Length - offset)
                continue;

            if (to->u.Generic.Start.QuadPart < 0 ||
                (ULONGLONG)to->u.Generic.Start.QuadPart >
                    (ULONGLONG)0x7fffffffffffffffi64 - offset - (Length - 1))
                return FALSE;
            address.QuadPart = to->u.Generic.Start.QuadPart + offset;
            Window->Address = address;
            Window->Length = Length;
            Window->Memory = (BOOLEAN)(to->Type == CmResourceTypeMemory ||
                                       !(to->Flags & CM_RESOURCE_PORT_IO));
            return TRUE;
        }
        raw = WdmNextResources(raw);
        translated = WdmNextResources(translated);
    }
    return FALSE;
}

static void AddClaimRange(PCM_PARTIAL_RESOURCE_LIST Ranges, ULONG Base, ULONG Length,
                          BOOLEAN Memory)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR range = &Ranges->PartialDescriptors[Ranges->Count++];

    range->Type = (UCHAR)(Memory ? CmResourceTypeMemory : CmResourceTypePort);
    range->ShareDisposition = CmResourceShareDeviceExclusive;
    range->Flags = (USHORT)(Memory ? CM_RESOURCE_MEMORY_READ_WRITE : CM_RESOURCE_PORT_IO);
    range->u.Generic.Start.QuadPart = Base;
    range->u.Generic.Length = Length;
}

static SMB_OWNER *FchOwner(void)
{
    SMB_OWNER *owner;

    for (owner = Owners; owner != NULL; owner = owner->Next)
        if (owner->Grant.Profile == SMB_OWNER_FCH) return owner;
    return NULL;
}

/* A detached, unretained FCH owner survives only to drop its claim.
   The discovery continuation still owns a detached preparing owner. */
static BOOLEAN PendingDrop(const SMB_OWNER *owner)
{
    return (BOOLEAN)(owner && owner->Grant.Profile == SMB_OWNER_FCH &&
                     !owner->Device && !owner->Preparing && !owner->Retained);
}

static BOOLEAN StagedFch(const SMB_OWNER *owner)
{
    return (BOOLEAN)(owner && owner->FchOutcome == FCH_STAGED);
}

/* Admission precedes publication. Bind publishes the admitted owner. */
static BOOLEAN AdmittedFch(const SMB_OWNER *owner)
{
    return (BOOLEAN)(owner && owner->FchOutcome == FCH_ADMITTED && !owner->Published);
}

static SMB_CLAIM DesiredClaim(const SMB_OWNER *owner)
{
    SMB_CLAIM empty = {0};

    if (owner &&
        (owner->Retained || owner->Preparing || (owner->Device && !owner->Device->Gone)))
        return owner->Claim;
    return empty;
}

/* Enter and return with SmbGate held. Discovery also holds WdmLock.
   The allocator replaces the driver list on acceptance, even if PnP
   changes the desired state while the locks are released. */
static BOOLEAN Report(BOOLEAN discovery)
{
    ULONGLONG buffer[(sizeof(CM_RESOURCE_LIST) +
                      (SMB_MAX_WINDOWS - 1) * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR) +
                      sizeof(ULONGLONG) - 1) / sizeof(ULONGLONG)];
    PCM_RESOURCE_LIST report = (PCM_RESOURCE_LIST)buffer;
    PCM_FULL_RESOURCE_DESCRIPTOR full = report->List;
    PCM_PARTIAL_RESOURCE_LIST ranges = &full->PartialResourceList;
    SMB_CLAIM snapshot = DesiredClaim(FchOwner());
    BOOLEAN conflict = FALSE;
    NTSTATUS status;
    ULONG bytes;

    report->Count = snapshot.Pm ? 1 : 0;
    full->InterfaceType = PCIBus;
    full->BusNumber = 0;
    ranges->Version = ranges->Revision = 0;
    ranges->Count = 0;
    if (snapshot.Pm) {
        AddClaimRange(ranges, snapshot.Pm,
                      snapshot.PmMemory ? SMB_FCH_PM_MMIO_LENGTH : 2, snapshot.PmMemory);
        if (snapshot.Base) AddClaimRange(ranges, snapshot.Base, 32, FALSE);
        if (snapshot.Imc) AddClaimRange(ranges, SMB_IMC_PORT, 2, FALSE);
    }
    bytes = (ULONG)((PUCHAR)&ranges->PartialDescriptors[ranges->Count] - (PUCHAR)report);
    Reporting = TRUE;
    SmbUnlock();
    if (discovery) WdmUnlock();
    status = IoReportResourceUsage(NULL, SmbDriver, report, bytes, NULL, NULL, 0, FALSE, &conflict);
    if (discovery) WdmLock();
    SmbLock();
    Reporting = FALSE;
    if (!NT_SUCCESS(status) || conflict) return FALSE;
    AcceptedFch = snapshot;
    return TRUE;
}

static void FreeOwner(SMB_OWNER *owner)
{
    SMB_OWNER **link;

    for (link = &Owners; *link != owner; link = &(*link)->Next) {}
    *link = owner->Next;
    if (owner->ClaimWork) IoFreeWorkItem(owner->ClaimWork);
    OsFree(owner);
}

/* The image thread waits on the timer and queues each retry. Unload
   joins that thread, and the I/O worker holds its own device reference
   until its callback returns. */
#define RESERVE_TRIES 120
static KTIMER ReserveTimer;
static WORK_QUEUE_ITEM ReserveWork;
static BOOLEAN ReserveArmed, ReserveQueued;
static ULONG ReserveTries;

static VOID ReserveWorker(PVOID Device)
{
    SMB_OWNER *owner;
    SMB_CLAIM desired;
    LARGE_INTEGER second;
    PDEVICE_OBJECT release = NULL;
    SmbLock();
    ReserveArmed = FALSE;
    ReserveQueued = FALSE;
    owner = FchOwner();
    desired = DesiredClaim(owner);
    if (!SameClaim(&desired, &AcceptedFch)) {
        ReserveQueued = TRUE;
        (void)Report(FALSE);
        ReserveQueued = FALSE;
        desired = DesiredClaim(owner);
    }
    if (SameClaim(&desired, &AcceptedFch)) {
        ReserveTries = 0;
        if (PendingDrop(owner)) {
            release = owner->RetryDevice;
            FreeOwner(owner);
        }
    } else if (ReserveTries < RESERVE_TRIES) {
        if (Device && !owner->RetryDevice) {
            ObReferenceObject(Device);
            owner->RetryDevice = Device;
        }
        ReserveTries++;
        ReserveArmed = ReserveQueued = TRUE;
        second.QuadPart = -10000000;
        KeSetTimer(&ReserveTimer, second, NULL);
    } else {
        if (PendingDrop(owner))
            SmbRetain(&owner->Grant, SMB_RETAIN_RESTORE);
        UsbLog(LOG_ERR, "smbus: retained FCH function %04x: claim could not be restored\n",
               owner->Grant.Bdf);
    }
    SmbUnlock();
    if (release) ObDereferenceObject(release);
}

static VOID NTAPI ClaimWorker(PDEVICE_OBJECT Device, PVOID Context)
{
    (void)Context;
    ReserveWorker(Device);
}

/* The timer has no DPC. Its signal is consumed by the image thread,
   which can hand off to the same device-referenced work item. */
static void QueueRetry(void)
{
    SMB_OWNER *owner;

    SmbLock();
    owner = FchOwner();
    if (owner->RetryDevice)
        IoQueueWorkItem(owner->ClaimWork, ClaimWorker, DelayedWorkQueue, NULL);
    else
        ExQueueWorkItem(&ReserveWork, DelayedWorkQueue);
    SmbUnlock();
}

void WdmSmbWait(PKEVENT Wake, PLARGE_INTEGER Delay)
{
    PVOID objects[] = {&ReserveTimer, Wake};

    if (KeWaitForMultipleObjects(2, objects, WaitAny, Executive, KernelMode,
                                 FALSE, Delay, NULL) == STATUS_WAIT_0)
        QueueRetry();
}

/* Gate held. A drop uses a referenced work item. Restoration already
   has a retained owner. */
static void KickReport(void)
{
    SMB_OWNER *owner;
    SMB_CLAIM desired;

    if (ReserveQueued || Reporting || ReserveTries >= RESERVE_TRIES) return;
    owner = FchOwner();
    if (!owner || (!PendingDrop(owner) && !owner->Retained)) return;
    desired = DesiredClaim(owner);
    if (SameClaim(&desired, &AcceptedFch)) return;
    ReserveQueued = TRUE;
    if (PendingDrop(owner))
        IoQueueWorkItem(owner->ClaimWork, ClaimWorker, DelayedWorkQueue, NULL);
    else
        ExQueueWorkItem(&ReserveWork, DelayedWorkQueue);
}

void WdmSmbOwnerInit(PDRIVER_OBJECT Driver)
{
    SmbDriver = Driver;
    AcceptedFch.Pm = 0;
    ReserveTries = 0;
    KeInitializeTimerEx(&ReserveTimer, SynchronizationTimer);
    ExInitializeWorkItem(&ReserveWork, ReserveWorker, NULL);
    KeInitializeEvent(&SmbGate, SynchronizationEvent, TRUE);
}

static void SmbLock(void)
{
    KeWaitForSingleObject(&SmbGate, Executive, KernelMode, FALSE, NULL);
}

static void SmbUnlock(void)
{
    PDEVICE_OBJECT release = FchRetryRelease;

    FchRetryRelease = NULL;
    KeSetEvent(&SmbGate, 0, FALSE);
    if (release) ObDereferenceObject(release);
}

static int SmbContext(void)
{
    ULONG_PTR flags;

#if defined(_M_AMD64)
    flags = __readeflags();
#else
    __asm {
        pushfd
        pop eax
        mov flags, eax
    }
#endif
    return (flags & 0x200) && KeGetCurrentIrql() == PASSIVE_LEVEL;
}

static SMB_OWNER *FindOwner(ULONG bdf)
{
    SMB_OWNER *owner;

    for (owner = Owners; owner != NULL; owner = owner->Next)
        if (owner->Grant.Bdf == bdf) break;
    return owner;
}

static int Live(const SMB_OWNER *owner)
{
    return owner != NULL && owner->Device != NULL && !owner->Device->Gone &&
           !owner->Asleep && !(owner->Retained & SMB_RETAIN_LOST) &&
           OsGetConfig("Smbus", 1) != 0;
}

static int SmbClaim(plat_u32 bdf, plat_u8 source, SMB_OWNER_GRANT *grant)
{
    SMB_OWNER *owner = FindOwner(bdf);

    if (source != PLAT_SMB_CLAIM_WDM_TRANSLATED) return PLAT_SMB_DENIED;
    if (OsGetConfig("Smbus", 1) == 0) return PLAT_SMB_NOT_READY;
    if (owner == NULL) return PLAT_SMB_DENIED;
    if (!Live(owner) || owner->Retained || owner->Closing) return PLAT_SMB_NOT_READY;
    if (!owner->Published) return PLAT_SMB_DENIED;
    *grant = owner->Grant;
    return PLAT_SMB_OK;
}

static int SmbCurrent(const SMB_OWNER_GRANT *grant)
{
    SMB_OWNER *owner = FindOwner(grant->Bdf);

    return Live(owner) && owner->Published && owner->Grant.Generation == grant->Generation
           ? PLAT_SMB_OK : PLAT_SMB_NOT_READY;
}

/* The single FCH owner keeps the allocator's last accepted snapshot. */
static void RetainFch(SMB_OWNER *owner)
{
    owner->Claim = AcceptedFch;
    owner->FchOutcome = FCH_TERMINAL_RETAINED;
    if (owner->ClaimWork) {
        IoFreeWorkItem(owner->ClaimWork);
        owner->ClaimWork = NULL;
    }
    if (owner->RetryDevice) {
        FchRetryRelease = owner->RetryDevice;
        owner->RetryDevice = NULL;
    }
    SmbDriver->DriverUnload = NULL;
}

static void SmbRetain(const SMB_OWNER_GRANT *grant, plat_u8 reason)
{
    SMB_OWNER *owner = FindOwner(grant->Bdf);

    owner->Retained |= reason;
    if (owner->Grant.Profile == SMB_OWNER_FCH)
        RetainFch(owner);
    else
        SmbDriver->DriverUnload = NULL;
}

static int SmbLost(SMB_OWNER *owner)
{
    ++owner->Grant.Generation;
    SmbRetain(&owner->Grant, SMB_RETAIN_LOST);
    return PLAT_SMB_NOT_READY;
}

static BOOLEAN IdentityMatches(const SMB_OWNER *owner)
{
    const SMB_OWNER_GRANT *g = &owner->Grant;
    ULONG bdf = g->Bdf;
    ULONG cmd, mode, pm;

    if (ReadSlot(bdf, 0, 4) != g->PciId) return FALSE;
    if (owner->PowerOffset) {
        pm = ReadSlot(bdf, owner->PowerOffset, 2);
        if (pm & 3) return FALSE;
    }
    cmd = ReadSlot(bdf, 4, 2);
    if (cmd >= 0xffff || (cmd & 3) != owner->Command) return FALSE;
    if (g->Profile != SMB_OWNER_FCH) {
        ULONG offset = g->Profile == SMB_OWNER_I801 ? 0x20 : 0x90;

        if (ReadSlot(bdf, offset, 4) != owner->Bar) return FALSE;
    }
    if (g->ModeMask) {
        mode = ReadSlot(bdf, 0x40, 1);
        if (mode >= 0xff || (mode & 5) != owner->Mode) return FALSE;
    }
    return TRUE;
}

static int LivePublished(const SMB_OWNER *owner)
{
    return Live(owner) && owner->Published;
}

static int CheckIdentity(SMB_OWNER *owner)
{
    if (!LivePublished(owner)) return PLAT_SMB_NOT_READY;
    return IdentityMatches(owner) ? PLAT_SMB_OK : SmbLost(owner);
}

static int SmbPciRead(plat_u32 bdf, plat_u16 off, plat_u8 width, plat_u32 *value)
{
    int r = CheckIdentity(FindOwner(bdf));

    if (r != PLAT_SMB_OK) return r;
    *value = ReadSlot(bdf, off, width);
    return width < 4 && *value == MAXULONG ? PLAT_SMB_ERR : PLAT_SMB_OK;
}

static int SmbOpenFchPciId(plat_u32 bdf, plat_u32 *id)
{
    SMB_OWNER *owner = FindOwner(bdf);

    if (!LivePublished(owner)) return PLAT_SMB_NOT_READY;

    /* A published FCH grant can still be waiting for its first lease. */
    if (!IdentityMatches(owner)) return PLAT_SMB_NOT_READY;
    *id = owner->Grant.PciId;
    return PLAT_SMB_OK;
}

static int SmbPciWrite(plat_u32 bdf, plat_u16 off, plat_u8 width, plat_u32 value)
{
    SMB_OWNER *owner = FindOwner(bdf);
    ULONG live;
    int r;

    if (off != 0x40 || width != 1 || !owner->Grant.ModeMask) return PLAT_SMB_DENIED;
    r = SmbPciRead(bdf, off, width, &live);
    if (r != PLAT_SMB_OK) return r;
    if (live >= 0xff || ((live ^ value) & ~5UL)) return PLAT_SMB_DENIED;
    OsPciWrite((UCHAR)(bdf >> 8), (UCHAR)((bdf >> 3) & 31), (UCHAR)(bdf & 7), off, value, width);
    live = ReadSlot(bdf, off, width);
    if (live != value) return PLAT_SMB_ERR;
    owner->Mode = (UCHAR)(live & 5);
    return PLAT_SMB_OK;
}

static int SmbMap(const SMB_OWNER_GRANT *grant, plat_u8 kind, void **out)
{
    SMB_OWNER *owner = FindOwner(grant->Bdf);
    SMB_APERTURE *range = &owner->Aperture[kind];
    SMB_MAPPING *map = &owner->Mapping[kind];

    if (range->Memory) {
        map->Address = MmMapIoSpace(range->Address, range->Length, MmNonCached);
    } else {
        if (range->Address.HighPart != 0 || range->Address.LowPart > 0x10000 - range->Length)
            return PLAT_SMB_DENIED;
        map->Address = (PVOID)(ULONG_PTR)range->Address.LowPart;
    }
    if (map->Address == NULL) return PLAT_SMB_ERR;
    map->Kind = kind;
    map->Owner = owner;
    *out = map;
    return PLAT_SMB_OK;
}

static int SmbUnmap(void *opaque)
{
    SMB_MAPPING *map = opaque;
    SMB_APERTURE *range = &map->Owner->Aperture[map->Kind];

    if (range->Memory) MmUnmapIoSpace(map->Address, range->Length);
    map->Owner = NULL;
    map->Address = NULL;
    return PLAT_SMB_OK;
}

static void RegisterAccess(SMB_MAPPING *map, USHORT off, UCHAR *value, BOOLEAN write)
{
    BOOLEAN indexed = (BOOLEAN)(map->Kind == PLAT_SMB_PM_INDEXED || map->Kind == PLAT_SMB_IMC);
    BOOLEAN memory = map->Owner->Aperture[map->Kind].Memory;
    ULONG saved = 0;
    PUCHAR address = map->Address;

    /* An index/data pair runs with every same-processor interrupt masked. */
    if (indexed) {
        saved = OsEnterHigh();
        if (memory) MmioWr8(address, (UCHAR)off);
        else OsOut8((ULONG)(ULONG_PTR)address, (UCHAR)off);
        off = 1;
    }
    if (memory) {
        if (write) MmioWr8(address + off, *value);
        else *value = MmioRd8(address + off);
    } else {
        ULONG port = (ULONG)(ULONG_PTR)address + off;
        if (write) OsOut8(port, *value);
        else *value = OsIn8(port);
    }
    if (indexed) OsLeaveHigh(saved);
}

static USHORT DecodeBase(SMB_OWNER *owner, const SMB_CLAIM *claim)
{
    SMB_MAPPING *pm = &owner->Mapping[claim->PmMemory ? PLAT_SMB_PM_MMIO : PLAT_SMB_PM_INDEXED];
    UCHAR lo, hi;

    if (!pm->Owner) return 0;
    RegisterAccess(pm, owner->DecodeOffset, &lo, FALSE);
    RegisterAccess(pm, (USHORT)(owner->DecodeOffset + 1), &hi, FALSE);
    return SmbFchBase(owner->DecodeOffset, lo, hi);
}

static BOOLEAN ReadPmMmioDecode(SMB_OWNER *owner, const SMB_CLAIM *claim, BOOLEAN *enabled)
{
    SMB_MAPPING *pm = &owner->Mapping[claim->PmMemory ? PLAT_SMB_PM_MMIO : PLAT_SMB_PM_INDEXED];
    BOOLEAN kerncz = (BOOLEAN)((owner->Grant.PciId >> 16) == 0x790b);
    UCHAR decode;

    if (!pm->Owner) return FALSE;
    RegisterAccess(pm, (USHORT)(kerncz ? 4 : 0x24), &decode, FALSE);
    if (decode == 0xff) return FALSE;
    *enabled = (BOOLEAN)((decode & (kerncz ? 2 : 1)) != 0);
    return TRUE;
}

static int LpcImc(const SMB_OWNER_GRANT *grant, BOOLEAN *imc);

/* The owner layer holds the PM mapping for the accepted aperture. */
static BOOLEAN FchFactsMatch(SMB_OWNER *owner, const SMB_CLAIM *claim)
{
    BOOLEAN imc, enabled;

    return (BOOLEAN)(LpcImc(&owner->Grant, &imc) == PLAT_SMB_OK && imc == claim->Imc &&
                     ReadPmMmioDecode(owner, claim, &enabled) && enabled == owner->MmioDecode &&
                     DecodeBase(owner, claim) == claim->Base);
}

static int MapLive(SMB_MAPPING *map)
{
    SMB_OWNER *owner = map->Owner;
    int r = CheckIdentity(owner);

    if (r != PLAT_SMB_OK) return r;
    if (owner->Claim.Base && !FchFactsMatch(owner, &owner->Claim))
        return SmbLost(owner);
    /* CheckIdentity matches the live host mode to the last checked write.
       The adapter requires SMBus host mode for transactions; its INUSE
       hand-off around a mode change runs in any mode. */
    if (map->Kind <= PLAT_SMB_MMIO && !(owner->Command & 1))
        return SmbLost(owner);
    return PLAT_SMB_OK;
}

static int SmbRead8(void *opaque, plat_u16 off, plat_u8 *value)
{
    SMB_MAPPING *map = opaque;
    int r = MapLive(map);

    if (r == PLAT_SMB_OK) {
        RegisterAccess(map, off, value, FALSE);
        if (map->Kind <= PLAT_SMB_MMIO &&
            (off == 0 || (off == 13 && map->Owner->Grant.Profile == SMB_OWNER_I801)) &&
            *value == 0xff) return PLAT_SMB_ERR;
    }
    return r;
}

static int SmbWrite8(void *opaque, plat_u16 off, plat_u8 value)
{
    SMB_MAPPING *map = opaque;
    int r = MapLive(map);

    if (r == PLAT_SMB_OK) RegisterAccess(map, off, &value, TRUE);
    return r;
}

/* The adapter bounds each byte wait of paced block service at 1 ms with
   this clock and with a count of stalls. The NT tick of 10 to 15.6 ms
   cannot time that; the performance counter can, at any IRQL. */
static plat_smb_us SmbNowUs(void) { return OsTimeUs(); }

/* A positive delay is a bounded stall, callable at any IRQL. Zero runs
   outside the gate and gives up the processor so an admitted paced caller
   can finish during HandBack. */
static void SmbDelayUs(plat_u16 us)
{
    if (us) OsStallUs(us);
    else OsSleepMs(1);
}

/* The paced deadline section: no interrupt, DPC or thread on this
   processor runs until SmbLeave. The gate held by the caller excludes
   withdrawal on every processor. */
static int SmbEnter(plat_u32 *saved)
{
    *saved = OsEnterHigh();
    return 1;
}

static void SmbLeave(plat_u32 saved)
{
    OsLeaveHigh(saved);
}

/* Section access to the verified IO or MMIO transaction window only. */
static plat_u8 SmbSectionRead8(void *opaque, plat_u16 off)
{
    UCHAR value;

    RegisterAccess((SMB_MAPPING *)opaque, off, &value, FALSE);
    return value;
}

static void SmbSectionWrite8(void *opaque, plat_u16 off, plat_u8 value)
{
    RegisterAccess((SMB_MAPPING *)opaque, off, &value, TRUE);
}

static int SmbPacedReady(const SMB_OWNER_GRANT *grant)
{
    (void)grant;
    return SmbContext() && OsTimeUsFine();
}

static int SmbFinish(const SMB_OWNER_GRANT *grant)
{
    UCHAR reason = FindOwner(grant->Bdf)->Unwind;

    if (reason) SmbRetain(grant, reason);
    if (reason & (SMB_RETAIN_BUSY | SMB_RETAIN_IMC)) return PLAT_SMB_BUSY;
    return reason ? PLAT_SMB_ERR : PLAT_SMB_OK;
}

const PLAT_SMB_OWNER_HOOKS PlatSmbOwner = {
    SmbLock, SmbUnlock, SmbContext, SmbClaim, SmbCurrent, SmbPciRead, SmbPciWrite,
    SmbMap, SmbUnmap, SmbRead8, SmbWrite8, SmbNowUs, SmbDelayUs, SmbPacedReady,
    SmbEnter, SmbLeave, SmbSectionRead8, SmbSectionWrite8,
    OsAlloc, OsFree, SmbFinish, SmbRetain, SmbOpenFchPciId
};

void WdmSmbUnwind(ULONG bdf, UCHAR reason)
{
    SMB_OWNER *owner;

    SmbLock();
    owner = FindOwner(bdf);
    if (owner && Live(owner)) owner->Unwind = reason;
    SmbUnlock();
}

/* Discovery runs with WdmLock held, on the image's started-function list.
   Runtime hooks use SmbGate and never acquire WdmLock. */
static WDM_EXT *FindFunction(ULONG bdf)
{
    WDM_EXT *x = NULL;

    while ((x = WdmNextActive(x)) != NULL)
        if (Controller(x)->Key == bdf && !x->Gone && !x->Sleeping) return x;
    return NULL;
}

ULONG WdmSmbIdentity(ULONG bdf)
{
    ULONG id = MAXULONG;
    SMB_OWNER *owner;

    if (!SmbContext()) return id;
    SmbLock();
    owner = FindOwner(bdf);
    if (OsGetConfig("Smbus", 1) && FindFunction(bdf) && (!owner || AdmittedFch(owner)))
        id = ReadSlot(bdf, 0, 4);
    SmbUnlock();
    return id;
}

static BOOLEAN FixedAperture(SMB_OWNER *owner, UCHAR kind, ULONG base, ULONG length,
                              BOOLEAN memory, USHORT span)
{
    SMB_APERTURE *range = &owner->Aperture[kind];
    PHYSICAL_ADDRESS raw;
    ULONG space = memory ? 0 : 1;

    raw.QuadPart = base;
    if (!HalTranslateBusAddress(PCIBus, 0, raw, &space, &range->Address) || space > 1)
        return FALSE;
    if (range->Address.QuadPart < 0 ||
        (ULONGLONG)range->Address.QuadPart > (ULONGLONG)0x7fffffffffffffffi64 - (length - 1))
        return FALSE;
    range->Memory = (BOOLEAN)(space == 0);
    range->Length = length;
    owner->Grant.Range[kind].Base = base;
    owner->Grant.Range[kind].Extent = span;
    return TRUE;
}

/* Only the pre-init image worker can stage a discovery claim. Withdraw
   detaches a preparing owner but leaves its storage to this continuation. */
static int ReportClaim(SMB_OWNER *owner, SMB_CLAIM claim)
{
    SMB_CLAIM old = owner->Claim;
    ULONG generation = owner->Grant.Generation;
    BOOLEAN accepted;
    int result = PLAT_SMB_DENIED;

    if (Reporting || owner->Device == NULL || owner->Device != FindFunction(owner->Grant.Bdf))
        return PLAT_SMB_NOT_READY;
    owner->Claim = claim;
    accepted = Report(TRUE);
    if (owner->Retained || !owner->Device || owner->Device != FindFunction(owner->Grant.Bdf) ||
        owner->Grant.Generation != generation)
        result = PLAT_SMB_NOT_READY;
    else if (accepted && SameClaim(&AcceptedFch, &claim))
        result = IdentityMatches(owner) ? PLAT_SMB_OK : PLAT_SMB_NOT_READY;
    if (result == PLAT_SMB_OK) return result;

    if (!owner->Retained) owner->Claim = old;
    KickReport();
    return result;
}

static int OpenPm(SMB_OWNER *owner, NT_SMB_BINDING *binding, UCHAR kind)
{
    SMB_CLAIM claim = {0};
    ULONG length;
    int r = PLAT_SMB_DENIED;

    claim.PmMemory = (BOOLEAN)(kind == PLAT_SMB_PM_MMIO);
    claim.Pm = claim.PmMemory ? 0xfed80300UL : 0xcd6;
    length = claim.PmMemory ? SMB_FCH_PM_MMIO_LENGTH : 2;
    SmbLock();
    if (!owner->Retained) r = ReportClaim(owner, claim);
    if (r == PLAT_SMB_OK) {
        if (FixedAperture(owner, kind, claim.Pm, length, claim.PmMemory, 256)) {
            ++owner->Grant.Generation;
            owner->Published = TRUE;
        } else {
            r = PLAT_SMB_DENIED;
        }
    }
    SmbUnlock();
    if (r == PLAT_SMB_OK)
        r = PlatSmbOpenHost(binding->Bdf, PLAT_SMB_CLAIM_WDM_TRANSLATED, &binding->Host);
    if (r == PLAT_SMB_OK)
        r = PlatSmbClaimPm(binding->Host, binding->Bdf, kind, &binding->Pm);
    return r;
}

static int ClosePm(SMB_OWNER *owner, NT_SMB_BINDING *binding)
{
    int r = PLAT_SMB_OK;

    if (binding->Host) r = PlatSmbHandBack(binding->Host);
    binding->Host = binding->Pm = 0;
    SmbLock();
    owner->Published = FALSE;
    ++owner->Grant.Generation;
    SmbUnlock();
    return r;
}

/* The KernCZ LPC fact is separate from the controller's PCI grant. The
   fixed companion function is consulted only for a bus-zero KernCZ. */
static int LpcImc(const SMB_OWNER_GRANT *grant, BOOLEAN *imc)
{
    ULONG lpc = (0x14 << 3) | 3, id, control;

    *imc = FALSE;
    if ((grant->PciId >> 16) != 0x790b) return PLAT_SMB_OK;
    if ((grant->Bdf & ~7UL) != (0x14 << 3)) return PLAT_SMB_DENIED;
    id = ReadSlot(lpc, 0, 4);
    if ((USHORT)id != (USHORT)grant->PciId ||
        (ReadSlot(lpc, 8, 4) >> 16) != 0x0601) return PLAT_SMB_DENIED;
    control = ReadSlot(lpc, 0x40, 1);
    if (control >= 0xff) return PLAT_SMB_ERR;
    *imc = (BOOLEAN)((control & 0x80) != 0);
    return PLAT_SMB_OK;
}

static int PromoteFch(SMB_OWNER *owner, NT_SMB_BINDING *binding, UCHAR *kind,
                      BOOLEAN *selectorUnavailable)
{
    SMB_OWNER_GRANT *grant = &owner->Grant;
    SMB_CLAIM claim;
    int r;

    *kind = PLAT_SMB_PM_MMIO;
    r = OpenPm(owner, binding, *kind);
    SmbLock();
    if (r == PLAT_SMB_OK) r = CheckIdentity(owner);
    /* Use the same MMIO sample to select the aperture and record
       the decode state that admission will check. */
    if (r != PLAT_SMB_OK ||
        !ReadPmMmioDecode(owner, &owner->Claim, &owner->MmioDecode) || !owner->MmioDecode) {
        SMB_CLAIM empty = {0};

        SmbUnlock();
        if (ClosePm(owner, binding) != PLAT_SMB_OK) return PLAT_SMB_NOT_READY;
        if (r == PLAT_SMB_NOT_READY) return r;
        SmbLock();
        if (!owner->Device || owner->Device->Gone || owner->Retained ||
            !SameClaim(&owner->Claim, &AcceptedFch)) {
            SmbUnlock();
            return PLAT_SMB_NOT_READY;
        }
        r = owner->Claim.Pm ? ReportClaim(owner, empty) : PLAT_SMB_OK;
        grant->Range[*kind].Extent = 0;
        SmbUnlock();
        if (r != PLAT_SMB_OK) return r;
        *kind = PLAT_SMB_PM_INDEXED;
        r = OpenPm(owner, binding, *kind);
        SmbLock();
        if (r == PLAT_SMB_OK) r = CheckIdentity(owner);
        if (r == PLAT_SMB_OK && !ReadPmMmioDecode(owner, &owner->Claim, &owner->MmioDecode)) {
            *selectorUnavailable = TRUE;
            r = PLAT_SMB_DENIED;
        }
    }
    if (r == PLAT_SMB_OK) {
        binding->Base = DecodeBase(owner, &owner->Claim);
        if (!binding->Base) r = PLAT_SMB_NO_TARGET;
    }
    SmbUnlock();
    if (ClosePm(owner, binding) != PLAT_SMB_OK) return PLAT_SMB_NOT_READY;
    if (r != PLAT_SMB_OK) return r;

    SmbLock();
    claim = owner->Claim;
    claim.Base = binding->Base;
    r = IdentityMatches(owner) ? PLAT_SMB_OK : PLAT_SMB_NOT_READY;
    if (r == PLAT_SMB_OK) r = LpcImc(grant, &claim.Imc);
    if (r == PLAT_SMB_OK) r = ReportClaim(owner, claim);
    if (r == PLAT_SMB_OK &&
        (!FixedAperture(owner, PLAT_SMB_IO, claim.Base, 32, FALSE, 32) ||
         (claim.Imc && !FixedAperture(owner, PLAT_SMB_IMC, SMB_IMC_PORT, 2, FALSE, 256))))
        r = PLAT_SMB_DENIED;
    SmbUnlock();
    binding->PmMemory = claim.PmMemory;
    return r;
}

/* Gate held, no live adapter leases. */
static BOOLEAN RetireOwner(SMB_OWNER *owner, BOOLEAN Released);

/* 'Released': PnP stop or removal, after which the function's assignment
   goes; shutdown and a failed bind keep it. */
/* Gate held. PnP releases the assignment with the function. */
static void LogRemoval(SMB_OWNER *owner)
{
    if (owner && owner->Retained && owner->Grant.Profile != SMB_OWNER_FCH &&
        !owner->RemovalLogged) {
        owner->RemovalLogged = TRUE;
        UsbLog(LOG_ERR, "smbus: retained PCI function %04x removed; its "
               "I/O range is not reserved; restart Windows to use it\n", owner->Grant.Bdf);
    }
}

static void Withdraw(WDM_EXT *x, BOOLEAN Released)
{
    SMB_DEVICE *dev = Controller(x);
    SMB_OWNER *owner = dev->Owner;
    BOOLEAN drained;

    if (!owner) {
        /* Withdrawn earlier with the image while still present: its
           state may be retained under the same key. */
        if (Released && dev->Key != INVALID_KEY) {
            SmbLock();
            LogRemoval(FindOwner(dev->Key));
            SmbUnlock();
        }
        return;
    }
    SmbLock();
    /* Live idle leases can restore their state before a normal stop.
       A gone or sleeping function cannot be touched. */
    owner->Closing = TRUE;
    drained = (BOOLEAN)PlatSmbCloseOwner(owner->Grant.Bdf);
    while (!drained) {
        SmbUnlock();
        OsSleepMs(1);
        SmbLock();
        drained = (BOOLEAN)PlatSmbCloseOwner(owner->Grant.Bdf);
    }
    owner->Published = FALSE;
    ++owner->Grant.Generation;
    dev->Owner = NULL;
    owner->Device = NULL;
    if (!owner->Preparing) RetireOwner(owner, Released);
    SmbUnlock();
}

static BOOLEAN RetireOwner(SMB_OWNER *owner, BOOLEAN Released)
{
    if (!owner->Retained && owner->Grant.Profile == SMB_OWNER_FCH && AcceptedFch.Pm) {
        owner->FchOutcome = FCH_TRANSIENT;
        KickReport();
        return TRUE;
    } else if (!owner->Retained) {
        FreeOwner(owner);
    } else {
        if (owner->ClaimWork) {
            IoFreeWorkItem(owner->ClaimWork);
            owner->ClaimWork = NULL;
        }
        if (Released) LogRemoval(owner);
    }
    return FALSE;
}

void WdmSmbGone(WDM_EXT *x)
{
    SmbLock();
    x->Gone = TRUE;
    KickReport();
    SmbUnlock();
}

/* PASSIVE_LEVEL, WdmLock held. A function whose controller state is
   retained keeps its started resources, so its tuple stays reserved. */
BOOLEAN WdmSmbHeld(WDM_EXT *x)
{
    SMB_OWNER *owner;
    BOOLEAN held;

    if (x->Role->Kind != WDM_BUS) return FALSE;
    SmbLock();
    owner = FindOwner(Controller(x)->Key);
    held = (BOOLEAN)(owner != NULL && (owner->Retained || PendingDrop(owner)));
    SmbUnlock();
    return held;
}

static SMB_OWNER *NewOwner(ULONG bdf, ULONG id, int *result)
{
    WDM_EXT *x;
    SMB_OWNER *owner;
    SMB_OWNER_GRANT *grant;
    UCHAR profile = SmbProfile(id);
    ULONG value, base;
    USHORT span = (USHORT)(profile == SMB_OWNER_PIIX4 ? 16 : 32);

    if ((x = FindFunction(bdf)) == NULL) goto rejected;
    if (profile == SMB_OWNER_FCH) {
        if (bdf >> 8) goto rejected;
        if (AcceptedFch.Pm || FchOwner()) goto rejected;
    }
    if (ReadSlot(bdf, 0, 4) != id) goto rejected;
    value = ReadSlot(bdf, 8, 1);
    if (value >= 0xff || ((USHORT)id == 0x1002 && value < 0x40)) goto rejected;
    owner = OsAlloc(sizeof(*owner));
    if (!owner) {
        *result = PLAT_SMB_NO_MEMORY;
        goto rejected;
    }
    UsbMemSet(owner, 0, sizeof(*owner));
    owner->Revision = (UCHAR)value;
    owner->DecodeOffset = (UCHAR)((id == 0x780b1022UL && value >= 0x41) ||
                         (id == 0x790b1022UL && value >= 0x49) ||
                         id == 0x790b1d94UL ? 0 : 0x2c);
    grant = &owner->Grant;
    grant->Bdf = bdf;
    grant->Generation = 1;
    grant->PciId = id;
    grant->Profile = profile;
    grant->ConfigExtent = 256;
    grant->ModeMask = (UCHAR)(profile == SMB_OWNER_I801 ? 5 : 0);
    owner->PowerOffset = SmbPowerOffset(bdf);
    if (owner->PowerOffset && (ReadSlot(bdf, owner->PowerOffset, 2) & 3)) goto discard;
    value = ReadSlot(bdf, 4, 2);
    if (value >= 0xffff || !(value & 1)) goto discard;
    owner->Command = (UCHAR)(value & 3);
    if (grant->ModeMask) {
        value = ReadSlot(bdf, 0x40, 1);
        if (value >= 0xff) goto discard;
        owner->Mode = (UCHAR)(value & 5);
    }
    if (profile != SMB_OWNER_FCH) {
        owner->Bar = ReadSlot(bdf, profile == SMB_OWNER_I801 ? 0x20 : 0x90, 4);
        base = owner->Bar & ~(ULONG)(span - 1);
        if (!base || owner->Bar > 0xffff || (owner->Bar & 3) != 1 ||
            !x->Raw || !x->Translated ||
            !TranslateWindow(x, base, span, FALSE, &owner->Aperture[PLAT_SMB_IO]))
            goto discard;
        grant->Range[PLAT_SMB_IO].Base = base;
        grant->Range[PLAT_SMB_IO].Extent = span;
        owner->Published = TRUE;
    } else {
        owner->ClaimWork = IoAllocateWorkItem(x->Nt.Self);
        if (!owner->ClaimWork) {
            *result = PLAT_SMB_NO_MEMORY;
            goto discard;
        }
    }
    owner->Device = x;
    owner->Next = Owners;
    Owners = Controller(x)->Owner = owner;
    return owner;

discard:
    OsFree(owner);
rejected:
    return NULL;
}

BOOLEAN WdmSmbPrepare(void)
{
    WDM_EXT *x = NULL;
    SMB_OWNER *owner;
    ULONG keys[SMB_OWNED_MAX], count = 0, i;

    if (!OsGetConfig("Smbus", 1)) return TRUE;
    SmbLock();
    if (PendingDrop(FchOwner())) {
        SmbUnlock();
        return FALSE;
    }
    SmbUnlock();
    while (count < SMB_OWNED_MAX && (x = WdmNextActive(x)) != NULL) {
        if (x->Role->Start == FunctionStart && Controller(x)->Key != INVALID_KEY)
            keys[count++] = Controller(x)->Key;
    }
    for (i = 0; i < count; ++i) {
        NT_SMB_BINDING binding = {0};
        PDEVICE_OBJECT device;
        ULONG bdf = keys[i], id;
        UCHAR kind;
        BOOLEAN defer, selectorUnavailable = FALSE;
        int result = PLAT_SMB_DENIED;

        if (bdf >> 8) continue;
        SmbLock();
        if (Reporting) {
            SmbUnlock();
            return FALSE;
        }
        x = FindFunction(bdf);
        if (!x || Controller(x)->FchOutcome == FCH_REFUSED_THIS_START || AcceptedFch.Pm || FchOwner()) {
            SmbUnlock();
            continue;
        }
        id = ReadSlot(bdf, 0, 4);
        owner = !FindOwner(bdf) && SmbProfile(id) == SMB_OWNER_FCH
                ? NewOwner(bdf, id, &result) : NULL;
        if (owner) owner->Preparing = TRUE;
        SmbUnlock();
        if (!owner) continue;

        /* PnP can delete the FDO while the report is outstanding. Keep
           the work-item target alive until retirement can queue it. */
        device = owner->Device->Nt.Self;
        ObReferenceObject(device);
        binding.Bdf = bdf;
        result = PromoteFch(owner, &binding, &kind, &selectorUnavailable);
        SmbLock();
        owner->Preparing = FALSE;
        defer = (BOOLEAN)(result == PLAT_SMB_NOT_READY || !owner->Device || owner->Device->Gone);
        if (result == PLAT_SMB_OK && !defer) {
            owner->FchOutcome = FCH_STAGED;
        } else {
            if (owner->Device) {
                SMB_DEVICE *dev = Controller(owner->Device);

                dev->Owner = NULL;
                dev->FchOutcome = defer ? FCH_TRANSIENT : FCH_REFUSED_THIS_START;
                if (!defer && selectorUnavailable)
                    UsbLog(LOG_ERR, "smbus: skipping PCI function %04x: "
                           "neither PM selector path is usable\n", bdf);
            }
            owner->Device = NULL;
            owner->Published = FALSE;
            if (RetireOwner(owner, FALSE)) defer = TRUE;
        }
        SmbUnlock();
        ObDereferenceObject(device);
        if (defer) return FALSE;
    }
    return TRUE;
}

/* WdmLock stays held through image initialization. */
BOOLEAN WdmSmbAdmit(void)
{
    SMB_OWNER *owner;
    WDM_EXT *x;
    BOOLEAN match = FALSE;
    void *pm;

    SmbLock();
    owner = FchOwner();
    if (!StagedFch(owner)) {
        SmbUnlock();
        return TRUE;
    }

    x = owner->Device;
    if (x && !x->Gone && !x->Sleeping && x == FindFunction(owner->Grant.Bdf) &&
        IdentityMatches(owner) && SameClaim(&owner->Claim, &AcceptedFch) &&
        SmbMap(&owner->Grant, (UCHAR)(owner->Claim.PmMemory ? PLAT_SMB_PM_MMIO : PLAT_SMB_PM_INDEXED),
               &pm) == PLAT_SMB_OK) {
        match = FchFactsMatch(owner, &owner->Claim);
        SmbUnmap(pm);
    }
    if (match) {
        Controller(x)->AdmissionFailures = 0;
        owner->FchOutcome = FCH_ADMITTED;
    } else {
        if (x) {
            SMB_DEVICE *dev = Controller(x);

            dev->Owner = NULL;
            dev->FchOutcome = ++dev->AdmissionFailures >= 2 ?
                              FCH_REFUSED_THIS_START : FCH_TRANSIENT;
        }
        owner->Device = NULL;
        RetireOwner(owner, FALSE);
    }
    SmbUnlock();
    return match;
}

int WdmSmbBind(ULONG bdf, ULONG id, NT_SMB_BINDING *binding)
{
    WDM_EXT *x;
    SMB_OWNER *owner;
    SMB_OWNER_GRANT *grant;
    UCHAR profile = SmbProfile(id), kind = PLAT_SMB_PM_INDEXED;
    USHORT span;
    ULONG value;
    int r = PLAT_SMB_DENIED;

    UsbMemSet(binding, 0, sizeof(*binding));
    if (!SmbContext() || !OsGetConfig("Smbus", 1)) return PLAT_SMB_NOT_READY;
    if (!profile) return PLAT_SMB_UNSUPPORTED;
    SmbLock();
    owner = FindOwner(bdf);
    if (owner != NULL && owner->Retained) {
        r = PLAT_SMB_NOT_READY;
        goto rejected;
    }
    if (profile == SMB_OWNER_FCH) {
        if (!AdmittedFch(owner) || !owner->Device ||
            owner->Device != FindFunction(bdf) || owner->Grant.PciId != id ||
            !IdentityMatches(owner)) {
            r = PLAT_SMB_NOT_READY;
            goto rejected;
        }
        owner->Published = TRUE;
        binding->PmMemory = owner->Claim.PmMemory;
        kind = binding->PmMemory ? PLAT_SMB_PM_MMIO : PLAT_SMB_PM_INDEXED;
    } else {
        if (owner || !(owner = NewOwner(bdf, id, &r))) goto rejected;
    }
    x = owner->Device;
    grant = &owner->Grant;
    binding->Bdf = bdf;
    binding->Revision = owner->Revision;
    binding->Base = (USHORT)grant->Range[PLAT_SMB_IO].Base;
    span = grant->Range[PLAT_SMB_IO].Extent;
    SmbUnlock();

    r = PlatSmbOpenHost(bdf, PLAT_SMB_CLAIM_WDM_TRANSLATED, &binding->Host);
    if (r == PLAT_SMB_OK && grant->ModeMask) {
        r = PlatSmbPciRead(binding->Host, bdf, 0x40, 1, &value);
        if (r == PLAT_SMB_OK && (value & 5) != 1)
            r = PlatSmbPciWrite(binding->Host, bdf, 0x40, 1, (value & ~5UL) | 1);
    }
    if (r == PLAT_SMB_OK && profile == SMB_OWNER_FCH)
        r = PlatSmbClaimPm(binding->Host, bdf, kind, &binding->Pm);
    if (r == PLAT_SMB_OK)
        r = PlatSmbClaimWindow(binding->Host, bdf, PLAT_SMB_IO, binding->Base, span, &binding->Registers);
    if (r == PLAT_SMB_OK && owner->Claim.Imc)
        r = PlatSmbClaimImc(binding->Host, bdf, &binding->Imc);
    if (r == PLAT_SMB_OK) return r;

    Withdraw(x, FALSE);
    UsbMemSet(binding, 0, sizeof(*binding));
    return r;

rejected:
    SmbUnlock();
    return r;
}

static void SmbReleaseCtrl(SMB_DEVICE *Dev)
{
    const USB_KEY_EVENT release = { 0x1D, KEY_BREAK };

    if (Dev->Keyboard != NULL)
        NtInputPortPinch(Dev->Keyboard, &release);
}

static void FunctionStop(WDM_EXT *X)
{
    SMB_DEVICE *dev = Controller(X);

    SmbReleaseCtrl(dev);
    /* WdmLock excludes the worker while buffered requests are collected.
       Preserve the live grant for port, semaphore and IMC hand-back. */
    if (dev->Host != NULL && !X->Gone && !X->Sleeping)
        SmbusSuspendHost(dev->Host);
    Withdraw(X, TRUE);
    if (dev->Host != NULL) SmbusAbandon(dev->Host);
    dev->Key = INVALID_KEY;
    dev->Host = NULL;
}

static void FunctionSuspend(WDM_EXT *X)
{
    SMB_DEVICE *dev = Controller(X);

    SmbReleaseCtrl(dev);
    if (dev->Host != NULL) SmbusSuspendHost(dev->Host);
    SmbLock();
    if (dev->Owner != NULL) dev->Owner->Asleep = TRUE;
    SmbUnlock();
}

static void FunctionResume(WDM_EXT *X)
{
    SMB_DEVICE *dev = Controller(X);

    SmbLock();
    if (dev->Owner != NULL) dev->Owner->Asleep = FALSE;
    SmbUnlock();
    if (dev->Host != NULL) SmbusResumeHost(dev->Host);
}

static WDM_EXT *SmbPortParent(WDM_EXT *X)
{
    WDM_EXT *pdo;

    if (X->Pdo->DriverObject != X->Nt.Self->DriverObject) return NULL;
    pdo = (WDM_EXT *)X->Pdo->DeviceExtension;
    return pdo->Nt.Kind == WDM_CHILD_PDO ? pdo->Parent : NULL;
}

static PDEVICE_OBJECT *SmbPortSlot(WDM_EXT *Parent, WDM_EXT *Port)
{
    SMB_DEVICE *dev = Controller(Parent);

    return Port->Nt.Kind == EXT_KBD ? &dev->Keyboard : &dev->Mouse;
}

static NTSTATUS SmbPortStart(WDM_EXT *X)
{
    WDM_EXT *parent = SmbPortParent(X);

    if (parent == NULL || parent->Gone || !parent->Active)
        return STATUS_NO_SUCH_DEVICE;
    *SmbPortSlot(parent, X) = X->Nt.Self;
    return STATUS_SUCCESS;
}

static void SmbPortStop(WDM_EXT *X)
{
    WDM_EXT *parent = SmbPortParent(X);

    if (parent != NULL && *SmbPortSlot(parent, X) == X->Nt.Self) {
        /* The host disconnects a removed keyboard after stopping its role. */
        if (X->Nt.Kind != EXT_KBD || !X->Gone)
            SmbReleaseCtrl(Controller(parent));
        *SmbPortSlot(parent, X) = NULL;
    }
}

static SMB_DEVICE *FindSmbPad(void *Host)
{
    WDM_EXT *x = NULL;

    while ((x = WdmNextActive(x)) != NULL) {
        SMB_DEVICE *dev = Controller(x);
        if (dev->Host == Host) return dev;
    }
    return NULL;
}

#ifdef RDC_NT_STATUS
#include "rdchstat.h"
#include "rdchreload.h"
#include "rdchctl_nt.h"

ULONG SmbStatusRows(struct rdch_st_row *Rows, ULONG Max);
ULONG SmbLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now);
BOOLEAN SmbStickHeld(void);

/* The engines read again by themselves (rdchsetrd.h). */
void NtReload(struct rdch_reload *R)
{
    if (!(R->took & RDCH_RL_G_STICK)) return;
    WdmLock();
    if (SmbStickHeld()) R->flags |= RDCH_RL_F_LATER;
    WdmUnlock();
}

ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    ULONG count;

    WdmLock();
    count = SmbLiveRows(Rows, Max, OsTimeMs());
    WdmUnlock();
    return count;
}

BOOLEAN WdmSmbPadRouted(void *Host)
{
    SMB_DEVICE *dev = FindSmbPad(Host);

    return (BOOLEAN)(dev != NULL && dev->Mouse != NULL);
}

ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count;

    WdmLock();
    count = SmbStatusRows(Rows, Max);
    WdmUnlock();
    return NtStatusAppendRefusal(Rows, Max, count);
}
#endif

void WdmSmbMouse(void *Host, const USB_MOUSE_EVENT *Event)
{
    SMB_DEVICE *dev = FindSmbPad(Host);

    if (dev != NULL && dev->Mouse != NULL) NtInputPortMouse(dev->Mouse, Event);
}

void WdmSmbPinchWheel(void *Host, SHORT Detents)
{
    SMB_DEVICE *dev = FindSmbPad(Host);

    if (dev != NULL && dev->Mouse != NULL) NtInputPortZoom(dev->Mouse, Detents);
}

BOOLEAN WdmSmbPinch(void *Host, const USB_KEY_EVENT *Event)
{
    SMB_DEVICE *dev = FindSmbPad(Host);

    if (dev == NULL || (dev->Mouse == NULL && (Event == NULL || Event->Flags != KEY_BREAK)))
        return FALSE;
    return NtInputPortPinch(dev->Keyboard, Event);
}

static void Init(PDRIVER_OBJECT Drv)
{
    WDM_EXT *x = NULL;
    ULONG owned[SMB_OWNED_MAX], count = 0;
    int i;
    BOOLEAN mouse;

    RdcApplyLevel();
    mouse = (BOOLEAN)!OsGetConfig("DisableMouse", 0);
    EnableSmbPinch = (BOOLEAN)(RdcGetConfig(RDC_SET_TouchpadPinch, RDC_SET_TouchpadPinch_DEFAULT) != 0);

    (void)Drv;
    NtInputRegisterOps(&InputOps);
    while ((x = WdmNextActive(x)) != NULL) {
        SMB_DEVICE *dev = Controller(x);

        if (dev->Key == INVALID_KEY || OsGetConfig("Smbus", 1) == 0) continue;
        if (count < SMB_OWNED_MAX)
            owned[count++] = dev->Key;
        else
            UsbLog(LOG_INFO, "smbus: ownership list full, skipping PCI function %04x\n", dev->Key);
    }
    SmbusSetOwned(owned, count);
    SmbusInit();

    while ((x = WdmNextActive(x)) != NULL) {
        SMB_DEVICE *dev = Controller(x);

        /* Host allocation can fail before the probe consumes an admitted claim. */
        if (AdmittedFch(dev->Owner)) Withdraw(x, FALSE);
        for (i = 0; i < SmbHostCount; i++) {
            SMB_HOST *host = SmbHostGet(i);
            PDEVICE_OBJECT child;

            if (SmbHostKey(host) != dev->Key) continue;
            dev->Host = host;
            if (mouse && !NT_SUCCESS(WdmCreateChild(x, MouseId, FILE_DEVICE_MOUSE, &child)))
                UsbLog(LOG_ERR, "smbus: could not create Mouse child for %04x\n", dev->Key);
            if (mouse && EnableSmbPinch &&
                !NT_SUCCESS(WdmCreateChild(x, SmbKeyboardId, FILE_DEVICE_KEYBOARD, &child)))
                UsbLog(LOG_ERR, "smbus: could not create Keyboard child for %04x\n", dev->Key);
            break;
        }
    }
}

static void Service(BOOLEAN Boot)
{
    WDM_EXT *x = NULL;

    (void)Boot;
    if (EnableSmbPinch)
        while ((x = WdmNextActive(x)) != NULL)
            NtInputRetryPinchBreak(Controller(x)->Keyboard);
    HidService();
    UsbPollWantMs = 0;
    SmbusService();
}

static void SmbSuspend(void)
{
    WDM_EXT *x = NULL;

    while ((x = WdmNextActive(x)) != NULL)
        SmbReleaseCtrl(Controller(x));
}

static void Shutdown(void)
{
    WDM_EXT *x = NULL;

    while ((x = WdmNextActive(x)) != NULL) {
        SMB_DEVICE *dev = Controller(x);

        SmbReleaseCtrl(dev);
        if (dev->Host != NULL && !x->Gone && !x->Sleeping)
            SmbusSuspendHost(dev->Host);
        /* A removed function's assignment goes; the others keep theirs. */
        Withdraw(x, x->Gone);
    }
    SmbusAbandon(NULL);
    while ((x = WdmNextActive(x)) != NULL) Controller(x)->Host = NULL;
}

#define WIDE_LITERAL_(Text) L##Text
#define WIDE_LITERAL(Text) WIDE_LITERAL_(Text)
#define SMB_ROLE(Id) { Id, WDM_BUS, sizeof(SMB_DEVICE), NULL, FunctionStart, \
                       FunctionStop, FunctionSuspend, FunctionResume, NULL },
#define SMB_FCH(Vendor, Device) SMB_ROLE(L"PCI\\VEN_" WIDE_LITERAL(#Vendor) L"&DEV_" WIDE_LITERAL(#Device))
#define SMB_INTEL(Device) SMB_FCH(8086, Device)
const WDM_ROLE WdmRoles[] = {
    SMB_ROLE(L"PCI\\CC_0C05")
    SMB_INTEL(7113)
#include "smbpci.h"
    { MouseId, WDM_INPUT_PORT, sizeof(RDC_MOUSE_ROUTE), NULL, SmbPortStart, SmbPortStop, NULL, NULL, NULL },
    { SmbKeyboardId, WDM_INPUT_PORT, RDC_PINCH_EXTENSION_BYTES, NULL,
      SmbPortStart, SmbPortStop, NULL, NULL, NULL },
    { NULL }
};
#undef SMB_INTEL
#undef SMB_FCH
#undef SMB_ROLE
#undef WIDE_LITERAL
#undef WIDE_LITERAL_

const WCHAR *const WdmEnumerators[] = { L"PCI", NULL };

static BOOLEAN PollInput(void)
{
    HidTick();
    return SmbusPadAttached();
}

const PLAT_IMAGE PlatImage = {
    PLAT_IMAGE_NAME, PLAT_FILE_VERSION_STRING, PLAT_SERVICE_NAME, NULL, NULL,
    Init, Service, PollInput, SmbSuspend, NULL, Shutdown, NtInputIoctl, NULL
};

