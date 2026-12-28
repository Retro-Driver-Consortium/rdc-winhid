/* pnpin.c - Windows 95/98/ME Plug and Play, the input part: the PS/2 keyboard and mouse
   devnodes (*PNP03xx, *PNP0F0x ...) that PLATMOU.INF installed PLAT.VXD for. The PS/2 mouse
   runs through ps2.c, the keyboard stays with VKD; Windows' own PS/2 mouse driver values are
   kept for the uninstaller. */
#include "pnpint.h"
#include "hidtrace.h"
#include "vxddiag.h"
#include "platid.h"
#ifdef PKG_HID
#include "hostopt.h"
#include "sertouch.h"
#include "wh_transport.h"
#endif
#if !defined(PKG_HID) || defined(TEST_VXD_ENTRY)
#include "ps2reg.h"
#endif

int pkg_enumerates(void)
{
    return 1;
}

/* PS/2 keyboard (*PNP03xx) or PS/2 mouse of the 8042 (*PNP0F03 ...) found by the BIOS, ACPI
   or Windows detection: 'K', 'M', 0 */
static int input_kind(const char *id)
{
    static const char *const mice[] = { "PNP0F03", "PNP0F0B", "PNP0F0E", "PNP0F12", "PNP0F13", "PNP0F19",
                                        "PNP0F1C" };
    static const char *const pads[] = { "SYN", "ETD", "LEN0", "DLL", "HPQ", "FLT010" };
    const char *s = id;
    int i;
    while (*s && *s != '\\') s++;
    if (!*s) return 0;
    s++;
    if (*s == '*') s++;
    if (!strncmp(s, "PNP03", 5) && s[5] && s[6] && (s[7] == '\\' || !s[7])) return 'K';
    for (i = 0; i < (int)ARRAY_SIZE(mice); i++)
        if (!strncmp(s, mice[i], 7) && (s[7] == '\\' || !s[7])) return 'M';
    /* PS/2 touchpads under their ACPI ids (PNP0F13 is their compatible id) */
    for (i = 0; i < (int)ARRAY_SIZE(pads); i++)
        if (!strncmp(s, pads[i], strlen(pads[i]))) return 'M';
    return 0;
}

#ifdef PKG_HID
static int acpi_i2c_id(const char *id)
{
    static const char *const amd[] = { "AMD0010", "AMDI0010", "AMDI0510" };
    int i;
    if (!strncmp(id, "ACPI\\", 5)) {
        const char *hwid = id + 5;
        for (i = 0; i < (int)ARRAY_SIZE(amd); i++) {
            int n = (int)strlen(amd[i]);
            if (!strncmp(hwid, amd[i], n) && (!hwid[n] || hwid[n] == '\\')) return 1;
        }
    }
    return 0;
}
#endif

#ifdef PKG_HID
static u32 gate_owner;          /* the devnode being started, which the FocalTech gate asks about */

/* Record 0027 section 3.3: the PnP id of the PS/2 mouse devnode being
   started, as CONFIGMG named it when it loaded us; nothing is asked here. A
   start without a devnode has the ids of those registered, if any. The
   platform has no SMBIOS service, so the system strings stay unknown. */
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id)
{
    int i, n = 0, k;

    if (port != WH_PS2_AUX_PORT) return WH_ABSENT;
    for (i = 0; i < pnp_nnodes && n < WH_PS2_PNP_IDS; i++) {
        const char *s = pnp_nodes[i].id;

        if (!pnp_nodes[i].dn || pnp_nodes[i].kind != PK_INPUT || input_kind(s) != 'M') continue;
        if (gate_owner && pnp_nodes[i].dn != gate_owner) continue;
        while (*s != '\\') s++;         /* input_kind found one */
        s++;
        if (*s == '*') s++;
        for (k = 0; k < WH_PS2_PNP_CHARS - 1 && s[k] && s[k] != '\\'; k++) id->pnp[n][k] = s[k];
        id->pnp[n][k] = 0;
        if (!s[k] || s[k] == '\\') n++;
        else id->pnp[n][0] = 0;         /* not an EISA id */
    }
    return n ? WH_OK : WH_ABSENT;
}
#endif

/* PS/2 keyboard and mouse devnodes (PLATMOU.INF) */
int pkg_devnode_kind(const char *id)
{
#ifndef PKG_HID
    static const char *const amd[] = { "AMD0010", "AMDI0010", "AMDI0510" };
    int i;
    if (!strncmp(id, "ACPI\\", 5)) {
        const char *hwid = id + 5;
        for (i = 0; i < (int)ARRAY_SIZE(amd); i++) {
            int n = (int)strlen(amd[i]);
            if (!strncmp(hwid, amd[i], n) && (!hwid[n] || hwid[n] == '\\')) return PK_ACPI_I2C;
        }
    }
#endif
    if (input_kind(id)) return PK_INPUT;
    return 0;
}

/* options of a PS/2 devnode (its software key) when no controller brought them yet;
   0 on success, -1 when the control block cannot be allocated (the coexistence check
   and ps2.c both read cb, so a NULL block must stop the start) */
static int input_options(u32 dn)
{
#ifdef PKG_HID
    (void)dn;
    return cb ? 0 : vxd_standalone_cb(NULL);
#else
    char buf[128];
    u32 len = sizeof(buf) - 1;
    memset(buf, 0, sizeof(buf));
    if (cm_read_registry_value(dn, NULL, "Options", REG_SZ, buf, &len, CM_REGISTRY_SOFTWARE) != CR_SUCCESS)
        buf[0] = 0;
    if (!cb || buf[0]) return vxd_standalone_cb(buf[0] ? buf : NULL);
    return 0;
#endif
}

/* A stopped owner can reuse its IRQ reservation on restart. */
static u32 ps2_owner;
static int ps2_managed, ps2_configuring;
#define MOUSE_DEFERRED  1
#define MOUSE_SUSPENDED 2
#ifdef PKG_HID
#define MOUSE_APM_PARKED 3
#endif

void pnp_ps2_suspended(void)
{
    struct pnode *p = ps2_owner ? pnp_node_by_dn(ps2_owner) : NULL;
    /* The caller has already released the hardware. CM accepted this start,
       so the same enabled node can restore its hardware after suspension. */
    if (p && p->started) {
        p->started = 0;
        p->state = MOUSE_SUSPENDED;
    }
}

static int mouse_start(struct pnode *p)
{
    struct cmconfig cfg;
    int irq, running, standalone;
#ifdef PKG_HID
    if (!hid_ps2_claim_allowed()) return CR_FAILURE;
#endif
    if (vxd_static_start_pending()) {
        return pnp_queue_core_start(p) ? CR_SUCCESS : CR_FAILURE;
    }
    running = vxd_platmou_running();
    if (running != 1) {
        p->state = running < 0 ? MOUSE_DEFERRED : 0;
        return CR_FAILURE;
    }
    if (p->started && ps2_status()) return CR_SUCCESS;
    p->started = 0;
    if (p->state != MOUSE_SUSPENDED) p->state = MOUSE_DEFERRED;
    memset(&cfg, 0, sizeof(cfg));
#ifdef PKG_HID
    {
        u32 cr = cm_get_alloc_log_conf(&cfg, p->dn, 0);
        const char *id = p->id;
        while (*id && *id != '\\') ++id;
        if (*id) ++id;
        if (*id == '*') ++id;
        hid_diag_pnp_id(id);
        if (id - p->id > 5 && !strncmp(p->id, "ACPI\\", 5))
            hid_snap_ps2_acpi(hid_diag_probe(HID_PS2_DIAG)->pnp_id);
        if (cr != CR_SUCCESS || !cfg.nirq || !cfg.irq[0] || cfg.irq[0] > 15) {
            hid_diag_begin(HID_PS2_DIAG, RDCH_UNKNOWN);
            hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_NO_RESOURCES,
                            cr, 0, 0, 0, 0, 0);
            return CR_FAILURE;
        }
    }
#else
    if (cm_get_alloc_log_conf(&cfg, p->dn, 0) != CR_SUCCESS || !cfg.nirq) return CR_FAILURE;
#endif
    irq = cfg.irq[0];              /* CMCONFIG carries attributes in irqattr[] */
    if (irq <= 0 || irq > 15) return CR_FAILURE;
#ifdef PKG_HID
    if (input_options(p->dn)) {
        hid_diag_begin(HID_PS2_DIAG, (unsigned)irq);
        hid_diag_refuse(HID_PS2_DIAG, RDCH_STEP_SYSTEM, RDCH_REASON_NO_MEMORY,
                        0, 0, 0, 0, 0, 0);
        return CR_FAILURE;
    }
    if (vxd_core_start_pnp()) return CR_FAILURE;
#else
    if (input_options(p->dn) || vxd_coexist_check() || vxd_core_start_pnp()) return CR_FAILURE;
#endif
    if (cb->opts2 & OPT2_NOPS2) return CR_FAILURE;
    /* Standalone registration uses IRQ 12. Transfer an active claim in
       place when CM assigns the same IRQ, or restore it if the switch fails. */
    standalone = !ps2_owner && ps2_status();
#ifdef PKG_HID
    if (gate_owner != p->dn) {
        gate_owner = p->dn;
        ps2tp_new_device();
    }
#endif
    if (standalone && irq != 12) vxd_mouse_release();
    if (ps2_start(irq)) {
        vxd_mouse_release();
        if (standalone && ps2_start(12)) vxd_mouse_release();
        return CR_FAILURE;
    }
    ps2_owner = p->dn;
    p->started = 1;
    p->state = 0;
    vxd_mouse_update();
    return CR_SUCCESS;
}

static int mouse_config(struct pnode *p, u32 func)
{
    int cr = CR_SUCCESS;
    u32 f;
    if (func != CONFIG_START && func != CONFIG_STOP && func != CONFIG_SHUTDOWN &&
        func != CONFIG_PREREMOVE && func != CONFIG_PREREMOVE2 && func != CONFIG_REMOVE) return CR_SUCCESS;
    f = irq_save();
    if (ps2_configuring) {
        irq_restore(f);
        return CR_FAILURE;
    }
    ps2_configuring = 1;
    irq_restore(f);
    switch (func) {
    case CONFIG_START:
        ps2_managed = 1;
        if (ps2_owner && ps2_owner != p->dn) cr = CR_FAILURE;
        else cr = mouse_start(p);
        break;
    case CONFIG_STOP:
    case CONFIG_SHUTDOWN:
    case CONFIG_PREREMOVE:
    case CONFIG_PREREMOVE2:
    case CONFIG_REMOVE:
        ps2_managed = 1;
        if (ps2_owner == p->dn) {
            if (func == CONFIG_PREREMOVE || func == CONFIG_PREREMOVE2 || func == CONFIG_REMOVE)
                vxd_mouse_release();
            else vxd_mouse_stop();
            if (func == CONFIG_REMOVE) ps2_owner = 0;
        }
        p->started = p->state = 0;
        if (p->core_pending) pnp_cancel_core_start(p);
        break;
    }
    ps2_configuring = 0;
    return cr;
}

#ifdef PKG_HID
int pkg_ps2_apm(struct pnode *p, int action)
{
    if (!action || ps2_owner != p->dn) return CR_SUCCESS;
    if (action < 0 && p->started) {
        vxd_mouse_release();
        p->started = 0;
        p->state = MOUSE_APM_PARKED;
    } else if (action > 0 && p->state == MOUSE_APM_PARKED) {
        u32 dn = p->dn;
        if (!hid_ps2_refresh()) return CR_FAILURE;
        if (ps2_owner != dn || pnp_node_by_dn(dn) != p || p->state != MOUSE_APM_PARKED)
            return CR_FAILURE;
        p->state = MOUSE_SUSPENDED;
        return mouse_config(p, CONFIG_START);
    }
    return CR_SUCCESS;
}
#endif

/* Positive permits standalone PS/2, zero means managed, negative means a
   requested recovery failed. A rejected start goes back through CM. */
int pnp_ps2_register(void)
{
    struct pnode *owner;
    int i;
    if (pnp_shutting_down()) return 0;
    if (ps2_configuring) return -1;
    owner = ps2_owner ? pnp_node_by_dn(ps2_owner) : NULL;
    if (owner && owner->state == MOUSE_SUSPENDED)
        return mouse_config(owner, CONFIG_START) == CR_SUCCESS ? 0 : -1;
    for (i = 0; i < pnp_nnodes; i++) {
        struct pnode *p = &pnp_nodes[i];
        u32 dn = p->dn;
        if (!dn || p->kind != PK_INPUT || p->state != MOUSE_DEFERRED || (owner && owner != p)) continue;
        /* Only the CONFIG_START callback may start a node CM rejected. */
        if (cm_setup_devnode(dn, CM_SETUP_PROP_CHANGE) != CR_SUCCESS || p->dn != dn || !p->started)
            return -1;
        return 0;
    }
    return !ps2_managed;
}

/* PS/2 mouse: ps2.c on the IRQ of the devnode; PS/2 keyboard: VKD reads it */
int pkg_child_config(struct pnode *p, u32 func)
{
    if (p->kind != PK_INPUT) return CR_SUCCESS;
    if (input_kind(p->id) == 'M') return mouse_config(p, func);
    switch (func) {
    case CONFIG_START: {
        int r;
        if (input_options(p->dn)) return CR_FAILURE;
#ifdef PKG_HID
        if (!hid_coexist_allowed(HID_PS2)) return CR_FAILURE;
#else
        if (!vxd_static_start_pending() && vxd_coexist_check()) return CR_FAILURE;
#endif
        r = vxd_core_start_pnp();
        if (r == PNP_START_RETRY) return pnp_queue_core_start(p) ? CR_SUCCESS : CR_FAILURE;
        if (r) return CR_FAILURE;
        vxd_input_init();
        p->started = 1;
        break;
    }
    case CONFIG_PREREMOVE:
    case CONFIG_PREREMOVE2:
        if (!p->core_pending) break;
        /* fall through */
    case CONFIG_STOP:
    case CONFIG_SHUTDOWN:
    case CONFIG_REMOVE:
        p->started = 0;
        if (p->core_pending) pnp_cancel_core_start(p);
        break;
    }
    return CR_SUCCESS;
}

/* CM accepted these CONFIG_START requests before the core was ready. */
void pkg_complete_core_start(struct pnode *p)
{
    if (input_kind(p->id) == 'M') {
        u32 dn = p->dn;
        if (mouse_config(p, CONFIG_START) != CR_SUCCESS && p->dn == dn && !pnp_shutting_down()) {
            /* A missing PM client can still request a fresh start through CM later. */
            if (vxd_platmou_running() == 1) p->state = 0;
            cm_set_private_problem(dn, 0, 0);
            HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: cannot start input devnode %08lx\n", dn));
        }
    } else {
#ifdef PKG_HID
        if (!hid_coexist_allowed(HID_PS2)) {
            cm_set_private_problem(p->dn, 0, 0);
            return;
        }
#endif
        vxd_input_init();
        p->started = 1;
    }
}

/* Device Manager name of a controller from its PCI class code: Windows 95 matches only the
   4-digit PCI\CC_xxxx IDs, so the generic INF entry gets the precise name here */
#ifndef PKG_HID
int i2c_pci_class(const struct pcidev *p);        /* dwi2c.c */
#endif

const char *pkg_desc(u32 bdf)
{
#ifndef PKG_HID
    struct pcidev d;
    int bus = (int)(bdf >> 8), dev = (int)((bdf >> 3) & 0x1F), fn = (int)(bdf & 7);
    u32 id = pci_rd32(bus, dev, fn, 0), cls = pci_rd32(bus, dev, fn, 8) >> 8;
    memset(&d, 0, sizeof(d));
    d.vendor = (u16)(id & 0xFFFF);
    d.device = (u16)(id >> 16);
    d.cls = (u8)(cls >> 16);
    d.sub = (u8)(cls >> 8);
    if (d.vendor == 0x8086 && i2c_pci_class(&d)) return "PLAT Intel LPSS I2C Controller (HID over I2C)";
#else
    (void)bdf;
#endif
    return NULL;
}

/* The PS/2 mouse devnode with Windows' own driver (VMOUSE with MSMOUSE.VXD) gets the PLATMOU.INF
   driver: PLAT.VXD is its device loader from the next start on. Installing PLAT makes
   PLATMOU.DRV the mouse driver, after which Windows starts VMOUSE without MSMOUSE.VXD and
   shows the PS/2 mouse with code 8. Adoption requires PLATMOU.DRV and is skipped with
   /NOPS2. The selection is checked once per session after SYSTEM.INI becomes readable.
   Windows' values are kept in the software key (PlatOld*) and in SYSTEM\PLATPS.REG for
   PLATUNIN: in a DOS box it asks the VxD to put them back (V86 API function 4, pnp_ps2_restore),
   in MS-DOS mode it imports the file with the real-mode REGEDIT. */
#if !defined(PKG_HID) || defined(TEST_VXD_ENTRY)
static const char mou_desc[] = "PLAT PS/2 Mouse (IntelliMouse Explorer, 5 buttons)";
#endif
static const char mou_loader[] = "PLAT.VXD";

#if !defined(PKG_HID) || defined(TEST_VXD_ENTRY)

#define MOU_REAL 1
#define MOU_STAND_IN 2
#define MOU_CAPTURING 3

static u32 ps2_dns[PS2_BACKUP_NODES];          /* the adopted PS/2 mouse devnodes of this start */
static int ps2_n, ps2_adopt_failed, ps2_restored_stand_in, ps2_stand_ins;
static int ps2_backup_installed(u32 dn);
static int ps2_backup_have_disk(u32 dn, int pre_only);

#define PS2_PRE_REFRESH_LIMIT 5
static unsigned ps2_pre_refreshes;

#endif

static int same_nocase(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a | 0x20) != (*b | 0x20)) return 0;
    return !*a && !*b;
}

#if !defined(PKG_HID) || defined(TEST_VXD_ENTRY)
static u32 reg_get_status(u32 dn, const char *name, char *buf, u32 max, u32 where)
{
    u32 len = max - 1;
    u32 rc;
    memset(buf, 0, max);
    rc = cm_read_registry_value(dn, NULL, name, REG_SZ, buf, &len, where);
    buf[max - 1] = 0;
    return rc;
}

static int reg_get(u32 dn, const char *name, char *buf, u32 max, u32 where)
{
    return reg_get_status(dn, name, buf, max, where) == CR_SUCCESS;
}

static u32 reg_put(u32 dn, const char *name, const char *v, u32 where)
{
    return cm_write_registry_value(dn, NULL, name, REG_SZ, v, (u32)strlen(v) + 1, where);
}

static int mou_save_old(u32 dn, const char *key, const char *value)
{
    char name[32];
    ksnprintf(name, sizeof(name), "PlatOld%s", key);
    return reg_put(dn, name, value, CM_REGISTRY_SOFTWARE) == CR_SUCCESS;
}

/* Preserve the adoption path's defaults for standard values Windows omitted. */
enum { MOU_SAVED = '0', MOU_ABSENT = '1', MOU_SKIPPED = '2' };

static int mou_save(u32 dn, unsigned i, u32 where, const char *def)
{
    const char *key = ps2_value_names[i];
    char value[128];
    u32 r = reg_get_status(dn, key, value, sizeof(value), where);
    if (r == CR_NO_SUCH_VALUE) {
        if (!def) return MOU_ABSENT;
        return mou_save_old(dn, key, def) ? MOU_SAVED : -1;
    }
    if (i > PS2_DEVICE_DESC) {
        const unsigned char *p = (const unsigned char *)value;
        if (r == CR_WRONG_TYPE || r == CR_BUFFER_SMALL) return MOU_SKIPPED;
        if (r == CR_SUCCESS)
            for (; *p; p++)
                if (*p < 32) return MOU_SKIPPED;
    }
    return r == CR_SUCCESS && mou_save_old(dn, key, value) ? MOU_SAVED : -1;
}

static int mou_backup_kind(u32 dn)
{
    char value[16];
    u32 r = reg_get_status(dn, "PlatBackup", value, sizeof(value), CM_REGISTRY_SOFTWARE);
    if (r == CR_NO_SUCH_VALUE) return 0;
    if (r != CR_SUCCESS) return -1;
    if (!strncmp(value, "real", sizeof("real"))) return MOU_REAL;
    if (!strncmp(value, "stand-in", sizeof("stand-in"))) return MOU_STAND_IN;
    if (!strncmp(value, "capturing", sizeof("capturing"))) return MOU_CAPTURING;
    return 0;
}

/* Mask digits record a saved, absent or skipped value (0, 1 or 2).
   A short legacy mask does not cover the optional values. */
static int mou_missing(u32 dn, char *mask)
{
    u32 r = reg_get_status(dn, "PlatOldMissing", mask, PS2_VALUE_COUNT + 2, CM_REGISTRY_SOFTWARE);
    return r == CR_SUCCESS || r == CR_NO_SUCH_VALUE;
}

static int mou_leave_value(int i, const char *mask)
{
    return i > PS2_DEVICE_DESC && (!mask[i] || mask[i] == '2');
}

/* A missing backup selects the default. A failed read can be retried. */
static int mou_old_value(u32 dn, const char *name, const char *def, char *buf, u32 max)
{
    u32 rc = reg_get_status(dn, name, buf, max, CM_REGISTRY_SOFTWARE);
    if (rc != CR_SUCCESS && rc != CR_NO_SUCH_VALUE) return 0;
    if (rc == CR_NO_SUCH_VALUE) strlcpy(buf, def, max);
    return 1;
}

static int mou_old(u32 dn, int i, char *buf, u32 max)
{
    char name[32];
    ksnprintf(name, sizeof(name), "PlatOld%s", ps2_value_names[i]);
    return mou_old_value(dn, name, ps2_default(i), buf, max);
}

static int mou_old_options(u32 dn, char *buf, u32 max)
{
    char present[4] = {0};
    u32 size = sizeof(present) - 1;
    u32 rc = cm_read_registry_value(dn, NULL, "PlatHadOptions", REG_SZ,
                                    present, &size, CM_REGISTRY_SOFTWARE);
    /* Only our exact marker says that a saved string must be restored. */
    if (rc == CR_NO_SUCH_VALUE) return 0;
    if (rc != CR_SUCCESS) return -1;
    if (present[0] != '1' || present[1]) return 0;
    return reg_get(dn, "PlatOldOptions", buf, max, CM_REGISTRY_SOFTWARE) ? 1 : -1;
}

/* PlatAdoptPending    Return  Meaning
   absent, "", "0"     0       Adoption may start (legacy "0" is complete).
   "1"                 1       Adoption staged.
   "2"                 2       Real-value restore cleanup pending.
   "3"                 3       Stand-in restore cleanup pending.
   A read error returns -1 so a partial adoption keeps its backup. */
static int mou_adopt_pending(u32 dn)
{
    char pending[4] = {0};
    u32 len = sizeof(pending) - 1;
    u32 r = cm_read_registry_value(dn, NULL, PS2_ADOPT_MARKER, REG_SZ,
                                   pending, &len, CM_REGISTRY_SOFTWARE);
    if (r == CR_NO_SUCH_VALUE) return 0;
    if (r != CR_SUCCESS) return -1;
    if (ps2_key_is(pending, PS2_ADOPT_RESTORE_REAL)) return 2;
    if (ps2_key_is(pending, PS2_ADOPT_RESTORE_STAND_IN)) return 3;
    return ps2_key_is(pending, PS2_ADOPT_STAGED);
}

/* Stage the originals first. The export must cover a node before we write
   any of its driver values, including a node whose previous adoption failed. */
static int ps2_stage_node(u32 dn)
{
    char buf[64];
    char missing[PS2_VALUE_COUNT + 2] = {0};
    int i, have, have_options = 0, pending, kind;
    u32 len = sizeof(buf) - 1;
    u32 r;
    for (i = 0; i < ps2_n; i++)
        if (ps2_dns[i] == dn) {
            if (!(ps2_stand_ins & (1 << i))) return 0;
            if (!ps2_backup_have_disk(dn, 1)) return -1;
            kind = mou_backup_kind(dn);
            if (kind < 0) return -1;
            if (kind == MOU_REAL) ps2_stand_ins &= ~(1 << i);
            return 0;
        }
    r = cm_read_registry_value(dn, NULL, "DevLoader", REG_SZ, buf, &len, CM_REGISTRY_SOFTWARE);
    if (r == CR_NO_SUCH_VALUE) return 0;  /* Windows offers PLATMOU.INF itself */
    if (r != CR_SUCCESS || ps2_n == (int)ARRAY_SIZE(ps2_dns)) goto failed;
    buf[len < sizeof(buf) ? len : sizeof(buf) - 1] = 0;
    pending = mou_adopt_pending(dn);
    if (pending < 0) goto failed;
    /* Leave restored nodes alone until the uninstaller finishes cleanup. */
    if (pending >= 2) return 0;
    if (!same_nocase(buf, mou_loader)) {
        if (!pending) {
            if (!ps2_backup_installed(dn)) goto failed;
            for (i = 0; i < PS2_VALUE_COUNT; i++) {
                const char *def = i <= PS2_DEVICE_DESC && i != PS2_OPTIONS ? ps2_default(i) : NULL;
                have = mou_save(dn, i,
                                ps2_enum_value(i) ? CM_REGISTRY_HARDWARE : CM_REGISTRY_SOFTWARE, def);
                if (have < 0) goto failed;
                missing[i] = (char)have;
                if (i == PS2_OPTIONS) have_options = have == MOU_SAVED;
            }
            if (reg_put(dn, "PlatHadOptions", have_options ? "1" : "0", CM_REGISTRY_SOFTWARE) != CR_SUCCESS ||
                reg_put(dn, "PlatOldMissing", missing, CM_REGISTRY_SOFTWARE) != CR_SUCCESS ||
                reg_put(dn, "PlatBackup", "real", CM_REGISTRY_SOFTWARE) != CR_SUCCESS ||
                reg_put(dn, PS2_ADOPT_MARKER, PS2_ADOPT_STAGED, CM_REGISTRY_SOFTWARE) != CR_SUCCESS) goto failed;
        }
    } else if (!ps2_backup_have_disk(dn, 0)) goto failed;
    kind = mou_backup_kind(dn);
    if (kind < 0) goto failed;
    if (kind == MOU_STAND_IN) ps2_stand_ins |= 1 << ps2_n;
    ps2_dns[ps2_n++] = dn;
    return 0;

failed:
    return -1;
}

static int ps2_adopt_node(u32 dn)
{
    static const char drvdesc[] = "PLAT 1.3 PS/2 mouse";
    char buf[64], present[4];
    if (!reg_get(dn, "DevLoader", buf, sizeof(buf), CM_REGISTRY_SOFTWARE)) return 0;
    if (same_nocase(buf, mou_loader)) return 1;
    if (!reg_get(dn, "PlatHadOptions", present, sizeof(present), CM_REGISTRY_SOFTWARE) ||
        reg_put(dn, "DriverDesc", drvdesc, CM_REGISTRY_SOFTWARE) != CR_SUCCESS ||
        reg_put(dn, "InfPath", "PLATMOU.INF", CM_REGISTRY_SOFTWARE) != CR_SUCCESS ||
        reg_put(dn, "InfSection", "PLATMOU.PS2", CM_REGISTRY_SOFTWARE) != CR_SUCCESS ||
        reg_put(dn, "DeviceDesc", mou_desc, CM_REGISTRY_HARDWARE) != CR_SUCCESS ||
        (present[0] == '1' &&
         reg_put(dn, "Options", "", CM_REGISTRY_SOFTWARE) != CR_SUCCESS) ||
        reg_put(dn, "DevLoader", mou_loader, CM_REGISTRY_SOFTWARE) != CR_SUCCESS) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: PS/2 mouse devnode %08lx: cannot complete driver adoption\n", dn));
        return 0;
    }
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: PS/2 mouse devnode %08lx: device loader %s -> %s\n", dn, buf, mou_loader));
    return 1;
}

#endif

static int missing_devnode(u32 rc)
{
    return rc == CR_INVALID_DEVNODE || rc == CR_NO_SUCH_DEVNODE;
}

#ifdef PKG_HID
static int walk_devnodes(u32 dn, int depth, int (*fn)(u32), int (*matches)(const char *))
#else
static int ps2_walk_tree(u32 dn, int depth, int (*fn)(u32))
#endif
{
    static char id[200];
    u32 c, rc;
    int n = 0, failed = 0;
    if (depth > 32) return -1;
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    memset(id, 0, sizeof(id));
    rc = cm_get_device_id(dn, id, sizeof(id) - 1, 0);
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
    if (missing_devnode(rc)) return -1;
#else
    if (missing_devnode(rc)) return 0;
#endif
    if (rc != CR_SUCCESS || !id[0]) failed = 1;
#ifdef PKG_HID
    else if (matches(id)) {
#else
    else if (input_kind(id) == 'M') {
#endif
        n = fn(dn);
#ifdef PKG_HID
        if (vxd_serial_system_exit()) return -1;
#endif
        if (n < 0) failed = 1;
    }
    rc = cm_get_child(&c, dn, 0);
#ifdef PKG_HID
    if (vxd_serial_system_exit()) return -1;
#endif
    while (rc == CR_SUCCESS) {
#ifdef PKG_HID
        int r = walk_devnodes(c, depth + 1, fn, matches);
        if (vxd_serial_system_exit()) return -1;
#else
        int r = ps2_walk_tree(c, depth + 1, fn);
#endif
        if (r < 0) failed = 1;
        else n += r;
        rc = cm_get_sibling(&c, c, 0);
#ifdef PKG_HID
        if (vxd_serial_system_exit()) return -1;
#endif
    }
#ifdef PKG_HID
    /* A confirmed loader still blocks a start if another branch disappeared. */
    if (n > 0) return n;
#endif
    return failed || rc != CR_NO_SUCH_DEVNODE ? -1 : n;
}

#ifdef PKG_HID
static int ps2_mouse_id(const char *id)
{
    return input_kind(id) == 'M';
}

#ifdef TEST_VXD_ENTRY
static int ps2_walk_tree(u32 dn, int depth, int (*fn)(u32))
{
    return walk_devnodes(dn, depth, fn, ps2_mouse_id);
}
#endif

static int pnp_plat_loader(u32 dn)
{
    char loader[32] = {0};
    u32 len = sizeof(loader) - 1;
    u32 rc = cm_read_registry_value(dn, NULL, "DevLoader", REG_SZ, loader, &len,
                                    CM_REGISTRY_SOFTWARE);
    if (vxd_serial_system_exit()) return -1;
    if (rc == CR_NO_SUCH_VALUE) return 0;
    if (rc != CR_SUCCESS) return -1;
    return same_nocase(loader, mou_loader);
}

/* PLAT's pnp.c reads its first controller's software Options. Its pnpin.c
   can add options from each PS/2 start. The version service has no options
   word, so check each possible source for /COM1. */
static int plat_read_debug_options(u32 dn, u32 *opts)
{
    char id[200] = {0};
    u32 rc;
    int controller;

    rc = cm_get_device_id(dn, id, sizeof(id) - 1, 0);
    if (vxd_serial_system_exit()) return 0;
    if (rc != CR_SUCCESS || !id[0]) return 0;
    controller = !strncmp(id, "PCI\\", 4) || acpi_i2c_id(id);
    if (controller || input_kind(id)) {
        char options[128] = {0};
        u32 len = sizeof(options) - 1;
        int plat = pnp_plat_loader(dn);

        if (plat <= 0) return plat == 0;
        rc = cm_read_registry_value(dn, NULL, "Options", REG_SZ, options, &len,
                                    CM_REGISTRY_SOFTWARE);
        if (vxd_serial_system_exit()) return 0;
        if (rc == CR_SUCCESS) {
            u32 parsed = 0;
            u16 opts2 = 0;
            hostopt_parse_words(options, &parsed, &opts2);
            *opts |= parsed & OPT_COM1;
        } else if (rc != CR_NO_SUCH_VALUE) return 0;
    }
    return 1;
}

static int plat_debug_options(u32 dn, unsigned depth, u32 *opts)
{
    u32 child, rc;
    int known;

    if (depth > 32 || vxd_serial_system_exit()) return 0;
    known = plat_read_debug_options(dn, opts);
    if (vxd_serial_system_exit()) return 0;
    rc = cm_get_child(&child, dn, 0);
    while (rc == CR_SUCCESS && !vxd_serial_system_exit()) {
        if (!plat_debug_options(child, depth + 1, opts)) known = 0;
        if (vxd_serial_system_exit()) return 0;
        rc = cm_get_sibling(&child, child, 0);
    }
    return !vxd_serial_system_exit() && known && rc == CR_NO_SUCH_DEVNODE;
}

int pnp_plat_debug_options(u32 ini_opts, u32 *opts)
{
    u32 root;

    *opts |= ini_opts & OPT_COM1;
    return !vxd_serial_system_exit() && cm_locate_devnode(&root, NULL, 0) == CR_SUCCESS &&
           !vxd_serial_system_exit() &&
           plat_debug_options(root, 0, opts);
}

static int ps2_foreign_loader(u32 dn)
{
    char loader[64] = {0};
    u32 len = sizeof(loader) - 1;
    u32 rc = cm_read_registry_value(dn, NULL, "DevLoader", REG_SZ, loader, &len,
                                    CM_REGISTRY_SOFTWARE);
    if (vxd_serial_system_exit()) return -1;
    if (rc == CR_NO_SUCH_VALUE) return 0;
    if (rc != CR_SUCCESS) return -1;
    return loader[0] && !same_nocase(loader, "*vmouse") &&
           !same_nocase(loader, "RDCHID.VXD") && !same_nocase(loader, mou_loader);
}

static int devnodes_have_loader(int kind, int (*id_matches)(const char *),
                               int (*loader_matches)(u32))
{
    int i, failed = 0, result;
    u32 root;

    if (vxd_serial_system_exit()) return -1;
    for (i = 0; i < pnp_nnodes; ++i) {
        const struct pnode *p = &pnp_nodes[i];
        if (!p->dn || p->kind != kind || !id_matches(p->id)) continue;
        result = loader_matches(p->dn);
        if (vxd_serial_system_exit()) return -1;
        if (result > 0) return 1;
        if (result < 0) failed = 1;
    }
    if (cm_locate_devnode(&root, NULL, 0) != CR_SUCCESS || vxd_serial_system_exit()) return -1;
    result = walk_devnodes(root, 0, loader_matches, id_matches);
    if (vxd_serial_system_exit()) return -1;
    if (result > 0) return 1;
    return failed ? -1 : result;
}

int pnp_ps2_plat_loader(void)
{
    return devnodes_have_loader(PK_INPUT, ps2_mouse_id, pnp_plat_loader);
}

int pnp_ps2_foreign_loader(void)
{
    return devnodes_have_loader(PK_INPUT, ps2_mouse_id, ps2_foreign_loader);
}

int pnp_smbus_plat_loader(void)
{
    /* CM never sends our VxD a start for a controller that PLAT owns. */
    return devnodes_have_loader(PK_PCI, pnp_smbus_id, pnp_plat_loader);
}
#endif

#if !defined(PKG_HID) || defined(TEST_VXD_ENTRY)
static int ps2_adopt_done, ps2_registry_busy, ps2_attempted, ps2_saved, ps2_backup_dirty;
static u32 ps2_attempt_ms;

int pnp_ps2_adopt_due(u32 now)
{
#ifdef PKG_HID
    /* The RDCHID installer and INF own adoption in a later slice. */
    (void)now;
    return 0;
#else
    return (!ps2_adopt_done || (ps2_stand_ins && ps2_pre_refreshes < PS2_PRE_REFRESH_LIMIT)) &&
           !ps2_registry_busy && !(cb && (cb->opts2 & OPT2_NOPS2)) &&
           (!ps2_attempted || now - ps2_attempt_ms >= 2000);
#endif
}

/* a .REG string: \ and " escaped */
static void reg_esc(char *out, u32 max, const char *s)
{
    u32 n = 0;
    for (; *s && n + 3 < max; s++) {
        if (*s == '\\' || *s == '"') out[n++] = '\\';
        out[n++] = *s;
    }
    out[n] = 0;
}

/* IFS.H Ring0_FileIO operations. */
#define R0_OPENCREATFILE 0xD500
#define R0_READFILE      0xD600
#define R0_WRITEFILE     0xD601
#define R0_CLOSEFILE     0xD700
#define R0_GETFILESIZE   0xD800
#define R0_FILEATTRIBUTES 0x4300
#define R0_RENAMEFILE    0x5600
#define R0_DELETEFILE    0x4100

static int ps2_backup_path(char *out, u32 max, const char *path, const char *ext)
{
    u32 len = (u32)strlen(path);
    if (len < 4 || len >= max || strncmp(path + len - 4, ".REG", 4)) return 0;
    memcpy(out, path, len - 3);
    memcpy(out + len - 3, ext, 4);
    return 1;
}

enum ps2_file_step {
    PS2_OPEN_TEMP, PS2_WRITE_TEMP, PS2_CLOSE_TEMP, PS2_ATTR_PATH, PS2_ATTR_TEMP,
    PS2_DELETE_STALE_BAK, PS2_RENAME_OLD, PS2_RENAME_TEMP, PS2_RENAME_BACK,
    PS2_CHECK_PUBLISH, PS2_DELETE_BAK, PS2_DELETE_TEMP, PS2_FILE_STEPS
};
static u8 ps2_file_logs[PS2_FILE_STEPS], ps2_register_logs[PS2_FILE_STEPS];
static int ps2_paths_logged;
static u32 ps2_write_failures;

static void ps2_log_path(const char *label, const char *path)
{
    /* kprintf has a 200-byte buffer. Preserve the full path on one line. */
    char first[160];
    if (strlen(path) >= sizeof(first)) {
        strlcpy(first, path, sizeof(first));
        kprintf("pnp: PLATPS %s=%s", label, first);
        kprintf("%s\n", path + sizeof(first) - 1);
    } else {
        kprintf("pnp: PLATPS %s=%s\n", label, path);
    }
}

static void ps2_file_failure(enum ps2_file_step step, u32 err, u32 result, u32 want,
                             const char *path, const char *temp, const char *previous)
{
    static const char *const names[PS2_FILE_STEPS] = {
        "open temp", "write", "close", "attr(path)", "attr(temp)",
        "delete stale bak", "rename old->bak", "rename temp->path", "rename bak->path",
        "publish check failed", "delete bak", "delete temp"
    };
    if (ps2_file_logs[step] == 2) return;
    ps2_file_logs[step]++;
    if (step == PS2_WRITE_TEMP)
        kprintf("pnp: PLATPS write err=%lx res=%lx want=%lu\n", err, result, want);
    else
        kprintf("pnp: PLATPS %s err=%lx res=%lx\n", names[step], err, result);
    if (!ps2_paths_logged) {
        ps2_paths_logged = 1;
        ps2_log_path("path", path);
        ps2_log_path("temp", temp);
        ps2_log_path("previous", previous);
    }
}

void pnp_ps2_log_write_failures(void)
{
    if (ps2_write_failures)
        kprintf("pnp: PLATPS.REG write failed %lu times\n", ps2_write_failures);
}

static u32 ps2_file_io(enum ps2_file_step step, u32 func, u32 handle, u32 count,
                      u32 dest, const void *source, u32 *err)
{
    struct ifs_r0_regs regs;
    u32 result = ifs_r0io(func, handle, count, dest, source, NULL, err, &regs);
    if (ps2_register_logs[step] < 2) {
        ps2_register_logs[step]++;
        kprintf("pnp: PLATPS %04lX cf=%lu eax=%lx ecx=%lx\n", func, *err, regs.eax, regs.ecx);
    }
    return result;
}

/* FAT rename requires a free destination. Keep the previous complete export
   in PLATPS.BAK until promotion succeeds, and roll it back on error. */
static int ps2_replace_regfile(const char *path, const char *temp, const char *previous)
{
    u32 err, result;
    int moved = 0;
    result = ps2_file_io(PS2_ATTR_PATH, R0_FILEATTRIBUTES, 0, 0, 0, path, &err);
    if (!err) {
        result = ps2_file_io(PS2_DELETE_STALE_BAK, R0_DELETEFILE, 0, 0, 0, previous, &err);
        if (err && (result & 0xFFFF) != 2)
            ps2_file_failure(PS2_DELETE_STALE_BAK, err, result, 0, path, temp, previous);
        result = ps2_file_io(PS2_RENAME_OLD, R0_RENAMEFILE, 0, 0, (u32)previous, path, &err);
        if (err) {
            ps2_file_failure(PS2_RENAME_OLD, err, result, 0, path, temp, previous);
            return 0;
        }
        moved = 1;
    } else if ((result & 0xFFFF) != 2) {  /* file not found */
        ps2_file_failure(PS2_ATTR_PATH, err, result, 0, path, temp, previous);
        return 0;
    }
    result = ps2_file_io(PS2_RENAME_TEMP, R0_RENAMEFILE, 0, 0, (u32)path, temp, &err);
    if (err) {
        ps2_file_failure(PS2_RENAME_TEMP, err, result, 0, path, temp, previous);
    } else {
        /* GET_ATTRIBUTES reports existence and attributes, with no size. */
        result = ps2_file_io(PS2_CHECK_PUBLISH, R0_FILEATTRIBUTES, 0, 0, 0, path, &err);
        if (err)
            ps2_file_failure(PS2_CHECK_PUBLISH, err, result, 0, path, temp, previous);
    }
    if (err) {
        if (moved) {
            result = ps2_file_io(PS2_RENAME_BACK, R0_RENAMEFILE, 0, 0, (u32)path, previous, &err);
            if (err) ps2_file_failure(PS2_RENAME_BACK, err, result, 0, path, temp, previous);
        }
        return 0;
    }
    result = ps2_file_io(PS2_DELETE_BAK, R0_DELETEFILE, 0, 0, 0, previous, &err);
    if (err && (result & 0xFFFF) != 2)
        ps2_file_failure(PS2_DELETE_BAK, err, result, 0, path, temp, previous);
    return 1;
}

/* Only a vanished devnode can be dropped from the backup. */
static int ps2_export_keys(u32 dn, char *id, u32 idmax, char *key, u32 keymax)
{
    u32 len = keymax - 1, status;
    memset(id, 0, idmax);
    status = cm_get_device_id(dn, id, idmax - 1, 0);
    if (status == CR_SUCCESS && id[0]) {
        memset(key, 0, keymax);
        status = cm_read_registry_value(dn, NULL, "Driver", REG_SZ, key, &len, CM_REGISTRY_HARDWARE);
        if (status == CR_SUCCESS && key[0]) return 1;
        if (missing_devnode(status))
            status = cm_get_device_id(dn, id, idmax - 1, 0);
    }
    return missing_devnode(status) ? 0 : -1;
}

/* Clear the publication marker before changing the saved values. */
static int ps2_backup_installed(u32 dn)
{
    return reg_put(dn, "PlatBackupWritten", "0", CM_REGISTRY_SOFTWARE) == CR_SUCCESS &&
           reg_put(dn, "PlatBackup", "capturing", CM_REGISTRY_SOFTWARE) == CR_SUCCESS;
}

static struct {
    u8 path, attr, keys, open, read, size, incomplete, length, parse, result;
} ps2_read_logs;

static int ps2_backup_log(u8 *count)
{
    if (*count >= 4) return 0;
    ++*count;
    return 1;
}

/* Missing or unmatched exports allow stand-ins. I/O errors leave the node
   retryable. These buffers are used only under ps2_registry_busy. */
static int ps2_read_backup(u32 dn, const char *ext, int recovery, struct ps2_pre_values *v)
{
    static char text[PS2_REG_MAX], path[280], file[280], id[200], driver[64];
    u32 err, close_err, h, size, n = 0, got, max = sizeof(text);
    unsigned logged_reads = 0;
    int path_ok, keys, exact, fallback = -1, log_read, log_result, plat_loader, real;
    path_ok = vxd_ps2_reg_path(path, sizeof(path));
    if (!path_ok || !ps2_backup_path(file, sizeof(file), path, ext)) {
        if (ps2_backup_log(&ps2_read_logs.path))
            kprintf("pnp: PLATPS %s path failed=%s rc=-1\n", ext,
                    path_ok ? "ps2_backup_path" : "vxd_ps2_reg_path");
        return -1;
    }
    got = ifs_r0io(R0_FILEATTRIBUTES, 0, 0, 0, file, NULL, &err, NULL);
    if (ps2_backup_log(&ps2_read_logs.attr))
        kprintf("pnp: PLATPS %s attr got=%lx err=%lx\n", ext, got, err);
    if (err) return (got & 0xFFFF) == 2 ? 0 : -1;
    /* Clear the diagnostic string in case exporting the ID fails before Driver is read. */
    driver[0] = 0;
    keys = ps2_export_keys(dn, id, sizeof(id), driver, sizeof(driver));
    if (ps2_backup_log(&ps2_read_logs.keys)) {
        /* The VxD formatter does not support string precision. */
        char short_id[61], short_driver[61];
        memcpy(short_id, id, sizeof(short_id) - 1);
        memcpy(short_driver, driver, sizeof(short_driver) - 1);
        short_id[60] = short_driver[60] = 0;
        kprintf("pnp: PLATPS %s keys n=%d id=%s driver=%s\n", ext, keys, short_id, short_driver);
    }
    if (keys <= 0) return -1;
    h = ifs_r0io(R0_OPENCREATFILE, 0x0020, 0, 0x01, file, NULL, &err, NULL);
    if (ps2_backup_log(&ps2_read_logs.open))
        kprintf("pnp: PLATPS %s open err=%lx\n", ext, err);
    if (err) return -1;
    /* Win98 SE can report the requested count when a read starts at EOF. */
    size = ifs_r0io(R0_GETFILESIZE, h, 0, 0, NULL, NULL, &err, NULL);
    log_read = ps2_backup_log(&ps2_read_logs.read);
    while (!err && size < max && n < size) {
        u32 want = size - n;
        got = ifs_r0io(R0_READFILE, h, want, n, text + n, NULL, &err, NULL);
        if (log_read && logged_reads < 2) {
            logged_reads++;
            kprintf("pnp: PLATPS %s read off=%lu want=%lu got=%lu err=%lx\n",
                    ext, n, want, got, err);
        }
        if (err || !got || got > want) break;
        n += got;
    }
    ifs_r0io(R0_CLOSEFILE, h, 0, 0, NULL, NULL, &close_err, NULL);
    if (log_read)
        kprintf("pnp: PLATPS %s size=%lu read n=%lu err=%lx close=%lx\n",
                ext, size, n, err, close_err);
    if (err || close_err) return -1;
    if (!size || size >= max) {
        if (ps2_backup_log(&ps2_read_logs.size)) {
            if (!size) kprintf("pnp: PLATPS %s read size == 0\n", ext);
            else kprintf("pnp: PLATPS %s read size >= max (%lu)\n", ext, max);
        }
        return 0;
    }
    if (n != size) {
        if (ps2_backup_log(&ps2_read_logs.incomplete))
            kprintf("pnp: PLATPS %s read stopped at %lu of %lu bytes\n", ext, n, size);
        return -1;
    }
    text[n] = 0;
    if (strlen(text) != n) {
        if (ps2_backup_log(&ps2_read_logs.length))
            kprintf("pnp: PLATPS %s read strlen != n\n", ext);
        return 0;
    }
    exact = ps2_parse(text, driver, id, recovery, v);
    if (!exact) fallback = ps2_parse(text, NULL, id, recovery, v);
    if (ps2_backup_log(&ps2_read_logs.parse))
        kprintf("pnp: PLATPS %s parse exact=%d null=%d\n", ext, exact, fallback);
    if (!exact && !fallback) return 0;
    log_result = ps2_backup_log(&ps2_read_logs.result);
    plat_loader = (!v->stand_in || log_result) && ps2_key_is(v->value[PS2_LOADER], mou_loader);
    real = !v->stand_in && !plat_loader;
    if (log_result)
        kprintf("pnp: PLATPS %s return=%d stand_in=%d plat_loader=%d\n",
                ext, real, (int)v->stand_in, plat_loader);
    return real;
}

static void ps2_log_backup_choice(int real)
{
    static u8 logs;
    if (ps2_backup_log(&logs))
        kprintf("pnp: PLATPS backup choice=%s\n", real ? "real" : "stand-in");
}

static int ps2_backup_have_disk(u32 dn, int pre_only)
{
    static struct ps2_pre_values v;
    static u8 pre_logs, reg_logs, bak_logs;
    char old[128], missing[PS2_VALUE_COUNT + 2] = {0};
    int i, real, from_pre, kind = mou_backup_kind(dn);
    u32 r;
    if (kind < 0) return 0;
    if (kind == MOU_REAL || (kind == MOU_STAND_IN && pre_only &&
                            ps2_pre_refreshes >= PS2_PRE_REFRESH_LIMIT)) return 1;
    real = ps2_read_backup(dn, "PRE", 0, &v);
    if (ps2_backup_log(&pre_logs))
        kprintf("pnp: PLATPS backup kind=%d pre_only=%d real=%d ext=PRE\n", kind, pre_only, real);
    if (real < 0) return 0;
    from_pre = real;
    if (!real && kind == MOU_STAND_IN && pre_only) {
        ps2_log_backup_choice(0);
        return 1;
    }
    if (!real && !kind) {
        /* Adopted by an older VxD with real values already saved. */
        r = reg_get_status(dn, "PlatOldDevLoader", old, sizeof(old), CM_REGISTRY_SOFTWARE);
        if (r != CR_SUCCESS && r != CR_NO_SUCH_VALUE) return 0;
        if (r == CR_SUCCESS && old[0] && !ps2_key_is(old, mou_loader)) {
            ps2_log_backup_choice(1);
            return reg_put(dn, "PlatBackup", "real", CM_REGISTRY_SOFTWARE) == CR_SUCCESS;
        }
    }
    if (!real) {
        real = ps2_read_backup(dn, "REG", 1, &v);
        if (ps2_backup_log(&reg_logs))
            kprintf("pnp: PLATPS backup kind=%d pre_only=%d real=%d ext=REG\n", kind, pre_only, real);
    }
    if (!real) {
        real = ps2_read_backup(dn, "BAK", 1, &v);
        if (ps2_backup_log(&bak_logs))
            kprintf("pnp: PLATPS backup kind=%d pre_only=%d real=%d ext=BAK\n", kind, pre_only, real);
    }
    if (!real && kind == MOU_STAND_IN) {
        ps2_log_backup_choice(0);
        return 1;
    }
    if (real < 0 || !ps2_backup_installed(dn)) return 0;
    if (real) ps2_backup_dirty = 1;
    for (i = 0; i < PS2_VALUE_COUNT; i++) {
        if (real) {
            unsigned bit = 1U << i;
            if ((v.skipped & bit) ||
                (i > PS2_DEVICE_DESC && !from_pre && !((v.present | v.missing) & bit)))
                missing[i] = '2';
            else missing[i] = (v.present & bit) ? '0' : '1';
            if (missing[i] == '0' && !mou_save_old(dn, ps2_value_names[i], v.value[i])) return 0;
        } else {
            int have = MOU_ABSENT;
            /* Have Disk keeps these three values in the driver key. */
            if (i >= PS2_MOUSE_DRIVER && i <= PS2_COM_INFO)
                have = mou_save(dn, i, CM_REGISTRY_SOFTWARE, NULL);
            if (have < 0) return 0;
            if (i <= PS2_DEVICE_DESC && i != PS2_OPTIONS) {
                if (!mou_save_old(dn, ps2_value_names[i], ps2_default(i))) return 0;
                have = MOU_SAVED;
            }
            missing[i] = (char)have;
        }
    }
    ps2_log_backup_choice(real);
    return reg_put(dn, "PlatOldMissing", missing, CM_REGISTRY_SOFTWARE) == CR_SUCCESS &&
           reg_put(dn, "PlatHadOptions", missing[PS2_OPTIONS] == '0' ? "1" : "0",
                   CM_REGISTRY_SOFTWARE) == CR_SUCCESS &&
           reg_put(dn, "PlatBackup", real ? "real" : "stand-in", CM_REGISTRY_SOFTWARE) == CR_SUCCESS;
}

static int ps2_published(u32 dn)
{
    char mark[4];
    u32 status = reg_get_status(dn, "PlatBackupWritten", mark, sizeof(mark), CM_REGISTRY_SOFTWARE);
    if (status == CR_NO_SUCH_VALUE) return 0;
    if (status != CR_SUCCESS) return -1;
    return !strncmp(mark, "1", sizeof("1"));
}

static int ps2_file_covers_staged(void)
{
    char path[280];
    u32 err, result;
    int k, marked;
    if (!ps2_n) return 0;
    for (k = 0; k < ps2_n; k++) {
        marked = ps2_published(ps2_dns[k]);
        if (marked <= 0) return marked;
    }
    if (!vxd_ps2_reg_path(path, sizeof(path))) return -1;
    result = ifs_r0io(R0_FILEATTRIBUTES, 0, 0, 0, path, NULL, &err, NULL);
    if (!err) return 1;
    return (result & 0xFFFF) == 2 ? 0 : -1;
}

static void ps2_unstage(int k)
{
    int lower = (1 << k) - 1, bit = 1 << k;
    if (ps2_saved & bit) ps2_backup_dirty = 1;
    ps2_stand_ins = (ps2_stand_ins & lower) | ((ps2_stand_ins >> 1) & ~lower);
    ps2_saved = (ps2_saved & lower) | ((ps2_saved >> 1) & ~lower);
    ps2_n--;
    for (; k < ps2_n; k++) ps2_dns[k] = ps2_dns[k + 1];
}

static void ps2_write_value(char *text, u32 max, const char *name, const char *v)
{
    char escaped[260];
    strlcat(text, "\"", max);
    strlcat(text, name, max);
    reg_esc(escaped, sizeof(escaped), v);
    strlcat(text, "\"=\"", max);
    strlcat(text, escaped, max);
    strlcat(text, "\"\r\n", max);
}

static int ps2_saved_value(u32 dn, int i, char *value, u32 max)
{
    if (i == PS2_OPTIONS) return mou_old_options(dn, value, max);
    return mou_old(dn, i, value, max) ? 1 : -1;
}

static void ps2_write_section(char *text, u32 max, const char *root, const char *key,
                              const char *suffix)
{
    strlcat(text, "\r\n[", max);
    strlcat(text, root, max);
    strlcat(text, key, max);
    strlcat(text, suffix, max);
    strlcat(text, "]\r\n", max);
}

/* SYSTEM\PLATPS.REG holds the original values for all staged live nodes. */
static int ps2_write_regfile(void)
{
    static char text[PS2_REG_MAX];
    const u32 max = sizeof(text);
    char path[280], temp[280], previous[280], v[128], key[64], id[200], missing[PS2_VALUE_COUNT + 2];
    u32 err, close_err, h, len, written, result;
    int k = 0, i, section;
    if (!vxd_ps2_reg_path(path, sizeof(path)) ||
        !ps2_backup_path(temp, sizeof(temp), path, "TMP") ||
        !ps2_backup_path(previous, sizeof(previous), path, "BAK")) return 0;
    strlcpy(text, "REGEDIT4\r\n", max);
    while (k < ps2_n) {
        u32 dn = ps2_dns[k], start = (u32)strlen(text);
        int kind, values_ok, keys = ps2_export_keys(dn, id, sizeof(id), key, sizeof(key));
        if (keys < 0) return 0;
        if (!keys) {
            ps2_unstage(k);
            continue;
        }
        kind = mou_backup_kind(dn);
        values_ok = kind >= 0 && kind != MOU_CAPTURING && mou_missing(dn, missing);
        if (!values_ok) return 0;
        for (section = 0; section < 2; section++) {
            ps2_write_section(text, max, section ? PS2_ENUM_KEY : PS2_CLASS_KEY,
                              section ? id : key, "");
            for (i = 0; i < PS2_VALUE_COUNT; i++) {
                int have;
                if (ps2_enum_value(i) != section || mou_leave_value(i, missing)) continue;
                have = missing[i] == '1' ? 0 : ps2_saved_value(dn, i, v, sizeof(v));
                if (have < 0) values_ok = 0;
                else ps2_write_value(text, max, ps2_value_names[i], have ? v : ps2_default(i));
            }
            if (!section && kind == MOU_STAND_IN) {
                ps2_write_section(text, max, PS2_CLASS_KEY, key, PS2_BACKUP_META);
                ps2_write_value(text, max, "PlatBackup", "stand-in");
            }
        }
        /* A CONFIG callback can invalidate a node while its values are read. */
        keys = ps2_export_keys(dn, id, sizeof(id), key, sizeof(key));
        if (!keys) {
            text[start] = 0;
            ps2_unstage(k);
            continue;
        }
        if (keys < 0 || !values_ok) return 0;
        k++;
    }
    if (!ps2_n) {
        ps2_backup_dirty = 0;          /* retain the previous complete export */
        return 0;
    }
    len = (u32)strlen(text);
    if (len == max - 1) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: registry backup is too large\n"));
        return 0;
    }
    /* create or replace, read / write, deny write */
    h = ps2_file_io(PS2_OPEN_TEMP, R0_OPENCREATFILE, 0x0022, 0, 0x12, temp, &err);
    if (!err) {
        written = ps2_file_io(PS2_WRITE_TEMP, R0_WRITEFILE, h, len, 0, text, &err);
        result = ps2_file_io(PS2_CLOSE_TEMP, R0_CLOSEFILE, h, 0, 0, NULL, &close_err);
        if (err || written != len)
            ps2_file_failure(PS2_WRITE_TEMP, err, written, len, path, temp, previous);
        if (close_err)
            ps2_file_failure(PS2_CLOSE_TEMP, close_err, result, 0, path, temp, previous);
        if (!err && written == len && !close_err && ps2_replace_regfile(path, temp, previous)) {
            HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: %s written\n", path));
            ps2_saved = (1 << ps2_n) - 1;
            ps2_backup_dirty = 0;
            return 1;
        }
    } else {
        ps2_file_failure(PS2_OPEN_TEMP, err, h, 0, path, temp, previous);
        /* Clear attributes on a stale temporary file so deletion can retry. */
        result = ps2_file_io(PS2_ATTR_TEMP, R0_FILEATTRIBUTES | 1, 0, 0, 0, temp, &err);
        if (err && (result & 0xFFFF) != 2)
            ps2_file_failure(PS2_ATTR_TEMP, err, result, 0, path, temp, previous);
    }
    result = ps2_file_io(PS2_DELETE_TEMP, R0_DELETEFILE, 0, 0, 0, temp, &err);
    if (err && (result & 0xFFFF) != 2)
        ps2_file_failure(PS2_DELETE_TEMP, err, result, 0, path, temp, previous);
    if (++ps2_write_failures <= 3) HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER "pnp: cannot write %s\n", path));
    return 0;
}

static void ps2_prune_staged(void)
{
    char id[128], key[64];
    int k = 0;
    while (k < ps2_n) {
        int keys = ps2_export_keys(ps2_dns[k], id, sizeof(id), key, sizeof(key));
        if (!keys) ps2_unstage(k);
        else {
            if (keys < 0) ps2_adopt_failed = 1;
            k++;
        }
    }
}

void pnp_ps2_regfile(void)
{
    u32 root, now = plat_ms(), f = irq_save();
    int selected, k, published = 0, pruned, covered = 0;
    int refresh, had_stand_ins;
    if (!pnp_ps2_adopt_due(now)) {
        irq_restore(f);
        return;
    }
    ps2_attempt_ms = now;
    ps2_attempted = 1;
    ps2_registry_busy = 1;
    refresh = ps2_adopt_done;
    had_stand_ins = ps2_stand_ins;
    irq_restore(f);
    selected = refresh ? 1 : vxd_platmou_selected();
    if (!selected) {
        ps2_adopt_done = 1;
        ps2_stand_ins = 0;
    }
    if (selected > 0 && (refresh || cm_locate_devnode(&root, NULL, 0) == CR_SUCCESS)) {
        ps2_adopt_failed = 0;
        if (refresh) {
            for (k = 0; k < ps2_n; k++)
                if ((ps2_stand_ins & (1 << k)) && ps2_stage_node(ps2_dns[k]) < 0)
                    ps2_adopt_failed = 1;
        } else {
            ps2_adopt_failed = ps2_walk_tree(root, 0, ps2_stage_node) < 0;
        }
        pruned = ps2_n;
        ps2_prune_staged();
        pruned = pruned != ps2_n;
        if (!ps2_backup_dirty && !ps2_saved) {
            covered = ps2_file_covers_staged();
            if (covered > 0) ps2_saved = (1 << ps2_n) - 1;
        }
        if (!covered && (ps2_backup_dirty || ps2_saved != (1 << ps2_n) - 1))
            published = ps2_write_regfile();
        for (k = 0; k < ps2_n; k++) {
            u32 dn = ps2_dns[k];
            if (!(ps2_saved & (1 << k))) continue;
            if ((covered <= 0 && ps2_published(dn) != 1 &&
                 reg_put(dn, "PlatBackupWritten", "1", CM_REGISTRY_SOFTWARE) != CR_SUCCESS) ||
                !ps2_adopt_node(dn)) ps2_adopt_failed = 1;
        }
        ps2_adopt_done = (ps2_n || pruned || published) && !ps2_backup_dirty &&
                         ps2_saved == (1 << ps2_n) - 1 && !ps2_adopt_failed;
    }
    if (had_stand_ins && ps2_pre_refreshes < PS2_PRE_REFRESH_LIMIT) ps2_pre_refreshes++;
    ps2_registry_busy = 0;
}

extern u32 __cdecl vmm_reg_open(u32 key, const char *sub, u32 *out);
extern u32 __cdecl vmm_reg_close(u32 key);
extern u32 __cdecl vmm_reg_delete_value(u32 key, const char *name);

static int ps2_open_node_key(u32 dn, int hardware, u32 *key)
{
    char id[200], driver[64], path[240];
    if (ps2_export_keys(dn, id, sizeof(id), driver, sizeof(driver)) <= 0) return 0;
    if (hardware) ksnprintf(path, sizeof(path), "Enum\\%s", id);
    else ksnprintf(path, sizeof(path), "System\\CurrentControlSet\\Services\\Class\\%s", driver);
    return !vmm_reg_open(0x80000002UL, path, key);   /* HKEY_LOCAL_MACHINE */
}

static int ps2_delete_value(u32 key, const char *name)
{
    u32 rc = vmm_reg_delete_value(key, name);
    return !rc || rc == 2;
}

static int ps2_remove_value(u32 dn, int i)
{
    u32 key;
    int ok;
    if (!ps2_open_node_key(dn, ps2_enum_value(i), &key)) return 0;
    ok = ps2_delete_value(key, ps2_value_names[i]);
    vmm_reg_close(key);
    return ok;
}

static int ps2_clear_backup(u32 dn)
{
    unsigned i;
    char name[32];
    u32 key;
    int ok;
    if (!ps2_open_node_key(dn, 0, &key)) return 0;
    ok = ps2_delete_value(key, "PlatBackup") &&
         ps2_delete_value(key, "PlatBackupWritten") &&
         ps2_delete_value(key, "PlatOldMissing") &&
         ps2_delete_value(key, "PlatHadOptions");
    for (i = 0; ok && i < PS2_VALUE_COUNT; i++) {
        ksnprintf(name, sizeof(name), "PlatOld%s", ps2_value_names[i]);
        ok = ps2_delete_value(key, name);
    }
    /* Keep the marker until all the other bookkeeping is gone. */
    if (ok) ok = ps2_delete_value(key, PS2_ADOPT_MARKER);
    vmm_reg_close(key);
    return ok;
}

/* PLATUNIN in a DOS box: Windows' values back on the PS/2 mouse devnodes PLAT took */
static int ps2_restore_node(u32 dn)
{
    char buf[64], v[128], missing[PS2_VALUE_COUNT + 2];
    u32 rc = reg_get_status(dn, "DevLoader", buf, sizeof(buf), CM_REGISTRY_SOFTWARE);
    int j, kind, pending, have;
    if (rc != CR_SUCCESS && rc != CR_NO_SUCH_VALUE) return -1;
    pending = mou_adopt_pending(dn);
    if (pending < 0) return -1;
    if (pending >= 2 && !same_nocase(buf, mou_loader)) {
        if (!buf[0]) return -1;
        kind = pending == 3 ? MOU_STAND_IN : MOU_REAL;
        goto cleanup;
    }
    if (!pending && !same_nocase(buf, mou_loader)) {
        if (!buf[0]) {
            for (j = 0; j < ps2_n; j++)
                if (ps2_dns[j] == dn) return -1;
        }
        return 0;
    }
    if (same_nocase(buf, mou_loader) && !ps2_backup_have_disk(dn, 0)) return -1;
    kind = mou_backup_kind(dn);
    if (kind < 0 || kind == MOU_CAPTURING || !mou_missing(dn, missing)) return -1;
    /* Keep the pending marker through the loader write so a partial restore
       can retry even if it has already replaced the loader. */
    if ((!pending && reg_put(dn, PS2_ADOPT_MARKER, PS2_ADOPT_STAGED, CM_REGISTRY_SOFTWARE) != CR_SUCCESS) ||
        reg_put(dn, "PlatBackupWritten", "0", CM_REGISTRY_SOFTWARE) != CR_SUCCESS) return -1;
    for (j = 1; j <= PS2_VALUE_COUNT; j++) {
        int i = j % PS2_VALUE_COUNT;   /* restore the loader last */
        u32 where = ps2_enum_value(i) ? CM_REGISTRY_HARDWARE : CM_REGISTRY_SOFTWARE;
        if (mou_leave_value(i, missing)) continue;
        if (missing[i] == '1') {
            if (i == PS2_LOADER || !ps2_remove_value(dn, i)) return -1;
            continue;
        }
        have = ps2_saved_value(dn, i, v, sizeof(v));
        if (i == PS2_LOADER && (have != 1 || !v[0] || same_nocase(v, mou_loader))) return -1;
        if (have < 0 || (have && reg_put(dn, ps2_value_names[i], v, where) != CR_SUCCESS)) return -1;
    }
    if (reg_put(dn, PS2_ADOPT_MARKER,
                kind == MOU_STAND_IN ? PS2_ADOPT_RESTORE_STAND_IN : PS2_ADOPT_RESTORE_REAL,
                CM_REGISTRY_SOFTWARE) != CR_SUCCESS) return -1;
cleanup:
    if (!ps2_clear_backup(dn)) return -1;
    HID_LOG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER "pnp: PS/2 mouse devnode %08lx: mouse driver restored\n", dn));
    if (kind == MOU_STAND_IN) ps2_restored_stand_in = 1;
    return 1;
}

int pnp_ps2_restore(void)
{
    u32 root, f = irq_save();
    int result = -1;
    if (ps2_registry_busy) {
        irq_restore(f);
        return -1;
    }
    ps2_registry_busy = 1;
    irq_restore(f);
    if (cm_locate_devnode(&root, NULL, 0) == CR_SUCCESS) {
        ps2_adopt_done = 1;
        ps2_stand_ins = 0;
        result = ps2_walk_tree(root, 0, ps2_restore_node);
        if (result >= 0 && ps2_restored_stand_in) {
            result |= PS2_RESTORE_STAND_IN;
            ps2_restored_stand_in = 0;
        }
    }
    ps2_registry_busy = 0;
    return result;
}

#else
int pnp_ps2_adopt_due(u32 now) { (void)now; return 0; }
void pnp_ps2_regfile(void) {}
void pnp_ps2_log_write_failures(void) {}
#endif

void pkg_sync(void)
{
    /* This package has no children to enumerate. */
}
