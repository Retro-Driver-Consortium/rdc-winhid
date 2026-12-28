/* SPDX-License-Identifier: GPL-2.0-or-later */
/* tdevidtest.c - host test of tdevid.h: the collection-step prefixes derived from the bound
   id (record 0030, section 9 item 3). */
#include <stdio.h>
#include <string.h>
#include "guest/tdevid.h"

static int failures;

static void expect(const char *id, int ok, const char *hid, const char *usb, int instance)
{
    char h[TDEV_PREFIX_MAX], u[TDEV_PREFIX_MAX];
    int inst = -1, r = tdev_prefixes(id, h, u, &inst);
    if (r != ok || strcmp(h, hid) || strcmp(u, usb) || inst != instance) {
        printf("FAIL %s: got %d \"%s\" \"%s\" %d, want %d \"%s\" \"%s\" %d\n", id, r, h, u, inst,
               ok, hid, usb, instance);
        failures++;
    } else {
        printf("PASS %s\n", id);
    }
}

static void has(const char *name, const char *list, unsigned size, const char *id, int want)
{
    int got = tdev_has_id(list, size, id);
    if (got != want) {
        printf("FAIL %s: got %d, want %d\n", name, got, want);
        failures++;
    } else {
        printf("PASS %s\n", name);
    }
}

int main(void)
{
    static const char rev1[] = "USB\\Vid_1209&Pid_0007&Rev_0100&MI_01\0"
                               "USB\\Vid_1209&Pid_0007&MI_01\0";
    static const char rev2[] = "USB\\Vid_1209&Pid_0007&Rev_0200&MI_01\0"
                               "USB\\Vid_1209&Pid_0007&MI_01\0";
    /* whole id, REV id, MI id, REV and MI id, instance ids */
    expect("USB\\VID_1209&PID_0005", 1, "HID\\VID_1209&PID_0005&COL", "USB\\VID_1209&PID_0005\\", 0);
    expect("usb\\vid_04f3&pid_2d4a&rev_5711", 1, "HID\\VID_04F3&PID_2D4A&COL",
           "USB\\VID_04F3&PID_2D4A\\", 0);
    expect("USB\\VID_1209&PID_0007&MI_01", 1, "HID\\VID_1209&PID_0007&MI_01&COL",
           "USB\\VID_1209&PID_0007&MI_01\\", 0);
    expect("USB\\VID_1209&PID_0007&REV_0100&MI_01", 1, "HID\\VID_1209&PID_0007&MI_01&COL",
           "USB\\VID_1209&PID_0007&MI_01\\", 0);
    expect("USB\\VID_1209&PID_0005\\5&2A9B2C1&0&1", 1, "HID\\VID_1209&PID_0005&COL",
           "USB\\VID_1209&PID_0005\\", 1);
    expect("USB\\VID_1209&PID_0007&MI_00\\6&1F00&0&0000", 1, "HID\\VID_1209&PID_0007&MI_00&COL",
           "USB\\VID_1209&PID_0007&MI_00\\", 1);
    /* malformed: nothing is derived, so nothing is removed */
    expect("USB\\VID_1209&PID_000", 0, "", "", 0);
    expect("USB\\VID_1209&PID_0007&MI_01&REV_0100", 0, "", "", 0);
    expect("USB\\VID_1209&PID_0007&REV_010", 0, "", "", 0);
    expect("USB\\VID_1209&PID_0007&MI_1", 0, "", "", 0);
    expect("USB\\VID_1209&PID_0007&REV_0100\\inst", 0, "", "", 0);
    expect("USB\\VID_1209&PID_0007\\", 0, "", "", 0);
    expect("USB\\VID_1209&PID_0007\\a\\b", 0, "", "", 0);
    expect("HID\\VID_1209&PID_0007", 0, "", "", 0);
    expect("USB\\Class_03", 0, "", "", 0);
    expect("USB\\VID_1209&PID_0007x", 0, "", "", 0);
    /* the node a bound id names: any of its hardware ids, whole and without case */
    has("the bound revision", rev1, sizeof rev1, "USB\\VID_1209&PID_0007&REV_0100&MI_01", 1);
    has("another revision", rev2, sizeof rev2, "USB\\VID_1209&PID_0007&REV_0100&MI_01", 0);
    has("a revisionless id", rev2, sizeof rev2, "USB\\VID_1209&PID_0007&MI_01", 1);
    has("a sibling function", rev1, sizeof rev1, "USB\\VID_1209&PID_0007&MI_00", 0);
    has("a prefix of an id", rev1, sizeof rev1, "USB\\VID_1209&PID_0007", 0);
    has("an open last string", rev1, 20, "USB\\VID_1209&PID_0007", 0);
    has("an empty list", "", 1, "USB\\VID_1209&PID_0007", 0);
    if (failures) {
        printf("FAIL tdevid: %d cases\n", failures);
        return 1;
    }
    printf("PASS tdevid\n");
    return 0;
}
