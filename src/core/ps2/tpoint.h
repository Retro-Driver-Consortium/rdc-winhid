/* SPDX-License-Identifier: GPL-2.0-only */
/* TrackPoint commands, registers and defaults follow Linux v6.12
 * drivers/input/mouse/trackpoint.c and trackpoint.h (record 0001, section 19),
 * with TP_VARIANT_JYT_NDT from Linux commit ce8010f1.
 */
#ifndef RDC_TPOINT_H
#define RDC_TPOINT_H

#include "wh_transport.h"

#define TP_READ_ID                0xE1
#define TP_COMMAND                0xE2
#define TP_WRITE_MEM              0x81
#define TP_TOGGLE                 0x47
#define TP_TOGGLE_FIRST           0x20
#define TP_TOGGLE_LAST            0x2E
#define TP_EXT_BTN                0x4B
/* trackpoint_detect assumes three buttons when the read fails or is zero. */
#define TP_BUTTONS_DEFAULT        0x33

#define TP_VARIANT_IBM            0x01
#define TP_VARIANT_ALPS           0x02
#define TP_VARIANT_ELAN           0x03
#define TP_VARIANT_NXP            0x04
#define TP_VARIANT_JYT_SYNAPTICS  0x05
#define TP_VARIANT_SYNAPTICS      0x06
#define TP_VARIANT_JYT_NDT        0x07

#define TP_REG_SENSITIVITY        0x4A
#define TP_REG_INERTIA            0x4D
#define TP_REG_SPEED              0x60
#define TP_REG_REACH              0x57
#define TP_REG_DRAG_HYST          0x58
#define TP_REG_MIN_DRAG           0x59
#define TP_REG_THRESHOLD          0x5C
#define TP_REG_UP_THRESHOLD       0x5A
#define TP_REG_PRESS_SHARPNESS    0x5E
#define TP_REG_JENKS              0x5D
#define TP_REG_DRIFT_TIME         0x5F

#define TP_DEF_SENSITIVITY        0x80
#define TP_DEF_INERTIA            0x06
#define TP_DEF_SPEED              0x61
#define TP_DEF_REACH              0x0A
#define TP_DEF_DRAG_HYST          0xFF
#define TP_DEF_MIN_DRAG           0x14
#define TP_DEF_THRESHOLD          0x08
#define TP_DEF_UP_THRESHOLD       0xFF
#define TP_DEF_PRESS_SHARPNESS    0x26
#define TP_DEF_JENKS              0x87
#define TP_DEF_DRIFT_TIME         0x05

#define TP_TOGGLE_PRESS_SELECT    0x2C
#define TP_TOGGLE_SOURCE_TAG      0x20
#define TP_TOGGLE_MIDDLE_DISABLE  0x23
#define TP_TOGGLE_EXTERNAL_DISABLE 0x23
#define TP_TOGGLE_TWO_HAND        0x2D
#define TP_TOGGLE_SKIP_BACK       0x2D

#define TP_MASK_PRESS_SELECT      0x01
#define TP_MASK_SOURCE_TAG        0x80
#define TP_MASK_MIDDLE_DISABLE    0x01
#define TP_MASK_EXTERNAL_DISABLE  0x02
#define TP_MASK_TWO_HAND          0x01
#define TP_MASK_SKIP_BACK         0x08

#define TP_DEF_PRESS_SELECT       0x00
#define TP_DEF_SOURCE_TAG         0x00
#define TP_DEF_MIDDLE_DISABLE     0x00
#define TP_DEF_EXTERNAL_DISABLE   0x00
#define TP_DEF_TWO_HAND           0x00
#define TP_DEF_SKIP_BACK          0x00

typedef enum _TP_FRAMING {
    TP_DIRECT,
    TP_SYNAPTICS_PASS,
    TP_ALPS_V2_PASS
} TP_FRAMING;

typedef struct _TP_INFO {
    wh_u8 Variant;
    wh_u8 Firmware;
    wh_u8 Buttons;  /* TP_EXT_BTN, TP_BUTTONS_DEFAULT when not read */
    wh_u8 Start;    /* TP_START_* of the last TpStart */
    wh_u8 Applied;  /* writes the last attempt confirmed; they stay after a failure */
    wh_u8 Uncertain;/* setting + 1 whose last ACK was lost (may have taken effect), 0 none */
} TP_INFO;

#define TP_START_BUTTONS_READ     0x01  /* TP_EXT_BTN answered nonzero */
#define TP_START_FAILED           0x08  /* a write was refused or unanswered */
#define TP_START_LOST             0x10  /* the device may still wait for an argument: the next
                                         * byte must be a reset whose self test is checked */

typedef enum _TP_SETTING {
    TP_SET_SENSITIVITY,
    TP_SET_INERTIA,
    TP_SET_SPEED,
    TP_SET_REACH,
    TP_SET_DRAG_HYST,
    TP_SET_MIN_DRAG,
    TP_SET_THRESHOLD,
    TP_SET_UP_THRESHOLD,
    TP_SET_PRESS_SHARPNESS,
    TP_SET_JENKS,
    TP_SET_DRIFT_TIME,
    TP_SET_PRESS_SELECT,
    TP_SET_MIDDLE_DISABLE,
    TP_SET_EXTERNAL_DISABLE,
    TP_SET_TWO_HAND,
    TP_SET_SKIP_BACK,
    TP_SETTING_COUNT
} TP_SETTING;

#define TP_PRESENT(Setting) (1UL << (Setting))

typedef struct _TP_SETTINGS {
    wh_u32 Present;
    /* Indexed by TP_SETTING. A nonzero toggle value requests a set bit. */
    wh_u8 Value[TP_SETTING_COUNT];
} TP_SETTINGS;

/* PassThrough supplies logical PS/2 bytes with the pad framing and routing
 * handled by the caller. A missing or unknown route returns NULL.
 */
const PS2PAD_IO *TpSelectIo(TP_FRAMING Framing, const PS2PAD_IO *Direct,
                          const PS2PAD_IO *PassThrough);

/* A direct probe is safe only on an owned default relative route.
 * A guest transport is already framed and owned by the caller. */
wh_u8 TpDetectRoute(TP_FRAMING Framing, const PS2PAD_IO *Direct,
                    const PS2PAD_IO *PassThrough, wh_u8 MouseId, TP_INFO *Info);

/* Probe only. Call the safety step after a successful probe and before applying
 * user settings. All I/O functions take the selected synchronous transport.
 * A NULL Io, such as a missing route from TpSelectIo, returns failure.
 * TpSafetyDefaults succeeds without I/O for non-IBM variants.
 * As in Linux libps2, Send handles resends requested by FE. The module
 * treats a FALSE Send as the device's final refusal.
 */
wh_u8 TpDetect(const PS2PAD_IO *Io, TP_INFO *Info);
wh_u8 TpReadReg(const PS2PAD_IO *Io, wh_u8 Location, wh_u8 *Value);
wh_u8 TpWriteReg(const PS2PAD_IO *Io, wh_u8 Location, wh_u8 Value);
wh_u8 TpToggleBit(const PS2PAD_IO *Io, wh_u8 Location, wh_u8 Mask);

/* An I/O failure stops the operation. Earlier acknowledged changes may remain. */
wh_u8 TpSafetyDefaults(const PS2PAD_IO *Io, wh_u8 Variant);
wh_u8 TpApply(const PS2PAD_IO *Io, wh_u8 Variant, const TP_SETTINGS *Settings);
/* TpApply with its report: the writes confirmed (every byte acknowledged; a
 * toggle found right is none) before the first failure, and the write, as setting + 1, whose last
 * acknowledgement was lost so that it may have taken effect (0: none). */
wh_u8 TpApplyReport(const PS2PAD_IO *Io, wh_u8 Variant, const TP_SETTINGS *Settings,
                    wh_u8 *Applied, wh_u8 *Uncertain);

/* Whether a variant has a setting, as trackpoint_is_attr_available keys it:
 * every setting on IBM, sensitivity and press to select on the others.
 * The Stick page and the adapters read this one table. */
wh_u8 TpAvailable(wh_u8 Variant, unsigned Setting);

/* A host value that is not set: the device keeps its own value. */
#define TP_NOT_SET 0xFFFFFFFFUL
/* Marks one setting present from a host value. Inverted serves the settings
 * that name the enable (the stick's middle button, the external device) over
 * a disable toggle. A value outside the row's range (0 to 255 for a
 * register, 0 or 1 for a toggle), such as the installer's TP_NOT_SET,
 * leaves the setting absent. */
void TpSetting(TP_SETTINGS *Settings, unsigned Setting, wh_u32 Value, wh_u8 Inverted);
/* Reads every Stick row through Get (TP_NOT_SET when the row is absent)
 * and marks present only the rows that hold a value in range. */
typedef wh_u32 (*TP_GET_CONFIG)(void *Ctx, const char *Name, wh_u32 Default);
void TpHostSettings(TP_SETTINGS *Settings, TP_GET_CONFIG Get, void *Ctx);
/* IBM only: TP_EXT_BTN, a read. Sets Info->Buttons, TP_BUTTONS_DEFAULT on failure. */
void TpReadButtons(const PS2PAD_IO *Io, TP_INFO *Info);
wh_u8 TpHasMiddle(const TP_INFO *Info);
/* The set-up after each detection and each reset (record 0001, section
 * 19.3; record 0027, section 9): the button information read, the safety
 * step, then TpApply of only the settings marked present. There is no
 * power-on reset; an absent setting leaves the device's own value, and a
 * present one is written even when it equals the power-on default.
 * A command that failed part way is ended first, so that nothing sent later
 * becomes its argument, and the set-up runs once more. Returns FALSE when that
 * failed too; Info->Start records the outcome. */
wh_u8 TpStart(const PS2PAD_IO *Io, TP_INFO *Info, const TP_SETTINGS *Settings);
void TpDescribe(const TP_INFO *Info, char *Buffer, int Size);

#endif
