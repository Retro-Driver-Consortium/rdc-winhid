/* SPDX-License-Identifier: GPL-2.0-only */
/* tsmblost.c and tsmblostnt.c: every transfer of a set-up and of a short use is made to
 * fail in turn, and the pad, its button and the stick must work afterwards.
 * A Synaptics RMI4 pad on SMBus (F01, F11, one F3A button, F03) with a TrackPoint
 * behind F03, and one or two faults put into its transfers. Shared by the 9x and the
 * NT recovery tests, which supply the clock (NowUs) and the way to the driver. */
#ifndef RMIMODEL_H
#define RMIMODEL_H

typedef unsigned char mu8;
typedef unsigned short mu16;

enum { FK_NONE, FK_NACK, FK_LOST, FK_SHORT, FK_REPEAT, FK_STALL, FK_BUSY, FK_HELD, FK_LOOK, FK_KINDS };
static const char *const KindName[] = { "-", "refused", "lost", "short", "repeated", "late", "busy", "held", "one look" };

#define M_F01_CTL  0x30
#define M_F01_DATA 0x40
#define M_F11_DATA 0x70
#define M_F03_TX   0x90
#define M_GPIO     0xAC
#define M_OBS      7

#ifdef _MSC_VER
typedef unsigned __int64 mu64;
#else
typedef unsigned long long mu64;
#endif

static mu64 NowUs;
#define NOW_MS ((unsigned long)(NowUs / 1000))

static struct {
    mu8 reg[0x100], irq, fresh, ps2;
    struct { mu16 addr; mu8 cnt, wr; } map[8];
    mu8 fifo[64];
    unsigned head, count;
    /* the stick */
    mu8 on, phase, loc, tp[256], buttons, noe9, badbit, nof03;
    unsigned long bat;                  /* AA 00 due at this time, 0: none */
    unsigned sent, resets, e9, enables;
    unsigned long transfers;
    unsigned long busy_until;
    unsigned early;                     /* bytes to the stick while the pad is not set up */
    mu8 says;                           /* F01 always says that the pad is not set up */
    mu8 again, nogpio;                  /* resets right behind a set-up; the GPIO query fails */
    mu8 snatch, snatched;               /* the host is another's at one look behind each enable write */
} M;

/* the faults: at the n-th transfer behind the arming */
static struct { long at; int kind; } Fault[2];
static long FaultClock;                 /* transfers since the arming; negative: not armed */
static int FaultsDone;
static void (*OnTransfer)(void);        /* the scenario's events on the clock */

static void PadReset(int ps2);
static void StickPut(mu8 b)
{
    if (M.count < 16) M.fifo[(M.head + M.count++) % sizeof(M.fifo)] = b;    /* overflow: gone */
}

static void StickDefaults(void)
{
    memset(M.tp, 0, sizeof(M.tp));
    M.tp[0x4A] = 0x80; M.tp[0x4B] = 0x33; M.tp[0x60] = 0x61;
    M.phase = 0; M.on = 0;
}

static void StickReset(unsigned ms)
{
    ++M.resets;
    StickDefaults();
    M.bat = NOW_MS + ms;
    if (!M.bat) M.bat = 1;
}

static void ModelTick(void)
{
    if (M.bat && (long)(NOW_MS - M.bat) >= 0) {
        M.bat = 0;
        StickPut(0xAA);
        StickPut(0x00);
    }
    if (M.count && (M.reg[M_F01_CTL + 1] & 8)) M.irq |= 8;
}

static void StickMove(int dx, int dy, int buttons)
{
    M.buttons = (mu8)buttons;
    if (!M.on || M.bat) return;
    StickPut((mu8)(0x08 | buttons | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0)));
    StickPut((mu8)dx);
    StickPut((mu8)dy);
}

static void StickByte(mu8 b)
{
    ++M.sent;
    if (!(M.reg[M_F01_CTL] & 0x80)) ++M.early;
    if (M.bat) return;                          /* in its self test */
    switch (M.phase) {
    case 1:
        M.phase = b == 0x81 ? 2 : b == 0x47 ? 4 : 0;
        StickPut(0xFA);
        if (!M.phase) StickPut(M.tp[b]);
        return;
    case 2: case 4: M.loc = b; ++M.phase; StickPut(0xFA); return;
    case 3: M.tp[M.loc] = b; M.phase = 0; StickPut(0xFA); return;
    case 5: M.tp[M.loc] ^= b; M.phase = 0; StickPut(0xFA); return;
    }
    switch (b) {
    case 0xE1: StickPut(0xFA); StickPut(1); StickPut(0x0E); break;
    case 0xE2: M.phase = 1; StickPut(0xFA); break;
    case 0xE9:
        ++M.e9;
        if (M.noe9) { if (M.noe9 < 3) StickPut((mu8)(M.noe9 == 1 ? 0xFE : 0xFC)); break; }
        StickPut(0xFA);
        StickPut((mu8)((M.on && !M.badbit ? 0x20 : 0) | (M.buttons & 1 ? 4 : 0) | (M.buttons & 2 ? 1 : 0) |
                       (M.buttons & 4 ? 2 : 0)));
        StickPut(2); StickPut(100);
        break;
    case 0xF4: ++M.enables; M.on = 1; StickPut(0xFA); break;
    case 0xF5: M.on = 0; StickPut(0xFA); break;
    case 0xF6: M.on = 0; StickPut(0xFA); break;
    case 0xFF: M.count = 0; StickPut(0xFA); StickReset(300); break;
    default: StickPut(0xFE); break;
    }
}

/* ps2: the pad is a PS/2 mouse again until its version byte is read */
static void PadReset(int ps2)
{
    M.reg[M_F01_CTL] = M.reg[M_F01_CTL + 1] = 0;
    M.irq = 1;
    M.ps2 = (mu8)ps2;
    if (ps2) memset(M.map, 0, sizeof(M.map));
}

static void Raise(mu8 bit) { if (M.reg[M_F01_CTL + 1] & bit) M.irq |= bit; }

static void Finger(int down, int x, int y)
{
    mu8 *o = M.reg + M_F11_DATA;
    o[0] = (mu8)(down != 0);
    o[2] = (mu8)(x >> 4); o[3] = (mu8)(y >> 4); o[4] = (mu8)((x & 15) | ((y & 15) << 4));
    o[5] = 0x44; o[6] = 40;
    Raise(2);
}

static void PadButton(int down) { M.reg[M_GPIO] = (mu8)(down ? 0xFE : 0xFF); Raise(4); }

static void ModelPower(void)
{
    static const mu8 pdt[4][6] = {
        { 0x10, 0x28, M_F01_CTL, M_F01_DATA, 1, 0x01 }, { 0x50, 0x58, 0x60, M_F11_DATA, 1, 0x11 },
        { 0xA0, 0x00, 0xA8, M_GPIO, 1, 0x3A }, { 0x80, 0x00, 0x00, M_F03_TX, 1, 0x03 } };
    int i;

    memset(&M, 0, sizeof(M));
    for (i = 0; i < 4; i++) memcpy(M.reg + 0xE9 - 6 * i, pdt[i], 6);
    M.reg[0x10] = 1;
    M.reg[0x51] = 0x14;                         /* F11: absolute data, five fingers */
    M.reg[0x66] = 0x00; M.reg[0x67] = 0x08; M.reg[0x68] = 0x00; M.reg[0x69] = 0x06;
    M.reg[0xA0] = 1; M.reg[0xA1] = 1;           /* one GPIO, it exists */
    M.reg[M_GPIO] = 0xFF;
    M.reg[0x80] = 0x11; M.reg[0x81] = M_OBS;
    M.ps2 = 1;
    StickDefaults();
    StickPut(0xAA); StickPut(0x00);
    Fault[0].at = Fault[1].at = -1;
    FaultClock = -1;
    FaultsDone = 0;
}

/* the registers from a on; 'keep': a repeated block, nothing is used up */
static void ModelRead(mu16 a, mu8 *b, int n, int keep)
{
    int i;

    memset(b, 0, n);
    if (a == M_F03_TX + 2) {
        unsigned head = M.head, count = M.count;
        int fill = M.fresh && (M.reg[M_F01_CTL + 1] & 8);
        for (i = 0; fill && i + 1 < n && count; i += 2, --count) {
            b[i] = 1;
            b[i + 1] = M.fifo[head];
            head = (head + 1) % sizeof(M.fifo);
        }
        if (!keep) { M.head = head; M.count = count; M.fresh = 0; }
        return;
    }
    for (i = 0; i < n; i++, a++) {
        if (a == M_F01_DATA) b[i] = (mu8)((M.reg[M_F01_CTL] & 0x80) && !M.says ? 0 : 0x80);
        else if (a == M_F01_DATA + 1) {
            b[i] = M.irq;
            if (!keep) M.irq = 0;
            M.fresh = 1;
        } else b[i] = a < 0x100 ? M.reg[a] : 0;
    }
}

static void ModelWrite(mu16 a, const mu8 *b, int n)
{
    int i;
    for (i = 0; i < n; i++, a++) {
        if (a == M_F03_TX) StickByte(b[i]);
        else if (a < 0x100) M.reg[a] = b[i];
        if (a == M_F01_CTL + 1) {
            M.snatched = M.snatch;
            if (M.again) { --M.again; PadReset(0); }
        }
    }
}

enum { MT_VERSION, MT_READ, MT_WRITE };
/* One transaction: the bytes read or 0, -1 an error. *Len: in the bytes written, out those read. */
static int ModelTransfer(int type, mu8 cmd, mu8 *b, int *len)
{
    int kind = FK_NONE, i, n = 0, r = 0;

    NowUs += 700;
    ++M.transfers;
    if (FaultClock >= 0) {
        for (i = 0; i < 2; i++) if (Fault[i].at == FaultClock) { kind = Fault[i].kind; ++FaultsDone; }
        ++FaultClock;
    }
    if (kind == FK_STALL) NowUs += 400000;
    if (OnTransfer) OnTransfer();
    ModelTick();
    if (kind == FK_NACK) return -1;
    if (type == MT_VERSION) {
        if (cmd != 0xFD) return -1;
        M.ps2 = 0;
        b[0] = 1;
        *len = 1;
        return kind == FK_LOST || kind == FK_SHORT ? -1 : 0;
    }
    if (M.ps2) return -1;
    if (type == MT_WRITE) {
        if (cmd >= 0x80 && cmd < 0x88) {
            M.map[cmd & 7].addr = (mu16)(b[0] | (b[1] << 8));
            M.map[cmd & 7].cnt = b[2];
            M.map[cmd & 7].wr = b[3];
            if (!b[2]) r = -1;
        } else if (cmd < 8 && M.map[cmd].wr && M.map[cmd].cnt == *len) {
            ModelWrite(M.map[cmd].addr, b, *len);
            if (kind == FK_REPEAT) ModelWrite(M.map[cmd].addr, b, *len);
        } else r = -1;
        ModelTick();
        return kind == FK_LOST || kind == FK_SHORT ? -1 : r;
    }
    if (cmd >= 8 || M.map[cmd].wr || !M.map[cmd].cnt) return -1;
    if (M.nof03 && M.map[cmd].addr >= 0x80 && M.map[cmd].addr < 0xA0) return -1;
    if (M.nogpio && (M.map[cmd].addr == 0xA0 || (M.nogpio > 1 && M.map[cmd].addr == M_GPIO) ||
        (M.nogpio > 2 && M.map[cmd].addr == M_F11_DATA))) return -1;
    n = M.map[cmd].cnt;
    ModelRead(M.map[cmd].addr, b, n, kind == FK_REPEAT);
    ModelTick();
    if (kind == FK_LOST) return -1;
    if (kind == FK_SHORT) {
        n -= n > 2 ? 2 : 1;
        if (!n) return -1;
    }
    *len = n;
    return 0;
}

/* The host is another's for 300 ms ("busy") or 1.5 s ("held") from this transfer on, or at
 * one look before it: asked before the transaction. 'taking': the look is one that takes the
 * host, not one of an owner. */
static int ModelBusy(int taking)
{
    int i;
    if (taking && M.snatched) { M.snatched = 0; return 1; }
    if (FaultClock >= 0 && !M.busy_until)
        for (i = 0; i < 2; i++)
            if (Fault[i].at == FaultClock && Fault[i].kind >= FK_BUSY && (taking || Fault[i].kind != FK_LOOK)) {
                ++FaultsDone;
                Fault[i].at = -1;
                if (Fault[i].kind == FK_LOOK) return 1;
                M.busy_until = NOW_MS + (Fault[i].kind == FK_BUSY ? 300 : 1500);
            }
    if (!M.busy_until) return 0;
    if ((long)(NOW_MS - M.busy_until) < 0) return 1;
    M.busy_until = 0;
    return 0;
}

/* ------------------------------------------------------------------ the scenarios */

/* what the pointer side sees */
static struct { int x, y, buttons, contacts, n, presses; } Seen;
static int Silenced(void);              /* a command was cut off: record 0027, step 6 */
static int Active(void);                /* the driver still has the pad */
static void Poll(unsigned ms);          /* polls over so many ms */
static int Start(void);                 /* zero when the pad was taken */
static void Stop(void);

enum { SC_PLAIN, SC_STICK, SC_CUT, SC_FAST, SC_PAD, SC_PADPS2, SC_COUNT };
static const char *const ScName[] = { "no reset", "stick reset", "stick reset inside a packet", "a fast one",
                                      "pad reset", "pad reset, back on PS/2" };
static int Sc, Step;
static unsigned long T0;

static void Script(void)
{
    static const struct { int ms, what, arg; } ev[] = {
        { 5, 1, 500 }, { 15, 1, 540 }, { 25, 1, 580 }, { 35, 3, 1 }, { 60, 3, 0 }, { 75, 2, 0 },
        { 100, 4, 1 }, { 110, 4, 1 }, { 120, 4, 1 }, { 135, 4, 0 }, { 150, 1, 700 }, { 160, 3, 1 },
        { 170, 4, 1 }, { 180, 5, 0 }, { 200, 3, 0 }, { 205, 4, 0 }, { 215, 2, 0 } };
    while (Step < (int)(sizeof(ev) / sizeof(ev[0])) && (long)(NOW_MS - T0) >= ev[Step].ms) {
        switch (ev[Step].what) {
        case 1: Finger(1, ev[Step].arg, 700); break;
        case 2: Finger(0, 0, 0); break;
        case 3: PadButton(ev[Step].arg); break;
        case 4: StickMove(5, 3, ev[Step].arg); break;
        case 5:
            if (Sc == SC_STICK) StickReset(400);
            else if (Sc == SC_FAST && M.on) { StickPut(0x09); StickPut(0x02); StickReset(120); }
            else if (Sc == SC_CUT && M.on) { StickPut(0x09); StickReset(400); }
            else if (Sc == SC_PAD || Sc == SC_PADPS2) PadReset(Sc == SC_PADPS2);
            break;
        }
        ++Step;
    }
}

#define BAD_START  1            /* the pad was not taken: it stays on PS/2 */
#define BAD_PS2    2            /* given back to PS/2 */
#define BAD_PAD    4            /* the pad is dead */
#define BAD_CLICK  8            /* its button is dead */
#define BAD_STICK  16
#define BAD_REGS   128          /* a register of the stick was changed */
#define BAD_QUIET  64           /* no byte to the stick any more in this boot, by the record */
#define BAD_STUCK  32           /* a button or finger still down at the end */
/* What a fault may still do, the outcomes the driver does not close yet; BAD_START, BAD_PS2
   and BAD_QUIET are defined ends and no fault of the recovery. */
#define OPEN_ENDS  0
#define DEFINED    (BAD_START | BAD_PS2 | BAD_QUIET)
static const char *const BadName[] = { "not taken, stays on PS/2", "given back to PS/2", "PAD DEAD",
                                       "PAD BUTTON DEAD", "STICK DEAD", "STUCK DOWN",
                                       "stick silenced after a cut command",
                                       "A REGISTER OF THE STICK CHANGED" };
static int WantStick = 1;

/* The state some time after the last event: 0 all well. */
static int Health(void)
{
    int bad = 0, i;

    if (!Active()) return BAD_PS2;
    if (Seen.buttons || Seen.contacts) bad |= BAD_STUCK;
    Seen.n = 0;
    Finger(1, 900, 400); Poll(100);
    if (!Seen.contacts) bad |= BAD_PAD;
    PadButton(1); Poll(100);
    if (!Seen.buttons) bad |= BAD_CLICK;
    PadButton(0); Poll(100);
    if (Seen.buttons && !(bad & BAD_CLICK)) bad |= BAD_STUCK;
    Finger(0, 0, 0); Poll(100);
    if (Seen.contacts) bad |= BAD_STUCK;
    for (i = 0; i < 4; i++) { StickMove(1, 0, 0); Poll(40); }
    Seen.x = Seen.y = 0;
    for (i = 0; i < 3; i++) { StickMove(7, 0, 1); Poll(40); }
    if (Seen.x != 21 || Seen.y || !(Seen.buttons & 1)) bad |= Silenced() ? BAD_QUIET : BAD_STICK;
    StickMove(0, 0, 0); Poll(60);
    if (Seen.buttons & 1) bad |= BAD_STUCK;
    if (!Active()) bad |= BAD_PS2;
    /* No setting is given: a stick that works keeps the registers of its power on. A byte
       written to it twice may be taken for an argument, which nothing here can undo. */
    if (!Silenced() && Fault[0].kind != FK_REPEAT && Fault[1].kind != FK_REPEAT &&
        (M.tp[0x4A] != 0x80 || M.tp[0x60] != 0x61 || M.tp[0x20] || M.tp[0x23] || M.tp[0x2C] || M.tp[0x2D]))
        bad |= BAD_REGS;
    return bad;
}

static unsigned long Window;            /* transfers in the time the faults are put in */
static unsigned long Used;              /* transfers of the whole run */

/* phase 0: faults from the driver's first transfer on, 1: from the first event on */
static int Run(int sc, int phase, long a, int ka, long b, int kb)
{
    int bad;

    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    Sc = sc;
    Step = 0;
    OnTransfer = NULL;
    Fault[0].at = a; Fault[0].kind = ka;
    Fault[1].at = b; Fault[1].kind = kb;
    if (!phase) FaultClock = 0;
    if (Start()) { Stop(); return BAD_START; }
    Poll(1500);
    if (!phase) Window = M.transfers;
    if (phase) { FaultClock = 0; }
    {
        unsigned long before = M.transfers;
        if (phase || sc != SC_PLAIN) {
            T0 = NOW_MS;
            OnTransfer = Script;
        }
        Poll(1000);
        if (phase) Window = M.transfers - before;
    }
    Poll(30000);
    OnTransfer = NULL;
    FaultClock = -1;
    bad = Health();
    Used = M.transfers;
    Stop();
    return bad;
}

static void Tell(int bad)
{
    int i;
    for (i = 0; i < 8; i++) if (bad & (1 << i)) printf(" %s;", BadName[i]);
}

/* Counts by outcome; the first few of each are named. */
static unsigned long Count[8], Runs, Dead, Unexpected;
static int Show;
static void Take(int sc, int phase, long a, int ka, long b, int kb)
{
    int bad = Run(sc, phase, a, ka, b, kb), i, tell = 0;

    ++Runs;
    if (bad & ~DEFINED) ++Dead;
    if (bad & ~(DEFINED | OPEN_ENDS)) ++Unexpected;
    /* a host that is only busy costs neither the running pad nor the stick */
    if (!kb && ka >= FK_BUSY && (bad & (BAD_PS2 | BAD_QUIET))) ++Unexpected;
    for (i = 0; i < 8; i++) if (bad & (1 << i)) { if ((long)Count[i] < Show) tell = 1; ++Count[i]; }
    if (tell) {
        printf("  %s of transfer %ld", KindName[ka], a);
        if (kb) printf(", %s of %ld", KindName[kb], b);
        printf(":");
        Tell(bad);
        printf("\n");
    }
}

static int AskOff;                      /* the setting StickResetCheck is 0 */
static int Odd(const char *what, int ok)
{
    if (!ok) printf("FAIL ");
    printf("%s: %u questions, %u set-ups\n", what, M.e9, M.enables);
    return !ok;
}

/* The question of record 0027, section 10.1, and what it costs a stick that has no
 * answer to it, or a wrong one. */
static int Questions(void)
{
    static const char *const name[] = { "a stick that answers", "refuses with FE", "refuses with FC", "says nothing",
                                        "says that it is off" };
    int i, k, kept, bad = 0;

    for (i = 0; i < 5; i++) {
        /* one read of its buffers is lost, it has not been reset, and it rests */
        ModelPower();
        memset(&Seen, 0, sizeof(Seen));
        NowUs = 1000000;
        OnTransfer = NULL;
        if (Start()) return 1;
        Poll(1500);
        M.noe9 = (mu8)(i < 4 ? i : 0);
        M.badbit = (mu8)(i == 4);
        for (k = 0; k < 3; k++) {
            StickMove(1, 1, 0);
            Poll(5);
            Fault[0].at = 1; Fault[0].kind = FK_LOST; FaultClock = 0;
            StickMove(1, 1, 0);
            Poll(40);
            Fault[0].at = 0; Fault[0].kind = FK_LOST; FaultClock = 0;
            Poll(200000);
            FaultClock = -1;
        }
        if (i == 4) {                   /* a new set-up of the pad does not ask it anew */
            unsigned asked = M.e9;

            PadReset(0);
            Poll(3000);
            Fault[0].at = 1; Fault[0].kind = FK_LOST; FaultClock = 0;
            StickMove(1, 1, 0);
            Poll(5000);
            FaultClock = -1;
            bad |= Odd("  and behind a reset of the pad", M.e9 == asked && M.enables == 3);
            M.enables = 2;
        }
        bad |= Odd(name[i], M.e9 && M.e9 <= (i ? 24u : 3u) && M.enables <= (i == 4 ? 2u : 1u) && !Health());
        Stop();
    }
    /* the host held for long as the stick's set-up begins: longer than its waits */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    M.busy_until = NOW_MS + 4000;
    Poll(30000);
    bad |= Odd("a host held for 4 s at the stick's set-up", !Health());
    Stop();
    /* F03 fails for good behind a reset of the pad: the button its last packet pressed */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1500);
    StickMove(1, 0, 1);
    Poll(100);
    k = Seen.buttons;
    M.nof03 = 1;
    PadReset(0);
    Poll(20000);
    bad |= Odd("a pad that comes back without its stick", k && !Seen.buttons && Active());
    Stop();
    /* two resets whose replies are lost, with use between them */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1500);
    for (k = 0; k < 2; k++) {
        StickMove(1, 1, 0);
        Fault[0].at = 1; Fault[0].kind = FK_LOST; FaultClock = 0;
        StickReset(400);
        M.bat = 0;                      /* the reply never comes */
        Poll(5000);
        FaultClock = -1;
        for (i = 0; i < 10; i++) { StickMove(1, 1, 0); Poll(20); }
    }
    bad |= Odd("two resets that went unheard", M.enables == 3 && !Health());
    Stop();
    /* it moves, and the bus fails at every fifth transfer for a long time */
    ModelPower();
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1500);
    for (k = 0; k < 1500; k++) {
        StickMove(1, 1, k / 100 & 1);
        Fault[0].at = k % 5; Fault[0].kind = 1 + k % 3; FaultClock = 0;
        Poll(20);
    }
    FaultClock = -1;
    bad |= Odd("a stick that moves on a failing bus", M.e9 == 0 && Active());
    Stop();
    /* A host that is missed at one look in every set-up of the pad, behind the last write */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1500);
    M.snatch = 1;
    PadReset(0);
    Poll(1000);
    bad |= Odd("a host missed in every set-up", !Health());
    Stop();
    /* A held host anywhere in a set-up of the pad: no byte to the stick before its end */
    for (i = 0, kept = 1; i < 120; i++) {
        ModelPower();
        memset(&Seen, 0, sizeof(Seen));
        NowUs = 1000000;
        if (Start()) return 1;
        Poll(1500);
        M.early = 0;
        Fault[0].at = i; Fault[0].kind = FK_BUSY; FaultClock = 0;
        PadReset(0);
        Poll(3000);
        FaultClock = -1;
        kept &= !M.early && M.enables == 2;
        Stop();
    }
    bad |= Odd("the pad set up before its stick", kept);
    /* A pad that resets itself right behind each of four set-ups: its levels are read on */
    ModelPower();
    memset(M.reg + 0xD7, 0, 6);
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1000);
    M.again = 4;
    PadReset(0);
    Poll(3000);
    Finger(1, 900, 400);
    PadButton(1);
    Poll(200);
    k = Seen.contacts && Seen.buttons;
    Finger(0, 0, 0);
    PadButton(0);
    Poll(200);
    bad |= Odd("a pad that resets itself behind every set-up", k && !Seen.contacts && !Seen.buttons && Active());
    Stop();
    /* the GPIO query fails for good over a reset, the button held */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1000);
    PadButton(1);
    Poll(50);
    M.nogpio = 1;
    PadReset(0);
    Poll(2000);
    k = Seen.buttons & 1;
    PadButton(0);
    Poll(200);
    bad |= Odd("a GPIO query that fails over a set-up", k && !Seen.buttons && !Health());
    Stop();
    /* and with it the levels, the button let go meanwhile; and the sensor too */
    for (i = 2; i < 4; i++) {
        ModelPower();
        memset(&Seen, 0, sizeof(Seen));
        NowUs = 1000000;
        if (Start()) return 1;
        Poll(1000);
        PadButton(1);
        Poll(50);
        M.nogpio = (mu8)i;
        PadReset(0);
        M.reg[M_GPIO] = 0xFF;
        Poll(6000);
        k = !Seen.buttons;
        M.nogpio = 0;
        Poll(3000);
        PadButton(1);
        Poll(200);
        k &= !Active() || Seen.buttons & 1;
        bad |= Odd("button levels that cannot be read", k);
        Stop();
    }
    /* a button function without an interrupt of its own: its level is seen beside others */
    ModelPower();
    M.reg[0xDD + 4] = 0;
    memset(M.reg + 0xD7, 0, 6);
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1000);
    M.reg[M_GPIO] = 0xFE;
    for (i = 0; i < 2; i++) {
        Fault[0].at = 0; Fault[0].kind = FK_LOST; FaultClock = 0;
        Poll(100);
        FaultClock = -1;
        if (!i) k = Seen.buttons & 1;
        M.nogpio = 2;
        M.reg[M_GPIO] = 0xFF;
    }
    Poll(6000);
    bad |= Odd("a button without an interrupt", k && !Seen.buttons);
    Stop();
    /* a pad served from its levels, whose stick resets itself unheard */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1500);
    M.says = 1;
    PadReset(0);
    Poll(10000);
    StickMove(1, 1, 0);
    Poll(100);
    StickReset(400);
    M.bat = 0;
    for (i = 0; i < 8; i++) {
        Fault[0].at = i; Fault[0].kind = FK_LOST; FaultClock = 0;
        Poll(20);
    }
    FaultClock = -1;
    k = !M.on;
    Poll(10000);
    bad |= Odd("a stick reset behind a pad served from its levels", k && M.on);
    Stop();
    /* the head of a release comes, its rest never does: a stick that answers, one that does
       not, and one that is not asked */
    for (i = 0; i < 3; i++) {
        ModelPower();
        memset(&Seen, 0, sizeof(Seen));
        NowUs = 1000000;
        AskOff = i == 2;
        if (Start()) return 1;
        Poll(1500);                     /* NT reads the setting with the stick's set-up */
        AskOff = 0;
        M.noe9 = (mu8)(i == 1 ? 3 : 0);
        StickMove(1, 0, 1);
        Poll(100);
        M.buttons = 0;
        StickPut(0x08);
        Poll(i == 1 ? 5000 : 700);
        bad |= Odd("a release cut behind its head", !(Seen.buttons & 1));
        Stop();
    }
    /* a gap between the polls with nothing in the buffers, and much later a full block */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    AskOff = 1;
    if (Start()) return 1;
    Poll(1500);
    AskOff = 0;
    NowUs += 400000;
    Poll(500);
    for (i = 0; i < 3; i++) StickMove(1, 0, 1);
    Poll(500);
    bad |= Odd("a full block long behind a gap", Seen.buttons & 1);
    Stop();
    /* The pad's own button is held over a reset, and the host is another's twice meanwhile */
    for (i = 0, kept = 1; i < 60; i++)
        for (k = 1; k < 90; k++) {
            ModelPower();
            memset(&Seen, 0, sizeof(Seen));
            NowUs = 1000000;
            if (Start()) return 1;
            Poll(1000);
            PadButton(1);
            Poll(50);
            Fault[0].at = i; Fault[0].kind = FK_LOOK;
            Fault[1].at = i + k; Fault[1].kind = FK_LOOK;
            FaultClock = 0;
            PadReset(0);
            Poll(1500);
            FaultClock = -1;
            Fault[1].at = -1;
            kept &= Seen.buttons & 1;
            Stop();
        }
    bad |= Odd("the pad's button held over its set-up", kept);
    /* A button held at rest, and one read of the buffers is lost: it stays down when the stick
       says so, and one let go in that read comes up, whether or not the stick answers. */
    for (i = 0; i < 4; i++) {
        int down = 1;
        unsigned long lost, up = 0;

        ModelPower();
        memset(&Seen, 0, sizeof(Seen));
        NowUs = 1000000;
        if (Start()) return 1;
        Poll(1500);
        StickMove(1, 0, 1);
        Poll(100);
        if (i > 1) M.noe9 = 3;
        Fault[0].at = 1; Fault[0].kind = FK_LOST; FaultClock = 0;
        StickMove(0, 0, !(i & 1));
        lost = NOW_MS;
        for (k = 0; k < 1600; k++) {
            Poll(5);
            if (k == 40) FaultClock = -1;
            if (down && !(Seen.buttons & 1)) { down = 0; up = NOW_MS - lost; }
        }
        printf("  up after %lu ms\n", up);
        bad |= Odd(i & 1 ? "a release lost" : i ? "a held button, a mute stick" : "a held button and a lost read",
                   !i ? down : !down && (i == 1 ? up <= 250 : up >= 3500 && up <= 4500));
        M.noe9 = 0;
        StickMove(0, 0, 0);
        Poll(100);
        bad |= Health() != 0;
        Stop();
    }
    /* motion past the range on one axis behind a loss */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1500);
    Fault[0].at = 1; Fault[0].kind = FK_LOST; FaultClock = 0;
    StickMove(1, 1, 0);
    Poll(20);
    FaultClock = -1;
    StickPut(0x88); StickPut(0x09); StickPut(0xFF);
    StickMove(1, 0, 0);
    Poll(20);
    k = Seen.buttons;
    StickPut(0x48); StickPut(0x09); StickPut(0x08);
    StickMove(1, 0, 0);
    Poll(20);
    bad |= Odd("motion past the range", !k && !Seen.buttons && !Health());
    Stop();
    /* A packet cut by a lost read, and behind it motion whose bytes look like the first of a
       packet: no button goes down that the stick never pressed, and what it did stays right. */
    for (i = 0; i < 6; i++) {
        static const mu8 x[3] = { 0x09, 0x0A, 0x2F };
        int pressed = 0;

        ModelPower();
        memset(&Seen, 0, sizeof(Seen));
        NowUs = 1000000;
        if (Start()) return 1;
        Poll(1500);
        for (k = 0; k < 6; k++) {
            if (!k) {
                StickPut(0x08);
                if (i > 2) StickPut(x[i % 3]);
                Fault[0].at = 1; Fault[0].kind = FK_LOST; FaultClock = 0;
                Poll(10);
                FaultClock = -1;
                if (i < 3) StickPut(x[i % 3]);
                StickPut(x[(i + 1) % 3]);
            } else StickMove(x[i % 3], x[(i + 1) % 3], 0);
            Poll(3);
            pressed |= Seen.buttons;
            Poll(10);
            pressed |= Seen.buttons;
        }
        Poll(5000);
        bad |= Odd("motion that looks like first bytes", !pressed && !Seen.buttons && !Health());
        Stop();
    }
    /* A read of the buffers that has not run, for the host was another's, lost nothing: the
       button in use stays down and nothing is asked. */
    ModelPower();
    memset(&Seen, 0, sizeof(Seen));
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1500);
    StickMove(1, 0, 1);
    Poll(100);
    for (i = 0, k = 1; i < 6; i++) {
        StickMove(1, 0, 1);
        Fault[0].at = i; Fault[0].kind = FK_LOOK; FaultClock = 0;
        for (kept = 0; kept < 30; kept++) { Poll(4); k &= Seen.buttons & 1; }
        FaultClock = -1;
        Poll(3000);
    }
    Poll(5000);
    bad |= Odd("a host missed at one look", k && (Seen.buttons & 1) && !M.e9);
    Stop();
    /* The same use of a healthy bus with the question on and off, its last packet
       18 AA 00, which holds the bytes of a reset reply. */
    {
        unsigned long used[2];

        for (i = 0; i < 2; i++) {
            ModelPower();
            NowUs = 1000000;
            AskOff = i;
            if (Start()) return 1;
            Poll(1500);
            for (k = 0; k < 30; k++) { StickMove(k & 1 ? 0xFA - 256 : 3, k, k / 10 & 1); Poll(20); }
            StickMove(0xAA - 256, 0, 0);
            Poll(20000);
            used[i] = M.transfers;
            Stop();
        }
        AskOff = 0;
        bad |= Odd("a healthy bus: no transfer more than without the question", used[0] == used[1] && !M.e9);
    }
    /* the setting */
    AskOff = 1;
    for (i = 0, k = 0, kept = 1; i < 200; i++) {
        k |= Run(SC_STICK, 1, i, FK_LOST, -1, 0);
        kept &= !M.e9;
    }
    AskOff = 0;
    bad |= Odd("the setting off, a reset with one read lost", kept && (k & BAD_STICK));
    /* a pad without F03 that reset itself, its button let go meanwhile */
    ModelPower();
    memset(M.reg + 0xD7, 0, 6);
    NowUs = 1000000;
    if (Start()) return 1;
    Poll(1000);
    PadButton(1);
    Poll(100);
    k = Seen.buttons;
    PadReset(0);
    M.reg[M_GPIO] = 0xFF;
    Poll(1000);
    bad |= Odd("a pad without F03 that reset itself", k && !Seen.buttons && Active());
    Stop();
    /* A button held at rest while polls stay away and the buffers run over stays down, for
       the stick says that it is down; one let go in that time comes up. */
    for (i = 0; i < 4; i++) {
        ModelPower();
        NowUs = 1000000;
        memset(&Seen, 0, sizeof(Seen));
        AskOff = i == 3;
        if (Start()) return 1;
        Poll(1500);                     /* NT reads the setting with the stick's set-up */
        AskOff = 0;
        M.noe9 = (mu8)(i == 2 ? 3 : 0);
        StickMove(0, 0, 1);
        Poll(100);
        for (k = 0; k < 8; k++) StickMove(1, 0, 1);
        if (i) StickMove(0, 0, 0);
        NowUs += 400000;
        Poll(5000);
        bad |= Odd(i ? "a button let go unseen" : "a button held at rest",
                   (i > 1 || M.e9 == 1) && (Seen.buttons & 1) == !i);
        Stop();
    }
    return bad;
}

/* A host that is another's at one look, and one of the next transfers fails: what has not run
 * lost nothing, what ran did. */
static int Beside(void)
{
    int sc, kb, all = 0;
    long a, d, n;

    memset(Count, 0, sizeof(Count));
    Runs = Dead = Unexpected = 0;
    for (sc = 0; sc < SC_COUNT; sc++) {
        (void)Run(sc, 1, -1, 0, -1, 0);
        n = (long)Window;
        for (a = 0; a < n; a++) for (d = 0; d < 4; d++)
            for (kb = 1; kb < FK_STALL; kb++) Take(sc, 1, a, FK_LOOK, a + d, kb);
    }
    all = Unexpected != 0;
    printf("%sa host missed at one look beside a fault: %lu runs, %lu bad\n", all ? "FAIL " : "", Runs, Dead);
    return all;
}

static int Sweep(int pairs, long limit)
{
    int phase, sc, ka, kb, i, all = 0;
    long a, b, n;

    for (phase = 0; phase < 2; phase++)
        for (sc = 0; sc < SC_COUNT; sc++) {
            if (!phase && sc) continue;
            memset(Count, 0, sizeof(Count));
            Runs = Dead = Unexpected = 0;
            i = Run(sc, phase, -1, 0, -1, 0);
            n = (long)Window;
            if (n > limit) n = limit;
            printf("%s, %s: %ld transfers, without a fault:", phase ? "streaming" : "set-up", ScName[sc], n);
            if (i) Tell(i); else printf(" well");
            printf("\n");
            if (i & ~(DEFINED | OPEN_ENDS)) ++Unexpected;
            for (a = 0; a < n; a++)
                for (ka = 1; ka < FK_KINDS; ka++) {
                    if (!pairs) { Take(sc, phase, a, ka, -1, 0); continue; }
                    for (b = a + 1; b < n; b++)
                        for (kb = 1; kb < FK_KINDS; kb++) Take(sc, phase, a, ka, b, kb);
                }
            printf("  => %lu runs, %lu bad;", Runs, Dead);
            for (i = 0; i < 8; i++) if (Count[i]) printf(" %s %lu;", BadName[i], Count[i]);
            printf("\n");
            fflush(stdout);
            if (Unexpected) {
                printf("FAIL %s, %s\n", phase ? "streaming" : "set-up", ScName[sc]);
                all = 1;
            }
        }
    return all;
}
#endif
