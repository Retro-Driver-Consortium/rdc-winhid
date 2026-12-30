/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPDEVS_H
#define RDC_SETUPDEVS_H

/* The rows of the Devices page (record 0011). The engine of Setup fills them;
 * the page shows them, changes "selected" where "can_leave" is set, and asks
 * for the plan again. */
#define SETUP_DEVICE_ROWS 40
#define SETUP_DEVICE_NAME 80
#define SETUP_DEVICE_ID 200             /* MAX_DEVICE_ID_LEN */
#define SETUP_DEVICE_TEXT 64

enum setup_device_kind {
    DEVICE_PS2,                         /* PS/2 pointer and keyboard */
    DEVICE_SMBUS,                       /* SMBus touch pad */
    DEVICE_I2C,                         /* I2C touch pad, screen or keyboard */
    DEVICE_USB_PAD,                     /* USB game pad */
    DEVICE_USB_TOUCHPAD,
    DEVICE_USB_SCREEN,                  /* USB touch screen or pen */
    DEVICE_KINDS
};

struct setup_device_row {
    enum setup_device_kind kind;
    int found;          /* 0: this Setup serves the kind, none was found; all below but kind and name is empty */
    int selected;       /* Setup gives it the RDC WinHID driver */
    int can_leave;      /* "selected" can be changed */
    int windows_screen; /* a touch screen Windows serves itself: not taken without the user's word */
    char name[SETUP_DEVICE_NAME];       /* Windows' own name, else the kind */
    char hardware_id[SETUP_DEVICE_ID];  /* the first one; empty where Windows tells none */
    char instance[SETUP_DEVICE_ID];     /* what "leave out" is remembered by; empty on NT 3.1 to 4.0 */
    char provider[SETUP_DEVICE_TEXT];   /* present driver; "RDC WinHID" for ours, empty for none */
    char driver[SETUP_DEVICE_TEXT];     /* its INF on 2000 to 7, its service or file on NT 3.1 to 4.0 */
    char reason[SETUP_DEVICE_TEXT + 64];/* why "selected" cannot be changed, else empty */
    int by_hand;        /* found is 0 and "selected" can still be changed */
};

struct setup_devices {
    unsigned count;
    struct setup_device_row row[SETUP_DEVICE_ROWS];
};

struct setup_system;
/* NT 3.1 to 4.0: the rows from the facts of the run. "selected" and
 * "can_leave" follow the component mask "selected"; leaving a row out there
 * is leaving its component out. */
void setup_device_rows(const struct setup_system *, unsigned selected, struct setup_devices *);
#endif
