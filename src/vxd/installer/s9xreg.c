/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Registry trees held in memory (for undo and the PS/2 exports) and the
   REGEDIT4 text of record 0007 section 4: exported by Setup from the live
   Enum and class keys, and imported back on removal through the table,
   since the engine cannot run REGEDIT inside Windows and wait for it. */
#include "s9xeng.h"

static const char hklm_name[] = "HKEY_LOCAL_MACHINE";

int s9x_reg_string_root(const struct s9x_sys *sys, enum s9x_root root, const char *key,
                        const char *value, char *out, unsigned size)
{
    unsigned long type = 0, n = size ? size - 1 : 0;
    int rc;

    if (!size) return S9X_FAIL;
    out[0] = 0;
    rc = sys->reg_get(sys->ctx, root, key, value, &type, (unsigned char *)out, &n);
    if (rc != S9X_OK) {
        out[0] = 0;
        return rc == S9X_SMALL ? S9X_FAIL : rc;
    }
    if (type != S9X_REG_SZ && type != S9X_REG_EXPAND_SZ) {
        out[0] = 0;
        return S9X_ABSENT;
    }
    if (n >= size) n = size - 1;
    out[n] = 0;
    while (n && out[n - 1] == 0) n--;
    return S9X_OK;
}

int s9x_reg_string(const struct s9x_sys *sys, const char *key, const char *value,
                   char *out, unsigned size)
{
    return s9x_reg_string_root(sys, S9X_HKLM, key, value, out, size);
}

int s9x_reg_set_string(const struct s9x_sys *sys, const char *key, const char *value,
                       const char *data)
{
    return sys->reg_set(sys->ctx, key, value, S9X_REG_SZ, (const unsigned char *)data,
                        s9x_len(data) + 1);
}

int s9x_key_exists(const struct s9x_sys *sys, const char *key)
{
    char name[S9X_MAX_NAME];
    unsigned long type, size = 0;
    int rc = sys->reg_subkey(sys->ctx, S9X_HKLM, key, 0, name, sizeof(name));
    if (rc == S9X_OK || rc == S9X_SMALL) return 1;
    size = sizeof(name);
    rc = sys->reg_value_at(sys->ctx, S9X_HKLM, key, 0, name, sizeof(name), &type,
                           (unsigned char *)name, &size);
    if (rc == S9X_OK || rc == S9X_SMALL) return 1;
    /* An empty key: probe its default value; ABSENT for a missing key and
       its value alike, so ask the parent. */
    {
        const char *b = s9x_base(key);
        char parent[S9X_PATH];
        unsigned long i;
        unsigned long n = (unsigned long)(b - key);
        if (!n) return 0;
        if (n > sizeof(parent)) return 0;
        s9x_mcopy(parent, key, n - 1);
        parent[n - 1] = 0;
        for (i = 0; i < 100000UL; i++) {
            if (sys->reg_subkey(sys->ctx, S9X_HKLM, parent, i, name, sizeof(name)) != S9X_OK)
                return 0;
            if (s9x_ieq(name, b)) return 1;
        }
    }
    return 0;
}

/* ---- capture ---- */

static void free_values(const struct s9x_sys *sys, struct s9x_rval *v)
{
    while (v) {
        struct s9x_rval *n = v->next;
        s9x_free(sys, v->name);
        s9x_free(sys, v->data);
        s9x_free(sys, v);
        v = n;
    }
}

void s9x_tree_free(const struct s9x_sys *sys, struct s9x_tree *t)
{
    struct s9x_rkey *k = t->keys;
    while (k) {
        struct s9x_rkey *n = k->next;
        free_values(sys, k->values);
        s9x_free(sys, k->rel);
        s9x_free(sys, k);
        k = n;
    }
    s9x_free(sys, t->key);
    t->key = 0;
    t->keys = 0;
    t->present = 0;
}

static int read_values(const struct s9x_sys *sys, enum s9x_root root, const char *key,
                       struct s9x_rval **out)
{
    char name[S9X_MAX_NAME];
    unsigned long i, type, size, cap = 512;
    unsigned char *data = s9x_alloc(sys, cap);
    struct s9x_rval **tail = out;
    int rc;

    if (!data) return S9X_FAIL;
    for (i = 0; i < 4096UL; i++) {
        size = cap;
        rc = sys->reg_value_at(sys->ctx, root, key, i, name, sizeof(name), &type, data, &size);
        if (rc == S9X_SMALL && size > cap && size <= S9X_MAX_FILE) {
            s9x_free(sys, data);
            cap = size;
            data = s9x_alloc(sys, cap);
            if (!data) return S9X_FAIL;
            size = cap;
            rc = sys->reg_value_at(sys->ctx, root, key, i, name, sizeof(name), &type, data,
                                   &size);
        }
        if (rc == S9X_ABSENT) break;
        if (rc != S9X_OK) {
            s9x_free(sys, data);
            return S9X_FAIL;
        }
        {
            struct s9x_rval *v = s9x_alloc(sys, sizeof(*v));
            if (!v) {
                s9x_free(sys, data);
                return S9X_FAIL;
            }
            *tail = v;
            tail = &v->next;
            v->name = s9x_dup(sys, name);
            v->type = type;
            v->size = size;
            v->data = s9x_alloc(sys, size);
            if (!v->name || !v->data) {
                s9x_free(sys, data);
                return S9X_FAIL;
            }
            s9x_mcopy(v->data, data, size);
        }
    }
    s9x_free(sys, data);
    return i < 4096UL ? S9X_OK : S9X_FAIL;
}

static int capture_key(const struct s9x_sys *sys, enum s9x_root root, const char *base,
                       const char *rel, struct s9x_rkey ***tail, unsigned *count, int depth)
{
    char full[S9X_PATH], name[S9X_MAX_NAME], child[S9X_PATH];
    struct s9x_rkey *k;
    unsigned long i;
    int rc;

    if (depth > 24 || ++*count > S9X_MAX_TREE) return S9X_FAIL;
    if (*rel) {
        if (!s9x_join(full, sizeof(full), base, rel)) return S9X_FAIL;
    } else if (!s9x_copy(full, sizeof(full), base)) {
        return S9X_FAIL;
    }
    k = s9x_alloc(sys, sizeof(*k));
    if (!k) return S9X_FAIL;
    **tail = k;
    *tail = &k->next;
    k->rel = s9x_dup(sys, rel);
    if (!k->rel || read_values(sys, root, full, &k->values) != S9X_OK) return S9X_FAIL;
    for (i = 0;; i++) {
        rc = sys->reg_subkey(sys->ctx, root, full, i, name, sizeof(name));
        if (rc == S9X_ABSENT) break;
        if (rc != S9X_OK) return S9X_FAIL;
        if (*rel) {
            if (!s9x_join(child, sizeof(child), rel, name)) return S9X_FAIL;
        } else if (!s9x_copy(child, sizeof(child), name)) {
            return S9X_FAIL;
        }
        if (capture_key(sys, root, base, child, tail, count, depth + 1) != S9X_OK)
            return S9X_FAIL;
    }
    return S9X_OK;
}

int s9x_tree_capture(const struct s9x_sys *sys, enum s9x_root root, const char *key,
                     struct s9x_tree *t)
{
    struct s9x_rkey **tail = &t->keys;
    unsigned count = 0;

    t->keys = 0;
    t->present = 0;
    t->key = s9x_dup(sys, key);
    if (!t->key) return S9X_FAIL;
    if (!s9x_key_exists(sys, key) && root == S9X_HKLM) return S9X_OK;
    t->present = 1;
    if (capture_key(sys, root, key, "", &tail, &count, 0) != S9X_OK) {
        s9x_tree_free(sys, t);
        return S9X_FAIL;
    }
    return S9X_OK;
}

static const struct s9x_rval *find_value(const struct s9x_rkey *k, const char *name);

/* What the key has that t does not goes. */
static int trim(const struct s9x_sys *sys, const struct s9x_tree *t, const struct s9x_tree *now)
{
    const struct s9x_rkey *k, *old;
    char full[S9X_PATH];
    int rc;

    for (k = now->keys; k; k = k->next) {
        const struct s9x_rval *v;
        if (*k->rel ? !s9x_join(full, sizeof(full), t->key, k->rel) : !s9x_copy(full, sizeof(full), t->key))
            return S9X_FAIL;
        for (old = t->keys; old && !s9x_ieq(old->rel, k->rel); old = old->next) {}
        if (!old) {
            rc = sys->reg_delete_tree(sys->ctx, full);
            if (rc != S9X_OK && rc != S9X_ABSENT) return S9X_FAIL;
            continue;
        }
        for (v = k->values; v; v = v->next)
            if (!find_value(old, v->name) && sys->reg_delete_value(sys->ctx, full, v->name) != S9X_OK)
                return S9X_FAIL;
    }
    return S9X_OK;
}

/* The key is written over, never deleted first: a device's class key
   without its loader at a start is a mouse that does not work. */
static int tree_restore(const struct s9x_sys *sys, const struct s9x_tree *t)
{
    const struct s9x_rkey *k;
    struct s9x_tree now;
    char full[S9X_PATH];
    int rc;

    if (!t->present) {
        rc = sys->reg_delete_tree(sys->ctx, t->key);
        return rc == S9X_OK || rc == S9X_ABSENT ? S9X_OK : S9X_FAIL;
    }
    for (k = t->keys; k; k = k->next) {
        const struct s9x_rval *v;
        if (*k->rel) {
            if (!s9x_join(full, sizeof(full), t->key, k->rel)) return S9X_FAIL;
        } else if (!s9x_copy(full, sizeof(full), t->key)) {
            return S9X_FAIL;
        }
        if (sys->reg_create_key(sys->ctx, full) != S9X_OK) return S9X_FAIL;
        for (v = k->values; v; v = v->next)
            if (sys->reg_set(sys->ctx, full, v->name, v->type, v->data, v->size) != S9X_OK)
                return S9X_FAIL;
    }
    if (s9x_tree_capture(sys, S9X_HKLM, t->key, &now) != S9X_OK) return S9X_FAIL;
    rc = trim(sys, t, &now);
    s9x_tree_free(sys, &now);
    return rc;
}

/* Once more when a write fails: the snapshot is gone after this. */
int s9x_tree_restore(const struct s9x_sys *sys, const struct s9x_tree *t)
{
    return tree_restore(sys, t) == S9X_OK ? S9X_OK : tree_restore(sys, t);
}

static const struct s9x_rval *find_value(const struct s9x_rkey *k, const char *name)
{
    const struct s9x_rval *v;
    for (v = k->values; v; v = v->next)
        if (s9x_ieq(v->name, name)) return v;
    return 0;
}

static unsigned count_keys(const struct s9x_tree *t)
{
    unsigned n = 0;
    const struct s9x_rkey *k;
    for (k = t->keys; k; k = k->next) n++;
    return n;
}

int s9x_tree_equal(const struct s9x_tree *a, const struct s9x_tree *b)
{
    const struct s9x_rkey *x, *y;
    if (a->present != b->present) return 0;
    if (count_keys(a) != count_keys(b)) return 0;
    for (x = a->keys; x; x = x->next) {
        const struct s9x_rval *v;
        unsigned na = 0, nb = 0;
        for (y = b->keys; y && !s9x_ieq(x->rel, y->rel); y = y->next) {}
        if (!y) return 0;
        for (v = x->values; v; v = v->next) {
            const struct s9x_rval *w = find_value(y, v->name);
            na++;
            if (!w || w->type != v->type || w->size != v->size ||
                !s9x_meq(w->data, v->data, v->size)) return 0;
        }
        for (v = y->values; v; v = v->next) nb++;
        if (na != nb) return 0;
    }
    return 1;
}

/* ---- REGEDIT4 export ---- */

static int quoted(struct s9x_buf *b, const char *s, unsigned long n)
{
    unsigned long i;
    s9x_buf_add(b, "\"", 1);
    for (i = 0; i < n; i++) {
        if (s[i] == '\\' || s[i] == '"') s9x_buf_add(b, "\\", 1);
        s9x_buf_add(b, s + i, 1);
    }
    return s9x_buf_add(b, "\"", 1);
}

static int plain_string(const struct s9x_rval *v, unsigned long *n)
{
    unsigned long i, len = v->size;
    if (v->type != S9X_REG_SZ) return 0;
    while (len && v->data[len - 1] == 0) len--;
    /* A string with a control byte or a second NUL cannot be one line. */
    for (i = 0; i < len; i++)
        if (v->data[i] < ' ' && v->data[i] != '\t') return 0;
    if (len + 1 < v->size) return 0;
    *n = len;
    return 1;
}

static int export_value(struct s9x_buf *b, const struct s9x_rval *v)
{
    unsigned long n, i;

    if (!*v->name) s9x_buf_add(b, "@", 1);
    else quoted(b, v->name, s9x_len(v->name));
    s9x_buf_add(b, "=", 1);
    if (plain_string(v, &n)) {
        quoted(b, (const char *)v->data, n);
    } else if (v->type == S9X_REG_DWORD && v->size == 4) {
        unsigned long d = (unsigned long)v->data[0] | ((unsigned long)v->data[1] << 8) |
                          ((unsigned long)v->data[2] << 16) | ((unsigned long)v->data[3] << 24);
        s9x_buf_str(b, "dword:");
        s9x_buf_hex(b, d, 8);
    } else {
        if (v->type == S9X_REG_BINARY) {
            s9x_buf_str(b, "hex:");
        } else {
            s9x_buf_str(b, "hex(");
            s9x_buf_hex(b, v->type, v->type > 15 ? 8 : 1);
            s9x_buf_str(b, "):");
        }
        for (i = 0; i < v->size; i++) {
            if (i) s9x_buf_add(b, ",", 1);
            s9x_buf_hex(b, v->data[i], 2);
        }
    }
    return s9x_buf_add(b, "\r\n", 2);
}

int s9x_tree_export(const struct s9x_tree *t, struct s9x_buf *b)
{
    const struct s9x_rkey *k;
    const struct s9x_rval *v;

    if (!t->present) return !b->failed;
    for (k = t->keys; k; k = k->next) {
        s9x_buf_add(b, "[", 1);
        s9x_buf_str(b, hklm_name);
        s9x_buf_add(b, "\\", 1);
        s9x_buf_str(b, t->key);
        if (*k->rel) {
            s9x_buf_add(b, "\\", 1);
            s9x_buf_str(b, k->rel);
        }
        s9x_buf_add(b, "]\r\n", 3);
        for (v = k->values; v; v = v->next) export_value(b, v);
        s9x_buf_add(b, "\r\n", 2);
    }
    return !b->failed;
}

/* ---- REGEDIT4 import ---- */

int s9x_reg_heading(struct s9x_span line, char *key, unsigned size)
{
    struct s9x_span s = s9x_trim(line.p, line.n);
    unsigned long n = s9x_len(hklm_name);

    if (s.n < 3 || s.p[0] != '[' || s.p[s.n - 1] != ']') return 0;
    s.p++;
    s.n -= 2;
    if (s.n <= n + 1 || !s9x_ieqn(s.p, hklm_name, n) || s.p[n] != '\\') return 0;
    s.p += n + 1;
    s.n -= n + 1;
    if (s.n + 1 > size) return 0;
    s9x_mcopy(key, s.p, s.n);
    key[s.n] = 0;
    return 1;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = s9x_lower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* A quoted REGEDIT4 string; returns the index after the closing quote. */
static long unquote(const char *p, unsigned long n, char *out, unsigned long cap,
                    unsigned long *len)
{
    unsigned long i = 1, o = 0;
    if (!n || p[0] != '"') return -1;
    while (i < n) {
        char c = p[i++];
        if (c == '"') {
            *len = o;
            return (long)i;
        }
        if (c == '\\') {
            if (i == n) return -1;
            c = p[i++];
        }
        if (o + 1 >= cap) return -1;
        out[o++] = c;
    }
    return -1;
}

struct reader {
    const char *t;
    unsigned long n, off;
};

static int read_line(struct reader *r, struct s9x_span *line)
{
    unsigned long p = r->off;
    if (p >= r->n) return 0;
    line->p = r->t + p;
    while (p < r->n && r->t[p] != '\r' && r->t[p] != '\n') p++;
    line->n = (unsigned long)(r->t + p - line->p);
    if (p < r->n && r->t[p] == '\r') p++;
    if (p < r->n && r->t[p] == '\n') p++;
    r->off = p;
    *line = s9x_trim(line->p, line->n);
    return 1;
}

/* The bytes of a hex list, which may continue on the next lines after a
   trailing backslash. */
static int hex_bytes(const struct s9x_sys *sys, struct reader *r, struct s9x_span s,
                     unsigned char **data, unsigned long *size)
{
    struct s9x_buf b;
    unsigned long i;
    s9x_buf_init(&b, sys);
    for (;;) {
        int more = 0;
        for (i = 0; i < s.n;) {
            char c = s.p[i];
            if (c == ' ' || c == '\t' || c == ',') {
                i++;
                continue;
            }
            if (c == '\\' && i + 1 == s.n) {
                more = 1;
                break;
            }
            if (i + 1 >= s.n || hexval(c) < 0 || hexval(s.p[i + 1]) < 0) {
                s9x_buf_free(&b);
                return 0;
            }
            {
                char byte = (char)(hexval(c) * 16 + hexval(s.p[i + 1]));
                s9x_buf_add(&b, &byte, 1);
            }
            i += 2;
        }
        if (!more) break;
        if (!read_line(r, &s)) {
            s9x_buf_free(&b);
            return 0;
        }
    }
    if (b.failed) {
        s9x_buf_free(&b);
        return 0;
    }
    *size = b.len;
    *data = (unsigned char *)s9x_buf_take(&b);
    return *data != 0;
}

static int import_value(const struct s9x_sys *sys, struct reader *r, const char *key,
                        struct s9x_span line, const char *driver_override)
{
    char name[S9X_MAX_NAME];
    unsigned long nlen = 0, size = 0, type, i;
    unsigned char *data = 0;
    struct s9x_span v;
    long at;
    int rc;

    if (line.p[0] == '@') {
        name[0] = 0;
        at = 1;
    } else {
        at = unquote(line.p, line.n, name, sizeof(name), &nlen);
        if (at < 0) return S9X_FAIL;
        name[nlen] = 0;
    }
    v = s9x_trim(line.p + at, line.n - (unsigned long)at);
    if (!v.n || v.p[0] != '=') return S9X_FAIL;
    v = s9x_trim(v.p + 1, v.n - 1);
    if (driver_override && s9x_ieq(name, "Driver")) {
        return s9x_reg_set_string(sys, key, name, driver_override) == S9X_OK ? S9X_OK : S9X_FAIL;
    }
    if (v.n == 1 && v.p[0] == '-') {
        rc = sys->reg_delete_value(sys->ctx, key, name);
        return rc == S9X_OK || rc == S9X_ABSENT ? S9X_OK : S9X_FAIL;
    }
    if (v.n && v.p[0] == '"') {
        unsigned long len = 0;
        data = s9x_alloc(sys, v.n + 1);
        if (!data) return S9X_FAIL;
        at = unquote(v.p, v.n, (char *)data, v.n + 1, &len);
        if (at < 0 || (unsigned long)at != v.n) {
            s9x_free(sys, data);
            return S9X_FAIL;
        }
        data[len] = 0;
        type = S9X_REG_SZ;
        size = len + 1;
    } else if (v.n == 14 && s9x_ieqn(v.p, "dword:", 6)) {
        unsigned long d = 0;
        for (i = 6; i < 14; i++) {
            if (hexval(v.p[i]) < 0) return S9X_FAIL;
            d = d * 16 + (unsigned long)hexval(v.p[i]);
        }
        data = s9x_alloc(sys, 4);
        if (!data) return S9X_FAIL;
        data[0] = (unsigned char)d;
        data[1] = (unsigned char)(d >> 8);
        data[2] = (unsigned char)(d >> 16);
        data[3] = (unsigned char)(d >> 24);
        type = S9X_REG_DWORD;
        size = 4;
    } else if (v.n >= 4 && s9x_ieqn(v.p, "hex", 3)) {
        i = 3;
        type = S9X_REG_BINARY;
        if (v.p[i] == '(') {
            type = 0;
            for (i++; i < v.n && v.p[i] != ')'; i++) {
                if (hexval(v.p[i]) < 0) return S9X_FAIL;
                type = type * 16 + (unsigned long)hexval(v.p[i]);
            }
            if (i == v.n) return S9X_FAIL;
            i++;
        }
        if (i >= v.n || v.p[i] != ':') return S9X_FAIL;
        i++;
        {
            struct s9x_span rest;
            rest.p = v.p + i;
            rest.n = v.n - i;
            if (!hex_bytes(sys, r, rest, &data, &size)) return S9X_FAIL;
        }
    } else {
        return S9X_FAIL;
    }
    rc = sys->reg_set(sys->ctx, key, name, type, data, size);
    s9x_free(sys, data);
    return rc == S9X_OK ? S9X_OK : S9X_FAIL;
}

static int import_text(const struct s9x_sys *sys, const char *text, unsigned long n,
                       const char *key_override, const char *driver_override, int one)
{
    struct reader r;
    struct s9x_span line;
    char key[S9X_PATH];
    int in = 0, sections = 0;

    r.t = text;
    r.n = n;
    r.off = 0;
    while (read_line(&r, &line)) {
        if (!line.n || line.p[0] == ';') continue;
        if (s9x_span_is(line, "REGEDIT4")) continue;
        if (line.p[0] == '[') {
            if (one && sections) return S9X_FAIL;
            sections++;
            if (line.n > 2 && line.p[1] == '-') {
                struct s9x_span rest;
                char del[S9X_PATH];
                int rc;
                rest.p = line.p + 1;
                rest.n = line.n - 1;
                del[0] = '[';
                if (rest.n + 1 > sizeof(del)) return S9X_FAIL;
                s9x_mcopy(del + 1, rest.p + 1, rest.n - 1);
                rest.p = del;
                if (!s9x_reg_heading(rest, key, sizeof(key))) return S9X_FAIL;
                rc = sys->reg_delete_tree(sys->ctx, key);
                if (rc != S9X_OK && rc != S9X_ABSENT) return S9X_FAIL;
                in = 0;
                continue;
            }
            if (!s9x_reg_heading(line, key, sizeof(key))) return S9X_FAIL;
            if (key_override && !s9x_copy(key, sizeof(key), key_override)) return S9X_FAIL;
            if (sys->reg_create_key(sys->ctx, key) != S9X_OK) return S9X_FAIL;
            in = 1;
            continue;
        }
        if (!in || import_value(sys, &r, key, line, driver_override) != S9X_OK)
            return S9X_FAIL;
    }
    return S9X_OK;
}

int s9x_reg_import_section(const struct s9x_sys *sys, struct s9x_span section,
                           const char *key_override, const char *driver_override)
{
    return import_text(sys, section.p, section.n, key_override, driver_override, 1);
}

int s9x_reg_import(const struct s9x_sys *sys, const char *text, unsigned long n)
{
    return import_text(sys, text, n, 0, 0, 0);
}
