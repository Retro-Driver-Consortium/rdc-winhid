/*
 * thidin.c - host test of hidparse.c and hidin.c: the report descriptors of a
 * keyboard, a mouse with a wheel, a precision touch pad, a touch screen and a
 * pen are parsed with HidParse*, and boot keyboard / mouse / digitizer reports
 * go through HidExtAdd and HidExtReport with fake OsKbdInput and OsMouseInput
 * recording what is delivered.  Key make and break, the LED report, the
 * typematic repeat, mouse buttons, motion and wheel, and absolute touch and
 * pen positions are checked.
 *
 * Run through src/nt/test/hosttest.py.
 */
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "ptp.h"
#include "i2chid.h"
#include "hidkeyboard.h"
#include "mtdesc.inc"

static ULONG Now = 1000;
static ULONG PtpPinch;
static ULONG TouchEnable = 1, TouchHoldTime, TouchAction = 6;
static int LockDepth;
static unsigned WorkerWakes;
void UsbMemSet(void *D, int V, ULONG L) { memset(D, V, L); }
void UsbMemCpy(void *D, const void *S, ULONG L) { memcpy(D, S, L); }
int  UsbMemCmp(const void *A, const void *B, ULONG L) { return memcmp(A, B, L); }
ULONG OsTimeMs(void) { return Now; }
ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    if (strcmp(Name, "TouchpadPinch") == 0) return PtpPinch;
    return Default;
}
ULONG OsGetConfig(const char *N, ULONG D)
{
    if (!strcmp(N, "TouchEnable")) return TouchEnable;
    if (!strcmp(N, "TouchHoldTime")) return TouchHoldTime;
    if (!strcmp(N, "TouchZoomCtrlHold")) return 80;
    if (!strcmp(N, "TouchThreeFingerTap")) return TouchAction;
    return D;
}
OS_IRQL OsLock(void) { LockDepth++; return 0; }
void OsUnlock(OS_IRQL Irql) { (void)Irql; LockDepth--; }
void OsWakeWorker(void) { WorkerWakes++; }
void *OsAlloc(ULONG S) { void *p = malloc(S ? S : 1); if (p) UsbMemSet(p, 0, S ? S : 1); return p; }
void OsFree(void *P) { free(P); }
static ULONG LogLevel;
static char *LogText;
static int LogSpace;

static void CaptureLog(ULONG Level, const char *Fmt, va_list Ap)
{
    int n;

    if (LogText == NULL || Level > LogLevel) return;
    n = _vsnprintf(LogText, LogSpace, Fmt, Ap);
    if (n < 0 || n >= LogSpace) {
        fputs("FAIL keyboard trace capture overflow\n", stdout);
        exit(1);
    }
    LogText += n;
    LogSpace -= n;
}

void UsbLog(ULONG Level, const char *Fmt, ...)
{
    va_list ap;

    va_start(ap, Fmt);
    CaptureLog(Level, Fmt, ap);
    va_end(ap);
}

static int fails;
static void chk(int c, const char *what)
{
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}

/* what OsKbdInput / OsMouseInput were handed */
static USB_KEY_EVENT Kev[64];
static ULONG Kn;
static USB_MOUSE_EVENT Mev[64];
static ULONG Mn;
static int MouseLockDepth, KeyLockDepth;
static char OutputOrder[128];
static unsigned Outputs;

void OsKbdInput(const USB_KEY_EVENT *E, ULONG C)
{
    ULONG i;
    KeyLockDepth |= LockDepth;
    for (i = 0; i < C && Kn < 64; i++) {
        OutputOrder[Outputs++] = 'K';
        Kev[Kn++] = E[i];
    }
}

void OsMouseInput(const USB_MOUSE_EVENT *E)
{
    MouseLockDepth |= LockDepth;
    if (Mn < 64) {
        OutputOrder[Outputs++] = E->Wheel ? 'W' : 'M';
        Mev[Mn++] = *E;
    }
}

#ifndef RDC_WDM_PINCH
BOOLEAN RdcLegacyPinchPath(void) { return TRUE; }

BOOLEAN RdcLegacyPinchKey(BOOLEAN Down)
{
    USB_KEY_EVENT key;
    key.MakeCode = 0x1D;
    key.Flags = Down ? UKEY_MAKE : UKEY_BREAK;
    OsKbdInput(&key, 1);
    return TRUE;
}

void RdcLegacyPinchWheel(SHORT Detents)
{
    USB_MOUSE_EVENT mouse;
    memset(&mouse, 0, sizeof(mouse));
    mouse.ButtonFlags = UMOU_WHEEL;
    mouse.Wheel = Detents;
    OsMouseInput(&mouse);
}
#endif

static void Reset(void)
{
    Kn = Mn = Outputs = 0;
    MouseLockDepth = KeyLockDepth = 0;
}

/* the LED callback HidService delivers to */
static UCHAR LedGot;
static int LedCalls;
static void *LedCtxGot;
static int LedStatus;
static int LedFn(void *Ctx, UCHAR HidLeds)
{
    LedCtxGot = Ctx;
    LedGot = HidLeds;
    LedCalls++;
    return LedStatus;
}

static int KbdMake(USHORT Code) { return Kn != 0 && Kev[Kn - 1].MakeCode == Code && Kev[Kn - 1].Flags == UKEY_MAKE; }
static int KbdBreak(USHORT Code) { return Kn != 0 && Kev[Kn - 1].MakeCode == Code && Kev[Kn - 1].Flags == UKEY_BREAK; }

struct mode_switch {
    int Calls, Status;
};

static int SetTouchMode(void *Context, UCHAR Id, const UCHAR *Rep, ULONG Len)
{
    struct mode_switch *mode = (struct mode_switch *)Context;
    mode->Calls++;
    chk(Id == 3 && Len == 3 && Rep[0] == 3 && Rep[1] == 2 && Rep[2] == 0,
        "touch host: Device Mode selects multi-input mode with its report ID");
    return mode->Status;
}

#ifdef PLAT_HIDI_WDM
static ULONG HookMouse, HookKey;

static void TouchMouseHook(void *Context, const USB_MOUSE_EVENT *Event)
{
    (*(ULONG *)Context)++;
    OsMouseInput(Event);
}

static void TouchKeyHook(void *Context, const USB_KEY_EVENT *Event, ULONG Count)
{
    (*(ULONG *)Context) += Count;
    OsKbdInput(Event, Count);
}
#endif

static void *StartTouch(struct mode_switch *Mode)
{
    int status;
    void *h = HidExtTouchStart(mt_report_desc, sizeof(mt_report_desc), SetTouchMode, Mode, &status);
#ifdef PLAT_HIDI_WDM
    if (h != NULL) {
        HookMouse = HookKey = 0;
        HidExtSetMouseOutput(h, TouchMouseHook, &HookMouse);
        HidExtSetKbdOutput(h, TouchKeyHook, &HookKey);
    }
#endif
    return h;
}

struct finger { unsigned X, Y; };

/* The model's two contact slots are followed by scan time and contact count. */
static void TouchReport(void *Handle, const struct finger *Fingers, int Slots, int First, int Count)
{
    UCHAR rep[24] = { 1 };
    int i;

    for (i = 0; i < Slots; i++) {
        UCHAR *slot = rep + 1 + i * 10;
        slot[0] = 7;
        slot[1] = (UCHAR)(First + i);
        slot[2] = (UCHAR)Fingers[i].X;
        slot[3] = (UCHAR)(Fingers[i].X >> 8);
        slot[4] = (UCHAR)Fingers[i].Y;
        slot[5] = (UCHAR)(Fingers[i].Y >> 8);
    }
    rep[23] = (UCHAR)Count;
    HidExtReport(Handle, rep, sizeof(rep));
}

static int TouchPointer(ULONG Index, unsigned X, unsigned Y, USHORT Flags, SHORT Wheel, SHORT Pan)
{
    return Index < Mn && Mev[Index].Absolute && Mev[Index].X == (LONG)(65535UL * X / 32767UL) &&
           Mev[Index].Y == (LONG)(65535UL * Y / 32767UL) && Mev[Index].ButtonFlags == Flags &&
           Mev[Index].Wheel == Wheel && Mev[Index].Pan == Pan;
}

static void TouchWorkerTick(void)
{
    HidTick();
#ifndef PLAT_HIDI_WDM
    HidService();
#endif
}

static void TouchHostInput(void)
{
    static const struct finger tap = { 1000, 2000 }, third = { 14000, 6000 };
    static const struct finger pair[] = { { 4000, 6000 }, { 9000, 6000 } };
    static const struct finger spread[] = { { 2000, 6000 }, { 11000, 6000 } };
    static const struct finger scroll[] = { { 6000, 9000 }, { 11000, 9000 } };
    static const UCHAR mouse[] = { 4, 1, 1, 0, 2, 0 };
    int status;
    UCHAR touch_on, manual_off, kinds = 0;
    const char *first_key, *wheel, *last_key;
    struct mode_switch mode = { 0, I2C_OK };
    HID_MOUSE_LAYOUT digi;
    void *h;

    TouchEnable = 0;
    h = StartTouch(&mode);
    chk(h == NULL && mode.Calls == 0, "touch host: disabled leaves Device Mode alone");
    HidExtRemove(h);
    h = HidExtI2cPointerStart(mt_report_desc, sizeof(mt_report_desc), SetTouchMode, &mode,
                             NULL, NULL, &status, &touch_on, &kinds, &manual_off);
    chk(!h && !touch_on && manual_off,
        "touch host: I2C descriptor discovery reports the disabled setting");
    TouchEnable = 1;

    mode.Status = I2C_ERR;
    chk(HidParseMouse(mt_report_desc, sizeof(mt_report_desc), &digi) == USB_OK,
        "touch host: fallback parses the mouse collection from the same descriptor");
    h = HidExtI2cPointerStart(mt_report_desc, sizeof(mt_report_desc), SetTouchMode, &mode,
                            &digi, NULL, &status, &touch_on, NULL, NULL);
    chk(h != NULL && !touch_on && status == I2C_ERR && mode.Calls == 1 && HidMouseCount() == 1,
        "touch host: failed mode switch attaches one legacy pointer");
    Reset();
    HidExtReport(h, mouse, sizeof(mouse));
    chk(Mn == 1 && Mev[0].Absolute && Mev[0].X == 2 && Mev[0].Y == 4 &&
        Mev[0].ButtonFlags == UMOU_LEFT_DOWN, "touch host: fallback delivers the mouse collection");
    HidExtRemove(h);

    mode.Status = I2C_NOT_READY;
    h = HidExtI2cPointerStart(mt_report_desc, sizeof(mt_report_desc), SetTouchMode, &mode,
                            &digi, NULL, &status, &touch_on, NULL, NULL);
    chk(h == NULL && !touch_on && status == I2C_NOT_READY && HidMouseCount() == 0,
        "touch host: retry does not attach the legacy pointer");
    mode.Calls--;

    mode.Status = I2C_ERR;
    h = HidExtTouchStart(pen_report_desc, sizeof(pen_report_desc), SetTouchMode, &mode, &status);
    chk(h != NULL && status == I2C_OK && mode.Calls == 1,
        "touch host: pen without Device Mode attaches without a write");
    HidExtRemove(h);

    mode.Status = I2C_OK;
    h = StartTouch(&mode);
    chk(h != NULL && mode.Calls == 2, "touch host: successful mode switch attaches the host");
    if (h == NULL) return;
    Reset();
    HidExtReport(h, mouse, sizeof(mouse));
    chk(Mn == 0, "touch host: mouse mode report is ignored after switching");
    Now = 1000;
    TouchReport(h, &tap, 1, 1, 1);
    chk(Mn == 1 && TouchPointer(0, 1000, 2000, 0, 0, 0),
        "touch host: touch down moves the absolute pointer without clicking");
    chk(MouseLockDepth == 0 && LockDepth == 0, "touch host: report delivers pointer output with the lock released");
    Now += 50;
    TouchReport(h, NULL, 0, 0, 0);
    chk(Mn == 2 && TouchPointer(1, 1000, 2000, UMOU_LEFT_DOWN, 0, 0),
        "touch host: tap presses left at the absolute contact position");
    Now += 29;
    TouchWorkerTick();
    chk(Mn == 2, "touch host: tap button stays down until the release deadline");
    Now++;
#ifndef PLAT_HIDI_WDM
    WorkerWakes = 0;
    HidTick();
    chk(Mn == 2 && WorkerWakes == 1, "touch host: DPC wakes the worker without delivering touch output");
    HidService();
#else
    TouchWorkerTick();
#endif
    chk(Mn == 3 && TouchPointer(2, 1000, 2000, UMOU_LEFT_UP, 0, 0),
        "touch host: tick releases left at the absolute contact position");
    chk(MouseLockDepth == 0 && LockDepth == 0, "touch host: tick delivers pointer output with the lock released");

    Reset();
    Now += 1000;
    TouchReport(h, pair, 2, 1, 2);
    Now += 20;
    TouchReport(h, scroll, 2, 1, 2);
    chk(Mn == 2 && TouchPointer(1, 4000, 6000, UMOU_WHEEL, 2, -1),
        "touch host: scroll preserves both signed detent fields");
    TouchReport(h, NULL, 0, 0, 0);

    Reset();
    Now += 1000;
    TouchReport(h, pair, 2, 1, 2);
    Now += 20;
    TouchReport(h, spread, 2, 1, 2);
    chk(Kn == 1 && KbdMake(0x1D), "touch host: pinch makes Ctrl");
    Now += 150;
    TouchWorkerTick();
    chk(Mn != 0 && TouchPointer(Mn - 1, 4000, 6000, UMOU_WHEEL, 4, 0) && Kn == 1,
        "touch host: pinch emits wheel detents while Ctrl is down");
    Now += 10;
    TouchReport(h, NULL, 0, 0, 0);
    Now += 79;
    TouchWorkerTick();
    chk(Kn == 1, "touch host: Ctrl stays down until TouchZoomCtrlHold expires");
    Now++;
    TouchWorkerTick();
    chk(Kn == 2 && KbdBreak(0x1D), "touch host: pinch releases Ctrl on the configured tick");
    first_key = memchr(OutputOrder, 'K', Outputs);
    wheel = memchr(OutputOrder, 'W', Outputs);
    last_key = first_key ? memchr(first_key + 1, 'K', Outputs - (first_key + 1 - OutputOrder)) : NULL;
    chk(first_key && wheel && last_key && first_key < wheel && wheel < last_key,
        "touch host: Ctrl make and break surround wheel output");
    chk(KeyLockDepth == 0 && MouseLockDepth == 0, "touch host: pinch output runs outside the lock");

    Reset();
    Now += 1000;
    TouchReport(h, pair, 2, 1, 3);
    Now++;
    TouchReport(h, &third, 1, 3, 0);
    Now += 49;
    TouchReport(h, NULL, 0, 0, 0);
    Now += 40;
    TouchWorkerTick();
    chk(Kn == 2 && Kev[1].MakeCode == 0x4B && Kev[1].Flags == (UKEY_MAKE | UKEY_E0),
        "touch host: three-finger action makes an extended key");
    HidExtRemove(h);
    chk(Kn == 4 && Kev[2].MakeCode == 0x4B && Kev[2].Flags == (UKEY_BREAK | UKEY_E0) &&
        KbdBreak(0x38), "touch host: removal breaks the extended key and Alt");
#ifdef PLAT_HIDI_WDM
    chk(HookKey == 6 && HookMouse != 0, "touch host: WDM routes key and pointer events to their hooks");
#endif

    h = StartTouch(&mode);
    if (h == NULL) return;
    Reset();
    TouchReport(h, &tap, 1, 1, 1);
    Now += 50;
    TouchReport(h, NULL, 0, 0, 0);
    HidExtTouchReset(h);
    chk(Mn == 3 && TouchPointer(2, 1000, 2000, UMOU_LEFT_UP, 0, 0) && MouseLockDepth == 0,
        "touch host: reset releases the button outside the lock");
    TouchReport(h, &tap, 1, 1, 1);
    Now += 50;
    TouchReport(h, NULL, 0, 0, 0);
    HidExtRemove(h);
    chk(Mn == 5 && TouchPointer(4, 1000, 2000, UMOU_LEFT_UP, 0, 0) && HidMouseCount() == 0,
        "touch host: removal releases the held button at the last absolute position");
}

/* the boot keyboard report descriptor (modifiers, 6 key array, 5 LEDs) */
static const UCHAR KbdDesc[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07,
    0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
    0xC0
};

/* a 5 button mouse with X, Y and a wheel */
static const UCHAR MouseDesc[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01, 0x95, 0x05, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38,
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
    0xC0, 0xC0
};

/* A signed 16-bit mouse: X has a four-byte usage in a physical
   collection, Y and the wheel are directly under the application. */
static const UCHAR WideMouseDesc[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x16, 0x00, 0xFC, 0x25, 0xFF, 0x75, 0x10, 0x95, 0x01,
    0x0B, 0x30, 0x00, 0x01, 0x00, 0x81, 0x06, 0xC0,
    0x09, 0x31, 0x09, 0x38, 0x95, 0x02, 0x81, 0x06, 0xC0
};

/* a precision touch pad: one finger (tip, X, Y) */
static const UCHAR PtpDesc[] = {
    0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x81, 0x02,
    0xC0, 0xC0
};

/* Hybrid touchpad with no Scan Time or physical extents. Usage 0x55
 * has logical maximum 10, and ID 3 carries the latency-mode feature.
 * Each button is a separate variable Input item. */
static const UCHAR PtpHybridDesc[] = {
    0x05,0x0D, 0x09,0x05, 0xA1,0x01, 0x85,0x01,
    0x09,0x22, 0xA1,0x02,
    0x09,0x42, 0x15,0x00, 0x25,0x01, 0x75,0x08, 0x95,0x01, 0x81,0x02,
    0x09,0x51, 0x25,0x0F, 0x81,0x02,
    0x05,0x01, 0x09,0x30, 0x09,0x31, 0x26,0xE8,0x03, 0x75,0x10, 0x95,0x02, 0x81,0x02,
    0xC0,
    0x05,0x0D, 0x09,0x54, 0x25,0x0A, 0x75,0x08, 0x95,0x01, 0x81,0x02,
    0x05,0x09, 0x09,0x01, 0x25,0x01, 0x75,0x01, 0x81,0x02,
    0x09,0x02, 0x81,0x02, 0x09,0x03, 0x81,0x02,
    0x75,0x05, 0x81,0x01,
    0x05,0x0D, 0x85,0x02, 0x09,0x55, 0x25,0x0A, 0x75,0x08, 0xB1,0x02,
    0x09,0x59, 0x25,0x02, 0xB1,0x02,
    0x85,0x03, 0x09,0x60, 0x25,0x01, 0xB1,0x02,
    0xC0,
    0x09,0x0E, 0xA1,0x01, 0x85,0x04,
    0x09,0x52, 0x25,0x03, 0xB1,0x02, 0xC0
};

static void PrecisionPad(void)
{
    PTP_STATE state;
    HID_PTP_LAYOUT layout;
    PTP_HID_BUTTONS buttons;
    const UCHAR clickPadFeature[] = { 10, 0 };
    const UCHAR separateFeature[] = { 10, 2 };
    LONG clickPad, separate;
    UCHAR report[] = {1, 1, 0, 40, 0, 80, 0, 10, 0};
    UCHAR first[] = {1, 1, 0, 0, 0, 250, 0, 2, 0};
    UCHAR second[] = {1, 1, 1, 0, 0, 550 & 255, 550 >> 8, 0, 0};
    UCHAR mode[8];
    ULONG i;
    void *mouse;

    if (PtpParse(PtpHybridDesc, sizeof(PtpHybridDesc), &layout, &buttons) != USB_OK) {
        chk(0, "PTP hybrid descriptor parses");
        return;
    }
    chk(PtpModeReport(&layout, mode, sizeof(mode)) == 2 && mode[0] == 4 && mode[1] == 3,
        "PTP latency-mode feature leaves Input Mode on its own report");
    clickPad = HidGetField(clickPadFeature, sizeof(clickPadFeature), &buttons.PadType, 0);
    separate = HidGetField(separateFeature, sizeof(separateFeature), &buttons.PadType, 0);
    chk(buttons.PadType.Valid && buttons.PadType.ReportId == 2 &&
        buttons.PadTypeBits == 16 && clickPad == 0 && separate == 2,
        "PTP Pad Type follows Contact Count Maximum in the feature report");
    mouse = HidExtAdd(HID_EXT_MOUSE, NULL, NULL, NULL);
    PtpInitHid(&state, &layout, &buttons, clickPad);
    first[7] = 2;
    second[1] = 0;
    PtpReportEpoch(&state, first, sizeof(first), mouse, 1);
    PtpReportEpoch(&state, second, sizeof(second), mouse, 2);
    chk(state.PrevN == 1 && state.ActivityEpoch == 0,
        "PTP hybrid contact from old epoch remains disqualified with an inactive continuation");
    PtpInitHid(&state, &layout, &buttons, clickPad);
    second[1] = 1;
    for (i = 0; i < 10; i++) {
        report[2] = (UCHAR)i;
        PtpReport(&state, report, sizeof(report), mouse);
        report[7] = 0;
    }
    chk(state.PrevN == 10 && state.C[9].Down && state.C[9].Id == 9,
        "PTP Contact Count Maximum 10 accepts all ten hybrid contacts");

    PtpInitHid(&state, &layout, &buttons, clickPad);
    Reset();
    report[7] = 1;
    PtpReport(&state, report, sizeof(report), mouse);
    Now += 10;
    report[7] = 0;
    PtpReport(&state, report, sizeof(report), mouse);
    Now += 300;
    PtpTick(&state, mouse);
    chk(Mn == 2 && Mev[0].ButtonFlags == UMOU_LEFT_DOWN && Mev[1].ButtonFlags == UMOU_LEFT_UP,
        "PTP without Scan Time taps using host time");

    PtpInitHid(&state, &layout, &buttons, clickPad);
    Reset();
    chk(state.RangeX == 1000 && state.RangeY == 1000,
        "PTP without physical size preserves the logical coordinate ranges");
    report[8] = 2;
    PtpReport(&state, report, sizeof(report), mouse);
    report[8] = 4;
    PtpReport(&state, report, sizeof(report), mouse);
    report[8] = 0;
    PtpReport(&state, report, sizeof(report), mouse);
    chk(Mn == 3 && Mev[0].ButtonFlags == UMOU_RIGHT_DOWN &&
        Mev[1].ButtonFlags == (UMOU_RIGHT_UP | UMOU_MIDDLE_DOWN) &&
        Mev[2].ButtonFlags == UMOU_MIDDLE_UP, "PTP separate buttons 2 and 3 report right and middle");
    PtpInitHid(&state, &layout, &buttons, clickPad);
    Reset();
    second[8] = 1;
    PtpReport(&state, first, sizeof(first), mouse);
    PtpReport(&state, second, sizeof(second), mouse);
    chk(Mn == 1 && Mev[0].ButtonFlags == UMOU_RIGHT_DOWN,
        "PTP ClickPad with three buttons: two-finger click is right");
    second[8] = 0;
    PtpReport(&state, first, sizeof(first), mouse);
    PtpReport(&state, second, sizeof(second), mouse);
    PtpInitHid(&state, &layout, &buttons, clickPad);
    Reset();
    report[7] = 1;
    report[3] = 900 & 255;
    report[4] = 900 >> 8;
    report[5] = 900 & 255;
    report[6] = 900 >> 8;
    report[8] = 1;
    PtpReport(&state, report, sizeof(report), mouse);
    chk(Mn == 1 && Mev[0].ButtonFlags == UMOU_RIGHT_DOWN,
        "PTP ClickPad with three buttons: bottom-right corner is right");
    report[8] = 5;
    PtpReport(&state, report, sizeof(report), mouse);
    chk(Mn == 2 && Mev[1].ButtonFlags == UMOU_MIDDLE_DOWN,
        "PTP ClickPad: physical middle can be pressed while the corner holds right");
    report[8] = 0;
    PtpReport(&state, report, sizeof(report), mouse);

    PtpInitHid(&state, &layout, &buttons, separate);
    Reset();
    second[8] = 1;
    PtpReport(&state, first, sizeof(first), mouse);
    PtpReport(&state, second, sizeof(second), mouse);
    chk(Mn == 1 && Mev[0].ButtonFlags == UMOU_LEFT_DOWN,
        "PTP Pad Type 2: physical button 1 is left with two fingers down");
    second[8] = 6;
    PtpReport(&state, first, sizeof(first), mouse);
    PtpReport(&state, second, sizeof(second), mouse);
    chk(Mn == 2 && Mev[1].ButtonFlags == (UMOU_LEFT_UP | UMOU_RIGHT_DOWN | UMOU_MIDDLE_DOWN),
        "PTP Pad Type 2: physical buttons 2 and 3 are right and middle");
    second[8] = 0;
    PtpReport(&state, first, sizeof(first), mouse);
    PtpReport(&state, second, sizeof(second), mouse);

    PtpPinch = 1;
    PtpInitHid(&state, &layout, &buttons, clickPad);
    Reset();
    PtpReport(&state, first, sizeof(first), mouse);
    PtpReport(&state, second, sizeof(second), mouse);
    /* 170 of 1000 Y units on a 60 mm pad is just over 10 mm. */
    first[5] = 165;
    second[5] = 635 & 255;
    second[6] = 635 >> 8;
    PtpReport(&state, first, sizeof(first), mouse);
    PtpReport(&state, second, sizeof(second), mouse);
    chk(Mn == 1 && Mev[0].Wheel == 2 && Kn == 2 && KbdBreak(0x1D) &&
        Kev[0].MakeCode == 0x1D && Kev[0].Flags == UKEY_MAKE &&
        Outputs == 3 && memcmp(OutputOrder, "KWK", 3) == 0,
        "PTP without physical size uses 60 mm height for pinch");
    PtpPinch = 0;
    layout.F[0].X.Max = layout.F[0].X.Min;
    layout.F[0].Y.Max = layout.F[0].Y.Min;
    PtpInitHid(&state, &layout, &buttons, clickPad);
    chk(state.RangeX == 1 && state.RangeY == 1, "PTP clamps zero HID logical ranges");
    HidExtRemove(mouse);
}

/* a touch screen: tip (then padding to a byte), 8 bit X and Y, report id 2 */
static const UCHAR TouchDesc[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x75, 0x07, 0x95, 0x01, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x81, 0x02,
    0xC0, 0xC0
};

/* a pen: tip, in range and barrel (then padding), 8 bit X and Y, report id 3 */
static const UCHAR PenDesc[] = {
    0x05, 0x0D, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x20, 0xA1, 0x02,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x32, 0x81, 0x02,
    0x09, 0x44, 0x81, 0x02,
    0x75, 0x05, 0x95, 0x01, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x81, 0x02,
    0xC0, 0xC0
};

/* A relative mouse with a right button, report id 4. */
static const UCHAR MixedMouseDesc[] = {
    0x05, 1, 0x09, 2, 0xA1, 1, 0x85, 4,
    0x05, 9, 0x09, 2, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 1, 0x81, 2,
    0x75, 7, 0x81, 1,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F,
    0x75, 8, 0x95, 2, 0x81, 6, 0xC0
};

static void MixedPointer(void)
{
    static const UCHAR mouse_report[] = {4, 1, 7, 9};
    static const UCHAR touch_report[] = {2, 1, 100, 200};
    UCHAR desc[sizeof(MixedMouseDesc) + sizeof(TouchDesc)];
    HID_MOUSE_LAYOUT mouse, touch;
    int touch_first, first, second;
    void *h;

    for (touch_first = 0; touch_first <= 1; ++touch_first) {
        UsbMemCpy(desc + (touch_first ? sizeof(TouchDesc) : 0), MixedMouseDesc, sizeof(MixedMouseDesc));
        UsbMemCpy(desc + (touch_first ? 0 : sizeof(MixedMouseDesc)), TouchDesc, sizeof(TouchDesc));
        first = HidParseMouse(desc, sizeof(desc), &mouse);
        chk(first == USB_OK && mouse.Kind == HID_PTR_MOUSE && mouse.ReportId == 4,
            "mixed pointer: mouse is the primary report");
        if (first != USB_OK) continue;
        second = HidParseMouse2(desc, sizeof(desc), &mouse, &touch);
        chk(second == USB_OK && touch.Kind == HID_PTR_DIGITIZER && touch.ReportId == 2,
            touch_first ? "mixed pointer: touch-first report parses" : "mixed pointer: mouse-first report parses");
        if (second != USB_OK) continue;

        h = HidExtAdd(HID_EXT_MOUSE, &mouse, NULL, NULL);
        chk(h != NULL, "mixed pointer: mouse attaches");
        if (h == NULL) continue;
        HidExtSecond(h, &touch);
        Reset();
        HidExtReport(h, mouse_report, sizeof(mouse_report));
        chk(Mn == 1 && !Mev[0].Absolute && Mev[0].X == 7 && Mev[0].Y == 9 &&
            (Mev[0].ButtonFlags & UMOU_RIGHT_DOWN), "mixed pointer: relative motion and right button");
        Reset();
        HidExtReport(h, touch_report, sizeof(touch_report));
        chk(Mn == 1 && Mev[0].Absolute && Mev[0].X > 0 && Mev[0].Y == 2 * Mev[0].X &&
            (Mev[0].ButtonFlags & UMOU_LEFT_DOWN), "mixed pointer: absolute motion and tip down");
        HidExtRemove(h);
    }

    first = HidParseMouse(MixedMouseDesc, sizeof(MixedMouseDesc), &mouse);
    chk(first == USB_OK && HidParseMouse2(MixedMouseDesc, sizeof(MixedMouseDesc), &mouse, &touch) == USB_ERR_PARAM,
        "mixed pointer: mouse-only descriptor has no second layout");

    /* The last iteration put the touch collection at offset zero. */
    desc[7] = 4;    /* Share the mouse report id. */
    first = HidParseMouse(desc, sizeof(desc), &mouse);
    chk(first == USB_OK && HidParseMouse2(desc, sizeof(desc), &mouse, &touch) == USB_ERR_PARAM,
        "mixed pointer: shared report ID has no second layout");

    desc[7] = 2;
    desc[3] = 5;    /* Digitizers page, Touch Pad application. */
    first = HidParseMouse(desc, sizeof(desc), &mouse);
    chk(first == USB_OK && HidParseMouse2(desc, sizeof(desc), &mouse, &touch) == USB_ERR_PARAM,
        "mixed pointer: touch pad has no second layout");
}

static void WideMouse(void)
{
    HID_MOUSE_LAYOUT mouse;
    const UCHAR report[] = { 0xD4, 0xFE, 0xFB, 0xFF, 0x70, 0xFE };
    int parsed = HidParseMouse(WideMouseDesc, sizeof(WideMouseDesc), &mouse);
    void *h;

    chk(parsed == USB_OK && mouse.X.Signed && mouse.X.Min == -1024 && mouse.X.Max == -1,
        "wide mouse: four-byte X usage, outer Y and signed logical limits");
    if (parsed != USB_OK) return;

    h = HidExtAdd(HID_EXT_MOUSE, &mouse, NULL, NULL);
    Reset();
    HidExtReport(h, report, sizeof(report));
    chk(Mn == 1 && Mev[0].X == -300 && Mev[0].Y == -5 && Mev[0].Wheel == -400,
        "wide mouse: signed 16-bit motion and wheel");
    HidExtRemove(h);
}

#ifdef PLAT_HIDI_WDM
static void RepeatOutput(void *Context, const USB_KEY_EVENT *Events, ULONG Count)
{
    ULONG *makes = (ULONG *)Context;
    ULONG i;

    for (i = 0; i < Count; i++)
        if (Events[i].MakeCode == 0x1E && Events[i].Flags == UKEY_MAKE) (*makes)++;
}

static void RepeatOwner(void)
{
    ULONG makes = 0;
    UCHAR press[8] = { 0, 0, 4 }, release[8] = { 0 };
    void *other = HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);
    void *owner = HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);

    chk(other != NULL && owner != NULL, "two repeat keyboard fixtures attach");
    if (!other || !owner) return;
    HidExtSetKbdOutput(owner, RepeatOutput, &makes);
    HidExtReport(other, press, sizeof(press));
    HidExtReport(owner, press, sizeof(press));
    HidExtReport(other, release, sizeof(release));
    Now += 1000;
    HidTick();
    chk(makes == 2, "other keyboard releasing the same usage preserves the owner's repeat");
    HidExtRemove(other);
    Now += 1000;
    HidTick();
    chk(makes == 3, "removing a nonowner preserves the owner's repeat");
    HidExtRemove(owner);
    Now += 1000;
    HidTick();
    chk(makes == 3, "removing the repeat owner stops repeat delivery");
}
#endif

static void RepeatPolicy(void)
{
    UCHAR a[8] = { 0, 0, 4 }, b[8] = { 0, 0, 5 }, up[8] = { 0 };
    void *first = HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);
    void *second = HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);

    chk(first != NULL && second != NULL, "repeat policy sources attach");
    if (!first || !second) {
        HidExtRemove(first);
        HidExtRemove(second);
        return;
    }
    HidSetTypematic(100, 50);
    HidSetTypematic(99, 51);
    HidExtReport(first, a, sizeof(a));
    HidExtReport(second, a, sizeof(a));
    HidExtReport(first, up, sizeof(up));
    Reset();
    Now += 99;
    HidTick();
    chk(Kn == 0, "repeat delay honors minimum and rejects lower values");
    Now++;
    HidTick();
#ifdef PLAT_HIDI_WDM
    chk(Kn == 1 && KbdMake(0x1E), "WDM repeats after another source releases");
#else
    chk(Kn == 0, "legacy release from another source cancels the global usage");
#endif
    HidExtReport(second, up, sizeof(up));
    Reset();
    Now += 20;
    HidTick();
    chk(Kn == 0, "release stops repeat until another make");

    HidExtReport(first, b, sizeof(b));
    Reset();
    Now += 100;
    HidTick();
    chk(Kn == 1 && KbdMake(0x30), "new make hands repeat to the other source");
    Now += 19;
    HidTick();
    chk(Kn == 1, "repeat period honors maximum rate and rejects higher values");
    Now++;
    HidTick();
    chk(Kn == 2 && KbdMake(0x30), "repeat fires at the configured maximum rate");
    HidExtReport(first, up, sizeof(up));

    HidSetTypematic(2000, 2);
    HidSetTypematic(2001, 1);
    HidExtReport(second, a, sizeof(a));
    Reset();
    Now += 1999;
    HidTick();
    chk(Kn == 0, "repeat delay honors maximum and rejects higher values");
    Now++;
    HidTick();
    chk(Kn == 1 && KbdMake(0x1E), "repeat fires at maximum delay");
    Now += 499;
    HidTick();
    chk(Kn == 1, "repeat period honors minimum rate and rejects lower values");
    Now++;
    HidTick();
    chk(Kn == 2 && KbdMake(0x1E), "repeat fires at minimum rate");
    HidExtRemove(first);
    HidExtRemove(second);
    HidSetTypematic(500, 30);
}

static void KeyboardLog(char *Text, int Space, UCHAR Mod, UCHAR Key, USHORT Scan)
{
    UCHAR boot[8] = {0};
    ULONG saved = Now;
    void *h = HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);

    chk(h != NULL, "keyboard trace: keyboard attached");
    if (!h) return;
    Now = 1000;
    Reset();
    LogLevel = LOG_TRACE;
    LogText = Text;
    LogSpace = Space;
    boot[0] = Mod;
    boot[2] = Key;
    HidExtReport(h, boot, sizeof(boot));
    Now += 600;
    HidTick();
    chk(Kn == 3 && Kev[2].MakeCode == Scan && Kev[2].Flags == UKEY_MAKE,
        "keyboard trace: typematic make reached the keyboard output");
    UsbMemSet(boot, 0, sizeof(boot));
    HidExtReport(h, boot, sizeof(boot));
    LogText = NULL;
    HidExtRemove(h);
    Now = saved;
}

static void TestKeyboardLog(void)
{
    char first[512] = "", second[512] = "";

    KeyboardLog(first, sizeof(first), 0x02, 0x04, 0x1e);
    KeyboardLog(second, sizeof(second), 0x20, 0x05, 0x30);
    chk(strstr(first, "kbd report") != NULL && strstr(second, "kbd report") != NULL,
        "keyboard trace: both captures contain a report line");
    chk(strcmp(first, second) == 0, "keyboard trace: different keys produce identical log text");
}

#ifdef TEST_I2C_STATUS
#ifndef MAXULONG
#define MAXULONG 0xffffffffUL
#endif
#define SetTouchMode BridgeSetTouchMode
#include "i2chid.c"
#undef SetTouchMode

static ULONG ConsoleEpoch = 1;
static int ModeResult = I2C_OK;
static UCHAR Combined[sizeof(mt_report_desc) + sizeof(pen_report_desc) + sizeof(KbdDesc) + 2];
static ULONG CombinedLen;
static UCHAR HidDescriptor[30] = {
    30, 0, 0, 1, 0, 0,
    0x20, 0, 4, 0, 64, 0, 0, 0, 0, 0, 0x44, 0, 0x48, 0
};

ULONG NtStatusConsoleEpoch(ULONG *Session)
{
    if (Session) *Session = ConsoleEpoch;
    return ConsoleEpoch;
}

int UsbFormat(char *Buf, int Size, const char *Fmt, ...)
{
    va_list ap;
    int result;

    va_start(ap, Fmt);
    result = _vsnprintf(Buf, Size, Fmt, ap);
    va_end(ap);
    return result;
}

void OsSleepMs(ULONG Ms) { Now += Ms; }
BOOLEAN WdmHidPadRouted(void *Context) { return Context != NULL; }
void WdmHidMouse(void *Context, const USB_MOUSE_EVENT *Event)
{ (void)Context; OsMouseInput(Event); }
void WdmHidKeyboard(void *Context, const USB_KEY_EVENT *Events, ULONG Count)
{ (void)Context; OsKbdInput(Events, Count); }

static int BridgeWrite(I2C_TARGET *Target, const UCHAR *Buf, ULONG Len)
{ (void)Target; return Len > 4 && Buf[3] == 3 ? ModeResult : I2C_OK; }
static int BridgeRead(I2C_TARGET *Target, BOOLEAN Fast, UCHAR *Buf, ULONG Len)
{ (void)Target; (void)Fast; UsbMemSet(Buf, 0, Len); return I2C_OK; }
static int BridgeReg(I2C_TARGET *Target, BOOLEAN Fast, const UCHAR *Reg, ULONG RegLen,
                     UCHAR *Buf, ULONG Len)
{
    (void)Target;
    (void)Fast;
    if (RegLen != 2) return I2C_ERR;
    if (Reg[0] == 0x20 && Len == CombinedLen) UsbMemCpy(Buf, Combined, Len);
    else if (Reg[0] == 1 && Len == sizeof(HidDescriptor)) UsbMemCpy(Buf, HidDescriptor, Len);
    else return I2C_ERR;
    return I2C_OK;
}
static int BridgeEval(I2C_TARGET *Target, I2C_METHOD Method, I2C_METHOD_RESULT *Result)
{ (void)Target; (void)Method; (void)Result; return I2C_NO_TARGET; }
static int BridgeGpio(I2C_TARGET *Target, I2C_GPIO_OP Op, BOOLEAN *Value)
{ (void)Target; (void)Op; (void)Value; return I2C_NO_TARGET; }
static int BridgePoll(I2C_TARGET *Target, I2C_POLL_OP Op, UCHAR *Buf, ULONG Len)
{ (void)Target; (void)Op; (void)Buf; (void)Len; return I2C_IDLE; }
static int BridgeState(I2C_TARGET *Target)
{ (void)Target; return I2C_OK; }
static void BridgeClose(I2C_TARGET *Target)
{ (void)Target; }

static unsigned BridgeLedWrites;
static int BridgeLedResult;
static int BridgeLedCommand;

static int BridgeLedWrite(I2C_TARGET *Target, const UCHAR *Buf, ULONG Len)
{
    static const UCHAR expected[] = {0x34, 0x12, 3, 0, 2};
    static const UCHAR command[] = {0x78, 0x56, 0x20, 3, 0xbc, 0x9a, 3, 0, 2};
    const UCHAR *wire = BridgeLedCommand ? command : expected;
    ULONG size = BridgeLedCommand ? sizeof(command) : sizeof(expected);
    (void)Target;
    chk(Len == size && !memcmp(Buf, wire, size),
        "I2C LED retry sends the descriptor-derived Caps Lock report");
    BridgeLedWrites++;
    return BridgeLedResult;
}

static void BridgeLeds(int CommandReport)
{
    const I2C_BUS *saved = Bus;
    I2C_BUS bus;
    I2C_HID h;
    UCHAR attempts;
    unsigned wakes, i;

    UsbMemSet(&bus, 0, sizeof(bus));
    UsbMemSet(&h, 0, sizeof(h));
    bus.Write = BridgeLedWrite;
    BridgeLedCommand = CommandReport;
    h.OutReg = CommandReport ? 0 : 0x1234;
    h.CmdReg = 0x5678;
    h.DataReg = 0x9abc;
    h.MaxOut = 5;
    if (HidParseKeyboard(KbdDesc, sizeof(KbdDesc), &h.KL) != USB_OK) {
        chk(0, "I2C LED fixture parses the keyboard descriptor");
        return;
    }
    h.Kbd = HidExtAddKeyboard(LedOut, &h);
    if (h.Kbd == NULL) {
        chk(0, "I2C LED fixture attaches the keyboard");
        return;
    }
    Bus = &bus;
    HidSetLeds(ULED_CAPS);
    wakes = WorkerWakes;
    BridgeLedWrites = 0;
    BridgeLedResult = I2C_NOT_READY;
    HidService();
    chk(BridgeLedWrites == 1 && WorkerWakes == wakes + 1 &&
        HidExtLedResult(h.Kbd, &attempts) == I2C_NOT_READY && attempts == 1,
        "I2C LED failure requests a later pass and preserves status");
    BridgeLedResult = I2C_OK;
    HidService();
    HidService();
    chk(BridgeLedWrites == 2 && HidExtLedResult(h.Kbd, &attempts) == I2C_OK &&
        attempts == 2, "I2C LED success stops retry");

    HidExtRemove(h.Kbd);
    h.Kbd = HidExtAddKeyboard(LedOut, &h);
    chk(h.Kbd != NULL, "I2C LED fixture reattaches the keyboard");
    if (h.Kbd != NULL) {
        BridgeLedWrites = 0;
        BridgeLedResult = I2C_ERR;
        for (i = 0; i < 5; i++) HidService();
        chk(BridgeLedWrites == 3 && HidExtLedResult(h.Kbd, &attempts) == I2C_ERR &&
            attempts == 3, "I2C LED retries stop after three attempts");
        HidExtRemove(h.Kbd);
    }
    HidSetLeds(0);
    Bus = saved;
}

static void BridgeMixedPointer(void)
{
    static const UCHAR mouse[] = {6, 0, 4, 0, 7, 9};
    static const UCHAR touch[] = {6, 0, 2, 1, 100, 200};
    static const UCHAR lift[] = {6, 0, 2, 0, 100, 200};
    const I2C_BUS *saved = Bus;
    I2C_BUS bridge;
    int touch_first;

    UsbMemSet(&bridge, 0, sizeof(bridge));
    bridge.Write = BridgeWrite;
    bridge.Read = BridgeRead;
    bridge.WriteRead = BridgeReg;
    bridge.Gpio = BridgeGpio;
    Bus = &bridge;
    for (touch_first = 0; touch_first <= 1; ++touch_first) {
        I2C_HID h;

        UsbMemCpy(Combined + (touch_first ? 0 : sizeof(MixedMouseDesc)), TouchDesc, sizeof(TouchDesc));
        UsbMemCpy(Combined + (touch_first ? sizeof(TouchDesc) : 0), MixedMouseDesc, sizeof(MixedMouseDesc));
        CombinedLen = sizeof(TouchDesc) + sizeof(MixedMouseDesc);
        HidDescriptor[4] = (UCHAR)CombinedLen;
        HidDescriptor[5] = (UCHAR)(CombinedLen >> 8);
        UsbMemSet(&h, 0, sizeof(h));
        h.DescReg = 1;
        SetDescriptor(&h, HidDescriptor);
        if (HidStart(&h) != I2C_OK || !Attach(&h)) {
            chk(0, "I2C mixed pointer attaches");
            HidExtRemove(h.Mouse);
            continue;
        }

        Reset();
        Report(&h, mouse, sizeof(mouse));
        chk(Mn == 1 && !Mev[0].Absolute && Mev[0].X == 7 && Mev[0].Y == 9,
            "I2C mixed pointer delivers relative motion");
        Reset();
        Report(&h, touch, sizeof(touch));
        chk(Mn == 1 && Mev[0].Absolute && (Mev[0].ButtonFlags & UMOU_LEFT_DOWN) &&
            Mev[0].X > 0 && Mev[0].X * 2 == Mev[0].Y,
            touch_first ? "I2C mixed pointer delivers touch with screen first" :
                          "I2C mixed pointer delivers touch with mouse first");
        Reset();
        Report(&h, lift, sizeof(lift));
        chk(Mn == 1 && Mev[0].Absolute && (Mev[0].ButtonFlags & UMOU_LEFT_UP),
            "I2C mixed pointer delivers tip up");
        Reset();
        Report(&h, mouse, sizeof(mouse));
        chk(Mn == 1 && !Mev[0].Absolute && Mev[0].X == 7 && Mev[0].Y == 9,
            "I2C mixed pointer delivers relative motion after touch");
        ReleaseInput(&h);
    }
    Bus = saved;
}

/* Live data (record 0047): the rows beside those of Status, and no more. */
static ULONG LiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    struct rdch_st_row status[4];
    ULONG n = HidiStatusRows(status, 4), count = HidiLiveRows(Rows, Max, Now), i;

    for (i = 0; i < n; i++)
        if (Rows[i].id != status[i].id || Rows[i].generation != status[i].generation || Rows[i].kind != status[i].kind)
            return 0;
    return count;
}

/* Keyboards and mice have no Status row. A keyboard tells that keys came, not
 * which nor how many. */
static void LiveKeysAndMice(void)
{
    static UCHAR answer[3][RDCH_LV_HEADER_SIZE + 2 * RDCH_LV_ENTRY_SIZE];
    struct rdch_live_row rows[4];
    void *k, *m;
    UCHAR boot[8] = {0};
    int run, i;

    Now = 100000;
    rdch_live.on = 0;
    k = HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);
    m = HidExtAdd(HID_EXT_MOUSE, NULL, NULL, NULL);
    boot[2] = 4;
    HidExtReport(k, boot, sizeof(boot));
    HidExtMouse(m, 1, 5, -3, 0, 0);
    chk(HidLiveRows(rows, 4, Now) == 2, "live: a row for the keyboard and one for the mouse");
    chk(!(rows[0].flags & RDCH_LV_S_DATA) && !(rows[1].flags & RDCH_LV_S_DATA), "live: nothing is collected unasked");
    chk(rows[0].kind == RDCH_LV_KIND_KEYBOARD && rows[0].id >= RDCH_LV_ID_KEYBOARD &&
        rows[1].kind == RDCH_LV_KIND_MOUSE && rows[1].id >= RDCH_LV_ID_MOUSE && rows[1].id < RDCH_LV_ID_KEYBOARD, "live: their kinds");
    chk(rows[1].hw_buttons == 1, "live: a mouse button that is held");
    chk(HidLiveRows(rows, 1, Now) == 1, "live: no more rows than asked for");
    /* one key, nine others, and one with every modifier: the answers are the same */
    for (run = 0; run < 3; run++) {
        Now += 5000;
        rdch_live_ask(&rdch_live, Now, 1);
        for (i = 0; i < (run ? 9 : 1); i++) {
            boot[0] = (UCHAR)(run == 2 ? 0xFF : 0);
            boot[2] = (UCHAR)(5 + run * 20 + i);
            HidExtReport(k, boot, sizeof(boot));
        }
        chk(HidLiveRows(rows, 4, Now) == 2 && !rows[0].events, "live: rows, and no key yet");
        Now += 250;
        HidLiveRows(rows, 4, Now);
        rdch_live_answer(rows, 1, &rdch_live, 0, answer[run], sizeof(answer[run]));
        chk(rows[0].events == 1, "live: one count for all keys of a moment");
    }
    /* past the header, which holds the period */
    chk(!memcmp(answer[0] + RDCH_LV_HEADER_SIZE, answer[1] + RDCH_LV_HEADER_SIZE, RDCH_LV_ENTRY_SIZE) &&
        !memcmp(answer[0] + RDCH_LV_HEADER_SIZE, answer[2] + RDCH_LV_HEADER_SIZE, RDCH_LV_ENTRY_SIZE),
        "live: a keyboard's answer does not tell which keys, nor how many");
    HidExtMouse(m, 1, 5, -3, 0, 0);
    HidLiveRows(rows, 4, Now);
    chk(rows[1].events == 1 && rows[1].sum_x == 5 && rows[1].sum_y == -3 && rows[1].sent_buttons == 1, "live: a mouse's motion");
    rdch_live.on = 0;
    HidExtRemove(k);
    HidExtRemove(m);
    chk(HidLiveRows(rows, 4, Now) == 0, "live: they go with their devices");
}

static void BridgeStatus(void)
{
    struct rdch_live_row live[4];
    static I2C_BUS bridge;
    static const UCHAR hover[] = {10, 0, 5, 0x10, 30, 0, 60, 0, 0, 1};
    static const UCHAR hover2[] = {10, 0, 5, 0x10, 31, 0, 60, 0, 0, 1};
    UCHAR first[26] = {26, 0, 1, 7, 1, 0xe8, 3, 0xd0, 7};
    UCHAR continuation[26] = {26, 0, 1};
    I2C_HID *h = OsAlloc(sizeof(*h));
    struct rdch_st_row rows[2];
    ULONG generation, id;

    if (!h) { chk(0, "allocate I2C bridge"); return; }
    bridge.Write = BridgeWrite;
    bridge.Read = BridgeRead;
    bridge.WriteRead = BridgeReg;
    bridge.Evaluate = BridgeEval;
    bridge.Gpio = BridgeGpio;
    bridge.Poll = BridgePoll;
    bridge.State = BridgeState;
    bridge.Close = BridgeClose;
    Bus = &bridge;
    h->Context = h;
    h->DescReg = 1;
    {
        const UCHAR mouse_app[] = {0x05, 1, 0x09, 2, 0xA1, 1, 0x85, 4};
        ULONG screen_len;

        for (screen_len = 0; screen_len + sizeof(mouse_app) <= sizeof(mt_report_desc); ++screen_len)
            if (!UsbMemCmp(mt_report_desc + screen_len, mouse_app, sizeof(mouse_app))) break;
        UsbMemCpy(Combined, mt_report_desc, screen_len);
        UsbMemCpy(Combined + screen_len, pen_report_desc, sizeof(pen_report_desc));
        CombinedLen = screen_len + sizeof(pen_report_desc);
        HidDescriptor[4] = (UCHAR)CombinedLen;
        HidDescriptor[5] = (UCHAR)(CombinedLen >> 8);
    }
    SetDescriptor(h, HidDescriptor);
    ModeResult = I2C_ERR;
    if (HidStart(h) != I2C_OK || !Attach(h)) {
        chk(0, "attach I2C legacy digitizer fallback");
        FreeHid(h);
        return;
    }
    Hids[NHid++] = h;
    chk(!h->TouchOn && HidiStatusRows(rows, 2) == 2 &&
        rows[0].kind == RDCH_ST_KIND_SCREEN && rows[1].kind == RDCH_ST_KIND_PEN &&
        (rows[0].state & RDCH_ST_S_ENABLED) && (rows[1].state & RDCH_ST_S_ENABLED) &&
        (rows[0].state & RDCH_ST_S_ACTIVITY_AVAILABLE) &&
        (rows[1].state & RDCH_ST_S_ACTIVITY_AVAILABLE),
        "initial fallback reports activity available for both screen and pen");
    id = h->StatusId;
    generation = h->StatusGeneration;
    I2cHidDeviceSleep(h);
    ModeResult = I2C_OK;
    I2cHidDeviceWake(h);
    chk(h->TouchOn && HidiStatusRows(rows, 2) == 2 &&
        rows[0].id == id && rows[1].id == id && rows[0].generation != generation &&
        rows[0].generation == rows[1].generation, "WDM wake readmits both real digitizer rows");
    generation = h->StatusGeneration;

    first[25] = 5;
    Report(h, first, sizeof(first));
    ++ConsoleEpoch;
    Report(h, continuation, sizeof(continuation));
    chk(HidiStatusRows(rows, 2) == 2 && !(rows[0].state & RDCH_ST_S_TOUCHING),
        "I2C hybrid frame cannot qualify an old down contact with only inactive continuation slots");

    Report(h, hover, sizeof(hover));
    chk(HidiStatusRows(rows, 2) == 2 && (rows[1].state & RDCH_ST_S_PEN_IN_RANGE),
        "real combined bridge admits pen hover");
    chk(LiveRows(live, 4) == 2 && !(live[1].flags & RDCH_LV_S_CONTACTS) && !live[1].contacts,
        "live: a pen that is there, and no report since the request");
    rdch_live_ask(&rdch_live, Now, ConsoleEpoch);
    {
        UCHAR other[sizeof(hover)];

        UsbMemCpy(other, hover, sizeof(hover));
        other[4] = 40;
        Report(h, other, sizeof(other));
    }
    chk(LiveRows(live, 4) == 2 && live[1].contacts == 1 && !live[1].c[0].flags && !live[1].touches && !live[0].contacts,
        "live: the pen's place, without a touch");
    {
        UCHAR tip[sizeof(hover)];

        UsbMemCpy(tip, hover, sizeof(hover));
        tip[3] = 0x11;
        Report(h, tip, sizeof(tip));
        chk(LiveRows(live, 4) == 2 && live[1].presses[0] == 1 && live[1].sent_buttons == 1 && live[1].touches == 1 &&
            !live[0].events && !live[0].sent_buttons && !live[0].presses[0], "live: what the pen gave is not the screen's");
        tip[3] = 0x10;
        tip[4] = 41;
        Report(h, tip, sizeof(tip));
        chk(LiveRows(live, 4) == 2 && !live[1].sent_buttons && live[1].lifts == 1, "live: the pen lifted");
    }
    rdch_live.on = 0;
    Report(h, hover, sizeof(hover));
    ++ConsoleEpoch;
    Report(h, hover, sizeof(hover));
    chk(!h->Repeats && h->SameCount == 1 && HidiStatusRows(rows, 2) == 2 &&
        !(rows[1].state & RDCH_ST_S_PEN_IN_RANGE), "cached hover cannot refresh after switch");
    Report(h, hover2, sizeof(hover2));
    chk(HidiStatusRows(rows, 2) == 2 && (rows[1].state & RDCH_ST_S_PEN_IN_RANGE),
        "distinct packet after switch restores admitted hover");

    I2cHidDeviceSleep(h);
    chk(HidiStatusRows(rows, 2) == 2 && rows[0].generation == generation &&
        rows[1].generation == generation && !(rows[0].state & RDCH_ST_S_ENABLED) &&
        !(rows[1].state & (RDCH_ST_S_ENABLED | RDCH_ST_S_PEN_IN_RANGE)),
        "real WDM sleep keeps both generations and clears Enabled and hover");
    I2cHidDeviceWake(h);
    chk(h->TouchOn && HidiStatusRows(rows, 2) == 2 && rows[0].generation != generation &&
        rows[0].generation == rows[1].generation && (rows[0].state & RDCH_ST_S_ENABLED) &&
        (rows[1].state & RDCH_ST_S_ENABLED) && !(rows[1].state & RDCH_ST_S_PEN_IN_RANGE),
        "real WDM wake advances both generations and waits for activity");
    generation = h->StatusGeneration;
    ModeResult = I2C_ERR;
    StartReset(h);
    {
        const UCHAR reset[] = {0, 0};
        Report(h, reset, sizeof(reset));
    }
    chk(!h->TouchOn && HidiStatusRows(rows, 2) == 2 &&
        rows[0].id == id && rows[1].id == id && rows[0].generation != generation &&
        rows[0].generation == rows[1].generation &&
        (rows[0].state & RDCH_ST_S_ENABLED) && (rows[1].state & RDCH_ST_S_ENABLED) &&
        (rows[1].state & RDCH_ST_S_ACTIVITY_AVAILABLE) &&
        !(rows[1].state & RDCH_ST_S_PEN_IN_RANGE),
        "runtime mode loss advances generation and preserves fallback identity and routing");
    I2cHidDisconnect(h, TRUE);
    h = OsAlloc(sizeof(*h));
    if (!h) { chk(0, "allocate disabled I2C bridge"); return; }
    h->Context = h;
    h->DescReg = 1;
    SetDescriptor(h, HidDescriptor);
    TouchEnable = 0;
    if (HidStart(h) != I2C_OK || !Attach(h)) {
        chk(0, "attach disabled I2C digitizer");
        FreeHid(h);
        TouchEnable = 1;
        return;
    }
    Hids[NHid++] = h;
    chk(HidiStatusRows(rows, 2) == 2 &&
        (rows[0].state & RDCH_ST_S_ENABLED) && !(rows[0].reason & RDCH_ST_R_MANUAL_OFF) &&
        (rows[1].state & RDCH_ST_S_ENABLED) && !(rows[1].reason & RDCH_ST_R_MANUAL_OFF) &&
        (rows[0].state & RDCH_ST_S_ACTIVITY_AVAILABLE) &&
        (rows[1].state & RDCH_ST_S_ACTIVITY_AVAILABLE),
        "manual off keeps delivering fallback digitizer rows enabled");
    Mn = Kn = 0;
    Report(h, first, sizeof(first));
    chk(Mn != 0 && !Kn, "screen delivers legacy pointer input with the engine off");
    chk(HidiStatusRows(rows, 2) == 2 && (rows[0].state & RDCH_ST_S_TOUCHING) &&
        !(rows[1].state & RDCH_ST_S_TOUCHING), "legacy digitizer reports an accepted screen contact");
    rdch_live_ask(&rdch_live, Now, ConsoleEpoch);
    {
        const UCHAR pen[] = {10, 0, 5, 0x11, 30, 0, 60, 0, 0, 1}, gone[] = {10, 0, 5, 0, 30, 0, 60, 0, 0, 1};
        UCHAR up[sizeof(first)];

        UsbMemCpy(up, first, sizeof(up));
        ++up[5];
        Report(h, up, sizeof(up));
        chk(LiveRows(live, 4) == 2 && live[0].contacts == 1 && live[0].touches == 1 && live[0].c[0].screen_x &&
            (live[0].c[0].flags & RDCH_LV_C_TOUCH) && !(live[0].flags & RDCH_LV_S_NATIVE) && !live[1].events,
            "live: a finger on a screen without the touch engine");
        up[3] &= ~1;
        Report(h, up, sizeof(up));
        chk(LiveRows(live, 4) == 2 && !live[0].contacts && live[0].lifts == 1 && live[0].presses[0] == 1 &&
            !live[0].sent_buttons, "live: its lift and click");
        Report(h, pen, sizeof(pen));
        chk(LiveRows(live, 4) == 2 && live[1].contacts == 1 && live[1].touches == 1 && live[1].presses[0] == 1 &&
            live[0].presses[0] == 1, "live: a pen there counts for itself");
        {
            /* the pen's barrel button is held while a finger touches the screen */
            UCHAR barrel[sizeof(pen)];

            UsbMemCpy(barrel, pen, sizeof(barrel));
            barrel[3] = 0x13;
            Report(h, barrel, sizeof(barrel));
            up[3] |= 1;
            ++up[7];
            Report(h, up, sizeof(up));
            chk(LiveRows(live, 4) == 2 && live[0].contacts == 1 && live[0].presses[0] == 2 && !live[0].presses[1] &&
                live[0].sent_buttons == 1 && live[1].presses[1] == 1 && live[1].sent_buttons == 3, "live: a pen's button is not the screen's");
            up[3] &= ~1;
            Report(h, up, sizeof(up));
        }
        Report(h, gone, sizeof(gone));
        chk(LiveRows(live, 4) == 2 && !live[1].contacts && !live[1].sent_buttons, "live: the pen away");
        rdch_live.on = 0;
        Report(h, first, sizeof(first));
    }
    {
        const UCHAR tip[] = {10, 0, 5, 0x11, 30, 0, 60, 0, 0, 1};
        const UCHAR away[] = {10, 0, 5, 0, 30, 0, 60, 0, 0, 1};
        const UCHAR reset[] = {0, 0};
        UCHAR lift[sizeof(first)];
        unsigned int before;

        UsbMemCpy(lift, first, sizeof(lift));
        lift[3] &= ~1;
        ++lift[4];
        Report(h, lift, sizeof(lift));
        chk(HidiStatusRows(rows, 2) == 2 && (rows[0].state & RDCH_ST_S_TOUCHING),
            "legacy digitizer ignores another contact's lift");
        --lift[4];
        Report(h, lift, sizeof(lift));
        chk(HidiStatusRows(rows, 2) == 2 && !(rows[0].state & RDCH_ST_S_TOUCHING),
            "legacy digitizer clears the tracked contact on lift");
        before = Mn;
        Report(h, tip, sizeof(tip));
        chk(Mn > before && !Kn, "pen delivers legacy pointer input with the engine off");
        chk(HidiStatusRows(rows, 2) == 2 &&
            (rows[1].state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE)) ==
            (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE), "legacy digitizer reports pen tip and range");
        ++ConsoleEpoch;
        chk(HidiStatusRows(rows, 2) == 2 && !(rows[1].state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE)),
            "legacy digitizer invalidates retained pen activity on console change");
        Report(h, tip, sizeof(tip));
        chk(HidiStatusRows(rows, 2) == 2 && !(rows[1].state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE)),
            "legacy digitizer rejects a cached pen report across epochs");
        Report(h, hover, sizeof(hover));
        chk(HidiStatusRows(rows, 2) == 2 && (rows[1].state & RDCH_ST_S_PEN_IN_RANGE) &&
            !(rows[1].state & RDCH_ST_S_TOUCHING), "legacy digitizer reports hover after a fresh report");
        Report(h, away, sizeof(away));
        chk(HidiStatusRows(rows, 2) == 2 && !(rows[1].state & RDCH_ST_S_PEN_IN_RANGE),
            "legacy digitizer clears pen range on departure");
        Report(h, hover, sizeof(hover));
        StartReset(h);
        Report(h, reset, sizeof(reset));
        chk(HidiStatusRows(rows, 2) == 2 && !(rows[1].state & RDCH_ST_S_PEN_IN_RANGE),
            "legacy digitizer clears retained activity on reset");
        Report(h, hover, sizeof(hover));
        I2cHidDeviceSleep(h);
        chk(HidiStatusRows(rows, 2) == 2 && !(rows[1].state & (RDCH_ST_S_ENABLED | RDCH_ST_S_PEN_IN_RANGE)),
            "legacy digitizer clears activity on sleep");
    }
    I2cHidDisconnect(h, TRUE);

    {
        const UCHAR mouse_app[] = {0x05, 1, 0x09, 2, 0xA1, 1, 0x85, 4};
        const UCHAR mouse[] = {8, 0, 4, 1, 1, 0, 2, 0};
        const UCHAR key[] = {11, 0, 6, 0, 0, 4, 0, 0, 0, 0, 0};
        ULONG offset;

        for (offset = 0; offset + sizeof(mouse_app) <= sizeof(mt_report_desc); ++offset)
            if (!UsbMemCmp(mt_report_desc + offset, mouse_app, sizeof(mouse_app))) break;
        UsbMemCpy(Combined + CombinedLen, mt_report_desc + offset, sizeof(mt_report_desc) - offset);
        CombinedLen += sizeof(mt_report_desc) - offset;
        UsbMemCpy(Combined + CombinedLen, KbdDesc, 6);
        Combined[CombinedLen + 6] = 0x85;
        Combined[CombinedLen + 7] = 6;
        UsbMemCpy(Combined + CombinedLen + 8, KbdDesc + 6, sizeof(KbdDesc) - 6);
        CombinedLen += sizeof(KbdDesc) + 2;
        HidDescriptor[4] = (UCHAR)CombinedLen;
        HidDescriptor[5] = (UCHAR)(CombinedLen >> 8);
        h = OsAlloc(sizeof(*h));
        if (h) {
            h->Context = h;
            h->DescReg = 1;
            SetDescriptor(h, HidDescriptor);
            if (HidStart(h) == I2C_OK && Attach(h)) {
                Hids[NHid++] = h;
                Mn = Kn = 0;
                Report(h, first, sizeof(first));
                Report(h, hover, sizeof(hover));
                chk(Mn == 1 && Mev[0].Absolute && (Mev[0].ButtonFlags & UMOU_LEFT_DOWN) && !Kn,
                    "screen fallback delivers input beside a mouse with the engine off");
                chk(HidiStatusRows(rows, 2) == 2 &&
                    (rows[0].state & RDCH_ST_S_ENABLED) && !(rows[0].reason & RDCH_ST_R_MANUAL_OFF) &&
                    !(rows[1].state & RDCH_ST_S_ENABLED) && (rows[1].reason & RDCH_ST_R_MANUAL_OFF),
                    "screen fallback is enabled and the pen without a fallback route reports manual off");
                Mn = 0;
                Report(h, mouse, sizeof(mouse));
                Report(h, key, sizeof(key));
                chk(Mn == 1 && Kn == 1 && KbdMake(0x1e),
                    "manual off preserves independent mouse and keyboard collections");
                I2cHidDisconnect(h, TRUE);
            } else {
                chk(0, "attach independent input with digitizers disabled");
                FreeHid(h);
            }
        } else chk(0, "allocate independent input bridge");
    }
    TouchEnable = 1;
}
#endif

int main(void)
{
    HID_KBD_LAYOUT kbd;
    HID_MOUSE_LAYOUT mouse, touch, pen;
    HID_PTP_LAYOUT ptp;
    void *h;
    UCHAR boot[8], led[8];
    int n;

    TestKeyboardLog();

    /* ---- keyboard ---- */
    chk(HidParseKeyboard(KbdDesc, sizeof(KbdDesc), &kbd) == USB_OK, "keyboard: descriptor parses");
    chk(kbd.Found && kbd.Arr && kbd.LedValid, "keyboard: key array and LED output found");

    h = HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);
    chk(h != NULL && HidKeyboardCount() == 1, "keyboard: HidExtAdd counts one");

    Reset();
    UsbMemSet(boot, 0, sizeof(boot));
    boot[2] = 0x04;                                     /* key A down */
    HidExtReport(h, boot, 8);
    chk(KbdMake(0x1E), "keyboard: A makes scan code 0x1E");

    UsbMemSet(boot, 0, sizeof(boot));
    HidExtReport(h, boot, 8);
    chk(KbdBreak(0x1E), "keyboard: A breaks scan code 0x1E");

    /* the typematic repeat: one make on the report, one more per HidTick after the delay */
    Reset();
    UsbMemSet(boot, 0, sizeof(boot));
    boot[2] = 0x04;
    HidExtReport(h, boot, 8);                           /* makes A */
    chk(Kn == 1 && KbdMake(0x1E), "keyboard: A makes once");
    Now += 100;                                         /* before the 500 ms delay */
    HidTick();
    chk(Kn == 1, "keyboard: no repeat before the delay");

    Now += 500;                                         /* past the delay */
    HidTick();
    chk(Kn == 2 && KbdMake(0x1E), "keyboard: the typematic repeat makes A again");

    /* the repeat stops once the key is released */
    Reset();
    UsbMemSet(boot, 0, sizeof(boot));
    HidExtReport(h, boot, 8);                           /* A released */
    Now += 1000;
    HidTick();
    chk(Kn == 1 && KbdBreak(0x1E), "keyboard: no repeat after the key is released");

    Reset();
    boot[2] = 0x04;
    HidExtReport(h, boot, sizeof(boot));
    {
        UCHAR shortBoot[7] = {0};
        char log[128] = {0};

        HidExtReport(h, shortBoot, sizeof(shortBoot));
        chk(Kn == 2 && KbdBreak(0x1E), "keyboard: short boot frame releases A");
        LogText = log;
        LogSpace = sizeof(log);
        LogLevel = LOG_TRACE;
        HidExtRemove(h);
        LogText = NULL;
        chk(strstr(log, "kbd: 1 short boot reports\n") != NULL,
            "keyboard: removal trace exposes the short boot count");
    }
    chk(HidKeyboardCount() == 0, "keyboard: HidExtRemove releases it");

    h = HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);
    Reset();
    boot[0] = 0x02;                                  /* left Shift */
    boot[2] = 0x4F;                                  /* right arrow */
    HidExtReport(h, boot, sizeof(boot));
    chk(Kn == 2 && Kev[0].MakeCode == 0x2A && Kev[0].Flags == UKEY_MAKE,
        "keyboard: left Shift selects modifier bit 1");
    chk(Kn == 2 && Kev[1].MakeCode == 0x4D && Kev[1].Flags == (UKEY_MAKE | UKEY_E0),
        "keyboard: right arrow emits an extended scan code");
    HidExtRemove(h);

    /* the LED output report */
    n = HidKbdLedReport(&kbd, 2 /* caps */, led, sizeof(led));
    chk(n == 1 && led[0] == 0x02, "keyboard: caps lock sets the caps LED bit");

    /* the report protocol to boot translation */
    UsbMemSet(boot, 0, sizeof(boot));
    boot[2] = 0x04;
    chk(HidKbdToBoot(&kbd, boot, 8, led) && led[2] == 0x04, "keyboard: HidKbdToBoot keeps the A key");
    {
        static const UCHAR desc[] = {
            0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x06,
            0x06, 0x00, 0xFF, 0x09, 0x01, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
            0x85, 0x05, 0x05, 0x07, 0x19, 0x00, 0x29, 0x73, 0x75, 0x10,
            0x95, 0x01, 0x81, 0x00, 0xC0
        };
        UCHAR raw[] = {5, 4, 0, 5};
        UCHAR broken[sizeof(desc) + 2];
        HID_KBD_STATE keys = {{0}, 0};
        HID_KBD_CHANGES changes;
        USB_KEY_EVENT events[HID_KBD_EVENTS];
        ULONG len;

        chk(!HidKbdLedReport(&kbd, 7, led, 0) && led[2] == 4,
            "keyboard: undersized LED buffer stays unchanged");
        chk(HidParseKeyboard(desc, sizeof(desc), &kbd) == HID_PARSE_OK &&
            kbd.ReportId == 5 && kbd.ReportBits == 16,
            "keyboard: vendor input cannot bind the keyboard report ID");
        chk(HidKbdToBootCounted(&kbd, raw, 2, led, &keys.ShortReports) &&
            led[2] == 4 && led[3] == 0 && keys.ShortReports == 1,
            "keyboard: partial array entry is zero-padded and counted");
        chk(HidKbdToBootCounted(&kbd, raw, sizeof(raw), led, &keys.ShortReports) &&
            led[2] == 4 && led[3] == 0 && keys.ShortReports == 1,
            "keyboard: long report is truncated without counting it as short");
        raw[0] = 6;
        chk(!HidKbdToBootCounted(&kbd, raw, 2, led, &keys.ShortReports) &&
            led[2] == 4 && keys.ShortReports == 1,
            "keyboard: wrong ID leaves output and count unchanged");
        for (len = 3; len < 8; len++) {
            UsbMemSet(keys.Prev, 0, sizeof(keys.Prev));
            chk(HidKbdDiff(&keys, boot, len, events, &changes) == 1 &&
                events[0].MakeCode == 0x1E && keys.ShortReports == len - 1,
                "keyboard: short boot report is accepted and counted");
        }
        UsbMemCpy(broken, desc, sizeof(desc));
        broken[7] = 0;
        chk(HidParseKeyboard(broken, sizeof(desc), &kbd) == HID_PARSE_INVALID &&
            !kbd.Found && !kbd.ReportBits, "keyboard: zero report ID clears failed layout");
        /* No input follows this ID to trigger the mixed-ID check. */
        UsbMemCpy(broken, desc, sizeof(desc));
        broken[sizeof(desc) - 1] = 0x85;
        broken[sizeof(desc)] = 0;
        broken[sizeof(desc) + 1] = 0xC0;
        chk(HidParseKeyboard(broken, sizeof(broken), &kbd) == HID_PARSE_INVALID &&
            !kbd.Found && !kbd.ReportBits, "keyboard: zero report ID rejected after the input");
    }

    /* the LED delivery to a keyboard's callback (HidService) */
    LedCalls = 0;
    LedGot = 0xFF;
    LedCtxGot = NULL;
    h = HidExtAddKeyboard(LedFn, (void *)0x1234);
    chk(h != NULL && HidKeyboardCount() == 1, "keyboard: HidExtAdd with an LED callback counts one");
    HidService();
    chk(LedCalls == 1 && LedGot == 0 && LedCtxGot == (void *)0x1234, "keyboard: the initial LED state is delivered");
    HidService();
    chk(LedCalls == 1, "keyboard: an unchanged LED state is not delivered again");
    HidSetLeds(ULED_CAPS | ULED_NUM);
    HidService();
    chk(LedCalls == 2 && LedGot == 3 && LedCtxGot == (void *)0x1234,
        "keyboard: changed lock LEDs are delivered as HID bits (caps + num = 3)");
    {
        UCHAR attempts;
        unsigned wakes = WorkerWakes;

        LedStatus = I2C_NOT_READY;
        HidSetLeds(ULED_SCROLL);
        HidService();
        chk(LedCalls == 3 && LedGot == 4 && WorkerWakes == wakes + 2 &&
            HidExtLedResult(h, &attempts) == I2C_NOT_READY && attempts == 1,
            "LED refusal is observable and requests the next service");
        LedStatus = I2C_OK;
        HidService();
        chk(LedCalls == 4 && LedGot == 4 &&
            HidExtLedResult(h, &attempts) == I2C_OK && attempts == 2,
            "LED retry reports completion after transport success");
        HidService();
        chk(LedCalls == 4, "LED completion stops retry");

        LedStatus = I2C_ERR;
        HidSetLeds(ULED_NUM);
        for (wakes = 0; wakes < 5; wakes++) HidService();
        chk(LedCalls == 7 && HidExtLedResult(h, &attempts) == I2C_ERR &&
            attempts == 3, "LED repeated failure stops after three attempts");
        LedStatus = I2C_OK;
        HidSetLeds(0);
        HidService();
        chk(LedCalls == 8 && LedGot == 0 &&
            HidExtLedResult(h, &attempts) == I2C_OK && attempts == 1,
            "changed LEDs rearm service after exhaustion");
    }
    HidExtRemove(h);
    chk(HidKeyboardCount() == 0, "keyboard: the LED keyboard is released");

    /* ---- mouse with wheel ---- */
    chk(HidParseMouse(MouseDesc, sizeof(MouseDesc), &mouse) == USB_OK, "mouse: descriptor parses");
    chk(mouse.Buttons.Valid && mouse.X.Valid && mouse.Y.Valid && mouse.Wheel.Valid, "mouse: buttons, X, Y and wheel found");

    h = HidExtAdd(HID_EXT_MOUSE, &mouse, NULL, NULL);
    chk(h != NULL && HidMouseCount() == 1 && HidMouseHasWheel(), "mouse: HidExtAdd counts one with a wheel");

    Reset();
    boot[0] = 0x01; boot[1] = 10; boot[2] = (UCHAR)-5; boot[3] = 1;   /* left, +10, -5, wheel +1 */
    HidExtReport(h, boot, 4);
    chk(Mn != 0 && (Mev[Mn - 1].ButtonFlags & UMOU_LEFT_DOWN) && (Mev[Mn - 1].ButtonFlags & UMOU_WHEEL),
        "mouse: left down with the wheel flag");
    chk(Mev[Mn - 1].X == 10 && Mev[Mn - 1].Y == -5 && Mev[Mn - 1].Wheel == 1, "mouse: motion and wheel detent");

    Reset();
    UsbMemSet(boot, 0, 4);
    HidExtReport(h, boot, 4);
    chk(Mn != 0 && (Mev[Mn - 1].ButtonFlags & UMOU_LEFT_UP), "mouse: left up on release");
    HidExtRemove(h);

    WideMouse();
    MixedPointer();

    /* ---- precision touch pad ---- */
    chk(HidParsePtp(PtpDesc, sizeof(PtpDesc), &ptp) == USB_OK, "touch pad: descriptor parses");
    chk(ptp.Valid && ptp.NFingers == 1 && ptp.F[0].Tip.Valid && ptp.F[0].X.Valid && ptp.F[0].Y.Valid,
        "touch pad: one finger with tip, X and Y");

    PrecisionPad();

    /* ---- touch screen (absolute) ---- */
    chk(HidParseMouse(TouchDesc, sizeof(TouchDesc), &touch) == USB_OK, "touch screen: descriptor parses");
    chk(touch.Kind == HID_PTR_DIGITIZER && touch.App == 0x000D0004, "touch screen: it is a digitizer");
    chk(!touch.X.Signed && touch.X.Max == 255, "touch screen: one-byte maximum is unsigned");

    h = HidExtAdd(HID_EXT_MOUSE, &touch, NULL, NULL);
    Reset();
    boot[0] = 0x02; boot[1] = 0x01; boot[2] = 100; boot[3] = 200;    /* tip down at 100,200 */
    HidExtReport(h, boot, 4);
    chk(Mn != 0 && Mev[Mn - 1].Absolute && (Mev[Mn - 1].ButtonFlags & UMOU_LEFT_DOWN),
        "touch screen: absolute left button at the finger");
    chk(Mev[Mn - 1].X * 2 == Mev[Mn - 1].Y, "touch screen: 100,200 keeps the 1:2 position ratio");

    Reset();
    boot[1] = 0x00;                                     /* tip up */
    HidExtReport(h, boot, 4);
    chk(Mn != 0 && (Mev[Mn - 1].ButtonFlags & UMOU_LEFT_UP), "touch screen: left up on release");
    HidExtRemove(h);

    /* ---- pen (absolute) ---- */
    chk(HidParseMouse(PenDesc, sizeof(PenDesc), &pen) == USB_OK, "pen: descriptor parses");
    chk(pen.Kind == HID_PTR_DIGITIZER && pen.App == 0x000D0002, "pen: it is a digitizer");

    h = HidExtAdd(HID_EXT_MOUSE, &pen, NULL, NULL);
    Reset();
    boot[0] = 0x03; boot[1] = 0x03; boot[2] = 50; boot[3] = 150;    /* tip + in range at 50,150 */
    HidExtReport(h, boot, 4);
    chk(Mn != 0 && Mev[Mn - 1].Absolute && (Mev[Mn - 1].ButtonFlags & UMOU_LEFT_DOWN),
        "pen: absolute left button with the tip");
    chk(Mev[Mn - 1].X * 3 == Mev[Mn - 1].Y, "pen: 50,150 keeps the 1:3 position ratio");

    Reset();
    boot[1] = 0x06;                                     /* in range + barrel, tip up: right button */
    HidExtReport(h, boot, 4);
    chk(Mn != 0 && (Mev[Mn - 1].ButtonFlags & UMOU_RIGHT_DOWN), "pen: the barrel is the right button");
    HidExtRemove(h);

#ifdef PLAT_HIDI_WDM
    RepeatOwner();
#endif
    RepeatPolicy();
    TouchHostInput();
#ifdef TEST_I2C_STATUS
    BridgeStatus();
    LiveKeysAndMice();
    BridgeMixedPointer();
    BridgeLeds(0);
    BridgeLeds(1);
#endif
    printf("RESULT thidin %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
