/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "padids.h"

static unsigned short Upper(unsigned short Ch)
{
    return (unsigned short)(Ch >= 'a' && Ch <= 'z' ? Ch - 'a' + 'A' : Ch);
}

static int Convert(char Out[9], const unsigned short *Id, unsigned long Len)
{
    unsigned long i;

    if (Len >= 5 && Upper(Id[0]) == 'A' && Upper(Id[1]) == 'C' &&
        Upper(Id[2]) == 'P' && Upper(Id[3]) == 'I' && Id[4] == '\\') {
        Id += 5;
        Len -= 5;
    }
    if (Len != 0 && Id[0] == '*') {
        Id++;
        Len--;
    }
    for (i = 0; i < Len && Id[i] != '\\' && Id[i] != '&'; i++) {
        unsigned short ch = Upper(Id[i]);

        if (i == 8 || !((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')))
            return 0;
        Out[i] = (char)ch;
    }
    if (i == 0) return 0;
    while (i < 9) Out[i++] = 0;
    return 1;
}

static int HexDigit(char Ch)
{
    return (Ch >= '0' && Ch <= '9') || (Ch >= 'A' && Ch <= 'F');
}

int PadIdIsPs2(const char Id[9])
{
    return Id[0] == 'P' && Id[1] == 'N' && Id[2] == 'P' && Id[3] == '0' &&
           Id[4] == 'F' && HexDigit(Id[5]) && HexDigit(Id[6]) && Id[7] == 0;
}

static int IdRank(const char Id[9], PAD_ID_LISTED Listed)
{
    if (Listed(Id)) return 2;
    return PadIdIsPs2(Id) ? 0 : 1;
}

int PadIdsAdd(char (*Out)[9], int Count, const char Id[9], PAD_ID_LISTED Listed)
{
    int i, j, slot = Count;

    for (i = 0; i < Count; i++) {
        for (j = 0; j < 9 && Id[j] == Out[i][j]; j++) {}
        if (j == 9) return Count;
    }
    if (Count == PAD_IDS_MAX) {
        int bestRank;

        if (!Listed) return Count;
        /* Keep listed IDs first. A vendor ID can decide mode 2 even if
           generic mouse IDs filled the list before the pad arrived. */
        bestRank = IdRank(Id, Listed);
        for (i = 0; i < Count && bestRank != 0; i++) {
            int rank = IdRank(Out[i], Listed);

            if (rank < bestRank) {
                slot = i;
                bestRank = rank;
            }
        }
        if (slot == Count) return Count;
    } else {
        Count++;
    }
    for (j = 0; j < 9; j++) Out[slot][j] = Id[j];
    return Count;
}

int PadIdsAppend(char (*Out)[9], int Count, const unsigned short *Multi,
                 unsigned long Chars, int *IsPs2, PAD_ID_LISTED Listed)
{
    unsigned long end, first = 0, last;

    /* Reject a truncated property before adding any of its IDs. */
    for (end = 0; end + 1 < Chars; end++) {
        if (Multi[end] == 0 && Multi[end + 1] == 0) break;
    }
    if (end + 1 >= Chars) return Count;
    while (first < end) {
        char id[9];
        int valid;

        for (last = first; Multi[last] != 0; last++) {}
        valid = Convert(id, Multi + first, last - first);
        first = last + 1;
        if (!valid) continue;
        if (PadIdIsPs2(id)) *IsPs2 = 1;
        Count = PadIdsAdd(Out, Count, id, Listed);
    }
    return Count;
}
