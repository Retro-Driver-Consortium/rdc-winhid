/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Host test of pad95.c (record 0037, section 5).
 */
#include <stdio.h>
#include <string.h>
#include "pad95.h"

static int bad, run;

#define CHECK(c) do { run++; if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static XP_BRIDGE Table(void)
{
    XP_BRIDGE br;
    int i;

    memset(&br, 0, sizeof(br));
    br.Size = sizeof(br);
    br.Version = XP_BR_VERSION;
    for (i = 0; i < XP_BR_SLOTS; i++) {
        br.Pad[i].Joy.NumButtons = 10 + i;
        br.Pad[i].Joy.X = 0xFFFF;
        br.Pad[i].Joy.Y = 0x8000 + i;
        br.Pad[i].Joy.Z = 0;
        br.Pad[i].Joy.R = 0x4000;
        br.Pad[i].Joy.U = 0x2000;
        br.Pad[i].Joy.V = 0xC000;
        br.Pad[i].Joy.Pov = 27000;
        br.Pad[i].Joy.Buttons = 1UL << i;
    }
    br.Pad[0].Present = br.Pad[1].Present = 1;
    return br;
}

static int Poll(int type, XU32 id, PAD95_POLL *pd)
{
    memset(pd, 0xAB, sizeof(*pd));
    pd->Id = id;
    return Pad95Poll(type, pd);
}

int main(void)
{
    XP_BRIDGE br = Table(), wrong;
    PAD95_POLL pd;
    PAD95_CAPS caps;
    int type;

    Pad95Reset();
    CHECK(Pad95JoyId(0, 1));
    CHECK(!Poll(PAD95_POLL6, 0, &pd));          /* no table yet */
    Pad95Table(&br);
    for (type = 1; type <= PAD95_POLL6; type++) {
        CHECK(Poll(type, 0, &pd));
        CHECK(pd.Axis[0] == 655 && pd.Axis[1] == 328 && pd.Axis[2] == 0);
        CHECK(pd.Axis[3] == 164 && pd.Axis[4] == 82 && pd.Axis[5] == 492);
        CHECK(pd.Pov == 27000 && pd.Buttons == 1 && pd.ButtonNumber == 1);
    }
    CHECK(Poll(PAD95_BUTTONS, 0, &pd) && pd.Buttons == 1);
    memset(&pd, 0, sizeof(pd));
    pd.Other = 5;
    CHECK(Pad95Poll(PAD95_POLL1, &pd) && pd.Axis[0] == 492);
    pd.Other = 6;
    CHECK(!Pad95Poll(PAD95_POLL1, &pd));
    CHECK(!Poll(PAD95_BUTTONS + 1, 0, &pd));

    /* An id VJOYD did not give shows nothing, and no buttons. */
    CHECK(!Poll(PAD95_POLL6, 1, &pd));
    CHECK(!Poll(PAD95_BUTTONS, 1, &pd) && pd.Buttons == 0 && pd.ButtonNumber == 0);
    br.Pad[0].Joy.Buttons = 0x30;
    Pad95Table(&br);
    CHECK(Poll(PAD95_BUTTONS, 0, &pd) && pd.ButtonNumber == 5);
    br.Pad[0].Joy.Buttons = 1;
    Pad95Table(&br);
    /* Ids 1 and 3 alone: they are slots 0 and 1. */
    CHECK(Pad95JoyId(0, 0));
    CHECK(Pad95JoyId(1, 1) && Pad95JoyId(3, 1));
    CHECK(!Poll(PAD95_POLL6, 0, &pd));
    CHECK(Poll(PAD95_POLL6, 1, &pd) && pd.Buttons == 1);
    CHECK(Poll(PAD95_POLL6, 3, &pd) && pd.Buttons == 2);
    CHECK(Pad95Caps(3, &caps) && caps.MaxButtons == 11 && caps.NumAxes == 6 && caps.MaxAxes == 6);
    CHECK(Pad95Caps(2, &caps) && caps.MaxButtons == 32);
    CHECK(!Pad95JoyId(PAD95_IDS, 1) && !Pad95Caps(PAD95_IDS, &caps));
    CHECK(!Poll(PAD95_POLL6, PAD95_IDS, &pd));

    /* Five ids: the fifth has no slot. */
    Pad95Reset();
    Pad95Table(&br);
    br.Pad[0].Present = br.Pad[1].Present = br.Pad[2].Present = br.Pad[3].Present = 1;
    Pad95Table(&br);
    for (type = 0; type < 5; type++)
        CHECK(Pad95JoyId(type, 1));
    CHECK(Poll(PAD95_POLL6, 3, &pd) && pd.Buttons == 8);
    CHECK(!Poll(PAD95_POLL6, 4, &pd));

    /* A table of another layout is ignored; an unplug is seen. */
    wrong = br;
    wrong.Version++;
    wrong.Pad[0].Present = 0;
    Pad95Table(&wrong);
    wrong.Version--;
    wrong.Size--;
    Pad95Table(&wrong);
    Pad95Table(0);
    CHECK(Poll(PAD95_POLL6, 0, &pd));
    br.Pad[0].Present = 0;
    Pad95Table(&br);
    CHECK(!Poll(PAD95_POLL6, 0, &pd));
    CHECK(Poll(PAD95_POLL6, 1, &pd));
    Pad95Reset();
    CHECK(!Poll(PAD95_POLL6, 1, &pd));
    Pad95Table(&br);                            /* the ids are gone too */
    CHECK(!Poll(PAD95_POLL6, 1, &pd));

    printf("pad95t: %d checks, %d failed\n", run, bad);
    return bad != 0;
}
