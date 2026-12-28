/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "monquick.h"

struct fake {
    const char *line;
    unsigned pos, clock, code, waits, reads, terms, closed;
    int live, stop, fail, retained;
};

static int create(void *p) { return !((struct fake *)p)->fail; }
static unsigned now(void *p) { return ((struct fake *)p)->clock; }
static int cancelled(void *p) { return ((struct fake *)p)->stop; }
static int wait_child(void *p, unsigned ms, unsigned *code)
{
    struct fake *f = p;
    assert(!f->terms && !f->closed && ms && ms <= 50);
    ++f->waits;
    f->clock += ms;
    *code = f->code;
    return !f->live;
}
static unsigned read_pipe(void *p, char *bytes, unsigned cap)
{
    struct fake *f = p;
    unsigned n = 0;
    assert(!f->terms && !f->closed);
    ++f->reads;
    while (n < cap && f->line[f->pos]) bytes[n++] = f->line[f->pos++];
    return n;
}
static void terminate(void *p) { ++((struct fake *)p)->terms; }
static void close_child(void *p, int retain)
{
    struct fake *f = p;
    ++f->closed;
    f->retained = retain;
}

static const struct mon_quick_process ops = {
    create, wait_child, now, cancelled, read_pipe, terminate, close_child
};

static void run(struct fake *f, enum mon_quick_state state, enum mon_quick_result result,
                const char *path)
{
    struct mon_quick quick;
    quick.state = QUICK_IDLE;
    assert(mon_quick_begin(&quick));
    assert(quick.state == QUICK_RUNNING && !mon_quick_begin(&quick));
    mon_quick_run(&quick, &ops, f);
    assert(quick.state == state && quick.result == result);
    if (path) assert(!strcmp(quick.path, path));
    assert(f->closed == (unsigned)!f->fail);
    assert(f->terms == (unsigned)(state == QUICK_TIMED_OUT));
    if (state == QUICK_TIMED_OUT) {
        assert(f->live && f->retained);
        mon_quick_finish(&quick, f->retained);
        assert(!mon_quick_begin(&quick));
        f->live = f->retained = 0;
    }
    mon_quick_finish(&quick, f->retained);
    assert(quick.state == QUICK_IDLE);
}

struct key_fake { unsigned adds, removes, mods, vk; int reject; };
static int add(void *p, unsigned mods, unsigned vk)
{
    struct key_fake *f = p;
    ++f->adds;
    f->mods = mods;
    f->vk = vk;
    return !f->reject;
}
static void remove_key(void *p) { ++((struct key_fake *)p)->removes; }

struct post_fake { unsigned posts, accept, pauses, clock; };
static int post(void *p)
{
    struct post_fake *f = p;
    return ++f->posts >= f->accept;
}
static unsigned post_now(void *p) { return ((struct post_fake *)p)->clock; }
static void post_pause(void *p, unsigned ms)
{
    struct post_fake *f = p;
    assert(ms == 100);
    ++f->pauses;
    f->clock += ms;
}

static void post_retry(void)
{
    struct post_fake queued = {0, 1, 0, 7}, later = {0, 4, 0, 7};
    struct post_fake deadline = {0, 51, 0, 0}, full = {0, 52, 0, 0};

    assert(mon_quick_post(&queued, post, post_now, post_pause) &&
           queued.posts == 1 && !queued.pauses);
    assert(mon_quick_post(&later, post, post_now, post_pause) &&
           later.posts == 4 && later.pauses == 3);
    assert(mon_quick_post(&deadline, post, post_now, post_pause) &&
           deadline.posts == 51 && deadline.pauses == 50);
    assert(!mon_quick_post(&full, post, post_now, post_pause));
    assert(full.posts == 51 && full.pauses == 50 && full.clock == MON_QUICK_POST_LIMIT);
    puts("PASS /EXIT retries a full queue and fails after five seconds");
}

static void stale_hot_key(void)
{
    const unsigned long ctrl_alt_f12 = 3UL | (0x7bUL << 16), ctrl_alt_f9 = 3UL | (0x78UL << 16);
    const unsigned long shift_alt_f9 = 5UL | (0x78UL << 16);
    struct mon_quick_key key = {0, 0};
    struct key_fake k = {0, 0, 0, 0, 0};

    assert(!mon_quick_key_match(&key, 0));
    assert(!mon_quick_key_update(&key, 1, &k, add, remove_key));
    assert(mon_quick_key_match(&key, ctrl_alt_f12));
    assert(!mon_quick_key_update(&key, 4, &k, add, remove_key));
    assert(!mon_quick_key_match(&key, ctrl_alt_f12));
    assert(mon_quick_key_match(&key, ctrl_alt_f9));
    assert(!mon_quick_key_match(&key, shift_alt_f9));
    k.reject = 1;
    assert(mon_quick_key_update(&key, 3, &k, add, remove_key));
    assert(!mon_quick_key_match(&key, 3UL | (0x79UL << 16)));
    puts("PASS a hot key queued before a key change is ignored");
}

int main(void)
{
    static const char *const lines[] = {"C:\\Folder \r\n", "C:\\Folder \n", "C:\\Folder "};
    static const unsigned mods[] = {3, 6, 3, 3}, vk[] = {123, 123, 121, 120};
    struct fake f;
    struct mon_quick_key key = {0, 0};
    struct key_fake k = {0, 0, 0, 0, 0};
    char long_line[MON_QUICK_PATH + 4];
    unsigned i;

    for (i = 0; i < sizeof lines / sizeof lines[0]; ++i) {
        memset(&f, 0, sizeof f);
        f.line = lines[i];
        run(&f, QUICK_DONE, QUICK_SAVED, "C:\\Folder ");
    }
    for (i = 0; i <= 3; ++i) {
        memset(&f, 0, sizeof f);
        f.line = i ? lines[0] : "";
        f.code = i;
        run(&f, QUICK_DONE, i == 3 ? QUICK_INCOMPLETE : QUICK_FAILED, NULL);
    }
    memset(long_line, 'x', sizeof long_line - 1);
    long_line[sizeof long_line - 1] = 0;
    memset(&f, 0, sizeof f);
    f.line = long_line;
    run(&f, QUICK_DONE, QUICK_FAILED, NULL);
    memset(&f, 0, sizeof f);
    f.line = "folder\r\nextra";
    run(&f, QUICK_DONE, QUICK_FAILED, NULL);
    memset(&f, 0, sizeof f);
    f.live = 1;
    f.line = "";
    run(&f, QUICK_TIMED_OUT, QUICK_FAILED, NULL);
    assert(f.clock == MON_QUICK_LIMIT);
    memset(&f, 0, sizeof f);
    f.stop = f.live = 1;
    run(&f, QUICK_TIMED_OUT, QUICK_FAILED, NULL);
    assert(!f.waits && !f.reads);
    memset(&f, 0, sizeof f);
    f.fail = 1;
    run(&f, QUICK_DONE, QUICK_FAILED, NULL);

    assert(!mon_quick_key_update(&key, 0, &k, add, remove_key) && !k.adds);
    for (i = 0; i < 4; ++i) {
        assert(!mon_quick_key_update(&key, i + 1, &k, add, remove_key));
        assert(key.registered && k.mods == mods[i] && k.vk == vk[i]);
        assert(k.adds == i + 1 && k.removes == i);
    }
    k.reject = 1;
    assert(mon_quick_key_update(&key, 1, &k, add, remove_key));
    assert(!mon_quick_key_update(&key, 1, &k, add, remove_key));
    assert(!key.registered && k.adds == 5 && k.removes == 4);
    k.reject = 0;
    assert(!mon_quick_key_update(&key, 2, &k, add, remove_key) && key.registered);
    assert(!mon_quick_key_update(&key, 0, &k, add, remove_key));
    assert(!key.registered && k.removes == 5);
    puts("PASS quick-save process, timeout, cancellation and hot keys");
    stale_hot_key();
    post_retry();
    return 0;
}
