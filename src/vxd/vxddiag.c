/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pnpint.h"
#include "hidid.h"
#include "hidlog.h"
#include "rdchctl.h"
#include "sertouch.h"
#include "vxddiag.h"
#if defined(WIN9X) && defined(PKG_HID)
#include "vxdcal.h"
#endif
#include "i2cbus.h"

#define HKLM 0x80000002UL
#define WINHID_REG_BINARY 3
#define WINHID_REG_DWORD 4
/* Windows Me DDK VMM.INC: SYSSTATE_VXDINITCOMPLETED. */
#define HID_DIAG_INIT_COMPLETE 0x40000000UL
#define HID_DIAG_RETRY_MS 50
extern u32 __cdecl vmm_reg_open(u32 key, const char *sub, u32 *out);
extern u32 __cdecl vmm_reg_close(u32 key);
extern u32 __cdecl vmm_reg_query(u32 key, const char *name, u32 *rsv,
                                 u32 *type, void *data, u32 *len);

static struct rdch_slots hid_refusal_slots;
static struct rdch_once hid_refusal_once;
static struct rdch_evidence_table hid_evidence;
static struct rdch_slots hid_pending_slots;

/* A platform handle is valid only in this session and has no PCI encoding. */
struct hid_i2c_diag_bus {
    u32 handle;
    int firmware, unresolved;
    char path[sizeof(((struct acpi_hidi2c *)0)->resource[0].path)];
};

/* The VxD writes only an ACPI name segment before the NUL in ACPI_PATH.
 * Version 1 padding holds the owner flag at byte 159 and the path at 160. */
#define HID_RF_BUS_PATH (RDCH_RF_ACPI_PATH + 16)
#define HID_RF_BUS_FIRMWARE (HID_RF_BUS_PATH - 1)
#define HID_RF_BUS_PATH_SIZE 32U
typedef char hid_rf_paths_fit[
    sizeof(((struct acpi_hidi2c *)0)->seg) <= HID_RF_BUS_FIRMWARE - RDCH_RF_ACPI_PATH &&
    sizeof(((struct hid_i2c_diag_bus *)0)->path) <= HID_RF_BUS_PATH_SIZE &&
    HID_RF_BUS_PATH + HID_RF_BUS_PATH_SIZE == RDCH_RF_VALUES ? 1 : -1];

static struct hid_i2c_diag_bus hid_refusal_bus[RDCH_RF_SLOTS];
static struct hid_i2c_diag_bus hid_once_bus[RDCH_ONCE_MAX];
static struct hid_i2c_diag_bus hid_evidence_bus[RDCH_EV_MAX];
static u32 hid_diag_event, hid_diag_appy, hid_diag_retry_timer;
static int hid_diag_appy_running, hid_diag_retry_wait;
static int hid_diag_check_ready, hid_diag_event_running;
static int hid_diag_ready, hid_diag_retried, hid_diag_write_pending;

#define HID_REPORT_LOG_COUNT 16U
#define HID_REPORT_LOG_BYTES 32U

struct hid_report_log {
    unsigned function, length;
    u8 data[HID_REPORT_LOG_BYTES];
};

static struct hid_report_log hid_report_log[HID_REPORT_LOG_COUNT];
static unsigned hid_report_first, hid_report_count;
static u32 hid_diag_opts2;
static const char hid_options_key[] = "Software\\RDC\\WinHid";
static const char hid_diagnostics_key[] = "Software\\RDC\\WinHid\\Diagnostics";

extern u32 __cdecl vmm_reg_create(u32 key, const char *sub, u32 *out);
extern u32 __cdecl vmm_reg_set(u32 key, const char *name, u32 reserved,
                               u32 type, const void *data, u32 size);
extern u32 __cdecl vmm_reg_flush(u32 key);
extern void __cdecl thk_hid_diag(void);
extern void __cdecl thk_hid_diag_appy(u32 ref);
extern void __cdecl thk_hid_diag_retry(void);
extern u32 __cdecl hid_map_pm(u32 vm, struct crs *client, u32 size);

void hid_queue_diagnostics(void)
{
    if (hid_diag_event || vxd_hid_unloading() || pnp_shutting_down()) return;
    if (hid_diag_check_ready ? !hid_diag_retry_timer :
        hid_diag_ready && (hid_report_count || hid_log_serial_pending() ||
            (hid_diag_write_pending && !hid_diag_appy && !hid_diag_appy_running &&
             !hid_diag_retry_wait))) {
        hid_diag_event = vmm_priority_event(0x1000, vmm_sys_vm(), PEF_SYSTEM_WORK,
                                            0, (void *)thk_hid_diag, 0);
        if (!hid_diag_event && !hid_diag_retry_timer)
            hid_diag_retry_timer = vmm_set_timeout(HID_DIAG_RETRY_MS, (void *)thk_hid_diag_retry, 0);
    }
}

static void hid_schedule_diagnostics(void)
{
    if (hid_refusal_slots.dirty) hid_diag_write_pending = 1;
    hid_queue_diagnostics();
}

static void hid_flush_report_log(void)
{
    static const char hex[] = "0123456789abcdef";
    /* Only the queued diagnostic event formats these lines. */
    static char line[HID_REPORT_LOG_BYTES * 3 + 40];
    unsigned batch, i, n;
    u32 f;

    /* Bound the work even if the input IRQ refills the queue during this event. */
    for (batch = 0; batch < HID_REPORT_LOG_COUNT; ++batch) {
        struct hid_report_log report;
        char *end;

        f = irq_save();
        if (!hid_diag_ready || !hid_report_count || pnp_shutting_down()) {
            irq_restore(f);
            break;
        }
        report = hid_report_log[hid_report_first];
        hid_report_first = (hid_report_first + 1) % HID_REPORT_LOG_COUNT;
        --hid_report_count;
        irq_restore(f);

        end = line + ksnprintf(line, sizeof(line), "%s: report %u bytes:",
                              report.function == HID_PS2_DIAG ? "ps2" : "smb",
                              report.length);
        n = MIN(report.length, HID_REPORT_LOG_BYTES);
        for (i = 0; i < n; ++i) {
            *end++ = ' ';
            *end++ = hex[report.data[i] >> 4];
            *end++ = hex[report.data[i] & 15];
        }
        if (n < report.length) {
            memcpy(end, " ...", 4);
            end += 4;
        }
        *end++ = '\n';
        *end = 0;
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "%s", line));
    }
}

static void hid_read_diagnostics(void)
{
    /* Initialization is the only reader of the saved refusal slots. */
    static struct rdch_refusal record;
    char name[] = "Refusal0";
    u32 key, type, length;
    unsigned i;

    if (vmm_reg_open(HKLM, hid_diagnostics_key, &key)) return;
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        struct hid_i2c_diag_bus *bus = &hid_refusal_bus[i];
        u8 *raw = hid_refusal_slots.record[i];

        name[7] = (char)('0' + i);
        length = RDCH_RF_SIZE;
        if (!vmm_reg_query(key, name, NULL, &type, raw, &length) &&
            type == WINHID_REG_BINARY &&
            rdch_refusal_read(&record, raw, length) == RDCH_READ_OK &&
            record.id.driver == RDCH_DRV_VXD) {
            memset(bus, 0, sizeof(*bus));
            if (record.id.function == RDCH_FN_I2CHID && record.id.pci_loc == RDCH_UNKNOWN) {
                bus->firmware = raw[HID_RF_BUS_FIRMWARE] == 1 &&
                    !raw[HID_RF_BUS_FIRMWARE - 1];
                /* Older records imply firmware ownership with a saved path. */
                if ((bus->firmware || !raw[HID_RF_BUS_FIRMWARE]) &&
                    raw[HID_RF_BUS_PATH] && !raw[HID_RF_BUS_PATH + HID_RF_BUS_PATH_SIZE - 1]) {
                    bus->firmware = 1;
                    strlcpy(bus->path, (const char *)raw + HID_RF_BUS_PATH, sizeof(bus->path));
                }
                bus->unresolved = !bus->firmware &&
                    record.reason == RDCH_REASON_ACPI_OWNER_UNCERTAIN;
            }
            if (record.id.function == RDCH_FN_PS2 && rdch_refusal_remove_ccb(raw))
                hid_refusal_slots.dirty |= 1U << i;
            hid_refusal_slots.present |= 1U << i;
        }
    }
    length = sizeof(hid_refusal_slots.overwritten);
    if (vmm_reg_query(key, "Overwritten", NULL, &type, &hid_refusal_slots.overwritten, &length) ||
        type != WINHID_REG_DWORD || length != sizeof(hid_refusal_slots.overwritten))
        hid_refusal_slots.overwritten = 0;
    vmm_reg_close(key);
}

void hid_diag_tick(void)
{
    if (!hid_diag_retry_timer) hid_diag_retry_wait = 0;
    hid_queue_diagnostics();
}

void __cdecl hid_diag_retry_timeout(void)
{
    u32 f = irq_save();
    hid_diag_retry_timer = 0;
    hid_diag_tick();
    irq_restore(f);
}

void __cdecl hid_flush_diagnostics(void)
{
    u32 f, request;
    int schedule;

    f = irq_save();
    hid_diag_event_running = 1;
    if (hid_diag_check_ready) {
        u32 state;
        /* Dynamic init may have run with IF clear. The priority event waits for STI. */
        irq_restore(f);
        state = vmm_get_system_init_state();
        f = irq_save();
        if (hid_diag_check_ready && !pnp_shutting_down()) {
            if (state == SYSSTATE_IF_CLEAR)
                hid_diag_retry_timer = vmm_set_timeout(HID_DIAG_RETRY_MS, (void *)thk_hid_diag_retry, 0);
            else
                hid_diag_dynamic_ready(state);
        }
    }
    irq_restore(f);

    hid_flush_report_log();
    /* PEF_SYSTEM_WORK includes PEF_WAIT_FOR_STI. */
    if (hid_diag_ready && !pnp_shutting_down()) hid_log_serial_drain();
    f = irq_save();
    schedule = hid_diag_ready && hid_diag_write_pending && !hid_diag_appy &&
               !hid_diag_appy_running && !hid_diag_retry_wait && !pnp_shutting_down();
    if (schedule) {
        irq_restore(f);
        request = shell_appy_event(thk_hid_diag_appy, 0);
        f = irq_save();
        if (!hid_diag_ready || pnp_shutting_down()) {
            if (request) shell_cancel_appy_event(request);
        } else if (request) {
            hid_diag_appy = request;
        } else if (!hid_diag_retried) {
            /* The shell may not be ready yet. Give it time before retrying. */
            hid_diag_retried = 1;
            hid_diag_retry_wait = 1;
            hid_diag_retry_timer = vmm_set_timeout(HID_DIAG_RETRY_MS, (void *)thk_hid_diag_retry, 0);
        } else {
            hid_diag_write_pending = 0;
        }
    }
    hid_diag_event = 0;
    hid_diag_event_running = 0;
    hid_queue_diagnostics();
    irq_restore(f);
}

void __cdecl hid_diag_appy_write(u32 ref)
{
    char name[] = "Refusal0";
    unsigned i, dirty;
    u32 f = irq_save(), key;
    int failed;
    (void)ref;

    hid_diag_appy = 0;
    dirty = hid_diag_write_pending ? hid_refusal_slots.dirty : 0;
    if (!hid_diag_ready || !dirty || pnp_shutting_down()) {
        hid_diag_write_pending = 0;
        irq_restore(f);
        return;
    }
    hid_diag_appy_running = 1;
    hid_pending_slots = hid_refusal_slots;
    hid_refusal_slots.dirty = 0;
    hid_diag_write_pending = 0;
    irq_restore(f);

    failed = vmm_reg_create(HKLM, hid_diagnostics_key, &key) != 0;
    if (!failed) {
        for (i = 0; i < RDCH_RF_SLOTS; ++i) {
            if (!(dirty & (1U << i))) continue;
            name[7] = (char)('0' + i);
            if (vmm_reg_set(key, name, 0, WINHID_REG_BINARY,
                            hid_pending_slots.record[i], RDCH_RF_SIZE))
                failed = 1;
        }
        if (vmm_reg_set(key, "Overwritten", 0, WINHID_REG_DWORD,
                        &hid_pending_slots.overwritten, sizeof(u32)))
            failed = 1;
        if (vmm_reg_flush(key)) failed = 1;
        vmm_reg_close(key);
    }

    f = irq_save();
    hid_diag_appy_running = 0;
    if (failed) {
        hid_refusal_slots.dirty |= dirty;
        /* Retry once from a fresh event. Keep failed slots dirty for
         * the next start or refusal if the registry remains unavailable. */
        if (!hid_diag_retried && hid_diag_ready) {
            hid_diag_retried = 1;
            hid_diag_write_pending = 1;
        }
    } else {
        hid_diag_retried = 0;
    }
    hid_queue_diagnostics();
    irq_restore(f);
}

static void hid_discard_reports(void);

static int hid_save_level(u32 level)
{
    u32 key, result, f;

    if (vmm_reg_create(HKLM, hid_options_key, &key)) return 0;
    result = vmm_reg_set(key, "DebugLevel", 0, WINHID_REG_DWORD, &level, sizeof(level));
    vmm_reg_close(key);
    if (result) return 0;
    f = irq_save();
    hid_log_set_level(level);
    if (level != RDCH_LEVEL_DIAG) hid_discard_reports();
    irq_restore(f);
    return 1;
}

int hid_same_i2c_device(const char *earlier_seg, u32 earlier_owner,
                        const char *seg, u32 owner)
{
    return seg[0] && earlier_owner == owner &&
           !strncmp(earlier_seg, seg, RDCH_PATH_SIZE);
}

static int hid_i2c_unresolved_reason(u32 reason)
{
    /* Firmware-owned devices also lack a PCI location. */
    return reason == RDCH_REASON_ACPI_OWNER_UNCERTAIN ||
           reason == RDCH_REASON_ACPI_INCOMPLETE;
}

static struct hid_i2c_diag_bus hid_i2c_diag_bus(u32 owner, u32 handle, const char *path)
{
    struct hid_i2c_diag_bus bus = {0};

    bus.unresolved = owner == I2C_OWN_UNKNOWN;
    bus.firmware = owner == I2C_OWN_NONE;
    if (bus.firmware) {
        bus.handle = handle;
        if (path) strlcpy(bus.path, path, sizeof(bus.path));
    }
    return bus;
}

static int hid_i2c_same_bus(const struct hid_i2c_diag_bus *a, const struct hid_i2c_diag_bus *b)
{
    if (a->firmware != b->firmware || a->unresolved != b->unresolved) return 0;
    if (a->handle && b->handle) return a->handle == b->handle;
    return !strncmp(a->path, b->path, sizeof(a->path));
}

static int hid_i2c_named_match(const char *earlier_seg, u32 earlier_owner, int unresolved,
                               const char *seg, u32 owner, int resolved)
{
    if (unresolved && resolved)
        return seg[0] && !strncmp(earlier_seg, seg, RDCH_PATH_SIZE);
    return hid_same_i2c_device(earlier_seg, earlier_owner, seg, owner);
}

static int hid_i2c_path_identity(const struct rdch_identity *id,
                                 const struct hid_i2c_diag_bus *bus,
                                 const struct rdch_identity *device,
                                 const struct hid_i2c_diag_bus *device_bus)
{
    if (id->driver != RDCH_DRV_VXD || id->function != RDCH_FN_I2CHID) return 0;
    if (!device->acpi_path[0])
        return rdch_same_identity(id, device) && hid_i2c_same_bus(bus, device_bus);
    if (bus->unresolved && !device_bus->unresolved)
        return hid_i2c_named_match(id->acpi_path, id->pci_loc, 1,
                                   device->acpi_path, device->pci_loc, 1);
    return hid_same_i2c_device(id->acpi_path, id->pci_loc, device->acpi_path, device->pci_loc) &&
           hid_i2c_same_bus(bus, device_bus);
}

static void hid_forget_once(unsigned i)
{
    unsigned last = --hid_refusal_once.count;
    hid_refusal_once.entry[i] = hid_refusal_once.entry[last];
    hid_once_bus[i] = hid_once_bus[last];
}

static int hid_first_refusal_reason(const struct rdch_identity *id, u32 reason,
                                    const struct hid_i2c_diag_bus *bus)
{
    unsigned i;

    for (i = 0; i < hid_refusal_once.count; ++i) {
        const struct rdch_once_entry *entry = &hid_refusal_once.entry[i];
        if (entry->reason == reason &&
            (id->function == RDCH_FN_I2CHID ?
             hid_i2c_same_bus(&hid_once_bus[i], bus) &&
             hid_i2c_path_identity(&entry->id, &hid_once_bus[i], id, bus) :
             rdch_same_identity(&entry->id, id)))
            return 0;
    }
    if (i == RDCH_ONCE_MAX) return 0;
    hid_refusal_once.entry[i].id = *id;
    hid_refusal_once.entry[i].reason = reason;
    hid_once_bus[i] = *bus;
    ++hid_refusal_once.count;
    return 1;
}

static unsigned hid_i2c_refusal_slot(const struct rdch_identity *id,
                                    const struct hid_i2c_diag_bus *bus)
{
    static struct rdch_refusal r; /* The caller holds the evidence lock. */
    unsigned i, free_slot = RDCH_RF_SLOTS, oldest = 0;

    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        const u8 *raw = hid_refusal_slots.record[i];
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_refusal_read(&r, raw, RDCH_RF_SIZE) == RDCH_READ_OK &&
            rdch_same_identity(&r.id, id) && hid_i2c_same_bus(&hid_refusal_bus[i], bus))
            return i;
        if (!(hid_refusal_slots.present & (1U << i)) ||
            rdch_get32(raw + RDCH_RF_STEP) == RDCH_STEP_CLEARED) {
            if (free_slot == RDCH_RF_SLOTS) free_slot = i;
        }
        if (rdch_get32(raw + RDCH_RF_UPTIME_MS) <
            rdch_get32(hid_refusal_slots.record[oldest] + RDCH_RF_UPTIME_MS))
            oldest = i;
    }
    return free_slot != RDCH_RF_SLOTS ? free_slot : oldest;
}

static void hid_write_refusal_bus(unsigned i)
{
    const struct hid_i2c_diag_bus *bus = &hid_refusal_bus[i];
    u8 *raw = hid_refusal_slots.record[i];

    if (bus->firmware && !raw[HID_RF_BUS_FIRMWARE - 1] && !raw[HID_RF_BUS_FIRMWARE]) {
        raw[HID_RF_BUS_FIRMWARE] = 1;
        strlcpy((char *)raw + HID_RF_BUS_PATH, bus->path, HID_RF_BUS_PATH_SIZE);
    }
}

static int hid_record_refusal(struct rdch_refusal *record, const struct hid_i2c_diag_bus *bus)
{
    u32 f = irq_save();
    int first;
    unsigned i;

    record->id.driver = RDCH_DRV_VXD;
    record->driver_ver = (rdch_u32)HID_VERSION << 16;
    record->uptime_ms = vmm_system_time();
    if (record->id.function == RDCH_FN_I2CHID) {
        unsigned present = hid_refusal_slots.present;
        unsigned mask;
        static struct rdch_refusal old;
        i = hid_i2c_refusal_slot(&record->id, bus);
        mask = 1U << i;
        if ((present & mask) &&
            rdch_refusal_read(&old, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
            rdch_same_identity(&old.id, &record->id) && hid_i2c_same_bus(&hid_refusal_bus[i], bus)) {
            /* Several owner scans can report the same unresolved inventory entry. */
            if (bus->unresolved && record->reason == RDCH_REASON_ACPI_OWNER_UNCERTAIN &&
                old.reason == record->reason && (hid_refusal_slots.current & mask)) {
                irq_restore(f);
                return 0;
            }
            hid_refusal_slots.present = mask;
            rdch_record_refusal(&hid_refusal_slots, record);
        } else {
            rdch_refusal_write(hid_refusal_slots.record[i], record);
            rdch_put32(hid_refusal_slots.record[i] + RDCH_RF_ATTEMPT, 1);
            hid_refusal_slots.dirty |= mask;
            hid_refusal_slots.current |= mask;
            if (present & mask) ++hid_refusal_slots.overwritten;
        }
        hid_refusal_slots.present = present | mask;
    } else {
        i = rdch_record_refusal(&hid_refusal_slots, record);
    }
    hid_refusal_bus[i] = *bus;
    hid_write_refusal_bus(i);
    hid_diag_retried = 0;
    first = hid_first_refusal_reason(&record->id, record->reason, bus);
    hid_schedule_diagnostics();
    irq_restore(f);
    return first;
}

int hid_diag_record(struct rdch_refusal *record)
{
    struct hid_i2c_diag_bus bus = {0};

    bus.unresolved = record->id.function == RDCH_FN_I2CHID && record->id.pci_loc == RDCH_UNKNOWN &&
                     hid_i2c_unresolved_reason(record->reason);
    return hid_record_refusal(record, &bus);
}

int hid_diag_i2c_refusal(struct rdch_refusal *record, u32 owner, u32 handle, const char *path)
{
    struct hid_i2c_diag_bus bus = hid_i2c_diag_bus(owner, handle, path);
    return hid_record_refusal(record, &bus);
}

static void hid_clear_refusal(const struct rdch_identity *id, unsigned mask)
{
    unsigned present = hid_refusal_slots.present, count = hid_refusal_once.count;

    /* The public record has no bus handle. Restrict the generic clear to the selected slot. */
    hid_refusal_slots.present &= mask;
    hid_refusal_once.count = 0;
    if (rdch_record_started(&hid_refusal_slots, &hid_refusal_once, id,
                            (rdch_u32)HID_VERSION << 16, vmm_system_time()))
        hid_diag_retried = 0;
    hid_refusal_once.count = count;
    hid_refusal_slots.present = present;
    hid_schedule_diagnostics();
}

static void hid_clear_i2c_refusal(const struct rdch_identity *id, unsigned i)
{
    hid_clear_refusal(id, 1U << i);
    hid_write_refusal_bus(i);
}

static void hid_diag_started(struct rdch_identity *id)
{
    unsigned i = 0, mask = 0;
    u32 f = irq_save();

    id->driver = RDCH_DRV_VXD;
    while (i < hid_refusal_once.count) {
        if (!hid_once_bus[i].firmware && rdch_same_identity(&hid_refusal_once.entry[i].id, id))
            hid_forget_once(i);
        else
            ++i;
    }
    for (i = 0; i < RDCH_RF_SLOTS; ++i)
        if (!hid_refusal_bus[i].firmware) mask |= 1U << i;
    hid_clear_refusal(id, mask);
    irq_restore(f);
}


void hid_diag_setting_enabled(unsigned function)
{
    static struct rdch_refusal r;
    struct rdch_identity id = {0};
    unsigned i;
    u32 f = irq_save();

    id.driver = RDCH_DRV_VXD;
    id.function = function;
    id.pci_loc = id.bus_addr = RDCH_UNKNOWN;
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
            r.reason == RDCH_REASON_SETTING && rdch_same_identity(&r.id, &id)) {
            hid_diag_started(&id);
            break;
        }
    }
    irq_restore(f);
}

void hid_diag_serial(struct rdch_evidence *entry, int clear)
{
    struct rdch_identity id = {0};
    u32 f = irq_save();
    unsigned i;

    for (i = 0; i < hid_evidence.count; ++i)
        if (rdch_get32(hid_evidence.entry[i] + RDCH_EV_FUNCTION) == RDCH_FN_SERIAL_TOUCH)
            break;
    if (i < RDCH_EV_MAX) {
        entry->index = i;
        rdch_evidence_write(hid_evidence.entry[i], entry);
        if (i == hid_evidence.count) ++hid_evidence.count;
    }
    if (clear) {
        id.function = RDCH_FN_SERIAL_TOUCH;
        id.pci_loc = id.bus_addr = RDCH_UNKNOWN;
        hid_diag_started(&id);
    }
    irq_restore(f);
}

void hid_diag_smb_controller_started(u32 bdf)
{
    struct rdch_identity id = {0};
    id.function = RDCH_FN_SMBUS;
    id.pci_loc = bdf;
    id.bus_addr = RDCH_UNKNOWN;
    hid_diag_started(&id);
}

#define HID_CAPTURE_QUERIES 2048U
#define HID_CAPTURE_REPORTS 16U
#define HID_CAPTURE_REPORT_SIZE 96U

struct hid_capture {
    u32 flags, regs[3], report_generation;
    unsigned used;
    u8 queries[HID_CAPTURE_QUERIES];
    u8 report_count, report_next;
    u8 report_len[HID_CAPTURE_REPORTS];
    u8 reports[HID_CAPTURE_REPORTS][HID_CAPTURE_REPORT_SIZE];
};

struct hid_probe {
    struct rdch_evidence entry;
    struct hid_capture setup;
    int index;
};

static struct hid_probe hid_probes[2];
static struct hid_capture hid_snapshots[RDCH_EV_MAX];
static u32 hid_capture_generation;
#include "vxdsnap.inc"
static char hid_ps2_pnp_id[RDCH_PNP_SIZE];
static u32 hid_aux_saved_state, hid_aux_saved_reason, hid_aux_saved_route;

static struct hid_probe *hid_bus(unsigned function)
{
    return &hid_probes[function == HID_SMB_DIAG];
}

struct rdch_evidence *hid_diag_probe(unsigned function)
{
    return &hid_bus(function)->entry;
}

void hid_diag_pnp_id(const char *id)
{
    unsigned n = 0;
    while (n < sizeof(hid_ps2_pnp_id) - 1 && id[n] && id[n] != '\\') {
        hid_ps2_pnp_id[n] = id[n];
        ++n;
    }
    hid_ps2_pnp_id[n] = 0;
    strlcpy(hid_bus(HID_PS2_DIAG)->entry.pnp_id, hid_ps2_pnp_id, sizeof(hid_ps2_pnp_id));
}

void hid_diag_begin(unsigned function, unsigned irq)
{
    struct hid_probe *probe = hid_bus(function);

    memset(&probe->entry, 0, sizeof(probe->entry));
    probe->index = -1;
    probe->setup.used = probe->setup.flags = 0;
    probe->setup.regs[0] = probe->setup.regs[1] = probe->setup.regs[2] = RDCH_UNKNOWN;
    probe->entry.function = function;
    probe->entry.route = function == HID_PS2_DIAG ? RDCH_ROUTE_PS2 : RDCH_ROUTE_SMBUS;
    probe->entry.pci_loc = probe->entry.bus_addr = probe->entry.acpi_sta = RDCH_UNKNOWN;
    probe->entry.companion_addr = probe->entry.companion_pci = RDCH_UNKNOWN;
    probe->entry.irq_line = irq;
    if (function == HID_PS2_DIAG)
        strlcpy(probe->entry.pnp_id, hid_ps2_pnp_id, sizeof(probe->entry.pnp_id));
}

void hid_diag_query(unsigned function, unsigned op, unsigned address,
                    const u8 *data, unsigned length)
{
    struct hid_capture *setup = &hid_bus(function)->setup;
    u8 *dst;

    if (length > 255 || length + 4 > sizeof(setup->queries) - setup->used) {
        setup->flags |= RDCH_SN_F_QUERY_DROPPED;
        return;
    }
    dst = setup->queries + setup->used;
    dst[0] = (u8)op;
    dst[1] = (u8)length;
    rdch_put16(dst + 2, (u16)address);
    memcpy(dst + 4, data, length);
    setup->used += 4 + length;
}

void hid_diag_controller(unsigned function, unsigned reg, u32 value)
{
    struct hid_probe *probe = hid_bus(function);

    /* A reply to 20h can be a scan byte. Keep the wire slot reserved. */
    if (function == HID_PS2_DIAG && reg == 0) return;
    probe->setup.regs[reg] = value;
    if (probe->index >= 0) hid_snapshots[probe->index].regs[reg] = value;
}

void hid_diag_report(unsigned function, const u8 *data, unsigned length)
{
    struct hid_capture *capture;
    struct hid_report_log *report;
    unsigned next;
    int index;
    u32 f;

    /* Even the length of a live I2C report can identify a key group. */
    if (function != HID_PS2_DIAG && function != HID_SMB_DIAG) return;
    f = irq_save();
    if (hid_log_head()->level != RDCH_LEVEL_DIAG) {
        irq_restore(f);
        return;
    }
    index = hid_bus(function)->index;
    if (index >= 0 && length <= HID_CAPTURE_REPORT_SIZE) {
        capture = &hid_snapshots[index];
        memcpy(capture->reports[capture->report_next], data, length);
        capture->report_len[capture->report_next] = (u8)length;
        capture->report_next = (capture->report_next + 1) % HID_CAPTURE_REPORTS;
        if (capture->report_count < HID_CAPTURE_REPORTS) ++capture->report_count;
        ++capture->report_generation;
    }

    /* Format the report in the diagnostics event instead of the input IRQ. */
    next = (hid_report_first + hid_report_count) % HID_REPORT_LOG_COUNT;
    report = &hid_report_log[next];
    report->function = function;
    report->length = length;
    memcpy(report->data, data, MIN(length, HID_REPORT_LOG_BYTES));
    if (hid_report_count < HID_REPORT_LOG_COUNT) ++hid_report_count;
    else hid_report_first = (hid_report_first + 1) % HID_REPORT_LOG_COUNT;
    hid_queue_diagnostics();
    irq_restore(f);
}

static void hid_entry_identity(struct rdch_identity *id, const struct rdch_evidence *entry)
{
    memset(id, 0, sizeof(*id));
    id->driver = RDCH_DRV_VXD;
    id->function = entry->function;
    id->pci_loc = entry->pci_loc;
    id->bus_addr = entry->bus_addr;
    strlcpy(id->pnp_hid, entry->pnp_id, sizeof(id->pnp_hid));
}

enum hid_ps2_clear {
    HID_PS2_CLEAR_START, HID_PS2_WAIT_AUX, HID_PS2_AUX_PROVEN
};

static int hid_diag_ps2_irq_refusal(const struct rdch_identity *id)
{
    unsigned i;

    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        const u8 *raw = hid_refusal_slots.record[i];
        static struct rdch_refusal record; /* The caller holds the evidence lock. */
        u32 reason = rdch_get32(raw + RDCH_RF_REASON);

        if ((hid_refusal_slots.present & (1U << i)) &&
            (reason == RDCH_REASON_PS2_NO_INTERRUPT || reason == RDCH_REASON_INTERRUPT_POLLED) &&
            rdch_refusal_read(&record, raw, RDCH_RF_SIZE) == RDCH_READ_OK &&
            rdch_same_identity(id, &record.id)) return 1;
    }
    return 0;
}

static void hid_diag_ps2_started(struct rdch_identity *id, enum hid_ps2_clear clear)
{
    /* An enabled port alone cannot clear an interrupt refusal or its once entry. */
    if (clear != HID_PS2_CLEAR_START &&
        hid_diag_ps2_irq_refusal(id) != (clear == HID_PS2_AUX_PROVEN)) return;
    hid_diag_started(id);
}

static void hid_diag_ps2_start_identities(const struct rdch_evidence *entry,
                                         enum hid_ps2_clear clear)
{
    static struct rdch_identity id; /* The caller holds the evidence lock. */

    hid_entry_identity(&id, entry);
    hid_diag_ps2_started(&id, clear);
    /* Earlier coexistence checks may have run before CM supplied the id. */
    if (id.pnp_hid[0]) {
        id.pnp_hid[0] = 0;
        hid_diag_ps2_started(&id, clear);
    }
    id.function = RDCH_FN_TOUCHPAD;
    if (entry->protocol >= RDCH_PROTOCOL_SYNAPTICS && entry->protocol <= RDCH_PROTOCOL_ELAN)
        hid_diag_ps2_started(&id, clear);
}

/* The caller holds the interrupt lock from setup through polling admission. */
void hid_diag_aux_polling(void)
{
    const struct rdch_evidence *entry = hid_diag_probe(HID_PS2_DIAG);
    hid_aux_saved_state = entry->state;
    hid_aux_saved_reason = entry->reason;
    hid_aux_saved_route = entry->route;
}

void hid_diag_aux_proven(void)
{
    struct hid_probe *probe = hid_bus(HID_PS2_DIAG);
    struct rdch_evidence *entry = &probe->entry;
    u32 f = irq_save();

    if (entry->reason == RDCH_REASON_INTERRUPT_POLLED) {
        entry->state = hid_aux_saved_state;
        entry->reason = hid_aux_saved_reason;
        entry->route = hid_aux_saved_route;
        if (probe->index >= 0)
            rdch_evidence_write(hid_evidence.entry[probe->index], entry);
    }
    hid_diag_ps2_start_identities(entry, HID_PS2_AUX_PROVEN);
    irq_restore(f);
}

void hid_diag_publish(unsigned function, unsigned state)
{
    struct hid_probe *probe = hid_bus(function);
    struct rdch_evidence *entry = &probe->entry;
    static struct rdch_identity id; /* The evidence lock covers publication. */
    struct hid_capture *capture;
    unsigned i;
    u32 f = irq_save();

    entry->state = state;
    if (state == RDCH_STATE_SERVED ||
        (function == HID_PS2_DIAG && state == RDCH_STATE_FALLBACK &&
         entry->reason >= RDCH_REASON_SMBUS_NO_HOST && entry->reason <= RDCH_REASON_NO_SENSOR)) {
        if (state == RDCH_STATE_SERVED) entry->reason = 0;
        if (function == HID_PS2_DIAG) {
            hid_diag_ps2_start_identities(entry, entry->route == RDCH_ROUTE_PS2_TO_SMBUS ?
                                          HID_PS2_CLEAR_START : HID_PS2_WAIT_AUX);
        } else {
            hid_entry_identity(&id, entry);
            hid_diag_started(&id);
            id.pci_loc = RDCH_UNKNOWN;
            hid_diag_started(&id);
            id.bus_addr = RDCH_UNKNOWN;
            hid_diag_started(&id);
        }
    }
    if (!entry->protocol) {
        irq_restore(f);
        return;
    }
    for (i = 0; i < hid_evidence.count; ++i) {
        const u8 *raw = hid_evidence.entry[i];
        if (rdch_get32(raw + RDCH_EV_FUNCTION) == function &&
            rdch_get32(raw + RDCH_EV_PCI_LOC) == entry->pci_loc &&
            rdch_get32(raw + RDCH_EV_BUS_ADDR) == entry->bus_addr)
            break;
    }
    if (i < RDCH_EV_MAX) {
        if (probe->index < 0 && i == hid_evidence.count) {
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "vxd: device %u, %s\n", i, entry->model));
        }
        entry->index = i;
        rdch_evidence_write(hid_evidence.entry[i], entry);
        if (i == hid_evidence.count) ++hid_evidence.count;
        capture = &hid_snapshots[i];
        if (probe->index < 0) capture->report_count = capture->report_next = 0;
        probe->index = (int)i;
        ++hid_capture_generation;
        capture->flags = probe->setup.flags;
        capture->used = probe->setup.used;
        memcpy(capture->queries, probe->setup.queries, capture->used);
        memcpy(capture->regs, probe->setup.regs, sizeof(capture->regs));
    }
    irq_restore(f);
}

static void hid_diag_i2c_path_started(const struct rdch_evidence *device,
                                      const struct hid_i2c_diag_bus *bus)
{
    /* The evidence lock covers the publication and its refusal cleanup. */
    static struct rdch_identity id;
    static struct rdch_refusal r;
    u32 keep_reason = device->state == RDCH_STATE_FALLBACK ? device->reason : 0;
    unsigned i;

    hid_entry_identity(&id, device);
    strlcpy(id.acpi_path, device->acpi_path, sizeof(id.acpi_path));
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
            r.step != RDCH_STEP_CLEARED &&
            hid_i2c_path_identity(&r.id, &hid_refusal_bus[i], &id, bus) &&
            (r.reason != keep_reason || !rdch_same_identity(&r.id, &id) ||
             !hid_i2c_same_bus(&hid_refusal_bus[i], bus)))
            hid_clear_i2c_refusal(&r.id, i);
    }
    /* A once entry can outlive its refusal slot. */
    i = 0;
    while (i < hid_refusal_once.count) {
        struct rdch_once_entry *entry = &hid_refusal_once.entry[i];
        if (hid_i2c_path_identity(&entry->id, &hid_once_bus[i], &id, bus) &&
            (entry->reason != keep_reason || !rdch_same_identity(&entry->id, &id) ||
             !hid_i2c_same_bus(&hid_once_bus[i], bus)))
            hid_forget_once(i);
        else
            ++i;
    }
}

static void hid_diag_log_i2c(unsigned i, const struct rdch_evidence *entry)
{
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "i2c: device %u, address %02lx\n", i, entry->bus_addr));
}

int hid_diag_i2c_publish_locked(struct rdch_evidence *entry, u32 controller, u32 handle,
                                const char *path, struct rdch_i2c_publication *publication)
{
    static struct hid_i2c_diag_bus bus;
    unsigned i, unresolved = RDCH_EV_MAX;
    u32 state;

    if (hid_snap_closed) return -1;
    bus = hid_i2c_diag_bus(controller, handle, path);
    publication->refused = hid_snap_clear_refused(entry, controller, path);

    for (i = 0; i < hid_evidence.count; i++) {
        const u8 *raw = hid_evidence.entry[i];
        const char *seg = (const char *)raw + RDCH_EV_ACPI_PATH;
        u32 owner = rdch_get32(raw + RDCH_EV_PCI_LOC);
        if (rdch_get32(raw + RDCH_EV_FUNCTION) != RDCH_FN_I2CHID) continue;
        if (entry->acpi_path[0] && !strncmp(seg, entry->acpi_path, RDCH_PATH_SIZE)) {
            if (hid_same_i2c_device(seg, owner, entry->acpi_path, entry->pci_loc) &&
                hid_i2c_same_bus(&hid_evidence_bus[i], &bus)) break;
            if (unresolved == RDCH_EV_MAX && hid_evidence_bus[i].unresolved && !bus.unresolved)
                unresolved = i;
        } else if (!entry->acpi_path[0] && !seg[0] && owner == entry->pci_loc &&
                   hid_i2c_same_bus(&hid_evidence_bus[i], &bus) &&
                   rdch_get32(raw + RDCH_EV_BUS_ADDR) == entry->bus_addr) {
            break;
        }
    }
    if (i == hid_evidence.count && unresolved != RDCH_EV_MAX) i = unresolved;
    if (entry->state == RDCH_STATE_SERVED ||
        (entry->acpi_path[0] && entry->state == RDCH_STATE_FALLBACK))
        hid_diag_i2c_path_started(entry, &bus);
    if (i == RDCH_EV_MAX) return -1;
    state = i < hid_evidence.count ? rdch_get32(hid_evidence.entry[i] + RDCH_EV_STATE) : 0;
    if (entry->state == RDCH_STATE_DECLINED &&
        (state == RDCH_STATE_SERVED || state == RDCH_STATE_FALLBACK))
        return (int)i;
    if (i == hid_evidence.count) {
        hid_evidence.count++;
        publication->log = 1;
    }
    hid_evidence_bus[i] = bus;
    entry->index = i;
    rdch_evidence_write(hid_evidence.entry[i], entry);
    if (publication->snapshot) {
        publication->old = hid_i2c_snapshots[i];
        hid_i2c_snapshots[i] = publication->snapshot;
        publication->snapshot = NULL;
    }
    return (int)i;
}

void hid_diag_i2c_finish(const struct rdch_evidence *entry,
                         const struct rdch_i2c_publication *publication)
{
    if (publication->log) hid_diag_log_i2c(entry->index, entry);
    hid_snap_release(publication->old);
    hid_snap_release(publication->refused);
    hid_snap_release(publication->snapshot);
}

int hid_diag_i2c_bus_device(struct rdch_evidence *entry, u32 controller, u32 handle,
                            const char *path)
{
    struct rdch_i2c_publication publication = {0};
    u32 f = irq_save();
    int index = hid_diag_i2c_publish_locked(entry, controller, handle, path, &publication);
    irq_restore(f);
    hid_diag_i2c_finish(entry, &publication);
    return index;
}

int hid_diag_i2c_device(struct rdch_evidence *entry)
{
    u32 owner = entry->pci_loc;
    if (owner == RDCH_UNKNOWN && hid_i2c_unresolved_reason(entry->reason))
        owner = I2C_OWN_UNKNOWN;
    return hid_diag_i2c_bus_device(entry, owner, 0, NULL);
}

void hid_diag_i2c_firmware_detached(void)
{
    unsigned i;
    u32 f = irq_save();

    /* A new handle can recover an old record by the firmware resource path. */
    for (i = 0; i < RDCH_RF_SLOTS; ++i) hid_refusal_bus[i].handle = 0;
    for (i = 0; i < hid_refusal_once.count; ++i) hid_once_bus[i].handle = 0;
    for (i = 0; i < hid_evidence.count; ++i) hid_evidence_bus[i].handle = 0;
    irq_restore(f);
}

static int hid_i2c_recovered_reason(u32 owner, unsigned reason, unsigned keep_reason)
{
    if (reason == keep_reason) return 0;
    if (owner == RDCH_UNKNOWN)
        return reason == RDCH_REASON_SETTING || reason == RDCH_REASON_OTHER_DRIVER ||
               reason == RDCH_REASON_PLATFORM_INPUT_ACTIVE ||
               reason == RDCH_REASON_PLATFORM_ABSENT || reason == RDCH_REASON_PLATFORM_TOO_OLD ||
               reason == RDCH_REASON_PCI_NOT_FOUND;
    return reason == RDCH_REASON_CONTROLLER_OPEN || reason == RDCH_REASON_ACPI_INCOMPLETE ||
           reason == RDCH_REASON_ACPI_LIST_FULL || reason == RDCH_REASON_ACPI_NOT_PRESENT ||
           reason == RDCH_REASON_NO_MEMORY;
}

void hid_diag_i2c_started(u32 owner, unsigned keep_reason)
{
    static struct rdch_identity id;
    static struct rdch_refusal r;
    unsigned i = 0;
    u32 f = irq_save();

    memset(&id, 0, sizeof(id));
    id.driver = RDCH_DRV_VXD;
    id.function = RDCH_FN_I2CHID;
    id.pci_loc = owner <= 0xFFFFUL ? owner : RDCH_UNKNOWN;
    id.bus_addr = RDCH_UNKNOWN;
    /* A firmware owner and the platform share an anonymous identity. */
    while (i < hid_refusal_once.count) {
        struct rdch_once_entry *entry = &hid_refusal_once.entry[i];
        if ((!hid_once_bus[i].firmware || owner == I2C_OWN_NONE) &&
            rdch_same_identity(&entry->id, &id) &&
            hid_i2c_recovered_reason(owner, entry->reason, keep_reason))
            hid_forget_once(i);
        else
            ++i;
    }
    for (i = 0; i < RDCH_RF_SLOTS; ++i) {
        if ((hid_refusal_slots.present & (1U << i)) &&
            rdch_refusal_read(&r, hid_refusal_slots.record[i], RDCH_RF_SIZE) == RDCH_READ_OK &&
            (!hid_refusal_bus[i].firmware || owner == I2C_OWN_NONE) &&
            rdch_same_identity(&r.id, &id) &&
            hid_i2c_recovered_reason(owner, r.reason, keep_reason)) {
            hid_clear_i2c_refusal(&id, i);
        }
    }
    irq_restore(f);
}

struct hid_i2c_snapshot *hid_diag_i2c_stopped(int index)
{
    u32 f = irq_save();
    struct hid_i2c_snapshot *snap = NULL;
    if (index >= 0 && (unsigned)index < hid_evidence.count) {
        rdch_put32(hid_evidence.entry[index] + RDCH_EV_STATE, RDCH_STATE_STOPPED);
        snap = hid_i2c_snapshots[index];
        hid_i2c_snapshots[index] = NULL;
    }
    irq_restore(f);
    return snap;
}

void hid_diag_aux_lost_edge(void)
{
    struct hid_probe *probe = hid_bus(HID_PS2_DIAG);

    ++probe->entry.aux_lost_edges;
    if (probe->index >= 0)
        rdch_put32(hid_evidence.entry[probe->index] + RDCH_EV_AUX_LOST_EDGES,
                   probe->entry.aux_lost_edges);
}

void hid_diag_stop(unsigned function)
{
    struct hid_probe *probe = hid_bus(function);
    u32 f = irq_save();

    if (probe->index >= 0 && probe->entry.state != RDCH_STATE_DECLINED) {
        probe->entry.state = RDCH_STATE_STOPPED;
        rdch_evidence_write(hid_evidence.entry[probe->index], &probe->entry);
    }
    irq_restore(f);
}

static void hid_refusal_value(struct rdch_refusal *record, u32 code, u32 value)
{
    record->values[record->value_count].code = code;
    record->values[record->value_count++].value = value;
}

int hid_diag_refuse(unsigned function, unsigned step, unsigned reason, u32 status,
                     u32 detail, u32 detail2, u32 flags, u32 waited, u32 wait_limit)
{
    static const char *const ps2[] = {
        "no device on the PS/2 mouse port", "the PS/2 device did not finish its reset",
        "pad protocol not entered", "pad left its protocol"
    };
    static const char *const smb[] = {
        "no SMBus host controller", "SMBus host in use by the firmware",
        "pad id not on the SMBus list", "pad model does not work on SMBus",
        "pad does not answer on SMBus", "PS/2 side of the pad not released",
        "pad in boot loader mode", "pad reports no sensor"
    };
    static const char *const sys[] = {
        "the driver below refused the start", "no resources", "interrupt not connected",
        "no memory", "the system's keyboard or mouse class did not connect"
    };
    static struct rdch_refusal record; /* The evidence lock covers recording and publication. */
    struct hid_probe *probe = hid_bus(function);
    const struct rdch_evidence *entry = &probe->entry;
    const char *text = "";
    int first;
    u32 f = irq_save();

    memset(&record, 0, sizeof(record));
    hid_entry_identity(&record.id, entry);
    record.id.function = function;
    /* The reset during a protocol probe can give way to a working mouse
       start. Preserve an earlier IRQ refusal until the IRQ itself delivers. */
    if (function == HID_PS2_DIAG && reason == RDCH_REASON_PS2_RESET &&
        (flags & RDCH_RF_F_RETRYING) && hid_diag_ps2_irq_refusal(&record.id)) {
        irq_restore(f);
        return 0;
    }
    record.step = step;
    record.reason = reason;
    record.status = status;
    record.detail = detail;
    record.detail2 = reason == RDCH_REASON_PS2_PROTOCOL && detail2 == RDCH_UNKNOWN ?
                     probe->setup.regs[2] : detail2;
    record.flags = flags;
    record.waited_ms = waited;
    record.wait_limit_ms = wait_limit;
    record.pci_id = entry->pci_id;
    record.pci_class = entry->pci_id ? 0x0c0500UL : 0;
    record.irq_line = entry->irq_line;
    record.acpi_sta = RDCH_UNKNOWN;
    record.ps2_id = function == HID_PS2_DIAG ? entry->fw1 : 0;
    if (entry->protocol)
        hid_refusal_value(&record, RDCH_VALUE_PROTOCOL, entry->protocol);
    if (function == HID_PS2_DIAG) {
        hid_refusal_value(&record, RDCH_VALUE_PS2,
                          !(hid_diag_opts2 & OPT2_NOPS2));
        hid_refusal_value(&record, RDCH_VALUE_PS2_TOUCHPAD,
                          !(hid_diag_opts2 & OPT2_NOTP));
        if (entry->protocol)
            hid_refusal_value(&record, RDCH_VALUE_PS2_IDENTIFY, entry->fw1);
        if (entry->protocol == RDCH_PROTOCOL_SYNAPTICS) {
            hid_refusal_value(&record, RDCH_VALUE_SYN_CAPS, entry->fw2);
            hid_refusal_value(&record, RDCH_VALUE_SYN_EXT_CAPS, entry->fw3);
        } else if (entry->protocol == RDCH_PROTOCOL_ELAN)
            hid_refusal_value(&record, RDCH_VALUE_ELAN_FIRMWARE, entry->fw1);
        else if (entry->protocol == RDCH_PROTOCOL_ALPS)
            hid_refusal_value(&record, RDCH_VALUE_ALPS_SIGNATURE, entry->fw1);
    } else {
        hid_refusal_value(&record, RDCH_VALUE_SMBUS, !(hid_diag_opts2 & OPT2_NOSMB));
        if (entry->pci_id) hid_refusal_value(&record, RDCH_VALUE_PCI_ID, entry->pci_id);
        if (probe->setup.regs[0] != RDCH_UNKNOWN)
            hid_refusal_value(&record, RDCH_VALUE_SMBUS_HOST_STATUS, probe->setup.regs[0]);
        if (probe->setup.regs[1] != RDCH_UNKNOWN)
            hid_refusal_value(&record, RDCH_VALUE_SMBUS_HOST_CONFIG, probe->setup.regs[1]);
        if (probe->setup.regs[2] != RDCH_UNKNOWN)
            hid_refusal_value(&record, RDCH_VALUE_SMBUS_HOST_NOTIFY, probe->setup.regs[2]);
    }
    if (reason == RDCH_REASON_PS2_NO_INTERRUPT) text = "no interrupt from the PS/2 mouse port";
    if (reason == RDCH_REASON_INTERRUPT_POLLED) text = "no interrupt: polled";
    if (reason >= 30 && reason <= 33) text = ps2[reason - 30];
    if (reason >= 40 && reason <= 47) text = smb[reason - 40];
    if (reason >= 60 && reason <= 64) text = sys[reason - 60];
    strlcpy(record.text, text, sizeof(record.text));
    first = hid_diag_record(&record);
    if (first && record.text[0] &&
        reason != RDCH_REASON_PS2_NO_INTERRUPT && reason != RDCH_REASON_INTERRUPT_POLLED)
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "vxd: %s\n", record.text));
    probe->entry.reason = reason;
    if (probe->index >= 0)
        hid_diag_publish(function, flags & RDCH_RF_F_FALLBACK ? RDCH_STATE_FALLBACK : RDCH_STATE_DECLINED);
    irq_restore(f);
    return first;
}

static void hid_discard_reports(void)
{
    unsigned i;
    hid_report_first = hid_report_count = 0;
    for (i = 0; i < hid_evidence.count; ++i) {
        hid_snapshots[i].report_count = hid_snapshots[i].report_next = 0;
        ++hid_snapshots[i].report_generation;
        if (hid_i2c_snapshots[i]) {
            hid_i2c_snapshots[i]->count = hid_i2c_snapshots[i]->next = 0;
            ++hid_i2c_snapshots[i]->generation;
        }
    }
}

void hid_diag_init(u32 opts2)
{
    hid_snap_closed = 0;
    hid_diag_opts2 = opts2;
    hid_discard_reports();
    if (!hid_diag_ready) {
        hid_diag_begin(HID_PS2_DIAG, RDCH_UNKNOWN);
        hid_diag_begin(HID_SMB_DIAG, RDCH_UNKNOWN);
    }
    if (!hid_refusal_slots.present) hid_read_diagnostics();
}

void hid_diag_set_ready(void)
{
    u32 f = irq_save();
    if (hid_diag_check_ready && hid_diag_retry_timer) {
        vmm_cancel_timeout(hid_diag_retry_timer);
        hid_diag_retry_timer = 0;
    }
    hid_diag_check_ready = 0;
    hid_diag_ready = 1;
    hid_schedule_diagnostics();
    irq_restore(f);
}

void hid_diag_dynamic_ready(u32 state)
{
    u32 f = irq_save();
    if (state == SYSSTATE_IF_CLEAR) {
        hid_diag_check_ready = 1;
        hid_queue_diagnostics();
    } else {
        hid_diag_check_ready = 0;
        if (state >= HID_DIAG_INIT_COMPLETE && state < SYSSTATE_KERNEL32TERMINATED)
            hid_diag_set_ready();
    }
    irq_restore(f);
}

/* The unload check calls this with interrupts disabled after reopening admission. */
void hid_diag_retry(void)
{
    hid_queue_diagnostics();
}

int hid_diag_pending(void)
{
    /* A queued readiness probe can be cancelled as part of unload. */
    return hid_snap_in_progress || hid_diag_event_running || hid_diag_appy || hid_diag_appy_running ||
           (!hid_diag_check_ready && (hid_diag_event || hid_diag_retry_timer));
}

/* The exit caller holds the admission lock until this flag is visible. */
void hid_diag_close_admission(void)
{
    hid_snap_closed = 1;
}

void hid_diag_quiesce(void)
{
    u32 f = irq_save();
    hid_diag_check_ready = hid_diag_ready = hid_diag_write_pending = hid_diag_retry_wait = 0;
    if (hid_diag_appy) {
        shell_cancel_appy_event(hid_diag_appy);
        hid_diag_appy = 0;
    }
    if (hid_diag_retry_timer) {
        vmm_cancel_timeout(hid_diag_retry_timer);
        hid_diag_retry_timer = 0;
    }
    hid_report_first = hid_report_count = 0;
    hid_log_serial_clear();
    if (hid_diag_event) {
        vmm_cancel_priority_event(hid_diag_event, vmm_sys_vm());
        hid_diag_event = 0;
    }
    irq_restore(f);
}

void hid_diag_shutdown(void)
{
    hid_diag_quiesce();
    hid_snap_shutdown();
}

/* Windows 98 DDK, VMM.H and VWIN32.H (DIOCParams). */
#define DIOC_OPEN           0UL
#define DIOC_CLOSEHANDLE    0xFFFFFFFFUL
#define ERROR_NOT_SUPPORTED 50
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_INVALID_PARAMETER 87
#define ERROR_BUSY 170

struct dioc_params {
    u32 client, vm, ddb, code;
    const void *in;
    u32 in_size;
    u32 *out;
    u32 out_size;
    u32 *returned;
};

#define ERROR_WRITE_FAULT       29
#define ERROR_NOT_ENOUGH_MEMORY  8
static char *hid_ring_snapshot;

static void hid_copy_ring(char *dst, rdch_u32 max, rdch_u32 *outlen)
{
    memcpy(dst, hid_ring_snapshot, max);
    *outlen = max;
}

#include "vxdsnap-answer.inc"

#ifdef WIN9X
#include "vxdstatus.inc"
#ifdef HID_LIVE
#include "rdchreload.h"
#include "vxdlive.h"
#include "vxdlive.inc"
#endif
#endif

#if defined(WIN9X) && defined(PKG_HID)
/* Capture releases held output, so it takes the pointer as the touch
 * control does. */
static u32 hid_cal_control(const struct dioc_params *p)
{
    u32 result, written = 0;

    if (!core_pointer_enter()) return ERROR_BUSY;
    result = vxdcal_ioctl(p->code, p->in, p->in_size, p->out, p->out_size, &written);
    core_pointer_leave();
    if (p->returned) *p->returned = written;
    return result;
}
#endif

static int is_touch_control(u32 code)
{
    return code == RDCHCTL_TOUCH_810 || code == RDCHCTL_TOUCH_811 ||
           code == RDCHCTL_TOUCH_812 || code == RDCHCTL_TOUCH_813;
}

static u32 hid_touch_control(u32 code, const void *in, u32 in_size, void *out,
                             u32 out_size, u32 *written, int defer_reload)
{
    u32 result;
    *written = 0;
    if (code == RDCHCTL_TOUCH_811 && !sertouch_valid_request(code, in, in_size))
        return ERROR_INVALID_PARAMETER;
    if (!core_pointer_enter()) return ERROR_BUSY;
    result = sertouch_control(code, in, in_size, out, out_size, written, defer_reload);
    core_pointer_leave();
    return result;
}

/* On short output, needed describes the retry and written counts bytes copied. */
static u32 hid_diag_control(u32 code, const void *in, u32 in_size,
                             u8 *out, u32 out_size, u32 *written, u32 *needed)
{
    struct rdch_log_info info;
    u32 f, word = 0, limit, minimum, ring_size = 0;
    u32 result = 0;
    u8 *answer = NULL;

    *written = *needed = 0;
    if (!out) out_size = 0;
    if (code == RDCHCTL_SET_LEVEL || code == RDCHCTL_GET_SNAPSHOT) {
        if (!in || in_size < sizeof(word)) {
            *needed = sizeof(word);
            return ERROR_INSUFFICIENT_BUFFER;
        }
        word = rdch_get32(in);
        if (code == RDCHCTL_SET_LEVEL) {
            if (word > RDCH_LEVEL_MAX) return ERROR_INVALID_PARAMETER;
            return hid_save_level(word) ? 0 : ERROR_WRITE_FAULT;
        }
    }

    switch (code) {
    case RDCHCTL_GET_LOG:
        ring_size = RDCH_VXD_RING_SIZE;
        minimum = RDCH_LG_SIZE;
        limit = RDCH_LG_SIZE + RDCH_HEAD_SIZE + RDCH_VXD_RING_SIZE;
        break;
    case RDCHCTL_GET_DIAGNOSTICS:
        ring_size = RDCH_VXD_RING_SIZE;
        minimum = RDCH_LG_SIZE;
        limit = RDCH_LG_SIZE + RDCH_RF_SLOTS * RDCH_RF_SIZE;
        break;
    case RDCHCTL_LIST_DEVICES:
        minimum = RDCH_EV_SIZE;
        limit = sizeof(hid_evidence.entry);
        break;
    case RDCHCTL_GET_SNAPSHOT:
        return hid_snapshot_control(word, out, out_size, written, needed);
    default:
        return ERROR_NOT_SUPPORTED;
    }
    if (out_size > limit) out_size = limit;
    if (out_size >= minimum) {
        /* _HeapAllocate uses HEAPLOCKEDHIGH (Windows 98 DDK VMM.H). */
        answer = vmm_heap_alloc(out_size + ring_size);
        if (!answer) return ERROR_NOT_ENOUGH_MEMORY;
    }

    f = irq_save();
    switch (code) {
    case RDCHCTL_GET_DIAGNOSTICS:
    case RDCHCTL_GET_LOG:
        info.driver = RDCH_DRV_VXD;
        info.driver_ver = (rdch_u32)HID_VERSION << 16;
        info.uptime_ms = vmm_system_time();
        info.flags = hid_log_serial_enabled() ? RDCH_LG_F_DEBUG_COPY : 0;
        info.ring_size = RDCH_VXD_RING_SIZE;
        info.ring_bytes = 0;
        info.ring_total = RDCH_UNKNOWN;
        if (answer) hid_log_copy((char *)answer + out_size, ring_size, &info.ring_bytes);
        if (code == RDCHCTL_GET_LOG && answer) {
            hid_ring_snapshot = (char *)answer + out_size;
            *written = rdch_log_answer(answer, out_size, hid_log_head(), &info, hid_copy_ring);
            hid_ring_snapshot = NULL;
        } else if (answer) {
            info.flags |= RDCH_LG_F_ORIGIN;
            *written = rdch_diagnostics_answer(answer, out_size, hid_log_head(), &info,
                                               &hid_refusal_slots);
        }
        *needed = *written ? rdch_get32(answer + RDCH_LG_BYTES) : RDCH_LG_SIZE;
        break;
    case RDCHCTL_LIST_DEVICES:
        *needed = hid_evidence.count * RDCH_EV_SIZE;
        if (*needed && answer && out_size >= *needed) {
            memcpy(answer, hid_evidence.entry, *needed);
            *written = *needed;
        }
        break;
    }
    irq_restore(f);
    if (*written) memcpy(out, answer, *written);
    if (answer) vmm_heap_free(answer);
    if (!result && *needed && !*written) return ERROR_INSUFFICIENT_BUFFER;
    return result;
}

void hid_diag_api(u32 vm, struct crs *c, int v86)
{
    static const u32 codes[] = {
        RDCHCTL_GET_DIAGNOSTICS, RDCHCTL_GET_LOG, RDCHCTL_LIST_DEVICES,
        RDCHCTL_SET_LEVEL, RDCHCTL_GET_SNAPSHOT
    };
    static const u32 touch_codes[] = { RDCHCTL_TOUCH_810, RDCHCTL_TOUCH_811, RDCHCTL_TOUCH_812 };
    u32 fn = c->eax & 0xffff;
    u32 code = fn < RDCHAPI_TOUCH_35 ? codes[fn - RDCHAPI_GET_DIAGNOSTICS] :
                                      touch_codes[fn - RDCHAPI_TOUCH_35];
    u32 length = c->esi & 0xffff, offset = c->edx & 0xffff;
    u32 linear = 0, written, needed, result;
    struct crs mapped;

    if (length) {
        if (v86) {
            if (offset + length > 0x10000UL ||
                ((c->ecx & 0xffff) << 4) + offset + length > (code == RDCHCTL_GET_SNAPSHOT ? 0xa0000UL : 0x100000UL)) {
                c->eax = RDCH_UNKNOWN;
                c->eflags |= 1;
                return;
            }
            linear = *(u32 *)(vm + 4) + ((c->ecx & 0xffff) << 4) + offset;
        } else {
            mapped = *c;
            mapped.ds = (u16)c->ecx;
            mapped.edx = offset;
            linear = hid_map_pm(vm, &mapped, length);
        }
        if (!linear || linear > RDCH_UNKNOWN - length ||
            (!v86 && linear + length >= 0xc0000000UL)) {
            c->eax = RDCH_UNKNOWN;
            c->eflags |= 1;
            return;
        }
    }

    if (is_touch_control(code)) {
        result = hid_touch_control(code, (const void *)linear, length, (void *)linear, length,
                                   &written, 1);
        needed = written;
    } else {
        result = hid_diag_control(code, (const void *)linear, length, (u8 *)linear, length,
                                  &written, &needed);
    }
    c->eflags = (c->eflags & ~1UL) | (result != 0);
    c->eax = result == ERROR_INSUFFICIENT_BUFFER ? needed : result ? RDCH_UNKNOWN : written;
}

static int hid_dio_range(const void *buffer, u32 size)
{
    u32 address = (u32)buffer;

    return address < 0xc0000000UL && size < 0xc0000000UL - address;
}

u32 hid_device_io(const void *params)
{
    const struct dioc_params *p = params;
    u32 result, written, needed, driver, f, code;

    if (!p) return ERROR_INVALID_PARAMETER;
    if (p->code == DIOC_OPEN || p->code == DIOC_CLOSEHANDLE) return 0;
    if (!hid_dio_range(p->in, p->in_size) || !hid_dio_range(p->out, p->out_size) ||
        !hid_dio_range(p->returned, sizeof(*p->returned))) return ERROR_INVALID_PARAMETER;
    code = p->code;
    if (code == RDCHCTL_GET_SNAPSHOT) {
        f = irq_save();
        if (hid_snap_closed) {
            irq_restore(f);
            return ERROR_INVALID_PARAMETER;
        }
        /* Keep admission held through the DIOC count store. */
        ++hid_snap_in_progress;
        irq_restore(f);
    }
    if (p->returned) *p->returned = 0;
    if (is_touch_control(code)) {
        result = hid_touch_control(code, p->in, p->in_size, p->out, p->out_size, &written, 0);
        if (p->returned) *p->returned = written;
        return result;
    }
#if defined(WIN9X) && defined(PKG_HID)
    if (vxdcal_is_code(code)) {
        if (!(hid_version_caps(&driver, 1) & RDCHCAP_CALIB)) return ERROR_NOT_SUPPORTED;
        return hid_cal_control(p);
    }
#endif
#ifdef WIN9X
    if (code == RDCHCTL_STATUS) {
        if (p->in_size) return ERROR_INVALID_PARAMETER;
        if (!(hid_version_caps(&driver, 1) & RDCHCAP_STATUS)) return ERROR_NOT_SUPPORTED;
        return hid_status_answer((u8 *)p->out, p->out_size, p->returned);
    }
#ifdef HID_LIVE
    if (code == RDCHCTL_LIVE) {
        if (p->in_size) return ERROR_INVALID_PARAMETER;
        if (!(hid_version_caps(&driver, 1) & RDCHCAP_LIVE)) return ERROR_NOT_SUPPORTED;
        return hid_live_answer((u8 *)p->out, p->out_size, p->returned);
    }
    if (code == RDCHCTL_RELOAD) {
        if (p->in_size) return ERROR_INVALID_PARAMETER;
        if (!(hid_version_caps(&driver, 1) & RDCHCAP_RELOAD)) return ERROR_NOT_SUPPORTED;
        return hid_reload_answer((u8 *)p->out, p->out_size, p->returned);
    }
#endif
#endif
    if (code != RDCHCTL_GET_VERSION) {
        result = hid_diag_control(code, p->in, p->in_size, (u8 *)p->out,
                                  p->out_size, &written, &needed);
        if (p->returned) *p->returned = result == ERROR_INSUFFICIENT_BUFFER &&
                                         code == RDCHCTL_LIST_DEVICES ? needed : written;
        if (code == RDCHCTL_GET_SNAPSHOT) {
            f = irq_save();
            --hid_snap_in_progress;
            irq_restore(f);
        }
        return result;
    }
    if (!p->out || p->out_size < 2 * sizeof(u32)) return ERROR_INSUFFICIENT_BUFFER;
    p->out[0] = HID_VERSION;
    p->out[1] = hid_version_caps(&driver, 1);
    written = 2 * sizeof(u32);
    if (p->out_size >= 3 * sizeof(u32)) {
        p->out[2] = driver;
        written = 3 * sizeof(u32);
    }
    if (p->returned) *p->returned = written;
    return 0;
}
