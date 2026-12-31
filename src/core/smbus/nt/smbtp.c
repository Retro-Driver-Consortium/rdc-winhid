/*
 * smbtp.c - touch pads on SMBus: Synaptics RMI4 "InterTouch" (address 2Ch)
 * and Elan (15h), as Linux drives them (drivers/input/rmi4/rmi_smbus.c,
 * rmi_driver.c, rmi_f01/f03/f11/f12/f30/f3a.c, drivers/input/mouse/
 * elan_i2c_smbus.c, psmouse-smbus.c).
 *
 * Which pads: such a pad is first a PS/2 mouse.  When the PS/2 driver has
 * reset it, it calls SmbusTouchpadTakeOver(): the pad is identified (Synaptics
 * capability bit "InterTouch", Elan "SMBus / host notify"); registry Smbus = 1
 * (default) takes, as Linux does, the Synaptics pads whose ACPI PS/2 mouse
 * device has an id of Linux's list (smbus_pnp_ids) and the Elan pads of the
 * new ICs, Smbus = 2 every pad that says it has an SMBus side, 0 none.  The
 * PS/2 side is then left disabled (Synaptics: F5) and the pad is set up on
 * SMBus. On NT 3.1-4.0 the host holds automatic standalone probing while
 * another driver can serve the i8042 aux port. SmbusTouchpad (registry)
 * names addresses to probe even while held.
 *
 * NT has no SMBus Host Notify interrupt: the pads are polled - RMI4: the
 * interrupt status of F01, then the data of the functions it names; Elan:
 * the report (command A8h) - every 8 ms while fingers are on the pad, every
 * 30 ms when it is idle.  Transfers are started and collected on the next
 * pass, so the worker does not wait for the bus.
 *
 * Reports: the contacts go to the touch pad gestures of ptp.c (pointer, two
 * finger scrolling, taps, the pad's click) like a precision touch pad on I2C;
 * separate buttons and the trackpoint (Synaptics: PS/2 behind F03, Elan:
 * trackpoint reports) are a second pointer.
 */

#include "usbinput.h"
#ifndef PLAT_SMB_WDM
#include "acpi.h"
#endif
#include "ptp.h"
#include "smbtp.h"
#include "tpoint.h"
#include "stickscroll.h"
#include "rdchsetrd.h"
#include "rdchset.h"
#include "rmif03.h"
#include "rdcf03.h"
#ifdef PLAT_SMB_WDM
#include "platsmb.h"
#endif
#ifdef RDC_NT_STATUS
#include "rdchstat.h"
#include "rdchlive.h"
#include "hidlive.h"
ULONG NtStatusConsoleEpoch(ULONG *Session);
#endif

#ifdef PLAT_SMB_WDM
void WdmSmbMouse(void *Host, const USB_MOUSE_EVENT *Event);
#endif

#define MAX_PAD             2

#define RMI_ADDR            0x2C
#define ELAN_ADDR           0x15

typedef struct _RMI_FN {
    UCHAR   Num;
    UCHAR   IrqCount;
    UCHAR   IrqPos;
    UCHAR   Ver;
    USHORT  Query, Cmd, Ctrl, Data;
} RMI_FN;

typedef struct _RMI_MAP {
    USHORT  Addr;
    UCHAR   Count;
    UCHAR   Flags;                  /* 1: write entry */
} RMI_MAP;

#define JOB_2D      0
#define JOB_GPIO    1
#define JOB_F03     2
#define JOBS        3

typedef struct _SMB_PAD {
    SMB_HOST   *H;
    const SMB_PS2_IO *Ps2Io;            /* the PS/2 port it was taken over from, NULL otherwise */
    UCHAR       Port, Addr, Kind;
    UCHAR       Dead;
#ifdef RDC_NT_STATUS
    ULONG       StatusId, StatusGeneration, ActivityEpoch;
#endif
    ULONG       StickFrameMs, StickEpoch;       /* the stick's last use, for Status */
    UCHAR       StickSeen, StickHeld;
    BOOLEAN     RestartPending;     /* restart or PS/2 hand-back needs another pass */
    BOOLEAN     RestartPrepared;    /* PS/2 reporting disabled for this wake */
    BOOLEAN     GiveBackPending;    /* a failed hand-back is the only step left */
    ULONG       GiveBackFailedAt;
    UCHAR       ClickPad;           /* the pad's click is the PTP button */
    UCHAR       StickBtns;          /* Synaptics: trackpoint buttons on GPIOs 3-5 */
    UCHAR       Step;               /* polling: 0 idle, 1 irq status, 2 + job */
    UCHAR       Job;
    LONG        MaxX, MaxY;
    char        Name[48];
    char        Info[64];
    /* output */
    void       *Mouse;              /* the pad (gestures) */
    void       *Stick;              /* separate buttons, trackpoint */
    PTP_STATE  *Ptp;
    USHORT      PrevIds;
    LONG        LastX[16], LastY[16];
    UCHAR       PadButton, Buttons, StickButtons, StickReported;
    UCHAR       LastPadButton;
    SMB_FRAME   Fr;
    /* RMI4 */
    RMI_MAP     Map[8];
    UCHAR       MapNext;
    UCHAR       SmbVersion;
    UCHAR       IrqRegs;
    UCHAR       Is2D;               /* 11 or 12 */
    UCHAR       Objects;
    UCHAR       Levels;                 /* reset at every set-up: served from its levels */
    UCHAR       GpioKnown;              /* the button function was read whole once */
    UCHAR       HasGpio, HasF03;
    RMI_FN      F01, F2D, Gpio, F03;
    ULONG       IrqMask, IrqF01, Irq2D, IrqGpio, IrqF03;
    USHORT      DataLen, Data1Off;
    UCHAR       GpioCount, GpioRegs, GpioIsF3a;
    UCHAR       GpioMap[16];
    UCHAR       F03Len;
    UCHAR       F03Due;             /* the worker has yet to open F03 */
    RMIF03      F03Port;            /* the PS/2 pass-through transport */
    TP_INFO     StickTp;            /* the TrackPoint behind F03, Variant 0 if none */
    TP_SETTINGS StickSet;           /* its Stick settings, read when the pad is found */
    SMB_PS2_PKT Pkt;
    UCHAR       StickPs2Buttons;
    UCHAR       ElanStick;          /* an Elan trackpoint report has arrived */
    UCHAR       StickKnown;         /* Status: the F03 stick has answered */
    UCHAR       NoScroll;           /* StickMiddleScroll is 0 */
    ULONG       SetSerial;          /* of that setting (rdchsetrd.h) */
    STICK_SCROLL Scroll;            /* the trackpoint's middle button */
    UCHAR       Pending;            /* bits of the jobs of this poll */
    UCHAR       Got;                /* bits of the jobs that brought data */
    UCHAR       JobBuf[JOBS][SMB_BLOCK_MAX];
    UCHAR       JobLen[JOBS];
    ULONG       IrqBits;
    /* Elan */
    UCHAR       ElanClick;
    /* polling */
    UCHAR       Buf[SMB_BLOCK_MAX];
    ULONG       NextPoll, LastActive, Errors, Reports, RetryAt, Frames;
    UCHAR       Resync;                 /* a status went unseen: read the data once */
    UCHAR       F03Owed;                /* the stick's read failed: read it at the next poll */
    UCHAR       StatusOwed;             /* the device status was not read while resyncing */
    UCHAR       Resets;                 /* the pad's resets since F01 last read configured */
    ULONG       LastStatus;             /* the last interrupt status that was read */
    UCHAR       F03Tries;               /* set-ups of the stick that lost a transfer */
    UCHAR       F03Again;               /* another one is due at F03At */
    ULONG       F03At;
    UCHAR       StickKept;              /* a button waits for the stick's word */
    ULONG       F03Waited;              /* how long this set-up of the stick waited for the host */
    UCHAR       InSetup;                /* RmiInit runs: its reads are tried again */
    UCHAR       FailNotes;              /* failed RMI transfers logged since the set-up */
    USHORT      LastRead;               /* the register the last mapped read was for */
    UCHAR       MapFailed;              /* the last failure was a mapping entry's, logged there */
} SMB_PAD;

int SmbTpCount = 0;
#ifdef PLAT_SMB_WDM
BOOLEAN SmbusPadAttached(void)
{
    return (BOOLEAN)(SmbTpCount != 0);
}
#endif
static SMB_PS2_GIVE_BACK Ps2GiveBack;
static BOOLEAN ReturnFailedPad;

void SmbusReturnFailedPad(void)
{
    ReturnFailedPad = TRUE;
}

void SmbusSetPs2GiveBack(SMB_PS2_GIVE_BACK GiveBack)
{
    Ps2GiveBack = GiveBack;
}
static SMB_PAD *Pads[MAX_PAD];

#ifdef RDC_NT_STATUS
static ULONG PadGeneration, RefusedGeneration;

static void SmbStatusDetected(SMB_PAD *Pad)
{
    ULONG used = 0;
    int i;

    Pad->ActivityEpoch = 0;
    if (Pad->StatusId == 0) {
        for (i = 0; i < SmbTpCount; i++)
            used |= 1UL << (Pads[i]->StatusId - 1);
        Pad->StatusId = 1;
        while (used & 1) {
            Pad->StatusId++;
            used >>= 1;
        }
    }
    if (++PadGeneration == 0) ++PadGeneration;
    Pad->StatusGeneration = PadGeneration;
}

#ifdef PLAT_SMB_WDM
BOOLEAN WdmSmbPadRouted(void *Host);
#endif

/* as a PS/2 stick (ps2.c, Ps2StickTouching): it sends nothing at rest */
#define SMB_STICK_ACTIVE_MS 300

static BOOLEAN SmbStickTouching(const SMB_PAD *p)
{
    return (BOOLEAN)((p->StickHeld || (p->StickSeen && OsTimeMs() - p->StickFrameMs < SMB_STICK_ACTIVE_MS)) &&
                     p->StickEpoch == NtStatusConsoleEpoch(NULL));
}

/* The image serializes this with probe, power and removal. */
ULONG SmbStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count = 0;
    int i;

    for (i = 0; i < SmbTpCount && count < Max; i++) {
        const SMB_PAD *p = Pads[i];
        struct rdch_st_row row = { 0, 0, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT,
                                   RDCH_ST_R_ACTIVITY_UNAVAILABLE, 0, 0, 0 };

        row.id = p->StatusId;
        row.generation = p->StatusGeneration;
        if (p->RetryAt != 0 || p->GiveBackPending || (p->Dead && p->RestartPending)) {
            row.state |= RDCH_ST_S_FAULT_OR_REFUSED;
            row.reason |= RDCH_ST_R_DEVICE_FAULT;
        } else if (p->Mouse != NULL && !p->Dead && !p->RestartPending
#ifdef PLAT_SMB_WDM
                   && WdmSmbPadRouted(p->H)
#endif
                   ) {
            row.state |= RDCH_ST_S_ENABLED;
        }
        if (p->Ptp != NULL) {
            row.reason &= ~RDCH_ST_R_ACTIVITY_UNAVAILABLE;
            row.state |= RDCH_ST_S_ACTIVITY_AVAILABLE;
            if ((row.state & RDCH_ST_S_ENABLED) && p->Ptp->PrevN != 0 &&
                p->ActivityEpoch == NtStatusConsoleEpoch(NULL))
                row.state |= RDCH_ST_S_TOUCHING;
        }
        Rows[count++] = row;
        /* A stick behind the pad shares its id, generation, Enabled and
           faults (record 0013, section 14.1).  Its activity is its own, apart
           from the pad's.  An Elan stick is known from its first report on; a Synaptics
           pad's stick from its first answer, and it stays listed when its
           route is lost, then not enabled. */
        if (count < Max && (p->ElanStick || p->StickKnown)) {
            if (p->Stick == NULL || (!p->ElanStick && !(p->HasF03 && RmiF03Streaming(&p->F03Port) &&
                    !RmiF03ReplayPending(&p->F03Port) && (p->IrqMask & p->IrqF03))))
                row.state &= ~RDCH_ST_S_ENABLED;
            row.kind = RDCH_ST_KIND_STICK;
            row.state &= ~RDCH_ST_S_TOUCHING;
            if ((row.state & RDCH_ST_S_ENABLED) && (row.state & RDCH_ST_S_ACTIVITY_AVAILABLE) &&
                SmbStickTouching(p))
                row.state |= RDCH_ST_S_TOUCHING;
            Rows[count++] = row;
        }
    }
    if (RefusedGeneration != 0 && count < Max) {
        struct rdch_st_row row = { MAX_PAD + 1, 0, RDCH_ST_KIND_PAD,
                                   RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED,
                                   RDCH_ST_R_BINDING_REFUSED | RDCH_ST_R_ACTIVITY_UNAVAILABLE,
                                   0, 0, 0 };
        row.generation = RefusedGeneration;
        Rows[count++] = row;
    }
    return count;
}

/* The caller's gate serializes the reads, the image the pads. */
/* Record 0048: a changed StickMiddleScroll waits for the middle button of a stick.
   Under the worker's lock, as the rows are read. */
BOOLEAN SmbStickHeld(void)
{
    int k;

    for (k = 0; k < SmbTpCount; k++)
        if (Pads[k]->Scroll.Held || (Pads[k]->StickReported & 4)) return TRUE;
    return FALSE;
}

ULONG SmbLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now)
{
    static struct rdch_st_row status[2 * MAX_PAD + 1];
    ULONG count, i;
    int k, n;

    count = SmbStatusRows(status, Max < 2 * MAX_PAD + 1 ? Max : 2 * MAX_PAD + 1);
    for (i = 0; i < count; i++) {
        const struct rdch_st_row *st = &status[i];
        struct rdch_live_row *row = &Rows[i];
        const SMB_PAD *p = NULL;

        rdch_live_row(row, st->id, st->generation, st->kind, (st->state & RDCH_ST_S_ENABLED) != 0);
        for (k = 0; k < SmbTpCount && p == NULL; k++)
            if (Pads[k]->StatusId == st->id) p = Pads[k];
        if (p == NULL) continue;
        if (st->kind == RDCH_ST_KIND_STICK) {
            HidExtLiveFill(p->Stick, row, Now);
            row->hw_buttons = (rdch_u32)(p->StickButtons | p->StickPs2Buttons);
            row->flags |= RDCH_LV_S_HW_BUTTONS;
            if (p->StickTp.Variant == TP_VARIANT_IBM) row->flags |= RDCH_LV_S_IBM_STICK;
            continue;
        }
        HidExtLiveFill(p->Mouse, row, Now);
        if (p->Ptp == NULL) continue;
        PtpLive(p->Ptp, row, (BOOLEAN)((st->state & RDCH_ST_S_TOUCHING) != 0));
        row->max_contacts = SMB_MAX_CONTACTS;
        row->hw_buttons |= p->Buttons;
        for (k = 0; k < row->contacts; k++)
            for (n = 0; n < p->Fr.N; n++)
                if ((p->Fr.C[n].Id & 15) == row->c[k].id && p->Fr.C[n].Z) {
                    row->c[k].pressure = p->Fr.C[n].Z;
                    row->pressure_max = 255;
                    row->flags |= RDCH_LV_S_PRESSURE;
                }
    }
    return count;
}
#endif
static BOOLEAN Inited, Ps2Seen, Ps2Taken, DirectDone, DirectProbeHeld;
static BOOLEAN SplitPs2Resolved;
static volatile BOOLEAN SplitPs2Seen;  /* Notify can set this on the PS/2 thread. */
static ULONG Mode, DirectOverride;

void SmbusHoldDirectProbe(BOOLEAN Hold)
{
    DirectProbeHeld = Hold;
}

void SmbusPs2Present(void)
{
    SplitPs2Seen = TRUE;
}

void SmbusPs2Resolved(void)
{
    SplitPs2Resolved = TRUE;
}

static ULONG GetMode(void)
{
    return OsGetConfig("Smbus", 1);
}

/* Plug and Play ownership (record 0002, section 5): SmbOwnedCount names how
   many of SmbOwned0 .. SmbOwned7 hold an SMBus PCI function the host owns,
   each (bus << 8) | (device << 3) | function. A function is owned when its
   key is one of them; the absent count owns every function, so NT 3.1 to 4.0
   behave as before, and a count of 0 owns none. */
#ifndef PLAT_SMB_WDM
#define SMB_OWNED_MAX       8
#endif

static ULONG SmbOwnedCount;
static ULONG SmbOwnedList[SMB_OWNED_MAX];
#ifdef PLAT_SMB_WDM
void SmbusSetOwned(const ULONG *Keys, ULONG Count)
{
    SmbOwnedCount = Count < SMB_OWNED_MAX ? Count : SMB_OWNED_MAX;
    if (SmbOwnedCount != 0)
        UsbMemCpy(SmbOwnedList, Keys, SmbOwnedCount * sizeof(*Keys));
}
#else
static BOOLEAN SmbOwnedRead;

static void ReadSmbOwned(void)
{
    ULONG i;

    if (SmbOwnedRead) return;
    SmbOwnedRead = TRUE;
    SmbOwnedCount = OsGetConfig("SmbOwnedCount", 0xFFFFFFFFUL);
    for (i = 0; i < SMB_OWNED_MAX && i < SmbOwnedCount; i++) {
        char name[16];
        UsbFormat(name, sizeof(name), "SmbOwned%u", i);
        SmbOwnedList[i] = OsGetConfig(name, 0xFFFFFFFFUL);
    }
}

#endif

/* ------------------------------------------------------------------ */
/* the PS/2 mouse device in ACPI: its ids (_HID, _CID)                  */
/* ------------------------------------------------------------------ */

#ifdef PLAT_SMB_WDM
#define MAX_IDS     PAD_IDS_MAX
#else
#define MAX_IDS     8
#endif
static char AcpiIds[MAX_IDS][9];
static int NAcpiIds;
#ifdef PLAT_SMB_WDM
static ULONG IdWaitStarted;

static void ReadAcpiIds(void)
{
    NAcpiIds = WdmSmbReadIds(AcpiIds);
}
#else
static BOOLEAN AcpiRead;

static ULONG PkgLen(const UCHAR *p, ULONG Avail, ULONG *Hdr)
{
    ULONG n = p[0] >> 6, len, i;

    if (Avail < n + 1) {
        return 0;
    }
    if (n == 0) {
        *Hdr = 1;
        return p[0] & 0x3F;
    }
    len = p[0] & 0x0F;
    for (i = 0; i < n; i++) {
        len |= (ULONG)p[1 + i] << (4 + 8 * i);
    }
    *Hdr = n + 1;
    return len;
}

static void EisaStr(const UCHAR *b, char *Out)
{
    USHORT v = (USHORT)((b[0] << 8) | b[1]);
    static const char hex[] = "0123456789ABCDEF";

    Out[0] = (char)('@' + ((v >> 10) & 0x1F));
    Out[1] = (char)('@' + ((v >> 5) & 0x1F));
    Out[2] = (char)('@' + (v & 0x1F));
    Out[3] = hex[b[2] >> 4];
    Out[4] = hex[b[2] & 15];
    Out[5] = hex[b[3] >> 4];
    Out[6] = hex[b[3] & 15];
    Out[7] = 0;
}

static BOOLEAN IdLike(const char *s)
{
    int i;

    for (i = 0; i < 3; i++) {
        if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') || s[i] == '_')) return FALSE;
    }
    for (i = 3; i < 7; i++) {
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'A' && s[i] <= 'F') || (s[i] >= 'a' && s[i] <= 'f'))) return FALSE;
    }
    return (BOOLEAN)(s[7] == 0);
}

static void AddId(const char *s)
{
    int i;

    for (i = 0; i < NAcpiIds; i++) {
        if (UsbMemCmp(AcpiIds[i], s, 8) == 0) return;
    }
    if (NAcpiIds < MAX_IDS) {
        UsbMemCpy(AcpiIds[NAcpiIds++], s, 8);
    }
}

/* every EisaId and 7 character id string in T[From..To) */
static void IdsIn(const UCHAR *T, ULONG From, ULONG To)
{
    ULONG i;
    char s[9];

    for (i = From; i + 5 <= To; i++) {
        if (T[i] == 0x0C) {
            EisaStr(T + i + 1, s);
            if (IdLike(s) && s[0] != '@') AddId(s);
        } else if (T[i] == 0x0D && i + 9 <= To && T[i + 8] == 0) {
            UsbMemCpy(s, T + i + 1, 8);
            if (IdLike(s)) AddId(s);
        }
    }
}

/* the innermost Device () around Pos */
static BOOLEAN DeviceAround(const UCHAR *T, ULONG Len, ULONG Pos, ULONG *Body, ULONG *End)
{
    ULONG i, best = 0;
    BOOLEAN found = FALSE;

    for (i = 36; i + 8 < Len && i < Pos; i++) {
        ULONG hdr = 0, plen;
        if (T[i] != 0x5B || T[i + 1] != 0x82) {
            continue;
        }
        plen = PkgLen(T + i + 2, Len - i - 2, &hdr);
        if (plen < hdr + 4 || i + 2 + plen > Len || i + 2 + plen <= Pos) {
            continue;
        }
        if (!found || i > best) {
            best = i;
            *Body = i + 2 + hdr;
            *End = i + 2 + plen;
            found = TRUE;
        }
    }
    return found;
}

/* devices with a PS/2 mouse id (PNP0Fxx): all their ids.  A _HID that is a
   method counts with every id constant in it (the methods are not run). */
static void ReadAcpiIds(void)
{
    int t;

    if (AcpiRead) {
        return;
    }
    AcpiRead = TRUE;
    if (AcpiInit() == 0) {
        return;
    }
    for (t = 0; AcpiTable(t) != NULL; t++) {
        const ACPI_TABLE *a = AcpiTable(t);
        ULONG i;
        if (a->Sig != ACPI_SIG('D', 'S', 'D', 'T') && a->Sig != ACPI_SIG('S', 'S', 'D', 'T')) {
            continue;
        }
        for (i = 36; i + 5 <= a->Len; i++) {
            const UCHAR *p = a->Va + i;
            BOOLEAN ps2 = (BOOLEAN)((p[0] == 0x0C && p[1] == 0x41 && p[2] == 0xD0 && p[3] == 0x0F) ||
                                    (i + 9 <= a->Len && p[0] == 0x0D && p[1] == 'P' && p[2] == 'N' && p[3] == 'P' &&
                                     p[4] == '0' && p[5] == 'F' && p[8] == 0));
            ULONG body, end;
            if (ps2 && DeviceAround(a->Va, a->Len, i, &body, &end)) {
                IdsIn(a->Va, body, end);
                i = end;
            }
        }
    }
    if (NAcpiIds != 0) {
        char line[96];
        int k, o = 0;
        for (k = 0; k < NAcpiIds; k++) {
            o += UsbFormat(line + o, (int)sizeof(line) - o, " %s", AcpiIds[k]);
        }
        UsbLog(LOG_INFO, "smbus: PS/2 mouse in ACPI:%s\n", line);
    }
}

#endif

static BOOLEAN AcpiWhitelisted(void)
{
    int i;

#ifndef PLAT_SMB_WDM
    ReadAcpiIds();
#endif
    for (i = 0; i < NAcpiIds; i++) {
        if (SmbPnpWhitelisted(AcpiIds[i])) return TRUE;
    }
    return FALSE;
}

static BOOLEAN AcpiForcePad(void)
{
    int i;

#ifndef PLAT_SMB_WDM
    ReadAcpiIds();
#endif
    for (i = 0; i < NAcpiIds; i++) {
        if (SmbPnpForcePad(AcpiIds[i])) return TRUE;
    }
    return FALSE;
}

static BOOLEAN AcpiHasId(const char *Id)
{
    int i;

#ifndef PLAT_SMB_WDM
    ReadAcpiIds();
#endif
    for (i = 0; i < NAcpiIds; i++) {
        if (UsbMemCmp(AcpiIds[i], Id, 8) == 0) return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* output: contacts to the gestures of ptp.c                            */
/* ------------------------------------------------------------------ */

/* The gesture code reads precision touch pad reports; the contacts are put
   into one made up for it: byte 0 bit 0 the pad's click, byte 1 the contact
   count, then 5 contacts of tip (bit), id (byte), X, Y (16 bit). */
#define PTP_REP_LEN     32

static void Field(HID_FIELD *F, USHORT Off, UCHAR Size, LONG Max)
{
    UsbMemSet(F, 0, sizeof(*F));
    F->Valid = 1;
    F->Size = Size;
    F->Count = 1;
    F->Offset = Off;
    F->Max = Max;
}

static void PadLayout(SMB_PAD *p, HID_PTP_LAYOUT *L)
{
    int k;

    UsbMemSet(L, 0, sizeof(*L));
    L->Valid = 1;
    L->NFingers = 5;
    Field(&L->Button, 0, 1, 1);
    Field(&L->Count, 8, 8, 255);
    for (k = 0; k < 5; k++) {
        USHORT b = (USHORT)(16 + 48 * k);
        Field(&L->F[k].Tip, b, 1, 1);
        Field(&L->F[k].Id, (USHORT)(b + 8), 8, 255);
        Field(&L->F[k].X, (USHORT)(b + 16), 16, p->MaxX);
        Field(&L->F[k].Y, (USHORT)(b + 32), 16, p->MaxY);
    }
}

static void PutContact(UCHAR *R, int Slot, BOOLEAN Down, UCHAR Id, LONG X, LONG Y)
{
    UCHAR *c = R + 2 + Slot * 6;

    c[0] = (UCHAR)(Down ? 1 : 0);
    c[1] = Id;
    c[2] = (UCHAR)X;
    c[3] = (UCHAR)(X >> 8);
    c[4] = (UCHAR)Y;
    c[5] = (UCHAR)(Y >> 8);
}

/* a frame of contacts: the ones down, and those that left since the last one */
static void PadFrame(SMB_PAD *p, const SMB_FRAME *F, UCHAR PadButton)
{
    UCHAR rep[PTP_REP_LEN];
    struct { UCHAR Down, Id; LONG X, Y; } e[SMB_MAX_CONTACTS + 16];
    USHORT now = 0;
    int n = 0, i, k;

    if (p->Ptp == NULL || p->Mouse == NULL) {
        return;
    }
    for (i = 0; i < F->N; i++) {
        UCHAR id = (UCHAR)(F->C[i].Id & 15);
        now |= (USHORT)(1 << id);
        e[n].Down = 1; e[n].Id = id; e[n].X = F->C[i].X; e[n].Y = F->C[i].Y;
        p->LastX[id] = F->C[i].X;
        p->LastY[id] = F->C[i].Y;
        n++;
    }
    for (k = 0; k < 16; k++) {
        if ((p->PrevIds & (1 << k)) && !(now & (1 << k))) {
            e[n].Down = 0; e[n].Id = (UCHAR)k; e[n].X = p->LastX[k]; e[n].Y = p->LastY[k];
            n++;
        }
    }
    if (n == 0 && PadButton == p->LastPadButton && p->PrevIds == 0) {
        return;                                     /* nothing on the pad, nothing changed */
    }
    p->PrevIds = now;
    p->LastPadButton = PadButton;
    p->Frames++;
#ifdef RDC_NT_STATUS
    p->ActivityEpoch = NtStatusConsoleEpoch(NULL);
#endif
    /* up to five contacts per report; more go into a second one (count 0) */
    for (i = 0; i == 0 || i < n; i += 5) {
        UsbMemSet(rep, 0, sizeof(rep));
        rep[0] = (UCHAR)(PadButton ? 1 : 0);
        rep[1] = (UCHAR)(i == 0 ? n : 0);
        for (k = 0; k < 5 && i + k < n; k++) {
            PutContact(rep, k, e[i + k].Down, e[i + k].Id, e[i + k].X, e[i + k].Y);
        }
        PtpReport(p->Ptp, rep, sizeof(rep), p->Mouse);
    }
#ifdef RDC_NT_STATUS
    HidExtLiveTouch(p->Mouse, (ULONG)p->Ptp->PrevN);
#endif
    if (F->N != 0) {
        p->LastActive = OsTimeMs();
    }
}

/* separate buttons and the trackpoint */
static void StickOut(SMB_PAD *p, LONG Dx, LONG Dy)
{
    UCHAR b = (UCHAR)(p->Buttons | p->StickButtons | p->StickPs2Buttons);

    int wheel = 0;

#ifdef RDC_NT_STATUS
    {
        /* the stick's own buttons: a pad's separate ones are not its use */
        UCHAR held = (UCHAR)(p->StickButtons | p->StickPs2Buttons);

        if (Dx != 0 || Dy != 0 || held != p->StickHeld) {
            p->StickSeen = 1;
            p->StickFrameMs = OsTimeMs();
            p->StickEpoch = NtStatusConsoleEpoch(NULL);
            HidExtLiveStick(p->Stick, held, Dx, Dy);
        }
        p->StickHeld = held;
    }
#endif
    if (p->Stick == NULL) return;
    if (p->SetSerial != RdcSetSerial && !p->Scroll.Held && !(p->StickReported & 4)) {
        p->SetSerial = RdcSetSerial;
        p->NoScroll = !RdcGetConfig(RDC_SET_StickMiddleScroll, RDC_SET_StickMiddleScroll_DEFAULT);
    }
    /* Only a trackpoint scrolls: separate buttons alone stay buttons. */
    if (!p->NoScroll && (RmiF03Streaming(&p->F03Port) || p->ElanStick)) {
        long x = Dx, y = Dy;
        int click;

        wheel = StickScrollStep(&p->Scroll, b & 4, &x, &y, &click);
        Dx = x;
        Dy = y;
        b &= (UCHAR)~4;
        if (click) {
            p->StickReported = (UCHAR)(b | 4);
            HidExtMouse(p->Stick, p->StickReported, 0, 0, 0, 0);
        }
    }
    if (Dx == 0 && Dy == 0 && wheel == 0 && b == p->StickReported) {
        return;
    }
    p->StickReported = b;
    HidExtMouse(p->Stick, b, Dx, Dy, (SHORT)wheel, 0);
}

static BOOLEAN Attach(SMB_PAD *p)
{
    HID_PTP_LAYOUT pl;
    HID_MOUSE_LAYOUT ml;

    if (p->MaxX <= 0) p->MaxX = 4000;
    if (p->MaxY <= 0) p->MaxY = p->MaxX * 2 / 3;
    if (p->Ptp == NULL) {
        p->Ptp = (PTP_STATE *)OsAlloc(sizeof(PTP_STATE));
        if (p->Ptp == NULL) return FALSE;
    }
    PadLayout(p, &pl);
    PtpInit(p->Ptp, &pl);
#ifdef RDC_WDM_PINCH
    {
        BOOLEAN WdmSmbPinch(void *, const USB_KEY_EVENT *);
        void WdmSmbPinchWheel(void *, SHORT);
        p->Ptp->PinchKey = WdmSmbPinch;
        p->Ptp->PinchWheel = WdmSmbPinchWheel;
        p->Ptp->PinchContext = p->H;
    }
#endif
    /* what the system is told about the pointer: three buttons and a wheel */
    UsbMemSet(&ml, 0, sizeof(ml));
    ml.Kind = HID_PTR_TOUCHPAD;
    ml.ButtonsFirst = 1;
    Field(&ml.Buttons, 0, 1, 1);
    ml.Buttons.Count = 3;
    Field(&ml.Wheel, 8, 8, 127);
    ml.Wheel.Relative = 1;
    p->Mouse = HidExtAdd(HID_EXT_MOUSE, &ml, NULL, NULL);
#ifdef PLAT_SMB_WDM
    HidExtSetMouseOutput(p->Mouse, WdmSmbMouse, p->H);
#endif
    p->SetSerial = RdcSetSerial;
    p->NoScroll = !RdcGetConfig(RDC_SET_StickMiddleScroll, RDC_SET_StickMiddleScroll_DEFAULT);
    /* a second pointer for separate buttons and the trackpoint */
    if (p->Kind == SMB_PAD_ELAN || p->HasF03 || (p->HasGpio && !p->ClickPad)) {
        p->Stick = HidExtAdd(HID_EXT_MOUSE, &ml, NULL, NULL);
#ifdef PLAT_SMB_WDM
        HidExtSetMouseOutput(p->Stick, WdmSmbMouse, p->H);
#endif
    }
    p->NextPoll = OsTimeMs();
    p->LastActive = OsTimeMs();
    return (BOOLEAN)(p->Mouse != NULL);
}

/* ------------------------------------------------------------------ */
/* RMI4 over SMBus                                                      */
/* ------------------------------------------------------------------ */

/* which transfer failed, at which step and how (an SMB_ code), a few times a set-up */
static void RmiFailed(SMB_PAD *p, BOOLEAN Write, USHORT Addr, const char *At, int r)
{
    RmiF03Hush(&p->F03Port);            /* the stick is asked nothing on a failing bus */
    if (p->FailNotes >= 8) return;
    p->FailNotes++;
    UsbLog(LOG_INFO, "smbus: %s: RMI4 %s of %04x failed at the %s (%d)\n", p->Name, Write ? "write" : "read",
           Addr, At, r);
}

/* the command code of an RMI address: the device's mapping table (8 entries,
   given out in turn, as rmi_smbus.c does); each entry names the byte count, for
   a write too, and is used again for that count only */
static int RmiCode(SMB_PAD *p, USHORT Addr, UCHAR Count, BOOLEAN Read, UCHAR *Code)
{
    UCHAR e[4];
    int i, r;

    for (i = 0; i < 8; i++) {
        RMI_MAP *m = &p->Map[i];
        if (m->Addr == Addr && m->Count == Count && (m->Flags & 1) == (Read ? 0 : 1)) {
            if (Read) p->LastRead = Addr;
            p->MapFailed = 0;
            *Code = (UCHAR)i;
            return SMB_OK;
        }
    }
    i = p->MapNext;
    p->MapNext = (UCHAR)((i + 1) % 8);
    e[0] = (UCHAR)Addr;
    e[1] = (UCHAR)(Addr >> 8);
    e[2] = Count;
    e[3] = (UCHAR)(Read ? 0 : 1);
    r = SmbWriteBlock(p->H, p->Port, p->Addr, (UCHAR)(0x80 + i), e, 4);
    if (r < 0) {
        UsbMemSet(&p->Map[i], 0, sizeof(p->Map[i]));
        if (r != SMB_BUSY) RmiFailed(p, (BOOLEAN)!Read, Addr, "mapping entry", r);
        p->MapFailed = 1;
        return r;
    }
    if (Read) p->LastRead = Addr;
    p->MapFailed = 0;
    p->Map[i].Addr = Addr;
    p->Map[i].Count = e[2];
    p->Map[i].Flags = e[3];
    *Code = (UCHAR)i;
    return SMB_OK;
}

/* Whole: a block shorter than asked for is an error, not zeros. What a set-up reads
   tells the same each time and is tried again; a block that stays short is taken as
   it was. */
static int RmiReadBlocks(SMB_PAD *p, USHORT Addr, UCHAR *Buf, ULONG Len, BOOLEAN Whole)
{
    UCHAR tmp[SMB_BLOCK_MAX];

    UsbMemSet(Buf, 0, Len);
    while (Len > 0) {
        UCHAR n = (UCHAR)(Len > SMB_BLOCK_MAX ? SMB_BLOCK_MAX : Len), code;
        int r, tries = p->InSetup ? 3 : 1;
        do {
            r = RmiCode(p, Addr, n, TRUE, &code);
            if (r >= 0) r = SmbReadBlock(p->H, p->Port, p->Addr, code, tmp);
        } while (r < (int)n && --tries);
        if (r < 0 && p->MapFailed) return r;
        if (r >= 0 && Whole && r < (int)n) r = SMB_PROTO;
        if (r < 0) {
            RmiFailed(p, FALSE, Addr, "data block", r);
            return r;
        }
        UsbMemCpy(Buf, tmp, (ULONG)r < n ? (ULONG)r : n);
        Buf += n;
        Len -= n;
        Addr = (USHORT)(Addr + SMB_BLOCK_MAX);
    }
    return SMB_OK;
}

static int RmiRead(SMB_PAD *p, USHORT Addr, UCHAR *Buf, ULONG Len)
{
    return RmiReadBlocks(p, Addr, Buf, Len, FALSE);
}

static int RmiWrite(SMB_PAD *p, USHORT Addr, const UCHAR *Buf, ULONG Len)
{
    while (Len > 0) {
        UCHAR n = (UCHAR)(Len > SMB_BLOCK_MAX ? SMB_BLOCK_MAX : Len), code;
        int r = RmiCode(p, Addr, n, FALSE, &code);
        if (r < 0) return r;
        r = SmbWriteBlock(p->H, p->Port, p->Addr, code, Buf, n);
        if (r < 0) {
            RmiFailed(p, TRUE, Addr, "data block", r);
            return r;
        }
        Buf += n;
        Len -= n;
        Addr = (USHORT)(Addr + n);
    }
    return SMB_OK;
}

static int RmiRead1(SMB_PAD *p, USHORT Addr)
{
    UCHAR b;
    int r = RmiRead(p, Addr, &b, 1);
    return r < 0 ? r : b;
}

/* register descriptor of F12 at Addr: its size, the presence register, the structure */
static BOOLEAN RmiDesc(SMB_PAD *p, USHORT Addr, RMI_REG_DESC *D)
{
    UCHAR pres[35], st[128];
    int n = RmiRead1(p, Addr);
    ULONG ss;

    if (n < 1 || n > (int)sizeof(pres) || RmiRead(p, (USHORT)(Addr + 1), pres, (ULONG)n) < 0) {
        return FALSE;
    }
    ss = RmiDescStructSize(pres, (ULONG)n);
    if (ss == 0 || ss > sizeof(st) || RmiRead(p, (USHORT)(Addr + 2), st, ss) < 0) {
        return FALSE;
    }
    return (BOOLEAN)(RmiParseRegDesc(pres, (ULONG)n, st, ss, D) == 0);
}

static BOOLEAN RmiF12(SMB_PAD *p)
{
    RMI_REG_DESC *d = (RMI_REG_DESC *)OsAlloc(sizeof(RMI_REG_DESC) * 2);
    RMI_FN *f = &p->F2D;
    UCHAR t[16];
    int q, idx;
    BOOLEAN ok = FALSE;

    if (d == NULL) {
        return FALSE;
    }
    q = RmiRead1(p, f->Query);
    if (q < 0 || !(q & 1)) {
        UsbLog(LOG_INFO, "smbus: %s: F12 without register descriptors\n", p->Name);
        goto out;
    }
    /* query + 1: query descriptor, + 4: control, + 7: data */
    if (!RmiDesc(p, (USHORT)(f->Query + 4), &d[0]) || !RmiDesc(p, (USHORT)(f->Query + 7), &d[1])) {
        UsbLog(LOG_INFO, "smbus: %s: F12 register descriptors not readable\n", p->Name);
        goto out;
    }
    /* control 8: sensor tuning, subpacket 0 = maximum X and Y */
    idx = RmiDescIndex(&d[0], 8);
    if (idx < 0 || d[0].Size[8] > sizeof(t) || d[0].Size[8] < 4 || !(d[0].SubMap[8] & 1) ||
        RmiRead(p, (USHORT)(f->Ctrl + idx), t, d[0].Size[8]) < 0) {
        UsbLog(LOG_INFO, "smbus: %s: F12 has no sensor tuning register\n", p->Name);
        goto out;
    }
    p->MaxX = GET16(t);
    p->MaxY = GET16(t + 2);
    if (!RmiDescHas(&d[1], 1)) {
        UsbLog(LOG_INFO, "smbus: %s: F12 reports no objects (data 1)\n", p->Name);
        goto out;
    }
    p->Objects = d[1].Subpackets[1];
    p->Data1Off = (USHORT)RmiDescByteOffset(&d[1], 1);
    /* the objects that fit into one block read (four from offset 0: enough for gestures) */
    p->DataLen = (USHORT)(p->Data1Off + p->Objects * 8);
    if (p->DataLen > SMB_BLOCK_MAX) {
        p->DataLen = SMB_BLOCK_MAX;
    }
    if (p->Data1Off + 8 > p->DataLen) {
        goto out;
    }
    p->Is2D = 12;
    p->Irq2D = 1UL << f->IrqPos;                    /* absolute data (the next one: relative) */
    ok = TRUE;
out:
    OsFree(d);
    return ok;
}

static BOOLEAN RmiF11(SMB_PAD *p)
{
    RMI_FN *f = &p->F2D;
    UCHAR q[4], t[4];
    int fingers;

    if (RmiRead(p, (USHORT)(f->Query + 1), q, 4) < 0 || !(q[0] & 0x10)) {
        UsbLog(LOG_INFO, "smbus: %s: F11 without absolute data\n", p->Name);
        return FALSE;
    }
    fingers = (q[0] & 7) == 5 ? 10 : (q[0] & 7) + 1;
    if (RmiRead(p, (USHORT)(f->Ctrl + 6), t, 4) < 0) {
        return FALSE;
    }
    p->MaxX = GET16(t) & 0x0FFF;
    p->MaxY = GET16(t + 2) & 0x0FFF;
    p->Objects = (UCHAR)fingers;
    p->DataLen = (USHORT)((fingers + 3) / 4 + fingers * 5);
    if (p->DataLen > SMB_BLOCK_MAX) {
        p->DataLen = SMB_BLOCK_MAX;
    }
    p->Is2D = 11;
    p->Irq2D = 1UL << f->IrqPos;
    return TRUE;
}

/* buttons: which GPIOs are buttons, and which button they are (rmi_f30.c / rmi_f3a.c) */
/* FALSE: a read failed */
static BOOLEAN RmiGpioRead(SMB_PAD *p)
{
    RMI_FN *f = &p->Gpio;
    UCHAR q[2], dir[4], btn[4], exist[4];
    int i, count, mapped = 0, stick = 0, n;

    UsbMemSet(p->GpioMap, 0, sizeof(p->GpioMap));
    p->HasGpio = 0;
    if (!p->GpioIsF3a) {
        USHORT a = f->Ctrl;
        if (RmiRead(p, f->Query, q, 2) < 0) return FALSE;
        if (!(q[0] & 0x08)) return TRUE;                /* no GPIOs */
        count = q[0 + 1] & 0x1F;
        p->GpioRegs = (UCHAR)((count + 7) / 8);
        if (p->GpioRegs == 0 || p->GpioRegs > 4) return TRUE;
        if (q[0] & 0x04) a = (USHORT)(a + p->GpioRegs);    /* control 0: GPIO and LED */
        a++;                                                /* control 1 */
        if (RmiRead(p, a, dir, p->GpioRegs) < 0 || RmiRead(p, (USHORT)(a + p->GpioRegs), btn, p->GpioRegs) < 0) {
            return FALSE;
        }
        for (i = 0; i < p->GpioRegs; i++) exist[i] = 0xFF;
    } else {
        int r = RmiRead1(p, f->Query);
        if (r < 0) return FALSE;
        count = r & 0x7F;
        p->GpioRegs = (UCHAR)((count + 7) / 8);
        if (p->GpioRegs == 0 || p->GpioRegs > 4) return TRUE;
        if (RmiRead(p, (USHORT)(f->Query + 1), exist, p->GpioRegs) < 0 ||
            RmiRead(p, (USHORT)(f->Ctrl + 1), dir, p->GpioRegs) < 0) {
            return FALSE;
        }
        for (i = 0; i < p->GpioRegs; i++) btn[i] = 0xFF;
    }
    n = count < 6 ? count : 6;
    for (i = 0; i < n; i++) {
        UCHAR bit = (UCHAR)(1 << (i % 8));
        /* F30: direction input (0) and "is a button"; F3A: exists and input */
        if ((dir[i / 8] & bit) || !(btn[i / 8] & bit) || !(exist[i / 8] & bit)) {
            continue;
        }
        if (p->StickBtns && i >= 3 && i < 6) {
            if (stick < 3) p->GpioMap[i] = (UCHAR)(0x81 + stick++);
        } else if (!p->ClickPad || !mapped) {
            if (mapped < 3) p->GpioMap[i] = (UCHAR)(1 + mapped);
            mapped++;
        }
    }
    if (mapped == 1) {
        p->ClickPad = 1;                                /* one button: the pad's click */
    }
    p->GpioCount = (UCHAR)(count > 16 ? 16 : count);
    p->HasGpio = 1;
    p->IrqGpio = 1UL << f->IrqPos;
    return TRUE;
}

/* A pad that is set up again has the buttons it had: a read that fails now does not cost
   them, or let go of one that is down. */
static void RmiGpio(SMB_PAD *p)
{
    UCHAR map[sizeof(p->GpioMap)], count = p->GpioCount, regs = p->GpioRegs;

    UsbMemCpy(map, p->GpioMap, sizeof(map));
    if (RmiGpioRead(p)) {
        p->GpioKnown = p->HasGpio;
    } else if (p->GpioKnown) {
        UsbMemCpy(p->GpioMap, map, sizeof(map));
        p->GpioCount = count;
        p->GpioRegs = regs;
        p->HasGpio = 1;
        p->IrqGpio = 1UL << p->Gpio.IrqPos;
    }
}

/* A transfer that ended with SMB_BUSY has not run: another owner holds the host. It is
   made again until a whole set-up has waited two seconds for the host, the waits of
   transfers that got it included: given up on, it could leave the stick inside a command,
   which silences it for the boot. A transfer that gets the host is never held back. */
#define F03_WAIT_MS     2000

static BOOLEAN F03Refused(SMB_PAD *p, int Result, ULONG Start)
{
    p->F03Waited += SmbHostWaited - Start;
    return (BOOLEAN)(Result == SMB_BUSY && p->F03Waited < F03_WAIT_MS);
}

static int F03Read(void *Ctx, wh_u16 Address, wh_u8 *Buffer, wh_u8 Length)
{
    SMB_PAD *p = (SMB_PAD *)Ctx;
    ULONG start;
    int r;

    do {
        start = SmbHostWaited;
        r = RmiReadBlocks(p, Address, Buffer, Length, TRUE);
    } while (F03Refused(p, r, start));
    return r < 0 ? -1 : 0;
}

static int F03Write(void *Ctx, wh_u16 Address, wh_u8 Byte)
{
    SMB_PAD *p = (SMB_PAD *)Ctx;
    ULONG start;
    int r;

    do {
        start = SmbHostWaited;
        r = RmiWrite(p, Address, &Byte, 1);
    } while (F03Refused(p, r, start));
    return r < 0 ? -1 : 0;
}

/* The set-up runs in the worker at passive level, where the system's clock,
   which its budgets are measured with, advances through each sleep. */
static void F03Wait(void *Ctx, wh_u32 Ms)
{
    (void)Ctx;
    OsSleepMs(Ms);
}

static wh_u32 F03Now(void *Ctx)
{
    (void)Ctx;
    return OsTimeMs();
}

/* The Stick settings of src/include/rdchset.tsv: only the rows that hold
 * a value; the installer's "not set" leaves the device's own value. */
static wh_u32 StickConfig(void *Ctx, const char *Name, wh_u32 Default)
{
    (void)Ctx;
    return (wh_u32)RdcGetConfig(Name, (ULONG)Default);
}

static void StickSettings(TP_SETTINGS *s)
{
    TpHostSettings(s, StickConfig, NULL);
}

static void StickLetGo(SMB_PAD *p)
{
    p->StickKept = 0;
    p->StickPs2Buttons = 0;
    /* a lost release is not a middle click; a wired middle button that is still
       down keeps its hold and gives none when it goes up (smbf03.c) */
    if (p->StickButtons & 4) p->Scroll.Scrolled = TRUE;
    else p->Scroll.Held = 0;
    StickOut(p, 0, 0);
    p->StickSeen = 0;               /* a loss is no activity */
}

/* a release may be gone: the stick is asked what is down */
static void StickDoubtful(SMB_PAD *p)
{
    if (p->StickPs2Buttons && RmiF03Hold(&p->F03Port, p->StickKept)) p->StickKept = 1;
    else StickLetGo(p);
}

/* bytes of the stick's stream are gone */
static void F03Lost(SMB_PAD *p)
{
    UsbMemSet(&p->Pkt, 0, sizeof(p->Pkt));
    RmiF03Lost(&p->F03Port);
    StickDoubtful(p);
}

/* The stick said how its buttons stand: one it calls up lost its release, which is no
   middle click. */
static void StickLevel(SMB_PAD *p)
{
    UCHAR level = RmiF03Level(&p->F03Port);

    if (!(p->StickPs2Buttons & ~level)) return;
    p->StickPs2Buttons &= level;
    if (!((p->StickPs2Buttons | p->StickButtons | p->Buttons) & 4)) p->Scroll.Held = 0;
    StickOut(p, 0, 0);
}

/* the bytes of the stick, from the output buffers of a finished read or, with
   none, from the give-back */
static void F03Feed(SMB_PAD *p, const UCHAR *Obs, ULONG Len)
{
    UCHAR bytes[RMIF03_STREAM_MAX], btn;
    ULONG wire = p->F03Port.WireErrors;
    UCHAR told = p->F03Port.Told;
    int n = RmiF03Attention(&p->F03Port, Obs, Len, bytes, (int)sizeof(bytes)), i;

    if (RmiF03Forget(&p->F03Port)) UsbMemSet(&p->Pkt, 0, sizeof(p->Pkt));
    if (p->F03Port.Told != told) {
        UsbLog(LOG_INFO, "smbus: %s: F03 stick asked, status %02x: %s\n", p->Name, p->F03Port.Said,
               RmiF03ReplayPending(&p->F03Port) ? "it was reset, set up again" :
               p->F03Port.Word.Off ? "not taken" : "reporting");
        if (RmiF03ReplayPending(&p->F03Port)) told = p->F03Port.Told;
    }
    if (p->F03Port.WireErrors != wire) {
        /* A flagged byte is gone, so what is left may splice two packets. */
        F03Lost(p);
        n = 0;                          /* a reset reply among it is still obeyed */
    }
    for (i = 0; i < n; i++) {
        LONG x, y;

        if (p->F03Port.Told != told && i == p->F03Port.ToldAt) {
            told = p->F03Port.Told;
            StickLevel(p);
        }
        if (SmbPs2Packet(&p->Pkt, bytes[i], &x, &y, &btn)) {
            p->StickPs2Buttons = btn;
            p->StickKept = 0;
            StickOut(p, x, y);
        }
    }
    if (p->F03Port.Told != told) StickLevel(p);
    /* a short read lost bytes, a release perhaps: what follows starts a packet */
    if (Obs != NULL && Len < p->F03Len) F03Lost(p);
    if (RmiF03Ran(&p->F03Port)) {
        UsbMemSet(&p->Pkt, 0, sizeof(p->Pkt));
        StickDoubtful(p);
    }
}

/* F01's interrupt enable with or without F03's bit */
static int F03Listen(void *Ctx, int On)
{
    SMB_PAD *p = (SMB_PAD *)Ctx;
    ULONG f03 = p->F03.IrqCount ? 1UL << p->F03.IrqPos : 0;
    UCHAR mask[4];
    int i;

    /* A set-up behind a reset of the stick: the interrupt is on since this
       pad's set-up, and a register access could only cost the stick. */
    if (On && (p->IrqMask & p->IrqF03)) return 0;
    if (!On) p->IrqMask &= ~p->IrqF03;
    /* whole: a short read would write back bits that were never read */
    if (F03Read(p, (wh_u16)(p->F01.Ctrl + 1), mask, p->IrqRegs) < 0) return -1;
    for (i = 0; i < p->IrqRegs; i++) {
        UCHAR bit = (UCHAR)(f03 >> (8 * i));
        mask[i] = (UCHAR)(On ? mask[i] | bit : mask[i] & ~bit);
    }
    {
        ULONG start;
        int r;

        do {
            start = SmbHostWaited;
            r = RmiWrite(p, (USHORT)(p->F01.Ctrl + 1), mask, p->IrqRegs);
        } while (F03Refused(p, r, start));
        return r < 0 ? -1 : 0;
    }
}

static int F03Attend(void *Ctx, wh_u32 *Bits)
{
    SMB_PAD *p = (SMB_PAD *)Ctx;
    UCHAR st[4];
    wh_u32 bits = 0;
    int i;

    /* This read takes what is pending, also when the stick then fails: the pad
       poll reads its data again. */
    p->Resync = 1;
    if (F03Read(p, (wh_u16)(p->F01.Data + 1), st, p->IrqRegs) < 0) return -1;
    for (i = 0; i < p->IrqRegs; i++) bits |= (wh_u32)st[i] << (8 * i);
    *Bits = bits;
    return 0;
}

/* Steps 1 to 4 and 6 of record 0027, section 10, from the worker with no
 * transfer of this pad in flight: take the stream, quiesce, the TrackPoint
 * read-ID and set-up of section 9, give it back after Enable's ACK. The
 * partial stick packet is cleared and its buttons are released; a failed
 * stick is off, the pad is not. The mark that keeps every later start of this
 * boot away from the stick is written before the first command and taken back
 * unless one was interrupted; without it no register is touched. */
static void RmiF03Setup(SMB_PAD *p, const char *When)
{
    BOOLEAN armed;
    int r;

    UsbMemSet(&p->Pkt, 0, sizeof(p->Pkt));
    p->StickPs2Buttons = 0;
    p->Scroll.Held = 0;                 /* a lost release is not a middle click */
    StickOut(p, 0, 0);
    p->StickSeen = 0;
    if (RmiF03Take(&p->F03Port, NULL, 0) != 0) {
        UsbLog(LOG_INFO, "smbus: %s: the F03 pass-through does not open\n", p->Name);
        return;
    }
    armed = RdcF03Arm();
    r = RmiF03Configure(&p->F03Port, &p->StickTp, armed ? &p->StickSet : NULL);
    p->LastStatus = OsTimeMs();         /* the set-up has just read the buffers */
    if (armed) RdcF03Finish((BOOLEAN)RmiF03Quiet(&p->F03Port));
    if (p->StickTp.Variant) {
        char line[64];


        TpDescribe(&p->StickTp, line, sizeof(line));
        UsbLog(LOG_INFO, "smbus: %s: %s %s, %s middle button, %u settings written, uncertain %u\n",
               p->Name, line, When, TpHasMiddle(&p->StickTp) ? "with" : "no",
               (unsigned)p->StickTp.Applied, (unsigned)p->StickTp.Uncertain);
    }
    if (r != RMIF03_TRACKPOINT) {
        UsbLog(LOG_INFO, "smbus: %s: F03 %s, reason %u, reopens %lu, busy rounds %lu\n", p->Name,
               r == RMIF03_PLAIN ? "plain stick motion" : "stick off", (unsigned)p->F03Port.Reason,
               (unsigned long)p->F03Port.Reopens, (unsigned long)p->F03Port.Busy);
        UsbLog(LOG_INFO, "smbus: %s: F03 step %u sent %lu seen %lu flagged %lu stray %lu first %02x %02x %02x %02x F01 %lx\n",
               p->Name, (unsigned)p->F03Port.Step, (unsigned long)p->F03Port.Sent,
               (unsigned long)p->F03Port.Seen, (unsigned long)p->F03Port.WireErrors,
               (unsigned long)p->F03Port.Stray, p->F03Port.First[0], p->F03Port.First[1], p->F03Port.First[2],
               p->F03Port.First[3], (unsigned long)p->F03Port.Status);
    }
    if (r == RMIF03_TRACKPOINT || r == RMIF03_PLAIN)
        p->StickKnown = 1;                          /* the guest answered: Status lists it from here on */
    if (RmiF03Quiet(&p->F03Port))
        UsbLog(LOG_INFO, "smbus: %s: a TrackPoint command was interrupted, the stick stays off until the next start of "
               "Windows\n", p->Name);
}

/* the interrupt sources of IrqMask on, beside those the pad has on already */
static BOOLEAN RmiIrqEnable(SMB_PAD *p)
{
    UCHAR mask[4];
    int i;

    if (RmiRead(p, (USHORT)(p->F01.Ctrl + 1), mask, p->IrqRegs) < 0) return FALSE;
    for (i = 0; i < p->IrqRegs; i++) mask[i] |= (UCHAR)(p->IrqMask >> (8 * i));
    return (BOOLEAN)(RmiWrite(p, (USHORT)(p->F01.Ctrl + 1), mask, p->IrqRegs) >= 0);
}

/* A set-up of the stick that lost a transfer at a command boundary: a few more, later. */
static void RmiF03Failed(SMB_PAD *p)
{
    if (!RmiF03Again(&p->F03Port) || p->F03Tries >= RMIF03_AGAIN_TRIES) return;
    p->F03Tries++;
    p->F03Again = 1;
    p->F03At = OsTimeMs();
}

/* F03: the PS/2 pass-through and the stick behind it, opened by the worker
 * after the pad itself has started, so that neither its waits nor the
 * registry are in the path of a wake. A stick that does not answer read-ID
 * keeps plain stick motion and no register settings. The attention mask
 * includes F03 only once the stick streams. */
static void RmiF03(SMB_PAD *p)
{
    RMI_FN *f = &p->F03;
    RMIF03_WORD word = p->F03Port.Word;
    RMIF03_BUS bus;
    int opened;

    p->F03Due = p->F03Again = 0;
    p->F03Waited = 0;
    p->StickTp.Variant = 0;
    bus.Ctx = p;
    bus.Listen = F03Listen;
    bus.Attend = F03Attend;
    bus.Read = F03Read;
    bus.Write = F03Write;
    bus.Wait = F03Wait;
    bus.Now = F03Now;
    opened = RmiF03Init(&p->F03Port, &bus, f->Query, f->Data, RdcF03Quiet());
    p->F03Port.Word = word;
    if (!RdcGetConfig(RDC_SET_StickResetCheck, RDC_SET_StickResetCheck_DEFAULT)) p->F03Port.Word.Off = 1;
    if (opened != 0) {
        UsbLog(LOG_INFO, "smbus: %s: the F03 pass-through does not open%s\n", p->Name,
               RmiF03Quiet(&p->F03Port) ? ", a TrackPoint command was interrupted since Windows started" : "");
        RmiF03Failed(p);
        return;
    }
    p->F03Len = p->F03Port.ObLength;
    StickSettings(&p->StickSet);
    RmiF03Setup(p, "found");
    if (!RmiF03Streaming(&p->F03Port)) {
        /* the pad refused its side before any byte went to the stick: the pad
           is set up again, a few times */
        if (!p->F03Port.Sent && p->F03Port.BusErrors && p->F03Tries < 3) {
            p->F03Tries++;
            p->RetryAt = OsTimeMs() + 2000;
        } else {
            RmiF03Failed(p);
        }
        return;
    }
    p->F03Tries = 0;
    p->IrqF03 = 1UL << f->IrqPos;
    p->IrqMask |= p->IrqF03;
    /* F03Listen put the interrupt on before the stick streamed: a second write
       could only cost the whole pad a restart. */
    F03Feed(p, NULL, 0);        /* what came with Enable's ACK */
}

static BOOLEAN RmiInit(SMB_PAD *p)
{
    UCHAR e[6], q[21], b, mask[4];
    int page, empty = 0, irq = 0, v;
    USHORT a;
    BOOLEAN has2D = FALSE, f12 = FALSE;

    UsbMemSet(p->Map, 0, sizeof(p->Map));
    p->MapNext = 0;
    p->FailNotes = 0;
    p->F01.Num = 0;
    p->HasGpio = p->HasF03 = 0;
    p->IrqMask = 0;
    /* the SMBus version register activates the pad; 2 and 3 are known */
    v = SmbReadByteData(p->H, p->Port, p->Addr, 0xFD);
    if (v < 0) {
        return FALSE;
    }
    p->SmbVersion = (UCHAR)(v + 1);
    if (p->SmbVersion != 2 && p->SmbVersion != 3) {
        UsbLog(LOG_INFO, "smbus: %s: an unknown RMI SMBus version\n", p->Name);
        return FALSE;
    }
    /* page description tables, from 00E9h down on each page, two empty pages end it */
    for (page = 0; page < 8 && empty < 2; page++) {
        USHORT start = (USHORT)(page * 0x100 + 0xE9), end = (USHORT)(page * 0x100 + 5);
        for (a = start; a >= end; a = (USHORT)(a - 6)) {
            RMI_FN f;
            if (RmiRead(p, a, e, 6) < 0) {
                return FALSE;
            }
            if (e[5] == 0x00 || e[5] == 0xFF) {
                break;
            }
            f.Num = e[5];
            f.Query = (USHORT)(page * 0x100 + e[0]);
            f.Cmd = (USHORT)(page * 0x100 + e[1]);
            f.Ctrl = (USHORT)(page * 0x100 + e[2]);
            f.Data = (USHORT)(page * 0x100 + e[3]);
            f.IrqCount = (UCHAR)(e[4] & 7);
            f.Ver = (UCHAR)((e[4] >> 5) & 3);
            f.IrqPos = (UCHAR)irq;
            irq += f.IrqCount;
            if (f.Num == 0x01) {
                p->F01 = f;
            } else if (f.Num == 0x12 && !f12) {
                p->F2D = f;
                has2D = f12 = TRUE;
            } else if (f.Num == 0x11 && !has2D) {
                p->F2D = f;
                has2D = TRUE;
            } else if (f.Num == 0x30 || f.Num == 0x3A) {
                p->Gpio = f;
                p->GpioIsF3a = (UCHAR)(f.Num == 0x3A);
                p->HasGpio = 1;
            } else if (f.Num == 0x03) {
                p->F03 = f;
                p->HasF03 = 1;
            } else if (f.Num == 0x34 && f.Ver > 1) {
                if (RmiRead(p, f.Data, &b, 1) == SMB_OK && (b & 0x80)) {
                    UsbLog(LOG_ERR, "smbus: %s: in boot loader mode\n", p->Name);
                    return FALSE;
                }
            }
            if (a < end + 6) {
                break;
            }
        }
        empty = (a == start) ? empty + 1 : 0;
    }
    p->IrqRegs = (UCHAR)((irq + 7) / 8);
    if (p->F01.Num != 0x01 || !has2D || p->IrqRegs == 0 || p->IrqRegs > 4) {
        UsbLog(LOG_INFO, "smbus: %s: no F01 / 2D sensor function\n", p->Name);
        return FALSE;
    }
    /* F01: product, then configured, normal (not sleep) operation */
    if (RmiRead(p, p->F01.Query, q, sizeof(q)) == SMB_OK) {
        char prod[11];
        int i;
        for (i = 0; i < 10 && q[11 + i] >= 0x20 && q[11 + i] < 0x7F; i++) prod[i] = (char)q[11 + i];
        prod[i] = 0;
        UsbFormat(p->Info, sizeof(p->Info), "%s %s, RMI4 SMBus version %u", q[0] == 1 ? "Synaptics" : "RMI4", prod,
                  p->SmbVersion);
    }
    if (RmiRead(p, p->F01.Data, &b, 1) < 0) {
        return FALSE;
    }
    if (b & 0x40) {
        UsbLog(LOG_ERR, "smbus: %s: in boot loader mode\n", p->Name);
        return FALSE;
    }
    if (RmiRead(p, p->F01.Ctrl, &b, 1) < 0) {
        return FALSE;
    }
    b = (UCHAR)((b & ~0x03) | 0x80);
    if (RmiWrite(p, p->F01.Ctrl, &b, 1) < 0) {
        return FALSE;
    }
    p->IrqF01 = p->F01.IrqCount ? 1UL << p->F01.IrqPos : 0;
    if (!(f12 ? RmiF12(p) : RmiF11(p))) {
        return FALSE;
    }
    if (p->HasGpio) {
        RmiGpio(p);
    }
    p->F03Due = p->HasF03;
    p->F03Again = 0;
    p->IrqF03 = 0;
    /* interrupt sources on: device status, the 2D data, buttons; the
       pass-through follows when the stick streams */
    p->IrqMask = p->IrqF01 | p->Irq2D | (p->HasGpio ? p->IrqGpio : 0);
    if (!RmiIrqEnable(p)) {
        return FALSE;
    }
    RmiRead(p, (USHORT)(p->F01.Data + 1), mask, p->IrqRegs);     /* clears what is pending */
    UsbLog(LOG_INFO, "smbus: %s: %s, F%u %ux%u, %u objects%s%s%s\n", p->Name, p->Info, p->Is2D, p->MaxX, p->MaxY,
           p->Objects, p->HasGpio ? (p->GpioIsF3a ? ", F3A buttons" : ", F30 buttons") : "",
           p->ClickPad ? " (click pad)" : "", p->HasF03 ? ", trackpoint (F03)" : "");
    return TRUE;
}

/* the data of a finished poll */
static void RmiCommit(SMB_PAD *p)
{
    if ((p->Got & (1 << JOB_2D)) && (!p->HasGpio || (p->Got & (1 << JOB_GPIO)))) {
        if (p->Resync) p->Errors = 0;
        if (!p->StatusOwed) p->Resync = 0;
    }

    if (p->Got & (1 << JOB_GPIO)) {
        UCHAR stick = 0, b = RmiGpioButtons(p->JobBuf[JOB_GPIO], p->GpioCount, p->GpioMap, &stick);
        if (p->ClickPad) {
            p->PadButton = (UCHAR)(b != 0);
            p->Buttons = 0;
        } else {
            p->Buttons = b;
        }
        p->StickButtons = stick;
    }
    if (p->Got & (1 << JOB_F03)) F03Feed(p, p->JobBuf[JOB_F03], p->JobLen[JOB_F03]);
    if (p->Got & (1 << JOB_2D)) {
        if (p->Is2D == 12) {
            RmiF12Decode(p->JobBuf[JOB_2D] + p->Data1Off, (ULONG)(p->JobLen[JOB_2D] - p->Data1Off), p->Objects,
                         p->MaxX, p->MaxY, TRUE, &p->Fr);
        } else {
            RmiF11Decode(p->JobBuf[JOB_2D], p->JobLen[JOB_2D], p->Objects, p->MaxX, p->MaxY, TRUE, &p->Fr);
        }
    }
    if (p->Got & ((1 << JOB_2D) | (1 << JOB_GPIO))) {
        PadFrame(p, &p->Fr, p->PadButton);
    }
    StickOut(p, 0, 0);
    p->Reports++;
}

/* next read of this poll: the address and length of a job */
static BOOLEAN RmiJob(SMB_PAD *p, int Job, USHORT *Addr, UCHAR *Len)
{
    switch (Job) {
    case JOB_2D:
        *Addr = p->F2D.Data;
        *Len = (UCHAR)p->DataLen;
        return TRUE;
    case JOB_GPIO:
        *Addr = p->Gpio.Data;
        *Len = p->GpioRegs;
        return TRUE;
    case JOB_F03:
        *Addr = (USHORT)(p->F03.Data + 2);
        *Len = p->F03Len;
        return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* Elan over SMBus                                                      */
/* ------------------------------------------------------------------ */

static BOOLEAN ElanInit(SMB_PAD *p)
{
    static const UCHAR hello[5] = { 0x55, 0x55, 0x55, 0x55, 0x55 };
    UCHAR v[SMB_BLOCK_MAX], mode[4] = { 0x00, 0x07, 0x00, 0x01 };
    int r = SmbReadBlock(p->H, p->Port, p->Addr, 0xA7, v);
    USHORT prod = 0;
    UCHAR sm = 0, fw = 0;

    if (r != 5 || UsbMemCmp(v, hello, 5) != 0) {
        return FALSE;
    }
    if (SmbWriteByte(p->H, p->Port, p->Addr, 0x20) < 0) {      /* enable the touch pad */
        return FALSE;
    }
    if (SmbReadBlock(p->H, p->Port, p->Addr, 0xA3, v) >= 2) {  /* product id / SM version, IC type */
        prod = GETBE16(v);
        sm = v[0];
    }
    if (SmbReadBlock(p->H, p->Port, p->Addr, 0xA1, v) >= 3) {
        fw = v[2];
    }
    if (SmbWriteBlock(p->H, p->Port, p->Addr, 0x00, mode, 4) < 0) {     /* absolute mode */
        return FALSE;
    }
    if (SmbReadBlock(p->H, p->Port, p->Addr, 0xA0, v) != 3) {
        UsbLog(LOG_INFO, "smbus: %s: no dimensions\n", p->Name);
        return FALSE;
    }
    p->MaxX = ((v[0] & 0x0F) << 8) | v[1];
    p->MaxY = ((v[0] & 0xF0) << 4) | v[2];
    p->ElanClick = (UCHAR)((sm & 0x10) != 0);
    if (p->ElanClick) {
        p->ClickPad = 1;
    }
    UsbFormat(p->Info, sizeof(p->Info), "Elan product %04X, firmware %02X", prod, fw);
    UsbLog(LOG_INFO, "smbus: %s: %s, %ux%u%s\n", p->Name, p->Info, p->MaxX, p->MaxY,
           p->ClickPad ? " (click pad)" : "");
    return TRUE;
}

static void ElanReport(SMB_PAD *p, const UCHAR *B, int Len)
{
    LONG dx = 0, dy = 0;
    UCHAR sb = 0;
    int k = ElanDecode(B, (ULONG)Len, p->MaxX, p->MaxY, &p->Fr, &dx, &dy, &sb);

    if (k == ELAN_REP_TOUCH) {
        if (p->ClickPad) {
            p->PadButton = (UCHAR)(p->Fr.Buttons != 0);
            p->Buttons = 0;
        } else {
            p->Buttons = p->Fr.Buttons;
        }
        PadFrame(p, &p->Fr, p->PadButton);
        StickOut(p, 0, 0);
        p->Reports++;
    } else if (k == ELAN_REP_STICK) {
        p->ElanStick = 1;
        p->StickPs2Buttons = sb;
        StickOut(p, dx, dy);
        p->Reports++;
    }
}

/* ------------------------------------------------------------------ */
/* finding the pads                                                     */
/* ------------------------------------------------------------------ */

static SMB_PAD *Known(SMB_HOST *H, UCHAR Port, UCHAR Addr)
{
    int i;

    for (i = 0; i < SmbTpCount; i++) {
        if (Pads[i]->H == H && Pads[i]->Port == Port && Pads[i]->Addr == Addr) return Pads[i];
    }
    return NULL;
}

static BOOLEAN StartPad(SMB_PAD *p)
{
    BOOLEAN ok;

    if (p->Kind != SMB_PAD_SYNAPTICS) return ElanInit(p);
    p->InSetup = 1;
    ok = RmiInit(p);
    p->InSetup = 0;
    return ok;
}

/* A pad of this kind at Addr on any host and port. Addr is 2Ch or 15h, or what
   the SmbusTouchpad setting names; a pad is looked for only when the PS/2 pad
   said it has this bus and the settings or the machine's ids allow it, and a
   Synaptics pad gets its first write only behind a version byte of 2 or 3, as
   rmi_smbus.c does it. */
static SMB_PAD *Probe(UCHAR Kind, UCHAR Addr, const SMB_PS2_INFO *Info, const SMB_PS2_IO *Ps2Io)
{
    int i, port;

    if (SmbTpCount >= MAX_PAD) {
        return NULL;
    }
    for (i = 0; i < SmbHostCount; i++) {
        SMB_HOST *h = SmbHostGet(i);
        for (port = 0; port < SmbHostPorts(h); port++) {
            SMB_PAD *p;
            if (Known(h, (UCHAR)port, Addr) != NULL) {
                return NULL;
            }
            p = (SMB_PAD *)OsAlloc(sizeof(SMB_PAD));
            if (p == NULL) {
                return NULL;
            }
            p->H = h;
            p->Ps2Io = Ps2Io;
            p->Port = (UCHAR)port;
            p->Addr = Addr;
            p->Kind = Kind;
            if (Info != NULL) {
                p->ClickPad = Info->ClickPad;
                p->StickBtns = Info->StickButtons;
            }
            if (SmbHostPorts(h) > 1) {
                UsbFormat(p->Name, sizeof(p->Name), "%s %02x (port %u)", Kind == SMB_PAD_SYNAPTICS ? "rmi4" : "elan",
                          Addr, port);
            } else {
                UsbFormat(p->Name, sizeof(p->Name), "%s %02x", Kind == SMB_PAD_SYNAPTICS ? "rmi4" : "elan", Addr);
            }
            if (StartPad(p) && Attach(p)) {
#ifdef RDC_NT_STATUS
                SmbStatusDetected(p);
#endif
                Pads[SmbTpCount++] = p;
                UsbLog(LOG_INFO, "smbus: %s on %s: touch pad on SMBus (polled), gestures%s\n", p->Name,
                       SmbHostName(h), p->Stick != NULL && (p->HasF03 || !p->ClickPad) ? ", buttons / trackpoint" : "");
                UsbPollWantMs = 8;
                return p;
            }
            if (p->Mouse != NULL) HidExtRemove(p->Mouse);
            if (p->Stick != NULL) HidExtRemove(p->Stick);
            if (p->Ptp != NULL) OsFree(p->Ptp);
            OsFree(p);
        }
    }
    return NULL;
}

void SmbusInit(void)
{
#ifndef PLAT_SMB_WDM
    ULONG dev, fn;
#endif
    ULONG i;

    if (Inited) {
        return;
    }
    Inited = TRUE;
#ifdef PLAT_SMB_WDM
    IdWaitStarted = OsTimeMs();
#endif
    Mode = GetMode();
    DirectOverride = OsGetConfig("SmbusTouchpad", 0);
    if (Mode == 0) {
        return;
    }
#ifndef PLAT_SMB_WDM
    ReadSmbOwned();
    if (SmbOwnedCount == 0xFFFFFFFFUL) {
        for (dev = 0; dev < 32; dev++) {
            for (fn = 0; fn < 8; fn++) {
                ULONG id = OsPciRead(0, (UCHAR)dev, (UCHAR)fn, 0, 4);
                if (id == 0xFFFFFFFF || id == 0) {
                    if (fn == 0) break;
                    continue;
                }
                SmbHostProbe(0, (UCHAR)dev, (UCHAR)fn, id, OsPciRead(0, (UCHAR)dev, (UCHAR)fn, 8, 4) >> 8);
                if (fn == 0 && !(OsPciRead(0, (UCHAR)dev, 0, 0x0E, 1) & 0x80)) break;
            }
        }
        return;
    }
#endif
    for (i = 0; i < SMB_OWNED_MAX && i < SmbOwnedCount; i++) {
        ULONG key = SmbOwnedList[i], prev, id;
        UCHAR bus, device, function;

        /* The low 16 bits are the packed BDF. Reject higher bits
           before truncating the bus to a byte. */
        if (key & ~0xFFFFUL) continue;
        for (prev = 0; prev < i && SmbOwnedList[prev] != key; prev++) {}
        if (prev != i) continue;
        bus = (UCHAR)(key >> 8);
        device = (UCHAR)((key >> 3) & 31);
        function = (UCHAR)(key & 7);
#ifdef PLAT_SMB_WDM
        id = WdmSmbIdentity(key);
        if (id != 0 && id != 0xFFFFFFFFUL)
            SmbHostProbe(bus, device, function, id, 0);
#else
        id = OsPciRead(bus, device, function, 0, 4);
        if (id != 0 && id != 0xFFFFFFFFUL)
            SmbHostProbe(bus, device, function, id, OsPciRead(bus, device, function, 8, 4) >> 8);
#endif
    }
}

static BOOLEAN PreparePs2Pad(UCHAR Kind, const SMB_PS2_IO *Io)
{
    if (Io != NULL && Kind == SMB_PAD_SYNAPTICS) {
        if (!Io->Send(Io->Ctx, 0xF5)) {
            UsbLog(LOG_ERR, "smbus: Synaptics PS/2 reporting disable failed\n");
            return FALSE;
        }
        OsSleepMs(30);                                  /* reset_delay_ms of synaptics.c */
    }
    return TRUE;
}

BOOLEAN SmbusTouchpadTakeOver(const SMB_PS2_IO *Io)
{
    SMB_PS2_INFO info;
    ULONG ov;
    BOOLEAN use = FALSE;
    UCHAR addr;
    const char *why = "";

    SmbusInit();
    Ps2Seen = TRUE;
    Ps2Taken = FALSE;
#ifdef RDC_NT_STATUS
    RefusedGeneration = 0;
#endif
    if (Mode == 0 || SmbHostCount == 0) {
        return FALSE;
    }
    SmbPs2Identify(Io, &info);
    if (info.Kind == SMB_PAD_SYNAPTICS) {
        UsbLog(LOG_INFO, "smbus: PS/2: Synaptics pad, identity %06x, capabilities %06x, ext %06x 0c %06x 10 %06x, "
               "board %u%s\n", info.Identity, info.Caps, info.ExtCap, info.ExtCap0c, info.ExtCap10, info.BoardId,
               info.SmbusCapable ? ", InterTouch (SMBus)" : "");
    } else if (info.Kind == SMB_PAD_ELAN) {
        UsbLog(LOG_INFO, "smbus: PS/2: Elan pad, firmware %06x, hardware %u, bus %u%s\n", info.FwVersion,
               info.HwVersion, info.Bus, info.SmbusCapable ? ", SMBus" : "");
    } else {
        UsbLog(LOG_INFO, "smbus: PS/2: not a Synaptics or Elan pad, stays a PS/2 mouse\n");
        return FALSE;
    }
    if (!info.SmbusCapable) {
        return FALSE;
    }
    if (info.Kind == SMB_PAD_SYNAPTICS) {
        if (AcpiForcePad()) {
            why = "a ForcePad (not supported)";
        } else if (Mode == 2) {
            use = TRUE;
        } else if (!AcpiWhitelisted()) {
            why = "its id is not on Linux's InterTouch list (Smbus=2 tries every pad)";
        } else if (info.BoardId == 2722 && AcpiHasId("LEN0036")) {
            why = "a T440p board revision that does not work on SMBus";
        } else {
            use = TRUE;
        }
    } else {
        use = (BOOLEAN)(Mode == 2 || info.NewIcHostNotify);
        if (!use) why = "an older IC (Smbus=2 tries it)";
    }
    if (!use) {
#ifdef RDC_NT_STATUS
        if (++PadGeneration == 0) ++PadGeneration;
        RefusedGeneration = PadGeneration;
#endif
        UsbLog(LOG_INFO, "smbus: PS/2: pad stays on PS/2: %s\n", why);
        return FALSE;
    }
    /* the PS/2 side stays disabled: Synaptics with F5, Elan as the reset left it */
    if (!PreparePs2Pad(info.Kind, Io)) {
        /* A lost F5 reply can leave reporting disabled. */
        if (!Io->Send(Io->Ctx, 0xF4))
            UsbLog(LOG_ERR, "smbus: could not restore Synaptics PS/2 reporting\n");
        return FALSE;
    }
    ov = OsGetConfig("SmbusTouchpad", 0);
    addr = info.Kind == SMB_PAD_SYNAPTICS ? (UCHAR)(ov & 0xFF) : (UCHAR)((ov >> 8) & 0xFF);
    if (addr == 0) {
        addr = info.Kind == SMB_PAD_SYNAPTICS ? RMI_ADDR : ELAN_ADDR;
    }
    if (Probe(info.Kind, addr, &info, Io) != NULL) {
        Ps2Taken = TRUE;
        return TRUE;
    }
    UsbLog(LOG_INFO, "smbus: PS/2: the SMBus side of the pad does not answer at %02x, stays on PS/2\n", addr);
    return FALSE;
}

#ifdef PLAT_SMB_WDM
static BOOLEAN AcpiIdsDecide(void)
{
    int i;

    for (i = 0; i < NAcpiIds; i++) {
        const char *id = AcpiIds[i];

        if (SmbPnpWhitelisted(id) || SmbPnpForcePad(id) ||
            (Mode == 2 && !PadIdIsPs2(id))) return TRUE;
    }
    return FALSE;
}
#endif

/* without the PS/2 identification: addresses from the registry, or pads that
   already answer on SMBus */
static void DirectProbe(void)
{
    ULONG ov = DirectOverride;

#ifdef PLAT_SMB_WDM
    if (ov == 0 && Mode != 0 && SmbHostCount != 0) {
        ReadAcpiIds();
        if (!AcpiIdsDecide() && OsTimeMs() - IdWaitStarted < 10000) {
            WdmSmbRefreshIds();
            return;
        }
        if (Mode == 1 && NAcpiIds == 0)
            UsbLog(LOG_INFO,
                   "smb: no PnP ids of a PS/2 mouse; a Synaptics pad stays on PS/2 (Smbus 2 tries it)\n");
    }
#endif
    DirectDone = TRUE;
    if (Mode == 0 || SmbHostCount == 0) {
        return;
    }
    if (ov != 0) {
        if (Ps2Seen && !Ps2Taken) {
            UsbLog(LOG_INFO, "smbus: override held: the pad stays on PS/2\n");
            return;
        }
        if (ov & 0xFF) Probe(SMB_PAD_SYNAPTICS, (UCHAR)(ov & 0xFF), NULL, NULL);
        if ((ov >> 8) & 0xFF) Probe(SMB_PAD_ELAN, (UCHAR)((ov >> 8) & 0xFF), NULL, NULL);
        return;
    }
    if (Ps2Seen) {
        return;                                         /* the PS/2 driver has decided */
    }
    if (!AcpiForcePad() && (Mode == 2 || AcpiWhitelisted())) {
        Probe(SMB_PAD_SYNAPTICS, RMI_ADDR, NULL, NULL);
    }
    if (Mode == 2) {
        Probe(SMB_PAD_ELAN, ELAN_ADDR, NULL, NULL);
    }
}

/* ------------------------------------------------------------------ */
/* polling                                                              */
/* ------------------------------------------------------------------ */

static BOOLEAN CanReturnOnFailure(const SMB_PAD *p)
{
    return (BOOLEAN)(ReturnFailedPad && p->Ps2Io != NULL);
}

static void QueueGiveBack(SMB_PAD *p)
{
    p->RestartPending = TRUE;
    p->GiveBackPending = TRUE;
    p->GiveBackFailedAt = OsTimeMs() - 2000; /* first attempt on the next pass */
}

/* A pad that does not answer holds nothing down. */
static void ReleaseInput(SMB_PAD *p)
{
    p->Fr.N = 0;
    p->PadButton = p->Buttons = p->StickButtons = p->StickPs2Buttons = 0;
    p->Scroll.Held = 0;                 /* and gives no middle click */
    PadFrame(p, &p->Fr, 0);
    StickOut(p, 0, 0);
    p->StickSeen = 0;
}

/* The interrupt status is not known, and a read may have cleared what it did not
   tell: a reset, a release, the stick's bytes. What they are read from does not
   change by reading. */
static void StatusLost(SMB_PAD *p)
{
    if (p->Kind != SMB_PAD_SYNAPTICS) return;
    p->Resync = 1;
    if (RmiF03Streaming(&p->F03Port)) p->F03Owed = 1;
}

/* A pad that says after each of so many set-ups that it was reset is served as it is. */
#define PAD_RESETS  3

static void Failed(SMB_PAD *p, int r)
{
    /* the polled data block; a mapping entry has logged itself */
    if (p->Errors == 0 && p->Kind == SMB_PAD_SYNAPTICS && !p->MapFailed) RmiFailed(p, FALSE, p->LastRead, "data block", r);
    /* every one, not only the first: the question waits for a bus that works */
    if (p->Kind == SMB_PAD_SYNAPTICS) RmiF03Hush(&p->F03Port);
    p->Errors++;
    p->Step = 0;
    if (p->Errors > 50) {
        ReleaseInput(p);
        if (CanReturnOnFailure(p)) {
            UsbLog(LOG_ERR, "smbus: %s does not answer (%d), returning to PS/2\n", p->Name, r);
            QueueGiveBack(p);
            return;
        }
        UsbLog(LOG_ERR, "smbus: %s does not answer (%d), retrying in 2 s\n", p->Name, r);
        p->RetryAt = OsTimeMs() + 2000;
        p->Errors = 0;
    }
}

/* One job's read failed: its data stays owed and the jobs behind it still go, for
   the interrupts that told of them are used up. TRUE when the pad is given up on. */
static BOOLEAN JobFailed(SMB_PAD *p, int r)
{
    if (p->Job == JOB_F03) {
        /* The failed read may have taken bytes: the packet goes and the stick is
           asked for its buttons (smbf03.c, SmbF03Lost, on 9x). It says nothing of
           the pad, whose reads count for themselves. */
        if (!p->F03Owed && !p->MapFailed) RmiFailed(p, FALSE, p->LastRead, "data block", r);
        F03Lost(p);
        p->F03Owed = 1;
        return FALSE;
    }
    p->Resync = 1;
    Failed(p, r);
    return (BOOLEAN)(p->Errors == 0 || p->Errors > 50);
}

/* starts the async read of the next RMI job of this poll; FALSE when none is left */
static BOOLEAN RmiNext(SMB_PAD *p)
{
    while (p->Job < JOBS) {
        USHORT addr;
        UCHAR len, code;
        int r;
        if (!(p->Pending & (1 << p->Job)) || !RmiJob(p, p->Job, &addr, &len) || len == 0) {
            p->Job++;
            continue;
        }
        r = RmiCode(p, addr, len, TRUE, &code);
        if (r == SMB_OK) r = SmbStartReadBlock(p->H, p->Port, p->Addr, code);
        if (r == SMB_OK) {
            p->Step = 2;
            return TRUE;
        }
        if (r == SMB_BUSY) {
            p->Step = 3;                                /* again on the next pass */
            return TRUE;
        }
        if (JobFailed(p, r)) return TRUE;
        p->Job++;
    }
    return FALSE;
}

/* One byte to a stick that has been silent since bytes of it were lost, behind a poll that
   went through whole (record 0027, section 10.1). */
static void AskStick(SMB_PAD *p)
{
    if (!RmiF03Ask(&p->F03Port)) return;
    UsbMemSet(&p->Pkt, 0, sizeof(p->Pkt));      /* a half packet this old has lost its rest */
    {
        UCHAR ask = RMIF03_ASK_BYTE;
        if (RmiWrite(p, p->F03.Data, &ask, 1) == SMB_BUSY) RmiF03Unasked(&p->F03Port);
    }
    if (p->F03Port.Missed == RMIF03_ASK_TRIES)
        UsbLog(LOG_INFO, "smbus: %s: F03 stick asked %u times without an answer\n", p->Name,
               (unsigned)RMIF03_ASK_TRIES);
}

static void Service(SMB_PAD *p, ULONG Now, ULONG *Want)
{
    int r;

    if (p->Ptp != NULL && p->Mouse != NULL) {
        PtpTick(p->Ptp, p->Mouse);
    }
    if (p->StickKept) {
        if (!p->F03Port.Doubt) p->StickKept = 0;
        else if (!RmiF03Keep(&p->F03Port)) StickLetGo(p);
    }
    if (p->RetryAt != 0) {
        if ((LONG)(Now - p->RetryAt) < 0 || !SmbHostIdle(p->H)) {
            return;
        }
        p->RetryAt = 0;
        if (!StartPad(p)) {
            ReleaseInput(p);
            if (CanReturnOnFailure(p)) QueueGiveBack(p);
            else p->RetryAt = Now + 2000;
            return;
        }
#ifdef RDC_NT_STATUS
        SmbStatusDetected(p);
#endif
        /* a button let go meanwhile raises no interrupt */
        if (p->Kind == SMB_PAD_SYNAPTICS) p->Resync = 1;
        if (p->Kind == SMB_PAD_SYNAPTICS) {
            /* the old stream is over, whether or not the stick comes back */
            F03Lost(p);
            StickLetGo(p);
            if (!p->HasGpio) ReleaseInput(p);
        }
        UsbLog(LOG_INFO, "smbus: %s set up again\n", p->Name);
    }
    /* With no transfer in flight the worker opens F03 or, step 5, when the
       stick answered AA 00 (it was reset), replays the whole set-up. */
    if (p->Step == 0 && p->HasF03 && SmbHostIdle(p->H)) {
        if (p->F03Due || (p->F03Again && p->Errors == 0 && Now - p->F03At >= RMIF03_AGAIN_MS)) RmiF03(p);
        else if (RmiF03ReplayPending(&p->F03Port)) {
            p->F03Waited = 0;
            RmiF03Setup(p, "after its reset");
            F03Feed(p, NULL, 0);
            if (!RmiF03Streaming(&p->F03Port)) RmiF03Failed(p);
        }
        if (p->RetryAt != 0) return;
    }
    switch (p->Step) {
    case 0:
        if ((LONG)(Now - p->NextPoll) < 0 || !SmbHostIdle(p->H)) {
            return;
        }
        p->NextPoll = Now + ((Now - p->LastActive < 1000) ? 8 : 30);
        if (p->Kind == SMB_PAD_ELAN) {
            r = SmbStartReadBlock(p->H, p->Port, p->Addr, 0xA8);
        } else {
            UCHAR code;
            r = RmiCode(p, (USHORT)(p->F01.Data + 1), p->IrqRegs, TRUE, &code);
            if (r == SMB_OK) r = SmbStartReadBlock(p->H, p->Port, p->Addr, code);
        }
        if (r == SMB_BUSY) {
            p->NextPoll = Now;
            *Want = 2;
            return;
        }
        if (r != SMB_OK) {
            StatusLost(p);
            Failed(p, r);
            return;
        }
        p->Step = 1;
        *Want = 2;
        return;
    case 1:                                             /* Elan report / RMI interrupt status */
        r = SmbCollect(p->H, p->Buf);
        if (r == SMB_PENDING) {
            *Want = 2;
            return;
        }
        if (r < 0 || (p->Kind == SMB_PAD_SYNAPTICS && r < p->IrqRegs)) {
            StatusLost(p);
            Failed(p, r < 0 ? r : SMB_ERR);
            return;
        }
        /* While the data is owed behind the F03 set-up, only reading it clears
           the count: the status read alone succeeding must not keep a failing
           read behind it from being noticed. */
        if (!p->Resync) p->Errors = 0;
        if (p->Kind == SMB_PAD_SYNAPTICS) {
            if (Now - p->LastStatus >= RMIF03_STALL_MS) RmiF03Stalled(&p->F03Port);
            p->LastStatus = Now;
        }
        p->Step = 0;
        if (p->Kind == SMB_PAD_ELAN) {
            ElanReport(p, p->Buf, r);
            return;
        }
        {
            ULONG bits = 0;
            int i;
            for (i = 0; i < r && i < 4; i++) bits |= (ULONG)p->Buf[i] << (8 * i);
            bits &= p->IrqMask;
            /* the F03 set-up's status reads, or a failed one, took whatever was
               pending, a reset among it, until the data has been read */
            if (p->Resync) bits |= p->IrqF01 | p->Irq2D | (p->HasGpio ? p->IrqGpio : 0);
            /* a stick read that failed, or a stick that may have reset itself */
            if (p->F03Owed || RmiF03Doubt(&p->F03Port)) bits |= p->IrqF03;
            if (bits & p->IrqF01) {
                /* device status: a reset of the pad makes it unconfigured - set it up again */
                int st = RmiRead1(p, p->F01.Data);
                /* A reset may be what is pending: the data is read as ever, and
                   the status again at the next poll. */
                p->StatusOwed = (UCHAR)(st < 0);
                if (st < 0) {
                    p->Levels = 0;              /* asks nothing until it has been read */
                    p->Resync = 1;
                    bits |= p->Irq2D | (p->HasGpio ? p->IrqGpio : 0);
                } else if (!(st & 0x80)) {
                    p->Resets = p->Levels = 0;
                } else if (p->Resets < PAD_RESETS) {
                    p->Resets++;
                    UsbLog(LOG_INFO, "smbus: %s was reset\n", p->Name);
                    p->RetryAt = Now;
                    return;
                } else {
                    /* served as it is: its interrupts may be off, so the levels are read
                       each time */
                    p->StatusOwed = p->Resync = p->Levels = 1;
                    bits |= p->Irq2D | (p->HasGpio ? p->IrqGpio : 0) | p->IrqF03;
                }
            }
            if (!(bits & p->IrqF01)) p->StatusOwed = 0;
            if (!(bits & p->IrqF03)) RmiF03Empty(&p->F03Port);
            p->IrqBits = bits;
            p->Pending = (UCHAR)(((bits & p->Irq2D) ? 1 << JOB_2D : 0) |
                                 ((p->HasGpio && (bits & p->IrqGpio)) ? 1 << JOB_GPIO : 0) |
                                 (((bits & p->IrqF03) && RmiF03Streaming(&p->F03Port)) ? 1 << JOB_F03 : 0));
            p->Got = 0;
            p->Job = 0;
            if (p->Pending == 0) {
                return;
            }
            if (RmiNext(p)) {
                *Want = 2;
            }
        }
        return;
    case 2:                                             /* RMI job data */
        r = SmbCollect(p->H, p->JobBuf[p->Job]);
        if (r == SMB_PENDING) {
            *Want = 2;
            return;
        }
        {
            /* a short block is a failed read too: nothing of it is decoded */
            int want = p->Job == JOB_2D ? (p->DataLen < SMB_BLOCK_MAX ? (int)p->DataLen : SMB_BLOCK_MAX) :
                       p->Job == JOB_GPIO ? p->GpioRegs : 0;
            if (r < 0 || r < want) {
                if (JobFailed(p, r < 0 ? r : SMB_ERR)) return;
            } else {
                p->JobLen[p->Job] = (UCHAR)r;
                p->Got |= (UCHAR)(1 << p->Job);
                if (p->Job == JOB_F03) {
                    p->F03Owed = (UCHAR)(r < (int)p->F03Len);
                    if (OsTimeMs() - p->LastStatus >= RMIF03_STALL_MS) RmiF03Stalled(&p->F03Port);
                }
            }
        }
        p->Job++;
        /* fall through */
    case 3:
        p->Step = 0;
        if (!SmbHostIdle(p->H)) {
            p->Step = 3;
            *Want = 2;
            return;
        }
        if (RmiNext(p)) {
            *Want = 2;
            return;
        }
        if (p->Got) RmiCommit(p);
        if ((!p->Resync || p->Levels) && !p->F03Owed && p->Errors == 0) AskStick(p);
        return;
    }
}

static void RestartPads(SMB_HOST *Host);

void SmbusService(void)
{
    ULONG now = OsTimeMs(), want = 0;
    int i;

    if (!Inited) {
        return;
    }
    for (i = 0; i < SmbHostCount; i++) {
        SmbHostService(SmbHostGet(i));
    }
    RestartPads(NULL);
    if (!DirectDone && (DirectOverride != 0 ? (!SplitPs2Seen || SplitPs2Resolved) :
                        (!DirectProbeHeld && !SplitPs2Seen))) {
        DirectProbe();
    }
    for (i = 0; i < SmbTpCount; i++) {
        if (!Pads[i]->Dead && !Pads[i]->RestartPending) {
            Service(Pads[i], now, &want);
        }
    }
    if (SmbTpCount != 0) {
        ULONG w = want ? want : 8;
        if (UsbPollWantMs == 0 || UsbPollWantMs > w) {
            UsbPollWantMs = w;
        }
    }
}

void SmbusShutdown(void)
{
    int i;

    for (i = 0; i < SmbTpCount; i++) {
        SMB_PAD *p = Pads[i];
        UCHAR tmp[SMB_BLOCK_MAX];
        if (!SmbHostIdle(p->H)) {
            while (SmbCollect(p->H, tmp) == SMB_PENDING) {
                OsStallUs(100);
            }
        }
        if (p->Mouse) HidExtRemove(p->Mouse);
        if (p->Stick) HidExtRemove(p->Stick);
        p->Mouse = p->Stick = NULL;
        p->Dead = 1;
    }
}

/* ------------------------------------------------------------------ */
/* system sleep (record 0002, section 5): the worker is paused          */
/* ------------------------------------------------------------------ */

/* Drain transfers and release input while the affected controller is in D0. */
static void SuspendHosts(SMB_HOST *Host)
{
    int i;

    for (i = 0; i < SmbHostCount; i++) {
        SMB_HOST *h = SmbHostGet(i);
        UCHAR tmp[SMB_BLOCK_MAX];

        if ((Host == NULL || h == Host) && !SmbHostIdle(h)) {
            while (SmbCollect(h, tmp) == SMB_PENDING) {
                OsStallUs(100);
            }
        }
        if (Host == NULL || h == Host) SmbHostSettle(h);
    }
    for (i = 0; i < SmbTpCount; i++) {
        SMB_PAD *p = Pads[i];

        if (Host != NULL && p->H != Host) continue;
        if (p->Mouse) HidExtRemove(p->Mouse);
        if (p->Stick) HidExtRemove(p->Stick);
        p->Mouse = p->Stick = NULL;
    }
}

void SmbusSuspend(void)
{
    SuspendHosts(NULL);
}

#ifdef PLAT_SMB_WDM
void SmbusSuspendHost(SMB_HOST *Host)
{
    SuspendHosts(Host);
}

/* Surprise removal can make registers inaccessible before the IRP arrives. */
void SmbusAbandon(SMB_HOST *Host)
{
    int i, kept = 0;

    for (i = 0; i < SmbTpCount; i++) {
        SMB_PAD *p = Pads[i];

        if (Host != NULL && p->H != Host) {
            Pads[kept++] = p;
            continue;
        }
        HidExtRemove(p->Mouse);
        HidExtRemove(p->Stick);
        OsFree(p->Ptp);
        OsFree(p);
    }
    SmbTpCount = kept;
    SmbHostFree(Host);
}
#endif

static void ClearInputHistory(SMB_PAD *p)
{
    p->PadButton = 0;
    p->Buttons = 0;
    p->StickButtons = 0;
    p->StickReported = 0;
    p->LastPadButton = 0;
    p->StickPs2Buttons = 0;
    p->StickSeen = p->StickHeld = 0;
    p->Scroll.Held = 0;
    p->PrevIds = 0;
    p->NextPoll = p->LastActive = 0;
    UsbMemSet(p->LastX, 0, sizeof(p->LastX));
    UsbMemSet(p->LastY, 0, sizeof(p->LastY));
    UsbMemSet(&p->Fr, 0, sizeof(p->Fr));
    UsbMemSet(&p->Pkt, 0, sizeof(p->Pkt));
}

/* TRUE keeps the pad, either live or awaiting another recovery attempt. */
static BOOLEAN RestartPad(SMB_PAD *p)
{
    p->Dead = 1;
    if (!p->GiveBackPending && !SmbHostReady(p->H)) {
        if (!CanReturnOnFailure(p)) {
#ifdef RDC_WDM_PINCH
            if (p->Ptp != NULL) PtpReleaseCtrl(p->Ptp);
#endif
            return TRUE;
        }
        QueueGiveBack(p);
    }
    if (!p->GiveBackPending) {
        if (!p->RestartPrepared) p->RestartPrepared = PreparePs2Pad(p->Kind, p->Ps2Io);
        if (p->RestartPrepared && StartPad(p) && Attach(p)) {
            p->Dead = 0;
            p->RestartPending = FALSE;
#ifdef RDC_NT_STATUS
            SmbStatusDetected(p);
#endif
            return TRUE;
        }
#ifdef RDC_WDM_PINCH
        if (p->Ptp != NULL) PtpReleaseCtrl(p->Ptp);
#endif
        /* Attach can add the stick before mouse allocation fails. */
        if (p->Mouse != NULL) HidExtRemove(p->Mouse);
        if (p->Stick != NULL) HidExtRemove(p->Stick);
        p->Mouse = p->Stick = NULL;
        if (p->Ptp != NULL) OsFree(p->Ptp);
        p->Ptp = NULL;
        ClearInputHistory(p);
        if (!SmbHostReady(p->H) && !CanReturnOnFailure(p)) return TRUE;
    } else if (OsTimeMs() - p->GiveBackFailedAt < 2000) {
        return TRUE;
    }

    if (p->GiveBackPending) {
#ifdef RDC_WDM_PINCH
        if (p->Ptp != NULL) PtpReleaseCtrl(p->Ptp);
#endif
        if (p->Mouse != NULL) HidExtRemove(p->Mouse);
        if (p->Stick != NULL) HidExtRemove(p->Stick);
        if (p->Ptp != NULL) OsFree(p->Ptp);
        p->Mouse = p->Stick = NULL;
        p->Ptp = NULL;
    }
    if (p->Ps2Io != NULL && (Ps2GiveBack != NULL || !p->RestartPrepared)) {
        BOOLEAN returned = Ps2GiveBack != NULL ? Ps2GiveBack() :
                           p->Ps2Io->Send(p->Ps2Io->Ctx, 0xF4);
        if (!returned) {
            if (!p->GiveBackPending) UsbLog(LOG_ERR, "smbus: %s could not resume or return to PS/2\n", p->Name);
            p->GiveBackPending = TRUE;
            p->GiveBackFailedAt = OsTimeMs();
            return TRUE;
        }
        UsbLog(LOG_INFO, "smbus: %s returned to PS/2 after wake\n", p->Name);
    } else {
        UsbLog(LOG_ERR, "smbus: %s could not resume, removed\n", p->Name);
    }
    return FALSE;
}

static void RestartPads(SMB_HOST *Host)
{
    int i, kept = 0;

    for (i = 0; i < SmbTpCount; i++) {
        SMB_PAD *p = Pads[i];
        if ((Host != NULL && p->H != Host) || !p->RestartPending || RestartPad(p)) {
            Pads[kept++] = p;
        } else {
            OsFree(p);
        }
    }
    SmbTpCount = kept;
}

/* Set the hosts up again and restart the pads when their hosts are usable. */
/* PASSIVE_LEVEL with the worker paused. No locks on entry. Host restore
   takes the PCI fallback lock per access. SMBus transfers take hardware
   semaphores. PS/2 hand-back runs separately and may nest IntLock inside
   DpcLock. Input cleanup and logging take the host locks separately. */
static void ResumeHosts(SMB_HOST *Host)
{
    int i;

    for (i = 0; i < SmbHostCount; i++) {
        SMB_HOST *h = SmbHostGet(i);
        if (Host == NULL || h == Host) SmbHostStart(h);
    }
    for (i = 0; i < SmbTpCount; i++) {
        SMB_PAD *p = Pads[i];
        if (Host != NULL && p->H != Host) continue;
        p->Step = 0;
        p->Job = 0;
        p->Pending = 0;
        p->Got = 0;
        p->RetryAt = 0;
        p->Errors = 0;
        ClearInputHistory(p);
        /* Attach resets the existing engine after releasing its Ctrl. */
        p->Mouse = p->Stick = NULL;
        p->Dead = 1;
        p->RestartPending = TRUE;
        p->RestartPrepared = p->GiveBackPending = FALSE;
    }
    RestartPads(Host);
}

void SmbusResume(void)
{
    ResumeHosts(NULL);
}

#ifdef PLAT_SMB_WDM
void SmbusResumeHost(SMB_HOST *Host)
{
    ResumeHosts(Host);
}
#endif

/* harness / diagnostics: one line per host and pad */
int SmbusDescribe(int Index, char *Buf, int Size)
{
    if (Index < SmbHostCount) {
        int n = UsbFormat(Buf, Size, "SMBHOST %d %s ", Index, SmbHostName(SmbHostGet(Index)));
        return n + SmbHostDescribe(SmbHostGet(Index), Buf + n, Size - n);
    }
    Index -= SmbHostCount;
    if (Index < SmbTpCount) {
        SMB_PAD *p = Pads[Index];
        return UsbFormat(Buf, Size, "SMBPAD %d %s kind=%s addr=%02x port=%u max=%ux%u objects=%u f2d=%u gpio=%u f03=%u "
                         "click=%u reports=%u frames=%u", Index, p->Name, p->Kind == SMB_PAD_SYNAPTICS ? "rmi4" : "elan",
                         p->Addr, p->Port, p->MaxX, p->MaxY, p->Objects, p->Is2D, p->HasGpio, p->HasF03, p->ClickPad,
                         p->Reports, p->Frames);
    }
    return 0;
}

/* user mode listing (usbtree): Kind 1 controller, 2 device, like I2cHidInfo */
BOOLEAN SmbusInfo(int Index, UCHAR *Kind, char *Name, int NameSize, char *Detail, int DetailSize)
{
    if (Index < SmbHostCount) {
        SMB_HOST *h = SmbHostGet(Index);
        char d[96];
        SmbHostDescribe(h, d, sizeof(d));
        *Kind = 1;
        UsbFormat(Name, NameSize, "%s", SmbHostName(h));
        UsbFormat(Detail, DetailSize, "SMBus host controller (polled)\n%s", d);
        return TRUE;
    }
    Index -= SmbHostCount;
    if (Index < SmbTpCount) {
        SMB_PAD *p = Pads[Index];
        *Kind = 2;
        UsbFormat(Name, NameSize, "%s touch pad on SMBus", p->Kind == SMB_PAD_SYNAPTICS ? "Synaptics" : "Elan");
        UsbFormat(Detail, DetailSize, "%s\nAddress %02X, port %u on %s, %ux%u, %u reports%s", p->Info, p->Addr, p->Port,
                  SmbHostName(p->H), p->MaxX, p->MaxY, p->Reports, p->Dead ? ", stopped" : "");
        return TRUE;
    }
    return FALSE;
}
