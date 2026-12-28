/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_RESTARTLOGIC_H
#define RDC_RESTARTLOGIC_H
#include "setupcore.h"

static int same_image(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    unsigned i;
    if (a->presence != b->presence || a->type != b->type ||
        a->length != b->length || a->length > SETUP_DATA)
        return 0;
    for (i = 0; i < a->length; ++i)
        if (a->bytes[i] != b->bytes[i])
            return 0;
    return 1;
}

static const char *basename_of(const char *name)
{
    const char *base = name;
    for (; *name; ++name)
        if (*name == '\\' || *name == '/')
            base = name + 1;
    return base;
}
#endif
