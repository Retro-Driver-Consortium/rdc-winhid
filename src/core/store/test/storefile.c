/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <string.h>
#include "storefile.h"

static const char *const names[] = {
    "RDCHID.INI", "RDCHID.NEW", "RDCHID.RDY", "RDCHID.BAK", "RDCHID.BAD",
    "RDCHID.B00", "RDCHID.B01", "RDCHID.B02", "RDCHID.B03",
    "RDCHXAR/RDCHID.B00", "RDCHXAR/RDCHID.B01",
    "RDCHXAR/RDCHID.B02", "RDCHXAR/RDCHID.B03"
};

const char *rdch_storefile_name(enum rdch_recover_name name)
{
    return names[name];
}

void rdch_storefile_init(struct rdch_storefile *f)
{
    memset(f, 0, sizeof *f);
    fake_init(&f->disk);
    f->polls_per_tick = 1;
}

static void trace(struct rdch_storefile *f, char op)
{
    size_t len = strlen(f->trace);
    if (len + 1 < sizeof f->trace) {
        f->trace[len] = op;
        f->trace[len + 1] = 0;
    }
}

static enum rdch_store_io_result result(FakeResult r)
{
    switch (r) {
    case FAKE_OK: return RDCH_IO_OK;
    case FAKE_MISSING: return RDCH_IO_MISSING;
    case FAKE_DENIED: return RDCH_IO_BUSY;
    case FAKE_CRASHED:
    case FAKE_INCOMPLETE: return RDCH_IO_UNCERTAIN;
    default: return RDCH_IO_ERROR;
    }
}

static int environment(void *context, struct rdch_store_env *env)
{
    struct rdch_storefile *f = context;
    *env = f->env;
    return 1;
}

static enum rdch_store_io_result try386(void *context, rdch_u32 *token,
                                        unsigned *owner)
{
    struct rdch_storefile *f = context;
    trace(f, 'V');
    if (f->vxd_busy || f->vxd_held) {
        *owner = 2;
        return RDCH_IO_BUSY;
    }
    f->vxd_held = 1;
    *token = f->token = ++f->last_token;
    return RDCH_IO_OK;
}

static enum rdch_store_io_result release386(void *context, rdch_u32 token)
{
    struct rdch_storefile *f = context;
    assert(!f->gat_held);
    if (token == f->token) {
        assert(f->vxd_held);
        f->vxd_held = 0;
        trace(f, 'v');
    }
    return RDCH_IO_OK;
}

static enum rdch_store_io_result open_gat(void *context)
{
    struct rdch_storefile *f = context;
    trace(f, 'G');
    if (f->gat_busy || f->gat_held)
        return RDCH_IO_BUSY;
    f->gat_held = 1;
    return RDCH_IO_OK;
}

static struct rdch_store_probe probe_gat(void *context)
{
    struct rdch_storefile *f = context;
    struct rdch_store_probe p;

    assert(f->gat_held);
    trace(f, 'P');
    p.error = f->sharing ? 32 : f->probe;
    p.extended = f->extended;
    p.sharing = f->sharing;
    f->probe_held = !p.error;
    return p;
}

static enum rdch_store_io_result close_probe(void *context)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held && f->probe_held);
    f->probe_held = 0;
    return RDCH_IO_OK;
}

static enum rdch_store_io_result close_gat(void *context)
{
    struct rdch_storefile *f = context;
    if (!f->gat_held)
        return RDCH_IO_OK;
    assert(!f->probe_held && !f->mutex_held && !f->new_open);
    trace(f, 'g');
    f->gat_held = 0;
    return RDCH_IO_OK;
}

static enum rdch_store_io_result try_mutex(void *context)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held);
    trace(f, 'M');
    f->mutex_held = f->mutex == RDCH_IO_OK || f->mutex == RDCH_IO_ABANDONED;
    return f->mutex;
}

static void release_file_mutex(void *context)
{
    struct rdch_storefile *f = context;
    assert(f->mutex_held && f->gat_held);
    trace(f, 'm');
    f->mutex_held = 0;
}

static enum rdch_store_io_result read_file(void *context,
                                          enum rdch_recover_name name,
                                          char *bytes, rdch_u32 capacity,
                                          rdch_u32 *length)
{
    struct rdch_storefile *f = context;
    FakeResult r = fake_size(&f->disk, names[name], length);

    if (r != FAKE_OK)
        return result(r);
    if (*length > capacity)
        return RDCH_IO_LIMIT;
    return result(fake_read(&f->disk, names[name], 0, bytes, *length));
}

static enum rdch_recover_compare compare_files(void *context,
                                               enum rdch_recover_name a,
                                               enum rdch_recover_name b)
{
    struct rdch_storefile *f = context;
    int equal;

    assert(f->gat_held);
    if (fake_compare(&f->disk, names[a], names[b], &equal) != FAKE_OK)
        return RDCH_COMPARE_FAILED;
    return equal ? RDCH_IDENTICAL : RDCH_DISTINCT;
}

static enum rdch_recover_compare match_file(void *context,
                                           enum rdch_recover_name name,
                                           const char *bytes, rdch_u32 length)
{
    struct rdch_storefile *f = context;
    int equal;

    assert(f->gat_held);
    if (fake_matches(&f->disk, names[name], bytes, length, &equal) != FAKE_OK)
        return RDCH_COMPARE_FAILED;
    return equal ? RDCH_IDENTICAL : RDCH_DISTINCT;
}

static enum rdch_store_io_result create_new(void *context)
{
    struct rdch_storefile *f = context;
    FakeResult r;

    assert(f->gat_held && !f->new_open);
    ++f->journal_mutations;
    r = fake_create(&f->disk, names[RDCH_NEW]);
    f->new_open = r == FAKE_OK;
    return result(r);
}

static enum rdch_store_io_result write_new(void *context, const char *bytes,
                                          rdch_u32 length)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held && f->new_open);
    return result(fake_write(&f->disk, names[RDCH_NEW], 0, bytes, length));
}

static enum rdch_store_io_result flush_file(void *context, enum rdch_recover_name name)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held && (name != RDCH_NEW || f->new_open));
    return result(fake_flush_data(&f->disk, names[name]));
}

static enum rdch_store_io_result close_new(void *context)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held && f->new_open);
    f->new_open = 0;
    return result(fake_close(&f->disk, names[RDCH_NEW]));
}

static enum rdch_store_io_result rename_file(void *context,
                                            enum rdch_recover_name from,
                                            enum rdch_recover_name to)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held && !f->new_open);
    if (from == RDCH_INI && to == RDCH_BAK) {
        ++f->rotation_attempts;
        if (f->rotation_denials) {
            --f->rotation_denials;
            return RDCH_IO_BUSY;
        }
    }
    ++f->journal_mutations;
    return result(fake_rename(&f->disk, names[from], names[to]));
}

static enum rdch_store_io_result remove_file(void *context, enum rdch_recover_name name)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held && !f->new_open);
    ++f->journal_mutations;
    return result(fake_delete(&f->disk, names[name]));
}

static enum rdch_store_io_result mkdir_xar(void *context)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held);
    ++f->journal_mutations;
    return result(fake_mkdir(&f->disk, "RDCHXAR"));
}

static void batch_path(char *path, unsigned cross, rdch_u32 batch)
{
    unsigned i;

    strcpy(path, "RDCOLD/A0000000");
    path[7] = cross ? 'X' : 'A';
    for (i = 15; i > 8; --i) {
        path[i - 1] = (char)('0' + batch % 10);
        batch /= 10;
    }
}

static enum rdch_store_io_result batch_status(void *context, unsigned cross,
                                              rdch_u32 batch)
{
    struct rdch_storefile *f = context;
    char path[16];
    unsigned i;
    const FakeImage *current = fake_image(&f->disk, 0);

    assert(f->gat_held);
    if (f->disk.crashed)
        return RDCH_IO_UNCERTAIN;
    batch_path(path, cross, batch);
    for (i = 0; i < FAKE_ENTRIES; ++i)
        if (!strcmp(current->entry[i].path, path))
            return current->entry[i].directory ? RDCH_IO_OK : RDCH_IO_ERROR;
    return RDCH_IO_MISSING;
}

static enum rdch_store_io_result mkdir_batch(void *context, unsigned cross,
                                            rdch_u32 batch)
{
    struct rdch_storefile *f = context;
    char name[16];
    FakeResult r;

    assert(f->gat_held);
    if (batch > RDCH_STORE_BATCH_MAX)
        return RDCH_IO_ERROR;
    ++f->journal_mutations;
    r = fake_mkdir(&f->disk, "RDCOLD");
    if (r == FAKE_OK)
        r = fake_namespace(&f->disk);
    if (r != FAKE_OK && r != FAKE_EXISTS)
        return result(r);
    batch_path(name, cross, batch);
    return result(fake_mkdir(&f->disk, name));
}

static enum rdch_store_io_result barrier(void *context)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held);
    return result(fake_namespace(&f->disk));
}

static rdch_u32 ticks(void *context)
{
    struct rdch_storefile *f = context;
    rdch_u32 tick = f->tick;
    ++f->tick_reads;
    if (!f->stopped_clock && ++f->polls_this_tick == f->polls_per_tick) {
        f->polls_this_tick = 0;
        if (++f->tick == RDCH_STORE_TICKS_PER_DAY)
            f->tick = 0;
    }
    return tick;
}

static void delay(void *context, unsigned ms)
{
    struct rdch_storefile *f = context;
    f->elapsed += ms;
}

static const char *storage_path(enum rdch_recover_name name, rdch_u32 batch,
                                char *path)
{
    if (batch == RDCH_STORE_LIVE)
        return names[name];
    assert(name >= RDCH_B00 && batch <= RDCH_STORE_BATCH_MAX);
    batch_path(path, name >= RDCH_X00, batch);
    strcat(path, "/");
    strcat(path, name >= RDCH_X00 ? names[name] + sizeof "RDCHXAR" : names[name]);
    return path;
}

static enum rdch_store_io_result file_size(void *context, enum rdch_recover_name name,
                                          rdch_u32 batch, rdch_u32 *size)
{
    struct rdch_storefile *f = context;
    char path[32];

    assert(f->gat_held);
    if (name == RDCH_INI && f->ini_size_error != RDCH_IO_OK)
        return f->ini_size_error;
    return result(fake_size(&f->disk, storage_path(name, batch, path), size));
}

static enum rdch_store_io_result read_at(void *context, enum rdch_recover_name name,
                                       rdch_u32 batch, rdch_u32 offset,
                                       char *bytes, unsigned count)
{
    struct rdch_storefile *f = context;
    char path[32];

    assert(f->gat_held);
    ++f->streamed_reads;
    return result(fake_read(&f->disk, storage_path(name, batch, path), offset, bytes, count));
}

static enum rdch_store_io_result move_batch(void *context, enum rdch_recover_name name,
                                           rdch_u32 batch)
{
    struct rdch_storefile *f = context;
    char path[32];
    FakeResult r;

    assert(f->gat_held);
    ++f->journal_mutations;
    storage_path(name, batch, path);
    r = fake_rename(&f->disk, names[name], path);
    if (r == FAKE_OK && f->batch_replacement) {
        r = fake_write(&f->disk, path, 0, f->batch_replacement, f->batch_replacement_len);
        if (r == FAKE_OK)
            r = fake_flush_data(&f->disk, path);
    }
    return result(r);
}

const struct rdch_store_ops rdch_storefile_ops = {
    environment, 0, 0, try386, release386, open_gat, probe_gat, close_probe,
    close_gat, try_mutex, release_file_mutex, read_file, compare_files, match_file,
    create_new, write_new, flush_file, close_new, rename_file, remove_file,
    mkdir_xar, mkdir_batch, barrier, ticks, delay, file_size, read_at, move_batch, batch_status
};
