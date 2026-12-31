/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPREAL_H
#define RDC_SETUPREAL_H
#include "setupcore.h"
#include "setupargs.h"

#define KEY_TAG_BYTES 24

/* The real-port adapter of the NT Setup core. One instance per Setup
 * process. Each module below fills the part of struct setup_ports and
 * struct setup_apply_port it owns and keeps its private state behind
 * the opaque pointers. Module files do not call each other except
 * through this header. Names resolved at run time (GetProcAddress)
 * go through real_resolve so the build can list them and their
 * minimum OS gate. */
#define SETUP_SHELL_ITEMS 8

/* Set for the NT 3.x Setup build alone: the other programs that compile
 * portfile.c define no FAMILY, and keep their code. */
#if defined(FAMILY) && !defined(SETUP_INF_ENGINE)
#define SETUP_SAVE_RETRY
#endif

struct real_system {
    unsigned shell_work_kind, shell_seen;
    enum setup_status shell_result, shell_status[SETUP_SHELL_ITEMS];
    char serial_refused[8];         /* COM name RDCTSER could not open or read. */
#ifdef SETUP_SAVE_RETRY
    /* The last progress save that was refused: the Windows error, the call
     * (1 write, 2 flush) and how often it was tried. */
    unsigned long record_error, record_call, record_tries;
#endif
    enum setup_family family;       /* from the build tag */
    enum setup_os os;
    enum setup_arch arch;
    enum setup_shell shell;
    enum setup_fs fs;
    unsigned long os_major, os_minor, os_build;
    char system_root[SETUP_ROOT];   /* canonical SystemRoot, no trailing slash */
    char package_dir[SETUP_ROOT];   /* directory of the running SETUP.EXE */
    int other_launch_image;         /* The process is running another executable. */
    int terminal_server;            /* NT 4.0 Terminal Server: 1, unreadable: -1, else 0 */
    char install_dir[SETUP_ROOT];   /* application directory (record 0050) */
    int folder_named;               /* the registry names it, -1: that cannot be read */
    int folder_bound;               /* an installation, or a part of one, is in it */
    int folder_due;                 /* chosen for this run: to be made under the lock */
    char folder_was[SETUP_FOLDER];  /* the registry's word when folder_due was set */
    char provider_id[SETUP_PROVIDER_ID]; /* Set by the trusted provider entry. */
    char record_dir[SETUP_ROOT];    /* private journal and backup directory */
    char log_path[SETUP_ROOT];      /* empty when no /log */
    const struct setup_request *request;
    void *lock;                     /* machine-wide mutex handle, or NULL */
    enum setup_status (*calibration_lock)(struct real_system *, int enter);
    void *calibration_mutex;
    enum setup_status (*calibration_store_lock)(int enter);
    /* Optional caller-owned arrays, each with SETUP_LIMIT entries. */
    struct setup_entry *fact_entries, *fact_sources;
    /* Verify the unnamed package bytes against the manifest digest and
     * return the exact projected target image token, when supported. */
    enum setup_status (*source_snapshot)(void *, const struct setup_object *,
                                         const char *, const unsigned char *,
                                         struct setup_snapshot *);
    /* Qualified observations supplied by the lower ports. The access
     * observer supplies native view, administrator and elevation facts.
     * The owner observer fills platform, class and recovery prerequisites.
     * Both are read-only. Unknown evidence must remain unqualified. */
    void (*fact_access)(void *, struct setup_system *);
    enum setup_status (*fact_owners)(void *, struct setup_system *);
    enum setup_status (*fact_file_load)(void *, const struct setup_object *, int *);
    enum setup_status (*fact_owner_guard)(void *, const struct setup_step *, int);
    /* Subkey names, or value names for an OBJ_VALUE scope, for the early-NT
     * touch facts; absent, they stay unknown. */
    enum setup_status (*fact_subkey)(void *, const struct setup_object *, unsigned,
                                     char *, unsigned);
    /* Whether one ID of this REG_MULTI_SZ value passes the test. A driver's
     * hardware ID list is longer than a snapshot holds. */
    enum setup_status (*fact_id_list)(void *, const struct setup_object *,
                                      int (*test)(const struct setup_system *, const char *),
                                      const struct setup_system *, int *found);
    /* Adds to the list the IDs of the USB touch pads that rdc-usb-windows
     * marked in their device keys. */
    void (*fact_touchpads)(void *, struct setup_snapshot *);
    /* The same for the USB touch screens and pens. */
    void (*fact_screens)(void *, struct setup_snapshot *);
    /* Whether every listing of this group in ServiceGroupOrder comes before
     * the "Keyboard Class" and "Pointer Class" groups. */
    enum setup_status (*fact_group_early)(void *, const char *, int *);
    /* The HOST_* commands an installed kit of rdc-winwdm can run for a host
     * that is absent or starts late; *kit tells that a kit is there. */
    unsigned (*fact_host_kit)(void *, int present, int *kit);
    char host_tool[SETUP_ROOT];     /* That kit's HOSTCTL.EXE. */
    /* The HID class stand-in's game pads (record 0037, section 8): 1 it shows
     * one, 0 it answers and shows none, -1 it does not answer. */
    int (*fact_hid_pads)(void *);
    enum setup_status (*fact_file_effects)(void *, const struct setup_step *);
    /* Describe exact related effects for this transition, in either
     * direction. Return OK only if both directions are qualified and any
     * nonempty set has an attributable partial inverse. Read-only. */
    enum setup_status (*fact_effects)(void *, const struct setup_step *, int,
                                      struct setup_affected *);
    enum setup_status (*fact_registry_value)(void *, const struct setup_step *, int,
                                             struct setup_affected *);
    enum setup_status (*fact_undo)(void *, const struct setup_step *);
    const struct real_registry_backups *fact_registry_backups;
    const char *fact_staged_service; /* During fact discovery, an earlier SCM creation. */
    unsigned fact_exact_routes;    /* Qualified exact write and inverse routes. */
    /* S4c readings: NULL step checks runtime capability and input evidence.
     * A file step checks target-specific inverse, load and boot reachability. */
    enum setup_status (*fact_legacy_hidi)(void *, const struct setup_step *, int);
    /* Qualify physical input attribution independently in each direction. */
    enum setup_status (*fact_hidi_timed)(void *, enum setup_verify);
    int legacy_hidi_exact;
    /* Attributed service root from the verified inventory or saved plan. */
    struct setup_snapshot hidi_root_tag;
    int fact_deferred_files;       /* Qualified exact queue and inverse route. */
    int fact_self_remove_ready;    /* Independent durable continuation. */
    char continuation_image[SETUP_ROOT]; /* Verified durable independent Setup image. */
    void *reg_priv, *files_priv, *scm_priv, *shell_priv, *restart_priv, *facts_priv;
};

/* realsys.c: OS detection, canonical paths, the machine lock, run-time
 * name resolution. Returns zero on success. */
int real_open(struct real_system *, enum setup_family);
/* The key that names a chosen folder (record 0050, section 3). */
#define SETUP_FOLDER_KEY "Software\\RDC\\WinHid Setup"
#define SETUP_FOLDER_VALUE "Folder"
/* The folder the registry names, empty for none. 0: it cannot be read. */
int real_folder_named(const struct real_system *, char folder[SETUP_FOLDER]);

/* GetDriveType's DRIVE_NO_ROOT_DIR, which the oldest headers lack. */
#define DRIVE_NO_ROOT 1

/* portdir.c: the choice of the folder, in the Setups only. */
/* After real_open: whether an installation is in it. TAKEN, or GONE: this
 * run cannot go on. removal: a drive that is gone does not stop one. */
enum setup_folder_code real_folder_find(struct real_system *, int removal);
/* Takes the folder of /DIR= or of the window, or says why not; then the one
 * before stays. It writes nothing. With text NULL the present one is judged.
 * known: the user was told that others can change it. folder_bound: only the
 * one of the installation is taken. */
enum setup_folder_code real_folder_take(struct real_system *, const char *text, int known);
/* The one Setup suggests; room for SETUP_ROOT + 8. */
void real_folder_default(const struct real_system *, char *);
/* 1 when others than administrators may replace a folder above it. */
int real_folder_exposed(const struct real_system *);
/* What the Summary says of a folder that is not the default; else empty. */
const char *real_folder_line(const struct real_system *);
/* Under the machine lock, before the first write of an installation: makes
 * the folder and names it. 0 when it could not, or another Setup came first. */
int real_folder_prepare(struct real_system *);
/* Draft */
#define REAL_FOLDER_NOT_MADE "Setup could not make the folder to install in.\r\n"
/* The last step of a removal: the folder's name goes from the registry. */
int real_folder_forget(struct real_system *);
void real_close(struct real_system *);
enum setup_shell real_detect_shell(void);
int real_setup_access(const struct real_system *, struct setup_system *);
enum setup_status real_lock(void *);
void real_unlock(void *);
int real_unlock_checked(struct real_system *);
enum setup_status real_restart_boot(void *, unsigned long *boot, unsigned long *control);
enum setup_status real_prepare_restart_boot(void *);
unsigned long real_setup_boot_witness(const struct real_system *, int establish);
int real_setup_boot_unmarked(void);
/* Resolve name from module at run time; NULL when the OS lacks it.
 * min_os is the lowest setup_os the name may be used on (OS_NT31...). */
void *real_resolve(const char *module, const char *name, enum setup_os min_os);

/* portreg.c */
void real_fill_registry(struct real_system *, struct setup_registry_port *);
enum setup_status real_registry_read(void *, const struct setup_object *,
                                     struct setup_snapshot *);
enum setup_status real_registry_flush(void *, const struct setup_object *);
enum setup_status real_registry_enumerate(void *, const struct setup_object *, unsigned,
                                          struct setup_entry *);
/* setupfacts.c: which drivers published the keyboard or pointer ports of
 * this boot. Without read the counts mean nothing. */
struct real_input_ports {
    int read;
    unsigned stock, rdc, serial, hidi, smb, other;
};
void real_input_ports(void *, setup_list, int pointer, struct real_input_ports *);
/* No PS/2 keyboard port is among the keyboards (NT 3.x and 4.0 builds). */
int real_ps2_keyboard_gone(const struct real_input_ports *);
/* Whether a driver that Setup did not install needs the class row. */
int real_ports_shared(const struct real_input_ports *, unsigned recorded);
enum setup_status real_registry_subkey(void *, const struct setup_object *, unsigned,
                                       char *, unsigned);
enum setup_status real_registry_control_set(struct real_system *, unsigned long *);
/* NT 4.0: stores the Add/Remove Programs command of an earlier build as the
 * full path. */
void real_uninstall_repair(struct real_system *);
/* Deletes the file only if it holds the same bytes as the other one. */
void real_delete_same(const char *path, const char *same_as);
/* The files adapter owns verified backup tokens and the exact subtree
 * image, including security. The parent handle is borrowed and already
 * opened in the selected view. The leaf is relative to it. */
struct real_registry_backups {
    enum setup_status (*capture)(struct real_system *, const struct setup_object *,
                                  void *parent, const char *leaf, struct setup_snapshot *);
    enum setup_status (*restore)(struct real_system *, const struct setup_object *,
                                  void *parent, const char *leaf,
                                  const struct setup_snapshot *);
    enum setup_status (*verify)(struct real_system *, const struct setup_object *,
                                 const struct setup_snapshot *);
};
/* The caller owns the callback table for as long as the registry port lives. */
void real_registry_backups(struct real_system *, const struct real_registry_backups *);
/* portscm.c: SCM-only service configuration, live state, Start projection. */
void real_fill_services(struct real_system *, struct setup_services_port *);
/* portfile.c: files port, private journal stores, backups, flush barrier. */
void real_fill_files(struct real_system *, struct setup_files_port *);
void real_fill_stores(struct real_system *, struct setup_apply_port *);
int real_calibration_target(struct real_system *, char *);
int real_calibration_image(struct real_system *, const struct setup_generation *, char *);
void real_calibration_read_port(struct real_system *, struct setup_ports *, struct setup_apply_port *);
/* Called by interactive Setup with a verified installed inventory after
 * releasing calibration admission. Attempt zero requests Query. The
 * process exit is advisory for Run. */
unsigned long real_calibration_child(struct real_system *, const struct setup_generation *,
                                     unsigned long attempt, int *started);
int real_setup_calibration_reserve(struct setup_calibration *, unsigned long);
enum setup_status real_setup_calibration_lock(struct real_system *, int enter);
enum setup_status real_setup_calibration_store_lock(int enter);
void *real_calibration_public_lock(struct real_system *);
int real_calibration_disposition(struct real_system *, unsigned long identity);
int real_calibration_publish(struct real_system *, unsigned long identity, int allowed);
int real_calibration_public_image(struct real_system *, char *path);
int real_calibration_first_use(struct real_system *);
int real_setup_invalidate_calibration(void *);
int real_setup_finish(struct real_system *,
                      struct setup_workspace *, enum setup_operation, int interactive);
/* portshell.c: Program Manager or Start menu items, Add/Remove and Run
 * registration through the registry port, continuation trigger. */
enum setup_status real_shell_record(struct real_system *, void *, unsigned, int);
enum setup_status real_shell_helper(struct real_system *);
/* 0 while a dialog of Program Manager's stayed open (NT 3.x). */
int real_shell_wait(struct real_system *);
/* Setup made the Startup item of the status program. */
int real_shell_monitor(struct real_system *);
/* Makes the menu items that an installation that is complete lacks. */
enum setup_status real_shell_repair(struct real_system *);
enum setup_status real_shell_finish_later(struct real_system *);
#ifndef SETUP_INF_ENGINE
/* Nonzero once a connect to Program Manager did not come back. */
int real_shell_unreachable(void);
#endif
/* NT 4.0: SETUP /shellitems at every logon while on, record 0011. */
void real_shell_retry(struct real_system *, int on);
void real_fill_shell(struct real_system *, struct setup_shell_port *);
void real_fill_trigger(struct real_system *, struct setup_apply_port *);
/* portrestart.c: boot identity, post-boot verification, restart request,
 * RDCHMON live state. */
void real_fill_restart(struct real_system *, struct setup_restart_port *);
void real_fill_agent(struct real_system *, struct setup_ports *);
/* setupfacts.c: fact gathering for PLAN and the apply port's
 * facts, revalidate, guard, qualify_set and undo_partial entries. */
enum setup_status real_gather_facts(struct real_system *, const struct setup_ports *,
                                    struct setup_system *);
void real_fill_apply_core(struct real_system *, struct setup_apply_port *,
                          const struct setup_ports *);
/* Select the fixed private directories before filling the shared ports. */
/* Share coordination without installing the WinHID inventory callbacks. */
void real_fill_coordination(struct real_system *, struct setup_apply_port *,
                            const struct setup_ports *);
int real_provider_record(struct real_system *, const char *);
/* The provider build binds this table at link time. Native open admits the
 * verified package or installed record and assembles the shared ports.
 * A LIST child also authenticates the launcher session before opening ports.
 * The media transport verifies the exact AMD64 image and package/catalog,
 * then launches the supplied absolute image with the supplied sole switch.
 * The transport binds the response to the authenticated caller and child
 * session, checks the exact frame length and supplies only the projection
 * and its package binding. */
enum setup_provider_entry_role {
    PROVIDER_LOCAL_ENTRY, PROVIDER_MEDIA_LAUNCHER, PROVIDER_LIST_CHILD
};
#define SETUP_PROVIDER_PREVIEW_VERSION 4
enum setup_preview_continuation {
    PREVIEW_NO_CONTINUATION, PREVIEW_OWNER_CONTINUATION, PREVIEW_INVALID_RECORD
};
struct setup_provider_preview {
    unsigned long version, length, manifest, source;
    char owner[SETUP_PROVIDER_ID], record_owner[SETUP_PROVIDER_ID];
    enum setup_preview_continuation continuation;
    enum setup_family family;
    struct setup_event event;
    unsigned blocked_count;
    struct setup_blocked_event blocked[SETUP_LIMIT];
    unsigned long caller, session, observation, generation, plan_digest, reply_digest;
    enum setup_operation operation;
};
unsigned long setup_provider_preview_digest(const struct setup_provider_preview *);
struct setup_provider_entry {
    enum setup_provider_entry_role role;
    const struct setup_provider_manifest *manifest;
    unsigned selected;
    enum setup_reason (*open)(struct real_system *, struct setup_ports *,
                              struct setup_apply_port *, int);
    /* The launcher initializes caller, session and operation. The read-only
     * callback returns the bound observation, generation and filtered plan. */
    enum setup_reason (*launch_list)(const struct real_system *, const char *, const char *,
                                     struct setup_provider_preview *);
};

/* setupreal.c: assemble every port; the entry's only door to the adapter. */
/* Only Setup may establish the witness, while holding the installer lock. */
unsigned long real_calibration_witness(const struct real_system *, unsigned view, int establish);
enum setup_status real_legacy_effects(void *, const struct setup_step *, int,
                                      struct setup_affected *);
int real_ports(struct real_system *, struct setup_ports *, struct setup_apply_port *);
/* porthost.c: rdc-winwdm's HOSTCTL.EXE. The run's exit code, or -1. */
void real_fill_host(struct real_system *);
int real_host_run(const struct real_system *, const char *arguments);
/* Takes back the HOST_* commands of note once no hosted driver is left.
 * Zero when that did not work. */
int real_host_claim(const struct real_system *);
int real_host_note(unsigned note);
int real_host_give_back(struct real_system *);
/* A Start menu item in the RDC WinHID group (portshell.c). */
int real_menu_there(const struct real_system *, const char *name);
enum setup_status real_menu_item(struct real_system *, const char *name, const char *target,
                                 const char *args, int remove);
/* Asks this desktop's status program to end and waits for it (portrestart.c).
 * Nonzero when one did. */
int real_stop_status(const struct real_system *);

/* Marks the ports that a boot.ini entry's debugger uses (SERIAL_DEBUGGER in
 * s->serial_links). 0 when no file was read. */
int setup_boot_debug_ports(struct setup_system *s, const char *root);
#endif
