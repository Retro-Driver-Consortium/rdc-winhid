/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPUI_H
#define RDC_SETUPUI_H

#define IDD_SETUP_CALIBRATION 103
#define IDC_SETUP_LATER 104
/* The wizard's Devices page (setup.rc), in the range setupwiz.h gives: the
 * serial touch screen below the device rows. */
#define IDC_SETUP_SERIAL 211
#define IDC_SETUP_PORT_LABEL 212
#define IDC_SETUP_PORT 213
#define IDC_SETUP_CONTROLLER_LABEL 214
#define IDC_SETUP_CONTROLLER 215

#ifndef RC_INVOKED
#include "../../include/rdchver.h"
#include "setupdevs.h"
struct setup_untried;
/* Every Setup window carries this title. The dialogs take it at run time,
 * because a CAPTION line does not join strings. */
#define SETUP_TITLE "RDC WinHID Setup " RDCH_PRODUCT_VERSION
enum setup_display { DISPLAY_ERROR = -1, DISPLAY_CANCEL, DISPLAY_OK, DISPLAY_CHANGED };
/* The SerialTouch text "COMn [baud] [controller]" that the two serial lists
 * of the window choose. */
struct setup_serial_pick {
    char choice[32];
};
/* The Devices page: the rows the engine filled (NULL: none) and the serial box.
 * The components are CMP_ bits: those whose box can be used, those set, and
 * those Windows was asked about and has none of. When the user leaves the page
 * with another choice, the rows, selected and the serial pick hold it, clicked
 * names what differs, DISPLAY_CHANGED comes back and the caller plans again
 * and calls again. With serial the serial box has its lists, and CMP_SERIAL in
 * clicked stands for the box or a list. With screens it is the page of Windows
 * 2000 to 7: a tick changes its row only, and the engine reads the rows. */
struct setup_choice {
    unsigned usable, selected, clicked;
    unsigned absent;
    int screens;
    struct setup_devices *devices;
    /* The rows of untried devices (record 0030), after the device rows; a
     * tick changes "on" of a usable row. */
    struct setup_untried *untried;
    int untried_count;
    struct setup_serial_pick *serial;
};
/* What the next question's plan does, where the engine says: 0 the page reads
 * it from the text (NT 3.x and 4.0, whose plan names no device). */
#define SETUP_ASKS_INSTALL 1
#define SETUP_ASKS_OTHER 2
extern int setup_ui_asks;
enum setup_display setup_ui(char *, int, struct setup_choice *);
/* The Finish page. With restart it offers one: 1 when the user chose to
 * restart now, 0 when not, -1 on a failure. */
int setup_ui_finish(char *, int restart);
void setup_ui_close(void);
void setup_ui_copy(char *to, const char *from, unsigned size);
int setup_ui_calibration(void);
void setup_ui_calibration_result(const char *message);
#endif
#endif
