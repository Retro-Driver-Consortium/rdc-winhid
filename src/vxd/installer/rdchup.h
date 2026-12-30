/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHUP_H
#define RDCHUP_H

struct rdchup_text {
    const char *data;
    unsigned length;
};

struct rdchup_version {
    unsigned long high, low; /* dwFileVersionMS and dwFileVersionLS */
};

enum rdchup_node_kind {
    RDCHUP_PS2_MOUSE, RDCHUP_SMBUS, RDCHUP_OTHER
};

/* The value in an SMBus controller's Enum key from before a removal clears
   its binding until the saved original is seen bound again. */
#define RDCHUP_HANDBACK "RdcHandBack"

enum rdchup_smbus_state {
    RDCHUP_SMBUS_UNKNOWN, RDCHUP_SMBUS_UNBOUND, RDCHUP_SMBUS_BOUND
};

struct rdchup_smbus_binding {
    const char *instance;
    enum rdchup_smbus_state state;
    /* Absent in the explicit unbound state. A bound state needs inf; driver
       (the DevLoader) is absent when the INF binds with no loader. */
    const char *inf, *driver;
};

struct rdchup_node {
    enum rdchup_node_kind kind;
    const char *devloader; /* Live DevLoader, or NULL if absent. */
    const char *ps2_instance; /* PS/2 device ID relative to HKLM\Enum. */
    const char *ps2_driver; /* Live Enum Driver, unescaped, or NULL if absent. */
    struct rdchup_smbus_binding smbus; /* SMBus instance and observed binding. */
    int handback;              /* SMBus: marked RDCHUP_HANDBACK */
    const char *class_driver; /* Live Enum Driver for any kind, or NULL if absent. */
};

/* A complete REGEDIT4 pair saved separately under its Enum instance ID. */
struct rdchup_ps2_backup {
    const char *instance;
    struct rdchup_text contents;
};

struct rdchup_registry {
    void *context;
    /* Enumerate all PS/2 instances matching the mouse IDs from RDCMOU.INF,
       and SMBus nodes matching PCI\CC_0C05. Report other live Enum instances as RDCHUP_OTHER
       so their class keys are protected too. Supply every live Enum Driver
       unescaped in class_driver (ps2_driver also accepted for PS/2).
       Repeated enumeration must use the same snapshot during planning.
       DevLoader, instance and Driver strings must remain valid through apply.
       Return 1 for a node, 0 at end, -1 on error. */
    int (*node)(void *, unsigned, struct rdchup_node *);
    /* Export the named Windows PS/2 instance's Enum and class sections
       and their descendants, including its Enum Driver. Verify its observed
       DevLoader and Driver still match before exporting. Keep each export
       valid through apply.
       Return 1 for an export, 0 if no node, -1 on error. */
    int (*export_ps2)(void *, const struct rdchup_node *, struct rdchup_text *);
};

enum rdchup_backup_slot { RDCHUP_REG, RDCHUP_BAK, RDCHUP_PRE, RDCHUP_BACKUPS };

struct rdchup_input {
    const char *system_ini; /* NUL-terminated */
    const char *win_ini; /* NUL-terminated, NULL if unreadable */
    const char *system_directory; /* Windows system directory for startup paths. */
    int platform_present; /* The platform package is installed. */
    struct rdchup_version platform;
    struct rdchup_registry registry;
    /* Load original snapshots for the current PS/2 devnode(s). A missing
       snapshot has a NULL data pointer. The caller screens stale or stand-in
       files using the existing PS/2 export rules before passing them here.
       If the Enum Driver value is missing, the planner can identify the
       class section from the live Driver or an unambiguous saved pair. */
    struct rdchup_text rdchps[RDCHUP_BACKUPS];
    /* Additional original pairs, looked up by case-insensitive instance ID
       when the selected legacy snapshot has no Enum section for that ID. */
    const struct rdchup_ps2_backup *ps2_backup;
    unsigned ps2_backup_count;
    const struct rdchup_smbus_binding *smbus_backup;
    unsigned smbus_backup_count;
    int vxd_only; /* Install only. Plan the VxD alone, as with a foreign mouse driver but with no message. */
    int hid_mouse; /* On 98 and Me. Install: a device of this run gives its pointer through Windows'
                      HID mouse driver. Uninstall: Windows has that driver. */
    int remove_settings; /* Uninstall only. Zero keeps settings and still removes Diagnostics. */
};

enum rdchup_ini_op { RDCHUP_SET, RDCHUP_DELETE, RDCHUP_RESTORE_LINE };

struct rdchup_ini_edit {
    const char *section, *key;
    enum rdchup_ini_op op;
    struct rdchup_text text;
};

enum rdchup_result { RDCHUP_OK, RDCHUP_BACKUP_ERROR, RDCHUP_READ_ERROR,
                     RDCHUP_REFUSE_OLD_PLATFORM };

#define RDCHUP_MAX_SMBUS 32
#define RDCHUP_MAX_PS2 32

/* NULL-terminated value names relative to the live class and Enum keys. */
struct rdchup_registry_deletes {
    const char *class_values[8], *enum_values[6];
};

struct rdchup_ps2_restore {
    const char *instance;
    /* Each view contains one complete REGEDIT4 key section with its heading.
       To import these views, give the pair its own REGEDIT4 header. */
    struct rdchup_text enum_section, class_section;
    struct rdchup_text class_key; /* Saved name relative to Services\Class. */
    struct rdchup_text export_text; /* Validated source for the subkey iterator. */
    const char *replace_enum_subkey; /* Live tree below the Enum instance to delete before import. */
    int allocate_class; /* Bind or restore to a new Mouse class instance. */
    struct rdchup_registry_deletes deletes; /* Uninstall, live keys only. */
    const char *destination_class_values[8]; /* Omitted values at the import destination. */
    /* Install only. Insert this unescaped class name as a REGEDIT4 string
       value named Driver just after the saved Enum heading, if present. */
    struct rdchup_text driver_to_save;
    int save_pair; /* Install only. Add a separate original for this instance. */
};

struct rdchup_ps2_subkey {
    struct rdchup_text relative; /* Name below the Enum or class instance. */
    struct rdchup_text section; /* Complete REGEDIT4 section. */
    int in_class; /* Zero for a descendant of the Enum instance. */
};

/* Start with offset zero for each backup or restore. Returns 1 for each
   saved descendant in export order or 0 at end. */
int rdchup_ps2_next_subkey(const struct rdchup_ps2_restore *, unsigned *offset,
                           struct rdchup_ps2_subkey *);

struct rdchup_smbus_target {
    const char *instance, *live_class;
    int allocate_class; /* Bind or rebind to a fresh class instance. */
};

struct rdchup_plan {
    /* Apply backups before INI/devnode changes. Publish the plan as a unit
       and retain the backups until restore succeeds. All views borrow from
       input, callbacks, constants or this plan. Keep them alive until applied. */
    unsigned edit_count;
    struct rdchup_ini_edit edits[12];
    /* Install with mouse_inf binds only these instances. Replan if their
       DevLoader or live Driver changes before apply. For save_pair, stage
       a REGEDIT4 document with this Enum/class pair and its descendants.
       Insert driver_to_save into its Enum section if present. Merge by
       instance ID into the saved set, preserving all other records and
       keeping class sections separate even if their key names match. Replan if the backup
       set changed before publication. For other entries with driver_to_save,
       insert Driver in the selected RDCHPS file (planned copy or existing).
       Publish these backups before changing INI or binding any devnodes.
       Before applying either bus plan, recheck live Enum Driver references
       and replan if ownership or class sharing changed. Reserve fresh class
       destinations before making any changes, skipping all existing keys,
       live Driver references and destinations needed by the plan.
       On PS/2 install, allocate_class requires a fresh Mouse key for the
       INF to bind to. On uninstall, replace the saved class heading and
       Enum Driver with the fresh destination before importing. Keep the
       backup intact. Rewrite all saved class descendant headings to use
       the same destination. Only while DevLoader is RDCHID.VXD, delete the
       listed values and recursively delete replace_enum_subkey if set.
       This clears RDCMOU.INF's LogConfig even when the backup has no such
       subkey. Import any saved LogConfig sections with the rest of the pair.
       A shared live class has no class deletions.
       Finish the live cleanup before importing the pairs. If the live class
       is also the destination, do its class cleanup at import time only.
       Immediately before each import, delete destination_class_values from
       the resolved destination (class_key or the reserved fresh key), after
       rechecking that no other instance uses it. A missing key or value
       needs no deletion. Apply these changes as a unit and roll them back
       on failure. REGEDIT4 merges values into existing keys. */
    struct rdchup_ps2_restore ps2[RDCHUP_MAX_PS2];
    unsigned ps2_count;
    const char *ps2_backup_name; /* Legacy RDCHPS file to update when adding Driver. */
    /* Apply RDCSMBD.INF [RDC.StaticInstall] independently of devnode
       binding. With a foreign mouse driver this is the only install action. */
    int install_vxd;
    const char *mouse_inf, *smbus_inf, *smbus_id;
    /* NULL or a NULL-terminated list of package filenames. Copy from the
       package into the Windows system directory after saving backups and
       before any SYSTEM.INI or WIN.INI edits. When mouse_inf is set, apply
       its CopyFiles before either INI names the files.
       On uninstall remove these files from the system directory after the
       INI edits and binding restores succeed. Missing files are already
       removed. Defer deletion until reboot if Windows has a file open. */
    const char *const *copy_system_files;
    const char *const *remove_system_files;
    /* On install append these originals by instance ID to the saved set
       before rebinding, preserving each earlier binding. Apply smbus_inf
       only to the listed targets, even if their originals were saved on an
       earlier install. A target has no DevLoader (a PLAT.VXD binding is refused
       before planning). An RDCHID.VXD instance keeps its binding. On a reduced platform
       with no saved original, save it as unbound without rebinding it.
       Compare DevLoader names without regard to case. For allocate_class,
       direct the INF to a fresh class key and update only the target
       instance's Enum Driver.
       On uninstall smbus_targets[i] corresponds to smbus[i]. Recheck
       ownership as for PS/2. Delete the listed live class and Enum values
       before rebinding with the saved INF and driver. A shared live class
       has no class deletions. An unbound original or an obsolete saved platform binding needs only
       the listed deletions for redetection. RDCSMBD.INF writes no device subkeys. Keep
       hardware identification values.
       For both buses, a missing value is already deleted. Treat each
       SMBus instance's deletions and restore as a unit. If apply fails
       partway, roll back the instance so a retry can still recognise RDCHID
       ownership. Remove the VxD registration and files only after the
       restores succeed. */
    struct rdchup_smbus_binding smbus[RDCHUP_MAX_SMBUS];
    struct rdchup_registry_deletes smbus_delete[RDCHUP_MAX_SMBUS];
    unsigned smbus_count;
    struct rdchup_smbus_target smbus_targets[RDCHUP_MAX_SMBUS];
    unsigned smbus_target_count;
    /* HKLM subkeys. If both are requested, the adapter removes Diagnostics
       before removing its parent WinHid settings key. */
    const char *remove_diagnostics_key, *remove_settings_key;
    const char *remove_vxd_key;
    const char *message;
    struct rdchup_text message_mouse; /* Length-delimited argument for the %s in message. */
    /* Publish the [RDCHID] rollback values before changing live INI
       values. Retain them until the uninstall edits and restores succeed.
       Apply each requested WIN.INI [windows] change before removing files.
       A requested zero-length value clears its list. delete_win_load
       requests removal of the key and is mutually exclusive with set_win_load. */
    int set_win_load, delete_win_load;
    struct rdchup_text win_load;
    char win_load_buffer[1024];
    int set_win_run;
    struct rdchup_text win_run;
    char win_run_buffer[1024];
    /* Retire these legacy files and the separate PS/2 pair set together,
       and retire the saved SMBus set, only after uninstall succeeds. */
    const char *const *remove_ps2_backups;
    int remove_smbus_backup;
};

/* Error plans carry diagnostics only. Successful uninstall plans restore
   SYSTEM.INI and the original registry values still owned by winhid.
   RDCHUP_RESTORE_LINE replaces the whole key line, excluding its newline. */
/* SYSTEM.INI names neither Windows' own mouse driver nor RDCMOU.DRV. */
int rdchup_foreign_mouse(const char *system_ini);
enum rdchup_result rdchup_install(const struct rdchup_input *, struct rdchup_plan *);
enum rdchup_result rdchup_uninstall(const struct rdchup_input *, struct rdchup_plan *);

#endif
