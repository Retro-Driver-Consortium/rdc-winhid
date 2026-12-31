/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The Win32 system table of the 9x Setup engine (s9xwin.c) and what the
   entry (s9xmain.c) sets in it. Needs windows.h before it. */
#ifndef S9XWIN_H
#define S9XWIN_H

#include "s9xsys.h"

/* Where the log went (record 0011 section 3: report a failure and whether
   the fallback was used). */
#define S9X_LOG_NONE     0  /* nothing logged yet, or logging is off */
#define S9X_LOG_OPEN     1  /* the default or the /log path */
#define S9X_LOG_FALLBACK 2  /* the default failed; the temp directory */
#define S9X_LOG_FAILED   3  /* no log could be written */

/* Fills sys with the Win32 table. sysdrive is "C:"; log_path is /log's
   path or NULL for the default; logging off (a /list preview, record 0011
   section 3) makes log a no-op. helper_cap_ms bounds the wait for the
   helper in an unattended run (0: no bound). */
void s9x_win_table(struct s9x_sys *sys, const char *sysdrive,
                   const char *log_path, int logging,
                   unsigned long helper_cap_ms);

/* The log's state and its path (empty while S9X_LOG_NONE or FAILED). */
int s9x_win_log_state(char *path, unsigned size);

/* The Setup window is shown: it says itself that Windows can ask something,
   so no box of its own does. */
void s9x_win_window(int shown);

/* Closes the log; the table may not be used after it. */
void s9x_win_close(void);

#endif
