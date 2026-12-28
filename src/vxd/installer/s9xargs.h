/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The command line of the 95, 98 and Me SETUP.EXE (record 0033 section
   3.1, record 0011 section 3.1). Kept apart from s9xmain.c, which needs
   windows.h, so that a host test can run the rules as built. No C
   runtime: the shipped image links without default libraries. */
#ifndef S9XARGS_H
#define S9XARGS_H

#include "s9xsys.h"

/* The command line after the program name: skips the name, quoted or not,
   and the blanks after it. */
const char *s9x_args_tail(const char *cmdline);

/* The text after /serial= as SerialTouch holds it ("COMn [baud]
   [controller]"); 0 when it is not accepted. */
int s9x_serial_text(const char *value, char *out, unsigned size);

/* Fills opt from the switches in tail. Returns 0 when they are accepted
   and 1 (record 0011 section 3.2's result 1) when one is unknown,
   repeated, conflicting or inapplicable; then bad holds one sentence
   saying which (bad_size at least 160 keeps every sentence whole).
   opt->log_path points into log_buf. /list wins over /yes and /log
   (record 0011 section 3.1): both are still checked, then cleared, so
   that nothing reading opt can apply or write a log in a preview. */
int s9x_parse_args(const char *tail, struct s9x_options *opt,
                   char *log_buf, unsigned log_size,
                   char *bad, unsigned bad_size);

#endif
