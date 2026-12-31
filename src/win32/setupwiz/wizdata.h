/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What a Setup engine tells the Setup window, and what it is told back. Codes
 * only: every sentence is the window's (wiztext.c). Text goes through where it
 * is a name, a path, a number of Windows', or the whole plan under Details.
 * A structure is cleared before it is filled, so 0 is always the plain case.
 * Codes are kept nowhere, so they can change between builds. */
#ifndef RDC_WIZDATA_H
#define RDC_WIZDATA_H
#include <windows.h>

/* ---- devices ---- */
enum wiz_kind {
    WK_PS2, WK_SMBUS, WK_I2C, WK_GAMEPAD, WK_TOUCHPAD, WK_SCREEN, WK_PANELS, WK_APPLE, WK_ELAN,
    WK_SERIAL, WK_KINDS
};
enum wiz_found { WF_MISSING, WF_FOUND, WF_BLIND /* this Windows cannot tell */ };
enum wiz_server { WS_NONE, WS_WINDOWS, WS_MAKER, WS_OURS, WS_OURS_AWAY /* not plugged in */,
    WS_UNKNOWN /* could not be read */ };
/* Why a row cannot be ticked, or what is to be known about one that can. */
enum wiz_reason {
    WR_NONE,
    WR_MAKER,           /* stays with its maker's driver */
    WR_WINDOWS,         /* stays with Windows' driver */
    WR_TICK_YOURSELF,   /* can be ticked; Windows serves it and it works */
    WR_INSTALLED,       /* only the removal of everything takes it out */
    WR_AWAY,            /* installed, not plugged in */
    WR_LOOK_HARDER,     /* can be ticked; Setup could not look for it now */
    WR_NEEDS_BOTH, WR_NEEDS_WINWDM, WR_NEEDS_USB, WR_WINWDM_OLD, WR_WINWDM_HOST,
    WR_SYSTEM_INI, WR_NTKERN, WR_NO_FILE, WR_I2C_DRIVER, WR_NO_I2C, WR_SMBUS_LATER,
    WR_PLAIN_MOUSE, WR_NOT_STOCK, WR_I2C_FIRST, WR_ELAN_RESTART,
    WR_NEWER_FILE,      /* a newer driver file is in Windows and stays */
    WR_REASONS
};
#define WIZ_NAME 80
#define WIZ_LONG 200
#define WIZ_PATH 260
struct wiz_row {
    BYTE kind, found, server, reason;
    BYTE twin;          /* 1, 2, ... of two that have the same name; 0: alone */
    BYTE on, locked;
    BYTE apart;         /* "Select all found" leaves it alone */
    BYTE was;           /* installed before this run */
    BYTE keyboard;      /* the PS/2 row brings the keyboard driver too */
    WORD count;         /* devices behind the row; 0: not known */
    char maker[WIZ_NAME];
    /* Details; empty: not shown. */
    char name[WIZ_NAME], id[WIZ_LONG], place[WIZ_LONG], driver[WIZ_LONG], files[WIZ_LONG];
    char why[300];      /* what is left to say on the reason */
};
#define WIZ_ROWS 44
#define WIZ_PORTS 32
enum wiz_port { WQ_GOOD, WQ_CLOSED /* cannot be opened */, WQ_NONE /* no port at all */ };
struct wiz_devices {
    void *context;
    unsigned rows;
    struct wiz_row row[WIZ_ROWS];
    unsigned ports, port;               /* the serial row's lists */
    char port_name[WIZ_PORTS][8];
    unsigned controller;                /* of wiz_controllers, 0: finds it */
    BYTE port_state;
    /* On the window's thread while the caller waits; either may be absent.
     * ticked: row "changed" was set or cleared, others may follow it.
     * port_chosen: sets port_state. */
    void (*ticked)(struct wiz_devices *, unsigned changed);
    void (*port_chosen)(struct wiz_devices *);
};
extern const char *const wiz_controllers[];     /* as /serial= takes them */
unsigned wiz_controller_count(void);

/* ---- the first page ---- */
enum wiz_was {
    WW_NOTHING, WW_SAME, WW_OLDER, WW_CUT_INSTALL, WW_CUT_REMOVE, WW_CUT_UNDO, WW_CUT_UPDATE,
    WW_ONLY_REMOVE      /* the installed copy of Setup */
};
/* What each engine can do with a cut run is in no_undo; WT_FINISH goes on. */
enum wiz_task {
    WT_INSTALL, WT_CHANGE, WT_UPDATE, WT_REPAIR, WT_REMOVE, WT_FINISH, WT_UNDO, WT_GIVE_BACK
};
/* A device or a thing in a list of the pages after Devices. */
enum wiz_thing {
    WH_DEVICE, WH_PROGRAMS, WH_FOLDER, WH_JOYSTICK, WH_HOST, WH_SETTINGS, WH_FILE /* text */
};
struct wiz_item {
    BYTE what;          /* the list's own code, below */
    BYTE thing, kind, twin;
    BYTE cause;         /* enum wiz_cause or wiz_reason */
    DWORD error;        /* Windows' number for the cause; 0: none */
    char text[WIZ_PATH];/* the port, the folder, the file, the old driver's maker */
};
#define WIZ_ITEMS 64
struct wiz_state {
    BYTE was;
    BYTE task;          /* in: what the command line asks for; out: what the user chose */
    BYTE newer_windows;
    BYTE no_repair, no_undo, only_add;
    unsigned found;     /* devices Setup can serve */
    unsigned items;     /* what is installed (what 0), new here (1), what the cut run was at (2) */
    struct wiz_item item[WIZ_ITEMS];
    char windows[WIZ_NAME], version[16], package[16], folder[WIZ_LONG];
    char go_on[WIZ_PATH];       /* cut: the one copy of Setup that can go on; empty: this one */
};

/* ---- the folder ---- */
enum wiz_folder_code {
    WD_GOOD, WD_HELD, WD_DISK, WD_WINDOWS, WD_LINK, WD_NAME, WD_SHORT, WD_BLANK, WD_LONG,
    WD_UNREAD, WD_SHARED /* others can change it: asks */
};
/* An installation in another folder, or one that cannot be reached, is no answer
 * to this page: the caller stops with WX_FOLDER_MOVE or WX_FOLDER_GONE. */
struct wiz_folder {
    void *context;
    char path[WIZ_LONG], suggested[WIZ_LONG];
    BYTE risk;          /* the user takes a shared one */
    /* On the window's thread at "Next"; writes nothing. */
    int (*judge)(struct wiz_folder *, const char *path);
};

/* ---- the plan ---- */
enum wiz_plan_what { WP_INSTALL, WP_AGAIN /* repair, update */, WP_REMOVE, WP_STAYS, WP_NOT };
#define WN_RESTART 0x0001UL
#define WN_SILENT 0x0002UL      /* input may stop until the restart: a note, never agreed to */
#define WN_LATER_PAD 0x0004UL   /* another USB touch pad later: run Setup again */
#define WN_LATER_SCREEN 0x0008UL
#define WN_LOGO 0x0010UL
#define WN_ASKS 0x0020UL        /* Windows asks whether to install */
#define WN_TEST_MODE 0x0040UL
#define WN_CD 0x0080UL
#define WN_HOST_BACK 0x0100UL   /* a removal undoes the change in rdc-winwdm */
#define WN_MOUSE_LEFT 0x0200UL  /* SYSTEM.INI has another maker's mouse driver */
#define WN_LOST 0x0400UL        /* the earlier settings are lost */
#define WN_NEWER 0x0800UL
#define WN_RESTART_MAYBE 0x4000UL       /* only known when the devices are done */
#define WN_HOST_SET 0x8000UL    /* an installation changes rdc-winwdm's settings */
#define WN_SHARED 0x10000UL     /* others can change the folder that was chosen */
/* Must be agreed to before "Install". The caller sets these only where the
 * devices surely stop. */
#define WN_ASK_MAKER 0x1000UL   /* replaces the driver of "maker" */
#define WN_ASK_SPARE 0x2000UL   /* the I2C devices stop: another keyboard and mouse */
struct wiz_plan {
    BYTE task;
    BYTE can_back;
    BYTE purge;         /* in and out: also delete the settings; it changes nothing else */
    BYTE nothing;       /* all is as it should be already */
    BYTE omitted;       /* there are more items than fit: the details have all */
    unsigned items;
    struct wiz_item item[WIZ_ITEMS];
    DWORD notes;
    char maker[WIZ_NAME], from[16], to[16];
    char folder[WIZ_LONG];
    const char *details;        /* the whole plan as text, CR LF */
};

/* ---- progress ---- */
enum wiz_step {
    WZ_LOOK, WZ_KEEP, WZ_COPY, WZ_DRIVERS, WZ_PROGRAMS, WZ_DISK,
    WZ_BACK,            /* a removal: the drivers of before */
    WZ_FILES,           /* a removal: the files go */
    WZ_UNDO,            /* a step failed; never announced to wiz_work */
    WZ_STEPS
};

/* ---- the result ---- */
enum wiz_outcome {
    WO_DONE, WO_PART, WO_BY_HAND, WO_STILL_BUSY, WO_REFUSED, WO_UNDONE, WO_UNDOING, WO_FAILED
};
enum wiz_result_what { WI_DONE, WI_NOT, WI_REMOVED, WI_GIVEN_BACK, WI_LEFT, WI_KEPT,
    WI_WAITS /* ends at the restart */ };
enum wiz_cause {
    WC_NONE, WC_FAILED, WC_ACCESS, WC_NOT_FOUND, WC_NOT_STARTED, WC_NOT_ALLOWED, WC_NOT_TAKEN,
    WC_PORT, WC_IN_USE, WC_TIME, WC_NO_I2C, WC_JOYSTICK_CD, WC_JOYSTICK_FULL, WC_HOST, WC_DISK,
    WC_CD, WC_FILE_KEPT, WC_CHANGED, WC_INF, WC_COPY, WC_CALIBRATION, WC_RECORD,
    WC_PROGRAM_MANAGER, WC_CAUSES
};
enum wiz_advice {
    WV_NONE, WV_RESTART_RERUN, WV_RERUN, WV_PLUG_RERUN, WV_ALLOW, WV_BY_HAND, WV_WAIT,
    WV_REMOVE_AGAIN, WV_RECOVERY, WV_LOG,
    WV_TAKE_OUT /* a device by hand, and Setup again before the restart */
};
struct wiz_result {
    BYTE task, outcome, advice;
    BYTE restart, restart_later;        /* one is needed; "later" is chosen first */
    BYTE test_mode, no_log;
    BYTE nothing_changed;
    BYTE omitted;       /* there are more items than fit: the log has all */
    BYTE code, reason;  /* the exit code and its reason, for Details */
    BYTE can_open, open;                /* RDC WinHID Settings; open: the user wants it */
    unsigned items;
    struct wiz_item item[WIZ_ITEMS];
    char log[WIZ_PATH], folder[WIZ_LONG];
    const char *more;   /* a rare line that has no code */
};

/* ---- Setup cannot go on ---- */
enum wiz_stop_code {
    WX_RIGHTS, WX_WINDOWS, WX_WRONG_FOLDER, WX_RESTART, WX_PACKAGE, WX_TEST_MODE, WX_SIGNER,
    WX_SECURE_BOOT, WX_MEMORY, WX_IN_USE, WX_OTHER, WX_NEWER, WX_NOT_INSTALLED, WX_OLD_INPUT,
    WX_OTHER_DRIVER, WX_ORIGINAL, WX_UNREADABLE, WX_OPTIONS, WX_FOLDER_GONE, WX_FOLDER_MOVE,
    WX_FOLDER,          /* /DIR= names one Setup does not take: folder */
    WX_STATUS_RUNS, WX_OTHER_SETUP,
    WX_CHANGING,        /* the PC changed each time the plan was made */
    WX_TEXT, WX_CODES
};
struct wiz_stop {
    BYTE code;
    BYTE folder;        /* enum wiz_folder_code */
    BYTE again;         /* this run can look once more */
    BYTE restart;       /* a restart is what helps */
    BYTE changed;       /* something was changed before it stopped */
    BYTE log;           /* there is a log to show */
    DWORD error;
    char a[WIZ_PATH], b[WIZ_NAME];
    const char *text;   /* WX_OPTIONS, WX_TEXT */
    char log_path[WIZ_PATH];
};

/* ---- the first check after the restart, 95 to Me ---- */
enum wiz_pointer { WY_AGAIN /* it will be given back */, WY_KEPT, WY_GIVEN_BACK, WY_NOT_BACK };
#endif
