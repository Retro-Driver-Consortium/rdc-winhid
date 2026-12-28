/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef STOREREG_FAKE_H
#define STOREREG_FAKE_H

#include "fakestore.h"
#include "storereg.h"

struct rdch_reg_fake {
    FakeStore store;
    int key, held, abandoned, inaccessible, nt, open;
    int wrong_type[2], unreadable[2];
    const char *name;
    struct rdch_reg_path path;
    unsigned calls, cut_call, flush_call, error_after;
    FakeFault cut_fault;
    char previous, last;
};

extern const struct rdch_reg_ops rdch_reg_fake_ops;

#endif
