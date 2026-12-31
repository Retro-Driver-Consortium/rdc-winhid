/*
 * wdmhidi.c - HID-over-I2C functions and private keyboard and mouse ports.
 */
#include "wdm/wdm.h"
#include "wdm/wdmi2c.h"
#include "i2chid.h"
#include "platver.h"
#include "rdchset.h"
#include "rdchsetrd.h"
#include "rdchctl_nt.h"
#include "rdcpinch.h"
#ifdef RDC_NT_CAL
#include "calnt.h"
#include "i2c/nt/i2cif.h"
#endif

typedef struct _HID_DEVICE {
    PLAT_I2C_INTERFACE Interface;
    PDEVICE_OBJECT Keyboard, Mouse;
    ULONG RetryAt;
    BOOLEAN Connected, Declined, KeyboardPdo, MousePdo;
} HID_DEVICE;

static I2C_BUS Bus;
static BOOLEAN EnableKeyboard, EnableMouse, EnablePinch;
static const WCHAR KeyboardId[] = L"RDCHIDI\\Keyboard";
static const WCHAR MouseId[] = L"RDCHIDI\\Mouse";

static const NT_INPUT_OPS InputOps = {
    NULL, NULL, NULL, NULL,
    HidSetLeds, HidSetTypematic, HidMouseHasWheel, HidMouseButtons
};

static HID_DEVICE *HidDevice(WDM_EXT *X)
{
    return (HID_DEVICE *)(X + 1);
}

static BOOLEAN QueryBus(WDM_EXT *X, PLAT_I2C_INTERFACE *BusInterface)
{
    PIRP irp;
    PIO_STACK_LOCATION sp;
    NTSTATUS st;

    irp = IoAllocateIrp((CCHAR)(X->Lower->StackSize + 1), FALSE);
    if (irp == NULL) return FALSE;
    irp->RequestorMode = KernelMode;
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IoSetNextIrpStackLocation(irp);
    sp = IoGetCurrentIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_PNP;
    sp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    sp->Parameters.QueryInterface.InterfaceType = &PlatI2cInterfaceId;
    sp->Parameters.QueryInterface.Size = sizeof(*BusInterface);
    sp->Parameters.QueryInterface.Version = PLAT_I2C_PNP_VERSION;
    sp->Parameters.QueryInterface.Interface = &BusInterface->Header;
    RtlZeroMemory(BusInterface, sizeof(*BusInterface));
    st = WdmForwardSync(X->Lower, irp);
    IoFreeIrp(irp);
    if (!NT_SUCCESS(st)) return FALSE;
    if (BusInterface->Header.Size >= sizeof(*BusInterface) &&
        BusInterface->Header.Version == PLAT_I2C_PNP_VERSION &&
        BusInterface->Header.InterfaceReference != NULL &&
        BusInterface->Header.InterfaceDereference != NULL &&
        I2cBusValid(&BusInterface->Bus, sizeof(BusInterface->Bus)))
        return TRUE;
    if (BusInterface->Header.InterfaceDereference != NULL)
        BusInterface->Header.InterfaceDereference(BusInterface->Header.Context);
    return FALSE;
}

#ifdef RDC_NT_CAL
/* The provider answers for the target of the PDO this function is stacked on.
 * A provider without the query leaves the device unidentified. */
int HidiControllerPath(void *Context, int Controller, UCHAR Address, char *Path, int Capacity)
{
    union {
        PLAT_I2C_ACPI_REQUEST Request;
        PLAT_I2C_ACPI_REPLY Reply;
    } *io;
    WDM_EXT *x = NULL;
    IO_STATUS_BLOCK ios;
    KEVENT done;
    PIRP irp;
    NTSTATUS status;
    int length = 0;

    (void)Controller; (void)Address;
    while ((x = WdmNextActive(x)) != NULL)
        if (HidDevice(x) == Context) break;
    if (x == NULL || KeGetCurrentIrql() != PASSIVE_LEVEL) return 0;
    io = ExAllocatePool(NonPagedPool, sizeof(*io));
    if (io == NULL) return -1;
    RtlZeroMemory(io, sizeof(*io));
    io->Request.Size = sizeof(io->Request);
    io->Request.Version = PLAT_I2C_ACPI_VERSION;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp = IoBuildDeviceIoControlRequest(IOCTL_PLAT_I2C_ACPI_IDENTITY, x->Lower,
                                        io, sizeof(io->Request), io, sizeof(io->Reply),
                                        TRUE, &done, &ios);
    if (irp == NULL) {
        ExFreePool(io);
        return -1;
    }
    status = IoCallDriver(x->Lower, irp);
    if (status == STATUS_PENDING) {
        KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        status = ios.Status;
    }
    if (NT_SUCCESS(status) && ios.Information == sizeof(io->Reply) &&
        io->Reply.Size == sizeof(io->Reply) && io->Reply.Version == PLAT_I2C_ACPI_VERSION) {
        const PLAT_ACPI_IDENT *ident = &io->Reply.Ident;

        if (io->Reply.Result == PLAT_I2C_NOT_READY) {
            length = -1;
        } else if (io->Reply.Result == PLAT_I2C_OK && ident->Size == sizeof(*ident) &&
                   ident->Version == PLAT_ACPI_IDENT_VERSION &&
                   (ident->Flags & PLAT_ACPI_CONTROLLER) &&
                   !(ident->Flags & (PLAT_ACPI_CONTROLLER_AMBIGUOUS |
                                     PLAT_ACPI_CONTROLLER_TRUNCATED))) {
            while (length < (int)sizeof(ident->ControllerPath) && ident->ControllerPath[length])
                ++length;
            if (length >= Capacity) length = 0;
            RtlCopyMemory(Path, ident->ControllerPath, length);
        }
    }
    ExFreePool(io);
    return length;
}
#endif

static NTSTATUS HidFunctionStart(WDM_EXT *X)
{
    HidDevice(X)->Declined = FALSE;
    HidDevice(X)->RetryAt = OsTimeMs();
    return STATUS_SUCCESS;
}

static void HidReleaseCtrl(HID_DEVICE *Dev)
{
    const USB_KEY_EVENT release = { 0x1D, KEY_BREAK };

    if (Dev->Keyboard != NULL)
        NtInputPortPinch(Dev->Keyboard, &release);
}

static void Disconnect(WDM_EXT *X, BOOLEAN PowerDown)
{
    HID_DEVICE *dev = HidDevice(X);
    INTERFACE *header = &dev->Interface.Header;

    HidReleaseCtrl(dev);
    if (dev->Connected) {
        I2cHidDisconnect(dev, PowerDown);
        dev->Connected = FALSE;
    }
    if (header->InterfaceDereference != NULL) {
        header->InterfaceDereference(header->Context);
        RtlZeroMemory(&dev->Interface, sizeof(dev->Interface));
    }
}

static void HidFunctionStop(WDM_EXT *X)
{
    Disconnect(X, (BOOLEAN)!X->Gone);
}

static void HidFunctionSleep(WDM_EXT *X)
{
    HidReleaseCtrl(HidDevice(X));
    I2cHidDeviceSleep(HidDevice(X));
}

static void HidFunctionWake(WDM_EXT *X)
{
    I2cHidDeviceWake(HidDevice(X));
}

static WDM_EXT *PortParent(WDM_EXT *X)
{
    WDM_EXT *pdo;

    if (X->Pdo->DriverObject != X->Nt.Self->DriverObject) return NULL;
    pdo = (WDM_EXT *)X->Pdo->DeviceExtension;
    return pdo->Nt.Kind == WDM_CHILD_PDO ? pdo->Parent : NULL;
}

static PDEVICE_OBJECT *PortSlot(WDM_EXT *Parent, WDM_EXT *X)
{
    return X->Nt.Kind == EXT_KBD ? &HidDevice(Parent)->Keyboard : &HidDevice(Parent)->Mouse;
}

static NTSTATUS PortStart(WDM_EXT *X)
{
    WDM_EXT *parent = PortParent(X);

    if (parent == NULL || parent->Gone || !parent->Active)
        return STATUS_NO_SUCH_DEVICE;
    *PortSlot(parent, X) = X->Nt.Self;
    return STATUS_SUCCESS;
}

static void PortStop(WDM_EXT *X)
{
    WDM_EXT *parent = PortParent(X);

    if (parent != NULL && *PortSlot(parent, X) == X->Nt.Self) {
        /* The host disconnects a removed keyboard after stopping its role. */
        if (X->Nt.Kind != EXT_KBD || !X->Gone)
            HidReleaseCtrl(HidDevice(parent));
        *PortSlot(parent, X) = NULL;
    }
}

BOOLEAN WdmHidPinch(void *Context, const USB_KEY_EVENT *Event)
{
    HID_DEVICE *dev = (HID_DEVICE *)Context;

    if (dev->Mouse == NULL && (Event == NULL || Event->Flags != KEY_BREAK))
        return FALSE;
    return NtInputPortPinch(dev->Keyboard, Event);
}

void WdmHidKeyboard(void *Context, const USB_KEY_EVENT *Events, ULONG Count)
{
    HID_DEVICE *dev = (HID_DEVICE *)Context;

    if (dev->Keyboard != NULL) NtInputPortKbd(dev->Keyboard, Events, Count);
}

#ifdef RDC_NT_STATUS
#include "rdchstat.h"
#include "rdchreload.h"
#include "rdchctl_nt.h"
#include "hidlive.h"

ULONG HidiStatusRows(struct rdch_st_row *Rows, ULONG Max);
ULONG HidiLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now);

void NtReload(struct rdch_reload *R)
{
    if (!R->changed) return;
    WdmLock();
    HidExtReload();
    WdmUnlock();
}

ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    ULONG count;

    WdmLock();
    count = HidiLiveRows(Rows, Max, OsTimeMs());
    WdmUnlock();
    return count;
}

BOOLEAN WdmHidPadRouted(void *Context)
{
    const HID_DEVICE *dev = Context;

    return (BOOLEAN)(dev->Mouse != NULL);
}

ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count;

    WdmLock();
    count = HidiStatusRows(Rows, Max);
    WdmUnlock();
    return NtStatusAppendRefusal(Rows, Max, count);
}
#endif

void WdmHidMouse(void *Context, const USB_MOUSE_EVENT *Event)
{
    HID_DEVICE *dev = (HID_DEVICE *)Context;

    if (dev->Mouse != NULL) NtInputPortMouse(dev->Mouse, Event);
}

void WdmHidPinchWheel(void *Context, SHORT Detents)
{
    HID_DEVICE *dev = (HID_DEVICE *)Context;

    if (dev->Mouse != NULL) NtInputPortZoom(dev->Mouse, Detents);
}

static BOOLEAN HidEnabled;

static void Init(PDRIVER_OBJECT Drv)
{
    RdcApplyLevel();
    HidEnabled = I2cHidEnabled();
    (void)Drv;
    EnableKeyboard = (BOOLEAN)!OsGetConfig("DisableKeyboard", 0);
    EnableMouse = (BOOLEAN)!OsGetConfig("DisableMouse", 0);
    EnablePinch = (BOOLEAN)(RdcGetConfig(RDC_SET_TouchpadPinch, RDC_SET_TouchpadPinch_DEFAULT) != 0);
    NtInputRegisterOps(&InputOps);
#ifdef RDC_NT_CAL
    NtCalInit(WdmLock, WdmUnlock);
#endif
}

static void Connect(WDM_EXT *X, HID_DEVICE *Dev)
{
    int r;

    if (Dev->Interface.Header.InterfaceDereference == NULL && !QueryBus(X, &Dev->Interface)) {
        RtlZeroMemory(&Dev->Interface, sizeof(Dev->Interface));
        return;
    }
    Bus = Dev->Interface.Bus;
    r = I2cHidConnect(&Bus, Dev->Interface.Controller, Dev->Interface.Candidate, Dev);
    if (r == I2C_OK) {
        Dev->Connected = TRUE;
    } else if (r != I2C_NOT_READY) {
        UsbLog(LOG_INFO, "hidi: firmware device did not start (%d)\n", r);
        Disconnect(X, FALSE);
        Dev->Declined = TRUE;
    }
}

static void Service(BOOLEAN Boot)
{
    WDM_EXT *x = NULL;
    ULONG now = OsTimeMs();

    (void)Boot;
    if (!HidEnabled) return;
    while ((x = WdmNextActive(x)) != NULL) {
        HID_DEVICE *dev = HidDevice(x);
        BOOLEAN keyboard, mouse;
        PDEVICE_OBJECT child;

        /* Physical Ctrl can need a retry even with pinch disabled. */
        NtInputRetryPinchBreak(dev->Keyboard);
        if (x->Gone || x->Sleeping || dev->Declined || (LONG)(now - dev->RetryAt) < 0) continue;
        dev->RetryAt = now + 250;
        if (!dev->Connected) Connect(x, dev);
        if (!dev->Connected || (dev->KeyboardPdo && dev->MousePdo)) continue;
        I2cHidCapabilities(dev, &keyboard, &mouse);
        if ((keyboard || (EnablePinch && EnableMouse && I2cHidHasPad(dev))) &&
            EnableKeyboard && !dev->KeyboardPdo)
            dev->KeyboardPdo = NT_SUCCESS(WdmCreateChild(x, KeyboardId, FILE_DEVICE_KEYBOARD, &child));
        if (mouse && EnableMouse && !dev->MousePdo)
            dev->MousePdo = NT_SUCCESS(WdmCreateChild(x, MouseId, FILE_DEVICE_MOUSE, &child));
    }
    HidTick();
    HidService();
    I2cHidService();
}

static BOOLEAN PollInput(void)
{
    return (BOOLEAN)(UsbPollWantMs != 0);
}

static void HidSuspend(void)
{
    WDM_EXT *x = NULL;

    while ((x = WdmNextActive(x)) != NULL)
        HidReleaseCtrl(HidDevice(x));
}

static void Shutdown(void)
{
    WDM_EXT *x = NULL;

    while ((x = WdmNextActive(x)) != NULL)
        Disconnect(x, (BOOLEAN)(NtImageShutdownNotified() && !x->Gone && !x->Sleeping));
    UsbPollWantMs = 0;
}

const WDM_ROLE WdmRoles[] = {
    { L"PLATI2C\\HID", WDM_BUS, sizeof(HID_DEVICE), NULL, HidFunctionStart,
      HidFunctionStop, HidFunctionSleep, HidFunctionWake, NULL },
    { L"PLATI2C\\ELAN0001", WDM_BUS, sizeof(HID_DEVICE), NULL, HidFunctionStart,
      HidFunctionStop, HidFunctionSleep, HidFunctionWake, NULL },
    { KeyboardId, WDM_INPUT_PORT, RDC_PINCH_EXTENSION_BYTES, NULL, PortStart, PortStop, NULL, NULL, NULL },
    { MouseId, WDM_INPUT_PORT, sizeof(RDC_MOUSE_ROUTE), NULL, PortStart, PortStop, NULL, NULL, NULL },
    { NULL }
};
const WCHAR *const WdmEnumerators[] = { L"PLATI2C", NULL };

const PLAT_IMAGE PlatImage = {
    PLAT_IMAGE_NAME, PLAT_FILE_VERSION_STRING, PLAT_SERVICE_NAME, NULL, NULL,
    Init, Service, PollInput, HidSuspend, NULL, Shutdown, NtInputIoctl, NULL
};
