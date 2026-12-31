/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The answer to "read the settings again", record 0048. */
#include <stdio.h>
#include <string.h>

#include "rdchreload.h"

static int failed;

#define CHECK(expr) do { if (!(expr)) { printf("FAIL line %d: %s\n", __LINE__, #expr); failed = 1; } } while (0)

int main(void)
{
    static const rdch_u8 head[] = { 1, 0, 32, 0, 96, 0, 0, 0, 3, 0, 5, 0, 2, 0, 32, 0,
                                    0x45, 0, 0, 0, 0x40, 0, 0, 0, 0x04, 0, 0, 0, 0, 0, 0, 0 };
    static const struct { const char *name; rdch_u32 group; } groups[] = {
        { "TouchpadSpeed", RDCH_RL_G_PAD }, { "StickSpeed", RDCH_RL_G_STICK },
        { "TouchHoldTime", RDCH_RL_G_TOUCH }, { "TouchXMin", RDCH_RL_G_DIRECTION },
        { "TouchYMax", RDCH_RL_G_DIRECTION }, { "TouchInvertX", RDCH_RL_G_DIRECTION },
        { "TouchRotation", RDCH_RL_G_DIRECTION }, { "TouchSwapXY", RDCH_RL_G_DIRECTION },
        { "MouseAccel", RDCH_RL_G_MOUSE }, { "WheelMode", RDCH_RL_G_MOUSE },
        { "Ps2", RDCH_RL_G_START }, { "SerialTouch", RDCH_RL_G_START }, { "Touc", RDCH_RL_G_START }
    };
    static struct rdch_reload r;
    struct rdch_reload_head h;
    rdch_u8 out[RDCH_RL_MAX_BLOCK + 1], more[200];
    char name[RDCH_RL_NAME_SIZE];
    rdch_u32 n;
    unsigned i;

    for (i = 0; i < sizeof(groups) / sizeof(groups[0]); i++)
        CHECK(rdch_reload_group(groups[i].name) == groups[i].group);
    rdch_reload_init(&r, RDCH_RL_G_PAD);
    CHECK(rdch_reload_answer(&r, out, 31) == 0 && rdch_reload_answer(&r, out, 32) == 32);
    CHECK(rdch_reload_head(&h, out, 32) && h.flags == RDCH_RL_F_DONE && !h.waiting && !h.changed &&
          h.groups == RDCH_RL_G_PAD && !h.restart && !h.device);
    r.flags |= RDCH_RL_F_LATER;
    r.changed = 5;
    rdch_reload_wait(&r, "Ps2", 0, RDCH_RL_WAIT_RESTART);
    rdch_reload_wait(&r, "abcdefghijklmnopqrstuvwxyz0123", RDCH_RL_G_TOUCH, RDCH_RL_WAIT_DEVICE);
    memset(out, 0xa5, sizeof(out));
    CHECK(rdch_reload_answer(&r, out, 95) == 32 && !memcmp(out, head, 32) && out[32] == 0xa5);
    CHECK(!rdch_reload_head(&h, out, 32) && h.total == 96 && h.waiting == 2);
    CHECK(h.restart == RDCH_RL_G_START && h.device == RDCH_RL_G_TOUCH);
    n = rdch_reload_answer(&r, out, sizeof(out));
    CHECK(n == 96 && out[96] == 0xa5 && !memcmp(out, head, 32));
    CHECK(rdch_reload_read(name, out, n, 0) == RDCH_RL_WAIT_RESTART && !strcmp(name, "Ps2"));
    CHECK(rdch_reload_read(name, out, n, 1) == RDCH_RL_WAIT_DEVICE && !strcmp(name, "abcdefghijklmnopqrstuvwxyz0"));
    CHECK(!rdch_reload_read(name, out, n, 2) && !name[0]);
    /* a later driver: longer header and entries, another reason */
    memset(more, 0xee, sizeof(more));
    memcpy(more, out, 32);
    more[2] = 36;
    more[4] = 36 + 2 * 40;
    more[14] = 40;
    memcpy(more + 36, out + 32, 32);
    memcpy(more + 76, out + 64, 32);
    more[76 + 28] = 9;
    CHECK(rdch_reload_read(name, more, 116, 0) == 1 && rdch_reload_read(name, more, 116, 1) == RDCH_RL_WAIT_RESTART);
    CHECK(!strcmp(name, "abcdefghijklmnopqrstuvwxyz0"));
    /* malformed */
    CHECK(!rdch_reload_read(name, out, n - 1, 0));
    memcpy(more, out, n);
    more[32 + 27] = 'x';
    CHECK(!rdch_reload_read(name, more, n, 0));
    more[32 + 27] = 0;
    more[33] = 7;
    CHECK(!rdch_reload_read(name, more, n, 0) && !name[0]);
    memcpy(more, out, n);
    more[8] = 0;
    CHECK(!rdch_reload_read(name, more, n, 0));
    memcpy(more, out, n);
    more[14] = 31;
    CHECK(!rdch_reload_head(&h, more, n));
    rdch_reload_init(&r, 0);
    for (i = 0; i <= RDCH_RL_MAX_WAITING; i++) rdch_reload_wait(&r, "X", 0, 1);
    CHECK(r.waiting == RDCH_RL_MAX_WAITING && (r.flags & RDCH_RL_F_OVERFLOW));
    CHECK(rdch_reload_answer(&r, out, sizeof(out)) == RDCH_RL_MAX_BLOCK);
    if (!failed) printf("PASS reload answer\n");
    return failed;
}
