/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The fake system of t_s9x.c (see t_s9xfak.h). The helper writes the
   registry the way SETUPX's device installer does for these INFs: the
   driver key from the INF's HKR lines, a fresh class key when the Enum
   Driver is missing, the INF copied into INF\OTHER from another folder. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "t_s9xfak.h"
#include "../s9xeng.h"

static struct fake *the;
static struct fval *find_val(struct fkey *, const char *);
static void set_val(struct fkey *, const char *, unsigned long, const void *, unsigned long);
static int stopped_here; /* the last down() call was the crash point */

/* 1 when a change must not happen: after the scripted crash point, or
   while a helper job is outstanding (the Win32 table's freeze). */
static int down(struct fake *f)
{
    stopped_here = 0;
    if (f->outstanding) {
        f->frozen++;
        return 1;
    }
    if (!f->crash_after) return 0;
    if (f->crashed) return 1;
    if (++f->changes >= f->crash_after) {
        f->crashed = 1;
        stopped_here = 1;
        return 1;
    }
    return 0;
}

static int ieq(const char *a, const char *b)
{
    while (*a && *b) {
        char x = (char)tolower((unsigned char)*a), y = (char)tolower((unsigned char)*b);
        if (x == '/') x = '\\';
        if (y == '/') y = '\\';
        if (x != y) return 0;
        a++;
        b++;
    }
    return !*a && !*b;
}

/* ---- registry ---- */

static struct fkey *child(struct fkey *k, const char *name, unsigned long n, int create)
{
    struct fkey *c, **tail;
    for (tail = &k->child; *tail; tail = &(*tail)->next) {
        c = *tail;
        if (strlen(c->name) == n && !_strnicmp(c->name, name, n)) return c;
    }
    if (!create) return 0;
    c = calloc(1, sizeof(*c));
    memcpy(c->name, name, n < 127 ? n : 127);
    *tail = c;
    return c;
}

static struct fkey *walk(struct fkey *root, const char *key, int create)
{
    struct fkey *k = root;
    while (key && *key && k) {
        const char *e = strchr(key, '\\');
        unsigned long n = e ? (unsigned long)(e - key) : (unsigned long)strlen(key);
        k = child(k, key, n, create);
        key = e ? e + 1 : key + n;
    }
    return k;
}

static void free_key(struct fkey *k)
{
    struct fkey *c = k->child;
    struct fval *v = k->vals;
    while (c) {
        struct fkey *n = c->next;
        free_key(c);
        free(c);
        c = n;
    }
    while (v) {
        struct fval *n = v->next;
        free(v->data);
        free(v);
        v = n;
    }
    k->child = 0;
    k->vals = 0;
}

int fake_lazy;

int fake_undead;

/* The files this run deleted, the last one at the end. */
static struct { char path[260]; unsigned char *data; unsigned long len, ms, ls; int has_ver; } dead[256];
static unsigned dead_n;

static void bury(const struct ffile *x)
{
    if (dead_n == 256) return;
    strcpy(dead[dead_n].path, x->path);
    dead[dead_n].len = x->len;
    dead[dead_n].has_ver = x->has_ver;
    dead[dead_n].ms = x->ms;
    dead[dead_n].ls = x->ls;
    dead[dead_n].data = malloc(x->len ? x->len : 1);
    memcpy(dead[dead_n++].data, x->data, x->len);
}

/* After a cut each may be back: empty, as file_delete empties it first;
   with back 1 the last one, whose emptying may not have ended, as it was,
   unless the disk was written since. */
static unsigned dead_written;

static void rise(struct fake *f, int back)
{
    unsigned i;
    for (i = 0; i < dead_n; i++) {
        if (back && !fake_find(f, dead[i].path)) {
            int all = i + 1 == dead_n && i >= dead_written && back == 1;
            fake_file(f, dead[i].path, dead[i].data, all ? dead[i].len : 0);
            if (all && dead[i].has_ver) fake_version(f, dead[i].path, dead[i].ms, dead[i].ls);
        }
        free(dead[i].data);
    }
    dead_n = dead_written = 0;
}

static void copy_key(struct fkey *to, const struct fkey *from)
{
    const struct fval *v;
    const struct fkey *c;
    for (v = from->vals; v; v = v->next) set_val(to, v->name, v->type, v->data, v->size);
    for (c = from->child; c; c = c->next)
        copy_key(child(to, c->name, (unsigned long)strlen(c->name), 1), c);
}

void fake_reg_written(struct fake *f)
{
    free_key(&f->disk);
    copy_key(&f->disk, &f->hklm);
}

static int f_reg_flush(void *ctx)
{
    struct fake *f = ctx;
    if (f->fail_flush || down(f)) return S9X_FAIL;
    if (f->vcache) f->reg_cached = 1;
    else if (fake_lazy) fake_reg_written(f);
    return S9X_OK;
}

static int f_disk_flush(void *ctx)
{
    struct fake *f = ctx;
    if (f->fail_disk_flush || down(f)) return S9X_FAIL;
    f->disk_flushes++;
    dead_written = dead_n;
    if (f->reg_cached && fake_lazy) fake_reg_written(f);
    f->reg_cached = 0;
    return S9X_OK;
}

static struct fkey *root_of(struct fake *f, enum s9x_root r)
{
    return r == S9X_HKDD ? &f->hkdd : &f->hklm;
}

static struct fval *find_val(struct fkey *k, const char *name)
{
    struct fval *v;
    if (!name) name = "";
    for (v = k->vals; v; v = v->next)
        if (ieq(v->name, name)) return v;
    return 0;
}

static void set_val(struct fkey *k, const char *name, unsigned long type, const void *data,
                    unsigned long size)
{
    struct fval *v = find_val(k, name), **tail;
    if (!name) name = "";
    if (!v) {
        v = calloc(1, sizeof(*v));
        strncpy(v->name, name, 127);
        for (tail = &k->vals; *tail; tail = &(*tail)->next) {}
        *tail = v;
    }
    free(v->data);
    v->data = malloc(size ? size : 1);
    memcpy(v->data, data, size);
    v->size = size;
    v->type = type;
}

static int f_subkey(void *ctx, enum s9x_root root, const char *key, unsigned long index,
                    char *name, unsigned size)
{
    struct fkey *k = walk(root_of(ctx, root), key, 0), *c;
    if (((struct fake *)ctx)->fail_subkey[0] && ieq(((struct fake *)ctx)->fail_subkey, key))
        return S9X_FAIL;
    if (!k) return S9X_ABSENT;
    for (c = k->child; c && index; c = c->next) index--;
    if (!c) return S9X_ABSENT;
    if (strlen(c->name) + 1 > size) return S9X_SMALL;
    strcpy(name, c->name);
    return S9X_OK;
}

static int f_value_at(void *ctx, enum s9x_root root, const char *key, unsigned long index,
                      char *name, unsigned name_size, unsigned long *type, unsigned char *data,
                      unsigned long *size)
{
    struct fkey *k = walk(root_of(ctx, root), key, 0);
    struct fval *v;
    if (!k) return S9X_ABSENT;
    for (v = k->vals; v && index; v = v->next) index--;
    if (!v) return S9X_ABSENT;
    if (strlen(v->name) + 1 > name_size) return S9X_SMALL;
    strcpy(name, v->name);
    *type = v->type;
    if (*size < v->size) {
        *size = v->size;
        return S9X_SMALL;
    }
    memcpy(data, v->data, v->size);
    *size = v->size;
    return S9X_OK;
}

static int f_get(void *ctx, enum s9x_root root, const char *key, const char *value,
                 unsigned long *type, unsigned char *data, unsigned long *size)
{
    struct fkey *k = walk(root_of(ctx, root), key, 0);
    struct fval *v = k ? find_val(k, value) : 0;
    if (!v) return S9X_ABSENT;
    if (((struct fake *)ctx)->fail_get[0] && ieq(((struct fake *)ctx)->fail_get, value)) return S9X_FAIL;
    *type = v->type;
    if (*size < v->size) {
        *size = v->size;
        return S9X_SMALL;
    }
    memcpy(data, v->data, v->size);
    *size = v->size;
    return S9X_OK;
}

static int f_set(void *ctx, const char *key, const char *value, unsigned long type,
                 const unsigned char *data, unsigned long size)
{
    struct fkey *k;
    struct fake *f = ctx;
    if (down(ctx) || (f->fail_set && !--f->fail_set)) return S9X_FAIL;
    if (value && f->fail_once[0] && ieq(f->fail_once, value)) {
        if (!--f->fail_once_times) f->fail_once[0] = 0;
        return S9X_FAIL;
    }
    k = walk(&((struct fake *)ctx)->hklm, key, 1);
    set_val(k, value, type, data, size);
    return S9X_OK;
}

static int f_delete_value(void *ctx, const char *key, const char *value)
{
    struct fkey *k;
    struct fval **p;
    if (down(ctx)) return S9X_FAIL;
    if (value && ((struct fake *)ctx)->fail_del[0] && ieq(((struct fake *)ctx)->fail_del, value)) return S9X_FAIL;
    if (((struct fake *)ctx)->guard_del[0] && ieq(((struct fake *)ctx)->guard_del, key)) {
        struct fake *f = ctx;
        struct fkey *g = walk(&f->disk, f->guard_key, 0);
        if (!g || !find_val(g, f->guard_name)) f->unguarded++;
    }
    k = walk(&((struct fake *)ctx)->hklm, key, 0);
    if (!k) return S9X_ABSENT;
    for (p = &k->vals; *p; p = &(*p)->next) {
        if (ieq((*p)->name, value ? value : "")) {
            struct fval *v = *p;
            *p = v->next;
            free(v->data);
            free(v);
            return S9X_OK;
        }
    }
    return S9X_ABSENT;
}

void fake_reg_delete_value(struct fake *f, const char *key, const char *value)
{
    f_delete_value(f, key, value);
}

static int delete_tree(struct fkey *root, const char *key)
{
    const char *b = strrchr(key, '\\');
    struct fkey *parent, **p;
    char pk[512];
    if (b) {
        memcpy(pk, key, (size_t)(b - key));
        pk[b - key] = 0;
        parent = walk(root, pk, 0);
        b++;
    } else {
        parent = root;
        b = key;
    }
    if (!parent) return S9X_ABSENT;
    for (p = &parent->child; *p; p = &(*p)->next) {
        if (ieq((*p)->name, b)) {
            struct fkey *k = *p;
            *p = k->next;
            free_key(k);
            free(k);
            return S9X_OK;
        }
    }
    return S9X_ABSENT;
}

static int f_delete_tree(void *ctx, const char *key)
{
    if (down(ctx)) return S9X_FAIL;
    return delete_tree(&((struct fake *)ctx)->hklm, key);
}

static int f_create_key(void *ctx, const char *key)
{
    if (down(ctx)) return S9X_FAIL;
    walk(&((struct fake *)ctx)->hklm, key, 1);
    return S9X_OK;
}

/* ---- files ---- */

struct ffile *fake_find(struct fake *f, const char *path)
{
    unsigned i;
    for (i = 0; i < FMAX_FILES; i++)
        if (f->files[i].used && ieq(f->files[i].path, path)) return &f->files[i];
    return 0;
}

static struct ffile *new_file(struct fake *f, const char *path)
{
    unsigned i;
    struct ffile *x = fake_find(f, path);
    if (x) return x;
    for (i = 0; i < FMAX_FILES; i++)
        if (!f->files[i].used) {
            x = &f->files[i];
            memset(x, 0, sizeof(*x));
            x->used = 1;
            strncpy(x->path, path, 259);
            return x;
        }
    fprintf(stderr, "fake: out of files\n");
    exit(3);
}

void fake_file(struct fake *f, const char *path, const void *data, unsigned long len)
{
    struct ffile *x = new_file(f, path);
    free(x->data);
    x->data = malloc(len ? len : 1);
    memcpy(x->data, data, len);
    x->len = len;
}

void fake_text(struct fake *f, const char *path, const char *text)
{
    fake_file(f, path, text, (unsigned long)strlen(text));
}

void fake_version(struct fake *f, const char *path, unsigned long ms, unsigned long ls)
{
    struct ffile *x = fake_find(f, path);
    if (!x) return;
    x->has_ver = 1;
    x->ms = ms;
    x->ls = ls;
}

void fake_delete(struct fake *f, const char *path)
{
    struct ffile *x = fake_find(f, path);
    if (!x) return;
    free(x->data);
    memset(x, 0, sizeof(*x));
}

static int f_size(void *ctx, const char *path, unsigned long *size)
{
    struct ffile *x = fake_find(ctx, path);
    if (((struct fake *)ctx)->fail_size[0] && ieq(((struct fake *)ctx)->fail_size, path)) return S9X_FAIL;
    if (!x) return S9X_ABSENT;
    *size = x->len;
    return S9X_OK;
}

static int f_read(void *ctx, const char *path, unsigned char *buf, unsigned long cap,
                  unsigned long *len)
{
    struct ffile *x = fake_find(ctx, path);
    if (!x) return S9X_ABSENT;
    *len = x->len;
    if (x->len > cap) return S9X_SMALL;
    memcpy(buf, x->data, x->len);
    return S9X_OK;
}

static int f_write(void *ctx, const char *path, const void *data, unsigned long len)
{
    struct fake *f = ctx;
    struct ffile *x = fake_find(ctx, path);
    if (f->fail_write[0] && ieq(f->fail_write, path)) {
        if (!f->fail_write_skip) return S9X_FAIL;
        if (!--f->fail_write_skip) {
            f->fail_write[0] = 0;
            return S9X_FAIL;
        }
    }
    if (down(ctx)) {
        /* The stopping write leaves part of its bytes. */
        if (f->tear_dir[0] && stopped_here && !_strnicmp(path, f->tear_dir, strlen(f->tear_dir)) &&
            !(x && x->inuse))
            fake_file(ctx, path, data, len / 2);
        return S9X_FAIL;
    }
    if (x && x->inuse) return S9X_INUSE;
    fake_file(ctx, path, data, len);
    x = fake_find(ctx, path);
    if (f->on_write[0]) {
        const char *d = data;
        size_t n = strlen(f->on_write);
        unsigned long i;
        for (i = 0; i + n <= len; i++)
            if (!memcmp(d + i, f->on_write, n)) {
                f->on_write[0] = 0;
                fake_reg_str(f, f->on_job_key, f->on_job_name, f->on_job_value);
                f->on_job_key[0] = 0;
                break;
            }
    }
    x->has_ver = 0;
    return S9X_OK;
}

/* What a stop leaves of a file being replaced: half of the new bytes. */
static void torn(struct fake *f, const char *path, const void *data, unsigned long len)
{
    struct ffile *x = fake_find(f, path);
    if (f->tear_dir[0] && stopped_here && !_strnicmp(path, f->tear_dir, strlen(f->tear_dir)) &&
        !(x && x->inuse))
        fake_file(f, path, data, len / 2);
}

static int f_copy(void *ctx, const char *src, const char *dst)
{
    struct fake *f = ctx;
    struct ffile *s = fake_find(f, src), *d = fake_find(f, dst);
    unsigned char *copy;
    unsigned long len;
    int has_ver;
    unsigned long ms, ls;
    if (!s) return S9X_ABSENT;
    if (down(f)) {
        unsigned char *part = malloc(s->len ? s->len : 1);
        memcpy(part, s->data, s->len);
        torn(f, dst, part, s->len);
        free(part);
        return S9X_FAIL;
    }
    if (f->fail_copy[0] && ieq(f->fail_copy, dst)) {
        /* A disk that fails part way leaves part of the file. */
        if (f->fail_copy_torn) fake_file(f, dst, "half", 4);
        return S9X_FAIL;
    }
    if (d && d->inuse) return S9X_INUSE;
    if (f->unplug_src[0] && ieq(f->unplug_src, src)) {
        f->unplug_src[0] = 0;
        fake_unplug(f, f->unplug_dev);
    }
    copy = malloc(s->len ? s->len : 1);
    memcpy(copy, s->data, s->len);
    len = s->len;
    has_ver = s->has_ver;
    ms = s->ms;
    ls = s->ls;
    fake_file(f, dst, copy, len);
    free(copy);
    d = fake_find(f, dst);
    d->has_ver = has_ver;
    d->ms = ms;
    d->ls = ls;
    return S9X_OK;
}

static int f_patch(void *ctx, const char *path, const void *data, unsigned long len)
{
    struct fake *f = ctx;
    struct ffile *x = fake_find(f, path);
    unsigned char *b;
    unsigned long n;
    if (!x) return S9X_ABSENT;
    if (x->inuse) return S9X_INUSE;
    n = x->len > len ? x->len : len;
    b = malloc(n ? n : 1);
    memcpy(b, x->data, x->len);
    memcpy(b + 0, data, len);
    if (down(f)) {
        /* One sector is written or not; past it a stop may come between.
           A longer file gets its new length after its bytes. */
        if (stopped_here && f->tear_dir[0]) {
            if (len > S9X_SECTOR) memcpy(b + len / 2, x->data, x->len > len / 2 ? x->len - len / 2 : 0);
            if (f->crash_after & 1 || len > S9X_SECTOR) {
                n = x->len;
                memcpy(x->data, b, n);
            }
        }
        free(b);
        return S9X_FAIL;
    }
    free(x->data);
    x->data = b;
    x->len = n;
    return S9X_OK;
}

static int f_rename(void *ctx, const char *src, const char *dst)
{
    struct fake *f = ctx;
    struct ffile *s = fake_find(f, src), *d = fake_find(f, dst);
    if (!s) return S9X_ABSENT;
    /* MoveFileA on Windows 95: never over an existing file. */
    if (d) return S9X_EXISTS;
    if (f->fail_rename[0] && ieq(f->fail_rename, dst)) return S9X_FAIL;
    if (down(f)) return S9X_FAIL;
    strncpy(s->path, dst, 259);
    return S9X_OK;
}

static int f_delete(void *ctx, const char *path)
{
    struct ffile *x = fake_find(ctx, path);
    if (!x) return S9X_ABSENT;
    if (down(ctx)) return S9X_FAIL;
    if (x->inuse) return S9X_INUSE;
    if (fake_undead) bury(x);
    fake_delete(ctx, path);
    return S9X_OK;
}

static int f_create_new(void *ctx, const char *path)
{
    if (fake_find(ctx, path)) return S9X_EXISTS;
    if (down(ctx)) return S9X_FAIL;
    fake_file(ctx, path, "", 0);
    return S9X_OK;
}

static int f_version(void *ctx, const char *path, unsigned long *ms, unsigned long *ls)
{
    struct ffile *x = fake_find(ctx, path);
    if (!x || !x->has_ver) return S9X_ABSENT;
    *ms = x->ms;
    *ls = x->ls;
    return S9X_OK;
}

static int same_dir(const char *a, const char *b);

static int f_make_dir(void *ctx, const char *path)
{
    struct fake *f = ctx;
    unsigned i;
    for (i = 0; i < f->ndirs; i++)
        if (ieq(f->dirs[i], path) || (f->dirs[i][0] && same_dir(f->dirs[i], path))) return S9X_OK;
    if (down(f)) return S9X_FAIL;
    if (f->ndirs < 64) strncpy(f->dirs[f->ndirs++], path, 259);
    return S9X_OK;
}

static int in_dir(const char *path, const char *dir)
{
    size_t n = strlen(dir);
    return strlen(path) > n + 1 && !_strnicmp(path, dir, n) && path[n] == '\\' &&
           !strchr(path + n + 1, '\\');
}

static int f_dir_entry(void *ctx, const char *dir, unsigned long index, char *name, unsigned size)
{
    struct fake *f = ctx;
    unsigned i;
    if (f->dir_fails) {
        f->dir_fails = 0;
        return S9X_FAIL;
    }
    for (i = 0; i < FMAX_FILES; i++) {
        if (!f->files[i].used || !in_dir(f->files[i].path, dir)) continue;
        if (index--) continue;
        if (strlen(f->files[i].path + strlen(dir) + 1) + 1 > size) return S9X_SMALL;
        strcpy(name, f->files[i].path + strlen(dir) + 1);
        return S9X_OK;
    }
    return S9X_ABSENT;
}

static int f_remove_dir(void *ctx, const char *path)
{
    struct fake *f = ctx;
    unsigned i;
    size_t n = strlen(path);
    if (down(f)) return S9X_FAIL;
    for (i = 0; i < FMAX_FILES; i++)
        if (f->files[i].used && strlen(f->files[i].path) > n &&
            !_strnicmp(f->files[i].path, path, n) && f->files[i].path[n] == '\\')
            return S9X_FAIL;
    for (i = 0; i < f->ndirs; i++)
        if (ieq(f->dirs[i], path) || (f->dirs[i][0] && same_dir(f->dirs[i], path))) {
            f->dirs[i][0] = 0;
            return S9X_OK;
        }
    return S9X_ABSENT;
}

int fake_dir_listed(struct fake *f, const char *path)
{
    unsigned i;
    for (i = 0; i < f->ndirs; i++)
        if (ieq(f->dirs[i], path) || (f->dirs[i][0] && same_dir(f->dirs[i], path))) return 1;
    return 0;
}

/* ---- the Start menu and the driver ---- */

#define FAKE_PROGRAMS "C:\\WINDOWS\\Start Menu\\Programs"

static int f_programs_dir(void *ctx, char *out, unsigned size)
{
    struct fake *f = ctx;
    if (f->no_programs) return S9X_ABSENT;
    if (strlen(FAKE_PROGRAMS) + 1 > size) return S9X_SMALL;
    strcpy(out, f->programs ? f->programs : FAKE_PROGRAMS);
    return S9X_OK;
}

static int f_startup_dir(void *ctx, char *out, unsigned size)
{
    struct fake *f = ctx;
    if (f->no_programs) return S9X_ABSENT;
    if (strlen(FAKE_PROGRAMS "\\StartUp") + 1 > size) return S9X_SMALL;
    strcpy(out, FAKE_PROGRAMS "\\StartUp");
    return S9X_OK;
}

/* A shell link needs its folder (IPersistFile::Save does not make it). */
static int f_shortcut(void *ctx, const char *link, const char *target, const char *args,
                      const char *workdir, const char *desc)
{
    struct fake *f = ctx;
    char dir[260], text[1200];
    const char *b = strrchr(link, '\\');
    if (down(f)) return S9X_FAIL;
    if (f->fail_link || !b || (size_t)(b - link) >= sizeof(dir)) return S9X_FAIL;
    memcpy(dir, link, (size_t)(b - link));
    dir[b - link] = 0;
    if (!fake_dir_listed(f, dir)) return S9X_FAIL;
    sprintf(text, "LNK %s|%s|%s|%s", target, args, workdir, desc);
    fake_text(f, link, text);
    if (f->link_bytes) {
        struct ffile *x;
        char *fill = malloc(f->link_len + 1);
        memset(fill, 'x', f->link_len);
        fill[f->link_len] = 0;
        fake_text(f, link, fill);
        free(fill);
        x = fake_find(f, link);
        memcpy(x->data, f->link_bytes, f->link_len);
    }
    return S9X_OK;
}

static int f_driver_devices(void *ctx, unsigned char *buf, unsigned long cap, unsigned long *len)
{
    struct fake *f = ctx;
    f->driver_asks++;
    if (f->driver_dead) return S9X_ABSENT;
    if (f->evidence_empty || f->waited_ms < f->driver_late * 1000UL) {
        *len = 0;
        return S9X_OK;
    }
    if (!f->evidence_len) {
        /* RDCH_EV_BYTES, _VERSION, _FUNCTION, _PROTOCOL, _STATE */
        if (cap < 256) return S9X_SMALL;
        memset(buf, 0, 256);
        buf[1] = 1;
        buf[4] = buf[12] = buf[16] = buf[20] = 1;
        *len = 256;
        return S9X_OK;
    }
    if (f->evidence_len > cap) return S9X_SMALL;
    memcpy(buf, f->evidence, f->evidence_len);
    *len = f->evidence_len;
    return S9X_OK;
}

static int f_start_mark(void *ctx, int set)
{
    struct fake *f = ctx;
    if (set && !f->no_mark && !f->crashed) f->mark = 1;
    return f->mark;
}

static void f_wait_ms(void *ctx, unsigned long ms)
{
    ((struct fake *)ctx)->waited_ms += ms;
}

static int f_stop_status(void *ctx)
{
    ((struct fake *)ctx)->stops++;
    return 1;
}

/* ---- the helper ---- */

static const char *job_field(const char *job, const char *key, char *out, unsigned size)
{
    const char *p = job;
    size_t n = strlen(key);
    out[0] = 0;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > n && !_strnicmp(p, key, n) && p[n] == ' ') {
            size_t m = len - n - 1;
            if (m && p[n + 1 + m - 1] == '\r') m--;
            if (m >= size) m = size - 1;
            memcpy(out, p + n + 1, m);
            out[m] = 0;
            return out;
        }
        if (!e) break;
        p = e + 1;
    }
    return 0;
}

static void result(char *out, unsigned size, const char *verdict)
{
    sprintf(out, "RDCHDI 1\r\nRESULT %s\r\nEND 2\r\n", verdict);
    (void)size;
}

static char *read_text(struct fake *f, const char *path)
{
    struct ffile *x = fake_find(f, path);
    char *t;
    if (!x) return 0;
    t = malloc(x->len + 1);
    memcpy(t, x->data, x->len);
    t[x->len] = 0;
    return t;
}

static struct s9x_sys *fsys;

static void copy_inf_to_other(struct fake *f, const char *inf, const char *cls)
{
    char dst[300], pnf[300];
    const char *b = strrchr(inf, '\\');
    b = b ? b + 1 : inf;
    if (!_strnicmp(inf, "C:\\WINDOWS\\INF\\", 15)) return;
    if (f->numbered_copies) {
        int n = 0;
        do sprintf(dst, "C:\\WINDOWS\\INF\\OEM%d.INF", n++);
        while (fake_find(f, dst));
        f_copy(f, inf, dst);
        fake_reg_str(f, cls, "InfPath", strrchr(dst, '\\') + 1);
        return;
    }
    sprintf(dst, "C:\\WINDOWS\\INF\\OTHER\\%s", b);
    if (f->maker_names && !_stricmp(b, "RDCMOU.INF")) {
        strcpy(dst, "C:\\WINDOWS\\INF\\OTHER\\RETROD~1.INF");
        fake_reg_str(f, cls, "InfPath", "RETROD~1.INF");
    }
    if (!fake_find(f, dst)) {
        f_copy(f, inf, dst);
        strcpy(pnf, dst);
        pnf[strlen(pnf) - 3] = 'P';
        fake_text(f, pnf, "PNF");
    }
}

static int dev_present(struct fake *f, const char *path)
{
    struct fkey *k = walk(&f->hkdd, "Config Manager\\Enum", 0), *c;
    for (c = k ? k->child : 0; c; c = c->next) {
        struct fval *v = find_val(c, "HardWareKey");
        if (v && ieq((const char *)v->data, path)) return 1;
    }
    return 0;
}

static void set_problem(struct fake *f, const char *path, const unsigned char *code)
{
    struct fkey *k = walk(&f->hkdd, "Config Manager\\Enum", 0), *c;
    for (c = k ? k->child : 0; c; c = c->next) {
        struct fval *v = find_val(c, "HardWareKey"), *p = find_val(c, "Problem");
        if (v && p && ieq((const char *)v->data, path)) memcpy(p->data, code, 4);
    }
}

/* The INF has a line for one of the device's hardware ids. */
static int lists_one(struct fake *f, const char *text, const char *key)
{
    char ids[400], *id;
    if (!fake_reg_get_str(f, key, "HardwareID", ids, sizeof(ids))) return 0;
    for (id = strtok(ids, ", "); id; id = strtok(0, ", ")) {
        const char *p = text;
        size_t n = strlen(id);
        while ((p = strstr(p, id)) != 0) {
            if (p[n] == '\r' || p[n] == '\n' || !p[n]) return 1;
            p += n;
        }
    }
    return 0;
}

/* The files of [sec]'s own CopyFiles section, when it is in the text. */
static int section_files(const char *text, const char *sec, struct s9x_idlist *files)
{
    char want[160], name[160];
    const char *p;
    sprintf(want, "\n[%s]", sec);
    p = strstr(text, want);
    if (!p || !(p = strchr(p + 1, '\n')) || strncmp(p, "\nCopyFiles=", 11)) return 0;
    p += 11;
    sprintf(want, "\n[%.*s]", (int)strcspn(p, "\r\n"), p);
    p = strstr(text, want);
    if (!p) return 0;
    for (p = strchr(p + 1, '\n'); p && sscanf(p + 1, "%159[^\r\n]", name) == 1 && name[0] != '['; p = strchr(p + 1, '\n'))
        s9x_idlist_add(fsys, files, name, (unsigned long)strlen(name));
    return 1;
}

static int f_helper(void *ctx, const char *helper_dir, const char *job, char *out, unsigned size)
{
    struct fake *f = ctx;
    char name[512];             /* a DeviceDesc can be longer than a path */
    int nocm = 0, smb;
    char what[64], dev[260], inf[260], sec[128], key[400], cls[400], val[260], clsname[64];
    char *text;
    struct s9x_span v;

    /* No job starts beside one that may still run. */
    if (f->outstanding) return S9X_PENDING;
    if (down(f)) return S9X_FAIL;
    f->jobs++;
    if (f->fail_after_job[0] && strstr(job, "JOB install")) {
        strcpy(f->fail_once, f->fail_after_job);
        f->fail_after_job[0] = 0;
        f->fail_once_times = 2;
    }
    if (f->dir_after_job && strstr(job, "JOB install")) {
        f->dir_after_job = 0;
        f->dir_fails = 1;
    }
    strncpy(f->last_job, job, sizeof(f->last_job) - 1);
    if (strstr(job, "HIDDEV.INF")) strncpy(f->back_job, job, sizeof(f->back_job) - 1);
    if (f->helper == H_ABSENT) return S9X_FAIL;
    if (f->refuse_dir[0] && ieq(f->refuse_dir, helper_dir)) {
        result(out, size, "refused version");
        return S9X_OK;
    }
    if (f->helper == H_PENDING || (f->pend_job && f->jobs == f->pend_job)) {
        f->outstanding = 1;
        out[0] = 0;
        return S9X_PENDING;
    }
    if (strncmp(job, "RDCHDI-JOB 1\r\n", 14)) return S9X_FAIL;
    if (f->on_job_key[0] && !f->on_write[0] && f->on_job_skip-- <= 0) {
        fake_reg_str(f, f->on_job_key, f->on_job_name, f->on_job_value);
        f->on_job_key[0] = 0;
    }
    job_field(job, "JOB", what, sizeof(what));
    job_field(job, "DEVICE", dev, sizeof(dev));
    job_field(job, "INF", inf, sizeof(inf));
    {
        unsigned i;
        for (i = 0; i < f->nshort; i++)
            if (ieq(f->short_brief[i], inf)) strcpy(inf, f->short_long[i]);
    }
    job_field(job, "SECTION", sec, sizeof(sec));
    if (!strcmp(what, "probe")) {
        result(out, size, "probed");
        return S9X_OK;
    }
    if (!strcmp(what, "section")) {
        struct s9x_idlist files = { 0, 0 };
        unsigned i;
        char flags[64];
        job_field(job, "FLAGS", flags, sizeof(flags));
        text = read_text(f, inf);
        if (!text) {
            result(out, size, "failed ERR_DI_NOFILE 0");
            return S9X_OK;
        }
        s9x_inf_addreg(fsys, text, sec);
        /* nocopy: the section's CopyFiles are skipped. Without it the copy
           replaces what is there, so a test shows the flag matters. */
        if (!strstr(flags, "nocopy") && !section_files(text, sec, &files)) s9x_inf_copyfiles(fsys, text, &files);
        for (i = 0; i < files.count; i++) {
            char src[300], dst[300];
            const char *b = strrchr(inf, '\\');
            sprintf(src, "%.*s\\%s", (int)(b - inf), inf, files.id[i]);
            sprintf(dst, "C:\\WINDOWS\\SYSTEM\\%s", files.id[i]);
            f_copy(f, src, dst);
        }
        s9x_idlist_free(fsys, &files);
        free(text);
        result(out, size, "installed");
        return S9X_OK;
    }
    sprintf(key, "Enum\\%s", dev);
    if (!strcmp(what, "remove")) {
        if (f->gone_at_job) {
            delete_tree(&f->hklm, key);
            result(out, size, "not-found");
            return S9X_OK;
        }
        if (f->helper == H_FAIL_DEVICE && ieq(f->fail_device, dev) && !f->fail_install_only) {
            result(out, size, "failed ERR_DI_REMOVE 0");
            return S9X_OK;
        }
        if (fake_reg_get_str(f, key, "Driver", val, sizeof(val))) {
            sprintf(cls, "System\\CurrentControlSet\\Services\\Class\\%s", val);
            delete_tree(&f->hklm, cls);
        }
        delete_tree(&f->hklm, key);
        result(out, size, "removed");
        return S9X_OK;
    }
    if (strcmp(what, "install")) return S9X_FAIL;
    if (f->helper == H_REFUSE) {
        result(out, size, "refused system 4.00.950");
        return S9X_OK;
    }
    if (f->helper == H_FAIL_DEVICE && ieq(f->fail_device, dev) && !f->fail_after_write) {
        result(out, size, "failed ERR_DI_BAD_INF 510");
        return S9X_OK;
    }
    {
        char flags[64];
        job_field(job, "FLAGS", flags, sizeof(flags));
        nocm = strstr(flags, "nocm") != 0;
        if (!nocm && strlen(f->live_installs) + strlen(dev) + 2 < sizeof(f->live_installs))
            sprintf(f->live_installs + strlen(f->live_installs), "%s\n", dev);
    }
    /* A controller without its name and class is in no list of SETUPX. */
    smb = fake_reg_get_str(f, key, "HardwareID", val, sizeof(val)) && strstr(val, "CC_0C05");
    if (!walk(&f->hklm, key, 0) || !dev_present(f, dev) ||
        (smb && (f->unlisted || !fake_reg_get_str(f, key, "DeviceDesc", name, sizeof(name)) ||
                 !fake_reg_get_str(f, key, "Class", val, sizeof(val))))) {
        result(out, size, "not-present");
        return S9X_OK;
    }
    text = read_text(f, inf);
    if (!text) {
        result(out, size, "failed ERR_DI_NOFILE 0");
        return S9X_OK;
    }
    /* An INF that names no device needs its model named. */
    if (strstr(text, S9X_PICK_ID) && !strstr(job, "CLASSID " S9X_PICK_ID "\r\n")) {
        free(text);
        result(out, size, "no-match");
        return S9X_OK;
    }
    if (strstr(text, S9X_SCREEN_ID) && !strstr(job, "CLASSID " S9X_SCREEN_ID "\r\n") && !lists_one(f, text, key)) {
        free(text);
        result(out, size, "no-match");
        return S9X_OK;
    }
    clsname[0] = 0;
    if (s9x_ini_get(text, "Version", "Class", &v) && v.n < sizeof(clsname)) {
        v = s9x_trim(v.p, v.n);
        memcpy(clsname, v.p, v.n);
        clsname[v.n] = 0;
    }
    if (!sec[0]) {
        /* The first install section of the first model section. */
        struct s9x_span m;
        char ms[64];
        strcpy(sec, "Install");
        if (s9x_ini_get(text, "Manufacturer", strchr(text, '%') ? "%Provider%" : "x", &m) &&
            m.n < sizeof(ms)) {
            struct s9x_span s9 = s9x_trim(m.p, m.n), body, name;
            unsigned long off = 0;
            memcpy(ms, s9.p, s9.n);
            ms[s9.n] = 0;
            while (s9x_ini_section(text, &off, &name, &body)) {
                if (s9x_span_is(name, ms)) {
                    const char *eq = memchr(body.p, '=', body.n), *c;
                    if (eq) {
                        c = memchr(eq, ',', body.n - (unsigned long)(eq - body.p));
                        if (c && c - eq - 1 < 120) {
                            memcpy(sec, eq + 1, (size_t)(c - eq - 1));
                            sec[c - eq - 1] = 0;
                        }
                    }
                    break;
                }
            }
        }
    }
    if (f->hollow_install) {
        free(text);
        result(out, size, "installed");
        return S9X_OK;
    }
    if (!fake_reg_get_str(f, key, "Driver", val, sizeof(val)) ||
        (sprintf(cls, "System\\CurrentControlSet\\Services\\Class\\%s", val),
         !fake_key_exists(f, 0, cls))) {
        int n;
        for (n = 0; n < 9999; n++) {
            sprintf(val, "%s\\%04d", clsname, n);
            sprintf(cls, "System\\CurrentControlSet\\Services\\Class\\%s", val);
            if (!fake_key_exists(f, 0, cls)) break;
        }
        fake_reg_str(f, key, "Driver", val);
    }
    f_delete_value(f, cls, "DevLoader");
    f_delete_value(f, cls, "NTMPDriver");
    {
        char x[260];
        const char *b = strrchr(inf, '\\');
        if (s9x_inf_hkr(fsys, text, "DevLoader", x, sizeof(x)) == S9X_OK)
            fake_reg_str(f, cls, "DevLoader", x);
        if (s9x_inf_hkr(fsys, text, "NTMPDriver", x, sizeof(x)) == S9X_OK)
            fake_reg_str(f, cls, "NTMPDriver", x);
        fake_reg_str(f, cls, "DriverDesc", "Installed device");
        fake_reg_str(f, cls, "InfPath", b ? b + 1 : inf);
        fake_reg_str(f, cls, "InfSection", sec);
        if (f->start_problem) {
            char drv[260];
            unsigned char p[4] = { 0, 0, 0, 0 };
            if (fake_reg_get_str(f, cls, "NTMPDriver", drv, sizeof(drv)) && ieq(drv, f->no_start)) p[0] = f->start_problem;
            set_problem(f, dev, p);
        }
    }
    /* Windows installs another device meanwhile. */
    if (f->other_inf[0]) fake_text(f, f->other_inf, "someone else's INF");
    fake_reg_str(f, key, "DeviceDesc", "Installed device");
    fake_reg_str(f, key, "Mfg", "Installed maker");
    if (smb) fake_reg_str(f, key, "Class", clsname);
    if (strstr(text, "LogConfig=")) {
        char lc[460];
        static const unsigned char irq[4] = { 12, 0, 0, 0 };
        sprintf(lc, "%s\\LogConfig", key);
        fake_reg_set(f, 0, lc, "0000", S9X_REG_BINARY, irq, 4);
    }
    copy_inf_to_other(f, inf, cls);
    free(text);
    result(out, size, f->helper == H_FAIL_DEVICE && ieq(f->fail_device, dev) ? "failed ERR_DI_BAD_INF 510"
                                                                             : f->nocm_restarts && nocm ? "installed-restart" : "installed");
    return S9X_OK;
}

/* ---- memory and log ---- */

static void *f_alloc(void *ctx, unsigned long size)
{
    struct fake *f = ctx;
    void *p;
    if (f->fail_alloc_at && ++f->allocs == f->fail_alloc_at) return 0;
    p = malloc(size);
    if (p) f->live_allocs++;
    return p;
}

static void f_release(void *ctx, void *p)
{
    if (p) ((struct fake *)ctx)->live_allocs--;
    free(p);
}

static void f_log(void *ctx, const char *line)
{
    struct fake *f = ctx;
    size_t n = strlen(line);
    if (f->verbose) printf("  log: %s\n", line);
    if (f->loglen + n + 2 < sizeof(f->logtext)) {
        memcpy(f->logtext + f->loglen, line, n);
        f->loglen += (unsigned)n;
        f->logtext[f->loglen++] = '\n';
        f->logtext[f->loglen] = 0;
    }
}

const char *fake_log(struct fake *f)
{
    return f->logtext;
}

/* ---- short paths and the lock ---- */

/* 1 when the component of n characters is an 8.3 name. */
static int short_part(const char *p, size_t n)
{
    size_t i, base = 0, ext = 0;
    int dot = 0;
    for (i = 0; i < n; i++) {
        if (p[i] == '.') {
            if (dot || !base) return 0;
            dot = 1;
        } else if (p[i] == ' ' || p[i] == '+' || p[i] == ',' || p[i] == ';' ||
                   p[i] == '=' || p[i] == '[' || p[i] == ']') {
            return 0;
        } else if (dot) {
            if (++ext > 3) return 0;
        } else if (++base > 8) {
            return 0;
        }
    }
    return base && !(dot && !ext);
}

/* Each long component becomes its first six letters or digits, ~1 and
   the first three of its extension, as Windows 95 makes them. */
static size_t brief(const char *path, char *b)
{
    const char *p = path;
    size_t o = 0;
    while (*p) {
        size_t n = strcspn(p, "\\");
        if (o && (p[-1] == '\\')) b[o++] = '\\';
        if (o == 0 && n == 2 && p[1] == ':') {
            memcpy(b, p, 2);
            o = 2;
        } else if (short_part(p, n)) {
            size_t i;
            for (i = 0; i < n; i++) b[o++] = (char)toupper((unsigned char)p[i]);
        } else {
            const char *dot = 0;
            size_t i, k = 0;
            for (i = 0; i < n; i++)
                if (p[i] == '.') dot = p + i;
            for (i = 0; p + i < (dot ? dot : p + n) && k < 6; i++)
                if (isalnum((unsigned char)p[i])) b[o++] = (char)toupper((unsigned char)p[i]), k++;
            b[o++] = '~';
            b[o++] = '1';
            if (dot) {
                b[o++] = '.';
                for (i = 1; dot + i < p + n && i <= 3; i++) b[o++] = (char)toupper((unsigned char)dot[i]);
            }
        }
        p += n;
        if (*p) p++;
    }
    b[o] = 0;
    return o;
}

/* The two names of one folder. */
static int same_dir(const char *a, const char *b)
{
    char x[260], y[260];
    brief(a, x);
    brief(b, y);
    return ieq(x, y);
}

static int dir_there(struct fake *f, const char *path)
{
    unsigned i;
    char b[260];
    size_t n = brief(path, b);
    for (i = 0; i < f->ndirs; i++)
        if (f->dirs[i][0] && same_dir(f->dirs[i], path)) return 1;
    /* A file is in it. */
    for (i = 0; i < FMAX_FILES; i++)
        if (f->files[i].used && !_strnicmp(f->files[i].path, b, n) && f->files[i].path[n] == '\\') return 1;
    return 0;
}

static int f_look_folder(void *ctx, const char *path, unsigned long *longest)
{
    struct fake *f = ctx;
    char b[260];
    size_t n = brief(path, b);
    unsigned i;
    int empty = dir_there(f, path);
    *longest = f->longest ? f->longest : 255;
    if (f->look_says) return f->look_says;
    for (i = 0; i < FMAX_FILES; i++) {
        const char *p = f->files[i].path;
        size_t m = !_strnicmp(p, b, n) && p[n] == '\\' ? n
                 : !_strnicmp(p, path, strlen(path)) && p[strlen(path)] == '\\' ? strlen(path) : 0;
        if (!f->files[i].used || !m) continue;
        if (ieq(p + m + 1, "RDCHSET.LCK")) empty |= 1;
        else if (f->files[i].len) return S9X_LOOK_HELD;
        else empty = 3;
    }
    return empty == 3 ? S9X_LOOK_EMPTIED : empty ? S9X_LOOK_EMPTY : S9X_LOOK_NONE;
}

static int f_short_path(void *ctx, const char *path, char *out, unsigned size)
{
    struct fake *f = ctx;
    char b[260];
    size_t o;
    if (!fake_find(f, path) && !dir_there(f, path)) return S9X_ABSENT;
    if (f->no_short) return S9X_FAIL;
    if (f->bad_short) {
        if (strlen(path) + 1 > size) return S9X_SMALL;
        strcpy(out, path);
        return S9X_OK;
    }
    o = brief(path, b);
    if (o + 1 > size) return S9X_SMALL;
    strcpy(out, b);
    if (strcmp(b, path) && f->nshort < 8) {
        strcpy(f->short_long[f->nshort], path);
        strcpy(f->short_brief[f->nshort++], b);
    }
    return S9X_OK;
}

static int f_lock(void *ctx, const char *path, int take)
{
    struct fake *f = ctx;
    if (!take) {
        if (f->outstanding) return S9X_PENDING;
        f->lock_held = 0;
        fake_delete(f, path);
        return S9X_OK;
    }
    if (f->outstanding) return S9X_PENDING;
    if (f->lock_running || f->lock_held) return S9X_EXISTS;
    if (!fake_find(f, path)) fake_file(f, path, "", 0);
    f->lock_held = 1;
    return S9X_OK;
}

void fake_power_on(struct fake *f)
{
    unsigned i;
    rise(f, f->crashed ? fake_undead : 0);
    if (fake_lazy && f->crashed) {
        free_key(&f->hklm);
        copy_key(&f->hklm, &f->disk);
    }
    f->crash_after = 0;
    f->changes = 0;
    f->crashed = 0;
    f->outstanding = 0;
    f->lock_running = 0;
    f->lock_held = 0;
    f->mark = 0;
    for (i = 0; i < FMAX_FILES; i++) f->files[i].inuse = 0;
}

/* The registry as it is now, and back again: what Windows 98 and Me do
   with their own backup when a power cut broke the registry's files. */
void fake_backup(struct fake *f, struct fkey *to)
{
    memset(to, 0, sizeof(*to));
    copy_key(to, &f->hklm);
}

void fake_restore(struct fake *f, struct fkey *from)
{
    free_key(&f->hklm);
    copy_key(&f->hklm, from);
    free_key(from);
    fake_reg_written(f);
}

void fake_settled(struct fake *f)
{
    rise(f, 0);
}

void fake_cut(struct fake *f)
{
    f->crashed = 1;
    fake_power_on(f);
}

/* ---- setup helpers ---- */

void fake_reg_set(struct fake *f, int dyn, const char *key, const char *name,
                  unsigned long type, const void *data, unsigned long size)
{
    set_val(walk(dyn ? &f->hkdd : &f->hklm, key, 1), name, type, data, size);
}

void fake_reg_str(struct fake *f, const char *key, const char *name, const char *value)
{
    fake_reg_set(f, 0, key, name, S9X_REG_SZ, value, (unsigned long)strlen(value) + 1);
}

void fake_reg_key(struct fake *f, const char *key)
{
    walk(&f->hklm, key, 1);
}

void fake_problem(struct fake *f, const char *path, unsigned char code)
{
    unsigned char p[4] = { 0, 0, 0, 0 };
    p[0] = code;
    set_problem(f, path, p);
}

int fake_reg_get_str(struct fake *f, const char *key, const char *name, char *out, unsigned size)
{
    struct fkey *k = walk(&f->hklm, key, 0);
    struct fval *v = k ? find_val(k, name) : 0;
    if (!v || v->size >= size) return 0;
    memcpy(out, v->data, v->size);
    out[v->size] = 0;
    return 1;
}

int fake_key_exists(struct fake *f, int dyn, const char *key)
{
    return walk(dyn ? &f->hkdd : &f->hklm, key, 0) != 0;
}

void fake_reg_delete_tree(struct fake *f, int dyn, const char *key)
{
    delete_tree(dyn ? &f->hkdd : &f->hklm, key);
}

void fake_device(struct fake *f, const char *path, const char *ids, int present)
{
    static int n = 0x100;
    char key[400];
    sprintf(key, "Enum\\%s", path);
    fake_reg_key(f, key);
    if (ids && *ids) fake_reg_str(f, key, "HardwareID", ids);
    if (ids && strstr(ids, "CC_0C05")) {
        fake_reg_str(f, key, "DeviceDesc", "PCI System Management Bus");
        fake_reg_str(f, key, "Class", "Unknown");
    }
    if (present) {
        sprintf(key, "Config Manager\\Enum\\C29A%04X", n++);
        fake_reg_set(f, 1, key, "HardWareKey", S9X_REG_SZ, path, (unsigned long)strlen(path) + 1);
        fake_reg_set(f, 1, key, "Problem", S9X_REG_DWORD, "\0\0\0\0", 4);
    }
}

void fake_unplug(struct fake *f, const char *path)
{
    struct fkey *k = walk(&f->hkdd, "Config Manager\\Enum", 0), *c;
    char key[400];
    for (c = k ? k->child : 0; c; c = c->next) {
        struct fval *v = find_val(c, "HardWareKey");
        if (!v || !ieq((const char *)v->data, path)) continue;
        sprintf(key, "Config Manager\\Enum\\%s", c->name);
        fake_reg_delete_tree(f, 1, key);
        return;
    }
}

/* The table's file changes, counted while a flushed registry is still in
   the disk cache. */
static void early(void *ctx)
{
    struct fake *f = ctx;
    if (f->reg_cached) f->early++;
}
static int e_write(void *ctx, const char *path, const void *data, unsigned long len)
{
    early(ctx);
    return f_write(ctx, path, data, len);
}
static int e_copy(void *ctx, const char *src, const char *dst)
{
    early(ctx);
    return f_copy(ctx, src, dst);
}
static int e_rename(void *ctx, const char *src, const char *dst)
{
    early(ctx);
    return f_rename(ctx, src, dst);
}
static int e_delete(void *ctx, const char *path)
{
    early(ctx);
    return f_delete(ctx, path);
}
static int e_create_new(void *ctx, const char *path)
{
    early(ctx);
    return f_create_new(ctx, path);
}
static int e_patch(void *ctx, const char *path, const void *data, unsigned long len)
{
    early(ctx);
    return f_patch(ctx, path, data, len);
}

static int e_make_dir(void *ctx, const char *path)
{
    early(ctx);
    return f_make_dir(ctx, path);
}

void fake_init(struct fake *f, struct s9x_sys *sys)
{
    rise(f, 0);
    memset(f, 0, sizeof(*f));
    memset(sys, 0, sizeof(*sys));
    the = f;
    fsys = sys;
    sys->ctx = f;
    sys->reg_subkey = f_subkey;
    sys->reg_value_at = f_value_at;
    sys->reg_get = f_get;
    sys->reg_set = f_set;
    sys->reg_delete_value = f_delete_value;
    sys->reg_delete_tree = f_delete_tree;
    sys->file_size = f_size;
    sys->file_read = f_read;
    sys->file_write = e_write;
    sys->file_copy = e_copy;
    sys->file_rename = e_rename;
    sys->file_delete = e_delete;
    sys->file_create_new = e_create_new;
    sys->file_version = f_version;
    sys->make_dir = e_make_dir;
    sys->helper = f_helper;
    sys->alloc = f_alloc;
    sys->release = f_release;
    sys->log = f_log;
    sys->reg_create_key = f_create_key;
    sys->dir_entry = f_dir_entry;
    sys->remove_dir = f_remove_dir;
    sys->programs_dir = f_programs_dir;
    sys->startup_dir = f_startup_dir;
    sys->shortcut_create = f_shortcut;
    sys->driver_devices = f_driver_devices;
    sys->wait_ms = f_wait_ms;
    sys->start_mark = f_start_mark;
    sys->stop_status = f_stop_status;
    sys->short_path = f_short_path;
    sys->look_folder = f_look_folder;
    sys->lock = f_lock;
    sys->file_patch = e_patch;
    sys->reg_flush = f_reg_flush;
    sys->disk_flush = f_disk_flush;
}

void fake_free(struct fake *f)
{
    unsigned i;
    free_key(&f->hklm);
    free_key(&f->hkdd);
    free_key(&f->disk);
    for (i = 0; i < FMAX_FILES; i++)
        if (f->files[i].used) free(f->files[i].data);
    memset(f->files, 0, sizeof(f->files));
}

/* ---- snapshot ---- */

struct sb {
    char *p;
    size_t n, cap;
};

static void sb_add(struct sb *b, const char *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2 + 4096;
        b->p = realloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

static void sb_str(struct sb *b, const char *s)
{
    sb_add(b, s, strlen(s));
}

static int cmp_names(const void *a, const void *b)
{
    return _stricmp(*(const char *const *)a, *(const char *const *)b);
}

static void snap_key(struct sb *b, struct fkey *k, const char *path)
{
    const char *names[512];
    struct fkey *c;
    struct fval *v;
    unsigned n = 0, i;
    char line[2048];

    sprintf(line, "[%s]\n", path);
    sb_str(b, line);
    for (v = k->vals; v && n < 512; v = v->next) names[n++] = v->name;
    qsort(names, n, sizeof(names[0]), cmp_names);
    for (i = 0; i < n; i++) {
        unsigned long j;
        v = find_val(k, names[i]);
        sprintf(line, "  %s:%lu=", v->name, v->type);
        sb_str(b, line);
        for (j = 0; j < v->size; j++) {
            sprintf(line, "%02x", v->data[j]);
            sb_str(b, line);
        }
        sb_str(b, "\n");
    }
    n = 0;
    for (c = k->child; c && n < 512; c = c->next) names[n++] = c->name;
    qsort(names, n, sizeof(names[0]), cmp_names);
    for (i = 0; i < n; i++) {
        char sub[1024];
        for (c = k->child; c && strcmp(c->name, names[i]); c = c->next) {}
        sprintf(sub, "%s\\%s", path, c->name);
        snap_key(b, c, sub);
    }
}

static int cmp_files(const void *a, const void *b)
{
    return _stricmp((*(const struct ffile *const *)a)->path, (*(const struct ffile *const *)b)->path);
}

char *fake_snapshot(struct fake *f)
{
    struct sb b = { 0, 0, 0 };
    const struct ffile *list[FMAX_FILES];
    unsigned n = 0, i;
    snap_key(&b, &f->hklm, "HKLM");
    for (i = 0; i < FMAX_FILES; i++)
        if (f->files[i].used) list[n++] = &f->files[i];
    qsort(list, n, sizeof(list[0]), cmp_files);
    for (i = 0; i < n; i++) {
        char line[400], hex[65];
        char up[260];
        size_t j;
        unsigned long len = list[i]->len;
        /* Blank lines at the end of WININIT.INI only make room in it. */
        if (ieq(list[i]->path, "C:\\WINDOWS\\WININIT.INI"))
            while (len > 1 && (list[i]->data[len - 1] == '\r' || list[i]->data[len - 1] == '\n')) len--;
        s9x_hash_mem(list[i]->data, len, hex);
        for (j = 0; list[i]->path[j] && j < 259; j++)
            up[j] = (char)toupper((unsigned char)list[i]->path[j]);
        up[j] = 0;
        sprintf(line, "FILE %s %lu %s\n", up, len, hex);
        sb_str(&b, line);
    }
    return b.p;
}
