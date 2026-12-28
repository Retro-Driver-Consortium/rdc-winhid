/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALIBCAP_H
#define RDCH_CALIBCAP_H

#include "calib.h"
#include "rdchctl.h"
#include "rdchstat.h"

enum rdch_cap_result {
    RDCH_CAP_OK, RDCH_CAP_UNSUPPORTED, RDCH_CAP_MALFORMED, RDCH_CAP_SHORT,
    RDCH_CAP_UNAUTHORIZED, RDCH_CAP_BUSY, RDCH_CAP_STALE, RDCH_CAP_EXPIRED,
    RDCH_CAP_INVALID, RDCH_CAP_DEFERRED, RDCH_CAP_REFUSED
};

enum rdch_cap_save {
    RDCH_CAP_SAVE_FIT, RDCH_CAP_RESET, RDCH_CAP_VERIFY, RDCH_CAP_REPAIR,
    RDCH_CAP_REAPPLY
};

#define RDCH_CAP_DOWN          1U
#define RDCH_CAP_IN_RANGE      2U
#define RDCH_CAP_MULTIPLE      4U
#define RDCH_CAP_WRONG_TOOL    8U
#define RDCH_CAP_DISCONTINUITY 16U
#define RDCH_CAP_QUEUE         16U

struct rdch_cap_route {
    rdch_u32 id, generation;
    unsigned kinds; /* Bit indexed by RDCH_ST_KIND_*. */
    int bind_owner;
    rdch_u16 bounds[4]; /* Native tuple bounds or full normalized bounds. */
    rdch_u16 store, binding_len;
    const char *binding;
    /* Optional installed parent of Calibration, relative to HKLM. Identity
     * uses it only for store 4. Keep the path alive while in use, like binding. */
    const char *path;
    rdch_u16 path_len;
};

struct rdch_cap_host {
    rdch_u32 (*clock)(void *);
    int (*authorized)(void *, rdch_u32 operation, const void *owner);
    int (*allowed)(void *, rdch_u32 operation, unsigned kind, unsigned flags);
    /* True for a peer lease or write token at this locator, or a running
     * stream check there (including this owner's running check). */
    int (*locator_busy)(void *);
    /* Enter releases held output and returns whether the tool is known up.
     * Leave releases output and rearms ordinary delivery after fresh up.
     * Kind 0 on live Apply and handback means all collections. */
    int (*enter)(void *, unsigned kind);
    void (*leave)(void *, unsigned kind);
    /* Check route and serial credentials and, for Verify, the terminal
     * check ID, owner and full baseline. Return OK, STALE, EXPIRED, INVALID
     * or REFUSED. The core has already validated the record format. */
    enum rdch_cap_result (*candidate)(void *, unsigned flags, const void *owner,
                                       rdch_u32 token,
                                       const struct rdch_cal_record *);
    /* Confirm durable canonical readback and recheck current applicability.
     * Fill actual with the read record,
     * or with the caller-verified bytes on routes without producer readback.
     * Return OK, DEFERRED, STALE, INVALID or REFUSED. Publication is separate. */
    enum rdch_cap_result (*confirm)(void *, const void *owner,
                                     const rdch_u8 *expected, rdch_u8 *actual);
};

struct rdch_cap_sample {
    rdch_u32 ms;
    rdch_u16 x, y, flags;
};

struct rdch_cap_token {
    rdch_u32 value, stamp;
    const void *owner;
    unsigned kind;
};

/* One instance per physical delivery owner, shared by its collection rows.
 * Hold the producer's delivery lock across all operations and callbacks,
 * including locator exclusion for peers and stream checks. Callbacks may
 * not reenter. Stream wire calls and transport span checking are adapter
 * work. Drive tick independently of requests and input. Initialize once,
 * stop before reusing a slot, and change its generation on every start.
 * Supply every callback and keep the host table and binding alive while in use. */
struct rdch_cap {
    const struct rdch_cap_host *host;
    void *context;
    struct rdch_cap_route route;
    struct rdch_cap_token lease, write, expired_lease, expired_write;
    rdch_u32 *sequence;
    rdch_u32 renewed, last_ms;
    /* Delivery uses this record when has_record is set, under the same lock
     * that protects the revision reported by Identity. */
    struct rdch_cal_record installed;
    rdch_u8 pending[RDCH_CAL_BYTES];
    struct rdch_cap_sample queue[RDCH_CAP_QUEUE];
    unsigned count, overflow, wait_up, have_level, level, running;
    int has_record;
};

/* Share a zero-initialized token sequence across the producer's owners.
 * Serialize access to it with the same delivery lock. */
void rdch_cap_init(struct rdch_cap *, const struct rdch_cap_host *, void *,
                   rdch_u32 *sequence);
void rdch_cap_start(struct rdch_cap *, const struct rdch_cap_route *,
                    const struct rdch_cal_record *);
/* Hand back a host-validated record to a running owner. Hold the delivery
 * lock across capture teardown, pending write revocation, the leave callback
 * for all collections, and publication. Leave releases held output and
 * rearms ordinary delivery after fresh up. Null clears the record.
 * The revision is private to authorized Identity. */
void rdch_cap_install(struct rdch_cap *, const struct rdch_cal_record *);
void rdch_cap_tick(struct rdch_cap *);
void rdch_cap_cleanup(struct rdch_cap *, const void *owner);
void rdch_cap_stop(struct rdch_cap *);
/* Feed the selected collection before mapping, with section 5.1 flags. */
int rdch_cap_valid_lift(unsigned flags);
void rdch_cap_sample(struct rdch_cap *, rdch_u16 x, rdch_u16 y, unsigned flags);
/* Return transport status (0 to 4) and bytes written. Input and output may
 * alias. Size at offset 2 counts bytes after the 24-byte header. Adapters
 * translate DOS/PM opcodes to RDCHCTL_CAL_* codes. */
enum rdch_cap_result rdch_cap_call(struct rdch_cap *, rdch_u32 operation,
                                   const void *owner, const rdch_u8 *input,
                                   unsigned length, rdch_u8 *out,
                                   unsigned capacity, unsigned *written);
#endif
