/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_SETUPALLOW_H
#define CF_SETUPALLOW_H

/* Keep these lists readable by the guest readings judge. */
static const char *const setup_marks[] = {
    "<user>", "<computer>", "<domain>", "<path>", "<network path>",
    "<address or identifier>", "<private field>"
};

static const char *const setup_variables[] = { "%SystemRoot%", "%USERPROFILE%" };

static const char *const setup_classes[] = {
    "Mouse", "Keyboard", "HID", "HIDClass", "System", "Ports",
    "{4D36E96F-E325-11CE-BFC1-08002BE10318}",
    "{4D36E96B-E325-11CE-BFC1-08002BE10318}",
    "{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}",
    "{4D36E97D-E325-11CE-BFC1-08002BE10318}",
    "{4D36E978-E325-11CE-BFC1-08002BE10318}"
};

static const char *const setup_services[] = {
    "i8042prt", "mouclass", "kbdclass", "mouhid", "kbdhid", "hidusb", "sermouse",
    "rdcps2", "rdcsmb", "rdchidi", "rdchidc", "rdctouch", "rdcutpad", "platps2",
    "platsmb", "platnt", "plathidi", "plati2c"
};

static const char *const setup_config[] = {
    "HKEY_LOCAL_MACHINE", "HKLM", "HKEY_DYN_DATA",
    "StaticVxD", "Start", "DevLoader", "Driver", "LogConfig",
    "DriverDesc", "InfPath", "InfSection", "ProviderName", "DriverDate",
    "MatchingDeviceId", "DeviceDesc", "Mfg", "Class", "ClassGUID",
    "OldMouseDesc", "Old386Mouse", "OldMouse", "Diagnostics",
    "SYSTEM.INI", "WIN.INI", "boot", "386Enh", "PLATDRV", "RDCHID",
    "mouse.drv", "mouse", "load", "run"
};

/* Section and left-hand-side key names from src/vxd/inf, checked at build time. */
static const char *const setup_inf_names[] = {
    "%device%", "%i2c.desc%", "%provider%", "%ps2.desc%", "%smb.desc%",
    "1", "addreg", "class", "classguid", "classinstall",
    "classname", "configpriority", "copyfiles", "defaultdestdir", "destinationdirs",
    "device", "diskname", "i2c.desc", "irqconfig", "logconfig",
    "manufacturer", "mouclass.addreg", "mouse.desc", "plat", "plat.vxd",
    "platdev.addreg", "platdev.copy", "platdev.dev", "platdev.i2c", "platmou.copy",
    "platmou.drv", "platmou.inis", "platmou.logconfig", "platmou.ps2", "platmou.ps2.addreg",
    "platwhl.exe", "provider", "ps2.desc", "rdc", "rdc.copy",
    "rdc.device", "rdc.inis", "rdc.install", "rdc.irq", "rdc.static",
    "rdc.staticinstall", "rdchid.vxd", "rdcmou.drv", "rdcwhl.exe", "signature",
    "smb.desc", "sourcedisksfiles", "sourcedisksnames", "strings", "updateinis",
    "version", "win4g.vxd", "winhid.settings", "winhid.touch.addreg",
};

static const char *const setup_settings[] = {
    "AutoScroll", "AutoScrollSpeed", "BackKeys", "Button1", "Button2", "Button3",
    "Button4", "Button5", "BootWaitMs", "ClockCheck", "DebugLevel", "DebugPort",
    "DisableKeyboard", "DisableMouse", "ForwardKeys", "Hotkey", "I2cHid",
    "I2cHidAml", "I2cHidGpio", "Invert", "KeyboardLayout", "KeyboardNumLock",
    "KeyboardRepeatDelay", "KeyboardRepeatRate", "Lines", "MiddleButton", "MouseAccel",
    "MouseInvertWheel", "MouseSpeed", "MouseSwapButtons", "NoAutoScroll", "NoPollTimer", "Options",
    "PciReloc", "Ps2", "Ps2Byd", "Ps2MouseRate", "Ps2MouseResolution", "Ps2Poll", "Ps2Touchpad",
    "ReportWheel", "SerialTouch", "Smbus", "SmbusTouchpad", "StickDragHyst",
    "StickDriftTime", "StickEnable", "StickExtDevice", "StickGain", "StickInertia",
    "StickJenks", "StickMiddleButton", "StickMiddleScroll", "StickMinDrag",
    "StickPressSelect", "StickReach", "StickResetCheck", "StickSensitivity", "StickSkipBack", "StickSpeed",
    "StickThresh", "StickTwoHand", "StickUpThresh", "StickZTime", "Swipe3Left",
    "Swipe3Right", "Tap1", "Tap2", "Tap3", "TimerResolution", "TouchDoubleTapSlop", "TouchDoubleTapSnap",
    "TouchDoubleTapTime", "TouchEnable", "TouchFeedback", "TouchFourFingerDown",
    "TouchFourFingerLeft", "TouchFourFingerRight", "TouchFourFingerTap",
    "TouchFourFingerUp", "TouchHold", "TouchHoldTime", "TouchHorizontalScroll",
    "TouchInvertX", "TouchInvertY", "TouchMultiFinger", "TouchNative", "TouchNativeAuto",
    "TouchNaturalScroll", "TouchpadAccel", "TouchpadCornerAction1",
    "TouchpadCornerAction2", "TouchpadCornerAction3", "TouchpadCornerAction4",
    "TouchpadCornerRight", "TouchpadCornerTap", "TouchpadDisableTyping", "TouchpadDisableWithMouse",
    "TouchpadDragLock", "TouchpadEdgeScroll", "TouchpadEdgeTap", "TouchpadEnable",
    "TouchpadGestures", "TouchpadPalm", "TouchpadPinch", "TouchpadScroll",
    "TouchpadScrollCircular", "TouchpadScrollSpeed", "TouchpadSpeed", "TouchpadSwipe",
    "TouchpadTap", "TouchpadTapDrag", "TouchpadTapTime",
    "TouchpadTwoFingerRight", "TouchPenHold", "TouchPinchZoom",
    "TouchRotation", "TouchScrollStep", "TouchSwapXY", "TouchTapSlop",
    "TouchThreeFingerDown", "TouchThreeFingerLeft", "TouchThreeFingerRight",
    "TouchThreeFingerTap", "TouchThreeFingerUp", "TouchTwoFingerScroll",
    "TouchTwoFingerTap", "TouchTwoFingerTapTime", "TouchXMax", "TouchXMin", "TouchYMax",
    "TouchYMin", "TouchZoomCtrlHold", "TouchZoomStep", "TrayIcon", "WheelLines",
    "WheelMode", "WheelTarget", "XButtons",
};

/* Task 5.8 supplies the messages. The sentinel represents an empty C89
 * table. Each %s takes one word and %v takes one version word. */
static const char *const setup_messages[] = {
    0
};

#endif
