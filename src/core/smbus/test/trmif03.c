/* SPDX-License-Identifier: GPL-2.0-only */
/* Host fixtures for the RMI4 F03 transport (record 0027, section 10). The
 * scripted F03 function follows Linux v6.12 drivers/input/rmi4/rmi_f03.c for
 * its query and output buffers; the TrackPoint behind it answers the commands
 * of Linux v6.12 drivers/input/mouse/trackpoint.c, as the tpstick model does.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../../ps2/ps2.h"
#include "../../ps2/tpoint.h"
#include "../rmif03.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

#define F03_QUERY 0x10
#define F03_DATA  0x20

enum phase { CMD, PREFIX, WRITE_LOC, WRITE_VALUE, TOGGLE_LOC, TOGGLE_MASK };

typedef struct _DEV {
    /* RMI side */
    UCHAR Query[8];
    UCHAR Fifo[128];
    unsigned Head, Count;
    unsigned PerRead;         /* bytes per output buffer read, 0: the queue length */
    unsigned QueueLength;
    unsigned ReadFailAt, WriteFailAt, Reads, Writes, Waits;
    unsigned Tick;            /* the least a wait takes */
    unsigned ReadMs;          /* a read of the output buffers takes this long */
    unsigned LateDisable;     /* the n-th Disable is answered during the next wait */
    BOOLEAN Late;
    UCHAR ErrorFlag;          /* set on the next byte placed in a buffer ... */
    unsigned FlagSkip;        /* ... after this many */
    /* PS/2 side */
    UCHAR Reg[256], Variant, Firmware, Location;
    UCHAR Sent[256];
    unsigned SentCount, Disables, Enables, Defaults;
    unsigned ResendAt, ResendCount; /* answer FE to bytes ResendAt.. (1-based), this many */
    unsigned DropAt;          /* the n-th byte goes unanswered and unheard */
    BOOLEAN MotionAtDisable;  /* a motion packet ahead of every Disable's ACK */
    unsigned MuteAt;          /* the n-th byte is heard, its answer is lost */
    BOOLEAN Muted;
    unsigned FloodAt;         /* the n-th byte's answer comes behind seven motion bytes */
    unsigned MotionAfter;     /* 08 FA 09 queued behind the answer to the n-th byte */
    unsigned MoveAt;          /* a reporting stick moves (08 FA 09) as the n-th byte arrives */
    unsigned DropDefaults;    /* Set Defaults that never reach the stick */
    unsigned EnableUnacked;   /* Enables that are taken but whose ACK is lost */
    BOOLEAN PacketAtEnable;   /* a packet and a half in the same read as Enable's ACK */
    BOOLEAN Babble;           /* a motion packet on every buffer read, Disable or not ... */
    unsigned BabbleUntil;     /* ... up to this time, 0: for ever */
    unsigned FlagAtDisable;   /* the n-th Disable's answer is flagged ... */
    BOOLEAN FlagExtra;        /* ... in an extra byte ahead of FA, else the FA itself */
    BOOLEAN ExtraIdByte;      /* read-ID answered with one byte too many */
    unsigned FlagAt;          /* the n-th byte's answer is flagged */
    unsigned NoValueAt;       /* the n-th byte, a read location: acknowledged, no value */
    unsigned FcAt;            /* answer FC to the n-th command byte (1-based) */
    unsigned DropEnable;      /* Enables left unanswered */
    unsigned DropAll;         /* every byte from the n-th on unanswered */
    unsigned StaleAfterDisable; /* motion bytes, the first FA, queued behind the first F5 */
    BOOLEAN Streaming;
    BOOLEAN Remote;          /* Enable is acknowledged and nothing streams until F6 */
    enum phase Phase;
    /* The pad's side: with NeedListen the buffers fill only while F03's
       interrupt is on and behind a read of the interrupt status. */
    BOOLEAN NeedListen, Listening, Fresh, ListenFails, ListenFailsOnce;
    BOOLEAN FailAfterReset;  /* the first buffer read behind the reset fails */
    BOOLEAN DeadUntilReset;  /* the stick hears nothing but a reset */
    unsigned BatAfter, BatDue; /* the self test's reply comes this long behind the FA */
    BOOLEAN EarlyByte;       /* a byte sent during the self test breaks it */
    unsigned Attends, AttendFailAt; /* the n-th status read, and each later one, fails */
    unsigned AttendFailOnceAt;      /* the n-th status read alone fails */
} DEV;

static void Put(DEV *D, UCHAR Byte)
{
    if (D->Muted) return;
    if (D->Count < COUNT(D->Fifo)) {
        D->Fifo[(D->Head + D->Count) % COUNT(D->Fifo)] = Byte;
        ++D->Count;
    }
}

static void PowerOn(DEV *D)
{
    memset(D->Reg, 0, sizeof(D->Reg));
    D->Reg[0x4A] = 0x80;
    D->Reg[0x60] = 0x61;
    D->Reg[TP_EXT_BTN] = 0x33;
}

static void Odd(DEV *D)
{
    Put(D, 0x08);
    Put(D, 0xFA);
    Put(D, 0x09);
}

static void StickByte(DEV *D, UCHAR Byte)
{
    D->Sent[D->SentCount++ % COUNT(D->Sent)] = Byte;
    if (D->BatDue) {
        D->EarlyByte = TRUE;
        return;
    }
    if (D->DeadUntilReset) {
        if (Byte == 0xFF) {
            D->DeadUntilReset = FALSE;
            D->Phase = CMD;
            Put(D, 0xFA);
            if (D->BatAfter) {
                D->BatDue = D->Waits + D->BatAfter;
            } else {
                Put(D, 0xAA);
                Put(D, 0x00);
            }
        }
        return;
    }
    if (D->DropAll && D->SentCount >= D->DropAll) return;
    if (D->MoveAt == D->SentCount && D->Streaming) Odd(D);
    if (D->FloodAt == D->SentCount) {
        unsigned i;

        for (i = 0; i < 7; ++i) Put(D, 0x08);
    }
    if (D->DropAt && D->SentCount == D->DropAt) return;   /* lost: the stick keeps its state */
    if (D->FcAt && D->SentCount == D->FcAt) {
        Put(D, 0xFC);
        D->Phase = CMD;                          /* the refused command is over */
        return;
    }
    if (D->ResendCount && D->SentCount >= D->ResendAt && D->SentCount < D->ResendAt + D->ResendCount) {
        Put(D, 0xFE);
        return;
    }
    switch (D->Phase) {
    case CMD:
        if (Byte == 0xE1) {
            if (!D->Variant) {
                Put(D, 0xFE);
                return;
            }
            Put(D, 0xFA);
            Put(D, D->Variant);
            Put(D, D->Firmware);
            if (D->ExtraIdByte) Put(D, 0x55);
        } else if (Byte == 0xE2) {
            D->Phase = PREFIX;
            Put(D, 0xFA);
        } else if (Byte == 0xF5) {
            ++D->Disables;
            if (D->FlagAtDisable == D->Disables) {
                D->ErrorFlag = 0x40;
                if (D->FlagExtra) Put(D, 0x08);
            }
            if (D->MotionAtDisable) {
                Put(D, 0x08);
                Put(D, 0x02);
                Put(D, 0x00);
            }
            if (D->LateDisable == D->Disables) D->Late = TRUE; else Put(D, 0xFA);
            if (D->Disables == 1) {
                unsigned i;

                for (i = 0; i < D->StaleAfterDisable; ++i) Put(D, (UCHAR)(i == 0 ? 0xFA : 0x08));
            }
            D->Streaming = FALSE;
        } else if (Byte == 0xF4) {
            ++D->Enables;
            if (D->DropEnable) {
                --D->DropEnable;
                return;
            }
            D->Streaming = (BOOLEAN)!D->Remote;
            if (D->EnableUnacked) {
                --D->EnableUnacked;
                return;
            }
            Put(D, 0xFA);
            if (D->PacketAtEnable) {
                Odd(D);
                Put(D, 0x18);
            }
        } else if (Byte == 0xF6) {
            ++D->Defaults;
            if (D->DropDefaults) {
                --D->DropDefaults;
                return;
            }
            Put(D, 0xFA);
            D->Streaming = FALSE;
            D->Remote = FALSE;
        } else {
            Put(D, 0xFE);
        }
        break;
    case PREFIX:
        D->Phase = CMD;
        if (Byte == 0x81) {
            D->Phase = WRITE_LOC;
        } else if (Byte == 0x47) {
            D->Phase = TOGGLE_LOC;
        } else {
            Put(D, 0xFA);
            if (D->NoValueAt != D->SentCount) Put(D, D->Reg[Byte]);
            return;
        }
        Put(D, 0xFA);
        break;
    case WRITE_LOC:
    case TOGGLE_LOC:
        D->Location = Byte;
        D->Phase = D->Phase == WRITE_LOC ? WRITE_VALUE : TOGGLE_MASK;
        Put(D, 0xFA);
        break;
    case WRITE_VALUE:
        D->Reg[D->Location] = Byte;
        D->Phase = CMD;
        Put(D, 0xFA);
        break;
    case TOGGLE_MASK:
        D->Reg[D->Location] ^= Byte;
        D->Phase = CMD;
        Put(D, 0xFA);
        break;
    }
}

static void Stick(DEV *D, UCHAR Byte)
{
    D->Muted = (BOOLEAN)(D->MuteAt == D->SentCount + 1);
    if (D->FlagAt == D->SentCount + 1) D->ErrorFlag = 0x80;
    StickByte(D, Byte);
    D->Muted = FALSE;
    if (D->MotionAfter == D->SentCount) Odd(D);
}

static void Fill(DEV *D, wh_u8 *Buffer, wh_u8 Length)
{
    unsigned i, n = D->PerRead ? D->PerRead : D->QueueLength;

    memset(Buffer, 0, Length);
    if (D->NeedListen && (!D->Listening || !D->Fresh)) return;
    D->Fresh = FALSE;
    for (i = 0; i + 1 < Length && n && D->Count; i += 2, --n) {
        Buffer[i] = 0x01;
        if (D->ErrorFlag && D->FlagSkip) {
            --D->FlagSkip;
        } else {
            Buffer[i] |= D->ErrorFlag;
            D->ErrorFlag = 0;
        }
        Buffer[i + 1] = D->Fifo[D->Head];
        D->Head = (D->Head + 1) % COUNT(D->Fifo);
        --D->Count;
    }
}

static int BusRead(void *Ctx, wh_u16 Address, wh_u8 *Buffer, wh_u8 Length)
{
    DEV *d = (DEV *)Ctx;
    unsigned i;

    ++d->Reads;
    if (d->ReadFailAt && d->Reads == d->ReadFailAt) return -1;
    if (d->FailAfterReset && !d->DeadUntilReset) { d->FailAfterReset = FALSE; return -1; }
    if (d->Waits > 60000) return -1;             /* a planted fault that never ends */
    if (d->Babble && Address == F03_DATA + RMIF03_OB_OFFSET && d->Count < 3 &&
        (!d->BabbleUntil || d->Waits < d->BabbleUntil)) {
        Put(d, 0x08);
        Put(d, 0x01);
        Put(d, 0x00);
    }
    memset(Buffer, 0, Length);
    if (Address >= F03_QUERY && Address < F03_QUERY + sizeof(d->Query)) {
        for (i = 0; i < Length && (unsigned)(Address - F03_QUERY) + i < sizeof(d->Query); ++i)
            Buffer[i] = d->Query[Address - F03_QUERY + i];
        return 0;
    }
    if (Address != F03_DATA + RMIF03_OB_OFFSET) return -1;
    Fill(d, Buffer, Length);
    d->Waits += d->ReadMs;
    return 0;
}

static int BusWrite(void *Ctx, wh_u16 Address, wh_u8 Byte)
{
    DEV *d = (DEV *)Ctx;

    ++d->Writes;
    if (Address != F03_DATA) return -1;
    if (d->Writes == d->WriteFailAt) return -1;
    Stick(d, Byte);
    return 0;
}

static void BusWait(void *Ctx, wh_u32 Ms)
{
    DEV *d = (DEV *)Ctx;

    if (Ms < d->Tick) Ms = d->Tick;
    d->Waits += Ms;
    if (d->BatDue && d->Waits >= d->BatDue) {
        d->BatDue = 0;
        Put(d, 0xAA);
        Put(d, 0x00);
    }
    if (d->Late) {
        d->Late = FALSE;
        Put(d, 0xFA);
    }
}

/* The clock wraps during the first quiesce. */
static wh_u32 BusNow(void *Ctx)
{
    return 0xFFFFFFE0UL + ((DEV *)Ctx)->Waits;
}

static const RMIF03_BUS Bus = { 0, BusRead, BusWrite, BusWait, BusNow };

static int BusListen(void *Ctx, int On)
{
    DEV *d = (DEV *)Ctx;

    if (d->ListenFails) return -1;
    if (d->ListenFailsOnce) { d->ListenFailsOnce = FALSE; return -1; }
    d->Listening = (BOOLEAN)(On != 0);
    return 0;
}

static int BusAttend(void *Ctx, wh_u32 *Bits)
{
    DEV *d = (DEV *)Ctx;

    if (d->AttendFailAt && ++d->Attends >= d->AttendFailAt) return -1;
    if (d->AttendFailOnceAt && !--d->AttendFailOnceAt) return -1;
    d->Fresh = TRUE;
    *Bits = 0x80;
    return 0;
}

int UsbFormat(char *Buf, int Size, const char *Fmt, ...)
{
    va_list ap;
    int n;

    if (Size <= 0) return 0;
    va_start(ap, Fmt);
    n = _vsnprintf(Buf, Size, Fmt, ap);
    va_end(ap);
    if (n < 0 || n >= Size) n = Size - 1;
    Buf[n] = 0;
    return n;
}

static unsigned Checks, Failures;

static void Check(int Result, const char *Name)
{
    ++Checks;
    if (!Result) {
        ++Failures;
        printf("FAIL %s\n", Name);
    }
}

static void Device(DEV *D, UCHAR Variant)
{
    memset(D, 0, sizeof(*D));
    D->Query[0] = 0x11;          /* one device, one query byte per device */
    D->Query[1] = 7;             /* seven output buffers */
    D->QueueLength = 7;
    D->Variant = Variant;
    D->Firmware = 0x0E;
    PowerOn(D);
}

static int Open(RMIF03 *F, DEV *D)
{
    RMIF03_BUS bus = Bus;

    bus.Ctx = D;
    D->SentCount = 0;
    if (RmiF03Init(F, &bus, F03_QUERY, F03_DATA, 0)) return -1;
    return RmiF03Take(F, NULL, 0);
}

static void Packet(DEV *D, int Dx, int Dy, int Buttons)
{
    Put(D, (UCHAR)(0x08 | Buttons | (Dx < 0 ? 0x10 : 0) | (Dy < 0 ? 0x20 : 0)));
    Put(D, (UCHAR)Dx);
    Put(D, (UCHAR)Dy);
}

/* What the attention path reads from the output buffers now. */
static int Attend(RMIF03 *F, DEV *D, UCHAR *Out, int Max)
{
    wh_u8 obs[RMIF03_QUEUE_MAX * RMIF03_OB_SIZE];

    Fill(D, obs, F->ObLength);
    return RmiF03Attention(F, obs, F->ObLength, Out, Max);
}

static void Query(void)
{
    RMIF03 f;
    DEV d;
    RMIF03_BUS bus = Bus;

    bus.Ctx = &d;
    Device(&d, 1);
    Check(!RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0) && f.Devices == 1 && f.QueueLength == 7 &&
          f.ObLength == 14, "query 2 gives the queue length");
    Check(RmiF03Io(&f) == NULL && !RmiF03Streaming(&f), "no transport before take");
    Device(&d, 1);
    d.Query[0] = 0x00;
    Check(!RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0) && f.Devices == 1 && f.QueueLength == 7,
          "no second query: one device, seven buffers");
    Device(&d, 1);
    d.Query[0] = 0x12;
    d.Query[1] = 0x0F;
    Check(!RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0) && f.Devices == 2 && f.QueueLength == 15 &&
          f.ObLength == 30, "two devices, fifteen buffers");
    Device(&d, 1);
    d.Query[1] = 0x10;
    Check(RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0) != 0, "an empty queue cannot open");
    Device(&d, 1);
    d.ReadFailAt = 1;
    Check(RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0) != 0, "query bus error");
    Device(&d, 1);
    d.ReadFailAt = 2;
    Check(RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0) != 0, "second query bus error");
}

static void Take(void)
{
    static const UCHAR InFlight[] = { 0x01, 0x08, 0x01, 0x05, 0x01, 0xFA, 0x00, 0x00 };
    RMIF03 f;
    DEV d;
    RMIF03_BUS bus = Bus;
    unsigned i;

    bus.Ctx = &d;
    Device(&d, 1);
    Put(&d, 0xAA);
    Put(&d, 0x00);
    Check(!Open(&f, &d) && d.Count == 0 && f.Stray == 2 && RmiF03Io(&f) != NULL,
          "take drains the AA 00 announcement");
    Device(&d, 1);
    for (i = 0; i < 20; ++i) Put(&d, 0x08);
    Check(!Open(&f, &d) && d.Count == 0 && f.Stray == 20, "take drains every pending buffer");
    Device(&d, 1);
    Check(!RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0), "init before an in-flight read");
    Check(!RmiF03Take(&f, InFlight, sizeof(InFlight)) && f.Stray == 3,
          "an in-flight read's bytes go to the transport, counted and dropped");
    Device(&d, 1);
    Check(!RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0), "init before a failing take");
    d.Waits = 70000;                             /* every read fails */
    Check(RmiF03Take(&f, NULL, 0) != 0 && RmiF03Io(&f) == NULL, "take bus error");
}

static void Configure(void)
{
    unsigned variant;
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;
    char line[64];

    memset(&s, 0, sizeof(s));
    for (variant = TP_VARIANT_IBM; variant <= TP_VARIANT_JYT_NDT; ++variant) {
        Device(&d, (UCHAR)variant);
        Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT &&
              info.Variant == variant && info.Firmware == 0x0E, "read-ID over F03 per variant");
        Check(RmiF03Streaming(&f) && RmiF03Io(&f) == NULL && d.Disables == 2 && d.Enables == 1 &&
              d.Streaming, "quiesce with two Disables, give back after Enable's ACK");
    }
    Device(&d, 1);
    d.PerRead = 1;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT,
          "replies split over single buffers");
    TpDescribe(&info, line, sizeof(line));
    Check(!strcmp(line, "TrackPoint, variant IBM, firmware 0e"), "described in the evidence");
    Device(&d, 0x00);
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && info.Variant == 0 &&
          f.Reason == RMIF03_REASON_NO_ID && RmiF03Streaming(&f), "no read-ID: plain motion");
    Device(&d, 0x00);
    d.Remote = TRUE;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && d.Streaming,
          "no read-ID: a stick left in remote mode streams again");
    Device(&d, TP_VARIANT_IBM);
    d.ExtraIdByte = TRUE;
    d.Reg[TP_EXT_BTN] = 0x13;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && info.Buttons == 0x13 &&
          f.Stray >= 1, "a reply left unread does not answer the next command");
}

static void Registers(void)
{
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;

    Device(&d, TP_VARIANT_IBM);
    d.Reg[0x2D] = 0x01;
    d.Reg[0x57] = 0x33;
    memset(&s, 0, sizeof(s));
    TpSetting(&s, TP_SET_SENSITIVITY, 0xC0, 0);
    TpSetting(&s, TP_SET_SPEED, 0x90, 0);
    TpSetting(&s, TP_SET_PRESS_SELECT, 1, 0);
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && info.Applied == 3,
          "settings over F03");
    Check(d.Reg[0x4A] == 0xC0 && d.Reg[0x60] == 0x90 && d.Reg[0x2C] == 1 && d.Reg[0x2D] == 0 &&
          d.Reg[0x57] == 0x33, "registers set, safety applied, absent values kept");
    Check(info.Buttons == 0x33 && TpHasMiddle(&info), "button information over F03");

    Device(&d, TP_VARIANT_SYNAPTICS);
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT &&
          d.Reg[0x4A] == 0xC0 && d.Reg[0x60] == 0x61 && d.Reg[0x2C] == 1,
          "limited variant over F03 keeps speed");
}

static void Quiesce(void)
{
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;

    memset(&s, 0, sizeof(s));
    Device(&d, TP_VARIANT_IBM);
    d.StaleAfterDisable = 5;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && d.Disables == 2,
          "a stale motion byte equal to FA behind the first Disable is discarded");
    Check(f.Stray >= 5 && d.Waits >= RMIF03_QUIET_MS, "the stale bytes counted, the quiet time waited");
    /* a lost first Disable while the stick idles through the quiet window;
       it moves again during the second exchange: a second round */
    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open with a reporting stick");
    d.Streaming = TRUE;
    d.DropAt = 1;
    d.MoveAt = 2;
    Check(RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && f.Busy == 1 && d.Disables == 3,
          "motion during the second exchange: the next round is accepted");
    /* a stick that keeps reporting: no round accepted, no register touched */
    Device(&d, TP_VARIANT_IBM);
    d.MotionAtDisable = TRUE;
    d.Reg[0x2D] = 0x01;
    TpSetting(&s, TP_SET_SENSITIVITY, 0xC0, 0);
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED &&
          f.Reason == RMIF03_REASON_BUSY && (info.Start & TP_START_FAILED) && info.Variant == 0,
          "a stream never proven silent fails the transaction and the reopen");
    Check(d.Disables == 3 * 2 * RMIF03_QUIESCE_ROUNDS && d.Defaults == 1 && f.Reopens == 1 &&
          d.Reg[0x4A] == 0x80 && d.Reg[0x2D] == 0x01 && d.Enables == 0 && !RmiF03Streaming(&f) &&
          !RmiF03Quiet(&f), "no register changed, no Enable without proven silence");
    /* motion that never stops: each drain gives up its round at the deadline */
    memset(&s, 0, sizeof(s));
    TpSetting(&s, TP_SET_SENSITIVITY, 0xC0, 0);
    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open with a babbling stick");
    d.Babble = TRUE;
    Check(RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && f.Reason == RMIF03_REASON_BUSY &&
          f.Busy == 3 * RMIF03_QUIESCE_ROUNDS && d.Disables == 3 * RMIF03_QUIESCE_ROUNDS,
          "continuous motion: every drain ends at its deadline");
    Check(d.Waits >= (3 * RMIF03_QUIESCE_ROUNDS + 1) * RMIF03_DRAIN_MS &&
          d.Waits < (3 * RMIF03_QUIESCE_ROUNDS + 1) * RMIF03_DRAIN_MS + 100 &&
          d.Reg[0x4A] == 0x80, "the deadline bounds the wait, no register changed");
    /* the time of the transfers counts: fewer reads, the same deadline */
    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open with a babbling stick on a slow bus");
    d.Babble = TRUE;
    d.ReadMs = 20;
    Check(RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && f.Reason == RMIF03_REASON_BUSY &&
          d.Waits < (3 * RMIF03_QUIESCE_ROUNDS + 1) * (RMIF03_DRAIN_MS + 50),
          "the deadline of a drain includes its transfers");
    /* silence that would be proven only after the deadline */
    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open with a stick that stops late");
    d.Babble = TRUE;
    d.BabbleUntil = RMIF03_DRAIN_MS - 20;
    Check(RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && f.Busy == 1 && d.Disables == 3,
          "a quiet window that ends after the deadline gives up the round");
    /* a clock tick longer than the quiet window: the read after it counts */
    Device(&d, TP_VARIANT_IBM);
    d.Tick = 55;
    d.LateDisable = 1;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && d.Disables == 2 &&
          f.Stray == 1, "a coarse clock: an answer that comes within the tick is not silence");
    /* a flagged buffer in the second exchange: the next round */
    Device(&d, TP_VARIANT_IBM);
    d.FlagAtDisable = 2;
    d.FlagExtra = TRUE;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && f.Busy == 1 &&
          d.Disables == 4 && f.WireErrors == 1, "a flagged byte beside the FA rejects the round");
    Device(&d, TP_VARIANT_IBM);
    d.FlagAtDisable = 2;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && f.Busy == 1 &&
          d.Disables == 4 && f.WireErrors == 1, "a flagged FA rejects the round");
}

static void Interleaved(void)
{
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;
    const PS2PAD_IO *io;

    memset(&s, 0, sizeof(s));
    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open for interleaving");
    io = RmiF03Io(&f);
    Put(&d, 0x08);
    Put(&d, 0x01);
    Check(io->Send(io->Ctx, 0xE1) && f.Stray == 2, "bytes before an ACK are counted and dropped");
    Check(io->Read(io->Ctx, 50) == 1 && io->Read(io->Ctx, 50) == 0x0E, "the reply after them");
    Check(RmiF03Attention(&f, (const wh_u8 *)"\x01\x08", 2, (UCHAR *)&info, 1) == 0,
          "no bytes for the stick while the transport owns the stream");
}

static void Stream(void)
{
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;
    UCHAR out[RMIF03_STREAM_MAX];
    int n;

    memset(&s, 0, sizeof(s));
    TpSetting(&s, TP_SET_SENSITIVITY, 0xC0, 0);
    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT, "stream set-up");
    Packet(&d, 5, -3, 1);
    n = Attend(&f, &d, out, (int)sizeof(out));
    Check(n == 3 && out[0] == 0x29 && out[1] == 5 && out[2] == 0xFD, "motion reaches the stick decoder");
    Packet(&d, -86, 0, 0);                       /* first byte 0x18, second AA */
    n = Attend(&f, &d, out, (int)sizeof(out));
    Check(n == 3 && out[1] == 0xAA && !RmiF03ReplayPending(&f), "AA inside a packet is motion");
    Put(&d, 0xAA);
    Put(&d, 0x01);
    Put(&d, 0x00);
    n = Attend(&f, &d, out, (int)sizeof(out));
    Check(n == 3 && out[0] == 0xAA && !RmiF03ReplayPending(&f), "AA not followed by 00 is a packet");
    /* the stick was reset: AA 00, then its bytes before the replay */
    PowerOn(&d);
    d.Streaming = FALSE;
    Put(&d, 0xAA);
    Put(&d, 0x00);
    Put(&d, 0x08);
    n = Attend(&f, &d, out, (int)sizeof(out));
    Check(n == 0 && RmiF03ReplayPending(&f) && f.Replays == 1, "a reset reply asks for the replay");
    Packet(&d, 1, 1, 0);
    n = Attend(&f, &d, out, (int)sizeof(out));
    Check(n == 0, "no feed until the worker replays");
    /* step 5 from the worker: take with the in-flight read, set-up, give back */
    Check(!RmiF03Take(&f, NULL, 0) && !RmiF03ReplayPending(&f) && d.Count == 0, "take after the reset");
    Check(RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && d.Reg[0x4A] == 0xC0 &&
          RmiF03Streaming(&f), "the settings are replayed after a reset");
}

static void GiveBacks(void)
{
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;
    UCHAR out[RMIF03_STREAM_MAX];
    int n;

    memset(&s, 0, sizeof(s));
    /* 08 FA 09 queued when the give-back would start: FA is a payload byte
       and 09 looks like a first byte, so only the quiesce may drain them */
    Device(&d, TP_VARIANT_IBM);
    d.PerRead = 1;
    d.MotionAfter = 11;                          /* behind the last safety read */
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && d.Disables == 4 &&
          d.Enables == 1 && info.Variant == TP_VARIANT_IBM, "queued motion: the give-back waits for a quiesce");
    d.PerRead = 0;
    Packet(&d, 1, 2, 0);
    n = Attend(&f, &d, out, (int)sizeof(out));
    Check(n == 3 && out[0] == 0x08 && out[1] == 1 && out[2] == 2 && f.Pos == 0,
          "the decoder starts at a packet boundary");
    /* the same behind a failed read-ID */
    Device(&d, TP_VARIANT_IBM);
    d.PerRead = 1;
    d.FcAt = d.MotionAfter = 3;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && d.Disables == 4 &&
          f.Reason == RMIF03_REASON_NO_ID, "a failed transaction quiesces before the give-back");
    d.PerRead = 0;
    Packet(&d, -1, 0, 1);
    n = Attend(&f, &d, out, (int)sizeof(out));
    Check(n == 3 && out[0] == 0x19 && out[1] == 0xFF && out[2] == 0, "no byte before the packet");
    /* motion that arrives with Enable's own acknowledgement is not lost */
    Device(&d, TP_VARIANT_IBM);
    d.PacketAtEnable = TRUE;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT, "motion right behind Enable's ACK");
    Put(&d, 0x02);
    Put(&d, 0x03);
    n = Attend(&f, &d, out, (int)sizeof(out));
    Check(n == 6 && out[0] == 0x08 && out[1] == 0xFA && out[2] == 0x09 && out[3] == 0x18 &&
          out[4] == 2 && out[5] == 3 && f.Pos == 0, "the motion behind the ACK reaches the decoder whole");
}

/* After an interruption: no byte reaches the stick again in this boot. */
static void Quiet(RMIF03 *F, DEV *D, TP_INFO *Info, const TP_SETTINGS *S, unsigned Sent, const char *Name)
{
    static const UCHAR Reset[14] = { 0x01, 0xAA, 0x01, 0x00 };
    RMIF03_BUS bus = Bus;
    UCHAR out[RMIF03_STREAM_MAX];
    unsigned reads;
    TP_INFO info;

    Check(RmiF03Quiet(F) && !RmiF03Streaming(F) && RmiF03Io(F) == NULL && D->SentCount == Sent &&
          (Info->Start & TP_START_FAILED), Name);
    /* a later reset reply, and the replay it would ask for */
    Check(RmiF03Attention(F, Reset, sizeof(Reset), out, (int)sizeof(out)) == 0 && !RmiF03ReplayPending(F),
          "a reset reply asks a quiet F03 for no replay");
    Check(RmiF03Take(F, NULL, 0) != 0 && RmiF03Configure(F, &info, S) == RMIF03_FAILED && D->SentCount == Sent,
          "no byte at a later reset reply");
    /* resume, or the driver unloaded and loaded again: the host keeps the mark */
    bus.Ctx = D;
    reads = D->Reads;
    Check(RmiF03Init(F, &bus, F03_QUERY, F03_DATA, (wh_u8)RmiF03Quiet(F)) != 0 && RmiF03Quiet(F) &&
          F->Reason == RMIF03_REASON_QUIET && RmiF03Take(F, NULL, 0) != 0 && D->SentCount == Sent &&
          D->Reads == reads, "no traffic after a restart with the mark");
    /* the next boot starts without it, the stick powered up again */
    D->Phase = CMD;
    D->DropAt = D->MuteAt = D->FcAt = D->FloodAt = D->FlagAt = D->NoValueAt = 0;
    D->ReadFailAt = D->WriteFailAt = 0;
    D->ResendCount = 0;
    D->Count = 0;
    Check(!Open(F, D) && RmiF03Configure(F, &info, S) == RMIF03_TRACKPOINT && !RmiF03Quiet(F),
          "a new boot opens F03 again");
}

/* The bytes of the set-up below: F5 F5 E1, E2 4B, three safety reads (6 to
 * 11), E2 81 4A C0 (12 to 15), E2 81 60 90 (16 to 19). */
static void Interruptions(void)
{
    static const struct {
        unsigned At;
        const char *Name;
    } Positions[] = {
        { 4, "E2 of a read" }, { 5, "a read location" }, { 12, "E2 of a write" }, { 13, "the write operation" },
        { 14, "the write location" }, { 15, "the write value" }
    };
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;
    unsigned i;

    memset(&s, 0, sizeof(s));
    TpSetting(&s, TP_SET_SENSITIVITY, 0xC0, 0);
    TpSetting(&s, TP_SET_SPEED, 0x90, 0);
    for (i = 0; i < COUNT(Positions); ++i) {
        /* the byte never reached the stick */
        Device(&d, TP_VARIANT_IBM);
        d.DropAt = Positions[i].At;
        Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED &&
              f.Reason == RMIF03_REASON_NO_ACK && d.Enables == 0 && d.Defaults == 0, Positions[i].Name);
        Quiet(&f, &d, &info, &s, Positions[i].At, "a byte that never arrived leaves F03 quiet");
        /* the byte arrived and its acknowledgement was lost */
        Device(&d, TP_VARIANT_IBM);
        d.MuteAt = Positions[i].At;
        Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED &&
              f.Reason == RMIF03_REASON_NO_ACK && d.Enables == 0 && d.Defaults == 0, Positions[i].Name);
        Quiet(&f, &d, &info, &s, Positions[i].At, "a lost acknowledgement leaves F03 quiet");
    }

    /* a lost final acknowledgement: the write may have taken effect */
    Device(&d, TP_VARIANT_IBM);
    d.MuteAt = 15;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && info.Applied == 0 &&
          info.Uncertain == TP_SET_SENSITIVITY + 1 && d.Reg[0x4A] == 0xC0 && d.Reg[0x60] == 0x61,
          "a lost final ACK: the write is uncertain, nothing follows it");
    Check(info.Variant == TP_VARIANT_IBM && info.Buttons == 0x33, "the identity stays in the evidence");

    /* a failure after a successful write */
    Device(&d, TP_VARIANT_IBM);
    d.DropAt = 18;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && info.Applied == 1 &&
          info.Uncertain == 0 && d.Reg[0x4A] == 0xC0 && d.Reg[0x60] == 0x61,
          "the write before the failure stays and is counted");
    Quiet(&f, &d, &info, &s, 18, "an interrupted second write leaves F03 quiet");

    /* the output buffers overflow while the address acknowledgement is owed */
    Device(&d, TP_VARIANT_IBM);
    d.FloodAt = 14;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED &&
          f.Reason == RMIF03_REASON_OVERFLOW && f.Overflows == 1, "an overflow ends the transaction");
    Quiet(&f, &d, &info, &s, 14, "an overflow during an address leaves F03 quiet");

    /* transmit, receive and flagged-buffer errors, and a refusal */
    Device(&d, TP_VARIANT_IBM);
    d.WriteFailAt = 14;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && f.Reason == RMIF03_REASON_BUS,
          "a transmit error ends the transaction");
    Quiet(&f, &d, &info, &s, 13, "a transmit error leaves F03 quiet");
    Device(&d, TP_VARIANT_IBM);
    d.FlagAt = 14;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED &&
          f.Reason == RMIF03_REASON_FLAGGED && f.Timeouts == 0, "a flagged acknowledgement ends the transaction");
    Quiet(&f, &d, &info, &s, 14, "a flagged acknowledgement leaves F03 quiet");
    Device(&d, TP_VARIANT_IBM);
    d.FcAt = 14;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED &&
          f.Reason == RMIF03_REASON_REFUSED, "a refused address ends the transaction");
    Quiet(&f, &d, &info, &s, 14, "a refusal inside a command leaves F03 quiet");
    /* the value a read location owes */
    Device(&d, TP_VARIANT_IBM);
    d.NoValueAt = 5;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && f.Reason == RMIF03_REASON_NO_ACK,
          "an unanswered register read ends the transaction");
    Quiet(&f, &d, &info, &s, 5, "an unanswered register read leaves F03 quiet");
}

/* The host cannot keep the mark: single-byte commands only. */
static void NoMark(void)
{
    RMIF03 f;
    DEV d;
    TP_INFO info;
    unsigned i, commands = 0;

    Device(&d, TP_VARIANT_IBM);
    d.Reg[0x2D] = 0x01;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, NULL) == RMIF03_PLAIN && RmiF03Streaming(&f) &&
          f.Reason == RMIF03_REASON_NO_MARK && info.Variant == TP_VARIANT_IBM, "no mark: plain motion");
    for (i = 0; i < d.SentCount; ++i) commands += d.Sent[i] == 0xE2;
    Check(commands == 0 && d.Reg[0x2D] == 0x01, "no mark: no multi-byte command");
}

static void FailurePaths(void)
{
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;

    memset(&s, 0, sizeof(s));
    TpSetting(&s, TP_SET_SENSITIVITY, 0xC0, 0);
    TpSetting(&s, TP_SET_SPEED, 0x90, 0);

    /* a lost acknowledgement of a single-byte command: a known boundary */
    Device(&d, TP_VARIANT_IBM);
    d.DropAt = 3;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && f.Reason == RMIF03_REASON_NO_ACK &&
          (info.Start & TP_START_FAILED) && info.Variant == 0 && !RmiF03Quiet(&f),
          "a lost read-ID goes back to plain motion");
    Check(d.Disables == 4 && d.Enables == 1 && f.Reopens == 0 && RmiF03Streaming(&f) && d.Reg[0x4A] == 0x80,
          "the quiesce again, then Enable");
    d.DropAt = 0;
    Check(!RmiF03Take(&f, NULL, 0) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT &&
          info.Applied == 2 && d.Reg[0x4A] == 0xC0 && d.Reg[0x60] == 0x90,
          "the next reset replays the whole set");
    d.DropAt = d.SentCount + 3;                  /* the read-ID of the next replay */
    Check(!RmiF03Take(&f, NULL, 0) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && !RmiF03Quiet(&f),
          "a finished write leaves no command open");

    /* a silent stick */
    Device(&d, TP_VARIANT_IBM);
    d.DropAll = 1;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && !RmiF03Streaming(&f) &&
          f.Reason == RMIF03_REASON_NO_ACK && f.Reopens == 1 && !RmiF03Quiet(&f), "a silent stick is off");

    /* a failed Enable: one reopen with Set Defaults and the full quiesce */
    Device(&d, TP_VARIANT_IBM);
    d.DropEnable = 1;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && d.Enables == 2 &&
          d.Defaults == 1 && d.Disables == 4 && f.Reopens == 1 && RmiF03Streaming(&f),
          "a failed Enable reopens F03 once");
    Check((info.Start & TP_START_FAILED) && f.Reason == RMIF03_REASON_NO_ACK && info.Applied == 2,
          "the reopen is in the evidence, the settings stay");
    Device(&d, TP_VARIANT_IBM);
    d.DropEnable = 2;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && !RmiF03Streaming(&f) &&
          f.Reason == RMIF03_REASON_ENABLE && RmiF03Io(&f) == NULL && d.Enables == 2,
          "the reopen failing too: stick off");
    /* the reopen's Enable taken, its acknowledgement lost */
    Device(&d, TP_VARIANT_IBM);
    d.EnableUnacked = 2;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && f.Reason == RMIF03_REASON_ENABLE &&
          d.Enables == 2 && !d.Streaming, "a stick that is given up is told to stop");
    {
        UCHAR out[RMIF03_STREAM_MAX];

        Packet(&d, 1, 2, 0);
        Check(Attend(&f, &d, out, (int)sizeof(out)) == 0, "no bytes from a stick that is off");
    }
    /* Enable taken but unacknowledged, Set Defaults and the next Disable lost:
       the stick still reports, idles through the window and moves again */
    Device(&d, TP_VARIANT_IBM);
    memset(&s, 0, sizeof(s));                    /* bytes: 11 of the set-up, F4 12, F6 13, F5 14 and 15 */
    d.EnableUnacked = 1;
    d.DropDefaults = 1;
    d.DropAt = 14;
    d.MoveAt = 15;
    d.PerRead = 1;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && f.Busy == 1 && d.Defaults == 1 &&
          d.Enables == 2 && d.Disables == 5, "a lost Set Defaults and renewed motion: another quiesce round");
    {
        UCHAR out[RMIF03_STREAM_MAX];
        int n;

        d.PerRead = 0;
        Packet(&d, 1, 2, 0);
        n = Attend(&f, &d, out, (int)sizeof(out));
        Check(n == 3 && out[0] == 0x08 && out[1] == 1 && out[2] == 2, "nothing left of the renewed motion");
    }
    /* FE to Enable: sent again */
    Device(&d, TP_VARIANT_IBM);
    d.ResendAt = 12;
    d.ResendCount = 1;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && f.Resends == 1 && f.Reopens == 0,
          "FE to Enable sends it again");
    /* Enable's acknowledgement damaged */
    Device(&d, TP_VARIANT_IBM);
    d.FlagAt = 12;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && f.Reopens == 1 && d.Enables == 2,
          "a flagged ACK of Enable reopens F03");
    Device(&d, TP_VARIANT_IBM);
    d.FlagAt = 12;
    d.FlagSkip = 1;
    d.PacketAtEnable = TRUE;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && f.Reopens == 1 && d.Enables == 2,
          "a flagged byte behind the ACK of Enable reopens F03");

    Device(&d, TP_VARIANT_IBM);
    d.ResendAt = 3;
    d.ResendCount = 1;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && f.Resends == 1 &&
          d.Sent[3] == 0xE1, "FE sends the byte again");
    Device(&d, TP_VARIANT_IBM);
    d.ResendAt = 14 - 9;                         /* the button query's location */
    d.ResendCount = 1;
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && f.Resends == 1 &&
          info.Buttons == 0x33, "FE inside a command sends its byte again");
    Device(&d, TP_VARIANT_IBM);
    d.ResendAt = 3;
    d.ResendCount = RMIF03_SEND_TRIES;           /* E1 refused at every try */
    Check(!Open(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && f.Reason == RMIF03_REASON_NO_ID &&
          f.Resends == RMIF03_SEND_TRIES && info.Variant == 0, "repeated FE to read-ID: no TrackPoint");

    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open before a bus error");
    d.ReadFailAt = d.Reads + 1;
    Check(RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && f.BusErrors == 1 && f.Reason == RMIF03_REASON_BUS,
          "a bus error during the quiesce goes back to plain motion");

    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open before a failed read of the take");
    d.ReadFailAt = d.Reads + 1;
    Check(!RmiF03Take(&f, NULL, 0) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && f.BusErrors == 1,
          "one failed read of the take does not close the port");
}

static void Budgets(void)
{
    RMIF03 f;
    DEV d;
    const PS2PAD_IO *io;

    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open for the budgets");
    io = RmiF03Io(&f);
    d.DropAll = 1;
    d.Waits = 0;
    Check(!io->Send(io->Ctx, 0xF6) && f.Timeouts == 1, "lost ACK times out");
    Check(d.Waits >= RMIF03_ACK_MS && d.Waits <= RMIF03_ACK_MS + RMIF03_POLL_MS,
          "lost ACK waits its budget");
    d.Waits = 0;
    Check(io->Read(io->Ctx, 10) == -1 && d.Waits >= 10 && d.Waits <= 10 + RMIF03_POLL_MS &&
          f.Timeouts == 2, "read budget");
    Device(&d, TP_VARIANT_IBM);
    Check(!Open(&f, &d), "open for FC");
    io = RmiF03Io(&f);
    d.FcAt = 1;
    Check(!io->Send(io->Ctx, 0xF6) && d.SentCount == 1 && f.Refusals == 1, "FC is final");
}

static void Attention(void)
{
    static const UCHAR Obs[] = {
        0x01, 0x08, 0x00, 0x99, 0x41, 0x05, 0x81, 0x06, 0x01, 0x02, 0x01, 0xFE, 0x01
    };
    RMIF03 f;
    UCHAR out[8];
    int n;

    memset(&f, 0, sizeof(f));
    f.State = RMIF03_STREAMING;
    f.ObLength = sizeof(Obs);
    n = RmiF03Attention(&f, Obs, sizeof(Obs), out, (int)sizeof(out));
    Check(n == 3 && out[0] == 0x08 && out[1] == 0x02 && out[2] == 0xFE, "attention keeps valid bytes");
    Check(f.WireErrors == 2, "timeout and parity flags counted");
    n = RmiF03Attention(&f, Obs, sizeof(Obs), out, 1);
    Check(n == 1 && f.Overflows == 2, "attention output overflow counted");
    f.Pos = 0;
    n = RmiF03Attention(&f, Obs, 4, out, (int)sizeof(out));
    Check(n == 0 && f.BusErrors == 1 && f.Pos == 0, "a short read is a failure, not empty buffers");
}

static wh_u32 StoppedNow(void *Ctx)
{
    (void)Ctx;
    return 7;
}

static int Listened(RMIF03 *F, DEV *D)
{
    RMIF03_BUS bus = Bus;

    bus.Ctx = D;
    bus.Listen = BusListen;
    bus.Attend = BusAttend;
    D->NeedListen = TRUE;
    if (RmiF03Init(F, &bus, F03_QUERY, F03_DATA, 0)) return -1;
    return RmiF03Take(F, NULL, 0);
}

/* The pad's attention, and a stick that answers nothing until it is reset. */
static void Listening(void)
{
    RMIF03 f;
    DEV d;
    TP_INFO info;
    TP_SETTINGS s;
    int k;

    memset(&s, 0, sizeof(s));
    Device(&d, TP_VARIANT_IBM);
    Check(!Listened(&f, &d) && d.Listening && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && d.Listening,
          "attention: on before the first byte, the status read before the buffers");
    Check(f.Step == RMIF03_STEP_GIVE_BACK && f.Sent >= 4 && f.Seen >= 4 && f.First[0] == 0xFA && f.Status == 0x80,
          "attention: what was sent and seen is counted");
    Device(&d, TP_VARIANT_IBM);
    d.DeadUntilReset = TRUE;
    Check(!Listened(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && RmiF03Streaming(&f) && d.Streaming,
          "reset: a stick that answered nothing is reset and streams");
    Device(&d, TP_VARIANT_IBM);
    d.DeadUntilReset = TRUE;
    d.BatAfter = 500;
    Check(!Listened(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && d.Streaming && !d.EarlyByte,
          "reset: no byte until the self test's reply, however late");
    Device(&d, TP_VARIANT_IBM);
    d.DeadUntilReset = TRUE;
    d.FailAfterReset = TRUE;
    d.BatAfter = 500;
    Check(!Listened(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_PLAIN && d.Streaming && !d.EarlyByte,
          "reset: one failed buffer read does not cost the stick");
    Device(&d, TP_VARIANT_IBM);
    d.DeadUntilReset = TRUE;
    d.BatAfter = 30000;                     /* never in time */
    Check(!Listened(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && !d.EarlyByte && !d.Listening,
          "reset: a self test that does not end leaves the stick off");
    Device(&d, TP_VARIANT_IBM);
    d.DropAll = 1;
    d.AttendFailAt = 30;                    /* the status reads stop working */
    Check(!Listened(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && f.BusErrors &&
          !memchr(d.Sent, 0xFF, sizeof(d.Sent)), "reset: not behind a status that could not be read");
    {
        RMIF03_BUS bus = Bus;

        Device(&d, TP_VARIANT_IBM);
        d.DropAll = 1;
        bus.Ctx = &d;
        bus.Now = StoppedNow;
        Check(!RmiF03Init(&f, &bus, F03_QUERY, F03_DATA, 0) && !RmiF03Take(&f, NULL, 0) &&
              RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && f.Reason != RMIF03_REASON_BUS,
              "clock: every wait ends on one that stands still");
    }
    Device(&d, TP_VARIANT_IBM);
    d.DropAll = 1;
    Check(!Listened(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_FAILED && !d.Listening && !f.Seen &&
          f.Step == RMIF03_STEP_REOPEN, "attention: off again with a stick that stays silent");
    Device(&d, TP_VARIANT_IBM);
    d.ListenFails = TRUE;
    Check(Listened(&f, &d) == -1 && !d.Writes, "attention: not set, no byte to the stick");
    Device(&d, TP_VARIANT_IBM);
    d.ListenFailsOnce = TRUE;
    Check(!Listened(&f, &d) && d.Listening, "attention: one refused write is tried again");
    for (k = 1; k <= 12; ++k) {             /* whichever read it is, the E2 ones too */
        Device(&d, TP_VARIANT_IBM);
        d.AttendFailOnceAt = k;
        Check(!Listened(&f, &d) && RmiF03Configure(&f, &info, &s) == RMIF03_TRACKPOINT && !f.Quiet,
              "attention: one refused status read does not end an exchange");
    }
}

int main(void)
{
    Listening();
    Query();
    Take();
    Configure();
    Registers();
    Quiesce();
    Interleaved();
    Stream();
    GiveBacks();
    Interruptions();
    NoMark();
    FailurePaths();
    Budgets();
    Attention();
    printf("RESULT trmif03 %s (%u checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
