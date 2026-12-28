/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tps2gate.c - host fixture of the FocalTech gate in the NT 3.1 to 4.0
 * controller driver (record 0027 section 3.2) and of its absolute sink for
 * the Lifebook touch screen (section 7), and of its single send for a
 * Sentelic pad (section 6.3). The real ntps2.c runs with the real
 * PS/2 core in polled mode against an i8042 with the scripted device of
 * focaldev.h on its aux port and no keyboard.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ntdrv.h"
#include "ps2priv.h"
#include "smbtp.h"
#include "focaldev.h"

static int Fails;
static void check(int ok, const char *what)
{
    if (!ok) Fails++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

/* ---- the controller and the kernel ---- */
static FOCALDEV Dev;
static ULONG NowUs;
static UCHAR Command, Ccb;
static int CcbReply;
static char Log[2048];

static UCHAR READ_PORT_UCHAR(PUCHAR port)
{
    if (((size_t)port & 0xFF) == 0x64) return CcbReply ? 0x01 : Dev.tail == Dev.head ? 0 : 0x21;
    if (CcbReply) {
        CcbReply = 0;
        return Ccb;
    }
    return (UCHAR)fd_get(&Dev);
}
static unsigned AuxBytes, GoneAt = ~0U; /* the device is pulled out behind this many bytes */
static void WRITE_PORT_UCHAR(PUCHAR port, UCHAR v)
{
    if (((size_t)port & 0xFF) == 0x64) {
        Command = v;
        if (v == 0x20) CcbReply = 1;
        return;
    }
    if (Command == 0xD4) {
        AuxBytes++;
        if (Dev.writes < GoneAt) fd_write(&Dev, v);
    }
    else if (Command == 0x60) Ccb = v;
    Command = 0;                                /* a keyboard byte: nobody answers */
}
static void KeStallExecutionProcessor(ULONG us) { NowUs += us; }
static void KeInitializeSpinLock(PKSPIN_LOCK s) { (void)s; }
static void KeAcquireSpinLock(PKSPIN_LOCK s, KIRQL *i) { (void)s; *i = 0; }
static void KeReleaseSpinLock(PKSPIN_LOCK s, KIRQL i) { (void)s; (void)i; }
static void KeInitializeDpc(PKDPC d, PKDEFERRED_ROUTINE f, PVOID c) { (void)d; (void)f; (void)c; }
static BOOLEAN KeInsertQueueDpc(PKDPC d, PVOID a, PVOID b) { (void)d; (void)a; (void)b; return FALSE; }
static ULONG HalGetInterruptVector(INTERFACE_TYPE t, ULONG b, ULONG l, ULONG v, KIRQL *i, KAFFINITY *a)
{ (void)t; (void)b; (void)l; (void)v; *i = 0; *a = 0; return 0; }
static NTSTATUS IoConnectInterrupt(PKINTERRUPT *o, PKSERVICE_ROUTINE s, PVOID c, PKSPIN_LOCK k, ULONG v,
                                   KIRQL i, KIRQL si, KINTERRUPT_MODE m, BOOLEAN sh, KAFFINITY a, BOOLEAN fs)
{ (void)o; (void)s; (void)c; (void)k; (void)v; (void)i; (void)si; (void)m; (void)sh; (void)a; (void)fs; return -1; }
static BOOLEAN KeSynchronizeExecution(PKINTERRUPT i, PKSYNCHRONIZE_ROUTINE s, PVOID c) { (void)i; return s(c); }
static BOOLEAN NtI8042prtActive(void) { return FALSE; }

void UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int UsbFormat(char *b, int size, const char *f, ...)
{
    va_list ap;
    int n;
    va_start(ap, f);
    n = vsnprintf(b, (size_t)size, f, ap);
    va_end(ap);
    return n;
}
void UsbLog(ULONG level, const char *f, ...)
{
    size_t n = strlen(Log);
    va_list ap;
    (void)level;
    va_start(ap, f);
    if (n < sizeof(Log)) vsnprintf(Log + n, sizeof(Log) - n, f, ap);
    va_end(ap);
}
static ULONG WantTouchpad = 1;
ULONG OsGetConfig(const char *n, ULONG d) { return strcmp(n, "Ps2Touchpad") ? d : WantTouchpad; }
ULONG OsTimeMs(void) { return NowUs / 1000; }
void OsStallUs(ULONG u) { NowUs += u; }
void OsSleepMs(ULONG m) { NowUs += m * 1000; }
void OsKbdInput(const USB_KEY_EVENT *e, ULONG c) { (void)e; (void)c; }
void SmbusSetPs2GiveBack(SMB_PS2_GIVE_BACK f) { (void)f; }
BOOLEAN SmbusTouchpadTakeOver(const SMB_PS2_IO *io) { (void)io; return FALSE; }

static USB_MOUSE_EVENT Last;
static unsigned Events, Buttons;
static LONG SumX, SumY;
void OsMouseInput(const USB_MOUSE_EVENT *e)
{
    Last = *e;
    Events++;
    if (!e->Absolute) { SumX += e->X; SumY += e->Y; }
    if (e->ButtonFlags & UMOU_LEFT_DOWN) Buttons |= 1;
    if (e->ButtonFlags & UMOU_LEFT_UP) Buttons &= ~1U;
}

/* ---- the host identity ---- */
static WH_PS2_IDENTITY Host;
static unsigned HostCalls;
ULONG RdcGetConfig(const char *n, ULONG d) { (void)n; return d; }
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    HostCalls++;
    *id = Host;
    return port == PS2PAD_AUX_PORT ? WH_OK : WH_ABSENT;
}
#include "vmmdev.h"

#define PS2_NT_CLOCK_TEST
#include "ntps2.c"
#include "gateengine.h"

/* ---- driving it ---- */
static unsigned TakeOvers;
static BOOLEAN take_over(const SMB_PS2_IO *io) { (void)io; TakeOvers++; return FALSE; }

static void poll(void)
{
    NtPs2Poll();
    Ps2Dpc(NULL, NULL, NULL, NULL);
}
static void run(ULONG ms)
{
    while (ms >= 10) {
        poll();
        NtPs2Service();
        poll();
        NowUs += 10000;
        ms -= 10;
    }
}
static void boot(int family, const char *pnp, const char *product)
{
    memset(&Host, 0, sizeof(Host));
    strcpy(Host.pnp[0], pnp);
    strcpy(Host.product, product);
    HostCalls = 0;
    fd_init(&Dev, family);
    CcbReply = 0;
    Ccb = 0x30;
    Log[0] = 0;
    Events = Buttons = TakeOvers = 0;
    SumX = SumY = 0;
    NowUs += 1000000;
    NtPs2SetSmbusTakeOver(take_over);
}
static void wire(const unsigned char *p, int n) { int i; for (i = 0; i < n; i++) fd_put(&Dev, p[i]); }

#if PS2_FAM_FOCALTECH
static void healthy(void)
{
    unsigned char p[6];
    unsigned from;

    boot(FD_FOCAL, "FLT0101", "");
    NtPs2Init();
    check(Ps.Aux && Ps.Native && !Dev.bad && Dev.enabled && Dev.resets == 1, "native: the family's set-up alone at start");
    check(!TakeOvers, "gate: the SMBus identification is not offered the pad");
    foc_touch(p, 1, 0);
    wire(p, 6);
    foc_abs(p, 1, 900, 900, 1, 1);
    wire(p, 6);
    run(20);
    foc_rel(p, 1, 30, 20, 0, 0, 0, 1);
    wire(p, 6);
    run(20);
    check(SumX == 30 && SumY == -20 && Buttons == 1, "native: a finger moves the pointer");
    from = Dev.nsent;
    fd_self_reset(&Dev);
    run(1500);
    check(Ps.Native && Dev.native && Dev.nsent > from && !Dev.bad && Buttons == 0,
          "native: after a reset reply the family's set-up alone, and the button goes up");
    check(!NtPs2HandOver(take_over) && !TakeOvers && !Dev.bad, "gate: a live hand-over is refused");
    check(HostCalls <= 3, "gate: the paths read the stored answer");
    HoldLiveAux();
    from = Dev.nsent;
    check(MouseReset() && MouseSetup() && Ps.Native && !Dev.bad, "native: a restored pad takes the same path");
    SyncAuxState(FinishLiveAux, NULL);
}

static void failed_setup(void)
{
    unsigned at, served = 1, bare = 1, clean = 1, moves = 1;

    for (at = 1; at < 23; at++) {               /* write 0 is Set Defaults, whose failure is allowed */
        boot(FD_FOCAL, "FLT0102", "");
        Dev.fail_at = (int)at;
        Dev.fail_how = at & 1 ? FD_FAIL_REFUSE : FD_FAIL_SILENT;
        if (at == 22) {                         /* past the enable: a pad of no size */
            Dev.fail_at = -1;
            Dev.size_x = 0;
        }
        NtPs2Init();
        if (!Ps.Aux || Ps.Native || Ps.Pad.Gate != PS2_GATE_OWNED_BARE || Ps.Mouse.id) served = 0;
        if (fd_sent(&Dev, Dev.nsent - 2) != 0xFF || fd_sent(&Dev, Dev.nsent - 1) != 0xF4 || !Dev.enabled || Dev.native)
            bare = 0;
        if (Dev.bad || TakeOvers) clean = 0;
        fd_motion(&Dev, 6, 2, 1);
        fd_motion(&Dev, 1, 1, 1);
        run(30);
        if (SumX != 7 || SumY != -3 || Buttons != 1) moves = 0;
    }
    check(served, "failure: an idle device is recovered at every byte and kept bare");
    check(bare, "failure: the recovery is a reset and an enable");
    check(clean, "failure: no forbidden command from the start to the recovery");
    check(moves, "failure: the plain three-byte path serves it");
}

static void recovery(void)
{
    static const struct { int skip, how; const char *step, *what; } steps[] = {
        { 0, FD_FAIL_REFUSE, "step 1", "give up: a refused reset" },
        { 0, FD_FAIL_BAT, "step 2", "give up: a failed self test" },
        { 0, FD_FAIL_ID, "step 3", "give up: a wrong id" },
        { 1, FD_FAIL_SILENT, "step 4", "give up: an unanswered enable" }
    };
    unsigned i, from;

    for (i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        boot(FD_FOCAL, "FLT0103", "");
        Dev.size_y = 0;
        NtPs2Init();
        fd_motion(&Dev, 1, 0, 0);
        run(400);
        Dev.fail_at = (int)Dev.writes + steps[i].skip;
        Dev.fail_how = steps[i].how;
        from = Dev.nsent;
        Log[0] = 0;
        fd_self_reset(&Dev);
        run(4000);
        check(!Ps.Aux && strstr(Log, steps[i].step) != NULL && Dev.nsent == from + (unsigned)steps[i].skip + 1 && !Dev.bad,
              steps[i].what);
        fd_self_reset(&Dev);
        run(1000);
        fd_motion(&Dev, 4, 0, 0);
        run(30);
        check(Ps.Aux && SumX == 5 && !Dev.bad, "give up: a reset reply brings the device back");
    }
    boot(FD_FOCAL, "FLT0103", "");
    Dev.size_y = 0;
    NtPs2Init();
    fd_motion(&Dev, 1, 0, 1);
    run(400);
    from = Dev.nsent;
    fd_self_reset(&Dev);
    run(1000);
    check(fd_only_bare(&Dev, from) && Dev.nsent == from + 2 && Buttons == 0 && Dev.enabled,
          "reset: reset and enable alone, and the button goes up");
    HoldLiveAux();
    from = Dev.nsent;
    check(MouseReset() && MouseSetup() && fd_only_bare(&Dev, from), "restore: reset and enable alone");
    SyncAuxState(FinishLiveAux, NULL);
    check(!NtPs2HandOver(take_over) && !TakeOvers, "gate: a bare pad is not handed to the SMBus side");
    WantTouchpad = 0;
    boot(FD_FOCAL, "FLT0101", "");
    NtPs2Init();
    check(Ps.Aux && !Ps.Native && fd_only_bare(&Dev, 0), "gate: without native pads reset and enable alone");
    WantTouchpad = 1;
}
#else
static void bare_gate(void)
{
    boot(FD_FOCAL, "FLT0101", "");
    NtPs2Init();
    check(Ps.Aux && !Ps.Native && Ps.Pad.Gate == PS2_GATE_BARE && fd_only_bare(&Dev, 0) && Dev.nsent == 2 && !TakeOvers,
          "bare: reset and enable are the whole set-up");
    fd_motion(&Dev, 5, 0, 0);
    run(400);
    check(SumX == 5, "bare: served as a plain mouse");
    fd_self_reset(&Dev);
    run(1000);
    check(fd_only_bare(&Dev, 0) && Ps.Pad.Gate == PS2_GATE_BARE, "bare: and set up the same way after a reset");
}
#endif

static void single_send(void)
{
    unsigned char p[4];
    int at;

    boot(FD_SENTELIC, "PNP0F13", "");
    NtPs2Init();
    at = fd_sent_at(&Dev, FspRead0, 7);
    check(Ps.Aux && Ps.Native && Ps.Pad.Proto == PS2PAD_SENTELIC && Dev.native, "once: a Sentelic pad is found");
    check(at >= 0, "once: each refused byte goes out once");
    fsp_abs(p, 400, 300, 0);
    wire(p, 4);
    fsp_abs(p, 440, 320, 1);
    wire(p, 4);
    run(20);
    check(SumX == 40 && SumY == 20 && Buttons == 1, "once: its finger moves the pointer");
    fd_self_reset(&Dev);
    run(1500);
    check(Ps.Native && Dev.native && Dev.enabled, "once: found again after a reset reply");
    boot(FD_SENTELIC, "PNP0F13", "");
    Dev.fail_at = at;
    Dev.fail_how = FD_FAIL_AGAIN;
    NtPs2Init();
    check(Ps.Native && fd_sent(&Dev, (unsigned)at) == 0xF3 && fd_sent(&Dev, (unsigned)at + 1) == 0xF3,
          "once: an ordinary command is still repeated");
}

/* A pad that takes its native set-up and refuses the enable behind it. */
static void refused_enable(void)
{
    static const int how[] = { FD_FAIL_REFUSE, FD_FAIL_SILENT };
    unsigned i, enable, served = 1, bytes;

    boot(FD_LIFEBOOK, "PNP0F13", "LifeBook B142");
    NtPs2Init();
    enable = Dev.writes - 1;
    check(Ps.Native && fd_sent(&Dev, enable) == 0xF4, "enable: the last byte of the set-up");
    for (i = 0; i < 2; i++) {
        boot(FD_LIFEBOOK, "PNP0F13", "LifeBook B142");
        Dev.fail_at = (int)enable;
        Dev.fail_how = how[i];
        NtPs2Init();
        fd_motion(&Dev, 5, 0, 0);
        run(30);
        if (!Ps.Aux || Ps.Native || Ps.Mouse.id != 4 || Dev.native || !Dev.enabled || SumX != 5 ||
            fd_sent(&Dev, enable + 2) != 0xFF) served = 0;
    }
    check(served, "enable: a pad that refuses it is reset and served as a plain mouse");
    boot(FD_LIFEBOOK, "PNP0F13", "LifeBook B142");
    GoneAt = enable;
    AuxBytes = 0;
    NtPs2Init();
    bytes = AuxBytes;
    run(3000);
    check(!Ps.Aux && !Ps.Native && bytes == enable + 3 && AuxBytes == bytes, "enable: a device that is gone stays given up");
    GoneAt = ~0U;
}

static void others(void)
{
    unsigned char p[3];

    boot(FD_MOUSE, "PNP0F13", "");
    NtPs2Init();
    check(Ps.Aux && !Ps.Native && Ps.Mouse.id == 4 && Dev.bad && TakeOvers == 1, "open: another mouse is set up as before");
    boot(FD_LIFEBOOK, "PNP0F13", "LifeBook B142");
    NtPs2Init();
    check(Ps.Aux && Ps.Native && Ps.Pad.Proto == PS2PAD_LIFEBOOK && Dev.native, "touch screen: identified");
    life3(p, 512, 256, 1, 0);
    wire(p, 3);
    run(20);
    check(Events == 1 && Last.Absolute && Last.X == 32767 && Last.Y == 49151 && Buttons == 1,
          "touch screen: an absolute event with the press");
    p[0] = 0x08; p[1] = 3; p[2] = 0;
    wire(p, 3);
    run(20);
    check(Events == 2 && !Last.Absolute && SumX == 3 && Buttons == 1, "touch screen: the pad's motion stays relative");
    life3(p, 0, 0, 0, 0);
    wire(p, 3);
    run(20);
    check(Last.Absolute && Last.X == 32767 && Buttons == 0, "touch screen: the lift");
}

/* Record 0027 section 7: the queue is read behind the decode loop, and the
   mouse is never handed to the SMBus side. */
static void vmware(void)
{
    static const unsigned char p[3] = { 0x08, 0x01, 0x00 };
    unsigned before;

    Hypervisor = "VMwareVMware";
    memset(&Bd, 0, sizeof(Bd));
    Bd.present = 1;
    Bd.version = 0x3442554AUL;
    boot(FD_MOUSE, "PNP0F13", "");
    NtPs2Init();
    check(Ps.Aux && Ps.Native && Ps.Pad.Proto == PS2PAD_VMMOUSE && Bd.absolute, "vmware: the absolute pointer is on");
    record(0x20, 0x1234, 0x5678, 0);
    wire(p, 3);
    run(20);
    check(Events == 1 && Last.Absolute && Last.X == 0x1234 && Last.Y == 0x5678 && Buttons == 1,
          "vmware: a queued record is delivered");
    before = TakeOvers;
    check(!NtPs2HandOver(take_over) && TakeOvers == before && Bd.enabled, "vmware: not handed to the SMBus side");
    NtPs2Shutdown();
    check(!Bd.enabled, "vmware: the shutdown switches it off");
    Bd.present = 1;
    boot(FD_MOUSE, "PNP0F13", "");
    Dev.fail_at = 1;            /* the enable behind the set-up: the reset, then F4 */
    Dev.fail_how = FD_FAIL_REFUSE;
    NtPs2Init();
    check(!Ps.Native && !Bd.enabled, "vmware: a refused enable gives the backdoor back");
    Hypervisor = NULL;
}

int main(void)
{
#if PS2_FAM_FOCALTECH
    healthy();
    failed_setup();
    recovery();
#else
    bare_gate();
#endif
    others();
    refused_enable();
    vmware();
#if PS2_FAM_SENTELIC
    single_send();
#endif
    printf("%d failure(s)\n", Fails);
    return Fails != 0;
}

/* vmwhost.c: the look for the VMware Tools mouse driver, tvmwtools.c */
void VmwHostStart(void) {}
