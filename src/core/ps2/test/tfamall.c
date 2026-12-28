/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tfamall.c - the whole NT probe order of record 0027 section 3.2 with every
 * family on: the device of each family in famall.h, a plain mouse, an
 * IntelliMouse and a TrackPoint go through Ps2PadDetect and are identified
 * for what they are. The Elantech packets whose byte 0 bit 2 is a constant
 * are checked here too, with and without a real middle button. The DOS and
 * 9x order is in dos9x/test/tfam9x.c.
 *
 *   python3 src/core/ps2/test/run-famall.py <new build directory>
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "famall.h"
#include "mouse.h"

static int Fails, Checks;
static ULONG Now = 1000;
static PS2PAD Pad;
static PS2PAD_IO Io;
static WH_PS2_IDENTITY Host;
static struct { unsigned frames, most, buttons, events, absolute, out; } Got;

static void check(int ok, const char *what, const char *of)
{
    Checks++;
    if (ok) return;
    printf("FAIL %s: %s\n", what, of);
    Fails++;
}

/* ---- the host ---- */
void UsbMemSet(void *D, int V, ULONG L) { memset(D, V, L); }
void UsbMemCpy(void *D, const void *S, ULONG L) { memcpy(D, S, L); }
ULONG OsTimeMs(void) { return Now; }
ULONG Ps2ProbeTimeMs(void) { return Now; }
int UsbFormat(char *B, int N, const char *F, ...)
{
    va_list a;
    int r;

    va_start(a, F);
    r = vsnprintf(B, (size_t)N, F, a);
    va_end(a);
    return r;
}
wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    Now += us / 1000;
    return host == PS2PAD_AUX_PORT ? WH_OK : WH_INVALID;
}
wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address, wh_u32 caps, wh_u8 *route)
{
    (void)port; (void)family; (void)address; (void)caps; (void)route;
    return WH_UNSUPPORTED;
}
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    if (port != PS2PAD_AUX_PORT || (!Host.pnp[0][0] && !Host.product[0])) return WH_ABSENT;
    *id = Host;
    return WH_OK;
}

void PtpInitPad(PTP_STATE *S, LONG A, LONG B, LONG C, LONG D, ULONG Flags, PTP_OUT Out, void *Ctx)
{
    (void)S; (void)Out; (void)Ctx;
    trace_line("engine x %d..%d y %d..%d flags %X", A, B, C, D, Flags);
}
void PtpPadResolution(PTP_STATE *S, LONG X, LONG Y) { (void)S; (void)X; (void)Y; }
void PtpFrame(PTP_STATE *S, const PTP_TOUCH *T, ULONG N, UCHAR Buttons)
{
    ULONG i;

    (void)S;
    trace_line("frame %u, buttons %u", N, Buttons);
    for (i = 0; i < N; i++) trace_line("  %u: %d %d", T[i].Id, T[i].X, T[i].Y);
    Got.frames++;
    if (N > Got.most) Got.most = N;
    Got.buttons = Buttons;
}
void PtpRelative(PTP_STATE *S, UCHAR B, LONG X, LONG Y, SHORT W) { (void)S; (void)B; (void)X; (void)Y; (void)W; }
void PtpTick(PTP_STATE *S, void *Unused) { (void)S; (void)Unused; }
BOOLEAN PtpBusy(const PTP_STATE *S) { (void)S; return FALSE; }

static void out(void *Ctx, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    (void)Ctx;
    trace_line("pointer %d %d, wheel %d, pan %d, buttons %u", Dx, Dy, Wheel, Pan, Buttons);
    if (Dx || Dy) Got.events++;
    Got.out = Buttons;
}
static void out_abs(void *Ctx, UCHAR Buttons, ULONG X, ULONG Y, SHORT Wheel)
{
    (void)Ctx; (void)Wheel;
    trace_line("absolute %u %u, buttons %u", X, Y, Buttons);
    Got.absolute++;
}

/* ---- the transaction, as the adapters have it ---- */
static int transmit(UCHAR b, int tries)
{
    int r = -1;

    while (tries-- > 0) {
        dev_write(b);
        r = dev_read();
        if (r != 0xFE) break;
    }
    return r == 0xFA;
}
static wh_u8 io_send(void *ctx, wh_u8 b) { (void)ctx; return (wh_u8)transmit(b, 3); }
static int io_read(void *ctx, wh_u32 ms) { (void)ctx; (void)ms; return dev_read(); }
wh_s32 wh_ps2_send_once(const PS2PAD_IO *io, wh_u8 b) { (void)io; return transmit(b, 1) ? WH_OK : WH_NACK; }

static void device(const ALL_CASE *c)
{
    dev_init(c);
    memset(&Pad, 0, sizeof(Pad));
    memset(&Host, 0, sizeof(Host));
    memset(&Got, 0, sizeof(Got));
    strcpy(Host.pnp[0], c->pnp);
    strcpy(Host.product, c->product);
    Io.Ctx = NULL;
    Io.Send = io_send;
    Io.Read = io_read;
    Pad.OutAbs = out_abs;
    Now += 1000;
}

static void feed(void)
{
    int b;

    while ((b = dev_read()) >= 0) Ps2PadByteAt(&Pad, (UCHAR)b, Now);
    Now += 10;
}

/* its reports after the enable arrive as what the family sends */
static int reports(const ALL_CASE *c)
{
    int i;

    if (!io_send(NULL, 0xF4)) return 0;
    if (c->script) return 1;                    /* no engine behind the replies */
    for (i = 0; i < 12; i++) {
        famdev_touch(&Dev, 1, 300 + i * 20, 300 + i * 10, 60, 0);
        feed();
    }
    if (c->proto == PS2PAD_LIFEBOOK) return Got.absolute != 0 && !Got.frames;
    if (!c->contacts) return Got.events != 0 && !Got.frames;
    return Got.most == 1 && !Got.absolute && !Pad.Resyncs;
}

static void every_family(void)
{
    WH_PS2_RESET reset;
    wh_u8 id;
    int i, r;

    for (i = 0; i < ALL_CASES; i++) {
        const ALL_CASE *c = &All[i];

        device(c);
        r = Ps2PadDetect(&Pad, &Io, out, NULL);
        check(r == c->proto && Pad.Proto == c->proto, "identified", c->what);
        check(dev_order(c), "probed in the order of the record", c->what);
        if (c->proto != PS2PAD_NONE) {
            check(Pad.Ver == c->ver && !strcmp(Pad.Name, c->name), "generation and name", c->what);
            check(Pad.Probe.status == WH_OK && reports(c), "reports", c->what);
            continue;
        }
        check(Pad.Probe.status == WH_ABSENT && !Pad.Name[0] && !Pad.Probe.family, "no family claimed", c->what);
        check(wh_ps2_reset(&Io, &reset) == WH_OK && wh_ps2_mouse_mode(&Io, WH_PS2_MOUSE_PROBE, &id) == WH_OK &&
              id == c->id, "a plain mouse as before", c->what);
        if (c->script == S_STICK) {
            check(io_send(NULL, 0xE1) && dev_read() == 0x01 && dev_read() == 0x0E, "still a stick", c->what);
        }
    }
}

/* With its setting, and only then, BYD is served. */
static void selected(void)
{
    const ALL_CASE *c = &All[0];

    while (c->family != FAM_BYD) c++;
    device(c);
    Pad.Select = PS2PAD_BYD;
    check(Ps2PadDetect(&Pad, &Io, out, NULL) == PS2PAD_BYD && dev_sent(KSyn, sizeof(KSyn), 0) < 0, "identified", "selected BYD");
}

/* The model's fault switch, as the guest readings use it: whichever byte of
   the set-up it stops at, refused or not answered, the pad is known, not
   native, and a plain mouse after the owner's reset. */
static void failing(void)
{
    WH_PS2_RESET reset;
    wh_u8 id;
    int i, at, silent, ok;

    for (i = 0; i < ALL_CASES; i++) {
        const ALL_CASE *c = &All[i];
        int byd = c->family == FAM_BYD, proto = byd ? PS2PAD_BYD : c->proto;

        if (c->script || proto == PS2PAD_NONE || proto == PS2PAD_LIFEBOOK) continue;
        ok = 1;
        for (at = 1; at < 10; at += 4) {
            for (silent = 0; silent < 2; silent++) {
                device(c);
                if (byd) Pad.Select = PS2PAD_BYD;
                fam_fail(&Dev.dev, (unsigned)at, silent);
                ok &= Ps2PadDetect(&Pad, &Io, out, NULL) == PS2PAD_NONE && Pad.Probe.family == proto &&
                      Pad.Probe.status != WH_ABSENT && Dev.dev.failures == 1 && !Pad.Probe.reply_missing;
                if (proto == PS2PAD_FOCALTECH) {
                    ok &= Ps2BareStart(&Pad, &Io) == PS2_BARE_OK && !fam_native(&Dev.dev);
                    continue;
                }
                ok &= wh_ps2_reset(&Io, &reset) == WH_OK && !fam_native(&Dev.dev) &&
                      wh_ps2_mouse_mode(&Io, WH_PS2_MOUSE_PROBE, &id) == WH_OK &&
                      id == (proto == PS2PAD_SENTELIC ? 4 : 3);     /* the Explorer knock is its own */
            }
        }
        check(ok, "a failed set-up ends as a plain mouse", c->what);
    }
}

/* ---- the Elantech middle button ---- */
static void elan(unsigned long fw, const char *maker, const char *product)
{
    ALL_CASE c = All[0];

    c.family = FAM_PLAIN;
    c.script = S_ELAN;
    c.fw = fw;
    c.product = product;
    device(&c);
    This = &c;
    strcpy(Host.manufacturer, maker);
    check(Ps2PadDetect(&Pad, &Io, out, NULL) == PS2PAD_ELANTECH, "identified", "Elantech");
    memset(&Got, 0, sizeof(Got));
    Got.buttons = 0x80;
    This = &All[0];
}
static unsigned packet(int a, int b, int c, int d, int e, int f)
{
    int p[6], i;

    p[0] = a; p[1] = b; p[2] = c; p[3] = d; p[4] = e; p[5] = f;
    for (i = 0; i < 6; i++) Ps2PadByteAt(&Pad, (UCHAR)p[i], Now);
    Now += 10;
    return Got.buttons;
}

static void middle(void)
{
    /* elantech_packet_check_v2: byte 0 & 0C is 04 from firmware 020800, 0C before */
    elan(0x020800, "", "");
    check(packet(0x44, 0x01, 0x00, 0x02, 0x01, 0x00) == 0 && Got.frames == 1, "the constant bit is no button", "v2");
    check(packet(0x45, 0x01, 0x00, 0x02, 0x01, 0x00) == 1 && packet(0x46, 0x01, 0x00, 0x02, 0x01, 0x00) == 2,
          "left and right", "v2");
    elan(0x020030, "", "");
    check(packet(0x8D, 0x10, 0x10, 0x08, 0x20, 0x20) == 1 && Got.frames == 1, "the constant bit is no button", "older v2");
    /* v3: head 04, tail 0C */
    elan(0x150500, "", "");
    check(packet(0x44, 0x01, 0x00, 0x02, 0x01, 0x00) == 0 && Got.frames == 1, "the constant bit is no button", "v3 head");
    check(packet(0x84, 0x01, 0x00, 0x02, 0x01, 0x00) == 0 && packet(0x8E, 0x02, 0x00, 0x0C, 0x02, 0x00) == 2 && Got.frames == 2,
          "the constant bit is no button", "v3 tail");
    /* v4 with the same constant; the older check of these pads asked for it */
    elan(0x460F01, "", "");
    check(packet(0x14, 0x01, 0x00, 0x31, 0x01, 0x00) == 0 && Got.frames == 1, "the constant bit is no button", "v4");
    /* has_middle_button: the newer firmware without a ClickPad, and three systems */
    elan(0x4FA001, "", "");
    check(packet(0x14, 0x01, 0x00, 0x31, 0x01, 0x00) == 4, "a middle button", "v4 with host notify");
    elan(0x4FB001, "", "");
    check(packet(0x14, 0x01, 0x00, 0x31, 0x01, 0x00) == 0 && packet(0x16, 0x01, 0x00, 0x31, 0x01, 0x00) == 1,
          "the constant bit is no button", "ClickPad");
    elan(0x460F01, "FUJITSU", "CELSIUS H730");
    check(packet(0x14, 0x01, 0x00, 0x31, 0x01, 0x00) == 4, "a middle button", "H730");
    elan(0x460F01, "FUJITSU", "CELSIUS H760");
    check(packet(0x14, 0x01, 0x00, 0x31, 0x01, 0x00) == 4, "a middle button", "H760");
    elan(0x460F01, "FUJITSU CLIENT", "CELSIUS H780");
    check(packet(0x14, 0x01, 0x00, 0x31, 0x01, 0x00) == 4, "a middle button", "H780");
    elan(0x460F01, "FUJITSU", "CELSIUS H770");
    check(packet(0x14, 0x01, 0x00, 0x31, 0x01, 0x00) == 0, "the constant bit is no button", "another system");
    elan(0x460F01, "Other", "CELSIUS H730");
    check(packet(0x14, 0x01, 0x00, 0x31, 0x01, 0x00) == 0, "the constant bit is no button", "another maker");
}

/* Every pad the fampad engine plays, in its native mode (BYD by its setting). */
static void trace(void)
{
    int i, r;
    unsigned n;

    Trace = 1;
    for (i = 0; i < ALL_CASES; i++) {
        const ALL_CASE *c = &All[i];

        if (c->script || (c->proto == PS2PAD_NONE && c->family != FAM_BYD)) continue;
        trace_line("@@ %s", c->family == FAM_BYD ? "selected BYD" : c->what);
        device(c);
        if (c->family == FAM_BYD) Pad.Select = PS2PAD_BYD;
        r = Ps2PadDetect(&Pad, &Io, out, NULL);
        trace_line("probe %d version %X status %d identity %X, %s: %s", r, Pad.Ver, Pad.Probe.status, Pad.Probe.identity,
                   Pad.Name, Pad.Info);
        io_send(NULL, 0xF4);
        Ps2PadStarted(&Pad, &Io);
        for (n = 0; (r = trace_step(n)) != 0; n++) {
            if (r == 2) {
                Ps2PadInputLost(&Pad, 3);
                famdev_drop(&Dev);
                trace_line("lost");
            }
            feed();
            if (n >= 15) Now += 100;
            Ps2PadTickAt(&Pad, Now);
        }
        trace_line("packets %u, errors %u, resyncs %u", Pad.WirePackets, Pad.WireErrors, Pad.Resyncs);
    }
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "trace")) {
        trace();
        return 0;
    }
    every_family();
    selected();
    failing();
    middle();
    printf("%d checks, %d failure(s)\n", Checks, Fails);
    return Fails != 0;
}
