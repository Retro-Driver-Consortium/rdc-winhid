/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Host test of pad95.c (record 0037, section 5).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pad95.h"
#include "hidpadv.h"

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

/* The stand-in's table of so many HID pads; serial, buttons and entry alike. */
static void Stand(XU8 out[XP_HID_HEAD + 4 * XP_HID_ENTRY], XU32 first, XU32 second)
{
    XU32 *w = (XU32 *)out;
    XU32 buttons[2];
    int i;

    buttons[0] = first;
    buttons[1] = second;
    memset(out, 0, XP_HID_HEAD + 4 * XP_HID_ENTRY);
    w[0] = XP_HID_HEAD + 4 * XP_HID_ENTRY;
    w[1] = XP_HID_VERSION;
    w[2] = XP_HID_HEAD;
    w[3] = XP_HID_ENTRY;
    for (i = 0; i < 2; i++) {
        XP_HID_PAD *h = (XP_HID_PAD *)(out + XP_HID_HEAD + i * XP_HID_ENTRY);

        if (!buttons[i])
            continue;
        h->Present = 1;
        h->Serial = buttons[i];
        h->Vid = 0x046D;
        h->Pid = (XU32)i;
        h->Joy.NumButtons = 8;
        h->Joy.X = 0xFFFF;
        h->Joy.Pov = XP_JOY_CENTRED;
        h->Joy.Buttons = buttons[i];
    }
}

static void Hid(void)
{
    static XU8 wire[XP_HID_HEAD + 4 * XP_HID_ENTRY];
    XP_BRIDGE br = Table();
    PAD95_POLL pd;
    PAD95_CAPS caps;
    XU8 *exact;
    XU32 i;
    int n;

    Pad95Reset();
    for (i = 0; i < 4; i++)
        CHECK(Pad95JoyId(i, 1));

    /* A HID pad alone is joystick 1; a pad of the driver's beside it takes
     * the next number. */
    Stand(wire, 0x100, 0);
    Pad95HidTable(wire, sizeof(wire));
    CHECK(Poll(PAD95_POLL6, 0, &pd) && pd.Buttons == 0x100 && pd.Axis[0] == 655);
    CHECK(Pad95Caps(0, &caps) && caps.MaxButtons == 8);
    br.Pad[1].Present = 0;
    Pad95Table(&br);
    CHECK(Poll(PAD95_POLL6, 0, &pd) && pd.Buttons == 0x100);
    CHECK(Poll(PAD95_POLL6, 1, &pd) && pd.Buttons == 1);
    /* Its unplug leaves the other where it is. */
    Stand(wire, 0, 0);
    Pad95HidTable(wire, sizeof(wire));
    CHECK(!Poll(PAD95_POLL6, 0, &pd));
    CHECK(Poll(PAD95_POLL6, 1, &pd) && pd.Buttons == 1);
    Stand(wire, 0x200, 0x400);
    Pad95HidTable(wire, sizeof(wire));
    CHECK(Poll(PAD95_POLL6, 0, &pd) && pd.Buttons == 0x200);
    CHECK(Poll(PAD95_POLL6, 2, &pd) && pd.Buttons == 0x400);
    /* A pad plugged anew is another pad: it takes the lowest free number. */
    br.Pad[0].Present = br.Pad[1].Present = 0;
    Pad95Table(&br);
    Stand(wire, 0x200, 0x800);
    Pad95HidTable(wire, sizeof(wire));
    CHECK(Poll(PAD95_POLL6, 1, &pd) && pd.Buttons == 0x800);
    CHECK(!Poll(PAD95_POLL6, 2, &pd));

    /* A table that is not taken leaves the stand-in's pads unknown: none is
     * shown, and the next good one shows them where they were. The bytes said
     * are all the reader has. */
    Stand(wire, 0x200, 0x800);
    Pad95HidTable(wire, sizeof(wire) - 1);
    CHECK(!Poll(PAD95_POLL6, 0, &pd) && !Poll(PAD95_POLL6, 1, &pd));
    br.Pad[0].Present = 1;
    Pad95Table(&br);                            /* the driver's table meanwhile */
    CHECK(!Poll(PAD95_POLL6, 0, &pd) && !Poll(PAD95_POLL6, 1, &pd));
    br.Pad[0].Present = 0;
    Pad95Table(&br);
    Pad95HidTable(wire, sizeof(wire));
    CHECK(Poll(PAD95_POLL6, 0, &pd) && pd.Buttons == 0x200);
    for (n = 0; n < HIDPADV_COUNT; n++) {
        const HIDPADV *v = &hidpadv[n];

        if (v->Expect)
            continue;
        exact = (XU8 *)malloc(v->Len ? v->Len : 1);
        memcpy(exact, v->Bytes, v->Len);
        Stand(wire, 0x200, 0x800);
        Pad95HidTable(wire, sizeof(wire));
        Pad95HidTable(exact, v->Len);
        free(exact);
        if (Poll(PAD95_POLL6, 0, &pd))
            printf("vector: %s\n", v->Name);
        CHECK(!Poll(PAD95_POLL6, 0, &pd));
    }
    Pad95Reset();
    CHECK(!Poll(PAD95_POLL6, 0, &pd));
    for (i = 0; i < 4; i++)
        Pad95JoyId(i, 1);
    Pad95HidTable(wire, 0);                     /* nothing from before comes back */
    CHECK(!Poll(PAD95_POLL6, 0, &pd));
    /* Every table that is taken is shown: the four pads of one vector. */
    for (n = 0; n < HIDPADV_COUNT; n++) {
        const HIDPADV *v = &hidpadv[n];

        if (!v->Expect || strcmp(v->Name, "four pads"))
            continue;
        for (i = 0; i < 4; i++)
            Pad95JoyId(i, 1);
        Pad95HidTable(v->Bytes, v->Len);
        for (i = 0; i < 4; i++)
            CHECK(Poll(PAD95_POLL6, i, &pd) && pd.Buttons == v->Expect[i * 16 + 13]);
    }
}

/* Three joysticks of the four, the rest the user's: a fourth pad waits and
 * takes the number that frees. */
static void Three(void)
{
    static XU8 wire[XP_HID_HEAD + 4 * XP_HID_ENTRY];
    PAD95_POLL pd;
    XU32 i;
    int n;

    for (n = 0; n < HIDPADV_COUNT; n++)
        if (hidpadv[n].Expect && !strcmp(hidpadv[n].Name, "four pads"))
            break;
    CHECK(n < HIDPADV_COUNT);
    memcpy(wire, hidpadv[n].Bytes, sizeof(wire));
    Pad95Reset();
    for (i = 0; i < 3; i++)
        Pad95JoyId(i, 1);
    Pad95HidTable(wire, sizeof(wire));
    for (i = 0; i < 3; i++)
        CHECK(Poll(PAD95_POLL6, i, &pd) && pd.Buttons == hidpadv[n].Expect[i * 16 + 13]);
    memset(wire + XP_HID_HEAD, 0, XP_HID_ENTRY);
    Pad95HidTable(wire, sizeof(wire));
    CHECK(Poll(PAD95_POLL6, 0, &pd) && pd.Buttons == hidpadv[n].Expect[3 * 16 + 13]);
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

    Hid();
    Three();
    printf("pad95t: %d checks, %d failed\n", run, bad);
    return bad != 0;
}
