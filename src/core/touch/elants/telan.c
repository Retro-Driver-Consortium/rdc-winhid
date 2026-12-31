/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * telan.c - the ELAN I2C touch screen protocol (record 0031, section 7).
 *
 * Ported from Linux v6.12 drivers/input/touchscreen/elants_i2c.c: the command and packet bytes
 * and the reply check of elants_i2c_execute_command; elants_i2c_parse_version and the version
 * tests of elants_i2c_query_hw_version, _fw_version, _test_version and _bc_version;
 * elants_i2c_query_ts_info_ekth and _ektf; the start try of elants_i2c_initialize with
 * elants_i2c_sw_reset and elants_i2c_fastboot; elants_i2c_power_on and _off; the commands of
 * elants_i2c_suspend and _resume; and the report path of elants_i2c_irq, elants_i2c_event,
 * elants_i2c_calculate_checksum and elants_i2c_mt_event, with the input_mt calls replaced by
 * frame fields. The firmware update (IAP) and recalibration paths are not carried (record 0031,
 * section 7.2).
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
#include "telan.h"

/* Buffer mode Queue Header information */
#define QUEUE_HEADER_SINGLE     0x62
#define QUEUE_HEADER_NORMAL     0x63
#define QUEUE_HEADER_WAIT       0x64
#define QUEUE_HEADER_NORMAL2    0x66

/* Command header definition */
#define CMD_HEADER_WRITE        0x54
#define CMD_HEADER_READ         0x53
#define CMD_HEADER_6B_READ      0x5B
#define CMD_HEADER_ROM_READ     0x96
#define CMD_HEADER_RESP         0x52
#define CMD_HEADER_6B_RESP      0x9B
#define CMD_HEADER_ROM_RESP     0x95
#define CMD_HEADER_HELLO        0x55

/* FW position data */
#define FW_HDR_TYPE             0
#define FW_HDR_COUNT            1
#define FW_HDR_LENGTH           2
#define FW_POS_HEADER           0
#define FW_POS_STATE            1
#define FW_POS_XY               3
#define FW_POS_TOOL_TYPE        33
#define FW_POS_CHECKSUM         34
#define FW_POS_WIDTH            35
#define FW_POS_PRESSURE         45
#define HEADER_REPORT_10_FINGER 0x62

#define E_ELAN_INFO_FW_VER      0x00
#define E_ELAN_INFO_BC_VER      0x10
#define E_ELAN_INFO_X_RES       0x60
#define E_ELAN_INFO_Y_RES       0x63
#define E_ELAN_INFO_TEST_VER    0xE0
#define E_ELAN_INFO_FW_ID       0xF0
#define E_INFO_OSR              0xD6
#define E_INFO_PHY_SCAN         0xD7
#define E_INFO_PHY_DRIVER       0xD8
#define E_POWER_STATE_SLEEP     0x50
#define E_POWER_STATE_RESUME    0x58

#define BOOT_TIME_DELAY_MS      50
#define ELAN_POWERON_DELAY_MS   5       /* ELAN_POWERON_DELAY_USEC 5000 */
#define ELAN_RESET_DELAY_MSEC   20
#define SW_RESET_WAIT_MS        30      /* "at least 10 msec (but no more than 40)" */

const tw_u8 te_hello[4] = { 0x55, 0x55, 0x55, 0x55 };
const tw_u8 te_recovery[4] = { 0x55, 0x55, 0x80, 0x80 };
const tw_u8 te_wait[4] = { 0x64, 0x64, 0x64, 0x64 };

const tw_u8 te_cmd_sw_reset[4] = { 0x77, 0x77, 0x77, 0x77 };
const tw_u8 te_cmd_fastboot[4] = { 0x4D, 0x61, 0x69, 0x6E };
const tw_u8 te_cmd_sleep[4] = { CMD_HEADER_WRITE, E_POWER_STATE_SLEEP, 0x00, 0x01 };
const tw_u8 te_cmd_resume[4] = { CMD_HEADER_WRITE, E_POWER_STATE_RESUME, 0x00, 0x01 };

static const tw_u8 cmd_fw_id[4] = { CMD_HEADER_READ, E_ELAN_INFO_FW_ID, 0x00, 0x01 };
static const tw_u8 cmd_bc_ver[4] = { CMD_HEADER_READ, E_ELAN_INFO_BC_VER, 0x00, 0x01 };
static const tw_u8 cmd_fw_ver[4] = { CMD_HEADER_READ, E_ELAN_INFO_FW_VER, 0x00, 0x01 };
static const tw_u8 cmd_test_ver[4] = { CMD_HEADER_READ, E_ELAN_INFO_TEST_VER, 0x00, 0x01 };
static const tw_u8 cmd_resolution[6] = { CMD_HEADER_6B_READ, 0x00, 0x00, 0x00, 0x00, 0x00 };
static const tw_u8 cmd_osr[4] = { CMD_HEADER_READ, E_INFO_OSR, 0x00, 0x01 };
static const tw_u8 cmd_phy_scan[4] = { CMD_HEADER_READ, E_INFO_PHY_SCAN, 0x00, 0x01 };
static const tw_u8 cmd_phy_drive[4] = { CMD_HEADER_READ, E_INFO_PHY_DRIVER, 0x00, 0x01 };
static const tw_u8 cmd_x_size[4] = { CMD_HEADER_READ, E_ELAN_INFO_X_RES, 0x00, 0x00 };
static const tw_u8 cmd_y_size[4] = { CMD_HEADER_READ, E_ELAN_INFO_Y_RES, 0x00, 0x00 };

/* the reply buffers of the EKTH3500 info queries are all u8 resp[17] */
static const struct te_query queries[TE_NQUERIES] = {
    { "read fw id", cmd_fw_id, 4, 4, 1, 3 },
    { "read BC version", cmd_bc_ver, 4, 4, 1, 1 },
    { "read fw version", cmd_fw_ver, 4, 4, 1, 3 },
    { "read test version", cmd_test_ver, 4, 4, 3, 1 },
    { "get resolution", cmd_resolution, 6, 17, 1, 1 },
    { "get osr", cmd_osr, 4, 17, 1, 1 },
    { "get physical scan", cmd_phy_scan, 4, 17, 1, 1 },
    { "get physical drive", cmd_phy_drive, 4, 17, 1, 1 },
    { "get X size", cmd_x_size, 4, 4, 1, 1 },
    { "get Y size", cmd_y_size, 4, 4, 1, 1 }
};

const struct te_query *te_query_of(int q)
{
    return q >= 0 && q < TE_NQUERIES ? &queries[q] : NULL;
}

int te_resp_ok(const tw_u8 *cmd, tw_u32 cmd_len, const tw_u8 *resp, tw_u32 len)
{
    tw_u8 expected;

    if (cmd == NULL || cmd_len == 0) return -1;
    switch (cmd[0]) {
    case CMD_HEADER_READ: expected = CMD_HEADER_RESP; break;
    case CMD_HEADER_6B_READ: expected = CMD_HEADER_6B_RESP; break;
    case CMD_HEADER_ROM_READ: expected = CMD_HEADER_ROM_RESP; break;
    default: return -1;                 /* "invalid command" */
    }
    /* the version and info parsers read at least the 4-byte header */
    return resp != NULL && len >= TE_HEADER_SIZE && resp[FW_HDR_TYPE] == expected;
}

int te_query_reply_ok(const struct te_query *q, const tw_u8 *resp, tw_u32 len)
{
    /* elants_i2c_execute_command: both messages of the combined transfer complete (the reply
       has exactly resp_len bytes) and the header is the expected one */
    if (q == NULL || len != q->resp_len) return 0;
    return te_resp_ok(q->cmd, q->cmd_len, resp, len) == 1;
}

tw_u16 te_version(const tw_u8 *resp)
{
    tw_u32 v;
    if (resp == NULL) return 0xFFFF;
    /* get_unaligned_be32(buf) >> 4, returned as u16 */
    v = ((tw_u32)resp[0] << 24) | ((tw_u32)resp[1] << 16) | ((tw_u32)resp[2] << 8) | resp[3];
    return (tw_u16)((v >> 4) & 0xFFFFUL);
}

int te_hw_version_ok(tw_u16 v)
{
    return v != 0xFFFF;
}

int te_fw_version_ok(tw_u16 v)
{
    return v != 0x0000 && v != 0xFFFF;
}

static int same4(const tw_u8 *a, const tw_u8 *b)
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

int te_hello_kind(const tw_u8 *buf, tw_u32 len)
{
    if (buf == NULL || len < 4) return TE_HELLO_INVALID;
    if (same4(buf, te_hello)) return TE_HELLO_OK;
    if (same4(buf, te_recovery)) return TE_HELLO_RECOVERY;
    return TE_HELLO_INVALID;
}

void te_info_init(struct te_info *i)
{
    if (i == NULL) return;
    i->hw_version = i->fw_version = 0;
    i->bc_version = i->iap_version = i->test_version = i->solution_version = 0;
    i->x_max = i->y_max = 0;
    i->phy_x = i->phy_y = 0;
    i->x_res = i->y_res = 0;
    i->major_res = 0;
    i->valid = 0;
}

void te_info_bc(struct te_info *i, const tw_u8 *resp)
{
    tw_u16 v = te_version(resp);
    i->bc_version = (tw_u8)(v >> 8);
    i->iap_version = (tw_u8)(v & 0xFF);
}

void te_info_test(struct te_info *i, const tw_u8 *resp)
{
    tw_u16 v = te_version(resp);
    i->test_version = (tw_u8)(v >> 8);
    i->solution_version = (tw_u8)(v & 0xFF);
}

/* DIV_ROUND_CLOSEST for unsigned values. Departure: Linux divides by the physical size without
   testing it; a size of 0 gives a resolution of 0 here. */
static tw_u16 div_round(tw_u32 x, tw_u32 d)
{
    if (d == 0) return 0;
    return (tw_u16)((x + d / 2) / d);
}

int te_info_ekth(struct te_info *i, const tw_u8 *res, const tw_u8 *osr, const tw_u8 *scan,
                 const tw_u8 *drive)
{
    tw_u32 rows, cols, o;
    tw_u16 phy_x, phy_y;

    if (i == NULL || res == NULL || osr == NULL || scan == NULL || drive == NULL) return 0;
    /* "Get trace number" */
    rows = (tw_u32)res[2] + res[6] + res[10];
    cols = (tw_u32)res[3] + res[7] + res[11];
    i->major_res = res[16];             /* "report resolution value of ABS_MT_TOUCH_MAJOR" */
    o = osr[3];
    phy_x = (tw_u16)(((tw_u16)scan[2] << 8) | scan[3]);
    phy_y = (tw_u16)(((tw_u16)drive[2] << 8) | drive[3]);
    if (rows == 0 || cols == 0 || o == 0) return 0;     /* "invalid trace number data" */
    /* ELAN_TS_RESOLUTION: ((n) - 1) * (m) */
    i->x_max = (tw_u16)((rows - 1) * o);
    i->y_max = (tw_u16)((cols - 1) * o);
    i->x_res = div_round(i->x_max, phy_x);
    i->y_res = div_round(i->y_max, phy_y);
    i->phy_x = phy_x;
    i->phy_y = phy_y;
    i->valid = 1;
    return 1;
}

int te_info_ektf(struct te_info *i, const tw_u8 *xs, const tw_u8 *ys)
{
    if (i == NULL || xs == NULL || ys == NULL) return 0;
    /* "Get X/Y size in mm" */
    i->phy_x = (tw_u16)(xs[2] | ((xs[3] & 0xF0) << 4));
    i->phy_y = (tw_u16)(ys[2] | ((ys[3] & 0xF0) << 4));
    /* "eKTF doesn't report max size, set it to default values" */
    i->x_max = 2240 - 1;
    i->y_max = 1408 - 1;
    /* elants_i2c_probe: "calculate resolution from size" */
    if (i->phy_x && i->phy_y) {
        i->x_res = div_round(i->x_max, i->phy_x);
        i->y_res = div_round(i->y_max, i->phy_y);
    }
    i->valid = 1;
    return 1;
}

/* ---- programs ---- */

/* One try of elants_i2c_initialize: a failed reset or fastboot ends the try, except on the last
   try, where the hello read still follows (the caller applies that rule; the steps are optional
   so that the last try can go on). */
const struct i2cs_step te_start_try[] = {
    { I2CS_WRITE, 0, I2CS_F_OPTIONAL, 4, 0, te_cmd_sw_reset },
    { I2CS_WAIT, 0, 0, 0, SW_RESET_WAIT_MS, NULL },
    { I2CS_WRITE, 0, I2CS_F_OPTIONAL, 4, 0, te_cmd_fastboot },
    { I2CS_WAIT, 0, 0, 0, BOOT_TIME_DELAY_MS, NULL },          /* "Wait for Hello packet" */
    { I2CS_READ, 0, 0, 0, 4, NULL },
    { I2CS_END, 0, 0, 0, 0, NULL }
};

/* "If we do not have reset gpio assume platform firmware controls regulators and does power
   them on for us." */
const struct i2cs_step te_power_on[] = {
    { I2CS_SUPPLY_ON, 0, I2CS_F_IF_RESET, 0, 0, NULL },        /* vcc33 */
    { I2CS_SUPPLY_ON, 1, I2CS_F_IF_RESET, 0, 0, NULL },        /* vccio */
    { I2CS_WAIT, 0, I2CS_F_IF_RESET, 0, ELAN_POWERON_DELAY_MS, NULL },
    { I2CS_RESET_RELEASE, 0, I2CS_F_IF_RESET, 0, 0, NULL },
    { I2CS_WAIT, 0, I2CS_F_IF_RESET, 0, ELAN_RESET_DELAY_MSEC, NULL },
    { I2CS_END, 0, 0, 0, 0, NULL }
};

/* "Activate reset gpio to prevent leakage through the pin once we shut off power" */
const struct i2cs_step te_power_off[] = {
    { I2CS_RESET_ASSERT, 0, I2CS_F_IF_RESET, 0, 0, NULL },
    { I2CS_SUPPLY_OFF, 1, I2CS_F_IF_RESET, 0, 0, NULL },
    { I2CS_SUPPLY_OFF, 0, I2CS_F_IF_RESET, 0, 0, NULL },
    { I2CS_END, 0, 0, 0, 0, NULL }
};

/* keep_power_in_suspend: a panel without a reset line keeps its power and is told to sleep */
const struct i2cs_step te_suspend[] = {
    { I2CS_WRITE, 0, I2CS_F_IF_NO_RESET, 4, 0, te_cmd_sleep },
    { I2CS_END, 0, 0, 0, 0, NULL }
};

const struct i2cs_step te_resume_no_reset[] = {
    { I2CS_WRITE, 0, I2CS_F_IF_NO_RESET, 4, 0, te_cmd_resume },
    { I2CS_END, 0, 0, 0, 0, NULL }
};

/* ---- reports ---- */

#define DEFAULT_RANGE 0xFFF

void te_reset(struct te_state *s, int chip, tw_u16 x_max, tw_u16 y_max)
{
    int i;
    if (s == NULL) return;
    s->chip = (tw_u8)(chip == TE_EKTF3624 ? TE_EKTF3624 : TE_EKTH3500);
    s->wait_queue = 0;
    /* Departure: Linux leaves a range of 0 when the info queries gave none; a range is needed
       to scale, so 0 to FFFh (12-bit X and Y) is used then. */
    s->x_max = (tw_u16)(x_max ? x_max : DEFAULT_RANGE);
    s->y_max = (tw_u16)(y_max ? y_max : DEFAULT_RANGE);
    for (i = 0; i < TE_MAX_CONTACTS; i++) {
        s->rawx[i] = s->rawy[i] = 0;
        s->pressure[i] = s->width[i] = 0;
    }
    s->palm = 0;
    s->packets = 0;
    s->bad_checksum = s->bad_type = s->bad_count = s->bad_length = 0;
    s->bad_wait = s->unknown = s->skipped = s->truncated = 0;
    s->lost = 0;
}

void te_resume(struct te_state *s)
{
    if (s) s->wait_queue = 0;           /* ts->state = ELAN_STATE_NORMAL */
}

static tw_u16 scale(tw_u32 v, tw_u32 max)
{
    if (v >= max) return 65535u;
    return (tw_u16)(v * 65535UL / max);
}

/* elants_i2c_calculate_checksum */
static tw_u8 checksum(const tw_u8 *buf)
{
    tw_u8 sum = 0;
    int i;
    for (i = 0; i < FW_POS_CHECKSUM; i++) sum = (tw_u8)(sum + buf[i]);
    return sum;
}

/* elants_i2c_mt_event */
static void mt_event(struct te_state *s, const tw_u8 *buf, tw_u32 packet_size, struct tw_frame *f)
{
    unsigned n_fingers;
    tw_u16 finger_state;
    int i, palm;

    n_fingers = buf[FW_POS_STATE + 1] & 0x0f;
    finger_state = (tw_u16)(((buf[FW_POS_STATE + 1] & 0x30) << 4) | buf[FW_POS_STATE]);
    /* "Note: all fingers have the same tool type" */
    palm = !(buf[FW_POS_TOOL_TYPE] & 0x01);
    s->palm = (tw_u8)palm;

    f->app = TW_APP_TOUCHSCREEN;
    f->n = 0;
    for (i = 0; i < TE_MAX_CONTACTS && n_fingers; i++) {
        if (finger_state & 1) {
            const tw_u8 *pos = &buf[FW_POS_XY + i * 3];
            tw_u16 x = (tw_u16)(((pos[0] & 0xf0) << 4) | pos[1]);
            tw_u16 y = (tw_u16)(((pos[0] & 0x0f) << 8) | pos[2]);
            unsigned p, w;
            struct tw_contact *c = &f->c[f->n];

            if (packet_size == TE_PACKET_SIZE_OLD && s->chip == TE_EKTF3624) {
                /* the "old" touch-report format: 4-bit widths, two per byte. Linux keeps the
                   bits above 8 for odd slots; the width is 0 to 255 (ABS_MT_TOUCH_MAJOR), so it
                   is kept here as 8 bits. */
                w = buf[FW_POS_WIDTH + i / 2];
                w >>= 4 * (~i & 1);
                w |= w << 4;
                w |= !w;
                p = w;
            } else {
                p = buf[FW_POS_PRESSURE + i];
                w = buf[FW_POS_WIDTH + i];
            }
            s->rawx[i] = x;
            s->rawy[i] = y;
            s->pressure[i] = (tw_u8)p;
            s->width[i] = (tw_u8)w;
            c->id = (tw_u16)i;
            c->flags = (tw_u8)(TW_CF_TIP | TW_CF_RANGE | (palm ? TW_CF_NOCONF : 0));
            c->press = 0;
            c->x = scale(x, s->x_max);
            c->y = scale(y, s->y_max);
            c->w = c->h = 0;
            f->n++;
            n_fingers--;
        }
        finger_state >>= 1;
    }
}

static void clear_frame(struct tw_frame *f)
{
    f->physical_flags = 0;
    f->physical_contacts = 0;
    f->app = TW_APP_TOUCHSCREEN;
    f->n = 0;
    f->buttons = 0;
    f->rel = 0;
    f->dx = f->dy = f->wheel = 0;
}

/* elants_i2c_event: one packet of packet_size bytes; 1 when it gave a frame */
static int event(struct te_state *s, const tw_u8 *buf, tw_u32 packet_size, struct tw_frame *out,
                 int max, int *nout)
{
    if (buf[FW_POS_CHECKSUM] != checksum(buf)) {
        s->bad_checksum++;              /* "invalid checksum for packet" */
        return 0;
    }
    if (buf[FW_POS_HEADER] != HEADER_REPORT_10_FINGER) {
        s->bad_type++;                  /* "unknown packet type" */
        return 0;
    }
    if (*nout >= max) {
        s->lost++;
        return 0;
    }
    clear_frame(&out[*nout]);
    mt_event(s, buf, packet_size, &out[*nout]);
    (*nout)++;
    s->packets++;
    return 1;
}

/* the bytes a packet decoder reads: the old EKTF3624 packet ends with its widths, the others
   with the pressures at 45 + slot */
static tw_u32 packet_need(const struct te_state *s, tw_u32 packet_size)
{
    return packet_size == TE_PACKET_SIZE_OLD && s->chip == TE_EKTF3624 ? TE_PACKET_SIZE_OLD : TE_PACKET_SIZE;
}

int te_input(struct te_state *s, const tw_u8 *buf, tw_u32 len, struct tw_frame *out, int max)
{
    int nout = 0;
    tw_u32 report_count, report_len, i;

    if (s == NULL || buf == NULL || (out == NULL && max > 0)) return 0;
    if (len < TE_HEADER_SIZE) {
        s->truncated++;
        return 0;
    }
    if (s->wait_queue) {
        /* ELAN_WAIT_QUEUE_HEADER */
        if (buf[FW_HDR_TYPE] != QUEUE_HEADER_NORMAL) {
            s->skipped++;
            return 0;
        }
        s->wait_queue = 0;
    }
    switch (buf[FW_HDR_TYPE]) {
    case CMD_HEADER_HELLO:
    case CMD_HEADER_RESP:
        s->skipped++;
        break;
    case QUEUE_HEADER_WAIT:
        if (!same4(buf, te_wait)) {
            s->bad_wait++;              /* "invalid wait packet" */
        } else {
            /* Linux waits 30 us (udelay) before the next read; the next read is the next
               interrupt's here */
            s->wait_queue = 1;
        }
        break;
    case QUEUE_HEADER_SINGLE:
        /* Departure: Linux passes the declared length on unchecked and reads a fixed 169-byte
           buffer; here a declared length other than a known packet size is refused, and a
           packet that does not fit in the bytes read is dropped. */
        if (buf[FW_HDR_LENGTH] != TE_PACKET_SIZE &&
            !(buf[FW_HDR_LENGTH] == TE_PACKET_SIZE_OLD && s->chip == TE_EKTF3624)) {
            s->bad_length++;
            break;
        }
        if (len < TE_HEADER_SIZE + packet_need(s, buf[FW_HDR_LENGTH])) {
            s->truncated++;
            break;
        }
        event(s, buf + TE_HEADER_SIZE, buf[FW_HDR_LENGTH], out, max, &nout);
        break;
    case QUEUE_HEADER_NORMAL2:
        /* "Depending on firmware version, eKTF3624 touchscreens may utilize one of these
           opcodes for the touch events: 0x63 (NORMAL) and 0x66 (NORMAL2)." */
        if (s->chip != TE_EKTF3624) {
            s->skipped++;
            break;
        }
        /* fall through */
    case QUEUE_HEADER_NORMAL:
        report_count = buf[FW_HDR_COUNT];
        if (report_count == 0 || report_count > 3) {
            s->bad_count++;             /* "bad report count" */
            break;
        }
        report_len = buf[FW_HDR_LENGTH] / report_count;
        if (!(report_len == TE_PACKET_SIZE_OLD && s->chip == TE_EKTF3624) && report_len != TE_PACKET_SIZE) {
            s->bad_length++;            /* "mismatching report length" */
            break;
        }
        for (i = 0; i < report_count; i++) {
            tw_u32 at = TE_HEADER_SIZE + i * report_len;
            if (len < at + report_len) {
                s->truncated++;         /* the departure above */
                break;
            }
            event(s, buf + at, report_len, out, max, &nout);
        }
        break;
    default:
        s->unknown++;                   /* "unknown packet" */
        break;
    }
    return nout;
}
