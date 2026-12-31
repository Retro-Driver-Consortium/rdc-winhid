/*
 * img_smb.c - the bus 0 SMBus hosts and pointer port for NT 3.1-4.0.
 */
#include "ntdrv.h"
#include "padif.h"
#include "platsmb.h"
#include "platver.h"
#include "rdchsetrd.h"
#include "rdcrefuse.h"

ULONG UsbPollWantMs = 0;

static LONG References;
static volatile LONG ConnectPending = 1;
static PAD_PS2_IF Ps2;
static PFILE_OBJECT Ps2File;
static BOOLEAN OwnsPad;
static BOOLEAN CheckedPs2, SmbRefused;
#ifdef RDC_NT_STATUS
static KEVENT SmbWorker;

static void LockSmb(void)
{
    KeWaitForSingleObject(&SmbWorker, Executive, KernelMode, FALSE, NULL);
}

static void UnlockSmb(void)
{
    KeSetEvent(&SmbWorker, IO_NO_INCREMENT, FALSE);
}

#include "rdchstat.h"
#include "rdchreload.h"
#include "rdchctl_nt.h"

ULONG SmbStatusRows(struct rdch_st_row *Rows, ULONG Max);
ULONG SmbLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now);
BOOLEAN SmbStickHeld(void);

/* The engines read again by themselves (rdchsetrd.h). */
void NtReload(struct rdch_reload *R)
{
    if (!(R->took & RDCH_RL_G_STICK) || SmbRefused) return;
    LockSmb();
    if (SmbStickHeld()) R->flags |= RDCH_RL_F_LATER;
    UnlockSmb();
}

ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    ULONG count;

    if (SmbRefused) return 0;
    LockSmb();
    count = SmbLiveRows(Rows, Max, OsTimeMs());
    UnlockSmb();
    return count;
}

ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count;

    if (SmbRefused) return NtStatusRefusal(Rows, Max);
    LockSmb();
    count = SmbStatusRows(Rows, Max);
    UnlockSmb();
    return count;
}
#else
#define LockSmb() ((void)0)
#define UnlockSmb() ((void)0)
#endif

static const NT_INPUT_OPS InputOps = {
    NULL, NULL, NULL, NULL,
    NULL, NULL, HidMouseHasWheel, HidMouseButtons
};

static void Reference(void) { InterlockedIncrement(&References); }
static void Dereference(void) { InterlockedDecrement(&References); }

static void Notify(void)
{
    SmbusPs2Present();
    NtAtomicSwap(&ConnectPending, 1);
    OsWakeWorker();
}

static BOOLEAN GiveBack(void)
{
    if (!OwnsPad) return TRUE;
    if (!Ps2.GiveBack()) return FALSE;
    OwnsPad = FALSE;
    return TRUE;
}

static const PAD_SMB_IF Interface = {
    { sizeof(PAD_SMB_IF), PAD_IF_VERSION, Reference, Dereference },
    Notify, SmbusTouchpadTakeOver, GiveBack
};

static NTSTATUS Control(PIRP Irp)
{
    return NtPadQuery(Irp, SmbRefused ? NULL : &Interface.Header);
}

static void CheckPs2(void)
{
    PAD_PS2_IF peer;
    PFILE_OBJECT file;

    /* Check presence before the first poll, even before mouclass connects. */
    if (NtPadOpen(PAD_PS2_NAME, &peer.Header, sizeof(peer), &file)) {
        SmbusPs2Present();
        NtPadClose(&peer.Header, file);
    } else if (!NtServiceAbsentOrDisabled(
                   L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCPS2")) {
        SmbusPs2Present();     /* A system-start peer may still load after us. */
    } else if (NtI8042prtDisabled()) {
        SmbusHoldDirectProbe(FALSE);
    }
}

/* Run on the same thread as SmbusService. The PS/2 image calls back into
   TakeOver synchronously while it owns the aux port; no SMBus polling
   or resume work can run until this call has returned. */
static void Connect(void)
{
    const SMB_PS2_IO *io;

    if (!NtAtomicSwap(&ConnectPending, 0) || Ps2File != NULL) return;
    if (!NtPadOpen(PAD_PS2_NAME, &Ps2.Header, sizeof(Ps2), &Ps2File)) return;
    SmbusPs2Present();
    io = Ps2.PadIo != NULL ? Ps2.PadIo() : NULL;
    if (io != NULL && Ps2.HandOver != NULL && Ps2.GiveBack != NULL &&
        Ps2.HandOver(Interface.TakeOver)) {
        OwnsPad = TRUE;
        SmbusSetPs2GiveBack(Interface.GiveBack);
        SmbusPs2Resolved();
    } else {
        if (Ps2.PadIo != NULL && io == NULL) SmbusPs2Resolved();
        NtPadClose(&Ps2.Header, Ps2File);
        Ps2File = NULL;
    }
}

static void Init(PDRIVER_OBJECT Drv)
{
    RdcApplyLevel();
    SmbRefused = RdcRefusePlatNt(PLAT_IMAGE_NAME);
    if (SmbRefused) return;
#ifdef RDC_NT_STATUS
    KeInitializeEvent(&SmbWorker, SynchronizationEvent, TRUE);
#endif
    SmbusHoldDirectProbe(TRUE);
    NtInputRegisterOps(&InputOps);
    if (NT_SUCCESS(NtInputCreatePorts(Drv, FALSE))) {
        NtSmbClaimInit(Drv);
        SmbusReturnFailedPad();
        SmbusInit();
    } else {
        ConnectPending = 0;
        UsbLog(LOG_ERR, "smbus: could not create pointer port\n");
    }
}

static void Service(BOOLEAN Boot)
{
    if (SmbRefused) return;
    LockSmb();
    if (!CheckedPs2 && SmbHostCount != 0) {
        CheckedPs2 = TRUE;
        CheckPs2();
    }

    /* A port that mouclass has not opened cannot receive input yet.
       Keep the request pending and leave the running PS/2 pad alone. */
    if (SmbHostCount != 0 && NtInputPointerReady()) Connect();
    HidService();
    SmbusService();
    if (Ps2File != NULL && !OwnsPad) {
        SmbusSetPs2GiveBack(NULL);
        NtPadClose(&Ps2.Header, Ps2File);
        Ps2File = NULL;
    }
    UnlockSmb();
    if (!Boot) NtInputService();
}

static void SmbPoll(void)
{
    if (!SmbRefused) HidTick();
}

static void SmbSuspend(void)
{
    if (SmbRefused) return;
    LockSmb();
    SmbusSuspend();
    UnlockSmb();
}

static void SmbResume(void)
{
    if (SmbRefused) return;
    LockSmb();
    SmbusResume();
    UnlockSmb();
}

static void Shutdown(void)
{
    if (SmbRefused) return;
    LockSmb();
    SmbusShutdown();
#ifdef PLAT_SMB_LEGACY
    NtSmbShutdown();
#endif
    if (Ps2File != NULL) {
        if (!Interface.GiveBack()) UsbLog(LOG_ERR, "smbus: PS/2 pad did not answer at shutdown\n");
        SmbusSetPs2GiveBack(NULL);
        NtPadClose(&Ps2.Header, Ps2File);
        Ps2File = NULL;
    }
    UnlockSmb();
}

const PLAT_IMAGE PlatImage = {
    PLAT_IMAGE_NAME, PLAT_FILE_VERSION_STRING, PLAT_SERVICE_NAME,
    PAD_SMB_NAME, NULL,
    Init, Service, SmbPoll, SmbSuspend, SmbResume, Shutdown, NtInputIoctl, Control
};
