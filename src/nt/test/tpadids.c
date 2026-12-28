/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>

#include "../padids.h"

static int Failures;

#define CHECK(Expr) do { if (!(Expr)) { puts("FAIL " #Expr); Failures++; } } while (0)
#define CHARS(Array) (sizeof(Array) / sizeof((Array)[0]))

int main(void)
{
    static const unsigned short hardware[] =
        L"ACPI\\SYN3052\0*PNP0F13\0ACPI\\LEN0036\0acpi\\*syn3052&REV_01\0"
        L"ACPI\\len0036\\0\0ACPI\\BAD\x100\0ABCDEFGHI\0SY_N123\0";
    static const unsigned short compatible[] =
        L"*PNP0F13\0A1\0B2\0C3\0D4\0E5\0F6\0G7\0";
    static const unsigned short empty[] = L"\0";
    static const unsigned short shortList[] = L"SYN3052";
    static const unsigned short shortId[] = { 'A', 'B' };
    static const unsigned short exact[] = L"12345678\0";
    static const unsigned short nonPs2[] = L"PNP0F1G\0PNP0F1\0PNP0F123\0";
    char ids[9][9];
    int n, isPs2 = 0;

    memset(ids, '!', sizeof(ids));
    n = PadIdsAppend(ids, 0, hardware, CHARS(hardware), &isPs2, NULL);
    CHECK(n == 3 && isPs2);
    CHECK(strcmp(ids[0], "SYN3052") == 0);
    CHECK(strcmp(ids[1], "PNP0F13") == 0);
    CHECK(strcmp(ids[2], "LEN0036") == 0);
    n = PadIdsAppend(ids, n, compatible, CHARS(compatible), &isPs2, NULL);
    CHECK(n == 8 && strcmp(ids[3], "A1") == 0 && strcmp(ids[7], "E5") == 0);
    CHECK(ids[8][0] == '!');
    CHECK(PadIdsAppend(ids, 0, empty, CHARS(empty), &isPs2, NULL) == 0);
    CHECK(PadIdsAppend(ids, 0, shortList, CHARS(shortList), &isPs2, NULL) == 0);
    CHECK(PadIdsAppend(ids, 0, shortId, CHARS(shortId), &isPs2, NULL) == 0);
    CHECK(PadIdsAppend(ids, 0, exact, CHARS(exact), &isPs2, NULL) == 1 &&
          strcmp(ids[0], "12345678") == 0);
    isPs2 = 0;
    CHECK(PadIdsAppend(ids, 0, nonPs2, CHARS(nonPs2), &isPs2, NULL) == 3 && !isPs2);
    CHECK(PadIdsAppend(ids, PAD_IDS_MAX, hardware, CHARS(hardware), &isPs2, NULL) == PAD_IDS_MAX &&
          isPs2 && ids[8][0] == '!');
    printf("id conversion: %d failures\n", Failures);
    return Failures != 0;
}
