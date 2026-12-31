/* SPDX-License-Identifier: GPL-2.0-only */
/* The SMBus pad and stick of RDCSMB.SYS over a model that loses transfers (rmimodel.h);
 * the arguments are those of dos9x/test/tsmblost.c. */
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
#include "rmimodel.h"

ULONG NtStatusConsoleEpoch(ULONG *s) { if (s) *s = 0; return 1; }
ULONG UsbPollWantMs, UsbDebugLevel;
int SmbHostCount;
static BOOLEAN g_mark;
BOOLEAN RdcF03Quiet(void) { return g_mark; }
BOOLEAN RdcF03Arm(void) { if (g_mark) return FALSE; g_mark = TRUE; return TRUE; }
void RdcF03Finish(BOOLEAN i) { if (!i) g_mark = FALSE; }
volatile ULONG RdcSetSerial;
ULONG RdcGetConfig(const char *n, ULONG d) { return AskOff && !strcmp(n, RDC_SET_StickResetCheck) ? 0 : d; }

struct _SMB_HOST { int Unused; };
static SMB_HOST Host;
static int g_started = -1;
SMB_HOST *SmbHostGet(int i) { (void)i; return &Host; }
int SmbHostPorts(SMB_HOST *h) { (void)h; return 1; }
const char *SmbHostName(SMB_HOST *h) { (void)h; return "test"; }
int SmbHostDescribe(SMB_HOST *h, char *b, int n) { (void)h; (void)b; (void)n; return 0; }
BOOLEAN SmbHostReady(SMB_HOST *h) { (void)h; return TRUE; }
void SmbHostService(SMB_HOST *h) { (void)h; }
void SmbHostStart(SMB_HOST *h) { (void)h; }
void SmbHostSettle(SMB_HOST *h) { (void)h; }
void SmbHostProbe(UCHAR b, UCHAR d, UCHAR f, ULONG i, ULONG c) { (void)b; (void)d; (void)f; (void)i; (void)c; }
BOOLEAN SmbHostIdle(SMB_HOST *h) { (void)h; return (BOOLEAN)(g_started < 0); }
/* Sync of smbus.c: a busy host is asked for 200 ms */
ULONG SmbHostWaited;
static int Sync(void)
{
    ULONG t = OsTimeMs();
    int busy;
    while ((busy = ModelBusy(1)) != 0 && OsTimeMs() - t <= 200) NowUs += 500;
    SmbHostWaited += OsTimeMs() - t;
    return busy ? SMB_BUSY : SMB_OK;
}
int SmbReadByteData(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c)
{ mu8 b[32]; int n = 1; (void)h; (void)p; (void)a; if (Sync() < 0) return SMB_BUSY; return ModelTransfer(MT_VERSION, c, b, &n) ? SMB_ERR : b[0]; }
int SmbWriteByte(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c) { (void)h; (void)p; (void)a; (void)c; return SMB_ERR; }
int SmbReadBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c, UCHAR *b)
{ int n = 0; (void)h; (void)p; (void)a; if (Sync() < 0) return SMB_BUSY; return ModelTransfer(MT_READ, c, b, &n) ? SMB_ERR : n; }
int SmbWriteBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c, const UCHAR *b, ULONG n)
{ mu8 t[32]; int l = (int)n; (void)h; (void)p; (void)a; if (Sync() < 0) return SMB_BUSY; memcpy(t, b, n); return ModelTransfer(MT_WRITE, c, t, &l) ? SMB_ERR : SMB_OK; }
int SmbStartReadBlock(SMB_HOST *h, UCHAR p, UCHAR a, UCHAR c)
{ (void)h; (void)p; (void)a; if (ModelBusy(1)) return SMB_BUSY; g_started = c; return SMB_OK; }
int SmbCollect(SMB_HOST *h, UCHAR *b)
{ int n = 0, c = g_started; (void)h; g_started = -1; return ModelTransfer(MT_READ, (mu8)c, b, &n) ? SMB_ERR : n; }

void  UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void  UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int   UsbMemCmp(const void *a, const void *b, ULONG n) { return memcmp(a, b, n); }
void *OsAlloc(ULONG n) { return calloc(1, n ? n : 1); }
void  OsFree(void *p) { free(p); }
void  OsStallUs(ULONG us) { NowUs += us; }
void  OsSleepMs(ULONG ms) { NowUs += ms * 1000ul; }
ULONG OsTimeMs(void) { return NOW_MS; }
ULONG OsGetConfig(const char *n, ULONG d) { (void)n; return d; }
ULONG OsPciRead(UCHAR b, UCHAR d, UCHAR f, ULONG o, int s) { (void)b; (void)d; (void)f; (void)o; (void)s; return 0xFFFFFFFFUL; }
void  OsPciWrite(UCHAR b, UCHAR d, UCHAR f, ULONG o, ULONG v, int s) { (void)b; (void)d; (void)f; (void)o; (void)v; (void)s; }
int   AcpiInit(void) { return 0; }
const ACPI_TABLE *AcpiTable(int i) { (void)i; return NULL; }
int UsbFormat(char *b, int n, const char *f, ...) { (void)f; if (n > 0) *b = 0; return 0; }
static int Loud;
void UsbLog(ULONG l, const char *f, ...) { va_list ap; (void)l; if (!Loud) return; va_start(ap, f); printf("%lu ", NOW_MS); vprintf(f, ap); va_end(ap); }

static int mouse_h, stick_h, down[2];
static int next_h;
void *HidExtAdd(UCHAR k, const HID_MOUSE_LAYOUT *l, HID_LED_FN f, void *c)
{ (void)k; (void)l; (void)f; (void)c; return next_h++ & 1 ? (void *)&stick_h : (void *)&mouse_h; }
void HidExtRemove(void *h) { down[h == &stick_h] = 0; Seen.buttons = down[0] | down[1]; if (h == &mouse_h) Seen.contacts = 0; }
void HidExtMouse(void *h, UCHAR b, LONG x, LONG y, SHORT w, SHORT p)
{ (void)w; (void)p; down[h == &stick_h] = b; Seen.x += x; Seen.y += y; Seen.buttons = down[0] | down[1]; Seen.n++; }
void PtpInit(PTP_STATE *s, const HID_PTP_LAYOUT *l) { (void)s; (void)l; }
void PtpReport(PTP_STATE *s, const UCHAR *r, ULONG l, void *m)
{
    int i, n = 0;
    (void)s; (void)l; (void)m;
    for (i = 0; i < 5; i++) n += r[2 + 6 * i] & 1;
    Seen.contacts = n;
    down[0] = r[0] & 1;
    Seen.buttons = down[0] | down[1];
}
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }

static SMB_PAD *Pad;
static int Active(void) { return SmbTpCount != 0; }
static int Silenced(void) { return g_mark; }
static int Start(void)
{
    g_mark = FALSE; g_started = -1; next_h = 0; down[0] = down[1] = 0;
    Inited = DirectDone = TRUE;
    SmbTpCount = 0; SmbHostCount = 1;
    Pad = (SMB_PAD *)OsAlloc(sizeof(*Pad));
    Pad->H = &Host; Pad->Addr = RMI_ADDR; Pad->Kind = SMB_PAD_SYNAPTICS; Pad->ClickPad = 1;
    if (!StartPad(Pad) || !Attach(Pad)) return 1;
    SmbStatusDetected(Pad);
    Pads[0] = Pad; SmbTpCount = 1;
    return 0;
}
static void Stop(void) { if (Pad->Ptp) OsFree(Pad->Ptp); OsFree(Pad); SmbTpCount = 0; }
static void Poll(unsigned ms)
{
    unsigned long end = NOW_MS + ms;
    while ((long)(NOW_MS - end) < 0) {
        UsbPollWantMs = 0;
        SmbusService();
        NowUs += 1000ul * (UsbPollWantMs ? UsbPollWantMs : 8);
        if (ms > 2000 && Pad->Step == 0 && (long)(end - NOW_MS) < (long)ms - 2000) NowUs += 100000;
    }
}
int main(int argc, char **argv)
{
    int bad;
    if (argc > 6) {
        Loud = 1;
        bad = Run(atoi(argv[1]), atoi(argv[2]), atol(argv[3]), atoi(argv[4]), atol(argv[5]), atoi(argv[6]));
        printf("bad %x window %lu e9 %u sent %u resets %u\n", bad, Window, M.e9, M.sent, M.resets);
        return bad != 0;
    }
    if (argc > 1) Show = atoi(argv[1]);
    bad = Sweep(argc > 2, argc > 2 ? atol(argv[2]) : 100000);
    if (argc < 3 && (Questions() || Beside())) bad = 1;
    if (argc < 3 && Sweep(1, 10)) bad = 1;      /* and the pairs of a short window */
    printf("RESULT tsmblostnt %s\n", bad ? "FAIL" : "PASS");
    return bad;
}
