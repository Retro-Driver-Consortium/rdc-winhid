/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef HIDWALK_H
#define HIDWALK_H

#include "wh_types.h"

/* NT builds already include usbinput.h, which owns the existing NT ABI. */
#ifdef USBINPUT_H
typedef ULONG hid_u32;
typedef LONG hid_s32;
#else
typedef wh_u32 hid_u32;
typedef wh_s32 hid_s32;

typedef struct _HID_FIELD {
    wh_u8   Valid;
    wh_u8   ReportId;
    wh_u8   Size;
    wh_u8   Signed;
    wh_u8   Relative;
    wh_u8   Count;
    wh_u16  Offset;
    hid_s32    Min;
    hid_s32    Max;
} HID_FIELD;
#endif

#define HID_WALK_REPORTS 16
#define HID_WALK_ID_OVERFLOW 1
#define HID_PARSE_OK 0
#define HID_PARSE_INVALID (-7)
#define HID_PARSE_TRUNCATED (-20)
#define HID_PARSE_BOUNDS (-21)

typedef struct _HP_GLOBAL {
    hid_u32   UsagePage;
    hid_s32    LogMin;
    hid_s32    LogMax;
    hid_u32   LogMaxRaw;
    hid_u32   ReportSize;
    wh_u8   LogMaxSize;
    wh_u8   ReportId;
    hid_u32   ReportCount;
} HP_GLOBAL;

/* one main item (input, output or feature) as seen by the walker callback */
typedef struct _HP_ITEM {
    hid_u32           AppUsage;       /* enclosing application collection */
    hid_u32           CollUsage;      /* innermost collection */
    wh_u8           Main;           /* 8 input, 9 output, 0xB feature */
    wh_u8           LogicalNo;      /* logical collections seen so far in the application (fingers) */
    hid_u32           Flags;
    const HP_GLOBAL *G;
    hid_u32           BitOff;
    hid_u32           Count;
    hid_u32           Size;
    const hid_u32    *Usages;
    hid_u32           NUsages;
    hid_u32           UMin;
    hid_u32           UMax;
    int             HasRange;
    int             HasMin;
    int             AppExplicit;    /* application has an explicit Usage */
    wh_u8           FirstKeyboard;  /* inside the first keyboard application */
    unsigned        AppNo;          /* top-level collection ordinal, zero outside */
} HP_ITEM;

typedef void (*HP_CALLBACK)(void *Ctx, const HP_ITEM *It);

typedef struct _HP_REPORT {
    wh_u8   Id;
    wh_u8   TooLong;                 /* bounded walk: one bit per kind */
    wh_u16  Bits[3];                /* input, output, feature */
} HP_REPORT;

/* Reps points to HID_WALK_REPORTS entries. Overflowing IDs are skipped. */
int HidWalk(const wh_u8 *Desc, hid_u32 Len, HP_CALLBACK Cb, void *Ctx,
            HP_REPORT *Reps, int *NReps, wh_u8 *UsesIds);
/* Bounded descriptor validation for the keyboard layout. */
int HidWalkBounded(const wh_u8 *Desc, hid_u32 Len, HP_CALLBACK Cb, void *Ctx,
                   HP_REPORT *Reps, int *NReps, wh_u8 *UsesIds);
hid_u32 UsageAt(const HP_ITEM *It, hid_u32 Index);
void SetField(HID_FIELD *Field, const HP_ITEM *It, hid_u32 Index, wh_u8 Count);
hid_u32 GetBits(const wh_u8 *Rep, hid_u32 Len, hid_u32 Bit, hid_u32 Size);
hid_s32 HidGetField(const wh_u8 *Report, hid_u32 Len, const HID_FIELD *F, hid_u32 Index);
void HidFill(void *Dst, wh_u8 Value, hid_u32 Count);

#endif
