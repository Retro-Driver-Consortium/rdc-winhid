/* SPDX-License-Identifier: GPL-2.0-or-later */
/* An install and a removal of the planner and apply fixtures through the
 * logging ports, as Setup of Windows NT 3.1 to 4.0 runs them. */
#define APPLY_MAIN apply_fixtures
#include "tapply.c"
#include "../setuplog.h"

int log_flow(void)
{
    static struct setup_devices rows;

    fixture = "log";
    arrange();
    display();
    /* Twice, as two parts of one run do: the second changes nothing. */
    setup_log_ports(&ports, "C:\\PrivateNT");
    setup_log_ports(&ports, "C:\\PrivateNT");
    /* Gathering facts reads the record only through the apply's table. */
    CHECK(apply.targets == &ports);
    /* As setup_device_rows gives them for a PS/2 pad and no USB screen. */
    memset(&rows, 0, sizeof(rows));
    rows.count = 2;
    rows.row[0].found = rows.row[0].selected = rows.row[0].can_leave = 1;
    strcpy(rows.row[0].name, "PS/2 pointer and keyboard");
    strcpy(rows.row[0].driver, "i8042prt");
    strcpy(rows.row[1].name, "USB touch screen or pen");
    setup_log_start("0.0.1.0", "", "D:\\NT3-4");
    setup_log("Start: no earlier installation", NULL, NULL);
    setup_log_rows(&rows);
    setup_log("Chosen: ", setup_log_component(CMP_PS2), " (by Setup)");
    setup_log_plan(&plan);
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    CHECK(next_run(SETUP_INTERACTIVE).code == EXIT_DONE);
    CHECK(installed());
    setup_log_end(EXIT_DONE, REASON_NONE, 0, 0, 0);
    setup_log_line("---- removal ----");
    setup_log_start("0.0.1.0", " /uninstall", "D:\\NT3-4");
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    setup_log_plan(&plan);
    CHECK(finish_restarts(start()).code == EXIT_DONE);
    setup_log_end(EXIT_DONE, REASON_NONE, 0, 0, 0);
    return failures;
}
