/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tvstart.h - the start programs of the vendor packet USB touch panels (record 0030,
 * sections 4.4 and 8.3): the requests each family's init function of Linux v6.12
 * drivers/input/touchscreen/usbtouchscreen.c sends, as tb_step data for tb_run. Nothing
 * here calls USB.
 *
 * From usbtouchscreen.c:
 *
 * Copyright (C) 2004-2007 by Daniel Ritz <daniel.ritz@gmx.ch>
 * Copyright (C) by Todd E. Johnson (mtouchusb.c)
 *
 * Driver is based on touchkitusb.c
 * - ITM parts are from itmtouch.c
 * - 3M parts are from mtouchusb.c
 * - PanJit parts are from an unmerged driver by Lanslott Gish
 * - DMC TSC 10/25 are from Holger Schurig, with ideas from an unmerged
 *   driver from Marius Vollmer
 */
#ifndef TVSTART_H
#define TVSTART_H

#include "tvendor.h"
#include "../bind/tbind.h"

/* tb_step.keep tags of the vendor programs (tb_hid_program's TB_KEEP_CCM is 1) */
#define TV_KEEP_MTOUCH_FW   0x10    /* the 3M controller id: bytes 3 and 4 are the firmware
                                       major and minor (mtouch_get_fw_revision) */
#define TV_KEEP_NEXIO_INFO  0x11    /* a NEXIO reply: byte 0 83h the firmware version, 84h the
                                       device name, the text from byte 2 (the first of each) */

/* the transfer buffer tb_run needs for these programs (NEXIO_BUFSIZE) */
#define TV_START_BUFSIZE    1024

struct tv_program {
    const char *name;               /* the profile's start name: the decoder's name */
    tw_u8  family;                  /* TV_* */
    tw_u8  transport;               /* TB_TRANSPORT_VENDOR, or TB_TRANSPORT_VENDOR_BULK (NEXIO:
                                       the first bulk IN and OUT, as nexio_init finds them) */
    tw_u8  nsteps;
    const struct tb_step *steps;    /* NULL when nsteps is 0 */
};

/* the start program of a family (an empty one when it has no start requests), NULL unknown */
const struct tv_program *tv_start_of(int family);
const struct tv_program *tv_start_find(const char *name);

#endif
