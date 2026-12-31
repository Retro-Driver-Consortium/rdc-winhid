/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * upad.c - a USB touch pad between its report descriptor and the gesture engine (design
 * record 0034). No operating system calls; see upad.h.
 */
#include "upad.h"
#include "rdchset.h"
#include "rdchsetrd.h"
#include "hidwalk.h"

#define PAD_TYPE_UNKNOWN    0
#define UMAX_XY             32767L
#define UMAX_WHEEL          127L

/* The presented mouse: report 1 = buttons, X, Y, wheel, AC Pan. */
static const UCHAR MouseDesc[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, UPAD_ID_MOUSE, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x05,
    0x81, 0x02, 0x75, 0x03, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x16, 0x01, 0x80, 0x26, 0xFF, 0x7F,
    0x75, 0x10, 0x95, 0x02, 0x81, 0x06,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,
    0x05, 0x0C, 0x0A, 0x38, 0x02, 0x95, 0x01, 0x81, 0x06,
    0xC0, 0xC0
};

/* The keyboard pinch zoom holds Ctrl on: report 2, the boot keyboard's layout. */
static const UCHAR KeyboardDesc[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, UPAD_ID_KEYBOARD,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08,
    0x81, 0x02, 0x75, 0x08, 0x95, 0x01, 0x81, 0x03,
    0x19, 0x00, 0x29, 0x65, 0x15, 0x00, 0x25, 0x65, 0x75, 0x08, 0x95, 0x06, 0x81, 0x00,
    0xC0
};

/* ptp.c's agent route is for an input driver with a user-mode agent; a pad has none. */
BOOLEAN RdcAgentPinchRoute(const USB_KEY_EVENT *Event)
{
    (void)Event;
    return FALSE;
}

void RdcAgentPinchZoom(SHORT Detents)
{
    (void)Detents;
}

/* ptp.c's other output path, for a state with no Out: this driver always sets one. */
void HidExtMouse(void *Handle, UCHAR Held, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    (void)Handle; (void)Held; (void)Dx; (void)Dy; (void)Wheel; (void)Pan;
}

/* ---- the queue ---- */

static UPAD_EVENT *At(UPAD *p, ULONG i)
{
    return &p->Queue[(p->Head + i) % UPAD_QUEUE];
}

/* Room for one more: the oldest mouse event goes (each holds the whole button state, so a
   later one still says what is down), else the oldest of all. */
static void Drop(UPAD *p)
{
    ULONG i, k = 0;

    for (i = 0; i < p->Count; i++) {
        if (!At(p, i)->Keyboard) {
            k = i;
            break;
        }
    }
    for (i = k; i > 0; i--) {
        *At(p, i) = *At(p, i - 1);
    }
    p->Head = (p->Head + 1) % UPAD_QUEUE;
    p->Count--;
    p->Lost++;
}

static UPAD_EVENT *Append(UPAD *p, UCHAR Keyboard, UCHAR Buttons)
{
    UPAD_EVENT *e;

    if (p->Count == UPAD_QUEUE) Drop(p);
    e = At(p, p->Count++);
    UsbMemSet(e, 0, sizeof(*e));
    e->Keyboard = Keyboard;
    e->Buttons = Buttons;
    return e;
}

/* Motion joins the newest unread event of the same buttons. */
static void Mouse(UPAD *p, LONG Dx, LONG Dy, LONG Wheel, LONG Pan)
{
    UCHAR b = (UCHAR)(p->EngineButtons | p->MouseButtons);
    UPAD_EVENT *e = p->Count ? At(p, p->Count - 1) : NULL;

#ifdef PTP_LIVE
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, &p->Live, OsTimeMs(), b, Dx, Dy, Wheel, Pan);
#endif
    if (e == NULL || e->Keyboard || e->Buttons != b) e = Append(p, 0, b);
    e->Dx += Dx;
    e->Dy += Dy;
    e->Wheel += Wheel;
    e->Pan += Pan;
}

/* ---- the engine's output ---- */

static void EngineOut(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    UPAD *p = (UPAD *)Ctx;

    p->EngineButtons = (UCHAR)(Buttons & 0x1f);
    Mouse(p, Dx, Dy, Wheel, Pan);
}

static BOOLEAN PinchKey(void *Ctx, const USB_KEY_EVENT *Event)
{
    UPAD *p = (UPAD *)Ctx;

    if (!p->Pinch) return FALSE;
    if (Event != NULL) {
        UCHAR down = (UCHAR)((Event->Flags & UKEY_BREAK) == 0);

        /* a host that zooms by itself needs no Ctrl key: PinchWheel finds out */
        if (down && !p->Ctrl && p->Zoom != NULL) return TRUE;
        /* the engine sends the make again with each step of a pinch */
        if (down != p->Ctrl) {
            p->Ctrl = down;
            Append(p, 1, down);
        }
    }
    return TRUE;
}

static void PinchWheel(void *Ctx, SHORT Detents)
{
    UPAD *p = (UPAD *)Ctx;

    if (!p->Ctrl) {
        if (p->Zoom != NULL && p->Zoom(p->ZoomContext, Detents)) return;
        /* the rest of this pinch goes with Ctrl, which PinchKey lets go */
        p->Ctrl = 1;
        Append(p, 1, 1);
    }
    Mouse(p, 0, 0, Detents, 0);
}

static void Engine(UPAD *p, UCHAR PadType)
{
    p->PadType = PadType;
    if (p->Contacts) {
        PtpInitPad(&p->Ptp, p->MinX, p->MaxX, p->MinY, p->MaxY, p->PadFlags, EngineOut, p);
        if (p->XRes > 0 && p->YRes > 0) PtpPadResolution(&p->Ptp, p->XRes, p->YRes);
    } else {
        PtpInitHid(&p->Ptp, &p->Layout, &p->Buttons, PadType);
        p->Ptp.UseScan = 1;
        p->Ptp.Out = EngineOut;
        p->Ptp.Ctx = p;
    }
    p->Ptp.PinchKey = PinchKey;
    p->Ptp.PinchWheel = PinchWheel;
    p->Ptp.PinchContext = p;
}

/* ---- start ---- */

static void NoItem(void *Ctx, const HP_ITEM *It)
{
    (void)Ctx; (void)It;
}

/* The transfer length that takes one input report whole and never runs into the next. */
static ULONG InputLength(const UCHAR *Desc, ULONG Len)
{
    HP_REPORT reps[HID_WALK_REPORTS];
    int n = 0, i;
    UCHAR ids = 0;
    ULONG most = 0;

    HidWalk(Desc, Len, NoItem, NULL, reps, &n, &ids);
    for (i = 0; i < n; i++) {
        ULONG bytes = (ULONG)(reps[i].Bits[0] + 7) / 8;
        if (bytes > most) most = bytes;
    }
    return most + (ids ? 1 : 0);
}

static int Keys(const HP_ITEM *It)
{
    ULONG i;

    if (It->HasRange) return It->UMin >> 16 == 7;
    for (i = 0; i < It->NUsages; i++) {
        if (It->Usages[i] >> 16 == 7) return 1;
    }
    return It->NUsages == 0 && It->G->UsagePage == 7;
}

/* A maker's own collection. Pages from 0100 up are assigned to nobody, and some makers use
   them instead of FF00 and up; F1D0 is a security key's. Setup goes by the same rule. */
static int Makers(const HP_ITEM *It)
{
    ULONG page = It->AppUsage >> 16;

    return page >= 0x0100 && page != 0xF1D0;
}

/* Which input the interface has besides a pointer: UPAD_OTHER_* bits. */
static void OtherItem(void *Ctx, const HP_ITEM *It)
{
    UCHAR *other = (UCHAR *)Ctx;

    if (It->Main != 8 || (It->Flags & 1)) return;       /* no input, or padding */
    if (Keys(It) && !Makers(It)) {
        *other |= UPAD_OTHER_KEYBOARD;                  /* whatever the collection calls itself */
        return;
    }
    switch (It->AppUsage) {
    case 0x000D0005:    /* touch pad */
    case 0x000D000E:    /* its configuration */
    case 0x00010002:    /* mouse */
        return;
    case 0x00010006:
    case 0x00010007:
        *other |= UPAD_OTHER_KEYBOARD;
        return;
    }
    if (!Makers(It)) *other |= UPAD_OTHER_INPUT;
}

UCHAR upad_other_input(const UCHAR *Desc, ULONG Len)
{
    HP_REPORT reps[HID_WALK_REPORTS];
    int n = 0;
    UCHAR ids = 0, other = 0;

    HidWalk(Desc, Len, OtherItem, &other, reps, &n, &ids);
    return other;
}

static void Settle(UPAD *p)
{
    if (p->Plain) return;
    p->Pinch = (UCHAR)(RdcGetConfig(RDC_SET_TouchpadPinch, RDC_SET_TouchpadPinch_DEFAULT) != 0);
    Engine(p, PAD_TYPE_UNKNOWN);
}

void upad_open_pad(UPAD *p, LONG MinX, LONG MaxX, LONG MinY, LONG MaxY, ULONG Flags,
                   LONG XRes, LONG YRes)
{
    UsbMemSet(p, 0, sizeof(*p));
    p->Contacts = 1;
    p->Gestures = 1;
    p->MinX = MinX;
    p->MaxX = MaxX;
    p->MinY = MinY;
    p->MaxY = MaxY;
    p->XRes = XRes;
    p->YRes = YRes;
    p->PadFlags = Flags;
    Settle(p);
}

/* ---- the pad's own clock ---- */

typedef struct {
    HID_FIELD Field;
    UCHAR ReportId;
} SCAN;

static void ScanItem(void *Ctx, const HP_ITEM *It)
{
    SCAN *scan = (SCAN *)Ctx;
    ULONG k;

    if (It->Main != 8 || It->AppUsage != 0x000D0005 || (It->Flags & 3) != 2 || It->Size > 32 ||
        It->G->ReportId != scan->ReportId || scan->Field.Valid) return;
    for (k = 0; k < It->Count; k++) {
        if (UsageAt(It, k) == 0x000D0056) {
            SetField(&scan->Field, It, k, 1);
            return;
        }
    }
}

/* Whether the descriptor names Scan Time once, by a Usage item of its own, and that field counts 100 us or has no unit.
   The parser keeps no units, which nothing else needs. */
static int ScanUnit(const UCHAR *Desc, ULONG Len, UCHAR ReportId)
{
    struct { ULONG Page, Unit, Exponent, Id; } g, stack[4];
    ULONG pos = 0, size, data, i, deep = 0, found = 0, here = 0, first = 0;
    int good = 0;

    UsbMemSet(&g, 0, sizeof(g));
    while (pos < Len) {
        UCHAR prefix = Desc[pos++];

        if (prefix == 0xFE) {                       /* a long item */
            if (Len - pos < 2 || Desc[pos] > Len - pos - 2) return 0;
            pos += 2 + (ULONG)Desc[pos];
            continue;
        }
        size = prefix & 3;
        if (size == 3) size = 4;
        if (size > Len - pos) return 0;
        for (data = 0, i = 0; i < size; i++) data |= (ULONG)Desc[pos + i] << (8 * i);
        pos += size;
        switch (prefix & 0xFC) {
        case 0x04: g.Page = data; break;
        case 0x54: g.Exponent = data; break;
        case 0x64: g.Unit = data; break;
        case 0x84: g.Id = data; break;
        case 0xA4:                                  /* Push */
            if (deep == 4) return 0;
            stack[deep++] = g;
            break;
        case 0xB4:                                  /* Pop */
            if (deep == 0) return 0;
            g = stack[--deep];
            break;
        case 0x08:                                  /* Usage */
            if ((size == 4 ? data : g.Page << 16 | data) == 0x000D0056) here++;
            break;
        case 0x18: first = size == 4 ? data : g.Page << 16 | data; break;       /* Usage Minimum */
        case 0x28:                                  /* Usage Maximum: in a range the field's unit is not looked for */
            if (first <= 0x000D0056 && (size == 4 ? data : g.Page << 16 | data) >= 0x000D0056) return 0;
            break;
        case 0x80: case 0x90: case 0xB0: case 0xA0: case 0xC0:          /* the main items */
            if (here) {
                found += here;
                good = (prefix & 0xFC) == 0x80 && g.Id == ReportId &&
                       (g.Unit == 0 || (g.Unit == 0x1001 && (g.Exponent & 15) == 0x0C));
            }
            here = 0;
            break;
        default: break;
        }
    }
    return found == 1 && good;
}

static void PadClock(UPAD *p, const UCHAR *Desc, ULONG Len)
{
    SCAN scan;
    HP_REPORT reps[HID_WALK_REPORTS];
    int n;
    UCHAR ids;

    UsbMemSet(&scan, 0, sizeof(scan));
    scan.ReportId = p->Layout.ReportId;
    HidWalk(Desc, Len, ScanItem, &scan, reps, &n, &ids);
    if (scan.Field.Valid && ScanUnit(Desc, Len, scan.ReportId))
        UsbMemCpy(&p->Buttons.Scan, &scan.Field, sizeof(p->Buttons.Scan));
}

int upad_open(UPAD *p, const UCHAR *Desc, ULONG Len)
{
    UsbMemSet(p, 0, sizeof(*p));
    if (PtpParse(Desc, Len, &p->Layout, &p->Buttons) != USB_OK || !p->Layout.ModeValid) {
        /* a refused device would be left with no driver, so with no pointer */
        p->Plain = 1;
        UsbMemSet(&p->Layout, 0, sizeof(p->Layout));
        UsbMemSet(&p->Buttons, 0, sizeof(p->Buttons));
    }
    if (!p->Plain) PadClock(p, Desc, Len);
    p->HaveMouse = (UCHAR)(HidParseMouse(Desc, Len, &p->Mouse) == USB_OK &&
                           p->Mouse.Kind == HID_PTR_MOUSE && p->Mouse.X.Relative &&
                           (p->Plain || !p->Mouse.UsesIds || p->Mouse.ReportId != p->Layout.ReportId));
    if (p->Plain && !p->HaveMouse) return -1;
    /* without a mouse collection a pad left in mouse mode would say nothing we can read */
    p->InputLen = InputLength(Desc, Len);
    p->Gestures = (UCHAR)(!p->Plain && (!p->HaveMouse || OsGetConfig("TouchpadGestures", 1) != 0));
    Settle(p);
    return 0;
}

ULONG upad_mode_report(const UPAD *p, UCHAR *Out, ULONG Max)
{
    ULONG n = p->Plain ? 0 : PtpModeReport(&p->Layout, Out, Max), i;

    /* gestures off: the mouse mode is asked for, so that a pad left in touch mode by an
       earlier driver is not silent */
    if (!p->Gestures) {
        for (i = 1; i < n; i++) Out[i] = 0;
    }
    return n;
}

ULONG upad_pad_type_report(const UPAD *p, UCHAR *Id)
{
    const HID_FIELD *f = &p->Buttons.PadType;

    if (!f->Valid || p->Buttons.PadTypeBits == 0) return 0;
    *Id = f->ReportId;
    return (ULONG)(p->Buttons.PadTypeBits + 7) / 8 + 1;
}

void upad_pad_type(UPAD *p, const UCHAR *Reply, ULONG Len)
{
    const HID_FIELD *f = &p->Buttons.PadType;
    LONG type;

    if (!f->Valid || Len < 2 || Reply[0] != f->ReportId) return;
    type = HidGetField(Reply + 1, Len - 1, f, 0);
    /* read again after an error: the engine keeps its fingers, and one of another type its
       button does not outlive */
    if (type < 0 || type > 255 || type == p->PadType) return;
    Engine(p, (UCHAR)type);
    if (p->EngineButtons) EngineOut(p, 0, 0, 0, 0, 0);
}

/* ---- input ---- */

static void PassPointer(UPAD *p, UCHAR Held, LONG Dx, LONG Dy, LONG Wheel)
{
    p->Taken |= 2;
    if (Dx || Dy || Wheel || Held != p->MouseButtons) {
        p->MouseButtons = Held;
        Mouse(p, Dx, Dy, Wheel, 0);
    }
}

/* A pad in mouse mode: its own buttons and motion, as the system's driver would read them. */
static void MouseReport(UPAD *p, const UCHAR *Rep, ULONG Len)
{
    const HID_MOUSE_LAYOUT *m = &p->Mouse;
    const HID_FIELD *f;
    UCHAR b = 0;
    ULONG i, n;
    int k;
    LONG dx, dy, wheel;

    for (k = 0; k < 2; k++) {
        f = k ? &m->Buttons2 : &m->Buttons;
        n = k ? m->Buttons2First : m->ButtonsFirst;
        if (!f->Valid) continue;
        for (i = 0; i < f->Count && n + i <= 5; i++) {
            if (n + i >= 1 && HidGetField(Rep, Len, f, i)) b |= (UCHAR)(1 << (n + i - 1));
        }
    }
    dx = m->X.Valid ? HidGetField(Rep, Len, &m->X, 0) : 0;
    dy = m->Y.Valid ? HidGetField(Rep, Len, &m->Y, 0) : 0;
    wheel = m->Wheel.Valid ? HidGetField(Rep, Len, &m->Wheel, 0) : 0;
    PassPointer(p, b, dx, dy, wheel);
}

void upad_mouse(UPAD *p, UCHAR Held, LONG Dx, LONG Dy)
{
    PassPointer(p, (UCHAR)(Held & 0x1f), Dx, Dy, 0);
}

void upad_family_mouse(UPAD *p, const UCHAR *Desc, ULONG Len)
{
    HP_REPORT reps[HID_WALK_REPORTS];
    int n = 0, i;
    UCHAR ids = 0;

    p->MouseLen = UPAD_NO_MOUSE;
    if (HidParseMouse(Desc, Len, &p->Mouse) != USB_OK || p->Mouse.Kind != HID_PTR_MOUSE ||
        !p->Mouse.X.Relative) return;
    HidWalk(Desc, Len, NoItem, NULL, reps, &n, &ids);
    for (i = 0; i < n; i++) {
        if (!p->Mouse.UsesIds || reps[i].Id == p->Mouse.ReportId)
            p->MouseLen = (ULONG)(reps[i].Bits[0] + 7) / 8 + (p->Mouse.UsesIds ? 1 : 0);
    }
}

int upad_family_report(UPAD *p, const UCHAR *Rep, ULONG Len)
{
    if (p->MouseLen == 0 || Len != p->MouseLen) return 0;
    if (!p->Mouse.UsesIds) MouseReport(p, Rep, Len);
    else if (Rep[0] == p->Mouse.ReportId) MouseReport(p, Rep + 1, Len - 1);
    else return 0;
    return 1;
}

void upad_input(UPAD *p, const UCHAR *Rep, ULONG Len)
{
    if (Len == 0) return;
    if (p->Plain) {
        if (!p->Mouse.UsesIds) MouseReport(p, Rep, Len);
        else if (Rep[0] == p->Mouse.ReportId) MouseReport(p, Rep + 1, Len - 1);
        return;
    }
    if (!p->Layout.UsesIds || Rep[0] == p->Layout.ReportId) {
        /* the pad is in touch mode again: its mouse reports, and their buttons, are over */
        PassPointer(p, 0, 0, 0, 0);
        p->Taken |= 1;
        if (p->Gestures) PtpReport(&p->Ptp, Rep, Len, NULL);
    } else if (p->HaveMouse && Rep[0] == p->Mouse.ReportId) {
        MouseReport(p, Rep + 1, Len - 1);
    }
}

static int InGap(const UPAD *p)
{
    return p->Gap && OsTimeMs() - p->ChangeMs < UPAD_GAP_MS;
}

void upad_tick(UPAD *p)
{
    if (!p->Plain) PtpTick(&p->Ptp, NULL);
    if (p->Nudge && p->Count == 0 && !InGap(p)) {
        p->Nudge--;
        p->ChangeMs = OsTimeMs();
        Mouse(p, p->Nudge ? 1 : -1, 0, 0, 0);
    }
}

int upad_busy(const UPAD *p)
{
    /* without a reader what is due just waits for one */
    if (p->Gap && (p->Count ? !upad_pending(p) : p->Nudge != 0)) return 1;
    return p->Plain ? 0 : PtpBusy(&p->Ptp) || p->Ptp.CtrlDown;
}

void upad_release(UPAD *p)
{
    UCHAR held = (UCHAR)(p->EngineButtons | p->MouseButtons | p->SentButtons);

    /* what is still unread no longer matters: the release is what the host reads next */
    p->Count = 0;
    p->EngineButtons = p->MouseButtons = 0;
    if (!p->Plain) Engine(p, p->PadType);   /* PtpInit lets a pinch's Ctrl go first */
    p->Count = 0;                       /* what it queued on the way is said below */
    if (p->SentCtrl) Append(p, 1, 0);
    p->Ctrl = 0;
    if (held) Append(p, 0, 0);
}

#ifdef PTP_LIVE
void upad_live_input(UPAD *p)
{
    UCHAR taken = p->Taken;

    p->Taken = 0;
    /* A part of a frame says nothing yet of the contacts it does not name. */
    if (!RDCH_LIVE_ON(&rdch_live) || !taken || ((taken & 1) && p->Ptp.Seen < p->Ptp.Expect)) return;
    p->ButtonPeriod = rdch_live.period;
    if (!(taken & 1)) return;
    p->LivePeriod = rdch_live.period;
    if (!p->Plain && p->Gestures)
        rdch_live_touch(&rdch_live, &p->Live, OsTimeMs(), (ULONG)p->Ptp.PrevN);
}

void upad_live(const UPAD *p, struct rdch_live_row *Row, ULONG Now)
{
    int seen = p->LivePeriod == rdch_live.period;

    rdch_live_fill(Row, &rdch_live, &p->Live, Now);
    if (!p->Plain && p->Gestures) PtpLive(&p->Ptp, Row, (BOOLEAN)seen);
    if (!seen) {
        /* What is known is from before: perhaps another session's. */
        Row->flags &= ~(rdch_u32)(RDCH_LV_S_CONTACTS | RDCH_LV_S_HW_BUTTONS);
        Row->hw_buttons = 0;
        if (p->ButtonPeriod != rdch_live.period) return;
    }
    Row->hw_buttons |= p->MouseButtons;
    Row->flags |= RDCH_LV_S_HW_BUTTONS;
}
#endif

/* ---- the presented device ---- */

static LONG Clamp(LONG *Left, LONG Limit)
{
    LONG v = *Left;

    if (v > Limit) v = Limit;
    if (v < -Limit) v = -Limit;
    *Left -= v;
    return v;
}

int upad_owed(const UPAD *p)
{
    return p->Gap && (p->Count || p->Nudge);
}

int upad_pending(const UPAD *p)
{
    const UPAD_EVENT *e = &p->Queue[p->Head];

    return p->Count != 0 && (e->Keyboard || e->Buttons == p->SentButtons || !InGap(p));
}

ULONG upad_take(UPAD *p, UCHAR *Out, ULONG Max)
{
    UPAD_EVENT *e;
    LONG x, y, w, h;

    if (!upad_pending(p)) return 0;
    e = At(p, 0);
    if (e->Keyboard) {
        if (Max < 9) return 0;
        UsbMemSet(Out, 0, 9);
        Out[0] = UPAD_ID_KEYBOARD;
        Out[1] = e->Buttons;            /* bit 0: left Ctrl */
        p->SentCtrl = e->Buttons;
    } else {
        if (Max < 8) return 0;
        if (p->Nudge == 1 && e->Buttons != p->SentButtons) e->Dx--;    /* the step back goes with this change */
        x = Clamp(&e->Dx, UMAX_XY);
        y = Clamp(&e->Dy, UMAX_XY);
        w = Clamp(&e->Wheel, UMAX_WHEEL);
        h = Clamp(&e->Pan, UMAX_WHEEL);
        Out[0] = UPAD_ID_MOUSE;
        Out[1] = e->Buttons;
        if (p->Gap && e->Buttons != p->SentButtons) {
            p->ChangeMs = OsTimeMs();
            p->Nudge = (UCHAR)(e->Buttons ? 0 : 2);
        } else if (p->Nudge == 2 && !InGap(p) && (x || y)) {
            p->Nudge = 0;               /* the finger has moved it: the state is told */
        }
        p->SentButtons = e->Buttons;
        Out[2] = (UCHAR)x;
        Out[3] = (UCHAR)((ULONG)x >> 8);
        Out[4] = (UCHAR)y;
        Out[5] = (UCHAR)((ULONG)y >> 8);
        Out[6] = (UCHAR)w;
        Out[7] = (UCHAR)h;
        if (e->Dx || e->Dy || e->Wheel || e->Pan) return 8;   /* the rest goes next */
    }
    p->Head = (p->Head + 1) % UPAD_QUEUE;
    p->Count--;
    return e->Keyboard ? 9 : 8;
}

ULONG upad_report_descriptor(const UPAD *p, UCHAR *Out, ULONG Max)
{
    ULONG n = sizeof(MouseDesc) + (p->Pinch ? sizeof(KeyboardDesc) : 0);

    if (Max < n) return 0;
    UsbMemCpy(Out, MouseDesc, sizeof(MouseDesc));
    if (p->Pinch) UsbMemCpy(Out + sizeof(MouseDesc), KeyboardDesc, sizeof(KeyboardDesc));
    return n;
}
