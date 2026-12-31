/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Use the NT mock transport for additional ALPS decision fixtures. */
#define main baseline_main
#include "../nt/test/tps2pad.c"
#undef main
#include "ps2priv.h"
#include "mouse.h"

static void parity_model_exclusions(void)
{
    static const ULONG excluded[] = {0x33020A, 0x730014};
    unsigned int i;

    for (i = 0; i < sizeof(excluded) / sizeof(excluded[0]); i++) {
        V2E7 = excluded[i];
        V2Ec[0] = 0x88; V2Ec[1] = 0x07; V2Ec[2] = 0x90;
        V2Fail = V2InitAt = -1;
        V2Exits = 0;
        chk(Detect(M_ALPS2) == PS2PAD_ALPS && Pad.Ver == (i == 0 ? 1 : 6) &&
            Pad.Probe.identity == excluded[i],
            "D-PS-28 known model bypasses matching Pinnacle heuristic");
    }
    /* v9 is the generation that no build decodes */
    V2E7 = 0x7303C8;
    V2Ec[0] = V2Ec[1] = V2Ec[2] = 0;
    V2InitAt = -1;
    V2Exits = 0;
    chk(Detect(M_ALPS2) == PS2PAD_NONE && strstr(Pad.Info, "protocol not supported") != NULL &&
        !strcmp(Pad.Name, "ALPS v9"), "D-PS-28 NT refuses v9 by name");
    chk(Pad.Probe.family == PS2PAD_ALPS && Pad.Probe.identity == 0x7303C8 &&
        Pad.Probe.version == 9 && Pad.Ver == 0 &&
        Pad.Probe.status == WH_UNSUPPORTED && Pad.WirePackets == 0,
        "D-PS-56 preserve typed refusal through failed-probe cleanup");
}

static BOOLEAN reject_mode_exit(void *ctx, UCHAR byte)
{
    int reject = CmdMode && byte == 0xEA;
    BOOLEAN ack = SendAck(ctx, byte);

    return (BOOLEAN)(ack && !reject);
}

static void checked_exit(void)
{
    V7Stick = 0;
    V7ClickPad = 1;
    Io.Send = reject_mode_exit;
    chk(Detect(M_ALPS) == PS2PAD_NONE && !CmdMode && !Pad.Proto,
        "D-PS-31 command-mode EA requires an ACK");
    Io.Send = SendAck;
}

static UCHAR later_ec[3];
static ULONG later_e7;
static UCHAR dolphin_axes;
static unsigned later_wire_registers;

static BOOLEAN later_send(void *ctx, UCHAR byte)
{
    int command_mode = CmdMode;
    BOOLEAN ack = SendAck(ctx, byte);

    if (!ack || byte != 0xE9) return ack;
    if (command_mode && AddrNib == 4) {
        if (Addr == 0x0144) later_wire_registers |= 1;
        if (Addr == 0xC2D9) later_wire_registers |= 2;
        if (Addr == 0xC2C8) later_wire_registers |= 4;
    }
    if (command_mode && later_e7 == 0x730350 && H(1) == 0x0A && H(2) == 0xF3 &&
        H(3) == 0x0A && H(4) == 0xF3) {
        Qh = Qt = 0;
        Put(0); Put(0); Put(dolphin_axes);
    }
    if (command_mode) return ack;
    if (H(1) == 0xE7 && H(2) == 0xE7 && H(3) == 0xE7) {
        Qh = Qt = 0;
        Put((UCHAR)(later_e7 >> 16)); Put((UCHAR)(later_e7 >> 8)); Put((UCHAR)later_e7);
    }
    if (H(1) == 0xEC && H(2) == 0xEC && H(3) == 0xEC) {
        Qh = Qt = 0;
        Put(later_ec[0]); Put(later_ec[1]); Put(later_ec[2]);
    }
    return ack;
}

static unsigned identity_resets;
static BOOLEAN changed_identity(void *ctx, UCHAR byte)
{
    if (byte == 0xFF) {
        ++identity_resets;
        if (later_ec[1] == 0x07) later_ec[1] = 0x08;
    }
    return later_send(ctx, byte);
}

static void alps_identity_confirmation(void)
{
    later_e7 = 0x73030A;
    later_ec[0] = 0x88; later_ec[1] = 0x07; later_ec[2] = 0x90;
    V7Stick = V7ClickPad = 0;
    identity_resets = 0;
    later_wire_registers = 0;
    Io.Send = changed_identity;
    chk(Detect(M_ALPS) == PS2PAD_NONE && identity_resets == 1 &&
        !later_wire_registers && !CmdMode,
        "D-PS-29 stable E7 cannot confirm a changed EC identity");

    later_e7 = 0x123456;
    later_ec[0] = later_ec[1] = later_ec[2] = 0;
    identity_resets = 0;
    chk(Detect(M_ALPS) == PS2PAD_NONE && !identity_resets && !CmdMode,
        "D-PS-29 unclassified complete reports skip the confirmation reset");
    Io.Send = SendAck;
}

static void v3_register_maps(void)
{
    later_e7 = 0x73030A;
    later_ec[0] = 0x88; later_ec[1] = 0x07; later_ec[2] = 0x90;
    V7Stick = V7ClickPad = 0;
    Io.Send = later_send;
    chk(Detect(M_ALPS) == PS2PAD_ALPS && Pad.Ver == 3 &&
        Pad.Byte0 == 0x8F && Pad.Mask0 == 0x8F &&
        Pad.MaxX == 2000 && Pad.MaxY == 1400 && Pad.XBits == 15 && Pad.YBits == 11 &&
        (later_wire_registers & 1) && Regs[0x04] == 0x06 && Regs[0x06] == 1 && Regs[0x07] == 1 &&
        Regs[0x144] == 4 && Regs[0x159] == 3 && Regs[0x162] == 4 && Regs[0x163] == 3,
        "D-PS-32 Pinnacle geometry and registers");

    later_ec[1] = 0x08;
    V7Stick = 1;
    chk(Detect(M_ALPS) == PS2PAD_ALPS && Pad.Ver == 0x31 && Pad.Stick &&
        Pad.Byte0 == 0x8F && Pad.Mask0 == 0x8F &&
        Pad.MaxX == 2000 && Pad.MaxY == 1400 && Pad.XBits == 16 && Pad.YBits == 12 &&
        (later_wire_registers & 6) == 6 && Regs[0x2C4] == 2 && Regs[0x2C9] == 0x64 && Regs[0x2C8] == 0x82,
        "D-PS-32 Rushmore geometry, registers and stick routing");
    Io.Send = SendAck;
}

/* The optional v3 stick register read: 1 refused, 2 answered for another
   register, 3 cut short after its ACK. */
static int stick_read_case, stick_read_seen;
static BOOLEAN stick_read_send(void *ctx, UCHAR byte)
{
    int target = CmdMode && byte == 0xE9 && AddrNib == 4 && !stick_read_seen &&
                 Addr == (later_ec[1] == 0x08 ? 0xC2C8 : 0x0008);
    BOOLEAN ack;

    if (target) stick_read_seen = 1;
    if (target && stick_read_case == 1) return FALSE;
    ack = later_send(ctx, byte);
    if (target && ack) {
        Qh = Qt = 0;
        if (stick_read_case == 2) {
            Put(0x01); Put(0x23); Put(0x80);
        } else {
            Put((UCHAR)(Addr >> 8));
        }
    }
    return ack;
}

static void v3_optional_stick_read(void)
{
    unsigned family;

    later_e7 = 0x73030A;
    later_ec[0] = 0x88; later_ec[2] = 0x90;
    V7Stick = 1;
    V7ClickPad = 0;
    Io.Send = stick_read_send;
    for (family = 0; family < 2; family++) {
        later_ec[1] = (UCHAR)(family ? 0x08 : 0x07);
        for (stick_read_case = 1; stick_read_case <= 2; stick_read_case++) {
            stick_read_seen = 0;
            chk(Detect(M_ALPS) == PS2PAD_ALPS && stick_read_seen &&
                Pad.Ver == (family ? 0x31 : 3) && !Pad.Stick && !CmdMode &&
                !Pad.Probe.reply_missing && !Pad.Probe.route_uncertain,
                stick_read_case == 1 ?
                "D-PS-32 a refused stick read with a clean exit keeps the v3 pad" :
                "D-PS-32 an invalid stick register reply with a clean exit keeps the v3 pad");
        }
        stick_read_case = 3;
        stick_read_seen = 0;
        chk(Detect(M_ALPS) == PS2PAD_NONE && stick_read_seen && CmdMode &&
            Pad.Probe.reply_missing == 2 && Pad.Probe.route_uncertain &&
            Pad.Probe.status == WH_PENDING,
            "D-PS-32 stick read debt keeps the v3 pad out and defers the exit");
        wh_ps2_settle_status(&Io, &Pad.Probe.reply_missing);
        chk(Ps2Cmd(&Io, 0xEA) && !CmdMode, "D-PS-32 owner exits after the stick read debt expires");
    }
    stick_read_case = 0;
    Io.Send = SendAck;
}

static BOOLEAN drop_ec_reply(void *ctx, UCHAR byte)
{
    BOOLEAN ack = SendAck(ctx, byte);

    if (ack && byte == 0xE9 && H(1) == 0xEC && H(2) == 0xEC && H(3) == 0xEC)
        Qh = Qt;
    return ack;
}

static int lost_enable_exit;
static BOOLEAN drop_stick_enable_exit(void *ctx, UCHAR byte)
{
    int lose = byte == 0xEA && CmdMode && (Regs[0x2C8] & 1) && !lost_enable_exit;
    BOOLEAN ack = later_send(ctx, byte);

    if (lose) {
        lost_enable_exit = 1;
        return FALSE;
    }
    return ack;
}

static void regression_partial_mode_entry(void)
{
    Io.Send = drop_ec_reply;
    Detect(M_ALPS);
    chk(CmdMode && Pad.Probe.reply_missing == 3 && Pad.Probe.status == WH_PENDING &&
        Pad.Probe.family == PS2PAD_ALPS && Pad.Probe.identity == 0x73030A,
        "D-PS-31 E9 timeout defers exit and retains the E7 identity");
    wh_ps2_settle_status(&Io, &Pad.Probe.reply_missing);
    chk(Ps2Cmd(&Io, 0xEA) && !CmdMode, "D-PS-31 owner can exit after status expiry");

    later_e7 = 0x73030A;
    later_ec[0] = 0x88; later_ec[1] = 0x08; later_ec[2] = 0x90;
    V7Stick = 1;
    V7ClickPad = 0;
    lost_enable_exit = 0;
    Io.Send = drop_stick_enable_exit;
    chk(Detect(M_ALPS) == PS2PAD_ALPS && lost_enable_exit && !Pad.Stick &&
        !(Regs[0x2C8] & 1) && !CmdMode,
        "D-PS-32 lost enable exit ACK requires verified guest deselection");
    Io.Send = SendAck;
}

static void dolphin_geometry(void)
{
    later_e7 = 0x730350;
    later_ec[0] = 0x73; later_ec[1] = 0x01; later_ec[2] = 0;
    V7Stick = V7ClickPad = 0;
    Io.Send = later_send;
    dolphin_axes = 0x54;
    chk(Detect(M_ALPS) == PS2PAD_ALPS && Pad.Ver == 5 &&
        Pad.Byte0 == 0xC8 && Pad.Mask0 == 0xD8 &&
        Pad.XBits == 12 && Pad.YBits == 6 && Pad.MaxX == 704 && Pad.MaxY == 320 &&
        H(0) == 0x28 && H(2) == 0x64 && !CmdMode,
        "D-PS-33 Dolphin report geometry and sample rates");

    dolphin_axes = 0x04;
    chk(Detect(M_ALPS) == PS2PAD_NONE && !Pad.Proto && !CmdMode && H(0) == 0xEA,
        "D-PS-33 Dolphin zero range stays relative");
    Io.Send = SendAck;
}

static void external_middle(void)
{
    static const UCHAR down[] = {0x0C, 0, 0};
    static const UCHAR move[] = {0x0C, 5, 24};
    static const UCHAR up[] = {0x08, 0, 0};

    chk(DetectV2(0x73020A, -1) == PS2PAD_ALPS && !Pad.Stick,
        "D-PS-36 non-DualPoint probe");
    Btn = 0;
    Clear();
    Feed(down, sizeof(down));
    chk(Btn == 4 && NClicks == 1 && !Pad.StickMid, "D-PS-36 external middle down");
    Feed(move, sizeof(move));
    chk(Btn == 4 && SumX == 5 && SumY == -24 && !SumW, "D-PS-36 motion with middle held");
    Feed(up, sizeof(up));
    chk(!Btn && NClicks == 2, "D-PS-36 external middle releases");
}

static void alps_deadlines(void)
{
    static const UCHAR held[] = {0xCF, 0, 0, 0x0F, 0, 0};
    static const UCHAR overflow[] = {0xCF, 0, 0, 0xCF, 5, 4, 0, 0, 0};
    ULONG packets, errors;
    unsigned int i;

    chk(DetectV2(0x620214, -1) == PS2PAD_ALPS, "D-PS-37 interleave probe");
    for (i = 0; i < sizeof(held); i++) Ps2PadByte(&Pad, held[i]);
    Now += 20;
    Ps2PadByte(&Pad, 1);
    chk(Pad.Count == 0 && Pad.Packets == 1,
        "D-PS-37 byte at deadline sees the already expired candidate");

    Clear();
    packets = Pad.WirePackets;
    errors = Pad.WireErrors;
    for (i = 0; i < sizeof(overflow); i++) Ps2PadByte(&Pad, overflow[i]);
    chk(Pad.Count == 0 && Pad.Packets == 2 && Pad.WirePackets == packets + 1 &&
        Pad.WireErrors == errors + 1 && !SumX && !SumY,
        "D-PS-37 reject embedded overflow but decode the remaining pad frame");

    Ps2PadByte(&Pad, 0xCF);
    Ps2PadByte(&Pad, 5);
    Now += 41;
    Ps2PadByte(&Pad, 0xCF);
    chk(Pad.Count == 1 && Pad.Pkt[0] == 0xCF, "D-PS-37 gap drops the partial frame");
}

static void parity_stick_middle_policy(void)
{
    chk(DetectV2(0x6303C8, -1) == PS2PAD_ALPS && Pad.Stick, "D-PS-40 NT DualPoint probe");
    Btn = 0;
    Clear();
    Alps2(0xF8, 1, 7, 127, 4, 0);
    Alps2(0xF8, 0, 0, 0, 0, 0);
    chk(NClicks == 2 && Clicks[0] == 4 && Clicks[1] == 0 && !SumW && !SumX && !SumY,
        "D-PS-40 NT sub-detent motion preserves click");
    Clear();
    Alps2(0xF8, 0, 12, 127, 4, 0);
    Alps2(0xF8, 0, 0, 0, 0, 0);
    chk(SumW == 1 && !NClicks && !Btn, "D-PS-40 NT twelve-count detent");
}

static BOOLEAN bad_reset(void *ctx, UCHAR byte)
{
    BOOLEAN ack = SendAck(ctx, byte);

    if (byte == 0xFF && ack) {
        Qh = Qt = 0;
        Put(0xFC);
        Put(0xAA);
        Put(0);
    }
    return ack;
}

static void reset_failure_stops_probing(void)
{
    Io.Send = bad_reset;
    chk(Detect(M_ALPS2) == PS2PAD_NONE && Pad.Probe.family == PS2PAD_ALPS &&
        Pad.Probe.status == WH_INVALID && Pad.Probe.reset_failed &&
        H(0) == 0xFF && Qh == Qt,
        "D-PS-41 no further protocol commands on failed reset");
    Io.Send = SendAck;
}

static void parity_syn_pressure_endpoints(void)
{
    Detect(M_SYN);
    Syn(2600, 3000, 30, 4, 0);
    chk(!Pad.Touching, "D-PS-14 NT pressure 30 cannot start");
    Syn(2600, 3000, 31, 4, 0);
    chk(Pad.Touching, "D-PS-14 NT pressure 31 starts");
    Syn(2600, 3000, 25, 4, 0);
    chk(Pad.Touching, "D-PS-14 NT pressure 25 holds");
    Syn(2600, 3000, 24, 4, 0);
    chk(!Pad.Touching, "D-PS-14 NT pressure 24 lifts");
}

static void regression_bare_stick_breaks_profile(void)
{
    static const UCHAR head[] = {0x9F, 0x12, 0x16, 0, 0x63, 60};
    static const UCHAR stick[] = {0x08, 4, 0};
    static const UCHAR bitmap[] = {0xEF, 0x08, 0x11, 0, 0, 1};

    PacketPad(PS2PAD_ALPS, 3, 1400, 1000);
    Pad.Byte0 = Pad.Mask0 = 0x8F;
    Pad.XBits = 15;
    Pad.YBits = 11;
    Feed(head, sizeof(head));
    chk(Pad.MultiPacket != 0, "D-PS-38 position head is pending");
    Feed(stick, sizeof(stick));
    chk(!Pad.MultiPacket, "D-PS-38 bare stick invalidates pending head");
    Feed(bitmap, sizeof(bitmap));
    chk(!Pad.Packets, "D-PS-38 bitmap after bare stick is orphaned");
}

static void parity_nt_engine_geometry(void)
{
    PTP_TOUCH contact = {0, 1000, 1000};

    memset(&Pad, 0, sizeof(Pad));
    Pad.Proto = PS2PAD_ELANTECH;
    Pad.MaxX = 3100; Pad.MaxY = 1920; Pad.XRes = 62; Pad.YRes = 48;
    Ps2PadStart(&Pad, 0, Out, NULL);
    chk(Pad.Ptp.WidthMm10 == 1000 && Pad.Ptp.HeightMm10 == 600,
        "D-PS-22 NT binding preserves fixed engine geometry with measured resolution");
    Clear();
    Btn = 0;
    Ps2EngineFrame(&Pad, &contact, 1, 1);
    contact.X += 310;
    Now += 10;
    Ps2EngineFrame(&Pad, &contact, 1, 1);
    chk(SumX > 0 && !SumY && Btn == 1 && NClicks == 1,
        "D-PS-22 NT engine delivers relative motion and physical buttons");
}

static BOOLEAN old_syn_model(void *ctx, UCHAR byte)
{
    BOOLEAN ack = SendAck(ctx, byte);

    if (ack && byte == 0xE9 && H(1) == 3 && H(2) == 0xE8 && H(9) == 0xE6) {
        Qh = Qt = 0;
        Put(0); Put(0); Put(0);
    }
    return ack;
}

/* A pad with the older format is native now; one that refuses its mode
   command is still recognized and still ends the probes. */
static BOOLEAN old_syn_refused(void *ctx, UCHAR byte)
{
    BOOLEAN ack = old_syn_model(ctx, byte);

    if (byte == 0x14 && H(1) == 0xF3) {
        Qh = Qt = 0;
        return FALSE;
    }
    return ack;
}

static unsigned synchronized_metadata_queries, synchronized_refuse;

static BOOLEAN reject_metadata(void *ctx, UCHAR byte)
{
    BOOLEAN ack = SendAck(ctx, byte);
    int syn = Kind == M_SYN && H(9) == 0xE6 && H(8) == 0xE8 &&
              H(7) == 0 && H(6) == 0xE8 && H(5) == 0 &&
              H(4) == 0xE8 && H(3) == 2 && H(2) == 0xE8 && H(1) == 0;
    int elan = Kind == M_ELAN && H(2) == 0xF8 && H(1) == 4;

    if (byte != 0xE9 || (!syn && !elan)) return ack;
    synchronized_metadata_queries++;
    Qh = Qt = 0;
    if (synchronized_refuse) return FALSE;
    Put(0x42);
    return ack;
}

static void nt_synchronized_metadata(void)
{
    unsigned kind;

    for (synchronized_refuse = 0; synchronized_refuse <= 1; synchronized_refuse++) {
        for (kind = M_SYN; kind <= M_ELAN; kind++) {
            Kind = kind;
            NHist = Qh = Qt = CmdMode = ArgFor = 0;
            synchronized_metadata_queries = 0;
            Io.Send = reject_metadata;
            chk(Ps2PadDetectSynchronized(&Pad, &Io, Out, NULL) ==
                (kind == M_SYN ? PS2PAD_SYNAPTICS : PS2PAD_ELANTECH) &&
                !synchronized_metadata_queries,
                "D-PS-22 synchronized probe omits optional resolution transactions");
        }
    }
    Io.Send = SendAck;
}

static void nt_elan_probe_metadata(void)
{
    chk(Detect(M_ELAN) == PS2PAD_ELANTECH && Pad.XRes == 31 &&
        Pad.YRes == 32 && Pad.CompanionAddress == 0x15,
        "D-PS-22 NT v4 probe reports resolution and companion evidence");
}

static void parity_nt_no_competing_probe(void)
{
    Io.Send = old_syn_refused;
    chk(Detect(M_SYN) == PS2PAD_NONE && Pad.Probe.family == PS2PAD_SYNAPTICS &&
        Pad.Probe.status == WH_IO && H(0) == 0x14,
        "D-PS-03 NT preserves the recognized refusal without another family probe");
    Io.Send = SendAck;
}

static unsigned competing_defaults, short_confirmation;

static BOOLEAN competing_syn(void *ctx, UCHAR byte)
{
    BOOLEAN ack = SendAck(ctx, byte);

    if (byte == 0xF6) competing_defaults++;
    if (ack && byte == 0xE9 && H(9) == 0xE6 && H(1) == 0 && H(3) == 0 &&
        H(5) == 0 && H(7) == 0) {
        Qh = Qt = 0;
        Put(0x01);
        if (!short_confirmation) { Put(0x48); Put(0x18); }
    }
    return ack;
}

static BOOLEAN competing_alps(void *ctx, UCHAR byte)
{
    if (byte == 0xF6) competing_defaults++;
    return changed_identity(ctx, byte);
}

static void typed_family_confirmation(void)
{
    Io.Send = competing_syn;
    for (short_confirmation = 0; short_confirmation <= 1; ++short_confirmation) {
        competing_defaults = 0;
        chk(Detect(M_SYN) == PS2PAD_NONE && !competing_defaults &&
            Pad.Probe.family == PS2PAD_SYNAPTICS &&
            Pad.Probe.status == (short_confirmation ? WH_PENDING : WH_IO),
            "D-PS-03 NT Synaptics short or changed confirmation stops family trials");
    }
    later_e7 = 0x73030A;
    later_ec[0] = 0x88; later_ec[1] = 0x07; later_ec[2] = 0x90;
    identity_resets = competing_defaults = 0;
    Io.Send = competing_alps;
    chk(Detect(M_ALPS) == PS2PAD_NONE && identity_resets == 1 && competing_defaults == 1 &&
        Pad.Probe.family == PS2PAD_ALPS && Pad.Probe.status == WH_IO,
        "D-PS-03 NT changed ALPS confirmation stops family trials");
    later_e7 = 0x123456;
    later_ec[0] = later_ec[1] = later_ec[2] = 0;
    identity_resets = competing_defaults = 0;
    /* Record 0027: Sentelic comes last, after Set Defaults of its own. */
    chk(Detect(M_ALPS) == PS2PAD_NONE && !identity_resets && competing_defaults == 2 + PS2_FAM_SENTELIC,
        "D-PS-03 NT unclassified ALPS knock permits an ELAN trial");
    Io.Send = SendAck;
}

static void parity_nt_syn_mode(void)
{
    chk(Detect(M_SYN) == PS2PAD_SYNAPTICS && (Pad.SynMode & 0x04),
        "D-PS-09 NT disables hardware gesture generation");
}

static BOOLEAN reject_guest_rate(void *ctx, UCHAR byte)
{
    if (byte == 0x28 && H(0) == 0xF3) return FALSE;
    return SendAck(ctx, byte);
}

static void parity_nt_guest_enable(void)
{
    chk(Detect(M_SYN) == PS2PAD_SYNAPTICS && Pad.Stick, "D-PS-11 NT pass-through probe");
    Io.Send = reject_guest_rate;
    Ps2PadStarted(&Pad, &Io);
    chk(Pad.Proto == PS2PAD_SYNAPTICS && strstr(Pad.Info, "pass-through port does not answer"),
        "D-PS-11 NT reports a failed wrapped F4 while keeping the pad");
    Io.Send = SendAck;
}

static void nt_guest_reply(void)
{
    static const UCHAR rejected[] = {0x84, 0xFC, 0, 0xC4, 0, 0};
    static const UCHAR accepted[] = {0x84, 0xFA, 0, 0xC4, 0, 0};
    static const UCHAR moved[] = {0x84, 0x08, 0, 0xC4, 3, 2};
    unsigned i;

    chk(Detect(M_SYN) == PS2PAD_SYNAPTICS, "D-PS-11 NT guest fixture attached");
    Ps2PadStarted(&Pad, &Io);
    for (i = 0; i < sizeof(rejected); ++i) Ps2PadByteAt(&Pad, rejected[i], Now);
    chk(strstr(Pad.Info, "port does not answer") != NULL && Pad.Proto == PS2PAD_SYNAPTICS,
        "D-PS-11 NT wrapped FC fails guest enable without stopping native reporting");

    chk(Detect(M_SYN) == PS2PAD_SYNAPTICS, "D-PS-11 NT guest timeout fixture attached");
    Ps2PadStarted(&Pad, &Io);
    Ps2PadTickAt(&Pad, Now + 51);
    chk(strstr(Pad.Info, "port does not answer") != NULL && Pad.Proto == PS2PAD_SYNAPTICS,
        "D-PS-11 NT missing wrapped reply times out from the tick");
    chk(!Ps2PadHasStick(&Pad), "D-PS-11 NT a silent guest that never told its kind is no stick");

    chk(Detect(M_SYN) == PS2PAD_SYNAPTICS, "D-PS-11 NT named guest fixture attached");
    Pad.GuestNamed = 1;
    Ps2PadStarted(&Pad, &Io);
    chk(!Ps2PadHasStick(&Pad), "D-PS-11 NT a named guest waits for its answer");
    Ps2PadTickAt(&Pad, Now + 51);
    chk(Ps2PadHasStick(&Pad) && strstr(Pad.Info, "port does not answer") == NULL,
        "D-PS-11 NT a TrackPoint that told its kind is there without the late answer");
    for (i = 0; i < sizeof(accepted); ++i) Ps2PadByteAt(&Pad, accepted[i], Now + 400);
    chk(Ps2PadHasStick(&Pad), "D-PS-11 NT the late answer changes nothing");
    for (i = 0; i < sizeof(rejected); ++i) Ps2PadByteAt(&Pad, rejected[i], Now + 500);
    chk(Ps2PadHasStick(&Pad), "D-PS-11 NT only the first word after the wait is an answer");
    Ps2PadStarted(&Pad, &Io);
    Ps2PadTickAt(&Pad, Now + 51);
    for (i = 0; i < sizeof(rejected); ++i) Ps2PadByteAt(&Pad, rejected[i], Now + 400);
    chk(!Ps2PadHasStick(&Pad), "D-PS-11 NT a TrackPoint that refuses its Enable late is no stick");
    for (i = 0; i < sizeof(moved); ++i) Ps2PadByteAt(&Pad, moved[i], Now + 5000);
    chk(Ps2PadHasStick(&Pad), "D-PS-11 NT a named TrackPoint that moves is there, whatever it said");
    Pad.GuestNamed = 0;
    Ps2PadStarted(&Pad, &Io);
    Ps2PadTickAt(&Pad, Now + 51);
    for (i = 0; i < sizeof(moved); ++i) Ps2PadByteAt(&Pad, moved[i], Now + 5000);
    chk(!Ps2PadHasStick(&Pad), "D-PS-11 NT what looks like motion makes no stick of a guest without a name");
    Pad.GuestNamed = 1;
    Ps2PadStarted(&Pad, &Io);
    for (i = 0; i < sizeof(rejected); ++i) Ps2PadByteAt(&Pad, rejected[i], Now);
    chk(!Ps2PadHasStick(&Pad), "D-PS-11 NT a TrackPoint that refuses its Enable is no stick");
    chk(Detect(M_SYN) == PS2PAD_SYNAPTICS && !Pad.GuestNamed, "D-PS-11 NT a new detection forgets the guest");

    chk(Detect(M_SYN) == PS2PAD_SYNAPTICS, "D-PS-11 NT guest ACK fixture attached");
    Ps2PadStarted(&Pad, &Io);
    for (i = 0; i < sizeof(accepted); ++i) Ps2PadByteAt(&Pad, accepted[i], Now);
    Ps2PadTickAt(&Pad, Now + 51);
    chk(strstr(Pad.Info, "port does not answer") == NULL,
        "D-PS-11 NT wrapped ACK completes guest enable before timeout");
}

static void parity_nt_alps_reidentify(void)
{
    chk(DetectV2(0x73020A, -1) == PS2PAD_ALPS && V2Exits == 2,
        "D-PS-29 NT exits two ALPS identification rounds");
}

static void elan_input_loss(void)
{
    static const UCHAR head[] = {0x84, 3, 0x34, 0x02, 2, 0x56};
    static const UCHAR tail[] = {0x8C, 6, 0x78, 0x0C, 4, 0x9A};
    unsigned i;

    PacketPad(PS2PAD_ELANTECH, 3, 2000, 2000);
    for (i = 0; i < sizeof(head); ++i) Ps2PadByteAt(&Pad, head[i], 100);
    chk(Pad.ElanHeadPending, "D-PS-25 v3 head is waiting across the overflow");
    Ps2PadByteAt(&Pad, tail[0], 101);
    Ps2PadInputLost(&Pad, 2);
    chk(!Pad.Count && !Pad.ElanHeadPending && Pad.WireErrors == 2 && !Pad.Packets,
        "D-PS-25 overflow counts the lost bytes and invalidates partial framing");
    for (i = 0; i < sizeof(tail); ++i) Ps2PadByteAt(&Pad, tail[i], 102);
    chk(!Pad.Packets, "D-PS-25 continuous timestamps cannot pair across an overflow");
}

static void elan_partial_head_gap(void)
{
    static const UCHAR head[] = {0x84, 3, 0x34, 0x02, 2, 0x56};
    static const UCHAR tail[] = {0x8C, 6, 0x78, 0x0C, 4, 0x9A};
    unsigned i;

    PacketPad(PS2PAD_ELANTECH, 3, 2000, 2000);
    for (i = 0; i < sizeof(head); ++i)
        Ps2PadByteAt(&Pad, head[i], i < 3 ? 50 : 91);
    for (i = 0; i < sizeof(tail); ++i)
        Ps2PadByteAt(&Pad, tail[i], 92);
    chk(!Pad.Packets && Pad.WireErrors, "D-PS-25 NT partial head expires at the wire gap");
}

enum status_case { SYN_KNOCK, SYN_RESOLUTION, ALPS_E7, ALPS_EC, ELAN_RESOLUTION };
static enum status_case short_status;
static unsigned short_prefix, short_reads, short_tail, short_seen, short_early;
/* Reads after the prefix that find no byte before the tail arrives. */
static unsigned short_misses = 1;
static int short_refuse;

static BOOLEAN short_status_send(void *ctx, UCHAR byte)
{
    unsigned i;
    int target;
    BOOLEAN ack;

    if (short_tail) {
        short_early++;
        return FALSE;
    }
    ack = SendAck(ctx, byte);
    if (!ack || byte != 0xE9 || short_seen) return ack;
    switch (short_status) {
    case SYN_KNOCK: target = H(8) == 0xE8 && H(9) < 0; break;
    case SYN_RESOLUTION: target = H(9) == 0xE6 && H(3) == 2 && H(1) == 0 &&
                                  H(5) == 0 && H(7) == 0; break;
    case ALPS_E7: target = H(1) == 0xE7 && H(2) == 0xE7 && H(3) == 0xE7; break;
    case ALPS_EC: target = H(1) == 0xEC && H(2) == 0xEC && H(3) == 0xEC; break;
    default: target = H(1) == 4 && H(2) == 0xF8; break;
    }
    if (!target) return ack;
    short_seen = 1;
    if (short_refuse) {
        Qh = Qt;
        return FALSE;
    }
    short_tail = 3 - short_prefix;
    for (i = short_prefix; i < 3; i++)
        Q[(Qh + i) % sizeof(Q)] = i == 1 ? 0xFA : 0xFC;
    return TRUE;
}

static int short_status_read(void *ctx, ULONG ms)
{
    if (short_tail && short_reads++ >= short_prefix) {
        if (short_reads <= short_prefix + short_misses) return -1;
        short_tail--;
    }
    return Read(ctx, ms);
}

static void short_status_recovery(void)
{
    unsigned s, sync;

    Io.Send = short_status_send;
    Io.Read = short_status_read;
    for (s = SYN_KNOCK; s <= ELAN_RESOLUTION; s++) {
        short_status = (enum status_case)s;
        for (sync = 0; sync <= 1; sync++) {
            if (sync && (short_status == SYN_RESOLUTION || short_status == ELAN_RESOLUTION)) continue;
            for (short_prefix = 1; short_prefix <= 2; short_prefix++) {
                int result;

                Kind = s < ALPS_E7 ? M_SYN : s == ELAN_RESOLUTION ? M_ELAN : M_ALPS;
                if (s == ELAN_RESOLUTION) {
                    /* The optional query's tail arrives within the settle
                       interval: native setup continues. */
                    NHist = Qh = Qt = CmdMode = ArgFor = 0;
                    short_reads = short_tail = short_seen = short_early = 0;
                    result = Ps2PadDetect(&Pad, &Io, Out, NULL);
                    chk(result == PS2PAD_ELANTECH && short_seen == 1 && !short_early &&
                        !short_tail && !Pad.Probe.reply_missing &&
                        !Pad.Probe.route_uncertain && Pad.Probe.status != WH_PENDING &&
                        Ps2Cmd(&Io, 0xF4) && Qh == Qt,
                        "D-PS-22 NT late optional ELAN tail completes before the next command");
                    Clear();
                    ElanStatus(1, 0);
                    ElanHead(0, 1000, 800, 0);
                    chk(Contact(0, 1000, 800), "D-PS-22 NT native motion follows the completed tail");
                    short_misses = 2;
                }
                NHist = Qh = Qt = CmdMode = ArgFor = 0;
                short_reads = short_tail = short_seen = short_early = 0;
                result = sync ? Ps2PadDetectSynchronized(&Pad, &Io, Out, NULL) :
                                Ps2PadDetect(&Pad, &Io, Out, NULL);
                short_misses = 1;
                chk(result == PS2PAD_NONE && short_seen == 1 && !short_early &&
                    Pad.Probe.status == WH_PENDING && Pad.Probe.route_uncertain &&
                    Pad.Probe.reply_missing == 3 - short_prefix,
                    "D-PS-03 short status owns its late tail and stops command dispatch");
                wh_ps2_settle_status(&Io, &Pad.Probe.reply_missing);
                chk(!short_tail && Qh == Qt && Ps2Cmd(&Io, 0xEA) && Qh == Qt && !CmdMode,
                    "D-PS-03 recovery drains late FA or FC before the next command ACK");
                /* Allow the remaining cases to report independently on old code. */
                short_tail = 0;
            }
        }
    }
    short_status = SYN_KNOCK;
    short_refuse = 1;
    short_seen = 0;
    chk(Detect(M_SYN) == PS2PAD_NONE && short_seen && !Pad.Probe.reply_missing &&
        Pad.Probe.status != WH_PENDING, "D-PS-03 refused status has no reply debt");
    short_refuse = 0;
    Io.Send = SendAck;
    Io.Read = Read;
}

int main(void)
{
    short_status_recovery();
    elan_partial_head_gap();
    elan_input_loss();
    parity_nt_engine_geometry();
    nt_elan_probe_metadata();
    nt_synchronized_metadata();
    parity_nt_no_competing_probe();
    typed_family_confirmation();
    parity_nt_syn_mode();
    parity_nt_guest_enable();
    nt_guest_reply();
    parity_nt_alps_reidentify();
    parity_syn_pressure_endpoints();
    regression_bare_stick_breaks_profile();
    reset_failure_stops_probing();
    parity_model_exclusions();
    regression_partial_mode_entry();
    checked_exit();
    alps_identity_confirmation();
    v3_register_maps();
    v3_optional_stick_read();
    dolphin_geometry();
    external_middle();
    alps_deadlines();
    parity_stick_middle_policy();
    return fails != 0;
}
