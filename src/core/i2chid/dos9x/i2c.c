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
#ifdef HID_I2C_ASK_FIRST
#include "hidwalk.h"
#endif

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
#if defined(WIN9X) && (!defined(RDCH_DOS_MODULE) || defined(HID_I2C_MODULE_KBD))
/* Keyboards are served on Windows 95, 98 and Me, and by a DOS module that asks for it. */
#define HID_I2C_KBD
#include "hidkeyboard.h"
u8 plat_kbd_leds(void);
int plat_key_admit(const u8 *sc, int n);
void plat_kbd_bound(int delta);
#ifdef HID_I2C_MODULE_KBD
/* The module's host: whether a keyboard is to be taken (it may change to no at any time:
   the firmware types it after all), and the repeat's delay in ms and rate a second. */
int plat_kbd_wanted(void);
void plat_kbd_typematic(u32 *delay, u32 *rate);
#endif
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
#ifdef HID_LIVE
#include "vxdlive.h"
#include "calib.h"
#include "twlive.h"
#endif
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

#if defined(HID_I2C_ASK_FIRST) && (!defined(PKG_HID) || !defined(RDCH_DOS_MODULE) || !defined(WIN9X))
#error HID_I2C_ASK_FIRST is an option of the DOS module
#endif

struct hi2c {
#ifdef PKG_HID
#ifdef HID_I2C_ASK_FIRST
    u8 no_sleep;                /* not known to be ours: whatever ends the set-up, no SLEEP */
    int raw_result;             /* the last transfer's own, whatever a stop made of it */
    u32 asked_sum;              /* of the report descriptor read before the RESET */
    u8 garbled;                 /* its report descriptor cannot be read as one: may be a glitch */
#endif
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
#ifdef HID_I2C_MODULE_KBD
    u8 again;                   /* AGAIN_*: where setting it up again stands */
    u32 again_at;
    u8 missed;                  /* its last read failed, while a keyboard is wanted */
    u8 waking;                  /* it has been reset, at reset_started, and is given its time */
    u8 relight;                 /* reset: lights and modes are written once more after its time */
#endif
#ifdef WIN9X
    void *touch;
#ifdef HID_I2C_STATUS
    unsigned status_slot;
#ifdef HID_LIVE
    struct rdch_live_data live, kbd_live;
    struct tw_live touch_live;
#endif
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
#ifdef HID_I2C_ASK_FIRST
    d->raw_result = I2C_IF_NOT_READY;
#endif
    if (device_unavailable(d)) {
        irq_restore(f);
        return I2C_IF_NOT_READY;
    }
    bus = hid_bus_if;
    d->in_xfer = 1;
    irq_restore(f);
    result = bus->xfer(d->bus, d->addr, w, wn, r, rn);
    f = irq_save();
#ifdef HID_I2C_ASK_FIRST
    d->raw_result = result;
#endif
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

#ifdef HID_LIVE
/* A device moves in devs[] when one before it goes; its buttons stay. */
static struct hi2c *live_device(const int *held)
{
    int i;

    for (i = 0; i < ndev; i++) if (devs[i].buttons == held) return &devs[i];
    return NULL;
}

/* A pad counts its own output (ptp.c). */
static void live_pointer(const int *held, int b, int dx, int dy, int dz, int dw)
{
    struct hi2c *d = live_device(held);

    if (d && !d->ptp)
        rdch_live_pointer(&rdch_live, d->touch ? tw_live_sent(&d->touch_live) : &d->live, plat_ms(), (rdch_u32)b, dx, dy, dz, dw);
}

static void live_seen(void *ctx, const struct tw_frame *frame)
{
    struct hi2c *d;

    if (!RDCH_LIVE_ON(&rdch_live) || (d = live_device(ctx)) == NULL) return;
    tw_live_tool(&d->touch_live, frame->app, frame->n);
    tw_live_frame(&d->touch_live, frame, plat_ms());
}

void hi2c_live(unsigned slot, struct rdch_live_row *row, int active, rdch_u32 now)
{
    int i;

    for (i = 0; i < ndev; i++) {
        const struct hi2c *d = &devs[i];

        if (d->status_slot != slot) continue;
        if (row->kind == RDCH_LV_KIND_PAD) {
            if (d->ptp) ptp_live(d->ptp, row, active, now);
        } else if (d->touch) {
            row->max_contacts = (rdch_u16)(row->kind == RDCH_LV_KIND_PEN ? 1 : TouchHostScreenContacts(d->touch));
            tw_live_row(row, &d->touch_live, now, active, TouchHostEngine(d->touch),
                        TouchHostHid(d->touch));
        }
        return;
    }
}

unsigned hi2c_live_more(struct rdch_live_row *rows, unsigned max, rdch_u32 now)
{
    unsigned n = 0;
    int i;

    for (i = 0; i < ndev; i++) {
        const struct hi2c *d = &devs[i];

        if (d->mouse && !d->ptp && !d->touch && d->buttons && n < max) {
            rdch_live_row(&rows[n], RDCH_LV_ID_MOUSE + 1 + (unsigned)(d->buttons - buttons), 1, RDCH_LV_KIND_MOUSE, 1);
            rdch_live_fill(&rows[n], &rdch_live, &d->live, now);
            rows[n].hw_buttons = (rdch_u32)*d->buttons;
            rows[n++].flags |= RDCH_LV_S_HW_BUTTONS;
        }
        if (d->kbd && n < max) {
            rdch_live_row(&rows[n], RDCH_LV_ID_KEYBOARD + 1 + i, 1, RDCH_LV_KIND_KEYBOARD, 1);
            rdch_live_fill(&rows[n++], &rdch_live, &d->kbd_live, now);
        }
    }
    return n;
}
#endif

static void owner_report(void *ctx, int absolute, int x, int y, int dz, int dw, int b)
{
#ifdef PKG_HID
    int source = (int *)ctx - buttons;
    if (button_slots[source] != BUTTON_LIVE) return;
    *(int *)ctx = b;
#ifdef HID_LIVE
    if (RDCH_LIVE_ON(&rdch_live)) live_pointer(ctx, b, absolute ? 0 : x, absolute ? 0 : y, dz, dw);
#endif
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

#ifdef HID_I2C_MODULE_KBD
#define AGAIN_MS 1000UL
#define MISSED_MS 200UL         /* the next read for a RESET's end after one that failed */
#define WAKING_MS 5000UL        /* a device that does not answer after its RESET may still be at it:
                                   no other one before this is over */
#define SETTLED_MS (WAKING_MS + 1000UL)
#define SLOW_MS 10UL            /* a transfer that fails after this has taken a time-out */
static void leave_device(struct hi2c *d);
static void kbd_restart(struct hi2c *d);
static void kbd_release(struct hi2c *d);

/* Setting a device up again in place. Nothing here waits: a poll runs with interrupts off. */
enum { AGAIN_NO, AGAIN_ASKED, AGAIN_RESET, AGAIN_MODES };

/* The device has lost its state or does not answer. */
static void set_up_again(struct hi2c *d)
{
    if (d->again == AGAIN_ASKED || d->again == AGAIN_RESET) return;
    d->again = AGAIN_ASKED;
    d->again_at = plat_ms() - AGAIN_MS;
}

/* The RESET has ended: the pad's modes are to be written, at the next poll. */
static void again_done(struct hi2c *d)
{
    if (d->again != AGAIN_RESET) return;
    kbd_restart(d);
    d->again = d->ptp ? AGAIN_MODES : AGAIN_NO;
    d->again_at = plat_ms() - AGAIN_MS;
}

/* Power and RESET, two short transfers, every second until the device takes them. Their end
   comes with a later read (reset_complete); a device that says nothing of it is taken as
   ready when its time is over. Then a pad's modes as at the first set-up, every second until
   it takes them, with no further RESET. No report ends any of this. */
static void again_poll(struct hi2c *d, u32 now)
{
    u8 fr[16];
    int w, fl;

    if (d->again == AGAIN_RESET && !d->reset_pending) {
        /* its end was not told: a touch screen starts anew as in process_input */
        if (d->touch) {
            TouchHostReset(d->touch);
            d->touch_mode_resent = 0;
            d->touch_mode_due = d->touch_mode_len != 0;
        }
        kbd_release(d);         /* a report from before the RESET may have come since */
        again_done(d);
    }
    if (d->relight && now - d->reset_started >= SETTLED_MS && d->again == AGAIN_NO) {
        d->relight = 0;         /* a device still at its RESET refused them, or lost them by it */
        if (plat_kbd_wanted()) {
            kbd_restart(d);
            if (d->ptp) d->again = AGAIN_MODES;
        }
    }
    if (d->again == AGAIN_NO || d->again == AGAIN_RESET || now - d->again_at < AGAIN_MS) return;
    d->again_at = now;
    if (d->again == AGAIN_ASKED) {
        if (!hid_cmd(d, 8, 0, 0, NULL, 0) && !start_reset(d)) {
            d->again = AGAIN_RESET;
            d->missed = 0;
            d->waking = 1;
            d->relight = 1;
        }
        return;
    }
    for (w = 0; w < 2; w++) {
        fl = ptp_feature(d->ptp, w, fr, sizeof(fr));
        if (fl && hid_cmd(d, 3, 3, fr[0], fr + 1, fl - 1)) return;
    }
    d->again = AGAIN_NO;
}
#endif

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
/* How long a device whose interrupt line is at rest is not read. */
#ifdef HID_I2C_MODULE_KBD
#define READ_ANYWAY_MS(d) ((d)->again == AGAIN_ASKED || (d)->again == AGAIN_RESET || (d)->reset_pending ? 0UL : kbd_down(d) ? 200UL : 1000UL)     /* 200: within four ticks of DOS's timer */
#else
#define READ_ANYWAY_MS(d) 1000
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

#ifdef HID_LIVE
/* Record 0048: the screens and pens with the settings read again. What a touch
   holds goes up first; a device whose settings stay as they are keeps its touch. */
void hi2c_touch_reload(void)
{
    static struct tw_config cfg;    /* the caller's gate serializes the calls */
    int i;
    u32 f;

    TouchHostLoadConfig(&cfg, touch_config, NULL);
    for (i = 0; i < ndev; i++) {
        f = irq_save();
        if (i < ndev && devs[i].touch &&
            memcmp(&TouchHostEngine(devs[i].touch)->cfg, &cfg, sizeof(cfg))) {
            TouchHostRelease(devs[i].touch);
            TouchHostConfigure(devs[i].touch, &cfg);
        }
        irq_restore(f);
    }
}

/* Whether an I2C pointing device is there: its collection is chosen once. */
int hi2c_pointers(void)
{
    int i, n = 0;

    for (i = 0; i < ndev; i++) if (devs[i].touch || devs[i].mouse) n++;
    return n;
}
#endif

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
#ifdef HID_I2C_ASK_FIRST
        if (!d->mouse)          /* made before the RESET */
#endif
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
#ifdef HID_I2C_MODULE_KBD
        again_done(d);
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
    if (d->kbd && (!len || len == 0xFFFF)) {
        d->kbd->empty = 1;
#ifdef HID_I2C_MODULE_KBD
        d->kbd->faults = 0;     /* the device answers */
#endif
    }
#endif
    if (len < 3 || len == 0xFFFF || len > d->inlen) return 0;
#ifdef HID_I2C_KBD
    if (d->kbd) {
        d->kbd->faults = 0;
        if (kbd_report(d, d->buf + 2, len - 2U)) {
#ifdef HID_LIVE
            if (RDCH_LIVE_ON(&rdch_live)) rdch_live_key(&rdch_live, &d->kbd_live, plat_ms());
#endif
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
#ifdef HID_I2C_MODULE_KBD
    , HID_STEP_LETTERS          /* left alone: it can send letters, and no keyboard is wanted */
#endif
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

#ifdef HID_I2C_MODULE_KBD
#define KBD_WANTED() plat_kbd_wanted()
#else
#define KBD_WANTED() 0
#endif

#ifdef HID_I2C_ASK_FIRST
/* Devices not to be asked or touched again until the PC starts again: by controller, path
   and address, since a bus's handle does not outlive a stop. */
static struct left_device {
    u32 owner;
    u16 addr;
    u8 used;
    char path[sizeof(((struct hi2c *)0)->bus_path)];
} left_alone[16];
static int left_next;                   /* the one that makes room when all are used */
static u32 owner_number(const struct hid_i2c_owner *o);

static struct left_device *device_left(u32 owner, const char *path, unsigned addr)
{
    int i;

    for (i = 0; i < (int)ARRAY_SIZE(left_alone); i++)
        if (left_alone[i].used && left_alone[i].owner == owner && left_alone[i].addr == addr &&
            !strncmp(left_alone[i].path, path, sizeof(left_alone[i].path))) return &left_alone[i];
    return NULL;
}

static void leave_place(u32 owner, const char *path, unsigned addr)
{
    int i;

    if (device_left(owner, path, addr)) return;
    for (i = 0; i < (int)ARRAY_SIZE(left_alone) && left_alone[i].used; i++) ;
    if (i == (int)ARRAY_SIZE(left_alone)) {
        i = left_next;
        left_next = (left_next + 1) % (int)ARRAY_SIZE(left_alone);
    }
    left_alone[i].used = 1;
    left_alone[i].owner = owner;
    left_alone[i].addr = (u16)addr;
    strlcpy(left_alone[i].path, path, sizeof(left_alone[i].path));
}

static void leave_alone(const struct hi2c *d)
{
    leave_place(owner_number(d->owner), d->bus_path, d->addr);
}

static void forget_left(const struct hi2c *d)
{
    struct left_device *left = device_left(owner_number(d->owner), d->bus_path, d->addr);

    if (left) left->used = 0;
}

/* The one try did not begin: the bus took nothing of the first command. */
static void not_tried(const struct hi2c *d)
{
    if (d->no_sleep && !d->powered) forget_left(d);
}

/* The device is a pad or a pointer after all: ours, to be put to sleep and set up again. */
static void taken_as_ours(struct hi2c *d)
{
    if (d->no_sleep) forget_left(d);
    d->no_sleep = 0;
}

#ifdef HID_I2C_MODULE_KBD
/* A device whose set-up failed while a keyboard is wanted: it may be the PC's only one, so
   the set-up is made again about once a second without end (later_poll, i2c-client.inc), in
   steps that do not wait. It gets no SLEEP. */
enum { LATER_START, LATER_RESET, LATER_READY };
struct later_device {
    struct later_device *next;
    struct hid_i2c_owner *owner;
    struct acpi_hidi2c device;
    int resource;               /* of device.resource */
    u8 phase;                   /* LATER_RESET: sent, its end is waited for; LATER_READY: it is over */
    u8 seen, silent, gone;
    u8 missed;                  /* the last read for the RESET's end failed */
    u8 tried;                   /* LATER_READY: once since the RESET */
    u8 probed;                  /* found without a path */
    u8 same;                    /* readings running of one descriptor that makes no sense */
    u16 inlen;
    u32 at, reset_at, read_at, sum;     /* sum: of that descriptor */
};
static struct later_device *trying;
#define TRYING() (trying != NULL)
#else
#define TRYING() 0
#endif

/* Whether an input item can send a letter (key usages 04h to 1Dh), as an array or as bits. */
static void letters_item(void *ctx, const HP_ITEM *it)
{
    hid_u32 k, last;

    if (it->Main != 8 || (it->Flags & 1) || !it->Count) return;
    /* The walker keeps no more of a list than this (hidwalk.c, MAX_USAGES): a letter may be
       among what it left out, whatever the others are. */
    if (it->NUsages >= 32) *(int *)ctx = 1;
    for (k = 0; k < it->NUsages; k++)
        if (it->Usages[k] >= 0x00070004UL && it->Usages[k] <= 0x0007001DUL) *(int *)ctx = 1;
    if (it->HasRange) {
        last = it->UMax;
        if ((it->Flags & 2) && last - it->UMin >= it->Count) last = it->UMin + it->Count - 1;
        if (it->UMin <= 0x0007001DUL && last >= 0x00070004UL) *(int *)ctx = 1;
    } else if (!it->NUsages && it->G->UsagePage == 7) *(int *)ctx = 1;
}

/* A device that can send letters may be the PC's own keyboard, typed by the firmware: no
   word to it, though it is a pad too. One with other keys (a number block, media keys) is
   not. A descriptor the walker refuses, or leaves items out of, tells nothing: as one with
   letters. */
static int may_be_keyboard(const u8 *rd, int rdlen)
{
    HP_REPORT reports[HID_WALK_REPORTS];
    int n, letters = 0;
    wh_u8 ids;

    if (HidWalkBounded(rd, (hid_u32)rdlen, letters_item, &letters, reports, &n, &ids) != HID_PARSE_OK)
        return 1;
    return letters;
}

/* The parsers of what this driver takes: 1 made, 0 it takes nothing of the device, -2 no
   memory. A device that could not be read before its RESET comes through here after it. */
static int make_parsers(struct hi2c *d, const u8 *rd, int rdlen)
{
    int nomem = 0, touch = 0;

    if (ptp_is_touchpad(rd, rdlen)) d->ptp = ptp_new(rd, rdlen);
    if (!d->ptp) d->mouse = hid_mouse_new_checked(rd, rdlen, &nomem);
#ifdef HID_I2C_ASK_TOUCH
    /* a screen or a pen that only the touch engine reads */
    if (!d->ptp && !d->mouse && !nomem) {
        struct tw_hid *h = kmalloc(sizeof(*h));

        if (!h) return -2;
        tw_hid_parse(h, rd, rdlen);
        touch = tw_hid_find(h, TW_APP_TOUCHSCREEN) >= 0 || tw_hid_find(h, TW_APP_PEN) >= 0;
        kfree(h);
    }
#endif
#ifdef HID_I2C_MODULE_KBD
    if (!nomem && kbd_start(d, rd, rdlen)) nomem = 1;
#endif
    return nomem ? -2 : d->ptp || d->mouse || touch || KBD_PRESENT(d);
}

static u32 descriptor_sum(const u8 *rd, int rdlen)
{
    u32 sum = (u32)rdlen;

    while (rdlen-- > 0) sum = (sum << 5 | sum >> 27) ^ (sum + *rd++);
    return sum;
}

/* Nothing for this driver was found in the descriptor. While a keyboard is wanted one that
   is no whole descriptor counts as a glitch, however often it is read the same. */
static int is_garbled(struct hi2c *d, const u8 *rd, int rdlen)
{
#ifdef HID_I2C_MODULE_KBD
    HP_REPORT reports[HID_WALK_REPORTS];
    int n, any = 0;
    wh_u8 ids;

    if (KBD_WANTED() && HidWalkBounded(rd, (hid_u32)rdlen, letters_item, &any, reports, &n, &ids) != HID_PARSE_OK) {
        d->asked_sum = descriptor_sum(rd, rdlen);
        d->garbled = 1;
    }
#else
    (void)rd;
    (void)rdlen;
#endif
    return d->garbled;
}

/* What a device is, asked with register reads that change nothing in it. Firmware may be
   typing a keyboard here: what is not taken gets no SET_POWER, no RESET and no SLEEP. The
   pad's or pointer's parser is made here, so nothing of it can fail after the RESET. 1 taken,
   0 not, -1 not known (the descriptor cannot be read before the power is set), -2 no memory;
   *result is the last transfer's. */
static int asked_first(struct hi2c *d, u8 *rd, int rdlen, int *result)
{
    int tries, taken;

    /* Another master's transfer may stand in the way of one: the platform tells a lost
       arbitration and a time-out as a plain error. */
    for (tries = 0; tries < 3; tries++) {
        if (tries) mdelay(2);
        *result = reg_read(d, le16(d->desc + 6), rd, rdlen);
        if (TRYING() && *result) break;         /* it may have taken a time-out: once in a poll */
        if (!*result && (!rd[0] || rd[0] == 0xFF)) continue;    /* a blank answer is none */
        if (!*result || setup_transient(*result) || device_unavailable(d)) break;
    }
    if (*result || !rd[0] || rd[0] == 0xFF) return -1;
    if (may_be_keyboard(rd, rdlen) && !KBD_WANTED()) {
        leave_alone(d);         /* known now: not asked again, when it may not answer */
        return 0;
    }
    d->asked_sum = descriptor_sum(rd, rdlen);
    taken = make_parsers(d, rd, rdlen);
    if (!taken && !is_garbled(d, rd, rdlen)) leave_alone(d);
    return taken;
}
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
#ifdef HID_I2C_MODULE_KBD
    int silent = 0;             /* the end of the RESET was not told */
    int ready = 0;              /* a set-up made again: the RESET is over */
    u32 asked_at;
#endif
    static u8 candidate_desc[RDCH_SN_HID_DESC_SIZE];
    enum hid_setup_result failure = HID_SETUP_TERMINAL;
#ifdef HID_I2C_ASK_FIRST
    int taken;
#endif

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
#ifdef HID_I2C_MODULE_KBD
        asked_at = plat_ms();
#endif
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
#ifdef HID_I2C_MODULE_KBD
            /* The bus hangs: no time-out for each guess. All of this is tried again. */
            if (KBD_WANTED() && plat_ms() - asked_at >= SLOW_MS) return HID_SETUP_NO_DESCRIPTOR;
#endif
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
#ifdef HID_I2C_ASK_FIRST
    if (setup_cancelled(bus)) goto fail;
    d->setup_step = HID_STEP_REPORT_DESC;
    /* What the set-up needs is there before the first command. */
    d->buf = kmalloc(d->inlen + 2U);
    rd = kmalloc((u32)rdlen + 2);
    taken = d->buf && rd ? asked_first(d, rd, rdlen, &result) : -2;
    if (setup_cancelled(bus)) goto fail;
    if (taken == -2) {
        d->setup_result = 0;
        nomem = 1;
        goto fail;
    }
    if (setup_transient(result)) goto transfer_failed;
    if (!taken) {
        d->setup_result = 0;
        d->setup_step = HID_STEP_FUNCTION;
#ifdef HID_I2C_MODULE_KBD
        if (may_be_keyboard(rd, rdlen) && !KBD_WANTED()) d->setup_step = HID_STEP_LETTERS;
#endif
        log_setup_function(addr);
        goto fail;              /* never powered: no SLEEP follows */
    }
    /* A device whose kind is not known gets one try, whatever ends it: it is remembered
       before its power is set. */
    if (taken < 0) {
        d->no_sleep = 1;
        if (!KBD_WANTED()) leave_alone(d);      /* before the one try */
    }
#ifdef HID_I2C_MODULE_KBD
    if (KBD_WANTED()) d->no_sleep = 1;          /* until its set-up is whole */
    if (TRYING() && trying->phase == LATER_READY) {
        if (taken < 0) goto transfer_failed;
        ready = 1;
        d->powered = 1;         /* by the try that sent the RESET */
        seen = trying->seen;
        silent = trying->silent;
        goto reset_over;
    }
#endif
    if (setup_cancelled(bus)) {
        not_tried(d);
        goto fail;
    }
#endif
    /* power on, reset (the device asserts its interrupt and answers with an empty report) */
    if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
    d->setup_step = HID_STEP_POWER;
    result = hid_cmd(d, 8, 0, 0, NULL, 0);
#ifdef HID_I2C_ASK_FIRST
    if (setup_transient(d->raw_result)) not_tried(d);   /* a stop may have come over the busy bus */
#endif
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
#ifdef HID_I2C_ASK_FIRST
    for (i = 0; i < 20 && !TRYING() && result == I2C_XFER_BUSY; i++) {  /* as below */
        mdelay(10);
        if (setup_cancelled(bus)) goto fail;
        result = start_reset(d);
    }
#endif
    if (result) goto transfer_failed;
#else
    if (start_reset(d) && owner_mode) goto fail;
#endif
    if (setup_cancelled(bus)) goto fail;
#ifdef HID_I2C_MODULE_KBD
    if (TRYING()) {             /* the wait for its end is later_poll's */
        trying->phase = LATER_RESET;
        trying->inlen = d->inlen;
        trying->seen = trying->silent = 0;
        failure = HID_SETUP_RETRY;
        goto fail;
    }
#endif
#ifndef HID_I2C_ASK_FIRST
    d->buf = kmalloc(d->inlen + 2U);
    rd = kmalloc((u32)rdlen + 2);
#endif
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
#ifdef HID_I2C_ASK_FIRST
            if (result == I2C_XFER_BUSY) continue;      /* until its time is over */
#endif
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
#ifdef HID_I2C_MODULE_KBD
            /* The PC's keyboard, wanted here since nobody else types it: a RESET whose end it
               does not tell is no reason to leave it dead. */
            silent = 1;
            if (!plat_kbd_wanted())
#endif
            {
                failure = HID_SETUP_RESET_TIMEOUT;
                goto fail;
            }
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
#ifdef HID_I2C_MODULE_KBD
reset_over:
#endif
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
#ifdef HID_I2C_MODULE_KBD
    if (ready) result = rd_status = 0;          /* asked_first has just read it */
    else
#endif
    result = rd_status = reg_read(d, le16(d->desc + 6), rd, rdlen);
#ifdef HID_I2C_MODULE_KBD
    /* A blank answer is none here either. */
    for (i = 0; i < 2 && KBD_WANTED() && !result && (!rd[0] || rd[0] == 0xFF); i++) {
        mdelay(2);
        result = rd_status = reg_read(d, le16(d->desc + 6), rd, rdlen);
    }
    if (KBD_WANTED() && !result && (!rd[0] || rd[0] == 0xFF)) result = rd_status = -1;
#endif
#ifdef HID_I2C_ASK_FIRST
    /* A device is in the middle of its one try: a bus in use now must not cost it its place,
       nor bring it a SLEEP before this descriptor is known. */
    for (i = 0; i < 20 && !TRYING() && result == I2C_XFER_BUSY; i++) {
        mdelay(10);
        result = rd_status = reg_read(d, le16(d->desc + 6), rd, rdlen);
    }
    /* Read, and a stop came over it: another descriptor than before, and not ours any more. */
    if (result && !d->raw_result && taken > 0 && descriptor_sum(rd, rdlen) != d->asked_sum)
        d->no_sleep = 1;
#endif
    if (result) goto transfer_failed;
    if (setup_cancelled(bus)) goto fail;
    d->setup_step = HID_STEP_FEATURE;
#else
    if (reg_read(d, le16(d->desc + 6), rd, rdlen) || setup_cancelled(bus)) goto fail;
#endif
#ifdef HID_I2C_ASK_FIRST
    if (taken > 0 && descriptor_sum(rd, rdlen) != d->asked_sum) {
        /* It tells something else than before its RESET: asked again, from the start. */
        if (d->ptp) ptp_free(d->ptp);
        if (d->mouse) hid_mouse_free(d->mouse);
        d->ptp = NULL;
        d->mouse = NULL;
#ifdef HID_I2C_MODULE_KBD
        kbd_free(d);
#endif
        d->no_sleep = 1;
        if (!KBD_WANTED()) leave_alone(d);
        taken = -1;
    }
    if (taken < 0 && may_be_keyboard(rd, rdlen) && !KBD_WANTED()) {
        d->setup_step = HID_STEP_FUNCTION;
        log_setup_function(addr);
        goto fail;              /* powered and reset, and left like that */
    }
    if (taken < 0) {
        /* By the same rule as one that could be asked: nothing for this driver, and it is
           left too; without memory for its parser it may be tried again. */
        taken = make_parsers(d, rd, rdlen);
        if (taken == -2) {
            forget_left(d);
            nomem = 1;
            goto fail;
        }
        if (!taken) {
            if (!is_garbled(d, rd, rdlen)) leave_alone(d);
            d->setup_step = HID_STEP_FUNCTION;
            log_setup_function(addr);
            goto fail;
        }
    }
#ifdef HID_I2C_MODULE_KBD
    if (silent && !KBD_PRESENT(d)) {
        d->setup_step = HID_STEP_RESET;
        failure = HID_SETUP_RESET_TIMEOUT;
        goto fail;
    }
#endif
    taken_as_ours(d);           /* before its first mode is written */
    if (d->ptp) {
#else
    if (ptp_is_touchpad(rd, rdlen) && (d->ptp = ptp_new(rd, rdlen)) != NULL) {
#endif
        u8 fr[16];
        int w, fl;
        for (w = 0; w < 2; w++) {
            fl = ptp_feature(d->ptp, w, fr, sizeof(fr));
            if (setup_cancelled(bus)) goto fail;
#ifdef PKG_HID
            if (fl) {
                result = hid_cmd(d, 3, 3, fr[0], fr + 1, fl - 1);
#ifdef HID_I2C_MODULE_KBD
                if (result && KBD_WANTED()) {   /* once a second, with no further RESET */
                    if (setup_cancelled(bus)) goto fail;
                    d->again = AGAIN_MODES;
                    d->again_at = plat_ms();
                    break;
                }
#endif
                if (result) goto transfer_failed;
            }
#else
            if (fl && hid_cmd(d, 3, 3, fr[0], fr + 1, fl - 1) && owner_mode) goto fail;
#endif
            if (setup_cancelled(bus)) goto fail;
        }
#ifdef PKG_HID
        result = read_pad_type(d);
#ifdef HID_I2C_MODULE_KBD
        if (KBD_WANTED() && !setup_cancelled(bus)) result = 0;  /* its type alone is not known */
#endif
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
#ifdef HID_LIVE
        if (d->touch) TouchHostSetSeen(d->touch, live_seen, &buttons[i]);
#endif
        if (nomem || setup_cancelled(bus)) goto fail;
        if (d->touch) slot = i;
#ifdef HID_I2C_ASK_FIRST
        if (d->touch && !d->touch_mode_len && d->mouse) {
            hid_mouse_free(d->mouse);           /* a screen without modes has no fallback */
            d->mouse = NULL;
        }
#endif
        if (!d->touch && !d->mouse)
#endif
        {
            d->mouse = owner_mode ? hid_mouse_new_checked(rd, rdlen, &nomem) : hid_mouse_new(rd, rdlen);
            if (nomem) goto fail;
        }
    }
#ifdef HID_I2C_KBD
    /* A keyboard may share its device with a pad or a pointer. */
#ifdef HID_I2C_MODULE_KBD
    if (!d->kbd)                /* else made before the RESET */
#endif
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
#ifdef HID_I2C_MODULE_KBD
    if (KBD_WANTED()) d->no_sleep = 1;          /* it is set up again soon */
#endif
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
#ifdef HID_I2C_MODULE_KBD
        kbd_wish(d);
        if (d->closing) continue;
        again_poll(d, now);
        if (device_unavailable(d)) continue;
        /* A RESET's end is not read in the poll that sent it: the device may not have begun, and
           answer as before. A line tells it; without its word half of the time is waited. */
        if (d->again == AGAIN_RESET && KBD_WANTED() &&
            (d->again_at == now ||
             d->gctl[0] && now - d->again_at < RESET_TIMEOUT_MS / 2 && irq_line(d) != 1)) {
            KBD_TICK(d, now, 0);
            continue;
        }
        /* Each read of a device that hangs may take a time-out, with interrupts off. */
        if (d->missed && (d->again == AGAIN_ASKED && now - d->last < AGAIN_MS ||
                          (d->again == AGAIN_RESET ||
                           d->waking && now - d->reset_started < SETTLED_MS) && now - d->last < MISSED_MS)) {
            KBD_TICK(d, now, 0);
            continue;
        }
#endif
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
            if (line != 1 && now - d->last < READ_ANYWAY_MS(d)) {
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
#ifdef HID_I2C_MODULE_KBD
            kbd_wish(d);                /* the report may have shown that it is the firmware's */
            if (d->closing) break;
#endif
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
#ifdef HID_I2C_MODULE_KBD
        d->missed = result < 0 && KBD_WANTED();
#endif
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
