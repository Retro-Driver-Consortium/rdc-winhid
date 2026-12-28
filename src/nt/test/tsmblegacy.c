/* Exercise the legacy claim owner, adapter and NT engine together. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ntdrv.h"
#include "platsmb.h"
#include "smbtp.h"
/* Use the actual owner with a timing hook that can admit the fake bus. */
#define PlatSmbOwner FixtureProductionOwner
#include "platclaim.c"
#undef PlatSmbOwner

static DRIVER_OBJECT Driver;
static ULONG Id, Command, Mode, Accesses, Starts, AuxAccesses;
static UCHAR Config, Aux, Status, Slave, PmIndex, ImcIndex;
static UCHAR Pm[256], Imc[256];
static ULONG Acquires, Releases;
static BOOLEAN ImcTimeout, IgnoreCommand, MapPm;
static UCHAR PmMemory[8], Revision = 0x49;
static ULONG Reports, ReportFailsAt, ReportErrorAt, ReportedRanges;
static struct {
    ULONG Size;
    ULONG Data[(sizeof(CM_RESOURCE_LIST) +
                3 * NT_SMB_MAX_HOSTS * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR) + 3) / 4];
} ReportAttempts[16];
static BOOLEAN IgnoreAux, LoseAux, AdmitPaced, Stuck, FineClock, LateStart, Hang, BusyOnPort;
static ULONG PaceChecks, Clock, Yields, Kills, SectionKills, Sections;
static KIRQL Irql = PASSIVE_LEVEL, StartIrql = PASSIVE_LEVEL;
/* Count the production pacing qualification at each adapter check. */
static int TestPacedReady(const SMB_OWNER_GRANT *grant)
{
    PaceChecks++;
    return SmbPacedReady(grant);
}

const PLAT_SMB_OWNER_HOOKS PlatSmbOwner = {
    SmbLock, SmbUnlock, SmbContext, SmbClaim, SmbCurrent, SmbPciRead, SmbPciWrite,
    SmbMap, SmbUnmap, SmbRead8, SmbWrite8, SmbNowUs, SmbDelayUs, TestPacedReady,
    SmbEnter, SmbLeave, SmbSectionRead8, SmbSectionWrite8,
    OsAlloc, OsFree, SmbFinish, SmbRetain, NULL
};

#define CHECK(test) do { if (!(test)) { \
    printf("FAIL line %d: %s\n", __LINE__, #test); exit(1); \
} } while (0)

ULONG OsGetConfig(const char *name, ULONG fallback)
{
    return strcmp(name, "Smbus") == 0 ? Mode : fallback;
}

ULONG OsPciRead(UCHAR bus, UCHAR dev, UCHAR fn, ULONG off, int width)
{
    CHECK(bus == 0);
    Accesses++;
    if (dev == 0x14 && fn == 3) return off == 0 ? 0x790e1022 : 0x80;
    CHECK(dev < 8 && fn == 0);
    switch (off) {
    case 0: CHECK(width == 4); return Id;
    case 4: CHECK(width == 2 || width == 1); return Command;
    case 8: CHECK(width == 1); return Id == 0x790b1022 ? Revision : 0;
    case 0x20: CHECK(width == 4); return 0x1001 + dev * 32;
    case 0x40: CHECK(width == 1); return Config;
    case 0x90: CHECK(width == 4); return 0x1001;
    }
    return 0;
}

void OsPciWrite(UCHAR bus, UCHAR dev, UCHAR fn, ULONG off, ULONG value, int width)
{
    CHECK(bus == 0 && dev < 8 && fn == 0);
    Accesses++;
    if (off == 4) {
        CHECK((width == 2 || width == 1) && ((value ^ Command) & ~1UL) == 0);
        if (!IgnoreCommand) Command = value;
    } else {
        CHECK(off == 0x40 && width == 1 && ((value ^ Config) & ~5UL) == 0);
        Config = (UCHAR)value;
    }
}

UCHAR OsIn8(ULONG port)
{
    Accesses++;
    if (port == 0xcd7) return Pm[PmIndex];
    if (port == 0x3f) return Imc[ImcIndex];
    switch (port & 31) {
    case 0: {
        UCHAR sampled = Status;
        if ((USHORT)Id == 0x8086 && Id != 0x71138086) Status |= 0x40;
        return sampled;
    }
    case 8: return Slave;
    case 5: return 1;
    case 7: return 0x71;
    case 12: AuxAccesses++; return 0;
    case 13: AuxAccesses++; return LoseAux ? 0xff : Aux;
    }
    return 0;
}

void OsOut8(ULONG port, UCHAR value)
{
    Accesses++;
    if (port == 0xcd6) { PmIndex = value; return; }
    if (port == 0xcd7) {
        Pm[PmIndex] = value;
        /* Another agent's transfer shows up after the port is selected. */
        if (PmIndex == 2 && BusyOnPort) Status = 1;
        return;
    }
    if (port == 0x3e) { ImcIndex = value; return; }
    if (port == 0x3f) {
        Imc[ImcIndex] = value;
        if (ImcIndex == 0x80 && value == 0x96) {
            if (Imc[0x83] == 0xb4) Acquires++;
            if (Imc[0x83] == 0xb5) Releases++;
            if (!ImcTimeout) Imc[0x82] = 0xfa;
        }
        return;
    }
    switch (port & 31) {
    case 8:
        Slave = (value & 0x20) ? 0 : (UCHAR)(value & 0x10);
        break;
    case 0:
        Status &= ~value;
        if (AdmitPaced && value == 0x80) Status = 0x42;
        break;
    case 2:
        if ((value & 2) && !Stuck) {
            Kills++;
            if (Irql == HIGH_LEVEL) SectionKills++;
            Status = (UCHAR)((Status & 0x40) | 0x10);
        }
        if (value & 0x40) {
            Starts++;
            StartIrql = Irql;
            /* LateStart: BYTE_DONE never comes, so the section must end the
               wait and KILL before it lowers IRQL. */
            if (Stuck || Hang || LateStart) Status = (Status & 0x40) | 1;
            else if ((USHORT)Id == 0x8086 && Id != 0x71138086 &&
                     (value & 0x1c) == 0x14 && !(Aux & 2)) {
                CHECK(AdmitPaced && PaceChecks >= 2);
                Status = 0xc1;
            } else Status = (Status & 0x40) | 2;
        }
        break;
    case 12: AuxAccesses++; break;
    case 13: AuxAccesses++; if (!IgnoreAux) Aux = value; break;
    }
}

void *OsAlloc(ULONG n) { return calloc(1, n); }
void OsFree(void *p) { free(p); }
void OsStallUs(ULONG us) { (void)us; }
ULONG OsTimeMs(void) { static ULONG ms; return ms++; }
ULONGLONG OsTimeUs(void) { return Clock += 3; }
BOOLEAN OsTimeUsFine(void) { return FineClock; }
ULONG OsEnterHigh(void)
{
    ULONG old = Irql;
    CHECK(Irql == PASSIVE_LEVEL);
    Irql = HIGH_LEVEL;
    Sections++;
    return old | 0x100;
}
void OsLeaveHigh(ULONG saved)
{
    CHECK(Irql == HIGH_LEVEL && saved == (PASSIVE_LEVEL | 0x100));
    Irql = (KIRQL)(saved & 0xff);
}
void OsSleepMs(ULONG ms) { (void)ms; Yields++; }
void *OsMapMmio(UCHAR bus, ULONG low, ULONG size)
{
    CHECK(bus == 0 && low == 0xfed80300UL && size == sizeof(PmMemory));
    return MapPm ? PmMemory : NULL;
}
void OsUnmapMmio(void *p, ULONG size) { (void)p; (void)size; }
UCHAR OsMmioRd8(const volatile void *p) { return *(const volatile UCHAR *)p; }
void OsMmioWr8(volatile void *p, UCHAR value) { *(volatile UCHAR *)p = value; }
void UsbLog(ULONG level, const char *format, ...) { (void)level; (void)format; }
int UsbFormat(char *buf, int size, const char *format, ...)
{ (void)size; (void)format; *buf = 0; return 0; }
void UsbMemSet(void *p, int value, ULONG size) { memset(p, value, size); }

KIRQL KeGetCurrentIrql(void) { return Irql; }
VOID KeInitializeEvent(PRKEVENT e, EVENT_TYPE type, BOOLEAN state)
{ (void)type; e->Header.SignalState = state; }
LONG KeSetEvent(PRKEVENT e, KPRIORITY inc, BOOLEAN wait)
{
    (void)inc; (void)wait;
    CHECK(!e->Header.SignalState);
    e->Header.SignalState = 1;
    return 0;
}
NTSTATUS KeWaitForSingleObject(PVOID p, KWAIT_REASON reason, KPROCESSOR_MODE mode,
                               BOOLEAN alert, PLARGE_INTEGER timeout)
{
    PRKEVENT e = p;
    (void)reason; (void)mode; (void)alert; (void)timeout;
    CHECK(e->Header.SignalState);
    e->Header.SignalState = 0;
    return STATUS_SUCCESS;
}
NTSTATUS IoReportResourceUsage(PUNICODE_STRING name, PDRIVER_OBJECT drv,
                               PCM_RESOURCE_LIST dr, ULONG drSize, PDEVICE_OBJECT dev,
                               PCM_RESOURCE_LIST res, ULONG resSize, BOOLEAN override,
                               PBOOLEAN conflict)
{
    (void)name; (void)dev; (void)res; (void)resSize; (void)override;
    CHECK(drv == &Driver);
    CHECK(Reports < sizeof(ReportAttempts) / sizeof(ReportAttempts[0]));
    CHECK(drSize <= sizeof(ReportAttempts[0].Data));
    ReportAttempts[Reports].Size = drSize;
    memcpy(ReportAttempts[Reports].Data, dr, drSize);
    Reports++;
    *conflict = (BOOLEAN)(Reports == ReportFailsAt);
    if (Reports == ReportErrorAt) return STATUS_UNSUCCESSFUL;
    if (!*conflict) ReportedRanges = dr->Count ? dr->List[0].PartialResourceList.Count : 0;
    return STATUS_SUCCESS;
}

static void CheckPortReport(ULONG attempt, ULONG count)
{
    PCM_RESOURCE_LIST report = (PCM_RESOURCE_LIST)ReportAttempts[attempt].Data;
    PCM_FULL_RESOURCE_DESCRIPTOR full = &report->List[0];
    PCM_PARTIAL_RESOURCE_LIST ranges = &full->PartialResourceList;
    ULONG i;

    CHECK(ReportAttempts[attempt].Size ==
          (ULONG)((PUCHAR)&ranges->PartialDescriptors[count] - (PUCHAR)report));
    CHECK(report->Count == 1 && full->InterfaceType == PCIBus && full->BusNumber == 0);
    CHECK(ranges->Count == count);
    for (i = 0; i < count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR range = &ranges->PartialDescriptors[i];

        CHECK(range->Type == CmResourceTypePort);
        CHECK(range->ShareDisposition == CmResourceShareDeviceExclusive);
        CHECK(range->Flags == CM_RESOURCE_PORT_IO);
        CHECK(range->u.Port.Start.LowPart == 0x1000 + i * 32);
        CHECK(range->u.Port.Start.HighPart == 0 && range->u.Port.Length == 32);
    }
}

static SMB_HOST *Probe(UCHAR dev, USHORT device)
{
    int index = SmbHostCount;
    Id = ((ULONG)device << 16) | 0x8086;
    SmbHostProbe(0, dev, 0, Id, 0);
    CHECK(SmbHostCount == index + 1);
    return SmbHostGet(index);
}

int __cdecl main(int argc, char **argv)
{
    UCHAR bytes[SMB_BLOCK_MAX];
    PLAT_SMB_HOST token;
    ULONG prior;
    SMB_HOST *h;

    NtSmbClaimInit(&Driver);
    CHECK(PlatSmbOpenHost(0, PLAT_SMB_CLAIM_LEGACY, &token) == PLAT_SMB_NOT_READY);
    SmbHostProbe(0, 0, 0, 0x24c38086, 0);
    CHECK(Accesses == 0 && SmbHostCount == 0);

    Mode = 1;
    Command = 0x104;
    Config = 0x84;
    if (argc > 1 && strcmp(argv[1], "rollback") == 0) {
        NT_SMB_BINDING binding;
        Id = 0x24c38086;
        ReportFailsAt = 1;
        CHECK(NtSmbBind(0, Id, &binding) == PLAT_SMB_DENIED);
        CHECK(Reports >= 2 && !ReportedRanges && !SmbSlots[0]);
        IgnoreCommand = TRUE;
        CHECK(NtSmbBind(0, Id, &binding) != PLAT_SMB_OK);
        CHECK(!ReportedRanges && !SmbSlots[0] && Command == 0x104);
        IgnoreCommand = FALSE;
        CHECK(NtSmbBind(0, Id, &binding) == PLAT_SMB_OK);
        return 0;
    }
    if (argc > 1 && (strcmp(argv[1], "report-restore") == 0 ||
                     strcmp(argv[1], "report-lost") == 0)) {
        BOOLEAN lost = (BOOLEAN)(strcmp(argv[1], "report-lost") == 0);
        NT_SMB_BINDING first, second;
        UCHAR status;

        Id = 0x24c38086;
        CHECK(NtSmbBind(0, Id, &first) == PLAT_SMB_OK);
        CHECK(Reports == 1);
        CheckPortReport(0, 1);
        ReportFailsAt = Reports + 1;
        if (lost) ReportErrorAt = Reports + 2;
        CHECK(NtSmbBind(8, Id, &second) == PLAT_SMB_DENIED);
        CHECK(Reports == 3);
        CheckPortReport(1, 2);
        CHECK(ReportAttempts[2].Size == ReportAttempts[0].Size);
        CHECK(memcmp(ReportAttempts[2].Data, ReportAttempts[0].Data,
                     ReportAttempts[0].Size) == 0);
        CHECK(lost ? SmbSlots[8] && !SmbSlots[8]->Published && SmbSlots[8]->Retained
                   : SmbSlots[8] == NULL);
        CHECK(NtSmbClaimsCurrent() == !lost);
        if (lost) {
            prior = Accesses;
            CHECK(PlatSmbRead8(first.Registers, 0, &status) == PLAT_SMB_NOT_READY);
            CHECK(PlatSmbOpenHost(0, PLAT_SMB_CLAIM_LEGACY, &token) == PLAT_SMB_NOT_READY);
            CHECK(!SmbSlots[16]);
            CHECK(NtSmbBind(16, Id, &second) == PLAT_SMB_DENIED);
            CHECK(!SmbSlots[16]);
            CHECK(Accesses == prior && Reports == ReportErrorAt);
        } else {
            CHECK(PlatSmbRead8(first.Registers, 0, &status) == PLAT_SMB_OK);
            CHECK(NtSmbBind(8, Id, &second) == PLAT_SMB_OK && ReportedRanges == 2);
        }
        return 0;
    }
    if (argc > 1 && (strcmp(argv[1], "pm-disabled") == 0 ||
                     strcmp(argv[1], "pm-lost") == 0)) {
        BOOLEAN enabled = (BOOLEAN)(strcmp(argv[1], "pm-lost") == 0);
        NT_SMB_BINDING binding;
        UCHAR status;

        Id = 0x790b1022;
        Command = 1;
        Revision = 0x51;
        MapPm = TRUE;
        memset(PmMemory, 0xff, sizeof(PmMemory));
        Pm[0] = 0x10;
        Pm[1] = 0x10;
        if (enabled) {
            PmMemory[0] = Pm[0];
            PmMemory[1] = Pm[1];
            PmMemory[4] = 2;
        }
        CHECK(NtSmbBind(0, Id, &binding) == PLAT_SMB_OK);
        CHECK(binding.PmMemory == enabled && binding.Base == 0x1000 && ReportedRanges == 3);
        if (enabled) {
            PmMemory[4] = 0;
            CHECK(PlatSmbRead8(binding.Registers, 0, &status) == PLAT_SMB_NOT_READY);
        }
        return 0;
    }
    if (argc > 1 && (strcmp(argv[1], "latch") == 0 || strcmp(argv[1], "aux") == 0)) {
        h = Probe(0, 0x24c3);
        if (strcmp(argv[1], "latch") == 0) {
            Status = 0x40; /* A peer already owns the semaphore. */
            CHECK(SmbWriteByte(h, 0, 0x15, 0) == SMB_BUSY && Status == 0x40 && Starts == 0);
            Status = 1; /* A busy status sample latches INUSE, given back at once. */
            CHECK(SmbWriteByte(h, 0, 0x15, 0) == SMB_BUSY && Status == 1 && Starts == 0);
            Status &= ~1;
            CHECK(SmbReadByteData(h, 0, 0x15, 0xa8) == 1);
            CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == 1);
            CHECK(SmbWriteByte(h, 0, 0x15, 0) == SMB_OK && !(Status & 0x40));
        } else {
            Aux = 2;
            IgnoreAux = TRUE;
            CHECK(SmbWriteByte(h, 0, 0x15, 0) == SMB_OK);
            CHECK(SmbReadByteData(h, 0, 0x15, 0xa8) == 1);
            CHECK(Starts == 2 && Aux == 2 && !(Status & 0x40));
        }
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "fch") == 0) {
        Command = 1;
        Id = 0x790b1022;
        Pm[0] = 0x10;
        Pm[1] = 0x10;
        Pm[2] = 0x08;
        SmbHostProbe(0, 0, 0, Id, 0);
        CHECK(SmbHostCount == 1);
        h = SmbHostGet(0);
        CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == 1 && bytes[0] == 0x71);
        CHECK(Starts == 1 && Acquires == 1 && Releases == 1 && Slave == 0 && Pm[2] == 8);
        CHECK(AuxAccesses == 0);
        ImcTimeout = TRUE;
        CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == SMB_ERR);
        CHECK(Starts == 1 && Acquires == 2 && Releases == 1 && Slave == 0x10);
        prior = Accesses;
        CHECK(PlatSmbOpenHost(0, PLAT_SMB_CLAIM_LEGACY, &token) == PLAT_SMB_NOT_READY);
        CHECK(token == 0 && Accesses == prior);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "clock") == 0) {
        SMB_OWNER_GRANT *grant;

        h = Probe(0, 0x2443);
        grant = &SmbSlots[0]->Grant;
        CHECK(!SmbPacedReady(grant)); /* the tick clock cannot time a byte */
        FineClock = TRUE;
        CHECK(SmbPacedReady(grant));
        Irql = DISPATCH_LEVEL;
        CHECK(!SmbPacedReady(grant));
        Irql = PASSIVE_LEVEL;
        prior = Clock;
        CHECK(SmbNowUs() == prior + 3);
        SmbDelayUs(0);
        CHECK(Yields == 1);
        SmbDelayUs(10);
        CHECK(Yields == 1);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "late") == 0) {
        h = Probe(0, 0x2443);
        FineClock = AdmitPaced = LateStart = TRUE;
        memset(bytes, 0xee, sizeof(bytes));
        CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == SMB_TIMEOUT);
        CHECK(Starts == 1 && Kills == 1 && SectionKills == 1 && bytes[0] == 0xee);
        CHECK(StartIrql == HIGH_LEVEL && Irql == PASSIVE_LEVEL && Sections == 1);
        /* The wait ended by its stall count, not by 21 ms of clock. */
        CHECK(Clock < 5000);
        LateStart = FALSE;
        CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == 1 && bytes[0] == 0x71);
        CHECK(Starts == 2 && Kills == 1);
        NtSmbShutdown();
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "kill") == 0) {
        h = Probe(0, 0x24c3);
        Hang = TRUE; /* busy until KILL, which fails the transfer */
        CHECK(SmbWriteByte(h, 0, 0x15, 0) == SMB_TIMEOUT && Kills == 1);
        Hang = FALSE;
        CHECK(SmbWriteByte(h, 0, 0x15, 0) == SMB_OK && Starts == 2);
        NtSmbShutdown();
        CHECK(Command == 0x104 && Config == 0x84);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "held") == 0) {
        Command = 1;
        Id = 0x790b1022;
        Pm[0] = 0x10;
        Pm[1] = 0x10;
        Pm[2] = 0x08;
        SmbHostProbe(0, 0, 0, Id, 0);
        h = SmbHostGet(0);
        BusyOnPort = TRUE;
        CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) < 0);
        CHECK(Starts == 0 && Acquires == 1 && Releases == 0 && Slave == 0x10);
        BusyOnPort = FALSE;
        Status = 0; /* the other transfer ends before shutdown */
        NtSmbShutdown();
        CHECK(Releases == 1 && Slave == 0 && Pm[2] == 8 && !SmbSlots[0]->Retained);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "piix4") == 0) {
        Command = 1;
        h = Probe(0, 0x7113);
        CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == 1 && bytes[0] == 0x71);
        CHECK(Starts == 1 && AuxAccesses == 0 && PaceChecks == 0);
        NtSmbShutdown();
        return 0;
    }
    if (argc > 1) {
        h = Probe(0, (USHORT)strtoul(argv[1], NULL, 16));
        CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == SMB_ERR);
        CHECK(SmbWriteByte(h, 0, 0x15, 0) == SMB_OK);
        CHECK(Starts == 1 && AuxAccesses == 0);
        FineClock = AdmitPaced = TRUE; /* qualified paced service */
        CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == 1 && bytes[0] == 0x71);
        CHECK(StartIrql == HIGH_LEVEL && Irql == PASSIVE_LEVEL && Sections == 1);
        CHECK(SmbWriteBlock(h, 0, 0x15, 0xa8, bytes, 1) == SMB_OK);
        CHECK(Starts == 3 && AuxAccesses == 0);
        NtSmbShutdown();
        return 0;
    }
    h = Probe(0, 0x24c3);
    CHECK(Command == 0x105 && Config == 0x81);
    CHECK(SmbStartReadBlock(h, 0, 0x15, 0xa8) == SMB_OK);
    CHECK(Starts == 1 && SmbCollect(h, bytes) == 1 && bytes[0] == 0x71);
    CHECK(Aux == 0);
    IgnoreAux = TRUE;
    CHECK(SmbReadBlock(h, 0, 0x15, 0xa8, bytes) == SMB_ERR);
    CHECK(Starts == 1 && PaceChecks == 0);
    LoseAux = TRUE;
    CHECK(SmbWriteBlock(h, 0, 0x15, 0xa8, bytes, 1) == SMB_ERR);
    CHECK(Starts == 1 && PaceChecks == 0);
    CHECK(SmbReadByteData(h, 0, 0x15, 0xa8) == 1);
    CHECK(Starts == 2);
    LoseAux = FALSE;
    FineClock = AdmitPaced = TRUE;
    prior = Sections;
    CHECK(SmbStartReadBlock(h, 0, 0x15, 0xa8) == SMB_ERR);
    CHECK(SmbWriteBlock(h, 0, 0x15, 0xa8, bytes, 1) == SMB_ERR);
    CHECK(Starts == 2 && Status == 0 && Sections == prior && !PaceChecks);
    FineClock = AdmitPaced = IgnoreAux = FALSE;
    NtSmbShutdown();
    CHECK(Command == 0x104 && Config == 0x84);
    prior = Accesses;
    CHECK(PlatSmbOpenHost(0, PLAT_SMB_CLAIM_WDM_TRANSLATED, &token) == PLAT_SMB_DENIED);
    CHECK(token == 0 && Accesses == prior);
    CHECK(PlatSmbOpenHost(0, PLAT_SMB_CLAIM_LEGACY, &token) == PLAT_SMB_OK);
    CHECK(PlatSmbPciWrite(token, 0, 0x20, 4, 0x2001) == PLAT_SMB_DENIED);
    CHECK(PlatSmbPciWrite(token, 0, 4, 2, Command ^ 4) == PLAT_SMB_DENIED);
    CHECK(PlatSmbPciWrite(token, 0, 0x40, 1, Config ^ 2) == PLAT_SMB_DENIED);
    CHECK(Command == 0x104 && Config == 0x84);
    Mode = 0;
    prior = Accesses;
    CHECK(PlatSmbHandBack(token) == PLAT_SMB_NOT_READY);
    CHECK(Accesses == prior);
    Mode = 1;
    CHECK(PlatSmbOpenHost(0, PLAT_SMB_CLAIM_LEGACY, &token) == PLAT_SMB_NOT_READY);
    CHECK(Accesses == prior);

    h = Probe(1, 0x24c3);
    Stuck = TRUE;
    CHECK(SmbStartReadBlock(h, 0, 0x15, 0xa8) == SMB_OK);
    NtSmbShutdown();
    CHECK(PlatSmbOpenHost(8, PLAT_SMB_CLAIM_LEGACY, &token) == PLAT_SMB_NOT_READY);
    CHECK(token == 0 && Command == 0x105 && Config == 0x81);
    puts("legacy SMBus binding passed");
    return 0;
}
