/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "setupcore.h"
#include "padids.h"
#include "../../include/rdchver.h"
#include <stddef.h>

struct setting { const char *name; unsigned long value; };

/* Record 0011, 7.2.4. The shared REGINI/REG Parameters. */
static const struct setting rdcps2[] = {
    { "Ps2", 0x00000002UL },
    { "Ps2Byd", 0x00000000UL },
    { "Ps2Touchpad", 0x00000001UL },
    { "DebugLevel", 0x00000001UL },
    { "DebugPort", 0x00000000UL },
    { "BootWaitMs", 0x000005dcUL },
    { "NoPollTimer", 0x00000000UL },
    { "TimerResolution", 0x00000001UL },
    { "ClockCheck", 0x00000001UL },
    { "DisableKeyboard", 0x00000000UL },
    { "DisableMouse", 0x00000000UL },
    { "MouseSpeed", 0x00000064UL },
    { "MouseAccel", 0x00000000UL },
    { "MouseInvertWheel", 0x00000000UL },
    { "MouseSwapButtons", 0x00000000UL },
    { "TouchpadTap", 0x00000001UL },
    { "TouchpadTapTime", 0x000000faUL },
    { "TouchpadTapDrag", 0x00000001UL },
    { "TouchpadScroll", 0x00000002UL },
    { "TouchpadSpeed", 0x00000064UL },
    { "TouchpadScrollSpeed", 0x00000064UL },
    { "TouchpadAccel", 0x00000001UL },
    { "TouchpadSwipe", 0x00000001UL },
    { "TouchpadTwoFingerRight", 0x00000001UL },
    { "TouchpadCornerRight", 0x00000001UL },
    { "TouchpadEdgeScroll", 0x00000002UL },
    { "Ps2MouseRate", 0x00000064UL },
    { "Ps2MouseResolution", 0x00000002UL },
    { "TouchpadDragLock", 0x00000000UL },
    { "TouchpadPinch", 0x00000000UL },
    { "WheelMode", 0x00000000UL },
    { "StickMiddleScroll", 0x00000001UL },
    { "StickPressSelect", 0xffffffffUL },
    { "StickSensitivity", 0xffffffffUL },
    { "StickSpeed", 0xffffffffUL },
    { "StickInertia", 0xffffffffUL },
    { "StickReach", 0xffffffffUL },
    { "StickDragHyst", 0xffffffffUL },
    { "StickMinDrag", 0xffffffffUL },
    { "StickThresh", 0xffffffffUL },
    { "StickUpThresh", 0xffffffffUL },
    { "StickZTime", 0xffffffffUL },
    { "StickJenks", 0xffffffffUL },
    { "StickDriftTime", 0xffffffffUL },
    { "StickMiddleButton", 0xffffffffUL },
    { "StickTwoHand", 0xffffffffUL },
    { "StickSkipBack", 0xffffffffUL },
    { "StickExtDevice", 0xffffffffUL },
};
static const struct setting rdcsmb[] = {
    { "Smbus", 0x00000001UL },
    { "SmbusTouchpad", 0x00000000UL },
    { "DebugLevel", 0x00000001UL },
    { "DebugPort", 0x00000000UL },
    { "BootWaitMs", 0x000005dcUL },
    { "NoPollTimer", 0x00000000UL },
    { "TimerResolution", 0x00000001UL },
    { "ReportWheel", 0x00000001UL },
    { "DisableMouse", 0x00000000UL },
    { "MouseSpeed", 0x00000064UL },
    { "MouseAccel", 0x00000000UL },
    { "MouseInvertWheel", 0x00000000UL },
    { "MouseSwapButtons", 0x00000000UL },
    { "TouchpadTap", 0x00000001UL },
    { "TouchpadTapTime", 0x000000faUL },
    { "TouchpadTapDrag", 0x00000001UL },
    { "TouchpadScroll", 0x00000002UL },
    { "TouchpadSpeed", 0x00000064UL },
    { "TouchpadScrollSpeed", 0x00000064UL },
    { "TouchpadAccel", 0x00000001UL },
    { "TouchpadSwipe", 0x00000001UL },
    { "TouchpadTwoFingerRight", 0x00000001UL },
    { "TouchpadCornerRight", 0x00000001UL },
    { "TouchpadEdgeScroll", 0x00000002UL },
    { "TouchpadDragLock", 0x00000000UL },
    { "TouchpadPinch", 0x00000000UL },
    { "WheelMode", 0x00000000UL },
    { "SmbOwnedCount", 0xffffffffUL },
    { "SmbOwned0", 0xffffffffUL },
    { "SmbOwned1", 0xffffffffUL },
    { "SmbOwned2", 0xffffffffUL },
    { "SmbOwned3", 0xffffffffUL },
    { "SmbOwned4", 0xffffffffUL },
    { "SmbOwned5", 0xffffffffUL },
    { "SmbOwned6", 0xffffffffUL },
    { "SmbOwned7", 0xffffffffUL },
    { "StickMiddleScroll", 0x00000001UL },
    { "StickResetCheck", 0x00000001UL },
#ifndef SETUP_INF_ENGINE
    { "StickPressSelect", 0xffffffffUL },
    { "StickSensitivity", 0xffffffffUL },
    { "StickSpeed", 0xffffffffUL },
    { "StickInertia", 0xffffffffUL },
    { "StickReach", 0xffffffffUL },
    { "StickDragHyst", 0xffffffffUL },
    { "StickMinDrag", 0xffffffffUL },
    { "StickThresh", 0xffffffffUL },
    { "StickUpThresh", 0xffffffffUL },
    { "StickZTime", 0xffffffffUL },
    { "StickJenks", 0xffffffffUL },
    { "StickDriftTime", 0xffffffffUL },
    { "StickMiddleButton", 0xffffffffUL },
    { "StickTwoHand", 0xffffffffUL },
    { "StickSkipBack", 0xffffffffUL },
    { "StickExtDevice", 0xffffffffUL },
#endif
};
static const struct setting rdchidi[] = {
    { "ReportWheel", 0x00000001UL },
    { "DisableKeyboard", 0x00000000UL },
    { "DisableMouse", 0x00000000UL },
    { "MouseSpeed", 0x00000064UL },
    { "MouseAccel", 0x00000000UL },
    { "MouseInvertWheel", 0x00000000UL },
    { "MouseSwapButtons", 0x00000000UL },
    { "TouchpadGestures", 0x00000001UL },
    { "TouchHoldTime", 0x00000384UL },
    { "TouchTwoFingerTapTime", 0x0000015eUL },
    { "TouchDoubleTapTime", 0x000001f4UL },
    { "TouchTapSlop", 0x000003e8UL },
    { "TouchDoubleTapSlop", 0x000009c4UL },
    { "TouchScrollStep", 0x00000a28UL },
    { "TouchZoomStep", 0x0000000fUL },
    { "TouchRotation", 0x00000000UL },
    { "TouchSwapXY", 0x00000000UL },
    { "TouchInvertX", 0x00000000UL },
    { "TouchInvertY", 0x00000000UL },
    { "TouchXMin", 0x00000000UL },
    { "TouchXMax", 0x0000ffffUL },
    { "TouchYMin", 0x00000000UL },
    { "TouchYMax", 0x0000ffffUL },
    { "TouchHold", 0x00000001UL },
    { "TouchTwoFingerTap", 0x00000001UL },
    { "TouchTwoFingerScroll", 0x00000001UL },
    { "TouchPinchZoom", 0x00000001UL },
    { "TouchNaturalScroll", 0x00000001UL },
    { "TouchHorizontalScroll", 0x00000001UL },
    { "TouchDoubleTapSnap", 0x00000001UL },
    { "TouchPenHold", 0x00000000UL },
    { "TouchMultiFinger", 0x00000001UL },
    { "TouchThreeFingerTap", 0x00000001UL },
    { "TouchThreeFingerLeft", 0x00000003UL },
    { "TouchThreeFingerRight", 0x00000002UL },
    { "TouchThreeFingerUp", 0x00000004UL },
    { "TouchThreeFingerDown", 0x00000005UL },
    { "TouchFourFingerTap", 0x00000000UL },
    { "TouchFourFingerLeft", 0x00000006UL },
    { "TouchFourFingerRight", 0x00000007UL },
    { "TouchFourFingerUp", 0x00000000UL },
    { "TouchFourFingerDown", 0x00000000UL },
    { "TouchZoomCtrlHold", 0x00000000UL },
    { "TouchEnable", 0x00000001UL },
    { "DebugLevel", 0x00000001UL },
    { "DebugPort", 0x00000000UL },
    { "BootWaitMs", 0x000005dcUL },
    { "NoPollTimer", 0x00000000UL },
    { "TimerResolution", 0x00000001UL },
    { "ClockCheck", 0x00000001UL },
    { "TouchpadTap", 0x00000001UL },
    { "TouchpadTapTime", 0x000000faUL },
    { "TouchpadTapDrag", 0x00000001UL },
    { "TouchpadScroll", 0x00000002UL },
    { "TouchpadSpeed", 0x00000064UL },
    { "TouchpadScrollSpeed", 0x00000064UL },
    { "TouchpadAccel", 0x00000001UL },
    { "TouchpadSwipe", 0x00000001UL },
    { "TouchpadTwoFingerRight", 0x00000001UL },
    { "TouchpadCornerRight", 0x00000001UL },
    { "TouchpadEdgeScroll", 0x00000002UL },
    { "I2cHid", 0x00000001UL },
    { "TouchpadDragLock", 0x00000000UL },
    { "TouchpadPinch", 0x00000000UL },
    { "WheelMode", 0x00000000UL },
};
/* Record 0011 section 7.6.9. The DWORD Parameters of src/nt/inf/RDCTSER.INI.
 * SerialDevice is the one string default; SerialTouch is written only from
 * an explicit choice and DisableKeyboard follows the per-version rule. */
static const struct setting rdctser[] = {
    { "DisableKeyboard", 0x00000000UL },
    { "DisableMouse", 0x00000000UL },
    { "MouseSpeed", 0x00000064UL },
    { "MouseAccel", 0x00000000UL },
    { "MouseInvertWheel", 0x00000000UL },
    { "MouseSwapButtons", 0x00000000UL },
    { "TouchHoldTime", 0x00000384UL },
    { "TouchTwoFingerTapTime", 0x0000015eUL },
    { "TouchDoubleTapTime", 0x000001f4UL },
    { "TouchTapSlop", 0x000003e8UL },
    { "TouchDoubleTapSlop", 0x000009c4UL },
    { "TouchScrollStep", 0x00000a28UL },
    { "TouchZoomStep", 0x0000000fUL },
    { "TouchRotation", 0x00000000UL },
    { "TouchSwapXY", 0x00000000UL },
    { "TouchInvertX", 0x00000000UL },
    { "TouchInvertY", 0x00000000UL },
    { "TouchXMin", 0x00000000UL },
    { "TouchXMax", 0x0000ffffUL },
    { "TouchYMin", 0x00000000UL },
    { "TouchYMax", 0x0000ffffUL },
    { "TouchHold", 0x00000001UL },
    { "TouchTwoFingerTap", 0x00000001UL },
    { "TouchTwoFingerScroll", 0x00000001UL },
    { "TouchPinchZoom", 0x00000001UL },
    { "TouchNaturalScroll", 0x00000001UL },
    { "TouchHorizontalScroll", 0x00000001UL },
    { "TouchDoubleTapSnap", 0x00000001UL },
    { "TouchPenHold", 0x00000000UL },
    { "TouchMultiFinger", 0x00000001UL },
    { "TouchThreeFingerTap", 0x00000001UL },
    { "TouchThreeFingerLeft", 0x00000003UL },
    { "TouchThreeFingerRight", 0x00000002UL },
    { "TouchThreeFingerUp", 0x00000004UL },
    { "TouchThreeFingerDown", 0x00000005UL },
    { "TouchFourFingerTap", 0x00000000UL },
    { "TouchFourFingerLeft", 0x00000006UL },
    { "TouchFourFingerRight", 0x00000007UL },
    { "TouchFourFingerUp", 0x00000000UL },
    { "TouchFourFingerDown", 0x00000000UL },
    { "TouchZoomCtrlHold", 0x00000000UL },
    { "TouchEnable", 0x00000001UL },
    { "DebugLevel", 0x00000001UL },
    { "DebugPort", 0x00000000UL },
    { "WheelMode", 0x00000000UL },
};
/* src/wdm/rdctouch.inf: RDC_Params, then RDC_TranslateDefault. */
static const struct setting rdctouch[] = {
    { "DebugLevel", 0x00000001UL },
    { "TouchNative", 0x00000000UL },
    { "TouchHoldTime", 0x00000384UL },
    { "TouchTwoFingerTapTime", 0x0000015eUL },
    { "TouchDoubleTapTime", 0x000001f4UL },
    { "TouchTapSlop", 0x000003e8UL },
    { "TouchDoubleTapSlop", 0x000009c4UL },
    { "TouchScrollStep", 0x00000a28UL },
    { "TouchZoomStep", 0x0000000fUL },
    { "TouchRotation", 0x00000000UL },
    { "TouchSwapXY", 0x00000000UL },
    { "TouchInvertX", 0x00000000UL },
    { "TouchInvertY", 0x00000000UL },
    { "TouchXMin", 0x00000000UL },
    { "TouchXMax", 0x0000ffffUL },
    { "TouchYMin", 0x00000000UL },
    { "TouchYMax", 0x0000ffffUL },
    { "TouchHold", 0x00000001UL },
    { "TouchTwoFingerTap", 0x00000001UL },
    { "TouchTwoFingerScroll", 0x00000001UL },
    { "TouchPinchZoom", 0x00000001UL },
    { "TouchNaturalScroll", 0x00000001UL },
    { "TouchHorizontalScroll", 0x00000001UL },
    { "TouchDoubleTapSnap", 0x00000001UL },
    { "TouchPenHold", 0x00000000UL },
    { "TouchMultiFinger", 0x00000001UL },
    { "TouchThreeFingerTap", 0x00000001UL },
    { "TouchThreeFingerLeft", 0x00000003UL },
    { "TouchThreeFingerRight", 0x00000002UL },
    { "TouchThreeFingerUp", 0x00000004UL },
    { "TouchThreeFingerDown", 0x00000005UL },
    { "TouchFourFingerTap", 0x00000000UL },
    { "TouchFourFingerLeft", 0x00000006UL },
    { "TouchFourFingerRight", 0x00000007UL },
    { "TouchFourFingerUp", 0x00000000UL },
    { "TouchFourFingerDown", 0x00000000UL },
    { "TouchFeedback", 0x00000001UL },
    { "TouchZoomCtrlHold", 0x00000000UL },
    { "TouchEnable", 0x00000001UL },
    { "TouchNativeAuto", 0x00000000UL },
};
/* src/wdm/pad/rdcupad9.inf, the six settings of docs/using/game-pad-driver.md. */
static const struct setting rdcupad[] = {
    { "RdcUsbPadLayout", 0x00000000UL },
    { "RdcUsbPadTriggerButtons", 0xffffffffUL },
    { "RdcUsbPadTriggerThreshold", 0x0000001eUL },
    { "RdcUsbPadTopUsage", 0x00000005UL },
    { "RdcUsbPadGuideButton", 0x00000001UL },
    { "RdcUsbPadDeadzone", 0x00000000UL },
};
/* src/wdm/usbpad/rdcutpw.inf. HostedWheel is for this host alone: its HID
 * class drops the wheel, which the status program then takes. */
static const struct setting rdcutpad[] = {
    { "TouchpadGestures", 0x00000001UL },
    { "TouchpadTap", 0x00000001UL },
    { "TouchpadTapTime", 0x000000faUL },
    { "TouchpadScroll", 0x00000002UL },
    { "TouchpadEdgeScroll", 0x00000002UL },
    { "TouchpadSpeed", 0x00000064UL },
    { "TouchpadAccel", 0x00000001UL },
    { "TouchpadScrollSpeed", 0x00000064UL },
    { "TouchpadSwipe", 0x00000001UL },
    { "TouchpadTwoFingerRight", 0x00000001UL },
    { "TouchpadCornerRight", 0x00000001UL },
    { "TouchpadTapDrag", 0x00000001UL },
    { "TouchpadDragLock", 0x00000000UL },
    { "TouchpadPinch", 0x00000000UL },
    { "HostedWheel", 0x00000001UL },
};
/* The shipped ids src/include/touch-ids.txt tags hosted, no other one and
 * never a test-only id. */
static const char touch_hardware_ids[] =
    "USB\\VID_0430&PID_056A\0";

#define LENGTH(a) (sizeof(a) / sizeof((a)[0]))
#define LEGACY (CMP_PS2 | CMP_SMB | CMP_HIDI)
#define TOUCH (CMP_SERIAL | SETUP_HOSTED_COMPONENTS)
#define COMPONENTS (LEGACY | TOUCH)
#define RETAINED "Software\\RDC\\WinHid\\Retained\\"
#define ADD_REMOVE "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID"
#define KEYBOARD_CLASS "Services\\Kbdclass\\Parameters"
#define POINTER_CLASS "Services\\Mouclass\\Parameters"

struct driver {
    unsigned bit;
    const char *name, *file, *display, *image;
    const char *parameters, *retained, *diagnostics, *platform, *platform_parameters;
    const struct setting *defaults;
    unsigned count;
};

static const struct driver drivers[] = {
    { CMP_PS2, "RDCPS2", "System32\\Drivers\\RDCPS2.SYS",
      "PS/2 Pointing Device (RDC)", "System32\\drivers\\rdcps2.sys",
      "Services\\RDCPS2\\Parameters", RETAINED "RDCPS2", "Services\\RDCPS2\\Diagnostics",
      "platps2", "Services\\platps2\\Parameters", rdcps2, LENGTH(rdcps2) },
    { CMP_SMB, "RDCSMB", "System32\\Drivers\\RDCSMB.SYS",
      "SMBus Touch Pad Controller (RDC)", "System32\\drivers\\rdcsmb.sys",
      "Services\\RDCSMB\\Parameters", RETAINED "RDCSMB", "Services\\RDCSMB\\Diagnostics",
      "platsmb", "Services\\platsmb\\Parameters", rdcsmb, LENGTH(rdcsmb) },
    { CMP_HIDI, "RDCHIDI", "System32\\Drivers\\RDCHIDI.SYS",
      "HID over I2C Device (RDC)", "System32\\drivers\\rdchidi.sys",
      "Services\\RDCHIDI\\Parameters", RETAINED "RDCHIDI", "Services\\RDCHIDI\\Diagnostics",
      "plathidi", "Services\\plathidi\\Parameters", rdchidi, LENGTH(rdchidi) },
    /* Record 0011 section 7.6.9. No earlier owner; the image is a generation. */
    { CMP_SERIAL, "RDCTSER", SETUP_TSER_IMAGE,
      "Serial Touch Screen (RDC)", "System32\\drivers\\RDCTSER.SYS",
      "Services\\RDCTSER\\Parameters", RETAINED "RDCTSER", "Services\\RDCTSER\\Diagnostics",
      "", "", rdctser, LENGTH(rdctser) }
};
#define SERIAL_DRIVER (&drivers[3])
/* The hosted table's settings and Diagnostics, row for row. */
static const struct driver hosted_drivers[SETUP_HOSTED_COUNT] = {
    { CMP_HOSTED, "RDCTOUCH", SETUP_TOUCH_IMAGE, "", "",
      SETUP_TOUCH_KEY "\\Parameters", RETAINED "RDCTOUCH", SETUP_TOUCH_KEY "\\Diagnostics",
      "", "", rdctouch, LENGTH(rdctouch) },
    { CMP_PAD, "RDCUPAD", SETUP_PAD_IMAGE, "", "",
      SETUP_PAD_KEY "\\Parameters", RETAINED "RDCUPAD", SETUP_PAD_KEY "\\Diagnostics",
      "", "", rdcupad, LENGTH(rdcupad) },
    { CMP_TOUCHPAD, "RDCUTPAD", SETUP_TPAD_IMAGE, "", "",
      SETUP_TPAD_KEY "\\Parameters", RETAINED "RDCUTPAD", SETUP_TPAD_KEY "\\Diagnostics",
      "", "", rdcutpad, LENGTH(rdcutpad) }
};
static const struct driver *const routes[] = {
    &drivers[0], &drivers[1], &drivers[2], &drivers[3], &hosted_drivers[0], &hosted_drivers[1],
    &hosted_drivers[2]
};
static const char *const tser_images[2] = { SETUP_TSER_IMAGE, SETUP_TSER_IMAGE_B };
static const char *const tser_selectors[2] = {
    "System32\\drivers\\RDCTSER.SYS", "System32\\drivers\\RDCTSERB.SYS"
};
static const unsigned tser_refs[2] = { TOUCH_REF_TSER, TOUCH_REF_TSER_B };
static int listed(const char *shipped, const char *id);
static unsigned text_length(const char *s);
static void touch_ids(const struct setup_system *, struct setup_snapshot *);
static int touch_lists(const struct setup_system *, const char *);
static void pad_ids(const struct setup_system *, struct setup_snapshot *);
static int pad_lists(const struct setup_system *, const char *);
static void touchpad_ids(const struct setup_system *, struct setup_snapshot *);
static int touchpad_lists(const struct setup_system *, const char *);
/* The pads of the HID class: without Class an early host gives them to the
 * generic HID minidriver before RDCUPAD loads. */
static const char *const pad_classes[] = {
    SETUP_PAD_KEY "\\AddReg\\USB#VID_054C&PID_0268", SETUP_PAD_KEY "\\AddReg\\USB#VID_057E&PID_2009"
};
const struct setup_hosted setup_hosted[SETUP_HOSTED_COUNT] = {
    { CMP_HOSTED, "RDCTOUCH", SETUP_TOUCH_KEY, "Services\\RDCTOUCH",
      SETUP_TOUCH_KEY "\\Parameters", RETAINED "RDCTOUCH",
      { SETUP_TOUCH_IMAGE, SETUP_TOUCH_IMAGE_B },
      { "\\SystemRoot\\System32\\drivers\\RDCTOUCH.SYS",
        "\\SystemRoot\\System32\\drivers\\RDCTOUCB.SYS" },
      { TOUCH_REF_TOUCH, TOUCH_REF_TOUCH_B }, "RDCTOUCH.SYS",
      0, 0, 0, 0, 0, 0, 0,
      TOUCH_HOSTED_ACTIVATION, touch_ids, touch_lists, 0, 0 },
    { CMP_PAD, "RDCUPAD", SETUP_PAD_KEY, "Services\\RDCUPAD",
      SETUP_PAD_KEY "\\Parameters", RETAINED "RDCUPAD",
      { SETUP_PAD_IMAGE, SETUP_PAD_IMAGE_B },
      { "\\SystemRoot\\System32\\drivers\\RDCUPAD.SYS",
        "\\SystemRoot\\System32\\drivers\\RDCUPADB.SYS" },
      { TOUCH_REF_PAD, TOUCH_REF_PAD_B }, "RDCUPAD.SYS",
      pad_classes, LENGTH(pad_classes), SETUP_PAD_LIBRARY, "joystick", "rdcupjoy.dll",
      pad_hardware_ids, pad_ids_digest,
      TOUCH_PAD_ACTIVATION, pad_ids, pad_lists, SETUP_PAD_LIBRARY_B, "rdcupjob.dll" },
    { CMP_TOUCHPAD, "RDCUTPAD", SETUP_TPAD_KEY, "Services\\RDCUTPAD",
      SETUP_TPAD_KEY "\\Parameters", RETAINED "RDCUTPAD",
      { SETUP_TPAD_IMAGE, SETUP_TPAD_IMAGE_B },
      { "\\SystemRoot\\System32\\drivers\\RDCUTPAD.SYS",
        "\\SystemRoot\\System32\\drivers\\RDCUTPAB.SYS" },
      { TOUCH_REF_TPAD, TOUCH_REF_TPAD_B }, "RDCUTPAD.SYS",
      0, 0, 0, 0, 0, 0, 0,
      TOUCH_TPAD_ACTIVATION, touchpad_ids, touchpad_lists, 0, 0 }
};

const struct setup_hosted *setup_hosted_of(unsigned component)
{
    unsigned i;
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i)
        if (setup_hosted[i].component == component)
            return &setup_hosted[i];
    return 0;
}

static const struct setup_snapshot absent = { STATE_ABSENT, 0, 0, { 0 } };

struct planning {
    const struct setup_system *sys;
    struct setup_plan *out;
    enum setup_reason error;
    struct setup_object target;
    int hidi_upgrade_release;
    unsigned kept; /* Drivers whose removal is held. */
    /* Serial touch ports at the end and start of the plan. */
    struct setup_object serial_new, serial_old;
    unsigned hosted_held; /* Rows whose activation waits for a reading. */
    int serial_running;
    unsigned retained; /* Components with a referenced generation kept. */
};

static unsigned retained_generations(struct planning *, const char *const [2],
                                     const unsigned [2], int, int, unsigned, int);
static void retire_keys(struct planning *, unsigned, int, const char *);
static int stop_hosted(struct planning *, const struct setup_hosted *);

static int terminated(const char *text, unsigned size)
{
    unsigned i;
    if (!text)
        return 0;
    for (i = 0; i < size; ++i)
        if (!text[i])
            return 1;
    return 0;
}

static int valid_object(const struct setup_object *o)
{
    return o->kind >= OBJ_VALUE && o->kind <= OBJ_KEY && o->name[0] &&
           terminated(o->name, sizeof(o->name)) &&
           terminated(o->value, sizeof(o->value));
}

static int equal(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static int under(const char *name, const char *key)
{
    while (*key && *name == *key) {
        ++name;
        ++key;
    }
    return !*key && (!*name || *name == '\\');
}

static void copy(char *dest, const char *src)
{
    while ((*dest++ = *src++) != 0)
        ;
}

int setup_calibration_peer(const char *name, const char *from, const char *to,
                           char target[SETUP_NAME])
{
    static const char component[] = "\\Calibration\\";
    const char *suffix, *p;
    unsigned length = 0;

    while (*from && *from == *name) {
        ++from;
        ++name;
    }
    if (*from)
        return 0;
    suffix = name;
    for (p = component; *p && *name == *p; ++p)
        ++name;
    if (*p || !*name)
        return 0;
    for (; *name; ++name)
        if (!((*name >= 'A' && *name <= 'Z') || (*name >= '0' && *name <= '9') ||
              *name == '_' || *name == '-'))
            return 0;
    for (p = to; *p; ++p)
        ++length;
    if (length >= SETUP_NAME || (unsigned)(name - suffix) >= SETUP_NAME - length)
        return 0;
    copy(target, to);
    copy(target + length, suffix);
    return 1;
}

static struct setup_object object(enum setup_kind kind, const char *name, const char *value)
{
    struct setup_object o = { OBJ_VALUE, { 0 }, { 0 } };
    o.kind = kind;
    copy(o.name, name);
    copy(o.value, value);
    return o;
}

static int same_object(const struct setup_object *a, const struct setup_object *b)
{
    return a->kind == b->kind && equal(a->name, b->name) && equal(a->value, b->value);
}

static const struct setup_entry *lookup(const struct setup_entry *entries, unsigned count,
                                        const struct setup_object *target)
{
    unsigned i;
    for (i = 0; i < count; ++i)
        if (same_object(&entries[i].object, target))
            return &entries[i];
    return 0;
}

static const struct setup_entry *observed(const struct planning *p,
                                           const struct setup_object *o)
{
    return lookup(p->sys->entries, p->sys->entry_count, o);
}

static const struct setup_snapshot *current(const struct planning *p,
                                            const struct setup_object *o)
{
    unsigned i = p->out->count;
    const struct setup_entry *e;
    while (i) {
        const struct setup_step *s = &p->out->steps[--i];
        unsigned j;
        if (s->action != STEP_RESTART && same_object(&s->object, o))
            return &s->intended;
        for (j = 0; j < s->related_count; ++j)
            if (same_object(&s->related[j].object, o))
                return &s->related[j].intended;
    }
    e = observed(p, o);
    return e ? &e->live : &absent;
}

static int known(const struct setup_snapshot *s)
{
    return s->presence == STATE_ABSENT ||
           (s->presence == STATE_PRESENT && s->length <= SETUP_DATA);
}

static int same(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    unsigned i;
    if (!known(a) || !known(b) || a->presence != b->presence)
        return 0;
    if (a->presence == STATE_ABSENT)
        return 1;
    if (a->type != b->type || a->length != b->length)
        return 0;
    for (i = 0; i < a->length; ++i)
        if (a->bytes[i] != b->bytes[i])
            return 0;
    return 1;
}

static int valid_snapshot(const struct setup_snapshot *s)
{
    return s->presence >= STATE_UNKNOWN && s->presence <= STATE_PRESENT &&
           s->length <= SETUP_DATA;
}

static int valid_entries(const struct setup_entry *entries, unsigned count)
{
    unsigned i;
    if (count > SETUP_LIMIT || (count && !entries))
        return 0;
    for (i = 0; i < count; ++i) {
        const struct setup_entry *e = &entries[i];
        if (!valid_object(&e->object) || lookup(entries, i, &e->object) ||
            !valid_snapshot(&e->live) || !valid_snapshot(&e->original) ||
            !valid_snapshot(&e->installed) || !valid_snapshot(&e->old_default))
            return 0;
    }
    return 1;
}

static int valid_effect(const struct setup_effect *e)
{
    return valid_object(&e->object) && valid_snapshot(&e->expected) &&
           valid_snapshot(&e->intended) && valid_snapshot(&e->inverse) &&
           same(&e->expected, &e->inverse) && known(&e->intended);
}

static int valid_affected(const struct setup_system *s)
{
    unsigned i, j, k;
    if (s->affected_count > SETUP_LIMIT || (s->affected_count && !s->affected))
        return 0;
    for (i = 0; i < s->affected_count; ++i) {
        const struct setup_affected *a = &s->affected[i];
        if (a->count > SETUP_EFFECT_LIMIT(a->primary.object.kind) || !valid_effect(&a->primary))
            return 0;
        for (j = 0; j < a->count; ++j) {
            const struct setup_effect *e = &a->related[j];
            if (!valid_effect(e) || same_object(&a->primary.object, &e->object))
                return 0;
            for (k = 0; k < j; ++k)
                if (same_object(&a->related[k].object, &e->object))
                    return 0;
        }
        for (k = 0; k < i; ++k) {
            const struct setup_effect *prior = &s->affected[k].primary;
            if (same_object(&prior->object, &a->primary.object) &&
                same(&prior->expected, &a->primary.expected) &&
                same(&prior->intended, &a->primary.intended))
                return 0;
        }
    }
    return 1;
}

static struct setup_snapshot dword(unsigned long value)
{
    struct setup_snapshot s = { STATE_PRESENT, SETUP_DWORD, 4, { 0 } };
    unsigned i;
    for (i = 0; i < 4; ++i)
        s.bytes[i] = (unsigned char)(value >> (8 * i));
    return s;
}

static int start_value(const struct setup_snapshot *s, unsigned max)
{
    return s->presence == STATE_PRESENT && s->type == SETUP_DWORD &&
           s->length == 4 && s->bytes[0] <= max &&
           !s->bytes[1] && !s->bytes[2] && !s->bytes[3];
}

static void append(struct setup_snapshot *s, const char *text)
{
    do {
        s->bytes[s->length++] = (unsigned char)*text;
    } while (*text++);
}

static struct setup_snapshot service(const struct driver *d, unsigned start)
{
    struct setup_snapshot s = { STATE_PRESENT, SETUP_SERVICE_DATA, 3, { 0 } };
    /* Start, Type and ErrorControl, then DisplayName, Group, ImagePath
     * and the double-NUL dependency list. */
    s.bytes[0] = (unsigned char)start;
    s.bytes[1] = 1;
    s.bytes[2] = 1;
    append(&s, d->display);
    append(&s, "Pointer Port");
    append(&s, d->image);
    /* No dependency: SCM refuses one on a service that starts with Windows
     * and leaves such a service out of its list at the next start. The load
     * order groups put plati2c before RDCHIDI. */
    append(&s, "");
    append(&s, "");
    return s;
}

/* Record 0019 section 4: the bus driver starts before the input drivers. */
static struct setup_snapshot bus_service(unsigned start)
{
    struct setup_snapshot s = { STATE_PRESENT, SETUP_SERVICE_DATA, 3, { 0 } };
    s.bytes[0] = (unsigned char)start;
    s.bytes[1] = 1;
    s.bytes[2] = 1;
    append(&s, "PLAT DesignWare I2C controller");
    append(&s, "Base");
    append(&s, SETUP_BUS_IMAGE);
    append(&s, "");
    append(&s, "");
    return s;
}

static struct setup_step *next(struct planning *p, unsigned component)
{
    struct setup_step *s;
    if (p->error != REASON_NONE)
        return 0;
    if (p->out->count >= p->out->capacity || p->out->count >= SETUP_LIMIT) {
        p->error = REASON_CAPACITY;
        return 0;
    }
    s = &p->out->steps[p->out->count];
    {
        static const struct setup_step empty = { 0 };
        *s = empty;
    }
    s->after = p->out->count++;
    s->id = p->out->count;
    s->component = component;
    s->action = STEP_WRITE;
    s->verify = s->inverse_verify = VERIFY_OBJECT;
    s->ownership = s->retirement = 0;
    s->shipped_default = absent;
    return s;
}

static void block(struct planning *p, struct setup_object o, unsigned component,
                  enum setup_reason reason, int pending)
{
    struct setup_plan *out = p->out;
    struct setup_blocked_target *target;
    if (out->blocked_count == SETUP_LIMIT) {
        p->error = REASON_CAPACITY;
        return;
    }
    target = &out->blocked_targets[out->blocked_count++];
    target->object = o;
    target->component = component;
    target->reason = reason;
    target->pending = pending;
    out->blocked |= component;
}

static void planned_ownership(const struct planning *p, const struct setup_object *o,
                              unsigned i, const struct setup_snapshot **original,
                              unsigned *owners, unsigned *flags)
{
    const struct setup_entry *e = observed(p, o);
    *owners = e && (e->flags & ENTRY_OWNED) ? e->owners : 0;
    *original = *owners ? &e->original : current(p, o);
    *flags = e ? e->flags : 0;
    while (i) {
        const struct setup_step *s = &p->out->steps[--i];
        unsigned j;
        if (s->action != STEP_RESTART && same_object(&s->object, o)) {
            *owners = s->owners_after;
            *original = *owners ? &s->first_original : &s->intended;
            *flags |= s->entry_flags;
            return;
        }
        for (j = 0; j < s->related_count; ++j) {
            const struct setup_effect *r = &s->related[j];
            if (r->track && same_object(&r->object, o)) {
                *owners = r->owners_after;
                *original = &r->first_original;
                *flags |= ENTRY_EFFECT;
                return;
            }
        }
    }
}

static int same_start(const struct setup_snapshot *start, const struct setup_snapshot *config)
{
    if (start->presence == STATE_ABSENT)
        return config->presence == STATE_ABSENT;
    return start_value(start, 4) && config->presence == STATE_PRESENT &&
           config->type == SETUP_SERVICE_DATA && config->length >= 3 &&
           start->bytes[0] == config->bytes[0];
}

static int owner_service(const char *name)
{
    return equal(name, "plathidi") || equal(name, "RDCHIDI") ||
           equal(name, "platsmb") || equal(name, "RDCSMB") ||
           equal(name, "platps2") || equal(name, "RDCPS2") ||
           equal(name, "i8042prt") || equal(name, "i8042") ||
           equal(name, "platnt") || equal(name, "plati2c");
}

static int owner_effect_safe(const struct setup_step *s, const struct setup_effect *e)
{
    if (same(&e->expected, &e->intended))
        return 1;
    if (e->object.kind == OBJ_VALUE || e->object.kind == OBJ_SUBTREE) {
        const char prefix[] = "Services";
        if (under(e->object.name, prefix)) {
            if (equal(e->object.name, prefix))
                return e->object.kind != OBJ_SUBTREE;
            if (owner_service(e->object.name + sizeof(prefix)))
                return 0;
        }
        return 1;
    }
    if ((e->object.kind != OBJ_START && e->object.kind != OBJ_SERVICE) ||
        !owner_service(e->object.name))
        return 1;
    /* A service and its Start projection must describe the same owner
     * change. A related object cannot switch the other client. */
    if (!s->ownership || !equal(s->object.name, e->object.name))
        return 0;
    if (s->object.kind == OBJ_START && e->object.kind == OBJ_SERVICE)
        return same_start(&s->expected, &e->expected) && same_start(&s->intended, &e->intended);
    if (s->object.kind == OBJ_SERVICE && e->object.kind == OBJ_START)
        return same_start(&e->expected, &s->expected) && same_start(&e->intended, &s->intended);
    return 0;
}

int setup_key_effects_valid(const struct setup_step *s)
{
    unsigned i, j;
    if (!s->related_count)
        return 1;
    if (s->object.kind != OBJ_VALUE || s->action != STEP_WRITE ||
        s->intended.presence != STATE_PRESENT || s->related_count > SETUP_RELATED_LIMIT)
        return 0;
    for (i = 0; i < s->related_count; ++i) {
        const struct setup_effect *e = &s->related[i];
        const char *next = i + 1 < s->related_count ?
                           s->related[i + 1].object.name : s->object.name;
        if (e->object.kind != OBJ_KEY || e->object.value[0] || !e->object.name[0] ||
            e->expected.presence != STATE_ABSENT || e->inverse.presence != STATE_ABSENT ||
            e->first_original.presence != STATE_ABSENT ||
            e->intended.presence != STATE_PRESENT || e->intended.type != SETUP_KEY_CREATION ||
            !e->track || e->owners_after != s->component)
            return 0;
        for (j = 0; j < SETUP_NAME && e->object.name[j] && e->object.name[j] == next[j]; ++j)
            ;
        if (j == SETUP_NAME || e->object.name[j])
            return 0;
        if (i + 1 == s->related_count) {
            if (next[j])
                return 0;
        } else {
            if (next[j] != '\\' || j + 1 == SETUP_NAME || !next[++j])
                return 0;
            for (; j < SETUP_NAME && next[j] && next[j] != '\\'; ++j)
                ;
            if (j == SETUP_NAME || next[j])
                return 0;
        }
    }
    return 1;
}

static int key_created_earlier(const struct planning *p, const struct setup_step *s,
                               const struct setup_object *key)
{
    const struct setup_affected *identity = p->sys->identity_keys;
    unsigned i, j;
    if (!p->sys->identity && identity && identity->count <= SETUP_RELATED_LIMIT)
        for (j = 0; j < identity->count; ++j)
            if (same_object(key, &identity->related[j].object))
                return 1;
    for (i = 0; i < s->after; ++i) {
        const struct setup_step *prior = &p->out->steps[i];
        for (j = 0; j < prior->related_count; ++j)
            if (same_object(key, &prior->related[j].object))
                return 1;
    }
    return 0;
}

static void declare_set(struct planning *p, struct setup_step *s)
{
    const struct setup_affected *a;
    unsigned i, j;
    for (i = 0; i < p->sys->affected_count; ++i) {
        a = &p->sys->affected[i];
        if (!same_object(&a->primary.object, &s->object) ||
            !same(&a->primary.expected, &s->expected) ||
            !same(&a->primary.intended, &s->intended))
            continue;
        if (s->object.kind == OBJ_VALUE) {
            for (j = 0; j < a->count; ++j) {
                const struct setup_effect *e = &a->related[j];
                struct setup_effect *r;
                if (e->object.kind == OBJ_KEY && key_created_earlier(p, s, &e->object))
                    continue;
                if (!same(current(p, &e->object), &e->expected)) {
                    p->error = REASON_UNQUALIFIED;
                    return;
                }
                r = &s->related[s->related_count++];
                *r = *e;
                r->owners_after = s->component;
            }
            if (!setup_key_effects_valid(s))
                p->error = REASON_UNQUALIFIED;
            return;
        }
        for (j = 0; j < a->count; ++j) {
            const struct setup_effect *effect = &a->related[j];
            const struct setup_entry *e = observed(p, &effect->object);
            if (!same(current(p, &effect->object), &effect->expected) ||
                (e && (e->flags & ENTRY_SHARED)) ||
                !owner_effect_safe(s, effect)) {
                p->target = effect->object;
                p->error = REASON_OWNER;
                return;
            }
        }
        for (j = 0; j < a->count; ++j) {
            struct setup_effect *r = &s->related[j];
            const struct setup_snapshot *original;
            unsigned owners, flags;
            const struct setup_entry *e = observed(p, &a->related[j].object);
            planned_ownership(p, &a->related[j].object, s->after, &original, &owners, &flags);
            *r = a->related[j];
            /* A later retirement call cannot displace an original that
             * an earlier step in this plan already restored. */
            if (r->track || owners || (s->retirement && (flags & ENTRY_OWNED))) {
                if (!known(original) ||
                    (s->retirement &&
                     (!same(&r->intended, original) ||
                      ((owners & ~s->component) && !same(&r->intended, &r->expected)))) ||
                    (owners && e && original == &e->original &&
                     !same(&r->expected, &e->installed) &&
                     !same(&r->expected, original))) {
                    p->target = r->object;
                    p->error = REASON_OWNER;
                    return;
                }
                r->track = 1;
                r->first_original = *original;
                r->owners_after = owners | s->component;
                if (s->retirement && same(&r->intended, original))
                    r->owners_after = owners & ~s->component;
            }
        }
        s->related_count = a->count;
        return;
    }
    if (p->sys->legacy_hidi_exact && s->object.kind == OBJ_FILE && s->component == CMP_HIDI &&
        !s->object.value[0] && equal(s->object.name, SETUP_HIDI_IMAGE)) {
        if (!p->sys->legacy_hidi_discovery)
            p->error = REASON_UNQUALIFIED;
        return;
    }
    if (!(p->sys->exact_routes & (1U << s->object.kind)))
        p->error = REASON_UNQUALIFIED;
}

static void change(struct planning *p, struct setup_object o,
                   const struct setup_snapshot *to, unsigned component,
                   enum setup_action action, int ownership, int retirement)
{
    const struct setup_entry *e = observed(p, &o);
    const struct setup_snapshot *from = current(p, &o);
    const struct setup_snapshot *original;
    struct setup_step *s;
    unsigned owners, flags;
    if (p->error != REASON_NONE)
        return;
    p->target = o;
    planned_ownership(p, &o, p->out->count, &original, &owners, &flags);
    if (!known(from) || !known(to) || !known(original)) {
        p->error = REASON_EVIDENCE;
        return;
    }
    if (same(from, to) && action != STEP_INVENTORY &&
        !(retirement && owners))
        return;
    if (e && (e->flags & ENTRY_SHARED) &&
        (!(component & CMP_PROVIDER_MASK) || !same(from, to))) {
        p->error = REASON_OWNER;
        return;
    }
    s = next(p, component);
    if (!s)
        return;
    s->object = o;
    s->expected = *from;
    s->intended = *to;
    s->inverse = *from;
    s->first_original = *original;
    s->action = same(from, to) ? STEP_INVENTORY :
                (action == STEP_INVENTORY ? STEP_WRITE : action);
    s->owners_after = retirement ? 0 : owners | component;
    s->ownership = ownership;
    s->retirement = retirement;
    s->entry_flags = flags;
    if (s->action == STEP_WRITE &&
        (o.kind == OBJ_SERVICE || o.kind == OBJ_START || o.kind == OBJ_SHELL ||
         o.kind == OBJ_SUBTREE || o.kind == OBJ_VALUE ||
         o.kind == OBJ_PACKAGE || o.kind == OBJ_DEVICE ||
         (o.kind == OBJ_FILE && p->sys->legacy_hidi_exact && component == CMP_HIDI &&
          !o.value[0] && equal(o.name, SETUP_HIDI_IMAGE))))
        declare_set(p, s);
    if (s->action == STEP_DEFER_FILE) {
        struct setup_effect *queue = &s->related[0];
        queue->object = o;
        queue->object.kind = OBJ_DEFERRED;
        queue->expected = *current(p, &queue->object);
        if (queue->expected.presence != STATE_ABSENT) {
            p->error = REASON_PENDING;
            return;
        }
        queue->inverse = absent;
        queue->intended = *to;
        if (to->presence == STATE_ABSENT) {
            queue->intended.presence = STATE_PRESENT;
            queue->intended.type = SETUP_DELETE;
        }
        s->related_count = 1;
        p->out->restart = 1;
    }
}

static void boundary(struct planning *p, unsigned components,
                     enum setup_verify forward, enum setup_verify reverse,
                     unsigned inverse_after, unsigned handback,
                     enum setup_verify i2c, enum setup_verify inverse_i2c)
{
    struct setup_step *s = next(p, components);
    if (!s)
        return;
    s->action = STEP_RESTART;
    s->object = object(OBJ_DEFERRED, "", "");
    s->expected = s->intended = s->inverse = s->first_original = absent;
    s->verify = forward;
    s->inverse_verify = reverse;
    s->inverse_after = inverse_after;
    s->handback = handback;
    s->i2c_verify = i2c;
    s->inverse_i2c_verify = inverse_i2c;
    if (i2c != VERIFY_OBJECT || inverse_i2c != VERIFY_OBJECT) {
        s->i2c_input = p->sys->i2c_input;
        s->i2c_timed = p->sys->i2c_keyboard ||
                       (p->sys->os == OS_NT31 && p->sys->nt31_i2c_keyboard) ||
                       (p->sys->legacy_hidi_exact && (p->sys->takeover & CMP_HIDI));
    }
    p->out->restart = 1;
}

static int editable(struct planning *p, const struct setup_entry *e)
{
    if (!e || e->live.presence == STATE_ABSENT)
        return 1;
    if (!(e->flags & ENTRY_SHARED) && (e->flags & ENTRY_OWNED) &&
        same(&e->live, &e->installed))
        return 1;
    p->error = REASON_OWNER;
    return 0;
}

static void hidi_start(struct planning *p, unsigned start, int ownership)
{
    struct setup_snapshot value = dword(start);
    change(p, object(OBJ_VALUE, SETUP_HIDI_KEY, "Start"), &value,
           CMP_HIDI, STEP_WRITE, ownership, 0);
}

static void stop_monitor(struct planning *p, const struct setup_entry *monitor)
{
    struct setup_step *stop = next(p, CMP_COMMON);
    if (!stop)
        return;
    stop->action = STEP_STOP_AGENT;
    stop->object = object(OBJ_PROCESS, monitor->object.name, "");
    stop->first_original = monitor->live;
    stop->expected = stop->inverse = p->sys->agent_running ? monitor->live : absent;
    stop->intended = absent;
}

/* A driver that NT 3.1 to 4.0 keep loaded from a file of one name. The port
 * replaces such a file by one rename, or renames it aside where that is
 * refused, and Windows loads the new one at the next start. */
static int replaced_while_loaded(const struct setup_system *s, const char *name)
{
    unsigned i;
    for (i = 0; s->family == SETUP_NT34 && i < LENGTH(drivers); ++i)
        if (drivers[i].bit != CMP_SERIAL && equal(name, drivers[i].file))
            return 1;
    return 0;
}

/* Such a write takes effect only at the next start. */
static int replaces_loaded(struct planning *p, const struct setup_step *step)
{
    const struct setup_entry *e;
    if (step->action != STEP_WRITE || step->object.kind != OBJ_FILE ||
        !replaced_while_loaded(p->sys, step->object.name))
        return 0;
    e = observed(p, &step->object);
    return e && e->live.presence == STATE_PRESENT && (e->flags & ENTRY_LOADED);
}

static void payload(struct planning *p, const char *name, unsigned component)
{
    struct setup_object o = object(OBJ_FILE, name, "");
    const struct setup_entry *e = observed(p, &o);
    const struct setup_entry *src = lookup(p->sys->sources, p->sys->source_count, &o);
    enum setup_action action = STEP_WRITE;
    p->target = o;
    if (!src || !known(&src->live) || src->live.presence != STATE_PRESENT ||
        src->live.type != SETUP_BACKUP || !src->live.length) {
        p->error = REASON_SOURCE;
        return;
    }
    if (e && same(&e->live, &src->live)) {
        if ((component & LEGACY) && !(e->flags & (ENTRY_OWNED | ENTRY_SHARED))) {
            unsigned before = p->out->count;
            change(p, o, &e->live, component, STEP_INVENTORY, 0, 0);
            if (p->out->count != before)
                p->out->steps[before].entry_flags |= ENTRY_PREEXISTING;
        }
        return;
    }
    if (!(e && (e->flags & ENTRY_REPLACEABLE) && !(e->flags & ENTRY_SHARED)) &&
        !editable(p, e))
        return;
    /* A bus driver that is there is never replaced, running or not: only a
     * removal and a new install change it. One that Setup itself put there
     * stays through an upgrade. */
    if (e && e->live.presence == STATE_PRESENT && equal(name, SETUP_BUS_IMAGE)) {
        if (!(e->flags & ENTRY_OWNED) || (e->flags & ENTRY_SHARED) ||
            !same(&e->live, &e->installed))
            p->error = REASON_UNQUALIFIED;
        return;
    }
    if (p->sys->legacy_hidi_exact && component == CMP_HIDI && equal(name, SETUP_HIDI_IMAGE)) {
        struct setup_object key = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
        const struct setup_snapshot *start = current(p, &key);
        if ((!p->hidi_upgrade_release &&
             (!p->sys->legacy_hidi_stopped || (e && (e->flags & ENTRY_LOADED)))) ||
            !start_value(start, 4) || start->bytes[0] != 4) {
            p->error = REASON_LOADED;
            return;
        }
    } else if (e && e->live.presence == STATE_PRESENT && component == CMP_COMMON &&
               equal(name, "RDCHID\\RDCHMON.EXE")) {
        if (!(e->flags & ENTRY_OWNED) || !p->sys->agent_stop_ready) {
            p->error = REASON_UNQUALIFIED;
            return;
        }
        stop_monitor(p, e);
    } else if (e && (e->flags & ENTRY_LOADED)) {
        if (p->sys->deferred_files)
            action = STEP_DEFER_FILE;
        else if (!replaced_while_loaded(p->sys, name) || !(e->flags & ENTRY_OWNED)) {
            p->error = REASON_UNQUALIFIED;
            return;
        }
    }
    {
        unsigned before = p->out->count;
        change(p, o, &src->live, component, action, 0, 0);
        if (p->out->count != before)
            p->out->steps[before].entry_flags &= ~ENTRY_PREEXISTING;
    }
}

static int shell_intent(const struct setup_entry *e)
{
    return e && (e->flags & (ENTRY_SHELL_INTENT | ENTRY_SHARED)) == ENTRY_SHELL_INTENT &&
           e->owners == CMP_COMMON;
}

/* The image Setup may claim as its own. An unresolved write is settled by
 * the exact live image: the intended image proves the write, the expected
 * one proves it never happened, and any other image is checked against the
 * intended one so the port reports the replacement. */
static const struct setup_snapshot *shell_installed(const struct setup_entry *e, int owned)
{
    if (!shell_intent(e))
        return owned ? &e->installed : NULL;
    if (!same(&e->live, &e->installed) && same(&e->live, &e->old_default))
        return owned ? &e->old_default : NULL;
    return &e->installed;
}

/* Shell items have a single-object write set. An absent expected image
 * permits creation only after the port proves the item is absent. */
static void shell_item(struct planning *p, struct setup_object o,
                       const struct setup_snapshot *desired, int retirement)
{
    const struct setup_entry *e = observed(p, &o);
    int owned = e && (e->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
                e->owners == CMP_COMMON;
    const struct setup_snapshot *installed = e ? shell_installed(e, owned) : NULL;
    struct setup_step *s;
    if (p->error != REASON_NONE ||
        (!retirement && owned && !shell_intent(e) && same(&e->live, desired) &&
         same(&e->installed, desired)))
        return;
    s = next(p, CMP_COMMON);
    if (!s)
        return;
    s->object = o;
    s->action = STEP_WRITE;
    /* An absent item with an unresolved write gets a write of its own: only
     * a completed write supersedes the one the port may still publish. */
    s->expected = shell_intent(e) && e->live.presence == STATE_ABSENT ? absent :
                  installed && (retirement || e->live.presence != STATE_ABSENT) ?
                  *installed : absent;
    s->inverse = s->expected;
    /* An install repeats a recorded write until apply verifies it, so the
     * two recorded images stay the only ones the item can hold. A new
     * command follows on a later run. */
    s->intended = !retirement && shell_intent(e) ? e->installed : *desired;
    s->first_original = e && (owned || retirement || shell_intent(e)) ? e->original : absent;
    s->owners_after = retirement ? 0 : CMP_COMMON;
    s->retirement = retirement;
    if (e)
        s->entry_flags = e->flags;
}

static void registration(struct planning *p, enum setup_kind kind, const char *key,
                         const char *value, unsigned type, const char *text)
{
    struct setup_object o = object(kind, key, value);
    struct setup_snapshot desired = { STATE_PRESENT, 0, 0, { 0 } };
    const struct setup_entry *e = observed(p, &o);
    desired.type = type;
    append(&desired, text);
    if (kind == OBJ_SHELL) {
        shell_item(p, o, &desired, 0);
        return;
    }
    if (same(current(p, &o), &desired))
        return;
    if (e && (e->flags & ENTRY_REPLACEABLE) && !(e->flags & ENTRY_SHARED))
        p->out->consent |= CMP_COMMON;
    else if (!editable(p, e))
        return;
    change(p, o, &desired, CMP_COMMON, STEP_WRITE, 0, 0);
}

/* Entry points per device type. Setup creates one only when the plan
 * installs, or a held upgrade leaves in place, a component whose device
 * type its facts know: an SMBus touch
 * pad, or a serial or USB touch screen. The facts cannot tell a touch pad,
 * a pointing stick or a touch screen behind PS/2 or I2C HID apart; only the
 * running driver knows those. A screen behind I2C HID can need calibration,
 * so its item comes with the I2C HID driver; the calibration program offers
 * only the screens it finds. */
static const struct device_item {
    const char *name, *argument;
    unsigned components;
} device_items[] = {
    { "Touchpad settings", "/touchpad", CMP_SMB },
    { "Calibrate touch screen", "/calibrate", CMP_SERIAL | CMP_HOSTED | CMP_HIDI },
};

static void device_entries(struct planning *p, const char *group, const char *client,
                           unsigned drivers_after)
{
    char command[SETUP_DATA];
    unsigned i, n, k;
    for (i = 0; i < LENGTH(device_items); ++i) {
        const struct device_item *d = &device_items[i];
        struct setup_object o = object(OBJ_SHELL, group, d->name);
        const struct setup_entry *e = observed(p, &o);
        if (drivers_after & d->components) {
            for (n = 0; client[n]; ++n)
                command[n] = client[n];
            command[n++] = ' ';
            for (k = 0; d->argument[k]; ++k)
                command[n++] = d->argument[k];
            command[n] = 0;
            registration(p, OBJ_SHELL, group, d->name, SETUP_COMMAND, command);
        } else if (!p->sys->simple_shell && e &&
                   (((e->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
                     e->owners == CMP_COMMON) || shell_intent(e))) {
            /* The device type is gone: retire the item Setup created. The
             * early-NT list works this out from the plan's items. */
            shell_item(p, o, &e->original, 1);
        }
    }
}

static void common(struct planning *p, unsigned installs)
{
    const char *client = "RDCHCF32.EXE";
    const char *group = "Program Manager\\RDC WinHID";
    const char *startup = "Program Manager\\Startup";
    payload(p, "RDCHID\\SETUP.EXE", CMP_COMMON);
    payload(p, "RDCHID\\RDCHMON.EXE", CMP_COMMON);
    payload(p, "RDCHID\\README.TXT", CMP_COMMON);
    payload(p, "RDCHID\\SETTINGS.TXT", CMP_COMMON);
    if (p->sys->os <= OS_NT35) {
        client = "RDCHCFN.EXE";
        payload(p, "RDCHID\\RDCHCFN.EXE", CMP_COMMON);
    } else {
        payload(p, "RDCHID\\RDCHCF32.EXE", CMP_COMMON);
        payload(p, "System32\\RDCHID.CPL", CMP_COMMON);
    }
    if (setup_start_menu_items(p->sys->simple_shell, p->sys->os, p->sys->shell)) {
        group = "Start Menu\\RDC WinHID";
        startup = "Start Menu\\Startup";
    }
    registration(p, OBJ_SHELL, group, "RDC WinHID Settings", SETUP_COMMAND, client);
    registration(p, OBJ_SHELL, group, "Read Me", SETUP_COMMAND, "README.TXT");
    registration(p, OBJ_SHELL, group, "Uninstall RDC WinHID",
                 SETUP_COMMAND, "SETUP.EXE /uninstall");
    /* A requested driver that is held keeps its earlier installation, as the
     * record keeps its component. So does one whose removal is held. */
    device_entries(p, group, client,
                   installs | (p->out->request.previous & (p->out->request.selected | p->kept)));
    if (!p->sys->startup_disabled)
        registration(p, OBJ_SHELL, startup, "RDCHMON", SETUP_COMMAND, "RDCHMON.EXE");
    if (p->sys->os == OS_NT40) {
        registration(p, OBJ_VALUE, ADD_REMOVE, "DisplayName", SETUP_SZ,
                     "RDC WinHID " RDCH_PRODUCT_VERSION);
        registration(p, OBJ_VALUE, ADD_REMOVE, "UninstallString",
                     SETUP_COMMAND, "SETUP.EXE /uninstall");
    }
}


static int is_setting(const struct driver *d, const char *name)
{
    unsigned i;
    /* The serial port choice and device override are RDCTSER's strings. */
    if (d->bit == CMP_SERIAL && (equal(name, "SerialTouch") || equal(name, "SerialDevice")))
        return 1;
    for (i = 0; i < d->count; ++i)
        if (equal(d->defaults[i].name, name))
            return 1;
    return 0;
}

static int serial_keyboard(const struct planning *);

static void seed_settings(struct planning *p, const struct driver *d)
{
    unsigned i;
    for (i = 0; i < d->count; ++i) {
        const char *name = d->defaults[i].name;
        struct setup_object target = object(OBJ_VALUE, d->parameters, name);
        struct setup_object retained = object(OBJ_VALUE, d->retained, name);
        struct setup_object platform = object(OBJ_VALUE, d->platform_parameters, name);
        const struct setup_entry *e = observed(p, &target);
        const struct setup_entry *saved = observed(p, &retained);
        const struct setup_snapshot *now = current(p, &target);
        const struct setup_snapshot *prior = &absent;
        struct setup_snapshot shipped = dword(d->defaults[i].value);
        struct setup_snapshot desired;
        unsigned before = p->out->count;
        int use_saved = saved && (saved->flags & ENTRY_OWNED) &&
                        saved->live.presence == STATE_PRESENT;
        /* Record 0011 section 7.6.9: a mouse-only RDCTSER until the version
         * has the keyboard stream reading. */
        if (d->bit == CMP_SERIAL && equal(name, "DisableKeyboard")) {
            shipped = dword(serial_keyboard(p) ? 0 : 1);
            /* A retained keyboard stream is not restored on such a version. */
            if (!serial_keyboard(p))
                use_saved = 0;
        }
        /* NT 3.1 takes the I2C keyboard only beside a PS/2 keyboard that
         * serves: the checks before and after the restart know no other. */
        if (d->bit == CMP_HIDI && p->sys->os == OS_NT31 && !p->sys->independent_input &&
            equal(name, "DisableKeyboard")) {
            shipped = dword(1);
            use_saved = 0;
        }
        desired = shipped;
        if (p->sys->takeover & d->bit)
            prior = current(p, &platform);
        if (!known(now) || !known(prior) || (saved && !known(&saved->live))) {
            p->target = !known(now) ? target : !known(prior) ? platform : retained;
            p->error = REASON_EVIDENCE;
            return;
        }
        if (e && (e->flags & ENTRY_SHARED)) {
            if (now->presence == STATE_ABSENT ||
                ((e->flags & ENTRY_OWNED) && same(now, &e->old_default) &&
                 (use_saved || !same(now, &shipped) || prior->presence == STATE_PRESENT)))
                block(p, target, d->bit, REASON_OWNER, 1);
            continue;
        }
        if (use_saved && (saved->flags & ENTRY_SHARED)) {
            block(p, retained, d->bit, REASON_OWNER, 1);
            use_saved = 0;
        }
        if (now->presence == STATE_ABSENT ||
            (e && (e->flags & ENTRY_OWNED) && same(now, &e->old_default))) {
            if (use_saved && !same(&saved->live, &saved->old_default))
                desired = saved->live;
            else if (prior->presence == STATE_PRESENT)
                desired = *prior;
            change(p, target, &desired, d->bit,
                   use_saved || (e && !same(&shipped, &e->old_default)) ?
                   STEP_INVENTORY : STEP_WRITE, 0, 0);
            if (p->out->count != before) {
                struct setup_step *step = &p->out->steps[before];
                step->shipped_default = shipped;
                step->entry_flags |= ENTRY_SETTING;
                if (use_saved)
                    change(p, retained, &absent, d->bit, STEP_WRITE, 0, 1);
            }
        } else if (e && (e->flags & ENTRY_OWNED) && !same(&shipped, &e->old_default)) {
            change(p, target, now, d->bit, STEP_INVENTORY, 0, 0);
            if (p->out->count != before) {
                p->out->steps[before].shipped_default = shipped;
                p->out->steps[before].entry_flags |= ENTRY_SETTING;
                p->out->steps[before].refresh_default = 1;
            }
        }
    }
    for (i = 0; i < p->sys->entry_count; ++i) {
        const struct setup_entry *e = &p->sys->entries[i];
        const struct setup_entry *live;
        struct setup_object target;
        char path[SETUP_NAME];
        unsigned before = p->out->count;
        if (e->object.kind != OBJ_VALUE || e->owners != d->bit ||
            (!equal(e->object.name, d->retained) &&
             !setup_calibration_peer(e->object.name, d->retained, d->parameters, path)) ||
            !(e->flags & ENTRY_OWNED) || !(e->flags & ENTRY_CALIBRATION) ||
            e->live.presence != STATE_PRESENT)
            continue;
        target = object(OBJ_VALUE, equal(e->object.name, d->retained) ? d->parameters : path,
                        e->object.value);
        live = observed(p, &target);
        if ((e->flags & ENTRY_SHARED) || (live && (live->flags & ENTRY_SHARED))) {
            block(p, e->object, d->bit, REASON_OWNER, 1);
            continue;
        }
        if (current(p, &target)->presence == STATE_ABSENT) {
            change(p, target, &e->live, d->bit, STEP_WRITE, 0, 0);
            if (p->out->count != before) {
                p->out->steps[before].entry_flags |= ENTRY_CALIBRATION;
                change(p, e->object, &absent, d->bit, STEP_WRITE, 0, 1);
            }
        }
    }
}

static int i2c_new_takeover(const struct planning *p)
{
    struct setup_object old = object(OBJ_START, "plathidi", "");
    const struct setup_entry *prior = observed(p, &old);
    return (p->sys->takeover & p->sys->handback_ready & CMP_HIDI) &&
           p->sys->independent_input && !(p->sys->os == OS_NT31 && p->sys->stock_ports) &&
           !p->sys->i2c_owner_clear && prior && !(prior->flags & ENTRY_OWNED) &&
           start_value(&prior->live, 3);
}

#define HIDI_NAME(s) s,
static const char *const hidi_values[] = { SETUP_HIDI_VALUES(HIDI_NAME) };
#undef HIDI_NAME

static int exact_hidi(const struct planning *p, const struct driver *d)
{
    return d->bit == CMP_HIDI && p->sys->legacy_hidi_exact;
}

static int hidi_registration_owned(struct planning *p)
{
    struct setup_object key = object(OBJ_KEY, SETUP_HIDI_KEY, "");
    const struct setup_entry *e = observed(p, &key);
    unsigned i;
    int present;
    if (!e || !known(&e->live))
        return 0;
    if (p->sys->legacy_hidi_retained_root) {
        struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
        present = current(p, &start)->presence == STATE_PRESENT;
    } else {
        present = e->live.presence == STATE_PRESENT;
    }
    if (present && !p->sys->legacy_hidi_retained_root &&
        (!(e->flags & ENTRY_OWNED) || (e->flags & ENTRY_SHARED) ||
         e->owners != CMP_HIDI || !same(&e->live, &e->installed) ||
         e->original.presence != STATE_ABSENT || e->live.type != SETUP_KEY_CREATION))
        return 0;
    for (i = 0; i < LENGTH(hidi_values); ++i) {
        struct setup_object value = object(OBJ_VALUE, SETUP_HIDI_KEY, hidi_values[i]);
        e = observed(p, &value);
        if (!e || !known(&e->live) ||
            (present ? (!(e->flags & ENTRY_OWNED) || (e->flags & ENTRY_SHARED) ||
                        e->owners != CMP_HIDI || !same(&e->live, &e->installed) ||
                        e->original.presence != STATE_ABSENT ||
                        e->live.presence != STATE_PRESENT) :
                       (e->live.presence != STATE_ABSENT || (e->flags & ENTRY_OWNED))))
            return 0;
    }
    return 1;
}

static void hidi_stage(struct planning *p, const struct driver *d, int fresh)
{
    unsigned i;
    const char *text[4];
    text[0] = "Pointer Port";
    text[1] = d->image;
    text[2] = "";
    text[3] = d->display;
    for (i = 1; i < LENGTH(hidi_values); ++i) {
        struct setup_snapshot value = dword(1);
        if (i >= 3) {
            value.type = i == 5 ? SETUP_MULTI_SZ : SETUP_SZ;
            value.length = 0;
            append(&value, text[i - 3]);
            if (i == 5)
                append(&value, "");
        }
        if (!fresh) {
            struct setup_object key = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
            struct setup_object field = object(OBJ_VALUE, SETUP_HIDI_KEY, hidi_values[i]);
            const struct setup_snapshot *start = current(p, &key);
            if (!same(current(p, &field), &value) &&
                ((!p->sys->legacy_hidi_stopped && !p->hidi_upgrade_release) ||
                 !start_value(start, 4) || start->bytes[0] != 4)) {
                p->target = field;
                p->error = REASON_LOADED;
                return;
            }
        }
        change(p, object(OBJ_VALUE, SETUP_HIDI_KEY, hidi_values[i]), &value,
               CMP_HIDI, STEP_WRITE, 0, 0);
    }
}

/* The platform's input driver, put there later by hand or given back with
 * this removal, needs the bus driver. */
static int bus_in_use(const struct planning *p)
{
    struct setup_object client = object(OBJ_START, "plathidi", "");
    const struct setup_entry *e = observed(p, &client);
    struct setup_snapshot off = dword(4);
    return e && ((e->live.presence != STATE_ABSENT && !same(&e->live, &off)) ||
                 ((e->flags & ENTRY_OWNED) && e->original.presence != STATE_ABSENT &&
                  !same(&e->original, &off)));
}

/* The bus driver as Setup recorded it, both parts of it. A changed one is
 * somebody else's by now, and one with a record of the platform's Setup is
 * that Setup's. */
static int bus_removable(const struct planning *p)
{
    struct setup_object svc = object(OBJ_SERVICE, SETUP_BUS_NAME, "");
    struct setup_object file = object(OBJ_FILE, SETUP_BUS_IMAGE, "");
    const struct setup_entry *s = observed(p, &svc), *f = observed(p, &file);
    return !p->sys->platform_setup && !bus_in_use(p) && s && f &&
           (s->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED && s->owners == CMP_HIDI &&
           (f->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED && f->owners == CMP_HIDI &&
           s->live.presence == STATE_PRESENT && s->live.type == SETUP_SERVICE_DATA &&
           same(&s->live, &s->installed) && same(&f->live, &f->installed);
}

static void bus_retire(struct planning *p)
{
    struct setup_object part[2];
    int removable = bus_removable(p);
    unsigned i;
    part[0] = object(OBJ_SERVICE, SETUP_BUS_NAME, "");
    part[1] = object(OBJ_FILE, SETUP_BUS_IMAGE, "");
    for (i = 0; i < LENGTH(part); ++i) {
        const struct setup_entry *e = observed(p, &part[i]);
        if (e && (e->flags & ENTRY_OWNED) && (e->owners & CMP_HIDI))
            change(p, part[i], removable ? &e->original : &e->live, CMP_HIDI,
                   removable ? STEP_WRITE : STEP_INVENTORY, 0, 1);
    }
}

/* SCM deletes a running driver's service only at the next restart. So an
 * install registers every service disabled before the first owner write, and
 * an undo gives the ports back and restarts before it deletes one. */
#define START_STAGE 1U
#define START_ENABLE 2U

static void start_driver(struct planning *p, const struct driver *d, unsigned phase)
{
    struct setup_object svc = object(OBJ_SERVICE, d->name, "");
    struct setup_snapshot disabled = service(d, 4);
    struct setup_snapshot enabled = service(d, 1);
    struct setup_snapshot off = dword(4);
    int exact = exact_hidi(p, d);
    struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
    const struct setup_entry *before_plan = observed(p, &svc);
    int staged = phase == START_ENABLE ?
                 !before_plan || before_plan->live.presence == STATE_ABSENT :
                 current(p, exact ? &start : &svc)->presence == STATE_ABSENT;
    struct setup_object old = object(OBJ_START, "i8042prt", "");
    struct setup_object bus = object(OBJ_SERVICE, SETUP_BUS_NAME, "");
    if (p->error != REASON_NONE)
        return;
    p->target = svc;
    if (exact) {
        if (!hidi_registration_owned(p) || (staged && current(p, &svc)->presence != STATE_ABSENT)) {
            p->error = REASON_OWNER;
            return;
        }
    } else if (!editable(p, before_plan))
        return;
    if (d->bit == CMP_HIDI) {
        struct setup_object platform = object(OBJ_START, d->platform, "");
        const struct setup_snapshot *now = current(p, &platform);
        if (!same(now, &off) && now->presence != STATE_ABSENT) {
            p->target = platform;
            p->error = REASON_STAND_DOWN;
            return;
        }
    }
    if (staged && (phase & START_STAGE)) {
        struct setup_object diag = object(OBJ_SUBTREE, d->diagnostics, "");
        unsigned before = p->out->count;
        if (current(p, &diag)->presence == STATE_ABSENT) {
            change(p, diag, &absent, d->bit, STEP_INVENTORY, 0, 0);
            if (p->out->count != before)
                p->out->steps[before].entry_flags |= ENTRY_DIAG_BASELINE;
        }
        if (d->bit == CMP_HIDI && p->sys->i2c_bus_offer &&
            current(p, &bus)->presence == STATE_ABSENT) {
            struct setup_snapshot off_bus = bus_service(4);
            change(p, bus, &off_bus, d->bit, STEP_WRITE, 0, 0);
        }
        if (!exact)
            change(p, svc, &disabled, d->bit, STEP_WRITE, 0, 0);
    } else if (!staged && d->bit == CMP_PS2) {
        const struct setup_entry *stock = observed(p, &old);
        if (!stock || !(stock->flags & ENTRY_OWNED) ||
            !start_value(&stock->live, 4) || stock->live.bytes[0] != 4 ||
            !same(&stock->live, &stock->installed) || !start_value(&stock->original, 3)) {
            p->error = REASON_OWNER;
            return;
        }
    }
    if (exact) {
        if (staged)
            hidi_start(p, 4, 0);
        if (p->error != REASON_NONE)
            return;
        payload(p, d->file, d->bit);
        if (p->error != REASON_NONE)
            return;
        hidi_stage(p, d, staged);
    }
    if (phase & START_STAGE)
        seed_settings(p, d);
    if (!(phase & START_ENABLE) || p->error != REASON_NONE)
        return;
    if (d->bit == CMP_PS2 && staged) {
        if (!start_value(current(p, &old), 3)) {
            p->target = old;
            p->error = REASON_OWNER;
            return;
        }
        /* S0 -> S1 -> S2. Inverse writes return through S3 to S4. */
        change(p, svc, &enabled, d->bit, STEP_WRITE, 1, 0);
        change(p, old, &off, d->bit, STEP_WRITE, 1, 0);
    } else {
        if (d->bit == CMP_HIDI && (p->sys->takeover & d->bit) && !i2c_new_takeover(p)) {
            struct setup_object platform = object(OBJ_START, d->platform, "");
            const struct setup_snapshot *now = current(p, &platform);
            const struct setup_entry *prior = observed(p, &platform);
            if (!prior || !(prior->flags & ENTRY_OWNED) || !(prior->owners & CMP_HIDI) ||
                (prior->flags & ENTRY_SHARED) || !start_value(&prior->original, 3) ||
                !same(now, &prior->installed) ||
                (!same(now, &off) && now->presence != STATE_ABSENT) ||
                !(p->sys->handback_ready & CMP_HIDI)) {
                p->target = platform;
                p->error = REASON_STAND_DOWN;
            } else
                change(p, platform, now, d->bit, STEP_INVENTORY, 0, 0);
        }
        if (d->bit == CMP_HIDI && p->sys->i2c_bus_offer) {
            struct setup_snapshot on = bus_service(1);
            change(p, bus, &on, d->bit, STEP_WRITE, 1, 0);
        }
        if (exact)
            hidi_start(p, 1, 1);
        else
            change(p, svc, &enabled, d->bit, STEP_WRITE, 1, 0);
    }
}

static int hosted_image(const struct setup_entry *e)
{
    unsigned i;
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i)
        if ((e->owners & setup_hosted[i].component) &&
            (equal(e->object.name, setup_hosted[i].image[0]) ||
             equal(e->object.name, setup_hosted[i].image[1])))
            return 1;
    return 0;
}

static int touch_image(const struct setup_entry *e)
{
    return e->object.kind == OBJ_FILE && !e->object.value[0] &&
           (((e->owners & CMP_SERIAL) &&
             (equal(e->object.name, SETUP_TSER_IMAGE) || equal(e->object.name, SETUP_TSER_IMAGE_B))) ||
            hosted_image(e));
}

/* The retirement plan disables the driver and restarts before it removes
 * the image, so the image is no longer loaded then. The real port must
 * still prove unload; for a touch generation that is the reference rule
 * over every bootable set. */
static int unloads_for_retirement(const struct planning *p, const struct setup_entry *e)
{
    unsigned i;
    if (e->object.kind != OBJ_FILE)
        return 0;
    for (i = 0; p->sys->family == SETUP_NT34 && !p->sys->deferred_files && i < LENGTH(drivers); ++i)
        if ((p->sys->recorded_components & drivers[i].bit) && !exact_hidi(p, &drivers[i]) &&
            equal(e->object.name, drivers[i].file))
            return 1;
    return (p->sys->legacy_hidi_exact && p->sys->legacy_hidi_ready &&
            (p->sys->recorded_components & CMP_HIDI) && equal(e->object.name, SETUP_HIDI_IMAGE)) ||
           (p->sys->touch_route && touch_image(e));
}

static enum setup_reason undo_reason(struct planning *p, const struct setup_entry *e)
{
    if (!(e->flags & ENTRY_OWNED) || (e->flags & ENTRY_SHARED) ||
        (!same(&e->live, &e->original) && !same(&e->live, &e->installed)))
        return REASON_OWNER;
    if (e->object.kind == OBJ_FILE && (e->flags & ENTRY_LOADED) &&
        !same(&e->live, &e->original) && !p->sys->deferred_files &&
        !unloads_for_retirement(p, e))
        return REASON_LOADED;
    return REASON_NONE;
}

static void undo(struct planning *p, const struct setup_entry *e, unsigned component)
{
    enum setup_action action = STEP_WRITE;
    /* The real port must still prove unload and boot-image reachability. */
    if (e->object.kind == OBJ_FILE && (e->flags & ENTRY_LOADED) &&
        !unloads_for_retirement(p, e))
        action = STEP_DEFER_FILE;
    change(p, e->object, &e->original, component, action, 0, 1);
}

static struct setup_object old_owner(const struct driver *d)
{
    return object(OBJ_START, d->bit == CMP_PS2 ? "i8042prt" : d->platform, "");
}

static int removed_i2c_owner(const struct driver *d, const struct setup_entry *e)
{
    return d->bit == CMP_HIDI && e && (e->flags & ENTRY_OWNED) &&
           e->installed.presence == STATE_ABSENT && e->live.presence == STATE_ABSENT;
}

static int stop_driver(struct planning *p, const struct driver *d)
{
    if (setup_hosted_of(d->bit))
        return stop_hosted(p, setup_hosted_of(d->bit));
    {
    struct setup_object svc = object(OBJ_SERVICE, d->name, "");
    struct setup_object old = old_owner(d);
    const struct setup_entry *prior = observed(p, &old), *installed = observed(p, &svc);
    struct setup_snapshot disabled;
    int exact = exact_hidi(p, d);
    int verified = (p->sys->handback_verified & d->bit) != 0;
    if (exact) {
        struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
        const struct setup_entry *entry = observed(p, &start);
        int restore_platform = prior && (prior->flags & ENTRY_OWNED) &&
            !removed_i2c_owner(d, prior);
        if (!verified && restore_platform && start_value(&prior->original, 3) &&
            !p->sys->legacy_hidi_timed_takeover) {
            p->error = REASON_UNQUALIFIED;
            return 0;
        }
        if (!verified && !restore_platform && !p->sys->i2c_client_released) {
            p->error = REASON_STAND_DOWN;
            return 0;
        }
        if (!verified && p->sys->i2c_input.kind != OBJ_DEVICE) {
            p->error = REASON_EVIDENCE;
            return 0;
        }
        if (!hidi_registration_owned(p) || !entry ||
            !start_value(&entry->live, verified ? 4 : 1) ||
            (verified && entry->live.bytes[0] != 4)) {
            p->error = REASON_OWNER;
            return 0;
        }
    } else if (installed && installed->live.presence == STATE_PRESENT &&
        (!editable(p, installed) || installed->live.type != SETUP_SERVICE_DATA ||
         installed->live.length < 3 || (verified && installed->live.bytes[0] != 4))) {
        p->error = REASON_OWNER;
        return 0;
    }
    if (d->bit == CMP_PS2 || (prior && (prior->flags & ENTRY_OWNED))) {
        if (verified) {
            const struct setup_snapshot *now = current(p, &old);
            if (!removed_i2c_owner(d, prior) &&
                (!start_value(now, 3) ||
                 (prior && (prior->flags & ENTRY_OWNED) && !same(now, &prior->original)))) {
                p->error = REASON_OWNER;
                return 0;
            }
        } else if (!prior || !(prior->flags & ENTRY_OWNED) ||
                   (prior->flags & ENTRY_SHARED) ||
                   !start_value(&prior->original, 3) ||
                   (!same(&prior->live, &prior->original) &&
                    (!same(&prior->live, &prior->installed) ||
                     (!removed_i2c_owner(d, prior) &&
                      (!start_value(&prior->live, 4) || prior->live.bytes[0] != 4)))) ||
                   (d->bit != CMP_PS2 && !(p->sys->handback_ready & d->bit))) {
            p->error = REASON_OWNER;
            return 0;
        } else if (d->bit == CMP_PS2) {
            change(p, old, &prior->original, d->bit, STEP_WRITE, 1, 0);
        } else if (!(prior->owners & d->bit) || same(&prior->live, &prior->original)) {
            p->error = REASON_OWNER;
            return 0;
        }
    }
    if (verified)
        return 0;
    if (exact) {
        hidi_start(p, 4, 1);
        return 1;
    }
    if (!installed || installed->live.presence != STATE_PRESENT) {
        p->error = REASON_EVIDENCE;
        return 0;
    }
    disabled = installed->live;
    disabled.bytes[0] = 4;
    change(p, svc, &disabled, d->bit, STEP_WRITE, 1, 0);
    if (d->bit == CMP_HIDI && bus_removable(p)) {
        struct setup_object bus = object(OBJ_SERVICE, SETUP_BUS_NAME, "");
        disabled = observed(p, &bus)->live;
        disabled.bytes[0] = 4;
        change(p, bus, &disabled, d->bit, STEP_WRITE, 1, 0);
    }
    return 1;
    }
}

static const struct setup_object identity_value = {
    OBJ_VALUE, "Software\\RDC\\WinHid", "InstallationIdentity"
};

static void retire_calibration_bindings(struct planning *p, const struct driver *d, int purge)
{
    const struct setup_entry *entry, *saved;
    struct setup_object export;
    char path[SETUP_NAME];
    unsigned pass, i, before;

    /* Export every owned value before removing the first source value.
     * Put backup removal ahead of canonical removal across all bindings. */
    for (pass = 0; pass < 3; ++pass)
        for (i = 0; i < p->sys->entry_count; ++i) {
            entry = &p->sys->entries[i];
            if (entry->object.kind != OBJ_VALUE || entry->live.presence != STATE_PRESENT ||
                !(entry->flags & ENTRY_CALIBRATION))
                continue;
            if (setup_calibration_peer(entry->object.name, d->retained, d->parameters, path)) {
                if (purge && pass && (pass == 1) == equal(entry->object.value, "TouchCalBackup")) {
                    if (entry->owners != d->bit ||
                        (entry->flags & (ENTRY_OWNED | ENTRY_SHARED)) != ENTRY_OWNED)
                        block(p, entry->object, d->bit, REASON_OWNER, 1);
                    else
                        change(p, entry->object, &absent, d->bit, STEP_WRITE, 0, 1);
                }
                continue;
            }
            if (!setup_calibration_peer(entry->object.name, d->parameters, d->retained, path))
                continue;
            if (entry->owners != d->bit ||
                (entry->flags & (ENTRY_OWNED | ENTRY_SHARED)) != ENTRY_OWNED ||
                entry->original.presence != STATE_ABSENT) {
                if (!pass)
                    block(p, entry->object, d->bit, REASON_OWNER, 1);
                continue;
            }
            if (!pass && !purge) {
                export = object(OBJ_VALUE, path, entry->object.value);
                saved = observed(p, &export);
                if (saved && saved->live.presence != STATE_ABSENT &&
                    (saved->owners != d->bit ||
                     (saved->flags & (ENTRY_OWNED | ENTRY_SHARED)) != ENTRY_OWNED ||
                     !same(&saved->live, &entry->live))) {
                    block(p, export, d->bit, REASON_OWNER, 1);
                    continue;
                }
                before = p->out->count;
                change(p, export, &entry->live, d->bit, STEP_INVENTORY, 0, 0);
                if (p->out->count != before)
                    p->out->steps[before].entry_flags |= ENTRY_CALIBRATION;
            }
            if (pass && (pass == 1) == equal(entry->object.value, "TouchCalBackup"))
                change(p, entry->object, &absent, d->bit, STEP_WRITE, 0, 1);
        }
}

static void retire_driver(struct planning *p, const struct driver *d, int purge)
{
    struct setup_object svc = object(OBJ_SERVICE, d->name, "");
    struct setup_object file = object(OBJ_FILE, d->file, "");
    struct setup_object diag = object(OBJ_SUBTREE, d->diagnostics, "");
    struct setup_object old = old_owner(d);
    const struct setup_hosted *h = setup_hosted_of(d->bit);
    int exact = exact_hidi(p, d);
    const struct setup_entry *reg = exact ? NULL : observed(p, &svc);
    const struct setup_entry *image = observed(p, &file);
    const struct setup_entry *diagnostics = observed(p, &diag);
    const struct setup_entry *prior = observed(p, &old);
    unsigned i, blocked = p->out->blocked_count;
    enum setup_reason reason;
#ifndef SETUP_INF_ENGINE
    /* A record a driver wrote that could only be seen, not saved, in a
     * service Setup made: it goes with the service key. */
    int goes_with_key = diagnostics && diagnostics->live.presence == STATE_PRESENT &&
        !diagnostics->live.type && !diagnostics->live.length &&
        !(diagnostics->flags & ENTRY_SHARED) && diagnostics->original.presence != STATE_PRESENT &&
        reg && (reg->flags & ENTRY_OWNED) && reg->original.presence == STATE_ABSENT;
#else
    const int goes_with_key = 0;
#endif
    int driver_diagnostics = diagnostics &&
        (diagnostics->flags & (ENTRY_DIAG_BASELINE | ENTRY_DIAG_WRITER)) ==
            (ENTRY_DIAG_BASELINE | ENTRY_DIAG_WRITER) &&
        !(diagnostics->flags & ENTRY_SHARED) && diagnostics->original.presence == STATE_ABSENT &&
        diagnostics->installed.presence == STATE_ABSENT;
    if (exact && (!p->sys->legacy_hidi_ready || !hidi_registration_owned(p))) {
        block(p, svc, d->bit, REASON_UNQUALIFIED, 1);
        return;
    }
    /* The deletion of the service would take foreign content with it. */
    if (d->bit == CMP_SERIAL &&
        (p->sys->serial_key & (SERIAL_KEY_FOREIGN | SERIAL_KEY_UNREAD)))
        block(p, object(OBJ_KEY, SETUP_TSER_KEY, ""), d->bit,
              p->sys->serial_key & SERIAL_KEY_FOREIGN ? REASON_OWNER : REASON_EVIDENCE, 1);
    if (d->bit & TOUCH) {
        /* A generation Setup does not own is never touched. */
        unsigned g;
        for (g = 0; g < 2; ++g) {
            struct setup_object o = object(OBJ_FILE, h ? h->image[g] : tser_images[g], "");
            const struct setup_entry *e = observed(p, &o);
            if (e && (e->flags & ENTRY_OWNED) &&
                ((reason = undo_reason(p, e)) != REASON_NONE || e->owners != d->bit))
                block(p, o, d->bit, reason == REASON_NONE ? REASON_OWNER : reason, 1);
        }
    } else if (image && (image->live.presence != STATE_ABSENT || (image->flags & ENTRY_OWNED))) {
        reason = undo_reason(p, image);
        if (reason != REASON_NONE || image->owners != d->bit)
            block(p, file, d->bit, reason == REASON_NONE ? REASON_OWNER : reason, 1);
    }
    if (reg && (reg->live.presence != STATE_ABSENT || (reg->flags & ENTRY_OWNED)) &&
        ((reason = undo_reason(p, reg)) != REASON_NONE || reg->owners != d->bit ||
         (d->bit == CMP_HIDI && prior && (prior->flags & ENTRY_OWNED) &&
          reg->original.presence == STATE_PRESENT &&
          (reg->original.type != SETUP_SERVICE_DATA || reg->original.length < 3 ||
           reg->original.bytes[0] != 4))))
        block(p, svc, d->bit, reason == REASON_NONE ? REASON_OWNER : reason, 1);
    if (prior && (prior->flags & ENTRY_OWNED) && prior->owners != d->bit)
        block(p, old, d->bit, REASON_OWNER, 1);
    if (h) {
        /* Values changed since Setup wrote them are somebody else's. */
        static const char *const names[] = { "HardwareIds", "ImagePath" };
        char key[SETUP_NAME];
        for (i = 0; i < LENGTH(names) || setup_hosted_class(setup_hosted_ids(p->sys, h), h, i - LENGTH(names), key); ++i) {
            int own = i < LENGTH(names);
            struct setup_object o = object(OBJ_VALUE, own ? h->key : key, own ? names[i] : "Class");
            const struct setup_entry *e = observed(p, &o);
            if (e && e->live.presence != STATE_ABSENT &&
                ((reason = undo_reason(p, e)) != REASON_NONE || !(e->flags & ENTRY_OWNED)))
                block(p, o, d->bit, reason == REASON_NONE ? REASON_OWNER : reason, 1);
        }
    }
    if (diagnostics && !goes_with_key &&
        (diagnostics->live.presence != STATE_ABSENT || (diagnostics->flags & ENTRY_OWNED)) &&
        ((!driver_diagnostics && undo_reason(p, diagnostics) != REASON_NONE) ||
         diagnostics->owners != d->bit ||
         (diagnostics->live.presence == STATE_PRESENT &&
          (diagnostics->live.type != SETUP_BACKUP || !diagnostics->live.length)) ||
         !known(&diagnostics->original) ||
         (diagnostics->original.presence == STATE_PRESENT &&
          (diagnostics->original.type != SETUP_BACKUP || !diagnostics->original.length ||
           !reg || reg->original.presence != STATE_PRESENT))))
        block(p, diag, d->bit, REASON_OWNER, 1);
    retire_calibration_bindings(p, d, purge);
    for (i = 0; i < p->sys->entry_count; ++i) {
        const struct setup_entry *e = &p->sys->entries[i];
        char target[SETUP_NAME];
        int calibration = (e->flags & ENTRY_CALIBRATION) != 0;
        int user;
        if (e->object.kind == OBJ_KEY || e->live.presence == STATE_ABSENT ||
            (calibration && e->object.kind == OBJ_VALUE &&
             setup_calibration_peer(e->object.name, d->parameters, d->retained, target)))
            continue;
        if (purge && e->object.kind == OBJ_VALUE && equal(e->object.name, d->retained) &&
            (e->flags & ENTRY_OWNED)) {
            if (e->flags & ENTRY_SHARED)
                block(p, e->object, d->bit, REASON_OWNER, 1);
            else
                change(p, e->object, &absent, d->bit, STEP_WRITE, 0, 1);
        }
        if (under(e->object.name, d->diagnostics) && e != diagnostics &&
            (!diagnostics || diagnostics->live.presence != STATE_PRESENT ||
             (e->flags & (ENTRY_SHARED | ENTRY_EFFECT)) ||
             (!driver_diagnostics && (!(e->flags & ENTRY_OWNED) || e->owners != d->bit ||
                                      e->original.presence == STATE_PRESENT))))
            block(p, e->object, d->bit, REASON_OWNER, 1);
        if (!under(e->object.name, d->parameters))
            continue;
        if ((e->flags & (ENTRY_OWNED | ENTRY_EFFECT)) == (ENTRY_OWNED | ENTRY_EFFECT) &&
            (!equal(e->object.name, d->parameters) ||
             (!is_setting(d, e->object.value) && !calibration)))
            continue; /* The independent effect is handled below. */
        /* A setting that was there before Setup came. The service key goes
         * with the service Setup registered, so the value moves to the kept
         * settings, or goes with them on a purge. */
        user = e->object.kind == OBJ_VALUE && equal(e->object.name, d->parameters) &&
               is_setting(d, e->object.value) && !calibration &&
               !(e->flags & (ENTRY_OWNED | ENTRY_SHARED | ENTRY_EFFECT)) && known(&e->live) &&
               reg && (reg->flags & ENTRY_OWNED) && reg->original.presence == STATE_ABSENT;
        if (e->object.kind != OBJ_VALUE || !equal(e->object.name, d->parameters) ||
            (!is_setting(d, e->object.value) && !calibration) ||
            (!user && !(e->flags & ENTRY_OWNED)) || (e->flags & ENTRY_SHARED) ||
            !known(&e->live) || (!user && !known(&e->original)) ||
            (!user && e->original.presence == STATE_PRESENT && !same(&e->live, &e->installed))) {
            block(p, e->object, d->bit, REASON_OWNER, 1);
            continue;
        }
        {
            const struct setup_snapshot *original;
            unsigned owners, flags;
            planned_ownership(p, &e->object, p->out->count, &original, &owners, &flags);
            if (owners & ~d->bit)
                continue;
        }
        if (!purge) {
            struct setup_object export = object(OBJ_VALUE, d->retained, e->object.value);
            const struct setup_entry *saved = observed(p, &export);
            unsigned before = p->out->count;
            if (saved && ((saved->flags & ENTRY_SHARED) ||
                (saved->live.presence != STATE_ABSENT &&
                 (!(saved->flags & ENTRY_OWNED) ||
                  (calibration && (saved->owners != d->bit || !same(&saved->live, &e->live))))))) {
                block(p, export, d->bit, REASON_OWNER, 1);
                continue;
            }
            change(p, export, &e->live, d->bit, STEP_INVENTORY, 0, 0);
            if (p->out->count != before) {
                p->out->steps[before].entry_flags |= e->flags & (ENTRY_SETTING | ENTRY_CALIBRATION);
                p->out->steps[before].shipped_default = e->old_default;
                if (!known(&e->old_default))
                    p->out->steps[before].shipped_default = absent;
            }
        }
        if (!user && e->original.presence == STATE_PRESENT && reg &&
            reg->original.presence == STATE_ABSENT) {
            block(p, e->object, d->bit, REASON_OWNER, 1);
            continue;
        }
        change(p, e->object, user ? &absent : &e->original, d->bit, STEP_WRITE, 0, 1);
    }
    if (p->out->blocked_count != blocked)
        return;
#ifndef SETUP_INF_ENGINE
    if (goes_with_key && (diagnostics->flags & ENTRY_OWNED)) {
        unsigned before = p->out->count;
        change(p, diag, current(p, &diag), d->bit, STEP_INVENTORY, 0, 0);
        if (p->out->count != before)
            p->out->steps[before].owners_after = 0;
    } else
#endif
    if (diagnostics && !goes_with_key && (diagnostics->flags & ENTRY_OWNED))
        change(p, diag, &diagnostics->original, d->bit, STEP_WRITE, 0, 1);
    if (exact) {
        /* Keep the explicit disabled Start until the other fields are gone.
         * An inverse recreates Start disabled before restoring those fields. */
        for (i = 1; i < LENGTH(hidi_values); ++i) {
            struct setup_object value = object(OBJ_VALUE, SETUP_HIDI_KEY, hidi_values[i]);
            change(p, value, &absent, d->bit, STEP_WRITE, 0, 1);
        }
        change(p, object(OBJ_VALUE, SETUP_HIDI_KEY, "Start"), &absent,
               d->bit, STEP_WRITE, 0, 1);
    }
    if (h) {
        /* Start 4 stays until the other fields are gone. */
        char key[SETUP_NAME];
        for (i = 0; setup_hosted_class(setup_hosted_ids(p->sys, h), h, i, key); ++i)
            change(p, object(OBJ_VALUE, key, "Class"), &absent, d->bit,
                   STEP_WRITE, 0, 1);
        change(p, object(OBJ_VALUE, h->key, "HardwareIds"), &absent, d->bit,
               STEP_WRITE, 0, 1);
        change(p, object(OBJ_VALUE, h->key, "ImagePath"), &absent, d->bit,
               STEP_WRITE, 0, 1);
        change(p, object(OBJ_VALUE, h->key, "Start"), &absent, d->bit,
               STEP_WRITE, 0, 1);
    }
    /* SCM deletes the whole service key, so Setup's subkeys go first. */
    if (d->bit == CMP_SERIAL)
        retire_keys(p, d->bit, 0, SETUP_TSER_KEY);
    if (reg && (reg->flags & ENTRY_OWNED))
        change(p, svc, &reg->original, d->bit, STEP_WRITE, 0, 1);
    if (d->bit & TOUCH) {
        /* Both generations. The adapter holds a deletion while any
         * bootable control set still names the image. */
        p->retained |= retained_generations(p, h ? h->image : tser_images,
                                            h ? h->reference : tser_refs, -1,
                                            -1, d->bit, (p->out->request.previous & d->bit) != 0);
    } else if (image && (image->flags & ENTRY_OWNED)) {
        if (image->flags & ENTRY_PREEXISTING)
            change(p, file, &image->live, d->bit, STEP_INVENTORY, 0, 1);
        else
            undo(p, image, d->bit);
    }
    if (d->bit == CMP_HIDI)
        bus_retire(p);
    if (prior && (prior->flags & ENTRY_OWNED) && !removed_i2c_owner(d, prior))
        change(p, old, &prior->original, d->bit, STEP_INVENTORY, 0, 1);
    for (i = 0; i < p->sys->entry_count; ++i) {
        const struct setup_entry *e = &p->sys->entries[i];
        const struct setup_snapshot *original;
        char retained[SETUP_NAME];
        unsigned owners, flags;
        if (!(e->flags & ENTRY_OWNED) || !(e->owners & d->bit) || e == diagnostics ||
            e->object.kind == OBJ_KEY ||
            (e->object.kind == OBJ_VALUE &&
             (equal(e->object.name, d->retained) ||
              ((e->flags & ENTRY_CALIBRATION) &&
               setup_calibration_peer(e->object.name, d->retained, d->parameters, retained)) ||
              (equal(e->object.value, "ConnectMultiplePorts") &&
               (equal(e->object.name, KEYBOARD_CLASS) || equal(e->object.name, POINTER_CLASS))))))
            continue;
        planned_ownership(p, &e->object, p->out->count, &original, &owners, &flags);
        if (!(owners & d->bit))
            continue;
        reason = undo_reason(p, e);
        if (reason != REASON_NONE || !known(original) ||
            ((under(e->object.name, d->parameters) || under(e->object.name, d->diagnostics)) &&
             original->presence == STATE_PRESENT && (!reg || reg->original.presence != STATE_PRESENT)) ||
            (!same(current(p, &e->object), &e->live) &&
             !same(current(p, &e->object), original))) {
            block(p, e->object, d->bit, reason == REASON_NONE ? REASON_OWNER : reason, 1);
        } else if (owners & ~d->bit) {
            unsigned before = p->out->count;
            change(p, e->object, current(p, &e->object), d->bit, STEP_INVENTORY, 0, 0);
            if (p->out->count != before)
                p->out->steps[before].owners_after = owners & ~d->bit;
        } else {
            undo(p, e, d->bit);
        }
    }
}

static int class_write(const struct setup_step *s)
{
    return s->action == STEP_WRITE && s->object.kind == OBJ_VALUE &&
           equal(s->object.value, "ConnectMultiplePorts") &&
           (equal(s->object.name, KEYBOARD_CLASS) || equal(s->object.name, POINTER_CLASS));
}

static const struct setup_entry *class_entry(struct planning *p, const char *key)
{
    struct setup_object o = object(OBJ_VALUE, key, "ConnectMultiplePorts");
    return observed(p, &o);
}

static void class_value(struct planning *p, const char *key, unsigned added,
                        unsigned retiring)
{
    struct setup_object o = object(OBJ_VALUE, key, "ConnectMultiplePorts");
    const struct setup_entry *e = class_entry(p, key);
    struct setup_snapshot enabled = dword(1);
    unsigned owners = e && (e->flags & ENTRY_OWNED) ? e->owners : 0;
    unsigned required, i;
    unsigned before = p->out->count;
    for (i = before; i; --i)
        if (same_object(&p->out->steps[i - 1].object, &o)) {
            owners = p->out->steps[i - 1].owners_after;
            break;
        }
    required = (owners | added) & ~retiring;
    if (!(added | (owners & retiring)))
        return;
    if (owners && i == 0 &&
        ((e->flags & ENTRY_SHARED) || !same(current(p, &o), &e->installed))) {
        p->error = REASON_CLASS;
        return;
    }
    if (required) {
        if (required != owners && (!e || !(e->flags & ENTRY_SHARED)))
            change(p, o, &enabled, required, STEP_INVENTORY, 0, 0);
    } else {
        int shared = equal(key, KEYBOARD_CLASS) ? p->sys->keyboard_shared : p->sys->pointer_shared;
        /* The other driver's port would be lost with the original value. */
        change(p, o, shared && start_value(current(p, &o), 1) ? current(p, &o) : &e->original,
               owners, STEP_INVENTORY, 0, 1);
    }
    if (p->out->count != before)
        p->out->steps[before].owners_after = required;
}

static unsigned class_hold(struct planning *p, const char *key, unsigned retiring,
                           unsigned added)
{
    const struct setup_entry *e = class_entry(p, key);
    unsigned affected;
    if (!e || !(e->flags & ENTRY_OWNED))
        return 0;
    affected = e->owners & retiring;
    if (affected &&
        ((e->flags & ENTRY_SHARED) || !same(&e->live, &e->installed) ||
         (!((e->owners | added) & ~retiring) && !same(&e->live, &e->original) &&
          (affected & ~p->sys->class_restore_safe)))) {
        block(p, e->object, affected, REASON_CLASS, 1);
        return affected;
    }
    return 0;
}

static int common_owned(const struct planning *p, const struct setup_entry *e)
{
    const struct setup_snapshot *original;
    unsigned owners, flags;
    if (!(e->flags & ENTRY_OWNED) || !(e->owners & CMP_COMMON))
        return 0;
    planned_ownership(p, &e->object, p->out->count, &original, &owners, &flags);
    return owners == CMP_COMMON;
}

static void retire_common(struct planning *p, int purge)
{
    struct setup_object worker = object(OBJ_FILE, "RDCHID\\SETUP.EXE", "");
    struct setup_object agent = object(OBJ_FILE, "RDCHID\\RDCHMON.EXE", "");
    const struct setup_entry *setup = observed(p, &worker);
    const struct setup_entry *monitor = observed(p, &agent);
    /* The running installed Setup, which Setup put there: it is renamed
     * aside and deleted at the next restart, or left where it cannot be. */
    int running = setup && p->sys->launched_installed_setup && !p->sys->self_remove_ready &&
                  setup->original.presence == STATE_ABSENT &&
                  setup->live.presence == STATE_PRESENT;
    int moved = running && p->sys->self_rename_ready;
    int leftover = running && !moved;
    unsigned i, pass, before = p->out->blocked_count;
    for (i = 0; i < p->sys->entry_count; ++i) {
        const struct setup_entry *e = &p->sys->entries[i];
        enum setup_reason reason;
        if (e->object.kind == OBJ_KEY ||
            (!purge && same_object(&e->object, &identity_value)) || !common_owned(p, e))
            continue;
        if (e->object.kind == OBJ_SHELL && e->object.value[0])
            continue;
        reason = undo_reason(p, e);
        if (running && e == setup && reason == REASON_LOADED)
            reason = REASON_NONE;
        if (reason == REASON_NONE && e == setup && (e->flags & ENTRY_LOADED) &&
            !same(&e->live, &e->original) && !p->sys->self_remove_ready && !running)
            reason = REASON_RECOVERY;
        if (reason == REASON_NONE && e != setup && e != monitor &&
            e->object.kind == OBJ_FILE && (e->flags & ENTRY_LOADED) &&
            !same(&e->live, &e->original))
            reason = REASON_LOADED;
        if ((reason == REASON_NONE || reason == REASON_LOADED) && e == monitor &&
            (e->flags & ENTRY_LOADED) && p->sys->agent_stop_ready)
            continue;
        if (reason != REASON_NONE)
            block(p, e->object, CMP_COMMON, reason, 1);
    }
    if (monitor && (monitor->flags & ENTRY_OWNED) &&
        monitor->live.presence == STATE_PRESENT && !p->sys->agent_stop_ready)
        block(p, agent, CMP_COMMON, REASON_UNQUALIFIED, 1);
    if (before != p->out->blocked_count)
        return;
    if (p->sys->simple_shell)
        shell_item(p, object(OBJ_SHELL, "RDC WinHID", "Uninstall RDC WinHID"), &absent, 1);
    if (monitor && (monitor->flags & ENTRY_OWNED) && monitor->live.presence == STATE_PRESENT)
        stop_monitor(p, monitor);
    for (pass = 0; pass < 4; ++pass)
        for (i = 0; i < p->sys->entry_count; ++i) {
            const struct setup_entry *e = &p->sys->entries[i];
            int shell = e->object.kind == OBJ_SHELL && e->object.value[0];
            /* The Program Manager item retires before the Add/Remove entry,
             * so a held item leaves both retry routes in place. */
            unsigned order = equal(e->object.value, "Uninstall RDC WinHID") ? 2 :
                             equal(e->object.name, ADD_REMOVE) ? 3 :
                             e->object.kind == OBJ_FILE ? 1 : 0;
            if (!(common_owned(p, e) || (shell && shell_intent(e))) ||
                e == setup || e->object.kind == OBJ_KEY ||
                (!purge && same_object(&e->object, &identity_value)) || order != pass)
                continue;
            if (shell) {
                if (!p->sys->simple_shell)
                    shell_item(p, e->object, &e->original, 1);
            }
            else if (e == monitor)
                change(p, e->object, &e->original, CMP_COMMON, STEP_WRITE, 0, 1);
            else
                undo(p, e, CMP_COMMON);
        }
    if (setup && (setup->flags & ENTRY_OWNED)) {
        unsigned before_setup = p->out->count;
        if (leftover)
            change(p, worker, &setup->live, CMP_COMMON, STEP_INVENTORY, 0, 1);
        else if (moved)
            change(p, worker, &setup->original, CMP_COMMON, STEP_WRITE, 0, 1);
        else
            undo(p, setup, CMP_COMMON);
        if (p->out->count != before_setup &&
            p->out->steps[before_setup].action == STEP_DEFER_FILE)
            p->out->steps[before_setup].final_deferred = 1;
    }
}

static unsigned key_depth(const char *name)
{
    unsigned depth = 1;
    while (*name)
        if (*name++ == '\\')
            ++depth;
    return depth;
}

static void retire_keys(struct planning *p, unsigned retiring, int purge, const char *within)
{
    unsigned i, depth = 0;
    if (!within && (retiring & CMP_HIDI) && p->sys->legacy_hidi_retained_root) {
        struct setup_object root = object(OBJ_KEY, SETUP_HIDI_KEY, "");
        const struct setup_entry *entry = observed(p, &root);
        struct setup_step *step;
        if (!entry || entry->live.type != SETUP_KEY_CREATION) {
            p->target = root;
            p->error = REASON_OWNER;
            return;
        }
        /* The receipt attributes the root without granting removal ownership. */
        step = next(p, CMP_HIDI);
        if (!step)
            return;
        step->object = root;
        step->action = STEP_WRITE;
        step->retirement = 1;
        step->entry_flags = ENTRY_EFFECT;
        step->first_original = step->intended = absent;
        step->expected = step->inverse = entry->live;
    }
    for (i = 0; i < p->sys->entry_count; ++i) {
        const struct setup_entry *e = &p->sys->entries[i];
        if (e->object.kind == OBJ_KEY && (e->owners & retiring) &&
            (!within || under(e->object.name, within)) &&
            key_depth(e->object.name) > depth)
            depth = key_depth(e->object.name);
    }
    for (; depth; --depth)
        for (i = 0; i < p->sys->entry_count; ++i) {
            const struct setup_entry *e = &p->sys->entries[i];
            unsigned owners, flags, before;
            const struct setup_snapshot *original;
            if (e->object.kind != OBJ_KEY || !(e->owners & retiring) ||
                (within && !under(e->object.name, within)) ||
                key_depth(e->object.name) != depth)
                continue;
            planned_ownership(p, &e->object, p->out->count, &original, &owners, &flags);
            if (!(owners & retiring))
                continue;
            before = p->out->count;
            if (owners & ~retiring) {
                change(p, e->object, current(p, &e->object), owners & retiring,
                       STEP_INVENTORY, 0, 1);
                if (p->out->count != before)
                    p->out->steps[before].owners_after = owners & ~retiring;
            } else {
                struct setup_step *step = next(p, owners & retiring);
                if (!step)
                    return;
                step->object = e->object;
                step->action = STEP_WRITE;
                step->retirement = 1;
                step->entry_flags = flags;
                step->first_original = step->intended = absent;
                step->expected = step->inverse = e->installed;
                /* The installation identity still binds retained settings to
                 * this record. Keep its ancestors eligible for a later purge. */
                if (!purge && (owners & CMP_COMMON) &&
                    under(identity_value.name, e->object.name))
                    step->owners_after = CMP_COMMON;
            }
        }
}

/* Record 0011 section 7.6.9: serial touch (RDCTSER through SCM) and hosted
 * USB touch (Drivers\RDCTOUCH under the rdc-winwdm host) on NT 3.1 to 4.0.
 * Each component has two image generations; the single ImagePath selects
 * one and is the commit. An unselected generation is retained while any
 * bootable control set names it with a Start below 4. */

/* Guest readings flip one entry: index by setup_os. NT 3.1 to 4.0 have the
 * hosted keyboard and pointer reading. No version has the serial keyboard
 * stream reading. */
static const unsigned char touch_qualification[] = {
    0,                       /* OS_OTHER */
    TOUCH_HOSTED_ACTIVATION | TOUCH_PAD_ACTIVATION | TOUCH_TPAD_ACTIVATION, /* OS_NT31 */
    TOUCH_HOSTED_ACTIVATION | TOUCH_PAD_ACTIVATION | TOUCH_TPAD_ACTIVATION, /* OS_NT35 */
    TOUCH_HOSTED_ACTIVATION | TOUCH_PAD_ACTIVATION | TOUCH_TPAD_ACTIVATION, /* OS_NT351 */
    TOUCH_HOSTED_ACTIVATION | TOUCH_PAD_ACTIVATION | TOUCH_TPAD_ACTIVATION  /* OS_NT40 */
};

unsigned setup_touch_qualified(enum setup_os os)
{
    return (unsigned)os < LENGTH(touch_qualification) ? touch_qualification[os] : 0U;
}

static int fold_char(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static int same_name(const char *a, const char *b)
{
    while (*a && fold_char(*a) == fold_char(*b)) {
        ++a;
        ++b;
    }
    return fold_char(*a) == fold_char(*b);
}

/* Static storage clears every byte the digest covers. */
static const struct setup_snapshot cleared;

static struct setup_snapshot text_value(unsigned type, const char *text)
{
    struct setup_snapshot s = cleared;
    s.presence = STATE_PRESENT;
    s.type = type;
    append(&s, text);
    return s;
}

/* The shipped IDs, then those of the screens that were found. */
static void touch_ids(const struct setup_system *system, struct setup_snapshot *s)
{
    const struct setup_snapshot *found = &system->screen_ids;
    const char *id;
    unsigned i, n;
    *s = cleared;
    s->presence = STATE_PRESENT;
    s->type = SETUP_MULTI_SZ;
    for (i = 0; i < sizeof(touch_hardware_ids); ++i)
        s->bytes[s->length++] = (unsigned char)touch_hardware_ids[i];
    if (found->presence != STATE_PRESENT || found->type != SETUP_MULTI_SZ)
        return;
    for (i = 0; i < found->length && found->bytes[i]; i += n) {
        id = (const char *)found->bytes + i;
        n = terminated(id, found->length - i) ? text_length(id) + 1 : 0;
        if (!n || s->length + n > SETUP_DATA)
            return;
        if (listed((const char *)s->bytes, id))
            continue;
        for (--s->length; *id; ++id)
            s->bytes[s->length++] = (unsigned char)*id;
        s->bytes[s->length++] = 0;
        s->bytes[s->length++] = 0;
    }
}

const struct setup_snapshot *setup_hosted_ids(const struct setup_system *system, const struct setup_hosted *h)
{
    static struct setup_snapshot screens;
    if (h->component != CMP_HOSTED)
        return &system->touchpad_ids;
    touch_ids(system, &screens);
    return &screens;
}

static void pad_ids(const struct setup_system *system, struct setup_snapshot *s)
{
    unsigned i;
    (void)system;
    *s = cleared;
    s->presence = STATE_PRESENT;
    s->type = SETUP_ID_LIST;
    for (i = 0; i < sizeof(pad_ids_digest); ++i)
        s->bytes[s->length++] = pad_ids_digest[i];
}

static void touchpad_ids(const struct setup_system *system, struct setup_snapshot *s)
{
    *s = system->touchpad_ids;
}

int setup_hosted_class(const struct setup_snapshot *s, const struct setup_hosted *h,
                       unsigned i, char key[SETUP_NAME])
{
    static const char add[] = "\\AddReg\\";
    const char *id = "", *part;
    unsigned at = 0, n;
    if (h->class_keys || h->component == CMP_PAD) {
        if (i >= h->class_count)
            return 0;
        part = h->class_keys[i];
        for (n = 0; (key[n] = part[n]) != 0; ++n)
            ;
        return 1;
    }
    if (s->presence != STATE_PRESENT || s->type != SETUP_MULTI_SZ)
        return 0;
    for (;; --i) {
        if (at >= s->length || !s->bytes[at])
            return 0;
        id = (const char *)s->bytes + at;
        if (!i)
            break;
        while (at < s->length && s->bytes[at++])
            ;
    }
    for (n = 0; h->key[n]; ++n)
        key[n] = h->key[n];
    for (part = add; *part; ++part)
        key[n++] = *part;
    for (at = (unsigned)(id - (const char *)s->bytes); at < s->length && *id && n < SETUP_NAME - 1; ++id, ++at)
        key[n++] = *id == '\\' ? '#' : *id;
    key[n] = 0;
    return 1;
}

static struct setup_snapshot serial_service(unsigned start, unsigned generation)
{
    struct setup_snapshot s = cleared;
    s.presence = STATE_PRESENT;
    s.type = SETUP_SERVICE_DATA;
    s.length = 3;
    s.bytes[0] = (unsigned char)start;
    s.bytes[1] = 1;
    s.bytes[2] = 1;
    append(&s, SERIAL_DRIVER->display);
    append(&s, "Pointer Port");
    append(&s, tser_selectors[generation]);
    append(&s, "");
    append(&s, "");
    return s;
}

/* The NUL-terminated text of a string snapshot, or NULL. */
static const char *snapshot_text(const struct setup_snapshot *s, unsigned type)
{
    if (s->presence != STATE_PRESENT || s->type != type || !s->length ||
        s->length > SETUP_DATA || s->bytes[s->length - 1])
        return NULL;
    return (const char *)s->bytes;
}

/* The image text of an encoded SCM configuration, or NULL. */
static const char *service_image(const struct setup_snapshot *s)
{
    unsigned at = 3, field;
    if (s->presence != STATE_PRESENT || s->type != SETUP_SERVICE_DATA || s->length < 3 ||
        s->length > SETUP_DATA)
        return NULL;
    for (field = 0; field < 2; ++field) {
        while (at < s->length && s->bytes[at])
            ++at;
        if (++at >= s->length)
            return NULL;
    }
    for (field = at; field < s->length && s->bytes[field]; ++field)
        ;
    return field < s->length ? (const char *)s->bytes + at : NULL;
}

/* 0 or 1 for an owned selector name, -1 for absence, -2 otherwise. */
static int generation_of(const char *const selectors[2], const char *image)
{
    if (!image)
        return -2;
    if (same_name(image, selectors[0]))
        return 0;
    return same_name(image, selectors[1]) ? 1 : -2;
}

static int serial_selected(const struct setup_snapshot *config)
{
    return config->presence == STATE_ABSENT ? -1 :
           generation_of(tser_selectors, service_image(config));
}

static int hosted_selected(const struct setup_hosted *h, const struct setup_snapshot *path)
{
    return path->presence == STATE_ABSENT ? -1 :
           generation_of(h->selector, snapshot_text(path, SETUP_SZ));
}

/* The file part of an ImagePath (REG_SZ or REG_EXPAND_SZ). */
static const char *image_leaf(const struct setup_snapshot *path)
{
    const char *text, *leaf;
    if (path->presence != STATE_PRESENT || (path->type != SETUP_SZ && path->type != 2) ||
        !path->length || path->length > SETUP_DATA || path->bytes[path->length - 1])
        return NULL;
    for (leaf = text = (const char *)path->bytes; *text; ++text)
        if (*text == '\\')
            leaf = text + 1;
    return leaf;
}

unsigned setup_touch_references(const struct setup_touch_set *sets, unsigned count, int *read)
{
    unsigned set, route, g, refs = 0;
    for (set = 0; set < count; ++set)
        for (route = 0; route < 1 + SETUP_HOSTED_COUNT; ++route) {
            const char *const *images = route ? setup_hosted[route - 1].image : tser_images;
            const unsigned *bits = route ? setup_hosted[route - 1].reference : tser_refs;
            const struct setup_snapshot *start = &sets[set].start[route];
            const struct setup_snapshot *path = &sets[set].path[route];
            const char *leaf;
            if (!known(start) || !known(path) ||
                (start->presence == STATE_PRESENT && !start_value(start, 0xff))) {
                *read = 0;
                continue;
            }
            /* A missing Start loads as 0 would; only an explicit 4 is inert. */
            if (start->presence == STATE_PRESENT && start->bytes[0] >= 4)
                continue;
            if (path->presence == STATE_ABSENT) {
                /* Without ImagePath the loader uses the service name. */
                if (start->presence == STATE_PRESENT && route == 0)
                    refs |= TOUCH_REF_TSER;
                continue;
            }
            leaf = image_leaf(path);
            if (!leaf) {
                *read = 0;
                continue;
            }
            for (g = 0; g < 2; ++g)
                if (same_name(leaf, images[g] + sizeof("System32\\Drivers\\") - 1))
                    refs |= bits[g];
        }
    return refs;
}

/* The host names a device's key by its ID with # for each backslash, then #
 * and the instance. */
int setup_hosted_device(const struct setup_system *system, const struct setup_hosted *h, const char *key)
{
    char id[64];
    unsigned i, hashes = 0;
    for (i = 0; i < sizeof(id) - 1 && key[i]; ++i) {
        if (key[i] == '#' && hashes++)
            break;
        id[i] = key[i] == '#' ? '\\' : key[i];
    }
    id[i] = 0;
    return hashes == 2 && h->lists(system, id);
}

enum setup_host_notice setup_host_order_notice(const struct setup_system *s,
                                               const struct setup_plan *p)
{
    unsigned i;
    if (!s->touch_route || setup_hosted_reason(s) == REASON_NONE)
        return HOST_NOTICE_NONE;
    for (i = 0; i < p->blocked_count &&
         !((p->blocked_targets[i].component & SETUP_HOSTED_COMPONENTS) &&
           (p->blocked_targets[i].reason == REASON_HOST_ORDER ||
            p->blocked_targets[i].reason == REASON_HOSTED)); ++i)
        ;
    if (i == p->blocked_count && (!s->hosted_found || p->request.operation == SETUP_UNINSTALL))
        return HOST_NOTICE_NONE;
    if (!s->hosted_early && !s->host_fix)
        return s->host_kit && !s->host_present ? HOST_NOTICE_REGISTER : HOST_NOTICE_KIT;
    return s->host_class ? HOST_NOTICE_KIT : HOST_NOTICE_USB;
}

static int listed(const char *shipped, const char *id)
{
    while (*shipped) {
        if (same_name(id, shipped))
            return 1;
        while (*shipped++)
            ;
    }
    return 0;
}

static int touch_lists(const struct setup_system *system, const char *id)
{
    return listed((const char *)setup_hosted_ids(system, &setup_hosted[0])->bytes, id);
}

static int pad_lists(const struct setup_system *system, const char *id)
{
    (void)system;
    return listed(pad_hardware_ids, id);
}

/* The list ends with an empty string (touchpad_facts). */
static int touchpad_lists(const struct setup_system *system, const char *id)
{
    return system->touchpad_ids.presence == STATE_PRESENT && system->touchpad_ids.type == SETUP_MULTI_SZ &&
           system->touchpad_ids.length && listed((const char *)system->touchpad_ids.bytes, id);
}

static int touch_referenced(const struct planning *p, unsigned bit)
{
    return !p->sys->touch_references_known || (p->sys->touch_references & bit);
}

static int serial_keyboard(const struct planning *p)
{
    return p->sys->os != OS_NT31 && (p->sys->touch_qualified & TOUCH_SERIAL_KEYBOARD);
}

static const struct setup_serial_link *serial_link(const struct setup_system *s, const char *com)
{
    unsigned i;
    for (i = 0; i < s->serial_link_count && i < SETUP_SERIAL_LINKS; ++i)
        if (terminated(s->serial_links[i].com, sizeof(s->serial_links[i].com)) &&
            same_name(s->serial_links[i].com, com))
            return &s->serial_links[i];
    return NULL;
}

/* SerialTouch starts with COM1 to COM256. */
static int serial_com(const char *touch, char *com)
{
    unsigned i = 3, number = 0;
    if (!touch || fold_char(touch[0]) != 'C' || fold_char(touch[1]) != 'O' ||
        fold_char(touch[2]) != 'M' || touch[3] < '1' || touch[3] > '9')
        return 0;
    while (touch[i] >= '0' && touch[i] <= '9' && i < 6)
        number = number * 10 + (unsigned)(touch[i++] - '0');
    if (number < 1 || number > 256 || (touch[i] && touch[i] != ' '))
        return 0;
    com[0] = 'C';
    com[1] = 'O';
    com[2] = 'M';
    for (number = 3; number < i; ++number)
        com[number] = touch[number];
    com[i] = 0;
    return 1;
}

/* The effective device: SerialDevice when set, else the live COM link,
 * which must match exactly one SERIALCOMM entry. Every port check uses
 * that entry's COM name. An idle service (no SerialTouch) names no port. */
static enum setup_reason serial_port(struct planning *p, const struct setup_snapshot *touch,
                                     struct setup_object *port)
{
    const struct setup_system *s = p->sys;
    struct setup_object value = object(OBJ_VALUE, SERIAL_DRIVER->parameters, "SerialTouch");
    struct setup_object device = object(OBJ_VALUE, SERIAL_DRIVER->parameters, "SerialDevice");
    const struct setup_snapshot *override = current(p, &device);
    const struct setup_serial_device *hit = NULL;
    const struct setup_serial_link *link;
    const char *target;
    char com[8];
    unsigned i, matches = 0;
    *port = object(OBJ_DEVICE, "RDCTSER", "");
    if (touch->presence == STATE_ABSENT)
        return REASON_NONE;
    p->target = value;
    if (!serial_com(snapshot_text(touch, SETUP_SZ), com))
        return REASON_SERIAL;
    if (!s->serial_known || !known(override) ||
        s->serial_device_count > SETUP_SERIAL_DEVICES || s->serial_link_count > SETUP_SERIAL_LINKS)
        return REASON_EVIDENCE;
    target = snapshot_text(override, SETUP_SZ);
    if (override->presence == STATE_PRESENT && !target) {
        p->target = device;
        return REASON_SERIAL;
    }
    if (!target || !*target) {
        link = serial_link(s, com);
        p->target = object(OBJ_DEVICE, com, "");
        if (!link || !terminated(link->target, sizeof(link->target)) || !link->target[0])
            return REASON_SERIAL;
        target = link->target;
    } else
        p->target = device;
    for (i = 0; i < s->serial_device_count; ++i)
        if (terminated(s->serial_devices[i].device, sizeof(s->serial_devices[i].device)) &&
            terminated(s->serial_devices[i].com, sizeof(s->serial_devices[i].com)) &&
            same_name(s->serial_devices[i].device, target)) {
            hit = &s->serial_devices[i];
            ++matches;
        }
    if (matches != 1)
        return REASON_SERIAL;
    p->target = object(OBJ_DEVICE, hit->device, hit->com);
    link = serial_link(s, hit->com);
    if (!link || (link->flags & SERIAL_DEBUGGER) ||
        (s->sermouse_enabled && (!(link->flags & SERIAL_CONTROLLER) ||
                                 (link->flags & SERIAL_POINTER))))
        return REASON_SERIAL;
    *port = p->target;
    return REASON_NONE;
}

static void serial_check(struct planning *p, unsigned before, enum setup_verify forward,
                         const struct setup_object *port, enum setup_verify reverse,
                         const struct setup_object *original)
{
    struct setup_step *s;
    if (p->out->count == before)
        return;
    s = &p->out->steps[before];
    s->serial_verify = forward;
    s->inverse_serial_verify = reverse;
    s->serial_input = *port;
    s->serial_inverse = *original;
}

/* Publish generation g of a component under a name no selector names. A
 * retained image under that name is replaced only once no bootable
 * control set names it. */
static void stage_generation(struct planning *p, const char *const images[2],
                             const unsigned refs[2], unsigned g, unsigned component)
{
    struct setup_object o = object(OBJ_FILE, images[g], "");
    const struct setup_entry *e = observed(p, &o);
    const struct setup_entry *src = lookup(p->sys->sources, p->sys->source_count, &o);
    if (e && e->live.presence == STATE_PRESENT && src && !same(&e->live, &src->live) &&
        (e->flags & ENTRY_OWNED) && touch_referenced(p, refs[g])) {
        p->target = o;
        p->error = REASON_LOADED;
        return;
    }
    payload(p, images[g], component);
}

/* The planner never deletes a referenced generation. Removal plans both
 * deletions and the adapter guard holds a deletion while a set still
 * names the image; other runs plan only unreferenced cleanup. */
static unsigned retained_generations(struct planning *p, const char *const images[2],
                                     const unsigned refs[2], int selected, int before,
                                     unsigned component, int removal)
{
    unsigned g, kept = 0;
    for (g = 0; g < 2; ++g) {
        struct setup_object o = object(OBJ_FILE, images[g], "");
        const struct setup_entry *e = observed(p, &o);
        const struct setup_snapshot *original;
        unsigned owners, flags;
        /* Neither the end state nor this plan's inverse may select it. */
        if ((int)g == selected || (int)g == before || !e || !(e->flags & ENTRY_OWNED) ||
            !(e->owners & component) ||
            e->live.presence != STATE_PRESENT)
            continue;
        planned_ownership(p, &o, p->out->count, &original, &owners, &flags);
        if (!(owners & component))
            continue;
        if (!removal && touch_referenced(p, refs[g])) {
            kept |= component;
            continue;
        }
        if (e->flags & ENTRY_PREEXISTING)
            change(p, o, &e->live, component, STEP_INVENTORY, 0, 1);
        else
            undo(p, e, component);
    }
    return kept;
}

/* The request's field holds the longest choices with the PenMount names
 * short, as setupargs.c writes them; the driver reads the full name. */
static struct setup_snapshot serial_choice(const char *choice)
{
    char text[4 * SETUP_SERIAL_CHOICE + 1];
    unsigned i = 0, n = 0;
    while (i < SETUP_SERIAL_CHOICE && choice[i]) {
        if (choice[i] == 'p' && choice[i + 1] == 'm') {
            const char *name = "penmount";
            while (*name)
                text[n++] = *name++;
            i += 2;
        } else
            text[n++] = choice[i++];
    }
    text[n] = 0;
    return text_value(SETUP_SZ, text);
}

static void start_serial(struct planning *p)
{
    const struct driver *d = SERIAL_DRIVER;
    struct setup_object svc = object(OBJ_SERVICE, d->name, "");
    struct setup_object touch = object(OBJ_VALUE, d->parameters, "SerialTouch");
    struct setup_object keyboard = object(OBJ_VALUE, d->parameters, "DisableKeyboard");
    struct setup_object device = object(OBJ_VALUE, d->parameters, "SerialDevice");
    struct setup_object file;
    const struct setup_snapshot *config = current(p, &svc);
    const struct setup_entry *src;
    struct setup_snapshot chosen, desired;
    const struct setup_snapshot *now;
    int live = serial_selected(config), target;
    unsigned start = 4;
    if (p->error != REASON_NONE)
        return;
    p->target = svc;
    if (!p->sys->touch_route) {
        p->error = REASON_UNQUALIFIED;
        return;
    }
    if (live == -2 || (live >= 0 && !editable(p, observed(p, &svc)))) {
        p->error = REASON_OWNER;
        return;
    }
    if (live == -1 && p->sys->serial_key) {
        /* A key SCM does not list holds settings Setup did not write. */
        p->target = object(OBJ_KEY, SETUP_TSER_KEY, "");
        p->error = p->sys->serial_key & SERIAL_KEY_UNREAD ? REASON_EVIDENCE : REASON_OWNER;
        return;
    }
    if (live >= 0)
        start = config->bytes[0];
    p->serial_running = live >= 0 && start == 1;
    file = object(OBJ_FILE, tser_images[live < 0 ? 0 : live], "");
    src = lookup(p->sys->sources, p->sys->source_count, &file);
    target = live < 0 ? 0 : live;
    if (live >= 0 && src && !same(current(p, &file), &src->live))
        target = 1 - live;
    if (live >= 0 && start != 4 && start != 1) {
        p->error = REASON_OWNER;
        return;
    }
    /* The port named by the end state, then the port served now. */
    now = current(p, &touch);
    chosen = p->out->request.serial[0] ? serial_choice(p->out->request.serial) : *now;
    if (!known(now)) {
        p->target = touch;
        p->error = REASON_EVIDENCE;
        return;
    }
    if (target != live && live >= 0 && !same(&chosen, now)) {
        /* An existing value changes only after the flip's checked boot. */
        p->target = touch;
        p->error = REASON_SERIAL;
        return;
    }
    p->error = serial_port(p, &chosen, &p->serial_new);
    if (p->error != REASON_NONE)
        return;
    p->serial_old = object(OBJ_DEVICE, "RDCTSER", "");
    if (live >= 0 && start == 1 && now->presence == STATE_PRESENT) {
        if (same(&chosen, now))
            p->serial_old = p->serial_new;
        else if ((p->error = serial_port(p, now, &p->serial_old)) != REASON_NONE)
            return;
    }
    if (!serial_keyboard(p)) {
        const struct setup_snapshot *disabled = current(p, &keyboard);
        if (!known(disabled) ||
            (disabled->presence == STATE_PRESENT &&
             (!start_value(disabled, 1) || disabled->bytes[0] != 1))) {
            p->target = keyboard;
            p->error = REASON_CLASS;
            return;
        }
    }
    if (target != live || live < 0) {
        stage_generation(p, tser_images, tser_refs, (unsigned)target, CMP_SERIAL);
        if (p->error != REASON_NONE)
            return;
    }
    if (live < 0) {
        struct setup_object diag = object(OBJ_SUBTREE, d->diagnostics, "");
        unsigned before = p->out->count;
        if (current(p, &diag)->presence == STATE_ABSENT) {
            change(p, diag, &absent, d->bit, STEP_INVENTORY, 0, 0);
            if (p->out->count != before)
                p->out->steps[before].entry_flags |= ENTRY_DIAG_BASELINE;
        }
        desired = serial_service(4, 0);
        change(p, svc, &desired, d->bit, STEP_WRITE, 0, 0);
    }
    seed_settings(p, d);
    if (p->error != REASON_NONE)
        return;
    {
        struct setup_snapshot empty = text_value(SETUP_SZ, "");
        const struct setup_snapshot *was = current(p, &device);
        if (was->presence == STATE_ABSENT) {
            unsigned before = p->out->count;
            change(p, device, &empty, d->bit, STEP_WRITE, 0, 0);
            if (p->out->count != before) {
                p->out->steps[before].shipped_default = empty;
                p->out->steps[before].entry_flags |= ENTRY_SETTING;
            }
        }
    }
    if (chosen.presence == STATE_PRESENT && !same(&chosen, now)) {
        const struct setup_entry *e = observed(p, &touch);
        if (now->presence == STATE_PRESENT && !(e && (e->flags & ENTRY_OWNED) &&
                                                same(&e->live, &e->installed))) {
            p->target = touch;
            p->error = REASON_OWNER;
            return;
        }
        change(p, touch, &chosen, d->bit, STEP_WRITE, start == 1, 0);
    }
    /* RDCTSER is one more pointer port, and a keyboard port only where the
     * version has the keyboard stream reading. The class rows come after
     * the service, so a reverse boot precedes the service's deletion. */
    class_value(p, KEYBOARD_CLASS, serial_keyboard(p) ? CMP_SERIAL : 0, 0);
    class_value(p, POINTER_CLASS, CMP_SERIAL, 0);
    if (start == 4 || target != live) {
        desired = serial_service(1, (unsigned)target);
        change(p, svc, &desired, d->bit, STEP_WRITE, 1, 0);
    }
}

enum setup_reason setup_hosted_reason(const struct setup_system *s)
{
    if (!s->touch_route)
        return REASON_UNQUALIFIED;
    /* The class drivers do not look again for the ports a later host makes. */
    if (!s->hosted_early && !s->host_fix)
        return REASON_HOST_ORDER;
    if (!s->hosted_ready && !((s->host_fix & HOST_REGISTER) && s->host_class))
        return REASON_HOSTED;
    if (!s->hosted_claims_known)
        return REASON_EVIDENCE;
    return REASON_NONE;
}

static int hosted_registered(struct planning *p, const struct setup_hosted *h)
{
    struct setup_object key = object(OBJ_KEY, h->key, "");
    const struct setup_entry *e = observed(p, &key);
    return e && known(&e->live) && e->live.presence == STATE_PRESENT;
}

/* Setup's own entry: Setup created Start and it is unchanged, and a
 * recorded key creation is Setup's alone. */
static int hosted_owned(struct planning *p, const struct setup_hosted *h)
{
    struct setup_object key = object(OBJ_KEY, h->key, "");
    struct setup_object start = object(OBJ_VALUE, h->key, "Start");
    const struct setup_entry *k = observed(p, &key), *e = observed(p, &start);
    return e && (e->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
           e->owners == h->component && same(&e->live, &e->installed) &&
           e->live.presence == STATE_PRESENT && e->original.presence == STATE_ABSENT &&
           (!k || k->live.presence == STATE_ABSENT ||
            ((k->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
             (k->owners & h->component)));
}

/* rdc-winwdm was removed: the host's key went, and Setup's entry with it. */
static int hosted_gone(struct planning *p, const struct setup_hosted *h)
{
    struct setup_object key = object(OBJ_KEY, h->key, "");
    struct setup_object start = object(OBJ_VALUE, h->key, "Start");
    const struct setup_entry *k = observed(p, &key), *e = observed(p, &start);
    return e && (e->flags & (ENTRY_OWNED | ENTRY_SHARED)) == ENTRY_OWNED &&
           e->owners == h->component && e->live.presence == STATE_ABSENT &&
           e->original.presence == STATE_ABSENT && (!k || k->live.presence == STATE_ABSENT);
}

static void hosted_value(struct planning *p, const struct setup_hosted *h, const char *key,
                         const char *name, const struct setup_snapshot *to, int ownership)
{
    struct setup_object o = object(OBJ_VALUE, key, name);
    const struct setup_entry *e = observed(p, &o);
    if (p->error != REASON_NONE)
        return;
    if (same(current(p, &o), to))
        return;
    if (!editable(p, e)) {
        p->target = o;
        return;
    }
    change(p, o, to, h->component, STEP_WRITE, ownership, 0);
}

/* The value is as Setup wrote it. */
static int own_value(const struct planning *p, const struct setup_object *o)
{
    const struct setup_entry *e = observed(p, o);
    return e && (e->flags & ENTRY_OWNED) && same(&e->live, &e->installed);
}

static void start_hosted(struct planning *p, const struct setup_hosted *h)
{
    unsigned row = (unsigned)(h - setup_hosted), i;
    char key[SETUP_NAME];
    struct setup_object foreign = object(OBJ_KEY, h->service, "");
    struct setup_object path = object(OBJ_VALUE, h->key, "ImagePath");
    struct setup_object start = object(OBJ_VALUE, h->key, "Start");
    struct setup_object ids = object(OBJ_VALUE, h->key, "HardwareIds");
    struct setup_object file;
    struct setup_snapshot value, binding;
    const struct setup_snapshot *configured = current(p, &path), *now;
    const struct setup_entry *src;
    int live = hosted_selected(h, configured), target;
    if (p->error != REASON_NONE)
        return;
    h->ids(p->sys, &binding);
    if (binding.presence != STATE_PRESENT) {
        p->target = ids;
        p->error = REASON_NO_TOUCHPAD;
        return;
    }
    p->target = object(OBJ_KEY, h->key, "");
    if (setup_hosted_reason(p->sys) != REASON_NONE) {
        p->error = setup_hosted_reason(p->sys);
        return;
    }
    if (current(p, &foreign)->presence != STATE_ABSENT) {
        p->target = foreign;
        p->error = REASON_OWNER;
        return;
    }
    if (p->sys->hosted_claim[row].name[0]) {
        p->target = p->sys->hosted_claim[row];
        p->error = REASON_OWNER;
        return;
    }
    if (hosted_owned(p, h) ? live < 0 :
        hosted_registered(p, h) || live != -1 || current(p, &start)->presence != STATE_ABSENT) {
        p->error = REASON_OWNER;
        return;
    }
    now = current(p, &start);
    if (live >= 0 && (!start_value(now, 4) || (now->bytes[0] != 3 && now->bytes[0] != 4))) {
        p->target = start;
        p->error = REASON_OWNER;
        return;
    }
    if (!(p->sys->touch_qualified & h->activation) &&
        (live < 0 || now->bytes[0] == 4)) {
        /* Activation waits for the version's reading. */
        p->target = start;
        p->error = REASON_HOSTED;
        p->hosted_held |= h->component;
        return;
    }
    file = object(OBJ_FILE, h->image[live < 0 ? 0 : live], "");
    src = lookup(p->sys->sources, p->sys->source_count, &file);
    target = live < 0 ? 0 : live;
    if (live >= 0 && src && !same(current(p, &file), &src->live))
        target = 1 - live;
    /* A pad or screen found since waits for the next run when the image
     * changes. */
    if (target != live && live >= 0 && h->component != CMP_PAD &&
        current(p, &ids)->presence == STATE_PRESENT && own_value(p, &ids))
        binding = *current(p, &ids);
    if (target != live && live >= 0 && !same(current(p, &ids), &binding)) {
        p->target = ids;
        p->error = REASON_HOSTED;
        return;
    }
    if (target != live || live < 0) {
        stage_generation(p, h->image, h->reference, (unsigned)target, h->component);
        if (p->error != REASON_NONE)
            return;
    }
    if (live < 0) {
        value = dword(4);
        hosted_value(p, h, h->key, "Start", &value, 0);
        value = text_value(SETUP_SZ, h->selector[0]);
        hosted_value(p, h, h->key, "ImagePath", &value, 0);
    }
    hosted_value(p, h, h->key, "HardwareIds", &binding, 0);
    value = text_value(SETUP_SZ, "HIDClass");
    for (i = 0; setup_hosted_class(&binding, h, i, key); ++i)
        hosted_value(p, h, key, "Class", &value, 1);
    seed_settings(p, &hosted_drivers[row]);
    if (h->library) {
        const struct setup_entry *there;
        const char *library = h->library, *named_as = h->program_file;
        struct setup_object named = object(OBJ_VALUE, SETUP_DRIVERS32, h->program);
        if (h->library_b) {
            /* Windows holds the DLL it loaded at the logon, so another one
             * goes beside it under the other name (record 0037, section 7). */
            struct setup_snapshot second = text_value(SETUP_SZ, h->program_file_b);
            int at = same(current(p, &named), &second);
            file = object(OBJ_FILE, at ? h->library_b : h->library, "");
            there = observed(p, &file);
            src = lookup(p->sys->sources, p->sys->source_count, &file);
            if (there && there->live.presence == STATE_PRESENT && (there->flags & ENTRY_OWNED) &&
                src && !same(&there->live, &src->live))
                at = !at;
            if (at) {
                library = h->library_b;
                named_as = h->program_file_b;
            }
        }
        file = object(OBJ_FILE, library, "");
        there = observed(p, &file);
        if (there && there->live.presence == STATE_PRESENT && !(there->flags & ENTRY_OWNED)) {
            p->target = file;
            p->error = REASON_OWNER;
            return;
        }
        payload(p, library, h->component);
        value = text_value(SETUP_SZ, named_as);
        /* Another joystick driver's name there stays: this row is held. A
         * turn to our other name takes a restart, as another driver image
         * does: until then Windows holds the earlier file. */
        hosted_value(p, h, SETUP_DRIVERS32, h->program, &value,
                     current(p, &named)->presence == STATE_PRESENT);
    }
    if (p->error != REASON_NONE)
        return;
    if (target != live && live >= 0) {
        value = text_value(SETUP_SZ, h->selector[target]);
        hosted_value(p, h, h->key, "ImagePath", &value, 1);
    }
    if (live < 0 || now->bytes[0] == 4) {
        value = dword(3);
        hosted_value(p, h, h->key, "Start", &value, 1);
    }
}

/* Start 4 is the stand-down: the host loads the entry only at its start.
 * On NT 3.1 to 4.0 the library is held from the logon on while Windows' list
 * names it, so its name goes now as well: after the restart Windows no
 * longer loads it, and the file can be deleted. */
static int stop_hosted(struct planning *p, const struct setup_hosted *h)
{
    struct setup_object start = object(OBJ_VALUE, h->key, "Start");
    struct setup_object named = object(OBJ_VALUE, SETUP_DRIVERS32, h->program ? h->program : "");
    const struct setup_entry *e = h->library ? observed(p, &named) : NULL;
    const struct setup_snapshot *now = current(p, &start);
    struct setup_snapshot off = dword(4);
    unsigned before = p->out->count;
    if (e && (e->flags & ENTRY_OWNED) && !(e->flags & ENTRY_SHARED) && same(&e->live, &e->installed))
        change(p, named, &e->original, h->component, STEP_WRITE, 0, 1);
    if (hosted_gone(p, h))
        return p->out->count != before;
    if (!hosted_owned(p, h)) {
        p->target = object(OBJ_KEY, h->key, "");
        p->error = REASON_OWNER;
        return 0;
    }
    if (!same(now, &off))
        change(p, start, &off, h->component, STEP_WRITE, 1, 0);
    return p->out->count != before;
}

static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static int provider_equal(const char *a, const char *b)
{
    while (*a && upper(*a) == upper(*b)) {
        ++a;
        ++b;
    }
    return upper(*a) == upper(*b);
}

static int provider_same_object(const struct setup_object *a, const struct setup_object *b)
{
    return a->kind == b->kind && provider_equal(a->name, b->name) &&
           provider_equal(a->value, b->value);
}

static int provider_token(const char *text, unsigned size)
{
    unsigned i;
    if (!text || !*text || !terminated(text, size))
        return 0;
    for (i = 0; text[i]; ++i) {
        int c = upper(text[i]);
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
            c != '_' && c != '-')
            return 0;
    }
    return 1;
}


static int dos_reserved(const char *name, unsigned length)
{
    char base[5];
    unsigned n = 0;
    while (n < length && name[n] != '.') {
        if (n == sizeof(base) - 1)
            return 0;
        base[n] = (char)upper(name[n]);
        ++n;
    }
    while (n && base[n - 1] == ' ')
        --n;
    base[n] = 0;
    return provider_equal(base, "CON") || provider_equal(base, "PRN") ||
           provider_equal(base, "AUX") || provider_equal(base, "NUL") ||
           (n == 4 && base[3] >= '1' && base[3] <= '9' &&
            ((base[0] == 'C' && base[1] == 'O' && base[2] == 'M') ||
             (base[0] == 'L' && base[1] == 'P' && base[2] == 'T')));
}

static int provider_id(const char *id)
{
    unsigned n;
    if (!provider_token(id, SETUP_PROVIDER_ID) || provider_equal(id, "WINHID"))
        return 0;
    for (n = 0; id[n]; ++n)
        ;
    return !dos_reserved(id, n);
}

static int record_path(char *out, const char *root, const char *base, const char *id)
{
    unsigned n = 0;
    if (!provider_id(id))
        return 0;
    while (*root && n < SETUP_NAME - 1)
        out[n++] = *root++;
    if (*root)
        return 0;
    if (n && out[n - 1] != '\\')
        out[n++] = '\\';
    while (*base && n < SETUP_NAME - 1)
        out[n++] = *base++;
    if (*base || n >= SETUP_NAME - 1)
        return 0;
    out[n++] = '\\';
    while (*id && n < SETUP_NAME - 1)
        out[n++] = (char)upper(*id++);
    out[n] = 0;
    return !*id;
}

int setup_provider_directory(const char *root, const char *id, char *path)
{
    return root && record_path(path, root, SETUP_PROVIDER_DIR, id);
}

int setup_record_identity(const char *id, struct setup_object *o)
{
    const struct setup_object value = {
        OBJ_VALUE, "Software\\RDC\\WinHid", "InstallationIdentity"
    };
    *o = value;
    return !*id || record_path(o->name, "", SETUP_PROVIDER_KEY, id);
}


static unsigned text_length(const char *s)
{
    unsigned n = 0;
    while (*s++)
        ++n;
    return n;
}

static int registration_objects(const char *root, const char *owner,
                                struct setup_object *objects, struct setup_snapshot *command)
{
    static const char uninstall[] =
        "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCPlatform-";
    static const char executable[] = "\\SETUP.EXE";
    static const char arguments[] = "\" /UNINSTALL";
    char full[SETUP_NAME];
    unsigned i, n;
    objects[0] = object(OBJ_FILE, "", "");
    if (!setup_provider_directory("", owner, objects[0].name) ||
        !setup_provider_directory(root, owner, full) ||
        !setup_record_identity(owner, &objects[1]))
        return 0;
    n = text_length(objects[0].name);
    if (n + sizeof(executable) > SETUP_NAME)
        return 0;
    for (i = 0; i < sizeof(executable); ++i)
        objects[0].name[n+i] = executable[i];
    objects[0].kind = OBJ_FILE;
    objects[0].value[0] = 0;
    for (i = 0; i < sizeof("RemovalCommand"); ++i)
        objects[1].value[i] = "RemovalCommand"[i];
    objects[2] = object(OBJ_SUBTREE, uninstall, "");
    n = sizeof(uninstall) - 1;
    for (i = 0; owner[i]; ++i)
        objects[2].name[n+i] = (char)upper(owner[i]);
    objects[2].name[n+i] = 0;
    n = text_length(full);
    if (n + sizeof(executable) > SETUP_NAME ||
        1 + n + sizeof(executable) - 1 + sizeof(arguments) > SETUP_DATA)
        return 0;
    *command = absent;
    command->presence = STATE_PRESENT;
    command->type = SETUP_COMMAND;
    command->bytes[0] = '"';
    for (i = 0; i < n; ++i)
        command->bytes[1+i] = (unsigned char)full[i];
    ++n;
    for (i = 0; executable[i]; ++i)
        command->bytes[n++] = (unsigned char)executable[i];
    for (i = 0; i < sizeof(arguments); ++i)
        command->bytes[n++] = (unsigned char)arguments[i];
    command->length = n;
    return 1;
}

int setup_start_menu_items(int simple_shell, enum setup_os os, enum setup_shell shell)
{
    return simple_shell ? os == OS_NT40 : shell == SHELL_START_MENU;
}

int setup_provider_removal_command(const char *root, const char *owner,
                                   struct setup_snapshot *command)
{
    struct setup_object objects[3];
    return registration_objects(root, owner, objects, command);
}

static int registration_subtree_valid(const struct setup_system *s,
                                      const struct setup_effect *child,
                                      const struct setup_snapshot *command, int removal)
{
    const struct setup_snapshot *published = removal ? &child->expected : &child->intended;
    const struct setup_snapshot *prior = removal ? &child->intended : &child->expected;
    struct setup_registration_image image, original;
    unsigned i;
    if (s->os_major < 4)
        return same(&child->expected, &absent) && same(&child->intended, &absent);
    if (!s->registration_image || !s->provider_display_name ||
        !terminated(s->provider_display_name, SETUP_DATA) ||
        !*s->provider_display_name || published->presence != STATE_PRESENT)
        return 0;
    for (i = 0; i < sizeof(image); ++i) {
        ((unsigned char *)&image)[i] = 0;
        ((unsigned char *)&original)[i] = 0;
    }
    if (!s->registration_image(published, &image) || !image.security ||
        !same(&image.uninstall, command) ||
        !terminated(image.display_name, sizeof(image.display_name)) ||
        !equal(image.display_name, s->provider_display_name))
        return 0;
    if (prior->presence == STATE_ABSENT)
        return !image.foreign;
    return s->registration_image(prior, &original) &&
           image.foreign == original.foreign && image.security == original.security;
}

static int registration_valid(const struct setup_system *s, const struct setup_step *step,
                              int inspect_image)
{
    struct setup_object objects[3];
    struct setup_snapshot command;
    unsigned i;
    if (!s->provider_registration || step->component != CMP_COMMON ||
        step->owners_after || step->ownership || step->related_count != 3 ||
        step->retirement != (step->provider_operation == SETUP_UNINSTALL) ||
        !registration_objects(s->root, step->provider.owner, objects, &command))
        return 0;
    for (i = 0; i < 3; ++i) {
        const struct setup_effect *e = &step->related[i];
        if (!provider_same_object(&e->object, &objects[i]) || !e->track ||
            e->owners_after != (step->retirement ? 0U : CMP_COMMON) ||
            (step->retirement && !same(&e->intended, &e->first_original)))
            return 0;
    }
    return (step->retirement ? same(&step->related[1].expected, &command) :
                              same(&step->related[1].intended, &command)) &&
           (step->related[1].first_original.presence == STATE_ABSENT ||
            same(&step->related[1].first_original, &command)) &&
           (!inspect_image ||
            registration_subtree_valid(s, &step->related[2], &command, step->retirement));
}

static void provider_registration(struct planning *p, int removal)
{
    struct setup_object objects[3];
    struct setup_snapshot command;
    struct setup_step *step;
    unsigned i;
    if (!p->sys->provider_registration || p->error != REASON_NONE)
        return;
    if (!registration_objects(p->sys->root, p->sys->provider->id, objects, &command)) {
        p->error = REASON_REQUEST;
        return;
    }
    if (removal && !observed(p, &objects[1]))
        return;
    /* Production Add/Remove and the independent retirement continuation
     * are owed by the platform adapter slice and S6. */
    if (removal && !p->sys->provider_retirement_ready) {
        p->error = REASON_UNQUALIFIED;
        return;
    }
    step = next(p, CMP_COMMON);
    if (!step)
        return;
    step->action = STEP_PROVIDER_REGISTRATION;
    step->object = objects[1];
    step->object.value[0] = 0;
    step->retirement = removal;
    step->expected = step->intended = step->inverse = step->first_original = absent;
    step->related_count = 3;
    for (i = 0; i < 3; ++i) {
        const struct setup_entry *e = observed(p, &objects[i]);
        const struct setup_snapshot *to = i == 1 ? &command : &absent;
        struct setup_effect *child = &step->related[i];
        int owned = e && (e->flags & ENTRY_OWNED) && e->owners == CMP_COMMON;
        child->inverse = child->expected = *current(p, &objects[i]);
        child->object = objects[i];
        child->first_original = owned ? e->original : child->expected;
        child->track = 1;
        child->owners_after = removal ? 0U : CMP_COMMON;
        if ((i != 2 || p->sys->os_major >= 4) && removal && !owned) {
            p->error = REASON_RECORD;
            return;
        }
        if (e && ((e->flags & (ENTRY_SHARED | ENTRY_LOADED)) ||
            (owned ? !same(&e->live, &e->installed) :
             e->live.presence == STATE_PRESENT && !(e->flags & ENTRY_REPLACEABLE)))) {
            p->error = REASON_OWNER;
            return;
        }
        if (removal)
            to = &child->first_original;
        else if (i == 0 || (i == 2 && p->sys->os_major >= 4)) {
            const struct setup_entry *source = lookup(p->sys->sources, p->sys->source_count,
                                                       &objects[i]);
            if (!source || source->live.presence != STATE_PRESENT ||
                source->live.type != SETUP_BACKUP) {
                p->error = REASON_SOURCE;
                return;
            }
            to = &source->live;
        }
        child->intended = *to;
    }
    if (!registration_subtree_valid(p->sys, &step->related[2], &command, removal))
        p->error = REASON_REQUEST;
}
static int provider_inf_section(const char *name)
{
    unsigned i;
    if (!name || !*name || !terminated(name, SETUP_NAME))
        return 0;
    for (i = 0; name[i]; ++i) {
        int c = upper(name[i]);
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
            c != '.' && c != '_' && c != '-')
            return 0;
    }
    return 1;
}

static unsigned provider_bits(const struct setup_provider_manifest *m)
{
    unsigned i, k, bits = 0;
    if (!m->components || !m->component_count || m->component_count > 15)
        return 0;
    for (i = 0; i < m->component_count; ++i) {
        const struct setup_provider_component *c = &m->components[i];
        if (!provider_token(c->id, SETUP_PROVIDER_ROW_ID) ||
            !c->bit || (c->bit & (c->bit - 1)) ||
            (c->bit & ~CMP_PROVIDER_MASK) || (c->bit & bits))
            return 0;
        for (k = 0; k < i; ++k)
            if (provider_equal(c->id, m->components[k].id))
                return 0;
        bits |= c->bit;
    }
    return bits;
}

static int provider_path(const char *name)
{
    unsigned n = 0;
    for (; *name; ++name) {
        if (*name == '\\') {
            if (!n || dos_reserved(name - n, n) || name[-1] == '.' || name[-1] == ' ')
                return 0;
            n = 0;
        } else {
            if (*name < ' ' || *name > '~' || *name == ':' || *name == '/' ||
                *name == '*' || *name == '?' || *name == '"' || *name == '<' ||
                *name == '>' || *name == '|' || (!n && *name == ' '))
                return 0;
            ++n;
        }
    }
    return n && !dos_reserved(name - n, n) && name[-1] != '.' && name[-1] != ' ';
}

static int provider_service(const char *name)
{
    static const char *const input[] = {
        "RDCHIDI", "RDCSMB", "RDCPS2", "RDCHMON", "PLATHIDI", "PLATSMB",
        "PLATPS2", "PLATNT", "I8042PRT", "I8042", "KBDCLASS", "MOUCLASS",
        "KBDHID", "MOUHID", "SERMOUSE", "POINTERPORT"
    };
    unsigned i;
    if (!provider_token(name, SETUP_NAME))
        return 0;
    for (i = 0; i < LENGTH(input); ++i)
        if (provider_equal(input[i], name))
            return 0;
    return 1;
}

static int provider_image(const struct setup_provider_image *image,
                          enum setup_provider_route route)
{
    const struct setup_object *o = &image->object;
    const char *n;
    if (!terminated(o->name, SETUP_NAME) || !terminated(o->value, sizeof(o->value)) ||
        !provider_path(o->name) || !known(&image->desired) ||
        image->sharing < PROVIDER_INSTANCE || image->sharing > PROVIDER_SHARED ||
        (image->verified_source &&
         (o->kind != OBJ_FILE || image->desired.presence != STATE_PRESENT ||
          !terminated(image->source_path, SETUP_NAME) || !provider_path(image->source_path))) ||
        (!image->verified_source && image->source_path) ||
        (o->kind != OBJ_VALUE && o->value[0]))
        return 0;
    if (o->kind == OBJ_SERVICE || o->kind == OBJ_START)
        return provider_service(o->name) &&
               (o->kind != OBJ_START || image->desired.presence == STATE_ABSENT ||
                start_value(&image->desired, 4));
    if (o->kind == OBJ_FILE) {
        static const char prefix[] = "System32\\Drivers\\";
        char key[SETUP_NAME];
        unsigned i, k = 0;
        for (i = 0; prefix[i]; ++i)
            if (upper(o->name[i]) != upper(prefix[i]))
                return 0;
        while (o->name[i] && o->name[i] != '.')
            key[k++] = o->name[i++];
        key[k] = 0;
        return provider_service(key) && provider_equal(o->name + i, ".SYS");
    }
    if (o->kind == OBJ_PACKAGE || o->kind == OBJ_DEVICE) {
        for (n = o->name; *n && *n != '\\'; ++n)
            ;
        if (route != PROVIDER_WDM)
            return 0;
        if (o->kind == OBJ_PACKAGE)
            return !*n;
        if (!*n)
            return 0;
        for (++n; *n && *n != '\\'; ++n)
            ;
        if (!*n)
            return 0;
        for (++n; *n && *n != '\\'; ++n)
            ;
        return !*n;
    }
    /* Opaque backups cannot attest the values in a Parameters subtree. */
    if (o->kind != OBJ_VALUE)
        return 0;
    /* The registry port takes paths relative to HKLM. Require an exact
     * control-set Parameters path for controller settings. */
    n = o->name;
    if (provider_equal(o->value, "UpperFilters") || provider_equal(o->value, "LowerFilters") ||
        provider_equal(o->value, "ConnectMultiplePorts") ||
        provider_equal(o->value, "Pointer Port"))
        return 0;
    {
        static const char prefix[] = "SYSTEM\\ControlSet";
        char service_key[SETUP_NAME];
        unsigned j, k = 0;
        for (j = 0; prefix[j]; ++j)
            if (upper(n[j]) != upper(prefix[j]))
                return 0;
        for (k = 0; k < 3; ++k)
            if (n[j+k] < '0' || n[j+k] > '9')
                return 0;
        j += 3;
        if (n[j] != '\\' || !under(n + j + 1, "Services"))
            return 0;
        j += sizeof("\\Services\\") - 1;
        for (k = 0; n[j] && n[j] != '\\'; ++j)
            service_key[k++] = n[j];
        service_key[k] = 0;
        if (!n[j] || !(provider_equal(n+j+1, "Parameters") || under(n+j+1, "Parameters")))
            return 0;
        return provider_service(service_key);
    }
}

static int provider_under(const char *name, const char *key)
{
    while (*key && upper(*name) == upper(*key)) {
        ++name;
        ++key;
    }
    return !*key && (!*name || *name == '\\');
}

static int provider_overlap(const struct setup_object *a, const struct setup_object *b)
{
    return provider_same_object(a, b) ||
           (a->kind == OBJ_SUBTREE && (b->kind == OBJ_VALUE || b->kind == OBJ_SUBTREE) &&
            (provider_equal(b->name, a->name) || provider_under(b->name, a->name))) ||
           (b->kind == OBJ_SUBTREE && (a->kind == OBJ_VALUE || a->kind == OBJ_SUBTREE) &&
            (provider_equal(a->name, b->name) || provider_under(a->name, b->name)));
}

static int provider_grammar(const struct setup_provider_row *r)
{
    unsigned i, j, k, l, m;
    if (!r->objects || !r->object_count || r->object_count > SETUP_LIMIT)
        return 0;
    for (i = 0; i < r->object_count; ++i) {
        const struct setup_provider_object *o = &r->objects[i];
        if (!provider_token(o->rule, SETUP_PROVIDER_ROW_ID) ||
            !o->component || (o->component & (o->component - 1)) ||
            (o->component & ~r->offered) || !o->operations || (o->operations & ~7U) ||
            o->related_count > SETUP_EFFECT_LIMIT(o->primary.object.kind) ||
            o->dependency_count > i || (o->dependency_count && !o->dependencies) ||
            !provider_image(&o->primary, r->route))
            return 0;
        if ((o->primary.object.kind == OBJ_PACKAGE || o->primary.object.kind == OBJ_DEVICE) &&
            (!terminated(o->hardware_ids, SETUP_DATA) || !*o->hardware_ids ||
             !provider_inf_section(o->inf_section) ||
             !o->inf || !o->catalog || !o->binary))
            return 0;
        for (j = 0; j < i; ++j)
            if (provider_equal(r->objects[j].rule, o->rule) ||
                provider_overlap(&r->objects[j].primary.object, &o->primary.object))
                return 0;
        for (j = 0; j < i; ++j) {
            const struct setup_provider_object *prior = &r->objects[j];
            for (k = 0; k < prior->related_count; ++k)
                if (provider_overlap(&prior->related[k].object, &o->primary.object))
                    return 0;
            for (l = 0; l < o->related_count; ++l) {
                if (provider_overlap(&prior->primary.object, &o->related[l].object))
                    return 0;
                for (m = 0; m < prior->related_count; ++m)
                    if (provider_overlap(&prior->related[m].object, &o->related[l].object))
                        return 0;
            }
        }
        for (j = 0; j < o->dependency_count; ++j) {
            if (!provider_token(o->dependencies[j], SETUP_PROVIDER_ROW_ID))
                return 0;
            for (k = 0; k < i && !provider_equal(o->dependencies[j], r->objects[k].rule); ++k)
                ;
            if (k == i || (o->operations & ~r->objects[k].operations))
                return 0;
        }
        for (j = 0; j < o->related_count; ++j) {
            const struct setup_object *target = &o->related[j].object;
            if (o->related[j].verified_source || !provider_image(&o->related[j], r->route) ||
                provider_overlap(target, &o->primary.object))
                return 0;
            for (k = 0; k < j; ++k)
                if (provider_overlap(target, &o->related[k].object))
                    return 0;
        }
    }
    return 1;
}

enum setup_reason setup_provider_reason(enum setup_provider_status status, int durable)
{
    switch (status) {
    case PROVIDER_OK: return REASON_NONE;
    case PROVIDER_SCHEMA: return durable ? REASON_RECORD : REASON_REQUEST;
    case PROVIDER_OWNER: return REASON_OWNER;
    default: return REASON_EVIDENCE;
    }
}

static int provider_wdm_version(const struct setup_provider_row *r)
{
    if (r->family == SETUP_NT_X86)
        return (r->major == 5 && r->minor <= 1) ||
               (r->major == 6 && r->minor <= 1);
    return r->family == SETUP_NT_X64 &&
           ((r->major == 5 && r->minor == 2) ||
            (r->major == 6 && r->minor <= 1));
}

enum setup_reason setup_provider_row(const struct setup_system *s,
                                    const struct setup_provider_row **row)
{
    const struct setup_provider_manifest *m = s->provider;
    unsigned i, j, bits;
    *row = 0;
    if (!m)
        return REASON_NONE;
    if (m->schema != SETUP_PROVIDER_SCHEMA || m->rule_version != SETUP_PROVIDER_RULE_VERSION ||
        !provider_id(m->id) || !m->identity || !m->source ||
        !(bits = provider_bits(m)) || !m->rows || !m->row_count || m->row_count > SETUP_LIMIT ||
        !m->checks || !m->checks->validate || !m->checks->start_check || !m->checks->guard ||
        !m->checks->guard_child || !m->checks->verify)
        return REASON_REQUEST;
    for (i = 0; i < m->row_count; ++i) {
        const struct setup_provider_row *r = &m->rows[i];
        if (!provider_token(r->id, SETUP_PROVIDER_ROW_ID) || !r->offered ||
            (r->offered & ~bits) || r->route < PROVIDER_SCM || r->route > PROVIDER_WDM ||
            r->pairing < PROVIDER_NO_TRANSPORT || r->pairing > PROVIDER_CHILD_QUERY ||
            (r->pairing && (!r->restart || r->pairing !=
               (r->route == PROVIDER_SCM ? PROVIDER_IOCTL : PROVIDER_CHILD_QUERY))) ||
            r->family < SETUP_NT34 || r->family > SETUP_NT_X64 ||
            r->arch != (r->family == SETUP_NT_X64 ? ARCH_AMD64 : ARCH_X86) ||
            !provider_grammar(r))
            return REASON_REQUEST;
        for (j = 0; j < i; ++j)
            if (provider_equal(r->id, m->rows[j].id))
                return REASON_REQUEST;
        if (r->family != s->family || r->arch != s->arch || r->major != s->os_major ||
            r->minor != s->os_minor || r->build != s->os_build)
            continue;
        if (*row)
            return REASON_FAMILY;
        *row = r;
    }
    if (!*row)
        return REASON_FAMILY;
    if ((*row)->route == PROVIDER_WDM && !provider_wdm_version(*row))
        return REASON_FAMILY;
    return (*row)->qualified && ((*row)->required & ~s->provider_predicates) == 0 ?
           REASON_NONE : REASON_UNQUALIFIED;
}

int setup_provider_binding_valid(const struct setup_provider_binding *binding, const char *owner)
{
    if (!terminated(binding->owner, sizeof(binding->owner)) ||
        !terminated(binding->row, sizeof(binding->row)) ||
        !provider_equal(binding->owner, owner))
        return 0;
    return *owner ? provider_id(binding->owner) &&
                    provider_token(binding->row, sizeof(binding->row)) &&
                    binding->family >= SETUP_NT34 && binding->family <= SETUP_NT_X64 &&
                    (binding->route == PROVIDER_SCM ||
                     (binding->route == PROVIDER_WDM && binding->family != SETUP_NT34)) &&
                    binding->offered && !(binding->offered & ~CMP_PROVIDER_MASK) :
                    !binding->row[0] && !binding->offered;
}

int setup_provider_retained_name(const struct setup_object *object)
{
    struct setup_provider_image image;
    if (object->kind != OBJ_FILE && object->kind != OBJ_SERVICE &&
        object->kind != OBJ_START && object->kind != OBJ_PACKAGE &&
        object->kind != OBJ_VALUE && object->kind != OBJ_DEVICE)
        return 0;
    image.object = *object;
    image.desired = absent;
    image.verified_source = 0;
    image.sharing = PROVIDER_INSTANCE;
    image.source_path = NULL;
    return provider_image(&image, PROVIDER_WDM);
}

static int provider_record_target(const struct setup_provider_binding *binding,
                                  const struct setup_object *target, unsigned long control)
{
    struct setup_provider_image image;
    image.object = *target;
    image.desired = absent;
    image.verified_source = 0;
    image.sharing = PROVIDER_INSTANCE;
    image.source_path = 0;
    if (!provider_image(&image, binding->route))
        return 0;
    if (target->kind == OBJ_VALUE) {
        const char *digits = target->name + sizeof("SYSTEM\\ControlSet") - 1;
        return control == 100UL * (digits[0] - '0') + 10UL * (digits[1] - '0') +
                          (digits[2] - '0');
    }
    return 1;
}

int setup_provider_entry_valid(const struct setup_provider_binding *binding,
                               const struct setup_provider_row *row, const char *root,
                               unsigned long control, unsigned components,
                               const struct setup_entry *entry)
{
    unsigned i, j;
    int claim = (entry->flags & ENTRY_CLEANUP_CLAIM) != 0;
    if (claim ? ((entry->claim_components & ~binding->offered) ||
                 !(entry->claim_components & entry->owners)) : entry->claim_components)
        return 0;
    if (entry->owners == CMP_COMMON) {
        struct setup_object objects[3];
        struct setup_snapshot command;
        if ((entry->flags & ENTRY_CLEANUP_CLAIM) ||
            !registration_objects(root, binding->owner, objects, &command))
            return 0;
        for (i = 0; i < 3; ++i)
            if (provider_same_object(&entry->object, &objects[i]))
                return i != 1 || same(&entry->installed, &command);
        return 0;
    }
    if (!(entry->flags & ENTRY_OWNED) || (entry->owners & (entry->owners - 1)) ||
        (!(entry->owners & components) && !(entry->flags & ENTRY_CLEANUP_CLAIM)) ||
        !provider_record_target(binding, &entry->object, control))
        return 0;
    if (!row)
        return 0;
    for (i = 0; i < row->object_count; ++i) {
        const struct setup_provider_object *o = &row->objects[i];
        if (entry->owners != o->component)
            continue;
        if (provider_same_object(&entry->object, &o->primary.object)) {
            if (!claim)
                return 1;
            if (o->primary.sharing != PROVIDER_SHARED || o->related_count)
                return 0;
            for (j = 0; j < o->dependency_count; ++j) {
                unsigned k;
                for (k = 0; k < i && !provider_equal(o->dependencies[j], row->objects[k].rule); ++k)
                    ;
                if (k == i || !(entry->claim_components & row->objects[k].component))
                    return 0;
            }
            return 1;
        }
        if (!(entry->flags & ENTRY_CLEANUP_CLAIM))
            for (j = 0; j < o->related_count; ++j)
                if (provider_same_object(&entry->object, &o->related[j].object))
                    return 1;
    }
    return 0;
}

int setup_provider_bound(const struct setup_system *s, const struct setup_provider_row *r,
                         const struct setup_provider_binding *b)
{
    if (!r)
        return !s->provider && !b->owner[0] && !b->row[0];
    return b->family == r->family && b->route == r->route &&
           b->offered == r->offered && provider_id(b->owner) &&
           provider_token(b->row, sizeof(b->row)) &&
           provider_equal(b->owner, s->provider->id) && provider_equal(b->row, r->id);
}

int setup_provider_step_valid(const struct setup_provider_row *r, const struct setup_step *s,
                              enum setup_operation op)
{
    unsigned i, j;
    if (op < SETUP_INSTALL || op > SETUP_UNINSTALL || !s->component ||
        (s->component & ~r->offered))
        return 0;
    if (s->action == STEP_RESTART)
        return r->restart && s->verify == VERIFY_BOOT && s->inverse_verify == VERIFY_BOOT &&
               !s->handback && !s->i2c_verify && !s->inverse_i2c_verify &&
               !s->smb_verify && !s->inverse_smb_verify;
    if ((s->action != STEP_WRITE && s->action != STEP_INVENTORY) ||
        (s->owners_after & ~s->component) || s->refresh_default)
        return 0;
    for (i = 0; i < r->object_count; ++i) {
        const struct setup_provider_object *o = &r->objects[i];
        if (o->component != s->component || !provider_same_object(&o->primary.object, &s->object))
            continue;
        if (!(o->operations & (1U << op)) || o->related_count != s->related_count ||
            ((s->entry_flags & ENTRY_CLEANUP_CLAIM) &&
             (op != SETUP_UNINSTALL || s->action != STEP_INVENTORY ||
              s->owners_after != s->component || o->primary.sharing != PROVIDER_SHARED ||
              o->related_count)) ||
            (op == SETUP_UNINSTALL && s->owners_after && !(s->entry_flags & ENTRY_CLEANUP_CLAIM)) ||
            (op == SETUP_UNINSTALL ? !s->retirement ||
             (!same(&s->intended, &s->first_original) &&
              (s->action != STEP_INVENTORY || o->primary.sharing != PROVIDER_SHARED)) :
             s->retirement || !s->ownership || s->owners_after != s->component ||
             (!o->primary.verified_source &&
                              !same(&s->intended, &o->primary.desired))))
            return 0;
        for (j = 0; j < o->related_count; ++j)
            if (!provider_same_object(&o->related[j].object, &s->related[j].object) ||
                (s->related[j].owners_after & ~s->component) ||
                (op == SETUP_UNINSTALL ? !s->related[j].track ||
                    !same(&s->related[j].intended, &s->related[j].first_original) :
                    (!s->related[j].track || s->related[j].owners_after != s->component ||
                     !same(&s->related[j].intended, &o->related[j].desired))))
                return 0;
        return 1;
    }
    return 0;
}

int setup_provider_selector_match(const struct setup_system *s,
                                  const struct setup_provider_object *o)
{
    const struct setup_provider_wdm_evidence *match = NULL;
    unsigned i;
    if (o->primary.object.kind != OBJ_DEVICE && o->primary.object.kind != OBJ_PACKAGE)
        return 1;
    if (!s->provider_wdm || s->provider_wdm_count > SETUP_LIMIT)
        return 0;
    for (i = 0; i < s->provider_wdm_count; ++i) {
        const struct setup_provider_wdm_evidence *e = &s->provider_wdm[i];
        if (!valid_object(&e->object))
            return 0;
        if (!provider_same_object(&e->object, &o->primary.object))
            continue;
        if (match)
            return 0;
        match = e;
    }
    return match && match->controller &&
           terminated(match->hardware_ids, SETUP_DATA) &&
           provider_equal(match->hardware_ids, o->hardware_ids) &&
           terminated(match->inf_section, SETUP_NAME) &&
           provider_equal(match->inf_section, o->inf_section) &&
           match->inf == o->inf && match->catalog == o->catalog &&
           match->binary == o->binary;
}

static int provider_source_path(const struct setup_system *s, const struct setup_entry *source,
                                const char *path)
{
    const char *observed = source && s->provider_source_paths ?
                           s->provider_source_paths[source - s->sources] : NULL;
    return terminated(observed, SETUP_NAME) && provider_path(observed) &&
           provider_equal(observed, path);
}

int setup_provider_images_match(const struct setup_system *s, const struct setup_step *step)
{
    const struct setup_provider_row *r;
    const struct setup_entry *source;
    const struct setup_object *object = &step->object;
    const struct setup_snapshot *intended = &step->intended;
    const char *path = NULL;
    unsigned i;
    if (!step->provider.owner[0] || step->provider_operation == SETUP_UNINSTALL ||
        step->action == STEP_RESTART)
        return 1;
    if (step->action == STEP_PROVIDER_REGISTRATION) {
        object = &step->related[0].object;
        intended = &step->related[0].intended;
    } else {
        if (setup_provider_row(s, &r) != REASON_NONE || !r)
            return 0;
        for (i = 0; i < r->object_count; ++i)
            if (provider_same_object(object, &r->objects[i].primary.object))
                break;
        if (i == r->object_count)
            return 0;
        if (!r->objects[i].primary.verified_source)
            return 1;
        path = r->objects[i].primary.source_path;
    }
    if (s->source_count > SETUP_LIMIT || !s->sources)
        return 0;
    source = lookup(s->sources, s->source_count, object);
    return source && (!path || provider_source_path(s, source, path)) &&
           source->live.presence == STATE_PRESENT &&
           source->live.type == SETUP_BACKUP && same(&source->live, intended);
}

int setup_provider_predicates_match(const struct setup_system *s,
                                    const struct setup_provider_object *o, int inverse)
{
    return !((inverse ? o->inverse_predicates : o->forward_predicates) &
             ~s->provider_predicates);
}

static int provider_plan_valid(const struct setup_system *s, const struct setup_plan *p,
                               int durable)
{
    const struct setup_provider_row *r;
    unsigned i, mask, previous = 0;
    unsigned char seen[SETUP_LIMIT] = { 0 };
    int writes = 0, registered = 0;
    enum setup_reason reason = setup_provider_row(s, &r);
    if ((reason != REASON_NONE && !(durable && reason == REASON_UNQUALIFIED)) ||
        !setup_provider_bound(s, r, &p->provider))
        return 0;
    mask = r ? r->offered : COMPONENTS;
    if ((p->request.selected | p->request.previous | p->selected | p->removed) & ~mask)
        return 0;
    if (!r) {
        for (i = 0; i < p->count; ++i)
            if (((p->steps[i].component | p->steps[i].owners_after) & CMP_PROVIDER_MASK) ||
                p->steps[i].provider.owner[0])
                return 0;
        return 1;
    }
    if (!p->manifest || !p->source ||
        (!durable && (p->manifest != s->provider->identity || p->source != s->provider->source)) ||
        p->request.family != r->family || p->request.operation < SETUP_INSTALL ||
        p->request.operation > SETUP_UNINSTALL || p->blocked || p->consent ||
        p->selected != p->request.selected ||
        (p->request.operation == SETUP_UNINSTALL ?
         p->selected || p->removed != p->request.previous :
         p->removed || (p->request.previous & ~p->selected)))
        return 0;
    for (i = 0; i < p->count; ++i) {
        const struct setup_step *step = &p->steps[i];
        unsigned rule;
        if (step->action == STEP_PROVIDER_REGISTRATION) {
            if (!setup_provider_bound(s, r, &step->provider) ||
                step->provider_manifest != p->manifest ||
                step->provider_operation != p->request.operation || !registration_valid(s, step, 1) ||
                (!durable && !setup_provider_images_match(s, step)) ||
                (step->retirement ? i + 1 != p->count : i != 0))
                return 0;
            registered = 1;
            continue;
        }
        if ((!durable && !setup_provider_images_match(s, step)) ||
            !setup_provider_bound(s, r, &step->provider) || step->provider_manifest != p->manifest ||
            step->provider_operation != p->request.operation ||
            ((step->component & ~(p->request.operation == SETUP_UNINSTALL ?
                                  p->request.previous : p->request.selected)) &&
             !(p->request.operation == SETUP_UNINSTALL &&
               ((step->retirement && (p->request.previous == 0 ||
                 (step->entry_flags & ENTRY_CLEANUP_CLAIM))) ||
                (step->action == STEP_RESTART && p->request.previous == 0)))) ||
            (step->action != STEP_RESTART &&
             !provider_record_target(&p->provider, &step->object, p->control_set)) ||
            !setup_provider_step_valid(r, step, p->request.operation) ||
            (step->action == STEP_RESTART && ((i + 1 != p->count &&
                                                !(i + 2 == p->count &&
                                                  p->steps[i+1].action == STEP_PROVIDER_REGISTRATION)) || !i ||
                                               step->inverse_after != 1)))
            return 0;
        if (step->action == STEP_RESTART)
            continue;
        for (rule = 0; rule < step->related_count; ++rule)
            if (!provider_record_target(&p->provider, &step->related[rule].object, p->control_set))
                return 0;
        writes |= step->action != STEP_INVENTORY;
        for (rule = 0; rule < r->object_count; ++rule)
            if (provider_same_object(&r->objects[rule].primary.object, &step->object))
                break;
        if (rule == r->object_count || (previous && (p->request.operation == SETUP_UNINSTALL ?
            rule + 1 >= previous : rule + 1 <= previous)))
            return 0;
        if (!durable && !setup_provider_predicates_match(s, &r->objects[rule],
                                                       p->request.operation == SETUP_UNINSTALL))
            return 0;
        if (!durable && p->request.operation != SETUP_UNINSTALL &&
            !setup_provider_selector_match(s, &r->objects[rule]))
            return 0;
        seen[rule] = 1;
        previous = rule + 1;
    }
    if (p->request.operation != SETUP_UNINSTALL) {
        if (s->provider_registration && !registered)
            return 0;
        for (i = 0; i < r->object_count; ++i) {
            const struct setup_provider_object *o = &r->objects[i];
            unsigned j;
            if (!(o->operations & (1U << p->request.operation)) ||
                !(o->component & p->selected))
                continue;
            if (!seen[i])
                return 0;
            for (j = 0; j < o->dependency_count; ++j) {
                unsigned k;
                for (k = 0; k < i && !provider_equal(o->dependencies[j], r->objects[k].rule); ++k)
                    ;
                if (k == i || !seen[k])
                    return 0;
            }
        }
    }
    if (r->restart && writes && p->steps[p->count - 1].action != STEP_RESTART &&
        !(p->count > 1 && p->steps[p->count - 1].action == STEP_PROVIDER_REGISTRATION &&
          p->steps[p->count - 2].action == STEP_RESTART))
        return 0;
    return 1;
}

int setup_provider_plan_valid(const struct setup_system *s, const struct setup_plan *p)
{
    return provider_plan_valid(s, p, 0);
}

int setup_provider_plan_record_valid(const struct setup_system *s, const struct setup_plan *p)
{
    return provider_plan_valid(s, p, 1);
}

static void provider_plan(struct planning *p, const struct setup_provider_row *r)
{
    const struct setup_system *s = p->sys;
    struct setup_plan *out = p->out;
    const struct setup_request *req = &out->request;
    unsigned i, j;
    int writes = 0;
    int removal = req->operation == SETUP_UNINSTALL, claims = 0;
    if (!removal)
        provider_registration(p, 0);
    for (i = 0; i < r->object_count && p->error == REASON_NONE; ++i) {
        const struct setup_provider_object *o = &r->objects[removal ? r->object_count-i-1 : i];
        const struct setup_entry *e = observed(p, &o->primary.object);
        const struct setup_entry *source;
        const struct setup_snapshot *to = &o->primary.desired;
        struct setup_step *step;
        int retain = 0;
        unsigned membership = removal ? req->previous : req->selected;
        if (!(o->operations & (1U << req->operation)) ||
            (!(o->component & (removal ? req->previous : req->selected)) &&
             !(removal && e && (e->flags & ENTRY_CLEANUP_CLAIM))))
            continue;
        if (removal && e && (e->flags & ENTRY_CLEANUP_CLAIM))
            membership = e->claim_components;
        for (j = 0; j < o->dependency_count; ++j) {
            unsigned k;
            for (k = 0; !provider_equal(o->dependencies[j], r->objects[k].rule); ++k)
                ;
            if (!(r->objects[k].component & membership)) {
                p->error = REASON_REQUEST;
                return;
            }
        }
        if (((removal ? o->inverse_predicates : o->forward_predicates) &
             ~s->provider_predicates) != 0) {
            p->error = REASON_EVIDENCE;
            return;
        }
        for (j = 0; j < s->entry_count; ++j)
            if (provider_same_object(&s->entries[j].object, &o->primary.object) &&
                &s->entries[j] != e) {
                p->error = REASON_EVIDENCE;
                return;
            }
        if (removal) {
            if (!e || !(e->owners & o->component) || !(e->flags & ENTRY_OWNED))
                continue;
            if (o->primary.sharing == PROVIDER_SHARED &&
                (e->flags & (ENTRY_SHARED | ENTRY_PREEXISTING | ENTRY_CLEANUP_CLAIM))) {
                if (o->related_count) {
                    p->error = REASON_OWNER;
                    return;
                }
                retain = (e->flags & (ENTRY_SHARED | ENTRY_PREEXISTING)) == ENTRY_SHARED &&
                         same(&e->live, &e->installed);
                if (retain || (e->flags & ENTRY_PREEXISTING) ||
                    ((e->flags & ENTRY_CLEANUP_CLAIM) && !same(&e->live, &e->installed)))
                    to = &e->live;
                else
                    to = &e->original;
            } else if (!same(&e->live, &e->installed)) {
                p->error = REASON_OWNER;
                return;
            } else
                to = &e->original;
        } else if (o->primary.verified_source) {
            source = lookup(s->sources, s->source_count, &o->primary.object);
            if (!provider_source_path(s, source, o->primary.source_path) ||
                source->live.presence != STATE_PRESENT || source->live.type != SETUP_BACKUP) {
                p->error = REASON_SOURCE;
                return;
            }
            to = &source->live;
        }
        if (!removal && !setup_provider_selector_match(s, o)) {
            p->error = REASON_EVIDENCE;
            return;
        }
        if (!removal && e && ((e->flags & ENTRY_OWNED) ?
            !same(&e->live, &e->installed) :
            e->live.presence == STATE_PRESENT && !(e->flags & ENTRY_REPLACEABLE) &&
            !(o->primary.sharing == PROVIDER_SHARED && (e->flags & ENTRY_SHARED) &&
              !o->related_count && same(&e->live, to)))) {
            p->error = REASON_OWNER;
            return;
        }
        if (e && (e->flags & ENTRY_LOADED) && !same(&e->live, to)) {
            /* Loaded transitions and Last Known Good are owed by the legacy
             * guest gates in 7.6.7 item 1 and platform 0008 S3a. */
            p->error = REASON_LOADED;
            return;
        }
        j = out->count;
        change(p, o->primary.object, to, o->component,
               removal ? STEP_WRITE : STEP_INVENTORY, 1, removal);
        if (out->count != j) {
            step = &out->steps[j];
            writes |= step->action != STEP_INVENTORY;
            step->entry_flags &= ~ENTRY_CLEANUP_CLAIM;
            if (retain) {
                claims = 1;
                step->owners_after = o->component;
                step->entry_flags |= ENTRY_CLEANUP_CLAIM;
            }
            if (!removal && e && !(e->flags & ENTRY_OWNED) &&
                (e->flags & ENTRY_SHARED))
                step->entry_flags |= ENTRY_PREEXISTING;
            if (!setup_provider_step_valid(r, step, req->operation))
                p->error = REASON_REQUEST;
        }
    }
    out->selected = req->selected;
    out->removed = removal ? req->previous : 0;
    if (r->restart && writes && p->error == REASON_NONE)
        boundary(p, removal ? (req->previous ? req->previous : r->offered) :
                 req->selected, VERIFY_BOOT, VERIFY_BOOT,
                 1, 0, VERIFY_OBJECT, VERIFY_OBJECT);
    if (removal && !claims)
        provider_registration(p, 1);
    for (i = 0; i < out->count; ++i) {
        out->steps[i].provider = out->provider;
        out->steps[i].provider_manifest = out->manifest;
        out->steps[i].provider_operation = req->operation;
        if (p->error == REASON_NONE && out->steps[i].action == STEP_PROVIDER_REGISTRATION &&
            !registration_valid(s, &out->steps[i], 1))
            p->error = REASON_REQUEST;
    }
    if (p->error == REASON_NONE)
        p->error = setup_provider_reason(s->provider->checks->validate(s->provider, r, s, out), 0);
}

static enum setup_reason preflight(const struct setup_system *s, const struct setup_request *r,
                                    const struct setup_provider_row *row)
{
    unsigned i, bits = row ? row->offered : COMPONENTS;
    int discovery = !row && s->inf_discovery && s->family == SETUP_NT_X86 &&
                    s->arch == ARCH_X86 && s->os == OS_OTHER && s->os_major >= 5;
    if (r->family != s->family || !s->native_view ||
        (!row && !discovery && (s->family != SETUP_NT34 || s->os < OS_NT31 ||
                  s->os > OS_NT40 || s->arch != ARCH_X86)))
        return REASON_FAMILY;
    if (r->mode < SETUP_INTERACTIVE || r->mode > SETUP_PREVIEW ||
        r->operation < SETUP_INSTALL || r->operation > SETUP_UNINSTALL ||
        ((r->selected | r->previous | s->recorded_components) & ~bits) ||
        (r->operation == SETUP_UNINSTALL && r->selected))
        return REASON_REQUEST;
    if (row && r->operation != SETUP_UNINSTALL && (r->previous & ~r->selected))
        return REASON_REQUEST;
    if (!s->administrator || s->virtualized || ((row || discovery) && s->os_major >= 6 && !s->elevated))
        return REASON_ACCESS;
    if (s->concurrent)
        return REASON_CONCURRENT;
    if (s->peer_invalid)
        return REASON_RECORD;
    if (s->pending || s->pending_owner[0])
        return REASON_PENDING;
    if (discovery) {
        if (!s->control_set || !s->observation || s->fs == FS_UNKNOWN ||
            !terminated(s->root, SETUP_ROOT) || !*s->root)
            return REASON_EVIDENCE;
        if (s->record_present && !s->record_valid)
            return REASON_RECORD;
        return r->mode == SETUP_PREVIEW ? REASON_NONE : REASON_UNQUALIFIED;
    }
    if (!terminated(s->root, SETUP_ROOT) || !*s->root ||
        !valid_entries(s->entries, s->entry_count) ||
        !valid_entries(s->sources, s->source_count) || !valid_affected(s) ||
        !s->control_set || !s->observation ||
        !s->inventory_complete || s->fs == FS_UNKNOWN)
        return REASON_EVIDENCE;
    for (i = 0; i < s->entry_count; ++i)
        if (s->entries[i].owners & ~(bits | (row && !s->provider_registration ? 0U : CMP_COMMON)))
            return REASON_REQUEST;
    if (s->record_present) {
        if (!setup_provider_bound(s, row, &s->recorded_provider))
            return REASON_REQUEST;
        if (!s->record_valid || !s->identity || s->record_identity != s->identity ||
            !terminated(s->record_root, SETUP_ROOT) || !equal(s->root, s->record_root) ||
            s->recorded_components != r->previous ||
            !s->record_control_set ||
            (s->record_control_set != s->control_set &&
             s->record_control_set != s->previous_control_set))
            return REASON_RECORD;
    } else if (r->operation != SETUP_INSTALL || r->previous)
        return REASON_RECORD;
    if (s->dependency_owner[0])
        return REASON_OWNER;
    if (r->operation != SETUP_UNINSTALL &&
        (!s->source_ok || !s->source || !s->manifest || !s->prompt_free))
        return REASON_SOURCE;
    if (row && r->operation != SETUP_UNINSTALL &&
        (s->manifest != s->provider->identity || s->source != s->provider->source))
        return REASON_SOURCE;
    if (s->old_platform_combined && r->operation != SETUP_UNINSTALL)
        return REASON_OLD_PLATFORM_INPUT;
    if (!s->platnt_absent || !s->platform_clear)
        return REASON_OWNER;
    return REASON_NONE;
}

static void refuse(struct setup_plan *p, enum setup_reason reason)
{
    p->count = 0;
    p->restart = 0;
    p->selected = p->consent = p->removed = 0;
    p->reason = reason;
    p->result = EXIT_REFUSED;
    if (reason == REASON_PLATFORM_PORT || reason == REASON_OWNER ||
        reason == REASON_OLD_PLATFORM_INPUT)
        p->result = EXIT_OWNER;
    if (reason == REASON_PENDING)
        p->result = p->preview ? EXIT_DONE : EXIT_PENDING;
}

static enum setup_reason install_reason(const struct setup_system *s, unsigned bit)
{
    if (s->old_platform_input & bit)
        return REASON_OLD_PLATFORM_INPUT;
    if (s->competing & bit)
        return REASON_OWNER;
    if (bit == CMP_HIDI) {
        if (s->legacy_hidi_exact &&
            (!s->legacy_hidi_ready ||
             ((s->takeover & CMP_HIDI) && !s->legacy_hidi_timed_takeover)))
            return REASON_UNQUALIFIED;
        if ((!s->i2c_bus_ready && !s->i2c_bus_offer) || !s->base_before_pointer)
            return REASON_PLATFORM_BUS;
        if (!s->i2c_owner_clear && !(s->takeover & s->handback_ready & CMP_HIDI))
            return REASON_STAND_DOWN;
    }
    return REASON_NONE;
}

static enum setup_reason input_reason(const struct setup_system *s, unsigned bit)
{
    if (s->competing & bit)
        return REASON_OWNER;
    if (bit == CMP_PS2) {
        if (s->platform_ports || (s->takeover & CMP_PS2))
            return REASON_PLATFORM_PORT;
        if (!s->class_safe)
            return REASON_CLASS;
        if (!s->stock_ports || !s->stock_guard || !s->stock_files ||
            s->ps2_refusal != PS2_ADMITTED)
            return REASON_RECOVERY;
    }
    if (bit == CMP_SMB &&
        (s->smb_input.kind != OBJ_DEVICE || !valid_object(&s->smb_input) ||
         !s->smb_input.name[0] ||
         ((s->device_missing & CMP_SMB) && !(s->recorded_components & CMP_SMB))))
        return REASON_EVIDENCE;
    if (bit == CMP_HIDI &&
        (s->i2c_input.kind != OBJ_DEVICE || !valid_object(&s->i2c_input) ||
         !s->i2c_input.name[0] || ((s->i2c_keyboard || (s->os == OS_NT31 && s->nt31_i2c_keyboard)) &&
         !s->independent_input)))
        return REASON_RECOVERY;
    return REASON_NONE;
}

static void result(struct setup_plan *out)
{
    unsigned i;
    int pending = 0;
    enum setup_reason owner = REASON_NONE;
    if (out->blocked_count) {
        out->reason = out->blocked_targets[0].reason;
        for (i = 0; i < out->blocked_count; ++i) {
            const struct setup_blocked_target *target = &out->blocked_targets[i];
            pending |= target->pending;
            if (owner == REASON_NONE &&
                (target->reason == REASON_OWNER || target->reason == REASON_PLATFORM_PORT ||
                 target->reason == REASON_STAND_DOWN || target->reason == REASON_OLD_PLATFORM_INPUT))
                owner = target->reason;
        }
        if (!out->preview) {
            out->result = out->count || pending ? EXIT_PENDING :
                          (owner != REASON_NONE ? EXIT_OWNER : EXIT_REFUSED);
            if (out->result == EXIT_OWNER)
                out->reason = owner;
        }
    } else if (!out->preview && out->restart) {
        out->result = EXIT_RESTART;
    }
}

static void smb_check(struct planning *, unsigned, enum setup_verify, enum setup_verify);

static void stand_down_smb(struct planning *p)
{
    struct setup_object old = object(OBJ_START, "platsmb", "");
    struct setup_object rdc = object(OBJ_SERVICE, "RDCSMB", "");
    struct setup_snapshot off = dword(4);
    const struct setup_entry *prior = observed(p, &old);
    const struct setup_snapshot *now = current(p, &old);
    const struct setup_snapshot *replacement = current(p, &rdc);
    unsigned first;
    if (prior && (prior->flags & ENTRY_OWNED) && same(now, &off) &&
        same(now, &prior->installed) && start_value(&prior->original, 3))
        return;
    if (!start_value(now, 3) ||
        (replacement->presence != STATE_ABSENT &&
         (replacement->type != SETUP_SERVICE_DATA || replacement->length < 3 ||
          replacement->bytes[0] != 4))) {
        p->target = old;
        p->error = REASON_OWNER;
        return;
    }
    first = p->out->count;
    change(p, old, &off, CMP_SMB, STEP_WRITE, 1, 0);
    if (p->error == REASON_NONE) {
        unsigned check = p->out->count;
        boundary(p, CMP_SMB, VERIFY_BOOT, VERIFY_BOOT, first + 1, 0,
                 VERIFY_OBJECT, VERIFY_OBJECT);
        smb_check(p, check, VERIFY_RELEASED_SMB, VERIFY_PLATFORM_SMB);
    }
}

static void release_hidi_for_upgrade(struct planning *p)
{
    struct setup_object image = object(OBJ_FILE, SETUP_HIDI_IMAGE, "");
    struct setup_object start = object(OBJ_VALUE, SETUP_HIDI_KEY, "Start");
    const struct setup_entry *e = observed(p, &image);
    const struct setup_entry *src = lookup(p->sys->sources, p->sys->source_count, &image);
    const struct setup_snapshot *configured = current(p, &start);
    unsigned disable = p->out->count + 1;
    if (!(p->out->request.previous & p->sys->recorded_components & CMP_HIDI) ||
        !e || !src || same(&e->live, &src->live) ||
        e->owners != CMP_HIDI || !(e->flags & ENTRY_OWNED) ||
        (e->flags & ENTRY_SHARED) || e->live.presence != STATE_PRESENT ||
        !same(&e->live, &e->installed) ||
        !start_value(configured, 1) || configured->bytes[0] != 1)
        return;
    p->target = start;
    if (!hidi_registration_owned(p)) {
        p->error = REASON_OWNER;
        return;
    }
    if (!p->sys->i2c_client_released || p->sys->i2c_input.kind != OBJ_DEVICE) {
        p->error = REASON_STAND_DOWN;
        return;
    }
    hidi_start(p, 4, 1);
    if (p->error != REASON_NONE)
        return;
    boundary(p, CMP_HIDI, VERIFY_BOOT, VERIFY_BOOT, disable, 0,
             VERIFY_RELEASED_I2C, VERIFY_RDC_I2C);
    p->hidi_upgrade_release = 1;
}

static unsigned install_steps(struct planning *p, unsigned installs, unsigned *staged)
{
    const struct setup_system *s = p->sys;
    unsigned i;
    if (!installs)
        return 0;
    p->hidi_upgrade_release = 0;
    common(p, installs);
    if (p->error != REASON_NONE)
        return 0;
    if ((installs & CMP_HIDI) && s->legacy_hidi_exact) {
        release_hidi_for_upgrade(p);
        if (p->error != REASON_NONE)
            return CMP_HIDI;
        if (p->hidi_upgrade_release) {
            /* Keep the image inverse beyond the activation boot's inverse
             * boundary, independently of any other driver changes. */
            class_value(p, KEYBOARD_CLASS, s->keyboard_additional & CMP_HIDI, 0);
            class_value(p, POINTER_CLASS, s->pointer_additional & CMP_HIDI, 0);
            start_driver(p, &drivers[2], START_STAGE | START_ENABLE);
            if (p->error != REASON_NONE)
                return CMP_HIDI;
            boundary(p, CMP_HIDI, VERIFY_BOOT, VERIFY_BOOT, p->out->count, 0,
                     VERIFY_RDC_I2C, VERIFY_RELEASED_I2C);
            installs &= ~CMP_HIDI;
        }
    }
    for (i = 0; i < LENGTH(drivers); ++i) {
        const struct driver *d = &drivers[i];
        struct setup_object svc = object(OBJ_SERVICE, d->name, "");
        unsigned before = p->out->count;
        if (!(installs & d->bit) || exact_hidi(p, d) || d->bit == CMP_SERIAL)
            continue;
        if (d->bit == CMP_HIDI && s->i2c_bus_offer) {
            payload(p, SETUP_BUS_IMAGE, CMP_HIDI);
            if (p->error != REASON_NONE)
                return d->bit;
            before = p->out->count;
        }
        payload(p, d->file, d->bit);
        if (p->error != REASON_NONE)
            return d->bit;
        if (before < p->out->count && p->out->steps[before].action == STEP_DEFER_FILE) {
            const struct setup_snapshot *configured = current(p, &svc);
            if (configured->presence == STATE_PRESENT &&
                configured->type == SETUP_SERVICE_DATA && configured->length >= 3 &&
                configured->bytes[0] == 1 && !(s->takeover & d->bit))
                continue;
            *staged |= d->bit;
            block(p, svc, d->bit, REASON_LOADED, 1);
        }
    }
    installs &= ~*staged;
    if (installs & s->takeover & CMP_SMB) {
        stand_down_smb(p);
        if (p->error != REASON_NONE)
            return CMP_SMB;
    }
    if ((installs & CMP_HIDI) && !s->i2c_owner_clear) {
        struct setup_object old = object(OBJ_START, "plathidi", "");
        struct setup_object rdc = object(OBJ_SERVICE, "RDCHIDI", "");
        struct setup_snapshot off = dword(4), disabled = service(&drivers[2], 4);
        const struct setup_snapshot *replacement = current(p, &rdc);
        unsigned before = p->out->count;
        if (s->legacy_hidi_exact) {
            struct setup_object root = object(OBJ_KEY, SETUP_HIDI_KEY, "");
            if (!hidi_registration_owned(p) ||
                (current(p, &root)->presence != STATE_ABSENT &&
                 !s->legacy_hidi_retained_root) ||
                replacement->presence != STATE_ABSENT) {
                p->target = root;
                p->error = REASON_OWNER;
                return CMP_HIDI;
            }
        }
        if (!i2c_new_takeover(p) ||
            (replacement->presence != STATE_ABSENT && !same(replacement, &disabled))) {
            p->target = old;
            p->error = REASON_STAND_DOWN;
            return CMP_HIDI;
        }
        change(p, old, &off, CMP_HIDI, STEP_WRITE, 1, 0);
        if (p->error == REASON_NONE)
            boundary(p, CMP_HIDI, VERIFY_BOOT, VERIFY_BOOT, before + 1, 0,
                     VERIFY_I2C_STOOD_DOWN, VERIFY_PLATFORM_I2C);
    }
    for (i = 0; i < LENGTH(drivers); ++i) {
        if (!(installs & drivers[i].bit) || exact_hidi(p, &drivers[i]))
            continue;
        if (drivers[i].bit == CMP_SERIAL)
            start_serial(p);
        else
            start_driver(p, &drivers[i], START_STAGE);
        if (p->error != REASON_NONE)
            return drivers[i].bit;
    }
    class_value(p, KEYBOARD_CLASS, s->keyboard_additional & installs & ~CMP_SERIAL, 0);
    class_value(p, POINTER_CLASS, s->pointer_additional & installs & ~CMP_SERIAL, 0);
    if (p->error != REASON_NONE)
        return 0;
    for (i = 0; i < LENGTH(drivers); ++i) {
        if (!(installs & drivers[i].bit) || drivers[i].bit == CMP_SERIAL)
            continue;
        start_driver(p, &drivers[i], exact_hidi(p, &drivers[i]) ?
                     START_STAGE | START_ENABLE : START_ENABLE);
        if (p->error != REASON_NONE)
            return drivers[i].bit;
    }
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i)
        if (installs & setup_hosted[i].component) {
            start_hosted(p, &setup_hosted[i]);
            if (p->error != REASON_NONE)
                return setup_hosted[i].component;
        }
    return 0;
}

static enum setup_verify i2c_check(const struct setup_system *s, unsigned mask,
                                   enum setup_verify check)
{
    return (mask & CMP_HIDI) && s->i2c_input.kind == OBJ_DEVICE ? check : VERIFY_OBJECT;
}

static void smb_check(struct planning *p, unsigned before, enum setup_verify forward,
                      enum setup_verify reverse)
{
    struct setup_step *s;
    if (p->out->count == before)
        return;
    s = &p->out->steps[before];
    s->smb_input = p->sys->smb_input;
    s->smb_verify = forward;
    s->inverse_smb_verify = reverse;
}

static void plan_once(const struct setup_system *s, const struct setup_request *r,
                      struct setup_plan *out, unsigned kept)
{
    struct planning p;
    unsigned i, retiring, installs, staged = 0, start = 0, reverse_after = 0;
    unsigned handbacks = 0, handback_start, deferred_after = 0;
    int stock_switch = 0, platform_i2c = 0, platform_smb = 0, smb_switch = 0;
    const struct setup_provider_row *row;
    enum setup_reason reason = setup_provider_row(s, &row);
    if (reason == REASON_NONE)
        reason = preflight(s, r, row);
    out->count = out->blocked_count = out->removed = 0;
    out->recovery_required = 0;
    for (i = 0; i < sizeof(out->other_owner); ++i)
        out->other_owner[i] = 0;
    if (row && s->root && terminated(s->root, SETUP_ROOT)) {
        char path[SETUP_NAME];
        if (!setup_provider_directory(s->root, s->provider->id, path))
            reason = REASON_REQUEST;
    }
    out->request = *r;
    out->preview = r->mode == SETUP_PREVIEW;
    out->root = s->root;
    out->identity = s->identity;
    out->source = s->source;
    out->manifest = s->manifest;
    out->observation = s->observation;
    out->boot = s->boot;
    out->control_set = s->control_set;
    out->generation = s->generation;
    out->physical_access = s->fs == FS_FAT || s->fs == FS_HPFS;
    out->selected = out->blocked = out->consent = 0;
    out->reason = REASON_NONE;
    out->result = EXIT_DONE;
    out->restart = 0;
    {
        /* Static, so that its padding is zero: the plan digest covers it. */
        static const struct setup_provider_binding empty = { { 0 }, { 0 }, SETUP_NT34, PROVIDER_SCM, 0 };
        out->provider = empty;
    }
    if (reason == REASON_NONE && out->capacity && !out->steps)
        reason = REASON_EVIDENCE;
    if (reason != REASON_NONE) {
        const char *owner = reason == REASON_PENDING ? s->pending_owner :
                            reason == REASON_OWNER ? s->dependency_owner :
                            reason == REASON_RECORD ? s->pending_owner : "";
        out->recovery_required = reason == REASON_PENDING && s->pending;
        for (i = 0; i < sizeof(out->other_owner) - 1 && owner[i]; ++i)
            out->other_owner[i] = owner[i];
        refuse(out, reason);
        return;
    }
    p.sys = s;
    p.hidi_upgrade_release = 0;
    p.kept = kept;
    p.out = out;
    p.error = REASON_NONE;
    if (row) {
        const char *id = s->provider->id;
        for (i = 0; id[i]; ++i)
            out->provider.owner[i] = (char)upper(id[i]);
        for (i = 0; row->id[i]; ++i)
            out->provider.row[i] = (char)upper(row->id[i]);
        out->provider.family = row->family;
        out->provider.route = row->route;
        out->provider.offered = row->offered;
        out->manifest = s->provider->identity;
        out->source = s->provider->source;
        provider_plan(&p, row);
        if (p.error != REASON_NONE)
            refuse(out, p.error);
        return;
    }
    if (s->family == SETUP_NT_X86 && s->inf_discovery) {
        unsigned requested = r->selected | r->previous;
        for (i = 0; i < sizeof(drivers) / sizeof(drivers[0]); ++i)
            if (requested & drivers[i].bit)
                block(&p, object(OBJ_PACKAGE, drivers[i].name, ""), drivers[i].bit,
                      REASON_UNQUALIFIED, 0);
        if (requested & CMP_SERIAL)
            block(&p, object(OBJ_DEVICE, "Serial", ""), CMP_SERIAL, REASON_SERIAL, 0);
        for (i = 0; i < SETUP_HOSTED_COUNT; ++i)
            if (requested & setup_hosted[i].component)
                block(&p, object(OBJ_DEVICE, "Hosted", ""), setup_hosted[i].component,
                      REASON_HOSTED, 0);
        result(out);
        return;
    }
    installs = r->selected & COMPONENTS;
    retiring = r->previous & ~r->selected & COMPONENTS;
    p.serial_new = p.serial_old = object(OBJ_DEVICE, "RDCTSER", "");
    p.serial_running = p.hosted_held = 0;
    p.retained = 0;
    if (r->operation != SETUP_INSTALL) {
        /* An owned image, including a retained touch generation, is
         * cleaned up by the component's retirement. */
        for (i = 0; i < LENGTH(routes); ++i) {
            const struct driver *d = routes[i];
            const struct setup_hosted *h = setup_hosted_of(d->bit);
            unsigned g;
            for (g = 0; g < ((d->bit & TOUCH) ? 2U : 1U); ++g) {
                struct setup_object file = object(OBJ_FILE, h ? h->image[g] :
                                                  d->bit == CMP_SERIAL ? tser_images[g] :
                                                  d->file, "");
                const struct setup_entry *e = observed(&p, &file);
                if (!(r->selected & d->bit) && e && (e->flags & ENTRY_OWNED) &&
                    (e->owners & d->bit))
                    retiring |= d->bit;
            }
        }
    }
    for (i = 0; i < LENGTH(drivers); ++i) {
        const struct driver *d = &drivers[i];
        struct setup_object svc = object(OBJ_SERVICE, d->name, "");
        if (!(installs & d->bit))
            continue;
        reason = install_reason(s, d->bit);
        if (reason == REASON_NONE)
            reason = input_reason(s, d->bit);
        if (reason == REASON_NONE &&
            ((s->keyboard_additional | s->pointer_additional) & d->bit) &&
            !s->class_safe)
            reason = REASON_CLASS;
        if (reason == REASON_NONE) {
            const struct setup_entry *keyboard = class_entry(&p, KEYBOARD_CLASS);
            const struct setup_entry *pointer = class_entry(&p, POINTER_CLASS);
            if (keyboard && (s->keyboard_additional & d->bit) &&
                (keyboard->flags & ENTRY_OWNED) &&
                ((keyboard->flags & ENTRY_SHARED) || !same(&keyboard->live, &keyboard->installed))) {
                block(&p, keyboard->object, d->bit, REASON_CLASS, 0);
                installs &= ~d->bit;
                continue;
            }
            if (pointer && (s->pointer_additional & d->bit) &&
                (pointer->flags & ENTRY_OWNED) &&
                ((pointer->flags & ENTRY_SHARED) || !same(&pointer->live, &pointer->installed))) {
                block(&p, pointer->object, d->bit, REASON_CLASS, 0);
                installs &= ~d->bit;
                continue;
            }
        }
        if (reason != REASON_NONE) {
            block(&p, svc, d->bit, reason, 0);
            installs &= ~d->bit;
        }
    }
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i)
        if ((installs & setup_hosted[i].component) &&
            (reason = setup_hosted_reason(s)) != REASON_NONE) {
            block(&p, object(OBJ_KEY, setup_hosted[i].key, ""), setup_hosted[i].component,
                  reason, 0);
            installs &= ~setup_hosted[i].component;
        }
    if (installs && !s->simple_shell && (s->shell == SHELL_UNKNOWN ||
                     (s->os != OS_NT40 && s->shell != SHELL_PROGRAM_MANAGER))) {
        refuse(out, REASON_EVIDENCE);
        return;
    }
    while (installs) {
        unsigned before = out->count, blocked = out->blocked_count;
        unsigned blocked_mask = out->blocked, consent = out->consent;
        int restart = out->restart;
        unsigned failed;
        staged = 0;
        failed = install_steps(&p, installs, &staged);
        if (p.error == REASON_NONE)
            break;
        if (!failed || p.error == REASON_CAPACITY) {
            struct setup_object agent = object(OBJ_FILE, "RDCHID\\RDCHMON.EXE", "");
            reason = p.error;
            if (reason == REASON_UNQUALIFIED && same_object(&p.target, &agent))
                block(&p, agent, CMP_COMMON, reason, 0);
            refuse(out, reason);
            return;
        }
        /* Retry without this component, including any class membership,
         * staging and collateral writes from the discarded attempt. */
        out->count = before;
        out->blocked_count = blocked;
        out->blocked = blocked_mask;
        out->consent = consent;
        out->restart = restart;
        reason = p.error;
        p.error = REASON_NONE;
        /* A hosted activation hold is pending its version's reading. */
        block(&p, p.target, failed, reason, (failed & p.hosted_held) != 0);
        installs &= ~failed;
    }
    installs &= ~staged;
    out->consent |= installs & s->takeover;
    out->selected = installs;
    for (i = 0; i < out->count; ++i) {
        const struct setup_step *step = &out->steps[i];
        if (step->action == STEP_RESTART) {
            start = reverse_after = 0;
            stock_switch = 0;
        }
        if (step->action == STEP_DEFER_FILE || step->ownership || class_write(step) ||
            replaces_loaded(&p, step)) {
            start |= step->component;
            if (!reverse_after)
                reverse_after = step->id;
        }
        if (step->ownership && step->object.kind == OBJ_START &&
            equal(step->object.name, "i8042prt"))
            stock_switch = 1;
        if (step->ownership && step->object.kind == OBJ_START &&
            (step->component & CMP_SMB))
            smb_switch = 1;
    }
    if (start) {
        unsigned before = out->count;
        boundary(&p, start, (start & CMP_PS2 & ~staged) ? VERIFY_RDC_INPUT : VERIFY_BOOT,
                 stock_switch ? VERIFY_STOCK_INPUT :
                 ((start & CMP_PS2 & ~staged) ? VERIFY_RDC_INPUT : VERIFY_BOOT),
                 reverse_after, 0, i2c_check(s, start & ~staged, VERIFY_RDC_I2C),
                 i2c_check(s, start & ~staged,
                           (r->previous & CMP_HIDI) ? VERIFY_RDC_I2C : VERIFY_RELEASED_I2C));
        /* The check boot asks for a pointer only if there was one before. */
        if (stock_switch && s->stock_pointer && out->count != before)
            out->steps[before].object = object(OBJ_DEVICE, "PointerPort", "");
        if (start & CMP_SMB & ~staged)
            smb_check(&p, before, VERIFY_RDC_SMB, smb_switch ? VERIFY_RELEASED_SMB :
                      ((r->previous & CMP_SMB) ? VERIFY_RDC_SMB : VERIFY_RELEASED_SMB));
        /* An enabled original must serve its own port again. */
        if (start & CMP_SERIAL)
            serial_check(&p, before, VERIFY_RDC_SERIAL, &p.serial_new,
                         p.serial_running ? VERIFY_RDC_SERIAL : VERIFY_RELEASED_SERIAL,
                         p.serial_running ? &p.serial_old : &p.serial_new);
    }
    /* Unselected generations no bootable set names any more. */
    if (installs & CMP_SERIAL) {
        struct setup_object svc = object(OBJ_SERVICE, SERIAL_DRIVER->name, "");
        const struct setup_entry *e = observed(&p, &svc);
        retained_generations(&p, tser_images, tser_refs, serial_selected(current(&p, &svc)),
                             e ? serial_selected(&e->live) : -1, CMP_SERIAL, 0);
    }
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i) {
        const struct setup_hosted *h = &setup_hosted[i];
        struct setup_object path = object(OBJ_VALUE, h->key, "ImagePath");
        const struct setup_entry *e = observed(&p, &path);
        if (installs & h->component)
            retained_generations(&p, h->image, h->reference,
                                 hosted_selected(h, current(&p, &path)),
                                 e ? hosted_selected(h, &e->live) : -1, h->component, 0);
    }

    /* Probe exact cleanup before changing owners. A known residual holds
     * its component, including the originals and the running service. */
    for (i = 0; i < LENGTH(routes) && p.error == REASON_NONE; ++i) {
        const struct driver *d = routes[i];
        unsigned before = out->count, blocked = out->blocked_count;
        int restart = out->restart;
        if (!(retiring & d->bit))
            continue;
        p.target = object(OBJ_SERVICE, d->name, "");
        reason = (r->previous & d->bit) ? input_reason(s, d->bit) : REASON_NONE;
        if (reason == REASON_NONE) {
            if ((r->previous & d->bit) && stop_driver(&p, d) && d->bit != CMP_PS2) {
                struct setup_object old = old_owner(d);
                const struct setup_entry *e = observed(&p, &old);
                if (removed_i2c_owner(d, e))
                    change(&p, old, &e->live, d->bit, STEP_INVENTORY, 0, 1);
                else if (e && (e->flags & ENTRY_OWNED))
                    change(&p, old, &e->original, d->bit, STEP_WRITE, 1, 0);
            }
            retire_driver(&p, d, r->purge);
            reason = p.error;
        }
        out->count = before;
        out->restart = restart;
        if (reason == REASON_CAPACITY)
            break;
        p.error = REASON_NONE;
        if (reason != REASON_NONE && blocked == out->blocked_count)
            block(&p, p.target, d->bit, reason, 1);
        if (blocked != out->blocked_count)
            retiring &= ~d->bit;
    }
    retiring &= ~class_hold(&p, KEYBOARD_CLASS, retiring,
                            s->keyboard_additional & installs);
    retiring &= ~class_hold(&p, POINTER_CLASS, retiring,
                            s->pointer_additional & installs);

    for (i = 0; i < LENGTH(routes); ++i) {
        const struct driver *d = routes[i];
        struct setup_object old = old_owner(d);
        const struct setup_entry *e = observed(&p, &old);
        if ((retiring & r->previous & d->bit) && d->bit != CMP_PS2 &&
            e && (e->flags & ENTRY_OWNED) && !removed_i2c_owner(d, e) &&
            !(s->handback_verified & d->bit)) {
            unsigned before = out->count;
            if (stop_driver(&p, d)) {
                unsigned check = out->count;
                platform_i2c |= d->bit == CMP_HIDI;
                platform_smb |= d->bit == CMP_SMB;
                handbacks |= d->bit;
                boundary(&p, d->bit, VERIFY_BOOT, VERIFY_BOOT,
                         before == out->count ? 0 : before + 1, 0,
                         d->bit == CMP_HIDI ? VERIFY_I2C_STOOD_DOWN : VERIFY_OBJECT,
                         d->bit == CMP_HIDI ? VERIFY_RDC_I2C : VERIFY_OBJECT);
                if (d->bit == CMP_SMB)
                    smb_check(&p, check, VERIFY_RELEASED_SMB, VERIFY_RDC_SMB);
            }
        }
    }
    handback_start = out->count + 1;
    for (i = 0; i < LENGTH(routes); ++i) {
        const struct driver *d = routes[i];
        struct setup_object old = old_owner(d);
        const struct setup_entry *e = observed(&p, &old);
        if (!(retiring & r->previous & d->bit))
            continue;
        if ((d->bit == CMP_HIDI && platform_i2c) || (d->bit == CMP_SMB && platform_smb)) {
            change(&p, old, &e->original, d->bit, STEP_WRITE, 1, 0);
        } else {
            if (stop_driver(&p, d)) {
                handbacks |= d->bit;
                if (d->bit == CMP_SMB)
                    platform_smb = e && (e->flags & ENTRY_OWNED);
            }
            if (removed_i2c_owner(d, e))
                change(&p, old, &e->live, d->bit, STEP_INVENTORY, 0, 1);
        }
    }
    class_value(&p, KEYBOARD_CLASS, s->keyboard_additional & installs, retiring);
    class_value(&p, POINTER_CLASS, s->pointer_additional & installs, retiring);
    if (handbacks || out->count >= handback_start) {
        unsigned before = out->count;
        int stock = (retiring & r->previous & CMP_PS2) != 0;
        boundary(&p, retiring, stock ? VERIFY_STOCK_INPUT : VERIFY_BOOT,
                 (handbacks & CMP_PS2) ? VERIFY_RDC_INPUT :
                 (stock ? VERIFY_STOCK_INPUT : VERIFY_BOOT),
                 handback_start, handbacks,
                 i2c_check(s, handbacks, platform_i2c ? VERIFY_PLATFORM_I2C : VERIFY_RELEASED_I2C),
                 i2c_check(s, handbacks, platform_i2c ? VERIFY_I2C_STOOD_DOWN : VERIFY_RDC_I2C));
        if (handbacks & CMP_SMB)
            smb_check(&p, before, platform_smb ? VERIFY_PLATFORM_SMB : VERIFY_RELEASED_SMB,
                      platform_smb ? VERIFY_RELEASED_SMB : VERIFY_RDC_SMB);
        if (handbacks & CMP_SERIAL) {
            struct setup_object touch = object(OBJ_VALUE, SERIAL_DRIVER->parameters,
                                               "SerialTouch");
            struct setup_object port;
            /* The port it served, or only the stopped service when the port
             * evidence is gone. */
            if (serial_port(&p, current(&p, &touch), &port) != REASON_NONE)
                port = object(OBJ_DEVICE, "RDCTSER", "");
            serial_check(&p, before, VERIFY_RELEASED_SERIAL, &port, VERIFY_RDC_SERIAL, &port);
        }
    }
    for (i = 0; i < LENGTH(routes); ++i)
        if (retiring & routes[i]->bit) {
            unsigned before = out->count;
            retire_driver(&p, routes[i], r->purge);
            while (before < out->count) {
                const struct setup_step *step = &out->steps[before++];
                if (!deferred_after && step->action == STEP_DEFER_FILE)
                    deferred_after = step->id;
            }
        }
    if (deferred_after)
        boundary(&p, retiring, VERIFY_BOOT, VERIFY_BOOT, deferred_after, 0,
                 VERIFY_OBJECT, VERIFY_OBJECT);
    out->removed = retiring;
    /* A referenced generation keeps the record until a later run. */
    if (p.retained && !r->selected)
    {
        const char *image = SETUP_TSER_IMAGE;
        for (i = 0; !(p.retained & CMP_SERIAL) && i < SETUP_HOSTED_COUNT; ++i)
            if (p.retained & setup_hosted[i].component) {
                image = setup_hosted[i].image[0];
                break;
            }
        block(&p, object(OBJ_FILE, image, ""), CMP_COMMON, REASON_LOADED, 1);
    }
    if (r->purge) {
        /* These routes are already retired. Their binding exports still
         * belong to the installation record and are eligible for purge. */
        for (i = 0; i < LENGTH(routes); ++i)
            if (!((r->selected | r->previous) & routes[i]->bit))
                retire_calibration_bindings(&p, routes[i], 1);
        for (i = 0; i < s->entry_count; ++i) {
            const struct setup_entry *e = &s->entries[i];
            unsigned k;
            if (e->object.kind != OBJ_VALUE || !(e->flags & ENTRY_OWNED) ||
                e->live.presence == STATE_ABSENT)
                continue;
            for (k = 0; k < LENGTH(routes); ++k) {
                const struct driver *d = routes[k];
                if ((r->selected & d->bit) || (r->previous & d->bit) ||
                    !equal(e->object.name, d->retained))
                    continue;
                if ((e->flags & ENTRY_SHARED) || e->owners != d->bit)
                    block(&p, e->object, d->bit, REASON_OWNER, 1);
                else
                    change(&p, e->object, &absent, d->bit, STEP_WRITE, 0, 1);
            }
        }
    }
    if (!r->selected && !out->blocked && s->record_present &&
        r->operation != SETUP_INSTALL && p.error == REASON_NONE) {
        unsigned before = out->count;
        int restart = out->restart;
        retire_common(&p, r->purge);
        if (p.error != REASON_NONE && p.error != REASON_CAPACITY) {
            struct setup_object target = out->count > before ?
                out->steps[out->count - 1].object : object(OBJ_FILE, "RDCHID\\SETUP.EXE", "");
            reason = p.error;
            out->count = before;
            out->restart = restart;
            p.error = REASON_NONE;
            block(&p, target, CMP_COMMON, reason, 1);
        }
    }
    if (p.error == REASON_NONE) {
        unsigned keys = retiring;
        unsigned last = out->count;
        struct setup_step deferred;
        if (r->purge)
            keys |= COMPONENTS & ~r->selected & ~out->blocked;
        if (!r->selected && !out->blocked && s->record_present &&
            r->operation != SETUP_INSTALL)
            keys |= CMP_COMMON;
        if (last && out->steps[last - 1].final_deferred) {
            deferred = out->steps[--out->count];
            retire_keys(&p, keys, r->purge, NULL);
            if (next(&p, deferred.component)) {
                deferred.id = out->count;
                deferred.after = out->count - 1;
                out->steps[deferred.after] = deferred;
            }
        } else
            retire_keys(&p, keys, r->purge, NULL);
    }
    if (p.error != REASON_NONE)
        refuse(out, p.error);
    else
        result(out);
}

/* The items are planned before the removals, so a removal that is then held
 * takes a second pass, which keeps the item of the driver that stays. */
void setup_plan(const struct setup_system *s, const struct setup_request *r,
                struct setup_plan *out)
{
    unsigned kept;
    plan_once(s, r, out, 0);
    kept = r->previous & ~r->selected & ~out->removed & COMPONENTS;
    if (kept && out->selected && !out->provider.owner[0])
        plan_once(s, r, out, kept);
}

static unsigned long digest_bytes(unsigned long digest, const void *data, unsigned size)
{
    const unsigned char *bytes = data;
    while (size--)
        digest = ((digest ^ *bytes++) * 16777619UL) & 0xffffffffUL;
    return digest;
}

unsigned long setup_plan_digest(const struct setup_plan *p)
{
    unsigned long digest = 2166136261UL;
    unsigned root_length = 0;
    if (p->count > p->capacity || p->count > SETUP_LIMIT || p->blocked_count > SETUP_LIMIT ||
        (p->count && !p->steps) || !p->root)
        return 0;
    while (root_length < SETUP_ROOT && p->root[root_length])
        ++root_length;
    if (root_length == SETUP_ROOT)
        return 0;
    digest = digest_bytes(digest, &p->count, sizeof(p->count));
    digest = digest_bytes(digest, &p->request, sizeof(p->request));
    digest = digest_bytes(digest, p->root, root_length + 1);
    digest = digest_bytes(digest, &p->identity,
                          offsetof(struct setup_plan, blocked_targets) -
                          offsetof(struct setup_plan, identity));
    digest = digest_bytes(digest, p->blocked_targets,
                          p->blocked_count * sizeof(p->blocked_targets[0]));
    return digest_bytes(digest, p->steps, p->count * sizeof(p->steps[0]));
}

enum setup_reason setup_authorize(const struct setup_plan *p,
                                  const struct setup_decision *d,
                                  unsigned long observation, unsigned long generation)
{
    if (p->preview)
        return REASON_REQUEST;
    if (p->result == EXIT_REFUSED || p->result == EXIT_OWNER ||
        (!p->count && p->result == EXIT_PENDING))
        return p->reason;
    if (!d || !d->accepted)
        return REASON_CANCELLED;
    if (d->displayed != p || d->observation != observation || p->observation != observation ||
        d->generation != generation || p->generation != generation ||
        d->selected != p->selected || d->request.family != p->request.family ||
        d->request.operation != p->request.operation || d->request.mode != p->request.mode ||
        d->request.selected != p->request.selected || d->request.previous != p->request.previous ||
        d->request.purge != p->request.purge ||
        d->request.yes_requested != p->request.yes_requested ||
        d->request.log_requested != p->request.log_requested)
        return REASON_STALE;
    if (d->plan_digest != setup_plan_digest(p))
        return REASON_STALE;
    if (p->consent && p->request.mode != SETUP_INTERACTIVE)
        return REASON_CONSENT;
    if ((d->consent & p->consent) != p->consent)
        return REASON_CONSENT;
    return REASON_NONE;
}

void setup_event(const struct setup_plan *p, struct setup_event *e)
{
    e->result = p->result;
    e->reason = p->reason;
    e->selected = p->selected & (COMPONENTS | CMP_PROVIDER_MASK);
    e->blocked = p->blocked & (COMPONENTS | CMP_COMMON);
    e->steps = p->count;
    e->restart = p->restart != 0;
    e->physical_access = p->physical_access != 0;
}

int setup_step_event(const struct setup_plan *p, unsigned index, struct setup_step_event *e)
{
    const struct setup_step *s;
    if (index >= p->count)
        return 0;
    s = &p->steps[index];
    e->id = s->id;
    e->component = s->component & (COMPONENTS | CMP_COMMON | CMP_PROVIDER_MASK);
    e->action = s->action;
    e->verify = s->verify;
    e->inverse_verify = s->inverse_verify;
    e->inverse_after = s->inverse_after;
    e->i2c_verify = s->i2c_verify;
    e->inverse_i2c_verify = s->inverse_i2c_verify;
    e->smb_verify = s->smb_verify;
    e->inverse_smb_verify = s->inverse_smb_verify;
    e->i2c_timed = s->i2c_timed;
    e->handback = s->handback & COMPONENTS;
    switch (s->action) {
    case STEP_PROVIDER_REGISTRATION:
    case STEP_WRITE: e->inverse_action = INVERSE_WRITE; break;
    case STEP_DEFER_FILE: e->inverse_action = INVERSE_DEFERRED_FILE; break;
    case STEP_RESTART: e->inverse_action = INVERSE_RESTART; break;
    case STEP_STOP_AGENT:
        e->inverse_action = s->inverse.presence == STATE_PRESENT ? INVERSE_AGENT : INVERSE_NONE;
        break;
    default: e->inverse_action = INVERSE_NONE; break;
    }
    e->ownership = s->ownership != 0;
    e->retirement = s->retirement != 0;
    if (s->action == STEP_RESTART)
        e->subject = SUBJECT_BOOT;
    else if (s->action == STEP_STOP_AGENT)
        e->subject = SUBJECT_PROCESS;
    else if (s->object.kind == OBJ_FILE)
        e->subject = SUBJECT_FILE;
    else if (s->object.kind == OBJ_SHELL)
        e->subject = SUBJECT_SHELL;
    else if (s->object.kind == OBJ_START && equal(s->object.name, "i8042prt"))
        e->subject = SUBJECT_STOCK;
    else if (s->object.kind == OBJ_SERVICE || s->object.kind == OBJ_START)
        e->subject = SUBJECT_SERVICE;
    else
        e->subject = SUBJECT_REGISTRY;
    return 1;
}

int setup_blocked_event(const struct setup_plan *p, unsigned index, struct setup_blocked_event *e)
{
    const struct setup_blocked_target *target;
    if (index >= p->blocked_count)
        return 0;
    target = &p->blocked_targets[index];
    e->id = index + 1;
    e->component = target->component & (COMPONENTS | CMP_COMMON);
    e->reason = target->reason;
    e->kind = target->object.kind;
    e->pending = target->pending != 0;
    return 1;
}
