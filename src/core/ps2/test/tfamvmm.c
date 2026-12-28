/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfamvmm.c - host fixtures of the VMware absolute mouse (record 0027 section
 * 7). The backdoor is scripted after Linux v6.12
 * drivers/input/mouse/vmmouse.c. Built per host profile (NT, DOS and 9x) and
 * once with the family masked off; run-famvmm.py builds the set and its
 * planted faults.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ps2priv.h"

static int Fails;
static void check(int ok, const char *what)
{
    if (!ok) Fails++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

#include "vmmdev.h"

/* ---- the host ---- */
static WH_PS2_IDENTITY Host;
static int HostKnown;
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    if (port != PS2PAD_AUX_PORT || !HostKnown) return WH_ABSENT;
    *id = Host;
    return WH_OK;
}
wh_s32 wh_ps2_send_once(const PS2PAD_IO *io, wh_u8 byte) { return wh_ps2_send(io, byte); }
wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address, wh_u32 caps, wh_u8 *route)
{ (void)port; (void)family; (void)address; (void)caps; (void)route; return WH_UNSUPPORTED; }
wh_s32 wh_stall_us(wh_u32 host, wh_u16 us) { (void)host; (void)us; return WH_OK; }
ULONG Ps2ProbeTimeMs(void) { return 0; }

#ifdef PS2_DOS9X
ULONG Ps2DosTimeMs(void) { return 0; }
void Ps2DosQuery(UCHAR a, UCHAR b, const UCHAR *c) { (void)a; (void)b; (void)c; }
void Ps2DosReport(const UCHAR *a, unsigned b) { (void)a; (void)b; }
void Ps2DosElanIdentify(PS2PAD *p) { (void)p; }
void Ps2DosAlpsIdentify(UCHAR a, const UCHAR *b, const UCHAR *c, const UCHAR *d)
{ (void)a; (void)b; (void)c; (void)d; }
void Ps2DosReleaseEngine(PS2PAD *p) { (void)p; }
void Ps2DosAlpsRelative(PS2PAD *p, const UCHAR *a, LONG b, LONG c, BOOLEAN d)
{ (void)p; (void)a; (void)b; (void)c; (void)d; }
void Ps2DosSynIdentify(ULONG a) { (void)a; }
void Ps2DosSynQuery(UCHAR a, const UCHAR *b) { (void)a; (void)b; }
void Ps2DosSynEvidence(PS2PAD *p) { (void)p; }
void Ps2DosSynRefused(const PS2PAD *p) { (void)p; }
void Ps2DosSynRange(const PS2PAD *p) { (void)p; }
void Ps2DosSynMode(UCHAR a) { (void)a; }
void Ps2DosStick(PS2PAD *p, LONG a, LONG b, UCHAR c) { (void)p; (void)a; (void)b; (void)c; }
UCHAR Ps2DosStickState(const PS2PAD *p) { (void)p; return 0; }
BOOLEAN Ps2DosBusy(const PS2PAD *p) { return p->DosEngine != NULL; }
void Ps2AlpsFrame(PS2PAD *p, PTP_TOUCH *t, UCHAR a, UCHAR b, SHORT c)
{ (void)p; (void)t; (void)a; (void)b; (void)c; }
void Ps2DosCancelTap(PS2PAD *p) { (void)p; }
void Ps2DosFrame(PS2PAD *p, const PTP_TOUCH *t, ULONG n, UCHAR buttons)
{ (void)p; (void)t; (void)n; (void)buttons; }
wh_s32 wh_ps2_bind_engine(PS2PAD *p, wh_u32 flags) { (void)p; (void)flags; return WH_OK; }
#else
ULONG OsTimeMs(void) { return 0; }
void UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int UsbFormat(char *b, int size, const char *f, ...) { return snprintf(b, (size_t)size, "%s", f); }
void PtpInitPad(PTP_STATE *s, LONG a, LONG b, LONG c, LONG d, ULONG flags, PTP_OUT out, void *ctx)
{ (void)s; (void)a; (void)b; (void)c; (void)d; (void)flags; (void)out; (void)ctx; }
void PtpPadResolution(PTP_STATE *s, LONG x, LONG y) { (void)s; (void)x; (void)y; }
void PtpFrame(PTP_STATE *s, const PTP_TOUCH *t, ULONG n, UCHAR buttons)
{ (void)s; (void)t; (void)n; (void)buttons; }
void PtpRelative(PTP_STATE *s, UCHAR b, LONG x, LONG y, SHORT w)
{ (void)s; (void)b; (void)x; (void)y; (void)w; }
static unsigned EngineTicks;
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; EngineTicks++; }
BOOLEAN PtpBusy(const PTP_STATE *s) { (void)s; return 1; }
#endif

/* the pointer: relative and absolute events */
static unsigned RelN, AbsN;
static LONG RelX, RelY;
static ULONG AbsX, AbsY;
static int RelB, AbsB, RelW, AbsW;
static void rel_out(void *ctx, UCHAR buttons, LONG x, LONG y, SHORT wheel, SHORT pan)
{
    (void)ctx; (void)pan;
    RelN++; RelX = x; RelY = y; RelB = buttons; RelW = wheel;
}
static void abs_out(void *ctx, UCHAR buttons, ULONG x, ULONG y, SHORT wheel)
{
    if (ctx != (void *)&Host) check(0, "the absolute sink gets its own context");
    AbsN++; AbsX = x; AbsY = y; AbsB = buttons; AbsW = wheel;
}

/* a machine with no PS/2 answer: what reaches it is counted */
static unsigned Writes;
static UCHAR dev_send(void *ctx, UCHAR b) { (void)ctx; (void)b; Writes++; return 0; }
static int dev_read(void *ctx, wh_u32 ms) { (void)ctx; (void)ms; return -1; }
static const PS2PAD_IO Io = { NULL, dev_send, dev_read };

static PS2PAD Pad;
static ULONG Now;

static void machine(const char *hypervisor, const char *maker, const char *product)
{
    memset(&Host, 0, sizeof(Host));
    Hypervisor = hypervisor;
    HostKnown = maker != NULL;
    if (maker) strcpy(Host.manufacturer, maker);
    if (product) strcpy(Host.product, product);
}
static void fresh(void)
{
    memset(&Pad, 0, sizeof(Pad));
    Pad.OutAbs = abs_out;
    Pad.OutAbsCtx = &Host;
    memset(&Bd, 0, sizeof(Bd));
    Bd.present = 1;
    Bd.version = 0x3442554AUL;
    RelN = AbsN = Writes = 0;
    Now = 1000;
}
static int detect(void) { return Ps2PadDetect(&Pad, &Io, rel_out, NULL); }
static void feed(const unsigned char *p, int n)
{
    int i;
    for (i = 0; i < n; i++) Ps2PadByteAt(&Pad, p[i], Now);
    Now += 10;
}
static void trigger(void)
{
    static const unsigned char p[3] = { 0x08, 0x01, 0x00 };
    feed(p, 3);
}
static int vmware(void)
{
    machine("VMwareVMware", NULL, NULL);
    fresh();
    return detect() == PS2PAD_VMMOUSE;
}

#if PS2_FAM_VMMOUSE
static void gate(void)
{
    static const struct { const char *hv, *maker, *product; int vm; const char *what; } m[] = {
        { NULL, NULL, NULL, 0, "gate: a real machine without identity gets no backdoor command" },
        { NULL, "LENOVO", "ThinkPad X1", 0, "gate: another maker gets no backdoor command" },
        { "KVMKVMKVM\0\0\0", "QEMU", "Standard PC", 0, "gate: another hypervisor gets no backdoor command" },
        { "Microsoft Hv", NULL, NULL, 0, "gate: Hyper-V gets no backdoor command" },
        { "VMwareVMwarX", NULL, NULL, 0, "gate: a near signature gets no backdoor command" },
        { NULL, "vMware", "x", 0, "gate: the system string is matched by its case" },
        { NULL, "Not VMware", "", 0, "gate: the system string must start with the name" },
        { "VMwareVMware", NULL, NULL, 1, "gate: the CPU's VMware signature opens it" },
        { "TCGTCGTCGTCG", "VMware, Inc.", "x", 0, "gate: another hypervisor's name outweighs the system strings" },
        { NULL, "VMware, Inc.", "x", 1, "gate: the VMware maker string opens it" },
        { NULL, "Phoenix", "VMware Virtual Platform", 1, "gate: the VMware product string opens it" }
    };
    unsigned i;

    for (i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
        int got;

        machine(m[i].hv, m[i].maker, m[i].product);
        fresh();
        got = detect();
        check(m[i].vm ? got == PS2PAD_VMMOUSE && Bd.absolute && !Writes : got == PS2PAD_NONE && !Bd.calls,
              m[i].what);
    }
    machine("VMwareVMware", NULL, NULL);
    fresh();
    Pad.OutAbs = NULL;
    check(detect() == PS2PAD_NONE && !Bd.calls, "gate: a host without an absolute pointer is not switched");
}

static void detection(void)
{
    machine("VMwareVMware", NULL, NULL);
    fresh();
    Bd.present = 0;
    check(detect() == PS2PAD_NONE && Bd.calls == 1 && !Bd.enabled, "detect: no backdoor answer, nothing enabled");
    fresh();
    Bd.version = 0x3442554BUL;
    check(detect() == PS2PAD_NONE && !Bd.enabled && Bd.disables == 1 && Writes,
          "detect: another version is disabled and the next probe runs");
    fresh();
    Bd.silent = 1;
    check(detect() == PS2PAD_NONE && !Bd.enabled && Bd.disables == 1, "detect: an empty queue is disabled");
    check(vmware() && Bd.enabled && Bd.absolute && Bd.restricted && !strcmp(Pad.Name, "VMware mouse") &&
          Pad.Probe.status == WH_OK && Pad.PktSize == 3, "detect: enabled, restricted to ring 0, absolute");
    check(!Ps2PadBusy(&Pad), "detect: no engine is busy behind it");
    Ps2PadTick(&Pad);
#ifndef PS2_DOS9X
    check(!EngineTicks, "detect: no engine is ticked");
#endif
}

static void events(void)
{
    static const unsigned char two[2] = { 0x08, 0x01 }, one[1] = { 0x00 }, junk[1] = { 0x00 };

    vmware();
    record(0x20, 0x1234, 0xFEDC, 0);
    feed(two, 2);
    Ps2PadService(&Pad);
    check(!AbsN, "events: the queue is not read before the packet is whole");
    feed(one, 1);
    check(!AbsN, "events: the byte path does not read the queue");
    Ps2PadService(&Pad);
    check(AbsN == 1 && AbsX == 0x1234 && AbsY == 0xFEDC && AbsB == 1 && !AbsW && !RelN,
          "events: an absolute record with the left button");
    record(0x10, 0, 0xFFFF, 1);
    record(0x08, 0x20000, 5, 0xFF);
    trigger();
    Ps2PadService(&Pad);
    check(AbsN == 3 && AbsB == 4 && AbsX == 0xFFFF && AbsY == 5 && AbsW == 1,
          "events: every queued record, the wheel turned, a position held to the range");
    record(0x10000, (wh_u32)-3, 7, 1);
    trigger();
    Ps2PadService(&Pad);
    check(RelN == 1 && RelX == -3 && RelY == -7 && RelW == -1 && !RelB && AbsN == 3,
          "events: a relative record moves the relative pointer");
    Ps2PadService(&Pad);
    record(0, 1, 1, 0);
    Ps2PadService(&Pad);
    check(AbsN == 3, "events: no read without a new packet");
    trigger();
    Ps2PadService(&Pad);
    check(AbsN == 4, "events: the next packet reads it");
    feed(junk, 1);
    record(0, 2, 2, 0);
    trigger();
    Ps2PadService(&Pad);
    check(AbsN == 5 && Pad.Resyncs == 1, "events: a byte that is no header is skipped");
    feed(two, 2);
    Now += 100;
    record(0, 3, 3, 0);
    trigger();
    Ps2PadService(&Pad);
    check(AbsN == 6, "events: a gap drops the partial packet");
    record(0, 4, 4, 0);
    Ps2PadInputLost(&Pad, 2);
    Ps2PadService(&Pad);
    check(AbsN == 7, "events: lost bytes read the queue anyway");
}

static void many(void)
{
    int i;

    vmware();
    for (i = 0; i < 200; i++) record(0, 1, 1, 0);
    trigger();
    Ps2PadService(&Pad);
#ifdef PS2_DOS9X
    check(AbsN == 16, "events: DOS and 9x take a few records at a time");
    for (i = 0; i < 20; i++) Ps2PadService(&Pad);
#endif
    check(AbsN == 200, "events: a long queue is drained");
    vmware();
#ifdef PS2_DOS9X
#define PASS 16
#else
#define PASS 255
#endif
    for (i = 0; i < PASS; i++) record(0, 1, 1, 0);
    trigger();
    Ps2PadService(&Pad);
    record(0, 9, 9, 0);
    Ps2PadService(&Pad);
    check(AbsN == PASS + 1, "events: one pass is bounded and the rest is read by the next");
}

static void failure(const char *what, int error, int odd)
{
    static const unsigned char rel[3] = { 0x08 | 0x20 | 1, 0x05, 0xFE };
    char text[96];

    vmware();
    record(0x20, 10, 10, 0);
    trigger();
    Ps2PadService(&Pad);
    Bd.error = error;
    Bd.odd = odd;
    record(0x20, 11, 11, 0);
    trigger();
    Ps2PadService(&Pad);
    snprintf(text, sizeof(text), "fail: %s disables the backdoor and releases the button", what);
    check(!Bd.enabled && Bd.disables == 1 && AbsN == 1 && RelN == 1 && !RelB, text);
    RelN = 0;
    feed(rel, 3);
    Ps2PadService(&Pad);
    snprintf(text, sizeof(text), "fail: %s leaves the relative mouse", what);
    check(RelN == 1 && RelX == 5 && RelY == 2 && RelB == 1, text);
    check(Pad.Proto == PS2PAD_VMMOUSE && Bd.disables == 1, "fail: the backdoor is left alone afterwards");
}

static void stop(void)
{
    vmware();
    Ps2PadStop(&Pad);
    check(!Bd.enabled && Bd.disables == 1, "stop: the backdoor is disabled");
    Ps2PadStop(&Pad);
    check(Bd.disables == 1, "stop: once");
    trigger();
    Ps2PadService(&Pad);
    check(!AbsN && RelN == 1, "stop: later packets are relative motion");
    vmware();
    machine(NULL, NULL, NULL);
    check(detect() == PS2PAD_NONE && !Bd.enabled && Bd.disables == 1,
          "stop: a new detection switches the old device off first");
    check(vmware() && detect() == PS2PAD_VMMOUSE && Bd.absolute, "stop: a new detection enables again");
}
#endif

int main(void)
{
#if PS2_FAM_VMMOUSE
    gate();
    detection();
    events();
    many();
    failure("a queue error", 1, 0);
    failure("a queue of a wrong length", 0, 3);
    stop();
#else
    check(!vmware() && !Bd.calls, "off: a build without the family never touches the backdoor");
#endif
    (void)trigger;
    return Fails ? 1 : 0;
}
