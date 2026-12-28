/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * i2cquirk.h - the quirks of the HID over I2C route (record 0031, sections 4, 5, 6 and 9): the
 * I2C HID quirk table and what its flags change, the Device Tree power timing data of the ELAN
 * and Goodix HID panels, the ACPI ignore list and the route choice of one node, the DMI quirk
 * row, the hid-multitouch rows whose bus is I2C, the report descriptor group scan and the
 * GT7868Q descriptor fix. Data and pure functions: no bus, GPIO or ACPI access.
 *
 * Ported from Linux v6.12.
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
#ifndef I2CQUIRK_H
#define I2CQUIRK_H

#include "i2cseq.h"

/* ---- the I2C HID quirk table (i2c-hid-core.c, record 0031 section 4) ---- */

/* the I2C_HID_QUIRK_* bits, with their Linux bit numbers */
#define I2CQ_NO_IRQ_AFTER_RESET         0x00000001UL    /* BIT(0) */
#define I2CQ_BOGUS_IRQ                  0x00000002UL    /* BIT(1) */
#define I2CQ_RESET_ON_RESUME            0x00000004UL    /* BIT(2) */
#define I2CQ_BAD_INPUT_SIZE             0x00000008UL    /* BIT(3) */
#define I2CQ_NO_WAKEUP_AFTER_RESET      0x00000010UL    /* BIT(4) */
#define I2CQ_NO_SLEEP_ON_SUSPEND        0x00000020UL    /* BIT(5) */
#define I2CQ_DELAY_WAKEUP_AFTER_RESUME  0x00000040UL    /* BIT(6) */

#define I2CQ_ANY                        0xFFFF          /* (__u16)HID_ANY_ID */

struct i2cq_row {
    tw_u16 vid, pid;                /* pid I2CQ_ANY: every product of vid */
    tw_u32 quirks;
};

/* The flags of a device (HID descriptor wVendorID, wProductID): i2c_hid_lookup_quirk, where
   the last matching row wins. */
tw_u32 i2cq_lookup(tw_u16 vid, tw_u16 pid);
tw_u32 i2cq_lookup_in(const struct i2cq_row *t, int n, tw_u16 vid, tw_u16 pid);
/* the built-in table and its row count */
const struct i2cq_row *i2cq_rows(int *n);

/* What the flags mean for a core, in Linux's numbers (record 0031, section 4.2). */
struct i2cq_plan {
    tw_u16 power_on_ms;             /* after a successful SET_POWER(ON): 60 (i2c_hid_set_power) */
    tw_u8  reset_wait_ack;          /* 1: wait for the zero-length input up to reset_ms;
                                       0: wait reset_ms and take the reset as done */
    tw_u16 reset_ms;                /* 1000, or 100 with NO_IRQ_AFTER_RESET */
    tw_u8  power_on_after_reset;    /* SET_POWER(ON) after the reset completed */
    tw_u8  start_reset_tries;       /* 4: i2c_hid_parse tries the reset 1 + 3 times */
    tw_u16 start_reset_retry_ms;    /* 1000 between those tries */
    tw_u8  sleep_on_suspend;        /* SET_POWER(SLEEP) at suspend */
    tw_u16 resume_delay_ms;         /* before the resume wake: 0, or 1500 */
    tw_u8  reset_on_resume;         /* resume resets; otherwise SET_POWER(ON) only */
};
void i2cq_plan_of(tw_u32 quirks, struct i2cq_plan *p);

/* i2cq_input results (i2c_hid_get_input) */
#define I2CQ_IN_REPORT      0       /* a report: *report_len bytes from buf, length field included */
#define I2CQ_IN_RESET_DONE  1       /* length 0 while a reset is pending */
#define I2CQ_IN_EMPTY       2       /* length 0 with no reset pending: nothing */
#define I2CQ_IN_BOGUS       3       /* FFFFh: an interrupt or poll with no data, for every device */
#define I2CQ_IN_BAD         4       /* a length above size or below I2CQ_MIN_INPUT */
#define I2CQ_IN_SHORT_READ  5       /* the read gave fewer than size bytes (or fewer than 2) */

#define I2CQ_MIN_INPUT      3       /* the length field and one report byte (both cores) */

/* One input read: got bytes in buf of a read of size bytes, the read budget the core used
   (wMaxInputLength capped by its buffer; NT reads at most 512). Under BAD_INPUT_SIZE a length
   above size becomes size, as Linux rewrites it; FFFFh and lengths below I2CQ_MIN_INPUT keep
   the cores' rules (record 0031, section 4.2). */
int i2cq_input(tw_u32 quirks, const tw_u8 *buf, tw_u32 got, tw_u16 size, int reset_pending,
               tw_u16 *report_len);

/* ---- Device Tree power timing (i2c-hid-of-elan.c, i2c-hid-of-goodix.c; section 5.2) ---- */

#define I2CQ_OF_ELAN        1       /* elan_i2c_hid_power_up / _down */
#define I2CQ_OF_GOODIX      2       /* goodix_i2c_hid_power_up / _down */

/* the supply of an I2CS_SUPPLY_* step (its value) */
#define I2CQ_SUPPLY_MAIN    0       /* vcc33 (ELAN), vdd (Goodix) */
#define I2CQ_SUPPLY_IO      1       /* vccio (ELAN), mainboard-vddio (Goodix) */

struct i2cq_of_power {
    const char *compatible;
    tw_u8  kind;                    /* I2CQ_OF_* */
    tw_u8  main_supply;             /* the row names a main supply (ELAN: main_supply_name) */
    tw_u16 post_power_ms;           /* post_power_delay_ms */
    tw_u16 post_reset_on_ms;        /* post_gpio_reset_on_delay_ms, post_gpio_reset_delay_ms */
    tw_u16 post_reset_off_ms;       /* post_gpio_reset_off_delay_ms (ELAN) */
    tw_u16 desc_reg;                /* hid_descriptor_address */
};

const struct i2cq_of_power *i2cq_of_find(const char *compatible);
const struct i2cq_of_power *i2cq_of_rows(int *n);
/* The power programs of a row into out[] (at most max steps, I2CS_END not counted): the step
   count, or -1 when max is too small. keep_reset is the ELAN no-reset-on-power-off or the
   Goodix goodix,no-reset-during-suspend property. */
int i2cq_of_power_up(const struct i2cq_of_power *t, int keep_reset, struct i2cs_step *out, int max);
int i2cq_of_power_down(const struct i2cq_of_power *t, int keep_reset, struct i2cs_step *out, int max);

/* ---- ACPI (i2c-hid-acpi.c, elants_i2c.c, goodix.c; section 6) ---- */

#define I2CQ_ROUTE_NONE         0
#define I2CQ_ROUTE_HID          1   /* PNP0C50 or ACPI0C50 with the _DSM register */
#define I2CQ_ROUTE_HID_NO_DSM   2   /* the same without it: the cores' register fallback */
#define I2CQ_ROUTE_ELANTS       3   /* ELAN0001 */
#define I2CQ_ROUTE_GOODIX       4   /* GDIX1001, GDIX1002, GDX9110 */
#define I2CQ_ROUTE_IGNORED      5   /* i2c_hid_acpi_blacklist */
#define I2CQ_ROUTE_DEFER        6   /* the _DSM evaluation failed or is pending: decide later */

/* the _DSM result of a node (record 0031, P2) */
#define I2CQ_DSM_OK             0   /* an integer: the descriptor register */
#define I2CQ_DSM_ABSENT         1   /* the node has no _DSM, or not this function */
#define I2CQ_DSM_FAILED         2   /* evaluation denied or failed */
#define I2CQ_DSM_DEFERRED       3   /* not answered yet (I2C_NOT_READY) */

/* ids[0 .. n-1]: the node's _HID and _CIDs (NULL or empty entries are skipped), compared as
   acpi_match_device_ids does, exactly. */
int i2cq_acpi_is_hid(const char *const *ids, int n);
int i2cq_acpi_ignored(const char *const *ids, int n);
int i2cq_acpi_route(const char *const *ids, int n, int dsm);

/* ---- DMI (i2c-hid-dmi-quirks.c; section 4.3) ---- */

#define I2CQ_HQ_X_INVERT    0x01    /* HID_QUIRK_X_INVERT */
#define I2CQ_HQ_Y_INVERT    0x02    /* HID_QUIRK_Y_INVERT */

/* i2c_hid_get_dmi_quirks over i2c_hid_dmi_quirk_table: the strings are the SMBIOS system
   vendor and product name (NULL unknown), compared exactly (DMI_EXACT_MATCH). */
tw_u32 i2cq_dmi_quirks(const char *sys_vendor, const char *product_name, tw_u16 vid, tw_u16 pid);

/* ---- hid-multitouch on I2C (hid-multitouch.c, hid-core.c; section 9) ---- */

/* the MT_QUIRK_* bits, with their Linux bit numbers */
#define I2CQ_MT_NOT_SEEN_MEANS_UP       0x00000001UL
#define I2CQ_MT_SLOT_IS_CONTACTID       0x00000002UL
#define I2CQ_MT_CYPRESS                 0x00000004UL
#define I2CQ_MT_SLOT_IS_CONTACTNUMBER   0x00000008UL
#define I2CQ_MT_ALWAYS_VALID            0x00000010UL
#define I2CQ_MT_VALID_IS_INRANGE        0x00000020UL
#define I2CQ_MT_VALID_IS_CONFIDENCE     0x00000040UL
#define I2CQ_MT_CONFIDENCE              0x00000080UL
#define I2CQ_MT_SLOT_IS_CONTACTID_MINUS_ONE 0x00000100UL
#define I2CQ_MT_NO_AREA                 0x00000200UL
#define I2CQ_MT_IGNORE_DUPLICATES       0x00000400UL
#define I2CQ_MT_HOVERING                0x00000800UL
#define I2CQ_MT_CONTACT_CNT_ACCURATE    0x00001000UL
#define I2CQ_MT_FORCE_GET_FEATURE       0x00002000UL
#define I2CQ_MT_FIX_CONST_CONTACT_ID    0x00004000UL
#define I2CQ_MT_TOUCH_SIZE_SCALING      0x00008000UL
#define I2CQ_MT_STICKY_FINGERS          0x00010000UL
#define I2CQ_MT_ASUS_CUSTOM_UP          0x00020000UL
#define I2CQ_MT_WIN8_PTP_BUTTONS        0x00040000UL
#define I2CQ_MT_SEPARATE_APP_REPORT     0x00080000UL
#define I2CQ_MT_FORCE_MULTI_INPUT       0x00100000UL
#define I2CQ_MT_DISABLE_WAKEUP          0x00200000UL
#define I2CQ_MT_ORIENTATION_INVERT      0x00400000UL

/* the MT_CLS_* values of the I2C rows */
#define I2CQ_CLS_DEFAULT                        0x0001
#define I2CQ_CLS_NSMU                           0x000a
#define I2CQ_CLS_WIN_8                          0x0012
#define I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT        0x0015
#define I2CQ_CLS_WIN_8_NO_STICKY_FINGERS        0x0017
#define I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU   0x0018
#define I2CQ_CLS_LG                             0x010a
#define I2CQ_CLS_VTL                            0x0110
#define I2CQ_CLS_GOOGLE                         0x0111
#define I2CQ_CLS_RAZER_BLADE_STEALTH            0x0112
#define I2CQ_CLS_SIS                            0x0457

/* HID groups (HID_GROUP_*: the meaning, not the Linux values) */
#define I2CQ_GROUP_ANY          0
#define I2CQ_GROUP_GENERIC      1
#define I2CQ_GROUP_MULTITOUCH   2
#define I2CQ_GROUP_MT_WIN_8     3
#define I2CQ_GROUP_WACOM        4

/* The group of a report descriptor (hid_scan_report, the parts that set the multitouch, Win 8
   and Wacom groups). *complete (may be NULL) is 0 when a main item had more local usage entries
   than the scan keeps; its class rows are then not applied (record 0031, section 9.1). */
int i2cq_hid_group(const tw_u8 *rd, tw_u32 n, tw_u16 vid, int *complete);
/* The class of the first matching I2C row of mt_devices (hid_match_id), 0 none; *quirks its
   mt_classes bits (0 none). group is the device's, never I2CQ_GROUP_ANY. */
int i2cq_mt_class(tw_u16 vid, tw_u16 pid, int group, tw_u32 *quirks);
/* the MT_QUIRK_* bits of a class, 0 unknown */
tw_u32 i2cq_mt_class_quirks(int cls);

/* mt_report_fixup: the GT7868Q report descriptor fix. 1 applied, 0 not this device, -1 this
   device but the byte is not the one expected (or the descriptor is too short). */
int i2cq_rdesc_fixup(tw_u16 vid, tw_u16 pid, tw_u8 *rd, tw_u32 n);

/* the exact ASCII comparison the tables use (no C library) */
int i2cq_streq(const char *a, const char *b);

#endif
