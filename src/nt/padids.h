/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PADIDS_H
#define PADIDS_H

#define PAD_IDS_MAX 8

/* A null predicate keeps the first IDs when the list fills. */
typedef int (*PAD_ID_LISTED)(const char *Id);

int PadIdIsPs2(const char Id[9]);
int PadIdsAdd(char (*Out)[9], int Count, const char Id[9], PAD_ID_LISTED Listed);

/* Append a bounded UTF-16 multi-string and latch IsPs2 for any PNP0Fxx ID. */
int PadIdsAppend(char (*Out)[9], int Count, const unsigned short *Multi,
                 unsigned long Chars, int *IsPs2, PAD_ID_LISTED Listed);

#endif
