/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_INFSETUP_H
#define RDC_INFSETUP_H
#include "setupargs.h"
#include "setupdevs.h"
#include "setupreal.h"
#include "setupui.h"

/* Setup on Windows 2000 to 7 (record 0011, section 7.6.8). The entry
 * supplies the text port and shows the final report. */
#define INF_SERIAL_TEXT 40
/* One untried group of devices as a row: never set by Setup itself. */
struct setup_untried {
    const char *label, *description;
    int found;                          /* 1 found, 0 not, -1 cannot tell */
    int usable;                         /* the box can be changed */
    int on;
};
#define SETUP_UNTRIED_ROWS 4
struct inf_setup_choice {
    int screens_offered, screens;       /* the box, and whether it is set */
    struct setup_untried untried[SETUP_UNTRIED_ROWS];
    int untried_count;
    int serial;                         /* the serial box */
    int serial_recorded;                /* it is installed */
    char serial_choice[32];             /* "COMn [baud] [controller]" of its lists */
    /* 2000 to 7: the Devices page. A changed "selected" returns 2 like any
     * other change, and the plan is made again without that device. */
    struct setup_devices *devices;
};
struct inf_setup_ui {
    void (*clear)(void);
    void (*text)(const char *);
    int (*log)(void);                   /* write the text to the log; zero on failure */
    /* Show the text. With question, 1 is yes and 0 no; -1 is a failure. */
    int (*show)(int question);
    /* The same in a window with the serial touch row and, when offered, the
     * check box for the touch screens Windows itself serves: 2 when the user
     * changed something, 3 when another task was chosen, 4 back from a
     * question to the first page. NULL: there is no window and only show is
     * used. */
    int (*choose)(int question, struct inf_setup_choice *);
    /* One detail line for the log alone. NULL: none are wanted, and nothing
     * is read for them. */
    void (*detail)(const char *);
    /* Appends a file's version and size to a detail line. NULL: none. */
    void (*describe)(const char *path, char *line, unsigned size);
    /* The window: what the engine tells it as codes, the start of a step
     * (enum wiz_step, enum wiz_kind or -1), and that Windows can put up a
     * window of its own (1) or no more (0). NULL: there is none. */
    struct setup_view *view;
    void (*work)(unsigned steps);
    void (*step)(int step, int kind);
    void (*windows_asks)(int on);
};
#define INF_SETUP_REPORT 4096
/* Said before and after an installation on 64-bit Windows Vista and later. */
#define SETUP_TEST_MODE_KEEP \
    "Keep Test Mode on as long as RDC WinHID is installed. Without it, Windows does not load " \
    "these drivers, and your keyboard, touch pad or touch screen can stop working. To turn " \
    "Test Mode off, remove RDC WinHID first."

/* Adds "what: object" to the report. The object, which can be a long name,
 * gives way so that the lines of later failures have room; 0 where not even
 * what fits. */
int inf_report_line(char *report, const char *what, const char *object);
struct inf_setup_result {
    enum setup_exit code;
    enum setup_reason reason;
    int restart;
    int explained;                      /* the report says why, and the reason's own text would not */
    int keep_test_mode;                 /* drivers that Test Mode admits are installed */
    char report[INF_SETUP_REPORT];      /* steps that failed or left something */
};
/* The role bits to run with in place of those a guest reading has passed.
 * Zero in a shipped Setup; the host tests set them. */
extern unsigned inf_setup_roles;
/* Whether this Windows has Tablet PC input: -1 asks Windows, the host tests
 * say 0 or 1. */
extern int inf_setup_tablet;
void inf_setup_run(struct real_system *, const struct setup_args *,
                   const struct inf_setup_ui *, struct inf_setup_result *);
#endif
