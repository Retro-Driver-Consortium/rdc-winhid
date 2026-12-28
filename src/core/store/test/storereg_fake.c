/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include "storereg_fake.h"

static enum rdch_reg_io status(FakeResult result)
{
    switch (result) {
    case FAKE_OK: return RDCH_REG_OK;
    case FAKE_MISSING: return RDCH_REG_MISSING;
    case FAKE_INCOMPLETE: return RDCH_REG_BAD;
    default: return RDCH_REG_IO_ERROR;
    }
}

static struct rdch_reg_fake *target(void *ctx, const struct rdch_reg_path *path,
                                    char operation, int mutation)
{
    struct rdch_reg_fake *f = ctx;
    assert(f->held);
    if (operation == 'F')
        f->flush_call = f->calls + 1;
    f->path = *path;
    f->previous = f->last;
    f->last = operation;
    /* Include reads and readbacks even when the durable model does not. */
    if (++f->calls == f->cut_call)
        fake_arm_cut(&f->store, mutation ? 1 : 0, f->cut_fault);
    return f;
}

static enum rdch_reg_io read_value(void *ctx, const struct rdch_reg_path *path,
    enum rdch_reg_value value, rdch_u8 *out, rdch_u32 cap, rdch_u32 *size)
{
    char name = value == RDCH_REG_CANON ? 'C' : 'B';
    struct rdch_reg_fake *f = target(ctx, path, name, 0);
    enum rdch_reg_io rc;

    if (!f->key || f->unreadable[value] || f->store.crashed)
        return RDCH_REG_IO_ERROR;
    rc = status(fake_reg_read(&f->store, (FakeValue)value, out, cap, size));
    return rc == RDCH_REG_OK && f->wrong_type[value] ? RDCH_REG_BAD : rc;
}

static enum rdch_reg_io set_value(void *ctx, const struct rdch_reg_path *path,
    enum rdch_reg_value value, const rdch_u8 *data, rdch_u32 size)
{
    struct rdch_reg_fake *f = target(ctx, path, 'S', 1);
    enum rdch_reg_io rc;

    if (!f->key)
        return RDCH_REG_IO_ERROR;
    rc = status(fake_reg_set(&f->store, (FakeValue)value, data, size));
    if (rc == RDCH_REG_OK)
        f->wrong_type[value] = 0;
    return f->calls == f->error_after ? RDCH_REG_IO_ERROR : rc;
}

static enum rdch_reg_io remove_value(void *ctx, const struct rdch_reg_path *path,
    enum rdch_reg_value value)
{
    struct rdch_reg_fake *f = target(ctx, path, 'D', 1);
    enum rdch_reg_io rc;

    rc = f->key ? status(fake_reg_delete(&f->store, (FakeValue)value))
                : RDCH_REG_IO_ERROR;
    return f->calls == f->error_after ? RDCH_REG_IO_ERROR : rc;
}

static enum rdch_reg_io flush(void *ctx, const struct rdch_reg_path *path)
{
    struct rdch_reg_fake *f = target(ctx, path, 'F', 1);
    enum rdch_reg_io rc;

    rc = f->key ? status(fake_reg_flush(&f->store)) : RDCH_REG_MISSING;
    return f->calls == f->error_after ? RDCH_REG_IO_ERROR : rc;
}

static int open_mutex(void *ctx, const char *name, int nt, void **handle)
{
    struct rdch_reg_fake *f = ctx;

    f->name = name;
    f->nt = nt;
    if (f->inaccessible)
        return 0;
    ++f->open;
    *handle = f;
    return 1;
}

static enum rdch_reg_wait wait_mutex(void *ctx, void *handle, unsigned timeout)
{
    struct rdch_reg_fake *f = ctx;

    if (handle != f || timeout)
        return RDCH_REG_WAIT_ERROR;
    if (f->held)
        return RDCH_REG_HELD;
    f->held = 1;
    if (!f->abandoned)
        return RDCH_REG_OWNED;
    f->abandoned = 0;
    return RDCH_REG_ABANDONED;
}

static void release_mutex(void *ctx, void *handle)
{
    struct rdch_reg_fake *f = ctx;

    if (handle == f)
        f->held = 0;
}

static void close_mutex(void *ctx, void *handle)
{
    struct rdch_reg_fake *f = ctx;

    if (handle == f)
        --f->open;
}

const struct rdch_reg_ops rdch_reg_fake_ops = {
    read_value, set_value, remove_value, flush,
    open_mutex, wait_mutex, release_mutex, close_mutex
};
