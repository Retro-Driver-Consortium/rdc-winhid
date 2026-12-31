/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The install record RDCH9X.REC (record 0033 section 6.2): INI text, one
   [Setup] section and one section per owned object, published as a
   recoverable generation (s9x_write_safe): a stop part way through a save
   leaves the old or the new record whole, and s9x_rec_read reads it.
   A key the reader does not know is skipped, and one it expects may be
   missing: a device object of an older record has no Applied* keys and
   is then handled as not read back (pending, s9xrem.c). */
#include "s9xeng.h"

static const char *const kinds[] = { "file", "device", "inf", "backup", "link", "joystick" };
static const char *const prior_names[S9X_PRIOR_VALUES] = {
    "PriorDriver", "PriorDevLoader", "PriorInfPath", "PriorInfSection", "PriorNTMPDriver"
};

int s9x_set(const struct s9x_sys *sys, char **field, const char *value)
{
    char *v = 0;
    if (value && *value) {
        v = s9x_dup(sys, value);
        if (!v) return 0;
    }
    s9x_free(sys, *field);
    *field = v;
    return 1;
}

static void obj_free(const struct s9x_sys *sys, struct s9x_obj *o)
{
    unsigned i;
    s9x_free(sys, o->path);
    s9x_free(sys, o->sha);
    s9x_free(sys, o->live_sha);
    s9x_free(sys, o->version);
    s9x_free(sys, o->original);
    s9x_free(sys, o->original_sha);
    s9x_free(sys, o->component);
    s9x_free(sys, o->pending);
    s9x_free(sys, o->inf);
    s9x_free(sys, o->section);
    s9x_free(sys, o->pnf);
    s9x_free(sys, o->applied_class);
    s9x_free(sys, o->applied_inf);
    s9x_free(sys, o->applied_section);
    for (i = 0; i < S9X_PRIOR_VALUES; i++) s9x_free(sys, o->prior[i]);
    s9x_free(sys, o);
}

static void clear(struct s9x_rec *r)
{
    static const struct s9x_rec empty = { 0 };
    *r = empty;
}

void s9x_rec_free(const struct s9x_sys *sys, struct s9x_rec *r)
{
    struct s9x_obj *o = r->objs;
    while (o) {
        struct s9x_obj *n = o->next;
        obj_free(sys, o);
        o = n;
    }
    s9x_free(sys, r->version);
    s9x_free(sys, r->folder);
    s9x_free(sys, r->phase);
    s9x_free(sys, r->first);
    s9x_free(sys, r->components);
    s9x_free(sys, r->plan);
    s9x_free(sys, r->unresolved);
    s9x_free(sys, r->unserved);
    s9x_free(sys, r->restart);
    s9x_free(sys, r->checked);
    s9x_free(sys, r->kinds);
    s9x_free(sys, r->declined);
    s9x_free(sys, r->routes);
    s9x_free(sys, r->off);
    s9x_free(sys, r->waiting);
    s9x_free(sys, r->wait_for);
    s9x_free(sys, r->notp);
    s9x_free(sys, r->touch_was);
    s9x_free(sys, r->serial_set);
    s9x_free(sys, r->serial_was);
    s9x_free(sys, r->serial_from);
    clear(r);
}

struct s9x_obj *s9x_rec_find(struct s9x_rec *r, enum s9x_objkind kind, const char *path)
{
    struct s9x_obj *o;
    for (o = r->objs; o; o = o->next)
        if (o->kind == kind && s9x_ieq(o->path, path)) return o;
    return 0;
}

struct s9x_obj *s9x_rec_add(const struct s9x_sys *sys, struct s9x_rec *r,
                            enum s9x_objkind kind, const char *path)
{
    struct s9x_obj *o = s9x_rec_find(r, kind, path), **tail;
    if (o) return o;
    o = s9x_alloc(sys, sizeof(*o));
    if (!o) return 0;
    o->kind = kind;
    o->path = s9x_dup(sys, path);
    if (!o->path) {
        s9x_free(sys, o);
        return 0;
    }
    for (tail = &r->objs; *tail; tail = &(*tail)->next) {}
    *tail = o;
    return o;
}

void s9x_rec_drop(const struct s9x_sys *sys, struct s9x_rec *r, struct s9x_obj *o)
{
    struct s9x_obj **p;
    for (p = &r->objs; *p; p = &(*p)->next) {
        if (*p == o) {
            *p = o->next;
            obj_free(sys, o);
            return;
        }
    }
}

int s9x_has_component(const char *list, const char *id)
{
    unsigned long n = s9x_len(id), i;
    const char *p = list;
    while (p && *p) {
        for (i = 0; p[i] && p[i] != ','; i++) {}
        if (i == n && s9x_ieqn(p, id, n)) return 1;
        p += i;
        if (*p == ',') p++;
    }
    return 0;
}

static int take(const struct s9x_sys *sys, char **field, struct s9x_span v)
{
    s9x_free(sys, *field);
    *field = v.n ? s9x_dupn(sys, v.p, v.n) : 0;
    return !v.n || *field;
}

int s9x_rec_read(const struct s9x_sys *sys, const char *path, struct s9x_rec *r)
{
    char *text;
    unsigned long len, off = 0;
    struct s9x_span name, body, k, v;
    int rc, ok = 1;

    clear(r);
    rc = s9x_read_safe(sys, path, &text, &len);
    if (rc == S9X_FAIL) {
        r->exists = 1; /* present but unreadable: never treated as absent */
        return S9X_FAIL;
    }
    if (rc != S9X_OK) return rc;
    r->exists = 1;
    while (ok && s9x_ini_section(text, &off, &name, &body)) {
        unsigned long eo = 0;
        if (s9x_span_is(name, "Setup")) {
            while (ok && s9x_ini_entry(body, &eo, &k, &v)) {
                if (s9x_span_is(k, "Version")) ok = take(sys, &r->version, v);
                else if (s9x_span_is(k, "Folder")) ok = take(sys, &r->folder, v);
                else if (s9x_span_is(k, "Phase")) ok = take(sys, &r->phase, v);
                else if (s9x_span_is(k, "First")) ok = take(sys, &r->first, v);
                else if (s9x_span_is(k, "Components")) ok = take(sys, &r->components, v);
                else if (s9x_span_is(k, "Plan")) ok = take(sys, &r->plan, v);
                else if (s9x_span_is(k, "Unresolved")) ok = take(sys, &r->unresolved, v);
                else if (s9x_span_is(k, "Unserved")) ok = take(sys, &r->unserved, v);
                else if (s9x_span_is(k, "Restart")) ok = take(sys, &r->restart, v);
                else if (s9x_span_is(k, "Checked")) ok = take(sys, &r->checked, v);
                else if (s9x_span_is(k, "Kinds")) ok = take(sys, &r->kinds, v);
                else if (s9x_span_is(k, "Declined")) ok = take(sys, &r->declined, v);
                else if (s9x_span_is(k, "Routes")) ok = take(sys, &r->routes, v);
                else if (s9x_span_is(k, "Off")) ok = take(sys, &r->off, v);
                else if (s9x_span_is(k, "Waiting")) ok = take(sys, &r->waiting, v);
                else if (s9x_span_is(k, "WaitingFor")) ok = take(sys, &r->wait_for, v);
                else if (s9x_span_is(k, "AddedNotp")) ok = take(sys, &r->notp, v);
                else if (s9x_span_is(k, "PriorTouchEnable")) ok = take(sys, &r->touch_was, v);
                else if (s9x_span_is(k, "SerialSet")) ok = take(sys, &r->serial_set, v);
                else if (s9x_span_is(k, "PriorSerialTouch")) ok = take(sys, &r->serial_was, v);
                else if (s9x_span_is(k, "SerialFrom")) ok = take(sys, &r->serial_from, v);
            }
        } else if (name.n > 6 && s9x_ieqn(name.p, "Object", 6)) {
            struct s9x_obj *o = s9x_alloc(sys, sizeof(*o)), **tail;
            unsigned i;
            int kind = -1;
            if (!o) {
                ok = 0;
                break;
            }
            while (ok && s9x_ini_entry(body, &eo, &k, &v)) {
                if (s9x_span_is(k, "Kind")) {
                    for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++)
                        if (s9x_span_is(v, kinds[i])) kind = (int)i;
                } else if (s9x_span_is(k, "Path")) ok = take(sys, &o->path, v);
                else if (s9x_span_is(k, "Sha256")) ok = take(sys, &o->sha, v);
                else if (s9x_span_is(k, "LiveSha256")) ok = take(sys, &o->live_sha, v);
                else if (s9x_span_is(k, "Version")) ok = take(sys, &o->version, v);
                else if (s9x_span_is(k, "Original")) ok = take(sys, &o->original, v);
                else if (s9x_span_is(k, "OriginalSha256")) ok = take(sys, &o->original_sha, v);
                else if (s9x_span_is(k, "OriginalAbsent")) o->original_absent = s9x_span_is(v, "1");
                else if (s9x_span_is(k, "Component")) ok = take(sys, &o->component, v);
                else if (s9x_span_is(k, "Pending")) ok = take(sys, &o->pending, v);
                else if (s9x_span_is(k, "Inf")) ok = take(sys, &o->inf, v);
                else if (s9x_span_is(k, "Section")) ok = take(sys, &o->section, v);
                else if (s9x_span_is(k, "PriorNone")) o->prior_none = s9x_span_is(v, "1");
                else if (s9x_span_is(k, "Pnf")) ok = take(sys, &o->pnf, v);
                else if (s9x_span_is(k, "Removing")) o->gone = s9x_span_is(v, "1");
                else if (s9x_span_is(k, "Planner")) o->planner = s9x_span_is(v, "1");
                else if (s9x_span_is(k, "AppliedClass")) ok = take(sys, &o->applied_class, v);
                else if (s9x_span_is(k, "AppliedInf")) ok = take(sys, &o->applied_inf, v);
                else if (s9x_span_is(k, "AppliedSection")) ok = take(sys, &o->applied_section, v);
                else {
                    for (i = 0; i < S9X_PRIOR_VALUES; i++)
                        if (s9x_span_is(k, prior_names[i])) ok = take(sys, &o->prior[i], v);
                }
            }
            if (!ok || kind < 0 || !o->path) {
                obj_free(sys, o);
                ok = 0;
                break;
            }
            o->kind = (enum s9x_objkind)kind;
            for (tail = &r->objs; *tail; tail = &(*tail)->next) {}
            *tail = o;
        }
    }
    s9x_free(sys, text);
    if (!ok) {
        s9x_rec_free(sys, r);
        r->exists = 1; /* present but unreadable: never treated as absent */
        return S9X_FAIL;
    }
    return S9X_OK;
}

static void put(struct s9x_buf *b, const char *key, const char *value)
{
    if (!value || !*value) return;
    s9x_buf_str(b, key);
    s9x_buf_add(b, "=", 1);
    s9x_buf_line(b, value);
}

int s9x_rec_write(const struct s9x_sys *sys, const char *path, const struct s9x_rec *r)
{
    struct s9x_buf b;
    const struct s9x_obj *o;
    unsigned long n = 0;
    unsigned i;
    int rc;

    s9x_buf_init(&b, sys);
    s9x_buf_line(&b, "[Setup]");
    put(&b, "Version", r->version);
    put(&b, "Folder", r->folder);
    put(&b, "Phase", r->phase);
    put(&b, "First", r->first);
    put(&b, "Components", r->components);
    put(&b, "Plan", r->plan);
    put(&b, "Unresolved", r->unresolved);
    put(&b, "Unserved", r->unserved);
    put(&b, "Restart", r->restart);
    put(&b, "Checked", r->checked);
    put(&b, "Kinds", r->kinds);
    put(&b, "Declined", r->declined);
    put(&b, "Routes", r->routes);
    put(&b, "Off", r->off);
    put(&b, "Waiting", r->waiting);
    put(&b, "WaitingFor", r->wait_for);
    put(&b, "AddedNotp", r->notp);
    put(&b, "PriorTouchEnable", r->touch_was);
    put(&b, "SerialSet", r->serial_set);
    put(&b, "PriorSerialTouch", r->serial_was);
    put(&b, "SerialFrom", r->serial_from);
    for (o = r->objs; o; o = o->next) {
        s9x_buf_str(&b, "\r\n[Object");
        s9x_buf_dec(&b, ++n);
        s9x_buf_line(&b, "]");
        put(&b, "Kind", kinds[o->kind]);
        put(&b, "Path", o->path);
        put(&b, "Sha256", o->sha);
        put(&b, "LiveSha256", o->live_sha);
        put(&b, "Version", o->version);
        put(&b, "Original", o->original);
        put(&b, "OriginalSha256", o->original_sha);
        if (o->original_absent) put(&b, "OriginalAbsent", "1");
        put(&b, "Component", o->component);
        put(&b, "Pending", o->pending);
        put(&b, "Inf", o->inf);
        put(&b, "Section", o->section);
        if (o->prior_none) put(&b, "PriorNone", "1");
        for (i = 0; i < S9X_PRIOR_VALUES; i++) put(&b, prior_names[i], o->prior[i]);
        put(&b, "Pnf", o->pnf);
        if (o->gone) put(&b, "Removing", "1");
        if (o->planner) put(&b, "Planner", "1");
        put(&b, "AppliedClass", o->applied_class);
        put(&b, "AppliedInf", o->applied_inf);
        put(&b, "AppliedSection", o->applied_section);
    }
    if (b.failed) {
        s9x_buf_free(&b);
        return S9X_FAIL;
    }
    rc = s9x_write_safe(sys, path, b.data, b.len);
    s9x_buf_free(&b);
    return rc;
}
