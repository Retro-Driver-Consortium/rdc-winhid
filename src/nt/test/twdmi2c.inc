/* Real I2C and HID WDM roles, with counted firmware and hardware calls. */
#define PLAT_I2C_WDM
#define PLAT_HIDI_WDM
#include "wdmi2c.h"
#include "aml.h"
#undef MmMapIoSpace
#undef MmUnmapIoSpace
#define MmMapIoSpace FakeI2cMap
#define MmUnmapIoSpace FakeI2cUnmap
#define IoAllocateIrp FakeI2cAllocateIrp
#define IoFreeIrp FakeI2cFreeIrp
#define RtlCompareMemory FakeCompareMemory

static ULONG I2cMaps, I2cUnmaps, AssignedCalls, BusRefs, BusDrops, QueryCalls, ConnectCalls;
static ULONG ControllerStops, ControllerSleeps, ControllerWakes, HidSleeps, HidWakes, HidDrops;
static ULONG TestBar;
static BOOLEAN BusAvailable, ProbeReady, ProbeDeclined, BadBusVersion;
static UCHAR I2cMmio[0x1000];
static PDEVICE_OBJECT KeyboardOutput;

static PVOID FakeI2cMap(PHYSICAL_ADDRESS Address, SIZE_T Bytes, MEMORY_CACHING_TYPE Type)
{
    (void)Type;
    Check(Address.QuadPart == 0xC1000000 && Bytes == sizeof(I2cMmio), "I2C maps translated START address");
    I2cMaps++;
    return I2cMmio;
}

static VOID FakeI2cUnmap(PVOID Address, SIZE_T Bytes)
{
    Check(Address == I2cMmio && Bytes == sizeof(I2cMmio), "I2C frees its mapped START window");
    I2cUnmaps++;
}

static PIRP FakeI2cAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota)
{
    PIRP irp = calloc(1, sizeof(IRP) + StackSize * sizeof(IO_STACK_LOCATION));

    (void)ChargeQuota;
    irp->Tail.Overlay.CurrentStackLocation = (PIO_STACK_LOCATION)(irp + 1) + StackSize;
    irp->CurrentLocation = (CCHAR)(StackSize + 1);
    return irp;
}

static VOID FakeI2cFreeIrp(PIRP Irp) { free(Irp); }
static SIZE_T FakeCompareMemory(const VOID *A, const VOID *B, SIZE_T Size)
{ return memcmp(A, B, Size) == 0 ? Size : 0; }

#define PlatImage I2cImage
#define WdmRoles I2cRoles
#define WdmEnumerators I2cEnumerators
#define UsbPollWantMs I2cRolePoll
#define Init I2cRoleInit
#define Service I2cRoleService
#define Shutdown I2cRoleShutdown
#include "../wdm/wdmi2c.c"
#undef Shutdown
#undef Service
#undef Init
#undef UsbPollWantMs
#undef WdmEnumerators
#undef WdmRoles
#undef PlatImage

#define PlatImage HidiImage
#define WdmRoles HidiRoles
#define WdmEnumerators HidiEnumerators
#define InputOps HidiOps
#define MouseId HidiMouseId
#define Init HidiRoleInit
#define Service HidiRoleService
#define Shutdown HidiRoleShutdown
#define PollInput HidiRolePoll
BOOLEAN I2cHidEnabled(void) { return TRUE; }

#include "wdmhidi.c"
#undef PollInput
#undef Shutdown
#undef Service
#undef Init
#undef MouseId
#undef InputOps
#undef WdmEnumerators
#undef WdmRoles
#undef PlatImage

static void FakeBusRef(void) { BusRefs++; }
static void FakeBusDrop(void) { BusDrops++; }
static int FakeBusInventory(int *Controllers, int *Candidates, BOOLEAN *Fallback)
{
    *Controllers = 1;
    *Candidates = 2;
    *Fallback = FALSE;
    return I2C_OK;
}
const I2C_BUS I2cControllerBus = { sizeof(I2C_BUS), I2C_BUS_VERSION,
                                   FakeBusRef, FakeBusDrop, FakeBusInventory };

BOOLEAN I2cBusValid(const I2C_BUS *Table, ULONG Returned)
{ return (BOOLEAN)(Returned >= sizeof(*Table) && Table->Version == I2C_BUS_VERSION); }
#define I2cBusValid RealI2cBusValid
#include "../i2c/nt/i2copen.c"
#undef I2cBusValid

BOOLEAN I2cPciMatch(ULONG Id, ULONG Class) { (void)Id; (void)Class; return FALSE; }
ULONG OsPciRead(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Off, int Size)
{
    if (UseSmb) return FixtureSmbPci(Bus, Dev, Fn, Off, Size);
    return Off == 0x10 ? TestBar : MAXULONG;
}
void I2cPciInventoryBegin(void) {}
void I2cPciRemember(UCHAR Bus, UCHAR Dev, UCHAR Fn) { (void)Bus; (void)Dev; (void)Fn; }
static BOOLEAN LoadAcpi, AcpiLookupFails, AcpiPresent;
static ULONG AcpiLookups;
static DRIVER_OBJECT AcpiDriver;

PDRIVER_OBJECT NtRefDriver(const WCHAR *Name, BOOLEAN *Absent)
{
    if (!wcscmp(Name, L"\\Driver\\platnt")) {
        if (!PlatNtLoaded) return NULL;
        References++;
        return &SkewDriver;
    }
    Check(!wcscmp(Name, L"\\Driver\\ACPI"), "I2C checks for the ACPI driver object");
    AcpiLookups++;
    *Absent = (BOOLEAN)(!AcpiLookupFails && !LoadAcpi);
    if (AcpiLookupFails || !LoadAcpi) return NULL;
    References++;
    return &AcpiDriver;
}
void I2cControllerSetAcpiPresent(BOOLEAN Present) { AcpiPresent = Present; }
void AcpiShutdown(void) {}
void I2cControllerInit(void) {}
void I2cControllerService(void) {}
void I2cControllerShutdown(void) { GpioCloseAll(); }

#define GPIO_SINGLE 0xC3000000UL
#define GPIO_COMM0  0xC3100000UL
#define GPIO_COMM1  0xC3110000UL
static ULONG GpioRefused, GpioReports, GpioConflicts, GpioRanges, GpioMaps, GpioUnmaps;
static ULONG GpioAccepted[3], GpioPages[2][0x1000 / sizeof(ULONG)];

NTSTATUS NTAPI IoReportResourceUsage(PUNICODE_STRING Class, PDRIVER_OBJECT Drv,
    PCM_RESOURCE_LIST List, ULONG Bytes, PDEVICE_OBJECT Dev, PCM_RESOURCE_LIST DevList,
    ULONG DevBytes, BOOLEAN Override, PBOOLEAN Conflict)
{
    PCM_FULL_RESOURCE_DESCRIPTOR full = List->List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR range = full->PartialResourceList.PartialDescriptors;
    ULONG i, count = List->Count ? full->PartialResourceList.Count : 0;

    (void)Class;
    (void)Bytes;
    (void)Dev;
    (void)DevList;
    (void)DevBytes;
    if (Drv != &DriverObject || Override || count > 3) return STATUS_INVALID_PARAMETER;
    GpioReports++;
    *Conflict = FALSE;
    for (i = 0; i < count; i++) {
        if (range[i].u.Memory.Start.LowPart == GpioRefused) {
            *Conflict = TRUE;
            GpioConflicts++;
            return STATUS_SUCCESS;
        }
    }
    GpioRanges = count;
    for (i = 0; i < count; i++) GpioAccepted[i] = range[i].u.Memory.Start.LowPart;
    return STATUS_SUCCESS;
}

BOOLEAN AmlGpioController(const char *Name, char *Hid, ULONG Size, ULONG *Uid, AML_CRS *Crs)
{
    BOOLEAN multi = (BOOLEAN)(strcmp(Name, "GPO1") == 0);

    (void)Size;
    memset(Crs, 0, sizeof(*Crs));
    strcpy(Hid, multi ? "INT34BB" : "AMDI0030");
    *Uid = 0;
    Crs->NMem = multi ? 2 : 1;
    Crs->MemBase[0] = multi ? GPIO_COMM0 : GPIO_SINGLE;
    Crs->MemBase[1] = GPIO_COMM1;
    Crs->MemLen[0] = Crs->MemLen[1] = sizeof(GpioPages[0]);
    return TRUE;
}
BOOLEAN AmlGlobalInt(const char *Name, ULONGLONG *Value)
{ (void)Name; (void)Value; return FALSE; }
BOOLEAN I2cAllowAmlMemory(const void *Context, ULONGLONG Base, ULONGLONG Length)
{ (void)Context; (void)Base; (void)Length; return TRUE; }
BOOLEAN AmlAllowMemory(ULONGLONG Base, ULONGLONG Length, AML_MEMORY_RANGE Allow)
{ return Allow(NULL, Base, Length); }
void *OsMapMmio(UCHAR Bus, ULONG Base, ULONG Length)
{
    ULONG i;

    (void)Bus;
    for (i = 0; i < GpioRanges && GpioAccepted[i] != Base; i++) {}
    Check(i < GpioRanges && Length == sizeof(GpioPages[0]), "GPIO maps only a claimed window");
    GpioMaps++;
    return GpioPages[Base == GPIO_SINGLE ? 0 : 1];
}
void OsUnmapMmio(void *Address, ULONG Length)
{
    Check((Address == GpioPages[0] || Address == GpioPages[1]) &&
           Length == sizeof(GpioPages[0]), "GPIO unmaps the exact window");
    GpioUnmaps++;
}
void OsPciWrite(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Off, ULONG Value, int Size)
{
    (void)Bus; (void)Dev; (void)Fn; (void)Off; (void)Value; (void)Size;
    if (UseSmb) {
        SmbHardware++;
        Check(Off == 0x40 && Size == 1, "only byte-wide HOSTC writes reach PCI");
    } else {
        Check(FALSE, "WDM GPIO leaves PCI configuration alone");
    }
}
void UsbMemSet(void *Dest, int Value, ULONG Length) { memset(Dest, Value, Length); }
void UsbMemCpy(void *Dest, const void *Source, ULONG Length) { memcpy(Dest, Source, Length); }
int UsbMemCmp(const void *A, const void *B, ULONG Length) { return memcmp(A, B, Length); }

static void CheckGpioClaims(void)
{
    GPIO_PIN pin;
    ULONG reports;

    Setup(WDM_BUS);
    PlatClaimSetDriver(&DriverObject);
    GpioSetClaim(PlatClaimGpioWindow);
    GpioRefused = GPIO_SINGLE;
    Check(!GpioResolvePin("GPO0", 0, &pin) && GpioGet(&pin) == -1 && !GpioMaps &&
          !GpioRanges && !PlatClaimGpioCount() && GpioConflicts == 1 && GpioReports == 2,
          "refused GPIO window leaves the pin unresolved for polling and restores the claim list");
    GpioRefused = 0;
    Check(GpioResolvePin("GPO0", 0, &pin) && GpioMaps == 1 && GpioRanges == 1 &&
          GpioAccepted[0] == GPIO_SINGLE, "a later GPIO open can claim and map the released window");

    GpioRefused = GPIO_COMM1;
    GpioPages[1][0x0C / sizeof(ULONG)] = 0x100;
    reports = GpioReports;
    Check(!GpioResolvePin("GPO1", 0, &pin) && GpioGet(&pin) == -1 &&
          GpioMaps == 2 && GpioUnmaps == 1 && GpioRanges == 1 &&
          GpioAccepted[0] == GPIO_SINGLE && PlatClaimGpioCount() == 1 &&
          GpioConflicts == 2 && GpioReports == reports + 4,
          "refused second community unmaps and releases the first while preserving earlier controllers");
    I2cRoleShutdown();
    Check(GpioMaps == GpioUnmaps && !GpioRanges && !PlatClaimGpioCount(),
          "I2C shutdown releases all GPIO windows and mappings");
}

int I2cControllerAssign(ULONGLONG RawBase, UCHAR *Registers, ULONG Length,
                        ULONG PciKey, USHORT Device, UCHAR Kind, ULONG Clock)
{
    (void)Device;
    Check(RawBase == 0xC0000000 && Registers == I2cMmio && Length == sizeof(I2cMmio) &&
          PciKey == MAXULONG && Kind == 2 && Clock == 100,
          "DesignWare receives the assigned raw base, mapping and ACPI timing");
    AssignedCalls++;
    return 0;
}

BOOLEAN I2cControllerChild(int ControllerIndex, int Candidate, UCHAR *Address)
{
    if (ControllerIndex != 0 || Candidate != 1) return FALSE;
    *Address = 0x2C;
    return TRUE;
}

BOOLEAN I2cControllerProtocolChild(int ControllerIndex, int Index, UCHAR *Address, UCHAR *Family)
{
    (void)ControllerIndex; (void)Index; (void)Address; (void)Family;
    return FALSE;
}

void I2cControllerDeviceOff(int Index, BOOLEAN PowerDown)
{
    Check(Index == 0, "I2C power uses the controller's own index");
    if (PowerDown) {
        Check(!LowerD3, "I2C controller sleeps before forwarding D3");
        ControllerSleeps++;
    } else ControllerStops++;
}
void I2cControllerDeviceOn(int Index)
{
    Check(Index == 0 && LowerD0, "I2C controller wakes after lower D0");
    ControllerWakes++;
}

int I2cHidConnect(const I2C_BUS *Interface, int Index, int Candidate, void *Context)
{
    (void)Context;
    Check(Interface->Version == I2C_BUS_VERSION && Index == 0 && Candidate == 1,
          "HID starts only the routed target");
    ConnectCalls++;
    return ProbeDeclined ? I2C_DENIED : ProbeReady ? I2C_OK : I2C_NOT_READY;
}
static BOOLEAN PadWithoutKeyboard;
BOOLEAN I2cHidHasPad(void *Context)
{ (void)Context; return PadWithoutKeyboard; }
void I2cHidCapabilities(void *Context, BOOLEAN *Keyboard, BOOLEAN *Mouse)
{ (void)Context; *Keyboard = !PadWithoutKeyboard; *Mouse = TRUE; }
void I2cHidService(void) {}
void I2cHidDeviceSleep(void *Context)
{ (void)Context; Check(!LowerD3, "HID device sleeps before forwarding D3"); HidSleeps++; }
void I2cHidDeviceWake(void *Context)
{ (void)Context; Check(LowerD0, "HID device wakes after lower D0"); HidWakes++; }
void I2cHidDisconnect(void *Context, BOOLEAN PowerDown)
{ (void)Context; Check(PowerDown == HidShutdownTest, "HID shutdown alone makes power calls during teardown"); HidDrops++; }
void HidSetLeds(ULONG Indicators) { (void)Indicators; }
void HidSetTypematic(ULONG Delay, ULONG Rate) { (void)Delay; (void)Rate; }
void NtInputPortKbd(PDEVICE_OBJECT Dev, const USB_KEY_EVENT *Events, ULONG Count)
{ (void)Events; (void)Count; KeyboardOutput = Dev; }

static NTSTATUS FakeProviderQuery(PIRP Irp, PIO_STACK_LOCATION Next)
{
    PLAT_I2C_INTERFACE *result = (PLAT_I2C_INTERFACE *)Next->Parameters.QueryInterface.Interface;

    QueryCalls++;
    Check(Next->MinorFunction == IRP_MN_QUERY_INTERFACE && Irp->RequestorMode == KernelMode &&
          !memcmp(Next->Parameters.QueryInterface.InterfaceType, &PlatI2cInterfaceId, sizeof(GUID)),
          "HID sends a kernel PnP interface query");
    if (!BusAvailable) return STATUS_DEVICE_NOT_READY;
    result->Header.Size = sizeof(*result);
    result->Header.Version = PLAT_I2C_PNP_VERSION;
    result->Header.Context = NULL;
    result->Header.InterfaceReference = InterfaceReference;
    result->Header.InterfaceDereference = InterfaceDereference;
    result->Controller = 0;
    result->Candidate = 1;
    result->Bus = I2cControllerBus;
    if (BadBusVersion) result->Bus.Version++;
    InterfaceReference(NULL);
    return STATUS_SUCCESS;
}

static ULONG I2cRelations(PDEVICE_OBJECT Parent, PDEVICE_OBJECT *Children, ULONG Capacity)
{
    IRP irp;
    IO_STACK_LOCATION stack[3];
    PDEVICE_RELATIONS rel;
    ULONG i, count;

    ChildIrp(&irp, stack, IRP_MN_QUERY_DEVICE_RELATIONS);
    stack[1].Parameters.QueryDeviceRelations.Type = BusRelations;
    if (!NT_SUCCESS(Dispatch[IRP_MJ_PNP](Parent, &irp))) return 0;
    rel = (PDEVICE_RELATIONS)irp.IoStatus.Information;
    count = rel->Count;
    for (i = 0; i < count; i++) {
        if (i < Capacity) Children[i] = rel->Objects[i];
        FakeDeref(rel->Objects[i]);
    }
    FakeFree(rel);
    return count;
}

static void CheckI2cStart(BOOLEAN Shutdown, BOOLEAN Asleep, BOOLEAN Gone)
{
    DEVICE_OBJECT pdo = { 0 };
    PDEVICE_OBJECT parent, child;
    WDM_EXT *ctrl;
    CM_RESOURCE_LIST resources = { 0 }, trans;
    I2C_DEVICE fixture = { 0 };
    PCM_PARTIAL_RESOURCE_DESCRIPTOR range = resources.List[0].PartialResourceList.PartialDescriptors;
    IRP irp;
    IO_STACK_LOCATION stack[3];
    PLAT_I2C_INTERFACE table;
    ULONG before, stops = ControllerStops, lookups = AcpiLookups;

    LoadAcpi = (BOOLEAN)!Shutdown;
    AcpiLookupFails = Gone;
    I2cMaps = I2cUnmaps = AssignedCalls = BusRefs = BusDrops = 0;
    ControllerSleeps = ControllerWakes = 0;
    Setup(WDM_BUS);
    UseI2c = TRUE;
    ImageRoles = I2cRoles;
    SelectedImage = &I2cImage;
    Inventory = 1;
    Check(NT_SUCCESS(DriverEntry(&DriverObject, NULL)) && ControlDevice == NULL,
          "WDM I2C needs no named control device");
    Check(WdmFindRole(L"ACPI\\AMDI0510\0", sizeof(L"ACPI\\AMDI0510\0")) != NULL &&
          WdmFindRole(L"ACPI\\AMDI0019\0", sizeof(L"ACPI\\AMDI0019\0")) == NULL &&
          WdmFindRole(L"PCI\\VEN_8086&CC_0C80\0", sizeof(L"PCI\\VEN_8086&CC_0C80\0")) == NULL &&
          WdmFindRole(L"PCI\\VEN_1022&CC_0C80\0", sizeof(L"PCI\\VEN_1022&CC_0C80\0")) == NULL,
          "I2C uses legacy models and excludes the shared PSP and foreign PCI class matches");
    parent = Add(&pdo);
    ctrl = (WDM_EXT *)parent->DeviceExtension;
    Check(!NT_SUCCESS(Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL)) && I2cMaps == 0,
          "I2C rejects missing raw and translated resources");
    resources.Count = resources.List[0].PartialResourceList.Count = 1;
    range->Type = CmResourceTypeMemory;
    range->u.Memory.Start.QuadPart = 0xC0000000;
    range->u.Memory.Length = sizeof(I2cMmio);
    trans = resources;
    trans.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart = 0xC1000000;
    ctrl->Raw = &resources;
    ctrl->Translated = &trans;
    TestBar = 0xC0001000;
    Check(!AssignedWindow(ctrl, &fixture) && I2cMaps == 0, "I2C rejects a PCI range outside BAR 0");
    fixture.PciKey = MAXULONG;
    range->u.Memory.Length = trans.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Length = 0x80;
    Check(!AssignedWindow(ctrl, &fixture) && I2cMaps == 0, "I2C rejects an undersized resource");
    range->u.Memory.Length = trans.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Length = sizeof(I2cMmio);
    trans.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart = 0x1C1000000;
    Check(!AssignedWindow(ctrl, &fixture) && I2cMaps == 0, "x86 I2C rejects a translated resource above 4 GB");
    ctrl->Raw = ctrl->Translated = NULL;
    Check(NT_SUCCESS(Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, &resources)) &&
          I2cMaps == 1 && AssignedCalls == 0, "I2C maps START resources and waits for the barrier");
    Service(Now);
    if (I2cRelations(parent, &child, 1) != 1) {
        Check(FALSE, "I2C publishes exactly one routed HID child");
        return;
    }
    Check(AssignedCalls == 1 && References == 1, "I2C child holds a reference on its parent");
    Check(AcpiLookups == lookups + 1 && AcpiPresent == (LoadAcpi || AcpiLookupFails),
          "I2C permits private controller power only after confirming ACPI is absent");
    ChildIrp(&irp, stack, IRP_MN_QUERY_ID);
    stack[1].Parameters.QueryId.IdType = BusQueryInstanceID;
    Check(NT_SUCCESS(Dispatch[IRP_MJ_PNP](child, &irp)) && irp.IoStatus.Information &&
          !wcscmp((PCWSTR)irp.IoStatus.Information, L"HID&0000002C"), "I2C child instance uses its firmware address");
    FakeFree((PVOID)irp.IoStatus.Information);

    ChildIrp(&irp, stack, IRP_MN_QUERY_INTERFACE);
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    stack[1].Parameters.QueryInterface.InterfaceType = &PlatI2cInterfaceId;
    stack[1].Parameters.QueryInterface.Size = sizeof(table);
    stack[1].Parameters.QueryInterface.Version = PLAT_I2C_PNP_VERSION;
    stack[1].Parameters.QueryInterface.Interface = &table.Header;
    irp.RequestorMode = UserMode;
    Check(!NT_SUCCESS(Dispatch[IRP_MJ_PNP](child, &irp)) && BusRefs == 0,
          "I2C rejects a user-mode interface query");
    irp.RequestorMode = KernelMode;
    stack[1].Parameters.QueryInterface.Size--;
    Check(Dispatch[IRP_MJ_PNP](child, &irp) == STATUS_INVALID_PARAMETER && BusRefs == 0,
          "I2C rejects a short interface before taking a reference");
    stack[1].Parameters.QueryInterface.Size++;
    Check(NT_SUCCESS(Dispatch[IRP_MJ_PNP](child, &irp)) && BusRefs == 1 &&
          table.Controller == 0 && table.Candidate == 1 && References == 2,
          "I2C connects the kernel table and the child's specific target");
    table.Header.InterfaceDereference(table.Header.Context);
    Check(BusDrops == 1 && References == 1, "I2C interface release balances both references");

    ctrl->Active = FALSE;
    Check(Dispatch[IRP_MJ_PNP](child, &irp) == STATUS_DEVICE_NOT_READY && BusRefs == 1,
          "I2C refuses the child interface while its parent is inactive");
    ctrl->Active = ctrl->Gone = TRUE;
    Check(Dispatch[IRP_MJ_PNP](child, &irp) == STATUS_DEVICE_NOT_READY && BusRefs == 1,
          "I2C refuses the child interface while a departing parent is still active");
    ctrl->Gone = FALSE;

    before = NextPower;
    Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    Check(ControllerSleeps == 1 && I2cUnmaps == 0 && ctrl->Raw && ctrl->Translated,
          "I2C keeps assigned resources and mappings over sleep");
    Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    Check(ControllerWakes == 1 && NextPower == before + 2, "I2C D0 and D3 advance both power IRPs");
    if (Shutdown) {
        LowerD3 = 0;
        if (Asleep) Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
        ctrl->Gone = Gone;
        before = ControllerSleeps;
        Send(parent, IRP_MJ_SHUTDOWN, 0, 0, 0, NULL);
        Check(ControllerSleeps == before + (!Asleep && !Gone),
              "I2C shutdown powers down only an awake controller that is present");
    }
    Send(parent, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, 0, 0, NULL);
    Check(ControllerStops == stops + 1, "I2C revokes its live controller before unmapping");
    Check(((WDM_EXT *)child->DeviceExtension)->Gone && I2cUnmaps == 1 && References == 1,
          "I2C surprise withdraws the reported child and unmaps once");
    Check(Dispatch[IRP_MJ_PNP](child, &irp) == STATUS_DEVICE_NOT_READY && BusRefs == 1,
          "I2C rejects fresh references after surprise removal");
    Remove(child);
    Remove(parent);
    Unload(&DriverObject);
    Check(References == 0 && I2cUnmaps == 1 && LiveDevices == 0 && ControlDevice == NULL,
          "I2C removal balances mappings and PDOs");
}

static void CheckHidiStart(BOOLEAN Surprise)
{
    DEVICE_OBJECT pdo = { 0 };
    PDEVICE_OBJECT parent, children[2], kbd, mouse;
    WDM_EXT *hid;
    HID_DEVICE *dev;

    Setup(WDM_BUS);
    UseHidi = TRUE;
    ImageRoles = HidiRoles;
    SelectedImage = &HidiImage;
    Inventory = 1;
    ConnectCalls = QueryCalls = BusRefs = BusDrops = HidSleeps = HidWakes = HidDrops = 0;
    BusAvailable = ProbeReady = ProbeDeclined = BadBusVersion = FALSE;
    Check(WdmFindRole(L"PLATI2C\\HID\0", sizeof(L"PLATI2C\\HID\0")) == HidiRoles &&
          WdmFindRole(L"PLATI2C\\ELAN0001\0", sizeof(L"PLATI2C\\ELAN0001\0")) == HidiRoles + 1 &&
          WdmFindRole(L"RDCHIDI\\Keyboard\0", sizeof(L"RDCHIDI\\Keyboard\0")) == HidiRoles + 2 &&
          WdmFindRole(L"RDCHIDI\\Mouse\0", sizeof(L"RDCHIDI\\Mouse\0")) == HidiRoles + 3,
          "HID matches its two functions and its two stock-class ports");
    parent = Add(&pdo);
    hid = (WDM_EXT *)parent->DeviceExtension;
    dev = HidDevice(hid);
    Check(NT_SUCCESS(Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL)),
          "HID starts without a provider interface");
    Service(Now);
    Check(QueryCalls == 1 && ConnectCalls == 0 && IsListEmpty(&hid->Children),
          "missing I2C provider leaves HID idle");
    BusAvailable = BadBusVersion = TRUE;
    Now += 250;
    hid->Sleeping = TRUE;
    HidiRoleService(FALSE);
    Check(QueryCalls == 1, "HID service skips an individually sleeping function");
    hid->Sleeping = FALSE;
    Service(Now);
    Check(QueryCalls == 2 && BusRefs == 1 && BusDrops == 1 && ConnectCalls == 0,
          "HID rejects an incompatible bus table and drops its reference");
    BusRefs = BusDrops = 0;
    BadBusVersion = FALSE;
    Now += 250;
    Service(Now);
    Check(QueryCalls == 3 && BusRefs == 1 && ConnectCalls == 1 && IsListEmpty(&hid->Children),
          "HID waits for a routed controller that is not ready");
    ProbeReady = TRUE;
    Now += 250;
    Service(Now);
    if (I2cRelations(parent, children, 2) != 2) {
        Check(FALSE, "HID creates the keyboard and mouse children after late connection");
        return;
    }
    Check(QueryCalls == 3 && ConnectCalls == 2 && BusRefs == 1,
          "HID late connection reuses one referenced table");
    if (!Surprise) {
        HidShutdownTest = TRUE;
        Send(parent, IRP_MJ_SHUTDOWN, 0, 0, 0, NULL);
        Check(BusDrops == 1 && References == 2, "HID shutdown drops its interface before parent remove");
        CheckOrderlyRemoval(parent, children, 2, 0);
        return;
    }

    Check(NT_SUCCESS(Extension.AddDevice(&DriverObject, children[0])), "keyboard class port binds");
    kbd = Fdos[NumFdos - 1];
    Check(NT_SUCCESS(Extension.AddDevice(&DriverObject, children[1])), "mouse class port binds");
    mouse = Fdos[NumFdos - 1];
    hid->Active = FALSE;
    Check(Send(kbd, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL) == STATUS_NO_SUCH_DEVICE &&
          dev->Keyboard == NULL, "HID port START requires an active parent");
    hid->Active = TRUE;
    Send(kbd, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    Send(mouse, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL);
    WdmHidKeyboard(dev, NULL, 1);
    WdmHidMouse(dev, NULL);
    Check(KeyboardOutput == kbd && DeliveredTo == mouse, "HID outputs reach their own class port FDO");
    Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, NULL);
    Check(HidSleeps == 1 && BusDrops == 0, "HID retains the interface while asleep");
    Send(parent, IRP_MJ_POWER, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0, NULL);
    Check(HidWakes == 1, "HID resumes its individual target");
    Remove(kbd);
    Remove(mouse);
    KeyboardOutput = DeliveredTo = NULL;
    WdmHidKeyboard(dev, NULL, 1);
    WdmHidMouse(dev, NULL);
    Check(KeyboardOutput == NULL && DeliveredTo == NULL,
          "HID port REMOVE clears both output slots while the HID function remains active");
    Send(parent, IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, 0, 0, NULL);
    Check(HidDrops == 1 && BusDrops == 1 && References == 2,
          "HID surprise releases its target and table, keeping reported child PDOs");
    Remove(children[0]);
    Remove(children[1]);
    Remove(parent);
    Check(References == 0 && LiveDevices == 0, "HID surprise removal drains the branch");
}

static void CheckHidiDecline(void)
{
    DEVICE_OBJECT pdo = { 0 };
    PDEVICE_OBJECT parent;

    Setup(WDM_BUS);
    UseHidi = TRUE;
    ImageRoles = HidiRoles;
    SelectedImage = &HidiImage;
    Inventory = 1;
    ConnectCalls = QueryCalls = BusRefs = BusDrops = 0;
    BusAvailable = ProbeDeclined = TRUE;
    BadBusVersion = FALSE;
    parent = Add(&pdo);
    Check(NT_SUCCESS(Send(parent, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, 0, NULL)),
          "declined HID function starts without a client");
    Service(Now);
    Now += 250;
    Service(Now);
    Check(QueryCalls == 1 && ConnectCalls == 1 && BusRefs == 1 && BusDrops == 1,
          "a permanent HID refusal releases the interface and stops probing");
    Remove(parent);
}
