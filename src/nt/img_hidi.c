/*
 * img_hidi.c - HID over I2C input ports for NT 3.1-4.0.
 */
#include "ntdrv.h"
#include "platimg.h"
#include "i2cif.h"
#include "i2chid.h"
#include "platver.h"
#include "rdchsetrd.h"
#include "rdcrefuse.h"

static I2C_BUS Bus;
static PFILE_OBJECT ControllerFile;
static BOOLEAN PortsReady, ProviderUnavailableLogged, HidiRefused;
#ifdef RDC_NT_STATUS
static KEVENT HidiWorker;

static void LockHidi(void)
{
    KeWaitForSingleObject(&HidiWorker, Executive, KernelMode, FALSE, NULL);
}

static void UnlockHidi(void)
{
    KeSetEvent(&HidiWorker, IO_NO_INCREMENT, FALSE);
}

#include "rdchstat.h"
#include "rdchreload.h"
#include "rdchctl_nt.h"
#include "hidlive.h"
#ifdef RDC_NT_CAL
#include "calnt.h"
#include "i2c/9x/acpi_ident.h"
#endif

ULONG HidiStatusRows(struct rdch_st_row *Rows, ULONG Max);
ULONG HidiLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now);

void NtReload(struct rdch_reload *R)
{
    if (!R->changed) return;
    LockHidi();
    HidExtReload();
    UnlockHidi();
}

ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    ULONG count;

    if (HidiRefused) return 0;
    LockHidi();
    count = HidiLiveRows(Rows, Max, OsTimeMs());
    UnlockHidi();
    return count;
}

ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count;

    if (HidiRefused) return NtStatusRefusal(Rows, Max);
    LockHidi();
    count = HidiStatusRows(Rows, Max);
    UnlockHidi();
    return count;
}
#else
#define LockHidi() ((void)0)
#define UnlockHidi() ((void)0)
#endif

#ifdef RDC_NT_CAL
/* The controller path of the provider's inventory entry for this controller
 * and address. */
int HidiControllerPath(void *Context, int Controller, UCHAR Address, char *Path, int Capacity)
{
    const PLAT_I2C_BUS *bus;
    PLAT_I2C_CANDIDATE candidate;
    PLAT_ACPI_IDENT ident;
    plat_u16 index, total;
    plat_u8 complete, fallback;
    int result, length = 0;

    (void)Context;
    if (!NtPlatI2cOpen(&bus)) return 0;
    for (index = 0;; ++index) {
        result = bus->Inventory(bus, index, &candidate, &total, &complete, &fallback);
        if (result == PLAT_I2C_NOT_READY) {
            length = -1;
            break;
        }
        if (result != PLAT_I2C_OK) break;
        if (candidate.Owner != (plat_u32)Controller + 1 || candidate.Address != Address)
            continue;
        RtlZeroMemory(&ident, sizeof(ident));
        ident.Size = sizeof(ident);
        result = NtPlatI2cAcpiIdentity(bus, candidate.Id, &ident);
        if (result == PLAT_I2C_NOT_READY) {
            length = -1;
        } else if (result == PLAT_I2C_OK && (ident.Flags & PLAT_ACPI_CONTROLLER) &&
                   !(ident.Flags & (PLAT_ACPI_CONTROLLER_AMBIGUOUS |
                                     PLAT_ACPI_CONTROLLER_TRUNCATED))) {
            while (length < (int)sizeof(ident.ControllerPath) && ident.ControllerPath[length])
                ++length;
            if (length >= Capacity) length = 0;
            RtlCopyMemory(Path, ident.ControllerPath, length);
        }
        break;
    }
    bus->Release(bus);
    return length;
}
#endif

static const NT_INPUT_OPS InputOps = {
    NULL, NULL, NULL, NULL,
    HidSetLeds, HidSetTypematic, HidMouseHasWheel, HidMouseButtons
};

static void Connect(void)
{
    if (!PortsReady || ControllerFile != NULL) return;
    if (NtI2cOpen(&Bus, &ControllerFile)) {
        if (I2cHidStart(&Bus) == I2C_OK) return;
        NtI2cClose(&Bus, ControllerFile);
        ControllerFile = NULL;
    } else if (!ProviderUnavailableLogged) {
        ProviderUnavailableLogged = TRUE;
        UsbLog(LOG_INFO, "hidi: plati2c interface unavailable, will retry\n");
    }
}

static void Init(PDRIVER_OBJECT Drv)
{
    RdcApplyLevel();
    HidiRefused = RdcRefusePlatNt(PLAT_IMAGE_NAME);
    if (HidiRefused) return;
#ifdef RDC_NT_STATUS
    KeInitializeEvent(&HidiWorker, SynchronizationEvent, TRUE);
#endif
#ifdef RDC_NT_CAL
    NtCalInit(LockHidi, UnlockHidi);
#endif
    if (!I2cHidEnabled()) return;
    NtInputRegisterOps(&InputOps);
    PortsReady = NT_SUCCESS(NtInputCreate(Drv));
    if (PortsReady) Connect();
    else UsbLog(LOG_ERR, "hidi: could not create input ports\n");
}

static void Service(BOOLEAN Boot)
{
    if (HidiRefused) return;
    LockHidi();
    Connect();
    HidService();
    I2cHidService();
    UnlockHidi();
    if (!Boot) {
        NtClockCheck();
        NtInputService();
    }
}

static void HidiPoll(void)
{
    if (!HidiRefused) HidTick();
}

static void HidiSuspend(void)
{
    if (HidiRefused) return;
    LockHidi();
    I2cHidClientSuspend();
    UnlockHidi();
}

static void HidiResume(void)
{
    if (HidiRefused) return;
    LockHidi();
    I2cHidClientResume();
    UnlockHidi();
}

static void Shutdown(void)
{
    if (HidiRefused) return;
    LockHidi();
    if (ControllerFile != NULL) {
        I2cHidStop();
        NtI2cClose(&Bus, ControllerFile);
        ControllerFile = NULL;
    }
    UnlockHidi();
}

const PLAT_IMAGE PlatImage = {
    PLAT_IMAGE_NAME, PLAT_FILE_VERSION_STRING, PLAT_SERVICE_NAME,
    NULL, NULL,
    Init, Service, HidiPoll, HidiSuspend, HidiResume,
    Shutdown, NtInputIoctl, NULL
};
