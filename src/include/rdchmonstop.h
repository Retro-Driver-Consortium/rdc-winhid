/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHMONSTOP_H
#define RDCHMONSTOP_H

/* The stop contract between RDCHMON.EXE and Setup (record 0020).
 *
 * WM_CLOSE waits up to RDCHMON_CLOSE_MS for the hook to see the program's
 * own Ctrl release, then sends the final releases. Only when no injected
 * input is owed does the program store RDCHMON_RELEASED_MARK at
 * RDCHMON_MARK_INDEX of its window and exit with RDCHMON_EXIT_RELEASED.
 * Setup waits RDCHMON_CLOSE_MS plus RDCHMON_RELEASE_MS, ends a slow
 * teardown only after reading the mark on the live window, and holds
 * every other exit code, including that of a program without this
 * contract, until Windows restarts.
 */
#define RDCHMON_CLOSE_MS 5000UL
#define RDCHMON_RELEASE_MS 5000UL
#define RDCHMON_EXIT_RELEASED 0x52484D00UL
#define RDCHMON_EXIT_INPUT_OWED 0x52484D01UL
#define RDCHMON_MARK_INDEX 0
#define RDCHMON_WINDOW_EXTRA 4
#define RDCHMON_RELEASED_MARK 0x52484D52L

#endif
