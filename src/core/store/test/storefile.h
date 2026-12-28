/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_STOREFILE_H
#define RDCH_STOREFILE_H

#include "storeio.h"
#include "fakestore.h"

struct rdch_storefile {
    FakeStore disk;
    struct rdch_store_env env;
    char trace[128];
    unsigned sharing, probe, extended, gat_busy, vxd_busy;
    unsigned vxd_held, gat_held, probe_held, mutex_held, new_open;
    rdch_u32 last_token, token;
    unsigned rotation_denials, rotation_attempts, elapsed;
    rdch_u32 tick, tick_reads, polls_per_tick, polls_this_tick;
    unsigned stopped_clock;
    enum rdch_store_io_result mutex, ini_size_error;
    rdch_u32 journal_mutations, streamed_reads;
    const char *batch_replacement;
    unsigned batch_replacement_len;
};

void rdch_storefile_init(struct rdch_storefile *);
const char *rdch_storefile_name(enum rdch_recover_name);
extern const struct rdch_store_ops rdch_storefile_ops;

#endif
