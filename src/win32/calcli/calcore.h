/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALCORE_H
#define RDCH_CALCORE_H

#include "calibcap.h"

struct cal_link {
    void *ctx;
    int (*call)(void *, rdch_u32, const rdch_u8 *, unsigned,
                rdch_u8 *, unsigned, unsigned *);
};

struct cal_clock {
    void *ctx;
    rdch_u32 (*now_ms)(void *);
    void (*sleep_ms)(void *, rdch_u32);
};

enum cal_key { CAL_KEY_NONE, CAL_KEY_ACCEPT, CAL_KEY_RETRY, CAL_KEY_CANCEL };
enum cal_target_state { CAL_TARGET_START, CAL_TARGET_REDRAW };

struct cal_ui {
    void *ctx;
    void (*show_target)(void *, unsigned, enum cal_target_state);
    /* Points are borrowed for this call. NULL closes and clears the preview. */
    void (*show_preview)(void *, const struct rdch_cal_point *, unsigned);
    enum cal_key (*poll_key)(void *);
    unsigned (*display_rotation)(void *);
    int (*display_changed)(void *);
};

enum cal_result {
    CAL_OK = RDCH_CAP_OK,
    CAL_UNSUPPORTED = RDCH_CAP_UNSUPPORTED,
    CAL_MALFORMED = RDCH_CAP_MALFORMED,
    CAL_SHORT = RDCH_CAP_SHORT,
    CAL_UNAUTHORIZED = RDCH_CAP_UNAUTHORIZED,
    CAL_BUSY = RDCH_CAP_BUSY,
    CAL_STALE = RDCH_CAP_STALE,
    CAL_EXPIRED = RDCH_CAP_EXPIRED,
    CAL_INVALID = RDCH_CAP_INVALID,
    CAL_DEFERRED = RDCH_CAP_DEFERRED,
    CAL_REFUSED = RDCH_CAP_REFUSED,
    CAL_CANCELLED, CAL_RETRY_OR_CANCEL, CAL_TIMEOUT, CAL_DISPLAY_CHANGED, CAL_PREVIEW_RETRY,
    CAL_SERIAL_PORT_BUSY,
    CAL_STREAM_LOST  /* the producer gave the stream check up */
};

enum cal_tool { CAL_FINGER = 1, CAL_PEN = 2 };

struct cal_identity {
    unsigned store, binding_len;
    rdch_u32 revision;
    char binding[193];
    char registry_path[260]; /* Optional HKLM-relative parent of Calibration. */
};

struct cal_options {
    unsigned hold_ms, target_seconds; /* Zero selects the default. */
    int tuple;
    rdch_u16 protocol;
    rdch_u32 verified;
};

struct cal_session {
    int begin_attempted;
    struct cal_link link;
    rdch_u32 id, generation;
    unsigned kind, tool;
    struct cal_identity identity;
    /* Token ownership stays with this session. Do not copy a live session. */
    rdch_u32 lease, write;
    struct cal_ui ui;
    struct cal_clock clock;
    rdch_u32 started, renewed, idle_ms, cap_ms;
    unsigned rotation;
};

/* Open a new or ended session. Identity is available on success. */
enum cal_result cal_session_open(struct cal_session *, const struct cal_link *,
                                 rdch_u32 id, rdch_u32 generation,
                                 unsigned kind, enum cal_tool);
/* CAL_OK leaves the lease live for Save. The caller must End if abandoning
 * the candidate (including a stale baseline). Keep the UI context alive
 * through Save or End. All exits from an active capture clear its trace. */
enum cal_result cal_session_capture(struct cal_session *, const struct cal_clock *,
                                    const struct cal_ui *, const struct cal_options *,
                                    struct rdch_cal_record *);
/* supply a check token for Verify only. On success, commit/read back under
 * the store gate and call Apply, or End to abandon the write token. */
enum cal_result cal_session_save(struct cal_session *, const struct rdch_cal_record *,
                                 rdch_u32 revision, enum rdch_cap_save,
                                 rdch_u32 check_token);
enum cal_result cal_session_apply(struct cal_session *);
/* A no-frame result still returns a check ID for a durable unverified save.
 * Checks are repeated until one verifies or CAL_STREAM_WAIT_MS has passed, as
 * are checks the producer gives up; CAL_STREAM_LOST means it still did then.
 * CAL_CANCELLED is the person's cancel alone. */
#define CAL_STREAM_WAIT_MS 10000UL
#define CAL_STREAM_BUSY_MS 1000UL
enum cal_result cal_session_stream(struct cal_session *, const struct cal_clock *,
                                   int (*cancel)(void), rdch_u32 *, int *);
void cal_stream_record(struct rdch_cal_record *, int tuple, unsigned protocol, rdch_u32 verified);
enum cal_result cal_session_end(struct cal_session *);

#endif
