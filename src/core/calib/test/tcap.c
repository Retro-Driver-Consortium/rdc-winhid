/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "calibcap.h"
#include "fakestore.h"

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "tcap:%d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)

static struct rdch_cap cap;
static char alice, bob;
static const void *owner = &alice;
static struct rdch_cap_route route = {
    9, 4, (1U << 2) | (1U << 3), 1, {0, 65535, 0, 65535}, 3, 3, "fit", 0, 0
};
static rdch_u32 now, sequence;
static unsigned clocks, entered, left, validated, confirmed;
static unsigned authorized, permitted, locator_checked, leave_kind;
static unsigned validation_delay, leave_delay;
static int serial_ok = 1;
static FakeStore store;
static rdch_u8 baseline[RDCH_CAL_BYTES];
static rdch_u32 terminal_at, baud, checked_baud;
static unsigned protocol, checked_protocol;
static int terminal, store_readback;
static const rdch_u8 *golden_save, *verify_expected;
static int held_output, delivery_wait_up;

struct locator {
    struct rdch_cap *cap;
    unsigned root, view, com, protocol;
    const char *id;
    int checking;
    const struct locator *peer;
};
static int access = 1, allowed = 1, busy, known_up = 1;
static enum rdch_cap_result confirmation;
static rdch_u8 req[224], out[486];

static rdch_u32 clock_ms(void *p) { (void)p; ++clocks; return now; }
static int auth(void *p, rdch_u32 op, const void *o)
{ (void)p; (void)op; (void)o; ++authorized; return access; }
static int permit(void *p, rdch_u32 op, unsigned kind, unsigned flags)
{ (void)p; (void)op; (void)kind; (void)flags; ++permitted; return allowed; }
static int peer_busy(void *p)
{
    const struct locator *local = p;
    const struct locator *peer;
    ++locator_checked;
    if (!local)
        return busy;
    peer = local->peer;
    if (local->checking)
        return 1;
    if (local->root != peer->root || local->view != peer->view ||
        local->com != peer->com || (!local->com && strcmp(local->id, peer->id)))
        return 0;
    return peer->checking || peer->cap->lease.value || peer->cap->write.value;
}
static int enter(void *p, unsigned kind)
{ (void)p; CHECK(kind == 2 || kind == 3); ++entered; return known_up; }
static void leave(void *p, unsigned kind)
{
    (void)p;
    CHECK(kind == 0 || kind == 2 || kind == 3);
    ++left;
    leave_kind = kind;
    held_output = 0;
    delivery_wait_up = 1;
    now += leave_delay;
}

static int read_record(FakeValue slot, rdch_u8 *record)
{
    rdch_u8 seal[RDCH_SEAL_BYTES];
    rdch_u32 length;
    return fake_reg_read(&store, slot, seal, sizeof seal, &length) == FAKE_OK &&
           rdch_seal_decode(record, seal, length, 0);
}

static void store_record(FakeValue slot, const rdch_u8 *record)
{
    rdch_u8 seal[RDCH_SEAL_BYTES];
    CHECK(rdch_seal_encode(seal, record));
    CHECK(fake_reg_set(&store, slot, seal, sizeof seal) == FAKE_OK);
    CHECK(fake_reg_flush(&store) == FAKE_OK);
}

static enum rdch_cap_result candidate(void *p, unsigned flags, const void *o,
                                       rdch_u32 token,
                                       const struct rdch_cal_record *record)
{
    (void)p;
    CHECK(o == owner && record->revision);
    ++validated;
    now += validation_delay;
    if (!serial_ok)
        return RDCH_CAP_REFUSED;
    if (flags == RDCH_CAP_VERIFY) {
        rdch_u8 actual[RDCH_CAL_BYTES];
        if (verify_expected) {
            CHECK(rdch_cal_encode(actual, sizeof actual, record));
            CHECK(!memcmp(actual, verify_expected, sizeof actual));
        }
        if (token != 90 || !terminal)
            return RDCH_CAP_STALE;
        if (now - terminal_at >= 30000UL)
            return RDCH_CAP_EXPIRED;
        if (baud != checked_baud || protocol != checked_protocol ||
            !read_record(FAKE_C, actual) || memcmp(actual, baseline, sizeof actual))
            return RDCH_CAP_STALE;
    }
    return RDCH_CAP_OK;
}

static enum rdch_cap_result confirm(void *p, const void *o,
                                     const rdch_u8 *expected, rdch_u8 *actual)
{
    (void)p;
    CHECK(o == owner);
    ++confirmed;
    if (golden_save)
        CHECK(!memcmp(expected, golden_save, RDCH_CAL_BYTES));
    if (store_readback) {
        if (!read_record(FAKE_C, actual))
            return RDCH_CAP_INVALID;
    } else {
        memcpy(actual, expected, RDCH_CAL_BYTES);
    }
    return confirmation;
}

static const struct rdch_cap_host host = {
    clock_ms, auth, permit, peer_busy, enter, leave, candidate, confirm
};

static void put(rdch_u8 *p, rdch_u32 v)
{
    unsigned i;
    for (i = 0; i < 4; ++i)
        p[i] = (rdch_u8)(v >> (i * 8));
}

static unsigned word(const rdch_u8 *p)
{ return p[0] | (unsigned)p[1] << 8; }

static rdch_u32 dword(const rdch_u8 *p)
{ return word(p) | (rdch_u32)word(p + 2) << 16; }

static void request(unsigned flags, rdch_u32 token, unsigned length)
{
    memset(req, 0, sizeof req);
    req[0] = 1;
    req[2] = (rdch_u8)(length - 24);
    put(req + 4, route.id);
    put(req + 8, route.generation);
    req[12] = RDCH_ST_KIND_SCREEN;
    req[14] = (rdch_u8)flags;
    put(req + 16, token);
}

static void callback_counts(unsigned counts[9])
{
    counts[0] = clocks;
    counts[1] = entered;
    counts[2] = left;
    counts[3] = validated;
    counts[4] = confirmed;
    counts[5] = authorized;
    counts[6] = permitted;
    counts[7] = locator_checked;
    counts[8] = leave_kind;
}

static void call(rdch_u32 op, unsigned length, unsigned capacity,
                 unsigned result, unsigned bytes)
{
    unsigned i, written = 999;
    unsigned before[9];
    unsigned char state[sizeof cap];
    rdch_u32 old_sequence = sequence;
    callback_counts(before);
    memcpy(state, &cap, sizeof state);
    memset(out, 0xa5, sizeof out);
    CHECK(rdch_cap_call(&cap, op, owner, req, length, out, capacity, &written)
          == (bytes ? 0 : result));
    if (written != bytes || (written && word(out + 20) != result))
        fprintf(stderr, "op %lu: expected result %u/%u bytes, got %u/%u bytes\n",
                (unsigned long)op, result, bytes, written ? word(out + 20) : result,
                written);
    CHECK(written == bytes);
    if (bytes) {
        CHECK(word(out) == 1 && word(out + 2) == bytes - 24);
        CHECK(!memcmp(req + 4, out + 4, 12));
        CHECK(word(out + 20) == result && word(out + 22) == 0);
        if (result >= 5 && result != RDCH_CAP_DEFERRED)
            CHECK(!dword(out + 16));
    } else {
        unsigned after[9];
        callback_counts(after);
        before[5] += result == RDCH_CAP_UNAUTHORIZED;
        CHECK(!memcmp(before, after, sizeof before));
        CHECK(!memcmp(state, &cap, sizeof state) && sequence == old_sequence);
    }
    for (i = bytes; i < sizeof out; ++i)
        CHECK(out[i] == 0xa5);
}

static rdch_u32 begin(void)
{
    request(1, 0, 24);
    call(RDCHCTL_CAL_BEGIN, 24, 40, 0, 40);
    CHECK(dword(out + 24) == 0xffff0000UL && dword(out + 28) == 0xffff0000UL);
    CHECK(dword(out + 32) == 5000 && dword(out + 36) == 180000);
    CHECK(dword(out + 16));
    return dword(out + 16);
}

static void read_lease(rdch_u32 token, unsigned result)
{
    request(0, token, 24);
    call(RDCHCTL_CAL_READ, 24, 224, result, result ? 24 : 224);
    if (!result)
        CHECK(dword(out + 16) == token);
}

static void save_input(unsigned flags, rdch_u32 token, rdch_u32 revision)
{
    struct rdch_cal_record record;
    memset(&record, 0, sizeof record);
    record.revision = revision;
    if (flags == RDCH_CAP_SAVE_FIT) {
        record.rotation = RDCH_CAL_UNBOUND;
        record.mode = 2;
        record.points = 4;
        record.q[0] = record.q[4] = 8192;
    }
    request(flags, token, 88);
    CHECK(rdch_cal_encode(req + 24, 64, &record));
}

static rdch_u32 save(unsigned flags, rdch_u32 token, rdch_u32 revision)
{
    save_input(flags, token, revision);
    call(RDCHCTL_CAL_SAVE, 88, 32, 0, 32);
    CHECK(dword(out + 16) == token && dword(out + 28) == revision);
    CHECK(dword(out + 24));
    return dword(out + 24);
}

static void framing(void)
{
    static const unsigned bad[] = {0, 2, 16, 20, 22};
    unsigned i, written;
    request(1, 0, 24);
    call(RDCHCTL_CAL_STREAM, 24, 40, 1, 0);
    for (i = 0; i < 24; ++i)
        call(RDCHCTL_CAL_BEGIN, i, 40, 2, 0);
    call(RDCHCTL_CAL_BEGIN, 25, 40, 2, 0);
    for (i = 0; i < 40; ++i)
        call(RDCHCTL_CAL_BEGIN, 24, i, 3, 0);
    for (i = 0; i < sizeof bad / sizeof *bad; ++i) {
        ++req[bad[i]];
        call(RDCHCTL_CAL_BEGIN, 24, 40, 2, 0);
        --req[bad[i]];
    }
    access = 0;
    call(RDCHCTL_CAL_BEGIN, 24, 40, 4, 0);
    access = 1;
    allowed = 0;
    call(RDCHCTL_CAL_BEGIN, 24, 40, 10, 24);
    allowed = 1;
    busy = 1;
    call(RDCHCTL_CAL_BEGIN, 24, 40, 5, 24);
    busy = 0;
    ++req[8];
    call(RDCHCTL_CAL_BEGIN, 24, 40, 6, 24);
    --req[8];
    CHECK(!entered && !left && !validated && !confirmed);
    request(0, 0, 24);
    call(RDCHCTL_CAL_IDENTITY, 24, 223, 3, 0);
    CHECK(rdch_cap_call(&cap, RDCHCTL_CAL_IDENTITY, owner, req, 24,
                        req, sizeof req, &written) == 0);
    CHECK(written == 224 && word(req + 24) == 3 && word(req + 26) == 3);
    CHECK(dword(req + 28) == 0 && !memcmp(req + 32, "fit", 3));
    for (i = 35; i < 224; ++i)
        CHECK(req[i] == 0);
}

static void lease_and_queue(void)
{
    rdch_u32 token;
    unsigned i;
    now = 0xfffffff0UL;
    known_up = 0;
    token = begin();
    rdch_cap_sample(&cap, 1, 2, RDCH_CAP_DOWN);
    now += 3;
    rdch_cap_sample(&cap, 3, 4, 0);
    ++now;
    rdch_cap_sample(&cap, 5, 6, RDCH_CAP_DOWN);
    ++now;
    rdch_cap_sample(&cap, 7, 8, RDCH_CAP_DOWN);
    request(0, token, 24);
    call(RDCHCTL_CAL_READ, 24, 223, 3, 0);
    owner = &bob;
    read_lease(token, 6);
    owner = &alice;
    read_lease(token, 0);
    CHECK(word(out + 24) == 2 && !word(out + 26) && !dword(out + 28));
    CHECK(dword(out + 32) == 3 && word(out + 36) == 3);
    CHECK(dword(out + 44) == 4 && word(out + 48) == 5);
    CHECK(word(out + 52) == RDCH_CAP_DOWN && !word(out + 54));
    for (i = 56; i < 224; ++i)
        CHECK(out[i] == 0);
    now += 10;
    for (i = 0; i < 17; ++i)
        rdch_cap_sample(&cap, 11, 12, i % 2 ? RDCH_CAP_IN_RANGE : RDCH_CAP_DOWN);
    rdch_cap_sample(&cap, 21, 22, RDCH_CAP_DOWN);
    read_lease(token, 0);
    CHECK(!word(out + 24) && word(out + 26) == 1);
    rdch_cap_sample(&cap, 23, 24, RDCH_CAP_WRONG_TOOL);
    rdch_cap_sample(&cap, 25, 26, RDCH_CAP_DOWN);
    read_lease(token, 0);
    CHECK(!word(out + 24) && !word(out + 26));
    rdch_cap_sample(&cap, 27, 28, 0);
    rdch_cap_sample(&cap, 29, 30, RDCH_CAP_DOWN);
    read_lease(token, 0);
    CHECK(word(out + 24) == 2);
    now += 4999;
    rdch_cap_tick(&cap);
    CHECK(!left);
    ++now;
    rdch_cap_tick(&cap);
    CHECK(left == 1);
    read_lease(token, 7);
    now = 0xffff0000UL;
    token = begin();
    for (i = 0; i < 44; ++i) {
        now += 4000;
        read_lease(token, 0);
    }
    now += 3999;
    read_lease(token, 0);
    ++now;
    read_lease(token, 7);
    CHECK(left == 2);
}

static void writes(void)
{
    rdch_u32 token, write;
    unsigned i;
    now = 0xfffffff0UL;
    token = begin();
    save_input(RDCH_CAP_SAVE_FIT, token, 1);
    call(RDCHCTL_CAL_SAVE, 88, 31, 3, 0);
    req[24] = 0;
    call(RDCHCTL_CAL_SAVE, 88, 32, 8, 24);
    CHECK(!validated && left == 2);
    write = save(RDCH_CAP_SAVE_FIT, token, 1);
    CHECK(left == 3);
    read_lease(token, 6);
    request(1, 0, 24);
    call(RDCHCTL_CAL_BEGIN, 24, 40, 5, 24);
    now += 59999;
    rdch_cap_tick(&cap);
    call(RDCHCTL_CAL_BEGIN, 24, 40, 5, 24);
    ++now;
    rdch_cap_tick(&cap);
    request(0, write, 24);
    call(RDCHCTL_CAL_APPLY, 24, 24, 7, 24);
    CHECK(!confirmed);
    busy = 1;
    for (i = RDCH_CAP_RESET; i <= RDCH_CAP_REAPPLY; ++i) {
        save_input(i, i == RDCH_CAP_VERIFY ? 90 : 0, 1);
        call(RDCHCTL_CAL_SAVE, 88, 32, 5, 24);
    }
    busy = 0;
    fake_init(&store);
    save_input(RDCH_CAP_RESET, 0, 8);
    memcpy(baseline, req + 24, sizeof baseline);
    store_record(FAKE_C, baseline);
    terminal = 1;
    terminal_at = now;
    save_input(RDCH_CAP_VERIFY, 89, 1);
    call(RDCHCTL_CAL_SAVE, 88, 32, 6, 24);
    write = save(RDCH_CAP_VERIFY, 90, 1);
    request(0, write, 24);
    call(RDCHCTL_CAL_APPLY, 24, 23, 3, 0);
    CHECK(!confirmed);
    confirmation = RDCH_CAP_DEFERRED;
    call(RDCHCTL_CAL_APPLY, 24, 24, 9, 24);
    CHECK(dword(out + 16) == write);
    call(RDCHCTL_CAL_APPLY, 24, 24, 6, 24);
    request(0, 0, 24);
    call(RDCHCTL_CAL_IDENTITY, 24, 224, 0, 224);
    CHECK(dword(out + 28) == 0);
    terminal = 0;

    confirmation = RDCH_CAP_OK;
    write = save(RDCH_CAP_REAPPLY, 0, 1);
    request(0, write, 24);
    call(RDCHCTL_CAL_APPLY, 24, 24, 0, 24);
    request(0, 0, 24);
    call(RDCHCTL_CAL_IDENTITY, 24, 224, 0, 224);
    CHECK(dword(out + 28) == 1);
    save_input(RDCH_CAP_RESET, 0, 1);
    call(RDCHCTL_CAL_SAVE, 88, 32, 8, 24);
    save_input(RDCH_CAP_RESET, 0, 0x80000001UL);
    call(RDCHCTL_CAL_SAVE, 88, 32, 8, 24);
}

static void teardown(void)
{
    rdch_u32 token, write;
    unsigned before = left;
    token = begin();
    rdch_cap_cleanup(&cap, &bob);
    read_lease(token, 0);
    rdch_cap_cleanup(&cap, &alice);
    rdch_cap_cleanup(&cap, &alice);
    CHECK(left == before + 1);
    read_lease(token, 6);
    token = begin();
    request(0, token, 24);
    call(RDCHCTL_CAL_END, 24, 23, 3, 0);
    call(RDCHCTL_CAL_END, 24, 24, 0, 24);
    CHECK(dword(out + 16) == token);
    read_lease(token, 6);
    write = save(RDCH_CAP_RESET, 0, 2);
    request(0, write, 24);
    call(RDCHCTL_CAL_END, 24, 23, 3, 0);
    call(RDCHCTL_CAL_END, 24, 24, 0, 24);
    call(RDCHCTL_CAL_APPLY, 24, 24, 6, 24);
    write = save(RDCH_CAP_RESET, 0, 2);
    rdch_cap_cleanup(&cap, &alice);
    request(0, write, 24);
    call(RDCHCTL_CAL_APPLY, 24, 24, 6, 24);
    write = save(RDCH_CAP_RESET, 0, 2);
    rdch_cap_stop(&cap);
    request(0, write, 24);
    call(RDCHCTL_CAL_APPLY, 24, 24, 6, 24);
    ++route.generation;
    rdch_cap_start(&cap, &route, 0);
    call(RDCHCTL_CAL_APPLY, 24, 24, 6, 24);
    CHECK(begin() != token);
    rdch_cap_stop(&cap);
    CHECK(left == before + 3);
}

static void shared_owner(void)
{
    struct rdch_cal_record installed;
    rdch_u32 token;
    unsigned written;

    route.bind_owner = 0;
    route.binding_len = 0;
    ++route.generation;
    rdch_cap_start(&cap, &route, 0);
    request(1, 0, 24);
    call(RDCHCTL_CAL_BEGIN, 24, 40, 10, 24);
    request(0, 0, 24);
    call(RDCHCTL_CAL_IDENTITY, 24, 224, 10, 24);
    rdch_cap_stop(&cap);

    route.binding_len = 3;
    route.bounds[0] = 123;
    route.bounds[1] = 456;
    ++route.generation;
    memset(&installed, 0, sizeof installed);
    installed.revision = 0xffffffffUL;
    rdch_cap_start(&cap, &route, &installed);
    request(2, 0, 24);
    req[12] = RDCH_ST_KIND_PEN;
    call(RDCHCTL_CAL_BEGIN, 24, 40, 0, 40);
    CHECK(word(out + 24) == 123 && word(out + 26) == 456);
    token = dword(out + 16);
    request(1, 0, 24);
    call(RDCHCTL_CAL_BEGIN, 24, 40, 5, 24);
    read_lease(token, 6);
    owner = &bob;
    request(0, token, 24);
    req[12] = RDCH_ST_KIND_PEN;
    call(RDCHCTL_CAL_READ, 24, 224, 0, 224);
    rdch_cap_cleanup(&cap, &bob);
    call(RDCHCTL_CAL_READ, 24, 224, 0, 224);
    rdch_cap_cleanup(&cap, &alice);
    call(RDCHCTL_CAL_READ, 24, 224, 6, 24);
    owner = &alice;

    save_input(RDCH_CAP_RESET, 0, 1);
    CHECK(rdch_cap_call(&cap, RDCHCTL_CAL_SAVE, owner, req, 88,
                        req, sizeof req, &written) == 0);
    CHECK(written == 32 && word(req + 20) == 0 && dword(req + 28) == 1);
    request(0, dword(req + 24), 24);
    call(RDCHCTL_CAL_APPLY, 24, 24, 0, 24);
    request(0, 0, 24);
    call(RDCHCTL_CAL_IDENTITY, 24, 224, 0, 224);
    CHECK(dword(out + 28) == 1);
    rdch_cap_stop(&cap);
}

static void distinct_tokens(void)
{
    struct rdch_cap peer;
    struct rdch_cap_route second = route;
    rdch_u32 token;
    unsigned written;

    rdch_cap_start(&cap, &route, 0);
    token = save(RDCH_CAP_RESET, 0, 1);
    second.id++;
    rdch_cap_init(&peer, &host, 0, &sequence);
    rdch_cap_start(&peer, &second, 0);
    save_input(RDCH_CAP_RESET, 0, 1);
    put(req + 4, second.id);
    CHECK(rdch_cap_call(&peer, RDCHCTL_CAL_SAVE, owner, req, 88,
                        out, 32, &written) == 0);
    CHECK(written == 32 && dword(out + 24) && dword(out + 24) != token);
    request(0, token, 24);
    put(req + 4, second.id);
    CHECK(rdch_cap_call(&peer, RDCHCTL_CAL_APPLY, owner, req, 24,
                        out, 24, &written) == 0);
    CHECK(written == 24 && word(out + 20) == RDCH_CAP_STALE);
    rdch_cap_stop(&peer);
    rdch_cap_stop(&cap);
}

static void apply_token(rdch_u32 token, unsigned result)
{
    request(0, token, 24);
    call(RDCHCTL_CAL_APPLY, 24, 24, result, 24);
    if (result == RDCH_CAP_OK || result == RDCH_CAP_DEFERRED)
        CHECK(dword(out + 16) == token);
}

static void identity(rdch_u32 revision)
{
    request(0, 0, 24);
    call(RDCHCTL_CAL_IDENTITY, 24, 224, 0, 224);
    CHECK(dword(out + 28) == revision);
}

static void deadline(void)
{
    unsigned i, before = confirmed;
    rdch_u32 token, stamp;
    for (i = 0; i < 2; ++i) {
        now = i ? 0x7ffff000UL : 0xfffffff0UL;
        token = begin();
        validation_delay = 1000;
        leave_delay = 1000;
        token = save(RDCH_CAP_SAVE_FIT, token, 1);
        leave_delay = validation_delay = 0;
        stamp = now;
        now = stamp + 59999UL;
        rdch_cap_tick(&cap);
        request(1, 0, 24);
        call(RDCHCTL_CAL_BEGIN, 24, 40, RDCH_CAP_BUSY, 24);
        ++now;
        rdch_cap_tick(&cap);
        apply_token(token, RDCH_CAP_EXPIRED);
        CHECK(confirmed == before);
    }
}

static void mapping(rdch_u32 revision, rdch_u16 x, rdch_u16 y)
{
    struct rdch_cal_point point = {16000, 24000}, mapped;
    CHECK(cap.has_record && rdch_cal_apply(&cap.installed, point, &mapped));
    CHECK(mapped.x == x && mapped.y == y);
    identity(revision);
}

/* Affine record, Q13 (8192, 0, 1024, 0, 8192, 0), unbound rotation. */
static const rdch_u8 golden_fit[RDCH_CAL_BYTES] = {
    1, 0, 64, 0, 2, 0, 4, 0, 0, 32, 0, 0, 0, 0, 0, 0,
    0, 4, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 255, 255, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0
};

static void no_pending_write(void)
{
    static const rdch_u8 empty[RDCH_CAL_BYTES];
    CHECK(!cap.write.value && !memcmp(cap.pending, empty, sizeof empty));
}

static void superseding_install(void)
{
    struct rdch_cal_record installed;
    rdch_u32 lease, token, successor;
    unsigned before = confirmed, checks = validated, releases;

    struct rdch_cap_route hosted = route;
    static const char path[] = "System\\CurrentControlSet\\Services\\Class\\Touch\\0000\\Parameters";

    hosted.store = 4;
    hosted.path = path;
    hosted.path_len = sizeof path - 1;
    rdch_cap_start(&cap, &hosted, 0);
    CHECK(rdch_cal_decode(&installed, golden_fit, sizeof golden_fit, 1) ==
          RDCH_SEAL_VALID);
    installed.revision = 1;
    rdch_cap_install(&cap, &installed);
    lease = begin();
    rdch_cap_sample(&cap, 1000, 2000, RDCH_CAP_DOWN | RDCH_CAP_IN_RANGE);
    CHECK(cap.count == 1);
    releases = left;
    held_output = 1;
    delivery_wait_up = 0;

    installed.revision = 2;
    installed.q[2] = -1024;
    rdch_cap_install(&cap, &installed);
    read_lease(lease, RDCH_CAP_STALE);
    CHECK(!cap.count && !cap.queue[0].flags && !cap.queue[0].x && !cap.queue[0].y);
    CHECK(left == releases + 1 && leave_kind == 0);
    CHECK(!held_output && delivery_wait_up);
    save_input(RDCH_CAP_SAVE_FIT, lease, 3);
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_STALE, 24);
    CHECK(validated == checks);
    mapping(2, 7808, 24000);

    token = save(RDCH_CAP_RESET, 0, 3);
    installed.revision = 4;
    releases = left;
    held_output = 1;
    delivery_wait_up = 0;
    rdch_cap_install(&cap, &installed);
    no_pending_write();
    apply_token(token, RDCH_CAP_STALE);
    mapping(4, 7808, 24000);
    CHECK(confirmed == before && left == releases + 1 && leave_kind == 0);
    CHECK(!held_output && delivery_wait_up);

    releases = left;
    successor = save(RDCH_CAP_RESET, 0, 5);
    owner = &bob;
    apply_token(successor, RDCH_CAP_STALE);
    owner = &alice;
    apply_token(token, RDCH_CAP_STALE);
    mapping(4, 7808, 24000);
    CHECK(confirmed == before && left == releases);
    apply_token(successor, RDCH_CAP_OK);
    identity(5);
    CHECK(confirmed == before + 1 && left == releases + 1 && leave_kind == 0);
}

static void apply_wrong_route(void)
{
    struct rdch_cal_record installed;
    rdch_u32 token;
    unsigned i, before = confirmed, releases;

    CHECK(rdch_cal_decode(&installed, golden_fit, sizeof golden_fit, 1) ==
          RDCH_SEAL_VALID);
    rdch_cap_install(&cap, &installed);
    token = save(RDCH_CAP_RESET, 0, 3);
    releases = left;
    for (i = 0; i < 2; ++i) {
        request(0, token, 24);
        if (i == 0)
            put(req + 4, route.id + 1);
        else
            put(req + 8, route.generation + 1);
        call(RDCHCTL_CAL_APPLY, 24, 24, RDCH_CAP_STALE, 24);
        CHECK(cap.write.value == token && confirmed == before && left == releases);
        mapping(2, 24192, 24000);
    }
    apply_token(token, RDCH_CAP_OK);
    mapping(3, 16000, 24000);
    CHECK(confirmed == before + 1 && left == releases + 1 && leave_kind == 0);
}

static void idle_wrap(void)
{
    unsigned i, before = left;
    rdch_u32 token;
    for (i = 0; i < 2; ++i) {
        now = 0xffffff00UL;
        token = begin();
        now += 100;
        read_lease(token, RDCH_CAP_OK);
        now += 4999UL;
        if (!i) {
            owner = &bob;
            read_lease(token, RDCH_CAP_STALE);
            owner = &alice;
        } else {
            request(0, token, 24);
            call(RDCHCTL_CAL_READ, 24, 223, RDCH_CAP_SHORT, 0);
        }
        rdch_cap_tick(&cap);
        CHECK(left == before + i);
        ++now;
        rdch_cap_tick(&cap);
        CHECK(left == before + i + 1);
        read_lease(token, RDCH_CAP_EXPIRED);
    }
}

static void sample_at(unsigned slot, rdch_u32 ms, unsigned x, unsigned y,
                      unsigned flags)
{
    const rdch_u8 *row = out + 32 + 12 * slot;
    CHECK(dword(row) == ms && word(row + 4) == x && word(row + 6) == y);
    CHECK(word(row + 8) == flags && !word(row + 10));
}

/* Section 5.1: after an overflow, the client redraws and waits for a wire up. */
static void client_samples(int *lifted, unsigned *accepted)
{
    unsigned i;
    if (word(out + 26))
        *lifted = 0;
    for (i = 0; i < word(out + 24); ++i) {
        unsigned flags = word(out + 40 + 12 * i);
        if (flags & (RDCH_CAP_MULTIPLE | RDCH_CAP_WRONG_TOOL | RDCH_CAP_DISCONTINUITY))
            *lifted = 0;
        else if (!(flags & RDCH_CAP_DOWN))
            *lifted = 1;
        else if (*lifted) {
            ++*accepted;
            *lifted = 0;
        }
    }
}

static void binding_boundary(void)
{
    struct rdch_cap_route boundary = route;
    char binding[193];

    memset(binding, 'a', sizeof binding);
    binding[191] = 'z';
    boundary.binding = binding;
    boundary.binding_len = 192;
    rdch_cap_start(&cap, &boundary, 0);
    request(0, 0, 24);
    call(RDCHCTL_CAL_IDENTITY, 24, 224, RDCH_CAP_OK, 224);
    CHECK(word(out + 24) == 192 && word(out + 26) == boundary.store);
    CHECK(!memcmp(out + 32, binding, 192));

    boundary.binding_len = 193;
    rdch_cap_start(&cap, &boundary, 0);
    call(RDCHCTL_CAL_IDENTITY, 24, 224, RDCH_CAP_REFUSED, 24);
    rdch_cap_start(&cap, &route, 0);
}

static void identity_path_extension(void)
{
    static const char path[] = "Software\\RDC\\Parameters";
    static char bounded[260];
    static const struct {
        const char *path;
        unsigned length, capacity, store, result, written;
    } cases[] = {
        {path, sizeof path - 1, 223, 4, RDCH_CAP_SHORT, 0},
        {path, sizeof path - 1, 224, 4, RDCH_CAP_OK, 224},
        {path, sizeof path - 1, 225 + sizeof path - 1, 4, RDCH_CAP_OK, 224},
        {path, sizeof path - 1, 226 + sizeof path - 1, 4, RDCH_CAP_OK,
         226 + sizeof path - 1},
        {" ", 1, 227, 4, RDCH_CAP_OK, 227},
        {"~", 1, 485, 4, RDCH_CAP_OK, 227},
        {bounded, 259, 485, 4, RDCH_CAP_OK, 485},
        {bounded, 260, 486, 4, RDCH_CAP_OK, 224},
        {"", 0, 485, 4, RDCH_CAP_OK, 224},
        {"\x1f", 1, 485, 4, RDCH_CAP_OK, 224},
        {"\x7f", 1, 485, 4, RDCH_CAP_OK, 224},
        {"\x80", 1, 485, 4, RDCH_CAP_OK, 224},
        {"\\A", 2, 485, 4, RDCH_CAP_OK, 224},
        {"A\\", 2, 485, 4, RDCH_CAP_OK, 224},
        {"A\\\\B", 4, 485, 4, RDCH_CAP_OK, 224},
        {path, sizeof path - 1, 485, 1, RDCH_CAP_OK, 224},
        {path, sizeof path - 1, 485, 2, RDCH_CAP_OK, 224},
        {path, sizeof path - 1, 485, 3, RDCH_CAP_OK, 224},
        {path, sizeof path - 1, 485, 5, RDCH_CAP_OK, 224},
        {0, 0, 485, 4, RDCH_CAP_OK, 224}
    };
    struct rdch_cap_route hosted = route;
    unsigned i;

    memset(bounded, 'A', sizeof bounded);
    request(0, 0, 24);
    for (i = 0; i < sizeof cases / sizeof *cases; ++i) {
        hosted.path = cases[i].path;
        hosted.path_len = cases[i].length;
        hosted.store = cases[i].store;
        rdch_cap_start(&cap, &hosted, 0);
        call(RDCHCTL_CAL_IDENTITY, 24, cases[i].capacity, cases[i].result,
             cases[i].written);
        if (cases[i].written > 224) {
            CHECK(word(out + 224) == hosted.path_len);
            CHECK(!memcmp(out + 226, hosted.path, hosted.path_len));
        }
    }

    hosted.path = path;
    hosted.path_len = sizeof path - 1;
    rdch_cap_start(&cap, &hosted, 0);
    allowed = 0;
    call(RDCHCTL_CAL_IDENTITY, 24, 485, RDCH_CAP_REFUSED, 24);
    allowed = 1;
    req[11] ^= 1;
    call(RDCHCTL_CAL_IDENTITY, 24, 485, RDCH_CAP_STALE, 24);
    req[11] ^= 1;
    access = 0;
    call(RDCHCTL_CAL_IDENTITY, 24, 485, RDCH_CAP_UNAUTHORIZED, 0);
    access = 1;
    req[22] = 1;
    call(RDCHCTL_CAL_IDENTITY, 24, 485, RDCH_CAP_MALFORMED, 0);
}

static void lease_reset_and_cleanup(void)
{
    unsigned before = validated;
    rdch_u32 token;

    busy = 0;
    token = begin();
    save_input(RDCH_CAP_RESET, 0, 1);
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_BUSY, 24);
    CHECK(validated == before);
    read_lease(token, RDCH_CAP_OK);

    now += 5000;
    rdch_cap_tick(&cap);
    read_lease(token, RDCH_CAP_EXPIRED);
    rdch_cap_cleanup(&cap, owner);
    read_lease(token, RDCH_CAP_STALE);
}

static void sample_fifo(void)
{
    static const unsigned flags[] = {
        RDCH_CAP_IN_RANGE | RDCH_CAP_DOWN, RDCH_CAP_IN_RANGE,
        RDCH_CAP_MULTIPLE, RDCH_CAP_WRONG_TOOL, RDCH_CAP_DISCONTINUITY,
        RDCH_CAP_IN_RANGE
    };
    rdch_u32 token;
    unsigned i, batch, accepted = 0;
    int lifted = 1;
    now = 0xfffffffaUL;
    known_up = 1;
    request(2, 0, 24);
    req[12] = RDCH_ST_KIND_PEN;
    call(RDCHCTL_CAL_BEGIN, 24, 40, RDCH_CAP_OK, 40);
    token = dword(out + 16);
    request(0, token, 24);
    req[12] = RDCH_ST_KIND_PEN;
    rdch_cap_sample(&cap, 100, 200, RDCH_CAP_IN_RANGE);
    call(RDCHCTL_CAL_READ, 24, 224, RDCH_CAP_OK, 224);
    CHECK(word(out + 24) == 1 && dword(out + 16) == token);
    sample_at(0, 0, 100, 200, RDCH_CAP_IN_RANGE);
    now += 9;
    rdch_cap_sample(&cap, 101, 201, RDCH_CAP_IN_RANGE);
    call(RDCHCTL_CAL_READ, 24, 224, RDCH_CAP_OK, 224);
    CHECK(!word(out + 24));
    ++now;
    rdch_cap_sample(&cap, 102, 202, RDCH_CAP_IN_RANGE);
    for (i = 0; i < sizeof flags / sizeof *flags; ++i)
        rdch_cap_sample(&cap, 110 + i, 210 + i, flags[i]);
    call(RDCHCTL_CAL_READ, 24, 224, RDCH_CAP_OK, 224);
    CHECK(word(out + 24) == 7 && !word(out + 26) && !dword(out + 28));
    sample_at(0, 10, 102, 202, RDCH_CAP_IN_RANGE);
    for (i = 0; i < sizeof flags / sizeof *flags; ++i)
        sample_at(i + 1, 10, 110 + i, 210 + i, flags[i]);

    for (batch = 0; batch < 2; ++batch) {
        for (i = 0; i < 16; ++i) {
            ++now;
            rdch_cap_sample(&cap, 300 + i, 500 - i,
                            RDCH_CAP_IN_RANGE | (i % 2 ? RDCH_CAP_DOWN : 0) |
                            (!i ? RDCH_CAP_WRONG_TOOL : 0));
        }
        if (!batch) {
            call(RDCHCTL_CAL_READ, 24, 224, RDCH_CAP_OK, 224);
            CHECK(word(out + 24) == 16 && !word(out + 26));
            for (i = 0; i < 16; ++i)
                sample_at(i, 11 + i, 300 + i, 500 - i,
                          RDCH_CAP_IN_RANGE | (i % 2 ? RDCH_CAP_DOWN : 0) |
                          (!i ? RDCH_CAP_WRONG_TOOL : 0));
        }
    }
    /* Tip-up is sample 17 and must survive the discarded batch. */
    rdch_cap_sample(&cap, 700, 800, RDCH_CAP_IN_RANGE);
    call(RDCHCTL_CAL_READ, 24, 224, RDCH_CAP_OK, 224);
    CHECK(word(out + 24) == 1 && word(out + 26) == 1);
    sample_at(0, 42, 700, 800, RDCH_CAP_IN_RANGE);
    client_samples(&lifted, &accepted);
    rdch_cap_sample(&cap, 701, 801, RDCH_CAP_IN_RANGE | RDCH_CAP_DOWN);
    call(RDCHCTL_CAL_READ, 24, 224, RDCH_CAP_OK, 224);
    CHECK(word(out + 24) == 1 && !word(out + 26));
    sample_at(0, 42, 701, 801, RDCH_CAP_IN_RANGE | RDCH_CAP_DOWN);
    client_samples(&lifted, &accepted);
    CHECK(accepted == 1);
    rdch_cap_sample(&cap, 702, 802, RDCH_CAP_IN_RANGE);
    rdch_cap_sample(&cap, 703, 803, RDCH_CAP_IN_RANGE | RDCH_CAP_DOWN);
    call(RDCHCTL_CAL_READ, 24, 224, RDCH_CAP_OK, 224);
    CHECK(word(out + 24) == 2 && !word(out + 26));
    sample_at(0, 42, 702, 802, RDCH_CAP_IN_RANGE);
    sample_at(1, 42, 703, 803, RDCH_CAP_IN_RANGE | RDCH_CAP_DOWN);
    client_samples(&lifted, &accepted);
    CHECK(accepted == 2);
    call(RDCHCTL_CAL_END, 24, 24, RDCH_CAP_OK, 24);
}

static void publication_revision(void)
{
    struct rdch_cal_record record;
    rdch_u32 token;
    unsigned releases;

    CHECK(rdch_cal_decode(&record, golden_fit, sizeof golden_fit, 1) ==
          RDCH_SEAL_VALID);
    record.revision = 1;
    rdch_cap_install(&cap, &record);
    token = save(RDCH_CAP_RESET, 0, 2);
    releases = left;
    /* Inject an advanced in-force revision with the token still live to
     * exercise the defensive comparison independently of install revocation. */
    cap.installed.revision = 3;
    apply_token(token, RDCH_CAP_INVALID);
    mapping(3, 24192, 24000);
    CHECK(left == releases);
    apply_token(token, RDCH_CAP_STALE);
}

static void save_rejections(void)
{
    static const rdch_u32 revisions[] = {0, 1, 2, 0x80000002UL};
    struct rdch_cal_record record;
    unsigned i, checked = validated, releases;
    rdch_u32 lease;

    CHECK(rdch_cal_decode(&record, golden_fit, sizeof golden_fit, 1) ==
          RDCH_SEAL_VALID);
    rdch_cap_install(&cap, &record);
    lease = begin();
    releases = left;
    for (i = 0; i < sizeof revisions / sizeof *revisions; ++i) {
        save_input(RDCH_CAP_SAVE_FIT, lease, 3);
        put(req + 84, revisions[i]);
        call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_INVALID, 24);
    }
    save_input(RDCH_CAP_SAVE_FIT, lease, 3);
    put(req + 32, 32768UL);
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_INVALID, 24);
    save_input(RDCH_CAP_SAVE_FIT, lease, 3);
    req[79] = 1;
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_INVALID, 24);
    save_input(RDCH_CAP_RESET, 0, 3);
    req[14] = RDCH_CAP_SAVE_FIT;
    put(req + 16, lease);
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_INVALID, 24);
    CHECK(validated == checked && left == releases);

    save_input(RDCH_CAP_SAVE_FIT, lease, 3);
    allowed = 0;
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_REFUSED, 24);
    CHECK(validated == checked);
    allowed = 1;
    serial_ok = 0;
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_REFUSED, 24);
    serial_ok = 1;
    CHECK(validated == checked + 1 && left == releases);
    read_lease(lease, RDCH_CAP_OK);
    call(RDCHCTL_CAL_END, 24, 24, RDCH_CAP_OK, 24);

    save_input(RDCH_CAP_SAVE_FIT, lease, 3);
    req[14] = RDCH_CAP_RESET;
    put(req + 16, 0);
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_INVALID, 24);
    CHECK(validated == checked + 1);
}

static void adapter_readback(void)
{
    rdch_u8 other[RDCH_CAL_BYTES];
    struct rdch_cal_record installed;
    rdch_u32 token, lease;
    unsigned i, releases;

    CHECK(rdch_cal_decode(&installed, golden_fit, sizeof golden_fit, 1) ==
          RDCH_SEAL_VALID);
    installed.revision = 1;
    installed.q[2] = 0;
    rdch_cap_install(&cap, &installed);
    fake_init(&store);
    store_readback = 1;
    golden_save = golden_fit;
    memcpy(other, golden_fit, sizeof other);
    other[17] = 8;
    store_record(FAKE_B, golden_fit);
    for (i = 0; i < 4; ++i) {
        if (i == 1)
            store_record(FAKE_C, other);
        if (i == 3)
            store_record(FAKE_C, golden_fit);
        confirmation = i % 2 ? RDCH_CAP_DEFERRED : RDCH_CAP_OK;
        lease = begin();
        request(RDCH_CAP_SAVE_FIT, lease, 88);
        memcpy(req + 24, golden_fit, sizeof golden_fit);
        call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_OK, 32);
        token = dword(out + 24);
        releases = left;
        apply_token(token, i == 3 ? RDCH_CAP_DEFERRED : RDCH_CAP_INVALID);
        CHECK(left == releases);
        mapping(1, 16000, 24000);
        apply_token(token, RDCH_CAP_STALE);
    }
    request(RDCH_CAP_REAPPLY, 0, 88);
    memcpy(req + 24, golden_fit, sizeof golden_fit);
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_OK, 32);
    token = dword(out + 24);
    confirmation = RDCH_CAP_OK;
    apply_token(token, RDCH_CAP_OK);
    CHECK(left == releases + 1 && leave_kind == 0);
    mapping(2, 24192, 24000);
    store_readback = 0;
    golden_save = 0;
}

static void verify_rejected(unsigned result)
{
    unsigned checks = validated;
    rdch_u32 old_sequence = sequence;

    call(RDCHCTL_CAL_SAVE, 88, 32, result, 24);
    CHECK(validated == checks + 1 && sequence == old_sequence);
    no_pending_write();
}

static void verify_baseline(void)
{
    struct rdch_cal_record tuple;
    rdch_u8 other[RDCH_CAL_BYTES], proposed[RDCH_CAL_BYTES];
    rdch_u32 token;
    memset(&tuple, 0, sizeof tuple);
    tuple.mode = 4;
    tuple.protocol = 1;
    tuple.points = 4;
    tuple.raw[0] = 100;
    tuple.raw[1] = 3900;
    tuple.raw[2] = 200;
    tuple.raw[3] = 3800;
    tuple.touch[0] = 300;
    tuple.touch[1] = 63000U;
    tuple.touch[2] = 400;
    tuple.touch[3] = 64000U;
    tuple.flags = RDCH_CAL_SWAP | RDCH_CAL_INVERT_X;
    tuple.revision = 1;
    rdch_cap_install(&cap, &tuple);
    CHECK(rdch_cal_encode(baseline, sizeof baseline, &tuple));
    tuple.verified = 9600;
    CHECK(rdch_cal_encode(other, sizeof other, &tuple));
    fake_init(&store);
    store_record(FAKE_C, other);
    store_record(FAKE_B, baseline);

    checked_protocol = protocol = 1;
    baud = checked_baud = 9600;
    terminal_at = now = 0xfffffff0UL;
    terminal = 1;
    ++tuple.revision;
    request(RDCH_CAP_VERIFY, 90, 88);
    CHECK(rdch_cal_encode(proposed, sizeof proposed, &tuple));
    verify_expected = proposed;
    memcpy(req + 24, proposed, sizeof proposed);
    verify_rejected(RDCH_CAP_STALE);
    store_record(FAKE_C, baseline);
    baud = 19200;
    verify_rejected(RDCH_CAP_STALE);
    baud = checked_baud;
    protocol = 2;
    verify_rejected(RDCH_CAP_STALE);
    protocol = checked_protocol;
    now = terminal_at + 29999UL;
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_OK, 32);
    token = dword(out + 24);
    request(0, token, 24);
    call(RDCHCTL_CAL_END, 24, 24, RDCH_CAP_OK, 24);
    ++now;
    request(RDCH_CAP_VERIFY, 90, 88);
    memcpy(req + 24, proposed, sizeof proposed);
    verify_rejected(RDCH_CAP_EXPIRED);
    verify_expected = 0;
    terminal = 0;
    identity(1);
}

static void peer_call(struct rdch_cap *target, const struct rdch_cap_route *r,
                      rdch_u32 op, unsigned flags, unsigned result)
{
    unsigned length = op == RDCHCTL_CAL_SAVE ? 88 : 24, written;
    unsigned capacity = op == RDCHCTL_CAL_SAVE ? 32 : 40;
    if (op == RDCHCTL_CAL_SAVE)
        save_input(flags, flags == RDCH_CAP_VERIFY ? 90 : 0, 1);
    else
        request(flags, 0, length);
    put(req + 4, r->id);
    req[12] = r->kinds == (1U << RDCH_ST_KIND_PEN) ? RDCH_ST_KIND_PEN :
              RDCH_ST_KIND_SCREEN;
    CHECK(rdch_cap_call(target, op, owner, req, length, out, capacity, &written) ==
          RDCH_CAP_OK);
    CHECK(word(out + 20) == result && written == (result ? 24 : capacity));
}

/* Host-side Stream Start uses the same locator exclusion as wire Begin/Save. */
static unsigned stream_start(struct locator *local)
{
    if (local->cap->lease.value || local->cap->write.value || peer_busy(local))
        return RDCH_CAP_BUSY;
    local->checking = 1;
    return RDCH_CAP_OK;
}

static void locator_peers(void)
{
    struct rdch_cap peer;
    struct rdch_cap_route other = route;
    struct locator a, b;
    unsigned scenario, hold, flag, blocked;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    a.cap = &cap;
    b.cap = &peer;
    a.peer = &b;
    b.peer = &a;
    a.id = b.id = "fit";
    other.kinds = 1U << RDCH_ST_KIND_PEN;
    rdch_cap_init(&peer, &host, &b, &sequence);
    cap.context = &a;

    for (scenario = 0; scenario < 4; ++scenario) {
        other.id = scenario == 0 || scenario == 3 ? route.id + 1 : route.id;
        b.root = scenario == 1;
        b.view = scenario == 2;
        a.com = b.com = scenario == 3 ? 2 : 0;
        a.protocol = 1;
        b.protocol = 2;
        b.id = scenario == 3 ? "another protocol" : a.id;
        blocked = scenario == 0 || scenario == 3;
        for (hold = 0; hold < 3; ++hold) {
            rdch_cap_start(&cap, &route, 0);
            rdch_cap_start(&peer, &other, 0);
            terminal = 1;
            terminal_at = now;
            store_record(FAKE_C, baseline);
            if (!hold)
                begin();
            else if (hold == 1)
                save(RDCH_CAP_RESET, 0, 1);
            else
                CHECK(stream_start(&a) == RDCH_CAP_OK);

            peer_call(&peer, &other, RDCHCTL_CAL_BEGIN, 2,
                      blocked ? RDCH_CAP_BUSY : RDCH_CAP_OK);
            rdch_cap_cleanup(&peer, owner);
            for (flag = RDCH_CAP_RESET; flag <= RDCH_CAP_REAPPLY; ++flag) {
                peer_call(&peer, &other, RDCHCTL_CAL_SAVE, flag,
                          blocked ? RDCH_CAP_BUSY : RDCH_CAP_OK);
                rdch_cap_cleanup(&peer, owner);
            }
            CHECK(stream_start(&b) == (blocked ? RDCH_CAP_BUSY : RDCH_CAP_OK));
            b.checking = 0;
            rdch_cap_stop(&cap);
            a.checking = 0;
            CHECK(stream_start(&b) == RDCH_CAP_OK);
            b.checking = 0;
            peer_call(&peer, &other, RDCHCTL_CAL_BEGIN, 2, RDCH_CAP_OK);
            rdch_cap_cleanup(&peer, owner);
            for (flag = RDCH_CAP_RESET; flag <= RDCH_CAP_REAPPLY; ++flag) {
                peer_call(&peer, &other, RDCHCTL_CAL_SAVE, flag, RDCH_CAP_OK);
                rdch_cap_cleanup(&peer, owner);
            }
            rdch_cap_stop(&peer);
        }
    }
    terminal = 0;
    cap.context = 0;
}

static void exhaustive_framing(void)
{
    static const struct {
        rdch_u32 op;
        unsigned flags, length, capacity;
    } cases[] = {
        {RDCHCTL_CAL_BEGIN, 1, 24, 40}, {RDCHCTL_CAL_READ, 0, 24, 224},
        {RDCHCTL_CAL_END, 0, 24, 24}, {RDCHCTL_CAL_SAVE, RDCH_CAP_SAVE_FIT, 88, 32},
        {RDCHCTL_CAL_IDENTITY, 0, 24, 224}, {RDCHCTL_CAL_APPLY, 0, 24, 24}
    };
    static const unsigned bad[] = {1, 3, 13, 15, 21, 23};
    unsigned i, j, capbytes, len;
    rdch_u32 op, token = begin();

    for (i = 0; i < sizeof cases / sizeof *cases; ++i) {
        op = cases[i].op;
        len = cases[i].length;
        capbytes = cases[i].capacity;
        request(cases[i].flags, i == 0 || i == 4 ? 0 : token, len);
        for (j = 0; j < capbytes; ++j)
            call(op, len, j, RDCH_CAP_SHORT, 0);
        for (j = 0; j < sizeof bad / sizeof *bad; ++j) {
            req[bad[j]] = 1;
            call(op, len, capbytes, RDCH_CAP_MALFORMED, 0);
            req[bad[j]] = 0;
        }
        req[12] = 0;
        call(op, len, capbytes, RDCH_CAP_MALFORMED, 0);
        req[12] = RDCH_ST_KIND_LAST + 1;
        call(op, len, capbytes, RDCH_CAP_MALFORMED, 0);
        req[12] = RDCH_ST_KIND_SCREEN;
        req[14] = 0xff;
        call(op, len, capbytes, RDCH_CAP_MALFORMED, 0);
        req[14] = (rdch_u8)cases[i].flags;
        access = 0;
        call(op, len, capbytes, RDCH_CAP_UNAUTHORIZED, 0);
        access = 1;

        req[7] = 1;
        call(op, len, capbytes, RDCH_CAP_STALE, 24);
        req[7] = 0;
        req[11] = 1;
        call(op, len, capbytes, RDCH_CAP_STALE, 24);
    }
    read_lease(token, RDCH_CAP_OK);
    call(RDCHCTL_CAL_END, 24, 24, RDCH_CAP_OK, 24);
}

/* Record 0013, section 14.2: a stick request is well-formed; no route carries
 * a stick for capture, so it is answered as stale. */
static void stick_begin_stale(void)
{
    unsigned before = entered;
    request(1, 0, 24);
    req[12] = RDCH_ST_KIND_STICK;
    call(RDCHCTL_CAL_BEGIN, 24, 40, RDCH_CAP_STALE, 24);
    request(2, 0, 24);
    req[12] = RDCH_ST_KIND_STICK;
    call(RDCHCTL_CAL_BEGIN, 24, 40, RDCH_CAP_STALE, 24);
    CHECK(entered == before);
}

static void sequence_exhaustion(void)
{
    rdch_u32 token;
    unsigned before = entered, checks = validated;
    sequence = 0xfffffffeUL;
    token = begin();
    CHECK(token == 0xffffffffUL);
    save_input(RDCH_CAP_SAVE_FIT, token, 1);
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_REFUSED, 24);
    read_lease(token, RDCH_CAP_OK);
    call(RDCHCTL_CAL_END, 24, 24, RDCH_CAP_OK, 24);
    request(1, 0, 24);
    call(RDCHCTL_CAL_BEGIN, 24, 40, RDCH_CAP_REFUSED, 24);
    save_input(RDCH_CAP_RESET, 0, 1);
    call(RDCHCTL_CAL_SAVE, 88, 32, RDCH_CAP_REFUSED, 24);
    CHECK(sequence == 0xffffffffUL && entered == before + 1 && validated == checks);
}

static void run_fixture(void (*fixture)(void))
{
    ++route.generation;
    rdch_cap_start(&cap, &route, 0);
    fixture();
    rdch_cap_stop(&cap);
}

int main(int argc, char **argv)
{
    rdch_cap_init(&cap, &host, 0, &sequence);
    if (argc == 2) {
        if (!strcmp(argv[1], "deadline"))
            run_fixture(deadline);
        else if (!strcmp(argv[1], "install"))
            run_fixture(superseding_install);
        else if (!strcmp(argv[1], "revision"))
            run_fixture(publication_revision);
        else
            return 2;
    } else {
        rdch_cap_start(&cap, &route, 0);
        framing();
        lease_and_queue();
        writes();
        teardown();
        shared_owner();
        distinct_tokens();
        route.bind_owner = 1;
        route.bounds[0] = 0;
        route.bounds[1] = 65535U;
        run_fixture(exhaustive_framing);
        run_fixture(apply_wrong_route);
        run_fixture(idle_wrap);
        run_fixture(binding_boundary);
        run_fixture(identity_path_extension);
        run_fixture(lease_reset_and_cleanup);
        run_fixture(sample_fifo);
        run_fixture(save_rejections);
        run_fixture(adapter_readback);
        run_fixture(verify_baseline);
        run_fixture(locator_peers);
        run_fixture(deadline);
        run_fixture(superseding_install);
        run_fixture(publication_revision);
        run_fixture(sequence_exhaustion);
        run_fixture(stick_begin_stale);
    }
    puts("PASS calibration capture");
    return 0;
}
