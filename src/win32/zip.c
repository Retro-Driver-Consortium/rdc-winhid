/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "zip.h"

#define ZIP_LOCAL 30U
#define ZIP_CENTRAL 46U
#define ZIP_END 22U

rdch_u32 cf_crc_update(rdch_u32 crc, const void *data, unsigned n)
{
    const rdch_u8 *p = data;
    unsigned bit;

    while (n--) {
        crc ^= *p++;
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320UL : 0);
    }
    return crc;
}

static unsigned name_size(const char *name)
{
    unsigned n = 0;
    if (*name == '.') return 0;
    while (name[n]) {
        /* The archive contains only the client's own flat ASCII filenames. */
        if (n == 255 || name[n] < 33 || name[n] > 126 ||
            name[n] == '/' || name[n] == '\\' || name[n] == ':') return 0;
        ++n;
    }
    return n;
}

static int fits(rdch_u32 *used, rdch_u32 adding)
{
    /* FFFFFFFF is the ZIP64 marker, so reserve it for ZIP64 readers. */
    if (adding >= RDCH_UNKNOWN - *used) return 0;
    *used += adding;
    return 1;
}

int cf_zip(struct cf_output *o, struct cf_zip_entry *entries, unsigned count,
           rdch_u32 time, cf_zip_read_fn read, void *ctx)
{
    enum { BUFFER_SIZE = 4096 };
    rdch_u8 *buf;
    int ok = 0;
    rdch_u32 local = 0, central = 0, total, offset, left, crc;
    unsigned i, n;
    struct cf_zip_entry *e;

    /* PKWARE APPNOTE 4.3.7 through 4.3.16, stored method with sizes in the local header. */
    if (count >= 65535U || o->failed) return 0;
    for (i = 0; i < count; ++i) {
        e = &entries[i];
        n = name_size(e->name);
        e->offset = local;
        if (!n || !fits(&local, ZIP_LOCAL + n) ||
            !fits(&local, e->size) || !fits(&central, ZIP_CENTRAL + n)) return 0;
    }
    total = local;
    if (!fits(&total, central) || !fits(&total, ZIP_END)) return 0;
    buf = GlobalAlloc(GMEM_FIXED, BUFFER_SIZE);
    if (!buf) return 0;

    for (i = 0; i < count; ++i) {
        e = &entries[i];
        /* The source stays open across passes. Check it again as we write
           so a changed source cannot leave an archive with a stale CRC. */
        crc = 0xffffffffUL;
        if (!e->size && !read(ctx, i, 0, buf, 0)) goto done;
        for (offset = 0; offset < e->size; offset += n) {
            left = e->size - offset;
            n = left < BUFFER_SIZE ? (unsigned)left : BUFFER_SIZE;
            if (!read(ctx, i, offset, buf, n)) goto done;
            crc = cf_crc_update(crc, buf, n);
        }
        e->crc = crc ^ 0xffffffffUL;
        n = name_size(e->name);
        rdch_put32(buf, 0x04034b50UL);
        rdch_put16(buf + 4, 20);
        rdch_put16(buf + 6, 0);
        rdch_put16(buf + 8, 0);
        rdch_put32(buf + 10, time);
        rdch_put32(buf + 14, e->crc);
        rdch_put32(buf + 18, e->size);
        rdch_put32(buf + 22, e->size);
        rdch_put16(buf + 26, (rdch_u16)n);
        rdch_put16(buf + 28, 0);
        cf_bytes(o, buf, ZIP_LOCAL);
        cf_bytes(o, e->name, n);
        crc = 0xffffffffUL;
        for (offset = 0; offset < e->size && !o->failed; offset += n) {
            left = e->size - offset;
            n = left < BUFFER_SIZE ? (unsigned)left : BUFFER_SIZE;
            if (!read(ctx, i, offset, buf, n)) goto done;
            crc = cf_crc_update(crc, buf, n);
            cf_bytes(o, buf, n);
        }
        if (o->failed || (crc ^ 0xffffffffUL) != e->crc) goto done;
    }

    for (i = 0; i < count; ++i) {
        e = &entries[i];
        n = name_size(e->name);
        rdch_put32(buf, 0x02014b50UL);
        rdch_put16(buf + 4, 20);
        rdch_put16(buf + 6, 20);
        rdch_put16(buf + 8, 0);
        rdch_put16(buf + 10, 0);
        rdch_put32(buf + 12, time);
        rdch_put32(buf + 16, e->crc);
        rdch_put32(buf + 20, e->size);
        rdch_put32(buf + 24, e->size);
        rdch_put16(buf + 28, (rdch_u16)n);
        rdch_put32(buf + 30, 0);
        rdch_put32(buf + 34, 0);
        rdch_put32(buf + 38, 0);
        rdch_put32(buf + 42, e->offset);
        cf_bytes(o, buf, ZIP_CENTRAL);
        cf_bytes(o, e->name, n);
    }
    rdch_put32(buf, 0x06054b50UL);
    rdch_put32(buf + 4, 0);
    rdch_put16(buf + 8, (rdch_u16)count);
    rdch_put16(buf + 10, (rdch_u16)count);
    rdch_put32(buf + 12, central);
    rdch_put32(buf + 16, local);
    rdch_put16(buf + 20, 0);
    cf_bytes(o, buf, ZIP_END);
    ok = !o->failed;
done:
    GlobalFree(buf);
    return ok;
}
