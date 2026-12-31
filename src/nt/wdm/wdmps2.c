/*
 * wdmps2.c - RDCPS2 upper filter of i8042prt's PS/2 mouse.
 * Reduced from WINUSB 1.4. The native pad protocol and mouclass path stay.
 * i8042prt owns the controller, keyboard and power policy. XP supplies an
 * interrupt object for detection; 2000 uses the ACK in the ISR hook.
 */
#include "wdm/wdm.h"
#include "mouse.h"
#include "ntwireclock.h"
#include "wh_transport.h"
#include "wh_host.h"
#include "tpoint.h"
#include "tpguest.h"
#include "stickscroll.h"

wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    if (host != PS2PAD_AUX_PORT) return WH_INVALID;
    (void)us;
    /* A synchronous i8042prt transaction has no sleepable retry point. */
    return WH_NOT_READY;
}

ULONG Ps2ProbeTimeMs(void)
{
    return Ps2NtWireMs();
}

/* The i8042prt filter has no SMBus ownership route. */
wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address,
                               wh_u32 caps, wh_u8 *route)
{
    (void)port; (void)family; (void)address; (void)caps; (void)route;
    return WH_UNSUPPORTED;
}
#include "platver.h"
#include "rdchsetrd.h"
#include "rdchset.h"
#include "rdchctl_nt.h"
#include "rdcrefuse.h"
#include "padids.h"
#include "ps2priv.h"
#include <ntdd8042.h>
#ifdef RDC_NT_STATUS
#include "rdchstat.h"
#include "rdchlive.h"
#include "rdchreload.h"
#endif

#ifndef MOUSE_HWHEEL
#define MOUSE_HWHEEL 0x0800 /* WDK 7.1 ntddmou.h */
#endif

#define RING                512
#define REPLIES             64

/* A FocalTech transaction of the worker (PASSIVE_LEVEL). While it owns the
   wire the hook queues every mouse byte for it; i8042prt's own set-up of the
   mouse takes the wire away. */
enum { WIRE_FREE, WIRE_OWNED, WIRE_LOST };

typedef VOID (*CLASS_SERVICE)(PDEVICE_OBJECT, PMOUSE_INPUT_DATA, PMOUSE_INPUT_DATA, PULONG);

typedef struct _PFLT {
    RDC_MOUSE_ROUTE Buttons;
    ULONG           Routed;             /* unconsumed prefix already seen by the channel */
    WDM_EXT        *X;
    LIST_ENTRY      Link;
    BOOLEAN         Hooked;
    BOOLEAN         Want;               /* the hook has something to do */
    BOOLEAN         Touchpad;           /* Ps2Touchpad: look for a pad, not only for a stick */
    UCHAR           Prev;               /* buttons of the last event */
    UCHAR           Id;                 /* i8042prt's mouse set-up, to restore a plain mouse */
    UCHAR           Rate, Res;
    volatile LONG   RestorePending;     /* owner framing unverified after changing mode */
    BOOLEAN         InvertWheel;
    CONNECT_DATA    Upper;              /* mouclass */
    PI8042_MOUSE_ISR UpperIsr;
    PVOID           UpperCtx;
    PKINTERRUPT     Int;
    volatile LONG   Native;             /* the touch pad runs in its own protocol */
    volatile LONG   Pending;            /* i8042prt (re)started the mouse: detect when it is done */
    volatile LONG   Kick;               /* Windows 2000: the ACK that starts the detection is due */
    volatile ULONG  ResetBytes;         /* bytes i8042prt took while resetting the mouse */
    ULONG           SeenBytes, QuietSince, KickMs;
    volatile UCHAR  ResetDebt;
    ULONG           ResetDebtSince;
    volatile ULONG  Head, Tail;
    UCHAR           Ring[RING];
    ULONG           RingMs[RING];
    ULONG RingDrops[RING], DropsSeen;
    volatile ULONG Drops;
    ULONG           Events, Detections;
    int             Result;
#ifdef RDC_NT_STATUS
    volatile ULONG  PadStatus;          /* generation in the upper bits, fault in bit 0 */
    volatile ULONG  StickStatus;        /* generation of a TrackPoint alone on the port; 0: none */
    volatile LONG   DetectSeq;          /* odd while a detection rewrites Pad (Status reads) */
    ULONG           RingEpoch[RING];
#endif
    /* Record 0027 section 3.2. The gate's stored answer is Pad.Gate. */
    WH_PS2_IDENTITY Identity;           /* the ids read at the attach, the system strings later */
    BOOLEAN         SystemKnown;        /* the system strings are complete, or given up */
    ULONG           AttachMs, SystemMs; /* the attach, and the last look for the strings */
    volatile UCHAR  Gate;               /* Pad.Gate for the hook: Pad is rewritten under a transaction */
    KSPIN_LOCK      WireLock;           /* the hook against Sync */
    volatile UCHAR  Wire;               /* WIRE_* */
    volatile MOUSE_STATE *OwnerState;   /* i8042prt's state of the mouse, from the hook */
    volatile BOOLEAN OwnerLeft;         /* it gave its set-up up in the middle */
    volatile ULONG  ReplyHead, ReplyTail;
    UCHAR           Replies[REPLIES];
    ULONG           ReplyMs[REPLIES];
    volatile LONG   BareHold;           /* owned bare: no delivery until the recovery has completed */
    volatile LONG   BareAsked;          /* a recovery is due and has not run */
    UCHAR           BareTries;          /* failed recoveries since the owner's last restart */
    UCHAR           BareFault;          /* PS2_BARE_*, the last failure */
    UCHAR           BareLast;           /* the byte before, while given up: AA 00 asks again */
    volatile LONG   OwnerBat;           /* i8042prt reset the mouse and waits for its self test */
    PS2_MOUSE       Bare;               /* three-byte decoder of the owned bare stream */
    PS2_RESET_WATCH Watch;              /* the native FocalTech stream */
    volatile LONG   LogDue;             /* a detection ran: the worker logs it */
    ULONG           PutOff;             /* probes put off in a row (issue 0009) */
    volatile LONG   PutOffDue;          /* given up: the worker logs it */
    ULONG           Hist[16];           /* the last bytes of the hook: state << 8 | byte (log) */
    ULONG           NHist;
    ULONG           HistUsed;
    TP_SETTINGS     StickSet;           /* read at attach: the restore runs synchronized */
    TP_INFO         StickTp;            /* the TrackPoint found by the last restore */
    TP_INFO         GuestTp;            /* the one behind the pad's pass-through port */
    STICK_SCROLL    Scroll;             /* the lone stick's middle button */
    BOOLEAN         PressRouted;        /* the press of its click has been to the channel */
    USHORT          PressFlags;         /* what the channel left of it */
    volatile LONG   Closed;             /* stopped or suspended: no detection starts */
    volatile LONG   Owed;               /* one was turned down for that: make it after the resume */
    volatile LONG   InHook;             /* a detection runs in the hook */
    PS2PAD          Pad;
} PFLT;

static PFLT *ActivePad;
static LIST_ENTRY Pads;

/* i8042prt's reset self test can take this long; its set-up then goes on
   without a pause. */
#define OWNER_BAT_MS    2500
/* i8042prt resends a reset ten times, 1.5 s apart, and then keeps the state. */
#define OWNER_LEFT_MS   20000
#define BARE_TRIES      3
/* The kernel fills the system strings in while it starts its devices, perhaps
   after this one. */
#define SYSTEM_LOOK_MS  250
#define SYSTEM_GIVE_UP  120000
/* AA 00 on the owned bare stream: a third byte this close completes a packet. */
#define BARE_GAP_MS     40

#ifdef RDC_NT_STATUS
static LONG StatusGeneration;

static void RecordPadDetection(PFLT *Filter, BOOLEAN Fault)
{
    ULONG generation;

    /* The VMware mouse is a mouse here too: no pad row (record 0027 section 7). */
    if (Filter->Pad.Proto == PS2PAD_VMMOUSE) {
        Filter->PadStatus = 0;
        return;
    }

    do {
        generation = (ULONG)InterlockedIncrement(&StatusGeneration) & 0x7fffffffUL;
    } while (generation == 0);
    Filter->PadStatus = (generation << 1) | Fault;
}

/* One Status sample of the active filter; FALSE when a detection ran
   meanwhile. The rows come from one detection: generation, route, faults,
   stick evidence and activity (record 0013, section 14.1). */
static BOOLEAN StatusSample(PFLT *f, ULONG Max, ULONG now, struct rdch_st_row *Rows, ULONG *Count)
{
    LONG seq = f->DetectSeq;
    ULONG status;
    BOOLEAN native, hasStick;
    struct rdch_st_row row = { 1, 0, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT,
                               RDCH_ST_R_ACTIVITY_UNAVAILABLE, 0, 0, 0 };
    struct rdch_st_row stick;

    *Count = 0;
    if (seq & 1) return FALSE;
    status = f->PadStatus;
    if (status == 0) {
        /* A TrackPoint alone on the port, served through i8042prt: one stick
           row, so that Settings offers its settings (record 0013, s14.1). */
        ULONG alone = f->StickStatus;

        if (Max == 0 || f->Native || !alone || (f->StickTp.Start & TP_START_LOST))
            return f->DetectSeq == seq;
        row.kind = RDCH_ST_KIND_STICK;
        row.generation = alone;
        if (f->RestorePending || f->ResetDebt) {
            row.state |= RDCH_ST_S_FAULT_OR_REFUSED;
            row.reason |= RDCH_ST_R_DEVICE_FAULT;
        } else if (f->X->Active && !f->X->Sleeping && !f->X->Gone) {
            row.state |= RDCH_ST_S_ENABLED;
        }
        if (f->DetectSeq != seq || f->PadStatus != status || f->StickStatus != alone) return FALSE;
        Rows[0] = row;
        *Count = 1;
        return TRUE;
    }
    native = f->Native != 0;
    row.generation = status >> 1;
    /* An owner whose framing is unverified, or a reset still owed, is a fault. */
    if ((status & 1) || f->RestorePending || f->ResetDebt) {
        row.state |= RDCH_ST_S_FAULT_OR_REFUSED;
        row.reason |= RDCH_ST_R_DEVICE_FAULT;
    } else if (native && f->X->Active && !f->X->Sleeping && !f->X->Gone) {
        row.state |= RDCH_ST_S_ENABLED;
    }
    if (native) {
        row.reason &= ~RDCH_ST_R_ACTIVITY_UNAVAILABLE;
        row.state |= RDCH_ST_S_ACTIVITY_AVAILABLE;
        if ((row.state & RDCH_ST_S_ENABLED) && f->Pad.Ptp.PrevN != 0 &&
            f->Pad.FrameEpoch == NtStatusConsoleEpoch(NULL))
            row.state |= RDCH_ST_S_TOUCHING;
    }
    /* The stick shares the pad's route, generation, Enabled and faults,
       also while an i8042prt reset leaves the route relative. */
    hasStick = Max > 1 && Ps2PadHasStick(&f->Pad);
    stick = row;
    stick.kind = RDCH_ST_KIND_STICK;
    stick.state &= ~RDCH_ST_S_TOUCHING;
    if (hasStick && (stick.state & RDCH_ST_S_ENABLED) &&
        Ps2StickTouching(&f->Pad, now) &&
        f->Pad.StickEpoch == NtStatusConsoleEpoch(NULL))
        stick.state |= RDCH_ST_S_TOUCHING;
    if (f->DetectSeq != seq || f->PadStatus != status) return FALSE;
    Rows[0] = row;
    *Count = 1;
    if (hasStick) {
        Rows[1] = stick;
        *Count = 2;
    }
    return TRUE;
}

/* The last coherent sample, kept for a read that cannot get one. WdmLock. */
static PFLT *LastSampleFilter;
static struct rdch_st_row LastSample[2];
static ULONG LastSampleCount;

/* Under WdmLock, for the filter that has the port. */
static ULONG SampleRows(struct rdch_st_row *Rows, ULONG Max, ULONG now)
{
    ULONG count = 0, tries, i;
    PFLT *f = ActivePad;

    if (Max != 0 && f != NULL) {
        for (tries = 0; tries < 8; ++tries)
            if (StatusSample(f, Max, now, Rows, &count)) break;
        if (tries < 8) {
            LastSampleFilter = f;
            LastSampleCount = count;
            for (i = 0; i < count; ++i) LastSample[i] = Rows[i];
        } else {
            /* Detection keeps running: repeat the last coherent rows without
               activity rather than publish an unchecked mix. */
            count = 0;
            if (LastSampleFilter == f)
                for (i = 0; i < LastSampleCount && i < Max; ++i) {
                    /* a stick alone only while that identification still stands */
                    if (i == 0 && LastSample[0].kind == RDCH_ST_KIND_STICK &&
                        LastSample[0].generation != f->StickStatus) break;
                    Rows[i] = LastSample[i];
                    Rows[i].state &= ~(RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE);
                    count = i + 1;
                }
        }
    }
    return count;
}

ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    /* Read the clock before the lock: OsTimeMs takes its own lock. */
    ULONG count, now = OsTimeMs();

    WdmLock();
    count = SampleRows(Rows, Max, now);
    WdmUnlock();
    return NtStatusAppendRefusal(Rows, Max, count);
}

/* Record 0047. One filter serves the port, so its data is here and not in
   the filter. LiveRel: what i8042prt's own packets gave. */
static struct rdch_live_data LivePad, LiveRel;
static ULONG LivePackets;
static UCHAR LiveRelButtons;
/* i8042prt gives its packets under a lock of its own. This one is taken only
   while a program asks. */
static KSPIN_LOCK LiveRelLock = 0;

static void LivePacket(const MOUSE_INPUT_DATA *Packet)
{
    USHORT flags = Packet->ButtonFlags;
    LONG detents = (SHORT)Packet->ButtonData / 120;
    BOOLEAN absolute = (BOOLEAN)((Packet->Flags & MOUSE_MOVE_ABSOLUTE) != 0);
    ULONG now;
    KIRQL old;
    unsigned i;

    if (!RDCH_LIVE_ON(&rdch_live) || NtStatusConsoleEpoch(NULL) != rdch_live.epoch) return;
    now = OsTimeMs();
    KeAcquireSpinLock(&LiveRelLock, &old);
    /* The packets give changes. A button held since before is seen when it moves. */
    if (LiveRel.period != rdch_live.period) LiveRelButtons = 0;
    for (i = 0; i < 5; i++) {
        if (flags & (1U << (2 * i))) LiveRelButtons |= (UCHAR)(1 << i);
        if (flags & (2U << (2 * i))) LiveRelButtons &= (UCHAR)~(1 << i);
    }
    rdch_live_pointer(&rdch_live, &LiveRel, now, LiveRelButtons, absolute ? 0 : Packet->LastX,
                      absolute ? 0 : Packet->LastY, (flags & UMOU_WHEEL) ? detents : 0,
                      (flags & MOUSE_HWHEEL) ? detents : 0);
    KeReleaseSpinLock(&LiveRelLock, old);
}

static void LiveRelFill(struct rdch_live_row *Row, ULONG Now)
{
    KIRQL old;

    KeAcquireSpinLock(&LiveRelLock, &old);
    rdch_live_fill(Row, &rdch_live, &LiveRel, Now);
    Row->hw_buttons = LiveRel.period == rdch_live.period ? LiveRelButtons : 0;
    KeReleaseSpinLock(&LiveRelLock, old);
}

static BOOLEAN StickHeld(const PFLT *F)
{
    return (BOOLEAN)(F->Scroll.Held || F->PressRouted || F->Routed || F->Pad.StickMid ||
                     ((F->Prev | F->Pad.StickButtons) & 4));
}

void NtReload(struct rdch_reload *R)
{
    PFLT *f;

    WdmLock();
    f = ActivePad;
    /* Without the pad detection and a stick value the port is not looked at, so a
       stick that is to scroll now is found by the next start. */
    if (f != NULL && !f->Want && !f->Touchpad && f->Gate == PS2_GATE_OPEN && OsGetConfig("Ps2", 2) != 0 &&
        RdcGetConfig(RDC_SET_StickMiddleScroll, RDC_SET_StickMiddleScroll_DEFAULT))
        rdch_reload_wait(R, RDC_SET_StickMiddleScroll, 0, RDCH_RL_WAIT_RESTART);
    if (f != NULL && (R->took & RDCH_RL_G_STICK) && StickHeld(f)) R->flags |= RDCH_RL_F_LATER;
    WdmUnlock();
}

ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    struct rdch_st_row status[2];
    ULONG count, i, tries, n = 0, now = OsTimeMs();
    PFLT *f;

    WdmLock();
    f = ActivePad;
    count = SampleRows(status, 2, now);
    for (i = 0; i < count && n < Max; i++) {
        const struct rdch_st_row *st = &status[i];
        struct rdch_live_row *row = &Rows[n];

        ++n;
        /* The poll decodes without this lock: a frame taken meanwhile is
           read again, and the fourth time as it is. */
        for (tries = 0; tries < 4; tries++) {
            ULONG packets = *(volatile ULONG *)&f->Pad.Packets;

            rdch_live_row(row, st->id, st->generation, st->kind, (st->state & RDCH_ST_S_ENABLED) != 0);
            if (st->kind == RDCH_ST_KIND_STICK) {
                const TP_INFO *tp = f->Native ? &f->GuestTp : &f->StickTp;

                if (f->Native) {
                    rdch_live_fill(row, &rdch_live, &Ps2StickLive, now);
                    row->hw_buttons = (ULONG)(f->Pad.StickButtons | (f->Pad.StickMid ? 4 : 0));
                } else {
                    LiveRelFill(row, now);
                }
                row->flags |= RDCH_LV_S_HW_BUTTONS;
                if (tp->Variant == TP_VARIANT_IBM) row->flags |= RDCH_LV_S_IBM_STICK;
            } else if (st->state & RDCH_ST_S_ACTIVITY_AVAILABLE) {
                rdch_live_fill(row, &rdch_live, &LivePad, now);
                PtpLive(&f->Pad.Ptp, row, (BOOLEAN)((st->state & RDCH_ST_S_TOUCHING) != 0));
                if (Ps2PadHasPressure(&f->Pad)) {
                    row->flags |= RDCH_LV_S_PRESSURE;
                    row->pressure_max = f->Pad.Proto == PS2PAD_SYNAPTICS ? 255 : 127;
                    if (row->contacts) row->c[0].pressure = f->Pad.Pressure;
                }
            }
            if (packets == *(volatile ULONG *)&f->Pad.Packets) break;
        }
    }
    if (f != NULL && n == 0 && Max != 0 && f->X->Active && !f->X->Sleeping && !f->X->Gone) {
        BOOLEAN absolute = (BOOLEAN)(f->Native != 0);

        rdch_live_row(Rows, RDCH_LV_ID_MOUSE, f->Detections + 1, RDCH_LV_KIND_MOUSE, 1);
        if (absolute) {
            rdch_live_fill(Rows, &rdch_live, &LivePad, now);
            Rows->hw_buttons = f->Prev;
        } else {
            LiveRelFill(Rows, now);
        }
        Rows->flags |= RDCH_LV_S_HW_BUTTONS;
        n = 1;
    }
    WdmUnlock();
    return n;
}
#endif

/* ------------------------------------------------------------------ */
/* polled access to the mouse (at the controller's interrupt level)    */
/* ------------------------------------------------------------------ */
static BOOLEAN WaitIn(void)
{
    ULONG i;
    for (i = 0; i < 20000; i++) {
        if (!(READ_PORT_UCHAR((PUCHAR)0x64) & 0x02)) return TRUE;
        KeStallExecutionProcessor(1);
    }
    return FALSE;
}

/* The probes poll the data port, so the keyboard interface is shut while they
   run (issue 0009), and they are put off while a byte of the keyboard waits:
   that one is i8042prt's to read. There is one controller. */
static BOOLEAN KbdOwed;             /* AEh may not have been taken */
/* So many probes in a row, at least 500 ms apart, are put off before the pad is
   given up. A byte i8042prt reads is gone in microseconds, so typing does not
   come near it. */
#define PUT_OFF_MAX 20

/* For the controller's own commands a stall is waited out, ten times as long as
   for a byte. */
static BOOLEAN KbdWait(void)
{
    ULONG i;

    for (i = 0; i < 10; i++) {
        if (WaitIn()) return TRUE;
    }
    return FALSE;
}

/* AEh is sent even to a busy controller, which may drop it: then the worker
   sends it again, for a dead keyboard is worse than any late byte. */
static void KeyboardOpen(void)
{
    BOOLEAN busy = !KbdWait();

    WRITE_PORT_UCHAR((PUCHAR)0x64, 0xAE);
    KbdOwed = (BOOLEAN)(busy || !KbdWait());
}

static BOOLEAN NTAPI KeyboardOwed(PVOID Ctx)
{
    (void)Ctx;
    if (WaitIn()) KeyboardOpen();
    return TRUE;
}

/* FALSE: no probe now, and the interface is open. Behind ADh no new byte of the
   keyboard arrives, so one that is not there then never reaches the probe. */
static BOOLEAN KeyboardHold(void)
{
    UCHAR st;

    if (!KbdWait()) return FALSE;
    WRITE_PORT_UCHAR((PUCHAR)0x64, 0xAD);
    if (KbdWait()) {
        st = READ_PORT_UCHAR((PUCHAR)0x64);
        if ((st & 0x21) != 0x01) return TRUE;
    }
    KeyboardOpen();
    return FALSE;
}

static int AuxRead(void *Ctx, ULONG Ms)
{
    ULONG i;
    (void)Ctx;
    for (i = 0; i < Ms * 100; i++) {
        UCHAR st = READ_PORT_UCHAR((PUCHAR)0x64);
        if (st & 0x01) {
            UCHAR b = READ_PORT_UCHAR((PUCHAR)0x60);
            if (st & 0x20) return b;
            /* a keyboard byte: none arrives with the interface shut */
            continue;
        }
        KeStallExecutionProcessor(10);
    }
    return -1;
}

/* B is sent up to Sends times while the mouse asks for it again. */
static int AuxSendReply(void *Ctx, UCHAR B, int Sends)
{
    int r = -1, t, n;
    for (t = 0; t < Sends; t++) {
        if (!WaitIn()) return -1;
        WRITE_PORT_UCHAR((PUCHAR)0x64, 0xD4);
        if (!WaitIn()) return -1;
        WRITE_PORT_UCHAR((PUCHAR)0x60, B);
        for (n = 0; n < 8; n++) {                       /* stray bytes (a late AA 00, a packet) skipped */
            r = AuxRead(Ctx, 100);
            if (r < 0 || r == 0xFA || r == 0xFE || r == 0xFC) break;
        }
        if (r != 0xFE) break;
    }
    return r;
}

static BOOLEAN AuxSend(void *Ctx, UCHAR B)
{
    return (BOOLEAN)(AuxSendReply(Ctx, B, 3) == 0xFA);
}

/* A synchronized reset has the historical BAT and optional ID slots.
 * Family probes use this same transport, so no failure-tail wait can
 * extend a reset initiated inside Ps2PadDetect. */
typedef enum { AUX_REPLY, AUX_BAT, AUX_ID, AUX_RESET_DONE } AUX_REPLY_SLOT;

typedef struct {
    PFLT *filter;
    AUX_REPLY_SLOT slot;
} AUX_PROBE;

static void ResetDebt(PFLT *filter, UCHAR slot)
{
    filter->ResetDebtSince = Ps2NtWireMs();
    filter->ResetDebt = slot;
}

static BOOLEAN ResetDebtPending(const PFLT *filter)
{
    return (BOOLEAN)(filter->ResetDebt && Ps2NtWireMs() - filter->ResetDebtSince < 2700);
}

static BOOLEAN ProbeTransmit(AUX_PROBE *probe, UCHAR byte, int sends)
{
    int reply = AuxSendReply(NULL, byte, sends);

    probe->slot = byte == 0xFF ? AUX_BAT : AUX_REPLY;
    if (byte == 0xFF && reply < 0)
        ResetDebt(probe->filter, AUX_BAT);
    return (BOOLEAN)(reply == 0xFA);
}

static BOOLEAN ProbeSend(void *ctx, UCHAR byte)
{
    return ProbeTransmit(ctx, byte, 3);
}

static BOOLEAN WireSend(void *ctx, UCHAR byte);
static int WireSendReply(PFLT *F, UCHAR B, int Sends);

/* Every other probe of this image runs on ProbeSend. */
wh_s32 wh_ps2_send_once(const PS2PAD_IO *transaction, wh_u8 byte)
{
    if (transaction->Send == WireSend)
        return WireSendReply(transaction->Ctx, byte, 1) == 0xFA ? WH_OK : WH_NACK;
    return ProbeTransmit(transaction->Ctx, byte, 1) ? WH_OK : WH_NACK;
}

static int ProbeRead(void *ctx, ULONG ms)
{
    AUX_PROBE *probe = ctx;
    int byte;

    switch (probe->slot) {
    case AUX_BAT:
        byte = AuxRead(NULL, 2500);
        probe->slot = byte == 0xAA ? AUX_ID : AUX_RESET_DONE;
        if (byte != 0xAA && byte != 0xFC) ResetDebt(probe->filter, AUX_BAT);
        return byte;
    case AUX_ID:
        probe->slot = AUX_RESET_DONE;
        byte = AuxRead(NULL, 200);
        if (byte != 0) ResetDebt(probe->filter, AUX_ID);
        return byte;
    case AUX_RESET_DONE:
        return -1;
    default:
        return AuxRead(NULL, ms);
    }
}

static BOOLEAN ResetAux(const PS2PAD_IO *io)
{
    WH_PS2_RESET result;

    return (BOOLEAN)(wh_ps2_reset(io, &result) == WH_OK);
}

static void Out(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan);
void VmwHostStart(void);                /* vmwhost.c */
static void OutAbs(void *Ctx, UCHAR Buttons, ULONG X, ULONG Y, SHORT Wheel);

static int OwnerKnock(const PS2PAD_IO *io, UCHAR middle)
{
    if (!io->Send(io->Ctx, 0xF3) || !io->Send(io->Ctx, 200) ||
        !io->Send(io->Ctx, 0xF3) || !io->Send(io->Ctx, middle) ||
        !io->Send(io->Ctx, 0xF3) || !io->Send(io->Ctx, 80)) return -1;
    return Ps2MouseIdentify(io);
}

static BOOLEAN RestoreOwner(PFLT *F, const PS2PAD_IO *io)
{
    int id = 0;
    BOOLEAN lost = (BOOLEAN)((F->StickTp.Start & TP_START_LOST) != 0);

    if (!ResetAux(io)) goto retry;
    /* Keep the synchronized work within the historical command sequence.
       The verified reset already established ID zero and 1:1 scaling. */
    if (F->Id >= 3) {
        id = OwnerKnock(io, 100);
        if (id == 3 && F->Id == 4) id = OwnerKnock(io, 200);
    }
    if (id != F->Id) goto retry;
    /* Record 0027, section 9: the TrackPoint set-up after each reset, before
       the owner's rate and resolution, as Linux's reconnect orders it. */
    F->StickTp.Variant = F->StickTp.Start = 0;
#ifdef RDC_NT_STATUS
    F->StickStatus = 0;
#endif
    F->Scroll.Held = 0;
    /* A stick lost inside its set-up is reset and goes on as a mouse. When
       that reset fails, the next restore leaves the set-up out: a device that
       only fails there must not lose its pointer over it. */
    if (id == 0 && !lost && TpDetect(io, &F->StickTp)) {
#ifdef RDC_NT_STATUS
        ULONG generation;
        do {
            generation = (ULONG)InterlockedIncrement(&StatusGeneration) & 0x7fffffffUL;
        } while (generation == 0);
        F->StickStatus = generation;
#endif
        if (!TpStart(io, &F->StickTp, &F->StickSet) &&
            (F->StickTp.Start & TP_START_LOST) && !ResetAux(io)) goto retry;
    }
    if (!io->Send(io->Ctx, 0xF3) || !io->Send(io->Ctx, F->Rate) ||
        !io->Send(io->Ctx, 0xE8) || !io->Send(io->Ctx, F->Res) || !io->Send(io->Ctx, 0xF4))
        goto retry;
    F->StickTp.Start &= (UCHAR)~TP_START_LOST;
    F->ResetDebt = 0;                   /* of the reset that was not answered */
    F->RestorePending = 0;
    F->LogDue = 1;
    return TRUE;

retry:
    F->ResetBytes++;
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* FocalTech: the probe gate and the owned bare mouse (record 0027)     */
/* ------------------------------------------------------------------ */
/* The stored answer of FilterAttach: safe on the synchronized probe path. */
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    /* The active filter is the only one that probes. The gate does not ask
       here: FilterAttach answers it from the identity of its own device. */
    if (port != PS2PAD_AUX_PORT || ActivePad == NULL) return WH_ABSENT;
    *id = ActivePad->Identity;
    return id->pnp[0][0] || id->manufacturer[0] || id->product[0] || id->board[0] ? WH_OK : WH_ABSENT;
}

static NTSTATUS OpenMouseEnumKey(HANDLE Parent, PUNICODE_STRING Name,
                                 ACCESS_MASK Access, PHANDLE Key);

/* The PnP ids of the mouse, hardware ids first. */
static void ReadPnpIds(PDEVICE_OBJECT Pdo, WH_PS2_IDENTITY *Id)
{
    static const DEVICE_REGISTRY_PROPERTY props[] = { DevicePropertyHardwareID, DevicePropertyCompatibleIDs };
    char ids[PAD_IDS_MAX][WH_PS2_PNP_CHARS];
    int count = 0, ps2 = 0, i;
    ULONG bytes, p;
    PVOID data;

    for (p = 0; p < sizeof(props) / sizeof(props[0]); p++) {
        if (IoGetDeviceProperty(Pdo, props[p], 0, NULL, &bytes) != STATUS_BUFFER_TOO_SMALL || !bytes) continue;
        data = OsAlloc(bytes);
        if (data == NULL) continue;
        if (NT_SUCCESS(IoGetDeviceProperty(Pdo, props[p], bytes, data, &bytes)))
            count = PadIdsAppend(ids, count, (const unsigned short *)data, bytes / sizeof(WCHAR), &ps2, NULL);
        OsFree(data);
    }
    for (i = 0; i < count && i < WH_PS2_PNP_IDS; i++) RtlCopyMemory(Id->pnp[i], ids[i], WH_PS2_PNP_CHARS);
}

/* The system strings the kernel keeps in the registry (Windows Vista and 7;
   the key is absent before). It is volatile, made at each start, and was
   found missing at this filter's attach. TRUE when every string is there; an
   empty one counts, a machine may leave it blank. */
static BOOLEAN ReadSystemStrings(WH_PS2_IDENTITY *Id)
{
    static const WCHAR *const names[] = { L"SystemManufacturer", L"SystemProductName", L"BaseBoardProduct" };
    char *text[3];
    union {
        KEY_VALUE_PARTIAL_INFORMATION Info;
        WCHAR Space[128];
    } value;
    const ULONG header = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
    UNICODE_STRING name;
    ULONG bytes, i, k, chars, there = 0;
    HANDLE key;

    text[0] = Id->manufacturer;
    text[1] = Id->product;
    text[2] = Id->board;
    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\Hardware\\Description\\System\\BIOS");
    if (!NT_SUCCESS(OpenMouseEnumKey(NULL, &name, KEY_QUERY_VALUE, &key))) return FALSE;
    for (i = 0; i < 3; i++) {
        RtlInitUnicodeString(&name, names[i]);
        if (!NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation, &value, sizeof(value), &bytes)) ||
            bytes < header || bytes > sizeof(value) || value.Info.Type != REG_SZ ||
            value.Info.DataLength > bytes - header) continue;
        there++;
        chars = value.Info.DataLength / sizeof(WCHAR);
        for (k = 0; k < chars && k < WH_PS2_DMI_CHARS - 1; k++) {
            WCHAR c = ((const WCHAR *)value.Info.Data)[k];

            if (!c) break;
            text[i][k] = c < 0x20 || c > 0x7E ? '?' : (char)c;
        }
        text[i][k] = 0;
    }
    ZwClose(key);
    return (BOOLEAN)(there == 3);
}

typedef struct {
    PFLT *Filter;
    PKSYNCHRONIZE_ROUTINE Routine;
    PVOID Ctx;
} LOCKED;

static BOOLEAN NTAPI Locked(PVOID Ctx)
{
    const LOCKED *l = (const LOCKED *)Ctx;
    BOOLEAN result;

    KeAcquireSpinLockAtDpcLevel(&l->Filter->WireLock);
    result = l->Routine(l->Ctx);
    KeReleaseSpinLockFromDpcLevel(&l->Filter->WireLock);
    return result;
}

/* Run Routine against the hook, which holds WireLock over everything it
   decides about a byte. Windows 2000 names no interrupt object: there the raised
   level keeps the interrupt off this processor and the lock keeps the hook on
   another one out. */
static BOOLEAN Sync(PFLT *F, PKSYNCHRONIZE_ROUTINE Routine, PVOID Ctx)
{
    LOCKED l;
    KIRQL old;
    BOOLEAN result;

    l.Filter = F;
    l.Routine = Routine;
    l.Ctx = Ctx;
    if (F->Int != NULL) return KeSynchronizeExecution(F->Int, Locked, &l);
    KeRaiseIrql(HIGH_LEVEL, &old);
    result = Locked(&l);
    KeLowerIrql(old);
    return result;
}

static BOOLEAN SameSystem(const WH_PS2_IDENTITY *A, const WH_PS2_IDENTITY *B)
{
    ULONG i;

    for (i = 0; i < WH_PS2_DMI_CHARS; i++)
        if (A->manufacturer[i] != B->manufacturer[i] || A->product[i] != B->product[i] ||
            A->board[i] != B->board[i]) return FALSE;
    return TRUE;
}

typedef struct {
    PFLT *Filter;
    const WH_PS2_IDENTITY *Identity;
} SYSTEM_STRINGS;

/* A detection reads the identity on the synchronized path. */
static BOOLEAN NTAPI SetSystemStrings(PVOID Ctx)
{
    const SYSTEM_STRINGS *s = (const SYSTEM_STRINGS *)Ctx;

    RtlCopyMemory(s->Filter->Identity.manufacturer, s->Identity->manufacturer, WH_PS2_DMI_CHARS);
    RtlCopyMemory(s->Filter->Identity.product, s->Identity->product, WH_PS2_DMI_CHARS);
    RtlCopyMemory(s->Filter->Identity.board, s->Identity->board, WH_PS2_DMI_CHARS);
    return TRUE;
}

/* Worker, from before the first detection until every string is there: the
   kernel writes them one by one. A family they name whose device was already
   found to be a plain mouse is detected again. */
static void LateSystemStrings(PFLT *F, ULONG Now)
{
    WH_PS2_IDENTITY id;
    SYSTEM_STRINGS strings;

    if (F->SystemKnown || Now - F->SystemMs < SYSTEM_LOOK_MS) return;
    F->SystemMs = Now;
    RtlZeroMemory(&id, sizeof(id));
    F->SystemKnown = (BOOLEAN)(ReadSystemStrings(&id) || Now - F->AttachMs >= SYSTEM_GIVE_UP);
    if (SameSystem(&id, &F->Identity)) return;
    strings.Filter = F;
    strings.Identity = &id;
    Sync(F, SetSystemStrings, &strings);
    UsbLog(LOG_INFO, "ps2 filter: system name read %u ms after the attach\n", Now - F->AttachMs);
    if (F->Gate == PS2_GATE_OPEN && F->Detections && !F->Native &&
        ((F->Touchpad && Ps2LifebookListed(&F->Identity)) || Ps2VmwareListed(&F->Identity))) {
        F->QuietSince = Now;
        F->Pending = 1;
    }
}

/* Stop delivery until a recovery has completed. Drops moves so that the
   poll clears its partial frame. Interrupt or DISPATCH level. */
static void BareAsk(PFLT *F)
{
    F->BareHold = 1;
    F->BareAsked = 1;
    F->Drops++;
    F->ResetBytes++;
    F->Pending = 1;
}

/* i8042prt set the mouse up again, or will after a resume. */
static void BareOwnerRestart(PFLT *F)
{
    F->BareTries = 0;
    BareAsk(F);
}

/* The worker's transaction with a FocalTech pad. A self test takes up to
   2.5 s, so the replies are waited for at PASSIVE_LEVEL with the interrupts
   running: the hook hands them over, and the port is only written here, one
   byte at a time against the interrupt. The keyboard's bytes stay with
   i8042prt. */
static BOOLEAN Usable(const PFLT *F)
{
    const volatile WDM_EXT *x = F->X;   /* PnP changes them meanwhile */

    return (BOOLEAN)(x->Active && !x->Sleeping && !x->Gone);
}

/* i8042prt is in a set-up of its own. */
static BOOLEAN OwnerBusy(PFLT *F)
{
    volatile MOUSE_STATE *owner = F->OwnerState;

    if (owner != NULL && (*owner == MouseResetting || *owner == MouseExpectingACK))
        return (BOOLEAN)!F->OwnerLeft;
    F->OwnerLeft = 0;
    return FALSE;
}

/* Under Sync, right before every port write of the worker. i8042prt names its
   state before it writes the first byte of a set-up, and the hook only learns of
   it from the reply, so the state is read here. What stays open is i8042prt
   beginning on another processor between this look and the port write behind it:
   it writes a reset without the interrupt lock. That garbles its command; its
   own 1.5 s watchdog sends the reset again, and ours follows once it is quiet.
   In the same way one port write can be under way when the removal begins. */
static BOOLEAN MayWrite(PFLT *F)
{
    if (F->ResetBytes == F->SeenBytes && Usable(F) && !F->Closed && !OwnerBusy(F)) return TRUE;
    F->Pending = 1;
    return FALSE;
}

static BOOLEAN NTAPI WireTake(PVOID Ctx)
{
    PFLT *F = (PFLT *)Ctx;

    if (!MayWrite(F)) return FALSE;
    F->ReplyHead = F->ReplyTail = 0;
    F->BareAsked = 0;
    F->BareLast = 0;
    F->Wire = WIRE_OWNED;
    return TRUE;
}

static BOOLEAN TakeByte(PFLT *F, UCHAR Byte, ULONG Now)
{
    ULONG n = (F->Head + 1) % RING;

    if (n == F->Tail) {
        F->Drops++;
        return FALSE;
    }
    F->Ring[F->Head] = Byte;
    F->RingMs[F->Head] = Now;
#ifdef RDC_NT_STATUS
    F->RingEpoch[F->Head] = NtStatusIsrEpoch();
#endif
    F->RingDrops[F->Head] = F->Drops;
    F->Head = n;
    return TRUE;
}

/* The pad reports from its Enable on: what came behind the acknowledgement
   starts the stream. FALSE when i8042prt took the mouse meanwhile. */
static BOOLEAN NTAPI WireServe(PVOID Ctx)
{
    PFLT *F = (PFLT *)Ctx;
    BOOLEAN owned = (BOOLEAN)(F->Wire == WIRE_OWNED);

    F->Wire = WIRE_FREE;
    if (!owned) return FALSE;
    F->Head = F->Tail = 0;
    while (F->ReplyTail != F->ReplyHead) {
        TakeByte(F, F->Replies[F->ReplyTail], F->ReplyMs[F->ReplyTail]);
        F->ReplyTail = (F->ReplyTail + 1) % REPLIES;
    }
    if (F->Gate == PS2_GATE_OWNED_BARE) F->BareHold = 0;
    else F->Native = 1;
    return TRUE;
}

/* The worker's wait for a busy controller, with the interrupts on. */
#define PORT_BUSY_MS    40
/* Between D4 and its byte the controller is waited for under the lock: once it
   has taken D4 it hands the next data byte to the mouse, and a keyboard command
   let in between would go there. It takes D4 in a small fraction of this. */
#define PORT_PAIR_US    20000

/* WRITE_BUSY: nothing was written. */
enum { WRITE_BUSY, WRITE_DONE, WRITE_STOPPED, WRITE_FAILED };

typedef struct {
    PFLT *Filter;
    UCHAR Byte;
    BOOLEAN Kick;                       /* Windows 2000: its ACK starts the detection */
    UCHAR Result;                       /* WRITE_* */
} PORT_BYTE;

static BOOLEAN InputFull(void)
{
    return (BOOLEAN)((READ_PORT_UCHAR((PUCHAR)0x64) & 0x02) != 0);
}

/* Under Sync. */
static UCHAR PortPair(PFLT *F, const PORT_BYTE *W)
{
    BOOLEAN full;
    ULONG us;

    if (!W->Kick && F->Wire != WIRE_OWNED) return WRITE_STOPPED;
    full = InputFull();
    if (!MayWrite(F)) return WRITE_STOPPED;
    if (full) return WRITE_BUSY;
    WRITE_PORT_UCHAR((PUCHAR)0x64, 0xD4);
    for (us = 0; (full = InputFull()) != FALSE && us < PORT_PAIR_US; us += 10) KeStallExecutionProcessor(10);
    /* The D4 is out, and the next byte into port 60h goes to the mouse whoever
       writes it: a stop, a sleep or a removal must not leave it to a keyboard
       byte of i8042prt's. Only a set-up of i8042prt's own, which begins with a
       D4 of its own, takes the pair over. A controller that has not taken the
       D4 within PORT_PAIR_US is one the pair cannot be completed on. */
    if (F->ResetBytes != F->SeenBytes || OwnerBusy(F)) {
        F->Pending = 1;
        return WRITE_STOPPED;
    }
    if (full) return WRITE_FAILED;
    WRITE_PORT_UCHAR((PUCHAR)0x60, W->Byte);
    if (W->Kick) F->Kick = 1;           /* only a byte that went out is acknowledged */
    return WRITE_DONE;
}

static BOOLEAN NTAPI PortWriteLocked(PVOID Ctx)
{
    PORT_BYTE *w = (PORT_BYTE *)Ctx;

    w->Result = PortPair(w->Filter, w);
    if (w->Result == WRITE_STOPPED && !w->Kick)
        w->Filter->Wire = WIRE_LOST;    /* for good: the next transaction starts anew */
    return (BOOLEAN)(w->Result == WRITE_DONE);
}

/* Worker, PASSIVE_LEVEL. */
static UCHAR PortWrite(PFLT *F, UCHAR Byte, BOOLEAN Kick)
{
    PORT_BYTE w;
    ULONG start = Ps2NtWireMs(), waited;

    w.Filter = F;
    w.Byte = Byte;
    w.Kick = Kick;
    for (;;) {
        Sync(F, PortWriteLocked, &w);
        waited = Ps2NtWireMs() - start;
        if (w.Result != WRITE_BUSY || waited >= PORT_BUSY_MS) return w.Result;
        if (waited < 3) KeStallExecutionProcessor(50);
        else OsSleepMs(1);
    }
}

static int WireRead(void *Ctx, ULONG Ms)
{
    PFLT *F = (PFLT *)Ctx;
    ULONG start = Ps2NtWireMs();

    for (;;) {
        ULONG waited = Ps2NtWireMs() - start;
        UCHAR byte;

        if (F->ReplyTail != F->ReplyHead) {
            byte = F->Replies[F->ReplyTail];
            F->ReplyTail = (F->ReplyTail + 1) % REPLIES;
            return byte;
        }
        if (F->Wire != WIRE_OWNED) return -1;
        if (!Usable(F) || OwnerBusy(F)) {       /* that is no failure of the device */
            F->Wire = WIRE_LOST;
            F->Pending = 1;
            return -1;
        }
        if (waited >= Ms) return -1;
        /* An acknowledgement takes a millisecond or two, a sleep a clock tick. */
        if (waited < 3) KeStallExecutionProcessor(50);
        else OsSleepMs(1);
    }
}

/* As AuxSendReply. */
static int WireSendReply(PFLT *F, UCHAR B, int Sends)
{
    int r = -1, t, n;

    for (t = 0; t < Sends; t++) {
        if (PortWrite(F, B, FALSE) != WRITE_DONE) return -1;
        for (n = 0; n < 8; n++) {
            r = WireRead(F, 100);
            if (r < 0 || r == 0xFA || r == 0xFE || r == 0xFC) break;
        }
        if (r != 0xFE) break;
    }
    return r;
}

static BOOLEAN WireSend(void *Ctx, UCHAR B)
{
    return (BOOLEAN)(WireSendReply((PFLT *)Ctx, B, 3) == 0xFA);
}

/* Reset with AA 00 checked, then Enable; delivery goes on at the next packet
   boundary. A failure gives the device up until it announces a reset, or
   i8042prt restarts it. */
static BOOLEAN BareRecover(PFLT *F, const PS2PAD_IO *io)
{
    F->BareHold = 1;
    F->Gate = PS2_GATE_OWNED_BARE;
    F->BareFault = Ps2BareStart(&F->Pad, io);
    F->Pad.Out = Out;
    F->Pad.OutCtx = F;
    F->Pad.Proto = PS2PAD_NONE;
    F->Drops++;
    if (F->BareFault == PS2_BARE_OK && Sync(F, WireServe, F)) {
        F->BareTries = 0;
        F->LogDue = 1;
        return TRUE;
    }
    if (F->Wire == WIRE_OWNED) {        /* the device failed; i8042prt's restart is no failure */
        F->BareTries++;
        F->LogDue = 1;
    }
    F->Wire = WIRE_FREE;
    return FALSE;
}

/* No Status Request for the owner's parameters: there is no owner restore. */
static BOOLEAN DetectFocalTech(PFLT *F, const PS2PAD_IO *io)
{
    int id;

    F->Detections++;
    F->Pad.Info[0] = 0;
    id = Ps2MouseIdentify(io);          /* Linux's generic probe; no answer does not stop it */
    F->Id = (UCHAR)(id < 0 ? 0 : id);
    F->Rate = F->Res = 0;
    F->Result = Ps2PadDetectSynchronized(&F->Pad, io, Out, F);
    if (F->Result != PS2PAD_NONE && WireSend(F, 0xF4)) {
        F->Prev = 0;
        F->DropsSeen = F->Drops = 0;
        F->Watch.Pair = 0;
#ifdef RDC_NT_STATUS
        F->Pad.FrameEpoch = 0;
#endif
        if (Sync(F, WireServe, F)) {
            F->LogDue = 1;
#ifdef RDC_NT_STATUS
            RecordPadDetection(F, FALSE);
#endif
            return TRUE;
        }
        return FALSE;
    }
    F->Result = PS2PAD_NONE;
    if (F->Wire != WIRE_OWNED) {        /* i8042prt has the mouse: from the start once it is done */
        F->Wire = WIRE_FREE;
        return FALSE;
    }
    F->LogDue = 1;
#ifdef RDC_NT_STATUS
    RecordPadDetection(F, TRUE);
#endif
    F->BareTries = 0;
    return BareRecover(F, io);
}

/* Worker, PASSIVE_LEVEL. */
static void FocalTech(PFLT *F)
{
    PS2PAD_IO io;

    io.Ctx = F;
    io.Send = WireSend;
    io.Read = WireRead;
    if (!Sync(F, WireTake, F)) return;
#ifdef RDC_NT_STATUS
    InterlockedIncrement(&F->DetectSeq);
#endif
    if (F->Gate == PS2_GATE_OWNED_BARE) BareRecover(F, &io);
    else DetectFocalTech(F, &io);
#ifdef RDC_NT_STATUS
    InterlockedIncrement(&F->DetectSeq);
#endif
}

static BOOLEAN NTAPI BareAskLocked(PVOID Ctx)
{
    BareAsk((PFLT *)Ctx);
    return TRUE;
}

/* The device sends AA 00 after a reset, and nothing more until it is enabled.
   AA is also a legal header, so the silence behind the pair decides. Only a
   pair at a packet boundary counts, as in Linux's psmouse: a device needs its
   self test, 300 ms and more, before it sends AA, and a packet cut off by the
   reset has been dropped by its gap long before. AA 00 close behind a header is
   therefore motion. A device that reset itself faster than the gap would stay
   silent until i8042prt restarts it; taking the pair for a reset there would
   drop the button of every drag that rests on such a report. i8042prt's hook
   sees every byte of the mouse before i8042prt does, so a reset i8042prt did
   not ask for shows up here only. */
static BOOLEAN BareReset(PFLT *F, ULONG Now)
{
    const WH_PS2_MOUSE_RX *rx = &F->Bare.rx;

    if (F->BareHold || rx->count != 2 || rx->bytes[0] != 0xAA || rx->bytes[1] != 0 ||
        Now - rx->last_ms <= BARE_GAP_MS) return FALSE;
    Sync(F, BareAskLocked, F);
    return TRUE;
}

/* A native FocalTech pad reset itself: the family's set-up again. */
static BOOLEAN NTAPI NativeReset(PVOID Ctx)
{
    PFLT *F = (PFLT *)Ctx;

    if (!F->Native) return FALSE;
    F->Native = 0;
    F->ResetBytes++;
    F->Pending = 1;
    return TRUE;
}

/* The owned bare stream (DISPATCH_LEVEL). */
static void BareByte(PFLT *F, UCHAR B, ULONG Now)
{
    if (F->BareHold) return;
    if (BareReset(F, Now)) return;
    if (Ps2MouseFeed(&F->Bare, Now, B, &F->Pad) == WH_NOT_READY) Sync(F, BareAskLocked, F);
}

/* The owner reset and the ACK kick both serialize with this transaction. */
static BOOLEAN DetectBody(PFLT *F);
static BOOLEAN NTAPI Detect(PVOID Ctx);

/* The worker found i8042prt quiet; it may have begun a set-up since. */
static BOOLEAN NTAPI DetectQuiet(PVOID Ctx)
{
    PFLT *F = (PFLT *)Ctx;

    return (BOOLEAN)(MayWrite(F) && Detect(F));
}

#ifdef RDC_NT_STATUS
/* Status samples see an odd count while Pad is rewritten (record 0013 s14.1). */
static BOOLEAN NTAPI Detect(PVOID Ctx)
{
    PFLT *F = (PFLT *)Ctx;
    BOOLEAN result;

    InterlockedIncrement(&F->DetectSeq);
    result = DetectBody(F);
    InterlockedIncrement(&F->DetectSeq);
    return result;
}
#else
static BOOLEAN NTAPI Detect(PVOID Ctx) { return DetectBody((PFLT *)Ctx); }
#endif

static BOOLEAN DetectHeld(PFLT *F)
{
    int id;
    AUX_PROBE probe = { F, AUX_REPLY };
    const PS2PAD_IO io = { &probe, ProbeSend, ProbeRead };

    F->ResetDebt = 0;
    if (F->RestorePending) {
        F->Pad.Probe.reply_missing = 0;
        if (F->Pad.Probe.status == WH_PENDING) F->Pad.Probe.status = WH_NOT_READY;
        return RestoreOwner(F, &io);
    }
    F->Detections++;
    F->LogDue = 1;
    F->Result = PS2PAD_NONE;
    F->Pad.Info[0] = 0;
    id = Ps2MouseIdentify(&io);
    if ((id != 0 && id != 3 && id != 4) ||
        !Ps2MouseReadParameters(&io, &F->Rate, &F->Res)) return FALSE;
    F->Id = (UCHAR)id;
    F->RestorePending = 1;
    F->GuestTp.Variant = 0;
    if (!F->Touchpad) {
#ifdef RDC_NT_STATUS
        F->PadStatus = 0;
#endif
        return RestoreOwner(F, &io);                  /* the lone stick's set-up is in there */
    }
    if (!ResetAux(&io)) {
        F->ResetBytes++;
        return FALSE;
    }
    F->Result = Ps2PadDetectSynchronized(&F->Pad, &io, Out, F);
    if (F->Result != PS2PAD_NONE && AuxSend(NULL, 0xF4)) {
        if (!Ps2StickSetup(&F->Pad, &io, &F->StickSet, &F->GuestTp))
            F->Pad.Stick = 0;                   /* no Enable for the guest; the pad goes on */
        Ps2PadStarted(&F->Pad, &io);
        F->Prev = 0;
        F->Head = F->Tail = 0;
        F->DropsSeen = F->Drops = 0;
#ifdef RDC_NT_STATUS
        F->Pad.FrameEpoch = 0;
#endif
        InterlockedExchange((PLONG)&F->Native, 1);
        F->RestorePending = 0;
#ifdef RDC_NT_STATUS
        RecordPadDetection(F, FALSE);
#endif
        return TRUE;
    }
    /* a mouse (or a pad we leave relative): back to i8042prt's set-up */
    Ps2PadStop(&F->Pad);                        /* set up but not enabled */
#ifdef RDC_NT_STATUS
    if (F->Result != PS2PAD_NONE) RecordPadDetection(F, TRUE);
    else F->PadStatus = 0;
#endif
    F->Result = PS2PAD_NONE;
    if (F->Pad.Probe.reset_failed || F->Pad.Probe.route_uncertain) {
        F->ResetBytes++;
        return FALSE;
    }
    return RestoreOwner(F, &io);
}

/* DetectHeld has many ways out; the keyboard is opened behind all of them. */
static BOOLEAN DetectBody(PFLT *F)
{
    BOOLEAN result;

    if (F->Closed) {
        F->Owed = 1;
        return FALSE;
    }
    if (F->Gate != PS2_GATE_OPEN) return FALSE;       /* bare: i8042prt keeps it as it set it up */
    if (ResetDebtPending(F)) return FALSE;
    if (!KeyboardHold()) {
        if (++F->PutOff < PUT_OFF_MAX) {
            F->Pending = 1;                         /* the worker tries again */
        } else {
            F->Pending = 0;
            F->PutOffDue = 1;
        }
        return FALSE;
    }
    F->PutOff = 0;
    result = DetectHeld(F);
    KeyboardOpen();
    return result;
}

/* ------------------------------------------------------------------ */
/* data path                                                           */
/* ------------------------------------------------------------------ */
static void Out(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    USB_MOUSE_EVENT e;
    MOUSE_INPUT_DATA data[2], *d = data;
    ULONG used = 0;
    LONG pan = Pan;
    PFLT *F = (PFLT *)Ctx;

#ifdef RDC_NT_STATUS
    if (!Ps2InStick && Ps2LiveCounts(&F->Pad))
        rdch_live_pointer(&rdch_live, &LivePad, OsTimeMs(), Buttons, Dx, Dy, Wheel, Pan);
#endif
    if (!Ps2PadEvent(&F->Prev, Buttons, Dx, Dy, Wheel, Pan, &e) || F->Upper.ClassService == NULL)
        return;
    if (F->InvertWheel) {
        e.Wheel = (SHORT)-e.Wheel;
        pan = -pan;
    }
    NtChannelMouse(&F->Buttons, &e.ButtonFlags, e.Wheel, &pan);
    RtlZeroMemory(data, sizeof(data));
    if (e.ButtonFlags || Dx || Dy) {
        d->Flags = MOUSE_MOVE_RELATIVE;
        d->ButtonFlags = e.ButtonFlags;
        if (e.ButtonFlags & UMOU_WHEEL) d->ButtonData = (USHORT)(SHORT)(e.Wheel * 120);
        d->LastX = Dx;
        d->LastY = Dy;
        d++;
    }
    if (pan) {
        d->ButtonFlags = MOUSE_HWHEEL;
        d->ButtonData = (USHORT)(SHORT)(pan * 120);
        d++;
    }
    if (d != data) {
        F->Events++;
        ((CLASS_SERVICE)F->Upper.ClassService)(F->Upper.ClassDeviceObject, data, d, &used);
    }
}

/* A touch screen position (record 0027 section 7), 0 - 65535. */
static void OutAbs(void *Ctx, UCHAR Buttons, ULONG X, ULONG Y, SHORT Wheel)
{
    USB_MOUSE_EVENT e;
    MOUSE_INPUT_DATA data;
    ULONG used = 0;
    LONG pan = 0;
    PFLT *F = (PFLT *)Ctx;

#ifdef RDC_NT_STATUS
    if (Ps2LiveCounts(&F->Pad))
        rdch_live_pointer(&rdch_live, &LivePad, OsTimeMs(), Buttons, 0, 0, Wheel, 0);
#endif
    RtlZeroMemory(&e, sizeof(e));
    Ps2PadEvent(&F->Prev, Buttons, 0, 0, Wheel, 0, &e);
    if (F->Upper.ClassService == NULL) return;
    NtChannelMouse(&F->Buttons, &e.ButtonFlags, e.Wheel, &pan);
    RtlZeroMemory(&data, sizeof(data));
    data.Flags = MOUSE_MOVE_ABSOLUTE;
    data.ButtonFlags = e.ButtonFlags;
    if (e.ButtonFlags & UMOU_WHEEL) data.ButtonData = (USHORT)(SHORT)(e.Wheel * 120);
    data.LastX = (LONG)X;
    data.LastY = (LONG)Y;
    F->Events++;
    ((CLASS_SERVICE)F->Upper.ClassService)(F->Upper.ClassDeviceObject, &data, &data + 1, &used);
}

/* Changed settings (record 0048). The stick's waits for its middle button. */
static ULONG SettingsSerial = 0;

static void FilterSettingsAgain(PFLT *F)
{
    ULONG serial = RdcSetSerial;

    if (SettingsSerial == serial) return;
    F->InvertWheel = NtMouseInvertWheel();
    if (StickHeld(F)) return;
    SettingsSerial = serial;
    F->Pad.StickNoScroll = !RdcGetConfig(RDC_SET_StickMiddleScroll, RDC_SET_StickMiddleScroll_DEFAULT);
}

/* Called by the host at DISPATCH_LEVEL, serialized with device power and stop. */
static BOOLEAN Poll(void)
{
    PFLT *F = ActivePad;
    BOOLEAN bare;
    ULONG empty;

    if (F == NULL) return FALSE;
    if (F->Native) FilterSettingsAgain(F);
    bare = (BOOLEAN)(F->Pad.Gate == PS2_GATE_OWNED_BARE);
    if (!F->Native && !bare) {
        /* The native mode ended with a button down. The hook ends it at the
           interrupt level, where nothing can be delivered. The next set-up is
           half a second away. */
        if (F->Prev) Out(F, 0, 0, 0, 0, 0);
        return FALSE;
    }
#ifdef RDC_NT_STATUS
    /* The ISR can sample the epoch at DIRQL, but only this path samples the console ID. */
    NtStatusConsoleEpoch(NULL);
#endif
    for (;;) {
        ULONG drops = F->Drops, now, slot;
        UCHAR b;
#ifdef RDC_NT_STATUS
        ULONG epoch;
#endif

        empty = Ps2NtWireMs();          /* no byte came before this when none is queued */
        if (F->Tail == F->Head) {
            if (F->Native && drops != F->DropsSeen)
                Ps2PadInputLost(&F->Pad, drops - F->DropsSeen);
            if (bare && drops != F->DropsSeen) wh_ps2_reset_notice(&F->Bare.rx, empty, 0);
            F->DropsSeen = drops;
            break;
        }
        slot = F->Tail;
        b = F->Ring[slot];
        now = F->RingMs[slot];
        drops = F->RingDrops[slot];
#ifdef RDC_NT_STATUS
        epoch = F->RingEpoch[slot];
#endif
        F->Tail = (slot + 1) % RING;
        if (F->Native) {
            if (F->Gate == PS2_GATE_FOCALTECH) Ps2ResetWatch(&F->Watch, b, now);
            if (drops != F->DropsSeen) Ps2PadInputLost(&F->Pad, drops - F->DropsSeen);
#ifdef RDC_NT_STATUS
            Ps2PadByteEpoch(&F->Pad, b, now, epoch);
            if (Ps2LiveCounts(&F->Pad) && F->Pad.Packets != LivePackets) {
                LivePackets = F->Pad.Packets;
                rdch_live_touch(&rdch_live, &LivePad, OsTimeMs(), (rdch_u32)F->Pad.Ptp.PrevN);
            }
#else
            Ps2PadByteAt(&F->Pad, b, now);
#endif
        } else if (bare) {
            /* A hole, or a recovery between the two bytes: a new packet. */
            if (drops != F->DropsSeen) wh_ps2_reset_notice(&F->Bare.rx, now, 0);
            BareByte(F, b, now);
        }
        F->DropsSeen = drops;
    }
    if (F->Native && F->Gate == PS2_GATE_FOCALTECH && Ps2ResetSeen(&F->Watch, empty) &&
        Sync(F, NativeReset, F)) return TRUE;
    if (F->Native) Ps2PadService(&F->Pad);
    if (F->Native && Ps2PadBusy(&F->Pad))
        Ps2PadTickAt(&F->Pad, Ps2NtWireMs());
    if (bare) {
        BareReset(F, empty);
        if (F->BareHold && F->Prev) Out(F, 0, 0, 0, 0, 0);     /* no button stays down meanwhile */
        return TRUE;
    }
    return (BOOLEAN)(F->Native != 0);
}

/* The hook's decision about one byte, under WireLock. *Start: the ACK of
   the kick came, the detection runs behind the lock. */
static BOOLEAN HookByte(PFLT *F, BOOLEAN r, UCHAR StatusByte, PUCHAR Byte, PBOOLEAN ContinueProcessing,
                        PMOUSE_STATE MouseState, PMOUSE_RESET_SUBSTATE ResetSubState, BOOLEAN *Start)
{
    if (F->Gate != PS2_GATE_OPEN && MouseState != NULL && *MouseState == MouseResetting)
        F->OwnerBat = ResetSubState != NULL &&
            (*ResetSubState == ExpectingReset || *ResetSubState == ExpectingResetId) &&
            !(*ResetSubState == ExpectingResetId && *Byte == 0);
    if (F->Wire == WIRE_OWNED) {
        if (MouseState != NULL &&
            (*MouseState == MouseResetting ||
             (*MouseState == MouseExpectingACK && (*Byte == 0xFA || *Byte == 0xFE || *Byte == 0xFC)))) {
            F->Wire = WIRE_LOST;                        /* before any further command of ours */
            F->ResetBytes++;
            F->Pending = 1;
        } else {
            ULONG n = (F->ReplyHead + 1) % REPLIES;

            if (n != F->ReplyTail) {
                F->Replies[F->ReplyHead] = *Byte;
                F->ReplyMs[F->ReplyHead] = Ps2NtWireMs();
                F->ReplyHead = n;
            }
            *ContinueProcessing = FALSE;
            return TRUE;
        }
    }
    if (F->Gate == PS2_GATE_OWNED_BARE && MouseState != NULL &&
        (*MouseState == MouseResetting ||
         (*MouseState == MouseExpectingACK && (*Byte == 0xFA || *Byte == 0xFE || *Byte == 0xFC)))) {
        /* i8042prt gets the replies to its own set-up; the stream stays ours. */
        F->Kick = 0;
        BareOwnerRestart(F);
        return r;
    }
    if (MouseState != NULL && *MouseState == MouseResetting) {
        /* i8042prt (re)starts the mouse: it is a relative mouse again until the detection */
        F->Native = 0;
        Ps2PadStop(&F->Pad);                            /* or the VMware mouse keeps the host's input */
        if (F->Gate != PS2_GATE_FOCALTECH) {            /* there the worker may be writing Pad */
            F->Pad.Probe.reply_missing = 0;
            if (F->Pad.Probe.status == WH_PENDING) F->Pad.Probe.status = WH_NOT_READY;
        }
#ifdef RDC_NT_STATUS
        F->StickStatus = 0;         /* before the flags: until it is identified again */
#endif
        F->RestorePending = 0;
        F->ResetDebt = 0;
        F->Kick = 0;
        F->ResetBytes++;
        F->Pending = 1;
        return r;
    }
    if (F->Kick && *Byte == 0xFA) {
        F->Kick = 0;                                    /* Windows 2000: the ACK we asked for */
        *Start = TRUE;
        *ContinueProcessing = FALSE;
        return TRUE;
    }
    if (F->RestorePending) {
        /* A late reset response cannot enter the owner's relative decoder. */
        if (StatusByte & 0x20) {
            F->ResetBytes++;
            if (F->Pad.Probe.reply_missing) F->Pad.Probe.reply_missing--;
            else if (F->ResetDebt == AUX_BAT && *Byte == 0xAA) F->ResetDebt = AUX_ID;
            else if (F->ResetDebt == AUX_ID && *Byte == 0) F->ResetDebt = 0;
        }
        *ContinueProcessing = FALSE;
        return TRUE;
    }
    if (F->Gate == PS2_GATE_OWNED_BARE && F->BareHold) {
        /* Not motion we can frame: perhaps i8042prt's four-byte packets. */
        if (!F->BareAsked && F->BareTries < BARE_TRIES && F->BareLast == 0xAA && *Byte == 0) BareAsk(F);
        F->BareLast = *Byte;
        *ContinueProcessing = FALSE;
        return TRUE;
    }
    if (F->Native || F->Gate == PS2_GATE_OWNED_BARE) {
        if (Usable(F) && TakeByte(F, *Byte, Ps2NtWireMs())) {
            if (StatusByte & 0x20) {
                /* Optional history contains only admitted native AUX data. */
                F->Hist[F->NHist % 16] = (ULONG)((MouseState ? *MouseState : 0xFF) << 16 |
                    (ResetSubState ? (*ResetSubState & 0xFF) : 0xFF) << 8 | *Byte);
                F->NHist++;
                if (F->HistUsed < 16) F->HistUsed++;
            }
        }
        *ContinueProcessing = FALSE;
        return TRUE;
    }
    return r;
}

static BOOLEAN IsrHook(PVOID IsrContext, PMOUSE_INPUT_DATA CurrentInput, POUTPUT_PACKET CurrentOutput, UCHAR StatusByte,
                             PUCHAR Byte, PBOOLEAN ContinueProcessing, PMOUSE_STATE MouseState,
                       PMOUSE_RESET_SUBSTATE ResetSubState)
{
    BOOLEAN r = TRUE, start = FALSE;
    PFLT *F = (PFLT *)IsrContext;
    ULONG_PTR here;

    if (F->UpperIsr != NULL) {
        r = F->UpperIsr(F->UpperCtx, CurrentInput, CurrentOutput, StatusByte, Byte, ContinueProcessing, MouseState,
                        ResetSubState);
        if (!r || !*ContinueProcessing) {
            return r;
        }
    }
    *ContinueProcessing = TRUE;                     /* i8042prt goes on with the byte unless we take it */
    /* i8042prt passes its own copy; one on the stack of a filter between us
       would not outlive the call. */
    here = (ULONG_PTR)&start;
    if (MouseState != NULL && ((ULONG_PTR)MouseState > here ? (ULONG_PTR)MouseState - here :
                               here - (ULONG_PTR)MouseState) > 0x10000) F->OwnerState = MouseState;
    KeAcquireSpinLockAtDpcLevel(&F->WireLock);
    r = HookByte(F, r, StatusByte, Byte, ContinueProcessing, MouseState, ResetSubState, &start);
    /* claimed under the lock, so that a stop sees it (CloseDetection) */
    if (start) {                        /* one look decides: the ACK is used up either way */
        if (!F->Closed && Usable(F)) {
            F->InHook = 1;
        } else {
            F->Owed = 1;
            start = FALSE;
        }
    }
    KeReleaseSpinLockFromDpcLevel(&F->WireLock);
    if (start) {
        Detect(F);
        InterlockedExchange((PLONG)&F->InHook, 0);
    }
    return r;
}

static wh_s32 PadDiagnostic(void *host, wh_u16 event_id, wh_s32 status, wh_u32 count)
{
    const PFLT *filter = host;

    (void)status; (void)count;
    if (event_id == WH_PS2_DIAG_PROBE && filter->Pad.Info[0])
        UsbLog(LOG_INFO, "ps2 filter: %s\n", filter->Pad.Info);
    return WH_OK;
}

/* Under Sync: drop the request that is given up. A mouse reset the hook saw
   since the worker's look has asked anew, and that request stays. */
static BOOLEAN NTAPI KickDrop(PVOID Ctx)
{
    PFLT *F = (PFLT *)Ctx;

    F->Kick = 0;
    if (F->ResetBytes == F->SeenBytes) {
        F->Pending = 0;
        F->BareAsked = 0;
    }
    return TRUE;
}

/* Under Sync: the awaited ACK is overdue, and still awaited. A suspend that
   came since the worker looked has taken the request over (Owed). */
static BOOLEAN NTAPI KickExpired(PVOID Ctx)
{
    return (BOOLEAN)(((PFLT *)Ctx)->Kick && KickDrop(Ctx));
}

/* Windows 2000: no ACK, or the controller never took the byte. The request is
   dropped (KickDrop) before this. */
static void KickFailed(PFLT *F)
{
#ifdef RDC_NT_STATUS
    if (F->PadStatus != 0) F->PadStatus |= 1;
#endif
    UsbLog(LOG_ERR, "ps2 filter: the mouse does not answer, no touch pad detection\n");
}

/* worker (PASSIVE_LEVEL): the detection once i8042prt is done with the mouse.
   The host calls this and Poll with WdmLock held, and holds the same lock in
   the role's Start, Stop, Suspend and Resume and around Shutdown, so none of
   them runs beside a detection. Only the Gone flag of a removal is set without
   the lock; MayWrite reads it. */
static void Service(BOOLEAN Boot)
{
    PFLT *F = ActivePad;
    ULONG now;
    PKINTERRUPT interrupt;

    (void)Boot;

    if (KbdOwed) {                      /* also when the filter has gone meanwhile */
        if (F != NULL) Sync(F, KeyboardOwed, NULL);
        else KeyboardOwed(NULL);
    }
    if (F == NULL) {
        return;
    }
    LateSystemStrings(F, OsTimeMs());
    if (F->PutOffDue) {
        F->PutOffDue = 0;
        UsbLog(LOG_ERR, "ps2 filter: the keyboard controller is not free, no touch pad detection\n");
    }
    if (F->LogDue && !F->RestorePending) {
        F->LogDue = 0;
        wh_diag(&F->Pad, WH_PS2_DIAG_PROBE, PadDiagnostic, F);
        if (F->Pad.Gate == PS2_GATE_OWNED_BARE) {
            if (F->BareFault != PS2_BARE_OK)
                UsbLog(LOG_ERR, "ps2 filter: FocalTech touch pad lost, no plain mouse (step %u)\n", F->BareFault);
            else
                UsbLog(LOG_INFO, "ps2 filter: FocalTech touch pad as a plain PS/2 mouse\n");
        } else
        UsbLog(LOG_INFO, "ps2 filter: %s%s (i8042prt had id %u, rate %u, resolution %u)\n",
               F->Native ? "touch pad in its native mode: " : "plain mouse, left to i8042prt",
               F->Native ? F->Pad.Name : "", F->Id, F->Rate, F->Res);
        if (F->Native && F->GuestTp.Variant) {
            char name[64];

            TpDescribe(&F->GuestTp, name, sizeof(name));
            UsbLog(LOG_INFO, "ps2 filter: %s\n", name);
            UsbLog(LOG_INFO, "ps2 filter: TrackPoint %s middle button, %u settings written%s, uncertain %u\n",
                   TpHasMiddle(&F->GuestTp) ? "with" : "no", (unsigned)F->GuestTp.Applied,
                   (F->GuestTp.Start & TP_START_FAILED) ? ", the rest not taken" : "",
                   (unsigned)F->GuestTp.Uncertain);
        }
        if (!F->Native && F->StickTp.Variant) {
            char name[64];

            TpDescribe(&F->StickTp, name, sizeof(name));
            UsbLog(LOG_INFO, "ps2 filter: %s, %s middle button, %u settings written%s, uncertain %u\n", name,
                   TpHasMiddle(&F->StickTp) ? "with" : "no", (unsigned)F->StickTp.Applied,
                   (F->StickTp.Start & TP_START_FAILED) ? ", the rest not taken" : "",
                   (unsigned)F->StickTp.Uncertain);
        }
        if (UsbDebugLevel >= LOG_DBG) {
            ULONG i, used = F->HistUsed, n = F->NHist;
            char line[160];
            int m = 0;

            line[0] = 0;
            for (i = 0; i < used && m < 150; i++) {
                m += UsbFormat(line + m, sizeof(line) - m, " %x", F->Hist[(n - used + i) % 16]);
            }
            if (used)
                UsbLog(LOG_DBG, "ps2 filter: %u hook bytes, last (state.substate.byte):%s\n", n, line);
        }
    }
    if (!F->Hooked || !F->Want || (!F->Pending && !F->Kick && !F->RestorePending)) {
        return;
    }
    now = OsTimeMs();
    if (F->ResetBytes != F->SeenBytes) {
        F->SeenBytes = F->ResetBytes;
        F->QuietSince = now;
        F->OwnerLeft = 0;
        F->PutOff = 0;                  /* i8042prt set the mouse up anew: try again */
        return;
    }
    if (F->PutOff >= PUT_OFF_MAX) return;
    if (now - F->QuietSince < (F->OwnerBat ? OWNER_BAT_MS : 500UL) || ResetDebtPending(F)) {
        return;
    }
    if (F->Kick) {
        if (now - F->KickMs > 1000 && Sync(F, KickExpired, F)) KickFailed(F);
        return;
    }
    if (OwnerBusy(F)) {
        if (now - F->QuietSince < OWNER_LEFT_MS) return;
        F->OwnerLeft = 1;
    }
    F->Pending = 0;
    F->OwnerBat = 0;
    F->QuietSince = now;
    interrupt = F->Int;
    if (F->Gate == PS2_GATE_FOCALTECH || F->Gate == PS2_GATE_OWNED_BARE) {
        FocalTech(F);
    } else if (interrupt != NULL) {
        KeSynchronizeExecution(interrupt, DetectQuiet, F);
    } else {
        /* no interrupt object (Windows 2000): the mouse ACKs an enable, the hook detects in that interrupt */
        F->KickMs = now;
        switch (PortWrite(F, (UCHAR)(F->RestorePending ? 0xF5 : 0xF4), TRUE)) {
        case WRITE_BUSY:
        case WRITE_FAILED:
            Sync(F, KickDrop, F);
            KickFailed(F);
        }
    }
    /* a suspend came between taking the request and making the detection */
    if (F->Closed) F->Owed = 1;
}

/* ------------------------------------------------------------------ */
/* the filter device                                                   */
/* ------------------------------------------------------------------ */
/* This packet ends a press of the middle button that scrolled nothing. */
static BOOLEAN ScrollClicks(const PFLT *F, const MOUSE_INPUT_DATA *Packet)
{
    return (BOOLEAN)(F->Scroll.Held && !F->Scroll.Scrolled &&
                     (Packet->ButtonFlags & (UMOU_MIDDLE_DOWN | UMOU_MIDDLE_UP)) == UMOU_MIDDLE_UP);
}

/* The press of a middle click, a packet of its own ahead of the release.
 * FALSE when the class did not take it: the release is then left as it came,
 * and i8042prt offers it again. */
static BOOLEAN ScrollPress(PFLT *F, const MOUSE_INPUT_DATA *Release)
{
    MOUSE_INPUT_DATA press;
    ULONG used = 0;

    if (!F->PressRouted) {
        LONG pan = 0;

        F->PressFlags = UMOU_MIDDLE_DOWN;
        NtChannelMouse(&F->Buttons, &F->PressFlags, 0, &pan);
        F->PressRouted = TRUE;
    }
    if (F->PressFlags) {
        RtlZeroMemory(&press, sizeof(press));
        press.UnitId = Release->UnitId;
        press.ButtonFlags = F->PressFlags;
        ((CLASS_SERVICE)F->Upper.ClassService)(F->Upper.ClassDeviceObject, &press, &press + 1, &used);
        if (used == 0) return FALSE;
    }
    F->PressRouted = FALSE;
    return TRUE;
}

/* The lone TrackPoint's packets are i8042prt's: while its middle button is
 * held, their motion becomes wheel data (record 0001, section 19.3). */
static void ScrollPacket(PFLT *F, PMOUSE_INPUT_DATA Packet)
{
    int down = (Packet->ButtonFlags & UMOU_MIDDLE_DOWN) != 0;
    int up = (Packet->ButtonFlags & UMOU_MIDDLE_UP) != 0;
    long x = Packet->LastX, y = Packet->LastY;
    int wheel, click;

    if ((down && up) || (!down && !F->Scroll.Held)) return;
    if (down) F->PressRouted = FALSE;
    Packet->ButtonFlags &= (USHORT)~(UMOU_MIDDLE_DOWN | UMOU_MIDDLE_UP);
    wheel = StickScrollStep(&F->Scroll, !up, &x, &y, &click);
    Packet->LastX = x;
    Packet->LastY = y;
    if (wheel) {
        Packet->ButtonFlags |= UMOU_WHEEL;
        Packet->ButtonData = (USHORT)(SHORT)(wheel * 120);
    }
    if (click) Packet->ButtonFlags |= UMOU_MIDDLE_UP;       /* behind ScrollPress */
}

static VOID FltService(PDEVICE_OBJECT ClassDevice, PMOUSE_INPUT_DATA Start,
                       PMOUSE_INPUT_DATA End, PULONG Consumed)
{
    PFLT *F = (PFLT *)((WDM_EXT *)ClassDevice->DeviceExtension + 1);
    if (F->Upper.ClassService != NULL) {
        ULONG count = (ULONG)(End - Start);
        ULONG routed = F->Routed, used = 0;
        PMOUSE_INPUT_DATA packet, sent = Start;     /* before it: the class has it */

        if (!F->Native) FilterSettingsAgain(F);

        /* i8042prt retries the unconsumed prefix, possibly in a shorter
           span. Its flags and wheel data already have the routing edits. */
        for (packet = Start + (routed < count ? routed : count); packet < End; packet++) {
            USHORT flags;
            LONG detents, wheel, pan;
#ifdef RDC_NT_STATUS
            BOOLEAN seen = FALSE;
#endif

            if (F->StickTp.Variant && !F->Native && !F->Pad.StickNoScroll &&
                !(packet->Flags & MOUSE_MOVE_ABSOLUTE)) {
                if (ScrollClicks(F, packet)) {
                    /* The press goes behind the packets before this one. */
                    ULONG ahead = (ULONG)(packet - sent);

                    if (ahead)
                        ((CLASS_SERVICE)F->Upper.ClassService)(F->Upper.ClassDeviceObject, sent, packet, &used);
                    if (used < ahead || !ScrollPress(F, packet)) {
                        F->Routed = ahead - used;
                        *Consumed = (ULONG)(sent - Start) + used;
                        return;
                    }
                    sent = packet;
                    used = 0;
                }
#ifdef RDC_NT_STATUS
                LivePacket(packet);     /* the stick's own motion */
                seen = TRUE;
#endif
                ScrollPacket(F, packet);
            }
            flags = packet->ButtonFlags;
#ifdef RDC_NT_STATUS
            if (!seen) LivePacket(packet);
#endif
            if (F->InvertWheel && !(packet->Flags & MOUSE_MOVE_ABSOLUTE) &&
                (flags & (UMOU_WHEEL | MOUSE_HWHEEL)))
                packet->ButtonData = (USHORT)(SHORT)-(SHORT)packet->ButtonData;
            detents = (SHORT)packet->ButtonData / 120;
            wheel = (flags & UMOU_WHEEL) ? detents : 0;
            pan = (flags & MOUSE_HWHEEL) ? detents : 0;
            NtChannelMouse(&F->Buttons, &flags, wheel, &pan);
            if ((flags & MOUSE_HWHEEL) && !pan && detents != 0)
                flags &= (USHORT)~MOUSE_HWHEEL;
            packet->ButtonFlags = flags;
        }
        ((CLASS_SERVICE)F->Upper.ClassService)(F->Upper.ClassDeviceObject, sent, End, &used);
        used += (ULONG)(sent - Start);
        if (routed < count) routed = count;
        F->Routed = routed - used;
        *Consumed = used;
    } else {
        *Consumed = (ULONG)(End - Start);
    }
}


/* The Stick settings of src/include/rdchset.tsv: only the rows that hold
 * a value; the installer's "not set" leaves the device's own value. */
static wh_u32 StickConfig(void *Ctx, const char *Name, wh_u32 Default)
{
    (void)Ctx;
    return (wh_u32)RdcGetConfig(Name, (ULONG)Default);
}

static void StickSettings(TP_SETTINGS *s)
{
    TpHostSettings(s, StickConfig, NULL);
}

static NTSTATUS FilterAttach(WDM_EXT *X)
{
    PFLT *f = (PFLT *)(X + 1);

#ifdef RDC_NT_STATUS
    Ps2LiveEpochs = TRUE;
#endif
    Ps2NtClockInit();
    VmwHostStart();                     /* VMware Tools' mouse driver keeps the backdoor */
    f->X = X;
    f->Pad.OutAbs = OutAbs;
    f->Pad.OutAbsCtx = f;
    /* i8042prt offers its hook while the device starts, below us: the gate
       is answered before that, before the kick and any command. */
    ReadPnpIds(X->Pdo, &f->Identity);
    f->AttachMs = f->SystemMs = OsTimeMs();
    f->Gate = f->Pad.Gate = Ps2GateOf(&f->Identity);
    KeInitializeSpinLock(&f->WireLock);
    f->InvertWheel = NtMouseInvertWheel();
    f->Touchpad = (BOOLEAN)(OsGetConfig("Ps2Touchpad", 1) != 0);
    f->Pad.StickNoScroll = !RdcGetConfig(RDC_SET_StickMiddleScroll, RDC_SET_StickMiddleScroll_DEFAULT);
    /* a BYD pad gives nothing to probe for: only the setting names it */
    f->Pad.Select = (UCHAR)(RdcGetConfig(RDC_SET_Ps2Byd, RDC_SET_Ps2Byd_DEFAULT) ?
        PS2PAD_BYD : 0);
    StickSettings(&f->StickSet);
    /* Without the pad detection the mouse is only touched for a lone stick
       that has something to set up, and never when the gate is closed. */
    f->Want = (BOOLEAN)(OsGetConfig("Ps2", 2) != 0 &&
                        (f->Touchpad || (f->Gate == PS2_GATE_OPEN &&
                                         (f->StickSet.Present || !f->Pad.StickNoScroll))));
    return STATUS_SUCCESS;
}

static NTSTATUS FilterStart(WDM_EXT *X)
{
    PFLT *f = (PFLT *)(X + 1);

    if (Pads.Flink == NULL)
        InitializeListHead(&Pads);
    f->Closed = 0;                      /* a start after a stop */
    InsertTailList(&Pads, &f->Link);
    return STATUS_SUCCESS;
}

static BOOLEAN NTAPI CloseLocked(PVOID Ctx)
{
    PFLT *f = (PFLT *)Ctx;

    f->Closed = 1;
    if (f->Kick) {                      /* its ACK will not be answered */
        f->Kick = 0;
        f->Owed = 1;
    }
    return TRUE;
}

/* A stop or a suspend. A detection under way is waited for, so that what it
   switched on is switched off behind it and not beneath it: the VMware mouse
   goes back to relative reports, which i8042prt then gets. */
static void CloseDetection(PFLT *f)
{
    Sync(f, CloseLocked, f);
    while (f->InHook) KeStallExecutionProcessor(50);
    Ps2PadStop(&f->Pad);
    if (f->Native && f->Pad.Proto == PS2PAD_VMMOUSE) InterlockedExchange((PLONG)&f->Native, 0);
}

static void FilterStop(WDM_EXT *X)
{
    PFLT *f = (PFLT *)(X + 1);

    /* The host holds WdmLock while unlinking and stopping the filter. */
    CloseDetection(f);
    if (ActivePad == f) ActivePad = NULL;
#ifdef RDC_NT_STATUS
    if (LastSampleFilter == f) LastSampleFilter = NULL;
    f->StickStatus = 0;
#endif
    RemoveEntryList(&f->Link);
    f->Kick = 0;
    f->Int = NULL;
}

static void FilterSuspend(WDM_EXT *X)
{
    PFLT *f = (PFLT *)(X + 1);

    f->Tail = f->Head;
    CloseDetection(f);
    /* Activity from before the suspend must not reappear on resume. */
    f->Scroll.Held = 0;
    f->Pad.StickSeen = 0;
    if (f->Prev != 0) {
        KIRQL old;

        KeRaiseIrql(DISPATCH_LEVEL, &old);
        Out(f, 0, 0, 0, 0, 0);
        KeLowerIrql(old);
    }
}

static BOOLEAN NTAPI BareResumeLocked(PVOID Ctx)
{
    BareOwnerRestart((PFLT *)Ctx);
    return TRUE;
}

/* Under the hook's lock: the hook reads Closed and writes Owed there. */
static BOOLEAN NTAPI ReopenLocked(PVOID Ctx)
{
    PFLT *f = (PFLT *)Ctx;
    LONG owed = f->Owed;

    f->Owed = 0;
    f->Closed = 0;
    /* The suspend gave the backdoor back: detect again, whatever i8042prt does. */
    if (owed || f->Pad.Proto == PS2PAD_VMMOUSE) f->Pending = 1;
    f->PutOff = 0;                          /* the tries before the suspend do not count */
    return TRUE;
}

static void FilterResume(WDM_EXT *X)
{
    PFLT *f = (PFLT *)(X + 1);

    f->QuietSince = OsTimeMs();
    Sync(f, ReopenLocked, f);
    /* i8042prt sets the mouse up again, so its mode is unknown until our reset. */
    if (f->Gate == PS2_GATE_OWNED_BARE) Sync(f, BareResumeLocked, f);
}

/* IRP_MN_QUERY_ID (BusQueryDeviceID) returns the enumerator and device ID. */
static PWSTR QueryMouseDeviceId(PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT top = IoGetAttachedDeviceReference(Pdo);
    PIRP irp = IoAllocateIrp((CCHAR)(top->StackSize + 1), FALSE);
    PWSTR id = NULL;

    if (irp != NULL) {
        PIO_STACK_LOCATION sp;

        irp->RequestorMode = KernelMode;
        irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
        irp->IoStatus.Information = 0;
        IoSetNextIrpStackLocation(irp);
        sp = IoGetCurrentIrpStackLocation(irp);
        sp->MajorFunction = IRP_MJ_PNP;
        sp->MinorFunction = IRP_MN_QUERY_ID;
        sp->Parameters.QueryId.IdType = BusQueryDeviceID;
        if (NT_SUCCESS(WdmForwardSync(top, irp)))
            id = (PWSTR)irp->IoStatus.Information;
        IoFreeIrp(irp);
    }
    ObDereferenceObject(top);
    return id;
}

static NTSTATUS OpenMouseEnumKey(HANDLE Parent, PUNICODE_STRING Name,
                                 ACCESS_MASK Access, PHANDLE Key)
{
    OBJECT_ATTRIBUTES attrs;

    InitializeObjectAttributes(&attrs, Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               Parent, NULL);
    return ZwOpenKey(Key, Access, &attrs);
}

static BOOLEAN IsMouseInstance(HANDLE Key, PUNICODE_STRING DriverKey)
{
    union {
        KEY_VALUE_PARTIAL_INFORMATION Info;
        WCHAR Space[256];
    } value;
    const ULONG header = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
    UNICODE_STRING name, driver;
    ULONG bytes;

    RtlInitUnicodeString(&name, L"Driver");
    if (!NT_SUCCESS(ZwQueryValueKey(Key, &name, KeyValuePartialInformation,
                                    &value, sizeof(value), &bytes)) ||
        bytes < header || bytes > sizeof(value) || value.Info.Type != REG_SZ ||
        value.Info.DataLength < sizeof(WCHAR) || value.Info.DataLength > bytes - header ||
        value.Info.DataLength % sizeof(WCHAR) != 0)
        return FALSE;

    driver.Buffer = (PWSTR)value.Info.Data;
    driver.Length = (USHORT)(value.Info.DataLength - sizeof(WCHAR));
    driver.MaximumLength = (USHORT)value.Info.DataLength;
    return driver.Buffer[driver.Length / sizeof(WCHAR)] == L'\0' &&
           RtlEqualUnicodeString(&driver, DriverKey, TRUE);
}

/* AddDevice runs at PASSIVE_LEVEL and has the mouse PDO before attachment. */
static NTSTATUS OpenMouseInstanceKey(PDEVICE_OBJECT Pdo, PHANDLE Key)
{
    union {
        KEY_BASIC_INFORMATION Info;
        WCHAR Space[272];
    } instance;
    WCHAR driverKey[256];
    UNICODE_STRING name, driver;
    PWSTR deviceId;
    HANDLE root, device, candidate;
    ULONG bytes, index;
    NTSTATUS status;

    status = IoGetDeviceProperty(Pdo, DevicePropertyDriverKeyName,
                                 sizeof(driverKey), driverKey, &bytes);
    if (!NT_SUCCESS(status)) return status;
    RtlInitUnicodeString(&driver, driverKey);

    deviceId = QueryMouseDeviceId(Pdo);
    if (deviceId == NULL) return STATUS_OBJECT_NAME_NOT_FOUND;
    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum");
    status = OpenMouseEnumKey(NULL, &name, KEY_ENUMERATE_SUB_KEYS, &root);
    if (NT_SUCCESS(status)) {
        RtlInitUnicodeString(&name, deviceId);
        status = OpenMouseEnumKey(root, &name, KEY_ENUMERATE_SUB_KEYS, &device);
        ZwClose(root);
    }
    ExFreePool(deviceId);
    if (!NT_SUCCESS(status)) return status;

    /* Windows can qualify a bus-relative instance ID with a parent prefix.
       The Enum instance's Driver value identifies this PDO's driver key. */
    for (index = 0; ; index++) {
        status = ZwEnumerateKey(device, index, KeyBasicInformation,
                                &instance, sizeof(instance), &bytes);
        if (!NT_SUCCESS(status)) break;
        name.Buffer = instance.Info.Name;
        name.Length = name.MaximumLength = (USHORT)instance.Info.NameLength;
        status = OpenMouseEnumKey(device, &name, KEY_QUERY_VALUE, &candidate);
        if (!NT_SUCCESS(status)) continue;
        if (IsMouseInstance(candidate, &driver)) {
            *Key = candidate;
            ZwClose(device);
            return STATUS_SUCCESS;
        }
        ZwClose(candidate);
    }
    ZwClose(device);
    return status;
}

BOOLEAN RdcPs2FilterConflict(PDEVICE_OBJECT Pdo)
{
    static const WCHAR platform[] = L"platps2";
    const ULONG header = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
    HANDLE key;
    UNICODE_STRING name, entry, service;
    PKEY_VALUE_PARTIAL_INFORMATION value = NULL;
    const WCHAR *start, *end, *p;
    ULONG bytes = 0, capacity;
    NTSTATUS status;
    BOOLEAN match = FALSE;

    status = OpenMouseInstanceKey(Pdo, &key);
    if (!NT_SUCCESS(status)) return FALSE;
    RtlInitUnicodeString(&name, L"UpperFilters");
    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, NULL, 0, &capacity);
    if ((status != STATUS_BUFFER_TOO_SMALL && status != STATUS_BUFFER_OVERFLOW) ||
        capacity < header)
        goto done;

    value = OsAlloc(capacity);
    if (value == NULL) goto done;
    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, value, capacity, &bytes);
    if (!NT_SUCCESS(status) || bytes < header || bytes > capacity ||
        value->Type != REG_MULTI_SZ || value->DataLength > bytes - header ||
        value->DataLength % sizeof(WCHAR) != 0 || value->DataLength < 2 * sizeof(WCHAR))
        goto done;

    start = (const WCHAR *)value->Data;
    end = start + value->DataLength / sizeof(WCHAR);
    if (end[-1] != L'\0' || end[-2] != L'\0') goto done;
    RtlInitUnicodeString(&service, platform);
    for (p = start; p < end && *start != L'\0'; p++) {
        if (*p != L'\0') continue;
        if (p - start == sizeof(platform) / sizeof(WCHAR) - 1) {
            entry.Buffer = (PWSTR)start;
            entry.Length = entry.MaximumLength = service.Length;
            if (RtlEqualUnicodeString(&entry, &service, TRUE)) {
                match = TRUE;
                break;
            }
        }
        start = p + 1;
    }

done:
    if (value != NULL) OsFree(value);
    ZwClose(key);
    return match;
}

static void Init(PDRIVER_OBJECT Drv)
{
    RdcApplyLevel();
    (void)Drv;
    if (Pads.Flink != NULL && !IsListEmpty(&Pads))
        ActivePad = CONTAINING_RECORD(Pads.Flink, PFLT, Link);
}

static void Shutdown(void)
{
    if (ActivePad != NULL) Ps2PadStop(&ActivePad->Pad);
    ActivePad = NULL;
}

static NTSTATUS NTAPI IoctlDone(PDEVICE_OBJECT Dev, PIRP Irp, PVOID Ctx)
{
    WDM_EXT *x = (WDM_EXT *)Ctx;
    PFLT *f = (PFLT *)(x + 1);
    ULONG code = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode;

    (void)Dev;
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    if (code == IOCTL_INTERNAL_MOUSE_CONNECT && !NT_SUCCESS(Irp->IoStatus.Status))
        f->Upper.ClassService = NULL;
    if (code == IOCTL_MOUSE_QUERY_ATTRIBUTES && NT_SUCCESS(Irp->IoStatus.Status) &&
        f->Native && Irp->AssociatedIrp.SystemBuffer != NULL &&
        Irp->IoStatus.Information >= sizeof(MOUSE_ATTRIBUTES)) {
        PMOUSE_ATTRIBUTES a = (PMOUSE_ATTRIBUTES)Irp->AssociatedIrp.SystemBuffer;
        a->MouseIdentifier = WHEELMOUSE_I8042_HARDWARE;
        if (a->NumberOfButtons < 3)
            a->NumberOfButtons = 3;
    }
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return STATUS_SUCCESS;
}

static NTSTATUS FilterIoctl(WDM_EXT *X, PIRP Irp)
{
    PFLT *f = (PFLT *)(X + 1);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    PVOID input = sp->Parameters.DeviceIoControl.Type3InputBuffer;
    BOOLEAN completion = code == IOCTL_MOUSE_QUERY_ATTRIBUTES;
    NTSTATUS st;

    st = IoAcquireRemoveLock(&X->RemoveLock, Irp);
    if (!NT_SUCCESS(st))
        return WdmComplete(Irp, st, 0);
    /* The pointer-carrying class and i8042 requests are kernel internal
       requests (rdc-platform-drivers issue 06). Buffered queries pass. */
    if ((code & 3) == METHOD_NEITHER &&
        (sp->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL || Irp->RequestorMode != KernelMode)) {
        IoReleaseRemoveLock(&X->RemoveLock, Irp);
        return WdmComplete(Irp, Irp->RequestorMode != KernelMode ? STATUS_ACCESS_DENIED :
                           STATUS_INVALID_DEVICE_REQUEST, 0);
    }
    if (sp->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL) {
        switch (code) {
        case IOCTL_INTERNAL_MOUSE_CONNECT:
            if (input != NULL && sp->Parameters.DeviceIoControl.InputBufferLength >= sizeof(CONNECT_DATA)) {
                PCONNECT_DATA cd = (PCONNECT_DATA)input;
                if (f->Upper.ClassService != NULL) {
                    IoReleaseRemoveLock(&X->RemoveLock, Irp);
                    return WdmComplete(Irp, STATUS_SHARING_VIOLATION, 0);
                }
                f->Routed = 0;
                f->Upper = *cd;
                cd->ClassDeviceObject = X->Nt.Self;
                cd->ClassService = (PVOID)FltService;
                completion = TRUE;
            }
            break;
        case IOCTL_INTERNAL_I8042_HOOK_MOUSE:
            if (input != NULL && f->Want && f->Pad.Gate != PS2_GATE_BARE) {
                PINTERNAL_I8042_HOOK_MOUSE h = (PINTERNAL_I8042_HOOK_MOUSE)input;
                if (h->IsrRoutine != IsrHook) {
                    f->UpperCtx = h->Context;
                    f->UpperIsr = h->IsrRoutine;
                    h->Context = f;
                    h->IsrRoutine = IsrHook;
                }
                f->Hooked = TRUE;
                f->Pending = 1;
                f->ResetBytes++;
            }
            break;
        case IOCTL_INTERNAL_I8042_MOUSE_START_INFORMATION:
            if (input != NULL) {
                PINTERNAL_I8042_START_INFORMATION si = (PINTERNAL_I8042_START_INFORMATION)input;
                if (si->Size >= FIELD_OFFSET(INTERNAL_I8042_START_INFORMATION, Reserved))
                    f->Int = si->InterruptObject;
            }
            break;
        }
    }
    if (completion) {
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoSetCompletionRoutine(Irp, IoctlDone, X, TRUE, TRUE, TRUE);
        return IoCallDriver(X->Lower, Irp);
    }
    st = WdmPass(X, Irp);
    IoReleaseRemoveLock(&X->RemoveLock, Irp);
    return st;
}

#define PS2_FILTER(Id) { L##Id, WDM_FILTER, sizeof(PFLT), FilterAttach, FilterStart, \
                         FilterStop, FilterSuspend, FilterResume, FilterIoctl }

const WDM_ROLE WdmRoles[] = {
    PS2_FILTER("*PNP0F13"),
    PS2_FILTER("*PNP0F03"),
    PS2_FILTER("*PNP0F0B"),
    PS2_FILTER("*PNP0F0E"),
    PS2_FILTER("*PNP0F12"),
    PS2_FILTER("*PNP0F19"),
    PS2_FILTER("*PNP0F1C"),
    { NULL }
};

const WCHAR *const WdmEnumerators[] = { L"ACPI", L"ISAPNP", L"ROOT", L"BIOS", NULL };

const PLAT_IMAGE PlatImage = {
    PLAT_IMAGE_NAME, PLAT_FILE_VERSION_STRING, PLAT_SERVICE_NAME, NULL, NULL,
    Init, Service, Poll, NULL, NULL, Shutdown, NULL, NULL
};
