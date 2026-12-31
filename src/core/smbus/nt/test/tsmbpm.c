/*
 * tsmbpm.c - host test of the SMBus suspend and resume entries (record 0002,
 * section 5) against a fake Intel i801 SMBus host and a scripted Elan pad: a
 * pad kept across a suspend, a suspend between a transfer start and its
 * collection (the transfer finishes, and one that is stuck times out, with the
 * semaphore given back), and a pad that no longer answers going back to PS/2.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "smbtp.h"
#include "usbinput.h"
#include "ptp.h"
#include "acpi.h"

#define RDC_NT_STATUS
#include "smbtp.c"
#undef RDC_NT_STATUS
#include "../../../status/test/livestub.h"

ULONG NtStatusConsoleEpoch(ULONG *Session)
{
    if (Session) *Session = 0;
    return 1;
}

#include "smbus.c"

/* The registry mark of rdcf03.c: no interrupted TrackPoint in this fixture. */
BOOLEAN RdcF03Quiet(void) { return FALSE; }
BOOLEAN RdcF03Arm(void) { return TRUE; }
void RdcF03Finish(BOOLEAN Interrupted) { (void)Interrupted; }

#define HBASE        0x1000

/* ------------------------------------------------------------------ */
/* fake i801 host                                                       */
/* ------------------------------------------------------------------ */
static UCHAR g_io[16];
ULONG UsbPollWantMs;

static UCHAR g_busy;                    /* a transfer is in flight */
static UCHAR g_op;                      /* X_BYTE / X_BYTE_DATA / X_BLOCK */
static UCHAR g_blk[32];
static UCHAR g_blklen, g_blkpos;
static int g_bad_length, g_bad_steps, g_kills, g_final_stuck;
static UCHAR g_defer;                   /* START runs on the first status read, which shows the old status */
static UCHAR g_stuck;                   /* never finish: the transfer times out */
static UCHAR g_pad_dead;                /* the 0xA7 hello no longer answers */
static ULONG g_now, g_ps2_f5_at;
static int g_ps2_f5, g_syn_transfers, g_syn_prepared, g_f5_failure, g_reporting;
static int g_syn_model;
static UCHAR g_rmi_version = 1;
static int g_version_reads, g_capture_log, g_log_overflow;
static char g_log[512];
static size_t g_log_used;
static USHORT g_syn_address[8];
static UCHAR g_syn_count[8], g_written[32];
static int g_fch_pad;
static UCHAR g_fch_regs[8], g_fch_block[5], g_fch_index, g_fch_length;
static int g_fch_transfer, g_fch_sem_releases, g_fch_sem_reacquires, g_fch_inaccessible;
static int g_pci_id_reads, g_pm_reads;
static int g_fch;                       /* 1: an AMD FCH host is present */
static UCHAR g_pm[0x30];                /* the FCH power management registers */
static ULONG g_bar = HBASE | 1;
static ULONG g_pci_cmd, g_pmcsr, g_hostcfg;
static int g_bar_stuck, g_bad_io;
static UCHAR g_pm_idx, g_imc_idx, g_fch_sem;
static int g_fch_io, g_fch_kills, g_fch_bad_release, g_fch_stuck_kill;
static int g_imc_take, g_imc_release, g_fch_busy;                  /* the 0CD6 index */

/* The pad replies are shared. The host controller registers are separate. */
static UCHAR ElanBlock(UCHAR command, UCHAR *data)
{
    switch (command) {
    case 0xA7:                          /* Elan hello */
        memset(data, g_pad_dead ? 0xFF : 0x55, 5);
        return 5;
    case 0xA3:                          /* product id / SMBus version */
        data[0] = 0x00; data[1] = 0x01;
        return 2;
    case 0xA1:                          /* firmware */
        data[0] = 0x00; data[1] = 0x00; data[2] = 0x01;
        return 3;
    case 0xA0:                          /* dimensions */
        data[0] = 0x11; data[1] = 0x22; data[2] = 0x33;
        return 3;
    default:
        return 0;
    }
}

static UCHAR FchIn(UCHAR off)
{
    switch (off) {
    case I_HSTSTS:
        if (g_fch_transfer && g_fch_pad && !g_fch_stuck_kill) {
            g_fch_transfer = g_fch_busy = 0;
            if ((g_fch_regs[I_HSTCNT] & 0x1C) == X_BLOCK && (g_fch_regs[I_HSTADD] & 1))
                g_fch_length = ElanBlock(g_fch_regs[I_HSTCMD], g_fch_block);
        }
        return g_fch_busy ? ST_HOST_BUSY : 0;
    case I_HSTCNT:
        g_fch_index = 0;
        return g_fch_regs[off];
    case I_HSTDAT0:
        return g_fch_length;
    case I_BLKDAT:
        return g_fch_index < g_fch_length ? g_fch_block[g_fch_index++] : 0;
    case P_SLVCNT:
        return g_fch_sem;
    default:
        return g_fch_regs[off];
    }
}

static void FchOut(UCHAR off, UCHAR value)
{
    if (off == P_SLVCNT) {
        if (value & 0x20) {
            if (g_fch_busy) g_fch_bad_release++;
            if (g_fch_sem) g_fch_sem_releases++;
            g_fch_sem = 0;
        } else {
            if (g_fch_sem) g_fch_sem_reacquires++;
            g_fch_sem = (UCHAR)(value & 0x10);
        }
        return;
    }
    if (off == I_HSTSTS || off == I_BLKDAT) return;
    if (off == I_HSTCNT && (value & CNT_START)) g_fch_transfer = g_fch_busy = 1;
    if (off == I_HSTCNT && (value & CNT_KILL)) {
        g_fch_kills++;
        if (!g_fch_stuck_kill) g_fch_transfer = g_fch_busy = 0;
    }
    g_fch_regs[off] = value;
}

static void i801_block(void)
{
    g_blkpos = 0;
    if (g_syn_model && (g_io[I_HSTADD] >> 1) == RMI_ADDR && g_io[I_HSTCMD] < 8) {
        UCHAR code = g_io[I_HSTCMD];
        static const UCHAR f01[] = {0x10, 0x28, 0x30, 0x40, 1, 0x01};
        static const UCHAR f11[] = {0x50, 0x58, 0x60, 0x70, 1, 0x11};
        g_blklen = g_syn_count[code];
        memset(g_blk, 0, sizeof(g_blk));
        switch (g_syn_address[code]) {
        case 0xE9: memcpy(g_blk, f01, sizeof(f01)); break;
        case 0xE3: memcpy(g_blk, f11, sizeof(f11)); break;
        case 0x51: g_blk[0] = 0x10; break;    /* F11 absolute data */
        case 0x66: g_blk[1] = g_blk[3] = 0x04; break;
        }
        return;
    }
    g_blklen = ElanBlock(g_io[I_HSTCMD], g_blk);
}

static UCHAR i801_in(UCHAR off)
{
    switch (off) {
    case I_HSTSTS: {
        UCHAR ret, stale = 0;
        int defer = 0;
        if (g_busy && g_final_stuck) {
            g_blklen = 1;
        } else if (g_busy && g_bad_length) {
            g_blklen = 0;
            g_io[I_HSTSTS] |= ST_BYTE_DONE;
            /* Let the old draining loop finish so the regression fails promptly. */
            if (++g_bad_steps > 2000) g_io[I_HSTSTS] &= (UCHAR)~ST_HOST_BUSY;
        } else if (g_busy && !g_stuck) {                       /* finish the transfer */
            stale = g_io[I_HSTSTS];
            defer = g_defer;
            g_io[I_HSTSTS] = (g_io[I_HSTSTS] & ~ST_HOST_BUSY) | ST_INTR | ST_BYTE_DONE;
            g_busy = 0;
            if (g_op == X_BLOCK && (g_io[I_HSTADD] & 1)) i801_block();
            else if (g_op == X_BYTE_DATA) {
                g_blklen = 0;
                if (g_syn_model && (g_io[I_HSTADD] >> 1) == RMI_ADDR && g_io[I_HSTCMD] == 0xFD) {
                    g_blklen = g_rmi_version;
                    g_version_reads++;
                }
            }
        }
        ret = defer ? stale : g_io[I_HSTSTS];
        if (!(ret & (ST_INUSE | ST_HOST_BUSY))) g_io[I_HSTSTS] |= ST_INUSE;
        return ret;
    }
    case I_HSTDAT0:
        return g_blklen;                                /* block length */
    case I_HSTCNT:                                      /* block index reset */
        g_blkpos = 0;
        return 0;
    case I_BLKDAT:
        if (g_blkpos < g_blklen) return g_blk[g_blkpos++];
        return 0;
    default:
        return g_io[off];
    }
}

static void i801_out(UCHAR off, UCHAR v)
{
    switch (off) {
    case I_BLKDAT:
        if (g_blkpos < sizeof(g_written)) g_written[g_blkpos++] = v;
        return;
    case I_HSTSTS:                                      /* W1C */
        g_io[I_HSTSTS] &= (UCHAR)~v;
        return;
    case I_HSTCNT:
        if (v & CNT_START) {
            if ((g_io[I_HSTADD] >> 1) == 0x2C && !g_syn_transfers++) {
                g_syn_prepared = g_ps2_f5 == 1 && g_now - g_ps2_f5_at >= 30;
            }
            g_op = (UCHAR)(v & ~CNT_START);
            if (g_syn_model && g_op == X_BLOCK && g_io[I_HSTADD] == (RMI_ADDR << 1) &&
                g_io[I_HSTCMD] >= 0x80 && g_io[I_HSTCMD] < 0x88) {
                UCHAR code = (UCHAR)(g_io[I_HSTCMD] - 0x80);
                g_syn_address[code] = GET16(g_written);
                g_syn_count[code] = g_written[2];
            }
            g_busy = 1;
            g_io[I_HSTSTS] |= ST_HOST_BUSY;
            if (g_final_stuck) g_io[I_HSTSTS] |= ST_BYTE_DONE;
        } else if (v & CNT_KILL) {
            g_kills++;
            g_busy = 0;
            g_io[I_HSTSTS] &= (UCHAR)~ST_HOST_BUSY;
        }
        g_io[I_HSTCNT] = v;
        return;
    default:
        g_io[off] = v;
        return;
    }
}

/* ------------------------------------------------------------------ */
/* OS fakes                                                             */
/* ------------------------------------------------------------------ */
void  UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void  UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int   UsbMemCmp(const void *a, const void *b, ULONG n) { return memcmp(a, b, n); }
void *OsAlloc(ULONG n) { void *p = malloc(n ? n : 1); if (p) memset(p, 0, n ? n : 1); return p; }
void  OsFree(void *p) { free(p); }
void  OsStallUs(ULONG u) { g_now += (u + 999) / 1000; }
void  OsSleepMs(ULONG m) { g_now += m; }
ULONG OsTimeMs(void) { return g_now; }
ULONG OsGetConfig(const char *n, ULONG d)
{
    if (strcmp(n, "Smbus") == 0) return 2;              /* try every pad */
    return d;
}
ULONG OsPciRead(UCHAR b, UCHAR d, UCHAR f, ULONG o, int s)
{
    (void)b; (void)s;
    if (d == 0 && f == 0) {
        if (o == 0) { g_pci_id_reads++; return 0x1C228086UL; }                /* i801 id */
        if (o == 4) return g_pci_cmd;
        if (o == 6) return 0x10;
        if (o == 0x20) return g_bar;
        if (o == 0x34) return 0x60;
        if (o == 0x40) return g_hostcfg;
        if (o == 0x60) return 1;
        if (o == 0x64) return g_pmcsr;
        return 0;
    }
    if (g_fch && d == 0x14 && f == 3) {
        if (o == 0) return 0x790E1022UL;
        if (o == 0x40) return 0x80;
    }
    if (g_fch && d == 0x14 && f == 0 && o == 8) return 0x48;
    if (g_fch && d == 0x14 && f == 3 && o == 8) return 0x40;    /* the FCH revision */
    return 0;
}
void OsPciWrite(UCHAR b, UCHAR d, UCHAR f, ULONG o, ULONG v, int s)
{
    (void)b; (void)s;
    if (d == 0 && f == 0) {
        if (o == 4) g_pci_cmd = v;
        if (o == 0x20 && !g_bar_stuck) g_bar = v;
        if (o == 0x40) g_hostcfg = v;
        if (o == 0x64) g_pmcsr = v;
    }
}
void *OsMapMmio(UCHAR bus, ULONG phys, ULONG len) { (void)bus; (void)phys; (void)len; return NULL; }
void OsUnmapMmio(void *va, ULONG len) { (void)va; (void)len; }
UCHAR OsIn8(ULONG p)
{
    if (p >= HBASE && p < HBASE + 16) {
        if (g_pmcsr || g_bar != (HBASE | 1) || !(g_pci_cmd & 1)) {
            g_bad_io++;
            return 0xFF;
        }
        return i801_in((UCHAR)(p - HBASE));
    }
    if (p == 0xCD7) { g_pm_reads++; return g_pm[g_pm_idx]; }
    if (p == 0x3F && g_imc_idx == 0x82) return 0xFA;
    if (g_fch && p != 0x3E && p != 0x3F && p != 0xCD6) g_fch_io++;
    if (p >= 0x0B00 && p <= 0x0B08)
        return g_fch_inaccessible ? 0xFF : FchIn((UCHAR)(p - 0x0B00));
    return 0;
}
USHORT OsIn16(ULONG p) { return OsIn8(p) | (USHORT)(OsIn8(p + 1) << 8); }
ULONG OsIn32(ULONG p) { return OsIn16(p) | ((ULONG)OsIn16(p + 2) << 16); }
void OsOut8(ULONG p, UCHAR v)
{
    if (p >= HBASE && p < HBASE + 16) {
        if (g_pmcsr || g_bar != (HBASE | 1) || !(g_pci_cmd & 1)) g_bad_io++;
        else i801_out((UCHAR)(p - HBASE), v);
        return;
    }
    if (p == 0xCD6) { g_pm_idx = v; return; }
    if (p == 0xCD7) { g_pm[g_pm_idx] = v; return; }
    if (p == 0x3E) g_imc_idx = v;
    if (p == 0x3F && g_imc_idx == 0x83) {
        if (v == 0xB4) g_imc_take++;
        if (v == 0xB5) g_imc_release++;
    }
    if (g_fch && p != 0x3E && p != 0x3F && p != 0xCD7) g_fch_io++;
    if (p >= 0x0B00 && p <= 0x0B08) FchOut((UCHAR)(p - 0x0B00), v);
}
void OsOut16(ULONG p, USHORT v) { OsOut8(p, (UCHAR)v); OsOut8(p + 1, (UCHAR)(v >> 8)); }
void OsOut32(ULONG p, ULONG v) { OsOut16(p, (USHORT)v); OsOut16(p + 2, (USHORT)(v >> 16)); }
int UsbFormat(char *Buf, int Size, const char *Fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, Fmt);
    r = _vsnprintf(Buf, Size, Fmt, ap);
    va_end(ap);
    return r;
}
void UsbLog(ULONG Level, const char *Fmt, ...)
{
    va_list ap;
    int len;

    (void)Level;
    if (!g_capture_log || g_log_overflow) return;
    va_start(ap, Fmt);
    len = _vsnprintf(g_log + g_log_used, sizeof(g_log) - g_log_used, Fmt, ap);
    va_end(ap);
    if (len < 0 || (size_t)len >= sizeof(g_log) - g_log_used) g_log_overflow = 1;
    else g_log_used += (size_t)len;
}

/* ------------------------------------------------------------------ */
/* HID / PTP / ACPI fakes                                               */
/* ------------------------------------------------------------------ */
static int g_ext_add, g_ext_remove;
static int g_live;                      /* handles added and not removed */
static SMB_HOST *g_lose_host_on_attach;
static int g_fail_mouse;                /* the next HidExtAdd (the mouse) fails */
static void *g_mouse = (void *)0x1000;

void *HidExtAdd(UCHAR Kind, const HID_MOUSE_LAYOUT *Layout, HID_LED_FN LedFn, void *LedCtx)
{
    (void)Kind; (void)Layout; (void)LedFn; (void)LedCtx;
    g_ext_add++;
    if (g_fail_mouse) {
        g_fail_mouse = 0;
        if (g_lose_host_on_attach != NULL) g_lose_host_on_attach->Gone = 1;
        return NULL;
    }
    g_live++;
    return g_mouse;
}
void HidExtRemove(void *Handle) { (void)Handle; g_ext_remove++; g_live--; }
void HidExtMouse(void *Handle, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan)
{
    (void)Handle; (void)Buttons; (void)Dx; (void)Dy; (void)Wheel; (void)Pan;
}
#ifdef RDC_WDM_PINCH
static BOOLEAN CtrlHeld;
static unsigned CtrlBreaks;

BOOLEAN WdmSmbPinch(void *Host, const USB_KEY_EVENT *Event)
{
    (void)Host;
    if (Event != NULL) {
        if (CtrlHeld && Event->Flags == 1) CtrlBreaks++;
        CtrlHeld = (BOOLEAN)(Event->Flags == 0);
    }
    return TRUE;
}

BOOLEAN RdcAgentPinchRoute(const USB_KEY_EVENT *Event) { (void)Event; return FALSE; }
void RdcAgentPinchZoom(SHORT Detents) { (void)Detents; }
void WdmSmbPinchWheel(void *Host, SHORT Detents) { (void)Host; (void)Detents; }
ULONG RdcGetConfig(const char *N, ULONG D) { return !strcmp(N, "TouchpadPinch") ? 1 : D; }
#else
ULONG RdcGetConfig(const char *N, ULONG D) { (void)N; return D; }
volatile ULONG RdcSetSerial;
void PtpInit(PTP_STATE *s, const HID_PTP_LAYOUT *l) { (void)s; (void)l; }
void PtpReport(PTP_STATE *s, const UCHAR *r, ULONG l, void *m)
{
    (void)m;
    if (l >= 8) s->PrevN = r[2] != 0;
}
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }
#endif
int AcpiInit(void) { return 0; }
const ACPI_TABLE *AcpiTable(int i) { (void)i; return NULL; }

/* ------------------------------------------------------------------ */
/* PS/2 fake: a scripted Elan pad, so the takeover can run              */
/* ------------------------------------------------------------------ */
static UCHAR g_ps2_out[8];
static int g_ps2_nout, g_ps2_pos;
static int g_ps2_e6, g_ps2_arg, g_ps2_slices, g_ps2_sliced, g_ps2_f8;
static int g_ps2_f4;
static SMB_PS2_IO g_ps2io;

static BOOLEAN Ps2Send(void *Ctx, UCHAR B)
{
    (void)Ctx;
    if (B == 0xF4) { g_ps2_f4++; g_reporting = 1; }
    if (B == 0xF5) {
        g_ps2_f5++;
        g_ps2_f5_at = g_now;
        if (g_f5_failure != 1) g_reporting = 0;
        if (g_f5_failure == 2) OsSleepMs(8);            /* accepted F5, lost reply */
        if (g_f5_failure) return FALSE;
    }
    g_ps2_nout = g_ps2_pos = 0;
    if (g_ps2_arg) {
        g_ps2_arg = 0;
        g_ps2_sliced = (g_ps2_sliced << 2) | (B & 3);
        g_ps2_slices++;
        return TRUE;
    }
    if (g_ps2_f8 == 1) { g_ps2_f8 = 2; return TRUE; }      /* the command after F8 */
    switch (B) {
    case 0xE8: g_ps2_arg = 1; return TRUE;
    case 0xE6: g_ps2_slices = g_ps2_sliced = 0; g_ps2_e6++; return TRUE;
    case 0xF8: g_ps2_f8 = 1; return TRUE;
    case 0xE9:
        if (g_syn_model && g_ps2_slices == 4) {
            ULONG value = 0;
            if (g_ps2_sliced == 0x00) value = 0x054707UL;
            if (g_ps2_sliced == 0x02) value = 0xC00000UL;
            if (g_ps2_sliced == 0x0C) value = 0x004000UL;
            g_ps2_out[0] = (UCHAR)(value >> 16);
            g_ps2_out[1] = (UCHAR)(value >> 8);
            g_ps2_out[2] = (UCHAR)value;
            g_ps2_nout = 3;
        } else if (g_ps2_f8 == 2) { g_ps2_out[0] = 0; g_ps2_out[1] = 0; g_ps2_out[2] = 4; g_ps2_nout = 3; g_ps2_f8 = 0; }
        else if (g_ps2_e6 == 3) { g_ps2_out[0] = 0x3C; g_ps2_out[1] = 0x03; g_ps2_out[2] = 0xC8; g_ps2_nout = 3; }
        else if (g_ps2_slices == 4 && g_ps2_sliced == 0x01) { g_ps2_out[0] = 0x5F; g_ps2_out[1] = 0x20; g_ps2_out[2] = 0x01; g_ps2_nout = 3; }
        else { g_ps2_out[0] = 0x00; g_ps2_out[1] = 0x02; g_ps2_out[2] = 0x64; g_ps2_nout = 3; }
        g_ps2_slices = g_ps2_sliced = 0; g_ps2_e6 = 0;
        return TRUE;
    case 0xF5: case 0xF6: case 0xF4:
        g_ps2_e6 = 0;
        return TRUE;
    default:
        return TRUE;
    }
}

static int Ps2Read(void *Ctx, ULONG Ms)
{
    (void)Ctx; (void)Ms;
    return g_ps2_pos < g_ps2_nout ? g_ps2_out[g_ps2_pos++] : -1;
}

/* the PS/2 host entry smbtp.c calls when it gives a pad back to PS/2 */
static int g_ps2_giveback, g_ps2_reject;
static BOOLEAN FakePs2GiveBack(void)
{
    g_ps2_giveback++;
    if (g_ps2_reject) return FALSE;
    g_reporting = 1;
    return TRUE;
}

/* reset the module statics so each scenario starts fresh (smbtp.c is included) */
static void ResetSmb(void)
{
    Inited = 0;
    DirectDone = 0;
    Ps2Seen = 0;
    SmbTpCount = 0;
    memset(Pads, 0, sizeof(Pads));
    SmbHostCount = 0;
    SmbusSetPs2GiveBack(NULL);
    ReturnFailedPad = FALSE;
}

/* ------------------------------------------------------------------ */
/* checks                                                               */
/* ------------------------------------------------------------------ */
static int fails, checks;
static void chk(int c, const char *what)
{
    checks++;
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    g_now = 0;

    /* one i801 host, one Elan pad on SMBus */
    SmbusInit();
    chk(SmbHostCount == 1, "init: one SMBus host");
    if (!SmbHostCount) return 1;
    {
        static const char expected[] = "smbus: rmi4 2c: an unknown RMI SMBus version\n";
        ULONG override = DirectOverride;
        int reply;

        DirectOverride = RMI_ADDR;
        g_syn_model = 1;
        g_rmi_version = 0xD3;
        g_capture_log = 1;
        DirectProbe();
        g_capture_log = 0;
        chk(g_version_reads == 1 && !SmbTpCount, "direct probe: rejects the responder at the registry address");
        chk(!g_log_overflow && g_log_used == sizeof(expected) - 1 &&
            !memcmp(g_log, expected, sizeof(expected) - 1),
            "direct probe: the complete log omits the unknown version byte");
        g_log_used = 0;
        g_log_overflow = 0;
        g_capture_log = 1;
        reply = SmbReadByteData(SmbHostGet(0), 0, RMI_ADDR, 0xFD);
        g_capture_log = 0;
        chk(reply == 0xD3, "byte read: returns the synthetic responder byte");
        chk(!g_log_overflow && g_log_used == 0, "byte read: emits no diagnostic");

        g_rmi_version = 1;
        g_syn_model = 0;
        DirectOverride = override;
        DirectDone = FALSE;
        g_syn_transfers = 0;
    }
    SmbusService();                                     /* DirectProbe + a poll read */
    chk(SmbTpCount == 1, "init: one pad on SMBus");
    if (SmbTpCount != 1) return 1;
    chk(!Pads[0]->RestartPending, "initial probe: a new pad has no pending restart");
    chk(g_ext_add == 2 && g_ext_remove == 0, "init: pad input added");

    {
        SMB_FRAME frame = {0};
        struct rdch_st_row row;

        frame.N = 1;
        frame.C[0].X = 1000;
        frame.C[0].Y = 1000;
        PadFrame(Pads[0], &frame, 0);
        chk(SmbStatusRows(&row, 1) == 1 &&
            (row.state & (RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING)) ==
            (RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING), "legacy SMBus down publishes activity");
        frame.N = 0;
        PadFrame(Pads[0], &frame, 0);
        chk(SmbStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_TOUCHING),
            "legacy SMBus lift clears activity");
        {
            struct rdch_st_row rows[2];
            UCHAR elan = Pads[0]->ElanStick;
            int state = (int)Pads[0]->F03Port.State;
            UCHAR hasF03 = Pads[0]->HasF03, irqF03 = (UCHAR)0;
            ULONG mask = Pads[0]->IrqMask, bit = Pads[0]->IrqF03;

            void *stickOut = Pads[0]->Stick;

            (void)irqF03;
            Pads[0]->Stick = (void *)Pads[0];          /* a stick output exists */
            Pads[0]->ElanStick = 0;
            Pads[0]->StickKnown = 0;
            Pads[0]->HasF03 = 1;
            Pads[0]->IrqF03 = 4;
            Pads[0]->IrqMask = mask | 4;
            Pads[0]->F03Port.State = 0;
            chk(SmbStatusRows(rows, 2) == 1 && rows[0].kind == RDCH_ST_KIND_PAD,
                "status: a pad without a stick has one row");
            Pads[0]->F03Port.State = RMIF03_STREAMING;
            chk(SmbStatusRows(rows, 2) == 1, "status: the read itself takes no evidence");
            Pads[0]->StickKnown = 1;                    /* as the F03 set-up does */
            chk(SmbStatusRows(rows, 2) == 2 && rows[1].kind == RDCH_ST_KIND_STICK &&
                rows[1].id == rows[0].id && rows[1].generation == rows[0].generation &&
                (rows[1].state & RDCH_ST_S_ENABLED) == (rows[0].state & RDCH_ST_S_ENABLED) &&
                !(rows[1].state & RDCH_ST_S_TOUCHING) && (rows[1].state & RDCH_ST_S_ACTIVITY_AVAILABLE) &&
                !(rows[1].reason & RDCH_ST_R_ACTIVITY_UNAVAILABLE) && !rows[1].caps,
                "status: a stick behind the pad's F03 has its own row");
            chk(SmbStatusRows(rows, 1) == 1 && rows[0].kind == RDCH_ST_KIND_PAD,
                "status: a one-row buffer keeps the pad row");
            Pads[0]->F03Port.State = 0;                 /* a replay failed */
            chk(SmbStatusRows(rows, 2) == 2 && !(rows[1].state & RDCH_ST_S_ENABLED),
                "status: a stick whose route is lost stays listed, not enabled");
            Pads[0]->F03Port.State = RMIF03_STREAMING;
            Pads[0]->IrqMask = mask & ~4UL;             /* the pad is being set up again */
            chk(SmbStatusRows(rows, 2) == 2 && !(rows[1].state & RDCH_ST_S_ENABLED),
                "status: a stick without its interrupt is not enabled");
            Pads[0]->IrqMask = mask | 4;
            Pads[0]->F03Port.ReplayPending = 1;
            chk(SmbStatusRows(rows, 2) == 2 && !(rows[1].state & RDCH_ST_S_ENABLED),
                "status: a stick waiting for its replay is not enabled");
            Pads[0]->F03Port.ReplayPending = 0;
            Pads[0]->Stick = NULL;
            chk(SmbStatusRows(rows, 2) == 2 && !(rows[1].state & RDCH_ST_S_ENABLED),
                "status: a stick without an output is not enabled");
            Pads[0]->Stick = (void *)Pads[0];
            Pads[0]->HasF03 = 0;                        /* the pad is being set up again */
            chk(SmbStatusRows(rows, 2) == 2 && !(rows[1].state & RDCH_ST_S_ENABLED),
                "status: a known stick stays listed while the pad is set up");
            Pads[0]->StickKnown = 0;
            Pads[0]->HasF03 = 0;
            Pads[0]->F03Port.State = 0;
            Pads[0]->ElanStick = 1;                     /* found with its first report */
            chk(SmbStatusRows(rows, 2) == 2 && rows[1].kind == RDCH_ST_KIND_STICK,
                "status: an Elan stick found later gets a row");
            Pads[0]->ElanStick = elan;
            Pads[0]->F03Port.State = state;
            Pads[0]->HasF03 = hasF03;
            Pads[0]->IrqF03 = bit;
            Pads[0]->IrqMask = mask;
            Pads[0]->Stick = stickOut;
        }
    }
#ifdef RDC_WDM_PINCH
    {
        PTP_TOUCH fingers[2] = { { 1, 1000, 1000 }, { 2, 2000, 1000 } };

        PtpFrame(Pads[0]->Ptp, fingers, 2, 0);
        fingers[0].X = 700;
        fingers[1].X = 2300;
        PtpFrame(Pads[0]->Ptp, fingers, 2, 0);
        chk(CtrlHeld, "pinch SMBus Ctrl is down before restart");
    }
#endif

    /* suspend drains the poll read the service pass started */
    chk(!SmbHostIdle(SmbHostGet(0)), "service: a transfer is in flight");
    SmbusSuspend();
    chk(SmbHostIdle(SmbHostGet(0)), "suspend: transfer finished");
    chk(!(g_io[I_HSTSTS] & ST_INUSE), "suspend: INUSE semaphore given back");
    chk(g_ext_remove == 2, "suspend: pad input released");
    g_pmcsr = 3;
    g_bar = 0;
    g_pci_cmd = 0;
    SmbHostStart(SmbHostGet(0));
    chk(g_pmcsr == 0 && g_bar == (HBASE | 1) && (g_pci_cmd & 1),
        "resume: i801 D0, cleared BAR and decoding restored");
    chk(g_bad_io == 0, "resume: no port access before i801 is restored");
    /* Restore the fake independently so later pad scenarios can still run
       if a check above detects a regression. */
    g_pmcsr = 0;
    g_bar = HBASE | 1;
    g_bad_io = 0;
    SmbusResume();
    chk(SmbTpCount == 1, "resume: pad kept");
    chk(g_ext_add == 4, "resume: pad input added back");
#ifdef RDC_WDM_PINCH
    chk(!CtrlHeld && CtrlBreaks == 1, "pinch SMBus restart releases Ctrl before clearing gesture state");
#endif

    /* a stuck transfer is timed out by the suspend and the semaphore returns */
    g_stuck = 1;
    SmbStartReadBlock(SmbHostGet(0), 0, 0x15, 0xA0);
    chk(!SmbHostIdle(SmbHostGet(0)), "suspend: transfer stuck");
    g_now += 200;
    SmbusSuspend();
    chk(SmbHostIdle(SmbHostGet(0)), "suspend: stuck transfer reset");
    chk(!(g_io[I_HSTSTS] & ST_INUSE), "suspend: INUSE given back after the timeout");
    g_stuck = 0;
    SmbusResume();
    chk(SmbTpCount == 1, "resume: pad kept after the timeout");

    {
        SMB_PAD *pad = Pads[0];
        int added = g_ext_add;

        SmbusSuspend();
        g_io[I_HSTSTS] = ST_INUSE;
        SmbusResume();
        chk(SmbTpCount == 1 && Pads[0] == pad && !pad->Mouse && pad->Dead && pad->RestartPending,
            "i801: wake retains the SMBus-only pad while firmware holds INUSE");
        {
            int reads = g_pci_id_reads;
            SmbusService();
            SmbusService();
            chk(g_pci_id_reads == reads, "i801: failed wake is not retried on each service pass");
        }
        chk(SmbTpCount == 1 && g_ext_add == added && (g_io[I_HSTSTS] & ST_INUSE),
            "i801: service defers the pad while firmware still owns INUSE");
        g_io[I_HSTSTS] = 0;
        g_now += 250;
        SmbusService();
        chk(SmbTpCount == 1 && Pads[0] == pad && pad->Mouse && !pad->Dead &&
            !pad->RestartPending && g_ext_add == added + 2,
            "i801: the worker recovers the same pad and clears its pending restart");
        SmbusService();
        chk(g_ext_add == added + 2, "i801: the next pass leaves recovered input handles alone");
    }

    /* a pad that no longer answers on wake goes back to PS/2 */
    SmbusSuspend();
    g_pad_dead = 1;
    SmbusResume();
    chk(SmbTpCount == 0, "resume: silent pad removed");

    {
        SMB_HOST *host = SmbHostGet(0);
        g_bar = 0;
        g_bar_stuck = 1;
        SmbHostStart(host);
        chk(SmbStartReadBlock(host, 0, 0x15, 0xA0) == SMB_ERR && g_bad_io == 0,
            "resume: unverified i801 BAR rejects transfer without port access");
        g_bar_stuck = 0;
        g_bar = HBASE | 1;
        g_io[I_AUXCTL] = 3;
        g_io[I_HSTSTS] = ST_HOST_BUSY | ST_INUSE;
        SmbHostStart(host);
        chk(g_io[I_AUXCTL] == 3 && (g_io[I_HSTSTS] & ST_INUSE) &&
            SmbStartReadBlock(host, 0, 0x15, 0xA0) == SMB_ERR,
            "resume: i801 leaves an active firmware transfer's block mode and semaphore alone");
        g_io[I_HSTSTS] = ST_INUSE;
        SmbHostStart(host);
        chk(g_io[I_AUXCTL] == 3 && (g_io[I_HSTSTS] & ST_INUSE),
            "resume: idle i801 still defers to a firmware-owned semaphore");
        g_io[I_HSTSTS] = 0;
        g_now += 250;
        SmbusService();
        chk(!g_io[I_AUXCTL] && !(g_io[I_HSTSTS] & ST_INUSE) && SmbHostReady(host),
            "service: recovered i801 resets block mode and returns its semaphore");
    }

    {
        SMB_HOST unknown;
        int reads = g_pm_reads;

        memset(&unknown, 0, sizeof(unknown));
        unknown.Gone = 1;
        SmbHostService(&unknown);
        chk(unknown.Gone && g_pm_reads == reads, "service: an unknown host type never accesses FCH registers");
    }

    /* Start with a live FCH host so the inaccessible wake must mark it gone.
       A later wake can recover that same host. */
    g_fch = 1;
    g_pm[0x2C] = 0x01;                                  /* enabled, base 0x0B00 */
    g_pm[0x2D] = 0x0B;
    SmbHostCount = 0;
    SmbHostProbe(0, 0x14, 3, 0x780B1022UL, 0x0C0500UL);
    chk(SmbHostCount == 1, "fch: one AMD FCH host");
    {
        SMB_HOST *host = SmbHostGet(0);
        g_pm[0x2C] = g_pm[0x2D] = 0xFF;
        g_fch_io = 0;
        SmbusResume();
        chk(SmbStartReadBlock(host, 0, 0x15, 0xA0) == SMB_ERR && g_fch_io == 0,
            "fch: all-ones power registers prevent host port access");
        g_pm[0x2C] = 0x01;
        g_pm[0x2D] = 0x0B;
        SmbusResume();
        g_fch_busy = 1;
        chk(SmbHostGet(0) == host && SmbReadByteData(host, 0, 0x15, 0xA0) == SMB_BUSY && g_fch_io > 0,
            "fch: a later good wake restores port access on the same host");
    }
    g_pm[0x2C] = g_pm[0x2D] = 0;
    SmbusResume();
    chk(SmbStartReadBlock(SmbHostGet(0), 0, 0x15, 0xA0) == SMB_ERR,
        "fch: transfer rejected after a disabled wake");

    g_pm[0x2C] = 0x01;
    g_pm[0x2D] = 0x0B;
    g_pm[0x2F] = 0;
    SmbHostCount = 0;
    SmbHostProbe(0, 0x14, 3, 0x43851002UL, 0x0C0500UL);
    {
        SMB_HOST *host = SmbHostGet(0);
        int reads;

        g_pm[0x2C] = 0;
        SmbHostStart(host);
        reads = g_pm_reads;
        SmbHostService(host);
        chk(!SmbHostReady(host) && g_pm_reads == reads, "fch: failed decode also backs off");
        g_pm[0x2C] = 1;
        g_pm[0x2F] = 1;
        g_fch_inaccessible = 1;
        g_now += 250;
        SmbHostService(host);
        chk(!SmbHostReady(host), "fch: a valid decode with inaccessible host ports stays unavailable");
        g_fch_inaccessible = 0;
        g_now += 250;
        SmbHostService(host);
        chk(SmbHostReady(host) && host->PortReg == 0x2E,
            "fch: deferred wake refreshes the port-select routing before exposing the host");
    }
    SmbHostCount = 0;
    SmbHostProbe(0, 0x14, 0, 0x790B1022UL, 0x0C0500UL);
    g_fch_busy = 1;
    chk(SmbStartReadBlock(SmbHostGet(0), 0, 0x15, 0xA0) == SMB_BUSY,
        "fch: busy host rejects transfer after hand-off");
    chk(g_imc_take == 1 && g_imc_release == 1 && g_fch_sem == 0,
        "fch: busy exit returns acknowledged IMC hand-off and semaphore");
    chk(SmbReadByteData(SmbHostGet(0), 0, 0x15, 0xA0) == SMB_BUSY &&
        g_imc_take == 1 && g_imc_release == 1 && g_fch_sem == 0,
        "fch: a busy non-block transfer returns the semaphore without an IMC hand-off");
    {
        SMB_HOST *host = SmbHostGet(0);
        int takes = g_imc_take, releases = g_imc_release;

        g_fch_bad_release = g_fch_busy = 0;
        chk(SmbStartReadBlock(host, 1, 0x15, 0xA0) == SMB_OK && g_fch_busy,
            "fch: begin a transfer that stays busy until killed");
        g_now += 101;
        SmbusSuspend();
        chk(g_fch_kills == 1 && !g_fch_busy && !g_fch_sem && !g_fch_bad_release &&
            g_imc_take == takes + 1 && g_imc_release == releases + 1,
            "fch: suspend kills the timed-out transfer before giving back the bus");
        g_fch_stuck_kill = 1;
        chk(SmbStartReadBlock(host, 1, 0x15, 0xA0) == SMB_OK, "fch: begin an unkillable transfer");
        g_now += 101;
        SmbusSuspend();
        chk(g_fch_kills == 2 && g_fch_sem && !g_fch_bad_release &&
            g_imc_release == releases + 1 && SmbStartReadBlock(host, 1, 0x15, 0xA0) == SMB_ERR,
            "fch: a host that stays busy keeps the hand-off and rejects new transfers");
        SmbusService();
        chk(g_fch_sem && g_imc_release == releases + 1,
            "fch: service leaves the hand-off held while the timed-out transfer is busy");
        g_pm[0x2C] = g_pm[0x2D] = 0xFF;
        SmbusResume();
        g_fch_busy = g_fch_stuck_kill = 0;
        g_pm[0x2C] = 0x01;
        g_pm[0x2D] = 0x0C;
        g_fch_io = 0;
        g_now += 250;
        SmbusService();
        chk(g_fch_sem && g_imc_release == releases + 1 && g_fch_io == 0,
            "fch: service leaves ownership held if the decoded base changed");
        g_pm[0x2D] = 0x0B;
        g_now += 250;
        host->Gone = 0;                     /* a retained hand-off alone blocks reuse */
        chk(SmbStartReadBlock(host, 1, 0x15, 0xA0) == SMB_ERR,
            "fch: retained ownership prevents reuse independently of the Gone flag");
        SmbusService();
        chk(!g_fch_sem && g_imc_release == releases + 2 &&
            SmbStartReadBlock(host, 1, 0x15, 0xA0) == SMB_OK,
            "fch: service recovers the original base after failed wake and returns the hand-off");
        g_fch_busy = g_fch_transfer = 0;
        SmbusSuspend();
    }
    {
        SMB_HOST *host = SmbHostGet(0);
        SMB_PAD *pad;
        int releases, sem_releases, reacquires;

        g_pad_dead = 0;
        g_fch_pad = 1;
        pad = Probe(SMB_PAD_ELAN, ELAN_ADDR, NULL, NULL);
        chk(pad != NULL && SmbTpCount == 1 && DirectDone, "fch: the direct scan has a live SMBus-only pad");
        if (pad == NULL) return 1;
        g_fch_pad = 0;
        g_fch_stuck_kill = 1;
        chk(SmbStartReadBlock(host, pad->Port, ELAN_ADDR, 0xA0) == SMB_OK,
            "fch: late pad recovery starts with a stuck transfer");
        g_now += 101;
        SmbusSuspend();
        SmbusResume();
        chk(SmbTpCount == 1 && Pads[0] == pad && !pad->Mouse && g_fch_sem,
            "fch: wake retains the pad while the transfer and hand-off are held");
        if (SmbTpCount != 1 || Pads[0] != pad) return 1;
        releases = g_imc_release;
        sem_releases = g_fch_sem_releases;
        reacquires = g_fch_sem_reacquires;
        g_fch_busy = g_fch_transfer = g_fch_stuck_kill = 0;
        g_fch_pad = 1;
        SmbusService();
        chk(g_imc_release > releases && g_fch_sem_releases > sem_releases &&
            g_fch_sem_reacquires == reacquires && host->HeldBase == 0,
            "fch: the retained IMC hand-off and semaphore are released before pad traffic");
        chk(SmbTpCount == 1 && Pads[0] == pad && pad->Mouse && !pad->Dead && DirectDone,
            "fch: a service pass returns input to the retained pad with discovery already finished");
        SmbusSuspend();
        g_fch_pad = 0;
    }
    g_fch = 0;

    /* a taken-over Elan pad whose SMBus side no longer answers on wake: it is
       given back to PS/2, so its PS/2 reporting is re-enabled (F4) for the
       PS/2 host to serve again */
    ResetSmb();
    g_pad_dead = 0;
    g_ps2_f4 = 0;
    g_ps2io.Ctx = NULL;
    g_ps2io.Send = Ps2Send;
    g_ps2io.Read = Ps2Read;
    chk(SmbusTouchpadTakeOver(&g_ps2io), "takeover: the Elan pad is taken over");
    chk(SmbTpCount == 1 && Pads[0]->Ps2Io == &g_ps2io, "takeover: the pad remembers its PS/2 port");
    g_ps2_f4 = 0;
    g_ps2_giveback = 0;
    SmbusSetPs2GiveBack(FakePs2GiveBack);
    SmbusSuspend();
    g_fail_mouse = 1;                                /* fail after StartPad */
    g_now = 100;
    Pads[0]->Fr.Buttons = 1;
    g_ps2_reject = 1;
    SmbusResume();
    chk(SmbTpCount == 1 && Pads[0]->Ps2Io == &g_ps2io && Pads[0]->Dead,
        "takeover: rejected hand-back retains the stopped SMBus pad");
    chk(g_ps2_f4 == 0 && g_ps2_giveback == 1, "takeover: only the PS/2 host can send F4");
    chk(Pads[0]->Mouse == NULL && Pads[0]->Stick == NULL && Pads[0]->Ptp == NULL &&
        Pads[0]->NextPoll == 0 && Pads[0]->LastActive == 0 && Pads[0]->Fr.Buttons == 0,
        "takeover: a failed attach leaves no live input or input history");
    {
        SMB_PAD *pad = Pads[0];
        SmbusSuspend();
        SmbusResume();
        chk(SmbTpCount == 1 && Pads[0] == pad && !pad->Dead && pad->Mouse != NULL &&
            g_ps2_giveback == 1, "takeover: successful SMBus restart revives the same stopped pad");
    }
    g_pad_dead = 1;
    SmbusSuspend();
    SmbusResume();
    chk(SmbTpCount == 1 && Pads[0]->RestartPending && Pads[0]->GiveBackPending,
        "takeover: a rejected give-back remains pending with its input stopped");
    SmbusService();
    chk(g_ps2_giveback == 2, "takeover: give-back retries back off");
    g_ps2_reject = 0;
    g_now += 2000;
    SmbusService();
    chk(SmbTpCount == 0 && g_ps2_giveback == 3, "takeover: pad removed after successful hand-back");

    ResetSmb();
    g_pad_dead = 0;
    chk(SmbusTouchpadTakeOver(&g_ps2io), "takeover: pad started with no give-back hook");
    SmbusSuspend();
    g_pad_dead = 1;
    SmbusResume();
    chk(SmbTpCount == 0 && g_ps2_giveback == 3,
        "takeover: absent hook leaves no PS/2 side and calls no callback");

    /* A taken-over Synaptics pad requires F5 and its settling delay
       before any request to the RMI side. */
    ResetSmb();
    SmbusInit();
    g_syn_model = 1;
    g_ps2_f5 = g_syn_transfers = 0;
    g_f5_failure = 2;
    g_reporting = 1;
    {
        int f4 = g_ps2_f4;
        chk(!SmbusTouchpadTakeOver(&g_ps2io) && g_ps2_f5 == 1 && !g_syn_transfers &&
            g_reporting && g_ps2_f4 == f4 + 1,
            "Synaptics: initial takeover restores reporting after a lost F5 ACK");
    }
    {
        SMB_PAD *syn = (SMB_PAD *)OsAlloc(sizeof(*syn));
        chk(syn != NULL && SmbHostCount == 1, "Synaptics: one SMBus host and a retained pad");
        if (!syn || SmbHostCount != 1) return 1;
        syn->H = SmbHostGet(0);
        syn->Addr = RMI_ADDR;
        syn->Kind = SMB_PAD_SYNAPTICS;
        syn->Ps2Io = &g_ps2io;
        Pads[SmbTpCount++] = syn;
        SmbusSuspend();
        g_ps2_f5 = g_syn_transfers = g_syn_prepared = 0;
        SmbusSetPs2GiveBack(FakePs2GiveBack);
        g_ps2_reject = 1;
        g_f5_failure = 1;
        SmbusResume();
        chk(g_ps2_f5 == 1 && !g_syn_transfers && SmbTpCount == 1 &&
            Pads[0] == syn && syn->Dead && !syn->Mouse,
            "Synaptics: failed F5 and failed give-back retain a stopped pad");
        SmbusSuspend();
        g_ps2_f5 = g_f5_failure = 0;
        g_syn_model = 1;
        g_fail_mouse = 1;
        g_lose_host_on_attach = syn->H;
        SmbusResume();
        g_lose_host_on_attach = NULL;
        chk(syn->Dead && syn->RestartPending && !syn->Mouse && !syn->Stick && !syn->Ptp,
            "Synaptics: interrupted attach retains the pad and cleans up its input");
        SmbusService();
        chk(g_ps2_f5 == 1 && g_syn_transfers > 0 && g_syn_prepared &&
            SmbTpCount == 1 && Pads[0] == syn && !syn->Dead && syn->Mouse && !g_reporting,
            "Synaptics: a later wake waits after F5 and restores the SMBus input");
        SmbusSuspend();
        g_ps2_f5 = g_syn_transfers = 0;
        g_ps2_reject = 0;
        g_f5_failure = 2;
        SmbusResume();
        chk(g_ps2_f5 == 1 && !g_syn_transfers && SmbTpCount == 0 && g_reporting,
            "Synaptics: F5 took effect despite lost ACK, so wake enables PS/2 reporting");
        g_f5_failure = g_syn_model = 0;
    }

    /* input history from before the sleep must not survive resume into the
       newly created handles and PTP state */
    ResetSmb();
    g_pad_dead = 0;
    SmbusInit();
    SmbusService();
    chk(SmbTpCount == 1, "history: one pad on SMBus");
    Pads[0]->StickReported = 1;
    Pads[0]->LastPadButton = 1;
    Pads[0]->StickPs2Buttons = 1;
    Pads[0]->PrevIds = 0x8000;
    SmbusSuspend();
    SmbusResume();
    chk(SmbTpCount == 1, "history: pad kept");
    chk(Pads[0]->StickReported == 0 && Pads[0]->LastPadButton == 0 &&
        Pads[0]->StickPs2Buttons == 0 && Pads[0]->PrevIds == 0,
        "history: input history cleared on resume");

    /* an attach that fails after adding one handle (the mouse allocation fails
       while the stick succeeds) must not leave that handle behind */
    ResetSmb();
    g_pad_dead = 0;
    {
        int live0 = g_live;
        SmbusInit();
        SmbusService();
        chk(SmbTpCount == 1, "leak: one pad on SMBus");
        SmbusSuspend();
        g_fail_mouse = 1;
        SmbusResume();
        chk(SmbTpCount == 0, "leak: pad removed after a failed attach");
        chk(g_live == live0, "leak: no orphan handle left behind");
        g_fail_mouse = 0;
    }

    /* Split host policy returns a live pad that stops answering, and
       does the same when the host cannot be restored at wake. */
    ResetSmb();
    SmbusReturnFailedPad();
    SmbusSetPs2GiveBack(FakePs2GiveBack);
    g_pad_dead = 0;
    if (SmbusTouchpadTakeOver(&g_ps2io)) {
        int returned = g_ps2_giveback;
        int live = g_live;

        Pads[0]->Errors = 50;
        Failed(Pads[0], SMB_TIMEOUT);
        chk(Pads[0]->GiveBackPending && g_ps2_giveback == returned,
            "split: polling failure schedules a PS/2 return");
        SmbusService();
        chk(SmbTpCount == 0 && g_ps2_giveback == returned + 1 && g_live < live,
            "split: polling failure drops SMBus input and returns the pad");
    } else {
        chk(0, "split: pad taken over before polling failure");
    }

    ResetSmb();
    SmbusReturnFailedPad();
    SmbusSetPs2GiveBack(FakePs2GiveBack);
    if (SmbusTouchpadTakeOver(&g_ps2io)) {
        int returned = g_ps2_giveback;

        SmbusSuspend();
        SmbHostGet(0)->Gone = 1;
        Pads[0]->RestartPending = TRUE;
        RestartPads(NULL);
        chk(SmbTpCount == 0 && g_ps2_giveback == returned + 1,
            "split: an unavailable host during restart returns the pad");
    } else {
        chk(0, "split: pad taken over before host restore failure");
    }

    /* ICH3 drains an asynchronous block read byte by byte. */
    ResetSmb();
    SmbHostProbe(0, 0, 0, 0x24838086UL, 0x0C0500UL);
    {
        SMB_HOST *host = SmbHostGet(0);
        int kills = g_kills;
        g_bad_length = 1;
        chk(host != NULL && SmbStartReadBlock(host, 0, 0x15, 0xA0) == SMB_OK,
            "ICH3: malformed block read started before suspend");
        SmbusSuspend();
        chk(g_bad_steps < 2000 && g_kills == kills + 1 && SmbHostIdle(host) &&
            !(g_io[I_HSTSTS] & (ST_HOST_BUSY | ST_INUSE)),
            "ICH3: suspend kills a busy malformed block read and releases INUSE");
    }

    {
        SMB_HOST *host = SmbHostGet(0);
        UCHAR data[32];
        int kills = g_kills;

        chk(SmbStartReadBlock(host, 0, 0x15, 0xA0) == SMB_OK &&
            SmbCollect(host, data) == SMB_PROTO && g_kills == kills + 1 &&
            SmbHostIdle(host) && !(g_io[I_HSTSTS] & (ST_HOST_BUSY | ST_INUSE | ST_FLAGS)),
            "ICH3: malformed length leaves the host idle immediately");

        kills = g_kills;
        g_bad_length = 0;
        g_final_stuck = 1;
        chk(SmbStartReadBlock(host, 0, 0x15, 0xA0) == SMB_OK &&
            SmbCollect(host, data) == SMB_TIMEOUT && g_kills == kills + 1 &&
            SmbHostIdle(host) && !(g_io[I_HSTSTS] & (ST_HOST_BUSY | ST_INUSE | ST_FLAGS)),
            "ICH3: final completion timeout kills the transfer before releasing INUSE");
    }

    /* A deferred START shows the old status on the first read; a late first
       look must judge again before any KILL. */
    ResetSmb();
    SmbHostProbe(0, 0, 0, 0x1C228086UL, 0x0C0500UL);
    {
        SMB_HOST *host = SmbHostGet(0);
        UCHAR data[32];
        int kills = g_kills;

        g_final_stuck = 0;
        g_defer = 1;
        chk(host != NULL && SmbStartReadBlock(host, 0, 0x15, 0xA0) == SMB_OK,
            "deferred START: block read started");
        g_now += 150;
        chk(SmbCollect(host, data) >= 0 && g_kills == kills && SmbHostIdle(host) &&
            !(g_io[I_HSTSTS] & (ST_HOST_BUSY | ST_INUSE)),
            "deferred START: a late first look on the stale status completes without a KILL");
        g_defer = 0;
    }

    printf("RESULT tsmbpm %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails ? 1 : 0;
}
