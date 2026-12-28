/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The quiet mark of record 0027, section 10. The key Parameters\F03Quiet of
 * the service is created with REG_OPTION_VOLATILE: it lasts until the next
 * boot and outlives a driver unload and reload. Its value Quiet is 1 from
 * before the first command of a set-up until the set-up ended at a command
 * boundary, then 0; a value that is not readably 0 counts as the mark.
 */
#include "ntdrv.h"
#include "rdcf03.h"

#ifdef USB_WDM
#define KEY_FLAGS (OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE)
#else
#define KEY_FLAGS OBJ_CASE_INSENSITIVE
#endif

static BOOLEAN Known, Marked;     /* the registry is read once in a driver's life */

static NTSTATUS Open(HANDLE Parent, PUNICODE_STRING Name, HANDLE *Key)
{
    OBJECT_ATTRIBUTES attributes;

    InitializeObjectAttributes(&attributes, Name, KEY_FLAGS, Parent, NULL);
    return ZwOpenKey(Key, KEY_READ, &attributes);
}

static NTSTATUS Create(HANDLE Parent, const WCHAR *Name, ULONG Options, HANDLE *Key)
{
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING name;

    RtlInitUnicodeString(&name, Name);
    InitializeObjectAttributes(&attributes, &name, KEY_FLAGS, Parent, NULL);
    return ZwCreateKey(Key, KEY_CREATE_SUB_KEY | KEY_SET_VALUE, &attributes, 0, NULL, Options, NULL);
}

static BOOLEAN ReadsZero(HANDLE Mark)
{
    UCHAR buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)buffer;
    UNICODE_STRING name;
    ULONG size;

    RtlInitUnicodeString(&name, L"Quiet");
    return (BOOLEAN)(NT_SUCCESS(ZwQueryValueKey(Mark, &name, KeyValuePartialInformation, info,
                                               sizeof(buffer), &size)) &&
                     info->Type == REG_DWORD && info->DataLength == sizeof(ULONG) &&
                     info->Data[0] == 0 && info->Data[1] == 0 && info->Data[2] == 0 && info->Data[3] == 0);
}

BOOLEAN RdcF03Quiet(void)
{
    UNICODE_STRING name;
    HANDLE service, mark;
    NTSTATUS status;

    if (Known || NtRegistryPath.Length == 0) return Marked;
    Known = TRUE;
    status = Open(NULL, &NtRegistryPath, &service);
    if (NT_SUCCESS(status)) {
        RtlInitUnicodeString(&name, L"Parameters\\F03Quiet");
        status = Open(service, &name, &mark);
        if (NT_SUCCESS(status)) {
            Marked = (BOOLEAN)!ReadsZero(mark);
            ZwClose(mark);
            ZwClose(service);
            return Marked;
        }
        ZwClose(service);
    }
    /* Only an absent key clears F03; any other answer may hide the mark. */
    Marked = (BOOLEAN)(status != STATUS_OBJECT_NAME_NOT_FOUND && status != STATUS_OBJECT_PATH_NOT_FOUND);
    return Marked;
}

static BOOLEAN Write(ULONG Value)
{
    UNICODE_STRING name;
    HANDLE service, parameters, mark;
    NTSTATUS status;

    if (NtRegistryPath.Length == 0) return FALSE;
    status = Open(NULL, &NtRegistryPath, &service);
    if (!NT_SUCCESS(status)) return FALSE;
    status = Create(service, L"Parameters", REG_OPTION_NON_VOLATILE, &parameters);
    ZwClose(service);
    if (!NT_SUCCESS(status)) return FALSE;
    status = Create(parameters, L"F03Quiet", REG_OPTION_VOLATILE, &mark);
    ZwClose(parameters);
    if (!NT_SUCCESS(status)) return FALSE;
    RtlInitUnicodeString(&name, L"Quiet");
    status = ZwSetValueKey(mark, &name, 0, REG_DWORD, &Value, sizeof(Value));
    ZwClose(mark);
    return (BOOLEAN)NT_SUCCESS(status);
}

BOOLEAN RdcF03Arm(void)
{
    return (BOOLEAN)(!Marked && Write(1));
}

void RdcF03Finish(BOOLEAN Interrupted)
{
    if (Interrupted) {
        Known = Marked = TRUE;
        return;
    }
    /* A mark that cannot be taken back keeps F03 quiet for the next instance
       of the driver only; this one knows the command boundary. */
    (void)Write(0);
}
