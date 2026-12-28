/* i2c.c - HID over I2C: touchpads and touch screens of notebooks on the DesignWare I2C
   controllers of the Intel LPSS (PCI functions or ACPI devices) and of the AMD FCH (dwi2c.c).
   The devices come from the ACPI tables: every PNP0C50 / ACPI0C50 device with its
   I2cSerialBus address, the controller that resource names, the HID descriptor register that
   _DSM function 1 returns and its GpioInt line. Without such a device the usual touchpad
   addresses and descriptor registers are tried on the LPSS PCI functions. When the GpioInt
   pad can be read (gpio.c) and follows the device's interrupt at its reset, the input
   register is read only while the line is asserted; otherwise it is polled. Touchpads go to
   ptp.c in touchpad mode. On 9x, touch screens and pens can use the touch host;
   other pointers go to the HID mouse code.
   /NOI2C turns it off. */
#include "usb.h"
#include "i2cbus.h"
#ifdef WIN9X
#include "touchhost.h"

extern long vxd_touch_config(const char *name, long dflt, int *found);
int hid_mouse_fallback_id(const struct hiddev *h);      /* hidmouse.c */
void hid_mouse_use_fallback(struct hiddev *h);
#endif
#ifndef PKG_HID
#include "i2cif_private.h"
#else
#include "i2cif.h"
#endif
#ifdef PKG_HID
#include "hidi2c.h"
#ifdef RDCH_DOS_MODULE
#include "rdchi2c.h"
#endif

#ifndef RDCH_DOS_MODULE
#include "hidlog.h"
#endif
#include "vxddiag.h"
struct hid_i2c_owner;
#endif
#include "hidtrace.h"
#if defined(WIN9X) && !defined(RDCH_DOS_MODULE)
/* Keyboards are served on Windows 95, 98 and Me. */
#define HID_I2C_KBD
#include "hidkeyboard.h"
u8 plat_kbd_leds(void);
int plat_key_admit(const u8 *sc, int n);
void plat_kbd_bound(int delta);
#define KBD_PRESENT(d) ((d)->kbd != NULL)
#else
#define KBD_PRESENT(d) 0
#endif

/* RDCHID.VXD keeps the Status census; the DOS module has none. */
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
#define HID_I2C_STATUS 1
#endif

#ifdef HID_I2C_STATUS
#include "vxdcal.h"
#include "rdchbind.h"
#define I2C_CAPTURING(d) ((d)->status_slot && vxdcal_capturing((d)->status_slot - 1))
#endif

#ifndef I2C_CAPTURING
#define I2C_CAPTURING(d) 0
#endif

#ifdef HID_I2C_STATUS
#define MAXHI2C HID_STATUS_I2C_SLOTS
#else
#define MAXHI2C     4
#endif
#define MAXACPI     8
#define RESET_TIMEOUT_MS 1000UL
#define TOUCH_MODE_GRACE_MS 200UL

struct hi2c {
#ifdef PKG_HID
    i2c_handle bus;
    struct hid_i2c_owner *owner;
    int evidence, descriptor_found, raw_descriptor, closing;
    u16 raw_reg;
    struct hid_i2c_snapshot *snapshot;
    struct rdch_evidence report_evidence;
    int powered, in_xfer, sleep_due;
    unsigned sleep_attempts;
    u32 sleep_started;
    char bus_path[sizeof(((struct acpi_hidi2c *)0)->resource[0].path)];
    u32 first_address;
    char acpi_path[sizeof(((struct acpi_hidi2c *)0)->seg)];
    char pnp_hid[sizeof(((struct acpi_hidi2c *)0)->hid)];
    u32 reset_waited;
    int setup_step, setup_result;   /* for the refusal record */
#else
    struct i2cbus *bus;
#endif
    u8 addr;
    u16 descreg;
    u8 desc[30];
    u16 inreg, inlen, cmdreg, datareg;
    u8 *buf;
    struct ptp *ptp;
    struct hiddev *mouse;
#ifdef HID_I2C_KBD
    struct hi2c_kbd *kbd;
#endif
#ifdef WIN9X
    void *touch;
#ifdef HID_I2C_STATUS
    unsigned status_slot;
#endif
    u8 touch_mode[55];           /* hid_cmd leaves room for headers and an extended ID */
    u8 touch_mode_id, touch_mode_len;
    u8 touch_mode_resent;        /* a mouse collection report arrived in touch mode: the mode was sent again once */
    u8 touch_mode_due;           /* the mode write met a busy bus after a RESET: send it before the next read */
    u32 touch_resent_at;
#endif
    u8 reset_pending;
    u32 reset_started;
    u32 last, idle;
    u32 errors;
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    /* The input event left this device's mode write, fallback or held
       report (held_len) to the Appy poll. */
    u8 appy_due;
    u8 gpio_sampled;            /* gpio_get answered in task context: cached for the image */
    u16 held_len;
#endif
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
    u32 trace_ms, trace_polls, trace_reads, trace_since_read;
    int trace_allowed;
#endif
    char gctl[32];              /* GpioInt controller, "" when the line is not used */
    u16 gpin;
    int *buttons;
    u8 gact;                    /* pad level while the interrupt is asserted */
};

static struct hi2c devs[MAXHI2C];
static int ndev;
#ifdef PKG_HID
static const struct i2c_bus_if *hid_bus_if;
static u32 hid_platform_version;
static int image_ref, registered, core_ready, host_suspended;
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
#define HID_EVENT_INPUT
/* event_input: no-GPIO devices are read by the input event, the rest by
   Appy. reap_due: the event left the last active hold, Appy reaps. */
static int event_input, reap_due, event_reading;
#endif
static volatile int changing;
static int active;
static const int owner_mode = 1;
static int buttons[MAXHI2C], button_slots[MAXHI2C];
#else
static struct acpi_hidi2c adevs[MAXACPI], legacy_devs[MAXACPI];
static int legacy_count;
static u32 resource_rates[MAXACPI][4];
static u32 native_owners[MAXACPI];
static struct {
    u32 owner, key;
    int live;
} cached_routes[MAXACPI][4];
static u8 astarted[MAXACPI];
static u32 attempted_owner[MAXACPI];
static int buttons[MAXHI2C], button_slots[MAXHI2C];
static int owner_mode;
static u32 start_owner_id = I2C_OWN_ALL;
static volatile int start_cancelled;
static volatile int intree_hold;
volatile int i2c_busy;
static int nacpi = -1;
static u32 pci_tried[8];
static int npci_tried;
enum pci_refusal {
    PCI_REFUSAL_MISSING, PCI_REFUSAL_OPEN, PCI_REFUSAL_ACPI_FULL,
    PCI_REFUSAL_ACPI_UNKNOWN, PCI_REFUSAL_SETUP, PCI_REFUSAL_ACPI_PARTIAL
};
static struct {
    u32 owner;
    u8 reason;
} pci_start_refused[8];
static int npci_start_refused;

int i2c_intree_held(void) { return intree_hold; }
#endif

#ifdef PKG_HID
static struct hi2c *setup_device;
static void setup_failure_sleep(struct hi2c *d);
static int setup_cancelled(i2c_handle bus);
static void leave_active(void);

static int device_unavailable(const struct hi2c *d)
{
    return d->closing || !hid_bus_if ||
           (d == &devs[ndev] && setup_cancelled(d->bus));
}

static int device_xfer(struct hi2c *d, const u8 *w, int wn, u8 *r, int rn)
{
    int result;
    const struct i2c_bus_if *bus;
    u32 f = irq_save();
    if (device_unavailable(d)) {
        irq_restore(f);
        return I2C_IF_NOT_READY;
    }
    bus = hid_bus_if;
    d->in_xfer = 1;
    irq_restore(f);
    result = bus->xfer(d->bus, d->addr, w, wn, r, rn);
    f = irq_save();
    if (!result && d == setup_device && wn == 4 && w[2] == 0 && w[3] == 8) {
        int i;
        /* A resumed instance owns power at this address as soon as SET_POWER succeeds. */
        for (i = 0; i < ndev; ++i)
            if (devs[i].closing && devs[i].bus == d->bus && devs[i].addr == d->addr)
                devs[i].sleep_due = 0;
        d->powered = 1;
    }
    d->in_xfer = 0;
    if (device_unavailable(d)) result = I2C_IF_NOT_READY;
    irq_restore(f);
    return result;
}

#define DEVICE_XFER(d, w, wn, r, rn) device_xfer(d, w, wn, r, rn)
#else
#define DEVICE_XFER(d, w, wn, r, rn) i2c_xfer((d)->bus, (d)->addr, w, wn, r, rn)
#define DEVICE_GPIO gpio_get
#endif

#ifdef PKG_HID
/* Keep a closing device's sink reserved until its engine has been destroyed. */
enum { BUTTON_FREE, BUTTON_LIVE, BUTTON_CLOSING };

static void deliver_buttons(int source, int absolute, int x, int y, int dz, int dw)
{
    int i, combined = 0;
    for (i = 0; i < MAXHI2C; i++)
        if (button_slots[i] == BUTTON_LIVE) combined |= buttons[i];
#ifdef RDCH_DOS_MODULE
    if (absolute) rdch_mod_mouse_abs(source, x, y, dz, dw, combined);
#else
    (void)source;
    if (absolute) plat_mouse_abs(x, y, dz, dw, combined);
#endif
    else plat_mouse(x, y, dz, dw, combined);
}
#endif

static void owner_report(void *ctx, int absolute, int x, int y, int dz, int dw, int b)
{
#ifdef PKG_HID
    int source = (int *)ctx - buttons;
    if (button_slots[source] != BUTTON_LIVE) return;
    *(int *)ctx = b;
    deliver_buttons(source, absolute, x, y, dz, dw);
#else
    int i, combined = 0;
    *(int *)ctx = b;
    for (i = 0; i < MAXHI2C; i++) if (button_slots[i]) combined |= buttons[i];
    if (absolute) plat_mouse_abs(x, y, dz, dw, combined);
    else plat_mouse(x, y, dz, dw, combined);
#endif
}

static u16 le16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }

static int reg_read(struct hi2c *d, u16 reg, u8 *buf, int n)
{
    u8 w[2];
    w[0] = (u8)reg;
    w[1] = (u8)(reg >> 8);
    return DEVICE_XFER(d, w, 2, buf, n);
}

/* command register: opcode with report type / ID, then data register data */
static int hid_cmd(struct hi2c *d, int op, int type, int id, const u8 *data, int dn)
{
    u8 b[64];
    int n = 0, k;
    b[n++] = (u8)d->cmdreg;
    b[n++] = (u8)(d->cmdreg >> 8);
    b[n++] = (u8)((type << 4) | (id >= 15 ? 15 : id));
    b[n++] = (u8)op;
    if (id >= 15) b[n++] = (u8)id;
    if (data) {
        int size = 2 + (id ? 1 : 0) + dn;
        b[n++] = (u8)d->datareg;
        b[n++] = (u8)(d->datareg >> 8);
        b[n++] = (u8)size;
        b[n++] = (u8)(size >> 8);
        if (id) b[n++] = (u8)id;
        for (k = 0; k < dn && n < (int)sizeof(b); k++) b[n++] = data[k];
    }
    return DEVICE_XFER(d, b, n, NULL, 0);
}

/* A touch pad's Pad Type, which says whether its button is separate: GET_REPORT of
   the feature. A pad that gives none, or no answer, stays a clickpad. A bus that is
   busy or not ready is returned, for the set-up to be tried again. */
static int read_pad_type(struct hi2c *d)
{
    u8 id = 0, w[7], r[72];                 /* as long as the NT reader takes */
    int bytes = ptp_type_report(d->ptp, &id), n = 0, len, result;

    len = 2 + (id ? 1 : 0) + bytes;
    if (!bytes || len > (int)sizeof(r)) return 0;
    w[n++] = (u8)d->cmdreg;
    w[n++] = (u8)(d->cmdreg >> 8);
    w[n++] = (u8)(0x30 | (id >= 15 ? 15 : id));         /* feature report */
    w[n++] = 2;                                         /* GET_REPORT */
    if (id >= 15) w[n++] = id;
    w[n++] = (u8)d->datareg;
    w[n++] = (u8)(d->datareg >> 8);
    result = DEVICE_XFER(d, w, n, r, len);
    if (result == I2C_XFER_BUSY || result == I2C_IF_NOT_READY) return result;
    if (!result && le16(r) == len && (!id || r[2] == id)) ptp_set_type(d->ptp, r + len - bytes, bytes);
    return 0;
}

static int start_reset(struct hi2c *d)
{
    int r = hid_cmd(d, 1, 0, 0, NULL, 0);

    d->reset_pending = !r;
    d->reset_started = plat_ms();
    return r;
}

static void expire_reset(struct hi2c *d, u32 now)
{
    if (d->reset_pending && now - d->reset_started >= RESET_TIMEOUT_MS)
        d->reset_pending = 0;
}

/* HID over I2C 1.0, RESET. An empty poll can carry the same length. */
static int reset_complete(struct hi2c *d, u16 len)
{
    expire_reset(d, plat_ms());
    if (len || !d->reset_pending) return 0;
    d->reset_pending = 0;
    return 1;
}

#ifdef HID_I2C_KBD
#ifdef PKG_HID
#define KBD_GONE(d) device_unavailable(d)
#else
#define KBD_GONE(d) 0
#endif
#include "i2c-kbd.inc"
#endif
/* The keyboard's repeat and lock lights, once a pass. The repeat is for a
   pass that knows of no report still waiting; the lights do not depend on
   that. */
#if !defined(HID_I2C_KBD)
#define KBD_TICK(d, now, tick) ((void)0)
#elif defined(HID_EVENT_INPUT)
#define KBD_TICK(d, now, tick) do { if (kbd_poll((d), (now), !event, (tick))) (d)->appy_due = 1; } while (0)
#else
#define KBD_TICK(d, now, tick) kbd_poll((d), (now), 1, (tick))
#endif
#ifdef HID_I2C_KBD
#define KBD_HELD(d) ((d)->kbd && (d)->kbd->ring.Repeat.Active)
#else
#define KBD_HELD(d) 0
#endif


#ifdef PKG_HID
static int publish_device(struct hi2c *d, unsigned reason, const struct acpi_hidi2c *a, int starting);
#ifdef HID_I2C_STATUS
static void i2c_cal_stop(struct hi2c *d);
#endif
static u32 setup_owner_id(void);
static void snapshot_setup_failure(struct hi2c *d, const struct acpi_hidi2c *a,
                                   const u8 *rd, int rd_status);
#endif

#ifdef PKG_HID
static int setup_transient(int result)
{
    return result == I2C_XFER_BUSY || result == I2C_IF_NOT_READY;
}
#else
static int setup_cancelled(struct i2cbus *bus);
#endif

#ifdef WIN9X
static long touch_config(void *ctx, const char *name, long dflt, int *found)
{
    long value;
    (void)ctx;
    /* Record 0002, 21.3: feedback belongs to the agent; I2C uses translate mode. */
    if (!tw_stricmp(name, "TouchFeedback") || !tw_stricmp(name, "TouchNative")) return dflt;
    if (tw_stricmp(name, "TouchZoomCtrlHold")) return vxd_touch_config(name, dflt, found);
    value = vxd_touch_config(name, 1500, found);
    *found = 1;
    return value >= 0 && value <= 10000 ? value : 1500;
}

static void touch_output(void *ctx, const struct touchhost_event *event)
{
    if (event->kind == TOUCHHOST_POINTER) {
        owner_report(ctx, 1, event->data.pointer.x, event->data.pointer.y,
                     event->data.pointer.wheel, event->data.pointer.hwheel,
                     event->data.pointer.buttons);
    } else if (event->kind == TOUCHHOST_KEY) {
        u8 keys[2];
        int n = 0;
        if (event->data.key.scan & TOUCHHOST_SCAN_E0) keys[n++] = 0xE0;
        keys[n++] = (u8)(event->data.key.scan | (event->data.key.make ? 0 : 0x80));
        plat_key(keys, n);
    }
}

static int touch_set_mode(struct hi2c *d)
{
    int numbered = d->touch_mode_id != 0;
    return hid_cmd(d, 3, 3, d->touch_mode_id, d->touch_mode + numbered,
                   d->touch_mode_len - numbered);
}

static void touch_drop(struct hi2c *d)
{
    TouchHostReset(d->touch);
    kfree(d->touch);
    d->touch = NULL;
}

static void touch_fallback(struct hi2c *d)
{
#ifdef HID_I2C_STATUS
    /* The mouse collection is outside the census, so the screen and pen rows go. */
    u32 f;
    i2c_cal_stop(d);
    f = irq_save();
    hid_status_i2c_stop(d->status_slot);
    d->status_slot = 0;
    irq_restore(f);
#endif
    touch_drop(d);
    hid_mouse_use_fallback(d->mouse);
#ifdef PKG_HID
    if (d->mouse && !device_unavailable(d)) {
        hid_snap_i2c_fallback(d->evidence);
        publish_device(d, 0, NULL, 0);
    }
#endif
}

static void *touch_start(struct hi2c *d, const u8 *rd, int rdlen, int *slot, int *nomem)
{
#ifdef PKG_HID
    /* The active scan owns setup, including registry callbacks. */
    static struct tw_config cfg;
#else
    struct tw_config cfg;
#endif
    void *state;
    int len;
    if (!TouchHostEnabled(touch_config, NULL)) return NULL;
    state = kmalloc(TouchHostSize());
    if (!state) {
#ifdef PKG_HID
        *nomem = 1;
#endif
        return NULL;
    }
    TouchHostLoadConfig(&cfg, touch_config, NULL);
    len = TouchHostInit(state, rd, rdlen, &cfg, touch_output, slot,
                        d->touch_mode, sizeof(d->touch_mode), &d->touch_mode_id);
    if (len == TOUCHHOST_NOMODE) return state;
    if (len > 0 && setup_cancelled(d->bus)) {
        /* A stop arrived during the registry reads: create no mode write on a closing bus. */
        TouchHostReset(state);
        kfree(state);
        *nomem = 1;
        return NULL;
    }
    if (len > 0) {
        /* Prepare the legacy pointer before switching: when the device is seen reporting through its
           mouse collection although the mode was set (read_input), the mode is sent again once and
           then the poll path uses this pointer. */
        d->mouse = owner_mode ? hid_mouse_new_checked(rd, rdlen, nomem) : hid_mouse_new(rd, rdlen);
        d->touch_mode_len = (u8)len;
        if (!*nomem) {
            int r = touch_set_mode(d);
            if (!r) return state;
            /* A busy bus took no part of the write: the device stays untried (retried by the owner start). */
#ifdef PKG_HID
            d->setup_result = r;
            if (setup_transient(r)) *nomem = 1;
#else
            if (r == I2C_XFER_BUSY && owner_mode) *nomem = 1;
#endif
        }
        TouchHostReset(state);                  /* a live host is reset before it is disposed of */
        if (*nomem) {
            kfree(state);
            return NULL;
        }
        hid_mouse_use_fallback(d->mouse);
    }
    kfree(state);
    return NULL;
}
#endif

/* the interrupt line: 1 asserted, 0 not, -1 unknown */
static int irq_line(struct hi2c *d)
{
    int v;
    if (!d->gctl[0]) return -1;
#ifdef PKG_HID
    if (device_unavailable(d)) return I2C_IF_NOT_READY;
    v = hid_bus_if->gpio_get(d->gctl, d->gpin);
    if (device_unavailable(d)) return I2C_IF_NOT_READY;
#ifdef HID_EVENT_INPUT
    /* Platform record 0009: after one answer in task context, the provider
       serves this path and pin from its cache, with no lookup or mapping,
       for the image's lifetime. Only then may the input event ask. */
    if (v >= 0 && !event_reading) d->gpio_sampled = 1;
#endif
#else
    v = DEVICE_GPIO(d->gctl, d->gpin);
#endif
    if (v < 0) return -1;
    return v == d->gact;
}

#ifdef HID_I2C_STATUS
static void publish_activity(struct hi2c *d)
{
    u32 f = irq_save();
    if (d->status_slot) {
        unsigned activity = d->touch ? TouchHostActivity(d->touch) : 0;
        u32 pad = 0, screen = 0, pen = 0;
        if (d->ptp)
            pad = RDCH_ST_S_ACTIVITY_AVAILABLE |
                  (ptp_touching(d->ptp) ? RDCH_ST_S_TOUCHING : 0);
        if (d->touch) {
            screen = RDCH_ST_S_ACTIVITY_AVAILABLE |
                     (activity & TOUCHHOST_FINGER_DOWN ? RDCH_ST_S_TOUCHING : 0);
            pen = RDCH_ST_S_ACTIVITY_AVAILABLE |
                  (activity & TOUCHHOST_PEN_IN_RANGE ? RDCH_ST_S_PEN_IN_RANGE : 0) |
                  (activity & TOUCHHOST_PEN_DOWN ? RDCH_ST_S_TOUCHING : 0);
        }
        hid_status_i2c_activity(d->status_slot, pad, screen, pen);
    }
    irq_restore(f);
}
#endif


#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
static void trace_poll(struct hi2c *d, u32 now)
{
    if (d->trace_polls && now - d->trace_ms >= 1000) {
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "i2c-trace beat %lu %u %lu %lu %lu\n",
                now, (unsigned)(d - devs), d->trace_polls, d->trace_reads, d->idle));
        d->trace_ms = now;
        d->trace_polls = d->trace_reads = 0;
    }
    ++d->trace_polls;
    ++d->trace_since_read;
}

static void trace_read(struct hi2c *d, u32 start, int line, int result)
{
    const char *reason = !d->gctl[0] ? "no-gpio" : line == 1 ? "irq" : "watchdog";

    ++d->trace_reads;
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "i2c-trace read %lu %u %s %d %d %u %04x %lu\n",
            start, (unsigned)(d - devs), reason, line, result, result ? 0 : d->inlen,
            result ? 0 : le16(d->buf), d->trace_since_read));
    d->trace_since_read = 0;
}
#endif

#ifdef HID_EVENT_INPUT
/* The input event never writes a mode or frees the touch host. */
static int defer_to_appy(struct hi2c *d, u16 held)
{
    d->appy_due = 1;
    d->held_len = held;
    return held ? 1 : 0;
}

static int process_input(struct hi2c *d, u16 len, int replay);
#endif

static int read_input(struct hi2c *d
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
                      , int line
#endif
                      )
{
    u16 len;
    int result;
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
    u32 start;
#endif
#ifdef HID_EVENT_INPUT
    if (d->held_len) {
        /* A held report from a busy mode resend pauses this device's
           touch input until the next Appy poll can retry it. */
        if (event_reading) return I2C_XFER_BUSY;
        result = process_input(d, d->held_len, 1);
        if (result != I2C_XFER_BUSY) d->held_len = 0;
        return result;
    }
    if (event_reading && d->touch_mode_due && d->touch) return defer_to_appy(d, 0);
#endif
#ifdef WIN9X
    if (d->touch_mode_due && d->touch) {
        int mode = touch_set_mode(d);
#ifdef PKG_HID
        if (device_unavailable(d)) return I2C_IF_NOT_READY;
#endif
        if (mode == I2C_XFER_BUSY) return mode;
        d->touch_mode_due = 0;
        if (mode) touch_fallback(d);
    }
#endif
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
    start = d->trace_allowed ? plat_ms() : 0;
#endif
    result = DEVICE_XFER(d, NULL, 0, d->buf, d->inlen);
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
    if (d->trace_allowed) trace_read(d, start, line, result);
#endif
    if (result == I2C_XFER_BUSY) return result;
#ifdef PKG_HID
    if (result == I2C_IF_NOT_READY) {
#ifdef HID_I2C_KBD
        kbd_release(d);
#endif
        return result;
    }
    if (result) hid_snap_i2c_transfer(d->evidence, NULL, 0, result);
#endif
    if (result) {
        d->errors++;
#ifdef HID_I2C_KBD
        kbd_fault(d);
#endif
        return -1;
    }
    len = le16(d->buf);
#ifdef HID_EVENT_INPUT
    return process_input(d, len, 0);
}

/* replay: a report the input event held, already observed. */
static int process_input(struct hi2c *d, u16 len, int replay)
{
#endif
    if (reset_complete(d, len)) {
#ifdef HID_I2C_STATUS
        u32 f = irq_save();
        hid_status_i2c_restart(d->status_slot);
        irq_restore(f);
#endif
#ifdef HID_I2C_KBD
        kbd_release(d);
#endif
#ifdef WIN9X
        /* Only a RESET issued while the device runs gets here; the start-up RESET is consumed in
           try_device. Nothing issues one yet, the host test does. */
        if (d->touch) {
            TouchHostReset(d->touch);
            d->touch_mode_resent = 0;
#ifdef HID_EVENT_INPUT
            if (event_reading && d->touch_mode_len) {
                d->touch_mode_due = 1;
                return defer_to_appy(d, 0);
            }
#endif
            if (d->touch_mode_len) {
                int mode = touch_set_mode(d);
#ifdef PKG_HID
                if (device_unavailable(d)) return I2C_IF_NOT_READY;
#endif
                if (mode == I2C_XFER_BUSY) d->touch_mode_due = 1;
                else if (mode) touch_fallback(d);
            }
        }
#endif
        return 0;
    }
#ifdef PKG_HID
    /* Observation only: a transfer of the wrong length is counted, and the
       engines take it as they did without diagnostics. */
#ifdef HID_EVENT_INPUT
    if (!replay && len && len != 0xffffU)
#else
    if (len && len != 0xffffU)
#endif
        hid_snap_i2c_transfer(d->evidence, len <= d->inlen ? d->buf + 2 : NULL,
                              len > 2 ? len - 2U : 0, 0);
#endif
#ifdef HID_I2C_KBD
    /* FFFFh is what a device without an interrupt line answers when it has no
       report: it says nothing about the keys held. */
    if (len != 0xFFFF && (len > d->inlen || len == 1 || len == 2)) kbd_fault(d);
#endif
#ifdef HID_I2C_KBD
    if (d->kbd && (!len || len == 0xFFFF)) d->kbd->empty = 1;
#endif
    if (len < 3 || len == 0xFFFF || len > d->inlen) return 0;
#ifdef HID_I2C_KBD
    if (d->kbd) {
        d->kbd->faults = 0;
        if (kbd_report(d, d->buf + 2, len - 2U)) {
#ifdef PKG_HID
            hid_snap_i2c_deliver(d->evidence, d->buf + 2, len - 2U, 0);
#endif
            return 1;
        }
    }
#endif
    /* Report length and timing can identify keys on composite devices. */
    if (d->ptp) {
#ifdef PKG_HID
        if (ptp_input_checked(d->ptp, d->buf + 2, len - 2U))
            hid_snap_i2c_deliver(d->evidence, d->buf + 2, len - 2U, 0);
#else
        ptp_input(d->ptp, d->buf + 2, len - 2U);
#endif
    }
#ifdef WIN9X
    else if (d->touch) {
        int mid = d->mouse ? hid_mouse_fallback_id(d->mouse) : 0;
        if (mid && d->buf[2] == mid) {
            /* the device lost touch mode (it reports through its Mouse collection): send the mode
               again once; its mouse reports are dropped for a grace period while it switches back;
               if they go on, the mouse path takes over, starting with this report */
            u32 now = plat_ms();
#ifdef HID_EVENT_INPUT
            /* The mode write or the fallback happens in Appy, with this
               report. Inside the grace period the report is dropped here,
               as Appy would at read time. */
            if (event_reading) {
                if (d->touch_mode_resent && now - d->touch_resent_at < TOUCH_MODE_GRACE_MS)
                    return 1;
                return defer_to_appy(d, len);
            }
#endif
            if (!d->touch_mode_resent && d->touch_mode_len) {
                int mode = touch_set_mode(d);
#ifdef PKG_HID
                if (device_unavailable(d)) return I2C_IF_NOT_READY;
#endif
                if (!mode) {
                    d->touch_mode_resent = 1;
                    d->touch_resent_at = now;
                    return 1;
                }
#ifdef HID_EVENT_INPUT
                if (replay && mode == I2C_XFER_BUSY) return mode;
#endif
                /* A busy bus took no part of the write: the next mouse report tries again. */
                if (mode == I2C_XFER_BUSY) return 1;
            }
            if (d->touch_mode_resent && now - d->touch_resent_at < TOUCH_MODE_GRACE_MS) return 1;
            touch_fallback(d);
#ifdef PKG_HID
            if (device_unavailable(d)) return I2C_IF_NOT_READY;
            if (hid_mouse_input_checked(d->mouse, d->buf + 2, len - 2U))
                hid_snap_i2c_deliver(d->evidence, d->buf + 2, len - 2U, 0);
#else
            hid_mouse_input(d->mouse, d->buf + 2, len - 2U);
#endif
            return 1;
        }
        d->touch_mode_resent = 0;
#ifdef PKG_HID
        if (TouchHostReport(d->touch, d->buf + 2, len - 2U, plat_ms())) {
            int pen = TouchHostReportId(d->touch, 0);
            hid_snap_i2c_touch_collection(d->evidence, pen > 0 && d->buf[2] == pen &&
                                          pen != TouchHostReportId(d->touch, 1));
            /* A capture of either collection keeps no report (section 5.3). */
            hid_snap_i2c_deliver(d->evidence, d->buf + 2, len - 2U, I2C_CAPTURING(d));
        } else if (I2C_CAPTURING(d)) {
            /* Drops the reports kept for diagnosis (record 0013, section 5.3). */
            hid_snap_i2c_deliver(d->evidence, d->buf + 2, len - 2U, 1);
        }
#else
        TouchHostReport(d->touch, d->buf + 2, len - 2U, plat_ms());
#endif
    }
#endif
    else if (d->mouse) {
#ifdef PKG_HID
        if (hid_mouse_input_checked(d->mouse, d->buf + 2, len - 2U))
            hid_snap_i2c_deliver(d->evidence, d->buf + 2, len - 2U, 0);
#else
        hid_mouse_input(d->mouse, d->buf + 2, len - 2U);
#endif
    }
    return 1;
}

static const u16 descregs[] = { 0x0001, 0x0020, 0x0000, 0x0030, 0x0010, 0x0002 };

#ifdef PKG_HID
/* The platform serializes owner callbacks. During local recovery an owner
   may close while the client is setting up its devices. */
static struct hid_i2c_owner *setup_owner;
static int setup_stopped;
enum hid_setup_result {
    HID_SETUP_OK = 0, HID_SETUP_NO_DESCRIPTOR = -1, HID_SETUP_RETRY = -2,
    HID_SETUP_TERMINAL = -3, HID_SETUP_RESET_TIMEOUT = -4,
    HID_SETUP_UNOPENED = -5, HID_SETUP_NO_RESOURCES = -6,
    HID_SETUP_DESC_RETRY = -7
};

/* DETAIL of reason 22 (record 0006, 4.4): the step that failed. */
enum hid_setup_step {
    HID_STEP_POWER = 1, HID_STEP_RESET, HID_STEP_REPORT_DESC, HID_STEP_FEATURE,
    HID_STEP_FUNCTION, HID_STEP_ALLOCATE, HID_STEP_HID_DESC
};
#else
static int setup_cancelled(struct i2cbus *bus)
{
    return owner_mode ? start_cancelled : i2cif_stop_pending(i2c_bus_owner(bus));
}
#endif

/* a HID device at 'addr' of 'bus'? hint: the descriptor register ACPI names (FFFFh none);
   a: the ACPI device (GpioInt), NULL */
#ifdef PKG_HID
/* Each formatter owns one bounded line on the ring-0 stack. */
static void log_setup_descriptor(const struct hi2c *d, const struct acpi_hidi2c *a)
{
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: %s address %02x: HID %04x:%04x (descriptor at %04x)\n",
            a ? a->seg : "I2C", d->addr, le16(d->desc + 20), le16(d->desc + 22), d->descreg));
}

static void log_setup_irq(const struct hi2c *d)
{
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "i2c: interrupt line %s pin %u follows the device\n",
            d->gctl, d->gpin));
}

static void log_setup_polling(const struct hi2c *d)
{
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: interrupt line %s pin %u not readable, polling\n",
            d->gctl, d->gpin));
}

static void log_setup_function(unsigned addr)
{
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: address %02x: not a touchpad, mouse or touch screen\n", addr));
}

#ifdef WIN9X
static void log_setup_touch(const struct acpi_hidi2c *a, unsigned contacts)
{
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: %s: touch screen (%u contacts), engine host\n",
            a ? a->seg : "I2C", contacts));
}
#endif
#endif

#ifdef PKG_HID
static enum hid_setup_result try_device(i2c_handle bus, u8 addr, u16 hint,
                                        const struct acpi_hidi2c *a, unsigned *rejected,
                                        int tried_guesses)
#else
static int try_device(struct i2cbus *bus, u8 addr, u16 hint, const struct acpi_hidi2c *a)
#endif
{
    struct hi2c *d = &devs[ndev];
    u8 *rd = NULL;
    int i, rdlen, ok = 0, seen = 0, nomem = 0, slot = -1;
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
    int pad_readable = 0;
#endif
#ifdef PKG_HID
    int result, desc_busy = 0, rd_status = 0, rd_attempted = 0;
    static u8 candidate_desc[RDCH_SN_HID_DESC_SIZE];
    enum hid_setup_result failure = HID_SETUP_TERMINAL;

    if (ndev >= MAXHI2C || setup_cancelled(bus)) return HID_SETUP_RETRY;
    d->owner = setup_owner;
    d->evidence = -1;
#else
    if (ndev >= MAXHI2C) return owner_mode ? -2 : -1;
    if (setup_cancelled(bus)) return owner_mode ? -2 : -1;
    memset(d, 0, sizeof(*d));
#endif
    d->bus = bus;
    d->addr = addr;
    for (i = -1; i < (int)ARRAY_SIZE(descregs) && !ok; i++) {
        int result;
        if (i < 0 && hint == 0xFFFF) continue;
        d->descreg = i < 0 ? hint : descregs[i];
        if (i >= 0 && d->descreg == hint) continue;
#ifdef PKG_HID
        if (*rejected & (1U << (i + 1))) continue;
#endif
        if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
        result = reg_read(d, d->descreg, candidate_desc, sizeof(candidate_desc));
        if (!result) {
            memcpy(d->desc, candidate_desc, sizeof(d->desc));
            d->raw_descriptor = 1;
            d->raw_reg = d->descreg;
        }
#else
        result = reg_read(d, d->descreg, d->desc, 30);
#endif
        if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
        d->setup_result = result;
#endif
        if (result) {
#ifdef PKG_HID
            if (setup_transient(result)) {
                if (!desc_busy) desc_busy = result;
                continue;
            }
            /* Keep the ACPI no-device shortcut on the first pass only.
               After a busy read, other guesses may still be unresolved. */
            if (i == -1 && !tried_guesses) return HID_SETUP_NO_DESCRIPTOR;
            *rejected |= 1U << (i + 1);
#else
            if (i == -1 || (i == 0 && hint == 0xFFFF)) return -1;     /* nobody at this address */
#endif
            continue;
        }
        ok = le16(d->desc) == 30 && le16(d->desc + 2) == 0x0100 && le16(d->desc + 4) &&
#ifdef PKG_HID
             le16(d->desc + 4) <= RDCH_SN_REPORT_DESC_MAX &&
#else
             le16(d->desc + 4) < 4096 &&
#endif
             le16(d->desc + 10) >= 3 && le16(d->desc + 10) <= 512;
#ifdef PKG_HID
        if (!ok) *rejected |= 1U << (i + 1);
#endif
    }
#ifdef PKG_HID
    if (!ok) {
        if (!desc_busy) return HID_SETUP_NO_DESCRIPTOR;
        d->setup_step = HID_STEP_HID_DESC;
        d->setup_result = desc_busy;
        return HID_SETUP_DESC_RETRY;
    }
    d->descriptor_found = 1;
#else
    if (!ok) return -1;
#endif
    rdlen = le16(d->desc + 4);
    d->inreg = le16(d->desc + 8);
    d->inlen = le16(d->desc + 10);
    d->cmdreg = le16(d->desc + 16);
    d->datareg = le16(d->desc + 18);
#ifdef PKG_HID
    log_setup_descriptor(d, a);
#else
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: %s address %02x: HID %04x:%04x (descriptor at %04x)\n", a ? a->seg : "I2C", addr,
            le16(d->desc + 20), le16(d->desc + 22), d->descreg));
#endif
    if (a && a->gctl[0]) {
        strlcpy(d->gctl, a->gctl, sizeof(d->gctl));
        d->gpin = a->gpin;
        d->gact = (u8)(((a->gflags >> 1) & 3) == 0 ? 1 : 0);    /* active high, else low */
        if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
        result = irq_line(d);
        if (setup_cancelled(bus)) goto fail;
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
        pad_readable = result >= 0;
#endif
        if (result < 0) {
#else
        if (irq_line(d) < 0) {
#endif
#ifdef PKG_HID
            log_setup_polling(d);
#else
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: interrupt line %s pin %u not readable, polling\n", d->gctl, d->gpin));
#endif
            d->gctl[0] = 0;
        }
    }
    /* power on, reset (the device asserts its interrupt and answers with an empty report) */
    if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
    d->setup_step = HID_STEP_POWER;
    result = hid_cmd(d, 8, 0, 0, NULL, 0);
    if (result) goto transfer_failed;
#else
    if (hid_cmd(d, 8, 0, 0, NULL, 0) && owner_mode) goto fail;
#endif
    if (setup_cancelled(bus)) goto fail;
    mdelay(1);
    if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
    d->setup_step = HID_STEP_RESET;
    result = start_reset(d);
    if (result) goto transfer_failed;
#else
    if (start_reset(d) && owner_mode) goto fail;
#endif
    if (setup_cancelled(bus)) goto fail;
    d->buf = kmalloc(d->inlen + 2U);
    rd = kmalloc((u32)rdlen + 2);
    if (!d->buf || !rd) {
#ifdef PKG_HID
        nomem = 1;
#endif
        goto fail;
    }
    if (d->reset_pending) {
#ifdef PKG_HID
        int answered = 0;
        for (i = 0; i < 100 && plat_ms() - d->reset_started < RESET_TIMEOUT_MS; i++) {
            mdelay(10);
            if (setup_cancelled(bus)) goto fail;
            if (plat_ms() - d->reset_started >= RESET_TIMEOUT_MS) break;
            if (d->gctl[0]) {
                u32 elapsed;
                if (irq_line(d) == 1) seen = 1;
                if (setup_cancelled(bus)) goto fail;
                elapsed = plat_ms() - d->reset_started;
                if (elapsed >= RESET_TIMEOUT_MS) break;
                if (!seen && elapsed < RESET_TIMEOUT_MS / 2) continue;
            }
            result = device_xfer(d, NULL, 0, d->buf, d->inlen);
            if (setup_transient(result)) {
                d->reset_waited = plat_ms() - d->reset_started;
                goto transfer_failed;
            }
            if (!result && reset_complete(d, le16(d->buf))) {
                answered = 1;
                break;
            }
        }
        if (!answered) {
            d->reset_waited = plat_ms() - d->reset_started;
            d->reset_pending = 0;
            failure = HID_SETUP_RESET_TIMEOUT;
            goto fail;
        }
#else
        for (i = 0; i < 100; i++) {                 /* up to 1 s */
            mdelay(10);
            if (setup_cancelled(bus)) goto fail;
            if (irq_line(d) == 1) seen = 1;
            if (setup_cancelled(bus)) goto fail;
            if (d->gctl[0] && !seen && i < 50) continue;
            if (!i2c_xfer(bus, addr, NULL, 0, d->buf, d->inlen) &&
                reset_complete(d, le16(d->buf))) break;
            if (setup_cancelled(bus)) goto fail;
        }
        if (i == 100) {
            d->reset_pending = 0;
            if (owner_mode) goto fail;
        }
#endif
    }
    if (setup_cancelled(bus)) goto fail;
    if (d->gctl[0]) {
#ifdef PKG_HID
        result = seen ? irq_line(d) : -1;
        if (setup_cancelled(bus)) goto fail;
        if (result == 0) {
#else
        if (seen && irq_line(d) == 0) {
#endif
#ifdef PKG_HID
            log_setup_irq(d);
#else
            HID_LOG_DEBUG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "i2c: interrupt line %s pin %u follows the device\n", d->gctl, d->gpin));
#endif
        } else {
#ifdef PKG_HID
            log_setup_polling(d);
#else
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: interrupt line %s pin %u not readable, polling\n", d->gctl, d->gpin));
#endif
            d->gctl[0] = 0;
        }
    }
    if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
    d->trace_ms = plat_ms();
    hid_log_i2c_setup(d->trace_ms, (unsigned)(d - devs), d->gctl[0] != 0,
                      a && a->gctl[0], d->gpin, pad_readable, seen);
#endif
    d->setup_step = HID_STEP_REPORT_DESC;
    rd_attempted = 1;
    result = rd_status = reg_read(d, le16(d->desc + 6), rd, rdlen);
    if (result) goto transfer_failed;
    if (setup_cancelled(bus)) goto fail;
    d->setup_step = HID_STEP_FEATURE;
#else
    if (reg_read(d, le16(d->desc + 6), rd, rdlen) || setup_cancelled(bus)) goto fail;
#endif
    if (ptp_is_touchpad(rd, rdlen) && (d->ptp = ptp_new(rd, rdlen)) != NULL) {
        u8 fr[16];
        int w, fl;
        for (w = 0; w < 2; w++) {
            fl = ptp_feature(d->ptp, w, fr, sizeof(fr));
            if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
            if (fl) {
                result = hid_cmd(d, 3, 3, fr[0], fr + 1, fl - 1);
                if (result) goto transfer_failed;
            }
#else
            if (fl && hid_cmd(d, 3, 3, fr[0], fr + 1, fl - 1) && owner_mode) goto fail;
#endif
            if (setup_cancelled(bus)) goto fail;
        }
#ifdef PKG_HID
        result = read_pad_type(d);
        if (result) goto transfer_failed;
#else
        if (read_pad_type(d) && owner_mode) goto fail;
#endif
    } else {
#ifdef WIN9X
        for (i = 0; i < MAXHI2C && button_slots[i]; i++) ;
        if (i == MAXHI2C) goto fail;
        if (setup_cancelled(bus)) goto fail;
        d->touch = touch_start(d, rd, rdlen, &buttons[i], &nomem);
        if (nomem || setup_cancelled(bus)) goto fail;
        if (d->touch) slot = i;
        if (!d->touch && !d->mouse)
#endif
        {
            d->mouse = owner_mode ? hid_mouse_new_checked(rd, rdlen, &nomem) : hid_mouse_new(rd, rdlen);
            if (nomem) goto fail;
        }
    }
#ifdef HID_I2C_KBD
    /* A keyboard may share its device with a pad or a pointer. */
    if (kbd_start(d, rd, rdlen)) {
        nomem = 1;
        goto fail;
    }
#endif
#ifndef PKG_HID
    kfree(rd);
    rd = NULL;
#endif
    if (setup_cancelled(bus)) goto fail;
    if (slot < 0 && !d->ptp && !d->mouse && !KBD_PRESENT(d)) {
#ifdef PKG_HID
        if (d->setup_result) goto fail;
        d->setup_step = HID_STEP_FUNCTION;
#endif
#ifdef PKG_HID
        log_setup_function(addr);
#else
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: address %02x: not a touchpad, mouse or touch screen\n", addr));
#endif
#ifdef PKG_HID
        goto fail;
#else
        if (!setup_cancelled(bus))
            hid_cmd(d, 8, 0, 1, NULL, 0);           /* back to sleep */
        if (owner_mode) {
            kfree(d->buf);
            return -1;
        }
        goto fail;
#endif
    }
    if (owner_mode && slot < 0) {
        for (slot = 0; slot < MAXHI2C && button_slots[slot]; slot++) ;
        if (slot == MAXHI2C) goto fail;
    }
#ifdef PKG_HID
    if (setup_cancelled(bus)) goto fail;
#endif
    if (slot >= 0) {
#ifdef PKG_HID
        button_slots[slot] = BUTTON_LIVE;
#else
        button_slots[slot] = 1;
#endif
        d->buttons = &buttons[slot];
        if (d->ptp) ptp_set_sink(d->ptp, owner_report, d->buttons);
        else if (d->mouse) hid_mouse_set_sink(d->mouse, owner_report, d->buttons);
    }
#ifdef WIN9X
    if (d->touch) {
        unsigned contacts = TouchHostScreenContacts(d->touch);
        if (contacts)
#ifdef PKG_HID
            log_setup_touch(a, contacts);
#else
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: %s: touch screen (%u contacts), engine host\n", a ? a->seg : "I2C", contacts));
#endif
    }
#endif
#ifdef PKG_HID
    d->snapshot = hid_snap_i2c_new(a, setup_owner_id(), d->bus_path, addr, d->descreg,
                                   d->desc, rd, rdlen, 0);
#ifdef WIN9X
    if (d->snapshot) {
        unsigned contacts = d->touch ? TouchHostScreenContacts(d->touch) : RDCH_UNKNOWN;
        unsigned protocol = d->ptp ? RDCH_PROTOCOL_I2C_TOUCHPAD :
            d->touch ? (contacts ? RDCH_PROTOCOL_I2C_TOUCHSCREEN : RDCH_PROTOCOL_I2C_PEN) :
            !d->mouse && KBD_PRESENT(d) ? RDCH_PROTOCOL_I2C_KEYBOARD :
            RDCH_PROTOCOL_I2C_MOUSE;
        hid_snap_i2c_bind(d->snapshot, protocol,
                         d->ptp ? ptp_report_id(d->ptp) :
                         d->touch ? TouchHostReportId(d->touch, contacts != 0) :
#ifdef HID_I2C_KBD
                         !d->mouse && d->kbd ? d->kbd->layout.ReportId :
#endif
                         hid_mouse_report_id(d->mouse),
                         d->inlen, contacts,
                         d->touch && d->mouse ? hid_mouse_fallback_id(d->mouse) : -1,
                         d->touch && contacts && TouchHostHasPen(d->touch) ?
                         TouchHostReportId(d->touch, 0) : -1);
    }
#endif
#ifdef RDCH_I2C_TRACE
    d->trace_allowed = hid_snap_i2c_trace_allowed(d->snapshot);
#endif
    kfree(rd);
    rd = NULL;
    {
        u32 f = irq_save();
        if (setup_cancelled(bus)) {
            if (d->buttons) button_slots[d->buttons - buttons] = BUTTON_FREE;
            irq_restore(f);
            goto fail;
        }
        setup_device = NULL;
        ndev++;
        irq_restore(f);
    }
#else
    ndev++;
#endif
    return 0;
#ifdef PKG_HID
transfer_failed:
    d->setup_result = result;
    if (setup_transient(result)) failure = HID_SETUP_RETRY;
#endif
fail:
#ifdef PKG_HID
    if (nomem && !d->setup_result) {
        d->setup_step = HID_STEP_ALLOCATE;
        d->setup_result = (int)RDCH_UNKNOWN;
    }
    if (nomem || setup_cancelled(bus)) failure = HID_SETUP_RETRY;
    hid_snap_release(d->snapshot);
    d->snapshot = NULL;
    if (!setup_cancelled(bus))
        snapshot_setup_failure(d, a, rd_attempted ? rd : NULL, rd_status);
    setup_failure_sleep(d);
#else
    if (owner_mode && !setup_cancelled(bus)) hid_cmd(d, 8, 0, 1, NULL, 0);
#endif
    if (d->ptp) ptp_free(d->ptp);
#ifdef WIN9X
    if (d->touch) touch_drop(d);
#endif
    if (d->mouse) hid_mouse_free(d->mouse);
#ifdef HID_I2C_KBD
    kbd_free(d);
#endif
    if (rd) kfree(rd);
    if (d->buf) kfree(d->buf);
    d->buf = NULL;
#ifdef PKG_HID
    return failure;
#else
    return owner_mode ? -2 : -1;
#endif
}

#ifndef PKG_HID
/* the usual touchpad addresses when ACPI does not tell */
static const u8 usual[] = I2C_USUAL_ADDRESSES;

/* every controller of the list (and those ACPI names); idempotent: the Configuration Manager
   of Windows 95/98/ME hands the LPSS functions over one by one */
static void start_legacy(struct pcidev *pcis, int n)
{
    int i, k;
    if (cb->opts & OPT_NOI2C) return;
    if (nacpi < 0) {
        /* Legacy probing and the published catalog have different rules
           for incomplete firmware tables. */
        legacy_count = acpi_hid_i2c(legacy_devs, MAXACPI);
        nacpi = acpi_hid_i2c_discover(adevs, MAXACPI, resource_rates);
        memset(astarted, 0, sizeof(astarted));
        kprintf("i2c: %d HID over I2C device(s) in ACPI\n", legacy_count);
    }
    for (i = 0; i < legacy_count; i++) {
        struct acpi_hidi2c *a = &legacy_devs[i];
        struct i2cbus *bus;
        u32 owner;
        if (astarted[i] || !a->bus[0]) continue;
        /* The owner is unknown until the controller is opened. */
        if (i2cif_stop_pending(I2C_OWN_ALL)) break;
        bus = i2c_bus_get(a->bus);
        if (!bus) {
            kprintf("i2c: %s: controller %s not found\n", a->seg, a->bus);
            astarted[i] = 2;
            continue;
        }
        owner = i2c_bus_owner(bus);
        for (k = 0; k < (int)a->naddr && !i2cif_stop_pending(owner); k++)
            if (!try_device(bus, (u8)a->addr[k], a->descreg, a)) break;
        if (i2cif_stop_pending(owner)) continue;
        attempted_owner[i] = owner;
        astarted[i] = 1;
    }
    for (i = 0; i < legacy_count; i++)
        if (astarted[i] == 1) return;
    /* No legacy controller started. Try LPSS functions at the usual addresses. */
    for (i = 0; i < n; i++) {
        struct pcidev *p = &pcis[i];
        struct i2cbus *bus;
        int before = ndev, j;
        u32 owner = PCI_BDF(p);
        if (p->vendor != 0x8086 || !i2c_pci_class(p) || i2cif_stop_pending(owner)) continue;
        for (j = 0; j < npci_tried && pci_tried[j] != owner; j++) ;
        if (j < npci_tried || npci_tried >= (int)ARRAY_SIZE(pci_tried)) continue;
        pci_tried[npci_tried++] = owner;
        bus = i2c_bus_pci(p);
        if (!bus) continue;
        owner = i2c_bus_owner(bus);
        for (k = 0; k < (int)ARRAY_SIZE(usual) && ndev == before && !i2cif_stop_pending(owner); k++)
            if (!i2cif_address_held(owner, owner, usual[k]))
                try_device(bus, usual[k], 0xFFFF, NULL);
    }
}

int i2c_acpi_scanned(void) { return nacpi >= 0; }

int i2c_address_attached(struct i2cbus *bus, u8 addr)
{
    int i;
    for (i = 0; i < ndev; i++)
        if (devs[i].bus == bus && devs[i].addr == addr) return 1;
    return 0;
}

static u32 device_owner(const struct acpi_hidi2c *a)
{
    u32 owner;
    int k;
    if (a->incomplete || !a->nresource) return I2C_OWN_UNKNOWN;
    for (k = 1; k < a->nresource; k++)
        if (strncmp(a->resource[0].path, a->resource[k].path, sizeof(a->bus))) return I2C_OWN_UNKNOWN;
    i2c_resolve(a->resource[0].path, &owner);
    return owner;
}

/* Publish routing evidence while startup still owns discovery. The
   platform copies this evidence with interrupts masked. */
static void cache_routes(void)
{
    int i;
    unsigned j;

    for (i = 0; i < nacpi; i++) {
        const struct acpi_hidi2c *a = &adevs[i];
        native_owners[i] = device_owner(a);
        for (j = 0; j < ARRAY_SIZE(a->resource); j++) {
            const char *path = a->resource[j].path;
            cached_routes[i][j].live = j < a->nresource && path[0] &&
                i2c_bus_lookup(path, 0, &cached_routes[i][j].owner, &cached_routes[i][j].key);
        }
    }
}

int i2c_cached_devices(void) { return nacpi; }
u32 i2c_cached_native_owner(int i) { return native_owners[i]; }
u32 i2c_cached_speed(int i, unsigned resource) { return resource_rates[i][resource]; }

void i2c_cached_device(int i, struct acpi_hidi2c *out)
{
    *out = adevs[i];
}

int i2c_cached_route(int i, unsigned resource, u32 *owner, u32 *key)
{
    *owner = cached_routes[i][resource].owner;
    *key = cached_routes[i][resource].key;
    return cached_routes[i][resource].live;
}

#endif

#ifndef PKG_HID
static void drop_device(struct hi2c *d, int hw)
{
#ifdef WIN9X
    if (d->touch) touch_drop(d);
#endif
#ifdef HID_I2C_KBD
    kbd_release(d);
    kbd_free(d);
#endif
    if (d->buttons) {
        if (*d->buttons) {
            if (d->ptp) ptp_release_buttons(d->ptp);
            else if (d->mouse) hid_mouse_release_buttons(d->mouse);
        }
        *d->buttons = 0;
        button_slots[d->buttons - buttons] = 0;
    }
    if (hw) hid_cmd(d, 8, 0, 1, NULL, 0);
    if (d->ptp) ptp_free(d->ptp);
    if (d->mouse) hid_mouse_free(d->mouse);
    kfree(d->buf);
}

static void stop_owner(u32 owner, int hw)
{
    int i, kept = 0;
    for (i = 0; i < ndev; i++) {
        if (i2c_bus_owner(devs[i].bus) == owner) drop_device(&devs[i], hw);
        else devs[kept++] = devs[i];
    }
    ndev = kept;
    for (i = 0; i < (owner_mode ? nacpi : legacy_count); i++)
        if (astarted[i] && attempted_owner[i] == owner) astarted[i] = 0;
    for (i = 0; i < npci_tried; i++) {
        if (pci_tried[i] != owner) continue;
        pci_tried[i] = pci_tried[--npci_tried];
        break;
    }
    i2c_bus_off_one(owner, hw);
}

static void clear_pci_refusals(u32 owner)
{
    int i = 0;
    while (i < npci_start_refused) {
        if (pci_start_refused[i].owner == owner)
            pci_start_refused[i] = pci_start_refused[--npci_start_refused];
        else i++;
    }
}

static void pci_start_refusal(u32 owner, enum pci_refusal reason, const struct acpi_hidi2c *a)
{
    static const char *const messages[] = {
        "PCI function not found", "controller does not open", "ACPI device list is full, not started",
        "ACPI device has no certain owner, not started", "HID device setup failed",
        "ACPI tables not fully read, not started"
    };
    int i;
    unsigned bus = (unsigned)(owner >> 8);
    unsigned dev = (unsigned)((owner >> 3) & 31);
    unsigned fn = (unsigned)(owner & 7);
    for (i = 0; i < npci_start_refused; i++)
        if (pci_start_refused[i].owner == owner && pci_start_refused[i].reason == reason) return;
    /* Keep retry suppression for existing entries when the list is full. */
    if (npci_start_refused == (int)ARRAY_SIZE(pci_start_refused)) return;
    pci_start_refused[i].owner = owner;
    pci_start_refused[i].reason = (u8)reason;
    npci_start_refused++;
    if (a && !a->seg[0])                       /* the tables-not-fully-read entry */
        kprintf("i2c: %02x:%02x.%u: %s\n", bus, dev, fn, messages[PCI_REFUSAL_ACPI_PARTIAL]);
    else if (a && a->bus[0])
        kprintf("i2c: %02x:%02x.%u: ACPI device %s on %s has no certain owner, not started\n",
                bus, dev, fn, a->seg, a->bus);
    else if (a)
        kprintf("i2c: %02x:%02x.%u: ACPI device %s has no certain owner, not started\n",
                bus, dev, fn, a->seg);
    else
        kprintf("i2c: %02x:%02x.%u: %s\n", bus, dev, fn, messages[reason]);
}

static int start_owner(struct pcidev *pcis, int n, u32 owner, int suspended)
{
    struct pcidev *pci = NULL;
    struct i2cbus *bus = NULL;
    u32 resolved[MAXACPI];
    const struct acpi_hidi2c *unresolved = NULL;
    int before = ndev, i, k, found = 0, retry = 0;
    if (cb->opts & OPT_NOI2C) return 0;
    if (owner != I2C_OWN_NONE) {
        if (owner > 0xFFFFUL) return -1;
        for (i = 0; i < n; i++) if (PCI_BDF(&pcis[i]) == owner) pci = &pcis[i];
        if (!pci) {
            pci_start_refusal(owner, PCI_REFUSAL_MISSING, NULL);
            return -1;
        }
        for (i = 0; i < npci_tried; i++) if (pci_tried[i] == owner) return 0;
    }
    if (nacpi < 0) {
        nacpi = acpi_hid_i2c_discover(adevs, MAXACPI, resource_rates);
        memset(astarted, 0, sizeof(astarted));
    }
    for (i = 0; i < nacpi; i++) {
        resolved[i] = device_owner(&adevs[i]);
        if (resolved[i] == I2C_OWN_UNKNOWN && !unresolved) unresolved = &adevs[i];
    }
    if (start_cancelled) return -1;
    if (pci) {
        bus = i2c_bus_pci(pci);
        if (start_cancelled) return -1;
        if (!bus) {
            pci_start_refusal(owner, PCI_REFUSAL_OPEN, NULL);
            return -1;
        }
        for (i = 0; i < ndev; i++)
            if (devs[i].bus == bus) found = 1;
    }
    for (i = 0; i < nacpi; i++) {
        struct acpi_hidi2c *a = &adevs[i];
        struct i2cbus *target;
        if (resolved[i] != owner || (astarted[i] && attempted_owner[i] == owner)) continue;
        target = bus ? bus : i2c_bus_get(a->resource[0].path);
        if (!target) {
            /* A firmware-managed controller is attempted once per core session. */
            if (pci) goto setup_failed;
        } else {
            int r = 0;
            for (k = 0; k < a->nresource; k++) {
                u8 addr = (u8)a->resource[k].addr;
                if (i2c_address_attached(target, addr)) break;
                if (start_cancelled) goto fail;
                r = try_device(target, addr, a->descreg, a);
                if (r != -1) break;
            }
            if (r == -2) {
                if (pci) goto setup_failed;
                retry = 1;
                continue;
            }
        }
        astarted[i] = 1;
        attempted_owner[i] = owner;
    }
    if (pci && !found && ndev == before) {
        if (unresolved || nacpi == MAXACPI) {
            pci_start_refusal(owner, !unresolved ? PCI_REFUSAL_ACPI_FULL :
                              unresolved->seg[0] ? PCI_REFUSAL_ACPI_UNKNOWN : PCI_REFUSAL_ACPI_PARTIAL,
                              unresolved);
            goto fail;
        }
        for (k = 0; k < (int)ARRAY_SIZE(usual); k++) {
            int r;
            if (i2c_address_attached(bus, usual[k]) ||
                i2cif_address_held(owner, owner, usual[k])) continue;
            if (start_cancelled) goto fail;
            r = try_device(bus, usual[k], 0xFFFF, NULL);
            if (!r) break;
            if (r == -2) goto setup_failed;
        }
    }
    if (pci && npci_tried < (int)ARRAY_SIZE(pci_tried)) pci_tried[npci_tried++] = owner;
    return retry ? -1 : ndev - before;
setup_failed:
    if (!start_cancelled) pci_start_refusal(owner, PCI_REFUSAL_SETUP, NULL);
fail:
    /* The caller unwinds a cancelled start, including a suspended owner. */
    if (!suspended && !start_cancelled) stop_owner(owner, 1);
    return -1;
}

static int start_all(struct pcidev *pcis, int n)
{
    int was_busy = i2c_busy;
    if (i2c_intree_held() || i2cif_stop_pending(I2C_OWN_ALL)) return -1;
    i2c_busy = 1;
    owner_mode = 0;
    i2c_bus_mode(I2C_OWN_ALL);
    intree_hold = 1;
    start_legacy(pcis, n);
    cache_routes();
    intree_hold = 0;
    i2cif_legacy_started();
    if (!was_busy) i2cif_pump();
    i2c_busy = was_busy;
    return 0;
}

void i2c_start(struct pcidev *pcis, int n)
{
    start_all(pcis, n);
}

static void finish_stop(u32 owner, int hw);

int i2c_start_owner(struct pcidev *pcis, int n, u32 owner)
{
    int before = ndev, result, suspended, was_busy = i2c_busy;
    if (owner == I2C_OWN_ALL)
        return start_all(pcis, n) < 0 ? -1 : ndev - before;
    if (i2c_intree_held() || i2cif_stop_pending(owner)) return -1;
    i2c_busy = 1;
    owner_mode = 1;
    start_cancelled = 0;
    start_owner_id = owner;
    i2c_bus_mode(owner);
    suspended = i2cif_owner_is_suspended(owner);
    intree_hold = 1;
    result = start_owner(pcis, n, owner, suspended);
    cache_routes();
    intree_hold = 0;
    /* Once publication begins, the interface owns callback teardown. */
    start_owner_id = I2C_OWN_ALL;
    if (start_cancelled) {
        stop_owner(owner, 0);
        result = -1;
    } else if (i2cif_stop_pending(owner)) {
        result = -1;
    } else if (suspended && (result < 0 || (cb->opts & OPT_NOI2C))) {
        /* The reopened controller has no published grant. Retire its hardware
           before detaching the suspended client's already revoked handle. */
        stop_owner(owner, 1);
        i2cif_owner_stopping(owner, 0, NULL);
    } else if (result >= 0 && !(cb->opts & OPT_NOI2C)) {
        clear_pci_refusals(owner);
        i2cif_owner_started(owner);
    }
    if (!was_busy) i2cif_pump();
    i2c_busy = was_busy;
    return result;
}

static void finish_stop(u32 owner, int hw)
{
    int was_busy = i2c_busy;
    i2c_busy = 1;
    stop_owner(owner, hw);
    i2c_busy = was_busy;
}

static void cancel_owner_start(u32 owner)
{
    if (start_owner_id != I2C_OWN_ALL && start_owner_id == owner) {
        u32 f = irq_save();
        start_cancelled = 1;
        i2c_bus_revoke(owner);
        irq_restore(f);
    }
}

int i2c_stop_owner(u32 owner, int hw)
{
    int result, was_busy = i2c_busy;
    /* Firmware-managed controllers are stopped only by i2c_shutdown. */
    if (owner > 0xFFFFUL) return 1;
    i2c_busy = 1;
    cancel_owner_start(owner);
    result = was_busy ? i2cif_owner_stop_later(owner, finish_stop) :
                        i2cif_owner_stopping(owner, hw, finish_stop);
    i2c_busy = was_busy;
    return result;
}

int i2c_suspend_owner(u32 owner)
{
    int result, was_busy = i2c_busy;
    i2c_busy = 1;
    cancel_owner_start(owner);
    result = was_busy ? i2cif_owner_suspend_later(owner, finish_stop) :
                        i2cif_owner_suspended(owner, 0, finish_stop);
    i2c_busy = was_busy;
    return result;
}

#else
#include "i2c-client.inc"
#endif

/* every 10 ms (8 ms in Windows, each tick in DOS); a few reads while reports come. With the
   interrupt line: only while it is asserted (and once a second, should an edge be lost) */
#ifdef HID_EVENT_INPUT
static void poll_devices(int event);

void hid_i2c_set_event_input(int on) { event_input = on; }

static int event_device(const struct hi2c *d)
{
    return (!d->gctl[0] || d->gpio_sampled) && !d->appy_due;
}

void hid_i2c_poll(void) { poll_devices(0); }

/* The input event (flags 29h) reads with v1 xfer only: one read per
   device, no GPIO and no teardown. A device with a GPIO line stays on
   the Appy read until the platform's gpio_get proof (record 0025). */
void hid_i2c_poll_event(void) { poll_devices(1); }

/* Whether the input event has a device to read. */
int hid_i2c_event_wanted(void)
{
    int i;
    if (!event_input || !registered || host_suspended) return 0;
    for (i = 0; i < ndev; i++)
        if (event_device(&devs[i]) && !devs[i].closing) return 1;
    return 0;
}

/* Something is closing and may be reaped once nothing is active. */
static int closing_left(void)
{
    int i;
    if (stopping_bus) return 1;
    for (i = 0; i < ndev; i++)
        if (devs[i].closing) return 1;
    return 0;
}

int hid_i2c_appy_wanted(void)
{
    int i;
    if (reap_due) return 1;
    if (!registered || host_suspended) return 0;
    for (i = 0; i < ndev; i++)
        if (devs[i].closing || !event_input || !event_device(&devs[i])) return 1;
    return 0;
}

static void poll_devices(int event)
#elif defined(PKG_HID)
void hid_i2c_poll(void)
#else
void i2c_poll(void)
#endif
{
    int i, k;
    u32 now = plat_ms();
#ifdef HID_EVENT_INPUT
    int reads = event ? 1 : 4;
#else
    const int reads = 4;
#endif
#ifdef PKG_HID
    u32 f = irq_save();
    if (changing || dropping || !hid_bus_if || !registered || host_suspended) {
        irq_restore(f);
        return;
    }
    active++;
    irq_restore(f);
#else
    intree_hold = 1;
#endif
    for (i = 0; i < ndev; i++) {
        struct hi2c *d = &devs[i];
#ifdef PKG_HID
        int result = 0;
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
        int trace_line = -1;
#endif
        if (device_unavailable(d)) continue;
#ifdef HID_EVENT_INPUT
        /* The event reads devices without a GPIO line and those whose line
           Appy has already sampled; Appy serves the rest and whatever the
           event left to it. */
        if (event_input && (event ? !event_device(d) : event_device(d)))
            continue;
#endif
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
        if (d->trace_allowed) trace_poll(d, now);
#endif
#else
        u32 owner = owner_mode ? i2c_bus_owner(d->bus) : I2C_OWN_ALL;
        int result = 0;
        if (i2cif_stop_pending(owner)) continue;
#endif
        expire_reset(d, now);
#ifdef WIN9X
        if (d->touch) TouchHostTick(d->touch, now);
#ifdef HID_I2C_STATUS
        if (d->touch) publish_activity(d);
#endif
#endif
#ifdef HID_EVENT_INPUT
        if (!event && d->appy_due) {
            if (d->held_len || d->touch_mode_due) goto read_now;
            d->appy_due = 0;
        }
#endif
        /* The keyboard's repeat comes after the waiting reports are read: a
           stalled poll must not repeat a key whose release already waits. A
           pass that reads nothing ticks only on the line's word that nothing
           waits; without that line a held key is read on every pass. */
        if (d->gctl[0]) {
            int line = irq_line(d);
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
            trace_line = line;
#endif
#ifdef PKG_HID
            if (device_unavailable(d)) continue;
#endif
            if (line != 1 && now - d->last < 1000) {
                KBD_TICK(d, now, !line);    /* at rest, not unreadable */
                continue;
            }
        } else if (!KBD_HELD(d) && now - d->last < (d->idle > 50 ? 30UL : 8UL)) {
            KBD_TICK(d, now, 0);        /* nothing held: the lights only */
            continue;
        }
#ifdef HID_EVENT_INPUT
read_now:
        event_reading = event;
#endif
#ifdef HID_I2C_KBD
        if (d->kbd) {
            d->kbd->empty = 0;
        }
#endif
        for (k = 0; k < reads; k++) {
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
            result = read_input(d, trace_line);
#else
            result = read_input(d);
#endif
#ifdef HID_I2C_STATUS
            if (result > 0 && !d->reset_pending) publish_activity(d);
#endif
            if (result <= 0) break;
#ifdef HID_EVENT_INPUT
            if (event && d->appy_due) break;
#endif
            if (d->gctl[0]) {
                int line = irq_line(d);
                if (line != 1) {
                    k++;
                    break;
                }
#if defined(RDCH_I2C_TRACE) && defined(PKG_HID)
                trace_line = line;
#endif
            }
        }
#ifdef HID_EVENT_INPUT
        /* Mode work that met a busy bus stays with Appy. */
        if (!event && d->appy_due && !d->held_len && !d->touch_mode_due) d->appy_due = 0;
#endif
        /* A timer poll can interrupt a foreign transfer on this bus.
           Leave this read due for the next poll, including the GPIO watchdog. */
        if (result == I2C_XFER_BUSY) {
            KBD_TICK(d, now, 0);        /* the lock lights still ask */
            continue;
        }
#ifdef PKG_HID
        if (result == I2C_IF_NOT_READY || device_unavailable(d)) continue;
#endif
#ifdef HID_I2C_KBD
        if (d->kbd) {
            /* Empty: the line has dropped, or, without one, a read brought
               the "no report" answer. A failed read and a line that cannot be
               read show nothing. A key held while the same device streams
               other reports waits for the first empty one. */
            int line = d->gctl[0] ? irq_line(d) : -1;
            int empty = d->gctl[0] ? !line : d->kbd->empty;

            KBD_TICK(d, now, result >= 0 && empty);
        }
#endif
        d->last = now;
        if (k) d->idle = 0;
        else if (d->idle < 1000) d->idle++;
    }
#ifdef HID_EVENT_INPUT
    event_reading = 0;
    if (event) {
        /* Reaping can sleep devices, free and release pins: Appy does it. */
        u32 f = irq_save();
        if (--active == 0 && closing_left()) reap_due = 1;
        irq_restore(f);
        return;
    }
#endif
#ifdef PKG_HID
    leave_active();
#else
    intree_hold = 0;
    if (ndev) ptp_tick();
#endif
}

#ifndef PKG_HID
static void finish_shutdown(u32 owner, int hw)
{
    int i, was_busy = i2c_busy;
    (void)owner;
    i2c_busy = 1;
    for (i = 0; i < ndev; i++) drop_device(&devs[i], hw);
    ndev = 0;
    nacpi = -1;
    npci_tried = 0;
    i2c_bus_off(hw);
    i2c_busy = was_busy;
}

void i2c_suspend(void)
{
    int was_busy = i2c_busy;
    i2c_busy = 1;
    i2cif_owner_suspended(I2C_OWN_ALL, 1, finish_shutdown);
    i2c_busy = was_busy;
}

void i2c_shutdown(void)
{
    int was_busy = i2c_busy;
    i2c_busy = 1;
    i2cif_shutdown(finish_shutdown);
    i2c_busy = was_busy;
}
#endif
