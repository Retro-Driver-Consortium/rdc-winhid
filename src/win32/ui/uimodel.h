/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The settings of the window (record 0049): what there is, which device and
 * Windows has it, its range and the pending edits. No window and no store. */
#ifndef UIMODEL_H
#define UIMODEL_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../padmodel.h"

enum ui_field {
    /* The first are padmodel.h's, in its order. */
    U_PAD_LAST = PADSET_FIELDS - 1,
    U_TAPTIME, U_GESTURES,
    U_PRESSSELECT, U_RESETCHECK,
    U_INERTIA, U_REACH, U_DRAGHYST, U_MINDRAG, U_THRESH, U_UPTHRESH, U_ZTIME, U_JENKS,
    U_DRIFTTIME, U_MIDDLEBUTTON, U_TWOHAND, U_SKIPBACK, U_EXTDEVICE,
    U_HOLD, U_HOLDTIME, U_TWOTAP, U_SNAP, U_DOUBLETIME,
    U_SCREENSCROLL, U_NATURAL, U_HSCROLL, U_SCROLLSTEP, U_ZOOM, U_ZOOMSTEP,
    U_MULTI, U_T3TAP, U_T3LEFT, U_T3RIGHT, U_T3UP, U_T3DOWN,
    U_T4TAP, U_T4LEFT, U_T4RIGHT, U_T4UP, U_T4DOWN,
    U_ROTATION, U_INVERTX, U_INVERTY, U_SWAPXY,
    U_TAPSLOP, U_DOUBLESLOP, U_TWOTAPTIME, U_CTRLHOLD,
    U_XMIN, U_XMAX, U_YMIN, U_YMAX, U_NATIVE, U_PENHOLD,
    U_PORT, U_CONTROLLER, U_BAUD,
    U_MSPEED, U_MACCEL, U_MSWAP, U_MINVERT,
    U_WLINES, U_WTARGET, U_WINVERT, U_MIDDLE, U_ASSPEED, U_XBUTTONS,
    U_LAYOUT, U_TRIGBUTTONS, U_TOPUSAGE, U_TRIGPOINT, U_DEADZONE, U_GUIDE,
    U_SHOWSTATUS, U_QUICKKEY,
    U_SOUND, U_SOUNDLIFT, U_SOUNDKIND, U_SOUNDPITCH, U_SOUNDLENGTH,
    U_LOGDRIVER, U_LOGLEVEL,
    U_MRATE, U_MRES, U_PS2POLL, U_BYD, U_PS2PAD, U_SMBUS, U_BOOTWAIT, U_FASTTIMER, U_CLOCK,
    U_REPORTWHEEL, U_WHEELMODE,
    U_FIELDS
};
enum ui_text { UT_BACK, UT_FORWARD, UT_NOAUTO, UI_TEXTS };
#define UI_TEXT_SIZE 1024        /* as the status program reads the names left out */

#define UI_KEYS_SIZE 128        /* and the keys of a side button */

#define UI_UNSET 0xffffffffUL

enum ui_kind { UK_TICK, UK_CHOICE, UK_SLIDER, UK_NUMBER };
enum ui_unit { UU_NONE, UU_PERCENT, UU_MS, UU_HZ, UU_SCREEN, UU_OF255, UU_ZONE };

struct ui_def {
    const char *name;           /* the registry's */
    const char *label;          /* in the lists of Fine settings and Start-up */
    DWORD low, high, standard;
    BYTE kind, unit;
    DWORD slide_low, slide_high, step;      /* a slider's positions; step 0: a pad speed's */
};
extern const struct ui_def ui_defs[U_FIELDS];

/* What a store holds. */
enum ui_store_kind { US_PAD, US_STICK, US_TOUCH, US_SERIAL, US_MOUSE, US_USER, US_GAME, US_START,
                     US_KINDS };
#define UI_STORES 16
#define UI_DEVICES 16
#define UI_NAME 48
#define UI_FACT 96

struct ui_store {
    BYTE kind;
    BYTE place;                 /* PADSET_*, UP_* of a touch store, or a game pad's number */
    BYTE pad, stick;
    BYTE writable;
    BYTE calibrated;            /* a screen of the store has a fit in force: it alone sets the place */
    BYTE serial_only;           /* no device of the store counts two fingers */
    DWORD loaded[U_FIELDS], now[U_FIELDS];
    char text_loaded[UI_TEXTS][UI_TEXT_SIZE], text_now[UI_TEXTS][UI_TEXT_SIZE];
    BYTE waits[U_FIELDS];       /* UW_*: saved, not in force yet */
    BYTE differs[U_FIELDS];     /* the installed devices do not agree: the first's is shown */
    BYTE differed[U_FIELDS];    /* and did not before the last write */
    BYTE force[U_FIELDS];       /* write it to all, though the one shown has it already */
    DWORD device;               /* US_GAME: which of the pads, a sum over its key's name */
    BYTE half;                  /* only a part of a new direction was written */
    BYTE noted;                 /* an old direction could not be put back yet: 1, or 2 for a mixture */
    BYTE goes_back;             /* the driver still has a direction that was put back */
    BYTE ask;                   /* the driver is still to be asked to read again */
};
/* Places of a touch store beyond padmodel.h's. */
enum ui_place { UP_I2C = PADSET_I2C, UP_USB = PADSET_USB, UP_RDCHID = PADSET_RDCHID,
                UP_TSER = PADSET_PLACES, UP_SERIAL };
enum ui_wait { UW_NOW, UW_REPLUG, UW_RESTART };

enum ui_device_kind { UD_PAD, UD_STICK, UD_SCREEN, UD_PEN, UD_MOUSE, UD_GAME, UD_KEYS, UD_GENERAL,
                      UD_KINDS };
struct ui_device {
    BYTE kind;
    BYTE store;                 /* index, UI_NO_STORE without one */
    BYTE serial;                /* a serial touch screen */
    BYTE calibrated;            /* a fit is in force */
    BYTE needs_calibration;
    BYTE source;                /* the environment's: which driver answers Live */
    BYTE live;                  /* the driver has the Live call */
    BYTE helper_only;           /* a mouse of Windows: only the wheel and button pages */
    BYTE ibm;                   /* the stick takes the TrackPoint settings */
    DWORD id, generation;
    const char *says;           /* what its driver says beyond "working" */
    char name[UI_NAME];
    char fact[3][UI_FACT];
};
#define UI_NO_STORE 0xff

/* A line of General: Devices. */
#define UI_LINES 32
struct ui_line {
    char name[UI_NAME], driver[24], state[32];
    BYTE device;                /* index of ours, UI_NO_STORE otherwise */
    char detail[3][UI_FACT];
};

#define UI_LOGS 8
struct ui_model {
    struct padset_system system;
    struct ui_store store[UI_STORES];
    struct ui_device device[UI_DEVICES];
    struct ui_line line[UI_LINES];
    unsigned stores, devices, lines;
    int helper;                 /* the status program is here (NT family) */
    int log_view;               /* the log can be read: 95, 98 and Me */
    int tray;
    int foreign;                /* another user's program: no page of that user */
    const char *const *log_drivers;     /* NULL ends it; one driver: no choice */
    /* The level of each; U_LOGLEVEL is that of the driver chosen. */
    DWORD log_loaded[UI_LOGS], log_now[UI_LOGS];
    const char *log_name[UI_LOGS];      /* the same names, for a later look; NULL: none */
};

int ui_nt(const struct ui_model *);
/* 1 where the page of this store shows the field on this Windows. */
int ui_shown(const struct ui_model *, const struct ui_store *, unsigned field);
/* 1 where it can be changed now: another field it depends on is on. */
int ui_enabled(const struct ui_model *, const struct ui_store *, unsigned field);
struct ui_store *ui_store_of(struct ui_model *, unsigned kind);

/* The values of a choice, in the order of the page; the count. */
#define UI_CHOICES 16
unsigned ui_choices(const struct ui_model *, const struct ui_store *, unsigned field,
                    DWORD *value, const char **name);
int ui_steps(unsigned field, const struct ui_model *);
DWORD ui_at(unsigned field, const struct ui_model *, int position);
int ui_position(unsigned field, const struct ui_model *, DWORD value);
DWORD ui_standard(const struct ui_model *, const struct ui_store *, unsigned field);
const char *ui_text_default(const struct ui_model *, unsigned text);
/* What Page defaults puts there: a stick value's power-on value. */
DWORD ui_default(const struct ui_model *, const struct ui_store *, unsigned field);
void ui_format(char *out, const struct ui_model *, const struct ui_store *, unsigned field,
               DWORD value);
/* A typed number: 1 and the value when it is within the range. */
int ui_parse(const struct ui_store *, unsigned field, const char *text, DWORD *value);

/* Is a tick on, as the driver takes it, and changing it. */
int ui_ticked(const struct ui_store *, unsigned field);
void ui_tick_set(const struct ui_model *, struct ui_store *, unsigned field, int on);
/* Another driver's log level is shown; its edit and the others stay. */
void ui_log_choose(struct ui_model *, struct ui_store *, unsigned driver);
int ui_direction(unsigned field);       /* one of the eight that place a touch */
void ui_note_left(struct ui_store *, int back);
int ui_same_store(const struct ui_store *, const struct ui_store *);   /* of two looks at the PC */
int ui_edited(const struct ui_store *, unsigned field);
int ui_store_changed(const struct ui_model *, const struct ui_store *);
int ui_changed(const struct ui_model *);
int ui_pending(const struct ui_model *);        /* or a driver is still to be asked */
void ui_drop(struct ui_model *);
/* A stored number: the value the driver works with. */
DWORD ui_takes(const struct ui_model *, const struct ui_store *, unsigned field, DWORD number);
/* The first fault of a store's pending values, U_FIELDS for none; UI_FAULT_TEXT
 * added for a text. */
#define UI_FAULT_TEXT 0x100
unsigned ui_fault(const struct ui_model *, const struct ui_store *,
                  int (*keys)(const char *));

/* ---- the PC, as the window sees it ---- */
struct ui_result {
    int failed;                 /* a store could not be written */
    int waits;                  /* the largest UW_* */
};
enum ui_action {
    UA_REPORT, UA_SNAPSHOT, UA_QUICK, UA_VIEWLOG, UA_CALIBRATE, UA_UNCALIBRATE, UA_ELEVATE,
    UA_README, UA_SETTINGSLIST, UA_PLAY
};
enum ui_trial_step { UI_TRIAL_FORGET, UI_TRIAL_KEEP, UI_TRIAL_BACK };
struct ui_env {
    void *context;
    void (*find)(void *, struct ui_model *);
    /* Fills loaded and now. */
    void (*load)(void *, struct ui_model *, struct ui_store *);
    /* One value; ERROR_SUCCESS. U_LOGLEVEL: of driver now[U_LOGDRIVER]. field >= UI_FAULT_TEXT: a text. */
    LONG (*save)(void *, struct ui_model *, struct ui_store *, unsigned field);
    /* The driver reads again; fills waits. 0: it could not be asked. */
    int (*reload)(void *, struct ui_model *, struct ui_store *);
    /* The direction's old values: UI_TRIAL_KEEP notes them for the next start,
     * UI_TRIAL_BACK writes them back as they were, UI_TRIAL_FORGET ends it.
     * 0: it could not be done. UI_TRIAL_BACK: 1 with loaded and now as they are
     * again; 0 when nothing was noted; below 0 when a part is still to be put
     * back, for which the note stays: -1, each device has a whole direction, its
     * old or its new one; -2, one has a mixture, which its driver is not to read. */
    int (*trial)(void *, struct ui_model *, struct ui_store *, int step);
    /* One Live answer of a device's driver: bytes, 0 for none. */
    DWORD (*live)(void *, const struct ui_device *, BYTE *out, DWORD size);
    /* wait: 1 when the window is to stay disabled until it is told. */
    int (*action)(void *, HWND, unsigned action, const struct ui_device *, unsigned page);
    int (*keys)(const char *);  /* 1 valid, 0 empty, -1 wrong */
};

/* Writes the pending values of every store and has the drivers read again. */
/* The direction's old values back, also after a write that failed half way.
 * 0: not all could be written. */
int ui_turn_back(struct ui_model *, const struct ui_env *, struct ui_store *, const DWORD *old);
void ui_apply(struct ui_model *, const struct ui_env *, struct ui_result *);
/* The second half of it, once more: after an old direction was put back. */
void ui_ask_drivers(struct ui_model *, const struct ui_env *, struct ui_result *);
/* An edge goes with the one across from it where screens differ: before a trial. */
void ui_whole_axes(struct ui_store *);
/* A screen has a part of its old and a part of its new direction. */
int ui_mixed(const struct ui_model *);
#endif
