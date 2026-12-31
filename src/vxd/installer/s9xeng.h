/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Internal interfaces of the 95, 98 and Me Setup engine (record 0033).
   Everything here reaches the system only through struct s9x_sys, takes
   memory only from sys->alloc, and is C89 with no C runtime. */
#ifndef S9XENG_H
#define S9XENG_H

#include "s9xsys.h"
#include "s9xargs.h"
#include "rdchup.h"

#if !defined(S9X_FAMILY_95) && !defined(S9X_FAMILY_98ME)
#error "The build names the folder: S9X_FAMILY_95 or S9X_FAMILY_98ME"
#endif

#include "rdchver.h"

#define S9X_PAGE_NAME 61 /* a name a page shows has 60 characters at most */
#define S9X_LABEL (S9X_PAGE_NAME + 16) /* a name and its number */
#define S9X_PAGED 64
#ifdef S9X_FAMILY_95
#define S9X_FOLDER "95"
#else
#define S9X_FOLDER "98-me"
#endif

/* Bounds (Enum may hold thousands of keys; record 0033 section 4). */
#define S9X_MAX_DEVS     4096U
#define S9X_MAX_TREE     2048U    /* keys in one captured registry tree */
#define S9X_MAX_FILE     0x400000UL /* largest file read whole */
#define S9X_MAX_NAME     256U

/* ---- strings, memory and text buffers (s9xlib.c) ---- */

struct s9x_span {
    const char *p;
    unsigned long n;
};

struct s9x_buf {
    const struct s9x_sys *sys;
    char *data;              /* always NUL-terminated once anything is added */
    unsigned long len, cap;
    int failed;              /* an allocation failed; the text is incomplete */
};

void *s9x_alloc(const struct s9x_sys *, unsigned long size); /* zeroed */
void s9x_free(const struct s9x_sys *, void *);
char *s9x_dup(const struct s9x_sys *, const char *);
char *s9x_dupn(const struct s9x_sys *, const char *, unsigned long);
unsigned long s9x_len(const char *);
void s9x_mcopy(void *, const void *, unsigned long);
int s9x_meq(const void *, const void *, unsigned long);
char s9x_lower(char);
char s9x_upper(char);
int s9x_ieq(const char *, const char *);
int s9x_ieqn(const char *, const char *, unsigned long);
int s9x_span_is(struct s9x_span, const char *);
int s9x_istarts(const char *s, const char *prefix);
/* A device path as a message may carry it: s, or its copy in out. */
const char *s9x_shown(const char *s, char *out, unsigned size);
int s9x_copy(char *dst, unsigned size, const char *src); /* 0 if cut */
int s9x_join(char *dst, unsigned size, const char *dir, const char *name);
const char *s9x_base(const char *path);
struct s9x_span s9x_trim(const char *p, unsigned long n);

void s9x_buf_init(struct s9x_buf *, const struct s9x_sys *);
void s9x_buf_free(struct s9x_buf *);
int s9x_buf_add(struct s9x_buf *, const char *, unsigned long);
int s9x_buf_str(struct s9x_buf *, const char *);
int s9x_buf_dec(struct s9x_buf *, unsigned long);
int s9x_buf_hex(struct s9x_buf *, unsigned long, unsigned digits);
int s9x_buf_line(struct s9x_buf *, const char *); /* text and CRLF */
char *s9x_buf_take(struct s9x_buf *); /* the data, or NULL on failure */

void s9x_log(const struct s9x_sys *, const char *a, const char *b, const char *c);

/* Whole files. *data is NUL-terminated (one byte more than *len). */
int s9x_read(const struct s9x_sys *, const char *path, char **data, unsigned long *len);
/* SHA-256 of a file as 64 lowercase hex digits. */
int s9x_hash_file(const struct s9x_sys *, const char *path, char hex[65]);
void s9x_hash_mem(const void *, unsigned long, char hex[65]);
/* Published as a recoverable generation (record 0033 section 6.2, see
   s9xlib.c): <name>.NEW, then <name>.OLD, then <name>, each with a
   trailer that proves it whole. s9x_read_safe reads the newest whole
   generation, also of an interrupted save, and the body only (the
   trailer cut off); S9X_FAIL when <name> or <name>.OLD is there but no
   generation is whole, S9X_ABSENT when nothing is or only a .NEW that is
   not whole (a first save that never finished).
   s9x_safe_settle finishes an interrupted save (one of Setup's own
   files only). s9x_safe_body: 1 and the body's length when the text
   ends with a trailer that covers it. */
int s9x_write_safe(const struct s9x_sys *, const char *path, const char *data,
                   unsigned long len);
int s9x_read_safe(const struct s9x_sys *, const char *path, char **data, unsigned long *len);
int s9x_safe_settle(const struct s9x_sys *, const char *path);
int s9x_safe_body(const char *text, unsigned long len, unsigned long *body);

/* ---- INI text (s9xini.c). Section and key compare without case; the
   first section of a name only, as rdchup.c reads them. ---- */

int s9x_ini_get(const char *text, const char *section, const char *key,
                struct s9x_span *value);
int s9x_ini_set(struct s9x_buf *, const char *section, const char *key,
                const char *value, unsigned long n);
int s9x_ini_delete(struct s9x_buf *, const char *section, const char *key);
int s9x_ini_replace_line(struct s9x_buf *, const char *section, const char *key,
                         const char *line, unsigned long n);
int s9x_ini_drop_section(struct s9x_buf *, const char *section);
int s9x_ini_empty(const char *text, const char *section);
/* Sections in order: name and body; returns 0 at the end. */
int s9x_ini_section(const char *text, unsigned long *offset,
                    struct s9x_span *name, struct s9x_span *body);
/* key=value lines of a body; returns 0 at the end. */
int s9x_ini_entry(struct s9x_span body, unsigned long *offset,
                  struct s9x_span *key, struct s9x_span *value);
/* WININIT.INI [rename]: append dst=src, keeping every other line. */
int s9x_wininit_add(const struct s9x_sys *, const char *windir, const char *dst,
                    const char *src);
int s9x_wininit_drop(const struct s9x_sys *, const char *windir, const char *dst,
                     const char *src);
int s9x_wininit_edit(const struct s9x_sys *, const char *windir, const char *const *ddst,
                     const char *const *dsrc, unsigned nd, const char *const *adst,
                     const char *const *asrc, unsigned na);
int s9x_wininit_publish(const struct s9x_sys *, const char *windir, const char *data,
                        unsigned long len);
int s9x_wininit_next(const struct s9x_sys *, const char *windir, unsigned long *offset,
                     char *dst, char *src, unsigned size);

/* ---- registry trees and REGEDIT4 (s9xreg.c) ---- */

struct s9x_rval {
    struct s9x_rval *next;
    char *name;              /* "" is the default value */
    unsigned long type, size;
    unsigned char *data;
};

struct s9x_rkey {
    struct s9x_rkey *next;   /* pre-order, parents before children */
    char *rel;               /* relative to the tree's key; "" for it */
    struct s9x_rval *values;
};

struct s9x_tree {
    char *key;               /* HKLM path */
    int present;
    struct s9x_rkey *keys;
};

int s9x_tree_capture(const struct s9x_sys *, enum s9x_root, const char *key,
                     struct s9x_tree *);
int s9x_tree_restore(const struct s9x_sys *, const struct s9x_tree *);
void s9x_tree_free(const struct s9x_sys *, struct s9x_tree *);
int s9x_tree_equal(const struct s9x_tree *, const struct s9x_tree *);
/* REGEDIT4 sections for every key of the tree, headed with the root name. */
int s9x_tree_export(const struct s9x_tree *, struct s9x_buf *);
int s9x_reg_string(const struct s9x_sys *, const char *key, const char *value,
                   char *out, unsigned size); /* S9X_OK, S9X_ABSENT */
int s9x_reg_string_root(const struct s9x_sys *, enum s9x_root, const char *key,
                        const char *value, char *out, unsigned size);
int s9x_reg_set_string(const struct s9x_sys *, const char *key, const char *value,
                       const char *data);
int s9x_key_exists(const struct s9x_sys *, const char *key);
/* One REGEDIT4 section (heading and values). key_override replaces the
   heading's key (HKLM-relative); driver_override replaces a Driver value. */
int s9x_reg_import_section(const struct s9x_sys *, struct s9x_span section,
                           const char *key_override, const char *driver_override);
/* A whole REGEDIT4 document. */
int s9x_reg_import(const struct s9x_sys *, const char *text, unsigned long n);
/* The HKLM-relative key of a REGEDIT4 heading line; 0 if not HKLM. */
int s9x_reg_heading(struct s9x_span line, char *key, unsigned size);

/* ---- device nodes (s9xdev.c) ---- */

struct s9x_dev {
    char *path;              /* Enum path, e.g. BIOS\*PNP0F13\00 */
    char *ids;               /* HardwareID and CompatibleIDs, comma list */
    char *driver;            /* Enum Driver (class key name) or NULL */
    char *devloader, *infpath, *infsection, *ntmpdriver; /* class key */
    int present;
    unsigned long problem;
    int touchpad;            /* a USB node that shows a touch pad, or runs our driver for one */
    int touchscreen;         /* the same for a touch screen or pen */
    enum rdchup_node_kind kind;
};

struct s9x_devs {
    struct s9x_dev *v;
    unsigned count;
};

struct s9x_idlist {
    char **id;
    unsigned count;
};

int s9x_devs_read(const struct s9x_sys *, const struct s9x_idlist *ps2_ids,
                  struct s9x_devs *);
void s9x_devs_free(const struct s9x_sys *, struct s9x_devs *);
int s9x_dev_present(const struct s9x_sys *, const char *path);
int s9x_dev_reread(const struct s9x_sys *, const char *path, struct s9x_dev *);
void s9x_dev_free(const struct s9x_sys *, struct s9x_dev *);
int s9x_dev_matches(const struct s9x_dev *, const struct s9x_idlist *);
int s9x_dev_has_id(const struct s9x_dev *, const char *id);
int s9x_str_eq_null(const char *, const char *); /* case-insensitive, NULL==NULL */
void s9x_idlist_free(const struct s9x_sys *, struct s9x_idlist *);
int s9x_idlist_add(const struct s9x_sys *, struct s9x_idlist *, const char *, unsigned long);
/* Whether any Enum instance other than except names cls as its Driver,
   read live (record 0033 section 8: the sharing check just before each
   class key cleanup or import). S9X_OK with *in_use set, or S9X_FAIL. */
int s9x_class_in_use(const struct s9x_sys *, const char *cls, const char *except, int *in_use);

/* Who serves a USB node now (record 0011 sections 8 and 10: a device
   Windows serves better is not taken over). own_sys is the row's own
   minidriver (RDCTOUCH.SYS, RDCUPAD.SYS, RDCUTPAD.SYS). */
enum s9x_owner { S9X_OWNER_NONE, S9X_OWNER_GENERIC, S9X_OWNER_OURS, S9X_OWNER_OTHER };
enum s9x_owner s9x_usb_owner(const struct s9x_dev *, const char *own_sys);
/* The HID collection node belongs to the USB node: its instance ends with
   the node's path, each backslash written as &. */
int s9x_hid_parent(const char *hid, const char *usb);

/* ---- the kit (s9xkit.c) ---- */

struct s9x_kitfile {
    char *rel;               /* "95/RDCHID.VXD" as SHA256.TXT has it */
    char hex[65];
};

struct s9x_kit {
    struct s9x_kitfile *v;
    unsigned count;
    int readable;
};

/* S9X_FAIL (kit not readable) for any malformed line, any path with an
   empty, "." or ".." component, a drive or a root, any duplicate, and
   any entry of the family folder or tools/ that is not one flat 8.3
   file name (record 0033 section 4, Kit). */
int s9x_kit_read(const struct s9x_sys *, const char *kitroot, struct s9x_kit *);
int s9x_name83(const char *name, unsigned long n);
void s9x_kit_free(const struct s9x_sys *, struct s9x_kit *);
const struct s9x_kitfile *s9x_kit_find(const struct s9x_kit *, const char *folder,
                                       const char *name);
/* INF text: the hardware ids of every model of every manufacturer, or of
   the one named models section; and the files of the CopyFiles sections. */
/* What inf says of a device with one of the ids (a comma list), 0 if it names
   none of them: the description, and where they can be read the install
   section, the id matched and the provider. */
struct s9x_model {
    char desc[128], section[S9X_MAX_NAME], id[S9X_MAX_NAME], provider[64];
};
int s9x_inf_desc(const char *inf, const char *ids, struct s9x_model *m);
int s9x_inf_models(const struct s9x_sys *, const char *inf, const char *section,
                   struct s9x_idlist *);
int s9x_inf_copyfiles(const struct s9x_sys *, const char *inf, struct s9x_idlist *);
/* 1 when two texts of the INF that s9x_inf_with_ids makes differ alone in
   the model lines and the CopyFiles line that it adds and drops; comments count. */
int s9x_inf_same(const char *a, const char *b, const char *install);
/* The INF once more, with a model line for each id after the one of pick, and
   without the CopyFiles of the section install: the files are in place, and
   Windows would ask for their disk. 0 when pick has not one line. */
int s9x_inf_with_ids(const char *inf, const char *pick, const char *install,
                     const struct s9x_idlist *ids, struct s9x_buf *out);
/* HKLM AddReg lines of one section, for the static install without the
   helper; flags 0 to 3 of SETUPX.H. */
int s9x_inf_addreg(const struct s9x_sys *, const char *inf, const char *section);
int s9x_inf_hkr(const struct s9x_sys *, const char *inf, const char *name, char *out,
                unsigned size);
/* NE module description version "... a.b.c.d" (record 0019 section 9.2). */
int s9x_ne_version(const unsigned char *, unsigned long, const char *prefix,
                   unsigned long *ms, unsigned long *ls);

/* ---- the install record (s9xrec.c) ---- */

/* S9X_OBJ_LINK: a Start menu item Setup created (s9xapp.c).
   S9X_OBJ_JOYSTICK: Windows 95's joystick settings (s9xjoy.c). */
enum s9x_objkind { S9X_OBJ_FILE, S9X_OBJ_DEVICE, S9X_OBJ_INF, S9X_OBJ_BACKUP, S9X_OBJ_LINK, S9X_OBJ_JOYSTICK };

#define S9X_PRIOR_VALUES 5   /* Driver, DevLoader, InfPath, InfSection, NTMPDriver */

struct s9x_obj {
    struct s9x_obj *next;
    enum s9x_objkind kind;
    char *path;              /* file, INF or backup path; device Enum path */
    char *sha;               /* hash Setup installed, or is installing */
    /* The hash of the bytes at path while Setup's replacement is not in
       place yet: written before the copy (record 0033 section 6.2) and
       kept while a WININIT.INI rename is pending. Those bytes are
       Setup's previous file or the saved first original, so removal
       before the restart still knows them; after the rename sha is the
       live hash. NULL when the file holds sha. */
    char *live_sha;
    char *version;           /* "ms.ls" in hex, or NULL */
    char *original;          /* saved first original, or NULL when absent */
    char *original_sha;
    int original_absent;
    char *component;
    char *pending;           /* temporary copy WININIT.INI renames */
    char *inf, *section;     /* device: what was installed */
    char *prior[S9X_PRIOR_VALUES];
    int prior_none;          /* device: no binding before */
    char *pnf;               /* INF: the PNF beside it */
    /* Device: what an install applied, read back from the live keys after
       the job (record 0033 section 6.2): the Enum Driver (class key) and
       the class key's InfPath and InfSection. Handback compares all three
       with the live keys (section 8). NULL until read back: an older
       record without them, a Have Disk row not verified, or a row written
       ahead of its job (pending "job"). */
    char *applied_class, *applied_inf, *applied_section;
    int planner;             /* device bound through the planner's plan */
    int run;                 /* added or changed by this run (not saved) */
    int gone;                /* being taken out with a kind left out: 2 by
                                this run, which names it until its end, 1 by
                                one that stopped */
};

struct s9x_rec {
    char *version, *folder, *phase, *components, *plan;
    char *first;             /* "1": the run that writes it began with nothing installed,
                                and has not ended */
    char *unresolved;        /* "1": selected work an install left undone */
    char *unserved;          /* "1": one check at a start found no pointer;
                                the next such one hands the PS/2 device back */
    /* The restart owed: "none"; "owed", with the mark of the start it was
       owed in, so that without that mark it has come; "unmarked" where no
       mark could be made. No line (an older record) is as the last. */
    char *restart;
    char *checked;           /* "1": one check at a start left the next one a turn */
    /* The choice by device kind, as the last finished install left it
       (record 0011 section 3.5.9): the rows asked for, those cleared, and
       KIND:ROLE pairs of what is installed for them. */
    char *kinds, *declined, *routes;
    char *off;               /* the connections left out on the Devices page, as role bits */
    char *waiting;           /* the connections whose install waits, as role bits */
    char *wait_for;          /* KIND:ROLE pairs they were asked for */
    /* Settings Setup changed for a kind left out: notp "1", it added /NOTP
       to Options; touch_was, the TouchEnable it replaced, or "absent". */
    char *notp, *touch_was;
    /* SerialTouch as Setup set it, what stood there before, and, until the
       write is done, what was there at the write: "=text", or "-" for no
       value. */
    char *serial_set, *serial_was, *serial_from;
    struct s9x_obj *objs;
    int exists;
};

int s9x_rec_read(const struct s9x_sys *, const char *path, struct s9x_rec *);
int s9x_rec_write(const struct s9x_sys *, const char *path, const struct s9x_rec *);
void s9x_rec_free(const struct s9x_sys *, struct s9x_rec *);
struct s9x_obj *s9x_rec_find(struct s9x_rec *, enum s9x_objkind, const char *path);
struct s9x_obj *s9x_rec_add(const struct s9x_sys *, struct s9x_rec *, enum s9x_objkind,
                            const char *path);
void s9x_rec_drop(const struct s9x_sys *, struct s9x_rec *, struct s9x_obj *);
int s9x_set(const struct s9x_sys *, char **field, const char *value);
int s9x_has_component(const char *list, const char *id);

#define S9X_APPLIED_CLASS(o)   ((o)->applied_class)
#define S9X_APPLIED_INF(o)     ((o)->applied_inf)
#define S9X_APPLIED_SECTION(o) ((o)->applied_section)
/* A device row written ahead of its helper job (record 0033 section 6.2):
   the job may or may not have run when the run stopped. */
#define S9X_PENDING_JOB "job"

/* ---- helper jobs (s9xjob.c) ---- */

#define S9X_JOB_NOCOPY 1U
#define S9X_JOB_QUIET  2U
/* Install the model S9X_PICK_ID of the INF, which no device reports: the package's INF of
   the touch pads names no device (record 0034 section 4). The one Setup stages names the
   pads it binds, and the helper takes that line first. */
#define S9X_JOB_PICK   4U
#define S9X_PICK_ID    "USB\\RDCUTPAD_PICK"
/* The same for a touch screen the INF does not list (record 0002 section 25). */
#define S9X_JOB_SCREEN 8U
#define S9X_SCREEN_ID  "USB\\RDCTOUCH_PICK"
/* The new driver takes over at the restart; the device runs on until then. */
#define S9X_JOB_RESTART 16U
#define S9X_TPAD_SYS   "RDCUTPAD.SYS"
#ifdef S9X_FAMILY_98ME
#define S9X_TPAD_INF   "RDCUTP9X.INF"
#else
#define S9X_TPAD_INF   "RDCUTPW.INF"
#endif
/* In RDCHID: the text of that INF with the pads' ids, which is then staged. */
#define S9X_TPAD_TEXT  "TPADINF.TXT"
#define S9X_TOUCH_SYS  "RDCTOUCH.SYS"

struct s9x_jobres {
    char verdict[32];
    char detail[96];
    int complete;            /* END line present with the right count */
};

int s9x_job_text(struct s9x_buf *, const char *job, const char *result_path,
                 const char *device, const char *inf, const char *section,
                 unsigned flags);
int s9x_job_parse(const char *result, struct s9x_jobres *);
/* S9X_OK with a parsed result; S9X_FAIL when the helper did not run or
   the INF path has no 8.3 form; S9X_PENDING when it did not end within
   the unattended bound and may still run: stop, do not roll back, keep
   the lock and record, report S9X_TEXT_HELPER_PENDING (result 2). */
int s9x_job_run(const struct s9x_sys *, const char *helper_dir, const char *job,
                const char *device, const char *inf, const char *section,
                unsigned flags, struct s9x_jobres *);
int s9x_job_installed(const struct s9x_jobres *, int *restart);
int s9x_job_removed(const struct s9x_jobres *, int *restart);

/* ---- the engine state (s9xeng.c and the apply files) ---- */

/* Device types with a Start menu item (s9xapp.c). */
enum s9x_app_type {
    S9X_APP_SETTINGS, S9X_APP_TOUCHPAD, S9X_APP_TRACKPOINT, S9X_APP_TOUCH, S9X_APP_TYPES
};

enum s9x_comp_id { S9X_C_POINTING, S9X_C_USB, S9X_C_PADS, S9X_C_I2C, S9X_C_TPADS, S9X_C_COUNT };

struct s9x_comp {
    const char *id, *name;
    int offered;             /* belongs to this folder and edition */
    int detected, available, selected;
    const char *reason;      /* why it is unavailable */
    struct s9x_idlist models;/* device ids served */
    int touchpads;           /* no ids: the nodes that show a touch pad */
    int touchscreens;        /* besides its ids, the nodes that show a touch screen or pen */
    struct s9x_idlist untried; /* untried ids (record 0030), served only when taken */
    int take_untried;        /* the user asked, or the record holds one */
    struct s9x_idlist files; /* folder files needed (bare names) */
    const char *inf;         /* the device INF in the folder */
    int files_ok;            /* the package has the row's files whole */
    int install;             /* this run installs it; selected: it stays */
};

/* One action of this run, undone in reverse order on failure. */
enum s9x_undo_kind { S9X_U_TREE, S9X_U_FILE };

struct s9x_undo {
    struct s9x_undo *next;
    enum s9x_undo_kind kind;
    struct s9x_tree tree;
    char *path;              /* TREE: the node a job gave the class key to */
    char *data;              /* original bytes, NULL when the file was absent */
    unsigned long len;
    char hex[65];            /* what a job made: only while still that
                                (file bytes, class key identity) */
    unsigned set;            /* files replaced together come back together */
};

/* pending: requested work still unresolved (manual steps, a requested
   row not done, a handback still to do); result 4 whether or not
   anything changed. deferred_work: blocked or deferred work or an
   accepted fallback beside changes (record 0011 section 3.2). */
struct s9x_outcome {
    int changed, failed, pending, deferred_work, restart, refused, blocked;
};

/* A helper job's side effects, journalled before it is launched (record
   0033 section 6.1, last paragraph): the undo entries for the class key
   it may create and for the INF and PNF files it may write in INF\OTHER
   are allocated first, so nothing it does is left unjournalled when
   memory runs out afterwards. */
#define S9X_GUARD_FILES 6
struct s9x_jobguard {
    struct s9x_undo *cls;                 /* filled when Driver changes */
    struct s9x_undo *file[S9X_GUARD_FILES];
    unsigned files;                       /* entries filled */
    struct s9x_idlist before;             /* INF\OTHER before the job */
    struct s9x_idlist classes;            /* the class keys before the job */
    char *prior;                          /* the node's Driver before */
    char inf_hex[65], inf_name[S9X_MAX_NAME]; /* the job's INF, "" unknown */
    int cls_used, overflow, listed;       /* overflow: more new files than entries */
    int committed;                        /* the entries are in the run's journal */
};

/* One kept file a selected component relies on (record 0033 section 7):
   its live hash when Setup decided to use it. */
#define S9X_MAX_KEPT 24
struct s9x_kept {
    char path[S9X_PATH];
    char hex[65];
};

/* A staged replacement of a live file (s9xfile.c). */
#define S9X_MAX_SWAP 8
struct s9x_swap {
    char dst[S9X_PATH], tmp[S9X_PATH], hex[65];
    struct s9x_obj *o;
    int later;               /* in use: Windows replaces it at the start */
};

/* The parts of the pointing component a kind can need or leave out. */
#define S9X_P_VXD   1U       /* RDCHID.VXD and its registration */
#define S9X_P_MOUSE 2U       /* RDCMOU.DRV and SYSTEM.INI */
#define S9X_P_WHEEL 4U       /* RDCWHL.EXE and WIN.INI */
#define S9X_P_PS2   8U       /* the PS/2 devices' binding */
#define S9X_P_SMBUS 16U      /* the SMBus controllers' binding */
#define S9X_P_ALL   31U
#define S9X_SAID 60

/* Windows 95: the joystick device whose joysticks show the pads (s9xjoy.c),
   as it is now. Bit n of the masks is joystick n. */
#define S9X_JOYSTICKS 4      /* RDCUPAD.VXD's, all of them on a device without a game port */
enum s9x_joy_device { S9X_JOY_NONE, S9X_JOY_OURS, S9X_JOY_THEIRS };
struct s9x_joy {
    enum s9x_joy_device device;
    char node[S9X_PATH], cls[S9X_MAX_NAME];
    unsigned free, mine, torn; /* torn: Setup's, not written whole */
    int served;              /* Windows' joystick driver is registered for the device */
    int files;               /* Windows' own VJOYD.VXD and MSJSTICK.DRV are there */
};

/* The groups of untried devices (record 0030), a row each on the Devices page. */
enum { S9X_UNT_PANELS, S9X_UNT_APPLE, S9X_UNT_COUNT };

struct s9x_eng {
    const struct s9x_sys *sys;
    const struct s9x_env *env;
    const struct s9x_options *opt;
    const struct s9x_ui *ui;

    char instdir[S9X_PATH], pkgdir[S9X_PATH], savedir[S9X_PATH];
    char recpath[S9X_PATH], lockpath[S9X_PATH];
    /* The folder as the user wrote it (s9xdir.c); instdir is its 8.3 form.
       bound: there is an installation, or a part of one, in it. */
    char folder[S9X_FOLDER_SIZE], folder_pick[S9X_FOLDER_SIZE];
    char folder_was[S9X_PATH];          /* RENAMED: its 8.3 form before */
    enum setup_folder_code folder_state; /* GONE or RENAMED: no run in it */
    int folder_bound;        /* 1 the folder is given, 2 the user named one with a record */
    char infdir[S9X_PATH], infother[S9X_PATH], drvdir[S9X_PATH];
    const char *infput;      /* the one of the two where Setup puts its INFs */
    char wdmdir[S9X_PATH]; /* where WINWDM.386 is on Windows 95, or empty */
    char helper_dir[S9X_PATH];
    int edition;             /* index into the folder's version list */
    int lock_held;

    /* Facts (record 0033 section 4). */
    char *system_ini, *win_ini;
    unsigned long system_ini_len, win_ini_len;
    struct s9x_devs devs;
    struct s9x_idlist ps2_ids;
    int platform_present;
    struct rdchup_version platform;
    int platform_setup_record;
    int wdmkit_ok, ntkern;
    int wdmkit_found;        /* Windows 95: rdc-winwdm is installed, of any version */
    const char *wdmkit_reason;
    /* Windows 95: rdc-winwdm is new enough for the pads, and the HID class
       of rdc-usb-windows, which RDCUPAD.SYS imports, is there. */
    int wdmkit_pads, hidclass;
    int pads_by_hand;        /* 95: no pad seen, and a HID one plugged in later is served */
    struct s9x_joy joy;
    struct s9x_kit kit;
    struct s9x_rec rec;
    struct s9x_comp comp[S9X_C_COUNT];
    const char *kit_failure; /* first missing or failing file */

    /* The choice by device kind (s9xkind.c). */
    int family;              /* enum rk_family */
    int foreign_mouse;       /* SYSTEM.INI names another product's driver */
    int i2c_controller;
    unsigned drv_ident[RK_ROLE_COUNT]; /* kinds the running driver identified */
    int drv_pointer;          /* the running driver serves a pointer */
    int choice_given;        /* the user changed a row: choice is the request */
    unsigned choice;
    struct rk_input kin;
    struct rk_result kinds;
    int serial;              /* the choice for SerialTouch: 1 set, -1 none, 0 as it is */
    char serial_choice[40];
    int serial_ticked;       /* the serial box of the window ticked touch screens */
    int screen_ticked;       /* the user ticked the USB touch screen row */
    int serial_app;          /* the calibration item for the serial screen */
    int serial_back;         /* this run put the value from before Setup back */
    int i2c_row;             /* the window's I2C row: 1 ticked, -1 cleared, 0 as it is */
    /* the groups of untried devices, S9X_UNT_* */
    int untried[S9X_UNT_COUNT];         /* the window's box is ticked */
    int untried_off[S9X_UNT_COUNT];     /* cleared there: the command line's choice no longer holds */
    int untried_offered[S9X_UNT_COUNT]; /* the folder has the group's INF */
    int untried_added[S9X_UNT_COUNT];   /* ticking it ticked the group's kind */
    int i2c_blind;           /* a controller, and nothing that lists what is on it */
    /* The Devices page's rows by connection (s9xkind.c). */
    unsigned rows_off, rows_on; /* roles of the rows as they stand on the page */
    unsigned rows_unticked;  /* roles the user unticked: recorded */
    unsigned kinds_masked;   /* kinds the page first took out: no decline by itself */
    int rows_read;           /* they were taken from the record */
    int rows_added;          /* /ADD has brought its connections back */
    int rows_page;           /* the page is shown: the plan names its rows */
    unsigned parts, retire;  /* S9X_P_*: what stays or comes, what goes */
    int app_keep, app_install;
    int mon_keep, mon_install;
    int mon_in_kit;
    int all_off;             /* every row cleared over an install: its removal */
    int retire_held;         /* a controller could not be given back yet */
    struct s9x_buf retire_text;

    /* The planner's inputs and backups. */
    struct rdchup_input in;
    struct rdchup_plan *plan;
    enum rdchup_result plan_result;
    char *rdchps[RDCHUP_BACKUPS];
    unsigned long rdchps_len[RDCHUP_BACKUPS];
    char rdchps_dir[S9X_PATH]; /* the folder the RDCHPS.* files are read from */
    int rdchps_stale_pre;      /* RDCHPS.PRE there is stale: install deletes it */
    struct rdchup_ps2_backup *pairs;
    unsigned pair_count;
    char *pairs_text;
    char *lost_text[RDCHUP_MAX_PS2]; /* the pairs made for lost originals */
    unsigned lost_count;
    struct s9x_buf lost;     /* the plan's lines that name them */
    struct rdchup_smbus_binding *smbus;
    char **smbus_sections;   /* the saved InfSection per entry, or NULL */
    unsigned smbus_count;
    char *smbus_text;
    struct s9x_buf *exports; /* live PS/2 exports, kept through apply */
    unsigned export_count;
    struct rdchup_node *nodes;
    unsigned node_count;

    /* Apply. */
    struct s9x_undo *undo;
    struct s9x_swap swap[S9X_MAX_SWAP];
    unsigned swap_count, swap_sets;
    int stopped; /* the record is of a run that did not end */
    int swap_open;
    int helper_ok;
    struct s9x_buf plan_text, manual, named;
    /* The devices the pages have named, so that each keeps its label. */
    struct s9x_paged {
        char path[S9X_PATH], name[S9X_PAGE_NAME];
        unsigned number; /* 0: the name alone */
    } paged[S9X_PAGED];
    unsigned paged_count;
    int paging; /* s9x_describe writes a page, not the plan */
    int labels_set; /* the plan's page is made: no label changes after it */
    int takes_back; /* the plan last described removes or restores something */
    struct s9x_outcome out;
    /* The lines of "named" as codes of wizdata.h (s9xview.c). */
    struct s9x_said {
        unsigned char what, cause;

        char path[S9X_PATH];
    } said[S9X_SAID];
    unsigned said_count, said_more;
    struct s9x_options talked;          /* the switches as the window changed them */
    int task;                           /* enum wiz_task of the run */
    int uninstall;
    int unresolved;           /* a selected component is not usable yet */
    int bus_waits;            /* ... and it is the I2C bus of this run */
    char *plan_text_keep[4];  /* earlier SYSTEM.INI texts the plan views borrow */
    unsigned plan_text_keep_count;
    struct s9x_kept kept[S9X_MAX_KEPT];
    unsigned kept_count;
    /* A helper job did not end (S9X_PENDING): nothing more is changed or
       undone by this run, and the record stays as it is (s9xsys.h). */
    int restoring;           /* a saved original goes back over Setup's file */
    int inf_waits;           /* an INF is deleted only at the next start: so are driver files */
    int owed;                /* what runs differs from what the next start loads: a
                                job asked with nocm, or a restored binding, that no
                                undo has taken back */
    int undo_stuck;          /* a job's own undo left something: the debt stays */
    int asks;                /* the run ends asking for the restart */
    int changes;             /* this run changed something Windows reads when it starts
                                (s9xrun.c, the engine's table) */
    int live_job;            /* ... and a device job changed what runs: no undo ends that */
    int earlier;             /* the restart of an earlier run is not known to have come */
    int take_out;            /* a device is taken out by hand: 1 Setup runs again before a restart, 2 after one */
    int by_hand;             /* this /verify was not started by its Run value */
    int marked;              /* Setup or a check has run since Windows started, before this run */
    char why[S9X_PATH + 80]; /* the first reason for a restart, for the log */
    int helper_pending;

    /* The application files (s9xapp.c): the kit's settings program and
       the device types the facts show, one per Start menu item. */
    int app_in_kit, cpl_in_kit;
    int app_type[S9X_APP_TYPES];
    /* A USB screen of the package that is there, and one the record shows
       installed: the calibration item follows the choice of that part. */
    int touch_node, touch_row, touch_owned;
    const char *app_why[S9X_APP_TYPES];
    char app_group[S9X_PATH]; /* the group folder this run touched */
};

#define S9X_RDCHPS_SET  "RDCHPS.SET"
#define S9X_SMBUS_SET   "RDCHSMB.INI"
#define S9X_RECORD      "RDCH9X.REC"
#define S9X_LOCK        "RDCHSET.LCK"
#define S9X_UNINSTALL_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHid"
#define S9X_RUNONCE_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define S9X_RUNONCE_VALUE "RDCWinHid"
/* The check at a start has the same value name here (record 0033 section 7). */
#define S9X_RUN_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define S9X_CHECK_WAIT_MS 5000UL
/* The removal's last command at the next start (record 0033 section 8). */
#define S9X_RMDIR_VALUE "RDCWinHidFolder"
#define S9X_VXD_KEY "System\\CurrentControlSet\\Services\\VxD\\RDCHID"
#define S9X_SETTINGS_KEY "Software\\RDC\\WinHid"
/* Not below the settings, which /purge deletes in the middle of a removal. */
#define S9X_FOLDER_KEY "Software\\RDC\\WinHid Setup"
#define S9X_PLATFORM_SETUP_KEY "Software\\RDC\\Platform\\Setup"
#define S9X_ENUM "Enum"
#define S9X_CLASS "System\\CurrentControlSet\\Services\\Class"
/* What a run says when a helper job did not end within the unattended
   bound (S9X_PENDING): nothing more was changed, the lock and record
   stay, and a rerun after a restart finishes or undoes the work. */
#define S9X_TEXT_RESTART "Windows must restart to finish RDC WinHID Setup."
/* Windows 95: an rdc-winwdm that is there but older than the part needs. */
#define S9X_TEXT_WDMKIT_OLD \
    "The installed rdc-winwdm is too old. Install a newer version, restart Windows, then run Setup again."
#define S9X_TEXT_HELPER_PENDING \
    "A device installation did not finish in the time allowed and may still be running. " \
    "Setup stopped and changed nothing more. Restart Windows, then run Setup again to " \
    "finish or undo the installation."
#define S9X_TEXT_JOY_FILES \
    "Game pads: Windows' own joystick driver is missing. Run Setup again without /yes, with the Windows 95 CD ready."
#define S9X_TEXT_JOY_FULL \
    "Game pads: no joystick is free. In Control Panel, Joystick, set one to None, then run Setup again."
#define S9X_TEXT_UNRESOLVED \
    "A selected component is not installed yet. Run Setup again to finish it, " \
    "or clear it there."
/* The check at the first start, when the driver serves no pointer
   (s9x_no_pointer). The install folder stands between the two parts. The
   driver can start late, so the check waits this long for it. */
#define S9X_POINTER_WAIT_S 15
#define S9X_TEXT_NO_POINTER \
    "RDC WinHID could not get the touch pad or mouse on the PS/2 port to work. Restart Windows. "
#define S9X_TEXT_NO_POINTER_END \
    "Without a mouse: close this message with Enter, press Ctrl+Esc, choose Run, type "
/* Between the two, by whether the second check hands the device back itself
   (s9x_ps2_alone). */
#define S9X_TEXT_NO_POINTER_BACK \
    "If it still does not work after that, Windows takes the device back by itself. " \
    "You can also remove RDC WinHID. "
#define S9X_TEXT_NO_POINTER_KEPT \
    "If it still does not work, remove RDC WinHID: the device then goes back to Windows. "
#define S9X_TEXT_NO_POINTER_RUN "\\SETUP.EXE /uninstall and restart Windows when Setup is done."
/* The second such check (record 0033 section 7): the device is Windows' again. */
#define S9X_TEXT_HANDED_BACK \
    "RDC WinHID could not get the touch pad or mouse on the PS/2 port to work, so Windows has " \
    "its own driver for it again. Restart Windows. To get the features back, run Setup once more. " \
    "Without a mouse: close this message with Enter, press Ctrl+Esc, choose Shut Down, then Restart."
/* WININIT.INI still holds work on these files (s9x_queue_clash). */
#define S9X_TEXT_QUEUED \
    "An earlier change to these files finishes when Windows restarts. " \
    "Restart Windows, then run Setup again."

/* s9xkind.c: Windows' name of a device, its first ID and, returned, the INF or
   loader of its driver. */
const char *s9x_device_facts(const struct s9x_eng *, const struct s9x_dev *, char name[80], char id[120]);
/* s9xview.c: keeps a line of the report as codes for the window. */
void s9x_view_note(struct s9x_eng *, const char *what, const char *path);
/* s9xtalk.c: the window is told of a step (enum wiz_step) and of the kind of
   its device (enum wiz_kind, -1 none), and that Windows can ask something. */
/* The choice again from the facts there are now, then the plan. */
int s9x_plan_now(struct s9x_eng *);
void s9x_step(struct s9x_eng *, int step, int kind);
void s9x_asks(struct s9x_eng *, int on);

/* s9xeng.c: facts, components, planning, the text of the plan. */
int s9x_facts(struct s9x_eng *);

/* The folder of the installation (s9xdir.c, record 0050). */
int s9x_dir_set(struct s9x_eng *, const char *dir);
int s9x_find_folder(struct s9x_eng *);
enum setup_folder_code s9x_folder_refusal(struct s9x_eng *);
void s9x_folder_say(const struct s9x_eng *, enum setup_folder_code, char *out, unsigned size);
int s9x_folder_made(struct s9x_eng *);
int s9x_folder_other(const struct s9x_eng *);
int s9x_folder_note(struct s9x_eng *);
int s9x_folder_forget(struct s9x_eng *);
/* This version of Windows keeps its USB touch screens (S9X_USB_SCREENS_*). */
int s9x_screens_off(const struct s9x_eng *);
int s9x_plan_pointing(struct s9x_eng *, int uninstall);
void s9x_components(struct s9x_eng *);
#define S9X_UNTRIED_INF "RDCTCH9U.INF"
#define S9X_APPLE_INF   "RDCUTAP9.INF"
/* The INF of a group, and the component its devices go with. */
const char *s9x_untried_inf(int group);
enum s9x_comp_id s9x_untried_comp(int group);
/* A device the row takes by its untried id alone. */
int s9x_comp_untried(const struct s9x_comp *, const struct s9x_dev *);
/* The record holds the untried INF. */
int s9x_untried_recorded(const struct s9x_eng *, int group);
void s9x_untried_apply(struct s9x_eng *);
/* The planner's removal plan for the parts in e->retire alone. */
int s9x_plan_retire(struct s9x_eng *);
/* The I2C bus driver is at least the first client-free build. */
int s9x_bus_new_enough(const struct rdchup_version *);
void s9x_describe(struct s9x_eng *, struct s9x_buf *);
#ifdef S9X_FAMILY_95
/* The I2C row places its bus files: a controller is listed in ds, or an
   earlier run staged the bus INF. */
int s9x_bus_places(struct s9x_eng *, const struct s9x_devs *ds);
#endif
void s9x_describe_retire(struct s9x_eng *, struct s9x_buf *);
int s9x_windowed(const struct s9x_eng *);
void s9x_describe_page(struct s9x_eng *, struct s9x_buf *);
void s9x_set_labels(struct s9x_eng *);
const char *s9x_page_label(struct s9x_eng *, const char *path, const char *other, char *out,
                           unsigned size);
/* The pointing parts installed now (S9X_P_*), and a connection's name. */
unsigned s9x_parts_now(struct s9x_eng *);
const char *s9x_conn_label(int role);
void s9x_eng_free(struct s9x_eng *);
int s9x_folder_ok(const char *version_number, int *edition);
int s9x_load_backups(struct s9x_eng *);
int s9x_rdchps_side(const char *path, char *out, unsigned size);
int s9x_refresh(struct s9x_eng *);
/* Every fact again under the lock (record 0033 section 4), and the
   concrete plan: the plan text and what it was made from. */
int s9x_refacts(struct s9x_eng *);
int s9x_fingerprint(struct s9x_eng *, char hex[65]);
/* Nonzero for an SMBus controller with a part of what a stopped job of this
   Setup wrote. */
int s9x_bind_was_cut(struct s9x_eng *, const struct s9x_dev *);
/* 1 the platform's Setup owns the bus files, 0 it does not, -1 unknown
   (record 0019 section 4: unreadable ownership leaves them alone). */
int s9x_platform_owner(struct s9x_eng *);
int s9x_vxd_plan(const struct s9x_eng *);
int s9x_remove_component(struct s9x_eng *, const char *id);
#define S9X_INF_COPIES 256U
int s9x_adopt_copies(struct s9x_eng *, const char *id);
int s9x_pad_id(const char *path, char *id, unsigned size);
int s9x_stale_copies(struct s9x_eng *, const char *staged);
int s9x_stage_pads(struct s9x_eng *, const struct s9x_comp *, const struct s9x_devs *,
                   const char *skip, char *staged, unsigned size);
int s9x_row_live(struct s9x_eng *, const struct s9x_obj *, const struct s9x_dev *);
/* 1 when the class key was written from the row's INF, by its bytes. */
int s9x_from_our_inf(struct s9x_eng *, const struct s9x_obj *, const struct s9x_dev *);
int s9x_adopt_later(struct s9x_eng *, const char *id, const struct s9x_devs *);
/* The I2C bus row out, by the same fresh platform Setup record check on
   every path: 1 done or left to the platform's Setup, 0 failed, -1
   unresolved (ownership unreadable; nothing removed). */
int s9x_remove_i2c(struct s9x_eng *);
int s9x_no_pointer(struct s9x_eng *);
int s9x_ps2_alone(struct s9x_eng *);
int s9x_check_installed(struct s9x_eng *, int this_run_only);
int s9x_probe(struct s9x_eng *);

/* s9xlog.c: what goes to the log (logging only). */
void s9x_log_clean(const char *in, char *out, unsigned size);
void s9x_logf(const struct s9x_sys *, const char *a, const char *b, const char *c);
void s9x_log_lines(const struct s9x_sys *, const char *tag, const char *text);
void s9x_log_wrap(const struct s9x_sys *, struct s9x_sys *out, const char *windir, const char *kitroot);
void s9x_log_snapshot(void);
void s9x_log_end(void);
/* s9xkind.c: the Devices page's rows as found, and those that are ticked. */
void s9x_log_found(const struct s9x_eng *);
void s9x_log_chosen(const struct s9x_eng *, const char *by);
void s9x_asked_missing(struct s9x_eng *);

/* s9xkind.c: the choice by device kind (record 0033 section 5.1). */
void s9x_solve(struct s9x_eng *);
void s9x_describe_rows(const struct s9x_eng *, struct s9x_buf *);
int s9x_record_ahead(struct s9x_eng *);
int s9x_record_choice(struct s9x_eng *);
int s9x_exclusions(struct s9x_eng *, int driver, int add);
/* s9xser.c: the serial touch screen. */
int s9x_serial_port(struct s9x_eng *);
int s9x_serial_done(struct s9x_eng *);
int s9x_serial_served(struct s9x_eng *);
int s9x_serial_there(struct s9x_eng *);
int s9x_serial_pending(struct s9x_eng *);
int s9x_serial_settings(struct s9x_eng *, int driver, int add);
int s9x_serial_port_ok(struct s9x_eng *, const char *choice);
const char *s9x_serial_refusal(struct s9x_eng *);
void s9x_serial_describe(struct s9x_eng *, struct s9x_buf *);
/* s9xkind.c: the record says the serial screen is installed. */
int s9x_serial_recorded(const struct s9x_eng *);
/* s9xrem.c: 1 done, 0 failed, -1 a controller keeps the driver for now. */
int s9x_retire_pointing(struct s9x_eng *);

/* s9xfile.c: placing, restoring and removing files (record 0019 4). */
enum s9x_place { S9X_PLACED, S9X_PLACED_LATER, S9X_KEPT_SAME, S9X_KEPT_NEWER,
                 S9X_KEPT_FOREIGN, S9X_PLACE_FAILED };
int s9x_write_own(struct s9x_eng *, const char *component, const char *path,
                  const char *data, unsigned long len);
int s9x_place_file(struct s9x_eng *, const char *component, const char *src,
                   const char *dst, int foreign_policy);
#define S9X_FOREIGN_REPLACE 0 /* save the first original and replace */
#define S9X_FOREIGN_KEEP    1 /* leave it (the bus files, record 0019 4) */
/* Live files are replaced as a set Windows can finish at the next start
   (record 0033 section 6.2): files placed between open and commit go
   together, a file placed on its own is a set of one. */
void s9x_swap_open(struct s9x_eng *);
int s9x_swap_commit(struct s9x_eng *);
int s9x_replace(struct s9x_eng *, const char *path, const char *data, unsigned long len);
/* The bytes of other programs' [rename] lines Setup works beside. */
#define S9X_QUEUE_OTHERS 200UL
int s9x_queue_clash(struct s9x_eng *);
int s9x_next_check(struct s9x_eng *);
int s9x_wininit_has(struct s9x_eng *, const char *dst, const char *src);
int s9x_file_matches(struct s9x_eng *, const char *path, const char *hex);
int s9x_version_of(struct s9x_eng *, const char *path, unsigned long *ms,
                   unsigned long *ls);
int s9x_delete_or_defer(struct s9x_eng *, const char *path);
/* Removal outcomes (record 0033 section 8): settled (removed, restored
   or nothing to do), foreign (changed by someone else: named, left, no
   longer Setup's) and failed (still Setup's; the row stays). */
enum s9x_rem { S9X_REM_SETTLED, S9X_REM_FOREIGN, S9X_REM_FAILED };
enum s9x_rem s9x_remove_owned_file(struct s9x_eng *, struct s9x_obj *);

/* Undo journal (s9xfile.c). */
void s9x_drop_empty_stages(struct s9x_eng *, const char *dst);
int s9x_undo_tree(struct s9x_eng *, const char *key);
int s9x_undo_file(struct s9x_eng *, const char *path);
int s9x_undo_run(struct s9x_eng *);
int s9x_undo_class(struct s9x_eng *, const struct s9x_undo *);
void s9x_undo_forget(struct s9x_eng *);
/* Writes the record ahead of a change while the run is applying
   (record 0033 section 6.2); 1 when done or not needed. */
int s9x_rec_ahead(struct s9x_eng *);

/* s9xapply.c and s9xrem.c */
int s9x_install(struct s9x_eng *);
#ifdef S9X_FAMILY_95
void s9x_joy_facts(struct s9x_eng *);
void s9x_joy_describe(struct s9x_eng *, struct s9x_buf *);
void s9x_joy_print(const struct s9x_eng *, struct s9x_buf *);
int s9x_joy_install(struct s9x_eng *, const char *inf);
int s9x_joy_remove(struct s9x_eng *, const char *component);
int s9x_joy_check(struct s9x_eng *, const struct s9x_obj *);
int s9x_joy_begun(struct s9x_eng *);
#endif
int s9x_uninstall(struct s9x_eng *);
int s9x_no_next_check(struct s9x_eng *);
int s9x_verify(struct s9x_eng *, int after_restart);
/* A USB touch device whose driver Windows could not load or start goes back
   to the driver it had. 0 when one could not. */
int s9x_failed_starts(struct s9x_eng *);
int s9x_result(const struct s9x_outcome *);
/* The row serves the node. */
int s9x_comp_serves(const struct s9x_comp *, const struct s9x_dev *);
/* s9x_usb_owner, and for a node known by its collections alone also who
   serves those. */
enum s9x_owner s9x_node_owner(const struct s9x_eng *, const struct s9x_comp *, const struct s9x_dev *,
                              const char *own_sys);
int s9x_helper_job(struct s9x_eng *, const char *job, const char *device,
                   const char *inf, const char *section, unsigned flags,
                   struct s9x_jobres *);
int s9x_publish_ps2(struct s9x_eng *);
int s9x_delete_rdchps(struct s9x_eng *, const char *path);
int s9x_publish_smbus(struct s9x_eng *);
int s9x_smbus_describe(struct s9x_eng *, const char *instance, int over);
int s9x_smbus_is_look(const char *value);
int s9x_import_pair(struct s9x_eng *, const struct rdchup_ps2_restore *,
                    const char *dest);
int s9x_fresh_class(struct s9x_eng *, char *out, unsigned size,
                    const char *const *reserved, unsigned reserved_count,
                    const char *instance);
int s9x_apply_ini_edits(struct s9x_eng *, int backup_section_only, int skip_backup_section);
int s9x_apply_win_ini(struct s9x_eng *);
int s9x_device_install(struct s9x_eng *, const char *component, const char *enum_path,
                       const char *inf, const char *section, int planner,
                       int allocate_class);
int s9x_device_handback(struct s9x_eng *, struct s9x_obj *);
/* The nodes of a USB touch pad's or touch screen's HID collections as our
   driver own_sys needs them, or (NULL) as they were (s9xdev.c). 0 when a write
   failed. */
#define S9X_PARTS_KEEP "-"
int s9x_hid_parts(struct s9x_eng *, const char *usb, const char *own_sys);
/* At an installation: on Me a mouse left on a touch screen's third collection
   goes, for Windows to find its driver again. */
int s9x_hid_unmouse(struct s9x_eng *, const char *usb, const char *own_sys);
int s9x_own_parts(struct s9x_eng *, const char *component, const char *path); /* the same for a row's component */
int s9x_settle_jobs(struct s9x_eng *);
void s9x_file_done(struct s9x_eng *, struct s9x_obj *);
void s9x_drop_gone(struct s9x_eng *);
int s9x_undo_to(struct s9x_eng *, struct s9x_undo *mark);
void s9x_undo_drop(struct s9x_eng *, struct s9x_undo *mark);
int s9x_binding_still(struct s9x_eng *, const char *path, const struct s9x_dev *);
int s9x_find_inf(struct s9x_eng *, const char *name, char *out, unsigned size);
int s9x_class_identity(struct s9x_eng *, const char *key, char *hex);
int s9x_guard_begin(struct s9x_eng *, struct s9x_jobguard *, const char *prior_driver,
                    const char *inf);
void s9x_guard_settle(struct s9x_eng *, struct s9x_jobguard *, const char *enum_path);
void s9x_guard_commit(struct s9x_eng *, struct s9x_jobguard *);
int s9x_guard_rollback(struct s9x_eng *, struct s9x_jobguard *);
int s9x_guard_claim(struct s9x_eng *, struct s9x_jobguard *, const char *component);
void s9x_guard_free(struct s9x_eng *, struct s9x_jobguard *);
int s9x_write_record(struct s9x_eng *, const char *phase);
/* A restart is owed for why (and what); s9xrun.c. */
void s9x_owe(struct s9x_eng *, const char *why, const char *what);
int s9x_owed_earlier(struct s9x_eng *);
int s9x_debt(struct s9x_eng *);
int s9x_debt_line(struct s9x_eng *, const char *phase);
int s9x_keep_debt(struct s9x_eng *);
/* path is one of the settings program's Start menu items; s9xapp.c. */
int s9x_app_item(const char *path);
void s9x_name(struct s9x_eng *, const char *what, const char *path);

/* s9xapp.c: RDCHCF32.EXE from the kit's tools folder, the Control Panel
   applet RDCHID.CPL and the Start menu
   items. s9x_app_facts reads the device types; s9x_app_install places the
   program and the applet and adds the items the facts show; s9x_app_links adds items
   only (/verify); s9x_app_remove removes Setup's items and program;
   s9x_app_folders removes the emptied group folder at the very end. */
void s9x_app_facts(struct s9x_eng *);
/* A serial touch screen is set up: its Start menu item. */
void s9x_app_serial(struct s9x_eng *, int on);
int s9x_pad_node(const struct s9x_dev *); /* a touch pad by its PnP id */
void s9x_app_describe(struct s9x_eng *, struct s9x_buf *);
int s9x_app_install(struct s9x_eng *);
int s9x_app_links(struct s9x_eng *);
/* Places the status program and its Startup link. s9x_app_remove takes the
   component whose links and files go: "app" or "status". */
int s9x_mon_install(struct s9x_eng *);
int s9x_app_remove(struct s9x_eng *, const char *component);
void s9x_app_folders(struct s9x_eng *);

#endif
