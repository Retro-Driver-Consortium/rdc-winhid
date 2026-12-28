/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include "rdchctl.h"

#define CTL_CODE(type, function, method, access)     (((type) << 16) | ((access) << 14) | ((function) << 2) | (method))

int main(void)
{
    static const unsigned long codes[] = {
        RDCHCTL_GET_VERSION, RDCHCTL_GET_DIAGNOSTICS, RDCHCTL_GET_LOG,
        RDCHCTL_LIST_DEVICES, RDCHCTL_SET_LEVEL, RDCHCTL_GET_SNAPSHOT,
        RDCHCTL_WHEEL_WAIT, RDCHCTL_MOUSE_WAIT, RDCHCTL_MOUSE_CAPTURE
    };
    static const unsigned long touch[] = {
        RDCHCTL_TOUCH_810, RDCHCTL_TOUCH_811, RDCHCTL_TOUCH_812,
        RDCHCTL_TOUCH_813
    };
    volatile unsigned long status = RDCHCTL_STATUS;
    static const unsigned api[] = {
        RDCHAPI_GET_DIAGNOSTICS, RDCHAPI_GET_LOG, RDCHAPI_LIST_DEVICES,
        RDCHAPI_SET_LEVEL, RDCHAPI_GET_SNAPSHOT, RDCHAPI_TOUCH_35,
        RDCHAPI_TOUCH_36, RDCHAPI_TOUCH_37
    };
    unsigned i, fails = 0;
    for (i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        if (codes[i] != CTL_CODE(0x8d42UL, 0x800UL + i, 0, i == 4 ? 2UL : 0UL)) {
            printf("FAIL control function %03x\n", 0x800 + i);
            fails++;
        }
    }
    for (i = 0; i < sizeof(touch) / sizeof(touch[0]); i++) {
        if (touch[i] != CTL_CODE(0x8d42UL, 0x810UL + i, 0, i == 1 ? 2UL : 0UL)) {
            printf("FAIL control function %03x\n", 0x810 + i);
            fails++;
        }
    }
    for (i = 0; i < sizeof(api) / sizeof(api[0]); i++) {
        if (api[i] != 0x30 + i) {
            printf("FAIL API function %02x\n", 0x30 + i);
            fails++;
        }
    }
    if (status != CTL_CODE(0x8d42UL, 0x814UL, 0, 0)) {
        puts("FAIL Status control function");
        fails++;
    }
    printf("RDCHID control numbers: 22 checks, %u failed\n", fails);
    return fails != 0;
}
