/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "hidlog.h"

#ifdef PKG_HID
#include "vxddiag.h"

#ifdef RDCH_I2C_TRACE
/* Keep the formatting buffer out of the I2C setup stack frame. */
void hid_log_i2c_setup(u32 ms, unsigned device, int follows, int has_pin,
                       unsigned pin, int readable, int seen)
{
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "i2c-trace setup %lu %u %s %d %u %d %d\n",
            ms, device, follows ? "follows" : "polling", has_pin, pin, readable, seen));
}
#endif

#define HID_SERIAL_SIZE 2048U
static struct rdch_log_ring hid_ring;
static int serial_enabled;
static char serial_queue[HID_SERIAL_SIZE];
static unsigned serial_first, serial_count;
static u32 serial_dropped;

void hid_log_set_serial(int enabled)
{
    serial_enabled = enabled;
}

int hid_log_serial_enabled(void)
{
    return serial_enabled;
}

/* The callers have already formatted the bytes. Keep their order under
 * the same lock as the head and serial queue. */
static void hid_log_append(const char *line, u32 n)
{
    u32 i;
    unsigned next;

    rdch_ring_append(&hid_ring, line, n);
    if (!serial_enabled || !n) return;
    if (n > HID_SERIAL_SIZE - serial_count) {
        if (serial_dropped != (u32)-1) ++serial_dropped;
    } else {
        next = serial_first + serial_count;
        for (i = 0; i < n; ++i)
            serial_queue[(next + i) % HID_SERIAL_SIZE] = line[i];
        serial_count += n;
    }
    hid_queue_diagnostics();
}

static void hid_log_absorb(void)
{
    /* Every append and copy empties the shared ring, so it holds one short
       burst. The lock protects this buffer, which is too large for the stack. */
    static char buf[2048];
    u32 n;

    log_copy(buf, sizeof(buf), &n);
    if (n) {
        log_init();
        hid_log_append(buf, n);
    }
}

void hid_log_copy(char *dst, u32 max, u32 *outlen)
{
    u32 f = irq_save();

    hid_log_absorb();
    *outlen = rdch_ring_copy(&hid_ring, dst, max);
    irq_restore(f);
}

int hid_log_serial_pending(void)
{
    return serial_count || serial_dropped;
}

void hid_log_serial_clear(void)
{
    serial_first = serial_count = 0;
    serial_dropped = 0;
}

/* Only the diagnostics event consumes the queue. Take at most the bytes
 * present on entry so interrupt producers cannot keep the event running. */
void hid_log_serial_drain(void)
{
    char chunk[128];
    unsigned remaining, i, n;
    u32 f, dropped;

    f = irq_save();
    remaining = serial_count;
    dropped = serial_dropped;
    serial_dropped = 0;
    irq_restore(f);

    while (remaining) {
        f = irq_save();
        n = MIN(remaining, MIN(sizeof(chunk), serial_count));
        if (!n) {
            irq_restore(f);
            break;
        }
        for (i = 0; i < n; ++i)
            chunk[i] = serial_queue[(serial_first + i) % HID_SERIAL_SIZE];
        serial_first = (serial_first + n) % HID_SERIAL_SIZE;
        serial_count -= n;
        irq_restore(f);

        for (i = 0; i < n; ++i) plat_putc(chunk[i]);
        remaining -= n;
    }
    if (dropped) {
        /* The head and ring keep the original lines. */
        n = ksnprintf(chunk, sizeof(chunk), "serial log: dropped %lu lines\n", dropped);
        for (i = 0; i < n; ++i) plat_putc(chunk[i]);
    }
}
#endif

static struct rdch_log_head log_head = { RDCH_LEVEL_NORMAL, RDCH_LEVEL_NORMAL, 0, 0, { 0 } };

void hid_log_init(u32 level_read)
{
#ifdef PKG_HID
    u32 f = irq_save();
    rdch_ring_init(&hid_ring);
    log_init();
#endif
    rdch_log_init(&log_head, level_read);
#ifdef PKG_HID
    irq_restore(f);
#endif
}

int hid_log_set_level(u32 level)
{
    return rdch_log_set_level(&log_head, level);
}

const struct rdch_log_head *hid_log_head(void)
{
    return &log_head;
}

void hid_log_emit(const char *line, int length)
{
    rdch_u32 n = 0;
#ifdef PKG_HID
    u32 f;
#endif

    /* ksnprintf returns the length before truncation. */
    while (length > 0 && line[n]) {
        ++n;
        --length;
    }
#ifdef PKG_HID
    f = irq_save();
#endif
    rdch_log_capture(&log_head, line, n);
#ifdef PKG_HID
    hid_log_absorb();
    hid_log_append(line, n);
    irq_restore(f);
#else
    kprintf("%s", line);
#endif
}
