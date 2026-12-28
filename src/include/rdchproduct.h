/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHPRODUCT_H
#define RDCHPRODUCT_H

static BOOLEAN RdcLegacyWithholdStatus(void)
{
    union {
        KEY_VALUE_PARTIAL_INFORMATION Value;
        ULONG Buffer[128];
    } result;
    const KEY_VALUE_PARTIAL_INFORMATION *value = &result.Value;
    const ULONG header = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
    static const WCHAR terminal[] = L"terminal server";
    const ULONG terminalLength = sizeof(terminal) / sizeof(terminal[0]) - 1;
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attributes;
    HANDLE key;
    NTSTATUS status;
    ULONG bytes, i;
    PWCHAR current, end, next;

    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ProductOptions");
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    status = ZwOpenKey(&key, KEY_QUERY_VALUE, &attributes);
    if (status == STATUS_OBJECT_NAME_NOT_FOUND || status == STATUS_OBJECT_PATH_NOT_FOUND)
        return FALSE;
    if (!NT_SUCCESS(status)) return TRUE;

    RtlInitUnicodeString(&name, L"ProductSuite");
    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, &result, sizeof(result), &bytes);
    ZwClose(key);
    if (status == STATUS_OBJECT_NAME_NOT_FOUND) return FALSE;
    if (!NT_SUCCESS(status) || bytes < header || bytes > sizeof(result) ||
        value->Type != REG_MULTI_SZ || value->DataLength > bytes - header ||
        value->DataLength % sizeof(WCHAR))
        return TRUE;
    if (value->DataLength == 0) return FALSE;

    current = (PWCHAR)value->Data;
    end = current + value->DataLength / sizeof(WCHAR);
    while (current < end && *current) {
        for (next = current; next < end && *next; ++next) ;
        if (next == end) return TRUE;
        if ((ULONG)(next - current) == terminalLength) {
            for (i = 0; i < terminalLength; ++i) {
                WCHAR c = current[i];
                if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
                if (c != terminal[i]) break;
            }
            if (i == terminalLength) return TRUE;
        }
        current = next + 1;
    }
    if (current == end) return TRUE;
    for (; current < end; ++current)
        if (*current) return TRUE;
    return FALSE;
}

#endif
