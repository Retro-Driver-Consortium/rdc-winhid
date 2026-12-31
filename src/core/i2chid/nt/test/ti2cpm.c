/*
 * ti2cpm.c - host test of the I2C HID suspend and resume entries (record 0002,
 * section 5) against a fake DesignWare I2C master and fakes for the HID / AML
 * / GPIO / OS services: a device kept across a suspend and resume, and one
 * that stops answering and is removed.
 *
 * The DesignWare register file is a plain array; the module's register access
 * is routed to the fake below by redefining MmioRd32 / MmioWr32 in this file
 * before i2cctrl.c is included (a test-only difference, not in the module).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "usbos.h"

/* test-only MMIO override, before the module is included */
ULONG DwRd32(const volatile ULONG *a);
void  DwWr32(volatile ULONG *a, ULONG v);
#undef MmioRd32
#define MmioRd32(a)    DwRd32((const volatile ULONG *)(a))
#undef MmioWr32
#define MmioWr32(a, v) DwWr32((volatile ULONG *)(a), (v))

#include "i2cctrl.c"
#define RDC_NT_STATUS
#include "i2chid.c"
#undef RDC_NT_STATUS
#define LIVESTUB_HID
#include "../../../status/test/livestub.h"
#include "i2clegacy.c"

/* ------------------------------------------------------------------ */
/* fake DesignWare master                                               */
/*                                                                     */
/* The RX FIFO model matters: the module pushes read commands only a     */
/* FIFO depth ahead of what it has collected (pushed - Wl - got is the   */
/* number of commands in flight), so the fake must offer data for exactly */
/* the commands pushed so far and keep ST_RFNE clear once they are read. */
/* ------------------------------------------------------------------ */
static ULONG g_dw[0x400];              /* covers the LPSS private reset at 0x800 */
static UCHAR g_resp[512];               /* the bytes a read transfer gives */
static int   g_dw_nr;                   /* read commands pushed this transfer */
static int   g_dw_ng;                   /* response bytes collected */
static UCHAR g_dw_ok;                   /* the transfer has data to give */
static ULONG g_dw_raw, g_dw_status, g_dw_tar;
static UCHAR g_dw_naddr;
static UCHAR g_dw_dead;                 /* 1: the device no longer answers */
static USHORT g_pm_state;               /* the PM capability power state (0 = D0) */
static int g_power_calls, g_gpio_calls, g_bad_gpio_level;
static int g_reset_held, g_reads_in_reset, g_second_pad;
static ULONG g_now, g_reset_released, g_ready_delay, g_ack_at, g_desc_at;
static ULONG g_power_off_at, g_power_off_elapsed;
static ULONG g_method_delay;
static int g_probe_order, g_ctrl_power_calls, g_ctrl_power_offs;
static int g_device_power_offs, g_block_candidate, g_scope_blocked, g_aml_frees;
static int g_acpi_off, g_ctrl_off, g_unpowered_mmio, g_power_step, g_hid_desc_reads;
static int g_second_desc_reads, g_sleep_commands;
static int g_ini_available, g_ini_calls, g_sleep_at_ps3;
static UCHAR g_sleep_match;
static USHORT g_desc_max;
static ULONG g_bar, g_bar_hi;
static int g_bar_hi_stuck, g_ignore_old_bit;
static int g_bar_stuck, g_mmio, g_pci_writes, g_refuse_d0, g_refuse_mem, g_bad_type;
static ULONG g_cmd_written;
static USHORT g_cmd;                    /* the PCI command register */

/* the 30 byte HID descriptor the fake device reports */
static const UCHAR g_desc[30] = {
    0x1E, 0x00,                         /* 30 bytes */
    0x00, 0x01,                         /* bcdVersion 0x0100 */
    0x30, 0x00,                         /* report descriptor length 48 */
    0x20, 0x00,                         /* report descriptor register */
    0x04, 0x00,                         /* input register */
    0x40, 0x00,                         /* max input length 64 */
    0x08, 0x00,                         /* output register */
    0x40, 0x00,                         /* max output length */
    0x44, 0x00,                         /* command register */
    0x00, 0x00,                         /* data register */
    0x34, 0x12,                         /* vendor id */
    0x78, 0x56,                         /* product id */
    0x00, 0x01,                         /* version */
    0x00, 0x00, 0x00, 0x00
};

ULONG DwRd32(const volatile ULONG *a)
{
    ULONG off = (ULONG)((const UCHAR *)a - (const UCHAR *)g_dw);
    g_mmio++;
    if (g_ctrl_off) {
        g_unpowered_mmio++;
        return 0xFFFFFFFFUL;
    }
    if (g_pm_state != 0 || !(g_cmd & 0x0002) || g_bar != 0x90000004UL || g_bar_hi != 0) return 0xFFFFFFFFUL;   /* powered down / no decoding */
    switch (off) {
    case DW_COMP_TYPE:    return g_bad_type ? 0 : DW_TYPE_VALUE;
    case DW_COMP_PARAM1:  return 0x0F0F00UL;     /* TxDepth 16, RxDepth 16 */
    case DW_COMP_VERSION: return 0;
    case DW_SS_HCNT: case DW_SS_LCNT: case DW_FS_HCNT: case DW_FS_LCNT:
        return 0x100;
    case DW_RAW_INTR:     return g_dw_raw;
    case DW_STATUS:       return g_dw_status | (g_dw_ok && g_dw_ng < g_dw_nr ? ST_RFNE : 0);
    case DW_TXFLR:        return 0;
    case DW_RXFLR:        return g_dw_ok && g_dw_ng < g_dw_nr ? (ULONG)(g_dw_nr - g_dw_ng) : 0;
    case DW_ENABLE_STATUS:return 0;
    case DW_DATA_CMD:
        if (g_dw_ok && g_dw_ng < g_dw_nr) return g_resp[g_dw_ng++];
        return 0;
    default:
        return g_dw[off / 4];
    }
}

void DwWr32(volatile ULONG *a, ULONG v)
{
    ULONG off = (ULONG)((volatile UCHAR *)a - (volatile UCHAR *)g_dw);
    if (g_ctrl_off) {
        g_unpowered_mmio++;
        return;
    }
    if (g_pm_state != 0 || !(g_cmd & 0x0002) || g_bar != 0x90000004UL || g_bar_hi != 0) return;
#ifdef I2C_BUS_FIXTURE
    if (off == DW_DATA_CMD) BusTestDataWrite();
#endif
    if (off == DW_ENABLE && g_power_step == 1 && g_dw[0x804 / 4] == 3) g_power_step++;
    switch (off) {
    case DW_ENABLE:
        g_dw[off / 4] = v;
        g_dw_raw = 0;
        g_dw_status = ST_TFE;
        g_dw_nr = g_dw_ng = 0;
        g_dw_ok = 0;
        g_dw_naddr = 0;
        return;
    case DW_TAR:
        g_dw[off / 4] = v;
        g_dw_tar = v;
        return;
    case DW_DATA_CMD:
        if (v & CMD_READ) {
            if (g_reset_held) {
                g_reads_in_reset++;
                g_dw_raw |= INT_TX_ABRT;
                return;
            }
            if (g_dw_nr == 0 && !g_dw_ok) {         /* the first read command */
                if (g_dw_naddr >= 2) {              /* a write-then-read: the descriptor */
                    if (g_dw_dead || g_acpi_off || g_now - g_reset_released < g_ready_delay) {
                        g_dw_raw |= INT_TX_ABRT;
                        g_dw_ok = 0;
                    } else {
                        memcpy(g_resp, g_desc, sizeof(g_desc));
                        if (g_dw_naddr == 2 && g_dw[DW_DATA_CMD / 4] == 1) {
                            g_desc_at = g_now;
                            g_hid_desc_reads++;
                            if (g_dw_tar == 0x2D) g_second_desc_reads++;
                            if (g_desc_max) {
                                g_resp[10] = (UCHAR)g_desc_max;
                                g_resp[11] = (UCHAR)(g_desc_max >> 8);
                            }
                        }
                        memset(g_resp + sizeof(g_desc), 0, sizeof(g_resp) - sizeof(g_desc));
                        g_dw_ok = 1;
                    }
                } else {                            /* a plain read: present / zero length */
                    if ((g_dw_tar != 0x2C && !(g_second_pad && g_dw_tar == 0x2D)) ||
                        g_dw_dead || g_acpi_off || g_now - g_reset_released < g_ready_delay) {
                        g_dw_raw |= INT_TX_ABRT;
                        g_dw_ok = 0;
                    } else {
                        if (g_dw_naddr == 0 && (v & CMD_STOP)) g_ack_at = g_now;
                        memset(g_resp, 0, sizeof(g_resp));
                        g_dw_ok = 1;
                    }
                }
            }
            g_dw_nr++;
        } else {
            if (g_dw_naddr == 0) g_dw[DW_DATA_CMD / 4] = v & 0xFF;
            if (g_dw_naddr == 2) g_sleep_match = (UCHAR)((v & 255) == PWR_SLEEP);
            if (g_dw_naddr == 3 && g_sleep_match && (v & 255) == OP_SET_POWER)
                g_sleep_commands++;
            g_dw_naddr++;
        }
        if (v & CMD_STOP) g_dw_raw |= INT_STOP_DET;
        return;
    default:
        g_dw[off / 4] = v;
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
void  OsStallUs(ULONG u) { (void)u; }
void  OsSleepMs(ULONG m) { g_now += m; }
ULONG OsTimeMs(void) { return g_now; }
OS_IRQL OsRaise(void) { return 0; }
void  OsLower(OS_IRQL i) { (void)i; }
static ULONG g_hidi_mode = 1;

ULONG OsGetConfig(const char *n, ULONG d)
{
    if (!strcmp(n, "I2cHid")) return g_hidi_mode;
    return strcmp(n, "I2cOwnedCount") == 0 ? 0 : d;
}
ULONG OsPciRead(UCHAR b, UCHAR d, UCHAR f, ULONG o, int s)
{
    (void)b; (void)d; (void)f; (void)s;
    if (o == 0x10) return g_bar;
    if (o == 0x14) return g_bar_hi;
    if (o == 0x06) return 0x10;                 /* a capabilities list */
    if (o == 0x34) return 0x40;                 /* it starts at 0x40 */
    if (o == 0x40) return 0x01;                 /* a PM capability */
    if (o == 0x44) return g_pm_state;           /* its power state */
    if (o == 0x04) return g_cmd;                /* the command register */
    return 0;
}
void OsPciWrite(UCHAR b, UCHAR d, UCHAR f, ULONG o, ULONG v, int s)
{
    g_pci_writes++;
    if ((o == 0x44 && g_refuse_d0) || (o == 4 && (v & 2) && g_refuse_mem)) return;
    if (o == 0x04) g_cmd_written = v;
    (void)b; (void)d; (void)f; (void)s;
    if (o == 0x44) g_pm_state = (USHORT)v;
    else if (o == 0x04) g_cmd = (USHORT)(v & (g_ignore_old_bit ? ~0x0100UL : 0xFFFFUL));
    else if (o == 0x10 && !g_bar_stuck) g_bar = v;
    else if (o == 0x14 && !g_bar_hi_stuck) g_bar_hi = v;
}
void *OsMapMmio(UCHAR bus, ULONG phys, ULONG len)
{
    (void)bus; (void)phys; (void)len;
    return g_dw;
}
void OsUnmapMmio(void *va, ULONG len) { (void)va; (void)len; }
ULONG UsbPciRelocateBar(UCHAR b, UCHAR d, UCHAR f, ULONG o)
{
    (void)b; (void)d; (void)f; (void)o;
    return 0;
}
int UsbFormat(char *Buf, int Size, const char *Fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, Fmt);
    r = _vsnprintf(Buf, Size, Fmt, ap);
    va_end(ap);
    return r;
}
static char g_start_log[96];
static int g_mode_logs;
static ULONG LogLevel;
static char *LogText;
static int LogSpace;

static void CaptureLog(ULONG Level, const char *Fmt, va_list Ap)
{
    int n;

    if (LogText == NULL || Level > LogLevel) return;
    n = _vsnprintf(LogText, LogSpace, Fmt, Ap);
    if (n < 0 || n >= LogSpace) {
        fputs("FAIL keyboard trace capture overflow\n", stdout);
        exit(1);
    }
    LogText += n;
    LogSpace -= n;
}

void UsbLog(ULONG Level, const char *Fmt, ...)
{
    va_list ap;
    if (Level == 1 && !strcmp(Fmt, "i2c: I2cHid is 0; HID over I2C is off\n"))
        g_mode_logs++;
    va_start(ap, Fmt);
    CaptureLog(Level, Fmt, ap);
    va_end(ap);
    if (strcmp(Fmt, "i2c: %s: touch screen (%u contacts), engine host\n")) return;
    va_start(ap, Fmt);
    _vsnprintf(g_start_log, sizeof(g_start_log), Fmt, ap);
    va_end(ap);
}

/* ------------------------------------------------------------------ */
/* HID fakes: separate mouse and keyboard handles                       */
/* ------------------------------------------------------------------ */
static int g_ext_add, g_ext_remove, g_hid_report, g_fail_keyboard;
static ULONG g_hid_report_len;
static UCHAR g_hid_report_id;
static void *g_mouse = (void *)0x1000;
static void *g_kbd = (void *)0x2000;
static int g_kbd_reports;
static UCHAR g_boot[8];
static int g_touch_fixture, g_touch_reset, g_touch_fallback, g_led_only;
#include "touchhost.h"
#include "mtdesc.inc"
static void *g_touch_state;
static int g_touch_buttons;

void *HidExtI2cPointerStart(const UCHAR *Desc, ULONG Length, HID_MODE_FN SetMode, void *Context,
                           const HID_MOUSE_LAYOUT *Layout, const HID_MOUSE_LAYOUT *Layout2,
                           int *Status, UCHAR *TouchOn, UCHAR *Kinds, UCHAR *ManualOff)
{
    static const UCHAR mode[] = { 3, 2, 0 };
    (void)Desc; (void)Length;
    (void)Kinds;
    if (ManualOff) *ManualOff = 0;
    *Status = g_touch_fixture ? SetMode(Context, mode[0], mode, sizeof(mode)) : I2C_ERR;
    *TouchOn = *Status == I2C_OK;
    (void)Layout2;
    if (*TouchOn) return g_mouse;
    if (*Status == I2C_NOT_READY || !Layout) return NULL;
    return HidExtAdd(HID_EXT_MOUSE, Layout, NULL, NULL);
}

unsigned HidExtTouchScreenContacts(void *Handle)
{
    (void)Handle;
    return g_touch_state ? TouchHostScreenContacts(g_touch_state) : 5;
}

static ULONG g_pen_status;

ULONG HidExtTouchStatus(void *Handle, USHORT Kind)
{
    if (Handle != g_mouse) return 0;
    if (Kind == RDCH_ST_KIND_PEN) return g_pen_status;
    return RDCH_ST_S_PRESENT | RDCH_ST_S_ACTIVITY_AVAILABLE;
}

static int g_frames, g_frame_fail;
static struct tw_frame g_frame;
void *HidExtI2cFramesStart(void) { return g_frame_fail ? NULL : g_mouse; }
void HidExtTouchFrame(void *Handle, const struct tw_frame *Frame, ULONG Epoch)
{ (void)Epoch; if (Handle == g_mouse) { g_frames++; g_frame = *Frame; } }
void HidExtTouchReset(void *Handle)
{
    (void)Handle;
    g_touch_reset++;
    if (g_touch_state) TouchHostReset(g_touch_state);
}
void HidExtTouchFallback(void *Handle, const HID_MOUSE_LAYOUT *Layout,
                         const HID_MOUSE_LAYOUT *Layout2)
{
    (void)Handle; (void)Layout; (void)Layout2;
    g_touch_fallback++;
}

void *HidExtAdd(UCHAR Kind, const HID_MOUSE_LAYOUT *Layout, HID_LED_FN LedFn, void *LedCtx)
{
    (void)Kind; (void)Layout; (void)LedFn; (void)LedCtx;
    g_ext_add++;
    if (Kind == HID_EXT_KBD) return g_fail_keyboard ? NULL : g_kbd;
    return g_mouse;
}
void *HidExtAddKeyboard(HID_KBD_LED_WRITE Write, void *Ctx)
{
    (void)Write; (void)Ctx;
    return HidExtAdd(HID_EXT_KBD, NULL, NULL, NULL);
}
void HidExtRemove(void *Handle) { (void)Handle; g_ext_remove++; }
void HidExtSecond(void *Handle, const HID_MOUSE_LAYOUT *Layout2) { (void)Handle; (void)Layout2; }
void HidExtReport(void *Handle, const UCHAR *Rep, ULONG Len)
{
    if (Handle == g_kbd && Len == sizeof(g_boot)) {
        g_kbd_reports++;
        UsbMemCpy(g_boot, Rep, Len);
    }
    g_hid_report++;
    g_hid_report_len = Len;
    if (Len != 0) g_hid_report_id = Rep[0];
    if (g_touch_state && Rep[0] != 9 && Rep[0] != 0)
        TouchHostReport(g_touch_state, Rep, Len, OsTimeMs());
}
int HidParseMouse(const UCHAR *Desc, ULONG Len, HID_MOUSE_LAYOUT *Out)
{
    (void)Desc; (void)Len;
    memset(Out, 0, sizeof(*Out));
    Out->Kind = HID_PTR_TOUCHPAD;
    if (g_touch_fixture) {
        Out->Kind = HID_PTR_DIGITIZER;
        Out->UsesIds = 1;
        Out->ReportId = 7;
    }
    return USB_OK;
}
int HidParseMouse2(const UCHAR *Desc, ULONG Len, const HID_MOUSE_LAYOUT *First, HID_MOUSE_LAYOUT *Out)
{
    (void)Desc; (void)Len; (void)First; (void)Out;
    return USB_ERR_STALL;
}
int HidParseKeyboardLayout(const UCHAR *Desc, ULONG Len, HID_KBD_RESULT *Out)
{
    (void)Desc; (void)Len;
    UsbMemSet(Out, 0, sizeof(*Out));
    if (g_fail_keyboard || g_touch_fixture) {
        Out->Layout.Found = 1;
        Out->RoleCount = 1;
        Out->Roles[0].Flags = g_led_only ? HID_KBD_ROLE_LEDS : HID_KBD_ROLE_KEYS;
        return USB_OK;
    }
    return USB_ERR_STALL;
}
int PtpParse(const UCHAR *Desc, ULONG Len, HID_PTP_LAYOUT *Out, PTP_HID_BUTTONS *Buttons)
{
    UsbMemSet(Buttons, 0, sizeof(*Buttons));
    (void)Desc; (void)Len; (void)Out;
    return USB_ERR_STALL;
}
BOOLEAN HidKbdToBootCounted(const HID_KBD_LAYOUT *L, const UCHAR *Rep, ULONG Len,
                           UCHAR *Boot, ULONG *ShortReports)
{
    if (L->Found && Len == 8) {
        UsbMemCpy(Boot, Rep, Len);
        return TRUE;
    }
    if (g_touch_fixture && Len == 2 && Rep[0] == 9) {
        UsbMemSet(Boot, 0, 8);
        Boot[2] = Rep[1];
        if (ShortReports != NULL) ++*ShortReports;
        return TRUE;
    }
    return FALSE;
}
ULONG HidKbdLedReport(const HID_KBD_LAYOUT *L, UCHAR HidLeds, UCHAR *Out, ULONG Max)
{
    if (!L->LedValid || Max < (L->UsesIds ? 2UL : 1UL)) return 0;
    if (L->UsesIds) {
        Out[0] = L->LedId;
        Out[1] = HidLeds;
        return 2;
    }
    Out[0] = HidLeds;
    return 1;
}

/* ------------------------------------------------------------------ */
/* ACPI power and reset fakes, with precision touch pad stubs          */
/* ------------------------------------------------------------------ */
int AcpiInit(void) { return 0; }
const ACPI_TABLE *AcpiTable(int i) { (void)i; return NULL; }
int AmlInit(void) { return 0; }
const char *AmlDevicePath(const UCHAR *b) { (void)b; return ""; }
const char *AmlPciDevicePath(UCHAR b, UCHAR d, UCHAR f)
{ (void)b; (void)d; (void)f; return ""; }
const char *AmlResourcePath(const char *s, const char *n) { (void)s; return n; }
void AmlShutdown(void) { }
void GpioCloseAll(void) { }
BOOLEAN GpioOwnsRange(ULONG b, ULONG n) { (void)b; (void)n; return FALSE; }
void AmlPrepareHid(void) { }

int AmlEvalMethod(const char *p, const char *n, const AML_VAL *a, int c, AML_VAL *o)
{
    (void)a; (void)c;
    memset(o, 0, sizeof(*o));
#ifdef I2C_BUS_FIXTURE
    if (BusTestAml(p, n, o)) return AML_OK;
#endif
    if (!strcmp(n, "_INI")) g_ini_calls++;
    if (!strcmp(n, "_PS3")) {
        if (!strcmp(p, "I2C0")) g_ctrl_power_offs++;
        else {
            g_device_power_offs++;
            g_sleep_at_ps3 = g_sleep_commands;
            g_power_off_at = g_now;
            g_power_off_elapsed = g_now - g_reset_released;
        }
        return AML_OK;
    }
    if (g_block_candidate && !strcmp(p, "DENY")) {
        g_scope_blocked = 1;
        return AML_BLOCKED;
    }
    g_power_calls++;
    if (g_method_delay && strcmp(p, "I2C0") && !strcmp(n, "_PS0")) OsSleepMs(g_method_delay);
    if (strcmp(p, "I2C0") == 0) g_ctrl_power_calls++;
    if (strcmp(p, "I2C0") == 0 && g_ctrl_off && g_power_step == 0) {
        g_ctrl_off = 0;
        g_power_step++;
    }
    if (g_probe_order && strcmp(p, "I2C0") == 0 && g_power_step == 2) g_power_step++;
    if (strcmp(p, "TPD0") == 0 && g_power_step == (g_probe_order ? 5 : 4)) {
        g_power_step++;
        g_acpi_off = 0;
    }
    return AML_OK;
}
int AmlHasObject(const char *p, const char *n)
{
#ifdef I2C_BUS_FIXTURE
    if (!strcmp(p, "TPD0") && !strcmp(n, "_DSM")) return TRUE;
#endif
    return (g_ini_available && !strcmp(n, "_INI")) || strcmp(n, "_PS0") == 0 || (!strcmp(n, "_PS3") && (!strcmp(p, "I2C0") || !strcmp(p, "NACK") || !strcmp(p, "TPD0")));
}
void AmlForEachDevice(AML_DEV_FN f, void *c) { (void)f; (void)c; }
void AmlFree(AML_VAL *v)
{
    g_aml_frees++;
#ifdef I2C_BUS_FIXTURE
    if (v->Kind == AMLV_BUF) OsFree(v->Buf);
    if (v->Kind == AMLV_PKG) OsFree(v->Pkg);
#else
    (void)v;
#endif
}
void AmlSetInt(AML_VAL *v, ULONGLONG n) { (void)v; (void)n; }
BOOLEAN AmlAsInt(const AML_VAL *v, ULONGLONG *n)
{
    if (v->Kind != AMLV_INT) return FALSE;
    *n = v->Int;
    return TRUE;
}
const AML_VAL *AmlPkgElem(const AML_VAL *v, ULONG i) { (void)v; (void)i; return NULL; }
BOOLEAN AmlBeginRestricted(AML_RESTRICTION *scope) { (void)scope; return TRUE; }
BOOLEAN AmlEndRestricted(void)
{
    BOOLEAN blocked = (BOOLEAN)g_scope_blocked;
    g_scope_blocked = 0;
    return blocked;
}
BOOLEAN AmlPciAddress(const char *p, UCHAR *b, UCHAR *d, UCHAR *f)
{ (void)p; (void)b; (void)d; (void)f; return FALSE; }
BOOLEAN AmlStaticCrs(const char *p, AML_CRS *c) { (void)p; (void)c; return FALSE; }
void AmlParseCrs(const AML_VAL *b, AML_CRS *c)
{
    (void)b;
    memset(c, 0, sizeof(*c));
#ifdef I2C_BUS_FIXTURE
    c->NI2c = 1;
    c->I2c[0].Addr = 0x2C;
#endif
}
#ifdef PLAT_I2C_WDM
static BOOLEAN g_gpio_refused;
#endif
BOOLEAN GpioResolvePin(const char *c, ULONG p, GPIO_PIN *g)
{
    (void)c; (void)p; (void)g;
#ifdef PLAT_I2C_WDM
    return (BOOLEAN)!g_gpio_refused;
#else
    return TRUE;
#endif
}
void GpioSet(GPIO_PIN *g, BOOLEAN h)
{
    (void)g;
    g_gpio_calls++;
    g_reset_held = !h;
    if (h) g_reset_released = g_now;
    if (h != (BOOLEAN)((g_gpio_calls - 1) % 2)) g_bad_gpio_level++;
    if ((g_power_step == (g_probe_order ? 3 : 2) && !h) ||
        (g_power_step == (g_probe_order ? 4 : 3) && h == 1)) g_power_step++;
}
int GpioGet(GPIO_PIN *g)
{
    (void)g;
#ifdef I2C_BUS_FIXTURE
    return BusTestGpioLevel;
#else
    return -1;
#endif
}
void PtpInitHid(PTP_STATE *s, const HID_PTP_LAYOUT *l, const PTP_HID_BUTTONS *buttons, LONG type)
{ (void)s; (void)l; (void)buttons; (void)type; }
LONG HidGetField(const UCHAR *r, ULONG l, const HID_FIELD *f, ULONG i)
{
    (void)i;
    return l == 2 && f->Offset == 8 ? r[1] : 0;
}
ULONG PtpModeReport(const HID_PTP_LAYOUT *l, UCHAR *o, ULONG m) { (void)l; (void)o; (void)m; return 0; }
void PtpReport(PTP_STATE *s, const UCHAR *r, ULONG l, void *m) { (void)s; (void)r; (void)l; (void)m; }
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }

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

static ULONG g_console_epoch = 1;

ULONG NtStatusConsoleEpoch(ULONG *Session)
{
    if (Session) *Session = g_console_epoch;
    return g_console_epoch;
}

#ifdef PLAT_HIDI_WDM
BOOLEAN WdmHidPadRouted(void *Context)
{
    (void)Context;
    return TRUE;
}
#endif

void HidExtReportEpoch(void *Handle, const UCHAR *Rep, ULONG Len, ULONG Epoch)
{
    (void)Epoch;
    HidExtReport(Handle, Rep, Len);
}

void PtpReportEpoch(PTP_STATE *State, const UCHAR *Rep, ULONG Len, void *Mouse, ULONG Epoch)
{
    PtpReport(State, Rep, Len, Mouse);
    State->ActivityEpoch = Epoch;
    State->PrevN = Len != 0 && Rep[0] != 0;
}

static void TestStatusRows(void)
{
    static I2C_HID device;
    struct rdch_st_row rows[2];
    ULONG generation;

    chk(NHid == 0, "Status fixture starts with no devices");
    device.TouchOn = 1;
    device.DescriptorTouchKinds = (1 << RDCH_ST_KIND_SCREEN) | (1 << RDCH_ST_KIND_PEN);
    device.Mouse = g_mouse;
    g_pen_status = RDCH_ST_S_PRESENT | RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_PEN_IN_RANGE;
    HidStatusDetected(&device);
    Hids[NHid++] = &device;
    chk(HidiStatusRows(rows, 2) == 2 && rows[0].kind == RDCH_ST_KIND_SCREEN &&
        rows[1].kind == RDCH_ST_KIND_PEN, "combined I2C digitizer publishes screen and pen");
    chk(rows[0].id && rows[0].id == rows[1].id && rows[0].generation &&
        rows[0].generation == rows[1].generation, "combined I2C rows share ID and generation");
    chk((rows[0].state & RDCH_ST_S_ENABLED) && (rows[1].state & RDCH_ST_S_PEN_IN_RANGE),
        "I2C screen is enabled and admitted hover belongs to pen row");
    generation = rows[0].generation;
    device.ResumePending = TRUE;
    chk(HidiStatusRows(rows, 2) == 2 && !(rows[0].state & RDCH_ST_S_ENABLED) &&
        !(rows[1].state & RDCH_ST_S_PEN_IN_RANGE), "suspended I2C digitizer withholds activity");
    HidStatusDetected(&device);
    chk(HidiStatusRows(rows, 2) == 2 && rows[0].generation != generation &&
        rows[0].generation == rows[1].generation, "restart advances both I2C row generations");
    device.ResumePending = FALSE;
    device.TouchManualOff = TRUE;
    device.TouchOn = FALSE;
    chk(HidiStatusRows(rows, 2) == 2 &&
        (rows[0].reason & RDCH_ST_R_MANUAL_OFF) && !(rows[0].state & RDCH_ST_S_ENABLED) &&
        (rows[1].reason & RDCH_ST_R_MANUAL_OFF) && !(rows[1].state & RDCH_ST_S_ENABLED),
        "I2C disabled setting publishes manual off for both kinds");
    device.HasMouse = TRUE;
    device.ML.Kind = HID_PTR_DIGITIZER;
    device.ML.App = 0x000D0002;
    chk(HidiStatusRows(rows, 2) == 2 &&
        (rows[0].reason & RDCH_ST_R_MANUAL_OFF) && !(rows[0].state & RDCH_ST_S_ENABLED) &&
        !(rows[1].reason & (RDCH_ST_R_MANUAL_OFF | RDCH_ST_R_ACTIVITY_UNAVAILABLE)) &&
        (rows[1].state & (RDCH_ST_S_ENABLED | RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_PEN_IN_RANGE)) ==
        (RDCH_ST_S_ENABLED | RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_PEN_IN_RANGE),
        "I2C disabled setting publishes activity for the routed legacy pen");
    Hids[--NHid] = NULL;
    g_pen_status = 0;
}

static void TestLegacyPadActivity(void)
{
    static I2C_HID device;
    static PTP_STATE pad;
    struct rdch_st_row row;
    const UCHAR down[] = {3, 0, 1}, lift[] = {3, 0, 0};

    device.PtpOn = 1;
    device.Ptp = &pad;
    device.Mouse = g_mouse;
    HidStatusDetected(&device);
    Hids[NHid++] = &device;
    Report(&device, down, sizeof(down));
    chk(HidiStatusRows(&row, 1) == 1 &&
        (row.state & (RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING)) ==
        (RDCH_ST_S_ACTIVITY_AVAILABLE | RDCH_ST_S_TOUCHING), "legacy I2C PTP down publishes activity");
    Report(&device, lift, sizeof(lift));
    chk(HidiStatusRows(&row, 1) == 1 && !(row.state & RDCH_ST_S_TOUCHING),
        "legacy I2C PTP lift clears activity");
    Hids[--NHid] = NULL;
}

static UCHAR PadTypeReplyId;
static int ReadPadTypeFixture(I2C_TARGET *target, BOOLEAN fast, const UCHAR *out, ULONG outLen,
                              UCHAR *in, ULONG inLen)
{
    static const UCHAR command[] = { 0x05, 0, 0x3f, 0x02, 0x10, 0x06, 0 };

    (void)target; (void)fast;
    if (outLen != sizeof(command) || memcmp(out, command, sizeof(command)) || inLen != 5)
        return I2C_ERR;
    in[0] = 5;
    in[1] = 0;
    in[2] = PadTypeReplyId;
    in[3] = 10;
    in[4] = 2;
    return I2C_OK;
}

static void TestPadType(void)
{
    I2C_BUS bus;
    I2C_HID hid;
    PTP_HID_BUTTONS buttons;

    UsbMemSet(&bus, 0, sizeof(bus));
    UsbMemSet(&hid, 0, sizeof(hid));
    UsbMemSet(&buttons, 0, sizeof(buttons));
    bus.WriteRead = ReadPadTypeFixture;
    Bus = &bus;
    hid.CmdReg = 5;
    hid.DataReg = 6;
    buttons.PadType.Valid = 1;
    buttons.PadType.ReportId = 0x10;
    buttons.PadType.Size = 8;
    buttons.PadType.Offset = 8;
    buttons.PadTypeBits = 16;
    PadTypeReplyId = 0x10;
    chk(ReadPadType(&hid, &buttons) == 2, "PTP Pad Type reads an extended feature report ID");
    PadTypeReplyId = 0x11;
    chk(ReadPadType(&hid, &buttons) == 0, "PTP Pad Type ignores a reply with a different report ID");
    Bus = NULL;
}

static int CountCtrls(void)
{
    UCHAR kind; char n[64], d[128]; int i, c = 0;
    for (i = 0; I2cHidInfo(i, &kind, n, sizeof(n), d, sizeof(d)); i++)
        if (kind == 1) c++;
    return c;
}

static int CountHids(void)
{
    UCHAR kind; char n[64], d[128]; int i, c = 0;
    for (i = 0; I2cHidInfo(i, &kind, n, sizeof(n), d, sizeof(d)); i++)
        if (kind == 2) c++;
    return c;
}


/* Build a retained target for scenarios that start after discovery. */
static I2C_TARGET *RetainedTarget(DW_CTRL *Ctrl, UCHAR Address, const I2C_CAND *Candidate)
{
    I2C_TARGET *t = (I2C_TARGET *)OsAlloc(sizeof(*t));

    if (t == NULL) abort();
    t->Ctrl = Ctrl;
    t->Addr = Address;
    t->Candidate = Candidate;
    t->Attached = TRUE;
    BusReference();
    return t;
}

static void Framing(void)
{
    I2C_HID h;
    UCHAR frame[] = { 0x05, 0x00, 0x07, 0xAB, 0xCD, 0x00 };
    int before = g_hid_report;

    UsbMemSet(&h, 0, sizeof(h));
    SetDescriptor(&h, g_desc);
    chk(h.RdReg == 0x20 && h.InReg == 0x04,
        "framing: descriptor decodes distinct report descriptor and input registers");

    h.Mouse = g_mouse;
    h.ML.UsesIds = 1;
    h.ML.ReportId = 7;
    Report(&h, frame, sizeof(frame));
    chk(g_hid_report == before + 1 && g_hid_report_len == 3 && g_hid_report_id == 7,
        "framing: dispatch keeps the ID and strips the length word and trailing padding");

    before = g_hid_report;
    frame[2] = 8;
    Report(&h, frame, sizeof(frame));
    chk(g_hid_report == before && h.Errors == 0,
        "framing: another report ID is ignored without a framing error");

    frame[2] = 7;
    frame[1] = 1;
    Report(&h, frame, sizeof(frame));
    chk(g_hid_report == before && h.Errors == 1,
        "framing: the high length byte counts toward the transfer bound");

    frame[1] = 0;
    Report(&h, frame, sizeof(frame) - 2);
    chk(g_hid_report == before && h.Errors == 2,
        "framing: a short read cannot supply the announced payload");

    frame[0] = 2;
    Report(&h, frame, sizeof(frame));
    chk(g_hid_report == before && h.Errors == 3,
        "framing: a length word without payload is rejected");
}

static void CompositeKeyboard(void)
{
    I2C_HID h;
    static const UCHAR frame[] = { 10, 0, 0x02, 0, 0x1B, 0x23, 0, 0, 0, 0 };
    int reports = g_hid_report, kbd_reports = g_kbd_reports;

    UsbMemSet(&h, 0, sizeof(h));
    h.HasMouse = h.HasKbd = h.KL.Found = 1;
    h.ML.UsesIds = 1;
    h.ML.ReportId = 7;
    chk(Attach(&h) && h.Mouse == g_mouse && h.Kbd == g_kbd,
        "composite report: mouse and keyboard attach to separate handles");
    Report(&h, frame, sizeof(frame));
    chk(g_hid_report == reports + 1 && g_kbd_reports == kbd_reports + 1 &&
        !memcmp(g_boot, frame + 2, sizeof(g_boot)),
        "composite report: boot bytes reach the keyboard handle");
    ReleaseInput(&h);
}

static int DeadRead, DeadCollect, DeadAsserted;

static int DeadState_ = I2C_OK;
static int DeadState(I2C_TARGET *Target) { (void)Target; return DeadState_; }
static int DeadGpio(I2C_TARGET *Target, I2C_GPIO_OP Op, BOOLEAN *Value)
{
    (void)Target; (void)Op;
    *Value = (BOOLEAN)DeadAsserted;
    return I2C_OK;
}
static int DeadPoll(I2C_TARGET *Target, I2C_POLL_OP Op, UCHAR *Buf, ULONG Len)
{
    (void)Target; (void)Buf; (void)Len;
    if (Op == I2C_POLL_COLLECT) return DeadCollect;
    return DeadRead;
}

/* a held key when the device stops answering, or finishes a reset */
static void KeyboardLost(void)
{
    I2C_HID h;
    I2C_BUS dead;
    static const UCHAR down[10] = { 10, 0, 0x02, 0, 0x1B };
    static const UCHAR none[8] = { 0 };
    static const UCHAR empty[2] = { 0 };
    static const UCHAR idle[2] = { 0xFF, 0xFF };
    static const UCHAR broken[2] = { 2, 0 };
    int i, before;

    UsbMemSet(&h, 0, sizeof(h));
    UsbMemSet(&dead, 0, sizeof(dead));
    dead.State = DeadState;
    dead.Gpio = DeadGpio;
    dead.Poll = DeadPoll;
    h.HasKbd = h.KL.Found = 1;
    h.Kbd = g_kbd;
    Bus = &dead;
    Hids[0] = &h;
    NHid = 1;
    Report(&h, down, sizeof(down));
    before = g_kbd_reports;
    DeadCollect = I2C_IDLE;
    DeadRead = I2C_ERR;
    DeadAsserted = 1;
    for (i = 0; i < KBD_RELEASE_ERRORS - 1; i++) {
        I2cHidService();
        g_now += 40;
    }
    chk(g_kbd_reports == before && h.Errors == KBD_RELEASE_ERRORS - 1,
        "lost keyboard: a few failed reads keep the key held");
    I2cHidService();
    g_now += 40;
    chk(g_kbd_reports == before + 1 && !memcmp(g_boot, none, sizeof(none)),
        "lost keyboard: repeated failed reads release every key");
    for (i = 0; i < 30; i++) {
        I2cHidService();
        g_now += 40;
    }
    chk(g_kbd_reports == before + 1, "lost keyboard: released once while it stays silent");
    h.RetryAt = h.Errors = 0;
    Report(&h, down, sizeof(down));
    chk(g_kbd_reports == before + 2 && g_boot[2] == 0x1B,
        "lost keyboard: a key still down returns with the next report");

    /* the same when the failures come from a transfer that was still under way */
    h.Errors = 0;
    DeadAsserted = 0;
    DeadCollect = I2C_ERR;
    before = g_kbd_reports;
    for (i = 0; i < KBD_RELEASE_ERRORS; i++) {
        I2cHidService();
        g_now += 40;
    }
    chk(g_kbd_reports == before + 1 && !memcmp(g_boot, none, sizeof(none)),
        "lost keyboard: failed pending transfers release every key");
    Report(&h, down, sizeof(down));

    h.ResetPending = 1;
    h.ResetStarted = OsTimeMs();
    before = g_kbd_reports;
    Report(&h, empty, sizeof(empty));
    chk(g_kbd_reports == before + 1 && !memcmp(g_boot, none, sizeof(none)),
        "keyboard reset: its completion releases every key");
    Report(&h, down, sizeof(down));
    before = g_kbd_reports;
    h.Signalled = FALSE;
    Report(&h, empty, sizeof(empty));
    chk(g_kbd_reports == before && g_boot[2] == 0x1B,
        "keyboard reset: an empty read without a reset keeps the key held");
    h.Signalled = TRUE;
    Report(&h, empty, sizeof(empty));
    chk(g_kbd_reports == before + 1 && !memcmp(g_boot, none, sizeof(none)),
        "keyboard reset: a reset the device signals by itself releases every key");
    h.Signalled = FALSE;

    /* the same report a hundred times and more, then a reset with the key still held */
    for (i = 0; i < 102; i++) Report(&h, down, sizeof(down));
    h.Signalled = TRUE;
    Report(&h, empty, sizeof(empty));
    before = g_kbd_reports;
    Report(&h, down, sizeof(down));
    chk(g_kbd_reports == before + 1 && g_boot[2] == 0x1B,
        "keyboard reset: a key still down returns although its report repeats");
    h.Signalled = FALSE;

    Report(&h, down, sizeof(down));
    before = g_kbd_reports;
    for (i = 0; i < KBD_RELEASE_ERRORS; i++) Report(&h, broken, sizeof(broken));
    chk(g_kbd_reports == before + 1 && !memcmp(g_boot, none, sizeof(none)),
        "lost keyboard: a run of broken frames releases every key");

    Report(&h, down, sizeof(down));
    before = g_kbd_reports;
    for (i = 0; i < KBD_RELEASE_ERRORS; i++) {
        Report(&h, broken, sizeof(broken));
        Report(&h, i & 1 ? idle : empty, sizeof(idle));
        h.Signalled = FALSE;
    }
    chk(g_kbd_reports == before,
        "lost keyboard: broken frames between good ones keep the key held");

    Report(&h, down, sizeof(down));
    DeadState_ = I2C_NOT_READY;
    before = g_kbd_reports;
    for (i = 0; i < KBD_RELEASE_ERRORS + 4; i++) {
        I2cHidService();
        g_now += 40;
    }
    chk(g_kbd_reports == before + 1 && !memcmp(g_boot, none, sizeof(none)),
        "lost keyboard: a controller that stays away releases every key once");
    DeadState_ = I2C_OK;
    NHid = 0;
    Hids[0] = NULL;
    Bus = NULL;
}

static int ModeResult, ModeWrites, TouchIrq, TouchReads, TouchBusUnavailable;
static const UCHAR *TouchFrameData;
static ULONG TouchFrameLength;
static UCHAR ModePacket[12];
static ULONG ModeLength;

static int ModeWrite(I2C_TARGET *Target, const UCHAR *Buf, ULONG Len)
{
    (void)Target;
    if (Len < 4 || Buf[3] != 3) return I2C_OK;
    ModeWrites++;
    ModeLength = Len;
    if (Len <= sizeof(ModePacket)) UsbMemCpy(ModePacket, Buf, Len);
    return ModeResult;
}

static int TouchBusRead(I2C_TARGET *Target, BOOLEAN Fast, UCHAR *Buf, ULONG Len)
{
    (void)Target; (void)Fast;
    UsbMemSet(Buf, 0, Len);
    if (TouchFrameData && TouchFrameLength <= Len)
        UsbMemCpy(Buf, TouchFrameData, TouchFrameLength);
    TouchReads++;
    return I2C_OK;
}

static int TouchBusGpio(I2C_TARGET *Target, I2C_GPIO_OP Op, BOOLEAN *Value)
{
    (void)Target; (void)Op;
    if (TouchIrq < 0) return I2C_NO_TARGET;
    *Value = (BOOLEAN)TouchIrq;
    return I2C_OK;
}

static int TouchBusState(I2C_TARGET *Target)
{
    (void)Target;
    return TouchBusUnavailable ? I2C_NOT_READY : I2C_OK;
}

static int TouchBusPoll(I2C_TARGET *Target, I2C_POLL_OP Op, UCHAR *Buf, ULONG Len)
{
    if (Op != I2C_POLL_START) return I2C_IDLE;
    return TouchBusRead(Target, FALSE, Buf, Len);
}

static void TouchSink(void *Context, const struct touchhost_event *Event)
{
    (void)Context;
    if (Event->kind == TOUCHHOST_POINTER) g_touch_buttons = Event->data.pointer.buttons;
}

static void TouchServiceFrame(I2C_HID *h, const UCHAR *Frame, ULONG Length)
{
    TouchFrameData = Frame;
    TouchFrameLength = Length;
    h->NextPoll = OsTimeMs();
    I2cHidService();
    TouchFrameData = NULL;
}

static int ModeWriteRead(I2C_TARGET *Target, BOOLEAN Fast, const UCHAR *Out, ULONG OutLen,
                         UCHAR *In, ULONG InLen)
{
    (void)Out; (void)OutLen;
    return TouchBusRead(Target, Fast, In, InLen);
}

static void TouchResetService(I2C_HID *h)
{
    static const UCHAR finger[26] = { 26, 0, 1, 7, 1, 0xe8, 3, 0xd0, 7 };
    static const UCHAR lift[26] = { 26, 0, 1 };
    static const UCHAR pen[] = { 10, 0, 5, 0x11, 30, 0, 60, 0, 0, 1 };
    UCHAR desc[sizeof(mt_report_desc) + sizeof(pen_report_desc)], mode[8], id, kind;
    UCHAR down[sizeof(finger)];
    char name[64], detail[256];
    int wired, writes, resets, i, reads;

    UsbMemCpy(down, finger, sizeof(down));
    down[25] = 1;
    UsbMemCpy(desc, mt_report_desc, sizeof(mt_report_desc));
    UsbMemCpy(desc + sizeof(mt_report_desc), pen_report_desc, sizeof(pen_report_desc));
    g_touch_state = OsAlloc(TouchHostSize());
    if (!g_touch_state) {
        chk(0, "touch service: allocates a gesture host");
        return;
    }
    chk(TouchHostInit(g_touch_state, desc, sizeof(desc), NULL, TouchSink, NULL,
                      mode, sizeof(mode), &id) > 0, "touch service: parses screen and pen");
    h->ReadLen = sizeof(down);
    Hids[NHid++] = h;
    chk(I2cHidDeviceInfo(NHid - 1, &kind, name, sizeof(name), detail, sizeof(detail)) &&
        !strncmp(name, "I2C touch screen", 16), "touch Info: names the screen on a combined device");
    for (wired = 0; wired <= 1; wired++) {
        TouchIrq = wired ? 1 : -1;
        TouchServiceFrame(h, down, sizeof(down));
        OsSleepMs(50);
        TouchServiceFrame(h, lift, sizeof(lift));
        chk(g_touch_buttons == 1, "touch service: tap leaves a button held");
        reads = TouchReads;
        writes = ModeWrites;
        resets = g_touch_reset;
        TouchServiceFrame(h, NULL, 0);
        chk(TouchReads == reads + 1 && g_touch_buttons == 1 &&
            ModeWrites == writes && g_touch_reset == resets,
            "touch service: zero length leaves the held tap and mode alone");

        chk(StartReset(h) == I2C_OK, "touch service: host issues RESET");
        ModeResult = I2C_NOT_READY;
        TouchServiceFrame(h, NULL, 0);
        chk(!g_touch_buttons && h->TouchOn && !h->ResetPending &&
            ModeWrites == writes + 1 && g_touch_reset == resets + 1,
            "touch service: completion releases tap and transient mode failure retains touch");
        if (wired) TouchIrq = 0;
        ModeResult = I2C_OK;
        TouchServiceFrame(h, NULL, 0);
        chk(h->TouchOn && !h->TouchModeAttempts && ModeWrites == writes + 2 &&
            g_touch_reset == resets + 1, "touch service: next pass restores mode even with quiet IRQ");

        TouchIrq = wired ? 1 : -1;
        TouchServiceFrame(h, pen, sizeof(pen));
        chk(g_touch_buttons == 1, "touch service: pen takes over after touch");
        TouchServiceFrame(h, NULL, 0);
        chk(g_touch_buttons == 1 && ModeWrites == writes + 2 && g_touch_reset == resets + 1,
            "touch service: empty poll leaves the new collection alone");
        chk(StartReset(h) == I2C_OK, "touch service: host issues RESET with missing completion");
        OsSleepMs(1001);
        TouchServiceFrame(h, NULL, 0);
        chk(!h->ResetPending && g_touch_buttons == 1 && ModeWrites == writes + 2 &&
            g_touch_reset == resets + 1, "touch service: expires a lost reset");
        TouchHostReset(g_touch_state);
    }

    writes = ModeWrites;
    ModeResult = I2C_NOT_READY;
    chk(StartReset(h) == I2C_OK, "touch service: host starts reset before sustained mode failure");
    TouchServiceFrame(h, NULL, 0);
    for (i = 1; i < 7; i++) TouchServiceFrame(h, NULL, 0);
    chk(h->TouchOn && ModeWrites == writes + 7, "touch service: retains touch for seven transient failures");
    TouchServiceFrame(h, NULL, 0);
    TouchServiceFrame(h, NULL, 0);
    chk(!h->TouchOn && !h->TouchModeAttempts && ModeWrites == writes + 8,
        "touch service: eighth failure falls back and stops the writes");

    {
        /* the device reports through its mouse collection although touch mode is set: it lost the
           mode. The mode is sent again once, then the mouse path takes over. */
        static const UCHAR mouse_report[] = { 5, 0, 5, 0, 0 };
        HID_MOUSE_LAYOUT saved_ml = h->ML;
        UCHAR saved_has = h->HasMouse;
        int saved_result = ModeResult;
        int reports;
        h->TouchOn = 1; h->HasMouse = 1; h->ML.Kind = 0; h->ML.UsesIds = 1; h->ML.ReportId = 5;
        h->TouchModeResent = 0; ModeResult = I2C_OK;
        writes = ModeWrites;
        TouchServiceFrame(h, mouse_report, sizeof(mouse_report));
        chk(h->TouchOn && ModeWrites == writes + 1 && h->TouchModeResent,
            "touch service: a mouse collection report in touch mode sends the mode again once");
        TouchServiceFrame(h, mouse_report, sizeof(mouse_report));
        chk(h->TouchOn && ModeWrites == writes + 1,
            "touch service: mouse collection reports within the grace period are dropped");
        OsSleepMs(250);
        reports = g_hid_report;
        TouchServiceFrame(h, mouse_report, sizeof(mouse_report));
        chk(g_hid_report == reports + 1 && g_hid_report_id == 5,
            "touch service: the triggering report is delivered to the mouse path after the fallback");
        chk(!h->TouchOn && ModeWrites == writes + 1,
            "touch service: mouse collection reports after the grace period fall back to the mouse path");
        {
            /* the second collection (ML2) triggers the check by its own id; a digitizer layout with
               a matching id does not */
            static const UCHAR ml2_report[] = { 5, 0, 6, 0, 0 };
            static const UCHAR dig_report[] = { 5, 0, 7, 0, 0 };
            HID_MOUSE_LAYOUT saved2 = h->ML2;
            UCHAR saved_has2 = h->HasMouse2;
            h->TouchOn = 1; h->TouchModeResent = 0; h->TouchModeAttempts = 0;
            h->ML.ReportId = 7; h->ML.Kind = HID_PTR_DIGITIZER;   /* the id 7 report: digitizer layout, matching id */
            h->HasMouse2 = 1; h->ML2.Kind = 0; h->ML2.UsesIds = 1; h->ML2.ReportId = 6;
            writes = ModeWrites;
            TouchServiceFrame(h, dig_report, sizeof(dig_report));
            chk(h->TouchOn && ModeWrites == writes && !h->TouchModeResent,
                "touch service: a digitizer layout with a matching id is not mode loss");
            TouchServiceFrame(h, ml2_report, sizeof(ml2_report));
            chk(h->TouchOn && ModeWrites == writes + 1 && h->TouchModeResent,
                "touch service: a report of the second mouse collection sends the mode again");
            h->ML2 = saved2; h->HasMouse2 = saved_has2; h->ML.Kind = 0; h->ML.ReportId = 5;
        }
        h->HasMouse = saved_has; h->ML = saved_ml; h->TouchModeResent = 0; ModeResult = saved_result;
    }

    h->TouchOn = 1;
    chk(StartReset(h) == I2C_OK, "touch service: host starts reset before bus goes unavailable");
    TouchServiceFrame(h, NULL, 0);
    TouchBusUnavailable = 1;
    writes = ModeWrites;
    for (i = 1; i < 20; i++) TouchServiceFrame(h, NULL, 0);
    chk(h->TouchOn && h->TouchModeAttempts && ModeWrites == writes,
        "touch service: service passes do not use up the budget while the bus is unavailable");
    OsSleepMs(2001);
    TouchServiceFrame(h, NULL, 0);
    chk(!h->TouchOn && !h->TouchModeAttempts && ModeWrites == writes,
        "touch service: the time budget ends the wait while the bus is unavailable");
    TouchBusUnavailable = 0;

    h->ML.App = 0x000D0002;
    chk(I2cHidDeviceInfo(NHid - 1, &kind, name, sizeof(name), detail, sizeof(detail)) &&
        !strncmp(name, "I2C pen", 7), "touch Info: names a legacy pen");
    chk(TouchHostInit(g_touch_state, pen_report_desc, sizeof(pen_report_desc), NULL,
                      TouchSink, NULL, mode, sizeof(mode), &id) == TOUCHHOST_NOMODE,
        "touch service: parses the pen-only descriptor");
    h->TouchOn = 1;
    chk(I2cHidDeviceInfo(NHid - 1, &kind, name, sizeof(name), detail, sizeof(detail)) &&
        !strncmp(name, "I2C pen", 7), "touch Info: names a translated pen");
    Hids[--NHid] = NULL;
    OsFree(g_touch_state);
    g_touch_state = NULL;
    TouchIrq = -1;
}

static void TouchModeTransport(void)
{
    static const UCHAR expected[] = { 0x22, 0, 0x33, 3, 0x23, 0, 5, 0, 3, 2, 0 };
    static const UCHAR empty[] = { 0, 0 };
    static const UCHAR screen[] = { 4, 0, 1, 0xAA };
    static const UCHAR legacy[] = { 4, 0, 7, 0xBB };
    static const UCHAR keyboard[] = { 4, 0, 9, 4 };
    I2C_BUS bus;
    const I2C_BUS *saved = Bus;
    I2C_HID h;
    int before, attempt;
    char detail[192];

    UsbMemSet(&bus, 0, sizeof(bus));
    bus.Write = ModeWrite;
    bus.Read = TouchBusRead;
    bus.WriteRead = ModeWriteRead;
    bus.Poll = TouchBusPoll;
    bus.Gpio = TouchBusGpio;
    bus.State = TouchBusState;
    TouchIrq = -1;
    Bus = &bus;
    g_touch_fixture = 1;
    for (attempt = 0; attempt < 2; attempt++) {
        UsbMemSet(&h, 0, sizeof(h));
        strcpy(h.Name, "fixture");
        h.RdLen = 1;
        h.CmdReg = 0x22;
        h.DataReg = 0x23;
        ModeResult = attempt ? I2C_ERR : I2C_OK;
        ModeWrites = 0;
        chk(HidStart(&h) == I2C_OK && ModeWrites == 1 &&
            ModeLength == sizeof(expected) && !UsbMemCmp(ModePacket, expected, sizeof(expected)),
            "touch transport: SET_REPORT carries the feature ID, length and payload");
        chk(h.TouchOn == !attempt && Attach(&h), "touch transport: mode failure retains the legacy pointer");
        before = g_hid_report;
        Report(&h, screen, sizeof(screen));
        chk(g_hid_report == before + !attempt &&
            (attempt || (g_hid_report_id == 1 && g_hid_report_len == 2)),
            "touch transport: touch ID bypasses the legacy pointer filter only after the switch");
        before = g_hid_report;
        Report(&h, legacy, sizeof(legacy));
        chk(g_hid_report == before + 1 && g_hid_report_id == 7,
            "touch transport: legacy ID is passed through to the selected consumer");
        before = g_hid_report;
        Report(&h, keyboard, sizeof(keyboard));
        chk(g_hid_report == before + (attempt ? 1 : 2) && g_hid_report_len == 8 &&
            g_hid_report_id == 0, "touch transport: the physical keyboard keeps its boot dispatch");
        if (!attempt) {
            Hids[NHid++] = &h;
            chk(I2cHidDescribeDevice(NHid - 1, detail, sizeof(detail)) > 0 &&
                strstr(detail, "shortkbd=1") != NULL,
                "touch transport: device diagnostics expose the raw short keyboard report count");
            Hids[--NHid] = NULL;
            chk(!strcmp(g_start_log, "i2c: fixture: touch screen (5 contacts), engine host\n"),
                "touch transport: startup logs the approved line and contact count");
            Report(&h, empty, sizeof(empty));
            chk(g_touch_reset == 0 && ModeWrites == 1, "touch transport: empty poll never resets the host");
            chk(!h.ResetPending && StartReset(&h) == I2C_OK, "touch transport: reset sent by host");
            Report(&h, empty, sizeof(empty));
            chk(g_touch_reset == 1 && h.TouchOn && ModeWrites == 2 &&
                ModeLength == sizeof(expected) && !UsbMemCmp(ModePacket, expected, sizeof(expected)),
                "touch transport: reset releases input and restores Device Mode");
            ModeResult = I2C_ERR;
            chk(StartReset(&h) == I2C_OK, "touch transport: reset sent before permanent mode failure");
            Report(&h, empty, sizeof(empty));
            chk(g_touch_reset == 2 && ModeWrites == 3 && !h.TouchOn && g_touch_fallback == 1,
                "touch transport: reset mode failure drops the host");
            before = g_hid_report;
            Report(&h, screen, sizeof(screen));
            Report(&h, legacy, sizeof(legacy));
            chk(g_hid_report == before + 1 && g_hid_report_id == 7,
                "touch transport: reset fallback filters reports through the legacy layout");
            h.TouchOn = 1;
            ModeResult = I2C_OK;
            TouchResetService(&h);
        }
        ReleaseInput(&h);
    }
    UsbMemSet(&h, 0, sizeof(h));
    h.RdLen = 1;
    h.CmdReg = 0x22;
    h.DataReg = 0x23;
    ModeResult = I2C_NOT_READY;
    chk(HidStart(&h) == I2C_NOT_READY && !h.Mouse && !h.TouchOn,
        "touch transport: temporary mode failure defers start");
    UsbMemSet(&h, 0, sizeof(h));
    h.RdLen = 1;
    h.CmdReg = 0x22;
    h.DataReg = 0x23;
    ModeResult = I2C_OK;
    g_led_only = 1;
    chk(HidStart(&h) == I2C_OK && Attach(&h) && !h.HasKbd && h.Kbd == NULL,
        "touch transport: LED-only role does not claim a keyboard");
    ReleaseInput(&h);
    g_led_only = 0;
    g_touch_fixture = 0;
    Bus = saved;
}


static int g_mode_inventory, g_mode_declared, g_mode_fallback;

static int ModeInventory(int *controllers, int *candidates, BOOLEAN *fallback)
{
    g_mode_inventory++;
    *controllers = *candidates = 1;
    *fallback = TRUE;
    return I2C_OK;
}

static int ModeOpen(int controller, int candidate, UCHAR address,
                    I2C_TARGET **target, I2C_TARGET_INFO *info)
{
    (void)controller; (void)address; (void)info;
    *target = NULL;
    if (candidate >= I2C_PROTOCOL) return I2C_NO_TARGET;       /* no protocol node */
    if (candidate == I2C_FALLBACK) g_mode_fallback++;
    else g_mode_declared++;
    return I2C_NO_TARGET;
}

static void TestHidModes(void)
{
    I2C_BUS interface = I2cControllerBus;

    interface.Inventory = ModeInventory;
    interface.Open = ModeOpen;
    g_hidi_mode = 0;
    I2cHidStart(&interface);
    I2cHidStart(&interface);
    chk(g_mode_logs == 1 && g_mode_inventory == 0 && NHid == 0,
        "legacy I2cHid 0 logs once and skips inventory");
    g_hidi_mode = 2;
    chk(I2cHidStart(&interface) == I2C_OK && g_mode_declared == 1 && !g_mode_fallback,
        "legacy I2cHid 2 tries declared candidates only");
    g_hidi_mode = 1;
    chk(I2cHidStart(&interface) == I2C_OK && g_mode_declared == 2 && g_mode_fallback > 0,
        "legacy I2cHid 1 can use the advertised fallback");
    Bus = NULL;
}

static void KeyboardLog(char *Text, int Space, UCHAR Mod, UCHAR Key)
{
    I2C_HID h;
    UCHAR frame[10] = { sizeof(frame) };
    int i, before = g_hid_report;

    UsbMemSet(&h, 0, sizeof(h));
    strcpy(h.Name, "keyboard");
    h.Kbd = &h;
    h.HasKbd = h.KL.Found = 1;
    frame[2] = Mod;
    frame[4] = Key;
    LogLevel = LOG_TRACE;
    LogText = Text;
    LogSpace = Space;
    Report(&h, frame, sizeof(frame));
    Report(&h, frame, sizeof(frame));    /* firmware can resend the held report */
    frame[2] = frame[4] = 0;
    Report(&h, frame, sizeof(frame));
    LogText = NULL;
    chk(Text[0] == 0, "keyboard trace: no live I2C report length or payload");
    chk(g_hid_report == before + 3 && g_hid_report_len == 8,
        "keyboard trace: framed input reached the keyboard dispatch");

    frame[2] = Mod;
    frame[4] = Key;
    for (i = 0; i < 100; i++) Report(&h, frame, sizeof(frame));
    before = g_hid_report;
    Text[0] = 0;
    LogText = Text;
    LogSpace = Space;
    Report(&h, frame, sizeof(frame));
    LogText = NULL;
    chk(Text[0] == 0, "keyboard trace: no I2C repetition notice");
    chk(h.Repeats && g_hid_report == before,
        "keyboard trace: firmware duplicates are still suppressed");
}

static unsigned LedWrites;
static int LedWriteResult;
static ULONG LedLength;
static UCHAR LedWire[24];

static int CaptureLedWrite(I2C_TARGET *Target, const UCHAR *Bytes, ULONG Length)
{
    (void)Target;
    LedWrites++;
    LedLength = Length;
    if (Length <= sizeof(LedWire)) memcpy(LedWire, Bytes, Length);
    return LedWriteResult;
}

static void TestLedOutput(void)
{
    static const UCHAR plain[] = {0x34, 0x12, 3, 0, 5};
    static const UCHAR withId[] = {0x34, 0x12, 4, 0, 7, 5};
    const I2C_BUS *saved = Bus;
    I2C_BUS bus;
    I2C_HID h;

    memset(&bus, 0, sizeof(bus));
    memset(&h, 0, sizeof(h));
    bus.Write = CaptureLedWrite;
    Bus = &bus;
    h.OutReg = 0x1234;
    h.KL.LedValid = 1;

    LedWrites = 0;
    LedWriteResult = I2C_OK;
    chk(LedOut(&h, 5) == I2C_ERR && LedWrites == 0,
        "LED output refuses zero MaxOut");
    h.MaxOut = sizeof(plain) - 3;
    chk(LedOut(&h, 5) == I2C_ERR && LedWrites == 0,
        "LED output refuses a limit one byte short");
    h.OutReg = 0;
    h.MaxOut = 0;
    chk(LedOut(&h, 5) == I2C_ERR && LedWrites == 0,
        "LED output refuses an absent output and command register");
    h.OutReg = 0x1234;
    h.MaxOut = sizeof(plain) - 2;
    h.KL.LedValid = 0;
    chk(LedOut(&h, 5) == I2C_ERR && LedWrites == 0,
        "LED output refuses a zero report length");
    h.KL.LedValid = 1;
    chk(LedOut(&h, 5) == I2C_OK && LedWrites == 1 &&
        LedLength == sizeof(plain) && !memcmp(LedWire, plain, sizeof(plain)),
        "LED output at the limit preserves bytes without a report ID");

    h.KL.UsesIds = 1;
    h.KL.LedId = 7;
    chk(LedOut(&h, 5) == I2C_ERR && LedWrites == 1,
        "LED output counts the report ID against the limit");
    h.MaxOut = sizeof(withId) - 2;
    chk(LedOut(&h, 5) == I2C_OK && LedWrites == 2 &&
        LedLength == sizeof(withId) && !memcmp(LedWire, withId, sizeof(withId)),
        "LED output at the limit preserves bytes with a report ID");
    LedWriteResult = I2C_NOT_READY;
    chk(LedOut(&h, 5) == I2C_NOT_READY && LedWrites == 3,
        "LED output preserves transport failure for the LED service");
    Bus = saved;
}

static void TestLedCommand(void)
{
    static const UCHAR plain[] = {0x78, 0x56, 0x20, 3, 0xbc, 0x9a, 3, 0, 5};
    static const UCHAR shortId[] = {0x78, 0x56, 0x27, 3, 0xbc, 0x9a, 4, 0, 7, 5};
    static const UCHAR longId[] = {0x78, 0x56, 0x2f, 3, 0x0f, 0xbc, 0x9a, 4, 0, 0x0f, 5};
    static const UCHAR oversized[72] = {0};
    const I2C_BUS *saved = Bus;
    I2C_BUS bus;
    I2C_HID h;

    memset(&bus, 0, sizeof(bus));
    memset(&h, 0, sizeof(h));
    bus.Write = CaptureLedWrite;
    Bus = &bus;
    h.KL.LedValid = 1;

    LedWrites = 0;
    LedWriteResult = I2C_OK;
    h.DataReg = 0x9abc;
    chk(LedOut(&h, 5) == I2C_ERR && LedWrites == 0,
        "LED command refuses an absent command register");
    h.CmdReg = 0x5678;
    h.DataReg = 0;
    chk(LedOut(&h, 5) == I2C_ERR && LedWrites == 0,
        "LED command refuses an absent data register");
    h.DataReg = 0x9abc;
    h.KL.LedValid = 0;
    chk(LedOut(&h, 5) == I2C_ERR && LedWrites == 0,
        "LED command refuses an empty report");
    h.KL.LedValid = 1;
    chk(LedOut(&h, 5) == I2C_OK && LedWrites == 1 &&
        LedLength == sizeof(plain) && !memcmp(LedWire, plain, sizeof(plain)),
        "LED command sends exact unnumbered report bytes");

    h.KL.UsesIds = 1;
    h.KL.LedId = 7;
    chk(LedOut(&h, 5) == I2C_OK && LedWrites == 2 &&
        LedLength == sizeof(shortId) && !memcmp(LedWire, shortId, sizeof(shortId)),
        "LED command sends exact inline ID report bytes");

    h.KL.LedId = 15;
    LedWriteResult = I2C_NOT_READY;
    chk(LedOut(&h, 5) == I2C_NOT_READY && LedWrites == 3 &&
        LedLength == sizeof(longId) && !memcmp(LedWire, longId, sizeof(longId)),
        "LED command sends exact escaped ID report bytes and preserves failure");
    LedWriteResult = I2C_OK;
    chk(LedOut(&h, 5) == I2C_OK && LedWrites == 4 &&
        LedLength == sizeof(longId) && !memcmp(LedWire, longId, sizeof(longId)),
        "LED command repeats the same transfer on retry");
    chk(SetReport(&h, 2, 15, oversized, sizeof(oversized)) == I2C_ERR && LedWrites == 4,
        "LED command refuses a report beyond the command buffer cap");
    chk(SetReport(&h, 2, 15, longId, (ULONG)-1) == I2C_ERR && LedWrites == 4,
        "LED command refuses a report length that would overflow");
    Bus = saved;
}

static void TestKeyboardLog(void)
{
    char first[512] = "", second[512] = "";

    KeyboardLog(first, sizeof(first), 0x02, 0x04);
    KeyboardLog(second, sizeof(second), 0x20, 0x05);
    chk(strcmp(first, second) == 0, "keyboard trace: different keys produce identical log text");
}

int main(void)
{
    TestPadType();
    TestHidModes();
    g_dw_dead = 0;
    g_pm_state = 0;
    g_cmd = 0x0002;
    g_bar = 0x90000004UL;
    g_bar_hi = 0;

    g_probe_order = 1;
    g_reset_held = 1;
    g_power_step = 1;
    /* one Bay Trail LPSS controller, one device at 2Ch */
    I2cPciProbe(0, 0x1F, 0, 0x0F418086UL, 0x0C8000UL);
    chk(CountCtrls() == 1, "probe: one DesignWare controller");
    chk(g_dw[0x804 / 4] == 3, "probe: LPSS private reset applied (0x804 = 3)");
    NCand = 1;
    Cands[0].Addr = 0x2C;
    Cands[0].FromAml = Cands[0].HasRst = 1;
    Cands[0].RstActiveLow = 2;
    Cands[0].Regs[0] = 1;
    Cands[0].NRegs = 1;
    strcpy(Ctrls[0]->AcpiName, "I2C0");
    strcpy(Ctrls[0]->ControllerPath, "I2C0");
    strcpy(Cands[0].Ctrl, "I2C0");
    strcpy(Cands[0].CtrlPath, "I2C0");
    strcpy(Cands[0].Path, "TPD0");
    g_ready_delay = 250;
    g_method_delay = 201;
    I2cHidInit();
    chk(CountHids() == 1 && g_desc_at - g_reset_released >= 250 &&
        g_desc_at - g_reset_released < 255 && g_desc_at == g_ack_at,
        "probe: a pad ready after 250 ms attaches at the first ACK");
    g_method_delay = 0;
    chk(g_power_step == 6 && g_gpio_calls == 2 && g_bad_gpio_level == 0,
        "probe: controller setup and power precede reset GPIO and device power");
    chk(!g_reset_held && g_reads_in_reset == 0, "probe: a pad held in reset receives its first read after release");
    if (NHid != 1) return 1;
    g_probe_order = 0;
    chk(CountHids() == 1 && I2cHidCount == 1, "init: claimed PCI controller attaches HID with an empty ownership list");
    chk(g_ext_add == 1 && g_ext_remove == 0, "init: one input added, none removed");

    /* a device kept across a suspend and resume: the LPSS reset registers are
       lost across sleep, and resume puts them back before touching the rest.
       The report dedup state must not survive the resume either - the new
       input handle has no report matching the last one before sleep, so a
       post-wake report equal to it must still be delivered */
    {
        I2C_HID *h = Hids[0];
        UCHAR rep[4] = { 0x03, 0x00, 0x01, 0x00 };     /* length 3: a one byte report */
        Report(h, rep, sizeof(rep));                    /* the last report before sleep */
        chk(h->Reports == 1 && g_hid_report == 1, "report: the pre-sleep report is delivered");
        h->Repeats = 1;                                 /* seen to repeat it, as after 100 polls */
        h->SameCount = 100;
        h->RetryAt = 2000;
        h->Errors = 50;
        h->NextPoll = 1000;
    }
    {
        int sleeps = g_sleep_commands, offs = g_device_power_offs;

        I2cHidSuspend();
        chk(g_sleep_commands == sleeps + 1 && g_device_power_offs == offs + 1 &&
            g_sleep_at_ps3 == g_sleep_commands, "NT suspend sends SET_POWER sleep before HID _PS3");
    }
    chk(I2cHidCount == 0 && g_ext_remove == 1, "suspend: input released");
    chk(CountHids() == 1, "suspend: device kept");
    g_power_step = g_hid_desc_reads = 0;
    g_acpi_off = g_ctrl_off = 1;
    g_desc_max = MAX_READ + 1;
    g_dw[0x804 / 4] = 0;
    I2cHidResume();
    chk(g_power_step == 5 && !g_acpi_off, "resume: controller power and setup precede the GPIO pulse and device power");
    chk(g_unpowered_mmio == 0, "resume: no controller MMIO before ACPI power");
    chk(g_hid_desc_reads == 1 && NHid == 1 && Hids[0]->MaxIn == MAX_READ + 1 && Hids[0]->ReadLen == MAX_READ,
        "resume: descriptor MaxIn is refreshed even when the poll length is capped");
    chk(CountHids() == 1 && I2cHidCount == 1, "resume: device set up again");
    chk(g_desc_at - g_reset_released == 250 && g_desc_at == g_ack_at, "resume: a pad ready after 250 ms keeps its HID");
    g_ready_delay = 0;
    chk(g_ext_add == 2, "resume: input added back");
    chk(g_dw[0x804 / 4] == 3, "resume: LPSS private reset restored");
    if (NHid == 1) {
        I2C_HID *h = Hids[0];
        UCHAR rep[4] = { 0x03, 0x00, 0x01, 0x00 };
        int before = g_hid_report;
        Report(h, rep, sizeof(rep));
        chk(g_hid_report == before + 1, "resume: a report equal to the last pre-sleep one is delivered");
        chk(h->Reports == 2, "resume: the report is counted");
        chk(h->RetryAt == 0 && h->Errors == 0, "resume: pre-sleep error and backoff cleared");
        g_acpi_off = 1;                         /* the first input read fails */
        I2cControllerService();
        I2cHidService();
        chk(g_dw_nr > 0 && h->Errors == 1 && h->RetryAt == 0,
            "resume: polls immediately and tolerates the first read error");
        g_acpi_off = 0;
    }

    /* a device that no longer answers on wake is removed */
    I2cHidSuspend();
    g_dw_dead = 1;
    {
        int offs = g_device_power_offs, pulses = g_gpio_calls;
        I2cHidResume();
        chk(g_power_off_at - g_reset_released == 300 && g_now == g_power_off_at,
            "resume: a silent pad uses the full 300 ms window");
        chk(g_device_power_offs == offs + 1 && g_gpio_calls == pulses + 3 && g_reset_held,
            "resume: a silent pad is powered down and put back in reset once");
    }
    chk(CountHids() == 0 && I2cHidCount == 0, "resume: silent device removed");
    chk(g_ext_add == 2, "resume: no input added for the removed device");
    chk(CountCtrls() == 1, "resume: the controller stays");

    /* a controller left in D3 with its decoding off across sleep: resume must
       put it back in D0 and re-enable decoding before its first MMIO access,
       so the LPSS private reset reaches it */
    g_dw[0x804 / 4] = 0;                        /* the private reset is lost */
    g_bar = 0xFFFFFFFFUL;
    g_bar_hi = 0xFFFFFFFFUL;
    g_pm_state = 3;                             /* D3hot */
    g_cmd = 0;                                  /* memory decoding off */
    I2cHidResume();
    chk(g_bar == 0x90000004UL && g_bar_hi == 0, "resume: both dwords of a cleared 64-bit BAR restored");
    chk(g_pm_state == 0 && (g_cmd & 0x0002) == 0x0002, "resume: D0 and decoding restored");
    chk(g_dw[0x804 / 4] == 3, "resume: private reset applied after D0 and decoding");

    /* The mouse handle is added before the keyboard allocation fails. */
    g_dw_dead = 0;
    I2cHidInit();
    chk(NHid == 1 && I2cHidCount == 1, "reattach: one device before suspend");
    I2cHidSuspend();
    g_fail_keyboard = 1;
    {
        int removed = g_ext_remove, sleeps = g_sleep_commands;
        I2cHidResume();
        chk(g_sleep_commands == sleeps + 1, "reattach: failed input add sends the HID back to sleep");
        chk(NHid == 0 && I2cHidCount == 0, "reattach: failed input add removes the HID");
        chk(g_ext_remove == removed + 1, "reattach: partially added input released");
    }

    g_fail_keyboard = 0;
    I2cHidInit();
    chk(NHid == 1 && I2cHidCount == 1, "stuck BAR: starts with a live HID");
    {
        int removed = g_ext_remove;
        I2cHidSuspend();
        chk(g_ext_remove == removed + 1 && I2cHidCount == 0,
            "stuck BAR: suspend releases the input handle");
    }
    g_bar = 0;
    g_bar_hi = 0xFFFFFFFFUL;
    g_cmd = 0x0106;
    g_bar_stuck = 1;
    {
        int before = g_mmio, added = g_ext_add;
        I2cHidResume();
        chk(Ctrls[0]->Gone && g_mmio == before, "resume: stuck BAR blocks stale MMIO access");
        chk(NHid == 1 && I2cHidCount == 0 && g_ext_add == added,
            "stuck BAR: wake keeps the suspended HID without recreating input");
        chk(g_cmd == 0x0106 && g_bar == 0 && g_bar_hi == 0xFFFFFFFFUL,
            "resume: failed BAR restoration puts the changed high dword and PCI command back");
    }

    {
        int before = g_mmio;
        Ctrls[0]->Gone = FALSE;
        g_bar_stuck = 0;
        g_bar_hi_stuck = 1;
        g_bar = 0;
        g_bar_hi = 0xFFFFFFFFUL;
        g_cmd = 0x0106;
        I2cHidResume();
        chk(Ctrls[0]->Gone && g_mmio == before && g_cmd == 0x0106 &&
            g_bar == 0 && g_bar_hi == 0xFFFFFFFFUL,
            "resume: stuck high dword rolls back the restored low dword");
        g_bar_hi_stuck = 0;
    }

    {
        int writes = g_pci_writes;
        Ctrls[0]->Gone = FALSE;
        g_bar = 0x91000004UL;
        g_bar_hi = 1;
        I2cHidResume();
        chk(Ctrls[0]->Gone && g_bar == 0x91000004UL && g_bar_hi == 1 && g_pci_writes == writes,
            "resume: reassigned 64-bit BAR and PCI command left alone");
    }

    {
        int before = g_mmio;
        g_bar = 0x90000004UL;
        g_bar_stuck = 0;
        g_bar_hi = 0;
        Ctrls[0]->Gone = FALSE;
        g_pm_state = 3;
        g_refuse_d0 = 1;
        I2cHidResume();
        chk(Ctrls[0]->Gone && g_mmio == before, "resume: refused D0 prevents MMIO");
        g_refuse_d0 = 0;
        Ctrls[0]->Gone = FALSE;
        g_cmd = 0;
        g_refuse_mem = 1;
        I2cHidResume();
        chk(Ctrls[0]->Gone && g_mmio == before && g_cmd == 0,
            "resume: refused memory decoding prevents MMIO and preserves PCI command");
        Ctrls[0]->Gone = FALSE;
        g_bar = 0;
        g_bar_hi = 0xFFFFFFFFUL;
        I2cHidResume();
        chk(Ctrls[0]->Gone && g_mmio == before && g_cmd == 0 &&
            g_bar == 0 && g_bar_hi == 0xFFFFFFFFUL,
            "resume: failed command enable rolls back both restored BAR dwords");
        g_refuse_mem = 0;
        g_ignore_old_bit = 1;
        g_cmd = 0x0100;
        g_cmd_written = 0;
        Ctrls[0]->Gone = FALSE;
        I2cHidResume();
        chk(g_cmd_written == 0x0102, "resume: command write preserves the old bits");
        chk(!Ctrls[0]->Gone && g_mmio > before && g_cmd == 2,
            "resume: an unrelated old command bit need not read back");
        g_ignore_old_bit = 0;
        chk(NHid == 1 && I2cHidCount == 1 && Hids[0]->Mouse != NULL,
            "resume: the kept HID regains its input after controller recovery");
    }

    I2cHidSuspend();
    Ctrls[0]->Gone = FALSE;
    g_bad_type = 1;
    I2cHidResume();
    chk(Ctrls[0]->Gone, "resume: invalid DesignWare component ID marks controller gone");

    g_bad_type = 0;
    {
        int methods = g_power_calls;
        I2cHidResume();
        chk(!Ctrls[0]->Gone && g_power_calls == methods + 2,
            "resume: a failed controller is powered and retried on the next wake");
    }
    g_fail_keyboard = 0;
    I2cHidInit();
    chk(NHid == 1 && I2cHidCount == 1, "gone controller: starts with a live HID");
    I2cHidSuspend();
    g_bad_type = 1;
    {
        int methods = g_power_calls;
        I2cHidResume();
        chk(Ctrls[0]->Gone && g_power_calls == methods + 1,
            "resume: first failure marks the controller gone");
        I2cHidResume();
        chk(Ctrls[0]->Gone && g_power_calls == methods + 2,
            "resume: a second wake can still fail");
    }
    g_bad_type = 0;
    {
        int added = g_ext_add;
        I2cHidSuspend(); /* the second failed wake left the HID suspended */
        chk(NHid == 1 && I2cHidCount == 0, "gone controller: another suspend keeps the input count clear");
        I2cHidResume();
        chk(NHid == 1 && I2cHidCount == 1 && g_ext_add == added + 1 && Hids[0]->Mouse != NULL,
            "gone controller: input returns after two failed wakes");
    }
    {
        int added = g_ext_add, calls, writes, power_offs;

        I2cHidSuspend();
        g_cmd = 0;
        g_refuse_mem = 1;
        power_offs = g_ctrl_power_offs;
        I2cHidResume();
        chk(g_ctrl_power_offs == power_offs + 1,
            "worker recovery: failed decode runs the controller power-down method");
        calls = g_hid_desc_reads;
        writes = g_pci_writes;
        I2cControllerService();
        I2cHidService();
        chk(Ctrls[0]->Gone && g_pci_writes == writes && g_ext_add == added,
            "worker recovery: no retry or input restart before the backoff");
        OsSleepMs(250);
        I2cControllerService();
        I2cHidService();
        chk(Ctrls[0]->Gone && g_pci_writes > writes && g_hid_desc_reads == calls,
            "worker recovery: failed decode is retried before HID access");
        g_refuse_mem = 0;
        OsSleepMs(250);
        I2cControllerService();
        I2cHidService();
        chk(!Ctrls[0]->Gone && I2cHidCount == 1 && g_ext_add == added + 1 &&
            g_hid_desc_reads == calls + 1 && Hids[0]->Mouse != NULL,
            "worker recovery: input returns once decode is restored");

    }
    {
        I2C_HID *second;
        int calls = g_ctrl_power_calls, removed = g_ext_remove;
        int added, reads = g_hid_desc_reads, second_reads = g_second_desc_reads;
        chk(NHid == 1 && NHid < MAX_HID, "shared controller: one live HID and room for a second");
        if (NHid != 1 || NHid >= MAX_HID) goto result;
        second = (I2C_HID *)OsAlloc(sizeof(*second));
        chk(second != NULL, "shared controller: allocate the second HID");
        if (!second) goto result;
        second->Target = RetainedTarget(Ctrls[0], 0x2D, NULL);
        second->Addr = 0x2D;
        g_second_pad = 1;
        second->DescReg = 1;
        second->Mouse = HidExtAdd(HID_EXT_MOUSE, NULL, NULL, NULL);
        chk(second->Mouse != NULL, "shared controller: attach the second input");
        if (!second->Mouse) {
            FreeHid(second);
            goto result;
        }
        I2cHidCount++;
        added = g_ext_add;
        Hids[NHid++] = second;

        I2cHidSuspend();
        chk(g_ext_remove == removed + 2 && I2cHidCount == 0 && NHid == 2,
            "shared controller: suspend releases both inputs and keeps both devices");
        I2cHidResume();
        chk(g_ctrl_power_calls == calls + 1,
            "shared controller: resume powers the controller once");
        chk(g_hid_desc_reads == reads + 2 && g_second_desc_reads == second_reads + 1 &&
            g_ext_add == added + 2 &&
            NHid == 2 && I2cHidCount == 2,
            "shared controller: resume rereads both descriptors and adds both inputs");
        I2cHidSuspend();
        g_second_pad = 0;
        if (NHid == 2 && Hids[1] == second) {
            Hids[--NHid] = NULL;
            FreeHid(second);
        }
    }

    {
        int retry, writes;

        g_cmd = 0;
        g_refuse_mem = 1;
        I2cHidResume();
        for (retry = 0; retry < WAKE_RETRIES; retry++) {
            OsSleepMs(250);
            I2cControllerService();
        I2cHidService();
        }
        writes = g_pci_writes;
        OsSleepMs(250);
        I2cControllerService();
        I2cHidService();
        chk(Ctrls[0]->Gone && Ctrls[0]->WakeRetries == 0 && g_pci_writes == writes &&
            NHid == 0 && I2cHidCount == 0,
            "worker recovery: retries stop after the limit and release the suspended HID");
    }

    {
        int frees = g_aml_frees, pulses = g_gpio_calls, offs = g_device_power_offs;
        DW_CTRL *ctrl = Ctrls[0];
        I2C_CAND present = Cands[0];

        g_block_candidate = 1;
        RunOptionalMethod(ctrl, "DENY", "_PS0");
        chk(g_aml_frees == frees + 1, "a blocked optional method has one result owner");
        g_refuse_mem = 0;
        g_cmd = 2;
        ctrl->Gone = FALSE;
        NCand = 2;
        Cands[0] = Cands[1] = present;
        Cands[0].Addr = 0x2D;
        g_method_delay = 201;
        Cands[0].HasInt = TRUE;
        strcpy(Cands[0].Path, "NACK");
        I2cHidInit();
        chk(g_power_off_elapsed == 300,
            "probe: a silent pad uses the full 300 ms from reset release");
        g_method_delay = 0;
        chk(g_device_power_offs == offs + 1 && g_gpio_calls == pulses + 5 &&
            BusReferences == 2,
            "an absent prepared candidate powers down, reasserts reset and clears both pins");
        chk(NHid == 1 && Hids[0]->Addr == 0x2C,
            "a later candidate attaches after the prepared candidate NACKs");
        I2cHidSuspend();
        while (NHid) FreeHid(Hids[--NHid]);
        strcpy(Cands[0].Path, "DENY");
        I2cHidInit();
        chk(NHid == 1 && Hids[0]->Addr == 0x2C,
            "a candidate with a refused _PS0 leaves a later explicit candidate eligible");
        {
            I2C_TARGET *target = NULL;
            I2C_TARGET_INFO info;

            chk(Bus->Open(0, 0, 0x2D, &target, &info) == I2C_OK && target != NULL && info.Address == 0x2D &&
                Bus->Evaluate(target, I2C_PS0, NULL) == I2C_OK,
                "a refused _PS0 leaves the address usable");
            if (target != NULL) Bus->Close(target);
        }
        {
            int sleeps = g_sleep_commands, offs = g_device_power_offs;

            I2cHidStop();
            chk(g_sleep_commands == sleeps + 1 && g_device_power_offs == offs + 1 &&
                g_sleep_at_ps3 == g_sleep_commands && !NHid && !I2cHidCount,
                "NT stop sends SET_POWER sleep before HID _PS3 and frees the HID");
        }
        NCand = 0;
        g_reset_released = g_now;
        g_ready_delay = 250;
        I2cHidInit();
        chk(NHid == 1 && Hids[0]->Addr == 0x2C && g_ack_at - g_reset_released == 250,
            "fallback: a late-ACKing pad is found at a usual address");
        I2cHidShutdown();
    }

result:
    Framing();
    CompositeKeyboard();
    TouchModeTransport();
    TestKeyboardLog();
    KeyboardLost();
    TestLedOutput();
    TestLedCommand();
    TestStatusRows();
    TestLegacyPadActivity();
    printf("RESULT ti2cpm %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails ? 1 : 0;
}
