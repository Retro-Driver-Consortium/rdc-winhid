/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PLAT_SMB_WDM
#define FIELD_OFFSET(Type, Field) offsetof(Type, Field)
#include "smbtp.c"

/* The registry mark of rdcf03.c: no interrupted TrackPoint in this fixture. */
BOOLEAN RdcF03Quiet(void) { return FALSE; }
BOOLEAN RdcF03Arm(void) { return TRUE; }
void RdcF03Finish(BOOLEAN Interrupted) { (void)Interrupted; }
volatile ULONG RdcSetSerial;
ULONG RdcGetConfig(const char *Name, ULONG Default) { (void)Name; return Default; }

/* Keep the pad discovery policy under test while the WDM lifecycle fixture
   exercises resource ownership separately. */
static ULONG smbTime, smbMode, smbOverride;
static unsigned idCopies, idRefreshes, idRefusals, sleeps, stalls, synProbes, elanProbes;
static const char *mouseId, *laterMouseId;
static UCHAR hostStatus, probeAddress;
ULONG UsbPollWantMs;

void  UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void  UsbMemCpy(void *d, const void *s, ULONG n) { memcpy(d, s, n); }
int   UsbMemCmp(const void *a, const void *b, ULONG n) { return memcmp(a, b, n); }
void *OsAlloc(ULONG n) { void *p = malloc(n ? n : 1); if (p) memset(p, 0, n ? n : 1); return p; }
void  OsFree(void *p) { free(p); }

void OsStallUs(ULONG us) { (void)us; stalls++; }
void OsSleepMs(ULONG ms) { (void)ms; sleeps++; }
ULONG OsTimeMs(void) { return smbTime; }

ULONG OsGetConfig(const char *name, ULONG fallback)
{
    if (!strcmp(name, "Smbus")) return smbMode;
    if (!strcmp(name, "SmbusTouchpad")) return smbOverride;
    return fallback;
}

ULONG WdmSmbIdentity(ULONG key)
{
    return key == 0x315 ? 0x1C228086UL : 0;
}

void SmbHostFree(SMB_HOST *host)
{
    SMB_HOST *only = SmbHostGet(0);

    if (SmbHostCount && (host == NULL || host == only)) {
        OsFree(only);
        SmbHostCount = 0;
    }
}

ULONG OsPciRead(UCHAR bus, UCHAR dev, UCHAR fn, ULONG off, int size)
{
    (void)size;
    if (bus != 3 || dev != 2 || fn != 5) return 0;
    if (off == 0x20) return 0x1001;
    return 0;
}

void OsPciWrite(UCHAR bus, UCHAR dev, UCHAR fn, ULONG off, ULONG value, int size)
{ (void)bus; (void)dev; (void)fn; (void)off; (void)value; (void)size; }

void *OsMapMmio(UCHAR bus, ULONG phys, ULONG len)
{ (void)bus; (void)phys; (void)len; return NULL; }
void OsUnmapMmio(void *va, ULONG len) { (void)va; (void)len; }

UCHAR OsIn8(ULONG port) { return port == 0x1000 ? hostStatus : 0; }
void OsOut8(ULONG port, UCHAR value)
{
    if (port == 0x1000) hostStatus &= (UCHAR)~value;
    if (port == 0x1004) probeAddress = value;
    if (port == 0x1003) {
        if (probeAddress == ((RMI_ADDR << 1) | 1) && value == 0xFD) synProbes++;
        if (probeAddress == ((ELAN_ADDR << 1) | 1) && value == 0xA7) elanProbes++;
    }
    if (port == 0x1002 && (value & 0x40)) hostStatus = 4;
}

USHORT OsIn16(ULONG p) { (void)p; return 0; }
ULONG OsIn32(ULONG p) { (void)p; return 0; }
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
    if (!strcmp(Fmt, "smb: no PnP ids of a PS/2 mouse; a Synaptics pad stays on PS/2 (Smbus 2 tries it)\n"))
        idRefusals++;
}

void *HidExtAdd(UCHAR k, const HID_MOUSE_LAYOUT *l, HID_LED_FN f, void *c) { (void)k; (void)l; (void)f; (void)c; return (void *)1; }
void HidExtRemove(void *h) { (void)h; }
void HidExtMouse(void *h, UCHAR b, LONG x, LONG y, SHORT w, SHORT p) { (void)h; (void)b; (void)x; (void)y; (void)w; (void)p; }
void PtpInit(PTP_STATE *s, const HID_PTP_LAYOUT *l) { (void)s; (void)l; }
void PtpReport(PTP_STATE *s, const UCHAR *r, ULONG l, void *m) { (void)s; (void)r; (void)l; (void)m; }
void PtpTick(PTP_STATE *s, void *m) { (void)s; (void)m; }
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
void WdmSmbMouse(void *Host, const USB_MOUSE_EVENT *Event) { (void)Host; (void)Event; }
void HidExtSetMouseOutput(void *Handle, void (*Output)(void *, const USB_MOUSE_EVENT *), void *Context)
{ (void)Handle; (void)Output; (void)Context; }

static int fails, checks;
static void chk(int c, const char *what)
{
    checks++;
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}

static void StartIdProbe(ULONG NewMode, ULONG StartTime)
{
    smbMode = NewMode;
    DirectDone = FALSE;
    mouseId = laterMouseId = NULL;
    synProbes = elanProbes = sleeps = stalls = idCopies = idRefreshes = idRefusals = 0;
    {
        ULONG key = 0x315;

        Inited = FALSE;
        smbTime = StartTime;
        hostStatus = 0;
        SmbusSetOwned(&key, 1);
        SmbusInit();
    }
    stalls = 0;
}

static void CheckIdDeferral(void)
{
    unsigned ports = 0;
    ULONG mode;

    for (mode = 1; mode <= 2; mode++) {
        StartIdProbe(mode, 0);
        ports = SmbHostCount == 1 ? SmbHostPorts(SmbHostGet(0)) : 0;
        SmbusService();
        mouseId = "PNP0F13";
        smbTime = 3000;
        SmbusService();
        chk(!DirectDone && idCopies == 2 && idRefreshes == 2 && !synProbes && !elanProbes &&
            !sleeps && !stalls && !idRefusals,
            "ids: missing and generic-only snapshots defer and refresh without waiting");
        laterMouseId = "SYN3052";
        smbTime = 3200;
        SmbusService();
        SmbusService();
        chk(DirectDone && idCopies == 3 && idRefreshes == 2 && ports && synProbes == ports &&
            elanProbes == (mode == 2 ? ports : 0) && !idRefusals,
            "ids: late SYN3052 starts one probe pass before the deadline");
        SmbusAbandon(NULL);

        StartIdProbe(mode, 0);
        mouseId = "PNP0FAF";
        SmbusService();
        smbTime = 9999;
        SmbusService();
        chk(!DirectDone && idCopies == 2 && idRefreshes == 2 && !synProbes && !elanProbes &&
            !sleeps && !stalls && !idRefusals,
            "ids: generic-only snapshots keep refreshing up to the deadline");
        smbTime++;
        SmbusService();
        SmbusService();
        chk(DirectDone && idCopies == 3 && idRefreshes == 2 &&
            synProbes == (mode == 2 ? ports : 0) && elanProbes == (mode == 2 ? ports : 0) &&
            !idRefusals, "ids: generic-only deadline probes both protocols only in mode 2");
        SmbusAbandon(NULL);

        StartIdProbe(mode, 0);
        mouseId = "PNP0F13";
        laterMouseId = "VND1234";
        SmbusService();
        if (mode == 1) {
            chk(!DirectDone && idRefreshes == 1 && !synProbes && !elanProbes && !sleeps &&
                !stalls && !idRefusals, "ids: an unlisted vendor ID keeps mode 1 waiting");
        } else {
            chk(DirectDone && !idRefreshes && synProbes == ports && elanProbes == ports &&
                !idRefusals, "ids: an unlisted vendor ID decides immediately in mode 2");
        }
        SmbusAbandon(NULL);

        StartIdProbe(mode, 0);
        mouseId = "PNP0F13";
        laterMouseId = "SYN300D";
        SmbusService();
        SmbusService();
        chk(DirectDone && idCopies == 1 && !idRefreshes && !synProbes &&
            elanProbes == (mode == 2 ? ports : 0) && !idRefusals,
            "ids: a ForcePad ID decides immediately and skips Synaptics");
        SmbusAbandon(NULL);
    }

    StartIdProbe(1, 0xFFFFFF00UL);
    smbTime += 9999;
    SmbusService();
    chk(!DirectDone && !synProbes && !elanProbes && !sleeps && !stalls && !idRefusals,
        "deferral survives time wrap and holds up to the deadline");
    smbTime++;
    SmbusService();
    SmbusService();
    chk(DirectDone && idRefreshes == 1 && !synProbes && !elanProbes && idRefusals == 1,
        "mode 1 skips Synaptics without IDs at the deadline and logs once");
    SmbusAbandon(NULL);

    StartIdProbe(2, 0);
    SmbusService();
    chk(!DirectDone && !synProbes && !elanProbes && !sleeps && !stalls,
        "mode 2 also returns immediately while IDs are pending");
    smbTime = 10000;
    SmbusService();
    chk(DirectDone && ports && synProbes == ports && elanProbes == ports && !idRefusals,
        "mode 2 tries both protocols at the deadline without a missing-ID log");
    SmbusAbandon(NULL);

    smbOverride = RMI_ADDR;
    StartIdProbe(1, 0);
    SmbusService();
    chk(DirectDone && ports && synProbes == ports && !elanProbes && !idCopies && !idRefreshes && !idRefusals,
        "an explicit address probes immediately without reading or logging missing IDs");
    SmbusAbandon(NULL);
    smbOverride = 0;
}

int main(void)
{
    CheckIdDeferral();
    printf("RESULT tsmbids %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails != 0;
}
