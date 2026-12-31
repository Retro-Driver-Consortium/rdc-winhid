/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The search for a kernel routine (rdckexp.h), over an image made here. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wdm.h"
#include "rdckexp.h"

#define SIZE 0x6000
static UCHAR *Image;

static void put(ULONG at, ULONG v)
{
    memcpy(Image + at, &v, 4);
}

/* Header at 80h of page 0, code in page 2, exports in page 4. */
static void make(void)
{
    static const char *const names[] = { "Early", "IoGetRequestorSessionId", "Other" };
    ULONG i, text = 0x4200;

    memset(Image - 0x1000, 0xCC, SIZE + 0x1000);
    memcpy(Image, "MZ", 2);
    put(0x3C, 0x80);
    put(0x80, 0x00004550);
    put(0x84, 0x014C);
    put(0x98, 0x010B);
    put(0x98 + 56, SIZE);
    put(0x98 + 92, 16);
    put(0x98 + 96, 0x4000);
    put(0x98 + 100, 0x400);
    put(0x4000 + 20, 3);
    put(0x4000 + 24, 3);
    put(0x4000 + 28, 0x4040);
    put(0x4000 + 32, 0x4080);
    put(0x4000 + 36, 0x40C0);
    for (i = 0; i < 3; i++) {
        put(0x4080 + 4 * i, text);
        strcpy((char *)Image + text, names[i]);
        text += 32;
    }
    put(0x4040, 0x2100);
    put(0x4044, 0x2200);
    put(0x4048, 0x2300);
    put(0x40C0, 2 << 16 | 1);           /* the order of names is not that of the routines */
    put(0x40C4, 0);
}

int main(void)
{
    static const char want[] = "IoGetRequestorSessionId";
    int bad = 0, n = 0;
    void *block;
#define T(c) (n++, (c) ? (void)0 : (void)(bad++, printf("FAIL tkexp line %d: %s\n", __LINE__, #c)))
#define LOOK KexpFind(Image + 0x2ABC, want)

    if (posix_memalign(&block, 0x1000, SIZE + 0x1000)) return 1;
    Image = (UCHAR *)block + 0x1000;
    make();
    T(LOOK == Image + 0x2300);
    T(KexpFind(Image + 0x2ABC, "Other") == Image + 0x2100);
    T(KexpFind(Image + 0x2ABC, "IoGetRequestorSession") == NULL);
    T(KexpFind(Image + 0x2ABC, "IoGetRequestorSessionIdX") == NULL);
    make(), memcpy(Image + 0x1000, "MZ", 2);    /* a page of data that begins so */
    T(LOOK == Image + 0x2300);
    put(0x103C, 0x80);                          /* and names a header, which is not there */
    T(LOOK == Image + 0x2300);
    make(), put(0x4048, 0x4100);                /* a name in another image */
    T(LOOK == NULL);
    make(), put(0x4048, SIZE);
    T(LOOK == NULL);
    make(), put(0x4000 + 20, 2);                /* past the routines */
    T(LOOK == NULL);
    make(), put(0x4000 + 24, 0x2000);           /* past the image */
    T(LOOK == NULL);
    make(), put(0x4000 + 28, SIZE - 8);         /* tables that begin in the image and end behind it */
    T(LOOK == NULL);
    make(), put(0x4000 + 32, SIZE - 8), put(SIZE - 8, 0x4200), put(SIZE - 4, 0x4200);
    T(LOOK == NULL);
    make(), put(0x4000 + 36, SIZE - 2);
    T(LOOK == NULL);
    make(), put(0x4084, SIZE - 2), memcpy(Image + SIZE - 2, "Io", 2);
    T(LOOK == NULL);
    make(), put(0x84, 0x8664);
    T(LOOK == NULL);
    make(), put(0x98 + 96, SIZE - 8);
    T(LOOK == NULL);
    make(), put(0x98 + 56, 0x2000);             /* the address is not in it */
    T(LOOK == NULL);
    /* The same with all it needs in the first two pages: only the address is wrong. */
    memcpy(Image + 0x1000, Image + 0x4000, 0x400);
    put(0x98 + 96, 0x1000);
    put(0x1000 + 28, 0x1040);
    put(0x1000 + 32, 0x1080);
    put(0x1000 + 36, 0x10C0);
    put(0x1048, 0x300);
    put(0x1080, 0x1200);
    put(0x1084, 0x1220);
    put(0x1088, 0x1240);
    T(KexpFind(Image + 0xABC, want) == Image + 0x300);
    T(LOOK == NULL);
    printf("tkexp: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
