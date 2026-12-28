/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef HID_COEXIST_H
#define HID_COEXIST_H

#include "platfloor.h"
#include "rdchdiag.h"
#include "winapi.h"

/* Record 0007, section 14. The pinned platform owes this capability.
 * Version 0122h defines bit 4; a clear bit in an earlier word proves nothing. */
#ifndef PLAT_CAP_INTREE_I2C
#define PLAT_CAP_INTREE_I2C 0x00000010UL
#endif
#define HID_PLAT_VALID_MIN_VERSION PLATFLOOR_MARKER
#define HID_PLAT_INTREE_I2C_MIN_VERSION PLATFLOOR_BIT4

enum hid_function { HID_PS2, HID_SMBUS, HID_TOUCHPAD, HID_I2C, HID_FUNCTIONS };

#define HID_SETTING_TEXT "switched off by a setting"
#define HID_FOREIGN_MOUSE_LINE \
    "vxd: mouse.drv in SYSTEM.INI is another driver; RDCHID serves no pointer\n"

struct hid_ddb {
    const char *name;             /* eight bytes, NULL for no DDB */
    rdch_u32 service_count;
    const rdch_u32 *services;
};

struct hid_coexist_facts {
    int plat_present, plat_valid, legacy;
    int foreign_mouse, plat_named;
    rdch_u32 version, caps;
    rdch_u32 opts;
    unsigned opts2, settings_off;
    int plat_ps2_loader, foreign_ps2_loader, plat_smbus_loader;
};

enum hid_i2c_hold {
    HID_I2C_HOLD_NONE, HID_I2C_HOLD_INPUT, HID_I2C_HOLD_NO_BUS,
    HID_I2C_HOLD_OLD, HID_I2C_HOLD_CLIENT
};

struct hid_refusal {
    unsigned reason, detail, detail2;
    const char *line;
    enum hid_i2c_hold hold;
};

int hid_legacy_driver_matches(const char *name);
int hid_is_plat(const struct hid_ddb *ddb);
int hid_plat_caps_valid(const struct hid_coexist_facts *facts);
int hid_plat_carries_input(const struct hid_coexist_facts *facts);
int hid_plat_drives_ps2(const struct hid_coexist_facts *facts);
enum hid_i2c_hold hid_plat_i2c_hold(const struct hid_coexist_facts *facts);
void hid_coexist_decide(const struct hid_coexist_facts *facts,
                       struct hid_refusal out[HID_FUNCTIONS]);
struct hid_refusal hid_coexist_bus_header(unsigned version, unsigned size,
                                         unsigned need_version, unsigned need_size);

/* Used by the RDCHID build after the VxD gathers the facts. */
int hid_coexist_allowed(enum hid_function function);
int hid_coexist_refresh(void);
int hid_ps2_port_taken(void);
int hid_ps2_claim_allowed(void);
int hid_ps2_refresh(void);

#endif
