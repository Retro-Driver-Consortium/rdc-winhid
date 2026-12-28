/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_INIFMT_H
#define RDCH_INIFMT_H

#include "rdchword.h"

#define RDCH_INI_MAX 32768UL
#define RDCH_INI_ID_MAX 192
#define RDCH_CAL_BYTES 64
#define RDCH_SEAL_BYTES 76

enum rdch_ini_result {
    RDCH_INI_LEGACY, RDCH_INI_CANONICAL, RDCH_INI_BINDING_DAMAGE,
    RDCH_INI_FRAMING_DAMAGE, RDCH_INI_TOO_LARGE, RDCH_INI_UNAVAILABLE
};

struct rdch_ini_span {
    const char *data;
    rdch_u32 len;
};

/* The image and returned spans borrow the caller's immutable bytes. */
struct rdch_ini {
    struct rdch_ini_span bytes;
    enum rdch_ini_result result;
    unsigned marked, rebuild;
};

struct rdch_ini_binding {
    struct rdch_ini_span id;
    rdch_u32 start, end;
    unsigned com, identified, valid, sealed;
    rdch_u8 record[RDCH_CAL_BYTES];
};

struct rdch_ini_section {
    struct rdch_ini_span name;
    rdch_u32 start, end;
    unsigned intact;                    /* Complete, unambiguous ordinary bytes. */
};

struct rdch_ini_replacements {
    const struct rdch_ini_binding *bindings;
    unsigned count;
    unsigned restamp_all;               /* Require replacements even for intact bindings. */
};

struct rdch_ini_edit {
    const char *key, *value;             /* Optional single [RDCHID] assignment. */
    const struct rdch_ini_binding *binding; /* Optional replacement or addition. */
    rdch_u32 (*initial_revision)(const void *, const struct rdch_ini_binding *);
    const void *revision_context;
    unsigned rebuild;                   /* Choose a distinct rebuild candidate. */
    const struct rdch_ini_span *retained;
    unsigned retained_count;
};

/* Seals also validate the record semantics. A legacy 64-byte value is opt-in. */
int rdch_seal_encode(rdch_u8 *seal, const rdch_u8 *record);
enum rdch_seal_health {
    RDCH_SEAL_BAD_FRAME, RDCH_SEAL_BAD_CRC, RDCH_SEAL_BAD_RECORD, RDCH_SEAL_VALID
};
enum rdch_seal_health rdch_seal_classify(rdch_u8 *, const rdch_u8 *, rdch_u32, int);
int rdch_seal_decode(rdch_u8 *record, const rdch_u8 *bytes, rdch_u32 len,
                     int allow_unsealed);

/* Components are nonempty byte spans, including possible zero bytes. */
int rdch_ini_id(char *out, rdch_u32 capacity,
                const struct rdch_ini_span *parts, unsigned count);

/* Ordering: -1 older, 0 equal, 1 newer, 2 ambiguous at half the ring. */
int rdch_revision_compare(rdch_u32 a, rdch_u32 b);
int rdch_revision_next(const rdch_u32 *seen, unsigned count,
                       rdch_u32 producer, rdch_u32 *next);

enum rdch_ini_result rdch_ini_parse(struct rdch_ini *ini, const char *bytes,
                                   rdch_u32 len);
/* Start at offset zero, then pass the preceding binding's end.
 * A damaged binding still returns its span and identity status. Its record is unusable. */
int rdch_ini_next(const struct rdch_ini *ini, rdch_u32 offset,
                  struct rdch_ini_binding *binding);
/* Recovery evidence only, even when the image has framing damage. Start at zero
 * for each iterator and resume at the preceding result's end. Neither iterator
 * changes the image classification or yields evidence from an over-limit image.
 * An identified binding contributes its identity even if its record is invalid.
 * On framing damage only independently sealed records can be valid.
 * Ordinary sections include trailing blank lines and comments up to the next
 * header. Use the exact [start,end) bytes only when intact is set. Non-intact
 * sections with recognizable names are reported so the caller can resolve
 * conflicts in the confirmed settings plan. Calibration and End are excluded. */
int rdch_ini_salvage_binding(const struct rdch_ini *ini, rdch_u32 offset,
                             struct rdch_ini_binding *binding);
int rdch_ini_salvage_section(const struct rdch_ini *ini, rdch_u32 offset,
                             struct rdch_ini_section *section);
/* A verified blank is applicable for stream admission, but has no fit. */
int rdch_ini_applicable(const struct rdch_ini_binding *binding,
                        unsigned protocol, rdch_u32 baud);

/* Output and all inputs must be disjoint. Output is usable only on CANONICAL.
 * A short caller buffer or exhaustion of distinct rebuilds is UNAVAILABLE.
 * For a missing legacy COM revision, initial_revision returns the caller's
 * authorized per-binding revision or zero to refuse. It must be deterministic. */
enum rdch_ini_result rdch_ini_build(const struct rdch_ini *ini,
                                   const struct rdch_ini_edit *edit,
                                   char *out, rdch_u32 capacity,
                                   rdch_u32 *len);

/* Same output contract as rdch_ini_build. Leave edit->binding null and pass
 * a caller-owned array of unique binding IDs with final authorized records
 * and nonzero revisions. Entries replace all occurrences of their ID, or are
 * appended in array order if absent. Every damaged binding must be covered.
 *
 * For a full-image rebuild, assemble the plan's selected ordinary bytes as
 * a sound base and supply the full binding union with newly assigned revisions.
 * Set restamp_all to require a replacement for every binding already in the
 * base. The caller resolves source precedence, eligibility and revision order.
 * Set edit->rebuild for distinct framing. An unchanged row 2 copy uses the
 * regular builder to preserve sealed binding bytes and revisions. */
enum rdch_ini_result rdch_ini_build_set(const struct rdch_ini *ini,
                                       const struct rdch_ini_edit *edit,
                                       const struct rdch_ini_replacements *set,
                                       char *out, rdch_u32 capacity,
                                       rdch_u32 *len);

#endif
