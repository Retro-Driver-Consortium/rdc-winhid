/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ntdrv.h"
#include "platimg.h"
#include "rdchsetrd.h"
#include "rdcrefuse.h"
#include "rdchctl_nt.h"

#ifdef PLAT_SMB_WDM
void RdcImageEntry(PDRIVER_OBJECT Driver);
#endif

#ifdef USB_WDM
#include "platimg.h"
#include "rdchset.h"

static PDRIVER_ADD_DEVICE HostAddDevice;

/* Refuse before the shared host can create or attach an FDO. */
static NTSTATUS NTAPI AddInputDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    if (RdcRefusePlatNt(PlatImage.Name)) {
#ifdef RDC_NT_STATUS
        NtStatusNoteRefusal();
#endif
#if RDC_SET_IMAGE == RDC_SET_IMAGE_PS2
        return STATUS_SUCCESS;          /* a filter that does not attach leaves the mouse as it was */
#else
        return STATUS_UNSUCCESSFUL;     /* a function driver that does not start says so in Device Manager */
#endif
    }
#if RDC_SET_IMAGE == RDC_SET_IMAGE_PS2
    if (RdcPs2FilterConflict(Pdo)) {
        RdcRefuse(RDC_REFUSE_FILTER, 0, "platps2", PlatImage.Name);
#ifdef RDC_NT_STATUS
        NtStatusNoteRefusal();
#endif
        return STATUS_SUCCESS;
    }
#endif
    return HostAddDevice(Driver, Pdo);
}
#endif

#ifdef RDC_WDM_PINCH
#include "rdcpinch.h"
#include "ptp.h"

/* The helper's wheel layout is the attachment handshake. */
BOOLEAN RdcAgentPinchRoute(const USB_KEY_EVENT *Event)
{
    (void)Event;
    return NtChannelZoom(0);
}

void RdcAgentPinchZoom(SHORT Detents)
{
    NtChannelZoom(Detents);
}

#if defined(PLAT_SMB_WDM) || defined(PLAT_HIDI_WDM)
#include "wdm/wdm.h"

static PDRIVER_DISPATCH PortPower, PortPnp;
static KSPIN_LOCK PinchPortsLock;
static LIST_ENTRY PinchPorts;

static NTSTATUS NTAPI PinchPortPnp(PDEVICE_OBJECT Dev, PIRP Irp)
{
    WDM_EXT *x = (WDM_EXT *)Dev->DeviceExtension;
    UCHAR minor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;

    if ((minor == IRP_MN_START_DEVICE || minor == IRP_MN_REMOVE_DEVICE) && x->Nt.Kind == EXT_KBD) {
        LIST_ENTRY *link = &RdcPinchOf(Dev)->PowerLink;
        KIRQL old;

        KeAcquireSpinLock(&PinchPortsLock, &old);
        if (minor == IRP_MN_START_DEVICE && link->Flink == NULL) {
            InsertTailList(&PinchPorts, link);
        } else if (minor == IRP_MN_REMOVE_DEVICE && link->Flink != NULL) {
            RemoveEntryList(link);
            link->Flink = NULL;
        }
        KeReleaseSpinLock(&PinchPortsLock, old);
    }
    return PortPnp(Dev, Irp);
}

static PDEVICE_OBJECT PinchPortForPdo(PDEVICE_OBJECT Pdo, PVOID Tag)
{
    LIST_ENTRY *link;
    PDEVICE_OBJECT port = NULL;
    KIRQL old;

    KeAcquireSpinLock(&PinchPortsLock, &old);
    for (link = PinchPorts.Flink; link != &PinchPorts; link = link->Flink) {
        RDC_PINCH_PORT *pinch = CONTAINING_RECORD(link, RDC_PINCH_PORT, PowerLink);
        NT_PORT_STATE *state = (NT_PORT_STATE *)pinch - 1;
        WDM_EXT *fdo = (WDM_EXT *)state - 1;

        if (fdo->Pdo == Pdo) {
            /* Remove unlinks before the host waits on this lock. */
            if (NT_SUCCESS(IoAcquireRemoveLock(&fdo->RemoveLock, Tag)))
                port = fdo->Nt.Self;
            break;
        }
    }
    KeReleaseSpinLock(&PinchPortsLock, old);
    return port;
}

static NTSTATUS NTAPI PinchPortPower(PDEVICE_OBJECT Dev, PIRP Irp)
{
    WDM_EXT *x = (WDM_EXT *)Dev->DeviceExtension;
    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG_PTR request = (ULONG_PTR)Irp;
    BOOLEAN system, down;
    NTSTATUS status;

    if (stack->MinorFunction != IRP_MN_SET_POWER)
        return PortPower(Dev, Irp);
    system = (BOOLEAN)(stack->Parameters.Power.Type == SystemPowerState);
    down = system ? (BOOLEAN)(stack->Parameters.Power.State.SystemState != PowerSystemWorking) :
                    (BOOLEAN)(stack->Parameters.Power.State.DeviceState != PowerDeviceD0);

    if (x->Nt.Kind == EXT_KBD) {
        BOOLEAN track;

        if (!NT_SUCCESS(IoAcquireRemoveLock(&x->RemoveLock, Irp)))
            return PortPower(Dev, Irp);
        track = (BOOLEAN)(!x->Gone && x->Nt.InputPort != NULL);
        if (track) {
            /* Dispatch can complete the IRP and release the host lock before returning. */
            ObReferenceObject(Dev);
            NtInputPinchPowerStart(Dev, request, system, down);
        }
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        if (!track)
            return PortPower(Dev, Irp);

        status = PortPower(Dev, Irp);
        /* A host allocation failure can complete the request before the PDO sees it. */
        if (!NT_SUCCESS(status) && NT_SUCCESS(IoAcquireRemoveLock(&x->RemoveLock, &status))) {
            if (!x->Gone && x->Nt.InputPort != NULL)
                NtInputPinchPowerDone(Dev, request, system, down, status);
            IoReleaseRemoveLock(&x->RemoveLock, &status);
        }
        ObDereferenceObject(Dev);
        return status;
    }

    if (x->Nt.Kind == WDM_CHILD_PDO && Dev->DeviceType == FILE_DEVICE_KEYBOARD) {
        /* Completing system power at the PDO can release the host's lock. */
        PDEVICE_OBJECT port = PinchPortForPdo(Dev, &status);
        WDM_EXT *fdo;

        if (port == NULL)
            return PortPower(Dev, Irp);
        fdo = (WDM_EXT *)port->DeviceExtension;
        status = PortPower(Dev, Irp);
        if (!fdo->Gone && fdo->Pdo == Dev && fdo->Nt.InputPort != NULL)
            NtInputPinchPowerDone(port, request, system, down, status);
        IoReleaseRemoveLock(&fdo->RemoveLock, &status);
        return status;
    }
    return PortPower(Dev, Irp);
}
#endif
#endif

NTSTATUS NTAPI PlatDriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING RegistryPath);

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING RegistryPath)
{
    NTSTATUS status;

    RdcSetLoad(RegistryPath, PlatImage.ServiceName);
    status = PlatDriverEntry(Driver, RegistryPath);
    if (!NT_SUCCESS(status)) return status;

#ifdef USB_WDM
    HostAddDevice = Driver->DriverExtension->AddDevice;
    Driver->DriverExtension->AddDevice = AddInputDevice;
#endif

#ifdef PLAT_SMB_WDM
    RdcImageEntry(Driver);
#endif

#if defined(RDC_WDM_PINCH) && (defined(PLAT_SMB_WDM) || defined(PLAT_HIDI_WDM))
    InitializeListHead(&PinchPorts);
    KeInitializeSpinLock(&PinchPortsLock);
    PortPnp = Driver->MajorFunction[IRP_MJ_PNP];
    Driver->MajorFunction[IRP_MJ_PNP] = PinchPortPnp;
    PortPower = Driver->MajorFunction[IRP_MJ_POWER];
    Driver->MajorFunction[IRP_MJ_POWER] = PinchPortPower;
#endif

    RdcInitLevel();
    RdcCtlInstall(Driver);

    /* Returning failure here would free the image while the host is live. */
    return STATUS_SUCCESS;
}
