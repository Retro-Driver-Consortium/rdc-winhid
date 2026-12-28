/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * telan.h - the ELAN I2C touch screen protocol (record 0031, section 7): the command bytes,
 * the reply checks and parsers, the start and power programs and the report decoder, ported
 * from Linux v6.12 drivers/input/touchscreen/elants_i2c.c. Bytes in, frames out: no bus I/O,
 * no allocation, no C library, no floating point, no 64-bit arithmetic.
 *
 * From elants_i2c.c:
 *
 * Elan Microelectronics touch panels with I2C interface
 *
 * Copyright (C) 2014 Elan Microelectronics Corporation.
 * Scott Liu <scott.liu@emc.com.tw>
 *
 * This code is partly based on hid-multitouch.c:
 *
 *  Copyright (c) 2010-2012 Stephane Chatty <chatty@enac.fr>
 *  Copyright (c) 2010-2012 Benjamin Tissoires <benjamin.tissoires@gmail.com>
 *  Copyright (c) 2010-2012 Ecole Nationale de l'Aviation Civile, France
 *
 * This code is partly based on i2c-hid.c:
 *
 * Copyright (c) 2012 Benjamin Tissoires <benjamin.tissoires@gmail.com>
 * Copyright (c) 2012 Ecole Nationale de l'Aviation Civile, France
 * Copyright (c) 2012 Red Hat, Inc
 */
#ifndef TELAN_H
#define TELAN_H

#include "../core/twcore.h"
#include "../../i2chid/quirks/i2cseq.h"

/* enum elants_chip_id */
#define TE_EKTH3500         0       /* ACPI ELAN0001, elan,ekth3500 */
#define TE_EKTF3624         1       /* elan,ektf3624 (no ACPI id, record 0031 Q5) */

#define TE_MAX_CONTACTS     10      /* MAX_CONTACT_NUM */
#define TE_HEADER_SIZE      4       /* HEADER_SIZE */
#define TE_PACKET_SIZE      55      /* PACKET_SIZE */
#define TE_PACKET_SIZE_OLD  40      /* PACKET_SIZE_OLD (EKTF3624) */
#define TE_READ_SIZE        169     /* MAX_PACKET_SIZE: the read of one interrupt */
#define TE_START_TRIES      3       /* MAX_RETRIES of elants_i2c_initialize */
#define TE_PM_TRIES         3       /* MAX_RETRIES of the sleep and resume commands */

/* the packets of the start (elants_i2c_initialize) and of the report stream (elants_i2c_irq) */
extern const tw_u8 te_hello[4];             /* 55 55 55 55 */
extern const tw_u8 te_recovery[4];          /* 55 55 80 80 */
extern const tw_u8 te_wait[4];              /* 64 64 64 64 */

/* commands */
extern const tw_u8 te_cmd_sw_reset[4];      /* elants_i2c_sw_reset */
extern const tw_u8 te_cmd_fastboot[4];      /* elants_i2c_fastboot */
extern const tw_u8 te_cmd_sleep[4];         /* elants_i2c_suspend: E_POWER_STATE_SLEEP */
extern const tw_u8 te_cmd_resume[4];        /* elants_i2c_resume: E_POWER_STATE_RESUME */

/* the queries, in the order elants_i2c_initialize sends them */
#define TE_Q_HW_VERSION     0       /* E_ELAN_INFO_FW_ID */
#define TE_Q_BC_VERSION     1       /* E_ELAN_INFO_BC_VER */
#define TE_Q_FW_VERSION     2       /* E_ELAN_INFO_FW_VER */
#define TE_Q_TEST_VERSION   3       /* E_ELAN_INFO_TEST_VER */
#define TE_Q_RESOLUTION     4       /* EKTH3500: CMD_HEADER_6B_READ, 17-byte reply */
#define TE_Q_OSR            5       /* EKTH3500: E_INFO_OSR */
#define TE_Q_PHY_SCAN       6       /* EKTH3500: E_INFO_PHY_SCAN */
#define TE_Q_PHY_DRIVE      7       /* EKTH3500: E_INFO_PHY_DRIVER */
#define TE_Q_X_SIZE         8       /* EKTF3624: E_ELAN_INFO_X_RES */
#define TE_Q_Y_SIZE         9       /* EKTF3624: E_ELAN_INFO_Y_RES */
#define TE_NQUERIES         10

struct te_query {
    const char *name;               /* the cmd_name of elants_i2c_execute_command */
    const tw_u8 *cmd;
    tw_u8  cmd_len;
    tw_u8  resp_len;
    tw_u8  tries;                   /* write-read attempts while the reply header is wrong or the
                                       transfer fails (the retries argument) */
    tw_u8  repeat;                  /* whole queries while the value is invalid (retry_cnt) */
};

const struct te_query *te_query_of(int q);

/* elants_i2c_execute_command: 1 when the reply's first byte is the one the command expects
   (53h: 52h, 5Bh: 9Bh, 96h: 95h), 0 when it is not, -1 for a command with no reply */
int te_resp_ok(const tw_u8 *cmd, tw_u32 cmd_len, const tw_u8 *resp, tw_u32 len);
/* A query's reply as the core read it with one combined write and read (a repeated START):
   1 when it has exactly resp_len bytes and the expected header. Only such a reply may be given
   to te_version and the te_info parsers. */
int te_query_reply_ok(const struct te_query *q, const tw_u8 *resp, tw_u32 len);
/* elants_i2c_parse_version: the first four bytes big-endian, shifted right 4 */
tw_u16 te_version(const tw_u8 *resp);
int te_hw_version_ok(tw_u16 v);             /* not FFFFh */
int te_fw_version_ok(tw_u16 v);             /* neither 0000h nor FFFFh */

#define TE_HELLO_OK         0
#define TE_HELLO_RECOVERY   1
#define TE_HELLO_INVALID    2
int te_hello_kind(const tw_u8 *buf, tw_u32 len);

struct te_info {
    tw_u16 hw_version, fw_version;
    tw_u8  bc_version, iap_version, test_version, solution_version;
    tw_u16 x_max, y_max;            /* 0 unknown */
    tw_u16 phy_x, phy_y;            /* the panel size (mm) */
    tw_u16 x_res, y_res;            /* units per mm, 0 unknown */
    tw_u8  major_res;
    tw_u8  valid;                   /* the range was set */
};

void te_info_init(struct te_info *i);
/* the version replies (4 bytes each) */
void te_info_bc(struct te_info *i, const tw_u8 *resp);
void te_info_test(struct te_info *i, const tw_u8 *resp);
/* elants_i2c_query_ts_info_ekth: the resolution (17 bytes), OSR, scan and drive replies (4
   bytes each); 1 when the range was set */
int te_info_ekth(struct te_info *i, const tw_u8 *res, const tw_u8 *osr, const tw_u8 *scan,
                 const tw_u8 *drive);
/* elants_i2c_query_ts_info_ektf: the X and Y size replies (4 bytes each) */
int te_info_ektf(struct te_info *i, const tw_u8 *xs, const tw_u8 *ys);

/* the programs (record 0031, section 7): the start try of elants_i2c_initialize (its hello read
   is the last step), elants_i2c_power_on and _off, and the sleep and resume commands of a panel
   without a reset line (each sent up to TE_PM_TRIES times) */
extern const struct i2cs_step te_start_try[];
extern const struct i2cs_step te_power_on[];
extern const struct i2cs_step te_power_off[];
extern const struct i2cs_step te_suspend[];
extern const struct i2cs_step te_resume_no_reset[];

/* caller-owned decoder state; no allocation */
struct te_state {
    tw_u8  chip;                    /* TE_EKTH3500, TE_EKTF3624 */
    tw_u8  wait_queue;              /* ELAN_WAIT_QUEUE_HEADER */
    tw_u16 x_max, y_max;            /* the panel range the contacts are scaled from */
    tw_u16 rawx[TE_MAX_CONTACTS], rawy[TE_MAX_CONTACTS];
    tw_u8  pressure[TE_MAX_CONTACTS], width[TE_MAX_CONTACTS];
    tw_u8  palm;                    /* the last packet's tool type was a palm */
    tw_u32 packets;                 /* packets that gave a frame */
    tw_u32 bad_checksum, bad_type, bad_count, bad_length, bad_wait, unknown, skipped, truncated;
    tw_u32 lost;                    /* frames that did not fit in the caller's array */
};

/* The decoder for a chip and its range (te_info's x_max and y_max; 0 is unknown and the decoder
   uses 0 to FFFh). */
void te_reset(struct te_state *s, int chip, tw_u16 x_max, tw_u16 y_max);
/* After a suspend and resume: back to ELAN_STATE_NORMAL. */
void te_resume(struct te_state *s);
/* One interrupt read of len bytes: the frames it gives, 0 to max, into out[] (one per 10-finger
   packet). Each frame has app Touch Screen, one contact per finger with the slot number as its
   id, TW_CF_TIP | TW_CF_RANGE, TW_CF_NOCONF for a palm, X and Y scaled to 0 - 65535. */
int te_input(struct te_state *s, const tw_u8 *buf, tw_u32 len, struct tw_frame *out, int max);

#endif
