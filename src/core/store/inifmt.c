/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "inifmt.h"
#include "rdchcrc.h"

#define MARKER ";RDCHID-STORE=1"
#define REBUILD ";RDCHID-REBUILD="
#define CALIBRATION "Calibration"
#define WORD_MAX 0xffffffffUL

typedef struct rdch_ini_span span;

static rdch_u32 length(const char *s)
{
    rdch_u32 n = 0;
    while (s[n])
        ++n;
    return n;
}

static span slice(const char *s, rdch_u32 n)
{
    span result;
    result.data = s;
    result.len = n;
    return result;
}

static span literal(const char *s)
{
    return slice(s, length(s));
}

static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static int equal(span a, span b, int fold)
{
    rdch_u32 i;

    if (a.len != b.len)
        return 0;
    for (i = 0; i < a.len; ++i) {
        if (fold ? upper(a.data[i]) != upper(b.data[i]) :
                   a.data[i] != b.data[i])
            return 0;
    }
    return 1;
}

static int starts(span s, const char *prefix, int fold)
{
    span p = literal(prefix);
    return s.len >= p.len && equal(slice(s.data, p.len), p, fold);
}

static int space(int c)
{
    return c == ' ' || c == '\t';
}

static span trim(span s)
{
    while (s.len && space(*s.data)) {
        ++s.data;
        --s.len;
    }
    while (s.len && space(s.data[s.len - 1]))
        --s.len;
    return s;
}

static int text_bytes(span s)
{
    rdch_u32 i;
    for (i = 0; i < s.len; ++i) {
        unsigned char c = (unsigned char)s.data[i];
        if (c != '\t' && (c < ' ' || c > '~'))
            return 0;
    }
    return 1;
}

static void copy_bytes(void *dest, const void *src, rdch_u32 n)
{
    rdch_u8 *d = dest;
    const rdch_u8 *s = src;
    while (n--)
        *d++ = *s++;
}

static int all_zero(const rdch_u8 *p, unsigned n)
{
    while (n--)
        if (*p++)
            return 0;
    return 1;
}

static unsigned get16(const rdch_u8 *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

static rdch_u32 get32(const rdch_u8 *p)
{
    return (rdch_u32)get16(p) | ((rdch_u32)get16(p + 2) << 16);
}

static void put16(rdch_u8 *p, unsigned v)
{
    p[0] = (rdch_u8)v;
    p[1] = (rdch_u8)(v >> 8);
}

static void put32(rdch_u8 *p, rdch_u32 v)
{
    put16(p, (unsigned)(v & 0xffffUL));
    put16(p + 2, (unsigned)(v >> 16));
}

/* the TW_SER_* names of twser.c; 0 no protocol */
static const char *const protocols[] = {
    "", "elo", "mtouch", "penmount", "egalax", "elo6b", "elo4b", "elo3b", "penmount6000",
    "penmount3000"
};
#define PROTOCOLS (sizeof protocols / sizeof protocols[0])

static int tuple_valid(const rdch_u8 *r)
{
    unsigned points = get16(r + 6);

    if (get16(r + 50) < 1 || get16(r + 50) >= PROTOCOLS ||
        get16(r + 48) > 7 || !all_zero(r + 8, 24) ||
        get16(r + 52) != 0)
        return 0;
    if (points == 0)
        return all_zero(r + 32, 10) &&
               get16(r + 42) == 65535U && get16(r + 44) == 0 &&
               get16(r + 46) == 65535U && get16(r + 48) == 0;
    return points == 4 && get16(r + 32) < get16(r + 34) &&
           get16(r + 36) < get16(r + 38) &&
           get16(r + 40) < get16(r + 42) &&
           get16(r + 44) < get16(r + 46);
}

static int affine_valid(const rdch_u8 *r)
{
    rdch_i32 q[6], determinant;
    rdch_u32 bits;
    unsigned i, corner, rotation = get16(r + 52);

    if (get16(r + 6) != 4 ||
        (rotation != 0 && rotation != 90 && rotation != 180 &&
         rotation != 270 && rotation != 65535U))
        return 0;
    for (i = 0; i < 6; ++i) {
        bits = get32(r + 8 + 4 * i);
        if (bits < 32768UL)
            q[i] = (rdch_i32)bits;
        else if (bits > 0xffff8000UL)
            q[i] = -(rdch_i32)((0UL - bits) & WORD_MAX);
        else
            return 0;
    }
    /* At a corner all terms are multiples of 65535, so test the sum
     * before multiplying. The determinant also fits a signed word. */
    for (i = 0; i < 6; i += 3) {
        for (corner = 0; corner < 4; ++corner) {
            rdch_i32 sum = q[i + 2];
            if (corner & 1)
                sum += q[i];
            if (corner & 2)
                sum += q[i + 1];
            if (sum < -16384L || sum > 16384L)
                return 0;
        }
    }
    determinant = q[0] * q[4] - q[1] * q[3];
    return determinant <= -1048576L || determinant >= 1048576L;
}

static int record_valid(const rdch_u8 *r, int allow_zero_revision)
{
    unsigned mode = get16(r + 4), protocol = get16(r + 50);

    if (get16(r) != 1 || get16(r + 2) != RDCH_CAL_BYTES ||
        get16(r + 54) || protocol >= PROTOCOLS ||
        (!protocol && get32(r + 56)) ||
        (!allow_zero_revision && !get32(r + 60)))
        return 0;
    if (mode == 4)
        return tuple_valid(r);
    if (!all_zero(r + 32, 18))
        return 0;
    if (mode == 0)
        return !get16(r + 6) && all_zero(r + 8, 24) && !get16(r + 52);
    return mode == 2 && affine_valid(r);
}

int rdch_seal_encode(rdch_u8 *seal, const rdch_u8 *record)
{
    if (!record_valid(record, 0))
        return 0;
    copy_bytes(seal, "RDC1", 4);
    put16(seal + 4, 1);
    put16(seal + 6, RDCH_CAL_BYTES);
    copy_bytes(seal + 8, record, RDCH_CAL_BYTES);
    put32(seal + 72, rdch_crc32(0, seal, 72));
    return 1;
}

enum rdch_seal_health rdch_seal_classify(rdch_u8 *record, const rdch_u8 *bytes,
                                        rdch_u32 len, int allow_unsealed)
{
    const rdch_u8 *payload = bytes;

    if (len == RDCH_SEAL_BYTES) {
        if (!equal(slice((const char *)bytes, 4), literal("RDC1"), 0) ||
            get16(bytes + 4) != 1 || get16(bytes + 6) != RDCH_CAL_BYTES)
            return RDCH_SEAL_BAD_FRAME;
        if (get32(bytes + 72) != rdch_crc32(0, bytes, 72))
            return RDCH_SEAL_BAD_CRC;
        payload += 8;
    } else if (!allow_unsealed || len != RDCH_CAL_BYTES) {
        return RDCH_SEAL_BAD_FRAME;
    }
    if (!record_valid(payload, 0)) return RDCH_SEAL_BAD_RECORD;
    copy_bytes(record, payload, RDCH_CAL_BYTES);
    return RDCH_SEAL_VALID;
}

int rdch_seal_decode(rdch_u8 *record, const rdch_u8 *bytes, rdch_u32 len,
                     int allow_unsealed)
{
    return rdch_seal_classify(record, bytes, len, allow_unsealed) == RDCH_SEAL_VALID;
}

int rdch_revision_compare(rdch_u32 a, rdch_u32 b)
{
    rdch_u32 diff = a - b;
    if (diff == 0)
        return 0;
    if (diff == 0x80000000UL)
        return 2;
    return diff < 0x80000000UL ? 1 : -1;
}

int rdch_revision_next(const rdch_u32 *seen, unsigned count,
                       rdch_u32 producer, rdch_u32 *next)
{
    rdch_u32 newest = producer, candidate;
    unsigned i;

    for (i = 0; i < count; ++i) {
        int order;
        if (!seen[i])
            continue;
        order = rdch_revision_compare(seen[i], newest);
        if (newest && order == 2)
            return 0;
        if (!newest || order == 1)
            newest = seen[i];
    }
    candidate = newest + 1U;
    if (!candidate)
        candidate = 1;
    /* A scan alone cannot detect a cyclic ordering across the wrap. */
    if (producer && rdch_revision_compare(candidate, producer) != 1)
        return 0;
    for (i = 0; i < count; ++i)
        if (seen[i] && rdch_revision_compare(candidate, seen[i]) != 1)
            return 0;
    *next = candidate;
    return 1;
}

static const char hex[] = "0123456789ABCDEF";

static int hex_value(int c)
{
    unsigned i;
    for (i = 0; i < 16; ++i)
        if (c == hex[i])
            return (int)i;
    return -1;
}

static int id_plain(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
}

int rdch_ini_id(char *out, rdch_u32 capacity, const span *parts, unsigned count)
{
    unsigned i, n = 0;
    rdch_u32 j;

    if (!count || !capacity)
        return 0;
    for (i = 0; i < count; ++i) {
        if (!parts[i].len || (i && (n == RDCH_INI_ID_MAX || n + 1 >= capacity)))
            return 0;
        if (i)
            out[n++] = '_';
        for (j = 0; j < parts[i].len; ++j) {
            unsigned c = (unsigned char)parts[i].data[j];
            unsigned width = id_plain(c) ? 1 : 3;
            if (n + width > RDCH_INI_ID_MAX || n + width >= capacity)
                return 0;
            if (width == 1)
                out[n++] = (char)c;
            else {
                out[n++] = '%';
                out[n++] = hex[c >> 4];
                out[n++] = hex[c & 15];
            }
        }
    }
    out[n] = 0;
    return 1;
}

static int id_valid(span id)
{
    rdch_u32 i;
    if (!id.len || id.len > RDCH_INI_ID_MAX)
        return 0;
    for (i = 0; i < id.len; ++i) {
        int c = id.data[i];
        if (id_plain(c))
            continue;
        if (c == '_') {
            if (i == 0 || i + 1 == id.len || id.data[i - 1] == '_')
                return 0;
        } else if (c == '%' && i + 2 < id.len) {
            int hi = hex_value(id.data[i + 1]), lo = hex_value(id.data[i + 2]);
            if (hi < 0 || lo < 0 || id_plain(hi * 16 + lo))
                return 0;
            i += 2;
        } else {
            return 0;
        }
    }
    return 1;
}

static unsigned com_port(span id)
{
    if (id.len == 4 && starts(id, "COM", 1) &&
        id.data[3] >= '1' && id.data[3] <= '4')
        return (unsigned)(id.data[3] - '0');
    return 0;
}

struct line {
    span text;
    rdch_u32 end;
};

static struct line read_line(span bytes, rdch_u32 at)
{
    rdch_u32 p = at;
    struct line line;

    while (p < bytes.len && bytes.data[p] != '\n')
        ++p;
    line.end = p < bytes.len ? p + 1 : p;
    if (p < bytes.len && p > at && bytes.data[p - 1] == '\r')
        --p;
    line.text = slice(bytes.data + at, p - at);
    return line;
}

static int calibration_id(span name, span *id)
{
    unsigned n = sizeof CALIBRATION - 1;

    if (!starts(name, CALIBRATION, 1) ||
        (name.len > n && !space(name.data[n])))
        return 0;
    *id = trim(slice(name.data + n, name.len - n));
    return 1;
}

enum section_header {
    SECTION_UNCLEAR = -1,
    SECTION_NONE,
    SECTION_COMPLETE,
    SECTION_DAMAGED_BINDING
};

/* A unique bracketed calibration name establishes the boundary for repair. */
static enum section_header section_name(span text, span *name)
{
    rdch_u32 close, i;
    span id;

    text = trim(text);
    if (!text.len || text.data[0] != '[')
        return SECTION_NONE;
    for (close = 1; close < text.len && text.data[close] != ']'; ++close)
        if (text.data[close] == '[')
            return SECTION_UNCLEAR;
    if (close == text.len)
        return SECTION_UNCLEAR;
    *name = trim(slice(text.data + 1, close - 1));
    if (!name->len || !text_bytes(*name))
        return SECTION_UNCLEAR;
    if (close + 1 == text.len)
        return SECTION_COMPLETE;
    if (!calibration_id(*name, &id))
        return SECTION_UNCLEAR;
    for (i = close + 1; i < text.len; ++i)
        if (text.data[i] == '[')
            return SECTION_UNCLEAR;
    return SECTION_DAMAGED_BINDING;
}

static int com_spelling(span id)
{
    rdch_u32 i;
    if (id.len < 4 || !starts(id, "COM", 1))
        return 0;
    for (i = 3; i < id.len; ++i)
        if (id.data[i] < '0' || id.data[i] > '9')
            return 0;
    return 1;
}

static int key_line(span line, span *key, span *value)
{
    rdch_u32 i;
    if (!text_bytes(line))
        return 0;
    for (i = 0; i < line.len; ++i) {
        if (line.data[i] == '=') {
            *key = trim(slice(line.data, i));
            *value = trim(slice(line.data + i + 1, line.len - i - 1));
            return key->len != 0;
        }
    }
    return 0;
}

static int decimal(span s, rdch_u32 *out)
{
    rdch_u32 i, v = 0;
    if (!s.len)
        return 0;
    for (i = 0; i < s.len; ++i) {
        unsigned digit = (unsigned char)s.data[i] - '0';
        if (digit > 9 || v > (WORD_MAX - digit) / 10UL)
            return 0;
        v = v * 10U + digit;
    }
    *out = v;
    return 1;
}

static const char *const fields[] = {
    "Protocol", "RawXMin", "RawXMax", "RawYMin", "RawYMax", "TouchSwapXY",
    "TouchInvertX", "TouchInvertY", "TouchXMin", "TouchXMax", "TouchYMin",
    "TouchYMax", "Verified", "TouchCalRevision", "TouchCalCrc"
};
static const char *const aliases[] = {
    "SwapXY", "InvertX", "InvertY", "XMin", "XMax", "YMin", "YMax"
};

static char *append(char *out, span s)
{
    copy_bytes(out, s.data, s.len);
    return out + s.len;
}

static char *write_decimal(char *out, rdch_u32 v)
{
    char digits[10];
    unsigned n = 0;
    do {
        digits[n++] = (char)('0' + v % 10U);
        v /= 10U;
    } while (v);
    while (n)
        *out++ = digits[--n];
    return out;
}

/* The largest section is the 192-byte ID header plus the 165-byte seal line. */
#define SECTION_BUFFER 384

static span render_binding(char *buffer, span id, unsigned com, const rdch_u8 *r)
{
    char *out = append(buffer, literal("[Calibration "));
    unsigned i;
    out = append(out, id);
    out = append(out, literal("]\r\n"));

    if (com) {
        rdch_u32 values[14], crc;
        unsigned flags = get16(r + 48);
        values[0] = get16(r + 50);
        for (i = 0; i < 4; ++i) {
            values[1 + i] = get16(r + 32 + 2 * i);
            values[8 + i] = get16(r + 40 + 2 * i);
        }
        for (i = 0; i < 3; ++i)
            values[5 + i] = (flags >> i) & 1;
        values[12] = get32(r + 56);
        values[13] = get32(r + 60);
        for (i = 0; i < 14; ++i) {
            out = append(out, literal(fields[i]));
            *out++ = '=';
            if (i == 0)
                out = append(out, literal(protocols[values[i]]));
            else
                out = write_decimal(out, values[i]);
            out = append(out, literal("\r\n"));
        }
        crc = rdch_crc32(0, buffer, (rdch_u32)(out - buffer));
        out = append(out, literal("TouchCalCrc="));
        for (i = 8; i != 0; --i)
            *out++ = hex[(crc >> (4 * (i - 1))) & 15];
    } else {
        rdch_u8 seal[RDCH_SEAL_BYTES];
        if (!rdch_seal_encode(seal, r))
            return slice(buffer, 0);
        out = append(out, literal("TouchCalData="));
        for (i = 0; i < sizeof seal; ++i) {
            *out++ = hex[seal[i] >> 4];
            *out++ = hex[seal[i] & 15];
        }
    }
    out = append(out, literal("\r\n"));
    return slice(buffer, (rdch_u32)(out - buffer));
}

static int values_to_tuple(rdch_u8 *record, const span *v, int marked)
{
    rdch_u32 values[14] = {0};
    unsigned i, protocol, flags = 0;
    int blank = 1;

    for (protocol = 1; protocol < PROTOCOLS; ++protocol)
        if (equal(v[0], literal(protocols[protocol]), 1))
            break;
    if (protocol == PROTOCOLS)
        return 0;
    for (i = 1; i < 14; ++i) {
        if (i == 13 && !marked && !v[i].data)
            continue;
        if (!decimal(v[i], &values[i]) || (i == 13 && !values[i]))
            return 0;
        if ((i < 5 || (i >= 8 && i < 12)) && values[i] > 65535UL)
            return 0;
        if (i >= 5 && i < 8) {
            if (values[i] > 1)
                return 0;
            flags |= (unsigned)values[i] << (i - 5);
        }
    }
    for (i = 0; i < RDCH_CAL_BYTES; ++i)
        record[i] = 0;
    for (i = 0; i < 4; ++i) {
        put16(record + 32 + 2 * i, (unsigned)values[1 + i]);
        put16(record + 40 + 2 * i, (unsigned)values[8 + i]);
        if (values[1 + i])
            blank = 0;
    }
    put16(record, 1);
    put16(record + 2, RDCH_CAL_BYTES);
    put16(record + 4, 4);
    put16(record + 6, blank ? 0 : 4);
    put16(record + 48, flags);
    put16(record + 50, protocol);
    put32(record + 56, values[12]);
    put32(record + 60, values[13]);
    return record_valid(record, !marked);
}

static int parse_tuple(span image, rdch_u32 at, rdch_u32 end,
                       struct rdch_ini_binding *b, int marked)
{
    span values[15] = {{0, 0}}, alternate[7] = {{0, 0}};
    unsigned i;

    while (at < end) {
        struct line line = read_line(image, at);
        span key, value, clean = trim(line.text);
        at = line.end;
        if (!text_bytes(line.text))
            return 0;
        if (!clean.len || *clean.data == ';')
            continue;
        if (!key_line(clean, &key, &value))
            return 0;
        for (i = 0; i < 15; ++i)
            if (equal(key, literal(fields[i]), 1))
                break;
        if (i < 15) {
            if (values[i].data)
                return 0;
            values[i] = value;
            continue;
        }
        for (i = 0; i < 7; ++i)
            if (equal(key, literal(aliases[i]), 1))
                break;
        if (marked)
            return 0;
        if (i < 7) {
            if (alternate[i].data)
                return 0;
            alternate[i] = value;
        }
    }
    b->sealed = values[14].data != 0;
    for (i = 0; i < 7; ++i)
        if (!values[5 + i].data)
            values[5 + i] = alternate[i];
    return (!marked || b->sealed) &&
           values_to_tuple(b->record, values, marked || b->sealed);
}

static int parse_data(span image, rdch_u32 at, rdch_u32 end,
                      struct rdch_ini_binding *b, int marked)
{
    rdch_u8 bytes[RDCH_SEAL_BYTES];
    span data = {0, 0};
    unsigned i;

    while (at < end) {
        struct line line = read_line(image, at);
        span key, value, clean = trim(line.text);
        at = line.end;
        if (!text_bytes(line.text))
            return 0;
        if (!clean.len || *clean.data == ';')
            continue;
        if (!key_line(clean, &key, &value))
            return 0;
        if (!equal(key, literal("TouchCalData"), 1)) {
            if (marked)
                return 0;
            continue;
        }
        if (data.data)
            return 0;
        data = value;
    }
    if (data.len != RDCH_SEAL_BYTES * 2 && data.len != RDCH_CAL_BYTES * 2)
        return 0;
    b->sealed = data.len == RDCH_SEAL_BYTES * 2;
    for (i = 0; i < data.len; i += 2) {
        int high = data.data[i], low = data.data[i + 1];
        high = hex_value(b->sealed ? high : upper(high));
        low = hex_value(b->sealed ? low : upper(low));
        if (high < 0 || low < 0)
            return 0;
        bytes[i / 2] = (rdch_u8)(high * 16 + low);
    }
    return rdch_seal_decode(b->record, bytes, data.len / 2, !marked) &&
           get16(b->record + 4) != 4;
}

static int duplicate(span bytes, const struct rdch_ini_binding *b)
{
    rdch_u32 at = 0;
    while (at < bytes.len) {
        struct line line = read_line(bytes, at);
        span name, id;
        if (at != b->start && section_name(line.text, &name) >= SECTION_COMPLETE &&
            calibration_id(name, &id) && equal(id, b->id, 1))
            return 1;
        at = line.end;
    }
    return 0;
}

static int binding_valid(const struct rdch_ini *ini, struct rdch_ini_binding *b,
                         rdch_u32 body, rdch_u32 content_end)
{
    char buffer[SECTION_BUFFER];
    span bytes = ini->bytes, rendered;
    int valid;

    if (!b->identified)
        return 0;
    if (b->com)
        valid = parse_tuple(bytes, body, content_end, b, ini->marked);
    else
        valid = parse_data(bytes, body, content_end, b, ini->marked);
    if (!valid || duplicate(bytes, b))
        return 0;
    if (!b->sealed)
        return 1;
    if (!id_valid(b->id))
        return 0;
    rendered = render_binding(buffer, b->id, b->com, b->record);
    return equal(rendered, slice(bytes.data + b->start, content_end - b->start), 0);
}

static int next_binding(const struct rdch_ini *ini, rdch_u32 at,
                        struct rdch_ini_binding *b)
{
    span bytes = ini->bytes;

    while (at < bytes.len) {
        struct line line = read_line(bytes, at);
        span name, id;
        enum section_header header = section_name(line.text, &name);

        if (header >= SECTION_COMPLETE && calibration_id(name, &id)) {
            rdch_u32 body = line.end, end = body, content_end = body;
            while (end < bytes.len) {
                struct line next = read_line(bytes, end);
                if (section_name(next.text, &name) != SECTION_NONE)
                    break;
                if (next.text.len)
                    content_end = next.end;
                end = next.end;
            }
            b->id = id;
            b->start = at;
            b->end = content_end;
            b->com = com_port(id);
            b->identified = b->com != 0 || (id_valid(id) && !com_spelling(id));
            b->sealed = 0;
            b->valid = header == SECTION_COMPLETE &&
                       binding_valid(ini, b, body, content_end);
            return 1;
        }
        at = line.end;
    }
    return 0;
}

int rdch_ini_next(const struct rdch_ini *ini, rdch_u32 at, struct rdch_ini_binding *b)
{
    return ini->result != RDCH_INI_FRAMING_DAMAGE &&
           ini->result != RDCH_INI_TOO_LARGE && next_binding(ini, at, b);
}

int rdch_ini_salvage_binding(const struct rdch_ini *ini, rdch_u32 at,
                             struct rdch_ini_binding *b)
{
    if (ini->result == RDCH_INI_TOO_LARGE || !next_binding(ini, at, b))
        return 0;
    /* Damaged framing cannot establish that an unsealed record is legacy. */
    if (ini->result == RDCH_INI_FRAMING_DAMAGE && !b->sealed)
        b->valid = 0;
    return 1;
}

static int ordinary_name(span name)
{
    span id;
    return !equal(name, literal("End"), 1) && !calibration_id(name, &id);
}

static int unique_section(span bytes, const struct rdch_ini_section *s)
{
    rdch_u32 at = 0;
    while (at < bytes.len) {
        struct line line = read_line(bytes, at);
        span name;
        if (at != s->start && section_name(line.text, &name) == SECTION_COMPLETE &&
            equal(name, s->name, 1))
            return 0;
        at = line.end;
    }
    return 1;
}

static int ordinary_line(span bytes, rdch_u32 body, rdch_u32 at, span line)
{
    span clean = trim(line), key, value;

    if (!text_bytes(line) || starts(clean, ";RDCHID-STORE=", 1) ||
        starts(clean, REBUILD, 1))
        return 0;
    if (!clean.len || *clean.data == ';')
        return 1;
    if (!key_line(clean, &key, &value))
        return 0;
    /* An independently selected section must give one value for each key. */
    while (body < at) {
        struct line prior = read_line(bytes, body);
        span prior_key, prior_value;
        span prior_clean = trim(prior.text);
        if (prior_clean.len && *prior_clean.data != ';' &&
            key_line(prior_clean, &prior_key, &prior_value) &&
            equal(key, prior_key, 1))
            return 0;
        body = prior.end;
    }
    return 1;
}

int rdch_ini_salvage_section(const struct rdch_ini *ini, rdch_u32 at,
                             struct rdch_ini_section *s)
{
    span bytes = ini->bytes;

    if (ini->result == RDCH_INI_TOO_LARGE)
        return 0;
    while (at < bytes.len) {
        struct line line = read_line(bytes, at);
        span name;
        if (section_name(line.text, &name) == SECTION_COMPLETE && ordinary_name(name)) {
            rdch_u32 end = line.end;
            int intact = 1;
            while (end < bytes.len) {
                struct line next = read_line(bytes, end);
                enum section_header header = section_name(next.text, &name);
                if (header != SECTION_NONE) {
                    if (header == SECTION_UNCLEAR)
                        intact = 0;
                    break;
                }
                if (intact && !ordinary_line(bytes, line.end, end, next.text))
                    intact = 0;
                end = next.end;
            }
            section_name(line.text, &s->name);
            s->start = at;
            s->end = end;
            s->intact = intact && bytes.data[end - 1] == '\n' &&
                        unique_section(bytes, s);
            return 1;
        }
        at = line.end;
    }
    return 0;
}

int rdch_ini_applicable(const struct rdch_ini_binding *b,
                        unsigned protocol, rdch_u32 baud)
{
    return b->valid && b->com && baud && get16(b->record + 50) == protocol &&
           get32(b->record + 56) == baud;
}

enum rdch_ini_result rdch_ini_parse(struct rdch_ini *ini, const char *data,
                                   rdch_u32 len)
{
    span bytes = slice(data, len);
    rdch_u32 at = 0;
    int damaged = 0, com = 0, binding = 0, ended = 0, section = 0;
    struct rdch_ini_binding b;

    ini->bytes = bytes;
    ini->marked = 0;
    ini->rebuild = 0;
    ini->result = RDCH_INI_TOO_LARGE;
    if (len > RDCH_INI_MAX)
        return ini->result;
    while (at < len) {
        struct line line = read_line(bytes, at);
        span clean = trim(line.text), name, id, key, value;
        enum section_header header = section_name(clean, &name);

        if (header >= SECTION_COMPLETE) {
            binding = calibration_id(name, &id);
            com = binding && com_spelling(id);
        }
        if (line.text.len > (com ? 63UL : 255UL))
            return ini->result;
        if (starts(clean, ";RDCHID-STORE=", 1)) {
            if (at != 0 || !equal(line.text, literal(MARKER), 0) ||
                line.end != sizeof MARKER + 1)
                damaged = 1;
            else
                ini->marked = 1;
        } else if (starts(clean, REBUILD, 1)) {
            if (!ini->marked || at != sizeof MARKER + 1 ||
                line.text.len != sizeof REBUILD ||
                line.end - at != line.text.len + 2 ||
                !starts(line.text, REBUILD, 0) ||
                line.text.data[sizeof REBUILD - 1] < '1' ||
                line.text.data[sizeof REBUILD - 1] > '8')
                damaged = 1;
            else
                ini->rebuild = (unsigned)(line.text.data[sizeof REBUILD - 1] - '0');
        } else if (header >= SECTION_COMPLETE && equal(name, literal("End"), 1)) {
            if (ended || (ini->marked &&
                (!equal(line.text, literal("[End]"), 0) ||
                 line.end - at != 7 || line.end != len)))
                damaged = 1;
            ended = 1;
        } else if (header == SECTION_UNCLEAR || (ended && clean.len)) {
            damaged = 1;
        } else if (header >= SECTION_COMPLETE) {
            section = 1;
        } else if (!binding && (!text_bytes(line.text) ||
                   (clean.len && *clean.data != ';' &&
                    (!section || !key_line(clean, &key, &value))))) {
            damaged = 1;
        }
        at = line.end;
    }
    if (damaged || (ini->marked && !ended)) {
        ini->result = RDCH_INI_FRAMING_DAMAGE;
        return ini->result;
    }
    ini->result = ini->marked ? RDCH_INI_CANONICAL : RDCH_INI_LEGACY;
    at = 0;
    while (rdch_ini_next(ini, at, &b)) {
        if (!b.valid)
            ini->result = RDCH_INI_BINDING_DAMAGE;
        at = b.end;
    }
    return ini->result;
}

struct sink {
    char *out;
    rdch_u32 capacity, used;
    const span *against;
    int match;
};

static void emit(struct sink *sink, span s)
{
    if (sink->out && sink->used + s.len <= sink->capacity)
        copy_bytes(sink->out + sink->used, s.data, s.len);
    if (sink->match &&
        (sink->used + s.len > sink->against->len ||
         !equal(slice(sink->against->data + sink->used, s.len), s, 0)))
        sink->match = 0;
    sink->used += s.len;
}

struct build {
    const struct rdch_ini *ini;
    const struct rdch_ini_edit *edit;
    const struct rdch_ini_replacements *set;
    span key, value;
    rdch_u32 insert_at, skip_to;
    int add_settings;
};

static enum rdch_ini_result prepare_edit(struct build *plan)
{
    span bytes = plan->ini->bytes;
    rdch_u32 at = 0;
    int in_settings = 0, found_section = 0, found_key = 0;

    plan->insert_at = bytes.len;
    plan->skip_to = bytes.len;
    plan->add_settings = 0;
    if (!plan->edit->key)
        return RDCH_INI_CANONICAL;
    if (!plan->edit->value)
        return RDCH_INI_UNAVAILABLE;
    plan->key = literal(plan->edit->key);
    plan->value = literal(plan->edit->value);
    if (plan->key.len > 255 || plan->value.len > 255 ||
        plan->key.len + 1 + plan->value.len > 255)
        return RDCH_INI_TOO_LARGE;
    if (!plan->key.len || trim(plan->key).len != plan->key.len ||
        *plan->key.data == '[' || *plan->key.data == ';' ||
        !text_bytes(plan->key) || !text_bytes(plan->value))
        return RDCH_INI_FRAMING_DAMAGE;
    for (at = 0; at < plan->key.len; ++at)
        if (plan->key.data[at] == '=')
            return RDCH_INI_FRAMING_DAMAGE;
    at = 0;
    while (at < bytes.len) {
        struct line line = read_line(bytes, at);
        span name, key, value, clean = trim(line.text);
        if (section_name(clean, &name) >= SECTION_COMPLETE) {
            if (in_settings && !found_key)
                plan->insert_at = plan->skip_to = at;
            in_settings = equal(name, literal("RDCHID"), 1);
            if (in_settings && found_section)
                return RDCH_INI_FRAMING_DAMAGE;
            found_section |= in_settings;
        } else if (in_settings && clean.len && *clean.data != ';' &&
                   key_line(clean, &key, &value) && equal(key, plan->key, 1)) {
            if (found_key)
                return RDCH_INI_FRAMING_DAMAGE;
            found_key = 1;
            plan->insert_at = at;
            plan->skip_to = line.end;
        }
        at = line.end;
    }
    plan->add_settings = !found_section;
    return RDCH_INI_CANONICAL;
}

static void emit_setting(struct sink *sink, const struct build *plan)
{
    if (plan->add_settings)
        emit(sink, literal("[RDCHID]\r\n"));
    emit(sink, plan->key);
    emit(sink, literal("="));
    emit(sink, plan->value);
    emit(sink, literal("\r\n"));
}

static void emit_binding(struct sink *sink, const struct rdch_ini_binding *b,
                         rdch_u32 revision)
{
    rdch_u8 record[RDCH_CAL_BYTES];
    char buffer[SECTION_BUFFER], port[] = "COM0";
    span id = b->id;
    copy_bytes(record, b->record, sizeof record);
    if (!get32(record + 60))
        put32(record + 60, revision);
    if (b->com) {
        port[3] = (char)('0' + b->com);
        id = slice(port, 4);
    }
    emit(sink, render_binding(buffer, id, b->com, record));
}

static const struct rdch_ini_binding *replacement_for(
    const struct rdch_ini_replacements *set, span id)
{
    unsigned i;
    for (i = 0; i < set->count; ++i)
        if (equal(set->bindings[i].id, id, 1))
            return &set->bindings[i];
    return 0;
}

static rdch_u32 first_binding(span bytes, span target)
{
    rdch_u32 at = 0;
    while (at < bytes.len) {
        struct line line = read_line(bytes, at);
        span name, id;
        if (section_name(line.text, &name) >= SECTION_COMPLETE &&
            calibration_id(name, &id) && equal(id, target, 1))
            break;
        at = line.end;
    }
    return at;
}

static enum rdch_ini_result generate(const struct build *plan, unsigned rebuild,
                                    struct sink *sink)
{
    const struct rdch_ini *ini = plan->ini;
    const struct rdch_ini_edit *edit = plan->edit;
    span bytes = ini->bytes;
    rdch_u32 at = 0;
    unsigned i;
    int setting = edit->key != 0;

    emit(sink, literal(MARKER "\r\n"));
    if (rebuild) {
        char digit = (char)('0' + rebuild);
        emit(sink, literal(REBUILD));
        emit(sink, slice(&digit, 1));
        emit(sink, literal("\r\n"));
    }
    while (at < bytes.len) {
        struct line line = read_line(bytes, at);
        span name, id;

        if (setting && at == plan->insert_at) {
            emit_setting(sink, plan);
            setting = 0;
            if (at != plan->skip_to) {
                at = plan->skip_to;
                continue;
            }
        }
        if ((ini->marked && at == 0) ||
            (ini->rebuild && at == sizeof MARKER + 1)) {
            at = line.end;
            continue;
        }
        if (section_name(line.text, &name) >= SECTION_COMPLETE) {
            if (equal(name, literal("End"), 1)) {
                at = line.end;
                continue;
            }
            if (calibration_id(name, &id)) {
                struct rdch_ini_binding old;
                const struct rdch_ini_binding *replacement =
                    replacement_for(plan->set, id);
                if (!rdch_ini_next(ini, at, &old))
                    return RDCH_INI_BINDING_DAMAGE;
                if (replacement) {
                    if (first_binding(bytes, id) == at)
                        emit_binding(sink, replacement, 0);
                } else if (!old.valid || plan->set->restamp_all) {
                    return RDCH_INI_BINDING_DAMAGE;
                } else if (old.sealed) {
                    emit(sink, slice(bytes.data + at, old.end - at));
                } else {
                    rdch_u32 revision = get32(old.record + 60);
                    if (!revision && edit->initial_revision)
                        revision = edit->initial_revision(edit->revision_context, &old);
                    if (!revision)
                        return RDCH_INI_BINDING_DAMAGE;
                    emit_binding(sink, &old, revision);
                }
                at = old.end;
                continue;
            }
        }
        emit(sink, slice(bytes.data + at, line.end - at));
        if (bytes.data[line.end - 1] != '\n')
            emit(sink, literal("\r\n"));
        at = line.end;
    }
    if (setting)
        emit_setting(sink, plan);
    for (i = 0; i < plan->set->count; ++i) {
        const struct rdch_ini_binding *b = &plan->set->bindings[i];
        if (first_binding(bytes, b->id) == bytes.len)
            emit_binding(sink, b, 0);
    }
    emit(sink, literal("[End]\r\n"));
    return RDCH_INI_CANONICAL;
}

static int collides(const struct build *plan, unsigned rebuild, const char *out,
                    rdch_u32 capacity, rdch_u32 len)
{
    unsigned i;
    for (i = 0; i < plan->edit->retained_count; ++i) {
        const span *prior = &plan->edit->retained[i];
        if (prior->len == len) {
            if (out && len <= capacity) {
                if (equal(*prior, slice(out, len), 0))
                    return 1;
            } else {
                struct sink comparison;
                comparison.out = 0;
                comparison.capacity = 0;
                comparison.used = 0;
                comparison.against = prior;
                comparison.match = 1;
                generate(plan, rebuild, &comparison);
                if (comparison.match)
                    return 1;
            }
        }
    }
    return 0;
}

static enum rdch_ini_result build_set(const struct rdch_ini *ini,
                                      const struct rdch_ini_edit *edit,
                                      const struct rdch_ini_replacements *set,
                                      char *out, rdch_u32 capacity, rdch_u32 *len)
{
    struct build plan;
    struct sink sink;
    enum rdch_ini_result result;
    unsigned rebuild = ini->rebuild, i;

    *len = 0;
    if (ini->result == RDCH_INI_TOO_LARGE || ini->result == RDCH_INI_FRAMING_DAMAGE)
        return ini->result;
    if (set->count && !set->bindings)
        return RDCH_INI_UNAVAILABLE;
    for (i = 0; i < set->count; ++i) {
        const struct rdch_ini_binding *b = &set->bindings[i];
        if (!id_valid(b->id) || b->com != com_port(b->id) ||
            (!b->com && com_spelling(b->id)) ||
            (get16(b->record + 4) == 4) != (b->com != 0) ||
            !record_valid(b->record, 0) || replacement_for(set, b->id) != b)
            return RDCH_INI_BINDING_DAMAGE;
    }

    plan.ini = ini;
    plan.edit = edit;
    plan.set = set;
    result = prepare_edit(&plan);
    if (result != RDCH_INI_CANONICAL)
        return result;
    sink.out = out;
    sink.capacity = capacity;
    sink.used = 0;
    sink.against = 0;
    sink.match = 0;
    if (edit->rebuild)
        rebuild = 1;
    result = generate(&plan, rebuild, &sink);
    if (result != RDCH_INI_CANONICAL)
        return result;

    /* Only one digit changes across candidates, including over-limit ones. */
    if (edit->rebuild) {
        for (i = 1; i <= 8; ++i) {
            if (out && sink.used <= capacity)
                out[sizeof MARKER + sizeof REBUILD] = (char)('0' + i);
            if (!collides(&plan, i, out, capacity, sink.used))
                break;
        }
        if (i > 8)
            return RDCH_INI_UNAVAILABLE;
    }
    if (sink.used > RDCH_INI_MAX)
        return RDCH_INI_TOO_LARGE;
    if (!out || sink.used > capacity)
        return RDCH_INI_UNAVAILABLE;
    *len = sink.used;
    return RDCH_INI_CANONICAL;
}

enum rdch_ini_result rdch_ini_build(const struct rdch_ini *ini,
                                   const struct rdch_ini_edit *edit,
                                   char *out, rdch_u32 capacity, rdch_u32 *len)
{
    struct rdch_ini_replacements set;
    set.bindings = edit->binding;
    set.count = edit->binding != 0;
    set.restamp_all = 0;
    return build_set(ini, edit, &set, out, capacity, len);
}

enum rdch_ini_result rdch_ini_build_set(const struct rdch_ini *ini,
                                       const struct rdch_ini_edit *edit,
                                       const struct rdch_ini_replacements *set,
                                       char *out, rdch_u32 capacity,
                                       rdch_u32 *len)
{
    if (!set || edit->binding) {
        *len = 0;
        return RDCH_INI_UNAVAILABLE;
    }
    return build_set(ini, edit, set, out, capacity, len);
}
