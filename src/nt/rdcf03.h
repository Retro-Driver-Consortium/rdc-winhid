/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The quiet mark of a TrackPoint behind RMI4 F03 (record 0027, section 10). */
#ifndef RDCF03_H
#define RDCF03_H

/* All at PASSIVE_LEVEL, from the pad's worker. */
/* Whether a TrackPoint command was interrupted earlier in this boot, also by
 * an instance of the driver that has been unloaded since. */
BOOLEAN RdcF03Quiet(void);
/* Before a transaction that sends TrackPoint commands: writes the mark ahead
 * of them, so that no failure to write it can follow an interruption. FALSE
 * when the registry does not take it: then no multi-byte command may be sent. */
BOOLEAN RdcF03Arm(void);
/* After it: Interrupted keeps the mark for the rest of the boot, else it is
 * taken back. */
void RdcF03Finish(BOOLEAN Interrupted);

#endif
