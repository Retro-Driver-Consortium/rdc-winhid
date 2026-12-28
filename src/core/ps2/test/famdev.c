/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * famdev.c - the host side wrapper of the fampad engine; see famdev.h.
 * The engine is compiled into this unit so a fixture lists only famdev.c.
 */
#include "famdev.h"
#include "../../../../qemu-models/hw/input/fampad_core.c"

void famdev_init(FAMDEV *t, int family, unsigned opts, unsigned long fw)
{
    memset(t, 0, sizeof(*t));
    fam_init(&t->dev, family, opts, fw);
}

void famdev_write(FAMDEV *t, int byte)
{
    if (t->nsent < FAMDEV_LOG) {
        t->sent[t->nsent] = (unsigned char)byte;
    }
    t->nsent++;
    fam_write(&t->dev, byte);
}

int famdev_byte(FAMDEV *t)
{
    return fam_read(&t->dev);
}

void famdev_drop(FAMDEV *t)
{
    while (fam_read(&t->dev) >= 0) {
    }
}

static wh_u8 famdev_send(void *ctx, wh_u8 byte)
{
    FAMDEV *t = (FAMDEV *)ctx;

    famdev_write(t, byte);
    if (fam_read(&t->dev) == 0xFA) {
        return 1;
    }
    t->refused++;
    return 0;
}

static int famdev_read(void *ctx, wh_u32 ms)
{
    (void)ms;
    return fam_read(&((FAMDEV *)ctx)->dev);
}

void famdev_io(FAMDEV *t, PS2PAD_IO *io)
{
    io->Ctx = t;
    io->Send = famdev_send;
    io->Read = famdev_read;
}

int famdev_touch(FAMDEV *t, int fingers, int x, int y, int z, int buttons)
{
    int xy[2];

    xy[0] = x;
    xy[1] = y;
    fam_touch(&t->dev, fingers, xy, 1, z, buttons);
    return fam_report(&t->dev);
}

int famdev_touch2(FAMDEV *t, int x0, int y0, int x1, int y1, int z, int buttons)
{
    int xy[4];

    xy[0] = x0;
    xy[1] = y0;
    xy[2] = x1;
    xy[3] = y1;
    fam_touch(&t->dev, 2, xy, 2, z, buttons);
    return fam_report(&t->dev);
}

int famdev_sent_at(const FAMDEV *t, int byte, unsigned n)
{
    unsigned i, end = t->nsent < FAMDEV_LOG ? t->nsent : FAMDEV_LOG;

    for (i = 0; i < end; i++) {
        if (t->sent[i] == (unsigned char)byte && n-- == 0) {
            return (int)i;
        }
    }
    return -1;
}
