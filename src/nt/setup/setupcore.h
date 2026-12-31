/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPCORE_H
#define RDC_SETUPCORE_H

enum setup_family { SETUP_NT34, SETUP_NT_X86, SETUP_NT_X64 };
enum setup_os { OS_OTHER, OS_NT31, OS_NT35, OS_NT351, OS_NT40 };
enum setup_arch { ARCH_UNKNOWN, ARCH_X86, ARCH_AMD64 };
enum setup_shell { SHELL_UNKNOWN, SHELL_PROGRAM_MANAGER, SHELL_START_MENU };
enum setup_fs { FS_UNKNOWN, FS_NTFS, FS_FAT, FS_HPFS };
enum setup_operation { SETUP_INSTALL, SETUP_UPGRADE, SETUP_UNINSTALL };
enum setup_mode { SETUP_INTERACTIVE, SETUP_UNATTENDED, SETUP_PREVIEW };
enum setup_component { CMP_PS2 = 1, CMP_SMB = 2, CMP_HIDI = 4,
                       CMP_SERIAL = 8, CMP_HOSTED = 16, CMP_COMMON = 32,
                       CMP_PAD = 64, /* USB game pads (record 0037). */
                       CMP_TOUCHPAD = 128, /* USB touch pads (record 0034). */
                       CMP_PROVIDER_FIRST = 0x00010000,
                       CMP_PROVIDER_LAST = 0x40000000,
                       CMP_PROVIDER_MASK = 0x7fff0000 };

/* PORT_PROMPT marks a write interrupted by a declined or unexpected prompt.
 * Its effects may already be visible and must be reconciled by readback.
 * PORT_DEFERRED marks a status program stop whose process ended without
 * confirming its input cleanup; only a restart of Windows settles it. */
enum setup_status {
    PORT_OK, PORT_NO_CHANGE, PORT_PENDING, PORT_CONFLICT, PORT_FAILURE, PORT_PROMPT,
    PORT_DEFERRED
};
enum setup_presence { STATE_UNKNOWN, STATE_ABSENT, STATE_PRESENT };
enum setup_kind {
    OBJ_VALUE, OBJ_SUBTREE, OBJ_FILE, OBJ_SERVICE, OBJ_START, OBJ_SHELL,
    OBJ_PACKAGE, OBJ_DEVICE, OBJ_DEFERRED, OBJ_PROCESS, OBJ_KEY
};
enum setup_reason {
    REASON_NONE, REASON_REQUEST, REASON_FAMILY, REASON_ACCESS, REASON_SOURCE,
    REASON_CONCURRENT, REASON_RECORD, REASON_PENDING, REASON_OWNER,
    REASON_PLATFORM_PORT, REASON_PLATFORM_BUS, REASON_CLASS,
    REASON_RECOVERY, REASON_CONSENT, REASON_STALE, REASON_CAPACITY,
    REASON_EVIDENCE, REASON_UNQUALIFIED, REASON_CANCELLED,
    REASON_HOSTED, REASON_SERIAL, REASON_STAND_DOWN, REASON_LOADED,
    REASON_CALIBRATION_CAPACITY, REASON_OLD_PLATFORM_INPUT,
    REASON_HOST_ORDER,
    /* HOSTCTL of rdc-winwdm failed before anything was written. */
    REASON_HOST_TOOL,
    /* No device on this computer has shown itself as a USB touch pad. */
    REASON_NO_TOUCHPAD
};
/* Why Setup leaves Windows' own keyboard and mouse driver in place on
 * NT 3.1 to 4.0. Setup shows a sentence for each. */
enum setup_ps2_refusal {
    PS2_ADMITTED, PS2_PORTS_UNREAD, PS2_STOCK_NOT_SERVING,
    PS2_CLASS_UNREAD, PS2_SETTINGS, PS2_STOCK_FILES
};
enum setup_exit { EXIT_DONE, EXIT_REFUSED, EXIT_FAILED, EXIT_RESTART,
                  EXIT_PENDING, EXIT_OWNER };

#define SETUP_NAME 96
#define SETUP_PROVIDER_ID 9
#define SETUP_DATA 112
#define SETUP_DWORD 4
#define SETUP_SZ 1
#define SETUP_MULTI_SZ 7
#define SETUP_HIDI_KEY "Services\\RDCHIDI"
#define SETUP_PS2_KEY "Services\\RDCPS2"
#define SETUP_SMB_KEY "Services\\RDCSMB"
#define SETUP_HIDI_IMAGE "System32\\Drivers\\RDCHIDI.SYS"
/* Record 0019 section 4: the I2C bus driver of rdc-platform-drivers, which
 * Setup installs with RDCHIDI. */
#define SETUP_BUS_NAME "plati2c"
#define SETUP_BUS_KEY "Services\\plati2c"
#define SETUP_BUS_IMAGE "System32\\Drivers\\plati2c.sys"
/* Record 0011 section 7.6.9: the two image generations of each early-NT
 * touch component. The registration's single ImagePath selects one. */
/* The service key itself, beside its SCM configuration: any content, content
 * neither SCM, Setup nor the driver keeps there, or an incomplete reading. */
#define SERIAL_KEY_PRESENT 1U
#define SERIAL_KEY_FOREIGN 2U
#define SERIAL_KEY_UNREAD 4U
#define SETUP_TSER_KEY "Services\\RDCTSER"
#define SETUP_TSER_IMAGE "System32\\Drivers\\RDCTSER.SYS"
#define SETUP_TSER_IMAGE_B "System32\\Drivers\\RDCTSERB.SYS"
#define SETUP_TOUCH_HOST "Services\\WDMHOST"
#define SETUP_TOUCH_KEY "Services\\WDMHOST\\Drivers\\RDCTOUCH"
/* What HOSTCTL records from the INF for a hardware ID, each backslash as #.
 * A host that starts early loads a driver with the input drivers by Class. */
#define SETUP_TOUCH_CLASS_KEY SETUP_TOUCH_KEY "\\AddReg\\USB#VID_0430&PID_056A"
#define SETUP_TOUCH_IMAGE "System32\\Drivers\\RDCTOUCH.SYS"
#define SETUP_TOUCH_IMAGE_B "System32\\Drivers\\RDCTOUCB.SYS"
/* Record 0037: the game pad driver under the same host, and the joystick
 * driver WinMM opens by the name in Drivers32. */
#define SETUP_PAD_KEY "Services\\WDMHOST\\Drivers\\RDCUPAD"
#define SETUP_PAD_IMAGE "System32\\Drivers\\RDCUPAD.SYS"
#define SETUP_PAD_IMAGE_B "System32\\Drivers\\RDCUPADB.SYS"
#define SETUP_PAD_LIBRARY "System32\\RDCUPJOY.DLL"
/* The second name, for an upgrade while Windows holds the first. */
#define SETUP_PAD_LIBRARY_B "System32\\RDCUPJOB.DLL"
/* Record 0034: the touch pad driver. Its IDs are those of the pads found. */
#define SETUP_TPAD_KEY "Services\\WDMHOST\\Drivers\\RDCUTPAD"
#define SETUP_TPAD_IMAGE "System32\\Drivers\\RDCUTPAD.SYS"
#define SETUP_TPAD_IMAGE_B "System32\\Drivers\\RDCUTPAB.SYS"
#define SETUP_DRIVERS32 "Software\\Microsoft\\Windows NT\\CurrentVersion\\Drivers32"
/* The status program, which its Startup entry keeps running. */
#define SETUP_AGENT "RDCHID\\RDCHMON.EXE"
/* What Setup had rdc-winwdm's HOSTCTL do, kept until the last driver goes. */
#define SETUP_HOST_NOTE_PARENT "Software\\RDC"
#define SETUP_HOST_NOTE_LEAF "WinHidHost"
#define SETUP_HOST_NOTE_KEY SETUP_HOST_NOTE_PARENT "\\" SETUP_HOST_NOTE_LEAF
#define SETUP_HOST_NOTE "HostStart"
#define HOST_REGISTER 1U  /* HOSTCTL host register. */
#define HOST_EARLY 2U     /* HOSTCTL early on. */
#define HOST_WAS_OFF 4U   /* The user had it off before. */
#define HOST_PARENT_MADE 8U /* The note made the key above its own. */
/* Generation reference bits: a bootable control set names the image with
 * a Start below 4. */
#define TOUCH_REF_TSER 1U
#define TOUCH_REF_TSER_B 2U
#define TOUCH_REF_TOUCH 4U
#define TOUCH_REF_TOUCH_B 8U
#define TOUCH_REF_PAD 16U
#define TOUCH_REF_PAD_B 32U
#define TOUCH_REF_TPAD 64U
#define TOUCH_REF_TPAD_B 128U
/* Rows of the hosted driver table, setup_hosted. */
#define SETUP_HOSTED_COUNT 3
#define SETUP_HOSTED_COMPONENTS ((unsigned)(CMP_HOSTED | CMP_PAD | CMP_TOUCHPAD))
/* Per-version qualification bits (one table, setup_touch_qualified). */
#define TOUCH_SERIAL_KEYBOARD 1U
#define TOUCH_HOSTED_ACTIVATION 2U
#define TOUCH_PAD_ACTIVATION 4U
#define TOUCH_TPAD_ACTIVATION 8U
#define SETUP_SERIAL_CHOICE 24
#define SETUP_SERIAL_NAME 40
#define SETUP_SERIAL_DEVICES 8
#define SETUP_SERIAL_LINKS 16
/* Port facts keyed by COM name: a boot entry's debugger can use the port,
 * the hardware description lists a pointer on its controller, and that
 * controller and its pointer ownership are established. */
#define SERIAL_DEBUGGER 1U
#define SERIAL_POINTER 2U
#define SERIAL_CONTROLLER 4U
#define SETUP_HIDI_VALUES(X) \
    X("Start") X("Type") X("ErrorControl") X("Group") X("ImagePath") \
    X("DependOnService") X("DisplayName")
#define SETUP_GROUP_ORDER 0x105 /* Validated order flag and full registry value digest. */
/* Normalized service configuration, command target, or verified local backup. */
#define SETUP_SERVICE_DATA 0x100
#define SETUP_COMMAND 0x101
#define SETUP_BACKUP 0x102
#define SETUP_KEY_CREATION 0x104 /* Registry key class attribution. */
#define SETUP_ID_LIST 0x106 /* SHA-256 of a hardware ID list longer than a snapshot. */
#define SETUP_DELETE 0x103 /* Present deferred operation to delete a file. */
#define SETUP_ROOT 260
/* A three-driver fixture with 125 owned Parameters values per driver
 * needs 750 export/inverse steps before owner transitions, Diagnostics,
 * class, common cleanup and restart. Keep one bound for PLAN and APPLY. */
#define SETUP_LIMIT 1024
#define SETUP_RELATED_LIMIT 4
#define SETUP_INF_RELATED_LIMIT 12
#define SETUP_EFFECT_LIMIT(kind) \
    ((kind) == OBJ_PACKAGE || (kind) == OBJ_DEVICE ? \
     (unsigned)SETUP_INF_RELATED_LIMIT : (unsigned)SETUP_RELATED_LIMIT)
#define SETUP_OEM_NAME 13

/* Names are canonical within one installation. File names are relative to
 * its canonical SystemRoot. Registry names use HKLM and explicit scopes.
 * Service Start is an SCM projection, never a registry write. */
struct setup_object {
    enum setup_kind kind;
    char name[SETUP_NAME];
    char value[32];
};
struct setup_snapshot {
    enum setup_presence presence;
    unsigned type, length;
    unsigned char bytes[SETUP_DATA];
};
/* Backup tokens name exact bytes and metadata, including subtree security.
 * Entry adapters verify local tokens against this installation's store and
 * source tokens against the selected manifest. Inventory names are canonical,
 * NUL-terminated, and unique. Mark incomplete enumeration as incomplete even
 * when all the objects it happened to return were readable. Omission from
 * a complete inventory proves absence for the exact queried object,
 * including a Diagnostics subtree. */
enum setup_entry_flags {
    ENTRY_SETTING = 1,
    ENTRY_LOADED = 2, /* Includes the executing installed Setup image. */
    ENTRY_SHARED = 4,
    ENTRY_OWNED = 8, ENTRY_CALIBRATION = 16,
    ENTRY_REPLACEABLE = 32, /* Qualified displacement with an exact original. */
    ENTRY_EFFECT = 64, /* Independently tracked effect of another write. */
    ENTRY_PREEXISTING = 128, /* Matched package file. Preserve its bytes on removal. */
    ENTRY_DIAG_BASELINE = 256, /* Setup recorded initial absence. */
    ENTRY_DIAG_WRITER = 512, /* Adapter qualified the current driver-authored subtree. */
    ENTRY_CLEANUP_CLAIM = 1024, /* Publisher retains an original without consuming the target. */
    ENTRY_CLEANUP_OVERFLOW = 2048, /* More cleanup owners than the observation can carry. */
    /* Unresolved shell item write: installed holds the intended image and
     * old_default the expected one until an exact readback settles it. */
    ENTRY_SHELL_INTENT = 4096,
    /* A driver file left newer than its driver's settings: the saved copy was
     * lost in an undo (record 0011 section 7.6.2). Any later write clears it. */
    ENTRY_KEPT_COPY = 8192
};
struct setup_entry {
    struct setup_object object;
    struct setup_snapshot live, original, installed, old_default;
    unsigned owners, flags;
    unsigned claim_components; /* Committed dependency membership for a cleanup claim. */
    char peer_cleanup_owner[SETUP_RELATED_LIMIT][SETUP_PROVIDER_ID]; /* Observation only. */
    char oem_name[SETUP_OEM_NAME]; /* Qualified local package association. */
};
struct setup_request {
    enum setup_family family;
    enum setup_operation operation;
    enum setup_mode mode;
    unsigned selected, previous;
    int purge, log_requested, yes_requested;
    /* An explicit serial touch choice, "COMn [baud] [controller]", or empty. */
    char serial[SETUP_SERIAL_CHOICE];
};
enum setup_action {
    STEP_WRITE, STEP_DEFER_FILE, STEP_RESTART, STEP_INVENTORY, STEP_STOP_AGENT,
    STEP_PROVIDER_REGISTRATION
};
enum setup_verify {
    VERIFY_OBJECT, VERIFY_BOOT, VERIFY_RDC_INPUT, VERIFY_STOCK_INPUT,
    VERIFY_RDC_I2C, VERIFY_PLATFORM_I2C, VERIFY_RELEASED_I2C, VERIFY_I2C_STOOD_DOWN,
    VERIFY_RDC_SMB, VERIFY_PLATFORM_SMB, VERIFY_RELEASED_SMB,
    /* RDCTSER runs on the recorded port; RDCTSER does not run and the
     * recorded COM link still resolves to its SERIALCOMM entry. */
    VERIFY_RDC_SERIAL, VERIFY_RELEASED_SERIAL
};
/* Related objects have exact pre-call, post-call and inverse snapshots.
 * PLAN derives tracked originals and memberships from prior ownership.
 * APPLY journals and
 * verifies every image, including guards before forward and inverse calls. */
struct setup_effect {
    struct setup_object object;
    struct setup_snapshot expected, intended, inverse;
    /* With track set, APPLY commits this separate object's first original
     * and exact membership. Otherwise the primary owns the aggregate. */
    struct setup_snapshot first_original;
    unsigned owners_after;
    int track;
};
/* Adapter declares the complete additional write set for this exact
 * primary transition, whose inventory fields are unused. An empty set proves the primary contains all
 * effects, including descendants for an exact subtree backup. Nonempty
 * sets require qualified partial-effect reconciliation in both directions. */
struct setup_affected {
    struct setup_effect primary;
    unsigned count;
    struct setup_effect related[SETUP_INF_RELATED_LIMIT];
};
#define SETUP_PROVIDER_SCHEMA 1U
#define SETUP_PROVIDER_RULE_VERSION 4U
#define SETUP_PLAN_FORMAT 12UL
#define SETUP_GENERATION_FORMAT 10UL
#define SETUP_PROGRESS_FORMAT 9UL
#define SETUP_PROVIDER_KEY "Software\\RDC\\Platform\\Setup"
#define SETUP_PROVIDER_DIR "RDCPLAT\\Setup"
int setup_provider_removal_command(const char *, const char *, struct setup_snapshot *);
int setup_record_identity(const char *, struct setup_object *);
int setup_provider_directory(const char *, const char *, char *);
#define SETUP_PROVIDER_ROW_ID 32

enum setup_provider_route { PROVIDER_SCM, PROVIDER_WDM };
enum setup_provider_status {
    PROVIDER_OK, PROVIDER_SCHEMA, PROVIDER_PREREQUISITE, PROVIDER_OWNER
};
enum setup_provider_transport { PROVIDER_NO_TRANSPORT, PROVIDER_IOCTL, PROVIDER_CHILD_QUERY };
enum setup_provider_sharing { PROVIDER_INSTANCE, PROVIDER_CONTROL_SET, PROVIDER_SHARED };

struct setup_provider_component {
    const char *id;
    unsigned bit;
};
struct setup_provider_image {
    struct setup_object object;
    struct setup_snapshot desired;
    int verified_source; /* Resolve the target's verified file token in sources. */
    enum setup_provider_sharing sharing;
    const char *source_path; /* Package-relative path for a verified file source. */
};
struct setup_provider_object {
    const char *rule; /* Stable row-local ID of the translated closed rule. */
    unsigned component, operations; /* Bit per setup_operation. */
    struct setup_provider_image primary;
    const char *const *dependencies;
    unsigned dependency_count;
    unsigned related_count;
    struct setup_provider_image related[SETUP_INF_RELATED_LIMIT];
    unsigned forward_predicates, inverse_predicates;
    /* An exact resolved WDM target and the evidence that qualified its match. */
    const char *hardware_ids, *inf_section;
    unsigned long inf, catalog, binary;
};
struct setup_provider_wdm_evidence {
    struct setup_object object;
    const char *hardware_ids, *inf_section;
    unsigned long inf, catalog, binary;
    int controller;
};
struct setup_provider_row {
    const char *id;
    enum setup_family family;
    enum setup_arch arch;
    unsigned long major, minor, build;
    enum setup_provider_route route;
    unsigned offered, required;
    int qualified;
    enum setup_provider_transport pairing;
    int restart;
    const struct setup_provider_object *objects;
    unsigned object_count;
};
struct setup_provider_manifest;
struct setup_system;
struct setup_plan;
struct setup_step;

/* The entry maps SP_VERSION 4 into immutable declarations. Inventory
 * supplied to each check is independently acquired, including pairing,
 * resources, references and exact images. Hooks perform no I/O. */
struct setup_provider_checks {
    enum setup_provider_status (*validate)(const struct setup_provider_manifest *,
        const struct setup_provider_row *, const struct setup_system *, const struct setup_plan *);
    enum setup_provider_status (*start_check)(const struct setup_provider_manifest *,
        const struct setup_provider_row *, const struct setup_system *, const struct setup_plan *);
    enum setup_provider_status (*guard)(const struct setup_provider_manifest *,
        const struct setup_provider_row *, const struct setup_system *, const struct setup_step *, int);
    enum setup_provider_status (*guard_child)(const struct setup_provider_manifest *,
        const struct setup_provider_row *, const struct setup_system *, const struct setup_step *,
        unsigned, int);
    enum setup_provider_status (*verify)(const struct setup_provider_manifest *,
        const struct setup_provider_row *, const struct setup_system *, const struct setup_plan *,
        const struct setup_step *, int);
};
struct setup_provider_manifest {
    unsigned schema, rule_version;
    const char *id;
    unsigned long identity, source;
    const struct setup_provider_component *components;
    unsigned component_count;
    const struct setup_provider_row *rows;
    unsigned row_count;
    const struct setup_provider_checks *checks;
};
struct setup_provider_pairing {
    unsigned long manifest, image;
    enum setup_provider_transport transport;
};
/* Decoded from an exact, qualified Add/Remove backup. The foreign
 * identity covers the complete subtree excluding the two owned values. */
struct setup_registration_image {
    struct setup_snapshot uninstall;
    char display_name[SETUP_DATA];
    unsigned long foreign, security;
};
typedef int (*setup_registration_inspect)(const struct setup_snapshot *,
                                          struct setup_registration_image *);
struct setup_provider_binding {
    char owner[SETUP_PROVIDER_ID], row[SETUP_PROVIDER_ROW_ID];
    enum setup_family family;
    enum setup_provider_route route;
    unsigned offered;
};

struct setup_serial_device { char device[SETUP_SERIAL_NAME], com[8]; };
struct setup_serial_link { char com[8], target[SETUP_SERIAL_NAME]; unsigned flags; };

struct setup_system {
    enum setup_family family;
    enum setup_os os;
    enum setup_arch arch;
    enum setup_shell shell;
    enum setup_fs fs;
    const char *root, *record_root;
    unsigned long identity, record_identity, source, manifest, observation;
    unsigned long boot, control_set, record_control_set, generation;
    /* Previous active set, only with verified Last Known Good evidence. */
    unsigned long previous_control_set;
    int native_view, administrator, elevated, virtualized;
    int source_ok, prompt_free, concurrent, pending, record_present, record_valid;
    char missing_file[64];  /* NT 3.1 to 4.0: the first file that keeps the package from being complete */
    unsigned recorded_components;
    unsigned kept_components; /* Of those: with an ENTRY_KEPT_COPY file. */
    const struct setup_provider_manifest *provider; /* Trusted entry selection. */
    setup_registration_inspect registration_image;
    const char *provider_display_name;
    int provider_retirement_ready;
    int provider_registration; /* Inventory covers the fixed registration targets. */
    struct setup_provider_binding recorded_provider;
    unsigned long os_major, os_minor, os_build;
    unsigned provider_predicates;
    struct setup_provider_pairing nt_i2c_candidate, nt_i2c_live;
    const void *provider_inventory; /* Read-only adapter evidence for the hooks. */
    /* Record 0011 section 7.6.9. The adapter qualifies the early-NT serial
     * and hosted routes and copies the per-version table. References and
     * the serial and host evidence are read in every bootable control set
     * or the booted one as the record names; any unread item leaves its
     * known flag clear. */
    int touch_route;
    unsigned touch_qualified;
    unsigned touch_references;
    int touch_references_known;
    int hosted_ready, hosted_claims_known;
    /* The host starts before the keyboard and pointer class drivers. */
    int hosted_early;
    /* Its service, the HID class stand-in and a kit of rdc-winwdm are there.
     * host_fix: the HOST_* commands of that kit Setup would run to make the
     * host usable. host_note: those an earlier or this run of Setup ran. */
    int host_present, host_class, host_kit;
    unsigned host_fix, host_note;
    unsigned hosted_found; /* Components of the hosted table with a device record. */
    /* CMP_PAD where the HID class stand-in answers and shows no HID game pad:
     * one plugged in later is served, so the part can be chosen by hand. */
    unsigned pad_by_hand;
    /* The IDs of the USB touch pads this computer has shown (REG_MULTI_SZ),
     * after those an earlier installation wrote; absent without any. */
    struct setup_snapshot touchpad_ids;
    /* The same for USB touch screens and pens, after the shipped IDs. Absent,
     * the shipped IDs are all there are. */
    struct setup_snapshot screen_ids;
    /* Another Drivers entry with an ID of that row of the hosted table. */
    struct setup_object hosted_claim[SETUP_HOSTED_COUNT];
    int serial_known, sermouse_enabled;
    unsigned serial_key; /* SERIAL_KEY_* reading of Services\RDCTSER. */
    unsigned serial_device_count, serial_link_count;
    struct setup_serial_device serial_devices[SETUP_SERIAL_DEVICES];
    struct setup_serial_link serial_links[SETUP_SERIAL_LINKS];
    /* An independently observed owner whose work must precede this plan. */
    char dependency_owner[SETUP_PROVIDER_ID];
    char pending_owner[SETUP_PROVIDER_ID];
    int peer_invalid;
    int inventory_complete;
    unsigned inf_all_count, inf_present_count, inf_oem_count;
    int inf_discovery;
    int platnt_absent, platform_clear, stock_ports, platform_ports, old_platform_combined;
    /* stock_ports: i8042prt serves the PS/2 ports, or the record can give
     * them back to it. stock_guard: with the settings RDCPS2 will read, it
     * leaves them to an enabled i8042prt and serves both otherwise. */
    int stock_guard, class_safe, stock_files, nt31_i2c_keyboard;
    int i2c_keyboard, independent_input;
    enum setup_ps2_refusal ps2_refusal;
    int stock_pointer; /* i8042prt published a pointer port in this boot. */
    /* Another driver published a port of this class, so the class driver
     * must keep serving several ports after RDCPS2 is removed. */
    int keyboard_shared, pointer_shared;
    int i2c_bus_ready, base_before_pointer;
    /* Record 0019 section 4. offer: there is no bus driver, or it is as
     * Setup recorded it, so Setup may write it. staged: it is registered for
     * the next start and does not run yet. platform_setup: the platform's own
     * Setup has a record, or that could not be read. */
    int i2c_bus_offer, i2c_bus_staged, platform_setup;
    int legacy_hidi_exact, legacy_hidi_ready, legacy_hidi_stopped, legacy_hidi_retained_root;
    int legacy_hidi_runtime_ready, legacy_hidi_timed_takeover, legacy_hidi_discovery;
    struct setup_snapshot i2c_bus_live, i2c_client_live;
    /* The adapter proves Step B or independent stand-down and no active
     * client on the selected function, separately from bus readiness. A
     * legacy takeover records the original Start and verifies stand-down
     * before activating RDCHIDI. Handback readiness qualifies the full
     * restore route. */
    int i2c_owner_clear, i2c_client_released;
    /* Canonical function identities for effective-owner readback. */
    struct setup_object i2c_input, smb_input;
    /* Components whose device this computer does not have, or has. A first
     * install leaves the former out, a rerun offers the latter. smbus_asked:
     * the running PS/2 driver has answered for the touch pad. */
    unsigned device_missing, device_found;
    int smbus_asked;
    /* Adapter qualifies class restoration before the handback boot. */
    unsigned class_restore_safe;
    /* Durable verified handback, reconstructed from committed inventory.
     * Survives residual cleanup and is cleared after component removal. */
    unsigned handback_verified;
    /* Adapter proves an owned RDCHMON can be stopped and checked live.
     * agent_held: an installed RDCHMON is running where Setup cannot stop it. */
    int agent_stop_ready, agent_running, agent_held;
    /* Adapter-qualified exact single-target routes, bit per setup_kind.
     * An explicit affected declaration takes precedence for its operation. */
    unsigned exact_routes;
    const struct setup_affected *affected;
    const struct setup_affected *identity_keys;
    unsigned affected_count;
    unsigned keyboard_additional, pointer_additional;
    unsigned takeover, handback_ready, competing, old_platform_input;
    int simple_shell; /* Separate early-NT shell creation list. */
    int startup_disabled; /* Recorded logon choice or an observed later opt-out. */
    int deferred_files; /* Qualified exact deferred file route. */
    /* Adapter proves a recovery entry independent of the executing
     * installed Setup image, usable after its deferred removal. */
    int self_remove_ready;
    int launched_installed_setup;
    /* The running installed Setup can be renamed aside and deleted at the
     * next restart: every NT from 3.5 on. NT 3.1 has no delete at restart. */
    int self_rename_ready;
    const struct setup_entry *entries;
    unsigned entry_count;
    /* Verified package sources keyed by target file identity. */
    const struct setup_entry *sources;
    const char *const *provider_source_paths; /* Indexed by sources. */
    const struct setup_provider_wdm_evidence *provider_wdm;
    unsigned provider_wdm_count;
    unsigned source_count;
};

/* Nonzero when the shell item objects are named under Start Menu rather
 * than Program Manager: NT 4.0 on the early-NT simple route, otherwise the
 * detected shell. The planner and the facts name the same objects. */
int setup_start_menu_items(int simple_shell, enum setup_os, enum setup_shell);
enum setup_shell_work { SHELL_LIST_CREATE, SHELL_LIST_REMOVE, SHELL_LIST_REVERSE };
/* The per-version qualification table of record 0011 section 7.6.9: a
 * guest reading of a version flips its entry. */
unsigned setup_touch_qualified(enum setup_os);
/* One bootable control set's registrations as the adapter read them:
 * index 0 is Services\RDCTSER, 1 on are the entries of setup_hosted. */
struct setup_touch_set {
    struct setup_snapshot start[1 + SETUP_HOSTED_COUNT], path[1 + SETUP_HOSTED_COUNT];
};
/* The reference rule over every bootable control set (Current, Default,
 * LastKnownGood): the TOUCH_REF bits of the generations a set
 * names with a Start below 4. *known is cleared by an unread value. */
unsigned setup_touch_references(const struct setup_touch_set *, unsigned, int *known);
/* The drivers rdc-winwdm's host loads for Setup on NT 3.1 to 4.0 (record
 * 0011 section 7.6.9): one row each. Not services: the host reads
 * Drivers\<name> at its start. */
struct setup_hosted {
    unsigned component;
    const char *name;
    const char *key;     /* Services\WDMHOST\Drivers\<name>. */
    const char *service; /* Services\<name>: a foreign registration. */
    const char *parameters, *retained;
    const char *image[2], *selector[2]; /* The two generations. */
    unsigned reference[2];
    const char *package; /* The kit's one image for both names. */
    /* AddReg\<ID> keys that carry Class for a host that starts early. NULL
     * for a row whose IDs are found: setup_hosted_class makes them. */
    const char *const *class_keys;
    unsigned class_count;
    /* A user mode DLL and the Drivers32 value that names it, or NULL. */
    const char *library, *program, *program_file;
    /* The list and its digest when it is longer than a snapshot, or NULL. */
    const char *list;
    const unsigned char *digest;
    unsigned activation; /* The version's qualification bit. */
    /* The HardwareIds value, and whether an ID is one of them. */
    void (*ids)(const struct setup_system *, struct setup_snapshot *);
    int (*lists)(const struct setup_system *, const char *id);
    /* The library's second generation and its Drivers32 value, or NULL. */
    const char *library_b, *program_file_b;
};
extern const struct setup_hosted setup_hosted[SETUP_HOSTED_COUNT];
const struct setup_hosted *setup_hosted_of(unsigned component);
/* Whether the host can serve the table's drivers once host_fix has run. */
enum setup_reason setup_hosted_reason(const struct setup_system *);
/* Nonzero for a host device record (Devices\<key>) of the row's driver. */
int setup_hosted_device(const struct setup_system *, const struct setup_hosted *, const char *key);
/* The AddReg key number i of the row, or zero after the last one. The IDs
 * are those of a row whose IDs are found. */
/* The IDs of a row whose IDs are found, for setup_hosted_class. */
const struct setup_snapshot *setup_hosted_ids(const struct setup_system *, const struct setup_hosted *);
int setup_hosted_class(const struct setup_snapshot *ids, const struct setup_hosted *, unsigned i,
                       char key[SETUP_NAME]);

struct setup_step {
    /* Forward order is linear. A restart's inverse_after is the step
     * whose inverse must be verified before the reverse boot check. */
    unsigned id, after, component, inverse_after;
    struct setup_provider_binding provider;
    unsigned long provider_manifest;
    enum setup_operation provider_operation;
    enum setup_action action;
    enum setup_verify verify;
    struct setup_object object;
    struct setup_snapshot expected, intended, inverse, first_original;
    struct setup_snapshot shipped_default;
    unsigned entry_flags;
    enum setup_verify inverse_verify;
    int ownership, retirement, refresh_default;
    /* APPLY publishes this exact membership after verified readback.
     * Zero drops ownership. STEP_INVENTORY verifies expected == intended
     * and changes inventory only. STEP_STOP_AGENT verifies the live process
     * state and restores it on rollback. Neither uses the normal writer. */
    unsigned owners_after;
    /* Secondary checks supplement the primary verifier at the same boot.
     * I2C checks name the exact function and owner (RDC, platform, or
     * released). Keyboard delivery requires timed input. */
    enum setup_verify i2c_verify, inverse_i2c_verify;
    struct setup_object i2c_input, smb_input;
    enum setup_verify smb_verify, inverse_smb_verify;
    int i2c_timed;
    /* Serial touch check at the same boot: the SERIALCOMM device and its
     * effective COM name, forward and inverse. */
    enum setup_verify serial_verify, inverse_serial_verify;
    struct setup_object serial_input, serial_inverse;
    /* Restart publishes these verified component handback bits even
     * while cleanup remains. Reverse verification cannot publish them. */
    unsigned handback;
    /* Additional affected objects, including the exact queue entry for
     * STEP_DEFER_FILE. The primary is the post-boot file in that case.
     * A final deferred retirement includes its own restart/readback. */
    unsigned related_count;
    /* APPLY must make an independent continuation durable before removing
     * the installed retry entry for this final deferred worker retirement. */
    int final_deferred;
    struct setup_effect related[SETUP_INF_RELATED_LIMIT];
};
/* PLAN records local identities for blocked work. Shared display/log
 * projects only component, status and reason, never object text. */
struct setup_blocked_target {
    struct setup_object object;
    unsigned component;
    enum setup_reason reason;
    int pending; /* Recorded residual or work requiring a continuation. */
};
struct setup_plan {
    struct setup_step *steps;
    unsigned capacity, count;
    struct setup_request request;
    const char *root;
    unsigned long identity, source, manifest, observation, boot, control_set, generation;
    /* selected names admitted components. A staged image alone does not
     * select its component. blocked aggregates the exact residuals.
     * consent includes CMP_COMMON for an agreed shell displacement. */
    unsigned selected, blocked, consent;
    enum setup_reason reason;
    enum setup_exit result;
    int preview, restart, physical_access;
    /* Entry calls setup_inspect for the durable recovery preview. */
    int recovery_required;
    char other_owner[SETUP_PROVIDER_ID];
    /* APPLY keeps residual components and clears handback evidence for
     * these components only after committed driver retirement. */
    unsigned removed;
    struct setup_provider_binding provider;
    unsigned blocked_count; /* Number of populated entries in blocked_targets. */
    struct setup_blocked_target blocked_targets[SETUP_LIMIT];
};
struct setup_decision {
    /* The caller binds this exact displayed plan to the current session
     * and supplies a fresh observation for revalidation before APPLY. */
    const struct setup_plan *displayed;
    unsigned long observation, generation, plan_digest;
    struct setup_request request;
    unsigned selected, consent;
    int accepted;
};
struct setup_cleanup_notice {
    const struct setup_object *object;
    struct setup_snapshot command;
};
struct setup_result {
    char other_owner[SETUP_PROVIDER_ID];
    int recover_own;
    enum setup_exit code;
    enum setup_reason reason;
    unsigned verified, unresolved;
    const struct setup_target_result *targets;
    const struct setup_object *retained; /* Local output only: the workspace's or a fixed name. */
    struct setup_snapshot removal_command;
    int prompt_interrupted;
    const struct setup_cleanup_notice *cleanup_notices;
    unsigned cleanup_count;
    unsigned target_count;
    int restart;
    /* The status program stop holds the result: 1 while RDCHMON runs and no
     * close was posted, 2 after a close without release confirmation, the
     * program still closing or already ended. */
    int agent_held;
    /* A failed run whose changes are all taken back, with its journal closed. */
    int undone;
    /* Of an undone run: the components whose newer driver file stayed because
     * its saved copy was lost. */
    unsigned kept_components;
};
struct setup_target_result {
    unsigned step_id, component;
    enum setup_status status;
    enum setup_reason reason;
    unsigned blocked_id; /* One-based index into plan.blocked_targets, or zero. */
    unsigned member_id; /* One-based index into the step write set, or zero for primary. */
    const struct setup_object *shell_item; /* Local output only, backed by the workspace. */
};

/* This is the whole shareable projection. No object names, identities,
 * bytes or external text cross this interface. */
struct setup_event {
    enum setup_exit result;
    enum setup_reason reason;
    unsigned selected, blocked, steps;
    int restart, physical_access;
};

enum setup_subject { SUBJECT_REGISTRY, SUBJECT_FILE, SUBJECT_SERVICE,
                     SUBJECT_STOCK, SUBJECT_SHELL, SUBJECT_BOOT, SUBJECT_PROCESS };
enum setup_inverse_action {
    INVERSE_NONE, INVERSE_WRITE, INVERSE_DEFERRED_FILE, INVERSE_RESTART, INVERSE_AGENT
};
struct setup_step_event {
    unsigned id, component;
    enum setup_action action;
    enum setup_verify verify, inverse_verify, i2c_verify, inverse_i2c_verify;
    enum setup_verify smb_verify, inverse_smb_verify;
    unsigned inverse_after;
    enum setup_subject subject;
    enum setup_inverse_action inverse_action;
    unsigned handback;
    int ownership, retirement, i2c_timed;
};

struct setup_blocked_event {
    unsigned id, component;
    enum setup_reason reason;
    enum setup_kind kind;
    int pending;
};
int setup_blocked_event(const struct setup_plan *, unsigned, struct setup_blocked_event *);
/* Why a hosted driver that was asked for, or whose device was found, has to
 * wait: what the user has to do about rdc-winwdm or rdc-usb-windows. */
enum setup_host_notice { HOST_NOTICE_NONE, HOST_NOTICE_KIT, HOST_NOTICE_REGISTER, HOST_NOTICE_USB };
enum setup_host_notice setup_host_order_notice(const struct setup_system *, const struct setup_plan *);

typedef enum setup_status (*setup_read)(void *, const struct setup_object *,
                                       struct setup_snapshot *);
typedef enum setup_status (*setup_write)(void *, const struct setup_object *,
                                        const struct setup_snapshot *);
typedef enum setup_status (*setup_checked_write)(void *, const struct setup_object *,
                                                const struct setup_snapshot *,
                                                const struct setup_snapshot *);
typedef enum setup_status (*setup_flush)(void *, const struct setup_object *);
typedef enum setup_status (*setup_list)(void *, const struct setup_object *,
                                       unsigned, struct setup_entry *);

/* Validate the exact shallow-to-deep suffix of a value's parent path. */
int setup_key_effects_valid(const struct setup_step *);

struct setup_registry_port {
    enum setup_status (*describe_keys)(void *, const struct setup_step *, int,
                                       struct setup_affected *);
    /* PORT_CONFLICT preserves a foreign or occupied key and reports a residual. */
    setup_write remove_key;
    setup_read read;
    setup_list enumerate;
    setup_write write;
    setup_checked_write write_checked;
    setup_flush flush;
};
struct setup_files_port {
    setup_read inspect, read_deferred, read_private;
    setup_write replace, write_deferred, write_private;
    setup_checked_write replace_checked;
    setup_flush flush_file, flush_namespace;
    /* Flush the durable queue backing store (including its registry hive
     * when applicable) before queue readback. */
    setup_flush flush_deferred;
};
struct setup_services_port {
    setup_read configuration, live;
    setup_write configure, stop;
    setup_list affected; /* Exact related objects required by SCM operations. */
    setup_flush flush_hive;
};
/* The selected OS adapter stages or withdraws a package, and binds or
 * restores an exact instance. Absence requests withdrawal or unbinding. */
struct setup_inf_port {
    setup_read inspect, binding;
    setup_read effective; /* Independent post-boot binding evidence. */
    setup_list enumerate;
    setup_write publish, bind;
    setup_flush flush;
    /* Return the published OEM name only with qualified package attribution. */
    enum setup_status (*association)(void *, const struct setup_object *, char *, unsigned);
};
struct setup_shell_port {
    setup_read read;
    setup_write write;
    setup_flush flush;
    setup_list affected;
    /* PORT_OK only when no earlier write of the item can still take
     * effect. Anything else keeps an unresolved write recorded. */
    enum setup_status (*settle)(void *, const struct setup_object *);
};
struct setup_restart_port {
    enum setup_status (*boot)(void *, unsigned long *, unsigned long *);
    /* Optional preparation under the Setup lock for an APPLY invocation.
     * A port with this entry prepares a token that APPLY can replace
     * within one session, so a boundary whose only check is VERIFY_BOOT
     * stays pending, except one for hosted touch alone. */
    enum setup_status (*prepare_boot)(void *);
    /* Check the named component/owner and function where applicable.
     * NULL function means the PS/2 paths or a generic boot check.
     * PORT_CONFLICT is a definite mismatch. PORT_PENDING and
     * PORT_FAILURE leave the ownership direction undecided.
     * The last two arguments are timed confirmation required and interactive. */
    enum setup_status (*verify)(void *, enum setup_verify, unsigned,
                                const struct setup_object *, int, int);
    enum setup_status (*request)(void *);
};
struct setup_ports {
    void *context;
    struct setup_registry_port registry;
    struct setup_files_port files;
    struct setup_services_port services;
    struct setup_inf_port inf;
    struct setup_shell_port shell;
    struct setup_restart_port restart;
    enum setup_status (*agent_read)(void *, int *);
    /* Whether the pad behind the running RDCPS2 has an SMBus side. */
    enum setup_status (*pad_smbus)(void *, int *);
    /* Compare/restore exact live state for the qualified session and image.
     * Absence means stopped. A present snapshot identifies the running image.
     * A successful call includes live readback, including on idempotent retry. */
    enum setup_status (*agent_state)(void *, const struct setup_object *,
                                     const struct setup_snapshot *,
                                     const struct setup_snapshot *,
                                     const struct setup_snapshot *);
};

enum setup_reason setup_provider_row(const struct setup_system *,
                                     const struct setup_provider_row **);
enum setup_reason setup_provider_reason(enum setup_provider_status, int);
int setup_provider_binding_valid(const struct setup_provider_binding *, const char *);
int setup_provider_entry_valid(const struct setup_provider_binding *, const struct setup_provider_row *,
                               const char *, unsigned long, unsigned, const struct setup_entry *);
int setup_provider_bound(const struct setup_system *, const struct setup_provider_row *,
                         const struct setup_provider_binding *);
int setup_provider_plan_record_valid(const struct setup_system *, const struct setup_plan *);
int setup_provider_plan_valid(const struct setup_system *, const struct setup_plan *);
int setup_provider_retained_name(const struct setup_object *);
int setup_provider_selector_match(const struct setup_system *,
                                  const struct setup_provider_object *);
int setup_provider_images_match(const struct setup_system *, const struct setup_step *);
int setup_provider_predicates_match(const struct setup_system *,
                                    const struct setup_provider_object *, int);
int setup_provider_step_valid(const struct setup_provider_row *, const struct setup_step *,
                              enum setup_operation);

void setup_plan(const struct setup_system *, const struct setup_request *,
                struct setup_plan *);
enum setup_reason setup_authorize(const struct setup_plan *,
                                  const struct setup_decision *,
                                  unsigned long, unsigned long);
void setup_event(const struct setup_plan *, struct setup_event *);
int setup_step_event(const struct setup_plan *, unsigned, struct setup_step_event *);
/* Independent private objects, scoped to the running root. A read returns
 * PORT_NO_CHANGE for absence and PORT_OK only for an exact length. Flush
 * makes both data and namespace durable. The machine lock covers all ports. */
enum setup_store {
    STORE_PLAN, STORE_PROGRESS0, STORE_PROGRESS1,
    STORE_GENERATION0, STORE_GENERATION1, STORE_HEADER0, STORE_HEADER1, STORE_HIDI_ROOT
};

struct setup_calibration;
struct setup_apply_port {
    void *context;
    const struct setup_ports *targets;
    /* PORT_OK and PORT_PENDING transfer ownership. Pending means abandoned. */
    enum setup_status (*lock)(void *);
    void (*unlock)(void *);
    enum setup_status (*facts)(void *, struct setup_system *);
    /* Revalidate the admitted work and held dispositions, or remaining
     * prerequisites on continuation. Guard qualifies the exact write set and live owners,
     * including on inverse writes. Image verifies any referenced backup. */
    enum setup_status (*revalidate)(void *, const struct setup_plan *, unsigned);
    enum setup_status (*guard)(void *, const struct setup_step *, int);
    /* Under the lock, re-enumerate actual effects and match the durable
     * set before dispatch. After a partial forward or inverse effect,
     * undo_partial must restore only attributable changes to the exact
     * durable inverse images, with typed per-object readback. Guard and
     * qualify_set receive zero for forward and nonzero for inverse. */
    enum setup_status (*qualify_set)(void *, const struct setup_step *, int);
    enum setup_status (*undo_partial)(void *, const struct setup_step *);
    /* During a journaled inverse, reconcile independently attributed
     * collateral under fresh guards. Flush and read back every restored
     * member, including originals already visible after interruption.
     * PORT_NO_CHANGE means no attributed collateral. The caller still
     * checks membership before touching the primary. */
    enum setup_status (*reconcile_inf)(void *, const struct setup_step *, unsigned long transaction);
    /* Prove a file intermediate belongs to this recorded replace, using
     * durable staging evidence. An absent or short file alone is insufficient. */
    enum setup_status (*file_intermediate)(void *, const struct setup_step *,
                                           const struct setup_snapshot *);
    enum setup_status (*image)(void *, const struct setup_object *,
                                const struct setup_snapshot *);
    /* Materialize and flush exact first originals and pre-step backups
     * named by the intent. A failure stops before the target write. Inline
     * values and already verified durable backups need no extra write. */
    enum setup_status (*save)(void *, const struct setup_step *);
    /* On a progress length conflict, copy the version if it is complete and fits in the buffer. */
    enum setup_status (*read)(void *, enum setup_store, void *, unsigned);
    enum setup_status (*write)(void *, enum setup_store, const void *, unsigned);
    enum setup_status (*flush)(void *, enum setup_store);
    enum setup_status (*erase)(void *, enum setup_store);
    enum setup_status (*barrier)(void *);
    /* Optional idempotent backup reclamation after both flushed selectors
     * reference the current generation. Preserve all references it owns. */
    enum setup_status (*retire)(void *, const struct setup_entry *, unsigned);
    /* Return the exact continuation item for this transaction, or
     * PORT_NO_CHANGE when the installed entry must be rerun manually.
     * A shell item must qualify as the complete write set in both directions.
     * With self_remove_ready, the final removal continuation must be
     * independent of the installed image and survive its deletion. */
    /* The continuation is registered in unattended runs too: it finishes by
     * itself at the next logon. */
    int trigger_unattended;
    enum setup_status (*trigger)(void *, unsigned long, enum setup_operation,
                                 struct setup_object *, struct setup_snapshot *);
    /* Early NT shell list: create or schedule the entries, remove the listed
     * entries for a retirement step, or reverse only the entries the given
     * transaction added. */
    enum setup_status (*simple_shell)(void *, const struct setup_plan *,
                                      enum setup_shell_work, unsigned long transaction);
    unsigned long (*new_identity)(void *);
    /* Inspect other owners without writing. PORT_PENDING identifies the owner.
     * PORT_FAILURE denotes invalid or incomplete record evidence. */
    enum setup_status (*peer_record)(void *, const struct setup_system *, char *);
    /* Idempotently publish and verify a durable, owner-bound entry for
     * this transaction, callable without the installed worker or media.
     * The independent entry owns its cleanup after journal closure. */
    enum setup_status (*arm_retirement)(void *, const char *, unsigned long);
    /* Optional. A family adapter sets the calibration producer mask only
     * while it owns admission across Setup apply and continuation. */
    unsigned calibration_scope;
    int (*invalidate_calibration)(void *);
    int (*reserve_calibration)(struct setup_calibration *, unsigned long);
};

enum setup_reason setup_provider_guard_child(const struct setup_apply_port *,
    const struct setup_step *, unsigned, int);

struct setup_stamp {
    unsigned long sequence, checksum;
};
struct setup_saved_plan {
    /* APPLY must version this layout together with the committed generation. */
    unsigned long version, length, checksum, transaction, serial, new_identity, base_digest;
    char root[SETUP_ROOT];
    struct setup_plan plan; /* Pointers are zero in storage. */
    struct setup_step bootstrap;
    struct setup_step steps[SETUP_LIMIT];
};
struct setup_calibration {
    unsigned long generation, scope, stage, outcome;
    unsigned long last_attempt, permit, restart_boundary, ordinary_first_use;
};

#define SETUP_CALIBRATION_LIMIT 8

struct setup_progress {
    unsigned long version, length, checksum, sequence, plan_checksum, boot;
    unsigned phase, cursor, inflight, boundary, reverse_end, queued_inverse;
    /* Per-boundary forward range and separately journaled trigger ownership. */
    /* scm_cancel: a reversal requested while an SCM deletion or a held
     * status program stop blocks it; the next run reverses. */
    unsigned forward_start, trigger_phase, forward_only, retirement_armed, scm_cancel;
    unsigned long forward_boot[SETUP_LIMIT];
    unsigned char forward_booted[SETUP_LIMIT];
    struct setup_object trigger;
    struct setup_snapshot trigger_value;
    /* Durable step observations and the last independently checked members. */
    unsigned char observed[SETUP_LIMIT];
    unsigned char key_residuals[SETUP_LIMIT], bootstrap_residuals;
    unsigned bootstrap_undo;
    unsigned member_step;
    unsigned char member_status[SETUP_INF_RELATED_LIMIT];
    struct setup_calibration calibration, reservation;
    struct setup_calibration calibration_waiting[SETUP_CALIBRATION_LIMIT - 1];
    unsigned long calibration_consumed;
};
struct setup_generation {
    unsigned long version, length, checksum, generation, identity, control_set;
    char root[SETUP_ROOT];
    unsigned count, components;
    unsigned handback_verified; /* Committed, boot-verified residuals. */
    struct setup_provider_binding provider;
    unsigned long provider_manifest, provider_source;
    unsigned removal_marker; /* Empty publication before identity retirement. */
    struct setup_entry entries[SETUP_LIMIT];
};
struct setup_header {
    unsigned long version, length, checksum, sequence, generation, digest;
    unsigned bank;
};
struct setup_workspace {
    struct setup_saved_plan saved;
    /* Bound the saved plan for validation without editing the saved bytes. */
    struct setup_plan load_plan;
    struct setup_progress progress[2];
    struct setup_header headers[2];
    struct setup_generation inventory, candidate;
    /* Primary steps, blocked targets and unresolved related members. */
    struct setup_target_result targets[(2 + SETUP_INF_RELATED_LIMIT) * SETUP_LIMIT + 2 * SETUP_INF_RELATED_LIMIT];
    struct setup_system facts;
    struct setup_cleanup_notice cleanup_notices[SETUP_LIMIT];
    unsigned active, published;
    int prepared_bootstrap;
};
/* Inspect provides the durable plan for recovery display. Bind a local
 * plan copy to saved.steps before using setup_step_event. A zero stamp
 * denotes no active transaction. Continue requires that displayed stamp. */
struct setup_resume {
    struct setup_stamp displayed;
    enum setup_operation operation;
    enum setup_mode mode;
    unsigned recovery_consent;
    int accepted, cancel;
};
/* Project the applicable section 9 mask after a successful active inspection. */
unsigned setup_inverse_consent(const struct setup_workspace *);
/* Read only after a successful local inspection with a nonzero stamp. */
int setup_reversing(const struct setup_workspace *);
int setup_finishable(const struct setup_workspace *);
int setup_closed(const struct setup_workspace *);
/* An undo waits for the restart that this boot asked for. After setup_inspect. */
int setup_undo_waits(const struct setup_workspace *);
int setup_pending_verification(const struct setup_workspace *);
/* Inspect another owner's envelope without its private manifest. The caller
 * selects its fixed root, supplies the read port and never replays it. */
void setup_mark_peer_references(struct setup_entry *, unsigned, unsigned long,
                               const struct setup_generation *);
enum setup_status setup_probe_record(const struct setup_apply_port *,
    struct setup_workspace *, const struct setup_system *, const char *, int);
struct setup_result setup_inspect(const struct setup_apply_port *,
                                  struct setup_workspace *, struct setup_stamp *);
/* After a successful inspection, qualify the currently published installation. */
int setup_calibration_advance(const struct setup_apply_port *, struct setup_workspace *,
                              const struct setup_stamp *);
int setup_calibration_first_use(const struct setup_workspace *);
int setup_calibration_permitted(const struct setup_workspace *, unsigned long current_boot);
int setup_calibration_installed(const struct setup_workspace *);
int setup_calibration_read(const struct setup_apply_port *, struct setup_workspace *);
/* The family holds calibration admission. Pass the sequence and checksum
 * of the active progress that setup_inspect loaded, and a separate copy
 * of its installed finish with the proposed transition. The transaction
 * stamp that setup_inspect returns is zero after publication. A refused
 * write or uncertain checkpoint requires reloading the active progress. */
int setup_calibration_checkpoint(const struct setup_apply_port *,
    struct setup_workspace *, const struct setup_stamp *, const struct setup_calibration *,
    unsigned long calibration_boot);
int setup_calibration_peer(const char *name, const char *from, const char *to,
                           char target[SETUP_NAME]);
/* Capture this value when displaying the exact plan for a new decision. */
unsigned long setup_plan_digest(const struct setup_plan *);
struct setup_result setup_apply(const struct setup_apply_port *,
                                struct setup_workspace *, const struct setup_plan *,
                                const struct setup_decision *);
struct setup_result setup_continue(const struct setup_apply_port *,
                                   struct setup_workspace *, const struct setup_resume *);
#endif
