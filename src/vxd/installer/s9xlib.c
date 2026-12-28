/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Strings, memory, text buffers and whole-file helpers of the 9x Setup
   engine. The shipped image has no C runtime, so these stand in for it. */
#include "s9xeng.h"
#include "sha256.h"

void *s9x_alloc(const struct s9x_sys *sys, unsigned long size)
{
    unsigned char *p;
    unsigned long i;

    if (!size) size = 1;
    p = sys->alloc(sys->ctx, size);
    if (p)
        for (i = 0; i < size; i++) p[i] = 0;
    return p;
}

void s9x_free(const struct s9x_sys *sys, void *p)
{
    if (p) sys->release(sys->ctx, p);
}

unsigned long s9x_len(const char *s)
{
    unsigned long n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

void s9x_mcopy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--) *d++ = *s++;
}

int s9x_meq(const void *a, const void *b, unsigned long n)
{
    const unsigned char *x = a, *y = b;
    while (n--)
        if (*x++ != *y++) return 0;
    return 1;
}

char *s9x_dupn(const struct s9x_sys *sys, const char *s, unsigned long n)
{
    char *p = s9x_alloc(sys, n + 1);
    if (p) s9x_mcopy(p, s, n);
    return p;
}

char *s9x_dup(const struct s9x_sys *sys, const char *s)
{
    return s ? s9x_dupn(sys, s, s9x_len(s)) : 0;
}

char s9x_lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

char s9x_upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - ('a' - 'A')) : c;
}

int s9x_ieqn(const char *a, const char *b, unsigned long n)
{
    unsigned long i;
    for (i = 0; i < n; i++) {
        char x = a[i] == '/' ? '\\' : s9x_lower(a[i]);
        char y = b[i] == '/' ? '\\' : s9x_lower(b[i]);
        if (x != y) return 0;
        if (!x) return 1;
    }
    return 1;
}

/* Paths and names compare without case and with / and \ alike (record
   0019 section 9.1 compares kit paths without case). */
int s9x_ieq(const char *a, const char *b)
{
    if (!a || !b) return a == b;
    return s9x_len(a) == s9x_len(b) && s9x_ieqn(a, b, s9x_len(a));
}

int s9x_str_eq_null(const char *a, const char *b)
{
    if (!a || !*a) return !b || !*b;
    if (!b) return 0;
    return s9x_ieq(a, b);
}

int s9x_span_is(struct s9x_span s, const char *t)
{
    return s.p && s.n == s9x_len(t) && s9x_ieqn(s.p, t, s.n);
}

int s9x_istarts(const char *s, const char *prefix)
{
    unsigned long n = s9x_len(prefix);
    return s && s9x_len(s) >= n && s9x_ieqn(s, prefix, n);
}

int s9x_copy(char *dst, unsigned size, const char *src)
{
    unsigned i;
    if (!size) return 0;
    for (i = 0; src && src[i]; i++) {
        if (i + 1 >= size) {
            dst[i] = 0;
            return 0;
        }
        dst[i] = src[i];
    }
    dst[i] = 0;
    return 1;
}

int s9x_join(char *dst, unsigned size, const char *dir, const char *name)
{
    unsigned long n = s9x_len(dir), m = s9x_len(name);
    int slash = n && dir[n - 1] != '\\';

    if (n + m + (unsigned long)slash + 1 > size) {
        if (size) dst[0] = 0;
        return 0;
    }
    s9x_mcopy(dst, dir, n);
    if (slash) dst[n++] = '\\';
    s9x_mcopy(dst + n, name, m);
    dst[n + m] = 0;
    return 1;
}

const char *s9x_base(const char *path)
{
    const char *b = path;
    for (; *path; path++)
        if (*path == '\\' || *path == '/' || *path == ':') b = path + 1;
    return b;
}

struct s9x_span s9x_trim(const char *p, unsigned long n)
{
    struct s9x_span s;
    while (n && (*p == ' ' || *p == '\t')) {
        p++;
        n--;
    }
    while (n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
    s.p = p;
    s.n = n;
    return s;
}

void s9x_buf_init(struct s9x_buf *b, const struct s9x_sys *sys)
{
    b->sys = sys;
    b->data = 0;
    b->len = b->cap = 0;
    b->failed = 0;
}

void s9x_buf_free(struct s9x_buf *b)
{
    if (b->data) s9x_free(b->sys, b->data);
    b->data = 0;
    b->len = b->cap = 0;
    b->failed = 0;
}

int s9x_buf_add(struct s9x_buf *b, const char *s, unsigned long n)
{
    if (b->failed) return 0;
    if (b->len + n + 1 > b->cap) {
        unsigned long cap = b->cap ? b->cap : 256;
        char *p;
        while (cap < b->len + n + 1) {
            if (cap > 0x10000000UL) {
                b->failed = 1;
                return 0;
            }
            cap *= 2;
        }
        p = s9x_alloc(b->sys, cap);
        if (!p) {
            b->failed = 1;
            return 0;
        }
        if (b->data) {
            s9x_mcopy(p, b->data, b->len);
            s9x_free(b->sys, b->data);
        }
        b->data = p;
        b->cap = cap;
    }
    s9x_mcopy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = 0;
    return 1;
}

int s9x_buf_str(struct s9x_buf *b, const char *s)
{
    return s9x_buf_add(b, s ? s : "", s9x_len(s));
}

int s9x_buf_dec(struct s9x_buf *b, unsigned long v)
{
    char t[12];
    int i = 11;
    t[i] = 0;
    do {
        t[--i] = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v);
    return s9x_buf_str(b, t + i);
}

int s9x_buf_hex(struct s9x_buf *b, unsigned long v, unsigned digits)
{
    static const char hex[] = "0123456789abcdef";
    char t[9];
    unsigned i;
    if (digits > 8) digits = 8;
    for (i = 0; i < digits; i++) t[i] = hex[(v >> (4 * (digits - 1 - i))) & 15];
    t[digits] = 0;
    return s9x_buf_str(b, t);
}

int s9x_buf_line(struct s9x_buf *b, const char *s)
{
    return s9x_buf_str(b, s) && s9x_buf_add(b, "\r\n", 2);
}

char *s9x_buf_take(struct s9x_buf *b)
{
    char *p;
    if (b->failed) {
        s9x_buf_free(b);
        return 0;
    }
    if (!b->data && !s9x_buf_add(b, "", 0)) return 0;
    p = b->data;
    b->data = 0;
    b->len = b->cap = 0;
    return p;
}

/* Whether an instance id is one Windows made: it has an & in it, or is INST_
   and digits. It says where the device is. A device could give such a string as
   its serial number; nothing in the registry tells the two apart. */
static int own_id(const char *s)
{
    unsigned i;
    if (s9x_istarts(s, "INST_")) {
        for (i = 5; s[i] >= '0' && s[i] <= '9'; i++) {}
        if (i > 5 && (!s[i] || s[i] == '\\')) return 1;
    }
    for (i = 0; s[i] && s[i] != '\\'; i++)
        if (s[i] == '&') return 1;
    return 0;
}

/* A USB device's serial number stands in its instance id, and in the id of
   each of its collections, and stays out of messages and the log. */
const char *s9x_shown(const char *s, char *out, unsigned size)
{
    unsigned at, end, i;
    int hid;
    if (!s) return s;
    at = s9x_istarts(s, "Enum\\") ? 5 : 0;      /* the device's registry key */
    hid = s9x_istarts(s + at, "HID\\");
    if (!hid && !s9x_istarts(s + at, "USB\\")) return s;
    for (end = at + 4; s[end] && s[end] != '\\'; end++) {}
    if (!s[end] || end >= size) return s;
    if (hid) {
        /* A collection names its parent USB&VID_v&PID_p&instance. */
        for (i = end + 1; s[i] && !s9x_istarts(s + i, "USB&VID_"); i++) {}
        if (!s[i]) return s;
    } else if (own_id(s + end + 1)) {
        return s;
    }
    for (i = 0; i < end; i++) out[i] = s[i];
    out[end] = 0;
    return out;
}

void s9x_log(const struct s9x_sys *sys, const char *a, const char *b, const char *c)
{
    char line[512];
    unsigned n = 0;
    const char *parts[3];
    unsigned i;

    parts[0] = a;
    parts[1] = b;
    parts[2] = c;
    for (i = 0; i < 3; i++) {
        char id[S9X_PATH];
        const char *s = s9x_shown(parts[i], id, sizeof(id));
        while (s && *s && n + 1 < sizeof(line)) line[n++] = *s++;
    }
    line[n] = 0;
    if (sys->log) sys->log(sys->ctx, line);
}

int s9x_read(const struct s9x_sys *sys, const char *path, char **data, unsigned long *len)
{
    unsigned long size = 0, got = 0;
    char *p;
    int rc;

    *data = 0;
    *len = 0;
    rc = sys->file_size(sys->ctx, path, &size);
    if (rc != S9X_OK) return rc;
    if (size > S9X_MAX_FILE) return S9X_FAIL;
    p = s9x_alloc(sys, size + 1);
    if (!p) return S9X_FAIL;
    rc = sys->file_read(sys->ctx, path, (unsigned char *)p, size, &got);
    if (rc != S9X_OK || got > size) {
        s9x_free(sys, p);
        return rc == S9X_ABSENT ? S9X_ABSENT : S9X_FAIL;
    }
    p[got] = 0;
    *data = p;
    *len = got;
    return S9X_OK;
}

static void to_hex(const unsigned char d[32], char hex[65])
{
    static const char digits[] = "0123456789abcdef";
    unsigned i;
    for (i = 0; i < 32; i++) {
        hex[2 * i] = digits[d[i] >> 4];
        hex[2 * i + 1] = digits[d[i] & 15];
    }
    hex[64] = 0;
}

void s9x_hash_mem(const void *p, unsigned long n, char hex[65])
{
    struct rdch_sha256 s;
    rdch_u8 d[32];
    const unsigned char *q = p;

    rdch_sha256_init(&s);
    while (n) {
        unsigned step = n > 0x4000UL ? 0x4000U : (unsigned)n;
        rdch_sha256_update(&s, q, step);
        q += step;
        n -= step;
    }
    rdch_sha256_final(&s, d);
    to_hex(d, hex);
}

int s9x_hash_file(const struct s9x_sys *sys, const char *path, char hex[65])
{
    char *data;
    unsigned long len;
    int rc = s9x_read(sys, path, &data, &len);

    hex[0] = 0;
    if (rc != S9X_OK) return rc;
    s9x_hash_mem(data, len, hex);
    s9x_free(sys, data);
    return S9X_OK;
}

/* ---- published files (record 0033 section 6.2) ----
   Windows 95 has no rename that replaces, so a file is never published
   by deleting the old one first: the new text is written whole to
   <name>.NEW and checked, the old file is renamed to <name>.OLD, the new
   one to <name>, and only then is <name>.OLD deleted. A stop at any point
   leaves a complete generation under one of the three names, and every
   generation carries a trailer that proves it whole:
       [End]
       Length=<bytes before the trailer>
       Sha256=<their SHA-256>
   The INI readers skip the [End] section and the RDCHPS.SET reader stops
   at its END line, so the trailer changes nothing they read. */

static int safe_name(const char *path, const char *ext, char *out)
{
    unsigned long n = s9x_len(path);
    const char *dot = 0, *p;

    for (p = s9x_base(path); *p; p++)
        if (*p == '.') dot = p;
    if (dot) n = (unsigned long)(dot - path);
    if (n + 5 > S9X_PATH) return 0;
    s9x_mcopy(out, path, n);
    out[n] = '.';
    s9x_mcopy(out + n + 1, ext, 4);
    return 1;
}

int s9x_safe_body(const char *t, unsigned long len, unsigned long *body)
{
    unsigned long s, i, d, n = 0, head;
    char hex[65];

    *body = 0;
    if (len < 73 || t[len - 2] != '\r' || t[len - 1] != '\n') return 0;
    s = len - 73;
    if (!s9x_meq(t + s, "Sha256=", 7) || s < 2 || t[s - 2] != '\r' || t[s - 1] != '\n')
        return 0;
    for (i = s - 2; i > 0 && t[i - 1] >= '0' && t[i - 1] <= '9'; i--) {}
    d = s - 2 - i;
    if (d == 0 || d > 9 || i < 14 || !s9x_meq(t + i - 7, "Length=", 7)) return 0;
    head = i - 14;
    if (!s9x_meq(t + head, "[End]\r\n", 7)) return 0;
    for (; d; d--, i++) n = n * 10 + (unsigned long)(t[i] - '0');
    if (n != head) return 0;
    s9x_hash_mem(t, n, hex);
    if (!s9x_meq(t + s + 7, hex, 64)) return 0;
    *body = n;
    return 1;
}

/* 2 a whole generation, 1 present but not whole, 0 absent, -1 unreadable. */
static int safe_probe(const struct s9x_sys *sys, const char *path)
{
    char *t;
    unsigned long len, body;
    int rc = s9x_read(sys, path, &t, &len), whole;

    if (rc == S9X_ABSENT) return 0;
    if (rc != S9X_OK) return -1;
    whole = s9x_safe_body(t, len, &body);
    s9x_free(sys, t);
    return whole ? 2 : 1;
}

static int gone(const struct s9x_sys *sys, const char *path)
{
    int rc = sys->file_delete(sys->ctx, path);
    return rc == S9X_OK || rc == S9X_ABSENT;
}

/* Brings an interrupted publication back to <name> holding the newest
   whole generation, with no .NEW or .OLD beside it. */
static int safe_settle(const struct s9x_sys *sys, const char *path, const char *nw,
                       const char *old)
{
    int p = safe_probe(sys, path), n = safe_probe(sys, nw), o = safe_probe(sys, old);

    if (p < 0 || n < 0 || o < 0) return 0;
    if (p != 2 && (n == 2 || o == 2)) {
        const char *from = n == 2 ? nw : old;
        if (p == 1 && !gone(sys, path)) return 0;
        if (sys->file_rename(sys->ctx, from, path) != S9X_OK) return 0;
        s9x_log(sys, "Recovered an interrupted save: ", from, 0);
        if (from == nw) n = 0;
        else o = 0;
    }
    return (!n || gone(sys, nw)) && (!o || gone(sys, old));
}

int s9x_safe_settle(const struct s9x_sys *sys, const char *path)
{
    char nw[S9X_PATH], old[S9X_PATH];
    return safe_name(path, "NEW", nw) && safe_name(path, "OLD", old) &&
           safe_settle(sys, path, nw, old);
}

int s9x_write_safe(const struct s9x_sys *sys, const char *path, const char *data,
                   unsigned long len)
{
    char nw[S9X_PATH], old[S9X_PATH], hex[65];
    struct s9x_buf b;
    unsigned long body, sz;
    int had, rc;

    if (!safe_name(path, "NEW", nw) || !safe_name(path, "OLD", old) ||
        !safe_settle(sys, path, nw, old))
        return S9X_FAIL;
    s9x_buf_init(&b, sys);
    s9x_buf_add(&b, data ? data : "", len);
    /* Bytes the undo journal captured are a generation already. */
    if (!s9x_safe_body(data, len, &body)) {
        if (len && data[len - 1] != '\n') s9x_buf_add(&b, "\r\n", 2);
        body = b.len;
        s9x_hash_mem(b.data ? b.data : "", body, hex);
        s9x_buf_str(&b, "[End]\r\nLength=");
        s9x_buf_dec(&b, body);
        s9x_buf_str(&b, "\r\nSha256=");
        s9x_buf_add(&b, hex, 64);
        s9x_buf_add(&b, "\r\n", 2);
    }
    if (b.failed) {
        s9x_buf_free(&b);
        return S9X_FAIL;
    }
    rc = sys->file_write(sys->ctx, nw, b.data, b.len);
    s9x_buf_free(&b);
    if (rc != S9X_OK || safe_probe(sys, nw) != 2) {
        gone(sys, nw);
        return S9X_FAIL;
    }
    had = sys->file_size(sys->ctx, path, &sz) == S9X_OK;
    if (had && sys->file_rename(sys->ctx, path, old) != S9X_OK) {
        gone(sys, nw);
        return S9X_FAIL;
    }
    if (sys->file_rename(sys->ctx, nw, path) != S9X_OK) {
        /* The old generation goes back; if it cannot, both stay and the
           reader takes the new one (s9x_read_safe). */
        if (had && sys->file_rename(sys->ctx, old, path) == S9X_OK) gone(sys, nw);
        return S9X_FAIL;
    }
    if (had && !gone(sys, old)) s9x_log(sys, "Left behind (removed at the next save): ", old, 0);
    return S9X_OK;
}

int s9x_read_safe(const struct s9x_sys *sys, const char *path, char **data, unsigned long *len)
{
    char names[3][S9X_PATH];
    unsigned i;
    int present = 0; /* <name> or <name>.OLD is there, whole or not */

    *data = 0;
    *len = 0;
    if (!s9x_copy(names[0], S9X_PATH, path) || !safe_name(path, "NEW", names[1]) ||
        !safe_name(path, "OLD", names[2]))
        return S9X_FAIL;
    for (i = 0; i < 3; i++) {
        char *t;
        unsigned long n, body;
        int rc = s9x_read(sys, names[i], &t, &n);
        if (rc == S9X_ABSENT) continue;
        if (rc != S9X_OK) return S9X_FAIL;
        /* An empty one was deleted: a power cut right after brings it back
           (s9xwin.c, w_file_delete). */
        if (i != 1 && n) present = 1;
        if (s9x_safe_body(t, n, &body)) {
            t[body] = 0;
            *data = t;
            *len = body;
            if (i) s9x_log(sys, "Read an interrupted save: ", names[i], 0);
            return S9X_OK;
        }
        s9x_free(sys, t);
    }
    /* Present but no whole generation: never read as absent. A .NEW that
       is not whole alone is a first save that never finished: nothing was
       published (<name>.OLD exists only once a whole .NEW stands). */
    return present ? S9X_FAIL : S9X_ABSENT;
}
