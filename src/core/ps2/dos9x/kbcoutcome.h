/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef KBCOUTCOME_H
#define KBCOUTCOME_H

/* Controller transaction outcomes. */
enum { KBC_FAILED = -1, KBC_CCB_AMBIGUOUS = -2, KBC_CLOSE_FAILED = -3, KBC_FOREIGN_ROUTE = 1 };

#ifdef RDCH_DOS_RESIDENT
int kbc_begin_unclaimed(u8 *ccb);
void kbc_retire_transaction(void);
#endif
int kbc_end_handoff(u8 ccb, int aux_int);
int kbc_command_active(void);
int kbc_retry_rollback(void);
int kbc_cleanup_owed(void);
int kbc_close_route(u8 target);

#endif
