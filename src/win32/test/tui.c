/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of the settings window's stores and of what it makes of the
 * drivers' answers (record 0049): uistore.c and uifind.c over a registry and
 * a WIN.INI held in memory. The window itself is tested by RDCHDEMO.EXE. */
#include "uifind.h"
#include "rdchctl.h"
#include <stdio.h>
#include <string.h>

#include "treg.inc"

/* ---- a PC ---- */
#define P2 "System\\CurrentControlSet\\Services\\rdcps2"
#define SM "System\\CurrentControlSet\\Services\\rdcsmb"
#define I2 "System\\CurrentControlSet\\Services\\rdchidi"
#define TS "System\\CurrentControlSet\\Services\\rdctser"
#define UT "System\\CurrentControlSet\\Services\\rdctouch"
#define PM "\\Parameters"
#define RDC "Software\\RDC\\WinHid"
#define HU "System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\"
#define CLS "System\\CurrentControlSet\\Services\\Class\\HIDClass\\"

static struct ui_facts f;
static struct ui_model m;
static struct ui_places p;

static void pc(unsigned major, unsigned minor, int nine_x)
{
    clear();
    memset(&f, 0, sizeof(f));
    f.system.major = major;
    f.system.minor = minor;
    f.system.win9x = nine_x;
    f.system.pack = 6;
    f.helper = !nine_x;
    f.wheel = nine_x;
}

static struct rdch_st_row *row(unsigned source, unsigned id, unsigned kind)
{
    struct ui_source *s = &f.source[source];
    struct rdch_st_row *r = &s->row[s->rows++];

    s->there = 1;
    r->id = id;
    r->generation = 3;
    r->kind = (rdch_u16)kind;
    r->state = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED;
    return r;
}

static void live_row(unsigned source, unsigned id, unsigned kind, rdch_u32 flags)
{
    struct ui_source *s = &f.source[source];
    struct ui_brief *l = &s->live[s->lives++];

    s->there = 1;
    s->caps |= RDCHCAP_LIVE;
    l->id = id;
    l->generation = 3;
    l->kind = (WORD)kind;
    l->flags = flags;
}

static void look(void)
{
    unsigned i;

    ui_arrange(&m, &p, &f);
    for (i = 0; i < m.stores; ++i) {
        ui_store_access(&fake, &p, &m, &m.store[i]);
        ui_store_load(&fake, &p, &m, &m.store[i]);
    }
}

static struct ui_store *store(unsigned kind, unsigned place)
{
    unsigned i;

    for (i = 0; i < m.stores; ++i)
        if (m.store[i].kind == kind && m.store[i].place == place) return &m.store[i];
    return NULL;
}

static unsigned devices(unsigned kind)
{
    unsigned i, n = 0;

    for (i = 0; i < m.devices; ++i) n += m.device[i].kind == kind;
    return n;
}

static const struct ui_device *device(unsigned kind)
{
    static struct ui_device none;
    unsigned i;

    for (i = 0; i < m.devices; ++i)
        if (m.device[i].kind == kind) return &m.device[i];
    return &none;
}

static LONG set(struct ui_store *s, unsigned field, DWORD value)
{
    LONG rc;

    s->now[field] = value;
    rc = ui_store_save(&fake, &p, &m, s, field);
    if (rc == ERROR_SUCCESS) s->loaded[field] = value;
    return rc;
}

/* ---- the tests ---- */
static void nt_pads(void)
{
    struct ui_store *s, *stick;

    pc(4, 0, 0);
    f.images = UI_IMAGE_PS2 | UI_IMAGE_SMB;
    row(UF_PS2, 1, RDCH_ST_KIND_PAD)->reason = RDCH_ST_R_BINDING_REFUSED;
    row(UF_SMB, 1, RDCH_ST_KIND_PAD);
    row(UF_SMB, 1, RDCH_ST_KIND_STICK);
    put_number(UR_MACHINE, SM, "TouchpadTap", 0);
    put_number(UR_MACHINE, SM PM, "TouchpadSpeed", 250);
    put_number(UR_MACHINE, SM, "TouchpadSpeed", 50);
    put_number(UR_MACHINE, SM PM, "TouchpadScroll", 9);
    put_text(UR_MACHINE, SM PM, "TouchpadDragLock", "123");
    put_number(UR_MACHINE, SM PM, "TouchpadSwipe", 7);
    put_number(UR_MACHINE, SM PM, "StickSpeed", 97);
    look();
    check(devices(UD_PAD) == 1 && devices(UD_STICK) == 1, "a refused pad is not shown");
    s = store(US_PAD, PADSET_SMBUS);
    stick = store(US_STICK, PADSET_SMBUS);
    if (!s || !stick) {
        check(0, "an SMBus pad and its stick have a store each");
        return;
    }
    check(s->loaded[PADSET_TAP] == 0, "NT: a value of the service key counts");
    check(s->loaded[PADSET_SPEED] == 250, "NT: that of Parameters comes first");
    check(s->loaded[PADSET_SCROLL] == 1, "NT: a number the pad engine has no meaning for is a plain on");
    check(s->loaded[PADSET_DRAGLOCK] == 0, "a value of the wrong type reads as the default");
    check(s->loaded[PADSET_SWIPE] == 1, "any number in a yes or no value is yes");
    check(stick->loaded[PADSET_STICKSPEED] == 97 && stick->loaded[PADSET_SENSITIVITY] == UI_UNSET,
          "a stick value that is not there stays the stick's own");
    check(s->writable && stick->writable, "with the rights both can be changed");
    set(s, PADSET_TAP, 1);
    check(stored(UR_MACHINE, SM PM, "TouchpadTap") == 1 && stored(UR_MACHINE, SM, "TouchpadTap") == 0,
          "NT: a change goes to Parameters");
    set(stick, PADSET_STICKSPEED, UI_UNSET);
    check(stored(UR_MACHINE, SM PM, "StickSpeed") == 0xffffffffUL,
          "NT: a value taken out is written as not set, so that the key above does not count");
    check(stored(UR_MACHINE, P2 PM, "TouchpadTap") == NONE, "no other driver's key is touched");
    denied = 1;
    ui_store_access(&fake, &p, &m, s);
    check(!s->writable, "without rights the pad's settings are grey");
    s = store(US_USER, 0);
    ui_store_access(&fake, &p, &m, s);
    check(s && s->writable, "the user's own can still be changed");

    /* Parameters is not there: it is made, if the key above allows it. */
    pc(4, 0, 0);
    f.images = UI_IMAGE_PS2;
    row(UF_PS2, 1, RDCH_ST_KIND_PAD);
    key_add(UR_MACHINE, P2);
    look();
    s = store(US_PAD, PADSET_PS2);
    check(s && s->writable && set(s, PADSET_TAP, 0) == ERROR_SUCCESS &&
          stored(UR_MACHINE, P2 PM, "TouchpadTap") == 0, "a missing Parameters key is made");
    pc(4, 0, 0);
    f.images = UI_IMAGE_PS2;
    row(UF_PS2, 1, RDCH_ST_KIND_PAD);
    key_add(UR_MACHINE, P2);
    denied_path = P2;
    look();
    check(!store(US_PAD, PADSET_PS2)->writable, "no rights to make a missing Parameters key");
}

/* A number outside its range means what the driver makes of it. */
static void out_of_range(void)
{
    struct ui_store *s;

    pc(4, 0, 0);
    f.images = 15;
    row(UF_I2C, 1, RDCH_ST_KIND_PAD);
    row(UF_I2C, 1, RDCH_ST_KIND_SCREEN);
    row(UF_TOUCH, 1, RDCH_ST_KIND_SCREEN);
    row(UF_TSER, 1, RDCH_ST_KIND_SCREEN);
    row(UF_PS2, 1, RDCH_ST_KIND_STICK);
    f.usb_pad = 1;
    put_number(UR_MACHINE, I2 PM, "TouchpadSpeed", 5);
    put_number(UR_MACHINE, I2 PM, "TouchpadTapTime", 5);
    put_number(UR_MACHINE, I2 PM, "TouchpadScroll", 7);
    put_number(UR_MACHINE, I2 PM, "TouchTapSlop", 1);
    put_number(UR_MACHINE, I2 PM, "TouchHoldTime", 100);
    put_number(UR_MACHINE, P2 PM, "WheelMode", 99);
    put_number(UR_MACHINE, P2 PM, "StickSpeed", 300);
    put_number(UR_MACHINE, HU "RDCTOUCH" PM, "TouchHoldTime", 100);
    put_number(UR_MACHINE, HU "RDCTOUCH" PM, "TouchRotation", 200);
    put_number(UR_MACHINE, HU "RDCTOUCH" PM, "TouchNative", 5);
    put_number(UR_MACHINE, HU "RDCUTPAD" PM, "TouchpadSpeed", 5000);
    put_number(UR_MACHINE, HU "RDCUTPAD" PM, "TouchpadTapTime", 5000);
    put_number(UR_MACHINE, TS, "TouchInvertX", 1);
    put_number(UR_MACHINE, TS PM, "TouchTapSlop", 1);
    put_text(UR_MACHINE, TS, "SerialTouch", "COM2");
    look();
    s = store(US_PAD, PADSET_I2C);
    check(s->loaded[PADSET_SPEED] == 100 && s->loaded[U_TAPTIME] == 80 && s->loaded[PADSET_SCROLL] == 1,
          "NT kernel drivers hold a time to its range, and take 100 for a speed");
    s = store(US_TOUCH, UP_I2C);
    check(s->loaded[U_TAPSLOP] == 50 && s->loaded[U_HOLDTIME] == 900, "I2C screen: held, but a short hold is none");
    check(store(US_START, 0)->loaded[U_WHEELMODE] == 2, "the wheel's mode is held to the last one");
    check(store(US_STICK, PADSET_PS2)->loaded[PADSET_STICKSPEED] == UI_UNSET, "a wrong stick value is not set");
    s = store(US_TOUCH, UP_USB);
    check(s->loaded[U_HOLDTIME] == 200 && s->loaded[U_ROTATION] == 180 && s->loaded[U_NATIVE] == 0,
          "RDCTOUCH's own way");
    s = store(US_PAD, PADSET_USB);
    check(s->loaded[PADSET_SPEED] == 100 && s->loaded[U_TAPTIME] == 1000, "the USB pad's own way");
    s = store(US_TOUCH, UP_TSER);
    check(!s->loaded[U_INVERTX] && s->loaded[U_TAPSLOP] == 1000 && !store(US_SERIAL, 0)->loaded[U_PORT],
          "the serial driver reads Parameters alone, and takes its defaults");
    pc(4, 10, 1);
    row(UF_VXD, 1, RDCH_ST_KIND_PAD);
    put_number(UR_MACHINE, RDC, "TouchpadTap", 0);
    put_number(UR_MACHINE, RDC, "TouchpadSpeed", 5);
    put_number(UR_MACHINE, RDC, "TouchpadPinch", 7);
    look();
    s = store(US_PAD, PADSET_RDCHID);
    check(!s->loaded[PADSET_TAP] && s->loaded[PADSET_SPEED] == 100 && !s->loaded[PADSET_PINCH],
          "RDCHID takes its default for what is out of range");
    check(!ui_shown(&m, store(US_START, 0), U_PS2PAD), "RDCHID has a switch in Options for that");
}

static void vxd_pads(void)
{
    struct ui_store *s;
    static const BYTE one[4] = { 1, 0, 0, 0 };

    pc(4, 10, 1);
    row(UF_VXD, 1, RDCH_ST_KIND_PAD);
    row(UF_VXD, 1, RDCH_ST_KIND_STICK);
    live_row(UF_VXD, 1, RDCH_LV_KIND_STICK, RDCH_LV_S_IBM_STICK);
    put(UR_MACHINE, RDC, "TouchpadPinch", REG_BINARY, one, 4);
    put_number(UR_MACHINE, RDC, "TouchpadEdgeScroll", 1);
    put_text(UR_MACHINE, RDC, "Options", "/PS2 /NOSTICKSCROLL /DEBUG");
    look();
    s = store(US_PAD, PADSET_RDCHID);
    check(s && s->loaded[PADSET_PINCH] == 1, "9x: four bytes count as a number");
    check(s && s->loaded[PADSET_EDGE] == 2, "RDCHID has no edge scrolling that is always on");
    check(s && s->loaded[U_TAPTIME] == 300, "RDCHID has a tap time of its own");
    set(s, PADSET_PINCH, 0);
    check(stored(UR_MACHINE, RDC, "TouchpadPinch") == 0 &&
          stored_type(UR_MACHINE, RDC, "TouchpadPinch") == REG_BINARY, "a value keeps its type");
    s = store(US_STICK, PADSET_RDCHID);
    check(s && s->loaded[PADSET_MIDDLE] == 0, "a switch against middle scrolling counts");
    check(device(UD_STICK)->ibm, "a TrackPoint is known by its Live row");
    set(s, PADSET_MIDDLE, 1);
    check(!strcmp(stored_text(UR_MACHINE, RDC, "Options"), "/PS2 /DEBUG"),
          "turning middle scrolling on takes that switch out and nothing else");
    set(s, PADSET_SENSITIVITY, 90);
    set(s, PADSET_SENSITIVITY, UI_UNSET);
    check(stored(UR_MACHINE, RDC, "StickSensitivity") == NONE, "9x: a value taken out is deleted");
}

static void usb_keys(void)
{
    static struct ui_model old;
    struct ui_store *s;

    pc(4, 90, 1);
    f.usb_pad = 1;
    f.pad_key.count = 2;
    strcpy(f.pad_key.path[0], CLS "0003");
    strcpy(f.pad_key.path[1], CLS "0007");
    key_add(UR_MACHINE, CLS "0003");
    key_add(UR_MACHINE, CLS "0007");
    row(UF_TOUCH, 1, RDCH_ST_KIND_SCREEN);
    f.touch_key.count = 1;
    strcpy(f.touch_key.path[0], CLS "0004");
    key_add(UR_MACHINE, CLS "0004");
    look();
    s = store(US_PAD, PADSET_USB);
    check(s && set(s, PADSET_TAP, 0) == ERROR_SUCCESS &&
          stored(UR_MACHINE, CLS "0003", "TouchpadTap") == 0 &&
          stored(UR_MACHINE, CLS "0007", "TouchpadTap") == 0, "9x: every USB pad gets the setting");
    put_number(UR_MACHINE, CLS "0007", "TouchpadPinch", 1);
    look();
    s = store(US_PAD, PADSET_USB);
    check(s->loaded[PADSET_PINCH] == 0 && s->differs[PADSET_PINCH] && !s->differs[PADSET_TAP],
          "9x: a second pad with another value is noticed");
    s->force[PADSET_PINCH] = 1;
    s->force[PADSET_TAP] = 1;           /* these agree again by now */
    old = m;
    look();
    ui_carry_over(&m, &old);
    s = store(US_PAD, PADSET_USB);
    check(s->force[PADSET_PINCH] && !s->force[PADSET_TAP], "Look again keeps what only the second one needs");
    check(ui_changed(&m) && set(s, PADSET_PINCH, 0) == ERROR_SUCCESS &&
          stored(UR_MACHINE, CLS "0007", "TouchpadPinch") == 0, "and Page defaults reaches it");
    s = store(US_TOUCH, UP_USB);
    check(s && set(s, U_ROTATION, 90) == ERROR_SUCCESS &&
          stored(UR_MACHINE, CLS "0004" PM, "TouchRotation") == 90,
          "9x: a USB screen's settings are below its class key");
    check(!device(UD_PAD)->live, "a USB pad without the Live call says so");

    pc(5, 1, 0);
    f.usb_pad = 1;
    live_row(UF_USBPAD, 1, RDCH_LV_KIND_PAD, 0);
    live_row(UF_USBPAD, 2, RDCH_LV_KIND_PAD, 0);
    row(UF_TOUCH, 1, RDCH_ST_KIND_SCREEN);
    look();
    check(devices(UD_PAD) == 2 && !strcmp(m.device[0].name, "USB touch pad 1") &&
          !strcmp(m.device[1].name, "USB touch pad 2") && m.device[0].store == m.device[1].store,
          "two pads have a page each and one store");
    s = store(US_TOUCH, UP_USB);
    check(s && set(s, U_INVERTX, 1) == ERROR_SUCCESS && stored(UR_MACHINE, UT PM, "TouchInvertX") == 1,
          "2000 to 7: rdctouch\\Parameters");
    pc(3, 51, 0);
    f.usb_pad = 1;
    look();
    s = store(US_PAD, PADSET_USB);
    check(s && set(s, PADSET_TAP, 0) == ERROR_SUCCESS &&
          stored(UR_MACHINE, "System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCUTPAD" PM,
                 "TouchpadTap") == 0, "NT 3.x: the host's key");
}

#define G1 "System\\CurrentControlSet\\Control\\Class\\{745a17a0}\\0001"
#define G1D "System\\CurrentControlSet\\Enum\\USB\\VID_045E\\1\\Device Parameters"
#define G2 "System\\CurrentControlSet\\Control\\Class\\{745a17a0}\\0002"
static void game(void)
{
    static struct ui_model old;
    struct ui_store *s;

    pc(5, 1, 0);
    f.game_pad = 1;
    f.game_key.count = 2;
    strcpy(f.game_key.path[0], G1);
    strcpy(f.game_key.path[1], G1D);
    f.game_key.over[1] = 1;
    put_number(UR_MACHINE, G1, "RdcUsbPadLayout", 1);
    put_number(UR_MACHINE, G1, "RdcUsbPadDeadzone", 100);
    put_number(UR_MACHINE, G1D, "RdcUsbPadDeadzone", 40000);
    live_row(UF_GAMEPAD, 1, RDCH_LV_KIND_GAMEPAD, 0);
    f.source[UF_GAMEPAD].live[0].pad = 1;
    look();
    s = store(US_GAME, 0);
    check(s && s->loaded[U_LAYOUT] == 1 && s->loaded[U_DEADZONE] == 32767,
          "a game pad's device key wins, and its number is held to the range");
    check(s && s->loaded[U_TRIGBUTTONS] == UI_UNSET, "triggers as buttons: automatic");
    set(s, U_DEADZONE, 328);
    set(s, U_LAYOUT, 2);
    check(stored(UR_MACHINE, G1, "RdcUsbPadDeadzone") == 328 &&
          stored(UR_MACHINE, G1D, "RdcUsbPadDeadzone") == 328, "a value the device key has is changed there too");
    check(stored(UR_MACHINE, G1, "RdcUsbPadLayout") == 2 &&
          stored(UR_MACHINE, G1D, "RdcUsbPadLayout") == NONE, "and one it has not is not put there");
    set(s, U_TRIGBUTTONS, 1);
    set(s, U_TRIGBUTTONS, UI_UNSET);
    check(stored(UR_MACHINE, G1, "RdcUsbPadTriggerButtons") == NONE, "automatic again: no value");

    /* A second pad, first in the list of Windows, and one that is away. */
    f.game_key.count = 5;
    strcpy(f.game_key.path[2], G2);
    strcpy(f.game_key.path[3], G2 "\\Own");
    strcpy(f.game_key.path[4], G2 "9");
    f.game_key.over[3] = 1;
    f.source[UF_GAMEPAD].lives = 0;
    live_row(UF_GAMEPAD, 1, RDCH_LV_KIND_GAMEPAD, 0);
    live_row(UF_GAMEPAD, 2, RDCH_LV_KIND_GAMEPAD, 0);
    f.source[UF_GAMEPAD].live[0].pad = 3;
    f.source[UF_GAMEPAD].live[1].pad = 1;
    put_number(UR_MACHINE, G2, "RdcUsbPadLayout", 0);
    put_number(UR_MACHINE, G2 "9", "RdcUsbPadLayout", 1);
    look();
    s = store(US_GAME, 2);
    check(devices(UD_GAME) == 2 && device(UD_GAME)->store == (BYTE)(s - m.store) && !s->loaded[U_LAYOUT] &&
          store(US_GAME, 0)->loaded[U_LAYOUT] == 2, "two pads have their own settings");
    set(s, U_LAYOUT, 1);
    check(stored(UR_MACHINE, G2, "RdcUsbPadLayout") == 1 && stored(UR_MACHINE, G1, "RdcUsbPadLayout") == 2 &&
          stored(UR_MACHINE, G2 "9", "RdcUsbPadLayout") == 1, "and a change is one pad's alone");
    /* The first one is unplugged: the other's keys come first now. */
    s->now[U_DEADZONE] = 500;
    old = m;
    strcpy(f.game_key.path[0], G2);
    strcpy(f.game_key.path[1], G2 "\\Own");
    f.game_key.count = 2;
    f.source[UF_GAMEPAD].lives = 0;
    look();
    ui_carry_over(&m, &old);
    check(devices(UD_GAME) == 1 && store(US_GAME, 0)->now[U_DEADZONE] == 500,
          "Look again keeps an edit with its pad; one without a joystick is there too");
}

static void shared_settings(void)
{
    struct ui_store *s;

    pc(5, 1, 0);
    f.images = UI_IMAGE_PS2 | UI_IMAGE_SMB | UI_IMAGE_HIDI;
    f.native64 = 1;
    key_add(UR_MACHINE, P2 PM);
    key_add(UR_MACHINE, SM PM);
    key_add(UR_MACHINE, I2 PM);
    put_number(UR_MACHINE, SM PM, "MouseSpeed", 150);
    put_number(UR_MACHINE, P2 PM, "MouseSpeed", 400);
    live_row(UF_SMB, 0x100, RDCH_LV_KIND_MOUSE, 0);
    look();
    s = store(US_MOUSE, PADSET_I2C);
    check(s && s->loaded[U_MSPEED] == 150, "the first driver that has the setting is shown");
    set(s, U_MSPEED, 200);
    check(stored(UR_MACHINE, SM PM, "MouseSpeed") == 200 && stored(UR_MACHINE, I2 PM, "MouseSpeed") == 200 &&
          stored(UR_MACHINE, P2 PM, "MouseSpeed") == 400, "2000 to 7: not the PS/2 filter, which leaves it to Windows");
    set(s, U_MINVERT, 1);
    check(stored(UR_MACHINE, P2 PM, "MouseInvertWheel") == 1, "the reversed wheel is every driver's");
    s = store(US_START, 0);
    check(s && set(s, U_BYD, 1) == ERROR_SUCCESS && stored(UR_MACHINE, P2 PM, "Ps2Byd") == 1 &&
          stored(UR_MACHINE, SM PM, "Ps2Byd") == NONE, "a start-up value goes to its driver alone");
    check(s && set(s, U_FASTTIMER, 0) == ERROR_SUCCESS && stored(UR_MACHINE64, RDC, "HelperTimer") == 0,
          "64-bit Windows: the status program's value is in its own view");
    fail_at = 2;
    check(set(s, U_WHEELMODE, 2) != ERROR_SUCCESS, "a failing second driver is told");
}

static void touch_and_serial(void)
{
    struct ui_store *s;
    DWORD port, controller, baud;
    char text[64];

    pc(6, 1, 0);
    row(UF_SERIAL, 1, RDCH_ST_KIND_SCREEN)->fit_required = 1;
    f.native64 = 1;
    put_text(UR_MACHINE64, RDC "\\Serial" PM, "SerialTouch", "com3  19200 PENMOUNT");
    look();
    s = store(US_SERIAL, 0);
    check(s && s->loaded[U_PORT] == 3 && s->loaded[U_BAUD] == 19200 && s->loaded[U_CONTROLLER] == 3,
          "the serial port's text is read in its parts");
    s->now[U_PORT] = 4;
    s->now[U_BAUD] = 0;
    s->now[U_CONTROLLER] = 0;
    check(ui_store_save(&fake, &p, &m, s, U_PORT) == ERROR_SUCCESS &&
          !strcmp(stored_text(UR_MACHINE64, RDC "\\Serial" PM, "SerialTouch"), "COM4 auto"),
          "and written as one");
    s = store(US_TOUCH, UP_SERIAL);
    check(s && s->serial_only && device(UD_SCREEN)->serial && device(UD_SCREEN)->needs_calibration,
          "a serial screen that needs its calibration");
    check(ui_serial_read("COM2", &port, &controller, &baud) && port == 2 && !controller && !baud,
          "a port alone is enough");
    check(!ui_serial_read("COM2 9600 mouse", &port, &controller, &baud) && !port &&
          !ui_serial_read("COM300", &port, &controller, &baud) &&
          !ui_serial_read("COM1 1152000", &port, &controller, &baud) &&
          !ui_serial_read("off", &port, &controller, &baud), "what the drivers do not take is no port");
    ui_serial_write(text, 0, 3, 9600);
    check(!strcmp(text, "off"), "no screen is off");
    ui_serial_write(text, 12, 1, 9600);
    check(!strcmp(text, "COM12 9600 elo"), "port, rate and controller");

    /* 95, 98 and Me: an I2C and a serial screen share one store. */
    pc(4, 0, 1);
    row(UF_VXD, 3, RDCH_ST_KIND_SCREEN)->cal_valid = 1;
    row(UF_VXD, UF_VXD_SERIAL, RDCH_ST_KIND_SCREEN);
    row(UF_VXD, 3, RDCH_ST_KIND_PEN);
    look();
    s = store(US_TOUCH, UP_RDCHID);
    check(s && !s->serial_only && s->calibrated && devices(UD_SCREEN) == 2 && devices(UD_PEN) == 1 &&
          m.device[1].serial && !m.device[0].serial, "9x: an I2C and a serial screen in one store");
}

static void user(void)
{
    struct ui_store *s;

    pc(4, 10, 1);
    f.source[UF_VXD].there = 1;
    put_ini("Lines", "40");
    put_ini("AutoScroll", "0");
    put_ini("AutoScrollSpeed", "5");
    put_number(UR_USER, RDC, "QuickSaveKey", 3);
    look();
    s = store(US_USER, 0);
    check(s && s->loaded[U_WLINES] == 20 && s->loaded[U_MIDDLE] == 0 && s->loaded[U_ASSPEED] == 10 &&
          s->loaded[U_XBUTTONS] == 1, "9x: WIN.INI as RDCWHL.EXE takes it");
    check(s && !strncmp(s->text_loaded[UT_NOAUTO], "Internet Explorer_Server,", 25),
          "9x: the window classes left out when WIN.INI names none");
    check(s && s->loaded[U_QUICKKEY] == 3, "9x: the quick-save key is in the registry");
    set(s, U_WLINES, 7);
    set(s, U_WINVERT, 1);
    strcpy(s->text_now[UT_NOAUTO], "EXCEL7");
    ui_store_save(&fake, &p, &m, s, UI_FAULT_TEXT + UT_NOAUTO);
    check(get_ini("Lines") && !strcmp(get_ini("Lines"), "7") && !strcmp(get_ini("Invert"), "1") &&
          !strcmp(get_ini("NoAutoScroll"), "EXCEL7"), "9x: written to WIN.INI");
    check(stored(UR_USER, RDC, "WheelLines") == NONE, "98: one reader of the lines");
    check(m.device[0].helper_only, "the wheel's pages are there without a mouse of ours");

    pc(4, 0, 1);
    f.source[UF_VXD].there = 1;
    look();
    s = store(US_USER, 0);
    set(s, U_WLINES, 9);
    check(!strcmp(get_ini("Lines"), "9") && stored(UR_USER, RDC, "WheelLines") == 9, "95: two readers");
    set(s, U_WLINES, 35);
    look();
    s = store(US_USER, 0);
    check(s->loaded[U_WLINES] == 35 && !s->differs[U_WLINES] && !strcmp(get_ini("Lines"), "20"),
          "95: more lines than RDCWHL.EXE can");
    check(ui_at(U_WLINES, &m, ui_position(U_WLINES, &m, 35)) == 35, "95: and the slider reaches them");
    put_ini("Lines", "3");
    look();
    s = store(US_USER, 0);
    check(s->loaded[U_WLINES] == 3 && s->differs[U_WLINES], "95: the two readers have different lines");
    set(s, U_WTARGET, 1);
    check(stored(UR_USER, RDC, "WheelTarget") == 1 && !get_ini("WheelTarget"), "95: the target is the status program's");

    pc(5, 1, 0);
    put_number(UR_USER, RDC, "MiddleButton", 2);
    put_text(UR_USER, RDC, "BackKeys", "Ctrl+Z");
    look();
    s = store(US_USER, 0);
    check(s && s->loaded[U_MIDDLE] == 2 && !strcmp(s->text_loaded[UT_BACK], "Ctrl+Z") &&
          !strcmp(s->text_loaded[UT_FORWARD], "Alt+Right") && !s->text_loaded[UT_NOAUTO][0],
          "NT: the user's key");
    strcpy(s->text_now[UT_FORWARD], "Alt+F4");
    ui_store_save(&fake, &p, &m, s, UI_FAULT_TEXT + UT_FORWARD);
    check(!strcmp(stored_text(UR_USER, RDC, "ForwardKeys"), "Alt+F4") && !ini_count, "NT: no WIN.INI");
    {
        char wide[200];

        memset(wide, ' ', 128);
        strcpy(wide + 128, "Ctrl+Left");
        put_text(UR_USER, RDC, "BackKeys", wide);
        look();
        check(!strcmp(store(US_USER, 0)->text_loaded[UT_BACK], "Alt+Left"),
              "keys too long for the status program are not taken here either");
    }
    f.foreign = 1;
    look();
    check(!devices(UD_MOUSE), "another user's program: no wheel page");
}

static void trial(void)
{
    struct ui_store *s;

    pc(4, 0, 0);
    f.images = UI_IMAGE_HIDI;
    row(UF_I2C, 1, RDCH_ST_KIND_SCREEN);
    put_number(UR_MACHINE, I2 PM, "TouchRotation", 270);
    look();
    s = store(US_TOUCH, UP_I2C);
    s->now[U_ROTATION] = 90;
    s->now[U_XMIN] = 500;
    check(s && ui_store_trial(&fake, &p, &m, s, 1), "the old direction is noted");
    set(s, U_ROTATION, 90);
    set(s, U_XMIN, 500);
    check(ui_store_recover(&fake, &p, &m, s) == 1 &&
          stored(UR_MACHINE, I2 PM, "TouchRotation") == 270 &&
          stored(UR_MACHINE, I2 PM, "TouchXMin") == NONE, "and comes back as it was, with what was not there");
    check(!named(UR_MACHINE, I2 PM, "SettingsTrial") && ui_store_recover(&fake, &p, &m, s) == 0,
          "once");
    ui_store_trial(&fake, &p, &m, s, 1);
    set(s, U_ROTATION, 90);
    check(ui_store_trial(&fake, &p, &m, s, 0) && ui_store_recover(&fake, &p, &m, s) == 0 &&
          stored(UR_MACHINE, I2 PM, "TouchRotation") == 90, "a direction that is kept stays");
    s->loaded[U_ROTATION] = 90;
    s->now[U_ROTATION] = 0;
    s->loaded[U_INVERTX] = 0;
    s->now[U_INVERTX] = 1;
    ui_store_trial(&fake, &p, &m, s, 1);
    set(s, U_ROTATION, 0);
    fail_at = 1;
    check(ui_store_recover(&fake, &p, &m, s) == -2, "half a new direction is one, also for the next start");
    set(s, U_INVERTX, 1);
    fail_at = 1;
    check(ui_store_recover(&fake, &p, &m, s) == -1 && named(UR_MACHINE, I2 PM, "SettingsTrial"),
          "one that cannot be put back stays noted");
    put(UR_MACHINE, I2 PM, "SettingsTrial", REG_BINARY, "abc", 3);
    writes = 0;
    check(ui_store_recover(&fake, &p, &m, s) == 0 && stored(UR_MACHINE, I2 PM, "TouchRotation") == 0 &&
          !named(UR_MACHINE, I2 PM, "SettingsTrial"), "a note this program did not write changes nothing");
    fail_at = 1;
    check(!ui_store_trial(&fake, &p, &m, s, 1), "a note that cannot be written is told");
    unreadable = "TouchXMax";
    check(!ui_store_trial(&fake, &p, &m, s, 1) && !named(UR_MACHINE, I2 PM, "SettingsTrial"),
          "nor is one made of what cannot be read");
    unreadable = NULL;
    ui_store_trial(&fake, &p, &m, s, 1);
    unreadable = "SettingsTrial";
    check(ui_store_recover(&fake, &p, &m, s) == -2 && ui_store_noted(&fake, &p, &m, s) == 2 &&
          named(UR_MACHINE, I2 PM, "SettingsTrial"), "one that cannot be read stays");
}

static void arranging(void)
{
    static struct ui_model old;
    struct ui_store *s;
    unsigned i;

    pc(4, 10, 1);
    row(UF_VXD, 1, RDCH_ST_KIND_PAD);
    row(UF_VXD, 1, RDCH_ST_KIND_STICK);
    f.source[UF_VXD].item[0].protocol = 7;
    f.source[UF_VXD].item[0].contacts = f.source[UF_VXD].item[0].width = RDCH_UNKNOWN;
    f.source[UF_VXD].item[0].x_max = RDCH_UNKNOWN;
    strcpy(f.source[UF_VXD].item[0].model, "IBM TrackPoint");
    f.source[UF_VXD].item[1].protocol = 4;
    f.source[UF_VXD].item[1].contacts = 5;
    f.source[UF_VXD].item[1].width = 1000;
    f.source[UF_VXD].item[1].height = 560;
    f.source[UF_VXD].item[1].x_max = 5112;
    f.source[UF_VXD].item[1].y_max = 4832;
    strcpy(f.source[UF_VXD].item[1].model, "Synaptics");
    f.source[UF_VXD].items = 2;
    strcpy(f.source[UF_VXD].release, "0.1.1.0");
    look();
    check(!strcmp(device(UD_PAD)->fact[0], "Synaptics, PS/2") &&
          !strcmp(device(UD_PAD)->fact[1], "Size 100 x 56 mm. X 0 to 5112, Y 0 to 4832. Up to 5 fingers.") &&
          !strcmp(device(UD_PAD)->fact[2], "Driver: RDCHID.VXD 0.1.1.0"), "what a pad's page says of it");
    check(!strcmp(device(UD_STICK)->fact[0], "IBM TrackPoint, PS/2") &&
          !strcmp(device(UD_STICK)->fact[1], "Driver: RDCHID.VXD 0.1.1.0"), "what is not known is not said");
    check(device(UD_STICK)->ibm, "without the Live call the TrackPoint settings are offered");
    check(m.device[m.devices - 1].kind == UD_GENERAL, "General is last");
    /* A stick behind the pad has no row of its own. */
    f.source[UF_VXD].item[0] = f.source[UF_VXD].item[1];
    f.source[UF_VXD].items = 1;
    look();
    check(!strcmp(device(UD_STICK)->fact[0], "Synaptics, PS/2") &&
          !strcmp(device(UD_STICK)->fact[1], "Driver: RDCHID.VXD 0.1.1.0"), "the pad's size is not said of its stick");

    s = store(US_PAD, PADSET_RDCHID);
    s->now[PADSET_TAP] = 0;
    s->waits[PADSET_SPEED] = UW_RESTART;
    s->ask = 1;
    put_number(UR_MACHINE, RDC, "TouchpadSpeed", 300);
    old = m;
    look();
    ui_carry_over(&m, &old);
    s = store(US_PAD, PADSET_RDCHID);
    check(s->now[PADSET_TAP] == 0 && s->loaded[PADSET_TAP] == 1 && s->now[PADSET_SPEED] == 300 && s->ask &&
          s->waits[PADSET_SPEED] == UW_RESTART, "Look again keeps what was not applied, and takes the rest anew");

    /* The level of the second of three drivers, changed and not applied. */
    {
        static const char *const names[] = { "rdcps2", "rdcsmb", "rdchidi", NULL };

        pc(4, 0, 0);
        f.images = 7;
        look();
        m.log_drivers = names;
        for (i = 0; i < 3; ++i) {
            m.log_name[i] = names[i];
            m.log_loaded[i] = m.log_now[i] = i;
        }
        s = store(US_USER, 0);
        s->now[U_LOGDRIVER] = s->loaded[U_LOGDRIVER] = 1;
        s->loaded[U_LOGLEVEL] = 1;
        s->now[U_LOGLEVEL] = 2;
        old = m;
        look();
        m.log_drivers = names;
        for (i = 0; i < 3; ++i) m.log_loaded[i] = m.log_now[i] = i;
        ui_carry_over(&m, &old);
        s = store(US_USER, 0);
        check(s->now[U_LOGDRIVER] == 1 && s->loaded[U_LOGLEVEL] == 1 && s->now[U_LOGLEVEL] == 2 &&
              m.log_now[0] == 0 && m.log_now[2] == 2, "Look again keeps each driver's log level apart");
        s->now[U_LOGLEVEL] = 1;
        check(!ui_changed(&m), "and makes no change of its own");
        check(devices(UD_MOUSE) == 1 && device(UD_MOUSE)->store != UI_NO_STORE,
              "drivers without the Live call: the mouse settings are offered");
    }

    /* More than fit: General keeps its place, nothing is written past the end. */
    pc(4, 10, 1);
    for (i = 0; i < 16; ++i) live_row(UF_VXD, 0x100 + i, RDCH_LV_KIND_MOUSE, 0);
    row(UF_VXD, 1, RDCH_ST_KIND_PAD);
    look();
    check(m.devices == UI_DEVICES && m.device[UI_DEVICES - 1].kind == UD_GENERAL, "a full list ends with General");
}

/* A store that has a field somewhere can load and save each: no field without
 * a key of its own, on any Windows. */
static void every_field(void)
{
    static const struct { BYTE major, minor, nine_x; } os[] = {
        { 3, 10, 0 }, { 3, 51, 0 }, { 4, 0, 0 }, { 5, 0, 0 }, { 5, 1, 0 }, { 6, 0, 0 }, { 6, 1, 0 },
        { 4, 0, 1 }, { 4, 10, 1 }, { 4, 90, 1 }
    };
    unsigned n, i, k;
    char what[100];

    for (n = 0; n < sizeof(os) / sizeof(os[0]); ++n) {
        pc(os[n].major, os[n].minor, os[n].nine_x);
        f.images = os[n].nine_x ? 0 : 15;
        for (i = os[n].nine_x ? UF_VXD : UF_PS2; i <= (os[n].nine_x ? UF_VXD : UF_I2C); ++i) {
            row(i, 1, RDCH_ST_KIND_PAD);
            row(i, 1, RDCH_ST_KIND_STICK);
            row(i, 1, RDCH_ST_KIND_SCREEN);
            live_row(i, 0x100, RDCH_LV_KIND_MOUSE, 0);
        }
        row(UF_TOUCH, 1, RDCH_ST_KIND_SCREEN);
        f.usb_pad = f.usb_touch = f.game_pad = 1;
        f.pad_key.count = f.touch_key.count = f.game_key.count = 1;
        strcpy(f.pad_key.path[0], "a");
        strcpy(f.touch_key.path[0], "b");
        strcpy(f.game_key.path[0], "c");
        strcpy(f.game_key.path[1], "c own");
        f.game_key.count = 2;
        f.game_key.over[1] = 1;
        key_add(UR_MACHINE, "a");
        key_add(UR_MACHINE, "c");
        look();
        check(!p.full, "every key finds its place");
        for (i = 0; i < m.stores; ++i)
            for (k = 0; k < U_FIELDS; ++k) {
                if (!ui_shown(&m, &m.store[i], k) || k == U_LOGDRIVER || k == U_LOGLEVEL) continue;
                value_count = ini_count = 0;
                m.store[i].now[k] = m.store[i].loaded[k] == ui_defs[k].low ? ui_defs[k].high : ui_defs[k].low;
                if (m.store[i].kind == US_SERIAL) {
                    m.store[i].now[U_PORT] = 5;
                    m.store[i].now[U_CONTROLLER] = 2;
                    m.store[i].now[U_BAUD] = 1200;
                }
                sprintf(what, "Windows %u.%u: store %u place %u field %s is written and read back", os[n].major,
                        os[n].minor, m.store[i].kind, m.store[i].place, ui_defs[k].name);
                if (ui_store_save(&fake, &p, &m, &m.store[i], k) != ERROR_SUCCESS) check(0, what);
                else {
                    DWORD wrote = m.store[i].now[k];

                    if (k == U_WLINES && os[n].nine_x && os[n].minor >= 10 && wrote > 20) wrote = 20;
                    ui_store_load(&fake, &p, &m, &m.store[i]);
                    check(m.store[i].loaded[k] == wrote, what);
                }
            }
    }
}

static void one_edge(void)
{
    struct ui_store *s;

    pc(4, 0, 0);
    row(UF_I2C, 1, RDCH_ST_KIND_SCREEN);
    f.images = UI_IMAGE_HIDI;
    put_number(UR_MACHINE, I2 PM, "TouchXMin", 500);
    put_number(UR_MACHINE, I2 PM, "TouchXMax", 500);
    look();
    s = store(US_TOUCH, UP_I2C);
    s->now[U_HOLD] = !s->loaded[U_HOLD];
    check(ui_fault(&m, s, NULL) == U_FIELDS, "an axis that was wrong before holds up nothing else");
    s->now[U_XMIN] = 400;
    check(ui_fault(&m, s, NULL) == U_FIELDS, "and can be mended");
    s->loaded[U_XMIN] = 400;
    s->now[U_XMIN] = 500;
    check(ui_fault(&m, s, NULL) == U_XMAX, "but not made");
}

int main(void)
{
    one_edge();
    nt_pads();
    out_of_range();
    vxd_pads();
    usb_keys();
    game();
    shared_settings();
    touch_and_serial();
    user();
    trial();
    arranging();
    every_field();
    printf("Settings window stores: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
