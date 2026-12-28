/* I2C lifecycle tests through real CONFIGMG handling, core and bus interface.
   This copy of the platform's tvxdi2c.inc builds this repository's i2c.c (with the touch
   host additions), the report engines and corent.c. Controller I/O and firmware discovery
   are stubbed, and the touch host is a counting stub whose state records misuse.
   Differences from the platform's file: the include paths, the touch stubs, the touch
   device model in i2c_xfer and test_i2c_touch_lifecycle at the end. */
struct i2cbus { u32 bdf; };
static struct i2cbus test_bus = { 0xA8 };
static int missing_i2c_bus, fail_i2c_setup, i2c_revoked, i2c_write_attempts, firmware_scans;
static int i2c_hardware_transfers, i2c_allocations, model_i2c_device;
static void (*during_i2c_transfer)(int wn, int rn);
static void (*during_input_read)(void);
static void (*during_mode_write)(void);
static int touch_inject_mouse;
static int touch_init_result = 3;         /* what TouchHostInit returns: 3 (mode report), NOMODE, 0 or -1 */
static int touch_device, touch_mode_writes, touch_poll_reads, touch_refused_reads, touch_refused_writes;
static int touch_power_writes, touch_sleep_writes, touch_busy_reads, touch_bad_descriptor, touch_desc_reads;
static int touch_bad_mode, touch_reset_sent, touch_reset_done, touch_ready, touch_busy_mode, touch_busy_hits;

static unsigned fail_i2c_alloc_size;
static int touch_only;

void *kmalloc(u32 n)
{
    void *p;
    if (fail_i2c_alloc_size && n == fail_i2c_alloc_size) return NULL;
    p = calloc(1, n);
    if (p) i2c_allocations++;
    return p;
}
void kfree(void *p)
{
    if (p) i2c_allocations--;
    free(p);
}
void mdelay(u32 ms) { mock_systime += ms; }
void log_init(void) {}
void pool_init(u32 lin, u32 phys, u32 n) { (void)lin; (void)phys; (void)n; }
u32 pool_free_bytes(void) { return 0; }
void log_copy(char *buf, u32 max, u32 *len) { (void)buf; (void)max; *len = 0; }
u32 dbg_level;
#define DBG(...) do { if (dbg_level) kprintf(__VA_ARGS__); } while (0)

int pci_scan(struct pcidev *out, int max)
{
    if (!max || pci_fill(out, 0, 0x15, 0)) return 0;
    return 1;
}
void pci_relocate_all(int all) { (void)all; }
int acpi_hid_i2c(struct acpi_hidi2c *out, int max) { (void)out; (void)max; return 0; }
int acpi_hid_i2c_discover(struct acpi_hidi2c *out, int max, u32 (*rates)[4])
{
    (void)rates;
    return acpi_hid_i2c(out, max);
}
int i2c_cached_fallback(u32 owner, u32 key, unsigned *ack)
{
    if ((!model_i2c_device && !touch_device) || owner != test_bus.bdf || key != owner || !pci_live[0])
        return 0;
    *ack = 1;  /* The first fallback address is the fixture's device at 15h. */
    return 1;
}
void i2c_bus_mode(u32 owner)
{
    if (owner == I2C_OWN_NONE) firmware_scans++;
}
void i2c_resolve(const char *path, u32 *owner) { (void)path; *owner = I2C_OWN_UNKNOWN; }
u32 i2c_bus_owner(struct i2cbus *b) { return b->bdf; }
u32 i2c_bus_id(struct i2cbus *b) { return b->bdf; }
struct i2cbus *i2c_bus_get(const char *path) { (void)path; return NULL; }

struct i2cbus *i2c_bus_pci(struct pcidev *d)
{
    if (PCI_BDF(d) != test_bus.bdf || missing_i2c_bus) return NULL;
    pci_starts[0]++;
    pci_live[0] = 1;
    i2c_revoked = 0;
    return &test_bus;
}

void i2c_bus_off_one(u32 bdf, int hw)
{
    if (bdf != test_bus.bdf || !pci_live[0]) return;
    mock_stop_owner(bdf, hw);
}
void i2c_bus_off(int hw) { i2c_bus_off_one(test_bus.bdf, hw); }

void i2c_bus_revoke(u32 owner)
{
    check(mock_irq_mask, "I2C revoke: interrupts are masked");
    if (owner == I2C_OWN_ALL || owner == test_bus.bdf) i2c_revoked = 1;
}

struct i2cbus *i2c_bus_live(u32 owner, u32 key)
{
    return pci_live[0] && owner == test_bus.bdf && key == owner ? &test_bus : NULL;
}

int i2c_bus_next(int *slot, u32 *owner, u32 *key)
{
    if ((*slot)++ || !pci_live[0]) return 0;
    *owner = *key = test_bus.bdf;
    return 1;
}

int i2c_bus_lookup(const char *path, u32 bdf, u32 *owner, u32 *key)
{
    *owner = *key = bdf;
    return !path && i2c_bus_live(bdf, bdf) != NULL;
}

int i2c_xfer(struct i2cbus *b, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    static const u8 mouse_descriptor[] = {
        5, 1, 9, 2, 0xA1, 1, 9, 1, 0xA1, 0,
        5, 1, 9, 0x30, 9, 0x31, 0x15, 0x81, 0x25, 0x7F,
        0x75, 8, 0x95, 2, 0x81, 6, 0xC0, 0xC0
    };
    if (touch_device && rn == 1 && !wn)
        return addr == 0x15 ? 0 : -1;        /* The controller's legacy ACK probe. */
    if (touch_device && addr == 0x15) {
        if (i2c_revoked) {                    /* the controller refuses a revoked grant */
            if (wn) touch_refused_writes++;
            else touch_refused_reads++;
            return -1;
        }
        check(b == &test_bus && pci_live[0], "touch lifecycle: raw transfer has a live controller");
        i2c_hardware_transfers++;
        if (wn == 2 && w[0] == 1 && rn == 30) {   /* HID descriptor register 0001h */
            static const u16 descriptor[15] = {
                30, 0x100, sizeof(mouse_descriptor), 2, 3, 40, 0, 0, 4, 5, 0x06CB, 0x1234, 0x0234
            };
            memcpy(r, descriptor, sizeof(descriptor));
            touch_desc_reads++;
            if (touch_bad_descriptor) r[0] = 0;
            touch_ready = 0;                      /* a fresh start: the device needs its RESET */
            return 0;
        }
        if (wn) i2c_write_attempts++;
        if (wn == 2 && w[0] == 2 && rn == sizeof(mouse_descriptor)) {
            memcpy(r, mouse_descriptor, sizeof(mouse_descriptor));
            if (touch_only) {
                r[1] = 0x0D; /* Digitizer usage page. */
                r[3] = 0x04; /* Touch screen application collection. */
            }
            return 0;
        }
        if (wn >= 4 && w[0] == 4 && w[1] == 0) {  /* command register 0004h */
            int op = w[3] & 15;
            static const u8 reset[] = { 4, 0, 0, 1 };
            static const u8 mode[] = { 4, 0, 0x30, 3, 5, 0, 5, 0, 0x22, 0, 2 };
            if (op == 1) {
                if (wn == (int)sizeof(reset) && !memcmp(w, reset, sizeof(reset))) touch_reset_sent = 1;
                else { touch_bad_mode++; return -1; }
            } else if (op == 3) {                  /* SET_REPORT: feature, id 0, payload 22h 00h 02h */
                if (wn != (int)sizeof(mode) || memcmp(w, mode, sizeof(mode))) { touch_bad_mode++; return -1; }
                if (touch_busy_mode) { touch_busy_hits++; return I2C_XFER_BUSY; }
                if (during_mode_write) {
                    void (*callback)(void) = during_mode_write;
                    during_mode_write = NULL;
                    callback();
                }
                touch_mode_writes++;
            } else if (op == 8) {
                touch_power_writes++;
                if ((w[2] & 15) == 1) touch_sleep_writes++;
            } else {                  /* power on or sleep are the only other commands */
                touch_bad_mode++;
                return -1;
            }
            return 0;
        }
        if (wn) {                                 /* no other write is part of the start */
            touch_bad_mode++;
            return -1;
        }
        if (rn == 40) {                           /* input register */
            touch_poll_reads++;
            if (touch_busy_reads) {
                touch_busy_reads--;
                return I2C_XFER_BUSY;
            }
            if (during_input_read) {
                void (*callback)(void) = during_input_read;
                during_input_read = NULL;
                callback();
            }
            memset(r, 0, rn);
            if (touch_inject_mouse) {             /* a report of the mouse collection: the mode was lost */
                touch_inject_mouse = 0;
                r[0] = 5; r[1] = 0; r[2] = 1;
                return i2c_revoked ? -1 : 0;
            }
            if (touch_reset_sent) {               /* only a valid RESET is answered, by a zero length report */
                touch_reset_sent = 0;
                touch_ready = 1;
                touch_reset_done++;
                return i2c_revoked ? -1 : 0;
            }
            if (touch_ready && !i2c_revoked) {    /* idle: no report (length FFFFh) */
                memset(r, 0xFF, rn);
                return 0;
            }
            return -1;
        }
    }
    if (i2c_revoked) return -1;
    check(b == &test_bus && pci_live[0], "I2C interface: raw transfer has a live controller");
    i2c_hardware_transfers++;
    if (during_i2c_transfer) {
        void (*callback)(int, int) = during_i2c_transfer;
        during_i2c_transfer = NULL;
        callback(wn, rn);
        if (i2c_revoked) return -1;
    }
    if ((model_i2c_device || fail_i2c_setup) && addr == 0x15 && wn == 2 && w[0] == 1 && rn == 30) {
        static const u16 descriptor[15] = { 30, 0x100, sizeof(mouse_descriptor), 2, 3, 40, 0, 0, 4, 5 };
        memcpy(r, descriptor, sizeof(descriptor));
        return 0;
    }
    if (wn) i2c_write_attempts++;
    if (model_i2c_device && addr == 0x15) {
        if (wn == 2 && w[0] == 2 && rn == sizeof(mouse_descriptor)) {
            memcpy(r, mouse_descriptor, sizeof(mouse_descriptor));
            return 0;
        }
        if (wn == 4 && !rn) return 0;
        if (!wn && rn == 40) {
            memset(r, 0, rn);
            return 0;
        }
    }
    if (wn || rn != 1) return -1;
    *r = 0;
    return 0;
}

int gpio_get(const char *path, u16 pin) { (void)path; (void)pin; return -1; }
int gpio_set(const char *path, u16 pin, int val) { (void)path; (void)pin; (void)val; return -1; }
void ps2tp_tick(void) {}
void smbtp_poll(void) {}
void smbtp_poll_event(void) {}

#define DBG2(...) do {} while (0)
#include "ptp.c"
#undef DBG2
#include "hidmouse.c"
#include "i2c.c"
#define close_target platform_close_target
#include "i2cif.c"
#undef close_target
#include "ti2cdw_stub.h"

#ifdef WIN9X
/* The touch host: a stub that counts and flags use after Reset or a double Reset. */
static void (*during_touch_read)(void);
struct touch_stub { int live; };
static int touch_reports, touch_inits, touch_resets, touch_ticks, touch_misuse;
int TouchHostReportId(const void *state, int screen)
{
    (void)state;
    return screen ? 2 : 5;
}
unsigned TouchHostSize(void) { return sizeof(struct touch_stub); }
int TouchHostEnabled(TOUCHHOST_READER reader, void *ctx)
{
    int found;
    reader(ctx, "TouchEnable", 1, &found);       /* the registry read of touch_start */
    return 1;
}
void TouchHostLoadConfig(struct tw_config *cfg, TOUCHHOST_READER reader, void *ctx)
{ (void)cfg; (void)reader; (void)ctx; }
int TouchHostInit(void *state, const unsigned char *rd, int rdlen, const struct tw_config *cfg,
                  TOUCHHOST_SINK sink, void *ctx, unsigned char *modeRep, int modeMax, unsigned char *modeId)
{
    (void)rd; (void)rdlen; (void)cfg; (void)sink; (void)ctx; (void)modeMax;
    touch_inits++;
    if (touch_init_result <= 0) return touch_init_result;     /* unclaimed or failed: not live */
    ((struct touch_stub *)state)->live = 1;
    if (touch_init_result == TOUCHHOST_NOMODE) return TOUCHHOST_NOMODE;
    modeRep[0] = 0x22; modeRep[1] = 0; modeRep[2] = 2;
    *modeId = 0;
    return touch_init_result;
}
int TouchHostReport(void *state, const unsigned char *rep, int len, tw_u32 now_ms)
{ (void)rep; (void)len; (void)now_ms; ++touch_reports; if (!((struct touch_stub *)state)->live) touch_misuse++; return 1; }
void TouchHostTick(void *state, tw_u32 now_ms)
{ (void)now_ms; touch_ticks++; if (!((struct touch_stub *)state)->live) touch_misuse++; }
unsigned TouchHostScreenContacts(const void *state) { (void)state; return 1; }
unsigned TouchHostActivity(const void *state) { (void)state; return 0; }
int TouchHostHasPen(const void *state) { (void)state; return 1; }
void TouchHostReset(void *state)
{
    if (!((struct touch_stub *)state)->live) touch_misuse++;
    ((struct touch_stub *)state)->live = 0;
    touch_resets++;
}
int tw_stricmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y || !x) return (unsigned char)x - (unsigned char)y;
    }
}
#endif

#define core_init real_core_init
#define core_poll real_core_poll
#define core_pnp_start real_core_pnp_start
#define core_pnp_stop real_core_pnp_stop
#define core_pnp_suspend real_core_pnp_suspend
#define core_shutdown real_core_shutdown
#define core_suspend real_core_suspend
#define core_resume real_core_resume
#define core_irq real_core_irq
#define core_api real_core_api
#include "corent.c"
#undef core_init
#undef core_poll
#undef core_pnp_start
#undef core_pnp_stop
#undef core_pnp_suspend
#undef core_shutdown
#undef core_suspend
#undef core_resume
#undef core_irq
#undef core_api

#ifdef WIN9X
static void test_static_firmware_i2c(void)
{
    int scans = firmware_scans;
    init_static_test(0x40A);
    real_i2c = 1;
    vxd_control(0x01, VMH, 0, 0, 0);
    fire_batch();
    check(firmware_scans == scans && !poll_timer && !vxd_core_up(),
          "static firmware I2C: bootstrap runs no firmware scan or poll");
    mock_init_state = SYSSTATE_KERNEL32INITED;
    fire_batch();
    check(firmware_scans == scans + 1 && !pnp_nnodes && !mcb_sel && vxd_core_up() &&
          mock_last_timeout_ms == 16,
          "static firmware I2C: Appy reaches the firmware scan without a devnode or a mouse client");
    vxd_control(0x06, VMH, 0, 0, 0);
    real_i2c = static_boot = 0;
    mock_system_root = NULL;
}

static const struct i2c_bus_if *life_if;
static struct pnode *life_node;
static int life_attaches, life_detaches, life_detach_hw, life_suspends, life_resumes;
static u32 stop_notification;

static void life_attach(u32 bdf) { if (bdf == test_bus.bdf) life_attaches++; }
static void life_resume(u32 bdf) { if (bdf == test_bus.bdf) life_resumes++; }
static void life_suspend(u32 bdf)
{
    if (bdf != test_bus.bdf) return;
    life_suspends++;
    check(pci_live[0] && (!life_node || (!life_node->apm_parked && life_node->started)),
          "I2C interface: suspend callback precedes parking and hardware retirement");
}
static void life_detach(u32 bdf, int hw)
{
    if (bdf != test_bus.bdf) return;
    life_detaches++;
    life_detach_hw = hw;
}

static const struct i2c_client life_client = {
    life_attach, life_detach, life_suspend, life_resume, NULL
};
static const struct i2c_client fixed_life_client = { NULL, NULL, NULL, NULL, NULL };

static void stop_inside_i2c(int wn, int rn)
{
    u32 dn = life_node->dn;
    int starts_before = pci_starts[0];
    (void)wn; (void)rn;
    check(vxd_cmconfig(stop_notification, 0, dn, 0, 0) == CR_SUCCESS &&
          !life_node->started && !life_node->window && pci_live[0] &&
          i2cif_stop_pending(test_bus.bdf) && i2cif_stop_pending(I2C_OWN_ALL),
          "I2C interface: stop notification retires the devnode and defers teardown");
    if (stop_notification == CONFIG_REMOVE) {
        check(!life_node->dn && !pnp_node_by_dn(dn), "I2C interface: deferred REMOVE forgets the devnode");
        return;
    }
    check(i2c_start_owner(NULL, 0, test_bus.bdf) == -1,
          "I2C interface: the real owner start rejects a pending stop");
    check(vxd_cmconfig(CONFIG_START, 0, dn, 0, 0) == CR_SUCCESS &&
          life_node->retry_pci && restart_pci, "I2C interface: CONFIG_START arms a retry");
    batch_run();
    check(pci_starts[0] == starts_before && life_node->started != 2,
          "I2C interface: no handover while stop is pending");
    mock_pci_bar[0] = mock_pci_window[0] += 0x2000;
}

static void resume_inside_i2c(int wn, int rn)
{
    int before = pci_starts[0], resumed = life_resumes;
    (void)wn; (void)rn;
    core_suspend();
    check(i2cif_stop_pending(I2C_OWN_ALL), "I2C interface: legacy suspend waits for admitted transfer");
    core_resume();
    check(legacy_i2c_retry && pci_starts[0] == before && life_resumes == resumed,
          "I2C interface: core_resume defers legacy start until suspend drains");
}

static void suspend_then_stop_inside_i2c(int wn, int rn)
{
    (void)wn; (void)rn;
    core_suspend();
    check(i2cif_stop_pending(I2C_OWN_ALL) && pci_live[0],
          "I2C interface: SUSPEND(ALL) defers with a live mapping");
    check(vxd_cmconfig(CONFIG_STOP, 0, life_node->dn, 0, 0) == CR_SUCCESS &&
          !life_node->started && !life_node->window && pci_live[0],
          "I2C interface: STOP retires the grant behind the deferred suspend");
    mock_pci_bar[0] = mock_pci_window[0] += 0x2000;
}

static void test_i2c_interface(void)
{
    struct core_params params;
    struct wincb control, *saved_cb = cb;
    u8 byte;
    i2c_handle token;
    int hw_before, sw_before, writes_before, i;
    static const u32 notifications[] = { CONFIG_STOP, CONFIG_PREREMOVE, CONFIG_PREREMOVE2 };

    memset(&params, 0, sizeof(params));
    memset(&control, 0, sizeof(control));
    params.cb_lin = (u32)&control;
    params.flags = CPF_PNP;
    pnp_init();
    real_i2c = mock_i2c = pnp_active = core_up = started = poll_timer = 1;
    pci_live[0] = 0;
    poll_suspended = poll_transition = poll_deferred = 0;
    mock_version = 0x0400;
    mock_pci_bar[0] = mock_pci_window[0] = 0xF1201000UL;
    life_node = pnp_node_alloc();
    life_node->dn = 0x7580;
    life_node->kind = PK_PCI;
    life_node->bdf = test_bus.bdf;
    strcpy(life_node->id, "PCI\\VEN_8086&DEV_1234");
    core_init(&params);
    life_if = i2cif_get();
    check(!life_if->addref(I2C_IF_IMAGE, &life_client) && !life_if->register_client(&life_client),
          "I2C interface: register the detachable client");
    vxd_cmconfig(CONFIG_START, 0, life_node->dn, 0, 0);
    fire_batch();
    check(life_node->started == 2 && life_attaches == 1, "I2C interface: CONFIG_START attaches");

    check(!life_if->addref(I2C_IF_IMAGE, &fixed_life_client) &&
          !life_if->register_client(&fixed_life_client) &&
          !life_if->addref(test_bus.bdf, &fixed_life_client), "I2C interface: register a fixed client");
    check(vxd_cmconfig(CONFIG_TEST, 0, life_node->dn, 0, 0) == CR_FAILURE &&
          vxd_cmconfig(CONFIG_TEST, 1, life_node->dn, 0, 0) == CR_FAILURE &&
          life_node->started == 2 && !life_detaches, "I2C interface: CONFIG_TEST vetoes without retiring");
    life_if->release(I2C_IF_IMAGE, &fixed_life_client);
    check(vxd_cmconfig(CONFIG_TEST, 0, life_node->dn, 0, 0) == CR_SUCCESS,
          "I2C interface: CONFIG_TEST allows stop when the reference is released");

    for (i = 0; i < (int)ARRAY_SIZE(notifications); i++) {
        stop_notification = notifications[i];
        token = life_if->open_bus(NULL, test_bus.bdf);
        hw_before = pci_hw_stops[0];
        sw_before = pci_sw_stops[0];
        during_i2c_transfer = stop_inside_i2c;
        check(token && life_if->xfer(token, 0x15, NULL, 0, &byte, 1) == -1 &&
              i2cif_stop_pending(test_bus.bdf) && pci_live[0],
              "I2C interface: interrupted transfer aborts before teardown");
        core_poll();
        check(!i2cif_stop_pending(test_bus.bdf) && !pci_live[0] &&
              pci_hw_stops[0] == hw_before && pci_sw_stops[0] == sw_before + 1,
              "I2C interface: deferred stop finishes without writing the old BAR");
        batch_run();
        check(life_node->started == 2 && life_attaches == i + 2 &&
              life_if->xfer(token, 0x15, NULL, 0, &byte, 1) == I2C_IF_NOT_READY,
              "I2C interface: retry attaches at the new grant and leaves the old handle closed");
    }

    /* Exercise the owner-present gate when CONFIGMG has no started flag. */
    life_node->started = 0;
    stop_notification = CONFIG_REMOVE;
    during_i2c_transfer = stop_inside_i2c;
    token = life_if->open_bus(NULL, test_bus.bdf);
    check(token && life_if->xfer(token, 0x15, NULL, 0, &byte, 1) == -1,
          "I2C interface: REMOVE revokes a still-present owner");
    core_poll();
    check(!i2cif_owner_present(test_bus.bdf) && !pci_live[0] && !life_detach_hw,
          "I2C interface: deferred REMOVE completes in software");

    life_node->dn = 0x7581;
    vxd_cmconfig(CONFIG_START, 0, life_node->dn, 0, 0);
    fire_batch();
    vxd_cmconfig(CONFIG_APM, DDK95_SUSPEND_OK, life_node->dn, 0, 0);
    check(life_node->apm_parked && i2cif_owner_is_suspended(test_bus.bdf) && life_suspends == 1,
          "I2C interface: APM parks the suspended owner");
    core_resume();
    vxd_cmconfig(CONFIG_APM, DDK95_RESUME_SUSPEND, life_node->dn, 0, 0);
    fire_batch();
    check(life_node->started == 2 && life_resumes == 1 && life_attaches == 5,
          "I2C interface: APM resume preserves the client attachment");

    vxd_cmconfig(CONFIG_APM, DDK95_SUSPEND_OK, life_node->dn, 0, 0);
    fail_i2c_setup = 1;
    hw_before = pci_hw_stops[0];
    vxd_cmconfig(CONFIG_APM, DDK95_RESUME_SUSPEND, life_node->dn, 0, 0);
    fire_batch();
    check(!i2cif_owner_present(test_bus.bdf) && life_detaches == 5 && !life_detach_hw &&
          !pci_live[0] && pci_hw_stops[0] == hw_before + 1,
          "I2C interface: failed PCI restart detaches the client and disables the controller");
    fail_i2c_setup = 0;
    batch_run();
    vxd_cmconfig(CONFIG_APM, DDK95_SUSPEND_OK, life_node->dn, 0, 0);
    check(life_node->apm_parked && !life_node->started &&
          vxd_cmconfig(CONFIG_STOP, 0, life_node->dn, 0, 0) == CR_SUCCESS &&
          !i2cif_owner_present(test_bus.bdf) && life_detaches == 6 && !life_detach_hw,
          "I2C interface: STOP detaches an APM-parked controller in software");
    core_shutdown(0);
    pnp_init();

    life_node = NULL;
    params.flags = 0;
    missing_i2c_bus = 0;
    core_init(&params);
    token = life_if->open_bus(NULL, test_bus.bdf);
    during_i2c_transfer = resume_inside_i2c;
    check(token && life_if->xfer(token, 0x15, NULL, 0, &byte, 1) == -1 && i2cif_stop_pending(I2C_OWN_ALL),
          "I2C interface: legacy stop stays pending until the interrupted transfer aborts");
    core_poll();
    check(!legacy_i2c_retry && life_resumes == 2 && life_attaches == 7 &&
          !life_if->xfer(token, 0x15, NULL, 0, &byte, 1),
          "I2C interface: core_poll drains and resumes the same legacy attachment");
    core_suspend();
    missing_i2c_bus = 1;
    core_resume();
    check(!i2cif_owner_present(test_bus.bdf) && life_detaches == 7 && !life_detach_hw,
          "I2C interface: vanished legacy bus detaches on resume");
    core_shutdown(0);

    params.flags = CPF_PNP;
    missing_i2c_bus = 0;
    pnp_active = 1;
    life_node = pnp_node_alloc();
    life_node->dn = 0x7582;
    life_node->kind = PK_PCI;
    life_node->bdf = test_bus.bdf;
    strcpy(life_node->id, "PCI\\VEN_8086&DEV_1234");
    core_init(&params);
    vxd_cmconfig(CONFIG_START, 0, life_node->dn, 0, 0);
    fire_batch();
    check(life_node->started == 2 && pci_live[0],
          "I2C interface: suspend regression starts with a valid grant");
    life_node->started = 1;
    pnp_park_owners(1);
    check(!life_node->apm_parked && pci_live[0], "I2C interface: parking skips this owner");
    memset(&devs[0], 0, sizeof(devs[0]));
    devs[0].bus = &test_bus;
    devs[0].addr = 0x15;
    ndev = 1;
    hw_before = pci_hw_stops[0];
    sw_before = pci_sw_stops[0];
    writes_before = i2c_write_attempts;
    token = life_if->open_bus(NULL, test_bus.bdf);
    during_i2c_transfer = suspend_then_stop_inside_i2c;
    check(token && life_if->xfer(token, 0x15, NULL, 0, &byte, 1) == -1,
          "I2C interface: suspend and STOP abort the interrupted transfer");
    i2cif_pump();
    check(!i2cif_stop_pending(I2C_OWN_ALL) && !pci_live[0] && !ndev &&
          pci_hw_stops[0] == hw_before && pci_sw_stops[0] == sw_before + 1 &&
          i2c_write_attempts == writes_before,
          "I2C interface: deferred SUSPEND(ALL) and STOP never write through the old BAR");
    core_shutdown(0);
    pnp_init();
    life_node = NULL;
    life_if->release(I2C_IF_IMAGE, &life_client);
    real_i2c = mock_i2c = missing_i2c_bus = 0;
    cb = saved_cb;
}

static int hardware_at_notification;

static void retire_start_inside_i2c(int wn, int rn)
{
    u32 sub = stop_notification == CONFIG_APM ? DDK98_SET_D1 : 0;
    check(wn == 2 && rn == 30 && starting_pci == life_node && !i2c_revoked,
          "I2C start: notification interrupts the first HID descriptor read");
    check(vxd_cmconfig(stop_notification, sub, life_node->dn, 0, 0) == CR_SUCCESS &&
          i2c_revoked && !life_node->started && i2cif_stop_pending(test_bus.bdf),
          "I2C start: notification revokes the unpublished grant before returning");
    hardware_at_notification = i2c_hardware_transfers;
}

static struct pnode *start_test_node(u32 dn)
{
    struct pnode *p = pnp_node_alloc();
    p->dn = dn;
    p->kind = PK_PCI;
    p->bdf = test_bus.bdf;
    strcpy(p->id, "PCI\\VEN_8086&DEV_1234");
    return p;
}

static void stop_in_poll_with_lost_timer(int wn, int rn)
{
    check(!wn && rn == 40 && i2c_busy, "I2C poll: callback interrupts the input read");
    mock_timeout_fail = 1;
    vxd_timer(VMH, NULL);
    check(!poll_timer && (ev_pending & EV_POLL) && poll_deferred,
          "I2C poll: timer recovery is deferred while the current Appy poll owns the event bit");
    check(vxd_cmconfig(CONFIG_STOP, 0, life_node->dn, 0, 0) == CR_SUCCESS &&
          i2cif_stop_pending(test_bus.bdf) && pci_live[0] && i2c_revoked,
          "I2C poll: STOP revokes the grant and leaves the active buffer in place");
}

static void test_i2c_start_cancelled(void)
{
    struct core_params params;
    struct wincb control, *saved_cb = cb;
    static const u32 notifications[] = { CONFIG_STOP, CONFIG_REMOVE, CONFIG_APM };
    u32 dn = 0x7583;
    int i;

    memset(&params, 0, sizeof(params));
    memset(&control, 0, sizeof(control));
    params.cb_lin = (u32)&control;
    params.flags = CPF_PNP;
    pnp_init();
    real_i2c = mock_i2c = pnp_active = core_up = started = poll_timer = 1;
    mock_version = 0x040A;
    poll_suspended = poll_transition = poll_deferred = 0;
    mock_pci_bar[0] = mock_pci_window[0] = 0xF1201000UL;
    model_i2c_device = 1;
    core_init(&params);
    life_if = i2cif_get();
    check(!life_if->addref(I2C_IF_IMAGE, &life_client) && !life_if->register_client(&life_client),
          "I2C start: register a client before PCI handover");

    for (i = 0; i < (int)ARRAY_SIZE(notifications); i++) {
        int attached = life_attaches, allocated = i2c_allocations, hw_stops = pci_hw_stops[0];
        life_node = start_test_node(dn);
        stop_notification = notifications[i];
        during_i2c_transfer = retire_start_inside_i2c;
        check(vxd_cmconfig(CONFIG_START, 0, dn, 0, 0) == CR_SUCCESS,
              "I2C start: queue PCI handover");
        fire_batch();
        check(!during_i2c_transfer && i2c_hardware_transfers == hardware_at_notification &&
              pci_hw_stops[0] == hw_stops, "I2C start: retirement allows no further hardware access");
        check(!i2cif_owner_present(test_bus.bdf) && life_attaches == attached &&
              !ndev && !devs[0].buf && i2c_allocations == allocated,
              "I2C start: cancelled owner stays unpublished and has no device allocations");
        check(stop_notification == CONFIG_REMOVE ? !pnp_node_by_dn(dn) :
              life_node->apm_parked == (stop_notification == CONFIG_APM),
              "I2C start: CONFIGMG records the remove or park");
        check(!i2cif_stop_pending(test_bus.bdf) && !pci_live[0],
              "I2C start: retirement is complete when the batch returns");
        if (!life_node->dn) life_node = start_test_node(dn);
        check(vxd_cmconfig(CONFIG_START, 0, dn, 0, 0) == CR_SUCCESS,
              "I2C start: queue a fresh handover without polling");
        fire_batch();
        check(life_node->started == 2 && i2cif_owner_present(test_bus.bdf) &&
              life_attaches == attached + 1 && ndev == 1 && devs[0].mouse,
              "I2C start: fresh grant attaches and publishes the mouse");
        if (life_node->started != 2) {
            i2cif_pump();
            batch_run();
        }
        if (i == (int)ARRAY_SIZE(notifications) - 1) {
            during_i2c_transfer = stop_in_poll_with_lost_timer;
            mock_systime += 1000;
            ev_pending = EV_POLL;
            vxd_poll_appy(0);
            mock_timeout_fail = 0;
            check(!during_i2c_transfer && !poll_timer &&
                  !i2cif_stop_pending(test_bus.bdf) && !pci_live[0] &&
                  !ndev && i2c_allocations == allocated && pci_hw_stops[0] == hw_stops,
                  "I2C poll: Appy completes STOP before the next poll");
            check((ev_pending & EV_POLL) && poll_priority,
                  "I2C poll: Appy completion queues a poll to recover the lost timer");
            dispatch_events();
            check(poll_timer && !(ev_pending & EV_POLL),
                  "I2C poll: the deferred poll rearms the timer");
        }
        vxd_cmconfig(CONFIG_REMOVE, 0, dn, 0, 0);
        check(!ndev && i2c_allocations == allocated, "I2C start: removal frees the restarted mouse");
    }
    life_if->release(I2C_IF_IMAGE, &life_client);
    core_shutdown(0);
    pnp_init();
    life_node = NULL;
    real_i2c = mock_i2c = model_i2c_device = 0;
    cb = saved_cb;
}

static void try_plat_exit_inside_i2c(int wn, int rn)
{
    struct service_frame frames[2];
    (void)wn; (void)rn;
    check(call_plat_control(WINCORE_DDB[DDB_CONTROL], 0x1C, VMH, 0, 0, frames),
          "PLAT exit: vetoes a transfer in flight without an image reference");
    check(!pnp_shutting_down() && started && core_up && pci_live[0] &&
          !shutdown_notified && !i2cif_stop_pending(I2C_OWN_ALL),
          "PLAT exit: veto preserves PnP, the core and the I2C queue");
}

static void admit_late_transfer(void)
{
    /* Model a transfer preempted after admission and before completion. */
    find_owner(test_bus.bdf)->inflight++;
}

static void queue_late_shutdown(void)
{
    /* Model an already deferred shutdown at the reservation check. */
    struct event *e = &pending[head];
    memset(e, 0, sizeof(*e));
    e->kind = SHUTDOWN;
    e->owner = I2C_OWN_ALL;
    count = 1;
}

static void acquire_late_image_ref(void)
{
    check(!i2cif_get()->addref(I2C_IF_IMAGE, &life_client),
          "PLAT exit: a reference can still enter before reservation");
}

static i2c_handle exit_token;

static void try_admission_during_exit(void)
{
    const struct i2c_bus_if *bus = i2cif_get();
    u8 byte;
    check(!pnp_shutting_down() && pci_live[0],
          "PLAT exit: test admission before PnP teardown");
    check(bus->addref(I2C_IF_IMAGE, &life_client) == I2C_IF_NOT_READY &&
          bus->addref(test_bus.bdf, &life_client) == I2C_IF_NOT_READY &&
          bus->register_client(&life_client) == I2C_IF_NOT_READY &&
          !bus->open_bus(NULL, test_bus.bdf) &&
          bus->xfer(exit_token, 0x15, NULL, 0, &byte, 1) == I2C_IF_NOT_READY,
          "PLAT exit: reservation refuses new I2C admission");
}

static void test_plat_bus_exit(void)
{
    const struct i2c_bus_if *bus = i2cif_get();
    u32 control = WINCORE_DDB[DDB_CONTROL];
    struct service_frame frames[2];
    u32 init_count;
    i2c_handle token;
    u8 byte;
    int detached = life_detaches;

    /* No mouse registration, poll timer or pending events can veto this exit. */
    static_boot = mcb_sel = restore_event = poll_transition = poll_timer = 0;
    key_timer = ev_pending = m_pending = 0;
    started = core_up = 0;
    ps2_release();
    dyn_state = DYN_NEW;
    check(!call_plat_control(control, 0x1B, VMH, 0, 0, frames) && !pnp_shutting_down(),
          "PLAT exit: initialize the dynamic image");

    check(!bus->addref(I2C_IF_IMAGE, &life_client) &&
          call_plat_control(control, 0x1C, VMH, 0, 0, frames) && !pnp_shutting_down(),
          "PLAT exit: a held table alone vetoes dynamic unload");
    bus->release(I2C_IF_IMAGE, &life_client);
    pci_live[0] = started = core_up = 1;
    i2c_revoked = 0;
    i2cif_owner_started(test_bus.bdf);
    token = bus->open_bus(NULL, test_bus.bdf);
    during_i2c_transfer = try_plat_exit_inside_i2c;
    check(token && !bus->xfer(token, 0x15, NULL, 0, &byte, 1) && !during_i2c_transfer,
          "PLAT exit: the interrupted transfer completes");
    init_count = n_pnp_init;

    after_image_check = admit_late_transfer;
    check(call_plat_control(control, 0x1C, VMH, 0, 0, frames) &&
          !after_image_check && !exiting && find_owner(test_bus.bdf)->inflight == 1 &&
          !pnp_shutting_down() && started && core_up && pci_live[0] &&
          !shutdown_notified && !i2cif_stop_pending(I2C_OWN_ALL),
          "PLAT exit: reservation vetoes a late transfer before any teardown");
    find_owner(test_bus.bdf)->inflight--;

    after_image_check = queue_late_shutdown;
    check(call_plat_control(control, 0x1C, VMH, 0, 0, frames) &&
          !after_image_check && !exiting && count == 1 &&
          i2cif_stop_pending(I2C_OWN_ALL) && !shutdown_notified &&
          !pnp_shutting_down() && core_up && pci_live[0],
          "PLAT exit: reservation leaves a late queued shutdown untouched");
    count = 0;                        /* Remove the event injected by the test. */

    after_image_check = acquire_late_image_ref;
    check(call_plat_control(control, 0x1C, VMH, 0, 0, frames) &&
          !after_image_check && !exiting && i2cif_image_busy() &&
          !pnp_shutting_down() && core_up && pci_live[0],
          "PLAT exit: reservation preserves an image reference acquired after preflight");
    bus->release(I2C_IF_IMAGE, &life_client);

    check(!call_plat_control(control, 0x1B, VMH, 0, 0, frames) &&
          !pnp_shutting_down() && n_pnp_init == init_count &&
          bus->open_bus(NULL, test_bus.bdf) == token &&
          !bus->xfer(token, 0x15, NULL, 0, &byte, 1),
          "PLAT exit: after a late veto repeated init keeps working PnP and I2C");

    exit_token = token;
    after_exit_reservation = try_admission_during_exit;
    check(!call_plat_control(control, 0x1C, VMH, 0, 0, frames) &&
          !after_exit_reservation &&
          pnp_shutting_down() && !core_up && !i2cif_owner_present(test_bus.bdf) &&
          bus->addref(I2C_IF_IMAGE, &life_client) == I2C_IF_NOT_READY,
          "PLAT exit: dynamic unload succeeds once the transfer drains");
    pci_live[0] = 0;
    check(!call_plat_control(control, 0x1B, VMH, 0, 0, frames) &&
          !pnp_shutting_down() && n_pnp_init == init_count + 1,
          "PLAT exit: dynamic init after unload runs PnP initialization");

    i2cif_owner_started(test_bus.bdf);
    check(!bus->addref(I2C_IF_IMAGE, &life_client) && !bus->register_client(&life_client),
          "PLAT forced exit: register a client on a live owner");
    check(!call_plat_control(control, 0x06, VMH, 0, 0, frames) &&
          life_detaches == detached + 1 && !i2cif_owner_present(test_bus.bdf) &&
          !i2cif_image_busy() && bus->register_client(&life_client) == I2C_IF_NOT_READY,
          "PLAT forced exit: detaches owners and drops held client references");
}

/* ---- touch devices through the real owner lifecycle (this repository's additions) ---- */
static int poll_stop_pending, poll_stop_ndev, poll_stop_live;
static int reg_stop_seen_pending, reg_stop_calls;

static void stop_inside_poll(void)
{
    check(vxd_cmconfig(CONFIG_STOP, 0, life_node->dn, 0, 0) == CR_SUCCESS,
          "touch lifecycle: STOP arrives while the poll reads the device");
    i2cif_pump();                           /* a nested pump must not drop a device the poll holds */
    poll_stop_ndev = ndev;
    poll_stop_live = ndev && devs[0].touch && ((struct touch_stub *)devs[0].touch)->live;
    poll_stop_pending = i2cif_stop_pending(test_bus.bdf) && i2c_intree_held();
}

static void stop_inside_registry(void)
{
    reg_stop_calls++;
    check(vxd_cmconfig(CONFIG_STOP, 0, life_node->dn, 0, 0) == CR_SUCCESS,
          "touch lifecycle: STOP arrives during the touch registry read");
    i2cif_pump();
    reg_stop_seen_pending = i2c_intree_held() && start_cancelled && i2cif_stop_pending(test_bus.bdf);
}

static void suspend_inside_poll(void)
{
    vxd_cmconfig(CONFIG_APM, DDK95_SUSPEND_OK, life_node->dn, 0, 0);
    i2cif_pump();                           /* a nested pump must not drop a device the poll holds */
    poll_stop_ndev = ndev;
    poll_stop_live = ndev && devs[0].touch && ((struct touch_stub *)devs[0].touch)->live;
    poll_stop_pending = i2cif_stop_pending(test_bus.bdf) && i2c_intree_held();
}

static void suspend_inside_registry(void)
{
    reg_stop_calls++;
    vxd_cmconfig(CONFIG_APM, DDK95_SUSPEND_OK, life_node->dn, 0, 0);
    i2cif_pump();
    reg_stop_seen_pending = i2c_intree_held() && start_cancelled;
}

static void stop_owner_inside_registry(void)
{
    reg_stop_calls++;
    i2c_stop_owner(test_bus.bdf, 0);
    i2cif_pump();
    reg_stop_seen_pending = i2c_intree_held() && i2cif_stop_pending(test_bus.bdf);
}

static void touch_reset_counters(void)
{
    touch_inits = touch_resets = touch_ticks = touch_misuse = touch_mode_writes = 0;
    touch_bad_mode = touch_reset_done = touch_refused_reads = touch_refused_writes = touch_busy_hits = 0;
    touch_poll_reads = 0;
    touch_init_result = 3;
    touch_device = 1;
}

static void touch_init_core(u32 flags, u32 dn)
{
    static struct core_params params;
    static struct wincb control;
    memset(&params, 0, sizeof(params));
    memset(&control, 0, sizeof(control));
    params.cb_lin = (u32)&control;
    params.flags = flags;
    pnp_init();
    real_i2c = mock_i2c = core_up = started = poll_timer = 1;
    pnp_active = flags != 0;
    pci_live[0] = 0;
    i2c_revoked = 0;
    missing_i2c_bus = 0;
    poll_suspended = poll_transition = poll_deferred = 0;
    mock_version = 0x0400;
    mock_pci_bar[0] = mock_pci_window[0] = 0xF1201000UL;
    life_node = NULL;
    if (flags) {
        life_node = pnp_node_alloc();
        life_node->dn = dn;
        life_node->kind = PK_PCI;
        life_node->bdf = test_bus.bdf;
        strcpy(life_node->id, "PCI\\VEN_8086&DEV_1234");
    }
    cb = &control;
    core_init(&params);
}

static void touch_begin(u32 dn)
{
    touch_init_core(CPF_PNP, dn);
    vxd_cmconfig(CONFIG_START, 0, life_node->dn, 0, 0);
    fire_batch();
}

static void touch_end(void)
{
    core_shutdown(0);
    pnp_init();
    life_node = NULL;
    real_i2c = mock_i2c = touch_device = 0;
    during_input_read = during_mode_write = NULL;
    touch_inject_mouse = 0;
    mock_touch_open_hook = NULL;
}

static int touch_live(void)
{
    return ndev == 1 && devs[0].touch && ((struct touch_stub *)devs[0].touch)->live;
}

static void test_i2c_touch_lifecycle(void)
{
    struct wincb *saved_cb = cb;
    int writes;

    touch_reset_counters();
    touch_begin(0x7590);
    check(life_node->started == 2 && touch_live() && touch_inits == 1 && touch_mode_writes == 1 &&
          touch_reset_done == 1 && !touch_bad_mode,
          "touch lifecycle: the owner start resets the device and switches its mode with the exact packet");

    /* A stop that arrives while the in-tree poll reads the device is deferred until the poll returns. */
    devs[0].last = 0;
    during_input_read = stop_inside_poll;
    core_poll();
    check(poll_stop_ndev == 1 && poll_stop_live && poll_stop_pending,
          "touch lifecycle: the stop is deferred, and a nested pump keeps the device, while the poll holds it");
    check(!ndev && touch_resets == 1 && !touch_misuse && !pci_live[0] && !i2cif_stop_pending(test_bus.bdf),
          "touch lifecycle: the deferred stop drops the touch host once, after the poll");
    touch_end();

    /* A stop between polls drops the device at once. */
    touch_reset_counters();
    touch_begin(0x7593);
    check(life_node->started == 2 && touch_live(), "touch lifecycle: start before a stop between polls");
    check(vxd_cmconfig(CONFIG_STOP, 0, life_node->dn, 0, 0) == CR_SUCCESS, "touch lifecycle: STOP with a touch screen attached");
    i2cif_pump();
    check(!ndev && touch_resets == 1 && !touch_misuse && !pci_live[0] && !i2cif_stop_pending(test_bus.bdf),
          "touch lifecycle: a stop between polls drops the touch host once");
    touch_end();

    /* A stop during touch_start's registry read: the start is cancelled and nothing is left attached. */
    touch_reset_counters();
    reg_stop_calls = reg_stop_seen_pending = 0;
    mock_touch_open_hook = stop_inside_registry;
    touch_begin(0x7594);
    i2cif_pump();
    check(reg_stop_calls == 1 && reg_stop_seen_pending,
          "touch lifecycle: the registry read runs inside the hold, so the stop is deferred and cancels the start");
    check(!ndev && touch_inits == touch_resets && !touch_misuse && !touch_mode_writes && !touch_bad_mode && !touch_refused_writes &&
          !pci_live[0] && !i2cif_stop_pending(test_bus.bdf),
          "touch lifecycle: the cancelled start leaves no device, resets every host it created and writes no mode");
    touch_end();

    /* The same stop during the registry read for every answer of the touch engine. */
    {
        static const int results[] = { TOUCHHOST_NOMODE, 0, -1 };
        int n;
        for (n = 0; n < 3; n++) {
            touch_reset_counters();
            touch_init_result = results[n];
            reg_stop_calls = reg_stop_seen_pending = 0;
            mock_touch_open_hook = stop_inside_registry;
            touch_begin(0x7596);
            i2cif_pump();
            check(reg_stop_calls == 1 && reg_stop_seen_pending && !ndev && touch_misuse == 0 &&
                  touch_resets == (results[n] == TOUCHHOST_NOMODE ? touch_inits : 0) &&
                  !touch_mode_writes && !touch_refused_writes && !touch_bad_mode && !pci_live[0],
                  "touch lifecycle: a stop during the registry read cancels the start whatever the engine answers");
            touch_end();
        }
    }

    /* An APM suspend of the starting devnode during the registry read cancels the start. */
    touch_reset_counters();
    reg_stop_calls = reg_stop_seen_pending = 0;
    mock_touch_open_hook = suspend_inside_registry;
    touch_begin(0x7599);
    i2cif_pump();
    check(reg_stop_calls == 1 && reg_stop_seen_pending && !ndev && touch_inits == touch_resets &&
          !touch_mode_writes && !touch_refused_writes && !touch_bad_mode && !touch_misuse,
          "touch lifecycle: a suspend during the registry read cancels the start and resets the host");
    touch_end();

    /* A stop of the controller during the registry read of a legacy start. */
    touch_reset_counters();
    reg_stop_calls = reg_stop_seen_pending = 0;
    mock_touch_open_hook = stop_owner_inside_registry;
    touch_init_core(0, 0);
    i2cif_pump();
    check(reg_stop_calls == 1 && reg_stop_seen_pending && !ndev && touch_inits == touch_resets &&
          !touch_mode_writes && !touch_refused_writes && !touch_bad_mode && !touch_misuse,
          "touch lifecycle: a stop during the registry read of a legacy start attaches nothing");
    touch_end();

    /* A revoked bus with a touch device: no transfer, the drop issues none. */
    touch_reset_counters();
    touch_begin(0x7591);
    check(life_node->started == 2 && touch_live() && touch_inits == 1, "touch lifecycle: restart before the revoke case");
    {
        u32 f = irq_save();
        i2c_bus_revoke(test_bus.bdf);
        irq_restore(f);
    }
    writes = i2c_write_attempts;
    devs[0].last = 0;
    core_poll();
    devs[0].last = 0;
    core_poll();
    check(i2c_write_attempts == writes && touch_refused_reads >= 1 && !touch_refused_writes &&
          touch_live() && !touch_misuse,
          "touch lifecycle: the polls reach a revoked bus, are refused, write nothing and keep the device until the stop");
    check(vxd_cmconfig(CONFIG_STOP, 0, life_node->dn, 0, 0) == CR_SUCCESS, "touch lifecycle: STOP after the revoke");
    i2cif_pump();
    check(!ndev && touch_resets == 1 && i2c_write_attempts == writes && touch_refused_writes <= 1 &&
          !touch_misuse,
          "touch lifecycle: the stop of a revoked bus drops the touch host; at most the sleep command is attempted and refused");
    touch_end();

    /* APM suspend and resume with a touch device: the RESET and the mode are sent again. */
    touch_reset_counters();
    touch_begin(0x7592);
    check(life_node->started == 2 && touch_live() && touch_mode_writes == 1, "touch lifecycle: start before suspend");
    vxd_cmconfig(CONFIG_APM, DDK95_SUSPEND_OK, life_node->dn, 0, 0);
    i2cif_pump();
    check(life_node->apm_parked && !ndev && touch_resets == 1 && !touch_misuse,
          "touch lifecycle: suspend drops the touch host");
    core_resume();
    vxd_cmconfig(CONFIG_APM, DDK95_RESUME_SUSPEND, life_node->dn, 0, 0);
    fire_batch();
    check(life_node->started == 2 && touch_live() && touch_inits == 2 && touch_mode_writes == 2 &&
          touch_reset_done == 2 && !touch_bad_mode && !touch_misuse,
          "touch lifecycle: resume resets the device again, starts the touch screen and sends the mode");
    touch_end();

    /* An APM suspend that arrives while the poll reads the device is deferred until the poll returns. */
    touch_reset_counters();
    touch_begin(0x7597);
    check(life_node->started == 2 && touch_live() && touch_mode_writes == 1, "touch lifecycle: start before a mid-poll suspend");
    devs[0].last = 0;
    during_input_read = suspend_inside_poll;
    core_poll();
    check(poll_stop_ndev == 1 && poll_stop_live && poll_stop_pending,
          "touch lifecycle: the suspend is deferred, and a nested pump keeps the device, while the poll holds it");
    check(life_node->apm_parked && !ndev && touch_resets == 1 && !touch_misuse && !touch_refused_writes,
          "touch lifecycle: the deferred suspend drops the touch host when core_poll returns");
    core_resume();
    vxd_cmconfig(CONFIG_APM, DDK95_RESUME_SUSPEND, life_node->dn, 0, 0);
    fire_batch();
    check(life_node->started == 2 && touch_live() && touch_inits == 2 && touch_mode_writes == 2 &&
          touch_reset_done == 2 && !touch_bad_mode && !touch_misuse,
          "touch lifecycle: resume after the mid-poll suspend resets the device and sends the mode again");
    touch_end();

    /* A stop that arrives during the mode resend of a lost touch mode: no further write, the device
       is dropped after the poll. */
    touch_reset_counters();
    touch_begin(0x7598);
    check(life_node->started == 2 && touch_live() && touch_mode_writes == 1 && devs[0].mouse,
          "touch lifecycle: start before the mid-poll resend");
    devs[0].mouse->mouse.repid = 1;         /* the mouse collection reports with id 1 */
    touch_inject_mouse = 1;
    during_mode_write = stop_inside_poll;
    devs[0].last = 0;
    core_poll();
    check(poll_stop_ndev == 1 && poll_stop_live && poll_stop_pending,
          "touch lifecycle: the stop during the resend write is deferred while the poll holds the device");
    check(touch_mode_writes == 2 && !ndev && touch_resets == 1 && !touch_misuse && !touch_bad_mode &&
          touch_refused_writes == 0 && !pci_live[0],
          "touch lifecycle: the resend is the last write, and the device is dropped after the poll");
    touch_end();

    /* A busy bus on the mode write at start: the owner start is retried, nothing falls back to the mouse. */
    touch_reset_counters();
    touch_busy_mode = 1;
    touch_begin(0x7595);
    check(!ndev && touch_busy_hits == 1 && touch_inits == 1 && touch_resets == 1 && !touch_mode_writes &&
          life_node->started != 2 && !touch_misuse && !touch_bad_mode,
          "touch lifecycle: a busy exact mode write at owner start attaches nothing and resets the host");
    touch_busy_mode = 0;
    vxd_retry_poll();
    fire_batch();
    check(life_node->started == 2 && touch_live() && touch_mode_writes == 1 && touch_busy_hits == 1 &&
          !touch_bad_mode && !touch_misuse,
          "touch lifecycle: the retried owner start attaches the touch screen and sends the mode once");
    touch_end();

    /* The same in legacy mode: the mouse path stays, the touch host is dropped. */
    touch_reset_counters();
    touch_busy_mode = 1;
    touch_init_core(0, 0);
    check(ndev == 1 && !devs[0].touch && devs[0].mouse && touch_busy_hits == 1 && touch_inits == 1 &&
          touch_resets == 1 && !touch_misuse && !touch_mode_writes && !touch_bad_mode, "touch lifecycle: a busy mode write in legacy mode keeps the mouse path");
    touch_busy_mode = 0;
    touch_end();
    cb = saved_cb;
}

#endif
