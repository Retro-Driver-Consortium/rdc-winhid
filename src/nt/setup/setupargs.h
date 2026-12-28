/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPARGS_H
#define RDC_SETUPARGS_H
#include "setupcore.h"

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
/* After setup_select: leaves out what this computer lacks and adds what a
 * rerun has found since. */
void setup_offer(struct setup_args *, int recorded, unsigned missing, unsigned found);
unsigned setup_exit_code(enum setup_exit);
#endif
