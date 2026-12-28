/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calcore.h"

/* Record 0013, sections 5.1 and 6.3. */
#define HEADER_BYTES 24U
#define READ_BYTES 224U
#define IDENTITY_BYTES 224U
#define IDENTITY_MAX (IDENTITY_BYTES + 2U + 259U)
#define PREVIEW_POINTS 256U
#define READ_MS 20U
#define LEASE_IDLE_MS 5000UL
#define LEASE_CAP_MS 180000UL
#define PREVIEW_IDLE_MS 30000U
#define UNSTABLE_FLAGS (RDCH_CAP_MULTIPLE | RDCH_CAP_WRONG_TOOL | \
                        RDCH_CAP_DISCONTINUITY)

static const struct rdch_cal_point targets[4] = {
    {8192, 8192}, {57343, 8192}, {8192, 57343}, {57343, 57343}
};

struct capture {
    struct cal_session *session;
    const struct cal_clock *clock;
    rdch_u32 start, last_read, idle, cap, last_sample;
    rdch_u16 bounds[4];
    int read_started, up;
    rdch_u8 reply[READ_BYTES];
    struct rdch_cal_point source[4], trace[PREVIEW_POINTS];
};

struct hold {
    struct rdch_cal_point first;
    rdch_u32 start, x, y, count;
};

static unsigned get16(const rdch_u8 *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

static rdch_u32 get32(const rdch_u8 *p)
{
    return get16(p) | (rdch_u32)get16(p + 2) << 16;
}

static void put16(rdch_u8 *p, unsigned v)
{
    p[0] = (rdch_u8)v;
    p[1] = (rdch_u8)(v >> 8);
}

static void put32(rdch_u8 *p, rdch_u32 v)
{
    put16(p, (rdch_u16)v);
    put16(p + 2, (rdch_u16)(v >> 16));
}

static void erase(void *p, unsigned bytes)
{
    volatile rdch_u8 *dst = p;
    while (bytes--)
        *dst++ = 0;
}

static int zero_bytes(const rdch_u8 *p, unsigned bytes)
{
    while (bytes--)
        if (*p++)
            return 0;
    return 1;
}

static enum cal_result exchange(const struct cal_session *s, rdch_u32 code,
                                unsigned flags, rdch_u32 token,
                                rdch_u8 *in, unsigned len,
                                rdch_u8 *out, unsigned cap,
                                rdch_u32 *reply_token, unsigned *reply_size)
{
    unsigned size = 0, result;
    rdch_u32 echoed;
    int transport;

    *reply_token = 0;
    if (reply_size) *reply_size = 0;
    put16(in, 1);
    put16(in + 2, len - HEADER_BYTES);
    put32(in + 4, s->id);
    put32(in + 8, s->generation);
    put16(in + 12, s->kind);
    put16(in + 14, flags);
    put32(in + 16, token);
    put32(in + 20, 0);
    transport = s->link.call(s->link.ctx, code, in, len, out, cap, &size);
    if (transport)
        return transport > 0 && transport <= CAL_UNAUTHORIZED && !size
               ? (enum cal_result)transport : CAL_MALFORMED;
    if (size < HEADER_BYTES || get16(out) != 1 ||
        get32(out + 4) != s->id || get32(out + 8) != s->generation ||
        get16(out + 12) != s->kind || get16(out + 14) != flags)
        return CAL_MALFORMED;

    result = get16(out + 20);
    echoed = get32(out + 16);
    if (result == CAL_OK) {
        *reply_token = echoed;
        if (reply_size) *reply_size = size < cap ? size : cap;
    }
    if (size > cap || get16(out + 2) != size - HEADER_BYTES || get16(out + 22))
        return CAL_MALFORMED;
    if (result == CAL_DEFERRED && code != RDCHCTL_CAL_APPLY)
        return CAL_MALFORMED;
    if (result && result != CAL_DEFERRED) {
        if (result < CAL_BUSY || result > CAL_REFUSED || echoed ||
            size != HEADER_BYTES)
            return CAL_MALFORMED;
    } else if ((code == RDCHCTL_CAL_IDENTITY ? size < IDENTITY_BYTES : size != cap) ||
               (code == RDCHCTL_CAL_BEGIN || (code == RDCHCTL_CAL_STREAM && flags == 1) ?
                    !echoed : echoed != token)) {
        return CAL_MALFORMED;
    }
    return (enum cal_result)result;
}

/* One check, as long as the producer watches the port (RDCH_STREAM_MS). */
static enum cal_result stream_once(struct cal_session *s, const struct cal_clock *clock,
                                   int (*cancel)(void), rdch_u32 *check, int *verified)
{
    rdch_u8 in[28], out[32];
    rdch_u32 token, echoed, start = clock->now_ms(clock->ctx);
    enum cal_result result;
    unsigned state;

    *check = 0;
    *verified = 0;
    put32(in + 24, s->identity.revision);
    result = exchange(s, RDCHCTL_CAL_STREAM, 1, 0, in, sizeof in,
                      out, sizeof out, &token, 0);
    if (result != CAL_OK) return result;
    if (get32(out + 24) != 2000 || get32(out + 28)) {
        result = CAL_MALFORMED;
    } else {
        for (;;) {
            if (cancel && cancel()) { result = CAL_CANCELLED; break; }
            if (clock->now_ms(clock->ctx) - start >= 3500) { result = CAL_TIMEOUT; break; }
            result = exchange(s, RDCHCTL_CAL_STREAM, 2, token, in, HEADER_BYTES,
                              out, sizeof out, &echoed, 0);
            if (result != CAL_OK) break;
            state = get16(out + 24);
            if (state > 4 || get16(out + 26) || get32(out + 28)) {
                result = CAL_MALFORMED;
                break;
            }
            /* The producer's own cancel: it could not keep the port. */
            if (state == 3) return CAL_STREAM_LOST;
            if (state == 4) return CAL_SERIAL_PORT_BUSY;
            if (state == 1 || state == 2) {
                *verified = state == 1;
                *check = token;
                return CAL_OK;
            }
            clock->sleep_ms(clock->ctx, 25);
        }
    }
    exchange(s, RDCHCTL_CAL_STREAM, 3, token, in, HEADER_BYTES,
             out, HEADER_BYTES, &echoed, 0);
    return result;
}

/* A person needs longer than one check to reach for the screen, so checks
 * that saw no frames are repeated, in the client alone. A producer can answer
 * a new one with busy while it still closes the port of the last (the 2000-7
 * reader): that is retried. */
enum cal_result cal_session_stream(struct cal_session *s, const struct cal_clock *clock,
                                   int (*cancel)(void), rdch_u32 *check, int *verified)
{
    rdch_u32 first = clock->now_ms(clock->ctx), ran = 0, busy = 0;
    int waiting = 0, lost = 0, pause;
    enum cal_result result;

    for (;;) {
        result = stream_once(s, clock, cancel, check, verified);
        if (result == CAL_OK) {
            ran = *check;
            waiting = lost = 0;
            if (*verified || clock->now_ms(clock->ctx) - first >= CAL_STREAM_WAIT_MS)
                return result;
            continue;
        }
        /* A port that did not come back can answer busy for a while. */
        if (result == CAL_STREAM_LOST || (lost && result == CAL_BUSY)) {
            lost = 1;
            waiting = 0;
            /* 100 ms, looking for Esc as often as a running check does. */
            for (pause = 0; pause < 4; ++pause) {
                clock->sleep_ms(clock->ctx, 25);
                if (cancel && cancel()) return CAL_CANCELLED;
            }
            /* No check is started past the wait. */
            if (clock->now_ms(clock->ctx) - first >= CAL_STREAM_WAIT_MS)
                return CAL_STREAM_LOST;
            continue;
        }
        if (!ran || (result != CAL_BUSY && result != CAL_REFUSED))
            return result;
        if (!waiting) busy = clock->now_ms(clock->ctx);
        waiting = 1;
        /* Refused: the stream was verified meanwhile. Busy for long: the
         * controller is gone. The last completed check stays the one to save,
         * and the caller reads the identity again. */
        if (result == CAL_REFUSED || clock->now_ms(clock->ctx) - busy >= CAL_STREAM_BUSY_MS ||
            clock->now_ms(clock->ctx) - first >= CAL_STREAM_WAIT_MS) {
            *check = ran;
            return CAL_OK;
        }
        if (cancel && cancel()) return CAL_CANCELLED;
        clock->sleep_ms(clock->ctx, 25);
        if (clock->now_ms(clock->ctx) - first >= CAL_STREAM_WAIT_MS) {
            *check = ran;
            return CAL_OK;
        }
    }
}

void cal_stream_record(struct rdch_cal_record *r, int tuple, unsigned protocol, rdch_u32 verified)
{
    erase(r, sizeof *r);
    r->protocol = (rdch_u16)protocol;
    r->verified = verified;
    if (tuple) {
        r->mode = 4;
        r->touch[1] = r->touch[3] = 65535;
    }
}

static enum cal_result request(const struct cal_session *s, rdch_u32 code,
                               unsigned flags, rdch_u32 token,
                               rdch_u8 *out, unsigned cap, rdch_u32 *echo)
{
    rdch_u8 in[HEADER_BYTES];

    return exchange(s, code, flags, token, in, sizeof in, out, cap, echo, 0);
}

enum cal_result cal_session_open(struct cal_session *s, const struct cal_link *link,
                                 rdch_u32 id, rdch_u32 generation,
                                 unsigned kind, enum cal_tool tool)
{
    static const struct cal_session empty;
    struct cal_link transport = *link;
    rdch_u8 in[HEADER_BYTES], reply[IDENTITY_MAX];
    rdch_u32 echo;
    unsigned i, length, store, size, path_len;
    enum cal_result result;

    *s = empty;
    s->link = transport;
    s->id = id;
    s->generation = generation;
    s->kind = kind;
    s->tool = tool;
    if ((tool != CAL_FINGER || kind != RDCH_ST_KIND_SCREEN) &&
        (tool != CAL_PEN || kind != RDCH_ST_KIND_PEN))
        return CAL_INVALID;

    result = exchange(s, RDCHCTL_CAL_IDENTITY, 0, 0, in, sizeof in,
                      reply, sizeof reply, &echo, &size);
    if (result != CAL_OK)
        return result;
    length = get16(reply + 24);
    store = get16(reply + 26);
    if (!length || length > 192 || store < 1 || store > 5 ||
        !zero_bytes(reply + 32 + length, 192 - length))
        return CAL_MALFORMED;
    for (i = 0; i < length; ++i)
        if (reply[32 + i] < 32 || reply[32 + i] > 126)
            return CAL_MALFORMED;
    if (size != IDENTITY_BYTES) {
        if (size <= IDENTITY_BYTES + 2 || store != 4)
            return CAL_MALFORMED;
        path_len = get16(reply + IDENTITY_BYTES);
        if (path_len != size - IDENTITY_BYTES - 2 ||
            path_len >= sizeof s->identity.registry_path ||
            reply[IDENTITY_BYTES + 2] == '\\' || reply[size - 1] == '\\')
            return CAL_MALFORMED;
        for (i = 0; i < path_len; ++i) {
            unsigned ch = reply[IDENTITY_BYTES + 2 + i];
            if (ch < 32 || ch > 126 ||
                (ch == '\\' && reply[IDENTITY_BYTES + 3 + i] == '\\'))
                return CAL_MALFORMED;
        }
        for (i = 0; i < path_len; ++i)
            s->identity.registry_path[i] = (char)reply[IDENTITY_BYTES + 2 + i];
    }
    for (i = 0; i < length; ++i)
        s->identity.binding[i] = (char)reply[32 + i];
    s->identity.binding_len = length;
    s->identity.store = store;
    s->identity.revision = get32(reply + 28);
    return CAL_OK;
}

enum cal_result cal_session_end(struct cal_session *s)
{
    rdch_u8 reply[HEADER_BYTES];
    rdch_u32 echo, token = s->write ? s->write : s->lease;

    s->write = s->lease = 0;
    if (!token)
        return CAL_OK;
    return request(s, RDCHCTL_CAL_END, 0, token, reply, sizeof reply, &echo);
}

static int display_changed(const struct cal_session *s)
{
    return s->ui.display_changed(s->ui.ctx) ||
           s->ui.display_rotation(s->ui.ctx) != s->rotation;
}

static enum cal_result begin(struct capture *c, int tuple)
{
    struct cal_session *s = c->session;
    enum cal_result result;
    unsigned i;

    c->start = c->last_read = c->clock->now_ms(c->clock->ctx);
    if (display_changed(s))
        return CAL_DISPLAY_CHANGED;
    result = request(s, RDCHCTL_CAL_BEGIN, s->tool, 0, c->reply, 40, &s->lease);
    if (result != CAL_OK)
        return result;
    for (i = 0; i < 4; ++i)
        c->bounds[i] = (rdch_u16)get16(c->reply + 24 + 2 * i);
    c->idle = get32(c->reply + 32);
    c->cap = get32(c->reply + 36);
    if (c->bounds[0] >= c->bounds[1] || c->bounds[2] >= c->bounds[3] ||
        (!tuple && (c->bounds[0] || c->bounds[1] != 65535U ||
                    c->bounds[2] || c->bounds[3] != 65535U)) ||
        c->idle != LEASE_IDLE_MS || c->cap != LEASE_CAP_MS)
        return CAL_MALFORMED;
    return CAL_OK;
}

/* A successful Read renews inactivity. Keep the start of the call as a
 * conservative renewal time if the transport or UI pauses. */
static enum cal_result read_batch(struct capture *c, rdch_u32 now,
                                  unsigned *count, unsigned *overflow)
{
    struct cal_session *s = c->session;
    const rdch_u8 *p;
    rdch_u32 echo, ms;
    unsigned i;
    enum cal_result result;

    c->last_read = now;
    c->read_started = 1;
    result = request(s, RDCHCTL_CAL_READ, 0, s->lease,
                     c->reply, sizeof c->reply, &echo);
    if (result != CAL_OK)
        return result;
    *count = get16(c->reply + 24);
    *overflow = get16(c->reply + 26);
    if (*count > RDCH_CAP_QUEUE || *overflow > 1 || get32(c->reply + 28))
        return CAL_MALFORMED;
    p = c->reply + 32;
    for (i = 0; i < *count; ++i, p += 12) {
        ms = get32(p);
        if (ms < c->last_sample || ms >= c->cap ||
            get16(p + 8) > 31 || get16(p + 10))
            return CAL_MALFORMED;
        c->last_sample = ms;
    }
    return zero_bytes(p, (RDCH_CAP_QUEUE - *count) * 12)
           ? CAL_OK : CAL_MALFORMED;
}

static enum cal_result deadline(const struct capture *c, rdch_u32 now,
                                rdch_u32 start, rdch_u32 limit)
{
    if (now - c->start >= c->cap || now - c->last_read >= c->idle)
        return CAL_EXPIRED;
    if (now - start >= limit)
        return CAL_TIMEOUT;
    return CAL_OK;
}

/* Poll keys even while there is no input, and continue lease Reads in preview. */
static enum cal_result next_batch(struct capture *c, rdch_u32 start, rdch_u32 limit,
                                  int *accepted, unsigned *count, unsigned *overflow)
{
    const struct cal_clock *clock = c->clock;
    const struct cal_ui *ui = &c->session->ui;
    enum cal_key key;
    enum cal_result result;
    rdch_u32 now, since_read;

    *count = 0;
    *overflow = 0;
    for (;;) {
        now = clock->now_ms(clock->ctx);
        result = deadline(c, now, start, limit);
        if (result != CAL_OK)
            return result;
        key = ui->poll_key(ui->ctx);
        if (display_changed(c->session))
            return CAL_DISPLAY_CHANGED;
        now = clock->now_ms(clock->ctx);
        result = deadline(c, now, start, limit);
        if (result != CAL_OK)
            return result;
        if (key == CAL_KEY_CANCEL)
            return CAL_CANCELLED;
        if (accepted && key == CAL_KEY_RETRY)
            return CAL_PREVIEW_RETRY;
        if (accepted && key == CAL_KEY_ACCEPT) {
            *accepted = 1;
            return CAL_OK;
        }
        since_read = now - c->last_read;
        if (!c->read_started || since_read >= READ_MS) {
            result = read_batch(c, now, count, overflow);
            if (result != CAL_OK)
                return result;
            return deadline(c, clock->now_ms(clock->ctx), start, limit);
        }
        clock->sleep_ms(clock->ctx, READ_MS - since_read);
    }
}

static unsigned distance(unsigned a, unsigned b)
{
    return a >= b ? a - b : b - a;
}

static int observe(struct hold *h, const rdch_u8 *p, unsigned hold_ms)
{
    struct rdch_cal_point point;
    rdch_u32 ms = get32(p);

    point.x = (rdch_u16)get16(p + 4);
    point.y = (rdch_u16)get16(p + 6);
    if (!h->count || distance(point.x, h->first.x) > 1024 ||
                     distance(point.y, h->first.y) > 1024) {
        h->first = point;
        h->start = ms;
        h->x = h->y = h->count = 0;
    }
    /* Even a malformed stream must fit the 32-bit sums. */
    if (h->count == 65535U)
        return -1;
    h->x += point.x;
    h->y += point.y;
    ++h->count;
    return h->count >= 2 && ms - h->start >= hold_ms;
}

static enum cal_result capture_target(struct capture *c, unsigned index,
                                       unsigned hold_ms, rdch_u32 timeout)
{
    const struct cal_ui *ui = &c->session->ui;
    struct hold hold = {{0, 0}, 0, 0, 0, 0};
    rdch_u32 start = c->clock->now_ms(c->clock->ctx);
    unsigned count, overflow, i, flags;
    const rdch_u8 *p;
    enum cal_result result;
    int captured = 0, observed;

    if (display_changed(c->session))
        return CAL_DISPLAY_CHANGED;
    ui->show_target(ui->ctx, index, CAL_TARGET_START);
    while (!captured) {
        result = next_batch(c, start, timeout, 0, &count, &overflow);
        if (result != CAL_OK)
            break;
        if (overflow) {
            c->up = 0;
            hold.count = 0;
            if (display_changed(c->session)) {
                result = CAL_DISPLAY_CHANGED;
                break;
            }
            ui->show_target(ui->ctx, index, CAL_TARGET_REDRAW);
        }
        for (i = 0, p = c->reply + 32; i < count; ++i, p += 12) {
            flags = get16(p + 8);
            if (flags & UNSTABLE_FLAGS) {
                hold.count = 0;
                if (captured || overflow)
                    c->up = 0;
            } else if (!(flags & RDCH_CAP_DOWN)) {
                c->up = 1;
                hold.count = 0;
            } else if (captured || overflow) {
                /* A down left in this batch belongs to the old drawing. */
                c->up = 0;
            } else if (c->up) {
                observed = observe(&hold, p, hold_ms);
                if (observed < 0) {
                    result = CAL_MALFORMED;
                    break;
                }
                if (!observed) continue;
                c->source[index].x = (rdch_u16)((hold.x + hold.count / 2) / hold.count);
                c->source[index].y = (rdch_u16)((hold.y + hold.count / 2) / hold.count);
                c->up = 0;
                captured = 1;
            }
        }
        if (result != CAL_OK) break;
    }
    erase(&hold, sizeof hold);
    return result;
}

static enum cal_result preview(struct capture *c, const struct rdch_cal_record *fit)
{
    const struct cal_ui *ui = &c->session->ui;
    struct rdch_cal_point point;
    rdch_u32 active = c->clock->now_ms(c->clock->ctx);
    unsigned used = 0, count, overflow, i, flags, before;
    int accepted = 0;
    const rdch_u8 *p;
    enum cal_result result;

    ui->show_preview(ui->ctx, c->trace, 0);
    for (;;) {
        result = next_batch(c, active, PREVIEW_IDLE_MS, &accepted, &count, &overflow);
        if (result != CAL_OK || accepted)
            break;
        if (overflow)
            continue;
        before = used;
        for (i = 0, p = c->reply + 32; i < count; ++i, p += 12) {
            flags = get16(p + 8);
            if (!(flags & RDCH_CAP_DOWN) || (flags & UNSTABLE_FLAGS))
                continue;
            active = c->last_read;
            if (used == PREVIEW_POINTS)
                continue;
            point.x = (rdch_u16)get16(p + 4);
            point.y = (rdch_u16)get16(p + 6);
            if (fit->mode == 4) {
                point.x = rdch_cal_interpolate(point.x, c->bounds[0], c->bounds[1]);
                point.y = rdch_cal_interpolate(point.y, c->bounds[2], c->bounds[3]);
            }
            if (rdch_cal_apply(fit, point, &c->trace[used]))
                ++used;
        }
        if (used != before)
            ui->show_preview(ui->ctx, c->trace, used);
    }
    erase(&point, sizeof point);
    return result;
}

enum cal_result cal_session_capture(struct cal_session *s, const struct cal_clock *clock,
                                    const struct cal_ui *ui, const struct cal_options *opts,
                                    struct rdch_cal_record *record)
{
    struct capture c = {0};
    struct rdch_cal_record fit = {0};
    unsigned i, retry, hold_ms = opts->hold_ms ? opts->hold_ms : 400;
    unsigned seconds = opts->target_seconds ? opts->target_seconds : 30;
    enum cal_result result;
    enum rdch_cal_fit_result fitted;
    int retried = 0, previewed = 0;

    if (s->lease || s->write)
        return CAL_BUSY;
    if (hold_ms < 100 || hold_ms > 2000 || seconds < 5 || seconds > 30 ||
        !s->identity.binding_len)
        return CAL_INVALID;
    c.session = s;
    c.clock = clock;
    s->ui = *ui;
    s->rotation = ui->display_rotation(ui->ctx);
    if (s->rotation != RDCH_CAL_UNBOUND && s->rotation != 0 &&
        s->rotation != 90 && s->rotation != 180 && s->rotation != 270)
        return CAL_INVALID;

    s->begin_attempted = 1;
    result = begin(&c, opts->tuple);
    if (result != CAL_OK)
        goto done;
    /* The producer gives no down of a tool that was on the screen at the
     * start before it has lifted (record 0013, section 5.3), and sends no
     * lift for one that was not: the first touch counts. */
    c.up = 1;
    for (i = 0; i < 4; ++i) {
        result = capture_target(&c, i, hold_ms, (rdch_u32)seconds * 1000U);
        if (result != CAL_OK)
            goto done;
    }
    fit.protocol = opts->protocol;
    fit.verified = opts->verified;
    fit.rotation = opts->tuple ? 0 : (rdch_u16)s->rotation;
    for (;;) {
        if (opts->tuple)
            fitted = rdch_cal_fit_tuple(&fit, c.source, targets, c.bounds, 0, 0, &retry);
        else
            fitted = rdch_cal_fit_affine(&fit, c.source, targets, 0, 0, &retry);
        if (fitted == RDCH_CAL_FIT_OK)
            break;
        if (retried || fitted != RDCH_CAL_FIT_RESIDUAL || retry >= 4) {
            result = CAL_RETRY_OR_CANCEL;
            goto done;
        }
        retried = 1;
        result = capture_target(&c, retry, hold_ms, (rdch_u32)seconds * 1000U);
        if (result != CAL_OK)
            goto done;
    }
    previewed = 1;
    result = preview(&c, &fit);
    if (result == CAL_OK) {
        *record = fit;
        s->clock = *clock;
        s->started = c.start;
        s->renewed = c.last_read;
        s->idle_ms = c.idle;
        s->cap_ms = c.cap;
    }

done:
    if (result != CAL_OK)
        cal_session_end(s);
    if (previewed)
        ui->show_preview(ui->ctx, 0, 0);
    erase(&c, sizeof c);
    return result;
}

enum cal_result cal_session_save(struct cal_session *s, const struct rdch_cal_record *record,
                                 rdch_u32 revision, enum rdch_cap_save flags,
                                 rdch_u32 check_token)
{
    struct rdch_cal_record candidate = *record;
    rdch_u8 in[HEADER_BYTES + RDCH_CAL_BYTES], reply[32];
    rdch_u32 token = 0, echo;
    unsigned reply_size;
    enum cal_result result;

    if (s->write)
        return CAL_BUSY;
    if (flags == RDCH_CAP_SAVE_FIT) {
        token = s->lease;
        if (!token)
            return CAL_STALE;
        if (s->ui.poll_key(s->ui.ctx) == CAL_KEY_CANCEL)
            result = CAL_CANCELLED;
        else if (display_changed(s))
            result = CAL_DISPLAY_CHANGED;
        else {
            rdch_u32 now = s->clock.now_ms(s->clock.ctx);
            result = now - s->started >= s->cap_ms || now - s->renewed >= s->idle_ms
                     ? CAL_EXPIRED : CAL_OK;
        }
        if (result != CAL_OK) {
            cal_session_end(s);
            return result;
        }
    } else if (s->lease) {
        cal_session_end(s);
        return CAL_INVALID;
    } else if (flags == RDCH_CAP_VERIFY) {
        token = check_token;
    }
    candidate.revision = revision;
    if ((unsigned)flags > RDCH_CAP_REAPPLY || (flags == RDCH_CAP_VERIFY && !token) ||
        !rdch_cal_encode(in + HEADER_BYTES, RDCH_CAL_BYTES, &candidate)) {
        result = CAL_INVALID;
    } else {
        result = exchange(s, RDCHCTL_CAL_SAVE, flags, token,
                          in, sizeof in, reply, sizeof reply, &echo, &reply_size);
        /* A framed success can have granted a token even if a reserved
           field or revision is malformed. End that token on rejection. */
        if (reply_size >= HEADER_BYTES + 4U)
            s->write = get32(reply + 24);
        if (s->write)
            s->lease = 0;
        if (result == CAL_OK && (!s->write || get32(reply + 28) != revision))
            result = CAL_MALFORMED;
    }
    if (result != CAL_OK)
        cal_session_end(s);
    return result;
}

enum cal_result cal_session_apply(struct cal_session *s)
{
    rdch_u8 reply[HEADER_BYTES];
    rdch_u32 echo;
    enum cal_result result;

    if (!s->write)
        return CAL_STALE;
    result = request(s, RDCHCTL_CAL_APPLY, 0, s->write, reply, sizeof reply, &echo);
    if (result == CAL_OK || result == CAL_DEFERRED)
        s->write = 0;
    else
        cal_session_end(s);
    return result;
}
