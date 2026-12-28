/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: portinf_logic.c */
/* s5-tests: logic_policy logic_rows logic_catalog logic_prompt */
#include <stdio.h>
#include <string.h>
#include "../portinf_logic.h"

static const char *current;
#define CHECK(x) do { if (!(x)) { printf("%s FAIL %d\n", current, __LINE__); return 0; } } while (0)

static int logic_policy(void)
{
    static const enum inf_policy input[] = {
        INF_ABSENT, INF_IGNORE, INF_WARN, INF_BLOCK, INF_UNREADABLE
    };
    static const unsigned rank[] = {0, 1, 2, 3, 2};
    static const enum inf_policy result[] = {INF_WARN, INF_IGNORE, INF_WARN, INF_BLOCK};
    unsigned i, j, k, max;
    for (i = 0; i < 5; ++i) {
        for (j = 0; j < 5; ++j) {
            for (k = 0; k < 5; ++k) {
                max = rank[i] > rank[j] ? rank[i] : rank[j];
                if (rank[k] > max)
                    max = rank[k];
                CHECK(inf_effective_policy(input[i], input[j], input[k]) == result[max]);
            }
        }
    }
    return 1;
}

static int logic_rows(void)
{
    CHECK(inf_route_row(4, 0) == INF_ROW_COUNT);
    CHECK(inf_route_row(5, 0) == INF_2000);
    CHECK(inf_route_row(5, 1) == INF_XP);
    CHECK(inf_route_row(5, 2) == INF_2003);
    CHECK(inf_route_row(6, 0) == INF_VISTA);
    CHECK(inf_route_row(6, 1) == INF_7);
    return 1;
}

static int catalog_row(enum inf_row row)
{
    struct inf_catalog c = {1, 1, 1, 1, INF_2000, 1};
    c.verified_on = row;
    CHECK(inf_catalog_accepted(row, &c));
    /* The accepted SHA-1 signature may be the SHA-1 part of a dual signature. */
    c.sha1_signature = 0;
    CHECK(!inf_catalog_accepted(row, &c));
    c.sha1_signature = 1;
    c.exact_sha1_members = 0;
    CHECK(!inf_catalog_accepted(row, &c));
    c.exact_sha1_members = 1;
    c.signature_accepted = 0;
    CHECK(!inf_catalog_accepted(row, &c));
    c.signature_accepted = 1;
    c.verified_on = (enum inf_row)((row + 1) % INF_ROW_COUNT);
    CHECK(!inf_catalog_accepted(row, &c));
    c.verified_on = row;
    c.exact_catalog = 0;
    CHECK(!inf_catalog_accepted(row, &c));
    c.exact_catalog = 1;
    c.declaration = 0;
    CHECK(!inf_catalog_accepted(row, &c));
    return 1;
}

static int prompt_row(enum inf_row row)
{
    struct inf_catalog c = {1, 1, 1, 1, INF_2000, 1};
    struct inf_admission e = {0, 1, 1, 1, 1, 0, 0, 0};
    c.verified_on = row;
    if (row < INF_VISTA) {
        CHECK(inf_predict_prompt(row, INF_IGNORE, 0, &c, &e) == INF_QUIET);
        CHECK(inf_predict_prompt(row, INF_IGNORE, 1, &c, &e) ==
              (row == INF_2000 ? INF_QUIET : INF_REFUSE));
        CHECK(inf_predict_prompt(row, INF_WARN, 0, &c, &e) == INF_WARN_PROMPT);
        CHECK(inf_predict_prompt(row, INF_WARN, 1, &c, &e) == INF_REFUSE);
        CHECK(inf_predict_prompt(row, INF_BLOCK, 0, &c, &e) == INF_REFUSE);
        e.whql = 1;
        e.trusted_publisher = 0;
        CHECK(inf_predict_prompt(row, INF_BLOCK, 1, &c, &e) == INF_QUIET);
    } else {
        CHECK(inf_predict_prompt(row, INF_BLOCK, 1, &c, &e) == INF_QUIET);
        e.whql = 1;
        e.trusted_publisher = 0;
        CHECK(inf_predict_prompt(row, INF_IGNORE, 0, &c, &e) == INF_REFUSE);
        e.publisher_prompt = 1;
        CHECK(inf_predict_prompt(row, INF_IGNORE, 0, &c, &e) == INF_PUBLISHER_PROMPT);
        CHECK(inf_predict_prompt(row, INF_IGNORE, 1, &c, &e) == INF_REFUSE);
        e.trusted_publisher = 1;
        e.publisher_prompt = 0;
        if (row == INF_VISTA) {
            e.finish_install = 1;
            CHECK(inf_predict_prompt(row, INF_IGNORE, 0, &c, &e) == INF_REFUSE);
            e.finish_install = 0;
        }
        e.quiet_path = 0;
        CHECK(inf_predict_prompt(row, INF_IGNORE, 1, &c, &e) == INF_REFUSE);
        e.quiet_path = 1;
    }
    e.cancel_path = 0;
    CHECK(inf_predict_prompt(row, INF_IGNORE, 1, &c, &e) == INF_REFUSE);
    e.cancel_path = 1;
    c.signature_accepted = 0;
    CHECK(inf_predict_prompt(row, INF_IGNORE, 0, &c, &e) == INF_REFUSE);
    return 1;
}

static int logic_catalog(void)
{
    int row;
    for (row = INF_2000; row < INF_ROW_COUNT; ++row)
        if (!catalog_row((enum inf_row)row))
            return 0;
    return 1;
}

static int logic_prompt(void)
{
    int row;
    for (row = INF_2000; row < INF_ROW_COUNT; ++row)
        if (!prompt_row((enum inf_row)row))
            return 0;
    return 1;
}

static const struct {
    const char *name;
    int (*run)(void);
} tests[] = {
    { "logic_policy", logic_policy }, { "logic_rows", logic_rows },
    { "logic_catalog", logic_catalog }, { "logic_prompt", logic_prompt }
};

int main(int argc, char **argv)
{
    unsigned i;
    int failed = 0;
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], tests[i].name))
            continue;
        current = tests[i].name;
        if (tests[i].run())
            printf("%s ok\n", current);
        else
            failed = 1;
    }
    return failed;
}
