/* SPDX-License-Identifier: GPL-2.0-or-later */
static void RtlInitUnicodeString(PUNICODE_STRING dst, const WCHAR *name)
{
    const WCHAR *end = name;
    TestInitUnicodeString(dst, name);
    while (*end) end++;
    dst->Length = (USHORT)((end - name) * sizeof(WCHAR));
    dst->MaximumLength = dst->Length + sizeof(WCHAR);
}

#define RtlCreateRegistryKey TestCreateRegistryKey


int UsbFormat(char *buf, int size, const char *format, ...)
{
    int count;
    va_list args;
    va_start(args, format);
    count = vsnprintf(buf, size, format, args);
    va_end(args);
    return count;
}


static BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING left, PUNICODE_STRING right, BOOLEAN fold)
{
    USHORT i;
    if (left->Length != right->Length) return FALSE;
    for (i = 0; i < left->Length / sizeof(WCHAR); i++) {
        WCHAR a = left->Buffer[i], b = right->Buffer[i];
        if (fold && a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (fold && b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return FALSE;
    }
    return TRUE;
}
typedef struct {
    const WCHAR *Id;
    int Kind;
} WDM_ROLE;
enum { WDM_FILTER, WDM_BUS, WDM_INPUT_PORT };
static WDM_ROLE WdmRoles[2];
static struct { const WCHAR *ServiceName; } PlatImage;
#define RTL_NUMBER_OF(array) (sizeof(array) / sizeof((array)[0]))
typedef union {
    KEY_VALUE_PARTIAL_INFORMATION Value;
    WCHAR Space[1024];
} INVENTORY_BUFFER;
