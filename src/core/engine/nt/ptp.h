/*
 * ptp.h - touch pad gestures (ptp.c): one engine for every touch pad,
 * Windows Precision Touchpads (HID over I2C: PtpInit / PtpReport) and pads
 * whose own protocol the caller decodes (PS/2 Synaptics / Elantech / ALPS in
 * ntps2.c, SMBus pads: PtpInitPad / PtpFrame).
 *
 * Contact interface (PtpInitPad / PtpFrame / PtpTick):
 *
 *   PtpInitPad(S, MinX, MaxX, MinY, MaxY, Flags, Out, Ctx)
 *       the pad's coordinate range; Y grows towards the user (down), so a
 *       decoder whose Y grows upwards (Synaptics, Elantech) passes
 *       MaxY + MinY - y.  Flags PTP_PAD_*.  Out is called with every pointer
 *       event (buttons bit 0 left, 1 right, 2 middle; motion in mouse counts,
 *       Y down; wheel in detents, positive = away from the user; pan in
 *       detents, positive = right); Ctx is its first argument.  Reads the
 *       Touchpad* settings through the host and winhid caches.
 *   PtpFrame(S, T, N, Buttons)
 *       one complete frame: the N contacts on the pad now (N = 0: none; at
 *       most PTP_MAX_CONTACTS), each with an identifier that stays the same
 *       while the finger is on the pad (a decoder without tracking passes the
 *       slot number).  A semi-mt pad (PTP_PAD_SEMIMT) passes two corners of
 *       the box; a pad that only counts fingers may pass N copies of one
 *       point.  Buttons: the pad's physical buttons, bit 0 left (a ClickPad's
 *       one button), bit 1 right, bit 2 middle.  Called at DPC level or below,
 *       never concurrently for one state.
 *   PtpTick(S, NULL)
 *       every 10 - 50 ms while a tap click is pending (PtpBusy): releases it.
 *
 * The state is plain memory (no allocation, no OS objects); sizeof(PTP_STATE)
 * is a few hundred bytes.
 */
#ifndef PTP_H
#define PTP_H

#include "usbinput.h"

#define PTP_MAX_CONTACTS    10

/* PtpInitPad flags */
#define PTP_PAD_CLICKPAD    0x01    /* the pad is the button: bottom right corner = right, two fingers = right */
#define PTP_PAD_SEMIMT      0x02    /* two contacts are the corners of the fingers' box */
#define PTP_PAD_ONEFINGER   0x04    /* no finger count: edge scrolling instead of two finger scrolling (auto) */

typedef void (*PTP_OUT)(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan);

typedef struct _PTP_TOUCH {
    ULONG   Id;
    LONG    X, Y;
} PTP_TOUCH;

typedef struct _PTP_CONTACT {
    UCHAR   Used;
    UCHAR   Down;
    UCHAR   Named;                      /* in the frame being read; 2: far from where it was before */
    UCHAR   Was;                        /* on the pad when that frame began */
    ULONG   Id;
    LONG    X, Y;
} PTP_CONTACT;

typedef struct _PTP_HID_BUTTONS {
    HID_FIELD Extra[2];                 /* Button page usages 2 and 3 */
    HID_FIELD PadType;                  /* Digitizers Button Type feature */
    USHORT PadTypeBits;
    HID_FIELD Scan;                     /* Digitizers Scan Time in 100 us, the pad's own clock: filled by a pad core
                                           that sets UseScan, not by PtpParse, which leaves it not Valid */
} PTP_HID_BUTTONS;

typedef struct _PTP_STATE {
    HID_PTP_LAYOUT L;
    HID_FIELD ExtraButtons[2];          /* HID Button usages 2 and 3 */
    HID_FIELD Scan;                     /* the pad's own clock; not Valid when it is of no use */
    ULONG   ScanMax;                    /* its last value before it begins again at 0 */
    ULONG   ScanNow, ScanLast, ScanSum; /* this frame's stamp, the last one's; counts since the first finger came down */
    ULONG   ScanFrames, ScanStill;      /* frames since then; of them, the last ones without a new stamp */
    ULONG   ScanGap;                    /* counts since the last finger left */
    UCHAR   ScanGapLost;                /* that time is not known: a stamp in it or at its start was not right */
    UCHAR   ScanNone;                   /* this frame has no stamp, or one before it was torn */
    UCHAR   ScanLost;                   /* this touch's stamps cannot be right */
    UCHAR   UseScan;                    /* set by the pad core after PtpInitHid: a touch is timed by the pad */
    UCHAR   Typed;                      /* the pad's descriptor has a Pad Type */
    PTP_CONTACT C[PTP_MAX_CONTACTS];
    UCHAR   Tap, ScrollMode, ButtonDown, ClickButtons, TapButtons, LastButtons, TapPossible, TapMax;
    UCHAR   Flags, EdgeScroll, Accel, Edge, PhysButtons, Swipe, SwDone, PinchRoute;
    ULONG   Speed, ScrollSpeed;
    ULONG   SettingsSerial;             /* of the settings above (rdchsetrd.h) */
    LONG    MinX, MaxX, MinY, MaxY;
    LONG    RangeX, RangeY;
    ULONG   WidthMm10, HeightMm10;
    ULONG PacketEpoch, ActivityEpoch;
    USHORT  Expect, Seen;               /* 16 bits each, so FrameMs adds no size: PS2PAD holds this state */
    ULONG   FrameMs;                    /* when the last whole frame of a counting pad came */
    int     PrevN;                      /* fingers on the pad in the last frame */
    int     PrevM;                      /* of them, the ones that move the pointer / scroll */
    ULONG   PrevId;
    LONG    PrevX, PrevY, RemX, RemY;
    LONG    PrevCx, PrevCy, AccX, AccY;
    ULONG   TapStart, TapUntil, TapMs;
    LONG    TapX0, TapY0, TapMove;
    LONG    SwX0, SwY0;                 /* where a three finger swipe started */
#ifdef RDC_WDM_PINCH
    void (*PinchWheel)(void *Context, SHORT Detents);
    BOOLEAN (*PinchKey)(void *Context, const USB_KEY_EVENT *Event); /* NULL event queries */
    void *PinchContext;
    BOOLEAN CtrlDown;
    ULONG CtrlUntil;
#endif
    PTP_OUT Out;
    void   *Ctx;
    UCHAR   TapDrag;                    /* TouchpadTapDrag: tap, then touch again and move = drag */
    UCHAR   Drag;                       /* the finger of a tap and drag is on the pad */
    UCHAR   ClickMoved;                 /* the finger that presses a ClickPad has moved off its spot */
    UCHAR   DragLock, DragMoved, Pinch, PinchMode;
    UCHAR   RightOff;                   /* PTP_OFF_*: what gives the left button instead of the right */
    LONG    PrevDist, AccZ, PinchSum, ScrollSum;
    LONG    ClickX0, ClickY0;           /* where the finger pressing a ClickPad was at the press */
} PTP_STATE;

#define PTP_OFF_TWO     0x01    /* TouchpadTwoFingerRight 0 */
#define PTP_OFF_CORNER  0x02    /* TouchpadCornerRight 0 */

#ifndef RDC_WDM_PINCH
BOOLEAN RdcLegacyPinchPath(void);          /* keyboard port published and Windows has wheel messages; any IRQL <= DISPATCH_LEVEL */
BOOLEAN RdcLegacyPinchKey(BOOLEAN Down);   /* TRUE when the class state is as asked; a declined break is kept and retried by ntinput.c */
void RdcLegacyPinchWheel(SHORT Detents);   /* to the mouse class, past the wheel channel */
#else
/* NULL queries attachment. The image returns FALSE until the agent channel exists. */
BOOLEAN RdcAgentPinchRoute(const USB_KEY_EVENT *Event);
void RdcAgentPinchZoom(SHORT Detents);
void    PtpReleaseCtrl(PTP_STATE *S);
#endif

/* HID Precision Touchpads. WDM state must be zeroed before its first init. */
int     PtpParse(const UCHAR *Desc, ULONG Len, HID_PTP_LAYOUT *Out, PTP_HID_BUTTONS *Buttons);
void    PtpInit(PTP_STATE *S, const HID_PTP_LAYOUT *L);
void    PtpInitHid(PTP_STATE *S, const HID_PTP_LAYOUT *L, const PTP_HID_BUTTONS *Buttons, LONG PadType);
ULONG   PtpModeReport(const HID_PTP_LAYOUT *L, UCHAR *Out, ULONG Max);
void    PtpReportEpoch(PTP_STATE *S, const UCHAR *Rep, ULONG Len, void *Mouse,
                       ULONG Epoch);
void    PtpReport(PTP_STATE *S, const UCHAR *Rep, ULONG Len, void *Mouse);

/* every other touch pad: contacts decoded by the caller */
void    PtpInitPad(PTP_STATE *S, LONG MinX, LONG MaxX, LONG MinY, LONG MaxY, ULONG Flags, PTP_OUT Out, void *Ctx);
void    PtpRelative(PTP_STATE *S, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel);
void    PtpFrame(PTP_STATE *S, const PTP_TOUCH *T, ULONG N, UCHAR Buttons);

/* The pad's part of a live data row (record 0047): what the engine keeps of the
   last frame. Touched: Status shows the row touched. In images
   that define RDC_NT_STATUS or PTP_LIVE. */
struct rdch_live_row;
void    PtpLive(const PTP_STATE *S, struct rdch_live_row *Row, BOOLEAN Touched);

void    PtpPadResolution(PTP_STATE *S, LONG XRes, LONG YRes);

/* both: Mouse = the HidExtAdd handle of PtpReport, NULL for PtpInitPad states */
void    PtpTick(PTP_STATE *S, void *Mouse);
BOOLEAN PtpBusy(const PTP_STATE *S);

#endif
