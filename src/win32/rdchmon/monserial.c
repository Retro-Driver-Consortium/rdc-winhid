/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "monserial.h"
#include "sertouch.h"
#include "rdchset.h"
#include "monstream.h"
#include "rdchbind.h"
#include "rdchlive.h"
#include "twlive.h"

#define SERIAL_PERIOD 10
#define SERIAL_STAT_MS 500
#define SERIAL_IDLE_MS 250
/* After a stall of the machine the driver may hand on the bytes of the meantime
   later than the first poll. A lift needs polls this far apart that all found
   nothing, none of them after a stall. */
#define SERIAL_SETTLE_MS 30
#define SERIAL_STALL_MS 100
/* AUTO's controller is taken as gone after this many bad packets and no good one */
#define SERIAL_BAD_LIMIT 48

void mon_zero(void *bytes, unsigned n)
{
    volatile BYTE *p = bytes;
    while (n--) *p++ = 0;
}

static CRITICAL_SECTION lock;
static HANDLE worker, stopping, port;
static OVERLAPPED reading;
static struct serial_port connection;
static enum port_result last_port_result = PORT_OPEN;
static int pending, available, configured, seen, up, touching, temporary;
/* A finger was down when a capture ended and no frame has arrived since. */
static int held_over;
static struct ser_touch_sink sink;
static struct ser_touch_retry retry_port;
static DWORD last_read_error;
static int delivery_enabled;
static int releasing;
static struct tw_engine delivery;
static struct tw_config delivery_config;
static rdch_u32 delivery_revision;
static int first_flag, remote_flag, session_known;
static DWORD session_id, view;
static volatile LONG epoch, notifications, session_blocked;
static LONG armed_epoch;
static int need_notifications;
static rdch_u32 quiet_from, quiet_poll;
static int quiet;
static rdch_u32 baud, last_frame, last_byte, sequence, generation;
static unsigned protocol, index, resync;
/* AUTO: the controller whose fit is stored for this port, with that fit. */
static unsigned preferred;
static char preferred_binding[32];
static struct rdch_cal_record preferred_record;
/* SerialTouch names no controller: protocol is 0 and binding empty until the
   decoder recognizes one. swallow: the touch in progress at that moment. */
static int automatic, swallow, detecting;
static rdch_u32 detected_at;
static unsigned bad_packets;
static char binding[32], setting[128];
static rdch_u8 serial_bytes[128];
static struct mon_stream check;
static struct serial_baseline {
    char settings[128];
    rdch_u8 bytes[RDCH_SEAL_BYTES];
    int size;
} check_base, call_base;
static int call_base_valid;
static struct rdch_cap cap;
static struct rdch_st_state status;
static struct tw_live live_touch;       /* record 0047 */
static struct tw_ser decoder;
static ser_cancel_fn cancel_io;

static int equal(const void *a, const void *b, unsigned n)
{
    const BYTE *x = a, *y = b;
    while (n--) if (*x++ != *y++) return 0;
    return 1;
}

static int settings(char *bytes)
{
    HKEY key;
    DWORD size = sizeof setting, type;
    LONG error;

    mon_zero(bytes, sizeof setting);
    error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, RDCH_SERIAL_ROOT, 0,
                         KEY_QUERY_VALUE | view, &key);
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return 0;
    if (error != ERROR_SUCCESS) return -1;
    error = RegQueryValueExA(key, RDC_SET_SerialTouch, NULL, &type, (BYTE *)bytes, &size);
    RegCloseKey(key);
    if (error == ERROR_FILE_NOT_FOUND) return 0;
    if (error != ERROR_SUCCESS || type != REG_SZ || !size ||
        size > sizeof setting || bytes[size - 1] || (DWORD)lstrlenA(bytes) != size - 1)
        return -1;
    return bytes[0] && lstrcmpiA(bytes, "off") != 0;
}

static int binding_spelling(HKEY root, const char *id)
{
    char name[256];
    DWORD at, size;
    LONG error;

    for (at = 0;; ++at) {
        size = sizeof name;
        error = RegEnumKeyExA(root, at, name, &size, NULL, NULL, NULL, NULL);
        if (error == ERROR_NO_MORE_ITEMS) return 0;
        if (error != ERROR_SUCCESS) return -1;
        if (!lstrcmpiA(name, id)) return lstrcmpA(name, id) ? -1 : 1;
    }
}

/* Return 0 for absence, the size of an exact value, or -1 for an
 * indeterminate read. Wrong value type or size is damage (-2).
 * Folded aliases must go through explicit repair. */
static int stored(const char *id, const char *value, rdch_u8 *record)
{
    HKEY root, key;
    DWORD size, type;
    int exact;
    LONG error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, RDCH_SERIAL_ROOT "\\Calibration",
                             0, KEY_READ | view, &root);
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return 0;
    if (error != ERROR_SUCCESS) return -1;
    exact = binding_spelling(root, id);
    if (exact == 1) {
        error = RegOpenKeyExA(root, id, 0, KEY_QUERY_VALUE | view, &key);
        if (error == ERROR_SUCCESS) {
            size = RDCH_SEAL_BYTES;
            error = RegQueryValueExA(key, value, NULL, &type, record, &size);
            RegCloseKey(key);
            if (binding_spelling(root, id) != 1) exact = -1;
            else exact = error == ERROR_FILE_NOT_FOUND ? 0 :
                         error == ERROR_MORE_DATA ? -2 :
                         error != ERROR_SUCCESS ? -1 :
                         type == REG_BINARY &&
                         (size == RDCH_CAL_BYTES || size == RDCH_SEAL_BYTES) ? (int)size : -2;
        } else {
            exact = -1;
        }
    }
    RegCloseKey(root);
    return exact;
}

static int baseline(const char *id, struct serial_baseline *value)
{
    mon_zero(value, sizeof *value);
    if (settings(value->settings) != 1) return 0;
    value->size = stored(id, "TouchCalData", value->bytes);
    return value->size >= 0;
}

static int verified(void)
{
    return protocol && cap.has_record && cap.installed.mode != 4 &&
           cap.installed.protocol == protocol &&
           cap.installed.verified == baud;
}

static void emit(void *context, const struct tw_out *out)
{
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, tw_live_sent(&live_touch), GetTickCount(), out->buttons, 0, 0, out->wheel, out->hwheel);
    ser_touch_emit(context, out, releasing);
}

static void release_output(void)
{
    struct tw_out idle;

    releasing = 1;
    tw_engine_reset(&delivery);
    /* A failed injection may leave the sink ahead of the engine's reset. */
    mon_zero(&idle, sizeof idle);
    ser_touch_emit(&sink, &idle, 1);
    releasing = 0;
    tw_engine_init(&delivery, &delivery_config, emit, NULL, &sink);
    delivery_revision = 0;
    touching = seen = up = 0;
}

static rdch_u32 clock_ms(void *unused)
{
    (void)unused;
    return GetTickCount();
}

static int authorized(void *unused, rdch_u32 op, const void *owner)
{
    (void)unused; (void)op;
    /* mon_serial_call checked the impersonated token before dispatch. */
    return owner != NULL;
}

static int allowed(void *unused, rdch_u32 op, unsigned kind, unsigned flags)
{
    (void)unused; (void)kind; (void)flags;
    return op != RDCHCTL_CAL_BEGIN || (port && !temporary && verified());
}

static int busy(void *unused)
{
    (void)unused;
    return mon_stream_running(&check);
}

static int enter(void *unused, unsigned kind)
{
    /* Down only when a contact is known down: the controller keeps sending
     * while a finger stays, so silence since the start is an untouched screen. */
    int known_up = !decoder.down && !held_over;
    (void)unused; (void)kind;
    release_output();
    return known_up;
}

static void leave(void *unused, unsigned kind)
{
    (void)unused; (void)kind;
    release_output();
    /* The decoder starts over; a finger still on the screen is not forgotten
     * before a frame says otherwise. */
    /* Where silence is the lift, no packet would ever end it. */
    held_over |= decoder.down && !tw_ser_quiet_lift(decoder.proto);
    mon_zero(&decoder, sizeof decoder);
    tw_ser_init(&decoder, protocol);
}

static enum rdch_cap_result candidate(void *unused, unsigned flags, const void *owner,
                                      rdch_u32 token, const struct rdch_cal_record *r)
{
    (void)unused;

    if (r->mode == 4 || r->protocol != protocol ||
        (r->verified && r->verified != baud) || (r->points && !r->verified))
        return RDCH_CAP_INVALID;
    if (flags == RDCH_CAP_SAVE_FIT && !verified()) return RDCH_CAP_REFUSED;
    if (flags == RDCH_CAP_VERIFY) {
        /* A check started before AUTO found a stored fit must not replace it. */
        if (verified()) return RDCH_CAP_REFUSED;
        if (check.owner != owner || check.id != token) return RDCH_CAP_STALE;
        if (check.state != RDCH_STREAM_VERIFIED && check.state != RDCH_STREAM_NO_FRAMES)
            return RDCH_CAP_REFUSED;
        if (r->points || r->verified != (check.state == RDCH_STREAM_VERIFIED ? baud : 0))
            return RDCH_CAP_INVALID;
        if (!call_base_valid || call_base.size != check_base.size ||
            !equal(call_base.bytes, check_base.bytes, (unsigned)call_base.size))
            return RDCH_CAP_STALE;
        mon_stream_forget(&check);
    }
    return RDCH_CAP_OK;
}

static enum rdch_cap_result confirm(void *unused, const void *owner,
                                    const rdch_u8 *expected, rdch_u8 *actual)
{
    (void)unused; (void)owner;

    if (!call_base_valid || !mon_serial_readback(call_base.bytes, call_base.size, expected, actual))
        return RDCH_CAP_STALE;
    return RDCH_CAP_OK;
}

static const struct rdch_cap_host host = {
    clock_ms, authorized, allowed, busy, enter, leave, candidate, confirm
};

static void tick_check(rdch_u32 now)
{
    /* The controller was recognized in time and its binding is being read. */
    if (detecting) return;
    /* A timed-out open cannot prove that an opened stream had no frames. */
    if (!temporary && mon_stream_running(&check) && now - check.started >= RDCH_STREAM_MS)
        mon_stream_cancel(&check, now);
    mon_stream_tick(&check, now);
}

static void publish(void)
{
    struct rdch_st_row row;
    tick_check(GetTickCount());
    mon_zero(&row, sizeof row);
    if (configured) {
        row.id = 1;
        row.generation = generation;
        row.kind = RDCH_ST_KIND_SCREEN;
        row.state = RDCH_ST_S_PRESENT | RDCH_ST_S_ACTIVITY_AVAILABLE;
        row.fit_required = 1;
        row.cal_valid = verified() && cap.installed.points == 4;
        row.caps = RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE;
        if (!automatic || protocol) row.caps |= RDCH_ST_CAP_RESET;
        if (port && !temporary && (automatic || verified()) && !row.cal_valid)
            row.caps |= RDCH_ST_CAP_CAPTURE_READY;
        if (port && !temporary && row.cal_valid && delivery_enabled) {
            row.state |= RDCH_ST_S_ENABLED;
            if (touching && !cap.lease.value) row.state |= RDCH_ST_S_TOUCHING;
        }
        if (!verified()) row.reason |= RDCH_ST_R_SERIAL_STREAM_UNVERIFIED;
        if (cap.lease.value || mon_stream_running(&check)) {
            row.state |= RDCH_ST_S_CALIBRATING;
            row.reason |= RDCH_ST_R_CAPTURE;
        }
        if (!delivery_enabled) row.reason |= RDCH_ST_R_MANUAL_OFF;
        if (retry_port.reason || last_port_result == PORT_FAILED) {
            row.state |= RDCH_ST_S_FAULT_OR_REFUSED;
            row.reason |= RDCH_ST_R_DEVICE_FAULT;
        }
    }
    rdch_st_update(&status, &row, configured ? 1 : 0);
}

/* The watchdog owns the COM handle and mutex. Pipe calls never wait for COM
 * I/O, and no pipe transaction or window message is needed to expire a lease. */
/* Only the watchdog retains an I/O handle. Withdraw it from the shared
 * view before draining an outstanding read or restoring line settings. */
static void close_port(void)
{
    HANDLE handle = port;

    release_output();
    port = NULL;
    /* What was on the screen is not known across a reopen. */
    held_over = 0;
    mon_zero(&decoder, sizeof decoder);
    temporary = 0;
    resync = 0;
    if (!handle) return;
    LeaveCriticalSection(&lock);
    ser_touch_cancel(handle, &reading, &pending, cancel_io);
    ser_touch_close(&connection);
    mon_zero(serial_bytes, sizeof serial_bytes);
    EnterCriticalSection(&lock);
}

static enum port_result open_port(struct serial_port *p, unsigned number, rdch_u32 rate)
{
    return ser_touch_open(p, number, rate, mon_mutex_claim);
}

static int current_session(LONG expected)
{
    return expected == epoch && !session_blocked && mon_pipe_console() == session_id;
}

typedef enum port_result (*port_open_fn)(struct serial_port *, unsigned, rdch_u32);

static void try_open(int test, LONG expected, port_open_fn open)
{
    struct serial_port candidate_port;
    rdch_u32 observed_generation = generation, token = check.id, rate = baud;
    unsigned number = index;
    enum port_result result;
    rdch_u32 now;

    mon_zero(&candidate_port, sizeof candidate_port);
    LeaveCriticalSection(&lock);
    result = open(&candidate_port, number, rate);
    EnterCriticalSection(&lock);
    now = GetTickCount();
    if (current_session(expected) && generation == observed_generation && configured &&
        (test ? (check.id == token && mon_stream_running(&check)) : (automatic || verified()))) {
        last_port_result = result;
        if (result == PORT_OPEN) {
            tick_check(now);
            if (!test || mon_stream_running(&check)) {
                connection = candidate_port;
                port = connection.handle;
                tw_ser_init(&decoder, protocol);
                temporary = test;
                /* A stream check counts its three packets itself. */
                if (!test) tw_ser_prefer(&decoder, preferred);
                return;
            }
        } else if (test) {
            if (result == PORT_BUSY) mon_stream_port_busy(&check, now);
            else mon_stream_cancel(&check, now);
        } else {
            ser_touch_failed(&retry_port, now, number, candidate_port.error);
        }
    }
    if (result == PORT_OPEN) {
        LeaveCriticalSection(&lock);
        ser_touch_close(&candidate_port);
        EnterCriticalSection(&lock);
    }
}

static void frame(const struct tw_frame *f, rdch_u32 now)
{
    unsigned down = f->n != 0;

    if (temporary) return;
    seen = 1;
    held_over = 0;
    if (!down) up = 1;
    rdch_cap_sample(&cap, down ? f->c[0].x : 0, down ? f->c[0].y : 0,
                    down ? RDCH_CAP_DOWN | RDCH_CAP_IN_RANGE : 0);
    if (!delivery_enabled || !up || cap.lease.value || !verified() || cap.installed.points != 4) return;
    if (delivery_revision != cap.installed.revision) {
        if (!tw_cal_set_fit(&delivery, &cap.installed)) return;
        delivery_revision = cap.installed.revision;
    }
    touching = down;
    if (RDCH_LIVE_ON(&rdch_live)) {
        tw_live_tool(&live_touch, f->app, f->n);
        tw_live_frame(&live_touch, f, GetTickCount());
    }
    tw_engine_frame(&delivery, f, now);
}

static void discontinuity(rdch_u32 now)
{
    held_over |= decoder.down;
    tw_ser_init(&decoder, protocol);
    mon_zero(decoder.buf, sizeof decoder.buf);
    decoder.x = decoder.y = 0;
    if (temporary) {
        mon_stream_frame(&check, -1, now);
    } else {
        resync = 3;
        release_output();
        rdch_cap_sample(&cap, 0, 0, RDCH_CAP_DISCONTINUITY);
    }
}

static void bind_detected(LONG);
static void unbind_detected(void);
static void start_route(const struct rdch_cal_record *record);

static int read_port(rdch_u32 now, LONG expected)
{
    struct tw_frame f;
    DWORD n = 0, i, errors = 0;
    HANDLE handle = port;
    rdch_u32 observed_generation = generation;
    int decoded, ok, detected = 0, lost = 0;
    DWORD error;
    /* The silence of some controllers is their lift (tw_ser_quiet_lift): it counts once
       nothing is left to read. For the others it is a lost untouch packet, a discontinuity. */
    int lifts = !temporary && tw_ser_quiet_lift(decoder.proto);
    /* AUTO keeps its last bytes until it decides: a gap between taps is not a fault */
    int purge = !lifts && ((decoder.proto != TW_SER_AUTO && decoder.n &&
                            now - last_byte >= SERIAL_IDLE_MS) ||
                           (!temporary && decoder.down && now - last_frame >= SERIAL_IDLE_MS));
    /* The poll that would lift only looks. An outstanding read shows no silence: it may
       complete with the drag's next report at any moment. */
    int settle = lifts && (decoder.down || decoder.n) && quiet &&
                 now - quiet_poll < SERIAL_STALL_MS &&
                 now - quiet_from >= SERIAL_SETTLE_MS && armed_epoch == epoch;
    int look = settle;
    DWORD looked = GetTickCount();

    LeaveCriticalSection(&lock);
    ok = ser_touch_read(handle, &reading, &pending, serial_bytes, sizeof serial_bytes,
                        purge, look ? &settle : NULL, &n, &errors, cancel_io);
    error = ok ? ERROR_SUCCESS : GetLastError();
    EnterCriticalSection(&lock);
    if (!current_session(expected) || generation != observed_generation ||
        (temporary && !mon_stream_running(&check))) return 1;
    /* A check that started during this read takes the port over: what was
       received before its Start is not its frames. */
    if (automatic && !temporary && mon_stream_running(&check)) return 1;
    if (errors || purge) discontinuity(now);
    if (!ok) {
        last_read_error = error;
        return 0;
    }
    /* A stall inside this poll makes what it saw old. */
    if (settle && GetTickCount() - looked + (now - quiet_poll) >= SERIAL_STALL_MS) settle = 0;
    if (!lifts || (n && !pending) || (look && !settle) || now - last_byte < SERIAL_IDLE_MS) {
        quiet = 0;
    } else {
        if (!quiet || now - quiet_poll >= SERIAL_STALL_MS) quiet_from = now;
        quiet = 1;
        quiet_poll = now;
    }
    if (settle && armed_epoch == epoch) {
        int partial = decoder.n != 0;

        if (tw_ser_idle(&decoder, &f)) {
            last_frame = now;
            if (!resync || --resync == 0) frame(&f, now);
        }
        decoder.x = decoder.y = 0;
        mon_zero(&f, sizeof f);
        if (partial) discontinuity(now);
    }
    if (swallow && !temporary && !pending && !n && now - last_byte >= SERIAL_IDLE_MS) {
        swallow = 0;
        up = 1;
    }
    if (pending) return 1;
    if (!temporary && !errors && !purge) mon_zero(&retry_port, sizeof retry_port);
    for (i = 0; i < n && armed_epoch == epoch; ++i) {
        decoded = mon_serial_byte(&decoder, serial_bytes[i], &f);
        if (automatic && !protocol && decoder.proto != TW_SER_AUTO) {
            protocol = decoder.proto;
            if (!temporary && protocol == preferred) {
                /* Its fit is at hand: this packet goes through it. */
                lstrcpyA(binding, preferred_binding);
                start_route(&preferred_record);
                up = 1;
                /* Once: a later calibration makes the cached fit old. */
                preferred = 0;
            } else {
                preferred = 0;
                detected = 1;
                detected_at = GetTickCount();
            }
        }
        if (automatic && binding[0] && !temporary) {
            if (decoded > 0) bad_packets = 0;
            else if (decoded < 0 && ++bad_packets >= SERIAL_BAD_LIMIT &&
                     !cap.lease.value && !cap.write.value) {
                lost = 1;
                break;
            }
        }
        if (temporary && decoded && binding[0])
            mon_stream_frame(&check, decoded, GetTickCount());
        if (!temporary && decoded < 0) discontinuity(now);
        if (decoded == 2) {
            last_frame = now;
            if (!resync || --resync == 0) frame(&f, now);
        }
        if (!decoder.n) mon_zero(decoder.buf, sizeof decoder.buf);
        decoder.x = decoder.y = 0;
        if (temporary && !mon_stream_running(&check)) break;
    }
    if (n) last_byte = now;
    mon_zero(serial_bytes, sizeof serial_bytes);
    mon_zero(&f, sizeof f);
    if (detected) bind_detected(expected);
    else if (lost) unbind_detected();
    return 1;
}

static void read_current(rdch_u32 now, LONG expected)
{
    if (!port || read_port(now, expected)) return;
    mon_stream_cancel(&check, now);
    rdch_cap_cleanup(&cap, cap.lease.owner);
    rdch_cap_cleanup(&cap, cap.write.owner);
    close_port();
    last_port_result = PORT_FAILED;
    ser_touch_failed(&retry_port, now, index, last_read_error);
}

static void clear_route(void)
{
    rdch_cap_stop(&cap);
    mon_stream_forget(&check);
    mon_zero(&check_base, sizeof check_base);
    last_port_result = PORT_OPEN;
    mon_zero(&retry_port, sizeof retry_port);
    configured = 0;
    automatic = swallow = 0;
    preferred = 0;
    bad_packets = 0;
    delivery_revision = 0;
    setting[0] = 0;
    close_port();
}

static void start_route(const struct rdch_cal_record *record)
{
    struct rdch_cap_route route;

    mon_zero(&route, sizeof route);
    route.id = 1;
    route.generation = generation;
    route.kinds = 1U << RDCH_ST_KIND_SCREEN;
    route.bind_owner = 1;
    route.bounds[1] = route.bounds[3] = 65535;
    route.store = 5;
    route.binding = binding;
    route.binding_len = (rdch_u16)lstrlenA(binding);
    rdch_cap_start(&cap, &route, record);
}

/* canonical and size are what stored() gave for TouchCalData */
static int load_fit(const char *id, unsigned controller, rdch_u32 rate,
                    const rdch_u8 *canonical, int size,
                    struct rdch_cal_record *record)
{
    rdch_u8 sealed[RDCH_SEAL_BYTES];
    int have;

    have = mon_serial_start_record(record, canonical, size, 0, controller, rate);
    /* An unreadable key or spelling conflict cannot qualify an older fit. */
    if (!have && size != -1) {
        size = stored(id, "TouchCalBackup", sealed);
        have = mon_serial_start_record(record, sealed, size, 1, controller, rate);
    }
    mon_zero(sealed, sizeof sealed);
    return have;
}

/* AUTO recognized the controller: the route keeps its id and generation and
 * takes that controller's binding and stored fit. */
static void bind_detected(LONG expected)
{
    struct rdch_cal_record record;
    struct serial_baseline base;
    char id[sizeof binding];
    rdch_u32 observed_generation = generation, rate = baud;
    unsigned found = protocol;
    int have, based, saw, down, current;
    char now_setting[sizeof setting];

    if (!rdch_bind_serial(id, sizeof id, index, (enum rdch_bind_protocol)(found - 1))) {
        protocol = 0;
        tw_ser_init(&decoder, protocol);
        return;
    }
    detecting = 1;
    LeaveCriticalSection(&lock);
    /* One reading is both the fit published and the check's baseline: a fit
       written after it makes the check's record stale. */
    based = baseline(id, &base);
    have = load_fit(id, found, rate, base.bytes, base.size, &record);
    /* A setting that changed or could not be read, now or for the baseline,
       leaves the binding to another detection or the next reload. */
    current = settings(now_setting) == 1 && (based || base.size);
    EnterCriticalSection(&lock);
    detecting = 0;
    if (!current || !equal(now_setting, setting, sizeof setting)) {
        protocol = 0;
        tw_ser_init(&decoder, protocol);
    } else if (current_session(expected) && generation == observed_generation && configured) {
        lstrcpyA(binding, id);
        start_route(have ? &record : NULL);
        bad_packets = resync = 0;
        saw = seen;
        down = decoder.down;
        release_output();
        /* the fit is used from the next touch on */
        seen = saw;
        up = saw && !down;
        swallow = !up;
        /* the silence that ends the touch in progress counts from here: the
           read that decided may have stalled */
        last_byte = GetTickCount();
        if (temporary) {
            if (based) check_base = base;
            mon_stream_detected(&check, detected_at);
            /* the result is kept from when the client can see it */
            check.ended = GetTickCount();
        }
    }
    mon_zero(&record, sizeof record);
    mon_zero(&base, sizeof base);
}

/* Only garbage for a long stretch: the controller was changed or is gone. */
static void unbind_detected(void)
{
    release_output();
    protocol = 0;
    mon_zero(binding, sizeof binding);
    mon_zero(&check_base, sizeof check_base);
    mon_zero(&decoder, sizeof decoder);
    tw_ser_init(&decoder, protocol);
    bad_packets = resync = 0;
    swallow = 0;
    if (++generation == 0) ++generation;
    start_route(NULL);
}

struct remember_port {
    unsigned index;
    rdch_u32 baud;
    char binding[32];
    struct rdch_cal_record record;
};

static int remember_fit(void *context, int proto)
{
    struct remember_port *port_ = context;
    struct rdch_cal_record record;
    char id[sizeof port_->binding];
    rdch_u8 sealed[RDCH_SEAL_BYTES];
    int size, have;

    if (!rdch_bind_serial(id, sizeof id, port_->index, (enum rdch_bind_protocol)(proto - 1)))
        return 0;
    size = stored(id, "TouchCalData", sealed);
    have = load_fit(id, proto, port_->baud, sealed, size, &record) && record.points == 4;
    if (have) {
        lstrcpyA(port_->binding, id);
        port_->record = record;
    }
    mon_zero(sealed, sizeof sealed);
    mon_zero(&record, sizeof record);
    return have;
}

static void reload(LONG expected)
{
    char bytes[sizeof setting], next_binding[sizeof binding];
    unsigned next_index, next_protocol;
    rdch_u32 next_baud, observed_generation = generation;
    unsigned next_preferred = 0;
    struct remember_port remembered;
    struct rdch_cal_record record;
    int have_record, enabled, next_delivery;
    struct tw_config next_config;

    LeaveCriticalSection(&lock);
    next_delivery = ser_touch_config(view, &next_config);
    enabled = settings(bytes) == 1 &&
              rdch_serial_parse(bytes, &next_index, &next_protocol, &next_baud);
    mon_zero(next_binding, sizeof next_binding);
    if (enabled && next_protocol)
        enabled = rdch_bind_serial(next_binding, sizeof next_binding, next_index,
                                   (enum rdch_bind_protocol)(next_protocol - 1));
    EnterCriticalSection(&lock);
    if (!current_session(expected) || generation != observed_generation) return;
    if (!enabled) {
        if (configured) clear_route();
        return;
    }
    if (next_delivery != delivery_enabled ||
        !equal(&next_config, &delivery_config, sizeof next_config)) {
        delivery_config = next_config;
        delivery_enabled = next_delivery;
        release_output();
    }
    if (configured && equal(bytes, setting, sizeof setting)) return;
    clear_route();
    LeaveCriticalSection(&lock);
    mon_zero(&record, sizeof record);
    have_record = 0;
    if (!next_protocol) {
        mon_zero(&remembered, sizeof remembered);
        remembered.index = next_index;
        remembered.baud = next_baud;
        next_preferred = (unsigned)tw_ser_remembered(remember_fit, &remembered);
    }
    if (next_protocol) {
        rdch_u8 sealed[RDCH_SEAL_BYTES];
        int size = stored(next_binding, "TouchCalData", sealed);
        have_record = load_fit(next_binding, next_protocol, next_baud, sealed, size, &record);
        mon_zero(sealed, sizeof sealed);
    }
    EnterCriticalSection(&lock);
    if (!current_session(expected) || generation != observed_generation) {
        mon_zero(&record, sizeof record);
        return;
    }
    index = next_index;
    preferred = next_preferred;
    if (preferred) {
        lstrcpyA(preferred_binding, remembered.binding);
        preferred_record = remembered.record;
    }
    protocol = next_protocol;
    automatic = !next_protocol;
    baud = next_baud;
    CopyMemory(setting, bytes, sizeof setting);
    lstrcpyA(binding, next_binding);
    if (++generation == 0) ++generation;
    start_route(have_record ? &record : NULL);
    mon_zero(&record, sizeof record);
    configured = 1;
}

static unsigned stream_call(const void *owner, const rdch_u8 *in, unsigned n,
                             rdch_u8 *out, unsigned max, unsigned *written)
{
    unsigned command, size, result = RDCH_CAP_OK;
    rdch_u32 token, now;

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
    now = GetTickCount();
    tick_check(now);
    rdch_cap_tick(&cap);
    if (!configured || rdch_get32(in + 4) != 1 || rdch_get32(in + 8) != generation) {
        result = RDCH_CAP_STALE;
    } else if (command == 1) {
        if (cap.lease.value || cap.write.value || (check.id && check.owner != owner) ||
            mon_stream_running(&check) || temporary)
            result = RDCH_CAP_BUSY;
        else if (verified() || sequence == (rdch_u32)0xffffffffUL)
            result = RDCH_CAP_REFUSED;
        else if (rdch_get32(in + 24) != cap.installed.revision || !call_base_valid)
            result = RDCH_CAP_STALE;
        else {
            check_base = call_base;
            token = ++sequence;
            mon_stream_start(&check, owner, token, now);
        }
    } else if (check.id != token || check.owner != owner) {
        result = RDCH_CAP_STALE;
    } else if (command == 3) {
        mon_stream_cancel(&check, now);
    }
    if (result) size = 24;
    CopyMemory(out, in, 24);
    rdch_put16(out + 2, (rdch_u16)(size - 24));
    rdch_put32(out + 16, result ? 0 : token);
    rdch_put16(out + 20, (rdch_u16)result);
    if (size == 32) {
        rdch_put32(out + 24, command == 1 ? RDCH_STREAM_MS : check.state);
        rdch_put32(out + 28, 0);
    }
    *written = size;
    return RDCH_CAP_OK;
}

/* Under lock. The rule of Status says who may ask; a caller without the right
 * starts no collection. */
static unsigned live_call(int allowed_now, rdch_u32 request_epoch, rdch_u8 *out, unsigned capacity)
{
    struct rdch_live_row row;
    const struct rdch_st_row *st = &status.rows[0];
    rdch_u32 now = GetTickCount();

    if (capacity < RDCH_LV_HEADER_SIZE) return 0;
    if (!allowed_now) return (unsigned)rdch_live_withheld(out, capacity);
    rdch_live_ask(&rdch_live, now, request_epoch);
    publish();
    if (!configured) return (unsigned)rdch_live_answer(&row, 0, &rdch_live, now, out, capacity);
    rdch_live_row(&row, st->id, st->generation, st->kind, (st->state & RDCH_ST_S_ENABLED) != 0);
    if (st->state & RDCH_ST_S_CALIBRATING) {
        row.flags |= RDCH_LV_S_BUSY;
    } else {
        row.max_contacts = 1;
        tw_live_row(&row, &live_touch, now, (st->state & RDCH_ST_S_TOUCHING) != 0, &delivery, NULL);
    }
    return (unsigned)rdch_live_answer(&row, 1, &rdch_live, now, out, capacity);
}

LONG mon_serial_epoch(void)
{
    return epoch;
}

unsigned mon_serial_call(const struct rdch_pipe_request *r, const void *owner,
                         LONG request_epoch, int activity, int write,
                         const rdch_u8 *in, rdch_u8 *out,
                         unsigned *written)
{
    unsigned result = RDCH_CAP_OK;
    rdch_u32 observed_generation = 0;
    struct serial_baseline observed;
    char id[sizeof binding];
    int observed_ok = 0;

    if (write && (r->operation == RDCHCTL_CAL_APPLY ||
        ((r->operation == RDCHCTL_CAL_SAVE || r->operation == RDCHCTL_CAL_STREAM) &&
         r->length >= 24 && rdch_get16(in + 14) ==
             (r->operation == RDCHCTL_CAL_STREAM ? 1 : RDCH_CAP_VERIFY)))) {
        EnterCriticalSection(&lock);
        if (available && configured) {
            observed_generation = generation;
            CopyMemory(id, binding, sizeof id);
        }
        LeaveCriticalSection(&lock);
        /* A stalled registry read by a client cannot hold the watchdog lock. */
        if (observed_generation) observed_ok = baseline(id, &observed);
    }

    EnterCriticalSection(&lock);
    /* AUTO may have bound the route while the client's reading was made */
    call_base_valid = observed_ok && generation == observed_generation &&
                      !lstrcmpA(id, binding) &&
                      equal(observed.settings, setting, sizeof setting);
    if (call_base_valid) call_base = observed;
    if (!available) {
        result = RDCH_CAP_UNSUPPORTED;
    } else if (r->operation == RDCHCTL_GET_VERSION) {
        if (r->length) result = RDCH_CAP_MALFORMED;
        else if (r->capacity < 8) result = RDCH_CAP_SHORT;
        else {
            rdch_put32(out, 1);
            rdch_put32(out + 4, RDCHCAP_VALID | RDCHCAP_STATUS | RDCHCAP_CALIB |
                       RDCHCAP_STREAM_CHECK | RDCHCAP_LIVE);
            *written = 8;
        }
    } else if (r->operation == RDCHCTL_STATUS) {
        if (r->length) result = RDCH_CAP_MALFORMED;
        else {
            publish();
            *written = (unsigned)rdch_st_answer(&status, activity && request_epoch == epoch && armed_epoch == epoch &&
                                               !session_blocked &&
                                               (!need_notifications || notifications) &&
                                               mon_pipe_console() == session_id,
                                               out, r->capacity);
            if (!*written) result = RDCH_CAP_SHORT;
        }
    } else if (r->operation == RDCHCTL_LIVE) {
        if (r->length) result = RDCH_CAP_MALFORMED;
        else {
            *written = live_call(activity && request_epoch == epoch && armed_epoch == epoch && !session_blocked &&
                                 (!need_notifications || notifications) && mon_pipe_console() == session_id,
                                 (rdch_u32)epoch, out, r->capacity);
            if (!*written) result = RDCH_CAP_SHORT;
        }
    } else if (!write || request_epoch != epoch || armed_epoch != epoch || session_blocked ||
               (need_notifications && !notifications) || mon_pipe_console() != session_id) {
        result = RDCH_CAP_UNAUTHORIZED;
    } else if (r->operation == RDCHCTL_CAL_STREAM) {
        result = stream_call(owner, in, r->length, out, r->capacity, written);
    } else {
        tick_check(GetTickCount());
        result = rdch_cap_call(&cap, r->operation, owner, in, r->length,
                               out, r->capacity, written);
    }
    call_base_valid = 0;
    mon_zero(&call_base, sizeof call_base);
    LeaveCriticalSection(&lock);
    mon_zero(&observed, sizeof observed);
    return result;
}

void mon_serial_disconnect(const void *owner)
{
    EnterCriticalSection(&lock);
    rdch_cap_cleanup(&cap, owner);
    if (check.owner == owner) {
        mon_stream_forget(&check);
        mon_zero(&check_base, sizeof check_base);
    }
    LeaveCriticalSection(&lock);
}

/* AUTO already listens on the port: a stream check gets it opened anew, so
   that nothing received before the Start counts */
static void take_over_for_check(void)
{
    if (port && !temporary && mon_stream_running(&check)) close_port();
}

static DWORD WINAPI watchdog(void *unused)
{
    int listening = 0, failed = 0, active, retry;
    HANDLE guard = NULL;
    LONG prior = epoch;
    rdch_u32 now, scanned = GetTickCount() - SERIAL_STAT_MS, tried = scanned;
    (void)unused;

    while (WaitForSingleObject(stopping, SERIAL_PERIOD) == WAIT_TIMEOUT) {
        active = session_known && !session_blocked && mon_pipe_console() == session_id;
        if (!active || prior != epoch) {
            prior = epoch;
            EnterCriticalSection(&lock);
            available = 0;
            clear_route();
            LeaveCriticalSection(&lock);
            if (listening) mon_pipe_stop();
            if (guard) {
                ReleaseMutex(guard);
                CloseHandle(guard);
                guard = NULL;
            }
            listening = failed = 0;
            if (!active) continue;
        }
        if (!listening && !failed && GetTickCount() - tried >= SERIAL_STAT_MS) {
            tried = GetTickCount();
            /* Wait out the outgoing session before attempting exclusive
               creation. A failed initial pipe creation remains latched. */
            guard = mon_pipe_guard();
            if (!guard) continue;
            listening = mon_pipe_start(first_flag, remote_flag);
            failed = !listening;
            if (failed) {
                ReleaseMutex(guard);
                CloseHandle(guard);
                guard = NULL;
            }
            scanned = GetTickCount() - SERIAL_STAT_MS;
        }
        if (!listening) continue;
        if (!mon_pipe_serving()) {
            EnterCriticalSection(&lock);
            available = 0;
            clear_route();
            LeaveCriticalSection(&lock);
            mon_pipe_stop();
            ReleaseMutex(guard);
            CloseHandle(guard);
            guard = NULL;
            listening = 0;
            failed = 1;
            continue;
        }
        EnterCriticalSection(&lock);
        available = 1;
        armed_epoch = prior;
        if (need_notifications && !notifications) {
            clear_route();
            LeaveCriticalSection(&lock);
            continue;
        }
        now = GetTickCount();
        retry = now - scanned >= SERIAL_STAT_MS;
        rdch_cap_tick(&cap);
        tick_check(now);
        if (retry) {
            scanned = now;
            reload(prior);
        }
        if (temporary && !mon_stream_running(&check)) close_port();
        take_over_for_check();
        if (current_session(prior) && configured && !port) {
            if (mon_stream_running(&check)) try_open(1, prior, open_port);
            else if ((automatic || verified()) && ser_touch_due(&retry_port, now))
                try_open(0, prior, open_port);
        }
        now = GetTickCount();
        tick_check(now);
        if (!check.id) mon_zero(&check_base, sizeof check_base);
        if (temporary && !mon_stream_running(&check)) close_port();
        if (prior != epoch || session_blocked || mon_pipe_console() != session_id) {
            available = 0;
            clear_route();
            LeaveCriticalSection(&lock);
            continue;
        }
        read_current(now, prior);
        if (temporary && !mon_stream_running(&check)) close_port();
        if (port && !temporary && !automatic && !verified()) close_port();
        if (port && !temporary && !cap.lease.value && prior == epoch &&
            mon_pipe_console() == session_id) tw_engine_tick(&delivery, now);
        LeaveCriticalSection(&lock);
    }
    EnterCriticalSection(&lock);
    available = 0;
    clear_route();
    LeaveCriticalSection(&lock);
    if (listening) mon_pipe_stop();
    if (guard) {
        ReleaseMutex(guard);
        CloseHandle(guard);
    }
    return 0;
}

void mon_serial_start(HANDLE stop, const OSVERSIONINFOA *version)
{
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    typedef BOOL (WINAPI *wow_fn)(HANDLE, PBOOL);
    wow_fn wow;
    BOOL emulated;
    HANDLE token;
    DWORD size;
    const char *sp = version->szCSDVersion;
    unsigned service = 0;

    if (version->dwPlatformId != VER_PLATFORM_WIN32_NT || version->dwMajorVersion < 5) return;
    while (*sp && (*sp < '0' || *sp > '9')) ++sp;
    while (*sp >= '0' && *sp <= '9') service = service * 10 + (unsigned)(*sp++ - '0');
    first_flag = version->dwMajorVersion > 5 || version->dwMinorVersion > 0 || service >= 2;
    remote_flag = version->dwMajorVersion >= 6;
    need_notifications = remote_flag && (version->dwMajorVersion > 6 || version->dwMinorVersion >= 1);
    cancel_io = (ser_cancel_fn)GetProcAddress(kernel, "CancelIo");
    wow = (wow_fn)GetProcAddress(kernel, "IsWow64Process");
    if (wow && wow(GetCurrentProcess(), &emulated) && emulated) view = 0x100;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        session_known = GetTokenInformation(token, (TOKEN_INFORMATION_CLASS)12,
                                            &session_id, sizeof session_id, &size);
        CloseHandle(token);
    }
    if (!session_known || !cancel_io ||
        !ser_touch_sink_init(&sink, version->dwMajorVersion >= 6)) return;
    reading.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!reading.hEvent) return;
    InitializeCriticalSection(&lock);
    stopping = stop;
    generation = GetTickCount();
    tw_config_default(&delivery_config);
    tw_engine_init(&delivery, &delivery_config, emit, NULL, &sink);
    rdch_st_init(&status, RDCH_ST_F_STATUS | RDCH_ST_F_CAPTURE_ABI);
    rdch_cap_init(&cap, &host, NULL, &sequence);
    worker = CreateThread(NULL, 0, watchdog, NULL, 0, &size);
    if (!worker) {
        CloseHandle(reading.hEvent);
        DeleteCriticalSection(&lock);
    }
}

void mon_serial_stop(void)
{
    if (!worker) return;
    WaitForSingleObject(worker, INFINITE);
    CloseHandle(worker);
    CloseHandle(reading.hEvent);
    DeleteCriticalSection(&lock);
    worker = NULL;
}

void mon_serial_session_change(unsigned event)
{
    if (event == 1 || event == 8) InterlockedExchange(&session_blocked, 0);
    else if (event == 2 || event == 6 || event == 7) InterlockedExchange(&session_blocked, 1);
    else return;
    InterlockedIncrement(&epoch);
}

void mon_serial_notifications(void)
{
    InterlockedExchange(&notifications, 1);
    InterlockedIncrement(&epoch);
}

unsigned mon_serial_live(rdch_u8 *out, unsigned capacity)
{
    unsigned written;

    if (!worker) return 0;
    EnterCriticalSection(&lock);
    written = live_call(available && armed_epoch == epoch && !session_blocked &&
                        (!need_notifications || notifications) && mon_pipe_console() == session_id,
                        (rdch_u32)epoch, out, capacity);
    LeaveCriticalSection(&lock);
    return written;
}

int mon_serial_view(rdch_u8 *row, int *unavailable)
{
    rdch_u8 bytes[RDCH_ST_HEADER_SIZE + RDCH_ST_ENTRY_SIZE];
    int seen_row = 0, activity;
    unsigned selected, decoder_id;
    rdch_u32 rate;
    char bytes_setting[sizeof setting];

    *unavailable = 0;
    if (!worker || mon_pipe_console() != session_id) {
        int policy = settings(bytes_setting);
        if (policy < 0) *unavailable = 1;
        else if (policy > 0) {
            *unavailable = worker &&
                rdch_serial_parse(bytes_setting, &selected, &decoder_id, &rate) ? 2 : 1;
        }
        return 0;
    }
    EnterCriticalSection(&lock);
    activity = available && armed_epoch == epoch && !session_blocked &&
               (!need_notifications || notifications) && mon_pipe_console() == session_id;
    publish();
    if (rdch_st_answer(&status, activity, bytes, sizeof bytes) == sizeof bytes) {
        CopyMemory(row, bytes + RDCH_ST_HEADER_SIZE, RDCH_ST_ENTRY_SIZE);
        seen_row = 1;
    }
    LeaveCriticalSection(&lock);
    *unavailable = seen_row ? !activity : settings(bytes_setting) != 0;
    return seen_row;
}
