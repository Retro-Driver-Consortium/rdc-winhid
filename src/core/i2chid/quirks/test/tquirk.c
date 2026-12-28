/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tquirk.c - host tests of the I2C route quirks (i2cquirk.c, record 0031): the quirk lookup and
 * its plan, the input length classification, the Device Tree power programs, the ACPI route
 * choice, the DMI row, the hid-multitouch I2C rows, the group scan and the GT7868Q fix. The
 * expected values are written from the Linux v6.12 tables and functions the file follows.
 */
#include <stdio.h>
#include <string.h>
#include "../i2cquirk.h"

static int passes, fails;

static void check(int ok, const char *name, int line)
{
    if (ok) {
        passes++;
        printf("PASS %s\n", name);
    } else {
        fails++;
        printf("FAIL %s (line %d)\n", name, line);
    }
}
#define CHECK(c, name) check((c) ? 1 : 0, name, __LINE__)

static void test_lookup(void)
{
    static const struct i2cq_row later[] = {
        { 0x1111, I2CQ_ANY, I2CQ_BOGUS_IRQ },
        { 0x1111, 0x2222, I2CQ_BAD_INPUT_SIZE },
        { 0x1111, I2CQ_ANY, I2CQ_RESET_ON_RESUME }
    };
    int n = 0;

    CHECK(i2cq_rows(&n) != NULL && n == 9, "quirk table rows");
    CHECK(i2cq_lookup(0x0911, 0x5288) == I2CQ_NO_IRQ_AFTER_RESET, "quirk hantick");
    CHECK(i2cq_lookup(0x103C, 0x184F) == I2CQ_NO_IRQ_AFTER_RESET, "quirk ite voyo");
    CHECK(i2cq_lookup(0x2386, 0x3118) == I2CQ_NO_IRQ_AFTER_RESET, "quirk raydium");
    CHECK(i2cq_lookup(0x2386, 0x4B33) == 0, "quirk raydium other product");
    CHECK(i2cq_lookup(0x044E, 0x1234) == I2CQ_RESET_ON_RESUME, "quirk alps any product");
    CHECK(i2cq_lookup(0x06CB, 0x7A13) == I2CQ_RESET_ON_RESUME, "quirk syna2393");
    CHECK(i2cq_lookup(0x06CB, 0x7A14) == 0, "quirk synaptics other product");
    CHECK(i2cq_lookup(0x048D, 0x837A) == I2CQ_BAD_INPUT_SIZE, "quirk legion");
    CHECK(i2cq_lookup(0x0488, 0x1063) == I2CQ_NO_SLEEP_ON_SUSPEND, "quirk cirque");
    CHECK(i2cq_lookup(0x04F3, 0x2D4A) == (I2CQ_NO_WAKEUP_AFTER_RESET | I2CQ_BOGUS_IRQ), "quirk elan any product");
    CHECK(i2cq_lookup(0x27C6, 0x0D42) == I2CQ_DELAY_WAKEUP_AFTER_RESUME, "quirk goodix 0d42");
    CHECK(i2cq_lookup(0x27C6, 0x01E8) == 0, "quirk goodix other product");
    CHECK(i2cq_lookup(0x0000, 0x0000) == 0, "quirk vid 0 matches nothing");
    /* the last matching row wins, as i2c_hid_lookup_quirk has no break */
    CHECK(i2cq_lookup_in(later, 3, 0x1111, 0x2222) == I2CQ_RESET_ON_RESUME, "quirk last row wins");
    CHECK(i2cq_lookup_in(later, 2, 0x1111, 0x2222) == I2CQ_BAD_INPUT_SIZE, "quirk later exact row");
    CHECK(i2cq_lookup_in(later, 2, 0x1111, 0x3333) == I2CQ_BOGUS_IRQ, "quirk any row");
    CHECK(i2cq_lookup_in(NULL, 3, 0x1111, 0x2222) == 0, "quirk null table");
}

static void test_plan(void)
{
    struct i2cq_plan p;

    i2cq_plan_of(0, &p);
    CHECK(p.power_on_ms == 60 && p.reset_wait_ack == 1 && p.reset_ms == 1000 &&
          p.power_on_after_reset == 1 && p.start_reset_tries == 4 && p.start_reset_retry_ms == 1000 &&
          p.sleep_on_suspend == 1 && p.resume_delay_ms == 0 && p.reset_on_resume == 0, "plan default");
    i2cq_plan_of(I2CQ_NO_IRQ_AFTER_RESET, &p);
    CHECK(p.reset_wait_ack == 0 && p.reset_ms == 100 && p.power_on_after_reset == 1, "plan no irq after reset");
    i2cq_plan_of(i2cq_lookup(0x04F3, 0x0001), &p);
    CHECK(p.power_on_after_reset == 0 && p.reset_wait_ack == 1, "plan elan no wakeup after reset");
    i2cq_plan_of(I2CQ_NO_SLEEP_ON_SUSPEND, &p);
    CHECK(p.sleep_on_suspend == 0, "plan no sleep on suspend");
    i2cq_plan_of(I2CQ_DELAY_WAKEUP_AFTER_RESUME, &p);
    CHECK(p.resume_delay_ms == 1500 && p.reset_on_resume == 0, "plan delay wakeup");
    i2cq_plan_of(I2CQ_RESET_ON_RESUME, &p);
    CHECK(p.reset_on_resume == 1 && p.resume_delay_ms == 0, "plan reset on resume");
    i2cq_plan_of(0, NULL);
    CHECK(1, "plan null");
}

static void test_input(void)
{
    tw_u8 b[32];
    tw_u16 len = 99;

    memset(b, 0xAA, sizeof(b));
    b[0] = 0; b[1] = 0;
    CHECK(i2cq_input(0, b, 30, 30, 1, &len) == I2CQ_IN_RESET_DONE && len == 0, "input reset done");
    CHECK(i2cq_input(0, b, 30, 30, 0, &len) == I2CQ_IN_EMPTY, "input empty poll");
    b[0] = 0xFF; b[1] = 0xFF;
    CHECK(i2cq_input(I2CQ_BOGUS_IRQ, b, 30, 30, 0, &len) == I2CQ_IN_BOGUS, "input bogus ffff");
    CHECK(i2cq_input(0, b, 30, 30, 0, &len) == I2CQ_IN_BOGUS, "input ffff without the flag");
    CHECK(i2cq_input(I2CQ_BAD_INPUT_SIZE, b, 30, 30, 0, &len) == I2CQ_IN_BOGUS && len == 0,
          "input ffff never clamped");
    b[0] = 31; b[1] = 0;
    CHECK(i2cq_input(0, b, 30, 30, 0, &len) == I2CQ_IN_BAD, "input oversized");
    CHECK(i2cq_input(I2CQ_BAD_INPUT_SIZE, b, 30, 30, 0, &len) == I2CQ_IN_REPORT && len == 30,
          "input oversized clamped");
    b[0] = 1; b[1] = 0;
    CHECK(i2cq_input(0, b, 30, 30, 0, &len) == I2CQ_IN_BAD, "input undersized");
    CHECK(i2cq_input(I2CQ_BAD_INPUT_SIZE, b, 30, 30, 0, &len) == I2CQ_IN_BAD && len == 0,
          "input undersized never clamped");
    b[0] = 30; b[1] = 0;
    CHECK(i2cq_input(0, b, 30, 30, 0, &len) == I2CQ_IN_REPORT && len == 30, "input full report");
    b[0] = 2; b[1] = 0;
    CHECK(i2cq_input(0, b, 30, 30, 0, &len) == I2CQ_IN_BAD, "input length field only");
    b[0] = 3; b[1] = 0;
    CHECK(i2cq_input(0, b, 30, 30, 0, &len) == I2CQ_IN_REPORT && len == 3, "input one report byte");
    /* the clamp is to the read budget, not to wMaxInputLength */
    b[0] = 40; b[1] = 0;
    CHECK(i2cq_input(I2CQ_BAD_INPUT_SIZE, b, 20, 20, 0, &len) == I2CQ_IN_REPORT && len == 20,
          "input clamped to the read budget");
    b[0] = 0x0C; b[1] = 0x01;
    CHECK(i2cq_input(I2CQ_BAD_INPUT_SIZE, b, 300, 300, 0, &len) == I2CQ_IN_REPORT && len == 0x010C,
          "input little-endian length");
    b[0] = 10; b[1] = 0;
    CHECK(i2cq_input(0, b, 29, 30, 0, &len) == I2CQ_IN_SHORT_READ && len == 0, "input short read");
    CHECK(i2cq_input(0, b, 1, 1, 0, &len) == I2CQ_IN_SHORT_READ, "input one byte read");
    CHECK(i2cq_input(0, NULL, 30, 30, 0, &len) == I2CQ_IN_SHORT_READ, "input null");
    /* a zero length is never bogus, even with the flag */
    b[0] = 0; b[1] = 0;
    CHECK(i2cq_input(I2CQ_BOGUS_IRQ | I2CQ_BAD_INPUT_SIZE, b, 30, 30, 0, &len) == I2CQ_IN_EMPTY,
          "input zero length before the flags");
}

static int has(const struct i2cs_step *s, int n, tw_u8 op, tw_u8 value, tw_u16 len)
{
    int i;
    for (i = 0; i < n; i++)
        if (s[i].op == op && s[i].value == value && s[i].len == len) return i;
    return -1;
}

static void test_of_power(void)
{
    struct i2cs_step s[12];
    const struct i2cq_of_power *t;
    int n, rows = 0;

    CHECK(i2cq_of_rows(&rows) != NULL && rows == 5, "of rows");
    t = i2cq_of_find("elan,ekth6915");
    CHECK(t && t->post_power_ms == 1 && t->post_reset_on_ms == 300 && t->desc_reg == 1 && t->main_supply,
          "of ekth6915 data");
    n = i2cq_of_power_up(t, 0, s, 12);
    CHECK(n == 6 && s[0].op == I2CS_RESET_ASSERT && (s[0].flags & I2CS_F_IF_RESET) &&
          s[1].op == I2CS_SUPPLY_ON && s[1].value == I2CQ_SUPPLY_MAIN &&
          s[2].op == I2CS_SUPPLY_ON && s[2].value == I2CQ_SUPPLY_IO &&
          s[3].op == I2CS_WAIT && s[3].len == 1 && s[4].op == I2CS_RESET_RELEASE &&
          s[5].op == I2CS_WAIT && s[5].len == 300 && s[6].op == I2CS_END, "of ekth6915 power up");
    n = i2cq_of_power_down(t, 0, s, 12);
    CHECK(n == 3 && s[0].op == I2CS_RESET_ASSERT && s[1].op == I2CS_SUPPLY_OFF && s[1].value == I2CQ_SUPPLY_IO &&
          s[2].op == I2CS_SUPPLY_OFF && s[2].value == I2CQ_SUPPLY_MAIN, "of ekth6915 power down");
    n = i2cq_of_power_down(t, 1, s, 12);
    CHECK(n == 2 && has(s, n, I2CS_RESET_ASSERT, 0, 0) < 0, "of elan no reset on power off");
    t = i2cq_of_find("elan,ekth6a12nay");
    n = i2cq_of_power_up(t, 0, s, 12);
    CHECK(t && n == 6 && s[3].len == 10 && s[5].len == 300, "of ekth6a12nay power up");
    t = i2cq_of_find("ilitek,ili9882t");
    n = i2cq_of_power_up(t, 0, s, 12);
    CHECK(t && n == 5 && has(s, n, I2CS_SUPPLY_ON, I2CQ_SUPPLY_MAIN, 0) < 0 && s[4].len == 200,
          "of ili9882t panel follower");
    n = i2cq_of_power_down(t, 0, s, 12);
    CHECK(n == 3 && s[0].op == I2CS_RESET_ASSERT && s[1].op == I2CS_WAIT && s[1].len == 65 &&
          s[2].op == I2CS_SUPPLY_OFF && s[2].value == I2CQ_SUPPLY_IO, "of ili9882t power down");
    t = i2cq_of_find("ilitek,ili2901");
    n = i2cq_of_power_up(t, 0, s, 12);
    CHECK(t && n == 6 && s[3].len == 10 && s[5].len == 100, "of ili2901 power up");
    t = i2cq_of_find("goodix,gt7375p");
    n = i2cq_of_power_up(t, 0, s, 12);
    CHECK(t && n == 5 && s[0].op == I2CS_SUPPLY_ON && s[0].value == I2CQ_SUPPLY_MAIN &&
          s[1].value == I2CQ_SUPPLY_IO && s[2].len == 10 && s[3].op == I2CS_RESET_RELEASE && s[4].len == 180,
          "of gt7375p power up");
    n = i2cq_of_power_up(t, 1, s, 12);
    CHECK(n == 6 && s[0].op == I2CS_RESET_ASSERT, "of gt7375p no reset during suspend up");
    n = i2cq_of_power_down(t, 1, s, 12);
    CHECK(n == 2 && s[0].op == I2CS_SUPPLY_OFF, "of gt7375p no reset during suspend down");
    n = i2cq_of_power_down(t, 0, s, 12);
    CHECK(n == 3 && s[0].op == I2CS_RESET_ASSERT, "of gt7375p power down");
    CHECK(i2cq_of_power_up(t, 0, s, 4) == -1, "of program too long");
    CHECK(i2cq_of_power_up(t, 0, s, 5) == 5, "of program exact fit");
    CHECK(i2cq_of_find("elan,ekth3500") == NULL && i2cq_of_find(NULL) == NULL, "of unknown compatible");
    CHECK(i2cq_of_power_up(NULL, 0, s, 12) == -1, "of null row");
}

static void test_acpi(void)
{
    const char *hid[] = { "PNP0C50" };
    const char *acpi[] = { "ACPI0C50" };
    const char *cid_hid[] = { "ATML1000", "PNP0C50" };
    const char *chipone[] = { "CHPN0001", "PNP0C50" };
    const char *idea[] = { "IDEA5002", "PNP0C50" };
    const char *elan[] = { "ELAN0001" };
    const char *elan_hid[] = { "ELAN0001", "PNP0C50" };
    const char *gdix1[] = { "GDIX1001" };
    const char *gdix2[] = { "GDIX1002" };
    const char *gdx[] = { "GDX9110" };
    const char *gdix_cid[] = { "XXXX0000", "GDIX1001" };
    const char *lower[] = { "pnp0c50" };
    const char *none[] = { "INT33C2" };
    const char *holes[] = { NULL, "", "PNP0C50" };

    CHECK(i2cq_acpi_route(hid, 1, I2CQ_DSM_OK) == I2CQ_ROUTE_HID, "acpi pnp0c50");
    CHECK(i2cq_acpi_route(acpi, 1, I2CQ_DSM_OK) == I2CQ_ROUTE_HID, "acpi acpi0c50");
    CHECK(i2cq_acpi_route(cid_hid, 2, I2CQ_DSM_OK) == I2CQ_ROUTE_HID, "acpi hid by cid");
    CHECK(i2cq_acpi_route(hid, 1, I2CQ_DSM_ABSENT) == I2CQ_ROUTE_HID_NO_DSM, "acpi no dsm fallback");
    CHECK(i2cq_acpi_route(chipone, 2, I2CQ_DSM_OK) == I2CQ_ROUTE_IGNORED, "acpi chipone ignored");
    CHECK(i2cq_acpi_route(idea, 2, I2CQ_DSM_FAILED) == I2CQ_ROUTE_IGNORED, "acpi idea5002 ignored");
    CHECK(i2cq_acpi_ignored(chipone, 1) && !i2cq_acpi_ignored(hid, 1), "acpi ignore list");
    CHECK(i2cq_acpi_route(elan, 1, I2CQ_DSM_ABSENT) == I2CQ_ROUTE_ELANTS, "acpi elan0001");
    CHECK(i2cq_acpi_route(elan, 1, I2CQ_DSM_OK) == I2CQ_ROUTE_ELANTS, "acpi elan0001 not hid with dsm");
    /* elants_acpi_is_hid_device: a HID compatible node with the _DSM integer is i2c-hid's */
    CHECK(i2cq_acpi_route(elan_hid, 2, I2CQ_DSM_OK) == I2CQ_ROUTE_HID, "acpi elan hid with dsm");
    CHECK(i2cq_acpi_route(elan_hid, 2, I2CQ_DSM_ABSENT) == I2CQ_ROUTE_ELANTS, "acpi elan hid without dsm");
    CHECK(i2cq_acpi_route(gdix1, 1, I2CQ_DSM_ABSENT) == I2CQ_ROUTE_GOODIX, "acpi gdix1001");
    CHECK(i2cq_acpi_route(gdix2, 1, I2CQ_DSM_FAILED) == I2CQ_ROUTE_GOODIX, "acpi gdix1002");
    CHECK(i2cq_acpi_route(gdx, 1, I2CQ_DSM_ABSENT) == I2CQ_ROUTE_GOODIX, "acpi gdx9110");
    CHECK(i2cq_acpi_route(gdix_cid, 2, I2CQ_DSM_ABSENT) == I2CQ_ROUTE_GOODIX, "acpi goodix by cid");
    CHECK(i2cq_acpi_route(lower, 1, I2CQ_DSM_OK) == I2CQ_ROUTE_NONE, "acpi ids compare exactly");
    CHECK(i2cq_acpi_route(none, 1, I2CQ_DSM_OK) == I2CQ_ROUTE_NONE, "acpi unrelated id");
    CHECK(i2cq_acpi_route(holes, 3, I2CQ_DSM_OK) == I2CQ_ROUTE_HID, "acpi empty ids skipped");
    CHECK(i2cq_acpi_route(NULL, 3, I2CQ_DSM_OK) == I2CQ_ROUTE_NONE, "acpi null ids");
    CHECK(i2cq_acpi_is_hid(cid_hid, 1) == 0, "acpi count limits the ids");
    CHECK(i2cq_acpi_route(hid, 1, I2CQ_DSM_FAILED) == I2CQ_ROUTE_DEFER, "acpi failed dsm defers");
    CHECK(i2cq_acpi_route(hid, 1, I2CQ_DSM_DEFERRED) == I2CQ_ROUTE_DEFER, "acpi pending dsm defers");
    CHECK(i2cq_acpi_route(elan_hid, 2, I2CQ_DSM_DEFERRED) == I2CQ_ROUTE_DEFER, "acpi mixed node waits for dsm");
    CHECK(i2cq_acpi_route(chipone, 2, I2CQ_DSM_DEFERRED) == I2CQ_ROUTE_IGNORED, "acpi ignored node needs no dsm");
}

static void test_dmi(void)
{
    tw_u32 inv = I2CQ_HQ_X_INVERT | I2CQ_HQ_Y_INVERT;
    CHECK(i2cq_dmi_quirks("Dynabook Inc.", "dynabook K50/FR", 0x04F3, 0x2DCD) == inv, "dmi dynabook");
    CHECK(i2cq_dmi_quirks("Dynabook Inc.", "dynabook K50/FR", 0x04F3, 0x2DCE) == 0, "dmi other device");
    CHECK(i2cq_dmi_quirks("Dynabook Inc.", "dynabook K50/FRX", 0x04F3, 0x2DCD) == 0, "dmi exact product");
    CHECK(i2cq_dmi_quirks("Dynabook Inc", "dynabook K50/FR", 0x04F3, 0x2DCD) == 0, "dmi exact vendor");
    CHECK(i2cq_dmi_quirks(NULL, NULL, 0x04F3, 0x2DCD) == 0, "dmi unknown strings");
}

static void test_mt(void)
{
    tw_u32 q = 1;

    CHECK(i2cq_mt_class(0x04F3, 0x313A, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT &&
          (q & I2CQ_MT_FORCE_MULTI_INPUT) && (q & I2CQ_MT_ALWAYS_VALID), "mt elan 313a");
    /* the Elan rows are Win 8 group only: the generic multitouch row takes a multitouch device */
    CHECK(i2cq_mt_class(0x04F3, 0x313A, I2CQ_GROUP_MULTITOUCH, &q) == I2CQ_CLS_DEFAULT &&
          q == (I2CQ_MT_ALWAYS_VALID | I2CQ_MT_CONTACT_CNT_ACCURATE), "mt elan 313a not win 8");
    CHECK(i2cq_mt_class(0x04F3, 0x32AE, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU &&
          (q & I2CQ_MT_NOT_SEEN_MEANS_UP) && !(q & I2CQ_MT_ALWAYS_VALID), "mt elan 32ae nsmu");
    CHECK(i2cq_mt_class(0x27C6, 0x01E0, I2CQ_GROUP_GENERIC, &q) == I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT_NSMU,
          "mt gt7868q any group");
    CHECK(i2cq_mt_class(0x1FD2, 0x7010, I2CQ_GROUP_GENERIC, &q) == I2CQ_CLS_LG &&
          (q & I2CQ_MT_FIX_CONST_CONTACT_ID), "mt lg generic");
    CHECK(i2cq_mt_class(0x1FD2, 0x7010, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_WIN_8, "mt lg win 8 is generic win 8");
    CHECK(i2cq_mt_class(0x347D, 0x7853, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_VTL &&
          (q & I2CQ_MT_FORCE_GET_FEATURE), "mt honor vtl");
    CHECK(i2cq_mt_class(0x06CB, 0x8323, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_RAZER_BLADE_STEALTH &&
          !(q & I2CQ_MT_STICKY_FINGERS), "mt razer");
    CHECK(i2cq_mt_class(0x06CB, 0xCE09, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_WIN_8_FORCE_MULTI_INPUT, "mt synaptics ce09");
    CHECK(i2cq_mt_class(0x0416, 0xC168, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_WIN_8_NO_STICKY_FINGERS &&
          !(q & I2CQ_MT_STICKY_FINGERS), "mt winbond");
    CHECK(i2cq_mt_class(0x18D1, 0x5028, I2CQ_GROUP_GENERIC, &q) == I2CQ_CLS_GOOGLE &&
          (q & I2CQ_MT_SLOT_IS_CONTACTID), "mt google rose");
    CHECK(i2cq_mt_class(0x0457, 0x1234, I2CQ_GROUP_GENERIC, &q) == I2CQ_CLS_SIS &&
          (q & I2CQ_MT_NOT_SEEN_MEANS_UP), "mt sis any product");
    CHECK(i2cq_mt_class(0x1B96, 0x1B05, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_NSMU && q == I2CQ_MT_NOT_SEEN_MEANS_UP,
          "mt ntrig");
    CHECK(i2cq_mt_class(0x1234, 0x5678, I2CQ_GROUP_MULTITOUCH, &q) == I2CQ_CLS_DEFAULT, "mt generic multitouch");
    CHECK(i2cq_mt_class(0x1234, 0x5678, I2CQ_GROUP_MT_WIN_8, &q) == I2CQ_CLS_WIN_8 &&
          (q & I2CQ_MT_STICKY_FINGERS) && (q & I2CQ_MT_WIN8_PTP_BUTTONS), "mt generic win 8");
    CHECK(i2cq_mt_class(0x1234, 0x5678, I2CQ_GROUP_GENERIC, &q) == 0 && q == 0, "mt generic device none");
    CHECK(i2cq_mt_class_quirks(0x7777) == 0, "mt unknown class");
}

/* descriptor pieces */
#define UP(p)       0x05, (p)
#define UPW(lo, hi) 0x06, (lo), (hi)
#define U(u)        0x09, (u)
#define RS(n)       0x75, (n)
#define RC(n)       0x95, (n)
#define RCW(lo, hi) 0x96, (lo), (hi)
#define INPUT(f)    0x81, (f)
#define FEATURE(f)  0xB1, (f)
#define COLL(t)     0xA1, (t)
#define END         0xC0

static void test_group(void)
{
    static const tw_u8 mt[] = { UP(0x0D), U(0x04), COLL(1), U(0x22), COLL(2), U(0x51), RS(8), RC(1),
                                INPUT(2), END, END };
    static const tw_u8 mt_const[] = { UP(0x0D), U(0x04), COLL(1), U(0x51), RS(8), RC(1), INPUT(1), END };
    static const tw_u8 win8[] = { UP(0x0D), U(0x04), COLL(1), U(0x51), RS(8), RC(1), INPUT(2),
                                  UPW(0x00, 0xFF), U(0xC5), RS(8), RCW(0x00, 0x01), FEATURE(2), END };
    static const tw_u8 win8_small[] = { UP(0x0D), U(0x04), COLL(1), U(0x51), RS(8), RC(1), INPUT(2),
                                        UPW(0x00, 0xFF), U(0xC5), RS(8), RC(255), FEATURE(2), END };
    static const tw_u8 win8_c6[] = { UP(0x0D), U(0x51), RS(8), RC(1), INPUT(2),
                                     UPW(0x00, 0xFF), U(0xC6), RS(8), RC(1), FEATURE(2) };
    /* a 4-byte usage keeps its own page; the page after it does not change it */
    static const tw_u8 ext[] = { UP(0x01), 0x0B, 0x51, 0x00, 0x0D, 0x00, RS(8), RC(1), INPUT(2) };
    /* hid_concatenate_last_usage_page: a page given after the usage, before the main item */
    static const tw_u8 late_page[] = { UP(0x01), U(0x51), UP(0x0D), RS(8), RC(1), INPUT(2) };
    /* push and pop restore the report count before the certification feature */
    static const tw_u8 pushpop[] = { UP(0x0D), U(0x51), RS(8), RC(1), INPUT(2), RCW(0x00, 0x01),
                                     0xA4, RC(3), 0xB4, UPW(0x00, 0xFF), U(0xC5), FEATURE(2) };
    /* a long item is skipped */
    static const tw_u8 longitem[] = { 0xFE, 2, 0x10, 0xAA, 0xBB, UP(0x0D), U(0x51), RS(8), RC(1), INPUT(2) };
    /* a truncated item ends the scan before the input */
    static const tw_u8 trunc[] = { UP(0x0D), U(0x51), RS(8), RC(1), 0x82, 0x02 };
    /* the local state is reset by every main item */
    static const tw_u8 reset_local[] = { UP(0x0D), U(0x51), COLL(1), INPUT(2), END };
    /* Contact Identifier inside a Usage Minimum / Maximum range */
    static const tw_u8 range[] = { UP(0x0D), 0x19, 0x50, 0x29, 0x52, RS(8), RC(3), INPUT(2) };
    static const tw_u8 range_out[] = { UP(0x0D), 0x19, 0x52, 0x29, 0x54, RS(8), RC(3), INPUT(2) };
    /* 33 usage items before the Contact Identifier: more than the scan keeps */
    tw_u8 many[2 + 2 * 33 + 2 + 4 + 2];
    int c = 9, i, k = 0;

    CHECK(i2cq_hid_group(mt, sizeof(mt), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 1, "group multitouch");
    CHECK(i2cq_hid_group(range, sizeof(range), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 1, "group usage range");
    CHECK(i2cq_hid_group(range_out, sizeof(range_out), 0x1234, &c) == I2CQ_GROUP_GENERIC, "group range without it");
    many[k++] = 0x05; many[k++] = 0x0D;
    for (i = 0; i < 33; i++) { many[k++] = 0x09; many[k++] = 0x30; }
    many[k++] = 0x09; many[k++] = 0x51;
    many[k++] = 0x75; many[k++] = 8; many[k++] = 0x95; many[k++] = 34;
    many[k++] = 0x81; many[k++] = 0x02;
    CHECK(i2cq_hid_group(many, (tw_u32)k, 0x1234, &c) == I2CQ_GROUP_GENERIC && c == 0, "group too many usages incomplete");
    many[4] = 0x05; many[5] = 0x0D;                 /* from here: the page and 32 usages */
    CHECK(i2cq_hid_group(many + 4, (tw_u32)(k - 4), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 1,
          "group 32 usages complete");
    CHECK(i2cq_hid_group(mt_const, sizeof(mt_const), 0x1234, &c) == I2CQ_GROUP_GENERIC, "group constant input");
    CHECK(i2cq_hid_group(win8, sizeof(win8), 0x1234, &c) == I2CQ_GROUP_MT_WIN_8, "group win 8 blob");
    CHECK(i2cq_hid_group(win8_small, sizeof(win8_small), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH, "group blob size");
    CHECK(i2cq_hid_group(win8_c6, sizeof(win8_c6), 0x1234, &c) == I2CQ_GROUP_MT_WIN_8, "group win 8 c6");
    CHECK(i2cq_hid_group(win8_c6 + 10, sizeof(win8_c6) - 10, 0x1234, &c) == I2CQ_GROUP_GENERIC,
          "group certification alone");
    CHECK(i2cq_hid_group(ext, sizeof(ext), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH, "group extended usage");
    CHECK(i2cq_hid_group(late_page, sizeof(late_page), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH, "group late page");
    CHECK(i2cq_hid_group(pushpop, sizeof(pushpop), 0x1234, &c) == I2CQ_GROUP_MT_WIN_8, "group push pop");
    CHECK(i2cq_hid_group(longitem, sizeof(longitem), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH, "group long item");
    CHECK(i2cq_hid_group(trunc, sizeof(trunc), 0x1234, &c) == I2CQ_GROUP_GENERIC && c == 0, "group truncated");
    {
        /* a delimiter set: the first set counts, a later set is an alternative and is ignored */
        static const tw_u8 first_set[] = { UP(0x0D), 0xA9, 1, U(0x51), 0xA9, 0, 0xA9, 1, U(0x30), 0xA9, 0,
                                           RS(8), RC(1), INPUT(2) };
        static const tw_u8 later_set[] = { UP(0x0D), 0xA9, 1, U(0x30), 0xA9, 0, 0xA9, 1, U(0x51), 0xA9, 0,
                                           RS(8), RC(1), INPUT(2) };
        static const tw_u8 later_range[] = { UP(0x0D), 0xA9, 1, U(0x30), 0xA9, 0, 0xA9, 1, 0x19, 0x50, 0x29, 0x52,
                                             0xA9, 0, RS(8), RC(3), INPUT(2) };
        static const tw_u8 common[] = { UP(0x0D), U(0x51), 0xA9, 1, U(0x30), 0xA9, 0, RS(8), RC(1), INPUT(2) };
        static const tw_u8 nested[] = { UP(0x0D), 0xA9, 1, 0xA9, 1, U(0x51), 0xA9, 0, RS(8), RC(1), INPUT(2) };
        static const tw_u8 open_main[] = { UP(0x0D), 0xA9, 1, U(0x51), RS(8), RC(1), INPUT(2) };
        static const tw_u8 open_end[] = { UP(0x0D), U(0x51), RS(8), RC(1), INPUT(2), 0xA9, 1 };
        static const tw_u8 bogus[] = { UP(0x0D), 0xA9, 0, U(0x51), RS(8), RC(1), INPUT(2) };
        /* the delimiter state ends with the main item: the next item's usages count again */
        static const tw_u8 reset_branch[] = { UP(0x0D), 0xA9, 1, U(0x30), 0xA9, 0, 0xA9, 1, U(0x31), 0xA9, 0,
                                              RS(8), RC(1), INPUT(2), U(0x51), INPUT(2) };
        CHECK(i2cq_hid_group(first_set, sizeof(first_set), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 1,
              "group delimiter first set");
        CHECK(i2cq_hid_group(later_set, sizeof(later_set), 0x1234, &c) == I2CQ_GROUP_GENERIC && c == 1,
              "group delimiter alternative ignored");
        CHECK(i2cq_hid_group(later_range, sizeof(later_range), 0x1234, &c) == I2CQ_GROUP_GENERIC,
              "group delimiter alternative range ignored");
        CHECK(i2cq_hid_group(common, sizeof(common), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH, "group usage before delimiter");
        CHECK(i2cq_hid_group(nested, sizeof(nested), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 0,
              "group nested delimiter incomplete");
        CHECK(i2cq_hid_group(open_main, sizeof(open_main), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 0,
              "group delimiter open at main item incomplete");
        CHECK(i2cq_hid_group(open_end, sizeof(open_end), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 0,
              "group delimiter open at end incomplete");
        CHECK(i2cq_hid_group(bogus, sizeof(bogus), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 0,
              "group unmatched delimiter incomplete");
        CHECK(i2cq_hid_group(reset_branch, sizeof(reset_branch), 0x1234, &c) == I2CQ_GROUP_MULTITOUCH && c == 1,
              "group delimiter state reset by main item");
    }
    CHECK(i2cq_hid_group(reset_local, sizeof(reset_local), 0x1234, &c) == I2CQ_GROUP_GENERIC, "group local reset");
    CHECK(i2cq_hid_group(mt, sizeof(mt), 0x056A, &c) == I2CQ_GROUP_WACOM, "group wacom");
    CHECK(i2cq_hid_group(NULL, 10, 0x1234, &c) == I2CQ_GROUP_GENERIC, "group null");
}

static void test_fixup(void)
{
    static tw_u8 rd[700];

    memset(rd, 0, sizeof(rd));
    rd[607] = 0x15;
    CHECK(i2cq_rdesc_fixup(0x27C6, 0x01E8, rd, sizeof(rd)) == 1 && rd[607] == 0x25, "fixup gt7868q");
    CHECK(i2cq_rdesc_fixup(0x27C6, 0x01E8, rd, sizeof(rd)) == -1 && rd[607] == 0x25, "fixup already applied");
    rd[607] = 0x15;
    CHECK(i2cq_rdesc_fixup(0x27C6, 0x01E9, rd, sizeof(rd)) == 1, "fixup 01e9");
    rd[607] = 0x15;
    CHECK(i2cq_rdesc_fixup(0x27C6, 0x01E0, rd, sizeof(rd)) == 1, "fixup 01e0");
    rd[607] = 0x15;
    CHECK(i2cq_rdesc_fixup(0x27C6, 0x0D42, rd, sizeof(rd)) == 0 && rd[607] == 0x15, "fixup other goodix");
    CHECK(i2cq_rdesc_fixup(0x27C6, 0x01E8, rd, 607) == -1 && rd[607] == 0x15, "fixup short descriptor");
    CHECK(i2cq_rdesc_fixup(0x27C6, 0x01E8, rd, 608) == 1, "fixup exact length");
}

int main(void)
{
    test_lookup();
    test_plan();
    test_input();
    test_of_power();
    test_acpi();
    test_dmi();
    test_mt();
    test_group();
    test_fixup();
    printf("%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
