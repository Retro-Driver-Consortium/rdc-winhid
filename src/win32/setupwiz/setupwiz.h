/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The one window of both Setups: a step-by-step wizard on its own thread, so
 * that it stays painted and answers while Setup works. It uses only what
 * Windows NT 3.1 and Windows 95 have; common controls are loaded where they
 * are there. */
#ifndef RDC_SETUPWIZ_H
#define RDC_SETUPWIZ_H

/* The dialog templates (setupwiz.rch; each Setup's .rc adds its Devices
 * controls, whose ids lie in this range). */
#define IDD_SETUPWIZ 130
#define SETUPWIZ_DEVICES_FIRST 200
#define SETUPWIZ_DEVICES_LAST 399
/* The frame's controls. "Next >" is IDOK, Cancel is IDCANCEL. */
#define IDC_WIZ_BACK 150
#define IDC_WIZ_HEADING 152
#define IDC_WIZ_SUB 153
#define IDC_WIZ_INTRO 154
#define IDC_WIZ_BODY 155
#define IDC_WIZ_NOW 156
#define IDC_WIZ_LATER 157
#define IDC_WIZ_BAR 158
/* The device rows lie in the rectangle of this hidden control, which each
 * Setup's template holds. Their boxes, states, details and the scroll bar. */
#define IDC_WIZ_LIST 160
#define SETUPWIZ_ROWS 44
#define IDC_WIZ_ROW 400
#define IDC_WIZ_STATE 450
#define IDC_WIZ_DETAIL 500
#define IDC_WIZ_SCROLL 550

#ifndef RC_INVOKED
#include <windows.h>
#include "wizflow.h"

/* One device or kind of device. detail is a second line, such as the
 * hardware ID and the present driver; empty: none. */
struct setupwiz_row {
    char name[72];
    char state[112];
    char detail[600];
    int on, enabled;
};

/* The Devices page. Every call runs on the window's thread while the caller
 * waits. */
struct setupwiz_devices {
    void *context;
    /* Fills the controls from the caller's facts and hides those it does not
     * want. Called for every SETUPWIZ_CHOOSE. */
    void (*init)(HWND, void *);
    /* A click or a new choice in a list. */
    void (*command)(HWND, int id, int code, void *);
    /* The rows as they now are; called after init and after each tick. */
    unsigned (*rows)(void *, struct setupwiz_row *, unsigned most);
    /* The box of a row was set or cleared. */
    void (*toggle)(void *, unsigned row, int on);
    /* "Next >": -1 stays on the page, 1 when the plan has to be made again. */
    int (*changed)(HWND, void *);
    /* The Setup's box that counts as a choice like a ticked row; 0: none.
     * "Next >" waits for one of them. */
    int serial_box;
};

struct setupwiz_request {
    int kind;            /* SETUPWIZ_CHOOSE, ASK, NOTE or FINISH */
    const char *title;
    const char *text;    /* the plan, the question, the note or the result */
    int install;         /* "Next >" reads "Install" and is the default */
    int question;        /* the text asks before something is changed */
    int can_back;        /* "< Back" answers SETUPWIZ_BACK */
    int default_cancel;  /* on the Summary page Enter is Cancel */
    int restart;         /* FINISH: a restart is needed */
    const struct setupwiz_devices *devices;
};

/* Blocks until the user has answered; the window stays. */
int setupwiz_show(const struct setupwiz_request *);
/* The window as an owner of a message box; NULL before the first request. */
HWND setupwiz_window(void);
void setupwiz_icon(HWND dialog);
void setupwiz_close(void);
#endif
#endif
