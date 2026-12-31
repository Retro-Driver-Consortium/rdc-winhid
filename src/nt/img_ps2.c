/*
 * img_ps2.c - i8042 keyboard and pointer for NT 3.1-4.0.
 */
#include "ntdrv.h"
#include "padif.h"
#include "platver.h"
#include "rdchsetrd.h"
#include "rdcrefuse.h"

ULONG UsbPollWantMs = 0;

static KEVENT AuxWorker;
static LONG References;
static PAD_STATE State;
static BOOLEAN Stopped;
static BOOLEAN Announced;

static const NT_INPUT_OPS InputOps = {
    NtPs2SetLeds, NtPs2SetTypematic, NtPs2MouseWheel, NtPs2MouseButtons,
    NULL, NULL, NULL, NULL
};

static void LockAux(void)
{
    KeWaitForSingleObject(&AuxWorker, Executive, KernelMode, FALSE, NULL);
}

static void UnlockAux(void)
{
    KeSetEvent(&AuxWorker, IO_NO_INCREMENT, FALSE);
}

static void Reference(void) { InterlockedIncrement(&References); }
static void Dereference(void) { InterlockedDecrement(&References); }

static BOOLEAN HandOver(SMB_PS2_TAKE_OVER TakeOver)
{
    BOOLEAN taken = FALSE;

    LockAux();
    if (!Stopped && NtPs2Mouse() && NtPadTransition(&State, PAD_BEGIN)) {
        taken = NtPs2HandOver(TakeOver);
        NtPadTransition(&State, taken ? PAD_TAKEN : PAD_REFUSED);
    }
    UnlockAux();
    return taken;
}

static BOOLEAN GiveBack(void)
{
    BOOLEAN returned;

    LockAux();
    NtPadTransition(&State, PAD_RETURN);
    returned = (BOOLEAN)(State == PAD_RETURNING && NtPs2SmbusGiveBack());
    if (returned) NtPadTransition(&State, PAD_RETURNED);
    UnlockAux();
    return returned;
}

static const SMB_PS2_IO *PadIo(void)
{
    return NtPs2Mouse() ? NtPs2PadIo() : NULL;
}

static const PAD_PS2_IF Interface = {
    { sizeof(PAD_PS2_IF), PAD_IF_VERSION, Reference, Dereference },
    PadIo, HandOver, GiveBack
};

static BOOLEAN Ps2Refused;

#ifdef RDC_NT_STATUS
#include "rdchstat.h"
#include "rdchreload.h"
#include "rdchctl.h"
#include "rdchctl_nt.h"

ULONG NtPs2StatusRows(struct rdch_st_row *Rows, ULONG Max, BOOLEAN Stopped);
ULONG NtPs2LiveRows(struct rdch_live_row *Rows, ULONG Max, BOOLEAN Stopped);
BOOLEAN NtPs2StickHeld(void);

/* The engines read again by themselves (rdchsetrd.h). */
void NtReload(struct rdch_reload *R)
{
    if ((R->took & RDCH_RL_G_STICK) && NtPs2StickHeld()) R->flags |= RDCH_RL_F_LATER;
}

ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    ULONG count;

    if (Ps2Refused) return 0;
    LockAux();
    count = NtPs2LiveRows(Rows, Max, Stopped);
    UnlockAux();
    return count;
}

ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count;

    if (Ps2Refused) return NtStatusRefusal(Rows, Max);
    LockAux();
    count = NtPs2StatusRows(Rows, Max, Stopped);
    UnlockAux();
    return count;
}
#endif

#ifdef RDC_NT_STATUS
/* Setup accepts the first start after the switch from i8042prt on these. */
BOOLEAN NtPs2PadSmbus(void);
BOOLEAN NtPs2PadPending(void);
BOOLEAN NtPs2KeyboardAnswered(void);

ULONG NtPs2PortState(void)
{
    ULONG ports = 0;

    if (Ps2Refused) return 0;
    LockAux();
    if (NtPs2KeyboardAnswered() && NtInputAttached(TRUE)) ports |= RDCH_PORT_KEYBOARD;
    /* A pad handed to the SMBus driver still answers, on that driver's port. */
    if (NtPs2PadPending() || State == PAD_RETURNING) ports |= RDCH_PAD_LOST;
    else if ((NtPs2Mouse() || State == PAD_SMBUS) && NtInputAttached(FALSE)) ports |= RDCH_PORT_POINTER;
    if (NtPs2PadSmbus() || State == PAD_SMBUS) ports |= RDCH_PAD_SMBUS;
    UnlockAux();
    return ports;
}
#endif

static NTSTATUS Control(PIRP Irp)
{
    return NtPadQuery(Irp, Ps2Refused ? NULL : &Interface.Header);
}

static void Init(PDRIVER_OBJECT Drv)
{
    RdcApplyLevel();
    Ps2Refused = RdcRefusePlatNt(PLAT_IMAGE_NAME);
    if (Ps2Refused) return;
    if (RdcDevicePresent(L"\\Device\\PlatPs2")) {
        Ps2Refused = TRUE;
        RdcRefuse(RDC_REFUSE_PLATFORM, RDC_PLATFORM_PS2, "platps2", PLAT_IMAGE_NAME);
        return;
    }
    /* NT 3.1 enforces kernel mutex levels. */
    KeInitializeEvent(&AuxWorker, SynchronizationEvent, TRUE);
    NtInputRegisterOps(&InputOps);
    /* While Windows' own driver serves the controller, a port of ours would
       carry no input, and on NT 3.1 the class drivers may take it instead of
       the stock one. So publish none and leave the class values alone. */
    if (!NtPs2Wanted()) {
        UsbLog(LOG_INFO, "ps2: left to i8042prt, no input ports\n");
        return;
    }
    if (NT_SUCCESS(NtInputCreate(Drv))) {
        NtPs2Init();
    } else {
        UsbLog(LOG_ERR, "ps2: could not create input ports\n");
    }
}

static void Service(BOOLEAN Boot)
{
    if (Ps2Refused) return;
    if (!Announced) {
        PAD_SMB_IF peer;
        PFILE_OBJECT file;

        Announced = TRUE;
        if (NtPadOpen(PAD_SMB_NAME, &peer.Header, sizeof(peer), &file)) {
            if (peer.Notify != NULL) peer.Notify();
            NtPadClose(&peer.Header, file);
        }
    }
    if (!Boot) {
        NtClockCheck();
        LockAux();
        NtPs2Service();
        UnlockAux();
        NtInputService();
    }
}

static void Ps2Poll(void)
{
    if (!Ps2Refused) NtPs2Poll();
}

void NtPs2Shutdown(void);

static void Shutdown(void)
{
    if (Ps2Refused) return;
    /* The peer may still give back a pad during its own shutdown. */
    LockAux();
    NtPs2Shutdown();
    Stopped = TRUE;
    UnlockAux();
}

const PLAT_IMAGE PlatImage = {
    PLAT_IMAGE_NAME, PLAT_FILE_VERSION_STRING, PLAT_SERVICE_NAME,
    PAD_PS2_NAME, NULL,
    Init, Service, Ps2Poll, NULL, NULL, Shutdown, NtInputIoctl, Control
};
