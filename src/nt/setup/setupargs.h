/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPARGS_H
#define RDC_SETUPARGS_H
#include "setupcore.h"

/* The longest folder to install in, and room for it in whole words. */
#define SETUP_FOLDER_LONGEST 80
#define SETUP_FOLDER 84

struct setup_args {
    struct setup_request request;
    int usb; /* -1 disables, 0 keeps the default or recorded choice, 1 enables. */
    int pad; /* The same for USB game pads on NT 3.1 to 4.0. */
    int touchpad; /* The same for USB touch pads there. */
    int i2c; /* The same for the I2C drivers, which Setup cannot offer by itself. */
    int serial; /* The same for serial touch; enabling names the port in the request. */
    int untried_touch; /* 1: also the untried USB touch devices (2000 to 7). */
    int untried_apple; /* 1: also the untried Apple USB trackpads (2000 to 7). */
    int untried_elan;  /* 1: also the untried ELAN I2C touch screen (2000 to 7). */
    int console, nopause, recover, resume, verify, shellitems;
    int detached; /* The second /shellitems process, which no logon waits for. */
    int restore; /* /restore: give back the devices whose driver did not start. */
    int retry; /* /shellitems /unattended: the NT 4.0 Run value, silent unless it finishes. */
    char log_path[SETUP_ROOT];
    char folder[SETUP_FOLDER]; /* /DIR=, by setup_folder_text; empty: not given. */
};

int setup_parse_args(const char *, enum setup_family, int, struct setup_args *);
int setup_parse_provider_args(const char *, enum setup_family, int, int, struct setup_args *);
int setup_select(struct setup_args *, unsigned, int);
/* A run with the Devices page on NT 3.1 to 4.0, after setup_offer: only the
 * installed parts and those the command line names start ticked. */
void setup_window_ticks(struct setup_args *, int recorded);
/* The text after /serial= as the request holds it; choice has room for
 * SETUP_SERIAL_CHOICE. */
int setup_serial_choice(const char *value, char *choice);
/* Whether Setup can use a folder (record 0050, section 4). The first eleven
 * are enum wiz_folder_code of src/win32/setupwiz/wizdata.h, in its order. */
enum setup_folder_code {
    FOLDER_TAKEN,
    FOLDER_HELD,        /* has files in it */
    FOLDER_NO_DISK,     /* not on a local hard disk */
    FOLDER_WINDOWS,     /* Windows' own, or below it */
    FOLDER_LINK,
    FOLDER_NAME,
    FOLDER_SHORT,       /* the volume takes 8.3 names alone */
    FOLDER_BLANK,       /* NT 3.1 to 3.51 */
    FOLDER_LONG,
    FOLDER_UNREAD,
    FOLDER_SHARED,      /* others can change it: taken when the user knows */
    FOLDER_MOVE,        /* the installation is in another one */
    FOLDER_GONE,        /* that of the installation cannot be read */
    FOLDER_RENAMED,     /* 95 to Me: its 8.3 name is another now */
    FOLDER_CODES
};
/* The folder to install in as the user wrote it: folder gets it without the
 * final backslash. TAKEN, NAME or LONG. */
enum setup_folder_code setup_folder_name(const char *text, char *folder);
/* 1 for TAKEN. */
int setup_folder_text(const char *text, char *folder);
/* What a report says of the code; NULL for TAKEN. */
const char *setup_folder_sentence(enum setup_folder_code);
/* Whether a volume whose names have at most longest characters takes it, and
 * blanks where they are allowed. */
int setup_folder_fits(const char *folder, unsigned long longest, int blanks);
/* Whether path is folder or lies below it. */
int setup_folder_holds(const char *folder, const char *path);
/* After setup_select: leaves out what this computer lacks and adds what a
 * rerun has found since. */
void setup_offer(struct setup_args *, int recorded, unsigned missing, unsigned found);
unsigned setup_exit_code(enum setup_exit);
#endif
