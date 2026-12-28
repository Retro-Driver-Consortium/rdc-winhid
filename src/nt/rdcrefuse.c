/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifdef RDCTSER_TEST
#include "tserstub.h"
#else
#include "ntdrv.h"
#endif
#include "rdcrefuse.h"

#ifndef RDCTSER_TEST
void RdcRefuse(ULONG Reason, ULONG Detail, const char *Peer, const char *Image)
{
    /* Task 2.9 will persist the reason and detail in Diagnostics. */
    (void)Detail;
    if (Reason == RDC_REFUSE_FILTER) {
        UsbLog(LOG_ERR, "nt: another touch pad filter (%s) is on this mouse; %s does not start\n",
               Peer, Image);
    } else {
        UsbLog(LOG_ERR, "nt: the platform's input driver %s is running; %s does not start\n",
               Peer, Image);
    }
}

void RdcRefuseControl(ULONG Reason, ULONG Detail, NTSTATUS Status)
{
    /* Task 2.9 will persist this record with the image's other refusals. */
    (void)Reason;
    (void)Detail;
    (void)Status;
}

BOOLEAN RdcDevicePresent(const WCHAR *Name)
{
    UNICODE_STRING name;
    PFILE_OBJECT file;
    PDEVICE_OBJECT device;

    RtlInitUnicodeString(&name, Name);
    if (!NT_SUCCESS(IoGetDeviceObjectPointer(&name, FILE_READ_DATA, &file, &device)))
        return FALSE;
    ObDereferenceObject(file);
    return TRUE;
}

BOOLEAN RdcRefusePlatNt(const char *Image)
{
    if (!RdcDevicePresent(L"\\Device\\PlatNt")) {
        /* The pinned combined image has an anonymous shutdown device.
           NtRefDriver uses the live object and resolves its APIs at run time. */
        PDRIVER_OBJECT driver = NtRefDriver(L"\\Driver\\platnt", NULL);

        if (driver == NULL) return FALSE;
        ObDereferenceObject(driver);
    }
    RdcRefuse(RDC_REFUSE_PLATFORM, RDC_PLATFORM_NT, "platnt", Image);
    return TRUE;
}
#endif

#if defined(RDC_NT_SERIAL) || defined(RDCTSER_TEST)
#include "rdchdiag.h"

static WCHAR Diagnostics[] = L"RDCTSER\\Diagnostics";

void RdcRefusalLoad(struct rdch_slots *Slots)
{
    WCHAR value[] = L"Refusal0";
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attributes;
    HANDLE key;
    unsigned i;

    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCTSER\\Diagnostics");
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&key, KEY_QUERY_VALUE, &attributes))) return;
    for (i = 0; i <= RDCH_RF_SLOTS; i++) {
        struct {
            KEY_VALUE_PARTIAL_INFORMATION Value;
            UCHAR Tail[RDCH_RF_LIMIT];
        } data;
        struct rdch_refusal record;
        ULONG used, offset = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);

        value[7] = (WCHAR)(L'0' + i);
        RtlInitUnicodeString(&name, i < RDCH_RF_SLOTS ? value : L"Overwritten");
        if (!NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation,
                                       &data, sizeof(data), &used)) ||
            used < offset || data.Value.DataLength > used - offset) continue;
        if (i == RDCH_RF_SLOTS) {
            if (data.Value.Type == REG_DWORD && data.Value.DataLength == sizeof(ULONG))
                Slots->overwritten = rdch_get32(data.Value.Data);
        } else if (data.Value.Type == REG_BINARY &&
                   rdch_refusal_read(&record, data.Value.Data, data.Value.DataLength) == RDCH_READ_OK &&
                   record.id.driver == RDCH_DRV_TSER && record.id.function == RDCH_FN_SERIAL_TOUCH) {
            RtlCopyMemory(Slots->record[i], data.Value.Data, RDCH_RF_SIZE);
            rdch_put32(Slots->record[i] + RDCH_RF_BYTES, RDCH_RF_SIZE);
            Slots->present |= 1U << i;
        }
    }
    ZwClose(key);
}

void RdcRefusalFlush(struct rdch_slots *Slots)
{
    WCHAR value[] = L"Refusal0";
    unsigned i;

    if (!Slots->dirty ||
        !NT_SUCCESS(RtlCreateRegistryKey(RTL_REGISTRY_SERVICES, Diagnostics))) return;
    for (i = 0; i < RDCH_RF_SLOTS; i++) {
        if (!(Slots->dirty & (1U << i))) continue;
        value[7] = (WCHAR)(L'0' + i);
        if (NT_SUCCESS(RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, Diagnostics, value,
                                            REG_BINARY, Slots->record[i], RDCH_RF_SIZE)))
            Slots->dirty &= ~(1U << i);
    }
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, Diagnostics, L"Overwritten",
                          REG_DWORD, &Slots->overwritten, sizeof(Slots->overwritten));
}
#endif
