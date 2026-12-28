/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "winstore.h"

static const char *const suffix[RDCH_NAMES] = {
    "RDCHID.INI", "RDCHID.NEW", "RDCHID.RDY", "RDCHID.BAK", "RDCHID.BAD",
    "RDCHID.B00", "RDCHID.B01", "RDCHID.B02", "RDCHID.B03",
    "RDCHXAR\\RDCHID.B00", "RDCHXAR\\RDCHID.B01",
    "RDCHXAR\\RDCHID.B02", "RDCHXAR\\RDCHID.B03"
};

static void path(const struct rdch_winfile *f, const char *name, char *out)
{
    unsigned i;

    for (i = 0; i < f->prefix; ++i)
        *out++ = f->directory[i];
    while ((*out++ = *name++) != 0)
        ;
}

static int batch_name(char *relative, unsigned cross, rdch_u32 batch,
                      const char *base)
{
    const char *prefix = "RDCOLD\\";
    unsigned i;

    if (batch > RDCH_STORE_BATCH_MAX)
        return 0;
    while (*prefix)
        *relative++ = *prefix++;
    *relative++ = cross ? 'X' : 'A';
    for (i = 7; i; --i) {
        relative[i - 1] = (char)('0' + batch % 10);
        batch /= 10;
    }
    relative += 7;
    if (base) {
        *relative++ = '\\';
        while (*base)
            *relative++ = *base++;
    }
    *relative = 0;
    return 1;
}

static int batch_file(enum rdch_recover_name name, rdch_u32 batch, char *relative)
{
    unsigned cross = name >= RDCH_X00;

    return name >= RDCH_B00 && name < RDCH_NAMES &&
           batch_name(relative, cross, batch, suffix[cross ?
                      RDCH_B00 + (name - RDCH_X00) : name]);
}

int rdch_winfile_init(struct rdch_winfile *f, const struct rdch_winapi *api,
                      const char *canonical,
                      const struct rdch_winapi *registry)
{
    unsigned i, prefix, drive;
    const char *base;

    drive = (unsigned char)canonical[0];
    if (drive >= 'a' && drive <= 'z')
        drive -= 'a' - 'A';
    if (drive < 'A' || drive > 'Z' || canonical[1] != ':' ||
        canonical[2] != '\\')
        return 0;
    prefix = 3;
    for (i = 3; canonical[i]; ++i) {
        if (i >= RDCH_WIN_PATH - 1 || canonical[i] == '/' || canonical[i] == ':')
            return 0;
        if (canonical[i] == '\\')
            prefix = i + 1;
    }
    if (prefix + sizeof("RDCOLD\\X9999999\\RDCHID.B00") > RDCH_WIN_PATH)
        return 0;
    base = suffix[RDCH_INI];
    for (i = prefix; *base && canonical[i] == *base; ++i)
        ++base;
    if (*base || canonical[i])
        return 0;
    for (i = 0; i < prefix; ++i)
        f->directory[i] = canonical[i];
    f->directory[prefix] = 0;
    f->api = api;
    f->prefix = prefix;
    f->drive = drive - 'A' + 1;
    f->registry = (void *)registry;
    f->gat = f->probe = f->stage = f->volume = 0;
    f->error = f->major = 0;
    f->win9x = f->shared = f->qualified = f->captured = 0;
    return 1;
}

static enum rdch_store_io_result status(unsigned err)
{
    switch (err) {
    case 0: return RDCH_IO_OK;
    case RDCH_WIN_NOT_FOUND: return RDCH_IO_MISSING;
    case RDCH_WIN_SHARING: return RDCH_IO_BUSY;
    default: return RDCH_IO_ERROR;
    }
}

static unsigned open_named(struct rdch_winfile *f, const char *name,
                           rdch_u32 access, rdch_u32 share, rdch_u32 mode,
                           void **handle)
{
    char full[RDCH_WIN_PATH];

    path(f, name, full);
    return f->api->open_file(full, access, share, mode, handle);
}

static unsigned close_slot(struct rdch_winfile *f, void **slot)
{
    unsigned err = *slot ? f->api->close(*slot) : 0;

    if (!err || err == 6) /* ERROR_INVALID_HANDLE */
        *slot = 0;
    return *slot ? err : 0;
}

static int environment(void *context, struct rdch_store_env *env)
{
    struct rdch_winfile *f = context;
    unsigned major;

    env->route = RDCH_STORE_WIN32;
    env->flags = 0;
    return f->api->version(&f->win9x, &major);
}

static int enter(void *context, const struct rdch_store_env *env)
{
    (void)context;
    return env->route == RDCH_STORE_WIN32;
}

static void leave(void *context)
{
    (void)context;
}

static enum rdch_store_io_result open_gat(void *context)
{
    struct rdch_winfile *f = context;
    if (f->gat)
        return RDCH_IO_BUSY;
    if (!f->api->version(&f->win9x, &f->major))
        return RDCH_IO_ERROR;
    f->error = open_named(f, "RDCHID.GAT", RDCH_WIN_READ | RDCH_WIN_WRITE,
                          0, RDCH_WIN_OPEN_ALWAYS, &f->gat);
    return status(f->error);
}

static struct rdch_store_probe probe_gat(void *context)
{
    struct rdch_winfile *f = context;
    struct rdch_store_probe p;

    p.error = RDCH_WIN_DENIED;
    if (f->gat && !f->probe)
        p.error = open_named(f, "RDCHID.GAT", RDCH_WIN_READ,
                             RDCH_WIN_SHARE_RW, RDCH_WIN_OPEN_EXISTING,
                             &f->probe);
    p.extended = 0;
    p.sharing = p.error == RDCH_WIN_SHARING;
    f->shared = p.sharing;
    return p;
}

static enum rdch_store_io_result close_probe(void *context)
{
    struct rdch_winfile *f = context;

    return status(close_slot(f, &f->probe));
}

static enum rdch_store_io_result close_gat(void *context)
{
    struct rdch_winfile *f = context;
    unsigned probe_error, volume_error, stage_error, gat_error;

    f->shared = f->qualified = f->captured = 0;
    probe_error = close_slot(f, &f->probe);
    stage_error = close_slot(f, &f->stage);
    volume_error = close_slot(f, &f->volume);
    gat_error = probe_error || stage_error || volume_error ?
                0 : close_slot(f, &f->gat);
    return probe_error || stage_error || volume_error || gat_error ?
           RDCH_IO_UNCERTAIN : RDCH_IO_OK;
}

static enum rdch_store_io_result try_mutex(void *context)
{
    struct rdch_winfile *f = context;
    struct rdch_reg_os os;
    enum rdch_reg_terminal result;

    if (!f->registry || !rdch_winreg_os(f->registry, &os))
        return RDCH_IO_ERROR;
    result = rdch_reg_acquire(&f->mutex, &rdch_winreg_ops, f->registry, &os);
    if (result == RDCH_REG_CURRENT)
        return RDCH_IO_OK;
    return result == RDCH_REG_BUSY ? RDCH_IO_BUSY : RDCH_IO_ERROR;
}

static void release_mutex(void *context)
{
    struct rdch_winfile *f = context;

    rdch_reg_release(&f->mutex);
}

static unsigned open_evidence(struct rdch_winfile *f,
    enum rdch_recover_name name, rdch_u32 batch, void **handle)
{
    char relative[sizeof("RDCOLD\\X9999999\\RDCHID.B00")];
    const char *file;
    unsigned err;

    if (batch != RDCH_STORE_LIVE) {
        if (!batch_file(name, batch, relative))
            return RDCH_WIN_DENIED;
        file = relative;
    } else {
        if (name == RDCH_NEW && f->stage) {
            *handle = f->stage;
            return 0;
        }
        file = suffix[name];
    }
    /* Share writes for the canonical flush. Keep delete sharing off
     * so a reader holds its name until the writer can retry rotation. */
    err = open_named(f, file, RDCH_WIN_READ, RDCH_WIN_SHARE_RW,
                     RDCH_WIN_OPEN_EXISTING, handle);
    return err == RDCH_WIN_PATH_NOT_FOUND &&
           (batch != RDCH_STORE_LIVE || name >= RDCH_X00) ?
           RDCH_WIN_NOT_FOUND : err;
}

static unsigned open_reader(struct rdch_winfile *f,
                            enum rdch_recover_name name, void **handle)
{
    unsigned err = open_evidence(f, name, RDCH_STORE_LIVE, handle);

    if (!err && *handle == f->stage)
        err = f->api->seek_file(*handle, 0, 0, 0);
    return err;
}

static unsigned close_reader(struct rdch_winfile *f, void *handle)
{
    return handle == f->stage ? f->api->seek_file(handle, 1, 0, 0) :
                                f->api->close(handle);
}

static unsigned fill(struct rdch_winfile *f, void *handle, char *buf,
                     rdch_u32 cap, rdch_u32 *length)
{
    rdch_u32 got;
    unsigned err;

    *length = 0;
    while (*length < cap) {
        err = f->api->read_file(handle, buf + *length, cap - *length, &got);
        if (!err && got > cap - *length)
            return RDCH_WIN_DENIED;
        if (err || !got)
            return err;
        *length += got;
    }
    return 0;
}

static enum rdch_store_io_result read_open(struct rdch_winfile *f, void *h,
                                          char *buf, rdch_u32 cap,
                                          rdch_u32 *length)
{
    char tail;
    rdch_u32 extra = 0;
    unsigned err, closed;

    err = fill(f, h, buf, cap, length);
    if (!err && *length == cap)
        err = fill(f, h, &tail, 1, &extra);
    closed = close_reader(f, h);
    if (err || closed)
        return RDCH_IO_ERROR;
    return extra ? RDCH_IO_LIMIT : RDCH_IO_OK;
}

static enum rdch_store_io_result read_name(void *context,
    enum rdch_recover_name name, char *buf, rdch_u32 cap, rdch_u32 *length)
{
    struct rdch_winfile *f = context;
    void *handle;
    unsigned err = open_reader(f, name, &handle);

    return err ? status(err) : read_open(f, handle, buf, cap, length);
}

static int equal(const char *a, const char *b, rdch_u32 len)
{
    while (len--)
        if (*a++ != *b++)
            return 0;
    return 1;
}

static enum rdch_recover_compare compare(void *context,
    enum rdch_recover_name a, enum rdch_recover_name b)
{
    struct rdch_winfile *f = context;
    char left[512], right[512];
    rdch_u32 na, nb;
    void *ha, *hb;
    enum rdch_recover_compare result = RDCH_COMPARE_FAILED;
    unsigned ca, cb;

    if (open_reader(f, a, &ha))
        return result;
    if (a == b)
        return close_reader(f, ha) ? RDCH_COMPARE_FAILED : RDCH_IDENTICAL;
    if (open_reader(f, b, &hb)) {
        close_reader(f, ha);
        return result;
    }
    while (!fill(f, ha, left, sizeof(left), &na) &&
           !fill(f, hb, right, sizeof(right), &nb)) {
        if (na != nb || !equal(left, right, na)) {
            result = RDCH_DISTINCT;
            break;
        }
        if (na < sizeof(left)) {
            result = RDCH_IDENTICAL;
            break;
        }
    }
    ca = close_reader(f, ha);
    cb = close_reader(f, hb);
    return ca || cb ? RDCH_COMPARE_FAILED : result;
}

static enum rdch_recover_compare matches(void *context,
    enum rdch_recover_name name, const char *bytes, rdch_u32 len)
{
    struct rdch_winfile *f = context;
    char buf[512];
    rdch_u32 want, got;
    void *h;
    enum rdch_recover_compare result = RDCH_COMPARE_FAILED;

    if (open_reader(f, name, &h))
        return result;
    for (;;) {
        want = len < sizeof(buf) ? len + 1 : sizeof(buf);
        if (fill(f, h, buf, want, &got))
            break;
        if (got > len || !equal(buf, bytes, got)) {
            result = RDCH_DISTINCT;
            break;
        }
        if (got < want) {
            result = len == got ? RDCH_IDENTICAL : RDCH_DISTINCT;
            break;
        }
        bytes += got;
        len -= got;
    }
    return close_reader(f, h) ? RDCH_COMPARE_FAILED : result;
}

static enum rdch_store_io_result size(void *context,
    enum rdch_recover_name name, rdch_u32 batch, rdch_u32 *length)
{
    struct rdch_winfile *f = context;
    void *handle;
    unsigned err = open_evidence(f, name, batch, &handle);

    if (err)
        return status(err);
    err = f->api->seek_file(handle, 1, 0, length);
    if (handle != f->stage && close_reader(f, handle))
        return RDCH_IO_ERROR;
    if (err == RDCH_WIN_TOO_LARGE) {
        *length = 0;
        return RDCH_IO_LIMIT;
    }
    return err ? RDCH_IO_ERROR : RDCH_IO_OK;
}

static enum rdch_store_io_result read_at(void *context,
    enum rdch_recover_name name, rdch_u32 batch, rdch_u32 offset,
    char *bytes, unsigned count)
{
    struct rdch_winfile *f = context;
    void *handle;
    rdch_u32 got = 0;
    unsigned err = open_evidence(f, name, batch, &handle);

    if (err)
        return status(err);
    err = f->api->seek_file(handle, 0, offset, 0);
    if (!err)
        err = fill(f, handle, bytes, count, &got);
    if (close_reader(f, handle) || err || got != count)
        return RDCH_IO_ERROR;
    return RDCH_IO_OK;
}

static enum rdch_store_io_result namespace_flush(struct rdch_winfile *f)
{
    char *volume = f->volume_path;

    f->qualified = 0;
    f->error = 0;
    if (f->win9x)
        f->error = f->api->reset_drive(f->drive);
    else {
        if (!f->volume) {
            const char drive_path[] = "\\\\.\\X:";
            unsigned i;

            for (i = 0; i < sizeof drive_path; ++i)
                volume[i] = drive_path[i];
            volume[4] = (char)('A' + f->drive - 1);
            if (f->major >= 5)
                f->error = f->api->backing_volume ?
                    f->api->backing_volume(f->directory, volume, sizeof f->volume_path) :
                    RDCH_WIN_DENIED;
            if (!f->error)
                f->error = f->api->open_file(volume, RDCH_WIN_WRITE,
                    RDCH_WIN_SHARE_RW, RDCH_WIN_OPEN_EXISTING, &f->volume);
        }
        if (!f->error)
            f->error = f->api->flush_file(f->volume);
    }
    f->qualified = !f->error;
    return f->error ? RDCH_IO_UNCERTAIN : RDCH_IO_OK;
}

static enum rdch_store_io_result barrier(void *context)
{
    struct rdch_winfile *f = context;

    return f->shared ? namespace_flush(f) : RDCH_IO_ERROR;
}

static enum rdch_store_io_result create_new(void *context)
{
    struct rdch_winfile *f = context;

    if (!f->qualified || !f->shared || f->stage)
        return RDCH_IO_ERROR;
    return status(open_named(f, suffix[RDCH_NEW], RDCH_WIN_READ | RDCH_WIN_WRITE, 0,
                             RDCH_WIN_CREATE_NEW, &f->stage));
}

static int write_all(struct rdch_winfile *f, void *handle,
                     const void *bytes, rdch_u32 len)
{
    rdch_u32 written;

    return !f->api->write_file(handle, bytes, len, &written) && written == len;
}

static enum rdch_store_io_result write_new(void *context,
                                          const char *bytes, rdch_u32 len)
{
    struct rdch_winfile *f = context;

    return f->qualified && f->stage && write_all(f, f->stage, bytes, len) ?
           RDCH_IO_OK : RDCH_IO_UNCERTAIN;
}

static enum rdch_store_io_result flush_named(struct rdch_winfile *f,
                                            const char *name)
{
    void *h;
    unsigned err, closed;

    err = open_named(f, name, RDCH_WIN_WRITE, RDCH_WIN_SHARE_READ,
                     RDCH_WIN_OPEN_EXISTING, &h);
    if (err)
        return status(err);
    err = f->api->flush_file(h);
    closed = f->api->close(h);
    return err || closed ? RDCH_IO_UNCERTAIN : RDCH_IO_OK;
}

static enum rdch_store_io_result flush(void *context, enum rdch_recover_name name)
{
    struct rdch_winfile *f = context;

    if (!f->qualified || !f->shared)
        return RDCH_IO_ERROR;
    if (name == RDCH_NEW && f->stage)
        return f->api->flush_file(f->stage) ? RDCH_IO_UNCERTAIN : RDCH_IO_OK;
    return flush_named(f, suffix[name]);
}

static enum rdch_store_io_result close_new(void *context)
{
    struct rdch_winfile *f = context;

    return close_slot(f, &f->stage) ? RDCH_IO_UNCERTAIN : RDCH_IO_OK;
}

static int journal_volume(struct rdch_winfile *f, const char *directory)
{
    char volume[RDCH_WIN_PATH];
    unsigned i;
    char a, b;

    /* On the earlier floors local directories cannot mount another volume.
     * The caller supplies a canonical local path without drive aliases. */
    if (f->win9x || f->major < 5)
        return 1;
    if (!f->volume || !f->api->backing_volume ||
        f->api->backing_volume(directory, volume, sizeof volume))
        return 0;
    for (i = 0; i < sizeof volume; ++i) {
        a = volume[i];
        b = f->volume_path[i];
        if (a >= 'a' && a <= 'z')
            a -= 'a' - 'A';
        if (b >= 'a' && b <= 'z')
            b -= 'a' - 'A';
        if (a != b)
            return 0;
        if (!a)
            return 1;
    }
    return 0;
}

static enum rdch_store_io_result directory_status(struct rdch_winfile *f,
                                                  const char *name)
{
    char full[RDCH_WIN_PATH];
    rdch_u32 flags;
    unsigned err;

    path(f, name, full);
    err = f->api->attributes(full, &flags);
    if (err)
        return err == RDCH_WIN_PATH_NOT_FOUND ? RDCH_IO_MISSING : status(err);
    if (!(flags & RDCH_WIN_DIRECTORY) || (flags & RDCH_WIN_REPARSE_POINT) ||
        !journal_volume(f, full))
        return RDCH_IO_ERROR;
    return RDCH_IO_OK;
}

static enum rdch_store_io_result rename_file(void *context,
    enum rdch_recover_name from, enum rdch_recover_name to)
{
    struct rdch_winfile *f = context;
    char source[RDCH_WIN_PATH], target[RDCH_WIN_PATH];

    if (!f->qualified || !f->shared || f->stage)
        return RDCH_IO_ERROR;
    if ((from >= RDCH_X00 || to >= RDCH_X00) &&
        (!journal_volume(f, f->directory) ||
         directory_status(f, "RDCHXAR") != RDCH_IO_OK))
        return RDCH_IO_ERROR;
    path(f, suffix[from], source);
    path(f, suffix[to], target);
    return status(f->api->move_file(source, target));
}

static enum rdch_store_io_result remove_file(void *context,
                                             enum rdch_recover_name name)
{
    struct rdch_winfile *f = context;
    char full[RDCH_WIN_PATH];

    if (!f->qualified || !f->shared || f->stage)
        return RDCH_IO_ERROR;
    path(f, suffix[name], full);
    return status(f->api->delete_file(full));
}

static unsigned mkdir_named(struct rdch_winfile *f, const char *name)
{
    char full[RDCH_WIN_PATH];

    path(f, name, full);
    return f->api->mkdir(full);
}

static enum rdch_store_io_result mkdir_xar(void *context)
{
    struct rdch_winfile *f = context;

    enum rdch_store_io_result existing;

    if (!f->qualified || !f->shared || !journal_volume(f, f->directory))
        return RDCH_IO_ERROR;
    existing = directory_status(f, "RDCHXAR");
    if (existing != RDCH_IO_MISSING)
        return existing;
    if (mkdir_named(f, "RDCHXAR"))
        return RDCH_IO_ERROR;
    return directory_status(f, "RDCHXAR");
}

static enum rdch_store_io_result batch_status(void *context, unsigned cross,
                                               rdch_u32 batch)
{
    char relative[sizeof("RDCOLD\\X9999999")];

    enum rdch_store_io_result parent;

    if (!batch_name(relative, cross, batch, 0))
        return RDCH_IO_ERROR;
    parent = directory_status(context, "RDCOLD");
    return parent == RDCH_IO_OK ? directory_status(context, relative) : parent;
}

static enum rdch_store_io_result mkdir_batch(void *context, unsigned cross,
                                             rdch_u32 batch)
{
    struct rdch_winfile *f = context;
    char relative[sizeof("RDCOLD\\X9999999")];
    enum rdch_store_io_result parent;

    if (!f->qualified || !f->shared || f->stage ||
        !journal_volume(f, f->directory) ||
        !batch_name(relative, cross, batch, 0))
        return RDCH_IO_ERROR;
    parent = directory_status(f, "RDCOLD");
    if (parent == RDCH_IO_MISSING) {
        if (mkdir_named(f, "RDCOLD") ||
            directory_status(f, "RDCOLD") != RDCH_IO_OK)
            return RDCH_IO_ERROR;
    } else if (parent != RDCH_IO_OK) {
        return parent;
    }
    if (barrier(f) != RDCH_IO_OK)
        return RDCH_IO_UNCERTAIN;
    if (directory_status(f, "RDCOLD") != RDCH_IO_OK ||
        directory_status(f, relative) != RDCH_IO_MISSING ||
        mkdir_named(f, relative) ||
        directory_status(f, relative) != RDCH_IO_OK)
        return RDCH_IO_ERROR;
    return barrier(f);
}

static enum rdch_store_io_result move_batch(void *context,
    enum rdch_recover_name name, rdch_u32 batch)
{
    struct rdch_winfile *f = context;
    char relative[sizeof("RDCOLD\\X9999999\\RDCHID.B00")];
    char source[RDCH_WIN_PATH], target[RDCH_WIN_PATH];

    if (!f->qualified || !f->shared || f->stage ||
        !batch_file(name, batch, relative) || !journal_volume(f, f->directory) ||
        batch_status(f, name >= RDCH_X00, batch) != RDCH_IO_OK ||
        (name >= RDCH_X00 && directory_status(f, "RDCHXAR") != RDCH_IO_OK))
        return RDCH_IO_ERROR;
    path(f, suffix[name], source);
    path(f, relative, target);
    return status(f->api->move_file(source, target));
}

static void delay(void *context, unsigned ms)
{
    struct rdch_winfile *f = context;

    f->api->sleep(ms);
}

const struct rdch_store_ops rdch_winfile_ops = {
    environment, enter, leave, 0, 0, open_gat, probe_gat, close_probe,
    close_gat, try_mutex, release_mutex, read_name, compare, matches,
    create_new, write_new, flush, close_new, rename_file, remove_file,
    mkdir_xar, mkdir_batch, barrier, 0, delay, size, read_at, move_batch, batch_status
};

enum rdch_store_outcome rdch_winfile_apply_result(unsigned result)
{
    switch (result) {
    case 0: return RDCH_STORE_SAVED;
    case 6: return RDCH_STORE_APPLY_STALE;
    case 7: return RDCH_STORE_APPLY_EXPIRED;
    case 9: return RDCH_STORE_RESTART;
    default: return RDCH_STORE_UNCONFIRMED;
    }
}

static const char *receipt_name(unsigned slot)
{
    return slot ? RDCH_RECEIPT_SLOT1 : RDCH_RECEIPT_SLOT0;
}

static enum rdch_receipt_read receipt_read(void *context, unsigned slot,
                                          rdch_u8 *buf, unsigned *len)
{
    struct rdch_winfile *f = context;
    void *h;
    rdch_u32 length;
    enum rdch_store_io_result result;
    unsigned err;

    err = open_named(f, receipt_name(slot), RDCH_WIN_READ, RDCH_WIN_SHARE_READ,
                     RDCH_WIN_OPEN_EXISTING, &h);
    if (err)
        return err == RDCH_WIN_NOT_FOUND ? RDCH_RECEIPT_MISSING :
                                           RDCH_RECEIPT_UNREADABLE;
    result = read_open(f, h, (char *)buf, RDCH_RECEIPT_SIZE, &length);
    if (result == RDCH_IO_LIMIT)
        ++length;
    else if (result != RDCH_IO_OK)
        return RDCH_RECEIPT_UNREADABLE;
    *len = (unsigned)length;
    return RDCH_RECEIPT_PRESENT;
}

static int receipt_enter(struct rdch_winfile *f)
{
    return !f->gat && !f->volume &&
           f->api->version(&f->win9x, &f->major) &&
           namespace_flush(f) == RDCH_IO_OK;
}

static int receipt_leave(struct rdch_winfile *f, int ok)
{
    unsigned err = close_slot(f, &f->volume);

    f->qualified = 0;
    return ok && !err;
}

static int receipt_write(void *context, unsigned slot, const rdch_u8 *bytes,
                         unsigned len)
{
    struct rdch_winfile *f = context;
    void *h;
    int ok = 0;
    unsigned closed;

    if (f->gat)
        return 0;
    if (receipt_enter(f) &&
        !open_named(f, receipt_name(slot), RDCH_WIN_WRITE, 0,
                    RDCH_WIN_CREATE_ALWAYS, &h)) {
        ok = write_all(f, h, bytes, len) && !f->api->flush_file(h);
        closed = f->api->close(h);
        ok = ok && !closed && namespace_flush(f) == RDCH_IO_OK;
    }
    return receipt_leave(f, ok);
}

static int receipt_flush(void *context, unsigned slot)
{
    struct rdch_winfile *f = context;
    enum rdch_store_io_result result;
    int ok = 0;

    if (f->gat)
        return 0;
    if (receipt_enter(f)) {
        result = flush_named(f, receipt_name(slot));
        ok = (result == RDCH_IO_OK || result == RDCH_IO_MISSING) &&
             namespace_flush(f) == RDCH_IO_OK;
    }
    return receipt_leave(f, ok);
}

static int receipt_delete(void *context, unsigned slot)
{
    struct rdch_winfile *f = context;
    char full[RDCH_WIN_PATH];
    unsigned err;
    int ok = 0;

    if (f->gat)
        return 0;
    if (receipt_enter(f)) {
        path(f, receipt_name(slot), full);
        err = f->api->delete_file(full);
        ok = (!err || err == RDCH_WIN_NOT_FOUND) &&
             namespace_flush(f) == RDCH_IO_OK;
    }
    return receipt_leave(f, ok);
}

const struct rdch_receipt_io rdch_winfile_receipts = {
    receipt_read, receipt_write, receipt_flush, receipt_delete
};
