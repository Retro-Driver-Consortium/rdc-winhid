/* Service Start checks for drivers sharing the i8042 aux port. */
#include "ntdrv.h"

static const WCHAR I8042prtPath[] =
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\i8042prt";

/* Preserve a missing key separately from a missing or invalid Start value. */
static NTSTATUS ReadServiceStart(const WCHAR *Path, ULONG *Start)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attrs;
    HANDLE key;
    NTSTATUS status;
    KEY_VALUE_PARTIAL_INFORMATION value;
    ULONG bytes;

    RtlInitUnicodeString(&name, Path);
    InitializeObjectAttributes(&attrs, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    status = ZwOpenKey(&key, KEY_QUERY_VALUE, &attrs);
    if (!NT_SUCCESS(status)) return status;

    RtlInitUnicodeString(&name, L"Start");
    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, &value, sizeof(value), &bytes);
    ZwClose(key);
    if (!NT_SUCCESS(status) || value.Type != REG_DWORD || value.DataLength != sizeof(*Start))
        return STATUS_UNSUCCESSFUL;
    RtlCopyMemory(Start, value.Data, sizeof(*Start));
    return STATUS_SUCCESS;
}

/* Standalone discovery needs positive evidence that neither service loads. */
BOOLEAN NtServiceAbsentOrDisabled(const WCHAR *Path)
{
    ULONG start;
    NTSTATUS status = ReadServiceStart(Path, &start);

    return (BOOLEAN)(status == STATUS_OBJECT_NAME_NOT_FOUND || (NT_SUCCESS(status) && start == 4));
}

BOOLEAN NtI8042prtDisabled(void)
{
    return NtServiceAbsentOrDisabled(I8042prtPath);
}

/* Two owners of one controller lose both devices, so a Start that cannot be
   read counts as enabled and leaves the i8042 to Windows' own driver. */
BOOLEAN NtI8042prtActive(void)
{
    return (BOOLEAN)!NtI8042prtDisabled();
}
