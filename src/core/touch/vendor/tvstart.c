/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * tvstart.c - the start programs of the vendor packet USB touch panels (record 0030,
 * section 8.3), as tb_step data.
 *
 * Ported from Linux v6.12 drivers/input/touchscreen/usbtouchscreen.c: egalax_init,
 * mtouch_init with mtouch_get_fw_revision, e2i_init, dmc_tsc10_init and nexio_init (its
 * bulk sequence; the per-packet acknowledgement is tv_nexio_ack in tvendor.c). Each
 * usb_control_msg or usb_bulk_msg becomes a step with the same request, value, index,
 * length and data, each reply test a CHECK step or a flag, each msleep a WAIT, and each
 * retry loop of n tries the step's retries n - 1. The families with no init function have
 * an empty program.
 *
 * Replay marks (record 0030, section 8.3): the eGalax, 3M and DMC requests are addressed to
 * the device and are whole, with their waits and checks; the e2i endpoint request and the
 * NEXIO bulk sequence are always, except its two empty reads: a started panel answers a read
 * only when it has something to say, so a recovery begins with the command.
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
#include "tvstart.h"

/* USB_DIR_*, USB_TYPE_*, USB_RECIP_* */
#define RT_OUT_VENDOR_DEVICE    0x40
#define RT_IN_VENDOR_DEVICE     0xC0
#define RT_OUT_STD_ENDPOINT     0x02

#define CTRL_TIMEOUT    0               /* USB_CTRL_SET_TIMEOUT: the host's default */
#define NEXIO_TIMEOUT   5000
#define NEXIO_BUFSIZE   TV_START_BUFSIZE

#define REQ     TB_SF_REQUIRED
#define WHOLE   TB_REPLAY_WHOLE
#define ALWAYS  TB_REPLAY_ALWAYS

/* tb_step: kind, bmRequestType, bRequest, flags, wValue, wIndex, length, ndata, data, mask,
   check_offset, len_offset, retries, delay_ms, timeout_ms, replay, keep */

/* ---- egalax_init: the "check active" diagnostic packet kicks the device into the right
   protocol; its answer comes on the interrupt pipe and the decoder skips it. Three tries,
   again only after a stall. ---- */
static const tw_u8 egalax_check_active[3] = { 0x0A, 1, 'A' };  /* EGALAX_PKT_TYPE_DIAG, length, command */

static const struct tb_step egalax_steps[] = {
    { TB_STEP_VENDOR_OUT, RT_OUT_VENDOR_DEVICE, 0, REQ | TB_SF_RETRY_STALL, 0, 0, 3, 3,
      egalax_check_active, NULL, 0, 0, 2, 0, CTRL_TIMEOUT, WHOLE, 0 }
};

/* ---- mtouch_init with mtouch_get_fw_revision ---- */
#define MTOUCHUSB_ASYNC_REPORT          1
#define MTOUCHUSB_RESET                 7
#define MTOUCHUSB_REQ_CTRLLR_ID         10
#define MTOUCHUSB_REQ_CTRLLR_ID_LEN     16

static const struct tb_step mtouch_steps[] = {
    /* the controller id: exactly 16 bytes, kept for the firmware revision */
    { TB_STEP_VENDOR_IN, RT_IN_VENDOR_DEVICE, MTOUCHUSB_REQ_CTRLLR_ID, REQ | TB_SF_EXACT,
      0, 0, MTOUCHUSB_REQ_CTRLLR_ID_LEN, 0, NULL, NULL, 0, 0, 0, 0, CTRL_TIMEOUT, WHOLE,
      TV_KEEP_MTOUCH_FW },
    { TB_STEP_VENDOR_OUT, RT_OUT_VENDOR_DEVICE, MTOUCHUSB_RESET, REQ,
      1, 0, 0, 0, NULL, NULL, 0, 0, 0, 0, CTRL_TIMEOUT, WHOLE, 0 },
    { TB_STEP_WAIT, 0, 0, 0, 0, 0, 0, 0, NULL, NULL, 0, 0, 0, 150, 0, WHOLE, 0 },
    /* asynchronous reports on: three tries, again only after a stall; three stalls still
       succeed (the loop ends with ret -EPIPE and mtouch_init returns 0), another error fails */
    { TB_STEP_VENDOR_OUT, RT_OUT_VENDOR_DEVICE, MTOUCHUSB_ASYNC_REPORT, REQ | TB_SF_RETRY_STALL | TB_SF_STALL_OK,
      1, 1, 0, 0, NULL, NULL, 0, 0, 2, 0, CTRL_TIMEOUT, WHOLE, 0 }
};

/* ---- e2i_init: E2I_RESET, as usbtouchscreen.c sends it (request 01h, type 02h, index
   0081h: a standard CLEAR_FEATURE of endpoint 81h); its result is the init result ---- */
static const struct tb_step e2i_steps[] = {
    { TB_STEP_STANDARD_OUT, RT_OUT_STD_ENDPOINT, 0x01, REQ,
      0x0000, 0x0081, 0, 0, NULL, NULL, 0, 0, 0, 0, CTRL_TIMEOUT, ALWAYS, 0 }
};

/* ---- dmc_tsc10_init ---- */
#define TSC10_RATE_150      0x45
#define TSC10_CMD_RESET     0x55
#define TSC10_CMD_RATE      0x05
#define TSC10_CMD_DATA1     0x01

static const tw_u8 dmc_prefill[2] = { 0xFF, 0xFF };     /* buf[0] = buf[1] = 0xFF */
static const tw_u8 dmc_ack[1] = { 0x06 };
static const tw_u8 dmc_rate_alt[2] = { 0x15, 0x01 };

static const struct tb_step dmc_steps[] = {
    /* reset: byte 0 of the reply must be 06h */
    { TB_STEP_VENDOR_IN, RT_IN_VENDOR_DEVICE, TSC10_CMD_RESET, REQ,
      0, 0, 2, 2, dmc_prefill, NULL, 0, 0, 0, 0, CTRL_TIMEOUT, WHOLE, 0 },
    { TB_STEP_CHECK, 0, 0, REQ, 0, 0, 0, 1, dmc_ack, NULL, 0, 0, 0, 0, 0, WHOLE, 0 },
    /* the TSC-25 data sheet asks for a delay after the reset */
    { TB_STEP_WAIT, 0, 0, 0, 0, 0, 0, 0, NULL, NULL, 0, 0, 0, 150, 0, WHOLE, 0 },
    /* the coordinate output rate: byte 0 06h, or bytes 15h 01h */
    { TB_STEP_VENDOR_IN, RT_IN_VENDOR_DEVICE, TSC10_CMD_RATE, REQ,
      TSC10_RATE_150, 0, 2, 2, dmc_prefill, NULL, 0, 0, 0, 0, CTRL_TIMEOUT, WHOLE, 0 },
    { TB_STEP_CHECK, 0, 0, REQ | TB_SF_ALT, 0, 0, 0, 1, dmc_ack, NULL, 0, 0, 0, 0, 0, WHOLE, 0 },
    { TB_STEP_CHECK, 0, 0, REQ, 0, 0, 0, 2, dmc_rate_alt, NULL, 0, 0, 0, 0, 0, WHOLE, 0 },
    /* start sending data */
    { TB_STEP_VENDOR_OUT, RT_OUT_VENDOR_DEVICE, TSC10_CMD_DATA1, REQ,
      0, 0, 0, 0, NULL, NULL, 0, 0, 0, 0, CTRL_TIMEOUT, WHOLE, 0 }
};

/* ---- nexio_init: two empty reads, the init command, three replies read (firmware version,
   device name; a failed reply, or one whose byte 1 is not its length, is passed over) ---- */
static const tw_u8 nexio_init_pkt[4] = { 0x82, 0x04, 0x0a, 0x0f };

static const struct tb_step nexio_steps[] = {
    { TB_STEP_BULK_IN, 0, 0, REQ, 0, 0, NEXIO_BUFSIZE, 0, NULL, NULL, 0, 0, 0, 0, NEXIO_TIMEOUT, TB_REPLAY_START, 0 },
    { TB_STEP_BULK_IN, 0, 0, REQ, 0, 0, NEXIO_BUFSIZE, 0, NULL, NULL, 0, 0, 0, 0, NEXIO_TIMEOUT, TB_REPLAY_START, 0 },
    { TB_STEP_BULK_OUT, 0, 0, REQ, 0, 0, 4, 4, nexio_init_pkt, NULL, 0, 0, 0, 0, NEXIO_TIMEOUT, ALWAYS, 0 },
    { TB_STEP_BULK_IN, 0, 0, TB_SF_SELFLEN, 0, 0, NEXIO_BUFSIZE, 0, NULL, NULL, 0, 1, 0, 0, NEXIO_TIMEOUT,
      ALWAYS, TV_KEEP_NEXIO_INFO },
    { TB_STEP_BULK_IN, 0, 0, TB_SF_SELFLEN, 0, 0, NEXIO_BUFSIZE, 0, NULL, NULL, 0, 1, 0, 0, NEXIO_TIMEOUT,
      ALWAYS, TV_KEEP_NEXIO_INFO },
    { TB_STEP_BULK_IN, 0, 0, TB_SF_SELFLEN, 0, 0, NEXIO_BUFSIZE, 0, NULL, NULL, 0, 1, 0, 0, NEXIO_TIMEOUT,
      ALWAYS, TV_KEEP_NEXIO_INFO }
};

#define N(a) ((tw_u8)(sizeof(a) / sizeof((a)[0])))
#define VEN TB_TRANSPORT_VENDOR

static const struct tv_program programs[TV_NFAMILIES] = {
    { "egalax",         TV_EGALAX,        VEN, N(egalax_steps), egalax_steps },
    { "etouch",         TV_ETOUCH,        VEN, 0, NULL },
    { "panjit",         TV_PANJIT,        VEN, 0, NULL },
    { "mtouch",         TV_MTOUCH,        VEN, N(mtouch_steps), mtouch_steps },
    { "itm",            TV_ITM,           VEN, 0, NULL },
    { "eturbo",         TV_ETURBO,        VEN, 0, NULL },
    { "gunze",          TV_GUNZE,         VEN, 0, NULL },
    { "dmc",            TV_DMC,           VEN, N(dmc_steps), dmc_steps },
    { "irtouch",        TV_IRTOUCH,       VEN, 0, NULL },
    { "irtouch-hires",  TV_IRTOUCH_HIRES, VEN, 0, NULL },
    { "idealtek",       TV_IDEALTEK,      VEN, 0, NULL },
    { "gtouch",         TV_GTOUCH,        VEN, 0, NULL },
    { "gotop",          TV_GOTOP,         VEN, 0, NULL },
    { "jastec",         TV_JASTEC,        VEN, 0, NULL },
    { "e2i",            TV_E2I,           VEN, N(e2i_steps), e2i_steps },
    { "zytronic",       TV_ZYTRONIC,      VEN, 0, NULL },
    { "tc45",           TV_TC45,          VEN, 0, NULL },
    { "nexio",          TV_NEXIO,         TB_TRANSPORT_VENDOR_BULK, N(nexio_steps), nexio_steps },
    { "elo",            TV_ELO,           VEN, 0, NULL }
};

const struct tv_program *tv_start_of(int family)
{
    return family >= 0 && family < TV_NFAMILIES ? &programs[family] : NULL;
}

const struct tv_program *tv_start_find(const char *name)
{
    const struct tv_family *f = tv_find(name);
    return f ? tv_start_of(f->id) : NULL;
}
