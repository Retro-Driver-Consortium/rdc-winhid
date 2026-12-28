/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALFLOW_H
#define RDCH_CALFLOW_H
#include "calstore.h"
#include "calcore.h"
#include "receipt.h"
#include "rdchstat.h"

enum cal_exit {
    CAL_DONE, CAL_SKIP, CAL_CANCEL, CAL_FAIL, CAL_RESTART, CAL_UNAVAILABLE_EXIT,
    CAL_ALREADY_USABLE, CAL_QUERY_APPLY_OR_RECOVER
};

enum cal_query_store {
    CAL_QUERY_STORE_UNKNOWN, CAL_QUERY_STORE_EMPTY, CAL_QUERY_STORE_USABLE,
    CAL_QUERY_STORE_APPLY, CAL_QUERY_STORE_RESTART, CAL_QUERY_STORE_RECOVERY,
    CAL_QUERY_STORE_DAMAGED, CAL_QUERY_STORE_PENDING
};

struct cal_query_row {
    const struct rdch_st_row *status;
    unsigned group; /* Nonzero census-local index for the exact store binding. */
    enum cal_query_store store;
    unsigned in_scope, qualified, configured_serial;
};

/* The family adapter verifies the scope and collects a read-only census.
 * Rows with the same group must use the same store observation. */
int cal_query_offer_row(const struct cal_query_row *, unsigned count, unsigned index);
enum cal_exit cal_query_result(const struct cal_query_row *, unsigned,
                               int context_ready, int census_complete);

enum cal_finish_stage {
    CAL_FINISH_NONE, CAL_FINISH_PENDING, CAL_FINISH_OFFERED,
    CAL_FINISH_ACCEPTED, CAL_FINISH_RESTART, CAL_FINISH_COMPLETE
};

struct cal_finish {
    rdch_u32 generation, last_attempt, permit, restart_boundary;
    enum cal_finish_stage stage;
    enum cal_exit outcome;
    unsigned ordinary_first_use;
};

/* Under the validated scope's admission guard. Setup checkpoints each
 * transition in its own progress slots before any offer, launch or receipt
 * retirement. A matching Claim is the durable Running state. */
int cal_finish_query(struct cal_finish *, rdch_u32);
int cal_finish_later(struct cal_finish *);
int cal_finish_issue(struct cal_finish *);
int cal_finish_invalidate(struct cal_finish *, enum rdch_receipt_status);
int cal_finish_key(const struct cal_finish *, rdch_u32, rdch_u32,
                   struct rdch_receipt_key *);
int cal_finish_fold(struct cal_finish *, enum rdch_receipt_status,
                    const struct rdch_receipt *);
int cal_finish_resume(struct cal_finish *, rdch_u32);
int cal_finish_first_use(const struct cal_finish *);

struct cal_publication {
    enum cal_exit exit_code;
    const char *message;
};

struct cal_publication cal_publish(enum cal_result target, enum cal_store_outcome *outcome,
    enum cal_result (*apply_peers)(void *), enum cal_store_readback (*readback)(void *),
    void *context);
enum cal_exit cal_unavailable_exit(int started);
/* A screen that needs a fit and whose controller auto has not found yet: it
 * has no binding until a stream check names it. serial_source is nonzero for
 * a producer that serves serial screens only; RDCHID.VXD serves others too,
 * and its row's reason names a serial one. */
int cal_serial_undetected(const struct rdch_st_row *, int serial_source);
/* The chooser lists the row for Reset, or else for a command that saves. */
int cal_listed(const struct rdch_st_row *, int reset, int serial_source);
const char *cal_hosted_root(const char *path, int nt_hosted);
#endif
