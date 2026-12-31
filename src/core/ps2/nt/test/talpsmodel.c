/*
 * talpsmodel.c - exercise the QEMU ALPS model against the NT pad driver.
 * Run src/nt/test/hosttest.py for MSVC 6.0 (-Dvsnprintf=_vsnprintf).
 * From the repository root after staging, the equivalent GCC build is:
 *   python -B src/nt/test/hosttest.py --ps2-only
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "ps2priv.h"
#include "../../dos9x/test/qemu/alpspad_core.h"

static ULONG Now = 1000;

void UsbMemSet(void *D, int V, ULONG L) { memset(D, V, L); }
void UsbMemCpy(void *D, const void *S, ULONG L) { memcpy(D, S, L); }
#include "wh_transport.h"
#include "wh_host.h"

wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address,
                               wh_u32 caps, wh_u8 *route)
{
    (void)port; (void)family; (void)address; (void)caps; (void)route;
    return WH_UNSUPPORTED;
}

ULONG OsTimeMs(void) { return Now; }

ULONG Ps2ProbeTimeMs(void)
{
    return OsTimeMs();
}

wh_s32 wh_stall_us(wh_u32 host, wh_u16 us)
{
    if (host != PS2PAD_AUX_PORT) return WH_INVALID;
    Now += us / 1000;
    return WH_OK;
}
ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    return OsGetConfig(Name, Default);
}
#ifndef RDC_WDM_PINCH
BOOLEAN RdcLegacyPinchPath(void) { return TRUE; }
BOOLEAN RdcLegacyPinchKey(BOOLEAN Down) { (void)Down; return TRUE; }
void RdcLegacyPinchWheel(SHORT Detents) { (void)Detents; }
#endif
OS_IRQL OsLock(void) { return 0; }
void OsUnlock(OS_IRQL Old) { (void)Old; }
void UsbLog(ULONG Level, const char *Fmt, ...) { (void)Level; (void)Fmt; }
void OsKbdInput(const USB_KEY_EVENT *Events, ULONG Count)
{
    (void)Events;
    (void)Count;
}
ULONG OsGetConfig(const char *N, ULONG D)
{
    if (strcmp(N, "TouchpadAccel") == 0) return 0;
    return D;
}
int UsbFormat(char *B, int N, const char *F, ...)
{
    va_list a;
    int r;

    va_start(a, F);
    r = vsnprintf(B, N, F, a);
    va_end(a);
    return r;
}
void HidExtMouse(void *H, UCHAR B, LONG X, LONG Y, SHORT W, SHORT P) { (void)H; (void)B; (void)X; (void)Y; (void)W; (void)P; }
LONG HidGetField(const UCHAR *R, ULONG L, const HID_FIELD *F, ULONG I) { (void)R; (void)L; (void)F; (void)I; return 0; }

static AlpsCore Core;
static PS2PAD Pad;
static int Fails, Checks, PassOn, PassOff, PassRead;
static LONG Dx, Dy, Wheel;
static UCHAR Buttons, Changes[8];
static int NChanges;
static unsigned long Model;

static void Check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        printf("FAIL %06lX: %s\n", Model, what);
        Fails++;
    }
}

static BOOLEAN Send(void *ctx, UCHAR byte)
{
    AlpsCore *c = ctx;
    int selected = c->glidepad;

    Check(!c->count, "guest consumed previous response");
    core_write(c, byte);
    if (c->glidepad != selected) {
        if (c->glidepad) PassOn++;
        else PassOff++;
    }
    return (BOOLEAN)(core_read(c) == 0xFA);
}

static int Read(void *ctx, ULONG timeout)
{
    int byte = core_read(ctx);

    if (timeout == 100 && byte >= 0) PassRead++;
    return byte;
}

static void Out(void *ctx, UCHAR b, LONG x, LONG y, SHORT w, SHORT pan)
{
    (void)ctx;
    (void)pan;
    Dx += x;
    Dy += y;
    Wheel += w;
    if (b != Buttons) {
        if (NChanges < (int)sizeof(Changes)) Changes[NChanges++] = b;
        Buttons = b;
    }
}

static const PS2PAD_IO Io = { &Core, Send, Read };

static void Clear(void)
{
    Dx = Dy = Wheel = 0;
    NChanges = 0;
}

static void Feed(void)
{
    int byte;

    while ((byte = core_read(&Core)) >= 0) {
        Now++;
        Ps2PadByte(&Pad, (UCHAR)byte);
    }
}

static void Wait(ULONG ms)
{
    Now += ms;
    Ps2PadTick(&Pad);
}

static void Touch(int x, int y, int z, int buttons)
{
    core_touch(&Core, x, y, z, buttons, 0);
    core_sample(&Core);
    if (Core.absolute && Core.count == 6)
        Check(Core.fifo[(Core.head + 3) % sizeof(Core.fifo)] & 8, "absolute byte 3 has bit 3 set");
    Feed();
    Wait(25);
}

static void Stick(int dx, int dy, int buttons, unsigned int size)
{
    Check(core_stick(&Core, dx, dy, buttons), "model accepted stick input");
    Check(Core.count == size, "stick wire packet size");
    Feed();
    Wait(25);
}

static void Reset(void)
{
    Check(Send(&Core, 0xFF), "reset ACK");
    Check(core_read(&Core) == 0xAA, "reset self-test");
    Check(core_read(&Core) == 0, "reset mouse ID");
    Check(!Core.count && !Core.absolute && !Core.enabled && !Core.remote &&
          Core.tapping && !Core.glidepad, "reset puts model in relative defaults");
}

static void Detect(unsigned long id, int pass_bytes, int expected)
{
    const AlpsModel *model = core_model(id);

    Model = id;
    Now = 1000;
    Buttons = 0;
    Clear();
    PassOn = PassOff = PassRead = 0;
    core_init(&Core, model, pass_bytes);
    Reset();
    Check(Ps2PadDetect(&Pad, &Io, Out, NULL) == expected, "detection result");
    Check(!Core.count && !Core.enabled && !Core.remote, "detection leaves stream quiet");
}

static void Start(void)
{
    Check(Send(&Core, 0xF4), "enable reporting ACK");
    Ps2PadStarted(&Pad, &Io);
}

static void TestPad(unsigned long id, int mask, int stick, int pass_bytes)
{
    Detect(id, pass_bytes, PS2PAD_ALPS);
    Check(Pad.Ver == 2 && Pad.PktSize == 6 && Pad.Mask0 == mask && Pad.Byte0 == mask &&
          Pad.Stick == stick, "detected model framing and stick");
    Check(Pad.Ptp.Flags == PTP_PAD_ONEFINGER && Pad.Ptp.EdgeScroll &&
          Pad.MaxX == 1023 && Pad.MaxY == 767, "one-contact geometry and edge scrolling");
    Check(Core.absolute && !Core.tapping && !Core.glidepad, "native mode with hardware tapping off");
    Check(PassOn == stick && PassOff == stick && PassRead == (pass_bytes && stick ? 6 : 0),
          "pass-through selected and restored, optional trailing bytes drained");

    core_touch(&Core, 370, 370, 60, 0, 0);
    core_sample(&Core);
    Check(!Core.count, "touch stays quiet before F4");
    Start();
    Touch(370, 370, 60, 0);
    Touch(430, 410, 60, 0);
    Check(Dx == 93 && Dy == 62 && !Wheel, "pointer moves right and down at exact linear scale");
    Touch(430, 410, 0, 0);
    Check(!NChanges, "pointer movement is not a tap");

    Clear();
    Touch(450, 360, 60, 0);
    Touch(450, 360, 0, 0);
    Wait(300);
    Check(NChanges == 2 && Changes[0] == 1 && Changes[1] == 0 &&
          !Dx && !Dy && !Wheel, "gesture engine generates tap press and release");

    Clear();
    Touch(0, 0, 0, 1);
    Touch(0, 0, 0, 2);
    Touch(0, 0, 0, 4);
    Touch(0, 0, 0, 0);
    Check(NChanges == 4 && Changes[0] == 1 && Changes[1] == 2 &&
          Changes[2] == 4 && Changes[3] == 0, "pad buttons and release");

    Clear();
    Touch(970, 200, 60, 0);
    Touch(970, 420, 60, 0);
    Touch(970, 420, 0, 0);
    Check(Wheel < 0 && !Dx && !Dy, "one finger down at the right edge scrolls down");

    if (stick) {
        unsigned int size = id == 0x620214 ? 3 : 6;

        Clear();
        Stick(-8, 9, 1, size);
        Check(Dx == -8 && Dy == 9 && Buttons == 1 && !Wheel, "stick motion and left button");
        Stick(7, -11, 0, size);
        Check(Dx == -1 && Dy == -2 && !Buttons && !Wheel, "stick reverses motion and releases");
    }
    Check(!Pad.Resyncs, "generated frames stay in sync");
}

static void TestSharedButtons(void)
{
    Detect(0x6303C8, 0, PS2PAD_ALPS);
    Start();

    Stick(8, 0, 1, 6);
    Touch(400, 400, 60, 0);
    Check(!Buttons && NChanges == 2 && Changes[0] == 1 && !Changes[1],
          "stick press released by a pad packet produces one left click");

    Detect(0x6303C8, 0, PS2PAD_ALPS);
    Start();
    Touch(400, 400, 60, 1);
    Stick(8, 0, 0, 6);
    core_sample(&Core);                         /* next pad sample keeps the release */
    Feed();
    Check(!Buttons && NChanges == 2 && Changes[0] == 1 && !Changes[1],
          "pad press released by a stick packet produces one left click");
}

static void TestInterleaved(void)
{
    ULONG packets;

    TestPad(0x620214, 0xCF, 1, 1);
    Touch(400, 400, 60, 0);
    Clear();
    packets = Pad.Packets;
    Stick(-8, -9, 0, 9);
    Check(Dx == -8 && Dy == -9 && Pad.Packets == packets + 1 && !Pad.Resyncs,
          "embedded stick motion and resumed pad frame");

    core_touch(&Core, 400, 400, 60, 7, 0);
    core_sample(&Core);
    Feed();
    Check(Pad.Count == 6 && !Buttons && Ps2PadBusy(&Pad), "ambiguous pad frame awaits lookahead");
    Wait(19);
    Check(Pad.Count == 6 && !Buttons, "frame still pending at 19 ms");
    Wait(1);
    Check(!Pad.Count && Buttons == 7 && Pad.Packets == packets + 2,
          "final pad frame flushes at 20 ms");
    Touch(400, 400, 0, 0);
    Check(!Buttons && !Pad.Resyncs, "after flush pad releases without losing sync");
}

static void TestFallback(unsigned long id)
{
    static const unsigned char expected[] = { 0x2A, 7, 0xF7 };
    unsigned int i;
    int byte;

    Detect(id, 1, PS2PAD_NONE);
    Check(!Core.absolute && !PassOn && !PassOff, "unsupported model never switches");
    Reset();                                    /* normal caller fallback */
    Start();
    Touch(400, 400, 60, 0);
    core_touch(&Core, 407, 409, 60, 2, 0);
    core_sample(&Core);
    Check(Core.count == sizeof(expected), "fallback emits a 3-byte mouse frame");
    for (i = 0; i < sizeof(expected); i++) {
        byte = core_read(&Core);
        Check(byte == expected[i], "fallback mouse buttons, sign and counts");
        if (byte >= 0) Ps2PadByte(&Pad, (UCHAR)byte);
    }
    Wait(25);
    Check(Pad.Proto == PS2PAD_NONE && !Pad.Packets && !Dx && !Dy && !NChanges,
          "native driver ignores fallback stream");
}

static void TestExtras(void)
{
    Detect(0x630250, 0, PS2PAD_ALPS);
    Start();
    Touch(0, 0, 0, 8);
    Touch(0, 0, 0, 16);
    Touch(0, 0, 0, 0);
    Check(NChanges == 3 && Changes[0] == 8 && Changes[1] == 16 && !Changes[2] &&
          !Pad.Resyncs, "FW_BK_1 navigation buttons");

    Detect(0x630228, 0, PS2PAD_ALPS);
    Start();
    Touch(0, 0, 0, 8);
    Touch(0, 0, 0, 16);
    Touch(0, 0, 0, 8 | 16);
    Touch(0, 0, 0, 0);
    Check(NChanges == 4 && Changes[0] == 8 && Changes[1] == 16 && Changes[2] == 4 &&
          !Changes[3] && !Pad.Resyncs, "FW_BK_2 navigation buttons and combined middle");

    Detect(0x730250, 0, PS2PAD_ALPS);
    Start();
    Touch(0, 0, 0, 8 | 16 | 64);
    Check(!Buttons && Pad.Packets == 1 && !Pad.Resyncs, "directional keys preserve framing");
    Touch(0, 0, 0, 32);
    Check(Buttons == 4 && !Pad.Resyncs, "third direction shares the middle bit");

    Detect(0x63023C, 0, PS2PAD_ALPS);
    Start();
    core_touch(&Core, 0, 0, 0, 0, 5);
    core_sample(&Core);
    Feed();
    Check(Wheel == 5 && !Pad.Resyncs, "positive hardware wheel motion");
    Clear();
    core_touch(&Core, 0, 0, 0, 0, -3);
    core_sample(&Core);
    Feed();
    Check(Wheel == -3 && !Pad.Resyncs, "negative hardware wheel motion");
}

static void TestCommands(void)
{
    unsigned int i;
    int byte;

    Detect(0x73020A, 0, PS2PAD_ALPS);
    Check(Send(&Core, 0xE9), "get info ACK");
    for (i = 0; i < 3; i++) Check(core_read(&Core) >= 0, "get info response");
    Check(Send(&Core, 0xF5) && Send(&Core, 0xF5) && Send(&Core, 0xF3) && Send(&Core, 10) &&
          Core.tapping, "enable hardware tapping with F3 0A");
    Start();
    Touch(400, 400, 60, 0);
    core_touch(&Core, 400, 400, 0, 0, 0);
    core_sample(&Core);
    Check(Core.count == 6, "hardware tap frame");
    for (i = 0; (byte = core_read(&Core)) >= 0; i++) {
        if (i == 2) Check(byte == (((400 >> 4) & 0x78) | 1), "hardware tap sets ges and clears fin");
        Now++;
        Ps2PadByte(&Pad, (UCHAR)byte);
    }
    Check(Send(&Core, 0xF0) && Core.remote, "poll mode ACK");
    core_sample(&Core);
    Check(!Core.count, "poll mode suppresses stream");
    Check(Send(&Core, 0xEB) && Core.count == 6, "poll returns an absolute frame");
    Feed();
    Check(Send(&Core, 0xF6) && !Core.absolute && !Core.enabled &&
          !Core.remote && Core.tapping, "set defaults restores the relative device");
}

int main(void)
{
    TestPad(0x6303C8, 0xF8, 1, 1);
    TestPad(0x220214, 0xFF, 1, 0);
    TestPad(0x73020A, 0xF8, 0, 0);
    TestSharedButtons();
    TestInterleaved();
    /* the model speaks v2 only: v1 and v6 pads fall back where their family is off */
#if !PS2_FAM_ALPS_V1
    TestFallback(0x33020A);
#endif
#if !PS2_FAM_ALPS_V6
    TestFallback(0x730014);
#endif
    TestFallback(0);
    TestExtras();
    TestCommands();
    printf("RESULT talpsmodel %s (%d checks)\n", Fails ? "FAIL" : "PASS", Checks);
    return Fails != 0;
}
