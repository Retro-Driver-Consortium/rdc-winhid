/*
 * ptp.c - touch pad gestures, one engine for every touch pad: Windows
 * Precision Touchpads in multi-touch mode (HID over I2C, later USB) and the
 * pads whose own protocol a caller decodes into contacts (PS/2 Synaptics,
 * Elantech, ALPS in ntps2.c; SMBus pads) - see ptp.h for that interface.
 * One finger moves the pointer (with acceleration), two fingers scroll
 * (vertical wheel and horizontal pan), a finger along the right edge (or the
 * bottom edge) scrolls on pads without a finger count, the pad button clicks
 * (with two fingers on the pad, or in the bottom right corner of a ClickPad:
 * right button), taps click (one finger left, two right, three middle), three
 * fingers swiped right / left are back / forward (buttons 4 / 5).
 *
 * Reports may carry all contacts at once ("parallel") or a few per report
 * ("hybrid": the contact count is only in the first report of a frame);
 * contacts are kept by their contact identifier until a frame is complete.
 *
 * Settings (registry / harness config):
 *   TouchpadTap         1 = tap to click (default), 0 = off
 *   TouchpadScroll:     0 = no two finger scrolling. 2 = traditional (default):
 *                       fingers moving down scroll the page down, and edge scrolling
 *                       does the same. 1 = natural: the content follows the fingers.
 *   TouchpadEdgeScroll  1 = on, 0 = off, 2 = on for pads without a finger count (default)
 *   TouchpadSpeed       pointer speed in percent (100)
 *   TouchpadAccel       1 = pointer acceleration (default), 0 = linear
 *   TouchpadScrollSpeed scrolling speed in percent (100)
 *   TouchpadSwipe       1 = three finger swipes are back / forward (default), 0 = off
 *   TouchpadTwoFingerRight 1 = a tap or a pad press with two fingers is the right
 *                       button (default), 0 = the left button
 *   TouchpadCornerRight 1 = a press in the bottom right corner of a ClickPad is the
 *                       right button (default), 0 = the left button
 *   TouchpadTapDrag     1 = tap and drag (default): tap, put the finger down again within
 *                       TouchpadTapTime and move - the left button stays down until the
 *                       finger leaves the pad; a second quick tap is a double click
 *   TouchpadDragLock    1 = resume a moving tap-drag within TouchpadTapTime after lifting;
 *                       a quick tap releases it. 0 = off (default).
 *   TouchpadPinch       1 = pinch zoom with Ctrl + wheel, 0 = off (default).
 *
 * Pressing a ClickPad and dragging: the pointer follows the finger that presses
 * once it has moved off its spot (the press itself does not move the pointer),
 * or a second finger outside the button area while the first one holds the
 * button down.
 */

#include "usbinput.h"
#include "ptp.h"
#ifndef USB_HARNESS
#include "ntdrv.h"
#endif
#include "rdchsetrd.h"
#include "rdchset.h"
#include "ptpgain.h"
#if defined(RDC_NT_STATUS) || defined(PTP_LIVE)
#include "rdchlive.h"
#endif

#define TAP_MS          250     /* default TouchpadTapTime: real fingers often stay 200 ms or more */
#define CLICK_MS        40
#define PTP_LONG_MAX    2147483647L
#define PTP_LONG_MIN    (-PTP_LONG_MAX - 1)
#define PTP_MAX_MOTION  32767L
#define PTP_MAX_DETENTS 273         /* detents * 120 fits the mouse SHORT */
/* Tenths of a mm. Leave room for two distances or deltas in a LONG. */
#define PTP_MAX_DISTANCE 268435456L
#define PTP_PAD_DIRECT_BUTTON 0x08    /* HID Pad Type 2: button 1 is separate */

#define PINCH_NO_ROUTE     0
#define PINCH_CLASS_ROUTE  1
#define PINCH_AGENT_ROUTE  2

volatile ULONG RdcSetSerial = 0;

static void Settings(PTP_STATE *S)
{
#ifndef RDC_WDM_PINCH
    static BOOLEAN pinchNotice;
#endif
    RDC_SET_READ(S->SettingsSerial)
    S->Tap = (UCHAR)RdcGetConfig(RDC_SET_TouchpadTap, 1);
    S->TapMs = RdcGetConfig(RDC_SET_TouchpadTapTime, TAP_MS);
    if (S->TapMs < 80) S->TapMs = 80;
    if (S->TapMs > 1000) S->TapMs = 1000;
    S->ScrollMode = (UCHAR)RdcGetConfig(RDC_SET_TouchpadScroll, 2);
    S->Speed = RdcGetConfig(RDC_SET_TouchpadSpeed, 100);
    if (S->Speed < 10 || S->Speed > 1000) {
        S->Speed = 100;
    }
    S->ScrollSpeed = RdcGetConfig(RDC_SET_TouchpadScrollSpeed, 100);
    if (S->ScrollSpeed < 10 || S->ScrollSpeed > 1000) {
        S->ScrollSpeed = 100;
    }
    S->Accel = (UCHAR)RdcGetConfig(RDC_SET_TouchpadAccel, 1);
    S->Swipe = (UCHAR)RdcGetConfig(RDC_SET_TouchpadSwipe, 1);
    S->RightOff = (UCHAR)((RdcGetConfig(RDC_SET_TouchpadTwoFingerRight, RDC_SET_TouchpadTwoFingerRight_DEFAULT) ? 0 : PTP_OFF_TWO) |
                          (RdcGetConfig(RDC_SET_TouchpadCornerRight, RDC_SET_TouchpadCornerRight_DEFAULT) ? 0 : PTP_OFF_CORNER));
    S->TapDrag = (UCHAR)RdcGetConfig(RDC_SET_TouchpadTapDrag, 1);
    S->DragLock = (UCHAR)RdcGetConfig(RDC_SET_TouchpadDragLock, RDC_SET_TouchpadDragLock_DEFAULT);
    S->Pinch = (UCHAR)RdcGetConfig(RDC_SET_TouchpadPinch, RDC_SET_TouchpadPinch_DEFAULT);
#ifndef RDC_WDM_PINCH
    if (S->Pinch && !RdcLegacyPinchPath()) {
        OS_IRQL old = OsLock();
        BOOLEAN logNotice = !pinchNotice;

        pinchNotice = TRUE;
        OsUnlock(old);
        if (logNotice) UsbLog(1, "nt: no keyboard path; pinch zoom is off\n");
    }
#endif
    S->EdgeScroll = (UCHAR)RdcGetConfig(RDC_SET_TouchpadEdgeScroll, 2);
    if (S->EdgeScroll == 2) {
        S->EdgeScroll = (UCHAR)((S->Flags & PTP_PAD_ONEFINGER) != 0);
    }
    RDC_SET_READ_END(S->SettingsSerial);
}

/* Changed settings begin with a touch, never in one (record 0048, section 4). */
static void SettingsAgain(PTP_STATE *S)
{
    if (S->SettingsSerial == RdcSetSerial || S->PrevN || S->ButtonDown || S->PhysButtons || S->ClickButtons ||
        S->TapButtons || S->Drag) return;
#ifdef RDC_WDM_PINCH
    if (S->CtrlDown) return;
#endif
    Settings(S);
}

static ULONG Magnitude(LONG A, LONG B)
{
    return A >= B ? (ULONG)A - (ULONG)B : (ULONG)B - (ULONG)A;
}

static ULONG AxisSpan(LONG Min, LONG Max)
{
    return Min < Max ? (ULONG)Max - (ULONG)Min : 1;
}

static LONG EngineRange(LONG Min, LONG Max)
{
    ULONG span = AxisSpan(Min, Max);

    return span > PTP_LONG_MAX ? PTP_LONG_MAX : (LONG)span;
}

void PtpInit(PTP_STATE *S, const HID_PTP_LAYOUT *L)
{
#ifdef RDC_WDM_PINCH
    if (S->CtrlDown) PtpReleaseCtrl(S);
#endif
    UsbMemSet(S, 0, sizeof(*S));
    UsbMemCpy(&S->L, L, sizeof(S->L));
    Settings(S);
    S->MinX = L->F[0].X.Min;
    S->MaxX = L->F[0].X.Max;
    S->MinY = L->F[0].Y.Min;
    S->MaxY = L->F[0].Y.Max;
    S->RangeX = EngineRange(S->MinX, S->MaxX);
    S->RangeY = EngineRange(S->MinY, S->MaxY);
    S->WidthMm10 = 1000;
    S->HeightMm10 = 600;
}

/* The pad's clock (Scan Time): 100 us, 16 bits, begins again after 6.5 s. A touch is timed by it where the pad core
   has set UseScan: reports can come late or in bunches, and the time of their arrival then makes a tap too long or
   too short. A touch whose stamps cannot be right is timed by the system's clock, from there to its end. A pad that
   counts slower than it should and rests its frames too can still make a long press of up to SCAN_TOUCH_MS a tap. */
#define SCAN_PER_MS     10
#define SCAN_TOUCH_MS   2000            /* a longer touch by the system's clock is timed by that */
#define SCAN_FEW        3               /* frames without a new stamp */
#define SCAN_FRAME_MS   2               /* no pad sends its frames faster than that on the average */

static void ScanSetup(PTP_STATE *S, const PTP_HID_BUTTONS *Buttons)
{
    if (!Buttons->Scan.Valid || Buttons->Scan.Size != 16) return;
    S->ScanMax = Buttons->Scan.Max > 0 && Buttons->Scan.Max < 0xFFFF ? (ULONG)Buttons->Scan.Max : 0xFFFF;
    if (S->ScanMax < 0xFDE7) return;                    /* 64999: it would begin again before 6.5 s */
    UsbMemCpy(&S->Scan, &Buttons->Scan, sizeof(S->Scan));
}

/* The stamp of a new frame, from the first of its reports; before Expect and Seen are those of the new frame. */
static void ScanRead(PTP_STATE *S, const UCHAR *Rep, ULONG Len)
{
    ULONG k;

    if (!S->UseScan || !S->Scan.Valid) return;
    S->ScanNow = (ULONG)HidGetField(Rep, Len, &S->Scan, 0) & 0xFFFF;
    /* A frame that never became whole: its reports are lost, and its fingers may stay from it. The touch goes by the
       system's clock then, unless no finger is there. */
    if (S->Seen < S->Expect) S->ScanNone = 1;
    if (S->PrevN == 0) {
        for (k = 0; k < PTP_MAX_CONTACTS && !S->C[k].Down; k++) ;
        if (k == PTP_MAX_CONTACTS) S->ScanNone = 0;
    }
    if ((ULONG)S->Scan.Offset + 16 > Len * 8 || S->ScanNow > S->ScanMax) S->ScanNone = 1;
}

/* The frame is whole, and Frame has not yet seen how many fingers it has. */
static void ScanFrame(PTP_STATE *S)
{
    ULONG step;
    UCHAR none = S->ScanNone;

    if (!S->UseScan || !S->Scan.Valid) return;
    S->ScanNone = 0;
    step = S->ScanNow >= S->ScanLast ? S->ScanNow - S->ScanLast : S->ScanMax - S->ScanLast + S->ScanNow + 1;
    S->ScanLast = S->ScanNow;
    if (S->PrevN == 0) {                                /* no touch before this frame: one may begin with it */
        S->ScanSum = S->ScanFrames = S->ScanStill = 0;
        S->ScanLost = none;
        if (none) S->ScanGapLost = 1;
        if (S->ScanGap <= S->ScanMax) S->ScanGap += step;
        return;
    }
    S->ScanGap = 0;
    S->ScanGapLost = 1;                                 /* until this frame's stamp is found right */
    if (S->ScanLost) return;
    S->ScanFrames++;
    S->ScanStill = step ? 0 : S->ScanStill + 1;
    S->ScanSum += step;
    if (none || step > S->ScanMax / 2 || S->ScanStill >= SCAN_FEW ||         /* none, back, or it stands */
        S->ScanSum > SCAN_TOUCH_MS * 4 * SCAN_PER_MS ||
        S->ScanSum < S->ScanFrames * SCAN_FRAME_MS * SCAN_PER_MS)                   /* too slow to be right */
        S->ScanLost = 1;
    S->ScanGapLost = S->ScanLost;
}

/* How long this touch has lasted. */
static ULONG TouchMs(const PTP_STATE *S, ULONG Now)
{
    ULONG system = Now - S->TapStart;

    if (!S->UseScan || !S->Scan.Valid || S->ScanLost || system > SCAN_TOUCH_MS) return system;
    return S->ScanSum / SCAN_PER_MS;
}

/* Whether a finger that comes down now was off the pad for longer than a tap and drag allows: the report of the tap's
   end may have come late, and the time since then says nothing. */
static BOOLEAN FingerLate(const PTP_STATE *S)
{
    return (BOOLEAN)(S->UseScan && S->Scan.Valid && !S->ScanGapLost && S->ScanGap / SCAN_PER_MS > S->TapMs);
}

void PtpInitHid(PTP_STATE *S, const HID_PTP_LAYOUT *L, const PTP_HID_BUTTONS *Buttons, LONG PadType)
{
    PtpInit(S, L);
    ScanSetup(S, Buttons);
    S->Flags |= PadType == 2 ? PTP_PAD_DIRECT_BUTTON : PTP_PAD_CLICKPAD;
    S->Typed = (UCHAR)(Buttons->PadType.Valid != 0);
    UsbMemCpy(S->ExtraButtons, Buttons->Extra, sizeof(S->ExtraButtons));
}

void PtpInitPad(PTP_STATE *S, LONG MinX, LONG MaxX, LONG MinY, LONG MaxY, ULONG Flags, PTP_OUT Out, void *Ctx)
{
#ifdef RDC_WDM_PINCH
    if (S->CtrlDown) PtpReleaseCtrl(S);
#endif
    UsbMemSet(S, 0, sizeof(*S));
    S->Flags = (UCHAR)Flags;
    S->Out = Out;
    S->Ctx = Ctx;
    Settings(S);
    S->MinX = MinX;
    S->MaxX = MaxX;
    S->MinY = MinY;
    S->MaxY = MaxY;
    S->RangeX = EngineRange(MinX, MaxX);
    S->RangeY = EngineRange(MinY, MaxY);
    S->WidthMm10 = 1000;
    S->HeightMm10 = 600;
}

/* feature report that switches the pad to touch pad mode (Input Mode = 3);
   returns its length with the report id first, 0 when there is none */
ULONG PtpModeReport(const HID_PTP_LAYOUT *L, UCHAR *Out, ULONG Max)
{
    ULONG bytes = (L->ModeBits + 7) / 8, i, v = 3;

    if (!L->ModeValid || bytes == 0 || bytes + 1 > Max) {
        return 0;
    }
    UsbMemSet(Out, 0, bytes + 1);
    Out[0] = L->ModeId;
    for (i = 0; i < L->ModeSize && i < 8; i++) {
        ULONG b = L->ModeOff + i;
        if (v & (1UL << i)) {
            Out[1 + (b >> 3)] |= (UCHAR)(1 << (b & 7));
        }
    }
    return bytes + 1;
}

static PTP_CONTACT *Slot(PTP_STATE *S, ULONG Id)
{
    int i, freeSlot = -1;

    for (i = 0; i < PTP_MAX_CONTACTS; i++) {
        if (S->C[i].Used && S->C[i].Id == Id) {
            return &S->C[i];
        }
        if (!S->C[i].Used && freeSlot < 0) {
            freeSlot = i;
        }
    }
    if (freeSlot < 0) {
        return NULL;
    }
    UsbMemSet(&S->C[freeSlot], 0, sizeof(S->C[freeSlot]));
    S->C[freeSlot].Used = 1;
    S->C[freeSlot].Id = Id;
    return &S->C[freeSlot];
}

static void Emit(PTP_STATE *S, void *Mouse, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    UCHAR b = (UCHAR)(S->ClickButtons | S->TapButtons | S->PhysButtons);
    if (S->Out != NULL) {
        S->Out(S->Ctx, b, Dx, Dy, Wheel, Pan);
    } else {
        HidExtMouse(Mouse, b, Dx, Dy, Wheel, Pan);
    }
}

/* Scale the quotient and remainder separately. For a large remainder,
   multiply one bit at a time, reducing modulo Divisor before it can wrap.
   The remainder stays exact even when the quotient is capped. */
static ULONG ScaleWithRemainder(ULONG Value, ULONG Factor, ULONG Divisor,
                                ULONG Limit, ULONG *Remainder)
{
    ULONG whole = Value / Divisor, rest = Value % Divisor;
    ULONG fraction = 0, residue = 0, bit;

    if (whole > Limit / Factor) {
        if (Remainder == NULL) return Limit;
        whole = Limit;
    } else {
        whole *= Factor;
    }
    if (rest <= 0xffffffffUL / Factor) {
        fraction = rest * Factor / Divisor;
        if (Remainder != NULL) residue = rest * Factor % Divisor;
    } else {
        for (bit = 1; bit <= Factor / 2; bit <<= 1) {}
        for (; bit; bit >>= 1) {
            fraction *= 2;
            if (residue >= Divisor - residue) {
                residue -= Divisor - residue;
                fraction++;
            } else {
                residue += residue;
            }
            if (Factor & bit) {
                if (residue >= Divisor - rest) {
                    residue -= Divisor - rest;
                    fraction++;
                } else {
                    residue += rest;
                }
            }
        }
    }
    if (Remainder != NULL) *Remainder = residue;
    return fraction > Limit - whole ? Limit : whole + fraction;
}

static ULONG Scale(ULONG Value, ULONG Factor, ULONG Divisor, ULONG Limit)
{
    return ScaleWithRemainder(Value, Factor, Divisor, Limit, NULL);
}

/* Measured pad size for S2 (record 0012a, D-PS-22). In S1 its only caller
   is behind the NT fixed-geometry compatibility bit, which stays set, and
   both inits keep the historical 100 x 60 mm, so no NT consumer's
   distances change. It is carried so that clearing the bit is a tested,
   one-line S2 change. */
void PtpPadResolution(PTP_STATE *S, LONG XRes, LONG YRes)
{
    ULONG width, height;

    if (XRes <= 0 || YRes <= 0) return;
    width = Scale(AxisSpan(S->MinX, S->MaxX), 10, (ULONG)XRes, PTP_MAX_DISTANCE);
    height = Scale(AxisSpan(S->MinY, S->MaxY), 10, (ULONG)YRes, PTP_MAX_DISTANCE);
    if (!width || !height) return;
    S->WidthMm10 = width;
    S->HeightMm10 = height;
}

/* the ClickPad's button area: the bottom 18 % of the pad */
static BOOLEAN InButtons(const PTP_STATE *S, const PTP_CONTACT *C)
{
    return (BOOLEAN)(C->Y >= S->MaxY - (LONG)Scale(AxisSpan(S->MinY, S->MaxY), 18, 100, PTP_LONG_MAX));
}

/* which button a press of the pad's button is */
static UCHAR PadClick(const PTP_STATE *S, PTP_CONTACT **F, int N)
{
    int i, inArea = 0, right = 0, up = 0;

    /* A pad whose descriptor has no Pad Type and reports a second button but no third has two switches of its
       own: the first is the left one wherever a finger rests, so fingers in the button area are not counted. A
       press of three fingers or more, and every pad that has a Pad Type, read or not, is read as ever. */
    if (N < 3 && !S->Typed && S->ExtraButtons[0].Valid && !S->ExtraButtons[1].Valid) {
        for (i = 0; i < N; i++) {
            if (!InButtons(S, F[i])) up++;
        }
        N = up;
    } else if (S->Flags & PTP_PAD_CLICKPAD) {
        for (i = 0; i < N; i++) {
            if (InButtons(S, F[i])) {
                inArea++;
                if (F[i]->X >= S->MinX + S->RangeX / 2) right = 1;
            }
        }
        if (inArea) {
            /* the finger that presses is the one in the button area; a second finger elsewhere rests */
            return (UCHAR)(right && !(S->RightOff & PTP_OFF_CORNER) ? 2 : 1);
        }
    }
    return (UCHAR)(N >= 3 ? 4 : N == 2 && !(S->RightOff & PTP_OFF_TWO) ? 2 : 1);
}

/* Ctrl and wheel reach different class drivers (kbdclass and mouclass).
 * A program may occasionally see a plain wheel if Ctrl arrives too late or
 * is released before the program reads the wheel.
 */
#ifdef RDC_WDM_PINCH
static BOOLEAN ChildPinchReady(PTP_STATE *S)
{
    return (BOOLEAN)(S->PinchWheel != NULL && S->PinchKey != NULL &&
                     S->PinchKey(S->PinchContext, NULL));
}

static UCHAR ReadyPinchRoute(PTP_STATE *S)
{
    static BOOLEAN reported;

    if (!S->Pinch) return PINCH_NO_ROUTE;
    /* Keep using the agent if a keyboard child appears during its gesture. */
    if (S->PrevM == 2 && S->PinchRoute == PINCH_AGENT_ROUTE && RdcAgentPinchRoute(NULL))
        return PINCH_AGENT_ROUTE;
    if (ChildPinchReady(S)) return PINCH_CLASS_ROUTE;
    if (RdcAgentPinchRoute(NULL)) return PINCH_AGENT_ROUTE;
    if (!reported) {
        reported = TRUE;
        UsbLog(1, "nt: no keyboard path; a pinch scrolls\n");
    }
    return PINCH_NO_ROUTE;
}

static BOOLEAN CtrlKey(PTP_STATE *S, BOOLEAN Down)
{
    USB_KEY_EVENT k;
    k.MakeCode = 0x1D;
    k.Flags = (USHORT)(Down ? 0 : 1);                       /* KEY_MAKE / KEY_BREAK */
    if (Down) {
        if (!S->PinchKey(S->PinchContext, &k)) return FALSE;
        S->CtrlDown = TRUE;
        return TRUE;
    }
    return S->PinchKey(S->PinchContext, &k);
}

void PtpReleaseCtrl(PTP_STATE *S)
{
    if (S->CtrlDown) {
        /* The keyboard port owns retries if kbdclass declines the break. */
        CtrlKey(S, FALSE);
        S->CtrlDown = FALSE;
    }
}

static void PinchTimeout(PTP_STATE *S, ULONG Now)
{
    if (S->CtrlDown && (LONG)(Now - S->CtrlUntil) >= 0)
        PtpReleaseCtrl(S);
}
#endif

/* Distance in tenths of a mm. */
static LONG Distance(const PTP_STATE *S, LONG X0, LONG Y0, LONG X1, LONG Y1)
{
    ULONG x = Scale(Magnitude(X0, X1), S->WidthMm10, AxisSpan(S->MinX, S->MaxX), PTP_MAX_DISTANCE);
    ULONG y = Scale(Magnitude(Y0, Y1), S->HeightMm10, AxisSpan(S->MinY, S->MaxY), PTP_MAX_DISTANCE - x);

    return (LONG)(x + y);
}

static LONG Travel(LONG X0, LONG Y0, LONG X1, LONG Y1)
{
    ULONG x = Magnitude(X0, X1), y = Magnitude(Y0, Y1);

    if (x > PTP_LONG_MAX || y > PTP_LONG_MAX - x) return PTP_LONG_MAX;
    return (LONG)(x + y);
}

static LONG Middle(LONG A, LONG B)
{
    if ((A < 0) != (B < 0)) return (A + B) / 2;
    return A / 2 + B / 2 + (A % 2 + B % 2) / 2;
}

static LONG SwipeCentre(LONG A, LONG B, LONG C)
{
    LONG whole = A / 3 + B / 3 + C / 3;
    LONG rest = A % 3 + B % 3 + C % 3;

    whole += rest / 3;
    rest %= 3;
    /* The remainders must round the total toward zero. */
    if (whole > 0 && rest < 0) return whole - 1;
    if (whole < 0 && rest > 0) return whole + 1;
    return whole;
}

/* Gain uses the combined speed, with the fractional counts carried across axes. */
static ULONG PointerGain(ULONG X, ULONG Y, ULONG Factor, ULONG Width)
{
    ULONG rx, ry;
    ULONG v = ScaleWithRemainder(X, Factor, Width, 33, &rx) +
              ScaleWithRemainder(Y, Factor, Width, 33, &ry);

    v += (rx + ry >= Width);
    return PTP_GAIN(v);
}

static LONG PointerAxis(ULONG Motion, BOOLEAN Negative, ULONG Factor, ULONG Gain,
                        ULONG Width, LONG *Remainder)
{
    ULONG rest, count, pending = Magnitude(*Remainder, 0);
    ULONG tail = Motion % 100 * Factor;

    /* Multiples of 100 survive both divisions in the old gain formula. */
    if (Gain != 0) tail = tail / 10 * Gain / 10;
    Factor *= Gain != 0 ? Gain : 100;
    /* Leave room for a borrow from a remainder of the opposite sign. */
    count = ScaleWithRemainder(Motion / 100, Factor, Width, PTP_MAX_MOTION + 1, &rest);
    rest += tail % Width;
    count += tail / Width + rest / Width;
    rest %= Width;
    if (Negative == (*Remainder < 0)) {
        rest += pending;
    } else if (rest < pending) {
        if (count != 0) {
            count--;
            rest += Width - pending;
        } else {
            rest = pending - rest;
            Negative = (BOOLEAN)!Negative;
        }
    } else {
        rest -= pending;
    }
    count += rest / Width;
    rest %= Width;
    *Remainder = Negative ? -(LONG)rest : (LONG)rest;
    if (count > PTP_MAX_MOTION) count = PTP_MAX_MOTION;
    return Negative ? -(LONG)count : (LONG)count;
}

/* Preserve motion while deciding on a gesture, within the signed remainder's range. */
static LONG Accumulate(LONG Acc, LONG To, LONG From)
{
    ULONG motion = Magnitude(To, From);

    if (To >= From) {
        if (motion > Magnitude(PTP_LONG_MAX, Acc)) return PTP_LONG_MAX;
        return (LONG)((ULONG)Acc + motion);
    }
    if (motion > Magnitude(PTP_LONG_MIN, Acc)) return PTP_LONG_MIN;
    return (LONG)((ULONG)Acc - motion);
}

/* Add To - From to the accumulator, without forming the signed sum.
   Drop excess whole detents but keep the signed remainder. */
static SHORT Detents(LONG *Acc, LONG To, LONG From, ULONG Step)
{
    ULONG motion = Magnitude(To, From), pending = Magnitude(*Acc, 0);
    ULONG count, remainder;
    BOOLEAN negative = (BOOLEAN)(To < From);

    if (negative != (*Acc < 0)) {
        if (pending > motion) {
            motion = pending - motion;
            negative = (BOOLEAN)!negative;
        } else {
            motion -= pending;
        }
        pending = 0;
    }
    count = motion / Step;
    remainder = motion % Step + pending % Step;
    if (count < PTP_MAX_DETENTS) count += pending / Step + remainder / Step;
    if (count > PTP_MAX_DETENTS) count = PTP_MAX_DETENTS;
    *Acc = (LONG)(remainder % Step);
    if (negative) *Acc = -*Acc;
    return (SHORT)(negative ? -(LONG)count : (LONG)count);
}

/* one complete frame of contacts */
static void Frame(PTP_STATE *S, void *Mouse, ULONG Now)
{
    PTP_CONTACT *f[PTP_MAX_CONTACTS];
    int n = 0, i, all, mot;
    LONG dx = 0, dy = 0;
    ULONG step = Scale(AxisSpan(S->MinY, S->MaxY), 100, 24 * S->ScrollSpeed, PTP_LONG_MAX);
    SHORT wheel = 0, pan = 0, zoom = 0;
    UCHAR pressed, route = PINCH_NO_ROUTE;

    if (step < 1) step = 1;
    for (i = 0; i < PTP_MAX_CONTACTS; i++) {
        if (S->C[i].Used && S->C[i].Down) {
            f[n++] = &S->C[i];
        }
    }
    /* the pad's button: right button when two fingers are on the pad */
    pressed = S->ButtonDown;
    if (pressed && !S->ClickButtons) {
        S->ClickButtons = PadClick(S, f, n);
        S->TapPossible = 0;
    } else if (!pressed && S->ClickButtons) {
        S->ClickButtons = 0;
    }
    if (S->PhysButtons) {
        S->TapPossible = 0;
    }
    /* a ClickPad held down: the fingers in the button area only hold the button; motion
       and scrolling come from the others, or from the pressing finger once it moves */
    all = n;
    if (S->ClickButtons && (S->Flags & PTP_PAD_CLICKPAD)) {
        PTP_CONTACT *out[PTP_MAX_CONTACTS];
        int m = 0;
        for (i = 0; i < n; i++) {
            if (!InButtons(S, f[i])) out[m++] = f[i];
        }
        if (m > 0 && m < n) {
            UsbMemCpy(f, out, m * (ULONG)sizeof(f[0]));
            n = m;
        }
    }
#ifdef RDC_WDM_PINCH
    if (n != 2) PtpReleaseCtrl(S);
    PinchTimeout(S, Now);
#endif
    if (pressed && n >= 1) {
        if (S->PrevM == 0 || !S->ClickMoved) {
            if (S->PrevM == 0 || (S->ClickX0 == 0 && S->ClickY0 == 0)) {
                S->ClickX0 = f[0]->X;
                S->ClickY0 = f[0]->Y;
            }
            if (Travel(f[0]->X, f[0]->Y, S->ClickX0, S->ClickY0) > S->RangeX / 50)
                S->ClickMoved = 1;
        }
    } else if (!pressed) {
        S->ClickMoved = 0;
        S->ClickX0 = S->ClickY0 = 0;
    }
    /* a release of a tap click is due (not while the finger of a tap and drag is down) */
    if (S->TapButtons && !S->Drag &&
        ((LONG)(Now - S->TapUntil) >= 0 ||
         (all == 1 && S->PrevN == 0 && S->TapButtons == 1 && S->TapDrag && FingerLate(S)))) {
        S->TapButtons = 0;
        S->DragMoved = 0;
    }
    /* a left click held from two fingers ends when the next touch begins, and so does
       any left click where two fingers may give one: each tap is a click of its own */
    if (S->TapButtons == 1 && !S->Drag &&
        ((all > 0 && S->PrevN == 0 && S->TapMax >= 2) ||
         (all > 1 && S->PrevN < 2 && (S->RightOff & PTP_OFF_TWO)))) {
        S->TapButtons = 0;
    }
    /* tap and drag: a finger comes down again while a single tap's click is held (TapMax is still
       that touch's: two fingers can give a left click too) */
    if (all == 1 && S->PrevN == 0 && S->TapButtons == 1 && S->TapMax < 2 && S->TapDrag && !S->Drag) {
        S->Drag = 1;
    } else if (S->Drag && all >= 2) {
        /* more fingers: a scroll or a two finger tap, not a drag - the tap's click ends */
        S->Drag = 0;
        S->DragMoved = 0;
        S->TapButtons = 0;
    }
    /* a finger that comes down at the right (bottom) edge scrolls while it is the only one */
    if (n > 0 && S->PrevM == 0) {
        S->Edge = 0;
        if (S->EdgeScroll && n == 1) {
            if (f[0]->X >= S->MaxX - (LONG)Scale(AxisSpan(S->MinX, S->MaxX), 8, 100, PTP_LONG_MAX)) {
                S->Edge = 1;
            } else if (!(S->Flags & PTP_PAD_CLICKPAD) &&
                       f[0]->Y >= S->MaxY - (LONG)(AxisSpan(S->MinY, S->MaxY) / 10)) {
                S->Edge = 2;
            }
            S->AccX = S->AccY = 0;
        }
    }
    if (n != 1) {
        S->Edge = 0;
    }
    if (n == 1 && S->PrevM == 1 && f[0]->Id == S->PrevId && S->Edge) {
        LONG x0 = S->PrevX, y0 = S->PrevY, x1 = f[0]->X, y1 = f[0]->Y;
        /* Fingers down (Y grows): mode 1 follows the fingers (positive wheel),
           mode 2 scrolls down the page (negative wheel). */
        if (S->ScrollMode == 2) {
            x0 = f[0]->X; y0 = f[0]->Y; x1 = S->PrevX; y1 = S->PrevY;
        }
        if (S->Edge == 1) wheel = Detents(&S->AccY, y1, y0, step);
        else pan = (SHORT)-Detents(&S->AccX, x1, x0, step);
        S->RemX = S->RemY = 0;
    } else if (n == 1 && S->PrevM == 1 && f[0]->Id == S->PrevId &&
               !(S->ClickButtons && (S->Flags & PTP_PAD_CLICKPAD) && InButtons(S, f[0]) && !S->ClickMoved)) {
        /* pointer: the same scale on both axes, from the width of the pad */
        ULONG ax = Magnitude(f[0]->X, S->PrevX), ay = Magnitude(f[0]->Y, S->PrevY);
        ULONG factor = 16 * S->Speed;      /* 1600 * Speed / 100 */
        ULONG gain = S->Accel ? PointerGain(ax, ay, factor, S->RangeX) : 0;

        dx = PointerAxis(ax, (BOOLEAN)(f[0]->X < S->PrevX), factor, gain, S->RangeX, &S->RemX);
        dy = PointerAxis(ay, (BOOLEAN)(f[0]->Y < S->PrevY), factor, gain, S->RangeX, &S->RemY);
    } else {
        S->RemX = S->RemY = 0;
    }
    if (n == 2 && !S->Drag && !(S->ClickButtons && all > n)) {
        LONG cx = Middle(f[0]->X, f[1]->X), cy = Middle(f[0]->Y, f[1]->Y);
        LONG d;
        BOOLEAN pinch;
        BOOLEAN routeChanged;

#ifdef RDC_WDM_PINCH
        route = ReadyPinchRoute(S);
#else
        if (S->Pinch && RdcLegacyPinchPath()) route = PINCH_CLASS_ROUTE;
#endif
        routeChanged = (BOOLEAN)(S->PrevM == 2 && route != S->PinchRoute);
        /* Once a gesture scrolls, a route change can rebase it but cannot start a pinch. */
        pinch = (BOOLEAN)(route != PINCH_NO_ROUTE && (S->PrevM != 2 || S->PinchMode != 1));
        d = (pinch || routeChanged) ? Distance(S, f[0]->X, f[0]->Y, f[1]->X, f[1]->Y) : 0;
        if (S->PrevM == 2 && !routeChanged) {
            LONG dz = pinch ? d - S->PrevDist : 0;
            LONG x0 = S->PrevCx, y0 = S->PrevCy, x1 = cx, y1 = cy;
            /* Scroll or pinch, whichever the fingers did more of first. */
            if (S->PinchMode == 0) {
                /* The deltas telescope to the distance from the first frame. */
                S->PinchSum += dz;
                S->ScrollSum += Distance(S, cx, cy, S->PrevCx, S->PrevCy);
                if (S->ScrollSum > PTP_MAX_DISTANCE) S->ScrollSum = PTP_MAX_DISTANCE;
                if ((S->PinchSum > PTP_PINCH_MM10 || S->PinchSum < -PTP_PINCH_MM10) &&
                    (S->PinchSum < 0 ? -S->PinchSum : S->PinchSum) > S->ScrollSum) {
                    S->PinchMode = 2;
                    S->AccZ = S->PinchSum - dz;
                } else if (S->ScrollSum > PTP_PAN_MM10) {
                    S->PinchMode = 1;
                }
            }
            /* Preserve scroll direction and motion accumulated while deciding. */
            if (S->ScrollMode == 2) {
                x0 = cx; y0 = cy; x1 = S->PrevCx; y1 = S->PrevCy;
            }
            if (S->PinchMode == 2 && pinch) {
                zoom = Detents(&S->AccZ, dz, 0, PTP_ZOOM_MM10);
                S->TapPossible = 0;
            } else if ((S->PinchMode == 1 || !pinch) && S->ScrollMode) {
                wheel = Detents(&S->AccY, y1, y0, step);
                pan = (SHORT)-Detents(&S->AccX, x1, x0, step);
            } else if (S->PinchMode == 0) {
                S->AccX = Accumulate(S->AccX, x1, x0);
                S->AccY = Accumulate(S->AccY, y1, y0);
            }
        } else {
            S->AccX = S->AccY = S->AccZ = 0;
            S->PinchSum = S->ScrollSum = 0;
            S->PinchMode = (UCHAR)(pinch && !routeChanged ? 0 : 1);
        }
        S->PrevCx = cx;
        S->PrevCy = cy;
        S->PrevDist = d;
    }
    S->PinchRoute = route;
    /* three fingers swiped sideways: right = back (button 4), left = forward (button 5), once
       per touch; a click of the button like a tap's */
    if (n == 3 && S->Swipe) {
        LONG cx = SwipeCentre(f[0]->X, f[1]->X, f[2]->X);
        LONG cy = SwipeCentre(f[0]->Y, f[1]->Y, f[2]->Y);
        if (S->PrevM != 3) {
            S->SwX0 = cx;
            S->SwY0 = cy;
            S->SwDone = 0;
        } else if (!S->SwDone) {
            ULONG ax = Magnitude(cx, S->SwX0), ay = Magnitude(cy, S->SwY0);
            if (ax > (ULONG)S->RangeX / 5 && (ax - 1) / 2 >= ay) {
                S->SwDone = 1;
                S->TapPossible = 0;
                S->TapButtons = (UCHAR)(cx > S->SwX0 ? 0x08 : 0x10);
                S->TapUntil = Now + CLICK_MS;
            }
        }
    }
    /* taps (all fingers count, also those that hold a ClickPad down) */
    mot = n;
    n = all;
    if (n > 0 && S->PrevN == 0) {
        S->TapStart = Now;
        S->TapMax = 0;
        S->TapMove = 0;
        S->TapPossible = (UCHAR)!S->PhysButtons;
        S->TapX0 = f[0]->X;
        S->TapY0 = f[0]->Y;
    }
    if (n > S->TapMax) S->TapMax = (UCHAR)n;
    if (n > 0) {
        LONG travel = Travel(f[0]->X, f[0]->Y, S->TapX0, S->TapY0);
        if (travel > S->TapMove) S->TapMove = travel;
    }
    /* by whichever clock: a touch that was too long once is no tap any more */
    if (n > 0 && S->UseScan && TouchMs(S, Now) > S->TapMs) S->TapPossible = 0;
    if (S->Drag && S->TapMove >= S->RangeX / 30) {
        S->DragMoved = 1;
    }
    if (n == 0 && S->PrevN > 0 && S->Drag && S->DragLock && S->DragMoved &&
        !(S->Tap && TouchMs(S, Now) <= S->TapMs && S->TapMove < S->RangeX / 30)) {
        /* drag lock: the finger of a moving drag lifted - the button stays down a moment
           (PtpTick drops it); a finger that comes down meanwhile drags on */
        S->Drag = 0;
        S->TapButtons = 1;
        S->TapUntil = Now + S->TapMs;
        S->TapPossible = 0;
    } else if (n == 0 && S->PrevN > 0 && S->Drag) {
        /* the finger of a tap and drag left the pad: the button goes up; when that touch
           was itself a tap, this is a double tap: a second click follows (after a drag that
           moved, a quick tap only drops what is dragged) */
        BOOLEAN tap = (BOOLEAN)(S->Tap && S->TapPossible && TouchMs(S, Now) <= S->TapMs &&
                                S->TapMove < S->RangeX / 30 && !S->ClickButtons && S->TapMax == 1 && !S->DragMoved);
        S->Drag = 0;
        S->DragMoved = 0;
        S->TapButtons = 0;
        Emit(S, Mouse, 0, 0, 0, 0);
        S->LastButtons = (UCHAR)(S->ClickButtons | S->PhysButtons);
        if (tap) {
            S->TapButtons = 1;
            S->TapUntil = Now + CLICK_MS;
            Emit(S, Mouse, 0, 0, 0, 0);                     /* down; up after CLICK_MS (PtpTick) */
            S->LastButtons = (UCHAR)(1 | S->ClickButtons | S->PhysButtons);
        }
        S->TapPossible = 0;
    } else if (n == 0 && S->PrevN > 0 && S->Tap && S->TapPossible && TouchMs(S, Now) <= S->TapMs &&
        S->TapMove < S->RangeX / 30 && !S->ClickButtons) {
        UCHAR b = (UCHAR)(S->TapMax >= 3 ? 4 : S->TapMax == 2 && !(S->RightOff & PTP_OFF_TWO) ? 2 : 1);
        S->TapButtons = b;
        /* a one finger tap holds its click while a tap and drag can still start */
        S->TapUntil = Now + ((S->TapMax == 1 && S->TapDrag) ? S->TapMs : CLICK_MS);
        Emit(S, Mouse, 0, 0, 0, 0);                         /* down; up later (PtpTick) */
    }
    if (n == 0) {
        S->TapPossible = S->TapPossible && TouchMs(S, Now) <= S->TapMs;
    }
    /* a finger that may still be a tap does not move the pointer: the jitter of a
       tap moved it a few pixels, and the second tap of a double tap then fell outside
       Windows' double click rectangle (two clicks instead of a double click) */
    if (n == 1 && S->Tap && S->TapPossible && TouchMs(S, Now) <= S->TapMs && S->TapMove < S->RangeX / 30) {
        dx = dy = 0;
        S->RemX = S->RemY = 0;
    }
#ifdef RDC_WDM_PINCH
    if (n == 2 && S->CtrlDown && S->PinchMode != 2)
        PtpReleaseCtrl(S);
#endif
    if (dx || dy || wheel || pan || (UCHAR)(S->ClickButtons | S->TapButtons | S->PhysButtons) != S->LastButtons) {
        Emit(S, Mouse, dx, dy, wheel, pan);
        S->LastButtons = (UCHAR)(S->ClickButtons | S->TapButtons | S->PhysButtons);
    }
#ifdef RDC_WDM_PINCH
    if (zoom && route == PINCH_AGENT_ROUTE) {
        PtpReleaseCtrl(S);
        RdcAgentPinchZoom(zoom);
        zoom = 0;
    }
    if (zoom && CtrlKey(S, TRUE)) {
        S->PinchWheel(S->PinchContext, zoom);
        S->CtrlUntil = Now + PTP_CTRL_MS;
    }
#else
    if (zoom && RdcLegacyPinchKey(TRUE)) {
        RdcLegacyPinchWheel(zoom);
        RdcLegacyPinchKey(FALSE);
    }
#endif
    S->PrevN = n;
    S->PrevM = mot;
    if (mot >= 1) {
        S->PrevId = f[0]->Id;
        S->PrevX = f[0]->X;
        S->PrevY = f[0]->Y;
    }
    /* contacts that left the pad are forgotten */
    for (i = 0; i < PTP_MAX_CONTACTS; i++) {
        if (S->C[i].Used && !S->C[i].Down) {
            S->C[i].Used = 0;
        }
    }
}

/* Separate physical buttons reported with relative motion on a shared port. */
void PtpRelative(PTP_STATE *S, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel)
{
    UCHAR b;

    S->PhysButtons = Buttons;
    if (Buttons) S->TapPossible = 0;
    b = (UCHAR)(S->ClickButtons | S->TapButtons | Buttons);
    if (Dx || Dy || Wheel || b != S->LastButtons) {
        Emit(S, NULL, Dx, Dy, Wheel, 0);
        S->LastButtons = b;
    }
}

/* a frame of contacts decoded by the caller (ptp.h) */
void PtpFrame(PTP_STATE *S, const PTP_TOUCH *T, ULONG N, UCHAR Buttons)
{
    ULONG k;

    SettingsAgain(S);       /* before this frame's button: a press is the new settings' already */
    if (S->Flags & PTP_PAD_CLICKPAD) {
        S->ButtonDown = (UCHAR)(Buttons & 1);
        S->PhysButtons = (UCHAR)(Buttons & 6);
    } else {
        S->ButtonDown = 0;
        S->PhysButtons = (UCHAR)(Buttons & 7);
    }
    for (k = 0; k < PTP_MAX_CONTACTS; k++) {
        S->C[k].Down = 0;
    }
    for (k = 0; k < N && k < PTP_MAX_CONTACTS; k++) {
        PTP_CONTACT *c = Slot(S, T[k].Id);
        if (c == NULL) {
            continue;
        }
        c->Down = 1;
        c->X = T[k].X;
        c->Y = T[k].Y;
    }
    Frame(S, NULL, OsTimeMs());
}

/* A counting pad names every contact in each frame while it is down, so a lift report that was lost (a slow
   machine, a bad line) shows in the next whole frame: that one no longer names the contact. Without this it
   would stay on the pad for ever, and every later finger would count as one more. */
#define PTP_STALE_MS    1000        /* a pad whose fingers move reports far more often than this */

/* The engine sees an empty pad and then the frame's own contacts, which are new ones to it: no jump from a
   finger that is gone, and no tap or swipe made of what was lost. A held pad button stays as it is; one that
   comes down with this frame is read with this frame's fingers, not with none. */
static void Restart(PTP_STATE *S, void *Mouse, ULONG Now, UCHAR None)
{
    PTP_CONTACT named[PTP_MAX_CONTACTS];
    UCHAR button = S->ButtonDown;
    int i;

    UsbMemCpy(named, S->C, sizeof(named));
    for (i = 0; i < PTP_MAX_CONTACTS; i++) S->C[i].Down = 0;
    S->TapPossible = 0;
    if (!S->ClickButtons) S->ButtonDown = 0;
    Frame(S, Mouse, Now);
    /* that was the old touch, timed with this frame; the pad's clock times the new one from here */
    S->ScanSum = S->ScanFrames = S->ScanStill = 0;
    S->ScanLost = None;
    S->ButtonDown = button;
    for (i = 0; i < PTP_MAX_CONTACTS; i++) {
        if (named[i].Used && named[i].Named) UsbMemCpy(&S->C[i], &named[i], sizeof(named[i]));
    }
}

/* Before a new frame's contacts are read. */
static void FrameBegins(PTP_STATE *S)
{
    int i;

    for (i = 0; i < PTP_MAX_CONTACTS; i++) {
        S->C[i].Named = 0;
        S->C[i].Was = (UCHAR)(S->C[i].Used && S->C[i].Down);
    }
}

/* After a whole frame's contacts have been read and ScanFrame has timed it, before the engine sees them. None is
   ScanNone as it was before ScanFrame. Non-zero: a touch that goes on was started afresh, and it is no tap. */
static int FrameNamed(PTP_STATE *S, void *Mouse, ULONG Now, UCHAR None)
{
    int i, lost = 0, fresh = 0, carried = 0;
    int silent;

    if (!S->L.Count.Valid) return 0;    /* such a pad says nothing about which contacts it left out */
    silent = Now - S->FrameMs > PTP_STALE_MS;
    S->FrameMs = Now;
    for (i = 0; i < PTP_MAX_CONTACTS; i++) {
        PTP_CONTACT *c = &S->C[i];

        /* after a silence, a number that turns up far from where it was is another finger */
        if (silent && c->Was && c->Named == 2 && c->Down && !S->ButtonDown && !S->Drag) {
            c->Was = 0;
            lost = 1;
        }
        if (c->Was && !c->Named) lost = 1;
        if (c->Used && c->Named && c->Down) {
            if (c->Was) carried = 1; else fresh = 1;
        }
    }
    if (!lost) return 0;
    if (fresh || !carried) {
        Restart(S, Mouse, Now, None);
        return carried;
    }
    for (i = 0; i < PTP_MAX_CONTACTS; i++) {        /* a finger less: as if its lift had come */
        if (S->C[i].Used && !S->C[i].Named) S->C[i].Down = 0;
    }
    return 0;
}

static LONG ReportCoordinate(const UCHAR *Rep, ULONG Len, const HID_FIELD *F)
{
    LONG value = HidGetField(Rep, Len, F, 0);

    if (F->Min < F->Max) {
        if (value < F->Min) return F->Min;
        if (value > F->Max) return F->Max;
    }
    return value;
}

void PtpReportEpoch(PTP_STATE *S, const UCHAR *Rep, ULONG Len, void *Mouse,
                    ULONG Epoch)
{
    const HID_PTP_LAYOUT *L = &S->L;
    ULONG now = OsTimeMs();
    ULONG count = 0, k;

    if (L->UsesIds) {
        if (Len < 1 || Rep[0] != L->ReportId) {
            return;
        }
        Rep++;
        Len--;
    }
    SettingsAgain(S);
    {
        UCHAR buttons = (UCHAR)((HidGetField(Rep, Len, &L->Button, 0) != 0) |
                                ((HidGetField(Rep, Len, &S->ExtraButtons[0], 0) != 0) << 1) |
                                ((HidGetField(Rep, Len, &S->ExtraButtons[1], 0) != 0) << 2));

        S->ButtonDown = (UCHAR)((S->Flags & PTP_PAD_DIRECT_BUTTON) ? 0 : buttons & 1);
        S->PhysButtons = (UCHAR)(buttons & ((S->Flags & PTP_PAD_DIRECT_BUTTON) ? 7 : 6));
        if (S->PhysButtons) S->TapPossible = 0;
    }
    if (L->Count.Valid) {
        count = (ULONG)HidGetField(Rep, Len, &L->Count, 0);
        if (count != 0) {
            ScanRead(S, Rep, Len);
            FrameBegins(S);
            S->Expect = (USHORT)(count > 0xFFFF ? 0xFFFF : count);  /* a new frame starts */
            S->Seen = 0;
            S->PacketEpoch = Epoch;
        } else if (S->Seen >= S->Expect) {
            /* nothing on the pad any more (or only the button changed) */
            for (k = 0; k < PTP_MAX_CONTACTS; k++) S->C[k].Down = 0;
            S->ActivityEpoch = Epoch;
            ScanRead(S, Rep, Len);
            ScanFrame(S);
            Frame(S, Mouse, now);
            return;
        }
    } else {
        ScanRead(S, Rep, Len);
        S->Expect = (USHORT)L->NFingers;
        S->Seen = 0;
        S->PacketEpoch = Epoch;
    }
    if (S->PacketEpoch != Epoch) S->PacketEpoch = 0;
    for (k = 0; k < L->NFingers && S->Seen < S->Expect; k++) {
        const HID_PTP_FINGER *fg = &L->F[k];
        PTP_CONTACT *c;
        ULONG id = fg->Id.Valid ? (ULONG)HidGetField(Rep, Len, &fg->Id, 0) : k;
        if (!fg->X.Valid || !fg->Tip.Valid) {
            continue;
        }
        S->Seen++;
        c = Slot(S, id);
        if (c == NULL) {
            continue;
        }
        if (L->Count.Valid && c->Named) {
            continue;                   /* numbers are unique in a frame: a repeat is not heard */
        }
        {
            LONG x = ReportCoordinate(Rep, Len, &fg->X);
            LONG y = fg->Y.Valid ? ReportCoordinate(Rep, Len, &fg->Y) : 0;

            c->Named = (UCHAR)(c->Was &&
                               (Magnitude(x, c->X) > AxisSpan(S->MinX, S->MaxX) / 8 ||
                                Magnitude(y, c->Y) > AxisSpan(S->MinY, S->MaxY) / 8) ? 2 : 1);
            c->X = x;
            c->Y = y;
        }
        c->Down = (UCHAR)(HidGetField(Rep, Len, &fg->Tip, 0) != 0);
        if (fg->Conf.Valid && !HidGetField(Rep, Len, &fg->Conf, 0)) {
            c->Down = 0;                                    /* a palm: not a finger */
        }
    }
    if (S->Seen >= S->Expect) {
        S->ActivityEpoch = S->PacketEpoch;
        {
            UCHAR none = S->ScanNone;
            int afresh;

            ScanFrame(S);
            afresh = FrameNamed(S, Mouse, now, none);
            Frame(S, Mouse, now);
            if (afresh) S->TapPossible = 0;
        }
    }
}

void PtpReport(PTP_STATE *S, const UCHAR *Rep, ULONG Len, void *Mouse)
{
    PtpReportEpoch(S, Rep, Len, Mouse, 0);
}

/* timer: ends tap clicks and quiet pinch bursts */
void PtpTick(PTP_STATE *S, void *Mouse)
{
#ifdef RDC_WDM_PINCH
    PinchTimeout(S, OsTimeMs());
#endif
    if (S->TapButtons && !S->Drag && (LONG)(OsTimeMs() - S->TapUntil) >= 0) {
        S->TapButtons = 0;
        S->DragMoved = 0;
        Emit(S, Mouse, 0, 0, 0, 0);
        S->LastButtons = (UCHAR)(S->ClickButtons | S->PhysButtons);
    }
}

BOOLEAN PtpBusy(const PTP_STATE *S)
{
    return (BOOLEAN)(S->TapButtons != 0);
}

#if defined(RDC_NT_STATUS) || defined(PTP_LIVE)
void PtpLive(const PTP_STATE *S, struct rdch_live_row *Row, BOOLEAN Touched)
{
    int i, k;

    Row->x_min = S->MinX;
    Row->x_max = S->MaxX;
    Row->y_min = S->MinY;
    Row->y_max = S->MaxY;
    Row->max_contacts = PTP_MAX_CONTACTS;
    Row->width_mm10 = (rdch_u16)(S->WidthMm10 < 65536 ? S->WidthMm10 : 0);
    Row->height_mm10 = (rdch_u16)(S->HeightMm10 < 65536 ? S->HeightMm10 : 0);
    Row->flags |= RDCH_LV_S_CONTACTS | RDCH_LV_S_HW_BUTTONS;
    if (S->MinX < S->MaxX && S->MinY < S->MaxY) Row->flags |= RDCH_LV_S_RANGE;
    if (S->Flags & PTP_PAD_SEMIMT) Row->flags |= RDCH_LV_S_BOX;
    if (S->Flags & PTP_PAD_CLICKPAD) Row->flags |= RDCH_LV_S_CLICKPAD;
    Row->hw_buttons = (rdch_u32)(S->ButtonDown | S->PhysButtons);
    if (!Touched) return;
    for (i = 0; i < PTP_MAX_CONTACTS; i++) {
        const PTP_CONTACT *c = &S->C[i];

        if (!c->Used || !c->Down) continue;
        ++Row->fingers;
        /* A pad that only counts names one place for each finger. */
        for (k = 0; k < Row->contacts; k++)
            if (Row->c[k].x == c->X && Row->c[k].y == c->Y) break;
        if (k < Row->contacts || k == (int)RDCH_LV_CONTACTS) continue;
        Row->c[k].x = c->X;
        Row->c[k].y = c->Y;
        Row->c[k].id = (rdch_u16)c->Id;
        Row->c[k].flags = RDCH_LV_C_TOUCH | RDCH_LV_C_NO_SCREEN;
        ++Row->contacts;
    }
}
#endif
