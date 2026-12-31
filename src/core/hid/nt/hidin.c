/*
 * hidin.c - keyboard and pointer report translation for HID input that is not
 * USB (HID over I2C, and the touch pad engine's HidExtMouse).  The reports go
 * through the same code as WINUSB's USB HID driver, copied by range from the
 * arrived file (src/host/nt/arrived/usbhid.c, removed once this file is in
 * place); the USB attach, arm, done, quiesce, class request, reset and detach
 * code is not copied.  Each function below is listed with its usbhid.c lines.
 *
 *   HID_DIGI / HID_DEV (cut to the fields the copied functions use)  16-64
 *   KbdReport        139-229
 *   ScaleAbs         231-251
 *   HidButtons       255-276
 *   HidButtonCount   279-294
 *   PtrButtons       296-320
 *   DigiReport       330-416
 *   DigiTick         419-447
 *   MouseReport      449-540
 *   HidSetLeds       1020-1024
 *   HidService       worker LED delivery: usbhid.c 945-960, the non-USB branch
 *   HidKeyboardCount 1036-1047
 *   HidMouseCount    1049-1060
 *   HidMouseButtons  1062-1074
 *   HidMouseHasWheel 1076-1087
 *   HidExtAdd        1092-1120
 *   HidExtSecond     1122-1131
 *   HidExtReport     1133-1147
 *   HidExtMouse      1149-1180
 *   HidExtRemove     1182-1211
 *
 * KbdReport, HidTick and HidSetTypematic call hidkeyboard.c for the key
 * diff and typematic logic.  See its usbhid.c line table for those parts.
 *
 * DigiTick and HidExtRemove differ from usbhid.c: DigiTick walks HidDevs under
 * the global lock (usbhid.c read each entry before taking it), and HidExtRemove
 * unlinks a device before freeing it, so the poll timer can never dereference a
 * device another CPU has removed and freed.  The count and wheel queries
 * (HidKeyboardCount, HidMouseCount, HidMouseButtons, HidMouseHasWheel) also walk
 * HidDevs under the same lock, so a class-driver attributes request cannot hold
 * a device while shutdown unlinks and frees it.
 */

#include "usbinput.h"
#include "hidkeyboard.h"
#ifdef PLAT_HIDI_TOUCH
#include "i2chid.h"
#include "touchhost.h"
#ifdef RDC_NT_STATUS
#include "rdchstat.h"
#endif
#ifndef USB_HARNESS
#include "ntdrv.h"
#include "rdchsetrd.h"
#endif
#ifdef RDC_NT_CAL
#include "calnt.h"
#endif
#endif

#ifdef RDC_NT_STATUS
#include "rdchlive.h"
#include "hidlive.h"
#ifdef PLAT_HIDI_TOUCH
#include "touch.h"
#include "calib.h"
#include "twlive.h"
#endif
#endif

#define HID_MAX         16
#define HID_KBD         1
#define HID_MOUSE       2

/* a touch screen or pen of a HID interface (up to two per interface) */
typedef struct _HID_DIGI {
    UCHAR   Tracking;           /* a contact id is followed (multi-touch screens) */
    UCHAR   Down;               /* the tip / finger touches */
    UCHAR   Pending;            /* touch screen: no button yet (tap, drag or hold decides) */
    UCHAR   Held;               /* touch screen: the hold was a right click, no left button */
#if defined(PLAT_HIDI_TOUCH) && defined(RDC_NT_STATUS)
    ULONG   Activity;
    ULONG   ActivityEpoch;
#endif
    ULONG   Id;                 /* the followed contact */
    ULONG   DownMs;
    LONG    X0, Y0;             /* where the finger came down (0..65535) */
    LONG    X, Y;               /* the last position */
} HID_DIGI;

#ifdef PLAT_HIDI_TOUCH
typedef struct _TOUCH_BATCH {
    /* One engine call: up to six reset events, ten key transitions,
       and at most six further pointer and Ctrl events. */
    struct touchhost_event Events[24];
    unsigned Count;
} TOUCH_BATCH;
#endif

typedef struct _HID_DEV {
    HID_KBD_REPEAT      Repeat;         /* first member for WDM owner delivery */
#ifdef PLAT_HIDI_TOUCH
    void *Touch;
    UCHAR TouchFrames;          /* the touch host takes decoded frames (record 0031) */
#ifdef RDC_NT_STATUS
    ULONG TouchEpoch;
#endif
    TOUCH_BATCH *TouchBatch;
#ifdef RDC_NT_CAL
    NT_CAL Cal;                 /* linked only while the touch engine delivers */
#endif
#endif
#ifdef RDC_NT_STATUS
    struct rdch_live_data Live;     /* record 0047 */
    ULONG LiveGeneration;
    UCHAR LiveOwn;                  /* a stick, whose own motion counts */
    UCHAR LiveLayout;               /* 1: the output is of Layout2 */
#ifdef PLAT_HIDI_TOUCH
    struct tw_live TouchLive;
#endif
#endif
    UCHAR               Kind;
    UCHAR               BootMode;
    UCHAR               Gone;
    UCHAR               PrevButtons;
    UCHAR               PrevTip;
    UCHAR               Ext;            /* not a USB device (HID over I2C) */
    UCHAR               HasLayout2;
    HID_KBD_STATE       Keys;
    HID_KBD_LEDS        Leds;
    HID_MOUSE_LAYOUT    Layout;
    HID_MOUSE_LAYOUT    Layout2;
    LONG                PrevX;
    LONG                PrevY;
    LONG                RemX;
    LONG                RemY;
    HID_LED_FN          LedNotify;
    HID_KBD_LED_WRITE   LedWrite;
    void               *LedCtx;
    UCHAR               LayBtn[2];      /* the buttons each layout holds down */
    HID_DIGI            Dg[2];
#if defined(PLAT_SMB_WDM) || defined(PLAT_HIDI_WDM)
    void (*MouseOutput)(void *, const USB_MOUSE_EVENT *);
    void *MouseContext;
#endif
#ifdef PLAT_HIDI_WDM
    void (*KbdOutput)(void *, const USB_KEY_EVENT *, ULONG);
    void *KbdContext;
#endif
} HID_DEV;

static ULONG TouchHold = 0xFFFFFFFF;    /* TouchHoldTime: hold a finger still = right click (0 = off) */

static HID_DEV *HidDevs[HID_MAX];
#ifdef RDC_NT_STATUS
static ULONG LiveSerial;
#endif
static volatile ULONG LedWanted;
/* Typematic transitions and the repeat deadline use the global lock. */
static HID_TYPEMATIC Typematic = HID_TYPEMATIC_DEFAULT;

static void ExtMouseOutput(HID_DEV *H, const USB_MOUSE_EVENT *Event);

static void KbdOutput(HID_DEV *H, const USB_KEY_EVENT *Events, ULONG Count)
{
#ifdef RDC_NT_STATUS
    if (H != NULL && RDCH_LIVE_ON(&rdch_live)) rdch_live_key(&rdch_live, &H->Live, OsTimeMs());
#endif
#ifdef PLAT_HIDI_WDM
    if (H != NULL && H->KbdOutput != NULL) {
        H->KbdOutput(H->KbdContext, Events, Count);
        return;
    }
#else
    (void)H;
#endif
    OsKbdInput(Events, Count);
}

static void KbdReport(HID_DEV *h, const UCHAR *Rep, ULONG Len)
{
    USB_KEY_EVENT ev[HID_KBD_EVENTS];
    ULONG n;
    HID_KBD_CHANGES changes;
    OS_IRQL irql;
    unsigned i;

    if (Len < 3) {
        return;
    }
    UsbLog(LOG_TRACE, "kbd report (%u bytes)\n", Len);
    n = HidKbdDiff(&h->Keys, Rep, Len, ev, &changes);
    if (changes.Normal) {
        irql = OsLock();
        for (i = 0; i < changes.NReleased; i++) {
#ifndef PLAT_HIDI_WDM
            /* The legacy class stream cancels the global repeat by usage. */
            HidKbdRepeatRelease(&Typematic, Typematic.Owner, changes.Released[i]);
#endif
            HidKbdRepeatRelease(&Typematic, &h->Repeat, changes.Released[i]);
        }
        for (i = 0; i < changes.NPressed; i++) {
            HidKbdRepeatStart(&Typematic, &h->Repeat, changes.Pressed[i],
                              changes.Codes[i], OsTimeMs());
        }
        OsUnlock(irql);
    }
    if (n != 0) {
        KbdOutput(h, ev, n);
    }
}

static LONG ScaleAbs(LONG v, const HID_FIELD *f)
{
    ULONG range = (ULONG)(f->Max - f->Min);
    ULONG val;

    if (f->Max <= f->Min) {
        return 0;
    }
    if (v < f->Min) {
        v = f->Min;
    }
    if (v > f->Max) {
        v = f->Max;
    }
    val = (ULONG)(v - f->Min);
    while (range > 65535) {
        range >>= 1;
        val >>= 1;
    }
    return (LONG)(val * 65535UL / range);
}

/* buttons 1-5 of a report (bit 0 = button 1); the buttons may come in two
   fields and need not start at button 1 */
static UCHAR HidButtons(const HID_MOUSE_LAYOUT *L, const UCHAR *Rep, ULONG Len)
{
    UCHAR b = 0;
    int f, i;

    for (f = 0; f < 2; f++) {
        const HID_FIELD *fl = f ? &L->Buttons2 : &L->Buttons;
        ULONG first = f ? L->Buttons2First : L->ButtonsFirst;
        if (!fl->Valid) {
            continue;
        }
        if (first == 0) {
            first = 1;
        }
        for (i = 0; i < fl->Count && first + i <= 5; i++) {
            if (HidGetField(Rep, Len, fl, (ULONG)i)) {
                b |= (UCHAR)(1 << (first + i - 1));
            }
        }
    }
    return b;
}

/* highest button number (up to 5) of a layout */
static ULONG HidButtonCount(const HID_MOUSE_LAYOUT *L)
{
    ULONG n = 0;
    ULONG top;

    if (L->Buttons.Valid) {
        n = (L->ButtonsFirst ? L->ButtonsFirst : 1) + L->Buttons.Count - 1;
    }
    if (L->Buttons2.Valid) {
        top = (L->Buttons2First ? L->Buttons2First : 1) + L->Buttons2.Count - 1;
        if (top > n) {
            n = top;
        }
    }
    return n > 5 ? 5 : n;
}

static void PtrButtons(HID_DEV *h, int Li, UCHAR B, BOOLEAN Abs, LONG X, LONG Y)
{
    static const USHORT down[5] = { UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN, UMOU_B4_DOWN, UMOU_B5_DOWN };
    static const USHORT up[5] = { UMOU_LEFT_UP, UMOU_RIGHT_UP, UMOU_MIDDLE_UP, UMOU_B4_UP, UMOU_B5_UP };
    USB_MOUSE_EVENT e;
    UCHAR all, diff;
    int i;

    UsbMemSet(&e, 0, sizeof(e));
    h->LayBtn[Li] = B;
#ifdef RDC_NT_STATUS
    h->LiveLayout = (UCHAR)Li;
#endif
    all = (UCHAR)(h->LayBtn[0] | h->LayBtn[1]);
    diff = (UCHAR)(all ^ h->PrevButtons);
    for (i = 0; i < 5; i++) {
        if (diff & (1 << i)) {
            e.ButtonFlags |= (all & (1 << i)) ? down[i] : up[i];
        }
    }
    h->PrevButtons = all;
    e.Absolute = Abs;
    e.X = X;
    e.Y = Y;
    if (e.ButtonFlags != 0 || Abs) {
        ExtMouseOutput(h, &e);
    }
}

#if defined(PLAT_HIDI_TOUCH) && defined(RDC_NT_STATUS)
/* Record 0047, for a digitizer without the touch engine. */
static void DigiSeen(HID_DEV *h, const HID_MOUSE_LAYOUT *l, const UCHAR *Rep, ULONG Len, UCHAR Tip,
                     UCHAR InRange, LONG X, LONG Y)
{
    struct tw_frame frame;
    BOOLEAN pen = (BOOLEAN)(l->App != 0x000D0004);

    UsbMemSet(&frame, 0, sizeof(frame));
    frame.app = pen ? TW_APP_PEN : TW_APP_TOUCHSCREEN;
    frame.n = (Tip || (pen && InRange)) ? 1 : 0;
    frame.c[0].x = (USHORT)X;
    frame.c[0].y = (USHORT)Y;
    if (Tip) frame.c[0].flags |= TW_CF_TIP;
    if (pen && l->Barrel.Valid && HidGetField(Rep, Len, &l->Barrel, 0)) frame.c[0].flags |= TW_CF_BARREL;
    if (pen && l->Eraser.Valid && HidGetField(Rep, Len, &l->Eraser, 0)) frame.c[0].flags |= TW_CF_ERASER;
    tw_live_frame(&h->TouchLive, &frame, OsTimeMs());
}
#endif

/*
 * A digitizer report: touch screens (one finger is the pointer; a tap is a
 * left click, a finger that moves drags, a finger held still is a right click
 * after TouchHoldTime ms), pens and tablets (tip = left button, barrel = right,
 * secondary barrel = middle, eraser = left; a pen in range moves the pointer
 * without clicking, a pen out of range leaves the pointer where it is).
 * Returns FALSE when the report is not for the pointer (another finger).
 */
static BOOLEAN DigiReport(HID_DEV *h, int Li, const HID_MOUSE_LAYOUT *l, const UCHAR *Rep, ULONG Len,
                          UCHAR *Buttons, USB_MOUSE_EVENT *E, ULONG Epoch)
{
    HID_DIGI *s = &h->Dg[Li];
    BOOLEAN touch = (BOOLEAN)(l->App == 0x000D0004);
    UCHAR tip = (UCHAR)(l->Tip.Valid ? HidGetField(Rep, Len, &l->Tip, 0) != 0 : (*Buttons & 1));
    UCHAR inr = (UCHAR)(l->InRange.Valid ? HidGetField(Rep, Len, &l->InRange, 0) != 0 : 1);
    UCHAR b = 0, click = 0;
    LONG x = ScaleAbs(HidGetField(Rep, Len, &l->X, 0), &l->X);
    LONG y = ScaleAbs(HidGetField(Rep, Len, &l->Y, 0), &l->Y);
    OS_IRQL irql;

    if (TouchHold == 0xFFFFFFFF) {
#if defined(USB_HARNESS) || !defined(PLAT_HIDI_TOUCH)
        TouchHold = OsGetConfig("TouchHoldTime", 900);
#else
        TouchHold = RdcGetConfig("TouchHoldTime", 900);
#endif
    }
    if (l->Conf.Valid && !HidGetField(Rep, Len, &l->Conf, 0)) {
        tip = 0;                                    /* a palm */
    }
    if (l->ContactId.Valid) {
        ULONG id = (ULONG)HidGetField(Rep, Len, &l->ContactId, 0);
        if (s->Tracking && id != s->Id) {
            return FALSE;                           /* another finger: not the pointer */
        }
        if (!s->Tracking) {
            if (!tip) {
                return FALSE;
            }
            s->Tracking = 1;
            s->Id = id;
        }
        if (!tip) {
            s->Tracking = 0;
        }
    }
#if defined(PLAT_HIDI_TOUCH) && defined(RDC_NT_STATUS)
    s->Activity = tip ? RDCH_ST_S_TOUCHING : 0;
    if (!touch && inr) s->Activity |= RDCH_ST_S_PEN_IN_RANGE;
    s->ActivityEpoch = Epoch;
    if (RDCH_LIVE_ON(&rdch_live) && Epoch == rdch_live.epoch) DigiSeen(h, l, Rep, Len, tip, inr, x, y);
#else
    (void)Epoch;
#endif
    if (!inr && !tip) {
        /* out of range: the buttons go up, the pointer stays */
        irql = OsLock();
        s->Down = s->Pending = s->Held = 0;
        OsUnlock(irql);
        *Buttons = 0;
        E->Absolute = 0;
        E->X = E->Y = 0;
        return TRUE;
    }
    if (touch) {
        irql = OsLock();
        if (tip && !s->Down) {
            s->Down = 1;
            s->Pending = (UCHAR)(TouchHold != 0);
            s->Held = 0;
            s->DownMs = OsTimeMs();
            s->X0 = x;
            s->Y0 = y;
        }
        if (tip && s->Pending) {
            LONG mx = x - s->X0, my = y - s->Y0;
            if (mx < 0) mx = -mx;
            if (my < 0) my = -my;
            if (mx + my > 65535 / 60) {
                s->Pending = 0;                     /* moving: a drag with the left button */
            }
        }
        if (!tip && s->Down) {
            click = s->Pending;                     /* a short tap: one left click */
            s->Down = s->Pending = s->Held = 0;
        }
        b = (UCHAR)((tip && !s->Pending && !s->Held) ? 1 : 0);
        s->X = x;
        s->Y = y;
        OsUnlock(irql);
        if (click) {
            PtrButtons(h, Li, 1, TRUE, x, y);
        }
    } else {
        if (tip) b |= 1;
        if (l->Eraser.Valid && HidGetField(Rep, Len, &l->Eraser, 0)) b |= 1;
        if (l->Barrel.Valid && HidGetField(Rep, Len, &l->Barrel, 0)) b |= 2;
        if (l->Barrel2.Valid && HidGetField(Rep, Len, &l->Barrel2, 0)) b |= 4;
        b |= (UCHAR)(*Buttons & 0x1E);              /* a tablet's own buttons beyond the tip */
        s->Down = tip;
    }
    *Buttons = b;
    E->Absolute = 1;
    E->X = x;
    E->Y = y;
    return TRUE;
}

/* the hold of a touch screen finger: a right click (HidTick) */
static void DigiTick(ULONG Now)
{
    OS_IRQL irql;
    int i, d;

    if (TouchHold == 0 || TouchHold == 0xFFFFFFFF) {
        return;
    }
    /* the walk and the state it touches are under the global lock, so HidExtRemove,
       which unlinks and frees a device only while it holds the same lock, cannot free
       one the timer is examining (usbhid.c walked HidDevs before taking the lock and
       freed the object right after clearing the slot, which raced with this timer) */
    irql = OsLock();
    for (i = 0; i < HID_MAX; i++) {
        HID_DEV *h = HidDevs[i];
        if (h == NULL || h->Kind != HID_MOUSE || h->Gone) {
            continue;
        }
        for (d = 0; d < 2; d++) {
            HID_DIGI *s = &h->Dg[d];
            if (s->Down && s->Pending && (LONG)(Now - s->DownMs) >= (LONG)TouchHold) {
                s->Pending = 0;
                s->Held = 1;
                PtrButtons(h, d, 2, TRUE, s->X, s->Y);
                PtrButtons(h, d, 0, TRUE, s->X, s->Y);
            }
        }
    }
    OsUnlock(irql);
}

static void MouseReport(HID_DEV *h, const UCHAR *Rep, ULONG Len, ULONG Epoch)
{
    USB_MOUSE_EVENT e;
    UCHAR buttons = 0;
    UCHAR diff;
    static const USHORT down[5] = { UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN, UMOU_B4_DOWN, UMOU_B5_DOWN };
    static const USHORT up[5] = { UMOU_LEFT_UP, UMOU_RIGHT_UP, UMOU_MIDDLE_UP, UMOU_B4_UP, UMOU_B5_UP };
    int i, li = 0;

    UsbMemSet(&e, 0, sizeof(e));
    if (h->BootMode) {
        if (Len < 3) {
            return;
        }
        /* bits 3 and 4 are buttons 4 and 5 on the mice that have them (the
           boot report leaves bits 3-7 to the device) */
        buttons = (UCHAR)(Rep[0] & 0x1F);
        e.X = (CHAR)Rep[1];
        e.Y = (CHAR)Rep[2];
    } else {
        HID_MOUSE_LAYOUT *l = &h->Layout;
        if (l->UsesIds) {
            if (Len < 1) {
                return;
            }
            if (Rep[0] != l->ReportId) {
                if (!h->HasLayout2 || Rep[0] != h->Layout2.ReportId) {
                    return;
                }
                l = &h->Layout2;
                li = 1;
            }
            Rep++;
            Len--;
        }
        buttons = HidButtons(l, Rep, Len);
        if (l->Kind == HID_PTR_DIGITIZER) {
            if (!DigiReport(h, li, l, Rep, Len, &buttons, &e, Epoch)) {
                return;
            }
        } else if (l->Kind == HID_PTR_TOUCHPAD) {
            /* finger position to relative motion while the finger is down */
            LONG x = HidGetField(Rep, Len, &l->X, 0);
            LONG y = HidGetField(Rep, Len, &l->Y, 0);
            UCHAR tip = (UCHAR)(l->Tip.Valid ? (HidGetField(Rep, Len, &l->Tip, 0) != 0) : 1);
            LONG range = l->X.Max - l->X.Min;
            if (tip && h->PrevTip && range > 0) {
                LONG dx = (x - h->PrevX) * 1600 + h->RemX;
                LONG dy = (y - h->PrevY) * 1600 + h->RemY;
                e.X = dx / range;
                e.Y = dy / range;
                h->RemX = dx - e.X * range;
                h->RemY = dy - e.Y * range;
            } else {
                h->RemX = h->RemY = 0;
            }
            h->PrevTip = tip;
            h->PrevX = x;
            h->PrevY = y;
        } else if (l->X.Relative) {
            e.X = HidGetField(Rep, Len, &l->X, 0);
            e.Y = HidGetField(Rep, Len, &l->Y, 0);
        } else {
            e.Absolute = 1;
            e.X = ScaleAbs(HidGetField(Rep, Len, &l->X, 0), &l->X);
            e.Y = ScaleAbs(HidGetField(Rep, Len, &l->Y, 0), &l->Y);
        }
        if (l->Wheel.Valid) {
            e.Wheel = (SHORT)HidGetField(Rep, Len, &l->Wheel, 0);
        }
        if (l->Pan.Valid) {
            e.Pan = (SHORT)HidGetField(Rep, Len, &l->Pan, 0);
        }
    }
    /* the buttons of both pointers of the interface together (pen + touch) */
    h->LayBtn[li] = buttons;
#ifdef RDC_NT_STATUS
    h->LiveLayout = (UCHAR)li;
#endif
    buttons = (UCHAR)(h->LayBtn[0] | h->LayBtn[1]);
    diff = (UCHAR)(buttons ^ h->PrevButtons);
    for (i = 0; i < 5; i++) {
        if (diff & (1 << i)) {
            e.ButtonFlags |= (buttons & (1 << i)) ? down[i] : up[i];
        }
    }
    h->PrevButtons = buttons;
    if (e.Wheel != 0) {
        e.ButtonFlags |= UMOU_WHEEL;
    }
    if (e.ButtonFlags == 0 && e.X == 0 && e.Y == 0 && !e.Absolute && e.Pan == 0) {
        return;
    }
    ExtMouseOutput(h, &e);
}

#ifdef PLAT_HIDI_TOUCH
static void TouchFinish(HID_DEV *h, TOUCH_BATCH *batch, OS_IRQL irql);

/* The worker owns touch reports, ticks and removal. Finishing each batch
   before the next call preserves both event order and the device lifetime. */
static void TouchTickDevices(void)
{
    int i;

    for (i = 0; i < HID_MAX; i++) {
        TOUCH_BATCH batch;
        OS_IRQL irql = OsLock();
        HID_DEV *h = HidDevs[i];

        if (h == NULL || h->Touch == NULL) {
            OsUnlock(irql);
            continue;
        }
        batch.Count = 0;
        h->TouchBatch = &batch;
        TouchHostTick(h->Touch, OsTimeMs());
        TouchFinish(h, &batch, irql);
    }
}
#endif

void HidTick(void)
{
    USB_KEY_EVENT ev;
    BOOLEAN fire = FALSE;
    OS_IRQL irql;
    ULONG now = OsTimeMs();
#ifdef PLAT_HIDI_WDM
    HID_DEV *owner = NULL;
#endif

    irql = OsLock();
    fire = (BOOLEAN)HidKbdRepeat(&Typematic, now, &ev);
#ifdef PLAT_HIDI_WDM
    if (fire) owner = (HID_DEV *)Typematic.Owner;
#endif
    OsUnlock(irql);
    if (fire) {
#ifdef PLAT_HIDI_WDM
        /* This image calls HidTick on its serialized passive worker. */
        KbdOutput(owner, &ev, 1);
#else
        OsKbdInput(&ev, 1);
#endif
    }
    DigiTick(now);
#ifdef PLAT_HIDI_TOUCH
#ifdef PLAT_HIDI_WDM
    TouchTickDevices();
#else
    /* A DPC must not deliver a touch tick ahead of the worker's report batch. */
    {
        int i;
        BOOLEAN busy = FALSE;

        irql = OsLock();
        for (i = 0; i < HID_MAX; i++) {
            HID_DEV *h = HidDevs[i];
            if (h != NULL && h->Touch != NULL && TouchHostBusy(h->Touch)) {
                busy = TRUE;
                break;
            }
        }
        OsUnlock(irql);
        if (busy) OsWakeWorker();
    }
#endif
#endif
}

void HidSetLeds(ULONG NtIndicators)
{
    LedWanted = NtIndicators;
    OsWakeWorker();
}

static int WriteLeds(void *Ctx, wh_u8 Mask)
{
    HID_DEV *h = (HID_DEV *)Ctx;

    if (h->LedWrite) return h->LedWrite(h->LedCtx, Mask);
    /* The pinned interface also accepts an infallible notification sink. */
    h->LedNotify(h->LedCtx, Mask);
    return 0;
}

/* the worker delivers a changed lock-key LED state to every non-USB keyboard's
   callback (usbhid.c HidService's non-USB branch; the USB SET_REPORT path is gone) */
void HidService(void)
{
    UCHAR hidLeds;
    ULONG want = LedWanted;
    int i;
    int retry = 0;

#if defined(PLAT_HIDI_TOUCH) && !defined(PLAT_HIDI_WDM)
    TouchTickDevices();
#endif
    hidLeds = HidKbdLedState(want);
    for (i = 0; i < HID_MAX; i++) {
        HID_DEV *h = HidDevs[i];
        if (h == NULL || h->Gone || h->Kind != HID_KBD ||
            (h->LedNotify == NULL && h->LedWrite == NULL)) {
            continue;
        }
        retry |= HidKbdLedService(&h->Leds, hidLeds, WriteLeds, h);
    }
    if (retry) OsWakeWorker();
}

int HidExtLedResult(void *Handle, UCHAR *Attempts)
{
    HID_DEV *h = (HID_DEV *)Handle;

    *Attempts = h->Leds.Attempts;
    return h->Leds.Status;
}

void HidSetTypematic(ULONG DelayMs, ULONG RateCps)
{
    OS_IRQL irql = OsLock();

    HidKbdTypematic(&Typematic, DelayMs, RateCps);
    OsUnlock(irql);
}

ULONG HidKeyboardCount(void)
{
    ULONG n = 0;
    OS_IRQL irql;
    int i;

    irql = OsLock();
    for (i = 0; i < HID_MAX; i++) {
        if (HidDevs[i] != NULL && HidDevs[i]->Kind == HID_KBD) {
            n++;
        }
    }
    OsUnlock(irql);
    return n;
}

ULONG HidMouseCount(void)
{
    ULONG n = 0;
    OS_IRQL irql;
    int i;

    irql = OsLock();
    for (i = 0; i < HID_MAX; i++) {
        if (HidDevs[i] != NULL && HidDevs[i]->Kind == HID_MOUSE) {
            n++;
        }
    }
    OsUnlock(irql);
    return n;
}

ULONG HidMouseButtons(void)
{
    ULONG n = 3;
    OS_IRQL irql;
    int i;

    irql = OsLock();
    for (i = 0; i < HID_MAX; i++) {
        HID_DEV *h = HidDevs[i];
        if (h != NULL && h->Kind == HID_MOUSE && !h->BootMode && HidButtonCount(&h->Layout) > n) {
            n = HidButtonCount(&h->Layout);
        }
    }
    OsUnlock(irql);
    return n;
}

BOOLEAN HidMouseHasWheel(void)
{
    OS_IRQL irql;
    int i;

    irql = OsLock();
    for (i = 0; i < HID_MAX; i++) {
        HID_DEV *h = HidDevs[i];
        if (h != NULL && h->Kind == HID_MOUSE && !h->BootMode &&
            (h->Layout.Wheel.Valid
#ifdef PLAT_HIDI_TOUCH
             || h->Touch != NULL
#endif
            )) {
            OsUnlock(irql);
            return TRUE;
        }
    }
    OsUnlock(irql);
    return OsGetConfig("ReportWheel", 1) ? TRUE : FALSE;
}

/* ------------------------------------------------------------------ */
/* keyboards and pointers that are not USB devices                     */

static void *ExtAdd(UCHAR Kind, const HID_MOUSE_LAYOUT *Layout, HID_LED_FN LedNotify,
                    HID_KBD_LED_WRITE LedWrite, void *LedCtx)
{
    HID_DEV *h;
    int slot;

    for (slot = 0; slot < HID_MAX; slot++) {
        if (HidDevs[slot] == NULL) {
            break;
        }
    }
    if (slot == HID_MAX) {
        return NULL;
    }
    h = (HID_DEV *)OsAlloc(sizeof(HID_DEV));
    if (h == NULL) {
        return NULL;
    }
#ifdef RDC_NT_STATUS
    if (++LiveSerial == 0) ++LiveSerial;
    h->LiveGeneration = LiveSerial;
#endif
    h->Ext = 1;
    h->Kind = (Kind == HID_EXT_KBD) ? HID_KBD : HID_MOUSE;
    if (Layout != NULL) {
        h->Layout = *Layout;
    }
    h->LedNotify = LedNotify;
    h->LedWrite = LedWrite;
    h->LedCtx = LedCtx;
    {
        static const HID_KBD_LEDS initial = HID_KBD_LED_INITIAL;

        h->Leds = initial;
    }
    HidDevs[slot] = h;
    OsWakeWorker();
    return h;
}

void *HidExtAdd(UCHAR Kind, const HID_MOUSE_LAYOUT *Layout, HID_LED_FN LedFn, void *LedCtx)
{
    return ExtAdd(Kind, Layout, LedFn, NULL, LedCtx);
}

void *HidExtAddKeyboard(HID_KBD_LED_WRITE Write, void *Ctx)
{
    return ExtAdd(HID_EXT_KBD, NULL, NULL, Write, Ctx);
}

/* the second digitizer of a HID over I2C device (pen + touch screen) */
void HidExtSecond(void *Handle, const HID_MOUSE_LAYOUT *Layout2)
{
    HID_DEV *h = (HID_DEV *)Handle;

    if (h != NULL && Layout2 != NULL) {
        h->Layout2 = *Layout2;
        h->HasLayout2 = 1;
    }
}

/* a mouse report in the layout given to HidExtAdd, or a keyboard report in
   the boot format; worker context */
static void ExtReport(void *Handle, const UCHAR *Rep, ULONG Len, ULONG Epoch)
{
    HID_DEV *h = (HID_DEV *)Handle;

    if (h == NULL || h->Gone) {
        return;
    }
#ifdef PLAT_HIDI_TOUCH
    if (h->Touch != NULL) {
        TOUCH_BATCH batch;
        OS_IRQL irql = OsLock();

#ifdef RDC_NT_STATUS
        ULONG frameEpoch;
#endif

        batch.Count = 0;
        h->TouchBatch = &batch;
#ifdef RDC_NT_STATUS
        if (TouchHostReportEpoch(h->Touch, Rep, Len, OsTimeMs(), Epoch, &frameEpoch))
            h->TouchEpoch = frameEpoch;
#else
        TouchHostReport(h->Touch, Rep, Len, OsTimeMs());
#endif
        TouchFinish(h, &batch, irql);
        return;
    }
#endif
    if (h->Kind == HID_KBD) {
        KbdReport(h, Rep, Len);
    } else {
        MouseReport(h, Rep, Len, Epoch);
    }
}

void HidExtReport(void *Handle, const UCHAR *Rep, ULONG Len)
{
    ExtReport(Handle, Rep, Len, 0);
}

#if defined(RDC_NT_STATUS) && defined(PLAT_HIDI_TOUCH)
void HidExtReportEpoch(void *Handle, const UCHAR *Rep, ULONG Len, ULONG Epoch)
{
    ExtReport(Handle, Rep, Len, Epoch);
}
#endif

#if defined(PLAT_SMB_WDM) || defined(PLAT_HIDI_WDM)
void HidExtSetMouseOutput(void *Handle, void (*Output)(void *, const USB_MOUSE_EVENT *), void *Context)
{
    HID_DEV *h = (HID_DEV *)Handle;

    if (h != NULL) {
        h->MouseOutput = Output;
        h->MouseContext = Context;
    }
}
#endif

#ifdef PLAT_HIDI_WDM
void HidExtSetKbdOutput(void *Handle, void (*Output)(void *, const USB_KEY_EVENT *, ULONG), void *Context)
{
    HID_DEV *h = (HID_DEV *)Handle;

    h->KbdOutput = Output;
    h->KbdContext = Context;
}
#endif

static void ExtMouseOutput(HID_DEV *H, const USB_MOUSE_EVENT *Event)
{
#ifdef RDC_NT_STATUS
    if (RDCH_LIVE_ON(&rdch_live) && !H->LiveOwn) {
        struct rdch_live_data *to = &H->Live;
        UCHAR buttons = H->PrevButtons;

#ifdef PLAT_HIDI_TOUCH
        if (H->Touch != NULL) {
            to = tw_live_sent(&H->TouchLive);
        } else {
            const HID_MOUSE_LAYOUT *l = H->LiveLayout ? &H->Layout2 : &H->Layout;

            /* Each layout's own: a pen's barrel is no button of the screen. */
            if (l->Kind == HID_PTR_DIGITIZER) {
                to = l->App == 0x000D0004 ? &H->TouchLive.screen_count : &H->TouchLive.pen_count;
                buttons = H->LayBtn[H->LiveLayout];
            }
        }
#endif
        rdch_live_pointer(&rdch_live, to, OsTimeMs(), buttons, Event->Absolute ? 0 : Event->X,
                          Event->Absolute ? 0 : Event->Y, Event->Wheel, Event->Pan);
    }
#endif
#if defined(PLAT_SMB_WDM) || defined(PLAT_HIDI_WDM)
    if (H->MouseOutput != NULL) {
        H->MouseOutput(H->MouseContext, Event);
        return;
    }
#else
    (void)H;
#endif
    OsMouseInput(Event);
}

static void ExtPointer(HID_DEV *h, BOOLEAN Absolute, UCHAR Buttons, LONG X, LONG Y,
                       SHORT Wheel, SHORT Pan)
{
    static const USHORT down[5] = { UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN, UMOU_B4_DOWN, UMOU_B5_DOWN };
    static const USHORT up[5] = { UMOU_LEFT_UP, UMOU_RIGHT_UP, UMOU_MIDDLE_UP, UMOU_B4_UP, UMOU_B5_UP };
    USB_MOUSE_EVENT e;
    UCHAR diff;
    int i;

    UsbMemSet(&e, 0, sizeof(e));
    diff = (UCHAR)((Buttons ^ h->PrevButtons) & 0x1F);
    for (i = 0; i < 5; i++) {
        if (diff & (1 << i)) {
            e.ButtonFlags |= (Buttons & (1 << i)) ? down[i] : up[i];
        }
    }
    h->PrevButtons = (UCHAR)(Buttons & 0x1F);
    e.Absolute = Absolute;
    e.X = X;
    e.Y = Y;
    e.Wheel = Wheel;
    e.Pan = Pan;
    if (Wheel != 0) {
        e.ButtonFlags |= UMOU_WHEEL;
    }
    if (e.ButtonFlags == 0 && !Absolute && X == 0 && Y == 0 && Pan == 0) {
        return;
    }
    ExtMouseOutput(h, &e);
}

void HidExtMouse(void *Handle, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    HID_DEV *h = (HID_DEV *)Handle;

    if (h != NULL && !h->Gone) ExtPointer(h, FALSE, Buttons, Dx, Dy, Wheel, Pan);
}

#ifdef RDC_NT_STATUS
/* Record 0047. The image serializes these with reports, set-up and removal. */
void HidExtLiveTouch(void *Handle, ULONG Fingers)
{
    HID_DEV *h = (HID_DEV *)Handle;

    if (h != NULL && RDCH_LIVE_ON(&rdch_live)) rdch_live_touch(&rdch_live, &h->Live, OsTimeMs(), Fingers);
}

/* A stick's own motion and buttons, before its middle button scrolls. */
void HidExtLiveStick(void *Handle, UCHAR Buttons, LONG Dx, LONG Dy)
{
    HID_DEV *h = (HID_DEV *)Handle;

    if (h == NULL) return;
    h->LiveOwn = 1;
    if (RDCH_LIVE_ON(&rdch_live)) rdch_live_pointer(&rdch_live, &h->Live, OsTimeMs(), Buttons, Dx, Dy, 0, 0);
}

void HidExtLiveFill(void *Handle, struct rdch_live_row *Row, ULONG Now)
{
    const HID_DEV *h = (const HID_DEV *)Handle;

    if (h != NULL) rdch_live_fill(Row, &rdch_live, &h->Live, Now);
}

/* The mice and keyboards, which have no Status row. */
ULONG HidLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now)
{
    ULONG count = 0;
    int i;

    for (i = 0; i < HID_MAX && count < Max; i++) {
        const HID_DEV *h = HidDevs[i];
        struct rdch_live_row *row = &Rows[count];

        if (h == NULL || h->Gone) continue;
        if (h->Kind == HID_KBD) {
            rdch_live_row(row, RDCH_LV_ID_KEYBOARD + i, h->LiveGeneration, RDCH_LV_KIND_KEYBOARD, 1);
        } else {
#ifdef PLAT_HIDI_TOUCH
            if (h->Touch != NULL) continue;
#endif
            if (h->Layout.Kind != HID_PTR_MOUSE) continue;
            rdch_live_row(row, RDCH_LV_ID_MOUSE + i, h->LiveGeneration, RDCH_LV_KIND_MOUSE, 1);
            row->hw_buttons = h->PrevButtons;
            row->flags |= RDCH_LV_S_HW_BUTTONS;
        }
        rdch_live_fill(row, &rdch_live, &h->Live, Now);
        ++count;
    }
    return count;
}

#ifdef PLAT_HIDI_TOUCH
static void TouchSeen(void *Context, const struct tw_frame *Frame)
{
    HID_DEV *h = (HID_DEV *)Context;

    if (!RDCH_LIVE_ON(&rdch_live)) return;
    tw_live_tool(&h->TouchLive, Frame->app, Frame->n);
    tw_live_frame(&h->TouchLive, Frame, OsTimeMs());
}

/* A screen or pen row. Active: Status shows it touched or in range. */
void HidExtLiveScreen(void *Handle, struct rdch_live_row *Row, BOOLEAN Active, ULONG Now)
{
    HID_DEV *h = (HID_DEV *)Handle;
    OS_IRQL irql;

    if (h == NULL) return;
    irql = OsLock();
    if (h->Touch != NULL) {
        if (Row->kind == RDCH_LV_KIND_SCREEN)
            Row->max_contacts = (rdch_u16)(h->TouchFrames ? TW_MAXSLOTS : TouchHostScreenContacts(h->Touch));
        else Row->max_contacts = 1;
        tw_live_row(Row, &h->TouchLive, Now, Active, TouchHostEngine(h->Touch),
                    TouchHostHid(h->Touch));
    } else {
        /* DigiReport's frames are those of the screen already. */
        Row->max_contacts = 1;
        tw_live_row(Row, &h->TouchLive, Now, Active, NULL, NULL);
        Row->flags &= ~(rdch_u32)RDCH_LV_S_NATIVE;
    }
    OsUnlock(irql);
}
#endif
#endif

#ifdef PLAT_HIDI_TOUCH
#if defined(PLAT_HIDI_WDM) && !defined(USB_HARNESS)
static BOOLEAN TouchWin7(void)
{
    typedef BOOLEAN (NTAPI *GET_VERSION)(PULONG, PULONG, PULONG, PUNICODE_STRING);
    GET_VERSION version = (GET_VERSION)NtKernelExport("PsGetVersion");
    ULONG major = 0, minor = 0;

    if (version != NULL) version(&major, &minor, NULL, NULL);
    return (BOOLEAN)(major == 6 && minor == 1);
}
#endif

static long TouchConfig(void *Context, const char *Name, long Default, int *Found)
{
    ULONG value;

    (void)Context;
    *Found = 0;
    if (!tw_stricmp(Name, "TouchFeedback")) return Default;
    if (!tw_stricmp(Name, "TouchNative")) {
#if defined(PLAT_HIDI_WDM) && !defined(USB_HARNESS)
        if (!TouchWin7()) return Default;
#else
        return Default;
#endif
    }
#ifdef USB_HARNESS
    value = OsGetConfig(Name, 0xFFFFFFFFUL);
#else
    value = RdcGetConfig(Name, 0xFFFFFFFFUL);
#endif
    *Found = value != 0xFFFFFFFFUL;
    return *Found ? (long)value : Default;
}

static void TouchCollect(void *Context, const struct touchhost_event *Event)
{
    HID_DEV *h = (HID_DEV *)Context;
    TOUCH_BATCH *batch = h->TouchBatch;

    if (batch->Count < sizeof(batch->Events) / sizeof(batch->Events[0]))
        batch->Events[batch->Count++] = *Event;
}

static void TouchOutput(HID_DEV *h, const struct touchhost_event *Event)
{
    if (Event->kind == TOUCHHOST_POINTER) {
        ExtPointer(h, TRUE, Event->data.pointer.buttons, Event->data.pointer.x,
                   Event->data.pointer.y, Event->data.pointer.wheel, Event->data.pointer.hwheel);
    } else if (Event->kind == TOUCHHOST_KEY) {
        USB_KEY_EVENT key;

        key.MakeCode = (USHORT)(Event->data.key.scan & 0xFF);
        key.Flags = Event->data.key.make ? UKEY_MAKE : UKEY_BREAK;
        if (Event->data.key.scan & TOUCHHOST_SCAN_E0) key.Flags |= UKEY_E0;
        KbdOutput(h, &key, 1);
    }
}

static void TouchFinish(HID_DEV *h, TOUCH_BATCH *batch, OS_IRQL irql)
{
    unsigned i;

    h->TouchBatch = NULL;
    OsUnlock(irql);
    for (i = 0; i < batch->Count; i++) TouchOutput(h, &batch->Events[i]);
}

#ifdef RDC_NT_CAL
/* The image serializes engine calls and calibration with one delivery lock,
   so a batch in progress here belongs to this thread. */
static void CalRelease(void *Context, unsigned Kind)
{
    HID_DEV *h = Context;
    TOUCH_BATCH batch;
    OS_IRQL irql;

    (void)Kind;
    if (h->Touch == NULL) return;
    /* A frame begun before a capture starts or ends belongs to neither side. */
    TouchHostBreakPartial(h->Touch);
    if (h->TouchBatch != NULL) {
        TouchHostRelease(h->Touch);
        return;
    }
    irql = OsLock();
    batch.Count = 0;
    h->TouchBatch = &batch;
    TouchHostRelease(h->Touch);
    TouchFinish(h, &batch, irql);
}

/* The image serializes this with reports and ticks. A device whose settings
   stay as they are keeps its touch. */
void HidExtReload(void)
{
    struct tw_config config;
    int i;

    TouchHold = 0xFFFFFFFFUL;           /* DigiReport reads it */
    TouchHostLoadConfig(&config, TouchConfig, NULL);
    tw_config_set(&config, "Native", 0);
    for (i = 0; i < HID_MAX; i++) {
        HID_DEV *h = HidDevs[i];

        if (h == NULL || h->Gone || h->Touch == NULL ||
            !UsbMemCmp(&TouchHostEngine(h->Touch)->cfg, &config, sizeof(config))) continue;
        CalRelease(h, 0);
        TouchHostConfigure(h->Touch, &config);
    }
}

static BOOLEAN CalFit(void *Context, const struct rdch_cal_record *Record)
{
    HID_DEV *h = Context;

    return (BOOLEAN)(h->Touch != NULL && TouchHostSetFit(h->Touch, Record));
}

static const NT_CAL_OPS CalOps = { CalRelease, CalFit, NULL, NULL, NULL, NULL, NULL };

static int CalGate(void *Context, const struct tw_frame *Frame)
{
    HID_DEV *h = Context;

    if (Frame->physical_flags & TW_CF_CUT) return rdch_cap_feed_skip(&h->Cal.Feed, Frame);
    /* A frame without an epoch lost its continuity: mixed across a console
       handoff, or a replayed report. */
    return NtCalFrame(&h->Cal, Frame, (BOOLEAN)!TouchHostGateEpoch(h->Touch));
}

void HidExtCalStop(void *Handle)
{
    HID_DEV *h = Handle;

    if (h == NULL || h->Touch == NULL) return;
    NtCalStop(&h->Cal);
    TouchHostSetGate(h->Touch, NULL, NULL);
}

void HidExtCalStart(void *Handle, const NT_CAL_START *Start)
{
    HID_DEV *h = Handle;

    unsigned activity, down = 0;

    if (h == NULL || h->Touch == NULL) return;
    HidExtCalStop(h);
    /* Reports were delivered while the identity was not yet known. */
    activity = TouchHostActivity(h->Touch);
    if (activity & TOUCHHOST_FINGER_DOWN) down |= 1U << RDCH_ST_KIND_SCREEN;
    if (activity & (TOUCHHOST_PEN_IN_RANGE | TOUCHHOST_PEN_DOWN)) down |= 1U << RDCH_ST_KIND_PEN;
    NtCalStart(&h->Cal, &CalOps, h, Start);
    NtCalHeld(&h->Cal, down);
    TouchHostSetGate(h->Touch, CalGate, h);
}

void HidExtCalRow(void *Handle, struct rdch_st_row *Row)
{
    HID_DEV *h = Handle;

    if (h != NULL && h->Touch != NULL) NtCalRow(&h->Cal, Row);
}
#endif

static void *ExtTouchStart(const UCHAR *Desc, ULONG Length, HID_MODE_FN SetMode,
                           void *Context, int *Status, UCHAR *Kinds, UCHAR *ManualOff)
{
    struct tw_config config;
    UCHAR mode[70], id;
    HID_DEV *h;
    void *state;
    OS_IRQL irql;
    int len;
    BOOLEAN enabled = (BOOLEAN)TouchHostEnabled(TouchConfig, NULL);

    *Status = I2C_ERR;
    if (ManualOff) *ManualOff = !enabled;
    if (!enabled && !Kinds) return NULL;
    state = OsAlloc(TouchHostSize());
    if (state == NULL) return NULL;
    h = (HID_DEV *)HidExtAdd(HID_EXT_MOUSE, NULL, NULL, NULL);
    if (h == NULL) {
        OsFree(state);
        return NULL;
    }
    TouchHostLoadConfig(&config, TouchConfig, NULL);
    /* Record 0002 section 21.3 keeps I2C in translate mode. */
    tw_config_set(&config, "Native", 0);
    len = TouchHostInit(state, Desc, (int)Length, &config, TouchCollect, h, mode, sizeof(mode), &id);
#ifdef RDC_NT_STATUS
    if (Kinds) {
        if (TouchHostScreenContacts(state)) *Kinds |= 1 << RDCH_ST_KIND_SCREEN;
        if (TouchHostHasPen(state)) *Kinds |= 1 << RDCH_ST_KIND_PEN;
    }
#endif
    if (enabled && len > 0)
        *Status = len == TOUCHHOST_NOMODE ? I2C_OK : SetMode(Context, id, mode, (ULONG)len);
    if (*Status != I2C_OK) {
        HidExtRemove(h);
        OsFree(state);
        return NULL;
    }
#ifdef RDC_NT_STATUS
    TouchHostSetSeen(state, TouchSeen, h);
#endif
    irql = OsLock();
    h->Touch = state;
    OsUnlock(irql);
    return h;
}

/* A panel whose decoder gives frames (record 0031, section 7): the touch host
   without a report descriptor or a mode to set. */
void *HidExtI2cFramesStart(void)
{
    struct tw_config config;
    HID_DEV *h;
    void *state;
    OS_IRQL irql;

    if (!TouchHostEnabled(TouchConfig, NULL)) return NULL;
    state = OsAlloc(TouchHostSize());
    if (state == NULL) return NULL;
    h = (HID_DEV *)HidExtAdd(HID_EXT_MOUSE, NULL, NULL, NULL);
    if (h == NULL) {
        OsFree(state);
        return NULL;
    }
    TouchHostLoadConfig(&config, TouchConfig, NULL);
    tw_config_set(&config, "Native", 0);
    if (!TouchHostInitFrames(state, &config, TouchCollect, h)) {
        HidExtRemove(h);
        OsFree(state);
        return NULL;
    }
#ifdef RDC_NT_STATUS
    TouchHostSetSeen(state, TouchSeen, h);
#endif
    irql = OsLock();
    h->Touch = state;
    h->TouchFrames = 1;
    OsUnlock(irql);
    return h;
}

void HidExtTouchFrame(void *Handle, const struct tw_frame *Frame, ULONG Epoch)
{
    HID_DEV *h = (HID_DEV *)Handle;
    TOUCH_BATCH batch;
    OS_IRQL irql;

    if (h == NULL || h->Gone || h->Touch == NULL) return;
    irql = OsLock();
    batch.Count = 0;
    h->TouchBatch = &batch;
    TouchHostFrame(h->Touch, Frame, OsTimeMs());
#ifdef RDC_NT_STATUS
    h->TouchEpoch = Epoch;
#else
    (void)Epoch;
#endif
    TouchFinish(h, &batch, irql);
}

void *HidExtTouchStart(const UCHAR *Desc, ULONG Length,
                       HID_MODE_FN SetMode, void *Context, int *Status)
{
    return ExtTouchStart(Desc, Length, SetMode, Context, Status, NULL, NULL);
}

void *HidExtI2cPointerStart(const UCHAR *Desc, ULONG Length, HID_MODE_FN SetMode, void *Context,
                           const HID_MOUSE_LAYOUT *Layout, const HID_MOUSE_LAYOUT *Layout2,
                           int *Status, UCHAR *TouchOn, UCHAR *Kinds, UCHAR *ManualOff)
{
    void *handle = ExtTouchStart(Desc, Length, SetMode, Context, Status, Kinds, ManualOff);

    *TouchOn = handle != NULL;
    if (!handle && *Status != I2C_NOT_READY && Layout != NULL) {
        handle = HidExtAdd(HID_EXT_MOUSE, Layout, NULL, NULL);
        HidExtSecond(handle, Layout2);
    }
    return handle;
}

unsigned HidExtTouchScreenContacts(void *Handle)
{
    return TouchHostScreenContacts(((HID_DEV *)Handle)->Touch);
}

#ifdef RDC_NT_STATUS
ULONG HidExtTouchStatus(void *Handle, USHORT Kind)
{
    HID_DEV *h = Handle;
    ULONG state = 0;
    OS_IRQL old = OsLock();

    /* The I2C worker serializes the legacy reports with status reads. */
    if (!h->Gone && !h->Touch) {
        int i;

        for (i = 0; i <= h->HasLayout2; ++i) {
            const HID_MOUSE_LAYOUT *layout = i ? &h->Layout2 : &h->Layout;

            if (layout->Kind == HID_PTR_DIGITIZER &&
                Kind == (layout->App == 0x000D0004 ? RDCH_ST_KIND_SCREEN : RDCH_ST_KIND_PEN)) {
                state |= RDCH_ST_S_PRESENT | RDCH_ST_S_ACTIVITY_AVAILABLE;
                if (h->Dg[i].ActivityEpoch == NtStatusConsoleEpoch(NULL))
                    state |= h->Dg[i].Activity;
            }
        }
    } else if (!h->Gone && h->Touch &&
        (Kind == RDCH_ST_KIND_SCREEN ? (h->TouchFrames || TouchHostScreenContacts(h->Touch) != 0) :
                                        TouchHostHasPen(h->Touch))) {
        state = RDCH_ST_S_PRESENT | RDCH_ST_S_ACTIVITY_AVAILABLE;
        if (h->TouchEpoch == NtStatusConsoleEpoch(NULL)) {
            unsigned activity = TouchHostActivity(h->Touch);
            if (Kind == RDCH_ST_KIND_SCREEN) {
                if (activity & TOUCHHOST_FINGER_DOWN) state |= RDCH_ST_S_TOUCHING;
            } else {
                if (activity & TOUCHHOST_PEN_IN_RANGE) state |= RDCH_ST_S_PEN_IN_RANGE;
                if (activity & TOUCHHOST_PEN_DOWN) state |= RDCH_ST_S_TOUCHING;
            }
        }
    }
    OsUnlock(old);
    return state;
}
#endif

void HidExtTouchReset(void *Handle)
{
    HID_DEV *h = (HID_DEV *)Handle;
    TOUCH_BATCH batch;
    OS_IRQL irql = OsLock();

#ifdef RDC_NT_STATUS
    if (!h->Touch) {
        h->Dg[0].Activity = h->Dg[1].Activity = 0;
        OsUnlock(irql);
        return;
    }
#endif
#ifdef RDC_NT_CAL
    h->Cal.Feed.down = h->Cal.Feed.hold = 0;
#endif
    batch.Count = 0;
    h->TouchBatch = &batch;
    TouchHostReset(h->Touch);
    TouchFinish(h, &batch, irql);
}

/* The reset has released all held input. Keep the existing output hooks. */
void HidExtTouchFallback(void *Handle, const HID_MOUSE_LAYOUT *Layout,
                         const HID_MOUSE_LAYOUT *Layout2)
{
    HID_DEV *h = (HID_DEV *)Handle;
    OS_IRQL irql;
    void *state;

#ifdef RDC_NT_CAL
    HidExtCalStop(h);
#endif
    irql = OsLock();
    state = h->Touch;

    h->Touch = NULL;
    h->Layout = *Layout;
    HidExtSecond(h, Layout2);
    OsUnlock(irql);
    OsFree(state);
}
#endif

void HidExtRemove(void *Handle)
{
    HID_DEV *h = (HID_DEV *)Handle;
    OS_IRQL irql;
    int j;

    if (h == NULL) {
        return;
    }
    /* unlink the device before anything else so the timer (DigiTick) and the counts
       can no longer reach it, and free it only once it is unlinked - the free happens
       after the lock, when no one else holds the pointer */
    irql = OsLock();
    h->Gone = 1;
    for (j = 0; j < HID_MAX; j++) {
        if (HidDevs[j] == h) {
            HidDevs[j] = NULL;
        }
    }
    OsUnlock(irql);
#ifdef PLAT_HIDI_TOUCH
    if (h->Touch != NULL) {
#ifdef RDC_NT_CAL
        HidExtCalStop(h);
#endif
        HidExtTouchReset(h);
        OsFree(h->Touch);
    }
#endif
    if (h->Kind == HID_KBD) {
        UCHAR empty[8];
        UsbMemSet(empty, 0, sizeof(empty));
        KbdReport(h, empty, 8);
        if (h->Keys.ShortReports != 0)
            UsbLog(LOG_TRACE, "kbd: %u short boot reports\n", h->Keys.ShortReports);
    } else if (h->PrevButtons != 0) {
        USB_MOUSE_EVENT e;
        UsbMemSet(&e, 0, sizeof(e));
        if (h->PrevButtons & 1) e.ButtonFlags |= UMOU_LEFT_UP;
        if (h->PrevButtons & 2) e.ButtonFlags |= UMOU_RIGHT_UP;
        if (h->PrevButtons & 4) e.ButtonFlags |= UMOU_MIDDLE_UP;
        if (h->PrevButtons & 8) e.ButtonFlags |= UMOU_B4_UP;
        if (h->PrevButtons & 16) e.ButtonFlags |= UMOU_B5_UP;
        ExtMouseOutput(h, &e);
    }
    if (h->Kind == HID_KBD) {
        irql = OsLock();
        HidKbdRepeatStop(&Typematic, &h->Repeat);
        OsUnlock(irql);
    }
    OsFree(h);
}
