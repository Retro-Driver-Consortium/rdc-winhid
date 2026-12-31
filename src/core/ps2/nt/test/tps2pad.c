/*
 * tps2pad.c - host test of the PS/2 touch pad protocols (src/core/ps2) and
 * the touch pad gesture engine (src/ptp.c): a mock Synaptics, Elantech v4 and
 * ALPS v2 and v7 pads answer the detection commands; packets are made the way
 * Documentation/input/devices/elantech.rst / alps.rst, alps.c and synaptics.c
 * describe them.
 *
 *   python -B src/nt/test/hosttest.py --ps2-only
 *
 * (The paths are those of the staged fixture directory that src/nt/test/hosttest.py
 * builds; the sources are not in one folder in the repository.)
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "ps2priv.h"

/* ---- OS stubs ---- */
static ULONG Now = 1000;
static ULONG CfgEdge = 2;
static ULONG CfgAccel = 1;
void UsbMemSet(void *D, int V, ULONG L) { memset(D, V, L); }
void UsbMemCpy(void *D, const void *S, ULONG L) { memcpy(D, S, L); }
#include "wh_transport.h"
#include "wh_host.h"

wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address,
                               wh_u32 caps, wh_u8 *route)
{
    (void)port; (void)family; (void)address; (void)caps; (void)route;
    return WH_UNSUPPORTED;
}

ULONG OsTimeMs(void) { return Now; }

ULONG Ps2ProbeTimeMs(void)
{
    return OsTimeMs();
}

wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    if (host != PS2PAD_AUX_PORT) return WH_INVALID;
    Now += us / 1000;
    return WH_OK;
}
ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    return OsGetConfig(Name, Default);
}
#ifndef RDC_WDM_PINCH
BOOLEAN RdcLegacyPinchPath(void) { return TRUE; }
BOOLEAN RdcLegacyPinchKey(BOOLEAN Down) { (void)Down; return TRUE; }
void RdcLegacyPinchWheel(SHORT Detents) { (void)Detents; }
#endif
OS_IRQL OsLock(void) { return 0; }
void OsUnlock(OS_IRQL Old) { (void)Old; }
void UsbLog(ULONG Level, const char *Fmt, ...) { (void)Level; (void)Fmt; }
void OsKbdInput(const USB_KEY_EVENT *Events, ULONG Count)
{
    (void)Events;
    (void)Count;
}
ULONG OsGetConfig(const char *N, ULONG D)
{
    if (strcmp(N, "TouchpadEdgeScroll") == 0) return CfgEdge;
    if (strcmp(N, "TouchpadAccel") == 0) return CfgAccel;
    return D;
}
int UsbFormat(char *B, int N, const char *F, ...) { va_list a; int r; va_start(a, F); r = vsnprintf(B, N, F, a); va_end(a); return r; }
void HidExtMouse(void *H, UCHAR B, LONG X, LONG Y, SHORT W, SHORT P) { (void)H; (void)B; (void)X; (void)Y; (void)W; (void)P; }
LONG HidGetField(const UCHAR *R, ULONG L, const HID_FIELD *F, ULONG I) { (void)R; (void)L; (void)F; (void)I; return 0; }

static int fails;
static void chk(int c, const char *what)
{
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}

/* ---- events ---- */
static LONG SumX, SumY, SumW;
static UCHAR Btn, Clicks[32];
static int NClicks;

static void Out(void *Ctx, UCHAR B, LONG Dx, LONG Dy, SHORT W, SHORT P)
{
    (void)Ctx; (void)P;
    SumX += Dx; SumY += Dy; SumW += W;
    if (B != Btn && NClicks < 32) Clicks[NClicks++] = B;
    Btn = B;
}

static void Clear(void) { SumX = SumY = SumW = 0; NClicks = 0; }

/* ---- mock device ---- */
#define M_SYN   1
#define M_ELAN  2
#define M_ALPS  3
#define M_ALPS2 4
static int Kind;
static UCHAR Hist[256];
static int NHist;
static UCHAR Q[16];
static int Qh, Qt;
static int CmdMode, AddrNib, Addr, ArgFor;
static UCHAR Regs[0x10000 / 64];        /* only a few registers matter */
static int V7ClickPad, V7Stick;
static ULONG V2E7;
static UCHAR V2Ec[3];
static int V2Fail, V2InitAt, V2Exits, V2Reporting, V2Tap, V2Drain;
static int V2DrainMode, V2Draining, V2Drains;
static ULONG V2DrainStart, V2DrainTime[2];

static void Put(UCHAR b) { Q[Qt++ % 16] = b; }
/* the bytes before the E9 that is being answered (H(1) = the one just before it) */
static int H(int back) { return NHist - 1 - back >= 0 ? Hist[(NHist - 1 - back) % sizeof(Hist)] : -1; }

static int Nibble(UCHAR c, int arg)
{
    static const UCHAR rate[7] = { 0x0A, 0x14, 0x28, 0x3C, 0x50, 0x64, 0xC8 };
    int i;
    switch (c) {
    case 0xF0: return 0;
    case 0xF6: return 1;
    case 0xE7: return 2;
    case 0xF2: return 10;
    case 0xE6: return 15;
    case 0xE8: return 11 + arg;
    case 0xF3: for (i = 0; i < 7; i++) if (rate[i] == arg) return 3 + i;
    }
    return -1;
}

static void Info(void)
{
    /* the command bytes before E9 tell what is asked */
    int sliced = H(1) >= 0 && H(2) == 0xE8 && H(4) == 0xE8 && H(6) == 0xE8 && H(8) == 0xE8;
    int q = sliced ? (H(7) << 6) | (H(5) << 4) | (H(3) << 2) | H(1) : -1;
    int e6 = sliced && H(9) == 0xE6;
    if (Kind == M_SYN) {
        if (sliced && !e6) { Put(0x00); Put(0x47); Put(0x00); return; }     /* detect */
        if (e6) {
            switch (q) {
            case 0x00: Put(0x01); Put(0x47); Put(0x18); return;             /* 8.1 */
            case 0x01: Put(0x00); Put(0x00); Put(0x00); return;
            case 0x02: Put(0xC0); Put(0x47); Put(0x83); return;             /* extended, 4 requests; pass-through, multi finger, palm */
            case 0x03: Put(0x01); Put(0x00); Put(0xB1); return;             /* new absolute format */
            case 0x0C: Put(0x08); Put(0x00); Put(0x00); return;             /* advanced gesture mode */
            }
        }
        Put(0x00); Put(0x00); Put(0x64);
        return;
    }
    if (Kind == M_ELAN) {
        if (H(1) == 0xE6 && H(2) == 0xE6 && H(3) == 0xE6) { Put(0x3C); Put(0x03); Put(0xC8); return; }
        if (e6 && q == 0x01) { Put(0x46); Put(0x1F); Put(0x01); return; }   /* v4, button pad */
        if (H(2) == 0xF8) {
            switch (H(1)) {
            case 0x02: Put(0x00); Put(0x10); Put(0x0A); return;
            case 0x03: Put(0x00); Put(0x00); Put(0x00); return;
            case 0x04: Put(0x00); Put(0x42); Put(0x02); return;
            case 0x00: Put(0x7B); Put(0xB8); Put(0xD0); return;             /* 3000 x 2000 */
            }
        }
        Put(0x00); Put(0x00); Put(0x64);
        return;
    }
    if (Kind == M_ALPS2) {
        if (H(1) == 0xE6 && H(2) == 0xE6 && H(3) == 0xE6) { Put(3); Put(0); Put(100); return; }
        if (H(1) == 0xE7 && H(2) == 0xE7 && H(3) == 0xE7) {
            Put((UCHAR)(V2E7 >> 16)); Put((UCHAR)(V2E7 >> 8)); Put((UCHAR)V2E7); return;
        }
        if (H(1) == 0xEC && H(2) == 0xEC && H(3) == 0xEC) {
            Put(V2Ec[0]); Put(V2Ec[1]); Put(V2Ec[2]); return;
        }
        Put(0); Put(0); Put(10); return;
    }
    /* ALPS v7 */
    if (CmdMode && AddrNib == 4) {
        Put((UCHAR)(Addr >> 8)); Put((UCHAR)Addr);
        Put((UCHAR)(Addr == 0xC2C8 && V7Stick ? 0x80 : Regs[Addr & 0x3FF]));
        return;
    }
    if (H(1) == 0xE6 && H(2) == 0xE6 && H(3) == 0xE6) { Put(0x00); Put(0x00); Put(0x0A); return; }
    if (H(1) == 0xE7 && H(2) == 0xE7 && H(3) == 0xE7) { Put(0x73); Put(0x03); Put(0x0A); return; }
    if (H(1) == 0xEC && H(2) == 0xEC && H(3) == 0xEC) { Put(0x88); Put((UCHAR)(V7ClickPad ? 0xB9 : 0xBA)); Put(0x00); CmdMode = 1; AddrNib = -1; return; }
    Put(0x00); Put(0x00); Put(0x64);
}

static BOOLEAN Send(void *Ctx, UCHAR b)
{
    (void)Ctx;
    Hist[NHist++ % sizeof(Hist)] = b;
    V2Draining = 0;
    if (Kind == M_ALPS2 && V2InitAt >= 0 && NHist - 1 - V2InitAt == V2Fail) return FALSE;
    if (Kind == M_ALPS2 && b == 0xEA && H(1) == 0xE9 && H(2) == 0xEC && ++V2Exits == 2) {
        V2InitAt = NHist;
        if (V2Fail == -2) return FALSE;
    }
    Put(0xFA);
    if (ArgFor) {                       /* argument of E8 / F3 */
        UCHAR c = (UCHAR)ArgFor;
        ArgFor = 0;
        if (Kind == M_ALPS2 && V2InitAt >= 0 && c == 0xE8 && H(2) == 0xF5 && H(3) == 0xF5) V2Tap = b != 0;
        if (Kind == M_ALPS && CmdMode && AddrNib >= 0) {
            int n = Nibble(c, b);
            if (AddrNib < 4) { Addr = (Addr << 4) | n; AddrNib++; }
            else if (n >= 0) { Regs[Addr & 0x3FF] = (UCHAR)((Regs[Addr & 0x3FF] << 4) | n); }
        }
        return TRUE;
    }
    if (b == 0xE8 || b == 0xF3) { ArgFor = b; return TRUE; }
    if (Kind == M_ALPS2) {
        if (b == 0xF4) V2Reporting = 1;
        if (b == 0xF5 || b == 0xF6 || b == 0xFF) V2Reporting = 0;
        if (b == 0xF5 && H(1) == H(2) && H(2) == H(3) && (H(1) == 0xE6 || H(1) == 0xE7)) {
            V2Draining = 1;
            V2DrainStart = Now;
            V2Drains++;
            if (V2DrainMode != 1) {
                Put(0x08); Put(0);
                if (H(1) == 0xE7 && !V2DrainMode) Put(0);
            }
        }
    }
    if (Kind == M_ALPS && CmdMode) {
        if (b == 0xEA) { CmdMode = 0; return TRUE; }
        if (b == 0xEC) { AddrNib = 0; Addr = 0; return TRUE; }
        if (b == 0xE9) { Info(); return TRUE; }
        if (AddrNib >= 0) {
            int n = Nibble(b, 0);
            if (b == 0xF2) Put(0x00);
            if (AddrNib < 4) { Addr = (Addr << 4) | n; AddrNib++; }
            else if (n >= 0) { Regs[Addr & 0x3FF] = (UCHAR)((Regs[Addr & 0x3FF] << 4) | n); }
        }
        return TRUE;
    }
    if (b == 0xFF) { Put(0xAA); Put(0x00); }
    if (b == 0xF2) Put(0x00);
    if (b == 0xE9) Info();
    return TRUE;
}

static int Read(void *Ctx, ULONG Ms)
{
    (void)Ctx;
    if (V2Draining == 2) {
        if (Qh == Qt) Now += Ms;
        else {
            Now += 30;                                 /* delayed trailing byte */
            V2Drain++;
        }
        V2DrainTime[V2Drains - 1] = Now - V2DrainStart;
    }
    if (Qh == Qt) return -1;
    return Q[Qh++ % 16];
}

static BOOLEAN SendAck(void *Ctx, UCHAR b)
{
    BOOLEAN ack = (BOOLEAN)(Send(Ctx, b) && Read(Ctx, 30) == 0xFA);

    if (V2Draining == 1) V2Draining = 2;
    return ack;
}

static PS2PAD Pad;
static PS2PAD_IO Io = { NULL, SendAck, Read };

static int Detect(int kind)
{
    Kind = kind; NHist = 0; Qh = Qt = 0; CmdMode = 0; ArgFor = 0;
    memset(Regs, 0, sizeof(Regs));
    return Ps2PadDetect(&Pad, &Io, Out, NULL);
}

static void Feed(const UCHAR *p, int n)
{
    int i;
    for (i = 0; i < n; i++) Ps2PadByte(&Pad, p[i]);
    Now += 12;
    Ps2PadTick(&Pad);
}

static void Idle(int ms)
{
    int i;
    for (i = 0; i < ms; i += 10) { Now += 10; Ps2PadTick(&Pad); }
}

/* ---- Synaptics packets (synaptics.c: synaptics_parse_hw_state) ---- */
static void Syn(int x, int y, int z, int w, int btn)
{
    UCHAR p[6];
    p[0] = (UCHAR)(0x80 | ((w & 0x0C) << 2) | ((w & 0x02) << 1) | (btn & 3));
    p[1] = (UCHAR)(((y >> 4) & 0xF0) | ((x >> 8) & 0x0F));
    p[2] = (UCHAR)z;
    p[3] = (UCHAR)(0xC0 | ((y & 0x1000) >> 7) | ((x & 0x1000) >> 8) | ((w & 1) << 2) | (btn & 1));
    p[4] = (UCHAR)x;
    p[5] = (UCHAR)y;
    Feed(p, 6);
}

static void SynAgm(int x, int y)
{
    UCHAR p[6];
    x >>= 1; y >>= 1;
    p[0] = 0x80 | 0x04;                                 /* w = 2 */
    p[1] = (UCHAR)x; p[2] = (UCHAR)y;
    p[3] = 0xC0;
    p[4] = (UCHAR)(((y >> 4) & 0xF0) | ((x >> 8) & 0x0F));
    p[5] = 0x10;                                        /* gesture packet */
    Ps2PadByte(&Pad, p[0]); Ps2PadByte(&Pad, p[1]); Ps2PadByte(&Pad, p[2]);
    Ps2PadByte(&Pad, p[3]); Ps2PadByte(&Pad, p[4]); Ps2PadByte(&Pad, p[5]);
}

static void SynStick(int b, int dx, int dy)
{
    UCHAR p[6];
    p[0] = 0x84; p[3] = 0xC4;
    p[1] = (UCHAR)(0x08 | b | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0));
    p[4] = (UCHAR)dx; p[5] = (UCHAR)dy; p[2] = 0;
    Feed(p, 6);
}

/* ---- Elantech v4 packets (elantech.rst: "hardware version 4") ---- */
static void ElanStatus(int mask, int btn)
{
    UCHAR p[6] = { 0, 0, 0, 0x10, 0, 0 };
    p[0] = (UCHAR)btn; p[1] = (UCHAR)mask;
    Feed(p, 6);
}

static void ElanHead(int id, int x, int y, int btn)
{
    UCHAR p[6];
    int yr = 2000 - y;
    p[0] = (UCHAR)(0x10 | btn);
    p[1] = (UCHAR)(0x40 | ((x >> 8) & 0x0F));
    p[2] = (UCHAR)x;
    p[3] = (UCHAR)(((id + 1) << 5) | 0x10 | 0x01);
    p[4] = (UCHAR)(0x80 | ((yr >> 8) & 0x0F));
    p[5] = (UCHAR)yr;
    Feed(p, 6);
}

/* ---- ALPS v7 (Linux alps.c: alps_get_finger_coordinate_v7 and friends) ---- */
static void Alps7(int n, int x0, int y0, int x1, int y1, int btn)
{
    UCHAR p[6];
    int r0 = 0x7FF - y0, r1 = 0x7FF - y1;
    if (n == 0) {
        UCHAR idle[6] = { 0x48, 0, 0x40, 0x48, 0, 0 };
        Feed(idle, 6);
        return;
    }
    if (n < 2) { x1 = 0xFF0; r1 = 0x7FF; }
    p[0] = (UCHAR)(0x48 | (btn ? 0x80 : 0) | (r0 & 7));
    p[1] = (UCHAR)(r0 >> 3);
    p[2] = (UCHAR)(0x40 | ((x0 & 0x800) >> 4) | ((x0 >> 5) & 0x3F));
    p[3] = (UCHAR)(0x48 | ((x1 & 0x800) >> 4) | ((x0 & 0x18) << 1) | (x0 & 7));
    p[4] = (UCHAR)(0x40 | ((x1 & 0x400) >> 3) | ((x1 >> 4) & 0x3F));
    p[5] = (UCHAR)(((r1 & 0x400) >> 3) | ((r1 >> 4) & 0x3F));
    Feed(p, 6);
}

static void Alps7Stick(void)
{
    /* X = -65, raw Y = 74 (bit 6 is in byte 3), left button in byte 1. */
    static const UCHAR move[] = { 0x48, 0x01, 0xFF, 0x6A, 0x0E, 0x10 };
    static const UCHAR release[] = { 0x48, 0x00, 0x40, 0x48, 0x06, 0x00 };
    Feed(move, sizeof(move));
    Feed(release, sizeof(release));
}

/* ---- ALPS v2 packets and setup (Linux alps.c) ---- */
static const UCHAR V2PassOn[] = { 0xE7, 0xE7, 0xE7, 0xF5 };
static const UCHAR V2Absolute[] = {
    0xE9, 0xF5, 0xF5, 0xE8, 0x00,                     /* hardware tap off */
    0xF5, 0xF5, 0xF5, 0xE9,                           /* status */
    0xF5, 0xF5, 0xF5, 0xF5, 0xF4, 0xF0                /* knock and poll mode */
};
static const UCHAR V2PassOff[] = { 0xE6, 0xE6, 0xE6, 0xF5 };
static const UCHAR V2Stream[] = { 0xEA, 0xF5 };

static int DetectV2(ULONG E7, int Fail)
{
    /* A v3-looking EC report checks that the E7 table has priority. */
    V2E7 = E7; V2Ec[0] = 0x88; V2Ec[1] = 0x07; V2Ec[2] = 0x90;
    V2Fail = Fail; V2InitAt = -1; V2Exits = 0;
    V2Reporting = 0; V2Tap = 1; V2Drain = 0;
    V2Drains = V2Draining = 0;
    V2DrainTime[0] = V2DrainTime[1] = 0;
    Btn = 0;
    Clear();
    return Detect(M_ALPS2);
}

static void V2DetectModel(ULONG E7, const char *Model, int Header, int Mask, int Pass, int Dual)
{
    int r = DetectV2(E7, -1), at = V2InitAt;

    printf("ALPS v2 detection %s E7 %02lX %02lX %02lX: %s\n", Model, E7 >> 16, (E7 >> 8) & 255,
           E7 & 255, Pad.Info);
    chk(r == PS2PAD_ALPS && Pad.Ver == 2 && Pad.PktSize == 6 && Pad.Byte0 == Header && Pad.Mask0 == Mask &&
        Pad.Stick == Dual && Pad.MaxX == 1023 && Pad.MaxY == 767 && Pad.Ptp.Flags == PTP_PAD_ONEFINGER &&
        Pad.Ptp.EdgeScroll, "alps v2: detected with model framing, one contact and edge scrolling");
    chk(at >= 0 && (size_t)(NHist - at) == sizeof(V2Absolute) + sizeof(V2Stream) +
        (Pass ? sizeof(V2PassOn) + sizeof(V2PassOff) : 0), "alps v2: exact init length");
    if (at >= 0) {
        if (Pass) {
            chk(memcmp(Hist + at, V2PassOn, sizeof(V2PassOn)) == 0, "alps v2: pass-through on");
            at += sizeof(V2PassOn);
        }
        chk(memcmp(Hist + at, V2Absolute, sizeof(V2Absolute)) == 0, "alps v2: tap off, status, knock and poll");
        at += sizeof(V2Absolute);
        if (Pass) {
            chk(memcmp(Hist + at, V2PassOff, sizeof(V2PassOff)) == 0, "alps v2: pass-through off");
            at += sizeof(V2PassOff);
        }
        chk(memcmp(Hist + at, V2Stream, sizeof(V2Stream)) == 0, "alps v2: stream then disable");
    }
    chk(V2Drain == (Pass ? 5 : 0) && Qh == Qt, "alps v2: pass-through trailing bytes drained");
    chk(!V2Tap && !V2Reporting, "alps v2: hardware tapping and reporting end off");
}

static void Alps2(int Head, int X, int Y, int Z, int Buttons, int Low)
{
    UCHAR p[6];

    p[0] = (UCHAR)Head;
    p[1] = (UCHAR)(X & 0x7F);
    p[2] = (UCHAR)(((X >> 4) & 0x78) | Low);
    p[3] = (UCHAR)(((Y >> 3) & 0x70) | 8 | Buttons);
    p[4] = (UCHAR)(Y & 0x7F);
    p[5] = (UCHAR)Z;
    Feed(p, sizeof(p));
}

static void TestAlps2Middle(void)
{
    int i;

    Clear();
    Alps2(0xF8, 0, 0, 0, 4, 0);
    chk(Btn == 4 && NClicks == 1 && Clicks[0] == 4 && !SumX && !SumY && !SumW,
        "alps v2: pad frame presses middle");
    for (i = 1; i <= 2; i++) {
        Alps2(0xF8, 5, 24, 127, 4, 0);
        chk(Btn == 4 && NClicks == 1 && SumX == 5 * i && SumY == -24 * i && !SumW,
            "alps v2: pad middle stays down during stick pointer motion without scrolling");
    }
    Alps2(0xF8, 0, 0, 0, 0, 0);
    chk(!Btn && NClicks == 2 && Clicks[1] == 0 && SumX == 10 && SumY == -48 && !SumW,
        "alps v2: pad middle releases once");

    for (i = 0; i < 2; i++) {
        Clear();
        Alps2(0xF8, 0, 0, 127, 4, 0);
        chk(!Btn && !NClicks && !SumX && !SumY && !SumW, "alps v2: stick middle defers the click");
        if (i) {
            Alps2(0xF8, 5, 24, 127, 4, 0);
            chk(!Btn && !NClicks && !SumX && !SumY && SumW == 2,
                "alps v2: stick middle motion scrolls without a click");
        }
        Clear();
        Alps2(0xF8, 0, 0, 0, 0, 0);
        if (i)
            chk(!Btn && !NClicks, "alps v2: pad release after stick scrolling emits no click");
        else
            chk(!Btn && NClicks == 2 && Clicks[0] == 4 && Clicks[1] == 0,
                "alps v2: pad release of a still stick emits one middle down and up");
        chk(!Pad.StickMid && !SumX && !SumY && !SumW, "alps v2: pad release ends stick scroll mode");
        Clear();
        Alps2(0xF8, 5, 24, 127, 0, 0);
        chk(!Btn && !NClicks && SumX == 5 && SumY == -24 && !SumW,
            "alps v2: stick moves the pointer after pad release");
    }
}

static void TestAlps2(void)
{
    static const UCHAR bare[] = { 0x2A, 7, 0xF7 };
    static const UCHAR embedded[] = { 0xCF, 0x2C, 0x10, 0x3F, 0xFE, 0xFB, 0x2F, 0x7C, 42 };
    static const UCHAR trailing[] = { 0xDF, 0x2C, 0x10, 0x2F, 0x7C, 42 };
    static const UCHAR next[] = { 0xEF, 0x2D, 0x10, 0x20, 0x7D, 42 };
    static const UCHAR invalid[] = { 0xCF, 0x2C, 0x10, 0x2F, 0x80, 42 };
    int i, r, initLen;
    ULONG packets, resyncs;

    CfgAccel = 0;
    V2DetectModel(0x6303C8, "Latitude D800", 0xF8, 0xF8, 1, 1);
    initLen = NHist - V2InitAt;
    Alps2(0xFA, 383, 255, 127, 1, 0);
    chk(SumX == 383 && SumY == -255 && Btn == 1, "alps v2: stick positive boundaries and left button");
    Clear();
    Alps2(0xF8, 384, 256, 127, 2, 0);
    chk(SumX == -384 && SumY == 256 && Btn == 2, "alps v2: stick negative boundaries and right button");
    Clear();
    Alps2(0xF8, 760, 503, 127, 0, 0);
    chk(SumX == -8 && SumY == 9 && Btn == 0 && Pad.Packets == 0, "alps v2: stick negative counts stay relative");
    Clear();
    Alps2(0xF8, 0, 0, 127, 4, 0); Alps2(0xF8, 0, 0, 127, 0, 0);
    chk(NClicks == 2 && Clicks[0] == 4 && Clicks[1] == 0, "alps v2: stick middle click");
    Clear();
    Feed(bare, sizeof(bare));
    chk(SumX == 7 && SumY == 9 && Btn == 2, "alps v2: bare PS/2 stick motion and button");

    Alps2(0xF8, 0, 0, 0, 0, 0);
    for (i = 0; i < 2; i++) {
        Clear();
        Alps2(0xF8, 0, 0, i ? 0 : 127, 1, 0);
        Alps2(0xF8, 0, 0, i ? 127 : 0, 0, 0);
        chk(!Btn && NClicks == 2 && Clicks[0] == 1 && Clicks[1] == 0,
            "alps v2: exactly one left click across pad and stick packets");
    }

    TestAlps2Middle();

    V2DetectModel(0x220214, "Latitude D600", 0xFF, 0xFF, 1, 1);
    Alps2(0xFE, 300, 380, 45, 1, 0);
    chk(Pad.Packets == 0 && Btn == 0, "alps v2: D600 rejects an F8-mask header");
    Alps2(0xFF, 300, 380, 45, 0, 0);
    chk(Pad.Packets == 1 && Pad.Ptp.PrevN == 1, "alps v2: D600 resynchronizes on FF");

    V2DetectModel(0x73020A, "plain pad", 0xF8, 0xF8, 0, 0);
    Alps2(0xF8, 370, 370, 30, 0, 3);
    chk(Pad.Ptp.PrevN == 0, "alps v2: no contact at pressure 30 with gesture and finger bits set");
    Alps2(0xF8, 370, 370, 31, 0, 0);
    chk(Pad.Ptp.PrevN == 1 && Pad.Ptp.PrevX == 370 && Pad.Ptp.PrevY == 370, "alps v2: contact starts at 31");
    Alps2(0xF8, 430, 410, 25, 0, 0);
    chk(Pad.Ptp.PrevN == 1 && SumX == 93 && SumY == 62 && SumW == 0,
        "alps v2: one finger moves right and down at engine scale at pressure 25");
    Alps2(0xF8, 430, 410, 24, 0, 0);
    chk(Pad.Ptp.PrevN == 0 && NClicks == 0, "alps v2: contact ends at pressure 24");
    Alps2(0xF8, 430, 410, 127, 0, 0);
    chk(Pad.Ptp.PrevN == 1 && SumX == 93 && SumY == 62, "alps v2: 127 is touch pressure on a pad without a stick");
    Alps2(0xF8, 430, 410, 0, 0, 0); Idle(300);
    chk(NClicks == 2 && Clicks[0] == 1 && Clicks[1] == 0, "alps v2: engine tap gives one left click");
    Clear();
    Alps2(0xF8, 0, 0, 0, 1, 0); Alps2(0xF8, 0, 0, 0, 2, 0);
    Alps2(0xF8, 0, 0, 0, 4, 0); Alps2(0xF8, 0, 0, 0, 0, 0);
    chk(NClicks == 4 && Clicks[0] == 1 && Clicks[1] == 2 && Clicks[2] == 4 && Clicks[3] == 0,
        "alps v2: pad left, right, middle and release");
    Clear();
    Alps2(0xF8, 970, 200, 40, 0, 0); Alps2(0xF8, 970, 420, 40, 0, 0); Alps2(0xF8, 970, 420, 0, 0, 0);
    chk(SumW < 0 && SumX == 0 && SumY == 0, "alps v2: one finger down at the edge scrolls down");
    Clear();
    Feed(bare, sizeof(bare));
    chk(SumX == 7 && SumY == 9 && Btn == 2, "alps v2: bare PS/2 external mouse motion");

    V2DetectModel(0x630250, "FW_BK_1", 0xEF, 0xEF, 0, 0);
    Alps2(0xFF, 0, 0, 0, 0, 0); Alps2(0xEF, 0, 0, 0, 0, 4);
    Alps2(0xFF, 0, 0, 0, 1, 4); Alps2(0xEF, 0, 0, 0, 0, 0);
    chk(NClicks == 4 && Clicks[0] == 8 && Clicks[1] == 16 && Clicks[2] == 25 && Clicks[3] == 0,
        "alps v2: FW_BK_1 back, forward and combined with pad buttons");
    V2DetectModel(0x630228, "FW_BK_2", 0xF8, 0xF8, 0, 0);
    Alps2(0xF8, 0, 0, 0, 4, 0); Alps2(0xF8, 0, 0, 0, 0, 4);
    Alps2(0xF8, 0, 0, 0, 4, 4); Alps2(0xF8, 0, 0, 0, 0, 0);
    chk(NClicks == 4 && Clicks[0] == 8 && Clicks[1] == 16 && Clicks[2] == 4 && Clicks[3] == 0,
        "alps v2: FW_BK_2 back, forward, both as middle");
    V2DetectModel(0x63023C, "wheel", 0x8F, 0x8F, 0, 0);
    Alps2(0xBF, 0, 0, 0, 0, 4);
    chk(SumW == 5, "alps v2: positive hardware wheel delta");
    Clear();
    Alps2(0xAF, 0, 0, 0, 0, 0);
    chk(SumW == -2, "alps v2: negative hardware wheel delta");
    V2DetectModel(0x730250, "four direction keys", 0xCF, 0xCF, 0, 0);
    Alps2(0xFF, 0, 0, 0, 5, 4); Alps2(0xCF, 0, 0, 0, 0, 0);
    chk(NClicks == 2 && Clicks[0] == 5 && Clicks[1] == 0 && !Btn,
        "alps v2: directional extras ignored, standard left and middle retained");

    V2DetectModel(0x620214, "interleaved DualPoint", 0xCF, 0xCF, 1, 1);
    Feed(embedded, sizeof(embedded));
    chk(SumX == -2 && SumY == 5 && Btn == 7 && NClicks == 1 && Pad.Packets == 1 && Pad.Ptp.PrevX == 300,
        "alps v2: embedded three-byte stick motion, then resumed pad and its buttons");
    packets = Pad.Packets;
    Feed(trailing, sizeof(trailing));
    chk(Pad.Packets == packets && Ps2PadBusy(&Pad), "alps v2: ambiguous trailing packet requests a tick");
    Now += 7; Ps2PadTick(&Pad);
    chk(Pad.Packets == packets, "alps v2: no flush at 19 ms");
    Now++; Ps2PadTick(&Pad);
    chk(Pad.Packets == packets + 1 && Pad.Count == 0, "alps v2: trailing six-byte packet flushed at 20 ms");
    packets = Pad.Packets;
    Feed(trailing, sizeof(trailing)); Feed(next, sizeof(next));
    chk(Pad.Packets == packets + 2 && Pad.Ptp.PrevX == 301 && Btn == 0,
        "alps v2: high seventh byte completes old pad packet and starts next");
    packets = Pad.Packets; resyncs = Pad.Resyncs;
    Feed(invalid, sizeof(invalid)); Feed(next, sizeof(next));
    chk(Pad.Packets == packets + 1 && Pad.Resyncs == resyncs + 1,
        "alps v2: high seventh byte rejects a corrupt trailer and keeps next header");
    packets = Pad.Packets; resyncs = Pad.Resyncs;
    Feed(trailing, sizeof(trailing)); Ps2PadByte(&Pad, 0x80);
    chk(Pad.Packets == packets && Pad.Resyncs == resyncs + 1 && Pad.Count == 0,
        "alps v2: invalid high seventh byte drops the ambiguous packet");
    Feed(invalid, sizeof(invalid)); Idle(20);
    chk(Pad.Packets == packets && Pad.Count == 0, "alps v2: tick drops a corrupt trailer");
    Clear();
    Ps2PadByte(&Pad, 0x00);                            /* lose sync before an apparent bare packet */
    Feed(bare, sizeof(bare)); Feed(next, sizeof(next));
    chk(Pad.Packets == packets + 1 && SumX == 0 && SumY == 0, "alps v2: junk suppresses bare packets until pad resync");
    Feed(bare, sizeof(bare));
    chk(SumX == 7 && SumY == 9, "alps v2: bare stick accepted again after resync");
    packets = Pad.Packets; resyncs = Pad.Resyncs;
    Ps2PadByte(&Pad, next[0]); Ps2PadByte(&Pad, 0x80);
    chk(Pad.Count == 0 && Pad.Resyncs > resyncs, "alps v2: ordinary pad data with bit 7 set is rejected");
    Feed(next, sizeof(next));
    chk(Pad.Packets == packets + 1 && Pad.Count == 0 && Pad.Ptp.PrevX == 301,
        "alps v2: pad framing recovers after a high payload byte");

    r = DetectV2(0x520114, -1);
    Ps2PadByte(&Pad, 0xFF);
    Feed(embedded + 1, sizeof(embedded) - 1);
    chk(r == PS2PAD_ALPS && Pad.Packets == 1 && !Pad.Resyncs && SumX == -2 && SumY == 5,
        "alps v2: 52 01 14 accepts embedded stick motion");

    r = DetectV2(0x6303C8, -2);
    chk(r == PS2PAD_NONE && Pad.Proto == PS2PAD_NONE && V2Exits == 2 && NHist == V2InitAt,
        "alps v2: missing EA ACK after identification blocks v2 init");
    for (V2DrainMode = 1; V2DrainMode <= 2; V2DrainMode++) {
        r = DetectV2(0x6303C8, -1);
        chk(r == PS2PAD_ALPS && V2Drains == 2 && V2Drain == (V2DrainMode == 1 ? 0 : 4) &&
            V2DrainTime[0] == 100 && V2DrainTime[1] == 100,
            "alps v2: each pass-through drain has one 100 ms budget");
    }
    V2DrainMode = 0;

    r = DetectV2(0x33020A, -1);
    printf("ALPS v2 detection UMAX v1: %s\n", Pad.Info);
#if PS2_FAM_ALPS_V1
    chk(r == PS2PAD_ALPS && Pad.Ver == 1, "alps v2: v1 UMAX takes its own packets");
#else
    chk(r == PS2PAD_NONE && NHist == V2InitAt, "alps v2: v1 UMAX is left in relative mode");
#endif
    r = DetectV2(0x730014, -1);
    printf("ALPS v2 detection Latitude XT2 v6: %s\n", Pad.Info);
#if PS2_FAM_ALPS_V6
    chk(r == PS2PAD_ALPS && Pad.Ver == 6, "alps v2: v6 takes its own packets");
#else
    chk(r == PS2PAD_NONE && NHist == V2InitAt, "alps v2: v6 is left in relative mode");
#endif
    for (i = 0; i < initLen; i++) {
        r = DetectV2(0x6303C8, i);
        chk(r == PS2PAD_NONE && Pad.Proto == PS2PAD_NONE && NHist == V2InitAt + i + 1,
            "alps v2: missing init ACK stops setup and returns plain mouse fallback");
    }
    printf("ALPS v2 detection missing ACK: %s\n", Pad.Info);
    CfgAccel = 1;
}

/* Supply the negotiated state when testing packets independently of detection. */
static void PacketPad(UCHAR proto, UCHAR ver, LONG maxx, LONG maxy)
{
    memset(&Pad, 0, sizeof(Pad));
    Pad.Proto = proto;
    Pad.Ver = ver;
    Pad.Out = Out;
    Pad.PktSize = 6;
    Pad.MaxX = maxx;
    Pad.MaxY = maxy;
    PtpInitPad(&Pad.Ptp, 0, maxx, 0, maxy, 0, Out, NULL);
    Clear();
}

static int Contact(ULONG id, LONG x, LONG y)
{
    int i;
    for (i = 0; i < PTP_MAX_CONTACTS; i++) {
        const PTP_CONTACT *c = &Pad.Ptp.C[i];
        if (c->Used && c->Down && c->Id == id) return c->X == x && c->Y == y;
    }
    return 0;
}

static void TestSynPackets(void)
{
    static const UCHAR bad_first[6] = { 0xD0, 0, 60, 0xC0, 32, 0 };
    static const UCHAR bad_fourth[6] = { 0x90, 0, 60, 0x80, 32, 0 };

    Detect(M_SYN);
    Clear();
    Syn(4501, 5217, 60, 4, 1);
    chk(Contact(0, 4501, Pad.MaxY + Pad.MinY - 5217),
        "synaptics: primary contact preserves all 13 coordinate bits");
    chk(NClicks == 1 && Clicks[0] == 1, "synaptics: left physical button");
    Syn(4501, 5217, 60, 4, 2);
    chk(NClicks == 2 && Clicks[1] == 2, "synaptics: right physical button");
    Syn(4501, 5217, 60, 1, 0);
    chk(Pad.Ptp.PrevN == 3, "synaptics: W of one reports three fingers");

    Detect(M_SYN);
    Feed(bad_first, sizeof(bad_first));
    chk(!Pad.Packets && Pad.Resyncs > 0, "synaptics: reject wrong first-byte signature");
    Detect(M_SYN);
    Feed(bad_fourth, sizeof(bad_fourth));
    chk(!Pad.Packets && Pad.Resyncs > 0, "synaptics: reject wrong fourth-byte signature");
    Syn(4501, 5217, 60, 4, 0);
    chk(Pad.Packets == 1 && Contact(0, 4501, Pad.MaxY + Pad.MinY - 5217),
        "synaptics: resume decoding at the next valid packet");
}

/* Elantech absolute packet formats in Linux Documentation/input/devices/elantech.rst. */
static void TestElanPackets(void)
{
    static const UCHAR v2_pair[6] = { 0xB4, 0x34, 0x56, 0x32, 0x78, 0x9A };
    static const UCHAR v2_four[6] = { 0xC4, 3, 0x34, 0x82, 2, 0x56 };
    static const UCHAR v3_head[6] = { 0x84, 3, 0x34, 0x02, 2, 0x56 };
    static const UCHAR v3_tail[6] = { 0x8C, 6, 0x78, 0x0C, 4, 0x9A };
    static const UCHAR v4_motion[6] = { 0x30, 0xFD, 0xFC, 0x52, 2, 7 };

    PacketPad(PS2PAD_ELANTECH, 2, 2000, 2000);
    Pad.Fw = 0x020800;
    Feed(v2_pair, sizeof(v2_pair));
    chk(Pad.Ptp.PrevN == 2 && Contact(0, 1232, 632) && Contact(1, 1504, 360),
        "elantech: v2 two-contact packet yields both absolute positions");
    Feed(v2_four, sizeof(v2_four));
    chk(Pad.Ptp.PrevN == 4 && Contact(0, 820, 1402),
        "elantech: v2 fourth-finger bit extends the contact count");

    PacketPad(PS2PAD_ELANTECH, 3, 2000, 2000);
    Feed(v3_head, sizeof(v3_head));
    chk(!Pad.Packets, "elantech: v3 two-contact head waits for its tail");
    Feed(v3_tail, sizeof(v3_tail));
    chk(Pad.Packets == 1 && Pad.Ptp.PrevN == 2 &&
        Contact(0, 820, 1402) && Contact(1, 1656, 822),
        "elantech: v3 head and tail supply the two positions in one frame");

#if !defined(PS2_TRACE_H) || defined(PS2_TRACE_DECISIONS)
    Feed(v3_tail, sizeof(v3_tail));
    chk(Pad.Packets == 1, "D-PS-25 NT repeated tail does not reuse coordinates");
    Feed(v3_head, sizeof(v3_head));
    Pad.LastByteMs -= 41;
    Feed(v3_tail, sizeof(v3_tail));
    chk(Pad.Packets == 1, "D-PS-25 NT aged head does not survive a gap");
#endif

    Detect(M_ELAN);
    chk(Pad.XRes == 31 && Pad.YRes == 32 && Pad.CompanionAddress == 0x15,
        "D-PS-22 ELAN v4 physical resolution and companion address");
    ElanStatus(3, 0);
    chk(Pad.Ptp.PrevN == 0, "elantech: v4 status alone supplies no valid positions");
    ElanHead(0, 1000, 800, 0);
    ElanHead(1, 1500, 900, 0);
    chk(Contact(0, 1000, 800) && Contact(1, 1500, 900),
        "elantech: v4 heads map to the advertised contact IDs");
    Feed(v4_motion, sizeof(v4_motion));
    chk(Contact(0, 985, 820) && Contact(1, 1510, 865),
        "elantech: v4 weighted signed deltas move the primary and secondary contacts");
    ElanStatus(2, 0);
    chk(Pad.Ptp.PrevN == 1 && Contact(1, 1510, 865),
        "elantech: v4 status releases only the contact whose bit cleared");
#if !defined(PS2_TRACE_H) || defined(PS2_TRACE_DECISIONS)
    ElanStatus(31, 0);
    ElanHead(0, 1000, 800, 0);
    ElanHead(2, 1500, 800, 0);
    ElanHead(3, 2000, 800, 0);
    ElanHead(4, 2500, 800, 0);
    chk(Pad.Ptp.PrevN == 5 && Contact(4, 2500, 800),
        "D-PS-26 fifth ELAN contact reaches the NT engine");
#endif
}

/* ALPS v3 Pinnacle position/profile and v5 Dolphin position formats. */
static void TestAlpsProfiles(void)
{
    static const UCHAR v3_pos[6] = { 0x9F, 0x12, 0x16, 0, 0x63, 60 };
    static const UCHAR v3_map[6] = { 0xEF, 0x08, 0x11, 0, 0, 1 };
    static const UCHAR v5_pos[6] = { 0xC8, 0x12, 0x16, 0, 0x43, 60 };

    PacketPad(PS2PAD_ALPS, 3, 1400, 1000);
    Pad.Byte0 = Pad.Mask0 = 0x8F;
    Pad.XBits = 15;
    Pad.YBits = 11;
    Pad.SecondTouch = 0xFF;
    Feed(v3_pos, sizeof(v3_pos));
    chk(!Pad.Packets, "alps: v3 position flagged for a bitmap waits for it");
    Feed(v3_map, sizeof(v3_map));
    chk(Pad.Packets == 1 && Pad.Ptp.PrevN == 2 && Contact(0, 297, 355) && Contact(1, 500, 900),
        "alps: v3 profile puts the second contact at the opposite corner");

    PacketPad(PS2PAD_ALPS, 5, 896, 640);
    Pad.Byte0 = 0xC8;
    Pad.Mask0 = 0xD8;
    Feed(v5_pos, sizeof(v5_pos));
    chk(Pad.Ptp.PrevN == 1 && Contact(0, 402, 534),
        "alps: v5 position combines the low and high coordinate bits");
}

int main(void)
{
    int i, r;

    /* ---------------- Synaptics ---------------- */
    r = Detect(M_SYN);
    chk(r == PS2PAD_SYNAPTICS && Pad.Agm && Pad.Stick && Pad.SynMode == 0xC5, "synaptics: detected, AGM, pass-through, mode C5");
    Clear();
    for (i = 0; i < 10; i++) Syn(3000 + i * 40, 3000 - i * 20, 60, 4, 0);  /* right and up on the pad (y up) */
    Syn(3400, 2800, 0, 0, 0); Idle(300);
    chk(SumX > 0 && SumY > 0 && NClicks == 0, "synaptics: one finger moves right / down, no click");
    Clear();
    Syn(3000, 3000, 60, 4, 0); Syn(3000, 3000, 60, 4, 0); Syn(3000, 3000, 0, 4, 0); Idle(300);
    chk(NClicks == 2 && Clicks[0] == 1 && Clicks[1] == 0, "synaptics: tap = left click");
    Clear();
    for (i = 0; i < 12; i++) { SynAgm(3600, 3400 - i * 60); Syn(3000, 3400 - i * 60, 60, 0, 0); }
    Syn(3000, 2700, 0, 0, 0); Idle(300);
    chk(SumW < 0 && SumX == 0 && NClicks == 0, "synaptics: two fingers down the pad = negative wheel");
    Clear();
    Syn(3000, 3000, 60, 0, 0); Syn(3000, 3000, 60, 0, 0); Syn(3000, 3000, 0, 0, 0); Idle(200);
    chk(NClicks == 2 && Clicks[0] == 2, "synaptics: two finger tap = right click");
    Clear();
    SynStick(0, 5, -3); SynStick(0, 5, -3);
    chk(SumX == 10 && SumY == 6, "synaptics: trackpoint on the pass-through port moves (y down)");
    Clear();
    SynStick(4, 0, 0); for (i = 0; i < 6; i++) SynStick(4, 0, 10); SynStick(0, 0, 0);
    chk(SumW >= 4 && SumY == 0 && NClicks == 0, "synaptics: trackpoint middle button + up = wheel, no middle click");
    Clear();
    SynStick(4, 0, 0); SynStick(0, 0, 0);
    chk(NClicks == 2 && Clicks[0] == 4, "synaptics: trackpoint middle press alone = middle click");

    /* ---------------- Elantech v4 ---------------- */
    r = Detect(M_ELAN);
    chk(r == PS2PAD_ELANTECH && Pad.Ver == 4 && Pad.ClickPad && Pad.MaxX == 3000 && Pad.MaxY == 2000,
        "elantech: v4 button pad 3000 x 2000");
    Clear();
    ElanStatus(1, 0);
    for (i = 0; i < 10; i++) ElanHead(0, 1000 + i * 30, 800 + i * 15, 0);
    ElanStatus(0, 0); Idle(300);
    chk(SumX > 0 && SumY > 0 && SumX > SumY && NClicks == 0, "elantech: one finger moves");
    Clear();
    ElanStatus(3, 0);
    for (i = 0; i < 12; i++) { ElanHead(0, 1000, 600 + i * 40, 0); ElanHead(1, 1500, 600 + i * 40, 0); }
    ElanStatus(0, 0); Idle(300);
    chk(SumW < 0 && SumX == 0, "elantech: two fingers down the pad = negative wheel");
    Clear();
    ElanStatus(3, 0); ElanHead(0, 1000, 1000, 0); ElanHead(1, 1400, 1000, 0); ElanStatus(0, 0); Idle(200);
    chk(NClicks == 2 && Clicks[0] == 2, "elantech: two finger tap = right click");
    Clear();
    ElanStatus(1, 0); ElanHead(0, 2600, 1900, 0); Idle(250); ElanHead(0, 2600, 1900, 1); ElanHead(0, 2600, 1900, 0);
    ElanStatus(0, 0); Idle(200);
    chk(NClicks == 2 && Clicks[0] == 2, "elantech: click in the bottom right corner = right button");

    /* ---------------- ALPS v7 ---------------- */
    V7Stick = 1;
    r = Detect(M_ALPS);
    chk(r == PS2PAD_ALPS && Pad.Ver == 7 && !Pad.ClickPad && Pad.Stick && (Regs[0xC2C4 & 0x3FF] & 2) && Regs[0xC2C9 & 0x3FF] == 0x64,
        "alps: v7 found, absolute mode registers written");
    Clear();
    for (i = 0; i < 10; i++) Alps7(1, 1500 + i * 25, 900 + i * 10, 0, 0, 0);
    Alps7(0, 0, 0, 0, 0, 0); Idle(300);
    chk(SumX > 0 && SumY > 0 && NClicks == 0, "alps: one finger moves");
    Clear();
    Alps7(2, 1501, 1234, 2208, 1200, 0);
    chk(Pad.Ptp.PrevN == 2 && Contact(0, 1501, 1234) && Contact(1, 2208, 1200),
        "alps v7: TWO packet reports both coordinates");
    for (i = 0; i < 12; i++) Alps7(2, 1500, 1200 - i * 40, 2200, 1200 - i * 40, 0);
    Alps7(0, 0, 0, 0, 0, 0); Idle(300);
    chk(SumW > 0 && SumX == 0, "alps: two fingers up the pad = positive wheel");
    Clear();
    Alps7(1, 1500, 900, 0, 0, 0); Alps7(0, 0, 0, 0, 0, 0); Idle(300);
    chk(NClicks == 2 && Clicks[0] == 1, "alps: tap = left click");
    Clear();
    Alps7Stick();
    chk(SumX == -65 && SumY == -74 && SumW == 0 && NClicks == 2 &&
        Clicks[0] == 1 && Btn == 0 && Pad.Ptp.PrevN == 0,
        "alps v7: trackstick packet reports signed motion and its own left button");

    V7ClickPad = 1;
    V7Stick = 0;
    r = Detect(M_ALPS);
    chk(r == PS2PAD_ALPS && Pad.Ver == 7 && Pad.ClickPad && !Pad.Stick,
        "alps v7: clickpad detected from firmware report");
    Clear();
    Alps7(1, 3000, 1900, 0, 0, 0);
    Alps7(1, 3000, 1900, 0, 0, 1);
    Alps7(1, 3000, 1900, 0, 0, 0);
    Alps7(0, 0, 0, 0, 0, 0); Idle(300);
    chk(NClicks == 2 && Clicks[0] == 2 && Btn == 0 && SumX == 0 && SumY == 0,
        "alps v7: clickpad press at bottom right reports a right click");

    TestAlps2();

    /* ---------------- engine: edge scrolling of a pad without a finger count ---------------- */
    {
        PTP_TOUCH t;
        PtpInitPad(&Pad.Ptp, 0, 1000, 0, 800, PTP_PAD_ONEFINGER, Out, NULL);
        Clear();
        t.Id = 0; t.X = 980;
        for (i = 0; i < 12; i++) { t.Y = 100 + i * 30; Now += 12; PtpFrame(&Pad.Ptp, &t, 1, 0); }
        Now += 12; PtpFrame(&Pad.Ptp, &t, 0, 0);
        chk(SumW < 0 && SumX == 0 && SumY == 0, "engine: finger down the right edge = negative wheel");
        CfgEdge = 0;
        PtpInitPad(&Pad.Ptp, 0, 1000, 0, 800, PTP_PAD_ONEFINGER, Out, NULL);
        Clear();
        for (i = 0; i < 12; i++) { t.Y = 100 + i * 30; Now += 12; PtpFrame(&Pad.Ptp, &t, 1, 0); }
        chk(SumW == 0 && SumY > 0, "engine: TouchpadEdgeScroll=0: the edge moves the pointer");
    }
    TestSynPackets();
    TestElanPackets();
    TestAlpsProfiles();
    printf("RESULT tps2pad %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
