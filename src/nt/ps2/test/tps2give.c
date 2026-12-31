/*
 * tps2give.c - host test of NtPs2SmbusGiveBack (record 0002, section 5): a pad
 * driven on SMBus that stopped answering there is given back to the PS/2 host,
 * on a machine with no PS/2 keyboard.
 *
 * ntps2.c includes ntdrv.h (which has not arrived here) and the DDK's
 * kbdmou.h (which the NT 4.0 DDK copy lacks); the test's ntdrv.h stub supplies
 * the types, and this file stubs the DDK entry points ntps2.c calls, before
 * ntps2.c is included.  Without a PS/2 keyboard NtPs2Init clears Present after
 * the takeover, so the give-back must mark the controller present again; mouse
 * bytes fed through the poll timer are discarded before the give-back (the pad
 * still looks handed to SMBus) and reach OsMouseInput after it.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ntdrv.h"      /* the test stub: the DDK types ntps2.c uses */
#include "ps2.h"
#include "wh_transport.h"
#include "wh_host.h"
#include "smbtp.h"
#include "tpoint.h"
#include "tpguest.h"

/* ---- the DDK entry points ntps2.c calls, stubbed in the test ---- */
static UCHAR g_port[256];
static UCHAR g_ob[16], g_oa[16];   /* the i8042 output buffer: bytes and mouse flags */
static int   g_on;
static int g_starting, g_aux_test_writes;
static UCHAR g_bat_reply, g_aux_test_reply;
static char g_start_log[256];
static unsigned g_start_log_used;
static int g_silent, g_late_byte, g_rearm_reset;
static ULONG g_sleeps, g_locked_sleeps;
static ULONG g_stalls, g_stall_us, g_locked_stall, g_ack_delay, g_ack_at;
static int g_resend, g_resend_then_silent, g_ibf_busy;
static ULONG g_resend_at, g_data_at;
static int g_f5_data;
static ULONG g_f5_ack_delay;
static int g_aux_off, g_aux_cmd, g_reject, g_f4, g_sync, g_locked, g_unlocked_f4, g_unlocked_prefix;
static PKINTERRUPT g_last_sync;
static int g_dpc_queues, g_live_mouse;
static int g_status_debt_case, g_status_tail_read, g_status_early_reset, g_status_enabled;
static ULONG g_status_tail_at, g_status_issued_at;
static ULONG g_status_tail_stall, g_status_issued_stall;
static int g_status_startup, g_status_resets;
/* A TrackPoint alone on the port that stops answering inside a register write
   and takes no more than the second reset behind it. */
static int g_byd;
static int g_stick, g_stick_dead, g_stick_resets, g_stick_guest_lost, g_pad_stick;
static UCHAR g_stick_log[64];
static unsigned g_stick_sent;

/* A keyboard that is typed on while it takes a command: what stands in the
   output buffer behind each byte written to it. */
static int g_kbd_on, g_kbd_sent;
static UCHAR g_kbd_written[2];
static UCHAR g_kbd_after[4][6];
static unsigned g_kbd_after_len[4];

static void AuxReply(UCHAR b)
{
    g_oa[g_on] = 1;
    g_ob[g_on++] = b;
}

static void StickByte(UCHAR v)
{
    if (g_stick_sent < sizeof(g_stick_log)) g_stick_log[g_stick_sent++] = v;
    if (v == 0xFF && ++g_stick_resets == 2) g_stick_dead = 0;
    if (g_stick_sent > 3 && v == 0x4A && g_stick_log[g_stick_sent - 2] == 0x81) g_stick_dead = 1;
    if (g_stick_dead) return;
    AuxReply(0xFA);
    if (v == 0xFF) AuxReply(0xAA);
    if (v == 0xFF || v == 0xF2) AuxReply(0);
    if (v == 0xE1) { AuxReply(2); AuxReply(0x0E); }
}

static UCHAR READ_PORT_UCHAR(const volatile UCHAR *p)
{
    ULONG off = (ULONG)(p) & 0xFF;
    if (off == 0x64) {                 /* the status port: the next byte's flags */
        UCHAR status;
        if (g_ack_at && g_stall_us >= g_ack_at) {
            g_oa[g_on] = 1;
            g_ob[g_on++] = 0xFA;
            g_ack_at = 0;
        }
        if (g_data_at && g_stall_us >= g_data_at) {
            g_oa[g_on] = 1;
            g_ob[g_on++] = 0x08;
            g_data_at = 0;
        }
        if ((g_status_tail_at && g_sleeps >= g_status_tail_at) ||
            (g_status_tail_stall && g_stall_us >= g_status_tail_stall)) {
            g_oa[g_on] = 1;
            g_ob[g_on++] = 0x54;
            g_status_tail_at = g_status_tail_stall = 0;
        }
        if (g_resend_at && g_stall_us >= g_resend_at) {
            g_oa[g_on] = 1;
            g_ob[g_on++] = 0xFE;
            g_resend_at = 0;
        }
        status = g_on ? (UCHAR)(0x01 | (g_oa[0] ? 0x20 : 0)) : 0;
        if (g_ibf_busy) status |= 0x02;
        return status;
    }
    if (off == 0x60 && g_on) {         /* the data port: pop the next byte */
        UCHAR b = g_ob[0];
        int i;
        g_on--;
        if (g_status_debt_case && b == 0x54) g_status_tail_read++;
        for (i = 0; i < g_on; i++) { g_ob[i] = g_ob[i + 1]; g_oa[i] = g_oa[i + 1]; }
        return b;
    }
    return g_port[off];
}

static void WRITE_PORT_UCHAR(volatile UCHAR *p, UCHAR v)
{
    ULONG off = (ULONG)(p) & 0xFF;
    g_port[off] = v;
    if (off == 0x60 && g_kbd_on && !g_aux_cmd) {
        unsigned i;
        if (g_kbd_sent < 2) g_kbd_written[g_kbd_sent] = v;
        if (g_kbd_sent < 4) {
            for (i = 0; i < g_kbd_after_len[g_kbd_sent]; i++) {
                g_oa[g_on] = 0;
                g_ob[g_on++] = g_kbd_after[g_kbd_sent][i];
            }
        }
        g_kbd_sent++;
        return;
    }
    if (off == 0x64) {
        if (v == 0xA9) g_aux_test_writes++;
        if (g_starting && (v == 0x20 || v == 0xA9)) {
            g_oa[g_on] = 0;
            g_ob[g_on++] = v == 0x20 ? 0x30 : g_aux_test_reply;
        }
        if (v == 0xA8) g_aux_off = 0;
        if (v == 0xA7) g_aux_off = 1;
        g_aux_cmd = v == 0xD4;
        if (g_aux_cmd && !g_locked && !g_sync) g_unlocked_prefix++;
    }
    if (off == 0x60 && g_starting && !g_aux_cmd) {
        if (g_port[0x64] != 0x60) {
            g_oa[g_on] = 0;
            g_ob[g_on++] = 0xFA;
            if (v == 0xFF) {
                g_oa[g_on] = 0;
                g_ob[g_on++] = g_bat_reply;
            }
        }
        return;
    }
    if (off == 0x60 && g_aux_cmd && g_stick) {
        g_aux_cmd = 0;
        StickByte(v);
        return;
    }
    if (off == 0x60 && g_aux_cmd && g_status_debt_case) {
        g_aux_cmd = 0;
        g_oa[g_on] = 1;
        g_ob[g_on++] = v == 0xE1 ? 0xFC : 0xFA;
        if (v == 0xFF) {
            g_status_resets++;
            if (!g_status_tail_read &&
                (g_status_startup ? g_status_resets > 1 &&
                 g_stall_us - g_status_issued_stall < 100000 :
                 g_sleeps - g_status_issued_at < 100))
                g_status_early_reset++;
            g_oa[g_on] = 1;
            g_ob[g_on++] = 0xAA;
        }
        if (v == 0xFF || v == 0xF2) {
            g_oa[g_on] = 1;
            g_ob[g_on++] = 0;
        }
        if (v == 0xF4) g_status_enabled++;
        return;
    }
    if (off == 0x60 && g_aux_cmd && v == 0xFF && g_rearm_reset) {
        g_oa[g_on] = 1;
        g_ob[g_on++] = 0xFA;             /* reset ACK, then a silent self-test */
        g_aux_cmd = 0;
    }
    if (off == 0x60 && g_aux_cmd && v == 0xF5) {
        if (g_f5_ack_delay) {
            g_ack_at = g_stall_us + g_f5_ack_delay;
        } else {
            g_oa[g_on] = 1;
            g_ob[g_on++] = 0xFA;
        }
        if (g_f5_data) {
            static const UCHAR extra[] = {0x09, 0xFA, 0x11, 0xFE, 0xFC, 0x22};
            memset(g_oa + g_on, 1, sizeof(extra));
            memcpy(g_ob + g_on, extra, sizeof(extra));
            g_on += sizeof(extra);
        }
        g_aux_cmd = 0;
    }
    if (off == 0x60 && g_aux_cmd && v == 0xF4) {
        g_f4++;
        if (!g_locked && !g_sync) g_unlocked_f4++;
        if (!g_aux_off && !g_silent) {
            if (g_late_byte) {
                g_oa[g_on] = 1;
                g_ob[g_on++] = 0xAA;
            }
            if (g_resend_then_silent) {
                g_resend_at = g_stall_us + 7000;
                g_resend_then_silent = 0;
                g_silent = 1;
            } else if (g_resend) {
                g_oa[g_on] = 1;
                g_ob[g_on++] = 0xFE;
                g_resend--;
            } else if (g_ack_delay) {
                g_ack_at = g_stall_us + g_ack_delay;
            } else {
                g_oa[g_on] = 1;
                g_ob[g_on++] = g_reject ? 0xFC : 0xFA;
            }
        }
        g_aux_cmd = 0;
    }
    if (off == 0x60 && g_aux_cmd && g_live_mouse) {
        g_oa[g_on] = 1;
        g_ob[g_on++] = 0xFA;
        if (v == 0xFF || v == 0xF2) {
            if (v == 0xFF) {
                g_oa[g_on] = 1;
                g_ob[g_on++] = 0xAA;
            }
            g_oa[g_on] = 1;
            g_ob[g_on++] = 0;
        }
        g_aux_cmd = 0;
    }
}

static void KeStallExecutionProcessor(ULONG u)
{
    g_stalls++;
    g_stall_us += u;
    if (g_locked || g_sync) g_locked_stall += u;
}
static void KeInitializeSpinLock(PKSPIN_LOCK s) { (void)s; }
static void KeAcquireSpinLock(PKSPIN_LOCK s, KIRQL *i) { (void)s; *i = 0; g_locked++; }
static void KeReleaseSpinLock(PKSPIN_LOCK s, KIRQL i) { (void)s; (void)i; g_locked--; }
static void KeInitializeDpc(PKDPC d, PKDEFERRED_ROUTINE f, PVOID c) { (void)d; (void)f; (void)c; }
static BOOLEAN KeInsertQueueDpc(PKDPC d, PVOID a, PVOID b) { (void)d; (void)a; (void)b; g_dpc_queues++; return FALSE; }
static ULONG HalGetInterruptVector(INTERFACE_TYPE t, ULONG b, ULONG l, ULONG v, KIRQL *i, KAFFINITY *a)
{
    (void)t; (void)b; (void)l; (void)v;
    *i = 0; *a = 0;
    return 0;
}
static NTSTATUS IoConnectInterrupt(PKINTERRUPT *o, PKSERVICE_ROUTINE s, PVOID c, PKSPIN_LOCK k, ULONG v,
                                   KIRQL i, KIRQL si, KINTERRUPT_MODE m, BOOLEAN sh, KAFFINITY a, BOOLEAN fs)
{
    (void)o; (void)s; (void)c; (void)k; (void)v; (void)i; (void)si; (void)m; (void)sh; (void)a; (void)fs;
    return 0;                           /* no interrupt: the pad is polled */
}
static BOOLEAN KeSynchronizeExecution(PKINTERRUPT i, PKSYNCHRONIZE_ROUTINE s, PVOID c)
{
    BOOLEAN result;
    g_last_sync = i;
    g_sync++;
    result = s(c);
    g_sync--;
    return result;
}
static BOOLEAN NtI8042prtActive(void) { return FALSE; }

/* ---- the OS services ntps2.c calls ---- */
static int g_mouse_calls;
static USB_MOUSE_EVENT g_last_mouse;

void  UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void  UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int   UsbMemCmp(const void *a, const void *b, ULONG n) { return memcmp(a, b, n); }
ULONG OsGetConfig(const char *n, ULONG d) { (void)n; return d; }
volatile ULONG RdcSetSerial;
static int g_noscroll;
ULONG RdcGetConfig(const char *n, ULONG d)
{
    if (g_byd && !strcmp(n, "Ps2Byd")) return 1;
    if (g_noscroll && !strcmp(n, "StickMiddleScroll")) return 0;
    return g_stick && !strcmp(n, "StickSensitivity") ? 0x55 : d;
}
ULONG OsTimeMs(void) { return g_sleeps + g_stall_us / 10000; }
void  OsStallUs(ULONG u) { (void)u; }
void  OsSleepMs(ULONG m)
{
    g_sleeps += m;
    if (g_locked || g_sync) g_locked_sleeps += m;
}
void UsbLog(ULONG l, const char *f, ...)
{
    va_list ap;
    unsigned space = sizeof(g_start_log) - g_start_log_used;
    int n;

    (void)l;
    if (!g_starting || !space) return;
    va_start(ap, f);
    n = _vsnprintf(g_start_log + g_start_log_used, space, f, ap);
    va_end(ap);
    g_start_log[sizeof(g_start_log) - 1] = 0;
    g_start_log_used += n < 0 || (unsigned)n >= space ? space : (unsigned)n;
}
static USB_KEY_EVENT g_keys[8];
static ULONG g_key_count, g_key_max = 2;
void OsKbdInput(const USB_KEY_EVENT *e, ULONG c)
{
    while (c-- != 0 && g_key_count < g_key_max) g_keys[g_key_count++] = *e++;
}
void  OsMouseInput(const USB_MOUSE_EVENT *e) { g_last_mouse = *e; g_mouse_calls++; }

/* ---- the PS/2 pad engine and the SMBus takeover, not exercised here ---- */
int Ps2PadDetect(PS2PAD *p, const PS2PAD_IO *io, PTP_OUT out, void *ctx)
{
    (void)io; (void)out; (void)ctx;
    if (g_status_debt_case) {
        p->Probe.reply_missing = 1;
        p->Probe.status = WH_PENDING;
        p->Probe.route_uncertain = 1;
        g_status_issued_at = g_sleeps;
        g_status_issued_stall = g_stall_us;
        if (g_status_debt_case == 1) {
            if (g_status_startup) g_status_tail_stall = g_stall_us + 75000;
            else g_status_tail_at = g_sleeps + 75;
        }
    }
    return PS2PAD_NONE;
}
UCHAR Ps2PadGate(PS2PAD *p, ULONG port) { (void)p; (void)port; return PS2_GATE_OPEN; }
UCHAR Ps2BareStart(PS2PAD *p, const PS2PAD_IO *io) { (void)p; (void)io; return PS2_BARE_NO_RESET; }
void Ps2PadStarted(PS2PAD *p, const PS2PAD_IO *io) { (void)io; g_pad_stick = p->Stick; }
BOOLEAN Ps2StickSetup(PS2PAD *p, const PS2PAD_IO *io, const TP_SETTINGS *s, TP_INFO *guest)
{ (void)p; (void)io; (void)s; guest->Variant = 0; return (BOOLEAN)!g_stick_guest_lost; }
int Ps2PadChooseCompanion(const PS2PAD *p, ULONG port, UCHAR *route)
{
    return wh_ps2_choose_companion(port, p->Proto, p->CompanionAddress, 0, route);
}
void Ps2PadInputLost(PS2PAD *p, ULONG count)
{
    p->Count = 0;
    p->ElanHeadPending = 0;
    p->WireErrors += count;
}
void Ps2PadByteAt(PS2PAD *p, UCHAR b, ULONG now) { (void)p; (void)b; (void)now; }
void Ps2PadTickAt(PS2PAD *p, ULONG now) { (void)p; (void)now; }
void Ps2PadService(PS2PAD *p) { (void)p; }
void Ps2PadStop(PS2PAD *p) { (void)p; }
BOOLEAN Ps2PadBusy(const PS2PAD *p) { (void)p; return FALSE; }
BOOLEAN Ps2PadEvent(UCHAR *prev, UCHAR b, LONG dx, LONG dy, SHORT w, SHORT pan, USB_MOUSE_EVENT *e)
{
    (void)prev; (void)b; (void)dx; (void)dy; (void)w; (void)pan; (void)e;
    return FALSE;
}
void SmbusSetPs2GiveBack(SMB_PS2_GIVE_BACK f) { (void)f; }
BOOLEAN SmbusTouchpadTakeOver(const SMB_PS2_IO *io) { (void)io; return FALSE; }

wh_s32 wh_diag(const PS2PAD *pad, wh_u16 event_id, wh_diag_sink publish, void *host)
{
    return publish(host, event_id, pad->Probe.status, 0);
}
int UsbFormat(char *buffer, int size, const char *format, ...)
{
    (void)format;
    if (size > 0) buffer[0] = 0;
    return 0;
}

#define PS2_NT_CLOCK_TEST 5000
#include "ntps2.c"

/* feed a standard 3 byte mouse packet through the ring and DPC */
static void Feed(ULONG dx, ULONG dy)
{
    RingPut((USHORT)(0x08 | 0x100));
    RingPut((USHORT)(dx | 0x100));
    RingPut((USHORT)(dy | 0x100));
    Ps2Dpc(NULL, NULL, NULL, NULL);
}

/* feed a standard 3 byte mouse packet through the poll timer: the bytes are
   queued in the i8042 output buffer, NtPs2Poll reads them and queues the DPC
   (the stub does not run it, so it is called directly) */
static void PollFeed(ULONG dx, ULONG dy)
{
    g_ob[g_on] = 0x08; g_oa[g_on] = 1; g_on++;
    g_ob[g_on] = (UCHAR)dx; g_oa[g_on] = 1; g_on++;
    g_ob[g_on] = (UCHAR)dy; g_oa[g_on] = 1; g_on++;
    NtPs2Poll();
    Ps2Dpc(NULL, NULL, NULL, NULL);
}

static int fails;
static void chk(int c, const char *what)
{
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}

static BOOLEAN g_take;

static BOOLEAN FakeLiveTake(const SMB_PS2_IO *io)
{
    chk(Ps.Rearming && io == NtPs2PadIo() && !g_locked && !g_sync,
        "live takeover: callback runs with AUX held and reply waits unlocked");
    QueueByte(FALSE, 0x1E);
    Ps2Dpc(NULL, NULL, NULL, NULL);
    return g_take;
}

static void LivePad(void)
{
    int before;

    memset(&Ps, 0, sizeof(Ps));
    Ps.Aux = Ps.Present = Ps.Polling = TRUE;
    Ps.Pad.Out = RelativeOut;
    g_live_mouse = 1;
    g_late_byte = 0;
    g_key_count = 0;
    g_take = TRUE;
    before = g_mouse_calls;
    g_ob[0] = 0x09; g_ob[1] = 0xFA; g_ob[2] = 2;
    memset(g_oa, 1, 3);
    g_on = 3;
    chk(NtPs2HandOver(FakeLiveTake) && Ps.AuxSmbus && !Ps.Rearming,
        "live takeover: ownership changes after the callback");
    chk(g_mouse_calls == before + 2 && g_last_mouse.ButtonFlags == UMOU_LEFT_UP,
        "live takeover: deliver pending PS/2 packet and release its held button");
    chk(g_key_count == 1 && g_keys[0].MakeCode == 0x1E,
        "live takeover: a keyboard event is delivered during the callback");
    PollFeed(4, 5);
    chk(g_mouse_calls == before + 2, "live takeover: only SMBus reports after success");
    chk(NtPs2SmbusGiveBack() && Ps.Aux && !Ps.AuxSmbus,
        "live give-back: reset and restore the live PS/2 pad");
    PollFeed(3, 4);
    chk(g_mouse_calls == before + 3 && g_last_mouse.X == 3,
        "live give-back: PS/2 reports resume");
    g_take = FALSE;
    chk(!NtPs2HandOver(FakeLiveTake) && Ps.Aux && !Ps.AuxSmbus,
        "live takeover: a failed SMBus probe resets and restores PS/2");
    PollFeed(7, 8);
    chk(g_mouse_calls == before + 4 && g_last_mouse.X == 7,
        "live takeover: pointer reports continue after refusal");
}

static void TestStartupLog(void)
{
    char first[sizeof(g_start_log)];
    int pass, before;

    g_aux_test_writes = 0;
    g_on = g_live_mouse = g_aux_cmd = g_ack_at = g_data_at = g_resend_at = 0;
    g_starting = 1;
    for (pass = 0; pass < 2; ++pass) {
        /* A translated Shift break can look like BAT, and an unrelated byte can precede A9h. */
        g_bat_reply = pass ? 0x1E : 0xAA;
        g_aux_test_reply = pass ? 0x30 : 0;
        g_start_log_used = 0;
        NtPs2Init();
        chk(Ps.Kbd && Ps.Polling && strstr(g_start_log, "ps2: controller keyboard yes, mouse no"),
            "startup log: keyboard initialization and polling still work");
        chk(g_start_log_used < sizeof(g_start_log) && !strstr(g_start_log, "self test"),
            "startup log: no result from the ambiguous keyboard BAT reply");
        chk(!strstr(g_start_log, "aux test"), "startup log: no result from the ambiguous A9h reply");
        if (!pass) memcpy(first, g_start_log, sizeof(first));
        else chk(!strcmp(first, g_start_log), "startup log: ambiguous replies do not change the log");
    }
    g_live_mouse = 1;
    g_start_log_used = 0;
    NtPs2Init();
    chk(Ps.Present && Ps.Kbd && Ps.Aux && Ps.Polling && !g_aux_off &&
        strstr(g_start_log, "ps2: controller keyboard yes, mouse yes (id 0)"),
        "startup AUX: a working mouse is initialized and polled");
    before = g_mouse_calls;
    PollFeed(1, 2);
    chk(g_mouse_calls == before + 1 && g_last_mouse.X == 1 && g_last_mouse.Y == -2,
        "startup AUX: motion reaches the input path");
    for (pass = 1; pass <= 2; pass++) {
        g_status_startup = 1;
        g_status_debt_case = pass;
        g_status_resets = g_status_tail_read = g_status_early_reset = g_status_enabled = 0;
        g_start_log_used = 0;
        NtPs2Init();
        chk(Ps.Present && Ps.Aux && !Ps.Native && !g_aux_off &&
            !(Ps.Ccb & CCB_AUX_OFF) && g_status_resets == 2 && g_status_enabled == 1 &&
            !g_status_early_reset && g_status_tail_read == (pass == 1) &&
            !Ps.Pad.Probe.reply_missing,
            "startup AUX: settle late or missing ELAN status before verified relative setup");
        before = g_mouse_calls;
        PollFeed(3, 4);
        chk(g_mouse_calls == before + 1 && g_last_mouse.X == 3 && g_last_mouse.Y == -4,
            "startup AUX: relative motion survives short optional metadata");
    }
    g_status_debt_case = g_status_startup = 0;
    chk(!g_aux_test_writes, "startup AUX: no A9h command is written");
    g_starting = 0;
    g_live_mouse = 0;
}

static void LostStickTests(void)
{
    /* cut write, its end with the write repeated, the read-ID, the module's
       reset; then the adapter's */
    static const UCHAR lost[] = { 0xE1, 0xE2, 0x81, 0x4A, 0x4A, 0x55, 0xE2, 0x81, 0x4A, 0x55, 0xE1, 0xFF, 0xFF, 0xF3 };
    PS2 saved = Ps;
    unsigned i;

    memset(&Ps, 0, sizeof(Ps));
    g_on = 0;
    g_stick = 1;
    chk(SetupRelative() && Ps.StickAlone, "lost stick: the pointer still works after its own reset");
    for (i = 0; i < g_stick_sent && g_stick_log[i] != 0xE1; i++) {
    }
    chk(g_stick_resets == 2 && i + sizeof(lost) < g_stick_sent && !memcmp(g_stick_log + i, lost, sizeof(lost)),
        "lost stick: no command before a reset that was answered");
    Ps.Pad.Stick = 1;
    g_stick_dead = 0;
    chk(PadStart() && g_pad_stick == 1, "lost stick: the guest behind a pad is enabled");
    Ps.Pad.Stick = 1;
    g_stick_guest_lost = 1;
    chk(PadStart() && g_pad_stick == 0, "lost stick: a guest given up is not enabled, the pad starts");
    g_stick = g_stick_guest_lost = g_on = 0;
    Ps = saved;
}

/* Ps2Byd reaches the pad selection; unset, no family is named. */
static void BydSettingTests(void)
{
    PS2 saved = Ps;

    memset(&Ps, 0, sizeof(Ps));
    g_on = 0;
    g_byd = 1;
    MouseSetup();
    chk(Ps.Pad.Select == PS2PAD_BYD, "byd: the setting names the family");
    g_byd = g_on = 0;
    MouseSetup();
    chk(Ps.Pad.Select == 0, "byd: unset, no family is named");
    g_on = 0;
    Ps = saved;
}

/* One LED (typematic: 1) command while the user types.  first and second are
   what the output buffer gets for the two command bytes; keys are the codes
   that must reach the class driver, in order, with their flags. */
static void TypedDuringCommand(const char *what, int typematic,
                               const UCHAR *first, unsigned n1, const UCHAR *second, unsigned n2,
                               const USHORT (*keys)[2], unsigned nkeys)
{
    unsigned i;
    int ok, queued = g_dpc_queues;

    memset(&Ps, 0, sizeof(Ps));
    Ps.Present = Ps.Kbd = TRUE;
    g_on = 0;
    g_aux_cmd = 0;
    g_key_count = 0;
    g_key_max = 8;
    memset(g_kbd_after_len, 0, sizeof(g_kbd_after_len));
    memcpy(g_kbd_after[0], first, n1);
    g_kbd_after_len[0] = n1;
    memcpy(g_kbd_after[1], second, n2);
    g_kbd_after_len[1] = n2;
    g_kbd_sent = 0;
    g_kbd_on = 1;
    if (typematic) NtPs2SetTypematic(500, 30);
    else NtPs2SetLeds(4);
    g_kbd_on = 0;
    Ps2Dpc(NULL, NULL, NULL, NULL);
    ok = g_kbd_sent == 2 && g_on == 0 && g_key_count == nkeys && g_dpc_queues > queued &&
         g_kbd_written[0] == (typematic ? 0xF3 : 0xED) && g_kbd_written[1] == (typematic ? Ps.Typematic : 4);
    for (i = 0; ok && i < nkeys; i++)
        ok = g_keys[i].MakeCode == keys[i][0] && g_keys[i].Flags == keys[i][1];
    chk(ok, what);
}

static void KeyboardCommandTests(void)
{
    static const UCHAR ack[] = {0xFA};
    static const UCHAR shift_up_ack[] = {0xAA, 0xFA};
    static const UCHAR ack_ctrl_up[] = {0xFA, 0x9D};
    static const UCHAR rctrl_up_ack[] = {0xE0, 0x9D, 0xFA};
    static const UCHAR split_e0[] = {0xFA, 0xE0};
    static const UCHAR rest_ack[] = {0x9D, 0xFA};
    static const UCHAR typed_ack[] = {0x2A, 0x1E, 0x9E, 0xAA, 0xFA};
    static const UCHAR fc_ack[] = {0xFC, 0xFA};
    static const USHORT shift_up[][2] = {{0x2A, UKEY_BREAK}};
    static const USHORT ctrl_up[][2] = {{0x1D, UKEY_BREAK}};
    static const USHORT rctrl_up[][2] = {{0x1D, UKEY_BREAK | UKEY_E0}};
    static const USHORT typed[][2] = {{0x2A, UKEY_MAKE}, {0x1E, UKEY_MAKE}, {0x1E, UKEY_BREAK},
                                      {0x2A, UKEY_BREAK}};
    static const USHORT code7c[][2] = {{0x7C, UKEY_BREAK}};

    TypedDuringCommand("keyboard command: Shift released before the ACK of EDh", 0,
                       shift_up_ack, 2, ack, 1, shift_up, 1);
    TypedDuringCommand("keyboard command: Ctrl released between the ACK and the light byte", 0,
                       ack_ctrl_up, 2, ack, 1, ctrl_up, 1);
    TypedDuringCommand("keyboard command: E0 release before the ACK", 0,
                       rctrl_up_ack, 3, ack, 1, rctrl_up, 1);
    TypedDuringCommand("keyboard command: E0 release split by the ACK", 0,
                       split_e0, 2, rest_ack, 2, rctrl_up, 1);
    TypedDuringCommand("keyboard command: keys typed during a typematic command keep their order", 1,
                       typed_ack, 5, ack, 1, typed, 4);
    TypedDuringCommand("keyboard command: FCh is a key code, not a reply", 0,
                       fc_ack, 2, ack, 1, code7c, 1);
    g_key_max = 2;
}

/* Record 0048: a changed StickMiddleScroll waits for the middle button. */
static void StickReloadTests(void)
{
    static UCHAR copy[sizeof(Ps)];

    memcpy(copy, &Ps, sizeof(Ps));
    Ps.Buttons = Ps.PadPrev = Ps.Pad.StickButtons = 0;
    Ps.Pad.StickMid = 0;
    Ps.Pad.StickNoScroll = 0;
    Ps.Scroll.Held = 1;
    g_noscroll = 1;
    RdcSetSerial += 2;
    StickSettingsAgain();
    chk(!Ps.Pad.StickNoScroll && NtPs2StickHeld(), "stick reload: a held middle button keeps its meaning");
    Ps.Scroll.Held = 0;
    StickSettingsAgain();
    chk(Ps.Pad.StickNoScroll && !NtPs2StickHeld(), "stick reload: then the new value is there");
    g_noscroll = 0;
    RdcSetSerial += 2;
    StickSettingsAgain();
    chk(!Ps.Pad.StickNoScroll, "stick reload: and back");
    memcpy(&Ps, copy, sizeof(Ps));
}

int main(void)
{
    /* the pad was handed to SMBus at init on a machine with no PS/2 keyboard:
       NtPs2Init cleared Present after the takeover, the mouse is not present,
       its interrupt never connected, and every aux byte is discarded */
    memset(&Ps, 0, sizeof(Ps));
    Ps.AuxSmbus = TRUE;

    Feed(1, 2);
    chk(g_mouse_calls == 0, "handed to SMBus: mouse bytes discarded");

    {
        int before = g_dpc_queues;
        Ps.Rearming = TRUE;
        RingPut(0x108);
        chk(!NtPs2SmbusGiveBack() && g_f4 == 0 && Ps.Rearming && g_dpc_queues == before + 1,
            "give-back: a pending re-arm still queues the input DPC");
        Ps.Rearming = Ps.AuxSmbus = FALSE;
        Ps.Aux = TRUE;
        Ps2Dpc(NULL, NULL, NULL, NULL);
        chk(Ps.Head == Ps.Tail && Ps.Mouse.rx.count == 1 && Ps.Mouse.rx.bytes[0] == 0x08,
            "give-back: the queued DPC delivers the pending packet byte");
        Ps.Mouse.rx.count = 0;
        Ps.Aux = FALSE;
        Ps.AuxSmbus = TRUE;
    }

    Ps.Ccb = CCB_AUX_OFF;
    g_aux_off = 1;
    g_reject = 1;
    Ps.KbdInt = (PKINTERRUPT)1;
    chk(IoSend(NULL, 0xF5) && Ps.AuxSmbus && g_aux_off && !Ps.Rearming &&
        g_last_sync == Ps.KbdInt, "SMBus resume: synchronized F5 preserves ownership and AUX state");
    g_f5_data = 1;
    chk(IoSend(NULL, 0xF5) && Ps.Head == (Ps.Tail + 3) % RING &&
        Ps.Ring[Ps.Tail] == 0x109 && Ps.Ring[(Ps.Tail + 1) % RING] == 0x111 &&
        Ps.Ring[(Ps.Tail + 2) % RING] == 0x122 && Ps.ReplyHead == Ps.ReplyTail,
        "SMBus resume: F5 drains duplicate replies and preserves all data in order");
    g_f5_data = 0;
    Ps2Dpc(NULL, NULL, NULL, NULL);
    chk(!NtPs2SmbusGiveBack() && g_f4 == 1 && g_aux_off &&
        g_last_sync == Ps.KbdInt && g_unlocked_f4 == 0 && g_unlocked_prefix == 0,
        "give-back: synchronized command, rejecting pad leaves AUX disabled");
    chk(Ps.AuxSmbus && !Ps.Aux && !Ps.Present,
        "give-back: rejection preserves SMBus ownership and input state");
    Ps.AuxInt = (PKINTERRUPT)2;
    g_last_sync = NULL;
    chk(!NtPs2SmbusGiveBack() && g_last_sync == Ps.AuxInt && g_unlocked_prefix == 0 && g_unlocked_f4 == 0,
        "give-back: AUX command uses IRQ 12 when both IRQs are connected");
    Ps.AuxReset = Ps.Present = Ps.Native = 1;
    g_rearm_reset = 1;
    g_last_sync = NULL;
    NtPs2Service();
    chk(g_last_sync == Ps.AuxInt && g_unlocked_prefix == 0 && g_unlocked_f4 == 0,
        "rearm: AUX command uses IRQ 12");
    chk(g_sleeps >= 2500 && g_locked_sleeps == 0,
        "rearm: the reset self-test wait runs outside interrupt synchronization");
    Ps.AuxInt = Ps.KbdInt = NULL;
    Ps.AuxReset = Ps.Native = 1;
    g_sleeps = g_locked_sleeps = 0;
    NtPs2Service();
    chk(g_sleeps >= 2500 && g_locked_sleeps == 0,
        "rearm: the polled reset self-test wait runs outside the spin lock");
    Ps.KbdInt = (PKINTERRUPT)1;
    Ps.AuxInt = (PKINTERRUPT)2;
    g_rearm_reset = 0;
    g_status_debt_case = 1;
    Ps.AuxReset = Ps.Present = Ps.Native = 1;
    NtPs2Service();
    chk(g_status_tail_read == 1 && !g_status_early_reset && g_status_enabled == 1 &&
        Ps.Aux && !Ps.Pad.Probe.reply_missing,
        "rearm: late ELAN status tail precedes reset and relative enable");
    g_status_debt_case = 0;
    g_status_tail_at = 0;
    Ps.Aux = 0;
    Ps.Kbd = 1;
    g_last_sync = NULL;
    KbdCommand(0xED, 0);
    chk(g_last_sync == Ps.KbdInt, "keyboard command uses IRQ 1 when both IRQs are connected");
    Ps.Kbd = Ps.Present = 0;
    g_stalls = g_stall_us = 0;

    g_ibf_busy = 1;
    {
        int before = g_f4;
        chk(!NtPs2SmbusGiveBack() && g_f4 == before && g_stall_us == 1000,
            "give-back: stuck IBF stops the command after 1 ms");
    }
    g_ibf_busy = 0;
    g_stalls = g_stall_us = 0;
    g_silent = 1;
    {
        int before = g_f4;
        g_locked_stall = 0;
        chk(!NtPs2SmbusGiveBack() && g_f4 == before + 1 && g_stalls == 1000 && g_stall_us == 10000,
            "give-back: a silent pad gets one command and a bounded ACK wait");
        chk(g_locked_stall == 0, "give-back: IRQ synchronized reply and drain polls release the lock between waits");
    }
    chk(Ps.AuxSmbus && g_aux_off, "give-back: a silent pad leaves ownership and AUX state intact");
    g_silent = g_reject = 0;
    g_stall_us += 20000;
    chk(NtPs2SmbusGiveBack() && !Ps.DropAuxAck,
        "give-back: a lost reply cannot consume the next command's ACK");
    Ps.AuxSmbus = TRUE;
    Ps.Aux = Ps.Present = FALSE;
    Ps.Ccb |= CCB_AUX_OFF;
    g_aux_off = 1;
    Ps.KbdInt = Ps.AuxInt = NULL;
    {
        ULONG before = g_stall_us;
        int sent = g_f4;
        g_resend_then_silent = 1;
        g_locked_stall = 0;
        chk(!NtPs2SmbusGiveBack() && g_f4 == sent + 2 && g_stall_us - before <= 10000,
            "give-back: a slow RESEND and silent retry share the reply budget");
        chk(g_locked_stall == 0, "give-back: reply and drain waits also run outside the fallback lock");
        QueueByte(TRUE, 0xFA);
        g_silent = 0;
    }
    g_reject = 0;
    g_ack_delay = 9000;
    chk(!NtPs2SmbusGiveBack() && g_ack_at == 0 && g_on == 0,
        "give-back: an ACK arriving after timeout is drained");
    g_f5_ack_delay = 13500;
    chk(!IoSend(NULL, 0xF5) && Ps.DropAuxAck == 1,
        "give-back: timed-out F5 still owes an ACK");
    g_f5_ack_delay = 0;
    g_silent = 1;
    chk(!NtPs2SmbusGiveBack() && Ps.AuxSmbus && !g_ack_at && Ps.DropAuxAck == 1,
        "give-back: F5 ACK after F4 was sent does not complete the silent F4");
    QueueByte(TRUE, 0xFA);
    g_silent = 0;
    g_ack_delay = 11000;
    chk(!NtPs2SmbusGiveBack() && g_ack_at != 0 && Ps.DropAuxAck,
        "give-back: ACK beyond the drain window is marked for discard");
    g_silent = 1;
    chk(!NtPs2SmbusGiveBack() && g_ack_at == 0 && Ps.DropAuxAck == 1,
        "give-back: an old ACK in the next drain does not acknowledge the new command");
    g_silent = 0;
    g_ack_at = g_stall_us + 1000;
    g_stall_us += 1000;
    Ps.Present = Ps.Polling = TRUE;
    Ps.Head = Ps.Tail = 0;
    NtPs2Poll();
    chk(Ps.Head == Ps.Tail && g_ack_at == 0 && !Ps.DropAuxAck,
        "give-back: next poll discards the late ACK without queuing mouse data");
    g_silent = 1;
    g_data_at = g_stall_us + 9000;
    chk(!NtPs2SmbusGiveBack() && !g_data_at && Ps.DropAuxAck == 1 &&
        Ps.Head != Ps.Tail && Ps.Ring[Ps.Tail] == 0x108,
        "give-back: late data remains queued and the timed-out command still owes an ACK");
    QueueByte(TRUE, 0xFA);
    NtPs2Poll();
    chk(!Ps.DropAuxAck && Ps.Head == (Ps.Tail + 1) % RING,
        "give-back: the late ACK after unsolicited data is discarded");
    Ps2Dpc(NULL, NULL, NULL, NULL);
    g_silent = 0;
    g_ack_delay = 6000;
    chk(NtPs2SmbusGiveBack() && g_ack_at == 0, "give-back: accepts an ACK after 6 ms");
    Ps.AuxSmbus = TRUE;
    g_ack_delay = 0;
    g_resend = 1;
    {
        int before = g_f4;
        chk(NtPs2SmbusGiveBack() && g_f4 == before + 2,
            "give-back: retries RESEND and accepts the next ACK");
    }
    Ps.AuxSmbus = TRUE;
    Ps.Aux = Ps.Present = FALSE;
    Ps.Ccb |= CCB_AUX_OFF;
    g_aux_off = 1;
    g_ack_delay = 0;
    g_late_byte = 1;
    chk(NtPs2SmbusGiveBack() && !g_aux_off && !(Ps.Ccb & CCB_AUX_OFF) &&
        g_unlocked_f4 == 0 && g_unlocked_prefix == 0,
        "give-back: poll lock protects the reporting command and reply queue after a stray AUX byte");
    chk(!Ps.AuxSmbus && Ps.Aux, "give-back: the pad is a PS/2 mouse again");
    chk(Ps.Present, "give-back: the controller is present again without a keyboard");
    chk(Ps.Polling, "give-back: the poll timer serves the pad");

    Ps.Head = Ps.Tail = 0;
    PollFeed(1, 2);
    chk(g_mouse_calls == 1, "give-back: mouse bytes reach the input path");
    chk(g_last_mouse.X == 1 && g_last_mouse.Y == -2, "give-back: motion delivered");

    PollFeed(0xFA, 2);
    chk(g_mouse_calls == 2 && g_last_mouse.X == 0xFA,
        "give-back: FA is packet data when no command reply is outstanding");

    SyncController(TRUE, SyncRearmState, &Ps);
    RingPut(0x108);
    QueueByte(FALSE, 0x1E);
    RingPut(0x103);
    QueueByte(FALSE, 0x9E);
    RingPut(0x104);
    Ps2Dpc(NULL, NULL, NULL, NULL);
    chk(Ps.Head == Ps.Tail && g_mouse_calls == 2,
        "rearm: queued DPC defers AUX data until the worker releases it");
    chk(g_key_count == 2 && g_keys[0].MakeCode == 0x1E && g_keys[0].Flags == UKEY_MAKE &&
        g_keys[1].MakeCode == 0x1E && g_keys[1].Flags == UKEY_BREAK,
        "rearm: keyboard make and break pass held AUX bytes");
    QueueByte(TRUE, 0xFA);
    QueueByte(TRUE, 0x08);
    QueueByte(TRUE, 5);
    QueueByte(TRUE, 6);
    Ps2Dpc(NULL, NULL, NULL, NULL);
    chk(ReadRearmReply(1) == 0xFA, "rearm: the final ACK remains available after a DPC");
    SyncController(TRUE, SyncRearmState, NULL);
    Ps2Dpc(NULL, NULL, NULL, NULL);
    chk(g_mouse_calls == 4 && g_last_mouse.X == 5 && g_last_mouse.Y == -6,
        "rearm: packets behind the final ACK reach the input path");

    {
        int before = g_mouse_calls;
        ULONG i, resyncs = Ps.Mouse.rx.errors;

        SyncAuxState(SyncRearmState, &Ps);
        for (i = 0; i < RING + 2; i++) {
            RingPut((USHORT)(0x100 | (i % 3 == 0 ? 0x08 : 1)));
            Ps2Dpc(NULL, NULL, NULL, NULL);
        }
        QueueByte(TRUE, 0xFA);
        chk(ReadRearmReply(1) == 0xFA, "rearm overflow: command reply survives deferred data loss");
        SyncAuxState(SyncRearmState, NULL);
        Ps2Dpc(NULL, NULL, NULL, NULL);
        chk(g_mouse_calls == before && Ps.Mouse.rx.errors == resyncs + 1 &&
            Ps.HeldAuxCount == 0 && Ps.Mouse.rx.count == 0,
            "rearm overflow: discard the damaged stream and reset packet framing");
        PollFeed(7, 8);
        chk(g_mouse_calls == before + 1 && g_last_mouse.X == 7 && g_last_mouse.Y == -8,
            "rearm overflow: the next complete packet is delivered");
    }

    {
        int before = g_f4;
        chk(NtPs2SmbusGiveBack() && g_f4 == before, "give-back: already owned by PS/2 succeeds without a command");
    }
    {
        int before = g_mouse_calls;

        RingPut(0x108);
        g_sleeps += 41;
        RingPut(0x101);
        RingPut(0x102);
        Ps2Dpc(NULL, NULL, NULL, NULL);
        chk(g_mouse_calls == before, "arrival gap expires a partial packet within a single DPC");

        RingPut(0x108);
        Ps2Dpc(NULL, NULL, NULL, NULL);
        RingPut(0x103);
        RingPut(0x104);
        g_sleeps += 41;
        Ps2Dpc(NULL, NULL, NULL, NULL);
        chk(g_mouse_calls == before + 1 && g_last_mouse.X == 3 && g_last_mouse.Y == -4,
            "delivery gap does not break a packet whose bytes arrived together");
    }
    {
        ULONG errors = Ps.Pad.WireErrors;
        unsigned i;

        Ps.Native = 1;
        Ps.Pad.Count = 3;
        Ps.Pad.ElanHeadPending = 1;
        for (i = 0; i < RING; i++) RingPutAt(0x01, 100);
        Ps2Dpc(NULL, NULL, NULL, NULL);
        chk(Ps.Pad.Count == 3 && Ps.Pad.ElanHeadPending && Ps.Pad.WireErrors == errors,
            "keyboard overflow leaves native AUX packet and v3 head intact");

        for (i = 0; i < RING - 1; i++) RingPutAt(0x01, 100);
        RingPutAt(0x18C, 100);
        RingPutAt(0x106, 100);
        Ps2Dpc(NULL, NULL, NULL, NULL);
        RingPutAt(0x178, 100);
        Ps2Dpc(NULL, NULL, NULL, NULL);
        chk(!Ps.Pad.Count && !Ps.Pad.ElanHeadPending && Ps.Pad.WireErrors == errors + 2,
            "AUX ring overflow invalidates framing and v3 head at the drop boundary");
        Ps.Native = 0;
    }
    {
        ULONG at = Ps2NtWireMs();
        unsigned i;

        for (i = 0; i < RING - 1; i++) RingPutAt(0x01, 0);
        RingPutAt(0x108, at);
        g_sleeps += 500;
        Ps2Dpc(NULL, NULL, NULL, NULL);
        RingPutAt(0x1AA, at + 1);
        RingPutAt(0x100, at + 2);
        RingPutAt(0x108, at + 45);
        Ps2Dpc(NULL, NULL, NULL, NULL);
        chk(!Ps.AuxReset && Ps.Mouse.rx.count == 1,
            "D-PS-45 delayed overflow must not turn AA 00 into BAT");
    }
    chk(Ps2ProbeTimeMs() == Ps2NtWireMs(), "stick clock: the wait for the stick behind a pad starts and ends on one clock");
    LivePad();
    TestStartupLog();
    LostStickTests();
    BydSettingTests();
    KeyboardCommandTests();
    StickReloadTests();
    printf("RESULT tps2give %s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}

/* vmwhost.c: the look for the VMware Tools mouse driver, tvmwtools.c */
void VmwHostStart(void) {}
