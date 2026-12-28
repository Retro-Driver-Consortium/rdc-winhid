/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "screensink.h"

unsigned long screensink_open(struct screensink *s)
{
    int i;

    if (s->last == 0xFFFFFFFFUL) return 0;
    for (i = 0; i < SCREENSINK_SOURCES; i++)
        if (!s->id[i]) {
            s->buttons[i] = 0;
            s->owes[i] = 0;
            return s->id[i] = ++s->last;
        }
    return 0;
}

int screensink_find(const struct screensink *s, unsigned long source)
{
    int i;

    if (source)
        for (i = 0; i < SCREENSINK_SOURCES; i++)
            if (s->id[i] == source) return i;
    return -1;
}

unsigned long screensink_with(const struct screensink *s, int i, unsigned long buttons)
{
    unsigned long all = buttons;
    int j;

    for (j = 0; j < SCREENSINK_SOURCES; j++)
        if (j != i && s->id[j]) all |= s->buttons[j];
    return all;
}

void screensink_close(struct screensink *s, int i)
{
    s->id[i] = 0;
    s->buttons[i] = 0;
}

void screensink_reset(struct screensink *s)
{
    int i;

    for (i = 0; i < SCREENSINK_SOURCES; i++) screensink_close(s, i);
}

int screensink_busy(const struct screensink *s)
{
    int i;

    for (i = 0; i < SCREENSINK_SOURCES; i++)
        if (s->id[i]) return 1;
    return 0;
}

void screensink_delivered(struct screensink *s)
{
    int i;

    for (i = 0; i < SCREENSINK_SOURCES; i++) s->owes[i] = 0;
}
