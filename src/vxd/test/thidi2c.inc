/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>

#define TEST_HEAP_BLOCKS 32
#define TEST_HEAP_GUARD 8
static struct {
    u8 *raw;
    u32 size;
    int freed;
} test_heap[TEST_HEAP_BLOCKS];
static int test_heap_enabled, test_heap_count;

void *hid_i2c_test_alloc(u32 size)
{
    u8 *raw;
    if (!test_heap_enabled) return kmalloc(size);
    if (test_heap_count == TEST_HEAP_BLOCKS) return NULL;
    raw = kmalloc(size + 2 * TEST_HEAP_GUARD);
    if (!raw) return NULL;
    memset(raw, 0xA5, TEST_HEAP_GUARD);
    memset(raw + TEST_HEAP_GUARD + size, 0xA5, TEST_HEAP_GUARD);
    test_heap[test_heap_count].raw = raw;
    test_heap[test_heap_count++].size = size;
    return raw + TEST_HEAP_GUARD;
}

void hid_i2c_test_free(void *p)
{
    int i;
    if (!test_heap_enabled || !p) {
        kfree(p);
        return;
    }
    for (i = 0; i < test_heap_count; i++) {
        if (test_heap[i].raw + TEST_HEAP_GUARD != p) continue;
        check(!test_heap[i].freed, "I2C test heap: no double free");
        if (!test_heap[i].freed) {
            test_heap[i].freed = 1;
            memset(p, 0xDD, test_heap[i].size);
        }
        return;
    }
    check(0, "I2C test heap: free belongs to a tracked allocation");
}

static int test_heap_freed(int blocks)
{
    int i, count = 0;
    for (i = 0; i < blocks; i++) count += test_heap[i].freed;
    return count;
}

static void test_heap_finish(void)
{
    int i, j, intact = 1;
    for (i = 0; i < test_heap_count; i++) {
        u8 *raw = test_heap[i].raw;
        u32 size = test_heap[i].size;
        for (j = 0; j < TEST_HEAP_GUARD; j++)
            if (raw[j] != 0xA5 || raw[TEST_HEAP_GUARD + size + j] != 0xA5) intact = 0;
        check(test_heap[i].freed, "I2C test heap: allocation was released");
        if (test_heap[i].freed) {
            u32 k;
            for (k = 0; k < size; k++)
                if (raw[TEST_HEAP_GUARD + k] != 0xDD) intact = 0;
        }
        kfree(raw);
    }
    check(intact, "I2C callback lifetime: canaries and freed memory stay intact");
    memset(test_heap, 0, sizeof(test_heap));
    test_heap_count = test_heap_enabled = 0;
}

static const struct i2c_client *seen_client;
static unsigned image_adds, image_releases, owner_adds, owner_releases;
static unsigned registrations, wait_registration, sleep_at_release;
static int image_add_masked;
static u32 fixture_reset_started, fixture_reset_elapsed;

static unsigned inventory_reason(unsigned reason)
{
    struct rdch_refusal rec;
    unsigned i;
    for (i = 0; i < RDCH_RF_SLOTS; i++)
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_refusal_read(&rec, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
            rec.id.function == RDCH_FN_I2CHID && rec.reason == reason)
            return rec.value_count && rec.values[0].value == hid_test_version &&
                   (reason != RDCH_REASON_HID_RESET ||
                    (rec.step == RDCH_STEP_POWER && rec.id.bus_addr == 0x15 &&
                     rec.waited_ms == fixture_reset_elapsed && rec.wait_limit_ms == 1000));
    return 0;
}
static int inventory_calls, inventory_size, fixture_complete, fixture_total;
static struct i2c_inventory_entry fixture_entry;
static int fixture_not_ready, fixture_addref_error, fixture_image_addref_error;
static int fixture_cancel_setup, fixture_open_count, fixture_no_reset, fixture_bad_report;
static unsigned fixture_desc_reg = 1, fixture_nack_reg = 0xFFFF;
static unsigned fixture_desc_trace[8], fixture_desc_count;
static int fixture_distinct_addresses;

static int recorded_interface_version(u32 version)
{
    struct rdch_refusal r;
    unsigned i, k;
    for (i = 0; i < RDCH_RF_SLOTS; i++) {
        if (!(hid_refusal_slots.present & (1U << i)) ||
            rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) != RDCH_READ_OK ||
            r.id.function != RDCH_FN_I2CHID || r.reason != RDCH_REASON_PLATFORM_TOO_OLD)
            continue;
        for (k = 0; k < r.value_count; k++)
            if (r.values[k].code == RDCH_VALUE_I2C_IF_VERSION)
                return r.values[k].value == version;
    }
    return 0;
}

static int recorded_setup_failure(u32 step, s32 result)
{
    struct rdch_refusal r;
    unsigned i;
    for (i = 0; i < RDCH_RF_SLOTS; i++)
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
            r.id.function == RDCH_FN_I2CHID && r.reason == RDCH_REASON_HID_SETUP)
            return r.step == RDCH_STEP_IDENTIFY && r.id.bus_addr == 0x15 &&
                   r.detail == step && (s32)r.detail2 == result;
    return 0;
}

static int fixture_addref(u32 owner, const struct i2c_client *client)
{
    seen_client = client;
    if (owner == I2C_IF_IMAGE) {
        if (fixture_image_addref_error) return fixture_image_addref_error;
        image_adds++;
        image_add_masked = mock_irq_mask;
    } else {
        if (fixture_addref_error) return fixture_addref_error;
        owner_adds++;
    }
    return 0;
}

static void fixture_release(u32 owner, const struct i2c_client *client)
{
    check(client == seen_client, "I2C reference identifies its client");
    if (owner == I2C_IF_IMAGE) image_releases++;
    else {
        owner_releases++;
        sleep_at_release = touch_sleep_writes;
    }
}

static int fixture_register(const struct i2c_client *client)
{
    registrations++;
    if (wait_registration) {
        wait_registration--;
        return I2C_IF_NOT_READY;
    }
    client->attach(test_bus.bdf);
    return 0;
}

static void fixture_unregister(const struct i2c_client *client) { (void)client; }

static void fixture_inventory(struct i2c_inventory_entry *buf, int max, u32 owner,
                              int *total, int *complete)
{
    int i;
    (void)owner;
    inventory_calls++;
    inventory_size = max;
    *total = fixture_total;
    *complete = fixture_complete;
    for (i = 0; i < max && i < *total; i++) {
        buf[i] = fixture_entry;
        if (fixture_distinct_addresses) {
            buf[i].device.resource[0].addr += i;
            if (i < 4) buf[i].device.seg[3] = (char)('1' + i);
        }
        if (fixture_cancel_setup && i == 1)
            strlcpy(buf[i].device.seg, "TPD2", sizeof(buf[i].device.seg));
    }
}

static i2c_handle fixture_open(const char *path, u32 owner)
{
    if (fixture_cancel_setup && path && ++fixture_open_count == 2)
        seen_client->suspend(owner);
    return owner == test_bus.bdf && !fixture_not_ready ? 1 : 0;
}

static int fixture_xfer(i2c_handle h, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    static const u8 default_reg[] = { 1, 0 };
    if (h != 1) return I2C_IF_NOT_READY;
    if (fixture_no_reset) {
        if (wn == 4 && w[3] == 8 && w[2] == 1)
            fixture_reset_elapsed = mock_systime - fixture_reset_started;
        mock_systime += 20;
        if (addr != 0x15 || (!wn && rn)) return -1;
        if (wn == 4 && w[3] == 1) fixture_reset_started = mock_systime;
    }
    if (wn == 2 && rn == 30) {
        unsigned reg = w[0] | ((unsigned)w[1] << 8);
        if (fixture_desc_count < sizeof(fixture_desc_trace) / sizeof(fixture_desc_trace[0]))
            fixture_desc_trace[fixture_desc_count++] = reg;
        if (reg == fixture_nack_reg) return -1;
        if (reg != fixture_desc_reg) {
            memset(r, 0, rn);
            return 0;
        }
        w = default_reg;
    }
    if ((fixture_cancel_setup || fixture_bad_report) && wn == 2 && rn != 30) return -1;
    return i2c_xfer(&test_bus, fixture_distinct_addresses ? 0x15 : addr, w, wn, r, rn);
}

static struct i2c_bus_if fixture_bus = {
    sizeof(struct i2c_bus_if), I2C_IF_VERSION, fixture_addref, fixture_release,
    fixture_inventory, fixture_open, fixture_xfer, gpio_get, gpio_set,
    fixture_register, fixture_unregister
};

static void i2c_arrive(void)
{
    const u32 *services = (const u32 *)WINCORE_DDB[DDB_SERVICES];
    call_hid_arrival(services[HID_PLAT_ARRIVED], (u32)hid_test_plat);
    dispatch_events();
}

static void fire_hid_retry(void)
{
    void (__cdecl *retry)(void) = mock_retry_timer;
    mock_retry_timer = NULL;
    if (retry) retry();
}

enum close_point {
    CLOSE_POLL, CLOSE_GPIO, CLOSE_SETUP, CLOSE_INVENTORY, CLOSE_EMPTY,
    CLOSE_BEFORE_POWER, CLOSE_AFTER_POWER, CLOSE_POWER_XFER
};
enum close_action { CLOSE_DETACH, CLOSE_SUSPEND, CLOSE_SHUTDOWN, CLOSE_REATTACH,
                    CLOSE_NO_HW, CLOSE_HOST_SUSPEND, CLOSE_HOST_RESUME,
                    CLOSE_HOST_RESUSPEND, CLOSE_NOTIFY, CLOSE_UNLOAD };
enum close_kind { CLOSE_MOUSE, CLOSE_PAD, CLOSE_SCREEN };

static struct i2c_bus_if close_bus;
static int close_armed, close_target, close_point, close_action, close_kind;
static int close_fired, close_calls_after, close_late_calls, close_freed_early, close_shutdown_done;
static int close_ready[2], close_reads[2];
static unsigned close_gpio_mask, close_gpio_calls;
static int close_queued_reports;
static int close_sleeps[2], close_power_ons[2], close_nowners;
static unsigned close_blocked;
static int close_polling, close_setup_in_xfer;
static int close_busy_index = -1, close_busy_sleeps;
static unsigned close_image_before, close_owners_released, close_released_mask;
static int close_expect_busy;
static int deferred_busy_left, deferred_busy_calls;
static int deferred_close_on_retry, deferred_unload_on_retry, deferred_unload_result;
static int deferred_elapsed;

static void close_release(u32 owner, const struct i2c_client *client)
{
    if (owner != I2C_IF_IMAGE) close_released_mask |= 1U << (owner - test_bus.bdf);
    fixture_release(owner, client);
}

static const u8 close_mouse_desc[] = {
    5, 1, 9, 2, 0xA1, 1, 9, 1, 0xA1, 0,
    5, 9, 0x19, 1, 0x29, 2, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 2, 0x81, 2,
    0x75, 6, 0x95, 1, 0x81, 1,
    5, 1, 9, 0x30, 9, 0x31, 0x15, 0x81, 0x25, 0x7F,
    0x75, 8, 0x95, 2, 0x81, 6, 0xC0, 0xC0
};
static const u8 close_pad_desc[] = {
    5, 0x0D, 9, 5, 0xA1, 1, 9, 0x22, 0xA1, 2,
    9, 0x42, 0x15, 0, 0x25, 1, 0x75, 8, 0x95, 1, 0x81, 2,
    5, 1, 9, 0x30, 9, 0x31, 0x25, 100, 0x95, 2, 0x81, 2, 0xC0,
    5, 9, 9, 1, 0x25, 1, 0x95, 1, 0x81, 2, 0xC0
};
static const u8 close_screen_desc[] = { 5, 0x0D, 9, 4, 0xA1, 1, 0xC0 };

static int inject_close(int point, int index)
{
    int before, freed, blocks;
    u32 owner = test_bus.bdf + index;
    if (!close_armed || point != close_point || index != close_target) return 0;
    close_armed = 0;
    close_fired++;
    before = i2c_allocations;
    blocks = test_heap_count;
    freed = test_heap_freed(blocks);
    if (close_action == CLOSE_SUSPEND) seen_client->suspend(owner);
    else if (close_action == CLOSE_SHUTDOWN || close_action == CLOSE_NOTIFY) {
        seen_client->shutdown();
        close_shutdown_done = close_action == CLOSE_SHUTDOWN;
    } else if (close_action == CLOSE_UNLOAD) hid_i2c_stop();
    else if (close_action == CLOSE_HOST_SUSPEND || close_action == CLOSE_HOST_RESUME ||
             close_action == CLOSE_HOST_RESUSPEND) {
        hid_i2c_core_suspend();
    } else seen_client->detach(owner, close_action != CLOSE_NO_HW);
    close_freed_early += before != i2c_allocations || freed != test_heap_freed(blocks);
    if (close_action == CLOSE_HOST_RESUME || close_action == CLOSE_HOST_RESUSPEND) {
        hid_i2c_core_start();
        if (close_action == CLOSE_HOST_RESUSPEND) hid_i2c_core_suspend();
        close_freed_early += freed != test_heap_freed(blocks);
    }
    if (close_action != CLOSE_HOST_SUSPEND && close_action != CLOSE_HOST_RESUME &&
        close_action != CLOSE_HOST_RESUSPEND && close_action != CLOSE_NOTIFY &&
        close_action != CLOSE_UNLOAD)
        close_blocked |= 1U << index;
    if (close_action == CLOSE_REATTACH) {
        close_blocked &= ~(1U << index);
        seen_client->attach(owner);
    }
    return close_freed_early;
}

static void close_inventory(struct i2c_inventory_entry *buf, int max, u32 owner,
                            int *total, int *complete)
{
    int index = owner == I2C_OWN_ALL ? close_target : (int)(owner - test_bus.bdf);
    close_calls_after += close_shutdown_done;
    *total = 0;
    *complete = 0;
    if (close_point == CLOSE_INVENTORY) {
        if (owner == I2C_OWN_ALL) {
            inject_close(CLOSE_INVENTORY, index);
            *total = 1;
            if (max) memset(buf, 0, sizeof(*buf));
        }
        return;
    }
    *complete = 1;
    if (close_point == CLOSE_EMPTY || index < 0 || index >= close_nowners) return;
    *total = 1;
    if (max) {
        memset(buf, 0, sizeof(*buf));
        buf->owner = owner;
        buf->device.descreg = 1;
        buf->device.nresource = 1;
        buf->device.resource[0].addr = 0x15 + index;
        strcpy(buf->device.resource[0].path, "I2C0");
        if (close_point == CLOSE_GPIO || close_point >= CLOSE_BEFORE_POWER ||
            (close_gpio_mask & (1U << index))) {
            strcpy(buf->device.gctl, "GPIO");
            buf->device.gpin = index;
        }
    }
}

static i2c_handle close_open(const char *path, u32 owner)
{
    int index = (int)(owner - test_bus.bdf);
    if (index == 0 && deferred_busy_calls == 1) {
        if (deferred_close_on_retry) {
            deferred_close_on_retry = 0;
            seen_client->detach(owner, 1);
            close_blocked |= 1U << index;
        }
        if (deferred_unload_on_retry) {
            deferred_unload_on_retry = 0;
            deferred_unload_result = vxd_control(0x1C, VMH, 0, 0, 0);
        }
    }
    if (close_blocked & (1U << index)) return 0;
    close_calls_after += close_shutdown_done;
    if (!path) inject_close(CLOSE_EMPTY, index);
    return index + 1;
}

static int snapshot_gpio_unreadable;
static int event_touch_fixture, event_touch_modes, event_touch_reads_at_mode;
static int event_touch_resend_failures;
static const u8 *event_touch_mode_id;
static u8 *event_touch_mode_due;
static int event_touch_dx;

static int close_gpio(const char *path, u16 pin)
{
    (void)path;
    close_gpio_calls++;
    close_calls_after += close_shutdown_done;
    close_late_calls += !!(close_blocked & (1U << pin));
    inject_close(CLOSE_GPIO, pin);
    inject_close(close_power_ons[pin] ? CLOSE_AFTER_POWER : CLOSE_BEFORE_POWER, pin);
    if (snapshot_gpio_unreadable) return -1;
    /* Asserted for the reset answer, released once it was read, then
       asserted again for the polled reports. */
    return (close_fired && pin == close_target) || (close_ready[pin] && !close_polling) ? 0 : 1;
}

/* IDs 1 and 2 are mouse and touch. IDs 3 and 4 are keyboard and consumer.
   ID 5 has pointer and keyboard fields. ID 6 is undescribed. ID 7 shares
   pointer and consumer collections. ID 8 tests the display length limit. */
static const u8 diag_report_desc[] = {
    5, 1, 9, 2, 0xA1, 1, 0x85, 1,
    9, 0x30, 9, 0x31, 0x15, 0x81, 0x25, 0x7F,
    0x75, 8, 0x95, 2, 0x81, 6,
    0x85, 5, 9, 0x30, 0x95, 1, 0x81, 6,
    5, 7, 9, 4, 0x81, 2, 0xC0,
    5, 0x0D, 9, 4, 0xA1, 1, 0x85, 2, 9, 0x42, 0x81, 2,
    0x85, 7, 9, 0x42, 0x81, 2,
    0xA4, 0x85, 8, 0x95, 34, 9, 0x30, 0x81, 2, 0xB4, 0xC0,
    9, 2, 0xA1, 1, 0x85, 9, 9, 0x42, 0x81, 2, 9, 0x5B, 0x81, 2, /* Serial number */
    0x85, 10, 0x19, 0x54, 0x29, 0x56, 0x95, 3, 0x81, 2, /* Includes 55h */
    0x85, 11, 0x95, 1, 9, 0x52, 0x81, 2, /* Device Mode as input */
    0x85, 12, 9, 0x42, 0x81, 2, 0x81, 3, /* Unspecified padding */
    0x85, 13, 9, 0x42, 0x81, 2, 0x06, 0, 0xFF, 9, 1, 0x81, 2,
    5, 0x0D, 0x85, 14, 0x19, 0x3C, 0x29, 0x3F, 0x95, 4, 0x81, 2,
    0x95, 1, 9, 0x52, 0xB1, 2, /* Device Mode feature on the same ID */
    0xC0,
    5, 1, 9, 2, 0xA1, 1,
    0x85, 15, 5, 9, 0x19, 1, 0x29, 16, 0x95, 16, 0x75, 1, 0x81, 2,
    5, 1, 9, 0x38, 0x75, 8, 0x95, 1, 0x81, 2, /* Wheel */
    5, 0x0C, 0x0A, 0x38, 2, 0x81, 2, /* AC Pan */
    0x85, 16, 5, 9, 9, 17, 0x81, 2, /* Outside the button limit */
    0x85, 17, 5, 1, 9, 0x33, 0x81, 2, /* Rx */
    0x85, 18, 9, 0x39, 0x81, 2, /* Hat Switch */
    0xC0,
    5, 1, 9, 6, 0xA1, 1, 0x85, 3, 5, 7, 9, 4, 0x81, 2, 0xC0,
    5, 0x0C, 9, 1, 0xA1, 1, 0x85, 4, 9, 0xE9, 0x81, 2,
    0x85, 7, 9, 0xE9, 0x81, 2, 0xC0
};
static int diag_report_fixture, diag_report_id, diag_report_length;
static const u8 snapshot_hybrid_desc[] = {
    5, 13, 9, 4, 0xa1, 1, 0x85, 2, 9, 0x42, 0x15, 0, 0x25, 1,
    0x75, 8, 0x95, 1, 0x81, 2, 5, 1, 9, 0x30, 9, 0x31, 0x25, 100,
    0x95, 2, 0x81, 2, 0xc0,
    5, 13, 9, 2, 0xa1, 1, 0x85, 5, 9, 0x32, 0x15, 0, 0x25, 1,
    0x75, 8, 0x95, 1, 0x81, 2, 5, 1, 9, 0x30, 9, 0x31, 0x25, 100,
    0x95, 2, 0x81, 2, 0xc0
};
/* Fixture 5: a keyboard with a report ID and LEDs; kbd_input is its report. */
static const u8 kbd_report_desc[] = {
    5, 1, 9, 6, 0xA1, 1, 0x85, 1,
    5, 7, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 8, 0x81, 2,
    0x95, 1, 0x75, 8, 0x81, 3,
    0x95, 5, 0x75, 1, 5, 8, 0x19, 1, 0x29, 5, 0x91, 2, 0x95, 1, 0x75, 3, 0x91, 3,
    0x95, 6, 0x75, 8, 0x15, 0, 0x26, 0xFF, 0, 5, 7, 0x19, 0, 0x2A, 0xFF, 0, 0x81, 0, 0xC0
};
static u8 kbd_input[9];
static int kbd_input_due;
static int snapshot_input_error, snapshot_fail_report, snapshot_busy_report, snapshot_retry_raw, snapshot_hint_reads;
static int snapshot_trace;
static unsigned snapshot_trace_count[2];
static struct { int wn, rn; u8 command[16]; } snapshot_traces[2][32];
static const u8 snapshot_pad_desc[] = {
    5, 0x0d, 9, 5, 0xa1, 1, 0x85, 9, 9, 0x22, 0xa1, 2,
    9, 0x42, 0x15, 0, 0x25, 1, 0x75, 8, 0x95, 1, 0x81, 2,
    5, 1, 9, 0x30, 9, 0x31, 0x25, 100, 0x95, 2, 0x81, 2, 0xc0,
    0x85, 1, 9, 0x30, 0x95, 1, 0x81, 2, 0xc0
};
static const u8 snapshot_report_desc[] = {
    5, 1, 9, 2, 0xA1, 1, 0x85, 1,
    9, 0x30, 9, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 8, 0x95, 2, 0x81, 6, 0xc0,
    5, 0x0d, 9, 4, 0xa1, 1, 0x85, 2, 9, 0x55, 0x95, 1, 0xb1, 2,
    0x85, 3, 6, 0, 0xff, 9, 1, 0xb1, 2, 0xc0
};

static int close_xfer(i2c_handle h, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    int index = h - 1;
    int kind = index == close_target ? close_kind : CLOSE_MOUSE;
    const u8 *rd = close_mouse_desc;
    unsigned rdlen = sizeof(close_mouse_desc);
    if (snapshot_trace && snapshot_trace_count[snapshot_trace - 1] < 32) {
        unsigned pass = snapshot_trace - 1, slot = snapshot_trace_count[pass]++;
        snapshot_traces[pass][slot].wn = wn;
        snapshot_traces[pass][slot].rn = rn;
        if (wn) memcpy(snapshot_traces[pass][slot].command, w, wn);
    }
    if (snapshot_retry_raw && wn == 2 && rn == 30) {
        if (w[0] == 0x20 && snapshot_retry_raw == 1) return I2C_XFER_BUSY;
        if (w[0] != 1) return -1;
        ++snapshot_hint_reads;
        memset(r, 0x37, rn);
        return 0;
    }
    close_calls_after += close_shutdown_done;
    close_late_calls += !!(close_blocked & (1U << index));
    check(index >= 0 && index < close_nowners && addr == 0x15 + index,
          "I2C callback fixture: each device uses its own bus and address");
    if (kind == CLOSE_PAD) {
        rd = close_pad_desc;
        rdlen = sizeof(close_pad_desc);
    } else if (kind == CLOSE_SCREEN) {
        rd = close_screen_desc;
        rdlen = sizeof(close_screen_desc);
    }
    if (diag_report_fixture == 5) {
        rd = kbd_report_desc;
        rdlen = sizeof(kbd_report_desc);
    } else if (event_touch_fixture) {
        rd = snapshot_report_desc;
        rdlen = sizeof(snapshot_report_desc);
    } else if (diag_report_fixture == 4) {
        rd = snapshot_hybrid_desc;
        rdlen = sizeof(snapshot_hybrid_desc);
    } else if (diag_report_fixture == 3) {
        rd = snapshot_pad_desc;
        rdlen = sizeof(snapshot_pad_desc);
    } else if (diag_report_fixture == 2) {
        rd = snapshot_report_desc;
        rdlen = sizeof(snapshot_report_desc);
    } else if (diag_report_fixture) {
        rd = diag_report_desc;
        rdlen = sizeof(diag_report_desc);
    }
    if (wn == 2 && w[0] == 1 && rn == 30) {
        u16 desc[15] = { 30, 0x100, 0, 2, 3, 40, 0, 0, 4, 5 };
        desc[2] = rdlen;
        memcpy(r, desc, sizeof(desc));
        close_ready[index] = 0;
        return 0;
    }
    if (wn == 2 && w[0] == 2 && rn == (int)rdlen) {
        close_setup_in_xfer = 1;
        inject_close(CLOSE_SETUP, index);
        close_setup_in_xfer = 0;
        if (snapshot_fail_report && !index) return -1;
        if (snapshot_busy_report && index == 1) return I2C_XFER_BUSY;
        touch_init_result = event_touch_fixture ? 3 :
                            kind == CLOSE_SCREEN || diag_report_fixture == 1 ? TOUCHHOST_NOMODE : 0;
        memcpy(r, rd, rdlen);
        return 0;
    }
    if (wn == 6 && w[3] == 2 && diag_report_fixture == 2) {
        mock_systime += 1000;
        return I2C_XFER_BUSY;
    }
    if (wn >= 4 && w[3] == 8) {
        if (w[2] == 1) {
            if (close_busy_index == index) {
                ++close_busy_sleeps;
                return I2C_XFER_BUSY;
            }
            if (close_expect_busy) {
                check(image_releases == close_image_before,
                      "I2C sleep: platform image is referenced during the command");
                check(!(close_released_mask & (1U << index)),
                      "I2C sleep: owner is still referenced during the command");
            }
            check(!close_setup_in_xfer, "I2C setup power: sleep runs outside the active transfer");
            if (index == 0 && deferred_busy_left) {
                --deferred_busy_left;
                ++deferred_busy_calls;
                mock_systime += deferred_elapsed;
                return I2C_XFER_BUSY;
            }
            close_sleeps[index]++;
        }
        else {
            close_power_ons[index]++;
            close_setup_in_xfer = 1;
            inject_close(CLOSE_POWER_XFER, index);
            close_setup_in_xfer = 0;
        }
    }
    if (event_touch_fixture && wn >= 4 && w[3] == 3) {
        ++event_touch_modes;
        event_touch_reads_at_mode = close_reads[index];
        if (event_touch_resend_failures)
            return --event_touch_resend_failures ? I2C_XFER_BUSY : -1;
    }
    if (wn) return 0;
    if (rn != 40) return -1;
    if (!close_ready[index]) {
        close_ready[index] = 1;
        memset(r, 0, rn);
        return 0;
    }
    close_reads[index]++;
    if (event_touch_fixture) {
        memset(r, 0, rn);
        if (event_touch_dx) {
            r[0] = 5;
            r[2] = 1;               /* Mouse report ID in snapshot_report_desc. */
            r[3] = (u8)event_touch_dx;
            event_touch_dx = 0;
        }
        return 0;
    }
    if (diag_report_fixture == 5) {
        memset(r, 0, rn);
        if (kbd_input_due) {
            r[0] = sizeof(kbd_input) + 2;
            memcpy(r + 2, kbd_input, sizeof(kbd_input));
            kbd_input_due = 0;
        }
        return 0;
    }
    if (diag_report_fixture) {
        if (snapshot_input_error) return snapshot_input_error;
        memset(r, 0, rn);
        if (diag_report_id) {
            r[0] = (u8)(diag_report_length + 2);
            r[2] = (u8)diag_report_id;
            r[3] = 0x5a;
            r[4] = 0x27;
            diag_report_id = 0;
        }
        return 0;
    }
    /* The admitted read can finish writing its buffer even after the callback. */
    if (close_armed && close_point == CLOSE_POLL && close_target == index && close_expect_busy)
        close_busy_index = index;
    if (inject_close(CLOSE_POLL, index) && !test_heap_count) {
        close_busy_index = -1;
        return I2C_IF_NOT_READY;
    }
    close_busy_index = -1;
    memset(r, 0xFF, rn);
    if (!close_queued_reports && close_reads[index] != 1 && close_reads[index] != 3) return 0;
    memset(r, 0, rn);
    r[0] = kind == CLOSE_PAD ? 6 : 5;
    if (kind == CLOSE_PAD) r[5] = 1;
    else {
        r[2] = index == close_target ? 1 : 2;
        r[3] = close_reads[index] == 1 ? 3 : 9;
    }
    return 0;
}

static void test_i2c_input_log(void)
{
    /* Valid framing can carry keyboard, mixed, unknown or inconsistent IDs. */
    static const u8 cases[][2] = {
        { 1, 3 }, { 2, 2 }, { 3, 2 }, { 4, 2 }, { 5, 3 }, { 6, 2 },
        { 7, 3 }, { 8, 35 }, { 2, 3 }, { 9, 3 }, { 10, 4 }, { 11, 2 },
        { 12, 3 }, { 13, 3 }, { 14, 5 }, { 15, 5 }, { 16, 2 }, { 17, 2 },
        { 18, 2 }, { 1, 8 }, { 1, 0 }, { 1, 39 }
    };
    unsigned level, i, before;
    int quiet = 1;

    reset_mocks();
    pnp_init();
    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_OFF);
    hid_diag_set_ready();
    close_bus = fixture_bus;
    close_bus.inventory = close_inventory;
    close_bus.open_bus = close_open;
    close_bus.xfer = close_xfer;
    close_bus.gpio_get = close_gpio;
    close_point = CLOSE_POLL;
    close_target = 0;
    close_kind = CLOSE_MOUSE;
    close_nowners = 1;
    close_armed = close_blocked = close_shutdown_done = 0;
    close_polling = wait_registration = 0;
    close_reads[0] = diag_report_id = 0;
    diag_report_fixture = 1;
    hid_i2c_core_start();
    hid_i2c_connect(&close_bus, hid_test_version);
    {
        static u8 snapshot[RDCH_SN_MAX];
        u32 bytes = hid_snapshot_answer(0, snapshot, sizeof(snapshot));
        check(snapshot_has(snapshot, bytes, 0, RDCH_SN_HID_DESC) &&
              snapshot_has(snapshot, bytes, 0, RDCH_SN_REPORT_DESC),
              "I2C snapshot: keeps both descriptors from start");
    }
    close_polling = 1;
    for (level = RDCH_LEVEL_OFF; level <= RDCH_LEVEL_DIAG; ++level) {
        hid_log_set_level(level);
        for (i = 0; i < ARRAY_SIZE(cases); ++i) {
            before = hid_log_head()->bytes;
            diag_report_id = cases[i][0];
            diag_report_length = cases[i][1];
            mock_systime += 100;
            hid_i2c_poll();
            hid_flush_report_log();
            quiet &= hid_log_head()->bytes == before;
        }
    }
    check(quiet, "I2C report log: all report IDs and lengths stay quiet at every level");
    {
        static u8 snapshot[RDCH_SN_MAX];
        u32 bytes = hid_snapshot_answer(0, snapshot, sizeof(snapshot));
        check(!snapshot_has(snapshot, bytes, 0, RDCH_SN_TRANSFER) &&
              !snapshot_has(snapshot, bytes, 0, RDCH_SN_HID_REPORTS),
              "I2C snapshot: a keyboard-bearing descriptor withholds typing counts and reports");
    }
    hid_i2c_stop();
    diag_report_fixture = 0;
    hid_test_clear_diag();
}

/* The keys handed to VKD since the last call. */
static u8 kbd_stream[16];

static int kbd_queued(const char *bytes, unsigned n)
{
    int same;

    drain_keys();
    same = mock_key_stream_size == n && !memcmp(kbd_stream, bytes, n);
    mock_key_stream_size = 0;
    return same;
}

static void kbd_type(u8 mods, u8 usage)
{
    memset(kbd_input, 0, sizeof(kbd_input));
    kbd_input[0] = 1;
    kbd_input[1] = mods;
    kbd_input[3] = usage;
    kbd_input_due = 1;
    mock_systime += 20;
    hid_i2c_poll();
}

static u8 kbd_bda;          /* the focus VM's 40:17, no lock key on */

static void kbd_start_fixture(void)
{
    reset_mocks();
    fakevm.high = (u32)&kbd_bda - 0x417;
    mock_init_state = 0x30000000UL;     /* keys go to VKD once Windows is up */
    hid_exit_closed = 0;               /* an earlier case may have ended Windows */
    pnp_init();
    hid_test_clear_diag();
    hid_log_init(RDCH_LEVEL_OFF);
    hid_diag_set_ready();
    close_bus = fixture_bus;
    close_bus.inventory = close_inventory;
    close_bus.open_bus = close_open;
    close_bus.xfer = close_xfer;
    close_bus.gpio_get = close_gpio;
    close_point = CLOSE_POLL;
    close_target = 0;
    close_kind = CLOSE_MOUSE;
    close_nowners = 1;
    close_armed = close_blocked = close_shutdown_done = 0;
    close_polling = wait_registration = 0;
    close_reads[0] = 0;
    diag_report_fixture = 5;
    hid_i2c_core_start();
    hid_i2c_connect(&close_bus, hid_test_version);
    close_polling = 1;
    drain_keys();
    mock_key_stream = kbd_stream;
    mock_key_limit = 64;
    mock_key_stream_size = 0;
}

static void test_i2c_keyboard(void)
{
    u32 high = fakevm.high;

    kbd_start_fixture();
    kbd_type(0x02, 0x04);
    check(kbd_queued("\x2a\x1e", 2), "I2C keyboard: the keys are queued for VKD");
    kbd_type(0, 0);
    check(kbd_queued("\x9e\xaa", 2), "I2C keyboard: the breaks");
    kbd_type(0, 0x05);
    check(kbd_queued("\x30", 1), "I2C keyboard: a held key");
    mock_systime += 600;
    hid_i2c_poll();
    mock_systime += 100;
    hid_i2c_poll_event();
    check(kbd_queued("\x30\x30", 2), "I2C keyboard: the held key repeats from either poll");
    hid_i2c_stop();
    check(kbd_queued("\xb0", 1), "I2C keyboard: a stop releases the held key");
    kbd_start_fixture();
    kbd_type(0x01, 0x06);
    check(kbd_queued("\x1d\x2e", 2), "I2C keyboard: held again");
    hid_i2c_core_suspend();
    check(kbd_queued("\xae\x9d", 2), "I2C keyboard: a suspend releases the held keys");
    hid_i2c_core_start();
    hid_i2c_stop();
    fakevm.high = high;
    mock_key_stream = NULL;
    diag_report_fixture = 0;
    hid_test_clear_diag();
}

/* VKD passing forced keys to its own filter. */
static void forced_reenters(u8 last)
{
    check(vxd_kbd_filter(last) == KBM_PASS, "two keyboards: a forced byte passes the filter");
}

/* The PS/2 keyboard's bytes through VKD's filter (IRQ 1) or replayed from
   the port, between those of an I2C keyboard. */
static void test_i2c_keyboard_merge(void)
{
    u32 high = fakevm.high;
    static const u8 up[1] = { 0xe0 }, down[1] = { 0x4b }, release[1] = { 0xcb };
    static const u8 shift[2] = { 0x2a, 0xaa };

    reset_mocks();
    check(!mock_filter_hooked, "two keyboards: without an I2C keyboard VKD is not hooked");
    kbd_start_fixture();
    check(mock_filter_hooked, "two keyboards: an I2C keyboard hooks VKD's filter");

    check(vxd_kbd_filter(0x2a) == KBM_PASS, "two keyboards: a PS/2 shift passes");
    kbd_type(0x02, 0x04);
    kbd_type(0, 0);
    check(kbd_queued("\x2a\x1e\x9e", 3),
          "two keyboards: the I2C release keeps the PS/2 keyboard's shift down");
    check(vxd_kbd_filter(0xaa) == KBM_PASS, "two keyboards: the last holder releases it");

    kbd_type(0x02, 0);
    check(kbd_queued("\x2a", 1), "two keyboards: an I2C shift");
    check(vxd_kbd_filter(0x2a) == KBM_PASS && vxd_kbd_filter(0xaa) == KBM_DROP,
          "two keyboards: the PS/2 release keeps the I2C keyboard's shift down");
    kbd_type(0, 0);
    check(kbd_queued("\xaa", 1), "two keyboards: then the I2C release goes out");

    check(vxd_kbd_filter(0xe0) == KBM_PASS, "two keyboards: a PS/2 prefix");
    kbd_type(0, 0x04);
    check(kbd_queued("", 0), "two keyboards: nothing enters an open PS/2 sequence");
    check(vxd_kbd_filter(0x4b) == KBM_PASS && kbd_queued("\x1e", 1),
          "two keyboards: the held key follows the sequence");
    kbd_type(0, 0);
    check(kbd_queued("\x9e", 1), "two keyboards: and its break");

    replay_keys(up, 1);
    kbd_type(0, 0x04);
    replay_keys(down, 1);
    check(kbd_queued("\xe0\x4b\x1e", 3),
          "two keyboards: a sequence replayed in two parts stays whole");
    kbd_type(0, 0);
    drain_keys();
    mock_key_stream_size = 0;

    replay_keys(up, 1);
    check(kbd_queued("\xe0", 1), "two keyboards: a replayed prefix goes out");
    kbd_type(0, 0x04);
    check(kbd_queued("", 0), "two keyboards: the I2C key waits");
    replay_keys(down, 1);
    check(kbd_queued("\x4b\x1e", 2), "two keyboards: the rest goes ahead of it");
    kbd_type(0, 0);
    drain_keys();
    mock_key_stream_size = 0;

    check(vxd_kbd_filter(0x1d) == KBM_PASS, "two keyboards: a PS/2 Ctrl");
    kbd_type(0x04, 0x4c);
    check(kbd_queued("\x38\xe0\x53", 3), "two keyboards: Alt+Del from the I2C keyboard");

    hid_i2c_stop();
    check(kbd_queued("\xe0\xd3\xb8", 3), "two keyboards: a removal releases its held keys");
    check(mock_filter_hooked, "two keyboards: VKD stays hooked until the driver leaves");
    replay_keys(up, 1);
    replay_keys(down, 1);
    check(kbd_queued("\xe0\x4b", 2), "two keyboards: PS/2 bytes then pass as before");

    kbd_start_fixture();
    check(vxd_kbd_filter(0x2a) == KBM_PASS, "two keyboards: a PS/2 shift again");
    kbd_type(0x02, 0);
    kbd_type(0, 0);
    check(vxd_kbd_filter(0xaa) == KBM_PASS && kbd_queued("\x2a\xaa", 2),
          "two keyboards: released before delivery, the I2C shift goes down and up");
    kbd_type(0x02, 0);
    check(kbd_queued("\x2a", 1), "two keyboards: an I2C shift held");
    kbd_type(0, 0);
    check(vxd_kbd_filter(0x2a) == KBM_PASS && kbd_queued("", 0),
          "two keyboards: a queued I2C release does not lift a later PS/2 shift");
    check(vxd_kbd_filter(0xaa) == KBM_PASS, "two keyboards: the PS/2 shift up");

    mock_key_delivery = forced_reenters;
    kbd_type(0x02, 0);
    check(kbd_queued("\x2a", 1), "two keyboards: a forced make");
    kbd_type(0, 0);
    check(kbd_queued("\xaa", 1), "two keyboards: forced keys are not the PS/2 keyboard's");
    mock_key_delivery = NULL;

    mock_key_limit = 0;
    kbd_type(0x02, 0);
    check(kbd_queued("", 0), "two keyboards: a make VKD refuses waits");
    mock_key_limit = 16;
    check(kbd_queued("\x2a", 1), "two keyboards: and goes when there is room");
    mock_key_limit = 0;
    kbd_type(0, 0);
    check(kbd_queued("", 0), "two keyboards: a break VKD refuses waits");
    check(vxd_kbd_filter(0x2a) == KBM_PASS, "two keyboards: a PS/2 shift meanwhile");
    mock_key_limit = 16;
    check(kbd_queued("", 0), "two keyboards: the refused break is chosen again");
    check(vxd_kbd_filter(0xaa) == KBM_PASS, "two keyboards: the PS/2 shift goes up");

    kbd_type(0, 0x04);
    replay_keys(down, 1);
    check(vxd_kbd_filter(0xe0) == KBM_PASS, "two keyboards: a prefix at the interrupt");
    check(kbd_queued("\x4b", 1), "two keyboards: an earlier replayed byte opens no way");
    check(vxd_kbd_filter(0x4b) == KBM_PASS && kbd_queued("\x1e", 1),
          "two keyboards: the I2C key follows the sequence");
    check(vxd_kbd_filter(0xcb) == KBM_PASS, "two keyboards: the grey key up");
    replay_keys(release, 1);
    kbd_type(0, 0);
    drain_keys();
    mock_key_stream_size = 0;

    kbd_type(0x02, 0);
    check(kbd_queued("\x2a", 1), "two keyboards: an I2C shift before a replayed one");
    kbd_type(0, 0);
    replay_keys(shift, 2);
    check(kbd_queued("\x2a\xaa", 2),
          "two keyboards: a replayed PS/2 tap leaves no shift down");

    kbd_type(0, 0x04);
    check(vxd_kbd_filter(0xe0) == KBM_PASS, "two keyboards: another prefix at the interrupt");
    replay_keys(release, 1);
    check(kbd_queued("\xcb\x1e", 2), "two keyboards: its end arrives by the replay");
    kbd_type(0, 0);
    drain_keys();
    mock_key_stream_size = 0;

    mock_unhook_fails = 1;
    check(!kbd_release_hook() && kbd_hooked, "two keyboards: a hook that stays refuses the unload");
    mock_unhook_fails = 0;
    check(kbd_release_hook() && !mock_filter_hooked, "two keyboards: the unload unhooks VKD");
    hid_i2c_stop();
    drain_keys();
    fakevm.high = high;
    mock_key_stream = NULL;
    diag_report_fixture = 0;
    hid_test_clear_diag();
}

static int snapshot_removed, snapshot_frees_after_detach;

static void snapshot_remove_while_held(void)
{
    struct hid_i2c_snapshot *snap = hid_i2c_snapshots[0];
    if (!snap || snap->refs != 2) return;
    diag_after_unlock = NULL;
    check(!mock_irq_mask, "I2C snapshot: restores interrupts before copying held data");
    seen_client->detach(test_bus.bdf, 0);
    check(!hid_i2c_snapshots[0] && snap->refs == 1,
          "I2C snapshot: detach unlinks immediately and leaves the last hold");
    snapshot_frees_after_detach = n_heap_free;
    snapshot_removed = 1;
}

static unsigned snapshot_exit_boundaries;
static void snapshot_try_exit(unsigned boundary)
{
    if (hid_snap_in_progress && vxd_control(0x1C, VMH, 0, 0, NULL) && !hid_exit_closed)
        snapshot_exit_boundaries |= boundary;
}

static void snapshot_try_copy_exit(void) { snapshot_try_exit(1); }
static void snapshot_try_free_exit(void *p)
{
    if (p == hid_i2c_snapshots[0]) return;
    if (snapshot_exit_boundaries & 1) snapshot_try_exit(2);
    else if (!(snapshot_exit_boundaries & 4)) snapshot_try_exit(4);
}

static void detach_before_snapshot(void)
{
    snapshot_at_pci_read = NULL;
    seen_client->detach(test_bus.bdf, 0);
}

static void detach_after_snapshot_slot(void)
{
    if (!hid_i2c_snapshots[0]) return;
    diag_after_unlock = NULL;
    seen_client->detach(test_bus.bdf, 0);
}

static void test_snapshot_critical_exit(void)
{
    reset_mocks();
    pnp_init();
    hid_test_clear_diag();
    hid_snap_i2c_refuse(hid_snap_i2c_new(NULL, test_bus.bdf, NULL, 0x15, 1,
        NULL, NULL, 0, 0), RDCH_STEP_IDENTIFY, RDCH_REASON_HID_SETUP, 0, 0);
    check(hid_last_refused != NULL, "snapshot critical exit: begins with a retained snapshot");
    snapshot_locked_free = 0;
    snapshot_watch_free = mock_irq_mask = 1;
    vxd_control(0x06, VMH, 0, 0, NULL);
    snapshot_watch_free = mock_irq_mask = 0;
    check(!snapshot_locked_free && hid_snap_closed,
          "snapshot critical exit: closes admission without a heap call with IF clear");
    hid_test_clear_diag();
}

static unsigned snapshot_serialize_unlocks;

static void snapshot_change_during_copy(void)
{
    if (!hid_snap_in_progress || --snapshot_serialize_unlocks) return;
    diag_after_unlock = NULL;
    hid_snap_i2c_touch_collection(0, 0);
}

static void test_snapshot_closed_admission(void)
{
    struct rdch_i2c_publication publication = {0};
    struct rdch_evidence entry = {0};
    struct hid_i2c_snapshot *refused;
    int index, frees;
    u32 f;

    reset_mocks();
    hid_test_clear_diag();
    serial_exit = SERIAL_RUNNING;
    hid_i2c_closing = hid_exit_closed = hid_unloading = 0;
    refused = hid_snap_i2c_new(NULL, test_bus.bdf, NULL, 0x15, 1, NULL, NULL, 0, 0);
    publication.snapshot = hid_snap_i2c_new(NULL, test_bus.bdf, NULL, 0x16, 1,
                                            NULL, NULL, 0, 0);
    check(refused && publication.snapshot, "late snapshot fixture allocates both pending blocks");
    check(!vxd_control(0x1C, VMH, 0, 0, NULL) && hid_snap_closed,
          "late snapshot: dynamic exit closes admission");
    frees = n_heap_free;
    hid_snap_i2c_refuse(refused, RDCH_STEP_IDENTIFY, RDCH_REASON_HID_SETUP, 0, 0);
    check(!hid_last_refused && n_heap_free == frees + 1,
          "late snapshot: refusal is rejected and freed after exit");
    frees = n_heap_free;
    entry.function = RDCH_FN_I2CHID;
    entry.state = RDCH_STATE_SERVED;
    f = irq_save();
    index = hid_diag_i2c_publish_locked(&entry, test_bus.bdf, 1, NULL, &publication);
    irq_restore(f);
    hid_diag_i2c_finish(&entry, &publication);
    check(index == -1 && !hid_i2c_snapshots[0] && n_heap_free == frees + 1,
          "late snapshot: publication is rejected and freed after exit");
    hid_test_clear_diag();
}

static void test_i2c_snapshot(void)
{
    static u8 answer[RDCH_SN_MAX];
    static struct rdch_hid decoded;
    static const u8 sample[] = { 1, 0x47, 0x82 };
    const u8 *p;
    u32 bytes, length;

    reset_mocks();
    pnp_init();
    hid_test_clear_diag();
    close_bus = fixture_bus;
    close_bus.inventory = close_inventory;
    close_bus.open_bus = close_open;
    close_bus.xfer = close_xfer;
    close_bus.gpio_get = close_gpio;
    close_target = 0;
    close_kind = CLOSE_MOUSE;
    close_nowners = 1;
    close_armed = close_blocked = close_shutdown_done = close_polling = wait_registration = 0;
    close_ready[0] = close_reads[0] = diag_report_id = 0;
    diag_report_fixture = 2;
    snapshot_fail_report = 1;

    snapshot_retry_raw = 1;
    snapshot_hint_reads = 0;
    hid_i2c_core_start();
    hid_i2c_connect(&close_bus, hid_test_version);
    for (length = 0; length < 4; ++length) {
        mock_systime += 600;
        hid_i2c_discover();
    }
    check(snapshot_hint_reads == 1 && hid_last_refused && !hid_last_refused->has_hid &&
          rdch_get16(hid_last_refused->identity + RDCH_SN_ID_ROUTE_DATA +
                     RDCH_SN_ID_I2C_REGISTER) == 1,
          "I2C snapshot: terminal busy retains the register of the rejected read");
    hid_i2c_stop();
    hid_test_clear_diag();
    snapshot_retry_raw = 2;
    hid_i2c_core_start();
    hid_i2c_connect(&close_bus, hid_test_version);
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_REFUSED_START, &length);
    if (p && length >= RDCH_SN_REF_BLOCKS) {
        const u8 *nested = p + RDCH_SN_REF_BLOCKS;
        u32 left = length - RDCH_SN_REF_BLOCKS;
        int descriptor = 0;
        while (left >= RDCH_SN_BLOCK_SIZE) {
            u32 size = rdch_get32(nested + 4);
            if (size > left - RDCH_SN_BLOCK_SIZE) break;
            if (rdch_get32(nested) == RDCH_SN_HID_DESC) descriptor = 1;
            nested += RDCH_SN_BLOCK_SIZE + size;
            left -= RDCH_SN_BLOCK_SIZE + size;
        }
        check(!descriptor, "descriptor refusal: block 23 excludes the rejected read bytes");
    } else check(0, "descriptor refusal: block 23 is present");
    hid_i2c_stop();
    hid_test_clear_diag();
    snapshot_retry_raw = 0;

    hid_i2c_core_start();
    hid_i2c_connect(&close_bus, hid_test_version);
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    check(snapshot_has(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_REFUSED_START),
          "I2C snapshot: holds the failed report read at driver scope");
    close_nowners = 2;
    snapshot_busy_report = 1;
    seen_client->attach(test_bus.bdf + 1);
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_REFUSED_START, &length);
    check(p && rdch_get16(p + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE +
                          RDCH_SN_ID_ROUTE_DATA) == 0x15,
          "I2C snapshot: another device's busy report read preserves the refusal");
    snapshot_busy_report = 0;
    mock_systime += 600;
    hid_i2c_discover();
    bytes = hid_snapshot_answer(1, answer, sizeof(answer));
    check(snapshot_has(answer, bytes, 1, RDCH_SN_BINDING),
          "I2C snapshot: the busy device completes its next start");
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_REFUSED_START, &length);
    check(p && rdch_get16(p + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE +
                          RDCH_SN_ID_ROUTE_DATA) == 0x15,
          "I2C snapshot: the other device starting leaves the refusal in place");
    seen_client->detach(test_bus.bdf + 1, 0);
    seen_client->detach(test_bus.bdf, 0);
    seen_client->attach(test_bus.bdf);
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_REFUSED_START, &length);
    check(p && rdch_get16(p + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE +
                          RDCH_SN_ID_ROUTE_DATA) == 0x15,
          "I2C snapshot: reestablishes the matching refusal before allocation failure");
    seen_client->detach(test_bus.bdf, 0);
    snapshot_fail_report = 0;
    memset(snapshot_trace_count, 0, sizeof(snapshot_trace_count));
    memset(snapshot_traces, 0, sizeof(snapshot_traces));
    snapshot_trace = 1;
    snapshot_fail_alloc_size = sizeof(struct hid_i2c_snapshot);
    seen_client->attach(test_bus.bdf);
    snapshot_fail_alloc_size = snapshot_trace = 0;
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    check(!snapshot_has(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_REFUSED_START),
          "I2C snapshot: matching full start clears refusal even without snapshot allocation");
    seen_client->detach(test_bus.bdf, 0);
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_PLATFORM, &length);
    check(p && !rdch_get32(p + RDCH_SN_PLAT_CONTROLLERS),
          "snapshot inventory: detached controllers leave the current table");
    snapshot_trace = 2;
    seen_client->attach(test_bus.bdf);
    snapshot_trace = 0;
    check(snapshot_trace_count[0] > 0 && snapshot_trace_count[0] < 32 &&
          snapshot_trace_count[0] == snapshot_trace_count[1] &&
          !memcmp(snapshot_traces[0], snapshot_traces[1], sizeof(snapshot_traces[0])),
          "I2C snapshot: startup transactions are identical with snapshot allocation failing");
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    check(!snapshot_has(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_REFUSED_START),
          "I2C snapshot: a full start clears the matching refusal");
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, 0, RDCH_SN_REPORT_DESC, &length);
    check(p && length == sizeof(snapshot_report_desc) + RDCH_SN_DESC_DATA &&
          !memcmp(p + RDCH_SN_DESC_DATA, snapshot_report_desc, sizeof(snapshot_report_desc)),
          "I2C snapshot: report bytes equal the transfer at start");
    if (p) {
        rdch_hid_dump(NULL, &decoded, p + RDCH_SN_DESC_DATA, length - RDCH_SN_DESC_DATA);
        check(decoded.input_bytes[1] == 3 && !decoded.keyboard,
              "I2C snapshot: shared decoder recovers the pointer wire length");
    }
    check(!snapshot_has(answer, bytes, 0, RDCH_SN_FEATURES),
          "I2C snapshot: omits an unused feature that would time out");
    close_polling = 1;
    hid_log_set_level(RDCH_LEVEL_DIAG);
    diag_report_id = 1;
    diag_report_length = 3;
    mock_systime += 100;
    hid_i2c_poll();
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    check(snapshot_has(answer, bytes, 0, RDCH_SN_HID_REPORTS) &&
          snapshot_has(answer, bytes, 0, RDCH_SN_TRANSFER),
          "I2C snapshot: level 2 keeps eligible pointing reports and counters");
    hid_snap_i2c_deliver(0, sample, sizeof(sample), 1);
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    check(!snapshot_has(answer, bytes, 0, RDCH_SN_HID_REPORTS),
          "I2C snapshot: a calibration sample invalidates the capture history");
    hid_snap_i2c_deliver(0, sample, sizeof(sample), 0);
    check(hid_save_level(RDCH_LEVEL_NORMAL), "snapshot fixture sets level 1");
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    check(!snapshot_has(answer, bytes, 0, RDCH_SN_HID_REPORTS) &&
          snapshot_has(answer, bytes, 0, RDCH_SN_TRANSFER),
          "I2C snapshot: level 1 keeps counters and withholds reports");
    check(hid_save_level(RDCH_LEVEL_DIAG), "snapshot fixture restores level 2");
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    check(!snapshot_has(answer, bytes, 0, RDCH_SN_HID_REPORTS),
          "I2C snapshot: raising the level does not restore earlier samples");
    snapshot_removed = 0;
    diag_after_unlock = snapshot_remove_while_held;
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    diag_after_unlock = NULL;
    check(snapshot_removed && snapshot_has(answer, bytes, 0, RDCH_SN_REPORT_DESC),
          "I2C snapshot: an in-progress copy survives device removal");
    check(n_heap_free == snapshot_frees_after_detach + 2,
          "I2C snapshot: last holder frees the descriptor and its staging allocation");
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    check(!snapshot_has(answer, bytes, 0, RDCH_SN_REPORT_DESC),
          "I2C snapshot: a subsequent request cannot read removed descriptors");
    snapshot_at_pci_read = detach_before_snapshot;
    seen_client->attach(test_bus.bdf);
    check(!snapshot_at_pci_read && !hid_i2c_snapshots[0] &&
          rdch_get32(hid_evidence.entry[0] + RDCH_EV_STATE) != RDCH_STATE_SERVED,
          "I2C snapshot: detach before publication leaves no served device or descriptor hold");
    snapshot_at_pci_read = NULL;
    seen_client->detach(test_bus.bdf, 0);
    hid_test_clear_diag();
    diag_after_unlock = detach_after_snapshot_slot;
    seen_client->attach(test_bus.bdf);
    check(!diag_after_unlock && !hid_i2c_snapshots[0] &&
          rdch_get32(hid_evidence.entry[0] + RDCH_EV_STATE) != RDCH_STATE_SERVED,
          "I2C snapshot: detach at publication unlock retires the slot and its hold");
    diag_after_unlock = NULL;
    seen_client->detach(test_bus.bdf, 0);
    seen_client->attach(test_bus.bdf);
    snapshot_removed = 0;
    hid_exit_closed = hid_snap_closed = 0;
    snapshot_exit_boundaries = 0;
    snapshot_caller = answer;
    snapshot_at_caller = snapshot_try_copy_exit;
    snapshot_at_free = snapshot_try_free_exit;
    snapshot_at_copy = snapshot_remove_while_held;
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    snapshot_at_copy = NULL;
    snapshot_at_caller = NULL;
    snapshot_at_free = NULL;
    snapshot_caller = NULL;
    check(snapshot_exit_boundaries == 7,
          "snapshot exit: veto at descriptor release, caller copy and work release");
    p = snapshot_find(answer, bytes, 0, RDCH_SN_REPORT_DESC, &length);
    check(snapshot_removed && p &&
          length == sizeof(snapshot_report_desc) + RDCH_SN_DESC_DATA &&
          !memcmp(p + RDCH_SN_DESC_DATA, snapshot_report_desc, sizeof(snapshot_report_desc)),
          "I2C snapshot: detach at serialization preserves the held descriptor bytes");
    seen_client->attach(test_bus.bdf);
    snapshot_watch_free = 1;
    snapshot_locked_free = 0;
    vxd_control(0x04, VMH, 0, 0, NULL);
    snapshot_watch_free = 0;
    check(!snapshot_locked_free, "snapshot shutdown: heap releases run with interrupts enabled");
    hid_exit_closed = hid_snap_closed = 0;
    seen_client->detach(test_bus.bdf, 0);
    close_point = CLOSE_GPIO;
    snapshot_gpio_unreadable = 1;
    diag_report_fixture = 3;
    seen_client->attach(test_bus.bdf);
    snapshot_gpio_unreadable = 0;
    bytes = hid_snapshot_answer(RDCH_SN_SCOPE_DRIVER, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, RDCH_SN_SCOPE_DRIVER, RDCH_SN_INVENTORY, &length);
    check(p && rdch_get32(p + RDCH_SN_INV_ENTRIES + RDCH_SN_INV_ENTRY_IRQ) == RDCH_INTERRUPT_POLLED &&
          rdch_get32(p + RDCH_SN_INV_ENTRIES + RDCH_SN_INV_ENTRY_CID_COUNT) == RDCH_UNKNOWN,
          "snapshot inventory: reports resolved polling and unknown compatible IDs");
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, 0, RDCH_SN_BINDING, &length);
    check(p && rdch_get32(p + RDCH_SN_BIND_ID) == 9,
          "I2C snapshot: PTP binds the first selected ID rather than the lowest ID");
    hid_log_set_level(RDCH_LEVEL_DIAG);
    diag_report_id = 1;
    diag_report_length = 2;
    mock_systime += 100;
    hid_i2c_poll();
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    p = snapshot_find(answer, bytes, 0, RDCH_SN_TRANSFER, &length);
    check(p && !rdch_get32(p + RDCH_SN_XFER_DELIVERED) &&
          !snapshot_has(answer, bytes, 0, RDCH_SN_HID_REPORTS),
          "I2C snapshot: the unbound ID is not delivered or captured");
    diag_report_id = 9;
    diag_report_length = 4;
    mock_systime += 100;
    hid_i2c_poll();
    bytes = hid_snapshot_answer(0, answer, sizeof(answer));
    check(snapshot_has(answer, bytes, 0, RDCH_SN_HID_REPORTS),
          "I2C snapshot: captures the selected PTP report");
#ifdef RDCH_I2C_TRACE
    {
        static char trace[RDCH_VXD_RING_SIZE + 1];
        u32 got;

        hid_i2c_poll();    /* Same time, so this poll skips the read. */
        diag_report_id = 9;
        mock_systime += 1000;
        hid_i2c_poll();
        hid_log_copy(trace, sizeof(trace) - 1, &got);
        trace[got] = 0;
        check(strstr(trace, "i2c-trace beat ") != NULL &&
              strstr(trace, " no-gpio -1 0 ") != NULL &&
              strstr(trace, " 0006 2\n") != NULL,
              "I2C trace: heartbeat and skipped poll count on the next read");
    }
#endif
    close_point = 0;
    seen_client->detach(test_bus.bdf, 0);
    diag_report_fixture = 4;
    close_kind = CLOSE_SCREEN;
    {
        static const u32 alloc_sizes[] = { 0, sizeof(struct hid_i2c_snapshot), sizeof(struct rdch_hid) };
        unsigned i, taken[3];
        for (i = 0; i < ARRAY_SIZE(alloc_sizes); ++i) {
            unsigned before;
            snapshot_fail_alloc_size = alloc_sizes[i];
            seen_client->attach(test_bus.bdf);
            snapshot_fail_alloc_size = 0;
            before = touch_reports;
            diag_report_id = 2;
            diag_report_length = 5;
            mock_systime += 100;
            hid_i2c_poll();
            taken[i] = touch_reports - before;
            if (!i) {
                bytes = hid_snapshot_answer(0, answer, sizeof(answer));
                p = snapshot_find(answer, bytes, 0, RDCH_SN_TRANSFER, &length);
                check(p && rdch_get32(p + RDCH_SN_XFER_LONG) == 1,
                      "snapshot framing: a long I2C transfer is counted");
            } else {
                check(taken[i] == taken[0],
                      i == 1 ? "snapshot framing: delivery is the same without snapshot" :
                               "snapshot framing: delivery is the same without diagnostic parser");
            }
            before = touch_reports;
            diag_report_id = 2;
            diag_report_length = 4;
            mock_systime += 100;
            hid_i2c_poll();
            check(touch_reports == before + 1,
                  "snapshot framing: valid report reaches touch host");
            seen_client->detach(test_bus.bdf, 0);
        }
        seen_client->attach(test_bus.bdf);
        {
            static const u8 transfers[][2] = {{2,4}, {2,3}, {2,5}, {7,4}};
            for (i = 0; i < ARRAY_SIZE(transfers); ++i) {
                diag_report_id = transfers[i][0];
                diag_report_length = transfers[i][1];
                mock_systime += 100;
                hid_i2c_poll();
            }
            snapshot_input_error = -1;
            mock_systime += 100;
            hid_i2c_poll();
            snapshot_input_error = 0;
            bytes = hid_snapshot_answer(0, answer, sizeof(answer));
            p = snapshot_find(answer, bytes, 0, RDCH_SN_TRANSFER, &length);
            check(p && length == RDCH_SN_TRANSFER_SIZE, "block 18 counter layout");
            if (p && length == RDCH_SN_TRANSFER_SIZE) {
                check(rdch_get32(p + RDCH_SN_XFER_COMPLETED) == 4, "block 18 completed");
                check(rdch_get32(p + RDCH_SN_XFER_DELIVERED) == 4, "block 18 delivered by the accepting touch stub");
                check(rdch_get32(p + RDCH_SN_XFER_SHORT) == 1, "block 18 short");
                check(rdch_get32(p + RDCH_SN_XFER_LONG) == 1, "block 18 long");
                check(rdch_get32(p + RDCH_SN_XFER_UNKNOWN_ID) == 1, "block 18 unknown ID");
                check(rdch_get32(p + RDCH_SN_XFER_FAILURES) == 1, "block 18 failures");
                check(rdch_get32(p + RDCH_SN_XFER_STATUS) == (u32)-1, "block 18 last status");
                check(rdch_get32(p + RDCH_SN_XFER_LONGEST) == 5, "block 18 longest");
            }
            p = snapshot_find(answer, bytes, 0, RDCH_SN_CALIB, &length);
            check(p && length == 92 && !rdch_get32(p + RDCH_SN_CAL_REVISION) &&
                  !rdch_get32(p + RDCH_SN_CAL_CRC) && !rdch_get32(p + RDCH_SN_CAL_STORE_STATE),
                  "block 22 uses the store layout with unknown state");
            hid_snap_i2c_deliver(0, NULL, 0, 1);
        }
        for (i = 0; i < 3; ++i) {
            const u8 *reports;
            unsigned id = i == 1 ? 5 : 2;
            diag_report_id = id;
            diag_report_length = 4;
            mock_systime += 100;
            hid_i2c_poll();
            bytes = hid_snapshot_answer(0, answer, sizeof(answer));
            p = snapshot_find(answer, bytes, 0, RDCH_SN_BINDING, &length);
            check(p && rdch_get32(p + RDCH_SN_BIND_ID) == id &&
                  rdch_get32(p + RDCH_SN_BIND_USAGE) == (id == 2 ? 4 : 2),
                  "snapshot touch: binding tracks the accepted screen or pen");
            reports = snapshot_find(answer, bytes, 0, RDCH_SN_HID_REPORTS, &length);
            check(reports && length == RDCH_SN_REPORT_DATA + 4 && reports[RDCH_SN_REPORT_DATA] == id,
                  "snapshot touch: only the current collection has samples");
            if (i == 1) {
                snapshot_serialize_unlocks = 3;
                diag_after_unlock = snapshot_change_during_copy;
                bytes = hid_snapshot_answer(0, answer, sizeof(answer));
                diag_after_unlock = NULL;
                check(!snapshot_serialize_unlocks &&
                      !snapshot_has(answer, bytes, 0, RDCH_SN_HID_REPORTS),
                      "snapshot touch: a collection change during serialization cancels the copy");
            }
        }
        check(hid_i2c_snapshots[0] && hid_i2c_snapshots[0]->count,
              "snapshot touch: fallback starts with retained touch samples");
        hid_snap_i2c_fallback(0);
        check(hid_i2c_snapshots[0] && !hid_i2c_snapshots[0]->count && !hid_i2c_snapshots[0]->next,
              "snapshot touch: fallback clears the sample ring and write index");
        bytes = hid_snapshot_answer(0, answer, sizeof(answer));
        check(!snapshot_has(answer, bytes, 0, RDCH_SN_HID_REPORTS),
              "snapshot touch: fallback discards samples from the touch collection");
    }
    hid_i2c_stop();
    diag_report_fixture = 0;
    hid_test_clear_diag();
}

enum fresh_request { FRESH_PLATFORM_RESUME, FRESH_HOST_RESUME, FRESH_CORE_START, FRESH_ATTACH };

static enum fresh_request fresh_request;
static unsigned fresh_passes[2];

static void fresh_inventory(struct i2c_inventory_entry *buf, int max, u32 owner,
                            int *total, int *complete)
{
    unsigned index = owner == test_bus.bdf ? 0 : 1;

    ++fresh_passes[index];
    fixture_inventory(buf, max, owner, total, complete);
    if (max) buf[0].owner = owner;
    if (index || fresh_passes[0] != 5) return;
    if (fresh_request == FRESH_PLATFORM_RESUME) {
        seen_client->suspend(owner);
        seen_client->resume(owner);
    } else if (fresh_request == FRESH_HOST_RESUME) {
        hid_i2c_core_suspend();
        hid_i2c_core_start();
    } else if (fresh_request == FRESH_CORE_START) {
        *total = 0;
        hid_i2c_core_start();
    } else {
        seen_client->attach(owner + 1);
    }
}

static void firmware_inventory(struct i2c_inventory_entry *buf, int max, u32 owner,
                               int *total, int *complete)
{
    fixture_inventory(buf, max, owner, total, complete);
    if (max >= 2) strcpy(buf[1].device.resource[0].path, "I2C1");
}

static unsigned firmware_handle_base;
static int firmware_fail_second;

static i2c_handle firmware_open(const char *path, u32 owner)
{
    if (owner != I2C_OWN_NONE || !path) return 0;
    return firmware_handle_base + (!strcmp(path, "I2C1") ? 2 : 1);
}

static int firmware_xfer(i2c_handle h, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    if (h != firmware_handle_base + 1 && h != firmware_handle_base + 2) return I2C_IF_NOT_READY;
    if (firmware_fail_second && h == firmware_handle_base + 2 && wn == 2 && rn != 30)
        return -1;
    return fixture_xfer(1, addr, w, wn, r, rn);
}

static int firmware_register(const struct i2c_client *client)
{
    client->attach(I2C_OWN_NONE);
    return 0;
}

static unsigned firmware_diag_count(unsigned state, unsigned reason)
{
    unsigned i, n = 0;
    if (state) {
        for (i = 0; i < hid_evidence.count; i++) {
            const u8 *raw = hid_evidence.entry[i];
            if (rdch_get32(raw + RDCH_EV_FUNCTION) == RDCH_FN_I2CHID &&
                rdch_get32(raw + RDCH_EV_PCI_LOC) == RDCH_UNKNOWN &&
                rdch_get32(raw + RDCH_EV_STATE) == state &&
                !strcmp((const char *)raw + RDCH_EV_ACPI_PATH, "TPD0")) ++n;
        }
    } else {
        for (i = 0; i < RDCH_RF_SLOTS; i++) {
            struct rdch_refusal r;
            if ((hid_refusal_slots.present & (1U << i)) &&
                rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
                r.id.function == RDCH_FN_I2CHID && r.id.pci_loc == RDCH_UNKNOWN &&
                r.reason == reason && !strcmp(r.id.acpi_path, "TPD0")) ++n;
        }
    }
    return n;
}

static void test_i2c_firmware_bus_identity(void)
{
    struct i2c_bus_if bus = fixture_bus;
    int mode, power, was_shutting_down = shutting_down;
    unsigned saved_mask;
    bus.inventory = firmware_inventory;
    bus.open_bus = firmware_open;
    bus.xfer = firmware_xfer;
    bus.register_client = firmware_register;
    for (mode = 0; mode < 4; ++mode) {
        reset_mocks();
        hid_test_clear_diag();
        memset(&fixture_entry, 0, sizeof(fixture_entry));
        fixture_complete = 1;
        fixture_total = 2;
        fixture_entry.owner = I2C_OWN_NONE;
        fixture_entry.device.descreg = 1;
        fixture_entry.device.nresource = 1;
        fixture_entry.device.resource[0].addr = 0x15;
        strcpy(fixture_entry.device.seg, "TPD0");
        strcpy(fixture_entry.device.resource[0].path, "I2C0");
        mock_i2c = pci_live[0] = touch_device = 1;
        firmware_handle_base = 0;
        fixture_bad_report = mode != 0;
        power = touch_power_writes;
        hid_i2c_core_start();
        hid_i2c_connect(&bus, hid_test_version);
        if (!mode) {
            check(touch_power_writes == power + 2, "I2C firmware buses: both TPD0 devices attach");
            check(firmware_diag_count(RDCH_STATE_SERVED, 0) == 2,
                  "I2C firmware buses: both TPD0 devices have served evidence");
        } else if (mode == 3) {
            shutting_down = 0;
            hid_diag_set_ready();
            thk_hid_diag();
            run_diag_appy();
            saved_mask = diag_saved_mask;
            check(saved_mask == 3 && diag_flushes == 1 && !diag_bad_context,
                  "I2C firmware restart: both same-named refusals reach the registry");
            /* Exercise a version 1 entry written before the owner flag. */
            diag_saved[1][159] = 0;

            hid_i2c_stop();
            memset(&hid_refusal_slots, 0, sizeof(hid_refusal_slots));
            memset(&hid_refusal_once, 0, sizeof(hid_refusal_once));
            memset(hid_refusal_bus, 0, sizeof(hid_refusal_bus));
            hid_evidence.count = 0;
            hid_read_diagnostics();

            fixture_bad_report = 0;
            firmware_fail_second = 1;
            firmware_handle_base = 8;
            hid_i2c_core_start();
            hid_i2c_connect(&bus, hid_test_version);
            check(firmware_diag_count(RDCH_STATE_SERVED, 0) == 1 &&
                  firmware_diag_count(RDCH_STATE_DECLINED, 0) == 1 &&
                  rdch_get32(hid_refusal_slots.record[0] + RDCH_RF_STEP) == RDCH_STEP_CLEARED,
                  "I2C firmware restart: only the recovered bus clears its saved refusal");
            check(hid_refusal_slots.present == saved_mask &&
                  rdch_get32(hid_refusal_slots.record[1] + RDCH_RF_REASON) == RDCH_REASON_HID_SETUP &&
                  rdch_get32(hid_refusal_slots.record[1] + RDCH_RF_ATTEMPT) == 2,
                  "I2C firmware restart: repeated failure increments the original slot");
            firmware_fail_second = 0;
        } else {
            check(firmware_diag_count(RDCH_STATE_DECLINED, 0) == 2 &&
                  firmware_diag_count(0, RDCH_REASON_HID_SETUP) == 2,
                  "I2C firmware buses: terminal failures retain separate evidence and refusals");
            fixture_bad_report = 0;
            fixture_total = 1;
            if (mode == 1) {
                seen_client->suspend(I2C_OWN_NONE);
                seen_client->resume(I2C_OWN_NONE);
            } else {
                seen_client->detach(I2C_OWN_NONE, 0);
                firmware_handle_base = 2;
                seen_client->attach(I2C_OWN_NONE);
            }
            check(firmware_diag_count(RDCH_STATE_SERVED, 0) == 1 &&
                  firmware_diag_count(RDCH_STATE_DECLINED, 0) == 1 &&
                  firmware_diag_count(0, RDCH_REASON_HID_SETUP) == 1,
                  mode == 1 ? "I2C firmware buses: recovery clears only its own refusal" :
                  "I2C firmware buses: a new handle reuses its controller diagnostics");
        }
        hid_i2c_stop();
        fixture_bad_report = mock_i2c = touch_device = pci_live[0] = 0;
    }
    hid_test_clear_diag();
    shutting_down = was_shutting_down;
}

static void test_i2c_firmware_inventory_restart(void)
{
    struct i2c_bus_if bus = fixture_bus;
    struct rdch_refusal refusal;
    int pass, retry, was_shutting_down = shutting_down;

    reset_mocks();
    hid_test_clear_diag();
    bus.register_client = firmware_register;
    fixture_total = 12;
    fixture_complete = 1;
    fail_i2c_alloc_size = fixture_total * sizeof(fixture_entry);
    for (pass = 0; pass < 2; ++pass) {
        hid_i2c_core_start();
        hid_i2c_connect(&bus, hid_test_version);
        for (retry = 0; retry < 4; ++retry) {
            mock_systime += 600;
            hid_i2c_discover();
        }
        if (!pass) {
            shutting_down = 0;
            hid_diag_set_ready();
            thk_hid_diag();
            run_diag_appy();
            check(diag_saved_mask == 1 &&
                  rdch_refusal_read(&refusal, diag_saved[0], RDCH_RF_SIZE) == RDCH_READ_OK &&
                  refusal.reason == RDCH_REASON_NO_MEMORY && refusal.attempt == 1 &&
                  !refusal.id.acpi_path[0] && !diag_saved[0][160],
                  "I2C firmware restart: inventory allocation failure saves an empty path");
        } else {
            check(hid_refusal_slots.present == 1 &&
                  rdch_refusal_read(&refusal, hid_refusal_slots.record[0], RDCH_RF_SIZE) == RDCH_READ_OK &&
                  refusal.reason == RDCH_REASON_NO_MEMORY && refusal.attempt == 2,
                  "I2C firmware restart: empty-path failure increments the original slot");
        }
        hid_i2c_stop();
        if (!pass) {
            memset(&hid_refusal_slots, 0, sizeof(hid_refusal_slots));
            memset(&hid_refusal_once, 0, sizeof(hid_refusal_once));
            memset(hid_refusal_bus, 0, sizeof(hid_refusal_bus));
            hid_read_diagnostics();
        }
    }
    fail_i2c_alloc_size = 0;
    hid_test_clear_diag();
    shutting_down = was_shutting_down;
}

static void test_i2c_fresh_discovery(void)
{
    static const char *const names[] = {
        "I2C discovery: platform resume on the last retry gets a first pass and four retries",
        "I2C discovery: host resume on the last retry gets a first pass and four retries",
        "I2C discovery: core start on the last retry gets a first pass and four retries",
        "I2C discovery: attach during another pass gets a first pass and four retries"
    };
    struct i2c_bus_if bus = fixture_bus;
    unsigned i, pass, offset, index;
    int budget;

    bus.inventory = fresh_inventory;
    for (i = 0; i < ARRAY_SIZE(names); ++i) {
        reset_mocks();
        hid_test_clear_diag();
        fixture_complete = fixture_total = fixture_not_ready = 1;
        wait_registration = 0;
        memset(&fixture_entry, 0, sizeof(fixture_entry));
        fixture_entry.device.nresource = 1;
        fixture_entry.device.resource[0].addr = 0x15;
        strcpy(fixture_entry.device.resource[0].path, "I2C0");
        fresh_passes[0] = fresh_passes[1] = 0;
        fresh_request = (enum fresh_request)i;
        hid_i2c_core_start();
        hid_i2c_connect(&bus, hid_test_version);
        for (pass = 0; pass < 4; ++pass) {
            mock_systime += 600;
            hid_i2c_discover();
        }
        index = i == FRESH_ATTACH;
        offset = index ? 0 : 5;
        budget = fresh_passes[0] == 5 && fresh_passes[index] == offset;
        for (pass = 1; pass <= 5; ++pass) {
            mock_systime += 600;
            budget &= hid_i2c_discovery_due();
            hid_i2c_discover();
            budget &= fresh_passes[index] == offset + pass;
        }
        mock_systime += 600;
        check(budget && !hid_i2c_discovery_due(), names[i]);
        hid_i2c_stop();
    }
    fixture_not_ready = 0;
    hid_test_clear_diag();
}

static void test_i2c_callback_case(int point, int action, int target, int kind)
{
    int i, before = i2c_allocations, held, other_reads, dx, stopped;
    reset_mocks();
    hid_test_clear_diag();
    close_bus = fixture_bus;
    close_bus.inventory = close_inventory;
    close_bus.open_bus = close_open;
    close_bus.xfer = close_xfer;
    close_bus.gpio_get = close_gpio;
    close_point = point;
    close_action = action;
    close_target = target;
    close_kind = kind;
    close_nowners = point <= CLOSE_GPIO ? 2 : 1;
    close_armed = point >= CLOSE_SETUP;
    close_blocked = close_fired = close_freed_early = close_late_calls = 0;
    close_shutdown_done = close_calls_after = 0;
    memset(close_ready, 0, sizeof(close_ready));
    memset(close_reads, 0, sizeof(close_reads));
    memset(close_sleeps, 0, sizeof(close_sleeps));
    memset(close_power_ons, 0, sizeof(close_power_ons));
    test_heap_enabled = 1;
    close_polling = wait_registration = 0;
    hid_i2c_core_start();
    hid_i2c_connect(&close_bus, hid_test_version);
    for (i = 1; i < close_nowners; i++) seen_client->attach(test_bus.bdf + i);
    if (point <= CLOSE_GPIO) {
        close_polling = 1;
        mock_systime += 100;
        hid_i2c_poll();
        held = m_buttons;
        other_reads = close_reads[1 - target];
        dx = m_dx;
        close_armed = 1;
        mock_systime += 100;
        hid_i2c_poll();
        check(close_fired == 1 && !close_freed_early && !close_calls_after &&
              !close_late_calls && !touch_misuse,
              "I2C callback lifetime: poll retains state through the platform call");
        check(m_buttons == (action == CLOSE_SHUTDOWN ? 0 : 2) &&
              (held & 2) &&
              m_dx - dx == (action != CLOSE_SHUTDOWN || target ? 9 : 0),
              "I2C callback reports: closing device releases buttons and delivers no report");
        if (action != CLOSE_SHUTDOWN) {
            check(close_reads[1 - target] > other_reads,
                  "I2C callback survivor: other device still polls after teardown");
            if (action == CLOSE_REATTACH)
                check(close_ready[target] == 1 && i2c_allocations > before + 2,
                      "I2C callback reattach: replacement device survives the old drop");
        }
    } else {
        stopped = hid_evidence.count;
        check(close_fired == 1 && !close_calls_after && !close_late_calls &&
              i2c_allocations == before + test_heap_count && !stopped,
              "I2C callback discovery: stopped owner publishes no device or refusal");
        if (point == CLOSE_AFTER_POWER && action != CLOSE_NO_HW)
            check(close_power_ons[target] == 1 && close_sleeps[target] == 1 &&
                  test_heap_freed(test_heap_count) == test_heap_count,
                  "I2C setup power: stop after power-on sleeps once and frees memory");
        if (point == CLOSE_BEFORE_POWER)
            check(!close_power_ons[target] && !close_sleeps[target] &&
                  test_heap_freed(test_heap_count) == test_heap_count,
                  "I2C setup power: stop before power-on sends no command and frees memory");
        if (point == CLOSE_AFTER_POWER && action == CLOSE_NO_HW)
            check(close_power_ons[target] == 1 && !close_sleeps[target] &&
                  test_heap_freed(test_heap_count) == test_heap_count,
                  "I2C setup power: detach without hardware sends no sleep and frees memory");
        if (point == CLOSE_POWER_XFER)
            check(close_power_ons[target] == 1 && close_sleeps[target] == 1 &&
                  test_heap_freed(test_heap_count) == test_heap_count,
                  action == CLOSE_NOTIFY ?
                  "I2C setup power: shutdown notification sleeps after power-on returns" :
                  "I2C setup power: host suspend sleeps after power-on returns");
        if (point == CLOSE_SETUP)
            check(close_power_ons[target] == 1 &&
                  close_sleeps[target] == (action == CLOSE_HOST_SUSPEND) &&
                  test_heap_freed(test_heap_count) == test_heap_count,
                  action == CLOSE_HOST_SUSPEND ?
                  "I2C setup power: host suspend during a transfer sleeps after it returns" :
                  "I2C setup power: no sleep after the platform closes a busy owner");
    }
    hid_i2c_stop();
    test_heap_finish();
    check(i2c_allocations == before, "I2C callback lifetime: all allocations released once");
    close_shutdown_done = 0;
    touch_init_result = 3;
}

static void test_i2c_callbacks(void)
{
    int action, target, kind;
    for (action = CLOSE_DETACH; action <= CLOSE_SHUTDOWN; action++) {
        for (target = 0; target < 2; target++)
            for (kind = CLOSE_MOUSE; kind <= CLOSE_SCREEN; kind++)
                test_i2c_callback_case(CLOSE_POLL, action, target, kind);
        test_i2c_callback_case(CLOSE_GPIO, action, 0, CLOSE_MOUSE);
        test_i2c_callback_case(CLOSE_SETUP, action, 0, CLOSE_MOUSE);
        test_i2c_callback_case(CLOSE_BEFORE_POWER, action, 0, CLOSE_MOUSE);
        test_i2c_callback_case(CLOSE_AFTER_POWER, action, 0, CLOSE_MOUSE);
        test_i2c_callback_case(CLOSE_INVENTORY, action, 0, CLOSE_MOUSE);
    }
    test_i2c_callback_case(CLOSE_AFTER_POWER, CLOSE_NO_HW, 0, CLOSE_MOUSE);
    test_i2c_callback_case(CLOSE_SETUP, CLOSE_HOST_SUSPEND, 0, CLOSE_MOUSE);
    test_i2c_callback_case(CLOSE_POWER_XFER, CLOSE_HOST_SUSPEND, 0, CLOSE_MOUSE);
    test_i2c_callback_case(CLOSE_POWER_XFER, CLOSE_NOTIFY, 0, CLOSE_MOUSE);
    test_i2c_callback_case(CLOSE_EMPTY, CLOSE_DETACH, 0, CLOSE_MOUSE);
    test_i2c_callback_case(CLOSE_POLL, CLOSE_REATTACH, 0, CLOSE_MOUSE);
}

static void start_i2c_event_fixture(int owners, unsigned gpio_mask)
{
    reset_mocks();
    hid_test_clear_diag();
    close_bus = fixture_bus;
    close_bus.inventory = close_inventory;
    close_bus.open_bus = close_open;
    close_bus.xfer = close_xfer;
    close_bus.gpio_get = close_gpio;
    close_bus.release = close_release;
    close_point = CLOSE_POLL;
    close_target = 0;
    close_kind = CLOSE_MOUSE;
    close_nowners = owners;
    close_gpio_mask = gpio_mask;
    close_armed = close_blocked = close_shutdown_done = close_late_calls = 0;
    close_fired = close_freed_early = close_calls_after = close_busy_sleeps = 0;
    close_polling = wait_registration = 0;
    memset(close_ready, 0, sizeof(close_ready));
    memset(close_reads, 0, sizeof(close_reads));
    memset(close_sleeps, 0, sizeof(close_sleeps));
    memset(close_power_ons, 0, sizeof(close_power_ons));
    hid_i2c_core_start();
    hid_i2c_connect(&close_bus, hid_test_version);
    if (owners == 2) seen_client->attach(test_bus.bdf + 1);
    close_polling = 1;
    close_gpio_calls = 0;
    close_gpio_mask = 0;
    hid_i2c_set_event_input(1);
}

static void test_i2c_event_reap(int stop)
{
    int before = i2c_allocations, held, blocks, freed;
    unsigned releases = image_releases, owner_drops = owner_releases;

    test_heap_enabled = 1;
    start_i2c_event_fixture(1, 0);
    held = i2c_allocations;
    blocks = test_heap_count;
    freed = test_heap_freed(blocks);
    check(close_power_ons[0] == 1 && held > before && blocks > freed,
          "I2C event reap fixture: device started with live allocations");

    /* Suspend leaves the bus connected so stop can take over the pending reap. */
    /* stop 1: a later stop drains the reap; stop 2: so does a second
       stop after an unload that has already dropped the bus. */
    close_action = stop == 1 ? CLOSE_HOST_SUSPEND : CLOSE_UNLOAD;
    close_image_before = releases;
    close_released_mask = 0;
    close_expect_busy = close_armed = 1;
    mock_systime += 100;
    hid_i2c_poll_event();
    check(close_fired == 1 && close_reads[0] == 1 && !close_freed_early &&
          i2c_allocations == held && test_heap_freed(blocks) == freed,
          "I2C event reap: close during the read keeps allocations live");
    check(!close_sleeps[0] && !close_busy_sleeps &&
          image_releases == releases && owner_releases == owner_drops,
          "I2C event reap: the event sends no sleep and releases no references");
    check(hid_i2c_teardown_busy(), "I2C event reap: teardown stays busy until cleanup");
    check(hid_i2c_appy_wanted(), "I2C event reap: Appy is asked for");

    if (stop) hid_i2c_stop();
    else hid_i2c_reap_deferred();
    check(!hid_i2c_teardown_busy() && close_sleeps[0] == 1 &&
          image_releases == releases + 1 && owner_releases == owner_drops + 1 &&
          test_heap_freed(test_heap_count) == test_heap_count,
          stop == 2 ? "I2C event reap: a second stop after unload drains pending cleanup once" :
          stop ? "I2C event reap: stop drains pending cleanup once" :
                 "I2C event reap: deferred reap sleeps, releases and frees once");

    hid_i2c_reap_deferred();
    hid_i2c_stop();
    check(close_sleeps[0] == 1 && image_releases == releases + 1 &&
          owner_releases == owner_drops + 1,
          "I2C event reap: repeated cleanup sends no additional sleep or releases");
    test_heap_finish();
    check(i2c_allocations == before, "I2C event reap: all heap allocations were released");
    close_expect_busy = 0;
    hid_i2c_set_event_input(0);
}

static void test_i2c_event_partition(void)
{
    start_i2c_event_fixture(2, 1U << 1);
    check(close_power_ons[0] == 1 && close_power_ons[1] == 1,
          "I2C event poll fixture: both devices started");
    close_queued_reports = 1;
    mock_systime += 100;
    hid_i2c_poll_event();
    check(close_reads[0] == 1,
          "I2C event poll: one read of the no-GPIO device with more reports queued");
    /* Setup sampled the wired device's line in task context: the provider
       serves it from its cache, so the event may ask (platform record 0009). */
    check(close_reads[1] == 1 && close_gpio_calls > 0,
          "I2C event poll: one read of the wired device after its line was sampled in setup");
    check(!hid_i2c_teardown_busy() && !hid_i2c_appy_wanted(),
          "I2C event poll: with nothing closing no reap is owed and Appy is not asked for");
    appy_done_ms = plat_ms();
    check(!appy_poll_due(appy_done_ms), "I2C event poll: the timer does not ask for Appy");
    hid_i2c_reap_deferred();

    mock_systime += 100;
    close_gpio_calls = 0;
    hid_i2c_poll();
    check(close_reads[0] == 1 && close_reads[1] == 1 && !close_gpio_calls,
          "I2C Appy poll: leaves both devices to the event");
    hid_i2c_set_event_input(0);
    check(hid_i2c_appy_wanted(), "I2C Appy poll: asked for when the event does not read");
    shutting_down = 0;
    appy_done_ms = plat_ms();
    check(appy_poll_due(appy_done_ms), "I2C Appy poll: the timer asks for it at once");
    {
        int was = started, closed = hid_exit_closed, unloading = hid_unloading;

        hid_exit_closed = hid_unloading = 0;
        started = 1;
        paced_polls = 1;
        fire_timer();
        check(ev_pending & EV_POLL, "I2C Appy poll: a tick of the timer reserves it");
        paced_polls = 0;
        poll_priority = 0;
        ev_pending &= ~EV_POLL;
        cancel_poll_timer();
        started = was;
        hid_exit_closed = closed;
        hid_unloading = unloading;
    }
    mock_systime += 100;
    hid_i2c_poll();
    check(close_reads[0] == 5 && close_reads[1] == 5,
          "I2C Appy poll: event input off restores four reads per device");

    close_queued_reports = 0;
    hid_i2c_stop();
}

/* The production client is linked separately. Its mode ID is passed to the
   mock at init. The fields through errors match the in-tree hi2c layout;
   the event flag and aligned length follow errors in the client build. */
#define EVENT_TOUCH_OFFSET(member) (offsetof(struct hi2c, member) - offsetof(struct hi2c, touch_mode_id))
#define EVENT_TOUCH_APPY (EVENT_TOUCH_OFFSET(errors) + sizeof(u32))

static int capture_event_touch_init(void *state, const u8 *rd, int rdlen,
                                    const struct tw_config *cfg, TOUCHHOST_SINK sink,
                                    void *ctx, u8 *mode, int max, u8 *id)
{
    int len = fixture_touch_init(state, rd, rdlen, cfg, sink, ctx, mode, max, id);
    if (event_touch_fixture && len > 0) {
        event_touch_mode_id = id;
        event_touch_mode_due = id + EVENT_TOUCH_OFFSET(touch_mode_due);
    }
    return len;
}

static int event_touch_pending(int due, u16 length)
{
    u16 held;
    if (!event_touch_mode_id) return 0;
    memcpy(&held, event_touch_mode_id + EVENT_TOUCH_APPY + sizeof(u16), sizeof(held));
    return event_touch_mode_id[EVENT_TOUCH_APPY] == due && held == length;
}

enum event_touch_case { TOUCH_GRACE, TOUCH_MODE_DUE, TOUCH_RESEND_BUSY };

static void test_i2c_event_touch(enum event_touch_case scenario)
{
    int allocated, dx, resets;
    int saved_closed = hid_exit_closed, saved_blocked = hid_pointer_blocked;

    event_touch_fixture = 1;
    event_touch_modes = event_touch_dx = 0;
    event_touch_mode_id = NULL;
    event_touch_mode_due = NULL;
    start_i2c_event_fixture(1, 0);
    hid_exit_closed = hid_pointer_blocked = 0;
    allocated = i2c_allocations;
    resets = touch_resets;
    dx = m_dx;
    check(event_touch_modes == 1 && event_touch_mode_due && hid_i2c_event_wanted(),
          "I2C event touch fixture: touch starts in report mode without GPIO");

    mock_systime += 100;
    if (scenario == TOUCH_MODE_DUE) {
        /* Start at the state left by a busy RESET-time SET_REPORT. */
        if (event_touch_mode_due) *event_touch_mode_due = 1;
        hid_i2c_poll_event();
        check(!close_reads[0] && event_touch_modes == 1 && touch_resets == resets &&
              i2c_allocations == allocated && event_touch_pending(1, 0) &&
              !hid_i2c_event_wanted() && hid_i2c_appy_wanted(),
              "I2C event touch: pending mode defers without a transfer or free");
        hid_i2c_poll();
        check(event_touch_modes == 2 && event_touch_reads_at_mode == 0 && close_reads[0] == 1 &&
              event_touch_mode_due && !*event_touch_mode_due && event_touch_pending(0, 0) &&
              hid_i2c_event_wanted() && !hid_i2c_appy_wanted(),
              "I2C Appy touch: sends the pending mode before its first input read");
    } else if (scenario == TOUCH_RESEND_BUSY) {
        event_touch_dx = 11;
        hid_i2c_poll_event();
        event_touch_resend_failures = 2;
        hid_i2c_poll();
        check(event_touch_modes == 2 && event_touch_reads_at_mode == 1 &&
              close_reads[0] == 1 && event_touch_pending(1, 5) &&
              !hid_i2c_event_wanted() && touch_resets == resets && m_dx == dx,
              "I2C Appy touch: busy resend leaves the held report due without a new read");

        mock_systime += 40;
        hid_i2c_poll_event();
        check(close_reads[0] == 1 && event_touch_pending(1, 5),
              "I2C event touch: cannot read while Appy owns the busy report");
        hid_i2c_poll();
        check(event_touch_modes == 3 && event_touch_reads_at_mode == 1 &&
              event_touch_pending(0, 0) && hid_i2c_event_wanted() &&
              touch_resets == resets + 1 && m_dx == dx + 11,
              "I2C Appy touch: terminal resend failure delivers the original held motion");
        mock_systime += 40;
        hid_i2c_poll_event();
        hid_i2c_poll();
        check(touch_resets == resets + 1 && m_dx == dx + 11,
              "I2C Appy touch: empty polls do not deliver the held motion again");
    } else {
        event_touch_dx = 3;
        hid_i2c_poll_event();
        check(close_reads[0] == 1 && event_touch_modes == 1 && touch_resets == resets &&
              i2c_allocations == allocated && event_touch_pending(1, 5) &&
              !hid_i2c_event_wanted() && m_dx == dx,
              "I2C event touch: holds mouse input without a mode write or free");
        mock_systime += 40;
        hid_i2c_poll_event();
        check(close_reads[0] == 1 && event_touch_pending(1, 5),
              "I2C event touch: skips a device with a held report");
        hid_i2c_poll();
        check(event_touch_modes == 2 && event_touch_reads_at_mode == 1 &&
              event_touch_pending(0, 0) && hid_i2c_event_wanted() &&
              touch_resets == resets && m_dx == dx,
              "I2C Appy touch: resends mode from the held report before reading again");

        mock_systime += 40;
        event_touch_dx = 5;
        hid_i2c_poll_event();
        check(event_touch_pending(0, 0) && hid_i2c_event_wanted() && m_dx == dx,
              "I2C event touch: drops a mouse report inside the grace period at read time");
        hid_i2c_poll();
        check(touch_resets == resets && event_touch_modes == 2 && m_dx == dx,
              "I2C Appy touch: keeps touch mode during grace");

        mock_systime += TOUCH_MODE_GRACE_MS + 1;
        event_touch_dx = 7;
        hid_i2c_poll_event();
        check(event_touch_pending(1, 5) && event_touch_modes == 2 &&
              touch_resets == resets && i2c_allocations == allocated && m_dx == dx,
              "I2C event touch: holds post-grace report without falling back");
        hid_i2c_poll();
        check(touch_resets == resets + 1 && event_touch_modes == 2 &&
              event_touch_pending(0, 0) && m_dx == dx + 7,
              "I2C Appy touch: falls back and delivers the held motion once");
        mock_systime += 40;
        hid_i2c_poll_event();
        hid_i2c_poll();
        check(touch_resets == resets + 1 && m_dx == dx + 7,
              "I2C touch fallback: subsequent empty polls do not replay motion");
    }
    hid_i2c_set_event_input(0);
    hid_i2c_stop();
    hid_exit_closed = saved_closed;
    hid_pointer_blocked = saved_blocked;
    event_touch_fixture = 0;
    event_touch_resend_failures = 0;
    event_touch_mode_id = NULL;
    event_touch_mode_due = NULL;
}

static void test_i2c_deferred_sleep(void)
{
    static const struct {
        int action, in_flight_sleep, idle_sleep, power_ons, busy_sleeps;
        const char *test;
    } cases[] = {
        { CLOSE_NOTIFY, 1, 1, 1, 0, "I2C sleep: shutdown notification sleeps idle and in-flight devices once" },
        { CLOSE_HOST_SUSPEND, 1, 1, 1, 0, "I2C sleep: host suspend sleeps idle and in-flight devices once" },
        { CLOSE_HOST_RESUME, 0, 1, 2, 0, "I2C sleep: nested resume keeps the restarted device awake" },
        { CLOSE_HOST_RESUSPEND, 1, 2, 2, 1, "I2C sleep: a second suspend sleeps only the restarted device" },
        { CLOSE_UNLOAD, 1, 1, 1, 0, "I2C sleep: unload teardown sleeps idle and in-flight devices once" },
        { CLOSE_SHUTDOWN, 0, 1, 1, 0, "I2C sleep: a closed owner gets no late command" },
        { CLOSE_NO_HW, 0, 0, 1, 0, "I2C sleep: detach without hardware issues no sleep command" }
    };
    unsigned i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        int before = i2c_allocations;
        unsigned releases = image_releases;
        reset_mocks();
        hid_test_clear_diag();
        close_bus = fixture_bus;
        close_bus.inventory = close_inventory;
        close_bus.open_bus = close_open;
        close_bus.xfer = close_xfer;
        close_bus.release = close_release;
        close_point = CLOSE_POLL;
        close_action = cases[i].action;
        close_target = 0;
        close_kind = CLOSE_MOUSE;
        close_nowners = 2;
        close_armed = close_blocked = close_shutdown_done = close_late_calls = 0;
        close_fired = close_freed_early = close_calls_after = close_busy_sleeps = 0;
        close_polling = wait_registration = 0;
        memset(close_ready, 0, sizeof(close_ready));
        memset(close_reads, 0, sizeof(close_reads));
        memset(close_sleeps, 0, sizeof(close_sleeps));
        memset(close_power_ons, 0, sizeof(close_power_ons));
        test_heap_enabled = 1;
        hid_i2c_core_start();
        hid_i2c_connect(&close_bus, hid_test_version);
        seen_client->attach(test_bus.bdf + 1);
        check(close_power_ons[0] == 1 && close_power_ons[1] == 1,
              "I2C sleep fixture: both devices started");
        close_image_before = releases;
        close_owners_released = owner_releases;
        close_released_mask = 0;
        close_expect_busy = 1;
        close_polling = close_armed = 1;
        mock_systime += 100;
        hid_i2c_poll();
        check(close_fired == 1 && !close_freed_early && !close_calls_after &&
              !close_late_calls && close_busy_sleeps == cases[i].busy_sleeps &&
              close_sleeps[0] == cases[i].in_flight_sleep && close_sleeps[1] == cases[i].idle_sleep &&
              close_power_ons[0] == cases[i].power_ons && close_power_ons[1] == cases[i].power_ons,
              cases[i].test);
        if (cases[i].action != CLOSE_HOST_SUSPEND && cases[i].action != CLOSE_HOST_RESUME &&
            cases[i].action != CLOSE_HOST_RESUSPEND && cases[i].action != CLOSE_NO_HW)
            check(image_releases == releases + 1 && owner_releases == close_owners_released + 2,
                  "I2C sleep: shutdown releases the two owners and image once");
        close_expect_busy = close_shutdown_done = 0;
        hid_i2c_stop();
        test_heap_finish();
        check(i2c_allocations == before && image_releases == releases + 1,
              "I2C sleep: all allocations and the image reference were released");
    }
    test_i2c_event_reap(0);
    test_i2c_event_reap(1);
    test_i2c_event_reap(2);
    test_i2c_event_partition();
    test_i2c_event_touch(TOUCH_GRACE);
    test_i2c_event_touch(TOUCH_MODE_DUE);
    test_i2c_event_touch(TOUCH_RESEND_BUSY);
}

static void test_i2c_busy_deferred_sleep(void)
{
    static const struct {
        int busy, elapsed, close, unload, busy_calls, sleeps;
        const char *name;
    } cases[] = {
        { 1, 0, 0, 0, 1, 1, "I2C deferred sleep retries one busy result" },
        { 8, 0, 0, 0, 3, 0, "I2C deferred sleep gives up after three busy results" },
        { 1, 10, 0, 0, 1, 0, "I2C deferred sleep stops when its time budget expires" },
        { 1, 0, 1, 0, 1, 0, "I2C deferred sleep stops when the platform closes the owner" },
        { 1, 0, 0, 1, 1, 1, "I2C deferred sleep prevents unload while the retry holds references" }
    };
    unsigned i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        int before = i2c_allocations;
        unsigned images = image_releases, owner_refs = owner_releases;
        u32 clock_step = mock_systime_step;

        reset_mocks();
        hid_test_clear_diag();
        if (cases[i].unload) {
            static_boot = deferred_boot = shutting_down = hid_exit_closed = 0;
            dyn_state = DYN_NEW;
            check(!vxd_control(0x1B, VMH, 0, 0, 0), "I2C deferred sleep fixture: dynamic load");
            hid_cancel_arrival();
        }
        close_bus = fixture_bus;
        close_bus.inventory = close_inventory;
        close_bus.open_bus = close_open;
        close_bus.xfer = close_xfer;
        close_bus.release = close_release;
        close_point = CLOSE_POLL;
        close_action = CLOSE_NOTIFY;
        close_target = 0;
        close_kind = CLOSE_MOUSE;
        close_nowners = 1;
        close_blocked = close_shutdown_done = close_late_calls = 0;
        close_armed = close_fired = close_freed_early = close_polling = wait_registration = 0;
        close_ready[0] = close_reads[0] = close_sleeps[0] = close_power_ons[0] = 0;
        test_heap_enabled = 1;
        hid_i2c_core_start();
        check(!hid_i2c_connect(&close_bus, hid_test_version) && close_power_ons[0] == 1,
              "I2C deferred sleep fixture: device started");
        close_expect_busy = 1;
        close_image_before = images;
        close_released_mask = 0;
        deferred_busy_left = cases[i].busy;
        deferred_busy_calls = 0;
        deferred_elapsed = cases[i].elapsed;
        deferred_close_on_retry = cases[i].close;
        deferred_unload_on_retry = cases[i].unload;
        deferred_unload_result = 0;
        close_armed = close_polling = 1;
        mock_systime_step = 0;
        mock_systime += 100;
        hid_i2c_poll();
        mock_systime_step = clock_step;

        test_heap_finish();
        check(close_fired == 1 && !close_freed_early && !close_late_calls &&
              !deferred_close_on_retry && !deferred_unload_on_retry &&
              deferred_unload_result == cases[i].unload &&
              deferred_busy_calls == cases[i].busy_calls && close_sleeps[0] == cases[i].sleeps &&
              image_releases == images + 1 && owner_releases == owner_refs + 1 &&
              i2c_allocations == before, cases[i].name);
        deferred_busy_left = deferred_busy_calls = close_expect_busy = 0;
        deferred_close_on_retry = deferred_unload_on_retry = 0;
        if (cases[i].unload)
            check(!vxd_control(0x1C, VMH, 0, 0, 0) && dyn_state == DYN_NEW,
                  "I2C deferred sleep allows unload after all references drain");
    }
}

static void test_i2c_sleep_budget(void)
{
    static const struct {
        int action, in_flight, busy, elapsed, attempts, sleeps;
        const char *name;
    } cases[] = {
        { CLOSE_SUSPEND, 0, 2, 0, 2, 1, "I2C sleep budget: platform suspend retries idle device inside callback" },
        { CLOSE_SUSPEND, 0, 8, 0, 3, 0, "I2C sleep budget: platform suspend stops after three busy attempts" },
        { CLOSE_SUSPEND, 0, 2, 4, 2, 0, "I2C sleep budget: platform suspend stops at eight milliseconds" },
        { CLOSE_SUSPEND, 1, 2, 0, 0, 0, "I2C sleep budget: platform suspend skips device in flight" },
        { CLOSE_SHUTDOWN, 0, 2, 0, 2, 1, "I2C sleep budget: platform shutdown retries idle device inside callback" },
        { CLOSE_SHUTDOWN, 1, 2, 0, 2, 1, "I2C sleep budget: platform shutdown retries idle device while another read is in flight" },
        { CLOSE_UNLOAD, 0, 8, 0, 3, 0, "I2C sleep budget: host shutdown counts the immediate attempt" },
        { CLOSE_UNLOAD, 0, 2, 4, 2, 0, "I2C sleep budget: host shutdown times immediate and deferred attempts together" },
        { CLOSE_UNLOAD, 1, 8, 0, 3, 0, "I2C sleep budget: host shutdown allows three attempts after an in-flight read" },
        { CLOSE_UNLOAD, 1, 2, 4, 2, 0, "I2C sleep budget: host shutdown stops at eight milliseconds after an in-flight read" }
    };
    unsigned i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        int before = i2c_allocations;
        int companion = cases[i].in_flight && cases[i].action == CLOSE_SHUTDOWN;
        u32 clock_step = mock_systime_step;

        reset_mocks();
        hid_test_clear_diag();
        close_bus = fixture_bus;
        close_bus.inventory = close_inventory;
        close_bus.open_bus = close_open;
        close_bus.xfer = close_xfer;
        close_bus.release = close_release;
        close_point = CLOSE_POLL;
        close_action = cases[i].action;
        close_target = companion;
        close_kind = CLOSE_MOUSE;
        close_nowners = 1 + companion;
        close_armed = close_blocked = close_shutdown_done = close_late_calls = 0;
        close_fired = close_freed_early = close_calls_after = close_polling = wait_registration = 0;
        close_ready[0] = close_reads[0] = close_sleeps[0] = close_power_ons[0] = 0;
        close_ready[1] = close_reads[1] = close_sleeps[1] = close_power_ons[1] = 0;
        test_heap_enabled = 1;
        hid_i2c_core_start();
        check(!hid_i2c_connect(&close_bus, hid_test_version) && close_power_ons[0] == 1,
              "I2C sleep budget fixture: device started");
        if (companion) {
            seen_client->attach(test_bus.bdf + 1);
            check(close_power_ons[1] == 1, "I2C sleep budget fixture: second device started");
        }
        close_expect_busy = 1;
        close_image_before = image_releases;
        close_released_mask = 0;
        deferred_busy_left = cases[i].busy;
        deferred_busy_calls = 0;
        deferred_elapsed = cases[i].elapsed;
        mock_systime_step = 0;

        if (cases[i].in_flight) {
            close_armed = close_polling = 1;
            mock_systime += 100;
            hid_i2c_poll();
            check(close_fired == 1 && !close_freed_early && !close_late_calls,
                  "I2C sleep budget fixture: stop interrupted an admitted read");
        } else if (cases[i].action == CLOSE_SUSPEND) {
            seen_client->suspend(test_bus.bdf);
            close_blocked = 1;
        } else if (cases[i].action == CLOSE_SHUTDOWN) {
            seen_client->shutdown();
            close_shutdown_done = 1;
        } else {
            hid_i2c_stop();
        }

        check(deferred_busy_calls == cases[i].attempts && close_sleeps[0] == cases[i].sleeps &&
              !close_calls_after && !close_late_calls, cases[i].name);
        deferred_busy_left = deferred_busy_calls = close_expect_busy = close_shutdown_done = 0;
        mock_systime_step = clock_step;
        hid_i2c_stop();
        test_heap_finish();
        check(i2c_allocations == before, "I2C sleep budget: all allocations were released");
    }
}

static void test_hid_i2c_client(void)
{
    u32 detail;
    unsigned calls;
    int reads, writes, descs, sleeps;
    reset_mocks();
    hid_test_clear_diag();
    dyn_state = DYN_NEW;
    vxd_control(0x1B, VMH, 0, 0, 0);
    hid_cancel_arrival();
    hid_diag_ready = 0;
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    hid_test_version = 0x121;
    hid_test_bus = &fixture_bus;
    calls = hid_test_bus_calls;
    i2c_arrive();
    check(hid_test_bus_calls == calls && !image_adds &&
          hid_test_reason(RDCH_FN_I2CHID, &detail) == 3,
          "I2C client: 0121h holds before calling service 1");
    hid_test_version = 0x122;
    hid_settings_off |= 1U << HID_I2C;
    i2c_arrive();
    check(hid_test_bus_calls == calls && !image_adds,
          "I2C client: own disable option holds before calling service 1");
    hid_settings_off &= ~(1U << HID_I2C);
    fixture_bus.version = 2;
    i2c_arrive();
    check(hid_test_bus_calls == calls + 1 && !image_adds &&
          hid_last_refusal[HID_I2C].reason == 11 && recorded_interface_version(2),
          "I2C client: version 2 refused with the version value");
    fixture_bus.version = 1;
    fixture_bus.size--;
    i2c_arrive();
    check(!image_adds && hid_last_refusal[HID_I2C].reason == 11 &&
          recorded_interface_version(1), "I2C client: short table refused");
    fixture_bus.size++;
    fixture_bus.gpio_get = NULL;
    i2c_arrive();
    check(!image_adds && hid_last_refusal[HID_I2C].reason == 11,
          "I2C client: null function refused");
    fixture_bus.gpio_get = gpio_get;

    touch_device = 1;
    pci_live[0] = 1;
    i2c_revoked = 0;
#ifdef HID_I2C_CLIENT_H
    hid_i2c_core_start();
#endif
    fixture_total = 12;
    fixture_complete = 1;
    fixture_entry.owner = test_bus.bdf;
    fixture_entry.probed = 1;
    fixture_entry.device.nresource = 1;
    fixture_entry.device.resource[0].addr = 0x15;
    fixture_entry.device.descreg = 0xFFFF;
    wait_registration = 10;
    i2c_arrive();
    check(image_adds == 1 && registrations == 1 && !owner_adds,
          "I2C client: NOT_READY holds exactly one image reference");
    check(image_add_masked,
          "I2C client: arrival pins the image before leaving the DDB lookup window");
    for (calls = 0; calls < 5; ++calls) dispatch_events();
    check(registrations == 1 && mock_retry_timer && mock_last_timeout_ms == 50,
          "I2C client: five dispatches without the timeout do not retry registration");
    fire_hid_retry();
    dispatch_events();
    check(registrations == 2 && mock_retry_timer,
          "I2C client: first retry timeout gives one registration attempt");
    wait_registration = 0;
    fire_hid_retry();
    dispatch_events();
    check(image_adds == 1 && registrations == 3 && owner_adds == 1 &&
          touch_desc_reads && inventory_calls > 1 && inventory_size >= fixture_total,
          "I2C client: retry replays attach and grows the inventory buffer");

    sleeps = touch_sleep_writes;
    if (owner_adds) seen_client->detach(test_bus.bdf, 1);
    check(touch_sleep_writes == sleeps + 1 && owner_releases == 1 &&
          sleep_at_release == (unsigned)touch_sleep_writes,
          "I2C client: detach sleeps before releasing its owner");
    reads = touch_poll_reads;
#ifdef HID_I2C_CLIENT_H
    hid_i2c_poll();
#endif
    check(owner_releases == 1 && touch_poll_reads == reads, "I2C client: no reads after detach");

    touch_only = 1;
    touch_init_result = TOUCHHOST_NOMODE;
    fail_i2c_alloc_size = i2c_stub_TouchHostSize();
    if (owner_adds) seen_client->attach(test_bus.bdf);
    fail_i2c_alloc_size = 0;
    descs = touch_desc_reads;
    calls = touch_inits;
    hid_i2c_core_start();
    check(touch_desc_reads > descs && touch_inits == calls + 1,
          "I2C client: a touch-only node retries after touch-host allocation fails");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    touch_only = 0;
    touch_init_result = 3;

    fixture_total = 1;
    fixture_complete = 0;
    descs = touch_desc_reads;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(touch_desc_reads == descs && !inventory_reason(15),
          "I2C inventory: uncertain scan skips probed entries and defers refusal");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    fixture_entry.probed = 0;
    fixture_entry.owner = I2C_OWN_UNKNOWN;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(!inventory_reason(14), "I2C inventory: unresolved owner waits for retries");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    fixture_entry.owner = test_bus.bdf;
    fixture_total = 8;
    fixture_entry.device.descreg = 1;
    fixture_not_ready = 1;
    strlcpy(fixture_entry.device.seg, "TPD0", sizeof(fixture_entry.device.seg));
    strlcpy(fixture_entry.device.resource[0].path, "I2C0", sizeof(fixture_entry.device.resource[0].path));
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(inventory_reason(16) && touch_desc_reads == descs,
          "I2C inventory: full ACPI list records reason 16 and null handle performs no transfer");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    fixture_not_ready = 0;
    fixture_complete = 1;
    fixture_total = 0;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(inventory_reason(17), "I2C inventory: complete empty PCI inventory records reason 17");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    fixture_total = 1;
    fixture_entry.device.descreg = 0xFFFF; /* NVS-valued _DSM yields no platform hint. */
    fixture_desc_reg = 0x20;
    fixture_nack_reg = 1;
    fixture_desc_count = 0;
    writes = touch_power_writes;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(fixture_desc_count == 2 && fixture_desc_trace[0] == 1 &&
          fixture_desc_trace[1] == 0x20 && touch_power_writes > writes && !inventory_reason(18),
          "I2C descriptor: NVS-valued _DSM falls back past a NACK to 0020h");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);

    fixture_entry.device.descreg = 0x1234;
    fixture_desc_reg = 2;
    fixture_nack_reg = 0xFFFF;
    fixture_desc_count = 0;
    writes = touch_power_writes;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(fixture_desc_count == 7 && fixture_desc_trace[0] == 0x1234 &&
          fixture_desc_trace[1] == 1 && fixture_desc_trace[2] == 0x20 &&
          fixture_desc_trace[3] == 0 && fixture_desc_trace[4] == 0x30 &&
          fixture_desc_trace[5] == 0x10 && fixture_desc_trace[6] == 2 &&
          touch_power_writes > writes, "I2C descriptor: wrong hint tries all six registers in order");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);

    fixture_nack_reg = 0x1234;
    fixture_desc_count = 0;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(fixture_desc_count == 1 && fixture_desc_trace[0] == 0x1234,
          "I2C descriptor: NACK at the hint stops immediately");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);

    fixture_entry.device.descreg = 0xFFFF;
    fixture_desc_reg = 0x1234;
    fixture_desc_count = 0;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(fixture_desc_count == 6 && inventory_reason(18),
          "I2C inventory: no hint and all six fail records reason 18");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);

    fixture_desc_reg = 1;
    fixture_nack_reg = 0xFFFF;
    hid_log_init(RDCH_LEVEL_NORMAL);
    fixture_addref_error = I2C_IF_NOT_READY;
    calls = owner_adds;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(owner_adds == calls && inventory_reason(RDCH_REASON_CONTROLLER_OPEN),
          "I2C attach: rejected owner reference records reason 13");
    check(pnp_findstr(hid_log_head()->text,
                      "i2c: could not acquire the platform I2C controller reference") != NULL,
          "I2C attach: rejected owner reference is logged at level 1");
    fixture_addref_error = 0;

    fixture_total = 2;
    fixture_entry.device.descreg = 1;
    strlcpy(fixture_entry.device.seg, "TPD1", sizeof(fixture_entry.device.seg));
    fixture_cancel_setup = 1;
    fixture_open_count = 0;
    calls = hid_evidence.count;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(fixture_open_count == 2 && hid_evidence.count == calls + 1,
          "I2C client: cancellation of a second attempt cannot publish the first descriptor");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    fixture_cancel_setup = 0;
    fixture_total = 1;
    fixture_bad_report = 1;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    check(recorded_setup_failure(3, -1),
          "I2C setup: a failed report descriptor read is recorded with its step and result");
    fixture_bad_report = 0;
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    fixture_entry.device.descreg = 0xFFFF;

    {
        struct i2c_inventory_entry saved = fixture_entry;
        struct rdch_refusal r;
        static const char descriptor_line[] = "i2c: 00:15.0 addr 15: HID descriptor address not read\n";
        static const char empty_line[] = "i2c: no HID over I2C device in the platform inventory\n";

        hid_test_clear_diag();
        hid_log_init(RDCH_LEVEL_NORMAL);
        memset(&fixture_entry, 0, sizeof(fixture_entry));
        fixture_entry.owner = test_bus.bdf;
        fixture_entry.probed = 1;
        fixture_entry.device.descreg = 0xFFFF;
        fixture_entry.device.nresource = 1;
        fixture_entry.device.resource[0].addr = 0x15;
        touch_bad_descriptor = 1;
        fixture_desc_count = 0;
        descs = touch_desc_reads;
        writes = touch_power_writes;
        if (owner_adds) seen_client->attach(test_bus.bdf);
        check(fixture_desc_count == 6 && touch_desc_reads == descs + 1 &&
              writes == touch_power_writes,
              "I2C inventory: an ACK with a bad 30-byte descriptor never gets powered up");
        hid_i2c_core_start();
        check(fixture_desc_count == 6 && i2c_refusal_at(test_bus.bdf, 0x15, &r) &&
              r.reason == RDCH_REASON_HID_DESC_ADDR && r.attempt == 1 &&
              !r.id.acpi_path[0] && i2c_lines(descriptor_line) == 1,
              "I2C inventory: six bad probe registers give one addressed reason 18 and line");
        check(i2c_refusal_at(test_bus.bdf, RDCH_UNKNOWN, &r) &&
              r.reason == RDCH_REASON_ACPI_NOT_PRESENT && i2c_lines(empty_line) == 1,
              "I2C inventory: a bad probe descriptor leaves the controller inventory empty");
        if (owner_adds) seen_client->detach(test_bus.bdf, 0);
        touch_bad_descriptor = 0;
        fixture_entry = saved;
    }
    fixture_entry.device.nresource = 2;
    fixture_entry.device.resource[0].addr = 0x16;
    fixture_entry.device.resource[1].addr = 0x15;
    strlcpy(fixture_entry.device.resource[1].path, fixture_entry.device.resource[0].path,
            sizeof(fixture_entry.device.resource[1].path));
    fixture_no_reset = 1;
    {
        u32 step = mock_systime_step;
        mock_systime_step = 0;
        if (owner_adds) seen_client->attach(test_bus.bdf);
        mock_systime_step = step;
    }
    printf("I2C reset wait: %lu ms\n", fixture_reset_elapsed);
    check(fixture_reset_elapsed >= 1000 && fixture_reset_elapsed <= 1020 &&
          inventory_reason(RDCH_REASON_HID_RESET),
          "I2C reset wait: transfer time counts and the refusal records elapsed time");
    descs = touch_desc_reads;
    mock_systime += 600;
    hid_i2c_poll();
    check(touch_desc_reads == descs,
          "I2C client: pointer poll does not repeat a terminal reset");
    hid_i2c_core_start();
    check(touch_desc_reads == descs,
          "I2C client: a later inventory scan skips a terminal device");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    fixture_no_reset = 0;
    fixture_entry.probed = 1;
    fixture_entry.device.nresource = 1;
    fixture_entry.device.resource[0].addr = 0x15;

    fixture_not_ready = 1;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    fixture_not_ready = 0;
    descs = touch_desc_reads;
    mock_systime += 600;
    hid_i2c_poll();
    check(touch_desc_reads == descs,
          "I2C client: pointer poll does not perform transient discovery");
    {
        int previous_started = started;
        u32 previous_timer = poll_timer;
        started = 1;
        fire_timer();
        check(touch_desc_reads == descs,
              "I2C client: timer only queues transient discovery");
        dispatch_events();
        started = previous_started;
        if (!previous_timer) cancel_poll_timer();
    }
    check(touch_desc_reads > descs,
          "I2C client: timer event retries transient discovery");
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);

    fixture_not_ready = 1;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    {
        int previous_started = started;
        u32 previous_timer = poll_timer;
        int i, before = inventory_calls;
        started = 1;
        for (i = 0; i < 6; ++i) {
            mock_systime += 600;
            fire_timer();
            dispatch_events();
        }
        started = previous_started;
        if (!previous_timer) cancel_poll_timer();
        check(inventory_calls == before + 4,
              "I2C client: timer stops after four transient retries per owner");
    }
    if (owner_adds) seen_client->detach(test_bus.bdf, 0);
    fixture_not_ready = 0;
    if (owner_adds) seen_client->attach(test_bus.bdf);
    fixture_complete = 0;
#ifdef HID_I2C_CLIENT_H
    hid_i2c_core_start();     /* Re-read the inventory with a running device. */
#endif
    touch_busy_reads = 1;
    reads = touch_poll_reads;
    mock_systime += 2000;
#ifdef HID_I2C_CLIENT_H
    hid_i2c_poll();
    hid_i2c_poll();
#endif
    check(touch_poll_reads == reads + 2 && !touch_busy_reads,
          "I2C client: uncertain inventory keeps the device and BUSY leaves the read due");

    sleeps = touch_sleep_writes;
    if (owner_adds) seen_client->suspend(test_bus.bdf);
    check(touch_sleep_writes == sleeps + 1, "I2C client: suspend sleeps");
    reads = touch_poll_reads;
#ifdef HID_I2C_CLIENT_H
    hid_i2c_poll();
#endif
    check(touch_sleep_writes == sleeps + 1 && touch_poll_reads == reads,
          "I2C client: suspended owner is not read");
    fixture_complete = 1;
    descs = touch_desc_reads;
    if (owner_adds) seen_client->resume(test_bus.bdf);
    check(touch_desc_reads > descs, "I2C client: resume reopens and resets its device");
    sleeps = touch_sleep_writes;
    if (owner_adds) seen_client->shutdown();
    check(touch_sleep_writes == sleeps + 1 && image_releases == 1,
          "I2C client: shutdown sleeps before releasing the image");
    vxd_control(0x1C, VMH, 0, 0, 0);
    check(image_releases == 1, "I2C client: shutdown followed by exit releases once");

    check(!vxd_control(0x1B, VMH, 0, 0, 0), "I2C client: dynamic reload");
    hid_cancel_arrival();
    hid_diag_ready = 0;
    wait_registration = 4;
    mock_retry_timeout_fail = 1;
    i2c_arrive();
    calls = registrations;
    dispatch_events();
    check(image_adds == 2 && image_releases == 1 && !mock_retry_timer &&
          registrations == calls,
          "I2C client: failed timeout allocation leaves the retry pending without queuing");
    mock_retry_timeout_fail = 0;
    started = 1;
    fire_timer();
    dispatch_events();
    check(mock_retry_timer && registrations == calls,
          "I2C client: poll timer rearms a retry after timeout allocation failure");
    started = 0;
    cancel_poll_timer();
    hid_diag_shutdown();
    check(mock_retry_timer && !vxd_control(0x1C, VMH, 0, 0, 0) &&
          !mock_retry_timer && image_releases == 2,
          "I2C client: dynamic exit cancels registration retry and releases the image");
    dispatch_events();
    check(image_releases == 2, "I2C client: no release after dynamic exit");

    check(!vxd_control(0x1B, VMH, 0, 0, 0), "I2C client: reload before System_Exit");
    hid_cancel_arrival();
    hid_diag_ready = 0;
    wait_registration = 4;
    i2c_arrive();
    check(mock_retry_timer && !vxd_control(0x05, VMH, 0, 0, 0) && !mock_retry_timer,
          "I2C client: System_Exit cancels the retry timeout");
    /* The next case installs a fresh VxD image. */
    dyn_state = DYN_NEW;
    hid_exit_closed = shutting_down = 0;
    test_i2c_callbacks();
}

static void test_hid_platform_i2c(void)
{
    int descs, reads, sleeps;
    reset_mocks();
    bss_pending = 0;
    vxd_control(0x1B, VMH, 0, 0, 0);
    hid_cancel_arrival();
    hid_diag_ready = 0;
    hid_test_bus = i2cif_get();
    mock_plat_ddb = (u32)hid_test_plat;
    hid_test_caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    hid_test_version = 0x122;
    cb = &cb_storage;
    cb->opts = 0;
    nacpi = 0;
    mock_i2c = pci_live[0] = touch_device = 1;
    i2c_revoked = 0;
    i2cif_image_ready();
    i2cif_owner_started(test_bus.bdf);
    descs = touch_desc_reads;
#ifdef HID_I2C_CLIENT_H
    hid_i2c_core_start();
#endif
    i2c_arrive();
    check(touch_desc_reads > descs && i2cif_image_busy(),
          "I2C platform table: real registration replays a running owner and pins the image");
    sleeps = touch_sleep_writes;
    check(i2cif_owner_suspended(test_bus.bdf, 1, NULL) && touch_sleep_writes == sleeps + 1,
          "I2C platform table: suspend sends sleep while the bus is open");
    descs = touch_desc_reads;
    i2cif_owner_started(test_bus.bdf);
    check(touch_desc_reads > descs, "I2C platform table: resume reopens the owner's device");
    sleeps = touch_sleep_writes;
    check(i2cif_owner_stopping(test_bus.bdf, 1, i2c_bus_off_one) &&
          touch_sleep_writes == sleeps + 1 && !pci_live[0],
          "I2C platform table: HID sleep precedes actual hardware retirement");
    reads = touch_poll_reads;
#ifdef HID_I2C_CLIENT_H
    hid_i2c_poll();
#endif
    check(touch_poll_reads == reads, "I2C platform table: retired owner receives no reads");
    hid_diag_shutdown();
    check(!vxd_control(0x1C, VMH, 0, 0, 0) && !i2cif_image_busy(),
          "I2C platform table: dynamic exit releases the registered image reference");
}

/* Intercept the call from the TouchHostInit mock defined after this include. */
#define fixture_touch_init capture_event_touch_init
