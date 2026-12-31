/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The settings read again by RDCHID.VXD (record 0048, vxdreload.inc) over a
 * registry made here. Built with altered copies by status-mutants.py. */
#include <stdio.h>
#include <string.h>
#include "rdchdiag.h"
#include "rdchset.h"

typedef rdch_u32 u32;
typedef rdch_u16 u16;
typedef rdch_u8 u8;
#define HID_LIVE
#include "ptpcfg.h"
#define HKLM 0x80000002UL
#define REG_SZ 1
#define WINHID_REG_BINARY 3
#define WINHID_REG_DWORD 4

struct ptp_cfg ptp_cfg = PTP_CFG_DEFAULTS;
u8 ps2tp_noscroll_next;
static struct { const char *name; u32 value; } reg[4];
static const char *options_text = "";
static int no_key, busy, off, open_keys, held, touch_reloads, pointers, serial_changes, serial_generation, set_level;

static u32 irq_save(void) { return (u32)off++; }
static void irq_restore(u32 f) { off = (int)f; }
static u32 vmm_reg_open(u32 root, const char *path, u32 *key)
{
    (void)root;
    if (no_key || strcmp(path, "Software\\RDC\\WinHid")) return 2;
    ++open_keys;
    *key = 7;
    return 0;
}
static u32 vmm_reg_close(u32 key) { (void)key; --open_keys; return 0; }
static const char *fails;
static u32 vmm_reg_query(u32 key, const char *name, u32 *rsv, u32 *type, void *data, u32 *len)
{
    unsigned i;

    (void)rsv;
    if (fails && !strcmp(name, fails)) return 1009;
    for (i = 0; key == 7 && i < 4; i++) {
        if (!reg[i].name || strcmp(reg[i].name, name)) continue;
        memcpy(data, &reg[i].value, 4);
        *type = WINHID_REG_DWORD;
        *len = 4;
        return 0;
    }
    if (key != 7 || strcmp(name, "Options") || strlen(options_text) + 1 > *len) return 2;
    strcpy(data, options_text);
    *type = REG_SZ;
    *len = (u32)strlen(options_text) + 1;
    return 0;
}
static u8 hid_reg_broken;
#define HID_REG_FAILED(error) ((error) && (error) != 2 && (error) != 234)
static int port_fails;
static int rewrites;
static int hid_given_read(const char *name, u32 *value, int *found);
static int hid_reg_value(u32 key, const char *name, u32 min, u32 max, u32 *out)
{
    unsigned i;
    int found;

    if (hid_given_read(name, out, &found)) return found && *out >= min && *out <= max;
    if (rewrites && !strcmp(name, RDC_SET_TouchpadSpeed)) return 0;     /* no second reading of the registry */
    for (i = 0; key == 7 && i < 4; i++) {
        if (!reg[i].name || strcmp(reg[i].name, name) || reg[i].value < min || reg[i].value > max) continue;
        *out = reg[i].value;
        return 1;
    }
    return 0;
}
static void hid_read_pad_settings(u32 key, struct ptp_cfg *cfg)
{
    static const struct ptp_cfg defaults = PTP_CFG_DEFAULTS;
    u32 v;

    *cfg = defaults;
    if (hid_reg_value(key, RDC_SET_TouchpadSpeed, 10, 1000, &v)) cfg->speed = (u16)v;
}
static int hostopt_has(const char *text, const char *word) { return strstr(text, word) != NULL; }
static int core_pointer_enter(void) { if (busy) return 0; ++held; return 1; }
static void core_pointer_leave(void) { --held; }
static u32 sertouch_settings_generation(void) { return (u32)serial_generation; }
static int hid_serial_reload(void) { if (port_fails) return -port_fails; serial_generation += serial_changes; serial_changes = 0; return held == 1; }
static u32 screen_value;
static int screen_found;
void hi2c_touch_reload(void)
{
    touch_reloads += held == 1;
    if (!hid_given_read(RDC_SET_TouchRotation, &screen_value, &screen_found)) screen_found = -1;
}
int hi2c_pointers(void) { return pointers; }
static int hid_log_set_level(u32 level) { set_level = (int)level; return 1; }

#include <vxdreload.inc>

#define CHECK(test, label) do { if (!(test)) { puts(label); return 1; } } while (0)

static struct rdch_reload r;

static int named(const char *name)
{
    unsigned i, n = 0;

    for (i = 0; i < r.waiting; i++) n += !strcmp(r.entry[i].name, name);
    return (int)n;
}

int main(void)
{
    unsigned i;
    u32 other;

    hid_sets_start(7, options_text);
    CHECK(!hid_reload_read(&r) && !r.changed && !r.waiting && !touch_reloads, "reload: nothing changed");
    /* every setting is in force or named, never both */
    for (i = 0; i < HID_SETS; i++) {
        const struct hid_set *set = &hid_sets[i];

        other = set->max != set->dflt ? set->max : set->min;
        reg[0].name = set->name;
        reg[0].value = other;
        CHECK(!hid_reload_read(&r) && r.changed + r.waiting == 1 && named(set->name) == r.waiting &&
              (r.waiting != 0) == (set->when == HID_SET_RESTART), "reload: each setting in force or named");
        CHECK(!hid_reload_read(&r) && !r.changed && (r.waiting != 0) == (set->when == HID_SET_RESTART),
              "reload: a waiting setting stays named");
        reg[0].name = NULL;
        CHECK(!hid_reload_read(&r) && !r.waiting && (r.changed != 0) == (set->when != HID_SET_RESTART),
              "reload: a value stored back");
    }
    for (i = 0; i < HID_TOUCH_SETS; i++) {
        reg[0].name = hid_touch_sets[i].name;
        reg[0].value = hid_touch_sets[i].max;
        touch_reloads = 0;
        CHECK(!hid_reload_read(&r) && r.changed == 1 && !r.waiting && touch_reloads == 1, "reload: the touch settings");
        reg[0].name = NULL;
        CHECK(!hid_reload_read(&r) && r.changed == 1, "reload: a touch setting taken away");
    }
    reg[0].name = RDC_SET_TouchRotation;
    reg[0].value = 77;      /* no angle: the engine's to refuse */
    reg[1].name = RDC_SET_TouchSwapXY;
    reg[1].value = 1;
    CHECK(!hid_reload_read(&r) && screen_found == 1 && screen_value == 77, "reload: the screens get what was read");
    CHECK(!hid_given_read(RDC_SET_TouchRotation, &screen_value, &screen_found), "reload: and later the registry");
    reg[0].name = reg[1].name = NULL;
    CHECK(!hid_reload_read(&r) && !screen_found, "reload: a value that is gone");
    /* an I2C device chose its collection at its start */
    pointers = 1;
    reg[0].name = RDC_SET_TouchEnable;
    reg[0].value = 0;
    CHECK(!hid_reload_read(&r) && !r.changed && named(RDC_SET_TouchEnable) == 1, "reload: TouchEnable with an I2C device");
    reg[0].name = NULL;
    /* the values as the parts use them */
    reg[0].name = RDC_SET_TouchpadSpeed;
    reg[0].value = 300;
    reg[1].name = RDC_SET_StickMiddleScroll;
    reg[1].value = 0;
    reg[2].name = RDC_SET_DebugLevel;
    reg[2].value = 2;
    ps2tp_noscroll_next = 0;
    rewrites = 1;
    CHECK(!hid_reload_read(&r) && r.changed == 3 && ptp_cfg.speed == 300 && ps2tp_noscroll_next == 2 && set_level == 2,
          "reload: pad, stick and level");
    rewrites = 0;
    reg[1].name = NULL;
    options_text = "/NOSTICKSCROLL";
    CHECK(!hid_reload_read(&r) && named("Options") == 1 && ps2tp_noscroll_next == 1, "reload: Options wait for a restart");
    options_text = "";
    serial_changes = 1;
    CHECK(!hid_reload_read(&r) && r.changed == 1 && !r.waiting, "reload: the serial screen opens its port again");
    /* what cannot be read or taken changes nothing */
    reg[0].value = 50;
    no_key = 1;
    CHECK(hid_reload_read(&r) && ptp_cfg.speed == 300, "reload: no key");
    no_key = 0;
    busy = 1;
    CHECK(hid_reload_read(&r) == ERROR_BUSY && ptp_cfg.speed == 300, "reload: the pointer is busy");
    busy = 0;
    fails = RDC_SET_StickSpeed;
    CHECK(hid_reload_read(&r) == 30 && ptp_cfg.speed == 300, "reload: one value cannot be read");
    fails = NULL;
    fails = RDC_SET_TouchRotation;
    CHECK(hid_reload_read(&r) == 30 && ptp_cfg.speed == 300, "reload: a screen's value cannot be read");
    fails = NULL;
    port_fails = 1;
    CHECK(hid_reload_read(&r) == 30 && ptp_cfg.speed == 300, "reload: the serial port cannot be read");
    port_fails = 2;
    CHECK(hid_reload_read(&r) == 21 && ptp_cfg.speed == 300, "reload: the serial screen is not ready");
    port_fails = 0;
    CHECK(!open_keys && !held && !off, "reload: keys and locks given back");
    /* the switch in Options keeps the stick's middle button a button */
    options_text = "/NOSTICKSCROLL";
    hid_sets_start(7, options_text);
    reg[1].name = RDC_SET_StickMiddleScroll;
    reg[1].value = 0;
    CHECK(!hid_reload_read(&r), "reload: again");
    reg[1].name = NULL;
    CHECK(!hid_reload_read(&r) && ps2tp_noscroll_next == 2, "reload: the switch in Options wins");
    printf("RDCHID reload passed: %u settings, %u touch settings\n", (unsigned)HID_SETS, (unsigned)HID_TOUCH_SETS);
    return 0;
}
