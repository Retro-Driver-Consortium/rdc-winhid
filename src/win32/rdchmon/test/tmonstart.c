/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "monstart.h"

struct node {
    const char *service, *id, *name;
    int readable;
    unsigned long first, second;    /* problem at each look */
};

struct fake {
    const struct node *nodes;
    unsigned count, waits, walks, open, shows, logs, told_calls;
    unsigned untold, polls;
    int no_box, busy_mark, stop_mark, stop_poll, stop_at, busy_at, broken_at, unread_at, gone_at, known, busy_calls, busy_after_show;
    unsigned waited[2];
    char shown[16][MON_START_ID];
    enum mon_start_result log[16];
};

/* Which look a call belongs to: 1 until the second long wait, then 2. */
static int look(const struct fake *f) { return f->waits; }

static int wait_time(void *p, unsigned ms)
{
    struct fake *f = p;
    assert(!f->open);
    if (!ms) return ++f->polls != (unsigned)f->stop_poll && !(f->stop_mark && f->told_calls);
    assert(f->waits < 2);
    f->waited[f->waits++] = ms;
    return f->stop_at != (int)f->waits;
}

static int busy(void *p)
{
    struct fake *f = p;
    ++f->busy_calls;
    return f->busy_at == look(f) || (f->busy_after_show && f->shows) ||
           (f->busy_mark && f->told_calls);
}

static int device(void *p, unsigned index, struct mon_start_device *d)
{
    struct fake *f = p;
    const struct node *n = f->nodes + index;
    assert(f->waits);
    f->open = 1;
    if (f->broken_at == look(f) && index) return -1;
    if (index >= f->count) return 0;
    if (f->gone_at == look(f)) return 0;
    memset(d, 0, sizeof *d);
    strcpy(d->service, n->service);
    if (!mon_start_ours(n->service)) {
        strcpy(d->id, "not to be used");
        d->readable = 1;
        d->problem = 10;
        return 1;
    }
    strcpy(d->id, n->id);
    strcpy(d->name, n->name);
    d->readable = n->readable && f->unread_at != look(f);
    d->problem = look(f) == 1 ? n->first : n->second;
    return 1;
}

static void done(void *p)
{
    struct fake *f = p;
    f->open = 0;
    ++f->walks;
}

static int told(void *p, const char *id)
{
    struct fake *f = p;
    assert(id[0]);
    ++f->told_calls;
    return f->known;
}

static void untell(void *p, const char *id)
{
    struct fake *f = p;
    assert(id[0] && f->told_calls == ++f->untold);
}

static int show(void *p, const struct mon_start_device *d)
{
    struct fake *f = p;
    /* The mark comes before the box, and no list is open under it. */
    assert(!f->open && look(f) == 2 && f->told_calls == f->shows + 1);
    strcpy(f->shown[f->shows++], d->id);
    return !f->no_box;
}

static void log_line(void *p, enum mon_start_result r, const struct mon_start_device *d)
{
    struct fake *f = p;
    assert(f->logs < 16 && (r > START_CLOSED || d));
    f->log[f->logs++] = r;
}

static const struct mon_start_ops ops = { wait_time, busy, device, done, told, untell, show, log_line };

static void run(struct fake *f, const struct node *nodes, unsigned count)
{
    f->nodes = nodes;
    f->count = count;
    mon_start_run(&ops, f);
    assert(!f->open);
}

static const struct node pad = { "rdcutpad", "USB\\VID_1&PID_2\\3", "USB Touch Pad (RDC)", 1, 10, 10 };

int main(void)
{
    static const unsigned long codes[] = { 10, 31, 37, 39, 48, 52 }, others[] = { 0, 1, 14, 18, 22, 28, 38, 45 };
    static const char *const ours[] = { "rdcutpad", "RDCUTPAD", "RDCTOUCH", "RdcTouch", "RDCUPAD" };
    static const char *const strange[] = { "", "HidUsb", "RDCHIDI", "RDCPS2", "RDCUPADX", "RDCUTPA" };
    struct node n[12];
    struct fake f, zero;
    unsigned i, cases = 0;
    char ids[12][32];

    memset(&zero, 0, sizeof zero);
    assert(MON_START_SECOND >= MON_START_FIRST + 30000U);
    assert(!mon_start_system(3, 10) && !mon_start_system(3, 51) && !mon_start_system(4, 0) &&
           !mon_start_system(4, 90));
    assert(mon_start_system(5, 0) && mon_start_system(5, 1) && mon_start_system(5, 2) &&
           mon_start_system(6, 0) && mon_start_system(6, 1));
    /* Setup offers the USB drivers on Windows 8 and later too. */
    assert(mon_start_system(6, 2) && mon_start_system(10, 0));
    ++cases;

    for (i = 0; i < sizeof codes / sizeof codes[0]; ++i, ++cases) {
        f = zero; n[0] = pad; n[0].first = n[0].second = codes[i];
        run(&f, n, 1);
        assert(f.shows == 1 && !f.untold && f.logs == 1 && f.log[0] == START_SHOWN && f.walks == 2 &&
               !strcmp(f.shown[0], pad.id));
        assert(f.waited[0] == MON_START_FIRST && f.waited[1] == MON_START_SECOND);
    }
    for (i = 0; i < sizeof others / sizeof others[0]; ++i, ++cases) {
        f = zero; n[0] = pad; n[0].first = n[0].second = others[i];
        run(&f, n, 1);
        assert(!f.shows && f.logs == 1 && f.log[0] == START_NONE && f.waits == 1);
    }
    for (i = 0; i < sizeof ours / sizeof ours[0]; ++i, ++cases) {
        f = zero; n[0] = pad; n[0].service = ours[i];
        run(&f, n, 1);
        assert(f.shows == 1);
    }
    for (i = 0; i < sizeof strange / sizeof strange[0]; ++i, ++cases) {
        f = zero; n[0] = pad; n[0].service = strange[i];
        run(&f, n, 1);
        assert(!f.shows && f.log[0] == START_NONE);
    }

    /* The second look: started, gone, not readable, list broken. */
    f = zero; n[0] = pad; n[0].second = 0; run(&f, n, 1);
    assert(!f.shows && f.logs == 1 && f.log[0] == START_RECOVERED && !f.told_calls); ++cases;
    f = zero; f.gone_at = 2; n[0] = pad; run(&f, n, 1);
    assert(!f.shows && f.logs == 1 && f.log[0] == START_RECOVERED); ++cases;
    f = zero; f.unread_at = 2; run(&f, n, 1);
    assert(!f.shows && f.logs == 1 && f.log[0] == START_UNREADABLE && !f.told_calls); ++cases;
    f = zero; f.broken_at = 2; n[0].service = "HidUsb"; n[1] = n[2] = pad; run(&f, n + 1, 1);
    assert(f.shows == 1); ++cases;      /* found before the list broke */
    f = zero; f.broken_at = 2; run(&f, n, 2);
    assert(!f.shows && f.logs == 1 && f.log[0] == START_UNREADABLE); ++cases;
    f = zero; f.broken_at = 1; run(&f, n, 2);
    assert(!f.shows && f.logs == 1 && f.log[0] == START_UNREADABLE && f.waits == 1); ++cases;
    f = zero; f.broken_at = 1; run(&f, n + 1, 2);
    assert(!f.shows && f.logs == 1 && f.log[0] == START_UNREADABLE && f.waits == 1); ++cases;
    /* A code only fails at the second look: not twice, so not shown. */
    f = zero; n[0] = pad; n[0].first = 0; run(&f, n, 1);
    assert(!f.shows && f.log[0] == START_NONE); ++cases;
    /* No code at the first look, whatever the number says. */
    f = zero; n[0] = pad; n[0].readable = 0; run(&f, n, 1);
    assert(!f.shows && f.logs == 1 && f.log[0] == START_UNREADABLE && f.waits == 1); ++cases;

    /* Setup or Windows' installation at either look, or started under a box. */
    f = zero; f.busy_at = 1; n[0] = pad; run(&f, n, 1);
    assert(!f.shows && !f.walks && f.logs == 1 && f.log[0] == START_BUSY); ++cases;
    f = zero; f.busy_at = 2; run(&f, n, 1);
    assert(!f.shows && !f.told_calls && f.logs == 1 && f.log[0] == START_BUSY); ++cases;
    f = zero; f.busy_after_show = 1; n[1] = pad; n[1].id = "USB\\B"; run(&f, n, 2);
    assert(f.shows == 1 && f.logs == 2 && f.log[1] == START_BUSY); ++cases;

    /* It begins after the last look: the mark goes back, no box. */
    f = zero; f.busy_mark = 1; run(&f, n, 2);
    assert(!f.shows && f.told_calls == 1 && f.untold == 1 && f.logs == 2 &&
           f.log[0] == START_CLOSED && f.log[1] == START_BUSY); ++cases;
    /* The box did not come up or was closed for Setup; the next one is tried. */
    f = zero; f.no_box = 1; run(&f, n, 2);
    assert(f.shows == 2 && f.untold == 2 && f.logs == 2 && f.log[0] == START_CLOSED); ++cases;
    /* The program ends during the second look, then between mark and box. */
    f = zero; f.stop_poll = 2; run(&f, n, 1);
    assert(!f.shows && !f.told_calls && !f.logs); ++cases;
    f = zero; f.stop_mark = 1; run(&f, n, 1);
    assert(!f.shows && f.told_calls == 1 && f.untold == 1 && f.log[0] == START_CLOSED); ++cases;

    /* Once in a logon, and the program's end. */
    f = zero; f.known = 1; run(&f, n, 1);
    assert(!f.shows && f.told_calls == 1 && !f.untold && f.logs == 1 && f.log[0] == START_TOLD); ++cases;
    for (i = 1; i <= 2; ++i, ++cases) {
        f = zero; f.stop_at = (int)i; run(&f, n, 1);
        assert(!f.shows && !f.logs && f.waits == i);
    }

    /* Each device its own message, one good one between, and the bound. */
    for (i = 0; i < 12; ++i) {
        n[i] = pad;
        sprintf(ids[i], "USB\\%u", i);
        n[i].id = ids[i];
    }
    n[1].first = n[1].second = 0;
    f = zero; run(&f, n, 3);
    assert(f.shows == 2 && !strcmp(f.shown[0], "USB\\0") && !strcmp(f.shown[1], "USB\\2")); ++cases;
    f = zero; run(&f, n, 12);
    assert(f.shows == MON_START_MAX); ++cases;
    printf("PASS drivers not started: %u cases\n", cases);
    return 0;
}
