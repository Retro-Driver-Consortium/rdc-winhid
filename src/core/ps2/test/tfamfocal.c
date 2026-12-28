/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfamfocal.c - host fixtures of the FocalTech and Lifebook families and of
 * the probe gate (record 0027 sections 3.2, 3.3, 6.1 and 6.4). The packets
 * and the system table are written from Linux v6.12
 * drivers/input/mouse/focaltech.c and lifebook.c, by focaldev.h. Built once
 * per host profile (NT, DOS and 9x) and once with both families masked off;
 * run-famfocal.py builds the set and its planted faults.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ps2priv.h"
#include "focaldev.h"
#include "famdev.h"

static int Fails;
static void check(int ok, const char *what)
{
    if (!ok) Fails++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

/* ---- the host ---- */
static WH_PS2_IDENTITY Host;
static int HostKnown;
static unsigned HostCalls;
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    HostCalls++;
    if (port != PS2PAD_AUX_PORT || !HostKnown) return WH_ABSENT;
    *id = Host;
    return WH_OK;
}
wh_s32 wh_vmw_backdoor(wh_u32 regs[WH_VMW_REGS]) { (void)regs; return WH_ABSENT; }
wh_s32 wh_ps2_hypervisor(wh_u32 sig[3]) { (void)sig; return WH_ABSENT; }
wh_s32 wh_ps2_send_once(const PS2PAD_IO *io, wh_u8 byte) { return wh_ps2_send(io, byte); }
wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address, wh_u32 caps, wh_u8 *route)
{ (void)port; (void)family; (void)address; (void)caps; (void)route; return WH_UNSUPPORTED; }
wh_s32 wh_stall_us(wh_u32 host, wh_u16 us) { (void)host; (void)us; return WH_OK; }
ULONG Ps2ProbeTimeMs(void) { return 0; }

/* the frames given to the engine */
static PTP_TOUCH Contact[5];
static ULONG Contacts, Frames;
static int FrameButtons;
static void frame(const PTP_TOUCH *t, ULONG n, int buttons)
{
    ULONG i;

    for (i = 0; i < n && i < 5; i++) Contact[i] = t[i];
    Contacts = n;
    FrameButtons = buttons;
    Frames++;
}

static unsigned Taps;                   /* touches that ended as a tap may */
#ifdef PS2_DOS9X
ULONG Ps2DosTimeMs(void) { return 0; }
void Ps2DosQuery(UCHAR a, UCHAR b, const UCHAR *c) { (void)a; (void)b; (void)c; }
void Ps2DosReport(const UCHAR *a, unsigned b) { (void)a; (void)b; }
void Ps2DosElanIdentify(PS2PAD *p) { (void)p; }
void Ps2DosAlpsIdentify(UCHAR a, const UCHAR *b, const UCHAR *c, const UCHAR *d)
{ (void)a; (void)b; (void)c; (void)d; }
void Ps2DosReleaseEngine(PS2PAD *p) { (void)p; }
void Ps2DosAlpsRelative(PS2PAD *p, const UCHAR *a, LONG b, LONG c, BOOLEAN d)
{ (void)p; (void)a; (void)b; (void)c; (void)d; }
void Ps2DosSynIdentify(ULONG a) { (void)a; }
void Ps2DosSynQuery(UCHAR a, const UCHAR *b) { (void)a; (void)b; }
void Ps2DosSynEvidence(PS2PAD *p) { (void)p; }
void Ps2DosSynRefused(const PS2PAD *p) { (void)p; }
void Ps2DosSynRange(const PS2PAD *p) { (void)p; }
void Ps2DosSynMode(UCHAR a) { (void)a; }
void Ps2DosStick(PS2PAD *p, LONG a, LONG b, UCHAR c) { (void)p; (void)a; (void)b; (void)c; }
UCHAR Ps2DosStickState(const PS2PAD *p) { (void)p; return 0; }
BOOLEAN Ps2DosBusy(const PS2PAD *p) { return p->DosEngine != NULL; }
void Ps2AlpsFrame(PS2PAD *p, PTP_TOUCH *t, UCHAR a, UCHAR b, SHORT c)
{ (void)p; (void)t; (void)a; (void)b; (void)c; }
static int TapPossible;
void Ps2DosCancelTap(PS2PAD *p) { (void)p; TapPossible = 0; }
void Ps2DosFrame(PS2PAD *p, const PTP_TOUCH *t, ULONG n, UCHAR buttons)
{ (void)p; if (!n && TapPossible) Taps++; frame(t, n, buttons); }
static ULONG EngineFlags;
wh_s32 wh_ps2_bind_engine(PS2PAD *p, wh_u32 flags) { (void)p; EngineFlags = flags; return WH_OK; }
#else
static ULONG EngineFlags;
ULONG OsTimeMs(void) { return 0; }
void UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int UsbFormat(char *b, int size, const char *f, ...) { return snprintf(b, (size_t)size, "%s", f); }
static unsigned EngineTicks;
void PtpInitPad(PTP_STATE *s, LONG a, LONG b, LONG c, LONG d, ULONG flags, PTP_OUT out, void *ctx)
{ (void)s; (void)a; (void)b; (void)c; (void)d; (void)out; (void)ctx; EngineFlags = flags; }
void PtpPadResolution(PTP_STATE *s, LONG x, LONG y) { (void)s; (void)x; (void)y; }
void PtpFrame(PTP_STATE *s, const PTP_TOUCH *t, ULONG n, UCHAR buttons)
{ if (!n && s->TapPossible) Taps++; frame(t, n, (int)buttons); }
#define TapPossible Pad.Ptp.TapPossible
void PtpRelative(PTP_STATE *s, UCHAR b, LONG x, LONG y, SHORT w)
{ (void)s; (void)b; (void)x; (void)y; (void)w; }
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; EngineTicks++; }
BOOLEAN PtpBusy(const PTP_STATE *s) { (void)s; return 1; }
#endif

/* the pointer: relative and absolute events */
static unsigned RelN, AbsN;
static LONG RelX, RelY;
static ULONG AbsX, AbsY;
static int RelB, AbsB;
static void rel_out(void *ctx, UCHAR buttons, LONG x, LONG y, SHORT wheel, SHORT pan)
{
    (void)ctx; (void)wheel; (void)pan;
    RelN++; RelX = x; RelY = y; RelB = buttons;
}
static void abs_out(void *ctx, UCHAR buttons, ULONG x, ULONG y, SHORT wheel)
{
    (void)wheel;
    if (ctx != (void *)&Host) check(0, "the absolute sink gets its own context");
    AbsN++; AbsX = x; AbsY = y; AbsB = buttons;
}

/* ---- the device behind a transaction ---- */
static FOCALDEV Dev;
/* the reply of the byte that fails comes after all, one silent read later */
static int LateArm, LateLeft, LateQuiet, LateHits;
static UCHAR dev_send(void *ctx, UCHAR b)
{
    (void)ctx;
    if (LateLeft) LateHits++;
    if (LateArm && (int)Dev.writes == Dev.fail_at) {
        LateLeft = 3;
        LateArm = LateQuiet = 0;
    }
    Dev.tail = Dev.head;
    fd_write(&Dev, b);
    return (UCHAR)(fd_get(&Dev) == 0xFA);
}
static int dev_read(void *ctx, wh_u32 ms)
{
    (void)ctx; (void)ms;
    if (LateLeft && LateQuiet++) return LateLeft--, 0;
    return fd_get(&Dev);
}
static const PS2PAD_IO Io = { NULL, dev_send, dev_read };

static PS2PAD Pad;
static ULONG Now;

static void host_pnp(int slot, const char *id)
{
    memset(&Host, 0, sizeof(Host));
    HostKnown = 1;
    strcpy(Host.pnp[slot], id);
}
static void host_system(const char *maker, const char *product, const char *board)
{
    memset(&Host, 0, sizeof(Host));
    HostKnown = 1;
    strcpy(Host.manufacturer, maker);
    strcpy(Host.product, product);
    strcpy(Host.board, board);
}
static void fresh(int family)
{
    memset(&Pad, 0, sizeof(Pad));
    Pad.OutAbs = abs_out;
    Pad.OutAbsCtx = &Host;
    fd_init(&Dev, family);
    HostCalls = 0;
    LateArm = LateLeft = LateHits = 0;
    Frames = RelN = AbsN = 0;
    Contacts = 0;
}
static int detect(void) { return Ps2PadDetect(&Pad, &Io, rel_out, NULL); }
static void feed(const unsigned char *p, int n)
{
    int i;
    for (i = 0; i < n; i++) Ps2PadByteAt(&Pad, p[i], Now);
    Now += 10;
}

/* ---- the gate ---- */
static void gate_list(void)
{
    static const struct { const char *id; int slot, listed; } ids[] = {
        { "FLT0101", 0, 1 }, { "FLT0102", 1, 1 }, { "FLT0103", 3, 1 }, { "flt0102", 0, 1 },
        { "FLT0100", 0, 0 }, { "FLT0104", 0, 0 }, { "FLT01011", 0, 0 }, { "FLT010", 0, 0 },
        { "PNP0F13", 0, 0 }, { "SYN0101", 0, 0 }, { "", 0, 0 }
    };
    unsigned i, ok = 1;

    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        host_pnp(ids[i].slot, ids[i].id);
        if (Ps2FocalTechListed(&Host) != ids[i].listed) ok = 0;
    }
    check(ok, "gate: the FocalTech ids of Linux in any slot, and no other");
}

#if PS2_FAM_FOCALTECH
static const unsigned short FocSetup[] = {
    0xF6, 0xFF,                                                 /* focaltech_reset */
    0xE6, 0xE8, 0x100, 0xE8, 0x100, 0xE8, 0x100, 0xE8, 0x102, 0xE9,  /* focaltech_read_size */
    0xF8, 0x100, 0xF8, 0x100, 0xF8, 0x100, 0xF8, 0x101, 0xE6    /* focaltech_switch_protocol, F4 by the caller */
};
#define FOC_SETUP (sizeof(FocSetup) / sizeof(FocSetup[0]))
#endif

/* The probe goes by the gate's stored answer, whatever the identity says when
   it runs: another device's, none, or a FocalTech id that was not there. */
static void gate_probe(void)
{
    static const unsigned short knock[] = { 0xF8 }, first[] = { 0xE8, 0x100, 0xE8, 0x100 };
    unsigned i, ok = 1;

#if PS2_FAM_FOCALTECH
    for (i = 0; i < 3; i++) {
        host_pnp(0, "FLT0102");
        fresh(FD_FOCAL);
        Ps2PadGate(&Pad, PS2PAD_AUX_PORT);
        if (i == 0) host_pnp(0, "PNP0F13");
        if (i == 1) HostKnown = 0;
        if (i == 2) host_system("", "CF-72", "");
        if (detect() != PS2PAD_FOCALTECH || !fd_sent_is(&Dev, 0, FocSetup, FOC_SETUP) || Dev.bad ||
            Pad.Gate != PS2_GATE_FOCALTECH) ok = 0;
    }
    check(ok, "gate: a gated FocalTech pad meets its family alone, whatever the identity says later");
#endif
    ok = 1;
    for (i = 0; i < 2; i++) {
        if (i) host_pnp(0, "PNP0F13"); else HostKnown = 0;
        fresh(FD_MOUSE);
        Ps2PadGate(&Pad, PS2PAD_AUX_PORT);
        host_pnp(0, "FLT0101");
        if (detect() != PS2PAD_NONE || fd_sent_at(&Dev, knock, 1) >= 0 || fd_sent_at(&Dev, first, 4) != 0 ||
            Pad.Probe.status != WH_ABSENT || Pad.Probe.family || Pad.Gate != PS2_GATE_OPEN) ok = 0;
    }
    check(ok, "gate: an open gate never starts FocalTech and keeps the usual probes");
    ok = 1;
    for (i = 0; i < 2; i++) {
        host_pnp(0, i ? "PNP0F13" : "FLT0101");
        fresh(FD_FOCAL);
        Pad.Gate = PS2_GATE_BARE;
        if (detect() != PS2PAD_NONE || Dev.writes || Pad.Probe.status != WH_UNSUPPORTED || Pad.Gate != PS2_GATE_BARE) ok = 0;
        Pad.Gate = PS2_GATE_OWNED_BARE;
        if (detect() != PS2PAD_NONE || Dev.writes || Pad.Gate != PS2_GATE_OWNED_BARE) ok = 0;
    }
    check(ok, "gate: a bare pad gets no probe at all");
    host_pnp(0, "FLT0101");
    fresh(FD_FOCAL);
    Dev.fail_at = 1;
    Dev.fail_how = FD_FAIL_REFUSE;
    detect();
    check(Pad.Proto == PS2PAD_NONE && Pad.Gate == (PS2_FAM_FOCALTECH ? PS2_GATE_FOCALTECH : PS2_GATE_BARE) &&
          HostCalls == 1, "gate: a probe keeps the answer it asked for itself");
}

static void gate_answers(void)
{
    static const unsigned short bare[] = { 0xFF, 0xF4 };
    UCHAR want = PS2_FAM_FOCALTECH ? PS2_GATE_FOCALTECH : PS2_GATE_BARE;

    HostKnown = 0;
    fresh(FD_MOUSE);
    check(Ps2PadGate(&Pad, PS2PAD_AUX_PORT) == PS2_GATE_OPEN, "gate: open without an identity source");
    host_pnp(0, "PNP0F13");
    fresh(FD_MOUSE);
    check(Ps2PadGate(&Pad, PS2PAD_AUX_PORT) == PS2_GATE_OPEN, "gate: open for another id");
    host_pnp(0, "FLT0102");
    fresh(FD_FOCAL);
    check(Ps2PadGate(&Pad, PS2PAD_AUX_PORT) == want && !Dev.writes,
          "gate: a FocalTech id answers by the family mask, without I/O");
    host_pnp(0, "PNP0F13");
    check(Ps2PadGate(&Pad, PS2PAD_AUX_PORT) == want && HostCalls == 1,
          "gate: later paths read the stored answer");
    detect();
    check(Pad.Gate == want, "gate: a probe keeps the stored answer");
    host_pnp(0, "FLT0102");
    fresh(FD_FOCAL);
    Ps2PadGate(&Pad, PS2PAD_AUX_PORT);
    check(Ps2BareStart(&Pad, &Io) == PS2_BARE_OK && fd_sent_is(&Dev, 0, bare, 2) && Dev.enabled,
          "gate: the bare set-up is a reset and an enable");
    check(Pad.Gate == (PS2_FAM_FOCALTECH ? PS2_GATE_OWNED_BARE : PS2_GATE_BARE),
          "gate: only a FocalTech set-up put back becomes owned");
}

static void bare_faults(void)
{
    static const struct { int at, how; UCHAR fault; const char *what; } steps[] = {
        { 0, FD_FAIL_REFUSE, PS2_BARE_NO_RESET, "gate: a refused reset is told apart" },
        { 0, FD_FAIL_SILENT, PS2_BARE_NO_RESET, "gate: an unanswered reset is told apart" },
        { 0, FD_FAIL_BAT, PS2_BARE_NO_BAT, "gate: a failed self test is told apart" },
        { 0, FD_FAIL_TAIL, PS2_BARE_NO_BAT, "gate: a missing self test is told apart" },
        { 0, FD_FAIL_ID, PS2_BARE_NO_ID, "gate: a wrong id after the reset is told apart" },
        { 1, FD_FAIL_REFUSE, PS2_BARE_NO_ENABLE, "gate: a refused enable is told apart" },
        { 1, FD_FAIL_SILENT, PS2_BARE_NO_ENABLE, "gate: an unanswered enable is told apart" }
    };
    unsigned i;

    for (i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        fresh(FD_FOCAL);
        Pad.Gate = PS2_GATE_FOCALTECH;
        Dev.fail_at = steps[i].at;
        Dev.fail_how = steps[i].how;
        check(Ps2BareStart(&Pad, &Io) == steps[i].fault && Pad.Gate == PS2_GATE_OWNED_BARE &&
              Dev.nsent == (unsigned)steps[i].at + 1, steps[i].what);
    }
}

#if PS2_FAM_FOCALTECH
/* ---- FocalTech ---- */
static void foc_start(void)
{
    host_pnp(0, "FLT0101");
    fresh(FD_FOCAL);
    if (detect() != PS2PAD_FOCALTECH) check(0, "focaltech: starts");
    dev_send(NULL, 0xF4);
    Now = 1000;
}

static void foc_setup(void)
{
    unsigned i, stopped = 1, back = 1, quiet = 1;

    host_pnp(0, "FLT0101");
    fresh(FD_FOCAL);
    Pad.Gate = PS2_GATE_FOCALTECH;
    check(detect() == PS2PAD_FOCALTECH && Pad.Gate == PS2_GATE_FOCALTECH, "focaltech: the native pad keeps the gate's answer");
    fresh(FD_FOCAL);
    check(detect() == PS2PAD_FOCALTECH && fd_sent_is(&Dev, 0, FocSetup, FOC_SETUP),
          "focaltech: Linux's set-up, byte for byte");
    check(Pad.MinX == 0 && Pad.MaxX == 24 * 128 && Pad.MinY == 0 && Pad.MaxY == 13 * 128,
          "focaltech: the size register in units of 128");
    check(Pad.ClickPad && (EngineFlags & PTP_PAD_CLICKPAD) && Pad.Probe.status == WH_OK &&
          Pad.Probe.family == PS2PAD_FOCALTECH && !strcmp(Pad.Name, "FocalTech"),
          "focaltech: a click pad under its name");
    check(!Dev.bad, "focaltech: no command of another family");

    /* every byte of the set-up refused, then unanswered */
    for (i = 0; i < 2 * FOC_SETUP; i++) {
        unsigned from;

        if (i < 2) continue;                    /* Set Defaults may fail, as in Linux */
        fresh(FD_FOCAL);
        Dev.fail_at = (int)(i / 2);
        Dev.fail_how = i & 1 ? FD_FAIL_SILENT : FD_FAIL_REFUSE;
        if (detect() != PS2PAD_NONE || Pad.Probe.status == WH_OK || Pad.Probe.status == WH_ABSENT ||
            Dev.nsent != i / 2 + 1) stopped = 0;
        if (Dev.bad) quiet = 0;
        from = Dev.nsent;
        Pad.Gate = PS2_GATE_FOCALTECH;
        if (Ps2BareStart(&Pad, &Io) != PS2_BARE_OK || !fd_only_bare(&Dev, from) ||
            Dev.native || Dev.id || !Dev.enabled) back = 0;
    }
    check(stopped, "focaltech: a failure at any byte ends the set-up there");
    check(quiet, "focaltech: no other family is probed after a failure");
    check(back, "focaltech: reset and enable put every failure back to a three-byte mouse");
    fresh(FD_FOCAL);
    Dev.fail_at = 0;
    Dev.fail_how = FD_FAIL_REFUSE;
    check(detect() == PS2PAD_FOCALTECH, "focaltech: a refused Set Defaults is ignored, as in Linux");
    fresh(FD_FOCAL);
    Dev.size_y = 0;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_UNSUPPORTED && !Dev.native,
          "focaltech: an empty size ends the set-up before the mode switch");
    fresh(FD_FOCAL);
    Dev.fail_at = 11;                           /* E9 acknowledged, no reply bytes */
    Dev.fail_how = FD_FAIL_TAIL;
    check(detect() == PS2PAD_NONE && Pad.Probe.reply_missing == 3 && !Dev.bad,
          "focaltech: an unanswered size read is not followed by another probe");
    {
        unsigned from;

        fresh(FD_FOCAL);
        Dev.fail_at = 11;
        Dev.fail_how = FD_FAIL_TAIL;
        LateArm = 1;
        detect();
        from = Dev.nsent;
        check(Pad.Probe.reply_missing == 3 && Ps2BareStart(&Pad, &Io) == PS2_BARE_OK && !LateLeft && !LateHits &&
              !Pad.Probe.reply_missing && fd_only_bare(&Dev, from), "focaltech: a late size is read before the bare reset");
    }
}

static void foc_packets(void)
{
    unsigned char p[6];
    unsigned long wire;

    foc_start();
    foc_touch(p, 0x01, 0);
    feed(p, 6);
    check(Frames == 1 && Contacts == 0, "focaltech: a finger without a position is not shown");
    foc_abs(p, 1, 0x5A3, 600, 3, 0);
    feed(p, 6);
    check(Contacts == 1 && Contact[0].Id == 0 && Contact[0].X == 0x5A3 && Contact[0].Y == 13 * 128 - 600,
          "focaltech: an absolute position, Y counted from the bottom");
    check(FrameButtons == 0, "focaltech: no press without the button bit");
    foc_touch(p, 0x05, 1);
    feed(p, 6);
    check(Contacts == 1 && FrameButtons == 1, "focaltech: the touch packet's button");
    foc_abs(p, 3, 2000, 1000, 15, 1);
    feed(p, 6);
    check(Contacts == 2 && Contact[1].Id == 2 && Contact[1].X == 2000 && Contact[1].Y == 664 && FrameButtons == 1,
          "focaltech: fingers keep the device's numbers");
    foc_rel(p, 1, -3, 5, 3, 100, -128, 1);
    feed(p, 6);
    check(Contact[0].X == 0x5A0 && Contact[0].Y == 13 * 128 - 605 && Contact[1].X == 2100 &&
          Contact[1].Y == 13 * 128 - 872 && FrameButtons == 1,
          "focaltech: a relative packet moves both fingers by signed steps");
    foc_rel(p, 1, 7, 0, 0, 50, 50, 0);
    feed(p, 6);
    check(Contact[0].X == 0x5A7 && Contact[1].X == 2100 && FrameButtons == 0,
          "focaltech: an unused second half moves no finger, and bit 7 releases the button");
    wire = Pad.WireErrors;
    foc_rel(p, 6, 9, 9, 7, 9, 9, 0);
    feed(p, 6);
    check(Contact[0].X == 0x5A7 && Contact[1].X == 2100 && Pad.WireErrors == wire + 1,
          "focaltech: fingers 6 and 7 do not exist");
    foc_abs(p, 0, 10, 10, 0, 1);
    feed(p, 6);
    check(Contact[0].X == 0x5A7 && FrameButtons == 0 && Pad.WireErrors == wire + 2,
          "focaltech: a position without a finger changes nothing");
    foc_abs(p, 6, 10, 10, 0, 1);
    feed(p, 6);
    check(Contacts == 2 && Contact[0].X == 0x5A7, "focaltech: a position of finger 6 changes nothing");
    foc_touch(p, 0x04, 0);
    feed(p, 6);
    check(Contacts == 1 && Contact[0].Id == 2, "focaltech: the bitmap lifts a finger");
    foc_touch(p, 0x05, 0);
    feed(p, 6);
    check(Contacts == 1 && Contact[0].Id == 2, "focaltech: a finger down again waits for a new position");
    foc_abs(p, 1, 4000, 9000, 1, 0);
    feed(p, 6);
    check(Contacts == 2 && Contact[0].X == 24 * 128 && Contact[0].Y == 0, "focaltech: positions past the size are clamped");
    foc_abs(p, 1, 2, 1, 1, 0);
    feed(p, 6);
    foc_rel(p, 1, -100, -100, 0, 0, 0, 0);
    feed(p, 6);
    check(Contact[0].X == 0 && Contact[0].Y == 13 * 128, "focaltech: a step below zero is clamped to zero");
    {
        int i;

        foc_touch(p, 0x1F, 0);
        feed(p, 6);
        for (i = 1; i <= 5; i++) {
            foc_abs(p, i, i * 100, i * 50, 1, 0);
            feed(p, 6);
        }
        check(Contacts == 5 && Contact[4].Id == 4 && Contact[4].X == 500, "focaltech: five fingers");
    }
    foc_touch(p, 0, 0);
    feed(p, 6);
    check(Contacts == 0, "focaltech: the last lift");
}

static void foc_framing(void)
{
    unsigned char p[6], junk[2];
    ULONG frames;

    foc_start();
    foc_touch(p, 1, 0);
    feed(p, 6);
    foc_abs(p, 1, 1000, 800, 1, 0);
    feed(p, 6);
    check(Contacts == 1 && Pad.WirePackets == 2 && !Pad.WireErrors, "focaltech: clean framing");
    junk[0] = 0x05;
    junk[1] = 0xF0;
    feed(junk, 2);
    check(Pad.WireErrors == 2 && Pad.Resyncs == 2 && Pad.Count == 0, "focaltech: a byte of no type is rejected");
    foc_abs(p, 1, 1200, 800, 1, 0);
    feed(p, 6);
    check(Contacts == 0 && Pad.WirePackets == 3, "focaltech: after a rejected byte a finger waits for the bitmap");
    foc_touch(p, 1, 0);
    feed(p, 6);
    check(Contacts == 1 && Contact[0].X == 1200, "focaltech: the next packets are framed");
    foc_abs(p, 1, 1200, 800, 1, 0);
    feed(p, 4);
    Now += 30;                                  /* 40 ms after the last byte: feed adds 10 */
    feed(p + 4, 2);
    check(Pad.WirePackets == 5 && Pad.WireErrors == 2, "focaltech: 40 ms inside a packet are allowed");
    feed(p, 4);
    Now += 31;
    foc_abs(p, 1, 1300, 800, 1, 0);
    feed(p, 6);
    check(Pad.WirePackets == 6 && Pad.WireErrors == 3 && Contacts == 0 && !Pad.Count,
          "focaltech: a longer gap drops the partial packet and the bitmap");
    foc_touch(p, 1, 1);
    feed(p, 6);
    check(Contacts == 1 && Contact[0].X == 1300 && FrameButtons == 1, "focaltech: the next bitmap brings the finger back");
    foc_abs(p, 1, 1300, 800, 1, 0);
    feed(p, 3);
    Ps2PadInputLost(&Pad, 7);
    check(Pad.Count == 0 && Pad.WireErrors == 10, "focaltech: lost input drops the partial packet");
    check(Contacts == 0 && FrameButtons == 0, "focaltech: lost input releases the click and the finger of a pad gone quiet");
    frames = Frames;
    Ps2PadInputLost(&Pad, 1);
    check(Frames == frames, "focaltech: and reports nothing when nothing is down");
    foc_rel(p, 1, 10, 0, 0, 0, 0, 1);
    feed(p, 6);
    check(Contacts == 0 && FrameButtons == 1, "focaltech: a button still down is in the next packet");
    frames = Frames;
    foc_rel(p, 1, 10, 0, 0, 0, 0, 0);
    feed(p, 6);
    check(Frames == frames + 1 && Contacts == 0 && FrameButtons == 0,
          "focaltech: after lost input the next packet lifts what is not confirmed");
    /* the lost bytes held the lift: a position is no proof of a finger */
    foc_abs(p, 1, 700, 800, 1, 0);
    feed(p, 6);
    check(Contacts == 0, "focaltech: after lost input a finger waits for the bitmap");
    foc_touch(p, 3, 0);
    feed(p, 6);
    check(Contacts == 1 && Contact[0].Id == 0 && Contact[0].X == 700,
          "focaltech: the bitmap brings back the finger with a position since");
    foc_abs(p, 2, 900, 700, 1, 0);
    feed(p, 6);
    check(Contacts == 2, "focaltech: and the other one with its own");
    foc_touch(p, 1, 0);
    feed(p, 6);
    Ps2PadInputLost(&Pad, 1);
    foc_touch(p, 1, 0);
    feed(p, 6);
    check(Contacts == 0, "focaltech: a bitmap after lost input shows no position from before");
    foc_touch(p, 0, 1);
    feed(p, 6);
    Ps2PadInputLost(&Pad, 1);
    check(FrameButtons == 0, "focaltech: lost input releases a click without a finger");
    /* a finger that rests there in the time of a tap */
    foc_touch(p, 1, 0);
    feed(p, 6);
    foc_abs(p, 1, 710, 800, 1, 0);
    feed(p, 6);
    TapPossible = 1;
    Taps = 0;
    Ps2PadInputLost(&Pad, 1);
    feed(p, 6);
    check(Contacts == 0 && !Taps, "focaltech: lost input is no tap of a resting finger");
#ifndef PS2_DOS9X
    {
        int i;

        foc_abs(p, 1, 710, 800, 1, 0);
        for (i = 0; i < 6; i++) Ps2PadByteEpoch(&Pad, p[i], Now, 5);
        check(Pad.FrameEpoch == 5, "focaltech: a frame carries its bytes' epoch");
        for (i = 0; i < 6; i++) Ps2PadByteEpoch(&Pad, p[i], Now, i < 3 ? 5 : 6);
        check(Pad.FrameEpoch == 0, "focaltech: a frame across epochs carries none");
    }
#endif
}
#endif

/* ---- the probe order ---- */
static void probe_order(void)
{
    unsigned i, f8 = 0, e8 = 0;

    /* A plain mouse and a TrackPoint answer nothing here that a FocalTech pad
       or a Lifebook would: neither probe sends anything without its id. */
    HostKnown = 0;
    fresh(FD_MOUSE);
    detect();
    for (i = 0; i < Dev.nsent; i++) {
        if (fd_sent(&Dev, i) == 0xF8) f8++;
        if (fd_sent(&Dev, i) == 0xE8 && fd_sent(&Dev, i + 1) > 0x103) e8++;
    }
    check(Pad.Proto == PS2PAD_NONE && Dev.nsent && !f8 && !e8,
          "order: without an identity a plain mouse meets neither set-up");
    host_system("Example", "Notebook", "Board");
    fresh(FD_MOUSE);
    detect();
    check(Dev.nsent && !Dev.native, "order: another system meets neither set-up");
    host_pnp(0, "FLT0103");
    fresh(FD_FOCAL);
    detect();
    check(!Dev.bad, "order: an identified FocalTech pad meets no other probe");
#if !PS2_FAM_FOCALTECH
    check(!Dev.nsent && Pad.Probe.status == WH_UNSUPPORTED, "order: a masked FocalTech pad meets no probe at all");
#endif
    /* a FocalTech id wins over a Lifebook system */
    strcpy(Host.product, "CF-72");
    fresh(FD_FOCAL);
    detect();
    check(Pad.Proto == (PS2_FAM_FOCALTECH ? PS2PAD_FOCALTECH : PS2PAD_NONE) && !Dev.bad,
          "order: the PnP id comes before the system identity");
}

/* ---- Lifebook ---- */
static const struct { const char *maker, *product, *board; int proto; } Systems[] = {
    { "HITACHI", "FLORA-ie 55mi", "", 3 },
    { "FUJITSU", "Lifebook B Series", "", 3 },
    { "FUJITSU", "LifeBook B Series", "", 3 },
    { "FUJITSU", "LIFEBOOK B Series", "", 3 },
    { "FUJITSU", "", "ZEPHYR", 3 },
    { "FUJITSU", "LifeBook B2131/B2133/B2150", "", 3 },
    { "FUJITSU", "ZEPHYR", "", 3 },
    { "Matsushita Electric Industrial Co.,Ltd.", "CF-28MCTEAPM", "CF28-1", 6 },
    { "Matsushita Electric Industrial Co.,Ltd.", "CF-29NTQGZBM", "", 6 },
    { "Matsushita", "CF-72", "", 6 },
    { "", "CF-72", "", 6 },                     /* the entry names the product alone */
    { "FUJITSU", "LifeBook B142", "", 3 },
    /* not in the table */
    { "", "CF-28", "", 0 },                     /* the entry names the maker too */
    { "Panasonic Corporation", "CF-29", "", 0 },
    { "FUJITSU", "LifeBook S Series", "", 0 },
    { "FUJITSU", "lifebook b series", "", 0 },  /* the match keeps case */
    { "FUJITSU", "CF-7", "", 0 },
    { "ZEPHYR", "", "", 0 }
};

static void life_systems(void)
{
    unsigned i, listed = 1, served = 1, silent = 1;

    for (i = 0; i < sizeof(Systems) / sizeof(Systems[0]); i++) {
        int want = Systems[i].proto;

        host_system(Systems[i].maker, Systems[i].product, Systems[i].board);
        if (Ps2LifebookListed(&Host) != (want != 0)) listed = 0;
        fresh(want == 6 ? FD_LIFE6 : FD_LIFEBOOK);
        detect();
#if PS2_FAM_LIFEBOOK
        if (want ? Pad.Proto != PS2PAD_LIFEBOOK || Pad.Ver != want || !Dev.native || Dev.nsent != 3 :
            Pad.Proto == PS2PAD_LIFEBOOK || Dev.native) served = 0;
#else
        if (Pad.Proto == PS2PAD_LIFEBOOK || (want && (Dev.nsent || Pad.Probe.status != WH_UNSUPPORTED))) served = 0;
#endif
    }
    check(listed, "lifebook: Linux's system table, each entry with the fields it names");
    check(served, "lifebook: each system in its packet form, and no other");
    host_system("Matsushita Electric Industrial Co.,Ltd.", "CF-18", "");
    fresh(FD_LIFEBOOK);
    if (detect() != PS2PAD_NONE || Dev.nsent || Pad.Probe.status != WH_UNSUPPORTED) silent = 0;
    check(silent, "lifebook: a multiplexed-port model is not served and not probed further");
#if PS2_FAM_LIFEBOOK
    check(strstr(Pad.Info, "multiplexed") != NULL && Pad.Probe.family == PS2PAD_LIFEBOOK,
          "lifebook: the evidence names the multiplexed port");
#endif
}

#if PS2_FAM_LIFEBOOK
static void life_start(int six)
{
    host_system("", six ? "CF-72" : "LifeBook B Series", "");
    fresh(six ? FD_LIFE6 : FD_LIFEBOOK);
    if (detect() != PS2PAD_LIFEBOOK) check(0, "lifebook: starts");
    dev_send(NULL, 0xF4);
    Now = 1000;
}

static void life_setup(void)
{
    static const unsigned short three[] = { 0xFF, 0xE8, 0x107 }, six[] = { 0xFF, 0xE8, 0x108 };

    host_system("", "LifeBook B142", "");
    fresh(FD_LIFEBOOK);
    check(detect() == PS2PAD_LIFEBOOK && fd_sent_is(&Dev, 0, three, 3) && Dev.native,
          "lifebook: the refused mode command is not a failure");
    host_system("", "CF-72", "");
    fresh(FD_LIFE6);
    check(detect() == PS2PAD_LIFEBOOK && fd_sent_is(&Dev, 0, six, 3) && Dev.native,
          "lifebook: argument 8 for the 6-byte systems");
    fresh(FD_LIFE6);
    Dev.fail_at = 0;
    Dev.fail_how = FD_FAIL_BAT;
    check(detect() == PS2PAD_NONE && Dev.nsent == 1 && Pad.Probe.reset_failed,
          "lifebook: a failed reset ends the set-up and every probe");
    fresh(FD_LIFE6);
    Pad.OutAbs = NULL;
    check(detect() == PS2PAD_NONE && !Dev.nsent && Pad.Probe.status == WH_UNSUPPORTED,
          "lifebook: not served on a host without an absolute pointer");
    fresh(FD_LIFE6);
    detect();
    check(!Ps2PadBusy(&Pad), "lifebook: no engine to wait for");
    Ps2PadTickAt(&Pad, 5000);
#ifndef PS2_DOS9X
    check(!EngineTicks, "lifebook: no engine to tick");
#endif
}

static ULONG scale(long v, long max) { return (ULONG)((unsigned long)v * 65535UL / (unsigned long)max); }

static void life_three(void)
{
    unsigned char p[3];

    life_start(0);
    life3(p, 0x2A5, 0x31C, 1, 0);
    feed(p, 3);
    check(AbsN == 1 && AbsX == scale(0x2A5, 1024) && AbsY == scale(1024 - 0x31C, 1024) && AbsB == 1,
          "lifebook 3: a touch presses at its position");
    life3(p, 0, 0, 1, 0);
    feed(p, 3);
    check(AbsN == 2 && AbsX == 0 && AbsY == 65535, "lifebook 3: the bottom left corner");
    life3(p, 1023, 1023, 1, 0);
    feed(p, 3);
    check(AbsX == scale(1023, 1024) && AbsY == scale(1, 1024), "lifebook 3: the top right corner");
    life3(p, 0, 0, 0, 0);
    feed(p, 3);
    check(AbsN == 4 && AbsB == 0 && AbsX == scale(1023, 1024) && AbsY == scale(1, 1024),
          "lifebook 3: a lift releases at the last touched position");
    life3(p, 500, 500, 0, 0);
    feed(p, 3);
    check(AbsN == 4 && RelN == 0, "lifebook 3: without a touch there is no position");
    life3(p, 500, 500, 0, 2);
    feed(p, 3);
    check(AbsN == 4 && RelN == 1 && RelB == 2 && !RelX && !RelY,
          "lifebook 3: a button in a report without a touch moves nothing");
    p[0] = 0x18 | 2; p[1] = 0xF6; p[2] = 0x07;
    feed(p, 3);
    check(RelN == 2 && RelX == -10 && RelY == -7 && RelB == 2, "lifebook: the touch pad's motion and button");
    p[0] = 0x38; p[1] = 0; p[2] = 0;
    feed(p, 3);
    check(RelN == 3 && !RelX && !RelY && RelB == 0, "lifebook: a lone sign bit is no motion");
    feed(p, 3);
    check(RelN == 3, "lifebook: an unchanged report is quiet");
    life3(p, 100, 100, 1, 0);
    feed(p, 3);
    p[0] = 0x08; p[1] = 4; p[2] = 0;
    feed(p, 3);
    check(AbsB == 1 && RelN == 4 && RelX == 4 && RelB == 1, "lifebook: motion during a touch keeps its press");
    life3(p, 100, 100, 0, 0);
    feed(p, 3);
    check(AbsB == 0, "lifebook: and the lift still releases it");
    life3(p, 200, 200, 1, 0);
    feed(p, 2);
    Now += 31;
    life3(p, 300, 300, 1, 0);
    feed(p, 3);
    check(AbsX == scale(300, 1024) && Pad.WireErrors == 1, "lifebook 3: a gap drops the partial packet");
    feed(p, 1);
    Ps2PadInputLost(&Pad, 2);
    life3(p, 310, 300, 1, 0);
    feed(p, 3);
    check(AbsX == scale(310, 1024) && AbsB == 1 && Pad.WireErrors == 3, "lifebook 3: lost input drops the partial packet");
    /* a lost lift: nothing the touch pad sends would end the press */
    life3(p, 310, 300, 1, 2);
    feed(p, 3);
    RelN = AbsN = 0;
    Ps2PadInputLost(&Pad, 3);
    check(RelN == 1 && RelB == 2 && !RelX && !RelY && !AbsN, "lifebook: lost input ends the press, and only it");
    p[0] = 0x08; p[1] = 4; p[2] = 0;
    feed(p, 3);
    check(RelN == 2 && RelX == 4 && RelB == 0, "lifebook: no drag after a lost lift");
    Ps2PadInputLost(&Pad, 3);
    check(RelN == 2, "lifebook: lost input without a press is quiet");
    life3(p, 320, 300, 1, 0);
    feed(p, 3);
    feed(p, 2);
    Now += 31;
    p[0] = 0x08; p[1] = 4; p[2] = 0;
    feed(p, 3);
    check(RelN == 4 && RelX == 4 && RelB == 0, "lifebook: a dropped partial packet ends the press");
}

static void life_six(void)
{
    /* one bit, with the second byte's copy of it where another check has one */
    static const struct { int at, flip, with; const char *what; } bad[] = {
        { 0, 0x40, 0, "lifebook 6: a header with an upper bit is rejected" },
        { 2, 0x40, 4, "lifebook 6: byte 3 repeats its own bits" },
        { 3, 0x40, 0, "lifebook 6: byte 4 starts with 11000" },
        { 4, 0x80, 0, "lifebook 6: byte 5 repeats the bits of byte 3" },
        { 5, 0x80, 1, "lifebook 6: byte 6 repeats its own bits" },
        { 1, 0x40, 0, "lifebook 6: byte 6 repeats the bits of byte 2" }
    };
    unsigned char p[6], b[6];
    unsigned i;

    life_start(1);
    life6(p, 0x9A7, 0x3D2, 1, 1);
    feed(p, 6);
    check(AbsN == 1 && AbsX == scale(0x9A7, 4096) && AbsY == scale(4096 - 0x3D2, 4096) && AbsB == 1,
          "lifebook 6: 12-bit positions");
    check(Pad.WirePackets == 1 && !Pad.WireErrors, "lifebook 6: clean framing");
    b[0] = 0x08 | 1; b[1] = 3; b[2] = 2;
    feed(b, 3);
    check(RelN == 1 && RelX == 3 && RelY == -2, "lifebook 6: the touch pad keeps 3-byte packets");
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        unsigned n = AbsN, k;
        ULONG packets, errors;

        life_start(1);
        life6(p, 0x9A7, 0x3D2, 1, 0);
        memcpy(b, p, 6);
        b[bad[i].at] ^= (unsigned char)bad[i].flip;
        if (bad[i].with) b[bad[i].with] ^= (unsigned char)bad[i].flip;
        n = AbsN;
        packets = Pad.WirePackets;
        errors = Pad.WireErrors;
        feed(b, 6);
        k = AbsN == n && Pad.WireErrors > errors && Pad.Resyncs > 0 && Pad.WirePackets == packets;
        Now += 41;                              /* the rest of the spoilt packet expires */
        feed(p, 6);
        check(k && AbsN == n + 1 && AbsX == scale(0x9A7, 4096), bad[i].what);
    }
    life_start(1);
    b[0] = 0xF1;
    feed(b, 1);
    feed(p, 6);
    check(AbsN == 1 && Pad.WireErrors == 1 && Pad.Resyncs == 1,
          "lifebook 6: a stray byte costs itself alone");
    life_start(1);
    b[0] = 0x04;                                /* a header by itself */
    feed(b, 1);
    feed(p, 6);
    check(AbsN == 1 && Pad.Resyncs == 1, "lifebook 6: a packet inside a rejected one is kept");
    RelN = 0;
    b[0] = 0xF1;
    feed(b, 1);
    check(RelN == 1 && RelB == 0, "lifebook 6: a rejected byte ends the press");
    life6(p, 5, 5, 1, 0);
    feed(p, 3);
    Ps2PadInputLost(&Pad, 3);
    life6(p, 4095, 0, 1, 0);
    feed(p, 6);
    check(AbsN == 2 && AbsX == scale(4095, 4096) && AbsY == 65535, "lifebook 6: lost input drops the partial packet");
}
#endif

/* ---- the same families on the fampad engine ---- */
#if PS2_FAM_FOCALTECH && PS2_FAM_LIFEBOOK
static FAMDEV Model;
/* The adapters send a byte again when the device asks for it. */
static UCHAR model_send(void *ctx, UCHAR b)
{
    int r, tries;

    for (tries = 0; tries < 3; tries++) {
        famdev_write((FAMDEV *)ctx, b);
        r = famdev_byte((FAMDEV *)ctx);
        if (r != 0xFE) return (UCHAR)(r == 0xFA);
    }
    return 0;
}
static void model_feed(void)
{
    int b;
    while ((b = famdev_byte(&Model)) >= 0) Ps2PadByteAt(&Pad, (UCHAR)b, Now);
    Now += 10;
}

static void on_model(void)
{
    PS2PAD_IO io;

    host_pnp(0, "FLT0101");
    fresh(FD_MOUSE);
    famdev_init(&Model, FAM_FOCALTECH, 0, 0);
    famdev_io(&Model, &io);
    check(Ps2PadDetect(&Pad, &io, rel_out, NULL) == PS2PAD_FOCALTECH && io.Send(io.Ctx, 0xF4) && fam_native(&Model.dev),
          "model: focaltech identified and native");
    Now = 1000;
    famdev_touch2(&Model, 250, 250, 750, 500, 60, 1);
    model_feed();
    check(Contacts == 2 && labs((long)Contact[0].X - 768) < 8 && labs((long)Contact[0].Y - 416) < 8 &&
          labs((long)Contact[1].X - 2304) < 8 && labs((long)Contact[1].Y - 832) < 8 && FrameButtons == 1,
          "model: focaltech two fingers and the button");
    host_system("", "CF-72", "");
    fresh(FD_MOUSE);
    famdev_init(&Model, FAM_LIFEBOOK, FAM_OPT_LIFEBOOK6, 0);
    famdev_io(&Model, &io);
    io.Send = model_send;
    check(Ps2PadDetect(&Pad, &io, rel_out, NULL) == PS2PAD_LIFEBOOK && io.Send(io.Ctx, 0xF4) && fam_native(&Model.dev),
          "model: lifebook identified and absolute");
    famdev_touch(&Model, 1, 250, 750, 60, 0);
    model_feed();
    check(AbsN == 1 && labs((long)AbsX - 16384) < 200 && labs((long)AbsY - 49151) < 200 && AbsB == 1,
          "model: lifebook position");
}
#endif

int main(void)
{
    check(sizeof(PS2PAD) <= PS2PAD_SIZE_LIMIT, "size: the pad state stays within its recorded limit");
    gate_list();
    gate_answers();
    gate_probe();
    bare_faults();
#if PS2_FAM_FOCALTECH
    foc_setup();
    foc_packets();
    foc_framing();
#endif
    probe_order();
    life_systems();
#if PS2_FAM_LIFEBOOK
    life_setup();
    life_three();
    life_six();
#endif
#if PS2_FAM_FOCALTECH && PS2_FAM_LIFEBOOK
    on_model();
#endif
    printf("%d failure(s), state %u bytes\n", Fails, (unsigned)sizeof(PS2PAD));
    return Fails != 0;
}
