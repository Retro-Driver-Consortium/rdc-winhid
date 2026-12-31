/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The kit: the root SHA256.TXT of record 0019 section 9.1 (lowercase hex,
   two spaces, the /-separated path from the kit root, CRLF), and the few
   INF facts Setup reads itself: the models, the CopyFiles lists, and the
   HKLM AddReg lines of the static install. */
#include "s9xeng.h"

void s9x_kit_free(const struct s9x_sys *sys, struct s9x_kit *k)
{
    unsigned i;
    for (i = 0; i < k->count; i++) s9x_free(sys, k->v[i].rel);
    s9x_free(sys, k->v);
    k->v = 0;
    k->count = 0;
    k->readable = 0;
}

static int is_hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

/* One flat 8.3 name: 1 to 8 characters, an optional dot and 1 to 3
   more, none of them a separator, a drive colon, a wildcard or a
   character Windows 95 refuses in a short name. */
int s9x_name83(const char *name, unsigned long n)
{
    unsigned long i, base = 0, ext = 0;
    int dot = 0;
    for (i = 0; i < n; i++) {
        char c = name[i];
        if (c == '.') {
            if (dot || !base) return 0;
            dot = 1;
            continue;
        }
        if ((unsigned char)c <= ' ' || (unsigned char)c >= 0x7f || c == '\\' || c == '/' ||
            c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' ||
            c == '+' || c == ',' || c == ';' || c == '=' || c == '[' || c == ']')
            return 0;
        if (dot) ext++;
        else base++;
    }
    return base >= 1 && base <= 8 && ext <= 3 && (!dot || ext >= 1);
}

static int sep(char c)
{
    return c == '/' || c == '\\';
}

/* A kit path is relative and plain: no root, no drive, no empty, "." or
   ".." component; the family folder and tools/ hold flat 8.3 names only,
   the only paths Setup copies from (record 0033 sections 4 and 6.1). */
static int kit_path_ok(const char *r, unsigned long n)
{
    unsigned long i = 0, comps = 0, first_end = 0;
    if (!n || sep(r[0])) return 0;
    while (i <= n) {
        unsigned long s = i;
        while (i < n && !sep(r[i])) i++;
        if (i == s || (i - s == 1 && r[s] == '.') || (i - s == 2 && r[s] == '.' && r[s + 1] == '.'))
            return 0;
        {
            unsigned long j;
            for (j = s; j < i; j++)
                if (r[j] == ':' || (unsigned char)r[j] < ' ') return 0;
        }
        if (!comps) first_end = i;
        comps++;
        i++;
    }
    if ((first_end == sizeof(S9X_FOLDER) - 1 && s9x_ieqn(r, S9X_FOLDER, first_end)) ||
        (first_end == 5 && s9x_ieqn(r, "tools", 5)))
        return comps == 2 && s9x_name83(r + first_end + 1, n - first_end - 1);
    return 1;
}

static int same_path(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        if (sep(*a) && sep(*b)) continue;
        if (s9x_lower(*a) != s9x_lower(*b)) return 0;
    }
    return !*a && !*b;
}

int s9x_kit_read(const struct s9x_sys *sys, const char *kitroot, struct s9x_kit *k)
{
    char path[S9X_PATH], *text;
    unsigned long len, off = 0, lines = 0;
    unsigned cap = 0;
    int rc;

    k->v = 0;
    k->count = 0;
    k->readable = 0;
    if (!s9x_join(path, sizeof(path), kitroot, "SHA256.TXT")) return S9X_FAIL;
    rc = s9x_read(sys, path, &text, &len);
    if (rc != S9X_OK) return rc;
    while (off < len) {
        unsigned long s = off, e, i;
        while (off < len && text[off] != '\n') off++;
        e = off;
        if (off < len) off++;
        if (e > s && text[e - 1] == '\r') e--;
        if (e == s) continue;
        if (++lines > 4096UL) break;
        /* A malformed line makes the whole list unusable. */
        if (e - s < 67 || text[s + 64] != ' ' || text[s + 65] != ' ') goto bad;
        for (i = 0; i < 64; i++)
            if (!is_hex(text[s + i])) goto bad;
        if (k->count == cap) {
            unsigned n = cap ? cap * 2 : 32, j;
            struct s9x_kitfile *v = s9x_alloc(sys, (unsigned long)n * sizeof(*v));
            if (!v) goto bad;
            for (j = 0; j < k->count; j++) v[j] = k->v[j];
            s9x_free(sys, k->v);
            k->v = v;
            cap = n;
        }
        /* A path that could leave the folders it names, or a second
           entry for one file, makes the whole kit invalid. */
        if (!kit_path_ok(text + s + 66, e - s - 66)) goto bad;
        s9x_mcopy(k->v[k->count].hex, text + s, 64);
        k->v[k->count].hex[64] = 0;
        k->v[k->count].rel = s9x_dupn(sys, text + s + 66, e - s - 66);
        if (!k->v[k->count].rel) goto bad;
        for (i = 0; i < k->count; i++)
            if (same_path(k->v[i].rel, k->v[k->count].rel)) {
                k->count++;
                goto bad;
            }
        k->count++;
    }
    s9x_free(sys, text);
    k->readable = lines <= 4096UL;
    return k->readable ? S9X_OK : S9X_FAIL;
bad:
    s9x_free(sys, text);
    s9x_kit_free(sys, k);
    return S9X_FAIL;
}

const struct s9x_kitfile *s9x_kit_find(const struct s9x_kit *k, const char *folder,
                                       const char *name)
{
    unsigned long fl = s9x_len(folder), nl = s9x_len(name);
    unsigned i;
    for (i = 0; i < k->count; i++) {
        const char *r = k->v[i].rel;
        if (s9x_len(r) == fl + 1 + nl && s9x_ieqn(r, folder, fl) &&
            (r[fl] == '/' || r[fl] == '\\') && s9x_ieqn(r + fl + 1, name, nl))
            return &k->v[i];
    }
    return 0;
}

/* ---- INF text ---- */

#define MAX_FIELDS 40

struct fields {
    struct s9x_span f[MAX_FIELDS];
    unsigned n;
    struct s9x_span key;
    int has_key;
};

/* One INF line: an optional key before '=', then comma fields. Quotes
   group text with commas; ';' outside quotes starts a comment. */
static void split(const char *p, unsigned long n, struct fields *out)
{
    unsigned long i = 0, start = 0;
    int q = 0;
    unsigned long end = n;

    for (i = 0; i < n; i++) {
        if (p[i] == '"') q = !q;
        else if (!q && p[i] == ';') {
            end = i;
            break;
        }
    }
    out->n = 0;
    out->has_key = 0;
    q = 0;
    for (i = 0; i < end; i++) {
        if (p[i] == '"') q = !q;
        if (!q && p[i] == '=' && !out->has_key && !out->n) {
            out->key = s9x_trim(p, i);
            out->has_key = 1;
            start = i + 1;
            break;
        }
    }
    q = 0;
    for (i = start; i <= end; i++) {
        if (i < end && p[i] == '"') q = !q;
        if (i == end || (!q && p[i] == ',')) {
            if (out->n < MAX_FIELDS) {
                struct s9x_span s = s9x_trim(p + start, i - start);
                if (s.n >= 2 && s.p[0] == '"' && s.p[s.n - 1] == '"') {
                    s.p++;
                    s.n -= 2;
                }
                out->f[out->n++] = s;
            }
            start = i + 1;
        }
    }
    if (out->n == 1 && !out->f[0].n && !out->has_key) out->n = 0;
}

/* The body of the named section (first occurrence). */
static int section(const char *inf, const char *name, struct s9x_span *body)
{
    unsigned long off = 0;
    struct s9x_span n;
    while (s9x_ini_section(inf, &off, &n, body))
        if (s9x_span_is(n, name)) return 1;
    body->p = 0;
    body->n = 0;
    return 0;
}

static int next_raw(struct s9x_span body, unsigned long *off, struct s9x_span *line)
{
    unsigned long p = *off;
    while (p < body.n) {
        unsigned long s = p;
        while (p < body.n && body.p[p] != '\r' && body.p[p] != '\n') p++;
        line->p = body.p + s;
        line->n = p - s;
        while (p < body.n && (body.p[p] == '\r' || body.p[p] == '\n')) p++;
        *line = s9x_trim(line->p, line->n);
        if (line->n && line->p[0] != ';') {
            *off = p;
            return 1;
        }
    }
    *off = p;
    return 0;
}

static int span_dup(char *out, unsigned size, struct s9x_span s)
{
    if (s.n + 1 > size) return 0;
    s9x_mcopy(out, s.p, s.n);
    out[s.n] = 0;
    return 1;
}

/* Model sections: the named one, or every one [Manufacturer] lists. */
static int for_models(const struct s9x_sys *sys, const char *inf, const char *only,
                      struct s9x_idlist *ids, struct s9x_idlist *installs)
{
    struct s9x_span body, line, mb;
    unsigned long off = 0, o2;
    struct fields f;
    char name[S9X_MAX_NAME];
    struct s9x_idlist secs;
    unsigned i, j;
    int ok = 1;

    secs.id = 0;
    secs.count = 0;
    if (only) {
        ok = s9x_idlist_add(sys, &secs, only, s9x_len(only));
    } else if (section(inf, "Manufacturer", &body)) {
        while (ok && next_raw(body, &off, &line)) {
            split(line.p, line.n, &f);
            if (f.n && f.f[0].n) ok = s9x_idlist_add(sys, &secs, f.f[0].p, f.f[0].n);
        }
    }
    for (i = 0; ok && i < secs.count; i++) {
        if (!section(inf, secs.id[i], &mb)) continue;
        o2 = 0;
        while (ok && next_raw(mb, &o2, &line)) {
            split(line.p, line.n, &f);
            if (!f.has_key || !f.n) continue;
            if (installs && f.f[0].n) ok = s9x_idlist_add(sys, installs, f.f[0].p, f.f[0].n);
            for (j = 1; ok && ids && j < f.n; j++)
                if (f.f[j].n) ok = s9x_idlist_add(sys, ids, f.f[j].p, f.f[j].n);
        }
    }
    (void)name;
    s9x_idlist_free(sys, &secs);
    return ok ? S9X_OK : S9X_FAIL;
}

int s9x_inf_models(const struct s9x_sys *sys, const char *inf, const char *only,
                   struct s9x_idlist *ids)
{
    return for_models(sys, inf, only, ids, 0);
}

/* The model line with this id in the named model section; its key is the
   description. */
static int model_key(const char *inf, struct s9x_span name, const char *id, unsigned long len,
                     struct s9x_span *key, struct s9x_span *install)
{
    struct s9x_span body, line;
    unsigned long off = 0;
    struct fields f;
    char sec[S9X_MAX_NAME];
    unsigned j;

    if (!span_dup(sec, sizeof(sec), name) || !section(inf, sec, &body)) return 0;
    while (next_raw(body, &off, &line)) {
        split(line.p, line.n, &f);
        for (j = 1; f.has_key && j < f.n; j++)
            if (f.f[j].n == len && s9x_ieqn(f.f[j].p, id, len)) {
                *key = f.key;
                *install = f.f[0];
                return 1;
            }
    }
    return 0;
}

/* A value as written, or the [Strings] one a %name% stands for. */
static int inf_text(const char *inf, struct s9x_span v, char *out, unsigned size)
{
    struct s9x_span strings, line;
    unsigned long off = 0;
    struct fields t;

    if (v.n < 3 || v.p[0] != '%' || v.p[v.n - 1] != '%') return v.n && span_dup(out, size, v);
    if (section(inf, "Strings", &strings))
        while (next_raw(strings, &off, &line)) {
            split(line.p, line.n, &t);
            if (t.has_key && t.n && t.f[0].n && t.key.n == v.n - 2 &&
                s9x_ieqn(t.key.p, v.p + 1, t.key.n))
                return span_dup(out, size, t.f[0]);
        }
    return 0;
}

int s9x_inf_desc(const char *inf, const char *ids, struct s9x_model *m)
{
    struct s9x_span body, line, key, install, id;
    unsigned long off, len, o2;
    struct fields f;

    m->desc[0] = m->section[0] = m->id[0] = m->provider[0] = 0;
    /* The device's first id is its closest one. */
    for (; *ids; ids += len + (ids[len] == ',')) {
        for (len = 0; ids[len] && ids[len] != ','; len++) {}
        off = 0;
        if (!len || !section(inf, "Manufacturer", &body)) continue;
        while (next_raw(body, &off, &line)) {
            split(line.p, line.n, &f);
            if (!f.n || !model_key(inf, f.f[0], ids, len, &key, &install)) continue;
            /* No name leaves the caller's; the rest is read all the same. */
            if (!inf_text(inf, key, m->desc, sizeof(m->desc))) m->desc[0] = 0;
            /* What cannot be read is left out, not guessed. */
            id.p = ids;
            id.n = len;
            if (!span_dup(m->section, sizeof(m->section), install)) m->section[0] = 0;
            if (!span_dup(m->id, sizeof(m->id), id)) m->id[0] = 0;
            o2 = 0;
            if (section(inf, "Version", &body))
                while (next_raw(body, &o2, &line)) {
                    split(line.p, line.n, &f);
                    if (f.has_key && f.n && s9x_span_is(f.key, "Provider") &&
                        !inf_text(inf, f.f[0], m->provider, sizeof(m->provider)))
                        m->provider[0] = 0;
                }
            return 1;
        }
    }
    return 0;
}

struct core {
    const char *inf;
    unsigned long off;
    int inside;                         /* in the section install */
    struct s9x_span pick;               /* the model line last seen, up to its id */
};

/* The next line that s9x_inf_same compares, comments and empty ones too. Left out are only what
   s9x_inf_with_ids writes or drops, to the letter: a model line for a real USB
   device that is the line before it but for the id, and "CopyFiles=" with the
   section "<install>.Copy" in the section install. 0 at the end. */
static int next_core(struct core *c, const char *install, struct s9x_span *line)
{
    const char *inf = c->inf;
    unsigned long p = c->off, s, n = s9x_len(install);
    struct s9x_span last;
    struct fields f;
    while (inf[p]) {
        s = p;
        while (inf[p] && inf[p] != '\r' && inf[p] != '\n') p++;
        *line = s9x_trim(inf + s, p - s);
        if (inf[p] == '\r') p++;
        if (inf[p] == '\n') p++;
        c->off = p;
        if (line->n > 2 && line->p[0] == '[' && line->p[line->n - 1] == ']') {
            c->inside = s9x_span_is(s9x_trim(line->p + 1, line->n - 2), install);
            c->pick.n = 0;
            return 1;
        }
        f.n = 0;
        f.has_key = 0;
        if (line->n && line->p[0] != ';') split(line->p, line->n, &f);
        if (f.has_key && f.n) last = f.f[f.n - 1];
        if (!f.has_key || !f.n || last.p + last.n != line->p + line->n) {
            c->pick.n = 0;              /* Setup's lines follow the pick line at once */
            return 1;
        }
        if (c->inside && f.n == 1 && line->n == n + 15 && s9x_meq(line->p, "CopyFiles=", 10) &&
            s9x_meq(line->p + 10, install, n) && s9x_meq(line->p + 10 + n, ".Copy", 5)) {
            c->pick.n = 0;
            continue;
        }
        if (f.n == 2 && s9x_span_is(f.f[0], install)) {
            s = (unsigned long)(last.p - line->p);
            if (last.n > 8 && s9x_ieqn(last.p, "USB\\VID_", 8) && s == c->pick.n &&
                s9x_meq(line->p, c->pick.p, s))
                continue;
            c->pick.p = line->p;
            c->pick.n = s;
            return 1;
        }
        c->pick.n = 0;
        return 1;
    }
    c->off = p;
    return 0;
}

int s9x_inf_same(const char *a, const char *b, const char *install)
{
    struct core x, y;
    struct s9x_span p, q;
    int m, n;
    x.inf = a;
    y.inf = b;
    x.off = y.off = x.pick.n = y.pick.n = 0;
    x.inside = y.inside = 0;
    for (;;) {
        m = next_core(&x, install, &p);
        n = next_core(&y, install, &q);
        if (!m || !n) return m == n;
        if (p.n != q.n || !s9x_meq(p.p, q.p, p.n)) return 0;
    }
}

int s9x_inf_with_ids(const char *inf, const char *pick, const char *install,
                     const struct s9x_idlist *ids, struct s9x_buf *out)
{
    unsigned long p = 0, s, e;
    unsigned found = 0, i;
    int inside = 0;
    struct fields f;

    while (inf[p]) {
        struct s9x_span t;
        s = p;
        while (inf[p] && inf[p] != '\n') p++;
        e = p;
        if (inf[p]) p++;
        t = s9x_trim(inf + s, e > s && inf[e - 1] == '\r' ? e - s - 1 : e - s);
        f.n = 0;
        f.has_key = 0;
        if (t.n > 2 && t.p[0] == '[' && t.p[t.n - 1] == ']') {
            struct s9x_span name = s9x_trim(t.p + 1, t.n - 2);
            inside = s9x_span_is(name, install);
        } else if (t.n && t.p[0] != ';') {
            split(t.p, t.n, &f);
        }
        if (inside && f.has_key && s9x_span_is(f.key, "CopyFiles")) continue;
        s9x_buf_add(out, inf + s, p - s);
        if (!f.has_key || f.n < 2 || !s9x_span_is(f.f[f.n - 1], pick)) continue;
        found++;
        if (e == p) s9x_buf_str(out, "\r\n");
        for (i = 0; i < ids->count; i++) {
            s9x_buf_add(out, t.p, (unsigned long)(f.f[f.n - 1].p - t.p));
            s9x_buf_line(out, ids->id[i]);
        }
    }
    return found == 1 && !out->failed;
}

/* Values of one directive (CopyFiles=, AddReg=) of an install section. */
static int directive(const struct s9x_sys *sys, const char *inf, const char *install,
                     const char *what, struct s9x_idlist *out)
{
    struct s9x_span body, line;
    unsigned long off = 0;
    struct fields f;
    unsigned j;
    int ok = 1;

    if (!section(inf, install, &body)) return S9X_OK;
    while (ok && next_raw(body, &off, &line)) {
        split(line.p, line.n, &f);
        if (!f.has_key || !s9x_span_is(f.key, what)) continue;
        for (j = 0; ok && j < f.n; j++)
            if (f.f[j].n) ok = s9x_idlist_add(sys, out, f.f[j].p, f.f[j].n);
    }
    return ok ? S9X_OK : S9X_FAIL;
}

int s9x_inf_copyfiles(const struct s9x_sys *sys, const char *inf, struct s9x_idlist *files)
{
    struct s9x_idlist installs, copies;
    struct s9x_span body, line;
    struct fields f;
    unsigned i;
    int rc;

    installs.id = copies.id = 0;
    installs.count = copies.count = 0;
    rc = for_models(sys, inf, 0, 0, &installs);
    /* The static install section copies too (RDCSMBD.INF). */
    if (rc == S9X_OK && section(inf, "RDC.StaticInstall", &body))
        rc = s9x_idlist_add(sys, &installs, "RDC.StaticInstall", 17) ? S9X_OK : S9X_FAIL;
    for (i = 0; rc == S9X_OK && i < installs.count; i++)
        rc = directive(sys, inf, installs.id[i], "CopyFiles", &copies);
    for (i = 0; rc == S9X_OK && i < copies.count; i++) {
        unsigned long off = 0;
        if (copies.id[i][0] == '@') {
            if (!s9x_idlist_add(sys, files, copies.id[i] + 1, s9x_len(copies.id[i]) - 1))
                rc = S9X_FAIL;
            continue;
        }
        if (!section(inf, copies.id[i], &body)) continue;
        while (rc == S9X_OK && next_raw(body, &off, &line)) {
            split(line.p, line.n, &f);
            if (f.has_key || !f.n || !f.f[0].n) continue;
            if (!s9x_idlist_add(sys, files, f.f[0].p, f.f[0].n)) rc = S9X_FAIL;
        }
    }
    s9x_idlist_free(sys, &installs);
    s9x_idlist_free(sys, &copies);
    return rc;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = s9x_lower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* %name% from [Strings]; any other text as it is. */
static int expand(const char *inf, struct s9x_span s, char *out, unsigned size)
{
    struct s9x_span body, line;
    unsigned long off = 0;
    struct fields f;

    if (s.n >= 2 && s.p[0] == '%' && s.p[s.n - 1] == '%' && section(inf, "Strings", &body)) {
        struct s9x_span name;
        name.p = s.p + 1;
        name.n = s.n - 2;
        while (next_raw(body, &off, &line)) {
            split(line.p, line.n, &f);
            if (f.has_key && f.n && f.key.n == name.n && s9x_ieqn(f.key.p, name.p, name.n))
                return span_dup(out, size, f.f[0]);
        }
    }
    return span_dup(out, size, s);
}

int s9x_inf_addreg(const struct s9x_sys *sys, const char *inf, const char *install)
{
    struct s9x_idlist regs;
    struct s9x_span body, line;
    struct fields f;
    unsigned i, j;
    int rc;

    regs.id = 0;
    regs.count = 0;
    rc = directive(sys, inf, install, "AddReg", &regs);
    for (i = 0; rc == S9X_OK && i < regs.count; i++) {
        unsigned long off = 0;
        if (!section(inf, regs.id[i], &body)) continue;
        while (rc == S9X_OK && next_raw(body, &off, &line)) {
            char key[S9X_PATH], name[S9X_MAX_NAME], value[S9X_PATH];
            unsigned long flags = 0, type, size;
            unsigned char data[64];
            split(line.p, line.n, &f);
            if (f.has_key || f.n < 4 || !s9x_span_is(f.f[0], "HKLM")) continue;
            if (!expand(inf, f.f[1], key, sizeof(key)) ||
                !expand(inf, f.f[2], name, sizeof(name))) {
                rc = S9X_FAIL;
                break;
            }
            for (j = 0; j < f.f[3].n; j++) {
                if (hexval(f.f[3].p[j]) < 0 || f.f[3].p[j] > '9') break;
                flags = flags * 10 + (unsigned long)(f.f[3].p[j] - '0');
            }
            if (flags & 2UL) {
                unsigned long t, n = sizeof(data);
                int g = sys->reg_get(sys->ctx, S9X_HKLM, key, name, &t, data, &n);
                if (g != S9X_OK && g != S9X_SMALL && g != S9X_ABSENT)
                    s9x_log(sys, "Could not read, left as it is: ", name, 0);
                if (g != S9X_ABSENT) continue; /* no clobber, nor what cannot be read */
            }
            if (flags & 1UL) {
                type = S9X_REG_BINARY;
                size = 0;
                for (j = 4; j < f.n && size < sizeof(data); j++) {
                    if (f.f[j].n != 2 || hexval(f.f[j].p[0]) < 0 || hexval(f.f[j].p[1]) < 0) {
                        rc = S9X_FAIL;
                        break;
                    }
                    data[size++] = (unsigned char)(hexval(f.f[j].p[0]) * 16 + hexval(f.f[j].p[1]));
                }
                if (rc == S9X_OK &&
                    sys->reg_set(sys->ctx, key, name, type, data, size) != S9X_OK)
                    rc = S9X_FAIL;
            } else {
                struct s9x_span v;
                if (f.n > 4) v = f.f[4];
                else {
                    v.p = "";
                    v.n = 0;
                }
                if (!expand(inf, v, value, sizeof(value)) ||
                    s9x_reg_set_string(sys, key, name, value) != S9X_OK)
                    rc = S9X_FAIL;
            }
        }
    }
    s9x_idlist_free(sys, &regs);
    return rc;
}

/* The first entry of the nonresident-name table is the module
   description (record 0019 section 9.2): "<prefix> a.b.c.d". */
int s9x_ne_version(const unsigned char *p, unsigned long n, const char *prefix,
                   unsigned long *ms, unsigned long *ls)
{
    unsigned long ne, nrt, len, pl = s9x_len(prefix), i, part[4];
    unsigned k = 0;

    if (n < 0x40 || p[0] != 'M' || p[1] != 'Z') return 0;
    ne = (unsigned long)p[0x3c] | ((unsigned long)p[0x3d] << 8) |
         ((unsigned long)p[0x3e] << 16) | ((unsigned long)p[0x3f] << 24);
    if (ne > n - 0x40 || p[ne] != 'N' || p[ne + 1] != 'E') return 0;
    nrt = (unsigned long)p[ne + 0x2c] | ((unsigned long)p[ne + 0x2d] << 8) |
          ((unsigned long)p[ne + 0x2e] << 16) | ((unsigned long)p[ne + 0x2f] << 24);
    if (nrt >= n) return 0;
    len = p[nrt];
    if (nrt + 1 + len > n || len <= pl + 1 || !s9x_ieqn((const char *)p + nrt + 1, prefix, pl) ||
        p[nrt + 1 + pl] != ' ')
        return 0;
    part[0] = part[1] = part[2] = part[3] = 0;
    for (i = pl + 1; i < len; i++) {
        unsigned char c = p[nrt + 1 + i];
        if (c == '.') {
            if (++k > 3) return 0;
        } else if (c >= '0' && c <= '9') {
            part[k] = part[k] * 10 + (c - '0');
            if (part[k] > 0xffffUL) return 0;
        } else {
            return 0;
        }
    }
    if (k != 3) return 0;
    *ms = (part[0] << 16) | part[1];
    *ls = (part[2] << 16) | part[3];
    return 1;
}

/* The value an INF writes into the driver key itself ("HKR,,DevLoader,,X"),
   which the post-install check reads back (record 0033 section 7). */
int s9x_inf_hkr(const struct s9x_sys *sys, const char *inf, const char *name,
                char *out, unsigned size)
{
    struct s9x_idlist installs, regs;
    struct s9x_span body, line;
    struct fields f;
    unsigned i;
    int found = 0, rc;

    installs.id = regs.id = 0;
    installs.count = regs.count = 0;
    out[0] = 0;
    rc = for_models(sys, inf, 0, 0, &installs);
    for (i = 0; rc == S9X_OK && i < installs.count; i++)
        rc = directive(sys, inf, installs.id[i], "AddReg", &regs);
    for (i = 0; rc == S9X_OK && !found && i < regs.count; i++) {
        unsigned long off = 0;
        if (!section(inf, regs.id[i], &body)) continue;
        while (!found && next_raw(body, &off, &line)) {
            split(line.p, line.n, &f);
            if (f.has_key || f.n < 5 || !s9x_span_is(f.f[0], "HKR") || f.f[1].n ||
                !s9x_span_is(f.f[2], name))
                continue;
            found = expand(inf, f.f[4], out, size);
        }
    }
    s9x_idlist_free(sys, &installs);
    s9x_idlist_free(sys, &regs);
    return rc == S9X_OK && found ? S9X_OK : S9X_ABSENT;
}
