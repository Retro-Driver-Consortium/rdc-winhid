/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALIBLOAD_H
#define RDCH_CALIBLOAD_H

#include "calibcap.h"

/* These states mirror rdch_bind_classify. Classify each binding
 * independently and supply a decoded record for VALID. Backup VALID
 * requires a seal. For read-only file selection, map an over-limit
 * canonical image to DAMAGED here so an applicable verified backup
 * is eligible (section 7.2). Retain the over-limit classification
 * separately for store reporting and recovery. */
enum rdch_load_value {
    RDCH_LOAD_ABSENT, RDCH_LOAD_VALID, RDCH_LOAD_DAMAGED, RDCH_LOAD_UNAVAILABLE
};

struct rdch_load_binding {
    enum rdch_load_value value;
    const struct rdch_cal_record *record;
};

enum rdch_load_delivery {
    RDCH_LOAD_START, RDCH_LOAD_REFRESH, RDCH_LOAD_DEFERRED
};

enum rdch_load_source {
    RDCH_LOAD_FILE_SNAPSHOT, RDCH_LOAD_REGISTRY_PAIR
};

struct rdch_load_context {
    unsigned kind; /* RDCH_ST_KIND_* */
    unsigned protocol; /* Zero for HID. */
    rdch_u32 verified_baud; /* Zero for an unverified serial port. */
    int shared_tuple, required_fit;
    enum rdch_load_delivery delivery;
    /* In-force record, including a saved reset, blank or legacy fit.
     * Null means only the default mapping is in force. */
    const struct rdch_cal_record *current;
    enum rdch_load_source source;
    /* File snapshots only. Set ini_missing with ABSENT canonical when
     * the entire INI is missing. retry_elapsed marks the end of the wait. */
    int ini_missing, retry_elapsed;
};

enum rdch_load_action {
    RDCH_LOAD_NONE, RDCH_LOAD_CANONICAL, RDCH_LOAD_BACKUP,
    RDCH_LOAD_KEEP, RDCH_LOAD_RETRY
};

enum rdch_load_admission {
    RDCH_LOAD_UNCALIBRATED, RDCH_LOAD_FENCE, RDCH_LOAD_DELIVER
};

struct rdch_load_decision {
    enum rdch_load_action action;
    const struct rdch_cal_record *record; /* Borrowed from the chosen binding. */
    rdch_u32 revision; /* Resulting revision in force. KEEP preserves it. */
    int calibration_valid;
    /* Admission from calibration alone, including during RETRY and
     * after publishing a zero-point record. */
    enum rdch_load_admission admission;
    /* Independently validated comparison inputs for section 7.4.
     * The caller retains the binding classifications, including legacy V/0. */
    rdch_u32 canonical_revision, backup_revision;
};

/* REFRESH is an authorized Apply after canonical readback. The caller
 * performs authorization, durable readback and generation checks. */
struct rdch_load_decision rdch_load_decide(const struct rdch_load_context *,
    const struct rdch_load_binding *canonical,
    const struct rdch_load_binding *backup);

/* Hold the producer's delivery/publication lock through installation and
 * updating admission. Keep the borrowed record stable through publication.
 * Pass the producer's Block 22 fit sequence. Each install publishes the
 * whole record and advances that sequence even at the same revision.
 * For other actions the helper changes neither the record nor the sequence.
 * For direct startup via rdch_cap_start, advance the sequence under the
 * same lock. On stop or rebind, clear the in-force state and advance the
 * sequence under that lock. Recheck it with the rest of the snapshot
 * after Block 22 observation (section 7.4). */
void rdch_load_install(struct rdch_cap *, const struct rdch_load_decision *,
                       rdch_u32 *fit_sequence);

#endif
