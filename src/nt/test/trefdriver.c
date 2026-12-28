/* Exercise the real driver lookup against a fake object manager. */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <ntdrv.h>

static const WCHAR DriverName[] = L"\\Driver\\ACPI";
static DRIVER_OBJECT Driver;
static ULONG TypeToken;
static POBJECT_TYPE ObjectType = (POBJECT_TYPE)&TypeToken;
static NTSTATUS LookupStatus;
static const char *MissingExport;
static unsigned Lookups;

VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING Name, PCWSTR Source)
{
    Name->Buffer = (PWSTR)Source;
    Name->Length = (USHORT)(wcslen(Source) * sizeof(WCHAR));
    Name->MaximumLength = Name->Length + sizeof(WCHAR);
}

VOID KeStallExecutionProcessor(ULONG Us)
{
    (void)Us;
}

LARGE_INTEGER KeQueryPerformanceCounter(PLARGE_INTEGER Rate)
{
    LARGE_INTEGER zero;

    zero.QuadPart = 0;
    if (Rate != NULL) *Rate = zero;
    return zero;
}

static NTSTATUS NTAPI FakeReference(PUNICODE_STRING Name, ULONG Attributes,
                                    PACCESS_STATE Access, ACCESS_MASK Desired,
                                    POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                    PVOID Context, PVOID *Object)
{
    Lookups++;
    if (Name->Length != sizeof(DriverName) - sizeof(WCHAR) ||
        wcscmp(Name->Buffer, DriverName) != 0 || Attributes != OBJ_CASE_INSENSITIVE ||
        Access != NULL || Desired != 0 || Type != ObjectType || Mode != KernelMode ||
        Context != NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (NT_SUCCESS(LookupStatus)) *Object = &Driver;
    return LookupStatus;
}

PVOID NtKernelExport(const char *Name)
{
    if (MissingExport != NULL && strcmp(Name, MissingExport) == 0) return NULL;
    if (strcmp(Name, "ObReferenceObjectByName") == 0) return (PVOID)FakeReference;
    if (strcmp(Name, "IoDriverObjectType") == 0) return &ObjectType;
    return NULL;
}

int __cdecl main(void)
{
    static const struct {
        const char *Label;
        NTSTATUS Status;
        const char *Missing;
        PDRIVER_OBJECT ExpectedDriver;
        BOOLEAN ExpectedAbsent;
    } cases[] = {
        { "success", STATUS_SUCCESS, NULL, &Driver, FALSE },
        { "name not found", STATUS_OBJECT_NAME_NOT_FOUND, NULL, NULL, TRUE },
        { "path not found", STATUS_OBJECT_PATH_NOT_FOUND, NULL, NULL, TRUE },
        { "access denied", STATUS_ACCESS_DENIED, NULL, NULL, FALSE },
        { "object type mismatch", STATUS_OBJECT_TYPE_MISMATCH, NULL, NULL, FALSE },
        { "missing reference export", STATUS_SUCCESS, "ObReferenceObjectByName", NULL, FALSE },
        { "missing driver type export", STATUS_SUCCESS, "IoDriverObjectType", NULL, FALSE },
    };
    unsigned i, failures = 0;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        BOOLEAN absent = !cases[i].ExpectedAbsent;
        PDRIVER_OBJECT driver;

        Lookups = 0;
        LookupStatus = cases[i].Status;
        MissingExport = cases[i].Missing;
        driver = NtRefDriver(DriverName, &absent);
        if (driver != cases[i].ExpectedDriver || absent != cases[i].ExpectedAbsent ||
            Lookups != (MissingExport == NULL ? 1U : 0U)) {
            printf("FAIL %s (driver %s, absent %u, lookups %u)\n", cases[i].Label,
                   driver != NULL ? "returned" : "missing", (unsigned)absent, Lookups);
            failures++;
        }
    }
    printf("trefdriver: %u checks, %u failures\n",
           (unsigned)(sizeof(cases) / sizeof(cases[0])), failures);
    return failures != 0;
}
