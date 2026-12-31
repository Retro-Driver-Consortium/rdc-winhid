/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * alps.c - native protocols of PS/2 touch pads, after Linux
 * (drivers/input/mouse/synaptics.c, elantech.c, alps.c, psmouse-base.c):
 *
 *   Synaptics  identify / model / capabilities / extended capability
 *              queries, absolute mode with W mode (finger count, palm width),
 *              advanced gesture mode (a second contact: semi-mt, or the real
 *              position on image sensors), ClickPads, the pass-through port
 *              (trackpoint), stick buttons wired to the pad
 *   Elantech   hardware versions 2 (semi-mt), 3 (two contacts, head / tail
 *              packets) and 4 (five contacts, status / head / motion
 *              packets), ClickPads ("buttonpads"), trackpoint packets
 *   ALPS       v1, v2 and v6 (one contact), v3 (Pinnacle, Rushmore), v4 and
 *              v5 (Dolphin) with two-finger bitmap packets (semi-mt), v7 (two
 *              contacts, button pads), v8 (SS4, SS5: four contacts, button
 *              pads), trackstick packets, bare PS/2 packets of a v2 DualPoint
 *              stick or an external mouse
 *
 * Detection order as in psmouse-base.c: Synaptics, ALPS, Elantech.  Other
 * pads (ALPS v9, Elantech v1, Synaptics with the old
 * absolute format, Focaltech, Cypress, Sentelic, Lifebook) are not switched:
 * they stay plain (IntelliMouse) mice.
 *
 * Contacts go to the touch pad engine (ptp.c: pointer, taps, two finger and
 * edge scrolling, ClickPad buttons); trackpoint motion is relative, the
 * middle button with motion scrolls, a middle press without motion clicks.
 *
 * Detection may run at the interrupt level of the controller (the Windows
 * 2000 / XP filter): nothing here logs or allocates; what was found is in
 * P->Info for the caller's log.
 */
#include "ps2priv.h"

/* ------------------------------------------------------------------ */
/* ALPS                                                               */
/* ------------------------------------------------------------------ */
#define ALPS_PASS       0x04
#define ALPS_WHEEL      0x08
#define ALPS_FW_BK_1    0x10
#define ALPS_FW_BK_2    0x20
#define ALPS_FOUR_BUTTONS 0x40

typedef struct _ALPS_MODEL {
    ULONG E7;
    UCHAR Ver, Byte0, Mask0;
    wh_u16 Flags;
} ALPS_MODEL;

/* E7 signatures and framing data after Linux alps.c (GPL-2.0-only).
   The table goes before the EC heuristics, so a v1 or v6 pad never takes
   another generation from its EC report. */
static const ALPS_MODEL AlpsModels[] = {
    { 0x20020E, 2, 0xF8, 0xF8, ALPS_PASS | ALPS_DUALPOINT },
    { 0x22020A, 2, 0xF8, 0xF8, ALPS_PASS | ALPS_DUALPOINT },
    { 0x220214, 2, 0xFF, 0xFF, ALPS_PASS | ALPS_DUALPOINT },     /* Latitude D600 */
    { 0x320214, 2, 0xF8, 0xF8, ALPS_PASS | ALPS_DUALPOINT },
    { 0x33020A, 1, 0x88, 0xF8, 0 },                            /* UMAX-530T */
    { 0x520114, 2, 0xFF, 0xFF, ALPS_PASS | ALPS_DUALPOINT | ALPS_PS2_INTERLEAVED },
    { 0x53020A, 2, 0xF8, 0xF8, 0 },
    { 0x530214, 2, 0xF8, 0xF8, 0 },
    { 0x6003C8, 2, 0xF8, 0xF8, 0 },
    { 0x620214, 2, 0xCF, 0xCF, ALPS_PASS | ALPS_DUALPOINT | ALPS_PS2_INTERLEAVED },
    { 0x63020A, 2, 0xF8, 0xF8, 0 },
    { 0x630214, 2, 0xF8, 0xF8, 0 },
    { 0x630228, 2, 0xF8, 0xF8, ALPS_FW_BK_2 },
    { 0x63023C, 2, 0x8F, 0x8F, ALPS_WHEEL },
    { 0x630250, 2, 0xEF, 0xEF, ALPS_FW_BK_1 },
    { 0x630264, 2, 0xF8, 0xF8, 0 },
    { 0x6303C8, 2, 0xF8, 0xF8, ALPS_PASS | ALPS_DUALPOINT },     /* Latitude D800 */
    { 0x73000A, 2, 0xF8, 0xF8, ALPS_DUALPOINT },
    { 0x730014, 6, 0xFF, 0xFF, ALPS_DUALPOINT },                 /* Latitude XT2 */
    { 0x73020A, 2, 0xF8, 0xF8, 0 },
    { 0x730214, 2, 0xF8, 0xF8, ALPS_FW_BK_2 },
    { 0x730250, 2, 0xCF, 0xCF, ALPS_FOUR_BUTTONS }
};

static const ALPS_MODEL *AlpsModel(ULONG E7)
{
    unsigned int i;

    for (i = 0; i < sizeof(AlpsModels) / sizeof(AlpsModels[0]); i++) {
        if (AlpsModels[i].E7 == E7) return &AlpsModels[i];
    }
    return NULL;
}

/* report requests: Init (with argument 0), the repeated command three times, E9 */
BOOLEAN Ps2AlpsRpt(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Init, UCHAR Rep, UCHAR *R)
{
    if (P->Probe.reply_missing || (Init && !Ps2Arg(Io, Init, 0))) return FALSE;
    return (BOOLEAN)(Ps2Cmd(Io, Rep) && Ps2Cmd(Io, Rep) && Ps2Cmd(Io, Rep) && Ps2ReadStatus(P, Io, R));
}

/* Select the glidepad behind the stick, or return to the shared port. */
#ifdef PS2_DOS9X
BOOLEAN Ps2AlpsV2Guest(const PS2PAD *P)
{
    return (BOOLEAN)(P->Proto == PS2PAD_ALPS && P->Ver == 2 &&
                     (P->AFlags & (ALPS_PASS | ALPS_DUALPOINT)) == (ALPS_PASS | ALPS_DUALPOINT));
}
#endif

BOOLEAN Ps2AlpsV2Pass(const PS2PAD_IO *Io, UCHAR Scale)
{
    int i;
    ULONG start, elapsed;

    if (!Ps2Cmd(Io, Scale) || !Ps2Cmd(Io, Scale) || !Ps2Cmd(Io, Scale) || !Ps2Cmd(Io, 0xF5)) return FALSE;
    start = Ps2ProbeTimeMs();
    for (i = 0; i < 3; i++) {
        elapsed = Ps2ProbeTimeMs() - start;
        if (elapsed >= 100 || Io->Read(Io->Ctx, 100 - elapsed) < 0) break;
    }
    return TRUE;
}

/* V2 setup after Linux alps_hw_init_v1_v2 and alps_tap_mode. */
static BOOLEAN AlpsV2Init(PS2PAD *P, const PS2PAD_IO *Io, ULONG Flags)
{
    UCHAR status[3];
    int i;

    if ((Flags & ALPS_PASS) && !Ps2AlpsV2Pass(Io, 0xE7)) return FALSE;
    /* E8 00 turns hardware tapping off because ptp.c handles taps. */
    if (!Ps2ReadStatus(P, Io, status) || !Ps2Cmd(Io, 0xF5) || !Ps2Cmd(Io, 0xF5) || !Ps2Arg(Io, 0xE8, 0x00) ||
        !Ps2AlpsRpt(P, Io, 0, 0xF5, status)) return FALSE;
    /* Four disables and an enable select absolute mode. Poll mode then quiets motion. */
    for (i = 0; i < 4; i++) {
        if (!Ps2Cmd(Io, 0xF5)) return FALSE;
    }
    if (!Ps2Cmd(Io, 0xF4) || !Ps2Cmd(Io, 0xF0)) return FALSE;
    if ((Flags & ALPS_PASS) && !Ps2AlpsV2Pass(Io, 0xE6)) return FALSE;
    /* Return to stream mode with reporting off until the caller sends F4. */
    return (BOOLEAN)(Ps2Cmd(Io, 0xEA) && Ps2Cmd(Io, 0xF5));
}

#if PS2_FAM_ALPS_V3_V5 || PS2_FAM_ALPS_V4 || PS2_FAM_ALPS_V7 || PS2_FAM_ALPS_V8
BOOLEAN Ps2AlpsEnter(PS2PAD *P, const PS2PAD_IO *Io)
{
    UCHAR r[3];

    if (!Ps2AlpsRpt(P, Io, 0, 0xEC, r)) return FALSE;
    return (BOOLEAN)(r[0] == 0x73 || (r[0] == 0x88 && (r[1] == 0x07 || r[1] == 0x08 || (r[1] & 0xF0) == 0xB0 ||
                                                       (r[1] & 0xF0) == 0xC0)));
}

BOOLEAN Ps2AlpsExit(PS2PAD *P, const PS2PAD_IO *Io)
{
    return (BOOLEAN)(!P->Probe.reply_missing && Ps2Cmd(Io, 0xEA));
}

/* one nibble of a register address or value (the v3 encoding; v4 differs in 0 only) */
BOOLEAN Ps2AlpsNibble(PS2PAD *P, const PS2PAD_IO *Io, int N)
{
    static const UCHAR rate[7] = { 0x0A, 0x14, 0x28, 0x3C, 0x50, 0x64, 0xC8 };
    UCHAR r;

    switch (N) {
    case 0: return Ps2Cmd(Io, 0xF0);
    case 1: return Ps2Cmd(Io, 0xF6);
    case 2: return Ps2Cmd(Io, 0xE7);
    case 10: return Ps2ReadReply(P, Io, 0xF2, &r, 1);
    case 15: return Ps2Cmd(Io, 0xE6);
    default:
        if (N >= 3 && N <= 9) return Ps2Arg(Io, 0xF3, rate[N - 3]);
        return Ps2Arg(Io, 0xE8, (UCHAR)(N - 11));
    }
}

static BOOLEAN AlpsAddr(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Addr)
{
    int i;

    if (!Ps2Cmd(Io, 0xEC)) return FALSE;
    for (i = 12; i >= 0; i -= 4) {
        if (!Ps2AlpsNibble(P, Io, (Addr >> i) & 0x0F)) return FALSE;
    }
    return TRUE;
}

int Ps2AlpsReadReg(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Addr)
{
    UCHAR r[3];

    if (!AlpsAddr(P, Io, Addr) || !Ps2ReadStatus(P, Io, r) || (((wh_u16)r[0] << 8) | r[1]) != Addr) return -1;
    return r[2];
}

BOOLEAN Ps2AlpsWriteCur(PS2PAD *P, const PS2PAD_IO *Io, int Val)
{
    return (BOOLEAN)(Ps2AlpsNibble(P, Io, (Val >> 4) & 0x0F) && Ps2AlpsNibble(P, Io, Val & 0x0F));
}

BOOLEAN Ps2AlpsWriteReg(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Addr, int Val)
{
    return (BOOLEAN)(AlpsAddr(P, Io, Addr) && Ps2AlpsWriteCur(P, Io, Val));
}

/* read a register, write it back with bits set / cleared (in command mode) */
BOOLEAN Ps2AlpsModify(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Addr, int Set, int Clear)
{
    int v = Ps2AlpsReadReg(P, Io, Addr);
    return (BOOLEAN)(v >= 0 && Ps2AlpsWriteCur(P, Io, (v | Set) & ~Clear));
}

/* 1 or 0 from the stick register; ALPS_STICK_UNREAD when the read was
   refused or answered for another register but EA was acknowledged with no
   reply owed; -1 when the route is uncertain (reply debt or no EA ACK). */
int Ps2AlpsStickPresent(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Base)
{
    int v = -1;

    if (Ps2AlpsEnter(P, Io)) v = Ps2AlpsReadReg(P, Io, (wh_u16)(Base + 8));
    if (!Ps2AlpsExit(P, Io)) return -1;
    if (v < 0) return ALPS_STICK_UNREAD;
    return (v & 0x80) != 0;
}

#endif

static BOOLEAN AlpsIdentify(PS2PAD *P, const PS2PAD_IO *Io, UCHAR *e6, UCHAR *e7, UCHAR *ec, BOOLEAN first, BOOLEAN *Exited)
{
    const ALPS_MODEL *model;
    BOOLEAN have_ec;

    if (!Ps2AlpsRpt(P, Io, 0xE8, 0xE6, e6)) return FALSE;
    if ((e6[0] & 0xF8) != 0 || e6[1] != 0 || (e6[2] != 10 && e6[2] != 100)) return FALSE;
    if (!Ps2AlpsRpt(P, Io, 0xE8, 0xE7, e7)) return FALSE;
    if (first) {
        P->Probe.family = PS2PAD_ALPS;
        P->Probe.identity = Ps2Be3(e7);
        model = AlpsModel(P->Probe.identity);
        if (model) {
            P->Probe.status = WH_IO;
            P->Probe.version = model->Ver;
        }
    }

    /* The EC knock can have entered command mode before E9 times out. */
    if (!Ps2Arg(Io, 0xE8, 0)) return FALSE;
    have_ec = (BOOLEAN)(Ps2Cmd(Io, 0xEC) && Ps2Cmd(Io, 0xEC) &&
                        Ps2Cmd(Io, 0xEC) && Ps2ReadStatus(P, Io, ec));
    if (P->Probe.reply_missing) return FALSE;
    if (!Ps2Cmd(Io, 0xEA)) {
        *Exited = FALSE;
        P->Probe.route_uncertain = 1;
    }
    return have_ec;
}

/* The generation, in the order of Linux alps_identify; 0 is not an ALPS pad. */
static UCHAR AlpsVersion(const ALPS_MODEL *Model, const UCHAR *e7, const UCHAR *ec)
{
    if (Model) {
        return Model->Ver;
    } else if (e7[0] == 0x73 && e7[1] == 0x02 && e7[2] == 0x64 && ec[2] == 0x8A) {
        return 4;
    } else if (e7[0] == 0x73 && e7[1] == 0x03 && e7[2] == 0x50 && ec[0] == 0x73 && (ec[1] == 0x01 || ec[1] == 0x02)) {
        return 5;
    } else if (ec[0] == 0x88 && ((ec[1] & 0xF0) == 0xB0 || (ec[1] & 0xF0) == 0xC0)) {
        return 7;
    } else if (ec[0] == 0x88 && ec[1] == 0x08) {
        return 0x31;
    } else if (ec[0] == 0x88 && ec[1] == 0x07 && ec[2] >= 0x90 && ec[2] <= 0x9D) {
        return 3;
    } else if (e7[0] == 0x73 && e7[1] == 0x03 && (e7[2] == 0x14 || e7[2] == 0x28)) {
        return 8;
    } else if (e7[0] == 0x73 && e7[1] == 0x03 && e7[2] == 0xC8) {
        return 9;
    }
    return 0;
}

/* Whether this build decodes the generation (record 0027 section 3.2). A
   family whose mask is off, and v9, which Linux refuses too, stay plain mice. */
static BOOLEAN AlpsNative(UCHAR Ver)
{
    switch (Ver) {
#if PS2_FAM_ALPS_V1
    case 1:
#endif
    case 2:
#if PS2_FAM_ALPS_V3_V5
    case 3: case 0x31: case 5:
#endif
#if PS2_FAM_ALPS_V4
    case 4:
#endif
#if PS2_FAM_ALPS_V6
    case 6:
#endif
#if PS2_FAM_ALPS_V8
    case 8:
#endif
#if PS2_FAM_ALPS_V7
    case 7:
#endif
        break;
    default:
        return FALSE;
    }
    return TRUE;
}

static const char *AlpsName(const PS2PAD *P)
{
    switch (P->Ver) {
    case 1: return "ALPS v1";
    case 2: return "ALPS v2";
    case 3: return "ALPS v3 (Pinnacle)";
    case 0x31: return "ALPS v3 (Rushmore)";
    case 4: return "ALPS v4";
    case 5: return "ALPS v5 (Dolphin)";
    case 6: return "ALPS v6";
    case 7: return "ALPS v7";
    case 8: return P->Probe.identity == ALPS_E7_SS5 ? "ALPS v8 (SS5)" : "ALPS v8 (SS4)";
    case 9: return "ALPS v9";
    default: return "ALPS";
    }
}

#if PS2_FAM_ALPS_V1 || PS2_FAM_ALPS_V4 || PS2_FAM_ALPS_V6 || PS2_FAM_ALPS_V8
/* The ALPS CS19 TrackPoint answers the reports of a v8 pad
   (alps_is_cs19_trackpoint): variant 02 with firmware 20 to 2F. Asked of the
   generations of record 0027 only; the older ones keep their recorded probe.
   A reply that stops short is asked for once more after its tail has been
   read and dropped, and then stands for "not a CS19", as Linux takes it. The
   synchronized i8042prt probe cannot wait for the tail: reply_missing stays
   set and the caller must send nothing more. */
static BOOLEAN AlpsCs19(PS2PAD *P, const PS2PAD_IO *Io)
{
    wh_s32 status = P->Probe.status;
    wh_u8 uncertain = P->Probe.route_uncertain;
    UCHAR id[2];
    int tries;

    if (P->Ver != 1 && P->Ver != 4 && P->Ver != 6 && P->Ver != 8) return FALSE;
    for (tries = 0; tries < 2; tries++) {
        if (Ps2ReadReply(P, Io, 0xE1, id, 2)) return (BOOLEAN)(id[0] == 0x02 && (id[1] & 0xF0) == 0x20);
        if (!P->Probe.reply_missing || P->Probe.synchronized) break;
        wh_ps2_settle_status(Io, &P->Probe.reply_missing);
        P->Probe.route_uncertain = uncertain;
        P->Probe.status = status;
    }
    return FALSE;
}
#endif

/* v1 (alps_hw_init_v1_v2 serves both; its table entry has no pass-through) and v2 */
static BOOLEAN AlpsV2Mode(PS2PAD *P, const PS2PAD_IO *Io, const ALPS_MODEL *Model)
{
    P->Byte0 = Model->Byte0; P->Mask0 = Model->Mask0;
    P->AFlags = Model->Flags;
    P->MaxX = 1023; P->MaxY = 767;
    P->AlpsSync = TRUE;
    return AlpsV2Init(P, Io, P->AFlags);
}

/* Dolphin and v7 setup from record 0012a, D-PS-33. */
#if PS2_FAM_ALPS_V3_V5
static BOOLEAN AlpsDolphinMode(PS2PAD *P, const PS2PAD_IO *Io)
{
    UCHAR r[3];
    BOOLEAN ok;

    P->Byte0 = 0xC8; P->Mask0 = 0xD8;
    ok = (BOOLEAN)(Ps2AlpsEnter(P, Io) && Ps2Cmd(Io, 0xEC) && Ps2Cmd(Io, 0xF0) && Ps2Cmd(Io, 0xF0) &&
                   Ps2Arg(Io, 0xF3, 0x0A) && Ps2Arg(Io, 0xF3, 0x0A) && Ps2ReadStatus(P, Io, r));
    if (!Ps2AlpsExit(P, Io) || !ok) return FALSE;
    P->XBits = (UCHAR)(8 + (r[2] & 0x0F));
    P->YBits = (UCHAR)(1 + (r[2] >> 4));
    P->MaxX = (P->XBits - 1) * 64;
    P->MaxY = (P->YBits - 1) * 64;
    if (!P->MaxX || !P->MaxY) return FALSE;
    return (BOOLEAN)(Ps2Arg(Io, 0xF3, 0x64) && Ps2Arg(Io, 0xF3, 0x28));
}

#endif

#if PS2_FAM_ALPS_V7
static BOOLEAN AlpsV7Mode(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Ec1)
{
    int stick;
    BOOLEAN ok;

    P->Byte0 = P->Mask0 = 0x48;
    P->MaxX = 0xFFF; P->MaxY = 0x7FF;
    if (Ec1 != 0xBA) P->AFlags |= ALPS_BUTTONPAD;
    stick = Ps2AlpsStickPresent(P, Io, 0xC2C0);
    if (stick < 0) return FALSE;
    if (stick) P->AFlags |= ALPS_DUALPOINT;
    ok = (BOOLEAN)(Ps2AlpsEnter(P, Io) && Ps2AlpsReadReg(P, Io, 0xC2D9) >= 0 && Ps2AlpsWriteReg(P, Io, 0xC2C9, 0x64) &&
                   Ps2AlpsModify(P, Io, 0xC2C4, 0x02, 0));
    return (BOOLEAN)(Ps2AlpsExit(P, Io) && ok);
}
#endif

int Ps2Alps(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    UCHAR e6[3], e7[3], ec[3];
    const ALPS_MODEL *model;
    ULONG flags = PTP_PAD_SEMIMT;
    BOOLEAN ok = FALSE, exited = TRUE, native;
    int pass;
    ULONG identity = 0, command_identity = 0;

#ifndef PS2_DOS9X
    Ps2Cmd(Io, 0xF6);
#else
    P->XRes = P->YRes = 0;
#endif
    for (pass = 0; pass < 2; pass++) {
        if (!AlpsIdentify(P, Io, e6, e7, ec, (BOOLEAN)(pass == 0), &exited) || !exited) return PS2PAD_NONE;
        model = AlpsModel(Ps2Be3(e7));
        P->Ver = AlpsVersion(model, e7, ec);
        if (pass == 0) {
            /* Only table entries or a classified EC report identify a pad.
             * For table entries E7 alone defines the protocol. */
            if (!model && !P->Ver) {
                P->Probe.family = 0;
                P->Probe.identity = 0;
                return PS2PAD_NONE;
            }
            P->Probe.status = WH_IO;
            P->Probe.version = model ? model->Ver : P->Ver;
            identity = P->Probe.identity;
            if (!model) command_identity = Ps2Be3(ec);
#if PS2_FAM_ALPS_V1 || PS2_FAM_ALPS_V4 || PS2_FAM_ALPS_V6 || PS2_FAM_ALPS_V8
            if (AlpsNative(P->Ver) && AlpsCs19(P, Io)) {
                /* A stick without a pad: the caller resets it and keeps it as
                   a mouse. No later probe runs, because Sentelic's upsets it. */
                P->Probe.status = WH_UNSUPPORTED;
                Ps2PadName(P, "ALPS CS19");
#ifndef PS2_DOS9X
                UsbFormat(P->Info, sizeof(P->Info), "ALPS E7 %02x %02x %02x EC %02x %02x %02x: TrackPoint without a pad",
                          e7[0], e7[1], e7[2], ec[0], ec[1], ec[2]);
#endif
                return PS2PAD_NONE;
            }
            if (P->Probe.reply_missing) return PS2PAD_NONE;
#endif
            if (!Ps2ProbeReset(P, Io)) return PS2PAD_NONE;
        } else if (Ps2Be3(e7) != identity ||
                   (!model && Ps2Be3(ec) != command_identity)) {
            return PS2PAD_NONE;
        }
    }
    P->Probe.family = PS2PAD_ALPS;
    P->Probe.version = model ? model->Ver : P->Ver;
    P->Probe.identity = Ps2Be3(e7);
    native = AlpsNative(P->Ver);
    P->Probe.status = native ? WH_IO : WH_UNSUPPORTED;
    Ps2PadName(P, AlpsName(P));
#ifdef PS2_DOS9X
    /* The adapter's evidence names a v9 pad as refused. A generation whose
       mask is off leaves the typed probe result only. */
    if (native || P->Ver == 9) Ps2DosAlpsIdentify(P->Ver, e6, e7, ec);
#else
    UsbFormat(P->Info, sizeof(P->Info), "ALPS E7 %02x %02x %02x EC %02x %02x %02x: %s", e7[0], e7[1], e7[2], ec[0], ec[1],
           ec[2], native ? "native" : "relative mode (protocol not supported)");
#endif
    if (!native) return PS2PAD_NONE;
    P->MinX = P->MinY = 0;
    P->AFlags = 0;
    switch (P->Ver) {
#if PS2_FAM_ALPS_V1
    case 1:
        flags = PTP_PAD_ONEFINGER;
        ok = AlpsV2Mode(P, Io, model);
        break;
#endif
    case 2:
        flags = 0;
        ok = AlpsV2Mode(P, Io, model);
        break;
#if PS2_FAM_ALPS_V3_V5
    case 3:
    case 0x31:
        ok = Ps2AlpsV3Mode(P, Io);
        break;
    case 5:
        ok = AlpsDolphinMode(P, Io);
        break;
#endif
#if PS2_FAM_ALPS_V4
    case 4:
        ok = Ps2AlpsV4Setup(P, Io);
        break;
#endif
#if PS2_FAM_ALPS_V6
    case 6:
        flags = PTP_PAD_ONEFINGER;
        ok = Ps2AlpsV6Setup(P, Io);
        break;
#endif
#if PS2_FAM_ALPS_V7
    case 7:
        flags = 0;
        ok = AlpsV7Mode(P, Io, ec[1]);
        break;
#endif
#if PS2_FAM_ALPS_V8
    case 8:
        flags = 0;
        ok = Ps2AlpsV8Setup(P, Io);
        break;
#endif
    }
    if (!ok) {
#ifndef PS2_DOS9X
        UsbFormat(P->Info, sizeof(P->Info), "ALPS v%x: absolute mode failed", P->Ver);
#endif
        return PS2PAD_NONE;
    }
    P->ClickPad = (UCHAR)((P->AFlags & ALPS_BUTTONPAD) != 0);
    P->Stick = (UCHAR)((P->AFlags & ALPS_DUALPOINT) != 0);
    if (P->ClickPad) flags |= PTP_PAD_CLICKPAD;
    P->SecondTouch = 0xFF;
    P->Proto = PS2PAD_ALPS;
#ifndef PS2_DOS9X
    UsbFormat(P->Info, sizeof(P->Info), "%s, x 0..%d y 0..%d%s%s", P->Name, P->MaxX, P->MaxY,
           P->ClickPad ? ", button pad" : "", P->Stick ? ", trackstick" : "");
#endif
    Ps2PadStart(P, flags, Out, Ctx);
#if PS2_FAM_ALPS_V4
    if (P->Ver == 4) P->PktSize = 8;
#endif
    return P->Proto;
}

/* V2 position and DualPoint packets after Linux alps_process_packet_v1_v2. */
void Ps2AlpsV2(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;
    LONG x = p[1] | ((p[2] & 0x78) << 4);
    LONG y = p[4] | ((p[3] & 0x70) << 3);
    int z = p[5];
    UCHAR buttons = (UCHAR)(p[3] & 7), extra = 0;
    SHORT wheel = 0;
    PTP_TOUCH t;

    P->WirePackets++;
#ifdef PS2_DOS9X
    Ps2DosReport(p, 6);
#endif
    P->AlpsSync = TRUE;
    if (P->Stick && z == 127) {
        Ps2Stick(P, buttons, x > 383 ? x - 768 : x, -(y > 255 ? y - 512 : y));
        return;
    }
    if (P->AFlags & ALPS_FW_BK_1) {
        if (p[0] & 0x10) extra |= 8;
        if (p[2] & 4) extra |= 16;
    }
    if (P->AFlags & ALPS_FW_BK_2) {
        if ((p[2] & 4) && (p[3] & 4)) {
            buttons |= 4;                              /* both navigation buttons = middle */
        } else {
            if (p[3] & 4) extra |= 8;
            if (p[2] & 4) extra |= 16;
            buttons &= ~4;
        }
    }
    /* Ignore the four directional keys on ALPS_FOUR_BUTTONS models.
       The overlapping p[3] bit 2 still reports the standard middle button. */
    if (P->AFlags & ALPS_WHEEL) wheel = (SHORT)(((p[2] << 1) & 8) - ((p[0] >> 4) & 7));
    /* With hardware tapping off, gesture and finger bits are unused. */
    P->Pressure = (UCHAR)z;
    if (z > 30) P->Touching = TRUE;
    if (z < 25) P->Touching = FALSE;
    t.Id = 0; t.X = x; t.Y = y;
    Ps2AlpsFrame(P, &t, buttons, extra, wheel);
}
