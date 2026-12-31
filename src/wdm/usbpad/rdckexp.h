/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A routine of the NT kernel that Windows 98 does not have, for an image that
 * loads on both: an import it lacks would keep the image from loading there.
 * Static, for the one file that includes it. */
#ifndef RDCKEXP_H
#define RDCKEXP_H

#define KEXP_LIMIT  0x1000000UL     /* no kernel is larger */

static ULONG KexpLong(const UCHAR *At)
{
    return At[0] | ((ULONG)At[1] << 8) | ((ULONG)At[2] << 16) | ((ULONG)At[3] << 24);
}

static BOOLEAN KexpSame(const UCHAR *Base, ULONG Size, ULONG At, const char *Name)
{
    for (; At < Size; At++, Name++) {
        if (Base[At] != (UCHAR)*Name) return FALSE;
        if (*Name == 0) return TRUE;
    }
    return FALSE;
}

/* Inside: an address in the kernel's resident code, as an import gives it.
 * The image's header is on a page at or below it, and the export table stays
 * in memory for the loader's own use. PASSIVE_LEVEL. NULL: not found. */
static const UCHAR *KexpFind(const UCHAR *Inside, const char *Name)
{
    const UCHAR *base = Inside - ((ULONG_PTR)Inside & 0xFFF), *header, *exports;
    ULONG down, at, size, bytes, names, count, functions, ordinals, i, n;

    for (down = 0; ; down += 0x1000, base -= 0x1000) {
        if (down >= KEXP_LIMIT) return NULL;
        if (base[0] != 'M' || base[1] != 'Z') continue;
        at = KexpLong(base + 0x3C);
        if (at < 0x40 || at > 0x800) continue;
        header = base + at;
        if (KexpLong(header) == 0x00004550) break;
    }
    /* A 32-bit image of the 80386, whose optional header has a data directory. */
    if (header[4] != 0x4C || header[5] != 0x01 || header[24] != 0x0B || header[25] != 0x01) return NULL;
    size = KexpLong(header + 24 + 56);
    if (size > KEXP_LIMIT || down >= size || KexpLong(header + 24 + 92) == 0) return NULL;
    at = KexpLong(header + 24 + 96);
    bytes = KexpLong(header + 24 + 100);
    if (at == 0 || bytes < 40 || at >= size || bytes > size - at) return NULL;
    exports = base + at;
    count = KexpLong(exports + 20);
    n = KexpLong(exports + 24);
    functions = KexpLong(exports + 28);
    names = KexpLong(exports + 32);
    ordinals = KexpLong(exports + 36);
    if (count > 0x10000 || n > 0x10000 || functions >= size || names >= size || ordinals >= size ||
        count * 4 > size - functions || n * 4 > size - names || n * 2 > size - ordinals) return NULL;
    for (i = 0; i < n; i++) {
        ULONG which, entry;

        if (!KexpSame(base, size, KexpLong(base + names + i * 4), Name)) continue;
        which = base[ordinals + i * 2] | ((ULONG)base[ordinals + i * 2 + 1] << 8);
        if (which >= count) return NULL;
        entry = KexpLong(base + functions + which * 4);
        /* One inside the table is the name of another image's routine. */
        if (entry == 0 || entry >= size || (entry >= at && entry < at + bytes)) return NULL;
        return base + entry;
    }
    return NULL;
}

#endif
