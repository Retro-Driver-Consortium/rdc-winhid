/* SPDX-License-Identifier: GPL-2.0-or-later */
/* INI text edits for SYSTEM.INI, WIN.INI, WININIT.INI and Setup's own
   record. Only the line an edit names changes; every other byte stays, so
   unrelated entries survive (record 0011 section 6.1 step 5). A section
   name is matched in its first occurrence only, as rdchup.c reads it. */
#include "s9xeng.h"

struct line {
    unsigned long start, end, next; /* end excludes the line break */
};

static int next_line(const char *t, unsigned long len, unsigned long *off, struct line *l)
{
    unsigned long p = *off;
    if (p >= len) return 0;
    l->start = p;
    while (p < len && t[p] != '\r' && t[p] != '\n') p++;
    l->end = p;
    if (p < len && t[p] == '\r') p++;
    if (p < len && t[p] == '\n') p++;
    l->next = p;
    *off = p;
    return 1;
}

/* 1 for a heading, with its trimmed name. */
static int heading(const char *t, const struct line *l, struct s9x_span *name)
{
    struct s9x_span s = s9x_trim(t + l->start, l->end - l->start);
    unsigned long i;
    if (!s.n || s.p[0] != '[') return 0;
    for (i = 1; i < s.n && s.p[i] != ']'; i++) {}
    if (i == s.n) return 0;
    *name = s9x_trim(s.p + 1, i - 1);
    return 1;
}

static int entry(const char *t, const struct line *l, struct s9x_span *key, struct s9x_span *value)
{
    struct s9x_span s = s9x_trim(t + l->start, l->end - l->start);
    unsigned long i;
    if (!s.n || s.p[0] == ';' || s.p[0] == '[') return 0;
    for (i = 0; i < s.n && s.p[i] != '='; i++) {}
    if (i == s.n) return 0;
    *key = s9x_trim(s.p, i);
    value->p = s.p + i + 1;
    value->n = s.n - i - 1;
    return 1;
}

/* Finds the first section and, inside it, the first key line. */
struct where {
    int section;              /* found */
    unsigned long body_end;   /* after the last line of the section */
    unsigned long insert;     /* after the last non-blank line of it */
    int key;
    struct line kl;
    unsigned long eq;         /* offset of '=' */
};

static void locate(const char *t, unsigned long len, const char *section, const char *key,
                   struct where *w)
{
    unsigned long off = 0;
    struct line l;
    struct s9x_span name, k, v;
    int in = 0;

    w->section = w->key = 0;
    w->body_end = w->insert = len;
    while (next_line(t, len, &off, &l)) {
        if (heading(t, &l, &name)) {
            if (in) {
                w->body_end = l.start;
                return;
            }
            if (s9x_span_is(name, section)) {
                in = 1;
                w->section = 1;
                w->insert = l.next;
                w->body_end = len;
            }
            continue;
        }
        if (!in) continue;
        if (s9x_trim(t + l.start, l.end - l.start).n) w->insert = l.next;
        if (key && !w->key && entry(t, &l, &k, &v) && s9x_span_is(k, key)) {
            w->key = 1;
            w->kl = l;
            w->eq = (unsigned long)(v.p - t) - 1;
        }
    }
}

static int splice(struct s9x_buf *b, unsigned long from, unsigned long to,
                  const char *a, unsigned long an, const char *c, unsigned long cn)
{
    struct s9x_buf n;
    s9x_buf_init(&n, b->sys);
    if (!s9x_buf_add(&n, b->data ? b->data : "", from) || !s9x_buf_add(&n, a, an) ||
        !s9x_buf_add(&n, c, cn) || !s9x_buf_add(&n, b->data + to, b->len - to)) {
        s9x_buf_free(&n);
        return 0;
    }
    s9x_buf_free(b);
    *b = n;
    return 1;
}

int s9x_ini_get(const char *text, const char *section, const char *key, struct s9x_span *value)
{
    struct where w;
    unsigned long len = s9x_len(text);
    locate(text, len, section, key, &w);
    if (!w.key) {
        value->p = 0;
        value->n = 0;
        return 0;
    }
    value->p = text + w.eq + 1;
    value->n = w.kl.end - w.eq - 1;
    return 1;
}

static int ensure_text(struct s9x_buf *b)
{
    return b->data || s9x_buf_add(b, "", 0);
}

/* A line inserted after the last line needs a break before it. */
static int add_line_at(struct s9x_buf *b, unsigned long at, const char *a, unsigned long an,
                       const char *c, unsigned long cn)
{
    struct s9x_buf l;
    int ok;
    s9x_buf_init(&l, b->sys);
    if (at > 0 && b->data[at - 1] != '\n') s9x_buf_add(&l, "\r\n", 2);
    s9x_buf_add(&l, a, an);
    s9x_buf_add(&l, c, cn);
    s9x_buf_add(&l, "\r\n", 2);
    ok = !l.failed && splice(b, at, at, l.data, l.len, "", 0);
    s9x_buf_free(&l);
    return ok;
}

int s9x_ini_set(struct s9x_buf *b, const char *section, const char *key,
                const char *value, unsigned long n)
{
    struct where w;
    struct s9x_buf l;
    int ok;

    if (!ensure_text(b)) return 0;
    locate(b->data, b->len, section, key, &w);
    if (w.key)
        return splice(b, w.eq + 1, w.kl.end, value, n, "", 0);
    s9x_buf_init(&l, b->sys);
    s9x_buf_str(&l, key);
    s9x_buf_add(&l, "=", 1);
    s9x_buf_add(&l, value, n);
    if (l.failed) {
        s9x_buf_free(&l);
        return 0;
    }
    if (w.section) {
        ok = add_line_at(b, w.insert, l.data, l.len, "", 0);
    } else {
        struct s9x_buf h;
        s9x_buf_init(&h, b->sys);
        s9x_buf_add(&h, "[", 1);
        s9x_buf_str(&h, section);
        s9x_buf_add(&h, "]\r\n", 3);
        ok = !h.failed && add_line_at(b, b->len, h.data, h.len, l.data, l.len);
        s9x_buf_free(&h);
    }
    s9x_buf_free(&l);
    return ok;
}

int s9x_ini_delete(struct s9x_buf *b, const char *section, const char *key)
{
    struct where w;
    if (!ensure_text(b)) return 0;
    locate(b->data, b->len, section, key, &w);
    if (!w.key) return 1;
    return splice(b, w.kl.start, w.kl.next, "", 0, "", 0);
}

int s9x_ini_replace_line(struct s9x_buf *b, const char *section, const char *key,
                         const char *line, unsigned long n)
{
    struct where w;
    if (!ensure_text(b)) return 0;
    locate(b->data, b->len, section, key, &w);
    if (!w.key) {
        if (!w.section) {
            struct s9x_buf h;
            int ok;
            s9x_buf_init(&h, b->sys);
            s9x_buf_add(&h, "[", 1);
            s9x_buf_str(&h, section);
            s9x_buf_add(&h, "]\r\n", 3);
            ok = !h.failed && add_line_at(b, b->len, h.data, h.len, line, n);
            s9x_buf_free(&h);
            return ok;
        }
        return add_line_at(b, w.insert, line, n, "", 0);
    }
    return splice(b, w.kl.start, w.kl.end, line, n, "", 0);
}

int s9x_ini_drop_section(struct s9x_buf *b, const char *section)
{
    unsigned long off = 0, start = 0;
    struct line l;
    struct s9x_span name;
    int in = 0;

    if (!ensure_text(b)) return 0;
    while (next_line(b->data, b->len, &off, &l)) {
        if (!heading(b->data, &l, &name)) continue;
        if (in) return splice(b, start, l.start, "", 0, "", 0);
        if (s9x_span_is(name, section)) {
            in = 1;
            start = l.start;
        }
    }
    return in ? splice(b, start, b->len, "", 0, "", 0) : 1;
}

int s9x_ini_section(const char *text, unsigned long *offset, struct s9x_span *name,
                    struct s9x_span *body)
{
    unsigned long len = s9x_len(text), off = *offset;
    struct line l;
    int in = 0;

    while (next_line(text, len, &off, &l)) {
        struct s9x_span n;
        if (!heading(text, &l, &n)) continue;
        if (in) {
            body->n = (unsigned long)(text + l.start - body->p);
            *offset = l.start;
            return 1;
        }
        in = 1;
        *name = n;
        body->p = text + l.next;
    }
    if (!in) return 0;
    body->n = (unsigned long)(text + len - body->p);
    *offset = len;
    return 1;
}

int s9x_ini_entry(struct s9x_span body, unsigned long *offset, struct s9x_span *key,
                  struct s9x_span *value)
{
    struct line l;
    unsigned long off = *offset;
    while (next_line(body.p, body.n, &off, &l)) {
        if (entry(body.p, &l, key, value)) {
            *value = s9x_trim(value->p, value->n);
            *offset = off;
            return 1;
        }
    }
    *offset = off;
    return 0;
}

/* ---- WININIT.INI [rename] (record 0033 section 6.2) ----

   Windows runs it at the next start and other installers queue work in
   it, so it is never cut short, and while Setup's own lines stand for
   files partly replaced it must not be missing either. Text that fits
   one sector of the disk is written over the old in place (or into a new,
   empty file): blank lines first make the file long enough, then one
   sector changes it from the old lines to the new. Longer text is written whole to WININIT.~R1 and
   read back; that copy becomes WININIT.INI, or with a WININIT.INI there
   first WININIT.~RD, whose name says it is whole, then the old file goes
   and the copy takes the name. A stop leaves the old text or the new
   one, or for one step of a longer text only the whole WININIT.~RD, which
   wininit_load reads in its place. */
static int wininit_name(const char *windir, const char *ext, char *out)
{
    unsigned long n;
    if (!s9x_join(out, S9X_PATH, windir, "WININIT.INI")) return 0;
    n = s9x_len(out);
    s9x_mcopy(out + n - 3, ext, 4);
    return 1;
}

static int gone_file(const struct s9x_sys *sys, const char *path)
{
    int rc = sys->file_delete(sys->ctx, path);
    return rc == S9X_OK || rc == S9X_ABSENT;
}

/* A line of [rename] with its two sides trimmed. */
static int rename_line(const char *text, const struct line *ln, struct s9x_span *dst,
                       struct s9x_span *src)
{
    if (!entry(text, ln, dst, src)) return 0;
    *src = s9x_trim(src->p, src->n);
    return dst->n != 0;
}

/* NAME.EXT=NAME.~XX, a replacement Setup staged (s9xfile.c). */
static int staged_line(struct s9x_span dst, struct s9x_span src)
{
    unsigned long i, dot = dst.n;
    for (i = 0; i < dst.n; i++) {
        if (dst.p[i] == '.') dot = i;
        else if (dst.p[i] == '\\') dot = dst.n;
    }
    return src.n == dot + 4 && src.p[dot] == '.' && src.p[dot + 1] == '~' &&
           s9x_ieqn(dst.p, src.p, dot);
}

/* The text left by a stop between the two steps above, for the other
   programs' work in it. Windows may have run the older file since, so
   only a rename whose staged file is still there is queued again, and no
   deletion: the name may be in use anew. Setup's own lines are not taken
   up: it writes a live file only with its line in WININIT.INI, so none
   was being written, and a rerun stages again. */
static int wininit_recovered(const struct s9x_sys *sys, struct s9x_buf *b)
{
    unsigned long off = 0;
    struct line ln;
    struct s9x_span name, k, v;
    int in = 0;

    while (next_line(b->data, b->len, &off, &ln)) {
        char src[S9X_PATH];
        unsigned long sz;
        int keep = 0;
        if (heading(b->data, &ln, &name)) {
            in = s9x_span_is(name, "rename");
            continue;
        }
        if (!in || !rename_line(b->data, &ln, &k, &v)) continue;
        if (!s9x_span_is(k, "NUL") && v.n && v.n < sizeof(src) && !staged_line(k, v)) {
            s9x_mcopy(src, v.p, v.n);
            src[v.n] = 0;
            keep = sys->file_size(sys->ctx, src, &sz) == S9X_OK;
        }
        if (keep) continue;
        off = ln.start;
        if (!splice(b, ln.start, ln.next, "", 0, "", 0)) return 0;
    }
    return 1;
}

/* *recovered: the text is such a copy, so any save writes it out. */
static int wininit_load(const struct s9x_sys *sys, const char *windir, struct s9x_buf *b,
                        int *recovered)
{
    char path[S9X_PATH], *text = 0;
    unsigned long len = 0;
    int rc;

    *recovered = 0;
    s9x_buf_init(b, sys);
    if (!wininit_name(windir, "INI", path)) return S9X_FAIL;
    rc = s9x_read(sys, path, &text, &len);
    if (rc == S9X_ABSENT || (rc == S9X_OK && !len)) { /* deleted, or back empty after a power cut */
        s9x_free(sys, text);
        text = 0;
        if (!wininit_name(windir, "~RD", path)) return S9X_FAIL;
        rc = s9x_read(sys, path, &text, &len);
        *recovered = rc == S9X_OK;
    }
    if (rc != S9X_OK && rc != S9X_ABSENT) return S9X_FAIL;
    s9x_buf_add(b, text ? text : "", len);
    s9x_free(sys, text);
    if (b->failed || (*recovered && !wininit_recovered(sys, b))) {
        s9x_buf_free(b);
        return S9X_FAIL;
    }
    return S9X_OK;
}

/* Nothing but blanks and line ends. */
static int blank(const char *p, unsigned long n)
{
    while (n && (p[n - 1] == ' ' || p[n - 1] == '\t' || p[n - 1] == '\r' || p[n - 1] == '\n')) n--;
    return n == 0;
}

/* The text over a WININIT.INI of old bytes, both within one sector. */
static int publish_sector(const struct s9x_sys *sys, const char *path, const char *data,
                          unsigned long len, unsigned long old)
{
    char sector[S9X_SECTOR], *live = 0;
    unsigned long n, i, size = len > old ? len : old;
    int rc;

    if (len > old) {
        if (s9x_read(sys, path, &live, &n) != S9X_OK) return S9X_FAIL;
        for (i = 0; i < size; i++) sector[i] = i < n ? live[i] : (char)((size - i) % 2 ? '\n' : '\r');
        s9x_free(sys, live);
        if (n != old || sys->file_patch(sys->ctx, path, sector, size) != S9X_OK) return S9X_FAIL;
    }
    for (i = 0; i < size; i++) sector[i] = i < len ? data[i] : (char)((size - i) % 2 ? '\n' : '\r');
    if (sys->file_patch(sys->ctx, path, sector, size) != S9X_OK) return S9X_FAIL;
    if (s9x_read(sys, path, &live, &n) != S9X_OK) return S9X_FAIL;
    rc = n == size && s9x_meq(live, sector, size) ? S9X_OK : S9X_FAIL;
    s9x_free(sys, live);
    return rc;
}

/* 1 when the file at path queues a replacement Setup staged. */
static int own_lines(const struct s9x_sys *sys, const char *path)
{
    char *text;
    unsigned long len, off = 0;
    struct line ln;
    struct s9x_span name, k, v;
    int in = 0, own = 0, rc = s9x_read(sys, path, &text, &len);

    if (rc != S9X_OK) return rc != S9X_ABSENT;
    while (!own && next_line(text, len, &off, &ln)) {
        if (heading(text, &ln, &name)) in = s9x_span_is(name, "rename");
        else own = in && rename_line(text, &ln, &k, &v) && staged_line(k, v);
    }
    s9x_free(sys, text);
    return own;
}

/* data as WININIT.INI; text with nothing in it removes the file. */
int s9x_wininit_publish(const struct s9x_sys *sys, const char *windir, const char *data,
                        unsigned long len)
{
    char path[S9X_PATH], part[S9X_PATH], whole[S9X_PATH], *back = 0;
    unsigned long n = 0, sz;
    int rc, same;

    if (!wininit_name(windir, "INI", path) || !wininit_name(windir, "~R1", part) ||
        !wininit_name(windir, "~RD", whole))
        return S9X_FAIL;
    if (blank(data ? data : "", data ? len : 0)) {
        /* Its lines go first, in place: a file just deleted can be back
           after a power cut, and Windows would rename staged copies that
           are gone over the live files. */
        if (sys->file_size(sys->ctx, path, &sz) == S9X_OK && sz && sz <= S9X_SECTOR &&
            publish_sector(sys, path, "", 0, sz) != S9X_OK)
            return S9X_FAIL;
        return gone_file(sys, whole) && gone_file(sys, path) ? S9X_OK : S9X_FAIL;
    }
    /* Back empty after a power cut, beside the whole copy that was to take
       its name: gone, so that copy stays until the text is in place. */
    if (sys->file_size(sys->ctx, path, &sz) == S9X_OK && !sz &&
        sys->file_size(sys->ctx, whole, &sz) == S9X_OK && !gone_file(sys, path))
        return S9X_FAIL;
    /* Blank lines at the end only made room (publish_sector). */
    while (len > 2 && blank(data + len - 2, 2) && data[len - 3] == '\n') len -= 2;
    if (sys->file_size(sys->ctx, path, &sz) == S9X_OK && sz <= S9X_SECTOR && len <= S9X_SECTOR)
        return publish_sector(sys, path, data, len, sz) == S9X_OK && gone_file(sys, whole) ? S9X_OK
                                                                                         : S9X_FAIL;
    /* None yet: made empty, then written by one write of one sector, so no
       line of Setup's waits on a rename for its name (a copy left whole by
       a stopped save must stay the one that is read, so not with one). */
    if (len <= S9X_SECTOR && sys->file_size(sys->ctx, path, &sz) == S9X_ABSENT &&
        sys->file_size(sys->ctx, whole, &sz) == S9X_ABSENT) {
        if (sys->file_create_new(sys->ctx, path) == S9X_OK &&
            publish_sector(sys, path, data, len, 0) == S9X_OK)
            return S9X_OK;
        gone_file(sys, path);
        return S9X_FAIL;
    }
    /* Longer than a sector: never while a file stands half replaced. */
    if (own_lines(sys, path)) return S9X_FAIL;
    if (sys->file_write(sys->ctx, part, data, len) != S9X_OK) {
        gone_file(sys, part);
        return S9X_FAIL;
    }
    rc = s9x_read(sys, part, &back, &n);
    same = rc == S9X_OK && n == len && s9x_meq(back, data, len);
    s9x_free(sys, back);
    if (!same) {
        gone_file(sys, part);
        return S9X_FAIL;
    }
    if (sys->file_size(sys->ctx, path, &sz) == S9X_OK) {
        if (!gone_file(sys, whole) || sys->file_rename(sys->ctx, part, whole) != S9X_OK) {
            gone_file(sys, part);
            return S9X_FAIL;
        }
        if (!gone_file(sys, path)) {
            gone_file(sys, whole);
            return S9X_FAIL;
        }
        return sys->file_rename(sys->ctx, whole, path) == S9X_OK ? S9X_OK : S9X_FAIL;
    }
    if (sys->file_rename(sys->ctx, part, path) != S9X_OK) return S9X_FAIL;
    /* An interrupted save's copy: its lines are in this text. */
    return gone_file(sys, whole) ? S9X_OK : S9X_FAIL;
}

/* Line of [rename]: dst=src, a NULL side matching any. */
static int is_line(const char *text, const struct line *ln, const char *dst, const char *src)
{
    struct s9x_span k, v;
    return rename_line(text, ln, &k, &v) && (!dst || s9x_span_is(k, dst)) &&
           (!src || s9x_span_is(v, src));
}

static int wininit_find(const struct s9x_buf *b, const char *dst, const char *src, struct line *at)
{
    unsigned long off = 0;
    struct s9x_span name;
    int in = 0;
    while (next_line(b->data ? b->data : "", b->len, &off, at)) {
        if (heading(b->data, at, &name)) in = s9x_span_is(name, "rename");
        else if (in && is_line(b->data, at, dst, src)) return 1;
    }
    return 0;
}

/* One save that takes nd lines out and then adds na: a stop leaves
   [rename] as it was or with all of it done. A NULL src takes out every
   line of that dst, a NULL dst every line of that src; a [rename] left
   empty goes. WININIT.INI keeps its lines in order and allows repeated
   keys (NUL=a, NUL=b): a line is added at the end, not set, once only. */
int s9x_wininit_edit(const struct s9x_sys *sys, const char *windir, const char *const *ddst,
                     const char *const *dsrc, unsigned nd, const char *const *adst,
                     const char *const *asrc, unsigned na)
{
    struct s9x_buf b;
    struct line ln;
    unsigned i;
    int ok = 1, changed, rc;

    if (wininit_load(sys, windir, &b, &changed) != S9X_OK) return S9X_FAIL;
    for (i = 0; ok && i < nd; i++)
        while (ok && wininit_find(&b, ddst[i], dsrc[i], &ln)) {
            ok = splice(&b, ln.start, ln.next, "", 0, "", 0);
            changed = 1;
        }
    for (i = 0; ok && i < na; i++) {
        struct s9x_buf l;
        struct where w;
        if (wininit_find(&b, adst[i], asrc[i], &ln)) continue;
        s9x_buf_init(&l, sys);
        s9x_buf_str(&l, adst[i]);
        s9x_buf_add(&l, "=", 1);
        s9x_buf_str(&l, asrc[i]);
        ok = !l.failed && ensure_text(&b);
        if (ok) {
            locate(b.data, b.len, "rename", 0, &w);
            ok = w.section ? add_line_at(&b, w.insert, l.data, l.len, "", 0)
                           : add_line_at(&b, b.len, "[rename]\r\n", 10, l.data, l.len);
        }
        s9x_buf_free(&l);
        changed = 1;
    }
    if (ok && changed && b.data && s9x_ini_empty(b.data, "rename")) ok = s9x_ini_drop_section(&b, "rename");
    rc = !ok ? S9X_FAIL : changed ? s9x_wininit_publish(sys, windir, b.data, b.len) : S9X_OK;
    s9x_buf_free(&b);
    return rc;
}

int s9x_wininit_add(const struct s9x_sys *sys, const char *windir, const char *dst,
                    const char *src)
{
    return s9x_wininit_edit(sys, windir, 0, 0, 0, &dst, &src, 1);
}

int s9x_wininit_drop(const struct s9x_sys *sys, const char *windir, const char *dst,
                     const char *src)
{
    return s9x_wininit_edit(sys, windir, &dst, &src, 1, 0, 0, 0);
}

/* The next [rename] line from *offset on: 1 with dst and src, 0 at the
   end, -1 when the file cannot be read. */
int s9x_wininit_next(const struct s9x_sys *sys, const char *windir, unsigned long *offset,
                     char *dst, char *src, unsigned size)
{
    struct s9x_buf b;
    struct line ln;
    struct s9x_span name, k, v;
    unsigned long off = 0;
    int in = 0, rc = 0, recovered;

    if (wininit_load(sys, windir, &b, &recovered) != S9X_OK) return -1;
    while (next_line(b.data ? b.data : "", b.len, &off, &ln)) {
        if (heading(b.data, &ln, &name)) {
            in = s9x_span_is(name, "rename");
            continue;
        }
        if (!in || ln.start < *offset || !rename_line(b.data, &ln, &k, &v)) continue;
        if (k.n >= size || v.n >= size) continue; /* no path of Setup's */
        s9x_mcopy(dst, k.p, k.n);
        dst[k.n] = 0;
        s9x_mcopy(src, v.p, v.n);
        src[v.n] = 0;
        *offset = ln.next;
        rc = 1;
        break;
    }
    s9x_buf_free(&b);
    return rc;
}

/* 1 when the section exists and holds no line but blanks. */
int s9x_ini_empty(const char *text, const char *section)
{
    unsigned long off = 0;
    struct s9x_span name, body;
    while (s9x_ini_section(text, &off, &name, &body)) {
        unsigned long i;
        if (!s9x_span_is(name, section)) continue;
        for (i = 0; i < body.n; i++)
            if (body.p[i] != ' ' && body.p[i] != '\t' && body.p[i] != '\r' && body.p[i] != '\n')
                return 0;
        return 1;
    }
    return 0;
}
