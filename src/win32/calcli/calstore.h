/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALSTORE_H
#define RDCH_CALSTORE_H

#include "calib.h"
#include "winstore.h"

enum cal_store_kind {
    CAL_STORE_INI = 1, CAL_STORE_9X, CAL_STORE_NT,
    CAL_STORE_HOSTED, CAL_STORE_SERIAL
};

enum cal_store_outcome {
    CAL_STORE_OK, CAL_STORE_BUSY, CAL_STORE_UNAVAILABLE, CAL_STORE_TOO_LARGE,
    CAL_STORE_DAMAGED, CAL_STORE_RESTORED_FROM_BACKUP, CAL_STORE_UNCONFIRMED,
    CAL_STORE_STALE, CAL_STORE_UNRESOLVED, CAL_STORE_ARCHIVE_FULL,
    CAL_STORE_KEY_CONFLICT
};

enum cal_store_readback {
    CAL_STORE_MATCHING, CAL_STORE_NEWER, CAL_STORE_UNREADABLE,
    CAL_STORE_AMBIGUOUS, CAL_STORE_OLD
};

struct cal_store_port {
    unsigned protocol;
    rdch_u32 baud;
};

struct cal_store_snapshot {
    char binding[RDCH_INI_ID_MAX + 1];
    unsigned present, sealed;
    struct cal_store_port port;
    rdch_u32 revision;
    rdch_u8 record[RDCH_CAL_BYTES];
};

struct cal_store_location {
    const char *ini_path;             /* Absolute, resolved local RDCHID.INI. */
    const char *registry_root;        /* Exact installed parent of Calibration. */
    /* Required for serial. Read current configured protocol and baud under
     * the gate. The callback may borrow the INI image for the call. */
    int (*port)(void *, const struct rdch_ini *, struct cal_store_port *);
    /* Fresh authorized Identity. Check binding, root and session/generation.
     * Omit only for an offline route. */
    enum rdch_reg_auth (*identity)(void *, const char *, rdch_u32 *);
    /* Save flags 0 through 4. A live authorization returns a write token.
     * Check the echoed revision, authority, serial applicability and any
     * pointer-loss confirmation. */
    enum rdch_reg_auth (*authorize)(void *, unsigned, const rdch_u8 *, rdch_u32 *);
    void (*end)(void *, rdch_u32);
    void *context;
    /* Optional authority for migrating unrelated revision-zero legacy tuples. */
    rdch_u32 (*initial_revision)(const void *, const struct rdch_ini_binding *);
    /* The caller attests the complete installed INI inventory is this binding.
     * Permits row 12 if BAK contains only this applicable binding. */
    int sole_ini_binding;
    /* Optional exact-spelling check before registry recovery or observation. */
    enum cal_store_outcome (*check_binding)(void *);
    void (*end_capture)(void *);
    /* Create an HKLM-relative binding after authorization under the registry gate. */
    enum cal_store_outcome (*create_binding)(void *, const char *);
};

struct cal_store {
    const struct rdch_winapi *api;
    struct cal_store_location location;
    enum cal_store_kind kind;
    char binding[RDCH_INI_ID_MAX + 1], key[512];
    struct rdch_winfile file;
    struct rdch_reg_gate reg_gate;
    struct rdch_reg_path reg_path;
    struct rdch_store_ops borrowed;
    struct rdch_storeio ini;
    struct rdch_store_repair repair;
    struct rdch_recover_binding scope;
    struct rdch_recover_source source;
    struct rdch_ini_binding replacement;
    struct cal_store_snapshot attempted;
    struct cal_store_port port;
    const struct cal_store_snapshot *baseline;
    rdch_u32 token, seen[4];
    unsigned id_len, tuple, serial, held, active, flag, repaired, stale;
    unsigned collect, evidence_failed, token_ready, attempted_valid, restore;
    unsigned changed;          /* a recovery or repair wrote the store since it was opened */
};

/* Buffers for INI must be disjoint, each RDCH_INI_MAX bytes. Prevent
 * same-thread reentry across store objects and from producer callbacks.
 * Keep the object and buffers alive and stationary until release. */
const char *cal_store_registry_root(enum cal_store_kind, const char *installed,
                                    const char *identity_path);
enum cal_store_outcome cal_store_open(struct cal_store *, const char *,
    enum cal_store_kind, const char *identity_path, const struct rdch_winapi *,
    const struct cal_store_location *, char *scratch, char *image);
/* A retained gate also permits authorized backup recovery and flag-4
 * authorization after an eligible journal promotion. If token is nonzero,
 * Apply it under the same gate before proceeding to another operation. */
enum cal_snapshot_mode { CAL_SNAPSHOT_RELEASE, CAL_SNAPSHOT_RECOVER, CAL_SNAPSHOT_KEEP };
enum cal_store_outcome cal_store_snapshot(struct cal_store *,
    struct cal_store_snapshot *, enum cal_snapshot_mode);
/* Successful writes leave the gate held. Apply store->token synchronously
 * and pass results 6/7 to classify_readback before release. Release sends
 * End for the token, including on cancellation. Failed writes release. */
enum cal_store_outcome cal_store_commit(struct cal_store *,
    const struct rdch_cal_record *, const struct cal_store_snapshot *);
enum cal_store_outcome cal_store_reset(struct cal_store *,
    const struct cal_store_snapshot *);
enum cal_store_outcome cal_store_verify(struct cal_store *,
    const struct rdch_cal_record *, const struct cal_store_snapshot *);
enum cal_store_outcome cal_store_repair(struct cal_store *, const char *);
/* Authorize only the same applicable sealed canonical, under the gate.
 * The caller must first obtain fresh live Identity under that gate. */
enum cal_store_outcome cal_store_reapply(struct cal_store *, const struct cal_store_snapshot *);
/* Recheck the sealed canonical under the retained gate before Apply. */
int cal_store_confirm_apply(struct cal_store *);
enum cal_store_readback cal_store_classify_readback(struct cal_store *,
    const struct cal_store_snapshot *baseline);
enum cal_store_outcome cal_store_release(struct cal_store *);
/* Setup must establish the exact owned locator and offline state before
 * calling. Uses the normal writer and releases the gate on return. */
enum cal_store_outcome cal_store_migrate_offline(struct cal_store *);

#endif
