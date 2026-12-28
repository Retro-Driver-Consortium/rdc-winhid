/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef HIDKEYBOARD_H
#define HIDKEYBOARD_H

#include "hidwalk.h"

#ifndef USBINPUT_H
#define UKEY_MAKE           0x0000
#define UKEY_BREAK          0x0001
#define UKEY_E0             0x0002
#define UKEY_E1             0x0004

/* NT keyboard indicator bits */
#define ULED_SCROLL         0x0001
#define ULED_NUM            0x0002
#define ULED_CAPS           0x0004

typedef struct _USB_KEY_EVENT {
    wh_u16 MakeCode;
    wh_u16 Flags;
} USB_KEY_EVENT;

/* keyboard report layout; the offsets that mark a field are stored plus one */
typedef struct _HID_KBD_LAYOUT {
    wh_u8       Found;
    wh_u8       UsesIds;
    wh_u8       ReportId;
    wh_u8       Arr;
    wh_u8       ArrSize;
    wh_u8       ArrCount;
    wh_u8       ArrMin;
    wh_u8       Bmp;
    wh_u8       BmpMin;
    wh_u8       BmpCount;
    wh_u8       LedValid;
    wh_u8       LedId;
    wh_u16      ReportBits;
    wh_u16      ArrOff;
    wh_u16      BmpOff;
    wh_u16      LedBits;
    wh_u16      ModOff[8];
    wh_u16      LedOff[3];
    hid_s32        ArrLogMin;
} HID_KBD_LAYOUT;

#endif

#define HID_KBD_ROLE_KEYS     0x01
#define HID_KBD_ROLE_LEDS     0x02
#define HID_KBD_ROLE_CONSUMER 0x04
#define HID_KBD_ROLE_SYSTEM   0x08

typedef struct {
    wh_u8 ReportId;
    wh_u8 Flags;
} HID_KBD_ROLE;

/* Descriptor facts for the adapter's ownership decision. */
typedef struct {
    HID_KBD_LAYOUT Layout;
    wh_u8 RoleCount;
    HID_KBD_ROLE Roles[HID_WALK_REPORTS];
} HID_KBD_RESULT;

#define HID_KBD_EVENTS 48

typedef struct {
    wh_u8 Prev[8];
    hid_u32 ShortReports;
} HID_KBD_STATE;

typedef struct {
    hid_u32 Next;
    wh_u16 Code;
    wh_u8 Usage;
    wh_u8 Active;
} HID_KBD_REPEAT;

typedef struct {
    hid_u32 Delay;
    hid_u32 Rate;
    HID_KBD_REPEAT *Owner;
} HID_TYPEMATIC;

#define HID_TYPEMATIC_DEFAULT { 500, 30, 0 }

#define HID_KBD_NO_KEYS (-22)
#define HID_KBD_BOOT_BYTES 8

/* NO_KEYS may still describe other roles. Other failures clear the result. */
int HidParseKeyboardLayout(const wh_u8 *Desc, hid_u32 Len, HID_KBD_RESULT *Out);
int HidParseKeyboard(const wh_u8 *Desc, hid_u32 Len, HID_KBD_LAYOUT *Out);
wh_u8 HidKbdToBoot(const HID_KBD_LAYOUT *L, const wh_u8 *Rep, hid_u32 Len, wh_u8 *Boot);
wh_u8 HidKbdToBootCounted(const HID_KBD_LAYOUT *L, const wh_u8 *Rep, hid_u32 Len,
                         wh_u8 *Boot, hid_u32 *ShortReports);
hid_u32 HidKbdLedReport(const HID_KBD_LAYOUT *L, wh_u8 HidLeds, wh_u8 *Out, hid_u32 Max);

/* Normal reports can release six old keys and start six new repeats. */
typedef struct {
    wh_u8 Normal;
    wh_u8 NReleased;
    wh_u8 NPressed;
    wh_u8 Released[6];
    wh_u8 Pressed[6];
    wh_u16 Codes[6];
} HID_KBD_CHANGES;

/* Events has room for HID_KBD_EVENTS. */
hid_u32 HidKbdDiff(HID_KBD_STATE *State, const wh_u8 *Rep, hid_u32 Len,
                   USB_KEY_EVENT *Events, HID_KBD_CHANGES *Changes);
void HidKbdRepeatRelease(HID_TYPEMATIC *Timer, HID_KBD_REPEAT *Source, wh_u8 Usage);
/* The adapter selects the owner when it accepts a repeatable make. */
void HidKbdRepeatStart(HID_TYPEMATIC *Timer, HID_KBD_REPEAT *Source,
                       wh_u8 Usage, wh_u16 Code, hid_u32 Now);
void HidKbdRepeatStop(HID_TYPEMATIC *Timer, HID_KBD_REPEAT *Source);
int HidKbdRepeat(HID_TYPEMATIC *Repeat, hid_u32 Now, USB_KEY_EVENT *Event);
void HidKbdTypematic(HID_TYPEMATIC *Repeat, hid_u32 DelayMs, hid_u32 RateCps);
wh_u8 HidKbdLedState(hid_u32 Indicators);

#define HID_KBD_LED_ATTEMPTS 3
#define HID_KBD_LED_INITIAL { 0xFF, 0xFF, 0, 0 }

typedef struct {
    wh_u8 Wanted;
    wh_u8 Sent;
    wh_u8 Attempts;
    int Status;
} HID_KBD_LEDS;

/* A synchronous writer returns zero only after the transport succeeds. */
typedef int (*HID_KBD_LED_WRITE)(void *Ctx, wh_u8 Mask);
#ifdef USBINPUT_H
void *HidExtAddKeyboard(HID_KBD_LED_WRITE Write, void *Ctx);
/* Worker, for a live keyboard. Status is from the last transport attempt. */
int HidExtLedResult(void *Handle, UCHAR *Attempts);
#endif
/* One attempt per service. Returns whether another service is needed. */
int HidKbdLedService(HID_KBD_LEDS *State, wh_u8 Mask, HID_KBD_LED_WRITE Write, void *Ctx);

typedef int (*HID_KBD_EMIT)(void *Ctx, const unsigned char *Bytes, unsigned Count);

typedef struct {
    wh_u8 Current[8];
    wh_u8 Delivered[8]; /* boot format, including the accepted modifier bits */
    wh_u8 PrintMods;
    wh_u8 Dirty;
    wh_u8 RepeatNeedsClock;
    HID_TYPEMATIC Timer;
    HID_KBD_REPEAT Repeat;
    hid_u32 ShortReports;
} HID_KBD_RING;

/* Serialize calls for a source. The writer accepts a whole group or none. */
void hidkbd_ring_init(HID_KBD_RING *State, hid_u32 DelayMs, hid_u32 RateCps);
/* A null layout selects boot format with a three-byte minimum. Returns whether accepted. */
int hidkbd_ring_report(HID_KBD_RING *State, const HID_KBD_LAYOUT *Layout,
                       const wh_u8 *Rep, hid_u32 Len, hid_u32 Now,
                       HID_KBD_EMIT Emit, void *Ctx);
void hidkbd_ring_retry(HID_KBD_RING *State, HID_KBD_EMIT Emit, void *Ctx);
void hidkbd_ring_reset(HID_KBD_RING *State, HID_KBD_EMIT Emit, void *Ctx);
/* Poll retries pending transitions before considering a repeat. */
void hidkbd_ring_tick(HID_KBD_RING *State, hid_u32 Now, HID_KBD_EMIT Emit, void *Ctx);

#endif
