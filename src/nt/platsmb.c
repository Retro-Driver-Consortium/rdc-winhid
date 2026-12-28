/*
 * platsmb.c - claim the bus 0 SMBus I/O windows, including FCH access ports.
 */
#include "ntdrv.h"
#include "platclaim.h"
#include "platsmb.h"

typedef struct _SMB_RANGE {
    ULONG Base;
    ULONG Span;
    ULONG Pm;
    BOOLEAN PmMemory;
    BOOLEAN Imc;
} SMB_RANGE;

#ifdef PLAT_SMB_ONLY
static PDRIVER_OBJECT Driver;
#endif
static BOOLEAN ReportUncertain;
static SMB_RANGE SmbOwned[256];  /* indexed by bus 0 PCI slot */
#ifdef PLAT_SMB_ONLY
static ULONG Report[(sizeof(CM_RESOURCE_LIST) +
                     3 * NT_SMB_MAX_HOSTS * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR) + 3) / 4];
#endif

static void AddRange(PCM_PARTIAL_RESOURCE_LIST List, ULONG Base, ULONG Length, BOOLEAN Memory)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR range;

    if (Base == 0) return;
    range = &List->PartialDescriptors[List->Count++];
    range->Type = (UCHAR)(Memory ? CmResourceTypeMemory : CmResourceTypePort);
    range->ShareDisposition = CmResourceShareDeviceExclusive;
    range->Flags = (USHORT)(Memory ? CM_RESOURCE_MEMORY_READ_WRITE : CM_RESOURCE_PORT_IO);
    range->u.Port.Start.LowPart = Base;
    range->u.Port.Start.HighPart = 0;
    range->u.Port.Length = Length;
}

#ifdef PLAT_SMB_ONLY
static
#endif
PCM_FULL_RESOURCE_DESCRIPTOR NtSmbAppendClaims(PCM_RESOURCE_LIST report,
                                              PCM_FULL_RESOURCE_DESCRIPTOR full)
{
    PCM_PARTIAL_RESOURCE_LIST ranges = &full->PartialResourceList;
    ULONG slot;

    full->InterfaceType = PCIBus;
    full->BusNumber = 0;
    ranges->Version = ranges->Revision = 0;
    ranges->Count = 0;
    for (slot = 0; slot < sizeof(SmbOwned) / sizeof(SmbOwned[0]); slot++) {
        const SMB_RANGE *r = &SmbOwned[slot];

        AddRange(ranges, r->Base, r->Span, FALSE);
        AddRange(ranges, r->Pm, r->PmMemory ? 8 : 2, r->PmMemory);
        if (r->Imc) AddRange(ranges, 0x3e, 2, FALSE);
    }
    if (!ranges->Count) return full;
    report->Count++;
    return (PCM_FULL_RESOURCE_DESCRIPTOR)&ranges->PartialDescriptors[ranges->Count];
}

static BOOLEAN ReportRanges(void)
{
#ifdef PLAT_SMB_ONLY
    PCM_RESOURCE_LIST report = (PCM_RESOURCE_LIST)Report;
    PCM_FULL_RESOURCE_DESCRIPTOR end;
    BOOLEAN conflict = FALSE;
    NTSTATUS status;

    report->Count = 0;
    end = NtSmbAppendClaims(report, report->List);
    status = IoReportResourceUsage(NULL, Driver, report, (ULONG)((PUCHAR)end - (PUCHAR)report),
                                   NULL, NULL, 0, FALSE, &conflict);
    return (BOOLEAN)(NT_SUCCESS(status) && !conflict);
#else
    return PlatClaimReportCurrent();
#endif
}

BOOLEAN NtSmbClaimsCurrent(void)
{
    return (BOOLEAN)!ReportUncertain;
}

BOOLEAN NtSmbClaimRanges(ULONG Slot, ULONG Base, ULONG Span, ULONG Pm, BOOLEAN PmMemory, BOOLEAN Imc)
{
    SMB_RANGE *range = &SmbOwned[Slot];
    SMB_RANGE previous = *range;

    if (ReportUncertain) return FALSE;
    if (previous.Base == Base && previous.Span == Span && previous.Pm == Pm &&
        previous.PmMemory == PmMemory && previous.Imc == Imc) return TRUE;

    /* A published transaction range cannot be relocated. A clean failed
       bind may explicitly withdraw its entire report. */
    if (previous.Base != 0 && (Base || Span || Pm || PmMemory || Imc)) return FALSE;

    range->Base = Base;
    range->Span = Span;
    range->Pm = Pm;
    range->PmMemory = PmMemory;
    range->Imc = Imc;
    if (ReportRanges()) return TRUE;
    *range = previous;
    if (!ReportRanges()) ReportUncertain = TRUE;
    UsbLog(LOG_INFO, "smbus: 0:%u.%u: I/O or PM resource claim failed\n", Slot >> 3, Slot & 7);
    return FALSE;
}

void NtSmbClaimInit(PDRIVER_OBJECT Drv)
{
#ifdef PLAT_SMB_ONLY
    Driver = Drv;
#else
    PlatClaimSetDriver(Drv);
#endif
    NtSmbOwnerInit();
}
