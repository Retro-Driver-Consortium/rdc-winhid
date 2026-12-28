/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchbind.h"

#define SERIAL_BUDGET (RDCH_INI_ID_MAX - 19)

static const char hex[] = "0123456789ABCDEF";
static const struct rdch_ini_span protocols[] = {
    {"ELO", 3}, {"MTOUCH", 6}, {"PENMOUNT", 8}, {"EGALAX", 6}, {"ELO6B", 5}, {"ELO4B", 5},
    {"ELO3B", 5}, {"PENMOUNT6000", 12}, {"PENMOUNT3000", 12}
};

static int upper(unsigned c)
{
    return c >= 'A' && c <= 'Z';
}

static int digit(unsigned c)
{
    return c >= '0' && c <= '9';
}

static int plain(unsigned c)
{
    return upper(c) || digit(c) || c == '-';
}

static int hex_digit(unsigned c)
{
    if (digit(c)) return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int get_hex(const char *s, unsigned n)
{
    unsigned value = 0;
    while (n--) {
        int d = hex_digit((unsigned char)*s++);
        if (d < 0) return -1;
        value = (value << 4) | d;
    }
    /* Only the sign of a four-digit field is needed on 16-bit builds. */
    return value > 255 ? 256 : (int)value;
}

static void put_hex(char *s, unsigned n, unsigned value)
{
    while (n) {
        s[--n] = hex[value & 15];
        value >>= 4;
    }
}

static int match(const char *s, const char *token, unsigned n)
{
    while (n--)
        if (*s++ != *token++) return 0;
    return 1;
}

static int encode(char *out, unsigned cap,
                  const struct rdch_ini_span *parts, unsigned count)
{
    if (rdch_ini_id(out, cap, parts, count)) return 1;
    if (cap) out[0] = 0;
    return 0;
}

static int scalar_ok(rdch_u32 c)
{
    return c >= 0x20 && !(c >= 0x7f && c <= 0x9f) &&
           !(c >= 0xd800 && c <= 0xdfff) && c <= 0x10ffffUL &&
           !(c >= 0xfdd0 && c <= 0xfdef) && (c & 0xffff) < 0xfffe;
}

/* The 9x host core links no USB symbol: it names I2C and serial bindings
 * only. */
#ifndef RDCH_BIND_NO_USB
static unsigned serial_bytes(char *s, const rdch_u16 *units, unsigned count)
{
    rdch_u32 first = 0;
    unsigned budget = 0, size = 0, scalars = 0;
    int different = 0;

    while (count) {
        rdch_u32 c = *units++;
        unsigned i, width = 1;
        char utf[4];
        --count;
        if (c >= 0xd800 && c <= 0xdbff) {
            if (!count || *units < 0xdc00 || *units > 0xdfff) return 0;
            c = 0x10000UL + ((c - 0xd800) << 10) + (*units++ - 0xdc00);
            --count;
        }
        if (!scalar_ok(c)) return 0;
        if (!scalars++) first = c;
        else if (c != first) different = 1;
        if (c >= 0x10000UL) width = 4;
        else if (c >= 0x800) width = 3;
        else if (c >= 0x80) width = 2;
        for (i = width - 1; i; --i) {
            utf[i] = (char)(0x80 | (c & 0x3f));
            c >>= 6;
        }
        utf[0] = (char)(c | (unsigned char)"\x00\x00\xC0\xE0\xF0"[width]);
        for (i = 0; i < width; ++i) {
            budget += plain((unsigned char)utf[i]) ? 1 : 3;
            if (budget > SERIAL_BUDGET) return 0;
            s[size++] = utf[i];
        }
    }
    return scalars == 1 || different ? size : 0;
}

int rdch_bind_usb(char *out, unsigned cap, unsigned vid, unsigned pid,
                  unsigned iface, const rdch_u16 *units, unsigned count)
{
    char v[4], p[4], f[3], serial[1 + SERIAL_BUDGET];
    struct rdch_ini_span parts[5];
    unsigned len;
    if (!out || !cap) return 0;
    out[0] = 0;
    if ((count && !units) || (vid | pid) & ~0xffffUL || iface > 255) return 0;
    /* Assigned, not initialized: Open Watcom keeps the image of an initializer in
       the code segment, where check-stack.py reads its pointers as instructions. */
    parts[0].data = "USB"; parts[0].len = 3;
    parts[1].data = v; parts[1].len = 4;
    parts[2].data = p; parts[2].len = 4;
    parts[3].data = f; parts[3].len = 3;
    parts[4].data = serial;
    put_hex(v, 4, vid);
    put_hex(p, 4, pid);
    f[0] = 'I';
    put_hex(f + 1, 2, iface);
    serial[0] = 'S';
    len = serial_bytes(serial + 1, units, count);
    parts[4].len = len + 1;
    return encode(out, cap, parts, len ? 5 : 4);
}
#endif

static int path_ok(const char *s, unsigned n)
{
    unsigned i;
    if (!s || n < 5 || n % 5 || *s != '\\') return 0;
    for (i = 1; i < n; ++i) {
        unsigned c = (unsigned char)s[i];
        switch (i % 5) {
        case 0: if (c != '.') return 0; break;
        case 1: if (!upper(c) && c != '_') return 0; break;
        default: if (!upper(c) && !digit(c) && c != '_') return 0; break;
        }
    }
    return 1;
}

/* The one spelling of a controller path in an ID (record 0013, section 7.4): a
 * leading backslash and NameSegs of four characters, padded with '_'. The
 * platform's images leave the backslash out; either form of it and of the
 * padding is taken. Returns the length, 0 for anything else or more than cap. */
static unsigned canonical_path(char *out, unsigned cap, const char *s, unsigned n)
{
    unsigned i, used = 0, k;
    if (!s || !n) return 0;
    i = s[0] == '\\';
    for (;;) {
        if (used + 5 > cap) return 0;
        out[used] = used ? '.' : '\\';
        ++used;
        for (k = 0; i < n && s[i] != '.'; ++i, ++k) {
            unsigned c = (unsigned char)s[i];
            if (k == 4 || (!upper(c) && c != '_' && !(k && digit(c)))) return 0;
            out[used++] = s[i];
        }
        if (!k) return 0;
        for (; k < 4; ++k) out[used++] = '_';
        if (i == n) return used;
        if (++i == n) return 0;
    }
}

int rdch_bind_i2c(char *out, unsigned cap, unsigned vid, unsigned pid,
                  unsigned address, int ten_bit, const char *path, unsigned len)
{
    char v[5], p[5], a[2], controller[RDCH_INI_ID_MAX];
    struct rdch_ini_span parts[5];
    if (!out || !cap) return 0;
    out[0] = 0;
    if ((vid | pid) & ~0xffffUL || ten_bit || address < 8 || address > 0x77 ||
        (len = canonical_path(controller + 1, sizeof controller - 1, path, len)) == 0)
        return 0;
    parts[0].data = "I2C"; parts[0].len = 3;
    parts[1].data = v; parts[1].len = 5;
    parts[2].data = p; parts[2].len = 5;
    parts[3].data = a; parts[3].len = 2;
    parts[4].data = controller;
    v[0] = 'V';
    p[0] = 'P';
    put_hex(v + 1, 4, vid);
    put_hex(p + 1, 4, pid);
    put_hex(a, 2, address);
    controller[0] = 'C';
    parts[4].len = len + 1;
    return encode(out, cap, parts, 5);
}

int rdch_bind_serial(char *out, unsigned cap, unsigned com, enum rdch_bind_protocol protocol)
{
    char port[6];
    struct rdch_ini_span parts[3];
    unsigned n = 3;
    if (!out || !cap) return 0;
    out[0] = 0;
    if (!com || com > 256 || (unsigned)protocol >= sizeof protocols / sizeof protocols[0])
        return 0;
    port[0] = 'C'; port[1] = 'O'; port[2] = 'M';
    if (com >= 100) port[n++] = (char)('0' + com / 100);
    if (com >= 10) port[n++] = (char)('0' + com / 10 % 10);
    port[n++] = (char)('0' + com % 10);
    parts[0].data = "SER"; parts[0].len = 3;
    parts[1].data = port;
    parts[1].len = n;
    parts[2] = protocols[protocol];
    return encode(out, cap, parts, 3);
}

static unsigned unescape(char *out, const char *s, unsigned n)
{
    unsigned i, len = 0;
    for (i = 0; i < n; ++i) {
        unsigned c = (unsigned char)s[i];
        if (!plain(c)) {
            int byte;
            if (c != '%' || n - i < 3) return 0;
            byte = get_hex(s + i + 1, 2);
            if (byte < 0 || plain(byte)) return 0;
            c = (unsigned)byte;
            i += 2;
        }
        out[len++] = (char)c;
    }
    return len;
}

static int serial_ok(const char *s, unsigned len)
{
    static const rdch_u32 minimum[] = {0, 0x80, 0x800, 0x10000UL};
    unsigned i = 0, scalars = 0;
    rdch_u32 first = 0;
    int different = 0;
    while (i < len) {
        rdch_u32 c = (unsigned char)s[i++];
        unsigned more = 0, j;
        if (c >= 0xf0) {
            if (c > 0xf4) return 0;
            more = 3;
            c &= 7;
        } else if (c >= 0xe0) {
            more = 2;
            c &= 15;
        } else if (c >= 0xc0) {
            more = 1;
            c &= 31;
        } else if (c >= 0x80) return 0;
        if (more > len - i) return 0;
        for (j = 0; j < more; ++j) {
            unsigned next = (unsigned char)s[i++];
            if ((next & 0xc0) != 0x80) return 0;
            c = (c << 6) | (next & 0x3f);
        }
        if (c < minimum[more] || !scalar_ok(c)) return 0;
        if (!scalars++) first = c;
        else if (c != first) different = 1;
    }
    return scalars == 1 || different;
}

enum rdch_bind_family rdch_bind_parse(const char *s, rdch_u32 n)
{
    char decoded[RDCH_INI_ID_MAX];
    unsigned i, com = 0;
    int address;
    if (!s || n < 12 || n > RDCH_INI_ID_MAX) return RDCH_BIND_UNKNOWN;
    if (n >= 17 && match(s, "USB_", 4) && get_hex(s + 4, 4) >= 0 &&
        s[8] == '_' && get_hex(s + 9, 4) >= 0 && match(s + 13, "_I", 2) &&
        get_hex(s + 15, 2) >= 0 &&
        (n == 17 || (n > 19 && match(s + 17, "_S", 2) &&
                     serial_ok(decoded, unescape(decoded, s + 19, (unsigned)n - 19)))))
        return RDCH_BIND_USB;
    if (n > 20 && match(s, "I2C_V", 5) && get_hex(s + 5, 4) >= 0 &&
        match(s + 9, "_P", 2) && get_hex(s + 11, 4) >= 0 && s[15] == '_' &&
        (address = get_hex(s + 16, 2)) >= 8 && address <= 0x77 &&
        match(s + 18, "_C", 2) &&
        path_ok(decoded, unescape(decoded, s + 20, (unsigned)n - 20)))
        return RDCH_BIND_I2C;
    if (match(s, "SER_COM", 7) && s[7] >= '1' && s[7] <= '9') {
        i = 7;
        while (i < n && digit((unsigned char)s[i]) && com <= 256)
            com = com * 10 + s[i++] - '0';
        if (com <= 256 && i < n && s[i++] == '_') {
            unsigned p;
            for (p = 0; p < sizeof protocols / sizeof protocols[0]; ++p)
                if (n - i == protocols[p].len && match(s + i, protocols[p].data, (unsigned)(n - i)))
                    return RDCH_BIND_SERIAL;
        }
    }
    return RDCH_BIND_UNKNOWN;
}

unsigned rdch_bind_state(const struct rdch_bind_observation *o)
{
    unsigned i;
    if (!o->bound || !o->settled || !o->unchanged ||
        (o->route != RDCH_BIND_ROUTE_PARAMETERS && o->route != RDCH_BIND_ROUTE_DIRECT)) return 0;
    for (i = 0; i < 3; ++i) {
        if (i == 1 && o->route == RDCH_BIND_ROUTE_DIRECT) continue;
        if (o->open[i] == RDCH_BIND_MISSING) return o->revision ? 2 : 1;
        if (o->open[i] != RDCH_BIND_OK) return 3;
    }
    if (o->conflict) return 3;
    if (o->open[3] == RDCH_BIND_MISSING) return o->revision ? 2 : 1;
    if (o->open[3] != RDCH_BIND_OK) return 3;
    if (o->canonical == RDCH_BIND_V) return o->canonical_revision == o->revision ? 1 : 2;
    if (o->canonical == RDCH_BIND_A && o->backup == RDCH_BIND_A) return o->revision ? 2 : 1;
    return 3;
}

enum rdch_bind_value rdch_bind_classify(enum rdch_bind_open status, int binary, rdch_u32 len,
                                       const rdch_u8 *bytes, int canonical, rdch_u32 *revision)
{
    rdch_u8 record[RDCH_CAL_BYTES];
    if (revision) *revision = 0;
    if (status == RDCH_BIND_MISSING) return RDCH_BIND_A;
    if (status == RDCH_BIND_OVERSIZE) return RDCH_BIND_D;
    if (status != RDCH_BIND_OK) return RDCH_BIND_U;
    if (!binary || !bytes || len > RDCH_SEAL_BYTES ||
        rdch_seal_classify(record, bytes, len, canonical) != RDCH_SEAL_VALID)
        return RDCH_BIND_D;
    if (revision)
        *revision = (rdch_u32)record[60] | ((rdch_u32)record[61] << 8) |
                    ((rdch_u32)record[62] << 16) | ((rdch_u32)record[63] << 24);
    return RDCH_BIND_V;
}
