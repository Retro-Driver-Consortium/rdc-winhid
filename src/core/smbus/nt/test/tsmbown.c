/*
 * tsmbown.c - host test of the SmbOwned ownership setting (record 0002,
 * section 5) against fake Intel i801 SMBus functions on bus 0: SmbOwnedCount
 * names how many of SmbOwned0 .. SmbOwned7 hold an owned function's
 * (bus << 8) | (device << 3) | function key, and a function whose key is not
 * among them is skipped. With the count absent every function is owned; a
 * count of 0 owns none. smbtp.c is included so its statics can be reset
 * between the scenarios in one program.
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "smbtp.h"
#include "usbinput.h"
#include "ptp.h"
#include "acpi.h"

#ifdef PLAT_SMB_WDM
#define FIELD_OFFSET(Type, Field) offsetof(Type, Field)
#endif
#include "smbtp.c"

/* The registry mark of rdcf03.c: no interrupted TrackPoint in this fixture. */
BOOLEAN RdcF03Quiet(void) { return FALSE; }
BOOLEAN RdcF03Arm(void) { return TRUE; }
void RdcF03Finish(BOOLEAN Interrupted) { (void)Interrupted; }
volatile ULONG RdcSetSerial;
ULONG RdcGetConfig(const char *Name, ULONG Default) { (void)Name; return Default; }

/* ------------------------------------------------------------------ */
/* OS fakes                                                             */
/* ------------------------------------------------------------------ */
static ULONG g_count = 0xFFFFFFFFUL;
static ULONG g_owned[8];
static int g_many;                      /* 1: 40 present functions on devices 0..4 */
static ULONG g_probe_mask[2];
static ULONG g_port_mask[2];
static unsigned g_secondary_probes;
ULONG UsbPollWantMs;

static ULONG IoBase(UCHAR Dev, UCHAR Fn)
{
    return 0x1000 + ((ULONG)Dev * 8 + Fn) * 0x20;
}

static void RecordFunction(ULONG *Mask, UCHAR Dev, UCHAR Fn)
{
    ULONG key = Dev * 8 + Fn;
    Mask[key / 32] |= 1UL << (key % 32);
}

static void RecordPort(ULONG Port)
{
    ULONG key = (Port - 0x1000) / 0x20;
    if (key < 40) RecordFunction(g_port_mask, (UCHAR)(key / 8), (UCHAR)(key % 8));
}

void  UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void  UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int   UsbMemCmp(const void *a, const void *b, ULONG n) { return memcmp(a, b, n); }
void *OsAlloc(ULONG n) { void *p = malloc(n ? n : 1); if (p) memset(p, 0, n ? n : 1); return p; }
void  OsFree(void *p) { free(p); }
void  OsStallUs(ULONG u)
{
    (void)u;
}
void  OsSleepMs(ULONG m)
{
    (void)m;
#ifdef PLAT_SMB_WDM
    sleeps++;
#endif
}
ULONG OsTimeMs(void)
{
    return 0;
}
static unsigned g_missing;

ULONG OsGetConfig(const char *n, ULONG d)
{
#ifdef PLAT_SMB_WDM
    if (strcmp(n, "Smbus") == 0) return smbMode;
    if (strcmp(n, "SmbusTouchpad") == 0) return smbOverride;
#endif
    if (strcmp(n, "SmbOwnedCount") == 0) return g_count;
    if (strncmp(n, "SmbOwned", 8) == 0 && n[8] >= '0' && n[8] <= '7' && n[9] == 0) {
        unsigned i = n[8] - '0';
        return (g_missing & (1U << i)) ? d : g_owned[i];
    }
    return d;
}
ULONG OsPciRead(UCHAR b, UCHAR d, UCHAR f, ULONG o, int s)
{
    (void)s;
    if (b == 3 && d == 2 && f == 5) {
        if (o == 0) return 0x1C228086UL;
        if (o == 0x20) { g_secondary_probes++; return (IoBase(d, f) | 1); }
        return 0;
    }
    if (b != 0) return 0;
    if (d <= 4 && o != 0 && o != 0x0E) RecordFunction(g_probe_mask, d, f);
    if (g_many) {
        if (d <= 4 && f <= 7) {
            if (o == 0) return 0x1C228086UL;            /* i801 id */
            if (o == 0x20) return (IoBase(d, f) | 1);         /* the I/O BAR */
            if (o == 0x0E) return 0x80;                 /* a multifunction device */
            return 0;
        }
        return 0;
    }
    if ((d == 0 || d == 1) && f == 0) {
        if (o == 0) return 0x1C228086UL;                /* i801 id */
        if (o == 0x20) return (IoBase(d, f) | 1);             /* the I/O BAR */
        return 0;
    }
    return 0;
}
void OsPciWrite(UCHAR b, UCHAR d, UCHAR f, ULONG o, ULONG v, int s)
{
    (void)o; (void)v; (void)s;
    if (b == 0 && d <= 4) RecordFunction(g_probe_mask, d, f);
}
void *OsMapMmio(UCHAR bus, ULONG phys, ULONG len) { (void)bus; (void)phys; (void)len; return NULL; }
void OsUnmapMmio(void *va, ULONG len) { (void)va; (void)len; }
UCHAR OsIn8(ULONG p)
{
    RecordPort(p);
    return 0;
}
USHORT OsIn16(ULONG p) { (void)p; return 0; }
ULONG OsIn32(ULONG p) { (void)p; return 0; }
void OsOut8(ULONG p, UCHAR v)
{
    RecordPort(p);
    (void)v;
}
void OsOut16(ULONG p, USHORT v) { (void)p; (void)v; }
void OsOut32(ULONG p, ULONG v) { (void)p; (void)v; }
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
    (void)Level;
    (void)Fmt;
#ifdef PLAT_SMB_WDM
    if (!strcmp(Fmt, "smb: no PnP ids of a PS/2 mouse; a Synaptics pad stays on PS/2 (Smbus 2 tries it)\n"))
        idRefusals++;
#endif
}

/* ------------------------------------------------------------------ */
/* HID / PTP / ACPI stubs (not reached: hosts only)                     */
/* ------------------------------------------------------------------ */
void *HidExtAdd(UCHAR k, const HID_MOUSE_LAYOUT *l, HID_LED_FN f, void *c) { (void)k; (void)l; (void)f; (void)c; return (void *)1; }
void HidExtRemove(void *h) { (void)h; }
void HidExtMouse(void *h, UCHAR b, LONG x, LONG y, SHORT w, SHORT p) { (void)h; (void)b; (void)x; (void)y; (void)w; (void)p; }
void PtpInit(PTP_STATE *s, const HID_PTP_LAYOUT *l) { (void)s; (void)l; }
void PtpReport(PTP_STATE *s, const UCHAR *r, ULONG l, void *m) { (void)s; (void)r; (void)l; (void)m; }
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }
#ifdef PLAT_SMB_WDM
int WdmSmbReadIds(char Ids[PAD_IDS_MAX][9])
{
    idCopies++;
    if (mouseId == NULL) return 0;
    strcpy(Ids[0], mouseId);
    if (laterMouseId == NULL) return 1;
    strcpy(Ids[1], laterMouseId);
    return 2;
}

void WdmSmbRefreshIds(void) { idRefreshes++; }
#else
int AcpiInit(void) { return 0; }
const ACPI_TABLE *AcpiTable(int i) { (void)i; return NULL; }
#endif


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

static void InitScenario(void)
{
    Inited = 0;
    SmbOwnedRead = 0;
    SmbHostCount = 0;
    g_secondary_probes = 0;
    memset(g_probe_mask, 0, sizeof(g_probe_mask));
    memset(g_port_mask, 0, sizeof(g_port_mask));
    SmbusInit();
}

static BOOLEAN OnlyHost(const char *Bdf)
{
    return (BOOLEAN)(SmbHostCount == 1 && strstr(SmbHostName(SmbHostGet(0)), Bdf) != NULL);
}

int main(void)
{
    /* with the count absent: both functions */
    g_count = 0xFFFFFFFFUL;
    InitScenario();
    chk(SmbHostCount == 2, "SmbOwned absent: both SMBus functions used");

    /* owned by key: dev 0 fn 0 (key 0) */
    g_count = 1; memset(g_owned, 0, sizeof(g_owned)); g_owned[0] = 0;
    InitScenario();
    chk(OnlyHost("00:00.0"), "SmbOwned = 0: selected function is 00:00.0");
    chk(g_probe_mask[0] == 1 && g_port_mask[0] == 1, "SmbOwned = 0: excluded function not probed");

    /* owned by key: dev 1 fn 0 (key 8), dev 0 not owned */
    g_count = 1; memset(g_owned, 0, sizeof(g_owned)); g_owned[0] = 8;
    InitScenario();
    chk(OnlyHost("00:01.0"), "SmbOwned = 8: selected function is 00:01.0");
    chk(g_probe_mask[0] == 0x100 && g_port_mask[0] == 0x100, "SmbOwned = 8: excluded function not probed");

    g_count = 2; g_missing = 2;
    InitScenario();
    chk(OnlyHost("00:01.0") && g_probe_mask[0] == 0x100 && g_port_mask[0] == 0x100,
        "missing numbered entry does not own 00:00.0");
    g_missing = 0;

    g_count = 2; g_owned[0] = g_owned[1] = (3 << 8) | (2 << 3) | 5;
    InitScenario();
    chk(OnlyHost("03:02.5") && !g_probe_mask[0] && g_port_mask[0] == (1UL << 21),
        "listed secondary BDF is found even without function zero");
    chk(g_secondary_probes == 1, "duplicate entries call the controller probe once");
    g_count = 1;
    g_owned[0] |= 0x10000UL;
    InitScenario();
    chk(!SmbHostCount && !g_secondary_probes, "packed ownership key rejects bits above the bus byte");

    /* a count of 0 owns none */
    g_count = 0;
    InitScenario();
    chk(SmbHostCount == 0 && !g_probe_mask[0] && !g_port_mask[0],
        "SmbOwnedCount = 0: no function probed");

    /* more than 32 present functions on bus 0: the function at enumeration
       index 35 (dev 4 fn 3) is still owned by its key, not a bit position */
    g_many = 1;
    g_count = 1; memset(g_owned, 0, sizeof(g_owned)); g_owned[0] = 35;
    InitScenario();
    chk(OnlyHost("00:04.3"), "SmbOwned = 35: selected function among 40 is 00:04.3");
    chk(!g_probe_mask[0] && !g_port_mask[0] && g_probe_mask[1] == 8 && g_port_mask[1] == 8,
        "SmbOwned = 35: excluded functions not probed");

    printf("RESULT tsmbown %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails ? 1 : 0;
}
