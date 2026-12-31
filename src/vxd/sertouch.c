/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "core.h"
#include "sertouch.h"
#include "hidlog.h"
#include "vxddiag.h"
#include "../core/touch/host/touchhost.h"
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
/* RDCHID.VXD owns capture and the fit (record 0013). */
#define SER_CAL 1
#include "vxdcal.h"
#ifdef HID_LIVE
#include "vxdlive.h"
#include "calib.h"
#include "../core/touch/core/twlive.h"
#endif
#include "rdchbind.h"
#endif

/* Windows 98 DDK VCOMM.H (_DCB, _QSB) and VXDWRAPS.H (_VCOMM_*).
 * Ring-0 DCB fields and flags differ from those used by Win32. */
struct ser_dcb {
    u32 size, baud, flags, xon_limit, xoff_limit;
    unsigned short reserved;
    u8 bits, parity, stop, xon, xoff, error, eof, event1, event2, reserved_byte;
    u32 rls_timeout, cts_timeout, dsr_timeout, tx_delay;
};

/* The 95 and 98 VCOMM.H _COMSTAT fields are three DWORDs. */
struct ser_comstat {
    u32 flags, in_queue, out_queue;
};

typedef void (__cdecl *ser_notify_fn)(u32, u32, u32, u32);

extern u32 __cdecl vcomm_open(char *name, u32 vm);
extern int __cdecl vcomm_state(u32 port, struct ser_dcb *dcb, u32 mask);
extern int __cdecl vcomm_setup(u32 port, u8 *rx, u32 nrx, u8 *tx, u32 ntx, void *qsb);
extern int __cdecl vcomm_close(u32 port);
extern int __cdecl vcomm_escape(u32 port, u32 fn, u32 in, u32 *out);
extern int __cdecl vcomm_rx_mask(u32 port, u32 mask, u32 *events);
extern int __cdecl vcomm_ack(u32 port, u32 mask, u32 *events);
extern int __cdecl vcomm_read(u32 port, u8 *buf, u32 size, u32 *done);
extern int __cdecl vcomm_clear_error(u32 port, struct ser_comstat *stat, u32 *error);
extern int __cdecl vcomm_notify(u32 port, ser_notify_fn fn, u32 ref);
extern u32 __cdecl vcomm_error(u32 port);

#define SER_DCB_BINARY 0x00000001UL
#define SER_DCB_DTR_RTS 0x00140000UL
#define SER_DCB_FIELDS 0x0000e073UL /* baud, flags, line control and signal timeouts */
#define SER_RXCHAR 1U
#define SER_IE_NOPEN    ((u32)-3)   /* DDK VCOMM.H */
#define SER_IE_HARDWARE ((u32)-10)
#define SER_LINE_ERRORS 0x1fU /* VCOMM.H CE_RXOVER through CE_BREAK */
/* A run of bad packets this long undoes auto's detection. */
#define SER_UNDETECT_BAD 48U
#define SER_RETRY_MS 2000U
#define SER_RETRY_LIMIT_MS 60000U
#define SER_READ_FAILURES 3U
#define SER_SET_RTS 3U
#define SER_SET_DTR 5U
#define SER_IDLE_MS 250U /* TOUCHWIN twserv.c's lost-release timeout. */
#define SER_ERROR_ACCESS_DENIED 5U
#define SER_ERROR_NOT_READY 21U
#define SER_ERROR_READ_FAULT 30U /* Windows 98 DDK WINERROR.H */
#define SER_ERROR_NOT_SUPPORTED 50U
#define SER_ERROR_INVALID_PARAMETER 87U
#define SER_ERROR_INSUFFICIENT_BUFFER 122U
#define SER_ERROR_BUSY 170U

enum serial_setup {
    SER_SETUP_NONE, SER_SETUP_STATE, SER_SETUP_QUEUES, SER_SETUP_DTR,
    SER_SETUP_RTS, SER_SETUP_MASK, SER_SETUP_NOTIFY, SER_SETUP_DONE
};

enum serial_close {
    SER_CLOSE_NONE, SER_CLOSE_WAIT, SER_CLOSE_DUE
};

static struct {
    struct tw_ser decoder;
    int preferred;               /* auto: the controller whose fit is stored */
    struct tw_config cfg;
    void *host;
    u32 port, number, baud, last_byte, last_contact, own_opts, platform_opts;
    u32 open_number, failed_number, retry_start, last_io, last_error;
    u32 retry_waited, options_start, options_last, settings_generation, stale_bytes;
    u32 rx_since;                /* when the first bytes not yet asked for came */
    int rx_waiting;
    int options_known, options_waiting, options_expired, options_arrival, release_owed;
    volatile u32 port_generation;
    u32 work_generation; /* Sampled once per operation under the pointer lock. */
    enum serial_setup setup;
    enum serial_close closing;
    unsigned read_failures;
    int legacy, eligible, retrying, expired, declined;
    unsigned decision;
    int proto, enabled, calibrating, notified, stop_logged, loss_close;
    int callback_unconfirmed;
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    int cal_due;                 /* auto found its controller, or lost it */
    int fence;                   /* a stream check started: drop what is queued */
    int arm;                     /* the check waits until that is dropped */
    unsigned bad_run;            /* bad packets since the last good one */
#endif
    char name[14]; /* COM and ten decimal digits */
    u8 rx[512], tx[16];
    u32 qsb[2], event_word;
} serial;

#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
static void serial_status_activity(int touching)
{
    hid_status_serial_activity(serial.calibrating, touching);
}
#endif

#ifdef SER_CAL
static void cal_release(void *ctx)
{
    (void)ctx;
    if (!serial.host) return;
    TouchHostRelease(serial.host);
    plat_serial_mouse_release();
}

/* What the port has received by now is older than the stream check. The
 * event, not this request, asks the port how much that is. */
static int cal_fence(void *ctx)
{
    (void)ctx;
    serial.decoder.n = 0;
    /* With nothing announced since the last read there is nothing to drop,
     * and a late event must not drop what comes from now on. */
    if (!serial.rx_waiting) return 0;
    serial.fence = 1;
    vxd_queue_serial();
    return 1;
}

static int cal_fit(void *ctx, const struct rdch_cal_record *record)
{
    (void)ctx;
    return !serial.host || TouchHostSetFit(serial.host, record);
}

static int has_fit(void *ctx, int proto)
{
    static char binding[193];

    (void)ctx;
    return rdch_bind_serial(binding, sizeof(binding), serial.number,
                            (enum rdch_bind_protocol)(proto - 1)) &&
           vxdcal_has_fit(binding, proto, serial.baud);
}

/* On auto, the one controller with a stored fit is bound from the start and
 * named by its first touching packet. Another one is still detected. */
static void cal_remember(void)
{
    serial.preferred = serial.proto == TW_SER_AUTO ?
                       tw_ser_remembered(has_fit, NULL) : TW_SER_AUTO;
    tw_ser_prefer(&serial.decoder, serial.preferred);
}

/* A required fit: a controller named by auto has no binding and so no fit
 * (record 0013, section 7.4). */
static void cal_start(int rebind)
{
    static const struct vxdcal_ops ops = {cal_release, cal_fit, cal_fence};
    static char binding[193];
    struct vxdcal_start start = {0};
    int proto = serial.proto != TW_SER_AUTO ? serial.proto : serial.decoder.proto;

    if (proto == TW_SER_AUTO) proto = serial.preferred;
    serial.cal_due = 0;
    start.kinds = 1U << RDCH_ST_KIND_SCREEN;
    /* Controller auto binds by what the decoder detected; until then there
     * is no binding and no pointer. SerialTouch stays as written. */
    if (proto != TW_SER_AUTO &&
        rdch_bind_serial(binding, sizeof(binding), serial.number,
                         (enum rdch_bind_protocol)(proto - 1))) {
        start.binding = binding;
        start.protocol = proto;
    }
    start.baud = serial.baud;
    start.required = start.serial = 1;
    start.rebind = rebind;
    start.ops = &ops;
    vxdcal_start(VXDCAL_SERIAL, &start);
}
#endif

#ifdef HID_LIVE
static struct tw_live live_touch;

static void live_seen(void *ctx, const struct tw_frame *frame)
{
    (void)ctx;
    if (!RDCH_LIVE_ON(&rdch_live)) return;
    tw_live_tool(&live_touch, frame->app, frame->n);
    tw_live_frame(&live_touch, frame, plat_ms());
}

void sertouch_live(struct rdch_live_row *row, int active, rdch_u32 now)
{
    if (!serial.host) return;
    row->max_contacts = 1;
    tw_live_row(row, &live_touch, now, active, TouchHostEngine(serial.host), NULL);
}
#endif

static void serial_output(void *ctx, const struct touchhost_event *event)
{
    (void)ctx;
    /* A disabled port can still owe releases while it is closing. */
    if (serial.calibrating || vxd_serial_system_exit()) return;
#ifdef SER_CAL
    /* Releases still pass: nothing is pressed without a fit. */
    if (!vxdcal_delivers(VXDCAL_SERIAL)) return;
#endif
    if (event->kind == TOUCHHOST_POINTER) {
#ifdef HID_LIVE
        if (RDCH_LIVE_ON(&rdch_live))
            rdch_live_pointer(&rdch_live, tw_live_sent(&live_touch), plat_ms(), event->data.pointer.buttons, 0, 0,
                              event->data.pointer.wheel, event->data.pointer.hwheel);
#endif
        plat_serial_mouse_abs(event->data.pointer.x, event->data.pointer.y,
                              event->data.pointer.wheel, event->data.pointer.hwheel,
                              event->data.pointer.buttons);
    } else if (event->kind == TOUCHHOST_KEY) {
        u8 keys[2];
        int n = 0;
        if (event->data.key.scan & TOUCHHOST_SCAN_E0) keys[n++] = 0xe0;
        keys[n++] = (u8)(event->data.key.scan | (event->data.key.make ? 0 : 0x80));
        plat_key(keys, n);
    }
}

static int blank(char c)
{
    return c == ' ' || c == '\t';
}

static int decimal(char **at, u32 *value)
{
    char *p = *at;
    u32 n = 0;
    if (*p < '0' || *p > '9') return 0;
    do {
        unsigned digit = *p++ - '0';
        if (n > (0xffffffffUL - digit) / 10) return 0;
        n = n * 10 + digit;
    } while (*p >= '0' && *p <= '9');
    if (!n || (*p && !blank(*p))) return 0;
    *at = p;
    *value = n;
    return 1;
}

struct serial_setting {
    u32 number, baud;
    int proto;
    char name[sizeof(serial.name)];
};

static void parse_setting(char *p, struct serial_setting *setting)
{
    u32 port, baud = 0;
    int proto = TW_SER_AUTO;
    char *word;
    while (blank(*p)) ++p;
    if ((p[0] != 'C' && p[0] != 'c') || (p[1] != 'O' && p[1] != 'o') ||
        (p[2] != 'M' && p[2] != 'm')) return;
    p += 3;
    if (!decimal(&p, &port)) return;
    while (blank(*p)) ++p;
    if (*p >= '0' && *p <= '9') {
        if (!decimal(&p, &baud)) return;
        while (blank(*p)) ++p;
    }
    if (*p) {
        char *end = p;
        word = p;
        while (*end && !blank(*end)) ++end;
        p = end;
        while (blank(*p)) ++p;
        if (*p) return;
        *end = 0;
        proto = tw_ser_proto(word);
        if (proto < 0) return;
    }
    setting->number = port;
    setting->proto = proto;
    setting->baud = baud ? baud : tw_ser_baud(proto);
    ksnprintf(setting->name, sizeof(setting->name), "COM%lu", (unsigned long)port);
}

static long config_read(void *ctx, const char *name, long dflt, int *found)
{
    long value;
    u32 key = *(const u32 *)ctx;
    if (vxd_serial_system_exit() || !tw_stricmp(name, "TouchNative") ||
        !tw_stricmp(name, "TouchFeedback")) {
        *found = 0;
        return dflt;
    }
    if (tw_stricmp(name, "TouchZoomCtrlHold")) return vxd_touch_config_key(key, name, dflt, found);
    value = vxd_touch_config_key(key, name, 1500, found);
    *found = 1;
    return value >= 0 && value <= 10000 ? value : 1500;
}

static u32 load_settings(void)
{
    struct serial_setting parsed = {0};
    struct tw_config cfg;
    char setting[80];
    int enabled, result;
    u32 key, f;

    if (vxd_serial_system_exit()) return SER_ERROR_NOT_READY;
    result = vxd_serial_setting(setting, sizeof(setting), &key);
    if (vxd_serial_system_exit()) return SER_ERROR_NOT_READY;
    if (result < 0) return SER_ERROR_READ_FAULT;
    if (result) parse_setting(setting, &parsed);
    TouchHostLoadConfig(&cfg, config_read, &key);
    if (vxd_serial_system_exit()) return SER_ERROR_NOT_READY;
    enabled = TouchHostEnabled(config_read, &key);
    if (vxd_serial_system_exit()) return SER_ERROR_NOT_READY;
    if (key) vmm_reg_close(key);

    /* The PLAT check samples the committed setting before taking the pointer lock. */
    f = irq_save();
    if (vxd_serial_system_exit()) {
        irq_restore(f);
        return SER_ERROR_NOT_READY;
    }
    serial.cfg = cfg;
    if (serial.number != parsed.number || serial.baud != parsed.baud ||
        serial.proto != parsed.proto || serial.enabled != enabled ||
        memcmp(serial.name, parsed.name, sizeof(serial.name))) {
        serial.number = parsed.number;
        serial.baud = parsed.baud;
        serial.proto = parsed.proto;
        serial.enabled = enabled;
        memcpy(serial.name, parsed.name, sizeof(serial.name));
        ++serial.settings_generation;
    }
    irq_restore(f);
    return 0;
}

static void log_settings_read_fault(void)
{
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "sertouch: cannot read serial touch settings\n"));
}

void sertouch_init(void)
{
    if (load_settings() == SER_ERROR_READ_FAULT) log_settings_read_fault();
}

u32 sertouch_settings_generation(void)
{
    return serial.settings_generation;
}

int sertouch_com1(void)
{
    return serial.number == 1 && serial.enabled;
}

int sertouch_configured(void)
{
    return serial.enabled && serial.number != 0;
}

/* VCOMM can call this at IRQ time. The event path owns the decoder and port.
 * The time the bytes came is kept: the event that reads them may be late. */
static void __cdecl serial_notify(u32 port, u32 ref, u32 event, u32 subevent)
{
    u32 f = irq_save();
    (void)port; (void)ref; (void)event; (void)subevent;
    if (!serial.rx_waiting) {
        serial.rx_since = plat_ms();
        serial.rx_waiting = 1;
    }
    irq_restore(f);
    vxd_queue_serial();
}

static void publish(unsigned state, unsigned reason, int clear)
{
    struct rdch_evidence entry = {0};
    entry.function = RDCH_FN_SERIAL_TOUCH;
    entry.protocol = RDCH_PROTOCOL_SERIAL_TOUCH;
    serial.declined = state == RDCH_STATE_DECLINED;
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    if (serial.declined) hid_status_serial_stop();
#endif
    entry.state = state;
    entry.reason = reason;
    entry.route = RDCH_ROUTE_SERIAL;
    entry.contacts = 1;
    entry.x_max = entry.y_max = 65535;
    entry.fw1 = state == RDCH_STATE_SERVED ? serial.decoder.proto : serial.proto;
    entry.pci_loc = entry.pci_id = entry.bus_addr = entry.irq_line = entry.acpi_sta = RDCH_UNKNOWN;
    hid_diag_serial(&entry, clear);
}

static int refuse(unsigned step, unsigned reason, u32 status, u32 waited, u32 number)
{
    struct rdch_refusal record = {0};
    const char *name = NULL;
    record.id.function = RDCH_FN_SERIAL_TOUCH;
    record.id.pci_loc = record.id.bus_addr = RDCH_UNKNOWN;
    record.irq_line = record.acpi_sta = RDCH_UNKNOWN;
    record.step = step;
    record.reason = reason;
    record.status = status;

    if (reason == RDCH_REASON_SERIAL_DEBUG_PORT || reason == RDCH_REASON_SERIAL_NO_ANSWER)
        record.detail = number;
    if (reason == RDCH_REASON_OTHER_DRIVER) name = "served by another driver";
    if (reason == RDCH_REASON_NO_MEMORY) name = "no memory";
    if (reason == RDCH_REASON_SERIAL_DEBUG_PORT) name = "serial touch would use the debug copy port";
    if (reason == RDCH_REASON_SERIAL_NO_ANSWER) {
        /* Record 0006, section 4.4: the VCOMM clause fits the wire field. */
        name = "serial touch port could not be opened, configured or read";
        if (serial.retrying) record.flags = RDCH_RF_F_RETRYING;
        if (waited) {
            record.waited_ms = waited;
            record.wait_limit_ms = SER_RETRY_LIMIT_MS;
        }
    }
    if (name) memcpy(record.text, name, strlen(name) + 1);
    serial.calibrating = 0;
    publish(RDCH_STATE_DECLINED, reason, 0);
    return hid_diag_record(&record);
}

static int port_lost(u32 error)
{
    return error == SER_IE_NOPEN || error == SER_IE_HARDWARE;
}

static void port_failed(const char *operation, u32 error, u32 number, u32 failed_at)
{
    if (!serial.retrying) {
        serial.retry_start = failed_at;
        serial.retrying = 1;
    }
    serial.last_io = plat_ms();
    serial.last_error = error;
    serial.failed_number = number;
    if (refuse(RDCH_STEP_IDENTIFY, RDCH_REASON_SERIAL_NO_ANSWER, error, 0, number))
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER
                "sertouch: COM%u: VCOMM %s failed (error %ld)\n",
                (unsigned)number, operation, (long)(int)error));
}

static int work_current(void)
{
    return serial.work_generation == serial.port_generation && !vxd_serial_system_exit();
}

void sertouch_sample_work(void)
{
    serial.work_generation = serial.port_generation;
}

static void reset_input(void)
{
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    serial_status_activity(0);
#endif
    TouchHostReset(serial.host);
    plat_serial_mouse_release();
}

static int close_port(int strict)
{
    u32 f = irq_save();
    int was_closing = serial.closing;
    int lost = !strict && serial.loss_close;

    serial.closing = SER_CLOSE_WAIT;
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    if (!was_closing) hid_status_serial_stop();
#endif
#ifdef SER_CAL
    if (!was_closing) vxdcal_stop(VXDCAL_SERIAL);
#endif
    serial.release_owed = 0;
    if (!was_closing && !vxd_serial_system_exit()) reset_input();
    irq_restore(f);
    if (!work_current()) goto pending;
    if (!vxd_serial_port_time(1)) {
        serial.closing = SER_CLOSE_DUE;
        return 0;
    }
    /* VCOMM can still own the handle and queue buffers after input is released. */
    if (serial.notified) {
        if (vcomm_notify(serial.port, NULL, 0)) serial.notified = 0;
        else if (!lost) {
            if (strict || !work_current()) goto pending;
            if (!port_lost(vcomm_error(serial.port))) goto pending;
            lost = serial.loss_close = 1;
        }
    }
    if (!work_current() || !vcomm_close(serial.port)) goto pending;
    /* A lost port can close without proving VCOMM retired its callback. */
    if (serial.notified) serial.callback_unconfirmed = 1;
    serial.port = serial.open_number = 0;
    serial.setup = SER_SETUP_NONE;
    serial.closing = SER_CLOSE_NONE;
    serial.notified = serial.loss_close = serial.stop_logged = 0;
    if (lost) serial.last_io = plat_ms();
    kfree(serial.host);
    serial.host = NULL;
    return 1;

pending:
    /* Resume unfinished close steps without waiting for the ordinary retry. */
    if (!work_current()) serial.closing = SER_CLOSE_DUE;
    return 0;
}

static int stop_port(int strict)
{
    serial.eligible = 0;
    if (!serial.port) return 1;
    if (!close_port(strict)) {
        /* A close that waits for application time has not failed. */
        if (!serial.stop_logged && serial.closing == SER_CLOSE_WAIT && work_current()) {
            u32 error = vcomm_error(serial.port);
            if (work_current()) {
                serial.stop_logged = 1;
                HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER
                        "sertouch: COM%u: VCOMM %s failed (error %ld)\n",
                        (unsigned)serial.open_number, serial.notified ? "remove notification" : "close",
                        (long)(int)error));
            }
        }
        serial.last_io = plat_ms();
        return 0;
    }
    if (!serial.declined) publish(RDCH_STATE_STOPPED, 0, 0);
    return 1;
}

static int stop_serial(int strict)
{
    int stopped;
    serial.retrying = serial.expired = 0;
    stopped = stop_port(strict);
    serial.calibrating = 0;
    return stopped;
}

int sertouch_stop(void)
{
    return work_current() && stop_serial(1);
}

int sertouch_unload_blocked(void)
{
    return serial.callback_unconfirmed;
}

static void setup_port(void)
{
    struct ser_dcb dcb = {0};
    u32 port = serial.port, result = 0, error;
    int ok;

    /* Remember completed calls, including notification ownership, if VCOMM yields. */
    while (work_current() && vxd_serial_ready() && vxd_core_up() && vxd_serial_port_time(0)) {
        switch (serial.setup) {
        case SER_SETUP_STATE:
            dcb.size = sizeof(dcb);
            dcb.baud = serial.baud;
            dcb.bits = 8;
            dcb.flags = SER_DCB_BINARY | SER_DCB_DTR_RTS;
            ok = vcomm_state(port, &dcb, SER_DCB_FIELDS);
            break;
        case SER_SETUP_QUEUES:
            ok = vcomm_setup(port, serial.rx, sizeof(serial.rx), serial.tx,
                             sizeof(serial.tx), serial.qsb);
            break;
        case SER_SETUP_DTR:
            ok = vcomm_escape(port, SER_SET_DTR, 0, &result);
            break;
        case SER_SETUP_RTS:
            ok = vcomm_escape(port, SER_SET_RTS, 0, &result);
            break;
        case SER_SETUP_MASK:
            ok = vcomm_rx_mask(port, SER_RXCHAR, &serial.event_word);
            break;
        case SER_SETUP_NOTIFY:
            ok = vcomm_notify(port, serial_notify, 0);
            if (ok) serial.notified = 1;
            break;
        case SER_SETUP_DONE: {
            u32 f;
#ifdef SER_CAL
            /* The stored fit is read before the first frame is served. */
            hid_status_serial_start();
            cal_remember();
            cal_start(0);
            if (!work_current()) return;
#endif
            f = irq_save();
            if (!work_current()) {
                irq_restore(f);
                return;
            }
            serial.last_byte = serial.last_io = plat_ms();
            serial.read_failures = serial.retrying = 0;
            serial.setup = SER_SETUP_NONE;
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
            serial_status_activity(0);
#endif
            irq_restore(f);
            publish(RDCH_STATE_SERVED, 0, 1);
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "sertouch: COM%u: %s at %lu baud\n",
                    (unsigned)serial.number, tw_ser_name(serial.proto), (unsigned long)serial.baud));
            vxd_queue_serial(); /* Cover bytes received during port setup. */
            return;
        }
        default:
            return;
        }
        if (ok) {
            ++serial.setup;
        } else {
            u32 number = serial.open_number, failed_at = plat_ms();
            if (!work_current()) return;
            error = vcomm_error(port);
            if (!work_current() && !port_lost(error)) return;
            close_port(0);
            port_failed("setup", error, number, failed_at);
            return;
        }
    }
}

static void open_port(int from_check)
{
    u32 port, f, number = serial.number;
    void *host;
    int begun;

    if (serial.port || serial.closing || !vxd_serial_port_time(0)) return;
    host = kmalloc(TouchHostSize());
    if (!host) {
        if (!work_current()) return;
        serial.retrying = 0;
        serial.expired = 1;
        serial.retry_waited = 0;
        refuse(RDCH_STEP_SYSTEM, RDCH_REASON_NO_MEMORY, 0, 0, number);
        return;
    }

    /* The ring-0 open returns an IE_* error directly (DDK VCOMM.H). */
    if (!vxd_serial_open_allowed(from_check, number)) {
        kfree(host);
        return;
    }
    begun = vxd_serial_open_begin();
    if (begun <= 0) {
        kfree(host);
        if (begun < 0 && work_current()) port_failed("open hook", 0, number, plat_ms());
        return;
    }
    f = irq_save();
    if (work_current()) serial.stale_bytes = 0;
    irq_restore(f);
    if (!work_current()) {
        vxd_serial_open_end();
        kfree(host);
        return;
    }
    port = vcomm_open(serial.name, (u32)-1);
    vxd_serial_open_end();
    if (!port || port >= (u32)-31) {
        u32 failed_at = plat_ms();
        kfree(host);
        if (work_current() || port_lost(port))
            port_failed("open", port, number, failed_at);
        return;
    }

    TouchHostInitFrames(host, &serial.cfg, serial_output, NULL);
#ifdef HID_LIVE
    TouchHostSetSeen(host, live_seen, NULL);
#endif
    tw_ser_init(&serial.decoder, serial.proto);
    serial.setup = SER_SETUP_STATE;
    serial.open_number = number;
    serial.host = host;
    serial.port = port;
    setup_port();
}

int sertouch_serving(void)
{
    return vxd_serial_ready() && vxd_core_up() && !vxd_serial_route_blocked() &&
           serial.eligible && serial.port &&
           !serial.closing && !serial.setup;
}

int sertouch_port_held(void)
{
    return serial.port != 0;
}

/* The timer only reads this state. VCOMM and diagnostics run at event time. */
int sertouch_due(u32 now)
{
    if (serial.retrying && now - serial.retry_start >= SER_RETRY_LIMIT_MS) return 1;
    if (vxd_serial_port_wait() && !sertouch_serving()) return 0;
    if (serial.closing)
        return serial.closing == SER_CLOSE_DUE || now - serial.last_io >= SER_RETRY_MS;
    if (!serial.eligible || serial.expired) return 0;
    if (serial.setup || (!serial.port && !serial.retrying)) return 1;
    return now - serial.last_io >= SER_RETRY_MS;
}

static void expire_retry(u32 now)
{
    u32 waited = now - serial.retry_start;
    if (serial.retrying && waited >= SER_RETRY_LIMIT_MS) {
        serial.expired = 1;
        serial.retrying = 0;
        serial.retry_waited = waited;
        refuse(RDCH_STEP_IDENTIFY, RDCH_REASON_SERIAL_NO_ANSWER, serial.last_error,
               waited, serial.failed_number);
    }
}

static void retry_port(u32 now, int from_check)
{
    expire_retry(now);
    if (!work_current()) return;
    if (serial.setup) {
        if (!serial.expired) setup_port();
    } else if (!serial.port && !serial.closing && sertouch_due(now)) {
        open_port(from_check);
    }
}

int sertouch_options_due(void)
{
    u32 now;
    if (!serial.options_waiting || serial.options_expired || !vxd_core_up()) return 0;
    now = plat_ms();
    return now - serial.options_last >= SER_RETRY_MS ||
           now - serial.options_start >= SER_RETRY_LIMIT_MS;
}

void sertouch_resume_options_wait(void)
{
    if (serial.options_waiting && !serial.options_expired) {
        serial.options_start = plat_ms();
        serial.options_last = serial.options_start - SER_RETRY_MS;
    }
}

static void restart_options_wait(void)
{
    serial.options_waiting = serial.options_expired = serial.options_arrival = 0;
}

int sertouch_expire_options_wait(void)
{
    u32 waited;
    if (!serial.options_waiting) return 0;
    if (serial.options_expired) return 1;
    if (!vxd_core_up()) return 0;
    waited = plat_ms() - serial.options_start;
    if (waited < SER_RETRY_LIMIT_MS) return 0;
    serial.options_expired = 1;
    refuse(RDCH_STEP_IDENTIFY, RDCH_REASON_SERIAL_NO_ANSWER, 0, waited, serial.number);
    return 1;
}

static void apply_options(u32 own_opts, u32 platform_opts, int legacy, int options_known,
                          int from_check, int new_arrival, int replace, int wait_for_check)
{
    unsigned decision = legacy ? RDCH_REASON_OTHER_DRIVER :
        serial.number == 1 && ((own_opts | platform_opts) & OPT_COM1) ?
        RDCH_REASON_SERIAL_DEBUG_PORT : 0;
    int was_waiting = serial.options_waiting;

    serial.own_opts = own_opts;
    serial.platform_opts = platform_opts;
    serial.legacy = legacy;
    serial.options_known = options_known && !wait_for_check;
    if (new_arrival) restart_options_wait();
    if (!sertouch_configured()) {
        restart_options_wait();
        stop_serial(0);
        return;
    }
    if (wait_for_check || (!decision && serial.number == 1 && !options_known)) {
        u32 now = plat_ms();
        if (sertouch_expire_options_wait()) return;
        expire_retry(now);
        stop_port(0);
        now = plat_ms();
        if (!serial.options_waiting) {
            serial.options_waiting = 1;
            serial.options_start = now;
        }
        serial.options_last = now;
        if (new_arrival) serial.options_arrival = 1;
        return;
    }
    /* Waiting for readable options does not change the last decision. */
    if ((new_arrival || serial.options_arrival || serial.decision == RDCH_REASON_OTHER_DRIVER) &&
        decision != serial.decision)
        serial.retrying = serial.expired = 0;
    serial.decision = decision;
    restart_options_wait();
    if (decision) {
        serial.retrying = 0;
        stop_port(0);
        refuse(legacy ? RDCH_STEP_COEXISTENCE : RDCH_STEP_RESOURCES, decision, 0, 0, serial.number);
        return;
    }
    if (replace) stop_port(0);
    serial.eligible = 1;
    if (was_waiting && options_known && serial.expired) {
        /* The options timeout may have replaced the refusal that keeps the port closed. */
        if (serial.retry_waited)
            refuse(RDCH_STEP_IDENTIFY, RDCH_REASON_SERIAL_NO_ANSWER, serial.last_error,
                   serial.retry_waited, serial.failed_number);
        else
            refuse(RDCH_STEP_SYSTEM, RDCH_REASON_NO_MEMORY, 0, 0, serial.number);
    }
    if (!serial.port && vxd_core_up()) retry_port(plat_ms(), from_check);
}

int sertouch_open(u32 own_opts, u32 platform_opts, int legacy, int options_known, int new_arrival)
{
    if (!work_current()) return 0;
    apply_options(own_opts, platform_opts, legacy, options_known, 1, new_arrival, 0, 0);
    return 1;
}

void sertouch_invalidate_work(void)
{
    ++serial.port_generation;
}

void sertouch_owe_release(void)
{
    sertouch_invalidate_work();
    serial.stale_bytes = sizeof(serial.rx);
#ifdef SER_CAL
    /* The queue is to be discarded: frames either side are not consecutive. */
    vxdcal_bad_frame(VXDCAL_SERIAL);
#endif
    if (serial.closing) serial.closing = SER_CLOSE_DUE;
    else if (serial.port && !serial.setup) {
        serial.release_owed = 1;
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
        serial_status_activity(0);
#endif
    }
}

int sertouch_release_pending(void)
{
    return serial.release_owed;
}

void sertouch_release(void)
{
    u32 f = irq_save();
    int owed = serial.release_owed;
    serial.release_owed = 0;
    irq_restore(f);
    if (!owed || vxd_serial_system_exit()) return;
    serial.decoder.n = serial.decoder.down = 0;
    reset_input();
}

static void read_failed(u32 error, u32 failed_at)
{
    u32 f = irq_save();
    int lost = port_lost(error);
    int stop = lost || (work_current() && ++serial.read_failures >= SER_READ_FAILURES);
    irq_restore(f);

    serial.last_io = plat_ms();
    if (stop) {
        u32 number = serial.open_number;
        serial.loss_close = 1;
        close_port(0);
        port_failed("read", error, number, failed_at);
    }
}

#ifdef SER_CAL
/* Capture takes the decoder's normalized position, before any mapping. A
 * missing fit keeps the frame from the engine. */
static int serial_captured(const struct tw_frame *frame)
{
    /* Nothing is delivered between a change of controller and its binding. */
    return vxdcal_frame(VXDCAL_SERIAL, frame) || serial.cal_due ||
           !vxdcal_delivers(VXDCAL_SERIAL);
}
#endif

static int serve_frame(const struct tw_frame *frame, u32 now)
{
    u32 f = irq_save();
    int current = work_current() && !vxd_serial_route_blocked();

    /* The host only queues key and pointer output. Logging can poll the UART. */
    if (current) {
        if (frame) {
            if (frame->n) serial.last_contact = now;
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
            serial_status_activity(frame->n != 0);
#endif
#ifdef SER_CAL
            if (!serial_captured(frame))
#endif
            TouchHostFrame(serial.host, frame, now);
        } else {
            TouchHostTick(serial.host, now);
        }
    }
    irq_restore(f);
    return current;
}

/* Whether something is over if nothing waits unread: a contact without a report
   for the idle time, or a packet that was not completed in it. */
static int contact_idle(u32 now)
{
    if (serial.decoder.n) return serial.decoder.proto != TW_SER_AUTO && now - serial.last_byte > SER_IDLE_MS;
    return serial.decoder.down && now - serial.last_contact > SER_IDLE_MS;
}

static void end_idle_contact(u32 now)
{
    struct tw_frame frame;

    if (!contact_idle(now)) return;
#ifdef SER_CAL
    /* A packet given up: frames either side are not consecutive. */
    if (serial.decoder.n) vxdcal_bad_frame(VXDCAL_SERIAL);
#endif
    serial.decoder.n = 0;
    if (tw_ser_idle(&serial.decoder, &frame)) serve_frame(&frame, now);
}

static void serial_drain(void)
{
    struct tw_frame frame;
    u8 buf[64];
    u32 got, i, events, blocks, now, f;
    int cleared_without_bytes = 0;
    u32 arrived, at;
    int have_arrived;

    if (!work_current() || !vxd_core_up()) return;
    now = plat_ms();
    expire_retry(now);
    if (serial.closing || (serial.setup && serial.expired)) {
        if (!work_current() ||
            (serial.closing == SER_CLOSE_WAIT && now - serial.last_io < SER_RETRY_MS)) return;
        if (!close_port(0)) {
            serial.last_io = plat_ms();
            return;
        }
        if (!work_current()) return;
        now = plat_ms();
        if (!serial.eligible && !serial.declined) publish(RDCH_STATE_STOPPED, 0, 0);
    }
    if (!work_current()) return;
    if (!sertouch_serving()) {
        int resuming_setup = serial.setup != SER_SETUP_NONE;
        retry_port(now, 0);
        if (!resuming_setup || !work_current() || !sertouch_serving()) return;
    }
    if (!work_current()) return;
    f = irq_save();
    have_arrived = serial.rx_waiting;
    arrived = serial.rx_since;
    serial.rx_waiting = 0;
    irq_restore(f);
    /* Clear RXCHAR before reading so a byte arriving after the drain can
     * schedule another event. The event also drains bytes from port setup. */
    if (!vcomm_ack(serial.port, SER_RXCHAR, &events)) {
        u32 failed_at = plat_ms();
        if (work_current())
            read_failed(vcomm_error(serial.port), failed_at);
        return;
    }
    serial.last_io = plat_ms();
    for (blocks = 0; ; ++blocks) {
        u32 size = sizeof(buf), stale;
        int ok;

#ifdef SER_CAL
        if (serial.fence) {
            struct ser_comstat stat;
            u32 flags = 0, queued;
            int cleared;
            stat.in_queue = 0;
            serial.fence = 0;
            cleared = vcomm_clear_error(serial.port, &stat, &flags);
            if (!work_current()) return;
            queued = cleared ? stat.in_queue : sizeof(serial.rx);
            f = irq_save();
            if (queued > serial.stale_bytes) serial.stale_bytes = queued;
            serial.arm = 1;
            irq_restore(f);
        }
#endif
        f = irq_save();
        stale = serial.stale_bytes;
#ifdef SER_CAL
        /* What comes from here is decoded: the check counts from now. */
        if (serial.arm && !stale) {
            serial.arm = 0;
            vxdcal_fenced(VXDCAL_SERIAL);
        }
#endif
        ok = work_current();
        if (ok && !stale && blocks >= sizeof(serial.rx) / sizeof(buf)) {
            serial.read_failures = 0;
            irq_restore(f);
            break;
        }
        irq_restore(f);
        if (!ok || !work_current()) return;
        if (stale && stale < size) size = stale;
        got = 0;
        ok = vcomm_read(serial.port, buf, size, &got);
        now = serial.last_io = plat_ms();
        if (!work_current()) return;
        if (got > size) {
            read_failed(vcomm_error(serial.port), now);
            return;
        }
        if (!ok || !got) {
            struct ser_comstat stat;
            u32 flags = 0, error = ok ? 0 : vcomm_error(serial.port), cleared_at;
            int cleared;
            if (!work_current()) {
                if (port_lost(error)) read_failed(error, now);
                return;
            }
            stat.in_queue = 0;
            /* The time of the look at the queue: taken after it, a report under way could
               count as silence that ran out between the look and the reading of the clock. */
            cleared_at = plat_ms();
            cleared = vcomm_clear_error(serial.port, &stat, &flags);
            if (port_lost(error)) {
                read_failed(error, now);
                return;
            }
            if (!work_current()) return;
            if (!cleared) {
                read_failed(vcomm_error(serial.port), ok ? cleared_at : now);
                return;
            }
            serial.last_io = cleared_at;
            /* Only a queue found empty is silence of the controller. */
            if (!stale && !stat.in_queue) end_idle_contact(cleared_at);
            f = irq_save();
            if (!work_current()) {
                irq_restore(f);
                return;
            }
            if (flags & SER_LINE_ERRORS) {
                serial.decoder.n = 0;
                irq_restore(f);
#ifdef SER_CAL
                /* Frames either side of lost bytes are not consecutive. */
                vxdcal_bad_frame(VXDCAL_SERIAL);
#endif
                HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "sertouch: COM%u: VCOMM line error %08lx\n",
                        (unsigned)serial.open_number, (unsigned long)flags));
                if (!cleared_without_bytes) {
                    cleared_without_bytes = 1;
                    continue;
                }
            } else {
                if (ok && !flags) {
                    serial.read_failures = 0;
                    serial.stale_bytes = 0;
#ifdef SER_CAL
                    if (serial.arm) {
                        serial.arm = 0;
                        vxdcal_fenced(VXDCAL_SERIAL);
                    }
#endif
                    irq_restore(f);
                    return;
                }
                irq_restore(f);
            }
            if (work_current())
                read_failed(ok ? vcomm_error(serial.port) : error, ok ? cleared_at : now);
            return;
        }
        cleared_without_bytes = 0;
        f = irq_save();
        if (!work_current()) {
            irq_restore(f);
            return;
        }
        if (stale) {
            serial.stale_bytes -= got;
            stale = serial.stale_bytes;
            if (!stale) serial.read_failures = 0;
            irq_restore(f);
            if (!stale) break;
            continue;
        }
        irq_restore(f);
#ifdef SER_CAL
        /* A check started while this batch was read. */
        if (serial.fence) continue;
        /* VCOMM returns buffered bytes with a line error still latched, so
         * ask before a running stream check counts them. */
        if (vxdcal_checking(VXDCAL_SERIAL)) {
            struct ser_comstat stat;
            u32 flags = 0;
            int cleared;
            stat.in_queue = 0;
            cleared = vcomm_clear_error(serial.port, &stat, &flags);
            if (!work_current()) return;
            if (!cleared || (flags & SER_LINE_ERRORS)) {
                serial.decoder.n = 0;
                vxdcal_bad_frame(VXDCAL_SERIAL);
                continue;
            }
        }
#endif
        /* After a gap a controller that reports its lifts has lost one. For the
           others only silence is a lift, and these bytes may be the rest of a
           drag, or of one report of it, read late. The gap ends when the bytes
           came, not when a late event reads them. */
        at = now;
        if (have_arrived) {
            have_arrived = 0;
            at = arrived;
            if ((int)(at - serial.last_byte) < 0) at = serial.last_byte;
            if (serial.decoder.down && (int)(at - serial.last_contact) < 0) at = serial.last_contact;
        }
        if (!tw_ser_quiet_lift(serial.decoder.proto) && contact_idle(at)) end_idle_contact(now);
        serial.last_byte = now;
        for (i = 0; i < got; ++i) {
            int previous_proto, complete;
#ifdef SER_CAL
            tw_u32 good, bad;
#endif
            if (!work_current()) return;
            previous_proto = serial.decoder.proto;
#ifdef SER_CAL
            good = serial.decoder.good;
            bad = serial.decoder.bad;
#endif
            complete = tw_ser_byte(&serial.decoder, buf[i], &frame);
#ifdef SER_CAL
            if (serial.decoder.good != good) serial.bad_run = 0;
            else if (serial.decoder.bad != bad) {
                vxdcal_bad_frame(VXDCAL_SERIAL);
                if (serial.proto == TW_SER_AUTO && serial.decoder.proto != TW_SER_AUTO &&
                    ++serial.bad_run >= SER_UNDETECT_BAD && !vxdcal_held(VXDCAL_SERIAL)) {
                    serial.bad_run = 0;
                    reset_input();
                    serial.preferred = TW_SER_AUTO;
                    tw_ser_init(&serial.decoder, TW_SER_AUTO);
                    vxdcal_protocol_lost(VXDCAL_SERIAL);
                }
            }
#endif
#ifdef SER_CAL
            if (serial.proto == TW_SER_AUTO && previous_proto != serial.decoder.proto &&
                (serial.preferred == TW_SER_AUTO ||
                 serial.decoder.proto != serial.preferred))
                serial.cal_due = 1;
#endif
            if (complete) {
                int proto = serial.decoder.proto;
                HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "sertouch: COM%u: packet %s %u\n",
                        (unsigned)serial.open_number, tw_ser_name(proto), (unsigned)frame.n));
                if (!serve_frame(&frame, now)) return;
            }
            if (work_current() && previous_proto != serial.decoder.proto) {
                publish(RDCH_STATE_SERVED, 0, 0);
            }
        }
    }
    if (work_current())
        vxd_queue_serial(); /* Bound this event even if the producer keeps the queue full. */
}

#ifdef SER_CAL
/* The store is read at appy time, after the drain that found the controller;
 * the fit applies from the next touch. */
static void cal_late(void)
{
    if (serial.cal_due && work_current() && sertouch_serving() && vxd_serial_port_time(1))
        cal_start(1);
}
#endif

void sertouch_event(void)
{
    serial_drain();
#ifdef SER_CAL
    cal_late();
#endif
}

/* Taps, presses and scrolls end well within this time after the last contact. */
#define SER_GESTURE_MS 3000U

int sertouch_tick_wanted(u32 now)
{
    return sertouch_serving() &&
           (serial.release_owed || serial.decoder.down || now - serial.last_contact < SER_GESTURE_MS ||
            /* a key or button the gestures still owe, such as the Ctrl of a zoom */
            TouchHostBusy(serial.host) ||
            /* a packet begun is dropped after the idle time, by the same tick */
            (serial.decoder.n && serial.decoder.proto != TW_SER_AUTO));
}

void sertouch_tick(void)
{
    u32 now, f = irq_save();
    int serving = sertouch_serving() && !serial.release_owed;
    if (serving) sertouch_sample_work();
    irq_restore(f);
    if (!serving || !work_current()) return;
    now = plat_ms();
    if (contact_idle(now)) {
        /* Reports may wait unread behind a late event. It reads them, or finds
           the queue empty and lifts, before the gesture timers go on. */
        vxd_queue_serial();
        return;
    }
    serve_frame(NULL, now);
}

static u32 reload_settings(void)
{
    u32 number = serial.number, baud = serial.baud, result, f;
    int proto = serial.proto, wait_for_check;

    if (!work_current()) return SER_ERROR_NOT_READY;
    result = load_settings();
    if (result || vxd_serial_system_exit()) return result ? result : SER_ERROR_NOT_READY;
    f = irq_save();
    wait_for_check = serial.number == 1 && vxd_serial_check_pending();
    irq_restore(f);
    if (!sertouch_configured() || number != serial.number || baud != serial.baud ||
        proto != serial.proto || wait_for_check) {
        /* A replacement inherits calibration even while VCOMM finishes closing. */
        serial.retrying = serial.expired = 0;
        restart_options_wait();
        apply_options(serial.own_opts, serial.platform_opts, serial.legacy, serial.options_known,
                      0, 0, 1, wait_for_check);
    } else if (serial.host) {
        if (work_current()) reset_input();
        TouchHostConfigure(serial.host, &serial.cfg);
    }
    return 0;
}

/* 0: not now, below 0: the settings could not be read. */
int sertouch_reload(void)
{
    u32 result = reload_settings();

    if (result == SER_ERROR_READ_FAULT) {
        log_settings_read_fault();
        return -1;
    }
    return result != SER_ERROR_NOT_READY;
}

static u32 command(const struct tw_cmd *cmd, int defer_reload)
{
    switch (cmd->op) {
    case TWC_SETCFG:
    case TWC_LOG:
        return SER_ERROR_ACCESS_DENIED;
    case TWC_CALIB_ON:
    case TWC_CALIB_OFF:
#ifdef SER_CAL
        /* The capture calls replace the old gate (record 0013, section 5.3). */
        return SER_ERROR_NOT_SUPPORTED;
#else
        reset_input();
        serial.calibrating = cmd->op == TWC_CALIB_ON;
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
        serial_status_activity(0);
#endif
        break;
#endif
    case TWC_RELOAD: {
        u32 f;
        int serving;
        if (defer_reload) return vxd_request_serial_reload() ? 0 : SER_ERROR_BUSY;
        f = irq_save();
        serving = sertouch_serving();
        if (serving) sertouch_sample_work();
        irq_restore(f);
        return serving ? reload_settings() : SER_ERROR_NOT_READY;
    }
    case TWC_MARK:
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "test window ready\n"));
        break;
    default:
        return SER_ERROR_NOT_SUPPORTED;
    }
    return 0;
}

int sertouch_valid_request(u32 code, const void *in, u32 in_size)
{
    const u8 *request = in;

    return request && in_size >= SER_HEADER_SIZE &&
           rdch_get32(request) == SER_HEADER_SIZE &&
           rdch_get32(request + 4) == SER_HEADER_VERSION && !rdch_get32(request + 8) &&
           (code != RDCHCTL_TOUCH_811 || in_size >= SER_HEADER_SIZE + sizeof(struct tw_cmd));
}

u32 sertouch_control(u32 code, const void *in, u32 in_size, void *out,
                    u32 out_size, u32 *written, int defer_reload)
{
    const u8 *request = in;
    u8 *reply = out;
    union {
        struct tw_info info;
        struct tw_touch touch;
        struct tw_cmd cmd;
    } payload;
    u32 size, result = 0;
    unsigned flags = TWI_DEVICE | TWI_SERIAL | (serial.calibrating ? TWI_CALIB : 0);
    const TOUCH_STATE *engine;

    *written = 0;
    if (!sertouch_valid_request(code, in, in_size)) return SER_ERROR_INVALID_PARAMETER;
    switch (code) {
    case RDCHCTL_TOUCH_810: size = sizeof(payload.info); break;
    case RDCHCTL_TOUCH_811: size = 0; break;
    case RDCHCTL_TOUCH_812: size = sizeof(payload.touch); break;
    case RDCHCTL_TOUCH_813: size = sizeof(payload.cmd); break;
    default: return SER_ERROR_NOT_SUPPORTED;
    }
    if (!reply || out_size < SER_HEADER_SIZE + size) {
        *written = SER_HEADER_SIZE + size;
        return SER_ERROR_INSUFFICIENT_BUFFER;
    }

    if (!sertouch_serving()) result = SER_ERROR_NOT_READY;
#ifdef SER_CAL
    /* No coordinates leave through another path during capture. */
    else if ((code == RDCHCTL_TOUCH_810 || code == RDCHCTL_TOUCH_812) &&
             vxdcal_capturing(VXDCAL_SERIAL)) return SER_ERROR_BUSY;
#endif
    else {
        engine = TouchHostEngine(serial.host);
        switch (code) {
        case RDCHCTL_TOUCH_810:
            tw_info_fill(&payload.info, engine);
            payload.info.ndev = payload.info.maxc = 1;
            payload.info.app = TW_APP_TOUCHSCREEN;
            payload.info.pid = serial.decoder.proto;
            payload.info.flags = (u8)flags;
            break;
        case RDCHCTL_TOUCH_811:
            memcpy(&payload.cmd, request + SER_HEADER_SIZE, sizeof(payload.cmd));
            if (payload.cmd.magic != TW_MAGIC) return SER_ERROR_INVALID_PARAMETER;
            result = command(&payload.cmd, defer_reload);
            break;
        case RDCHCTL_TOUCH_812:
            tw_touch_fill(&payload.touch, engine, plat_ms());
            /* The serial decoder reports at most one contact. */
            if (serial.calibrating && payload.touch.n) {
                payload.touch.p[0].x = engine->st.rawx;
                payload.touch.p[0].y = engine->st.rawy;
            }
            payload.touch.flags = (u8)flags;
            break;
        case RDCHCTL_TOUCH_813:
            memset(&payload.cmd, 0, sizeof(payload.cmd));
            payload.cmd.magic = TW_MAGIC;
            payload.cmd.op = TWC_GETCFG;
            payload.cmd.cfg = engine->cfg;
            break;
        }
    }
    if (result) size = 0;
    rdch_put32(reply, SER_HEADER_SIZE);
    rdch_put32(reply + 4, SER_HEADER_VERSION);
    rdch_put32(reply + 8, 0);
    rdch_put32(reply + 12, result);
    if (size) memcpy(reply + SER_HEADER_SIZE, &payload, size);
    *written = SER_HEADER_SIZE + size;
    return result;
}
