/*
 * i2chid.c - HID over I2C protocol and input delivery, adapted from WINUSB 1.4.
 */
#include "usbinput.h"
#include "ptp.h"
#include "i2chid.h"
#include "hidkeyboard.h"
#include "i2cquirk.h"
#include "telan.h"
#ifdef RDC_NT_STATUS
#include "rdchstat.h"
#include "rdchlive.h"
#include "hidlive.h"
#endif
#ifdef RDC_NT_CAL
#include "calnt.h"
#include "rdchbind.h"
#endif

/* HID over I2C */
#define OP_RESET            0x01
#define KBD_RELEASE_ERRORS  8
#define OP_SET_POWER        0x08
#define PWR_ON              0x00
#define PWR_SLEEP           0x01
#define MAX_HID             8
#define MAX_READ            512
#define MAX_FEATURE         70
#define RESET_TIMEOUT_MS    1000
#define TOUCH_MODE_ATTEMPTS 8
#define TOUCH_MODE_BUDGET_MS 2000
#define TOUCH_MODE_GRACE_MS  200
#define PRESENCE_TIMEOUT_MS 300
#define PRESENCE_RETRY_MS   5
typedef struct _I2C_HID {
    I2C_TARGET *Target;
#ifdef PLAT_HIDI_WDM
    void       *Context;
    BOOLEAN     Suspended;
#endif
    BOOLEAN     Stopping;       /* the device goes: it is put to sleep also with the quirk */
    int         Controller;
    BOOLEAN     ResumePending;
#ifdef RDC_NT_STATUS
    ULONG       StatusId, StatusGeneration;
    ULONG       StatusPacketEpoch, StatusPacketLen;
    UCHAR       StatusPacket[MAX_READ];
    UCHAR       DescriptorTouchKinds, StatusTouchKinds;
    BOOLEAN     StatusPad, StatusFault;
    UCHAR       TouchManualOff;
#endif
#ifdef RDC_NT_CAL
    ULONG       CalGeneration;  /* the status generation calibration runs for */
    ULONG       PathAt;         /* the next identity query */
    int         PathLength;
    UCHAR       PathDone, PathTries;
    char        ControllerPath[129];
#endif
    char        ControllerName[40];
    UCHAR       Addr;
    UCHAR       Fast;
    USHORT      DescReg;
    USHORT      RdLen, RdReg, InReg, MaxIn, OutReg, MaxOut, CmdReg, DataReg, Vid, Pid, Ver;
    ULONG       Quirks;             /* I2CQ_* by Vid and Pid; 0 for a device without a row */
    void       *Mouse;
    void       *Kbd;
    HID_MOUSE_LAYOUT ML;
    HID_MOUSE_LAYOUT ML2;               /* a second digitizer (pen + touch screen) */
    UCHAR       HasMouse2;
    HID_KBD_LAYOUT   KL;
    ULONG            ShortKeyboardReports;
    UCHAR       HasMouse, HasKbd;
    BOOLEAN     ResetPending;
    ULONG       ResetStarted;
    UCHAR       TouchOn;
    UCHAR       TouchModeAttempts;
    ULONG       TouchModeResentAt;
    UCHAR       TouchModeResent;    /* a mouse collection report arrived in touch mode: the mode was sent again once */
    ULONG       TouchModeUntil;     /* time budget (ms) while the bus cannot take the mode write */
    UCHAR       TouchModeId;
    ULONG       TouchModeLen;
    UCHAR       TouchMode[MAX_FEATURE];
    UCHAR       PtpOn;              /* multi-touch mode: gestures (ptp.c) */
    PTP_STATE  *Ptp;
    UCHAR       Repeats;            /* the device answers polls with its last report again */
    USHORT      ReadLen;
    ULONG       NextPoll;
    ULONG       LastActive;
    ULONG       Errors;
    BOOLEAN     Signalled;      /* the read under way follows an asserted interrupt */
    ULONG       Reports;
    ULONG       RetryAt;
    ULONG       LastLen;
    ULONG       SameCount;
    UCHAR       Last[64];
    UCHAR       Buf[MAX_READ];
    char        Name[48];
    /* a protocol node (record 0031, sections 7 and 8): Family is I2C_FAMILY_*, else 0 */
    UCHAR       Family, HasReset, Powered;    /* Powered: _PS0 done and no _PS3 since */
    UCHAR       Started;                      /* the panel was identified since its power-on */
    struct te_state *Te;
    USHORT      FwVersion;
} I2C_HID;

int I2cHidCount = 0;
ULONG UsbPollWantMs = 0;
static I2C_HID *Hids[MAX_HID];
static int NHid;

#ifdef RDC_NT_STATUS
static ULONG HidGeneration;

#ifdef PLAT_HIDI_WDM
BOOLEAN WdmHidPadRouted(void *Context);
#endif

static UCHAR StatusLayoutKind(const HID_MOUSE_LAYOUT *Layout)
{
    if (Layout->Kind != HID_PTR_DIGITIZER) return 0;
    return 1 << (Layout->App == 0x000D0004 ? RDCH_ST_KIND_SCREEN : RDCH_ST_KIND_PEN);
}

static UCHAR StatusFallbackKinds(const I2C_HID *Hid)
{
    return (Hid->HasMouse ? StatusLayoutKind(&Hid->ML) : 0) |
           (Hid->HasMouse2 ? StatusLayoutKind(&Hid->ML2) : 0);
}

static void HidStatusAdvance(I2C_HID *Hid)
{
    if (++HidGeneration == 0) ++HidGeneration;
    Hid->StatusGeneration = HidGeneration;
}

static void HidStatusDetected(I2C_HID *Hid)
{
    ULONG used = 0;
    int i;

    Hid->StatusFault = FALSE;
    Hid->StatusPad = (BOOLEAN)(Hid->PtpOn ||
                               (Hid->HasMouse && Hid->ML.Kind == HID_PTR_TOUCHPAD));
    Hid->StatusTouchKinds = Hid->DescriptorTouchKinds | StatusFallbackKinds(Hid);
    if (!Hid->StatusPad && !Hid->StatusTouchKinds) return;
    if (Hid->StatusId == 0) {
        for (i = 0; i < NHid; i++)
            if (Hids[i]->StatusId != 0)
                used |= 1UL << (Hids[i]->StatusId - 1);
        Hid->StatusId = 1;
        while (used & 1) {
            Hid->StatusId++;
            used >>= 1;
        }
    }
    HidStatusAdvance(Hid);
}

/* The image serializes this with discovery, polling, power and removal. */
ULONG HidiStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    ULONG count = 0;
    int i;

    for (i = 0; i < NHid && count < Max; ++i) {
        const I2C_HID *h = Hids[i];
        struct rdch_st_row row = { 0, 0, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT,
                                   RDCH_ST_R_ACTIVITY_UNAVAILABLE, 0, 0, 0 };

        USHORT kind;

        if (!h->StatusPad && !h->StatusTouchKinds) continue;
        row.id = h->StatusId;
        row.generation = h->StatusGeneration;
        if (h->StatusFault || h->RetryAt != 0) {
            row.state |= RDCH_ST_S_FAULT_OR_REFUSED;
            row.reason |= RDCH_ST_R_DEVICE_FAULT;
        } else if (h->Mouse != NULL && !h->ResumePending
#ifdef PLAT_HIDI_WDM
                   && !h->Suspended && WdmHidPadRouted(h->Context)
#endif
                   ) {
            row.state |= RDCH_ST_S_ENABLED;
        }
        if (h->PtpOn && h->Ptp != NULL) {
            row.reason &= ~RDCH_ST_R_ACTIVITY_UNAVAILABLE;
            row.state |= RDCH_ST_S_ACTIVITY_AVAILABLE;
            if ((row.state & RDCH_ST_S_ENABLED) && h->Ptp->PrevN != 0 &&
                h->Ptp->ActivityEpoch == NtStatusConsoleEpoch(NULL))
                row.state |= RDCH_ST_S_TOUCHING;
        }
        if (h->StatusPad) Rows[count++] = row;
        for (kind = RDCH_ST_KIND_SCREEN; kind <= RDCH_ST_KIND_PEN && count < Max; ++kind) {
            struct rdch_st_row touch = row;
            ULONG state = 0;
            BOOLEAN fallback = (BOOLEAN)((StatusFallbackKinds(h) & (1 << kind)) != 0);
            if (!(h->StatusTouchKinds & (1 << kind))) continue;
            touch.kind = kind;
            touch.state &= ~(RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING);
            touch.reason |= RDCH_ST_R_ACTIVITY_UNAVAILABLE;
            /* Record 0002 section 21.2 keeps legacy digitizer delivery
               when the touch engine is disabled. */
            if (h->TouchManualOff && !fallback) {
                touch.state &= ~RDCH_ST_S_ENABLED;
                touch.reason |= RDCH_ST_R_MANUAL_OFF;
                Rows[count++] = touch;
                continue;
            }
            if ((h->TouchOn || fallback) && h->Mouse)
                state = HidExtTouchStatus(h->Mouse, kind);
            if (state) {
                touch.state |= RDCH_ST_S_ACTIVITY_AVAILABLE;
                touch.reason &= ~RDCH_ST_R_ACTIVITY_UNAVAILABLE;
                if (touch.state & RDCH_ST_S_ENABLED)
                    touch.state |= state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE);
            } else if (h->TouchOn || !fallback) {
                touch.state &= ~RDCH_ST_S_ENABLED;
            }
#ifdef RDC_NT_CAL
            if (h->TouchOn && h->Mouse) HidExtCalRow(h->Mouse, &touch);
#endif
            Rows[count++] = touch;
        }
    }
    return count;
}

/* The rows of live data are those of Status, then mice and keyboards. */
ULONG HidiLiveRows(struct rdch_live_row *Rows, ULONG Max, ULONG Now)
{
    static struct rdch_st_row status[3 * MAX_HID];      /* the caller's gate serializes the reads */
    ULONG count, i;
    int k;

    count = HidiStatusRows(status, Max < 3 * MAX_HID ? Max : 3 * MAX_HID);
    for (i = 0; i < count; ++i) {
        const struct rdch_st_row *st = &status[i];
        struct rdch_live_row *row = &Rows[i];
        const I2C_HID *h = NULL;

        rdch_live_row(row, st->id, st->generation, st->kind, (st->state & RDCH_ST_S_ENABLED) != 0);
        for (k = 0; k < NHid && h == NULL; ++k)
            if (Hids[k]->StatusId == st->id) h = Hids[k];
        if (h == NULL || h->Mouse == NULL) continue;
        if (st->state & RDCH_ST_S_CALIBRATING) {
            row->flags |= RDCH_LV_S_BUSY;
            continue;
        }
        if (st->kind == RDCH_ST_KIND_PAD) {
            HidExtLiveFill(h->Mouse, row, Now);
            if (h->PtpOn && h->Ptp != NULL)
                PtpLive(h->Ptp, row, (BOOLEAN)((st->state & RDCH_ST_S_TOUCHING) != 0));
        } else {
            HidExtLiveScreen(h->Mouse, row,
                (BOOLEAN)((st->state & (RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE)) != 0), Now);
        }
    }
    return count + HidLiveRows(Rows + count, Max - count, Now);
}
#endif
static const I2C_BUS *Bus;

static int RegRead(I2C_TARGET *Target, BOOLEAN Fast, USHORT Reg, UCHAR *Buf, ULONG Len)
{
    UCHAR w[2];

    w[0] = (UCHAR)Reg;
    w[1] = (UCHAR)(Reg >> 8);
    return Bus->WriteRead(Target, Fast, w, 2, Buf, Len);
}

static int Command(I2C_HID *h, UCHAR Op, UCHAR Low)
{
    UCHAR w[4];

    w[0] = (UCHAR)h->CmdReg;
    w[1] = (UCHAR)(h->CmdReg >> 8);
    w[2] = Low;
    w[3] = Op;
    return Bus->Write(h->Target, w, 4);
}

static BOOLEAN DescOk(const UCHAR *d)
{
    return (BOOLEAN)(GET16(d) == 30 && GET16(d + 2) == 0x0100 && GET16(d + 4) != 0 && GET16(d + 4) <= 8192 &&
                     GET16(d + 10) >= 2);
}

/* HID over I2C 1.0 section 7.2.2. */
static int SetReport(I2C_HID *h, UCHAR Type, UCHAR id, const UCHAR *Rep, ULONG Len)
{
    UCHAR w[80];
    ULONG n = 0, i;

    if (Len > sizeof(w) - 10 || h->DataReg == 0) {
        return I2C_ERR;
    }
    w[n++] = (UCHAR)h->CmdReg;
    w[n++] = (UCHAR)(h->CmdReg >> 8);
    w[n++] = (UCHAR)((Type << 4) | (id < 15 ? id : 15));
    w[n++] = 0x03;                                      /* SET_REPORT */
    if (id >= 15) w[n++] = id;
    w[n++] = (UCHAR)h->DataReg;
    w[n++] = (UCHAR)(h->DataReg >> 8);
    w[n++] = (UCHAR)((Len + 2) & 0xFF);                 /* length field counts itself */
    w[n++] = (UCHAR)((Len + 2) >> 8);
    for (i = 0; i < Len; i++) {
        w[n++] = Rep[i];
    }
    return Bus->Write(h->Target, w, n);
}

/* The feature callers supply the complete report. */
static int SetFeature(void *Context, UCHAR id, const UCHAR *Rep, ULONG Len)
{
    return SetReport((I2C_HID *)Context, 3, id, Rep, Len);
}

/* HID over I2C 1.0 GET_REPORT. Read the feature that shares the
 * Device Capabilities report with Contact Count Maximum. */
static LONG ReadPadType(I2C_HID *h, const PTP_HID_BUTTONS *Buttons)
{
    const HID_FIELD *field = &Buttons->PadType;
    UCHAR w[7], reply[MAX_FEATURE + 2];
    UCHAR id = field->ReportId;
    ULONG n = 0, prefix = id != 0;
    ULONG bytes = (Buttons->PadTypeBits + 7) / 8 + prefix + 2;

    if (!field->Valid || !h->DataReg || bytes > sizeof(reply)) return 0;
    w[n++] = (UCHAR)h->CmdReg;
    w[n++] = (UCHAR)(h->CmdReg >> 8);
    w[n++] = (UCHAR)(0x30 | (id < 15 ? id : 15));
    w[n++] = 0x02;
    if (id >= 15) w[n++] = id;
    w[n++] = (UCHAR)h->DataReg;
    w[n++] = (UCHAR)(h->DataReg >> 8);
    if (Bus->WriteRead(h->Target, h->Fast, w, n, reply, bytes) != I2C_OK ||
        GET16(reply) != bytes || (prefix && reply[2] != id)) return 0;
    return HidGetField(reply + 2 + prefix, bytes - 2 - prefix, field, 0);
}

static int SetTouchMode(void *Context, UCHAR Id, const UCHAR *Rep, ULONG Len)
{
    I2C_HID *h = (I2C_HID *)Context;
    int r;

    if (Len > sizeof(h->TouchMode)) return I2C_ERR;
    r = SetFeature(h, Id, Rep, Len);
    if (r == I2C_OK) {
        UsbMemCpy(h->TouchMode, Rep, Len);
        h->TouchModeLen = Len;
        h->TouchModeId = Id;
    }
    return r;
}

static int LedOut(void *Ctx, UCHAR HidLeds)
{
    I2C_HID *h = (I2C_HID *)Ctx;
    UCHAR rep[16];
    UCHAR w[24];
    ULONG n, i;

    n = HidKbdLedReport(&h->KL, HidLeds, rep, sizeof(rep));
    if (n == 0) {
        return I2C_ERR;
    }
    if (h->OutReg == 0) {
        if (h->CmdReg == 0 || h->DataReg == 0) {
            return I2C_ERR;
        }
        /* As for features, the data keeps the report ID after the length word. */
        return SetReport(h, 2, (UCHAR)(h->KL.UsesIds ? rep[0] : 0), rep, n);
    }
    /* wMaxOutputLength counts the length word and the report. */
    if (n + 2 > h->MaxOut) {
        return I2C_ERR;
    }
    /* output register: length (including itself), report */
    w[0] = (UCHAR)h->OutReg;
    w[1] = (UCHAR)(h->OutReg >> 8);
    w[2] = (UCHAR)(n + 2);
    w[3] = 0;
    for (i = 0; i < n; i++) {
        w[4 + i] = rep[i];
    }
    return Bus->Write(h->Target, w, 4 + n);
}

static ULONG ReportBytes(ULONG Bits, UCHAR Ids)
{
    return (Bits + 7) / 8 + (Ids ? 1 : 0);
}

static int StartReset(I2C_HID *h)
{
    int r = Command(h, OP_RESET, 0);

    h->ResetPending = r == I2C_OK;
    h->ResetStarted = OsTimeMs();
    return r;
}

static void ExpireReset(I2C_HID *h, ULONG now)
{
    if (h->ResetPending && now - h->ResetStarted >= RESET_TIMEOUT_MS)
        h->ResetPending = FALSE;
}

/* The reset, wait and transfer steps of a program (record 0031, section 2).
   Supply steps issue nothing: the node's power is the caller's (section 7.4). */
static int RunSteps(I2C_HID *h, const struct i2cs_step *s, UCHAR *in)
{
    for (; s->op != I2CS_END; s++) {
        int r = I2C_OK;

        if ((s->flags & I2CS_F_IF_RESET) && !h->HasReset) continue;
        if ((s->flags & I2CS_F_IF_NO_RESET) && h->HasReset) continue;
        switch (s->op) {
        case I2CS_WRITE:
            r = Bus->Write(h->Target, s->data, s->n);
            break;
        case I2CS_READ:
            r = Bus->Read(h->Target, h->Fast, in, s->len);
            break;
        case I2CS_WAIT:
            OsSleepMs(s->len);
            break;
        case I2CS_RESET_ASSERT:
        case I2CS_RESET_RELEASE:
            r = Bus->Gpio(h->Target, s->op == I2CS_RESET_ASSERT ? I2C_GPIO_RESET_ASSERT :
                          I2C_GPIO_RESET_RELEASE, NULL);
            break;
        }
        if (r == I2C_NOT_READY) return r;
        if (r != I2C_OK && !(s->flags & I2CS_F_OPTIONAL)) return r;
    }
    return I2C_OK;
}

/* One query (elants_i2c_execute_command), repeated while the value is invalid. */
static int ElanQuery(I2C_HID *h, int q, UCHAR *reply)
{
    const struct te_query *query = te_query_of(q);
    int repeat, attempt, r = I2C_ERR;

    for (repeat = 0; repeat < query->repeat; repeat++) {
        for (attempt = 0; attempt < query->tries; attempt++) {
            r = Bus->WriteRead(h->Target, h->Fast, query->cmd, query->cmd_len, reply, query->resp_len);
            if (r == I2C_NOT_READY) return r;
            if (r == I2C_OK && te_query_reply_ok(query, reply, query->resp_len)) break;
            r = I2C_ERR;
        }
        if (r != I2C_OK) return r;
        if (q == TE_Q_HW_VERSION && !te_hw_version_ok(te_version(reply))) r = I2C_ERR;
        else if (q == TE_Q_FW_VERSION && !te_fw_version_ok(te_version(reply))) r = I2C_ERR;
        else return I2C_OK;
    }
    return r;
}

/* elants_i2c_initialize: reset to the hello packet, then the versions and the panel size. */
static int ElanIdentify(I2C_HID *h)
{
    UCHAR hello[4], r4[4][17], reply[17];
    struct te_info info;
    int tries, r = I2C_ERR, q;

    for (tries = 0; tries < TE_START_TRIES; tries++) {
        r = RunSteps(h, te_start_try, hello);
        if (r == I2C_NOT_READY) return r;
        if (r != I2C_OK) continue;
        r = I2C_ERR;
        if (te_hello_kind(hello, sizeof(hello)) == TE_HELLO_RECOVERY) {
            UsbLog(LOG_INFO, "i2c: %s: ELAN recovery mode, not used\n", h->Name);
            return I2C_ERR;
        }
        if (te_hello_kind(hello, sizeof(hello)) != TE_HELLO_OK) continue;
        te_info_init(&info);
        for (q = TE_Q_HW_VERSION; q <= TE_Q_TEST_VERSION; q++) {
            r = ElanQuery(h, q, reply);
            if (r != I2C_OK) break;
            if (q == TE_Q_FW_VERSION) h->FwVersion = te_version(reply);
        }
        for (q = TE_Q_RESOLUTION; r == I2C_OK && q <= TE_Q_PHY_DRIVE; q++)
            r = ElanQuery(h, q, r4[q - TE_Q_RESOLUTION]);
        if (r == I2C_NOT_READY) return r;
        if (r != I2C_OK) continue;
        te_info_ekth(&info, r4[0], r4[1], r4[2], r4[3]);
        te_reset(h->Te, TE_EKTH3500, info.x_max, info.y_max);
        UsbLog(LOG_INFO, "i2c: %s: ELAN touch screen, firmware %04x\n", h->Name, h->FwVersion);
        return I2C_OK;
    }
    return r;
}

/* The node's one _PS0, the power-on program, the start and the input handle. */
static int ElanStart(I2C_HID *h)
{
    int r;

    h->Started = 0;
    if (!h->Powered) {
        r = Bus->Evaluate(h->Target, I2C_PS0, NULL);
        if (r != I2C_OK && r != I2C_NO_TARGET) return r;
        h->Powered = 1;
    }
    r = Bus->Gpio(h->Target, I2C_GPIO_HAS_RESET, NULL);
    if (r == I2C_NOT_READY) return r;
    h->HasReset = (UCHAR)(r == I2C_OK);
    r = RunSteps(h, te_power_on, NULL);
    if (r == I2C_OK) r = ElanIdentify(h);
    if (r != I2C_OK) return r;
    h->Mouse = HidExtI2cFramesStart();
    if (h->Mouse == NULL) return I2C_ERR;
    h->TouchOn = 1;
#ifdef RDC_NT_STATUS
    h->DescriptorTouchKinds = 1 << RDCH_ST_KIND_SCREEN;
    h->TouchManualOff = 0;
#endif
    h->ReadLen = h->MaxIn = TE_READ_SIZE;
    h->Started = 1;
    return I2C_OK;
}

/* Sleep or power off: with a reset line the panel is held in reset and then
   powered off; without one it is told to sleep and keeps its power. */
static void ElanDown(I2C_HID *h, BOOLEAN Suspend)
{
    if (!h->Powered) return;
    RunSteps(h, Suspend && !h->HasReset ? te_suspend : te_power_off, NULL);
    if ((!Suspend || h->HasReset) && Bus->Evaluate(h->Target, I2C_PS3, NULL) != I2C_NOT_READY)
        h->Powered = h->Started = 0;
}

static void ElanReport(I2C_HID *h, const UCHAR *B, ULONG Len)
{
    static struct tw_frame frames[3];       /* the image serializes its service */
    ULONG epoch = 0;
    int i, n = te_input(h->Te, B, Len, frames, 3);

    if (n >= 0) h->Errors = 0;
    if (n <= 0 || h->Mouse == NULL) return;
#ifdef RDC_NT_STATUS
    epoch = NtStatusConsoleEpoch(NULL);
#endif
    h->Reports++;
    h->LastActive = OsTimeMs();
    for (i = 0; i < n; i++) HidExtTouchFrame(h->Mouse, &frames[i], epoch);
}

/* power on, reset, report descriptor; FALSE when the device is of no use */
static int HidStart(I2C_HID *h)
{
    UCHAR *rd;
    UCHAR tmp[4];
    ULONG i;
    int r;

    if (Command(h, OP_SET_POWER, PWR_ON) == I2C_NOT_READY) return I2C_NOT_READY;
    OsSleepMs(10);
    r = StartReset(h);
    if (r == I2C_NOT_READY) return r;
    if (r != I2C_OK) {
        UsbLog(LOG_INFO, "i2c: %s: reset failed (%d)\n", h->Name, r);
    }
    /* A listed device never acknowledges its reset (record 0031, section 4.2): wait the
       fixed time and take it as done, without reading for the answer. */
    if (h->ResetPending && (h->Quirks & I2CQ_NO_IRQ_AFTER_RESET)) {
        struct i2cq_plan plan;

        i2cq_plan_of(h->Quirks, &plan);
        OsSleepMs(plan.reset_ms);
        h->ResetPending = FALSE;
    }
    /* HID over I2C 1.0, RESET. Allow a late completion in service too. */
    if (h->ResetPending) OsSleepMs(50);
    for (i = 0; h->ResetPending && i < 20; i++) {
        BOOLEAN asserted;
        r = Bus->Gpio(h->Target, I2C_GPIO_INTERRUPT, &asserted);
        if (r == I2C_NOT_READY) return r;
        if (r != I2C_OK || asserted) {
            r = Bus->Read(h->Target, h->Fast, tmp, 2);
            if (r == I2C_NOT_READY) return r;
            ExpireReset(h, OsTimeMs());
            if (r == I2C_OK && GET16(tmp) == 0) h->ResetPending = FALSE;
        }
        if (h->ResetPending) OsSleepMs(10);
    }
    rd = (UCHAR *)OsAlloc(h->RdLen);
    if (rd == NULL) {
        return I2C_ERR;
    }
    r = RegRead(h->Target, h->Fast, h->RdReg, rd, h->RdLen);
    if (r != I2C_OK) {
        UsbLog(LOG_ERR, "i2c: %s: report descriptor read failed (%d)\n", h->Name, r);
        OsFree(rd);
        return r;
    }
    if (HidParseMouse(rd, h->RdLen, &h->ML) == USB_OK) {
        h->HasMouse = 1;
        h->HasMouse2 = (UCHAR)(HidParseMouse2(rd, h->RdLen, &h->ML, &h->ML2) == USB_OK);
    }
    {
        HID_KBD_RESULT keyboard;
        if (HidParseKeyboardLayout(rd, h->RdLen, &keyboard) == USB_OK) {
            for (i = 0; i < keyboard.RoleCount; i++) {
                if (keyboard.Roles[i].Flags & HID_KBD_ROLE_KEYS) {
                    h->KL = keyboard.Layout;
                    h->HasKbd = 1;
                    break;
                }
            }
        }
    }
    {
        /* precision touch pad: switch it to multi-touch mode for scrolling and taps */
        HID_PTP_LAYOUT pl;
        PTP_HID_BUTTONS buttons;
        if (PtpParse(rd, h->RdLen, &pl, &buttons) == USB_OK && pl.ModeValid && OsGetConfig("TouchpadGestures", 1)) {
            UCHAR fr[16];
            ULONG fl = PtpModeReport(&pl, fr, sizeof(fr));
            h->Ptp = (PTP_STATE *)OsAlloc(sizeof(PTP_STATE));
            r = h->Ptp != NULL && fl != 0 ? SetFeature(h, fr[0], fr, fl) : I2C_ERR;
            if (r == I2C_NOT_READY) {
                OsFree(rd);
                return r;
            }
            if (r == I2C_OK) {
                PtpInitHid(h->Ptp, &pl, &buttons, ReadPadType(h, &buttons));
#ifdef RDC_WDM_PINCH
                {
                    BOOLEAN WdmHidPinch(void *, const USB_KEY_EVENT *);
                    void WdmHidPinchWheel(void *, SHORT);
                    h->Ptp->PinchKey = WdmHidPinch;
                    h->Ptp->PinchWheel = WdmHidPinchWheel;
                    h->Ptp->PinchContext = h->Context;
                }
#endif
                h->PtpOn = 1;
                h->HasMouse = 1;
                UsbLog(LOG_INFO, "i2c: %s: precision touch pad (%u contact(s) per report): two finger scrolling, taps\n", h->Name,
                       pl.NFingers);
            } else if (h->Ptp != NULL) {
                OsFree(h->Ptp);
                h->Ptp = NULL;
            }
        }
    }
#ifdef RDC_NT_STATUS
    h->DescriptorTouchKinds = 0;
#endif
    if (!h->PtpOn) {
        UCHAR *kinds = NULL, *manualOff = NULL;
#ifdef RDC_NT_STATUS
        kinds = &h->DescriptorTouchKinds;
        manualOff = &h->TouchManualOff;
#endif
        h->TouchModeLen = 0;
        h->Mouse = HidExtI2cPointerStart(rd, h->RdLen, SetTouchMode, h, h->HasMouse ? &h->ML : NULL,
                                         h->HasMouse2 ? &h->ML2 : NULL, &r, &h->TouchOn, kinds, manualOff);
        if (r == I2C_NOT_READY) {
            OsFree(rd);
            return r;
        }
    }
    OsFree(rd);
    if (!h->HasMouse && !h->HasKbd && !h->TouchOn) {
        UsbLog(LOG_INFO, "i2c: %s: no pointer or keyboard collection, not used\n", h->Name);
        Command(h, OP_SET_POWER, PWR_SLEEP);
        return I2C_ERR;
    }
    h->ReadLen = h->MaxIn;
    if (h->ReadLen > MAX_READ) {
        h->ReadLen = MAX_READ;
    }
    if (h->TouchOn) {
        unsigned contacts = HidExtTouchScreenContacts(h->Mouse);
        if (contacts)
            UsbLog(LOG_INFO, "i2c: %s: touch screen (%u contacts), engine host\n", h->Name, contacts);
    } else {
        UsbLog(LOG_INFO, "i2c: %s: %s%s%s, reports up to %u bytes\n", h->Name,
           !h->HasMouse ? "" :
           h->PtpOn ? "precision touch pad (multi-touch mode)" :
           h->ML.Kind == HID_PTR_TOUCHPAD ? "touch pad" :
           h->ML.Kind == HID_PTR_DIGITIZER ? "touch screen / pen" : h->ML.X.Relative ? "pointer (touch pad in mouse mode)" :
           "absolute pointer", h->HasMouse && h->HasKbd ? " + " : "", h->HasKbd ? "keyboard" : "", h->MaxIn - 2);
    }
    (void)ReportBytes;
    return I2C_OK;
}

static void SetDescriptor(I2C_HID *h, const UCHAR *d)
{
    h->RdLen = GET16(d + 4);
    h->RdReg = GET16(d + 6);
    h->InReg = GET16(d + 8);
    h->MaxIn = GET16(d + 10);
    h->OutReg = GET16(d + 12);
    h->MaxOut = GET16(d + 14);
    h->CmdReg = GET16(d + 16);
    h->DataReg = GET16(d + 18);
    h->Vid = GET16(d + 20);
    h->Pid = GET16(d + 22);
    h->Ver = GET16(d + 24);
    h->Quirks = i2cq_lookup(h->Vid, h->Pid);
}

static BOOLEAN Attach(I2C_HID *h)
{
    if (h->HasMouse && h->Mouse == NULL) {
        h->Mouse = HidExtAdd(HID_EXT_MOUSE, &h->ML, NULL, NULL);
        if (h->Mouse == NULL) return FALSE;
        if (h->HasMouse2) {
            HidExtSecond(h->Mouse, &h->ML2);
        }
    }
    if (h->HasKbd) {
        h->Kbd = HidExtAddKeyboard(LedOut, h);
        if (h->Kbd == NULL) {
            if (h->Mouse != NULL) HidExtRemove(h->Mouse);
            h->Mouse = NULL;
            return FALSE;
        }
    }
#ifdef PLAT_HIDI_WDM
    if (h->Mouse != NULL) HidExtSetMouseOutput(h->Mouse, WdmHidMouse, h->Context);
    if (h->TouchOn) HidExtSetKbdOutput(h->Mouse, WdmHidKeyboard, h->Context);
    if (h->Kbd != NULL) HidExtSetKbdOutput(h->Kbd, WdmHidKeyboard, h->Context);
#endif
    h->NextPoll = OsTimeMs();
    h->LastActive = OsTimeMs();
    I2cHidCount++;
#ifdef RDC_NT_STATUS
    HidStatusDetected(h);
#endif
    return TRUE;
}


static int PulseReset(I2C_TARGET *Target, ULONG *Released)
{
    int r = Bus->Gpio(Target, I2C_GPIO_RESET_ASSERT, NULL);

    if (r == I2C_NO_TARGET) {
        *Released = OsTimeMs();
        return I2C_OK;
    }
    if (r != I2C_OK) return r;
    OsSleepMs(5);
    r = Bus->Gpio(Target, I2C_GPIO_RESET_RELEASE, NULL);
    *Released = OsTimeMs();
    if (r == I2C_OK) OsSleepMs(10);
    return r;
}

static void PowerDown(I2C_TARGET *Target)
{
    Bus->Gpio(Target, I2C_GPIO_RESET_ASSERT, NULL);
    Bus->Evaluate(Target, I2C_PS3, NULL);
}

static int PowerUp(I2C_TARGET *Target, BOOLEAN Init, ULONG *Start)
{
    int r = PulseReset(Target, Start);

    if (r != I2C_OK) return r;
#ifndef PLAT_HIDI_WDM
    if (Init) {
        r = Bus->Evaluate(Target, I2C_INI, NULL);
        if (r != I2C_OK && r != I2C_NO_TARGET) {
            PowerDown(Target);
            return r;
        }
    }
#endif
    r = Bus->Evaluate(Target, I2C_PS0, NULL);
    if (r == I2C_DENIED) {
        if (Init) PowerDown(Target);
        else Bus->Gpio(Target, I2C_GPIO_RESET_ASSERT, NULL);
    }
    if (r != I2C_OK && r != I2C_NO_TARGET) return r;
    if (Bus->Gpio(Target, I2C_GPIO_HAS_RESET, NULL) == I2C_NO_TARGET)
        *Start = OsTimeMs();
    return I2C_OK;
}

/* Discovery and worker recovery poll for the first ACK after reset. */
static int WaitForPresence(I2C_TARGET *Target, ULONG Start)
{
    ULONG elapsed = OsTimeMs() - Start;
    UCHAR b;

    while (elapsed <= PRESENCE_TIMEOUT_MS) {
        int r = Bus->Read(Target, FALSE, &b, 1);
        if (r == I2C_OK || r == I2C_NOT_READY) return r;
        elapsed = OsTimeMs() - Start;
        if (elapsed >= PRESENCE_TIMEOUT_MS) break;
        OsSleepMs(PRESENCE_TIMEOUT_MS - elapsed < PRESENCE_RETRY_MS ?
                  PRESENCE_TIMEOUT_MS - elapsed : PRESENCE_RETRY_MS);
        elapsed = OsTimeMs() - Start;
    }
    return I2C_TIMEOUT;
}

/* A valid descriptor ends probing even when the input device cannot attach.
   Ownership of Target moves to the HID only when it is added to Hids. */
static BOOLEAN Probe(I2C_TARGET *Target, int Controller, const I2C_TARGET_INFO *Info,
                     USHORT Reg, void *Context, int *Status)
{
    UCHAR d[30];
    I2C_HID *h;

    *Status = RegRead(Target, FALSE, Reg, d, sizeof(d));
    if (*Status != I2C_OK) return FALSE;
    *Status = I2C_ERR;
    if (!DescOk(d)) return FALSE;
    if (NHid >= MAX_HID) return FALSE;
    h = (I2C_HID *)OsAlloc(sizeof(*h));
    if (h == NULL) return FALSE;
    h->Target = Target;
#ifdef PLAT_HIDI_WDM
    h->Context = Context;
#else
    (void)Context;
#endif
    h->Controller = Controller;
    h->Addr = Info->Address;
    h->Fast = Info->Fast;
    h->DescReg = Reg;
    UsbMemCpy(h->ControllerName, Info->Name, sizeof(h->ControllerName));
    SetDescriptor(h, d);
    UsbFormat(h->Name, sizeof(h->Name), "%s/%02x %04x:%04x", Info->Name, h->Addr, h->Vid, h->Pid);
    UsbLog(LOG_INFO, "i2c: HID over I2C device %04x:%04x v%04x at %02x on %s (descriptor register %04x)\n",
           h->Vid, h->Pid, h->Ver, h->Addr, Info->Name, Reg);
    if (h->Quirks != 0) UsbLog(LOG_INFO, "i2c: %s: quirks %08lx\n", h->Name, h->Quirks);
    *Status = HidStart(h);
    if (*Status != I2C_OK || !Attach(h)) {
        if (*Status == I2C_OK) *Status = I2C_ERR;
        Command(h, OP_SET_POWER, PWR_SLEEP);
        if (h->Mouse != NULL) HidExtRemove(h->Mouse);
        if (h->Ptp != NULL) OsFree(h->Ptp);
        OsFree(h);
        return TRUE;
    }
    Bus->Attached(Target);
    Hids[NHid++] = h;
    return TRUE;
}

static BOOLEAN AlreadyAttached(int Controller, UCHAR Address);

/* A protocol node (i2cbus.h, I2C_PROTOCOL). Only the ELAN family is served;
   another family is left as it was found. */
static void TryProtocol(int Controller, int Candidate, void *Context, int *Status)
{
    I2C_TARGET *target;
    I2C_TARGET_INFO info;
    I2C_HID *h;

    *Status = Bus->Open(Controller, Candidate, 0, &target, &info);
    if (*Status != I2C_OK) return;
    *Status = I2C_ERR;
    if (info.RegisterCount != 0 || info.Registers[0] != I2C_FAMILY_ELAN || NHid >= MAX_HID ||
        AlreadyAttached(Controller, info.Address) || (h = (I2C_HID *)OsAlloc(sizeof(*h))) == NULL) {
        Bus->Close(target);
        return;
    }
    h->Te = (struct te_state *)OsAlloc(sizeof(*h->Te));
    h->Target = target;
#ifdef PLAT_HIDI_WDM
    h->Context = Context;
#else
    (void)Context;
#endif
    h->Controller = Controller;
    h->Addr = info.Address;
    h->Fast = info.Fast;
    h->Family = I2C_FAMILY_ELAN;
    UsbMemCpy(h->ControllerName, info.Name, sizeof(h->ControllerName));
    UsbFormat(h->Name, sizeof(h->Name), "%s/%02x ELAN", info.Name, h->Addr);
    if (h->Te != NULL) *Status = ElanStart(h);
    if (*Status == I2C_OK && Attach(h)) {
        Bus->Attached(target);
        Hids[NHid++] = h;
        return;
    }
    if (*Status == I2C_OK) *Status = I2C_ERR;
    if (h->Mouse != NULL) HidExtRemove(h->Mouse);
    ElanDown(h, FALSE);
    if (h->Te != NULL) OsFree(h->Te);
    OsFree(h);
    Bus->Close(target);
}

static BOOLEAN AlreadyAttached(int Controller, UCHAR Address)
{
    int i;

    for (i = 0; i < NHid; i++) {
        if (Hids[i]->Controller == Controller && Hids[i]->Addr == Address) return TRUE;
    }
    return FALSE;
}

static BOOLEAN TryTarget(int Controller, int Candidate, UCHAR Address, void *Context, int *Status)
{
    static const USHORT defaults[] = { 0x20, 0x01, 0x00 };
    I2C_TARGET *target;
    I2C_TARGET_INFO info;
    ULONG start, i, registers;
    BOOLEAN done = FALSE;
    int oldCount = NHid;

    if (Candidate == I2C_FALLBACK && AlreadyAttached(Controller, Address)) return TRUE;
    *Status = Bus->Open(Controller, Candidate, Address, &target, &info);
    if (*Status != I2C_OK) return FALSE;
    *Status = PowerUp(target, TRUE, &start);
    if (*Status == I2C_OK) {
        *Status = WaitForPresence(target, start);
        if (*Status == I2C_OK) {
            done = AlreadyAttached(Controller, info.Address);
            for (i = 0; i < info.RegisterCount && !done; i++) {
                done = Probe(target, Controller, &info, info.Registers[i], Context, Status);
                if (*Status == I2C_NOT_READY) break;
            }
            registers = Candidate == I2C_FALLBACK ? 2 : 3;
            for (i = 0; i < registers && !done && *Status != I2C_NOT_READY; i++)
                done = Probe(target, Controller, &info, defaults[i], Context, Status);
        } else {
#ifndef PLAT_HIDI_WDM
            PowerDown(target);
#endif
        }
    }
    if (NHid == oldCount) {
#ifdef PLAT_HIDI_WDM
        if (*Status != I2C_NOT_READY) PowerDown(target);
#endif
        Bus->Close(target);
    }
    return done;
}

BOOLEAN I2cHidEnabled(void)
{
    static BOOLEAN logged;

    if (OsGetConfig("I2cHid", 1) != 0) return TRUE;
    if (!logged) {
        logged = TRUE;
        /* draft wording, record 0008 section 9 */
        UsbLog(LOG_ERR, "i2c: I2cHid is 0; HID over I2C is off\n");
    }
    return FALSE;
}

int I2cHidStart(const I2C_BUS *Interface)
{
    static const UCHAR KnownAddr[] = { 0x2C, 0x15, 0x2A, 0x10, 0x14, 0x5D, 0x38, 0x24, 0x4B };
    int controller, candidate, controllers, candidates;
    BOOLEAN fallback;
    ULONG address;
    int r, status;

    if (!I2cHidEnabled()) return I2C_DENIED;
    r = Interface->Inventory(&controllers, &candidates, &fallback);
    if (r != I2C_OK) return r;
    Bus = Interface;
    for (candidate = 0; candidate < candidates; candidate++) {
        for (controller = 0; controller < controllers; controller++) {
            if (TryTarget(controller, candidate, 0, NULL, &status)) break;
        }
    }
    if (fallback && OsGetConfig("I2cHid", 1) != 2) {
        for (controller = 0; controller < controllers; controller++) {
            for (address = 0; address < sizeof(KnownAddr); address++)
                TryTarget(controller, I2C_FALLBACK, KnownAddr[address], NULL, &status);
        }
    }
    for (controller = 0; controller < controllers; controller++) {
        for (candidate = 0; candidate < I2C_PROTOCOL_MAX; candidate++)
            TryProtocol(controller, I2C_PROTOCOL + candidate, NULL, &status);
    }
    if (I2cHidCount != 0) UsbPollWantMs = 8;
    return I2C_OK;
}
static void TouchFallback(I2C_HID *h);
static void RestoreTouchMode(I2C_HID *h, BOOLEAN Ready)
{
    int r;

    /* only a real write that answers NOT_READY uses an attempt; while the bus cannot take a write
       (a retry wait, a stopped target) the time budget runs instead of the service passes */
    if (!Ready) {
        if ((LONG)(OsTimeMs() - h->TouchModeUntil) < 0) return;
        r = I2C_NOT_READY;
    } else {
        r = SetFeature(h, h->TouchModeId, h->TouchMode, h->TouchModeLen);
        if (r == I2C_NOT_READY && --h->TouchModeAttempts != 0) return;
    }
    h->TouchModeAttempts = 0;
    if (r == I2C_OK) return;
    TouchFallback(h);
}

static void TouchFallback(I2C_HID *h)
{
    h->TouchOn = 0;
#ifdef RDC_NT_STATUS
    HidStatusAdvance(h);
#endif
    if (h->HasMouse) {
        HidExtTouchFallback(h->Mouse, &h->ML, h->HasMouse2 ? &h->ML2 : NULL);
    } else {
        HidExtRemove(h->Mouse);
        h->Mouse = NULL;
        if (!h->Kbd) I2cHidCount--;
    }
}

/* a complete input report (length field first) */
/* A keyboard reports changes only and the repeat runs on a timer, so a key held when the
   device resets or stops answering would repeat for ever: report all keys up. A key still
   down comes back with the device's next report. */
static void ReleaseKeys(I2C_HID *h)
{
    UCHAR none[8];

    if (h->Kbd == NULL) return;
    h->LastLen = h->SameCount = h->Repeats = 0; /* the next report counts, whatever it repeats */
    UsbMemSet(none, 0, sizeof(none));
    HidExtReport(h->Kbd, none, 8);
}

/* One failed read is noise; several in a row, or as many frames that make no sense, are a
   device that is gone or wedged. */
static void ReadFailed(I2C_HID *h)
{
    if (++h->Errors == KBD_RELEASE_ERRORS) ReleaseKeys(h);
}

static void Report(I2C_HID *h, const UCHAR *B, ULONG Len)
{
    ULONG n = GET16(B);
#ifdef RDC_NT_STATUS
    ULONG epoch;
#endif

    if (h->Family) {
        ElanReport(h, B, Len);
        return;
    }
    if (n == 0) {
        h->Errors = 0;
        ExpireReset(h, OsTimeMs());
        if (!h->ResetPending) {
            /* the interrupt line announced this read: the device reset by itself */
            if (h->Signalled) ReleaseKeys(h);
            return;
        }
        h->ResetPending = FALSE;
        ReleaseKeys(h);
        if (h->TouchOn
#ifdef RDC_NT_STATUS
            || (h->Mouse != NULL && StatusFallbackKinds(h))
#endif
           ) {
            HidExtTouchReset(h->Mouse);
        }
        if (h->TouchOn) {
            h->LastLen = h->SameCount = h->Repeats = 0;
            h->TouchModeResent = 0;
            if (h->TouchModeLen) {
                h->TouchModeAttempts = TOUCH_MODE_ATTEMPTS;
                h->TouchModeUntil = OsTimeMs() + TOUCH_MODE_BUDGET_MS;
                RestoreTouchMode(h, TRUE);
            }
        }
        return;
    }
    if (n == 0xFFFF) {
        h->Errors = 0;
        return;
    }
    /* A listed device reports a length above what it sends: the read is the report. */
    if (n > Len && (h->Quirks & I2CQ_BAD_INPUT_SIZE)) n = Len;
    if (n < 3 || n > Len || n > MAX_READ) {
        ReadFailed(h);
        return;
    }
    h->Errors = 0;
#ifdef RDC_NT_STATUS
    epoch = NtStatusConsoleEpoch(NULL);
    /* The polling transport cannot tell a replay from a fresh identical packet. */
    if (n != h->StatusPacketLen || UsbMemCmp(B, h->StatusPacket, n) != 0) {
        UsbMemCpy(h->StatusPacket, B, n);
        h->StatusPacketLen = n;
        h->StatusPacketEpoch = epoch;
    } else if (h->StatusPacketEpoch != epoch) {
        epoch = 0;
    }
#endif
    /* firmware that answers every poll with its last report again */
    if (n == h->LastLen && n <= sizeof(h->Last) && UsbMemCmp(B, h->Last, n) == 0) {
        if (++h->SameCount >= 100) h->Repeats = 1;
        if (h->Repeats) {
            return;
        }
    } else {
        h->SameCount = 0;
        if (n <= sizeof(h->Last)) {
            UsbMemCpy(h->Last, B, n);
            h->LastLen = n;
        }
    }
    h->Reports++;
    h->LastActive = OsTimeMs();
    B += 2;
    n -= 2;
    if (h->TouchOn && !h->TouchModeAttempts && h->HasMouse &&
        ((h->ML.Kind != HID_PTR_DIGITIZER && h->ML.Kind != HID_PTR_TOUCHPAD &&
          h->ML.UsesIds && h->ML.ReportId == B[0]) ||
         (h->HasMouse2 && h->ML2.Kind != HID_PTR_DIGITIZER && h->ML2.Kind != HID_PTR_TOUCHPAD &&
          h->ML2.UsesIds && h->ML2.ReportId == B[0]))) {
        /* the device reports through its mouse collection although touch mode was set: it lost the
           mode (a reset the host did not see). Send the mode again once; reports of the mouse
           collection are dropped for a grace period while the device switches back; if they go on,
           the mouse path takes over, starting with this report. */
        ULONG now = OsTimeMs();

        if (!h->TouchModeResent && h->TouchModeLen) {
            h->TouchModeResent = 1;
            h->TouchModeResentAt = now;
            h->TouchModeAttempts = TOUCH_MODE_ATTEMPTS;
            h->TouchModeUntil = now + TOUCH_MODE_BUDGET_MS;
            RestoreTouchMode(h, TRUE);
            if (h->TouchOn) return;
        } else if (h->TouchModeResent && (ULONG)(now - h->TouchModeResentAt) < TOUCH_MODE_GRACE_MS) {
            return;
        } else {
            h->TouchModeAttempts = 0;
            TouchFallback(h);
        }
        if (h->Mouse != NULL) {
#ifdef RDC_NT_STATUS
            HidExtReportEpoch(h->Mouse, B, n, epoch);
#else
            HidExtReport(h->Mouse, B, n);
#endif
        }
        return;
    }
    if (h->TouchOn && h->TouchModeResent) h->TouchModeResent = 0;
    if (h->PtpOn && h->Mouse != NULL && (!h->Ptp->L.UsesIds || B[0] == h->Ptp->L.ReportId)) {
#ifdef RDC_NT_STATUS
        PtpReportEpoch(h->Ptp, B, n, h->Mouse, epoch);
        HidExtLiveTouch(h->Mouse, (ULONG)h->Ptp->PrevN);
#else
        PtpReport(h->Ptp, B, n, h->Mouse);
#endif
    } else if (h->Mouse != NULL && !h->TouchModeAttempts && (h->TouchOn || !h->ML.UsesIds || B[0] == h->ML.ReportId ||
                                    (h->HasMouse2 && B[0] == h->ML2.ReportId))) {
#ifdef RDC_NT_STATUS
        HidExtReportEpoch(h->Mouse, B, n, epoch);
#else
        HidExtReport(h->Mouse, B, n);
#endif
    }
    if (h->Kbd != NULL) {
        UCHAR boot[8];
        if (HidKbdToBootCounted(&h->KL, B, n, boot, &h->ShortKeyboardReports)) {
            HidExtReport(h->Kbd, boot, 8);
        }
    }
}


/* SET_POWER(SLEEP) at suspend, which a listed device must not get. */
static void SleepAtSuspend(I2C_HID *h)
{
    if (h->Stopping || !(h->Quirks & I2CQ_NO_SLEEP_ON_SUSPEND)) Command(h, OP_SET_POWER, PWR_SLEEP);
}

static void ReleaseInput(I2C_HID *h)
{
#ifdef RDC_NT_CAL
    h->CalGeneration = 0;       /* removing the touch engine stops the slot */
#endif
    if (h->Mouse || h->Kbd) I2cHidCount--;
    if (h->Mouse) HidExtRemove(h->Mouse);
    if (h->Kbd) HidExtRemove(h->Kbd);
    h->Mouse = h->Kbd = NULL;
    h->ResetPending = FALSE;
    h->TouchModeAttempts = 0;
}

/* The device's sleep and then its power, as a suspend leaves it. */
static void SuspendDevice(I2C_HID *h)
{
    Bus->Poll(h->Target, I2C_POLL_DRAIN, NULL, 0);
    if (h->Family) {
        ReleaseInput(h);
        ElanDown(h, TRUE);
        return;
    }
    SleepAtSuspend(h);
    ReleaseInput(h);
    Bus->Evaluate(h->Target, I2C_PS3, NULL);
}

static void FreeHid(I2C_HID *h)
{
    ReleaseInput(h);
    if (h->Ptp != NULL) OsFree(h->Ptp);
    if (h->Te != NULL) OsFree(h->Te);
    Bus->Close(h->Target);
    OsFree(h);
}

static void RemoveHid(int Index)
{
    int j;

    UsbLog(LOG_ERR, "i2c: %s could not restart after wake, removed\n", Hids[Index]->Name);
    FreeHid(Hids[Index]);
    for (j = Index; j + 1 < NHid; j++) Hids[j] = Hids[j + 1];
    Hids[--NHid] = NULL;
}

static int RestartHid(I2C_HID *h)
{
    UCHAR d[30];
    ULONG start;
    int r = Bus->State(h->Target);

    if (r != I2C_OK) return r;
    h->HasMouse = h->HasKbd = h->HasMouse2 = h->PtpOn = h->TouchOn = 0;
    if (h->Ptp != NULL) {
        OsFree(h->Ptp);
        h->Ptp = NULL;
    }
    /* The newly attached input handles need the first report even when it
       is identical to the last report before sleep. */
    h->LastLen = h->SameCount = h->Repeats = 0;
    UsbMemSet(h->Last, 0, sizeof(h->Last));
    if (h->Family) {
        if (h->HasReset || !h->Started) {
            r = ElanStart(h);
        } else {
            r = RunSteps(h, te_resume_no_reset, NULL);
            if (r == I2C_OK) {
                te_resume(h->Te);
                h->Mouse = HidExtI2cFramesStart();
                h->TouchOn = (UCHAR)(h->Mouse != NULL);
                if (h->Mouse == NULL) r = I2C_ERR;
            }
        }
        if (r == I2C_OK && !Attach(h)) r = I2C_ERR;
        if (r != I2C_OK) {
            /* a bus that is not ready is tried again with the power kept */
            if (r != I2C_NOT_READY) ElanDown(h, FALSE);
            return r;
        }
        h->ResumePending = FALSE;
        h->RetryAt = h->Errors = 0;
        return I2C_OK;
    }
    r = PowerUp(h->Target, FALSE, &start);
    if (r != I2C_OK) return r;
    /* A listed panel is silent for a while: it is waited for before the first read. */
    if (h->Quirks & I2CQ_DELAY_WAKEUP_AFTER_RESUME) {
        struct i2cq_plan plan;

        i2cq_plan_of(h->Quirks, &plan);
        OsSleepMs(plan.resume_delay_ms);
        start = OsTimeMs();
    }
    r = WaitForPresence(h->Target, start);
    if (r != I2C_OK) {
        if (r != I2C_NOT_READY) PowerDown(h->Target);
        return r;
    }
    r = RegRead(h->Target, FALSE, h->DescReg, d, sizeof(d));
    if (r != I2C_OK) return r;
    if (!DescOk(d)) return I2C_ERR;
    SetDescriptor(h, d);
    r = HidStart(h);
    if (r == I2C_NOT_READY) return r;
    if (r == I2C_OK) {
        r = Bus->State(h->Target);
        if (r != I2C_OK) {
            if (h->Mouse != NULL) HidExtRemove(h->Mouse);
            h->Mouse = NULL;
            return r;
        }
    }
    if (r != I2C_OK || !Attach(h)) {
        Command(h, OP_SET_POWER, PWR_SLEEP);
        return I2C_ERR;
    }
    h->ResumePending = FALSE;
    h->RetryAt = h->Errors = 0;
    return I2C_OK;
}

static void RestartPending(void)
{
    int i;

    for (i = 0; i < NHid; ) {
        I2C_HID *h = Hids[i];
        int r = h->ResumePending ? RestartHid(h) : I2C_OK;

        if (r == I2C_OK || r == I2C_NOT_READY) i++;
#ifdef PLAT_HIDI_WDM
        else {
            h->ResumePending = FALSE;
            h->Suspended = TRUE;
#ifdef RDC_NT_STATUS
            h->StatusFault = TRUE;
#endif
            i++;
        }
#else
        else RemoveHid(i);
#endif
    }
}

#ifdef RDC_NT_CAL
/* Calibration follows the touch engine: one slot per status generation. A
 * device the firmware does not identify has no binding and no capture. */
static void CalSync(I2C_HID *h, ULONG now)
{
    NT_CAL_START start;
    char binding[RDCH_INI_ID_MAX + 1];
    void *context = NULL;

    if (!h->TouchOn || h->Mouse == NULL || h->StatusId == 0 || !h->StatusTouchKinds ||
        h->CalGeneration == h->StatusGeneration)
        return;
    if (!h->PathDone) {
        int length;

        if (h->PathTries && (LONG)(now - h->PathAt) < 0) return;
#ifdef PLAT_HIDI_WDM
        context = h->Context;
#endif
        length = HidiControllerPath(context, h->Controller, h->Addr, h->ControllerPath,
                                    sizeof(h->ControllerPath));
        if (length < 0 && ++h->PathTries < 30) {
            h->PathAt = now + 1000;
            return;
        }
        h->PathDone = 1;
        h->PathLength = length > 0 ? length : 0;
    }
    start.Id = h->StatusId;
    start.Generation = h->StatusGeneration;
    start.Kinds = h->StatusTouchKinds;
    start.Binding = h->PathLength &&
        rdch_bind_i2c(binding, sizeof(binding), h->Vid, h->Pid, h->Addr, 0,
                      h->ControllerPath, h->PathLength) ? binding : NULL;
    start.Protocol = start.Baud = 0;
    start.Required = FALSE;
    HidExtCalStart(h->Mouse, &start);
    h->CalGeneration = h->StatusGeneration;
}
#endif

void I2cHidService(void)
{
    int i;
    ULONG now, want = 0;

    RestartPending();
    now = OsTimeMs();
    for (i = 0; i < NHid; i++) {
        I2C_HID *h = Hids[i];
        BOOLEAN asserted;
        int r;

#ifdef PLAT_HIDI_WDM
        if (h->Suspended) continue;
#endif
        ExpireReset(h, now);
        if (h->ResumePending) continue;
#ifdef RDC_NT_CAL
        CalSync(h, now);
#endif
#ifdef RDC_WDM_PINCH
        /* Ctrl must time out even while the transport cannot deliver reports. */
        if (h->PtpOn && h->Mouse != NULL) PtpTick(h->Ptp, h->Mouse);
#endif
        if (Bus->State(h->Target) != I2C_OK) {
            /* the controller is away: nothing will report the key's release */
            if (h->Errors < KBD_RELEASE_ERRORS) ReadFailed(h);
            if (h->TouchModeAttempts) RestoreTouchMode(h, FALSE);
            continue;
        }
#ifndef RDC_WDM_PINCH
        if (h->PtpOn && h->Mouse != NULL) PtpTick(h->Ptp, h->Mouse);
#endif
        if (h->RetryAt != 0) {
            if ((LONG)(now - h->RetryAt) < 0) {
                if (h->TouchModeAttempts) RestoreTouchMode(h, FALSE);
                continue;
            }
            h->RetryAt = 0;
            h->Errors = 0;
            if (!h->Family) Command(h, OP_SET_POWER, PWR_ON);
        }
        r = Bus->Poll(h->Target, I2C_POLL_COLLECT, h->Buf, h->ReadLen);
        if (h->TouchModeAttempts)
            RestoreTouchMode(h, (BOOLEAN)(r != I2C_PENDING && r != I2C_NOT_READY));
        if (r == I2C_PENDING) {
            want = 2;
            continue;
        }
        if (r == I2C_NOT_READY) continue;
        if (r == I2C_OK) {
            Report(h, h->Buf, h->ReadLen);
        } else if (r != I2C_IDLE) {
            ReadFailed(h);
        }
        if (h->TouchModeAttempts) continue;
        if ((LONG)(now - h->NextPoll) < 0) continue;
        h->NextPoll = now + ((now - h->LastActive < 1000) ? 8 : 30);

        r = Bus->Gpio(h->Target, I2C_GPIO_INTERRUPT, &asserted);
        if (r == I2C_NOT_READY || (r == I2C_OK && !asserted)) continue;
        h->Signalled = (BOOLEAN)(r == I2C_OK);
        r = Bus->Poll(h->Target, I2C_POLL_START, h->Buf, h->ReadLen);
        if (r == I2C_NOT_READY) continue;
        if (r == I2C_PENDING || r == I2C_DEFERRED) {
            want = 2;
            if (r == I2C_DEFERRED) h->NextPoll = now;
        } else if (r == I2C_OK) {
            Report(h, h->Buf, h->ReadLen);
        } else {
            ReadFailed(h);
        }
        if (h->Errors > 50) {
            UsbLog(LOG_ERR, "i2c: %s does not answer, retrying in 2 s\n", h->Name);
            h->RetryAt = now + 2000;
            h->Errors = 0;
        }
    }
#ifdef RDC_NT_CAL
    NtCalTick();
#endif
    UsbPollWantMs = I2cHidCount != 0 ? (want ? want : 8) : 0;
}

void I2cHidClientSuspend(void)
{
    int i;

    for (i = 0; i < NHid; i++) {
        I2C_HID *h = Hids[i];

        SuspendDevice(h);
    }
    UsbPollWantMs = 0;
}

void I2cHidClientResume(void)
{
    int i;

    for (i = 0; i < NHid; i++) {
        /* A second resume can retry a device that stayed suspended. */
        if (!Hids[i]->Mouse && !Hids[i]->Kbd) Hids[i]->ResumePending = TRUE;
    }
    RestartPending();
}

void I2cHidStop(void)
{
    while (NHid != 0) {
        I2C_HID *h = Hids[--NHid];

        Bus->Poll(h->Target, I2C_POLL_DRAIN, NULL, 0);
        if (h->Family) {
            ReleaseInput(h);
            ElanDown(h, FALSE);
        } else {
            Command(h, OP_SET_POWER, PWR_SLEEP);
            ReleaseInput(h);
            Bus->Evaluate(h->Target, I2C_PS3, NULL);
        }
        FreeHid(h);
        Hids[NHid] = NULL;
    }
    UsbPollWantMs = 0;
    Bus = NULL;
}

#ifdef PLAT_HIDI_WDM
static I2C_HID *FindHid(void *Context, int *Index)
{
    int i;

    for (i = 0; i < NHid; i++) {
        if (Hids[i]->Context == Context) {
            *Index = i;
            return Hids[i];
        }
    }
    return NULL;
}

int I2cHidConnect(const I2C_BUS *Interface, int Controller, int Candidate, void *Context)
{
    int status = I2C_ERR;

    if (!I2cHidEnabled()) return I2C_DENIED;
    Bus = Interface;
    if (Candidate >= I2C_PROTOCOL) TryProtocol(Controller, Candidate, Context, &status);
    else TryTarget(Controller, Candidate, 0, Context, &status);
    if (status == I2C_OK) UsbPollWantMs = 8;
    return status;
}

BOOLEAN I2cHidHasPad(void *Context)
{
    int index;
    I2C_HID *h = FindHid(Context, &index);

    return (BOOLEAN)(h != NULL && h->PtpOn);
}

void I2cHidCapabilities(void *Context, BOOLEAN *Keyboard, BOOLEAN *Mouse)
{
    int index;
    I2C_HID *h = FindHid(Context, &index);

    *Keyboard = (BOOLEAN)(h != NULL && (h->HasKbd || h->TouchOn));
    *Mouse = (BOOLEAN)(h != NULL && (h->HasMouse || h->TouchOn));
}

void I2cHidDeviceSleep(void *Context)
{
    int index;
    I2C_HID *h = FindHid(Context, &index);

    if (h != NULL && !h->Suspended) {
        h->Suspended = TRUE;
        h->ResumePending = FALSE;
        SuspendDevice(h);
    }
}

void I2cHidDeviceWake(void *Context)
{
    int index;
    I2C_HID *h = FindHid(Context, &index);

    if (h != NULL && h->Suspended) {
        int r;

        h->Suspended = FALSE;
        h->ResumePending = TRUE;
        r = RestartHid(h);
        if (r != I2C_OK && r != I2C_NOT_READY) {
            h->ResumePending = FALSE;
            h->Suspended = TRUE;
#ifdef RDC_NT_STATUS
            h->StatusFault = TRUE;
#endif
        }
    }
}

void I2cHidDisconnect(void *Context, BOOLEAN PowerDown)
{
    int i, index;
    I2C_HID *h = FindHid(Context, &index);

    if (h == NULL) return;
    if (PowerDown) {
        h->Stopping = TRUE;
        I2cHidDeviceSleep(Context);
        /* a panel that kept its power to sleep, or whose restart failed, is powered off now */
        if (h->Family) ElanDown(h, FALSE);
    }
    FreeHid(h);
    for (i = index; i + 1 < NHid; i++) Hids[i] = Hids[i + 1];
    Hids[--NHid] = NULL;
}
#endif

int I2cHidDescribeDevice(int Index, char *Buf, int Size)
{
    if (Index >= 0 && Index < NHid) {
        I2C_HID *h = Hids[Index];
        return UsbFormat(Buf, Size, "I2CHID %d %s addr=%02x reg=%04x vid=%04x pid=%04x mouse=%u kind=%u kbd=%u "
                         "maxin=%u reports=%u fast=%u ptp=%u shortkbd=%u", Index, h->Name, h->Addr, h->DescReg, h->Vid, h->Pid,
                         h->HasMouse || h->TouchOn, h->ML.Kind, h->HasKbd, h->MaxIn, h->Reports, h->Fast, h->PtpOn,
                         h->ShortKeyboardReports);
    }
    return 0;
}

BOOLEAN I2cHidDeviceInfo(int Index, UCHAR *Kind, char *Name, int NameSize,
                         char *Detail, int DetailSize)
{
    if (Index >= 0 && Index < NHid) {
        I2C_HID *h = Hids[Index];
        const char *what;
        if (h->Family) {
            *Kind = 2;
            UsbFormat(Name, NameSize, "ELAN touch screen");
            UsbFormat(Detail, DetailSize, "ELAN I2C protocol, address %02X on %s, firmware %04X, %u reports received",
                      h->Addr, h->ControllerName, h->FwVersion, h->Reports);
            return TRUE;
        }
        if (h->TouchOn)
            what = HidExtTouchScreenContacts(h->Mouse) ? "I2C touch screen" : "I2C pen";
        else if (!h->HasMouse)
            what = "Keyboard";
        else if (h->PtpOn)
            what = "Precision touch pad";
        else if (h->ML.Kind == HID_PTR_TOUCHPAD)
            what = "Touch pad";
        else if (h->ML.App == 0x000D0004 || (h->HasMouse2 && h->ML2.App == 0x000D0004))
            what = "I2C touch screen";
        else if (h->ML.App == 0x000D0002 || (h->HasMouse2 && h->ML2.App == 0x000D0002))
            what = "I2C pen";
        else
            what = h->ML.X.Relative ? "Touch pad (mouse mode)" : "Absolute pointer";
        *Kind = 2;
        UsbFormat(Name, NameSize, "%s%s %04X:%04X", what, (h->HasMouse || h->TouchOn) && h->HasKbd ? " + keyboard" : "", h->Vid,
                  h->Pid);
        UsbFormat(Detail, DetailSize, "HID over I2C, address %02X on %s, %s mode\nHID descriptor register %04X, "
                  "version %04X, reports up to %u bytes, %u reports received", h->Addr,
                  h->ControllerName, h->Fast ? "fast (400 kHz)" : "standard (100 kHz)",
                  h->DescReg, h->Ver, h->MaxIn - 2, h->Reports);
        return TRUE;
    }
    return FALSE;
}
