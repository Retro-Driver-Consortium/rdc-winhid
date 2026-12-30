/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifdef RDCH_DOS_MODULE
#include "rdchi2c.h"
#endif
int hid_diag_i2c_refusal(struct rdch_refusal *r, u32 owner, i2c_handle bus, const char *path);
int hid_diag_i2c_bus_device(struct rdch_evidence *e, u32 owner, i2c_handle bus, const char *path);
void hid_diag_i2c_firmware_detached(void);

/* The platform's v1 table supports eight PCI controllers and firmware ownership. */
#define HID_I2C_OWNERS 9
#define HID_I2C_SCAN_LIMIT 8
#define HID_I2C_RETRY_MS 500UL
#define HID_I2C_RETRY_LIMIT 4
#define HID_I2C_TERMINAL_LIMIT 16
#define HID_I2C_SLEEP_ATTEMPTS 3
#define HID_I2C_SLEEP_RETRY_MS 8UL

struct hid_i2c_scan {
    struct i2c_inventory_entry *entries;
    int total, complete, found, unresolved, described, retrying;
    int entry, resource, retry, pending, desc_pending;
    enum hid_setup_result failure;
    struct hi2c failed;
    u32 failed_address;
    i2c_handle failed_bus;
    const char *failed_path; /* Points into entries for the lifetime of the pass. */
};

enum hid_i2c_scan_request { SCAN_RETRY, SCAN_START, SCAN_RESUME };

struct hid_desc_progress {
    struct hid_desc_progress *next;
    i2c_handle bus;
    unsigned address, hint, rejected;
    unsigned raw_reg;
    int raw_descriptor;
};

struct hid_i2c_terminal {
    i2c_handle bus;
    unsigned address;
    int no_descriptor;
    char path[sizeof(((struct acpi_hidi2c *)0)->resource[0].path)];
    char seg[sizeof(((struct acpi_hidi2c *)0)->seg)];
};

struct hid_i2c_owner {
    u32 id, retry_at;
    int held, started, retry;
    enum hid_i2c_scan_request fresh;
    unsigned retries, terminal_count;
    struct hid_i2c_scan scan;
    struct hid_desc_progress *desc_progress;
#ifdef RDCH_DOS_MODULE
    struct hid_i2c_terminal *terminal;
#else
    struct hid_i2c_terminal terminal[HID_I2C_TERMINAL_LIMIT];
#endif
};

static struct hid_i2c_owner owners[HID_I2C_OWNERS];
static const struct i2c_client hid_client;

static u32 setup_owner_id(void)
{
    return setup_owner->id;
}

#ifdef HID_I2C_ASK_FIRST
static u32 owner_number(const struct hid_i2c_owner *o) { return o->id; }
#endif

static int scan_cancelled(void)
{
    return !hid_bus_if || setup_stopped || !setup_owner->started || host_suspended;
}

static int setup_cancelled(i2c_handle bus)
{
    return !bus || scan_cancelled();
}

static u32 evidence_owner(u32 owner)
{
    return owner <= 0xFFFFUL ? owner : RDCH_UNKNOWN;
}

static void device_identity(struct rdch_evidence *e, u32 owner,
                            const struct acpi_hidi2c *a, u32 address)
{
    memset(e, 0, sizeof(*e));
    e->function = RDCH_FN_I2CHID;
    e->pci_loc = evidence_owner(owner);
    e->pci_id = e->acpi_sta = e->irq_line = RDCH_UNKNOWN;
    e->bus_addr = address;
    e->route = RDCH_ROUTE_PLATFORM_I2C;
    if (a) {
        strlcpy(e->acpi_path, a->seg, sizeof(e->acpi_path));
        strlcpy(e->pnp_id, a->hid, sizeof(e->pnp_id));
    }
}

static void init_client_refusal(struct rdch_refusal *r, const struct rdch_evidence *e,
                                const struct hi2c *d)
{
    memset(r, 0, sizeof(*r));
    r->id.function = e->function;
    r->id.pci_loc = e->pci_loc;
    r->id.bus_addr = e->bus_addr;
    r->acpi_sta = r->irq_line = r->pci_id = r->pci_class = RDCH_UNKNOWN;
    r->hid_ids = r->hid_version = RDCH_UNKNOWN;
    if (d && d->descriptor_found) {
        r->hid_ids = le16(d->desc + 20) | ((u32)le16(d->desc + 22) << 16);
        r->hid_version = le16(d->desc + 24);
    }
    strlcpy(r->id.pnp_hid, e->pnp_id, sizeof(r->id.pnp_hid));
    strlcpy(r->id.acpi_path, e->acpi_path, sizeof(r->id.acpi_path));
    r->values[0].code = RDCH_VALUE_PLATFORM_VERSION;
    r->values[0].value = hid_platform_version;
    r->value_count = 1;
}

static void log_address_refusal(u32 owner, unsigned address, const char *text)
{
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: %02x:%02x.%u addr %02x: %s\n",
            (unsigned)(owner >> 8), (unsigned)((owner >> 3) & 31),
            (unsigned)(owner & 7), address, text));
}

#ifdef HID_I2C_MODULE_KBD
#define LATER_MS 1000UL
#define LATER_SAME 8            /* a descriptor that makes no sense, read the same so often: */
#define LATER_SLOW_MS 8000UL    /* asked for less often */
static struct later_device *later_list, *later_now;

/* Those marked gone are freed, but not under later_try's feet. */
static void later_reap(void)
{
    struct later_device **link = &later_list, *l;

    if (later_now) return;
    while ((l = *link) != NULL) {
        if (!l->gone) {
            link = &l->next;
            continue;
        }
        *link = l->next;
        kfree(l);
    }
}

static const char *later_path(const struct later_device *l)
{
    return l->probed ? NULL : l->device.resource[l->resource].path;
}

static struct later_device *later_find(const struct hid_i2c_owner *o, const char *path, unsigned address)
{
    struct later_device *l;

    for (l = later_list; l; l = l->next)
        if (!l->gone && l->owner == o && l->device.resource[l->resource].addr == address &&
            !path == l->probed &&
            (!path || !strncmp(later_path(l), path, sizeof(l->device.resource[0].path)))) return l;
    return NULL;
}

/* 0 without memory: the caller has the scan come back to it. */
static int later_add(struct hid_i2c_owner *o, const struct acpi_hidi2c *a, int resource, int probed,
                     const struct hi2c *d)
{
    struct later_device *l = kmalloc(sizeof(*l)), **link;

    if (!l) return 0;
    memset(l, 0, sizeof(*l));
    l->owner = o;
    l->device = *a;
    l->resource = resource;
    l->probed = (u8)(probed != 0);
    l->at = plat_ms();
    if (d && d->garbled) l->sum = d->asked_sum;
    if (d && d->reset_started && d->setup_step == HID_STEP_REPORT_DESC) {
        /* It has had its RESET and may still be at it. */
        l->phase = LATER_READY;
        l->tried = 1;
        l->reset_at = d->reset_started;
        l->silent = d->reset_waited != 0;
        l->seen = d->gctl[0] != 0;
    }
    for (link = &later_list; *link; link = &(*link)->next) ;
    *link = l;
    log_address_refusal(o->id, a->resource[resource].addr, "set-up failed, tried again every second");
    return 1;
}

static void later_drop(const struct hid_i2c_owner *o)
{
    struct later_device *l;

    for (l = later_list; l; l = l->next)
        if (l->owner == o) l->gone = 1;
}
#endif

static void log_candidate_refusal(const char *segment, const char *text)
{
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "i2c: %s%s%s\n",
            segment, segment[0] ? ": " : "", text));
}

static void client_refusal(u32 owner, i2c_handle bus, const char *path,
                           unsigned step, unsigned reason, u32 detail,
                           u32 detail2, const char *text, const struct acpi_hidi2c *a,
                           u32 address, u32 waited_ms, const struct hi2c *d)
{
    static struct rdch_refusal r;
    static struct rdch_evidence e;
    int log;
    u32 f = irq_save();
    device_identity(&e, owner, a, address);
    init_client_refusal(&r, &e, d);
    r.reason = reason;
    r.step = step;
    r.detail = detail;
    r.detail2 = detail2;
    if (reason == RDCH_REASON_HID_RESET) {
        r.waited_ms = waited_ms;
        r.wait_limit_ms = RESET_TIMEOUT_MS;
    }
    strlcpy(r.text, text, sizeof(r.text));
    log = hid_diag_i2c_refusal(&r, owner, bus, path);
    if (a && (step == RDCH_STEP_ACPI || step == RDCH_STEP_CONTROLLER ||
              reason == RDCH_REASON_HID_DESC_INVALID || reason == RDCH_REASON_NO_RESOURCES)) {
        e.state = RDCH_STATE_DECLINED;
        e.reason = reason;
        hid_diag_i2c_bus_device(&e, owner, bus, path);
    }
    irq_restore(f);
    if (log) {
        if (!a && reason == RDCH_REASON_HID_DESC_ADDR)
            log_address_refusal(owner, (unsigned)address, text);
        else
            log_candidate_refusal(a ? a->seg : "", text);
    }
    if (address != RDCH_UNKNOWN) {
        unsigned reg = d ? (d->raw_descriptor ? d->raw_reg : d->descreg) :
                           a ? a->descreg : 0xffffU;
        hid_snap_i2c_candidate(a, path, owner, (unsigned)address, reg, reason);
        if (!d && reason != RDCH_REASON_HID_DESC_ADDR && reason != RDCH_REASON_HID_DESC_INVALID)
            hid_snap_i2c_refuse(hid_snap_i2c_new(a, owner, path, (unsigned)address, reg,
                                                NULL, NULL, 0, 0),
                                step, reason, detail, detail2);
    }

}

static void inventory_refusal(u32 owner, unsigned reason, u32 detail,
                              const char *text, const struct acpi_hidi2c *a)
{
    client_refusal(owner, 0, a && a->nresource ? a->resource[0].path : NULL,
                   RDCH_STEP_ACPI, reason, detail, 0, text, a,
                   a && a->nresource ? a->resource[0].addr : RDCH_UNKNOWN, 0, NULL);
}

#ifdef HID_I2C_STATUS
#include "i2c-cal.inc"
#endif

static int publish_device(struct hi2c *d, unsigned reason, const struct acpi_hidi2c *a, int starting)
{
    struct rdch_evidence *e = &d->report_evidence;
    struct rdch_i2c_publication publication = {0};
    u32 owner = d->owner->id;
    const char *path = a ? d->bus_path : NULL;
    u32 pci = starting && !reason ? hid_snap_i2c_pci(owner) : RDCH_UNKNOWN;
    u32 f;
    int live;
#ifdef HID_I2C_STATUS
    unsigned calibrate = 0;    /* the Status slot */
#endif
#ifdef HID_I2C_MODULE_KBD
    if (starting && !reason && KBD_WANTED()) d->waking = d->relight = 1;        /* its RESET may just begin */
#endif
    device_identity(e, d->owner->id, NULL, d->addr);
    strlcpy(e->acpi_path, d->acpi_path, sizeof(e->acpi_path));
    strlcpy(e->pnp_id, d->pnp_hid, sizeof(e->pnp_id));
    if (!reason) {
        e->state = RDCH_STATE_SERVED;
        e->protocol = d->ptp ? RDCH_PROTOCOL_I2C_TOUCHPAD :
            !d->mouse && KBD_PRESENT(d) ? RDCH_PROTOCOL_I2C_KEYBOARD : RDCH_PROTOCOL_I2C_MOUSE;
#ifdef WIN9X
        if (d->touch) {
            e->contacts = TouchHostScreenContacts(d->touch);
            e->protocol = e->contacts ? RDCH_PROTOCOL_I2C_TOUCHSCREEN : RDCH_PROTOCOL_I2C_PEN;
        } else if (d->touch_mode_len && d->mouse) {
            e->state = RDCH_STATE_FALLBACK;
            e->reason = RDCH_REASON_DEVICE_MODE;
        }
#endif
    } else {
        e->state = RDCH_STATE_DECLINED;
        e->reason = reason;
    }
    e->fw1 = e->fw2 = e->fw3 = e->fw4 = RDCH_UNKNOWN;
    if (d->descriptor_found) {
        e->fw1 = ((u32)le16(d->desc + 20) << 16) | le16(d->desc + 22);
        e->fw2 = le16(d->desc + 2);
        e->fw3 = ((u32)d->descreg << 16) | le16(d->desc);
        e->fw4 = le16(d->desc + 4);
#ifndef RDCH_DOS_MODULE
        ksnprintf(e->model, sizeof(e->model), "%04x:%04x", le16(d->desc + 20), le16(d->desc + 22));
#endif
    }
    e->irq_line = d->gctl[0] ? RDCH_INTERRUPT_GPIO | d->gpin : RDCH_INTERRUPT_POLLED;
    f = irq_save();
    live = !device_unavailable(d) &&
           (!starting || (d->owner == setup_owner && !scan_cancelled()));
    publication.snapshot = d->snapshot;
    d->snapshot = NULL;
#ifdef WIN9X
    if (live && e->state == RDCH_STATE_FALLBACK) {
        static struct rdch_refusal r;
        init_client_refusal(&r, e, d);
        r.step = RDCH_STEP_PROTOCOL;
        r.reason = RDCH_REASON_DEVICE_MODE;
        r.flags = RDCH_RF_F_FALLBACK;
        r.detail = d->touch_mode_id;
        strlcpy(r.text, "device mode not set", sizeof(r.text));
        hid_diag_i2c_refusal(&r, d->owner->id, d->bus, d->bus_path);
    }
#endif
    if (live) {
        d->evidence = hid_diag_i2c_publish_locked(e, owner, d->bus, d->bus_path, &publication);
#ifdef RDCH_DOS_MODULE
        rdch_mod_device_snapshot(d->evidence, d->descriptor_found ? d->desc : NULL,
                                 d->setup_step, d->setup_result);
#endif
#ifdef HID_I2C_STATUS
        if (starting && !reason) {
            unsigned kinds = d->ptp ? HID_STATUS_PAD : 0;
            if (!kinds && d->touch) {
                if (TouchHostScreenContacts(d->touch)) kinds |= HID_STATUS_SCREEN;
                if (TouchHostHasPen(d->touch)) kinds |= HID_STATUS_PEN;
            }
            d->status_slot = hid_status_i2c_start(kinds);
            calibrate = d->touch ? d->status_slot : 0;
        }
#endif
        if (starting && !reason) hid_snap_i2c_taken(a, path, owner, pci, d->addr, d->descreg, e->irq_line);
    }
    irq_restore(f);
#ifdef HID_I2C_STATUS
    /* The store and the identity query are read outside the lock. */
    if (calibrate) i2c_cal_start(d, a, calibrate);
#endif
    hid_diag_i2c_finish(e, &publication);
    return live;
}

static int dropping;
static const struct i2c_bus_if *stopping_bus;

enum hid_i2c_stop_kind { STOP_PLATFORM, STOP_HOST, STOP_PLATFORM_SHUTDOWN };

static int sleep_device(const struct i2c_bus_if *bus, struct hi2c *d, int revalidate)
{
    u8 cmd[4];
    int result, pending;
    u32 f, now;

#ifdef HID_I2C_ASK_FIRST
    if (d->no_sleep) return 0;
#endif
    if (!bus || !d->sleep_due || !d->powered || d->in_xfer ||
        d->sleep_attempts >= HID_I2C_SLEEP_ATTEMPTS) return 0;
    /* A shutdown callback can be just a notification. A full platform
       stop invalidates the original token before the transfer returns. */
    if (revalidate && bus->open_bus(d->bus_path[0] ? d->bus_path : NULL,
                                    d->owner->id) != d->bus) return 0;
    f = irq_save();
    if (!d->sleep_due || !d->powered || d->in_xfer) {
        irq_restore(f);
        return 0;
    }
    now = plat_ms();
    if (d->sleep_attempts >= HID_I2C_SLEEP_ATTEMPTS ||
        (d->sleep_attempts && now - d->sleep_started >= HID_I2C_SLEEP_RETRY_MS)) {
        d->sleep_due = 0;
        irq_restore(f);
        return 0;
    }
    /* The first command starts the budget, even if a later caller retries it. */
    if (!d->sleep_attempts) d->sleep_started = now;
    d->sleep_attempts++;
    d->in_xfer = 1;
    irq_restore(f);
    cmd[0] = (u8)d->cmdreg;
    cmd[1] = (u8)(d->cmdreg >> 8);
    cmd[2] = 1;
    cmd[3] = 8;
    result = bus->xfer(d->bus, d->addr, cmd, sizeof(cmd), NULL, 0);
    f = irq_save();
    d->in_xfer = 0;
    if (result != I2C_XFER_BUSY) d->powered = d->sleep_due = 0;
    pending = d->sleep_due;
    irq_restore(f);
    return pending;
}

static void sleep_retries(const struct i2c_bus_if *bus, struct hi2c *d, int revalidate)
{
    /* A BUSY transfer may be below us on the stack. Retry within the budget
       without waiting for that caller to finish. */
    while (sleep_device(bus, d, revalidate)) {
    }
    d->sleep_due = 0;
}

static void sleep_stopped_device(const struct i2c_bus_if *bus, struct hi2c *d,
                                 enum hid_i2c_stop_kind kind)
{
    /* The platform can revoke the token as soon as its callback returns.
       Its shutdown notification can also leave the bus available afterwards. */
    if (kind == STOP_PLATFORM ||
        (kind == STOP_PLATFORM_SHUTDOWN && d->powered && !d->in_xfer))
        sleep_retries(bus, d, 0);
    else
        sleep_device(bus, d, 0);
}

static void setup_failure_sleep(struct hi2c *d)
{
    const struct i2c_bus_if *bus = stopping_bus ? stopping_bus : hid_bus_if;
    if (!setup_cancelled(d->bus)) {
        d->sleep_due = 1;
        sleep_device(bus, d, 0);
    }
    sleep_retries(bus, d, 1);
}

static void reap_closing(void)
{
    int i, kept = 0;
    const struct i2c_bus_if *bus;
    u32 f = irq_save();
    if (active || dropping || changing) {
        irq_restore(f);
        return;
    }
#ifdef HID_EVENT_INPUT
    reap_due = 0;
#endif
    dropping++;
    bus = stopping_bus ? stopping_bus : hid_bus_if;
    irq_restore(f);
#ifdef HID_I2C_MODULE_KBD
    later_reap();
#endif
    for (i = 0; i < ndev; i++)
        if (devs[i].closing) sleep_retries(bus, &devs[i], 1);

    f = irq_save();
    for (i = 0; i < ndev; i++) {
        struct hi2c *d = &devs[i];
        if (!d->closing) {
            if (kept != i) devs[kept] = *d;
            kept++;
            continue;
        }
#ifdef WIN9X
        if (d->touch) touch_drop(d);
#endif
        if (d->ptp) ptp_free(d->ptp);
        if (d->mouse) hid_mouse_free(d->mouse);
#ifdef HID_I2C_KBD
        kbd_free(d);
#endif
        kfree(d->buf);
        if (d->buttons) button_slots[d->buttons - buttons] = BUTTON_FREE;
    }
    ndev = kept;
    if (stopping_bus) {
        bus = stopping_bus;
        for (i = 0; i < HID_I2C_OWNERS; i++) {
            if (!owners[i].held) continue;
            owners[i].held = 0;
            bus->release(owners[i].id, &hid_client);
        }
        if (image_ref) {
            image_ref = 0;
            bus->release(I2C_IF_IMAGE, &hid_client);
        }
        hid_diag_i2c_firmware_detached();
        stopping_bus = NULL;
    }
    dropping--;
    irq_restore(f);
}

static void leave_active(void)
{
    u32 f = irq_save();
    int idle = --active == 0;
    irq_restore(f);
    if (idle) reap_closing();
}

static void free_desc_progress(struct hid_desc_progress *p)
{
    while (p) {
        struct hid_desc_progress *next = p->next;
        kfree(p);
        p = next;
    }
}

static void drop_owner_devices(const struct i2c_bus_if *bus, struct hid_i2c_owner *o,
                               int hw, enum hid_i2c_stop_kind kind)
{
    int i, released = 0;
    struct hi2c *candidate = NULL;
    struct i2c_inventory_entry *entries;
    struct hid_desc_progress *progress;
    struct hid_i2c_snapshot *failed;
    struct hid_i2c_snapshot *snapshots[MAXHI2C];
    unsigned closing = 0;
    u32 f = irq_save();
    dropping++;
    entries = o->scan.entries;
    failed = o->scan.failed.snapshot;
    o->scan.failed.snapshot = NULL;
    progress = o->desc_progress;
    o->desc_progress = NULL;
    o->scan.entries = NULL;
    o->retry = 0;
    if (setup_owner == o) {
        setup_stopped = 1;
        if (setup_device) {
            candidate = setup_device;
            /* The platform can close the owner as soon as its callback returns. */
            candidate->sleep_due = hw && (!candidate->in_xfer || kind != STOP_PLATFORM);
        }
    }
    for (i = 0; i < ndev; i++) {
        struct hi2c *d = &devs[i];
        if (d->owner != o) continue;
        if (d->closing) {
            if (!hw || kind == STOP_PLATFORM) d->sleep_due = 0;
            continue;
        }
        d->sleep_due = hw && (!d->in_xfer || kind != STOP_PLATFORM);
        d->closing = 1;
#ifdef HID_I2C_STATUS
        i2c_cal_stop(d);
        hid_status_i2c_stop(d->status_slot);
        d->status_slot = 0;
#endif
        closing |= 1U << i;
#ifdef HID_I2C_KBD
        /* Held keys go up before the queue closes. */
        kbd_release(d);
#endif
        snapshots[i] = hid_diag_i2c_stopped(d->evidence);
        if (d->buttons) {
            released |= *d->buttons;
            *d->buttons = 0;
            button_slots[d->buttons - buttons] = BUTTON_CLOSING;
        }
    }
    if (released) deliver_buttons(0, 0, 0, 0, 0, 0);
    irq_restore(f);

    if (candidate) sleep_stopped_device(bus, candidate, kind);
#ifdef RDCH_DOS_MODULE
    kfree(o->terminal);
    o->terminal = NULL;
    o->terminal_count = 0;
#endif
    kfree(entries);
    hid_snap_release(failed);
    free_desc_progress(progress);
    for (i = 0; i < ndev; i++) {
        struct hi2c *d = &devs[i];
        if (!(closing & (1U << i))) continue;
        hid_snap_release(snapshots[i]);
        sleep_stopped_device(bus, d, kind);
    }
    f = irq_save();
    dropping--;
#ifdef HID_I2C_MODULE_KBD
    later_drop(o);
#endif
    irq_restore(f);
}

#ifdef HID_I2C_MODULE_KBD
/* Lets a device go without a word to it: no SLEEP, no RESET. */
static void leave_device(struct hi2c *d)
{
    struct hid_i2c_snapshot *snapshot;
    int released;
    u32 f = irq_save();

    if (d->closing) {
        irq_restore(f);
        return;
    }
    snapshot = hid_diag_i2c_stopped(d->evidence);
    d->closing = 1;
    d->sleep_due = 0;
    d->again = AGAIN_NO;
    d->no_sleep = 1;
    leave_alone(d);
    if (d->buttons) {
        released = *d->buttons;
        *d->buttons = 0;
        button_slots[d->buttons - buttons] = BUTTON_CLOSING;
        if (released) deliver_buttons(0, 0, 0, 0, 0, 0);
    }
    irq_restore(f);
    hid_snap_release(snapshot);
}

/* The host has seen the end of a suspend: every device may be back in its first state. */
void hid_i2c_again(void)
{
    struct later_device *l;
    int i;

    for (i = 0; i < ndev; i++) {
        if (device_unavailable(&devs[i])) continue;
        kbd_release(&devs[i]);
        devs[i].again = AGAIN_NO;       /* one under way was for the state before */
        set_up_again(&devs[i]);
    }
    for (l = later_list; l; l = l->next) {
        l->phase = LATER_START;
        l->same = 0;
        l->at = plat_ms() - LATER_MS;
    }
}
#endif

static int already_attached(i2c_handle bus, unsigned addr)
{
    int i;
    for (i = 0; i < ndev; i++)
        if (!devs[i].closing && devs[i].bus == bus && devs[i].addr == addr) return 1;
    return 0;
}

static int setup_terminal(const struct hid_i2c_owner *o, i2c_handle bus, const char *path,
                          unsigned address,
                          const struct acpi_hidi2c *a)
{
    unsigned i;
    for (i = 0; i < o->terminal_count; ++i)
        if (o->terminal[i].bus == bus && o->terminal[i].address == address &&
            (bus || !strncmp(o->terminal[i].path, path ? path : "", sizeof(o->terminal[i].path))) &&
            !strncmp(o->terminal[i].seg, a->seg, sizeof(a->seg))) return (int)i;
    return -1;
}

static void mark_setup_terminal(struct hid_i2c_owner *o, i2c_handle bus, const char *path,
                                unsigned address,
                                const struct acpi_hidi2c *a, int no_descriptor)
{
    unsigned i = o->terminal_count++;
#ifdef RDCH_DOS_MODULE
    if (!o->terminal) {
        o->terminal = kmalloc(HID_I2C_TERMINAL_LIMIT * sizeof(*o->terminal));
        if (!o->terminal) {
            o->terminal_count--;
            return;
        }
    }
#endif
    o->terminal[i].bus = bus;
    o->terminal[i].address = address;
    strlcpy(o->terminal[i].path, path ? path : "", sizeof(o->terminal[i].path));
    o->terminal[i].no_descriptor = no_descriptor;
    strlcpy(o->terminal[i].seg, a->seg, sizeof(o->terminal[i].seg));
}

static void descriptor_refusal(u32 owner, i2c_handle bus, const char *path,
                               const struct acpi_hidi2c *a,
                               u32 address, const struct hi2c *d)
{
    int hinted = a && a->descreg != 0xffffU;
    unsigned step = hinted ? RDCH_STEP_IDENTIFY : RDCH_STEP_ACPI;
    unsigned reason = hinted ? RDCH_REASON_HID_DESC_INVALID : RDCH_REASON_HID_DESC_ADDR;
    const char *text = hinted ? "HID descriptor not valid" : "HID descriptor address not read";
    u32 detail = hinted ? RDCH_UNKNOWN : 0xffffU;
    u32 status = (u32)d->setup_result;

    if (a || d->raw_descriptor)
        hid_snap_i2c_refuse(hid_snap_i2c_new(a, owner, path, (unsigned)address,
            d->raw_descriptor ? d->raw_reg : d->descreg,
            NULL, NULL, 0, 0), step, reason, detail, status);
    client_refusal(owner, bus, path, step, reason, detail, status, text, a, address, 0, NULL);
}

static unsigned setup_reason(const struct hi2c *d, int result)
{
    if (result == HID_SETUP_RESET_TIMEOUT ||
        (result == HID_SETUP_RETRY && d->setup_step == HID_STEP_RESET &&
         setup_transient(d->setup_result))) return RDCH_REASON_HID_RESET;
    return RDCH_REASON_HID_SETUP;
}

static void snapshot_setup_failure(struct hi2c *d, const struct acpi_hidi2c *a,
                                   const u8 *rd, int rd_status)
{
    /* A guessed register can return input bytes. Export only a validated descriptor. */
    d->snapshot = hid_snap_i2c_new(a, d->owner->id, d->bus_path, d->addr,
        d->raw_descriptor ? d->raw_reg : d->descreg, d->descriptor_found ? d->desc : NULL, rd_status ? NULL : rd,
        d->descriptor_found ? le16(d->desc + 4) : 0, d->descriptor_found ? rd_status : 0);
}

static void setup_refusal(struct hid_i2c_owner *o, struct hi2c *d,
                          const struct acpi_hidi2c *a, int result)
{
    unsigned reason = setup_reason(d, result);
    unsigned step = reason == RDCH_REASON_HID_RESET ? RDCH_STEP_POWER : RDCH_STEP_IDENTIFY;
    u32 detail = reason == RDCH_REASON_HID_RESET ? 0 : (u32)d->setup_step;
    u32 detail2 = reason == RDCH_REASON_HID_RESET ? 0 : (u32)d->setup_result;
    const char *text = reason == RDCH_REASON_HID_RESET ?
                       "no answer to the reset" : "HID device setup failed";

    if (result == HID_SETUP_DESC_RETRY)
        snapshot_setup_failure(d, a, NULL, 0);
    client_refusal(o->id, d->bus, d->bus_path, step, reason, detail, detail2,
                   text, a, d->addr, d->reset_waited, d);
    hid_snap_i2c_refuse(d->snapshot, step, reason, detail, detail2);
    d->snapshot = NULL;
    publish_device(d, reason, a, 1);
}

static int owner_served(const struct hid_i2c_owner *o)
{
    int i;
    for (i = 0; i < ndev; ++i)
        if (!devs[i].closing && devs[i].owner == o) return 1;
    return 0;
}

static int described_attached(i2c_handle bus, const struct acpi_hidi2c *a,
                              u32 first_address)
{
    int i;
    for (i = 0; i < ndev; ++i) {
        const struct hi2c *d = &devs[i];
        if (d->closing || d->bus != bus) continue;
        if (a->seg[0]) {
            if (!strncmp(d->acpi_path, a->seg, sizeof(a->seg))) return 1;
        } else if (!d->acpi_path[0] && d->first_address == first_address) {
            return 1;
        }
    }
    return 0;
}

static void remember_failure(struct hid_i2c_scan *s, enum hid_setup_result result,
                             i2c_handle bus, const char *path, u32 address,
                             struct hi2c *d)
{
    /* A descriptor confirms the device. Otherwise a pending read is
       better evidence than a completed miss on an alternate resource. */
    if (s->failure && (s->failed.descriptor_found || !d ||
        (!d->descriptor_found &&
         (s->failure != HID_SETUP_NO_DESCRIPTOR || result != HID_SETUP_DESC_RETRY))))
        return;
    s->failure = result;
    s->failed_address = address;
    s->failed_bus = bus;
    s->failed_path = path;
    hid_snap_release(s->failed.snapshot);
    if (d) {
        s->failed = *d;
        d->snapshot = NULL;
    } else {
        s->failed.snapshot = NULL;
        s->failed.descriptor_found = 0;
    }
}

static int finish_entry(struct hid_i2c_owner *o, struct hid_i2c_scan *s,
                        const struct i2c_inventory_entry *e, u32 first_address)
{
    const struct acpi_hidi2c *a = &e->device;
    enum hid_setup_result failure = s->failure;
    u32 address = s->failed_address;
    i2c_handle bus = failure ? s->failed_bus : 0;
    const char *path = failure ? s->failed_path : NULL;
    int no_descriptor;

    if (!failure) {
        failure = HID_SETUP_NO_RESOURCES;
        address = first_address;
    }
    if (e->probed && failure == HID_SETUP_NO_RESOURCES) return 1;
    no_descriptor = e->probed && failure == HID_SETUP_NO_DESCRIPTOR;
    if (!s->desc_pending && o->terminal_count < HID_I2C_TERMINAL_LIMIT)
        mark_setup_terminal(o, bus, path, (unsigned)first_address, a, no_descriptor);
    if (no_descriptor) {
        /* A legacy address ACK alone does not identify a HID device. */
        descriptor_refusal(o->id, bus, path, NULL, address, &s->failed);
        return 0;
    }
    if (failure == HID_SETUP_UNOPENED)
        client_refusal(o->id, bus, path, RDCH_STEP_CONTROLLER, RDCH_REASON_CONTROLLER_OPEN,
                       0, 0, "controller does not open", a, address, 0, NULL);
    else if (failure == HID_SETUP_NO_RESOURCES)
        client_refusal(o->id, bus, path, RDCH_STEP_SYSTEM, RDCH_REASON_NO_RESOURCES,
                       0, 0, "no resources", a, address, 0, NULL);
    else if (failure == HID_SETUP_NO_DESCRIPTOR)
        descriptor_refusal(o->id, bus, path, a, address, &s->failed);
    else
        setup_refusal(o, &s->failed, a, failure);
    return 1;
}

/* A yielded pass keeps its inventory and first failure. The next event
   continues the same pass so a slow address cannot starve a later one. */
static void scan_owner(struct hid_i2c_owner *o, enum hid_i2c_scan_request request)
{
    /* setup_owner reserves the scan frame across transfers and callbacks. */
    static struct hid_i2c_scan s;
    struct hid_desc_progress *progress;
    int max = HID_I2C_SCAN_LIMIT, i, attempted = 0;
    int final_retry, retrying;
    u32 scope, start = plat_ms(), f;

    f = irq_save();
    /* The active pass owns its retry state, including when it yields. */
    if (request > o->fresh) o->fresh = request;
    if (!hid_bus_if || !core_ready || host_suspended || !o->held || !o->started ||
        setup_owner || dropping) {
        irq_restore(f);
        return;
    }
    active++;
    changing++;
    setup_owner = o;
    setup_stopped = 0;
    scope = o->id;
    s = o->scan;
    progress = o->desc_progress;
    o->desc_progress = NULL;
    o->scan.entries = NULL;
    o->scan.failed.snapshot = NULL;
    o->retry = 0;
    retrying = o->fresh == SCAN_RETRY;
    if (!retrying) {
        if (o->fresh == SCAN_RESUME) o->terminal_count = 0;
        o->fresh = SCAN_RETRY;
        o->retries = 0;
    } else if (!s.entries) {
        ++o->retries;
    }
    irq_restore(f);
    if (!retrying) {
        kfree(s.entries);
        s.entries = NULL;
        hid_snap_release(s.failed.snapshot);
        s.failed.snapshot = NULL;
        free_desc_progress(progress);
        progress = NULL;
    }
    if (!s.entries) {
        memset(&s, 0, sizeof(s));
        s.retrying = retrying;
        for (;;) {
            if ((u32)max > 0x7FFFFFFFUL / sizeof(*s.entries)) goto release;
            s.entries = kmalloc((u32)max * sizeof(*s.entries));
            if (!s.entries) {
                if (!scan_cancelled()) {
                    if (o->retries < HID_I2C_RETRY_LIMIT || KBD_WANTED())
                        o->retry = 1;
                    else
                        client_refusal(o->id, 0, NULL, RDCH_STEP_SYSTEM, RDCH_REASON_NO_MEMORY,
                                       0, 0, "no memory", NULL, RDCH_UNKNOWN, 0, NULL);
                }
                goto release;
            }
            if (scan_cancelled()) goto release;
            /* The all-owner view also includes unresolved ACPI entries. */
            hid_bus_if->inventory(s.entries, max, scope, &s.total, &s.complete);
            if (scan_cancelled()) goto release;
            if (!s.complete && scope != I2C_OWN_ALL) scope = I2C_OWN_ALL;
            else if (s.total <= max) break;
            kfree(s.entries);
            s.entries = NULL;
            if (s.total > max) max = s.total;
        }
        for (i = 0; i < s.total; ++i)
            if (!s.entries[i].probed && s.entries[i].owner == o->id) s.described = 1;
    }
    final_retry = s.retrying && o->retries == HID_I2C_RETRY_LIMIT && !KBD_WANTED();
    for (; s.entry < s.total; ++s.entry, s.resource = 0, s.failure = 0,
           s.pending = 0, s.desc_pending = 0) {
        const struct i2c_inventory_entry *e = &s.entries[s.entry];
        const struct acpi_hidi2c *a = &e->device;
        int attached = 0, skipped = 0;
        u32 first_address = a->nresource ? a->resource[0].addr : RDCH_UNKNOWN;

        if (!e->probed && (e->owner == I2C_OWN_UNKNOWN || a->incomplete)) {
            s.unresolved = 1;
            if (a->incomplete)
                inventory_refusal(e->owner, RDCH_REASON_ACPI_INCOMPLETE, 0,
                                  "ACPI tables not fully read", a);
            else {
                /* A controller that has yet to start can resolve this path. */
                if (!final_retry) s.retry = 1;
                else inventory_refusal(e->owner, RDCH_REASON_ACPI_OWNER_UNCERTAIN, 0,
                                       "ACPI device has no certain owner", a);
            }
            continue;
        }
        if (e->owner != o->id) continue;
        if (e->probed && (!s.complete || s.described || o->id > 0xFFFFUL)) continue;
        if (!e->probed) s.found = 1;
        if (setup_terminal(o, 0, NULL, (unsigned)first_address, a) >= 0) continue;

        for (; s.resource < a->nresource && s.resource < (int)ARRAY_SIZE(a->resource);
             ++s.resource) {
            const char *path = e->probed ? NULL : a->resource[s.resource].path;
            unsigned address = a->resource[s.resource].addr;
            i2c_handle bus;
            enum hid_setup_result result;
            struct hi2c *d;
            struct hid_desc_progress **link, *guess;
            unsigned rejected;
            int terminal;

            if (address > 0x7F || (path && !path[0])) continue;
            terminal = setup_terminal(o, 0, path, (unsigned)first_address, a);
            bus = 0;
            if (terminal < 0) {
                bus = hid_bus_if->open_bus(path, o->id);
                if (scan_cancelled()) goto release;
                if (bus) terminal = setup_terminal(o, bus, path, (unsigned)first_address, a);
            }
            if (terminal >= 0) {
                skipped = 1;
                if (!o->terminal[terminal].no_descriptor) s.found = 1;
                continue;
            }
            if (bus && ((!e->probed && described_attached(bus, a, first_address)) ||
                        already_attached(bus, address))) {
                attached = 1;
                break;
            }
#ifdef HID_I2C_ASK_FIRST
            if (device_left(o->id, path ? path : "", address)) {
                skipped = s.found = 1;
                continue;
            }
#endif
#ifdef HID_I2C_MODULE_KBD
            if (later_find(o, path, address)) {
                skipped = s.found = 1;
                continue;
            }
#endif
            if (o->terminal_count == HID_I2C_TERMINAL_LIMIT) goto release;
            if (!bus) {
                s.pending = 1;
                hid_snap_i2c_candidate(e->probed ? NULL : a, path, o->id, address,
                                       a->descreg, RDCH_REASON_CONTROLLER_OPEN);
#ifdef HID_I2C_MODULE_KBD
                if (path && KBD_WANTED() && later_add(o, a, s.resource, 0, NULL)) {
                    s.pending = 0;
                    skipped = s.found = 1;
                    continue;
                }
#endif
                remember_failure(&s, HID_SETUP_UNOPENED, bus, path, address, NULL);
                continue;
            }
            if (ndev == MAXHI2C) {
                int j;
                for (j = 0; j < ndev && !devs[j].closing; j++) ;
                /* A closing device gives its slot back after this pass yields. */
                if (j != ndev) goto yield;
#ifdef HID_I2C_MODULE_KBD
                if (path && KBD_WANTED() && later_add(o, a, s.resource, 0, NULL)) {
                    skipped = s.found = 1;  /* set up when a slot is free */
                    continue;
                }
#endif
                remember_failure(&s, HID_SETUP_NO_RESOURCES, bus, path, address, NULL);
                break;
            }
            /* Finish one setup before yielding between slow attempts. */
            if (s.retrying && attempted && plat_ms() - start >= RESET_TIMEOUT_MS) goto yield;
            attempted = 1;
            d = &devs[ndev];
            memset(d, 0, sizeof(*d));
            d->first_address = first_address;
            strlcpy(d->acpi_path, a->seg, sizeof(d->acpi_path));
            strlcpy(d->pnp_hid, a->hid, sizeof(d->pnp_hid));
            if (path) strlcpy(d->bus_path, path, sizeof(d->bus_path));
            /* Inventory can be reordered between passes. Key the rejected
               guesses to the transfer address and its ACPI hint. */
            for (link = &progress; (guess = *link) != NULL; link = &guess->next)
                if (guess->bus == bus && guess->address == address && guess->hint == a->descreg)
                    break;
            rejected = guess ? guess->rejected : 0;
            if (guess && guess->raw_descriptor) {
                d->raw_descriptor = 1;
                d->raw_reg = guess->raw_reg;
            }
            setup_device = d;
            result = try_device(bus, (u8)address, a->descreg, e->probed ? NULL : a,
                                &rejected, guess != NULL);
            setup_device = NULL;
            if (scan_cancelled()) {
                hid_snap_release(d->snapshot);
                d->snapshot = NULL;
                goto release;
            }
            if (result == HID_SETUP_DESC_RETRY) {
                s.pending = s.desc_pending = 1;
                if (!final_retry && !guess) {
                    guess = kmalloc(sizeof(*guess));
                    if (guess) {
                        guess->bus = bus;
                        guess->address = address;
                        guess->hint = a->descreg;
                        guess->next = NULL;
                        *link = guess;
                    }
                }
                if (guess) {
                    guess->rejected = rejected;
                    guess->raw_descriptor = d->raw_descriptor;
                    guess->raw_reg = d->raw_reg;
                }
            } else if (guess) {
                *link = guess->next;
                kfree(guess);
            }
            if (result == HID_SETUP_OK) {
                if (!publish_device(d, 0, e->probed ? NULL : a, 1)) goto release;
                attached = 1;
                break;
            }
            hid_snap_i2c_candidate(e->probed ? NULL : a, path, o->id, address,
                                   d->raw_descriptor ? d->raw_reg : d->descreg,
                                   result == HID_SETUP_NO_DESCRIPTOR ?
                                   (a->descreg == 0xffffU ? RDCH_REASON_HID_DESC_ADDR :
                                    RDCH_REASON_HID_DESC_INVALID) : setup_reason(d, result));
#ifdef HID_I2C_MODULE_KBD
            /* What is known not to be ours is left; nothing else is final. */
            if (KBD_WANTED() && (d->setup_step != HID_STEP_FUNCTION || d->garbled)) {
                if ((path || d->descriptor_found) && later_add(o, a, s.resource, !path, d)) {
                    s.pending = s.desc_pending = 0;
                    hid_snap_release(d->snapshot);
                    d->snapshot = NULL;
                    skipped = s.found = 1;
                    continue;
                }
                /* No memory for it, or nothing known to be at a usual address: the scan comes
                   back to it. */
                result = HID_SETUP_RETRY;
            }
#endif
            if (result == HID_SETUP_RETRY) s.pending = 1;
            remember_failure(&s, result, bus, path, address, d);
            hid_snap_release(d->snapshot);
            d->snapshot = NULL;
        }
        if (attached || (s.pending && !final_retry)) {
            s.found = 1;
            if (!attached) s.retry = 1;
        } else if (!skipped || s.failure) {
            s.found |= finish_entry(o, &s, e, first_address);
        }
        hid_snap_release(s.failed.snapshot);
        s.failed.snapshot = NULL;
    }
    o->retry = s.retry;
    if (s.complete) {
        i2c_handle empty_bus = 0;
        if (!s.found && o->id <= 0xFFFFUL && !owner_served(o))
            empty_bus = hid_bus_if->open_bus(NULL, o->id);
        if (scan_cancelled()) goto release;
        hid_diag_i2c_started(o->id, empty_bus ? RDCH_REASON_ACPI_NOT_PRESENT : 0);
        if (empty_bus)
            inventory_refusal(o->id, RDCH_REASON_ACPI_NOT_PRESENT, 0,
                              "no HID over I2C device in the platform inventory", NULL);
    } else {
        int served = owner_served(o);
        if (served) hid_diag_i2c_started(o->id, 0);
        if (!s.unresolved) {
            if (s.total == HID_I2C_SCAN_LIMIT && !s.entries[s.total - 1].probed) {
                if (!served)
                    inventory_refusal(o->id, RDCH_REASON_ACPI_LIST_FULL, (u32)s.total,
                                      "ACPI device list is full", NULL);
            } else if (!final_retry) {
                o->retry = 1;
            } else if (!served) {
                inventory_refusal(o->id, RDCH_REASON_ACPI_INCOMPLETE, 0,
                                  "ACPI tables not fully read", NULL);
            }
        }
    }
    goto release;
yield:
    f = irq_save();
    if (!scan_cancelled()) {
        o->scan = s;
        o->retry = 1;
        s.entries = NULL;
        s.failed.snapshot = NULL;
    }
    irq_restore(f);
release:
    hid_snap_release(s.failed.snapshot);
    kfree(s.entries);
    f = irq_save();
    if (!scan_cancelled()) {
        o->retry_at = plat_ms();
        if (o->retry) {
            o->desc_progress = progress;
            progress = NULL;
        }
    }
    setup_owner = NULL;
    changing--;
    irq_restore(f);
    free_desc_progress(progress);
    leave_active();
}

static struct hid_i2c_owner *find_owner(u32 id)
{
    int i;
    for (i = 0; i < HID_I2C_OWNERS; i++)
        if (owners[i].held && owners[i].id == id) return &owners[i];
    return NULL;
}

#ifdef RDCH_DOS_MODULE
int rdch_mod_owner_held(uint32_t id) { return find_owner(id) != NULL; }
#endif

static void client_attach(u32 id)
{
    int i, result;
    if (!hid_bus_if || find_owner(id)) return;
    hid_snap_controller(id, 0);
    for (i = 0; i < HID_I2C_OWNERS && owners[i].held; i++) ;
    if (i == HID_I2C_OWNERS) {
        client_refusal(id, 0, NULL, RDCH_STEP_CONTROLLER, RDCH_REASON_CONTROLLER_OPEN,
                       RDCH_UNKNOWN, 0, "I2C controller limit reached", NULL, RDCH_UNKNOWN, 0, NULL);
        return;
    }
    result = hid_bus_if->addref(id, &hid_client);
    if (result) {
        client_refusal(id, 0, NULL, RDCH_STEP_CONTROLLER, RDCH_REASON_CONTROLLER_OPEN,
                       (u32)result, 0, "could not acquire the platform I2C controller reference",
                       NULL, RDCH_UNKNOWN, 0, NULL);
        return;
    }
    hid_snap_controller(id, 1);
    memset(&owners[i], 0, sizeof(owners[i]));
    owners[i].id = id;
    owners[i].held = owners[i].started = 1;
    scan_owner(&owners[i], SCAN_START);
}

static void client_detach(u32 id, int hw)
{
    const struct i2c_bus_if *bus = stopping_bus ? stopping_bus : hid_bus_if;
    struct hid_i2c_owner *o = find_owner(id);
    hid_snap_controller(id, -1);
    if (!o) return;
    changing++;
    o->started = 0;
    drop_owner_devices(bus, o, hw, STOP_PLATFORM);
    if (id == I2C_OWN_NONE) hid_diag_i2c_firmware_detached();
    if (o->held) {
        o->held = 0;
        if (bus) bus->release(id, &hid_client);
    }
    changing--;
    reap_closing();
}

static void client_suspend(u32 id)
{
    struct hid_i2c_owner *o = find_owner(id);
    if (!o) return;
    changing++;
    o->started = 0;
    drop_owner_devices(stopping_bus ? stopping_bus : hid_bus_if, o, 1, STOP_PLATFORM);
    changing--;
    reap_closing();
}

static void client_resume(u32 id)
{
    struct hid_i2c_owner *o = find_owner(id);
    if (!o) return;
    o->started = 1;
    scan_owner(o, SCAN_RESUME);
}

/* Called with interrupts masked by the dynamic exit admission check. */
int hid_i2c_teardown_busy(void)
{
    return active || changing || dropping
#ifdef HID_EVENT_INPUT
           || reap_due
#endif
           ;
}

#ifdef HID_EVENT_INPUT
/* Appy context only. */
void hid_i2c_reap_deferred(void)
{
    if (reap_due) reap_closing();
}
#endif

static void stop_client(enum hid_i2c_stop_kind kind)
{
    const struct i2c_bus_if *bus = hid_bus_if;
    int i;
    if (!bus) {
#ifdef HID_EVENT_INPUT
        /* An earlier stop can have left the reap to the input event. */
        reap_closing();
#endif
        return;
    }
    changing++;
    registered = 0;
    /* Sleep after the admitted transfer returns, while both references are held. */
    stopping_bus = bus;
    hid_bus_if = NULL;
    hid_snap_controllers_clear();
    for (i = 0; i < HID_I2C_OWNERS; i++)
        if (owners[i].held) drop_owner_devices(bus, &owners[i], owners[i].started, kind);
    changing--;
    reap_closing();
}

void hid_i2c_stop(void)
{
    stop_client(STOP_HOST);
}

static void client_shutdown(void)
{
    stop_client(STOP_PLATFORM_SHUTDOWN);
}

static const struct i2c_client hid_client = {
    client_attach, client_detach, client_suspend, client_resume, client_shutdown
};

/* The caller still has interrupts masked from the DDB lookup. */
int hid_i2c_hold_bus(const struct i2c_bus_if *bus, u32 version, int *replace)
{
    int result;

    /* The old image must finish releasing its client before a replacement registers. */
    *replace = hid_bus_if && hid_bus_if != bus;
    if (*replace || stopping_bus) return I2C_IF_NOT_READY;
    if (!hid_bus_if) {
        result = bus->addref(I2C_IF_IMAGE, &hid_client);
        if (result) return result;
        image_ref = 1;
        hid_bus_if = bus;
    }
    hid_platform_version = version;
    return 0;
}

int hid_i2c_retry(void)
{
    int result;

    if (!hid_bus_if || registered) return 0;
    result = hid_bus_if->register_client(&hid_client);
    /* Registration may replay shutdown as well as attachment. */
    if (!hid_bus_if) return 0;
    if (!result) {
        registered = 1;
        hid_diag_i2c_started(RDCH_UNKNOWN, 0);
    } else if (result != I2C_IF_NOT_READY) hid_i2c_stop();
    return result;
}

int hid_i2c_connect(const struct i2c_bus_if *bus, u32 version)
{
    int replace, result;
    u32 f;

    if (!bus) return 0;
    if (hid_bus_if && hid_bus_if != bus) hid_i2c_stop();
    f = irq_save();
    result = hid_i2c_hold_bus(bus, version, &replace);
    irq_restore(f);
    return result ? result : hid_i2c_retry();
}

int hid_i2c_connected(void) { return registered; }

void hid_i2c_core_start(void)
{
    int i, resuming = host_suspended;
    core_ready = 1;
    host_suspended = 0;
    for (i = 0; i < HID_I2C_OWNERS; i++) {
        if (!owners[i].held) continue;
        scan_owner(&owners[i], resuming ? SCAN_RESUME : SCAN_START);
    }
}

void hid_i2c_core_suspend(void)
{
    int i;
    changing++;
    host_suspended = 1;
    for (i = 0; i < HID_I2C_OWNERS; i++)
        if (owners[i].held)
            drop_owner_devices(hid_bus_if, &owners[i], owners[i].started, STOP_HOST);
    changing--;
    reap_closing();
}

#ifdef HID_I2C_MODULE_KBD
#define RETRY_WAIT(o) ((o)->retries < HID_I2C_RETRY_LIMIT || !KBD_WANTED() ? HID_I2C_RETRY_MS : 2000UL)
#else
#define RETRY_WAIT(o) HID_I2C_RETRY_MS
#endif
static struct hid_i2c_owner *retry_owner(void)
{
    int i;
    u32 now;
    if (changing || dropping || !hid_bus_if || !registered || !core_ready || host_suspended)
        return NULL;
    now = plat_ms();
    for (i = 0; i < HID_I2C_OWNERS; i++) {
        struct hid_i2c_owner *o = &owners[i];
        if (!o->held || !o->started) continue;
        if (o->fresh != SCAN_RETRY) return o;
        if (o->retry && (o->scan.entries || o->retries < HID_I2C_RETRY_LIMIT || KBD_WANTED()) &&
            now - o->retry_at >= RETRY_WAIT(o))
            return o;
    }
    return NULL;
}

int hid_i2c_discovery_due(void)
{
    return retry_owner() != NULL;
}

#ifdef HID_I2C_MODULE_KBD
/* One step of a set-up made again. A stop during its transfers marks l gone. */
static void later_try(struct later_device *l)
{
    const struct acpi_hidi2c *a = &l->device;
    const char *path = later_path(l);
    unsigned address = a->resource[l->resource].addr, rejected = 0;
    u32 first = a->resource[0].addr, f = irq_save();
    enum hid_setup_result result;
    struct hi2c *d = &devs[ndev];
    i2c_handle bus;

    active++;
    changing++;
    setup_owner = l->owner;
    setup_stopped = 0;
    later_now = l;
    irq_restore(f);
    memset(d, 0, sizeof(*d));
    d->first_address = first;
    strlcpy(d->acpi_path, a->seg, sizeof(d->acpi_path));
    strlcpy(d->pnp_hid, a->hid, sizeof(d->pnp_hid));
    if (path) strlcpy(d->bus_path, path, sizeof(d->bus_path));
    bus = hid_bus_if->open_bus(path, l->owner->id);
    if (scan_cancelled()) goto out;
    if (!bus) {
        l->phase = LATER_START;
        l->at = plat_ms();
        goto out;
    }
    if ((!l->probed && described_attached(bus, a, first)) || already_attached(bus, address)) {
        l->gone = 1;
        goto out;
    }
    setup_device = d;
    if (l->phase == LATER_RESET) {
        d->owner = l->owner;
        d->bus = bus;
        d->addr = (u8)address;
        d->no_sleep = 1;
        if (a->gctl[0]) {
            strlcpy(d->gctl, a->gctl, sizeof(d->gctl));
            d->gpin = a->gpin;
            d->gact = (u8)(((a->gflags >> 1) & 3) == 0 ? 1 : 0);
            if (irq_line(d) == 1) l->seen = 1;
            if (scan_cancelled()) goto out;
            /* as at the first set-up: the line tells the end, or half of the time is over */
            if (!l->seen && plat_ms() - l->at < RESET_TIMEOUT_MS / 2) goto out;
        }
        d->buf = kmalloc(l->inlen + 2U);
        l->missed = !d->buf || device_xfer(d, NULL, 0, d->buf, l->inlen);
        l->read_at = plat_ms();
        if (!l->missed && !le16(d->buf)) l->phase = LATER_READY;
        else if (plat_ms() - l->at >= (l->missed ? WAKING_MS : RESET_TIMEOUT_MS)) {
            l->silent = 1;
            l->phase = LATER_READY;
        }
        kfree(d->buf);
        d->buf = NULL;
        if (scan_cancelled() || l->phase != LATER_READY) goto out;
        l->reset_at = l->at;
        l->tried = 0;
    }
    trying = l;
    result = try_device(bus, (u8)address, a->descreg, l->probed ? NULL : a, &rejected, 0);
    trying = NULL;
    setup_device = NULL;
    if (!scan_cancelled()) {
        if (result == HID_SETUP_OK) {
            if (l->phase == LATER_READY) d->reset_started = l->reset_at;
            publish_device(d, 0, l->probed ? NULL : a, 1);
            l->gone = 1;
        } else if (l->phase != LATER_RESET && d->setup_step == HID_STEP_FUNCTION && !d->garbled) {
            l->gone = 1;                /* not ours, and left */
        } else {
            l->at = plat_ms();
            l->tried = 1;
            /* Not ready after its RESET: another one only when it has had its time. */
            if (l->phase == LATER_START || l->phase == LATER_READY && l->at - l->reset_at >= WAKING_MS)
                l->phase = LATER_START;
            l->missed = 0;
            if (!d->garbled || l->sum != d->asked_sum) l->same = 0;
            else if (l->same < LATER_SAME) l->same++;
            l->sum = d->garbled ? d->asked_sum : 0;
        }
    }
    if (result != HID_SETUP_OK) {
        hid_snap_release(d->snapshot);
        d->snapshot = NULL;
    }
out:
    f = irq_save();
    setup_device = NULL;
    setup_owner = NULL;
    later_now = NULL;
    changing--;
    irq_restore(f);
    leave_active();
}

/* From every poll: at most one step of one device, a few short transfers. */
static void later_poll(void)
{
    struct later_device *l;
    u32 now = plat_ms();

    if (active || changing || dropping || setup_owner) return;
    later_reap();
    if (!hid_bus_if || !registered || !core_ready || host_suspended) return;
    for (l = later_list; l; l = l->next) {
        if (!KBD_WANTED()) {            /* let go: the firmware's, without a word */
            leave_place(l->owner->id, l->probed ? "" : later_path(l), l->device.resource[l->resource].addr);
            l->gone = 1;
            continue;
        }
        if (!l->owner->held || !l->owner->started || ndev == MAXHI2C ||
            ((l->phase == LATER_START || l->phase == LATER_READY && l->tried) && now - l->at < (l->same < LATER_SAME ? LATER_MS : LATER_SLOW_MS)) ||
            (l->phase == LATER_RESET && l->missed && now - l->read_at < MISSED_MS)) continue;
        later_try(l);
        return;
    }
}
#endif

void hid_i2c_discover(void)
{
    struct hid_i2c_owner *o = retry_owner();
    if (o) scan_owner(o, SCAN_RETRY);
#ifdef HID_I2C_MODULE_KBD
    else later_poll();
#endif
}
