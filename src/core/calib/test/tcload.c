/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "calibload.h"

static unsigned failures;
#define CHECK(test) do { if (!(test)) { \
    printf("FAIL tcload line %u: %s\n", (unsigned)__LINE__, #test); \
    ++failures; \
} } while (0)

static const struct rdch_cal_record fit = {
    2, 4, {8192, 0, 0, 0, 8192, 0}, {0}, {0},
    0, 0, RDCH_CAL_UNBOUND, 0, 1
};
static const struct rdch_cal_record reset = {
    0, 0, {0}, {0}, {0}, 0, 0, 0, 0, 8
};
static const struct rdch_cal_record tuple = {
    4, 4, {0}, {0, 4095, 0, 4095}, {0, 65535U, 0, 65535U},
    0, 3, 0, 19200, 7
};
static const struct rdch_cal_record blank = {
    4, 0, {0}, {0}, {0, 65535U, 0, 65535U}, 0, 3, 0, 0, 9
};

static void snapshots(void)
{
    struct rdch_load_context ctx = {0};
    struct rdch_load_binding c = {RDCH_LOAD_VALID, &fit};
    struct rdch_cal_record older = fit;
    struct rdch_load_binding b = {RDCH_LOAD_VALID, 0};
    struct rdch_load_decision d;

    ctx.kind = RDCH_ST_KIND_SCREEN;
    b.record = &older;
    older.revision = 5;
    /* 7.2, 7.3: an intact binding in the returned INI wins regardless
     * of the backup revision or damage elsewhere in the image. */
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_CANONICAL && d.record == &fit);
    CHECK(d.revision == 1 && d.calibration_valid && d.admission == RDCH_LOAD_DELIVER);
    CHECK(d.canonical_revision == 1 && d.backup_revision == 5);

    /* 7.3: a damaged selected binding permits only a valid backup.
     * Ignore any record bytes accompanying a non-VALID classification. */
    c.value = RDCH_LOAD_DAMAGED;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_BACKUP && d.record == &older);
    CHECK(d.revision == 5 && d.calibration_valid && d.canonical_revision == 0);
    b.value = RDCH_LOAD_DAMAGED;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE &&
          d.admission == RDCH_LOAD_UNCALIBRATED && d.backup_revision == 0);
    b.value = RDCH_LOAD_VALID;

    /* 7.3: unreadable contents and absence within a returned INI do
     * not unlock backup delivery, even after the retry window. */
    ctx.retry_elapsed = 1;
    c.value = RDCH_LOAD_UNAVAILABLE;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && d.admission == RDCH_LOAD_UNCALIBRATED);
    CHECK(!d.record && !d.revision && !d.calibration_valid);
    c.value = RDCH_LOAD_ABSENT;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && d.admission == RDCH_LOAD_UNCALIBRATED);

    /* Registry row 19 allows the same A/V pair to deliver from backup.
     * Selection leaves the two observed binding classifications intact. */
    ctx.source = RDCH_LOAD_REGISTRY_PAIR;
    ctx.retry_elapsed = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_BACKUP && d.record == &older);
    CHECK(d.admission == RDCH_LOAD_DELIVER && d.revision == 5);
    CHECK(c.value == RDCH_LOAD_ABSENT && b.value == RDCH_LOAD_VALID);
    CHECK(d.canonical_revision == 0 && d.backup_revision == 5);
    ctx.source = RDCH_LOAD_FILE_SNAPSHOT;

    /* 7.3: a missing INI retries for 2 s before verified BAK delivery.
     * With no usable BAK, required-fit delivery stays fenced. */
    ctx.ini_missing = 1;
    ctx.retry_elapsed = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_RETRY && !d.record && !d.revision);
    CHECK(d.admission == RDCH_LOAD_UNCALIBRATED);
    ctx.required_fit = 1;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_RETRY && d.admission == RDCH_LOAD_FENCE);
    ctx.retry_elapsed = 1;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_BACKUP && d.revision == 5);
    b.value = RDCH_LOAD_UNAVAILABLE;
    ctx.required_fit = 1;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE &&
          d.admission == RDCH_LOAD_FENCE && !d.revision && !d.calibration_valid);
}

static void applicability(void)
{
    struct rdch_load_context ctx = {0};
    struct rdch_cal_record other = tuple;
    struct rdch_load_binding c = {RDCH_LOAD_VALID, 0};
    struct rdch_load_binding b = {RDCH_LOAD_VALID, &tuple};
    struct rdch_load_decision d;

    c.record = &other;
    ctx.kind = RDCH_ST_KIND_PEN;
    ctx.shared_tuple = ctx.required_fit = 1;
    ctx.protocol = 3;
    ctx.verified_baud = 19200;

    /* 6.1, 7.2, 7.3, 7.5 Block 22: mismatch bars installation, but
     * the validated canonical revision still feeds the comparison. */
    other.protocol = 2;
    other.revision = 10;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && d.admission == RDCH_LOAD_FENCE && !d.record);
    CHECK(d.canonical_revision == 10 && d.backup_revision == 7);
    ctx.required_fit = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE &&
          d.admission == RDCH_LOAD_UNCALIBRATED && !d.record);
    c.value = RDCH_LOAD_DAMAGED;
    ctx.required_fit = 1;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_BACKUP && d.record == &tuple && d.calibration_valid);
    CHECK(d.canonical_revision == 0 && d.backup_revision == 7);
    b.record = &other;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && !d.record && !d.calibration_valid);
    CHECK(d.admission == RDCH_LOAD_FENCE && d.backup_revision == 10);
    b.record = &tuple;
    c.value = RDCH_LOAD_VALID;
    other.protocol = 3;
    /* The decoded credential is 32-bit, including when the low words match. */
    other.verified = 19200UL + 65536UL;
    b.value = RDCH_LOAD_ABSENT;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE &&
          d.admission == RDCH_LOAD_FENCE && d.canonical_revision == 10);
    ctx.required_fit = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE &&
          d.admission == RDCH_LOAD_UNCALIBRATED && !d.record);

    /* 6.1, 7.5 Start load: an applicable legacy tuple keeps revision
     * zero. A sealed blank tuple installs at its saved revision even
     * on a required-fit route; it cannot make Calibration valid true. */
    other = tuple;
    other.revision = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_CANONICAL && d.calibration_valid && !d.revision);
    other.verified = 0;
    ctx.verified_baud = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE &&
          d.admission == RDCH_LOAD_UNCALIBRATED && !d.calibration_valid);
    ctx.required_fit = 1;
    c.record = &blank;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_CANONICAL && d.record == &blank);
    CHECK(d.revision == 9 && !d.calibration_valid);

    other = blank;
    c.record = &other;
    other.protocol = 2;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && d.admission == RDCH_LOAD_FENCE);
    other.protocol = blank.protocol;
    other.verified = tuple.verified;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && d.admission == RDCH_LOAD_FENCE);

    c.record = &blank;
    ctx.verified_baud = 19200;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE &&
          d.admission == RDCH_LOAD_FENCE && d.canonical_revision == 9);

    /* 6.1: affine and shared-tuple routes use their own mapping
     * domains. 3.2 and 7.5 exclude pad and refusal rows. */
    c.record = &tuple;
    ctx.shared_tuple = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && d.admission == RDCH_LOAD_FENCE);
    c.record = &fit;
    ctx.shared_tuple = 1;
    ctx.protocol = 0;
    ctx.verified_baud = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && d.admission == RDCH_LOAD_FENCE);
    ctx.shared_tuple = ctx.required_fit = 0;
    ctx.kind = RDCH_ST_KIND_PAD;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE &&
          d.admission == RDCH_LOAD_UNCALIBRATED && !d.calibration_valid);
    ctx.kind = RDCH_ST_KIND_REFUSAL;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_NONE && d.admission == RDCH_LOAD_UNCALIBRATED);
}

static void refresh(void)
{
    struct rdch_load_context ctx = {0};
    struct rdch_cal_record candidate = fit;
    struct rdch_cal_record current = fit;
    struct rdch_load_binding c = {RDCH_LOAD_VALID, 0};
    struct rdch_load_binding b = {RDCH_LOAD_VALID, &fit};
    struct rdch_load_decision d;

    c.record = &candidate;
    ctx.kind = RDCH_ST_KIND_SCREEN;
    ctx.delivery = RDCH_LOAD_REFRESH;
    ctx.current = &current;
    current.revision = 0xffffffffUL;

    /* 7.1 and 7.5: authorized Apply uses wrapping order. Equal,
     * older and half-range ambiguous revisions keep the running fit. */
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_CANONICAL && d.revision == 1);
    candidate.revision = 0xffffffffUL;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.revision == current.revision);
    candidate.revision = 0xfffffffeUL;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.calibration_valid);
    candidate.revision = 0x7fffffffUL;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && !d.record);

    /* 7.3 and 7.5: a failed, transient, or inapplicable Apply preserves
     * live state. Backup and missing-INI retry are startup delivery rules. */
    c.value = RDCH_LOAD_DAMAGED;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.revision == current.revision);
    c.value = RDCH_LOAD_UNAVAILABLE;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.calibration_valid);
    c.value = RDCH_LOAD_ABSENT;
    ctx.ini_missing = 1;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP);
    ctx.ini_missing = 0;
    c.value = RDCH_LOAD_VALID;
    c.record = &tuple;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.canonical_revision == 7);

    /* An installed reset still has a revision. The default mapping
     * also stays in force when no record has ever been installed. */
    c.value = RDCH_LOAD_UNAVAILABLE;
    ctx.current = &reset;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && !d.record && !d.calibration_valid);
    CHECK(d.revision == reset.revision && d.admission == RDCH_LOAD_UNCALIBRATED);
    ctx.required_fit = 1;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.revision == reset.revision &&
          d.admission == RDCH_LOAD_FENCE);
    ctx.required_fit = 0;
    ctx.current = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && !d.record && !d.revision && !d.calibration_valid);

    /* Legacy zero is accepted at startup, but cannot replace a running
     * legacy fit. The first positive revision can. */
    c.value = RDCH_LOAD_VALID;
    c.record = &candidate;
    ctx.current = &current;
    current.revision = 0;
    candidate.revision = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.calibration_valid && !d.record && !d.revision);
    candidate.revision = 1;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_CANONICAL && d.revision == 1);
    candidate.revision = 0x80000000UL;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_CANONICAL && d.revision == 0x80000000UL);

    current.revision = 0xffffffffUL;
    /* 7.5 Start load: deferred Apply leaves the running revision alone.
     * The receiving owner's next start installs the saved reset. */
    ctx.delivery = RDCH_LOAD_DEFERRED;
    c.record = &reset;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.revision == current.revision);
    CHECK(d.calibration_valid && !d.record && d.canonical_revision == 8);
    ctx.delivery = RDCH_LOAD_START;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_CANONICAL && d.record == &reset);
    CHECK(d.revision == 8 && !d.calibration_valid);
}

static void refresh_after_baud_change(void)
{
    struct rdch_load_context ctx = {0};
    struct rdch_load_binding c = {RDCH_LOAD_VALID, &tuple};
    struct rdch_load_binding b = {RDCH_LOAD_ABSENT, 0};
    struct rdch_load_decision d;

    ctx.kind = RDCH_ST_KIND_SCREEN;
    ctx.shared_tuple = ctx.required_fit = 1;
    ctx.protocol = tuple.protocol;
    ctx.verified_baud = tuple.verified;
    ctx.delivery = RDCH_LOAD_REFRESH;
    ctx.current = &tuple;

    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.calibration_valid);
    CHECK(d.admission == RDCH_LOAD_DELIVER);

    ctx.verified_baud = 9600;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.revision == tuple.revision && !d.record);
    CHECK(!d.calibration_valid && d.admission == RDCH_LOAD_FENCE);
    ctx.required_fit = 0;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_KEEP && d.revision == tuple.revision && !d.record);
    CHECK(!d.calibration_valid && d.admission == RDCH_LOAD_UNCALIBRATED);
}

static void zero_point_admission(void)
{
    const struct rdch_cal_record *records[] = {&reset, &blank};
    struct rdch_load_context ctx = {0};
    struct rdch_load_binding c = {RDCH_LOAD_VALID, 0};
    struct rdch_load_binding b = {RDCH_LOAD_VALID, 0};
    struct rdch_load_decision d;
    unsigned i;
    int required;

    ctx.kind = RDCH_ST_KIND_SCREEN;
    ctx.current = &fit;
    for (i = 0; i < sizeof records / sizeof records[0]; ++i) {
        c.record = b.record = records[i];
        ctx.shared_tuple = c.record->mode == 4;
        ctx.protocol = c.record->protocol;
        for (required = 0; required <= 1; ++required) {
            enum rdch_load_admission expected =
                required ? RDCH_LOAD_FENCE : RDCH_LOAD_UNCALIBRATED;

            ctx.required_fit = required;
            ctx.delivery = RDCH_LOAD_START;
            c.value = RDCH_LOAD_VALID;
            d = rdch_load_decide(&ctx, &c, &b);
            CHECK(d.action == RDCH_LOAD_CANONICAL && d.record == c.record);
            CHECK(d.revision == c.record->revision && !d.calibration_valid);
            CHECK(d.admission == expected);

            c.value = RDCH_LOAD_DAMAGED;
            d = rdch_load_decide(&ctx, &c, &b);
            CHECK(d.action == RDCH_LOAD_BACKUP && d.record == b.record);
            CHECK(d.revision == b.record->revision && !d.calibration_valid);
            CHECK(d.admission == expected);

            ctx.delivery = RDCH_LOAD_REFRESH;
            c.value = RDCH_LOAD_VALID;
            d = rdch_load_decide(&ctx, &c, &b);
            CHECK(d.action == RDCH_LOAD_CANONICAL && d.record == c.record);
            CHECK(d.revision == c.record->revision && !d.calibration_valid);
            CHECK(d.admission == expected);
        }
    }
}

static int same_record(const struct rdch_cal_record *a,
                       const struct rdch_cal_record *b)
{
    rdch_u8 a_bytes[RDCH_SEAL_BYTES], b_bytes[RDCH_SEAL_BYTES];

    return rdch_cal_encode(a_bytes, sizeof a_bytes, a) &&
           rdch_cal_encode(b_bytes, sizeof b_bytes, b) &&
           memcmp(a_bytes, b_bytes, sizeof a_bytes) == 0;
}

struct producer {
    struct rdch_cap cap;
    const struct rdch_cal_record *leaving;
    unsigned leaves;
    rdch_u32 fit_sequence;
};

static void leave(void *context, unsigned kind)
{
    struct producer *producer = context;

    CHECK(kind == 0);
    CHECK(producer->cap.has_record &&
          same_record(&producer->cap.installed, producer->leaving));
    ++producer->leaves;
}

static void publish(void)
{
    struct rdch_cap_host host = {0};
    struct producer producer = {0};
    struct rdch_cap *cap = &producer.cap;
    struct rdch_load_context ctx = {0};
    struct rdch_load_binding c = {RDCH_LOAD_VALID, &reset};
    struct rdch_cal_record fallback = fit;
    struct rdch_load_binding b = {RDCH_LOAD_VALID, 0};
    struct rdch_load_decision d;
    rdch_u32 observed_sequence, observed_revision;

    b.record = &fallback;
    host.leave = leave;
    cap->host = &host;
    cap->context = &producer;
    cap->running = 1;
    cap->installed = fit;
    cap->has_record = 1;
    producer.leaving = &fit;
    producer.fit_sequence = 10;
    observed_sequence = producer.fit_sequence;
    ctx.kind = RDCH_ST_KIND_SCREEN;
    ctx.current = &cap->installed;

    /* 7.5: deferred Apply leaves mapping and revision intact. A live
     * install tears down delivery and publishes record and revision
     * through the same rdch_cap_install call under the delivery lock. */
    ctx.delivery = RDCH_LOAD_DEFERRED;
    d = rdch_load_decide(&ctx, &c, &b);
    rdch_load_install(cap, &d, &producer.fit_sequence);
    CHECK(!producer.leaves && cap->has_record && same_record(&cap->installed, &fit));
    CHECK(producer.fit_sequence == observed_sequence);
    CHECK(d.admission == RDCH_LOAD_DELIVER);
    ctx.required_fit = 1;
    ctx.delivery = RDCH_LOAD_REFRESH;
    d = rdch_load_decide(&ctx, &c, &b);
    rdch_load_install(cap, &d, &producer.fit_sequence);
    CHECK(producer.leaves == 1 && cap->has_record && same_record(&cap->installed, &reset));
    CHECK(cap->installed.revision == d.revision && d.admission == RDCH_LOAD_FENCE);
    CHECK(producer.fit_sequence == observed_sequence + 1);

    /* Model Block 22's snapshot and recheck around a fallback publication.
     * The revision is unchanged, so only the sequence detects the race. */
    observed_sequence = producer.fit_sequence;
    observed_revision = cap->installed.revision;
    fallback.revision = observed_revision;
    producer.leaving = &reset;
    ctx.delivery = RDCH_LOAD_START;
    c.value = RDCH_LOAD_DAMAGED;
    d = rdch_load_decide(&ctx, &c, &b);
    CHECK(d.action == RDCH_LOAD_BACKUP && d.admission == RDCH_LOAD_DELIVER);
    rdch_load_install(cap, &d, &producer.fit_sequence);
    CHECK(producer.leaves == 2 && same_record(&cap->installed, &fallback));
    CHECK(cap->installed.revision == observed_revision);
    CHECK(!(cap->installed.revision == observed_revision &&
            producer.fit_sequence == observed_sequence));
}

int main(void)
{
    snapshots();
    applicability();
    refresh();
    refresh_after_baud_change();
    zero_point_admission();
    publish();
    if (failures)
        return 1;
    puts("PASS tcload");
    return 0;
}
