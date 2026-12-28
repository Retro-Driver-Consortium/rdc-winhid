/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPLOG_H
#define RDC_SETUPLOG_H
#include "setupcore.h"
#include "setupdevs.h"

/* The detail lines of RDCHINST.LOG on Windows NT 3.1 to 7. Logging only:
 * nothing here tells its caller that a line could not be written, and each
 * call leaves the last error code as it found it. A line carries no instance
 * ID of a device (it may hold a serial number) and no profile folder name. */

/* The open log of this run, or NULL while there is none. */
void setup_log_to(void *handle);
/* The folder Setup runs from: it, and the one above it, are written as the
 * drive alone. */
void setup_log_package(const char *);
/* in without what a log must not carry, cut to size. */
void setup_log_clean(const char *in, char *out, unsigned size);
/* The same for a whole text of lines; valid until the next call. */
const char *setup_log_copy(const char *text);
/* One line of up to three parts; the later ones can be NULL. */
void setup_log(const char *, const char *, const char *);
void setup_log_line(const char *);
/* "before N after" */
void setup_log_number(const char *before, unsigned long n, const char *after);
/* A text of lines, each behind tag. */
void setup_log_lines(const char *tag, const char *text);
/* Whether the file at path is over 256 KB. Such a log of Setup's own becomes
 * the one older copy, with the ending .OLD, at the start of a run. */
int setup_log_full(const char *path);
void setup_log_roll(const char *path);
/* What the run started on. */
void setup_log_start(const char *version, const char *switches, const char *package);
/* Whether the drive of the log at path has room for the detail lines. */
int setup_log_room(const char *path);
void setup_log_rows(const struct setup_devices *);
/* How the run ended. */
void setup_log_end(unsigned result, unsigned reason, unsigned exit_code, int restart, unsigned long seconds);
/* Appends " (version, size)" of the file at path, or " (not there)". */
void setup_log_describe(const char *path, char *out, unsigned size);
void setup_log_plan(const struct setup_plan *);
/* The name of one component of a mask. */
const char *setup_log_component(unsigned bit);
/* Puts the log in front of the ports: writes are logged, reads remembered
 * for the old value of the next write. Files are named below root. */
void setup_log_ports(struct setup_ports *ports, const char *root);
#endif
