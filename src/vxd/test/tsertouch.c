/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN9X
#include "core.h"
#include "hidlog.h"
#include "vxddiag.h"
#include "sertouch.h"
#include <sertouch.c>

static unsigned checks, opens, closes, reads, events, mouse, keys, pressed, released;
static unsigned status_starts, status_stops;
static int status_served, status_touching;
static unsigned status_lifts, line_holds;       /* line_holds: bytes in the driver's queue */
static unsigned clear_takes;                    /* ms that a look at the queue takes */
static unsigned char scan_bytes[8];
static unsigned scan_count, port_no, reason, step, detail, x, y;
static u32 status, now, baud;
static int touch_disabled, suspend_on_setup;
static int suspend_in_ack, suspend_in_read, suspend_in_clear, suspend_in_remove;
static u32 open_delay, read_delay, close_delay;
static int fail_ack, lose_in_ack, lose_in_read;
static const u8 stale_tap[] = {0xc0, 127, 31, 127, 95, 0x80, 127, 31, 127, 95};

static int fail_open, fail_setup, fail_read, invert, core_started = 1;
static int fail_remove, fail_close, fail_alloc, calibrated_range;
static unsigned removes, close_attempts, clears;
static unsigned released_at_close, scans_at_close;
static int line_latched, line_persistent, line_read_fails, clear_fails, check_packet_reset;
static int line_buffered, cal_checking; /* an overrun latched beside bytes that read well */
struct ser_comstat;
static int suspend_in_error, suspend_on_packet;
static u32 last_error = 6, refusal_flags, waited, wait_limit;
static const char *setting;
static const unsigned char *bytes;
static unsigned count;
static ser_notify_fn notify;

static void sample_work(void)
{
    u32 f = irq_save();
    sertouch_sample_work();
    irq_restore(f);
}

static int stop(void)
{
    sample_work();
    return sertouch_stop();
}

static void open_check(u32 own, u32 plat, int legacy, int known, int arrival)
{
    sample_work();
    sertouch_open(own, plat, legacy, known, arrival);
}

static void event(void)
{
    sample_work();
    sertouch_event();
}

static void tick_only(void) { sertouch_tick(); }

/* The tick asks for an event; Windows runs it. */
static void tick(void)
{
    unsigned queued = events;
    sertouch_tick();
    if (events != queued) sertouch_event();
}

static void reload(void)
{
    sample_work();
    sertouch_reload();
}

static void owe_release(void)
{
    u32 f = irq_save();
    sertouch_owe_release();
    irq_restore(f);
}

#define sertouch_stop stop
#define sertouch_open open_check
#define sertouch_event event
#define sertouch_tick tick
#define sertouch_reload reload
#define sertouch_owe_release owe_release

static void suspend_call(int *trigger, int queue_tap)
{
    if (!*trigger) return;
    *trigger = 0;
    core_started = 0;
    sertouch_owe_release();
    if (queue_tap) {
        bytes = stale_tap;
        count = sizeof(stale_tap);
    }
}
/* The producer has its own fixtures (tvxdcal.c). This one records what the
 * serial adapter asks of it. */
static struct vxdcal_start cal;
static char cal_binding[193];
static unsigned cal_starts, cal_stops, cal_bad, cal_frames;
static int cal_gate = 1, cal_capture, cal_token;
void vxdcal_start(unsigned index, const struct vxdcal_start *start)
{
    if (index != VXDCAL_SERIAL) exit(3);
    cal = *start;
    cal_binding[0] = 0;
    if (start->binding) strcpy(cal_binding, start->binding);
    ++cal_starts;
}
void vxdcal_stop(unsigned index)
{
    if (index != VXDCAL_SERIAL) exit(3);
    ++cal_stops;
}
int vxdcal_frame(unsigned index, const struct tw_frame *frame)
{
    (void)index; (void)frame;
    ++cal_frames;
    return cal_capture;
}
int vxdcal_delivers(unsigned index) { (void)index; return cal_gate; }
int vxdcal_capturing(unsigned index) { (void)index; return cal_capture; }
int vxdcal_held(unsigned index) { (void)index; return cal_token; }
void vxdcal_bad_frame(unsigned index) { (void)index; ++cal_bad; }
static unsigned cal_lost;
static unsigned cal_stored;              /* protocols with a stored fit, one bit each */
int vxdcal_has_fit(const char *binding, unsigned protocol, u32 baud)
{
    (void)baud;
    if (strncmp(binding, "SER_COM2_", 9)) return 0;
    return (cal_stored >> protocol) & 1;
}
void vxdcal_protocol_lost(unsigned index) { (void)index; ++cal_lost; }
int vxdcal_checking(unsigned index) { (void)index; return cal_checking; }
static unsigned cal_fenced;
void vxdcal_fenced(unsigned index) { (void)index; ++cal_fenced; }

static struct rdch_evidence evidence;
static u8 refusal_bytes[RDCH_RF_SIZE];
static struct rdch_log_head log_head;
static char log_text[4096];

#define CHECK(c) do { ++checks; if (!(c)) { \
    fprintf(stderr, "serial line %d: %s\n", __LINE__, #c); exit(1); \
} } while (0)

static u32 interrupts_disabled;
u32 irq_save(void)
{
    u32 previous = interrupts_disabled;
    interrupts_disabled = 1;
    return previous;
}
void irq_restore(u32 flags) { interrupts_disabled = flags; }
void hid_status_serial_start(void) { ++status_starts; status_served = 1; }
void hid_status_serial_stop(void) { ++status_stops; status_served = 0; }
void hid_status_serial_activity(int calibrating, int touching)
{
    int now_touching = status_served && !calibrating && touching;
    if (status_touching && !now_touching) ++status_lifts;
    status_touching = now_touching;
}
int vxd_core_up(void) { return core_started; }
int vxd_serial_ready(void) { return 1; }
int vxd_serial_route_blocked(void) { return 0; }
int vxd_serial_system_exit(void) { return 0; }
int vxd_serial_check_pending(void) { return 0; }
int vxd_serial_open_allowed(int from_check, u32 number)
{ (void)from_check; (void)number; return 1; }
static int port_time = 1, open_begun = 1, open_held;
static unsigned port_requests;
int vxd_serial_port_time(int closing) { (void)closing; if (!port_time) ++port_requests; return port_time; }
int vxd_serial_port_wait(void) { return !port_time && port_requests; }
int vxd_serial_open_begin(void)
{
    CHECK(port_time && !open_held);
    open_held = open_begun > 0;
    return open_begun;
}
void vxd_serial_open_end(void) { CHECK(open_held); open_held = 0; }
u32 plat_ms(void) { return now; }
void *kmalloc(u32 size) { return fail_alloc ? NULL : calloc(1, size); }
void kfree(void *p) { free(p); }
static unsigned pointer_buttons;
void plat_serial_mouse_abs(int px, int py, int dz, int dw, int buttons)
{
    (void)dz; (void)dw;
    x = px; y = py;
    ++mouse; pressed |= buttons; released |= pointer_buttons & ~buttons; pointer_buttons = buttons;
}
void plat_serial_mouse_release(void)
{
    released |= pointer_buttons;
    pointer_buttons = 0;
}
void plat_key(const u8 *scan, int n)
{
    ++keys;
    CHECK(scan_count + n <= sizeof(scan_bytes));
    memcpy(scan_bytes + scan_count, scan, n);
    scan_count += n;
}
void vxd_queue_serial(void) { ++events; }
int vxd_request_serial_reload(void) { return 0; }
int vxd_serial_setting(char *out, u32 size, u32 *opened)
{
    *opened = 1;
    if (!setting || strlen(setting) >= size) return 0;
    strcpy(out, setting);
    return 1;
}
u32 __cdecl vmm_reg_close(u32 key) { (void)key; return 0; }
long vxd_touch_config_key(u32 key, const char *name, long dflt, int *found)
{
    (void)key;
    if (touch_disabled && !strcmp(name, "TouchEnable")) {
        *found = 1;
        return 0;
    }
    if (calibrated_range && !strcmp(name, "TouchXMin")) {
        *found = 1;
        return 20000;
    }
    if (calibrated_range && !strcmp(name, "TouchYMax")) {
        *found = 1;
        return 40000;
    }
    *found = !strcmp(name, "TouchInvertX");
    return *found ? invert : dflt;
}
u32 __cdecl vcomm_open(char *name, u32 vm)
{
    CHECK(vm == (u32)-1 && !strncmp(name, "COM", 3));
    CHECK(port_time && open_held);
    ++opens;
    now += open_delay;
    port_no = atoi(name + 3);
    return fail_open ? (u32)-2 : 0x12345678UL;
}
int __cdecl vcomm_setup(u32 port, u8 *rx, u32 nrx, u8 *tx, u32 ntx, void *qsb)
{
    CHECK(port == 0x12345678UL && rx && nrx && tx && ntx && qsb);
    CHECK(port_time && !open_held);
    if (suspend_on_setup) {
        CHECK(!sertouch_serving());
        core_started = 0;
        sertouch_owe_release();
        CHECK(!sertouch_release_pending());
    }
    return 1;
}
int __cdecl vcomm_state(u32 port, struct ser_dcb *dcb, u32 mask)
{
    CHECK(port_time && port == 0x12345678UL && sizeof(*dcb) == 48 && dcb->size == 48);
    CHECK(dcb->flags == 0x00140001UL && mask == 0xE073 &&
          dcb->bits == 8 && !dcb->parity && !dcb->stop);
    baud = dcb->baud;
    return !fail_setup;
}
int __cdecl vcomm_notify(u32 port, ser_notify_fn fn, u32 ref)
{
    CHECK(port_time && port == 0x12345678UL && !ref);
    if (!fn) {
        ++removes;
        if (fail_remove) return 0;
        suspend_call(&suspend_in_remove, 0);
    }
    notify = fn;
    return 1;
}
int __cdecl vcomm_escape(u32 port, u32 fn, u32 in, u32 *out)
{
    CHECK(port_time && port == 0x12345678UL && (fn == 3 || fn == 5) && !in && out);
    return 1;
}
int __cdecl vcomm_ack(u32 port, u32 mask, u32 *out)
{
    CHECK(port == 0x12345678UL && mask == 1 && out);
    *out = 1;
    if (lose_in_ack) {
        lose_in_ack = 0;
        last_error = SER_IE_NOPEN;
        fail_ack = 1;
    }
    suspend_call(&suspend_in_ack, 1);
    return !fail_ack;
}
int __cdecl vcomm_rx_mask(u32 port, u32 mask, u32 *events_out)
{
    CHECK(port == 0x12345678UL && mask == 1 && events_out);
    return 1;
}
int __cdecl vcomm_read(u32 port, u8 *out, u32 size, u32 *done)
{
    CHECK(port == 0x12345678UL);
    ++reads;
    now += read_delay;
    if (line_latched) {
        *done = 0;
        return !line_read_fails;
    }
    if (check_packet_reset) {
        CHECK(!serial.decoder.n);
        check_packet_reset = 0;
    }
    if (lose_in_read) {
        lose_in_read = 0;
        last_error = SER_IE_HARDWARE;
        fail_read = 1;
        suspend_call(&suspend_in_read, 0);
    }
    if (fail_read && !count) return 0;
    *done = count < size ? count : size;
    if (*done) { memcpy(out, bytes, *done); bytes += *done; count -= *done; }
    suspend_call(&suspend_in_read, 1);
    return 1;
}
int __cdecl vcomm_clear_error(u32 port, struct ser_comstat *stat, u32 *error)
{
    CHECK(port == 0x12345678UL && stat && error);
    ++clears;
    suspend_call(&suspend_in_clear, 1);
    if (clear_fails) return 0;
    *error = line_latched || line_buffered ? 8 : 0;
    line_buffered = 0;
    stat->in_queue = line_holds;
    now += clear_takes;
    check_packet_reset = line_latched && !line_persistent && count;
    line_latched = line_persistent;
    return 1;
}
u32 __cdecl vcomm_error(u32 port)
{
    CHECK(port == 0x12345678UL);
    suspend_call(&suspend_in_error, 0);
    return last_error;
}
int __cdecl vcomm_close(u32 port)
{
    CHECK(port == 0x12345678UL);
    CHECK(port_time);
    ++close_attempts;
    released_at_close = released;
    scans_at_close = scan_count;
    now += close_delay;
    if (fail_close) return 0;
    ++closes;
    notify = NULL;
    return 1;
}
int hid_diag_record(struct rdch_refusal *record)
{
    CHECK(record->id.function == RDCH_FN_SERIAL_TOUCH);
    rdch_refusal_write(refusal_bytes, record);
    refusal_flags = record->flags;
    waited = record->waited_ms; wait_limit = record->wait_limit_ms;
    step = record->step; reason = record->reason; status = record->status; detail = record->detail;
    return 1;
}
void hid_diag_serial(struct rdch_evidence *entry, int clear)
{
    evidence = *entry;
    if (clear) reason = 0;
}
int ksnprintf(char *out, u32 size, const char *fmt, ...)
{
    int n;
    va_list args;
    va_start(args, fmt);
    n = vsprintf(out, fmt, args);
    va_end(args);
    CHECK(n >= 0 && (u32)n < size);
    return n;
}
const struct rdch_log_head *hid_log_head(void) { return &log_head; }
void hid_log_emit(const char *line, int length)
{
    CHECK(!interrupts_disabled);
    CHECK(strlen(log_text) + length < sizeof(log_text));
    strncat(log_text, line, length);
    if (suspend_on_packet && strstr(line, "packet")) suspend_call(&suspend_on_packet, 0);
}

static void start(const char *name)
{
    sertouch_stop();
    setting = name;
    sertouch_init();
    sertouch_open(0, 0, 0, 1, 0);
    pressed = released = mouse = events = reads = 0;
    count = 0;
}

static void receive(const unsigned char *data, unsigned length)
{
    unsigned old_reads = reads, old_events = events, old_mouse = mouse;
    CHECK(notify != NULL && !count);
    bytes = data; count = length;
    notify(0x12345678UL, 0, 4, 1);
    CHECK(events == old_events + 1 && reads == old_reads && mouse == old_mouse && count == length);
    sertouch_event();
    CHECK(!count && reads > old_reads);
}

/* The quarter-X, three-quarter-Y points from twtest.c's serial fixtures. */
static const unsigned char elo[] = {'U', 'T', 1, 255, 3, 255, 11, 128, 0, 0xe0};
static const unsigned char mt[] = {0xc0, 127, 31, 127, 95};
static const unsigned char pm[] = {0xc0, 1, 127, 5, 127};
static const unsigned char eg[] = {0x81, 31, 120, 95, 120};

static void open_tests(void)
{
    setting = " COM12 38400 ELO ";
    sertouch_init();
    CHECK(!opens);
    fail_open = 1;
    sertouch_open(0, 0, 0, 1, 0);
    CHECK(opens == 1 && reason == 55 && step == 7 && detail == 12 && status == (u32)-2);
    fail_open = 0;
    fail_setup = 1;
    now += 2000;
    sertouch_event();
    CHECK(opens == 2 && closes == 1 && reason == 55 && status == 6);
    fail_setup = 0;
    now += 2000;
    sertouch_event();
    CHECK(opens == 3 && notify && !reason && port_no == 12 && baud == 38400);
    CHECK(strstr(log_text, "COM12: VCOMM open failed (error -2)") != NULL);
    CHECK(strstr(log_text, "COM12: elo at 38400 baud") != NULL);
    sertouch_stop();

    setting = "COM1";
    sertouch_init();
    sertouch_open(OPT_DEBUG | OPT_COM1, 0, 0, 1, 0);
    CHECK(opens == 3 && reason == 56 && step == 6 && detail == 1);
    sertouch_open(0, OPT_DEBUG | OPT_COM1, 0, 1, 0);
    CHECK(opens == 3 && reason == 56 && detail == 1);
    sertouch_open(0, 0, 1, 1, 0);
    CHECK(opens == 3 && reason == 2 && step == 2);
    sertouch_open(OPT_DEBUG, 0, 0, 1, 0);
    CHECK(opens == 4 && !reason && baud == 9600 && port_no == 1);
    sertouch_stop();
    setting = "COM42949672960";
    sertouch_init();
    sertouch_open(0, 0, 0, 1, 0);
    CHECK(opens == 4);
}

static u32 control(u32 code, unsigned op, unsigned index, void *out, u32 size)
{
    unsigned char in[SER_HEADER_SIZE + sizeof(struct tw_cmd)] = {0};
    struct tw_cmd cmd = {0};
    u32 written;
    rdch_put32(in, SER_HEADER_SIZE);
    rdch_put32(in + 4, 1);
    rdch_put32(in + 8, index);
    cmd.magic = TW_MAGIC;
    cmd.op = (tw_u8)op;
    memcpy(in + SER_HEADER_SIZE, &cmd, sizeof(cmd));
    return sertouch_control(code, in, sizeof(in), out, size, &written, 0);
}

static void protocol_tests(void)
{
    start("COM2 elo");
    receive(elo, sizeof(elo));
    CHECK(mouse && x > 16000 && x < 17000 && y > 49000 && y < 49300);
    CHECK(!keys && evidence.function == RDCH_FN_SERIAL_TOUCH &&
          evidence.protocol == RDCH_PROTOCOL_SERIAL_TOUCH && evidence.fw1 == TW_SER_ELO &&
          evidence.route == RDCH_ROUTE_SERIAL);
    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    CHECK(mouse && x > 16000 && x < 17000 && baud == 9600);
    start("COM2 penmount");
    receive(pm, sizeof(pm));
    CHECK(mouse && y > 49000 && y < 49300 && baud == 19200);
    start("COM2 egalax");
    receive(eg, sizeof(eg));
    CHECK(mouse && x > 16000 && x < 17000 && baud == 9600);
    CHECK(strstr(log_text, "packet") == NULL);
    log_head.level = RDCH_LEVEL_DIAG;
    receive(eg, sizeof(eg));
    CHECK(strstr(log_text, "packet") != NULL);
    log_head.level = RDCH_LEVEL_NORMAL;
    start("COM2 auto");
    receive(elo, sizeof(elo));
    receive(elo, sizeof(elo));
    receive(elo, sizeof(elo));
    CHECK(!mouse && evidence.fw1 == TW_SER_ELO);
    receive(elo, sizeof(elo));
    CHECK(mouse);
}

static void gesture_tests(void)
{
    static const unsigned char lift[] = {0x80, 127, 31, 127, 95};
    unsigned i;
    struct touchhost_event event = {0};
    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    CHECK(status_touching);
    now += 60;
    receive(lift, sizeof(lift));
    CHECK(!status_touching);
    now += 100;
    sertouch_tick();
    now += 100;
    sertouch_tick();
    CHECK((pressed & TW_BTN_LEFT) && (released & TW_BTN_LEFT));
    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    for (i = 0; i < 10; ++i) {
        now += 100;
        receive(mt, sizeof(mt));
        sertouch_tick();
    }
    now += 100;
    sertouch_tick();
    CHECK(!(pressed & TW_BTN_RIGHT));
    now += 250;
    sertouch_tick();
    CHECK(pressed & TW_BTN_RIGHT);
    now += 100;
    sertouch_tick();
    CHECK(released & TW_BTN_RIGHT);
    CHECK(!keys);
    /* The single-contact serial decoder cannot produce a key gesture. */
    event.kind = TOUCHHOST_KEY;
    event.data.key.scan = TOUCHHOST_SCAN_E0 | 0x5b;
    event.data.key.make = 1;
    i = mouse;
    serial_output(NULL, &event);
    event.data.key.make = 0;
    serial_output(NULL, &event);
    CHECK(mouse == i && keys == 2 && scan_count == 4 &&
          scan_bytes[0] == 0xe0 && scan_bytes[1] == 0x5b &&
          scan_bytes[2] == 0xe0 && scan_bytes[3] == 0xdb);
}

static void control_tests(void)
{
    unsigned char reply[SER_HEADER_SIZE + sizeof(struct tw_touch)] = {0};
    struct tw_cmd cfg;
    struct tw_info info;
    struct tw_touch touch;
    calibrated_range = 1;
    start("COM2 mtouch");
    CHECK(!control(RDCHCTL_TOUCH_810, 0, 0, reply, sizeof(reply)));
    memcpy(&info, reply + SER_HEADER_SIZE, sizeof(info));
    CHECK(rdch_get32(reply) == SER_HEADER_SIZE && !rdch_get32(reply + 12) &&
          info.magic == TW_MAGIC && info.maxc == 1 && info.pid == TW_SER_MTOUCH);
    CHECK(control(RDCHCTL_TOUCH_810, 0, 1, reply, sizeof(reply)) == 87);
    CHECK(control(RDCHCTL_TOUCH_810, 0, 0, reply, SER_HEADER_SIZE) == 122);
    CHECK(control(RDCHCTL_TOUCH_811, TWC_SETCFG, 0, reply, sizeof(reply)) == 5);
    CHECK(control(RDCHCTL_TOUCH_811, TWC_LOG, 0, reply, sizeof(reply)) == 5);
    CHECK(control(RDCHCTL_TOUCH_811, TWC_CALIB_ON, 0, reply, sizeof(reply)) == 50);
    /* A capture takes the frames and the coordinate reads. */
    cal_capture = 1;
    receive(mt, sizeof(mt));
    CHECK(!mouse && keys == 2);
    CHECK(control(RDCHCTL_TOUCH_812, 0, 0, reply, sizeof(reply)) == SER_ERROR_BUSY);
    cal_capture = 0;
    receive(mt, sizeof(mt));
    CHECK(!control(RDCHCTL_TOUCH_812, 0, 0, reply, sizeof(reply)));
    memcpy(&touch, reply + SER_HEADER_SIZE, sizeof(touch));
    CHECK(touch.n == 1 && !(touch.flags & TWI_CALIB) && mouse);
    CHECK(touch.p[0].x == 0 && touch.p[0].y == 65535);
    CHECK(!control(RDCHCTL_TOUCH_811, TWC_MARK, 0, reply, sizeof(reply)));
    CHECK(strstr(log_text, "test window ready") != NULL);
    invert = 1;
    setting = "COM3 19200 penmount";
    CHECK(!control(RDCHCTL_TOUCH_811, TWC_RELOAD, 0, reply, sizeof(reply)));
    CHECK(!control(RDCHCTL_TOUCH_813, 0, 0, reply, sizeof(reply)));
    memcpy(&cfg, reply + SER_HEADER_SIZE, sizeof(cfg));
    CHECK(port_no == 3 && baud == 19200 && evidence.fw1 == TW_SER_PENMOUNT);
    CHECK(cfg.magic == TW_MAGIC && cfg.op == TWC_GETCFG && tw_config_get(&cfg.cfg, "InvertX") &&
          tw_config_get(&cfg.cfg, "ZoomCtrlHold") == 1500);
    sertouch_stop();
    CHECK(!notify);
}

static void timed_retry_tests(void)
{
    unsigned i;
    fail_open = 1;
    start("COM4 elo");
    CHECK(opens == 1 && (refusal_flags & RDCH_RF_F_RETRYING));
    now = 1999;
    sertouch_event();
    CHECK(opens == 1);
    now = 2000;
    sertouch_event();
    CHECK(opens == 2 && !notify);
    fail_open = 0;
    now = 4000;
    sertouch_event();
    CHECK(opens == 3 && notify && !reason);

    fail_open = 1;
    now = 0xfffffff0UL;
    start("COM4 elo");
    for (i = 1; i <= 30; ++i) {
        now += 2000;
        sertouch_event();
    }
    CHECK(opens == 33 && reason == 55 && !(refusal_flags & RDCH_RF_F_RETRYING));
    now += 2000;
    sertouch_event();
    sertouch_open(0, 0, 0, 1, 0);
    CHECK(opens == 33 && !notify);

    start(NULL);
    now += 2000;
    sertouch_event();
    CHECK(opens == 33);
    start("COM4 elo");
    sertouch_open(0, 0, 1, 1, 0);
    now += 2000;
    sertouch_event();
    CHECK(opens == 34 && reason == 2 && !(refusal_flags & RDCH_RF_F_RETRYING));
    start("COM1 elo");
    sertouch_open(OPT_DEBUG | OPT_COM1, 0, 0, 1, 0);
    now += 2000;
    sertouch_event();
    CHECK(opens == 35 && reason == 56 && !(refusal_flags & RDCH_RF_F_RETRYING));
    CHECK(!strcmp((const char *)refusal_bytes + RDCH_RF_TEXT,
                  "serial touch would use the debug copy port"));
}

static void full_drain_tests(void)
{
    static const unsigned char full[512] = {0};
    unsigned i, old_closes, before;

    start("COM4 elo");
    old_closes = closes;
    last_error = 6;
    for (i = 0; i < 3; ++i) {
        fail_ack = 1;
        sertouch_event();
        CHECK(serial.port && closes == old_closes);
        fail_ack = 0;
        before = reads;
        receive(full, sizeof(full));
        CHECK(reads == before + 8);
    }
    fail_ack = 1;
    sertouch_event();
    CHECK(serial.port && closes == old_closes);
    sertouch_event();
    CHECK(serial.port && closes == old_closes);
    sertouch_event();
    CHECK(!serial.port && closes == old_closes + 1);
}

static void lost_port_tests(void)
{
    unsigned stops;

    start("COM4 elo");
    CHECK(status_starts == 1 && status_served);
    stops = status_stops;
    fail_read = 1;
    last_error = (u32)-10;
    sertouch_event();
    CHECK(closes == 1 && !notify && reason == 55 && status == last_error &&
          (refusal_flags & RDCH_RF_F_RETRYING));
    CHECK(!sertouch_serving() && !status_served && status_stops > stops);
    CHECK(strstr(log_text, "COM4: VCOMM read failed (error -10)") != NULL);
    fail_read = 0;
    now += 2000;
    sertouch_event();
    CHECK(opens == 2 && notify && !reason && status_starts == 2 && status_served);
    fail_read = 1;
    last_error = 6;
    sertouch_event();
    fail_read = 0;
    sertouch_event(); /* A successful empty drain breaks the failure streak. */
    fail_read = 1;
    receive(elo, sizeof(elo));
    CHECK(notify && closes == 1);
    now += 2000;
    receive(elo, sizeof(elo));
    CHECK(notify && closes == 1);
    now += 2000;
    receive(elo, sizeof(elo));
    CHECK(!notify && closes == 2 && reason == 55 && (refusal_flags & RDCH_RF_F_RETRYING));
}

static void serving_tests(void)
{
    unsigned char reply[SER_HEADER_SIZE + sizeof(struct tw_info)];

    fail_open = 1;
    start("COM4 elo");
    CHECK(!sertouch_serving());
    CHECK(control(RDCHCTL_TOUCH_810, 0, 0, reply, sizeof(reply)) == 21);
    fail_open = 0;
    now = 2000;
    sertouch_event();
    CHECK(sertouch_serving());
    CHECK(!control(RDCHCTL_TOUCH_810, 0, 0, reply, sizeof(reply)));

    fail_open = 1;
    start("COM4 elo");
    now += 60000;
    sertouch_event();
    CHECK(!sertouch_due(now) && !(refusal_flags & RDCH_RF_F_RETRYING));
    CHECK(!sertouch_serving());
    CHECK(control(RDCHCTL_TOUCH_810, 0, 0, reply, sizeof(reply)) == 21);
}

static void stop_failure_tests(int remove_failure)
{
    TOUCH_STATE *engine;
    struct tw_out ctrl = {0};
    void *host;
    unsigned char reply[SER_HEADER_SIZE + sizeof(struct tw_info)];

    start("COM4 elo");
    host = serial.host;
    /* Seed the held modifier a single-contact serial packet cannot create. */
    engine = (TOUCH_STATE *)TouchHostEngine(host);
    ctrl.keys = engine->keys = TW_KEY_CTRL;
    engine->emit(engine->ctx, &ctrl);
    CHECK(scan_count == 1 && scan_bytes[0] == 0x1d);
    fail_remove = remove_failure;
    fail_close = !remove_failure;
    sertouch_stop();
    CHECK(serial.port == 0x12345678UL && serial.host == host);
    CHECK(!!notify == remove_failure && removes == 1 &&
          close_attempts == (unsigned)!remove_failure && !closes);
    CHECK(scan_count == 2 && scan_bytes[1] == 0x9d);
    CHECK(!sertouch_serving());
    CHECK(control(RDCHCTL_TOUCH_810, 0, 0, reply, sizeof(reply)) == 21);

    fail_remove = fail_close = 0;
    sertouch_stop();
    CHECK(!serial.port && !serial.host && !notify);
    CHECK(removes == 1U + remove_failure && close_attempts == 2U - remove_failure && closes == 1);
    CHECK(evidence.state == RDCH_STATE_STOPPED);
    CHECK(scan_count == 2 && scan_bytes[1] == 0x9d);
}

static void stop_log_tests(void)
{
    const char *message = "COM4: VCOMM close failed (error 6)";
    const char *first;
    int once;

    start("COM4 elo");
    fail_close = 1;
    CHECK(!sertouch_stop());
    CHECK(!sertouch_stop());
    first = strstr(log_text, message);
    once = first && !strstr(first + strlen(message), message);
    fail_close = 0;
    CHECK(sertouch_stop());

    log_text[0] = 0;
    start("COM4 elo");
    fail_close = 1;
    CHECK(!sertouch_stop());
    CHECK(strstr(log_text, message) != NULL);
    fail_close = 0;
    CHECK(sertouch_stop());
    CHECK(once);
}

static void stalled_retry_tests(void)
{
    start("COM4 elo");
    fail_read = fail_remove = fail_close = 1;
    last_error = (u32)-10;
    sertouch_event();
    now = 59999;
    sertouch_event();
    CHECK(refusal_flags & RDCH_RF_F_RETRYING);
    now = 60000;
    CHECK(sertouch_due(now));
    sertouch_event();
    CHECK(serial.port && serial.host && notify && !closes && opens == 1);
    CHECK(reason == 55 && !(refusal_flags & RDCH_RF_F_RETRYING));
    CHECK(waited == 60000 && wait_limit == 60000 && status == last_error);
    fail_remove = fail_close = 0;
    now += 2000;
    sertouch_event();
    CHECK(!serial.port && !serial.host && !notify && closes == 1 && opens == 1);
}

static void short_command_tests(void)
{
    u8 in[SER_HEADER_SIZE] = {0}, reply[SER_HEADER_SIZE];
    u32 written = 99;
    rdch_put32(in, SER_HEADER_SIZE);
    rdch_put32(in + 4, SER_HEADER_VERSION);
    CHECK(sertouch_control(RDCHCTL_TOUCH_811, in, sizeof(in),
                           reply, sizeof(reply), &written, 0) == 87 && written == 0);
    CHECK(sertouch_control(RDCHCTL_TOUCH_811, in, sizeof(in),
                           NULL, 0, &written, 0) == 87 && written == 0);
    start("COM4 elo");
    CHECK(sertouch_control(RDCHCTL_TOUCH_811, in, sizeof(in),
                           reply, sizeof(reply), &written, 0) == 87 && written == 0);
    CHECK(sertouch_control(RDCHCTL_TOUCH_811, in, sizeof(in),
                           NULL, 0, &written, 0) == 87 && written == 0);
}

static void refusal_tests(const char *fixture)
{
    if (!strcmp(fixture, "legacy-refusal")) {
        setting = "COM4 elo";
        sertouch_init();
        sertouch_open(0, 0, 1, 1, 0);
        CHECK(reason == 2 && step == 2 && detail == 0);
        CHECK(!strcmp((const char *)refusal_bytes + RDCH_RF_TEXT, "served by another driver"));
    } else if (!strcmp(fixture, "alloc-refusal")) {
        fail_alloc = 1;
        start("COM4 elo");
        CHECK(!opens && reason == 63 && step == 11 && detail == 0);
        CHECK(!strcmp((const char *)refusal_bytes + RDCH_RF_TEXT, "no memory"));
    } else {
        fail_open = 1;
        start("COM4 elo");
        now = 60500;
        sertouch_event();
        CHECK(reason == 55 && waited == 60500 && wait_limit == 60000);
        CHECK(!strcmp((const char *)refusal_bytes + RDCH_RF_TEXT,
                      "serial touch port could not be opened, configured or read"));
    }
}

static void line_error_tests(const char *fixture)
{
    unsigned i;
    start("COM4 elo");
    line_read_fails = strstr(fixture, "-false") != NULL;
    line_persistent = strstr(fixture, "persistent") != NULL;
    clear_fails = strstr(fixture, "clear-fails") != NULL;
    if (line_persistent || clear_fails) {
        line_latched = 1;
        for (i = 0; i < 2; ++i) {
            sertouch_event();
            CHECK(!closes && notify);
        }
        sertouch_event();
        CHECK(closes == 1 && !notify && reason == 55 &&
              clears == (clear_fails ? 3U : 6U));
        now += 2000;
        clear_fails = line_latched = line_persistent = 0;
        sertouch_event();
        CHECK(opens == 2 && notify && !reason);
    } else {
        unsigned before;
        receive(elo, 4);
        CHECK(serial.decoder.n && !mouse);
        before = clears;
        cal_bad = 0;
        line_latched = 1;
        log_head.level = RDCH_LEVEL_DIAG;
        receive(elo, sizeof(elo));
        CHECK(mouse == 1 && !serial.decoder.n && x > 16000 && x < 17000);
        CHECK(closes == 0 && opens == 1 && clears == before + 2 && !serial.read_failures);
        CHECK(strstr(log_text, "COM4: VCOMM line error 00000008") != NULL);
        CHECK(cal_bad == 1); /* a running stream check starts over */
        /* While a check counts, bytes read beside an overrun are dropped. */
        cal_checking = line_buffered = 1;
        cal_bad = 0;
        i = serial.decoder.good;
        receive(elo, sizeof(elo));
        CHECK(serial.decoder.good == i && cal_bad == 1 && !serial.decoder.n);
        receive(elo, sizeof(elo));
        CHECK(serial.decoder.good == i + 1 && cal_bad == 1);
        cal_checking = 0;
    }
}

static void reload_close_tests(const char *fixture)
{
    u8 reply[SER_HEADER_SIZE];
    int blocked = !strcmp(fixture, "reload-blocked");
    int replacement = !strcmp(fixture, "reload-port");
    start("COM4 elo");
    if (blocked) sertouch_open(OPT_COM1, 0, 0, 1, 0);
    setting = blocked ? "COM1" : replacement ? "COM2" : "";
    fail_close = 1;
    CHECK(!control(RDCHCTL_TOUCH_811, TWC_RELOAD, 0, reply, sizeof(reply)));
    CHECK(close_attempts == 1 && removes == 1 && opens == 1);
    if (replacement)
        CHECK(strstr(log_text, "COM4: VCOMM close failed") != NULL);
    fail_close = 0;
    now += 2000;
    sertouch_event();
    if (replacement)
        CHECK(closes == 1 && opens == 2 && port_no == 2 && evidence.state == RDCH_STATE_SERVED);
    else if (blocked)
        CHECK(closes == 1 && opens == 1 && evidence.state == RDCH_STATE_DECLINED && reason == 56);
    else
        CHECK(closes == 1 && opens == 1 && evidence.state == RDCH_STATE_STOPPED);
}

static void held_input_frame(int pen, int pinch)
{
    struct tw_frame frame = {0};
    unsigned i;

    /* The serial decoder supplies single-contact touchscreen frames. Inject
       pen and pinch frames at its output to exercise the real engine and sink. */
    frame.app = pen ? TW_APP_PEN : TW_APP_TOUCHSCREEN;
    frame.n = pinch ? 2 : 1;
    frame.c[0].id = 1;
    frame.c[1].id = 2;
    frame.c[0].flags = frame.c[1].flags = TW_CF_TIP | TW_CF_RANGE;
    frame.c[0].y = frame.c[1].y = 30000;
    for (i = 0; i <= (pen ? 0U : 10U); ++i) {
        frame.c[0].x = pinch ? 30000 - i * 400 : 10000 + i * 500;
        frame.c[1].x = 34000 + i * 400;
        now += 15;
        TouchHostFrame(serial.host, &frame, now);
    }
}

static void reload_release_tests(int pinch, int deferred)
{
    u8 reply[SER_HEADER_SIZE];

    start("COM4 mtouch");
    held_input_frame(!pinch, pinch);
    if (pinch) CHECK(scan_count == 1 && scan_bytes[0] == 0x1d);
    else CHECK((pressed & TW_BTN_LEFT) && !released);

    touch_disabled = 1;
    fail_close = deferred;
    CHECK(!control(RDCHCTL_TOUCH_811, TWC_RELOAD, 0, reply, sizeof(reply)));
    CHECK(close_attempts == 1 && !sertouch_configured() && !sertouch_serving());
    /* Turning the screen off closes the port, so its Status row goes too. */
    CHECK(!status_served && !status_touching);
    if (pinch) CHECK(scans_at_close == 2 && scan_count == 2 && scan_bytes[1] == 0x9d);
    else CHECK(released_at_close == TW_BTN_LEFT && released == TW_BTN_LEFT);

    CHECK(!!serial.port == deferred && closes == (unsigned)!deferred);
    if (deferred) {
        unsigned pointer_events = mouse, scans = scan_count;
        fail_close = 0;
        now += 2000;
        sertouch_event();
        CHECK(close_attempts == 2 && mouse == pointer_events && scan_count == scans);
    }
    CHECK(closes == 1 && opens == 1 && !serial.port && !serial.host);
}

static void calibration_release_test(void)
{
    u8 reply[SER_HEADER_SIZE + sizeof(struct tw_touch)];
    unsigned pointer_events;

    start("COM4 mtouch");
    CHECK(cal.required && cal.serial && cal.protocol == TW_SER_MTOUCH && cal.baud == 9600);
    CHECK(!strcmp(cal_binding, "SER_COM4_MTOUCH"));
    held_input_frame(0, 0);
    CHECK((pressed & TW_BTN_LEFT) && !released);

    /* The capture's Begin releases held output and then takes the frames. */
    cal_capture = 1;
    cal.ops->release(cal.ctx);
    CHECK(released == TW_BTN_LEFT && serial.port && !close_attempts);
    pointer_events = mouse;
    receive(mt, sizeof(mt));
    CHECK(mouse == pointer_events && cal_frames);
    CHECK(control(RDCHCTL_TOUCH_812, 0, 0, reply, sizeof(reply)) == SER_ERROR_BUSY);
    CHECK(control(RDCHCTL_TOUCH_811, TWC_CALIB_ON, 0, reply, sizeof(reply)) ==
          SER_ERROR_NOT_SUPPORTED);
    CHECK(control(RDCHCTL_TOUCH_811, TWC_CALIB_OFF, 0, reply, sizeof(reply)) ==
          SER_ERROR_NOT_SUPPORTED);
}

/* Without a valid fit the port is read and nothing is delivered. */
static void calibration_required_test(void)
{
    static const u8 lift[] = {0x80, 127, 31, 127, 95};

    cal_gate = 0;
    start("COM4 mtouch");
    receive(mt, sizeof(mt));
    CHECK(serial.decoder.good && cal_frames && !mouse && !pressed);
    now += 60;
    receive(lift, sizeof(lift));
    now += 1000;
    sertouch_tick();
    CHECK(!mouse && !pressed);
    cal_gate = 1;
    receive(mt, sizeof(mt));
    CHECK(mouse);
}

/* Another port is another owner: the unit stops with the old one. */
static void calibration_reload_test(int deferred)
{
    u8 reply[SER_HEADER_SIZE];
    unsigned stops, starts;

    start("COM4 mtouch");
    stops = cal_stops;
    starts = cal_starts;
    setting = "COM2 elo";
    fail_close = deferred;
    CHECK(!control(RDCHCTL_TOUCH_811, TWC_RELOAD, 0, reply, sizeof(reply)));
    CHECK(cal_stops == stops + 1);
    if (deferred) {
        CHECK(!sertouch_serving() && cal_starts == starts);
        fail_close = 0;
        now += 2000;
        sertouch_event();
    }
    CHECK(sertouch_serving() && port_no == 2 && cal_starts == starts + 1);
    CHECK(!cal.rebind && !strcmp(cal_binding, "SER_COM2_ELO"));
}

/* Controller auto: no binding until detection, and none again after a run
 * of bad packets with no good one. */
static void calibration_auto_test(void)
{
    static const u8 lift[] = {0x80, 127, 31, 127, 95};
    u8 noise[5] = {0xc0, 0x80, 0x80, 0x80, 0x80};
    unsigned starts, i;

    start("COM2 auto");
    CHECK(cal.required && cal.serial && !cal.protocol && !cal_binding[0]);
    starts = cal_starts;
    receive(mt, sizeof(mt));
    now += 60;
    receive(lift, sizeof(lift));
    now += 1000;
    sertouch_tick();
    /* The frame that found the controller waits for the binding. */
    CHECK(!mouse);
    port_time = 0;
    receive(mt, sizeof(mt));
    CHECK(serial.decoder.proto == TW_SER_MTOUCH && cal_starts == starts && !mouse);
    port_time = 1;
    now += 2000;
    sertouch_event();
    CHECK(cal_starts == starts + 1 && cal.rebind && cal.protocol == TW_SER_MTOUCH);
    CHECK(!strcmp(cal_binding, "SER_COM2_MTOUCH"));

    /* A lease or a write token keeps the detection. */
    cal_token = 1;
    for (i = 0; i < 100; ++i) receive(noise, sizeof(noise));
    CHECK(cal_bad >= 48 && serial.decoder.proto == TW_SER_MTOUCH && !cal_lost);
    cal_token = 0;
    for (i = 0; i < 100 && serial.decoder.proto != TW_SER_AUTO; ++i)
        receive(noise, sizeof(noise));
    CHECK(serial.decoder.proto == TW_SER_AUTO && cal_lost == 1);
    CHECK(cal.rebind && !cal.protocol && !cal_binding[0]);
}

static void serial_contact_gap_tests(void)
{
    static const u8 lift[] = {0x80, 127, 31, 127, 95};

    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    now += 1000;
    receive(mt, sizeof(mt));
    sertouch_tick();
    now += 60;
    receive(lift, sizeof(lift));
    now += 100;
    sertouch_tick();
    CHECK(!(pressed & TW_BTN_RIGHT));

    /* A packet given up after the idle time restarts a running stream check. */
    start("COM2 mtouch");
    cal_bad = 0;
    receive(mt, 2);
    CHECK(serial.decoder.n && !cal_bad);
    now += 300;
    receive(mt, sizeof(mt));
    CHECK(cal_bad == 1);

    /* The rest of a packet that came in time, read by a late event, is no gap:
     * neither the packet nor the touch is given up. */
    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    receive(mt, 2);
    {
        unsigned good = serial.decoder.good, lifts = status_lifts;
        cal_bad = 0;
        bytes = mt + 2;
        count = sizeof(mt) - 2;
        notify(0x12345678UL, 0, 4, 1);
        now += 1000;
        sertouch_event();
        CHECK(!count && serial.decoder.good == good + 1 && !cal_bad && status_lifts == lifts);
    }

    /* Input the port held when a stream check started is not decoded. */
    start("COM4 elo");
    {
        static unsigned char queued[3 * sizeof(elo)];
        unsigned good, k;
        for (k = 0; k < 3; ++k) memcpy(queued + k * sizeof(elo), elo, sizeof(elo));
        receive(elo, sizeof(elo));
        good = serial.decoder.good;
        bytes = queued;
        count = line_holds = sizeof(queued);
        notify(0x12345678UL, 0, 4, 1);
        cal_fenced = 0;
        cal.ops->fence(cal.ctx);
        sertouch_event();
        line_holds = 0;
        /* The event that drops the last old byte yields: the check waits for
         * the one that reads what came since. */
        CHECK(!count && serial.decoder.good == good && !cal_fenced);
        sertouch_event();
        CHECK(cal_fenced == 1);
        receive(elo, sizeof(elo));
        CHECK(serial.decoder.good == good + 1);

        /* With nothing announced there is nothing to drop, however late the
         * event that reads what comes next. */
        good = serial.decoder.good;
        cal.ops->fence(cal.ctx);
        bytes = queued;
        count = line_holds = sizeof(queued);
        notify(0x12345678UL, 0, 4, 1);
        sertouch_event();
        line_holds = 0;
        CHECK(!count && serial.decoder.good == good + 3);
    }
}

static void silent_contact_tests(void)
{
    struct tw_touch touch;
    u8 reply[SER_HEADER_SIZE + sizeof(touch)];
    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    now += 250;
    sertouch_tick();
    CHECK(!control(RDCHCTL_TOUCH_812, 0, 0, reply, sizeof(reply)));
    memcpy(&touch, reply + SER_HEADER_SIZE, sizeof(touch));
    CHECK(touch.n == 1);
    ++now;
    sertouch_tick();
    CHECK(!control(RDCHCTL_TOUCH_812, 0, 0, reply, sizeof(reply)));
    memcpy(&touch, reply + SER_HEADER_SIZE, sizeof(touch));
    CHECK(!touch.n);
    now += 1500;
    sertouch_tick();
    CHECK(!(pressed & TW_BTN_RIGHT));
}

/* An event that comes late has the rest of a drag to read. */
static void late_event_tests(void)
{
    static const u8 drag[] = {0xe0, 0x80, 0x60, 0, 0xe0, 0x90, 0x60, 0};
    unsigned queued;

    start("COM2 elo4b");
    receive(drag, sizeof(drag));
    CHECK(status_touching);
    now += 400;
    receive(drag, sizeof(drag));
    CHECK(status_touching && !status_lifts);
    /* the poll tick comes before the event */
    now += 400;
    queued = events;
    tick_only();
    CHECK(status_touching && events == queued + 1);
    receive(drag, sizeof(drag));
    CHECK(status_touching && !status_lifts);
    /* half a report is no silence either */
    now += 400;
    receive(drag, 2);
    CHECK(status_touching && !status_lifts);
    receive(drag + 2, 2);
    CHECK(status_touching && !serial.decoder.n);
    /* the other half comes late: before the tick, or behind it */
    now += 200;
    receive(drag, 2);
    now += 400;
    receive(drag + 2, 6);
    CHECK(status_touching && !status_lifts && !serial.decoder.n && serial.last_contact == now);
    receive(drag, 2);
    now += 400;
    queued = events;
    tick_only();
    CHECK(serial.decoder.n == 2 && events == queued + 1);
    receive(drag + 2, 2);
    CHECK(status_touching && !status_lifts && !serial.decoder.n && serial.last_contact == now);
    /* a report reaches the driver behind the read that found none */
    now += 251;
    line_holds = 4;
    sertouch_event();
    CHECK(status_touching && !status_lifts);
    line_holds = 0;
    receive(drag, sizeof(drag));
    CHECK(status_touching && !status_lifts);
    /* the idle time runs out between the look at the queue and the reading of the clock */
    now += 249;
    clear_takes = 5;
    sertouch_event();
    clear_takes = 0;
    CHECK(status_touching && !status_lifts);
    receive(drag, sizeof(drag));
    CHECK(status_touching && !status_lifts);
    /* silence */
    now += 250;
    sertouch_tick();
    CHECK(status_touching);
    ++now;
    sertouch_tick();
    CHECK(!status_touching && status_lifts == 1);
    /* a half that never gets its rest is dropped, with and without a touch */
    receive(drag, 2);
    now += 251;
    sertouch_tick();
    CHECK(!serial.decoder.n && !status_touching);
    receive(drag, 6);
    CHECK(status_touching && serial.decoder.n == 2);
    now += 251;
    sertouch_tick();
    CHECK(!serial.decoder.n && !status_touching && status_lifts == 2);
}

static void noisy_contact_tests(void)
{
    static const u8 noise[] = {0};
    struct tw_touch touch;
    u8 reply[SER_HEADER_SIZE + sizeof(touch)];
    unsigned i;

    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    for (i = 0; i < 3; ++i) {
        now += 100;
        receive(noise, sizeof(noise));
        sertouch_tick();
    }
    CHECK(!control(RDCHCTL_TOUCH_812, 0, 0, reply, sizeof(reply)));
    memcpy(&touch, reply + SER_HEADER_SIZE, sizeof(touch));
    CHECK(!touch.n);
    for (; i < 20; ++i) {
        now += 100;
        receive(noise, sizeof(noise));
        sertouch_tick();
    }
    now += 251;
    sertouch_tick();
    CHECK(!(pressed & TW_BTN_RIGHT));
}

static void core_start_tests(void)
{
    core_started = 0;
    start("COM4 elo");
    sertouch_event();
    CHECK(!opens && !notify);
    core_started = 1;
    sertouch_event();
    CHECK(opens == 1 && notify);
}

static void expired_options_tests(void)
{
    unsigned attempts;

    fail_open = 1;
    start("COM1 elo");
    now += 60000;
    sertouch_event();
    attempts = opens;
    CHECK(serial.expired && reason == 55);
    sertouch_open(0, 0, 0, 0, 0);
    CHECK(serial.options_waiting && !sertouch_serving());
    fail_open = 0;
    now += 2000;
    sertouch_open(0, 0, 0, 1, 0);
    CHECK(serial.expired && opens == attempts && reason == 55);
    sertouch_open(0, 0, 0, 1, 1);
    CHECK(opens == attempts);
    sertouch_open(0, OPT_COM1, 0, 1, 1);
    CHECK(reason == 56);
    sertouch_open(0, 0, 0, 0, 1);
    CHECK(!sertouch_serving() && opens == attempts);
    now += 2000;
    sertouch_open(0, 0, 0, 1, 0);
    CHECK(opens == attempts + 1 && sertouch_serving());
    sertouch_stop();
    fail_open = 1;
    sertouch_open(0, 0, 0, 1, 0);
    now += 60000;
    sertouch_event();
    CHECK(serial.expired);
    fail_open = 0;
    setting = "COM2 elo";
    sertouch_reload();
    CHECK(sertouch_serving() && port_no == 2 && !serial.expired);
}

static void vcomm_refusal_after_options_timeout(void)
{
    unsigned attempts;

    fail_open = 1;
    start("COM1 elo");
    now += 60500;
    sertouch_event();
    attempts = opens;
    CHECK(serial.expired && status == (u32)-2 && waited == 60500);
    sertouch_open(0, 0, 0, 0, 0);
    now += 61000;
    CHECK(sertouch_expire_options_wait());
    CHECK(reason == 55 && !status && waited == 61000 && detail == 1);
    fail_open = 0;
    sertouch_open(0, 0, 0, 1, 1);
    CHECK(!sertouch_serving() && opens == attempts && !serial.options_waiting);
    CHECK(reason == 55 && status == (u32)-2 && waited == 60500 &&
          wait_limit == 60000 && detail == 1 && !(refusal_flags & RDCH_RF_F_RETRYING));
}

static void memory_refusal_after_options_timeout(void)
{
    fail_alloc = 1;
    start("COM1 elo");
    CHECK(serial.expired && !opens && reason == RDCH_REASON_NO_MEMORY && step == 11);
    sertouch_open(0, 0, 0, 0, 0);
    now += 61000;
    CHECK(sertouch_expire_options_wait() && reason == 55);
    fail_alloc = 0;
    sertouch_open(0, 0, 0, 1, 1);
    CHECK(!sertouch_serving() && !opens);
    CHECK(reason == RDCH_REASON_NO_MEMORY && step == 11);
}

static void suspended_setup_test(void)
{
    static const u8 tap[] = {0xc0, 127, 31, 127, 95, 0x80, 127, 31, 127, 95};

    suspend_on_setup = 1;
    start("COM2 mtouch");
    CHECK(!core_started && !notify);
    bytes = tap;
    count = sizeof(tap);
    core_started = 1;
    sertouch_event();
    CHECK(!count && !mouse);
    receive(mt, sizeof(mt));
    now += 60;
    receive(tap + sizeof(mt), sizeof(mt));
    CHECK(pressed & TW_BTN_LEFT);
}

static void auto_taps_test(int broken)
{
    static const u8 lift[] = {0x80, 127, 31, 127, 95};

    start("COM2 auto");
    receive(mt, sizeof(mt));
    now += 60;
    receive(lift, sizeof(lift));
    CHECK(serial.decoder.proto == TW_SER_AUTO && !mouse);
    now += 500;
    sertouch_tick();
    if (broken) receive(mt, 2); /* Abandoned when the next packet starts. */
    now += 500;
    sertouch_tick();
    if (broken) {
        receive(mt, sizeof(mt));
        now += 60;
        receive(lift, sizeof(lift));
        CHECK(serial.decoder.proto == TW_SER_AUTO);
        now += 1000;
        sertouch_tick();
    }
    receive(mt, 2);
    now += 300; /* The rest of this packet still belongs to the detector. */
    sertouch_tick();
    receive(mt + 2, sizeof(mt) - 2);
    CHECK(serial.decoder.proto == TW_SER_MTOUCH);
    receive(lift, sizeof(lift));
    now += 1000;
    sertouch_tick();
    receive(mt, sizeof(mt));
    now += 60;
    receive(lift, sizeof(lift));
    CHECK(pressed & TW_BTN_LEFT);
}

/* A stored fit of one controller on auto: bound from the start, named by its
 * first touching packet, so a first short tap clicks. */
static void auto_remembered_test(void)
{
    static const u8 lift[] = {0x80, 127, 31, 127, 95};
    unsigned starts;

    cal_stored = 1U << TW_SER_MTOUCH;
    start("COM2 auto");
    CHECK(cal.protocol == TW_SER_MTOUCH && !strcmp(cal_binding, "SER_COM2_MTOUCH"));
    starts = cal_starts;
    receive(mt, sizeof(mt));
    CHECK(serial.decoder.proto == TW_SER_AUTO);
    now += 10;
    receive(mt, sizeof(mt));
    CHECK(serial.decoder.proto == TW_SER_MTOUCH);
    now += 60;
    receive(lift, sizeof(lift));
    now += 1000;
    sertouch_tick();
    sertouch_event();
    CHECK((pressed & TW_BTN_LEFT) && cal_starts == starts);

    /* Another controller than the one stored is still found. */
    cal_stored = 1U << TW_SER_ELO;
    start("COM2 auto");
    CHECK(cal.protocol == TW_SER_ELO);
    starts = cal_starts;
    receive(mt, sizeof(mt));
    receive(mt, sizeof(mt));
    receive(mt, sizeof(mt));
    CHECK(serial.decoder.proto == TW_SER_MTOUCH);
    now += 2000;
    sertouch_event();
    CHECK(cal_starts == starts + 1 && !strcmp(cal_binding, "SER_COM2_MTOUCH"));
    cal_stored = 0;
}

static void deferred_refusal_tests(void)
{
    start("COM1 elo");
    fail_close = 1;
    sertouch_open(0, OPT_COM1, 0, 1, 0);
    CHECK(serial.closing && evidence.state == RDCH_STATE_DECLINED && evidence.reason == 56);
    fail_close = 0;
    now += 2000;
    sertouch_event();
    CHECK(!serial.port && evidence.state == RDCH_STATE_DECLINED && evidence.reason == 56);
    sertouch_open(0, 0, 0, 1, 0);
    CHECK(sertouch_serving());
    fail_close = 1;
    CHECK(!sertouch_stop());
    fail_close = 0;
    now += 2000;
    sertouch_event();
    CHECK(!serial.port && evidence.state == RDCH_STATE_STOPPED && !evidence.reason);
}

static void suspended_backlog_tests(int partial)
{
    static const u8 tap[] = {0xc0, 127, 31, 127, 95, 0x80, 127, 31, 127, 95};

    start("COM2 mtouch");
    cal_bad = 0;
    sertouch_owe_release();
    CHECK(cal_bad == 1); /* a running stream check starts over */
    sertouch_release();
    core_started = 0;
    bytes = tap;
    count = partial ? 3 : sizeof(tap);
    sertouch_event();
    CHECK(count == (partial ? 3 : sizeof(tap)) && !mouse);
    core_started = 1;
    sertouch_event();
    CHECK(!count && !mouse && !serial.decoder.n);
    CHECK(!sertouch_due(now + 1999) && sertouch_due(now + 2000));
    receive(mt, sizeof(mt));
    now += 60;
    receive(tap + sizeof(mt), sizeof(mt));
    CHECK(pressed & TW_BTN_LEFT);
    now += 500;
    sertouch_tick();
    CHECK(released & TW_BTN_LEFT);
}

static void suspended_full_queue_test(void)
{
    static const u8 tap[] = {0xc0, 127, 31, 127, 95, 0x80, 127, 31, 127, 95};
    u8 backlog[sizeof(serial.rx) + sizeof(tap)];

    start("COM2 mtouch");
    memset(backlog, 0, sizeof(backlog));
    memcpy(backlog, tap, sizeof(tap));
    memcpy(backlog + sizeof(serial.rx), tap, sizeof(tap));
    fail_ack = 1;
    sertouch_event();
    sertouch_event();
    CHECK(serial.port && serial.read_failures == 2);
    fail_ack = 0;
    sertouch_owe_release();
    sertouch_release();
    bytes = backlog;
    count = sizeof(backlog);
    sertouch_event();
    CHECK(count == sizeof(tap) && !mouse && !serial.decoder.n);
    /* The discarded backlog was read without an error. */
    fail_ack = 1;
    sertouch_event();
    CHECK(serial.port && serial.read_failures == 1);
    fail_ack = 0;
    sertouch_event();
    CHECK(!count && (pressed & TW_BTN_LEFT));
}

static void reload_without_port_tests(void)
{
    u8 reply[SER_HEADER_SIZE + sizeof(struct tw_cmd)];

    start("COM2");
    touch_disabled = 1;
    CHECK(!control(RDCHCTL_TOUCH_811, TWC_RELOAD, 0, reply, sizeof(reply)));
    CHECK(!serial.port);
    touch_disabled = 0;
    CHECK(control(RDCHCTL_TOUCH_811, TWC_RELOAD, 0, reply, sizeof(reply)) == 21);
    CHECK(!serial.port);

    start("COM2");
    setting = "";
    CHECK(!control(RDCHCTL_TOUCH_811, TWC_RELOAD, 0, reply, sizeof(reply)));
    CHECK(!serial.port);
    setting = "COM1";
    CHECK(control(RDCHCTL_TOUCH_811, TWC_RELOAD, 0, reply, sizeof(reply)) == 21);
    CHECK(!serial.port);
}

static void interrupted_drain(int where)
{
    unsigned old_clears;

    start("COM2 mtouch");
    suspend_in_ack = where == 0;
    suspend_in_read = where == 1 || where == 2;
    suspend_in_clear = where == 3;
    if (where == 1) {
        bytes = stale_tap;
        count = sizeof(stale_tap);
    }
    old_clears = clears;
    sertouch_event();
    CHECK(!core_started && !mouse && count == sizeof(stale_tap));
    CHECK(reads == (where != 0) && clears == old_clears + (where == 3));
    core_started = 1;
    sertouch_release();
    sertouch_event();
    CHECK(!mouse && !count && !serial.stale_bytes);
    receive(stale_tap, sizeof(stale_tap));
    CHECK(pressed & TW_BTN_LEFT);
}

static void interrupted_close(void)
{
    start("COM2 mtouch");
    fail_remove = 1;
    setting = "COM3 mtouch";
    sertouch_reload();
    CHECK(serial.closing && notify && !close_attempts);
    fail_remove = 0;
    suspend_in_remove = 1;
    now += 2000;
    sertouch_event();
    CHECK(!core_started && serial.closing && !notify && !close_attempts);
    core_started = 1;
    sertouch_event();
    CHECK(!serial.closing && notify && close_attempts == 1 && removes == 2 && port_no == 3);
}

static void delayed_open_failure(void)
{
    fail_open = 1;
    open_delay = 60000;
    start("COM2 mtouch");
    CHECK(opens == 1 && now == 60000 && serial.retry_start == now);
    fail_open = 0;
    open_delay = 0;
    now += 1999;
    sertouch_event();
    CHECK(opens == 1);
    ++now;
    sertouch_event();
    CHECK(opens == 2 && sertouch_serving());
}

static void delayed_read(void)
{
    start("COM2 mtouch");
    read_delay = 300;
    receive(mt, sizeof(mt));
    CHECK(serial.last_byte == now - read_delay && serial.last_io == now);
    CHECK(!serial.decoder.down);
}

static void delayed_loss_close(void)
{
    start("COM2 mtouch");
    fail_read = 1;
    last_error = (u32)-10;
    close_delay = 60000;
    sertouch_event();
    CHECK(closes == 1 && now == 60000 && serial.last_io == now);
    fail_read = 0;
    sertouch_event();
    CHECK(serial.expired && opens == 1 && waited == 60000);
    now += 2000;
    sertouch_event();
    CHECK(opens == 1);
}

static void frame_log_interrupts(void)
{
    start("COM2 mtouch");
    log_head.level = RDCH_LEVEL_DIAG;
    receive(mt, sizeof(mt));
    CHECK(strstr(log_text, "packet") != NULL);
}

static void suspend_in_packet_log(void)
{
    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    now += 60;
    log_head.level = RDCH_LEVEL_DIAG;
    suspend_on_packet = 1;
    receive(stale_tap + sizeof(mt), sizeof(mt));
    CHECK(!suspend_on_packet && strstr(log_text, "packet") != NULL);
    CHECK(!(pressed & TW_BTN_LEFT));
}

static void loss_remove_failure(int both)
{
    start("COM2 mtouch");
    fail_read = fail_remove = 1;
    fail_close = both;
    last_error = SER_IE_NOPEN;
    sertouch_event();
    CHECK(removes == 1 && close_attempts == 1);
    if (both) {
        CHECK(serial.port && serial.host && serial.notified && notify && serial.closing);
        now += 2000;
        sertouch_event();
        CHECK(removes == 2 && close_attempts == 2 && !closes && opens == 1);
    } else {
        CHECK(!serial.port && !serial.notified && !notify && closes == 1);
        fail_read = 0;
        now += 2000;
        sertouch_event();
        CHECK(opens == 2 && sertouch_serving());
    }
}

static void deferred_loss_delay(void)
{
    start("COM2 mtouch");
    fail_read = fail_close = 1;
    last_error = SER_IE_NOPEN;
    sertouch_event();
    CHECK(serial.closing && close_attempts == 1 && serial.retry_start == now);
    fail_read = fail_close = 0;
    close_delay = 300;
    now += 2000;
    sertouch_event();
    CHECK(closes == 1 && now == 2300 && serial.retry_start == 0 && opens == 1);
    now += 1999;
    sertouch_event();
    CHECK(opens == 1);
    ++now;
    sertouch_event();
    CHECK(opens == 2 && sertouch_serving());
}

static void delayed_options_wait(void)
{
    start("COM1 mtouch");
    close_delay = 60000;
    sertouch_open(0, 0, 0, 0, 0);
    CHECK(now == 60000 && !sertouch_options_due() && !sertouch_expire_options_wait());
    now += 1999;
    CHECK(!sertouch_options_due());
    ++now;
    CHECK(sertouch_options_due() && !sertouch_expire_options_wait());
    /* A fresh lookup can establish known-free COM1 after PLAT disappears. */
    sertouch_open(0, 0, 0, 1, 0);
    CHECK(sertouch_serving() && opens == 2 && !serial.options_waiting);
}

static void interrupted_failure(void)
{
    start("COM2 mtouch");
    fail_ack = suspend_in_ack = 1;
    sertouch_event();
    CHECK(!serial.read_failures && serial.port && !reason);
    core_started = 1;
    last_error = (u32)-3;
    suspend_in_error = 1;
    sertouch_event();
    CHECK(serial.closing && reason == 55 && status == last_error);
}

static void interrupted_port_loss(int ack)
{
    unsigned original_closes, original_clears;

    start("COM2 mtouch");
    original_closes = closes;
    original_clears = clears;
    if (ack) lose_in_ack = suspend_in_ack = 1;
    else lose_in_read = suspend_in_read = 1;
    sertouch_event();
    CHECK(!core_started && !reason && !serial.retrying && serial.port &&
          closes == original_closes && clears == original_clears);
    core_started = 1;
    now += 500;
    sertouch_event();
    CHECK(reason == 55 && status == last_error && serial.retrying && serial.retry_start == now &&
          (refusal_flags & RDCH_RF_F_RETRYING) && closes == original_closes + 1);
}

static void status_after_suspend(void)
{
    u8 reply[SER_HEADER_SIZE + sizeof(struct tw_touch)];
    struct tw_info info;
    struct tw_touch touch;

    start("COM2 mtouch");
    receive(mt, sizeof(mt));
    CHECK(!control(RDCHCTL_TOUCH_810, 0, 0, reply, sizeof(reply)));
    memcpy(&info, reply + SER_HEADER_SIZE, sizeof(info));
    CHECK(info.rawdown);
    core_started = 0;
    sertouch_owe_release();
    sertouch_release();
    core_started = 1;
    CHECK(!control(RDCHCTL_TOUCH_812, 0, 0, reply, sizeof(reply)));
    memcpy(&touch, reply + SER_HEADER_SIZE, sizeof(touch));
    CHECK(!touch.n);
    CHECK(!control(RDCHCTL_TOUCH_810, 0, 0, reply, sizeof(reply)));
    memcpy(&info, reply + SER_HEADER_SIZE, sizeof(info));
    CHECK(!info.rawdown);
}

/* Outside application time every step on the port stays owed. */
static void port_wait_tests(void)
{
    static const u8 moved[] = {0xc0, 127, 60, 127, 95};

    port_time = 0;
    setting = "COM2 mtouch";
    sertouch_init();
    sertouch_open(0, 0, 0, 1, 0);
    CHECK(!opens && !serial.port && !reason && port_requests == 1 && !sertouch_port_held());
    CHECK(!sertouch_due(now + 60000));
    sertouch_event();
    CHECK(!opens && !reason);
    port_time = 1;
    CHECK(sertouch_due(now));
    sertouch_event();
    CHECK(opens == 1 && sertouch_serving() && sertouch_port_held());

    /* Reading needs no application time. */
    port_time = 0;
    receive(mt, sizeof(mt));
    now += 60;
    receive(moved, sizeof(moved));
    CHECK((pressed & TW_BTN_LEFT) && !(released & TW_BTN_LEFT));

    /* A changed setting releases the contact at once and closes later. */
    setting = "COM5 mtouch";
    sertouch_reload();
    CHECK((released & TW_BTN_LEFT) && serial.port && serial.closing == SER_CLOSE_DUE);
    CHECK(!removes && !close_attempts && opens == 1);
    CHECK(strstr(log_text, "failed") == NULL);
    port_time = 1;
    sertouch_event();
    CHECK(closes == 1 && opens == 2 && port_no == 5 && sertouch_serving());

    port_time = 0;
    CHECK(!sertouch_stop() && serial.port && closes == 1);
    CHECK(strstr(log_text, "failed") == NULL);
    port_time = 1;
    CHECK(sertouch_stop() && closes == 2 && !sertouch_port_held());
}

static void port_loss_wait(void)
{
    start("COM2 mtouch");
    port_time = 0;
    fail_read = 1;
    last_error = SER_IE_NOPEN;
    sertouch_event();
    CHECK(serial.closing && !close_attempts && reason == 55 && serial.retrying);
    /* The retry window ends without application time. */
    now += 60000;
    CHECK(sertouch_due(now));
    sertouch_event();
    CHECK(!serial.retrying && serial.expired && !close_attempts && waited == 60000);
    CHECK(!sertouch_due(now));
    port_time = 1;
    sertouch_event();
    CHECK(closes == 1 && opens == 1 && !serial.port);
}

/* A setup that stopped half way resumes only at application time. */
static void port_setup_wait(void)
{
    enum serial_setup step;

    suspend_on_setup = 1;
    start("COM2 mtouch");
    suspend_on_setup = 0;
    core_started = 1;
    step = serial.setup;
    CHECK(serial.port && step != SER_SETUP_NONE);
    port_time = 0;
    sertouch_event();
    CHECK(serial.setup == step && port_requests == 1 && !sertouch_serving());
    port_time = 1;
    sertouch_event();
    CHECK(sertouch_serving() && opens == 1);
}

static void port_busy_tests(void)
{
    open_begun = 0;
    start("COM2 mtouch");
    CHECK(!opens && !serial.port && !reason && !serial.host);
    open_begun = 1;
    sertouch_event();
    CHECK(opens == 1 && sertouch_serving());
}

static void port_unprotected_tests(void)
{
    open_begun = -1;
    start("COM2 mtouch");
    CHECK(!opens && reason == 55 && !status && serial.retrying);
    open_begun = 1;
    now += 1999;
    CHECK(!sertouch_due(now));
    ++now;
    sertouch_event();
    CHECK(opens == 1 && !reason && sertouch_serving());
}

int main(int argc, char **argv)
{
    log_head.level = RDCH_LEVEL_NORMAL;
    if (argc == 2 && !strcmp(argv[1], "retry")) timed_retry_tests();
    else if (argc == 2 && !strcmp(argv[1], "lost-port")) {
        lost_port_tests();
        full_drain_tests();
    } else if (argc == 2 && !strcmp(argv[1], "core-start")) core_start_tests();
    else if (argc == 2 && !strcmp(argv[1], "serving")) serving_tests();
    else if (argc == 2 && !strcmp(argv[1], "remove-failure")) stop_failure_tests(1);
    else if (argc == 2 && !strcmp(argv[1], "close-failure")) stop_failure_tests(0);
    else if (argc == 2 && !strcmp(argv[1], "stalled-retry")) stalled_retry_tests();
    else if (argc == 2 && !strcmp(argv[1], "short-command")) short_command_tests();
    else if (argc == 2 && (!strcmp(argv[1], "line-empty") ||
                          !strcmp(argv[1], "line-false") ||
                          !strcmp(argv[1], "line-persistent-empty") ||
                          !strcmp(argv[1], "line-persistent-false") ||
                          !strcmp(argv[1], "line-clear-fails"))) line_error_tests(argv[1]);
    else if (argc == 2 && (!strcmp(argv[1], "reload-port") ||
                          !strcmp(argv[1], "reload-blocked") ||
                          !strcmp(argv[1], "reload-stopped"))) reload_close_tests(argv[1]);
    else if (argc == 2 && !strcmp(argv[1], "disable-pen")) reload_release_tests(0, 0);
    else if (argc == 2 && !strcmp(argv[1], "disable-pen-deferred")) reload_release_tests(0, 1);
    else if (argc == 2 && !strcmp(argv[1], "disable-pinch")) reload_release_tests(1, 0);
    else if (argc == 2 && !strcmp(argv[1], "disable-pinch-deferred")) reload_release_tests(1, 1);
    else if (argc == 2 && !strcmp(argv[1], "calibrate-drag")) calibration_release_test();
    else if (argc == 2 && !strcmp(argv[1], "reload-calibration")) calibration_reload_test(0);
    else if (argc == 2 && !strcmp(argv[1], "reload-calibration-deferred")) calibration_reload_test(1);
    else if (argc == 2 && !strcmp(argv[1], "calibrate-required")) calibration_required_test();
    else if (argc == 2 && !strcmp(argv[1], "calibrate-auto")) calibration_auto_test();
    else if (argc == 2 && !strcmp(argv[1], "contact-gap")) serial_contact_gap_tests();
    else if (argc == 2 && !strcmp(argv[1], "silent-contact")) silent_contact_tests();
    else if (argc == 2 && !strcmp(argv[1], "noisy-contact")) noisy_contact_tests();
    else if (argc == 2 && !strcmp(argv[1], "late-event")) late_event_tests();
    else if (argc == 2 && (!strcmp(argv[1], "legacy-refusal") ||
                          !strcmp(argv[1], "alloc-refusal") ||
                          !strcmp(argv[1], "wait-refusal"))) refusal_tests(argv[1]);
    else if (argc == 2 && !strcmp(argv[1], "expired-options")) expired_options_tests();
    else if (argc == 2 && !strcmp(argv[1], "expired-vcomm")) vcomm_refusal_after_options_timeout();
    else if (argc == 2 && !strcmp(argv[1], "expired-memory")) memory_refusal_after_options_timeout();
    else if (argc == 2 && !strcmp(argv[1], "suspended-setup")) suspended_setup_test();
    else if (argc == 2 && !strcmp(argv[1], "auto-taps")) auto_taps_test(0);
    else if (argc == 2 && !strcmp(argv[1], "auto-broken")) auto_taps_test(1);
    else if (argc == 2 && !strcmp(argv[1], "auto-remembered")) auto_remembered_test();
    else if (argc == 2 && !strcmp(argv[1], "deferred-refusal")) deferred_refusal_tests();
    else if (argc == 2 && !strcmp(argv[1], "suspended-tap")) suspended_backlog_tests(0);
    else if (argc == 2 && !strcmp(argv[1], "suspended-partial")) suspended_backlog_tests(1);
    else if (argc == 2 && !strcmp(argv[1], "suspended-full")) suspended_full_queue_test();
    else if (argc == 2 && !strcmp(argv[1], "reload-no-port")) reload_without_port_tests();
    else if (argc == 2 && !strcmp(argv[1], "suspend-in-ack")) interrupted_drain(0);
    else if (argc == 2 && !strcmp(argv[1], "suspend-in-read")) interrupted_drain(1);
    else if (argc == 2 && !strcmp(argv[1], "suspend-in-empty")) interrupted_drain(2);
    else if (argc == 2 && !strcmp(argv[1], "suspend-in-clear")) interrupted_drain(3);
    else if (argc == 2 && !strcmp(argv[1], "suspend-in-close")) interrupted_close();
    else if (argc == 2 && !strcmp(argv[1], "delayed-open")) delayed_open_failure();
    else if (argc == 2 && !strcmp(argv[1], "delayed-read")) delayed_read();
    else if (argc == 2 && !strcmp(argv[1], "delayed-loss-close")) delayed_loss_close();
    else if (argc == 2 && !strcmp(argv[1], "frame-log-interrupts")) frame_log_interrupts();
    else if (argc == 2 && !strcmp(argv[1], "delayed-options")) delayed_options_wait();
    else if (argc == 2 && !strcmp(argv[1], "suspend-failed-ack")) interrupted_failure();
    else if (argc == 2 && !strcmp(argv[1], "suspend-lost-ack")) interrupted_port_loss(1);
    else if (argc == 2 && !strcmp(argv[1], "suspend-lost-read")) interrupted_port_loss(0);
    else if (argc == 2 && !strcmp(argv[1], "status-after-suspend")) status_after_suspend();
    else if (argc == 2 && !strcmp(argv[1], "suspend-in-packet-log")) suspend_in_packet_log();
    else if (argc == 2 && !strcmp(argv[1], "loss-remove-fails")) loss_remove_failure(0);
    else if (argc == 2 && !strcmp(argv[1], "loss-both-fail")) loss_remove_failure(1);
    else if (argc == 2 && !strcmp(argv[1], "deferred-loss-delay")) deferred_loss_delay();
    else if (argc == 2 && !strcmp(argv[1], "port-wait")) port_wait_tests();
    else if (argc == 2 && !strcmp(argv[1], "port-loss-wait")) port_loss_wait();
    else if (argc == 2 && !strcmp(argv[1], "port-setup-wait")) port_setup_wait();
    else if (argc == 2 && !strcmp(argv[1], "port-busy")) port_busy_tests();
    else if (argc == 2 && !strcmp(argv[1], "port-unprotected")) port_unprotected_tests();
    else if (argc == 1) {
        open_tests();
        protocol_tests();
        gesture_tests();
        control_tests();
        stop_log_tests();
    } else {
        fprintf(stderr, "Unknown serial touch fixture: %s\n", argv[1]);
        return 2;
    }
    printf("serial touch: %u checks, 0 failed\n", checks);
    return 0;
}
