/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_RECOVER_H
#define RDCH_RECOVER_H

enum rdch_recover_class { RDCH_A, RDCH_V, RDCH_D, RDCH_U, RDCH_L };
enum rdch_recover_fact {
    RDCH_PENDING, RDCH_OK, RDCH_NO, RDCH_ERROR, RDCH_UNCERTAIN,
    RDCH_LIMIT
};
enum rdch_recover_compare {
    RDCH_UNKNOWN, RDCH_DISTINCT, RDCH_IDENTICAL, RDCH_COMPARE_FAILED,
    RDCH_DISTINCT_OVERSIZE
};
enum rdch_recover_name {
    RDCH_INI, RDCH_NEW, RDCH_RDY, RDCH_BAK, RDCH_BAD,
    RDCH_B00, RDCH_B01, RDCH_B02, RDCH_B03,
    RDCH_X00, RDCH_X01, RDCH_X02, RDCH_X03, RDCH_NAMES
};
enum rdch_recover_phase {
    RDCH_NORMAL, RDCH_CREATED, RDCH_FLUSHED, RDCH_CLOSED,
    RDCH_MARKED, RDCH_READY, RDCH_MOVED, RDCH_PROMOTED,
    RDCH_RETRY_READY, RDCH_RETRIED,
    RDCH_CHANGED, RDCH_SYNCED, RDCH_CROSS_READY,
    RDCH_ROLLBACK_SYNC, RDCH_ROLLBACK_CHECK
};
enum rdch_recover_action {
    RDCH_OBSERVE, RDCH_BARRIER, RDCH_DELETE_NEW, RDCH_DELETE_RDY,
    RDCH_ARCHIVE_BAD, RDCH_QUARANTINE_RDY, RDCH_STAGE_BINDINGS,
    RDCH_STAGE_IMAGE, RDCH_STAGE_RESTORE, RDCH_STAGE_COPY,
    RDCH_STAGE_RESET, RDCH_FLUSH_NEW, RDCH_CLOSE_NEW, RDCH_MARK_RDY,
    RDCH_QUARANTINE_INI, RDCH_PROMOTE_RDY, RDCH_CREATE_XAR,
    RDCH_MOVE_XAR, RDCH_CANONICAL, RDCH_ABSENT, RDCH_UNAVAILABLE,
    RDCH_UNCONFIRMED, RDCH_TOO_LARGE, RDCH_UNRESOLVED, RDCH_DAMAGED,
    RDCH_CAP, RDCH_ROLLED_BACK
};
enum rdch_recover_read {
    RDCH_READ_COMPARE, RDCH_READ_EVIDENCE, RDCH_READ_FRAMING,
    RDCH_READ_INVENTORY, RDCH_READ_COVERAGE, RDCH_READ_AUTHORITY,
    RDCH_READ_SETUP, RDCH_READ_CANDIDATE, RDCH_READ_AUTHORIZATION,
    RDCH_READ_RESULT, RDCH_READ_MATCH, RDCH_READ_XAR,
    RDCH_READ_FINAL, RDCH_READ_CROSS
};

struct rdch_recover_binding {
    /* Index into the adapter's stable binding inventory for this observation. */
    unsigned damaged;               /* Member of the damaged binding set. */
    unsigned affected;              /* Will be rewritten by the selected scope. */
    enum rdch_recover_fact authority; /* Authority for this specific binding. */
};

struct rdch_recover_source {
    /* Bits 1u << name for independently verified, applicable records. */
    unsigned verified;
    /* Actual source of the fit in the candidate, or RDCH_NAMES for reset. */
    enum rdch_recover_name selected;
};

struct rdch_recover_cross {
    /* Exact confirmed proposal and surviving evidence agree under the gate.
       OK also attests source eligibility under the coverage/authority rules.
       NO includes declined, stale or unavailable confirmation. */
    enum rdch_recover_fact confirmed;
    enum rdch_recover_fact directory; /* RDCHXAR exists (OK) or is absent (NO). */
    enum rdch_recover_name first;    /* First old member of the equal pair. */
    enum rdch_recover_name second;   /* Second old member, distinct from first. */
    unsigned count;                 /* Two moves, plus any separate INI. */
    enum rdch_recover_name source[3]; /* Old entries, each listed once. */
    enum rdch_recover_name target[3]; /* Exact reserved X00 through X03 names. */
    unsigned staged;                 /* RDY is the exact sealed plan candidate,
                                        independently revalidated on resume. */
    unsigned published;              /* Current INI matches the distinct sealed
                                        plan candidate byte for byte. */
    unsigned moved;                  /* Bit per verified completed move.
                                        Old entry is gone and archive bytes
                                        match, even if the live name was
                                        reused by the plan candidate. */
};

struct rdch_recover_observation {
    unsigned registry;               /* Zero for file, nonzero for registry. */
    /* Registry C uses INI, B uses BAK, each A/V/D/U. Archive entries use A
       for free, U for failed required observation and any other class for
       occupied. Unused XAR slots are A. BAD is evidence even if verified. */
    enum rdch_recover_class file[RDCH_NAMES];
    enum rdch_recover_fact entry;    /* Acquisition barrier, PENDING to run. */
    enum rdch_recover_fact final;    /* Terminal barrier and reobservation. */
    unsigned terminal_checked;      /* Exact current terminal snapshot checked.
                                        Clear on mutation or observed change. */
    /* Upper triangle indexed by names. Compare bytes and size under gate. */
    enum rdch_recover_compare compare[RDCH_NAMES][RDCH_NAMES];
    unsigned salvage;                /* Bits for journal files with retained
                                        intact settings or binding evidence. */
    enum rdch_recover_fact rdy_evidence; /* OK if unique, only damaged evidence
                                           or uniqueness cannot be excluded. */
    enum rdch_recover_fact framing;  /* OK for framing damage, NO for bindings. */
    enum rdch_recover_fact inventory; /* OK only for complete inventory. */
    enum rdch_recover_fact bak_covers; /* Verified BAK covers every known binding. */
    enum rdch_recover_fact binding_scope; /* Selected binding repair is allowed.
                                            Registry uses this for its binding. */
    const struct rdch_recover_binding *bindings; /* Caller-owned scope inventory. */
    unsigned binding_count;          /* Entries in bindings, including all
                                        damaged and affected identities. */
    /* OK only if the exact confirmed Setup plan matches this target, inventory,
       selected sections/sources and surviving evidence after prescribed cleanup.
       NO if missing or stale. Adapter retains the plan through RDY cleanup. */
    enum rdch_recover_fact setup_plan;
    unsigned setup_resumed;          /* Set on entry when a recorded row 13
                                        plan is past prescribed RDY cleanup.
                                        Keep set if revalidation fails. */
    struct rdch_recover_cross cross;  /* count zero when no plan was presented. */
    /* Aggregate validation/comparison for each rebuild n=1..8, including
       displaced data and reserved archives. DISTINCT means valid and fits.
       COMPARE_FAILED also covers an invalid/unbuildable candidate.
       Registry only uses element zero, to report candidate validation.
       READ_CANDIDATE and READ_AUTHORIZATION give n in first and the
       selected stage action in second. STAGE_BINDINGS selects applicable
       BAK, then reset, for each damaged binding. STAGE_IMAGE selects
       applicable INI, BAD, BAK, then reset for each binding. Its ordinary
       settings come from Setup, then the INI overlay on BAK, then BAD
       and ineligible RDY for gaps, as specified in section 7.3.
       STAGE_RESTORE selects complete BAK (registry B). STAGE_COPY selects
       the verified INI when present, otherwise the eligible confirmed
       source. STAGE_RESET selects the sealed registry reset. */
    enum rdch_recover_compare candidate[8];
    /* For file rows 9, 10 and 13, READ_CANDIDATE supplies this caller-owned
       array indexed by bindings for the candidate it reports distinct.
       Entries are required for every damaged binding in row 9 and every
       affected binding in rows 10 and 13. Keep it valid through staging. */
    const struct rdch_recover_source *binding_sources;
    /* Aggregate of fresh Identity, all required flag 3 authorizations and
       applicable pointer-loss confirmation. NO is denial, UNCERTAIN includes
       unreadable live Identity. Cancel acquired tokens on unsuccessful exit. */
    enum rdch_recover_fact authorization;

    /* The following fields are held only in memory under the same gate.
       Start each acquisition at NORMAL. For an action with a continuation,
       carry the returned phase and row and supply its result on reentry. */
    enum rdch_recover_phase phase;
    unsigned row;                   /* Original row for the in-memory action. */
    enum rdch_recover_fact result;   /* OK for success, NO for definite failure,
                                       ERROR or UNCERTAIN for indeterminate
                                       failure. Report current observations. */
    enum rdch_recover_fact match;    /* OK only after current names and bytes
                                       match the phase's expected snapshot.
                                       On failed promotion verify pre-rename
                                       names/bytes before the one retry.
                                       Carry any mismatch from a successful
                                       namespace mutation across its barrier. */
    unsigned displaced;             /* An original entry has been displaced. */
    unsigned rollback;              /* Cancel before displacement if possible. */
    unsigned baseline_absent;       /* Baseline for conclusive rollback. */
};

struct rdch_recover_decision {
    enum rdch_recover_action action;
    unsigned row;                   /* Table row, zero before classification. */
    enum rdch_recover_phase next;   /* Phase to record after performing action. */
    unsigned arg;                   /* Read selector, rebuild n, or slot NAME.
                                       For MOVE_XAR, index in the exact plan.
                                       For QUARANTINE, reserved archive NAME;
                                       rename into BAD, not into that slot.
                                       For BARRIER, see enum below. */
    unsigned first;                 /* Pair when requesting READ_COMPARE. */
    unsigned second;
};

enum rdch_recover_barrier {
    RDCH_NAMESPACE, RDCH_ENTRY, RDCH_FINAL_ABSENT, RDCH_FINAL_CANONICAL
};
/* FINAL_CANONICAL includes data flush on file, then namespace barrier and
   exact readback. FINAL_ABSENT performs the namespace barrier and readback.
   Namespace barriers on the registry adapter are RegFlushKey. Registry stage
   actions set only C, retaining B. Observe actions leave phase unchanged.
   If its barrier is outstanding, report a successful namespace mutation
   as OK even when reobservation fails, then run the requested barrier
   before acting on the failed observation. */
struct rdch_recover_decision rdch_recover(
    const struct rdch_recover_observation *o);

#endif
