/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the engines fill for the Setup window, apart from the window. */
#include <windows.h>
#include "setupui.h"

struct setup_view setup_view;

/* NT 3.1 has no lstrcpynA. */
void setup_ui_copy(char *to, const char *from, unsigned size)
{
    unsigned i;
    for (i = 0; i + 1 < size && from[i]; ++i)
        to[i] = from[i];
    to[i] = 0;
}

struct wiz_item *setup_view_item(struct wiz_item *list, unsigned *count, BYTE *omitted, int what, int thing, int kind)
{
    struct wiz_item *i;
    unsigned n;
    if (*count == WIZ_ITEMS) {
        if (omitted)
            *omitted = 1;
        return NULL;
    }
    i = &list[(*count)++];
    for (n = 0; n < sizeof(*i); ++n)
        ((BYTE *)i)[n] = 0;
    i->what = (BYTE)what;
    i->thing = (BYTE)thing;
    i->kind = (BYTE)kind;
    return i;
}

int setup_view_kind(enum setup_device_kind kind)
{
    static const BYTE kinds[DEVICE_KINDS] = {
        WK_PS2, WK_SMBUS, WK_I2C, WK_GAMEPAD, WK_TOUCHPAD, WK_SCREEN
    };
    return kinds[kind];
}

/* The component of each kind of row, on Windows NT 3.1 to 4.0. */
const unsigned setup_kind_component[DEVICE_KINDS] = {
    CMP_PS2, CMP_SMB, CMP_HIDI, CMP_PAD, CMP_TOUCHPAD, CMP_HOSTED
};

int setup_view_component(unsigned component)
{
    unsigned i;
    if (component == CMP_SERIAL)
        return WK_SERIAL;
    for (i = 0; i < DEVICE_KINDS; ++i)
        if (setup_kind_component[i] == component)
            return setup_view_kind((enum setup_device_kind)i);
    return -1;
}
