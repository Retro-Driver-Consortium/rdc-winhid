/*
 * ntcrt.c - memcpy, memmove, memset, memcmp for TOUCHWIN's NT drivers (from BTWIN): Windows NT 3.1's
 * ntoskrnl.exe does not export them (3.5 and later do), and the compiler calls them for
 * structure copies and the like, so every driver links its own.
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
typedef __SIZE_TYPE__ size_t;

void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *a = (unsigned char *)d;
    const unsigned char *b = (const unsigned char *)s;
    while (n--) *a++ = *b++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *a = (unsigned char *)d;
    const unsigned char *b = (const unsigned char *)s;
    if (a < b) {
        while (n--) *a++ = *b++;
    } else {
        a += n;
        b += n;
        while (n--) *--a = *--b;
    }
    return d;
}

void *memset(void *d, int c, size_t n)
{
    unsigned char *a = (unsigned char *)d;
    while (n--) *a++ = (unsigned char)c;
    return d;
}

int memcmp(const void *x, const void *y, size_t n)
{
    const unsigned char *a = (const unsigned char *)x, *b = (const unsigned char *)y;
    for (; n; n--, a++, b++) if (*a != *b) return *a < *b ? -1 : 1;
    return 0;
}
