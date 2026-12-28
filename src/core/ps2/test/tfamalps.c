/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfamalps.c - ALPS v1, v4, v6 and v8 pads through the PS/2 pad core (record
 * 0027 section 4), and v3, v5 and v7 where a host turns them on. The pads are
 * the scripted ones of famdev.c. The packet bytes and the values expected
 * from them, and the command sequences, are written out from Linux v6.12
 * drivers/input/mouse/alps.c and alps.h (alps_process_packet_v1_v2, _v4, _v6,
 * alps_decode_ss4_v2, alps_hw_init_*), not taken from the pads' encoders.
 *
 * run-famalps.py builds this file for the NT and the DOS/9x host, each with
 * every ALPS family on and with every one off, and plants the faults of
 * famalps-mutations.txt. A failed check prints "FAIL <check>".
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "ps2priv.h"
#include "famdev.h"

#define ALL_ON (PS2_FAM_ALPS_V1 && PS2_FAM_ALPS_V3_V5 && PS2_FAM_ALPS_V4 && PS2_FAM_ALPS_V6 && \
                PS2_FAM_ALPS_V7 && PS2_FAM_ALPS_V8)

static int Fails, Checks;
static const char *Pads = "";

static void check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s (%s)\n", what, Pads);
        Fails++;
    }
}

/* ---- the host: a recorder in place of the engine ---- */

static ULONG Now = 1000;
static PS2PAD Pad;
static struct {
    int frames, sticks;
    ULONG n;
    PTP_TOUCH t[5];
    unsigned buttons;           /* of the last frame */
    LONG dx, dy;                /* of the stick or an external mouse, summed */
} Rec;
static int BindFlags;

ULONG Ps2ProbeTimeMs(void) { return Now; }

wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    (void)host; (void)us;
    return WH_OK;
}

wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address, wh_u32 caps, wh_u8 *route)
{
    (void)port; (void)family; (void)address; (void)caps; (void)route;
    return WH_UNSUPPORTED;
}

static void record(const PTP_TOUCH *t, ULONG n, unsigned buttons)
{
    Rec.frames++;
    Rec.n = n;
    Rec.buttons = buttons;
    if (n) memcpy(Rec.t, t, n * sizeof(*t));
}

#ifdef PS2_DOS9X
ULONG Ps2DosTimeMs(void) { return Now; }
void Ps2DosQuery(UCHAR op, UCHAR query, const UCHAR *reply) { (void)op; (void)query; (void)reply; }
static int Reports;
void Ps2DosReport(const UCHAR *bytes, unsigned count) { (void)bytes; Reports += count != 0; }
void Ps2DosElanIdentify(PS2PAD *p) { (void)p; }
static int Identified;
void Ps2DosAlpsIdentify(UCHAR ver, const UCHAR *e6, const UCHAR *e7, const UCHAR *ec)
{
    (void)e6; (void)e7; (void)ec;
    Identified = ver;
}
void Ps2DosReleaseEngine(PS2PAD *p) { (void)p; }
void Ps2DosAlpsRelative(PS2PAD *p, const UCHAR *b, LONG dx, LONG dy, BOOLEAN buttons)
{
    Ps2DosStick(p, dx, dy, (UCHAR)(buttons ? b[0] & 7 : p->StickButtons));
}
void Ps2DosSynIdentify(ULONG ident) { (void)ident; }
void Ps2DosSynQuery(UCHAR query, const UCHAR *reply) { (void)query; (void)reply; }
void Ps2DosSynEvidence(PS2PAD *p) { (void)p; }
void Ps2DosSynRefused(const PS2PAD *p) { (void)p; }
void Ps2DosSynRange(const PS2PAD *p) { (void)p; }
void Ps2DosSynMode(UCHAR mode) { (void)mode; }
void Ps2DosFrame(PS2PAD *p, const PTP_TOUCH *t, ULONG n, UCHAR buttons) { (void)p; record(t, n, buttons); }
void Ps2DosStick(PS2PAD *p, LONG dx, LONG dy, UCHAR buttons)
{
    Rec.sticks++;
    Rec.dx += dx;
    Rec.dy += dy;
    p->StickButtons = buttons;
}
UCHAR Ps2DosStickState(const PS2PAD *p) { return p->StickButtons; }
BOOLEAN Ps2DosBusy(const PS2PAD *p) { (void)p; return FALSE; }
void Ps2AlpsFrame(PS2PAD *p, PTP_TOUCH *t, UCHAR buttons, UCHAR extra, SHORT wheel)
{
    (void)extra; (void)wheel;
    record(t, p->Touching, buttons);
}
wh_s32 wh_ps2_bind_engine(PS2PAD *p, wh_u32 flags)
{
    (void)p;
    BindFlags = (int)flags;
    return WH_OK;
}
static void Out(void *ctx, UCHAR b, LONG dx, LONG dy, SHORT w, SHORT pan)
{
    (void)ctx; (void)b; (void)dx; (void)dy; (void)w; (void)pan;
}
#else
ULONG OsTimeMs(void) { return Now; }
void UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int UsbFormat(char *b, int n, const char *f, ...)
{
    va_list a;
    int r;

    va_start(a, f);
    r = vsnprintf(b, (size_t)n, f, a);
    va_end(a);
    return r;
}
void PtpInitPad(PTP_STATE *s, LONG x0, LONG x1, LONG y0, LONG y1, ULONG flags, PTP_OUT out, void *ctx)
{
    (void)x0; (void)x1; (void)y0; (void)y1; (void)out; (void)ctx;
    memset(s, 0, sizeof(*s));
    BindFlags = (int)flags;
}
void PtpPadResolution(PTP_STATE *s, LONG x, LONG y) { (void)s; (void)x; (void)y; }
void PtpFrame(PTP_STATE *s, const PTP_TOUCH *t, ULONG n, UCHAR buttons) { (void)s; record(t, n, buttons); }
void PtpRelative(PTP_STATE *s, UCHAR b, LONG dx, LONG dy, SHORT w)
{
    (void)s; (void)b; (void)dx; (void)dy; (void)w;
    check(0, "no shared v2 buttons");
}
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }
BOOLEAN PtpBusy(const PTP_STATE *s) { (void)s; return FALSE; }
static void Out(void *ctx, UCHAR b, LONG dx, LONG dy, SHORT w, SHORT pan)
{
    (void)ctx; (void)b; (void)w; (void)pan;
    Rec.sticks++;
    Rec.dx += dx;
    Rec.dy += dy;
}
#endif

/* ---- the wire: famdev with replies replaced and commands refused ---- */

static FAMDEV Dev;
static PS2PAD_IO DevIo, Io;
static int RefuseAt;                /* refuse the Send with this index, -1: none */
static int Sends;
static int ReportNo, PatchNo;       /* Status Request number PatchNo gets Patch instead */
static UCHAR Patch[3];
static int PatchLeft;
static int SetIdentity;             /* replace the E7 and EC reports */
static UCHAR IdE7[3], IdEc[3];
static int CutReport;               /* Status Request number that loses its last byte */
static int CutLeft;
static int Cs19Late, Cs19Held;      /* how many E1 replies send their second byte after a silent read; one is waiting */
static int CutF2;                   /* Get Device ID number that gets no reply byte in time */
static int F2No, Owed, LateSends;   /* sends while that byte is still to come */
static int Cs19;                    /* bytes of the E1 reply still to give */
static UCHAR Cs19Id[2];
static UCHAR Hist[4];

static void wire(int family, unsigned opts)
{
    famdev_init(&Dev, family, opts, 0);
    famdev_io(&Dev, &DevIo);
    RefuseAt = -1;
    Sends = ReportNo = PatchLeft = SetIdentity = Cs19 = 0;
    PatchNo = CutReport = -1;
    CutLeft = 0;
    CutF2 = -1;
    F2No = Owed = LateSends = 0;
    Cs19Id[0] = Cs19Id[1] = 0;
    Cs19Late = Cs19Held = 0;
    memset(Hist, 0, sizeof(Hist));
}

static wh_u8 Send(void *ctx, wh_u8 byte)
{
    wh_u8 ok;

    (void)ctx;
    PatchLeft = CutLeft = 0;
    LateSends += Owed || Cs19Held;
    if (Sends++ == RefuseAt) {
        famdev_drop(&Dev);
        return 0;
    }
    if (byte == 0xE1 && Cs19Id[0]) {
        Cs19 = 2;
        return 1;
    }
    ok = DevIo.Send(DevIo.Ctx, byte);
    if (ok && byte == 0xF2 && F2No++ == CutF2) Owed = 1;
    if (ok && byte == 0xE9) {
        ReportNo++;
        if (ReportNo == CutReport) CutLeft = 2;
        if (ReportNo == PatchNo) PatchLeft = 3;
        if (SetIdentity && Hist[0] == Hist[1] && Hist[1] == Hist[2] &&
            (Hist[0] == 0xE7 || Hist[0] == 0xEC)) {
            memcpy(Patch, Hist[0] == 0xE7 ? IdE7 : IdEc, 3);
            PatchLeft = 3;
        }
    }
    Hist[3] = Hist[2]; Hist[2] = Hist[1]; Hist[1] = Hist[0]; Hist[0] = byte;
    return ok;
}

static int Read(void *ctx, wh_u32 ms)
{
    int b;

    (void)ctx;
    if (Cs19 == 1 && Cs19Late) {
        if (Cs19Held ^= 1) return -1;
        Cs19Late--;
    }
    if (Cs19) return Cs19Id[2 - Cs19--];
    if (Owed) {                     /* one silent read, then the late byte */
        if (++Owed == 2) return -1;
        Owed = 0;
    }
    b = DevIo.Read(DevIo.Ctx, ms);
    if (CutLeft) {
        if (--CutLeft == 0) {
            famdev_drop(&Dev);
            CutReport = -1;
        }
        return b;
    }
    if (PatchLeft && b >= 0) return Patch[3 - PatchLeft--];
    return b;
}

static void identity(ULONG e7, ULONG ec)
{
    IdE7[0] = (UCHAR)(e7 >> 16); IdE7[1] = (UCHAR)(e7 >> 8); IdE7[2] = (UCHAR)e7;
    IdEc[0] = (UCHAR)(ec >> 16); IdEc[1] = (UCHAR)(ec >> 8); IdEc[2] = (UCHAR)ec;
    SetIdentity = 1;
}

static int detect_as(int synchronized)
{
    Io.Ctx = NULL;
    Io.Send = Send;
    Io.Read = Read;
    memset(&Pad, 0, sizeof(Pad));
    memset(&Rec, 0, sizeof(Rec));
    BindFlags = -1;
#ifdef PS2_DOS9X
    Identified = Reports = 0;
#endif
#ifndef PS2_DOS9X
    if (synchronized) return Ps2PadDetectSynchronized(&Pad, &Io, Out, NULL);
#else
    (void)synchronized;
#endif
    return Ps2PadDetect(&Pad, &Io, Out, NULL);
}

static int detect(void) { return detect_as(0); }
#if !defined(PS2_DOS9X) && ALL_ON
static int detect_synchronized(void) { return detect_as(1); }
#endif

#if ALL_ON
static int start(int family, unsigned opts)
{
    int r;

    wire(family, opts);
    r = detect();
    check(r == PS2PAD_ALPS && Ps2Cmd(&Io, 0xF4), "native set-up");
    memset(&Rec, 0, sizeof(Rec));
    return r;
}

static void feed(const UCHAR *p, unsigned n)
{
    unsigned i;

    memset(&Rec, 0, sizeof(Rec));
    for (i = 0; i < n; i++) Ps2PadByteAt(&Pad, p[i], Now);
}

static int at(int i, LONG x, LONG y)
{
    return (int)Rec.n > i && Rec.t[i].X == x && Rec.t[i].Y == y;
}

static int one(const UCHAR *p, unsigned size, LONG x, LONG y, unsigned buttons)
{
    feed(p, size);
    return Rec.frames == 1 && Rec.n == 1 && at(0, x, y) && Rec.buttons == buttons && !Pad.Count;
}

static int lifted(const UCHAR *p, unsigned size, unsigned buttons)
{
    feed(p, size);
    return Rec.frames == 1 && !Rec.n && Rec.buttons == buttons && !Pad.Count;
}

static int stick(const UCHAR *p, unsigned size, LONG dx, LONG dy, unsigned buttons)
{
    feed(p, size);
    return !Rec.frames && Rec.dx == dx && Rec.dy == dy && Ps2StickState(&Pad) == buttons && !Pad.Count;
}

/* ---- set-up ---- */

/* alps_hw_init_v1_v2 without a pass-through port; tapping is turned off
   (E8 00) where Linux turns it on, and F5 leaves reporting to the caller */
static const UCHAR SetupV1[] = {
    0xE9, 0xF5, 0xF5, 0xE8, 0x00, 0xF5, 0xF5, 0xF5, 0xE9,   /* alps_tap_mode */
    0xF5, 0xF5, 0xF5, 0xF5, 0xF4, 0xF0,                     /* alps_absolute_mode_v1_v2 */
    0xEA, 0xF5
};
/* alps_hw_init_v4: F5 announces an address, F4 is nibble 0 */
static const UCHAR SetupV4[] = {
    0xEC, 0xEC, 0xEC, 0xE9,
    0xF5, 0xF4, 0xF4, 0xF4, 0xF3, 0x14, 0xE9, 0xF4, 0xE7,                   /* 0004: read, 02 */
    0xF5, 0xF4, 0xF4, 0xF4, 0xF3, 0x50, 0xF3, 0x64, 0xE8, 0x01,             /* 0007 = 8C */
    0xF5, 0xF4, 0xF6, 0xF3, 0x14, 0xF3, 0xC8, 0xF4, 0xF3, 0x0A,             /* 0149 = 03 */
    0xF5, 0xF4, 0xF6, 0xF3, 0x3C, 0xF4, 0xF4, 0xF3, 0x0A,                   /* 0160 = 03 */
    0xF5, 0xF4, 0xF6, 0xF3, 0x50, 0xE6, 0xF6, 0xF3, 0x28,                   /* 017F = 15 */
    0xF5, 0xF4, 0xF6, 0xF3, 0x28, 0xF6, 0xF4, 0xF6,                         /* 0151 = 01 */
    0xF5, 0xF4, 0xF6, 0xF3, 0x3C, 0xF3, 0x64, 0xF4, 0xF3, 0x0A,             /* 0168 = 03 */
    0xF5, 0xF4, 0xF6, 0xF3, 0x14, 0xF2, 0xF4, 0xF3, 0x0A,                   /* 014A = 03 */
    0xF5, 0xF4, 0xF6, 0xF3, 0x3C, 0xF6, 0xF4, 0xF3, 0x0A,                   /* 0161 = 03 */
    0xEA,
    0xF3, 0xC8, 0xF3, 0x64, 0xF3, 0x50, 0xF2,                               /* 8-byte reports */
    0xF3, 0x64
};
/* alps_hw_init_v6 */
static const UCHAR SetupV6[] = {
    0xE7, 0xE7, 0xE7, 0xF5,
    0xE6, 0xE6, 0xE6, 0xF3, 0xC8, 0xF3, 0x14,               /* the stick's extended mode */
    0xE6, 0xE6, 0xE6, 0xF5,
    0xEC, 0xE9, 0xF5, 0xF5, 0xE7, 0xE6, 0xE7, 0xE9,         /* monitor mode */
    0xF4, 0xF4, 0xE8, 0x00, 0xF4,                           /* word 0A0, lowest nibble first */
    0xF4, 0xF4, 0xF4,                                       /* address 000 */
    0xF3, 0x0A, 0xF2, 0xF3, 0x0A,                           /* value 181 */
    0xF5, 0xEC
};
/* alps_set_defaults_ss4_v2 and alps_hw_init_ss4_v2; the F4 of Linux is the caller's */
static const UCHAR SetupV8[] = {
    0xF0, 0xF0, 0xE9, 0xEA, 0xEA, 0xE9,
    0xEA, 0xEA, 0xF3, 0x64, 0xF3, 0x28,
    0xEA, 0xEC, 0xEC, 0xEC, 0xE9,
    0xEC, 0xF0, 0xF0, 0xF6, 0xE8, 0x02, 0xE7, 0xF0,         /* 001D = 20 */
    0xEA
};
/* the same on an SS5 pad whose one-time data name no stick: register 00D7 */
static const UCHAR SetupV8Hidden[] = {
    0xF0, 0xF0, 0xE9, 0xEA, 0xEA, 0xE9,
    0xEA, 0xEC, 0xEC, 0xEC, 0xE9,
    0xEC, 0xF0, 0xF0, 0xE8, 0x02, 0xF3, 0x50, 0xE9, 0xEA,
    0xEA, 0xEA, 0xF3, 0x64, 0xF3, 0x28,
    0xEA, 0xEC, 0xEC, 0xEC, 0xE9,
    0xEC, 0xF0, 0xF0, 0xF6, 0xE8, 0x02, 0xE7, 0xF0,
    0xEA
};

/* the two rounds of alps_identify around the reset, with Linux's question
   for the CS19 TrackPoint in between */
static const UCHAR Identify[] = {
    0xE8, 0x00, 0xE6, 0xE6, 0xE6, 0xE9, 0xE8, 0x00, 0xE7, 0xE7, 0xE7, 0xE9,
    0xE8, 0x00, 0xEC, 0xEC, 0xEC, 0xE9, 0xEA
};

typedef struct {
    const char *name, *shown;
    int family;
    unsigned opts;
    UCHAR ver, size;
    LONG xmax, ymax;
    UCHAR stick, clickpad, one, semi;
    const UCHAR *setup;
    unsigned length;
} GENERATION;

static const GENERATION Gen[] = {
    { "v1", "ALPS v1", FAM_ALPS_V1, 0, 1, 6, 1023, 767, 0, 0, 1, 0, SetupV1, sizeof(SetupV1) },
    { "v4", "ALPS v4", FAM_ALPS_V4, 0, 4, 8, 2000, 1400, 0, 0, 0, 1, SetupV4, sizeof(SetupV4) },
    { "v6", "ALPS v6", FAM_ALPS_V6, FAM_OPT_DUALPOINT, 6, 6, 2047, 1535, 1, 0, 1, 0, SetupV6, sizeof(SetupV6) },
    /* the pad answers 5E 00 00: 7 + 14 and 7 + 5 electrodes of 256 counts */
    { "v8 ss4", "ALPS v8 (SS4)", FAM_ALPS_V8, 0, 8, 6, 5120, 2816, 0, 0, 0, 0, SetupV8, sizeof(SetupV8) },
    { "v8 ss4 pad", "ALPS v8 (SS4)", FAM_ALPS_V8, FAM_OPT_BUTTONPAD, 8, 6, 5120, 2816, 0, 1, 0, 0,
      SetupV8, sizeof(SetupV8) },
    /* .. .. CF: 16 + 15 and 5 + 12 electrodes of 128 counts */
    { "v8 ss5", "ALPS v8 (SS5)", FAM_ALPS_V8, FAM_OPT_SS5, 8, 6, 3840, 2048, 0, 0, 0, 0,
      SetupV8Hidden, sizeof(SetupV8Hidden) },
    { "v8 ss5 stick", "ALPS v8 (SS5)", FAM_ALPS_V8, FAM_OPT_SS5 | FAM_OPT_DUALPOINT, 8, 6, 3840, 2048, 1, 0, 0, 0,
      SetupV8, sizeof(SetupV8) },
    { "v8 ss5 pad", "ALPS v8 (SS5)", FAM_ALPS_V8, FAM_OPT_SS5 | FAM_OPT_BUTTONPAD | FAM_OPT_DUALPOINT, 8, 6,
      3840, 2048, 1, 1, 0, 0, SetupV8, sizeof(SetupV8) }
};
#define GENS (sizeof(Gen) / sizeof(Gen[0]))

/* Ps2PadDetect runs every earlier probe of record 0027 section 3.2 first
   (Synaptics on NT; Synaptics, then Elantech on DOS and 9x) */
static void setup(void)
{
    unsigned g;

    for (g = 0; g < GENS; g++) {
        const GENERATION *e = &Gen[g];
        unsigned tail = 2 * sizeof(Identify) + 2 + e->length;
        const unsigned char *s;
        int r;

        Pads = e->name;
        wire(e->family, e->opts);
        r = detect();
        check(r == PS2PAD_ALPS && Pad.Proto == PS2PAD_ALPS && Pad.Ver == e->ver &&
              Pad.Probe.family == PS2PAD_ALPS && Pad.Probe.version == e->ver && Pad.Probe.status == WH_OK,
              "identified after the earlier probes");
        check(!strcmp(Pad.Name, e->shown), "device name");
        check(Pad.PktSize == e->size && !Pad.MinX && !Pad.MinY && Pad.MaxX == e->xmax && Pad.MaxY == e->ymax,
              "packet size and range");
        check(Pad.Stick == e->stick && Pad.ClickPad == e->clickpad, "stick and button pad");
        check(((BindFlags & PTP_PAD_ONEFINGER) != 0) == e->one && ((BindFlags & PTP_PAD_SEMIMT) != 0) == e->semi &&
              ((BindFlags & PTP_PAD_CLICKPAD) != 0) == e->clickpad, "engine flags");
        check(Dev.nsent > tail, "commands sent");
        if (Dev.nsent <= tail) continue;
        s = Dev.sent + Dev.nsent - tail;
        check(!memcmp(s, Identify, sizeof(Identify)) && s[sizeof(Identify)] == 0xE1 &&
              s[sizeof(Identify) + 1] == 0xFF && !memcmp(s + sizeof(Identify) + 2, Identify, sizeof(Identify)),
              "identification of Linux alps_detect");
        check(!memcmp(s + tail - e->length, e->setup, e->length), "set-up commands of Linux");
        check(fam_native(&Dev.dev) && !Dev.dev.cmd_mode && !Dev.dev.enabled && !Dev.dev.remote,
              "native, out of command mode, reporting off");
#ifdef PS2_DOS9X
        check(Identified == e->ver, "evidence of the adapter");
#endif
    }
    Pads = "v4";
    wire(FAM_ALPS_V4, 0);
    detect();
    check(fam_reg(&Dev.dev, 0x0004) == 0x02 && fam_reg(&Dev.dev, 0x0007) == 0x8C &&
          fam_reg(&Dev.dev, 0x0149) == 0x03 && fam_reg(&Dev.dev, 0x0160) == 0x03 &&
          fam_reg(&Dev.dev, 0x017F) == 0x15 && fam_reg(&Dev.dev, 0x0151) == 0x01 &&
          fam_reg(&Dev.dev, 0x0168) == 0x03 && fam_reg(&Dev.dev, 0x014A) == 0x03 &&
          fam_reg(&Dev.dev, 0x0161) == 0x03, "v4 registers of alps_hw_init_v4");
    Pads = "v6";
    wire(FAM_ALPS_V6, FAM_OPT_DUALPOINT);
    detect();
    check(fam_reg(&Dev.dev, 0x8000) == 0x181, "v6 word 000 of alps_absolute_mode_v6");
    Pads = "v8";
    wire(FAM_ALPS_V8, 0);
    detect();
    check(fam_reg(&Dev.dev, 0x001D) == 0x20, "v8 register 001D of alps_hw_init_ss4_v2");
}

/* v8 one-time data other than the scripted pad's. Status Requests of the ALPS
   probe are counted back from the last one, whose number is found first. */
static int otp(unsigned opts, int back, UCHAR a, UCHAR b, UCHAR c)
{
    int last;

    wire(FAM_ALPS_V8, opts);
    detect();
    last = ReportNo;
    wire(FAM_ALPS_V8, opts);
    PatchNo = last - back;
    Patch[0] = a; Patch[1] = b; Patch[2] = c;
    return detect() == PS2PAD_ALPS;
}

static void v8_otp(void)
{
    Pads = "v8 ss4";
    /* reports from the end: command mode entry, index 0, index 1 */
    check(otp(0, 2, 0x21, 0x08, 0x48) && Pad.MaxX == 7 * 256 && Pad.MaxY == 8 * 256 && Pad.ClickPad && !Pad.Stick &&
          Pad.XRes == 2560 / 52 && Pad.YRes == 2560 / 52, "SS4 area, pitch and button bit from index 1");
    check(otp(0, 1, 0x10, 0x00, 0xFF) && !Pad.Stick && Pad.MaxX == 5120, "SS4 takes nothing from index 0");
    Pads = "v8 ss5";
    check(otp(FAM_OPT_SS5 | FAM_OPT_DUALPOINT, 2, 0x02, 0x08, 0x48) && Pad.ClickPad && Pad.Stick,
          "SS5 button bit from index 1");
    check(otp(FAM_OPT_SS5 | FAM_OPT_DUALPOINT, 1, 0x10, 0x21, 0x43) && Pad.MaxX == 18 * 128 && Pad.MaxY == 8 * 128 &&
          Pad.Stick && Pad.XRes == 1280 / 38 && Pad.YRes == 1280 / 39, "SS5 area, pitch and stick bit from index 0");
    /* 00D7 is the second last report; its reply starts with the address */
    check(otp(FAM_OPT_SS5, 1, 0x00, 0xD7, 0x0C) && Pad.Stick, "SS5 stick from register 00D7 = 0C");
    check(otp(FAM_OPT_SS5, 1, 0x00, 0xD7, 0x1D) && Pad.Stick, "SS5 stick from register 00D7 = 1D");
    check(otp(FAM_OPT_SS5, 1, 0x00, 0xD7, 0x0D) && !Pad.Stick, "SS5 no stick for another 00D7");
    check(otp(FAM_OPT_SS5, 1, 0x00, 0xD6, 0x0C) && !Pad.Stick && fam_native(&Dev.dev),
          "SS5 unreadable 00D7 keeps the pad without a stick");
}

/* ---- packets ---- */

static void v1_packets(void)
{
    /* x = 32h + 5 * 128, y = 2Fh + 3 * 128 */
    static const UCHAR touch[] = { 0x8D, 0x32, 0x10, 0x03, 0x2F, 0x3C };
    static const UCHAR right[] = { 0x88, 0x7F, 0x08, 0x04, 0x01, 0x1F };
    static const UCHAR hold[] = { 0x8F, 0x7F, 0x00, 0x07, 0x7F, 0x19 };
    static const UCHAR lift[] = { 0x88, 0x00, 0x00, 0x00, 0x00, 0x18 };
    static const UCHAR light[] = { 0x88, 0x20, 0x00, 0x00, 0x20, 0x1E };
    static const UCHAR stickz[] = { 0x88, 0x20, 0x00, 0x01, 0x20, 0x7F };

    Pads = "v1";
    start(FAM_ALPS_V1, 0);
    check(one(touch, 6, 690, 431, 1), "v1 position and left button");
    check(one(hold, 6, 1023, 1023, 0), "v1 pressure 25 keeps the contact");
    check(lifted(lift, 6, 0), "v1 pressure 24 lifts");
    check(lifted(light, 6, 0), "v1 pressure 30 does not start a contact");
    check(one(right, 6, 127, 513, 2), "v1 position bits and right button, pressure 31");
    check(one(stickz, 6, 32, 160, 0) && !Rec.sticks, "v1 has no stick packets");
    check(Pad.WirePackets == 6 && !Pad.WireErrors, "v1 packets counted");
}

static void v4_packets(void)
{
    /* x = 2Ah << 4 | 3 << 2 | 1 = 685, y = 15h << 4 | 9 = 345. The bitmap has
       x bits 3, 4 and 11, 12 and y bits 2, 3 and 7, 8, read back from
       md = 06 0C 06 0C 00 00: x_map = 1818h, y_map = 18Ch. */
    static const UCHAR first[] = { 0x9F, 0x2A, 0x15, 0x39, 0x01, 0x30, 0x46, 0x0C };
    static const UCHAR second[] = { 0x9F, 0x2A, 0x15, 0x39, 0x02, 0x30, 0x06, 0x0C };
    static const UCHAR third[] = { 0x9F, 0x2A, 0x15, 0x39, 0x04, 0x30, 0x00, 0x00 };
    static const UCHAR moved[] = { 0x9F, 0x2B, 0x15, 0x39, 0x00, 0x30, 0x40, 0x00 };
    static const UCHAR none[] = { 0x9F, 0x2B, 0x15, 0x39, 0x00, 0x30, 0x00, 0x00 };
    static const UCHAR up[] = { 0x8F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00 };
    /* x bits 14, 13 and 9, 8 and 1, 0 and y bits 10, 9 and 0 */
    static const UCHAR wide1[] = { 0x8F, 0x01, 0x01, 0x00, 0x00, 0x30, 0x40, 0x61 };
    static const UCHAR wide2[] = { 0x8F, 0x01, 0x01, 0x00, 0x00, 0x30, 0x18, 0x70 };
    static const UCHAR wide3[] = { 0x8F, 0x01, 0x01, 0x00, 0x00, 0x30, 0x00, 0x01 };
    static const UCHAR low1[] = { 0x8F, 0x01, 0x01, 0x00, 0x00, 0x30, 0x40, 0x63 };
    static const UCHAR low2[] = { 0x8F, 0x01, 0x01, 0x00, 0x00, 0x30, 0x00, 0x70 };
    static const UCHAR low3[] = { 0x8F, 0x01, 0x01, 0x00, 0x00, 0x30, 0x00, 0x01 };
    static const UCHAR high1[] = { 0x8F, 0x4B, 0x53, 0x00, 0x00, 0x30, 0x40, 0x63 };
    static const UCHAR high2[] = { 0x8F, 0x4B, 0x53, 0x00, 0x00, 0x30, 0x00, 0x70 };
    static const UCHAR high3[] = { 0x8F, 0x4B, 0x53, 0x00, 0x00, 0x30, 0x00, 0x01 };

    Pads = "v4";
    start(FAM_ALPS_V4, 0);
    check(one(first, 8, 685, 345, 1), "v4 position and left button");
    check(one(second, 8, 685, 345, 2), "v4 right button");
    feed(third, 8);
    /* Corners of alps_process_bitmap: x 2000 * (2 * start + 1) / 28 = 500 and
       1642, y reversed 1400 - 1400 * (2 * start + 1) / 20 = 1050 and 350. The
       nearest to 685, 345 is (500, 350); the second touch is the opposite. */
    check(Rec.frames == 1 && Rec.n == 2 && at(0, 685, 345) && at(1, 1642, 1050) && !Rec.buttons,
          "v4 bitmap over three reports");
    feed(moved, 8);
    check(Rec.n == 2 && at(0, 685, 345) && at(1, 1642, 1050), "v4 contacts repeat until the next bitmap");
    feed(none, 8);
    check(Rec.n == 2, "v4 second report of an empty bitmap");
    check(one(none, 8, 701, 345, 0), "v4 empty bitmap ends the second contact");
    check(lifted(up, 8, 0), "v4 lift");

    /* the sync bit restarts a bitmap whose last report was lost */
    start(FAM_ALPS_V4, 0);
    feed(first, 8); feed(second, 8); feed(first, 8);
    check(Rec.n == 1, "v4 sync bit drops an unfinished bitmap");
    feed(second, 8); feed(third, 8);
    check(Rec.n == 2 && at(1, 1642, 1050), "v4 bitmap after the sync bit");

    start(FAM_ALPS_V4, 0);
    feed(wide1, 8); feed(wide2, 8); feed(wide3, 8);
    /* x_map 6303h: low 0, 1, high 13, 14 (the last group wins), three
       fingers; y_map 601h: low 0, high 9, 10. Corners x 71 and 1928, y 1400
       and 70; the nearest to 16, 16 is (71, 70). */
    check(Rec.n == 3 && at(0, 16, 16) && at(1, 1928, 1400), "v4 three groups of a bitmap");

    /* x_map 303h, y_map 603h: corners x 71 and 1214, y 1330 and 70. Seen from
       the corner at 71, 70 and from the one at 1214, 1330. */
    start(FAM_ALPS_V4, 0);
    feed(low1, 8); feed(low2, 8); feed(low3, 8);
    check(Rec.n == 2 && at(1, 1214, 1330), "v4 bitmap fields of the far corner");
    start(FAM_ALPS_V4, 0);
    feed(high1, 8); feed(high2, 8); feed(high3, 8);
    check(Rec.n == 2 && at(0, 1200, 1328) && at(1, 71, 70), "v4 bitmap fields of the near corner");
}

static void v6_packets(void)
{
    /* x = A5h | 30h << 4, y = 3Ch | 28h << 4 */
    static const UCHAR touch[] = { 0xFF, 0xA5, 0x3C, 0x33, 0x28, 0x46 };
    static const UCHAR middle[] = { 0xFF, 0xA5, 0x3C, 0x34, 0x28, 0x46 };
    static const UCHAR hold[] = { 0xFF, 0x01, 0x02, 0x40, 0x40, 0x19 };
    static const UCHAR lift[] = { 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00 };
    /* the sign bits of the stick are bits 5 and 6 of byte 3 */
    static const UCHAR left[] = { 0xFF, 0x70, 0x0C, 0x21, 0x20, 0x7F };         /* -16, 12 */
    static const UCHAR down[] = { 0xFF, 0x14, 0x79, 0x46, 0x20, 0x7F };         /* 20, -7 */
    static const UCHAR ended[] = { 0xFF, 0x7F, 0x7F, 0x00, 0x7F, 0x7F };
    static const UCHAR fast[] = { 0xFF, 0x7F, 0x7F, 0x00, 0x20, 0x7F };

    Pads = "v6";
    start(FAM_ALPS_V6, FAM_OPT_DUALPOINT);
    check(one(touch, 6, 0x3A5, 0x2BC, 0) && Ps2StickState(&Pad) == 3, "v6 position, buttons on the stick");
    check(one(middle, 6, 0x3A5, 0x2BC, 0) && !Ps2StickState(&Pad), "v6 pad packets carry no middle button");
    check(one(hold, 6, 0x401, 0x402, 0), "v6 pressure 25 keeps the contact");
    check(lifted(lift, 6, 0), "v6 lift");
    check(stick(left, 6, -4, -3, 1), "v6 stick left and down, sign and quarter speed");
    check(lifted(lift, 6, 0) && !Ps2StickState(&Pad), "v6 pad packet releases the button");
    check(stick(fast, 6, 31, -31, 0), "v6 stick fastest packet");
    check(stick(ended, 6, 0, 0, 0), "v6 stick end packet");
#ifdef PS2_DOS9X
    check(stick(down, 6, 5, 1, 6), "v6 stick right and up with buttons");
#else
    /* the middle button held turns motion into scrolling */
    check(stick(down, 6, 0, 0, 6), "v6 stick right and up with buttons");
#endif
}

static void v8_ss4_packets(void)
{
    /* one contact: x = 5 | Bh << 3 | 6 << 7 | 5 << 10 = 5981,
       y = Ch | 2 << 4 | 9 << 6 | 1 << 10 = 1644 */
    static const UCHAR touch[] = { 0xBD, 0xCB, 0xAC, 0x88, 0x29, 0x64 };
    static const UCHAR button[] = { 0x58, 0x10, 0x00, 0x08, 0x10, 0x00 };
    static const UCHAR idle[] = { 0x18, 0x10, 0x00, 0x08, 0x10, 0x00 };
    static const UCHAR wrap[] = { 0x18, 0x00, 0x00, 0x08, 0x80, 0x00 };
    /* two contacts: x = (b0 & 7) << 5 | b1 >> 3 << 8, y = b1 bit 1 << 4 |
       (b2 & Fh) << 5 | b2 >> 5 << 9 */
    static const UCHAR two[] = { 0x3E, 0x73, 0x4A, 0x1B, 0x99, 0x25 };
    static const UCHAR first[] = { 0x3E, 0x73, 0x5A, 0x1B, 0x99, 0x25 };
    static const UCHAR four[] = { 0x59, 0x21, 0x61, 0x3C, 0x4B, 0x83 };
    static const UCHAR three[] = { 0x59, 0x21, 0x61, 0x3F, 0xFB, 0xEF };
    static const UCHAR five[] = { 0x59, 0x21, 0x71, 0x3F, 0xFB, 0xEF };
    static const UCHAR nostick[] = { 0x39, 0x10, 0x10, 0x28, 0x20, 0x00 };

    Pads = "v8 ss4";
    start(FAM_ALPS_V8, 0);
    check(one(touch, 6, 5981, 1644, 5), "SS4 one contact, left and middle button");
    check(lifted(button, 6, 2), "SS4 button without a touch is no contact");
    check(lifted(wrap, 6, 0), "SS4 pressure 80 wraps to no contact as in Linux");
    feed(two, 6);
    check(Rec.frames == 1 && Rec.n == 2 && at(0, 3776, 1360) && at(1, 4960, 672) && Rec.buttons == 1,
          "SS4 two contacts");
    check(lifted(idle, 6, 0), "SS4 idle packet lifts");
    feed(first, 6);
    check(!Rec.frames && Pad.MultiPacket, "SS4 first packet of more contacts waits");
    feed(four, 6);
    check(Rec.frames == 1 && Rec.n == 4 && at(0, 3776, 1360) && at(1, 4960, 672) && at(2, 1056, 1568) &&
          at(3, 2432, 2160) && Rec.buttons == 1, "SS4 four contacts from two packets");
    check(!Pad.MultiPacket, "SS4 pair consumed once");
    feed(four, 6);
    check(!Rec.frames, "SS4 later packet without its first is dropped");
    feed(first, 6); feed(three, 6);
    check(Rec.n == 3 && at(2, 1056, 1568), "SS4 absent fourth contact");
    feed(first, 6); feed(five, 6);
    check(Rec.n == 4 && at(3, 8160, 4080), "SS4 fifth finger is counted within four contacts");
    feed(first, 6);
    check(one(touch, 6, 5981, 1644, 5), "SS4 single packet after a lonely first one");
    feed(four, 6);
    check(!Rec.frames, "SS4 a lonely first packet pairs with nothing later");
    feed(first, 6); feed(first, 6);
    check(!Rec.frames && Pad.MultiPacket, "SS4 a second first packet replaces it");
    feed(four, 6);
    check(Rec.frames == 1 && Rec.n == 4, "SS4 pair after the replacement");
    feed(nostick, 6);
    check(!Rec.frames && !Rec.sticks, "SS4 stick packet without a stick is dropped");

    Pads = "v8 ss4 pad";
    start(FAM_ALPS_V8, FAM_OPT_BUTTONPAD);
    {
        /* bit 7 is x bit 4 and bit 6 is y bit 3; only bit 5 is a button */
        static const UCHAR pads[] = { 0xBE, 0x73, 0x4A, 0xDB, 0x99, 0x25 };
        static const UCHAR more[] = { 0xBE, 0x73, 0x5A, 0xDB, 0x99, 0x25 };
        static const UCHAR absent[] = { 0x59, 0x21, 0x61, 0xFF, 0xFB, 0xEF };
        static const UCHAR present[] = { 0x59, 0x21, 0x61, 0x7F, 0xFB, 0xEF };
        static const UCHAR others[] = { 0xD8, 0x10, 0x00, 0x08, 0x10, 0x00 };

        feed(pads, 6);
        check(Rec.n == 2 && at(0, 3792, 1360) && at(1, 4976, 680) && Rec.buttons == 1, "SS4 button pad contacts");
        feed(more, 6); feed(absent, 6);
        check(Rec.n == 3 && at(2, 1056, 1576), "SS4 button pad absent fourth contact");
        feed(more, 6); feed(present, 6);
        check(Rec.n == 4 && at(3, 8160, 4088), "SS4 button pad fourth contact by its marks");
        check(lifted(others, 6, 0), "button pad has no right or middle button");
    }
}

static void v8_ss5_packets(void)
{
    /* x = (b0 & 7) << 4 | b1 >> 3 << 7: half of the SS4 value */
    static const UCHAR touch[] = { 0xBD, 0xCB, 0xAC, 0x88, 0x29, 0x64 };
    static const UCHAR two[] = { 0x3E, 0x73, 0x4A, 0x1B, 0x99, 0x25 };
    static const UCHAR first[] = { 0x3E, 0x73, 0x5A, 0x1B, 0x99, 0x25 };
    static const UCHAR three[] = { 0x59, 0x21, 0x61, 0x3F, 0xFB, 0xEF };
    static const UCHAR four[] = { 0x59, 0x21, 0x61, 0x3C, 0x4B, 0x83 };
    /* the sign bits are bit 0 of bytes 0 and 3 */
    static const UCHAR back[] = { 0x39, 0x70, 0x05, 0x28, 0x20, 0x00 };         /* -16, 5 */
    static const UCHAR away[] = { 0x58, 0x7F, 0x7A, 0x29, 0x20, 0x00 };         /* 127, -6 */

    Pads = "v8 ss5";
    start(FAM_ALPS_V8, FAM_OPT_SS5 | FAM_OPT_DUALPOINT);
    check(one(touch, 6, 5981, 1644, 5), "SS5 one contact");
    feed(two, 6);
    check(Rec.n == 2 && at(0, 1888, 1360) && at(1, 2480, 672), "SS5 two contacts");
    feed(first, 6); feed(three, 6);
    check(Rec.n == 3 && at(2, 528, 1568), "SS5 absent fourth contact");
    feed(first, 6); feed(four, 6);
    check(Rec.n == 4 && at(3, 1216, 2160), "SS5 four contacts");
    check(stick(back, 6, -16, -5, 1), "SS5 stick left and down with a button");
    check(stick(away, 6, 127, 6, 2), "SS5 stick right and up with a button");
    feed(first, 6);
    check(stick(back, 6, -16, -5, 1) && !Pad.MultiPacket, "SS5 stick packet after a lonely first one");

    Pads = "v8 ss5 pad";
    start(FAM_ALPS_V8, FAM_OPT_SS5 | FAM_OPT_DUALPOINT | FAM_OPT_BUTTONPAD);
    {
        static const UCHAR pads[] = { 0xBE, 0x73, 0x4A, 0xDB, 0x99, 0x25 };
        static const UCHAR more[] = { 0xBE, 0x73, 0x5A, 0xDB, 0x99, 0x25 };
        static const UCHAR absent[] = { 0x59, 0x21, 0x61, 0xFF, 0xFB, 0xEF };

        feed(pads, 6);
        check(Rec.n == 2 && at(0, 1896, 1360) && at(1, 2488, 680) && Rec.buttons == 1, "SS5 button pad contacts");
        feed(more, 6); feed(absent, 6);
        check(Rec.n == 3, "SS5 button pad absent fourth contact");
        check(stick(away, 6, 127, 6, 2), "SS5 button pad keeps the stick's right button");
    }
}

/* the scripted pads' own reports: each encoder inverts the Linux decoder */
static void scripted(void)
{
    unsigned g;
    int b;

    for (g = 0; g < GENS; g++) {
        const GENERATION *e = &Gen[g];

        Pads = e->name;
        start(e->family, e->opts);
        famdev_touch(&Dev, 1, 500, 250, 60, 1);
        while ((b = famdev_byte(&Dev)) >= 0) Ps2PadByteAt(&Pad, (UCHAR)b, Now);
        check(Rec.frames == 1 && Rec.n == 1 && Rec.t[0].X >= e->xmax / 2 - 1 && Rec.t[0].X <= e->xmax / 2 + 1 &&
              Rec.t[0].Y >= e->ymax / 4 - 1 && Rec.t[0].Y <= e->ymax / 4 + 1 &&
              (e->ver == 6 ? Ps2StickState(&Pad) : Rec.buttons) == 1, "scripted touch");
        famdev_touch(&Dev, 0, 0, 0, 0, 0);
        while ((b = famdev_byte(&Dev)) >= 0) Ps2PadByteAt(&Pad, (UCHAR)b, Now);
        check(Rec.frames == 2 && !Rec.n && !Rec.buttons && !Pad.WireErrors, "scripted lift");
        if (e->stick) {
            memset(&Rec, 0, sizeof(Rec));
            fam_stick(&Dev.dev, 7, 5, 1);
            while ((b = famdev_byte(&Dev)) >= 0) Ps2PadByteAt(&Pad, (UCHAR)b, Now);
            check(!Rec.frames && Rec.dx == 7 && Rec.dy == -5 && Ps2StickState(&Pad) == 1, "scripted stick");
        }
    }
}

/* ---- framing ---- */

typedef struct {
    int gen;
    UCHAR good[8];
    UCHAR bad[8];               /* its byte at index is refused */
    int index;
    const char *what;
} REJECT;

static void framing(void)
{
    static const REJECT row[] = {
        { 0, { 0x8D, 0x32, 0x10, 0x03, 0x2F, 0x3C }, { 0x80 }, 0, "v1 first byte" },
        { 0, { 0x8D, 0x32, 0x10, 0x03, 0x2F, 0x3C }, { 0x8D, 0x80 }, 1, "v1 bit 7 of the second byte" },
        { 0, { 0x8D, 0x32, 0x10, 0x03, 0x2F, 0x3C }, { 0x8D, 0x32, 0x10, 0x03, 0x2F, 0x80 }, 5, "v1 bit 7 of the last byte" },
        { 1, { 0x9F, 0x2A, 0x15, 0x39, 0x01, 0x30, 0x40, 0x00 }, { 0x87 }, 0, "v4 first byte" },
        { 1, { 0x9F, 0x2A, 0x15, 0x39, 0x01, 0x30, 0x40, 0x00 }, { 0x9F, 0x2A, 0x15, 0x39, 0x01, 0x30, 0x40, 0x80 }, 7,
          "v4 bit 7 of the last byte" },
        { 2, { 0xFF, 0xA5, 0x3C, 0x30, 0x28, 0x46 }, { 0xFE }, 0, "v6 first byte" },
        { 3, { 0x3D, 0xCB, 0xAC, 0x88, 0x29, 0x64 }, { 0x10 }, 0, "v8 first byte" },
        { 3, { 0x3D, 0xCB, 0xAC, 0x88, 0x29, 0x64 }, { 0x3D, 0x00, 0x00, 0x80 }, 3, "v8 bit 3 of the fourth byte" },
        { 3, { 0x3D, 0xCB, 0xAC, 0x88, 0x29, 0x64 }, { 0x3D, 0x00, 0x00, 0x08, 0x00, 0x10 }, 5, "v8 bit 4 of the last byte" }
    };
    unsigned i;

    for (i = 0; i < sizeof(row) / sizeof(row[0]); i++) {
        const REJECT *r = &row[i];
        const GENERATION *e = &Gen[r->gen];

        Pads = r->what;
        start(e->family, e->opts);
        feed(r->bad, (unsigned)r->index);
        check(!Pad.WireErrors && Pad.Count == r->index, "accepted up to the refused byte");
        Ps2PadByteAt(&Pad, r->bad[r->index], Now);
        check(!Rec.frames && Pad.WireErrors == 1 && Pad.Resyncs && !Pad.Count, "refused byte restarts the packet");
        feed(r->good, e->size);
        check(Rec.frames == 1 && Rec.n == 1 && !Pad.Count && Pad.WirePackets == 1, "next packet is whole");
    }

    /* A packet begins inside the refused one: only the bytes before it go. */
    {
        static const UCHAR v1[] = { 0x8D, 0x32, 0x8D, 0x32, 0x10, 0x03, 0x2F, 0x3C };
        static const UCHAR v4[] = { 0x9F, 0x2A, 0x15, 0x9F, 0x2A, 0x15, 0x39, 0x01, 0x30, 0x40, 0x00 };
        static const UCHAR v8[] = { 0x3D, 0xCB, 0xA0, 0x08, 0x00, 0x3D, 0xCB, 0xAC, 0x88, 0x29, 0x64 };

        Pads = "v1";
        start(FAM_ALPS_V1, 0);
        check(one(v1, sizeof(v1), 690, 431, 1) && Pad.WireErrors == 1 && Pad.Resyncs == 2, "one-byte resync");
        Pads = "v4";
        start(FAM_ALPS_V4, 0);
        check(one(v4, sizeof(v4), 685, 345, 1) && Pad.WireErrors == 1 && Pad.Resyncs == 3, "one-byte resync");
        Pads = "v8";
        start(FAM_ALPS_V8, 0);
        /* the fourth byte passes; the sixth, 3D, does not and begins the next packet */
        check(one(v8, sizeof(v8), 5981, 1644, 1) && Pad.WireErrors >= 1 && Pad.Resyncs == 5, "one-byte resync");
    }
}

static void gaps(void)
{
    static const UCHAR good[4][8] = {
        { 0x8D, 0x32, 0x10, 0x03, 0x2F, 0x3C },
        { 0x9F, 0x2A, 0x15, 0x39, 0x01, 0x30, 0x40, 0x00 },
        { 0xFF, 0xA5, 0x3C, 0x30, 0x28, 0x46 },
        { 0x3D, 0xCB, 0xAC, 0x88, 0x29, 0x64 }
    };
    int g;

    for (g = 0; g < 4; g++) {
        const GENERATION *e = &Gen[g];

        Pads = e->name;
        start(e->family, e->opts);
        feed(good[g], 3);
        Now += 40;
        feed(good[g] + 3, e->size - 3u);
        check(Rec.frames == 1 && !Pad.WireErrors, "a 40 ms pause keeps the packet");
        feed(good[g], 3);
        Now += 41;
        feed(good[g], e->size);
        check(Rec.frames == 1 && Rec.n == 1 && Pad.WireErrors == 1 && !Pad.Count, "a longer pause drops the partial packet");
        feed(good[g], 3);
        Ps2PadInputLost(&Pad, 2);
        check(!Pad.Count && Pad.WireErrors == 3, "lost input drops the partial packet");
        feed(good[g], e->size);
        check(Rec.frames == 1 && Rec.n == 1, "whole packet after lost input");
    }
}

/* v3 and v5 keep the position report alone, for the bitmap that follows it. A
   break between the two drops both; after a complete pair, one finger is one
   finger: nothing repeats the lifted one. */
static void pairing_v3_v5(void)
{
    static const struct { int family; const char *what; UCHAR stray; } row[] = {
        { FAM_ALPS_V3, "v3", 0x00 }, { FAM_ALPS_V3R, "v3r", 0x00 }, { FAM_ALPS_V5, "v5", 0x00 }
    };
    UCHAR two[12], one1[6];
    unsigned i, n;
    int how, b;

    for (i = 0; i < 3; i++) {
        for (how = 0; how < 3; how++) {
            Pads = row[i].what;
            start(row[i].family, 0);
            famdev_touch2(&Dev, 200, 200, 800, 700, 60, 0);
            for (n = 0; (b = famdev_byte(&Dev)) >= 0 && n < 12; n++) two[n] = (UCHAR)b;
            famdev_touch(&Dev, 1, 200, 200, 60, 0);
            for (b = 0; b < 6; b++) one1[b] = (UCHAR)famdev_byte(&Dev);
            feed(two, 12);
            check(n == 12 && Rec.frames == 1 && Rec.n == 2, "position and bitmap");
            feed(two, 6);
            if (how == 0) Now += 41;
            if (how == 1) Ps2PadInputLost(&Pad, 1);
            if (how == 2) Ps2PadByteAt(&Pad, row[i].stray, Now);
            feed(two + 6, 6);
            check(!Rec.frames, "a bitmap does not cross a break");
            feed(one1, 6);
            check(Rec.frames == 1 && Rec.n == 1, "one finger after a break");
        }
    }
}

/* the state that pairs packets does not cross a gap or lost input */
static void pairing(void)
{
    static const UCHAR v4a[] = { 0x9F, 0x2A, 0x15, 0x39, 0x00, 0x30, 0x46, 0x0C };
    static const UCHAR v4b[] = { 0x9F, 0x2A, 0x15, 0x39, 0x00, 0x30, 0x06, 0x0C };
    static const UCHAR v4c[] = { 0x9F, 0x2A, 0x15, 0x39, 0x00, 0x30, 0x00, 0x00 };
    static const UCHAR v8a[] = { 0x3E, 0x73, 0x5A, 0x1B, 0x99, 0x25 };
    static const UCHAR v8b[] = { 0x59, 0x21, 0x61, 0x3C, 0x4B, 0x83 };
    int lost;

    for (lost = 0; lost < 2; lost++) {
        Pads = lost ? "lost input" : "gap";
        start(FAM_ALPS_V4, 0);
        feed(v4a, 8); feed(v4b, 8);
        if (lost) Ps2PadInputLost(&Pad, 1); else Now += 41;
        feed(v4c, 8);
        check(Rec.n == 1, "v4 unfinished bitmap is dropped");
        feed(v4a, 8); feed(v4b, 8); feed(v4c, 8);
        check(Rec.n == 2, "v4 next bitmap is whole");
        if (lost) Ps2PadInputLost(&Pad, 1); else Now += 41;
        feed(v4a, 8);
        check(Rec.n == 1 && at(0, 685, 345), "v4 repeated contacts are dropped");
        start(FAM_ALPS_V8, 0);
        feed(v8a, 6);
        if (lost) Ps2PadInputLost(&Pad, 1); else Now += 41;
        feed(v8b, 6);
        check(!Rec.frames, "v8 first packet is dropped");
    }
    /* a refused byte in between breaks the pair as well */
    Pads = "resync";
    start(FAM_ALPS_V8, 0);
    feed(v8a, 6);
    Ps2PadByteAt(&Pad, 0x00, Now);
    feed(v8b, 6);
    check(!Rec.frames, "v8 pair does not cross a resync");
    start(FAM_ALPS_V4, 0);
    feed(v4a, 8); feed(v4b, 8); feed(v4c, 8);
    check(Rec.n == 2, "v4 bitmap before a resync");
    Ps2PadByteAt(&Pad, 0x00, Now);
    feed(v4a, 8);
    check(Rec.n == 1 && at(0, 685, 345), "v4 repeated contacts do not cross a resync");
    feed(v4b, 8); feed(v4c, 8);
    check(Rec.n == 2, "v4 second finger back with the next bitmap");
    feed(v4a, 8); feed(v4b, 8);
    Ps2PadByteAt(&Pad, 0x00, Now);
    feed(v4c, 8);
    check(Rec.n == 1, "v4 unfinished bitmap does not cross a resync");
#ifndef PS2_DOS9X
    {
        int i;

        /* contacts from reports of two epochs are unqualified */
        Pads = "epochs";
        start(FAM_ALPS_V8, 0);
        for (i = 0; i < 6; i++) Ps2PadByteEpoch(&Pad, v8a[i], Now, 7);
        for (i = 0; i < 6; i++) Ps2PadByteEpoch(&Pad, v8b[i], Now, 7);
        check(Pad.FrameEpoch == 7, "v8 pair of one epoch");
        for (i = 0; i < 6; i++) Ps2PadByteEpoch(&Pad, v8a[i], Now, 7);
        for (i = 0; i < 6; i++) Ps2PadByteEpoch(&Pad, v8b[i], Now, 8);
        check(Pad.FrameEpoch == 0, "v8 pair of two epochs");
        start(FAM_ALPS_V4, 0);
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4a[i], Now, 7);
        check(Pad.FrameEpoch == 7, "v4 single report epoch");
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4b[i], Now, 7);
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4c[i], Now, 7);
        check(Rec.n == 2 && Pad.FrameEpoch == 7, "v4 bitmap of one epoch");
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4a[i], Now, 8);
        check(Rec.n == 2 && Pad.FrameEpoch == 0, "v4 repeated contacts of an older epoch");
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4b[i], Now, 9);
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4c[i], Now, 9);
        check(Rec.n == 2 && Pad.FrameEpoch == 0, "v4 bitmap of two epochs");
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4a[i], Now, 9);
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4b[i], Now, 0);
        for (i = 0; i < 8; i++) Ps2PadByteEpoch(&Pad, v4c[i], Now, 9);
        check(Rec.n == 2 && Pad.FrameEpoch == 0, "v4 bitmap with an unqualified report");
    }
#endif
}

/* bare PS/2 packets of an external mouse, only while the stream is in step */
static void bare(void)
{
    static const UCHAR mouse[] = { 0x19, 0xFB, 0x04 };          /* -5, up 4, left */
    static const UCHAR v8left[] = { 0x38, 0x10, 0x00, 0x08, 0x10, 0x00 };
    int g;

    for (g = 0; g < 3; g++) {
        Pads = Gen[g].name;
        start(Gen[g].family, Gen[g].opts);
        feed(mouse, 3);
        check(!Rec.frames && Rec.dx == -5 && Rec.dy == -4 && Pad.WirePackets == 1 && !Pad.WireErrors,
              "bare mouse packet");
        Ps2PadByteAt(&Pad, 0x00, Now);
        memset(&Rec, 0, sizeof(Rec));
        feed(mouse, 3);
        check(!Rec.sticks && !Rec.dx && Pad.WirePackets == 1 && !Pad.Count, "no bare packet out of step");
    }
    Pads = "v8";
    start(FAM_ALPS_V8, 0);
    check(lifted(v8left, 6, 1) && !Rec.sticks, "v8 packet that looks like a bare one");
}

/* ---- identification ---- */

static void table(void)
{
    static const struct { ULONG e7, ec; int family; UCHAR ver; const char *what; } row[] = {
        { 0x33020A, 0x88079D, FAM_ALPS_V1, 1, "v1 by its E7 report" },
        { 0x730264, 0x88078A, FAM_ALPS_V4, 4, "v4 by EC .. .. 8A" },
        { 0x730264, 0x73018A, FAM_ALPS_V4, 4, "v4 whatever the EC report starts with" },
        { 0x730264, 0x88079D, FAM_ALPS_V3, 3, "v3 with the E7 report of v4" },
        { 0x730264, 0x88081D, FAM_ALPS_V3R, 0x31, "Rushmore with the E7 report of v4" },
        { 0x730350, 0x730100, FAM_ALPS_V5, 5, "v5" },
        { 0x730014, 0x88079D, FAM_ALPS_V6, 6, "v6 by its E7 report" },
        { 0x730328, 0x88B322, FAM_ALPS_V7, 7, "v7 before v8" },
        { 0x730314, 0x73030A, FAM_ALPS_V8, 8, "v8 SS4" },
        { 0x730328, 0x73030A, FAM_ALPS_V8, 8, "v8 SS5" }
    };
    unsigned i;

    for (i = 0; i < sizeof(row) / sizeof(row[0]); i++) {
        Pads = row[i].what;
        wire(row[i].family, 0);
        identity(row[i].e7, row[i].ec);
        check(detect() == PS2PAD_ALPS && Pad.Ver == row[i].ver, "generation of alps_identify");
    }
    Pads = "not ALPS";
    wire(FAM_ALPS_V4, 0);
    identity(0x730264, 0x00008B);
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_ABSENT && !Pad.Probe.family, "v4 needs EC .. .. 8A");
    wire(FAM_ALPS_V8, 0);
    identity(0x730315, 0x000000);
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_ABSENT && !Pad.Probe.family, "v8 needs E7 .. .. 14 or 28");
}

static void cs19(void)
{
    Pads = "CS19";
    wire(FAM_ALPS_V8, 0);
    Cs19Id[0] = 0x02; Cs19Id[1] = 0x20;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_UNSUPPORTED && Pad.Probe.family == PS2PAD_ALPS &&
          Pad.Probe.version == 8 && !strcmp(Pad.Name, "ALPS CS19") && !Dev.dev.resets && !fam_native(&Dev.dev),
          "a CS19 TrackPoint stays a mouse");
    wire(FAM_ALPS_V8, 0);
    Cs19Id[0] = 0x02; Cs19Id[1] = 0x2F;
    check(detect() == PS2PAD_NONE, "CS19 firmware 2F");
    wire(FAM_ALPS_V8, 0);
    Cs19Id[0] = 0x02; Cs19Id[1] = 0x30;
    check(detect() == PS2PAD_ALPS, "a DualPoint that answers E1 with firmware 30 is a pad");
    wire(FAM_ALPS_V8, 0);
    Cs19Id[0] = 0x01; Cs19Id[1] = 0x20;
    check(detect() == PS2PAD_ALPS, "a pad that answers E1 with variant 01 is a pad");

    /* the second byte of the reply comes after the read has given up */
    wire(FAM_ALPS_V8, 0);
    Cs19Id[0] = 0x02; Cs19Id[1] = 0x20;
    Cs19Late = 1;
    check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_UNSUPPORTED && !Pad.Probe.route_uncertain &&
          !strcmp(Pad.Name, "ALPS CS19") && !LateSends, "a CS19 with a late reply is asked again");
    wire(FAM_ALPS_V8, 0);
    Cs19Id[0] = 0x01; Cs19Id[1] = 0x20;
    Cs19Late = 2;
    check(detect() == PS2PAD_ALPS && !LateSends, "a pad with late E1 replies is a pad, no reset over the reply");
#ifndef PS2_DOS9X
    wire(FAM_ALPS_V8, 0);
    Cs19Id[0] = 0x02; Cs19Id[1] = 0x20;
    Cs19Late = 1;
    check(detect_synchronized() == PS2PAD_NONE && Pad.Probe.status == WH_PENDING && Pad.Probe.route_uncertain &&
          Pad.Probe.reply_missing == 1 && !LateSends && !Dev.dev.resets,
          "the synchronized probe leaves the late E1 reply as a debt");
#endif
}

/* ---- failures: every one leaves a device that resets to a plain mouse ---- */

static int plain_after_reset(void)
{
    WH_PS2_RESET reset;
    int i, n = 0, ok = 0;

    RefuseAt = -1;
    CutReport = -1;
    wh_ps2_settle_status(&Io, &Pad.Probe.reply_missing);
    /* A pad still waiting for an argument answers the first two bytes with
       Resend and Error. */
    for (i = 0; i < 3 && !ok; i++) ok = wh_ps2_reset(&Io, &reset) == WH_OK;
    if (!ok || !Ps2Cmd(&Io, 0xF4) || fam_native(&Dev.dev)) return 0;
    fam_touch(&Dev.dev, 0, NULL, 0, 0, 0);
    if (!fam_move(&Dev.dev, 3, 4, 0)) return 0;
    for (i = 0; i < 3; i++) n += famdev_byte(&Dev) >= 0;
    return n == 3 && famdev_byte(&Dev) < 0;
}

/* Get Device ID stands for a nibble of a register access and ends the set-up
   of v4. Its reply byte is missing: nothing goes out on top of it. */
static void short_ids(void)
{
    static const struct { int family; unsigned opts; int ids; const char *what; } row[] = {
        { FAM_ALPS_V4, 0, 2, "v4" }, { FAM_ALPS_V6, FAM_OPT_DUALPOINT, 1, "v6" }
    };
    unsigned i;
    int k;

    for (i = 0; i < 2; i++) {
        Pads = row[i].what;
        wire(row[i].family, row[i].opts);
        detect();
        check(F2No == row[i].ids, "Get Device ID commands of the set-up");
        for (k = 0; k < row[i].ids; k++) {
            wire(row[i].family, row[i].opts);
            CutF2 = k;
            check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_PENDING && Pad.Probe.route_uncertain &&
                  Pad.Probe.reply_missing == 1 && !LateSends && F2No == k + 1, "missing id is a debt, nothing follows it");
            check(plain_after_reset() && !LateSends, "plain mouse once the debt is settled");
        }
    }
}

static void failures(void)
{
    unsigned g;

    for (g = 0; g < GENS; g++) {
        const GENERATION *e = &Gen[g];
        int total, first, k;

        Pads = e->name;
        wire(e->family, e->opts);
        detect();
        total = Sends;
        first = total - (int)e->length;
        for (k = first; k < total; k++) {
            int r, hidden = e->setup == SetupV8Hidden && k - first >= 6 && k - first < 19;

            wire(e->family, e->opts);
            RefuseAt = k;
            r = detect();
            if (hidden && (k - first == 15 || k - first == 17)) {
                /* the argument of E8 or F3 is still owed, so the pad takes EA for it */
                check(r == PS2PAD_NONE && Pad.Probe.route_uncertain && plain_after_reset(),
                      "refused argument of 00D7 leaves the route uncertain");
                continue;
            }
            if (hidden) {
                /* an unreadable 00D7 is no failure: there is no stick */
                check(r == PS2PAD_ALPS && !Pad.Stick, "refused 00D7 read keeps the pad");
                continue;
            }
            check(r == PS2PAD_NONE && Pad.Proto == PS2PAD_NONE && Pad.Probe.family == PS2PAD_ALPS &&
                  Pad.Probe.version == e->ver && Pad.Probe.status == WH_IO, "refused set-up command");
            check(plain_after_reset(), "plain mouse after a failed set-up");
        }
        /* a refused command of the first round before the pad is recognised
           is not this family; after it, the family has failed */
        for (k = first - 2 * (int)sizeof(Identify) - 2; k < first; k++) {
            wire(e->family, e->opts);
            RefuseAt = k;
            detect();
            check(k == first - (int)sizeof(Identify) - 2 || Pad.Proto == PS2PAD_NONE, "refused identification command");
            if (Pad.Proto == PS2PAD_NONE) check(plain_after_reset(), "plain mouse after a failed probe");
        }
        wire(e->family, e->opts);
        detect();
        k = ReportNo;
        wire(e->family, e->opts);
        CutReport = k;
        check(detect() == PS2PAD_NONE && Pad.Probe.route_uncertain && Pad.Probe.status == WH_PENDING,
              "short status in the last set-up report");
        check(plain_after_reset(), "plain mouse after a short status");
    }
    /* 00D7 with the command mode exit refused: the route is unknown */
    Pads = "v8 ss5";
    wire(FAM_ALPS_V8, FAM_OPT_SS5);
    detect();
    {
        int k = Sends - (int)sizeof(SetupV8Hidden) + 19;

        wire(FAM_ALPS_V8, FAM_OPT_SS5);
        RefuseAt = k;
        check(detect() == PS2PAD_NONE && Pad.Probe.route_uncertain, "refused exit after 00D7");
    }
}
#endif

/* ---- both builds ---- */

/* a pad that is recognised and refused: probing stops, nothing is set up */
static void refused(int family, unsigned opts, unsigned ver, const char *name)
{
    int r, end;

    wire(family, opts);
    if (ver == 9) identity(0x7303C8, 0x000000);
    r = detect();
    check(r == PS2PAD_NONE && Pad.Proto == PS2PAD_NONE && Pad.Probe.status == WH_UNSUPPORTED &&
          Pad.Probe.family == PS2PAD_ALPS && Pad.Probe.version == ver, "recognised and refused");
    check(!strcmp(Pad.Name, name), "refused by name");
#ifdef PS2_DOS9X
    check(Identified == (ver == 9 ? 9 : 0), "adapter evidence of a refused pad");
#else
    check(strstr(Pad.Info, "relative mode (protocol not supported)") != NULL, "reason of the refusal");
#endif
    end = famdev_sent_at(&Dev, 0xFF, 0);
    check(end > 0 && Dev.nsent == (unsigned)end + 20 && Dev.sent[Dev.nsent - 1] == 0xEA && !fam_native(&Dev.dev) &&
          !Dev.dev.cmd_mode, "no command after the identification");
}

static void refusals(void)
{
    Pads = "v9";
    refused(FAM_ALPS_V8, 0, 9, "ALPS v9");
#if !ALL_ON
    Pads = "mask off";
    refused(FAM_ALPS_V1, 0, 1, "ALPS v1");
    refused(FAM_ALPS_V3, 0, 3, "ALPS v3 (Pinnacle)");
    refused(FAM_ALPS_V3R, 0, 0x31, "ALPS v3 (Rushmore)");
    refused(FAM_ALPS_V4, 0, 4, "ALPS v4");
    refused(FAM_ALPS_V5, 0, 5, "ALPS v5 (Dolphin)");
    refused(FAM_ALPS_V6, FAM_OPT_DUALPOINT, 6, "ALPS v6");
    refused(FAM_ALPS_V7, 0, 7, "ALPS v7");
    refused(FAM_ALPS_V8, 0, 8, "ALPS v8 (SS4)");
    refused(FAM_ALPS_V8, FAM_OPT_SS5, 8, "ALPS v8 (SS5)");
#endif
}

/* A plain mouse, and a TrackPoint, which answers the reports of this probe as
   a plain mouse does and E1 with its own ids: neither is an ALPS pad. */
static void mice(void)
{
    int trackpoint;

    for (trackpoint = 0; trackpoint < 2; trackpoint++) {
        Pads = trackpoint ? "TrackPoint" : "plain mouse";
        wire(FAM_PLAIN, 0);
        if (trackpoint) { Cs19Id[0] = 0x01; Cs19Id[1] = 0x0E; }
        check(detect() == PS2PAD_NONE && Pad.Probe.status == WH_ABSENT && !Pad.Probe.family, "not an ALPS pad");
        check(!Dev.dev.resets && !Cs19 && famdev_sent_at(&Dev, 0xE1, 0) < 0, "no reset and no TrackPoint question");
    }
}

#if ALL_ON
/* v3, v5 and v7 on this host */
static void older(void)
{
    static const UCHAR v3[] = { 0x9F, 0x2A, 0x15, 0x01, 0x39, 0x30 };
    static const UCHAR v5[] = { 0xC8, 0x2A, 0x15, 0x01, 0x23, 0x30 };
    static const UCHAR v7[] = { 0xCD, 0x65, 0x6E, 0x7D, 0x40, 0x00 };

    Pads = "v3";
    start(FAM_ALPS_V3, 0);
    check(Pad.Ver == 3 && one(v3, 6, 685, 345, 1), "v3 native");
    Pads = "v5";
    start(FAM_ALPS_V5, 0);
    check(Pad.Ver == 5 && one(v5, 6, 0x1AA, 0x115, 1), "v5 native");
    Pads = "v7";
    start(FAM_ALPS_V7, 0);
    feed(v7, 6);
    check(Pad.Ver == 7 && Rec.frames == 1 && Rec.t[0].X == 1501 && Rec.t[0].Y == 0x7FF - 813 && Rec.buttons == 1,
          "v7 native");
}
#endif

int main(void)
{
    refusals();
    mice();
#if ALL_ON
    setup();
    v8_otp();
    table();
    cs19();
    v1_packets();
    v4_packets();
    v6_packets();
    v8_ss4_packets();
    v8_ss5_packets();
    scripted();
    framing();
    gaps();
    pairing();
    pairing_v3_v5();
    bare();
    failures();
    short_ids();
    older();
#endif
    printf("RESULT tfamalps %s (%d checks)\n", Fails ? "FAIL" : "PASS", Checks);
    return Fails != 0;
}
