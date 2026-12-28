/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * i2cquirk.c - the quirks of the HID over I2C route (record 0031), as data and pure functions.
 *
 * Ported from Linux v6.12:
 * - drivers/hid/i2c-hid/i2c-hid-core.c: i2c_hid_quirks, i2c_hid_lookup_quirk, and the uses of
 *   the flags in i2c_hid_set_power, i2c_hid_finish_hwreset, i2c_hid_get_input, i2c_hid_parse,
 *   i2c_hid_core_suspend and i2c_hid_core_resume (as i2cq_plan_of and i2cq_input);
 * - drivers/hid/i2c-hid/i2c-hid-acpi.c: i2c_hid_acpi_blacklist, i2c_hid_acpi_match and the
 *   probe's refusals, with elants_acpi_id and elants_acpi_is_hid_device of
 *   drivers/input/touchscreen/elants_i2c.c and goodix_acpi_match of goodix.c for the ids of the
 *   protocol routes (i2cq_acpi_route; the order is record 0031, section 6.2);
 * - drivers/hid/i2c-hid/i2c-hid-of-elan.c and i2c-hid-of-goodix.c: the chip and timing data
 *   and elan_i2c_hid_power_up, elan_i2c_hid_power_down, goodix_i2c_hid_power_up and
 *   goodix_i2c_hid_power_down, as step programs;
 * - drivers/hid/i2c-hid/i2c-hid-dmi-quirks.c: i2c_hid_dmi_quirk_table and
 *   i2c_hid_get_dmi_quirks;
 * - drivers/hid/hid-multitouch.c: the mt_devices rows whose bus is I2C or any, mt_classes for
 *   them, and mt_report_fixup;
 * - drivers/hid/hid-core.c: fetch_item and the group parts of hid_scan_report
 *   (hid_scan_input_usage, hid_scan_feature_usage, hid_scan_main, hid_add_usage,
 *   hid_concatenate_last_usage_page, the push and pop of hid_parser_global).
 * The ids come from drivers/hid/hid-ids.h.
 *
 * From drivers/hid/i2c-hid/i2c-hid-core.c:
 *
 * HID over I2C protocol implementation
 *
 * Copyright (c) 2012 Benjamin Tissoires <benjamin.tissoires@gmail.com>
 * Copyright (c) 2012 Ecole Nationale de l'Aviation Civile, France
 * Copyright (c) 2012 Red Hat, Inc
 *
 * This code is partly based on "USB HID support for Linux":
 *
 *  Copyright (c) 1999 Andreas Gal
 *  Copyright (c) 2000-2005 Vojtech Pavlik <vojtech@suse.cz>
 *  Copyright (c) 2005 Michael Haboustak <mike-@cinci.rr.com> for Concept2, Inc
 *  Copyright (c) 2007-2008 Oliver Neukum
 *  Copyright (c) 2006-2010 Jiri Kosina
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License.  See the file COPYING in the main directory of this archive for
 * more details.
 *
 * From drivers/hid/i2c-hid/i2c-hid-acpi.c:
 *
 * HID over I2C ACPI Subclass
 *
 * Copyright (c) 2012 Benjamin Tissoires <benjamin.tissoires@gmail.com>
 * Copyright (c) 2012 Ecole Nationale de l'Aviation Civile, France
 * Copyright (c) 2012 Red Hat, Inc
 *
 * This code was forked out of the core code, which was partly based on
 * "USB HID support for Linux":
 *
 *  Copyright (c) 1999 Andreas Gal
 *  Copyright (c) 2000-2005 Vojtech Pavlik <vojtech@suse.cz>
 *  Copyright (c) 2005 Michael Haboustak <mike-@cinci.rr.com> for Concept2, Inc
 *  Copyright (c) 2007-2008 Oliver Neukum
 *  Copyright (c) 2006-2010 Jiri Kosina
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License.  See the file COPYING in the main directory of this archive for
 * more details.
 *
 * From drivers/hid/i2c-hid/i2c-hid-of-elan.c:
 *
 * Driver for Elan touchscreens that use the i2c-hid protocol.
 *
 * Copyright 2020 Google LLC
 *
 * From drivers/hid/i2c-hid/i2c-hid-of-goodix.c:
 *
 * Driver for Goodix touchscreens that use the i2c-hid protocol.
 *
 * Copyright 2020 Google LLC
 *
 * From drivers/hid/i2c-hid/i2c-hid-dmi-quirks.c:
 *
 * Quirks for I2C-HID devices that do not supply proper descriptors
 *
 * Copyright (c) 2018 Julian Sax <jsbc@gmx.de>
 *
 * From drivers/hid/hid-multitouch.c:
 *
 *  HID driver for multitouch panels
 *
 *  Copyright (c) 2010-2012 Stephane Chatty <chatty@enac.fr>
 *  Copyright (c) 2010-2013 Benjamin Tissoires <benjamin.tissoires@gmail.com>
 *  Copyright (c) 2010-2012 Ecole Nationale de l'Aviation Civile, France
 *  Copyright (c) 2012-2013 Red Hat, Inc
 *
 *  This code is partly based on hid-egalax.c:
 *
 *  Copyright (c) 2010 Stephane Chatty <chatty@enac.fr>
 *  Copyright (c) 2010 Henrik Rydberg <rydberg@euromail.se>
 *  Copyright (c) 2010 Canonical, Ltd.
 *
 *  This code is partly based on hid-3m-pct.c:
 *
 *  Copyright (c) 2009-2010 Stephane Chatty <chatty@enac.fr>
 *  Copyright (c) 2010      Henrik Rydberg <rydberg@euromail.se>
 *  Copyright (c) 2010      Canonical, Ltd.
 *
 * From drivers/hid/hid-core.c:
 *
 *  HID support for Linux
 *
 *  Copyright (c) 1999 Andreas Gal
 *  Copyright (c) 2000-2005 Vojtech Pavlik <vojtech@suse.cz>
 *  Copyright (c) 2005 Michael Haboustak <mike-@cinci.rr.com> for Concept2, Inc
 *  Copyright (c) 2006-2012 Jiri Kosina
 *
 * From drivers/input/touchscreen/elants_i2c.c (its ACPI id):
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
 *
 * From drivers/input/touchscreen/goodix.c (its ACPI ids):
 *
 *  Driver for Goodix Touchscreens
 *
 *  Copyright (c) 2014 Red Hat Inc.
 *  Copyright (c) 2015 K. Merker <merker@debian.org>
 *
 *  This code is based on gt9xx.c authored by andrew@goodix.com:
 *
 *  2010 - 2012 Goodix Technology.
 */
#include "i2cquirk.h"

int i2cq_streq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* ---- i2c_hid_quirks ---- */

static const struct i2cq_row quirk_rows[] = {
    { 0x0911, 0x5288, I2CQ_NO_IRQ_AFTER_RESET },        /* HANTICK, HANTICK_5288 */
    { 0x103C, 0x184F, I2CQ_NO_IRQ_AFTER_RESET },        /* I2C ITE, ITE_VOYO_WINPAD_A15 */
    { 0x2386, 0x3118, I2CQ_NO_IRQ_AFTER_RESET },        /* RAYDIUM, RAYDIUM_3118 */
    { 0x044E, I2CQ_ANY, I2CQ_RESET_ON_RESUME },         /* ALPS_JP */
    { 0x06CB, 0x7A13, I2CQ_RESET_ON_RESUME },           /* SYNAPTICS, SYNAPTICS_SYNA2393 */
    { 0x048D, 0x837A, I2CQ_BAD_INPUT_SIZE },            /* USB ITE, ITE_LENOVO_LEGION_Y720 */
    { 0x0488, 0x1063, I2CQ_NO_SLEEP_ON_SUSPEND },       /* CIRQUE, CIRQUE_1063 */
    /* "Sending the wakeup after reset actually break ELAN touchscreen controller" */
    { 0x04F3, I2CQ_ANY, I2CQ_NO_WAKEUP_AFTER_RESET | I2CQ_BOGUS_IRQ },  /* ELAN */
    { 0x27C6, 0x0D42, I2CQ_DELAY_WAKEUP_AFTER_RESUME }  /* GOODIX, GOODIX_0D42 */
};

#define NROWS(t) ((int)(sizeof(t) / sizeof((t)[0])))

const struct i2cq_row *i2cq_rows(int *n)
{
    if (n) *n = NROWS(quirk_rows);
    return quirk_rows;
}

tw_u32 i2cq_lookup_in(const struct i2cq_row *t, int n, tw_u16 vid, tw_u16 pid)
{
    tw_u32 quirks = 0;
    int i;

    if (t == NULL) return 0;
    /* i2c_hid_lookup_quirk: no break, so a later row overrides an earlier one */
    for (i = 0; i < n; i++)
        if (t[i].vid == vid && (t[i].pid == I2CQ_ANY || t[i].pid == pid))
            quirks = t[i].quirks;
    return quirks;
}

tw_u32 i2cq_lookup(tw_u16 vid, tw_u16 pid)
{
    return i2cq_lookup_in(quirk_rows, NROWS(quirk_rows), vid, pid);
}

void i2cq_plan_of(tw_u32 quirks, struct i2cq_plan *p)
{
    if (p == NULL) return;
    /* i2c_hid_set_power: 60 ms after a successful PWR_ON */
    p->power_on_ms = 60;
    /* i2c_hid_finish_hwreset */
    if (quirks & I2CQ_NO_IRQ_AFTER_RESET) {
        p->reset_wait_ack = 0;
        p->reset_ms = 100;
    } else {
        p->reset_wait_ack = 1;
        p->reset_ms = 1000;
    }
    p->power_on_after_reset = (tw_u8)((quirks & I2CQ_NO_WAKEUP_AFTER_RESET) ? 0 : 1);
    /* i2c_hid_parse: tries = 3, do ... while (tries-- > 0 && ret), msleep(1000) on a failed start */
    p->start_reset_tries = 4;
    p->start_reset_retry_ms = 1000;
    /* i2c_hid_core_suspend, i2c_hid_core_resume */
    p->sleep_on_suspend = (tw_u8)((quirks & I2CQ_NO_SLEEP_ON_SUSPEND) ? 0 : 1);
    p->resume_delay_ms = (tw_u16)((quirks & I2CQ_DELAY_WAKEUP_AFTER_RESUME) ? 1500 : 0);
    p->reset_on_resume = (tw_u8)((quirks & I2CQ_RESET_ON_RESUME) ? 1 : 0);
}

int i2cq_input(tw_u32 quirks, const tw_u8 *buf, tw_u32 got, tw_u16 size, int reset_pending,
               tw_u16 *report_len)
{
    tw_u16 ret_size;

    if (report_len) *report_len = 0;
    /* ret != size: the read is dropped (a length field needs two bytes besides) */
    if (buf == NULL || got != size || size < 2) return I2CQ_IN_SHORT_READ;
    ret_size = (tw_u16)(buf[0] | ((tw_u16)buf[1] << 8));
    if (ret_size == 0)
        return reset_pending ? I2CQ_IN_RESET_DONE : I2CQ_IN_EMPTY;
    /* Departure: Linux ignores FFFFh only under BOGUS_IRQ; both cores ignore it for every device
       (an empty poll, record 0002 section 21.5), and that rule is kept. */
    if (ret_size == 0xFFFF) return I2CQ_IN_BOGUS;
    /* Departure: the cores need a report byte besides the length field (3 bytes); a shorter
       length is never clamped (Linux clamps it under BAD_INPUT_SIZE). */
    if (ret_size < I2CQ_MIN_INPUT) return I2CQ_IN_BAD;
    /* size is the read budget the core used: wMaxInputLength capped by its buffer */
    if (ret_size > size) {
        if (!(quirks & I2CQ_BAD_INPUT_SIZE)) return I2CQ_IN_BAD;
        ret_size = size;
    }
    if (report_len) *report_len = ret_size;
    return I2CQ_IN_REPORT;
}

/* ---- Device Tree power timing ---- */

static const struct i2cq_of_power of_rows[] = {
    /* elan_ekth6915_chip_data */
    { "elan,ekth6915", I2CQ_OF_ELAN, 1, 1, 300, 0, 0x0001 },
    /* elan_ekth6a12nay_chip_data */
    { "elan,ekth6a12nay", I2CQ_OF_ELAN, 1, 10, 300, 0, 0x0001 },
    /* ilitek_ili9882t_chip_data: "this touchscreen is tightly integrated with the panel and
       assumes that the relevant power rails (other than the IO rail) have already been turned
       on by the panel driver because we're a panel follower" */
    { "ilitek,ili9882t", I2CQ_OF_ELAN, 0, 1, 200, 65, 0x0001 },
    /* ilitek_ili2901_chip_data */
    { "ilitek,ili2901", I2CQ_OF_ELAN, 1, 10, 100, 0, 0x0001 },
    /* goodix_gt7375p_timing_data; i2c_hid_of_goodix_probe uses register 0001h */
    { "goodix,gt7375p", I2CQ_OF_GOODIX, 1, 10, 180, 0, 0x0001 }
};

const struct i2cq_of_power *i2cq_of_rows(int *n)
{
    if (n) *n = NROWS(of_rows);
    return of_rows;
}

const struct i2cq_of_power *i2cq_of_find(const char *compatible)
{
    int i;
    for (i = 0; i < NROWS(of_rows); i++)
        if (i2cq_streq(of_rows[i].compatible, compatible)) return &of_rows[i];
    return NULL;
}

static int put(struct i2cs_step *out, int max, int *k, tw_u8 op, tw_u8 value, tw_u8 flags, tw_u16 len)
{
    if (*k >= max) return -1;
    out[*k].op = op;
    out[*k].value = value;
    out[*k].flags = flags;
    out[*k].n = 0;
    out[*k].len = len;
    out[*k].data = NULL;
    (*k)++;
    return 0;
}

/* A step on a missing reset line does nothing: gpiod_set_value_cansleep on the NULL of
   devm_gpiod_get_optional. */
#define PUT(op, v, f, l) if (put(out, max, &k, (op), (v), (f), (l)) < 0) return -1

static int finish(struct i2cs_step *out, int max, int k)
{
    /* a terminator when there is room; the count does not include it */
    if (k < max) {
        out[k].op = I2CS_END;
        out[k].value = 0;
        out[k].flags = 0;
        out[k].n = 0;
        out[k].len = 0;
        out[k].data = NULL;
    }
    return k;
}

int i2cq_of_power_up(const struct i2cq_of_power *t, int keep_reset, struct i2cs_step *out, int max)
{
    int k = 0;

    if (t == NULL || out == NULL || max < 0) return -1;
    if (t->kind == I2CQ_OF_ELAN) {
        /* elan_i2c_hid_power_up */
        PUT(I2CS_RESET_ASSERT, 0, I2CS_F_IF_RESET, 0);
        if (t->main_supply) PUT(I2CS_SUPPLY_ON, I2CQ_SUPPLY_MAIN, 0, 0);
        PUT(I2CS_SUPPLY_ON, I2CQ_SUPPLY_IO, 0, 0);
        if (t->post_power_ms) PUT(I2CS_WAIT, 0, 0, t->post_power_ms);
        PUT(I2CS_RESET_RELEASE, 0, I2CS_F_IF_RESET, 0);
        if (t->post_reset_on_ms) PUT(I2CS_WAIT, 0, 0, t->post_reset_on_ms);
        return finish(out, max, k);
    }
    if (t->kind == I2CQ_OF_GOODIX) {
        /* goodix_i2c_hid_power_up: "We assert reset GPIO here (instead of during power-down) to
           ensure the device will have a clean state after powering up" */
        if (keep_reset) PUT(I2CS_RESET_ASSERT, 0, I2CS_F_IF_RESET, 0);
        PUT(I2CS_SUPPLY_ON, I2CQ_SUPPLY_MAIN, 0, 0);
        PUT(I2CS_SUPPLY_ON, I2CQ_SUPPLY_IO, 0, 0);
        if (t->post_power_ms) PUT(I2CS_WAIT, 0, 0, t->post_power_ms);
        PUT(I2CS_RESET_RELEASE, 0, I2CS_F_IF_RESET, 0);
        if (t->post_reset_on_ms) PUT(I2CS_WAIT, 0, 0, t->post_reset_on_ms);
        return finish(out, max, k);
    }
    return -1;
}

int i2cq_of_power_down(const struct i2cq_of_power *t, int keep_reset, struct i2cs_step *out, int max)
{
    int k = 0;

    if (t == NULL || out == NULL || max < 0) return -1;
    if (t->kind == I2CQ_OF_ELAN) {
        /* elan_i2c_hid_power_down: "Do not assert reset when the hardware allows for it to
           remain deasserted regardless of the state of the (shared) power supply" */
        if (!keep_reset) PUT(I2CS_RESET_ASSERT, 0, I2CS_F_IF_RESET, 0);
        if (t->post_reset_off_ms) PUT(I2CS_WAIT, 0, 0, t->post_reset_off_ms);
        PUT(I2CS_SUPPLY_OFF, I2CQ_SUPPLY_IO, 0, 0);
        if (t->main_supply) PUT(I2CS_SUPPLY_OFF, I2CQ_SUPPLY_MAIN, 0, 0);
        return finish(out, max, k);
    }
    if (t->kind == I2CQ_OF_GOODIX) {
        /* goodix_i2c_hid_power_down */
        if (!keep_reset) PUT(I2CS_RESET_ASSERT, 0, I2CS_F_IF_RESET, 0);
        PUT(I2CS_SUPPLY_OFF, I2CQ_SUPPLY_IO, 0, 0);
        PUT(I2CS_SUPPLY_OFF, I2CQ_SUPPLY_MAIN, 0, 0);
        return finish(out, max, k);
    }
    return -1;
}

/* ---- ACPI ---- */

static const char *const hid_ids[] = { "ACPI0C50", "PNP0C50" };   /* i2c_hid_acpi_match */
/* i2c_hid_acpi_blacklist: "The CHPN0001 ACPI device, which is used to describe the Chipone
   ICN8505 controller, has a _CID of PNP0C50 but is not HID compatible"; "The IDEA5002 ACPI
   device causes high interrupt usage and spurious wakeups from suspend" */
static const char *const ignored_ids[] = { "CHPN0001", "IDEA5002" };
static const char *const elants_ids[] = { "ELAN0001" };           /* elants_acpi_id */
static const char *const goodix_ids[] = { "GDIX1001", "GDIX1002", "GDX9110" };  /* goodix_acpi_match */

/* acpi_match_device_ids: any id of the node equal to any id of the table */
static int match_any(const char *const *ids, int n, const char *const *table, int nt)
{
    int i, j;
    if (ids == NULL) return 0;
    for (i = 0; i < n; i++) {
        if (ids[i] == NULL || ids[i][0] == 0) continue;
        for (j = 0; j < nt; j++)
            if (i2cq_streq(ids[i], table[j])) return 1;
    }
    return 0;
}

int i2cq_acpi_is_hid(const char *const *ids, int n)
{
    return match_any(ids, n, hid_ids, NROWS(hid_ids));
}

int i2cq_acpi_ignored(const char *const *ids, int n)
{
    return match_any(ids, n, ignored_ids, NROWS(ignored_ids));
}

int i2cq_acpi_route(const char *const *ids, int n, int dsm)
{
    int hid = i2cq_acpi_is_hid(ids, n);
    int ignored = i2cq_acpi_ignored(ids, n);
    int elan = match_any(ids, n, elants_ids, NROWS(elants_ids));
    int goodix = match_any(ids, n, goodix_ids, NROWS(goodix_ids));

    /* a _DSM that failed, was refused or is not yet answered decides nothing: no reset, power
       transition or register probe until it is (record 0031, section 6.2) */
    if (hid && !ignored && (dsm == I2CQ_DSM_FAILED || dsm == I2CQ_DSM_DEFERRED))
        return I2CQ_ROUTE_DEFER;
    /* 1. i2c_hid_acpi_probe binds a matched, not ignored node with the _DSM integer; that is
          also what elants_acpi_is_hid_device leaves to i2c-hid */
    if (hid && !ignored && dsm == I2CQ_DSM_OK) return I2CQ_ROUTE_HID;
    /* 2. the protocol drivers' ACPI ids */
    if (elan) return I2CQ_ROUTE_ELANTS;
    if (goodix) return I2CQ_ROUTE_GOODIX;
    /* 3. Linux refuses here (no _DSM method); the cores try their usual registers (rows I2, I3) */
    if (hid && !ignored) return I2CQ_ROUTE_HID_NO_DSM;
    if (ignored) return I2CQ_ROUTE_IGNORED;
    return I2CQ_ROUTE_NONE;
}

/* ---- DMI ---- */

struct dmi_row {
    const char *sys_vendor, *product_name;      /* DMI_EXACT_MATCH */
    tw_u16 vid, pid;                            /* the hid_device_id of driver_data */
    tw_u32 quirks;
};

static const struct dmi_row dmi_rows[] = {
    /* "DynaBook K50/FR": i2c_hid_elan_flipped_quirks, HID_DEVICE(BUS_I2C,
       HID_GROUP_MULTITOUCH_WIN_8, USB_VENDOR_ID_ELAN, 0x2dcd) */
    { "Dynabook Inc.", "dynabook K50/FR", 0x04F3, 0x2DCD, I2CQ_HQ_X_INVERT | I2CQ_HQ_Y_INVERT }
};

tw_u32 i2cq_dmi_quirks(const char *sys_vendor, const char *product_name, tw_u16 vid, tw_u16 pid)
{
    int i;
    /* dmi_first_match, then the vendor and product of its device id (not its bus or group) */
    for (i = 0; i < NROWS(dmi_rows); i++) {
        if (!i2cq_streq(dmi_rows[i].sys_vendor, sys_vendor) ||
            !i2cq_streq(dmi_rows[i].product_name, product_name)) continue;
        return dmi_rows[i].vid == vid && dmi_rows[i].pid == pid ? dmi_rows[i].quirks : 0;
    }
    return 0;
}

/* ---- hid-multitouch ---- */

struct mt_class_row {
    int cls;
    tw_u32 quirks;
};

#define WIN8_BASE (I2CQ_MT_IGNORE_DUPLICATES | I2CQ_MT_HOVERING | I2CQ_MT_CONTACT_CNT_ACCURATE | \
                   I2CQ_MT_WIN8_PTP_BUTTONS)

static const struct mt_class_row mt_classes[] = {
    { I2CQ_CLS_DEFAULT, I2CQ_MT_ALWAYS_VALID | I2CQ_MT_CONTACT_CNT_ACCURATE },
    { I2CQ_CLS_NSMU, I2CQ_MT_NOT_SEEN_MEANS_UP },
    { I2CQ_CLS_WIN_8, I2CQ_MT_ALWAYS_VALID | WIN8_BASE | I2CQ_MT_STICKY_FINGERS },
    { I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT, I2CQ_MT_ALWAYS_VALID | WIN8_BASE | I2CQ_MT_STICKY_FINGERS |
      I2CQ_MT_FORCE_MULTI_INPUT },
    { I2CQ_CLS_WIN_8_NO_STICKY_FINGERS, I2CQ_MT_ALWAYS_VALID | WIN8_BASE },
    { I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU, WIN8_BASE | I2CQ_MT_STICKY_FINGERS | I2CQ_MT_FORCE_MULTI_INPUT |
      I2CQ_MT_NOT_SEEN_MEANS_UP },
    { I2CQ_CLS_LG, I2CQ_MT_ALWAYS_VALID | I2CQ_MT_FIX_CONST_CONTACT_ID | I2CQ_MT_IGNORE_DUPLICATES |
      I2CQ_MT_HOVERING | I2CQ_MT_CONTACT_CNT_ACCURATE },
    { I2CQ_CLS_VTL, I2CQ_MT_ALWAYS_VALID | I2CQ_MT_CONTACT_CNT_ACCURATE | I2CQ_MT_FORCE_GET_FEATURE },
    { I2CQ_CLS_GOOGLE, I2CQ_MT_ALWAYS_VALID | I2CQ_MT_CONTACT_CNT_ACCURATE | I2CQ_MT_SLOT_IS_CONTACTID |
      I2CQ_MT_HOVERING },
    { I2CQ_CLS_RAZER_BLADE_STEALTH, I2CQ_MT_ALWAYS_VALID | WIN8_BASE },
    { I2CQ_CLS_SIS, I2CQ_MT_NOT_SEEN_MEANS_UP | I2CQ_MT_ALWAYS_VALID | I2CQ_MT_CONTACT_CNT_ACCURATE }
};

struct mt_row {
    tw_u16 vid, pid;                /* I2CQ_ANY: HID_ANY_ID */
    tw_u8  group;                   /* I2CQ_GROUP_* (ANY matches every group) */
    int    cls;
};

/* mt_devices, in table order, the rows whose bus is BUS_I2C or HID_BUS_ANY */
static const struct mt_row mt_rows[] = {
    { 0x04F3, 0x313A, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT },     /* Elan */
    { 0x04F3, 0x3148, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT },
    { 0x04F3, 0x32AE, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU },
    { 0x27C6, 0x01E8, I2CQ_GROUP_ANY, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU },     /* Goodix GT7868Q */
    { 0x27C6, 0x01E9, I2CQ_GROUP_ANY, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU },
    { 0x27C6, 0x01E0, I2CQ_GROUP_ANY, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU },
    { 0x347D, 0x7853, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_VTL },                        /* HONOR GLO-GXXX */
    { 0x35CC, 0x0104, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_VTL },                        /* HONOR MagicBook Art 14 */
    { 0x1FD2, 0x7010, I2CQ_GROUP_GENERIC, I2CQ_CLS_LG },                          /* LG I2C_DEVICE_ID_LG_7010 */
    { 0x1B96, 0x1B05, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_NSMU },                       /* Ntrig */
    { 0x06CB, 0x8323, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_RAZER_BLADE_STEALTH },        /* Razer */
    { 0x06CB, 0xCD7E, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT },     /* Synaptics */
    { 0x06CB, 0xCDDC, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT },
    { 0x06CB, 0xCE08, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT },
    { 0x06CB, 0xCE09, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT },
    { 0x0416, 0xC168, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8_NO_STICKY_FINGERS },     /* Winbond TSTP_MTOUCH */
    { 0x18D1, 0x5028, I2CQ_GROUP_ANY, I2CQ_CLS_GOOGLE },                          /* Google TOUCH_ROSE */
    { 0x0457, I2CQ_ANY, I2CQ_GROUP_ANY, I2CQ_CLS_SIS },                           /* SIS_TOUCH */
    { I2CQ_ANY, I2CQ_ANY, I2CQ_GROUP_MULTITOUCH, I2CQ_CLS_DEFAULT },              /* Generic MT */
    { I2CQ_ANY, I2CQ_ANY, I2CQ_GROUP_MT_WIN_8, I2CQ_CLS_WIN_8 }                   /* Generic Win 8 */
};

tw_u32 i2cq_mt_class_quirks(int cls)
{
    int i;
    for (i = 0; i < NROWS(mt_classes); i++)
        if (mt_classes[i].cls == cls) return mt_classes[i].quirks;
    return 0;
}

int i2cq_mt_class(tw_u16 vid, tw_u16 pid, int group, tw_u32 *quirks)
{
    int i;

    if (quirks) *quirks = 0;
    /* hid_match_one_id; hid_match_id returns the first row that matches */
    for (i = 0; i < NROWS(mt_rows); i++) {
        const struct mt_row *r = &mt_rows[i];
        if (r->group != I2CQ_GROUP_ANY && r->group != group) continue;
        if (r->vid != I2CQ_ANY && r->vid != vid) continue;
        if (r->pid != I2CQ_ANY && r->pid != pid) continue;
        if (quirks) *quirks = i2cq_mt_class_quirks(r->cls);
        return r->cls;
    }
    return 0;
}

/* ---- hid_scan_report ---- */

#define HID_DG_CONTACTID        0x000D0051UL
#define MS_CERT_BLOB            0xFF0000C5UL    /* hid_scan_feature_usage: 256 x 8 bits */
#define MS_CERT_C6              0xFF0000C6UL    /* 1 x 8 bits */
#define GLOBAL_STACK            4               /* HID_GLOBAL_STACK_SIZE */
/* Linux keeps up to HID_MAX_USAGES local usages; this scan keeps up to MAX_LOCAL Usage items or
   Usage Minimum and Maximum ranges per main item (a range is one entry, as hid_add_usage gives
   each of its usages the size of the Usage Maximum item). A main item with more is not scanned
   and the scan reports itself incomplete (*complete 0). */
#define MAX_LOCAL               32

struct scan_global {
    tw_u32 usage_page, report_size, report_count;
};

struct scan_local {
    tw_u32 lo, hi;                  /* one usage: lo == hi */
    tw_u8  size;
};

static tw_u32 with_page(tw_u32 u, tw_u32 page)
{
    return (u & 0xFFFFUL) | ((page & 0xFFFFUL) << 16);
}

static int has_usage(const struct scan_local *l, int n, tw_u32 u)
{
    int i;
    for (i = 0; i < n; i++)
        if (l[i].lo <= u && u <= l[i].hi) return 1;
    return 0;
}

int i2cq_hid_group(const tw_u8 *rd, tw_u32 n, tw_u16 vid, int *complete)
{
    struct scan_global g, stack[GLOBAL_STACK];
    struct scan_local loc[MAX_LOCAL];
    tw_u32 umin = 0;
    int nloc = 0, over = 0, sp = 0, mt = 0, win8 = 0, i, done = 1;
    int depth = 0, branch = 0;                          /* delimiter_depth, delimiter_branch */
    tw_u32 pos = 0;

    g.usage_page = g.report_size = g.report_count = 0;
    while (rd != NULL && pos < n) {
        /* fetch_item */
        tw_u8 b = rd[pos++];
        tw_u8 type = (tw_u8)((b >> 2) & 3), tag = (tw_u8)((b >> 4) & 15), size;
        tw_u32 data = 0;

        if (tag == 15) {                                /* HID_ITEM_TAG_LONG */
            tw_u32 len;
            if (n - pos < 2) { done = 0; break; }      /* a truncated item: incomplete */
            len = rd[pos];
            pos += 2;
            if (n - pos < len) { done = 0; break; }
            pos += len;
            continue;                                   /* type 3 (reserved): ignored */
        }
        size = (tw_u8)(b & 3);
        if (size == 3) size = 4;
        if (n - pos < size) { done = 0; break; }
        for (i = 0; i < size; i++) data |= (tw_u32)rd[pos + i] << (8 * i);
        pos += size;

        if (type == 1) {                                /* global */
            switch (tag) {
            case 0x0: g.usage_page = data; break;       /* USAGE_PAGE */
            case 0x7: g.report_size = data; break;      /* REPORT_SIZE */
            case 0x9: g.report_count = data; break;     /* REPORT_COUNT */
            case 0xA:                                   /* PUSH */
                if (sp < GLOBAL_STACK) stack[sp++] = g;
                break;
            case 0xB:                                   /* POP */
                if (sp > 0) g = stack[--sp];
                break;
            default: break;
            }
        } else if (type == 2) {                         /* local */
            if (tag == 0xA) {                           /* DELIMITER */
                /* "We treat items before the first delimiter as global to all usage sets
                   (branch 0). In the moment we process only these global items and the first
                   delimiter set." Nested and unmatched delimiters are errors in Linux; the scan
                   marks itself incomplete for them. */
                if (data) {
                    if (depth != 0) done = 0;
                    else {
                        depth++;
                        branch++;
                    }
                } else {
                    if (depth < 1) done = 0;
                    else depth--;
                }
                continue;
            }
            /* "alternative usage ignored": usages of every set after the first */
            if (branch > 1 && (tag == 0x0 || tag == 0x1 || tag == 0x2)) continue;
            if (tag == 0x0 || tag == 0x2) {             /* USAGE: hid_add_usage; USAGE_MAXIMUM */
                tw_u32 lo = tag == 0x0 ? data : umin, hi = data;
                if (tag == 0x2 && hi < lo) continue;    /* an empty range adds nothing */
                if (nloc >= MAX_LOCAL) {
                    over = 1;
                    continue;
                }
                if (size <= 2) {
                    lo = with_page(lo, g.usage_page);
                    hi = with_page(hi, g.usage_page);
                }
                loc[nloc].lo = lo;
                loc[nloc].hi = hi;
                loc[nloc].size = size;
                nloc++;
            } else if (tag == 0x1) {                    /* USAGE_MINIMUM */
                umin = data;
            }
        } else if (type == 0) {                         /* main: hid_scan_main */
            /* hid_concatenate_last_usage_page */
            for (i = nloc - 1; i >= 0; i--) {
                if (loc[i].size > 2) continue;
                if ((loc[i].lo >> 16) == (g.usage_page & 0xFFFFUL)) break;
                loc[i].lo = with_page(loc[i].lo, g.usage_page);
                loc[i].hi = with_page(loc[i].hi, g.usage_page);
            }
            if (over) {
                done = 0;                               /* not scanned: see MAX_LOCAL */
            } else if (tag == 0x8) {                    /* INPUT */
                if (!(data & 1) && has_usage(loc, nloc, HID_DG_CONTACTID)) mt = 1;
            } else if (tag == 0xB) {                    /* FEATURE */
                if (has_usage(loc, nloc, MS_CERT_BLOB) && g.report_count == 256 && g.report_size == 8) win8 = 1;
                if (has_usage(loc, nloc, MS_CERT_C6) && g.report_count == 1 && g.report_size == 8) win8 = 1;
            }
            if (depth != 0) done = 0;                   /* a delimiter set left open */
            nloc = 0;                                   /* the local state is reset */
            over = 0;
            umin = 0;
            depth = branch = 0;
        }
    }
    if (depth != 0) done = 0;                           /* open at the end of the descriptor */
    if (complete) *complete = done;
    if (vid == 0x056A) return I2CQ_GROUP_WACOM;         /* USB_VENDOR_ID_WACOM */
    if (!mt) return I2CQ_GROUP_GENERIC;
    return win8 ? I2CQ_GROUP_MT_WIN_8 : I2CQ_GROUP_MULTITOUCH;
}

/* ---- mt_report_fixup ---- */

int i2cq_rdesc_fixup(tw_u16 vid, tw_u16 pid, tw_u8 *rd, tw_u32 n)
{
    if (vid != 0x27C6 || (pid != 0x01E8 && pid != 0x01E9 && pid != 0x01E0)) return 0;
    /* Departure: Linux reads rdesc[607] without checking the size */
    if (rd == NULL || n <= 607) return -1;
    if (rd[607] != 0x15) return -1;
    rd[607] = 0x25;                                     /* "GT7868Q report descriptor fixup" */
    return 1;
}
