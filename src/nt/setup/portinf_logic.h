/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PORTINF_LOGIC_H
#define PORTINF_LOGIC_H

enum inf_row { INF_2000, INF_XP, INF_2003, INF_VISTA, INF_7, INF_ROW_COUNT };
enum inf_policy { INF_ABSENT, INF_IGNORE, INF_WARN, INF_BLOCK, INF_UNREADABLE };
enum inf_prompt { INF_REFUSE, INF_QUIET, INF_WARN_PROMPT, INF_PUBLISHER_PROMPT };
enum inf_presence { INF_UNRESOLVED, INF_NONPRESENT, INF_PRESENT };

/* Signature acceptance describes the SHA-1 signature on verified_on,
 * including when the catalog also has another signature. */
struct inf_catalog {
    int declaration, exact_catalog, exact_sha1_members;
    int sha1_signature;
    enum inf_row verified_on;
    int signature_accepted;
};

struct inf_admission {
    int whql, trusted_catalog, trusted_publisher;
    int quiet_path, cancel_path, publisher_prompt, finish_install;
    int inbox; /* Exact, qualified in-box evidence. */
};

enum inf_policy inf_effective_policy(enum inf_policy machine,
                                    enum inf_policy user, enum inf_policy group);
/* Return INF_ROW_COUNT for versions below the INF route range. */
enum inf_row inf_route_row(unsigned major, unsigned minor);
int inf_catalog_accepted(enum inf_row row, const struct inf_catalog *catalog);
enum inf_prompt inf_predict_prompt(enum inf_row row, enum inf_policy policy,
                                   int unattended, const struct inf_catalog *catalog,
                                   const struct inf_admission *evidence);
#endif
