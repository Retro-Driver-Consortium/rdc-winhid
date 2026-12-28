/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calibload.h"

static int applicable(const struct rdch_load_context *context,
                      const struct rdch_cal_record *record)
{
    if (!record)
        return 0;
    if (context->shared_tuple) {
        if (record->mode != 4 || !context->protocol)
            return 0;
    } else if (record->mode != 0 && record->mode != 2) {
        return 0;
    }

    /* A reset or blank tuple can persist the unverified state. A
     * complete serial fit needs a matching, nonzero credential. */
    if (!record->points && context->protocol && !context->verified_baud)
        return record->protocol == context->protocol && !record->verified;
    return rdch_cal_matches_port(record, context->protocol, context->verified_baud);
}

struct rdch_load_decision rdch_load_decide(const struct rdch_load_context *context,
    const struct rdch_load_binding *canonical,
    const struct rdch_load_binding *backup)
{
    const struct rdch_cal_record *candidate =
        canonical->value == RDCH_LOAD_VALID ? canonical->record : 0;
    const struct rdch_cal_record *alternate =
        backup->value == RDCH_LOAD_VALID ? backup->record : 0;
    enum rdch_load_admission no_fit =
        context->required_fit ? RDCH_LOAD_FENCE : RDCH_LOAD_UNCALIBRATED;
    struct rdch_load_decision decision = {0};

    decision.canonical_revision = candidate ? candidate->revision : 0;
    decision.backup_revision = alternate ? alternate->revision : 0;
    decision.admission = no_fit;
    if (context->kind != RDCH_ST_KIND_SCREEN && context->kind != RDCH_ST_KIND_PEN)
        return decision;

    if (context->delivery != RDCH_LOAD_START) {
        decision.action = RDCH_LOAD_KEEP;
        if (context->current) {
            decision.revision = context->current->revision;
            decision.calibration_valid = applicable(context, context->current) &&
                                         context->current->points != 0;
            if (decision.calibration_valid)
                decision.admission = RDCH_LOAD_DELIVER;
        }
        if (context->delivery == RDCH_LOAD_DEFERRED ||
            !applicable(context, candidate) || !candidate->revision ||
            (decision.revision &&
             rdch_revision_compare(candidate->revision, decision.revision) != 1))
            return decision;
        decision.action = RDCH_LOAD_CANONICAL;
        decision.record = candidate;
    } else if (applicable(context, candidate)) {
        decision.action = RDCH_LOAD_CANONICAL;
        decision.record = candidate;
    } else {
        int absent = canonical->value == RDCH_LOAD_ABSENT;
        int registry = context->source == RDCH_LOAD_REGISTRY_PAIR;
        int missing_ini = absent && !registry && context->ini_missing;

        if (missing_ini && !context->retry_elapsed) {
            decision.action = RDCH_LOAD_RETRY;
            return decision;
        }
        if (!(canonical->value == RDCH_LOAD_DAMAGED ||
              missing_ini || (absent && registry)) ||
            !applicable(context, alternate))
            return decision;
        decision.action = RDCH_LOAD_BACKUP;
        decision.record = alternate;
    }

    decision.revision = decision.record->revision;
    decision.calibration_valid = decision.record->points != 0;
    decision.admission = decision.calibration_valid ? RDCH_LOAD_DELIVER : no_fit;
    return decision;
}

void rdch_load_install(struct rdch_cap *cap, const struct rdch_load_decision *decision,
                       rdch_u32 *fit_sequence)
{
    if (decision->action == RDCH_LOAD_CANONICAL || decision->action == RDCH_LOAD_BACKUP) {
        rdch_cap_install(cap, decision->record);
        ++*fit_sequence;
    }
}
