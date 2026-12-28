/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_STOREREG_H
#define RDCH_STOREREG_H

#include "inifmt.h"

enum rdch_reg_route { RDCH_REG_KERNEL, RDCH_REG_HOSTED, RDCH_REG_9X,
                      RDCH_REG_SERIAL };
enum rdch_reg_view { RDCH_REG_DEFAULT = 0, RDCH_REG_NATIVE64 = 0x0100 };
enum rdch_reg_value { RDCH_REG_CANON, RDCH_REG_BACKUP };
enum rdch_reg_io { RDCH_REG_OK, RDCH_REG_MISSING, RDCH_REG_BAD,
                   RDCH_REG_IO_ERROR };
enum rdch_reg_wait { RDCH_REG_OWNED, RDCH_REG_ABANDONED, RDCH_REG_HELD,
                     RDCH_REG_WAIT_ERROR };
enum rdch_reg_terminal { RDCH_REG_CURRENT, RDCH_REG_EMPTY, RDCH_REG_DAMAGED,
                         RDCH_REG_UNAVAILABLE, RDCH_REG_UNCONFIRMED,
                         RDCH_REG_BUSY, RDCH_REG_STALE,
                         RDCH_REG_SUPERSEDED, RDCH_REG_FAILED };

struct rdch_reg_path {
    const char *key;               /* Resolved installed binding key. */
    enum rdch_reg_route route;
    enum rdch_reg_view view;        /* NATIVE64 only for modern x64 serial. */
};

struct rdch_reg_os {
    int win9x;
    unsigned major;                 /* Zero when indeterminate on NT. */
    int terminal_server;            /* NT 4: -1 unknown, 0 no, 1 yes. */
};

struct rdch_reg_ops {
    /* Read returns BAD for non-REG_BINARY or over-capacity values. MISSING
       means missing value in an existing key. Set uses REG_BINARY. Key
       operations open existing keys only; flush reports a missing key
       as MISSING and other failures as IO_ERROR. */
    enum rdch_reg_io (*read)(void *, const struct rdch_reg_path *,
                            enum rdch_reg_value, rdch_u8 *, rdch_u32,
                            rdch_u32 *);
    enum rdch_reg_io (*set)(void *, const struct rdch_reg_path *,
                           enum rdch_reg_value, const rdch_u8 *, rdch_u32);
    enum rdch_reg_io (*remove)(void *, const struct rdch_reg_path *,
                              enum rdch_reg_value);
    enum rdch_reg_io (*flush)(void *, const struct rdch_reg_path *);

    /* Create/open noninheritable without initial ownership. The NT flag
       requests the SYSTEM/Administrators DACL and owner/DACL validation.
       Validate object type on every OS. Failure leaves no handle open. */
    int (*open_mutex)(void *, const char *name, int nt, void **handle);
    enum rdch_reg_wait (*wait_mutex)(void *, void *handle, unsigned timeout);
    void (*release_mutex)(void *, void *handle);
    void (*close_mutex)(void *, void *handle);
};

struct rdch_reg_gate {
    const struct rdch_reg_ops *ops;
    void *context, *mutex;
    int owned;
};

enum rdch_reg_auth { RDCH_REG_AUTH_OK, RDCH_REG_AUTH_DENIED,
                     RDCH_REG_AUTH_UNKNOWN };

struct rdch_reg_producer {
    void *context;
    /* Verify fresh Identity still names path and matches the live session
       and generation expected by the caller. NULL describes an offline route. */
    enum rdch_reg_auth (*identity)(void *, const struct rdch_reg_path *,
                                  rdch_u32 *revision);
    /* Validate candidate applicability, authority and any loss-of-pointer
       confirmation. A successful live authorization returns a nonzero token.
       Recheck the Identity session/generation in this call. */
    enum rdch_reg_auth (*authorize)(void *, unsigned flag, const rdch_u8 *,
                                   rdch_u32 *token);
    unsigned (*apply)(void *, rdch_u32 token);
    void (*cancel)(void *, rdch_u32 token);
};

enum rdch_reg_command { RDCH_REG_RECOVER_ONLY, RDCH_REG_WRITE, RDCH_REG_PURGE };

struct rdch_reg_request {
    enum rdch_reg_command command;
    int repair;                      /* Confirmed authority for this binding. */
    const rdch_u8 *reset;             /* Optional reset template with serial fields. */
    const rdch_u8 *baseline;          /* WRITE: NULL means verified initial absence. */
    const rdch_u8 *record;            /* WRITE: complete candidate; revision assigned here. */
    unsigned flag;                   /* WRITE: ordinary Save/Reset/Verify flag 0..2. */
    struct rdch_reg_producer producer;
};

struct rdch_reg_result {
    unsigned row;                    /* Terminal recovery row, when classified. */
    int repaired, wrote, apply_called; /* repaired/wrote imply confirmed storage. */
    unsigned apply_result;           /* Producer result, e.g. 9 for deferred. */
    rdch_u8 record[RDCH_CAL_BYTES];   /* Only usable on CURRENT. */
};

/* Fresh gate object per acquisition. Prevent same-thread reentry.
   CURRENT means ownership obtained.
   Take any earlier file gates first; run before releasing or doing store I/O. */
enum rdch_reg_terminal rdch_reg_acquire(struct rdch_reg_gate *,
    const struct rdch_reg_ops *, void *, const struct rdch_reg_os *);
void rdch_reg_release(struct rdch_reg_gate *);

/* Caller owns the gate throughout. Recovery and command use the same path.
   A repair ends the operation as CURRENT; retry a write from a fresh baseline. */
enum rdch_reg_terminal rdch_reg_run(const struct rdch_reg_gate *,
    const struct rdch_reg_path *, const struct rdch_reg_request *,
    struct rdch_reg_result *);

#endif
