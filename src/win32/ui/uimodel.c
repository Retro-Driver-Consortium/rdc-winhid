/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "uimodel.h"
#include "rdchset.h"

#define TICK(name, label, on) { name, label, 0, 1, on, UK_TICK, UU_NONE, 0, 1, 1 }
#define CHOICE(name, label, low, high, on) { name, label, low, high, on, UK_CHOICE, UU_NONE, 0, 0, 1 }
#define NUMBER(name, label, low, high, on, unit) \
    { name, label, low, high, on, UK_NUMBER, unit, 0, 0, 1 }
#define SLIDER(name, label, low, high, on, unit, from, to, step) \
    { name, label, low, high, on, UK_SLIDER, unit, from, to, step }
#define SPEED(name) { name, NULL, 10, 1000, 100, UK_SLIDER, UU_PERCENT, 10, 1000, 0 }
#define FINE(name, label) NUMBER(name, label, 0, 255, UI_UNSET, UU_NONE)
#define YESNO(name, label) CHOICE(name, label, 0, 1, UI_UNSET)

/* In the order of enum ui_field. The table of touch settings and rdchset.h
 * have the same names, ranges and defaults; the host test compares them. */
const struct ui_def ui_defs[U_FIELDS] = {
    TICK("TouchpadTap", NULL, 1),
    TICK("TouchpadTapDrag", NULL, 1),
    TICK("TouchpadDragLock", NULL, 0),
    TICK("TouchpadSwipe", NULL, 1),
    TICK("TouchpadPinch", NULL, 0),
    TICK("TouchpadAccel", NULL, 1),
    CHOICE("TouchpadScroll", NULL, 0, 2, 2),
    CHOICE("TouchpadEdgeScroll", NULL, 0, 2, 2),
    SPEED("TouchpadSpeed"),
    SPEED("TouchpadScrollSpeed"),
    TICK("StickMiddleScroll", NULL, 1),
    SLIDER("StickSensitivity", NULL, 0, 255, UI_UNSET, UU_NONE, 0, 255, 1),
    SLIDER("StickSpeed", NULL, 0, 255, UI_UNSET, UU_NONE, 0, 255, 1),
    TICK("TouchpadTwoFingerRight", NULL, 1),
    TICK("TouchpadCornerRight", NULL, 1),
    SLIDER("TouchpadTapTime", NULL, 80, 1000, 250, UU_MS, 80, 1000, 10),
    TICK("TouchpadGestures", NULL, 1),
    TICK("StickPressSelect", NULL, UI_UNSET),
    TICK("StickResetCheck", NULL, 1),
    FINE("StickInertia", "Push back when you let go"),
    FINE("StickReach", "Reach of a press"),
    FINE("StickDragHyst", "Hold on during a drag"),
    FINE("StickMinDrag", "Least force for a drag"),
    FINE("StickThresh", "Least force for a press"),
    FINE("StickUpThresh", "Force of a click"),
    FINE("StickZTime", "Sharpness of a press"),
    FINE("StickJenks", "Double-press shape"),
    FINE("StickDriftTime", "Wait before drift is mended"),
    YESNO("StickMiddleButton", "Middle button is on"),
    YESNO("StickTwoHand", "Two-handed mode"),
    YESNO("StickSkipBack", "Still after a drag"),
    YESNO("StickExtDevice", "Outer device is on"),
    TICK("TouchHold", NULL, 1),
    SLIDER("TouchHoldTime", NULL, 0, 5000, 900, UU_MS, 200, 3000, 100),
    TICK("TouchTwoFingerTap", NULL, 1),
    TICK("TouchDoubleTapSnap", NULL, 1),
    SLIDER("TouchDoubleTapTime", NULL, 100, 2000, 500, UU_MS, 100, 1500, 50),
    TICK("TouchTwoFingerScroll", NULL, 1),
    TICK("TouchNaturalScroll", NULL, 1),
    TICK("TouchHorizontalScroll", NULL, 1),
    SLIDER("TouchScrollStep", NULL, 200, 30000, 2600, UU_SCREEN, 600, 10000, 200),
    TICK("TouchPinchZoom", NULL, 1),
    SLIDER("TouchZoomStep", NULL, 2, 200, 15, UU_PERCENT, 2, 60, 1),
    TICK("TouchMultiFinger", NULL, 1),
    CHOICE("TouchThreeFingerTap", "3 fingers: tap", 0, 10, 1),
    CHOICE("TouchThreeFingerLeft", "3 fingers: left", 0, 10, 3),
    CHOICE("TouchThreeFingerRight", "3 fingers: right", 0, 10, 2),
    CHOICE("TouchThreeFingerUp", "3 fingers: up", 0, 10, 4),
    CHOICE("TouchThreeFingerDown", "3 fingers: down", 0, 10, 5),
    CHOICE("TouchFourFingerTap", "4 fingers: tap", 0, 10, 0),
    CHOICE("TouchFourFingerLeft", "4 fingers: left", 0, 10, 6),
    CHOICE("TouchFourFingerRight", "4 fingers: right", 0, 10, 7),
    CHOICE("TouchFourFingerUp", "4 fingers: up", 0, 10, 0),
    CHOICE("TouchFourFingerDown", "4 fingers: down", 0, 10, 0),
    CHOICE("TouchRotation", NULL, 0, 270, 0),
    TICK("TouchInvertX", NULL, 0),
    TICK("TouchInvertY", NULL, 0),
    TICK("TouchSwapXY", NULL, 0),
    NUMBER("TouchTapSlop", "Finger may slip in a tap", 50, 20000, 1000, UU_SCREEN),
    NUMBER("TouchDoubleTapSlop", "Two taps may be apart", 0, 20000, 2500, UU_SCREEN),
    NUMBER("TouchTwoFingerTapTime", "Longest two-finger tap", 50, 2000, 350, UU_MS),
    NUMBER("TouchZoomCtrlHold", "Ctrl stays down after zoom", 0, 10000, 0, UU_MS),
    NUMBER("TouchXMin", "Left edge (raw)", 0, 65535, 0, UU_NONE),
    NUMBER("TouchXMax", "Right edge (raw)", 0, 65535, 65535, UU_NONE),
    NUMBER("TouchYMin", "Top edge (raw)", 0, 65535, 0, UU_NONE),
    NUMBER("TouchYMax", "Bottom edge (raw)", 0, 65535, 65535, UU_NONE),
    CHOICE("TouchNative", "Let Windows 7 do the touch", 0, 2, 0),
    TICK("TouchPenHold", NULL, 0),
    CHOICE("SerialTouch", NULL, 0, 15, 0),
    CHOICE("SerialTouch", NULL, 0, 9, 0),
    CHOICE("SerialTouch", NULL, 0, 38400, 0),
    SPEED("MouseSpeed"),
    TICK("MouseAccel", NULL, 0),
    TICK("MouseSwapButtons", NULL, 0),
    TICK("MouseInvertWheel", NULL, 0),
    SLIDER("WheelLines", NULL, 1, 50, 3, UU_NONE, 1, 20, 1),
    CHOICE("WheelTarget", NULL, 0, 1, 0),
    TICK("Invert", NULL, 0),
    CHOICE("MiddleButton", NULL, 0, 2, 1),
    SPEED("AutoScrollSpeed"),
    TICK("XButtons", NULL, 1),
    CHOICE("RdcUsbPadLayout", NULL, 0, 2, 0),
    CHOICE("RdcUsbPadTriggerButtons", NULL, 0, 1, UI_UNSET),
    CHOICE("RdcUsbPadTopUsage", NULL, 4, 5, 5),
    SLIDER("RdcUsbPadTriggerThreshold", NULL, 0, 254, 30, UU_OF255, 0, 254, 1),
    SLIDER("RdcUsbPadDeadzone", NULL, 0, 32767, 0, UU_ZONE, 0, 16384, 328),
    TICK("RdcUsbPadGuideButton", NULL, 1),
    TICK("ShowStatus", NULL, 1),
    CHOICE("QuickSaveKey", NULL, 0, 4, 0),
    TICK("TouchSound", NULL, 0),
    TICK("TouchSoundLift", NULL, 0),
    CHOICE("TouchSoundKind", NULL, 0, 5, 0),
    SLIDER("TouchSoundPitch", NULL, 37, 10000, 1000, UU_HZ, 100, 4000, 50),
    SLIDER("TouchSoundLength", NULL, 10, 1000, 50, UU_MS, 10, 500, 10),
    CHOICE(NULL, NULL, 0, UI_CHOICES - 1, 0),
    CHOICE("DebugLevel", NULL, 0, 2, 1),
    CHOICE("Ps2MouseRate", "PS/2 mouse: reports a second", 10, 200, 100),
    CHOICE("Ps2MouseResolution", "PS/2 mouse: steps for 1 mm", 0, 3, 2),
    CHOICE("Ps2Poll", "PS/2 port without its interrupt", 0, 1, 0),
    CHOICE("Ps2Byd", "PS/2 pad is a BYD pad", 0, 1, 0),
    CHOICE("Ps2Touchpad", "PS/2 pad: use its gestures", 0, 1, 1),
    CHOICE("Smbus", "Pads on SMBus", 0, 2, 1),
    NUMBER("BootWaitMs", "Wait for devices at start", 0, 200000, 1500, UU_MS),
    CHOICE("HelperTimer", "Fast timer", 0, 1, 1),
    CHOICE("ClockCheck", "Check the clock", 0, 1, 1),
    CHOICE("ReportWheel", "Tell Windows about the wheel", 0, 1, 1),
    CHOICE("WheelMode", "Who gets the wheel", 0, 2, 0)
};

/* The power-on values of the stick settings from U_INERTIA on. */
static const BYTE stick_power_on[] = { 6, 10, 255, 20, 8, 255, 38, 135, 5, 1, 0, 0, 1 };

int ui_nt(const struct ui_model *m)
{
    return !m->system.win9x;
}

static int modern(const struct ui_model *m)
{
    return ui_nt(m) && m->system.major >= 5;
}

static int in(unsigned field, unsigned first, unsigned last)
{
    return field >= first && field <= last;
}

struct ui_store *ui_store_of(struct ui_model *m, unsigned kind)
{
    unsigned i;

    for (i = 0; i < m->stores; ++i)
        if (m->store[i].kind == kind) return &m->store[i];
    return NULL;
}

static int shown_pad(const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    if (field == U_TAPTIME) return s->kind == US_PAD;
    if (field == U_GESTURES)
        return s->kind == US_PAD && (s->place == PADSET_USB || s->place == PADSET_I2C);
    if (field == U_RESETCHECK)
        return s->kind == US_STICK && (s->place == PADSET_SMBUS || s->place == PADSET_RDCHID);
    if (in(field, U_PRESSSELECT, U_EXTDEVICE))
        return s->kind == US_STICK && (s->place == PADSET_SMBUS || s->place == PADSET_PS2);
    if (field > U_PAD_LAST) return 0;
    return (padmodel_fields(s->place, s->kind == US_PAD, s->kind == US_STICK, &m->system) &
            PADSET_BIT(field)) != 0;
}

static int shown_start(const struct ui_model *m, unsigned field)
{
    switch (field) {
    case U_MRATE: case U_MRES: case U_BOOTWAIT: case U_CLOCK:
        return ui_nt(m) && !modern(m);
    case U_PS2POLL:
        return !ui_nt(m);
    case U_FASTTIMER:
        return ui_nt(m) && m->system.major < 6;
    case U_PS2PAD: case U_BYD: case U_SMBUS: case U_REPORTWHEEL: case U_WHEELMODE:
        return ui_nt(m);
    }
    return 0;
}

int ui_shown(const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    if (field >= U_FIELDS) return 0;
    switch (s->kind) {
    case US_PAD:
    case US_STICK:
        return shown_pad(m, s, field);
    case US_TOUCH:
        if (!in(field, U_HOLD, U_PENHOLD)) return 0;
        /* Serial controllers tell one contact. */
        if (s->serial_only && (field == U_TWOTAP || in(field, U_SCREENSCROLL, U_T4DOWN) ||
                               field == U_TWOTAPTIME || field == U_CTRLHOLD || field == U_PENHOLD))
            return 0;
        if (field == U_NATIVE)
            return s->place == UP_USB && ui_nt(m) &&
                   (m->system.major > 6 || (m->system.major == 6 && m->system.minor >= 1));
        return 1;
    case US_SERIAL:
        return in(field, U_PORT, U_BAUD);
    case US_MOUSE:
        /* The filter of 2000 to 7 leaves the pointer of a PS/2 mouse to Windows. */
        if (s->place == PADSET_PS2 && modern(m)) return field == U_MINVERT;
        return ui_nt(m) && in(field, U_MSPEED, U_MINVERT);
    case US_USER:
        if (in(field, U_SHOWSTATUS, U_LOGLEVEL)) return field != U_SHOWSTATUS || m->tray;
        if (field == U_WINVERT) return !ui_nt(m);
        /* The status program sends lines only where Windows does not. */
        if (field == U_WLINES) return !modern(m);
        /* Windows 95: for a USB touch pad's wheel. */
        if (field == U_WTARGET) return ui_nt(m) || m->system.minor < 10;
        return in(field, U_WLINES, U_XBUTTONS);
    case US_GAME:
        return in(field, U_LAYOUT, U_GUIDE);
    case US_START:
        return in(field, U_MRATE, U_WHEELMODE) && shown_start(m, field);
    }
    return 0;
}

int ui_enabled(const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    const DWORD *now = s->now;

    (void)m;
    if (!s->writable || (s->calibrated && ui_direction(field))) return 0;
    switch (field) {
    case PADSET_TAPDRAG: return now[PADSET_TAP] != 0;
    case PADSET_DRAGLOCK: return now[PADSET_TAP] && now[PADSET_TAPDRAG];
    case U_TAPTIME: return now[PADSET_TAP] != 0;
    case PADSET_SCROLLSPEED: return now[PADSET_SCROLL] || now[PADSET_EDGE];
    case U_HOLDTIME: return now[U_HOLD] || (!s->serial_only && now[U_PENHOLD]);
    case U_NATURAL: case U_HSCROLL: case U_SCROLLSTEP: return now[U_SCREENSCROLL] != 0;
    case U_ZOOMSTEP: case U_CTRLHOLD: return now[U_ZOOM] != 0;
    case U_TWOTAPTIME: return now[U_TWOTAP] != 0;
    case U_ASSPEED: return now[U_MIDDLE] != 0;
    case U_CONTROLLER: case U_BAUD: return now[U_PORT] != 0;
    case U_TRIGPOINT: return now[U_TRIGBUTTONS] != 0;
    case U_SOUNDKIND: return now[U_SOUND] || now[U_SOUNDLIFT];
    /* The speaker of 95, 98 and Me has one tone. */
    case U_SOUNDPITCH: case U_SOUNDLENGTH:
        return ui_nt(m) && !now[U_SOUNDKIND] && (now[U_SOUND] || now[U_SOUNDLIFT]);
    /* "Off" is set in SETTINGS.TXT's way and only there taken back. */
    case U_SMBUS: return now[U_SMBUS] != 0;
    }
    if (in(field, U_T3TAP, U_T4DOWN)) return now[U_MULTI] != 0;
    return 1;
}

static const char *const actions[] = {
    "Nothing", "Middle click", "Next program", "Previous program", "Start menu", "Desktop",
    "Back", "Forward", "Close the program", "Task view", "Right click"
};

unsigned ui_choices(const struct ui_model *m, const struct ui_store *s, unsigned field,
                    DWORD *value, const char **name)
{
    static const char *const scroll[] = { "Off", "Natural", "Traditional" };
    static const char *const edge[] = { "Off", "On", "Automatic" };
    static const char *const turn[] = { "Not turned", "90 degrees to the right", "180 degrees",
                                        "270 degrees to the right" };
    static const char *const native[] = { "automatic", "yes", "no" };
    static const char *const ports[] = { "No serial screen", "COM1", "COM2", "COM3", "COM4",
        "COM5", "COM6", "COM7", "COM8", "COM9", "COM10", "COM11", "COM12", "COM13", "COM14",
        "COM15" };
    static const char *const controllers[] = { "Find it by itself", "ELO SmartSet", "MicroTouch",
        "PenMount 9000", "eGalax", "ELO, 6 bytes", "ELO, 4 bytes", "ELO, 3 bytes",
        "PenMount 6000", "PenMount 3000" };
    static const DWORD bauds[] = { 0, 1200, 2400, 4800, 9600, 19200, 38400 };
    static const char *const baud_names[] = { "As the controller needs", "1200", "2400", "4800",
                                              "9600", "19200", "38400" };
    static const char *const target[] = { "The window under the pointer", "The window you work in" };
    static const char *const middle[] = { "Middle click", "Scroll by moving the mouse",
                                          "Scroll only where there is a bar" };
    static const char *const layout[] = { "Triggers together", "Four axes",
                                          "Each trigger on its own axis" };
    static const char *const usage[] = { "Joystick", "Game pad" };
    static const char *const keys[] = { "Off", "Ctrl+Alt+F12", "Ctrl+Shift+F12", "Ctrl+Alt+F10",
                                        "Ctrl+Alt+F9" };
    static const char *const sounds[] = { "Short beep", "Default sound", "Asterisk", "Exclamation",
                                          "Question", "Critical stop" };
    static const char *const levels[] = { "0 - Off", "1 - Normal", "2 - Diagnostic" };
    static const DWORD rates[] = { 10, 20, 40, 60, 80, 100, 200 };
    static const char *const rate_names[] = { "10", "20", "40", "60", "80", "100", "200" };
    static const char *const steps[] = { "1", "2", "4", "8" };
    static const char *const smbus[] = { "off, see SETTINGS.TXT", "known ones", "all" };
    static const char *const wheel[] = { "automatic", "Windows", "the status program" };
    static const char *const yes_no[] = { "no", "yes" };
    const char *const *names = yes_no;
    const DWORD *values = NULL;
    unsigned count = 2, first = 0, i, n = 0;

    switch (field) {
    case PADSET_SCROLL: names = scroll; count = 3; break;
    case PADSET_EDGE: names = edge; count = 3; break;
    case U_ROTATION: names = turn; count = 4; break;
    case U_NATIVE: names = native; count = 3; break;
    case U_PORT: names = ports; count = 16; break;
    case U_CONTROLLER: names = controllers; count = 10; break;
    case U_BAUD: names = baud_names; values = bauds; count = 7; break;
    case U_WTARGET: names = target; break;
    case U_MIDDLE: names = middle; count = ui_nt(m) ? 3 : 2; break;
    case U_LAYOUT: names = layout; count = 3; break;
    case U_TOPUSAGE: names = usage; break;
    case U_QUICKKEY: names = keys; count = 5; break;
    case U_SOUNDKIND: names = sounds; count = 6; break;
    case U_LOGLEVEL: names = levels; count = 3; break;
    case U_MRATE: names = rate_names; values = rates; count = 7; break;
    case U_MRES: names = steps; count = 4; break;
    /* Off is shown while it is set, and is no choice otherwise. */
    case U_SMBUS: names = smbus; count = 3; first = s->now[U_SMBUS] != 0; break;
    case U_WHEELMODE: names = wheel; count = 3; break;
    case U_LOGDRIVER:
        for (; m->log_drivers && m->log_drivers[n] && n < UI_CHOICES; ++n) {
            value[n] = n;
            name[n] = m->log_drivers[n];
        }
        return n;
    }
    if (in(field, U_T3TAP, U_T4DOWN)) {
        names = actions;
        count = 11;
    }
    if (ui_defs[field].standard == UI_UNSET) {
        value[n] = UI_UNSET;
        name[n++] = field == U_TRIGBUTTONS ? "Automatic" : "the stick's own";
    }
    for (i = first; i < count; ++i) {
        /* RDCHID has no "always on" edge scrolling. */
        if (field == PADSET_EDGE && i == 1 && s->place == PADSET_RDCHID) continue;
        value[n] = field == U_ROTATION ? i * 90 : field == U_TOPUSAGE ? i + 4 :
                   values ? values[i] : i;
        name[n++] = names[i];
    }
    return n;
}

int ui_direction(unsigned field)
{
    return in(field, U_ROTATION, U_SWAPXY) || in(field, U_XMIN, U_YMAX);
}

int ui_ticked(const struct ui_store *s, unsigned field)
{
    /* A hold time of 0 is off for the touch drivers. */
    if ((field == U_HOLD || field == U_PENHOLD) && !s->now[U_HOLDTIME]) return 0;
    return s->now[field] != 0 && s->now[field] != UI_UNSET;
}

void ui_tick_set(const struct ui_model *m, struct ui_store *s, unsigned field, int on)
{
    s->now[field] = on != 0;
    if ((field != U_HOLD && field != U_PENHOLD) || !on || s->now[U_HOLDTIME]) return;
    s->now[U_HOLDTIME] = ui_standard(m, s, U_HOLDTIME);
    /* The other one was off with the time: it stays off. */
    s->now[field == U_HOLD ? U_PENHOLD : U_HOLD] = 0;
}

void ui_log_choose(struct ui_model *m, struct ui_store *s, unsigned driver)
{
    if (s->now[U_LOGDRIVER] < UI_LOGS) m->log_now[s->now[U_LOGDRIVER]] = s->now[U_LOGLEVEL];
    s->now[U_LOGDRIVER] = s->loaded[U_LOGDRIVER] = driver;
    if (driver >= UI_LOGS) return;
    s->now[U_LOGLEVEL] = m->log_now[driver];
    s->loaded[U_LOGLEVEL] = m->log_loaded[driver];
}

static DWORD slide_high(unsigned field, const struct ui_model *m)
{
    /* RDCWHL.EXE of 95, 98 and Me takes up to 20 lines; the status program,
     * which is a second reader on 95, up to 50. */
    if (field == U_WLINES && (ui_nt(m) || m->system.minor < 10)) return 50;
    return ui_defs[field].slide_high;
}

int ui_steps(unsigned field, const struct ui_model *m)
{
    const struct ui_def *d = &ui_defs[field];

    if (!d->step) return padmodel_steps(PADSET_SPEED);
    return (int)((slide_high(field, m) - d->slide_low + d->step - 1) / d->step);
}

DWORD ui_at(unsigned field, const struct ui_model *m, int position)
{
    const struct ui_def *d = &ui_defs[field];
    DWORD value;

    if (!d->step) return padmodel_at(PADSET_SPEED, position);
    value = d->slide_low + (DWORD)position * d->step;
    return value > slide_high(field, m) ? slide_high(field, m) : value;
}

int ui_position(unsigned field, const struct ui_model *m, DWORD value)
{
    const struct ui_def *d = &ui_defs[field];
    int position, steps = ui_steps(field, m);

    if (!d->step) return padmodel_position(PADSET_SPEED, value);
    if (value <= d->slide_low) return 0;
    if (value >= slide_high(field, m)) return steps;
    position = (int)((value - d->slide_low + d->step / 2) / d->step);
    return position > steps ? steps : position;
}

DWORD ui_standard(const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    /* The engine of 95, 98 and Me has a tap time of its own. */
    if (field == U_TAPTIME && s->place == PADSET_RDCHID) return 300;
    if (field == U_CTRLHOLD && !ui_nt(m) && s->place == UP_RDCHID) return 1500;
    if (field == U_XBUTTONS && modern(m)) return 0;
    if (field == U_SHOWSTATUS && !m->tray) return 0;
    return ui_defs[field].standard;
}

const char *ui_text_default(const struct ui_model *m, unsigned text)
{
    if (text == UT_BACK) return "Alt+Left";
    if (text == UT_FORWARD) return "Alt+Right";
    /* What RDCWHL.EXE leaves alone when WIN.INI names none. */
    return ui_nt(m) ? "" :
           "Internet Explorer_Server,_WwG,EXCEL7,MozillaWindowClass,OperaWindowClass";
}

DWORD ui_default(const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    if (field == PADSET_SENSITIVITY || field == PADSET_STICKSPEED) {
        struct padset_values values;

        padset_defaults(&values);
        return values.value[field];
    }
    if (field == U_PRESSSELECT) return 0;
    if (in(field, U_INERTIA, U_EXTDEVICE)) return stick_power_on[field - U_INERTIA];
    return ui_standard(m, s, field);
}

/* The kernel drivers of Windows NT and the USB drivers hold a number to its
 * range; the others take their default for one outside it. */
static int held(const struct ui_model *m, const struct ui_store *s, unsigned field)
{
    /* The one pad engine behind them all takes 100 for a speed out of range. */
    if (s->kind == US_PAD && (field == PADSET_SPEED || field == PADSET_SCROLLSPEED)) return 0;
    if (s->kind == US_PAD && s->place == PADSET_USB) return 1;
    if (s->kind == US_TOUCH && s->place == UP_USB) return field != U_NATIVE;
    if (m->system.win9x || field == U_FASTTIMER) return 0;
    if (s->kind == US_TOUCH) return s->place == UP_I2C && field != U_HOLDTIME && field != U_ROTATION;
    return s->kind == US_PAD || s->kind == US_STICK || s->kind == US_MOUSE || s->kind == US_START;
}

DWORD ui_takes(const struct ui_model *m, const struct ui_store *s, unsigned field, DWORD number)
{
    const struct ui_def *d = &ui_defs[field];
    DWORD standard = ui_standard(m, s, field);

    if (number == UI_UNSET && d->standard == UI_UNSET) return number;
    if (d->standard == UI_UNSET && (number < d->low || number > d->high)) return UI_UNSET;
    /* RDCTOUCH has "no time" for off, and turns by quarters. */
    if (s->kind == US_TOUCH && s->place == UP_USB) {
        if (number > 0x7fffffffUL) return standard;
        if (field == U_HOLDTIME && number && number < 200) return 200;
        if (field == U_ROTATION) return ((number >= 90 ? number / 90 : number) & 3) * 90;
    }
    /* To the pad engine any other number is a plain "on". */
    if (s->kind == US_PAD && s->place != PADSET_RDCHID && number > 2 &&
        (field == PADSET_SCROLL || field == PADSET_EDGE)) return 1;
    if (held(m, s, field)) return number < d->low ? d->low : number > d->high ? d->high : number;
    if (field == U_TRIGPOINT || field == U_DEADZONE) return number > d->high ? d->high : number;
    if (number < d->low || number > d->high) return standard;
    if (field == PADSET_EDGE && number == 1 && s->place == PADSET_RDCHID) return standard;
    if (field == U_HOLDTIME && number && number < 200) return standard;
    if (field == U_ROTATION && number % 90) return standard;
    return number;
}

void ui_format(char *out, const struct ui_model *m, const struct ui_store *s, unsigned field,
               DWORD value)
{
    const char *names[UI_CHOICES + 1];
    DWORD values[UI_CHOICES + 1];
    unsigned i, count;

    if (ui_defs[field].kind == UK_CHOICE) {
        count = ui_choices(m, s, field, values, names);
        for (i = 0; i < count && values[i] != value; ++i) {}
        lstrcpyA(out, i == count ? "?" : value == UI_UNSET && field != U_TRIGBUTTONS ? "own" :
                      names[i]);
        return;
    }
    if (value == UI_UNSET) {
        lstrcpyA(out, "own");
        return;
    }
    switch (ui_defs[field].unit) {
    case UU_PERCENT: wsprintfA(out, "%lu%%", value); break;
    case UU_MS: wsprintfA(out, "%lu ms", value); break;
    case UU_HZ: wsprintfA(out, "%lu Hz", value); break;
    case UU_OF255: wsprintfA(out, "%lu of 255", value); break;
    case UU_ZONE: wsprintfA(out, "%lu%%", (value * 100 + 16383) / 32767); break;
    case UU_SCREEN:             /* 1/65536 of the screen, in tenths of a percent */
        value = (value * 125 + 4096) / 8192;
        wsprintfA(out, "%lu.%lu%%", value / 10, value % 10);
        break;
    default: wsprintfA(out, "%lu", value);
    }
}

int ui_parse(const struct ui_store *s, unsigned field, const char *text, DWORD *value)
{
    const struct ui_def *d = &ui_defs[field];
    DWORD number = 0, tenth = 0;
    unsigned digits = 0;

    (void)s;
    while (*text == ' ') ++text;
    for (; *text >= '0' && *text <= '9'; ++text) {
        if (++digits > 8) return 0;
        number = number * 10 + (DWORD)(*text - '0');
    }
    if (!digits) return 0;
    if (d->unit == UU_SCREEN) {
        if (*text == '.' || *text == ',') {
            ++text;
            if (*text < '0' || *text > '9') return 0;
            tenth = (DWORD)(*text++ - '0');
        }
        if (number > 100) return 0;
        number = ((number * 10 + tenth) * 8192 + 62) / 125;
    }
    while (*text == ' ' || *text == '%') ++text;
    if (*text || number < d->low || number > d->high) return 0;
    *value = number;
    return 1;
}

/* A game pad's number can go to another one when one is unplugged. */
int ui_same_store(const struct ui_store *a, const struct ui_store *b)
{
    return a->kind == b->kind && a->device == b->device && (a->device || a->place == b->place);
}

int ui_edited(const struct ui_store *s, unsigned field)
{
    return s->now[field] != s->loaded[field] || s->force[field];
}

int ui_store_changed(const struct ui_model *m, const struct ui_store *s)
{
    unsigned i;

    for (i = 0; i < U_FIELDS; ++i)
        if (i != U_LOGDRIVER && ui_edited(s, i) && ui_shown(m, s, i)) return 1;
    if (s->kind == US_USER)
        for (i = 0; i < UI_TEXTS; ++i)
            if (lstrcmpA(s->text_now[i], s->text_loaded[i])) return 1;
    return 0;
}

int ui_changed(const struct ui_model *m)
{
    unsigned i, k;

    for (i = 0; i < m->stores; ++i) {
        if (ui_store_changed(m, &m->store[i])) return 1;
        if (m->store[i].kind != US_USER) continue;
        for (k = 0; k < UI_LOGS; ++k)
            if (k != m->store[i].now[U_LOGDRIVER] && m->log_now[k] != m->log_loaded[k]) return 1;
    }
    return 0;
}

int ui_pending(const struct ui_model *m)
{
    unsigned i;

    for (i = 0; i < m->stores; ++i)
        if (m->store[i].ask) return 1;
    return ui_changed(m);
}

static void drop_store(struct ui_store *s)
{
    unsigned i;

    for (i = 0; i < U_FIELDS; ++i) {
        s->now[i] = s->loaded[i];
        s->force[i] = 0;
    }
    for (i = 0; i < UI_TEXTS; ++i) lstrcpyA(s->text_now[i], s->text_loaded[i]);
}

void ui_drop(struct ui_model *m)
{
    unsigned i;

    for (i = 0; i < m->stores; ++i) drop_store(&m->store[i]);
    for (i = 0; i < UI_LOGS; ++i) m->log_now[i] = m->log_loaded[i];
}

unsigned ui_fault(const struct ui_model *m, const struct ui_store *s, int (*keys)(const char *))
{
    unsigned i;

    for (i = 0; i < U_FIELDS; ++i) {
        const struct ui_def *d = &ui_defs[i];

        if (s->now[i] == s->loaded[i] || !ui_shown(m, s, i) || i == U_LOGDRIVER) continue;
        if (s->now[i] == UI_UNSET && d->standard == UI_UNSET) continue;
        if (s->now[i] < d->low || s->now[i] > d->high) return i;
    }
    if (s->kind == US_TOUCH) {
        /* Left larger than right turns the axis round; the same is no axis. */
        if (s->now[U_XMIN] == s->now[U_XMAX] && (ui_edited(s, U_XMIN) || ui_edited(s, U_XMAX)))
            return U_XMAX;
        if (s->now[U_YMIN] == s->now[U_YMAX] && (ui_edited(s, U_YMIN) || ui_edited(s, U_YMAX)))
            return U_YMAX;
    }
    if (s->kind == US_USER && keys && ui_nt(m))
        for (i = UT_BACK; i <= UT_FORWARD; ++i)
            if (lstrcmpA(s->text_now[i], s->text_loaded[i]) && keys(s->text_now[i]) < 0)
                return UI_FAULT_TEXT + i;
    return U_FIELDS;
}

static int apply_logs(struct ui_model *m, const struct ui_env *env, struct ui_store *s)
{
    DWORD chosen = s->now[U_LOGDRIVER];
    unsigned k;
    int good = 1;

    ui_log_choose(m, s, chosen);
    for (k = 0; k < UI_LOGS; ++k) {
        if (m->log_now[k] == m->log_loaded[k]) continue;
        ui_log_choose(m, s, k);
        if (env->save(env->context, m, s, U_LOGLEVEL) == ERROR_SUCCESS) {
            m->log_loaded[k] = m->log_now[k];
            s->ask = 1;
        } else good = 0;
    }
    ui_log_choose(m, s, chosen);
    return good;
}

/* What a try to put the old direction back left. */
void ui_note_left(struct ui_store *s, int back)
{
    s->noted = (BYTE)(back < 0 ? -back : 0);
}

int ui_mixed(const struct ui_model *m)
{
    unsigned i;

    for (i = 0; i < m->stores; ++i)
        if (m->store[i].half || m->store[i].noted == 2) return 1;
    return 0;
}

int ui_turn_back(struct ui_model *m, const struct ui_env *env, struct ui_store *s,
                 const DWORD *old)
{
    unsigned f;
    int back = env->trial ? env->trial(env->context, m, s, UI_TRIAL_BACK) : 0;
    int good = back >= 0;

    for (f = 0; f < U_FIELDS; ++f) {
        if (!ui_direction(f)) continue;
        s->force[f] = 0;
        if (s->differed[f]) s->differs[f] = 1;
        if (back > 0) continue;
        s->now[f] = old[f];
        /* What is noted for each device is not to be written over with the
         * value of the one that is shown. */
        if (back < 0 || s->loaded[f] == old[f]) continue;
        if (env->save(env->context, m, s, f) == ERROR_SUCCESS) s->loaded[f] = old[f];
        else good = 0;
    }
    ui_note_left(s, back);
    if (good || s->noted) s->half = 0;
    s->ask = 1;
    /* It refuses while another place has half a direction (uireal.c). */
    if (env->reload(env->context, m, s)) s->ask = 0;
    s->goes_back = s->ask;
    return good;
}

/* An edge goes to every screen of the store with the one across from it: with
 * another screen's own one it could make no axis at all. */
void ui_whole_axes(struct ui_store *s)
{
    static const BYTE pair[][2] = {
        { U_XMIN, U_XMAX }, { U_XMAX, U_XMIN }, { U_YMIN, U_YMAX }, { U_YMAX, U_YMIN }
    };
    unsigned i;

    for (i = 0; i < sizeof(pair) / sizeof(pair[0]); ++i)
        if (s->now[pair[i][0]] != s->loaded[pair[i][0]] && s->differs[pair[i][1]]) s->force[pair[i][1]] = 1;
}

void ui_apply(struct ui_model *m, const struct ui_env *env, struct ui_result *result)
{
    unsigned i, f, k;
    int failed, wrote;
    struct ui_store *s;

    result->failed = 0;
    result->waits = UW_NOW;
    for (i = 0; i < m->stores; ++i) {
        s = &m->store[i];
        failed = wrote = 0;
        if (s->kind == US_TOUCH) ui_whole_axes(s);
        for (f = 0; f < U_FIELDS && !failed; ++f) {
            if (!ui_shown(m, s, f) || f == U_LOGDRIVER || f == U_LOGLEVEL ||
                !ui_edited(s, f)) continue;
            /* Also after a failure: another device's value may be written. */
            wrote = 1;
            if (env->save(env->context, m, s, f) != ERROR_SUCCESS) failed = 1;
            else {
                s->loaded[f] = s->now[f];
                s->differed[f] = s->differs[f];
                s->force[f] = s->differs[f] = 0;
            }
        }
        if (s->kind == US_USER)
            for (k = 0; k < UI_TEXTS && !failed; ++k) {
                if (!lstrcmpA(s->text_now[k], s->text_loaded[k])) continue;
                if (env->save(env->context, m, s, UI_FAULT_TEXT + k) != ERROR_SUCCESS) failed = 1;
                else {
                    lstrcpyA(s->text_loaded[k], s->text_now[k]);
                    wrote = 1;
                }
            }
        if (s->kind == US_USER && !failed) failed = !apply_logs(m, env, s);
        if (failed) result->failed = 1;
        if (wrote) s->ask = 1;
        /* The caller puts the old one back. */
        for (f = 0; f < U_FIELDS; ++f)
            if (ui_direction(f) && ui_shown(m, s, f) && ui_edited(s, f)) s->half = 1;
    }
    ui_ask_drivers(m, env, result);
}

/* Only when all is written: a driver reads all its settings at once, so none is
 * asked to while a screen has a mixture of its old and its new direction. */
void ui_ask_drivers(struct ui_model *m, const struct ui_env *env, struct ui_result *result)
{
    struct ui_store *s;
    unsigned i, f;
    int back;

    for (i = 0; i < m->stores; ++i) {
        s = &m->store[i];
        if (!s->noted) continue;
        back = env->trial(env->context, m, s, UI_TRIAL_BACK);
        ui_note_left(s, back);
        if (back > 0) s->ask = 1;
    }
    for (i = 0; i < m->stores; ++i) {
        s = &m->store[i];
        if (!s->ask) continue;
        if (s->kind != US_USER && ui_mixed(m)) {
            result->failed = 1;
            continue;
        }
        if (env->reload(env->context, m, s)) s->ask = s->goes_back = 0;
        /* One of its drivers has it at the next start at the latest. */
        else if (result->waits < UW_RESTART) result->waits = UW_RESTART;
        for (f = 0; f < U_FIELDS; ++f)
            if (s->waits[f] > result->waits) result->waits = s->waits[f];
    }
}
