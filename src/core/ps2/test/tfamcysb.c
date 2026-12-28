/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfamcysb.c - host fixtures of the Cypress (cypress.c), Sentelic
 * (sentelic.c) and BYD (byd.c) touch pads, record 0027 sections 6.2, 6.3 and
 * 6.5: identification, set-up, packets, framing, failed probes and set-ups,
 * and the probe order of both builds.
 *
 * The command sequences and every packet byte here are worked out from Linux
 * v6.12 drivers/input/mouse/cypress_ps2.c, cypress_ps2.h, sentelic.c,
 * sentelic.h and byd.c and written as literals; the fampad engine behind
 * famdev.c only answers the commands. A last check of each family decodes
 * that engine's own packets too. The transport repeats a refused byte as the
 * adapters do.
 *
 *   python3 src/core/ps2/test/run-famcysb.py <new build directory>
 *
 * builds it for NT and for DOS/9x, with the three families on and off, and
 * runs the planted faults of famcysb-mutations.txt. A failed check prints
 * "FAIL <check>"; the program then exits with 1.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "ps2priv.h"
#include "mouse.h"
#include "famdev.h"

static int Fails, Checks;

static void check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s\n", what);
        Fails++;
    }
}

/* ---- what the decoder delivers ---- */

static ULONG Now = 1000;
static unsigned Stalls;

static struct {
    unsigned frames, n, buttons;
    ULONG id[5];
    LONG x[5], y[5];
    LONG minx, maxx, miny, maxy;
    ULONG flags;
    unsigned events, out;               /* pointer events and the last one */
    LONG dx, dy;
    int wheel, pan;
    unsigned reports, bytes;            /* DOS/9x raw reports */
} Got;
static wh_s32 BindStatus;

static void frame(const PTP_TOUCH *t, ULONG n, UCHAR buttons)
{
    ULONG i;

    Got.frames++;
    Got.n = n;
    Got.buttons = buttons;
    for (i = 0; i < n && i < 5; i++) {
        Got.id[i] = t[i].Id;
        Got.x[i] = t[i].X;
        Got.y[i] = t[i].Y;
    }
}

static void out(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    (void)Ctx;
    Got.events++;
    Got.out = Buttons;
    Got.dx = Dx;
    Got.dy = Dy;
    Got.wheel = Wheel;
    Got.pan = Pan;
}

wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address,
                               wh_u32 caps, wh_u8 *route)
{
    (void)port; (void)family; (void)address; (void)caps; (void)route;
    return WH_UNSUPPORTED;
}

wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    if (host != PS2PAD_AUX_PORT) return WH_INVALID;
    Stalls++;
    Now += us / 1000;
    return WH_OK;
}

ULONG Ps2ProbeTimeMs(void)
{
    return Now;
}

#ifdef PS2_DOS9X
ULONG Ps2DosTimeMs(void) { return Now; }

wh_s32 wh_ps2_bind_engine(PS2PAD *P, wh_u32 flags)
{
    if (BindStatus != WH_OK) return BindStatus;
    Got.minx = P->MinX; Got.maxx = P->MaxX;
    Got.miny = P->MinY; Got.maxy = P->MaxY;
    Got.flags = flags;
    return WH_OK;
}

void Ps2DosFrame(PS2PAD *P, const PTP_TOUCH *T, ULONG N, UCHAR Buttons)
{
    frame(T, N, Buttons);
    if (P->PadButtons != Buttons) {
        P->PadButtons = Buttons;
        wh_emit_pointer(P, 0, 0, 0, 0, (UCHAR)(Buttons | P->StickButtons));
    }
}

void Ps2DosReport(const UCHAR *Bytes, unsigned Count)
{
    (void)Bytes;
    Got.reports++;
    Got.bytes = Count;
}

void Ps2DosQuery(UCHAR Op, UCHAR Query, const UCHAR *Reply) { (void)Op; (void)Query; (void)Reply; }
void Ps2DosElanIdentify(PS2PAD *P) { (void)P; }
void Ps2DosAlpsIdentify(UCHAR Ver, const UCHAR *E6, const UCHAR *E7, const UCHAR *Ec)
{
    (void)Ver; (void)E6; (void)E7; (void)Ec;
}
void Ps2DosReleaseEngine(PS2PAD *P) { (void)P; }
void Ps2DosAlpsRelative(PS2PAD *P, const UCHAR *Bytes, LONG Dx, LONG Dy, BOOLEAN Buttons)
{
    (void)P; (void)Bytes; (void)Dx; (void)Dy; (void)Buttons;
}
void Ps2DosSynIdentify(ULONG Ident) { (void)Ident; }
void Ps2DosSynQuery(UCHAR Query, const UCHAR *Reply) { (void)Query; (void)Reply; }
void Ps2DosSynEvidence(PS2PAD *P) { (void)P; }
void Ps2DosSynRefused(const PS2PAD *P) { (void)P; }
void Ps2DosSynRange(const PS2PAD *P) { (void)P; }
void Ps2DosSynMode(UCHAR Mode) { (void)Mode; }
void Ps2DosStick(PS2PAD *P, LONG Dx, LONG Dy, UCHAR Buttons) { (void)P; (void)Dx; (void)Dy; (void)Buttons; }
UCHAR Ps2DosStickState(const PS2PAD *P) { return P->StickButtons; }
BOOLEAN Ps2DosBusy(const PS2PAD *P) { (void)P; return FALSE; }
void Ps2AlpsFrame(PS2PAD *P, PTP_TOUCH *T, UCHAR Buttons, UCHAR Extra, SHORT Wheel)
{
    (void)P; (void)T; (void)Buttons; (void)Extra; (void)Wheel;
}
#else
void UsbMemSet(void *D, int V, ULONG L) { memset(D, V, L); }
void UsbMemCpy(void *D, const void *S, ULONG L) { memcpy(D, S, L); }
ULONG OsTimeMs(void) { return Now; }

int UsbFormat(char *B, int N, const char *F, ...)
{
    va_list a;
    int r;

    va_start(a, F);
    r = vsnprintf(B, (size_t)N, F, a);
    va_end(a);
    return r;
}

void PtpInitPad(PTP_STATE *S, LONG MinX, LONG MaxX, LONG MinY, LONG MaxY, ULONG Flags, PTP_OUT Out, void *Ctx)
{
    (void)S; (void)Out; (void)Ctx;
    Got.minx = MinX; Got.maxx = MaxX;
    Got.miny = MinY; Got.maxy = MaxY;
    Got.flags = Flags;
}

void PtpPadResolution(PTP_STATE *S, LONG XRes, LONG YRes) { (void)S; (void)XRes; (void)YRes; }

/* the engine reports a button change through the pad's own sink */
static PS2PAD Pad;
void PtpFrame(PTP_STATE *S, const PTP_TOUCH *T, ULONG N, UCHAR Buttons)
{
    (void)S;
    frame(T, N, Buttons);
    if (Pad.PadButtons != Buttons) {
        Pad.PadButtons = Buttons;
        Ps2Emit(&Pad, 0, 0, 0, 0);
    }
}

void PtpRelative(PTP_STATE *S, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel)
{
    (void)S; (void)Buttons; (void)Dx; (void)Dy; (void)Wheel;
}

void PtpTick(PTP_STATE *S, void *Unused) { (void)S; (void)Unused; }
BOOLEAN PtpBusy(const PTP_STATE *S) { (void)S; return FALSE; }
#endif

/* ---- the device ---- */

#ifdef PS2_DOS9X
static PS2PAD Pad;
#endif
static FAMDEV Dev;
static PS2PAD_IO Io;
static UCHAR Sent[4096];
static unsigned NSent;
#define CYP_METRICS 0x01              /* the Cypress command with eight reply bytes */
static int Repeat;                      /* a byte refused with FE is sent again, up to 3 times */
static int TrackPoint;                  /* the device answers read ID (E1), as a stick does */
static int InArgument;

/* Faults of the wire. A reply is named by the query before it: a Cypress
   command (its byte), a Sentelic register read, Get Device ID or the BYD
   set-up's answer. */
#define K_FSP   0x200
#define K_ID    0x100
#define K_BYD   0x400
static struct {
    unsigned nack_at, nack_n;           /* refuse nack_n commands from this send on (1 is the first) */
    int key, from, to, seen;            /* which query, and its first and last changed answer */
    int cut;                            /* reply bytes lost from the end */
    int set, n;                         /* replaced by n bytes of r */
    UCHAR r[8];
    int left, at;
    int late, owed, quiet;              /* the cut bytes come after one silent read */
    int hits;                           /* sends while they were still to come */
} Fault;
static UCHAR Stale[8];                  /* a tail that was not read before the next send */
static int NStale, StaleAt;
static unsigned StuckAt;                /* from this send on (1 is the first) the Cypress pad refuses commands */
static int Stuck;                       /* until 1: 00, 2: 0A */

static int reply_key(UCHAR b)
{
    const UCHAR *p = Sent + NSent;

    if (b == 0xF2) return K_ID;
    if (b == 0x01 && NSent && p[-1] == 0xE0) return K_BYD;
    if (b != 0xE9) return -1;
    if (NSent >= 8 && p[-2] == 0xE8 && p[-4] == 0xE8 && p[-6] == 0xE8 && p[-8] == 0xE8)
        return (p[-1] << 6) | (p[-3] << 4) | (p[-5] << 2) | p[-7];
    if (NSent >= 3 && p[-3] == 0xF3 && p[-2] == 0x66) return K_FSP | p[-1];
    return -1;
}

static int raw_send(UCHAR b, int tries)
{
    int r = -1;

    while (tries-- > 0) {
        if (NSent < sizeof(Sent)) Sent[NSent++] = b;
        if (TrackPoint && b == 0xE1 && !InArgument) {
            static const unsigned char id[] = { 0x01, 0x0E };

            famdev_write(&Dev, 0xF5);   /* the engine's own answer dropped */
            famdev_drop(&Dev);
            memcpy(Dev.dev.out, id, 2);
            Dev.dev.head = 0;
            Dev.dev.count = 2;
            return 1;
        }
        famdev_write(&Dev, b);
        InArgument = Dev.dev.pending != 0;
        r = famdev_byte(&Dev);
        if (r != 0xFE) break;
    }
    return r == 0xFA;
}

static int late_byte(void)
{
    int b = famdev_byte(&Dev);

    Fault.owed--;
    if (Fault.set) b = Fault.r[Fault.at++];
    return b;
}

static wh_u8 io_send(void *ctx, wh_u8 b)
{
    int key = reply_key(b);

    (void)ctx;
    NStale = StaleAt = 0;
    if (Fault.owed) {
        Fault.hits++;
        while (Fault.owed) Stale[NStale++] = (UCHAR)late_byte();
    }
    if (Stuck && NSent + 1 >= StuckAt) {
        if (NSent < sizeof(Sent)) Sent[NSent++] = b;
        if (b != (Stuck == 1 ? 0x00 : 0x0A)) return 0;
        Stuck = 0;
        famdev_write(&Dev, 0xE8);       /* the pad now waits for the bits */
        return (wh_u8)(famdev_byte(&Dev) == 0xFA);
    }
    Fault.left = -1;
    if (Fault.nack_n && NSent + 1 >= Fault.nack_at) {
        Fault.nack_n--;
        if (NSent < sizeof(Sent)) Sent[NSent++] = b;
        return 0;
    }
    if (key >= 0 && key == Fault.key && ++Fault.seen >= Fault.from && Fault.seen <= Fault.to) {
        Fault.left = (Fault.set ? Fault.n : key == CYP_METRICS ? 8 : key == K_ID ? 1 : key == K_BYD ? 4 : 3) - Fault.cut;
        Fault.at = Fault.quiet = 0;
        if (Fault.late) Fault.owed = Fault.cut;
    }
    return (wh_u8)raw_send(b, Repeat ? 3 : 1);
}

static int io_read(void *ctx, wh_u32 ms)
{
    int b;

    (void)ctx; (void)ms;
    if (StaleAt < NStale) return Stale[StaleAt++];
    if (!Fault.left) return Fault.owed && Fault.quiet++ ? late_byte() : -1;
    b = famdev_byte(&Dev);
    if (Fault.left > 0) {
        Fault.left--;
        if (Fault.set) b = Fault.r[Fault.at];
        Fault.at++;
    }
    return b;
}

#ifdef WH_PS2_HOST_SEND_ONCE
wh_s32 wh_ps2_send_once(const PS2PAD_IO *transaction, wh_u8 byte)
{
    int once = Repeat;
    wh_s32 r;

    Repeat = 0;
    r = wh_ps2_send(transaction, byte);
    Repeat = once;
    return r;
}
#endif

static void fam(int family, unsigned opts, unsigned long fw)
{
    famdev_init(&Dev, family, opts, fw);
    memset(&Fault, 0, sizeof(Fault));
    Fault.key = Fault.left = -1;
    Fault.from = 1;
    Fault.to = 1000;
    Io.Ctx = NULL;
    Io.Send = io_send;
    Io.Read = io_read;
    NSent = Stalls = 0;
    TrackPoint = InArgument = Stuck = NStale = StaleAt = 0;
#ifdef WH_PS2_HOST_SEND_ONCE
    Repeat = 1;
#else
    Repeat = 0;
#endif
    Pad.Select = 0;
    BindStatus = WH_OK;
    Now += 1000;
}

static int detect(void)
{
    memset(&Got, 0, sizeof(Got));
    return Ps2PadDetect(&Pad, &Io, out, NULL);
}

/* the position of bytes in what was sent, from a start; -1 when absent */
static int sent_at(const UCHAR *b, unsigned n, int from)
{
    unsigned i;

    for (i = (unsigned)from; i + n <= NSent; i++) {
        if (!memcmp(Sent + i, b, n)) return (int)i;
    }
    return -1;
}

static int sent_count(const UCHAR *b, unsigned n)
{
    int c = 0, at = -1;

    while ((at = sent_at(b, n, at + 1)) >= 0) c++;
    return c;
}

#define SAID(a) sent_at(a, sizeof(a), 0)
#define AFTER(a, from) sent_at(a, sizeof(a), from)
#define COUNT(a) sent_count(a, sizeof(a))
#define ENDS(a) (NSent >= sizeof(a) && !memcmp(Sent + NSent - sizeof(a), a, sizeof(a)))

#if PS2_FAM_CYPRESS || PS2_FAM_SENTELIC || PS2_FAM_BYD
static void feed(const UCHAR *b, unsigned n)
{
    while (n--) Ps2PadByte(&Pad, *b++);
}
#define FEED(a) feed(a, sizeof(a))

/* the last frame: its number, contacts and buttons */
static int framed(unsigned frames, unsigned n, unsigned buttons)
{
    return Got.frames == frames && Got.n == n && Got.buttons == buttons;
}

static int at(unsigned i, ULONG id, LONG x, LONG y)
{
    return Got.id[i] == id && Got.x[i] == x && Got.y[i] == y;
}

#endif

/* After a probe the owner gives up on: Set Defaults, then a reset, tried
   again because a device left inside a command takes them as its argument;
   the device is then a plain mouse. */
static int plain_after_reset(void)
{
    WH_PS2_RESET r;
    int n = 0, tries;

    Fault.nack_n = 0;
    Fault.key = -1;
    famdev_drop(&Dev);
    for (tries = 0; tries < 3; tries++) {
        Io.Send(Io.Ctx, 0xF6);
        if (wh_ps2_reset(&Io, &r) == WH_OK) break;
    }
    if (tries == 3 || !Io.Send(Io.Ctx, 0xF4) || fam_native(&Dev.dev)) return 0;
    famdev_touch(&Dev, 1, 500, 500, 100, 0);
    famdev_drop(&Dev);
    famdev_touch(&Dev, 1, 520, 520, 100, 0);
    while (famdev_byte(&Dev) >= 0) n++;
    return n == 3;
}

#if PS2_FAM_CYPRESS || PS2_FAM_SENTELIC || PS2_FAM_BYD
/* the engine's packets through the decoder */
static void pump(void)
{
    int b;

    while ((b = famdev_byte(&Dev)) >= 0) Ps2PadByte(&Pad, (UCHAR)b);
}

static void enable(void)
{
    famdev_write(&Dev, 0xF4);
    famdev_drop(&Dev);
}
#endif

/* cypress_send_ext_cmd: bits 1:0 first, then Status Request. The ID command is
   also the Synaptics identify. */
static const UCHAR Id00[] = { 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9 };
static const UCHAR AlpsE6[] = { 0xE8, 0, 0xE6, 0xE6, 0xE6, 0xE9 };
static const UCHAR ElanKnock[] = { 0xE6, 0xE6, 0xE6, 0xE9 };
/* fsp_reg_read of the device id, register 0 */
static const UCHAR FspId[] = { 0xF3, 0x66, 0x88, 0xF3, 0x66, 0x00, 0xE9 };
#if PS2_FAM_SENTELIC
static const UCHAR FspIdF6[] = { 0xF6, 0xF3, 0x66, 0x88, 0xF3, 0x66, 0x00, 0xE9 };
#endif

#if PS2_FAM_CYPRESS || PS2_FAM_BYD
/* no probe of the families after these */
static int no_later_probe(int from)
{
    return AFTER(AlpsE6, from) < 0 && AFTER(ElanKnock, from) < 0 && AFTER(FspId, from) < 0;
}
#endif

/* ---- Cypress ---- */

#if PS2_FAM_CYPRESS

static const UCHAR CypMetricsCmd[] = { 0xE8, 1, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9 };          /* 01 */
static const UCHAR CypPressure[] = { 0xE8, 1, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE9 };            /* 11 */
static const UCHAR CypNoPressure[] = { 0xE8, 0, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE9 };          /* 10 */
static const UCHAR CypSetupAll[] = {
    0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9,   0xFF,
    0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9,
    0xE8, 1, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE9,
    0xE8, 1, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE9
};

static void cyp_metrics(UCHAR x0, UCHAR x1, UCHAR y0, UCHAR y1, UCHAR zmin, UCHAR zmax)
{
    fam(FAM_CYPRESS, 0, 0);
    Fault.key = CYP_METRICS;
    Fault.set = 1;
    Fault.n = 8;
    Fault.r[0] = x0; Fault.r[1] = x1; Fault.r[2] = y0; Fault.r[3] = y1;
    Fault.r[4] = zmin; Fault.r[5] = zmax; Fault.r[6] = Fault.r[7] = 0;
}

/* set-up failed: the family named, nothing after it, a plain mouse again */
static int cyp_refused(wh_s32 status)
{
    return detect() == PS2PAD_NONE && Pad.Probe.family == PS2PAD_CYPRESS && Pad.Probe.status == status &&
           no_later_probe(0) && plain_after_reset();
}

static void cyp_start(int pressure)
{
    fam(FAM_CYPRESS, 0, 0);
    if (!pressure) {
        /* the pad says it is on SMBus, so the mode is not set */
        Fault.key = 0x11;
        Fault.set = 1;
        Fault.n = 3;
        Fault.r[0] = 0x80; Fault.r[1] = 0; Fault.r[2] = 100;
    }
    check(detect() == PS2PAD_CYPRESS, pressure ? "cypress native" : "cypress native without pressure");
    enable();
}

static void cyp_probe(void)
{
    static const UCHAR states[][3] = {
        { 0x80, 0, 100 }, { 0x08, 0, 100 }, { 0x40, 0, 100 }, { 0x00, 4, 100 }, { 0x00, 0, 80 }
    };
    unsigned i, all;
    int ok, first;

    cyp_start(1);
    check(ENDS(CypSetupAll), "cypress set-up commands");
    check(fam_native(&Dev.dev) && !Dev.dev.submode, "cypress device absolute with pressure");
    check(Pad.Probe.status == WH_OK && Pad.Probe.family == PS2PAD_CYPRESS && Pad.Probe.version == 10 &&
          Pad.Probe.identity == 0x33CC8AUL, "cypress evidence");
    check(Got.minx == 0 && Got.maxx == 1600 && Got.miny == 0 && Got.maxy == 900 && Pad.XRes == 16 && Pad.YRes == 15,
          "cypress range and resolution");
    check(Pad.ClickPad && Got.flags == (PTP_PAD_CLICKPAD | PTP_PAD_SEMIMT), "cypress clickpad, two contacts");
#ifdef PS2_DOS9X
    check(Sent[9] == 0xF6 && AFTER(Id00, 10) == 10, "cypress after Synaptics and Set Defaults");
#else
    check(AFTER(Id00, 1) == 9, "cypress after Synaptics");
#endif
    check(no_later_probe(0), "cypress ends the probing");
    /* metrics of the pad's own */
    cyp_metrics(0xD0, 0x07, 0xE8, 0x03, 10, 200);
    check(detect() == PS2PAD_CYPRESS && Got.maxx == 2000 && Got.maxy == 1000 && Pad.XRes == 20 && Pad.YRes == 16,
          "cypress metrics used");
    cyp_metrics(0xD0, 0x07, 0xE8, 0x03, 0, 0);
    check(cyp_refused(WH_UNSUPPORTED), "cypress metrics without pressure refused");
    cyp_metrics(0xD0, 0x07, 0xE8, 0x03, 201, 200);
    check(cyp_refused(WH_UNSUPPORTED), "cypress metrics with a turned pressure range refused");
    cyp_metrics(96, 0, 0xE8, 0x03, 0, 255);
    check(cyp_refused(WH_UNSUPPORTED), "cypress metrics narrower than the pad refused");
    cyp_metrics(0xD0, 0x07, 58, 0, 0, 255);
    check(cyp_refused(WH_UNSUPPORTED), "cypress metrics lower than the pad refused");
    /* no answer to the metrics: the defaults */
    cyp_metrics(0xD0, 0x07, 0xE8, 0x03, 0, 255);
    Fault.cut = 5;
    check(detect() == PS2PAD_CYPRESS && Got.maxx == 1600 && Got.maxy == 900 && COUNT(CypMetricsCmd) == 3,
          "cypress metrics not answered");
    /* firmware 11 has none that can be used, 0Ah says it has none */
    fam(FAM_CYPRESS, 0, 0x8B);
    check(detect() == PS2PAD_CYPRESS && SAID(CypMetricsCmd) < 0 && Got.maxx == 1600, "cypress firmware 11 metrics not asked");
    fam(FAM_CYPRESS, 0, 0x0A);
    check(detect() == PS2PAD_CYPRESS && SAID(CypMetricsCmd) < 0 && Pad.Probe.version == 10, "cypress without metrics");
    /* a state reply that is not one, once: asked again */
    fam(FAM_CYPRESS, 0, 0);
    Fault.key = 0x11;
    Fault.to = 1;
    Fault.set = 1;
    Fault.n = 3;
    Fault.r[0] = 0x80; Fault.r[1] = 0; Fault.r[2] = 100;
    check(detect() == PS2PAD_CYPRESS && COUNT(CypPressure) == 2 && !Dev.dev.submode, "cypress mode command repeated");
    /* always: the mode without pressure instead */
    cyp_start(0);
    check(COUNT(CypPressure) == 3 && ENDS(CypNoPressure) && Dev.dev.submode, "cypress mode without pressure");
    /* cypress_verify_cmd_state, each part of it */
    for (i = 0; i < sizeof(states) / sizeof(states[0]); i++) {
        fam(FAM_CYPRESS, 0, 0);
        Fault.key = 0x11;
        Fault.set = 1;
        Fault.n = 3;
        memcpy(Fault.r, states[i], 3);
        detect();
        if (!Dev.dev.submode) break;
    }
    check(i == sizeof(states) / sizeof(states[0]), "cypress state reply checked");
    /* the metrics' tail comes late: read and dropped before they are asked for again */
    cyp_metrics(0xD0, 0x07, 0xE8, 0x03, 0, 255);
    Fault.cut = 5;
    Fault.late = Fault.to = 1;
    check(detect() == PS2PAD_CYPRESS && !Fault.hits && COUNT(CypMetricsCmd) == 2 && fam_native(&Dev.dev) &&
          Pad.Probe.status == WH_OK && !Pad.Probe.reply_missing && !Pad.Probe.route_uncertain,
          "cypress late metrics are read before the next command");
#ifndef PS2_DOS9X
    cyp_metrics(0xD0, 0x07, 0xE8, 0x03, 0, 255);
    Fault.cut = 5;
    Fault.late = 1;
    memset(&Got, 0, sizeof(Got));
    check(Ps2PadDetectSynchronized(&Pad, &Io, out, NULL) == PS2PAD_NONE && ENDS(CypMetricsCmd) && !Fault.hits &&
          Pad.Probe.status == WH_PENDING && Pad.Probe.route_uncertain && Pad.Probe.reply_missing == 5,
          "cypress synchronized probe leaves short metrics as a debt");
#endif
    /* a mode reply cut short: no other mode is tried on top of it */
    fam(FAM_CYPRESS, 0, 0);
    Fault.key = 0x11;
    Fault.cut = 2;
    Fault.late = 1;
    ok = detect() == PS2PAD_NONE && ENDS(CypPressure) && Pad.Probe.status == WH_PENDING && Pad.Probe.reply_missing == 2;
    wh_ps2_settle_status(&Io, &Pad.Probe.reply_missing);
    check(ok && !Fault.hits && !Fault.owed && plain_after_reset(), "cypress short mode reply ends the set-up");
    /* a signature that is not one, in each byte */
    for (i = 0; i < 2; i++) {
        fam(FAM_CYPRESS, 0, 0);
        Fault.key = 0;
        Fault.set = 1;
        Fault.n = 3;
        Fault.r[0] = 0x33; Fault.r[1] = 0xCC; Fault.r[2] = 0x8A;
        Fault.r[i] ^= 0x01;
        ok = detect() == PS2PAD_NONE;
        check(ok && SAID(AlpsE6) >= 0 && SAID(CypPressure) < 0 && Pad.Probe.family != PS2PAD_CYPRESS,
              i ? "cypress second signature byte" : "cypress first signature byte");
    }
    /* the pad gone after its reset */
    fam(FAM_CYPRESS, 0, 0);
    Fault.key = 0;
    Fault.from = 3;
    Fault.set = 1;
    Fault.n = 3;
    check(cyp_refused(WH_UNSUPPORTED), "cypress other device after the reset");
    /* a reply cut short stops the probing with its debt */
    fam(FAM_CYPRESS, 0, 0);
    Fault.key = 0;
    Fault.from = 2;
    Fault.cut = 1;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_PENDING && Pad.Probe.route_uncertain &&
          Pad.Probe.reply_missing == 1 && no_later_probe(0), "cypress short id reply stops the probing");
    /* every command of the set-up lost, from each one on */
    cyp_start(1);
    all = NSent;
    first = (int)(all - sizeof(CypSetupAll) + 9);
    ok = 1;
    for (i = (unsigned)first; i < all; i++) {
        fam(FAM_CYPRESS, 0, 0);
        Fault.nack_at = i + 1;
        Fault.nack_n = 100000;
        ok &= detect() == PS2PAD_NONE && Pad.Probe.family == PS2PAD_CYPRESS && Pad.Probe.status != WH_ABSENT &&
              no_later_probe(first) && strstr(Pad.Info, "set-up failed") != NULL && plain_after_reset();
    }
    check(ok, "cypress failed set-up leaves a plain mouse");
    fam(FAM_CYPRESS, 0, 0);
    Fault.nack_at = (unsigned)first + 1;
    Fault.nack_n = 1;
    check(detect() == PS2PAD_NONE && Pad.Probe.reset_failed && no_later_probe(0), "cypress failed reset is recorded");
    /* cypress_ps2_ext_cmd: a pad that refuses E8 takes the bits again after
       00, or after 0A when it refuses 00 too; at the first bits of the probe,
       of the metrics and in the middle of the mode command */
    for (i = 0; i < 6; i++) {
        unsigned from = i < 2 ? (unsigned)sent_at(Id00, sizeof(Id00), 1) + 1 :
                        i < 4 ? all - sizeof(CypPressure) - sizeof(CypMetricsCmd) + 1 : all - 5 + 1;
        UCHAR bits = (UCHAR)(i < 2 ? 0 : 1);

        cyp_start(1);
        from = i < 2 ? (unsigned)sent_at(Id00, sizeof(Id00), 1) + 1 : from;
        fam(FAM_CYPRESS, 0, 0);
        Stuck = 1 + (int)(i & 1);
        StuckAt = from;
        ok = detect() == PS2PAD_CYPRESS && !Stuck && !Dev.dev.submode && Sent[from - 1] == 0xE8 && !Sent[from];
        ok &= i & 1 ? Sent[from + 1] == 0x0A && Sent[from + 2] == bits && Sent[from + 3] == 0xE8 :
                      Sent[from + 1] == bits && Sent[from + 2] == 0xE8;
        ok &= NSent == all + 1 + (i & 1);
        check(ok, i & 1 ? "cypress pad ready again after 0A" : "cypress pad ready again after 00");
    }
    /* bits refused once go out once more by themselves, and a pad that takes
       nothing ends the command after three rounds of the prefix */
    fam(FAM_CYPRESS, 0, 0);
    Fault.nack_at = all - 3;
    Fault.nack_n = 1;
    check(detect() == PS2PAD_CYPRESS && NSent == all + 1 && Sent[all - 4] == 1 && Sent[all - 3] == 1 && !Dev.dev.submode,
          "cypress refused bits are sent again");
    fam(FAM_CYPRESS, 0, 0);
    Fault.nack_at = all - 8;
    Fault.nack_n = 100000;
    check(detect() == PS2PAD_NONE && NSent == Fault.nack_at - 1 + 18, "cypress pad that takes nothing is left alone");
    /* one refused command is tried again */
    fam(FAM_CYPRESS, 0, 0);
    Fault.nack_at = all;
    Fault.nack_n = 1;
    check(detect() == PS2PAD_CYPRESS && !Dev.dev.submode, "cypress one lost command");
    fam(FAM_CYPRESS, 0, 0);
    BindStatus = WH_NO_MEMORY;
#ifdef PS2_DOS9X
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_NO_MEMORY && no_later_probe(0), "cypress without an engine");
#endif
}

static void cyp_packets(void)
{
    static const UCHAR one[] = { 0x40, 0x32, 0x45, 0xA7, 0x50 };        /* 837, 679, pressure 80 */
    static const UCHAR left[] = { 0x41, 0x32, 0x45, 0xA7, 0x50 };
    static const UCHAR right[] = { 0x42, 0x32, 0x45, 0xA7, 0x50 };
    static const UCHAR tapped[] = { 0x47, 0x32, 0x45, 0xA7, 0x50 };
    static const UCHAR one20[] = { 0x60, 0x32, 0x45, 0xA7, 0x50 };      /* bit 5 with one finger */
    static const UCHAR top[] = { 0x40, 0xFF, 0xFF, 0xFF, 0xFF };        /* bits 7 and 3 of byte 1 unused */
    static const UCHAR two[] = { 0x81, 0x32, 0x45, 0xA7, 0x50, 0x51, 0xF0, 0x84 };          /* + 1520, 388 */
    static const UCHAR two12[] = { 0x80, 0x32, 0x45, 0xA7, 0x50, 0x88, 0x01, 0x02 };        /* + 2049, 2050 */
    static const UCHAR three[] = { 0xC0, 0x32, 0x45, 0xA7, 0x50 };
    static const UCHAR four[] = { 0x20, 0x32, 0x45, 0xA7, 0x50 };
    static const UCHAR five[] = { 0xA0, 0x32, 0x45, 0xA7, 0x50 };
    static const UCHAR palm[] = { 0xE0, 0x32, 0x45, 0xA7, 0x50 };
    static const UCHAR leave[] = { 0x00 }, leave2[] = { 0x02 };
    static const UCHAR one4[] = { 0x42, 0x32, 0x45, 0xA7 };
    static const UCHAR two7[] = { 0x80, 0x32, 0x45, 0xA7, 0x51, 0xF0, 0x84 };
    static const UCHAR three4[] = { 0xC0, 0x32, 0x45, 0xA7 };
    int i, ok;

    cyp_start(1);
    FEED(one);
    check(framed(1, 1, 0) && at(0, 0, 837, 679), "cypress 5-byte report");
#ifdef PS2_DOS9X
    check(Got.reports == 1 && Got.bytes == 5, "cypress raw report");
#endif
    FEED(left);
    check(framed(2, 1, 1) && Got.out == 1, "cypress clickpad button");
    FEED(right);
    check(framed(3, 1, 2), "cypress right button zone");
    FEED(tapped);
    check(framed(4, 1, 2), "cypress tap bit hides the left button only");
    FEED(one20);
    check(framed(5, 1, 0) && at(0, 0, 837, 679), "cypress one finger with bit 5");
    FEED(top);
    check(framed(6, 1, 0) && at(0, 0, 2047, 2047), "cypress 11-bit position");
    FEED(two);
    check(framed(7, 2, 1) && at(0, 0, 837, 679) && at(1, 1, 1520, 388), "cypress 8-byte report");
    FEED(two12);
    check(framed(8, 2, 0) && at(1, 1, 2049, 2050), "cypress second contact has 12 bits");
    FEED(three);
    check(framed(9, 3, 0) && at(0, 0, 837, 679) && at(2, 2, 837, 679), "cypress three fingers in 5 bytes");
    FEED(four);
    check(framed(10, 4, 0) && at(3, 3, 837, 679), "cypress four fingers");
    FEED(five);
    check(framed(11, 4, 0), "cypress five fingers in 5 bytes");
    FEED(palm);
    check(framed(12, 0, 0), "cypress palm is no contact");
    FEED(one);
    FEED(leave);
    check(framed(14, 0, 0), "cypress 1-byte leave report");
    FEED(leave2);
    check(framed(15, 0, 2) && Got.out == 2, "cypress button without a finger");
    check(Pad.WirePackets == 15 && !Pad.WireErrors, "cypress packets counted");

    /* framing: a byte with bit 3 is no header, and only it is dropped */
    cyp_start(1);
    FEED(leave2);
    Ps2PadByte(&Pad, 0x48);
    check(Pad.WireErrors == 1 && Pad.Resyncs == 1 && !Pad.Count, "cypress header with bit 3 refused");
    FEED(one);
    check(framed(2, 1, 0) && at(0, 0, 837, 679), "cypress in step after one byte");
    /* bit 3 in any later byte is data */
    FEED(two12);
    check(framed(3, 2, 0) && Pad.WireErrors == 1, "cypress later bytes unchecked");
    /* a gap of 40 ms keeps the packet, a longer one drops it */
    feed(one, 3);
    Now += 40;
    feed(one + 3, 2);
    check(framed(4, 1, 0) && Pad.WireErrors == 1, "cypress packet kept over 40 ms");
    feed(one, 3);
    Now += 41;
    FEED(left);
    check(framed(5, 1, 1) && Pad.WireErrors == 2, "cypress partial packet dropped after 40 ms");
    feed(one, 3);
    Ps2PadInputLost(&Pad, 2);
    FEED(two);
    check(framed(6, 2, 1) && at(1, 1, 1520, 388) && Pad.WireErrors == 4, "cypress input lost");
    Now += 5000;
    FEED(one);
    check(framed(7, 1, 0) && Pad.WireErrors == 4, "cypress quiet time is no error");

    cyp_start(0);
    FEED(one4);
    check(framed(1, 1, 2) && at(0, 0, 837, 679), "cypress 4-byte report");
    FEED(two7);
    check(framed(2, 2, 0) && at(0, 0, 837, 679) && at(1, 1, 1520, 388), "cypress 7-byte report");
    FEED(three4);
    FEED(leave);
    check(framed(4, 0, 0) && Pad.WirePackets == 4, "cypress three fingers in 4 bytes");

#ifndef PS2_DOS9X
    cyp_start(1);
    for (i = 0; i < 5; i++) Ps2PadByteEpoch(&Pad, one[i], Now, 7);
    ok = Pad.FrameEpoch == 7;
    for (i = 0; i < 5; i++) Ps2PadByteEpoch(&Pad, one[i], Now, i < 4 ? 7 : 8);
    check(ok && Pad.FrameEpoch == 0, "cypress frame epoch");
#else
    (void)i; (void)ok;
#endif

    /* the engine's own packets */
    cyp_start(1);
    famdev_touch(&Dev, 1, 500, 500, 90, 1);
    pump();
    check(framed(1, 1, 1) && at(0, 0, 800, 450), "cypress model contact");
    famdev_touch2(&Dev, 250, 500, 750, 1000, 90, 0);
    pump();
    check(framed(2, 2, 0) && at(0, 0, 400, 450) && at(1, 1, 1200, 900), "cypress model two contacts");
    famdev_touch(&Dev, 0, 0, 0, 0, 0);
    pump();
    check(framed(3, 0, 0), "cypress model leave");
}

#else

static void cyp_off(void)
{
    fam(FAM_CYPRESS, 0, 0);
    check(detect() == PS2PAD_NONE && COUNT(Id00) == 1 && SAID(AlpsE6) >= 0 && !fam_native(&Dev.dev),
          "cypress off: no probe of it, the next one runs");
    check(Pad.Probe.family != PS2PAD_CYPRESS && plain_after_reset(), "cypress off: plain mouse");
}

#endif

/* ---- Sentelic ---- */

#if PS2_FAM_SENTELIC

static const UCHAR FspAbsoluteAll[] = {
    0xF3, 0x66, 0x88, 0xF3, 0x66, 0x00, 0xE9,                       /* device id */
    0xF3, 0x66, 0x88, 0xF3, 0x66, 0x01, 0xE9,                       /* version */
    0xF3, 0x66, 0x88, 0xF3, 0x66, 0x04, 0xE9,                       /* revision */
    0xF3, 200, 0xF3, 200, 0xF3, 80, 0xF2,
    0xF3, 0x55, 0x90, 0xF3, 0x33, 0x1D,                             /* SWC1 */
    0xF3, 100, 0xE8, 3
};

static void fsp_reg(unsigned addr, unsigned value)
{
    int i;

    for (i = 0; i < FAM_REGS; i++) {
        if (!Dev.dev.regs[i].used || Dev.dev.regs[i].addr == addr) break;
    }
    Dev.dev.regs[i].used = 1;
    Dev.dev.regs[i].addr = (unsigned short)addr;
    Dev.dev.regs[i].value = (unsigned short)value;
}

static void fsp_start(unsigned long fw)
{
    fam(FAM_SENTELIC, 0, fw);
    check(detect() == PS2PAD_SENTELIC, fw >= 0xE0 ? "sentelic native" : "sentelic native, before C0");
    enable();
}

static int fsp_refused(wh_s32 status)
{
    return detect() == PS2PAD_NONE && Pad.Probe.family == PS2PAD_SENTELIC && Pad.Probe.status == status &&
           strstr(Pad.Info, "set-up failed") != NULL && plain_after_reset();
}

static void fsp_probe(void)
{
    static const UCHAR w5Plain[] = { 0xF3, 0x55, 0x40, 0xF3, 0x33, 0x91 };
    static const UCHAR w5Tilt[] = { 0xF3, 0x55, 0x40, 0xF3, 0x33, 0x93 };
    static const UCHAR clockOn[] = { 0xF3, 0x55, 0x10, 0xF3, 0x44, 0x82 };      /* 28 is a rate: swapped */
    static const UCHAR tag[] = { 0xF3, 0x55, 0x31, 0xF3, 0x33, 0x85 };
    static const UCHAR clockOff[] = { 0xF3, 0x55, 0x10, 0xF3, 0x33, 0x08 };
    static const UCHAR onpad[] = { 0xF3, 0x55, 0x43, 0xF3, 0x47, 0x16 };        /* E9 is a command: inverted */
    static const UCHAR swc1[] = { 0xF3, 0x55, 0x90 };
    unsigned i, all;
    int ok, first;

    fsp_start(0xE0);
    check(ENDS(FspAbsoluteAll), "sentelic absolute set-up commands");
    check(fam_native(&Dev.dev) && fam_reg(&Dev.dev, 0x90) == 0x1D, "sentelic device absolute");
    check(Pad.Probe.status == WH_OK && Pad.Probe.family == PS2PAD_SENTELIC && Pad.Probe.version == 0xE0 &&
          Pad.Probe.identity == 0xE001, "sentelic evidence");
    check(Got.maxx == 967 && Got.maxy == 711 && Got.flags == PTP_PAD_SEMIMT && !Pad.ClickPad, "sentelic range");
    check(Dev.dev.rate == 100 && Dev.dev.res == 3, "sentelic rate and resolution");
    /* last, behind Set Defaults, on both orders */
    first = SAID(FspIdF6);
    check(first > SAID(AlpsE6) && first > SAID(ElanKnock) && SAID(AlpsE6) > 0 && AFTER(AlpsE6, first) < 0 &&
          AFTER(ElanKnock, first) < 0, "sentelic last, after Set Defaults");

    /* before C0: relative, with the registers of fsp_activate_protocol */
    fam(FAM_SENTELIC, 0, 0xDF);
    fsp_reg(0x40, 0xFD);
    fsp_reg(0x20, 0x20);
    fsp_reg(0x31, 0x05);
    fsp_reg(0x10, 0x08);
    fsp_reg(0x43, 0xC0);
    check(detect() == PS2PAD_SENTELIC && !fam_native(&Dev.dev) && SAID(swc1) < 0, "sentelic DF is relative hardware");
    check(SAID(w5Plain) > 0, "sentelic mode bits cleared");
    check(SAID(clockOn) > SAID(w5Plain) && AFTER(tag, SAID(clockOn)) == SAID(clockOn) + 6 &&
          AFTER(clockOff, SAID(tag)) == SAID(tag) + 6, "sentelic tag written with the register clock on");
    check(fam_reg(&Dev.dev, 0x31) == 0x85 && fam_reg(&Dev.dev, 0x10) == 0x08, "sentelic on-pad clicks tagged");
    check(SAID(onpad) > 0 && fam_reg(&Dev.dev, 0x43) == 0xE9, "sentelic on-pad scrolling both ways");
    check(fam_reg(&Dev.dev, 0x40) == 0x93, "sentelic horizontal scroll packets");
    /* button layout 1 has the horizontal scroll bit from the start */
    fam(FAM_SENTELIC, 0, 0xD2);
    fsp_reg(0x40, 0xFD);
    fsp_reg(0x20, 0x10);
    fsp_reg(0x31, 0x85);
    fsp_reg(0x10, 0x08);
    check(detect() == PS2PAD_SENTELIC && SAID(w5Tilt) > 0 && SAID(w5Plain) < 0, "sentelic button layout 1");
    check(SAID(clockOn) < 0 && SAID(clockOff) < 0, "sentelic tag already on");

    /* not the family: the id register */
    fam(FAM_SENTELIC, 0, 0);
    fsp_reg(0x00, 0x02);
    check(detect() == PS2PAD_NONE && ENDS(FspId) && Pad.Probe.family != PS2PAD_SENTELIC &&
          Pad.Probe.status == WH_ABSENT && plain_after_reset(), "sentelic id register");
    /* the knock without its id */
    fam(FAM_SENTELIC, 0, 0);
    Fault.key = K_ID;
    Fault.set = 1;
    Fault.n = 1;
    Fault.r[0] = 3;
    check(fsp_refused(WH_UNSUPPORTED) && SAID(swc1) < 0, "sentelic without four-byte packets");
    fam(FAM_SENTELIC, 0, 0);
    Fault.key = K_FSP | 0x01;
    Fault.cut = 1;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_PENDING && Pad.Probe.route_uncertain,
          "sentelic short register reply keeps its debt");
    fam(FAM_SENTELIC, 0, 0xD2);
    Fault.key = K_FSP | 0x43;
    Fault.cut = 1;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_PENDING, "sentelic short reply of an optional register");
    /* whichever read stops short, nothing more goes out: no knock of the next
       register, whose reply the late bytes would become */
    {
        static const UCHAR regs[] = { 0x00, 0x01, 0x04, 0x40, 0x20, 0x31, 0x10, 0x43, 0x40 };
        UCHAR read[] = { 0xF3, 0x66, 0x88, 0xF3, 0x66, 0x00, 0xE9 };

        ok = 1;
        for (i = 0; i < sizeof(regs); i++) {
            fam(FAM_SENTELIC, 0, 0xD2);
            Fault.key = K_FSP | regs[i];
            Fault.from = i == 8 ? 2 : 1;        /* the second read of SYSCTL5 */
            Fault.cut = 1 + (int)(i % 3);
            Fault.late = 1;
            read[5] = regs[i];
            ok &= detect() == PS2PAD_NONE && ENDS(read) && !Fault.hits && Pad.Probe.status == WH_PENDING &&
                  Pad.Probe.route_uncertain && Pad.Probe.reply_missing == 1 + i % 3;
            wh_ps2_settle_status(&Io, &Pad.Probe.reply_missing);
            ok &= !Fault.hits && !Fault.owed && plain_after_reset();
        }
        check(ok, "sentelic short register reply stops transmission");
    }
    fam(FAM_SENTELIC, 0, 0);
    Fault.key = K_ID;
    Fault.cut = Fault.late = 1;
    check(detect() == PS2PAD_NONE && Sent[NSent - 1] == 0xF2 && Pad.Probe.status == WH_PENDING &&
          Pad.Probe.reply_missing == 1, "sentelic id not answered is a debt");
    /* every command of both set-ups lost, from each one on */
    for (i = 0; i < 2; i++) {
        unsigned long fw = i ? 0xE0 : 0xD2;
        unsigned k;

        fsp_start(fw);
        all = NSent;
        first = SAID(FspId) + (int)sizeof(FspId);
        ok = 1;
        for (k = (unsigned)first; k < all; k++) {
            fam(FAM_SENTELIC, 0, fw);
            Fault.nack_at = k + 1;
            Fault.nack_n = 100000;
            ok &= fsp_refused(WH_UNSUPPORTED);
        }
        check(ok, i ? "sentelic failed absolute set-up leaves a plain mouse" :
                      "sentelic failed relative set-up leaves a plain mouse");
    }
    /* a failed Set Defaults before the probe */
    fsp_start(0xE0);
    first = SAID(FspIdF6);
    fam(FAM_SENTELIC, 0, 0);
    Fault.nack_at = (unsigned)first + 1;
    Fault.nack_n = 1;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_IO && SAID(FspId) < 0, "sentelic not probed without Set Defaults");
#ifndef WH_PS2_HOST_SEND_ONCE
    /* The default single send repeats a refused byte where the adapter does:
       the register access breaks and the pad stays a plain mouse. */
    fam(FAM_SENTELIC, 0, 0);
    Repeat = 1;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_ABSENT && plain_after_reset(),
          "sentelic behind a repeating send is a plain mouse");
#endif
}

static void fsp_relative(void)
{
    static const UCHAR move[] = { 0x08, 0x05, 0x03, 0x00 };
    static const UCHAR back[] = { 0x3F, 0xFB, 0xFD, 0x00 };             /* -5, 3 down, three buttons */
    static const UCHAR zero[] = { 0x38, 0x00, 0x00, 0x00 };             /* sign bits without a count */
    static const UCHAR down[] = { 0x08, 0x00, 0x00, 0x01 };
    static const UCHAR up[] = { 0x08, 0x00, 0x00, 0x02 };
    static const UCHAR lefts[] = { 0x08, 0x00, 0x00, 0x04 };
    static const UCHAR rights[] = { 0x08, 0x00, 0x00, 0x08 };
    static const UCHAR button4[] = { 0x08, 0x00, 0x00, 0x10 };
    static const UCHAR button5[] = { 0x08, 0x00, 0x00, 0x20 };
    static const UCHAR tapped[] = { 0xC9, 0x01, 0x00, 0x00 };           /* an on-pad click */
    static const UCHAR notice[] = { 0xA8, 0x05, 0x05, 0x01 };
    unsigned n;

    fsp_start(0xD2);
    FEED(move);
    check(Got.events == 1 && Got.dx == 5 && Got.dy == -3 && !Got.out && !Got.wheel && !Got.pan, "sentelic relative motion");
    FEED(back);
    check(Got.events == 2 && Got.dx == -5 && Got.dy == 3 && Got.out == 7, "sentelic relative sign bits and buttons");
    FEED(zero);
    check(Got.dx == 0 && Got.dy == 0 && !Got.out, "sentelic no motion");
    FEED(down);
    check(Got.wheel == -1 && !Got.pan && !Got.out, "sentelic wheel down");
    FEED(up);
    check(Got.wheel == 1 && !Got.pan, "sentelic wheel up");
    FEED(lefts);
    check(Got.pan == -1 && !Got.wheel && !Got.out, "sentelic pan left");
    FEED(rights);
    check(Got.pan == 1 && !Got.wheel && !Got.out, "sentelic pan right");
    FEED(button4);
    check(Got.out == 16 && !Got.pan && !Got.wheel, "sentelic forward button");
    FEED(button5);
    check(Got.out == 8 && !Got.pan, "sentelic back button");
    FEED(tapped);
    check(Got.out == 1 && Got.dx == 1, "sentelic on-pad click");
    n = Got.events;
    FEED(notice);
    check(Got.events == n && !Got.frames && Pad.WirePackets == n + 1, "sentelic notice ignored");
    /* the newer hardware's tagged click is a tap */
    fsp_start(0xE0);
    FEED(tapped);
    check(!Got.out && Got.dx == 1, "sentelic on-pad click not turned on");
}

static void fsp_absolute(void)
{
    /* 623, 402: 9B, 64, low bits 3 and 2 */
    static const UCHAR one[] = { 0x48, 0x9B, 0x64, 0x0E };
    static const UCHAR high[] = { 0x48, 0x9B, 0x64, 0xFE };             /* the high nibble is not position */
    static const UCHAR pressed[] = { 0x59, 0x9B, 0x64, 0x0E };          /* the physical left button */
    static const UCHAR tapped[] = { 0x49, 0x9B, 0x64, 0x0E };           /* on-pad: a tap */
    static const UCHAR right[] = { 0x5A, 0x9B, 0x64, 0x0E };
    static const UCHAR lift[] = { 0x48, 0x00, 0x00, 0x00 };
    static const UCHAR noise[] = { 0x48, 0x00, 0x00, 0x0F };            /* position noise of a lift */
    static const UCHAR noise49[] = { 0x49, 0x00, 0x00, 0x0F };
    static const UCHAR corner[] = { 0x58, 0x00, 0x00, 0x0F };           /* 3, 3 with a button bit is a position */
    static const UCHAR edge[] = { 0x48, 0x00, 0x64, 0x02 };             /* x 0: no contact */
    static const UCHAR first[] = { 0x68, 0x9B, 0x64, 0x0E };
    static const UCHAR second[] = { 0x6C, 0x32, 0x19, 0x05 };           /* 201, 101 */
    static const UCHAR click2[] = { 0x69, 0x9B, 0x64, 0x0E };
    static const UCHAR relative[] = { 0x09, 0x05, 0x03, 0x00 };

    fsp_start(0xE0);
    FEED(one);
    check(framed(1, 1, 0) && at(0, 0, 623, 402), "sentelic absolute packet");
    FEED(high);
    check(framed(2, 1, 0) && at(0, 0, 623, 402), "sentelic high bits of the last byte");
    FEED(pressed);
    check(framed(3, 1, 1), "sentelic physical left button");
    FEED(tapped);
    check(framed(4, 1, 0), "sentelic on-pad left is no button");
    FEED(right);
    check(framed(5, 1, 2), "sentelic right button");
    FEED(lift);
    check(framed(6, 0, 0), "sentelic lift");
    FEED(noise);
    check(framed(7, 0, 0), "sentelic noise of a lift");
    FEED(noise49);
    check(framed(8, 0, 0), "sentelic noise of a lift with the left bit");
    FEED(corner);
    check(framed(9, 1, 0) && at(0, 0, 3, 3), "sentelic corner position");
    FEED(edge);
    check(framed(10, 0, 0), "sentelic x 0 is no contact");
    /* two fingers, one packet each */
    FEED(first);
    check(framed(11, 1, 0) && at(0, 0, 623, 402), "sentelic first of two fingers");
    FEED(second);
    check(framed(12, 2, 0) && at(0, 0, 623, 402) && at(1, 1, 201, 101), "sentelic two-finger packets");
    FEED(click2);
    check(framed(13, 2, 1), "sentelic left button with two fingers");
    /* the same finger again: the firmware left the bit of the lifted one */
    FEED(first);
    check(framed(14, 1, 0) && at(0, 0, 623, 402), "sentelic first finger alone");
    FEED(second);
    check(framed(15, 2, 0), "sentelic second finger back");
    FEED(second);
    check(framed(16, 1, 0) && at(0, 1, 201, 101), "sentelic second finger alone");
    FEED(one);
    FEED(second);
    check(framed(18, 2, 0) && at(1, 1, 201, 101), "sentelic one-finger packet ends the pair");
    FEED(first);
    FEED(lift);
    check(framed(20, 0, 0), "sentelic both fingers lifted");
    FEED(relative);
    check(Got.frames == 20 && Got.dx == 5 && Got.dy == -3 && Got.out == 1, "sentelic relative packet in between");

    /* framing */
    fsp_start(0xE0);
    Ps2PadByte(&Pad, 0x40);
    check(Pad.WireErrors == 1 && Pad.Resyncs == 1 && !Pad.Count, "sentelic header without bit 3 refused");
    FEED(one);
    check(framed(1, 1, 0) && at(0, 0, 623, 402), "sentelic in step after one byte");
    feed(one, 2);
    Now += 40;
    feed(one + 2, 2);
    check(framed(2, 1, 0) && Pad.WireErrors == 1, "sentelic packet kept over 40 ms");
    FEED(second);
    FEED(first);
    feed(first, 2);
    Now += 41;
    FEED(second);
    check(framed(5, 1, 0) && at(0, 1, 201, 101) && Pad.WireErrors == 2, "sentelic partial packet dropped after 40 ms");
    FEED(first);
    check(framed(6, 2, 0), "sentelic pair after a drop");
    FEED(second);
    feed(first, 1);
    Ps2PadInputLost(&Pad, 3);
    FEED(first);
    check(framed(8, 1, 0) && at(0, 0, 623, 402) && Pad.WireErrors == 5, "sentelic input lost");
    FEED(second);
    check(framed(9, 2, 0), "sentelic pair after a loss");
    Ps2PadByte(&Pad, 0x00);
    FEED(first);
    check(framed(10, 1, 0), "sentelic refused byte ends the pair");

#ifndef PS2_DOS9X
    {
        int i, ok;

        fsp_start(0xE0);
        for (i = 0; i < 4; i++) Ps2PadByteEpoch(&Pad, one[i], Now, 7);
        ok = Pad.FrameEpoch == 7;
        for (i = 0; i < 4; i++) Ps2PadByteEpoch(&Pad, one[i], Now, i < 3 ? 7 : 8);
        check(ok && Pad.FrameEpoch == 0, "sentelic frame epoch");
    }
#else
    check(Got.reports == Pad.WirePackets && Got.bytes == 4, "sentelic raw reports");
#endif

    /* the engine's own packets */
    fsp_start(0xE0);
    famdev_touch(&Dev, 1, 500, 500, 60, 1);
    pump();
    check(framed(1, 1, 1) && Got.x[0] >= 483 && Got.x[0] <= 484 && Got.y[0] >= 355 && Got.y[0] <= 356, "sentelic model contact");
    famdev_touch2(&Dev, 200, 200, 1000, 1000, 60, 0);
    pump();
    check(framed(3, 2, 0) && Got.x[1] == 967 && Got.y[1] == 711, "sentelic model two contacts");
    famdev_touch(&Dev, 0, 0, 0, 0, 0);
    pump();
    check(framed(4, 0, 0), "sentelic model lift");
}

#else

static void fsp_off(void)
{
    static const UCHAR pair[] = { 0xF3, 0x66 };

    fam(FAM_SENTELIC, 0, 0);
    check(detect() == PS2PAD_NONE && SAID(pair) < 0 && Pad.Probe.family != PS2PAD_SENTELIC && plain_after_reset(),
          "sentelic off: not probed, plain mouse");
}

#endif

/* ---- BYD ---- */

static void byd_select(int family)
{
    fam(family, 0, 0);
    Pad.Select = PS2PAD_BYD;
}

#if PS2_FAM_BYD

static const UCHAR BydAll[] = {
    0xE8, 3, 0xE8, 3, 0xE8, 3, 0xE8, 3, 0xE9,   0xFF,
    0xF3, 0xC8, 0xF3, 0x64, 0xF3, 0x50, 0xF2, 0xF4,
    0xE2, 0x00, 0xE0, 0x02, 0xE0, 0x01, 0xD3, 0x01, 0xD0, 0x04, 0xD4, 0x02, 0xD7, 0x04, 0xD8, 0x04,
    0xDB, 0x01, 0xDE, 0x00, 0xE3, 0x02, 0xD2, 0x04, 0xE5, 0x04, 0xDC, 0x00, 0xDD, 0x00, 0xDF, 0x00,
    0xE1, 0x00, 0xD1, 0x02, 0xE0, 0x00, 0xE2, 0x01, 0xF5
};

static void byd_start(void)
{
    byd_select(FAM_BYD);
    check(detect() == PS2PAD_BYD, "byd native when selected");
    enable();
}

static int byd_refused(wh_s32 status)
{
    return detect() == PS2PAD_NONE && Pad.Probe.family == PS2PAD_BYD && Pad.Probe.status == status &&
           strstr(Pad.Info, "set-up failed") != NULL && no_later_probe(0) && Pad.Select == PS2PAD_BYD &&
           plain_after_reset();
}

static void byd_probe(void)
{
    unsigned i;
    int ok = 1;

    byd_start();
    check(NSent == sizeof(BydAll) && !memcmp(Sent, BydAll, sizeof(BydAll)), "byd commands and no other probe");
    check(fam_native(&Dev.dev), "byd device absolute");
    check(Pad.Probe.status == WH_OK && Pad.Probe.family == PS2PAD_BYD && Pad.Select == PS2PAD_BYD, "byd evidence");
    check(Got.maxx == 11264 && Got.maxy == 6656 && Pad.XRes == 111 && Pad.YRes == 111 &&
          Got.flags == PTP_PAD_ONEFINGER, "byd range, one finger");
    /* a BYD pad without the setting is never asked */
    fam(FAM_BYD, 0, 0);
    check(detect() == PS2PAD_NONE && Pad.Probe.family != PS2PAD_BYD && !fam_native(&Dev.dev) &&
          sent_at(BydAll, 9, 0) < 0 && SAID(AlpsE6) >= 0 && plain_after_reset(), "byd not probed without the setting");
    /* the selected device is not one: resolution and rate */
    for (i = 1; i < 3; i++) {
        byd_select(FAM_BYD);
        Fault.key = 0xFF;
        Fault.set = 1;
        Fault.n = 3;
        Fault.r[0] = 0; Fault.r[1] = 3; Fault.r[2] = 100;
        Fault.r[i]--;
        check(byd_refused(WH_UNSUPPORTED) && sent_at(BydAll, 12, 0) < 0, i == 1 ? "byd resolution reply" : "byd rate reply");
    }
    byd_select(FAM_PLAIN);
    check(byd_refused(WH_UNSUPPORTED), "byd selected for a plain mouse");
    byd_select(FAM_BYD);
    Fault.key = K_BYD;
    Fault.cut = 1;
    check(byd_refused(WH_PENDING), "byd set-up answer cut short");
    /* F2 and the four-byte answer: the missing bytes are a debt, nothing follows */
    for (i = 0; i < 2; i++) {
        byd_select(FAM_BYD);
        Fault.key = i ? K_BYD : K_ID;
        Fault.cut = i ? 3 : 1;
        Fault.late = 1;
        check(detect() == PS2PAD_NONE && Sent[NSent - 1] == (i ? 0x01 : 0xF2) && Pad.Probe.status == WH_PENDING &&
              Pad.Probe.reply_missing == (i ? 3 : 1), i ? "byd short answer is a debt" : "byd short id is a debt");
    }
    /* every command lost, from each one on */
    for (i = 0; i < sizeof(BydAll); i++) {
        byd_select(FAM_BYD);
        Fault.nack_at = i + 1;
        Fault.nack_n = 100000;
        detect();
        ok &= Pad.Proto == PS2PAD_NONE && Pad.Probe.status != WH_ABSENT && Pad.Probe.status != WH_OK &&
              no_later_probe(0) && plain_after_reset();
    }
    check(ok, "byd failed set-up leaves a plain mouse");
}

static void byd_packets(void)
{
    static const UCHAR start[] = { 0x08, 0x80, 0x7F, 0xF8 };            /* 128 * 44, 128 * 26 */
    static const UCHAR other[] = { 0x08, 0x10, 0x10, 0xF8 };
    static const UCHAR move[] = { 0x09, 0x02, 0x03, 0x00 };             /* 22 right, 33 up, left button */
    static const UCHAR back[] = { 0x3A, 0xFE, 0xFD, 0x00 };             /* 22 left, 33 down, right button */
#ifndef PS2_DOS9X
    static const UCHAR stray[] = { 0x08, 0x80, 0x7E, 0xF8 };            /* 7Eh is no packet type */
#endif
    static const UCHAR middle[] = { 0x0C, 0x00, 0x00, 0x00 };
    static const UCHAR gestures[] = {
        0xD8, 0x28, 0x29, 0xD7, 0x2A, 0x2B, 0xD5, 0xD6, 0x2C, 0x2D, 0xD3, 0xD4, 0x33, 0xCD,
        0x35, 0x36, 0xCA, 0xCB, 0xD2, 0x2E, 0x2F, 0x37, 0x30, 0xD0, 0xC9
    };
    unsigned i;

    byd_start();
    check(!Ps2PadBusy(&Pad), "byd idle");
    FEED(start);
    check(framed(1, 1, 0) && at(0, 0, 5632, 3328), "byd absolute start packet");
    check(Ps2PadBusy(&Pad), "byd busy until the lift");
    FEED(move);
    check(framed(2, 1, 1) && at(0, 0, 5654, 3295), "byd relative packet");
    FEED(back);
    check(framed(3, 1, 2) && at(0, 0, 5632, 3328), "byd relative sign bits");
    FEED(other);
    check(framed(4, 1, 0) && at(0, 0, 5632, 3328), "byd later absolute packets do not move");
    FEED(middle);
    check(framed(5, 1, 0), "byd has no middle button");
    /* the lift: 64 ms after the last touch packet, from the tick */
    Now += 63;
    Ps2PadTick(&Pad);
    check(Got.frames == 5, "byd no lift at 63 ms");
    Now += 1;
    Ps2PadTick(&Pad);
    check(framed(6, 0, 0) && !Ps2PadBusy(&Pad), "byd lift at 64 ms");
    Ps2PadTick(&Pad);
    check(Got.frames == 6, "byd one lift");
    /* time_after: an absolute packet 64 ms after the touch is no touch yet */
    FEED(start);
    check(framed(7, 0, 0) && !Ps2PadBusy(&Pad), "byd absolute packet too close");
    FEED(move);
    check(framed(8, 1, 1) && at(0, 0, 5654, 3295), "byd motion touches");
    Now += 64;
    Ps2PadTick(&Pad);
    check(framed(9, 0, 1), "byd button kept over a lift");
    Now += 1;
    FEED(other);
    check(framed(10, 1, 0) && at(0, 0, 704, 6214), "byd absolute packet after 65 ms");
    /* motion after a lift without a start packet begins at the centre */
    Now += 100;
    FEED(back);
    check(framed(12, 1, 2) && at(0, 0, 5610, 3361), "byd lift by the next byte, then the centre");

    /* the first touch, whatever the clock says */
    byd_start();
    Now = 20;
    FEED(start);
    check(framed(1, 1, 0), "byd first touch at clock 20");

    /* the gesture packets change nothing */
    byd_start();
    FEED(start);
    for (i = 0; i < sizeof(gestures); i++) {
        Ps2PadByte(&Pad, 0x0B);
        Ps2PadByte(&Pad, 0x05);
        Ps2PadByte(&Pad, 0x05);
        Ps2PadByte(&Pad, gestures[i]);
    }
    check(Got.frames == 1 && !Got.events && Pad.WirePackets == 26 && !Pad.WireErrors, "byd gesture packets ignored");

    /* framing */
    byd_start();
    Ps2PadByte(&Pad, 0x07);
    check(Pad.WireErrors == 1 && Pad.Resyncs == 1 && !Pad.Count, "byd header without bit 3 refused");
    FEED(start);
    check(framed(1, 1, 0) && at(0, 0, 5632, 3328), "byd in step after one byte");
    /* a stray 0Bh looks like a header: the packet type shows the fault, and
       one byte goes */
    Ps2PadByte(&Pad, 0x0B);
    FEED(move);
    check(framed(2, 1, 1) && at(0, 0, 5654, 3295) && Pad.WireErrors == 2, "byd resync by one byte at the packet type");
    feed(move, 3);
    Now += 40;
    feed(move + 3, 1);
    check(framed(3, 1, 1) && Pad.WireErrors == 2, "byd packet kept over 40 ms");
    feed(move, 3);
    Now += 41;
    FEED(back);
    check(framed(4, 1, 2) && at(0, 0, 5654, 3295) && Pad.WireErrors == 3, "byd partial packet dropped after 40 ms");
    feed(move, 2);
    Ps2PadInputLost(&Pad, 2);
    FEED(move);
    check(framed(5, 1, 1) && at(0, 0, 5676, 3262) && Pad.WireErrors == 5, "byd input lost");

#ifndef PS2_DOS9X
    byd_start();
    Ps2PadByteEpoch(&Pad, 0x0B, Now, 6);
    for (i = 0; i < 4; i++) Ps2PadByteEpoch(&Pad, stray[i], Now, 7);
    check(Got.frames == 1 && Pad.FrameEpoch == 7, "byd frame epoch after a resync");
    for (i = 0; i < 4; i++) Ps2PadByteEpoch(&Pad, move[i], Now, i < 2 ? 7 : 8);
    check(Pad.FrameEpoch == 0, "byd mixed frame epoch");
#else
    check(Got.reports == Pad.WirePackets && Got.bytes == 4, "byd raw reports");
#endif

    /* the engine's own packets */
    byd_start();
    famdev_touch(&Dev, 1, 500, 500, 60, 1);
    pump();
    check(framed(1, 1, 1) && Got.x[0] == 5588 && Got.y[0] == 3302, "byd model start");
    famdev_touch(&Dev, 1, 520, 480, 60, 0);
    pump();
    check(framed(2, 1, 0) && Got.x[0] > 5588 && Got.y[0] < 3302, "byd model motion");
}

#else

static void byd_off(void)
{
    byd_select(FAM_BYD);
    check(detect() == PS2PAD_NONE && !NSent && Pad.Probe.family == PS2PAD_BYD && Pad.Probe.status == WH_UNSUPPORTED &&
          strstr(Pad.Info, "not built in") != NULL && !strcmp(Pad.Name, "BYD") && Pad.Select == PS2PAD_BYD &&
          plain_after_reset(), "byd off: plain mouse, evidence says not built in");
}

#endif

/* ---- the other devices meet the new probes ---- */

static void order(void)
{
    static const struct { int family; wh_u8 found; const char *what; } dev[] = {
        { FAM_ALPS_V5, PS2PAD_ALPS, "alps-v5 still ALPS" },
        { FAM_ALPS_V7, PS2PAD_ALPS, "alps-v7 still ALPS" },
        { FAM_ELAN_V1, PS2PAD_ELANTECH, "elan-v1 still Elantech" },
        { FAM_SYN_OLD, PS2PAD_SYNAPTICS, "syn-old still Synaptics" }
    };
    unsigned i, k, opts;
    int alps, elan, ok;

    for (i = 0; i < sizeof(dev) / sizeof(dev[0]); i++) {
        fam(dev[i].family, 0, 0);
        detect();
        check(Pad.Probe.family == dev[i].found, dev[i].what);
    }
    for (k = 0; k < 2; k++) {
        opts = k ? FAM_OPT_NO_IMPS : 0;
        fam(FAM_PLAIN, opts, 0);
        TrackPoint = (int)k;
        ok = detect() == PS2PAD_NONE && Pad.Probe.status == WH_ABSENT && !Pad.Probe.family && !Pad.Name[0];
        check(ok, k ? "trackpoint meets every probe" : "plain mouse meets every probe");
        alps = SAID(AlpsE6);
        elan = SAID(ElanKnock);
        if (elan == alps + 2) elan = AFTER(ElanKnock, elan + 1);
#ifdef PS2_DOS9X
        ok = AFTER(Id00, 0) == 0 && elan > 0 && alps > elan;
#if PS2_FAM_CYPRESS
        ok &= COUNT(Id00) == 2 && AFTER(Id00, 1) == 10 && Sent[9] == 0xF6 && elan > 19 && Sent[19] == 0xF6;
#else
        ok &= COUNT(Id00) == 1;
#endif
#else
        ok = AFTER(Id00, 0) == 0 && alps > 0 && elan > alps;
#if PS2_FAM_CYPRESS
        ok &= COUNT(Id00) == 2 && AFTER(Id00, 1) == 9 && alps == 19;
#else
        ok &= COUNT(Id00) == 1 && alps == 10;
#endif
#endif
        check(ok, "probe order Synaptics, Cypress, then ALPS and Elantech");
#if PS2_FAM_SENTELIC
        check(ENDS(FspIdF6), "Sentelic probe is the last");
#else
        check(SAID(FspId) < 0, "no Sentelic probe");
#endif
        for (i = 0; i < NSent && Sent[i] != 0xE1 && Sent[i] != 0xE2; i++) {}
        check(i == NSent, "no TrackPoint command sent");
        check(plain_after_reset(), k ? "trackpoint still plain" : "plain mouse still plain");
        if (k) {
            WH_PS2_RESET r;

            wh_ps2_reset(&Io, &r);
            check(Io.Send(Io.Ctx, 0xE1) && Io.Read(Io.Ctx, 50) == 0x01 && Io.Read(Io.Ctx, 50) == 0x0E,
                  "trackpoint still answers read ID");
        }
    }
}

int main(void)
{
#if PS2_FAM_CYPRESS
    cyp_probe();
    cyp_packets();
#else
    cyp_off();
#endif
#if PS2_FAM_SENTELIC
    fsp_probe();
    fsp_relative();
    fsp_absolute();
#else
    fsp_off();
#endif
#if PS2_FAM_BYD
    byd_probe();
    byd_packets();
#else
    byd_off();
#endif
    order();
    printf("%d checks, %d failed\n", Checks, Fails);
    return Fails != 0;
}
