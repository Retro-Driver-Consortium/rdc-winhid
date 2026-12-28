/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The dialog of the choice (s9xsetup.rc, s9xmain.c). */
#ifndef S9XDLG_H
#define S9XDLG_H

/* The wizard's Devices page, in the range setupwiz.h gives. */
#define ID_SERIAL  240
#define ID_PORT    241
#define ID_CONTROLLER 242
#define ID_PORT_LABEL 245
#define ID_CONTROLLER_LABEL 246
#define ID_SERIAL_WHY 247  /* the line under the serial box */

/* The notice of a long device install (s9xsetup.rc, s9xwin.c). */
#define DLG_WAIT   101
#define W_WIZARD   "Windows is still installing a device. If the Add New Hardware Wizard is open, finish it. Setup is waiting."

#endif
