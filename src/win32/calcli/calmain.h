/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALMAIN_H
#define RDCH_CALMAIN_H
#include "calstat.h"

/* -1 means the command belongs to the existing settings client. */
/* A window caller takes ownership of an elevated child when one is launched. */
int cal_command_line(const char *, HANDLE *child);
int cal_rotation_needed(enum cal_source, const struct rdch_st_row *);
int cal_has_offer(void);
#endif
