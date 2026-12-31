/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A fake 95, 98 and Me system for the Setup engine's host tests: an
   in-memory registry with HKEY_DYN_DATA, files with in-use flags and
   versions, and a scripted RDCHDI.EXE that writes what SETUPX would. */
#ifndef T_S9XFAK_H
#define T_S9XFAK_H

#include "../s9xsys.h"

struct fval {
    struct fval *next;
    char name[128];
    unsigned long type, size;
    unsigned char *data;
};

struct fkey {
    struct fkey *next, *child;
    char name[128];
    struct fval *vals;
};

#define FMAX_FILES 400

struct ffile {
    char path[260];
    unsigned char *data;
    unsigned long len;
    int inuse, has_ver, used;
    unsigned long ms, ls;
};

/* H_PENDING: the job does not end within the unattended bound; the
   fake then refuses every change, as the Win32 table does (s9xsys.h). */
/* Registry changes stay in memory until reg_flush: with fake_lazy set a
   power cut loses the others, without it Windows had written each one. A
   run of the tests starts with all of it on the disk (fake_reg_written).
   fake_cut: the power goes now, whatever ran before. */
extern int fake_lazy;
/* With fake_undead 1 or 2 a power cut brings back what file_delete deleted
   (s9xwin.c, w_file_delete); fake_settled: Windows ended well, and wrote
   everything. */
extern int fake_undead;
struct fake;
void fake_reg_written(struct fake *);
void fake_cut(struct fake *);
void fake_settled(struct fake *);
void fake_backup(struct fake *, struct fkey *);
void fake_restore(struct fake *, struct fkey *);

enum helper_mode { H_NORMAL, H_ABSENT, H_REFUSE, H_FAIL_DEVICE, H_PENDING };

struct fake {
    struct fkey hklm, hkdd;
    struct fkey disk;           /* HKLM as the disk has it (fake_lazy) */
    struct ffile files[FMAX_FILES];
    char dirs[64][260];
    unsigned ndirs;
    int look_says;              /* look_folder's answer for every folder */
    unsigned long longest;      /* the longest name of the volume; 0: 255 */
    enum helper_mode helper;
    char fail_device[260];      /* H_FAIL_DEVICE: this Enum path fails */
    char no_start[32];          /* a device bound to this NTMPDriver gets problem code start_problem */
    unsigned char start_problem;
    char fail_copy[260];        /* file_copy to this path fails */
    int jobs;
    char last_job[2048];
    char back_job[2048];        /* the last that names Windows' HIDDEV.INF */
    /* The devices of the install jobs without nocm, a line each: the real
       helper's DiInstallDevice stops and re-adds such a devnode at once. */
    char live_installs[2048];
    /* After the next job the first writes of a value of this name fail, twice:
       a tree restore tries again. */
    char fail_after_job[32], fail_once[32];
    int fail_once_times;
    /* dir_after_job: after the next install job the first folder listing
       fails (dir_fails). */
    int dir_after_job, dir_fails;
    int nocm_restarts;          /* a nocm job answers installed-restart, as
                                   the real helper does */
    long live_allocs;
    char logtext[524288];
    unsigned loglen;
    int verbose;
    /* The Start menu and the running driver's device records. */
    int stops;                  /* times the status program was asked to end */
    int no_programs;            /* programs_dir answers S9X_ABSENT */
    const char *programs;       /* another profile's Programs folder, else 0 */
    int fail_link;              /* shortcut_create fails */
    const unsigned char *link_bytes;    /* what shortcut_create writes, when not 0 */
    unsigned long link_len;
    unsigned char evidence[4096];
    unsigned long evidence_len; /* 0: RDCHID.VXD serves a plain PS/2 mouse */
    int evidence_empty;         /* ... it answers with no device */
    int driver_dead;            /* ... it does not run */
    int driver_late;            /* ... it lists its devices after so many seconds */
    unsigned long waited_ms;
    int mark;                   /* start_mark: gone with the next start */
    int no_mark;                /* ... it cannot be made */
    int driver_asks;
    /* Interruptions: with crash_after N the Nth change (registry, file,
       helper job) and every one after it does not happen, as after a
       power cut; changes counts them. fail_alloc_at N fails the Nth
       allocation. */
    unsigned long crash_after, changes, allocs, fail_alloc_at;
    int crashed;
    /* The lock: lock_running, another Setup holds it; outstanding, a
       helper job left by a run may still run (H_PENDING sets it). */
    int lock_running, outstanding, lock_held;
    /* Short paths: a long path component gets an 8.3 alias here;
       no_short makes short_path fail, bad_short gives a long name. */
    int no_short, bad_short;
    char refuse_dir[260];       /* the helper in this folder is another version's */
    char short_long[8][260], short_brief[8][260];
    unsigned nshort;
    /* fail_after_write: an H_FAIL_DEVICE install writes its keys and its
       INF copy before it reports failure, as SETUPX can. fail_subkey:
       reg_subkey of this key fails. on_job_*: when the next helper job
       starts the value is set (Windows binding another device meanwhile). */
    int fail_after_write;
    char fail_subkey[260];
    char on_job_key[260], on_job_name[64], on_job_value[260];
    /* pend_job N: the Nth helper job does not end (as H_PENDING) while
       the earlier ones run normally. frozen counts the changes refused
       while a job is outstanding: a run that stops at once tries none.
       fail_write: file_write to this path fails; fail_rename: so does
       every rename to this path, while other changes work. tear_dir: a write under
       this folder that a crash stops leaves its first half in place, as
       a power cut can. */
    int pend_job;
    unsigned long frozen;
    char fail_write[260];
    char fail_rename[260];
    char tear_dir[260];
    int on_job_skip;            /* jobs before the one on_job_* waits for */
    char on_write[64];          /* on_job_* happens at the next write of a file
                                   with this text instead */
    int fail_install_only;      /* H_FAIL_DEVICE: a remove job works */
    int fail_set;               /* so many changes on, one value is not written */
    char fail_get[32];          /* a value of this name cannot be read */
    char fail_del[32];          /* a value of this name cannot be deleted */
    int fail_write_skip;        /* writes to fail_write that still work, then one fails */
    int fail_flush;             /* reg_flush fails */
    /* A value deleted under guard_del while the disk's guard_key lacks
       guard_name counts in unguarded. hollow_install: an install job says
       "installed" and writes nothing. */
    char guard_del[260], guard_key[260], guard_name[32];
    int unguarded, hollow_install;
    /* With vcache set the flushed registry stays in the disk cache until
       disk_flush; early counts file changes made meanwhile. */
    int vcache, reg_cached, early, disk_flushes, fail_disk_flush;
    char fail_size[260];        /* file_size of this path fails */
    int fail_copy_torn;         /* fail_copy leaves part of the file */
    int unlisted;         /* SETUPX leaves SMBus controllers out of its list */
    int gone_at_job;           /* the device leaves as a remove job starts */
    int numbered_copies;        /* the first Windows 95: a copy of a job's INF is INF\OEMn.INF */
    int maker_names;         /* 98: RDCMOU.INF's copy has a long name, recorded as RETROD~1.INF */
    char other_inf[260];        /* a file another install makes during a job */
    /* unplug_dev leaves as this file is copied. */
    char unplug_src[260], unplug_dev[260];
};

void fake_init(struct fake *, struct s9x_sys *);
void fake_free(struct fake *);
void fake_reg_set(struct fake *, int dyn, const char *key, const char *name,
                  unsigned long type, const void *data, unsigned long size);
void fake_reg_str(struct fake *, const char *key, const char *name, const char *value);
void fake_reg_key(struct fake *, const char *key);
int fake_dir_listed(struct fake *, const char *path);
void fake_problem(struct fake *, const char *path, unsigned char code);
int fake_reg_get_str(struct fake *, const char *key, const char *name, char *out, unsigned size);
int fake_key_exists(struct fake *, int dyn, const char *key);
void fake_reg_delete_tree(struct fake *, int dyn, const char *key);
void fake_reg_delete_value(struct fake *, const char *key, const char *value);
void fake_file(struct fake *, const char *path, const void *data, unsigned long len);
void fake_text(struct fake *, const char *path, const char *text);
struct ffile *fake_find(struct fake *, const char *path);
void fake_version(struct fake *, const char *path, unsigned long ms, unsigned long ls);
void fake_delete(struct fake *, const char *path);
/* Present device: Enum key, ids and an HKEY_DYN_DATA entry. */
void fake_device(struct fake *, const char *path, const char *ids, int present);
/* It is unplugged: its Enum key stays, its HKEY_DYN_DATA entry goes. */
void fake_unplug(struct fake *, const char *path);
/* An order-independent text of the registry and files, for comparisons. */
char *fake_snapshot(struct fake *);
const char *fake_log(struct fake *);
/* Windows started again: the crash cleared, a lock file stays but no
   Setup holds it, no helper job runs. */
void fake_power_on(struct fake *);

#endif
