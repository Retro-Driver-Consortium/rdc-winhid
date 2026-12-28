/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "coexist.h"

static int ddb_name_is(const char *name, const char *expected)
{
    unsigned i;
    if (!name) return 0;
    for (i = 0; i < 8; i++)
        if (name[i] != expected[i]) return 0;
    return 1;
}

int hid_legacy_driver_matches(const char *name)
{
    return ddb_name_is(name, "WINUSB  ");
}

int hid_is_plat(const struct hid_ddb *ddb)
{
    return ddb_name_is(ddb->name, "PLAT    ") &&
           ddb->service_count >= 2 && ddb->services && ddb->services[0] && ddb->services[1];
}

int hid_plat_caps_valid(const struct hid_coexist_facts *facts)
{
    return facts->plat_valid && facts->version >= HID_PLAT_VALID_MIN_VERSION &&
           (facts->caps & PLAT_CAP_VALID);
}

int hid_plat_carries_input(const struct hid_coexist_facts *facts)
{
    return facts->plat_present &&
           (!hid_plat_caps_valid(facts) || (facts->caps & PLAT_CAP_INPUT));
}

int hid_plat_drives_ps2(const struct hid_coexist_facts *facts)
{
    return hid_plat_carries_input(facts) &&
           (!(facts->opts2 & OPT2_NOPS2) || !(facts->opts & OPT_NOKBC));
}

enum hid_i2c_hold hid_plat_i2c_hold(const struct hid_coexist_facts *facts)
{
    if (facts->version < HID_PLAT_INTREE_I2C_MIN_VERSION) return HID_I2C_HOLD_OLD;
    if (!hid_plat_caps_valid(facts) || !(facts->caps & PLAT_CAP_BUS)) return HID_I2C_HOLD_NO_BUS;
    if (facts->caps & PLAT_CAP_INTREE_I2C) return HID_I2C_HOLD_CLIENT;
    if (hid_plat_carries_input(facts)) return HID_I2C_HOLD_INPUT;
    return HID_I2C_HOLD_NONE;
}

static void refuse(struct hid_refusal *out, unsigned reason, unsigned detail,
                   const char *line)
{
    out->reason = reason;
    out->detail = detail;
    out->line = line;
}

#define INPUT_LOG "vxd: the platform's input driver serves "
#define OPTIONS_LOG "; set "
#define OPTIONS_END " on its Options line\n"

void hid_coexist_decide(const struct hid_coexist_facts *facts,
                       struct hid_refusal out[HID_FUNCTIONS])
{
    unsigned i;
    int input;
    static const char *const i2c_lines[] = {
        0,
        "i2c: the platform's input driver is active\n",
        "i2c: the platform does not offer its I2C interface\n",
        "i2c: the platform is too old to say whether it runs its own I2C client\n",
        "i2c: the platform still runs its own I2C client\n"
    };
    static const unsigned setting_code[HID_FUNCTIONS] = {
        RDCH_VALUE_PS2, RDCH_VALUE_SMBUS, RDCH_VALUE_PS2_TOUCHPAD, RDCH_VALUE_I2C_HID
    };
    static const char *const setting_line[HID_FUNCTIONS] = {
        "ps2: " HID_SETTING_TEXT "\n", "smb: " HID_SETTING_TEXT "\n",
        "vxd: touch pad: " HID_SETTING_TEXT "\n", "i2c: " HID_SETTING_TEXT "\n"
    };
    enum hid_i2c_hold hold;
    static const struct hid_refusal allowed = { 0, 0, 0, 0, HID_I2C_HOLD_NONE };

    for (i = 0; i < HID_FUNCTIONS; i++) out[i] = allowed;
    if (facts->legacy || facts->foreign_mouse) {
        for (i = 0; i < HID_FUNCTIONS; i++)
            refuse(&out[i], RDCH_REASON_OTHER_DRIVER, 0,
                   facts->legacy ? 0 : HID_FOREIGN_MOUSE_LINE);
        goto settings;
    }

    input = hid_plat_carries_input(facts);

    if (facts->plat_ps2_loader)
        refuse(&out[HID_PS2], RDCH_REASON_PLATFORM_INPUT_ACTIVE, RDCH_FN_PS2,
               "vxd: the platform's driver took the PS/2 mouse back\n");
    else if (facts->foreign_ps2_loader)
        refuse(&out[HID_PS2], RDCH_REASON_OTHER_DRIVER, 0, 0);
    else if (hid_plat_drives_ps2(facts))
        refuse(&out[HID_PS2], RDCH_REASON_PLATFORM_INPUT_ACTIVE, RDCH_FN_PS2,
               INPUT_LOG "the PS/2 mouse port" OPTIONS_LOG "/NOPS2 /NOKBC" OPTIONS_END);
    if (facts->plat_smbus_loader)
        refuse(&out[HID_SMBUS], RDCH_REASON_OTHER_DRIVER, 0, 0);
    else if (input && !(facts->opts2 & OPT2_NOSMB))
        refuse(&out[HID_SMBUS], RDCH_REASON_PLATFORM_INPUT_ACTIVE, RDCH_FN_SMBUS,
               INPUT_LOG "the SMBus touch pad" OPTIONS_LOG "/NOSMB" OPTIONS_END);
    if (input && !(facts->opts2 & OPT2_NOTP))
        refuse(&out[HID_TOUCHPAD], RDCH_REASON_PLATFORM_INPUT_ACTIVE, RDCH_FN_TOUCHPAD,
               INPUT_LOG "the touch pad" OPTIONS_LOG "/NOTP" OPTIONS_END);

    if (!facts->plat_present)
        refuse(&out[HID_I2C], RDCH_REASON_PLATFORM_ABSENT, 0,
               "i2c: the platform's I2C driver is not running\n");
    else {
        hold = hid_plat_i2c_hold(facts);
        if (hold != HID_I2C_HOLD_NONE) {
            refuse(&out[HID_I2C], RDCH_REASON_PLATFORM_INPUT_ACTIVE, RDCH_FN_I2CHID, i2c_lines[hold]);
            out[HID_I2C].hold = hold;
        }
    }
settings:
    for (i = 0; i < HID_FUNCTIONS; ++i) {
        if (!(facts->settings_off & (1U << i))) continue;
        out[i] = allowed;
        refuse(&out[i], RDCH_REASON_SETTING, setting_code[i], setting_line[i]);
    }
}

struct hid_refusal hid_coexist_bus_header(unsigned version, unsigned size,
                                         unsigned need_version, unsigned need_size)
{
    struct hid_refusal out = { 0, 0, 0, 0, HID_I2C_HOLD_NONE };

    if (version != need_version || size < need_size) {
        refuse(&out, RDCH_REASON_PLATFORM_TOO_OLD, version,
               "i2c: the platform's I2C interface is version %u; this driver reads version %u\n");
        out.detail2 = need_version;
    }
    return out;
}
