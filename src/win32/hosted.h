/* SPDX-License-Identifier: GPL-2.0-or-later */
/* USB devices whose drivers run under rdc-winwdm on Windows NT 3.1 to 4.0.
 * Windows lists no devices there, only the port drivers. */
#ifndef CF_HOSTED_H
#define CF_HOSTED_H
#include "client.h"

/* One line for each kind that is attached now. */
void cf_hosted_devices(struct cf_output *);
#endif
