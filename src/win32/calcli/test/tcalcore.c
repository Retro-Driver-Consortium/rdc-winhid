/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "calcore.h"
#include "monstream.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)

enum scenario {
    NORMAL, RETRY, FAIL_TWICE, OVERFLOW, INACTIVE, CAP, DISPLAY, CANCEL,
    MOTION, MULTIPLE, WRONG_TOOL, DISCONTINUITY, PREVIEW_IDLE, PREVIEW_LONG,
    PREVIEW_RETRY, NO_LIFT, BAD_BEGIN, BAD_READ, DISPLAY_ON_POLL,
    DISPLAY_IDLE_TARGET, DISPLAY_IDLE_PREVIEW, FIRST_TOUCH, HELD_AT_START,
    SKEWED, LAST_MISSED
};

struct fake {
    struct rdch_cap producer;
    rdch_u32 now, sequence, drawn, last_read, preview_start;
    rdch_u32 held_at[5];
    unsigned draws, redraws, target, ends, enters, leaves, reads, saves;
    unsigned target_order[5], rotation, max_trace, preview_calls, changed;
    unsigned fixture, path_reply, bad_save;
    enum scenario scenario;
    enum rdch_cap_result candidate, confirm;
    int preview, cleared, overflow_sent;
    struct mon_stream stream;
    unsigned stream_frames;
    int stream_busy;
    rdch_u32 stream_since, stream_after; /* no frame is seen before since + after */
    unsigned stream_closing;     /* starts answered busy after a finished check */
    unsigned stream_starts;
    int stream_gone;             /* starts after the first one find the port gone */
    int stream_refused;          /* starts after the first one find it verified */
    /* The producer drops these starts itself (its port would not reopen or
     * read): from the first one to the last, 1 being the first check. */
    unsigned dropped_from, dropped_to;
};

static const struct rdch_cal_point inset[4] = {
    {8192, 8192}, {57343, 8192}, {8192, 57343}, {57343, 57343}
};

static rdch_u32 now_ms(void *ctx)
{
    return ((struct fake *)ctx)->now;
}

static int authorized(void *ctx, rdch_u32 op, const void *owner)
{
    (void)op;
    return ctx == owner;
}

static int allowed(void *ctx, rdch_u32 op, unsigned kind, unsigned flags)
{
    (void)ctx;
    (void)op;
    (void)kind;
    (void)flags;
    return 1;
}

static int locator_busy(void *ctx)
{
    (void)ctx;
    return 0;
}

static int enter(void *ctx, unsigned kind)
{
    struct fake *f = ctx;
    CHECK(kind == f->producer.lease.kind);
    ++f->enters;
    return f->scenario == FIRST_TOUCH; /* known up: no lift follows */
}

static void leave(void *ctx, unsigned kind)
{
    struct fake *f = ctx;
    (void)kind;
    ++f->leaves;
}

static enum rdch_cap_result candidate(void *ctx, unsigned flags, const void *owner,
                                      rdch_u32 token, const struct rdch_cal_record *record)
{
    struct fake *f = ctx;
    CHECK(owner == f && record->revision != 0);
    CHECK(flags == RDCH_CAP_VERIFY ? token == (f->stream.id ? f->stream.id : 123) :
          flags == RDCH_CAP_SAVE_FIT ? token == f->producer.lease.value : token == 0);
    if (flags == RDCH_CAP_VERIFY && f->stream.id) {
        CHECK(f->stream.owner == owner);
        CHECK(f->stream.state == (record->verified ? RDCH_STREAM_VERIFIED : RDCH_STREAM_NO_FRAMES));
        CHECK(record->mode == 4 && record->revision == f->producer.installed.revision + 1);
    }
    return f->candidate;
}

static enum rdch_cap_result confirm(void *ctx, const void *owner,
                                    const rdch_u8 *expected, rdch_u8 *actual)
{
    struct fake *f = ctx;
    CHECK(owner == f);
    memcpy(actual, expected, RDCH_CAL_BYTES);
    return f->confirm;
}

static const struct rdch_cap_host host = {
    now_ms, authorized, allowed, locator_busy, enter, leave, candidate, confirm
};

static int call(void *ctx, rdch_u32 code, const rdch_u8 *in, unsigned inlen,
                rdch_u8 *out, unsigned cap, unsigned *written)
{
    struct fake *f = ctx;
    enum rdch_cap_result result;

    if (code == RDCHCTL_CAL_STREAM) {
        unsigned command = rdch_get16(in + 14);
        CHECK(command >= 1 && command <= 3);
        CHECK(inlen == (command == 1 ? 28U : 24U));
        CHECK(cap == (command == 3 ? 24U : 32U));
        memcpy(out, in, 24);
        rdch_put16(out + 2, (rdch_u16)(cap - 24));
        if (command == 1) {
            CHECK(rdch_get32(in + 24) == f->producer.installed.revision);
            result = f->stream_refused && f->stream_starts ? RDCH_CAP_REFUSED :
                     f->stream_gone && f->stream_starts ? RDCH_CAP_STALE :
                     f->stream_closing && f->stream_starts ? RDCH_CAP_BUSY : RDCH_CAP_OK;
            if (result) {
                if (result == RDCH_CAP_BUSY) --f->stream_closing;
                rdch_put16(out + 2, 0);
                rdch_put32(out + 16, 0);
                rdch_put16(out + 20, (rdch_u16)result);
                *written = 24;
                return CAL_OK;
            }
            ++f->stream_starts;
            mon_stream_start(&f->stream, f, 123, f->now);
            if (f->stream_busy) mon_stream_port_busy(&f->stream, f->now);
            if (f->stream_starts >= f->dropped_from && f->stream_starts <= f->dropped_to)
                mon_stream_cancel(&f->stream, f->now);
            rdch_put32(out + 16, f->stream.id);
            rdch_put32(out + 24, RDCH_STREAM_MS);
            rdch_put32(out + 28, 0);
        } else {
            CHECK(f->stream.id == rdch_get32(in + 16));
            if (command == 3) mon_stream_cancel(&f->stream, f->now);
            else {
                rdch_put32(out + 24, f->stream.state);
                rdch_put32(out + 28, 0);
            }
        }
        *written = cap;
        return CAL_OK;
    }
    if (code == RDCHCTL_CAL_READ) {
        CHECK(!f->reads || f->now - f->last_read >= 20);
        ++f->reads;
        f->last_read = f->now;
    }
    if (code == RDCHCTL_CAL_END)
        ++f->ends;
    if (code == RDCHCTL_CAL_SAVE) {
        CHECK(inlen == 88 && cap == 32);
        ++f->saves;
    }
    result = rdch_cap_call(&f->producer, code, f, in, inlen, out, cap, written);
    if (result == RDCH_CAP_OK && code == RDCHCTL_CAL_IDENTITY && f->path_reply) {
        static const char path[] = "Enum\\RDC/Touch\\Parameters";
        out[26] = 4;
        if (f->path_reply == 4) {
            CHECK(cap == 485);
            memset(out + 226, 'P', 259);
            out[224] = 3;
            out[225] = 1;
            *written = cap;
            out[2] = (rdch_u8)(*written - 24);
            out[3] = (rdch_u8)((*written - 24) >> 8);
        } else if (f->path_reply != 1) {
            CHECK(cap >= 226 + sizeof path - 1);
            memcpy(out + 226, path, sizeof path - 1);
            *written = 226 + sizeof path - 1;
            out[224] = (rdch_u8)(sizeof path - 1);
            out[225] = 0;
            out[2] = (rdch_u8)(*written - 24);
            out[3] = 0;
            if (f->path_reply == 3) out[226] = 0;
        }
    }
    if (result == RDCH_CAP_OK && code == RDCHCTL_CAL_SAVE) {
        if (f->bad_save == 1) out[22] = 1;
        if (f->bad_save == 2) out[16] ^= 1;
        if (f->bad_save == 3) *written = 28;
        if (f->bad_save == 4) *written = cap + 1;
    }
    if (result == RDCH_CAP_OK && code == RDCHCTL_CAL_BEGIN && f->scenario == BAD_BEGIN)
        out[32] = out[33] = out[34] = out[35] = 0;
    if (result == RDCH_CAP_OK && code == RDCHCTL_CAL_READ && f->scenario == BAD_READ)
        out[24] = 17;
    return result;
}

static struct rdch_cal_point raw_point(struct fake *f)
{
    struct rdch_cal_point p = inset[f->target];

    switch (f->fixture) {
    case 1:
        p.x = f->target & 1 ? 0 : 65535U;
        p.y = f->target & 2 ? 65535U : 0;
        break;
    case 2:
        p.x = f->target & 2 ? 65535U : 0;
        p.y = f->target & 1 ? 65535U : 0;
        break;
    }
    if ((f->scenario == RETRY || f->scenario == OVERFLOW || f->scenario == CAP ||
         f->scenario == FAIL_TWICE) && !f->target &&
        (f->draws <= 4 || f->scenario == FAIL_TWICE))
        p.x -= 8000;
    /* A real screen's four touches are not the corners of a rectangle. */
    if (f->scenario == SKEWED && f->target == 3) {
        p.x += 400;
        p.y -= 320;
    }
    return p;
}

static void sleep_ms(void *ctx, rdch_u32 ms)
{
    struct fake *f = ctx;
    rdch_u32 elapsed;
    struct rdch_cal_point p;
    unsigned flags = RDCH_CAP_DOWN, i;

    f->now += ms;
    rdch_cap_tick(&f->producer);
    mon_stream_tick(&f->stream, f->now);
    if (f->stream_frames && f->now - f->stream_since >= f->stream_after && mon_stream_running(&f->stream)) {
        --f->stream_frames;
        mon_stream_frame(&f->stream, 2, f->now);
    }
    if (f->preview) {
        if (f->scenario != PREVIEW_IDLE && f->scenario != DISPLAY_IDLE_PREVIEW)
            rdch_cap_sample(&f->producer, 32768, 32768, RDCH_CAP_DOWN);
        return;
    }
    if (!f->draws || f->scenario == DISPLAY_IDLE_TARGET ||
        (f->scenario == LAST_MISSED && f->target == 3))
        return;
    elapsed = f->now - f->drawn;
    p = raw_point(f);
    if (f->scenario == OVERFLOW && !f->overflow_sent) {
        f->overflow_sent = 1;
        for (i = 0; i < 18; ++i)
            rdch_cap_sample(&f->producer, p.x, p.y, i & 1);
        return;
    }
    if (f->scenario == CAP && elapsed < 29700)
        return;
    if ((elapsed <= 20 && !(f->scenario == NO_LIFT && f->target == 1) &&
         !((f->scenario == FIRST_TOUCH || f->scenario == HELD_AT_START) && !f->target)) ||
        (f->scenario == HELD_AT_START && !f->target && elapsed > 1000 && elapsed <= 1040) ||
        (f->scenario == CAP && elapsed == 29700))
        flags = 0;
    if (f->target == 0 && elapsed >= 300 && elapsed < 380) {
        switch (f->scenario) {
        case MULTIPLE: flags |= RDCH_CAP_MULTIPLE; break;
        case WRONG_TOOL: flags |= RDCH_CAP_WRONG_TOOL; break;
        case DISCONTINUITY: flags |= RDCH_CAP_DISCONTINUITY; break;
        default: break;
        }
    }
    if (f->scenario == MOTION && f->target == 0 && elapsed >= 320)
        p.x += 2048;
    rdch_cap_sample(&f->producer, p.x, p.y, flags);
}

static void show_target(void *ctx, unsigned index, enum cal_target_state state)
{
    struct fake *f = ctx;

    CHECK(index < 4);
    if (state == CAL_TARGET_START) {
        if (f->draws)
            f->held_at[f->draws - 1] = f->now - f->drawn;
        CHECK(f->draws < 5);
        f->target_order[f->draws++] = index;
    } else {
        CHECK(index == f->target);
        ++f->redraws;
    }
    f->target = index;
    f->drawn = f->now;
    if (f->scenario == INACTIVE) {
        f->now += 5000;
        rdch_cap_tick(&f->producer);
    }
    if (f->scenario == DISPLAY)
        f->changed = 1;
}

static void show_preview(void *ctx, const struct rdch_cal_point *points, unsigned count)
{
    struct fake *f = ctx;

    if (!f->preview) {
        CHECK(points != NULL && count == 0);
        f->preview = 1;
        f->preview_start = f->now;
    } else if (!count) {
        CHECK(points == NULL);
        f->cleared = 1;
    } else {
        ++f->preview_calls;
        CHECK(count <= 256);
        CHECK(points[0].x > 32000 && points[0].x < 34000);
        CHECK(points[0].y > 32000 && points[0].y < 34000);
        f->max_trace = count;
    }
}

static enum cal_key poll_key(void *ctx)
{
    struct fake *f = ctx;
    rdch_u32 elapsed = f->now - f->preview_start;

    if (f->scenario == CANCEL)
        return CAL_KEY_CANCEL;
    if (f->scenario == DISPLAY_ON_POLL ||
        (f->scenario == DISPLAY_IDLE_TARGET && f->now - f->drawn >= 40) ||
        (f->scenario == DISPLAY_IDLE_PREVIEW && f->preview && elapsed >= 40))
        f->changed = 1;
    if (!f->preview || f->scenario == PREVIEW_IDLE || f->scenario == DISPLAY_IDLE_PREVIEW ||
        f->scenario == CAP)
        return CAL_KEY_NONE;
    if (f->scenario == PREVIEW_RETRY)
        return CAL_KEY_RETRY;
    if (f->scenario == PREVIEW_LONG && elapsed < 6000)
        return CAL_KEY_NONE;
    return f->max_trace ? CAL_KEY_ACCEPT : CAL_KEY_NONE;
}

static unsigned display_rotation(void *ctx)
{
    return ((struct fake *)ctx)->rotation;
}

static int display_changed(void *ctx)
{
    return ((struct fake *)ctx)->changed != 0;
}

static void setup(struct fake *f, struct cal_session *s, enum scenario scenario, unsigned fixture)
{
    struct rdch_cap_route route = {17, 71, (1U << RDCH_ST_KIND_SCREEN), 1,
                                  {0, 65535U, 0, 65535U}, 3, 7, "test:id", NULL, 0};
    struct cal_link link;

    memset(f, 0, sizeof *f);
    f->scenario = scenario;
    f->fixture = fixture;
    f->rotation = 90;
    f->now = (rdch_u32)0xffffff00UL;
    if (fixture == 3) {
        route.bounds[0] = 1000;
        route.bounds[1] = 21000;
        route.bounds[2] = 5000;
        route.bounds[3] = 45000;
        route.kinds = 1U << RDCH_ST_KIND_PEN;
        route.store = 1;
    }
    rdch_cap_init(&f->producer, &host, f, &f->sequence);
    rdch_cap_start(&f->producer, &route, NULL);
    link.ctx = f;
    link.call = call;
    CHECK(cal_session_open(s, &link, route.id, route.generation,
                          fixture == 3 ? RDCH_ST_KIND_PEN : RDCH_ST_KIND_SCREEN,
                          fixture == 3 ? CAL_PEN : CAL_FINGER) == CAL_OK);
    CHECK(s->identity.store == route.store && s->identity.binding_len == 7);
    CHECK(s->identity.revision == 0 && !strcmp(s->identity.binding, "test:id"));
}

static enum cal_result capture(struct fake *f, struct cal_session *s,
                               struct rdch_cal_record *record)
{
    struct cal_clock clock;
    struct cal_ui ui;
    struct cal_options opts = {0, 0, 0, 0, 0};

    clock.ctx = ui.ctx = f;
    clock.now_ms = now_ms;
    clock.sleep_ms = sleep_ms;
    ui.show_target = show_target;
    ui.show_preview = show_preview;
    ui.poll_key = poll_key;
    ui.display_rotation = display_rotation;
    ui.display_changed = display_changed;
    if (f->fixture == 3) {
        opts.tuple = 1;
        opts.protocol = 1;
        opts.verified = 9600;
    }
    if (f->scenario == CAP)
        opts.hold_ms = 100;
    if (f->scenario == NO_LIFT || f->scenario == LAST_MISSED)
        opts.target_seconds = 5;
    return cal_session_capture(s, &clock, &ui, &opts, record);
}

static void ended(const struct fake *f, const struct cal_session *s)
{
    CHECK(f->enters == 1 && f->leaves == 1 && f->ends == 1);
    CHECK(!s->lease && !s->write && !f->producer.lease.value && !f->producer.count);
}

static void fits(void)
{
    static const rdch_i32 q[3][6] = {
        {8192, 0, 0, 0, 8192, 0},
        {-6144, 0, 7168, 0, 6144, 1024},
        {0, 6144, 1024, 6144, 0, 1024}
    };
    struct cal_session s;
    struct rdch_cal_record record;
    struct fake f;
    unsigned i;

    for (i = 0; i < 4; ++i) {
        setup(&f, &s, NORMAL, i);
        CHECK(capture(&f, &s, &record) == CAL_OK);
        CHECK(s.lease && f.draws == 4 && f.cleared && !f.ends);
        CHECK(record.revision == 0 && record.points == 4);
        if (i < 3) {
            CHECK(record.mode == 2 && record.rotation == 90);
            CHECK(!memcmp(record.q, q[i], sizeof record.q));
        } else {
            CHECK(record.mode == 4 && record.rotation == 0);
            CHECK(record.protocol == 1 && record.verified == 9600);
        }
        CHECK(cal_session_end(&s) == CAL_OK);
        ended(&f, &s);
    }
}

/* Every point is its own touch: the fit is that of the four touched
 * places, and with the last one missing there is none. */
static void four_touches(void)
{
    struct cal_session s;
    struct rdch_cal_record record = {0}, expected = {0};
    struct rdch_cal_point source[4];
    struct fake f;
    unsigned i, retry;

    for (i = 0; i < 4; ++i)
        source[i] = inset[i];
    source[3].x += 400;
    source[3].y -= 320;
    expected.rotation = 90;
    CHECK(rdch_cal_fit_affine(&expected, source, inset, 0, 0, &retry) == RDCH_CAL_FIT_OK);
    setup(&f, &s, SKEWED, 0);
    CHECK(capture(&f, &s, &record) == CAL_OK && f.draws == 4);
    CHECK(!memcmp(record.q, expected.q, sizeof record.q));
    CHECK(cal_session_end(&s) == CAL_OK);
    ended(&f, &s);

    memset(&record, 0, sizeof record);
    setup(&f, &s, LAST_MISSED, 0);
    CHECK(capture(&f, &s, &record) == CAL_TIMEOUT);
    CHECK(f.draws == 4 && f.target == 3 && !f.preview && !record.points && !f.saves);
    ended(&f, &s);
}

static void acquisitions(void)
{
    static const enum scenario restarts[] = {MOTION, MULTIPLE, WRONG_TOOL, DISCONTINUITY};
    struct cal_session s;
    struct rdch_cal_record record;
    struct fake f;
    unsigned i;

    for (i = RETRY; i <= OVERFLOW; ++i) {
        setup(&f, &s, (enum scenario)i, 0);
        {
            enum cal_result actual = capture(&f, &s, &record);
            if (actual != (i == FAIL_TWICE ? CAL_RETRY_OR_CANCEL : CAL_OK))
                fprintf(stderr, "scenario %u, result %d, targets %u, last target %u\n",
                        i, actual, f.draws, f.target);
            CHECK(actual == (i == FAIL_TWICE ? CAL_RETRY_OR_CANCEL : CAL_OK));
        }
        CHECK(f.draws == 5 && f.target_order[4] == 0);
        CHECK(f.redraws == (i == OVERFLOW ? 1U : 0U));
        if (i != FAIL_TWICE)
            CHECK(cal_session_end(&s) == CAL_OK);
        ended(&f, &s);
    }
    /* The first touch after the start is point 1; a finger held across the
     * start is not, until it has lifted and touched again. */
    setup(&f, &s, FIRST_TOUCH, 0);
    CHECK(capture(&f, &s, &record) == CAL_OK);
    CHECK(f.draws == 4 && f.held_at[0] < 700U);
    CHECK(cal_session_end(&s) == CAL_OK);
    ended(&f, &s);
    setup(&f, &s, HELD_AT_START, 0);
    CHECK(capture(&f, &s, &record) == CAL_OK);
    CHECK(f.draws == 4 && f.held_at[0] >= 1400U);
    CHECK(cal_session_end(&s) == CAL_OK);
    ended(&f, &s);
    for (i = 0; i < sizeof restarts / sizeof restarts[0]; ++i) {
        setup(&f, &s, restarts[i], 0);
        CHECK(capture(&f, &s, &record) == CAL_OK);
        CHECK(f.held_at[0] >= (restarts[i] == MOTION ? 720U : 780U));
        CHECK(cal_session_end(&s) == CAL_OK);
        ended(&f, &s);
    }
}

static void exits(void)
{
    static const struct {
        enum scenario scenario;
        enum cal_result result;
    } cases[] = {
        {INACTIVE, CAL_EXPIRED}, {CAP, CAL_EXPIRED}, {DISPLAY, CAL_DISPLAY_CHANGED},
        {CANCEL, CAL_CANCELLED}, {PREVIEW_IDLE, CAL_TIMEOUT},
        {PREVIEW_RETRY, CAL_PREVIEW_RETRY}, {NO_LIFT, CAL_TIMEOUT},
        {BAD_BEGIN, CAL_MALFORMED}, {BAD_READ, CAL_MALFORMED}
    };
    struct cal_session s;
    struct rdch_cal_record record = {0};
    struct fake f;
    unsigned i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        setup(&f, &s, cases[i].scenario, 0);
        CHECK(capture(&f, &s, &record) == cases[i].result);
        CHECK(record.points == 0);
        if (cases[i].scenario == NO_LIFT)
            CHECK(f.draws == 2 && f.target == 1);
        if (f.preview)
            CHECK(f.cleared);
        if (cases[i].scenario == CAP) {
            CHECK(f.draws == 5 && f.preview);
            CHECK(f.now - f.producer.expired_lease.stamp == 180000UL);
        }
        ended(&f, &s);
    }
    setup(&f, &s, PREVIEW_LONG, 0);
    CHECK(capture(&f, &s, &record) == CAL_OK);
    CHECK(f.max_trace == 256 && f.cleared);
    CHECK(cal_session_end(&s) == CAL_OK);
    ended(&f, &s);
}

static void idle_display_change(int preview)
{
    struct cal_session s;
    struct rdch_cal_record record = {0};
    struct fake f;

    setup(&f, &s, preview ? DISPLAY_IDLE_PREVIEW : DISPLAY_IDLE_TARGET, 0);
    if (preview) {
        CHECK(capture(&f, &s, &record) == CAL_DISPLAY_CHANGED && f.preview && f.cleared);
        CHECK(f.now - f.preview_start == 40);
    } else {
        CHECK(capture(&f, &s, &record) == CAL_DISPLAY_CHANGED && f.draws == 1 && !f.preview);
        CHECK(f.now - f.drawn == 40);
    }
    CHECK(f.changed && !record.points && !f.saves);
    ended(&f, &s);
}

static void writes(void)
{
    static const enum cal_result failures[] = {CAL_STALE, CAL_EXPIRED, CAL_INVALID,
                                                CAL_DISPLAY_CHANGED};
    struct cal_session s;
    struct rdch_cal_record record;
    struct fake f;
    unsigned i;

    for (i = 0; i < sizeof failures / sizeof failures[0]; ++i) {
        setup(&f, &s, NORMAL, 0);
        CHECK(capture(&f, &s, &record) == CAL_OK);
        switch (failures[i]) {
        case CAL_STALE: f.candidate = RDCH_CAP_STALE; break;
        case CAL_EXPIRED: f.now += 5000; break;
        case CAL_INVALID: f.candidate = RDCH_CAP_INVALID; break;
        default: f.scenario = DISPLAY_ON_POLL; break;
        }
        CHECK(cal_session_save(&s, &record, 1, RDCH_CAP_SAVE_FIT, 0) == failures[i]);
        CHECK(f.saves == (failures[i] != CAL_DISPLAY_CHANGED && failures[i] != CAL_EXPIRED));
        ended(&f, &s);
    }
    for (i = 0; i < 2; ++i) {
        setup(&f, &s, NORMAL, 0);
        CHECK(capture(&f, &s, &record) == CAL_OK);
        CHECK(cal_session_save(&s, &record, 1, RDCH_CAP_SAVE_FIT, 0) == CAL_OK);
        CHECK(!s.lease && s.write && f.leaves == 1);
        f.confirm = i ? RDCH_CAP_DEFERRED : RDCH_CAP_OK;
        CHECK(cal_session_apply(&s) == (i ? CAL_DEFERRED : CAL_OK));
        CHECK(!s.write && !f.producer.write.value && !f.ends);
        CHECK(f.producer.installed.revision == (i ? 0U : 1U));
    }
    for (i = 1; i <= 4; ++i) {
        setup(&f, &s, NORMAL, 0);
        CHECK(capture(&f, &s, &record) == CAL_OK);
        f.bad_save = i;
        CHECK(cal_session_save(&s, &record, 1, RDCH_CAP_SAVE_FIT, 0) == CAL_MALFORMED);
        CHECK(f.ends == 1 && !s.write && !f.producer.write.value);
    }

    setup(&f, &s, NORMAL, 0);
    CHECK(capture(&f, &s, &record) == CAL_OK);
    f.scenario = CANCEL;
    CHECK(cal_session_save(&s, &record, 1, RDCH_CAP_SAVE_FIT, 0) == CAL_CANCELLED);
    CHECK(!f.saves);
    ended(&f, &s);

    for (i = 0; i < 2; ++i) {
        setup(&f, &s, NORMAL, 0);
        CHECK(capture(&f, &s, &record) == CAL_OK);
        CHECK(cal_session_save(&s, &record, 1, RDCH_CAP_SAVE_FIT, 0) == CAL_OK);
        if (i) f.now += 60000;
        else f.confirm = RDCH_CAP_STALE;
        CHECK(cal_session_apply(&s) == (i ? CAL_EXPIRED : CAL_STALE));
        CHECK(f.ends == 1 && !s.write && !f.producer.write.value);
    }
    for (i = RDCH_CAP_RESET; i <= RDCH_CAP_REAPPLY; ++i) {
        static const struct rdch_cal_record reset = {0};
        setup(&f, &s, NORMAL, 0);
        record = reset;
        CHECK(cal_session_save(&s, &record, 1, (enum rdch_cap_save)i,
                               i == RDCH_CAP_VERIFY ? 123 : 0) == CAL_OK);
        CHECK(cal_session_end(&s) == CAL_OK);
        CHECK(f.ends == 1 && !f.producer.write.value);
    }
}

static void identity_paths(void)
{
    struct fake f;
    struct cal_session s;
    struct cal_link link;
    unsigned reply;

    setup(&f, &s, NORMAL, 0);
    link = s.link;
    for (reply = 1; reply <= 4; ++reply) {
        f.path_reply = reply;
        CHECK(cal_session_open(&s, &link, 17, 71, RDCH_ST_KIND_SCREEN, CAL_FINGER) ==
              (reply == 3 ? CAL_MALFORMED : CAL_OK));
        if (reply == 1) CHECK(s.identity.store == 4 && !s.identity.registry_path[0]);
        if (reply == 2)
            CHECK(s.identity.store == 4 &&
                  !strcmp(s.identity.registry_path, "Enum\\RDC/Touch\\Parameters"));
        if (reply == 4) CHECK(strlen(s.identity.registry_path) == 259);
    }
}

static int cancel_stream(void)
{
    return 1;
}

static const struct fake *cancel_at_fake;
static rdch_u32 cancel_at;

static int cancel_late(void)
{
    return cancel_at_fake->now - cancel_at < 100000UL; /* the clock wraps */
}

/* Checks are repeated until CAL_STREAM_WAIT_MS has passed. */
static void stream_waits(void)
{
    enum { LATE, SILENT, ESCAPE, CLOSING, GONE, STUCK, TAKEN, CASES };
    struct fake f;
    struct cal_session s;
    struct cal_clock clock;
    rdch_u32 id, start, took;
    unsigned attempt;
    int verified;
    enum cal_result result;

    for (attempt = 0; attempt < CASES; ++attempt) {
        setup(&f, &s, NORMAL, 0);
        clock.ctx = &f;
        clock.now_ms = now_ms;
        clock.sleep_ms = sleep_ms;
        start = f.now;
        if (attempt == LATE || attempt == CLOSING) {
            f.stream_frames = 3;
            f.stream_since = start;
            f.stream_after = 4500;
        }
        if (attempt == CLOSING) f.stream_closing = 3;
        if (attempt == STUCK) f.stream_closing = 100000;
        if (attempt == GONE) f.stream_gone = 1;
        if (attempt == TAKEN) f.stream_refused = 1;
        cancel_at_fake = &f;
        cancel_at = start + 6000;
        result = cal_session_stream(&s, &clock, attempt == ESCAPE ? cancel_late : NULL,
                                    &id, &verified);
        took = f.now - start;
        if (attempt == LATE || attempt == CLOSING)
            CHECK(result == CAL_OK && id && verified && took >= 4500 && took < 6000);
        else if (attempt == SILENT)
            CHECK(result == CAL_OK && id && !verified && f.stream_starts >= 5 &&
                  took >= CAL_STREAM_WAIT_MS && took < CAL_STREAM_WAIT_MS + 2500);
        else if (attempt == ESCAPE)
            CHECK(result == CAL_CANCELLED && !verified && took >= 6000 && took < 6500);
        else if (attempt == GONE)
            CHECK(result == CAL_STALE && took < 2500);
        else if (attempt == STUCK)
            CHECK(result == CAL_OK && id && !verified && f.stream_starts == 1 &&
                  took >= 2000 + CAL_STREAM_BUSY_MS && took < 2500 + CAL_STREAM_BUSY_MS);
        else
            CHECK(result == CAL_OK && id && !verified && f.stream_starts == 1 && took < 2500);
    }
}

/* A check the producer cancels is not the person's Esc. */
static void stream_dropped(void)
{
    enum { FIRST, REPEAT, GONE_FIRST, GONE_REPEAT, ESCAPED, CASES };
    struct fake f;
    struct cal_session s;
    struct cal_clock clock;
    rdch_u32 id, start, took;
    unsigned attempt;
    int verified;
    enum cal_result result;

    for (attempt = 0; attempt < CASES; ++attempt) {
        setup(&f, &s, NORMAL, 0);
        clock.ctx = &f;
        clock.now_ms = now_ms;
        clock.sleep_ms = sleep_ms;
        start = f.now;
        f.dropped_from = attempt == REPEAT || attempt == GONE_REPEAT ? 2 : 1;
        f.dropped_to = attempt == FIRST ? 1 : attempt == REPEAT ? 2 : 100000;
        if (attempt == FIRST || attempt == REPEAT) {
            f.stream_frames = 3;
            f.stream_since = start;
            f.stream_after = 4500;
        }
        cancel_at_fake = &f;
        cancel_at = start + 3000;
        result = cal_session_stream(&s, &clock, attempt == ESCAPED ? cancel_late : NULL,
                                    &id, &verified);
        took = f.now - start;
        if (attempt == FIRST || attempt == REPEAT)
            CHECK(result == CAL_OK && id && verified && took >= 4500 && took < 7000);
        else if (attempt == ESCAPED)
            CHECK(result == CAL_CANCELLED && took >= 3000 && took < 3500);
        else
            CHECK(result == CAL_STREAM_LOST && !verified &&
                  took >= CAL_STREAM_WAIT_MS && took < CAL_STREAM_WAIT_MS + 2500);
    }
}

static void stream_after_repair(void)
{
    struct fake f;
    struct cal_session s;
    struct cal_link link;
    struct cal_clock clock;
    struct rdch_cal_record record;
    rdch_u32 id;
    unsigned attempt;
    int verified;

    for (attempt = 0; attempt < 4; ++attempt) {
        setup(&f, &s, NORMAL, 0);
        clock.ctx = &f;
        clock.now_ms = now_ms;
        clock.sleep_ms = sleep_ms;
        link = s.link;

        cal_stream_record(&record, 1, 2, 0);
        CHECK(cal_session_save(&s, &record, 1, RDCH_CAP_REPAIR, 0) == CAL_OK);
        CHECK(cal_session_apply(&s) == CAL_OK);
        CHECK(cal_session_open(&s, &link, 17, 71, RDCH_ST_KIND_SCREEN, CAL_FINGER) == CAL_OK);
        CHECK(s.identity.revision == 1 && f.producer.installed.mode == 4);
        if (attempt == 0) f.stream_frames = 3;
        if (attempt == 2) {
            CHECK(cal_session_stream(&s, &clock, cancel_stream, &id, &verified) == CAL_CANCELLED);
            CHECK(!id && f.stream.state == RDCH_STREAM_CANCELLED);
            continue;
        }
        if (attempt == 3) {
            f.stream_busy = 1;
            CHECK(cal_session_stream(&s, &clock, NULL, &id, &verified) == CAL_SERIAL_PORT_BUSY);
            CHECK(!id && !verified && f.producer.installed.revision == 1);
            continue;
        }
        CHECK(cal_session_stream(&s, &clock, NULL, &id, &verified) == CAL_OK);
        CHECK(id && verified == (attempt == 0));
        cal_stream_record(&record, 1, 2, verified ? 9600 : 0);
        CHECK(cal_session_save(&s, &record, 2, RDCH_CAP_VERIFY, id) == CAL_OK);
        CHECK(cal_session_apply(&s) == CAL_OK);
        CHECK(f.producer.installed.revision == 2);
        CHECK(f.producer.installed.verified == (verified ? 9600UL : 0));

        f.producer.lease.value = 99;
        f.producer.lease.owner = &f;
        f.producer.lease.kind = RDCH_ST_KIND_SCREEN;
        f.producer.lease.stamp = f.producer.renewed = f.now;
        sleep_ms(&f, 4999);
        CHECK(f.producer.lease.value);
        sleep_ms(&f, 1);
        CHECK(!f.producer.lease.value && f.producer.expired_lease.value == 99);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2) {
        if (!strcmp(argv[1], "idle-target"))
            idle_display_change(0);
        else if (!strcmp(argv[1], "idle-preview"))
            idle_display_change(1);
        else
            return 2;
        return 0;
    }
    idle_display_change(0);
    idle_display_change(1);
    stream_after_repair();
    stream_waits();
    stream_dropped();
    identity_paths();
    fits();
    four_touches();
    acquisitions();
    exits();
    writes();
    puts("PASS calibration client session tests");
    return 0;
}
