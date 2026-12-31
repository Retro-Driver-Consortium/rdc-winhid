/*
 * tptp.c - host test of the touch pad gesture engine (src/ptp.c) through its
 * contact interface (PtpInitPad / PtpFrame / PtpTick): taps, double taps,
 * tap and drag, pressing a ClickPad and dragging (with the pressing finger and
 * with a second finger), physical buttons held while moving, scrolling.
 *
 * Builds with the HID field reader under src/nt/test/hosttest.py.
 */
#include <limits.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include "ptp.c"

static ULONG Now = 1000;
static ULONG CfgScroll, CfgDragLock, CfgPinch;
static ULONG CfgTwoRight = 1, CfgCornerRight = 1;
static ULONG CfgTap = 1, CfgSpeed = 100, CfgAccel = 1;
static BOOLEAN KbdPath = TRUE;
static int PinchNotices;

OS_IRQL OsLock(void) { return 0; }
void OsUnlock(OS_IRQL Old) { (void)Old; }
void UsbLog(ULONG Level, const char *Fmt, ...)
{
    if (Level == 1 && strcmp(Fmt, "nt: no keyboard path; pinch zoom is off\n") == 0)
        PinchNotices++;
}
static int CtrlHeld, CtrlMakes, CtrlBreaks, BadCtrl;
static LONG ZoomWheel;
#ifdef RDC_WDM_PINCH
static BOOLEAN ChildPath;

static BOOLEAN ChildKey(void *Context, const USB_KEY_EVENT *Event)
{
    (void)Context;
    if (Event == NULL) return ChildPath;
    if (Event->MakeCode != 0x1d || Event->Flags != (CtrlHeld ? 1 : 0)) BadCtrl++;
    if (Event->Flags == 0) {
        if (!ChildPath) return FALSE;
        CtrlMakes++;
        CtrlHeld = TRUE;
    } else {
        CtrlBreaks++;
        CtrlHeld = FALSE;
    }
    return TRUE;
}

static void ChildWheel(void *Context, SHORT Detents)
{
    (void)Context;
    if (!CtrlHeld || !ChildPath) BadCtrl++;
    ZoomWheel += Detents;
}

BOOLEAN RdcAgentPinchRoute(const USB_KEY_EVENT *Event)
{
    (void)Event;
    return KbdPath;
}

void RdcAgentPinchZoom(SHORT Detents)
{
    if (!KbdPath) BadCtrl++;
    ZoomWheel += Detents;
}
#else
static BOOLEAN RejectMake;
static int DirectZoom, KeyAttempts;

BOOLEAN RdcLegacyPinchPath(void) { return KbdPath; }

BOOLEAN RdcLegacyPinchKey(BOOLEAN Down)
{
    if (Down) {
        KeyAttempts++;
        if (RejectMake || !KbdPath) return FALSE;
    }
    if (Down == CtrlHeld) BadCtrl++;
    if (Down) CtrlMakes++;
    else CtrlBreaks++;
    CtrlHeld = Down;
    return TRUE;
}

void RdcLegacyPinchWheel(SHORT Detents)
{
    if (!CtrlHeld) BadCtrl++;
    DirectZoom++;
    ZoomWheel += Detents;
}
#endif

ULONG RdcGetConfig(const char *N, ULONG D)
{
    if (strcmp(N, "TouchpadDragLock") == 0) return CfgDragLock;
    if (strcmp(N, "TouchpadPinch") == 0) return CfgPinch;
    if (strcmp(N, "TouchpadTwoFingerRight") == 0) return CfgTwoRight;
    if (strcmp(N, "TouchpadCornerRight") == 0) return CfgCornerRight;
    return OsGetConfig(N, D);
}

static int HasScrollConfig;
void UsbMemSet(void *D, int V, ULONG L) { memset(D, V, L); }
void UsbMemCpy(void *D, const void *S, ULONG L) { memcpy(D, S, L); }
ULONG OsTimeMs(void) { return Now; }
ULONG OsGetConfig(const char *N, ULONG D)
{
    if (HasScrollConfig && strcmp(N, "TouchpadScroll") == 0) return CfgScroll;
    if (strcmp(N, "TouchpadTap") == 0) return CfgTap;
    if (strcmp(N, "TouchpadSpeed") == 0) return CfgSpeed;
    if (strcmp(N, "TouchpadAccel") == 0) return CfgAccel;
    return D;
}
static int fails;
static void chk(int c, const char *what)
{
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}

/* events: buttons state changes and the motion while each button state lasted */
static LONG SumX, SumY, SumW, SumP, MovedHeld;
static UCHAR Btn, Seq[64];
static int NSeq;
#define TRAIL 200
static LONG Trail[TRAIL][4], Plain[TRAIL][4];   /* everything sent, for Reload */
static int NTrail;

static void Out(void *Ctx, UCHAR B, LONG Dx, LONG Dy, SHORT W, SHORT P)
{
    (void)Ctx;
    if (NTrail < TRAIL) {
        Trail[NTrail][0] = B;
        Trail[NTrail][1] = Dx;
        Trail[NTrail][2] = Dy;
        Trail[NTrail++][3] = W;
    }
    SumX += Dx; SumY += Dy; SumP += P;
    SumW += W;
    if ((B & 1) && (Dx || Dy)) MovedHeld += (Dx < 0 ? -Dx : Dx) + (Dy < 0 ? -Dy : Dy);
    if (B != Btn && NSeq < 64) Seq[NSeq++] = B;
    Btn = B;
}

void HidExtMouse(void *H, UCHAR B, LONG X, LONG Y, SHORT W, SHORT P)
{
    Out(H, B, X, Y, W, P);
}

static void Clear(void) { SumX = SumY = SumW = SumP = MovedHeld = 0; NSeq = 0; }

static PTP_STATE S;

/* one frame, 10 ms after the last one */
static void F(int n, LONG x0, LONG y0, LONG x1, LONG y1, UCHAR buttons)
{
    PTP_TOUCH t[2];
    t[0].Id = 1; t[0].X = x0; t[0].Y = y0;
    t[1].Id = 2; t[1].X = x1; t[1].Y = y1;
    Now += 10;
    PtpFrame(&S, t, (ULONG)n, buttons);
}

static void Idle(int ms)
{
    int i;
    for (i = 0; i < ms; i += 10) { Now += 10; PtpTick(&S, NULL); }
}

static int SeqIs(const char *want)          /* e.g. "1010": button states in order */
{
    int i, n = (int)strlen(want);
    if (n != NSeq) return 0;
    for (i = 0; i < n; i++) if (Seq[i] != (UCHAR)(want[i] - '0')) return 0;
    return 1;
}

static void Init(ULONG flags)
{
    PtpInitPad(&S, 0, 3000, 0, 2000, flags, Out, NULL);
    Btn = 0;
    CtrlHeld = CtrlMakes = CtrlBreaks = BadCtrl = 0;
    ZoomWheel = 0;
#ifndef RDC_WDM_PINCH
    DirectZoom = KeyAttempts = 0;
#endif
    Clear();
}

static void ScrollDown(int hasConfig, ULONG mode, int sign,
                       const char *edge, const char *twoFinger)
{
    int i;

    HasScrollConfig = hasConfig;
    CfgScroll = mode;
    Init(PTP_PAD_ONEFINGER);
    for (i = 0; i < 12; i++) F(1, 2900, 600 + i * 40, 0, 0, 0);
    chk(SumW * sign > 0 && SumX == 0 && SumY == 0, edge);

    Init(0);
    for (i = 0; i < 12; i++) F(2, 1000, 600 + i * 40, 1600, 600 + i * 40, 0);
    chk(SumW * sign > 0 && SumX == 0 && SumY == 0, twoFinger);
}

/* TouchpadTwoFingerRight and TouchpadCornerRight, each on and off */
static void RightClicks(void)
{
    static const char *const tap[] = { "two finger tap: left click when off", "two finger tap: right click when on" };
    static const char *const two[] = { "two fingers pressing: left when off", "two fingers pressing: right when on" };
    static const char *const corner[] = { "bottom right corner: left when off", "bottom right corner: right when on" };
    ULONG on;

    for (on = 0; on < 2; on++) {
        CfgTwoRight = on;
        CfgCornerRight = 1;
        Init(0);
        F(2, 1000, 1000, 1500, 1000, 0); F(2, 1000, 1000, 1500, 1000, 0); F(0, 0, 0, 0, 0, 0); Idle(400);
        chk(SeqIs(on ? "20" : "10"), tap[on]);
        if (!on) {
            Init(0);
            F(2, 1000, 1000, 1500, 1000, 0); F(0, 0, 0, 0, 0, 0); F(1, 1000, 1000, 0, 0, 0); Idle(100);
            chk(Btn == 0 && !S.Drag, "a touch right after a two finger left click drags nothing");
            F(0, 0, 0, 0, 0, 0); Idle(400);
            Init(0);
            F(2, 1000, 1000, 1500, 1000, 0); F(0, 0, 0, 0, 0, 0); F(1, 1000, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0);
            Idle(600);
            chk(SeqIs("1010"), "a tap right after a two finger left click is a click of its own");
            Init(0);
            F(1, 1000, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); F(2, 1000, 1000, 1500, 1000, 0); F(0, 0, 0, 0, 0, 0);
            Idle(600);
            chk(SeqIs("1010"), "a two finger left tap right after a tap is a click of its own");
            Init(0);
            S.TapDrag = 0;
            F(1, 1000, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); F(1, 1000, 1000, 0, 0, 0);
            F(2, 1000, 1000, 1500, 1000, 0); F(0, 0, 0, 0, 0, 0); Idle(600);
            chk(SeqIs("1010"), "its second finger late, with no tap and drag: still a click of its own");
        }
        Init(PTP_PAD_CLICKPAD);
        F(2, 1000, 1000, 1500, 1000, 0); F(2, 1000, 1000, 1500, 1000, 1); F(2, 1000, 1000, 1500, 1000, 0);
        F(0, 0, 0, 0, 0, 0); Idle(400);
        chk(SeqIs(on ? "20" : "10"), two[on]);
        CfgTwoRight = 1;
        CfgCornerRight = on;
        Init(PTP_PAD_CLICKPAD);
        F(1, 2500, 1900, 0, 0, 0); F(1, 2500, 1900, 0, 0, 1); F(1, 2500, 1900, 0, 0, 0); F(0, 0, 0, 0, 0, 0);
        Idle(400);
        chk(SeqIs(on ? "20" : "10"), corner[on]);
    }
    CfgTwoRight = CfgCornerRight = 1;
}

static void DragLock(void)
{
    LONG moved;

    CfgDragLock = 1;
    Init(0);
    F(1, 1000, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(60);
    F(1, 1000, 1000, 0, 0, 0); F(1, 1200, 1000, 0, 0, 0);
    F(0, 0, 0, 0, 0, 0); Idle(60);
    chk(Btn == 1 && SeqIs("1") && MovedHeld > 0, "drag lock holds after lift");

    moved = MovedHeld;
    F(1, 1400, 1000, 0, 0, 0); F(1, 1600, 1000, 0, 0, 0);
    F(0, 0, 0, 0, 0, 0); Idle(60);
    chk(Btn == 1 && SeqIs("1") && MovedHeld > moved, "drag lock resumes on contact");

    F(1, 1600, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(400);
    chk(Btn == 0 && SeqIs("10"), "drag lock next tap releases without a click");

    Init(0);
    F(1, 1000, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(60);
    F(1, 1000, 1000, 0, 0, 0); F(1, 1200, 1000, 0, 0, 0);
    F(0, 0, 0, 0, 0, 0);
    chk(Btn == 1, "drag lock starts the timeout with the button held");
    Idle(400);
    chk(Btn == 0 && SeqIs("10"), "drag lock expires after the tap interval");
    CfgDragLock = 0;
}

#ifndef RDC_WDM_PINCH
static void Pinch(void)
{
    int i;

    CfgPinch = 1;
    Init(0);
    F(2, 1000, 1000, 2000, 1000, 0);
    F(2,  925, 1000, 2075, 1000, 0);
    chk(ZoomWheel == 0 && CtrlMakes == 0, "pinch waits for the decision threshold");
    F(2,  850, 1000, 2150, 1000, 0);
    chk(ZoomWheel == 2 && SumW == 0 && CtrlMakes == 1 && CtrlBreaks == 1 &&
        !CtrlHeld && !BadCtrl, "pinch apart gives two Ctrl-wheel detents at 10 mm");
    F(2,  775, 1000, 2225, 1000, 0);
    chk(ZoomWheel == 3 && SumW == 0, "pinch advances one detent per 5 mm after selection");

    Init(0);
    F(2,  850, 1000, 2150, 1000, 0);
    F(2, 1000, 1000, 2000, 1000, 0);
    chk(ZoomWheel == -2 && SumW == 0 && CtrlMakes == 1 && CtrlBreaks == 1 &&
        !CtrlHeld && !BadCtrl, "pinch together gives two reverse Ctrl-wheel detents at 10 mm");

    Init(0);
    for (i = 0; i < 12; i++) F(2, 1000, 600 + i * 40, 1600, 600 + i * 40, 0);
    chk(SumW < 0 && CtrlMakes == 0, "pinch enabled: parallel fingers scroll");

    KbdPath = FALSE;
    Init(0);
    F(2, 1000, 1000, 2000, 1000, 0);
    F(2,  850, 1000, 2150, 1000, 0);
    chk(S.Pinch && ZoomWheel == 0 && SumW == 0 && CtrlMakes == 0,
        "pinch keeps its setting and scrolls while the keyboard route is absent");
    Init(0);
    for (i = 0; i < 12; i++) F(2, 1000, 600 + i * 40, 1600, 600 + i * 40, 0);
    chk(SumW < 0 && CtrlMakes == 0, "pinch off without a keyboard route still allows scrolling");
    chk(PinchNotices == 1, "pinch off without a keyboard route logs once at level 1");

    KbdPath = TRUE;
    Init(0);
    PtpInitPad(&S, 0, 0, 0, 0, 0, Out, NULL);
    chk(S.RangeX == 1 && S.RangeY == 1, "pinch clamps zero coordinate ranges");
    F(2, 0, 0, 0, 0, 0);
    F(2, 0, 0, 0, 1, 0);
    chk(ZoomWheel == 12 && CtrlMakes == 1 && CtrlBreaks == 1,
        "pinch calculates distance with zero reported coordinate ranges");

    CfgPinch = 0;
    Init(0);
    F(2, 1000, 1000, 2000, 1000, 0);
    F(2,  850, 1000, 2150, 1000, 0);
    chk(ZoomWheel == 0 && SumW == 0 && CtrlMakes == 0, "pinch disabled: separation does not zoom");
}

#endif

/* One byte of buttons, then three groups of tip, X and Y. */
static void ReportInit(LONG MinX, LONG MaxX, LONG MinY, LONG MaxY)
{
    HID_PTP_LAYOUT layout;
    int i;

    memset(&layout, 0, sizeof(layout));
    layout.NFingers = 3;
    layout.Button.Valid = 1;
    layout.Button.Size = 1;
    for (i = 0; i < 3; i++) {
        HID_PTP_FINGER *f = &layout.F[i];
        f->Tip.Valid = f->X.Valid = f->Y.Valid = 1;
        f->Tip.Offset = (USHORT)(8 + i * 72);
        f->Tip.Size = 1;
        f->X.Offset = f->Tip.Offset + 8;
        f->Y.Offset = f->X.Offset + 32;
        f->X.Size = f->Y.Size = 32;
        f->X.Signed = f->Y.Signed = 1;
        f->X.Min = MinX; f->X.Max = MaxX;
        f->Y.Min = MinY; f->Y.Max = MaxY;
    }
    PtpInit(&S, &layout);
    Btn = 0;
    CtrlHeld = CtrlMakes = CtrlBreaks = BadCtrl = 0;
    ZoomWheel = 0;
#ifndef RDC_WDM_PINCH
    DirectZoom = KeyAttempts = 0;
#endif
    Clear();
}

static void PutLong(UCHAR *Out, LONG Value)
{
    ULONG v = (ULONG)Value;
    int i;

    for (i = 0; i < 4; i++, v >>= 8) Out[i] = (UCHAR)v;
}

static void Report(int N, LONG X0, LONG Y0, LONG X1, LONG Y1, LONG X2, LONG Y2, UCHAR Buttons)
{
    UCHAR report[28] = {0};

    report[0] = Buttons;
    report[1] = (UCHAR)(N >= 1);
    report[10] = (UCHAR)(N >= 2);
    report[19] = (UCHAR)(N >= 3);
    PutLong(report + 2, X0); PutLong(report + 6, Y0);
    PutLong(report + 11, X1); PutLong(report + 15, Y1);
    PutLong(report + 20, X2); PutLong(report + 24, Y2);
    Now += 10;
    PtpReport(&S, report, sizeof(report), NULL);
}

/* A pad without a Pad Type that reports a second button but no third has two switches of its
   own: its first is the left one wherever a finger rests. Every other pad, and a press of three
   fingers, is read as ever. "extra" holds the second button in bit 0 and the third in bit 1. */
static void SeparateSwitches(void)
{
    static const struct { int extra, typed, n; LONG x0, y0, x1, y1, x2, y2; const char *seq, *what; } at[] = {
        { 1, 0, 1, 2700, 1900, 0, 0, 0, 0, "10", "switches: a finger resting bottom right, the left one is left" },
        { 1, 0, 2, 2700, 1900, 800, 600, 0, 0, "10", "switches: resting bottom right beside a pointing finger" },
        { 1, 0, 2, 1000, 600, 1600, 600, 0, 0, "20", "switches: two fingers on the pad give the right button" },
        { 1, 0, 1, 800, 600, 0, 0, 0, 0, "10", "switches: one finger high" },
        { 1, 0, 3, 600, 600, 1200, 600, 1800, 600, "40", "switches: three fingers give the middle button" },
        { 1, 0, 3, 600, 600, 1200, 600, 2700, 1900, "20", "switches: three fingers, one bottom right: as ever" },
        { 1, 1, 1, 2700, 1900, 0, 0, 0, 0, "20", "switches: a pad that has a Pad Type keeps its corner" },
        { 3, 0, 1, 2700, 1900, 0, 0, 0, 0, "20", "switches: a ClickPad with two buttons beside it keeps its corner" },
        { 2, 0, 1, 2700, 1900, 0, 0, 0, 0, "20", "switches: a third button alone changes nothing" },
        { 0, 0, 1, 2700, 1900, 0, 0, 0, 0, "20", "switches: a ClickPad without them keeps its corner" },
    };
    int i;

    for (i = 0; i < (int)(sizeof(at) / sizeof(at[0])); i++) {
        ReportInit(0, 3000, 0, 2000);
        S.Flags |= PTP_PAD_CLICKPAD;
        S.Typed = (UCHAR)at[i].typed;
        S.ExtraButtons[0].Valid = (UCHAR)(at[i].extra & 1);
        S.ExtraButtons[1].Valid = (UCHAR)(at[i].extra >> 1);
        S.Out = Out;
        Report(at[i].n, at[i].x0, at[i].y0, at[i].x1, at[i].y1, at[i].x2, at[i].y2, 0);
        Report(at[i].n, at[i].x0, at[i].y0, at[i].x1, at[i].y1, at[i].x2, at[i].y2, 1);
        Report(at[i].n, at[i].x0, at[i].y0, at[i].x1, at[i].y1, at[i].x2, at[i].y2, 0);
        chk(SeqIs(at[i].seq), at[i].what);
    }
}

static void ReportBounds(void)
{
    ReportInit(-5, 8, 2, 11);
    Report(1, LONG_MAX, LONG_MIN, 0, 0, 0, 0, 0);
    chk(S.C[0].X == 8 && S.C[0].Y == 2, "arithmetic: HID reports clamp to small bounds");
    ReportInit(-5, 8, 2, 11);
    Report(1, LONG_MIN, LONG_MAX, 0, 0, 0, 0, 0);
    chk(S.C[0].X == -5 && S.C[0].Y == 11, "arithmetic: HID clamps the other endpoints");

    ReportInit(LONG_MAX, LONG_MIN + 1, 0, 0);
    Report(1, LONG_MIN, LONG_MAX, 0, 0, 0, 0, 0);
    chk(S.RangeX == 1 && S.RangeY == 1, "arithmetic: reversed and zero ranges use one");
    chk(S.C[0].X == LONG_MIN && S.C[0].Y == LONG_MAX, "arithmetic: unusable bounds leave reports alone");

    ReportInit(LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX);
    Report(1, LONG_MIN, LONG_MAX, 0, 0, 0, 0, 0);
    chk(S.RangeX >= 65535 && S.RangeY >= 65535, "arithmetic: extreme HID ranges stay wide");
    chk(S.C[0].X == LONG_MIN && S.C[0].Y == LONG_MAX, "arithmetic: extreme HID endpoints survive");
}

static void ReportPinch(void)
{
    CfgPinch = 1;
    KbdPath = TRUE;
    ReportInit(0, 3000, 0, 2000);
    Report(2, 1000, 600, 2000, 600, 0, 0, 0);
    KbdPath = FALSE;
    Report(2, 1000, 600, 2000, 600, 0, 0, 0);
    KbdPath = TRUE;
    Report(2, 1000, 600, 2000, 600, 0, 0, 0);
    chk(!ZoomWheel && !SumW && !SumP && !BadCtrl,
        "pinch stationary across route loss and return emits no detents");
    Report(2, 850, 600, 2150, 600, 0, 0, 0);
    chk(!ZoomWheel && S.PinchMode == 1, "pinch cannot resume after its route returns");

    KbdPath = FALSE;
    ReportInit(0, 3000, 0, 2000);
    Report(2, 1000, 600, 2000, 600, 0, 0, 0);
    KbdPath = TRUE;
    Report(2, 1000, 800, 2000, 800, 0, 0, 0);
    chk(!ZoomWheel && !SumW && !SumP, "pinch route arrival frame emits no detents");
    Report(2, 850, 900, 2150, 900, 0, 0, 0);
    chk(!ZoomWheel && SumW == -1, "pinch starting without a route scrolls after route arrival");
    Report(0, 0, 0, 0, 0, 0, 0, 0);
    Report(2, 1000, 600, 2000, 600, 0, 0, 0);
    Report(2, 850, 600, 2150, 600, 0, 0, 0);
    chk(ZoomWheel == 2, "pinch can zoom on a new gesture after lift");
    Report(2, 830, 600, 2170, 600, 0, 0, 0);
    chk(ZoomWheel == 2 && S.AccZ == 13, "pinch keeps a fractional detent before route loss");
    Clear();
    KbdPath = FALSE;
    Report(2, 830, 800, 2170, 800, 0, 0, 0);
    chk(ZoomWheel == 2 && !SumW && !SumP && !S.AccX && !S.AccY && !S.AccZ &&
        !S.PinchSum && !S.ScrollSum && S.PrevDist == 446 && !S.TapPossible && !CtrlHeld,
        "pinch loss during zoom clears the sums without emitting a detent");
    Report(2, 830, 900, 2170, 900, 0, 0, 0);
    chk(ZoomWheel == 2 && SumW == -1 && !S.TapPossible, "pinch loss during zoom switches to scrolling");
    KbdPath = TRUE;
    Report(2, 700, 1000, 2300, 1000, 0, 0, 0);
    chk(ZoomWheel == 2 && SumW == -1 && !S.TapPossible, "pinch route return keeps scrolling after zoom");
    Report(0, 0, 0, 0, 0, 0, 0, 0);
    chk(!NSeq, "pinch after route loss cannot end in a tap");

#ifdef RDC_WDM_PINCH
    ReportInit(0, 3000, 0, 2000);
    S.PinchKey = ChildKey;
    S.PinchWheel = ChildWheel;
    Report(2, 1000, 600, 2000, 600, 0, 0, 0);
    ChildPath = TRUE;
    Report(2, 850, 600, 2150, 600, 0, 0, 0);
    chk(ZoomWheel == 2 && !CtrlMakes && !BadCtrl, "pinch stays on the agent when a child appears");
    Report(0, 0, 0, 0, 0, 0, 0, 0);
    Report(2, 1000, 600, 2000, 600, 0, 0, 0);
    Report(2, 850, 600, 2150, 600, 0, 0, 0);
    chk(ZoomWheel == 4 && CtrlMakes == 1 && CtrlHeld && !BadCtrl, "pinch new gesture prefers the child");
    ChildPath = FALSE;
    Report(2, 775, 600, 2225, 600, 0, 0, 0);
    chk(ZoomWheel == 4 && !SumW && !SumP && CtrlBreaks == 1 && !CtrlHeld && !BadCtrl,
        "pinch lost child releases Ctrl even with an agent ready");
#else
    ReportInit(0, 3000, 0, 2000);
    RejectMake = TRUE;
    Report(2, 1000, 600, 2000, 600, 0, 0, 0);
    Report(2, 850, 600, 2150, 600, 0, 0, 0);
    chk(KeyAttempts == 1 && !ZoomWheel && !SumW && !CtrlBreaks && !BadCtrl,
        "pinch declined Ctrl make suppresses wheel and break");
    RejectMake = FALSE;
    Report(2, 775, 600, 2225, 600, 0, 0, 0);
    chk(ZoomWheel == 1 && DirectZoom == 1 && !SumW && CtrlMakes == 1 && CtrlBreaks == 1 &&
        !CtrlHeld && !BadCtrl, "pinch sends a direct class detent between make and break");
#endif
    CfgPinch = 0;
}

static LONG OldDistance(LONG X, LONG Y, LONG RangeX, LONG RangeY)
{
    if (X < 0) X = -X;
    if (Y < 0) Y = -Y;
    return X * 1000 / RangeX + Y * 600 / RangeY;
}

static SHORT OldDetents(LONG *Acc, LONG D, LONG Step)
{
    SHORT n = 0;

    *Acc += D;
    while (*Acc >= Step) { n++; *Acc -= Step; }
    while (*Acc <= -Step) { n--; *Acc += Step; }
    return n;
}

static void OrdinaryArithmetic(void)
{
    static const LONG distances[][4] = {
        {0, 0, 1, 1}, {65535, -65535, 1, 1},
        {-131070, 131070, 1, 1}, {65535, -65535, 65535, 65535},
        {-17, 53, 31, 47}, {3025, -1240, 3000, 2000},
        {-32768, 32767, 65535, 65534}, {913, 0, 65535, 1}
    };
    static const LONG detents[][3] = {
        {0, 0, 1}, {0, 273, 1}, {0, -273, 1},
        {19, -20, 20}, {-19, 20, 20}, {-19, 60, 20}, {19, -60, 20},
        {49, 207, 50}, {-49, -207, 50}, {300, 128, 30}, {-300, 128, 30},
        {65534, 65535, 65535}, {-65534, -65535, 65535}
    };
    unsigned int i;

    for (i = 0; i < sizeof(distances) / sizeof(distances[0]); i++) {
        const LONG *v = distances[i];
        PtpInitPad(&S, 0, v[2], 0, v[3], 0, Out, NULL);
        chk(Distance(&S, v[0], v[1], 0, 0) == OldDistance(v[0], v[1], v[2], v[3]),
            "arithmetic: distance matches the original formula");
    }
    for (i = 0; i < sizeof(detents) / sizeof(detents[0]); i++) {
        const LONG *v = detents[i];
        LONG acc = v[0], old = acc;
        SHORT n = Detents(&acc, v[1], 0, v[2]);
        SHORT expected = OldDetents(&old, v[1], v[2]);
        chk(n == expected && acc == old, "arithmetic: detents match the original loops");
    }
}

static void OldPointer(LONG *X, LONG *Y, LONG *RemX, LONG *RemY, LONG Range)
{
    LONG ax = *X * 1600 * (LONG)CfgSpeed / 100;
    LONG ay = *Y * 1600 * (LONG)CfgSpeed / 100;

    if (CfgAccel) {
        LONG v = ((ax < 0 ? -ax : ax) + (ay < 0 ? -ay : ay)) / Range;
        LONG g = v < 3 ? 70 + v * 10 : 100 + (v - 3) * 4;
        if (g > 220) g = 220;
        ax = ax / 10 * g / 10;
        ay = ay / 10 * g / 10;
    }
    ax += *RemX; ay += *RemY;
    *X = ax / Range; *Y = ay / Range;
    *RemX = ax - *X * Range; *RemY = ay - *Y * Range;
}

static void ReportPointer(void)
{
    static const LONG steps[][2] = {
        {0, 0}, {1, -1}, {3, 1}, {-2, -3}, {1, 0}, {3, -4}, {-8, 6},
        {-17, 39}, {200, -300}, {-400, 700}, {900, -850}, {-600, 100}
    };
    static const ULONG speeds[] = {11, 100, 333, 1000};
    unsigned int i, j;

    CfgTap = 0;
    for (CfgAccel = 0; CfgAccel < 2; CfgAccel++) {
        for (j = 0; j < sizeof(speeds) / sizeof(speeds[0]); j++) {
            LONG x = 1500, y = 1000, rx = 0, ry = 0;
            int same = 1;

            CfgSpeed = speeds[j];
            ReportInit(0, 3001, 0, 2000);
            Report(1, x, y, 0, 0, 0, 0, 0);
            for (i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
                LONG dx = steps[i][0], dy = steps[i][1];
                x += dx; y += dy;
                Clear();
                Report(1, x, y, 0, 0, 0, 0, 0);
                OldPointer(&dx, &dy, &rx, &ry, 3001);
                if (SumX != dx || SumY != dy || S.RemX != rx || S.RemY != ry) same = 0;
            }
            chk(same, "arithmetic: pointer and signed remainders match the old formula");
        }
    }

    CfgAccel = 0;
    CfgSpeed = 100;
    ReportInit(0, 20000, 0, 20000);
    Report(1, 0, 20000, 0, 0, 0, 0, 0);
    Report(1, 20000, 0, 0, 0, 0, 0, 0);
    chk(SumX == 1600 && SumY == -1600, "arithmetic: 20000 unit HID step at default speed");

    CfgSpeed = 1000;
    ReportInit(0, 65535, 0, 65535);
    Report(1, 0, 65535, 0, 0, 0, 0, 0);
    Report(1, 65535, 0, 0, 0, 0, 0, 0);
    chk(SumX == 16000 && SumY == -16000, "arithmetic: full 16-bit HID steps at speed 1000");

    ReportInit(0, LONG_MAX, 0, LONG_MAX);
    Report(1, 0, 0, 0, 0, 0, 0, 0);
    Report(1, 100000, 0, 0, 0, 0, 0, 0);
    Report(1, 200000, 0, 0, 0, 0, 0, 0);
    chk(SumX == 1 && S.RemX == 1052516353L, "arithmetic: same-sign pointer remainder carries across LONG_MAX");
    Report(1, 55000, 0, 0, 0, 0, 0, 0);
    chk(SumX == 1 && S.RemX == -1267483647L, "arithmetic: opposite pointer remainder borrows before emission");

    CfgAccel = 1;
    ReportInit(0, 65535, 0, 65535);
    Report(1, 65535, 0, 0, 0, 0, 0, 0);
    Report(1, 0, 65535, 0, 0, 0, 0, 0);
    chk(SumX == -32767 && SumY == 32767, "arithmetic: accelerated full HID steps cap at 32767");
    Clear();
    Report(1, 0, 65535, 0, 0, 0, 0, 0);
    chk(!SumX && !SumY, "arithmetic: excess pointer motion does not replay");

    ReportInit(0, 0, 0, 0);
    Report(1, LONG_MAX, LONG_MIN, 0, 0, 0, 0, 0);
    Report(1, LONG_MIN, LONG_MAX, 0, 0, 0, 0, 0);
    chk(SumX == -32767 && SumY == 32767, "arithmetic: unusable HID bounds saturate pointer motion");

    ReportInit(LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX);
    Report(1, LONG_MIN, LONG_MAX, 0, 0, 0, 0, 0);
    Report(1, LONG_MAX, LONG_MIN, 0, 0, 0, 0, 0);
    chk(SumX == 32767 && SumY == -32767,
        "arithmetic: full signed HID steps preserve direction and saturate");
    CfgTap = CfgAccel = 1;
    CfgSpeed = 100;
}

static void ReportGestures(void)
{
    ReportInit(LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX);
    Report(2, LONG_MIN, LONG_MIN, LONG_MAX, LONG_MAX, 0, 0, 0);
    Report(2, LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN, 0, 0, 0);
    chk(S.TapMove == LONG_MAX, "arithmetic: far contacts saturate tap travel");
    Report(0, 0, 0, 0, 0, 0, 0, 0);
    chk(!NSeq, "arithmetic: stationary centre with far contact travel cannot tap");

    CfgDragLock = 1;
    ReportInit(LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX);
    Report(1, LONG_MIN, LONG_MIN, 0, 0, 0, 0, 0);
    Report(0, 0, 0, 0, 0, 0, 0, 0);
    Report(1, LONG_MIN, LONG_MIN, 0, 0, 0, 0, 0);
    Report(1, LONG_MAX, LONG_MAX, 0, 0, 0, 0, 0);
    Report(0, 0, 0, 0, 0, 0, 0, 0);
    chk(Btn == 1 && SeqIs("1") && S.DragMoved && MovedHeld > 0,
        "arithmetic: far contact travel starts drag lock");
    CfgDragLock = 0;

    ReportInit(LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX);
    S.Flags = PTP_PAD_CLICKPAD;
    Report(1, LONG_MIN, LONG_MAX, 0, 0, 0, 0, 1);
    Report(1, LONG_MAX, LONG_MAX, 0, 0, 0, 0, 1);
    chk(Btn == 1 && S.ClickMoved && SumX > 0, "arithmetic: far ClickPad motion starts pressed drag");

    ReportInit(LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX);
    Report(3, LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX, LONG_MAX, LONG_MAX, 0);
    chk(S.SwX0 == -715827883L && S.SwY0 == LONG_MAX, "arithmetic: swipe centre includes three full-width contacts");
    Report(3, LONG_MAX, LONG_MAX, LONG_MAX, LONG_MAX, LONG_MAX, LONG_MAX, 0);
    chk(SeqIs("8"), "arithmetic: far horizontal swipe triggers back");
    ReportInit(LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX);
    Report(3, LONG_MIN, LONG_MIN, LONG_MIN, LONG_MIN, LONG_MIN, LONG_MIN, 0);
    Report(3, LONG_MAX, LONG_MAX, LONG_MAX, LONG_MAX, LONG_MAX, LONG_MAX, 0);
    chk(!NSeq && !S.SwDone, "arithmetic: far diagonal motion does not swipe");

    ReportInit(-10, 10, -10, 10);
    Report(3, 3, -3, 3, -3, -1, 1, 0);
    chk(S.SwX0 == 1 && S.SwY0 == -1, "arithmetic: mixed swipe centre rounds toward zero");
}

static void ExtremeFrames(void)
{
    int i, bounded = 1;
    LONG before;

    CfgScroll = 2;
    CfgPinch = 1;
    Init(0);
    PtpInitPad(&S, LONG_MIN, LONG_MAX, LONG_MIN, LONG_MAX, 0, Out, NULL);
    F(2, LONG_MIN, LONG_MIN, LONG_MIN, LONG_MIN, 0);
    chk(S.PrevCx == LONG_MIN && S.PrevCy == LONG_MIN, "arithmetic: extreme negative centroid");
    F(2, LONG_MIN, LONG_MIN, LONG_MAX, LONG_MAX, 0);
    chk(S.PrevCx == 0 && S.PrevCy == 0, "arithmetic: centroid rounds toward zero");
    chk(S.PrevDist == 1600, "arithmetic: separation uses the full declared range");
    chk(Distance(&S, LONG_MIN, 0, 0, LONG_MIN) == 800,
        "arithmetic: large fractional distances use the full divisor");
    chk(Distance(&S, LONG_MIN, LONG_MIN, LONG_MAX, LONG_MAX - 1) == 1599,
        "arithmetic: distance scales each axis before adding");

    Init(0);
    PtpInitPad(&S, 0, 0, 0, 0, 0, Out, NULL);
    F(2, 0, 0, 0, 0, 0);
    for (i = 0; i < 4096; i++) {
        before = ZoomWheel;
        if (i & 1) {
            S.TapX0 = S.TapY0 = 0;
            F(2, 0, 0, 0, 0, 0);
        } else {
            S.TapX0 = LONG_MIN; S.TapY0 = LONG_MAX;
            F(2, LONG_MIN, LONG_MAX, LONG_MAX, LONG_MIN, 0);
        }
        if (ZoomWheel - before != ((i & 1) ? -273 : 273)) bounded = 0;
    }
    chk(bounded && !ZoomWheel && !SumW, "arithmetic: successive extreme pinch frames stay bounded");
    before = ZoomWheel;
    F(2, 0, 0, 0, 0, 0);
    chk(ZoomWheel == before, "arithmetic: excess pinch detents never replay");

    Init(0);
    PtpInitPad(&S, 0, 1000, 0, 0, 0, Out, NULL);
    F(2, 0, 0, 0, 0, 0);
    F(2, 0, 0, 2, 0, 0);
    chk(S.ScrollSum == 1 && S.PinchSum == 2 && !S.PinchMode,
        "arithmetic: small motion stays in the decision phase");
    F(2, 0, 0, 2, LONG_MAX, 0);
    chk(S.ScrollSum == 268435456L && S.PinchSum == 268435456L && S.PinchMode == 1,
        "arithmetic: distance and scroll score saturate");

    CfgPinch = 0;
    Init(0);
    PtpInitPad(&S, 0, 0, 0, 0, 0, Out, NULL);
    F(2, 0, 0, LONG_MAX, LONG_MAX, 0);
    F(2, 0, 0, LONG_MIN, LONG_MIN, 0);
    chk(SumW == 273 && SumP == -273 && S.AccX == 0 && S.AccY == 0,
        "arithmetic: full-width wheel and pan jumps are bounded");
    F(2, 0, 0, LONG_MAX, LONG_MAX, 0);
    chk(SumW == 0 && SumP == 0 && S.AccX == 0 && S.AccY == 0,
        "arithmetic: reverse wheel and pan jumps are bounded");

    Init(PTP_PAD_ONEFINGER);
    PtpInitPad(&S, 0, 10, LONG_MIN, LONG_MAX, PTP_PAD_ONEFINGER, Out, NULL);
    F(1, 10, LONG_MIN, 0, 0, 0);
    /* Put the tap origin at the destination so this exercises only the scroll jump. */
    S.TapY0 = LONG_MAX;
    F(1, 10, LONG_MAX, 0, 0, 0);
    chk(SumW == -24 && S.AccY == -15, "arithmetic: edge jump uses the full range and step");
}

static void ExtremeDetents(void)
{
    LONG acc = 47;
    SHORT n;

    n = Detents(&acc, LONG_MAX, 0, 50);
    chk(n == 273 && acc == 44, "arithmetic: positive detent overflow keeps the remainder");
    acc = -49;
    n = Detents(&acc, LONG_MIN, 0, 50);
    chk(n == -273 && acc == -47, "arithmetic: negative detent overflow keeps the remainder");
    n = Detents(&acc, 0, 0, 50);
    chk(n == 0 && acc == -47, "arithmetic: discarded detents do not replay");

    acc = LONG_MIN;
    n = Detents(&acc, LONG_MAX, LONG_MIN, 50);
    chk(n == 273 && acc == 47, "arithmetic: opposite motion cancels before division");
    acc = LONG_MAX;
    n = Detents(&acc, LONG_MAX, LONG_MIN, 50);
    chk(n == 273 && acc == 42, "arithmetic: same-sign motion exceeds unsigned 32 bits");
    chk(Accumulate(50, LONG_MAX, LONG_MIN) == LONG_MAX &&
        Accumulate(-50, LONG_MIN, LONG_MAX) == LONG_MIN &&
        Accumulate(LONG_MIN, LONG_MAX, LONG_MIN) == LONG_MAX,
        "arithmetic: pending scroll motion saturates without losing cancellation");
}

static void DetentTime(void)
{
    int i, bounded = 1;
    clock_t start = clock();

    for (i = 0; i < 16; i++) {
        LONG acc = 0;
        SHORT n = Detents(&acc, 100000003, 0, 1);
        if (n != 273 || acc != 0) bounded = 0;
    }
    chk(bounded, "arithmetic: large detent counts cap at 273");
    chk(clock() - start < CLOCKS_PER_SEC / 2, "arithmetic: large detents take bounded time");
}

/* Record 0048, section 5: settings changed in the middle of a touch: what is
   sent up to its end is what it would have been, and the next one has them. */
static void Reload(void)
{
    static const char *const names[] = { "a tap", "a drag", "a scroll", "a pinch", "a held button", "a tap's click" };
    int kind, run, i, n = 0, zoom = 0;
    BOOLEAN path = (BOOLEAN)KbdPath;
    char what[80];

    for (kind = 0; kind < 6; kind++) {
        for (run = 0; run < 2; run++) {
            CfgTap = 1;
            CfgSpeed = 100;
            CfgAccel = 0;
            CfgPinch = kind == 3;
            KbdPath = TRUE;
            RdcSetSerial += 2;
            Init(kind == 4 ? PTP_PAD_CLICKPAD : 0);
            Clear();
            NTrail = 0;
            ZoomWheel = 0;
            memset(Trail, 0, sizeof(Trail));
#define CHANGE if (run) (CfgTap = 0, CfgSpeed = 400, CfgPinch = 0, CfgAccel = 1, RdcSetSerial += 2)
            if (kind == 0) {
                F(1, 1500, 1000, 0, 0, 0);
                CHANGE;
                F(1, 1500, 1000, 0, 0, 0);
                F(0, 0, 0, 0, 0, 0);
            } else if (kind == 1) {
                F(1, 1500, 1000, 0, 0, 0);
                F(0, 0, 0, 0, 0, 0);
                F(1, 1500, 1000, 0, 0, 0);
                for (i = 1; i < 30; i++) {
                    if (i == 15) CHANGE;
                    F(1, 1500 + 20 * i, 1000 + 9 * i, 0, 0, 0);
                }
                F(0, 0, 0, 0, 0, 0);
            } else if (kind == 2 || kind == 3) {
                for (i = 0; i < 40; i++) {
                    if (i == 20) CHANGE;
                    if (kind == 2) F(2, 1000, 500 + 20 * i, 1600, 500 + 20 * i, 0);
                    else F(2, 1400 - 20 * i, 1000, 1600 + 20 * i, 1000, 0);
                }
                F(0, 0, 0, 0, 0, 0);
            } else if (kind == 4) {
                F(1, 1000, 500, 0, 0, 1);
                for (i = 1; i < 30; i++) {
                    if (i == 15) CHANGE;
                    F(1, 1000 + 25 * i, 500 + 7 * i, 0, 0, 1);
                }
                F(1, 1725, 703, 0, 0, 0);
                F(0, 0, 0, 0, 0, 0);
            } else {
                F(1, 1500, 1000, 0, 0, 0);
                F(0, 0, 0, 0, 0, 0);
                CHANGE;
                /* within the click: it is a drag still */
                F(1, 1500, 1000, 0, 0, 0);
                for (i = 1; i < 10; i++) F(1, 1500 + 30 * i, 1000, 0, 0, 0);
                F(0, 0, 0, 0, 0, 0);
            }
            Idle(600);
            if (!run) {
                memcpy(Plain, Trail, sizeof(Trail));
                n = NTrail;
                zoom = ZoomWheel;
            } else {
                sprintf(what, "reload in %s changes nothing of it", names[kind]);
                chk((n > 0 || kind == 3) && NTrail == n && !memcmp(Plain, Trail, sizeof(Trail)) && ZoomWheel == zoom &&
                    (kind != 3 || zoom), what);
                Clear();
                F(1, 1000, 1000, 0, 0, 0);
                sprintf(what, "reload after %s: the next touch has the new settings", names[kind]);
                chk(S.Speed == 400 && S.Tap == 0 && S.Accel == 1 && S.Pinch == 0, what);
                F(0, 0, 0, 0, 0, 0);
                Idle(600);
                sprintf(what, "reload after %s: and no tap any more", names[kind]);
                chk(NSeq == 0 && Btn == 0, what);
            }
        }
    }
    CfgTap = CfgAccel = 1;
    CfgSpeed = 100;
    KbdPath = path;
    /* the first frame behind a change presses the pad's corner */
    Init(PTP_PAD_CLICKPAD);
    F(1, 1000, 500, 0, 0, 0);
    F(0, 0, 0, 0, 0, 0);
    Idle(600);
    CfgCornerRight = 0;
    RdcSetSerial += 2;
    F(1, 2900, 1950, 0, 0, 1);
    chk(Btn == 1, "reload before a press: the press has the new settings");
    F(0, 0, 0, 0, 0, 0);
    Idle(600);
    CfgCornerRight = 1;
    RdcSetSerial += 2;
}

int main(int argc, char **argv)
{
    int i;

    if (argc == 2 && strcmp(argv[1], "time") == 0) {
        DetentTime();
        printf("RESULT tptp %s\n", fails ? "FAIL" : "PASS");
        return fails != 0;
    }

    /* ---- tapping (a pad with buttons) ---- */
    Init(0);
    F(1, 1500, 1000, 0, 0, 0); F(1, 1500, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(400);
    chk(SeqIs("10"), "tap = one left click (down, up)");

    Clear();
    F(1, 1500, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(60);
    F(1, 1500, 1000, 0, 0, 0); F(1, 1508, 1004, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(400);
    chk(SeqIs("1010"), "double tap = two left clicks");
    chk(SumX == 0 && SumY == 0, "double tap with second-touch motion does not move the pointer");

    Clear();
    F(1, 1000, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(80);
    for (i = 0; i < 30; i++) F(1, 1000 + i * 20, 1000 + i * 5, 0, 0, 0);
    chk(Btn == 1 && MovedHeld > 0, "tap and drag: the left button stays down while the finger moves");
    F(0, 0, 0, 0, 0, 0); Idle(400);
    chk(Btn == 0 && SeqIs("10"), "tap and drag: the button goes up when the finger leaves the pad");

    Clear();
    F(1, 1000, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(400);
    for (i = 0; i < 20; i++) F(1, 1000 + i * 20, 1000, 0, 0, 0);
    F(0, 0, 0, 0, 0, 0); Idle(100);
    chk(SeqIs("10") && MovedHeld == 0 && SumX > 0, "a touch after the tap time is a plain move, not a drag");

    Clear();
    F(1, 1000, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(60);
    for (i = 0; i < 12; i++) F(2, 1000, 600 + i * 40, 1600, 600 + i * 40, 0);
    F(0, 0, 0, 0, 0, 0); Idle(400);
    chk(SumW != 0 && Btn == 0, "two fingers right after a tap scroll (no drag)");

    Clear();
    F(2, 1000, 1000, 1500, 1000, 0); F(2, 1000, 1000, 1500, 1000, 0); F(0, 0, 0, 0, 0, 0); Idle(400);
    chk(SeqIs("20"), "two finger tap = right click");

    /* ---- physical buttons held while moving (pads with buttons, and mice) ---- */
    Clear();
    F(1, 1000, 1000, 0, 0, 1);
    for (i = 0; i < 20; i++) F(1, 1000 + i * 25, 1000, 0, 0, 1);
    F(1, 1500, 1000, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(100);
    chk(SeqIs("10") && MovedHeld > 0, "left button held while the finger moves = drag");

    /* ---- ClickPad ---- */
    Init(PTP_PAD_CLICKPAD);
    /* press in the middle of the pad and drag with the same finger */
    F(1, 1000, 1000, 0, 0, 0);
    F(1, 1000, 1000, 0, 0, 1);
    for (i = 0; i < 30; i++) F(1, 1000 + i * 20, 1000 + i * 5, 0, 0, 1);
    chk(Btn == 1 && MovedHeld > 0, "ClickPad: pressed, the pressing finger drags (middle of the pad)");
    F(1, 1580, 1145, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(100);
    chk(Btn == 0 && Seq[0] == 1, "ClickPad: the drag ends with the press");

    /* press in the button area and drag with the same finger */
    Clear();
    F(1, 800, 1900, 0, 0, 0);
    F(1, 800, 1900, 0, 0, 1);
    F(1, 801, 1899, 0, 0, 1); F(1, 802, 1900, 0, 0, 1);
    chk(SumX == 0 && SumY == 0, "ClickPad: the press itself does not move the pointer");
    for (i = 0; i < 30; i++) F(1, 800 + i * 30, 1900 - i * 20, 0, 0, 1);
    chk(Btn == 1 && MovedHeld > 0, "ClickPad: pressed in the button area, the same finger drags once it moves");
    F(0, 0, 0, 0, 0, 0); Idle(100);

    /* one finger holds the button down in the button area, another one moves */
    Clear();
    F(1, 800, 1900, 0, 0, 0);
    F(1, 800, 1900, 0, 0, 1);
    F(2, 800, 1900, 1500, 800, 1);
    for (i = 0; i < 30; i++) F(2, 800, 1900, 1500 + i * 20, 800 + i * 10, 1);
    chk(Btn == 1 && MovedHeld > 0 && SumW == 0, "ClickPad: one finger holds the button, the other drags (no scroll)");
    F(1, 800, 1900, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(100);
    chk(Btn == 0 && Seq[0] == 1, "ClickPad: left button, not right, when the second finger came after the press");

    /* bottom right corner = right button */
    Clear();
    F(1, 2700, 1900, 0, 0, 0); F(1, 2700, 1900, 0, 0, 1); F(1, 2700, 1900, 0, 0, 0); F(0, 0, 0, 0, 0, 0); Idle(100);
    chk(SeqIs("20"), "ClickPad: press in the bottom right corner = right click");

    /* two finger scroll still scrolls */
    Clear();
    for (i = 0; i < 12; i++) F(2, 1000, 600 + i * 40, 1600, 600 + i * 40, 0);
    F(0, 0, 0, 0, 0, 0); Idle(400);
    chk(SumW != 0 && NSeq == 0, "ClickPad: two finger scrolling");

    ScrollDown(0, 0, -1, "scroll default: edge down gives negative wheel",
              "scroll default: two fingers down give negative wheel");
    ScrollDown(1, 1, 1, "scroll mode 1: edge down gives positive wheel",
              "scroll mode 1: two fingers down give positive wheel");
    ScrollDown(1, 2, -1, "scroll mode 2: edge down gives negative wheel",
              "scroll mode 2: two fingers down give negative wheel");

    DragLock();
    RightClicks();
#ifndef RDC_WDM_PINCH
    Pinch();
#endif
    SeparateSwitches();
    ReportBounds();
    ReportPinch();
    ReportPointer();
    ReportGestures();
    OrdinaryArithmetic();
    ExtremeFrames();
    ExtremeDetents();
    DetentTime();

    Reload();
    printf("RESULT tptp %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
