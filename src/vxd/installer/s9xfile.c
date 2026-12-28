/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Files Setup places and removes, by the "whose file" table of record 0019
   section 4 and the first-original rule of record 0011 section 3.3, with
   every live file replaced through a staged copy that WININIT.INI
   [rename] can finish at the next start (record 0033 section 6.2). Also the undo journal of one run (record 0033 section 6.1,
   last paragraph). */
#include "s9xeng.h"

static int own_folder(struct s9x_eng *e, const char *path)
{
    unsigned long n = s9x_len(e->instdir);
    return n && s9x_ieqn(path, e->instdir, n) && path[n] == '\\';
}

static int ends_in(const char *path, const char *ext)
{
    unsigned long n = s9x_len(path);
    return n > 4 && s9x_ieq(path + n - 4, ext);
}

/* A driver file never goes before an INF that Windows still holds open: it
   would name a driver that is not there until the next start. */
static int delete_file(struct s9x_eng *e, const char *path)
{
    int rc;
    if (e->inf_waits && ends_in(path, ".SYS")) return S9X_INUSE;
    rc = e->sys->file_delete(e->sys->ctx, path);
    if (rc == S9X_INUSE && ends_in(path, ".INF")) e->inf_waits = 1;
    return rc;
}

/* ---- undo journal ---- */

/* An entry is linked only once every field is set, so a failed
   allocation never leaves the journal an entry rollback cannot run. */
static struct s9x_undo *undo_alloc(struct s9x_eng *e, enum s9x_undo_kind kind)
{
    struct s9x_undo *u = s9x_alloc(e->sys, sizeof(*u));
    if (u) u->kind = kind;
    return u;
}

static void undo_link(struct s9x_eng *e, struct s9x_undo *u)
{
    u->next = e->undo;
    e->undo = u;
}

static void undo_free(const struct s9x_sys *sys, struct s9x_undo *u)
{
    s9x_tree_free(sys, &u->tree);
    s9x_free(sys, u->path);
    s9x_free(sys, u->data);
    s9x_free(sys, u);
}

int s9x_undo_tree(struct s9x_eng *e, const char *key)
{
    struct s9x_undo *u = undo_alloc(e, S9X_U_TREE);
    if (!u) return 0;
    if (s9x_tree_capture(e->sys, S9X_HKLM, key, &u->tree) != S9X_OK) {
        undo_free(e->sys, u);
        return 0;
    }
    undo_link(e, u);
    return 1;
}

/* A file this run creates: rollback deletes it. */
static int undo_absent(struct s9x_eng *e, const char *path)
{
    struct s9x_undo *u = undo_alloc(e, S9X_U_FILE);
    if (!u) return 0;
    u->path = s9x_dup(e->sys, path);
    if (!u->path) {
        undo_free(e->sys, u);
        return 0;
    }
    undo_link(e, u);
    return 1;
}

int s9x_undo_file(struct s9x_eng *e, const char *path)
{
    struct s9x_undo *u;
    char *data = 0;
    unsigned long len = 0;
    int rc;

    /* The record of an interrupted save is first made whole, so the
       journal holds the generation the run started from. */
    if (s9x_ieq(path, e->recpath) && !s9x_safe_settle(e->sys, path)) return 0;
    rc = s9x_read(e->sys, path, &data, &len);
    if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    u = undo_alloc(e, S9X_U_FILE);
    if (u) u->path = s9x_dup(e->sys, path);
    if (!u || !u->path) {
        if (u) undo_free(e->sys, u);
        s9x_free(e->sys, data);
        return 0;
    }
    u->data = data;
    u->len = len;
    undo_link(e, u);
    return 1;
}

static int undo_set(struct s9x_eng *e, struct s9x_undo *u);

/* What says whose a class key is, as one hash: a key a job made is
   undone only while it is still the one the job wrote. */
int s9x_class_identity(struct s9x_eng *e, const char *key, char *hex)
{
    static const char *const name[5] = { "InfPath", "InfSection", "DevLoader", "NTMPDriver",
                                         "DriverDesc" };
    char v[S9X_PATH], sum[5 * 65];
    unsigned i;
    for (i = 0; i < 5; i++) {
        int rc = s9x_reg_string(e->sys, key, name[i], v, sizeof(v));
        if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
        s9x_hash_mem(v, rc == S9X_OK ? s9x_len(v) + 1 : 0, sum + i * 65);
    }
    s9x_hash_mem(sum, sizeof(sum), hex);
    return 1;
}

/* The class key a job made for its node goes, unless another node names
   it by now or another program made it its own. */
int s9x_undo_class(struct s9x_eng *e, const struct s9x_undo *u)
{
    char hex[65];
    int in_use;
    if (!s9x_key_exists(e->sys, u->tree.key)) return S9X_OK;
    if (!s9x_class_identity(e, u->tree.key, hex)) return S9X_FAIL;
    if (!s9x_ieq(hex, u->hex)) {
        s9x_log(e->sys, "Kept (changed since the job wrote it): ", u->tree.key, 0);
        return S9X_OK;
    }
    if (s9x_class_in_use(e->sys, u->tree.key + sizeof(S9X_CLASS), u->path, &in_use) != S9X_OK)
        return S9X_FAIL;
    if (in_use) {
        s9x_log(e->sys, "Kept (another device uses it now): ", u->tree.key, 0);
        return S9X_OK;
    }
    return e->sys->reg_delete_tree(e->sys->ctx, u->tree.key);
}

static int is_wininit(struct s9x_eng *e, const char *path)
{
    char w[S9X_PATH];
    return s9x_join(w, sizeof(w), e->env->windir, "WININIT.INI") && s9x_ieq(path, w);
}

/* 1 when a [rename] line still takes path as its source (or the lines
   cannot be read). */
static int queued_from(struct s9x_eng *e, const char *path)
{
    char dst[S9X_PATH], src[S9X_PATH];
    unsigned long off = 0;
    int rc;
    while ((rc = s9x_wininit_next(e->sys, e->env->windir, &off, dst, src, sizeof(dst))) == 1)
        if (s9x_ieq(src, path) && !s9x_ieq(dst, "NUL")) return 1;
    return rc != 0;
}

/* Every [rename] line that writes path or takes it as its source. */
static int unqueue(struct s9x_eng *e, const char *path)
{
    const char *dst[2], *src[2];
    dst[0] = path;
    src[0] = 0;
    dst[1] = 0;
    src[1] = path;
    return s9x_wininit_edit(e->sys, e->env->windir, dst, src, 2, 0, 0, 0) == S9X_OK;
}

/* Before a rollback changes a file the record names what comes back: a
   stop then leaves bytes the record knows on either side, and a rerun
   goes on from them (record 0033 section 6.2). */
static int undo_ahead(struct s9x_eng *e)
{
    struct s9x_undo *u;
    int named = 0;
    for (u = e->undo; u; u = u->next) {
        struct s9x_obj *o;
        char hex[65];
        if (u->kind != S9X_U_FILE || !u->data) continue;
        o = s9x_rec_find(&e->rec, S9X_OBJ_FILE, u->path);
        if (!o) o = s9x_rec_find(&e->rec, S9X_OBJ_INF, u->path);
        if (!o) continue;
        s9x_hash_mem(u->data, u->len, hex);
        if (o->sha && s9x_ieq(o->sha, hex)) continue;
        if (!s9x_set(e->sys, &o->live_sha, hex)) return 0;
        named = 1;
    }
    return !named || s9x_rec_ahead(e);
}

/* 1 for a file Setup keeps in RDCHID\SAVE. */
static int is_saved(const struct s9x_eng *e, const char *path)
{
    unsigned long n = s9x_len(e->savedir);
    return s9x_ieqn(path, e->savedir, n) && path[n] == '\\';
}

/* Newest first. Returns the count of steps that could not be undone. */
int s9x_undo_run(struct s9x_eng *e)
{
    int left = undo_ahead(e) ? 0 : 1, stuck = 0, lost = 0;
    while (e->undo) {
        struct s9x_undo *u = e->undo;
        int rc;
        unsigned long body;
        e->undo = u->next;
        if (u->set) {
            int n = undo_set(e, u);
            left += n;
            if (n) stuck = lost = 1;
            continue;
        }
        /* With a file not put back, the saved copy of a first original may
           be the only one there is. */
        if (lost && u->kind == S9X_U_FILE && !u->data && is_saved(e, u->path)) {
            s9x_name(e, "The original of a file that could not be put back stays in: ", u->path);
            left++;
            undo_free(e->sys, u);
            continue;
        }
        /* A set that could not be put back: the queue and the staged
           copies it was being replaced from still finish it at the next
           start, whole, so they stay. */
        if (stuck && u->kind == S9X_U_FILE && (is_wininit(e, u->path) || queued_from(e, u->path))) {
            left++;
            undo_free(e->sys, u);
            continue;
        }
        if (u->kind == S9X_U_FILE && is_wininit(e, u->path)) {
            rc = s9x_wininit_publish(e->sys, e->env->windir, u->data, u->len);
            if (rc != S9X_OK) s9x_name(e, "Not undone: file ", u->path);
        } else if (u->kind == S9X_U_TREE) {
            rc = u->path ? s9x_undo_class(e, u) : s9x_tree_restore(e->sys, &u->tree);
            if (rc == S9X_ABSENT) rc = S9X_OK;
            if (rc != S9X_OK) s9x_name(e, "Not undone: registry key ", u->tree.key);
        } else if (u->data) {
            /* A file Setup published comes back the same way, so a stop
               during rollback leaves it whole too (record 0033 6.2). */
            rc = s9x_safe_body(u->data, u->len, &body) ?
                 s9x_write_safe(e->sys, u->path, u->data, u->len) :
                 s9x_replace(e, u->path, u->data, u->len) ? S9X_OK : S9X_FAIL;
            if (rc != S9X_OK) {
                lost = 1;
                s9x_name(e, "Not undone: file ", u->path);
            }
        } else if (u->hex[0] && !s9x_file_matches(e, u->path, u->hex)) {
            rc = S9X_OK; /* gone, or someone else's bytes by now */
        } else {
            /* A queued rename to or from the file goes first: it must not
               run at the next start with the file gone. */
            rc = unqueue(e, u->path) ? delete_file(e, u->path) : S9X_FAIL;
            if (rc == S9X_ABSENT) rc = S9X_OK;
            if (rc == S9X_INUSE) {
                rc = s9x_wininit_add(e->sys, e->env->windir, "NUL", u->path);
                if (rc == S9X_OK) e->out.restart = 1;
            }
            if (rc != S9X_OK) s9x_name(e, "Not undone: file ", u->path);
        }
        if (rc != S9X_OK) left++;
        undo_free(e->sys, u);
    }
    return left;
}

void s9x_undo_forget(struct s9x_eng *e)
{
    while (e->undo) {
        struct s9x_undo *u = e->undo;
        e->undo = u->next;
        undo_free(e->sys, u);
    }
}

/* Write-ahead (record 0033 section 6.2): while a run is applying or
   removing, the record names an object's recovery information (a file's
   first original, the hash in place and the one being placed; a device's
   prior binding and INF) before the change, and what earlier steps
   settled, so a stop between the two leaves a record a rerun or the
   remover can act on. Before the phase is written the record on disk is
   still the earlier run's, which the step reads as it was. */
int s9x_rec_ahead(struct s9x_eng *e)
{
    if (!e->rec.phase || (!s9x_ieq(e->rec.phase, "applying") && !s9x_ieq(e->rec.phase, "removing")))
        return 1;
    return s9x_rec_write(e->sys, e->recpath, &e->rec) == S9X_OK;
}

/* ---- versions and hashes ---- */

int s9x_version_of(struct s9x_eng *e, const char *path, unsigned long *ms, unsigned long *ls)
{
    static const char *const ne_names[][2] = {
        { "RDCMOU.DRV", "RDC WinHID mouse driver" },
        { "RDCWHL.EXE", "RDC WinHID wheel helper" }
    };
    unsigned i;
    int rc = e->sys->file_version(e->sys->ctx, path, ms, ls);

    if (rc == S9X_OK) return 1;
    for (i = 0; i < 2; i++) {
        if (s9x_ieq(s9x_base(path), ne_names[i][0])) {
            char *data;
            unsigned long len;
            int ok;
            if (s9x_read(e->sys, path, &data, &len) != S9X_OK) return 0;
            ok = s9x_ne_version((const unsigned char *)data, len, ne_names[i][1], ms, ls);
            s9x_free(e->sys, data);
            return ok;
        }
    }
    return 0;
}

int s9x_file_matches(struct s9x_eng *e, const char *path, const char *hex)
{
    char live[65];
    return hex && s9x_hash_file(e->sys, path, live) == S9X_OK && s9x_ieq(live, hex);
}

/* 1 when a is newer than b, both known. */
static int newer(unsigned long ams, unsigned long als, unsigned long bms, unsigned long bls)
{
    return ams > bms || (ams == bms && als > bls);
}

static int set_version(struct s9x_eng *e, struct s9x_obj *o, const char *path)
{
    unsigned long ms, ls;
    struct s9x_buf b;
    if (!s9x_version_of(e, path, &ms, &ls)) return s9x_set(e->sys, &o->version, 0);
    s9x_buf_init(&b, e->sys);
    s9x_buf_hex(&b, ms, 8);
    s9x_buf_add(&b, ".", 1);
    s9x_buf_hex(&b, ls, 8);
    if (b.failed) {
        s9x_buf_free(&b);
        return 0;
    }
    s9x_free(e->sys, o->version);
    o->version = s9x_buf_take(&b);
    return o->version != 0;
}

/* WININIT.INI [rename] holds exactly the line dst=src: 1 yes, 0 no,
   -1 unreadable. */
int s9x_wininit_has(struct s9x_eng *e, const char *dst, const char *src)
{
    char k[S9X_PATH], v[S9X_PATH];
    unsigned long off = 0;
    int rc;
    while ((rc = s9x_wininit_next(e->sys, e->env->windir, &off, k, v, sizeof(k))) == 1)
        if (s9x_ieq(k, dst) && s9x_ieq(v, src)) return 1;
    return rc;
}

/* Try i of a staging name beside dst: NAME.~XT for NAME.EXT at -1 (one
   name a deferred copy always had), then NAME.~00 to NAME.~99. */
static int stage_name(const char *dst, int i, char *out, unsigned size)
{
    const char *b = s9x_base(dst), *dot = 0, *p;
    unsigned long n;

    for (p = b; *p; p++)
        if (*p == '.') dot = p;
    n = dot ? (unsigned long)(dot - dst) : s9x_len(dst);
    if (n + 5 > size) return 0;
    s9x_mcopy(out, dst, n);
    out[n] = '.';
    out[n + 1] = '~';
    out[n + 4] = 0;
    if (i < 0) {
        out[n + 2] = dot && dot[1] ? dot[1] : 'X';
        out[n + 3] = dot && dot[1] && dot[2] ? dot[2] : 'X';
    } else {
        out[n + 2] = (char)('0' + i / 10);
        out[n + 3] = (char)('0' + i % 10);
    }
    return 1;
}

/* The staging copies of dst that hold no byte: a power cut leaves a name
   whose contents never reached the disk. One with bytes stays. */
void s9x_drop_empty_stages(struct s9x_eng *e, const char *dst)
{
    char name[S9X_PATH];
    unsigned long size;
    int i;
    for (i = -1; i < 100; i++)
        if (stage_name(dst, i, name, sizeof(name)) &&
            e->sys->file_size(e->sys->ctx, name, &size) == S9X_OK && !size)
            (void)e->sys->file_delete(e->sys->ctx, name);
}

/* A free staging name, with no record object and no journal entry. */
static int stage_free(struct s9x_eng *e, const char *dst, char *out, unsigned size)
{
    int i, rc;
    for (i = -1; i < 100; i++) {
        if (!stage_name(dst, i, out, size)) return 0;
        rc = e->sys->file_create_new(e->sys->ctx, out);
        if (rc == S9X_OK) return 1;
        if (rc != S9X_EXISTS) return 0;
    }
    return 0;
}

/* The staging file for dst, created exclusively so it is never a file
   someone else has there. The record names it (o->pending, with o) before
   it is created, so a stop leaves no staged copy the remover does not
   know of; journalled as absent: rollback deletes it. Setup's own folder
   holds nobody else's files, so there one name serves and what a stop
   left under it goes. */
static int stage_new(struct s9x_eng *e, struct s9x_obj *o, const char *dst, char *out,
                     unsigned size)
{
    int i, rc;

    for (i = -1; i < 100; i++) {
        unsigned long sz;
        if (!stage_name(dst, i, out, size)) return 0;
        if (own_folder(e, dst)) {
            rc = e->sys->file_delete(e->sys->ctx, out);
            if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
        }
        rc = e->sys->file_size(e->sys->ctx, out, &sz);
        if (rc == S9X_OK) continue;
        if (rc != S9X_ABSENT) return 0;
        if (o && (!s9x_set(e->sys, &o->pending, out) || !s9x_rec_ahead(e))) return 0;
        rc = e->sys->file_create_new(e->sys->ctx, out);
        if (rc == S9X_EXISTS) continue;
        if (rc != S9X_OK) return 0;
        if (!undo_absent(e, out)) {
            e->sys->file_delete(e->sys->ctx, out);
            return 0;
        }
        return 1;
    }
    return 0;
}

/* Applies the staged replacements together (record 0033 section 6.2).
   Every one is whole in its staged copy; one save of WININIT.INI queues
   them all, and only then is a live file written. A stop while they are
   written is finished by Windows at the next start, which copies every
   staged file into place before it loads a driver, so it starts with the
   old set or the new one. With every live file read back whole the lines
   go in one save, then the staged copies. A file Windows holds open
   keeps its line and is replaced at the next start. */
int s9x_swap_commit(struct s9x_eng *e)
{
    const char *dst[S9X_MAX_SWAP], *src[S9X_MAX_SWAP];
    unsigned i, n = e->swap_count, k = 0, set = ++e->swap_sets;
    int ok = 1;

    e->swap_count = 0;
    e->swap_open = 0;
    if (!n) return 1;
    for (i = 0; i < n; i++) {
        dst[i] = e->swap[i].dst;
        src[i] = e->swap[i].tmp;
        /* Newer than the staged copy's entry: rollback puts the live file
           back while the staged one can still finish it. */
        if (!s9x_undo_file(e, e->swap[i].dst)) return 0;
        e->undo->set = set;
    }
    if (s9x_wininit_edit(e->sys, e->env->windir, 0, 0, 0, dst, src, n) != S9X_OK) return 0;
    for (i = 0; ok && i < n; i++) {
        struct s9x_swap *w = &e->swap[i];
        /* Nor does an original come back over a driver file that such an INF names. */
        int rc = e->restoring && e->inf_waits && ends_in(w->dst, ".SYS")
                     ? S9X_INUSE : e->sys->file_copy(e->sys->ctx, w->tmp, w->dst);
        w->later = rc == S9X_INUSE;
        if (w->later) {
            e->out.restart = 1;
            if (ends_in(w->dst, ".INF")) e->inf_waits = 1;
        } else ok = rc == S9X_OK && s9x_file_matches(e, w->dst, w->hex);
    }
    if (!ok) return 0;
    for (i = 0; i < n; i++)
        if (!e->swap[i].later) {
            dst[k] = e->swap[i].dst;
            src[k++] = e->swap[i].tmp;
        }
    if (k && s9x_wininit_edit(e->sys, e->env->windir, dst, src, k, 0, 0, 0) != S9X_OK) return 0;
    for (i = 0; i < n; i++) {
        struct s9x_swap *w = &e->swap[i];
        if (w->later) continue;
        if (e->sys->file_delete(e->sys->ctx, w->tmp) != S9X_OK ||
            !s9x_set(e->sys, &w->o->pending, 0) || !s9x_set(e->sys, &w->o->live_sha, 0))
            return 0;
    }
    return 1;
}

/* A file of Setup's own folder, which Windows loads nothing from while
   it starts: the staged copy is whole before the old file goes, and it
   takes the name. A stop leaves the old file, the new one or none, never
   part of one, so a rerun places it again. */
static int swap_own(struct s9x_eng *e, const char *tmp, const char *dst)
{
    int rc = e->sys->file_delete(e->sys->ctx, dst);
    if (rc == S9X_INUSE) return S9X_INUSE;
    if (rc != S9X_OK && rc != S9X_ABSENT) return S9X_FAIL;
    return e->sys->file_rename(e->sys->ctx, tmp, dst) == S9X_OK ? S9X_OK : S9X_FAIL;
}

/* Stages src, whose hash is hex, for dst and applies it, at once or with
   the open set (s9x_swap_open). *later: the bytes are not in place yet,
   and the record keeps o->pending and o->live_sha. */
static int swap_file(struct s9x_eng *e, const char *src, const char *dst,
                     const char *hex, struct s9x_obj *o, int *later)
{
    struct s9x_swap *w;

    *later = 0;
    if (e->swap_count == S9X_MAX_SWAP) return 0;
    w = &e->swap[e->swap_count];
    if (!s9x_copy(w->dst, sizeof(w->dst), dst) || !s9x_copy(w->hex, sizeof(w->hex), hex) ||
        !stage_new(e, o, dst, w->tmp, sizeof(w->tmp)) ||
        e->sys->file_copy(e->sys->ctx, src, w->tmp) != S9X_OK || !s9x_file_matches(e, w->tmp, hex))
        return 0;
    w->o = o;
    w->later = 0;
    if (own_folder(e, dst)) {
        int rc = s9x_undo_file(e, dst) ? swap_own(e, w->tmp, dst) : S9X_FAIL;
        if (rc == S9X_OK) return s9x_set(e->sys, &o->pending, 0);
        if (rc != S9X_INUSE || s9x_wininit_add(e->sys, e->env->windir, dst, w->tmp) != S9X_OK)
            return 0;
        *later = 1;
        e->out.restart = 1;
        return 1;
    }
    e->swap_count++;
    if (e->swap_open) {
        *later = 1;
        return 1;
    }
    if (!s9x_swap_commit(e)) return 0;
    *later = w->later;
    return 1;
}

/* The files placed until s9x_swap_commit are applied as one set. */
void s9x_swap_open(struct s9x_eng *e)
{
    e->swap_count = 0;
    e->swap_open = 1;
}

/* One file of put_set: its bytes, or NULL data to delete it. */
struct put {
    const char *path, *data;
    unsigned long len;
    char tmp[S9X_PATH], hex[65];
    int todo, later;
};

/* Files put in place together the same way, with no record object: every
   file staged whole, then one save of WININIT.INI that takes back what is
   queued for them and queues these bytes (NUL for a deletion), and only
   then the live files. When a live file could not be written its line
   stays, so the next start finishes the set. */
static int put_set(struct s9x_eng *e, struct put *v, unsigned n)
{
    const char *ddst[2 * S9X_MAX_SWAP], *dsrc[2 * S9X_MAX_SWAP];
    const char *adst[S9X_MAX_SWAP], *asrc[S9X_MAX_SWAP];
    unsigned i, na = 0, nd = 0;
    int ok = 1, staged = 1;

    for (i = 0; i < n; i++) v[i].todo = v[i].later = 0;
    for (i = 0; staged && i < n; i++) {
        struct put *p = &v[i];
        unsigned long sz;
        if (!p->data) {
            p->todo = e->sys->file_size(e->sys->ctx, p->path, &sz) != S9X_ABSENT;
            continue;
        }
        s9x_hash_mem(p->data, p->len, p->hex);
        if (s9x_file_matches(e, p->path, p->hex)) continue;
        if (!stage_free(e, p->path, p->tmp, sizeof(p->tmp))) {
            staged = 0;
            break;
        }
        p->todo = 1;
        staged = e->sys->file_write(e->sys->ctx, p->tmp, p->data, p->len) == S9X_OK &&
                 s9x_file_matches(e, p->tmp, p->hex);
    }
    for (i = 0; i < n; i++) {
        ddst[nd] = v[i].path;
        dsrc[nd++] = 0;
        ddst[nd] = "NUL";
        dsrc[nd++] = v[i].path;
        if (!v[i].todo) continue;
        adst[na] = v[i].data ? v[i].path : "NUL";
        asrc[na++] = v[i].data ? v[i].tmp : v[i].path;
    }
    if (!staged || s9x_wininit_edit(e->sys, e->env->windir, ddst, dsrc, nd, adst, asrc, na) != S9X_OK) {
        for (i = 0; i < n; i++)
            if (v[i].todo && v[i].data) e->sys->file_delete(e->sys->ctx, v[i].tmp);
        return 0;
    }
    if (!na) return 1;
    for (i = 0; i < n; i++) {
        struct put *p = &v[i];
        int rc;
        if (!p->todo) continue;
        rc = p->data ? e->sys->file_copy(e->sys->ctx, p->tmp, p->path)
                     : delete_file(e, p->path);
        if (rc == S9X_OK && p->data && !s9x_file_matches(e, p->path, p->hex)) rc = S9X_FAIL;
        if (rc == S9X_OK) continue;
        p->later = 1;
        e->out.restart = 1;
        if (rc != S9X_INUSE) ok = 0;
    }
    /* A line goes once its file is whole; one left finishes its file. */
    for (i = nd = 0; i < n; i++) {
        if (!v[i].todo || v[i].later) continue;
        ddst[nd] = v[i].data ? v[i].path : "NUL";
        dsrc[nd++] = v[i].data ? v[i].tmp : v[i].path;
    }
    if (nd && s9x_wininit_edit(e->sys, e->env->windir, ddst, dsrc, nd, 0, 0, 0) != S9X_OK) return 0;
    for (i = 0; i < n; i++)
        if (v[i].todo && !v[i].later && v[i].data) e->sys->file_delete(e->sys->ctx, v[i].tmp);
    return ok;
}

/* path gets these bytes: SYSTEM.INI, WIN.INI, and any file rollback puts
   back on its own. */
int s9x_replace(struct s9x_eng *e, const char *path, const char *data, unsigned long len)
{
    struct put p;
    int rc;

    p.path = path;
    p.data = data;
    p.len = len;
    if (!own_folder(e, path)) return put_set(e, &p, 1);
    s9x_hash_mem(data, len, p.hex);
    if (s9x_file_matches(e, path, p.hex)) return s9x_wininit_drop(e->sys, e->env->windir, path, 0) == S9X_OK;
    if (!stage_free(e, path, p.tmp, sizeof(p.tmp))) return 0;
    if (e->sys->file_write(e->sys->ctx, p.tmp, data, len) != S9X_OK ||
        !s9x_file_matches(e, p.tmp, p.hex)) {
        e->sys->file_delete(e->sys->ctx, p.tmp);
        return 0;
    }
    rc = swap_own(e, p.tmp, path);
    if (rc == S9X_OK) return 1;
    if (rc != S9X_INUSE || s9x_wininit_add(e->sys, e->env->windir, path, p.tmp) != S9X_OK) return 0;
    e->out.restart = 1;
    return 1;
}

/* The entries of one s9x_swap_commit, first of them off the journal
   already: they lie together there. Returns the count not undone. */
static int undo_set(struct s9x_eng *e, struct s9x_undo *u)
{
    struct s9x_undo *v[S9X_MAX_SWAP];
    struct put p[S9X_MAX_SWAP];
    unsigned n = 0, i;
    int ok;

    v[n++] = u;
    while (e->undo && e->undo->set == u->set && n < S9X_MAX_SWAP) {
        v[n++] = e->undo;
        e->undo = e->undo->next;
    }
    for (i = 0; i < n; i++) {
        p[i].path = v[i]->path;
        p[i].data = v[i]->data;
        p[i].len = v[i]->len;
    }
    ok = put_set(e, p, n);
    for (i = 0; i < n; i++) {
        if (!ok) s9x_name(e, "Not undone: file ", v[i]->path);
        undo_free(e->sys, v[i]);
    }
    return ok ? 0 : (int)n;
}

/* Takes back a deferred replacement not yet run: only a staged copy that
   still holds the bytes Setup staged and whose exact [rename] line is
   still queued. Returns 1 when nothing of it is left queued. */
static int cancel_pending(struct s9x_eng *e, struct s9x_obj *o)
{
    char wininit[S9X_PATH];
    unsigned long sz;
    int rc, queued;

    if (!o->pending || s9x_ieq(o->pending, "manual")) return 1;
    rc = e->sys->file_size(e->sys->ctx, o->pending, &sz);
    if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    queued = s9x_wininit_has(e, o->path, o->pending);
    if (queued < 0) return 0;
    /* sha for a deferred replacement, the first original for a deferred
       restore during an earlier removal. */
    if (rc == S9X_ABSENT || (!s9x_file_matches(e, o->pending, o->sha) &&
                             !s9x_file_matches(e, o->pending, o->original_sha))) {
        if (queued && rc == S9X_OK) {
            /* Someone else's bytes would still be renamed into place. */
            s9x_name(e, "Kept (staged copy changed; its rename is still queued): ", o->pending);
            return 0;
        }
        if (rc == S9X_OK) s9x_name(e, "Left (not Setup's staged copy): ", o->pending);
        if (queued) {
            /* The staged copy is gone, so its line renames nothing. */
            if (!s9x_join(wininit, sizeof(wininit), e->env->windir, "WININIT.INI") ||
                !s9x_undo_file(e, wininit) ||
                s9x_wininit_drop(e->sys, e->env->windir, o->path, o->pending) != S9X_OK)
                return 0;
        }
        return s9x_set(e->sys, &o->pending, 0);
    }
    /* With no line queued (a stop after the line was dropped) the copy
       renames nothing; the record named it before it was created and it
       holds the staged bytes, so it is Setup's and goes too. */
    if (queued &&
        (!s9x_join(wininit, sizeof(wininit), e->env->windir, "WININIT.INI") ||
         !s9x_undo_file(e, wininit) ||
         s9x_wininit_drop(e->sys, e->env->windir, o->path, o->pending) != S9X_OK))
        return 0;
    if (!s9x_undo_file(e, o->pending) || !s9x_delete_or_defer(e, o->pending)) return 0;
    e->out.changed = 1;
    /* The bytes in place are again the ones sha replaced, unless the run
       stopped after it had put sha's there. */
    if (o->live_sha && !s9x_file_matches(e, o->path, o->sha)) {
        char *t = o->sha;
        o->sha = o->live_sha;
        o->live_sha = t;
    }
    return s9x_set(e->sys, &o->pending, 0) && s9x_set(e->sys, &o->live_sha, 0);
}

/* The save name for a destination's first original: one saved copy per
   destination path, the name with a serial so two files of one name in
   different folders do not collide. */
static int save_name(struct s9x_eng *e, const char *dst, char *path)
{
    char name[S9X_PATH];
    unsigned i;

    if (e->sys->make_dir(e->sys->ctx, e->savedir) != S9X_OK) return 0;
    for (i = 0; i < 1000; i++) {
        struct s9x_buf b;
        unsigned long sz;
        s9x_buf_init(&b, e->sys);
        s9x_buf_dec(&b, i);
        s9x_buf_add(&b, "_", 1);
        s9x_buf_str(&b, s9x_base(dst));
        if (b.failed || !s9x_copy(name, sizeof(name), b.data) ||
            !s9x_join(path, S9X_PATH, e->savedir, name)) {
            s9x_buf_free(&b);
            return 0;
        }
        s9x_buf_free(&b);
        if (e->sys->file_size(e->sys->ctx, path, &sz) == S9X_ABSENT) return 1;
    }
    return 0;
}

/* Sets what the object will hold and writes it ahead of the change:
   sha the bytes being placed, live_sha the bytes there now (NULL when
   the destination is absent). */
static int prepare(struct s9x_eng *e, struct s9x_obj *o, const char *component,
                   const char *src, const char *kit, const char *live)
{
    return s9x_set(e->sys, &o->live_sha, live) && s9x_set(e->sys, &o->sha, kit) &&
           s9x_set(e->sys, &o->component, component) && set_version(e, o, src) &&
           s9x_rec_ahead(e);
}

/* The hash of an empty file. */
#define EMPTY_SHA "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"

/* 1 when live is bytes the record says Setup put there or is replacing,
   or none: a file Setup deleted can be back, empty, after a power cut. */
static int recorded(const struct s9x_obj *o, const char *live)
{
    return s9x_ieq(live, EMPTY_SHA) || (o->sha && s9x_ieq(live, o->sha)) || (o->live_sha && s9x_ieq(live, o->live_sha));
}

/* 1 when a run that did not end was replacing this file: bytes there that
   the record does not name are then most likely what the stop left of a
   write. Someone's later file cannot be told from that, so Setup goes on
   only with a copy of them (keep_copy). Asked before cancel_pending, which
   clears both. */
static int unfinished(const struct s9x_eng *e, const struct s9x_obj *o)
{
    return e->stopped && ((o->pending && !s9x_ieq(o->pending, "manual")) || o->live_sha);
}

/* A copy in RDCHID\SAVE of the bytes at path, whose hash is live, before
   Setup replaces or deletes them. No row names it, so nothing of Setup's
   deletes it; the message does. Not journalled either: after a rollback a
   stop can still leave a record that takes the bytes at path for Setup's.
   Nobody else's files are in Setup's own folder. 0: no copy, the file is
   to stay as it is. */
static int keep_copy(struct s9x_eng *e, const char *path, const char *live)
{
    char save[S9X_PATH];
    int named;

    if (own_folder(e, path)) return 1;
    named = save_name(e, path, save);
    if (!named || e->sys->file_copy(e->sys->ctx, path, save) != S9X_OK ||
        !s9x_file_matches(e, save, live)) {
        if (named) e->sys->file_delete(e->sys->ctx, save); /* part of a copy */
        s9x_name(e, "No copy could be made, so it stays: ", path);
        e->out.pending = 1;
        return 0;
    }
    s9x_name(e, "Not finished by a stopped Setup, or changed since: ", path);
    s9x_name(e, "A copy of it is kept as: ", save);
    return 1;
}

int s9x_place_file(struct s9x_eng *e, const char *component, const char *src,
                   const char *dst, int policy)
{
    char kit[65], live[65], save[S9X_PATH];
    struct s9x_obj *o = s9x_rec_find(&e->rec, S9X_OBJ_FILE, dst);
    int rc, later = 0, broken = o && unfinished(e, o);
    unsigned long kms = 0, kls = 0, lms = 0, lls = 0;
    int kv, lv;

    if (s9x_hash_file(e->sys, src, kit) != S9X_OK) return S9X_PLACE_FAILED;
    /* A replacement an earlier run queued is taken back first: this run
       places the file itself, and two queued renames would race. */
    if (o && o->pending && !cancel_pending(e, o)) return S9X_PLACE_FAILED;
    rc = s9x_hash_file(e->sys, dst, live);
    if (rc != S9X_OK && rc != S9X_ABSENT) return S9X_PLACE_FAILED;
    /* Nobody's original: one Setup deleted, back after a power cut. */
    if (!o && rc == S9X_OK && s9x_ieq(live, EMPTY_SHA)) rc = S9X_ABSENT;
    kv = s9x_version_of(e, src, &kms, &kls);

    if (rc == S9X_ABSENT) {
        int fresh = !o;
        if (!o) o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_FILE, dst);
        if (!o) return S9X_PLACE_FAILED;
        if (fresh) o->original_absent = 1;
        o->run = 1;
        if (!prepare(e, o, component, src, kit, 0) || !swap_file(e, src, dst, kit, o, &later))
            return S9X_PLACE_FAILED;
    } else if (s9x_ieq(live, kit)) {
        s9x_logf(e->sys, "Kept (already the same file): ", dst, 0);
        /* The package's bytes are not claimed, except in Setup's own
           folder: there only a run that stopped before its record was
           written put them (record 0033 section 6.2). */
        if (!o && !own_folder(e, dst)) return S9X_KEPT_SAME;
        if (!o) {
            if (!(o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_FILE, dst))) return S9X_PLACE_FAILED;
            o->original_absent = 1;
        }
        o->run = 1;
        if (!prepare(e, o, component, src, kit, 0)) return S9X_PLACE_FAILED;
    } else if (o && (recorded(o, live) || broken)) {
        broken = !recorded(o, live);
        /* What is left of a broken file says nothing about its version; a
           bus file that reads as a newer one is the platform's. */
        lv = (!broken || policy == S9X_FOREIGN_KEEP) && s9x_version_of(e, dst, &lms, &lls);
        if (kv && lv && newer(lms, lls, kms, kls)) return S9X_KEPT_NEWER;
        if (broken && !keep_copy(e, dst, live)) return S9X_KEPT_FOREIGN;
        o->run = 1;
        /* A run stopped between writing the record ahead and saving the
           first original: the original is still in place, saved now. */
        if (o->original && o->original_sha && s9x_ieq(live, o->original_sha) &&
            !s9x_file_matches(e, o->original, o->original_sha) &&
            (!s9x_undo_file(e, o->original) ||
             e->sys->file_copy(e->sys->ctx, dst, o->original) != S9X_OK ||
             !s9x_file_matches(e, o->original, o->original_sha)))
            return S9X_PLACE_FAILED;
        if (!prepare(e, o, component, src, kit, live) || !swap_file(e, src, dst, kit, o, &later))
            return S9X_PLACE_FAILED;
    } else {
        lv = s9x_version_of(e, dst, &lms, &lls);
        if (kv && lv && newer(lms, lls, kms, kls)) return S9X_KEPT_NEWER;
        /* A recorded file someone changed since is a later change of
           theirs (record 0011 section 3.3); a bus file is never claimed. */
        if (o || policy == S9X_FOREIGN_KEEP) return S9X_KEPT_FOREIGN;
        o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_FILE, dst);
        if (!o) return S9X_PLACE_FAILED;
        o->run = 1;
        /* The record names the saved copy before it is made: a stop then
           leaves the original in place, which live_sha recognises. */
        if (!save_name(e, dst, save) || !s9x_set(e->sys, &o->original, save) ||
            !s9x_set(e->sys, &o->original_sha, live) ||
            !prepare(e, o, component, src, kit, live) || !s9x_undo_file(e, save) ||
            e->sys->file_copy(e->sys->ctx, dst, save) != S9X_OK ||
            !s9x_file_matches(e, save, live) || !swap_file(e, src, dst, kit, o, &later))
            return S9X_PLACE_FAILED;
    }
    if (!later && (!s9x_set(e->sys, &o->pending, 0) || !s9x_set(e->sys, &o->live_sha, 0)))
        return S9X_PLACE_FAILED;
    e->out.changed = 1;
    return later ? S9X_PLACED_LATER : S9X_PLACED;
}

/* A file of Setup's own making in RDCHID, recorded before it is written: a
   stop then leaves bytes the next run or the removal knows for Setup's. */
int s9x_write_own(struct s9x_eng *e, const char *component, const char *path,
                  const char *data, unsigned long len)
{
    char hex[65], live[65];
    struct s9x_obj *o = s9x_rec_find(&e->rec, S9X_OBJ_FILE, path);
    int rc = s9x_hash_file(e->sys, path, live);

    if (!own_folder(e, path) || (rc != S9X_OK && rc != S9X_ABSENT)) return 0;
    if (rc == S9X_ABSENT) s9x_copy(live, sizeof(live), EMPTY_SHA);
    s9x_hash_mem(data, len, hex);
    if (!o) {
        if (!(o = s9x_rec_add(e->sys, &e->rec, S9X_OBJ_FILE, path))) return 0;
        o->original_absent = 1;
    }
    o->run = 1;
    if (!s9x_set(e->sys, &o->live_sha, live) || !s9x_set(e->sys, &o->sha, hex) ||
        !s9x_set(e->sys, &o->component, component) || !s9x_rec_ahead(e))
        return 0;
    if (!s9x_ieq(live, hex) &&
        (!s9x_undo_file(e, path) || e->sys->file_write(e->sys->ctx, path, data, len) != S9X_OK ||
         !s9x_file_matches(e, path, hex)))
        return 0;
    return s9x_set(e->sys, &o->live_sha, 0);
}

int s9x_delete_or_defer(struct s9x_eng *e, const char *path)
{
    int rc = delete_file(e, path);
    if (rc == S9X_OK || rc == S9X_ABSENT) return 1;
    if (rc != S9X_INUSE) return 0;
    {
        char wininit[S9X_PATH];
        if (!s9x_join(wininit, sizeof(wininit), e->env->windir, "WININIT.INI") ||
            !s9x_undo_file(e, wininit))
            return 0;
    }
    if (s9x_wininit_add(e->sys, e->env->windir, "NUL", path) != S9X_OK) return 0;
    e->out.restart = 1;
    return 1;
}

/* Copies the saved first original back over path. */
static int restore_original(struct s9x_eng *e, struct s9x_obj *o)
{
    char hex[65];
    int later = 0, ok;

    if (!s9x_file_matches(e, o->original, o->original_sha)) {
        s9x_name(e, "Kept (saved original changed): ", o->path);
        return 0;
    }
    s9x_copy(hex, sizeof(hex), o->original_sha);
    e->restoring = 1;
    ok = swap_file(e, o->original, o->path, hex, o, &later);
    e->restoring = 0;
    return ok;
}

/* A step of a removal did not finish: the file is someone else's now
   when its live bytes are none the record names, else still Setup's. */
static enum s9x_rem not_settled(struct s9x_eng *e, struct s9x_obj *o, int broken)
{
    char live[65];
    return s9x_hash_file(e->sys, o->path, live) == S9X_OK && !broken && !recorded(o, live) ? S9X_REM_FOREIGN
                                                                               : S9X_REM_FAILED;
}

/* Removal (record 0033 section 8): only a file whose live hash is still
   one the record names; its saved first original comes back. A
   replacement still queued in WININIT.INI is taken back first, so the
   file in place is Setup's previous one or the original, both of which
   live_sha names. Settled: removed, restored or nothing to do; foreign:
   changed by someone else, named and left; failed: still Setup's, so
   the row stays for the retry. */
enum s9x_rem s9x_remove_owned_file(struct s9x_eng *e, struct s9x_obj *o)
{
    char live[65];
    int rc, broken = unfinished(e, o);

    if (o->pending && !cancel_pending(e, o)) return not_settled(e, o, broken);
    rc = s9x_hash_file(e->sys, o->path, live);
    if (rc == S9X_ABSENT) {
        /* An absent bus file: nothing to do, nothing written (record
           0019 section 4). */
        if (s9x_ieq(o->component, "i2c")) return S9X_REM_SETTLED;
        if (o->original && !o->original_absent) {
            /* Ours was removed by someone; the original still comes back. */
            if (!restore_original(e, o)) return S9X_REM_FAILED;
            e->out.changed = 1;
        }
        return S9X_REM_SETTLED;
    }
    if (rc != S9X_OK) {
        s9x_name(e, "Could not read: ", o->path);
        return S9X_REM_FAILED;
    }
    /* The first original in place: a stop before the replacement, or
       after a restore whose removal stopped before the record was
       written again. */
    if (o->original && o->original_sha && s9x_ieq(live, o->original_sha)) return S9X_REM_SETTLED;
    /* With the saved original gone as well nothing can take its place. */
    if (!recorded(o, live) && (!broken || (o->original && !s9x_file_matches(e, o->original, o->original_sha)))) {
        s9x_name(e, "Kept (changed since Setup placed it): ", o->path);
        return S9X_REM_FOREIGN;
    }
    if (!recorded(o, live) && !keep_copy(e, o->path, live)) return S9X_REM_FOREIGN;
    if (o->original) {
        if (!restore_original(e, o)) return not_settled(e, o, broken);
    } else if (!s9x_undo_file(e, o->path) || !s9x_delete_or_defer(e, o->path)) {
        return not_settled(e, o, broken);
    }
    e->out.changed = 1;
    return S9X_REM_SETTLED;
}

/* ---- work still queued for the next start ---- */

/* 1 when path is one of the package's files where Setup puts them. */
static int setup_target(struct s9x_eng *e, const char *path)
{
    const char *base = s9x_base(path);
    unsigned long fl = s9x_len(S9X_FOLDER);
    const char *dirs[7];
    unsigned i, j;

    dirs[0] = e->env->sysdir;
    dirs[1] = e->env->windir;
    dirs[2] = e->infdir;
    dirs[3] = e->infother;
    dirs[4] = e->drvdir;
    dirs[5] = e->instdir;
    dirs[6] = e->pkgdir;
    for (i = 0; i < e->kit.count; i++) {
        const char *rel = e->kit.v[i].rel;
        if (!s9x_ieq(s9x_base(rel), base) ||
            !((s9x_ieqn(rel, S9X_FOLDER, fl) && (rel[fl] == '/' || rel[fl] == '\\')) ||
              (s9x_ieqn(rel, "tools", 5) && (rel[5] == '/' || rel[5] == '\\'))))
            continue;
        for (j = 0; j < 7; j++) {
            char full[S9X_PATH];
            if (s9x_join(full, sizeof(full), dirs[j], base) && s9x_ieq(full, path)) return 1;
        }
    }
    return 0;
}

/* Work WININIT.INI holds for the next start that this run must not plan
   over (record 0033 section 6.2): a replacement of Setup's own that has
   not run (its set is half in place, and taking it back would leave that
   half for a stop to find), SYSTEM.INI or WIN.INI still to be replaced,
   on an install a file of the package a removal or another program still
   deletes, replaces or moves away, or so much of other programs' work that Setup's
   lines might not fit the one sector it can change safely. 1 yes, 0 no,
   -1 unreadable. */
int s9x_queue_clash(struct s9x_eng *e)
{
    char dst[S9X_PATH], src[S9X_PATH], sysini[S9X_PATH], winini[S9X_PATH], wininit[S9X_PATH];
    unsigned long off = 0, used = 0, sz;
    int rc;

    if (!s9x_join(sysini, sizeof(sysini), e->env->windir, "SYSTEM.INI") ||
        !s9x_join(winini, sizeof(winini), e->env->windir, "WIN.INI") ||
        !s9x_join(wininit, sizeof(wininit), e->env->windir, "WININIT.INI"))
        return -1;
    while ((rc = s9x_wininit_next(e->sys, e->env->windir, &off, dst, src, sizeof(dst))) == 1) {
        struct s9x_obj *o = s9x_rec_find(&e->rec, S9X_OBJ_FILE, dst);
        if (s9x_ieq(dst, sysini) || s9x_ieq(dst, winini) || s9x_ieq(src, sysini) || s9x_ieq(src, winini))
            return 1;
        if (!o) o = s9x_rec_find(&e->rec, S9X_OBJ_INF, dst);
        if (o && o->pending && s9x_ieq(o->pending, src)) return 1;
        if (!e->uninstall && (setup_target(e, dst) || setup_target(e, src))) return 1;
        used += s9x_len(dst) + s9x_len(src) + 3;
    }
    if (rc) return rc;
    if (used > S9X_QUEUE_OTHERS) return 1;
    /* Text that is no rename line takes room too. */
    return e->sys->file_size(e->sys->ctx, wininit, &sz) == S9X_OK && used && sz > S9X_SECTOR;
}
