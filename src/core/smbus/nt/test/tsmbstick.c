/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of the TrackPoint behind RMI4 F03 on the NT SMBus pad (record
 * 0027, section 10): smbtp.c against a scripted RMI4 pad (F01, F11, F03) and a
 * TrackPoint that answers the commands of Linux v6.12
 * drivers/input/mouse/trackpoint.c. It covers what the pad's worker does with
 * the transport of rmif03.c, whose own fixtures are in trmif03.c.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "smbtp.h"
#include "usbinput.h"
#include "ptp.h"
#include "acpi.h"
#include "tpoint.h"

#define RDC_NT_STATUS
#include "smbtp.c"
#undef RDC_NT_STATUS
#include "../../../status/test/livestub.h"

ULONG NtStatusConsoleEpoch(ULONG *Session)
{
    if (Session) *Session = 0;
    return 1;
}

ULONG UsbPollWantMs, UsbDebugLevel;
int SmbHostCount;

#define F03_TX 0x90

static ULONG g_now;
static UCHAR g_regs[0x100], g_fifo[64], g_irq;
static unsigned g_head, g_count;
static struct { USHORT Addr; UCHAR Count; } g_map[8];
static UCHAR g_started;
static unsigned g_f03_reads, g_sent, g_mute_at, g_drop_at, g_phase, g_writes, g_enables;
static UCHAR g_tp[256], g_location;
static unsigned g_short;                    /* the n-th read from now is short */
static unsigned g_flag;                     /* the n-th stick byte from now is flagged */
static BOOLEAN g_mask_fails;                /* F01 does not take F03's interrupt */
static BOOLEAN g_second_fails;              /* F01 refuses it once it is on */
static unsigned g_fail_2d, g_fail_f03;     /* so many reads of each fail */
static unsigned g_fail_takes;               /* a failed stick read takes this many bytes */
static BOOLEAN g_short_2d;                  /* the sensor's blocks come short */
static BOOLEAN g_status_fails;              /* F01's device status is not read */
static BOOLEAN g_mask_read_fails;           /* F01's interrupt enable is not read */
static unsigned g_gpio_reads;
static BOOLEAN g_other;                     /* another pad's transfer on the host */
/* the volatile key of rdcf03.c: it outlives the driver's own data */
static BOOLEAN g_mark, g_mark_fails;
static unsigned g_marks, g_unmarked;       /* commands sent ahead of the mark */
static ULONG g_speed, g_scroll = 1;
static int g_x, g_y, g_buttons, g_moves, g_wheel, g_middles;

/* every transfer on the host, with its time and bytes (t_nof03) */
static BOOLEAN g_nof03;                     /* a pad without F03 */
static unsigned long g_hash = 2166136261UL;
static unsigned g_transfers;
static void Note(const void *d, unsigned n)
{
    const unsigned char *c = (const unsigned char *)d;

    while (n--) g_hash = ((g_hash ^ *c++) * 16777619UL) & 0xFFFFFFFFUL;
}
static void Transfer(char op, UCHAR a, UCHAR code, const UCHAR *d, ULONG n)
{
    unsigned char h[7];

    h[0] = (unsigned char)op; h[1] = a; h[2] = code;
    h[3] = (unsigned char)g_now; h[4] = (unsigned char)(g_now >> 8); h[5] = (unsigned char)(g_now >> 16);
    h[6] = (unsigned char)n;
    Note(h, sizeof(h));
    if (d && op == 'W' && code >= 0x80 && n == 4 && d[3]) {
        /* The constants of t_nof03 are older than the byte count of a write's
           mapping entry; t_entries checks that byte. */
        unsigned char e[4];
        memcpy(e, d, 4);
        e[2] = 0;
        Note(e, 4);
    } else if (d) Note(d, n);
    ++g_transfers;
}

static int fails, checks;
static void chk(int c, const char *what)
{
    checks++;
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}

#ifndef TSMB_OLD
BOOLEAN RdcF03Quiet(void) { return g_mark; }
BOOLEAN RdcF03Arm(void)
{
    if (g_mark || g_mark_fails) return FALSE;
    g_mark = TRUE;
    return TRUE;
}
void RdcF03Finish(BOOLEAN Interrupted)
{
    if (Interrupted) g_marks++;
    else g_mark = FALSE;
}
#endif

volatile ULONG RdcSetSerial;
ULONG RdcGetConfig(const char *Name, ULONG Default)
{
    if (!strcmp(Name, "StickSpeed")) return g_speed;
    return !strcmp(Name, "StickMiddleScroll") ? g_scroll : Default;
}

/* ------------------------------------------------------------------ */
/* the TrackPoint                                                       */
/* ------------------------------------------------------------------ */
static void Put(UCHAR b)
{
    if (g_mute_at && g_sent == g_mute_at) return;
    if (g_count < sizeof(g_fifo)) g_fifo[(g_head + g_count++) % sizeof(g_fifo)] = b;
    g_irq |= 4;
}

static void Stick(UCHAR b)
{
    ++g_sent;
    if (b == 0xE2 && !g_mark) ++g_unmarked;
    if (g_sent == g_drop_at) return;
    switch (g_phase) {
    case 1:
        g_phase = b == 0x81 ? 2 : b == 0x47 ? 4 : 0;
        Put(0xFA);
        if (!g_phase) Put(g_tp[b]);
        return;
    case 2: case 4:
        g_location = b;
        ++g_phase;
        Put(0xFA);
        return;
    case 3: case 5:
        g_tp[g_location] = (UCHAR)(g_phase == 3 ? b : g_tp[g_location] ^ b);
        ++g_writes;
        g_phase = 0;
        Put(0xFA);
        return;
    }
    if (b == 0xE2) g_phase = 1;
    if (b == 0xF4) ++g_enables;
    Put(0xFA);
    if (b == 0xF4 && g_mask_fails) {            /* a press right behind the ACK */
        Put(0x09);
        Put(5);
        Put(0);
    }
    if (b == 0xE1) {
        Put(0x01);
        Put(0x0E);
    }
}

static void Motion(int dx, int dy, int buttons)
{
    g_mute_at = 0;
    Put((UCHAR)(0x08 | buttons | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0)));
    Put((UCHAR)dx);
    Put((UCHAR)dy);
}

/* ------------------------------------------------------------------ */
/* the RMI4 pad behind the SMBus transfers                              */
/* ------------------------------------------------------------------ */
struct _SMB_HOST { int Unused; };
static SMB_HOST Host;

static int g_fresh;

static int Block(UCHAR Code, UCHAR *Buf)
{
    static const UCHAR f01[] = { 0x10, 0x28, 0x30, 0x40, 1, 0x01 };
    static const UCHAR f11[] = { 0x50, 0x58, 0x60, 0x70, 1, 0x11 };
    static const UCHAR f03[] = { 0x80, 0x00, 0x00, F03_TX, 1, 0x03 };
    USHORT a = g_map[Code & 7].Addr;
    int n = g_map[Code & 7].Count, i, filled;

    memset(Buf, 0, SMB_BLOCK_MAX);
    if (a == 0xE9) memcpy(Buf, f01, sizeof(f01));
    else if (a == 0xE3) memcpy(Buf, f11, sizeof(f11));
    else if (a == 0xDD && !g_nof03) memcpy(Buf, f03, sizeof(f03));
    else if (a == F03_TX + 2 && g_fail_f03) {
        --g_fail_f03;
        for (; g_fail_takes && g_count; --g_fail_takes, --g_count) g_head = (g_head + 1) % sizeof(g_fifo);
        return SMB_ERR;
    } else if (a == F03_TX + 2) {
        ++g_f03_reads;
        /* the pad fills the buffers only with F03's interrupt on, behind a
           read of the interrupt status */
        filled = (g_regs[0x31] & 4) && g_fresh;
        g_fresh = 0;
        for (i = 0; filled && i + 1 < n && g_count; i += 2) {
            Buf[i] = 1;
            if (g_flag && !--g_flag) Buf[i] |= RMIF03_OB_ERROR;
            Buf[i + 1] = g_fifo[g_head];
            g_head = (g_head + 1) % sizeof(g_fifo);
            --g_count;
        }
        if (g_count) g_irq |= 4;
        if (g_short && !--g_short) return n - 2;
    } else if (a == 0x31 && g_mask_read_fails) {
        return SMB_ERR;
    } else if (a == 0x90) {
        ++g_gpio_reads;
    } else if (a == 0x40 && g_status_fails) {
        return SMB_ERR;
    } else if (a == 0x70 && g_fail_2d) {
        --g_fail_2d;
        return SMB_ERR;
    } else if (a == 0x70 && g_short_2d) {
        return n - 1;
    } else if (a == 0x41) {
        Buf[0] = g_irq;
        g_irq = 0;
        g_fresh = 1;
    } else if (a < sizeof(g_regs)) {
        for (i = 0; i < n && a + i < (int)sizeof(g_regs); i++) Buf[i] = g_regs[a + i];
    }
    return n;
}

SMB_HOST *SmbHostGet(int i) { (void)i; return &Host; }
int SmbHostPorts(SMB_HOST *h) { (void)h; return 1; }
const char *SmbHostName(SMB_HOST *h) { (void)h; return "test"; }
int SmbHostDescribe(SMB_HOST *h, char *b, int n) { (void)h; (void)b; (void)n; return 0; }
BOOLEAN SmbHostReady(SMB_HOST *h) { (void)h; return TRUE; }
void SmbHostService(SMB_HOST *h) { (void)h; }
void SmbHostStart(SMB_HOST *h) { (void)h; }
void SmbHostSettle(SMB_HOST *h) { (void)h; }
void SmbHostProbe(UCHAR b, UCHAR d, UCHAR f, ULONG i, ULONG c) { (void)b; (void)d; (void)f; (void)i; (void)c; }
ULONG SmbHostWaited;
BOOLEAN SmbHostIdle(SMB_HOST *h) { (void)h; return (BOOLEAN)(!g_started && !g_other); }
int SmbReadByteData(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c) { (void)h; (void)p; Transfer('b', a, c, NULL, 0); return c == 0xFD ? 2 : 0; }
int SmbWriteByte(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c) { (void)h; (void)p; Transfer('w', a, c, NULL, 0); return SMB_OK; }

int SmbReadBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c, UCHAR *b)
{
    int n;

    (void)h; (void)p;
    n = Block(c, b);
    Transfer('R', a, c, b, n < 0 ? 0 : (ULONG)n);
    return n;
}

int SmbWriteBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c, const UCHAR *b, ULONG n)
{
    ULONG i;

    (void)h; (void)p;
    Transfer('W', a, c, b, n);
    if (c >= 0x80) {
        if (b[3] && !b[2]) return -1;           /* a write entry names its length too */
        g_map[c & 7].Addr = (USHORT)(b[0] | (b[1] << 8));
        g_map[c & 7].Count = b[2];
        return SMB_OK;
    }
    if (g_mask_fails && g_map[c & 7].Addr == 0x31 && (b[0] & 4)) return -1;
    if (g_second_fails && g_map[c & 7].Addr == 0x31 && (g_regs[0x31] & 4)) return -1;
    for (i = 0; i < n; i++) {
        ULONG at = g_map[c & 7].Addr + i;

        if (at == F03_TX) Stick(b[i]);
        else if (at < sizeof(g_regs)) g_regs[at] = b[i];
    }
    return SMB_OK;
}

int SmbStartReadBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c)
{
    (void)h; (void)p;
    Transfer('S', a, c, NULL, 0);
    g_started = (UCHAR)(c | 0x40);
    return SMB_OK;
}

int SmbCollect(SMB_HOST *h, UCHAR *b)
{
    UCHAR code = (UCHAR)(g_started & 0x3F);

    int n;

    (void)h;
    g_started = 0;
    n = Block(code, b);
    Transfer('C', 0, code, b, n < 0 ? 0 : (ULONG)n);
    return n;
}

/* ------------------------------------------------------------------ */
/* OS, HID and engine fakes                                             */
/* ------------------------------------------------------------------ */
void  UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void  UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int   UsbMemCmp(const void *a, const void *b, ULONG n) { return memcmp(a, b, n); }
void *OsAlloc(ULONG n) { return calloc(1, n ? n : 1); }
void  OsFree(void *p) { free(p); }
void  OsStallUs(ULONG us) { (void)us; }
void  OsSleepMs(ULONG ms) { g_now += ms; }
ULONG OsTimeMs(void) { return g_now; }
ULONG OsGetConfig(const char *n, ULONG d) { (void)n; return d; }
ULONG OsPciRead(UCHAR b, UCHAR d, UCHAR f, ULONG o, int s) { (void)b; (void)d; (void)f; (void)o; (void)s; return 0xFFFFFFFFUL; }
void  OsPciWrite(UCHAR b, UCHAR d, UCHAR f, ULONG o, ULONG v, int s) { (void)b; (void)d; (void)f; (void)o; (void)v; (void)s; }
int   AcpiInit(void) { return 0; }
const ACPI_TABLE *AcpiTable(int i) { (void)i; return NULL; }

static char g_log[4096];

int UsbFormat(char *b, int n, const char *f, ...)
{
    va_list ap;
    int r;

    va_start(ap, f);
    r = _vsnprintf(b, n, f, ap);
    va_end(ap);
    if (r < 0 || r >= n) r = n - 1;
    b[r] = 0;
    return r;
}

void UsbLog(ULONG l, const char *f, ...)
{
    va_list ap;
    size_t used = strlen(g_log);

    (void)l;
    va_start(ap, f);
    _vsnprintf(g_log + used, sizeof(g_log) - 1 - used, f, ap);
    va_end(ap);
}

void *HidExtAdd(UCHAR k, const HID_MOUSE_LAYOUT *l, HID_LED_FN f, void *c)
{
    static int handles[2];
    static int next;

    (void)k; (void)l; (void)f; (void)c;
    return &handles[next++ & 1];
}
void HidExtRemove(void *h) { (void)h; }
void HidExtMouse(void *h, UCHAR b, LONG x, LONG y, SHORT w, SHORT p)
{
    (void)h; (void)p;
    g_wheel += w;
    if ((b & 4) && !(g_buttons & 4)) ++g_middles;
    g_x += x;
    g_y += y;
    g_buttons = b;
    ++g_moves;
}
void PtpInit(PTP_STATE *s, const HID_PTP_LAYOUT *l) { (void)s; (void)l; }
void PtpReport(PTP_STATE *s, const UCHAR *r, ULONG l, void *m) { (void)s; (void)r; (void)l; (void)m; }
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }

/* ------------------------------------------------------------------ */
static void PowerOn(void)
{
    memset(g_tp, 0, sizeof(g_tp));
    g_tp[0x4A] = 0x80;
    g_tp[TP_EXT_BTN] = 0x33;
    g_tp[0x60] = 0x61;
    g_phase = g_head = g_count = 0;
}

static void Model(void)
{
    memset(g_regs, 0, sizeof(g_regs));
    g_regs[0x51] = 0x10;                        /* F11 absolute data */
    g_regs[0x67] = 0x04;                        /* its largest X and Y */
    g_regs[0x69] = 0x04;
    g_regs[0x80] = 0x11;                        /* F03: one device, one second query byte */
    g_regs[0x81] = 7;                           /* seven output buffers */
    g_sent = g_mute_at = g_drop_at = g_writes = g_enables = g_f03_reads = g_marks = g_unmarked = g_short = g_flag = 0;
    g_mask_fails = FALSE;
    g_mark = g_mark_fails = g_other = FALSE;
    g_scroll = 1;
    g_log[0] = 0;
    PowerOn();
}

static void Pass(SMB_PAD *p)
{
    ULONG want;

    g_now += 2;
    Service(p, g_now, &want);
}

#ifndef TSMB_OLD
/* a driver just loaded finds the pad */
static SMB_PAD *Load(void)
{
    SMB_PAD *p = (SMB_PAD *)OsAlloc(sizeof(*p));
    unsigned sent = g_sent;

    g_started = 0;
    p->H = &Host;
    p->Addr = RMI_ADDR;
    p->Kind = SMB_PAD_SYNAPTICS;
    p->ClickPad = 1;
    strcpy(p->Name, "rmi4 2c");
    chk(StartPad(p) && Attach(p) && g_sent == sent && !(p->IrqMask & p->IrqF03),
        "stick: the pad starts without a byte to F03");
    Pass(p);                                    /* the worker opens F03 */
    return p;
}

#endif

static void Unload(SMB_PAD *p)
{
    OsFree(p->Ptp);
    OsFree(p);
}

static void Run(SMB_PAD *p, ULONG ms)
{
    ULONG end = g_now + ms;

    while ((LONG)(g_now - end) < 0) Pass(p);
}

static void Motionless(void) { g_x = g_y = g_buttons = g_moves = g_wheel = g_middles = 0; }

#ifndef TSMB_OLD
static void t_open(void)
{
    SMB_PAD *p;

    Model();
    g_speed = 0x90;
    g_tp[0x2D] = 1;                             /* left by an earlier owner */
    Put(0xAA);
    Put(0x00);
    p = Load();
    chk(p->HasF03 && RmiF03Streaming(&p->F03Port) && p->StickTp.Variant == TP_VARIANT_IBM && g_enables == 1,
        "stick: F03 opens and the TrackPoint is identified");
    chk(p->StickKnown, "stick: known to Status from its set-up, before any Status read");
    chk(g_tp[0x60] == 0x90 && g_tp[0x4A] == 0x80 && g_tp[0x2D] == 0 && p->StickTp.Applied == 1,
        "stick: only the setting that is set is written, after the safety step");
    chk(!g_unmarked && !g_mark, "stick: the mark is written before the commands and taken back");
    chk((p->IrqMask & p->IrqF03) && (g_regs[0x31] & 4), "stick: the attention mask includes F03");
    chk(strstr(g_log, "with middle button, 1 settings written, uncertain 0") != NULL,
        "stick: the button information and the writes are in the evidence");
    Motionless();
    Motion(5, -3, 1);
    Run(p, 40);
    chk(g_x == 5 && g_y == 3 && g_buttons == 1, "stick: motion and buttons reach the pointer");
    /* the stick was reset with its button held: AA 00, the set-up again */
    PowerOn();
    g_sent = 0;
    Put(0xAA);
    Put(0x00);
    Run(p, 40);
    chk(g_tp[0x60] == 0x90 && p->F03Port.Replays == 1 && RmiF03Streaming(&p->F03Port),
        "stick: the worker replays the settings after a reset");
    chk(g_buttons == 0, "stick: a button held across the reset is released");
    Motionless();
    Motion(-2, 0, 0);
    Run(p, 40);
    chk(g_x == -2 && g_y == 0, "stick: motion after the replay");
    Unload(p);
}

static ULONG Touching(int Row)
{
    struct rdch_st_row rows[4];
    ULONG n = SmbStatusRows(rows, 4);

    if (n != 2 || rows[1].kind != RDCH_ST_KIND_STICK || !(rows[1].state & RDCH_ST_S_ACTIVITY_AVAILABLE)) return 2;
    return (rows[Row].state & RDCH_ST_S_TOUCHING) != 0;
}

/* Live data (record 0047): the rows of Status and their sources. */
static int LiveRows(SMB_PAD *p, struct rdch_live_row *Rows)
{
    struct rdch_st_row status[4];
    ULONG n = SmbStatusRows(status, 4), i;

    if (SmbLiveRows(Rows, 4, 77) != n || n != 2) return 0;
    for (i = 0; i < n; i++)
        if (Rows[i].id != status[i].id || Rows[i].generation != status[i].generation ||
            Rows[i].kind != status[i].kind || Rows[i].events != 77) return 0;
    return LiveHandle == p->Stick && Rows[0].x_max == p->Ptp->MaxX && (Rows[1].flags & RDCH_LV_S_HW_BUTTONS);
}

/* The stick's row is in use on motion or a held button, and the pad's is not. */
static void t_activity(void)
{
    SMB_PAD *p;
    struct rdch_live_row live[4];

    Model();
    g_speed = 0x90;
    p = Load();
    Pads[0] = p;
    SmbTpCount = 1;
    Run(p, 500);
    chk(Touching(1) == 0, "stick: at rest");
    Motion(3, 0, 0);
    Run(p, 40);
    chk(Touching(1) == 1 && Touching(0) == 0, "stick: motion marks the stick and not the pad");
    Run(p, 500);
    chk(Touching(1) == 0, "stick: idle again");
    Motion(0, 0, 1);
    Run(p, 600);
    chk(Touching(1) == 1, "stick: a held button");
    chk(LiveRows(p, live) && live[1].hw_buttons == 1 && !live[0].hw_buttons && !LiveTouched,
        "live: the stick's button, and a pad at rest");
    LiveStickX = LiveStickMiddle = 0;
    p->NoScroll = 0;
    Motion(0, 40, 4);
    Run(p, 60);
    chk(LiveStickMiddle == 4 && LiveStickY != 0, "live: the stick's own motion while its middle button scrolls");
    /* StickMiddleScroll changed while the middle button scrolls (record 0048) */
    g_scroll = 0;
    RdcSetSerial++;
    Motion(0, 40, 4);
    Run(p, 40);
    chk(!p->NoScroll && SmbStickHeld(), "stick: a changed setting waits for the middle button");
    Motion(0, 0, 0);
    Run(p, 40);
    Motion(2, 0, 0);
    Run(p, 40);
    chk(p->NoScroll && !SmbStickHeld(), "stick: and is taken when it is up");
    g_scroll = 1;
    RdcSetSerial++;
    Motion(0, 40, 4);
    Run(p, 40);
    chk(!p->NoScroll && p->Scroll.Held, "stick: a press behind a change has the new setting");
    Motion(0, 0, 0);
    Run(p, 40);
    chk(LiveStickButtons == 0, "live: the stick's buttons up");
    chk(Touching(1) == 1, "stick: its release is use too");
    Run(p, 500);
    chk(Touching(1) == 0, "stick: idle behind the release");
    Motion(0, 0, 1);
    Run(p, 40);
    ClearInputHistory(p);
    chk(Touching(1) == 0, "stick: a stop clears it");
    SmbTpCount = 0;
    Unload(p);
}

/* A write entry carries its byte count and serves that count only. */
static void t_entries(void)
{
    static const UCHAR v[2] = { 0, 0 };
    SMB_PAD *p;
    UCHAR one = 0, two = 0;

    Model();
    p = Load();
    chk(RmiWrite(p, 0x70, v, 1) == SMB_OK && RmiCode(p, 0x70, 1, FALSE, &one) == SMB_OK,
        "stick: a write of one byte");
    chk(RmiWrite(p, 0x70, v, 2) == SMB_OK && RmiCode(p, 0x70, 2, FALSE, &two) == SMB_OK,
        "stick: a write of two bytes to the same register");
    chk(one != two && g_map[one].Count == 1 && g_map[two].Count == 2, "stick: an entry for each length");
    Unload(p);
}

/* The stick streams and F01 does not take its interrupt: what it sent with
   its ACK stays where it is. */
static void t_irqfail(void)
{
    SMB_PAD *p;

    Model();
    g_speed = 0x90;
    g_mask_fails = TRUE;
    Motionless();
    p = Load();
    chk(g_enables == 0 && g_x == 0 && g_buttons == 0,
        "stick: nothing goes out while its interrupt is refused");
    chk(strstr(g_log, "RMI4 write of 0031 failed at the data block (-1)") != NULL,
        "stick: the refused write is told by register and step");
    g_mask_fails = FALSE;                       /* it passes: the stick is tried again */
    Run(p, 6000);
    chk(RmiF03Streaming(&p->F03Port), "stick: it streams once the pad takes its interrupt");
    Unload(p);
}

/* The attention is on from before the stick streams: a second write of it,
   refused, must not restart the pad. */
static void t_one_enable(void)
{
    SMB_PAD *p;

    Model();
    g_second_fails = TRUE;
    p = Load();
    chk(RmiF03Streaming(&p->F03Port) && p->RetryAt == 0 && (g_regs[0x31] & 4),
        "stick: its interrupt is written once");
    /* a stick that reset itself is set up again with the attention still on */
    g_mask_read_fails = TRUE;
    PowerOn();
    Put(0xAA);
    Put(0x00);
    Run(p, 40);
    chk(p->F03Port.Replays == 1 && RmiF03Streaming(&p->F03Port) && p->RetryAt == 0,
        "stick: the set-up again writes no interrupt that is on");
    g_mask_read_fails = FALSE;
    g_second_fails = FALSE;
    Unload(p);
}

/* A short sensor block is a failed read: nothing of it goes out, it counts,
   and the block is read again without a new interrupt. */
static void t_resync_short(void)
{
    SMB_PAD *p;
    ULONG reports;

    Model();
    p = Load();
    Run(p, 100);
    reports = p->Reports;
    g_short_2d = TRUE;
    g_irq |= 2;
    Run(p, 100);
    chk(p->Resync && p->Errors > 1 && p->Reports == reports, "stick: a short sensor block is a failed read");
    g_short_2d = FALSE;
    Run(p, 100);
    Motionless();
    Motion(0, 0, 1);
    Run(p, 40);
    chk(g_buttons == 1, "stick: its button held before the short blocks");
    g_short_2d = TRUE;
    Motion(0, 0, 0);
    g_irq |= 2;                                 /* the sensor's beside the stick's */
    Run(p, 40);
    chk(g_buttons == 0, "stick: its release is read behind a short sensor block");
    reports = p->Reports;
    g_irq |= 2;
    Run(p, 40);
    g_short_2d = FALSE;
    Run(p, 100);
    chk(!p->Resync && p->Errors == 0 && p->Reports > reports, "stick: the data owed is read again");
    Unload(p);
}

/* The device status fails while the pad's data is owed: the release the stick
   sent with that attention is read all the same. */
static void t_status_late(void)
{
    SMB_PAD *p;

    Model();
    p = Load();
    Run(p, 100);
    Motionless();
    Motion(0, 0, 1);
    Run(p, 40);
    chk(g_buttons == 1, "stick: its button held before the status fails");
    g_status_fails = TRUE;
    p->Resync = 1;
    Motion(0, 0, 0);
    Run(p, 40);
    chk(g_buttons == 0, "stick: its release is read behind a failed device status");
    /* a pad with wired buttons: their levels are read with that attention */
    p->HasGpio = 1;
    p->IrqGpio = 8;
    p->Gpio.Data = 0x90;
    p->GpioRegs = 1;
    p->IrqMask |= 8;
    g_irq |= 8;
    g_gpio_reads = 0;
    p->Resync = 1;
    Run(p, 40);
    chk(g_gpio_reads != 0, "stick: the wired buttons are read behind a failed device status");
    p->HasGpio = 0;
    Run(p, 2000);                               /* past every failure count */
    chk(p->Resync && p->Errors == 0 && p->RetryAt == 0 && !p->GiveBackPending,
        "stick: a status that stays unread does not cost the pad");
    g_status_fails = FALSE;
    Run(p, 100);
    chk(!p->Resync && p->Errors == 0, "stick: the pad's data follows");
    Unload(p);
}

/* One hard error on either read: the release behind it still arrives. */
static void t_one_error(void)
{
    SMB_PAD *p;
    int which;

    for (which = 0; which < 2; ++which) {
        Model();
        p = Load();
        Run(p, 100);
        Motionless();
        Motion(0, 0, 1);
        Run(p, 40);
        chk(g_buttons == 1, "stick: its button held before the error");
        if (which) g_fail_f03 = 1;
        else g_fail_2d = 1;
        Motion(0, 0, 0);
        g_irq |= 2;
        Run(p, 100);
        chk(!g_fail_2d && !g_fail_f03 && g_buttons == 0,
            which ? "stick: its own read failed once, the release follows" :
                    "stick: a sensor read failed once, the release follows");
        Unload(p);
    }
}

/* A failed read that took the end of a packet: the next one is not decoded
   against the header left behind. */
static void t_error_takes(void)
{
    SMB_PAD *p;

    Model();
    p = Load();
    Run(p, 100);
    Motionless();
    Motion(0, 0, 1);
    Run(p, 40);
    g_short = 1;                                /* a release in a short block */
    Motion(0, 0, 0);
    Run(p, 40);
    chk(g_buttons == 1, "stick: a button waits for the stick's word behind a short block");
    Run(p, 5000);
    chk(g_buttons == 0, "stick: no button stays down behind a short block");
    Motion(0, 0, 1);
    Run(p, 40);
    Motionless();
    Put(0x08);                                  /* the release's header arrives */
    Run(p, 40);
    g_fail_f03 = 1;
    g_fail_takes = 2;                           /* its rest goes with the failed read */
    Put(0);
    Put(0);
    Run(p, 40);
    Motion(1, 0, 0);
    Run(p, 40);
    Motion(1, 0, 0);
    Run(p, 40);
    chk(g_x == 2 && g_y == 0 && g_buttons == 0,
        "stick: a packet taken by a failed read is forgotten, the next two count");
    Unload(p);
}

/* A wired middle button still down when stick bytes are lost gives no click. */
static void t_lost_middle(void)
{
    SMB_PAD *p;

    Model();
    p = Load();
    p->StickButtons = 4;
    p->Scroll.Held = 1;
    p->Scroll.Scrolled = TRUE;
    F03Lost(p);
    chk(p->Scroll.Held && p->Scroll.Scrolled, "stick: a held wired middle button stays a scroll");
    p->StickButtons = 0;
    Unload(p);
}

/* the bytes of a middle press, motion and release */
static void t_scroll(void)
{
    SMB_PAD *p;

    Model();
    p = Load();
    Motionless();
    Motion(0, 0, 4);
    Motion(0, 12, 4);
    Motion(3, 12, 4);
    Run(p, 80);
    chk(g_wheel == 2 && g_x == 0 && g_y == 0 && g_middles == 0, "stick: the held middle button scrolls");
    Motion(0, 0, 0);
    Run(p, 40);
    chk(g_middles == 0 && g_buttons == 0, "stick: no click after scrolling");
    Motion(0, 0, 4);
    Motion(0, 0, 0);
    Run(p, 40);
    chk(g_middles == 1 && g_buttons == 0, "stick: a press without scrolling is a middle click");
    /* the stick is reset while the button is held */
    Motion(0, 0, 4);
    Run(p, 40);
    PowerOn();
    Put(0xAA);
    Put(0x00);
    Run(p, 40);
    chk(p->F03Port.Replays == 1 && g_middles == 1, "stick: a press cut short by a reset is no click");
    Unload(p);

    Model();
    g_scroll = 0;
    p = Load();
    Motionless();
    Motion(0, 12, 4);
    Run(p, 40);
    chk(g_wheel == 0 && g_y == -12 && g_buttons == 4, "stick: StickMiddleScroll 0 keeps a plain button");
    Unload(p);
}

/* a set-up never starts while a transfer is in flight, and the bytes of an
   F03 read that a suspend ended never reach the pointer */
static void t_flight(void)
{
    SMB_PAD *p;
    unsigned sent, reads;
    int i;

    Model();
    g_speed = 0x90;
    p = Load();
    Motionless();
    PowerOn();
    Put(0xAA);
    Put(0x00);
    for (i = 0; i < 100 && !RmiF03ReplayPending(&p->F03Port); i++) Pass(p);
    sent = g_sent;
    g_other = TRUE;
    Run(p, 40);
    chk(RmiF03ReplayPending(&p->F03Port) && g_sent == sent, "stick: no replay while the host is busy");
    g_other = FALSE;
    Run(p, 40);
    chk(g_tp[0x60] == 0x90 && RmiF03Streaming(&p->F03Port), "stick: the replay when the host is idle");

    Motion(7, 7, 1);
    for (i = 0; i < 100 && !(p->Step == 2 && p->Job == JOB_F03); i++) Pass(p);
    chk(p->Step == 2 && p->Job == JOB_F03 && g_started, "stick: an F03 read in flight");
    sent = g_sent;
    reads = g_f03_reads;
    Pads[0] = p;
    SmbTpCount = SmbHostCount = 1;
    SmbusSuspend();
    PowerOn();
    chk(g_f03_reads == reads + 1 && !g_started, "stick: a suspend ends the read");
    SmbusResume();
    SmbTpCount = SmbHostCount = 0;
    chk(g_sent == sent && p->F03Due, "stick: the wake itself sends no byte to F03");
    Run(p, 40);
    chk(g_tp[0x60] == 0x90 && RmiF03Streaming(&p->F03Port) && g_x == 0 && g_y == 0 && g_buttons == 0,
        "stick: the set-up after a resume, no motion from the ended read");
    Motion(1, 0, 0);
    Run(p, 40);
    chk(g_x == 1 && g_y == 0 && g_buttons == 0, "stick: motion after a resume");
    Unload(p);
}

/* blocks shorter than the output buffers */
static void t_short(void)
{
    SMB_PAD *p;

    Model();
    g_speed = 0x90;
    p = Load();
    Motionless();
    g_short = 1;
    Motion(4, 4, 1);
    Run(p, 40);
    chk(g_x == 0 && g_buttons == 0 && p->F03Port.BusErrors == 1 && RmiF03Streaming(&p->F03Port),
        "stick: a short read of the stream is dropped whole");
    Motion(1, 0, 0);
    Run(p, 40);
    chk(g_x == 1 && g_y == 0, "stick: the packet after a short read");
    Motionless();
    Put(0x09);                                  /* the rest of it is in the short read */
    Run(p, 40);
    g_short = 1;
    Put(4);
    Put(4);
    Run(p, 40);
    Motion(1, 0, 0);
    Run(p, 40);
    chk(g_x == 1 && g_y == 0 && g_buttons == 0, "stick: a packet cut by a short read is forgotten");
    Motion(0, 0, 1);
    Run(p, 40);
    Motionless();
    g_buttons = 1;
    g_flag = 2;                                 /* the X of the next packet */
    Motion(7, 9, 1);
    Run(p, 40);
    chk(g_x == 0 && g_y == 0 && g_buttons == 1, "stick: a flagged byte splices no motion");
    Motion(1, 0, 0);
    Run(p, 40);
    chk(g_x == 1 && g_y == 0 && g_buttons == 0, "stick: the packet after a flagged byte");
    Motionless();
    g_flag = 2;
    Motion(7, 9, 0);
    Motion(1, 0, 0);
    Run(p, 40);
    chk(g_x == 0 && g_y == 0, "stick: a read with a flagged byte moves nothing");
    Unload(p);

    Model();
    p = (SMB_PAD *)OsAlloc(sizeof(*p));
    p->H = &Host;
    p->IrqRegs = 1;
    p->F03.Data = F03_TX;
    {
        UCHAR obs[14];

        chk(F03Read(p, F03_TX + 2, obs, 14) == 0, "stick: a whole read of the output buffers");
        g_short = 1;
        chk(F03Read(p, F03_TX + 2, obs, 14) == -1, "stick: a short read during a set-up is a failure");
    }
    OsFree(p);
}

/* the registry does not take the mark */
static void t_nomark(void)
{
    SMB_PAD *p;

    Model();
    g_mark_fails = TRUE;
    g_speed = 0x90;
    p = Load();
    chk(RmiF03Streaming(&p->F03Port) && g_writes == 0 && g_unmarked == 0 && g_tp[0x60] == 0x61,
        "stick: no register access without the mark");
    chk(strstr(g_log, "plain stick motion, reason 10") != NULL, "stick: the missing mark is in the evidence");
    Motionless();
    Motion(5, 0, 1);
    Run(p, 40);
    chk(g_x == 5 && g_buttons == 1, "stick: plain motion without the mark");
    Unload(p);
}

static void t_quiet(void)
{
    SMB_PAD *p;
    unsigned sent;
    int i;

    for (i = 0; i < 2; i++) {
        /* E2 81 60 of the one setting: 14 is its address */
        Model();
        g_speed = 0x90;
        if (i) g_drop_at = 14; else g_mute_at = 14;
        p = Load();
        sent = g_sent;
        chk(sent == 14 && g_marks == 1 && g_mark && !RmiF03Streaming(&p->F03Port) && !(p->IrqMask & p->IrqF03) &&
            g_enables == 0, "stick: an interrupted command marks F03 quiet, the pad goes on");
        /* a reset reply, polled for a while */
        g_mute_at = g_drop_at = 0;
        PowerOn();
        Put(0xAA);
        Put(0x00);
        Run(p, 200);
        chk(g_sent == sent, "stick: no byte at a later reset reply");
        /* the pad set up again (its own reset), and a resume */
        chk(StartPad(p), "stick: the pad starts again");
        Run(p, 40);
        chk(g_sent == sent && !RmiF03Streaming(&p->F03Port), "stick: no byte at a restart of the pad");
        Pads[0] = p;
        SmbTpCount = 1;
        SmbusSuspend();
        SmbusResume();
        SmbTpCount = 0;
        Run(p, 40);
        chk(g_sent == sent && !p->Dead, "stick: no byte at a resume");
        Unload(p);
        /* the driver unloaded and loaded again, the stick still powered */
        g_f03_reads = 0;
        p = Load();
        Run(p, 40);
        chk(g_sent == sent && g_f03_reads == 0 && strstr(g_log, "interrupted since Windows started"),
            "stick: no byte after an unload and reload");
        Unload(p);
    }
    /* the next boot */
    Model();
    p = Load();
    chk(RmiF03Streaming(&p->F03Port) && g_marks == 0, "stick: a new boot opens F03 again");
    Unload(p);
}

#endif

/* A pad without F03: the same transfers, at the same times and with the same
 * bytes, as the driver before F03 made through this scenario (start, reports,
 * suspend and resume, the pad set up again). The constants were read from it. */
#define NOF03_TRANSFERS 298
#define NOF03_HASH 0xA70ED882UL
static void t_nof03(void)
{
    SMB_PAD *p;
    int i;

    Model();
    g_nof03 = TRUE;
    g_now = 1000;
    g_hash = 2166136261UL;
    g_transfers = 0;
    g_started = 0;
    p = (SMB_PAD *)OsAlloc(sizeof(*p));
    p->H = &Host;
    p->Addr = RMI_ADDR;
    p->Kind = SMB_PAD_SYNAPTICS;
    p->ClickPad = 1;
    strcpy(p->Name, "rmi4 2c");
    chk(StartPad(p) && Attach(p) && !p->HasF03, "stick: a pad without F03 starts");
    for (i = 0; i < 20; i++) {
        g_irq |= 2;                             /* 2D data */
        Run(p, 24);
    }
    Pads[0] = p;
    SmbTpCount = 1;
    SmbusSuspend();
    SmbusResume();
    SmbTpCount = 0;
    Run(p, 100);
    chk(StartPad(p), "stick: a pad without F03 is set up again");
    Run(p, 100);
    printf("nof03 transfers %u hash %08lx\n", g_transfers, g_hash);
    chk(g_transfers == NOF03_TRANSFERS && g_hash == NOF03_HASH && !g_sent && !g_marks && !g_mark,
        "stick: a pad without F03 is driven as before");
    g_nof03 = FALSE;
    Unload(p);
}

int main(void)
{
    t_nof03();
#ifndef TSMB_OLD
    t_open();
    t_irqfail();
    t_entries();
    t_activity();
    t_scroll();
    t_flight();
    t_short();
    t_one_enable();
    t_resync_short();
    t_status_late();
    t_one_error();
    t_error_takes();
    t_lost_middle();
    t_nomark();
    t_quiet();
#endif
    printf("RESULT tsmbstick %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails != 0;
}
