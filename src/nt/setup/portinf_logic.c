/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "setupcore.h"
#include "portinf_logic.h"

static enum inf_policy policy_value(enum inf_policy value)
{
    switch (value) {
    case INF_ABSENT:
    case INF_IGNORE:
    case INF_WARN:
    case INF_BLOCK:
        return value;
    default:
        return INF_WARN;
    }
}

enum inf_policy inf_effective_policy(enum inf_policy machine,
                                    enum inf_policy user, enum inf_policy group)
{
    enum inf_policy policy = policy_value(machine);
    user = policy_value(user);
    group = policy_value(group);
    if (user > policy)
        policy = user;
    if (group > policy)
        policy = group;
    return policy == INF_ABSENT ? INF_WARN : policy;
}

enum inf_row inf_route_row(unsigned major, unsigned minor)
{
    if (major < 5)
        return INF_ROW_COUNT;
    if (major == 5 && minor <= 2)
        return (enum inf_row)minor;
    if (major == 6 && minor == 0)
        return INF_VISTA;
    return INF_7;
}

int inf_catalog_accepted(enum inf_row row, const struct inf_catalog *catalog)
{
    return (unsigned)row < INF_ROW_COUNT && catalog &&
           catalog->declaration && catalog->exact_catalog && catalog->exact_sha1_members &&
           catalog->sha1_signature && catalog->verified_on == row && catalog->signature_accepted;
}

enum inf_prompt inf_predict_prompt(enum inf_row row, enum inf_policy policy,
                                   int unattended, const struct inf_catalog *catalog,
                                   const struct inf_admission *evidence)
{
    if ((unsigned)row >= INF_ROW_COUNT ||
        (!evidence->inbox && !inf_catalog_accepted(row, catalog)))
        return INF_REFUSE;
    if (unattended && (!evidence->quiet_path || !evidence->cancel_path))
        return INF_REFUSE;

    if (row < INF_VISTA) {
        /* From XP on, SetupAPI's non-interactive mode refuses a package it
         * would otherwise take without a question under Ignore. */
        if (evidence->inbox || evidence->whql ||
            (policy == INF_IGNORE && (!unattended || row == INF_2000)))
            return INF_QUIET;
        if (policy == INF_WARN && !unattended)
            return INF_WARN_PROMPT;
        return INF_REFUSE;
    }

    if (row == INF_VISTA && evidence->finish_install)
        return INF_REFUSE;
    if (evidence->quiet_path &&
        (evidence->inbox || (evidence->trusted_catalog && evidence->trusted_publisher)))
        return INF_QUIET;
    if (!unattended && evidence->publisher_prompt)
        return INF_PUBLISHER_PROMPT;
    return INF_REFUSE;
}
