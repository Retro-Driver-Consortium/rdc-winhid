/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfamsynel.c - host fixtures of the older Synaptics absolute format
 * (synold.c) and Elantech hardware version 1 (elan_v1.c), record 0027
 * section 5: identification, set-up, packets, framing, failed probes and
 * set-ups, and the probe order of both builds.
 *
 * The command sequences and every packet byte here are worked out from Linux
 * v6.12 drivers/input/mouse/synaptics.c, synaptics.h, elantech.c and
 * elantech.h and written as literals; the fampad engine behind famdev.c only
 * answers the commands. A last check of each family decodes that engine's own
 * packets too.
 *
 *   python3 src/core/ps2/test/run-famsynel.py <new build directory>
 *
 * builds it for NT and for DOS/9x, with the two families on and off, and runs
 * the planted faults of famsynel-mutations.txt. A failed check prints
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
    LONG x[5], y[5];
    LONG minx, maxx, miny, maxy;
    ULONG flags;
    unsigned events, out;               /* pointer events and their last buttons */
    unsigned reports, bytes;            /* DOS/9x raw reports */
} Got;

static void frame(const PTP_TOUCH *t, ULONG n, UCHAR buttons)
{
    ULONG i;

    Got.frames++;
    Got.n = n;
    Got.buttons = buttons;
    for (i = 0; i < n && i < 5; i++) {
        Got.x[i] = t[i].X;
        Got.y[i] = t[i].Y;
    }
}

static void out(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    (void)Ctx; (void)Dx; (void)Dy; (void)Wheel; (void)Pan;
    Got.events++;
    Got.out = Buttons;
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
static PS2PAD *Bound;

ULONG Ps2DosTimeMs(void) { return Now; }

wh_s32 wh_ps2_bind_engine(PS2PAD *P, wh_u32 flags)
{
    Bound = P;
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

/* ---- the devices ---- */

#ifdef PS2_DOS9X
static PS2PAD Pad;
#endif
static FAMDEV Dev;
static PS2PAD_IO Raw, Io;

/* A pad with fixed replies, for the devices the fampad engine does not play:
   Status Request answers by the command before it. */
typedef struct {
    int kind;                           /* 1: sliced query, 2: F8 query, 3: E6 E6 E6 */
    int query;
    UCHAR r[3];
} REPLY;

static struct {
    const REPLY *replies;
    unsigned n;
    int f8, trackpoint;
    UCHAR hist[1024];
    unsigned nhist;
    UCHAR q[8];
    unsigned head, count;
    int arg, scale, rate, res;
} Scr;

/* Faults of the wire, for either device. */
static struct {
    int nack_at, nack_n;                /* refuse nack_n commands from this send on */
    int query;                          /* sliced query (or -2: any register read) changed below */
    int from, to;                       /* first and last such query that is changed */
    int seen;
    int cut;                            /* reply bytes lost */
    int set;                            /* replace the reply */
    UCHAR r[3];
    int left, at;
} Fault;

static UCHAR Sent[2048];
static unsigned NSent;

static int sliced_before(const UCHAR *h, unsigned n, int back)
{
    const UCHAR *p;

    if ((int)n < back + 9) return -1;
    p = h + n - back - 9;
    if (p[0] != 0xE6 || p[1] != 0xE8 || p[3] != 0xE8 || p[5] != 0xE8 || p[7] != 0xE8) return -1;
    return (p[2] << 6) | (p[4] << 4) | (p[6] << 2) | p[8];
}

static void scr_put(int b) { Scr.q[Scr.count++] = (UCHAR)b; }

static wh_u8 scr_send(void *ctx, wh_u8 b)
{
    unsigned i, n = Scr.nhist;
    int arg = Scr.arg;

    (void)ctx;
    Scr.head = Scr.count = 0;
    Scr.arg = 0;
    if (!arg && b == 0xF8 && !Scr.f8) return 0;
    if (!arg && (b == 0xE1 || b == 0xE2)) {
        if (!Scr.trackpoint || b == 0xE2) return 0;
        scr_put(0x01); scr_put(0x0E);
    }
    if (!arg && (b < 0xE6 && b != 0xE1)) return 0;
    if (arg == 0xE8) Scr.res = b;
    if (arg == 0xF3) Scr.rate = b;
    if (!arg) {
        switch (b) {
        case 0xE6: Scr.scale = 0; break;
        case 0xE7: Scr.scale = 1; break;
        case 0xE8: case 0xF3: case 0xF8: Scr.arg = b; break;
        case 0xF2: scr_put(0x00); break;
        case 0xF6: Scr.scale = 0; Scr.rate = 100; Scr.res = 2; break;
        case 0xFF:
            Scr.scale = 0; Scr.rate = 100; Scr.res = 2;
            scr_put(0xAA); scr_put(0x00);
            break;
        case 0xE9: {
            int q = sliced_before(Scr.hist, n, 0), kind = q >= 0 ? 1 : 0;

            if (n >= 2 && Scr.hist[n - 2] == 0xF8) { kind = 2; q = Scr.hist[n - 1]; }
            if (n >= 3 && Scr.hist[n - 1] == 0xE6 && Scr.hist[n - 2] == 0xE6 && Scr.hist[n - 3] == 0xE6) {
                kind = 3; q = 0;
            }
            if (!kind && n >= 8 && Scr.hist[n - 2] == 0xE8 && Scr.hist[n - 4] == 0xE8 &&
                Scr.hist[n - 6] == 0xE8 && Scr.hist[n - 8] == 0xE8) { kind = 1; q = 0; }
            for (i = 0; i < Scr.n; i++) {
                if (Scr.replies[i].kind == kind && Scr.replies[i].query == q) break;
            }
            if (i < Scr.n) {
                scr_put(Scr.replies[i].r[0]); scr_put(Scr.replies[i].r[1]); scr_put(Scr.replies[i].r[2]);
            } else {
                scr_put(Scr.scale ? 0x10 : 0x00); scr_put(Scr.res); scr_put(Scr.rate);
            }
            break;
        }
        }
    }
    if (Scr.nhist < sizeof(Scr.hist)) Scr.hist[Scr.nhist++] = b;
    return 1;
}

static int scr_read(void *ctx, wh_u32 ms)
{
    (void)ctx; (void)ms;
    return Scr.head < Scr.count ? Scr.q[Scr.head++] : -1;
}

static wh_u8 io_send(void *ctx, wh_u8 b)
{
    int q;

    (void)ctx;
    Fault.left = -1;
    if (Fault.nack_n && (int)NSent + 1 >= Fault.nack_at) {
        /* the device took the byte and its answer was lost */
        Fault.nack_n--;
        Sent[NSent++] = b;
        Raw.Send(Raw.Ctx, b);
        while (Raw.Read(Raw.Ctx, 0) >= 0) {
        }
        return 0;
    }
    if (b == 0xE9 && Fault.query != -1) {
        q = sliced_before(Sent, NSent, 0);
        if (Fault.query == -2 && sliced_before(Sent, NSent, 9) != 0x10) q = -1;
        if (q >= 0 && (Fault.query == -2 || q == Fault.query) && ++Fault.seen >= Fault.from &&
            Fault.seen <= Fault.to) {
            Fault.left = 3 - Fault.cut;
            Fault.at = 0;
        }
    }
    if (NSent < sizeof(Sent)) Sent[NSent++] = b;
    return Raw.Send(Raw.Ctx, b);
}

static int io_read(void *ctx, wh_u32 ms)
{
    int b;

    (void)ctx;
    if (!Fault.left) return -1;
    b = Raw.Read(Raw.Ctx, ms);
    if (Fault.left > 0) {
        Fault.left--;
        if (Fault.set && Fault.at < 3) b = Fault.r[Fault.at];
        Fault.at++;
    }
    return b;
}

static void open_wire(void)
{
    memset(&Fault, 0, sizeof(Fault));
    Fault.query = Fault.left = -1;
    Fault.from = 1;
    Fault.to = 1000;
    Io.Ctx = NULL;
    Io.Send = io_send;
    Io.Read = io_read;
    NSent = Stalls = 0;
    Now += 1000;
}

static void fam(int family, unsigned long fw)
{
    famdev_init(&Dev, family, 0, fw);
    famdev_io(&Dev, &Raw);
    open_wire();
}

static void script(const REPLY *r, unsigned n, int f8)
{
    memset(&Scr, 0, sizeof(Scr));
    Scr.replies = r;
    Scr.n = n;
    Scr.f8 = f8;
    Scr.rate = 100;
    Scr.res = 2;
    Raw.Ctx = NULL;
    Raw.Send = scr_send;
    Raw.Read = scr_read;
    open_wire();
}

static int detect(void)
{
    memset(&Got, 0, sizeof(Got));
    return Ps2PadDetect(&Pad, &Io, out, NULL);
}

/* the position of bytes in what was sent, from a start; -1 when absent */
static int sent_at(const UCHAR *b, unsigned n, unsigned from)
{
    unsigned i;

    for (i = from; i + n <= NSent; i++) {
        if (!memcmp(Sent + i, b, n)) return (int)i;
    }
    return -1;
}

static int ends_with(const UCHAR *b, unsigned n)
{
    return NSent >= n && !memcmp(Sent + NSent - n, b, n);
}

static void feed(const UCHAR *b, unsigned n)
{
    while (n--) Ps2PadByte(&Pad, *b++);
}

#define SAID(a) sent_at(a, sizeof(a), 0)
#define ENDS(a) ends_with(a, sizeof(a))
#define FEED(a) feed(a, sizeof(a))

/* the only contact, or the first of n equal ones */
static int contact(unsigned frames, unsigned n, LONG x, LONG y, unsigned buttons)
{
    unsigned i;

    if (Got.frames != frames || Got.n != n || Got.buttons != buttons) return 0;
    for (i = 0; i < n; i++) {
        if (Got.x[i] != x || Got.y[i] != y) return 0;
    }
    return 1;
}

/* After a probe the owner gives up on: Set Defaults, then a reset, tried
   again because a device left inside a command takes them as its argument;
   the device is then a plain mouse. */
static int plain_after_reset(void)
{
    WH_PS2_RESET r;
    int n = 0, tries;

    Fault.nack_n = 0;
    Fault.query = -1;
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

static const UCHAR ElanKnock[] = { 0xE6, 0xE6, 0xE6, 0xE9 };
static const UCHAR SynDetect[] = { 0xE8, 0x00, 0xE8, 0x00, 0xE8, 0x00, 0xE8, 0x00, 0xE9 };

/* ps2_sliced_command: E6, then the byte in two-bit steps from the top */
static const UCHAR SynMode[] = { 0xE6, 0xE8, 3, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xF3, 0x14 };          /* C0 */
#if PS2_FAM_SYN_OLD
static const UCHAR SynMode4[] = { 0xE6, 0xE8, 3, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xF3, 0x14 };         /* C4 */
#endif
static const UCHAR SynResolution[] = { 0xE6, 0xE8, 0, 0xE8, 0, 0xE8, 2, 0xE8, 0, 0xE9 };          /* 08 */
/* elantech_write_reg version 1: 11, register, value, then E6 */
static const UCHAR ElanCaps[] = { 0xE6, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 2, 0xE9 };               /* 02 */
#if !PS2_FAM_ELAN_V1
static const UCHAR ElanVersion[] = { 0xE6, 0xE8, 0, 0xE8, 0, 0xE8, 0, 0xE8, 1, 0xE9 };            /* 01 */
#endif
static const UCHAR ElanWrite[] = { 0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 1 };                    /* 11 */
#if PS2_FAM_ELAN_V1
static const UCHAR ElanSetup[] = {
    0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 1,   0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 0,         /* 11, 10 */
    0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 1, 0xE8, 2,   0xE6,                                             /* 16 */
    0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 1,   0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 1,         /* 11, 11 */
    0xE6, 0xE8, 2, 0xE8, 0, 0xE8, 3, 0xE8, 3,   0xE6,                                             /* 8F */
    0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 0,   0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 0, 0xE9    /* 10, 10 */
};
#endif

/* ---- the older Synaptics format ---- */

#if PS2_FAM_SYN_OLD

static void syn_start(void)
{
    fam(FAM_SYN_OLD, 0);
    check(detect() == PS2PAD_SYNAPTICS, "syn-old native");
    famdev_write(&Dev, 0xF4);
    famdev_drop(&Dev);
}

static void syn_probe(void)
{
#ifndef PS2_DOS9X
    unsigned n;
#endif
    int first, last;

    syn_start();
    check(ENDS(SynMode), "syn-old mode byte C0, last command");
    check(fam_native(&Dev.dev), "syn-old device absolute");
    check(Pad.Probe.status == WH_OK && Pad.Probe.family == PS2PAD_SYNAPTICS && Pad.Probe.version == 3 &&
          Pad.Probe.identity == 0x024713UL, "syn-old evidence");
    check(Got.minx == 1472 && Got.maxx == 5472 && Got.miny == 1408 && Got.maxy == 4448, "syn-old range");
    check(Got.flags == PTP_PAD_ONEFINGER && !Pad.Stick && !Pad.ClickPad && !Pad.Agm, "syn-old one finger, no guest port");
    check(Pad.SynMode == 0xC0, "syn-old mode kept for the poll rate");
    check(SAID(SynResolution) < 0, "syn-old no resolution query before version 4");
    check(SAID(ElanKnock) < 0, "syn-old found before the later probes");
    /* version 4: gestures off, and the resolution is asked */
    fam(FAM_SYN_OLD, 0x004714UL);
    check(detect() == PS2PAD_SYNAPTICS && ENDS(SynMode4), "syn-old version 4 mode byte C4");
    check(SAID(SynResolution) >= 0 && Pad.XRes == 0x55 && Pad.YRes == 0x40, "syn-old version 4 resolution");
    /* capability bits of a pad that claims W mode, a guest port and more */
    fam(FAM_SYN_OLD, 0);
    Fault.query = 0x02;
    Fault.set = 1;
    Fault.r[0] = 0x84; Fault.r[1] = 0x47; Fault.r[2] = 0x83;
    check(detect() == PS2PAD_SYNAPTICS && ENDS(SynMode) && !Pad.Stick && Got.flags == PTP_PAD_ONEFINGER,
          "syn-old never uses W mode or the guest port");
#ifndef PS2_DOS9X
    n = NSent;
    Ps2PadStarted(&Pad, &Io);
    check(NSent == n, "syn-old no guest command");
#endif
    /* the probe order: Synaptics detection first */
    fam(FAM_SYN_OLD, 0);
    detect();
    first = SAID(SynDetect);
    last = SAID(SynMode);
    check(first == 0 && last > first, "syn-old Synaptics probe is the first");
}

static void syn_packets(void)
{
    static const UCHAR left[] = { 0xF1, 0x0B, 0xB8, 0x88, 0x07, 0xD0 };     /* 3000, 2000, 200 */
    static const UCHAR right[] = { 0xD2, 0x0B, 0xB8, 0x80, 0x07, 0xD0 };    /* pressure 64 */
    static const UCHAR both[] = { 0xE3, 0x0B, 0xB8, 0x81, 0x07, 0xD0 };     /* pressure 129 */
    static const UCHAR lift[] = { 0xC0, 0x00, 0x00, 0x80, 0x00, 0x00 };
    static const UCHAR z30[] = { 0xC0, 0x0B, 0xB8, 0x9E, 0x07, 0xD0 };
    static const UCHAR z31[] = { 0xC0, 0x0B, 0xB8, 0x9F, 0x07, 0xD0 };
    static const UCHAR z25[] = { 0xC0, 0x0B, 0xB8, 0x99, 0x07, 0xD0 };
    static const UCHAR z24[] = { 0xC0, 0x0B, 0xB8, 0x98, 0x07, 0xD0 };
    static const UCHAR wbits[] = { 0xF4, 0x8B, 0xB8, 0x88, 0x87, 0xD0 };    /* old W bits, byte 4 bit 7 */
    static const UCHAR edge[] = { 0xF0, 0x1F, 0xF0, 0x88, 0x1F, 0xF0 };     /* 8176, 8176 */
    static const UCHAR wrapy[] = { 0xF0, 0x0B, 0xB8, 0x88, 0x1F, 0xFE };    /* y = 8190 */
    static const UCHAR wrapx[] = { 0xF0, 0x1F, 0xF1, 0x88, 0x07, 0xD0 };    /* x = 8177 */
    static const UCHAR x1[] = { 0xF0, 0x00, 0x01, 0x88, 0x07, 0xD0 };
    static const UCHAR x2[] = { 0xF0, 0x00, 0x02, 0x88, 0x07, 0xD0 };
    static const UCHAR guest[] = { 0xC4, 0x08, 0x05, 0x84, 0x05, 0x05 };

    syn_start();
    FEED(left);
    check(contact(1, 1, 3000, 1408 + 4448 - 2000, 1), "syn-old one finger with left button");
    check(Got.out == 1, "syn-old left button out");
    FEED(right);
    check(contact(2, 1, 3000, 3856, 2), "syn-old pressure bits of byte 0, right button");
    FEED(both);
    check(contact(3, 1, 3000, 3856, 3), "syn-old both buttons");
    FEED(lift);
    check(contact(4, 0, 0, 0, 0) && Got.out == 0, "syn-old lift");
    FEED(z30);
    check(contact(5, 0, 0, 0, 0), "syn-old pressure 30 does not touch");
    FEED(z31);
    check(contact(6, 1, 3000, 3856, 0), "syn-old pressure 31 touches");
    FEED(z25);
    check(contact(7, 1, 3000, 3856, 0), "syn-old pressure 25 stays");
    FEED(z24);
    check(contact(8, 0, 0, 0, 0), "syn-old pressure 24 lifts");
    FEED(wbits);
    check(contact(9, 1, 3000, 3856, 0), "syn-old W bits are not position or buttons");
    FEED(edge);
    check(contact(10, 1, 6143, 5856 - 6143, 0), "syn-old 8176 is the axis maximum");
    FEED(wrapy);
    check(contact(11, 1, 3000, 5856 + 2, 0), "syn-old wrapped y is negative");
    FEED(wrapx);
    check(contact(12, 0, 0, 0, 0), "syn-old wrapped x is no contact");
    FEED(x2);
    check(contact(13, 1, 2, 3856, 0), "syn-old x 2 is a contact");
    FEED(x1);
    check(contact(14, 0, 0, 0, 0), "syn-old x 1 is no contact");
    FEED(guest);
    check(Got.frames == 15 && Pad.StickButtons == 0, "syn-old no pass-through packets");
    check(Pad.WirePackets == 15 && Pad.WireErrors == 0, "syn-old wire counters");
#ifdef PS2_DOS9X
    check(Got.reports == 15 && Got.bytes == 6, "syn-old raw reports");
#endif
}

static void syn_framing(void)
{
    static const UCHAR good[] = { 0xF1, 0x0B, 0xB8, 0x88, 0x07, 0xD0 };
    static const UCHAR bad0[] = { 0x90 };                       /* the new format's byte 0 */
    static const UCHAR bad1[] = { 0xF1, 0x2B };
    static const UCHAR bad1b[] = { 0xF1, 0x4B };
    static const UCHAR bad3[] = { 0xF1, 0x0B, 0x38, 0xC8 };     /* the new format's byte 3 */
    static const UCHAR bad4[] = { 0xF1, 0x0B, 0x38, 0x88, 0x27 };

    syn_start();
    FEED(bad0);
    check(Pad.Count == 0 && Pad.WireErrors == 1, "syn-old byte 0 refused");
    FEED(bad1);
    check(Pad.Count == 0 && Pad.WireErrors == 3, "syn-old byte 1 bit 5 refused");
    FEED(bad1b);
    check(Pad.Count == 0 && Pad.WireErrors == 5, "syn-old byte 1 bit 6 refused");
    /* C8 may start a packet, so only three bytes go */
    FEED(bad3);
    check(Pad.Count == 1 && Pad.WireErrors == 8, "syn-old byte 3 refused, resync by one byte");
    Ps2PadInputLost(&Pad, 0);
    FEED(bad4);
    check(Pad.Count == 0 && Pad.WireErrors == 13, "syn-old byte 4 refused");
    check(Got.frames == 0, "syn-old nothing decoded from bad bytes");
#ifndef PS2_DOS9X
    check(Pad.Resyncs == 13, "syn-old resyncs counted");
#endif
    /* the first byte lost: D0 looks like a start, the next F1 shows it is not */
    syn_start();
    feed(good + 1, 5);
    check(Pad.Count == 1 && Pad.WireErrors == 4, "syn-old candidate after a lost byte");
    FEED(good);
    check(contact(1, 1, 3000, 3856, 1) && Pad.WireErrors == 5, "syn-old in step after one byte");
    /* a gap */
    feed(good, 3);
    Now += 40;
    feed(good + 3, 3);
    check(Got.frames == 2 && Pad.WireErrors == 5, "syn-old 40 ms inside a packet is kept");
    feed(good, 3);
    Now += 41;
    FEED(good);
    check(Got.frames == 3 && Got.x[0] == 3000 && Pad.WireErrors == 6 && Pad.Count == 0,
          "syn-old partial packet dropped after 40 ms");
    /* lost input */
    feed(good, 4);
    Ps2PadInputLost(&Pad, 2);
    check(Pad.Count == 0 && Pad.WireErrors == 8, "syn-old lost input drops the partial packet");
    FEED(good);
    check(contact(4, 1, 3000, 3856, 1), "syn-old packet after lost input");
}

static void syn_failures(void)
{
    static const int query[] = { 0x00, 0x03, 0x02 };
    unsigned i, n;

    /* a set-up command refused: the last sliced step, then F3, then its 14 */
    fam(FAM_SYN_OLD, 0);
    detect();
    n = NSent;
    for (i = 0; i < 3; i++) {
        fam(FAM_SYN_OLD, 0);
        Fault.nack_at = (int)(n - i);
        Fault.nack_n = 1;
        check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_IO &&
              Pad.Probe.family == PS2PAD_SYNAPTICS, "syn-old failed set-up is no pad");
        check(NSent == n - i, "syn-old failed set-up stops probing");
        check(!strcmp(Pad.Info, "Synaptics with the old absolute format: set-up failed, relative mode"),
              "syn-old failed set-up reason");
        check(plain_after_reset(), "syn-old plain after a failed set-up");
    }
    /* a query cut short: as for the newer pads */
    for (i = 0; i < 3; i++) {
        fam(FAM_SYN_OLD, 0);
        Fault.query = query[i];
        Fault.cut = 1;
        check(detect() == PS2PAD_NONE && Pad.Probe.reply_missing == 1 && SAID(SynMode) < 0 &&
              Sent[NSent - 1] == 0xE9, "syn-old failed query ends the probe");
        check(plain_after_reset(), "syn-old plain after a failed query");
    }
    fam(FAM_SYN_OLD, 0);
    Fault.query = 0x02;
    Fault.set = 1;
    Fault.r[1] = 0x46;
    check(detect() == PS2PAD_NONE && SAID(SynMode) < 0, "syn-old submodel other than 47h stays plain");
}

static void syn_model(void)
{
    int x0, x1, y0, y1;

    syn_start();
    fam_range(&Dev.dev, &x0, &x1, &y0, &y1);
    famdev_touch(&Dev, 1, 250, 750, 100, 2);
    while (fam_pending(&Dev.dev)) Ps2PadByte(&Pad, (UCHAR)famdev_byte(&Dev));
    check(contact(1, 1, x0 + (x1 - x0) / 4, y0 + (y1 - y0) * 3 / 4, 2), "syn-old model packet");
    check(plain_after_reset(), "syn-old plain after a reset");
}
#else
static void syn_off(void)
{
    fam(FAM_SYN_OLD, 0);
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_UNSUPPORTED &&
          Pad.Probe.family == PS2PAD_SYNAPTICS && Pad.Probe.identity == 0x024713UL, "syn-old off: recognised, not served");
    check(!strcmp(Pad.Info, "Synaptics with the old absolute format: relative mode"), "syn-old off: reason");
    check(ENDS(ElanCaps), "syn-old off: no mode command, no later probe");      /* the same query 02 */
    check(plain_after_reset(), "syn-old off: plain mouse");
}
#endif

/* ---- Elantech v1 ---- */

/* The E6 report of the ALPS probe (after E8 00) has the bytes of the knock. */
static void elan_order(void)
{
    int syn = SAID(SynDetect), first = SAID(ElanKnock), next;

    next = first < 0 ? -1 : sent_at(ElanKnock, sizeof(ElanKnock), (unsigned)first + 1);
#ifdef PS2_DOS9X
    check(syn == 0 && first > syn && Sent[first - 1] == 0xF6 && next < 0, "elan-v1 DOS and 9x probe order");
#else
    check(syn == 0 && first > syn && Sent[first - 2] == 0xE8 && Sent[first - 1] == 0x00 &&
          next > first && Sent[next - 2] == 0xF6 && Sent[next - 1] == 0xF5, "elan-v1 NT probe order");
#endif
}

#if PS2_FAM_ELAN_V1

static void elan_start(unsigned long fw)
{
    fam(FAM_ELAN_V1, fw);
    check(detect() == PS2PAD_ELANTECH, "elan-v1 native");
    famdev_write(&Dev, 0xF4);
    famdev_drop(&Dev);
}

static void elan_probe(void)
{
    static const struct { unsigned long fw; int version; } select[] = {
        { 0x010000UL, 1 }, { 0x01FFFFUL, 1 }, { 0x020000UL, 1 }, { 0x020022UL, 1 }, { 0x02002FUL, 1 },
        { 0x020030UL, 2 }, { 0x0205FFUL, 2 }, { 0x020600UL, 1 }, { 0x020601UL, 2 }
    };
    unsigned i;
    int caps;

    elan_start(0x020001UL);
    caps = SAID(ElanCaps);
    check(ENDS(ElanSetup), "elan-v1 registers 10 and 11 and the read back");
    check(caps > 0 && caps + sizeof(ElanCaps) + sizeof(ElanSetup) == NSent, "elan-v1 capabilities before the set-up");
    check(fam_native(&Dev.dev) && fam_reg(&Dev.dev, 0x10) == 0x16 && fam_reg(&Dev.dev, 0x11) == 0x8F,
          "elan-v1 device registers");
    check(Pad.Probe.status == WH_OK && Pad.Probe.family == PS2PAD_ELANTECH && Pad.Probe.version == 1 &&
          Pad.Probe.identity == 0x020001UL, "elan-v1 evidence");
    check(Got.minx == 32 && Got.maxx == 544 && Got.miny == 32 && Got.maxy == 352 && !Got.flags, "elan-v1 range");
    check(Pad.PktSize == 4 && !Pad.Stick && !Pad.ClickPad, "elan-v1 4-byte packets");
    elan_order();
    check(!Stalls, "elan-v1 no wait in a clean set-up");
#ifndef PS2_DOS9X
    check(!strcmp(Pad.Name, "Elantech v1") &&
          !strcmp(Pad.Info, "Elantech v1, firmware 020001, caps 00 00 00, x 32..544 y 32..352"), "elan-v1 name");
    fam(FAM_ELAN_V1, 0);
    memset(&Got, 0, sizeof(Got));
    check(Ps2PadDetectSynchronized(&Pad, &Io, out, NULL) == PS2PAD_ELANTECH && ENDS(ElanSetup),
          "elan-v1 synchronized probe");
#endif
    for (i = 0; i < sizeof(select) / sizeof(select[0]); i++) {
        fam(FAM_ELAN_V1, select[i].fw);
        detect();
        check(Pad.Probe.version == select[i].version && Pad.Probe.identity == select[i].fw &&
              (SAID(ElanWrite) >= 0) == (select[i].version == 1), "elan-v1 selected by firmware");
    }
}

/* firmware 2.0 on: n1 n0 p2 p1 1 p3 R L; parity 1 for an even count */
static void elan_packets_new(void)
{
    static const UCHAR one[] = { 0x48, 0x04, 0x2C, 0xC8 };          /* 300, 200 */
    static const UCHAR parity2[] = { 0x68, 0x04, 0x03, 0x01 };      /* only p2 set: 259, 1 */
    static const UCHAR parity1[] = { 0x5A, 0x05, 0x01, 0x01 };      /* only p1 set: 257, 257, right */
    static const UCHAR two[] = { 0xBD, 0x05, 0xFF, 0x03 };          /* 511, 259, left, p3 set */
    static const UCHAR three[] = { 0xC8, 0x04, 0x2C, 0xC8 };
    static const UCHAR lift[] = { 0x3C, 0x00, 0x00, 0x00 };
    static const UCHAR top[] = { 0x7F, 0x0F, 0xFF, 0xFF };          /* 1023, 1023 */

    elan_start(0x020000UL);
    FEED(one);
    check(contact(1, 1, 300, 352 - 200, 0), "elan-v1 one finger, firmware 2.0");
    FEED(parity2);
    check(contact(2, 1, 259, 351, 0), "elan-v1 p2 is bit 5 from firmware 2.0");
    FEED(parity1);
    check(contact(3, 1, 257, 95, 2) && Got.out == 2, "elan-v1 p1 is bit 4 from firmware 2.0, right button");
    FEED(two);
    check(contact(4, 2, 511, 93, 1), "elan-v1 two fingers, left button");
    check(Got.out == 1, "elan-v1 the parity bit is no middle button");
    FEED(three);
    check(contact(5, 3, 300, 152, 0), "elan-v1 three fingers");
    FEED(lift);
    check(contact(6, 0, 0, 0, 0) && Got.out == 0, "elan-v1 lift");
    FEED(top);
    check(contact(7, 1, 1023, 352 - 1023, 3), "elan-v1 ten-bit position, both buttons");
    check(Pad.WirePackets == 7 && Pad.WireErrors == 0, "elan-v1 wire counters");
#ifdef PS2_DOS9X
    check(Got.reports == 7 && Got.bytes == 4, "elan-v1 raw reports");
#endif
}

/* before firmware 2.0: D U p1 p2 1 p3 R L, and f 0 th tw x9 x8 y9 y8 */
static void elan_packets_old(void)
{
    static const UCHAR one[] = { 0x28, 0x84, 0x2C, 0xC8 };          /* 300, 200 */
    static const UCHAR two[] = { 0x09, 0x94, 0x2C, 0xC8 };
    static const UCHAR three[] = { 0x0A, 0xA4, 0x2C, 0xC8 };
    static const UCHAR parity2[] = { 0x18, 0x85, 0x03, 0x01 };      /* only p2 set: 259, 257 */
    static const UCHAR lift[] = { 0x3C, 0x00, 0x00, 0x00 };
    static const UCHAR up[] = { 0x7C, 0x00, 0x00, 0x00 };
    static const UCHAR down[] = { 0xBC, 0x00, 0x00, 0x00 };
    static const UCHAR downleft[] = { 0xBD, 0x00, 0x00, 0x00 };
    unsigned e;

    elan_start(0x01FFFFUL);
    FEED(one);
    check(contact(1, 1, 300, 152, 0), "elan-v1 one finger, firmware 1");
    FEED(two);
    check(contact(2, 2, 300, 152, 1), "elan-v1 two fingers, firmware 1");
    FEED(three);
    check(contact(3, 3, 300, 152, 2), "elan-v1 three fingers, firmware 1");
    FEED(parity2);
    check(contact(4, 1, 259, 95, 0), "elan-v1 p2 is bit 4 before firmware 2.0");
    FEED(lift);
    e = Got.events;
    FEED(up);
    FEED(down);
    check(contact(7, 0, 0, 0, 0) && Got.events == e && Got.out == 0, "elan-v1 no rocker without its capability");
    /* the rocker */
    fam(FAM_ELAN_V1, 0x010000UL);
    Fault.query = 0x02;
    Fault.set = 1;
    Fault.r[0] = 0x04;
    check(detect() == PS2PAD_ELANTECH && Pad.ECap[0] == 0x04, "elan-v1 rocker capability");
    FEED(up);
    check(Got.frames == 1 && Got.n == 0 && Got.out == 16, "elan-v1 rocker up is forward");
    FEED(down);
    check(Got.out == 8, "elan-v1 rocker down is back");
    FEED(downleft);
    check(Got.out == 9 && Got.buttons == 1, "elan-v1 rocker held with the left button");
    e = Got.events;
    FEED(downleft);
    check(Got.events == e, "elan-v1 held rocker sends no event");
    FEED(lift);
    check(Got.out == 0, "elan-v1 rocker released");
    /* the same bits count fingers from 2.0 on */
    fam(FAM_ELAN_V1, 0x020000UL);
    Fault.query = 0x02;
    Fault.set = 1;
    Fault.r[0] = 0x04;
    detect();
    FEED(up);
    check(Got.n == 1 && Got.out == 0, "elan-v1 no rocker from firmware 2.0");
}

static void elan_jumpy(unsigned long fw, int jumpy)
{
    static const UCHAR one[] = { 0x4B, 0x04, 0x2C, 0xC8 };          /* both buttons */
    static const UCHAR two[] = { 0x88, 0x04, 0x2C, 0xC8 };
    static const UCHAR lift[] = { 0x3C, 0x00, 0x00, 0x00 };
    unsigned hold = jumpy ? 2 : 0;

    elan_start(fw);
    FEED(one);
    check(Got.frames == (jumpy ? 0u : 1u) && Pad.WirePackets == 1, "elan-v1 first one-finger report held back");
    FEED(one);
    FEED(one);
    check(Got.frames == 3 - hold && Got.out == 3, "elan-v1 third one-finger report delivered");
    FEED(one);
    check(Got.frames == 4 - hold, "elan-v1 later reports delivered");
    FEED(two);
    FEED(one);
    FEED(one);
    FEED(one);
    check(Got.frames == 8 - 2 * hold, "elan-v1 two fingers start the count again");
    FEED(lift);
    FEED(one);
    FEED(one);
    check(Got.frames == 11 - 3 * hold, "elan-v1 a lift starts the count again");
    FEED(one);
    Ps2PadInputLost(&Pad, 1);
    FEED(one);
    FEED(one);
    FEED(one);
    check(Got.frames == 15 - 4 * hold, "elan-v1 lost input starts the count again");
    feed(lift + 1, 1);
    FEED(one);
    FEED(one);
    FEED(one);
    check(Got.frames == 18 - 5 * hold && Pad.Resyncs == 1, "elan-v1 a refused byte starts the count again");
    feed(one, 2);
    Now += 41;
    FEED(one);
    FEED(one);
    FEED(one);
    check(Got.frames == 21 - 6 * hold && !Pad.Count, "elan-v1 a dropped partial packet starts the count again");
}

static void elan_framing(void)
{
    static const UCHAR good[] = { 0x48, 0x04, 0x2C, 0xC8 };
    static const UCHAR bad1[] = { 0x48, 0x05, 0x2C, 0xC8 };         /* one bit of each byte wrong */
    static const UCHAR bad2[] = { 0x48, 0x04, 0x2D, 0xC8 };
    static const UCHAR bad3[] = { 0x48, 0x04, 0x2C, 0xC9 };
    static const UCHAR *const bad[] = { bad1, bad2, bad3 };
    static const char *const name[] = { "elan-v1 p1 checked", "elan-v1 p2 checked", "elan-v1 p3 checked" };
    static const UCHAR stray[] = { 0x00 };
    unsigned i;

    for (i = 0; i < 3; i++) {
        elan_start(0x020000UL);
        feed(bad[i], 4);
        check(Got.frames == 0 && Pad.Count == 3 && Pad.WireErrors == 1 && Pad.Resyncs == 1 &&
              Pad.Pkt[0] == bad[i][1], name[i]);
    }
    elan_start(0x020000UL);
    FEED(stray);
    FEED(good);
    check(contact(1, 1, 300, 152, 0) && Pad.Count == 0 && Pad.WireErrors == 1, "elan-v1 in step after one byte");
    feed(good, 2);
    Now += 40;
    feed(good + 2, 2);
    check(Got.frames == 2 && Pad.WireErrors == 1, "elan-v1 40 ms inside a packet is kept");
    feed(good, 2);
    Now += 41;
    FEED(good);
    check(contact(3, 1, 300, 152, 0) && Pad.WireErrors == 2 && Pad.Count == 0,
          "elan-v1 partial packet dropped after 40 ms");
    feed(good, 3);
    Ps2PadInputLost(&Pad, 2);
    check(Pad.Count == 0 && Pad.WireErrors == 4, "elan-v1 lost input drops the partial packet");
    FEED(good);
    check(contact(4, 1, 300, 152, 0), "elan-v1 packet after lost input");
}

static int elan_failed(int status)
{
    return Pad.Probe.status == status && Pad.Probe.family == PS2PAD_ELANTECH && Pad.Probe.version == 1 &&
           !strcmp(Pad.Info, "Elantech v1 (firmware 020000): set-up failed, relative mode") &&
           Sent[NSent - 1] != 0xF6;
}

static void elan_failures(void)
{
    static const UCHAR read[] = { 0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 0, 0xE6, 0xE8, 0, 0xE8, 1, 0xE8, 0, 0xE8, 0 };
    unsigned n;

    fam(FAM_ELAN_V1, 0);
    detect();
    n = NSent;
    /* the capability query refused, and cut short */
    fam(FAM_ELAN_V1, 0);
    Fault.nack_at = (int)(n - sizeof(ElanSetup));
    Fault.nack_n = 1;
    check(detect() == PS2PAD_NONE && elan_failed(WH_IO) && SAID(ElanWrite) < 0, "elan-v1 failed capability query");
    check(plain_after_reset(), "elan-v1 plain after a failed query");
    fam(FAM_ELAN_V1, 0);
    Fault.query = 0x02;
    Fault.cut = 2;
    check(detect() == PS2PAD_NONE && elan_failed(WH_PENDING) && Pad.Probe.reply_missing == 2 && ENDS(ElanCaps),
          "elan-v1 short capability reply ends the probe");
    /* each register write refused at its closing E6 */
    fam(FAM_ELAN_V1, 0);
    Fault.nack_at = (int)(n - sizeof(ElanSetup) + 28);
    Fault.nack_n = 1;
    check(detect() == PS2PAD_NONE && elan_failed(WH_IO) && NSent == (unsigned)Fault.nack_at, "elan-v1 failed write of register 10");
    check(plain_after_reset(), "elan-v1 plain after a failed set-up");
    fam(FAM_ELAN_V1, 0);
    Fault.nack_at = (int)(n - sizeof(ElanSetup) + 56);
    Fault.nack_n = 1;
    check(detect() == PS2PAD_NONE && elan_failed(WH_IO) && NSent == (unsigned)Fault.nack_at, "elan-v1 failed write of register 11");
    check(plain_after_reset(), "elan-v1 plain after a failed set-up");
    /* the pad keeps the absolute bit clear */
    fam(FAM_ELAN_V1, 0);
    Fault.query = -2;
    Fault.set = 1;
    Fault.r[0] = 0x12;
    check(detect() == PS2PAD_NONE && elan_failed(WH_UNSUPPORTED) && ENDS(ElanSetup), "elan-v1 pad refuses absolute mode");
    check(plain_after_reset(), "elan-v1 plain after refusing absolute mode");
    /* the read back refused once, then for good */
    fam(FAM_ELAN_V1, 0);
    Fault.nack_at = (int)n;
    Fault.nack_n = 1;
    check(detect() == PS2PAD_ELANTECH && Stalls == 1 && NSent == n + sizeof(read) + 1, "elan-v1 read back tried again");
    fam(FAM_ELAN_V1, 0);
    Fault.nack_at = (int)n;
    Fault.nack_n = 100;
    check(detect() == PS2PAD_NONE && elan_failed(WH_IO) && Stalls == 4, "elan-v1 read back given up after five tries");
    check(plain_after_reset(), "elan-v1 plain after a failed set-up");
    /* a short read back owns its missing bytes */
    fam(FAM_ELAN_V1, 0);
    Fault.query = -2;
    Fault.cut = 2;
    check(detect() == PS2PAD_NONE && elan_failed(WH_PENDING) && Pad.Probe.reply_missing == 2 &&
          Pad.Probe.route_uncertain && NSent == n && !Stalls, "elan-v1 short read back sends nothing more");
}

static void elan_model(unsigned long fw)
{
    int x0, x1, y0, y1, n;

    for (n = 1; n <= 3; n++) {
        elan_start(fw);
        fam_range(&Dev.dev, &x0, &x1, &y0, &y1);
        famdev_touch(&Dev, n, 250, 750, 100, 1);
        while (fam_pending(&Dev.dev)) Ps2PadByte(&Pad, (UCHAR)famdev_byte(&Dev));
        check(contact(1, (unsigned)n, x0 + (x1 - x0) / 4, y0 + (y1 - y0) * 3 / 4, 1), "elan-v1 model packet");
    }
    check(plain_after_reset(), "elan-v1 plain after a reset");
}
#else
static void elan_off(void)
{
    fam(FAM_ELAN_V1, 0);
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_UNSUPPORTED &&
          Pad.Probe.family == PS2PAD_ELANTECH && Pad.Probe.version == 1 && Pad.Probe.identity == 0x020000UL,
          "elan-v1 off: recognised, not served");
    check(ENDS(ElanVersion), "elan-v1 off: no register write, no later probe");
#ifndef PS2_DOS9X
    check(!strcmp(Pad.Info, "Elantech v1 (firmware 020000): relative mode"), "elan-v1 off: reason");
#endif
    elan_order();
    check(plain_after_reset(), "elan-v1 off: plain mouse");
}
#endif

/* ---- the devices that must not change ---- */

/* elantech_query_info and elantech_set_absolute_mode for versions 2 to 4 */
static const REPLY SynNew[] = {
    { 1, 0x00, { 0x01, 0x47, 0x18 } },          /* version 8.1 */
    { 1, 0x01, { 0x00, 0x00, 0x00 } },
    { 1, 0x02, { 0x80, 0x47, 0x03 } },          /* extended, multifinger, palm */
    { 1, 0x03, { 0x01, 0x00, 0xB1 } },          /* new absolute format */
    { 1, 0x08, { 0x55, 0x80, 0x40 } }
};
static const REPLY SynNew3[] = {                /* version 3.5 with the new format */
    { 1, 0x00, { 0x05, 0x47, 0x13 } },
    { 1, 0x02, { 0x00, 0x47, 0x00 } },
    { 1, 0x03, { 0x01, 0x00, 0x81 } },
    { 1, 0x08, { 0x55, 0x80, 0x40 } }
};
static const REPLY Elan2[] = {
    { 3, 0, { 0x3C, 0x03, 0xC8 } }, { 1, 0x00, { 0x00, 0x00, 0x00 } },
    { 1, 0x01, { 0x02, 0x08, 0x00 } }, { 1, 0x02, { 0x00, 0x12, 0x0D } }, { 2, 0x10, { 0x54, 0x00, 0x00 } }
};
static const REPLY Elan3[] = {
    { 3, 0, { 0x3C, 0x03, 0xC8 } }, { 1, 0x00, { 0x00, 0x00, 0x00 } },
    { 1, 0x01, { 0x15, 0x06, 0x00 } }, { 2, 0x02, { 0x00, 0x14, 0x0A } }, { 2, 0x03, { 0x00, 0x00, 0x00 } },
    { 2, 0x00, { 0x7B, 0xB8, 0xD0 } }, { 2, 0x10, { 0x0B, 0x00, 0x00 } }
};
static const REPLY Elan4[] = {
    { 3, 0, { 0x3C, 0x03, 0xC8 } }, { 1, 0x00, { 0x00, 0x00, 0x00 } },
    { 1, 0x01, { 0x46, 0x1F, 0x01 } }, { 2, 0x02, { 0x00, 0x10, 0x0A } }, { 2, 0x03, { 0x00, 0x00, 0x00 } },
    { 2, 0x04, { 0x00, 0x42, 0x02 } }, { 2, 0x00, { 0x7B, 0xB8, 0xD0 } }
};

#define SCRIPT(r, f8) script(r, sizeof(r) / sizeof((r)[0]), f8)

static void others(void)
{
    static const UCHAR mode[] = { 0xE6, 0xE8, 3, 0xE8, 0, 0xE8, 1, 0xE8, 1, 0xF3, 0x14 };         /* C5 */
    static const UCHAR touch[] = { 0x91, 0xBB, 0x3C, 0xC1, 0xB8, 0xB8 };    /* 3000, 3000, 60, w 4, left */
    static const UCHAR old[] = { 0xF1, 0x0B, 0xB8, 0x88, 0x07, 0xD0 };
    static const UCHAR v2[] = { 0xF8, 0x11, 0xF8, 0x10, 0xF8, 0x54, 0xE6, 0xF8, 0x11, 0xF8, 0x11, 0xF8, 0x88, 0xE6,
                                0xF8, 0x11, 0xF8, 0x21, 0xF8, 0x60, 0xE6, 0xF8, 0x10, 0xF8, 0x10, 0xE9 };
    static const UCHAR v3[] = { 0xF8, 0x00, 0xF8, 0x10, 0xF8, 0x0B, 0xE6, 0xF8, 0x00, 0xF8, 0x10, 0xE9 };
    static const UCHAR v4[] = { 0xF8, 0x00, 0xF8, 0x07, 0xF8, 0x00, 0xF8, 0x01, 0xE6 };
    static const UCHAR one2[] = { 0x44, 0x01, 0x2C, 0x02, 0x00, 0xC8 };     /* one finger, 300, 200 */
    static const UCHAR part[] = { 0x44, 0x01, 0x2C };

    SCRIPT(SynNew, 0);
    check(detect() == PS2PAD_SYNAPTICS && !Pad.Ver && ENDS(mode) && Pad.XRes == 0x55, "new Synaptics format set-up unchanged");
    check(SAID(ElanKnock) < 0, "new Synaptics format found first");
    FEED(touch);
    check(contact(1, 1, 3000, 1408 + 4448 - 3000, 1), "new Synaptics format packets unchanged");
    FEED(old);
    check(Got.frames == 1 && Pad.WireErrors, "new Synaptics format refuses old packets");
    SCRIPT(SynNew3, 0);
    check(detect() == PS2PAD_SYNAPTICS && !Pad.Ver && ENDS(SynMode) && SAID(SynResolution) >= 0,
          "new Synaptics format before version 4 unchanged");
    SCRIPT(Elan2, 1);
    check(detect() == PS2PAD_ELANTECH && Pad.Ver == 2 && Pad.PktSize == 6 && ENDS(v2) && SAID(ElanWrite) < 0,
          "Elantech v2 set-up unchanged");
    check(Got.maxx == 1152 && Got.maxy == 768 && Got.flags == PTP_PAD_SEMIMT, "Elantech v2 range unchanged");
    FEED(one2);
    check(contact(1, 1, 300, 768 - 200, Got.buttons), "Elantech v2 packets unchanged");
#ifndef PS2_DOS9X
    FEED(part);
    Now += 100;
    feed(one2 + 3, 3);
    check(contact(2, 1, 300, 568, Got.buttons) && !Pad.WireErrors, "Elantech v2 has no gap on NT");
#else
    (void)part;
#endif
    SCRIPT(Elan3, 1);
    check(detect() == PS2PAD_ELANTECH && Pad.Ver == 3 && Pad.PktSize == 6 && ENDS(v3) && SAID(ElanWrite) < 0,
          "Elantech v3 set-up unchanged");
    SCRIPT(Elan4, 1);
    check(detect() == PS2PAD_ELANTECH && Pad.Ver == 4 && Pad.PktSize == 6 && ENDS(v4) && SAID(ElanWrite) < 0,
          "Elantech v4 set-up unchanged");
}

static void mice(void)
{
    /* a mouse that also answers the Elantech knock: elantech_is_signature_valid */
    static const REPLY rate[] = { { 3, 0, { 0x3C, 0x03, 0xC8 } }, { 1, 0x01, { 0x02, 0x02, 0x64 } } };
    int b;

    fam(FAM_PLAIN, 0);
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_ABSENT && !Pad.Probe.family, "plain mouse stays plain");
    check(SAID(ElanWrite) < 0 && SAID(SynMode) < 0 && SAID(ElanKnock) >= 0, "plain mouse gets no set-up");
    check(plain_after_reset(), "plain mouse packets");
    script(NULL, 0, 0);
    Scr.trackpoint = 1;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_ABSENT && !Pad.Probe.family, "TrackPoint stays plain");
    check(SAID(ElanWrite) < 0 && SAID(SynMode) < 0, "TrackPoint gets no set-up");
    b = Io.Send(NULL, 0xE1) && Io.Read(NULL, 50) == 0x01 && Io.Read(NULL, 50) == 0x0E;
    check(b, "TrackPoint still answers its read-ID");
    SCRIPT(rate, 0);
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_ABSENT && SAID(ElanWrite) < 0,
          "mouse with the Elantech knock and a plain status stays plain");
}

int main(void)
{
#if PS2_FAM_SYN_OLD
    syn_probe();
    syn_packets();
    syn_framing();
    syn_failures();
    syn_model();
#else
    syn_off();
#endif
#if PS2_FAM_ELAN_V1
    elan_probe();
    elan_packets_new();
    elan_packets_old();
    elan_jumpy(0x020022UL, 1);
    elan_jumpy(0x020600UL, 1);
    elan_jumpy(0x020021UL, 0);
    elan_framing();
    elan_failures();
    elan_model(0x020000UL);
    elan_model(0x010000UL);
#else
    elan_off();
#endif
    others();
    mice();
    printf("tfamsynel: %d checks, %d failed\n", Checks, Fails);
    return Fails ? 1 : 0;
}
