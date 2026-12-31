/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "uipages.h"

#define LX 168
#define LW 200
#define RX 382
#define RE 584
#define FULL (RE - LX)

static const struct {
    BYTE kind;
    const char *name;
} topics[P_COUNT] = {
    { UD_PAD, "Live view" }, { UD_PAD, "Tapping" }, { UD_PAD, "Scrolling" },
    { UD_PAD, "Pointer speed" }, { UD_PAD, "Buttons and gestures" },
    { UD_STICK, "Live view" }, { UD_STICK, "Movement and buttons" }, { UD_STICK, "Fine settings" },
    { UD_SCREEN, "Live view" }, { UD_SCREEN, "Tapping" }, { UD_SCREEN, "Scrolling and zoom" },
    { UD_SCREEN, "3 and 4 fingers" }, { UD_SCREEN, "Calibrate" }, { UD_SCREEN, "Direction" },
    { UD_SCREEN, "Sound" }, { UD_SCREEN, "Port" }, { UD_SCREEN, "Fine settings" },
    { UD_PEN, "Live view" }, { UD_PEN, "Press and hold" },
    { UD_MOUSE, "Live view" }, { UD_MOUSE, "Pointer and buttons" }, { UD_MOUSE, "Wheel" },
    { UD_MOUSE, "Middle button" }, { UD_MOUSE, "Side buttons" },
    { UD_GAME, "Live view" }, { UD_GAME, "Sticks and triggers" },
    { UD_KEYS, "Live view" },
    { UD_GENERAL, "Devices" }, { UD_GENERAL, "Status icon" }, { UD_GENERAL, "Reports and log" },
    { UD_GENERAL, "Start-up" }, { UD_GENERAL, "About" }
};

const char *ui_topic_name(unsigned page)
{
    return topics[page].name;
}

unsigned ui_page_kind(unsigned page)
{
    return topics[page].kind;
}

unsigned ui_first_topic(unsigned kind)
{
    static const BYTE first[UD_KINDS] = { P_PAD_TAP, P_STICK_MAIN, P_SCREEN_TAP, P_PEN_LIVE,
                                          P_MOUSE_LIVE, P_GAME_LIVE, P_KEYS_LIVE, P_DEVICES };

    return first[kind];
}

int ui_page_live(unsigned page)
{
    return page < P_DEVICES && page != P_COUNT;
}

static struct ui_store *store_for(const struct ui_model *m, const struct ui_device *d,
                                  unsigned page)
{
    struct ui_model *own = (struct ui_model *)m;

    switch (page) {
    case P_SCREEN_SOUND: case P_MOUSE_WHEEL: case P_MOUSE_MIDDLE: case P_MOUSE_SIDE:
    case P_ICON: case P_LOG:
        return ui_store_of(own, US_USER);
    case P_SCREEN_PORT: return ui_store_of(own, US_SERIAL);
    case P_START: return ui_store_of(own, US_START);
    }
    return d->store == UI_NO_STORE ? NULL : &own->store[d->store];
}

struct ui_store *ui_page_store(const struct ui_view *v)
{
    return store_for(v->model, &v->model->device[v->device], v->page);
}

static int topic_there(const struct ui_model *m, const struct ui_device *d, unsigned page)
{
    const struct ui_store *s = store_for(m, d, page);
    unsigned i;

    if (m->foreign && (page == P_SCREEN_SOUND || page == P_ICON ||
                       (page >= P_MOUSE_WHEEL && page <= P_MOUSE_SIDE))) return 0;
    switch (page) {
    case P_STICK_FINE:
        return s && d->ibm && ui_shown(m, s, U_INERTIA);
    case P_STICK_MAIN: case P_PAD_TAP: case P_PAD_SCROLL: case P_PAD_SPEED: case P_PAD_GESTURES:
    case P_SCREEN_TAP: case P_SCREEN_DIRECTION: case P_SCREEN_SOUND: case P_SCREEN_FINE:
    case P_PEN_HOLD: case P_GAME_SETTINGS: case P_ICON:
        return s != NULL;
    case P_SCREEN_SCROLL: case P_SCREEN_FINGERS:
        return s && !d->serial;
    case P_SCREEN_PORT:
        return s && d->serial;
    case P_MOUSE_LIVE:
        return !d->helper_only;
    case P_MOUSE_POINTER:
        return s && !d->helper_only && ui_shown(m, s, U_MINVERT);
    case P_MOUSE_WHEEL: case P_MOUSE_MIDDLE: case P_MOUSE_SIDE:
        return s != NULL;
    case P_START:
        if (!s) return 0;
        for (i = U_MRATE; i <= U_WHEELMODE; ++i)
            if (ui_shown(m, s, i)) return 1;
        return 0;
    }
    return 1;
}

unsigned ui_topics(const struct ui_model *m, unsigned device, BYTE topic[P_COUNT])
{
    const struct ui_device *d = &m->device[device];
    unsigned page, n = 0;

    for (page = 0; page < P_COUNT; ++page)
        if (topics[page].kind == d->kind && topic_there(m, d, page)) topic[n++] = (BYTE)page;
    return n;
}

/* ---- building ---- */
static struct ui_page *out;
static const struct ui_paint *paint;
static const struct ui_view *view;
static struct ui_store *store;

static struct ui_item *item(unsigned kind, int x, int y, int w, int h, unsigned id, DWORD value,
                            const char *text)
{
    static struct ui_item lost;
    struct ui_item *i;

    if (out->items >= UI_ITEMS) {
        out->full = 1;
        return &lost;
    }
    i = &out->item[out->items++];
    i->kind = (BYTE)kind;
    i->ink = UI_INK_TEXT;
    i->flags = i->pad = 0;
    i->x = (short)x;
    i->y = (short)y;
    i->w = (short)w;
    i->h = (short)h;
    i->id = (WORD)id;
    i->value = value;
    i->text = text;
    return i;
}

static const char *copy(const char *text)
{
    char *at = out->pool + out->used;
    unsigned n = (unsigned)lstrlenA(text) + 1;

    if (out->used + n > UI_POOL) {
        out->full = 1;
        return "";
    }
    lstrcpyA(at, text);
    out->used += n;
    return at;
}

static struct ui_item *text(int x, int y, int w, const char *s)
{
    return item(UI_TEXT, x, y, w, UI_LINE, 0, 0, s);
}

static void head(int x, int y, int w, const char *s)
{
    text(x, y, w, s)->flags |= UI_F_BOLD;
}

static void right(int x, int y, const char *s)
{
    item(UI_RIGHT, x, y, 0, UI_LINE, 0, 0, s);
}

static int para(int x, int y, int w, const char *s)
{
    int h = ui_para(paint, x, y, w, s, UI_INK_TEXT, 0);

    item(UI_PARA, x, y, w, h, 0, 0, s);
    return y + h;
}

static int warn(int x, int y, int w, const char *s)
{
    int end = para(x, y, w, s);

    out->item[out->items - 1].ink = UI_INK_WARN;
    return end;
}

static void group(int x0, int y0, int x1, int y1, const char *s)
{
    item(UI_GROUP, x0, y0, x1 - x0, y1 - y0, 0, 0, s);
}

static unsigned off_flag(unsigned field)
{
    return ui_enabled(view->model, store, field) ? 0 : UI_F_OFF;
}

static int have(unsigned field)
{
    return store && ui_shown(view->model, store, field);
}

static void tick(int x, int y, unsigned field, const char *s)
{
    struct ui_item *i;

    if (!have(field)) return;
    i = item(UI_TICK, x, y, ui_text_width(paint, s, 0) + 20, 14, field, 0, s);
    i->flags |= off_flag(field);
}

static void radio(int x, int y, unsigned field, DWORD value, const char *s)
{
    struct ui_item *i = item(UI_RADIO, x, y, ui_text_width(paint, s, 0) + 20, 14, field, value, s);

    i->flags |= off_flag(field);
}

static int slider(int x, int y, int w, unsigned field, const char *s, const char *low_high)
{
    char value[32];
    unsigned off;

    if (!have(field)) return y;
    off = off_flag(field);
    ui_format(value, view->model, store, field, store->now[field]);
    text(x, y, w - 40, s)->ink = (BYTE)(off ? UI_INK_GREY : UI_INK_TEXT);
    right(x + w, y, copy(value));
    out->item[out->items - 1].ink = (BYTE)(off ? UI_INK_GREY : UI_INK_TEXT);
    item(UI_SLIDER, x, y + 15, w, 42, field, 0, low_high)->flags |= (BYTE)off;
    return y + 62;
}

static int combo(int x, int y, int w, unsigned field, const char *s)
{
    if (!have(field)) return y;
    if (s) {
        text(x, y, w, s)->ink = (BYTE)(off_flag(field) ? UI_INK_GREY : UI_INK_TEXT);
        y += 15;
    }
    item(UI_COMBO, x, y, w, 21, field, 0, NULL)->flags |= (BYTE)off_flag(field);
    return y + 29;
}

static struct ui_item *button(int x, int y, int w, unsigned id, const char *s, int off)
{
    struct ui_item *i = item(UI_BUTTON, x, y, w, 23, id, 0, s);

    if (off) i->flags |= UI_F_OFF;
    return i;
}

static void explain(unsigned art, const char *title, const char *s)
{
    group(RX, 30, RE, 142, title);
    item(UI_ART, RX + 8, 47, 68, 68, 0, art, NULL);
    para(RX + 82, 46, RE - RX - 88, s);
}

static void live(unsigned part, const char *title)
{
    group(RX, 148, RE, out->end, title);
    item(UI_LIVE, RX + 6, 163, RE - RX - 12, 118, 0, part, NULL);
}

static void try_it(int y, unsigned kind, const char *s)
{
    item(UI_TRY, RX + 8, y, RE - RX - 16, out->end - 7 - y, 0, kind, s);
}

/* ---- the explanations ---- */
struct help {
    WORD id;
    BYTE art;
    const char *title, *text;
};
static const struct help helps[] = {
    { PADSET_TAP, ART_TAP, "Tap to click",
      "Touch the pad and lift your finger at once: that is a left click. You need not press the button." },
    { PADSET_TAPDRAG, ART_TAPDRAG, "Tap and drag",
      "Tap, touch again at once and move: you drag. Lift your finger to let go." },
    { PADSET_DRAGLOCK, ART_DRAGLOCK, "Drag lock",
      "You can lift your finger while you drag and go on. Tap once to let go." },
    { PADSET_TWORIGHT, ART_TWO, "Two fingers",
      "Tap with two fingers, or press the pad with two fingers on it: that is a right click." },
    { U_TAPTIME, ART_TIME, "Longest tap",
      "How long your finger may stay for a tap. A longer touch only moves the pointer." },
    { PADSET_SCROLLSPEED, ART_SCROLL, "Scroll speed",
      "How far the page moves for the same way of your fingers. 100% is the normal speed." },
    { PADSET_EDGE, ART_EDGE, "Edge of the pad",
      "Move one finger along the right edge to scroll. For pads that feel only one finger." },
    { PADSET_SPEED, ART_SPEED, "Pointer speed",
      "How far the pointer goes when your finger moves. 100% is the normal speed." },
    { PADSET_ACCEL, ART_ACCEL, "Pointer acceleration",
      "A quick stroke moves the pointer farther than a slow one of the same length." },
    { PADSET_CORNERRIGHT, ART_CORNER, "Bottom right corner",
      "Press the pad down in this corner for a right click. Only pads that are one big button have it." },
    { PADSET_SWIPE, ART_SWIPE, "Three-finger swipe",
      "Move three fingers to the left or right to go back or forward, for example in Explorer." },
    { PADSET_PINCH, ART_PINCH, "Pinch to zoom",
      "Move two fingers apart to make things larger, together to make them smaller." },
    { U_GESTURES, ART_GESTURE, "Gesture mode",
      "The pad tells where each finger is. Without it the pad works as a plain mouse." },
    { PADSET_SENSITIVITY, ART_STICK, "Sensitivity",
      "How hard you must push. High: a light push moves the pointer." },
    { PADSET_STICKSPEED, ART_SPEED, "Speed",
      "How fast the pointer goes at a full push. Only IBM sticks have it." },
    { PADSET_MIDDLE, ART_STICKMID, "Middle button scrolls",
      "Hold the middle button and push the stick to scroll. A short press is still a middle click." },
    { U_PRESSSELECT, ART_STICKPRESS, "Press to click",
      "Press the stick down for a left click." },
    { U_RESETCHECK, ART_STICKOWN, "Wake the stick",
      "If the stick falls silent, the driver asks whether it is still on and starts it again." },
    { ID_RESET_SENSITIVITY, ART_STICKOWN, "The stick's own value",
      "Reset gives the stick back the value it was made with." },
    { ID_RESET_SPEED, ART_STICKOWN, "The stick's own value",
      "Reset gives the stick back the value it was made with." },
    { U_HOLD, ART_HOLD, "Hold a finger",
      "Put a finger on the screen and keep it still. When the time is over, you get a right click." },
    { U_HOLDTIME, ART_HOLD, "Hold time",
      "How long you keep the finger still until the right click comes." },
    { U_TWOTAP, ART_STWO, "Two-finger tap",
      "Tap the screen with two fingers for a right click." },
    { U_SNAP, ART_SNAP, "Easier double taps",
      "The second tap counts at the place of the first one, even when your finger lands beside it." },
    { U_DOUBLETIME, ART_TIME, "Double-tap time",
      "How much time there may be between two taps." },
    { U_SCREENSCROLL, ART_SSCROLL, "Two fingers scroll",
      "Move two fingers over the screen to scroll, as with a mouse wheel." },
    { U_NATURAL, ART_SSCROLL, "Text follows",
      "The text goes where your fingers go. Without it the page moves like with a wheel." },
    { U_HSCROLL, ART_SSCROLL, "Scroll sideways",
      "Two fingers to the left or right scroll wide pages." },
    { U_SCROLLSTEP, ART_SSCROLL, "Finger travel",
      "How far your fingers move for one step of the wheel, in parts of the screen." },
    { U_ZOOM, ART_SZOOM, "Pinch to zoom",
      "Move two fingers apart to make things larger, together to make them smaller." },
    { U_ZOOMSTEP, ART_SZOOM, "Pinch for a step",
      "How much farther apart your fingers must be for one zoom step." },
    { U_MULTI, ART_THREE, "3 and 4 fingers",
      "Tap or move with three or four fingers for the actions in the list." },
    { ID_CALIBRATE, ART_CALIB, "Start calibration",
      "Fills the whole screen. Hold each target until the next one comes. Do it when touches land beside your finger." },
    { ID_UNCALIBRATE, ART_CALIB, "Remove calibration",
      "Goes back to the screen's own alignment. A serial screen moves no pointer without calibration." },
    { U_ROTATION, ART_ROTATE, "Turn",
      "For a touch panel that was built in turned, or a screen you use upright." },
    { U_INVERTX, ART_ROTATE, "Left and right",
      "Tick this when the pointer goes left while your finger goes right." },
    { U_INVERTY, ART_ROTATE, "Up and down",
      "Tick this when the pointer goes up while your finger goes down." },
    { U_SWAPXY, ART_ROTATE, "Across and down",
      "Tick this when the pointer goes down while your finger goes across." },
    { U_SOUND, ART_SOUND, "Sound when you touch",
      "You hear that the screen felt your finger or pen. Good for gloves and noisy places. Off at first." },
    { U_SOUNDLIFT, ART_SOUND, "Sound when you let go",
      "You hear when your finger or pen leaves the screen." },
    { U_SOUNDKIND, ART_SOUND, "Kind of sound",
      "A short beep, or one of the sounds of Windows. Those are set in Control Panel." },
    { U_SOUNDPITCH, ART_SOUND, "Pitch", "How high the beep is." },
    { U_SOUNDLENGTH, ART_SOUND, "Length", "How long the beep is." },
    { ID_PLAY, ART_SOUND, "Play it", "Hear the sound as it is set on this page." },
    { U_PORT, ART_PORT, "Port",
      "The serial port your touch screen is on. Do not take one with a serial mouse or a modem." },
    { U_CONTROLLER, ART_PORT, "Controller",
      "The maker of the touch controller. By itself the driver finds ELO SmartSet, MicroTouch and eGalax." },
    { U_BAUD, ART_PORT, "Speed", "Change this only if the maker of the screen says so." },
    { U_PENHOLD, ART_PEN, "Hold the pen still",
      "Keep the tip on one place. When the time is over, you get a right click." },
    { U_MSPEED, ART_MSPEED, "Pointer speed",
      "How far the pointer goes when you move the mouse. 100% is the normal speed." },
    { U_MACCEL, ART_ACCEL, "Pointer acceleration",
      "A quick movement takes the pointer farther than a slow one of the same length." },
    { U_MSWAP, ART_MSWAP, "Swap the buttons",
      "The right button does what the left one did. For the left hand." },
    { U_MINVERT, ART_MWHEEL, "Reverse the wheel", "The page moves the other way." },
    { U_WINVERT, ART_MWHEEL, "Reverse the wheel", "The page moves the other way." },
    { U_WLINES, ART_MWHEEL, "Lines for one step",
      "How many lines the page moves when the wheel clicks once." },
    { U_WTARGET, ART_MWHEEL, "What scrolls",
      "The window under the pointer scrolls even when you work in another one." },
    { U_MIDDLE, ART_MMID, "Middle button",
      "Press the middle button and move away from the mark. The page scrolls. Click to stop." },
    { U_ASSPEED, ART_MMID, "Speed", "How fast the page scrolls when you move away from the mark." },
    { ID_LIST_PROGRAMS, ART_MMID, "Not in these",
      "Here the middle button stays a middle click." },
    { ID_ADD, ART_MMID, "Add to list", "Puts the name you typed into the list." },
    { ID_REMOVE, ART_MMID, "Remove", "Takes the chosen name out of the list." },
    { ID_NAME, ART_MMID, "Name", "Type a name here, then choose Add to list." },
    { U_XBUTTONS, ART_MSIDE, "Side buttons",
      "Buttons 4 and 5 press these keys for you. In Explorer: back and forward." },
    { UI_FAULT_TEXT + UT_BACK, ART_MSIDE, "Button 4",
      "Up to four keys with a plus sign between them, for example Ctrl+Shift+Tab." },
    { UI_FAULT_TEXT + UT_FORWARD, ART_MSIDE, "Button 5",
      "Up to four keys with a plus sign between them, for example Ctrl+Shift+Tab." },
    { U_LAYOUT, ART_GAMEPAD, "Axes",
      "Together: the way most old games want it. Other choices: four axes; each trigger on its own axis." },
    { U_TRIGBUTTONS, ART_GAMEPAD, "Triggers as buttons",
      "The triggers are buttons too. Automatic: only with four axes." },
    { U_TOPUSAGE, ART_GAMEPAD, "Game pad or joystick",
      "Some old games only look for a joystick." },
    { U_TRIGPOINT, ART_GAMEPAD, "Trigger point",
      "How far you must pull a trigger until it counts as a pressed button." },
    { U_DEADZONE, ART_GAMEPAD, "Dead zone",
      "Small movements round the middle do nothing. For sticks that do not rest in the middle." },
    { U_GUIDE, ART_GAMEPAD, "Guide button", "Without it the Guide button does nothing." },
    { U_SHOWSTATUS, ART_TRAY, "Icon beside the clock",
      "It is filled while you use the device and empty at rest. Its menu opens this window." },
    { U_QUICKKEY, ART_LOG, "Key for a quick save",
      "Press it in any program. A report and a snapshot go into a new folder." },
    { U_INERTIA, ART_FINE, "Push back", "Stops the pointer sooner when you let go of the stick." },
    { U_REACH, ART_FINE, "Reach of a press", "How far the pointer may slip while you press the stick." },
    { U_DRAGHYST, ART_FINE, "Hold on", "How easily a drag is lost when your push gets lighter." },
    { U_MINDRAG, ART_FINE, "Least force, drag", "How hard you must press to drag." },
    { U_THRESH, ART_FINE, "Least force, press",
      "How hard you must press the stick before it counts as a press." },
    { U_UPTHRESH, ART_FINE, "Force of a click", "How quickly the press must end for a click." },
    { U_ZTIME, ART_FINE, "Sharpness", "How sudden a press must be." },
    { U_JENKS, ART_FINE, "Double-press", "The shape of two presses that count as a double-click." },
    { U_DRIFTTIME, ART_FINE, "Drift",
      "How long the stick waits, untouched, before it finds its middle again." },
    { U_MIDDLEBUTTON, ART_FINE, "Middle button", "The stick's middle button works." },
    { U_TWOHAND, ART_FINE, "Two-handed mode",
      "Needs a button held for each movement. Normally no." },
    { U_SKIPBACK, ART_FINE, "Still after a drag",
      "The pointer stands still for a moment when a drag ends." },
    { U_EXTDEVICE, ART_FINE, "Outer device", "A mouse on the PC's mouse port works beside the stick." },
    { U_TAPSLOP, ART_FINE, "Finger may slip",
      "If your finger moves farther than this, it is no tap and no hold any more." },
    { U_DOUBLESLOP, ART_FINE, "Two taps apart",
      "How far the second tap may be from the first one for a double-click." },
    { U_TWOTAPTIME, ART_FINE, "Two-finger tap", "How long two fingers may stay for a tap." },
    { U_CTRLHOLD, ART_FINE, "Ctrl after zoom",
      "Some programs zoom only while Ctrl stays down a little longer." },
    { U_XMIN, ART_FINE, "Left edge",
      "What the panel tells at the left edge. If the left number is larger, the axis is turned round." },
    { U_XMAX, ART_FINE, "Right edge", "What the panel tells at the right edge." },
    { U_YMIN, ART_FINE, "Top edge",
      "What the panel tells at the top edge. If the top number is larger, the axis is turned round." },
    { U_YMAX, ART_FINE, "Bottom edge", "What the panel tells at the bottom edge." },
    { U_NATIVE, ART_FINE, "Windows 7 touch",
      "Yes: Windows' own gestures. No: those of this window. Unplug the screen and plug it in again after a change." },
    { U_MRATE, ART_FINE, "Reports a second",
      "How often a PS/2 mouse or pad tells its place. More is smoother and needs more of the PC's time. Try 60 or 40 if an old PC gets slow." },
    { U_MRES, ART_FINE, "Steps for 1 mm", "More steps: a finer, faster pointer." },
    { U_PS2POLL, ART_FINE, "Without interrupt",
      "For a PC where the mouse port sends no interrupt and a pad or mouse stands still. The PC gets a little slower." },
    { U_BYD, ART_FINE, "BYD pad", "Say yes only for a touch pad of the maker BYD. It cannot be told apart." },
    { U_PS2PAD, ART_FINE, "Gestures of the pad",
      "No: a PS/2 touch pad works as a plain mouse. Then it has no pages here." },
    { U_SMBUS, ART_FINE, "Pads on SMBus",
      "Known ones: pads that are known to work better there. All: try every pad that offers it." },
    { U_BOOTWAIT, ART_FINE, "Wait at start",
      "How long the driver looks for devices when Windows starts. More for a slow pad." },
    { U_FASTTIMER, ART_FINE, "Fast timer", "Smoother pads and mice; the PC works a little more." },
    { U_CLOCK, ART_FINE, "Check the clock",
      "Puts Windows' clock right if the driver kept it waiting." },
    { U_REPORTWHEEL, ART_FINE, "Tell about the wheel", "Windows learns that the mouse has a wheel." },
    { U_WHEELMODE, ART_FINE, "Who gets the wheel",
      "Automatic is right for most programs. Try another one if the wheel does nothing." },
    { ID_QUICK, ART_LOG, NULL, NULL }
};

static const struct help *help_for(unsigned id)
{
    unsigned i;

    for (i = 0; i < sizeof(helps) / sizeof(helps[0]); ++i)
        if (helps[i].id == id && helps[i].title) return &helps[i];
    return NULL;
}

/* The explanation of the control with the focus, or of the page's first. */
static void explain_for(unsigned first)
{
    const struct help *h = help_for(view->focus);

    if (view->focus == PADSET_SCROLL || (!h && first == PADSET_SCROLL)) {
        DWORD now = store->now[PADSET_SCROLL];

        if (!now) explain(ART_SCROLL, "Off", "Two fingers do not scroll.");
        else if (now == 1)
            explain(ART_SCROLL, "Natural",
                    "The text goes where your fingers go, as on a phone: fingers down, text down.");
        else
            explain(ART_SCROLL, "Traditional",
                    "Move two fingers down the pad: the page goes down, as with a mouse wheel.");
        return;
    }
    if (view->focus >= U_T3TAP && view->focus <= U_T4DOWN) h = help_for(U_MULTI);
    if (!h) h = help_for(first);
    if (h) explain(h->art, h->title, h->text);
}

/* ---- lists ---- */
unsigned ui_names(const char *list, unsigned index, char *name, unsigned size)
{
    unsigned n = 0, count = 0;

    for (;;) {
        while (*list == ' ' || *list == ';' || *list == ',') ++list;
        if (!*list) return 0;
        for (n = 0; *list && *list != ';' && *list != ','; ++list)
            if (n + 1 < size) name[n++] = *list;
        while (n && name[n - 1] == ' ') --n;
        name[n] = 0;
        if (count++ == index) return n;
    }
}

void ui_name_cut(char *list, unsigned index)
{
    char *start = list, *from, *to;

    for (;;) {
        while (*list == ' ' || *list == ';' || *list == ',') ++list;
        if (!*list) return;
        for (to = list; *to && *to != ';' && *to != ','; ++to) {}
        if (!index--) break;
        list = to;
    }
    from = list;
    while (*to == ' ' || *to == ';' || *to == ',') ++to;
    /* The last one takes the separator before it along. */
    if (!*to)
        while (from > start && (from[-1] == ' ' || from[-1] == ';' || from[-1] == ',')) --from;
    while ((*from++ = *to++) != 0) {}
}

unsigned ui_list_field(const struct ui_view *v, unsigned list, unsigned row)
{
    unsigned first, last, i;
    const struct ui_store *s = ui_page_store(v);

    if (list == ID_LIST_ACTIONS) return U_T3TAP + row;
    if (list == ID_LIST_START) {
        first = U_MRATE;
        last = U_WHEELMODE;
    } else if (v->page == P_STICK_FINE) {
        first = U_INERTIA;
        last = U_EXTDEVICE;
    } else {
        first = U_TAPSLOP;
        last = U_NATIVE;
    }
    if (!s) return U_FIELDS;
    for (i = first; i <= last; ++i)
        if (ui_shown(v->model, s, i) && !row--) return i;
    return U_FIELDS;
}

unsigned ui_list_rows(const struct ui_view *v, unsigned list)
{
    char name[64];
    unsigned n = 0;

    switch (list) {
    case ID_LIST_ACTIONS: return 10;
    case ID_LIST_DEVICES: return v->model->lines;
    case ID_LIST_FILES: return v->files;
    case ID_LIST_PROGRAMS:
        while (ui_names(ui_page_store(v)->text_now[UT_NOAUTO], n, name, sizeof(name))) ++n;
        return n;
    }
    while (ui_list_field(v, list, n) != U_FIELDS) ++n;
    return n;
}

void ui_list_cell(const struct ui_view *v, unsigned list, unsigned row, unsigned column, char *cell)
{
    const struct ui_line *l;
    unsigned field;

    cell[0] = 0;
    switch (list) {
    case ID_LIST_DEVICES:
        l = &v->model->line[row];
        lstrcpyA(cell, !column ? l->name : column == 1 ? l->driver : l->state);
        return;
    case ID_LIST_FILES:
        lstrcpyA(cell, v->file[row][column]);
        return;
    case ID_LIST_PROGRAMS:
        ui_names(ui_page_store(v)->text_now[UT_NOAUTO], row, cell, 64);
        return;
    }
    field = ui_list_field(v, list, row);
    if (field == U_FIELDS) return;
    if (!column) lstrcpyA(cell, ui_defs[field].label);
    else ui_format(cell, v->model, ui_page_store(v), field, ui_page_store(v)->now[field]);
}

static const struct {
    WORD id;
    const char *head[3];
    short column[3];
} lists[] = {
    { ID_LIST_FINE, { "Setting", "Value", NULL }, { 0, 146, 0 } },
    { ID_LIST_ACTIONS, { "Gesture", "Action", NULL }, { 0, 96, 0 } },
    { ID_LIST_PROGRAMS, { NULL, NULL, NULL }, { 0, 0, 0 } },
    { ID_LIST_DEVICES, { "Device", "Driver from", "State" }, { 0, 166, 262 } },
    { ID_LIST_START, { "Setting", "Value", NULL }, { 0, 166, 0 } },
    { ID_LIST_FILES, { "File", "Version", "For" }, { 0, 110, 176 } }
};

int ui_list_heads(unsigned list)
{
    return lists[list - ID_LIST_FINE].head[0] ? 17 : 0;
}

int ui_list_seen(const struct ui_item *i)
{
    return (i->h - ui_list_heads(i->id) - 5) / UI_ROW;
}

static void list(int x, int y, int w, int h, unsigned id)
{
    item(UI_LIST, x, y, w, h, id, 0, NULL);
}

/* The value of the chosen line, below or beside its list. */
static void list_value(int x, int y, int w, unsigned id)
{
    unsigned field = ui_list_field(view, id, view->row[id - ID_LIST_FINE]);
    char range[64], low[24], high[24];
    const struct ui_def *d;

    if (field == U_FIELDS) return;
    d = &ui_defs[field];
    text(x, y, w, d->label);
    if (d->kind == UK_CHOICE) {
        combo(x, y + 15, w, field, NULL);
        return;
    }
    ui_format(low, view->model, store, field, d->low);
    ui_format(high, view->model, store, field, d->high);
    wsprintfA(range, "%s to %s", low, high);
    item(UI_EDIT, x, y + 16, 54, 21, field, 0, NULL)->flags |= (BYTE)off_flag(field);
    text(x + 60, y + 20, w - 60, copy(range));
}

/* ---- pages ---- */
static void facts(int y, const char *title)
{
    const struct ui_device *d = &view->model->device[view->device];
    int i;

    group(LX, y, RE, y + 70, title);
    for (i = 0; i < 3; ++i)
        if (d->fact[i][0]) text(LX + 10, y + 17 + 16 * i, FULL - 20, d->fact[i]);
}

static void screen_pages(void);
static void other_pages(void);

static void pad_pages(void)
{
    int y = 34, bottom;

    switch (view->page) {
    case P_PAD_LIVE:
        item(UI_LIVE, LX, 32, FULL, 212, 0, LV_PAD_BIG, NULL);
        facts(246, "This touch pad");
        return;
    case P_PAD_TAP:
        tick(LX, y, PADSET_TAP, "Tap to &click");
        tick(LX, y + 22, PADSET_TAPDRAG, "Tap and d&rag");
        tick(LX + 18, y + 44, PADSET_DRAGLOCK, "Drag &lock");
        tick(LX, y + 66, PADSET_TWORIGHT, "T&wo fingers: right-click");
        y = slider(LX, y + 98, LW, U_TAPTIME, "Lon&gest tap", "Short\0Long");
        para(LX, y + 4, LW - 2, "If the pointer clicks when you only want to move it, make the longest tap shorter.");
        explain_for(PADSET_TAP);
        bottom = TRY_AREA;
        break;
    case P_PAD_SCROLL:
        head(LX, y, LW, "Two fingers");
        radio(LX, y + 18, PADSET_SCROLL, 0, "&Off");
        radio(LX, y + 36, PADSET_SCROLL, 1, "&Natural: text follows the fingers");
        radio(LX, y + 54, PADSET_SCROLL, 2, "&Traditional: like a wheel");
        head(LX, y + 82, LW, "&Edge of the pad");
        combo(LX, y + 98, LW, PADSET_EDGE, NULL);
        para(LX, y + 124, LW, "Automatic: only on pads that cannot feel two fingers.");
        slider(LX, y + 162, LW, PADSET_SCROLLSPEED, "Scroll s&peed", "Slow\0Fast");
        explain_for(PADSET_SCROLL);
        bottom = TRY_SCROLL;
        break;
    case P_PAD_SPEED:
        y = slider(LX, y, LW, PADSET_SPEED, "&Pointer speed", "Slow\0Fast");
        tick(LX, y + 8, PADSET_ACCEL, "Pointer acceleratio&n");
        para(LX, y + 34, LW, "Windows has its own pointer speed too, in Control Panel under Mouse. Both work together.");
        explain_for(PADSET_SPEED);
        bottom = TRY_TARGETS;
        break;
    default:
        tick(LX, y, PADSET_CORNERRIGHT, "&Bottom right corner: right-click");
        tick(LX, y + 26, PADSET_SWIPE, "&Three-finger swipe: back, forward");
        tick(LX, y + 52, PADSET_PINCH, "Pinch to &zoom");
        if (have(U_GESTURES)) {
            tick(LX, y + 78, U_GESTURES, "Use the pad's &gesture mode");
            para(LX + 18, y + 94, LW - 18, "Without it the pad works as a plain mouse.");
        }
        explain_for(PADSET_CORNERRIGHT);
        bottom = TRY_AREA;
        break;
    }
    live(LV_PAD, "Live: touch pad");
    try_it(287, bottom, bottom == TRY_AREA ? "Tap or drag here" : NULL);
}

static void reset_slider(int y, unsigned field, const char *s, unsigned id, const char *reset,
                         const char *ends)
{
    if (!have(field)) return;
    slider(LX, y, LW - 54, field, s, ends);
    button(LX + LW - 48, y + 14, 48, id, reset, !ui_enabled(view->model, store, field));
}

static void stick_pages(void)
{
    if (view->page == P_STICK_LIVE) {
        item(UI_LIVE, LX, 32, FULL, 188, 0, LV_STICK_BIG, NULL);
        facts(222, "This pointing stick");
        return;
    }
    if (view->page == P_STICK_MAIN) {
        reset_slider(34, PADSET_SENSITIVITY, "&Sensitivity", ID_RESET_SENSITIVITY, "&Reset",
                     "Low\0High");
        reset_slider(100, PADSET_STICKSPEED, "Sp&eed (IBM only)", ID_RESET_SPEED, "Rese&t",
                     "Slow\0Fast");
        tick(LX, 172, PADSET_MIDDLE, "&Middle button scrolls");
        tick(LX, 194, U_PRESSSELECT, "&Press the stick to click");
        tick(LX, have(U_PRESSSELECT) ? 216 : 194, U_RESETCHECK, "Wa&ke the stick if it falls silent");
        para(LX, 246, LW, "Own: the stick keeps the value it was made with. Reset goes back to that.");
        explain_for(PADSET_SENSITIVITY);
    } else {
        unsigned field = ui_list_field(view, ID_LIST_FINE, view->row[0]);

        list(LX, 32, LW, 202, ID_LIST_FINE);
        list_value(LX, 244, LW, ID_LIST_FINE);
        if (field != U_FIELDS && ui_defs[field].kind == UK_NUMBER)
            button(LX + LW - 74, 259, 74, ID_OWN, "Stick's o&wn", !store->writable);
        warn(LX, 292, LW, "Most people never need this page.");
        if (view->focus == ID_LIST_FINE || view->focus == ID_OWN || !help_for(view->focus))
            explain_for(field);
        else explain_for(view->focus);
    }
    live(LV_STICK, "Live: pointing stick");
    try_it(287, TRY_AREA, "Try the pointer here");
}

void ui_build(struct ui_page *page, const struct ui_paint *p, const struct ui_view *v)
{
    const struct ui_model *m = v->model;
    const struct ui_device *d = &m->device[v->device];
    static char title[80];
    const char *note = v->note;
    int user, admin;

    out = page;
    paint = p;
    view = v;
    store = ui_page_store(v);
    page->items = page->used = page->full = 0;
    if (!note && (v->page == P_STICK_FINE))
        note = NULL;
    if (!note && v->page == P_SCREEN_PORT) note = "A change here needs a restart of Windows.";
    if (!note && v->page == P_GAME_SETTINGS)
        note = "Unplug the pad and plug it in again after Apply.";
    if (!note && v->page == P_SCREEN_DIRECTION && store && !store->calibrated)
        note = "Try this only when up, down, left or right are wrong. Then calibrate again.";
    if (!note && store && !store->writable && v->page != P_SCREEN_LIVE && v->page != P_PEN_LIVE &&
        v->page != P_GAME_LIVE)
        note = "To change these settings you need administrator rights.";
    page->end = note ? 324 : 342;
    wsprintfA(title, "%s: %s", d->name, topics[v->page].name);
    head(LX, 8, FULL, copy(title));
    item(UI_RULE, LX, 24, FULL, 2, 0, 0, NULL);
    if (topics[v->page].kind == UD_PAD) pad_pages();
    else if (topics[v->page].kind == UD_STICK) stick_pages();
    else if (topics[v->page].kind <= UD_PEN) screen_pages();
    else other_pages();
    if (note) text(LX, 329, FULL, note);

    user = !store || store->kind == US_USER;
    admin = user || store->writable;
    if (!admin && ui_nt(m) && m->system.major >= 6)
        button(8, 350, 186, ID_ELEVATE, "Change as adm&inistrator...", 0);
    else {
        WORD fields[U_FIELDS];

        unsigned i = ui_page_fields(v, fields);

        if (admin && i) button(8, 350, 100, ID_DEFAULTS, "Page &defaults", 0);
        while (i && !(store && store->differs[fields[i - 1]])) --i;
        if (ui_changed(m)) text(122, 355, 210, "Changes not applied yet");
        /* What the page shows is only the first device's. */
        else if (i) text(122, 355, 210, "Your devices differ. A change goes to all.");
    }
    button(346, 350, 75, ID_OK, "OK", 0)->flags |= UI_F_DEFAULT;
    button(427, 350, 75, ID_CANCEL, "Cancel", 0);
    button(508, 350, 75, ID_APPLY, "&Apply", !ui_pending(m));
}

static void hands_off(void)
{
    if (store->loaded[U_NATIVE] == 1)
        text(LX, 329, FULL, "Windows 7 does the touch itself now. These settings have no effect.");
}

static void screen_pages(void)
{
    const struct ui_device *d = &view->model->device[view->device];
    int y = 34;

    switch (view->page) {
    case P_SCREEN_LIVE:
        item(UI_LIVE, LX, 32, FULL, 198, 0, LV_SCREEN_BIG, NULL);
        button(RE - 70, 206, 70, ID_CLEAR, "&Clear", 0);
        facts(240, "This touch screen");
        text(LX, 329, FULL, "Draw with your fingers in the picture.");
        return;
    case P_PEN_LIVE:
        item(UI_LIVE, LX, 32, FULL, 198, 0, LV_PEN_BIG, NULL);
        button(RE - 70, 150, 70, ID_CLEAR, "&Clear", 0);
        facts(240, "This pen");
        text(LX, 329, FULL, "Write in the picture. The page Touch screen: Calibrate is for the pen too.");
        return;
    case P_PEN_HOLD:
        tick(LX, y, U_PENHOLD, "&Hold the pen still: right-click");
        slider(LX, y + 26, LW, U_HOLDTIME, "Hold &time", "Short\0Long");
        para(LX, y + 94, LW, "The hold time is also that of the fingers. Pens with a button do not need this.");
        explain_for(U_PENHOLD);
        live(LV_PEN, "Live: pen");
        return;
    case P_SCREEN_TAP:
        tick(LX, y, U_HOLD, "&Hold a finger: right-click");
        y = slider(LX, y + 20, LW, U_HOLDTIME, "Hold &time", "Short\0Long");
        if (have(U_TWOTAP)) {
            tick(LX, y + 2, U_TWOTAP, "T&wo-finger tap: right-click");
            y += 22;
        }
        tick(LX, y + 2, U_SNAP, "Make double taps &easier");
        y = slider(LX, y + 26, LW, U_DOUBLETIME, "Dou&ble-tap time", "Short\0Long");
        if (store->place == UP_RDCHID)
            para(LX, y + 6, LW, "I2C and serial touch screens share these settings.");
        hands_off();
        explain_for(U_HOLD);
        live(LV_SCREEN, "Live: touch screen");
        try_it(287, TRY_DOUBLE, view->tried ? "Double tap seen" : "Double-tap here");
        return;
    case P_SCREEN_SCROLL:
        tick(LX, y, U_SCREENSCROLL, "Two fingers &scroll");
        tick(LX + 18, y + 21, U_NATURAL, "Text &follows the fingers");
        tick(LX + 18, y + 42, U_HSCROLL, "Scroll side&ways too");
        y = slider(LX, y + 66, LW, U_SCROLLSTEP, "Finger tra&vel for a step", "Short\0Long");
        tick(LX, y + 4, U_ZOOM, "&Pinch to zoom");
        slider(LX, y + 28, LW, U_ZOOMSTEP, "Pinch for a &zoom step", "Short\0Long");
        hands_off();
        explain_for(U_SCREENSCROLL);
        live(LV_SCREEN, "Live: touch screen");
        try_it(287, TRY_SCROLL, NULL);
        return;
    case P_SCREEN_FINGERS: {
        unsigned field = U_T3TAP + view->row[ID_LIST_ACTIONS - ID_LIST_FINE];
        const struct help *h = help_for(view->focus);

        tick(LX, y, U_MULTI, "Use &three- and four-finger gestures");
        list(LX, 56, LW, 184, ID_LIST_ACTIONS);
        list_value(LX, 250, LW, ID_LIST_ACTIONS);
        hands_off();
        if (h) explain_for(U_MULTI);
        else explain(ART_THREE, ui_defs[field].label,
                     store->now[field] == 3 ?
                     "Move three fingers to the left. You go to the program you used before (Alt+Shift+Tab)." :
                     "Tap or move the fingers this way for the action in the list. Choose another one below it.");
        live(LV_SCREEN, "Live: touch screen");
        return;
    }
    case P_SCREEN_CALIBRATE:
        y = para(LX, y, LW, "Touch the targets one after the other. Then the pointer stands where your finger is.");
        button(LX, y + 9, 130, ID_CALIBRATE, "&Start calibration...", 0);
        text(LX, y + 49, LW, d->calibrated ? "Now:  calibrated" :
             d->needs_calibration ? "Now:  needs calibration" : "Now:  not calibrated");
        button(LX, y + 69, 130, ID_UNCALIBRATE, "&Remove calibration", !d->calibrated);
        para(LX, y + 105, LW, d->needs_calibration ?
             "This screen moves no pointer before it is calibrated." :
             "It ends with a test. Only after Accept is it saved. Esc stops it and changes nothing.");
        explain_for(ID_CALIBRATE);
        group(LX, 226, RE, 324, "Alignment test");
        item(UI_LIVE, LX + 10, 242, FULL - 20, 76, 0, LV_ALIGN, NULL);
        return;
    case P_SCREEN_DIRECTION: {
        static const char *const turn[] = { "Not turned", "90 degrees to the right", "180 degrees",
                                            "270 degrees to the right" };
        unsigned i;

        head(LX, y, LW, "T&urn");
        for (i = 0; i < 4; ++i) radio(LX, 52 + 18 * (int)i, U_ROTATION, 90 * i, turn[i]);
        head(LX, 134, LW, "Mirror");
        tick(LX, 152, U_INVERTX, "&Left and right are swapped");
        tick(LX, 172, U_INVERTY, "U&p and down are swapped");
        tick(LX, 192, U_SWAPXY, "Ac&ross and down are swapped");
        if (store->calibrated) {
            warn(LX, 222, LW, "The calibration sets the direction. Remove it first, on the page Calibrate.");
        } else {
            para(LX, 222, LW, "After Apply you are asked if it is right. Without an answer the old direction comes back in 15 seconds.");
        }
        explain_for(U_ROTATION);
        live(LV_SCREEN, "Live: touch screen");
        return;
    }
    case P_SCREEN_SOUND:
        tick(LX, y, U_SOUND, "Sound when you &touch");
        tick(LX, y + 22, U_SOUNDLIFT, "Sound when you &let go");
        y = combo(LX, y + 52, LW, U_SOUNDKIND, "&Kind of sound");
        y = slider(LX, y + 6, LW, U_SOUNDPITCH, "&Pitch of the beep", "Low\0High");
        y = slider(LX, y + 4, LW, U_SOUNDLENGTH, "Len&gth of the beep", "Short\0Long");
        button(LX, y + 4, 90, ID_PLAY, "Pla&y it", 0);
        explain_for(U_SOUND);
        live(LV_SCREEN, "Live: touch screen");
        return;
    case P_SCREEN_PORT:
        y = combo(LX, y, LW, U_PORT, "&Port");
        y = combo(LX, y + 4, LW, U_CONTROLLER, "&Controller");
        y = combo(LX, y + 4, LW, U_BAUD, "&Speed");
        y = para(LX, y + 4, LW, "Choose the controller by name if the first touch after a start is lost.");
        para(LX, y + 9, LW, "To take the screen out again, choose \"No serial screen\" under Port.");
        explain_for(U_PORT);
        group(RX, 148, RE, 248, "Found now");
        item(UI_LIVE, RX + 8, 164, RE - RX - 16, 78, 0, LV_PORT, NULL);
        return;
    default:
        list(LX, 32, LW, 202, ID_LIST_FINE);
        list_value(LX, 244, LW, ID_LIST_FINE);
        warn(LX, 292, LW, "Most people never need this page.");
        if (view->focus == ID_LIST_FINE || !help_for(view->focus))
            explain_for(ui_list_field(view, ID_LIST_FINE, view->row[0]));
        else explain_for(view->focus);
        live(LV_SCREEN, "Live: touch screen");
    }
}

static void mouse_side(const char *title)
{
    if (view->model->device[view->device].helper_only) return;
    live(LV_MOUSE, title);
}

static void mouse_pages(void)
{
    int y = 34, nt = ui_nt(view->model), modern = nt && view->model->system.major >= 5;
    int right_x = view->model->device[view->device].helper_only;

    switch (view->page) {
    case P_MOUSE_LIVE:
        item(UI_LIVE, LX, 32, FULL, 162, 0, LV_MOUSE_BIG, NULL);
        facts(200, "This mouse");
        text(LX, 329, FULL, "This page only shows, it changes nothing.");
        return;
    case P_MOUSE_POINTER:
        y = slider(LX, y, LW, U_MSPEED, "&Pointer speed", "Slow\0Fast");
        tick(LX, y + 8, U_MACCEL, "Pointer acceleratio&n");
        tick(LX, y + 30, U_MSWAP, "&Swap left and right button");
        tick(LX, y + 52, U_MINVERT, "&Reverse the wheel");
        para(LX, y + 82, LW, "These are the driver's own settings. Those of Windows, in Control Panel under Mouse, work on top of them.");
        explain_for(have(U_MSPEED) ? U_MSPEED : U_MINVERT);
        mouse_side("Live: mouse");
        try_it(287, TRY_AREA, "Try the pointer here");
        return;
    case P_MOUSE_WHEEL:
        y = slider(LX, y, LW, U_WLINES, "&Lines for one step", "Few\0Many");
        if (modern)
            y = para(LX, y, LW, "Windows sets the number of lines: Control Panel, Mouse.");
        y += 8;
        if (have(U_WINVERT)) {
            tick(LX, y, U_WINVERT, "&Reverse the wheel");
            y += 26;
        }
        if (have(U_WTARGET)) {
            head(LX, y, LW, "What scrolls");
            radio(LX, y + 18, U_WTARGET, 0, "The window &under the pointer");
            radio(LX, y + 36, U_WTARGET, 1, "The window you &work in");
        }
        explain_for(have(U_WLINES) ? U_WLINES : U_WTARGET);
        mouse_side("Live: mouse");
        try_it(right_x ? 160 : 287, TRY_SCROLL, NULL);
        return;
    case P_MOUSE_MIDDLE:
        radio(LX, 36, U_MIDDLE, 0, "Middle &click");
        radio(LX, 54, U_MIDDLE, 1, "&Scroll by moving the mouse");
        if (nt) radio(LX, 72, U_MIDDLE, 2, "Scroll only &where there is a bar");
        y = slider(LX, nt ? 100 : 82, LW, U_ASSPEED, "S&peed of this scrolling", "Slow\0Fast");
        text(LX, y + 6, LW, nt ? "Not in these programs:" : "Not in these window classes:");
        list(LX, y + 22, LW, 56, ID_LIST_PROGRAMS);
        item(UI_EDIT, LX, y + 84, LW, 21, ID_NAME, 0, NULL);
        button(LX, y + 110, 92, ID_ADD, "Add to &list", 0);
        button(LX + LW - 92, y + 110, 92, ID_REMOVE, "Re&move",
               !ui_list_rows(view, ID_LIST_PROGRAMS));
        explain_for(U_MIDDLE);
        mouse_side("Live: mouse");
        try_it(right_x ? 160 : 287, TRY_SCROLL, NULL);
        return;
    }
    tick(LX, y, U_XBUTTONS, "Side buttons send &keys");
    if (nt) {
        text(LX, 62, LW, "Button &4 (back)");
        item(UI_EDIT, LX, 78, LW, 21, UI_FAULT_TEXT + UT_BACK, 0, NULL);
        text(LX, 108, LW, "Button &5 (forward)");
        item(UI_EDIT, LX, 124, LW, 21, UI_FAULT_TEXT + UT_FORWARD, 0, NULL);
        y = para(LX, 154, LW, "Up to four keys with a plus sign between them, for example Ctrl+Shift+Tab.");
        if (modern)
            para(LX, y + 13, LW, "The side buttons already work in most programs here. Leave this off then.");
    } else {
        para(LX, 62, LW, "Button 4 sends Alt+Left, button 5 sends Alt+Right.");
    }
    explain_for(U_XBUTTONS);
    mouse_side("Live: mouse");
}

static void general_pages(void)
{
    const struct ui_model *m = view->model;
    const struct ui_line *l;
    int y, i, several;

    switch (view->page) {
    case P_DEVICES:
        list(LX, 32, FULL, 150, ID_LIST_DEVICES);
        i = view->row[ID_LIST_DEVICES - ID_LIST_FINE];
        if (m->devices > 1 && (unsigned)i < m->lines) {
            l = &m->line[i];
            group(LX, 188, RE, 286, l->name);
            for (y = 0; y < 3; ++y)
                if (l->detail[y][0]) text(LX + 10, 205 + 16 * y, FULL - 20, l->detail[y]);
            if (l->device != UI_NO_STORE) {
                button(LX + 10, 256, 110, ID_GOTO, "&Go to its pages", 0);
                if (m->device[l->device].kind == UD_SCREEN || m->device[l->device].kind == UD_PEN)
                    button(LX + 128, 256, 110, ID_CALIBRATE, "&Calibrate...", 0);
            }
        } else if (m->devices <= 1) {
            head(LX, 194, FULL, "No device uses an RDC WinHID driver.");
            para(LX, 212, FULL, "So there are no pages for a pad, stick or screen. If the PC has one, plug it in and choose Look again, or run Setup. If it still is not here, save a report and send it to us.");
        }
        button(LX, 296, 110, ID_AGAIN, "&Look again", 0);
        if (ui_store_of((struct ui_model *)m, US_SERIAL)) {
            button(LX + 118, 296, 150, ID_SERIAL, "&Serial touch screen...", 0);
            text(LX, 326, FULL, "Windows cannot find a serial touch screen by itself. Choose its port here.");
        }
        if (m->devices <= 1) button(LX + 276, 296, 110, ID_QUICK, "&Quick save", 0);
        return;
    case P_ICON:
        y = 34;
        if (have(U_SHOWSTATUS)) {
            tick(LX, y, U_SHOWSTATUS, "&Show the icon beside the clock");
            y = para(LX + 18, y + 16, LW - 18, "It shows which pad, stick, screen or pen you use, and opens this window.") + 17;
        }
        y = combo(LX, y, LW, U_QUICKKEY, "&Key for a quick save");
        para(LX, y, LW, "A quick save writes a report and a snapshot into a new folder. Press the key when something goes wrong.");
        explain_for(have(U_SHOWSTATUS) ? U_SHOWSTATUS : U_QUICKKEY);
        if (m->tray) {
            static const char *const says[] = { "Touch pad, at rest", "Touch pad, in use now",
                "Touch screen, in use now", "Pointing stick, in use now", "Pen, in use now",
                "Switched off", "Something is wrong" };

            group(RX, 148, RE, 326, "What the icon shows");
            for (i = 0; i < 7; ++i) {
                item(UI_ICON, RX + 10, 166 + 22 * i, 16, 16, 0, (DWORD)i, NULL);
                text(RX + 34, 168 + 22 * i, 164, says[i]);
            }
        }
        return;
    case P_LOG:
        group(LX, 30, RE, 182, "When you want to report a problem");
        button(LX + 10, 50, 112, ID_QUICK, "&Quick save", 0);
        text(LX + 132, 55, 276, "Report and snapshot in a new folder. Use this first.");
        button(LX + 10, 82, 112, ID_REPORT, "Save &report...", 0);
        text(LX + 132, 87, 276, "One text file: devices, drivers, settings, log.");
        button(LX + 10, 114, 112, ID_SNAPSHOT, "Save s&napshot...", 0);
        text(LX + 132, 119, 276, "What the drivers read from the devices, for experts.");
        para(LX + 10, 148, 396, "The report leaves out names, serial numbers and addresses. A snapshot has what the devices sent. Look through both before you share them.");
        group(LX, 190, RE, 316, "Log of the driver");
        several = m->log_drivers && m->log_drivers[0] && m->log_drivers[1];
        if (several) {
            text(LX + 10, 210, 58, "Dr&iver");
            combo(LX + 70, 206, 150, U_LOGDRIVER, NULL);
        }
        text(LX + 10, several ? 238 : 210, 58, "&Level");
        combo(LX + 70, several ? 234 : 206, 150, U_LOGLEVEL, NULL);
        if (m->log_view) button(LX + 296, 206, 110, ID_VIEWLOG, "&View log...", 0);
        para(LX + 10, 266, 396, "Off: nothing. Normal: faults and what was found. Diagnostic: every step; it fills the log fast. Use it only to report a problem.");
        return;
    case P_START: {
        unsigned field = ui_list_field(view, ID_LIST_START, view->row[ID_LIST_START - ID_LIST_FINE]);
        const struct help *h = help_for(field);

        list(LX, 32, 236, 218, ID_LIST_START);
        if (h) {
            group(LX + 246, 30, RE, 250, h->title);
            para(LX + 254, 48, RE - LX - 262, h->text);
            if (ui_defs[field].kind == UK_CHOICE) combo(LX + 254, 220, RE - LX - 262, field, NULL);
            else {
                item(UI_EDIT, LX + 254, 220, 70, 21, field, 0, NULL)->flags |= (BYTE)off_flag(field);
                text(LX + 330, 224, 60, "ms");
            }
        }
        y = warn(LX, 254, FULL, "For drivers that do not start or do not find a device. A wrong value can stop a pad or a mouse. To go back by keyboard: press Alt+D on this page, then Enter, and restart Windows.");
        para(LX, y + 4, FULL, "Switches that turn a keyboard, a mouse or a whole driver off are not here. They are in SETTINGS.TXT.");
        return;
    }
    }
    head(LX, 34, FULL, view->version);
    text(LX, 50, FULL, "Retro Driver Consortium. Free software, GPL. See LICENSE and NOTICE.TXT.");
    list(LX, 74, FULL, 152, ID_LIST_FILES);
    text(LX, 238, FULL, view->windows);
    text(LX, 254, FULL, view->folder);
    button(LX, 278, 130, ID_README, "&Read me", 0);
    button(LX + 138, 278, 130, ID_SETTINGSLIST, "&Settings list", 0);
    text(LX, 310, FULL, "To add or remove drivers, run Setup again.");
}

static void other_pages(void)
{
    int y;

    switch (view->page) {
    case P_GAME_LIVE:
        item(UI_LIVE, LX, 32, FULL, 206, 0, LV_GAME_BIG, NULL);
        facts(244, "This game pad");
        text(LX, 329, FULL, "This page only shows, it changes nothing.");
        return;
    case P_GAME_SETTINGS:
        y = combo(LX, 32, LW, U_LAYOUT, "A&xes");
        y = combo(LX, y, LW, U_TRIGBUTTONS, "&Triggers as buttons");
        y = combo(LX, y, LW, U_TOPUSAGE, "Show it to &Windows as");
        y = slider(LX, y + 2, LW, U_TRIGPOINT, "Trigger &point", "Light\0Full");
        y = slider(LX, y, LW, U_DEADZONE, "Dead &zone of the sticks", "None\0Big");
        tick(LX, y - 2, U_GUIDE, "&Guide button is button 11");
        explain_for(U_LAYOUT);
        group(RX, 148, RE, 324, "Live: game pad");
        item(UI_LIVE, RX + 6, 163, RE - RX - 12, 146, 0, LV_GAME, NULL);
        return;
    case P_KEYS_LIVE:
        item(UI_LIVE, LX, 38, FULL, 96, 0, LV_KEYS, NULL);
        para(LX, 148, FULL, "Press a letter key. The count goes up when the driver gets something from the keyboard, at most four times a second. This page does not show, store or tell which key it was.");
        facts(206, "This keyboard");
        text(LX, 329, FULL, "There is nothing to set for keyboards.");
        return;
    }
    if (topics[view->page].kind == UD_MOUSE) mouse_pages();
    else general_pages();
}

unsigned ui_page_fields(const struct ui_view *v, WORD field[U_FIELDS])
{
    static const struct {
        BYTE page, first, last;
    } own[] = {
        { P_PAD_TAP, PADSET_TAP, PADSET_DRAGLOCK }, { P_PAD_TAP, PADSET_TWORIGHT, PADSET_TWORIGHT },
        { P_PAD_TAP, U_TAPTIME, U_TAPTIME }, { P_PAD_SCROLL, PADSET_SCROLL, PADSET_EDGE },
        { P_PAD_SCROLL, PADSET_SCROLLSPEED, PADSET_SCROLLSPEED },
        { P_PAD_SPEED, PADSET_SPEED, PADSET_SPEED }, { P_PAD_SPEED, PADSET_ACCEL, PADSET_ACCEL },
        { P_PAD_GESTURES, PADSET_CORNERRIGHT, PADSET_CORNERRIGHT },
        { P_PAD_GESTURES, PADSET_SWIPE, PADSET_PINCH }, { P_PAD_GESTURES, U_GESTURES, U_GESTURES },
        { P_STICK_MAIN, PADSET_MIDDLE, PADSET_STICKSPEED },
        { P_STICK_MAIN, U_PRESSSELECT, U_RESETCHECK }, { P_STICK_FINE, U_INERTIA, U_EXTDEVICE },
        { P_SCREEN_TAP, U_HOLD, U_DOUBLETIME }, { P_SCREEN_SCROLL, U_SCREENSCROLL, U_ZOOMSTEP },
        { P_SCREEN_FINGERS, U_MULTI, U_T4DOWN }, { P_SCREEN_DIRECTION, U_ROTATION, U_SWAPXY },
        { P_SCREEN_SOUND, U_SOUND, U_SOUNDLENGTH }, { P_SCREEN_FINE, U_TAPSLOP, U_NATIVE },
        { P_PEN_HOLD, U_PENHOLD, U_PENHOLD }, { P_PEN_HOLD, U_HOLDTIME, U_HOLDTIME },
        { P_MOUSE_POINTER, U_MSPEED, U_MINVERT }, { P_MOUSE_WHEEL, U_WLINES, U_WINVERT },
        { P_MOUSE_MIDDLE, U_MIDDLE, U_ASSPEED }, { P_MOUSE_SIDE, U_XBUTTONS, U_XBUTTONS },
        { P_GAME_SETTINGS, U_LAYOUT, U_GUIDE }, { P_ICON, U_SHOWSTATUS, U_QUICKKEY },
        { P_LOG, U_LOGLEVEL, U_LOGLEVEL }, { P_START, U_MRATE, U_WHEELMODE }
    };
    const struct ui_store *s = ui_page_store(v);
    unsigned i, f, n = 0;

    if (!s) return 0;
    for (i = 0; i < sizeof(own) / sizeof(own[0]); ++i)
        if (own[i].page == v->page)
            for (f = own[i].first; f <= own[i].last; ++f)
                if (ui_shown(v->model, s, f)) field[n++] = (WORD)f;
    return n;
}

/* ---- drawing ---- */
static void draw_list(const struct ui_paint *p, const struct ui_item *i, const struct ui_view *v,
                      int focus)
{
    unsigned n = i->id - ID_LIST_FINE, rows = ui_list_rows(v, i->id), row, c;
    int seen = ui_list_seen(i), y = i->y, bar = (int)rows > seen, x1 = i->x + i->w, end;
    char cell[UI_FACT];

    if (lists[n].head[0]) {
        for (c = 0; c < 3 && lists[n].head[c]; ++c) {
            end = c + 1 < 3 && lists[n].head[c + 1] ? i->x + lists[n].column[c + 1] : x1;
            ui_raised(p, i->x + lists[n].column[c], y, end, y + 17, 0);
            ui_text(p, i->x + lists[n].column[c] + 5, y + 2, lists[n].head[c], UI_INK_TEXT, 0,
                    end - i->x - lists[n].column[c] - 8);
        }
        y += 17;
    }
    ui_sunken(p, i->x, y, x1, i->y + i->h, ui_sys(COLOR_WINDOW));
    if (bar) {
        x1 -= 18;
        ui_scrollbar(p, x1, y + 2, i->y + i->h - 2, v->top[n], seen, (int)rows);
    } else x1 -= 2;
    y += 3;
    for (row = v->top[n]; row < rows && row < (unsigned)(v->top[n] + seen); ++row, y += UI_ROW) {
        int chosen = (int)row == v->row[n] && i->id != ID_LIST_FILES;

        if (chosen) {
            ui_fill(p, i->x + 2, y, x1, y + UI_ROW - 1, ui_sys(COLOR_HIGHLIGHT));
            if (focus) ui_dotted(p, i->x + 2, y, x1, y + UI_ROW - 1);
        }
        for (c = 0; c < 3; ++c) {
            if (c && !lists[n].column[c]) break;
            ui_list_cell(v, i->id, row, c, cell);
            end = c + 1 < 3 && lists[n].column[c + 1] ? i->x + lists[n].column[c + 1] : x1;
            ui_text(p, i->x + lists[n].column[c] + 4, y + 1, cell,
                    chosen ? UI_INK_CHOSEN : UI_INK_TEXT, 0, end - i->x - lists[n].column[c] - 5);
        }
    }
}

static void draw_try(const struct ui_paint *p, const struct ui_item *i, const struct ui_view *v)
{
    int k;

    if (i->value == TRY_SCROLL || i->h < 12) return;      /* a list box of Windows */
    if (i->value == TRY_DOUBLE) {
        ui_button(p, i->x, i->y, i->w, i->h, i->text, 0, 0, 0, v->tried);
        return;
    }
    ui_sunken(p, i->x, i->y, i->x + i->w, i->y + i->h, ui_sys(COLOR_WINDOW));
    if (i->value == TRY_AREA)
        ui_text_center(p, i->x + i->w / 2, i->y + (i->h - UI_LINE) / 2, i->text, UI_INK_FAINT,
                       i->w - 6);
    else
        for (k = 0; k < 4; ++k)
            ui_frame(p, i->x + 12 + k * 46, i->y + i->h / 2 - 6, i->x + 24 + k * 46,
                     i->y + i->h / 2 + 6, UI_BLACK, v->tried == k + 1 ? UI_NAVY : UI_WHITE);
}

static int touches(const struct ui_item *i, const RECT *part)
{
    int h = i->h > UI_LINE ? i->h : UI_LINE + 2, x = i->x, w = i->w;

    if (!part) return 1;
    if (i->kind == UI_RIGHT) {
        x -= 80;
        w = 80;
    }
    return ui_px(x - 4) < part->right && ui_px(x + w + 4) > part->left &&
           ui_px(i->y - 4) < part->bottom && ui_px(i->y + h + 4) > part->top;
}

/* The status icon's own pictures, 16 by 16. DrawIcon knows the large size only;
 * a Windows with a tray has the other two. */
static void small_icon(const struct ui_paint *p, int x, int y, unsigned id)
{
    typedef HANDLE (WINAPI *load_fn)(HINSTANCE, LPCSTR, UINT, int, int, UINT);
    typedef BOOL (WINAPI *draw_fn)(HDC, int, int, HICON, int, int, UINT, HBRUSH, UINT);
    HMODULE user = GetModuleHandleA("USER32.DLL");
    load_fn load = (load_fn)GetProcAddress(user, "LoadImageA");
    draw_fn show = (draw_fn)GetProcAddress(user, "DrawIconEx");
    HANDLE icon;

    if (!load || !show) return;
    /* Shared: Windows keeps it for the next time. */
    icon = load(GetModuleHandleA(NULL), MAKEINTRESOURCEA(id), IMAGE_ICON, 16, 16, 0x8000);
    if (icon) show(p->dc, ui_px(x), ui_px(y), (HICON)icon, 16, 16, 0, NULL, 3);
}

void ui_draw_items(const struct ui_page *page, const struct ui_paint *p, const struct ui_view *v,
                   const struct ui_live *l, unsigned focus_id, DWORD focus_value,
                   unsigned down_id, const RECT *part)
{
    static const BYTE icons[] = { 10, 11, 12, 13, 14, 15, 16 };
    const struct ui_store *s = ui_page_store(v);
    const struct ui_item *i;
    const char *high;
    unsigned n;
    int off, focus;
    char value[64];

    for (n = 0; n < page->items; ++n) {
        i = &page->item[n];
        if (!touches(i, part)) continue;
        off = (i->flags & UI_F_OFF) != 0;
        focus = UI_CONTROL(i->kind) && focus_id == i->id &&
                (i->kind != UI_RADIO || focus_value == i->value);
        switch (i->kind) {
        case UI_TEXT:
            ui_text(p, i->x, i->y, i->text, i->ink, (i->flags & UI_F_BOLD) != 0, i->w);
            break;
        case UI_RIGHT:
            ui_text_right(p, i->x, i->y, i->text, i->ink, 0);
            break;
        case UI_PARA:
            ui_para(p, i->x, i->y, i->w, i->text, i->ink, 1);
            break;
        case UI_GROUP:
            ui_group(p, i->x, i->y, i->x + i->w, i->y + i->h, i->text);
            break;
        case UI_RULE:
            ui_rule(p, i->x, i->x + i->w, i->y);
            break;
        case UI_ART:
            ui_sunken(p, i->x, i->y, i->x + 68, i->y + 68, UI_WHITE);
            ui_draw_art(p, i->x + 2, i->y + 2, i->value);
            break;
        case UI_ICON:
            small_icon(p, i->x, i->y, icons[i->value]);
            break;
        case UI_TICK:
            ui_tick(p, i->x, i->y, i->text, ui_ticked(s, i->id), off,
                    focus, 0);
            break;
        case UI_RADIO:
            ui_radio(p, i->x, i->y, i->text, s->now[i->id] == i->value, off, focus, 0);
            break;
        case UI_COMBO:
            ui_format(value, v->model, s, i->id, s->now[i->id]);
            ui_combo(p, i->x, i->y, i->w, value, off, focus);
            break;
        case UI_SLIDER:
            for (high = i->text; *high; ++high) {}
            {
                DWORD now = s->now[i->id];

                if (now == UI_UNSET) now = ui_default(v->model, s, i->id);
                ui_slider(p, i->x, i->y, i->w, ui_position(i->id, v->model, now),
                          ui_steps(i->id, v->model), i->text, high + 1, off, focus);
            }
            break;
        case UI_EDIT:
            ui_sunken(p, i->x, i->y, i->x + i->w, i->y + i->h,
                      off ? ui_face() : ui_sys(COLOR_WINDOW));
            break;
        case UI_BUTTON:
            ui_button(p, i->x, i->y, i->w, i->h, i->text, (i->flags & UI_F_DEFAULT) != 0, off,
                      focus, down_id == i->id);
            break;
        case UI_LIST:
            draw_list(p, i, v, focus);
            break;
        case UI_LIVE:
            ui_draw_live(p, i, v, l);
            break;
        case UI_TRY:
            draw_try(p, i, v);
            break;
        }
    }
}
