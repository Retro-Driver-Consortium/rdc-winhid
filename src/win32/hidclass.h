/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_HIDCLASS_H
#define CF_HIDCLASS_H

#include "reportpnp.h"

struct cf_output;
typedef int (*cf_hid_owner_fn)(void *, const struct cf_hid_fact *, const char *,
                               const char *, unsigned *);
int cf_hid_input(unsigned, unsigned);
int cf_hid_system(int, DWORD, DWORD);
int cf_hid_report(struct cf_output *, const struct cf_readers *, struct cf_read_budget *,
                  struct cf_hid_fact *, unsigned *, cf_hid_owner_fn, void *);
#endif
