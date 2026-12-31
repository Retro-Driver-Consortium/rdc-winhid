/*
 * ps2.h - native protocols of PS/2 touch pads: Synaptics (both absolute
 * formats), Elantech v1 - v4, ALPS v1 - v8, FocalTech, Cypress, Sentelic,
 * BYD (by a setting only) and the Lifebook touch screen; detection, mode
 * set-up and packet decoding, portable (NT 3.x / 4.0 controller driver
 * ntps2.c, the Windows 2000 - 7 i8042prt filter wdmps2.c, the DOS and 9x
 * layer dos9x/ps2tp.c, the test harness).  A build's family mask
 * (PS2_FAM_* in ps2priv.h) can leave families out.  Gestures come from the
 * touch pad engine (ptp.c); trackpoints behind the pad give relative motion,
 * middle button + motion = wheel.
 */
#ifndef PS2PAD_H
#define PS2PAD_H

#include "wh_transport.h"

#ifdef PS2_DOS9X
#include "dos9x/ps2host.h"
#else
#include "usbinput.h"
#include "ptp.h"
#endif

#define PS2PAD_NONE         0
#define PS2PAD_SYNAPTICS    1
#define PS2PAD_ELANTECH     2
#define PS2PAD_ALPS         3
/* Record 0027 families with their own packet stream. ALPS v1, v4, v6 and v8
   stay PS2PAD_ALPS, the older Synaptics format PS2PAD_SYNAPTICS and
   Elantech v1 PS2PAD_ELANTECH. */
#define PS2PAD_FOCALTECH    4
#define PS2PAD_CYPRESS      5
#define PS2PAD_SENTELIC     6
#define PS2PAD_LIFEBOOK     7
#define PS2PAD_BYD          8
#define PS2PAD_VMMOUSE      9

/* The adapters expose one serialized auxiliary PS/2 port. */
#define PS2PAD_AUX_PORT     WH_PS2_AUX_PORT

typedef struct _PS2PAD_PROBE {
    wh_s32 status;
    wh_u32 identity;
    wh_u8 family, version, reset_failed, route_uncertain;
    wh_u8 reply_missing, synchronized;
} PS2PAD_PROBE;

#define PS2_PACKET_BYTES 8

/* Absolute pointer sink (record 0027 section 7, the VMware absolute mouse):
   X and Y 0 - 65535 over the screen, no calibration. */
typedef void (*PS2_ABS_OUT)(void *Ctx, UCHAR Buttons, ULONG X, ULONG Y, SHORT Wheel);

/* Probe and packet state of the record 0027 families: one member per family,
   so that PS2PAD grows by the largest, not by their sum. Each family's coder
   replaces its placeholder. */
typedef union _PS2PAD_FAMILY {
    /* ALPS v1, v6 and v8 keep nothing beyond the ALPS fields */
    struct {
        LONG MtX[2], MtY[2];    /* contacts of the last bitmap, repeated until the next one */
#ifndef PS2_DOS9X
        ULONG Epoch;            /* of those contacts, 0 when their reports differ */
#endif
        UCHAR Fingers;
    } AlpsV4;
    struct { UCHAR SingleReports; } ElanV1;     /* one-finger reports held back at a touch */
    struct { wh_s32 X[5], Y[5]; UCHAR Active, Valid, Pressed; } FocalTech;    /* a bit per finger */
    struct { UCHAR Pressure; } Cypress;             /* 1: the packets carry the pressure */
    struct { wh_s32 X[2], Y[2]; UCHAR Down, Last, Relative; } Sentelic; /* Down, Last: a bit per finger */
    struct { wh_u32 X, Y; UCHAR Touch, Buttons; } Lifebook;      /* last touched position, 0 - 65535 */
    struct { wh_s32 X, Y; wh_u32 LastTouch; UCHAR Touch, Seen, Buttons; } Byd;
    struct { UCHAR Active, Due, Buttons; } Vmmouse;  /* Active: the backdoor is enabled */
} PS2PAD_FAMILY;

/* The probe gate of record 0027 section 3.2. The answer belongs to the device
   instance: an adapter asks before its first extension command, and retries,
   owner restores and re-probes read the stored answer. */
#define PS2_GATE_UNREAD     0
#define PS2_GATE_OPEN       1   /* no FocalTech id: the adapter's usual probes */
#define PS2_GATE_FOCALTECH  2   /* the pad probe tries FocalTech alone, no other probe runs */
#define PS2_GATE_BARE       3   /* FocalTech without its family: reset and enable only */
#define PS2_GATE_OWNED_BARE 4   /* a FocalTech set-up failed: reset, enabled and kept as a bare mouse */

typedef struct _PS2PAD {
    UCHAR   Proto;              /* PS2PAD_* */
    UCHAR   Ver;                /* Elantech 1 - 4; ALPS 1, 2, 3 (Pinnacle), 0x31 (Rushmore), 4 - 8;
                                   Synaptics 0, or 1 with the older absolute format */
    UCHAR   PktSize, Count;
    UCHAR   Pkt[PS2_PACKET_BYTES]; /* ALPS v2 compacts interleaved data in place after a one-byte lookahead */
    UCHAR   Touching, Stick, ClickPad, AQuirk;
    /* Synaptics */
    ULONG   Ident, Model, Caps, ExtCap, Ext0C, Ext10;
    UCHAR   SynMode, Agm, AgmCount, AgmValid;
    LONG    AgmX, AgmY;
    /* Elantech */
    ULONG   Fw;
    UCHAR   ECap[3], ESamples[3], Crc, IcVer;
    UCHAR   MtValid, MtDown, ElanHeadPending;
    UCHAR   ElanMiddle;         /* byte 0 bit 2 is a middle button, not a constant */
    LONG    MtX[5], MtY[5];
    /* ALPS */
    UCHAR   Byte0, Mask0, XBits, YBits;
    UCHAR   MultiPacket, SecondTouch, AlpsSync, AlpsExtra;
    UCHAR   MultiData[6], Pad5[2];
    ULONG   AFlags;
    /* record 0027 families */
    PS2PAD_FAMILY Fam;
    /* every pad */
    LONG    MinX, MaxX, MinY, MaxY;
    LONG    XRes, YRes;
    UCHAR   PadButtons, StickButtons, StickMid, StickScrolled;
    UCHAR   LastOut, CompanionAddress;
    UCHAR   Gate, Pressure;        /* PS2_GATE_*, kept by detection; the last absolute packet's pressure */
    LONG    StickAcc;
    PTP_OUT Out;
    void   *OutCtx;
    PS2_ABS_OUT OutAbs;         /* set by the adapter before Ps2PadDetect; detection keeps it */
    void   *OutAbsCtx;
    UCHAR   Select;             /* PS2PAD_BYD: the family the device's setting names, 0: probe; set by the
                                   adapter before Ps2PadDetect; detection keeps it */
#ifndef PS2_DOS9X
    UCHAR   StickNoScroll;      /* StickMiddleScroll is 0: the stick's middle button is only a button;
                                   set by the adapter, detection keeps it */
#endif
#ifdef PS2_DOS9X
    struct ptp *DosEngine;
    PTP_TOUCH DosElanContacts[5];
#endif
    ULONG   Packets;            /* contact frames delivered, including lifts */
    ULONG   WirePackets;        /* valid framing, even if the payload is ignored */
    ULONG   WireErrors;         /* malformed or abandoned packet candidates */
    ULONG   Resyncs;            /* NT compatibility count of resync shifts */
    char    Name[40];
    char    Info[128];          /* what the detection found (for the caller's log) */
    ULONG LastByteMs;
    PS2PAD_PROBE Probe;
#ifndef PS2_DOS9X
    ULONG PktEpoch[PS2_PACKET_BYTES];  /* moves with Pkt during resync and lookahead */
    ULONG ByteEpoch, PacketEpoch;
    ULONG PendingEpoch, AgmCountEpoch; /* epoch of each retained part of a contact frame */
    ULONG FrameEpoch;
    wh_s32 GuestEnableStatus;
    ULONG GuestEnableSince;
    PTP_STATE Ptp;
    /* Status stick row (record 0013, sections 14.1 and 14.3). */
    ULONG StickFrameMs, StickEpoch;
    UCHAR StickGuest, StickSeen;
    UCHAR GuestNamed;           /* a TrackPoint behind the port told its kind (Ps2StickSetup) */
    UCHAR Pad8;
#endif
} PS2PAD;

/* After a reset of the device (FF): identifies the touch pad and switches it to its
   native (absolute) mode; data reporting stays off (the caller sends F4, then calls
   Ps2PadStarted).  Returns PS2PAD_* (PS2PAD_NONE: no supported pad, the device must be
   reset again for the plain mouse protocols). Out gets the pointer events.
   On DOS/9x, zero-initialize an instance before its first probe. A later
   probe releases the engine owned by that instance before replacing it. */
int     Ps2PadDetect(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
#ifndef PS2_DOS9X
/* i8042prt synchronized probe. Keep optional metadata off this wire path. */
int     Ps2PadDetectSynchronized(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
#endif
/* The gate's answer for the device on Port: the stored one, or computed from
   the host identity without any I/O on the port. Zero P->Gate for a new
   device instance. */
UCHAR   Ps2PadGate(PS2PAD *P, ULONG Port);
/* A device that resets itself sends AA 00 when its self test is done, 300 ms
   and more after its last report, and nothing more until it is set up. For
   streams whose packets cannot begin with AA: the native FocalTech one. */
typedef struct _PS2_RESET_WATCH {
    ULONG   Ms;
    UCHAR   Pair;               /* 1: AA behind a pause; 2: AA 00 */
} PS2_RESET_WATCH;
void    Ps2ResetWatch(PS2_RESET_WATCH *W, UCHAR B, ULONG Now);
/* TRUE once: the reset reply came and silence followed. */
BOOLEAN Ps2ResetSeen(PS2_RESET_WATCH *W, ULONG Now);
/* The transaction of the two bare states: reset with its BAT and id checked,
   then Enable, and nothing else. A set-up that failed behind
   PS2_GATE_FOCALTECH becomes PS2_GATE_OWNED_BARE whatever the replies. */
#define PS2_BARE_OK         0
#define PS2_BARE_NO_RESET   1   /* the reset was not acknowledged */
#define PS2_BARE_NO_BAT     2
#define PS2_BARE_NO_ID      3
#define PS2_BARE_NO_ENABLE  4
UCHAR   Ps2BareStart(PS2PAD *P, const PS2PAD_IO *Io);
/* count bytes were lost on the wire: drop the partial packet and any state
   that pairs packets, and count the bytes as wire errors */
void    Ps2PadInputLost(PS2PAD *P, ULONG count);
void    Ps2PadByteAt(PS2PAD *P, UCHAR B, ULONG now);
#ifndef PS2_DOS9X
/* Epoch zero is unqualified. FrameEpoch belongs to the last delivered contact frame. */
void    Ps2PadByteEpoch(PS2PAD *P, UCHAR B, ULONG Now, ULONG Epoch);
#endif
void    Ps2PadTickAt(PS2PAD *P, ULONG now);
/* data reporting is on: trackpoint behind a Synaptics pad (pass-through port) on too */
void    Ps2PadStarted(PS2PAD *P, const PS2PAD_IO *Io);
/* Host policy query from the existing companion selection context. */

int     Ps2PadChooseCompanion(const PS2PAD *P, ULONG Port, UCHAR *Route);
/* a byte of the data stream (DPC level) */
void    Ps2PadByte(PS2PAD *P, UCHAR B);
/* from the context that serves the aux port, after the bytes of an
   interrupt: performs reads a decoder marked as due (the VMware queue);
   a no-op for every other family */
void    Ps2PadService(PS2PAD *P);
/* before the adapter gives up, suspends, unloads or resets the device: takes
   back what the decoder switched on outside the PS/2 port (the VMware
   absolute pointer); a no-op for every other family and when repeated */
void    Ps2PadStop(PS2PAD *P);
/* every 10 - 50 ms (same context as Ps2PadByte): tap clicks end and pending ALPS v2 packets flush */
void    Ps2PadTick(PS2PAD *P);
BOOLEAN Ps2PadBusy(const PS2PAD *P);
#ifndef PS2_DOS9X
/* Record 0013, section 14.3: the pad reports a stick behind it. */
BOOLEAN Ps2PadHasStick(const PS2PAD *P);
/* Section 14.1: a stick frame was decoded less than 300 ms before Now
   (OsTimeMs), or up to 1 s after it. An older stamp is forgotten here, so a
   wrapped clock cannot revive it; losing a frame that races the read only
   delays the next one. */
BOOLEAN Ps2StickTouching(PS2PAD *P, ULONG Now);
#ifdef RDC_NT_STATUS
/* Live data of the stick behind the port's pad (record 0047), under the lock
   of Ps2PadByteAt. The adapter clears it when the pad is set up. While
   Ps2InStick is set the pointer output of the pad is the stick's. */
extern struct rdch_live_data Ps2StickLive;
extern UCHAR Ps2InStick;
/* Set by an adapter that gives each byte's console epoch. A packet of another
   session than the one that asked, or of two, then counts for nobody. */
extern BOOLEAN Ps2LiveEpochs;
BOOLEAN Ps2LiveCounts(const PS2PAD *P);     /* a program asks, for this packet's session */
BOOLEAN Ps2PadHasPressure(const PS2PAD *P);
#endif
#endif
#ifndef PS2_DOS9X
/* a pointer event of Out (buttons state) as a USB_MOUSE_EVENT; *Prev keeps the buttons */
BOOLEAN Ps2PadEvent(UCHAR *Prev, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan, USB_MOUSE_EVENT *E);
#endif

#endif
