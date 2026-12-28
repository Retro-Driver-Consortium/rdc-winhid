/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "core.h"
#include "vxdcal.h"
#include "rdchctl.h"
#include "rdchbind.h"
#include "monstream.h"

/* Record 0013, sections 5 to 7: capture, store reads and the start load of
 * the 9x calibration producer. The client writes the store; the driver
 * only reads it, at start and at Apply. */

extern u32 __cdecl vmm_reg_open(u32 key, const char *sub, u32 *out);
extern u32 __cdecl vmm_reg_close(u32 key);
extern u32 __cdecl vmm_reg_enum(u32 key, u32 i, char *name, u32 len);
extern u32 __cdecl vmm_reg_query(u32 key, const char *name, u32 *rsv, u32 *type, void *data, u32 *len);

/* Windows 98 DDK WINREG.H and WINERROR.H. */
#define CAL_HKLM 0x80000002UL
#define CAL_REG_BINARY 3
#define CAL_ERROR_ACCESS_DENIED 5
#define CAL_ERROR_NOT_FOUND 2
#define CAL_ERROR_NOT_SUPPORTED 50
#define CAL_ERROR_INVALID_PARAMETER 87
#define CAL_ERROR_INSUFFICIENT_BUFFER 122
#define CAL_ERROR_BUSY 170
#define CAL_ERROR_MORE_DATA 234
#define CAL_ERROR_NO_MORE_ITEMS 259

#define CAL_PARENT "Software\\RDC\\WinHid\\Calibration"
#define CAL_ID_BYTES 193
#define CAL_IN_MAX 88U
#define CAL_OUT_MAX 485U
/* Store kind 2: the 9x machine key. */
#define CAL_STORE_MACHINE 2

static struct unit {
    struct rdch_cap cap;
    char binding[CAL_ID_BYTES];
    const struct vxdcal_ops *ops;
    void *ctx;
    unsigned protocol;
    rdch_u32 baud;
    int required, serial, live;
    struct rdch_cap_feed feed;
    struct mon_stream check;
    rdch_u32 check_revision;     /* the revision the check started against */
    int check_superseded;        /* a verified record loaded under the check */
    int lost;                    /* the decoder gave this binding's controller up */
    int fencing;                 /* the check waits for the port's queue */
    rdch_u8 readback[RDCH_CAL_BYTES];
    int readback_valid;
} units[VXDCAL_UNITS];
static rdch_u32 sequence;
static int ioctl_busy;

/* The store. */

static int same_name(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

/* Open <parent>\<id> only under its exact spelling (section 7.4): the
 * registry ignores case, so a key spelled otherwise is left unread. */
static enum rdch_load_value open_binding(const char *id, u32 *key)
{
    static char name[CAL_ID_BYTES + 1];
    static char path[sizeof(CAL_PARENT) + CAL_ID_BYTES + 1];
    u32 parent, error, i;
    int found = 0, n = 0;

    error = vmm_reg_open(CAL_HKLM, CAL_PARENT, &parent);
    if (error) return error == CAL_ERROR_NOT_FOUND ? RDCH_LOAD_ABSENT : RDCH_LOAD_UNAVAILABLE;
    for (i = 0; ; ++i) {
        error = vmm_reg_enum(parent, i, name, sizeof(name) - 1);
        if (error == CAL_ERROR_MORE_DATA) continue;    /* longer than any ID */
        if (error) break;
        name[sizeof(name) - 1] = 0;
        if (same_name(name, id)) found = 1;
    }
    vmm_reg_close(parent);
    if (error != CAL_ERROR_NO_MORE_ITEMS) return RDCH_LOAD_UNAVAILABLE;
    if (!found) return RDCH_LOAD_ABSENT;
    for (i = 0; i < sizeof(CAL_PARENT) - 1; ++i) path[n++] = CAL_PARENT[i];
    path[n++] = '\\';
    for (i = 0; id[i]; ++i) path[n++] = id[i];
    path[n] = 0;
    return vmm_reg_open(CAL_HKLM, path, key) ? RDCH_LOAD_UNAVAILABLE : RDCH_LOAD_VALID;
}

static enum rdch_load_value read_value(u32 key, const char *value, int unsealed, rdch_u8 *record)
{
    static rdch_u8 bytes[RDCH_SEAL_BYTES + 1];
    u32 type = 0, size = sizeof(bytes), error;

    error = vmm_reg_query(key, value, NULL, &type, bytes, &size);
    if (error == CAL_ERROR_NOT_FOUND) return RDCH_LOAD_ABSENT;
    if (error == CAL_ERROR_MORE_DATA) return RDCH_LOAD_DAMAGED;
    if (error) return RDCH_LOAD_UNAVAILABLE;
    if (type != CAL_REG_BINARY || size > sizeof(bytes) ||
        !rdch_seal_decode(record, bytes, size, unsealed))
        return RDCH_LOAD_DAMAGED;
    return RDCH_LOAD_VALID;
}

struct stored {
    struct rdch_load_binding canonical, backup;
    struct rdch_cal_record records[2];
};

static void read_store(const char *id, struct stored *s)
{
    rdch_u8 record[RDCH_CAL_BYTES];
    enum rdch_load_value found;
    u32 key;

    memset(s, 0, sizeof(*s));
    s->canonical.value = s->backup.value = found = open_binding(id, &key);
    if (found != RDCH_LOAD_VALID) return;
    s->canonical.value = read_value(key, "TouchCalData", 1, record);
    if (s->canonical.value == RDCH_LOAD_VALID) {
        if (rdch_cal_decode(&s->records[0], record, RDCH_CAL_BYTES, 1) == RDCH_SEAL_VALID)
            s->canonical.record = &s->records[0];
        else s->canonical.value = RDCH_LOAD_DAMAGED;
    }
    s->backup.value = read_value(key, "TouchCalBackup", 0, record);
    if (s->backup.value == RDCH_LOAD_VALID) {
        if (rdch_cal_decode(&s->records[1], record, RDCH_CAL_BYTES, 1) == RDCH_SEAL_VALID)
            s->backup.record = &s->records[1];
        else s->backup.value = RDCH_LOAD_DAMAGED;
    }
    vmm_reg_close(key);
    /* The spelling must still be the one read (section 7.4). */
    if (open_binding(id, &key) == RDCH_LOAD_VALID) vmm_reg_close(key);
    else {
        memset(s, 0, sizeof(*s));
        s->canonical.value = s->backup.value = RDCH_LOAD_UNAVAILABLE;
    }
}

int vxdcal_has_fit(const char *binding, unsigned protocol, u32 baud)
{
    static struct stored s;
    struct rdch_load_context context;
    struct rdch_load_decision decision;

    memset(&context, 0, sizeof(context));
    read_store(binding, &s);
    context.kind = RDCH_ST_KIND_SCREEN;
    context.protocol = protocol;
    context.verified_baud = baud;
    context.required_fit = 1;
    context.delivery = RDCH_LOAD_START;
    context.source = RDCH_LOAD_REGISTRY_PAIR;
    decision = rdch_load_decide(&context, &s.canonical, &s.backup);
    return decision.record && decision.record->points == 4;
}

/* Delivery state. */

/* A fit this unit may map with. */
static int usable(const struct unit *u)
{
    const struct rdch_cal_record *r = &u->cap.installed;

    /* The start load and the candidate check admit only this port's. */
    return u->cap.has_record && r->mode == 2 && r->points;
}

static int verified(const struct unit *u)
{
    return u->cap.has_record && u->cap.installed.protocol == u->protocol &&
           u->baud && u->cap.installed.verified == u->baud;
}

/* The committed record of this port holds its credential already: an Apply
 * after a Verify was interrupted. */
static int stored_verified(const struct unit *u)
{
    struct rdch_cal_record r;

    return u->readback_valid && u->baud &&
           rdch_cal_decode(&r, u->readback, RDCH_CAL_BYTES, 1) == RDCH_SEAL_VALID &&
           r.protocol == u->protocol && r.verified == u->baud;
}

/* A fit, or a credential, of another rate never takes the place in force.
 * A record without a fit may be unverified. */
static int other_port(const struct unit *u, const struct rdch_cal_record *r)
{
    if (!u->serial) return 0;
    if (r->points) return !rdch_cal_matches_port(r, u->protocol, u->baud);
    return r->verified && r->verified != u->baud;
}

/* A check that waits for its fence neither counts nor runs out. */
static void check_tick(struct unit *u, u32 now)
{
    if (u->fencing) u->check.started = now;
    mon_stream_tick(&u->check, now);
}

static rdch_u32 cal_clock(void *context)
{
    (void)context;
    return plat_ms();
}

static int cal_authorized(void *context, rdch_u32 operation, const void *owner)
{
    /* Section 5.2: on this floor the lease token is the authority. */
    (void)context; (void)operation; (void)owner;
    return 1;
}

static int cal_allowed(void *context, rdch_u32 operation, unsigned kind, unsigned flags)
{
    const struct unit *u = context;
    (void)kind;
    /* Nothing is captured or written for a controller that is gone. */
    if (u->lost) return 0;
    /* A serial port is captured only after its stream was verified. */
    if (operation == RDCHCTL_CAL_BEGIN) return !u->serial || verified(u);
    return operation != RDCHCTL_CAL_SAVE || flags != RDCH_CAP_VERIFY || u->protocol != 0;
}

static int cal_locator_busy(void *context)
{
    const struct unit *u = context;
    return mon_stream_running(&u->check);
}

static int cal_enter(void *context, unsigned kind)
{
    struct unit *u = context;
    u->ops->release(u->ctx);
    return rdch_cap_feed_enter(&u->feed, kind);
}

/* A tool still down gives nothing until it lifts (section 5.3). */
static void cal_leave(void *context, unsigned kind)
{
    struct unit *u = context;
    u->ops->release(u->ctx);
    rdch_cap_feed_leave(&u->feed, kind);
}

static enum rdch_cap_result cal_candidate(void *context, unsigned flags, const void *owner,
                                          rdch_u32 token, const struct rdch_cal_record *record)
{
    struct unit *u = context;
    rdch_u8 bytes[RDCH_CAL_BYTES];
    (void)owner;

    if ((record->mode != 0 && record->mode != 2) || record->protocol != u->protocol)
        return RDCH_CAP_INVALID;
    if (!u->protocol && record->verified) return RDCH_CAP_INVALID;
    switch (flags) {
    case RDCH_CAP_SAVE_FIT:
        if (u->serial && (!verified(u) || record->verified != u->baud))
            return RDCH_CAP_INVALID;
        break;
    case RDCH_CAP_RESET:
        /* Only a completed check creates a port's credential. */
        if (record->mode || (record->verified &&
            (record->verified != u->baud || (!verified(u) && !stored_verified(u)))))
            return RDCH_CAP_INVALID;
        break;
    case RDCH_CAP_VERIFY:
        if (u->check.id != token || u->check_superseded ||
            u->check_revision != u->cap.installed.revision)
            return RDCH_CAP_STALE;
        if (u->check.state != RDCH_STREAM_VERIFIED && u->check.state != RDCH_STREAM_NO_FRAMES)
            return RDCH_CAP_REFUSED;
        if (record->mode || record->points ||
            record->verified != (u->check.state == RDCH_STREAM_VERIFIED ? u->baud : 0))
            return RDCH_CAP_INVALID;
        break;
    case RDCH_CAP_REAPPLY:
        if (other_port(u, record)) return RDCH_CAP_INVALID;
        if (!u->readback_valid || !rdch_cal_encode(bytes, sizeof(bytes), record) ||
            memcmp(bytes, u->readback, sizeof(bytes)))
            return RDCH_CAP_INVALID;
        break;
    case RDCH_CAP_REPAIR:
        if (other_port(u, record)) return RDCH_CAP_INVALID;
        break;
    default:
        break;
    }
    return RDCH_CAP_OK;
}

static enum rdch_cap_result cal_confirm(void *context, const void *owner,
                                        const rdch_u8 *expected, rdch_u8 *actual)
{
    struct unit *u = context;
    (void)owner;
    if (!u->readback_valid || memcmp(expected, u->readback, RDCH_CAL_BYTES))
        return RDCH_CAP_INVALID;
    memcpy(actual, u->readback, RDCH_CAL_BYTES);
    return RDCH_CAP_OK;
}

static const struct rdch_cap_host cal_host = {
    cal_clock, cal_authorized, cal_allowed, cal_locator_busy,
    cal_enter, cal_leave, cal_candidate, cal_confirm
};

/* Owners. */

/* Under the interrupt lock. */
static void stop_unit(unsigned index)
{
    struct unit *u = &units[index];

    if (!u->live) return;
    rdch_cap_stop(&u->cap);
    u->live = 0;
    mon_stream_forget(&u->check);
}

/* Stop only the unit that this owner started. */
void vxdcal_stop_owner(unsigned index, const void *ctx)
{
    u32 f;

    if (index >= VXDCAL_UNITS) return;
    f = irq_save();
    if (units[index].live && units[index].ctx == ctx) stop_unit(index);
    irq_restore(f);
}

void vxdcal_stop(unsigned index)
{
    u32 f;

    if (index >= VXDCAL_UNITS) return;
    f = irq_save();
    stop_unit(index);
    irq_restore(f);
}

void vxdcal_start(unsigned index, const struct vxdcal_start *start)
{
    static struct stored s;
    static const struct rdch_cap_route empty_route;
    struct mon_stream check = {0};
    struct rdch_cap_feed feed = {0};
    struct rdch_cap_route route = empty_route;
    struct rdch_load_context context;
    struct rdch_load_decision decision;
    struct unit *u;
    unsigned n = 0;
    u32 f;

    if (index >= VXDCAL_UNITS) return;
    u = &units[index];
    /* A rebound port keeps its check, and the touch in progress is held to
     * its lift. */
    if (start->rebind && u->live) {
        /* A check made before the controller was known stays; one made for
         * another binding does not. */
        if (!u->protocol || u->protocol == start->protocol) check = u->check;
        feed.down = feed.hold = u->feed.down;
    }
    vxdcal_stop(index);
    u->ops = start->ops;
    u->ctx = start->ctx;
    u->protocol = start->protocol;
    u->baud = start->baud;
    u->required = start->required;
    u->serial = start->serial;
    if (start->binding)
        for (; start->binding[n] && n < CAL_ID_BYTES - 1; ++n) u->binding[n] = start->binding[n];
    u->binding[n] = 0;

    memset(&context, 0, sizeof(context));
    memset(&decision, 0, sizeof(decision));
    context.kind = start->kinds & (1U << RDCH_ST_KIND_SCREEN) ? RDCH_ST_KIND_SCREEN :
                                                                RDCH_ST_KIND_PEN;
    context.protocol = start->protocol;
    context.verified_baud = start->baud;
    context.required_fit = start->required;
    context.delivery = RDCH_LOAD_START;
    context.source = RDCH_LOAD_REGISTRY_PAIR;
    if (n) {
        read_store(u->binding, &s);
        /* A port that was never verified keeps its saved revision: a record
         * without a fit or credential applies to it, and fences it. */
        if (s.canonical.value == RDCH_LOAD_VALID && !s.records[0].points &&
            !s.records[0].verified)
            context.verified_baud = 0;
        decision = rdch_load_decide(&context, &s.canonical, &s.backup);
    }

    route.id = index + 1;
    route.kinds = start->kinds;
    route.bounds[1] = route.bounds[3] = 65535U;
    route.store = CAL_STORE_MACHINE;
    route.binding = u->binding;
    route.binding_len = (rdch_u16)n;
    f = irq_save();
    if (start->current && !start->current(start->current_ctx)) {
        irq_restore(f);
        return;
    }
    route.generation = hid_status_generation(index);
    rdch_cap_init(&u->cap, &cal_host, u, &sequence);
    rdch_cap_start(&u->cap, &route, decision.record);
    u->feed = feed;
    u->readback_valid = 0;
    u->check = check;
    u->live = 1;
    u->lost = 0;
    if (decision.record && !u->ops->fit(u->ctx, decision.record))
        rdch_cap_install(&u->cap, NULL);
    u->check_revision = u->cap.installed.revision;
    /* A check is for an unverified pair only (section 5.4): one carried onto
     * a port that loaded its credential is read, never saved. */
    u->check_superseded = verified(u);
    irq_restore(f);
}

int vxdcal_frame(unsigned index, const struct tw_frame *frame)
{
    struct unit *u;
    int consumed = 0;
    u32 f;

    if (index >= VXDCAL_UNITS) return 0;
    u = &units[index];
    f = irq_save();
    if (u->live) {
        if (mon_stream_running(&u->check) && !u->lost && !u->fencing)
            mon_stream_frame(&u->check,
                             rdch_cap_frame_flags(frame, 0) & RDCH_CAP_DOWN ? 2 : 0,
                             plat_ms());
        rdch_cap_tick(&u->cap);
        consumed = rdch_cap_feed_frame(&u->feed, &u->cap, frame, 0);
    }
    irq_restore(f);
    return consumed;
}

int vxdcal_delivers(unsigned index)
{
    int delivers;
    u32 f;

    if (index >= VXDCAL_UNITS) return 1;
    f = irq_save();
    delivers = !units[index].live || !units[index].required || usable(&units[index]);
    irq_restore(f);
    return delivers;
}

int vxdcal_capturing(unsigned index)
{
    int capturing = 0;
    u32 f;

    if (index >= VXDCAL_UNITS) return 0;
    f = irq_save();
    if (units[index].live) {
        rdch_cap_tick(&units[index].cap);
        capturing = units[index].cap.lease.value != 0;
    }
    irq_restore(f);
    return capturing;
}

int vxdcal_held(unsigned index)
{
    int held = 0;
    u32 f;

    if (index >= VXDCAL_UNITS) return 0;
    f = irq_save();
    if (units[index].live) {
        rdch_cap_tick(&units[index].cap);
        held = units[index].cap.lease.value || units[index].cap.write.value;
    }
    irq_restore(f);
    return held;
}

void vxdcal_bad_frame(unsigned index)
{
    u32 f;

    if (index >= VXDCAL_UNITS) return;
    f = irq_save();
    if (units[index].live && !units[index].fencing)
        mon_stream_frame(&units[index].check, -1, plat_ms());
    irq_restore(f);
}

void vxdcal_fenced(unsigned index)
{
    u32 f;

    if (index >= VXDCAL_UNITS) return;
    f = irq_save();
    if (units[index].fencing) {
        units[index].fencing = 0;
        if (units[index].live && mon_stream_running(&units[index].check))
            units[index].check.started = plat_ms();
    }
    irq_restore(f);
}

int vxdcal_checking(unsigned index)
{
    int running;
    u32 f;

    if (index >= VXDCAL_UNITS) return 0;
    f = irq_save();
    running = units[index].live && mon_stream_running(&units[index].check);
    irq_restore(f);
    return running;
}

void vxdcal_protocol_lost(unsigned index)
{
    struct mon_stream *check;
    u32 f;

    if (index >= VXDCAL_UNITS) return;
    f = irq_save();
    check = &units[index].check;
    /* Until the next start the binding names a controller that is gone. */
    if (units[index].live && units[index].protocol) units[index].lost = 1;
    if (units[index].live && check->id &&
        (mon_stream_running(check) || check->state == RDCH_STREAM_VERIFIED)) {
        check->state = RDCH_STREAM_CANCELLED;
        check->ended = plat_ms();
    }
    irq_restore(f);
}

void vxdcal_status(unsigned index, struct rdch_st_row *row)
{
    struct unit *u;
    u32 f;

    if (index >= VXDCAL_UNITS ||
        (row->kind != RDCH_ST_KIND_SCREEN && row->kind != RDCH_ST_KIND_PEN))
        return;
    u = &units[index];
    f = irq_save();
    if (u->live) {
        /* Status releases nothing: an expired lease is ended by the next
         * frame or call, and only reported here. */
        int captured = u->cap.lease.value && plat_ms() - u->cap.renewed < 5000UL &&
                       plat_ms() - u->cap.lease.stamp < 180000UL;
        row->fit_required = (rdch_u8)(u->required != 0);
        row->cal_valid = (rdch_u8)usable(u);
        /* A port whose controller auto has not found has nothing to reset. */
        if (u->binding[0] || u->serial) {
            row->caps |= RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE;
            if (u->binding[0]) row->caps |= RDCH_ST_CAP_RESET;
            if (!u->required) row->caps |= RDCH_ST_CAP_OPTIONAL_FIT;
            else if (!row->cal_valid) row->caps |= RDCH_ST_CAP_CAPTURE_READY;
        }
        if (u->required) {
            if (!row->cal_valid) row->state &= ~RDCH_ST_S_ENABLED;
            if (u->serial && !verified(u)) row->reason |= RDCH_ST_R_SERIAL_STREAM_UNVERIFIED;
        }
        /* Activity is withheld from the diverted row. */
        /* Activity is withheld from the diverted collection alone. */
        if (captured && u->cap.lease.kind == row->kind) {
            row->state &= ~(RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE);
            row->state |= RDCH_ST_S_CALIBRATING;
            row->reason |= RDCH_ST_R_CAPTURE;
        }
    }
    irq_restore(f);
}

/* DeviceIoControl. */

int vxdcal_is_code(u32 code)
{
    return code == RDCHCTL_CAL_BEGIN || code == RDCHCTL_CAL_READ ||
           code == RDCHCTL_CAL_END || code == RDCHCTL_CAL_SAVE ||
           code == RDCHCTL_CAL_IDENTITY || code == RDCHCTL_CAL_STREAM ||
           code == RDCHCTL_CAL_APPLY;
}

/* The stream check of section 5.4: Start, Read result, Cancel. Under the
 * interrupt lock. */
static enum rdch_cap_result stream_call(struct unit *u, const rdch_u8 *in, unsigned n,
                                        rdch_u8 *out, unsigned max, unsigned *written)
{
    unsigned command, size, result = RDCH_CAP_OK;
    rdch_u32 token, now = plat_ms();

    if (n < 24) return RDCH_CAP_MALFORMED;
    command = rdch_get16(in + 14);
    token = rdch_get32(in + 16);
    if (command < 1 || command > 3 || n != (command == 1 ? 28U : 24U) ||
        rdch_get16(in) != 1 || rdch_get16(in + 2) != n - 24 ||
        rdch_get16(in + 12) != RDCH_ST_KIND_SCREEN || rdch_get32(in + 20) ||
        (command == 1 ? token != 0 : token == 0))
        return RDCH_CAP_MALFORMED;
    size = command == 3 ? 24 : 32;
    if (max < size) return RDCH_CAP_SHORT;
    if (u) {
        check_tick(u, now);
        rdch_cap_tick(&u->cap);
    }
    if (!u || !u->live || !u->serial ||
        rdch_get32(in + 4) != u->cap.route.id ||
        rdch_get32(in + 8) != u->cap.route.generation) {
        result = RDCH_CAP_STALE;
    } else if (command == 1) {
        if (u->cap.lease.value || u->cap.write.value || mon_stream_running(&u->check) ||
            u->lost)
            result = RDCH_CAP_BUSY;
        else if (verified(u) || sequence == 0xffffffffUL)
            result = RDCH_CAP_REFUSED;
        else if (rdch_get32(in + 24) != u->cap.installed.revision)
            result = RDCH_CAP_STALE;
        else {
            token = ++sequence;
            u->check_revision = u->cap.installed.revision;
            u->check_superseded = 0;
            mon_stream_start(&u->check, NULL, token, now);
            u->fencing = u->ops->fence && u->ops->fence(u->ctx);
        }
    } else if (u->check.id != token) {
        result = RDCH_CAP_STALE;
    } else if (command == 3) {
        mon_stream_cancel(&u->check, now);
    }
    if (result) size = 24;
    memcpy(out, in, 24);
    rdch_put16(out + 2, (rdch_u16)(size - 24));
    rdch_put32(out + 16, result ? 0 : token);
    rdch_put16(out + 20, (rdch_u16)result);
    rdch_put16(out + 22, 0);
    if (size == 32) {
        rdch_put32(out + 24, command == 1 ? RDCH_STREAM_MS : (rdch_u32)u->check.state);
        rdch_put32(out + 28, 0);
    }
    *written = size;
    return RDCH_CAP_OK;
}

u32 vxdcal_ioctl(u32 code, const void *in, u32 in_size, void *out,
                 u32 out_size, u32 *written)
{
    static struct rdch_cap absent;
    static rdch_u8 request[CAL_IN_MAX], reply[CAL_OUT_MAX];
    static struct stored s;
    static const u32 errors[] = {
        0, CAL_ERROR_NOT_SUPPORTED, CAL_ERROR_INVALID_PARAMETER,
        CAL_ERROR_INSUFFICIENT_BUFFER, CAL_ERROR_ACCESS_DENIED
    };
    struct rdch_cal_record previous;
    struct unit *u = NULL;
    struct rdch_cap *cap = &absent;
    enum rdch_cap_result result;
    unsigned used = 0, capacity;
    int had_record = 0, applying = 0;
    rdch_u32 id = 0;
    u32 f;

    *written = 0;
    absent.host = &cal_host;
    if (!vxdcal_is_code(code)) return CAL_ERROR_NOT_SUPPORTED;
    if (!in || in_size > CAL_IN_MAX) return CAL_ERROR_INVALID_PARAMETER;
    if (!out) return CAL_ERROR_INSUFFICIENT_BUFFER;
    f = irq_save();
    if (ioctl_busy) {
        irq_restore(f);
        return CAL_ERROR_BUSY;
    }
    ioctl_busy = 1;
    irq_restore(f);
    memcpy(request, in, in_size);
    capacity = out_size > CAL_OUT_MAX ? CAL_OUT_MAX : (unsigned)out_size;
    if (in_size >= 24) id = rdch_get32(request + 4);
    if (id && id <= VXDCAL_UNITS && units[id - 1].live) u = &units[id - 1];

    /* The store is read before the lock: Apply and re-Apply confirm the
     * canonical value the client wrote. */
    if (u) {
        u->readback_valid = 0;
        if (u->binding[0] && (code == RDCHCTL_CAL_APPLY ||
            (code == RDCHCTL_CAL_SAVE && in_size == CAL_IN_MAX &&
             (rdch_get16(request + 14) == RDCH_CAP_REAPPLY ||
              rdch_get16(request + 14) == RDCH_CAP_RESET)))) {
            read_store(u->binding, &s);
            if (s.canonical.value == RDCH_LOAD_VALID &&
                rdch_cal_encode(u->readback, RDCH_CAL_BYTES, s.canonical.record))
                u->readback_valid = 1;
        }
    }

    f = irq_save();
    if (u && u->live) {
        u32 generation = hid_status_generation(id - 1);
        /* A restarted device keeps its fit but no lease and no token. */
        if (generation != u->cap.route.generation) {
            rdch_cap_cleanup(&u->cap, NULL);
            mon_stream_forget(&u->check);
            u->cap.route.generation = generation;
        }
        check_tick(u, plat_ms());
        cap = &u->cap;
    } else u = NULL;
    if (code == RDCHCTL_CAL_STREAM) {
        result = stream_call(u, request, in_size, reply, capacity, &used);
    } else {
        if (code == RDCHCTL_CAL_APPLY) {
            previous = cap->installed;
            had_record = cap->has_record;
            applying = 1;
        }
        result = rdch_cap_call(cap, code, NULL, request, in_size, reply, capacity, &used);
        /* A check authorizes one write. */
        if (u && code == RDCHCTL_CAL_SAVE && result == RDCH_CAP_OK &&
            rdch_get16(reply + 14) == RDCH_CAP_VERIFY && rdch_get16(reply + 20) == RDCH_CAP_OK)
            mon_stream_forget(&u->check);
        if (applying && u && result == RDCH_CAP_OK && rdch_get16(reply + 20) == RDCH_CAP_OK &&
            !u->ops->fit(u->ctx, &cap->installed)) {
            cap->installed = previous;
            cap->has_record = had_record;
            rdch_put32(reply + 16, 0);
            rdch_put16(reply + 20, RDCH_CAP_INVALID);
        }
    }
    if (u) u->readback_valid = 0;
    irq_restore(f);
    if (result == RDCH_CAP_OK) {
        memcpy(out, reply, used);
        *written = used;
    }
    f = irq_save();
    ioctl_busy = 0;
    irq_restore(f);
    return result < sizeof(errors) / sizeof(errors[0]) ? errors[result] : CAL_ERROR_INVALID_PARAMETER;
}
