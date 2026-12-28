/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "coexist.h"
#include "i2cif.h"

static unsigned checks, fails;
static const rdch_u32 table[] = { 1, 2 };
static const rdch_u32 missing_bus[] = { 1, 0 };
static const char *const switches[] = { "/NOPS2 /NOKBC", "/NOSMB", "/NOTP" };

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    } else printf("PASS %s\n", what);
}

static void expected(const struct hid_coexist_facts *facts, const char *what,
                     unsigned ps2, unsigned smb, unsigned tp, unsigned i2c)
{
    struct hid_refusal out[HID_FUNCTIONS];
    hid_coexist_decide(facts, out);
    check(out[HID_PS2].reason == ps2 && out[HID_SMBUS].reason == smb &&
          out[HID_TOUCHPAD].reason == tp && out[HID_I2C].reason == i2c, what);
}

static void expected_i2c_hold(const struct hid_coexist_facts *facts,
                              const char *line, const char *what)
{
    struct hid_refusal out[HID_FUNCTIONS];
    hid_coexist_decide(facts, out);
    check(out[HID_I2C].reason == RDCH_REASON_PLATFORM_INPUT_ACTIVE &&
          out[HID_I2C].detail == RDCH_FN_I2CHID &&
          out[HID_I2C].line && !strcmp(out[HID_I2C].line, line), what);
}

int main(void)
{
    struct hid_coexist_facts f;
    struct hid_ddb plat;
    struct hid_refusal out[HID_FUNCTIONS], bus;
    const unsigned version = I2C_IF_VERSION, size = sizeof(struct i2c_bus_if);
    const char *version_log =
        "i2c: the platform's I2C interface is version %u; this driver reads version %u\n";
    unsigned i;
    memset(&f, 0, sizeof(f));
    expected(&f, "absent PLAT", 0, 0, 0, 10);
    f.plat_present = 1;
    plat.name = "STRANGER";
    plat.service_count = 2;
    plat.services = table;
    check(!hid_is_plat(&plat), "unrelated id cannot be called");
    expected(&f, "unrelated id treated as an unsplit platform", 3, 3, 3, 3);
    plat.name = "PLAT    ";
    plat.service_count = 0;
    check(!hid_is_plat(&plat), "pre-Stage-0 DDB cannot be called");
    expected(&f, "pre-Stage-0 platform carries input", 3, 3, 3, 3);
    plat.service_count = 2;
    plat.services = NULL;
    check(!hid_is_plat(&plat), "missing service table cannot be called");
    plat.services = missing_bus;
    check(!hid_is_plat(&plat), "missing bus service entry cannot be called");
    plat.services = table;
    f.plat_valid = hid_is_plat(&plat);
    check(f.plat_valid, "ready platform DDB");
    f.version = 0x0120;
    f.caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    expected(&f, "old EAX overrides ECX", 3, 3, 3, 3);
    f.version++;
    f.caps = PLAT_CAP_BUS;
    expected(&f, "ECX lacks marker", 3, 3, 3, 3);
    f.caps = PLAT_CAP_VALID | PLAT_CAP_INPUT | PLAT_CAP_BUS;
    hid_coexist_decide(&f, out);
    for (i = 0; i < sizeof(switches) / sizeof(switches[0]); i++)
        check(out[i].line && strstr(out[i].line, switches[i]), "missing switch log");
    f.opts2 = OPT2_NOPS2;
    expected(&f, "PS/2 needs NOKBC as well as NOPS2", 3, 3, 3, 3);
    f.opts2 = 0;
    f.opts = OPT_NOKBC;
    expected(&f, "PS/2 needs NOPS2 as well as NOKBC", 3, 3, 3, 3);
    f.opts2 = OPT2_NOPS2;
    expected(&f, "both PS/2 switches", 0, 3, 3, 3);
    f.opts2 |= OPT2_NOSMB;
    expected(&f, "SMBus switch", 0, 0, 3, 3);
    f.opts2 |= OPT2_NOTP;
    expected(&f, "all switches", 0, 0, 0, 3);
    f.plat_ps2_loader = 1;
    expected(&f, "PS/2 devnode taken back", 3, 0, 0, 3);
    f.plat_ps2_loader = 0;
    f.plat_smbus_loader = 1;
    expected(&f, "SMBus devnode still held by PLAT", 0, 2, 0, 3);
    f.plat_smbus_loader = 0;
    f.caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    f.opts = f.opts2 = 0;
    expected(&f, "Step A with no defined client bit", 0, 0, 0, 3);
    f.caps |= PLAT_CAP_INTREE_I2C;
    expected_i2c_hold(&f,
        "i2c: the platform is too old to say whether it runs its own I2C client\n",
        "old PLAT cannot report an I2C client even with bit 4 set");
    f.version = HID_PLAT_INTREE_I2C_MIN_VERSION;
    expected(&f, "Step A reports its client", 0, 0, 0, 3);
    expected_i2c_hold(&f, "i2c: the platform still runs its own I2C client\n",
                      "bus export and bit 4 identify the platform client");
    f.caps &= ~PLAT_CAP_INTREE_I2C;
    expected(&f, "bus exported and no platform client", 0, 0, 0, 0);
    f.caps &= ~PLAT_CAP_BUS;
    expected(&f, "platform without bus export", 0, 0, 0, 3);
    f.caps |= PLAT_CAP_INTREE_I2C;
    expected_i2c_hold(&f, "i2c: the platform does not offer its I2C interface\n",
                      "missing bus export holds even with bit 4 set");
    f.caps = PLAT_CAP_BUS | PLAT_CAP_INTREE_I2C;
    expected_i2c_hold(&f, "i2c: the platform does not offer its I2C interface\n",
                      "no capability marker means no usable bus export");
    f.caps = PLAT_CAP_VALID | PLAT_CAP_BUS | PLAT_CAP_INPUT;
    expected_i2c_hold(&f, "i2c: the platform's input driver is active\n",
                      "bit 0 alone identifies the platform input driver");
    f.caps = PLAT_CAP_VALID;
    f.legacy = hid_legacy_driver_matches("WINUSB X");
    expected(&f, "wrong WINUSB name", 0, 0, 0, 3);
    f.legacy = hid_legacy_driver_matches("WINUSB  ");
    expected(&f, "WINUSB takes precedence", 2, 2, 2, 2);

    f.legacy = 0;
    f.caps = PLAT_CAP_VALID | PLAT_CAP_BUS;
    expected(&f, "unknown mouse driver keeps existing decision", 0, 0, 0, 0);
    f.foreign_mouse = 1;
    expected(&f, "foreign mouse driver refuses every pointer function", 2, 2, 2, 2);
    hid_coexist_decide(&f, out);
    check(out[HID_I2C].line &&
          !strcmp(out[HID_I2C].line,
                  "vxd: mouse.drv in SYSTEM.INI is another driver; RDCHID serves no pointer\n") &&
          out[HID_PS2].line == out[HID_I2C].line &&
          out[HID_TOUCHPAD].line == out[HID_I2C].line &&
          out[HID_SMBUS].line == out[HID_I2C].line, "foreign mouse shares one diagnostic");
    f.legacy = hid_legacy_driver_matches("WINUSB  ");
    hid_coexist_decide(&f, out);
    check(out[HID_I2C].reason == 2 && !out[HID_I2C].line && !out[HID_PS2].line,
          "WINUSB precedes the foreign mouse decision");

    f.settings_off = (1U << HID_PS2) | (1U << HID_I2C);
    hid_coexist_decide(&f, out);
    check(out[HID_PS2].reason == 1 && out[HID_PS2].detail == RDCH_VALUE_PS2 &&
          out[HID_PS2].line && !strcmp(out[HID_PS2].line, "ps2: " HID_SETTING_TEXT "\n") &&
          out[HID_I2C].reason == 1 && out[HID_SMBUS].reason == 2,
          "settings take precedence over WINUSB");
    f.legacy = 0;
    hid_coexist_decide(&f, out);
    check(out[HID_I2C].reason == 1 && out[HID_I2C].detail == RDCH_VALUE_I2C_HID &&
          out[HID_I2C].line && !strcmp(out[HID_I2C].line, "i2c: " HID_SETTING_TEXT "\n") &&
          out[HID_PS2].reason == 1 && out[HID_TOUCHPAD].reason == 2,
          "settings take precedence over a foreign mouse");

    bus = hid_coexist_bus_header(version - 1, size, version, size);
    check(bus.reason == 11 && bus.detail == version - 1 && bus.detail2 == version &&
          bus.line && !strcmp(bus.line, version_log), "earlier bus table version");
    bus = hid_coexist_bus_header(version + 1, size - 1, version, size);
    check(bus.reason == 11 && bus.detail == version + 1 && bus.detail2 == version,
          "shorter bus table");
    bus = hid_coexist_bus_header(version + 1, size, version, size);
    check(bus.reason == 11 && bus.detail == version + 1 && bus.detail2 == version &&
          bus.line && !strcmp(bus.line, version_log), "newer bus table version");
    bus = hid_coexist_bus_header(version, size - 1, version, size);
    check(bus.reason == 11, "matching version with shorter table");
    bus = hid_coexist_bus_header(version, size, version, size);
    check(!bus.reason && !bus.line, "matching complete bus table");
    printf("RDCHID coexistence: %u checks, %u failed\n", checks, fails);
    return fails != 0;
}
