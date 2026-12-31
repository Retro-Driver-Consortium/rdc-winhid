/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The system layer of the 95, 98 and Me Setup engine (record 0033).
   The engine (s9x*.c other than s9xwin.c and s9xmain.c) is C89 with no
   Windows header and reaches the system only through this table, so the
   host tests run it against a fake system. s9xwin.c is the Win32 table.
   Paths are full Windows paths; registry keys are relative to their root
   with backslashes and no leading or trailing backslash. */
#ifndef S9XSYS_H
#define S9XSYS_H

#include "rdchkind.h"
#include "setupargs.h" /* enum setup_folder_code */

/* Return codes of the table's functions. */
#define S9X_OK      0
#define S9X_ABSENT  1   /* no such key, value, file or index past the end */
#define S9X_INUSE   2   /* the destination is open; defer to WININIT.INI */
#define S9X_SMALL   3   /* buffer too small; *size holds what is needed */
#define S9X_EXISTS  4   /* exclusive create found the file */
/* A helper job that did not end within the unattended bound: the helper
   may still be changing the system, so its outcome is unknown. Once a
   job is outstanding the table refuses every change (S9X_FAIL) and every
   later job and lock (S9X_PENDING) until the helper is known to have
   stopped, which a later run finds out (lock). */
#define S9X_PENDING 5
#define S9X_FAIL   (-1)

enum s9x_root { S9X_HKLM, S9X_HKDD };

/* Registry value types as Windows numbers them. */
#define S9X_REG_SZ     1UL
#define S9X_REG_BINARY 3UL
#define S9X_REG_DWORD  4UL
#define S9X_REG_EXPAND_SZ 2UL
#define S9X_REG_MULTI_SZ  7UL

#define S9X_PATH 260
#define S9X_SECTOR 512UL

struct s9x_sys {
    void *ctx;

    /* Registry. Subkeys and values are enumerated by index from 0. */
    int (*reg_subkey)(void *ctx, enum s9x_root root, const char *key,
                      unsigned long index, char *name, unsigned size);
    int (*reg_value_at)(void *ctx, enum s9x_root root, const char *key,
                        unsigned long index, char *name, unsigned name_size,
                        unsigned long *type, unsigned char *data,
                        unsigned long *size);
    int (*reg_get)(void *ctx, enum s9x_root root, const char *key,
                   const char *value, unsigned long *type,
                   unsigned char *data, unsigned long *size);
    /* Writes are HKLM only. reg_set creates missing keys. A NULL or empty
       value name is the key's default value. */
    int (*reg_set)(void *ctx, const char *key, const char *value,
                   unsigned long type, const unsigned char *data,
                   unsigned long size);
    int (*reg_delete_value)(void *ctx, const char *key, const char *value);
    int (*reg_delete_tree)(void *ctx, const char *key); /* key and subkeys */

    /* Files. file_read fills at most cap bytes; S9X_SMALL with *len set
       when the file is larger. file_write replaces the whole file.
       file_copy copies and overwrites; S9X_INUSE when the destination is
       open. file_create_new creates an empty file exclusively. */
    int (*file_size)(void *ctx, const char *path, unsigned long *size);
    int (*file_read)(void *ctx, const char *path, unsigned char *buf,
                     unsigned long cap, unsigned long *len);
    int (*file_write)(void *ctx, const char *path, const void *data,
                      unsigned long len);
    int (*file_copy)(void *ctx, const char *src, const char *dst);
    /* S9X_EXISTS when dst exists: Windows 95 has no rename that replaces
       (its MoveFileEx is not implemented), so the table never deletes
       dst first and s9x_write_safe keeps a recoverable generation. */
    int (*file_rename)(void *ctx, const char *src, const char *dst);
    int (*file_delete)(void *ctx, const char *path);
    int (*file_create_new)(void *ctx, const char *path);
    /* The VS_FIXEDFILEINFO file version; S9X_ABSENT with no resource. */
    int (*file_version)(void *ctx, const char *path, unsigned long *ms,
                        unsigned long *ls);
    int (*make_dir)(void *ctx, const char *path); /* S9X_OK if it exists */

    /* Runs RDCHDI.EXE from helper_dir with the job text, waits for it and
       returns the whole result file in result. S9X_FAIL when it could not
       be started or wrote no result file. */
    int (*helper)(void *ctx, const char *helper_dir, const char *job,
                  char *result, unsigned size);
    /* (S9X_PENDING from helper: see the return codes above.) */

    /* Memory for the engine (no C runtime in the shipped image). */
    void *(*alloc)(void *ctx, unsigned long size);
    void (*release)(void *ctx, void *block);

    /* One log line without its line end (RDCHINST.LOG, record 0011 3). */
    void (*log)(void *ctx, const char *line);

    /* Added for the engine. reg_create_key is HKLM only and creates the
       missing parents too (an exported key may have no values). */
    int (*reg_create_key)(void *ctx, const char *key);
    /* Files only, by index from 0, stable while the folder is unchanged;
       the bare name. S9X_ABSENT past the end or with no such folder. */
    int (*dir_entry)(void *ctx, const char *dir, unsigned long index,
                     char *name, unsigned size);
    /* An empty folder; S9X_ABSENT if missing, S9X_FAIL if not empty. */
    int (*remove_dir)(void *ctx, const char *path);

    /* Added for the application files and their Start menu items. The
       Programs folder of the Start menu of the user running Setup;
       S9X_ABSENT when Windows names none. */
    int (*programs_dir)(void *ctx, char *out, unsigned size);
    /* The Startup folder of the same Start menu; S9X_ABSENT likewise. */
    int (*startup_dir)(void *ctx, char *out, unsigned size);
    /* A shell link at link (a full path ending .LNK; its folder exists)
       starting target with args in workdir, desc its comment; it replaces
       a file there. A link is a file: file_delete removes it. */
    int (*shortcut_create)(void *ctx, const char *link, const char *target,
                           const char *args, const char *workdir,
                           const char *desc);
    /* The records RDCHCTL_LIST_DEVICES returns from the running RDCHID.VXD
       (rdchdiag.h, RDCH_EV_*), all of them in buf; S9X_ABSENT when it does
       not answer. Opening the VxD by name loads it when it is not running,
       so the engine asks only after a restart started the installed one. */
    int (*driver_devices)(void *ctx, unsigned char *buf, unsigned long cap,
                          unsigned long *len);
    /* Lets the rest of Windows run for ms milliseconds. */
    void (*wait_ms)(void *ctx, unsigned long ms);

    /* Added for the helper's paths: the short (8.3) form of an existing
       file's full path, as GetShortPathName gives it. The helper takes
       only 8.3 path components (record 0033 section 2), and a Windows or
       kit folder may have a long name. S9X_ABSENT with no such file. */
    int (*short_path)(void *ctx, const char *path, char *out, unsigned size);
    /* Added for interrupted runs. take 1: hold the Setup lock at path for
       this process (S9X_OK), S9X_EXISTS while another running Setup holds
       it, S9X_PENDING while a helper job an earlier run left outstanding
       may still run. A lock file no running Setup holds (a crash, a power
       cut) is taken over: the record says what the run left. take 0:
       release and remove it; S9X_PENDING keeps it while this run's job
       is outstanding. */
    int (*lock)(void *ctx, const char *path, int take);
    /* Added for WININIT.INI: writes len bytes over the start of an
       existing file, which is never cut short and grows if it must.
       Within the first S9X_SECTOR bytes that is one write of one sector
       of the disk: a stop leaves the old bytes or the new ones. */
    int (*file_patch)(void *ctx, const char *path, const void *data, unsigned long len);
    /* Every registry change so far is on the disk when it returns S9X_OK.
       Windows writes the registry later by itself, so a power cut loses
       changes not flushed; s9x_run calls this before each file change that
       follows one (s9xrun.c). File contents and names, by contrast, are on
       the disk when their function returns, a rename's new name as far as
       flushing the file under it makes it so. */
    int (*reg_flush)(void *ctx);
    /* Writes the system's disk cache of the Windows volume, and of the
       kit folder's where it is another, to the disk. */
    int (*disk_flush)(void *ctx);

    /* Asks the running status program to end and waits until it has: 1 when
       one did. May be absent. */
    int (*stop_status)(void *ctx);

    /* For the log alone; each may be absent. The local date and time as "YYYY-MM-DD HH:MM:SS" and
       one line on the machine (code page, language, processor, Windows'
       own version text); milliseconds since Windows started. */
    void (*host_info)(void *ctx, char *when, unsigned when_size, char *machine, unsigned machine_size);
    unsigned long (*ticks)(void *ctx);

    /* A mark that lasts until Windows starts again, over logoffs and the end
       of this process: 1 it is there, 0 it is not. set: makes it, and 0 is
       then that it could not be made. */
    int (*start_mark)(void *ctx, int set);

    /* Nonzero where c is the first byte of a two byte character of this
       system's code page. May be absent. */
    int (*lead_byte)(void *ctx, unsigned char c);

    /* Windows 95: the HID class stand-in's game pads (record 0037, section
       8): 1 it shows one, 0 it answers and shows none, -1 it does not
       answer. May be absent. */
    int (*hid_pads)(void *ctx);

    /* Where the log of this run is; empty for none. May be absent. */
    void (*log_path)(void *ctx, char *path, unsigned size);

    /* What is at the folder path (S9X_LOOK_*), and the longest name its
       volume takes. Setup's own lock file counts as nothing. May be absent. */
    int (*look_folder)(void *ctx, const char *path, unsigned long *longest);
    /* The folder of the installation, for the helper's job files and the
       disk cache; again whenever it changes. May be absent. */
    void (*at_folder)(void *ctx, const char *path);
};

/* look_folder. NO_DISK: no such drive, or no local hard disk (also a letter
   made by SUBST, which the next start does not have). */
#define S9X_LOOK_NONE 0
#define S9X_LOOK_EMPTY 1
#define S9X_LOOK_HELD 2
#define S9X_LOOK_NO_DISK 3
#define S9X_LOOK_FAIL 4
#define S9X_LOOK_EMPTIED 5      /* only files without content: a power cut brings deleted ones back so */

/* USB touch screens on Windows 95. RDCHID.VXD moves their pointer (record
   0040). 0: Setup does not offer them and leaves each to the HID driver it
   has. Serial and I2C screens are not concerned. */
#define S9X_USB_SCREENS_95 1
/* The same on Windows Me. On there, as on 98 and 98 SE: RDCHID.VXD guards
   VMOUSE.VXD (docs/issues/0010), and RDCTOUCH.SYS shows one mouse collection
   (docs/issues/0014). */
#define S9X_USB_SCREENS_ME 1

/* What the entry knows before the engine runs. */
struct s9x_env {
    char windir[S9X_PATH];     /* GetWindowsDirectory */
    char sysdir[S9X_PATH];     /* GetSystemDirectory */
    char sysdrive[4];          /* "C:" */
    char kitdir[S9X_PATH];     /* the folder SETUP.EXE runs from */
    char kitroot[S9X_PATH];    /* its parent, holding SHA256.TXT */
    char version_number[32];   /* CurrentVersion\VersionNumber */
    int usb_screens_95;        /* S9X_USB_SCREENS_95; the tests run both ways */
    int usb_screens_me;        /* S9X_USB_SCREENS_ME */
};

/* Room for the folder to install in: SETUP_FOLDER of
   src/nt/setup/setupargs.h (record 0050). */
#define S9X_FOLDER_SIZE 84
/* A sentence of setup_folder_sentence and the folder. */
#define S9X_FOLDER_SAID (S9X_PATH + 160)
/* Draft text. */
#define S9X_TEXT_FOLDER_WRITE "Setup cannot write in this folder: "

/* Switches of record 0033 section 3.1. A member counts as given when it
   is 1; sw holds /ADD: and /DROP: (record 0011 section 3.5.8). */
struct s9x_options {
    int list, yes, uninstall, upgrade, vxdonly, purge, verify, nopause;
    struct rk_switches sw;
    const char *log_path;
    int serial, noserial;    /* /serial= and /noserial (record 0011 7.6.9) */
    char serial_choice[40];  /* "COMn [baud] [controller]" */
    char folder[S9X_FOLDER_SIZE]; /* /DIR=, by setup_folder_text; empty: not given */
    int untried_touch;       /* /panels: also those USB touch devices */
    int untried_apple;       /* /apple: also the Apple USB trackpads */
};

/* The rows of the choice (s9xkind.c), one per kind of rdchkind.h in its
   order, as the entry's dialog shows them while choose runs. mark: 'x'
   ticked, ' ' not, '-' not available, '*' ticked and locked. A row changes
   only with ' ' or 'x'; every other row may change with it. refusal: why
   the choice cannot be applied, or NULL. */
struct s9x_eng;
#define S9X_ROW_STATE 160
const char *s9x_kind_label(int kind);
char s9x_row_mark(const struct s9x_eng *, int kind);
void s9x_row_state(const struct s9x_eng *, int kind, char *out, unsigned size);
int s9x_row_toggle(struct s9x_eng *, int kind);
const char *s9x_choice_refusal(struct s9x_eng *);
/* The row of the serial touch screen: its check box, port and controller. */
const char *s9x_serial_why(const struct s9x_eng *);
void s9x_serial_row(struct s9x_eng *, int *on, int *usable, char port[8], char controller[16]);
void s9x_serial_choose(struct s9x_eng *, int on, const char *port, const char *controller);
/* The row of an I2C touch pad or touch screen Setup cannot detect. */
void s9x_i2c_row(const struct s9x_eng *, int *on, int *offered);
void s9x_i2c_choose(struct s9x_eng *, int on);
/* 1 where this Setup serves I2C and the computer has no I2C controller. */
int s9x_i2c_none(const struct s9x_eng *);
/* The Devices page's rows by connection, in its order; the serial screen has
   its own controls. found: 1, 0, or -1 where Setup cannot tell. detail: the
   devices and what else the row has to say, on lines. */
#define S9X_CONN_DETAIL 600
struct s9x_conn {
    const char *label;
    int found, usable, on;
    char detail[S9X_CONN_DETAIL];
    /* The same as facts, for s9xview.c. */
    int role;           /* enum rk_role the finding is of */
    int blind;          /* nothing here can look for it: a tick is the user's word */
    int devices;        /* how many are there; device: the first, of e->devs, or -1 */
    int device;
    int installed;
    int waits;          /* a product it needs is missing: S9X_WAITS_* */
    const char *why;    /* "WHY_..." of why_text, or 0 */
};
#define S9X_WAITS_WINWDM 1
#define S9X_WAITS_OLD 2     /* rdc-winwdm is there and too old */
#define S9X_WAITS_USB 3     /* rdc-usb-windows */
#define S9X_WAITS_BUS 4     /* the I2C bus driver */
int s9x_conn_count(const struct s9x_eng *);
void s9x_conn_row(const struct s9x_eng *, int index, struct s9x_conn *);
void s9x_conn_toggle(struct s9x_eng *, int index, int on);
/* The window shows the rows: its plan names them, not the engine's kinds. */
void s9x_conn_mode(struct s9x_eng *);
/* Before the page is first shown: only what is installed stays ticked. */
void s9x_conn_start(struct s9x_eng *);
/* The page was accepted: the rows left clear are recorded. */
void s9x_conn_accept(struct s9x_eng *);
/* The rows of the untried devices (record 0030), as struct setup_untried of
   the NT Setup: one row for each group, never ticked by Setup itself. found:
   one of the group is there; usable: the box can be changed. */
struct s9x_untried {
    const char *label, *description;
    int found, usable, on;
    int group, installed, device;       /* S9X_UNT_*; the first device or -1 */
};
int s9x_untried_count(const struct s9x_eng *);
void s9x_untried_row(const struct s9x_eng *, int index, struct s9x_untried *);
void s9x_untried_choose(struct s9x_eng *, int index, int on);
/* The present ports, one a call from *at = 0; 0 at the end. */
int s9x_serial_port_at(struct s9x_eng *, unsigned *at, char name[8]);
/* The folder for the window (record 0050): the present one, fixed where it is
   that of an installation; the one Setup suggests; choose takes text, or says
   why not and writes nothing. */
const char *s9x_folder_shown(const struct s9x_eng *, int *fixed);
int s9x_folder_default(const struct s9x_eng *, char *out, unsigned size);
enum setup_folder_code s9x_folder_choose(struct s9x_eng *, const char *text);

/* The interim window until the NSIS front end (record 0033 3.1). */
/* confirm: back to the rows; only after choose was called. */
#define S9X_BACK 2

struct s9x_ui {
    void *ctx;
    void (*out)(void *ctx, const char *text);       /* /list and results */
    int (*confirm)(void *ctx, const char *plan);    /* 1 apply, 0 cancel, S9X_BACK */
    int (*ask_restart)(void *ctx, const char *why); /* 1 restart now */
    int (*choose)(void *ctx, struct s9x_eng *);     /* the rows: 1 next, 0 cancel */
    /* Opens what out writes to, before any fact is read: Windows writes
       SYSTEM.INI when its first console opens. */
    void (*open)(void *ctx);
    int window; /* out is the wizard's Finish page: results in words */
    /* A sentence the user reads before the next page; without it, out. */
    void (*tell)(void *ctx, const char *text);
    /* Before confirm: nonzero where the plan asked about only installs, so
       that the page's button can say so. May be absent. */
    void (*asks)(void *ctx, int installs);
    /* The Setup window, instead of confirm, choose, tell and ask_restart, and
       of out for the result: s9xview.h. Absent: the ones above. */
    const struct s9x_pages *pages;
};

/* The Finish page's words for a result code: Windows NT Setup's. */
const char *s9x_result_page(int code);

/* Result codes of record 0011 section 3.2. */
int s9x_run(const struct s9x_sys *sys, const struct s9x_env *env,
            const struct s9x_options *opt, const struct s9x_ui *ui);

#endif
