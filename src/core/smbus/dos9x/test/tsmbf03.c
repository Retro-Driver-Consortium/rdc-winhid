/* SPDX-License-Identifier: GPL-2.0-only */
/* Host fixtures for the stick behind RMI4 F03 as RDCHID.VXD drives it
 * (record 0027, section 10): smbf03.c over the transport of rmif03.c. The
 * scripted stick answers read-ID, the RAM commands and Set Defaults, Disable
 * and Enable; its motion arrives in the F03 output buffers. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../smbf03.h"

#define F03_QUERY 0x10
#define F03_DATA  0x20
#define IRQ       0x08

typedef struct _DEV {
    wh_u8 Fifo[128];
    unsigned Head, Count, Args, Sent, Waits;
    wh_u8 Reg[256], Cmd[2], Silent;
} DEV;

TP_SETTINGS ps2tp_stick_cfg;    /* ps2tp.c: none present */
static DEV Dev;
static unsigned Flag;            /* the n-th buffered byte from now is flagged */

static void Put(wh_u8 Byte)
{
    Dev.Fifo[(Dev.Head + Dev.Count++) % sizeof(Dev.Fifo)] = Byte;
}

static void StickByte(wh_u8 Byte)
{
    ++Dev.Sent;
    if (Dev.Silent) return;
    if (Dev.Args) {
        if (Dev.Args == 1) {                      /* the byte after E2 */
            Dev.Cmd[0] = Byte;
            Put(0xFA);
            if (Byte == 0x81 || Byte == 0x47) { Dev.Args = 2; return; }
            Put(Dev.Reg[Byte]);
        } else if (Dev.Args == 2) {
            Dev.Cmd[1] = Byte;
            Put(0xFA);
            Dev.Args = 3;
            return;
        } else {
            if (Dev.Cmd[0] == 0x81) Dev.Reg[Dev.Cmd[1]] = Byte; else Dev.Reg[Dev.Cmd[1]] ^= Byte;
            Put(0xFA);
        }
        Dev.Args = 0;
        return;
    }
    switch (Byte) {
    case 0xE1: Put(0xFA); Put(1); Put(0x0E); break;
    case 0xE2: Dev.Args = 1; Put(0xFA); break;
    case 0xF4: case 0xF5: case 0xF6: Put(0xFA); break;
    default: Put(0xFE); break;
    }
}

static void Fill(wh_u8 *Buffer, wh_u8 Length)
{
    unsigned i;

    memset(Buffer, 0, Length);
    for (i = 0; i + 1 < Length && Dev.Count; i += 2) {
        Buffer[i] = 0x01;
        if (Flag && !--Flag) Buffer[i] |= RMIF03_OB_ERROR;
        Buffer[i + 1] = Dev.Fifo[Dev.Head];
        Dev.Head = (Dev.Head + 1) % sizeof(Dev.Fifo);
        --Dev.Count;
    }
}

static int BusRead(void *Ctx, wh_u16 Address, wh_u8 *Buffer, wh_u8 Length)
{
    (void)Ctx;
    if (Dev.Waits > 60000) return -1;
    memset(Buffer, 0, Length);
    if (Address == F03_QUERY) { Buffer[0] = 0x11; return 0; }
    if (Address == F03_QUERY + 1) { Buffer[0] = 7; return 0; }
    if (Address != F03_DATA + RMIF03_OB_OFFSET) return -1;
    Fill(Buffer, Length);
    return 0;
}

static int BusWrite(void *Ctx, wh_u16 Address, wh_u8 Byte)
{
    (void)Ctx;
    if (Address != F03_DATA) return -1;
    StickByte(Byte);
    return 0;
}

static void BusWait(void *Ctx, wh_u32 Ms) { (void)Ctx; Dev.Waits += Ms ? Ms : 1; }
static wh_u32 BusNow(void *Ctx) { (void)Ctx; return Dev.Waits; }

static const RMIF03_BUS Bus = { 0, BusRead, BusWrite, BusWait, BusNow };

int UsbFormat(char *Buf, int Size, const char *Fmt, ...)
{
    va_list ap;
    int n;

    if (Size <= 0) return 0;
    va_start(ap, Fmt);
    n = _vsnprintf(Buf, Size, Fmt, ap);
    va_end(ap);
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

/* What the pointer received, in order. */
static int Got[32][5];
static unsigned Gots;

static void Out(int Dx, int Dy, int Dz, int Dw, int Buttons)
{
    int *g = Got[Gots++ % 32];

    g[0] = Dx; g[1] = Dy; g[2] = Dz; g[3] = Dw; g[4] = Buttons;
}

static int Is(unsigned N, int Dx, int Dy, int Dz, int Buttons)
{
    return N < Gots && Got[N][0] == Dx && Got[N][1] == Dy && Got[N][2] == Dz && !Got[N][3] &&
           Got[N][4] == Buttons;
}

/* One poll as smbtp.c makes it: the output buffers, then the decoder. */
static void Poll(SMBF03 *S)
{
    wh_u8 obs[RMIF03_QUEUE_MAX * RMIF03_OB_SIZE], length;
    wh_u16 address;

    length = SmbF03Read(S, &address);
    if (!length) return;
    Fill(obs, length);
    SmbF03Feed(S, obs, length);
}

static void Packet(SMBF03 *S, int Dx, int Dy, int Buttons)
{
    Put((wh_u8)(0x08 | Buttons | (Dx < 0 ? 0x10 : 0) | (Dy < 0 ? 0x20 : 0)));
    Put((wh_u8)Dx);
    Put((wh_u8)Dy);
    Poll(S);
}

static void Open(SMBF03 *S)
{
    memset(&Dev, 0, sizeof(Dev));
    Dev.Reg[0x20] = 0;
    SmbF03Reset(S, Out);
    SmbF03Found(S, F03_QUERY, F03_DATA, IRQ);
    Check(SmbF03Setup(S, &Bus) == IRQ, "set-up returns the interrupt bit");
    Gots = 0;
}

static void Absent(void)
{
    SMBF03 s;
    wh_u16 address;

    SmbF03Reset(&s, Out);
    Gots = 0;
    Check(!SmbF03Due(&s) && !SmbF03Read(&s, &address), "no F03, nothing read");
    SmbF03Pad(&s, 3, 4, 0, 0, 1);
    Check(Gots == 1 && Is(0, 3, 4, 0, 1), "no F03: the pad's report as it was");
}

/* What Status is told: motion once, a held button for as long, a loss nothing. */
static void Activity(void)
{
    SMBF03 s;

    Open(&s);
    (void)SmbF03Activity(&s);
    Check(!SmbF03Activity(&s), "activity: an idle stick");
    Packet(&s, 3, 0, 0);
    Check(SmbF03Activity(&s) && !SmbF03Activity(&s), "activity: motion, then idle");
    Packet(&s, 0, 0, 1);
    Check(SmbF03Activity(&s) && SmbF03Activity(&s), "activity: a held button");
    Packet(&s, 0, 0, 0);
    Check(SmbF03Activity(&s) && !SmbF03Activity(&s), "activity: its release, then idle");
    Packet(&s, 0, 0, 1);
    SmbF03Lost(&s);
    Dev.Waits += RMIF03_KEEP_MS;
    SmbF03Settle(&s);
    Check(!SmbF03Activity(&s), "activity: a lost read ends it");
    SmbF03Pad(&s, 4, 4, 0, 0, 1);
    Check(!SmbF03Activity(&s), "activity: the pad's report is not the stick's");
    SmbF03Keys(&s, 2);
    Check(SmbF03Activity(&s) && SmbF03Activity(&s), "activity: a wired button held");
}

static void Start(void)
{
    SMBF03 s;
    wh_u16 address = 0;

    memset(&Dev, 0, sizeof(Dev));
    SmbF03Reset(&s, Out);
    SmbF03Found(&s, F03_QUERY, F03_DATA, IRQ);
    Check(SmbF03Due(&s) && !SmbF03Read(&s, &address) && !Dev.Sent,
          "found: the set-up is due and nothing goes to the stick before it");
    Check(SmbF03Setup(&s, &Bus) == IRQ && !SmbF03Due(&s), "set-up returns the interrupt bit");
    Check(SmbF03Read(&s, &address) == 14 && address == F03_DATA + RMIF03_OB_OFFSET,
          "the output buffers are read while streaming");
}

static void Motion(void)
{
    SMBF03 s;

    Open(&s);
    Packet(&s, 5, 3, 0);
    Check(Gots == 1 && Is(0, 5, -3, 0, 0), "up in PS/2 is up on the screen");
    Packet(&s, -4, -2, 0);
    Check(Gots == 2 && Is(1, -4, 2, 0, 0), "signs of the nine-bit values");
    Packet(&s, 0, 0, 0);
    Check(Gots == 2, "nothing new, nothing sent");
    Packet(&s, 0, 0, 1);
    Packet(&s, 0, 0, 0);
    Check(Gots == 4 && Is(2, 0, 0, 0, 1) && Is(3, 0, 0, 0, 0), "left press and release");
    Put(0x00);                       /* bit 3 clear: no first byte */
    Packet(&s, 1, 1, 0);
    Check(Gots == 5 && Is(4, 1, -1, 0, 0), "a byte that cannot start a packet is passed by");
}

static void Scroll(void)
{
    SMBF03 s;

    Open(&s);
    Packet(&s, 0, 0, 4);
    Check(Gots == 0, "the held middle button sends nothing yet");
    Packet(&s, 3, STICK_SCROLL_STEP, 4);
    Check(Gots == 1 && Is(0, 0, 0, 1, 0), "a push away with the middle button scrolls");
    Packet(&s, 0, 0, 0);
    Check(Gots == 1, "no middle click after scrolling");
    Packet(&s, 0, 0, 4);
    Packet(&s, 0, 0, 0);
    Check(Gots == 3 && Is(1, 0, 0, 0, 4) && Is(2, 0, 0, 0, 0), "a middle click without scrolling");
    Open(&s);
    s.NoScroll = 1;
    Packet(&s, 0, 2, 4);
    Check(Gots == 1 && Is(0, 0, -2, 0, 4), "scrolling off: a plain middle button");
    /* Record 0048: switched while the button is held */
    Open(&s);
    Packet(&s, 0, 0, 4);
    s.NextNoScroll = 2;
    Packet(&s, 3, STICK_SCROLL_STEP, 4);
    Check(Gots == 1 && Is(0, 0, 0, 1, 0) && !s.NoScroll, "a changed setting waits for the middle button");
    Packet(&s, 0, 0, 0);
    Check(Gots == 1 && !s.NoScroll, "its release is still the old one's");
    Packet(&s, 0, 0, 4);
    Check(Gots == 2 && Is(1, 0, 0, 0, 4) && s.NoScroll && !s.NextNoScroll, "the next press has the new one");
}

static void Merge(void)
{
    SMBF03 s;

    Open(&s);
    SmbF03Pad(&s, 0, 0, 0, 0, 1);
    Packet(&s, 2, 0, 2);
    Check(Is(1, 2, 0, 0, 3), "the stick's motion keeps the pad's button");
    SmbF03Pad(&s, 1, 1, 0, 0, 0);
    Check(Is(2, 1, 1, 0, 2), "the pad's report keeps the stick's button");
}

/* The buttons wired to the pad's GPIOs, with a streaming stick and without one. */
static void Release0(SMBF03 *S)
{
    SmbF03Keys(S, 0);
    SmbF03Settle(S);
}

static void Keys(void)
{
    SMBF03 s;

    Open(&s);
    SmbF03Keys(&s, 1);
    Check(Gots == 1 && Is(0, 0, 0, 0, 1), "a wired left button goes down");
    Packet(&s, 2, 0, 0);
    Check(Gots == 2 && Is(1, 2, 0, 0, 1), "the stick's motion keeps the wired button");
    SmbF03Keys(&s, 1);
    Check(Gots == 2, "the same level again sends nothing");
    SmbF03Lost(&s);
    Check(Gots == 2, "a failed read leaves the wired button down");
    Packet(&s, 0, 0, 0);                            /* shows where packets start again */
    Release0(&s);
    Check(Gots == 3 && Is(2, 0, 0, 0, 0), "the wired button goes up");
    SmbF03Keys(&s, 4);
    Check(Gots == 3, "the held wired middle button sends nothing yet");
    Packet(&s, 3, STICK_SCROLL_STEP, 0);
    Check(Gots == 4 && Is(3, 0, 0, 1, 0), "the stick scrolls under the wired middle button");
    Release0(&s);
    Check(Gots == 4, "no middle click after scrolling");
    SmbF03Keys(&s, 4);
    Release0(&s);
    Check(Gots == 6 && Is(4, 0, 0, 0, 4) && Is(5, 0, 0, 0, 0), "a wired middle click");
    SmbF03Reset(&s, Out);
    Gots = 0;
    SmbF03Keys(&s, 4);
    Check(Gots == 1 && Is(0, 0, 0, 0, 4), "no stick: the wired middle button is a plain button");
    SmbF03Pad(&s, 1, 1, 0, 0, 1);
    Check(Gots == 2 && Is(1, 1, 1, 0, 5), "the pad's report keeps the wired button");
    Release0(&s);
    Check(Gots == 3 && Is(2, 0, 0, 0, 1), "release beside a held pad button");
    Open(&s);
    SmbF03Keys(&s, 4);
    Packet(&s, 0, STICK_SCROLL_STEP, 0);
    SmbF03Lost(&s);                                 /* a read that failed, middle still down */
    Packet(&s, 0, 0, 0);
    Release0(&s);
    Check(Gots == 1, "a lost read under the held wired middle button gives no click");
    Open(&s);
    s.NoScroll = 1;
    SmbF03Keys(&s, 4);
    SmbF03Lost(&s);
    Check(Gots == 1 && Is(0, 0, 0, 0, 4), "scrolling off: a failed read leaves the wired middle button down");
    Open(&s);
    SmbF03Keys(&s, 4);
    s.Irq = 0;                                      /* the interrupt was not enabled */
    SmbF03Refresh(&s);
    Check(Gots == 1 && Is(0, 0, 0, 0, 4), "a stick that is off: the held wired middle button is plain");
    Open(&s);
    SmbF03Keys(&s, 4);
    SmbF03Settle(&s);
    SmbF03Keys(&s, 0);                              /* released with motion still queued */
    Packet(&s, 0, STICK_SCROLL_STEP, 0);
    SmbF03Settle(&s);
    Check(Gots == 1 && Is(0, 0, 0, 1, 0), "motion queued before the release still scrolls, no click");
    Open(&s);
    SmbF03Keys(&s, 4);
    SmbF03Settle(&s);
    SmbF03Keys(&s, 0);
    Put(0x08);                                      /* the packet comes in two reads */
    Put(0x00);
    Poll(&s);
    SmbF03Settle(&s);
    Put((wh_u8)STICK_SCROLL_STEP);
    Poll(&s);
    SmbF03Settle(&s);
    Check(Gots == 1 && Is(0, 0, 0, 1, 0), "a packet split over two reads scrolls before the release");
    Open(&s);
    SmbF03Keys(&s, 4);
    SmbF03Settle(&s);
    SmbF03Keys(&s, 0);
    Put(0x08);
    Poll(&s);
    SmbF03Settle(&s);
    SmbF03Settle(&s);
    SmbF03Settle(&s);
    Check(Gots == 0, "half a packet holds the middle release");
    SmbF03Settle(&s);
    Check(Gots == 2, "but not for ever");
}

static void Reset(void)
{
    SMBF03 s;
    wh_u16 address;

    Open(&s);
    Packet(&s, 0, 0, 1);
    Put(0xAA);
    Put(0x00);
    Poll(&s);
    Check(SmbF03Due(&s) && !SmbF03Read(&s, &address), "a reset reply: the set-up is due again");
    Check(Gots == 2 && Is(1, 0, 0, 0, 0), "the button held at the reset is released");
    Check(SmbF03Setup(&s, &Bus) == IRQ, "set up again");
    Open(&s);
    Packet(&s, 0, 0, 1);
    SmbF03Lost(&s);                                 /* a read that failed */
    Check(Gots == 1 && s.StickButtons == 1, "a failed read leaves the stick's button to the stick's word");
    Dev.Waits += RMIF03_KEEP_MS;
    SmbF03Settle(&s);
    Check(Gots == 2 && Is(1, 0, 0, 0, 0), "without it the button goes up");
    Open(&s);
    s.Port.Word.Off = 1;
    Packet(&s, 0, 0, 1);
    SmbF03Lost(&s);
    Check(Gots == 2 && Is(1, 0, 0, 0, 0), "a stick that is not asked: a failed read releases its button");
    Open(&s);
    Packet(&s, 0x109 - 256, 1, 0);
    Put(0x88); Put(0x09); Put(0xFF);                /* past the range: no packet, and none begins in it */
    Packet(&s, 1, 0, 0);
    Check(!s.StickButtons, "motion past the range presses nothing");
    /* a wired button beside a kept one does not end its time */
    Open(&s);
    Packet(&s, 0, 0, 1);
    SmbF03Lost(&s);
    SmbF03Keys(&s, 2);
    Dev.Waits += RMIF03_KEEP_MS;
    SmbF03Settle(&s);
    Check(s.StickButtons == 2, "a kept button goes up beside a wired one");
    /* the wired middle button goes up while the head of a packet waits for the answer */
    Open(&s);
    SmbF03Keys(&s, 4);
    s.Port.Asked = 1;
    Put(0x08);
    Poll(&s);
    SmbF03Keys(&s, 0);
    SmbF03Settle(&s);
    Put(0x00);
    Put(STICK_SCROLL_STEP);
    Poll(&s);
    SmbF03Settle(&s);
    Check(Gots == 1 && Is(0, 0, 0, 1, 0), "a held packet still scrolls under the button let go behind it");
    Open(&s);
    Packet(&s, 0, 0, 1);
    SmbF03Found(&s, F03_QUERY, F03_DATA, IRQ);      /* a recovery of the pad */
    Check(Gots == 2 && Is(1, 0, 0, 0, 0) && SmbF03Due(&s), "a recovery releases and sets up again");
}

static void Flagged(void)
{
    SMBF03 s;

    Open(&s);
    Packet(&s, 0, 0, 1);
    Flag = 2;                                       /* the X of the next packet */
    Packet(&s, 7, 9, 1);
    Check(Gots == 1, "a flagged byte: no spliced motion, the button waits for the stick's word");
    Packet(&s, 1, 1, 0);
    Check(Gots == 2 && Is(1, 1, -1, 0, 0), "the packet after it");
    Flag = 1;                                       /* stale, in front of half a packet */
    Put(0x08);
    Put(0x08);
    Put(0x00);
    Poll(&s);
    Put(0x09);                                      /* its Y, then a whole packet */
    Put(0x08);
    Put(0x00);
    Put(0x00);
    Poll(&s);
    Check(Gots == 2, "a read that begins inside a packet presses nothing");
    Flag = 2;                                       /* its X, and a whole packet behind it */
    Put(0x08); Put(0x07); Put(0x09);
    Put(0x08); Put(0x01); Put(0x00);
    Poll(&s);
    Check(Gots == 2, "a read with a flagged byte moves nothing");
    Flag = 1;                                       /* stale, in front of a reset reply */
    Put(0x08);
    Put(0xAA);
    Put(0x00);
    Poll(&s);
    Check(SmbF03Due(&s), "a reset reply behind a flagged byte still sets the stick up");
}

static void Dead(void)
{
    SMBF03 s;
    wh_u16 address;

    memset(&Dev, 0, sizeof(Dev));
    Dev.Silent = 1;
    SmbF03Reset(&s, Out);
    SmbF03Found(&s, F03_QUERY, F03_DATA, IRQ);
    Check(!SmbF03Setup(&s, &Bus) && !SmbF03Due(&s) && !SmbF03Read(&s, &address),
          "a silent stick is off: no interrupt bit, no reads");
}

/* FA 20 02 64 09 01 00 in one read: the answer says that no button is down, the packet
 * behind it presses the left one. */
static void AnswerThenPress(void)
{
    static const wh_u8 obs[14] = { 1, 0xFA, 1, 0x20, 1, 0x02, 1, 0x64, 1, 0x09, 1, 0x01, 1, 0x00 };
    static const wh_u8 up[8] = { 1, 0xFA, 1, 0x20, 1, 0x02, 1, 0x64 };
    static const wh_u8 none[14];
    wh_u8 b[14];
    SMBF03 s;

    memset(&s, 0, sizeof(s));
    s.Out = Out;
    s.Present = s.NoScroll = 1;
    s.Port.Bus = Bus;
    s.Port.State = RMIF03_STREAMING;
    s.Port.QueueLength = 7;
    s.Port.ObLength = 14;
    RmiF03Lost(&s.Port);
    Dev.Waits += 5000;
    SmbF03Feed(&s, none, 14);
    Check(SmbF03Ask(&s), "answer: a stick in doubt is asked");
    SmbF03Feed(&s, obs, 14);
    Check(s.StickButtons == 1, "answer: a press behind it stays down");
    RmiF03Lost(&s.Port);
    Dev.Waits += 5000;
    SmbF03Feed(&s, none, 14);
    Check(SmbF03Ask(&s), "answer: asked again");
    memset(b, 0, sizeof(b));
    memcpy(b, up, sizeof(up));
    SmbF03Feed(&s, b, 14);
    Check(!s.StickButtons, "answer: a button it calls up is let go");
    /* a flagged byte with a question out: two packets align the stream, the third counts */
    RmiF03Lost(&s.Port);
    Dev.Waits += 5000;
    SmbF03Feed(&s, none, 14);
    Check(SmbF03Ask(&s), "answer: asked a third time");
    {
        static const wh_u8 flagged[14] = { 0x41, 0x08 };
        static const wh_u8 three[2][14] = {
            { 1, 0x08, 1, 0x01, 1, 0x00, 1, 0x08, 1, 0x01, 1, 0x00, 1, 0x09 }, { 1, 0x00, 1, 0x00 } };

        SmbF03Feed(&s, flagged, 14);
        SmbF03Feed(&s, three[0], 14);
        SmbF03Feed(&s, three[1], 14);
    }
    Check(s.StickButtons == 1, "answer: behind a flagged byte no packet is let go twice");
}

int main(void)
{
    AnswerThenPress();
    Activity();
    Absent();
    Start();
    Motion();
    Scroll();
    Merge();
    Keys();
    Reset();
    Flagged();
    Dead();
    if (Failures) printf("RESULT tsmbf039 FAIL (%u checks)\n", Checks);
    else printf("RESULT tsmbf039 PASS (%u checks)\n", Checks);
    return Failures != 0;
}
