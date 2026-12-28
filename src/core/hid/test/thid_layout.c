/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include <stdio.h>
#include "hidkeyboard.h"

#define SIZE(type) printf("sizeof " #type " %lu\n", (unsigned long)sizeof(type))
#define MEMBER(type, name) printf(#type "." #name " %lu %lu\n", \
    (unsigned long)offsetof(type, name), (unsigned long)sizeof(((type *)0)->name))
#define VALUE(name) printf(#name " %lu\n", (unsigned long)(name))

int main(void)
{
    SIZE(HID_FIELD);
    MEMBER(HID_FIELD, Valid);
    MEMBER(HID_FIELD, ReportId);
    MEMBER(HID_FIELD, Size);
    MEMBER(HID_FIELD, Signed);
    MEMBER(HID_FIELD, Relative);
    MEMBER(HID_FIELD, Count);
    MEMBER(HID_FIELD, Offset);
    MEMBER(HID_FIELD, Min);
    MEMBER(HID_FIELD, Max);

    SIZE(HID_KBD_LAYOUT);
    MEMBER(HID_KBD_LAYOUT, Found);
    MEMBER(HID_KBD_LAYOUT, UsesIds);
    MEMBER(HID_KBD_LAYOUT, ReportId);
    MEMBER(HID_KBD_LAYOUT, Arr);
    MEMBER(HID_KBD_LAYOUT, ArrSize);
    MEMBER(HID_KBD_LAYOUT, ArrCount);
    MEMBER(HID_KBD_LAYOUT, ArrMin);
    MEMBER(HID_KBD_LAYOUT, Bmp);
    MEMBER(HID_KBD_LAYOUT, BmpMin);
    MEMBER(HID_KBD_LAYOUT, BmpCount);
    MEMBER(HID_KBD_LAYOUT, LedValid);
    MEMBER(HID_KBD_LAYOUT, LedId);
    MEMBER(HID_KBD_LAYOUT, ReportBits);
    MEMBER(HID_KBD_LAYOUT, ArrOff);
    MEMBER(HID_KBD_LAYOUT, BmpOff);
    MEMBER(HID_KBD_LAYOUT, LedBits);
    MEMBER(HID_KBD_RESULT, Layout);
    MEMBER(HID_KBD_RESULT, RoleCount);
    MEMBER(HID_KBD_RESULT, Roles);
    MEMBER(HID_KBD_ROLE, ReportId);
    MEMBER(HID_KBD_ROLE, Flags);
    MEMBER(HID_KBD_LAYOUT, ModOff);
    MEMBER(HID_KBD_LAYOUT, LedOff);
    MEMBER(HID_KBD_LAYOUT, ArrLogMin);

    SIZE(USB_KEY_EVENT);
    MEMBER(USB_KEY_EVENT, MakeCode);
    MEMBER(USB_KEY_EVENT, Flags);

    VALUE(UKEY_MAKE);
    VALUE(UKEY_BREAK);
    VALUE(UKEY_E0);
    VALUE(UKEY_E1);
    VALUE(ULED_SCROLL);
    VALUE(ULED_NUM);
    VALUE(ULED_CAPS);
    return 0;
}
