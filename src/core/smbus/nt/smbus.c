/*
 * smbus.c - SMBus host controllers, polled (no interrupt): only what the
 * touch pads on SMBus need (byte, byte data, block read / write).
 *
 * Intel ICH / PCH "i801" (ICH2 .. current PCH, the PCI ids of Linux's
 * i2c-i801.c): I/O registers at BAR 4, host configuration register 40h
 * (host enable on, I2C mode off); block transfers through the 32 byte block
 * buffer (ICH4 and later, E32B) or byte by byte (ICH2 / ICH3).  The INUSE_STS
 * semaphore is taken by the status read that starts each transfer and given
 * back afterwards; while the firmware holds it (or the host is busy) the
 * transfer waits.  SMBus hidden behind the P2SB is not handled.
 *
 * AMD SB800, Hudson-2, FCH "KERNCZ" (Linux's i2c-piix4.c): PIIX4 style
 * registers; the I/O base and the multiplexed port come from the power
 * management registers. WDM prefers decoded PM MMIO at FED80300h with
 * indexed I/O at 0CD6h as the fallback. Each transfer takes the SMBus semaphore
 * (SMBSLVCNT bit 4 / 5), selects the port and restores the previous port
 * afterwards; block transfers tell the IMC (when it runs) to keep off the bus.
 *
 * Nothing but the touch pad addresses is ever addressed (smbtp.c).
 */

#include "smbtp.h"
#if defined(PLAT_SMB_LEGACY) || defined(PLAT_SMB_WDM)
#define PLAT_SMB_BOUND
#endif
#ifdef PLAT_SMB_WDM
#define BindHost WdmSmbBind
#define HostUnwind WdmSmbUnwind
#else
#define BindHost NtSmbBind
#define HostUnwind NtSmbUnwind
#endif
#ifdef PLAT_SMB_BOUND
#include "platsmb.h"
#include "plat_smb_host.h"
#endif

#ifdef PLAT_SMB_BOUND
#define MAX_HOST            NT_SMB_MAX_HOSTS
#else
#define MAX_HOST            4
#endif
#define RESTORE_RETRY_MS    250

/* i801 */
#define I_HSTSTS            0
#define I_HSTCNT            2
#define I_HSTCMD            3
#define I_HSTADD            4
#define I_HSTDAT0           5
#define I_HSTDAT1           6
#define I_BLKDAT            7
#define I_AUXSTS            12
#define I_AUXCTL            13

#define I_HSTCFG            0x40
#define HSTCFG_HST_EN       0x01
#define HSTCFG_SMI_EN       0x02
#define HSTCFG_I2C_EN       0x04

#define ST_BYTE_DONE        0x80
#define ST_INUSE            0x40
#define ST_SMBALERT         0x20
#define ST_FAILED           0x10
#define ST_BUS_ERR          0x08
#define ST_DEV_ERR          0x04
#define ST_INTR             0x02
#define ST_HOST_BUSY        0x01
#define ST_ERRORS           (ST_FAILED | ST_BUS_ERR | ST_DEV_ERR)
#define ST_FLAGS            (ST_BYTE_DONE | ST_INTR | ST_ERRORS)

#define CNT_KILL            0x02
#define CNT_LAST_BYTE       0x20
#define CNT_START           0x40

#define AUX_CRC             0x01
#define AUX_E32B            0x02

#define X_BYTE              0x04
#define X_BYTE_DATA         0x08
#define X_BLOCK             0x14

/* PIIX4 / SB800 */
#define P_SLVCNT            8
#define SB800_PM_IDX        0xCD6
#define FCH_PM_MMIO         0xFED80300UL
#define KERNCZ_IMC_IDX      0x3E
#define KERNCZ_IMC_DATA     0x3F

#define HT_I801             1
#define HT_FCH              2
#define HT_PIIX4            3

#define OP_READ_BYTE_DATA   1
#define OP_WRITE_BYTE       2
#define OP_READ_BLOCK       3
#define OP_WRITE_BLOCK      4

struct _SMB_HOST {
    UCHAR       Type;
    UCHAR       Bus, Dev, Fn;
    USHORT      Vendor, Device;
    UCHAR       Rev;
    UCHAR       BlockBuffer;            /* i801: E32B */
    USHORT      Base;                   /* I/O registers */
    UCHAR       Ports;                  /* FCH: multiplexed main ports */
    UCHAR       PortReg, PortMask, PortShift;
    UCHAR       NotifyImc;
    UCHAR       UseMmio;
    USHORT      HeldBase;               /* FCH still owns a timed-out transaction */
    UCHAR       Gone;                   /* restoration failed after wake: reject transfers */
    BOOLEAN     RestoreDeferred;        /* rate limit failed worker restores */
    ULONG       RestoreFailedAt;
    UCHAR       *PmMmio;
#ifdef PLAT_SMB_BOUND
    NT_SMB_BINDING Binding;
    int AccessError;
    int PacedResult;
    UCHAR PacedDone;
    UCHAR PacedData[SMB_BLOCK_MAX];
    UCHAR ImcHeld;
#endif
    char        Name[48];
    /* the transfer in progress */
    UCHAR       Busy;
    UCHAR       Op;
    UCHAR       SavedPort;
    UCHAR       SlvCnt;
    UCHAR       WLen;
    UCHAR       WBuf[SMB_BLOCK_MAX];
    ULONG       Started;
    ULONG       InUseSince;
    ULONG       Transfers, Errors, Waits;
};

int SmbHostCount = 0;
#if !defined(PLAT_SMB_BOUND)
static SMB_HOST_CLAIM ClaimHost;

void SmbHostSetClaim(SMB_HOST_CLAIM Claim)
{
    ClaimHost = Claim;
}

static BOOLEAN Claim(SMB_HOST *H, ULONG Base, ULONG Pm, BOOLEAN Mmio, BOOLEAN Imc)
{
    if (ClaimHost == NULL) return TRUE;
    return (BOOLEAN)(H->Bus == 0 &&
                     ClaimHost((H->Dev << 3) | H->Fn, Base, Pm, Mmio, Imc));
}
#endif
static SMB_HOST *Hosts[MAX_HOST];

#ifdef PLAT_SMB_WDM
ULONG SmbHostKey(const SMB_HOST *Host)
{
    return ((ULONG)Host->Bus << 8) | (Host->Dev << 3) | Host->Fn;
}

void SmbHostFree(SMB_HOST *Host)
{
    int i;

    for (i = 0; i < SmbHostCount; i++) {
        if (Host != NULL && Hosts[i] != Host) continue;
        OsFree(Hosts[i]);
        if (Host == NULL) continue;
        for (; i + 1 < SmbHostCount; i++)
            Hosts[i] = Hosts[i + 1];
        SmbHostCount--;
        return;
    }
    if (Host == NULL) SmbHostCount = 0;
}

#endif

#ifdef PLAT_SMB_BOUND
static int Checked(SMB_HOST *h, int result)
{
    if (result != PLAT_SMB_OK && h->AccessError == PLAT_SMB_OK) h->AccessError = result;
    return result;
}

static UCHAR HostRead(SMB_HOST *h, USHORT reg)
{
    UCHAR value;

    if (Checked(h, PlatSmbRead8(h->Binding.Registers, reg, &value)) != PLAT_SMB_OK)
        return 0xff;
    return value;
}

#define HIN(h, r)       HostRead(h, r)
#define HOUT(h, r, v)   Checked(h, PlatSmbWrite8((h)->Binding.Registers, r, (UCHAR)(v)))
#else
#define HIN(h, r)        OsIn8((ULONG)(h)->Base + (r))
#define HOUT(h, r, v)    OsOut8((ULONG)(h)->Base + (r), (UCHAR)(v))
#endif

/* Linux i2c-i801.c IDs, excluding server IDF functions. */
#define SMB_INTEL(Device) 0x##Device,
#define SMB_FCH(Vendor, Device)
static const USHORT I801Ids[] = {
#include "smbpci.h"
};
#undef SMB_FCH
#undef SMB_INTEL

#define SMB_INTEL(Device)
#define SMB_FCH(Vendor, Device) { 0x##Vendor, 0x##Device },
static const USHORT FchIds[][2] = {
#include "smbpci.h"
};
#undef SMB_FCH
#undef SMB_INTEL

/* ICH, ICH0, ICH2, ICH3: no block buffer */
static const USHORT I801NoBuf[] = { 0x2413, 0x2423, 0x2443, 0x2483 };

#define AMD_HUDSON2         0x780B
#define AMD_KERNCZ          0x790B

/* ------------------------------------------------------------------ */
/* AMD power management registers                                       */
/* ------------------------------------------------------------------ */

static UCHAR PmRead(SMB_HOST *h, UCHAR Reg)
{
#ifdef PLAT_SMB_BOUND
    UCHAR value;

    if (Checked(h, PlatSmbPmRead8(h->Binding.Pm, Reg, &value)) != PLAT_SMB_OK) return 0xff;
    return value;
#else
    if (h->UseMmio && h->PmMmio != NULL) {
        return MmioRd8(h->PmMmio + Reg);
    }
    OsOut8(SB800_PM_IDX, Reg);
    return OsIn8(SB800_PM_IDX + 1);
#endif
}

static void PmWrite(SMB_HOST *h, UCHAR Reg, UCHAR Val)
{
#ifdef PLAT_SMB_BOUND
    Checked(h, PlatSmbPmWrite8(h->Binding.Pm, Reg, Val));
#else
    if (h->UseMmio && h->PmMmio != NULL) {
        MmioWr8(h->PmMmio + Reg, Val);
        return;
    }
    OsOut8(SB800_PM_IDX, Reg);
    OsOut8(SB800_PM_IDX + 1, Val);
#endif
}

/* port select; returns the previous selection (shifted, as in the register) */
static UCHAR PortSel(SMB_HOST *h, UCHAR Port)
{
    UCHAR v, n;

    Port &= h->PortMask;
    v = PmRead(h, h->PortReg);
    n = (UCHAR)((v & ~h->PortMask) | Port);
    if (n != v) PmWrite(h, h->PortReg, n);
    return (UCHAR)(v & h->PortMask);
}

static void ImcWrite(SMB_HOST *h, UCHAR Idx, UCHAR Val)
{
#ifdef PLAT_SMB_BOUND
    Checked(h, PlatSmbImcWrite8(h->Binding.Imc, Idx, Val));
#else
    (void)h;
    OsOut8(KERNCZ_IMC_IDX, Idx);
    OsOut8(KERNCZ_IMC_DATA, Val);
#endif
}

static UCHAR ImcRead(SMB_HOST *h, UCHAR Idx)
{
#ifdef PLAT_SMB_BOUND
    UCHAR value;

    if (Checked(h, PlatSmbImcRead8(h->Binding.Imc, Idx, &value)) != PLAT_SMB_OK) return 0xff;
    return value;
#else
    (void)h;
    OsOut8(KERNCZ_IMC_IDX, Idx);
    return OsIn8(KERNCZ_IMC_DATA);
#endif
}

/* IMC mailbox command 96h: B4h = the host takes the bus, B5h = gives it back */
static BOOLEAN ImcMailbox(SMB_HOST *h, UCHAR Flag)
{
    ULONG i;

    ImcWrite(h, 0x82, 0x00);
    ImcWrite(h, 0x83, Flag);
    ImcWrite(h, 0x80, 0x96);
    for (i = 0; i < 200; i++) {
#ifdef PLAT_SMB_BOUND
        if (h->AccessError != PLAT_SMB_OK) return FALSE;
#endif
        if (ImcRead(h, 0x82) == 0xFA) {
            return TRUE;
        }
        OsStallUs(100);
    }
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* probing                                                              */
/* ------------------------------------------------------------------ */

static BOOLEAN InList(const USHORT *L, ULONG N, USHORT Id)
{
    ULONG i;

    for (i = 0; i < N; i++) {
        if (L[i] == Id) {
            return TRUE;
        }
    }
    return FALSE;
}

static SMB_HOST *NewHost(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Id, UCHAR Type)
{
    SMB_HOST *h;
    int i;

    for (i = 0; i < SmbHostCount; i++) {
        if (Hosts[i]->Bus == Bus && Hosts[i]->Dev == Dev && Hosts[i]->Fn == Fn) {
            return NULL;
        }
    }
    if (SmbHostCount >= MAX_HOST) {
        return NULL;
    }
    h = (SMB_HOST *)OsAlloc(sizeof(SMB_HOST));
    if (h == NULL) {
        return NULL;
    }
    h->Type = Type;
    h->Bus = Bus;
    h->Dev = Dev;
    h->Fn = Fn;
    h->Vendor = (USHORT)Id;
    h->Device = (USHORT)(Id >> 16);
#ifndef PLAT_SMB_WDM
    h->Rev = (UCHAR)OsPciRead(Bus, Dev, Fn, 8, 1);
#endif
    h->Ports = 1;
    return h;
}

#ifndef PLAT_SMB_BOUND
static void I801Probe(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Id)
{
    ULONG bar = OsPciRead(Bus, Dev, Fn, 0x20, 4), cmd;
    UCHAR cfg;
    SMB_HOST *h;

    if (!(bar & 1) || (bar & 0xFFE0) == 0) {
        UsbLog(LOG_INFO, "smbus: Intel SMBus %04x at %02x:%02x.%u has no I/O base (hidden or off)\n",
               (USHORT)(Id >> 16), Bus, Dev, Fn);
        return;
    }
    h = NewHost(Bus, Dev, Fn, Id, HT_I801);
    if (h == NULL) {
        return;
    }
    h->Base = (USHORT)(bar & 0xFFE0);
    if (!Claim(h, h->Base, 0, FALSE, FALSE)) {
        UsbLog(LOG_INFO, "smbus: %02x:%02x.%u has no usable SMBus register window\n", Bus, Dev, Fn);
        OsFree(h);
        return;
    }
    h->BlockBuffer = (UCHAR)!InList(I801NoBuf, sizeof(I801NoBuf) / sizeof(I801NoBuf[0]), h->Device);
    cmd = OsPciRead(Bus, Dev, Fn, 4, 2);
    if (!(cmd & 1)) {
        OsPciWrite(Bus, Dev, Fn, 4, cmd | 1, 2);           /* I/O decoding */
    }
    /* host enabled, SMBus (not I2C) timing, as Linux sets it */
    cfg = (UCHAR)OsPciRead(Bus, Dev, Fn, I_HSTCFG, 1);
    if ((cfg & (HSTCFG_HST_EN | HSTCFG_I2C_EN)) != HSTCFG_HST_EN) {
        OsPciWrite(Bus, Dev, Fn, I_HSTCFG, (cfg & ~HSTCFG_I2C_EN) | HSTCFG_HST_EN, 1);
    }
    if (h->BlockBuffer) {
        HOUT(h, I_AUXCTL, HIN(h, I_AUXCTL) & ~(AUX_CRC | AUX_E32B));
    }
    UsbFormat(h->Name, sizeof(h->Name), "Intel SMBus %04X at %02x:%02x.%u", h->Device, Bus, Dev, Fn);
    UsbLog(LOG_INFO, "smbus: %s, I/O %04x, host config %02x%s%s\n", h->Name, h->Base, cfg,
           h->BlockBuffer ? ", block buffer" : "", (cfg & HSTCFG_SMI_EN) ? ", SMI#" : "");
    Hosts[SmbHostCount++] = h;
}

#endif

/* Read the current FCH decode before touching a retained transaction. */
#ifndef PLAT_SMB_BOUND
static USHORT FchDecodeBase(SMB_HOST *h)
{
    BOOLEAN kerncz = (BOOLEAN)(h->Device == AMD_KERNCZ);
    UCHAR smbEn = (UCHAR)(((h->Vendor == 0x1022 && h->Device == AMD_HUDSON2 && h->Rev >= 0x41) ||
                           (h->Vendor == 0x1022 && kerncz && h->Rev >= 0x49) ||
                           (h->Vendor == 0x1D94 && kerncz)) ? 0x00 : 0x2C);
    UCHAR lo = PmRead(h, smbEn);
    UCHAR hi = PmRead(h, (UCHAR)(smbEn + 1));

    if (lo == 0xFF && hi == 0xFF) return 0;
    if (smbEn == 0) return (lo & 0x10) ? (USHORT)(hi << 8) : 0;
    return (lo & 1) ? (USHORT)(((hi << 8) | lo) & 0xFFE0) : 0;
}
#endif

/* Re-read the firmware-selected routing after decode becomes available.
   With an outstanding hand-off, the old routing is needed for Release. */
static void FchSetup(SMB_HOST *h)
{
    BOOLEAN kerncz = (BOOLEAN)(h->Device == AMD_KERNCZ);

    /* the port select register */
    if (h->Vendor == 0x1022 || h->Vendor == 0x1D94) {
        if (kerncz || (h->Device == AMD_HUDSON2 && h->Rev >= 0x1F)) {
            h->PortReg = 0x02;                              /* DecodeEn bits 20:19 */
            h->PortMask = 0x18;
            h->PortShift = 3;
            h->Ports = 2;
        } else {
            h->PortReg = 0x2E;
            h->PortMask = 0x06;
            h->PortShift = 1;
            h->Ports = 4;
        }
    } else {
        h->PortReg = (UCHAR)((PmRead(h, 0x2F) & 0x01) ? 0x2E : 0x2C);
        h->PortMask = 0x06;
        h->PortShift = 1;
        h->Ports = 4;
    }
#ifdef PLAT_SMB_BOUND
    h->NotifyImc = (UCHAR)(h->Binding.Imc != 0);
#else
    h->NotifyImc = 0;
    /* KERNCZ: is the IMC running (LPC bridge 00:14.3, register 40h bit 7)? */
    if (kerncz) {
        ULONG lpc = OsPciRead(0, 0x14, 3, 0, 4);
        if (((lpc & 0xFFFF) == 0x1022 || (lpc & 0xFFFF) == 0x1D94) && (OsPciRead(0, 0x14, 3, 0x40, 1) & 0x80)) {
            h->NotifyImc = 1;
        }
    }
#endif
}


#ifndef PLAT_SMB_BOUND
static void FchProbe(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Id)
{
    SMB_HOST *h = NewHost(Bus, Dev, Fn, Id, HT_FCH);
    ULONG pm = SB800_PM_IDX;

    if (h == NULL) {
        return;
    }
    /* PM registers through memory on KERNCZ 51h and later (0CD6h may be off there) */
    if (h->Vendor == 0x1022 && h->Device == AMD_KERNCZ && h->Rev >= 0x51) {
        if (!Claim(h, 0, FCH_PM_MMIO, TRUE, FALSE)) goto failed;
        h->PmMmio = (UCHAR *)OsMapMmio(0, FCH_PM_MMIO, 8);
        if (h->PmMmio != NULL) pm = FCH_PM_MMIO;
        h->UseMmio = (UCHAR)(h->PmMmio != NULL);
    }
    if (!Claim(h, 0, pm, h->UseMmio, FALSE)) goto failed;
    h->Base = FchDecodeBase(h);
    if (h->Base == 0) {
        UsbLog(LOG_INFO, "smbus: AMD SMBus %04x at %02x:%02x.%u not enabled\n", h->Device, Bus, Dev, Fn);
        goto failed;
    }
    FchSetup(h);
    if (!Claim(h, h->Base, pm, h->UseMmio, h->NotifyImc)) goto failed;
    UsbFormat(h->Name, sizeof(h->Name), "AMD SMBus %04X rev %02X at %02x:%02x.%u", h->Device, h->Rev, Bus, Dev, Fn);
    UsbLog(LOG_INFO, "smbus: %s, I/O %04x, %u ports (select %02x), PM %s%s\n", h->Name, h->Base, h->Ports,
           h->PortReg, h->UseMmio ? "memory" : "0CD6h", h->NotifyImc ? ", IMC" : "");
    Hosts[SmbHostCount++] = h;
    return;

failed:
    if (h->PmMmio != NULL) OsUnmapMmio(h->PmMmio, 8);
    Claim(h, 0, 0, FALSE, FALSE);
    OsFree(h);
}

#else
static void BoundProbe(UCHAR bus, UCHAR dev, UCHAR fn, ULONG id, UCHAR type)
{
    SMB_HOST *h = NewHost(bus, dev, fn, id, type);

    if (h == NULL) return;
    if (BindHost(((ULONG)bus << 8) | (dev << 3) | fn, id, &h->Binding) != PLAT_SMB_OK) {
        OsFree(h);
        return;
    }
#ifdef PLAT_SMB_WDM
    h->Rev = h->Binding.Revision;
#endif
    h->Base = h->Binding.Base;
    h->UseMmio = h->Binding.PmMemory;
    if (type == HT_I801)
        h->BlockBuffer = (UCHAR)!InList(I801NoBuf, sizeof(I801NoBuf) / sizeof(I801NoBuf[0]), h->Device);
    if (type == HT_FCH) FchSetup(h);
    if (h->AccessError != PLAT_SMB_OK) {
        (void)PlatSmbHandBack(h->Binding.Host);
        OsFree(h);
        return;
    }
    UsbFormat(h->Name, sizeof(h->Name), "SMBus %04X at %02x:%02x.%u", h->Device, h->Bus, h->Dev, h->Fn);
    Hosts[SmbHostCount++] = h;
}

static void SmbHostHandBack(SMB_HOST *h)
{
    h->Gone = 1;
    if (h->Binding.Host) (void)PlatSmbHandBack(h->Binding.Host);
    h->Binding.Host = 0;
}

#ifdef PLAT_SMB_LEGACY
void NtSmbShutdown(void)
{
    int i;

    for (i = 0; i < SmbHostCount; i++) {
        SMB_HOST *h = Hosts[i];
        UCHAR tmp[SMB_BLOCK_MAX];

        while (!SmbHostIdle(h) && SmbCollect(h, tmp) == SMB_PENDING) OsStallUs(100);
        SmbHostSettle(h);
        SmbHostHandBack(h);
    }
}
#endif
#endif

void SmbHostProbe(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Id, ULONG Class)
{
    USHORT ven = (USHORT)Id, dev = (USHORT)(Id >> 16);

    ULONG i;

    (void)Class;
#ifdef PLAT_SMB_BOUND
#ifdef PLAT_SMB_LEGACY
    if (!NtSmbEnabled() || Bus != 0) return;
#endif
    if (Id == 0x71138086UL) {
        BoundProbe(Bus, Dev, Fn, Id, HT_PIIX4);
        return;
    }
#endif
    if (ven == 0x8086 && InList(I801Ids, sizeof(I801Ids) / sizeof(I801Ids[0]), dev)) {
#ifdef PLAT_SMB_BOUND
        BoundProbe(Bus, Dev, Fn, Id, HT_I801);
#else
        I801Probe(Bus, Dev, Fn, Id);
#endif
        return;
    }
    for (i = 0; i < sizeof(FchIds) / sizeof(FchIds[0]); i++) {
        if (ven == FchIds[i][0] && dev == FchIds[i][1]) {
#ifdef PLAT_SMB_BOUND
            BoundProbe(Bus, Dev, Fn, Id, HT_FCH);
#else
            if (ven != 0x1002 || OsPciRead(Bus, Dev, Fn, 8, 1) >= 0x40)
                FchProbe(Bus, Dev, Fn, Id);
#endif
            return;
        }
    }
}

SMB_HOST *SmbHostGet(int Index)
{
    return (Index >= 0 && Index < SmbHostCount) ? Hosts[Index] : NULL;
}

int SmbHostPorts(SMB_HOST *H)
{
    return H->Ports;
}

const char *SmbHostName(SMB_HOST *H)
{
    return H->Name;
}

int SmbHostDescribe(SMB_HOST *H, char *Buf, int Size)
{
    return UsbFormat(Buf, Size, "%s io=%04x ports=%u transfers=%u errors=%u waits=%u", H->Type == HT_I801 ? "i801" : "fch",
                     H->Base, H->Ports, H->Transfers, H->Errors, H->Waits);
}

static void Release(SMB_HOST *h);

static BOOLEAN I801Restore(SMB_HOST *h)
{
#ifdef PLAT_SMB_BOUND
    /* The adapter gives back an INUSE that this read latched while busy. */
    UCHAR status = HIN(h, I_HSTSTS);

    if (h->AccessError != PLAT_SMB_OK || (status & (ST_HOST_BUSY | ST_INUSE))) return FALSE;
    Release(h);
    return (BOOLEAN)(h->AccessError == PLAT_SMB_OK);
#else
    UCHAR bus = h->Bus, dev = h->Dev, fn = h->Fn;
    ULONG cmd, bar, cfg;
    ULONG cap, header, pm;
    int i;

    if (OsPciRead(bus, dev, fn, 0, 4) != ((ULONG)h->Device << 16 | h->Vendor)) {
        return FALSE;
    }
    if (OsPciRead(bus, dev, fn, 6, 2) & 0x10) {
        cap = OsPciRead(bus, dev, fn, 0x34, 1) & 0xFC;
        for (i = 0; i < 48 && cap >= 0x40 && cap <= 0xF8; i++) {
            header = OsPciRead(bus, dev, fn, cap, 2);
            if ((header & 0xFF) == 1) {
                pm = OsPciRead(bus, dev, fn, cap + 4, 2);
                if (pm == 0xFFFF) return FALSE;
                if (pm & 3) {
                    OsPciWrite(bus, dev, fn, cap + 4, pm & ~0x8003UL, 2);
                    OsSleepMs(10);
                    if (OsPciRead(bus, dev, fn, cap + 4, 2) & 3) return FALSE;
                }
                break;
            }
            cap = (header >> 8) & 0xFC;
        }
    }
    bar = OsPciRead(bus, dev, fn, 0x20, 4);
    if ((bar & ~0x1FUL) == 0) {
        OsPciWrite(bus, dev, fn, 0x20, h->Base | 1, 4);
        bar = OsPciRead(bus, dev, fn, 0x20, 4);
    }
    if (!(bar & 1) || (bar & ~0x1FUL) != h->Base) return FALSE;

    cmd = OsPciRead(bus, dev, fn, 4, 2);
    if ((cmd & 0xFFFF) == 0xFFFF) return FALSE;
    if (!(cmd & 1)) {
        OsPciWrite(bus, dev, fn, 4, cmd | 1, 2);
        if (!(OsPciRead(bus, dev, fn, 4, 2) & 1)) return FALSE;
    }
    cfg = OsPciRead(bus, dev, fn, I_HSTCFG, 1);
    if (cfg == 0xFF) return FALSE;
    if ((cfg & (HSTCFG_HST_EN | HSTCFG_I2C_EN)) != HSTCFG_HST_EN) {
        OsPciWrite(bus, dev, fn, I_HSTCFG, (cfg & ~HSTCFG_I2C_EN) | HSTCFG_HST_EN, 1);
        cfg = OsPciRead(bus, dev, fn, I_HSTCFG, 1);
        if ((cfg & (HSTCFG_HST_EN | HSTCFG_I2C_EN)) != HSTCFG_HST_EN) return FALSE;
    }
    if (h->BlockBuffer) {
        /* Reading status claims INUSE only when idle and unowned.
           A wake must never take over a firmware-owned semaphore. */
        if (HIN(h, I_HSTSTS) & (ST_HOST_BUSY | ST_INUSE)) return FALSE;
        Release(h);
    }
    return TRUE;
#endif
}

static BOOLEAN FchRestore(SMB_HOST *h)
{
    UCHAR status;
#ifndef PLAT_SMB_BOUND
    USHORT base;
#endif

#ifndef PLAT_SMB_BOUND
    base = FchDecodeBase(h);
    if (ClaimHost != NULL) {
        ULONG pm = h->UseMmio ? FCH_PM_MMIO : SB800_PM_IDX;
        if (base == 0 || (h->HeldBase != 0 && base != h->HeldBase) ||
            !Claim(h, base, pm, h->UseMmio, h->NotifyImc)) return FALSE;
    }
    h->Base = base;
    if (h->Base == 0 || (h->HeldBase != 0 && h->Base != h->HeldBase)) return FALSE;
#endif
    status = HIN(h, I_HSTSTS);
    if (status == 0xFF) {
#ifdef PLAT_SMB_BOUND
        if (h->AccessError == PLAT_SMB_NOT_READY) SmbHostHandBack(h);
#else
        h->Base = 0;
#endif                    /* decoded but inaccessible */
        return FALSE;
    }
    if (h->HeldBase != 0) {
        if (status & ST_HOST_BUSY) return FALSE;
        HOUT(h, I_HSTSTS, status);
        Release(h);
#ifdef PLAT_SMB_BOUND
        if (h->AccessError != PLAT_SMB_OK) return FALSE;
#endif
        h->HeldBase = 0;
    }
    FchSetup(h);
#ifdef PLAT_SMB_BOUND
    if (h->AccessError != PLAT_SMB_OK) return FALSE;
#else
    if (ClaimHost != NULL && !Claim(h, h->Base, h->UseMmio ? FCH_PM_MMIO : SB800_PM_IDX,
                                    h->UseMmio, h->NotifyImc)) return FALSE;
#endif
    return TRUE;
}

/* PASSIVE_LEVEL worker or paused-worker wake. No locks on entry. Intel PCI
   fallback accesses take PciLock individually. FCH uses the retained
   hardware hand-off. WDM masks local interrupts for indexed PM pairs. */
void SmbHostService(SMB_HOST *h)
{
#ifdef PLAT_SMB_BOUND
    if (!h->Binding.Host) return;
#else
    if (h->Type != HT_I801 && h->Type != HT_FCH) return;
#endif
    if (SmbHostReady(h)) return;
    if (h->RestoreDeferred && OsTimeMs() - h->RestoreFailedAt < RESTORE_RETRY_MS) return;

#ifdef PLAT_SMB_BOUND
    h->AccessError = PLAT_SMB_OK;
    if (h->Type == HT_PIIX4) {
        h->Gone = (UCHAR)(HIN(h, I_HSTSTS) == 0xff);
        return;
    }
#endif
    h->Gone = (UCHAR)!(h->Type == HT_I801 ? I801Restore(h) : FchRestore(h));
    /* A busy FCH transfer at the original base may finish at any time.
       Retry promptly to return the hand-off once it stops. */
    h->RestoreDeferred = (BOOLEAN)(h->Gone && (h->HeldBase == 0 || h->Base != h->HeldBase));
    if (h->RestoreDeferred) h->RestoreFailedAt = OsTimeMs();
}

BOOLEAN SmbHostReady(SMB_HOST *h)
{
    return (BOOLEAN)(!h->Gone && h->HeldBase == 0);
}

/* PASSIVE_LEVEL with the worker paused. No locks on entry. Takes the PCI
   fallback lock per config access and the log lock separately. Intel
   takes INUSE only when idle. FCH may release a retained hand-off. */
void SmbHostStart(SMB_HOST *h)
{
    h->Gone = 1;
    h->RestoreDeferred = FALSE;
    SmbHostService(h);
    if (!SmbHostReady(h)) UsbLog(LOG_INFO, "smbus: %s unavailable after wake\n", h->Name);
}

/* ------------------------------------------------------------------ */
/* transfers                                                            */
/* ------------------------------------------------------------------ */

/* takes the host for a transfer: semaphore, port */
static int Acquire(SMB_HOST *h, UCHAR Port, BOOLEAN Block)
{
    UCHAR st;

    if (h->Type == HT_I801) {
        st = HIN(h, I_HSTSTS);                               /* sets INUSE_STS when it was clear */
#ifdef PLAT_SMB_BOUND
        if (h->AccessError != PLAT_SMB_OK) {
            if (h->AccessError == PLAT_SMB_NOT_READY) SmbHostHandBack(h);
            return h->AccessError;
        }
#endif
        if (st & ST_HOST_BUSY) {
            h->Waits++;
            return SMB_BUSY;
        }
        if (st & ST_INUSE) {
#ifdef PLAT_SMB_BOUND
            /* Held elsewhere. A busy read's own latch was already given back. */
            h->Waits++;
            return SMB_BUSY;
#else
            /* held by the firmware; a semaphore nobody gives back for a second is a stale one */
            if (h->InUseSince == 0) {
                h->InUseSince = OsTimeMs() | 1;
            }
            if ((LONG)(OsTimeMs() - h->InUseSince) < 1000) {    /* the stamp may be 1 ms ahead */
                h->Waits++;
                return SMB_BUSY;
            }
            UsbLog(LOG_INFO, "smbus: %s: INUSE_STS stays set, taken over\n", h->Name);
#endif
        }
        h->InUseSince = 0;
        if (st & ST_FLAGS) {
            HOUT(h, I_HSTSTS, st & ST_FLAGS);
        }
#ifndef PLAT_SMB_BOUND
        if (h->BlockBuffer) {
            UCHAR a = HIN(h, I_AUXCTL);
            if (HIN(h, I_AUXSTS) & 1) {
                HOUT(h, I_AUXSTS, 1);
            }
            HOUT(h, I_AUXCTL, (a & ~(AUX_CRC | AUX_E32B)) | (Block ? AUX_E32B : 0));
        }
#else
        return h->AccessError;
#endif
        return SMB_OK;
    }
#ifdef PLAT_SMB_BOUND
    if (h->Type == HT_PIIX4) {
        st = HIN(h, I_HSTSTS);
        if (h->AccessError != PLAT_SMB_OK) return h->AccessError;
        if (st & ST_HOST_BUSY) return SMB_BUSY;
        HOUT(h, I_HSTSTS, st);
        return h->AccessError;
    }
    st = HIN(h, I_HSTSTS);
    if (h->AccessError != PLAT_SMB_OK) return h->AccessError;
    if (st & ST_HOST_BUSY) return SMB_BUSY;
#endif
    /* AMD: the SMBus semaphore (the IMC and the firmware share the controller) */
    h->SlvCnt = HIN(h, P_SLVCNT);
#ifdef PLAT_SMB_BOUND
    if (h->AccessError != PLAT_SMB_OK) return h->AccessError;
    if (h->SlvCnt & 0x10) return SMB_BUSY;
    HostUnwind(h->Binding.Bdf, SMB_RETAIN_RESTORE);
#endif
    HOUT(h, P_SLVCNT, h->SlvCnt | 0x10);
    h->SlvCnt = HIN(h, P_SLVCNT);
#ifdef PLAT_SMB_BOUND
    if (h->AccessError != PLAT_SMB_OK) {
        SmbHostHandBack(h);
        return h->AccessError;
    }
#endif
    if (!(h->SlvCnt & 0x10)) {
#ifdef PLAT_SMB_BOUND
        HostUnwind(h->Binding.Bdf, 0);
#endif
        h->Waits++;
        return SMB_BUSY;
    }
#ifdef PLAT_SMB_BOUND
    h->ImcHeld = 0;
    if (Block && h->NotifyImc) {
        if (!ImcMailbox(h, 0xB4)) {
            HostUnwind(h->Binding.Bdf, SMB_RETAIN_IMC | SMB_RETAIN_RESTORE);
            SmbHostHandBack(h);
            return SMB_ERR;
        }
        h->ImcHeld = 1;
    }
#else
    if (Block && h->NotifyImc && !ImcMailbox(h, 0xB4)) {
        UsbLog(LOG_INFO, "smbus: %s: the IMC does not answer, continuing without it\n", h->Name);
        h->NotifyImc = 0;
    }
#endif
    h->SavedPort = PortSel(h, (UCHAR)(Port << h->PortShift));
#ifdef PLAT_SMB_BOUND
    if ((PmRead(h, h->PortReg) & h->PortMask) != ((Port << h->PortShift) & h->PortMask) ||
        h->AccessError != PLAT_SMB_OK) {
        Release(h);
        return SMB_ERR;
    }
#endif
    st = HIN(h, I_HSTSTS);
#ifdef PLAT_SMB_BOUND
    if (h->AccessError != PLAT_SMB_OK) {
        SmbHostHandBack(h);
        return h->AccessError;
    }
    if (st & ST_HOST_BUSY) {
        h->Gone = 1;
        h->HeldBase = h->Base;
        HostUnwind(h->Binding.Bdf, SMB_RETAIN_BUSY | SMB_RETAIN_RESTORE);
        return SMB_BUSY;
    }
    if (st) HOUT(h, I_HSTSTS, st);
    if (h->AccessError != PLAT_SMB_OK) SmbHostHandBack(h);
    return h->AccessError;
#else
    if (st != 0) {
        HOUT(h, I_HSTSTS, st);
        if (HIN(h, I_HSTSTS) & ST_HOST_BUSY) {
            PortSel(h, h->SavedPort);
            HOUT(h, P_SLVCNT, h->SlvCnt | 0x20);
            if (Block && h->NotifyImc) {
                ImcMailbox(h, 0xB5);
            }
            h->Waits++;
            return SMB_BUSY;
        }
    }
    return SMB_OK;
#endif
}

static void Release(SMB_HOST *h)
{
#ifdef PLAT_SMB_BOUND
    UCHAR reason = 0;

    if (h->Type == HT_I801) {
        if (HOUT(h, I_HSTSTS, ST_INUSE | ST_FLAGS) != PLAT_SMB_OK) {
            HostUnwind(h->Binding.Bdf, SMB_RETAIN_RESTORE);
            SmbHostHandBack(h);
        }
    } else if (h->Type == HT_FCH) {
        PortSel(h, h->SavedPort);
        if ((PmRead(h, h->PortReg) & h->PortMask) != h->SavedPort)
            reason |= SMB_RETAIN_RESTORE;
        HOUT(h, P_SLVCNT, h->SlvCnt | 0x20);
        if (HIN(h, P_SLVCNT) & 0x10) reason |= SMB_RETAIN_RESTORE;
        if (h->ImcHeld && !ImcMailbox(h, 0xB5)) reason |= SMB_RETAIN_IMC;
        h->ImcHeld = 0;
        if (h->AccessError != PLAT_SMB_OK) reason |= SMB_RETAIN_RESTORE;
        HostUnwind(h->Binding.Bdf, reason);
        if (reason) SmbHostHandBack(h);
    }
#else
    if (h->Type == HT_I801) {
        if (h->BlockBuffer) {
            HOUT(h, I_AUXCTL, HIN(h, I_AUXCTL) & ~(AUX_CRC | AUX_E32B));
        }
        HOUT(h, I_HSTSTS, ST_INUSE | ST_FLAGS);              /* the semaphore goes back */
        return;
    }
    PortSel(h, h->SavedPort);
    HOUT(h, P_SLVCNT, h->SlvCnt | 0x20);
    if (h->NotifyImc && (h->Op == OP_READ_BLOCK || h->Op == OP_WRITE_BLOCK)) {
        ImcMailbox(h, 0xB5);
    }
#endif
}

#ifdef PLAT_SMB_BOUND
static int Pace(SMB_HOST *h, UCHAR address, UCHAR command, const UCHAR *write, UCHAR len)
{
    UCHAR wire, used;
    int r;

    /* The adapter services the bytes in its deadline section, where no
       interrupt, DPC or thread can delay them. */
    r = PlatSmbPacedBlock(h->Binding.Registers, address, command, write, len,
                         write ? NULL : h->PacedData, (UCHAR)(write ? 0 : SMB_BLOCK_MAX), &wire, &used);
    if (r != PLAT_SMB_OK) return r;
    h->PacedResult = used;
    h->PacedDone = h->Busy = 1;
    h->Transfers++;
    return SMB_OK;
}
#endif

static int Start(SMB_HOST *h, UCHAR Port, UCHAR Op, UCHAR Addr, UCHAR Cmd, const UCHAR *W, ULONG Wl)
{
    BOOLEAN block = (BOOLEAN)(Op == OP_READ_BLOCK || Op == OP_WRITE_BLOCK);
    BOOLEAN read = (BOOLEAN)(Op == OP_READ_BYTE_DATA || Op == OP_READ_BLOCK);
    UCHAR x = Op == OP_WRITE_BYTE ? X_BYTE : Op == OP_READ_BYTE_DATA ? X_BYTE_DATA : X_BLOCK;
    ULONG i;
    int r;

    if (!SmbHostReady(h)) {
        return SMB_ERR;
    }
    if (h->Busy) {
        return SMB_BUSY;
    }
    if (Port >= h->Ports || (block && Wl > SMB_BLOCK_MAX) || (Op == OP_WRITE_BLOCK && Wl == 0)) {
        return SMB_ERR;
    }
#ifdef PLAT_SMB_BOUND
    h->AccessError = PLAT_SMB_OK;
    if (h->Type == HT_I801 && block && !h->BlockBuffer)
        return Pace(h, Addr, Cmd, W, (UCHAR)Wl);
#endif
    r = Acquire(h, Port, block);
    if (r != SMB_OK) {
        return r;
    }
#ifdef PLAT_SMB_BOUND
    if (h->Type == HT_I801 && h->BlockBuffer) {
        UCHAR aux;
        int auxResult = PlatSmbRead8(h->Binding.Registers, I_AUXCTL, &aux);

        if (auxResult == PLAT_SMB_OK) {
            auxResult = PlatSmbWrite8(h->Binding.Registers, I_AUXCTL,
                                      (UCHAR)((aux & ~(AUX_CRC | AUX_E32B)) | (block ? AUX_E32B : 0)));
        }
        /* Byte protocols can launch with E32B set or unknown. An access
           error due to lost authority or arbitration still blocks START. */
        if (auxResult != PLAT_SMB_OK && (block || auxResult != PLAT_SMB_ERR)) {
            Release(h);
            if (!SmbHostReady(h)) return SMB_ERR;
            return auxResult;
        }
        if (HIN(h, I_AUXSTS) & 1) HOUT(h, I_AUXSTS, 1);
    }
#endif
    h->Op = Op;
    h->WLen = (UCHAR)Wl;
    for (i = 0; i < Wl && i < SMB_BLOCK_MAX; i++) {
        h->WBuf[i] = W[i];
    }
    HOUT(h, I_HSTADD, (Addr << 1) | (read ? 1 : 0));
    HOUT(h, I_HSTCMD, Cmd);
    if (Op == OP_WRITE_BLOCK) {
        HOUT(h, I_HSTDAT0, Wl);
        (void)HIN(h, I_HSTCNT);                              /* block buffer index to 0 */
        if (h->Type != HT_I801 || h->BlockBuffer) {
            for (i = 0; i < Wl; i++) {
                HOUT(h, I_BLKDAT, W[i]);
            }
        } else {
            HOUT(h, I_BLKDAT, W[0]);
        }
    }
#ifdef PLAT_SMB_BOUND
    if (h->AccessError != PLAT_SMB_OK) {
        Release(h);
        return h->AccessError;
    }
    /* Forward the actual START value through the adapter for every profile. */
    if (h->Type != HT_I801) HOUT(h, I_HSTCNT, x);
    if (h->AccessError == PLAT_SMB_OK) HOUT(h, I_HSTCNT, x | CNT_START);
    if (h->AccessError != PLAT_SMB_OK) {
        Release(h);
        return h->AccessError;
    }
    if (h->Type != HT_I801) OsStallUs(250);
#endif
    h->Busy = 1;
    h->Started = OsTimeMs();
    h->Transfers++;
#ifndef PLAT_SMB_BOUND
    if (h->Type == HT_FCH) {
        HOUT(h, I_HSTCNT, x);
        HOUT(h, I_HSTCNT, HIN(h, I_HSTCNT) | CNT_START);
        OsStallUs(250);                                     /* PIIX4 errata: wait before the first look */
    } else {
        HOUT(h, I_HSTCNT, x | CNT_START);
    }
#endif
    return SMB_OK;
}

static int ErrCode(UCHAR St)
{
    if (St & ST_DEV_ERR) return SMB_NACK;
    if (St & (ST_BUS_ERR | ST_FAILED)) return SMB_ERR;
    return SMB_OK;
}


#ifndef PLAT_SMB_BOUND
/* i801 without block buffer (ICH2, ICH3): the bytes of a block transfer one by one, polled */
static int ByteByByte(SMB_HOST *h, UCHAR *Buf)
{
    BOOLEAN read = (BOOLEAN)(h->Op == OP_READ_BLOCK);
    ULONG len = read ? 0 : h->WLen, i, t;
    UCHAR st = 0;
    int r;

    for (i = 1; read ? (len == 0 || i <= len) : i <= len; i++) {
        for (t = 0; t < 2000; t++) {                       /* ~20 ms per byte */
            st = HIN(h, I_HSTSTS);
            if (st & (ST_ERRORS | ST_BYTE_DONE)) {
                break;
            }
            OsStallUs(10);
        }
        if (!(st & ST_BYTE_DONE) || (st & ST_ERRORS)) {
            r = (st & ST_ERRORS) ? ErrCode(st) : SMB_TIMEOUT;
            goto abort;
        }
        if (read && len == 0) {
            len = HIN(h, I_HSTDAT0);
            if (len < 1 || len > SMB_BLOCK_MAX) {
                r = SMB_PROTO;
                goto abort;
            }
        }
        if (read) {
            Buf[i - 1] = HIN(h, I_BLKDAT);
            if (i == len - 1) {
                HOUT(h, I_HSTCNT, X_BLOCK | CNT_LAST_BYTE);
            }
        } else if (i < len) {
            HOUT(h, I_BLKDAT, h->WBuf[i]);
        }
        HOUT(h, I_HSTSTS, ST_BYTE_DONE);
    }
    for (t = 0; t < 2000; t++) {                           /* the end of the transfer */
        st = HIN(h, I_HSTSTS);
        if (!(st & ST_HOST_BUSY) && (st & (ST_INTR | ST_ERRORS))) {
            HOUT(h, I_HSTSTS, st & ST_FLAGS);
            Release(h);
            h->Busy = 0;
            if (st & ST_ERRORS) {
                h->Errors++;
                return ErrCode(st);
            }
            return read ? (int)len : SMB_OK;
        }
        OsStallUs(10);
    }
    r = SMB_TIMEOUT;

abort:
    HOUT(h, I_HSTCNT, CNT_KILL);
    OsStallUs(100);
    HOUT(h, I_HSTCNT, 0);
    HOUT(h, I_HSTSTS, ST_FLAGS);
    Release(h);
    h->Busy = 0;
    h->Errors++;
    return r;
}

#endif

/* end of a transfer: results, status, semaphore; Buf gets the data of a read */
static int Finish(SMB_HOST *h, UCHAR St, UCHAR *Buf)
{
    int error = SMB_OK, r = SMB_OK, i, n;

    if (h->Type != HT_I801 && HIN(h, I_HSTSTS) != 0) {
        HOUT(h, I_HSTSTS, HIN(h, I_HSTSTS));
    } else if (h->Type == HT_I801) {
        HOUT(h, I_HSTSTS, St & ST_FLAGS);
    }
    if (St & ST_ERRORS) {
        error = ErrCode(St);
    } else if (h->Op == OP_READ_BYTE_DATA) {
        r = HIN(h, I_HSTDAT0);
    } else if (h->Op == OP_READ_BLOCK) {
        n = HIN(h, I_HSTDAT0);
        if (n < 1 || n > SMB_BLOCK_MAX) {
            error = SMB_PROTO;
        } else {
            (void)HIN(h, I_HSTCNT);                      /* block buffer index to 0 */
            for (i = 0; i < n; i++) {
                Buf[i] = HIN(h, I_BLKDAT);
            }
            r = n;
        }
    }
    Release(h);
    h->Busy = 0;
#ifdef PLAT_SMB_BOUND
    if (h->AccessError != PLAT_SMB_OK || !h->Binding.Host) return SMB_ERR;
#endif
    if (error != SMB_OK) {
        h->Errors++;
        UsbLog(LOG_DBG, "smbus: %s: address %02x command %02x (%u) failed %d, status %02x\n", h->Name,
               HIN(h, I_HSTADD) >> 1, HIN(h, I_HSTCMD), h->Op, error, St);
        return error;
    }
    return r;
}

/* Read the host status for Poll. Returns 0 when the bound adapter failed
   the read; the host is then unwound and handed back and the transfer ends. */
static int PollStatus(SMB_HOST *h, UCHAR *St)
{
    *St = HIN(h, I_HSTSTS);
#ifdef PLAT_SMB_BOUND
    if (h->AccessError != PLAT_SMB_OK) {
        HostUnwind(h->Binding.Bdf, SMB_RETAIN_RESTORE);
        SmbHostHandBack(h);
        h->Busy = 0;
        return 0;
    }
#endif
    return 1;
}

/* one look at the transfer in progress */
static int Poll(SMB_HOST *h, UCHAR *Buf)
{
    UCHAR st;

    if (!h->Busy) {
        return SMB_ERR;
    }
#ifdef PLAT_SMB_BOUND
    if (h->PacedDone) {
        int i;

        for (i = 0; i < h->PacedResult; ++i) Buf[i] = h->PacedData[i];
        h->PacedDone = h->Busy = 0;
        return h->PacedResult;
    }
#else
    if (h->Type == HT_I801 && !h->BlockBuffer && (h->Op == OP_READ_BLOCK || h->Op == OP_WRITE_BLOCK)) {
        return ByteByByte(h, Buf);
    }
#endif
    if (!PollStatus(h, &st)) {
        return SMB_ERR;
    }
    if (h->Type == HT_I801) {
        if (!(st & ST_HOST_BUSY) && (st & (ST_INTR | ST_ERRORS))) {
            return Finish(h, st, Buf);
        }
    } else if (!(st & ST_HOST_BUSY)) {
        return Finish(h, st, Buf);
    }
    if (OsTimeMs() - h->Started > 100) {
        ULONG i;

        /* A transfer whose START is carried out on the first status read
           (a deferred START of a modelled controller) shows the old status
           on that read, so a late first look sees BUSY for a transfer that is
           already done. Judge again on a fresh read before any KILL. */
        if (!PollStatus(h, &st)) {
            return SMB_ERR;
        }
        if (h->Type == HT_I801) {
            if (!(st & ST_HOST_BUSY) && (st & (ST_INTR | ST_ERRORS))) {
                return Finish(h, st, Buf);
            }
        } else if (!(st & ST_HOST_BUSY)) {
            return Finish(h, st, Buf);
        }

        HOUT(h, I_HSTCNT, CNT_KILL);
        OsStallUs(500);
        HOUT(h, I_HSTCNT, 0);
#ifdef PLAT_SMB_BOUND
        /* Sample the KILL outcome through the adapter on every profile, so
           its terminal flag is seen before the flags are cleared. */
        {
#else
        if (h->Type == HT_FCH) {
#endif
            for (i = 0; i < 100 && (HIN(h, I_HSTSTS) & ST_HOST_BUSY); i++) {
                OsStallUs(10);
            }
            if (HIN(h, I_HSTSTS) & ST_HOST_BUSY) {
                h->Gone = 1;
                h->HeldBase = h->Base;
#ifdef PLAT_SMB_BOUND
                HostUnwind(h->Binding.Bdf, SMB_RETAIN_BUSY | SMB_RETAIN_RESTORE);
                if (h->Type != HT_FCH) SmbHostHandBack(h);
#endif
            }
        }
        if (h->HeldBase == 0) {
            HOUT(h, I_HSTSTS, h->Type == HT_I801 ? ST_FLAGS : HIN(h, I_HSTSTS));
            Release(h);
        }
        h->Busy = 0;
        h->Errors++;
        UsbLog(LOG_ERR, "smbus: %s: transfer timed out (status %02x)\n", h->Name, st);
        return SMB_TIMEOUT;
    }
    return SMB_PENDING;
}

#ifdef PLAT_SMB_BOUND
static int EngineStatus(int status)
{
    /* Preserve the engine's status vocabulary at the pad interface. */
    if (status >= 0 || (status >= SMB_PROTO && status <= SMB_BUSY)) return status;
    return SMB_ERR;
}
#endif

ULONG SmbHostWaited = 0;

/* Passive level: the clock that bounds both loops advances. */
static int Sync(SMB_HOST *h, UCHAR Port, UCHAR Op, UCHAR Addr, UCHAR Cmd, const UCHAR *W, ULONG Wl, UCHAR *Buf)
{
    ULONG t0 = OsTimeMs(), last = t0;
    UCHAR tmp[SMB_BLOCK_MAX];
    int r;

    for (;;) {
        r = Start(h, Port, Op, Addr, Cmd, W, Wl);
        if (r != SMB_BUSY || OsTimeMs() - t0 > 200) {
            SmbHostWaited += (r == SMB_BUSY ? OsTimeMs() : last) - t0;
            break;
        }
        last = OsTimeMs();      /* the transfer may run in Start: its time is no wait */
        OsStallUs(500);
    }
    if (r != SMB_OK) {
#ifdef PLAT_SMB_BOUND
        return EngineStatus(r);
#else
        return r;
#endif
    }
    for (;;) {
        r = Poll(h, Buf != NULL ? Buf : tmp);
        if (r != SMB_PENDING) {
            return r;
        }
        OsStallUs(50);
    }
}

int SmbReadByteData(SMB_HOST *H, UCHAR Port, UCHAR Addr, UCHAR Cmd)
{
    return Sync(H, Port, OP_READ_BYTE_DATA, Addr, Cmd, NULL, 0, NULL);
}

int SmbWriteByte(SMB_HOST *H, UCHAR Port, UCHAR Addr, UCHAR Cmd)
{
    return Sync(H, Port, OP_WRITE_BYTE, Addr, Cmd, NULL, 0, NULL);
}

int SmbReadBlock(SMB_HOST *H, UCHAR Port, UCHAR Addr, UCHAR Cmd, UCHAR *Buf)
{
    return Sync(H, Port, OP_READ_BLOCK, Addr, Cmd, NULL, 0, Buf);
}

int SmbWriteBlock(SMB_HOST *H, UCHAR Port, UCHAR Addr, UCHAR Cmd, const UCHAR *Buf, ULONG Len)
{
    return Sync(H, Port, OP_WRITE_BLOCK, Addr, Cmd, Buf, Len, NULL);
}

int SmbStartReadBlock(SMB_HOST *H, UCHAR Port, UCHAR Addr, UCHAR Cmd)
{
#ifdef PLAT_SMB_BOUND
    return EngineStatus(Start(H, Port, OP_READ_BLOCK, Addr, Cmd, NULL, 0));
#else
    return Start(H, Port, OP_READ_BLOCK, Addr, Cmd, NULL, 0);
#endif
}

int SmbCollect(SMB_HOST *H, UCHAR *Buf)
{
    return Poll(H, Buf);
}

/* Stop, shutdown or D3: return an FCH hand-off kept after a busy
   observation once the controller is idle, without the retry back-off.
   A controller that is still busy keeps the hand-off retained. */
void SmbHostSettle(SMB_HOST *H)
{
#ifdef PLAT_SMB_BOUND
    if (H->Binding.Host && H->HeldBase != 0) {
        H->RestoreDeferred = FALSE;
        SmbHostService(H);
    }
#else
    (void)H;
#endif
}

BOOLEAN SmbHostIdle(SMB_HOST *H)
{
    return (BOOLEAN)!H->Busy;
}
