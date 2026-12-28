/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>

/* A boot report can generate at most 38 events. Drive the internal batch
   adapter directly to exercise a group crossing its 48-event boundary. */
#include "../hidkeyboard.c"

int main(void)
{
    static const USB_KEY_EVENT group[] = {
        {0x1D, UKEY_E1}, {0x45, UKEY_MAKE},
        {0x1D, UKEY_E1 | UKEY_BREAK}, {0x45, UKEY_BREAK}
    };
    USB_KEY_EVENT events[49];
    KBD_BATCH batch;
    unsigned i;

    for (i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
        events[i].MakeCode = 0xCC;
        events[i].Flags = 0xCC;
    }
    batch.Events = events;
    batch.Count = 46;
    if (!BatchKeys(&batch, group, 4) || !BatchKeys(&batch, group, 4) ||
        batch.Count != 48 ||
        events[46].MakeCode != 0x1D || events[46].Flags != UKEY_E1 ||
        events[47].MakeCode != 0x45 || events[47].Flags != UKEY_MAKE ||
        events[48].MakeCode != 0xCC || events[48].Flags != 0xCC) {
        fputs("keyboard batch boundary failed\n", stderr);
        return 1;
    }
    return 0;
}
