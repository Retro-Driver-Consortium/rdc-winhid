/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "monquick.h"

int mon_quick_begin(struct mon_quick *quick)
{
    if (quick->state != QUICK_IDLE) return 0;
    quick->state = QUICK_RUNNING;
    quick->result = QUICK_FAILED;
    quick->path[0] = 0;
    return 1;
}

void mon_quick_finish(struct mon_quick *quick, int child_pending)
{
    if (!child_pending) quick->state = QUICK_IDLE;
}

void mon_quick_run(struct mon_quick *quick, const struct mon_quick_process *ops, void *ctx)
{
    char bytes[MON_QUICK_PATH + 2];
    unsigned start = ops->now(ctx), elapsed, delay, code = 0;
    unsigned used = 0, got, i;
    int invalid = 0, cr = 0, eol = 0, waited;

    if (!ops->create(ctx)) {
        quick->state = QUICK_DONE;
        return;
    }
    for (;;) {
        elapsed = ops->now(ctx) - start;
        if (ops->cancelled(ctx) || elapsed >= MON_QUICK_LIMIT) {
            ops->terminate(ctx);
            ops->close(ctx, 1);
            quick->state = QUICK_TIMED_OUT;
            return;
        }
        delay = MON_QUICK_LIMIT - elapsed;
        if (delay > 50) delay = 50;
        waited = ops->wait(ctx, delay, &code);
        if (waited < 0) {
            ops->terminate(ctx);
            ops->close(ctx, 1);
            quick->state = QUICK_TIMED_OUT;
            return;
        }
        if (ops->cancelled(ctx) || ops->now(ctx) - start >= MON_QUICK_LIMIT)
            continue;
        got = ops->read(ctx, bytes, sizeof bytes);
        for (i = 0; i < got; ++i) {
            char c = bytes[i];
            if (eol || !c || (cr && c != '\n')) invalid = 1;
            else if (c == '\n') eol = 1;
            else if (c == '\r') cr = 1;
            else if (used < sizeof quick->path - 1) quick->path[used++] = c;
            else invalid = 1;
        }
        if (waited && got < sizeof bytes) break;
    }
    ops->close(ctx, 0);
    quick->path[used] = 0;
    if (waited > 0 && code == 3) quick->result = QUICK_INCOMPLETE;
    else if (waited > 0 && code == 0 && used && !invalid && (!cr || eol))
        quick->result = QUICK_SAVED;
    quick->state = QUICK_DONE;
}

/* MOD_ALT, MOD_CONTROL, MOD_SHIFT and VK_F9 through VK_F12. */
static const unsigned keys[][2] = {{0, 0}, {3, 0x7b}, {6, 0x7b}, {3, 0x79}, {3, 0x78}};

int mon_quick_key_update(struct mon_quick_key *key, unsigned setting, void *ctx,
                         int (*add)(void *, unsigned, unsigned), void (*remove)(void *))
{
    if (setting >= sizeof keys / sizeof keys[0]) setting = 0;
    if (setting == key->setting) return 0;
    if (key->registered) remove(ctx);
    key->setting = setting;
    key->registered = setting && add(ctx, keys[setting][0], keys[setting][1]);
    return setting && !key->registered;
}

/* A hot key queued before a Settings change names the old key. */
int mon_quick_key_match(const struct mon_quick_key *key, unsigned long lparam)
{
    const unsigned *current = keys[key->setting];
    return key->registered && (lparam & 0xffffUL) == current[0] &&
           ((lparam >> 16) & 0xffffUL) == current[1];
}

int mon_quick_post(void *ctx, int (*post)(void *), unsigned (*now)(void *),
                   void (*pause)(void *, unsigned))
{
    unsigned start = now(ctx);

    while (!post(ctx)) {
        if (now(ctx) - start >= MON_QUICK_POST_LIMIT) return 0;
        pause(ctx, 100);
        if (now(ctx) - start > MON_QUICK_POST_LIMIT) return 0;
    }
    return 1;
}
