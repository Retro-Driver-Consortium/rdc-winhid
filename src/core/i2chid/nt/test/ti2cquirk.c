/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ti2cquirk.c - the I2C HID quirk flags of record 0031, section 4.2, in the NT client: a
 * recording bus takes one device through start, input, suspend, resume and stop. A device
 * without a quirk row gives the recorded trace, transfer for transfer and millisecond for
 * millisecond; each listed flag changes only what it says.
 */
#define main LegacyPowerFixture
#include "ti2cpm.c"
#undef main

static char g_trace[16384];
static size_t g_trace_len;
static ULONG g_t0;
static USHORT g_qvid, g_qpid;
static int g_ack;                       /* the device acknowledges a reset */
static UCHAR g_input[64];
static int g_have_input;
static int g_elan, g_noreset, g_recovery;    /* an ELAN protocol node (section 7) */
static int g_resetbusy;

/* one 55 byte packet with a finger in slot 0 at (x, y), in the 4 byte header of a read */
static void ElanPacket(UCHAR *b, ULONG len, unsigned x, unsigned y)
{
    UCHAR *p = b + 4, sum = 0;
    int i;

    memset(b, 0, len);
    b[0] = 0x62;
    b[2] = 55;
    p[0] = 0x62;
    p[1] = 0x01;                        /* slot 0 */
    p[2] = 0x01;                        /* one finger */
    p[3] = (UCHAR)(((x >> 4) & 0xF0) | ((y >> 8) & 0x0F));
    p[4] = (UCHAR)x;
    p[5] = (UCHAR)y;
    p[33] = 1;
    for (i = 0; i < 34; i++) sum = (UCHAR)(sum + p[i]);
    p[34] = sum;
}

static void Trace(const char *what, unsigned long a, unsigned long b)
{
    if (g_trace_len + 80 < sizeof(g_trace))
        g_trace_len += sprintf(g_trace + g_trace_len, "%lu %s %lu %lu\n",
                               (unsigned long)(g_now - g_t0), what, a, b);
}

static void TraceBytes(const UCHAR *p, ULONG n)
{
    ULONG i;

    for (i = 0; i < n && g_trace_len + 8 < sizeof(g_trace); i++)
        g_trace_len += sprintf(g_trace + g_trace_len, "  %02x\n", p[i]);
}

static int QInventory(int *controllers, int *candidates, BOOLEAN *fallback)
{
    *controllers = *candidates = 1;
    *fallback = FALSE;
    return I2C_OK;
}

static int QOpen(int controller, int candidate, UCHAR address, I2C_TARGET **target,
                 I2C_TARGET_INFO *info)
{
    (void)controller; (void)address;
    if (candidate != (g_elan ? I2C_PROTOCOL : 0)) return I2C_NO_TARGET;
    memset(info, 0, sizeof(*info));
    info->Address = 0x2C;
    info->RegisterCount = (UCHAR)(g_elan ? 0 : 1);
    info->Registers[0] = (USHORT)(g_elan ? I2C_FAMILY_ELAN : 1);
    strcpy(info->Name, "I2C0");
    *target = (I2C_TARGET *)g_dw;
    Trace("open", 0, 0);
    return I2C_OK;
}

static void QClose(I2C_TARGET *target) { (void)target; Trace("close", 0, 0); }

static int QWrite(I2C_TARGET *target, const UCHAR *buf, ULONG len)
{
    (void)target;
    Trace("write", len, 0);
    TraceBytes(buf, len);
    return I2C_OK;
}

static int QRead(I2C_TARGET *target, BOOLEAN fast, UCHAR *buf, ULONG len)
{
    (void)target; (void)fast;
    Trace("read", len, 0);
    memset(buf, 0, len);
    if (g_elan && len == 4) memset(buf, 0x55, 4);
    if (g_elan && len == 4 && g_recovery) buf[2] = buf[3] = 0x80;
    if (len == 2 && !g_ack) return I2C_NACK;
    return I2C_OK;
}

static int QWriteRead(I2C_TARGET *target, BOOLEAN fast, const UCHAR *out, ULONG outLen,
                      UCHAR *in, ULONG inLen)
{
    ULONG reg = outLen >= 2 ? out[0] | (out[1] << 8) : 0;

    (void)target; (void)fast;
    Trace("writeread", reg, inLen);
    TraceBytes(out, outLen);
    memset(in, 0, inLen);
    if (g_elan) {
        in[0] = (UCHAR)(out[0] == 0x5B ? 0x9B : 0x52);
        if (inLen > 2) in[2] = out[0] == 0x5B ? 32 : 0;      /* rows */
        if (inLen > 3) in[3] = out[0] == 0x5B ? 20 : 64;     /* columns, or the rate */
    } else if (reg == 1 && inLen == sizeof(g_desc)) {
        memcpy(in, g_desc, sizeof(g_desc));
        in[20] = (UCHAR)g_qvid;
        in[21] = (UCHAR)(g_qvid >> 8);
        in[22] = (UCHAR)g_qpid;
        in[23] = (UCHAR)(g_qpid >> 8);
    }
    return I2C_OK;
}

static int QEvaluate(I2C_TARGET *target, I2C_METHOD method, I2C_METHOD_RESULT *result)
{
    (void)target; (void)result;
    Trace("evaluate", method, 0);
    return I2C_OK;
}

static int QGpio(I2C_TARGET *target, I2C_GPIO_OP op, BOOLEAN *value)
{
    (void)target;
    Trace("gpio", op, 0);
    if (g_resetbusy && op == I2C_GPIO_HAS_RESET) return I2C_NOT_READY;
    if (g_noreset && op != I2C_GPIO_INTERRUPT) return I2C_NO_TARGET;
    if (op == I2C_GPIO_INTERRUPT && value) *value = TRUE;
    return I2C_OK;
}

static int QPoll(I2C_TARGET *target, I2C_POLL_OP op, UCHAR *buf, ULONG len)
{
    (void)target;
    Trace("poll", op, len);
    if (op != I2C_POLL_START || !g_have_input) return I2C_IDLE;
    g_have_input = 0;
    memset(buf, 0, len);
    if (g_elan) ElanPacket(buf, len, 992, 608);
    else memcpy(buf, g_input, len < sizeof(g_input) ? len : sizeof(g_input));
    return I2C_OK;
}

static int QState(I2C_TARGET *target) { (void)target; return I2C_OK; }
static void QAttached(I2C_TARGET *target) { (void)target; }

static const I2C_BUS g_qbus = {
    sizeof(I2C_BUS), I2C_BUS_VERSION, NULL, NULL, QInventory, QOpen, QClose, QWrite, QRead,
    QWriteRead, QEvaluate, QGpio, QPoll, QState, QAttached
};

static void Start(USHORT vid, USHORT pid, int ack)
{
    g_qvid = vid;
    g_qpid = pid;
    g_ack = ack;
    g_have_input = 0;
    g_trace_len = 0;
    g_trace[0] = 0;
    g_now += 100000;
    g_t0 = g_now;
    g_touch_fixture = 0;
    g_fail_keyboard = 0;
    I2cHidStart(&g_qbus);
}

/* one input report whose length field says n */
static int Input(USHORT n)
{
    int before = g_hid_report;

    memset(g_input, 0, sizeof(g_input));
    g_input[0] = (UCHAR)n;
    g_input[1] = (UCHAR)(n >> 8);
    g_input[2] = 0x07;
    g_have_input = 1;
    g_now += 40;
    I2cHidService();
    g_now += 40;
    return g_hid_report - before;
}

/* start, input, suspend, resume, input, stop */
static void Life(USHORT vid, USHORT pid, int ack)
{
    Start(vid, pid, ack);
    Input(8);
    I2cHidClientSuspend();
    I2cHidClientResume();
    Input(9);
    I2cHidStop();
}

/* the number of SET_POWER(SLEEP) writes in the trace */
static int Sleeps(void)
{
    static const char sleep[] = "  44\n  00\n  01\n  08\n";
    const char *p = g_trace;
    int n = 0;

    while ((p = strstr(p, sleep)) != NULL) {
        n++;
        p++;
    }
    return n;
}

/* the time of the first write after the second _PS0, the wake of a resume, less that of _PS0 */
static long WakeDelay(void)
{
    char ps0[32];
    const char *p, *q;

    sprintf(ps0, " evaluate %d 0\n", (int)I2C_PS0);
    p = strstr(g_trace, ps0);
    if (!p || !(p = strstr(p + 1, ps0))) return -1;
    q = p;
    while (q > g_trace && q[-1] != '\n') q--;
    p = strstr(p, " write ");
    if (!p) return -1;
    while (p[-1] != '\n') p--;
    return atol(p) - atol(q);
}

static int Seen(const char *what)
{
    const char *p = g_trace;
    int n = 0;

    while ((p = strstr(p, what)) != NULL) {
        n++;
        p++;
    }
    return n;
}

#define SW_RESET   "  77\n  77\n  77\n  77\n"
#define SLEEP_CMD  "  54\n  50\n  00\n  01\n"
#define WAKE_CMD   "  54\n  58\n  00\n  01\n"

/* a finger touch, read by the service */
static int Touch(void)
{
    int before = g_frames;

    g_have_input = 1;
    g_now += 40;
    I2cHidService();
    g_now += 40;
    return g_frames - before;
}

static void Elan(void)
{
    char ps0[32], ps3[32];

    sprintf(ps0, " evaluate %d 0\n", (int)I2C_PS0);
    sprintf(ps3, " evaluate %d 0\n", (int)I2C_PS3);
    g_elan = 1;
    Start(0, 0, 1);
    chk(I2cHidCount == 1 && Seen(ps0) == 1 && Seen(SW_RESET) == 1 && Seen(ps3) == 0,
        "quirk elan node: started with one _PS0");
    chk(Touch() == 1 && g_frame.n == 1 && g_frame.c[0].flags == (TW_CF_TIP | TW_CF_RANGE) &&
        g_frame.c[0].x == 32767 && g_frame.c[0].y == 32767,
        "quirk elan node: a finger is a frame scaled by the panel's size");
    I2cHidClientSuspend();
    chk(Seen(ps3) == 1 && Seen(SLEEP_CMD) == 0,
        "quirk elan node: with a reset line, suspend powers off");
    I2cHidClientResume();
    chk(Seen(ps0) == 2 && Seen(SW_RESET) == 2 && Touch() == 1,
        "quirk elan node: with a reset line, resume starts again");
    I2cHidStop();
    chk(Seen(ps3) == 2, "quirk elan node: stop powers off");

    g_noreset = 1;
    Start(0, 0, 1);
    chk(I2cHidCount == 1 && Touch() == 1, "quirk elan node: started without a reset line");
    I2cHidClientSuspend();
    chk(Seen(SLEEP_CMD) == 1 && Seen(ps3) == 0,
        "quirk elan node: without a reset line, suspend sends the sleep command");
    I2cHidClientResume();
    chk(Seen(WAKE_CMD) == 1 && Seen(ps0) == 1 && Seen(SW_RESET) == 1 && Touch() == 1,
        "quirk elan node: without a reset line, resume sends the wake command");
    I2cHidStop();
    chk(Seen(ps3) == 1, "quirk elan node: stop without a reset line powers off");
    /* a restart that the bus breaks off before the panel is identified, of a panel
       an earlier failed restart had powered off (the WDM image keeps such a one) */
    Start(0, 0, 1);
    I2cHidClientSuspend();
    Hids[0]->Powered = Hids[0]->Started = 0;
    g_resetbusy = 1;
    I2cHidClientResume();                   /* _PS0, then the bus is busy */
    g_resetbusy = 0;
    I2cHidClientResume();
    chk(Seen(SW_RESET) == 2 && Seen(WAKE_CMD) == 0 && Touch() == 1,
        "quirk elan node: a restart broken off before the identification is done again in full");
    I2cHidStop();
    g_noreset = 0;

    Start(0, 0, 1);
    I2cHidClientSuspend();
    I2cHidStop();
    chk(Seen(ps3) == 1, "quirk elan node: stop after suspend powers off no second time");

    Start(0, 0, 1);
    I2cHidClientSuspend();
    g_recovery = 1;
    I2cHidClientResume();
    chk(Seen(ps0) == 2 && Seen(ps3) == 2, "quirk elan node: a failed resume powers off");
    I2cHidStop();
    chk(Seen(ps3) == 2, "quirk elan node: nothing more after a failed resume");

    g_recovery = 1;
    Start(0, 0, 1);
    chk(I2cHidCount == 0 && Seen(ps3) == 1 && Seen(" close ") == 1,
        "quirk elan node: a panel in recovery is powered off and left");
    I2cHidStop();
    g_recovery = 0;
    g_elan = 0;
}

static const char g_plain_trace[] =
#include "ti2cquirk-plain.inc"
    ;

int main(void)
{
    static char plain[sizeof(g_trace)], noack[sizeof(g_trace)];
    long delay;

    g_ini_available = 0;
    Life(0x1234, 0x5678, 1);
    strcpy(plain, g_trace);
    if (getenv("TI2CQUIRK_DUMP")) {
        fputs(plain, stdout);
        return 0;
    }
    chk(strcmp(plain, g_plain_trace) == 0, "quirk none: the trace is the recorded one");
    chk(Sleeps() == 2, "quirk none: SLEEP at suspend and at stop");
    delay = WakeDelay();
    chk(delay >= 0 && delay < 100, "quirk none: the wake follows _PS0 at once");

    /* ELAN has a row (no wake after reset, FFFFh ignored): both are what the client does */
    Life(0x04F3, 0x2D4A, 1);
    chk(strcmp(g_trace, plain) == 0,
        "quirk elan: the same trace as without a row");

    /* a reset that is never acknowledged */
    Life(0x1234, 0x5678, 0);
    strcpy(noack, g_trace);
    chk(strstr(noack, " read 2 0\n") != NULL, "quirk none: an unanswered reset is read for");
    Life(0x0911, 0x5288, 0);
    chk(strstr(g_trace, " read 2 0\n") == NULL && Sleeps() == 2,
        "quirk no irq after reset: the answer is not read for");
    chk(strstr(g_trace, "125 writeread 32 48") != NULL,
        "quirk no irq after reset: the report descriptor is read 100 ms after the reset");

    /* a length above wMaxInputLength (64) */
    Start(0x1234, 0x5678, 1);
    chk(Input(8) == 1 && Input(200) == 0, "quirk none: an oversized length is dropped");
    I2cHidStop();
    Start(0x048D, 0x837A, 1);
    chk(Input(200) == 1 && g_hid_report_len == 62, "quirk bad input size: the read is the report");
    chk(Input(2) == 0, "quirk bad input size: a length without payload is still dropped");
    I2cHidStop();

    Life(0x0488, 0x1063, 1);
    chk(Sleeps() == 1, "quirk no sleep on suspend: SLEEP at stop only");

    Life(0x27C6, 0x0D42, 1);
    delay = WakeDelay();
    chk(delay >= 1500 && delay < 1600, "quirk delay wake: 1500 ms before the wake of a resume");

    Elan();

    printf("RESULT ti2cquirk %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails ? 1 : 0;
}
