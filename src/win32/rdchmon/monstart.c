/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "monstart.h"

static int same(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x -= 'a' - 'A';
        if (y >= 'a' && y <= 'z') y -= 'a' - 'A';
        if (x != y) return 0;
    }
    return *a == *b;
}

int mon_start_system(unsigned major, unsigned minor)
{
    (void)minor;
    return major >= 5;
}

/* The USB drivers in services[] of src/nt/setup/infsetup.c. */
int mon_start_ours(const char *service)
{
    return same(service, "RDCUTPAD") || same(service, "RDCTOUCH") || same(service, "RDCUPAD");
}

/* The codes start_failed() there takes for /restore. */
static int failed(const struct mon_start_device *d)
{
    unsigned long p = d->problem;
    return p == 10 || p == 31 || p == 37 || p == 39 || p == 48 || p == 52;
}

/* The device as it is now: START_SHOWN when it is to be shown. */
static enum mon_start_result look(const struct mon_start_ops *ops, void *ctx, const char *id,
                                  struct mon_start_device *d)
{
    enum mon_start_result result = START_RECOVERED;
    unsigned i;
    int more;
    for (i = 0; (more = ops->device(ctx, i, d)) > 0; ++i)
        if (mon_start_ours(d->service) && same(d->id, id)) {
            result = !d->readable ? START_UNREADABLE : failed(d) ? START_SHOWN : START_RECOVERED;
            break;
        }
    ops->done(ctx);
    return more < 0 ? START_UNREADABLE : result;
}

void mon_start_run(const struct mon_start_ops *ops, void *ctx)
{
    static struct mon_start_device d;
    static char found[MON_START_MAX][MON_START_ID];
    enum mon_start_result result;
    unsigned i, k, n = 0, unread = 0;
    int more;

    if (!ops->wait(ctx, MON_START_FIRST)) return;
    if (ops->busy(ctx)) {
        ops->log(ctx, START_BUSY, 0);
        return;
    }
    for (i = 0; (more = ops->device(ctx, i, &d)) > 0; ++i) {
        if (!mon_start_ours(d.service)) continue;
        if (!d.readable) {
            ++unread;
            ops->log(ctx, START_UNREADABLE, &d);
        } else if (failed(&d) && n < MON_START_MAX) {
            for (k = 0; k < MON_START_ID - 1 && d.id[k]; ++k) found[n][k] = d.id[k];
            found[n++][k] = 0;
        }
    }
    ops->done(ctx);
    if (more < 0 || !n) {
        if (more < 0) ops->log(ctx, START_UNREADABLE, 0);
        else if (!unread) ops->log(ctx, START_NONE, 0);
        return;
    }
    if (!ops->wait(ctx, MON_START_SECOND)) return;
    /* A box can stay open for long, so each device is looked at right
     * before its own. */
    for (i = 0; i < n && ops->wait(ctx, 0); ++i) {
        result = look(ops, ctx, found[i], &d);
        if (ops->busy(ctx)) {
            ops->log(ctx, START_BUSY, 0);
            return;
        }
        if (result == START_SHOWN) {
            if (!ops->wait(ctx, 0)) return;
            if (ops->told(ctx, d.id)) result = START_TOLD;
            else if (ops->busy(ctx) || !ops->wait(ctx, 0) || !ops->show(ctx, &d)) {
                ops->untell(ctx, d.id);
                result = START_CLOSED;
            }
        }
        ops->log(ctx, result, &d);
    }
}
