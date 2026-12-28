/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_STOREIO_H
#define RDCH_STOREIO_H

#include "inifmt.h"
#include "recover.h"

#define RDCH_STORE_LIVE 0xffffffffUL
#define RDCH_STORE_BATCH_MAX 9999999UL
#define RDCH_STORE_TICKS_PER_DAY 0x1800b0UL

enum rdch_store_route { RDCH_STORE_DOS, RDCH_STORE_WIN16, RDCH_STORE_WIN32 };
#define RDCH_ENV_WIN_REAL      0x001u
#define RDCH_ENV_WIN_STANDARD  0x002u
#define RDCH_ENV_WIN_ENHANCED  0x004u
#define RDCH_ENV_WIN_BOX       0x008u
#define RDCH_ENV_WIN_4680      0x010u
#define RDCH_ENV_DESQVIEW      0x020u
#define RDCH_ENV_SWITCHER      0x040u
#define RDCH_ENV_AMBIGUOUS     0x080u
#define RDCH_ENV_QUALIFIED     0x100u
#define RDCH_ENV_GATE          0x200u

/* Mapped indications from the DOS multiplex/EXEC probes or Win16 host
 * flags. QUALIFIED includes foreground and reentry protection, and in
 * enhanced mode successful task-exit notification registration. */
struct rdch_store_env {
    enum rdch_store_route route;
    unsigned flags;
};

enum rdch_store_io_result {
    RDCH_IO_OK, RDCH_IO_BUSY, RDCH_IO_ABANDONED, RDCH_IO_ERROR,
    RDCH_IO_MISSING, RDCH_IO_LIMIT, RDCH_IO_UNCERTAIN
};

struct rdch_store_probe {
    unsigned error;              /* Zero means a second handle is open. */
    unsigned extended;           /* Immediate DOS extended error, or zero. */
    unsigned sharing;            /* Win32 sharing violation indication. */
};

enum rdch_store_outcome {
    RDCH_STORE_CANONICAL, RDCH_STORE_ABSENT, RDCH_STORE_SAVED,
    RDCH_STORE_RESTART, RDCH_STORE_BACKUP, RDCH_STORE_BUSY,
    RDCH_STORE_UNAVAILABLE, RDCH_STORE_UNCONFIRMED, RDCH_STORE_TOO_LARGE,
    RDCH_STORE_DAMAGED, RDCH_STORE_UNRESOLVED, RDCH_STORE_CAP,
    RDCH_STORE_DOS_WINDOWS, RDCH_STORE_EXIT_DOS, RDCH_STORE_ROLLED_BACK,
    RDCH_STORE_SUPERSEDED, RDCH_STORE_APPLY_STALE, RDCH_STORE_APPLY_EXPIRED
};

struct rdch_store_digest {
    rdch_u32 size, crc;
    unsigned present;
    rdch_u32 fnv1a;
};

#define RDCH_STORE_FNV1A_INIT 2166136261u
/* Pass the previous result to continue over the next chunk. */
rdch_u32 rdch_store_fnv1a(rdch_u32, const void *, rdch_u32);

/* The caller confirms the complete source set and the first unused batch
 * before acquisition. On resume, confirm the existing batch and attest
 * previously completed moves in its destination slots. For each present
 * slot, record length, CRC-32 (initial zero) and FNV-1a (initial
 * RDCH_STORE_FNV1A_INIT) over exactly size bytes. The callback reads
 * immutable confirmed bytes by slot index and offset, including for an
 * already moved slot on resume. Return nonzero only after filling count
 * bytes. Keep the reference independent of both live and batch names,
 * and available through final verification. A digest alone cannot confirm
 * an isolated source or destination. If both names exist, compare them
 * exactly and preserve both for conflict resolution. */
struct rdch_store_archive_plan {
    rdch_u32 batch;
    unsigned cross, resume;
    struct rdch_store_digest source[4], destination[4];
    int (*confirmed_read)(const void *, unsigned, rdch_u32, char *, unsigned);
    const void *confirmed_context;
};

struct rdch_store_ops {
    int (*environment)(void *, struct rdch_store_env *);
    /* Enter/leave the adapter's DOS error-handler scope if applicable. */
    int (*enter)(void *, const struct rdch_store_env *);
    void (*leave)(void *);
    enum rdch_store_io_result (*try386)(void *, rdch_u32 *, unsigned *);
    /* OK also covers a conclusive stale reply for the exact acquisition. */
    enum rdch_store_io_result (*release386)(void *, rdch_u32);
    /* Keep the permanent sibling GAT private and exclusive. The adapter
     * handles DOS create/close/reopen or Win32 OPEN_ALWAYS. Probe uses a
     * second read-only deny-none handle and saves extended error before
     * another DOS service call. close_gat is called after every open_gat
     * attempt. It is idempotent and returns OK once no handle remains. */
    enum rdch_store_io_result (*open_gat)(void *);
    struct rdch_store_probe (*probe_gat)(void *);
    enum rdch_store_io_result (*close_probe)(void *);
    enum rdch_store_io_result (*close_gat)(void *);
    enum rdch_store_io_result (*try_mutex)(void *);
    void (*release_mutex)(void *);
    /* Read a closed snapshot, or use the owned NEW handle during staging.
     * LIMIT means the complete bytes do not fit in the supplied buffer. */
    enum rdch_store_io_result (*read)(void *, enum rdch_recover_name,
                                      char *, rdch_u32, rdch_u32 *);
    enum rdch_recover_compare (*compare)(void *, enum rdch_recover_name,
                                         enum rdch_recover_name);
    enum rdch_recover_compare (*matches)(void *, enum rdch_recover_name,
                                         const char *, rdch_u32);
    enum rdch_store_io_result (*create_new)(void *);
    enum rdch_store_io_result (*write_new)(void *, const char *, rdch_u32);
    enum rdch_store_io_result (*flush)(void *, enum rdch_recover_name);
    enum rdch_store_io_result (*close_new)(void *);
    enum rdch_store_io_result (*rename)(void *, enum rdch_recover_name,
                                       enum rdch_recover_name);
    enum rdch_store_io_result (*remove)(void *, enum rdch_recover_name);
    enum rdch_store_io_result (*mkdir_xar)(void *);
    enum rdch_store_io_result (*mkdir_batch)(void *, unsigned, rdch_u32);
    enum rdch_store_io_result (*barrier)(void *);
    rdch_u32 (*ticks)(void *);
    void (*delay)(void *, unsigned);
    /* RDCH_STORE_LIVE addresses a journal name. A batch index addresses
     * the same basename in RDCOLD, with B or X slots selecting A or X.
     * read_at must fill the requested chunk or return an error. During
     * staging, size and read_at use the owned NEW handle. A missing batch
     * or slot is MISSING, including when its parent directory is absent.
     * size may return LIMIT if the length cannot fit in rdch_u32. */
    enum rdch_store_io_result (*size)(void *, enum rdch_recover_name,
                                      rdch_u32, rdch_u32 *);
    enum rdch_store_io_result (*read_at)(void *, enum rdch_recover_name,
                                         rdch_u32, rdch_u32, char *, unsigned);
    /* Same-volume no-overwrite rename into an existing batch directory. */
    enum rdch_store_io_result (*move_batch)(void *, enum rdch_recover_name,
                                            rdch_u32);
    /* OK means the batch exists, MISSING means it is absent. mkdir_batch
     * creates a new batch and refuses an existing destination. Both the
     * RDCOLD parent creation and batch creation need namespace barriers. */
    enum rdch_store_io_result (*batch_status)(void *, unsigned, rdch_u32);
};

struct rdch_storeio;

/* Scope and exact user-confirmed plans belong to the caller. Serve only
 * the requested lazy observation. For READ_CANDIDATE, build into image
 * and set length and candidate[n-1]. For rows 9, 10 and 13 use
 * rdch_store_build_repair and supply binding_sources with the candidate.
 * The core checks framing and exact inequality again. Retain
 * authorizations until the core calls end.
 * CROSS is also requested at gated acquisition, even without a live pair.
 * Supply the confirmed move map and directory state, and revalidate the
 * target, source eligibility and surviving evidence under the gate. Set
 * confirmed to NO for a stale plan, even if the map is still available.
 * For a recorded continuation, supply resume below and leave published,
 * staged and moved for the core to derive from exact matches. */
struct rdch_store_repair {
    int (*observe)(void *, struct rdch_storeio *,
                   const struct rdch_recover_decision *);
    /* Return APPLY_STALE for wire result 6 or APPLY_EXPIRED for result 7.
     * These signals trigger durable reclassification under the same gates.
     * A returned APPLY_STALE or APPLY_EXPIRED confirms persistence only.
     * Return SAVED from the callback for a successful live Apply. */
    enum rdch_store_outcome (*apply)(void *, const char *, rdch_u32);
    void (*end)(void *);
    void *context;
    /* Optional flag-4 authorization and Apply for an already marked RDY
     * recovered after a lost token. Called only after durable exact readback. */
    enum rdch_store_outcome (*reapply)(void *, const char *, rdch_u32);
};

struct rdch_store_write {
    const struct rdch_ini_edit *edit;
    const rdch_u32 *revisions;     /* Independently validated candidates. */
    unsigned revision_count;
    rdch_u32 producer_revision;
    /* Under ownership, compare the baseline and fetch fresh Identity.
     * Return OK for routes with no producer, setting its revision to zero. */
    enum rdch_recover_fact (*identity)(void *, const struct rdch_ini *,
                                       rdch_u32 *);
    enum rdch_recover_fact (*authorize)(void *, const char *, rdch_u32);
    /* Return APPLY_STALE for wire result 6 or APPLY_EXPIRED for result 7.
     * These signals trigger durable reclassification under the same gates.
     * A returned APPLY_STALE or APPLY_EXPIRED confirms persistence only.
     * Return SAVED from the callback for a successful live Apply. */
    enum rdch_store_outcome (*apply)(void *, const char *, rdch_u32);
    void (*end)(void *);
    void *context;
};

/* An immutable continuation for this store, supplied before rdch_store_run
 * or rdch_store_run_paired. Keep it and all spans outside both work buffers.
 * Set setup_resumed when a recorded row-13 plan is past RDY cleanup. Keep
 * it set even if READ_SETUP can no longer validate the plan. READ_SETUP
 * must revalidate the recorded inventory, selected settings and surviving
 * evidence, and READ_CANDIDATE must use that selection.
 * For a cross-link continuation, replacement holds the exact sealed,
 * distinct candidate recorded by the plan. archive[i] holds the confirmed
 * bytes of source[i] for target[i], even when the live name has been reused.
 * An unused span has a null data pointer. Keep the continuation until its
 * outcome is confirmed. A null resume uses ordinary recovery. */
struct rdch_store_resume {
    unsigned setup_resumed;
    struct rdch_ini_span replacement;
    struct rdch_ini_span archive[3];
};

/* One session per resolved canonical store. Buffers must be disjoint.
 * The caller keeps the session to carry the repeated contention hint. */
struct rdch_storeio {
    const struct rdch_store_ops *ops;
    void *context;
    const struct rdch_store_repair *repair;
    const struct rdch_store_resume *resume;
    char *scratch, *image;
    rdch_u32 scratch_capacity, image_capacity, length;
    struct rdch_recover_observation observation;
    struct rdch_store_digest expected[RDCH_NAMES];
    unsigned owner_kind, restart_hint, was_busy, active, shared_warning;
    unsigned namespace_synced;
    /* Receipt result 0 requires a confirmed outcome and this flag. */
    unsigned live_applied;
};

/* Build an exact numbered candidate from a selected live or archive name.
 * For a single binding, the caller selects and restamps the replacement
 * before calling. The same helper can copy an unchanged verified image. */
enum rdch_recover_compare rdch_store_rebuild(
    struct rdch_storeio *, enum rdch_recover_name,
    const struct rdch_ini_edit *, unsigned);

/* Read INI, BAK, BAD or ineligible RDY against the gated snapshot.
 * On V or D, use the salvage iterators for repair evidence. Returned spans
 * borrow scratch until the next store read. Copy anything the plan keeps. */
enum rdch_recover_class rdch_store_repair_source(
    struct rdch_storeio *, enum rdch_recover_name, struct rdch_ini *);

/* Row 9 supplies only the replacements for damaged INI bindings and a null
 * settings base. Rows 10 and 13 supply a sound settings-only base and the
 * complete binding union. The confirmed plan chooses sections, fit or
 * reset, and fresh revisions (including live Identity and evidence
 * already moved or removed by the confirmed plan).
 * Keep the base, IDs and records outside the session's scratch and image. */
enum rdch_recover_compare rdch_store_build_repair(
    struct rdch_storeio *, unsigned row, unsigned candidate,
    const struct rdch_ini_span *settings, const struct rdch_ini_replacements *);

void rdch_storeio_init(struct rdch_storeio *, const struct rdch_store_ops *,
                       void *, char *, rdch_u32, char *, rdch_u32);
/* A null write runs recovery only. Paired operations take the caller's
 * mutex before any journal I/O. The caller retains the Setup resume plan.
 * Paired recovery and publication hooks run while both gates are owned. */
enum rdch_store_outcome rdch_store_run(struct rdch_storeio *, int paired,
                                      const struct rdch_store_write *);
/* Continue a paired Setup plan after the file step is confirmed. The
 * continuation borrows the already-held mutex and may checkpoint its plan. */
enum rdch_store_outcome rdch_store_run_paired(
    struct rdch_storeio *, const struct rdch_store_write *,
    enum rdch_store_outcome (*)(void *, enum rdch_store_outcome), void *);
/* Read-only delivery. A binding-damaged canonical is returned with
 * DAMAGED so the caller can validate that binding or consult BAK. */
enum rdch_store_outcome rdch_store_read(struct rdch_storeio *,
                                       struct rdch_ini_span *);
/* For a damaged or inapplicable selected binding in the returned INI. */
enum rdch_store_outcome rdch_store_read_backup(struct rdch_storeio *,
                                              struct rdch_ini_span *);
/* Explicit settings removal. Preserves completed archives and GAT. */
enum rdch_store_outcome rdch_store_purge(struct rdch_storeio *, int paired);
enum rdch_store_outcome rdch_store_move_archives(
    struct rdch_storeio *, int paired, const struct rdch_store_archive_plan *);
/* Reacquire after interruption and classify the attempted publication.
 * Immutable candidate and optional old canonical must be outside both work
 * buffers. A null baseline means initial absence. An optional binding id
 * limits the revision check to that binding. Never invokes Apply. */
enum rdch_store_outcome rdch_store_confirm(
    struct rdch_storeio *, int paired, const struct rdch_ini_span *candidate,
    const struct rdch_ini_span *baseline, const struct rdch_ini_span *binding);
int rdch_store_rotation_delay(const struct rdch_store_ops *, void *,
                               enum rdch_store_route);

#endif
