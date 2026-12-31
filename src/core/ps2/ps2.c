/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ps2.c - native protocols of PS/2 touch pads, after Linux
 * (drivers/input/mouse/synaptics.c, elantech.c, alps.c, psmouse-base.c):
 *
 *   Synaptics  identify / model / capabilities / extended capability
 *              queries, absolute mode with W mode (finger count, palm width),
 *              advanced gesture mode (a second contact: semi-mt, or the real
 *              position on image sensors), ClickPads, the pass-through port
 *              (trackpoint), stick buttons wired to the pad
 *              The older absolute format (synold.c) has one contact and no
 *              W mode
 *   Elantech   hardware versions 1 (elan_v1.c), 2 (semi-mt), 3 (two
 *              contacts, head / tail packets) and 4 (five contacts,
 *              status / head / motion packets), ClickPads ("buttonpads"),
 *              trackpoint packets
 *   ALPS       v1, v2 and v6 (one contact), v3 (Pinnacle, Rushmore), v4 and
 *              v5 (Dolphin) with two-finger bitmap packets (semi-mt), v7 (two
 *              contacts) and v8 (SS4, SS5: four contacts) with button pads,
 *              trackstick packets, bare PS/2 packets of a DualPoint stick or
 *              an external mouse
 *   FocalTech, Cypress, Sentelic, BYD and the Lifebook touch screen, each
 *              in the file of its name (record 0027)
 *
 * Detection order as in psmouse-base.c, with the order this repository had
 * for ALPS and Elantech kept on DOS and 9x.  NT: FocalTech (by PnP id, alone)
 * and Lifebook (by system identity, alone), Synaptics, Cypress, ALPS,
 * Elantech, Sentelic.  DOS and 9x: the same with Elantech before ALPS.  BYD
 * is never probed: a setting selects it.  A family the build's mask leaves
 * out, ALPS v9 and a pad whose set-up fails stay plain (IntelliMouse) mice.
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
#include "mouse.h"
#if defined(RDC_NT_STATUS) && !defined(PS2_DOS9X)
#include "rdchlive.h"

struct rdch_live_data Ps2StickLive = { 0 };
UCHAR Ps2InStick = 0;
BOOLEAN Ps2LiveEpochs = FALSE;

BOOLEAN Ps2LiveCounts(const PS2PAD *P)
{
    return (BOOLEAN)(RDCH_LIVE_ON(&rdch_live) && (!Ps2LiveEpochs || P->PacketEpoch == rdch_live.epoch));
}
#endif

/* Record 0027 section 3.1: the instance stays within its recorded limit. */
extern char Ps2PadSizeWithinLimit[sizeof(PS2PAD) <= PS2PAD_SIZE_LIMIT ? 1 : -1];

#define STICK_STEP      12              /* trackpoint counts per wheel detent */

/* ------------------------------------------------------------------ */
/* commands                                                           */
/* ------------------------------------------------------------------ */
int Ps2PadChooseCompanion(const PS2PAD *P, ULONG Port, UCHAR *Route)
{
    ULONG caps = P->Proto == PS2PAD_SYNAPTICS ? P->Ext0C : Ps2Be3(P->ECap);

    if (!P->CompanionAddress) return WH_UNSUPPORTED;
    return wh_ps2_choose_companion(Port, P->Proto, P->CompanionAddress, caps, Route);
}

BOOLEAN Ps2Cmd(const PS2PAD_IO *Io, UCHAR C)
{
    return (BOOLEAN)(wh_ps2_send(Io, C) == WH_OK);
}

BOOLEAN Ps2Arg(const PS2PAD_IO *Io, UCHAR C, UCHAR A)
{
    return (BOOLEAN)(Ps2Cmd(Io, C) && Ps2Cmd(Io, A));
}

/* a command with N result bytes */
BOOLEAN Ps2CommandReply(const PS2PAD_IO *Io, UCHAR C, UCHAR *R, int N, UCHAR *Missing)
{
    int i;

    if (Missing) *Missing = 0;
    if (!Ps2Cmd(Io, C)) {
        return FALSE;
    }
    for (i = 0; i < N; i++) {
        if (wh_ps2_read(Io, 50, R + i) != WH_OK) {
            if (Missing) *Missing = (UCHAR)(N - i);
            return FALSE;
        }
    }
    return TRUE;
}

/* The same during a probe. A reply that stops short is a debt: nothing more
   may be sent until its owner has settled it, or the late bytes would answer
   the next command. */
BOOLEAN Ps2ReadReply(PS2PAD *P, const PS2PAD_IO *Io, UCHAR C, UCHAR *R, int N)
{
    if (P->Probe.reply_missing) return FALSE;
    if (Ps2CommandReply(Io, C, R, N, &P->Probe.reply_missing)) return TRUE;
    if (P->Probe.reply_missing) {
        P->Probe.route_uncertain = 1;
        P->Probe.status = WH_PENDING;
    }
    return FALSE;
}

BOOLEAN Ps2ReadStatus(PS2PAD *P, const PS2PAD_IO *Io, UCHAR *R)
{
    return Ps2ReadReply(P, Io, 0xE9, R, 3);
}

BOOLEAN Ps2ProbeReset(PS2PAD *P, const PS2PAD_IO *Io)
{
    WH_PS2_RESET result;
    wh_s32 status = wh_ps2_reset(Io, &result);

    if (status == WH_OK) return TRUE;
    P->Probe.status = status;
    P->Probe.reset_failed = 1;
    return FALSE;
}

/* Synaptics "special command": E6, then the byte two bits at a time in E8 arguments */
BOOLEAN Ps2Sliced(const PS2PAD_IO *Io, UCHAR C)
{
    int i;

    if (!Ps2Cmd(Io, 0xE6)) {
        return FALSE;
    }
    for (i = 6; i >= 0; i -= 2) {
        if (!Ps2Arg(Io, 0xE8, (UCHAR)((C >> i) & 3))) {
            return FALSE;
        }
    }
    return TRUE;
}

ULONG Ps2Be3(const UCHAR *R)
{
    return ((ULONG)R[0] << 16) | ((ULONG)R[1] << 8) | R[2];
}

void Ps2PadName(PS2PAD *P, const char *S)
{
    int i;

    for (i = 0; S[i] && i < (int)sizeof(P->Name) - 1; i++) {
        P->Name[i] = S[i];
    }
    P->Name[i] = 0;
}

/* ------------------------------------------------------------------ */
/* output: pad (through the engine) and trackpoint on one pointer      */
/* ------------------------------------------------------------------ */
void Ps2Emit(PS2PAD *P, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    P->LastOut = (UCHAR)(P->PadButtons | P->StickButtons | P->AlpsExtra);
    wh_emit_pointer(P, Dx, Dy, Wheel, Pan, P->LastOut);
}

#ifndef PS2_DOS9X
static void PadOut(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    PS2PAD *P = (PS2PAD *)Ctx;

    P->PadButtons = Buttons;
    Ps2Emit(P, Dx, Dy, Wheel, Pan);
}

#endif

#ifndef PS2_DOS9X
/* Keep NT's whole-detent cancellation and 12-count vertical scroll until S2. */
#define WH_PROFILE_D_PS_40_STICK_MIDDLE 1
#endif

#if defined(RDC_NT_STATUS) && !defined(PS2_DOS9X)
static void StickStep(PS2PAD *P, UCHAR Buttons, LONG Dx, LONG Dy);

/* The families whose decoder has the pressure at hand. */
BOOLEAN Ps2PadHasPressure(const PS2PAD *P)
{
    return (BOOLEAN)(P->Proto == PS2PAD_SYNAPTICS ||
                     (P->Proto == PS2PAD_ALPS && (P->Ver == 1 || P->Ver == 2 || P->Ver == 6)));
}

void Ps2Stick(PS2PAD *P, UCHAR Buttons, LONG Dx, LONG Dy)
{
    Ps2InStick = 1;
    StickStep(P, Buttons, Dx, Dy);
    Ps2InStick = 0;
    if (Ps2LiveCounts(P))
        rdch_live_pointer(&rdch_live, &Ps2StickLive, OsTimeMs(), Buttons, Dx, Dy, 0, 0);
}

static void StickStep(PS2PAD *P, UCHAR Buttons, LONG Dx, LONG Dy)
#else
/* trackpoint: Buttons bit 0 left, 1 right, 2 middle; Dy grows downwards */
void Ps2Stick(PS2PAD *P, UCHAR Buttons, LONG Dx, LONG Dy)
#endif
{
#ifdef PS2_DOS9X
    Ps2DosStick(P, Dx, Dy, Buttons);
#else
    UCHAR scroll = (UCHAR)(WH_PROFILE_D_PS_40_STICK_MIDDLE && !P->StickNoScroll);
    UCHAR mid = (UCHAR)(scroll ? Buttons & 4 : 0);
    SHORT wheel = 0;
    BOOLEAN shared = (BOOLEAN)(P->Proto == PS2PAD_ALPS && P->Ver == 2 && P->Stick);

    /* A stick sends frames only while moved or clicked; Status keeps the
       time of the last one instead of a lift (record 0013, section 14.1). */
    P->StickEpoch = P->PacketEpoch;
    P->StickFrameMs = OsTimeMs();
    P->StickSeen = 1;

    if (shared && (P->Ptp.PhysButtons & 4)) {
        /* Middle went down in a pad frame; keep it a regular button. */
        PtpRelative(&P->Ptp, Buttons, Dx, Dy, 0);
        return;
    }
    if (scroll) Buttons &= 3;
    if (mid && !P->StickMid) {
        P->StickMid = 1;
        P->StickScrolled = 0;
        P->StickAcc = 0;
    }
    if (P->StickMid) {
        if (mid) {
            /* middle button held: motion scrolls (stick pushed away = wheel away from the user) */
            P->StickAcc += Dy;
            while (P->StickAcc >= STICK_STEP) { wheel--; P->StickAcc -= STICK_STEP; P->StickScrolled = 1; }
            while (P->StickAcc <= -STICK_STEP) { wheel++; P->StickAcc += STICK_STEP; P->StickScrolled = 1; }
            Dx = Dy = 0;
        } else {
            P->StickMid = 0;
            if (!P->StickScrolled) {
                /* a middle press without motion: a middle click */
                if (shared) {
                    PtpRelative(&P->Ptp, (UCHAR)(Buttons | 4), 0, 0, 0);
                } else {
                    P->StickButtons = (UCHAR)(Buttons | 4);
                    Ps2Emit(P, 0, 0, 0, 0);
                }
            }
        }
    }
    if (shared) {
        /* ALPS v2 shares these buttons across absolute and relative packets. */
        PtpRelative(&P->Ptp, Buttons, Dx, Dy, wheel);
    } else if (P->StickButtons != Buttons || Dx || Dy || wheel) {
        P->StickButtons = Buttons;
        Ps2Emit(P, Dx, Dy, wheel, 0);
    }
#endif
}

static LONG RelativeAxis(UCHAR Delta, UCHAR Sign, ULONG Flags)
{
    if (!Delta && (Flags & WH_PROFILE_D_PS_35_SIGN_ZERO)) return 0;
    return (LONG)Delta - (Sign ? 256 : 0);
}

/* a standard 3 byte PS/2 packet of a trackpoint / external mouse */
void Ps2StickPacket(PS2PAD *P, UCHAR B0, UCHAR Bx, UCHAR By)
{
    LONG dx, dy;

    if (!PS2_STICK_FLAGS_VALID(B0)) {
        return;                                         /* overflow, or an ACK of the guest */
    }
    dx = RelativeAxis(Bx, (UCHAR)(B0 & 0x10), P->AFlags);
    dy = RelativeAxis(By, (UCHAR)(B0 & 0x20), P->AFlags);
    Ps2Stick(P, (UCHAR)(B0 & 7), dx, -dy);
}

/* stick buttons that come in touch pad packets */
UCHAR Ps2StickState(const PS2PAD *P)
{
#ifdef PS2_DOS9X
    return Ps2DosStickState(P);
#else
    return (UCHAR)(P->StickButtons | (P->StickMid ? 4 : 0));
#endif
}

void Ps2StickButtons(PS2PAD *P, UCHAR B)
{
#if defined(PS2_DOS9X) && defined(RDCH_DOS_RESIDENT)
    Ps2DosStickSeen();                  /* a held one is reported too */
#endif
    if ((UCHAR)(B & 7) != Ps2StickState(P)) {
        Ps2Stick(P, (UCHAR)(B & 7), 0, 0);
    }
}

wh_s32 wh_emit_contacts(PS2PAD *sink, const PTP_TOUCH *frame,
                        wh_u16 count, wh_u8 buttons)
{
    if (count > 5 || (count && !frame)) return WH_INVALID;
    sink->Packets++;
#ifdef PS2_DOS9X
    Ps2DosFrame(sink, frame, count, buttons);
#else
    sink->FrameEpoch = sink->PacketEpoch;
    PtpFrame(&sink->Ptp, frame, count, buttons);
#endif
    return WH_OK;
}

void Ps2EngineFrame(PS2PAD *P, const PTP_TOUCH *T, ULONG N, UCHAR Buttons)
{
    if (N <= 5) wh_emit_contacts(P, T, (wh_u16)N, Buttons);
}

#ifndef PS2_DOS9X
/* Keep the NT v2 merged-button delivery in the shim until S2. */
#define WH_PROFILE_D_PS_34_V2_DELIVERY 1
void Ps2AlpsFrame(PS2PAD *P, PTP_TOUCH *T, UCHAR buttons, UCHAR extra, SHORT wheel)
{
    if (WH_PROFILE_D_PS_34_V2_DELIVERY) {
        P->AlpsExtra = extra;
        if (P->Stick && P->StickMid) {
            if (buttons & 4) buttons &= ~4;              /* stick middle is scrolling */
            else Ps2Stick(P, buttons, 0, 0);                /* pad can end the stick press */
        }
    }
    Ps2Frame(P, T, P->Touching, P->Touching, buttons);
    if (WH_PROFILE_D_PS_34_V2_DELIVERY &&
        (wheel || P->LastOut != (UCHAR)(P->PadButtons | P->StickButtons | extra)))
        Ps2Emit(P, 0, 0, wheel, 0);
}
#endif

void Ps2Frame(PS2PAD *P, PTP_TOUCH *T, ULONG N, ULONG Have, UCHAR Buttons)
{
    ULONG k;

    if (N > 4) N = 4;
    if (Have == 0 && N > 0) {
        return;
    }
    /* fingers the pad counts but does not locate: copies of the last located one */
    for (k = Have; k < N; k++) {
        T[k] = T[Have - 1];
        T[k].Id = k;
    }
    Ps2EngineFrame(P, T, N, Buttons);
}

void Ps2PadStart(PS2PAD *P, ULONG Flags, PTP_OUT Out, void *Ctx)
{
    P->Out = Out;
    P->OutCtx = Ctx;
    P->PktSize = 6;
    P->Count = 0;
    if (!Out || wh_ps2_bind_engine(P, Flags) != WH_OK)
        P->Proto = PS2PAD_NONE;
}

#ifndef PS2_DOS9X
/* Keep the NT one-finger ALPS v2 engine edge policy until S2. */
#define WH_PROFILE_D_PS_30_V2_EDGE 1
/* D-PS-22: NT keeps the historical 100 x 60 mm engine scale until S2. */
#define WH_PROFILE_D_PS_22_NT_FIXED_GEOMETRY 1
wh_s32 wh_ps2_bind_engine(PS2PAD *instance, wh_u32 flags)
{
    if (WH_PROFILE_D_PS_30_V2_EDGE && instance->Proto == PS2PAD_ALPS && instance->Ver == 2)
        flags |= PTP_PAD_ONEFINGER;
    PtpInitPad(&instance->Ptp, instance->MinX, instance->MaxX,
               instance->MinY, instance->MaxY, flags, PadOut, instance);
    if (!WH_PROFILE_D_PS_22_NT_FIXED_GEOMETRY)
        PtpPadResolution(&instance->Ptp, instance->XRes, instance->YRes);
    return WH_OK;
}
#endif

#define ALPS_FLUSH_MS   20

/* ------------------------------------------------------------------ */
/* framing                                                            */
/* ------------------------------------------------------------------ */
/* The ALPS generations of record 0027. As Linux alps_process_byte has it for
   every generation, a bare PS/2 packet counts only while their stream is in
   step, and never on v8, whose own first byte can look like one. */
#define ALPS_R1(v) ((v) == 1 || (v) == 4 || (v) == 6 || (v) == 8)

static BOOLEAN AlpsBare(const PS2PAD *P)
{
    if (ALPS_R1(P->Ver) && (P->Ver == 8 || !P->AlpsSync)) return FALSE;
    return (BOOLEAN)((P->Ver != 2 || P->AlpsSync) && (P->Pkt[0] & 0xC8) == 0x08);
}

static BOOLEAN AlpsFirst(const PS2PAD *P, UCHAR B)
{
    return (BOOLEAN)((B & P->Mask0) == P->Byte0);
}

static BOOLEAN AlpsV2Interleave(const PS2PAD *P)
{
    return (BOOLEAN)(P->Proto == PS2PAD_ALPS && P->Ver == 2 && (P->AFlags & ALPS_PS2_INTERLEAVED) &&
                     P->Count >= 4 && (P->Pkt[3] & 0x0F) == 0x0F);
}

static void AlpsReject(PS2PAD *P)
{
    P->MultiPacket = 0;
    P->WireErrors++;
    P->Resyncs++;
    if (P->Proto == PS2PAD_ALPS && P->Ver == 2) P->AlpsSync = FALSE;
    if (ALPS_R1(P->Ver)) P->AlpsSync = FALSE;
#if PS2_FAM_ALPS_V4
    /* The refused bytes may have been the report of a lift. */
    if (P->Ver == 4) Ps2AlpsV4Lost(P);
#endif
}

static void AppendByte(PS2PAD *P, UCHAR Byte)
{
#ifndef PS2_DOS9X
    P->PktEpoch[P->Count] = P->ByteEpoch;
#endif
    P->Pkt[P->Count++] = Byte;
}

static void Shift(PS2PAD *P, unsigned int Used)
{
    unsigned int i;

    P->Count -= (UCHAR)Used;
    for (i = 0; i < P->Count; i++) {
        P->Pkt[i] = P->Pkt[i + Used];
#ifndef PS2_DOS9X
        P->PktEpoch[i] = P->PktEpoch[i + Used];
#endif
    }
}

#ifndef PS2_DOS9X
static void StampPacket(PS2PAD *P, unsigned int Size)
{
    ULONG epoch = P->PktEpoch[0];
    unsigned int i;

    for (i = 1; i < Size && P->PktEpoch[i] == epoch; ++i) {}
    P->PacketEpoch = i == Size ? epoch : 0;
}
#else
#define StampPacket(P, Size) ((void)0)
#endif

static void AlpsV2Flush(PS2PAD *P)
{
    const UCHAR *p = P->Pkt;

    P->Count = 0;
    if ((p[3] | p[4] | p[5]) & 0x80) AlpsReject(P);
    else {
        StampPacket(P, 6);
        Ps2AlpsV2(P);
    }
}

static BOOLEAN AlpsRelative(PS2PAD *P, const UCHAR *Bytes, BOOLEAN Buttons)
{
    LONG dx = RelativeAxis(Bytes[1], (UCHAR)(Bytes[0] & 0x10), P->AFlags);
    LONG dy = RelativeAxis(Bytes[2], (UCHAR)(Bytes[0] & 0x20), P->AFlags);
#ifndef PS2_DOS9X
    UCHAR buttons;
#endif

    if ((Bytes[0] & 0xC0) || !(Bytes[0] & 0x08)) return FALSE;
#ifdef PS2_DOS9X
    Ps2DosAlpsRelative(P, Bytes, dx, -dy, Buttons);
#else
    buttons = Buttons ? (UCHAR)(Bytes[0] & 7) :
              (UCHAR)(P->Ptp.PhysButtons | (P->StickMid ? 4 : 0));
    if (P->Stick) Ps2Stick(P, buttons, dx, -dy);
    else if (P->StickButtons != buttons || dx || dy) {
        P->StickButtons = buttons;
        Ps2Emit(P, dx, -dy, 0, 0);
    }
#endif
    return TRUE;
}

/* After six ambiguous bytes, look at the seventh (Linux alps_handle_interleaved_ps2).
   Use the incoming byte directly and compact in place to resume the pad packet. */
static void AlpsV2Lookahead(PS2PAD *P, UCHAR Next)
{
    UCHAR *p = P->Pkt;

    if (Next & 0x80) {
        if (AlpsFirst(P, Next)) {
            AlpsV2Flush(P);
            AppendByte(P, Next);
        } else {
            AlpsReject(P);
            P->Count = 0;
        }
    } else {
        /* Embedded headers do not report buttons. Keep the current stick state. */
        if (AlpsRelative(P, p + 3, FALSE)) P->WirePackets++;
        else AlpsReject(P);
        P->Count = 3;
        AppendByte(P, (UCHAR)(Next & 0xF7));   /* clear the embedded header marker */
    }
}

static void SynByte(PS2PAD *P, UCHAR B)
{
    int i;

    AppendByte(P, B);
    for (;;) {
        for (i = 0; i < P->Count && Ps2SynValid(P, i); i++) {}
        if (i == P->Count) break;
        /* A discarded byte may belong to the primary that pairs with a
           pending AGM sample; the next primary must not take it. */
        P->AgmValid = P->AgmCount = 0;
        Shift(P, 1);
        P->WireErrors++;
#ifndef PS2_DOS9X
        P->Resyncs++;
#endif
    }
    if (P->Count == 6) {
        StampPacket(P, 6);
#if PS2_FAM_SYN_OLD
        if (P->Ver == PS2_SYN_OLDABS) Ps2SynOldPacket(P);
        else
#endif
        Ps2SynPacket(P);
        P->WirePackets++;
        P->Count = 0;
    }
}

/* After a bad header, preserve the five-byte suffix. At most one
   candidate can be complete for any incoming byte. */
static void ElanByte(PS2PAD *P, UCHAR B)
{
    BOOLEAN ok;

    AppendByte(P, B);
    if (P->Count < P->PktSize) return;
    StampPacket(P, P->PktSize);
#if PS2_FAM_ELAN_V1
    if (P->Ver == 1) ok = Ps2ElanV1Packet(P);
    else
#endif
    ok = Ps2ElanPacket(P);
    if (!ok) {
        Shift(P, 1);
        P->Resyncs++;
        P->WireErrors++;
#if PS2_FAM_ELAN_V1
        if (P->Ver == 1) P->Fam.ElanV1.SingleReports = 0;
#endif
        return;
    }
    P->WirePackets++;
    P->Count = 0;
}

#ifdef PS2_DOS9X
BOOLEAN Ps2PadFlushDue(const PS2PAD *P, ULONG now)
{
    return (BOOLEAN)(P->Count == 6 && AlpsV2Interleave(P) && now - P->LastByteMs >= ALPS_FLUSH_MS);
}
#endif

static void AlpsV2Expire(PS2PAD *P, ULONG Now)
{
    if (P->Count == 6 && AlpsV2Interleave(P) && Now - P->LastByteMs >= ALPS_FLUSH_MS)
        AlpsV2Flush(P);
}

static BOOLEAN AlpsByteOk(const PS2PAD *P, unsigned int I)
{
    UCHAR b = P->Pkt[I];

    if (I == 0) return (BOOLEAN)(AlpsBare(P) || AlpsFirst(P, b));
    if (AlpsBare(P)) return TRUE;
    if (I >= 3 && AlpsV2Interleave(P)) return TRUE;
    if (P->Ver == 6) return TRUE;                       /* no fixed bits past the first byte */
    if (P->Ver == 8) {                                  /* alps_is_valid_package_ss4_v2 */
        if (I == 3) return (BOOLEAN)((b & 0x08) != 0);
        if (I == 5) return (BOOLEAN)((b & 0x10) == 0);
        return TRUE;
    }
    if (P->Ver != 5 && P->Ver != 7) return (BOOLEAN)(!(b & 0x80));
    if (P->Ver == 7) {
        if (I == 2) return (BOOLEAN)((b & 0x40) == 0x40);
        if (I == 3) return (BOOLEAN)((b & 0x48) == 0x48);
        if (I == 5) return (BOOLEAN)((b & 0x40) == 0);
    }
    return TRUE;
}

/* one whole packet of a record 0027 generation */
static void AlpsR1Packet(PS2PAD *P)
{
    switch (P->Ver) {
#if PS2_FAM_ALPS_V1
    case 1: Ps2AlpsV1(P); break;
#endif
#if PS2_FAM_ALPS_V4
    case 4: Ps2AlpsV4(P); break;
#endif
#if PS2_FAM_ALPS_V6
    case 6: Ps2AlpsV6(P); break;
#endif
#if PS2_FAM_ALPS_V8
    case 8: Ps2AlpsV8(P); break;
#endif
    default: break;
    }
}

static void AlpsByte(PS2PAD *P, UCHAR B, ULONG now)
{
    unsigned int i, size;
    BOOLEAN rejected = FALSE;

    AlpsV2Expire(P, now);
    if (now - P->LastByteMs > 40) {
        P->MultiPacket = 0;
#if PS2_FAM_ALPS_V4
        if (P->Ver == 4) Ps2AlpsV4Lost(P);
#endif
        if (P->Count) {
            AlpsReject(P);
            P->Count = 0;
        }
    }
    P->LastByteMs = now;
    if (P->Count == 6 && AlpsV2Interleave(P)) {
        AlpsV2Lookahead(P, B);
        return;
    }
    AppendByte(P, B);
    while (P->Count) {
        size = AlpsBare(P) ? 3 : P->PktSize;
        for (i = 0; i < P->Count && i < size && AlpsByteOk(P, i); i++) {}
        if (i < P->Count && i < size) {
            if (!rejected) {
                AlpsReject(P);
                rejected = TRUE;
            } else {
                P->Resyncs++;
            }
            Shift(P, 1);
            continue;
        }
        if (P->Count < size || AlpsV2Interleave(P)) return;
        StampPacket(P, size);
        if (size == 3) {
            if (AlpsRelative(P, P->Pkt, TRUE)) {
                P->MultiPacket = 0;
                P->WirePackets++;
            } else AlpsReject(P);
        } else if (P->Ver == 2) {
            Ps2AlpsV2(P);
        } else if (ALPS_R1(P->Ver)) {
#ifdef PS2_DOS9X
            Ps2DosReport(P->Pkt, size);
#endif
            P->AlpsSync = TRUE;
            AlpsR1Packet(P);
            P->WirePackets++;
#if PS2_FAM_ALPS_V7
        } else if (P->Ver == 7) {
#ifdef PS2_DOS9X
            Ps2DosReport(P->Pkt, size);
#endif
            Ps2AlpsV7(P);
            P->WirePackets++;
#endif
#if PS2_FAM_ALPS_V3_V5
        } else {
#ifdef PS2_DOS9X
            Ps2DosReport(P->Pkt, size);
#endif
            Ps2AlpsV3V5(P);
            P->WirePackets++;
#endif
        }
        Shift(P, size);
        rejected = FALSE;
    }
}

#if PS2_FAM_OWN_PROTO
/* Record 0027 families with their own stream; TRUE when P is one of them. */
static BOOLEAN FamByte(PS2PAD *P, UCHAR B, ULONG now)
{
    switch (P->Proto) {
#if PS2_FAM_FOCALTECH
    case PS2PAD_FOCALTECH: Ps2FocalTechByte(P, B, now); return TRUE;
#endif
#if PS2_FAM_CYPRESS
    case PS2PAD_CYPRESS: Ps2CypressByte(P, B, now); return TRUE;
#endif
#if PS2_FAM_SENTELIC
    case PS2PAD_SENTELIC: Ps2SentelicByte(P, B, now); return TRUE;
#endif
#if PS2_FAM_LIFEBOOK
    case PS2PAD_LIFEBOOK: Ps2LifebookByte(P, B, now); return TRUE;
#endif
#if PS2_FAM_BYD
    case PS2PAD_BYD: Ps2BydByte(P, B, now); return TRUE;
#endif
#if PS2_FAM_VMMOUSE
    case PS2PAD_VMMOUSE: Ps2VmmouseByte(P, B, now); return TRUE;
#endif
    default: return FALSE;
    }
}

static void FamLost(PS2PAD *P)
{
    switch (P->Proto) {
#if PS2_FAM_FOCALTECH
    case PS2PAD_FOCALTECH: Ps2FocalTechLost(P); break;
#endif
#if PS2_FAM_CYPRESS
    case PS2PAD_CYPRESS: Ps2CypressLost(P); break;
#endif
#if PS2_FAM_SENTELIC
    case PS2PAD_SENTELIC: Ps2SentelicLost(P); break;
#endif
#if PS2_FAM_LIFEBOOK
    case PS2PAD_LIFEBOOK: Ps2LifebookLost(P); break;
#endif
#if PS2_FAM_BYD
    case PS2PAD_BYD: Ps2BydLost(P); break;
#endif
#if PS2_FAM_VMMOUSE
    case PS2PAD_VMMOUSE: Ps2VmmouseLost(P); break;
#endif
    default: break;
    }
}
#endif

void Ps2PadInputLost(PS2PAD *P, ULONG count)
{
    P->Count = 0;
    P->ElanHeadPending = P->MultiPacket = P->AgmValid = P->AgmCount = 0;
    P->MtValid = 0;
    P->AlpsSync = FALSE;
    P->WireErrors += count;
#if PS2_FAM_ALPS_V4
    if (P->Proto == PS2PAD_ALPS && P->Ver == 4) Ps2AlpsV4Lost(P);
#endif
#if PS2_FAM_ELAN_V1
    if (P->Proto == PS2PAD_ELANTECH && P->Ver == 1) P->Fam.ElanV1.SingleReports = 0;
#endif
#if PS2_FAM_OWN_PROTO
    FamLost(P);
#endif
}

#ifndef PS2_DOS9X
/* Synaptics and Elantech streams whose partial packet a 40 ms gap drops on
   NT; DOS and 9x drop it for every one. */
static BOOLEAN GapDrops(const PS2PAD *P)
{
    return (BOOLEAN)((P->Proto == PS2PAD_ELANTECH && (P->Ver == 3 || P->Ver == 1)) ||
                     (P->Proto == PS2PAD_SYNAPTICS && P->Ver == PS2_SYN_OLDABS));
}

static void GuestEnableExpire(PS2PAD *P, ULONG now)
{
    if (P->GuestEnableStatus == WH_PENDING && (LONG)(now - P->GuestEnableSince) >= 50)
        Ps2SynGuestResult(P, WH_TIMEOUT);
}
#endif

#ifndef PS2_DOS9X
void Ps2PadByteEpoch(PS2PAD *P, UCHAR B, ULONG now, ULONG Epoch)
{
    P->ByteEpoch = Epoch;
#else
void Ps2PadByteAt(PS2PAD *P, UCHAR B, ULONG now)
{
#endif
    if (P->Proto == PS2PAD_NONE) return;
#if PS2_FAM_OWN_PROTO
    if (FamByte(P, B, now)) return;
#endif
    if (P->Proto == PS2PAD_ALPS) {
        AlpsByte(P, B, now);
        return;
    }
#ifdef PS2_DOS9X
    if (now - P->LastByteMs > 40) {
        P->ElanHeadPending = 0;
        if (P->Count) {
            /* An abandoned primary leaves no partner for its AGM sample. */
            P->Count = 0;
            P->AgmValid = P->AgmCount = 0;
            P->WireErrors++;
#if PS2_FAM_ELAN_V1
            if (P->Proto == PS2PAD_ELANTECH && P->Ver == 1) P->Fam.ElanV1.SingleReports = 0;
#endif
        }
    }
    P->LastByteMs = now;
#else
    GuestEnableExpire(P, now);
    if (GapDrops(P)) {
        if (now - P->LastByteMs >= 41) {
            P->ElanHeadPending = 0;
            if (P->Count) {
                P->Count = 0;
                P->WireErrors++;
#if PS2_FAM_ELAN_V1
                if (P->Proto == PS2PAD_ELANTECH && P->Ver == 1) P->Fam.ElanV1.SingleReports = 0;
#endif
            }
        }
        P->LastByteMs = now;
    }
#endif
    if (P->Proto == PS2PAD_SYNAPTICS) SynByte(P, B);
    else ElanByte(P, B);
}

#ifndef PS2_DOS9X
void Ps2PadByteAt(PS2PAD *P, UCHAR B, ULONG now)
{
    Ps2PadByteEpoch(P, B, now, 0);
}
#endif

void Ps2PadByte(PS2PAD *P, UCHAR B)
{
#ifdef PS2_DOS9X
    ULONG now = P->Proto ? OsTimeMs() : 0;
#else
    ULONG now = P->Proto == PS2PAD_ALPS || P->Proto >= PS2PAD_FOCALTECH ||
                GapDrops(P) ? OsTimeMs() : 0;
    if (P->GuestEnableStatus == WH_PENDING) now = Ps2ProbeTimeMs();
#endif

    Ps2PadByteAt(P, B, now);
}

void Ps2PadService(PS2PAD *P)
{
#if PS2_FAM_VMMOUSE
    if (P->Proto == PS2PAD_VMMOUSE) Ps2VmmouseService(P);
#else
    (void)P;
#endif
}

void Ps2PadStop(PS2PAD *P)
{
#if PS2_FAM_VMMOUSE
    if (P->Proto == PS2PAD_VMMOUSE) Ps2VmmouseStop(P);
#else
    (void)P;
#endif
}

void Ps2PadTickAt(PS2PAD *P, ULONG now)
{
    if (P->Proto == PS2PAD_ALPS) AlpsV2Expire(P, now);
#if PS2_FAM_BYD
    if (P->Proto == PS2PAD_BYD) Ps2BydTick(P, now);
#endif
#ifndef PS2_DOS9X
    GuestEnableExpire(P, now);
    if (P->Proto != PS2PAD_NONE && P->Proto != PS2PAD_LIFEBOOK && P->Proto != PS2PAD_VMMOUSE)
        PtpTick(&P->Ptp, NULL);
#endif
}

void Ps2PadTick(PS2PAD *P)
{
    ULONG now = P->Proto == PS2PAD_ALPS ? OsTimeMs() : 0;
#if PS2_FAM_BYD
    if (P->Proto == PS2PAD_BYD) now = OsTimeMs();
#endif
#ifndef PS2_DOS9X
    if (P->GuestEnableStatus == WH_PENDING) now = Ps2ProbeTimeMs();
#endif
    Ps2PadTickAt(P, now);
}

BOOLEAN Ps2PadBusy(const PS2PAD *P)
{
    if (P->Count == 6 && AlpsV2Interleave(P)) return TRUE;
    if (P->Proto == PS2PAD_NONE) return FALSE;
    if (P->Proto == PS2PAD_LIFEBOOK || P->Proto == PS2PAD_VMMOUSE) return FALSE;  /* no touch pad engine */
#if PS2_FAM_BYD
    if (P->Proto == PS2PAD_BYD && P->Fam.Byd.Touch) return TRUE;    /* the lift is a timeout */
#endif
#ifdef PS2_DOS9X
    return Ps2DosBusy(P);
#else
    return P->GuestEnableStatus == WH_PENDING || PtpBusy(&P->Ptp);
#endif
}

/* Record 0027 section 3.2, before Synaptics: FocalTech by the stored answer
   of the gate, Lifebook by system identity, the VMware absolute mouse. The
   identity may have changed since the gate was asked, so it is not asked
   again for FocalTech: the gate's device meets that family or nothing, every
   other device never meets it. A family the device's setting names (BYD)
   replaces the probes. */
static int PadProbeFirst(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    WH_PS2_IDENTITY id;
    const WH_PS2_IDENTITY *known;
    int r = PS2PAD_NONE;

    if (Ps2PadGate(P, PS2PAD_AUX_PORT) != PS2_GATE_OPEN) {
#if PS2_FAM_FOCALTECH
        if (P->Gate == PS2_GATE_FOCALTECH) r = Ps2FocalTech(P, Io, Out, Ctx);
#endif
        if (r == PS2PAD_NONE && P->Probe.status == WH_ABSENT) P->Probe.status = WH_UNSUPPORTED;
        return r;
    }
    if (P->Select == PS2PAD_BYD) return Ps2Byd(P, Io, Out, Ctx);
    UsbMemSet(&id, 0, sizeof(id));
    known = wh_ps2_identity(PS2PAD_AUX_PORT, &id) == WH_OK ? &id : NULL;
    if (known && Ps2LifebookListed(known)) {
#if PS2_FAM_LIFEBOOK
        r = Ps2Lifebook(P, Io, Out, Ctx, known);
#endif
        if (r == PS2PAD_NONE && P->Probe.status == WH_ABSENT) P->Probe.status = WH_UNSUPPORTED;
        return r;
    }
#if PS2_FAM_VMMOUSE
    if (r == PS2PAD_NONE && P->Probe.status == WH_ABSENT)
        r = Ps2Vmmouse(P, Io, Out, Ctx, known);
#endif
    (void)Io; (void)Out; (void)Ctx;
    return r;
}

#if PS2_FAM_CYPRESS || PS2_FAM_SENTELIC
/* Record 0027 section 3.2 after Synaptics: whether the next probe runs.
   DOS and 9x keep their reset between probes. */
static int PadProbeNext(PS2PAD *P, const PS2PAD_IO *Io)
{
    if (P->Probe.status != WH_ABSENT) return 0;
#ifdef PS2_DOS9X
    if (!Ps2Cmd(Io, 0xF6)) {
        P->Probe.status = WH_IO;
        return 0;
    }
#else
    if (P->Probe.reset_failed || P->Probe.route_uncertain) return 0;
#endif
    (void)Io;
    return 1;
}
#endif

/* Record 0027 section 3.2, after Set Defaults: Sentelic last. */
static int PadProbeLast(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx, int r)
{
#if PS2_FAM_SENTELIC
    if (r == PS2PAD_NONE && PadProbeNext(P, Io)) {
#ifndef PS2_DOS9X
        if (!Ps2Cmd(Io, 0xF6)) P->Probe.status = WH_IO;
        else
#endif
        r = Ps2Sentelic(P, Io, Out, Ctx);
    }
#endif
    (void)P; (void)Io; (void)Out; (void)Ctx;
    return r;
}

static int PadDetect(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx, wh_u8 synchronized)
{
    int r;
    PS2_ABS_OUT absOut = P->OutAbs;
    void *absCtx = P->OutAbsCtx;
    UCHAR gate = P->Gate;
    UCHAR select = P->Select;
#ifndef PS2_DOS9X
    UCHAR noScroll = P->StickNoScroll;
#endif

#ifdef PS2_DOS9X
    Ps2DosReleaseEngine(P);
#endif
    Ps2PadStop(P);                      /* the probe that follows starts from off */
    UsbMemSet(P, 0, sizeof(*P));
    P->OutAbs = absOut;
    P->OutAbsCtx = absCtx;
    P->Gate = gate;
    P->Select = select;
#ifndef PS2_DOS9X
    P->StickNoScroll = noScroll;
#endif
    P->Probe.status = WH_ABSENT;
    P->Probe.synchronized = synchronized;
    r = PadProbeFirst(P, Io, Out, Ctx);
    gate = P->Gate;                                     /* asked there at the latest */
    if (r == PS2PAD_NONE && P->Probe.status == WH_ABSENT)
        r = Ps2Synaptics(P, Io, Out, Ctx);
#if PS2_FAM_CYPRESS
    if (r == PS2PAD_NONE && PadProbeNext(P, Io)) r = Ps2Cypress(P, Io, Out, Ctx);
#endif
#ifdef PS2_DOS9X
    if (r == PS2PAD_NONE && P->Probe.status == WH_ABSENT) {
        if (Ps2Cmd(Io, 0xF6)) r = Ps2Elantech(P, Io, Out, Ctx);
        else P->Probe.status = WH_IO;
    }
    if (r == PS2PAD_NONE && P->Probe.status == WH_ABSENT) {
        if (Ps2Cmd(Io, 0xF6)) r = Ps2Alps(P, Io, Out, Ctx);
        else P->Probe.status = WH_IO;
    }
    r = PadProbeLast(P, Io, Out, Ctx, r);
    P->Proto = (UCHAR)r;
    if (r != PS2PAD_SYNAPTICS && r != PS2PAD_ELANTECH) P->CompanionAddress = 0;
#else
    if (r == PS2PAD_NONE && P->Probe.status == WH_ABSENT && !P->Probe.reset_failed) {
        r = Ps2Alps(P, Io, Out, Ctx);
    }
    if (r == PS2PAD_NONE && P->Probe.status == WH_ABSENT && !P->Probe.reset_failed && !P->Probe.route_uncertain) {
        r = Ps2Elantech(P, Io, Out, Ctx);
    }
    r = PadProbeLast(P, Io, Out, Ctx, r);
    if (r == PS2PAD_NONE) {
        char name[sizeof(P->Name)], info[sizeof(P->Info)];
        PS2PAD_PROBE probe = P->Probe;
        UsbMemCpy(name, P->Name, sizeof(name));
        UsbMemCpy(info, P->Info, sizeof(info));
        UsbMemSet(P, 0, sizeof(*P));
        UsbMemCpy(P->Name, name, sizeof(name));        /* "ALPS" etc.: a pad left in relative mode */
        UsbMemCpy(P->Info, info, sizeof(info));
        P->Probe = probe;
        P->OutAbs = absOut;
        P->OutAbsCtx = absCtx;
        P->Gate = gate;
        P->Select = select;
        P->StickNoScroll = noScroll;
    }
#endif
    if (r != PS2PAD_NONE) P->Probe.status = WH_OK;
    return r;
}

int Ps2PadDetect(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    return PadDetect(P, Io, Out, Ctx, 0);
}

#ifndef PS2_DOS9X
int Ps2PadDetectSynchronized(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    return PadDetect(P, Io, Out, Ctx, 1);
}
#endif

wh_s32 wh_diag(const PS2PAD *pad, wh_u16 event_id,
                        wh_diag_sink publish, void *host)
{
    if (!publish) return WH_NO_TARGET;
    switch (event_id) {
    case WH_PS2_DIAG_PROBE:
        return publish(host, event_id, pad->Probe.status, 0);
    case WH_PS2_DIAG_WIRE_FRAMES:
        return publish(host, event_id, WH_OK, pad->WirePackets);
    case WH_PS2_DIAG_WIRE_ERRORS:
        return publish(host, event_id, WH_OK, pad->WireErrors);
    default:
        return WH_INVALID;
    }
}

#ifndef PS2_DOS9X
#define PS2_STICK_ACTIVE_MS 300

BOOLEAN Ps2PadHasStick(const PS2PAD *P)
{
    if (P->Proto == PS2PAD_NONE || !P->Stick) return FALSE;
    /* ALPS DualPoint and the Elantech trackpoint bit name the stick; a
       Synaptics pass-through port needs its guest (record 0013, s14.3). */
    return (BOOLEAN)(P->Proto != PS2PAD_SYNAPTICS || P->StickGuest);
}

#define PS2_STICK_AHEAD_MS 1000

BOOLEAN Ps2StickTouching(PS2PAD *P, ULONG Now)
{
    /* The reader may sample the clock before a newer frame lands. */
    if (!P->StickSeen) return FALSE;
    if (Now - P->StickFrameMs < PS2_STICK_ACTIVE_MS ||
        P->StickFrameMs - Now < PS2_STICK_AHEAD_MS)
        return TRUE;
    P->StickSeen = 0;
    return FALSE;
}

void Ps2PadStarted(PS2PAD *P, const PS2PAD_IO *Io)
{
    P->StickGuest = P->StickSeen = 0;
    P->StickEpoch = 0;
    if (P->Proto == PS2PAD_SYNAPTICS && P->Stick) {
        if (!Ps2Sliced(Io, 0xF4) || !Ps2Arg(Io, 0xF3, 0x28)) {
            Ps2SynGuestResult(P, WH_NACK);
        } else {
            /* The enabled pad delivers the wrapped reply through its normal input path. */
            P->GuestEnableSince = Ps2ProbeTimeMs();
            P->GuestEnableStatus = WH_PENDING;
        }
    }
}

BOOLEAN Ps2PadEvent(UCHAR *Prev, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel,
                    SHORT Pan, USB_MOUSE_EVENT *E)
{
    return Ps2MouseEvent(Prev, Buttons, Dx, Dy, Wheel, Pan, E);
}
#endif
