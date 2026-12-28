/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_REALSYS_H
#define RDC_REALSYS_H
#include <stddef.h>
#include "setupcore.h"

/* Decode the documented GetVersion return value. Non-NT returns zero. */
int real_nt_version(unsigned long, unsigned long *, unsigned long *,
                    unsigned long *, enum setup_os *);

/* Normalize an absolute DOS or UNC path, preserving component case.
 * Input and output must be separate. Return zero on invalid input or overflow. */
int real_canonical_path(const wchar_t *, wchar_t *, unsigned);
/* Clear adapter state without a C runtime dependency. */
void real_zero(void *, unsigned);
/* The handle of this process's claim on the driver host, or NULL. */
void *real_setup_claim(const struct real_system *);

#endif
