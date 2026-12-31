/*
 * ntps2.c - PS/2 keyboard and mouse (i8042 controller) for the winusbnt input
 * ports, so one driver serves every keyboard and pointing device and the
 * stock i8042prt can stay disabled.
 *
 * The i8042 is set up the way i8042prt does it: keyboard scan code set 2 with
 * the controller translating to set 1, mouse in IntelliMouse (wheel) or
 * IntelliMouse Explorer (wheel + buttons 4/5) mode when it answers the magic
 * sample rate knocks.  Bytes are read in the IRQ 1 / IRQ 12 service routines
 * and decoded in a DPC; keyboard and mouse data join the USB devices' data on
 * the same \Device\KeyboardPortN / \Device\PointerPortN, so the class drivers
 * and USER see one keyboard and one mouse however many are connected.
 * Without working interrupts the controller is polled by the winusbnt timer.
 *
 * Touch pads: before the IntelliMouse knocks the mouse is asked whether it is
 * a Synaptics, ALPS or Elantech touch pad (PS/2 core); one that is runs in its
 * native absolute mode, and the touch pad engine (ptp.c) makes pointer
 * motion, taps, two finger / edge scrolling (wheel) and ClickPad buttons of
 * its contacts; a trackpoint behind it moves the pointer, middle button +
 * motion scrolls.
 *
 * Registry (winusbnt Parameters): Ps2 = 0 off, 1 on, 2 auto (default: on when
 * the i8042prt service is disabled or missing); Ps2Touchpad = 0 plain mouse,
 * 1 native touch pad protocols (default).
 */

#include "ntdrv.h"
#include "mouse.h"
#include "ntwireclock.h"
#include "tpoint.h"
#include "tpguest.h"
#include "stickscroll.h"
#include "rdchsetrd.h"
#include "rdchset.h"
#include "wh_transport.h"
#include "wh_host.h"
#ifdef RDC_NT_STATUS
#include "rdchlive.h"
#endif

wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    if (host != PS2PAD_AUX_PORT) return WH_INVALID;
    OsSleepMs((us + 999UL) / 1000);
    return WH_OK;
}

/* The clock of the bytes and of Ps2PadTickAt, which end what this one starts;
   OsTimeMs counts from another start. */
ULONG Ps2ProbeTimeMs(void)
{
    return Ps2NtWireMs();
}
#include "smbtp.h"

#define P_DATA          0x60
#define P_STATUS        0x64
#define P_CMD           0x64

#define ST_OBF          0x01
#define ST_IBF          0x02
#define ST_AUX          0x20
#define ST_TIMEOUT      0x40
#define ST_PARITY       0x80

#define CCB_KBD_INT     0x01
#define CCB_AUX_INT     0x02
#define CCB_KBD_OFF     0x10
#define CCB_AUX_OFF     0x20
#define CCB_XLATE       0x40

#define RING            256

#define AUX_REPLY_DEBT_MAX  8
#define AUX_REPLY_TICKS     2

typedef struct _PS2 {
    BOOLEAN     Present;            /* controller found */
    BOOLEAN     Kbd;                /* keyboard side served */
    BOOLEAN     KbdSilent;          /* no answer and no key yet */
    BOOLEAN     Aux;                /* mouse answered */
    UCHAR       Ccb;
    PKINTERRUPT KbdInt;
    PKINTERRUPT AuxInt;
    KSPIN_LOCK  IntLock, DpcLock;
    KDPC        Dpc;
    BOOLEAN     Polling;
    /* bytes from the ISRs: value | 0x100 for the mouse */
    USHORT      Ring[RING];
    ULONG       RingMs[RING];
    ULONG RingDrops[RING], DropsSeen;
    volatile ULONG Drops;
    volatile ULONG Head, Tail;
    UCHAR       HeldAux[RING];     /* data deferred by the DPC, separate from command replies */
    ULONG       HeldAuxMs[RING];
    ULONG       HeldAuxCount;      /* protected by DpcLock */
    BOOLEAN     HeldAuxOverrun;
    /* keyboard decoder */
    UCHAR       KeyPrefix;          /* 0, 0xE0, 0xE1 */
    /* mouse decoder */
    PS2_MOUSE   Mouse;
    BOOLEAN     AuxTimeUnknown;    /* no quiet interval is known across input loss */
    UCHAR       Buttons;
    BOOLEAN     Rearming;           /* worker owns AUX replies during re-arm */
    UCHAR       ReplyHead, ReplyTail;
    UCHAR       AuxReplies[16];
    ULONG       AuxReplyMs[16];
    UCHAR       AuxReset;           /* saw 0xAA from the mouse: re-arm it */
    ULONG       AuxReplyUntil[AUX_REPLY_DEBT_MAX];  /* FIFO of late reply deadlines */
    UCHAR       AuxDebtHead;
    UCHAR       DropAuxAck;         /* timed-out AUX commands still owed a reply */
    BOOLEAN     AuxSmbus;           /* the mouse is a touch pad driven on SMBus (smbtp.c) */
    UCHAR       Leds;
    UCHAR       Typematic;          /* PS/2 typematic byte */
    UCHAR       Native;             /* touch pad in its own protocol (Pad) */
    UCHAR       PadPrev;            /* buttons of the last pad event */
    USHORT      AuxLast2;           /* native: the last two bytes (AA 00 then silence = the pad reset itself) */
    ULONG       AuxLastMs;
    ULONG       KeyCount, MouseCount;
    PS2PAD      Pad;
    /* A TrackPoint alone on the relative route (record 0013, section 14.3). */
    BOOLEAN     StickAlone, StickSeen;
    ULONG       StickFrameMs;
    STICK_SCROLL Scroll;            /* the lone stick's middle button */
#ifdef RDC_NT_STATUS
    /* Record 0047, under DpcLock. LiveRel: the mouse or lone stick. */
    struct rdch_live_data LivePad, LiveRel, LiveKbd;
    ULONG       LivePackets, RelGeneration;
    UCHAR       StickVariant;
#endif
} PS2;

static PS2 Ps;
static SMB_PS2_TAKE_OVER BootTakeOver;
static BOOLEAN LiveHandOff;
static BOOLEAN RestorePending;

void VmwHostStart(void);                /* vmwhost.c */

#ifdef RDC_NT_STATUS
#include "rdchstat.h"

static ULONG PadGeneration;

static void PadDetected(void)
{
    if (++PadGeneration == 0) ++PadGeneration;
}

/* Record 0013, section 14.1: a stick sends nothing at rest. */
#define STICK_ACTIVE_MS 300
#define STICK_AHEAD_MS 1000

static ULONG StickAloneRow(struct rdch_st_row *Rows, BOOLEAN Stopped)
{
    struct rdch_st_row row = { 1, 0, RDCH_ST_KIND_STICK,
                               RDCH_ST_S_PRESENT | RDCH_ST_S_ACTIVITY_AVAILABLE, 0, 0, 0, 0 };
    /* Read the clock outside DpcLock: OsTimeMs takes its own lock. */
    ULONG now = OsTimeMs();
    KIRQL old;

    row.generation = PadGeneration;
    KeAcquireSpinLock(&Ps.DpcLock, &old);
    if (Ps.Aux && !Stopped) {
        row.state |= RDCH_ST_S_ENABLED;
        /* A frame can land after the clock was read; an expired stamp is
           forgotten so a wrapped clock cannot revive it. */
        if (Ps.StickSeen && (now - Ps.StickFrameMs < STICK_ACTIVE_MS ||
                             Ps.StickFrameMs - now < STICK_AHEAD_MS))
            row.state |= RDCH_ST_S_TOUCHING;
        else
            Ps.StickSeen = FALSE;
    }
    KeReleaseSpinLock(&Ps.DpcLock, old);
    Rows[0] = row;
    return 1;
}

/* AuxWorker excludes reconfiguration; DpcLock excludes pad decoding. */
ULONG NtPs2StatusRows(struct rdch_st_row *Rows, ULONG Max, BOOLEAN Stopped)
{
    struct rdch_st_row row = { 1, 0, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT, 0, 0, 0, 0 };
    struct rdch_st_row stick = { 0, 0, 0, 0, 0, 0, 0, 0 };
    BOOLEAN hasStick = FALSE;
    ULONG now;
    KIRQL old;

    if (Max == 0 || PadGeneration == 0) return 0;
    /* The VMware mouse is a mouse here too: no pad row (record 0027 section 7). */
    if ((!Ps.Native || Ps.Pad.Proto == PS2PAD_VMMOUSE) && !Ps.AuxSmbus && !RestorePending)
        return Ps.StickAlone ? StickAloneRow(Rows, Stopped) : 0;
    row.generation = PadGeneration;
    now = OsTimeMs();
    KeAcquireSpinLock(&Ps.DpcLock, &old);
    if (Ps.Aux && Ps.Native && !Ps.AuxSmbus && !Stopped && !RestorePending)
        row.state |= RDCH_ST_S_ENABLED;
    if (RestorePending || (!LiveHandOff && Ps.Native && !Ps.Aux)) {
        row.state |= RDCH_ST_S_FAULT_OR_REFUSED;
        row.reason |= RDCH_ST_R_DEVICE_FAULT;
    }
    if (Ps.Native && !Ps.AuxSmbus) {
        row.state |= RDCH_ST_S_ACTIVITY_AVAILABLE;
        /* The stick shares the pad's route, so it shares Enabled and faults. */
        hasStick = Max > 1 && Ps2PadHasStick(&Ps.Pad);
        stick = row;
        stick.kind = RDCH_ST_KIND_STICK;
        if ((row.state & RDCH_ST_S_ENABLED) && Ps.Pad.Ptp.PrevN != 0)
            row.state |= RDCH_ST_S_TOUCHING;
        if (hasStick && (stick.state & RDCH_ST_S_ENABLED) &&
            Ps2StickTouching(&Ps.Pad, now))
            stick.state |= RDCH_ST_S_TOUCHING;
    } else {
        row.reason |= RDCH_ST_R_ACTIVITY_UNAVAILABLE;
    }
    KeReleaseSpinLock(&Ps.DpcLock, old);
    Rows[0] = row;
    if (!hasStick) return 1;
    Rows[1] = stick;
    return 2;
}

/* Record 0047: the rows of Status, the mouse on the relative route and the
   keyboard. The caller's gate serializes the reads, AuxWorker the set-ups. */
ULONG NtPs2LiveRows(struct rdch_live_row *Rows, ULONG Max, BOOLEAN Stopped)
{
    struct rdch_st_row status[2];
    ULONG count, i, now = OsTimeMs();
    BOOLEAN mouse;
    KIRQL old;

    if (Max < 4) return 0;
    count = NtPs2StatusRows(status, 2, Stopped);
    KeAcquireSpinLock(&Ps.DpcLock, &old);
    for (i = 0; i < count; i++) {
        const struct rdch_st_row *st = &status[i];
        struct rdch_live_row *row = &Rows[i];

        rdch_live_row(row, st->id, st->generation, st->kind, (st->state & RDCH_ST_S_ENABLED) != 0);
        if (!(st->state & RDCH_ST_S_ACTIVITY_AVAILABLE)) continue;
        if (st->kind == RDCH_ST_KIND_STICK) {
            rdch_live_fill(row, &rdch_live, Ps.StickAlone ? &Ps.LiveRel : &Ps2StickLive, now);
            row->hw_buttons = Ps.StickAlone ? Ps.Mouse.buttons :
                              (ULONG)(Ps.Pad.StickButtons | (Ps.Pad.StickMid ? 4 : 0));
            row->flags |= RDCH_LV_S_HW_BUTTONS;
            if (Ps.StickVariant == TP_VARIANT_IBM) row->flags |= RDCH_LV_S_IBM_STICK;
            continue;
        }
        rdch_live_fill(row, &rdch_live, &Ps.LivePad, now);
        PtpLive(&Ps.Pad.Ptp, row, (BOOLEAN)((st->state & RDCH_ST_S_TOUCHING) != 0));
        if (Ps2PadHasPressure(&Ps.Pad)) {
            row->flags |= RDCH_LV_S_PRESSURE;
            row->pressure_max = Ps.Pad.Proto == PS2PAD_SYNAPTICS ? 255 : 127;
            if (row->contacts) row->c[0].pressure = Ps.Pad.Pressure;
        }
    }
    mouse = (BOOLEAN)(Ps.Present && Ps.Aux && !Ps.StickAlone && !Stopped && !Ps.AuxSmbus && count == 0);
    if (mouse) {
        rdch_live_row(&Rows[count], RDCH_LV_ID_MOUSE, Ps.RelGeneration + 1, RDCH_LV_KIND_MOUSE, 1);
        rdch_live_fill(&Rows[count], &rdch_live, Ps.Native ? &Ps.LivePad : &Ps.LiveRel, now);
        Rows[count].hw_buttons = Ps.Native ? Ps.PadPrev : Ps.Buttons;
        Rows[count++].flags |= RDCH_LV_S_HW_BUTTONS;
    }
    if (Ps.Present && Ps.Kbd && !Ps.KbdSilent) {
        rdch_live_row(&Rows[count], RDCH_LV_ID_KEYBOARD, 1, RDCH_LV_KIND_KEYBOARD, 1);
        rdch_live_fill(&Rows[count++], &rdch_live, &Ps.LiveKbd, now);
    }
    KeReleaseSpinLock(&Ps.DpcLock, old);
    return count;
}
#endif

void NtPs2SetSmbusTakeOver(SMB_PS2_TAKE_OVER TakeOver)
{
    BootTakeOver = TakeOver;
}

/* ------------------------------------------------------------------ */
/* polled controller access (initialisation and synchronised sections) */
/* ------------------------------------------------------------------ */
static BOOLEAN WaitIn(ULONG Tries)
{
    ULONG i;
    for (i = 0; i < Tries; i++) {
        if (!(READ_PORT_UCHAR((PUCHAR)P_STATUS) & ST_IBF)) return TRUE;
        KeStallExecutionProcessor(1);
    }
    return FALSE;
}

static BOOLEAN Cmd(UCHAR c)
{
    if (!WaitIn(20000)) return FALSE;
    WRITE_PORT_UCHAR((PUCHAR)P_CMD, c);
    return TRUE;
}

static BOOLEAN Data(UCHAR d)
{
    if (!WaitIn(20000)) return FALSE;
    WRITE_PORT_UCHAR((PUCHAR)P_DATA, d);
    return TRUE;
}

static void RingPutAt(USHORT v, ULONG now)
{
    ULONG n = (Ps.Head + 1) % RING;
    if (n != Ps.Tail) {
        Ps.Ring[Ps.Head] = v;
        Ps.RingMs[Ps.Head] = now;
        Ps.RingDrops[Ps.Head] = Ps.Drops;
        Ps.Head = n;
    } else if (v & 0x100) {
        Ps.Drops++;
    }
}

static void RingPut(USHORT v)
{
    RingPutAt(v, v & 0x100 ? Ps2NtWireMs() : 0);
}

/* Called under controller synchronization when live, or before IRQ setup. */
/* The interrupt handler also checks deadlines. OsTimeMs takes a lock
   intended for callers at or below DISPATCH_LEVEL. */
static ULONG AuxReplyClock(void)
{
#ifdef USB_HARNESS
    return OsTimeMs();
#else
    LARGE_INTEGER ticks;

    KeQueryTickCount(&ticks);
    return ticks.LowPart;
#endif
}

static void RetireAuxReply(void)
{
    Ps.AuxDebtHead = (UCHAR)((Ps.AuxDebtHead + 1) % AUX_REPLY_DEBT_MAX);
    Ps.DropAuxAck--;
}

static void ExpireAuxReplies(void)
{
    ULONG now = AuxReplyClock();

    while (Ps.DropAuxAck && (LONG)(now - Ps.AuxReplyUntil[Ps.AuxDebtHead]) >= 0)
        RetireAuxReply();
}

static void QueueByte(BOOLEAN Aux, UCHAR Byte)
{
    if (Aux && Ps.DropAuxAck && (Byte == 0xFA || Byte == 0xFE || Byte == 0xFC)) {
        ExpireAuxReplies();
        if (Ps.DropAuxAck) {
            RetireAuxReply();
            return;
        }
    }
    if (Aux && Ps.Rearming) {
        UCHAR next = (UCHAR)((Ps.ReplyHead + 1) % sizeof(Ps.AuxReplies));
        if (next != Ps.ReplyTail) {
            Ps.AuxReplies[Ps.ReplyHead] = Byte;
            Ps.AuxReplyMs[Ps.ReplyHead] = Ps2NtWireMs();
            Ps.ReplyHead = next;
        }
    } else {
        RingPut((USHORT)(Byte | (Aux ? 0x100 : 0)));
    }
}

static int ReadRearmReply(ULONG Ms);
static BOOLEAN WriteRearmByte(UCHAR Byte);

/* next byte from the device class (aux or not) within ms; other bytes go to the ring */
static int Read(BOOLEAN aux, ULONG ms)
{
    ULONG i;
    if (aux && Ps.Rearming) return ReadRearmReply(ms);
    for (i = 0; i < ms * 100; i++) {
        UCHAR st = READ_PORT_UCHAR((PUCHAR)P_STATUS);
        if (st & ST_OBF) {
            UCHAR b = READ_PORT_UCHAR((PUCHAR)P_DATA);
            BOOLEAN isAux = (st & ST_AUX) != 0;
            if (isAux == aux) return b;
            QueueByte(isAux, b);
            continue;
        }
        KeStallExecutionProcessor(10);
    }
    return -1;
}

static void Flush(void)
{
    ULONG i;
    for (i = 0; i < 64 && (READ_PORT_UCHAR((PUCHAR)P_STATUS) & ST_OBF); i++) {
        (void)READ_PORT_UCHAR((PUCHAR)P_DATA);
        KeStallExecutionProcessor(50);
    }
}

/* controller command with a result byte */
static int CmdRead(UCHAR c)
{
    ULONG i;
    if (!Cmd(c)) return -1;
    for (i = 0; i < 2000; i++) {
        if (READ_PORT_UCHAR((PUCHAR)P_STATUS) & ST_OBF) return READ_PORT_UCHAR((PUCHAR)P_DATA);
        KeStallExecutionProcessor(10);
    }
    return -1;
}

/* Keyboard bytes kept while one reply is awaited, at most.  A keyboard holds 16
   bytes, so no more than that stand in front of its reply; twice as many are
   allowed for keys that arrive while it waits.  FEh in the stream (the release
   of the ABNT C2 key in set 1) counts as RESEND, as it does in i8042prt. */
#define KBD_AHEAD_MAX 32

/* byte to a device, sent up to Sends times while the device asks for it again; the last reply
   or -1.  The device must answer within 25 ms, slow ones get 100.

   Mouse: bytes that are neither ACK nor resend - the late AA 00 of a slow reset, a packet
   that was under way - are skipped, as Linux' libps2 does.

   Keyboard: only FA (ACK) and FE (resend) answer a command, as in i8042prt.  Every other
   byte is what the user typed while the command went out, and it joins the ring in its
   order: a release thrown away would leave a key or Shift held down. */
static int SendReply(BOOLEAN aux, UCHAR b, int Sends)
{
    int r = -1, tries, n;
    for (tries = 0; tries < Sends; tries++) {
        if (aux && Ps.Rearming) {
            if (!WriteRearmByte(b)) return -1;
        } else {
            if (aux && !Cmd(0xD4)) return -1;
            if (!Data(b)) return -1;
        }
        for (n = 0; n < (aux ? 8 : KBD_AHEAD_MAX); n++) {
            r = Read(aux, 100);
            if (r < 0 || r == 0xFA || r == 0xFE || (aux && r == 0xFC)) break;
            if (!aux) QueueByte(FALSE, (UCHAR)r);
        }
        if (r != 0xFE) break;
    }
    return r;
}

static BOOLEAN Send(BOOLEAN aux, UCHAR b)
{
    return (BOOLEAN)(SendReply(aux, b, 3) == 0xFA);
}

static BOOLEAN KbdInit(void)
{
    if (!Send(FALSE, 0xFF)) {                             /* reset */
        /* some keyboards (and KVMs) do not ACK a reset: try to talk to it anyway */
        if (!Send(FALSE, 0xF5)) {
            Send(FALSE, 0xF4);     /* the F5 may have arrived without its ACK */
            return FALSE;
        }
    } else {
        /* Allow time for BAT, but a scan byte can arrive before the reply. */
        (void)Read(FALSE, 2500);
    }
    Send(FALSE, 0xED); Send(FALSE, Ps.Leds);
    Send(FALSE, 0xF3); Send(FALSE, Ps.Typematic);
    return Send(FALSE, 0xF4);                             /* enable scanning */
}

/* aux port access for the touch pad identification of smbtp.c */
static BOOLEAN SmbusAuxCommand(UCHAR Command);

static BOOLEAN IoSend(void *Ctx, UCHAR B)
{
    (void)Ctx;
    if (Ps.AuxSmbus) return SmbusAuxCommand(B);
    return Send(TRUE, B);
}
static int IoRead(void *Ctx, ULONG Ms) { (void)Ctx; return Read(TRUE, Ms); }
static const SMB_PS2_IO Ps2Io = { NULL, IoSend, IoRead };

const SMB_PS2_IO *NtPs2PadIo(void)
{
    return &Ps2Io;
}

static BOOLEAN PadSend(void *Ctx, UCHAR B) { (void)Ctx; return Send(TRUE, B); }
static int PadRead(void *Ctx, ULONG Ms) { (void)Ctx; return Read(TRUE, Ms); }
static const PS2PAD_IO PadIo = { NULL, PadSend, PadRead };

wh_s32 wh_ps2_send_once(const PS2PAD_IO *transaction, wh_u8 byte)
{
    (void)transaction;
    return SendReply(TRUE, byte, 1) == 0xFA ? WH_OK : WH_NACK;
}

/* touch pad events (DPC) */
static void PadOut(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    USB_MOUSE_EVENT e;
    (void)Ctx;
#ifdef RDC_NT_STATUS
    if (RDCH_LIVE_ON(&rdch_live) && !Ps2InStick)
        rdch_live_pointer(&rdch_live, &Ps.LivePad, OsTimeMs(), Buttons, Dx, Dy, Wheel, Pan);
#endif
    if (Ps2PadEvent(&Ps.PadPrev, Buttons, Dx, Dy, Wheel, Pan, &e)) {
        Ps.MouseCount++;
        OsMouseInput(&e);
    }
}

/* touch screen position of a pad family (DPC), 0 - 65535 */
static void PadAbs(void *Ctx, UCHAR Buttons, ULONG X, ULONG Y, SHORT Wheel)
{
    USB_MOUSE_EVENT e;

    (void)Ctx;
#ifdef RDC_NT_STATUS
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, &Ps.LivePad, OsTimeMs(), Buttons, 0, 0, Wheel, 0);
#endif
    RtlZeroMemory(&e, sizeof(e));
    Ps2PadEvent(&Ps.PadPrev, Buttons, 0, 0, Wheel, 0, &e);
    e.Absolute = 1;
    e.X = (LONG)X;
    e.Y = (LONG)Y;
    Ps.MouseCount++;
    OsMouseInput(&e);
}

/* the self test of a reset takes 300 - 900 ms, on some trackpoints and touch pads over 1 s */
static BOOLEAN MouseReset(void)
{
    WH_PS2_RESET result;

    return (BOOLEAN)(wh_ps2_reset(&PadIo, &result) == WH_OK);
}

static wh_s32 PadDiagnostic(void *host, wh_u16 event_id, wh_s32 status, wh_u32 count)
{
    const PS2PAD *pad = host;

    (void)status; (void)count;
    if (event_id == WH_PS2_DIAG_PROBE && pad->Info[0])
        UsbLog(LOG_INFO, "ps2: %s\n", pad->Info);
    return WH_OK;
}

static wh_s32 RelativeParameters(void *host, wh_u8 *rate, wh_u8 *resolution)
{
    static const UCHAR rates[] = { 10, 20, 40, 60, 80, 100, 200 };
    ULONG want = OsGetConfig("Ps2MouseRate", 100);
    ULONG res = OsGetConfig("Ps2MouseResolution", 2);
    unsigned i;

    (void)host;
    *rate = 100;
    for (i = 0; i < sizeof(rates) && rates[i] <= want; i++) *rate = rates[i];
    *resolution = (UCHAR)(res > 3 ? 3 : res);
    return WH_OK;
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

static void RelativeOut(void *ctx, UCHAR buttons, LONG x, LONG y, SHORT wheel, SHORT pan);

static BOOLEAN SetupRelative(void)
{
    TP_INFO stick;
    BOOLEAN identified;

#ifdef RDC_NT_STATUS
    if (++Ps.RelGeneration == 0xFFFFFFFFUL) Ps.RelGeneration = 0;
    Ps.StickVariant = 0;
#endif
    Ps.StickAlone = FALSE;
    Ps.Scroll.Held = 0;
    if (!Send(TRUE, 0xF6) ||
        wh_ps2_mouse_mode(&PadIo, WH_PS2_MOUSE_PROBE, &Ps.Mouse.id) != WH_OK) return FALSE;
    identified = TpDetectRoute(TP_DIRECT, &PadIo, NULL, Ps.Mouse.id, &stick) != 0;
#ifdef RDC_NT_STATUS
    if (identified) Ps.StickVariant = stick.Variant;
#endif
    if (identified) {
        TP_SETTINGS settings;
        char name[64];

        TpDescribe(&stick, name, sizeof(name));
        UsbLog(LOG_INFO, "ps2: %s\n", name);
        /* Record 0027, section 9: after each detection, so after each reset. */
        StickSettings(&settings);
        if (!TpStart(&PadIo, &stick, &settings)) {
            UsbLog(LOG_INFO, "ps2: the TrackPoint did not take all its settings\n");
            /* The next command would be the argument it waits for. */
            if ((stick.Start & TP_START_LOST) && !MouseReset()) return FALSE;
        }
        UsbLog(LOG_INFO, "ps2: TrackPoint %s middle button, %u settings written, uncertain %u\n",
               TpHasMiddle(&stick) ? "with" : "no", (unsigned)stick.Applied, (unsigned)stick.Uncertain);
    }
    if (Ps2MouseApply(&PadIo, RelativeParameters, NULL) != WH_OK) return FALSE;
    Ps.Pad.Out = RelativeOut;
    Ps.Pad.OutCtx = NULL;
    wh_ps2_reset_notice(&Ps.Mouse.rx, Ps2NtWireMs(), 0);
    if (identified) {
        /* The identification reply is the evidence of a stick (0013 s14.3);
           it is published only once the route is set up. */
        Ps.StickSeen = FALSE;
#ifdef RDC_NT_STATUS
        PadDetected();
#endif
        Ps.StickAlone = TRUE;
    }
    return TRUE;
}

/* Record 0027 section 3.2: asked before the first extension command of every
   path. The answer is stored with the pad state. */
static UCHAR AuxGate(void)
{
    return Ps2PadGate(&Ps.Pad, PS2PAD_AUX_PORT);
}

/* A FocalTech pad that is not in its native mode: reset, enable and nothing
   else, then the plain three-byte path. */
static BOOLEAN SetupBare(void)
{
    UCHAR fault = Ps2BareStart(&Ps.Pad, &PadIo);

    Ps.Native = 0;
    if (fault != PS2_BARE_OK) {
        UsbLog(LOG_ERR, "ps2: FocalTech touch pad lost, no plain mouse (step %u)\n", fault);
        return FALSE;
    }
    Ps.Mouse.id = Ps.Mouse.buttons = 0;
    Ps.Pad.Out = RelativeOut;
    Ps.Pad.OutCtx = NULL;
    wh_ps2_reset_notice(&Ps.Mouse.rx, Ps2NtWireMs(), 0);
    UsbLog(LOG_INFO, "ps2: FocalTech touch pad as a plain PS/2 mouse\n");
    return TRUE;
}

/* Reporting on, then the TrackPoint behind the pad (record 0027, section 9),
 * then the pad's own start. */
static BOOLEAN PadStart(void)
{
    TP_SETTINGS settings;
    TP_INFO guest;

    if (!Send(TRUE, 0xF4)) return FALSE;
    StickSettings(&settings);
    if (!Ps2StickSetup(&Ps.Pad, &PadIo, &settings, &guest))
        Ps.Pad.Stick = 0;                       /* no Enable for the guest; the pad goes on */
#ifdef RDC_NT_STATUS
    Ps.StickVariant = guest.Variant;
#endif
    if (guest.Variant) {
        char name[64];

        TpDescribe(&guest, name, sizeof(name));
        UsbLog(LOG_INFO, "ps2: %s\n", name);
        UsbLog(LOG_INFO, "ps2: TrackPoint %s middle button, %u settings written, uncertain %u\n",
               TpHasMiddle(&guest) ? "with" : "no", (unsigned)guest.Applied, (unsigned)guest.Uncertain);
    }
    Ps2PadStarted(&Ps.Pad, &PadIo);
    return TRUE;
}

/* Under DpcLock: a changed StickMiddleScroll while the middle button is up. */
static ULONG StickSerial;

BOOLEAN NtPs2StickHeld(void)
{
    return (BOOLEAN)(Ps.Scroll.Held || Ps.Pad.StickMid || ((Ps.Buttons | Ps.PadPrev | Ps.Pad.StickButtons) & 4));
}

static void StickSettingsAgain(void)
{
    if (StickSerial == RdcSetSerial || NtPs2StickHeld()) return;
    StickSerial = RdcSetSerial;
    Ps.Pad.StickNoScroll = !RdcGetConfig(RDC_SET_StickMiddleScroll, RDC_SET_StickMiddleScroll_DEFAULT);
}

static BOOLEAN MouseSetup(void)
{
    UCHAR gate = AuxGate();

    Ps.Native = 0;
    Ps.StickAlone = FALSE;
    Ps.Pad.StickNoScroll = !RdcGetConfig(RDC_SET_StickMiddleScroll, RDC_SET_StickMiddleScroll_DEFAULT);
    if (gate == PS2_GATE_BARE || gate == PS2_GATE_OWNED_BARE) return SetupBare();
    /* a BYD pad gives nothing to probe for: only the setting names it */
    Ps.Pad.Select = (UCHAR)(RdcGetConfig(RDC_SET_Ps2Byd, RDC_SET_Ps2Byd_DEFAULT) ?
        PS2PAD_BYD : 0);
    if (OsGetConfig("Ps2Touchpad", 1)) {
        int r = Ps2PadDetect(&Ps.Pad, &PadIo, PadOut, NULL);
        wh_diag(&Ps.Pad, WH_PS2_DIAG_PROBE, PadDiagnostic, &Ps.Pad);
        if (r != PS2PAD_NONE) {
#ifdef RDC_NT_STATUS
            PadDetected();
#endif
            Ps.Native = 1;
            Ps.PadPrev = 0;
            wh_ps2_reset_notice(&Ps.Mouse.rx, Ps2NtWireMs(), 0);
            if (PadStart()) {
                UsbLog(LOG_INFO, "ps2: %s in its native mode\n", Ps.Pad.Name);
                return TRUE;
            }
            /* Set up but not enabled: a reset makes a plain mouse of it, and
               fails for a device that is gone. */
            Ps.Native = 0;
            Ps2PadStop(&Ps.Pad);
        }
        /* not a touch pad we know (or one left relative): from the start, as a mouse */
        if (Ps.Pad.Name[0]) UsbLog(LOG_INFO, "ps2: %s as a plain mouse\n", Ps.Pad.Name);
        if (gate != PS2_GATE_OPEN) return SetupBare();
        /* A late BAT/ID from the failed probe cannot validate a new reset. */
        if (Ps.Pad.Probe.reset_failed) return FALSE;
        if (Ps.Pad.Probe.reply_missing) {
            wh_ps2_settle_status(&PadIo, &Ps.Pad.Probe.reply_missing);
        } else {
            if (Ps.Pad.Probe.route_uncertain) return FALSE;
            Send(TRUE, 0xF6);
        }
        if (!MouseReset()) return FALSE;
    }
    if (gate != PS2_GATE_OPEN) return SetupBare();
    return SetupRelative();
}

/* ------------------------------------------------------------------ */
/* decoding (DPC)                                                      */
/* ------------------------------------------------------------------ */
static BOOLEAN MouseInit(void)
{
    /* The SMBus identification sends the pad's extension commands too. */
    if (AuxGate() != PS2_GATE_OPEN) return MouseSetup();
    if (!MouseReset()) return FALSE;
    if (BootTakeOver != NULL && BootTakeOver(&Ps2Io)) {
        Ps.AuxSmbus = TRUE;
#ifdef RDC_NT_STATUS
        PadDetected();
#endif
        return FALSE;
    }
    return MouseSetup();
}

static void KbdByte(UCHAR b)
{
    USB_KEY_EVENT e;
    /* ACK, resend, overrun.  (0xAA is not dropped: in set 1 it is the break code of the left
       shift key - a keyboard's self test result looks the same, i8042prt passes it on too) */
    if (b == 0xFA || b == 0xFE || b == 0x00 || b == 0xFF) return;
    Ps.KbdSilent = FALSE;
    if (b == 0xE0 || b == 0xE1) { Ps.KeyPrefix = b; return; }
    e.MakeCode = (USHORT)(b & 0x7F);
    e.Flags = (USHORT)((b & 0x80) ? UKEY_BREAK : UKEY_MAKE);
    if (Ps.KeyPrefix == 0xE0) e.Flags |= UKEY_E0;
    if (Ps.KeyPrefix == 0xE1) e.Flags |= UKEY_E1;
    Ps.KeyPrefix = 0;
    /* fake shifts around the extended keys (E0 2A / E0 AA / E0 36 / E0 B6) are dropped,
       as i8042prt does */
    if ((e.Flags & UKEY_E0) && (e.MakeCode == 0x2A || e.MakeCode == 0x36)) return;
    Ps.KeyCount++;
    OsKbdInput(&e, 1);
#ifdef RDC_NT_STATUS
    if (RDCH_LIVE_ON(&rdch_live)) rdch_live_key(&rdch_live, &Ps.LiveKbd, OsTimeMs());
#endif
}

static void RelativeOut(void *ctx, UCHAR buttons, LONG x, LONG y, SHORT wheel, SHORT pan)
{
    USB_MOUSE_EVENT e;

    (void)ctx;
#ifdef RDC_NT_STATUS
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, &Ps.LiveRel, OsTimeMs(), buttons, x, y, wheel, pan);
#endif
    if (Ps.StickAlone) {
        Ps.StickFrameMs = OsTimeMs();
        Ps.StickSeen = TRUE;
    }
    if (Ps.StickAlone && !Ps.Pad.StickNoScroll) {
        int click;

        wheel = (SHORT)(wheel + StickScrollStep(&Ps.Scroll, buttons & 4, &x, &y, &click));
        buttons &= ~4;
        if (click && Ps2MouseEvent(&Ps.Buttons, (UCHAR)(buttons | 4), 0, 0, 0, 0, &e)) {
            Ps.MouseCount++;
            OsMouseInput(&e);
        }
    }
    Ps2MouseEvent(&Ps.Buttons, buttons, x, y, wheel, pan, &e);
    Ps.MouseCount++;
    OsMouseInput(&e);
}

static void MouseByte(UCHAR b, ULONG now)
{
    if (Ps.AuxSmbus || Ps.AuxReset) return;
    StickSettingsAgain();
    if (Ps.Native) {
        Ps.AuxLast2 = (USHORT)((Ps.AuxLast2 << 8) | b);
        Ps.AuxLastMs = now;
        Ps2PadByteAt(&Ps.Pad, b, now);
#ifdef RDC_NT_STATUS
        if (RDCH_LIVE_ON(&rdch_live) && Ps.Pad.Packets != Ps.LivePackets) {
            Ps.LivePackets = Ps.Pad.Packets;
            rdch_live_touch(&rdch_live, &Ps.LivePad, OsTimeMs(), (rdch_u32)Ps.Pad.Ptp.PrevN);
        }
#endif
        return;
    }
    if (Ps.AuxTimeUnknown) {
        wh_ps2_reset_notice(&Ps.Mouse.rx, now, 0);
        Ps.AuxTimeUnknown = FALSE;
    }
    if (Ps2MouseFeed(&Ps.Mouse, now, b, &Ps.Pad) == WH_NOT_READY)
        Ps.AuxReset = 1;
}

static void AuxInputLost(ULONG count)
{
    if (!count) return;
    if (Ps.Rearming) Ps.HeldAuxCount = 0;
    Ps2PadInputLost(&Ps.Pad, count);
    wh_ps2_reset_notice(&Ps.Mouse.rx, Ps.Mouse.rx.last_ms, 0);
    Ps.AuxTimeUnknown = TRUE;
    Ps.AuxLast2 = 0;
    Ps.Mouse.rx.errors += count;
}

static void DecodeQueued(void)
{
    if (!Ps.Rearming) {
        ULONG i;

        if (Ps.HeldAuxOverrun) {
            /* A gap in the held stream can splice two different packets. */
            AuxInputLost(1);
            Ps.HeldAuxOverrun = FALSE;
        } else {
            for (i = 0; i < Ps.HeldAuxCount; i++) MouseByte(Ps.HeldAux[i], Ps.HeldAuxMs[i]);
        }
        Ps.HeldAuxCount = 0;
    }
    for (;;) {
        ULONG drops = Ps.Drops, now;
        USHORT v;

        if (Ps.Tail == Ps.Head) {
            AuxInputLost(drops - Ps.DropsSeen);
            Ps.DropsSeen = drops;
            break;
        }
        v = Ps.Ring[Ps.Tail];
        now = Ps.RingMs[Ps.Tail];
        drops = Ps.RingDrops[Ps.Tail];
        Ps.Tail = (Ps.Tail + 1) % RING;
        AuxInputLost(drops - Ps.DropsSeen);
        Ps.DropsSeen = drops;
        if (!(v & 0x100)) {
            KbdByte((UCHAR)v);
        } else if (!Ps.Rearming) {
            MouseByte((UCHAR)v, now);
        } else if (Ps.HeldAuxCount < sizeof(Ps.HeldAux)) {
            Ps.HeldAuxMs[Ps.HeldAuxCount] = now;
            Ps.HeldAux[Ps.HeldAuxCount++] = (UCHAR)v;
        } else {
            Ps.HeldAuxOverrun = TRUE;
        }
    }
    if (!Ps.Rearming && !Ps.AuxSmbus && Ps.Native) Ps2PadService(&Ps.Pad);
    if (!Ps.Rearming && !Ps.AuxSmbus && Ps.Native && Ps2PadBusy(&Ps.Pad)) {
        Ps2PadTickAt(&Ps.Pad, Ps2NtWireMs());                                /* the end of a tap click */
    }
}

static VOID NTAPI Ps2Dpc(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2)
{
    KIRQL irql;

    (void)Dpc; (void)Ctx; (void)A1; (void)A2;
    KeAcquireSpinLock(&Ps.DpcLock, &irql);
    DecodeQueued();
    KeReleaseSpinLock(&Ps.DpcLock, irql);
}

/* ------------------------------------------------------------------ */
/* interrupts                                                          */
/* ------------------------------------------------------------------ */
static BOOLEAN NTAPI Ps2Isr(PKINTERRUPT Int, PVOID Ctx)
{
    BOOLEAN mine = FALSE;
    ULONG i;
    (void)Int; (void)Ctx;
    for (i = 0; i < 16; i++) {
        UCHAR st = READ_PORT_UCHAR((PUCHAR)P_STATUS), b;
        if (!(st & ST_OBF)) break;
        b = READ_PORT_UCHAR((PUCHAR)P_DATA);
        QueueByte((BOOLEAN)((st & ST_AUX) != 0), b);
        mine = TRUE;
    }
    if (mine) KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);
    return mine;
}

/* Both IRQs use IntLock and a common synchronization IRQL. Prefer the
   interrupt for the command's port, falling back to the other connected
   interrupt when that port is polled. Take IntLock directly with no IRQs. */
static BOOLEAN SyncController(BOOLEAN Aux, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context)
{
    PKINTERRUPT intr = Aux ? Ps.AuxInt : Ps.KbdInt;
    KIRQL irql;
    BOOLEAN result;

    if (intr == NULL) intr = Aux ? Ps.KbdInt : Ps.AuxInt;
    if (intr != NULL) return KeSynchronizeExecution(intr, Routine, Context);
    KeAcquireSpinLock(&Ps.IntLock, &irql);
    result = Routine(Context);
    KeReleaseSpinLock(&Ps.IntLock, irql);
    return result;
}

/* Serialize ownership transitions with the DPC's mouse decoder and hold
   queue. The ISR holds IntLock and only queues bytes and the DPC. It never
   acquires DpcLock. */
static BOOLEAN SyncAuxState(PKSYNCHRONIZE_ROUTINE Routine, PVOID Context)
{
    KIRQL irql;
    BOOLEAN result;

    KeAcquireSpinLock(&Ps.DpcLock, &irql);
    result = SyncController(TRUE, Routine, Context);
    KeReleaseSpinLock(&Ps.DpcLock, irql);
    return result;
}

static BOOLEAN NTAPI PollBytes(PVOID Context)
{
    ULONG i;
    (void)Context;
    for (i = 0; i < 16; i++) {
        UCHAR st = READ_PORT_UCHAR((PUCHAR)P_STATUS), b;
        if (!(st & ST_OBF)) break;
        b = READ_PORT_UCHAR((PUCHAR)P_DATA);
        QueueByte((BOOLEAN)((st & ST_AUX) != 0), b);
    }
    return TRUE;
}

/* timer fallback (DISPATCH_LEVEL) when the interrupts could not be connected */
void NtPs2Poll(void)
{
    if (Ps.Present && !Ps.Rearming && !Ps.AuxSmbus && Ps.Native && Ps2PadBusy(&Ps.Pad)) {
        KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);              /* tap click to end */
    }
    if (!Ps.Present || !Ps.Polling) return;
    SyncController(FALSE, PollBytes, NULL);
    if (Ps.Tail != Ps.Head) KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);
}

static BOOLEAN ConnectIrq(ULONG irq, PKINTERRUPT *out, KIRQL syncIrql)
{
    KIRQL irql;
    KAFFINITY aff;
    ULONG vec = HalGetInterruptVector(Isa, 0, irq, irq, &irql, &aff);
    NTSTATUS st;
    if (!vec) return FALSE;
    st = IoConnectInterrupt(out, Ps2Isr, NULL, &Ps.IntLock, vec, irql, syncIrql, Latched, FALSE, aff, FALSE);
    if (!NT_SUCCESS(st)) {
        UsbLog(LOG_ERR, "ps2: IRQ %u not available (%x)\n", irq, st);
        *out = NULL;
        return FALSE;
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* LEDs / typematic from the keyboard port IOCTLs                      */
/* ------------------------------------------------------------------ */
typedef struct _SYNC_CMD { UCHAR B[2]; } SYNC_CMD;

static BOOLEAN NTAPI SyncSend(PVOID Ctx)
{
    SYNC_CMD *c = (SYNC_CMD *)Ctx;
    if (Send(FALSE, c->B[0])) Send(FALSE, c->B[1]);
    return TRUE;
}

static void KbdCommand(UCHAR a, UCHAR b)
{
    SYNC_CMD c;
    if (!Ps.Present || !Ps.Kbd || Ps.KbdSilent) return;
    c.B[0] = a; c.B[1] = b;
    SyncController(FALSE, SyncSend, &c);
    if (Ps.Tail != Ps.Head) KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);
}

void NtPs2SetLeds(ULONG NtIndicators)
{
    /* NT KEYBOARD_*_LOCK_ON bits are the PS/2 LED bits: scroll 1, num 2, caps 4 */
    Ps.Leds = (UCHAR)(NtIndicators & 7);
    KbdCommand(0xED, Ps.Leds);
}

static UCHAR TypematicByte(ULONG DelayMs, ULONG RateCps)
{
    /* PS/2 rate table: 30.0 .. 2.0 chars/s for codes 0 .. 31 */
    static const USHORT rate10[32] = { 300, 267, 240, 218, 200, 185, 171, 160, 150, 133, 120, 109, 100, 92, 86,
                                       80, 75, 67, 60, 55, 50, 46, 43, 40, 37, 33, 30, 27, 25, 23, 21, 20 };
    UCHAR d = (UCHAR)(DelayMs <= 250 ? 0 : DelayMs <= 500 ? 1 : DelayMs <= 750 ? 2 : 3), r = 0;
    ULONG best = 0xFFFF, i;
    for (i = 0; i < 32; i++) {
        ULONG diff = rate10[i] > RateCps * 10 ? rate10[i] - RateCps * 10 : RateCps * 10 - rate10[i];
        if (diff < best) { best = diff; r = (UCHAR)i; }
    }
    return (UCHAR)((d << 5) | r);
}

void NtPs2SetTypematic(ULONG DelayMs, ULONG RateCps)
{
    Ps.Typematic = TypematicByte(DelayMs, RateCps);
    KbdCommand(0xF3, Ps.Typematic);
}

BOOLEAN NtPs2MouseWheel(void) { return Ps.Present && Ps.Aux && (Ps.Mouse.id >= 3 || Ps.Native); }
ULONG NtPs2MouseButtons(void) { return (Ps.Present && Ps.Aux) ? (Ps.Mouse.id == 4 ? 5 : 3) : 0; }
BOOLEAN NtPs2Keyboard(void) { return Ps.Present && Ps.Kbd; }
BOOLEAN NtPs2KeyboardAnswered(void) { return NtPs2Keyboard() && !Ps.KbdSilent; }
BOOLEAN NtPs2Mouse(void) { return Ps.Present && Ps.Aux; }

/* A pad that came back from SMBus has not been set up again yet. */
BOOLEAN NtPs2PadPending(void) { return RestorePending; }

/* Synaptics InterTouch, or an Elan pad with a companion address. */
BOOLEAN NtPs2PadSmbus(void)
{
    return Ps.Present && Ps.Native &&
           ((Ps.Pad.Proto == PS2PAD_SYNAPTICS && (Ps.Pad.Ext0C & 0x4000UL)) ||
            (Ps.Pad.Proto == PS2PAD_ELANTECH && Ps.Pad.CompanionAddress));
}

/* ------------------------------------------------------------------ */
/* start-up                                                            */
/* ------------------------------------------------------------------ */
/* whether this driver runs the keyboard controller (registry Ps2: 0 never).  An
   enabled i8042prt keeps it for any other value: in the starts where both services are
   enabled, during Setup's switch and an interrupted one, two owners would lose both devices */
BOOLEAN NtPs2Wanted(void)
{
    return (BOOLEAN)(OsGetConfig("Ps2", 2) != 0 && !NtI8042prtActive());
}

void NtPs2Init(void)
{
    int ccb;
    KIRQL sync;

    RtlZeroMemory(&Ps, sizeof(Ps));
    Ps.Pad.OutAbs = PadAbs;
    Ps2NtClockInit();
    if (!NtPs2Wanted()) {
        UsbLog(LOG_INFO, "ps2: left to i8042prt\n");
        return;
    }
    if (READ_PORT_UCHAR((PUCHAR)P_STATUS) == 0xFF) {
        UsbLog(LOG_INFO, "ps2: no keyboard controller\n");
        return;
    }
    KeInitializeSpinLock(&Ps.IntLock);
    KeInitializeSpinLock(&Ps.DpcLock);
    KeInitializeDpc(&Ps.Dpc, Ps2Dpc, NULL);
    Ps.Typematic = TypematicByte(500, 30);
    /* quiet the controller, take its configuration */
    Cmd(0xAD);
    Cmd(0xA7);
    Flush();
    ccb = CmdRead(0x20);
    if (ccb < 0) {
        UsbLog(LOG_ERR, "ps2: controller does not answer\n");
        return;
    }
    Ps.Present = TRUE;
    Ps.Ccb = (UCHAR)((ccb & ~(CCB_KBD_INT | CCB_AUX_INT)) | CCB_XLATE);
    Cmd(0x60); Data(Ps.Ccb);
    /* keyboard */
    Cmd(0xAE);
    /* No other driver serves this keyboard any more, so one that misses the
       start (behind a KVM, or slow) keeps its port and its interrupt. */
    Ps.KbdSilent = (BOOLEAN)(!KbdInit() && !KbdInit());
    Ps.Kbd = TRUE;
    /* The mouse decides: the controller port test can read a scan byte. */
    VmwHostStart();                     /* VMware Tools' mouse driver keeps the backdoor */
    Cmd(0xA8);
    Ps.Aux = MouseInit();
    if (!Ps.Aux && !Ps.AuxSmbus) Cmd(0xA7);
    UsbLog(LOG_INFO, "ps2: controller keyboard %s, mouse %s (id %u%s%s)\n",
           Ps.KbdSilent ? "no" : "yes", Ps.Aux ? "yes" : "no", Ps.Mouse.id, Ps.Native ? ", touch pad " : "",
           Ps.Native ? Ps.Pad.Name : "");
    Flush();
    Ps.Head = Ps.Tail = 0;
    Ps.DropsSeen = Ps.Drops = 0;
    /* interrupts on */
    sync = 0;
    {
        KIRQL i1, i12;
        KAFFINITY a;
        HalGetInterruptVector(Isa, 0, 1, 1, &i1, &a);
        HalGetInterruptVector(Isa, 0, 12, 12, &i12, &a);
        sync = i1 > i12 ? i1 : i12;
    }
    if (Ps.Kbd) ConnectIrq(1, &Ps.KbdInt, sync);
    if (Ps.Aux) ConnectIrq(12, &Ps.AuxInt, sync);
    Ps.Polling = (Ps.Kbd && Ps.KbdInt == NULL) || (Ps.Aux && Ps.AuxInt == NULL);
    Ps.Ccb = (UCHAR)(Ps.Ccb & ~(CCB_KBD_OFF | CCB_AUX_OFF));
    if (!Ps.Aux && !Ps.AuxSmbus) Ps.Ccb |= CCB_AUX_OFF;
    if (Ps.Kbd && Ps.KbdInt) Ps.Ccb |= CCB_KBD_INT;
    if (Ps.Aux && Ps.AuxInt) Ps.Ccb |= CCB_AUX_INT;
    Cmd(0x60); Data(Ps.Ccb);
    if (Ps.Polling) UsbLog(LOG_INFO, "ps2: polled mode\n");
}

/* Bound the port-ready waits while issuing a single AUX command. */
static BOOLEAN ReadyWrite(ULONG Port, UCHAR Byte)
{
    if (!WaitIn(1000)) return FALSE;
    WRITE_PORT_UCHAR((PUCHAR)Port, Byte);
    return TRUE;
}

static BOOLEAN NTAPI SyncRearmWrite(PVOID Context)
{
    return (BOOLEAN)(ReadyWrite(P_CMD, 0xD4) && ReadyWrite(P_DATA, *(UCHAR *)Context));
}

static BOOLEAN WriteRearmByte(UCHAR Byte)
{
    return SyncController(TRUE, SyncRearmWrite, &Byte);
}

static BOOLEAN NTAPI SyncRearmRead(PVOID Context)
{
    int *reply = (int *)Context;

    PollBytes(NULL);
    if (Ps.ReplyTail != Ps.ReplyHead) {
        *reply = Ps.AuxReplies[Ps.ReplyTail];
        Ps.ReplyTail = (UCHAR)((Ps.ReplyTail + 1) % sizeof(Ps.AuxReplies));
    }
    return TRUE;
}

static int ReadRearmReply(ULONG Ms)
{
    ULONG start = OsTimeMs();
    for (;;) {
        int reply = -1;
        SyncController(TRUE, SyncRearmRead, &reply);
        if (Ps.Tail != Ps.Head) KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);
        if (reply >= 0) return reply;
        if (OsTimeMs() - start >= Ms) return -1;
        OsSleepMs(1);
    }
}

static BOOLEAN NTAPI SyncRearmState(PVOID Context)
{
    if (Context == NULL) {
        while (Ps.ReplyTail != Ps.ReplyHead) {
            RingPutAt((USHORT)(0x100 | Ps.AuxReplies[Ps.ReplyTail]),
                      Ps.AuxReplyMs[Ps.ReplyTail]);
            Ps.ReplyTail = (UCHAR)((Ps.ReplyTail + 1) % sizeof(Ps.AuxReplies));
        }
    } else {
        Ps.ReplyHead = Ps.ReplyTail = 0;
    }
    Ps.Rearming = (BOOLEAN)(Context != NULL);
    return TRUE;
}

/* A mouse that announced itself is in default mode with reporting off.
   Restore its protocol and reporting. Reset only when native setup fails. */
/* PASSIVE_LEVEL worker, with re-arm state set and no locks held on entry.
   Takes IntLock in controller callbacks, at synchronization IRQL when
   connected, and releases it before waiting for replies. */
static BOOLEAN MouseRearm(void)
{
    Ps.Mouse.id = 0;
    /* A failed rearm must not leave the old route's stick row. */
    Ps.StickAlone = FALSE;
    if (AuxGate() != PS2_GATE_OPEN) {
        if (Ps.Native) PadOut(NULL, 0, 0, 0, 0, 0);
        if (Ps.Buttons) RelativeOut(NULL, 0, 0, 0, 0, 0);
        return MouseSetup();
    }
    if (Ps.Native) {
        /* A reset leaves the pad in its relative protocol. */
        if (Ps2PadDetect(&Ps.Pad, &PadIo, PadOut, NULL) != PS2PAD_NONE && PadStart()) {
#ifdef RDC_NT_STATUS
            PadDetected();
#endif
            Ps.PadPrev = 0;
            return TRUE;
        }
        Ps.Native = 0;
        Ps2PadStop(&Ps.Pad);
        if (Ps.Pad.Probe.reset_failed) return FALSE;
        wh_ps2_settle_status(&PadIo, &Ps.Pad.Probe.reply_missing);
        if (!MouseReset()) return FALSE;
    }
    if (Ps.Buttons) RelativeOut(NULL, 0, 0, 0, 0, 0);
    Ps.Mouse.buttons = 0;
    return SetupRelative();
}

static BOOLEAN RestoreLivePad(void);

/* service from the worker (PASSIVE_LEVEL): mouse re-plug */
void NtPs2Service(void)
{
    if (RestorePending) {
        if (RestoreLivePad()) RestorePending = FALSE;
        return;
    }
    if (LiveHandOff) return;
    if (!Ps.Present) return;
    {
        KIRQL irql;
        ULONG now;

        KeAcquireSpinLock(&Ps.DpcLock, &irql);
        now = Ps2NtWireMs();
        if (Ps.Native && Ps.AuxLast2 == 0xAA00 && now - Ps.AuxLastMs > 300) {
            Ps.AuxLast2 = 0;
            Ps.AuxReset = 1;
        } else if (!Ps.Native && wh_ps2_mouse_tick(&Ps.Mouse.rx, now) == WH_NOT_READY) {
            Ps.AuxReset = 1;
        }
        if (!Ps.AuxReset) {
            KeReleaseSpinLock(&Ps.DpcLock, irql);
            return;
        }
        Ps.AuxReset = 0;
        Ps.Aux = TRUE;
        SyncController(TRUE, SyncRearmState, &Ps);
        KeReleaseSpinLock(&Ps.DpcLock, irql);
    }
    Ps.Aux = MouseRearm();
    SyncAuxState(SyncRearmState, NULL);
    KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);
    if (Ps.Aux) UsbLog(LOG_INFO, "ps2: mouse re-armed (id %u)\n", Ps.Mouse.id);
}

static BOOLEAN NTAPI SyncGiveBackStart(PVOID Context)
{
    if (Ps.Rearming || !ReadyWrite(P_CMD, 0xA8)) return FALSE;
    /* Before a live F5, bytes already waiting belong to the input stream,
       including data bytes with the same values as an ACK or RESEND. */
    if (!Ps.AuxSmbus) PollBytes(NULL);
    return SyncRearmState(Context);
}

static BOOLEAN NTAPI SyncGiveBackDrain(PVOID Context)
{
    PollBytes(Context);
    ExpireAuxReplies();
    return Ps.DropAuxAck == 0;
}

typedef struct _SMBUS_AUX_RESULT {
    UCHAR Command;
    int Reply;
} SMBUS_AUX_RESULT;

static BOOLEAN ReadGiveBackQueue(SMBUS_AUX_RESULT *result)
{
    while (Ps.ReplyTail != Ps.ReplyHead) {
        UCHAR byte = Ps.AuxReplies[Ps.ReplyTail];
        Ps.ReplyTail = (UCHAR)((Ps.ReplyTail + 1) % sizeof(Ps.AuxReplies));
        if (byte == 0xFA || byte == 0xFE || byte == 0xFC) {
            result->Reply = byte;
            return TRUE;
        }
        RingPut((USHORT)(0x100 | byte));
    }
    return FALSE;
}

static BOOLEAN NTAPI SyncGiveBackRead(PVOID Context)
{
    PollBytes(NULL);
    return ReadGiveBackQueue((SMBUS_AUX_RESULT *)Context);
}

static BOOLEAN NTAPI SyncGiveBackWrite(PVOID Context)
{
    SMBUS_AUX_RESULT *result = (SMBUS_AUX_RESULT *)Context;
    SMBUS_AUX_RESULT pending;
    PollBytes(NULL);
    while (ReadGiveBackQueue(&pending)) { }     /* retire old replies, keep data */
    ExpireAuxReplies();
    if (Ps.DropAuxAck == AUX_REPLY_DEBT_MAX || !SyncRearmWrite(&result->Command)) return FALSE;
    result->Reply = -1;
    return TRUE;
}

/* Only the status/data poll is synchronized. The waiting worker owns
   AUX replies until finish, through the same queue as mouse re-arm. */
static BOOLEAN WaitGiveBackReply(ULONG *Tries, SMBUS_AUX_RESULT *Result)
{
    while (*Tries != 0) {
        (*Tries)--;
        if (SyncController(TRUE, SyncGiveBackRead, Result)) return TRUE;
        KeStallExecutionProcessor(10);
    }
    return FALSE;
}

static BOOLEAN NTAPI SyncGiveBackFinish(PVOID Context)
{
    const SMBUS_AUX_RESULT *result = (const SMBUS_AUX_RESULT *)Context;
    int reply = result->Reply;

    SMBUS_AUX_RESULT pending;
    BOOLEAN sawReply;

    PollBytes(NULL);
    sawReply = ReadGiveBackQueue(&pending);
    while (ReadGiveBackQueue(&pending)) { }     /* retire extra replies, keep data */
    if (reply != 0xFA || result->Command != 0xF4) {
        if (reply < 0 && !sawReply) {
            UCHAR tail = (UCHAR)((Ps.AuxDebtHead + Ps.DropAuxAck) % AUX_REPLY_DEBT_MAX);

            Ps.AuxReplyUntil[tail] = AuxReplyClock() + AUX_REPLY_TICKS;
            Ps.DropAuxAck++;
        }
        if (Ps.Ccb & CCB_AUX_OFF) ReadyWrite(P_CMD, 0xA7);
        SyncRearmState(NULL);
        return reply == 0xFA;
    }
    Ps.Ccb &= (UCHAR)~CCB_AUX_OFF;
    Ps.AuxSmbus = FALSE;
    Ps.Pad.Out = RelativeOut;
    Ps.Pad.OutCtx = NULL;
    Ps.Aux = TRUE;
    /* A pad returned on a machine without a PS/2 keyboard revives polling. */
    Ps.Present = TRUE;
    Ps.Polling = (Ps.Kbd && Ps.KbdInt == NULL) || (Ps.Aux && Ps.AuxInt == NULL);
    SyncRearmState(NULL);
    return TRUE;
}

static BOOLEAN SmbusAuxCommand(UCHAR Command)
{
    BOOLEAN result = FALSE;
    SMBUS_AUX_RESULT completion;
    ULONG tries = 800, drain;
    int attempt;

    completion.Command = Command;
    completion.Reply = 0xFC;

    if (!SyncAuxState(SyncGiveBackStart, &Ps)) goto queue;
    for (drain = 0; drain < 200; drain++) {
        if (SyncController(TRUE, SyncGiveBackDrain, NULL)) break;
        KeStallExecutionProcessor(10);
    }
    for (attempt = 0; attempt < 2 && tries != 0; attempt++) {
        if (!SyncController(TRUE, SyncGiveBackWrite, &completion)) break;
        WaitGiveBackReply(&tries, &completion);
        if (completion.Reply != 0xFE) break;
    }
    if (completion.Reply < 0) {
        ULONG late = 200;
        if (WaitGiveBackReply(&late, &completion)) completion.Reply = 0xFC;
    }
    result = SyncAuxState(SyncGiveBackFinish, &completion);
queue:
    KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);
    return result;
}

/* Stop reporting, retire the queued PS/2 reports, then route AUX bytes
   to the command queue. Keyboard data keeps using the ordinary ring. */
static void HoldLiveAux(void)
{
    KIRQL irql;

    KeAcquireSpinLock(&Ps.DpcLock, &irql);
    SyncController(TRUE, PollBytes, NULL);
    DecodeQueued();
    SyncController(TRUE, SyncRearmState, &Ps);
    KeReleaseSpinLock(&Ps.DpcLock, irql);
}

static void ReleaseLiveButtons(void)
{
    USB_MOUSE_EVENT e;
    UCHAR buttons = Ps.Buttons;

    if (Ps.Native) {
        PadOut(NULL, 0, 0, 0, 0, 0);
    } else if (buttons != 0) {
        RtlZeroMemory(&e, sizeof(e));
        if (buttons & 1) e.ButtonFlags |= UMOU_LEFT_UP;
        if (buttons & 2) e.ButtonFlags |= UMOU_RIGHT_UP;
        if (buttons & 4) e.ButtonFlags |= UMOU_MIDDLE_UP;
        if (buttons & 8) e.ButtonFlags |= UMOU_B4_UP;
        if (buttons & 16) e.ButtonFlags |= UMOU_B5_UP;
        OsMouseInput(&e);
    }
    Ps.Buttons = Ps.PadPrev = Ps.AuxReset = Ps.Mouse.buttons = 0;
    wh_ps2_reset_notice(&Ps.Mouse.rx, Ps2NtWireMs(), 0);
    Ps.AuxLast2 = 0;
}

/* Finish at controller IRQL. Keep queued data if PS/2 reporting is live. */
static BOOLEAN NTAPI FinishLiveAux(PVOID Context)
{
    Ps.AuxSmbus = (BOOLEAN)(Context != NULL);
    Ps.Aux = (BOOLEAN)!Ps.AuxSmbus;
    if (Ps.AuxSmbus) Ps.ReplyTail = Ps.ReplyHead;
    return SyncRearmState(NULL);
}

static BOOLEAN RestoreLivePad(void)
{
    BOOLEAN restored;

    HoldLiveAux();
    ReleaseLiveButtons();
    restored = MouseReset() && MouseSetup();
    /* Keep decoding paused on failure, until a worker retry succeeds. */
    SyncAuxState(FinishLiveAux, restored ? NULL : &Ps);
    KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);
    return restored;
}

wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address,
                               wh_u32 caps, wh_u8 *route)
{
    (void)caps;
    if (port != PS2PAD_AUX_PORT) return WH_DENIED;
    if (!Ps.Present || !Ps.Aux || Ps.AuxSmbus) return WH_NOT_READY;
    if ((family != PS2PAD_SYNAPTICS || address != 0x2C) &&
        (family != PS2PAD_ELANTECH || address != 0x15)) return WH_UNSUPPORTED;
    *route = WH_PS2_ROUTE_SMBUS;
    return WH_OK;
}

/* Called at PASSIVE_LEVEL, serialized with re-arm and give-back by the
   image. No spin lock is held across the SMBus transaction or a reply wait. */
BOOLEAN NtPs2HandOver(SMB_PS2_TAKE_OVER TakeOver)
{
    BOOLEAN taken;
    UCHAR route;

    if (!Ps.Present || !Ps.Aux || Ps.AuxSmbus) return FALSE;
    if (AuxGate() != PS2_GATE_OPEN) return FALSE;
    if (Ps.Native && Ps.Pad.Proto == PS2PAD_VMMOUSE) return FALSE;     /* no pad to hand over */
    if (Ps.Native && Ps.Pad.CompanionAddress &&
        (Ps2PadChooseCompanion(&Ps.Pad, PS2PAD_AUX_PORT, &route) != WH_OK ||
         route != WH_PS2_ROUTE_SMBUS)) return FALSE;

    /* F5 uses the live command path, which preserves queued input. If its
       ACK was lost, reset and restore instead of leaving reporting disabled. */
    if (!SmbusAuxCommand(0xF5)) {
        RestorePending = (BOOLEAN)!RestoreLivePad();
        return FALSE;
    }
    HoldLiveAux();
    ReleaseLiveButtons();
    taken = MouseReset() && TakeOver(&Ps2Io);
    if (taken) {
        LiveHandOff = TRUE;
#ifdef RDC_NT_STATUS
        PadDetected();
#endif
        SyncAuxState(FinishLiveAux, &Ps);
    } else {
        BOOLEAN restored = MouseReset() && MouseSetup();
        RestorePending = (BOOLEAN)!restored;
        SyncAuxState(FinishLiveAux, restored ? NULL : &Ps);
    }
    KeInsertQueueDpc(&Ps.Dpc, NULL, NULL);
    return taken;
}

/* the system goes down: nothing outside the PS/2 port stays switched on */
void NtPs2Shutdown(void)
{
    if (Ps.Present && Ps.Native) Ps2PadStop(&Ps.Pad);
}

BOOLEAN NtPs2SmbusGiveBack(void)
{
    if (!LiveHandOff) return !Ps.AuxSmbus || SmbusAuxCommand(0xF4);
    if (!RestoreLivePad()) return FALSE;
    LiveHandOff = FALSE;
    return TRUE;
}
