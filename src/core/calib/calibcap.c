/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calibcap.h"

#define HEADER_BYTES 24U
#define READ_BYTES 224U
#define IDENTITY_BYTES 224U
#define IDENTITY_PATH_OFFSET (IDENTITY_BYTES + 2U)
#define IDLE_MS 5000UL
#define CAP_MS 180000UL
#define WRITE_MS 60000UL
#define SAMPLE_MS 10UL
#define SAMPLE_FLAGS 31U

struct request {
    rdch_u32 id, generation, token;
    unsigned kind, flags;
};

static unsigned get16(const rdch_u8 *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

static rdch_u32 get32(const rdch_u8 *p)
{
    return get16(p) | (rdch_u32)get16(p + 2) << 16;
}

static void put16(rdch_u8 *p, unsigned value)
{
    p[0] = (rdch_u8)value;
    p[1] = (rdch_u8)(value >> 8);
}

static void put32(rdch_u8 *p, rdch_u32 value)
{
    put16(p, (rdch_u16)value);
    put16(p + 2, (rdch_u16)(value >> 16));
}

static void clear(rdch_u8 *p, unsigned count)
{
    while (count--)
        *p++ = 0;
}

static void erase_samples(struct rdch_cap *c)
{
    static const struct rdch_cap_sample empty = {0, 0, 0, 0};
    while (c->count)
        c->queue[--c->count] = empty;
}

static void end_lease(struct rdch_cap *c, unsigned kind)
{
    static const struct rdch_cap_token empty = {0, 0, 0, 0};
    c->lease = empty;
    erase_samples(c);
    c->overflow = c->wait_up = c->have_level = c->level = 0;
    c->renewed = c->last_ms = 0;
    c->host->leave(c->context, kind);
}

static void end_write(struct rdch_cap *c)
{
    static const struct rdch_cap_token empty = {0, 0, 0, 0};
    c->write = empty;
    clear(c->pending, sizeof c->pending);
}

static void expire(struct rdch_cap *c, rdch_u32 now)
{
    if (c->lease.value && (now - c->renewed >= IDLE_MS ||
                          now - c->lease.stamp >= CAP_MS)) {
        c->expired_lease = c->lease;
        end_lease(c, c->lease.kind);
    }
    if (c->write.value && now - c->write.stamp >= WRITE_MS) {
        c->expired_write = c->write;
        end_write(c);
    }
}

void rdch_cap_init(struct rdch_cap *c, const struct rdch_cap_host *host,
                   void *context, rdch_u32 *sequence)
{
    static const struct rdch_cap empty;
    *c = empty;
    c->host = host;
    c->context = context;
    c->sequence = sequence;
}

static void publish(struct rdch_cap *c, const struct rdch_cal_record *record)
{
    static const struct rdch_cal_record empty;
    c->installed = record ? *record : empty;
    c->has_record = record != 0;
}

void rdch_cap_install(struct rdch_cap *c, const struct rdch_cal_record *record)
{
    end_write(c);
    end_lease(c, 0);
    publish(c, record);
}

void rdch_cap_start(struct rdch_cap *c, const struct rdch_cap_route *route,
                    const struct rdch_cal_record *record)
{
    c->route = *route;
    publish(c, record);
    c->running = 1;
}

void rdch_cap_tick(struct rdch_cap *c)
{
    if (c->lease.value || c->write.value)
        expire(c, c->host->clock(c->context));
}

void rdch_cap_cleanup(struct rdch_cap *c, const void *owner)
{
    static const struct rdch_cap_token empty = {0, 0, 0, 0};
    if (c->lease.value && c->lease.owner == owner)
        end_lease(c, c->lease.kind);
    if (c->write.value && c->write.owner == owner)
        end_write(c);
    if (c->expired_lease.owner == owner)
        c->expired_lease = empty;
    if (c->expired_write.owner == owner)
        c->expired_write = empty;
}

void rdch_cap_stop(struct rdch_cap *c)
{
    static const struct rdch_cap_token empty = {0, 0, 0, 0};
    c->running = 0;
    if (c->lease.value)
        end_lease(c, c->lease.kind);
    end_write(c);
    c->expired_lease = c->expired_write = empty;
}

int rdch_cap_valid_lift(unsigned flags)
{
    return !(flags & (RDCH_CAP_DOWN | RDCH_CAP_MULTIPLE | RDCH_CAP_WRONG_TOOL |
                      RDCH_CAP_DISCONTINUITY));
}

void rdch_cap_sample(struct rdch_cap *c, rdch_u16 x, rdch_u16 y, unsigned flags)
{
    struct rdch_cap_sample *sample;
    rdch_u32 now;
    int up;

    if (!c->lease.value)
        return;
    now = c->host->clock(c->context);
    expire(c, now);
    if (!c->lease.value)
        return;
    flags &= SAMPLE_FLAGS;
    up = rdch_cap_valid_lift(flags);
    if (c->wait_up && !up)
        return;
    c->wait_up = 0;
    /* Keep the first sample of each transition, even across a Read. */
    if (c->have_level && flags == c->level && now - c->last_ms < SAMPLE_MS)
        return;
    if (c->count == RDCH_CAP_QUEUE) {
        erase_samples(c);
        c->overflow = 1;
        c->wait_up = !up;
        c->have_level = 0;
        /* The client needs the lift to resume after the overflow. */
        if (!up)
            return;
    }
    sample = &c->queue[c->count++];
    sample->ms = now - c->lease.stamp;
    sample->x = x;
    sample->y = y;
    sample->flags = (rdch_u16)flags;
    c->level = flags;
    c->last_ms = now;
    c->have_level = 1;
}

static unsigned reply_size(rdch_u32 op)
{
    switch (op) {
    case RDCHCTL_CAL_BEGIN: return 40;
    case RDCHCTL_CAL_READ: return READ_BYTES;
    case RDCHCTL_CAL_END: return HEADER_BYTES;
    case RDCHCTL_CAL_SAVE: return 32;
    case RDCHCTL_CAL_IDENTITY: return IDENTITY_BYTES;
    case RDCHCTL_CAL_APPLY: return HEADER_BYTES;
    default: return 0;
    }
}

static int decode_request(struct request *r, rdch_u32 op,
                          const rdch_u8 *in, unsigned length)
{
    unsigned wanted = HEADER_BYTES;
    if (op == RDCHCTL_CAL_SAVE)
        wanted += RDCH_CAL_BYTES;
    if (!in || length != wanted || get16(in) != 1 ||
        get16(in + 2) != wanted - HEADER_BYTES ||
        get16(in + 20) || get16(in + 22))
        return 0;
    r->id = get32(in + 4);
    r->generation = get32(in + 8);
    r->kind = get16(in + 12);
    r->flags = get16(in + 14);
    r->token = get32(in + 16);
    /* A defined kind that cannot be captured is refused, not malformed. */
    if (!RDCH_ST_KNOWN_KIND(r->kind))
        return 0;
    switch (op) {
    case RDCHCTL_CAL_BEGIN:
        return (r->flags == 1 || r->flags == 2) && !r->token;
    case RDCHCTL_CAL_SAVE:
        if (r->flags > RDCH_CAP_REAPPLY)
            return 0;
        if (r->flags == RDCH_CAP_SAVE_FIT || r->flags == RDCH_CAP_VERIFY)
            return r->token != 0;
        return !r->token;
    case RDCHCTL_CAL_IDENTITY:
        return !r->flags && !r->token;
    default:
        return !r->flags;
    }
}

static int has_binding(const struct rdch_cap_route *route)
{
    unsigned i;
    if (!route->binding || !route->binding_len || route->binding_len > 192 ||
        route->store < 1 || route->store > 5)
        return 0;
    for (i = 0; i < route->binding_len; ++i) {
        unsigned ch = (unsigned char)route->binding[i];
        if (ch < 32 || ch > 126)
            return 0;
    }
    return 1;
}

static int has_identity_path(const struct rdch_cap_route *route)
{
    unsigned i, previous = '\\';
    if (route->store != 4 || !route->path || !route->path_len ||
        route->path_len > 259)
        return 0;
    for (i = 0; i < route->path_len; ++i) {
        unsigned ch = (unsigned char)route->path[i];
        if (ch < 32 || ch > 126 || (ch == '\\' && previous == '\\'))
            return 0;
        previous = ch;
    }
    return previous != '\\';
}

static int matches(const struct rdch_cap *c, const struct rdch_cap_token *t,
                   const struct request *r, const void *owner)
{
    return t->value && t->value == r->token && t->kind == r->kind &&
           (!c->route.bind_owner || t->owner == owner);
}

static enum rdch_cap_result token_result(const struct rdch_cap *c,
                                          const struct rdch_cap_token *live,
                                          const struct rdch_cap_token *expired,
                                          const struct request *r,
                                          const void *owner)
{
    if (matches(c, live, r, owner))
        return RDCH_CAP_OK;
    return matches(c, expired, r, owner) ? RDCH_CAP_EXPIRED : RDCH_CAP_STALE;
}

static void grant(struct rdch_cap *c, struct rdch_cap_token *t,
                  const struct request *r, const void *owner, rdch_u32 now)
{
    t->value = ++*c->sequence;
    t->stamp = now;
    t->kind = r->kind;
    t->owner = owner;
}

static enum rdch_cap_result begin(struct rdch_cap *c, struct request *r,
                                  const void *owner, rdch_u32 now, rdch_u8 *p)
{
    unsigned i;
    if ((r->flags == 1 && r->kind != RDCH_ST_KIND_SCREEN) ||
        (r->flags == 2 && r->kind != RDCH_ST_KIND_PEN))
        return RDCH_CAP_REFUSED;
    if (c->lease.value || c->write.value || c->host->locator_busy(c->context))
        return RDCH_CAP_BUSY;
    if (*c->sequence == (rdch_u32)0xffffffffUL)
        return RDCH_CAP_REFUSED;
    grant(c, &c->lease, r, owner, now);
    r->token = c->lease.value;
    c->renewed = now;
    c->wait_up = !c->host->enter(c->context, r->kind);
    for (i = 0; i < 4; ++i)
        put16(p + 2 * i, c->route.bounds[i]);
    put32(p + 8, IDLE_MS);
    put32(p + 12, CAP_MS);
    return RDCH_CAP_OK;
}

static void read_samples(struct rdch_cap *c, rdch_u32 now, rdch_u8 *p)
{
    unsigned i;
    clear(p, READ_BYTES - HEADER_BYTES);
    put16(p, c->count);
    put16(p + 2, c->overflow);
    for (i = 0, p += 8; i < c->count; ++i, p += 12) {
        const struct rdch_cap_sample *s = &c->queue[i];
        put32(p, s->ms);
        put16(p + 4, s->x);
        put16(p + 6, s->y);
        put16(p + 8, s->flags);
    }
    c->renewed = now;
    erase_samples(c);
    c->overflow = 0;
}

static enum rdch_cap_result save(struct rdch_cap *c, const struct request *r,
                                 const void *owner,
                                 const rdch_u8 *payload, rdch_u8 *out)
{
    struct rdch_cal_record record;
    enum rdch_cap_result result;
    unsigned i;

    if (r->flags == RDCH_CAP_SAVE_FIT) {
        result = token_result(c, &c->lease, &c->expired_lease, r, owner);
        if (result != RDCH_CAP_OK)
            return result;
    } else if (c->lease.value || c->write.value ||
               c->host->locator_busy(c->context)) {
        return RDCH_CAP_BUSY;
    }

    if (*c->sequence == (rdch_u32)0xffffffffUL)
        return RDCH_CAP_REFUSED;
    if (rdch_cal_decode(&record, payload, RDCH_CAL_BYTES, 1) != RDCH_SEAL_VALID ||
        (c->installed.revision &&
         rdch_revision_compare(record.revision, c->installed.revision) != 1))
        return RDCH_CAP_INVALID;
    if ((r->flags == RDCH_CAP_SAVE_FIT && record.points != 4) ||
        (r->flags == RDCH_CAP_RESET && record.points != 0))
        return RDCH_CAP_INVALID;

    result = c->host->candidate(c->context, r->flags, owner, r->token, &record);
    if (result != RDCH_CAP_OK)
        return result;
    if (c->lease.value)
        end_lease(c, c->lease.kind);
    for (i = 0; i < RDCH_CAL_BYTES; ++i)
        c->pending[i] = payload[i];
    grant(c, &c->write, r, owner, c->host->clock(c->context));
    put32(out, c->write.value);
    put32(out + 4, record.revision);
    return RDCH_CAP_OK;
}

static enum rdch_cap_result apply(struct rdch_cap *c, const struct request *r,
                                  const void *owner)
{
    rdch_u8 actual[RDCH_CAL_BYTES];
    struct rdch_cal_record record;
    enum rdch_cap_result result;
    unsigned i;

    result = token_result(c, &c->write, &c->expired_write, r, owner);
    if (result != RDCH_CAP_OK)
        return result;
    clear(actual, sizeof actual);
    result = c->host->confirm(c->context, owner, c->pending, actual);
    if (result == RDCH_CAP_OK || result == RDCH_CAP_DEFERRED) {
        for (i = 0; i < RDCH_CAL_BYTES; ++i) {
            if (actual[i] != c->pending[i]) {
                result = RDCH_CAP_INVALID;
                break;
            }
        }
    }
    end_write(c);
    if (result != RDCH_CAP_OK)
        return result;
    if (rdch_cal_decode(&record, actual, sizeof actual, 1) != RDCH_SEAL_VALID ||
        (c->installed.revision &&
         rdch_revision_compare(record.revision, c->installed.revision) != 1))
        return RDCH_CAP_INVALID;
    c->host->leave(c->context, 0);
    publish(c, &record);
    return RDCH_CAP_OK;
}

static enum rdch_cap_result dispatch(struct rdch_cap *c, rdch_u32 op,
                                     struct request *r, const void *owner,
                                     const rdch_u8 *input, rdch_u8 *p,
                                     unsigned capacity, unsigned *size)
{
    rdch_u32 now;
    unsigned i;
    enum rdch_cap_result result;

    if (!c->running || c->route.id != r->id ||
        c->route.generation != r->generation || !(c->route.kinds & (1U << r->kind)))
        return RDCH_CAP_STALE;
    if (op == RDCHCTL_CAL_BEGIN || op == RDCHCTL_CAL_IDENTITY ||
        op == RDCHCTL_CAL_SAVE) {
        if ((r->kind != RDCH_ST_KIND_SCREEN && r->kind != RDCH_ST_KIND_PEN) ||
            !has_binding(&c->route) ||
            !c->host->allowed(c->context, op, r->kind, r->flags))
            return RDCH_CAP_REFUSED;
    }

    now = c->host->clock(c->context);
    expire(c, now);
    switch (op) {
    case RDCHCTL_CAL_BEGIN:
        return begin(c, r, owner, now, p);
    case RDCHCTL_CAL_READ:
        result = token_result(c, &c->lease, &c->expired_lease, r, owner);
        if (result == RDCH_CAP_OK)
            read_samples(c, now, p);
        return result;
    case RDCHCTL_CAL_END:
        if (matches(c, &c->lease, r, owner)) {
            end_lease(c, c->lease.kind);
            return RDCH_CAP_OK;
        }
        if (matches(c, &c->write, r, owner)) {
            end_write(c);
            return RDCH_CAP_OK;
        }
        if (matches(c, &c->expired_lease, r, owner) ||
            matches(c, &c->expired_write, r, owner))
            return RDCH_CAP_EXPIRED;
        return RDCH_CAP_STALE;
    case RDCHCTL_CAL_SAVE:
        return save(c, r, owner, input + HEADER_BYTES, p);
    case RDCHCTL_CAL_IDENTITY:
        clear(p, IDENTITY_BYTES - HEADER_BYTES);
        put16(p, c->route.binding_len);
        put16(p + 2, c->route.store);
        put32(p + 4, c->installed.revision);
        for (i = 0; i < c->route.binding_len; ++i)
            p[8 + i] = (rdch_u8)c->route.binding[i];
        if (has_identity_path(&c->route) &&
            capacity >= IDENTITY_PATH_OFFSET + c->route.path_len) {
            put16(p + IDENTITY_BYTES - HEADER_BYTES, c->route.path_len);
            for (i = 0; i < c->route.path_len; ++i)
                p[IDENTITY_PATH_OFFSET - HEADER_BYTES + i] = (rdch_u8)c->route.path[i];
            *size = IDENTITY_PATH_OFFSET + c->route.path_len;
        }
        return RDCH_CAP_OK;
    default:
        return apply(c, r, owner);
    }
}

enum rdch_cap_result rdch_cap_call(struct rdch_cap *c, rdch_u32 op,
                                   const void *owner, const rdch_u8 *input,
                                   unsigned length, rdch_u8 *out,
                                   unsigned capacity, unsigned *written)
{
    struct request r;
    unsigned size = reply_size(op);
    enum rdch_cap_result result;

    *written = 0;
    if (!size)
        return RDCH_CAP_UNSUPPORTED;
    if (!decode_request(&r, op, input, length))
        return RDCH_CAP_MALFORMED;
    if (!out || capacity < size)
        return RDCH_CAP_SHORT;
    if (!c->host->authorized(c->context, op, owner))
        return RDCH_CAP_UNAUTHORIZED;

    result = dispatch(c, op, &r, owner, input, out + HEADER_BYTES, capacity, &size);
    if (result != RDCH_CAP_OK && result != RDCH_CAP_DEFERRED) {
        size = HEADER_BYTES;
        r.token = 0;
    }
    put16(out, 1);
    put16(out + 2, size - HEADER_BYTES);
    put32(out + 4, r.id);
    put32(out + 8, r.generation);
    put16(out + 12, r.kind);
    put16(out + 14, r.flags);
    put32(out + 16, r.token);
    put16(out + 20, result);
    put16(out + 22, 0);
    *written = size;
    return RDCH_CAP_OK;
}
