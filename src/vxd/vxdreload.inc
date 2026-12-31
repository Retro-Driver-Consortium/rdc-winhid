/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Record 0048 on Windows 95, 98 and Me: the settings read again. */
#include "rdchreload.h"
#include "vxdlive.h"

#ifndef ERROR_BUSY
#define ERROR_BUSY 170
#endif
extern u8 ps2tp_noscroll_next;

#define HID_SET_RESTART 0
#define HID_SET_NOW     1
#define HID_SET_LEVEL   2       /* now: the log level */
#define HID_SET_SCROLL  3       /* now: the stick's middle button */
#define HID_SET_TOUCH   4       /* the serial screen takes it now, an I2C device at its next start */
#define HID_SET_NONE    0xffffffffUL

struct hid_set {
    const char *name;
    u32 min, max, dflt;         /* dflt: what the driver works with when the value is not there */
    u8 when;
};
#define HID_SET(name, when) { RDC_SET_##name, RDC_SET_##name##_MIN, RDC_SET_##name##_MAX, RDC_SET_##name##_DEFAULT, when }
static const struct hid_set hid_sets[] = {
    HID_SET(TouchpadTap, HID_SET_NOW), HID_SET(TouchpadTapDrag, HID_SET_NOW),
    HID_SET(TouchpadSwipe, HID_SET_NOW), HID_SET(TouchpadTwoFingerRight, HID_SET_NOW),
    HID_SET(TouchpadCornerRight, HID_SET_NOW), HID_SET(TouchpadScroll, HID_SET_NOW),
    HID_SET(TouchpadSpeed, HID_SET_NOW), HID_SET(TouchpadScrollSpeed, HID_SET_NOW),
    HID_SET(TouchpadDragLock, HID_SET_NOW), HID_SET(TouchpadPinch, HID_SET_NOW),
    HID_SET(TouchpadAccel, HID_SET_NOW),
    /* 95, 98 and Me: 300 ms, and no edge scrolling on every pad */
    { RDC_SET_TouchpadTapTime, RDC_SET_TouchpadTapTime_MIN, RDC_SET_TouchpadTapTime_MAX, 300, HID_SET_NOW },
    { RDC_SET_TouchpadEdgeScroll, 0, 0, 2, HID_SET_NOW },
    HID_SET(StickMiddleScroll, HID_SET_SCROLL), HID_SET(StickResetCheck, HID_SET_RESTART),
    HID_SET(StickSensitivity, HID_SET_RESTART), HID_SET(StickSpeed, HID_SET_RESTART),
    HID_SET(DebugLevel, HID_SET_LEVEL), HID_SET(TouchEnable, HID_SET_TOUCH),
    { "Ps2Poll", 1, 1, 0, HID_SET_RESTART },
};
#define HID_SETS (sizeof(hid_sets) / sizeof(hid_sets[0]))
/* The touch settings by their names, and what the engine reads for them. */
static const struct { const char *name, *core; u32 dflt, min, max; } hid_touch_sets[] = { RDC_SET_AGENT_TOUCH };
#define HID_TOUCH_SETS (sizeof(hid_touch_sets) / sizeof(hid_touch_sets[0]))

/* What the driver works with; the caller lets one request in at a time. */
static u32 hid_set_value[HID_SETS], hid_touch_value[HID_TOUCH_SETS], hid_set_options;

static u32 hid_text_mark(const char *text)
{
    u32 mark = 5381;

    while (*text) mark = mark * 33 + (u8)*text++;
    return mark;
}

static u32 hid_set_read(u32 key, const char *name, u32 min, u32 max, u32 dflt)
{
    u32 value;

    return hid_reg_value(key, name, min, max, &value) ? value : dflt;
}

/* Key 0: every setting is absent. */
static void hid_sets_start(u32 key, const char *options)
{
    unsigned i;

    hid_set_options = hid_text_mark(options);
    for (i = 0; i < HID_SETS; i++)
        hid_set_value[i] = hid_set_read(key, hid_sets[i].name, hid_sets[i].min, hid_sets[i].max, hid_sets[i].dflt);
    for (i = 0; i < HID_TOUCH_SETS; i++)
        hid_touch_value[i] = hid_set_read(key, hid_touch_sets[i].name, hid_touch_sets[i].min, hid_touch_sets[i].max,
                                          HID_SET_NONE);
}

/* A Reload reads each value once. The pads and the screens read theirs by name, and while it
   runs they get these: a value written meanwhile is the next Reload's, and no second reading
   can fail when others have changed. As they are stored: each reader has its own rule for
   one out of range. */
static struct {
    u32 value;
    u8 found;
} hid_given[HID_TOUCH_SETS + HID_SETS];
static u8 hid_given_on;

static const char *hid_given_name(unsigned i)
{
    return i < HID_TOUCH_SETS ? hid_touch_sets[i].name : hid_sets[i - HID_TOUCH_SETS].name;
}

static int hid_same_name(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

/* 0: read the registry. */
static int hid_given_read(const char *name, u32 *value, int *found)
{
    unsigned i;

    if (!hid_given_on) return 0;
    for (i = 0; i < HID_TOUCH_SETS + HID_SETS; i++) {
        if (!hid_same_name(name, hid_given_name(i))) continue;
        *found = hid_given[i].found;
        *value = hid_given[i].value;
        return 1;
    }
    return 0;
}

/* The registry is read before anything changes; a later start reads what the
 * answer names. */
rdch_u32 hid_reload_read(struct rdch_reload *r)
{
    static char options[1024];
    static struct ptp_cfg cfg;
    static u32 fresh[HID_SETS], fresh_touch[HID_TOUCH_SETS];
    u32 key, type, error, length = sizeof(options) - 1, f, v, serial = sertouch_settings_generation();
    int serving = 0, noscroll = 0, touch = 0, level = 0;
    unsigned i;

    if (vmm_reg_open(HKLM, "Software\\RDC\\WinHid", &key)) return 30;       /* ERROR_READ_FAULT */
    if (!core_pointer_enter()) {
        vmm_reg_close(key);
        return ERROR_BUSY;
    }
    memset(options, 0, sizeof(options));
    hid_reg_broken = 0;
    error = vmm_reg_query(key, "Options", NULL, &type, options, &length);
    if (HID_REG_FAILED(error)) hid_reg_broken = 1;
    if (error || type != REG_SZ || length >= sizeof(options))
        options[0] = 0;
    for (i = 0; i < HID_TOUCH_SETS + HID_SETS; i++) {
        length = sizeof(v);
        error = vmm_reg_query(key, hid_given_name(i), NULL, &type, &v, &length);
        if (HID_REG_FAILED(error)) hid_reg_broken = 1;
        hid_given[i].found = (u8)(!error && (type == WINHID_REG_DWORD || type == WINHID_REG_BINARY) && length == sizeof(v));
        hid_given[i].value = v;
    }
    vmm_reg_close(key);
    hid_given_on = 1;
    hid_read_pad_settings(key, &cfg);
    for (i = 0; i < HID_SETS; i++)
        fresh[i] = hid_set_read(key, hid_sets[i].name, hid_sets[i].min, hid_sets[i].max, hid_sets[i].dflt);
    for (i = 0; i < HID_TOUCH_SETS; i++)
        fresh_touch[i] = hid_set_read(key, hid_touch_sets[i].name, hid_touch_sets[i].min, hid_touch_sets[i].max,
                                      HID_SET_NONE);
    /* The serial screen reads its port for itself, the last one that can fail. It has the
       controller too, and opens them again when they changed. */
    if (!hid_reg_broken) serving = hid_serial_reload();
    if (hid_reg_broken || serving < 0) {
        hid_given_on = 0;
        core_pointer_leave();
        return serving == -2 ? 21 : 30;     /* ERROR_NOT_READY: ask again */
    }
    rdch_reload_init(r, RDCH_RL_G_PAD | RDCH_RL_G_STICK | RDCH_RL_G_TOUCH | RDCH_RL_G_DIRECTION | RDCH_RL_G_START);
    if (hid_text_mark(options) != hid_set_options) rdch_reload_wait(r, "Options", 0, RDCH_RL_WAIT_RESTART);
    else noscroll = hostopt_has(options, "NOSTICKSCROLL");
    for (i = 0; i < HID_SETS; i++) {
        const struct hid_set *set = &hid_sets[i];
        int now = set->when != HID_SET_RESTART && (set->when != HID_SET_TOUCH || !hi2c_pointers());

        v = fresh[i];
        if (v == hid_set_value[i]) continue;
        if (!now) {
            rdch_reload_wait(r, set->name, 0, RDCH_RL_WAIT_RESTART);
            continue;
        }
        hid_set_value[i] = v;
        ++r->changed;
        r->took |= rdch_reload_group(set->name);
        if (set->when == HID_SET_LEVEL) level = (int)v + 1;
        if (set->when == HID_SET_SCROLL) ps2tp_noscroll_next = (u8)(noscroll || !v ? 2 : 1);
    }
    for (i = 0; i < HID_TOUCH_SETS; i++) {
        v = fresh_touch[i];
        if (v == hid_touch_value[i]) continue;
        hid_touch_value[i] = v;
        ++r->changed;
        touch = 1;
    }
    f = irq_save();
    ptp_cfg = cfg;
    if (level) hid_log_set_level((u32)level - 1);
    irq_restore(f);
    if (touch) hi2c_touch_reload();
    hid_given_on = 0;
    if (serving && sertouch_settings_generation() != serial) ++r->changed;
    core_pointer_leave();
    return 0;
}
