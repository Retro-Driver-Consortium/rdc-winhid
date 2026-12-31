/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPUI_H
#define RDC_SETUPUI_H
#include "../../include/rdchver.h"
#include "../../win32/setupwiz/wizwin.h"
#include "setupcore.h"
#include "setupdevs.h"
struct setup_untried;
struct real_system;
/* Every Setup window carries this title. */
#define SETUP_TITLE "RDC WinHID Setup " RDCH_PRODUCT_VERSION
/* DISPLAY_TASK: the user chose another task on the first page, which is in
 * setup_view.task. DISPLAY_BACK: back from a question that has no device page. */
enum setup_display { DISPLAY_ERROR = -1, DISPLAY_CANCEL, DISPLAY_OK, DISPLAY_CHANGED, DISPLAY_TASK, DISPLAY_BACK };
/* The SerialTouch text "COMn [baud] [controller]" that the two serial lists
 * of the window choose. */
struct setup_serial_pick {
    char choice[32];
};
/* The Devices page: the rows the engine filled (NULL: none) and the serial row.
 * The components are CMP_ bits: those whose box can be used, those set, those
 * Windows was asked about and has none of, and those that are installed. When
 * the user leaves the page with another choice, the rows, selected and the
 * serial pick hold it, clicked names what differs, DISPLAY_CHANGED comes back
 * and the caller plans again and calls again: the window then goes on where it
 * was. With serial there is a serial row, and CMP_SERIAL in clicked stands for
 * its tick or a list. With screens it is the page of Windows 2000 to 7: a tick
 * changes its row only, and the engine reads the rows. */
struct setup_choice {
    unsigned usable, selected, clicked;
    unsigned absent, recorded;
    int screens;
    struct setup_devices *devices;
    /* The rows of untried devices (record 0030), after the device rows; a
     * tick changes "on" of a usable row. */
    struct setup_untried *untried;
    int untried_count;
    struct setup_serial_pick *serial;
};
/* What the engines tell the window beside the choice, as codes of wizdata.h.
 * They fill it before a question; the window keeps task. */
struct setup_view {
    struct real_system *system;         /* for the folder page; NULL: none */
    int first;                          /* nothing is installed: the folder is asked for */
    int start;                          /* the command line names no task: the first page is shown */
    int afresh;                         /* what the pages showed is over: they begin again */
    int task;                           /* enum wiz_task */
    int serial_bad;                     /* the serial port cannot be used */
    int hosted_reason;                  /* enum wiz_reason of the USB rows that are locked */
    struct { BYTE kind; char name[WIZ_NAME]; } away[8]; /* installed and not plugged in */
    unsigned away_count;
    int stop;                           /* enum wiz_stop_code + 1 of a refusal; 0: by its reason */
    int folder_code;                    /* enum setup_folder_code of a refusal */
    int refused;                        /* a question of Windows was refused */
    int told;                           /* the user has seen how it ends: no last page */
    int rerun;                          /* the restart alone does not finish it: Setup is run again */
    int undone;                         /* the undo that was asked for is done: 2 with something left to tell */
    int can_retry;                      /* setup_ui_finish can return 2 */
    int nothing_changed;
    struct wiz_state state;
    struct wiz_plan plan;
    struct wiz_result result;           /* items: what failed or was left, by the engine */
};
extern struct setup_view setup_view;
/* Adds an item; NULL when there is no room. */
struct wiz_item *setup_view_item(struct wiz_item *, unsigned *count, BYTE *omitted, int what, int thing, int kind);
int setup_view_kind(enum setup_device_kind);
/* The component of each kind of row on Windows NT 3.1 to 4.0. */
extern const unsigned setup_kind_component[DEVICE_KINDS];
/* A component of NT 3.1 to 4.0 as enum wiz_kind, or -1. */
int setup_view_component(unsigned component);

/* NT 3.1 to 4.0 (setupearly.c). They read setup_view.task and .state.version.
 * inverse: an undo that stops the I2C devices. */
enum setup_cut { CUT_NOT, CUT_CHANGE, CUT_UNDO };
void setup_early_state(const struct setup_system *, const struct setup_plan *, const struct setup_devices *,
                       const struct real_system *, const char *version, enum setup_cut);
void setup_early_plan(const struct setup_system *, const struct setup_plan *, const struct real_system *,
                      const char *serial, int inverse);
void setup_early_result(const struct setup_result *);
int setup_early_step(const struct setup_step *, int remove);    /* enum wiz_step */

enum setup_display setup_ui(char *text, int question, struct setup_choice *);
/* The window can be shown; without it a question is a box with its text. */
int setup_ui_window(void);
/* The window at work: enum wiz_step, 1 << each. */
void setup_ui_work(unsigned steps);
void setup_ui_step(int step, int kind);
/* Windows can put up a window of its own from now on (1), no more (0). */
void setup_ui_asks(int on);
/* The last page. With restart it offers one: 1 when the user chose to
 * restart now, 0 when not, 2 to try once more, -1 on a failure. */
int setup_ui_finish(char *text, enum setup_exit, enum setup_reason, int restart, const char *log);
void setup_ui_close(void);
void setup_ui_copy(char *to, const char *from, unsigned size);
int setup_ui_calibration(void);
void setup_ui_calibration_result(const char *message);
#endif
