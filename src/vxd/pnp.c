/* pnp.c - Windows 95/98/ME Plug and Play, the generic part: the VxD is the DevLoader of its PCI
   controllers (CONFIGMG hands them over with CONFIG_START/STOP), the enumerator of their child
   devnodes and the driver of those children (the package part in pnpin.c says which exist). */
#include "pnpint.h"
#include "hidtrace.h"
#include "vxddiag.h"
#ifdef PKG_HID
#define PNP_DIAG_ENABLED() rdch_log_allows(hid_log_head(), RDCH_LEVEL_DIAG)
#else
#define PNP_DIAG_ENABLED() (cb && (cb->opts & OPT_DEBUG))
#endif
#ifdef PKG_HID
#define i2c_busy 0
#else
#include "i2cbus.h"
#include "i2cif_private.h"
#endif

static int pnp_active;

struct pnode pnp_nodes[MAXNODE];
int pnp_nnodes;
static u32 batch_timer, batch_vm_event, ps2_appy_event;
#ifdef PKG_HID
static unsigned batch_running;
#endif
static int batch_is_appy, batch_core_start;
static int batch_init_tries;
/* Deferred boot: nothing of the start runs before KERNEL32 is up. The one
   time-out armed until then is only for a system that never says so. */
#define BOOT_HOLD_MS 60000UL
static int boot_held;
static u32 batch_queue_failures, batch_queue_since, batch_event_failed;
#define BATCH_QUEUE_RETRY_MS 120000UL
#define BATCH_BOOT 1
#define BATCH_PM   2
static struct pnode *starting_pci;
static int start_revoked;
static int options_read, restart_pci, smb_reprobe, smb_probe_window;
#define OWNER_POLL_INTERVAL 16
static volatile int owner_polls;
static int in_sync;
#ifdef PLAT_TEST_DEVNODE_PROBE
static int probe_synced;
void devnode_probe_tick(int *in_sync);
#endif
static int shutting_down;           /* Windows shuts down: no more child devnodes */

struct pnode *pnp_node_by_dn(u32 dn)
{
    int i;
    for (i = 0; i < pnp_nnodes; i++)
        if (pnp_nodes[i].dn == dn) return &pnp_nodes[i];
    return NULL;
}

struct pnode *pnp_node_by_bdf(u32 bdf)
{
    int i;
    for (i = 0; i < pnp_nnodes; i++)
        if (pnp_nodes[i].dn && pnp_nodes[i].kind == PK_PCI && pnp_nodes[i].bdf == bdf) return &pnp_nodes[i];
    return NULL;
}

struct pnode *pnp_node_alloc(void)
{
    int i;
    for (i = 0; i < pnp_nnodes; i++)
        if (!pnp_nodes[i].dn) {
            memset(&pnp_nodes[i], 0, sizeof(pnp_nodes[0]));
            return &pnp_nodes[i];
        }
    if (pnp_nnodes >= MAXNODE) return NULL;
    memset(&pnp_nodes[pnp_nnodes], 0, sizeof(pnp_nodes[0]));
    return &pnp_nodes[pnp_nnodes++];
}

u32 pnp_hexval(const char *s, int n)
{
    u32 v = 0;
    while (n--) {
        char c = *s++;
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (u32)(c - '0');
        else if (c >= 'A' && c <= 'F') v |= (u32)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f') v |= (u32)(c - 'a' + 10);
    }
    return v;
}

const char *pnp_findstr(const char *s, const char *key)
{
    int n = (int)strlen(key);
    for (; *s; s++)
        if (!strncmp(s, key, n)) return s + n;
    return NULL;
}

/* PCI\VEN_8086&DEV_7020&...\BUS_00&DEV_01&FUNC_02 -> bus << 8 | dev << 3 | fn */
static int parse_pci_id(const char *id, u32 *bdf)
{
    const char *b = pnp_findstr(id, "BUS_"), *d = pnp_findstr(id, "\\BUS_"), *f = pnp_findstr(id, "FUNC_");
    const char *dv;
    if (!b || !f || !d) return -1;
    dv = pnp_findstr(d, "&DEV_");
    if (!dv) return -1;
    *bdf = (pnp_hexval(b, 2) << 8) | (pnp_hexval(dv, 2) << 3) | pnp_hexval(f, 2);
    return 0;
}

/* ---- options: Enum\...\Options (REG_SZ) of the first controller's software key ---- */
static void read_options(u32 dn)
{
#ifdef PKG_HID
    (void)dn;
    vxd_standalone_cb(NULL);
#else
    char buf[128];
    u32 len = sizeof(buf) - 1;
    const char *o = "";
    if (options_read) return;
    options_read = 1;
    memset(buf, 0, sizeof(buf));
    /* empty: SYSTEM.INI [PLATDRV] Options= */
    if (cm_read_registry_value(dn, NULL, "Options", REG_SZ, buf, &len, CM_REGISTRY_SOFTWARE) == CR_SUCCESS && buf[0])
        o = buf;
    else
        o = NULL;
    if (vxd_standalone_cb(o) == 0) HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: options \"%s\"\n", o ? o : "(SYSTEM.INI)"));
#endif
}

/* ---- the controllers are started together a little after the last CONFIG_START ---- */
extern void __cdecl thk_pnpbatch(void);
extern void __cdecl thk_dispatch_batch(void);
extern void __cdecl thk_batch_appy(u32 ref);
extern void __cdecl thk_ps2_appy(u32 ref);

static void batch_queue_reset(void)
{
    batch_queue_failures = 0;
    batch_event_failed = 0;
}

static void batch_queue_failed(void)
{
    if (!batch_queue_failures) batch_queue_since = vmm_system_time();
    batch_queue_failures++;
}

static int batch_schedule_attempt(struct pnode *p, int event_failed)
{
    u32 f = irq_save();
    int queued;
    int quiet = vxd_static_start_pending();
    int expired;
#ifdef PKG_HID
    if (vxd_hid_unloading()) {
        irq_restore(f);
        return 0;
    }
#endif
    if (quiet && event_failed) {
        batch_event_failed = 1;
        batch_queue_failed();
    }
    /* Only the event allocation moves the batch forward. A timer that keeps
       succeeding while the event fails must not hold the window open. */
    expired = quiet && event_failed && batch_queue_failures &&
              vmm_system_time() - batch_queue_since >= BATCH_QUEUE_RETRY_MS;
    if (!batch_vm_event && !(batch_timer && quiet) && !expired &&
        (!quiet || !shutting_down)) {
        u32 h = vmm_set_timeout(!quiet ? 250 : boot_held ? BOOT_HOLD_MS : 1000, (void *)thk_pnpbatch, 0);
        if (h) {
            if (batch_timer) vmm_cancel_timeout(batch_timer);
            batch_timer = h;
            /* Only a window of timer failures ends with a timer success. */
            if (!batch_event_failed) batch_queue_reset();
        } else if (quiet && !event_failed) batch_queue_failed();
    }
    queued = batch_timer || batch_vm_event;
    if (queued && p) p->started = 1;
    irq_restore(f);
    return queued;
}

static int batch_schedule(struct pnode *p)
{
    return batch_schedule_attempt(p, 0);
}

void pnp_queue_boot_start(void)
{
    u32 f = irq_save();
    if (!shutting_down) {
        batch_core_start |= BATCH_BOOT;
        boot_held = 1;
        if (!batch_schedule(NULL)) restart_pci = 1;
    }
    irq_restore(f);
}

/* A NULL node denotes the protected-mode mouse registration. */
int pnp_queue_core_start(struct pnode *p)
{
    u32 f = irq_save();
    int queued = !shutting_down && batch_schedule(NULL);
    if (queued) {
        if (p) p->core_pending = 1;
        else batch_core_start |= BATCH_PM;
    }
    irq_restore(f);
    return queued;
}

static int pending_pci(const struct pnode *p)
{
    return p->dn && p->kind == PK_PCI && (p->started == 1 || p->retry_pci);
}

static int pending_start(const struct pnode *p)
{
#ifdef PKG_HID
    return pending_pci(p) || (p->dn && p->core_pending);
#else
    return pending_pci(p) || (p->dn && (p->core_pending ||
           (p->kind == PK_ACPI_I2C && p->started == 1)));
#endif
}

static int batch_pending(void)
{
    int i;
    if (batch_core_start) return 1;
    for (i = 0; i < pnp_nnodes; i++)
        if (pending_start(&pnp_nodes[i])) return 1;
    return 0;
}

/* Caller holds the IRQ mask so the timer cannot queue another event. */
static void batch_cancel(void)
{
    if (batch_timer) vmm_cancel_timeout(batch_timer);
    if (batch_vm_event) {
        if (batch_is_appy) shell_cancel_appy_event(batch_vm_event);
        else vmm_cancel_priority_event(batch_vm_event, vmm_sys_vm());
    }
    batch_timer = batch_vm_event = 0;
    batch_is_appy = batch_init_tries = 0;
    batch_queue_reset();
}

/* The shutdown paths hold the IRQ mask while withdrawing pending starts. */
static void batch_cancel_starts(void)
{
    int i;
    batch_cancel();
    batch_core_start = 0;
    boot_held = 0;
    for (i = 0; i < pnp_nnodes; i++) pnp_nodes[i].core_pending = 0;
}

void pnp_cancel_core_start(struct pnode *p)
{
    u32 f = irq_save();
    if (p) p->core_pending = 0;
    else batch_core_start &= ~BATCH_PM;
    if (!batch_pending()) batch_cancel();
    irq_restore(f);
}

static u32 node_status(struct pnode *p)
{
    u32 st = 0, pr = 0, r = cm_get_devnode_status(&st, &pr, p->dn, 0);
    if (r == CR_SUCCESS && st != p->laststatus) {
        if (PNP_DIAG_ENABLED())
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: devnode %08lx status %lx problem %lu\n", p->dn, st, pr));
        p->laststatus = st;
    }
    return r;
}

static void retire_pci(struct pnode *p)
{
    if (starting_pci == p) start_revoked = 1;
    if (pnp_node_by_bdf(p->bdf) == p) {
        /* Stop the pad, which closes its poll, before the grant goes. */
        smbtp_retire_owner(p->bdf);
        p->smb_port = 0;
    }
    p->started = p->retry_pci = 0;
    p->window = 0;
    p->apm_parked = 0;
}

static void stop_pci(struct pnode *p, int hw)
{
    int retry;
    p->retry_pci = 0;
    if (starting_pci == p) start_revoked = 1;
#ifdef PKG_HID
    (void)hw;
#else
    if (pnp_node_by_bdf(p->bdf) == p &&
        (starting_pci == p || p->started == 2 || p->apm_parked || i2cif_owner_present(p->bdf)))
        core_pnp_stop(p->bdf, hw);
#endif
    /* A detach callback can reenter CONFIG_START while the stop is queued. */
    retry = p->retry_pci;
    retire_pci(p);
    p->retry_pci = p->dn && retry;
}

static void suspend_pci(struct pnode *p)
{
#ifndef PKG_HID
    if (pnp_node_by_bdf(p->bdf) == p) {
        if (starting_pci == p) core_pnp_stop(p->bdf, 0);
        else if (p->started == 2) core_pnp_suspend(p->bdf);
    }
#endif
    retire_pci(p);
}

static void forget_node(struct pnode *p, int hw)
{
    if (p->kind == PK_PCI) {
        stop_pci(p, hw);
        p->retry_pci = 0;
    }
    if (p->kind == PK_INPUT && pkg_child_config(p, CONFIG_REMOVE) != CR_SUCCESS) return;
    p->dn = 0;
    p->usbid = 0;
}

static void pnp_retire_invalid(void)
{
    int i;
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        if (p->dn && node_status(p) == CR_INVALID_DEVNODE) {
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: devnode %08lx is gone\n", p->dn));
            forget_node(p, 0);
        }
    }
}

/* Compare the live function to the PCI enumerator's hardware ID. */
static int refresh_pci(const struct pnode *p, struct pcidev *d)
{
    if (pci_fill(d, (int)(p->bdf >> 8), (int)((p->bdf >> 3) & 31), (int)(p->bdf & 7))) return 0;
    return !strncmp(p->id, "PCI\\VEN_", 8) && !strncmp(p->id + 12, "&DEV_", 5) &&
           d->vendor == pnp_hexval(p->id + 8, 4) && d->device == pnp_hexval(p->id + 17, 4);
}

#ifndef PKG_HID
/* Check the exact BAR0 page the module would open against CM's allocation. */
static u32 allocated_i2c_window(const struct pnode *p, const struct pcidev *d)
{
    struct cmconfig cfg;
    u32 bar = d->bar[0], base = bar & ~15UL;
    int i;
    if (!base || (base & 0xFFF) || (bar & 3) || ((bar & 4) && d->bar[1])) return 0;
    memset(&cfg, 0, sizeof(cfg));
    if (cm_get_alloc_log_conf(&cfg, p->dn, 0) != CR_SUCCESS) return 0;
    for (i = 0; i < cfg.nmem && i < MAX_MEM_REGISTERS; i++)
        if (cfg.membase[i] == base && cfg.memlen[i] >= 0x1000) return base;
    return 0;
}

#endif
static int is_i801(const struct pcidev *d)
{
    return d->bus == 0 && d->dev == 31 && (d->fn == 3 || d->fn == 4) &&
           d->vendor == 0x8086 && d->cls == 0x0C && d->sub == 5;
}

#ifdef PKG_HID
int pnp_smbus_id(const char *id)
{
    struct pcidev dev;
    u32 bdf;

    return !strncmp(id, "PCI\\VEN_8086&DEV_", 17) && !parse_pci_id(id, &bdf) &&
           (bdf == 0xFB || bdf == 0xFC) &&
           !pci_fill(&dev, 0, 31, (int)(bdf & 7)) && is_i801(&dev) &&
           dev.device == pnp_hexval(id + 17, 4);
}

static void smb_controller_refused(const struct pcidev *dev, u32 status, u32 reason)
{
    struct rdch_refusal record = {0};

    record.id.function = RDCH_FN_SMBUS;
    record.id.pci_loc = PCI_BDF(dev);
    record.id.bus_addr = record.irq_line = record.acpi_sta = RDCH_UNKNOWN;
    record.pci_id = dev->vendor | ((u32)dev->device << 16);
    record.pci_class = ((u32)dev->cls << 16) | ((u32)dev->sub << 8) | dev->prog;
    record.step = reason == RDCH_REASON_SMBUS_NO_HOST ? RDCH_STEP_HANDOFF : RDCH_STEP_SYSTEM;
    record.reason = reason;
    record.status = status;
    record.value_count = 1;
    record.values[0].code = RDCH_VALUE_PCI_ID;
    record.values[0].value = record.pci_id;
    strlcpy(record.text, reason == RDCH_REASON_SMBUS_NO_HOST ? "no SMBus host controller" :
            reason == RDCH_REASON_NO_MEMORY ? "no memory" : "no resources", sizeof(record.text));
    if (hid_diag_record(&record))
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "smb: %s\n", record.text));
}
#endif

static u16 allocated_smb_port(u32 dn, const struct pcidev *d)
{
    struct cmconfig cfg = {0};
    u32 bar = pci_rd32(d->bus, d->dev, d->fn, 0x20);
    u16 port = (u16)(bar & 0xFFE0);
    int i;
    if (!(bar & 1) || (bar & 0xFFFF0000UL) || !port ||
        cm_get_alloc_log_conf(&cfg, dn, 0) != CR_SUCCESS) return 0;
    for (i = 0; i < cfg.nio && i < MAX_IO_PORTS; i++)
        if (cfg.iobase[i] == port && cfg.iolen[i] >= 32) return port;
    return 0;
}

/* PS/2 programs the pad with interrupts masked. Permit PCI writes only
   from the Appy poll that just validated the saved grant. */
int pnp_smbus_allowed(u32 bdf, u16 port)
{
    struct pnode *p = pnp_node_by_bdf(bdf);
#ifdef PKG_HID
    if (!hid_coexist_allowed(HID_SMBUS)) return 0;
#endif
    return smb_probe_window && !shutting_down && port && p && p->started == 2 && p->smb_port == port;
}

void pnp_smbus_mouse(void)
{
    struct pnode *a = pnp_node_by_bdf(0xFB), *b = pnp_node_by_bdf(0xFC);
    int reprobe = smb_reprobe, grant = (a && a->smb_port) || (b && b->smb_port);
    if ((a && a->i801 && a->apm_parked) || (b && b->i801 && b->apm_parked)) return;
    smb_reprobe = 0;
#ifdef PKG_HID
    if (!hid_coexist_allowed(HID_PS2)) return;
    if (!hid_coexist_allowed(HID_SMBUS)) reprobe = grant = 0;
#endif
    smb_probe_window = 1;
    ps2_recover_smbus(reprobe, grant);
    smb_probe_window = 0;
    vxd_mouse_update();
}

#ifndef PKG_HID
int i2c_pci_class(const struct pcidev *p);        /* dwi2c.c: class 0C80h, or Intel 1180h with a listed I2C id */

static int is_pci_i2c(const struct pcidev *d)
{
    return d->vendor == 0x8086 && i2c_pci_class(d);
}

/* An open PCI owner still refers to the mapping established at start. */
static int resume_window_valid(const struct pnode *p)
{
    struct pcidev d;
    return p->window && refresh_pci(p, &d) && is_pci_i2c(&d) &&
           allocated_i2c_window(p, &d) == p->window;
}

#endif
/* Check port owners each poll and mapped owners every 16 polls. CONFIG
   callbacks make the next poll validate all owners. If one arrives during
   validation, defer core polling until a full check can finish. */
int pnp_validate_owners(int force)
{
    u32 f = irq_save();
#ifdef PKG_HID
    int i, valid;
    (void)force;
    owner_polls = OWNER_POLL_INTERVAL;
#else
    int i, valid, mapped = force || owner_polls == 0;
    if (mapped) owner_polls = OWNER_POLL_INTERVAL;
#endif
    irq_restore(f);
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        u32 dn = p->dn, status, window = p->window;
        u16 port = p->smb_port;
#ifdef PKG_HID
        if (!dn || p->kind != PK_PCI || p->started != 2) continue;
#else
        if (!dn || p->kind != PK_PCI || p->started != 2 || (window && !mapped)) continue;
#endif
        status = node_status(p);
        if (p->dn != dn || p->started != 2 || p->window != window || p->smb_port != port) continue;
        if (status == CR_INVALID_DEVNODE || status == CR_NO_SUCH_DEVNODE) forget_node(p, 0);
        else if (status == CR_SUCCESS && !(p->laststatus & DN_STARTED)) {
            stop_pci(p, 0);           /* wait for the next CONFIG_START */
        } else {
            struct pcidev d;
            int valid = status == CR_SUCCESS &&
#ifndef PKG_HID
                        (!window || resume_window_valid(p)) &&
#endif
                        (!port || (refresh_pci(p, &d) && is_i801(&d) && allocated_smb_port(dn, &d) == port));
            if (!valid && p->dn == dn && p->started == 2 && p->window == window && p->smb_port == port) {
                stop_pci(p, 0);
                p->started = 1;       /* still enabled, but needs a fresh handover */
                restart_pci = 1;
            }
        }
    }
    f = irq_save();
    valid = owner_polls != 0;
    if (valid) owner_polls--;   /* reaching zero here schedules the next check */
    irq_restore(f);
    return valid;
}

/* Critical exit and startup failures may not query CONFIGMG. */
void pnp_park_owners(int suspend)
{
    int i;
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        if (p->dn && p->kind == PK_PCI && p->started == 2) {
            if (suspend) suspend_pci(p);
            else stop_pci(p, 0);
            p->started = 1;
            restart_pci = 1;
        }
    }
}

static int batch_run(void)
{
    int i, n = 0, pending = 0;
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        struct pcidev d;
        int r = -1;
        u32 dn = p->dn, status, window = 0;
        u16 port = 0;
        int i801 = 0;
        if (!pending_pci(p)) continue;
#ifdef PKG_HID
        if (!hid_coexist_allowed(HID_SMBUS)) {
            p->started = p->retry_pci = 0;
            p->smb_port = 0;
            cm_set_private_problem(dn, 0, 0);
            continue;
        }
#endif
        if (n == 32) return 0;
        status = node_status(p);
        if (p->dn != dn || !pending_pci(p)) continue;
        if (status == CR_INVALID_DEVNODE || status == CR_NO_SUCH_DEVNODE) {
            forget_node(p, 0);
            continue;
        }
#ifdef PKG_HID
        if (pnp_node_by_bdf(p->bdf) != p || status != CR_SUCCESS) {
#else
        if (pnp_node_by_bdf(p->bdf) != p || status != CR_SUCCESS || i2cif_stop_pending(p->bdf)) {
#endif
            pending = 1;
            continue;
        }
        n++;
        if (refresh_pci(p, &d)) {
#ifndef PKG_HID
            int i2c = is_pci_i2c(&d);
#endif
            if (p->state) {
                p->state = 0;
                pnp_set_desc(dn, pkg_desc(p->bdf));
                if (p->dn != dn || !pending_pci(p)) continue;
            }
            i801 = is_i801(&d);
#ifndef PKG_HID
            if (i2c) window = allocated_i2c_window(p, &d);
#endif
            if (i801 && (p->laststatus & DN_STARTED)) port = allocated_smb_port(dn, &d);
            if (p->dn != dn || !pending_pci(p)) continue;
#ifdef PKG_HID
            if (port && hid_coexist_allowed(HID_SMBUS)) {
                r = 0;
                hid_diag_smb_controller_started(p->bdf);
            } else if (i801 && (p->laststatus & DN_STARTED)) {
                smb_controller_refused(&d, 0, RDCH_REASON_NO_RESOURCES);
            } else if (!i801) {
                smb_controller_refused(&d, 0, RDCH_REASON_SMBUS_NO_HOST);
            }
#else
            if (i801 ? port != 0 : (!i2c || window)) {
                starting_pci = p;
                start_revoked = 0;
                r = core_pnp_start(&d);
                /* A callback can retire this request before started becomes 2,
                   then queue a fresh START even for the same devnode. */
                if (start_revoked || shutting_down || p->dn != dn || !pending_pci(p)) {
                    if (r >= 0) core_pnp_stop(PCI_BDF(&d), 0);
                    starting_pci = NULL;
                    if (shutting_down) return 1;
                    if (pending_pci(p)) pending = 1;
                    continue;
                }
                starting_pci = NULL;
            }
#endif
        }
        if (r < -1) return -1;          /* the core itself cannot accept this batch */
        if (p->dn != dn || !pending_pci(p)) continue;
        p->window = r < 0 ? 0 : window;
        p->i801 = i801;
        p->smb_port = r < 0 ? 0 : port;
        if (p->smb_port) smb_reprobe = 1;
        p->started = r < 0 ? 0 : 2;
        p->retry_pci = r < 0;
        if (p->retry_pci) pending = 1;
    }
    return !pending;
}

/* Snapshot the rejected starts before making any reentrant CM calls. */
static void batch_failed(int core_up)
{
    u32 failed[MAXNODE];
    int i, n = 0;
    vmm_begin_crit();
    restart_pci = 0;
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        if (pending_pci(p) || (!core_up && pending_start(p))) {
            failed[n++] = p->dn;
            p->started = p->retry_pci = p->core_pending = 0;
        }
    }
    vmm_end_crit();
    if (!core_up) vxd_pm_start_complete(0);
    for (i = 0; i < n; i++) {
        struct pnode *p = pnp_node_by_dn(failed[i]);
        if (p && !p->started && !p->core_pending) {
            cm_set_private_problem(failed[i], 0, 0);
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER p->kind == PK_INPUT ? "pnp: cannot start input devnode %08lx\n" :
                                          "pnp: cannot start controller %08lx\n", failed[i]));
        }
    }
}

/* Kernel32_Initialized is a new lifecycle state: the failure window restarts,
   and a start held since the boot is scheduled. */
void pnp_new_lifecycle_state(void)
{
    u32 f = irq_save();
    batch_queue_reset();
    if (boot_held) {
        u32 held = batch_timer;
        boot_held = 0;
        batch_timer = 0;
        /* The long time-out stays until the short one is there. */
        if (!shutting_down && batch_pending() && batch_schedule(NULL)) {
            if (held) vmm_cancel_timeout(held);
        } else
            batch_timer = held;
    }
    irq_restore(f);
}

/* A successful wakeup allocation resets the failure window. An expired
   window is therefore observed by a lifecycle callback retrying idle work.
   Complete the failed starts in the system VM, where PLATMOU can run. */
void pnp_retry_cold_batch(void)
{
    u32 f = irq_save(), failures = 0;
    int expired = batch_queue_failures &&
                  vmm_system_time() - batch_queue_since >= BATCH_QUEUE_RETRY_MS;
    if (!shutting_down && !vxd_core_up() && batch_pending()) {
        if (expired && (!batch_vm_event || !batch_is_appy)) {
            /* An Appy event in flight is progress; a timer or priority event
               rearmed after the window ran out must not hide the expiry. */
            if (vmm_cur_vm() == vmm_sys_vm()) {
                if (batch_timer) {
                    vmm_cancel_timeout(batch_timer);
                    batch_timer = 0;
                }
                if (batch_vm_event) {
                    vmm_cancel_priority_event(batch_vm_event, vmm_sys_vm());
                    batch_vm_event = 0;
                }
                failures = batch_queue_failures;
                batch_queue_reset();
                batch_init_tries = 0;
                batch_core_start = BATCH_BOOT;
                restart_pci = 0;
            }
        } else if (!expired && restart_pci && !batch_timer && !batch_vm_event)
            batch_schedule(NULL);
    }
    irq_restore(f);
    if (failures) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: cold batch queue retry timed out (%lu consecutive failures)\n", failures));
        batch_failed(0);
        /* A later lifecycle callback can still retry the independent core start. */
        if (!shutting_down) restart_pci = 1;
    }
}

static void batch_start(void)
{
    int r;
#ifndef PKG_HID
    int i;
#endif
    if (starting_pci) return;
    if (!shutting_down) pnp_retire_invalid();
#ifndef PKG_HID
    /* Core startup satisfies the AMD requests, even if PCI handover fails. */
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        if (p->dn && p->kind == PK_ACPI_I2C && p->started == 1) p->started = 0;
    }
#endif
    r = shutting_down ? 1 : batch_run();
    restart_pci = r == 0;
    if (r < 0) batch_failed(1);
    vxd_retry_poll();
}

/* A global timeout must never call CONFIGMG, even when the core is up. */
void __cdecl vxd_pnpbatch(u32 vm, struct crs *c)
{
    u32 f = irq_save();
    (void)vm; (void)c;
    batch_timer = 0;
    boot_held = 0;
    if (!shutting_down && !batch_vm_event && batch_pending()) {
        batch_is_appy = 0;
        batch_vm_event = vmm_priority_event(0x1000, vmm_sys_vm(), PEF_SYSTEM_WORK, 0,
                                           (void *)thk_dispatch_batch, 0);
        /* The priority event is not progress; the Appy event resets the window. */
        if (!batch_vm_event && !batch_schedule_attempt(NULL, 1)) restart_pci = 1;
    }
    irq_restore(f);
}

void __cdecl vxd_dispatch_batch(void)
{
    u32 f;
    u32 h = shutting_down ? 0 : shell_appy_event(thk_batch_appy, 0);
    f = irq_save();
    if (vxd_deferred_boot() && shutting_down && h) {
        shell_cancel_appy_event(h);
        h = 0;
    }
    batch_vm_event = h;
    batch_is_appy = h != 0;
    if (h) batch_queue_reset();
    else if (!shutting_down && batch_pending() &&
             !batch_schedule_attempt(NULL, 1)) restart_pci = 1;
    irq_restore(f);
}

#ifdef PKG_HID
static void run_batch_appy(u32 ref)
#else
void __cdecl vxd_batch_appy(u32 ref)
#endif
{
    int i, gate;
    (void)ref;
    batch_vm_event = 0;
    batch_is_appy = 0;
    if (shutting_down || !batch_pending()) return;
    gate = vxd_pnp_start_gate(&batch_init_tries);
    if (gate < 0) {
        pnp_close_start_admission();
        return;
    }
#ifdef PKG_HID
    if (!gate && !hid_coexist_refresh()) gate = 1;
#endif
    if (!gate && !i2c_busy) {
        batch_init_tries = 0;
        if (!vxd_core_up()) {
            pnp_retire_invalid();
            if (shutting_down || !batch_pending()) return;
            if (vxd_core_start_pnp_appy()) {
                if (vxd_static_start_pending()) HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: deferred core start failed\n"));
                batch_core_start = 0;
                batch_failed(0);
                return;
            }
        }
        batch_core_start = 0;
        for (i = 0; i < pnp_nnodes && !shutting_down; i++) {
            struct pnode *p = &pnp_nodes[i];
            if (!p->dn || !p->core_pending) continue;
            p->core_pending = 0;
            pkg_complete_core_start(p);
        }
        vxd_pm_start_complete(1);
        batch_start();
        return;
    }
    if (!batch_schedule(NULL)) restart_pci = 1;
}

void pnp_set_desc(u32 dn, const char *d)
{
    char cur[128];
    u32 len = sizeof(cur) - 1;
    if (!d) return;
    memset(cur, 0, sizeof(cur));
    if (cm_read_registry_value(dn, NULL, "DeviceDesc", REG_SZ, cur, &len, CM_REGISTRY_HARDWARE) == CR_SUCCESS &&
        !strncmp(cur, d, sizeof(cur)))
        return;
    cm_write_registry_value(dn, NULL, "DeviceDesc", REG_SZ, d, (u32)strlen(d) + 1, CM_REGISTRY_HARDWARE);
}

#ifdef PKG_HID
void __cdecl vxd_batch_appy(u32 ref)
{
    u32 f = irq_save();
    ++batch_running;
    irq_restore(f);
    run_batch_appy(ref);
    f = irq_save();
    --batch_running;
    irq_restore(f);
}
#endif

/* Return -1 to park, 1 to restart, or 0 for a query or unrelated message. */
static int apm_action(u32 sub)
{
    if (vmm_version() < 0x040A) {
        sub &= ~0x80000000UL;   /* Win95 CONFIG_APM_UI_ALLOWED */
        if (sub == 4 || sub == 5) return -1;       /* TEST_*_SUCCEEDED */
        return sub >= 6 && sub <= 8;             /* RESUME_* */
    }
    sub &= ~0xFFFFF000UL;       /* Win98/ME CONFIG_APM_FLAGS_MASK */
    if ((sub >= 7 && sub <= 9) || (sub >= 0x0B && sub <= 0x0D)) return -1;
    return sub == 6 || sub == 0x0A;             /* SET_D0 / RESUME_D0 */
}

/* ---- Configuration Manager calls (thk_cmconfig in vxdent.asm) ---- */
u32 __cdecl vxd_cmconfig(u32 func, u32 sub, u32 dn, u32 ref, u32 flags)
{
    struct pnode *p = pnp_node_by_dn(dn);
    (void)ref; (void)flags;
    owner_polls = 0;
    /* A CAN_STOP or CAN_REMOVE query never changes the owner's state. */
    if (p && p->kind == PK_PCI && func == CONFIG_TEST) {
        if (vxd_deferred_boot()) {
            pnp_retry_cold_batch();
            p = pnp_node_by_dn(dn);
        }
        if (!p || p->kind != PK_PCI || (sub != 0 && sub != 1)) return CR_DEFAULT;
#ifdef PKG_HID
        return CR_SUCCESS;
#else
        return i2cif_can_stop(p->bdf) ? CR_SUCCESS : CR_FAILURE;
#endif
    }
    if (PNP_DIAG_ENABLED()) HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: config %lu/%lu devnode %08lx\n", func, sub, dn));
    if (func == CONFIG_SHUTDOWN || func == CONFIG_PRESHUTDOWN)
        pnp_close_start_admission();
    pnp_retry_cold_batch();
    p = pnp_node_by_dn(dn); /* Failure reporting can reenter CONFIGMG. */
    if (!p) return CR_DEFAULT;
    if (func == CONFIG_START && vxd_deferred_boot() && shutting_down) return CR_FAILURE;
#ifdef PKG_HID
    if (func == CONFIG_START) {
        if (!hid_coexist_refresh()) return CR_FAILURE;
        p = pnp_node_by_dn(dn);     /* The reads can reenter Configuration Manager. */
        if (!p || shutting_down) return CR_FAILURE;
        if (p->kind == PK_PCI && !hid_coexist_allowed(HID_SMBUS)) return CR_FAILURE;
    } else if (p->kind == PK_INPUT && ps2_held() &&
               (func == CONFIG_STOP || func == CONFIG_PREREMOVE ||
                func == CONFIG_PREREMOVE2 || func == CONFIG_REMOVE ||
                (func == CONFIG_APM && apm_action(sub) < 0))) {
        hid_coexist_refresh();
        p = pnp_node_by_dn(dn);
        if (!p || shutting_down) return CR_SUCCESS;
    }
#endif
#ifndef PKG_HID
    if (p->kind == PK_ACPI_I2C) {
        /* A dynamic load may need the core. Schedule it in the system VM
           through the same path as a PCI start, with no controller handover. */
        if (func == CONFIG_START && !vxd_core_up()) {
            read_options(dn);
            return batch_schedule(p) ? CR_SUCCESS : CR_FAILURE;
        }
        if (func == CONFIG_STOP || func == CONFIG_PREREMOVE || func == CONFIG_PREREMOVE2 ||
            func == CONFIG_REMOVE) p->started = 0;
    }
#endif
    if (p->kind != PK_PCI) {
        int cr;
#ifdef PKG_HID
        if (p->kind == PK_INPUT && func == CONFIG_APM)
            return (u32)pkg_ps2_apm(p, apm_action(sub));
#endif
        cr = pkg_child_config(p, func);
        if (cr != CR_SUCCESS) return (u32)cr;
        if (func == CONFIG_REMOVE) {
            p->dn = 0;
            p->usbid = 0;
        }
        return func == CONFIG_START || func == CONFIG_TEST || func == CONFIG_STOP || func == CONFIG_REMOVE ||
               func == CONFIG_PREREMOVE || func == CONFIG_PREREMOVE2 || func == CONFIG_SHUTDOWN || func == CONFIG_PRESHUTDOWN ||
               func == CONFIG_APM ? CR_SUCCESS : CR_DEFAULT;
    }
    switch (func) {
    case CONFIG_START: {
        struct cmconfig cfg;
        memset(&cfg, 0, sizeof(cfg));
        if (cm_get_alloc_log_conf(&cfg, dn, 0) == CR_SUCCESS)
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: start %02lx:%02lx.%lu, %u memory window(s) at %08lx, %u I/O range(s), IRQ %d\n",
                    p->bdf >> 8, (p->bdf >> 3) & 0x1F, p->bdf & 7, cfg.nmem, cfg.nmem ? cfg.membase[0] : 0,
                    cfg.nio, cfg.nirq ? cfg.irq[0] : -1));
        else
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: start %02lx:%02lx.%lu\n", p->bdf >> 8, (p->bdf >> 3) & 0x1F, p->bdf & 7));
        read_options(dn);
        if (vxd_static_start_pending()) p->state = 1;    /* read the PCI description in the batch */
        else pnp_set_desc(dn, pkg_desc(p->bdf));
#ifndef PKG_HID
        if (i2cif_stop_pending(p->bdf)) {
            p->retry_pci = 1;
            restart_pci = 1;
            vxd_retry_poll();
            return CR_SUCCESS;
        }
#endif
        if (p->started != 2 && !batch_schedule(p)) {
            if (!p->retry_pci) return CR_FAILURE;
            restart_pci = 1;
        }
        return CR_SUCCESS;
    }
    case CONFIG_STOP:
    case CONFIG_PREREMOVE:
    case CONFIG_PREREMOVE2:
    case CONFIG_REMOVE: {
        int hw = p->started == 2 && pnp_node_by_bdf(p->bdf) == p && node_status(p) == CR_SUCCESS &&
#ifdef PKG_HID
                 func == CONFIG_STOP;
#else
                 (p->window ? resume_window_valid(p) : func == CONFIG_STOP);
#endif
        if (func == CONFIG_REMOVE) forget_node(p, hw);
        else stop_pci(p, hw);
        vxd_retry_poll();
        return CR_SUCCESS;
    }
    case CONFIG_SHUTDOWN:
    case CONFIG_PRESHUTDOWN:
        return CR_SUCCESS;
    case CONFIG_APM: {
        int action = apm_action(sub);
        if (action < 0 && (p->started || p->retry_pci)) {
            suspend_pci(p);
            p->apm_parked = 1;
        } else if (action > 0 && (p->apm_parked || p->started == 2)) {
            suspend_pci(p);
            if (!batch_schedule(p)) {
                p->retry_pci = 1;
                restart_pci = 1;
                plat_kick();
                return CR_FAILURE;
            }
            vxd_retry_poll();
        }
        return CR_SUCCESS;
    }
    default:
        return CR_DEFAULT;
    }
}

/* PNP_NEW_DEVNODE: CONFIGMG loaded us for this devnode (DevLoader= in the INF) */
u32 pnp_new_devnode(u32 dn, u32 loadtype)
{
    struct pnode *p;
    char id[200];
    u32 r;
    pnp_active = 1;
    pnp_retry_cold_batch();
    p = pnp_node_by_dn(dn);
    memset(id, 0, sizeof(id));
    if (cm_get_device_id(dn, id, sizeof(id) - 1, 0) != CR_SUCCESS) id[0] = 0;
    if (!p) {
        int k = 0;
        u32 bdf = 0;
        if (!strncmp(id, "PCI\\", 4) && parse_pci_id(id, &bdf) == 0) {
#ifdef PKG_HID
            /* These are the only functions the fork's i801 probe supports. */
            if (bdf == 0xFB || bdf == 0xFC) {
                k = PK_PCI;
            } else {
                struct pcidev dev;
                if (!pci_fill(&dev, (int)(bdf >> 8), (int)((bdf >> 3) & 31), (int)(bdf & 7)) &&
                    dev.cls == 0x0c && dev.sub == 0x05)
                    smb_controller_refused(&dev, 0, RDCH_REASON_SMBUS_NO_HOST);
            }
#else
            k = PK_PCI;
#endif
        }
        else k = pkg_devnode_kind(id);
        if (!k) {
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: devnode %08lx \"%s\" is not ours\n", dn, id));
            return CR_FAILURE;
        }
        if (k == PK_PCI) {
            struct pnode *old = pnp_node_by_bdf(bdf);
            if (old) {
                if (node_status(old) != CR_INVALID_DEVNODE) return CR_FAILURE;
                forget_node(old, 0);
                vxd_retry_poll();
            }
        }
        p = pnp_node_alloc();
        if (!p) return CR_FAILURE;
        p->dn = dn;
        p->kind = (u8)k;
        p->bdf = bdf;
        strlcpy(p->id, id, sizeof(p->id));
    }
    if (!p->registered && loadtype == DLVXD_LOAD_DRIVER) {
        /* MMDEVLDR.VXD is the DevLoader (sound devices: MMSYSTEM then loads the wave driver
           for this devnode) and loaded us as its driver: the configuration messages come
           through it */
        mmdevldr_register(dn, (void *)thk_cmconfig, 0);
        p->registered = 1;
        p->mm = 1;
        if ((p->kind == PK_PCI || p->kind == PK_LEGACY) && pkg_enumerates()) {
            r = cm_register_enumerator(dn, (void *)thk_cmenum, CM_REGISTER_ENUMERATOR_HARDWARE);
            if (r != CR_SUCCESS) HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: CM_Register_Enumerator failed (%lx)\n", r));
        }
    }
    if (!p->registered) {
        r = cm_register_device_driver(dn, (void *)thk_cmconfig, 0,
                                      CM_REGISTER_DEVICE_DRIVER_DISABLEABLE | CM_REGISTER_DEVICE_DRIVER_REMOVABLE);
        if (r != CR_SUCCESS) {
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: CM_Register_Device_Driver failed (%lx)\n", r));
            return r;
        }
        p->registered = 1;
        /* the children are ours: without an enumerator the Configuration Manager would drop
           them when it enumerates the controller again */
        if ((p->kind == PK_PCI || p->kind == PK_LEGACY) && pkg_enumerates()) {
            r = cm_register_enumerator(dn, (void *)thk_cmenum, CM_REGISTER_ENUMERATOR_HARDWARE);
            if (r != CR_SUCCESS) HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: CM_Register_Enumerator failed (%lx)\n", r));
        }
    }
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: devnode %08lx %s%s\n", dn, id, p->mm ? " (MMDEVLDR)" : ""));
    return CR_SUCCESS;
}

/* ---- child devnodes ---- */
struct pnode *pnp_child_by_key(u8 kind, u32 key)
{
    int i;
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        if (p->dn && p->parent && p->kind == kind && p->key == key && !p->usbid) {
            p->seen = 1;
            return p;
        }
    }
    return NULL;
}

struct pnode *pnp_child(struct pnode *parent, const char *id, const char *hwids, const char *compat,
                        const char *desc, u8 kind, u32 key)
{
    struct pnode *p;
    u32 dn = 0, r;
    int i;
    for (i = 0; i < pnp_nnodes; i++) {
        p = &pnp_nodes[i];
        if (p->dn && p->parent && !strncmp(p->id, id, sizeof(p->id))) {
            p->seen = 1;
            return p;
        }
    }
    if (!parent || !parent->dn) return NULL;
    p = pnp_node_alloc();
    if (!p) return NULL;
    r = cm_create_devnode(&dn, id, parent->dn, CM_CREATE_DEVNODE_NORMAL);
    if ((r != CR_SUCCESS && r != CR_ALREADY_SUCH_DEVNODE) || !dn) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: cannot create devnode for %s (%lx)\n", id, r));
        return NULL;
    }
    p->dn = dn;
    p->parent = parent->dn;
    p->kind = kind;
    p->key = key;
    p->seen = 1;
    strlcpy(p->id, id, sizeof(p->id));
    if (hwids) cm_write_registry_value(dn, NULL, "HardwareID", REG_SZ, hwids, (u32)strlen(hwids) + 1, CM_REGISTRY_HARDWARE);
    if (compat)
        cm_write_registry_value(dn, NULL, "CompatibleIDs", REG_SZ, compat, (u32)strlen(compat) + 1, CM_REGISTRY_HARDWARE);
    if (desc && desc[0]) pnp_set_desc(dn, desc);
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: devnode %08lx created: %s (%s)\n", dn, id, compat ? compat : hwids ? hwids : ""));
    return p;
}

/* all children against what the package sees now: new ones created, vanished ones removed */
static void pnp_sync(void)
{
    int i;
    u32 r;
    if (in_sync) return;        /* CM_Remove_SubTree / CM_Create_DevNode call the enumerator back */
    in_sync = 1;
    for (i = 0; i < pnp_nnodes; i++) pnp_nodes[i].seen = 0;
    pkg_sync();
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        u32 dn = p->dn;
        if (!dn || !p->parent || p->kind == PK_PCI || p->kind == PK_LEGACY || p->seen) continue;
        /* CM_Remove_SubTree tells the applications: only at application time */
        p->dn = 0;
        p->usbid = 0;
        r = cm_call_at_appy_time((void *)thk_appy, dn, 0);
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: %s gone, devnode %08lx removed (%lx)\n", p->id, dn, r));
    }
    in_sync = 0;
#ifdef PLAT_TEST_DEVNODE_PROBE
    probe_synced = 1;
#endif
}

/* CONFIG_ENUMERATE: the Configuration Manager clears the marks of the children and removes the
   ones we do not create (again) now */
u32 __cdecl vxd_cmenum(u32 func, u32 sub, u32 dn, u32 about, u32 flags)
{
    int i;
    (void)sub; (void)about; (void)flags;
    pnp_retry_cold_batch();
    if (PNP_DIAG_ENABLED()) {
        char id[128];
        memset(id, 0, sizeof(id));
        if (about) cm_get_device_id(about, id, sizeof(id) - 1, 0);
        HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: enumerator %lu/%lu devnode %08lx about %08lx %s\n", func, sub, dn, about, id));
    }
    if (func != CONFIG_ENUMERATE) return CR_DEFAULT;
    if (vxd_core_up() && !shutting_down) pnp_sync();
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        u32 ndn = 0, r;
        if (!p->dn || p->kind == PK_PCI || p->kind == PK_LEGACY || p->parent != dn) continue;
        r = cm_create_devnode(&ndn, p->id, dn, CM_CREATE_DEVNODE_NORMAL);
        if (r != CR_SUCCESS && r != CR_ALREADY_SUCH_DEVNODE) HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: enumerate: %s: %lx\n", p->id, r));
    }
    return CR_SUCCESS;
}

void __cdecl vxd_appy(u32 dn)
{
    u32 r;
    if (vxd_deferred_boot()) pnp_retry_cold_batch();
    r = cm_remove_subtree(dn, CM_REMOVE_UI_OK);
    /* CR_INVALID_DEVNODE: the Configuration Manager removed it already (parent removed) */
    if (r != CR_SUCCESS && r != CR_INVALID_DEVNODE)
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: CM_Remove_SubTree(%08lx) failed (%lx)\n", dn, r));
}

int pnp_shutting_down(void)
{
    return shutting_down;
}

void pnp_close_start_admission(void)
{
    u32 f = irq_save();
    shutting_down = 1;
    if (vxd_static_start_pending()) {
        int i;
        batch_cancel_starts();
        for (i = 0; i < pnp_nnodes; i++) {
            struct pnode *p = &pnp_nodes[i];
            if (pending_start(p)) p->started = p->retry_pci = 0;
        }
        restart_pci = 0;
    }
    irq_restore(f);
    vxd_pm_start_complete(0);
}

#ifdef PKG_HID
int pnp_has_start_owner(void)
{
    int i;
    for (i = 0; i < pnp_nnodes; i++)
        if (pending_start(&pnp_nodes[i]) ||
            (pnp_nodes[i].dn && pnp_nodes[i].started)) return 1;
    return 0;
}
#endif

void pnp_init(void)
{
    memset(pnp_nodes, 0, sizeof(pnp_nodes));
    pnp_nnodes = 0;
    batch_timer = batch_vm_event = ps2_appy_event = 0;
    batch_is_appy = batch_core_start = batch_init_tries = 0;
    batch_queue_reset();
    options_read = restart_pci = owner_polls = smb_reprobe = smb_probe_window = 0;
    pnp_active = 0;
    in_sync = 0;
    shutting_down = 0;
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: Configuration Manager %lx\n", cm_get_version()));
}

void __cdecl vxd_ps2_appy(u32 ref)
{
    (void)ref;
    if (vxd_deferred_boot()) pnp_retry_cold_batch();
    if (!shutting_down) pnp_ps2_regfile();
    ps2_appy_event = 0;
}

static u32 last_sync_ms;

#ifdef PKG_HID
/* Whether pnp_smbus_mouse or pnp_input_tick has a pad or a controller to set
   up, so that the poll does not wait for its next look at the devnodes.
   Called with interrupts disabled. */
int pnp_poll_due(u32 now)
{
    struct pnode *a = pnp_node_by_bdf(0xFB), *b = pnp_node_by_bdf(0xFC);

    if (restart_pci && pnp_active && vxd_core_up() && !batch_timer && !batch_vm_event &&
        now - last_sync_ms >= 500) return 1;
    if ((a && a->i801 && a->apm_parked) || (b && b->i801 && b->apm_parked)) return 0;
    if (!hid_coexist_allowed(HID_PS2)) return 0;
    if (!hid_coexist_allowed(HID_SMBUS)) return ps2_recover_due(0, 0);
    return smb_reprobe || ps2_recover_due(0, (a && a->smb_port) || (b && b->smb_port));
}
#endif

void pnp_input_tick(int mouse_registered)
{
    u32 now;
#ifdef PLAT_TEST_DEVNODE_PROBE
    /* The standalone core can be up without a PNP_NEW_DEVNODE for PLAT. */
    if (!i2c_busy && !in_sync && !shutting_down && vxd_core_up() &&
        vmm_version() >= 0x040A && !batch_timer && !batch_vm_event) {
        if (!probe_synced) pnp_sync();
        devnode_probe_tick(&in_sync);
    }
#endif
    if (i2c_busy || (!pnp_active && !mouse_registered) || !vxd_core_up() || shutting_down) return;
    now = plat_ms();
    if (now - last_sync_ms < 500) return;
    last_sync_ms = now;
    if (mouse_registered && !ps2_appy_event && pnp_ps2_adopt_due(now))
        ps2_appy_event = shell_appy_event(thk_ps2_appy, 0);
    if (!pnp_active) return;
    if (restart_pci && !batch_timer && !batch_vm_event) batch_start();
    else pnp_retire_invalid();
    if (vxd_core_up() && !batch_timer && !batch_vm_event && pkg_enumerates()) pnp_sync();
}

/* The core shut down the controllers. Restart only the devnodes still enabled
   when polling resumes, through the usual batch path. */
void pnp_poll_suspended(void)
{
    int i;
    pnp_ps2_suspended();
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        if (p->dn && p->kind == PK_PCI && p->started == 2) {
            p->smb_port = 0;
            p->started = 1;
            restart_pci = 1;
        }
    }
}

int pnp_batch_vm_pending(void)
{
#ifdef PKG_HID
    if (batch_timer || batch_running) return 1;
#endif
    return batch_vm_event != 0 || batch_timer != 0 || starting_pci != NULL ||
           in_sync || ps2_appy_event != 0;
}

void pnp_exit(void)
{
    u32 f = irq_save();
    shutting_down = 1;
    batch_cancel_starts();
    if (ps2_appy_event) shell_cancel_appy_event(ps2_appy_event);
    ps2_appy_event = 0;
    irq_restore(f);
    vxd_pm_start_complete(0);
    pnp_park_owners(0);
    pnp_ps2_log_write_failures();
}
