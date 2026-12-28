/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The touch pad page of the settings program. */
#ifndef CF_PADPAGE_H
#define CF_PADPAGE_H
#include "padset.h"

#define PADPAGE_DEVICES PADSET_PLACES

struct padpage_setup {
    const struct padset_registry *registry;
    struct padset_system system;
    struct padset_device device[PADPAGE_DEVICES];
    unsigned count;
    /* The device the page shows when it opens. */
    unsigned first;
    /* Nonzero: the focus starts on the first pointing stick setting. */
    int stick;
};

/* The pads and sticks our drivers serve here. */
void padpage_find(struct padpage_setup *);
/* The touch pad /touchpad opens the page at, an SMBus one before others
 * (Setup's Start menu entry is for those); -1 without one. */
int padpage_touchpad(const struct padpage_setup *);
/* For /trackpoint: the first pointing stick with settings to set. */
int padpage_stick(const struct padpage_setup *);
/* The page, one at a time; NULL when it could not be made. */
HWND padpage_open(HINSTANCE, HWND owner, const struct padpage_setup *);
/* NULL while the page is closed. */
extern HWND padpage_window;
#endif
