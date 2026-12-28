/* pnpint.h - Windows 95/98/ME Plug and Play inside the VxD: the generic part (pnp.c: devnode
   table, Configuration Manager callbacks, child devnodes) and the package part (pnpin.c:
   which devnodes are ours, the PS/2 keyboard and mouse). */
#ifndef PNPINT_H
#define PNPINT_H
#include "vxd.h"
#include "vxdhost.h"

#define PK_PCI      1           /* PCI function: controller (DevLoader = this VxD) */
#define PK_CHILD    2           /* child devnode served by this VxD (DevLoader = this VxD) */
#define PK_LEGACY   4           /* devnode of another enumerator (BIOS / ACPI) we drive */
#define PK_INPUT    5           /* PS/2 keyboard or mouse of another enumerator, no children */

#define PK_ACPI_I2C 6           /* firmware-managed controller: no resources owned by this devnode */

#define MAXNODE 64

struct pnode {
    u32 dn;
    u32 parent;                 /* devnode of the parent (children) */
    u32 bdf;                    /* PCI function (PK_PCI); package key otherwise */
    u8 kind, started, registered, gone;
    u16 usbid;                  /* child devnode id of a package child (0 without one) */
    u16 seen;                   /* child still present in the last scan */
    u32 laststatus;
    u32 key;                    /* package key of a child */
    u8 state;                   /* package state of a child */
    u8 mm;                      /* loaded by MMDEVLDR.VXD (DevLoader) */
    u8 retry_pci;               /* failed refresh/start, still enabled (PCI only) */
    u8 apm_parked;              /* PCI owner was retired for a power transition */
    u16 smb_port;               /* validated i801 I/O base, zero without a grant */
    u8 i801;
    u8 core_pending;            /* input node waiting for static core startup */
    u32 window;                 /* BAR0 when this PCI I2C devnode started */
    char id[96];
};
extern struct pnode pnp_nodes[MAXNODE];
extern int pnp_nnodes;

struct pnode *pnp_node_by_dn(u32 dn);
struct pnode *pnp_node_by_bdf(u32 bdf);                 /* started or not, PK_PCI */
/* Static Windows 98/Me core startup is reserved for the Appy batch. */
int vxd_deferred_boot(void);
int vxd_static_start_pending(void);
int vxd_pnp_start_gate(int *tries); /* -1: teardown, 0: ready, 1: wait */
void vxd_pm_start_complete(int core_started);
void pnp_queue_boot_start(void);
#ifdef PKG_HID
int pnp_has_start_owner(void);
#endif
int pnp_queue_core_start(struct pnode *p);
void pnp_cancel_core_start(struct pnode *p);
void pnp_close_start_admission(void);
int pnp_ps2_adopt_due(u32 now);
void pnp_ps2_regfile(void);                             /* pnpin.c: SYSTEM\PLATPS.REG */
void pnp_ps2_log_write_failures(void);
/* Restore returns the count with this flag if stand-ins were restored. */
#define PS2_RESTORE_STAND_IN 0x10000
int pnp_ps2_restore(void);
int vxd_ps2_reg_path(char *path, u32 max);
struct pnode *pnp_node_alloc(void);
u32 pnp_hexval(const char *s, int n);
const char *pnp_findstr(const char *s, const char *key);
/* a child devnode under 'parent' (created now or kept when it exists): hardware and
   compatible ids comma separated, desc may be NULL */
struct pnode *pnp_child(struct pnode *parent, const char *id, const char *hwids, const char *compat,
                        const char *desc, u8 kind, u32 key);
struct pnode *pnp_child_by_key(u8 kind, u32 key);        /* an existing child, marked seen */
void pnp_set_desc(u32 dn, const char *desc);             /* DeviceDesc of the hardware key */

/* package hooks */
void pkg_complete_core_start(struct pnode *p);
int pkg_devnode_kind(const char *id);   /* PK_* for a devnode this package serves, 0 not ours */
int pkg_enumerates(void);               /* the PCI devnodes are enumerators of children */
void pkg_sync(void);                    /* call pnp_child() for every child that exists now */
const char *pkg_desc(u32 bdf);          /* Device Manager name of a controller, NULL: the INF's */
#ifdef PKG_HID
int pkg_ps2_apm(struct pnode *p, int action);
#endif
int pkg_child_config(struct pnode *p, u32 func);   /* CONFIG_* of a PK_CHILD / PK_LEGACY / PK_INPUT devnode */

#ifdef PKG_HID
#include "coexist.h"
/* Loader probes return 1 for a match, 0 for a complete miss, -1 for an incomplete check. */
int pnp_ps2_plat_loader(void);
int pnp_ps2_foreign_loader(void);
int pnp_smbus_plat_loader(void);
int pnp_smbus_id(const char *id);
int pnp_plat_debug_options(u32 ini_opts, u32 *opts);
#endif

#endif
