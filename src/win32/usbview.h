/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_USBVIEW_H
#define CF_USBVIEW_H
#include "hidclass.h"

int cf_usb_system(int legacy, DWORD major, DWORD minor, DWORD build);
int cf_usb_report(struct cf_output *, const struct cf_readers *, struct cf_read_budget *,
                  struct cf_r4_pending *, int, const struct cf_hid_fact *, unsigned,
                  cf_hid_owner_fn, void *);
#endif
