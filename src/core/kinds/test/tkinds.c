/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host cases for the Setup driver choice by device kind (record 0011
 * section 3.5). Each CHECK names the rule it proves; the planted faults
 * of altered.py must each fail one of them. */
#include <stdio.h>
#include <string.h>
#include "rdchkind.h"

static int failed, passed;
#define CHECK(c, name) do { if (c) passed++; else { failed++; \
    printf("FAIL %s (%s:%d)\n", name, __FILE__, __LINE__); } } while (0)

#define K(x) RK_BIT(RK_K_##x)
#define DEV (K(TOUCHPAD) | K(MOUSE) | K(KEYBOARD) | K(TOUCH) | K(GAMEPAD))
#define PROGS (K(SETTINGS) | K(STATUS))

static void init(struct rk_input *in, int family)
{
    memset(in, 0, sizeof(*in));
    in->family = family;
    in->detect[RK_R_SERIAL_TOUCH] = RK_UNDETECTABLE;
}

static int has(const struct rk_result *o, int family, const char *name)
{
    int i = rk_component_index(family, name);
    if (i < 0) {
        printf("no component %s in %s\n", name, rk_family_name(family));
        failed++;
        return 0;
    }
    return (o->comps & (1UL << i)) != 0;
}

static int sw(struct rk_input *in, const char *a)
{
    return rk_parse_switch(&in->sw, a);
}

/* The exclusion row of the family whose setting is text, applied or not. */
static int excl(const struct rk_result *o, int family, const char *text)
{
    unsigned i;
    const struct rk_excl *e;
    for (i = 0; (e = rk_excl_row(family, i)) != 0; i++)
        if (e->setting && !strcmp(e->setting, text))
            return (o->excl >> i) & 1;
    printf("no exclusion %s in %s\n", text, rk_family_name(family));
    failed++;
    return 0;
}

/* The same for the rows a reduced retry leaves as they are. */
static int left(const struct rk_result *o, int family, const char *text)
{
    struct rk_result r = *o;
    r.excl = o->excl_leave;
    return excl(&r, family, text);
}

static void t_switch_parser(void)
{
    struct rk_input in;
    init(&in, RK_F_NT_X86);
    CHECK(sw(&in, "/add:touch,GamePad") == RK_SW_OK, "switch-case-insensitive");
    CHECK(in.sw.add == (K(TOUCH) | K(GAMEPAD)), "switch-kinds");
    CHECK(sw(&in, "/ADD:MOUSE") == RK_E_REPEATED, "switch-repeated");
    CHECK(sw(&in, "/DROP:") == RK_E_EMPTY, "switch-empty");
    CHECK(sw(&in, "/DROP:MOUSE,,KEYBOARD") == RK_E_EMPTY, "switch-empty-element");
    CHECK(sw(&in, "/DROP:MOUSE,") == RK_E_EMPTY, "switch-trailing-comma");
    CHECK(sw(&in, "/DROP:PEN") == RK_E_UNKNOWN_KIND, "switch-unknown");
    CHECK(in.sw.bad_len == 3 && !strncmp(in.sw.bad, "PEN", 3), "switch-bad-token");
    CHECK(sw(&in, "/DROP:MOUSE,MOUSE") == RK_E_REPEATED, "switch-kind-twice");
    CHECK(sw(&in, "/DROP:ALL,MOUSE") == RK_E_REPEATED, "switch-all-with-kind");
    CHECK(sw(&in, "/usb") == RK_E_RETIRED, "switch-retired-usb");
    CHECK(sw(&in, "/NOI2C") == RK_E_RETIRED, "switch-retired-noi2c");
    CHECK(sw(&in, "/upgrade") == RK_SW_NOT_OURS, "switch-not-ours");
    CHECK(sw(&in, "/addx:MOUSE") == RK_SW_NOT_OURS, "switch-prefix-exact");
    CHECK(sw(&in, "/DROP:TOUCH") == RK_SW_OK, "switch-drop");
    CHECK(rk_switches_finish(&in.sw) == RK_E_BOTH, "switch-both-sides");
    init(&in, RK_F_NT_X86);
    CHECK(sw(&in, "/ADD:ALL") == RK_SW_OK && sw(&in, "/DROP:ALL") == RK_SW_OK &&
          rk_switches_finish(&in.sw) == RK_E_BOTH, "switch-all-both-sides");
}

/* 98 SE: unknown PS/2 pointer and a found USB touch screen. */
static void t_defaults_98se(void)
{
    struct rk_input in;
    struct rk_result o;
    init(&in, RK_F_98SE);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.detect[RK_R_SMB_PAD] = RK_POSSIBLE;
    in.detect[RK_R_USB_TOUCH] = RK_FOUND;
    rk_resolve(&in, &o);
    CHECK(o.status == RK_OK, "98se-ok");
    CHECK(o.ticked == (K(TOUCHPAD) | K(MOUSE) | K(TOUCH) | PROGS), "98se-detected-ticked");
    CHECK(o.state[RK_K_TOUCHPAD] == RK_ST_POSSIBLE && o.state[RK_K_TOUCH] == RK_ST_FOUND,
          "98se-states");
    CHECK(!(o.greyed & K(GAMEPAD)) && !(o.ticked & K(GAMEPAD)), "98se-gamepad-selectable");
    CHECK(has(&o, RK_F_98SE, "vxd") && has(&o, RK_F_98SE, "ps2-binding") &&
          has(&o, RK_F_98SE, "smbus-binding") && has(&o, RK_F_98SE, "usb-touch"),
          "98se-routes");
    CHECK(!has(&o, RK_F_98SE, "i2c-client") && !has(&o, RK_F_98SE, "i2c-bus"),
          "98se-no-i2c-without-evidence");
    CHECK(has(&o, RK_F_98SE, "rdcwhl"), "98se-wheel-follows");
    CHECK(has(&o, RK_F_98SE, "rdchmon-agent"), "98se-pad-policy-agent");
    CHECK((o.locked & K(SETTINGS)) != 0, "98se-settings-locked-by-touch");
    CHECK(o.rec_kinds == o.ticked && o.rec_declined == 0, "98se-record-pair");
}

/* Greyed rows and /ADD of them (3.5.6, 3.5.8). */
static void t_greyed(void)
{
    struct rk_input in;
    struct rk_result o;
    init(&in, RK_F_95);
    in.detect[RK_R_PS2_POINTER] = RK_FOUND;
    in.ident[RK_R_PS2_POINTER] = K(TOUCHPAD);
    in.detect[RK_R_I2C_DIGITIZER] = RK_UNDETECTABLE; /* 95: controller note */
    sw(&in, "/ADD:KEYBOARD,GAMEPAD,TOUCH");
    rk_resolve(&in, &o);
    CHECK(!(o.greyed & K(KEYBOARD)), "95-keyboard-offered");
    CHECK((o.ticked & K(GAMEPAD)) && has(&o, RK_F_95, "game-pads") &&
          (o.locked & K(SETTINGS)), "95-gamepad-route");
    CHECK(o.status == RK_OK, "95-add-greyed-result-unchanged");
    CHECK((o.ticked & K(TOUCH)) && has(&o, RK_F_95, "i2c-client"), "95-add-undetectable");
    CHECK(o.ticked & K(TOUCHPAD) && !(o.ticked & K(MOUSE)), "95-ident-pad");
    CHECK(o.state[RK_K_MOUSE] == RK_ST_NOT_FOUND, "95-ident-mouse-not-found");

    init(&in, RK_F_DOS);
    rk_resolve(&in, &o);
    CHECK((o.greyed & (K(GAMEPAD) | K(STATUS))) == K(GAMEPAD), "dos-greyed-rows");
    CHECK(!(o.greyed & K(TOUCH)), "dos-touch-serial-selectable");
    CHECK(o.state[RK_K_TOUCH] == RK_ST_UNDETECTABLE && !(o.ticked & K(TOUCH)),
          "dos-undetectable-unticked");
    CHECK(o.status == RK_NOTHING, "dos-nothing-first-install");

    /* I2C keyboards are served on Windows alone, not on DOS. An I2C bus with a
     * device that could be one changes nothing elsewhere. */
    {
        int f;
        for (f = 0; f < RK_FAMILY_COUNT; f++) {
            int served = f != RK_F_DOS;
            init(&in, f);
            in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
            in.detect[RK_R_I2C_KEYBOARD] = RK_FOUND;
            sw(&in, "/ADD:KEYBOARD");
            rk_resolve(&in, &o);
            CHECK(served ? (o.ticked & K(KEYBOARD)) && (o.roles & RK_BIT(RK_R_I2C_KEYBOARD)) :
                       (o.greyed & o.skipped & K(KEYBOARD)) && !(o.roles & RK_BIT(RK_R_I2C_KEYBOARD)) &&
                           !strcmp(o.why[RK_K_KEYBOARD], "WHY_KBD_I2C"), "keyboard-needs-windows");
        }
    }

    /* A refused route greys the row with its reason when it is the only one. */
    init(&in, RK_F_NT34);
    in.route[RK_R_I2C_KEYBOARD] = RK_REFUSED;
    in.why[RK_R_I2C_KEYBOARD] = "WHY_KBD_NT31";
    sw(&in, "/ADD:KEYBOARD");
    rk_resolve(&in, &o);
    /* /ADD of a greyed row is skipped, not ticked (3.5.6, 3.5.8). */
    CHECK((o.skipped & K(KEYBOARD)) && !(o.ticked & K(KEYBOARD)) && !(o.requested & K(KEYBOARD)),
          "add-greyed-skipped");
    CHECK((o.greyed & K(KEYBOARD)) && !strcmp(o.why[RK_K_KEYBOARD], "WHY_KBD_NT31"),
          "nt31-keyboard-refused");
    CHECK(!(o.greyed & K(GAMEPAD)) && !(o.ticked & K(GAMEPAD)), "nt34-gamepad-selectable");
    in.detect[RK_R_USB_PAD] = RK_FOUND;
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_NT34, "rdcupad"), "nt34-gamepad-route");
    init(&in, RK_F_98FE);
    in.detect[RK_R_USB_PAD] = RK_FOUND;
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_98FE, "game-pads") && (o.locked & K(SETTINGS)), "98fe-gamepad-route");
}

/* Prerequisites and Q87 (3.5.6). */
static void t_prerequisite(void)
{
    struct rk_input in;
    struct rk_result o;
    init(&in, RK_F_NT34);
    in.route[RK_R_USB_TOUCH] = RK_MISSING;
    in.route[RK_R_SERIAL_TOUCH] = RK_REFUSED;
    in.route[RK_R_I2C_DIGITIZER] = RK_ABSENT;
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    rk_resolve(&in, &o);
    CHECK(!(o.greyed & K(TOUCH)) && o.state[RK_K_TOUCH] == RK_ST_MISSING,
          "nt34-touch-missing-selectable");
    CHECK(!(o.ticked & K(TOUCH)), "nt34-missing-not-default");
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    CHECK((o.missing & K(TOUCH)) && !has(&o, RK_F_NT34, "rdctouch"), "nt34-q87-pending");
    CHECK(o.rec_kinds & K(TOUCH), "nt34-q87-kept-in-record");
    CHECK(!(o.locked & K(SETTINGS)), "nt34-no-lock-without-route");
}

/* The PS/2 one-device rule and its exclusion (3.5.4, 3.5.5). */
static void t_ps2(void)
{
    struct rk_input in;
    struct rk_result o;
    init(&in, RK_F_NT_X86);
    in.detect[RK_R_PS2_POINTER] = RK_FOUND;
    in.ident[RK_R_PS2_POINTER] = K(TOUCHPAD);
    in.choice_given = 1;
    in.choice = K(MOUSE) | K(SETTINGS);
    rk_resolve(&in, &o);
    CHECK(!has(&o, RK_F_NT_X86, "rdcps2"), "ps2-pad-not-taken-for-mice");
    CHECK((o.idle & K(MOUSE)) && !has(&o, RK_F_NT_X86, "rdchidi"), "ps2-mouse-idle");
    CHECK(o.rec_declined & K(TOUCHPAD), "ps2-cleared-pad-declined");

    init(&in, RK_F_NT_X86);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    sw(&in, "/DROP:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_NT_X86, "rdcps2"), "ps2-kept-for-mice");
    CHECK(excl(&o, RK_F_NT_X86, "RDCPS2:Ps2Touchpad=0"), "ps2-pad-exclusion");
    CHECK(o.rec_declined == K(TOUCHPAD), "ps2-drop-declined");

    init(&in, RK_F_DOS);
    in.detect[RK_R_PS2_POINTER] = RK_FOUND;
    in.ident[RK_R_PS2_POINTER] = K(MOUSE);
    sw(&in, "/DROP:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_DOS, "ps2-port") && !excl(&o, RK_F_DOS, "RDCHDRV:/NOTP"),
          "dos-mouse-no-notp");
    init(&in, RK_F_DOS);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    sw(&in, "/DROP:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(excl(&o, RK_F_DOS, "RDCHDRV:/NOTP"), "dos-unknown-notp");
}

/* I2C sharing: exclusions, pinch and coupling notes (3.5.4). */
static void t_i2c_shared(void)
{
    struct rk_input in;
    struct rk_result o;
    init(&in, RK_F_NT_X86);
    in.detect[RK_R_I2C_POINTER] = RK_POSSIBLE;
    in.detect[RK_R_I2C_KEYBOARD] = RK_POSSIBLE;
    in.detect[RK_R_I2C_DIGITIZER] = RK_POSSIBLE;
    sw(&in, "/DROP:KEYBOARD,TOUCH");
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_NT_X86, "rdchidi") && has(&o, RK_F_NT_X86, "rdchidm") &&
          !has(&o, RK_F_NT_X86, "rdchidk"), "i2c-collections");
    CHECK(excl(&o, RK_F_NT_X86, "RDCHIDI:DisableKeyboard=1"), "i2c-keyboard-exclusion");
    CHECK(excl(&o, RK_F_NT_X86, "RDCHIDI:TouchEnable=0"), "i2c-touch-exclusion");
    CHECK(!(o.coupled & K(KEYBOARD)), "i2c-no-note-with-setting");
    in.pinch_keyboard = 1;
    rk_resolve(&in, &o);
    CHECK(!excl(&o, RK_F_NT_X86, "RDCHIDI:DisableKeyboard=1") && (o.coupled & K(KEYBOARD)),
          "i2c-pinch-keeps-keyboard");

    init(&in, RK_F_98SE);
    in.detect[RK_R_I2C_POINTER] = RK_POSSIBLE;
    in.detect[RK_R_I2C_DIGITIZER] = RK_POSSIBLE;
    sw(&in, "/DROP:MOUSE");
    rk_resolve(&in, &o);
    CHECK((o.coupled & K(MOUSE)) && has(&o, RK_F_98SE, "i2c-client"), "9x-mouse-coupled");
    CHECK(has(&o, RK_F_98SE, "i2c-bus"), "9x-i2c-bus-planned");
}

/* Shared components once, and a later run that clears a kind (3.5.9). */
static void t_later_runs(void)
{
    struct rk_input in;
    struct rk_result o;
    int f = RK_F_98SE;
    init(&in, f);
    in.record = 1;
    in.record_has_kinds = 1;
    in.rec_kinds = K(TOUCHPAD) | K(TOUCH) | PROGS;
    in.rec_live[RK_R_PS2_POINTER] = K(TOUCHPAD);
    in.rec_live[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.detect[RK_R_PS2_POINTER] = RK_FOUND;
    in.ident[RK_R_PS2_POINTER] = K(TOUCHPAD);
    rk_resolve(&in, &o);
    CHECK(o.ticked == in.rec_kinds, "later-recorded-ticks");
    CHECK(has(&o, f, "serial-touch") && !has(&o, f, "usb-touch"),
          "later-recorded-route-only");
    sw(&in, "/DROP:TOUCH");
    rk_resolve(&in, &o);
    CHECK(!has(&o, f, "serial-touch") && has(&o, f, "vxd") && has(&o, f, "mouse-driver"),
          "later-drop-keeps-shared");
    CHECK(!(o.locked & K(SETTINGS)), "later-drop-unlocks-settings");
    CHECK(o.rec_declined == K(TOUCH), "later-drop-declined");

    /* Found now but declined earlier: stays clear; not declined: ticked. */
    init(&in, f);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | PROGS;
    in.rec_declined = K(GAMEPAD);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.detect[RK_R_USB_PAD] = RK_FOUND;
    in.detect[RK_R_USB_TOUCH] = RK_FOUND;
    rk_resolve(&in, &o);
    CHECK(!(o.ticked & K(GAMEPAD)) && (o.rec_declined & K(GAMEPAD)), "later-declined-stays");
    CHECK(o.ticked & K(TOUCH), "later-new-found-ticked");
    CHECK(o.ticked & K(MOUSE), "later-possible-ticked");
    in.upgrade = 1;
    rk_resolve(&in, &o);
    CHECK(o.ticked == (K(TOUCHPAD) | PROGS), "upgrade-keeps-record");
    CHECK((o.new_found & (K(TOUCH) | K(GAMEPAD) | K(MOUSE))) == (K(TOUCH) | K(GAMEPAD) | K(MOUSE)),
          "upgrade-lists-found");
    in.upgrade = 0;
    sw(&in, "/ADD:GAMEPAD");
    rk_resolve(&in, &o);
    CHECK((o.ticked & K(GAMEPAD)) && !(o.rec_declined & K(GAMEPAD)), "later-add-undeclines");
    CHECK(o.locked & K(SETTINGS), "9x-usb-locks-settings");

    /* Clearing every row. */
    init(&in, RK_F_NT_X86);
    in.record = 1;
    in.rec_kinds = K(MOUSE);
    sw(&in, "/DROP:ALL");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_REMOVE_ALL && !o.ticked, "later-all-off-removes");
    init(&in, RK_F_DOS);
    in.record = 1;
    in.rec_kinds = K(MOUSE);
    sw(&in, "/DROP:ALL");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_DOS_ALL_OFF, "dos-all-off-refused");

    /* A recorded kind greyed now is held, not removed. */
    init(&in, RK_F_NT34);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(KEYBOARD);
    in.route[RK_R_I2C_KEYBOARD] = RK_REFUSED;
    rk_resolve(&in, &o);
    CHECK(!o.missing && (o.rec_kinds & K(KEYBOARD)), "later-greyed-request");
    in.rec_owned[RK_R_I2C_KEYBOARD] = K(KEYBOARD);
    rk_resolve(&in, &o);
    CHECK((o.missing & K(KEYBOARD)) && (o.rec_kinds & K(KEYBOARD)), "later-greyed-held");
}

/* Switch order and ALL (3.5.8), locks against /DROP (3.5.3). */
static void t_switch_rules(void)
{
    struct rk_input in;
    struct rk_result o;
    init(&in, RK_F_NT_X86);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    sw(&in, "/DROP:ALL");
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    CHECK((o.ticked & DEV) == K(TOUCH), "drop-all-add-named");
    CHECK(o.ticked & K(SETTINGS), "touch-lock-overrides-drop-all");
    CHECK(o.status == RK_OK, "drop-all-lock-no-error");
    CHECK(has(&o, RK_F_NT_X86, "rdctser") && has(&o, RK_F_NT_X86, "rdctouch") &&
          !has(&o, RK_F_NT_X86, "rdchidi"), "touch-no-evidence-plug-routes");
    CHECK(has(&o, RK_F_NT_X86, "rdchmon-agent") && has(&o, RK_F_NT_X86, "machine-store"),
          "nt-serial-needs-agent");
    CHECK(!has(&o, RK_F_NT_X86, "status-view") && has(&o, RK_F_NT_X86, "rdchmon"),
          "status-cleared-agent-stays");

    init(&in, RK_F_NT_X86);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    sw(&in, "/ADD:ALL");
    sw(&in, "/DROP:STATUS");
    rk_resolve(&in, &o);
    CHECK(o.ticked == ((DEV | PROGS) & ~K(STATUS)), "add-all-drop-named");

    init(&in, RK_F_NT_X86);
    in.detect[RK_R_USB_TOUCH] = RK_FOUND;
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_LOCKED_DROP, "drop-locked-refused");

    init(&in, RK_F_NT_X86);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.choice_given = 1;
    in.choice = K(MOUSE);
    rk_resolve(&in, &o);
    CHECK(o.ticked == K(MOUSE) && (o.rec_declined & K(TOUCHPAD)), "choice-final");
    CHECK(!(o.rec_declined & K(KEYBOARD)), "choice-untouched-not-declined");
    CHECK(has(&o, RK_F_NT_X86, "rdchmon-agent") && !has(&o, RK_F_NT_X86, "settings-client"),
          "nt-wheel-agent-without-programs");
}

/* Legacy records (3.5.9) and table invariants. */
static void t_legacy_and_table(void)
{
    int f, k;
    unsigned i;
    unsigned live[RK_ROLE_COUNT];
    memset(live, 0, sizeof(live));
    CHECK(rk_legacy_kinds(live) == 0, "legacy-nothing");
    live[RK_R_PS2_POINTER] = live[RK_R_WHEEL] = K(TOUCHPAD) | K(MOUSE);
    CHECK(rk_legacy_kinds(live) ==
          (K(TOUCHPAD) | K(MOUSE)), "legacy-ps2-binding");
    live[RK_R_PS2_POINTER] = 0;
    CHECK(rk_legacy_kinds(live) == 0, "legacy-wheel-alone");
    live[RK_R_PS2_POINTER] = K(MOUSE);          /* /NOTP in effect */
    live[RK_R_I2C_POINTER] = K(TOUCHPAD);
    CHECK(rk_legacy_kinds(live) == (K(TOUCHPAD) | K(MOUSE)), "legacy-notp-keeps-i2c-pad");
    memset(live, 0, sizeof(live));
    live[RK_R_I2C_KEYBOARD] = ~0u;
    CHECK(rk_legacy_kinds(live) == K(KEYBOARD), "legacy-keyboard-only");
    for (f = 0; f < RK_FAMILY_COUNT; f++) {
        for (i = 0; i < rk_component_count(f); i++)
            CHECK(rk_component_index(f, rk_component_name(f, i)) == (int)i, "table-unique-components");
        for (k = 0; k < RK_KIND_COUNT; k++)
            CHECK(rk_kind_roles(k) != 0, "table-kind-roles");
    }
    CHECK(!strcmp(rk_kind_token(RK_K_TOUCHPAD), "TOUCHPAD") &&
          !strcmp(rk_kind_token(RK_K_STATUS), "STATUS"), "table-tokens");
}

/* Per-route pending, several kinds on one bus, follow-only
 * availability, runtime absence reasons, greyed drops, unmet locks. */
static void t_routes(void)
{
    struct rk_input in;
    struct rk_result o;

    /* NT 4.0 without rdc-winwdm: serial usable, USB waits (result 4). */
    init(&in, RK_F_NT34);
    in.route[RK_R_USB_TOUCH] = RK_MISSING;
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_NT34, "rdctser") && (o.pending & RK_BIT(RK_R_USB_TOUCH)) &&
          (o.missing & K(TOUCH)), "mixed-serial-usb-pending");

    /* A pad and a mouse on separate I2C parents. */
    init(&in, RK_F_NT_X86);
    in.detect[RK_R_I2C_POINTER] = RK_FOUND;
    in.ident[RK_R_I2C_POINTER] = K(TOUCHPAD) | K(MOUSE);
    rk_resolve(&in, &o);
    CHECK(o.state[RK_K_TOUCHPAD] == RK_ST_FOUND && o.state[RK_K_MOUSE] == RK_ST_FOUND,
          "i2c-two-kinds-found");

    /* Every driver route refused: the wheel alone does not keep Mice selectable. */
    init(&in, RK_F_NT_X86);
    in.route[RK_R_PS2_POINTER] = RK_REFUSED;
    in.route[RK_R_I2C_POINTER] = RK_REFUSED;
    in.why[RK_R_I2C_POINTER] = "WHY_X";
    rk_resolve(&in, &o);
    CHECK((o.greyed & K(MOUSE)) && o.why[RK_K_MOUSE] != 0, "follow-not-availability");

    /* A runtime absence carries a reason. */
    init(&in, RK_F_DOS);
    in.route[RK_R_STATUS] = RK_ABSENT;
    in.why[RK_R_STATUS] = "WHY_STATUS_DOS";
    rk_resolve(&in, &o);
    CHECK((o.greyed & K(STATUS)) && o.why[RK_K_STATUS] &&
          !strcmp(o.why[RK_K_STATUS], "WHY_STATUS_DOS"), "runtime-absent-reason");

    /* A named drop of a greyed recorded kind is declined, not held. */
    init(&in, RK_F_NT34);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(KEYBOARD);
    in.route[RK_R_I2C_KEYBOARD] = RK_REFUSED;
    sw(&in, "/DROP:KEYBOARD");
    rk_resolve(&in, &o);
    CHECK(!(o.rec_kinds & K(KEYBOARD)) && (o.rec_declined & K(KEYBOARD)), "greyed-drop-declined");

    /* 9x USB with Settings unavailable: the USB route waits instead of
     * bypassing the lock. */
    init(&in, RK_F_98SE);
    in.detect[RK_R_USB_PAD] = RK_FOUND;
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    rk_resolve(&in, &o);
    CHECK(!has(&o, RK_F_98SE, "game-pads") && (o.pending & RK_BIT(RK_R_USB_PAD)) &&
          (o.missing & K(GAMEPAD)), "unmet-lock-blocks-route");

    /* A recorded PS/2 route for the other kind does not hide the I2C fallback. */
    init(&in, RK_F_NT_X86);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD);
    in.rec_live[RK_R_PS2_POINTER] = K(TOUCHPAD) | K(MOUSE);
    in.detect[RK_R_PS2_POINTER] = RK_FOUND;
    in.ident[RK_R_PS2_POINTER] = K(TOUCHPAD);
    in.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
    sw(&in, "/ADD:MOUSE");
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_NT_X86, "rdchidm"), "single-filter-before-known");

    /* Coupling notes follow the route on the kept driver. */
    init(&in, RK_F_98SE);
    in.detect[RK_R_I2C_DIGITIZER] = RK_FOUND;
    in.detect[RK_R_PS2_POINTER] = RK_FOUND;
    in.ident[RK_R_PS2_POINTER] = K(TOUCHPAD);
    sw(&in, "/DROP:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_98SE, "i2c-client") && !(o.coupled & K(TOUCHPAD)), "coupling-per-route");
    in.detect[RK_R_I2C_POINTER] = RK_POSSIBLE;
    rk_resolve(&in, &o);
    CHECK((o.coupled & K(TOUCHPAD)) != 0, "coupling-same-route");
}

/* Targets not selected on the DOS line keep the shared parts and their
 * options; a reduced retry leaves the record alone; held kinds never
 * appear on both sides of the record pair. */
static void t_kept_masked(void)
{
    struct rk_input in;
    struct rk_result o;
    int f = RK_F_DOS;
    unsigned long port = 1UL << rk_component_index(f, "ps2-port");

    init(&in, f);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(TOUCH) | K(SETTINGS);
    in.rec_live[RK_R_PS2_POINTER] = K(TOUCHPAD);
    in.rec_live[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.keep_routes[RK_R_PS2_POINTER] = K(TOUCHPAD);
    sw(&in, "/DROP:TOUCHPAD,MOUSE");
    rk_resolve(&in, &o);
    CHECK(!(o.comps & port) && (o.keep & port), "keep-shared-port");
    in.sw.drop = K(TOUCHPAD);
    in.rec_kinds |= K(MOUSE);
    rk_resolve(&in, &o);
    CHECK((o.comps & port) && !excl(&o, f, "RDCHDRV:/NOTP"), "keep-kind-no-exclusion");
    in.keep_routes[RK_R_PS2_POINTER] = 0;
    in.keep_routes[RK_R_I2C_POINTER] = K(TOUCHPAD);
    rk_resolve(&in, &o);
    CHECK(excl(&o, f, "RDCHDRV:/NOTP") &&
          (o.keep & (1UL << rk_component_index(f, "rdchi2c"))), "keep-i2c-pad-not-ps2");
    CHECK(o.still_used == K(TOUCHPAD) && !(o.missing & K(TOUCHPAD)) &&
          !(o.rec_kinds & K(TOUCHPAD)), "still-used-reported");
    in.keep_routes[RK_R_I2C_POINTER] = 0;
    rk_resolve(&in, &o);
    CHECK(excl(&o, f, "RDCHDRV:/NOTP") && o.keep == o.comps, "no-keep-exclusion");
    CHECK(!o.still_used, "still-used-only-others");
    init(&in, f);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.keep_routes[RK_R_SERIAL_TOUCH] = K(TOUCH);
    rk_resolve(&in, &o);
    CHECK(!has(&o, f, "rdcthlpw") &&
          (o.keep & (1UL << rk_component_index(f, "rdcthlpw"))), "keep-need");

    init(&in, RK_F_98SE);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(GAMEPAD) | PROGS;
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.rec_declined = K(MOUSE);
    in.detect[RK_R_USB_PAD] = RK_FOUND;
    in.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH) |
                    RK_BIT(RK_R_SETTINGS) | RK_BIT(RK_R_STATUS);
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_98SE, "ps2-binding") && !has(&o, RK_F_98SE, "game-pads") &&
          !has(&o, RK_F_98SE, "settings-client"), "mask-not-planned");
    CHECK(o.rec_kinds == in.rec_kinds && o.rec_declined == in.rec_declined &&
          !o.pending && !o.missing && !o.idle, "mask-record-kept");
    in.rec_live[RK_R_USB_PAD] = K(GAMEPAD);
    in.detect[RK_R_USB_TOUCH] = RK_FOUND;
    sw(&in, "/DROP:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(o.rec_kinds == in.rec_kinds && o.rec_declined == in.rec_declined &&
          o.ticked == in.rec_kinds, "mask-no-new-choice");
    CHECK(!has(&o, RK_F_98SE, "game-pads") &&
          (o.keep & (1UL << rk_component_index(RK_F_98SE, "game-pads"))), "mask-live-kept");
    in.route[RK_R_USB_PAD] = RK_MISSING;
    rk_resolve(&in, &o);
    CHECK(!o.pending, "mask-not-pending");

    init(&in, RK_F_NT34);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(KEYBOARD);
    in.route[RK_R_I2C_KEYBOARD] = RK_REFUSED;
    in.choice_given = 1;
    in.choice = K(TOUCHPAD);
    rk_resolve(&in, &o);
    CHECK((o.rec_kinds & K(KEYBOARD)) && !(o.rec_declined & K(KEYBOARD)), "held-not-declined");
    init(&in, RK_F_DOS);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    sw(&in, "/ADD:KEYBOARD");
    in.choice_given = 1;
    in.choice = K(TOUCHPAD);
    rk_resolve(&in, &o);
    CHECK(o.rec_declined == K(MOUSE), "greyed-add-not-declined");

    init(&in, RK_F_NT34);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(KEYBOARD);
    in.route[RK_R_I2C_KEYBOARD] = RK_REFUSED;
    sw(&in, "/DROP:ALL");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_REMOVE_ALL, "drop-all-drops-held");
}

/* Evidence per kind on one shared role, routes without a port, a program
 * that waits, held kinds, and one resolution per DOS-line target. */
static void t_evidence(void)
{
    struct rk_input in, tree, one_tree;
    struct rk_result o, t[2];
    int f = RK_F_NT_X86, d = RK_F_DOS;

    /* An identified I2C mouse beside an unidentified pointer parent. */
    init(&in, f);
    in.detect[RK_R_I2C_POINTER] = RK_FOUND;
    in.ident[RK_R_I2C_POINTER] = K(MOUSE);
    in.maybe[RK_R_I2C_POINTER] = K(TOUCHPAD) | K(MOUSE);
    rk_resolve(&in, &o);
    CHECK(o.state[RK_K_MOUSE] == RK_ST_FOUND && o.state[RK_K_TOUCHPAD] == RK_ST_POSSIBLE,
          "found-and-possible-on-one-role");

    /* A live I2C mouse is no record of a pad: the pad keeps its fallback. */
    init(&in, f);
    in.record = 1;
    in.rec_kinds = K(MOUSE);
    in.rec_live[RK_R_I2C_POINTER] = K(MOUSE);
    in.detect[RK_R_I2C_POINTER] = RK_NOT_FOUND;
    in.detect[RK_R_SMB_PAD] = RK_UNDETECTABLE;
    sw(&in, "/ADD:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(has(&o, f, "rdcsmb"), "live-mouse-not-pad-evidence");

    /* Serial touch without a configured port and no other route: the row is
     * greyed and its /ADD is skipped. */
    init(&in, d);
    in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
    in.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    sw(&in, "/ADD:TOUCH /DROP:SETTINGS");
    in.sw.add = K(TOUCH);
    in.sw.drop = K(SETTINGS);
    rk_resolve(&in, &o);
    CHECK((o.greyed & K(TOUCH)) && !(o.ticked & K(TOUCH)) && (o.skipped & K(TOUCH)) &&
          !strcmp(o.why[RK_K_TOUCH], "WHY_NO_PORT") && !has(&o, d, "serial-touch"), "no-port-greyed");
    CHECK(o.status == RK_OK && !(o.locked & K(SETTINGS)), "no-port-no-lock");

    /* Settings that misses a prerequisite does not satisfy a lock. */
    init(&in, d);
    in.route[RK_R_SETTINGS] = RK_MISSING;
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    CHECK(!has(&o, d, "serial-touch") && (o.pending & RK_BIT(RK_R_SERIAL_TOUCH)),
          "missing-program-blocks-route");

    /* A held greyed kind keeps its driver and gets no exclusion. */
    init(&in, f);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(KEYBOARD);
    in.rec_live[RK_R_I2C_POINTER] = K(TOUCHPAD);
    in.rec_live[RK_R_I2C_KEYBOARD] = K(KEYBOARD);
    in.route[RK_R_I2C_KEYBOARD] = RK_REFUSED;
    in.detect[RK_R_I2C_POINTER] = RK_FOUND;
    in.ident[RK_R_I2C_POINTER] = K(TOUCHPAD);
    rk_resolve(&in, &o);
    CHECK(has(&o, f, "rdchidi") && !excl(&o, f, "RDCHIDI:DisableKeyboard=1"), "held-no-exclusion");
    CHECK(!has(&o, f, "rdchidk") &&
          (o.keep & (1UL << rk_component_index(f, "rdchidk"))), "held-driver-kept");

    /* A dropped kind that was live on the kept driver keeps its note even
     * when the probe sees nothing now. */
    in.route[RK_R_I2C_KEYBOARD] = RK_USABLE;
    in.pinch_keyboard = 1;
    sw(&in, "/DROP:KEYBOARD");
    rk_resolve(&in, &o);
    CHECK((o.coupled & K(KEYBOARD)) != 0, "coupling-live-route");

    /* DOS 7: I2C usable for the DOS profile, refused for a Windows tree.
     * The rows come from the best route of any target; each target is then
     * resolved with the final ticks; the shared part is their union. */
    init(&in, d);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
    in.detect[RK_R_I2C_DIGITIZER] = RK_UNDETECTABLE;
    in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    rk_resolve(&tree, &t[0]);
    tree.route[RK_R_I2C_POINTER] = tree.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
    rk_resolve(&tree, &t[1]);
    CHECK(has(&t[0], d, "rdchi2c") && !has(&t[1], d, "rdchi2c") && has(&t[1], d, "win-binding"),
          "per-target-routes");
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(o.keep == (t[0].comps | t[1].comps), "per-target-union");

    /* The DOS profile has I2C but no Settings, the Windows tree Settings
     * but no I2C: no target can take I2C touch, so nothing keeps it. */
    init(&in, d);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.detect[RK_R_I2C_DIGITIZER] = RK_UNDETECTABLE;
    in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    CHECK(has(&o, d, "rdchi2c"), "best-state-rows");
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.route[RK_R_SETTINGS] = RK_REFUSED;
    rk_resolve(&tree, &t[0]);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
    rk_resolve(&tree, &t[1]);
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(o.keep == (t[0].comps | t[1].comps) &&
          !(o.keep & (1UL << rk_component_index(d, "rdchi2c"))), "no-unqualified-shared-route");
    CHECK((o.pending & RK_BIT(RK_R_I2C_DIGITIZER)) && !(o.roles & RK_BIT(RK_R_I2C_DIGITIZER)),
          "targets-pending");

    /* Every selected target refuses Settings: a new touch route waits, and
     * an old Settings program nobody holds is not kept by the lock. */
    init(&in, d);
    in.record = 1;
    in.rec_declined = 0;
    in.rec_kinds = K(MOUSE);
    in.installed = 1UL << rk_component_index(d, "rdchcfg");
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    in.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    rk_resolve(&tree, &t[0]);
    tree.route[RK_R_SERIAL_TOUCH] = RK_REFUSED;
    rk_resolve(&tree, &t[1]);
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK((o.locked & K(SETTINGS)) && o.lock_waits == K(SETTINGS) && o.missing == K(TOUCH) &&
          !(o.keep & in.installed), "targets-lock-holds-nothing");

    /* The split again with /DROP:SETTINGS: refused, because the DOS profile's
     * route waits for it, but never forced into the Windows tree. */
    init(&in, d);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.detect[RK_R_I2C_DIGITIZER] = RK_UNDETECTABLE;
    in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
    sw(&in, "/ADD:TOUCH");
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.route[RK_R_SETTINGS] = RK_REFUSED;
    rk_resolve(&tree, &t[0]);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
    rk_resolve(&tree, &t[1]);
    CHECK(!has(&t[1], d, "rdchcfg"), "requested-not-forced");
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(o.status == RK_LOCKED_DROP && (o.locked & K(SETTINGS)) && o.lock_waits == K(SETTINGS) &&
          o.why[RK_K_SETTINGS] && !(o.comps & (1UL << rk_component_index(d, "rdchcfg"))) &&
          !(o.rec_kinds & K(SETTINGS)) && (o.rec_kinds & K(TOUCH)), "targets-decide-locks");

    /* A pointer on I2C alone leaves the PS/2 port out. A PS/2 device in
     * sight hides the bus, until the caller gives the kind asked for as
     * possible there: then both are planned, for that kind only. */
    init(&in, d);
    in.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
    sw(&in, "/ADD:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(has(&o, d, "rdchid386") && has(&o, d, "plat-pair") && has(&o, d, "win-binding") &&
          !has(&o, d, "ps2-port"), "i2c-pointer-only");
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    rk_resolve(&in, &o);
    CHECK(has(&o, d, "ps2-port") && !has(&o, d, "rdchi2c"), "ps2-hides-i2c");
    in.detect[RK_R_I2C_POINTER] = RK_POSSIBLE;
    in.maybe[RK_R_I2C_POINTER] = K(TOUCHPAD);
    rk_resolve(&in, &o);
    CHECK(has(&o, d, "ps2-port") && has(&o, d, "rdchi2c") &&
          o.routes[RK_R_I2C_POINTER] == K(TOUCHPAD) &&
          o.routes[RK_R_PS2_POINTER] == (K(TOUCHPAD) | K(MOUSE)), "i2c-asked-beside-ps2");
    {
        struct rk_input later;
        init(&later, d);
        later.record = 1;
        later.rec_kinds = o.rec_kinds;
        memcpy(later.rec_owned, o.routes, sizeof(later.rec_owned));
        later.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
        later.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
        rk_resolve(&later, &o);
        CHECK(has(&o, d, "ps2-port") && has(&o, d, "rdchi2c"), "i2c-asked-kept");
    }

    /* /DROP:TOUCHPAD, then Touch pads ticked again in the menu: a tree that
     * refuses I2C now holds its pair, it does not hand it back. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(SETTINGS);
    in.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
    in.rec_owned[RK_R_I2C_POINTER] = K(TOUCHPAD);
    sw(&in, "/DROP:TOUCHPAD,SETTINGS");
    in.choice_given = 1;
    in.choice = K(TOUCHPAD) | K(SETTINGS);
    rk_resolve(&in, &o);
    tree = in;                      /* sw left in: the choice still rules */
    tree.choice = o.requested;
    tree.cleared = o.cleared;
    rk_resolve(&tree, &t[0]);
    tree.route[RK_R_PS2_POINTER] = RK_REFUSED;
    tree.route[RK_R_I2C_POINTER] = RK_REFUSED;
    rk_resolve(&tree, &t[1]);
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(t[1].routes[RK_R_I2C_POINTER] == K(TOUCHPAD) && (o.missing & K(TOUCHPAD)) &&
          !(o.rec_declined & K(TOUCHPAD)), "menu-reverses-drop");
    init(&in, d);
    sw(&in, "/ADD:TOUCH");
    sw(&in, "/DROP:SETTINGS");
    in.choice_given = 1;
    in.choice = K(TOUCH) | K(SETTINGS);
    rk_resolve(&in, &o);
    CHECK(o.status == RK_OK && (o.locked & K(SETTINGS)), "menu-reverses-locked-drop");

    /* A PS/2 pad pair held on a refused route, no live evidence: the pair
     * stays, so /NOTP may not be asked for. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD);
    in.rec_owned[RK_R_PS2_POINTER] = K(TOUCHPAD);
    in.route[RK_R_PS2_POINTER] = RK_REFUSED;
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.cleared = o.cleared;
    rk_resolve(&tree, &t[0]);
    t[1] = t[0];
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(o.routes[RK_R_PS2_POINTER] == K(TOUCHPAD) &&
          (o.keep & (1UL << rk_component_index(d, "ps2-port"))) &&
          !excl(&o, d, "RDCHDRV:/NOTP"), "held-pair-no-notp");

    /* The same pair held on one target and waiting on the other. */
    tree.route[RK_R_PS2_POINTER] = RK_MISSING;
    rk_resolve(&tree, &t[1]);
    rk_resolve(&in, &o);
    CHECK((o.pending & RK_BIT(RK_R_PS2_POINTER)) && o.routes[RK_R_PS2_POINTER] == K(TOUCHPAD) &&
          !excl(&o, d, "RDCHDRV:/NOTP"), "held-and-waiting-no-notp");

    /* I2C touch pad installed for the DOS profile alone: a tree that greys
     * it has nothing to hold and nothing to report. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD);
    in.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.cleared = o.cleared;
    tree.rec_owned[RK_R_I2C_POINTER] = K(TOUCHPAD);
    rk_resolve(&tree, &t[0]);
    tree.rec_owned[RK_R_I2C_POINTER] = 0;
    tree.route[RK_R_PS2_POINTER] = RK_REFUSED;
    tree.route[RK_R_I2C_POINTER] = RK_REFUSED;
    rk_resolve(&tree, &t[1]);
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(has(&t[0], d, "rdchi2c") && !t[1].missing && !o.missing &&
          o.rec_kinds == K(TOUCHPAD), "target-nothing-to-hold");

    /* Touch pads cleared earlier while the tree was not selected: the tree
     * kept its pair, Kinds= lost the kind. Asked for again on DOS 7, the
     * tree holds the pair and says so. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(SETTINGS);
    in.rec_declined = K(TOUCHPAD);
    in.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
    in.rec_owned[RK_R_I2C_POINTER] = K(TOUCHPAD);
    sw(&in, "/ADD:TOUCHPAD");
    one_tree = in;
    one_tree.route[RK_R_I2C_POINTER] = RK_REFUSED;
    one_tree.route[RK_R_PS2_POINTER] = RK_REFUSED;
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.cleared = o.cleared;
    tree.rec_owned[RK_R_I2C_POINTER] = 0;
    rk_resolve(&tree, &t[0]);
    tree.rec_owned[RK_R_I2C_POINTER] = K(TOUCHPAD);
    tree.route[RK_R_PS2_POINTER] = RK_REFUSED;
    tree.route[RK_R_I2C_POINTER] = RK_REFUSED;
    rk_resolve(&tree, &t[1]);
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(t[1].routes[RK_R_I2C_POINTER] == K(TOUCHPAD) && (t[1].missing & K(TOUCHPAD)) &&
          (o.missing & K(TOUCHPAD)) && (o.rec_kinds & K(TOUCHPAD)) &&
          !(o.rec_declined & K(TOUCHPAD)), "target-readd-held");

    /* The tree alone: the first call greys the row and skips the add, so
     * the record does not change. */
    in = one_tree;
    rk_resolve(&in, &o);
    CHECK((o.skipped & K(TOUCHPAD)) && !(o.requested & K(TOUCHPAD)), "skipped-add");
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.cleared = o.cleared;
    rk_resolve(&tree, &t[0]);
    in.targets = t;
    in.target_count = 1;
    rk_resolve(&in, &o);
    CHECK(!(o.rec_kinds & K(TOUCHPAD)) && (o.rec_declined & K(TOUCHPAD)), "skipped-add-not-recorded");

    /* Touch alone, I2C for the DOS profile only: the lock ticks Settings for
     * that target. Replaying the user's own ticks plans the same again. */
    {
        struct rk_result first[2];
        int pass;
        init(&in, d);
        in.detect[RK_R_I2C_DIGITIZER] = RK_UNDETECTABLE;
        in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
        in.choice_given = 1;
        in.choice = K(TOUCH);
        for (pass = 0; pass < 2; pass++) {
            in.targets = 0;
            in.target_count = 0;
            rk_resolve(&in, &o);
            tree = in;
            tree.choice = o.requested;
            rk_resolve(&tree, &t[0]);
            tree.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
            rk_resolve(&tree, &t[1]);
            in.targets = t;
            in.target_count = 2;
            rk_resolve(&in, &o);
            CHECK((o.ticked & K(SETTINGS)) && (o.locked & K(SETTINGS)) && has(&t[0], d, "rdchcfg") &&
                  !t[1].comps, "replay-lock-local");
            if (!pass)
                memcpy(first, t, sizeof(first));
            in.choice = o.requested;
        }
        CHECK(!memcmp(first, t, sizeof(first)), "replay-same-plan");

        /* Committed, then upgraded: the lock is found again for the DOS
         * profile alone. */
        CHECK(o.rec_kinds == K(TOUCH), "lock-tick-not-recorded");
        first[0] = t[0];
        in.choice_given = 0;
        in.choice = 0;
        in.targets = 0;
        in.target_count = 0;
        in.record = 1;
        in.upgrade = 1;
        in.rec_kinds = o.rec_kinds;
        memcpy(in.rec_owned, o.routes, sizeof(in.rec_owned));
        rk_resolve(&in, &o);
        tree = in;
        tree.choice_given = 1;
        tree.choice = o.requested;
        memcpy(tree.rec_owned, t[0].routes, sizeof(tree.rec_owned));
        rk_resolve(&tree, &t[0]);
        memcpy(tree.rec_owned, t[1].routes, sizeof(tree.rec_owned));
        tree.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
        rk_resolve(&tree, &t[1]);
        CHECK(t[0].comps == first[0].comps && !t[1].comps && !t[1].keep, "upgrade-lock-local");
    }

    /* A later run without the switch still names what other trees keep. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(MOUSE);
    in.rec_declined = K(TOUCHPAD);
    in.keep_routes[RK_R_PS2_POINTER] = K(TOUCHPAD) | K(MOUSE);
    rk_resolve(&in, &o);
    CHECK(o.still_used == K(TOUCHPAD), "still-used-later-run");
    sw(&in, "/ADD:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(!o.still_used, "still-used-reselected");

    /* Touch on an unselected tree needs Settings: the drop is refused and
     * the request stays, but nothing is planned for the selected tree. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(TOUCH) | K(SETTINGS);
    in.keep_routes[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.route[RK_R_SERIAL_TOUCH] = RK_REFUSED;
    in.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_LOCKED_DROP && (o.locked & K(SETTINGS)) && !has(&o, d, "rdchcfg") &&
          (o.ticked & K(SETTINGS)) && !(o.requested & K(SETTINGS)), "lock-on-unselected-target");
    memset(&in.sw, 0, sizeof(in.sw));
    in.choice_given = 1;
    in.choice = 0;
    rk_resolve(&in, &o);
    CHECK((o.rec_kinds & K(SETTINGS)) && !(o.requested & K(SETTINGS)) && !o.comps,
          "lock-on-unselected-target-kept");

    /* A migrated record without a Settings pair: the run that holds Touch
     * records one, so the next run, with this target not selected, keeps
     * the program. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(TOUCH);
    in.rec_live[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.installed = 1UL << rk_component_index(d, "rdchcfg");
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    rk_resolve(&in, &t[0]);
    CHECK((t[0].keep & in.installed) && !t[0].routes[RK_R_SETTINGS] &&
          t[0].lock_waits == K(SETTINGS), "component-makes-no-pair");
    in.rec_live[RK_R_SETTINGS] = K(SETTINGS);   /* verified for this target */
    rk_resolve(&in, &t[0]);
    CHECK((t[0].keep & in.installed) && t[0].routes[RK_R_SETTINGS] == K(SETTINGS),
          "held-program-pair");

    /* Two such targets, each with its own program: nothing waits. */
    t[1] = t[0];
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK((o.locked & K(SETTINGS)) && !o.lock_waits, "targets-no-invented-wait");

    /* The pair of an earlier run whose program is gone is not carried on. */
    in.targets = 0;
    in.target_count = 0;
    in.rec_live[RK_R_SETTINGS] = 0;
    in.rec_owned[RK_R_SETTINGS] = K(SETTINGS);
    rk_resolve(&in, &t[0]);
    CHECK(!t[0].routes[RK_R_SETTINGS] && t[0].lock_waits == K(SETTINGS), "old-program-pair-dropped");
    in.rec_live[RK_R_SETTINGS] = K(SETTINGS);
    rk_resolve(&in, &t[0]);
    init(&in, d);
    in.record = 1;
    in.rec_kinds = t[0].rec_kinds;
    in.installed = 1UL << rk_component_index(d, "rdchcfg");
    memcpy(in.keep_routes, t[0].routes, sizeof(in.keep_routes));
    rk_resolve(&in, &o);
    CHECK((o.keep & in.installed) != 0, "held-program-kept-next-run");

    /* I2C touch pad planned for the DOS profile, held on a tree that refuses
     * it: the run's result still names it. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD);
    in.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.cleared = o.cleared;
    rk_resolve(&tree, &t[0]);
    tree.route[RK_R_I2C_POINTER] = RK_REFUSED;
    tree.rec_owned[RK_R_I2C_POINTER] = K(TOUCHPAD);
    rk_resolve(&tree, &t[1]);
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(!t[0].missing && (t[1].missing & K(TOUCHPAD)) && (o.missing & K(TOUCHPAD)) &&
          !o.pending, "target-hold-reported");

    /* PS/2 mouse planned on a tree that holds its recorded I2C mouse. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(MOUSE);
    in.detect[RK_R_PS2_POINTER] = RK_FOUND;
    in.ident[RK_R_PS2_POINTER] = K(MOUSE);
    in.rec_owned[RK_R_I2C_POINTER] = K(MOUSE);
    in.route[RK_R_I2C_POINTER] = RK_REFUSED;
    in.choice_given = 1;
    in.choice = K(MOUSE);
    rk_resolve(&in, &t[0]);
    CHECK(has(&t[0], d, "ps2-port") && (t[0].missing & K(MOUSE)) && !t[0].pending &&
          t[0].routes[RK_R_I2C_POINTER] == K(MOUSE), "hold-beside-planned-reported");
    in.targets = t;
    in.target_count = 1;
    in.route[RK_R_I2C_POINTER] = RK_USABLE;
    rk_resolve(&in, &o);
    CHECK((o.missing & K(MOUSE)) && !o.pending, "target-sibling-hold-reported");

    /* A row cleared in the menu, on a tree that greys it: the same
     * handback as /DROP, not a hold. */
    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(TOUCH) | K(TOUCHPAD);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.detect[RK_R_I2C_DIGITIZER] = RK_UNDETECTABLE;
    in.rec_live[RK_R_I2C_DIGITIZER] = K(TOUCH);
    in.installed = 1UL << rk_component_index(d, "rdchi2c");
    in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
    in.choice_given = 1;
    in.choice = K(TOUCHPAD) | K(MOUSE);
    rk_resolve(&in, &o);
    tree = in;
    tree.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
    tree.choice = o.requested;
    tree.cleared = o.cleared;
    rk_resolve(&tree, &t[0]);
    CHECK((o.cleared & K(TOUCH)) && !(t[0].keep & in.installed) && !t[0].missing,
          "target-clear-not-held");
    tree.choice_given = 0;
    tree.cleared = 0;
    sw(&tree, "/DROP:TOUCH");
    rk_resolve(&tree, &t[1]);
    CHECK(t[0].keep == t[1].keep && t[0].rec_declined == t[1].rec_declined, "clear-equals-drop");

    /* The DOS profile's I2C pointer brings no Windows binding into a tree
     * that refuses I2C and has no other pointer. */
    init(&in, d);
    in.detect[RK_R_I2C_POINTER] = RK_UNDETECTABLE;
    sw(&in, "/ADD:MOUSE");
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    rk_resolve(&tree, &t[0]);
    tree.route[RK_R_I2C_POINTER] = RK_REFUSED;
    rk_resolve(&tree, &t[1]);
    CHECK(has(&t[0], d, "rdchi2c") && !has(&t[1], d, "win-binding") &&
          !(t[1].keep & (1UL << rk_component_index(d, "win-binding"))), "tree-own-parts");

    /* When one target can take the route, the lock holds in the last call. */
    init(&in, d);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    sw(&in, "/ADD:TOUCH");
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    tree = in;
    tree.choice_given = 1;
    tree.choice = o.requested;
    tree.cleared = o.cleared;
    rk_resolve(&tree, &t[1]);
    tree.route[RK_R_SETTINGS] = RK_REFUSED;
    rk_resolve(&tree, &t[0]);
    in.targets = t;
    in.target_count = 2;
    rk_resolve(&in, &o);
    CHECK(o.status == RK_LOCKED_DROP && (o.locked & K(SETTINGS)) && (o.ticked & K(SETTINGS)),
          "target-lock-held");
}

/* Planned roles are credited per kind; held bindings keep their
 * background parts; a reduced retry on an installation has no choice. */
static void t_per_kind(void)
{
    struct rk_input in;
    struct rk_result o;
    int d = RK_F_DOS;

    init(&in, RK_F_98SE);
    in.detect[RK_R_I2C_POINTER] = RK_FOUND;
    in.ident[RK_R_I2C_POINTER] = K(MOUSE);
    in.route[RK_R_USB_TOUCHPAD] = RK_ABSENT;
    sw(&in, "/ADD:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK((o.idle & K(TOUCHPAD)) && !(o.idle & K(MOUSE)) && !o.kind_roles[RK_K_TOUCHPAD],
          "idle-per-kind");
    CHECK(!has(&o, RK_F_98SE, "rdchmon-agent"), "need-per-kind");
    /* A USB touch pad can be plugged in later: a ticked kind gets its driver, and the
       device known as a mouse stays with Mice. */
    in.route[RK_R_USB_TOUCHPAD] = RK_USABLE;
    rk_resolve(&in, &o);
    CHECK(!(o.idle & K(TOUCHPAD)) && (o.kind_roles[RK_K_TOUCHPAD] & RK_BIT(RK_R_USB_TOUCHPAD)) &&
          !(o.kind_roles[RK_K_TOUCHPAD] & RK_BIT(RK_R_I2C_POINTER)) &&
          has(&o, RK_F_98SE, "usb-touchpad"), "touchpad-plugged-later");
    /* Mice cleared: nothing takes it. */
    sw(&in, "/DROP:MOUSE");
    rk_resolve(&in, &o);
    CHECK(!(o.roles & RK_BIT(RK_R_I2C_POINTER)) && has(&o, RK_F_98SE, "usb-touchpad"), "touchpad-leaves-known-mouse");
    /* A device that may be either is one the kind can serve. */
    in.ident[RK_R_I2C_POINTER] = 0;
    in.maybe[RK_R_I2C_POINTER] = K(TOUCHPAD) | K(MOUSE);
    in.detect[RK_R_I2C_POINTER] = RK_POSSIBLE;
    rk_resolve(&in, &o);
    CHECK((o.kind_roles[RK_K_TOUCHPAD] & RK_BIT(RK_R_I2C_POINTER)) && !has(&o, RK_F_98SE, "usb-touchpad"),
          "touchpad-unknown-pointer-first");

    init(&in, d);
    in.record = 1;
    in.rec_kinds = K(TOUCH);
    in.rec_live[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    rk_resolve(&in, &o);
    CHECK(!o.comps && (o.pending & RK_BIT(RK_R_SERIAL_TOUCH)) &&
          (o.keep & (1UL << rk_component_index(d, "serial-touch"))) &&
          (o.keep & (1UL << rk_component_index(d, "rdcthlpw"))), "held-need-kept");

    init(&in, RK_F_98SE);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | PROGS;
    in.rec_live[RK_R_PS2_POINTER] = K(TOUCHPAD);
    in.detect[RK_R_PS2_POINTER] = RK_POSSIBLE;
    in.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH);
    in.choice_given = 1;
    in.choice = 0;
    rk_resolve(&in, &o);
    CHECK(o.status == RK_OK && o.ticked == in.rec_kinds && has(&o, RK_F_98SE, "ps2-binding"),
          "mask-ignores-choice");

    /* A pad package installed with no pad connected stays. */
    in.choice_given = 0;
    in.rec_kinds |= K(GAMEPAD);
    in.installed = 1UL << rk_component_index(RK_F_98SE, "game-pads");
    rk_resolve(&in, &o);
    CHECK((o.keep & in.installed) && !has(&o, RK_F_98SE, "game-pads"), "mask-installed-package-kept");

    /* Game pads refused now and left out of the retry: no unfinished work. */
    {
        struct rk_input u;
        unsigned long pads = 1UL << rk_component_index(RK_F_98SE, "game-pads");
        init(&u, RK_F_98SE);
        u.record = 1;
        u.rec_kinds = K(MOUSE) | K(GAMEPAD);
        u.detect[RK_R_PS2_POINTER] = RK_FOUND;
        u.ident[RK_R_PS2_POINTER] = K(MOUSE);
        u.rec_owned[RK_R_USB_PAD] = K(GAMEPAD);
        u.installed = pads;
        u.route[RK_R_USB_PAD] = RK_REFUSED;
        u.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH) |
                       RK_BIT(RK_R_SETTINGS) | RK_BIT(RK_R_STATUS);
        rk_resolve(&u, &o);
        CHECK(o.status == RK_OK && !o.missing && !o.pending && has(&o, RK_F_98SE, "ps2-binding"),
              "mask-greyed-no-work");
        CHECK((o.keep & pads) && o.rec_kinds == u.rec_kinds &&
              o.routes[RK_R_USB_PAD] == K(GAMEPAD), "mask-greyed-kept");
        u.rec_kinds = K(GAMEPAD);
        u.detect[RK_R_PS2_POINTER] = RK_NOT_FOUND;
        rk_resolve(&u, &o);
        CHECK(o.status == RK_OK && (o.keep & pads), "mask-all-off-no-removal");
        u.rec_kinds = 0;                    /* a Q97-only installation */
        u.rec_owned[RK_R_USB_PAD] = 0;
        rk_resolve(&u, &o);
        CHECK(o.status == RK_OK && !o.ticked, "mask-empty-record");
        u.mask_roles = 0;
        rk_resolve(&u, &o);
        CHECK(o.status == RK_NOTHING, "empty-record-no-removal");
    }

    /* A refused SMBus pad beside a planned PS/2 pad is still held work. */
    {
        struct rk_input u;
        init(&u, RK_F_98SE);
        u.record = 1;
        u.rec_kinds = K(TOUCHPAD);
        u.detect[RK_R_PS2_POINTER] = RK_FOUND;
        u.ident[RK_R_PS2_POINTER] = K(TOUCHPAD);
        u.rec_owned[RK_R_SMB_PAD] = K(TOUCHPAD);
        u.route[RK_R_SMB_PAD] = RK_REFUSED;
        u.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH) |
                       RK_BIT(RK_R_SETTINGS) | RK_BIT(RK_R_STATUS);
        rk_resolve(&u, &o);
        CHECK(has(&o, RK_F_98SE, "ps2-binding") && o.missing == K(TOUCHPAD) &&
              o.rec_kinds == K(TOUCHPAD), "mask-other-hold-reported");

        /* Touch recorded for USB only, every touch route refused: the one
         * binding is masked, so nothing is unfinished. */
        u.rec_kinds = K(TOUCH);
        u.rec_owned[RK_R_SMB_PAD] = 0;
        u.rec_owned[RK_R_USB_TOUCH] = K(TOUCH);
        u.route[RK_R_USB_TOUCH] = RK_REFUSED;
        u.route[RK_R_SERIAL_TOUCH] = RK_REFUSED;
        u.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
        rk_resolve(&u, &o);
        CHECK(!o.missing && o.routes[RK_R_USB_TOUCH] == K(TOUCH) &&
              (o.keep & (1UL << rk_component_index(RK_F_98SE, "usb-touch"))), "mask-only-masked-hold");

        /* A serial route whose port is gone stays on a retry, reported, and
         * goes on the next full run. */
        u.rec_owned[RK_R_USB_TOUCH] = 0;
        u.rec_owned[RK_R_SERIAL_TOUCH] = K(TOUCH);
        u.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
        rk_resolve(&u, &o);
        CHECK(o.missing == K(TOUCH) && o.routes[RK_R_SERIAL_TOUCH] == K(TOUCH) &&
              !o.comps, "mask-gone-port-reported");
        u.mask_roles = 0;
        rk_resolve(&u, &o);
        CHECK(!o.routes[RK_R_SERIAL_TOUCH] &&
              !(o.keep & (1UL << rk_component_index(RK_F_98SE, "serial-touch"))), "full-run-takes-out-port");

        /* A PS/2 port recorded for pads that now has a mouse: the retry
         * keeps and reports the pair, the next full run drops it. */
        init(&u, RK_F_98SE);
        u.record = 1;
        u.rec_kinds = K(TOUCHPAD);
        u.rec_owned[RK_R_PS2_POINTER] = K(TOUCHPAD);
        u.detect[RK_R_PS2_POINTER] = RK_FOUND;
        u.ident[RK_R_PS2_POINTER] = K(MOUSE);
        u.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH);
        rk_resolve(&u, &o);
        CHECK(o.missing == K(TOUCHPAD) && o.routes[RK_R_PS2_POINTER] == K(TOUCHPAD),
              "mask-other-device-reported");
        u.mask_roles = 0;
        u.upgrade = 1;
        rk_resolve(&u, &o);
        CHECK(!o.missing && !o.routes[RK_R_PS2_POINTER], "full-run-drops-other-device");
    }

    /* 95: active serial touch, a dormant USB package. The retry records the
     * package's route again, so a later upgrade still has it. */
    {
        struct rk_input u;
        init(&u, RK_F_95);
        u.record = 1;
        u.rec_kinds = K(TOUCH) | PROGS;
        u.rec_live[RK_R_SERIAL_TOUCH] = u.rec_owned[RK_R_SERIAL_TOUCH] = K(TOUCH);
        u.rec_owned[RK_R_USB_TOUCH] = K(TOUCH);
        u.rec_owned[RK_R_SETTINGS] = u.rec_live[RK_R_SETTINGS] = K(SETTINGS);
        u.mask_roles = in.mask_roles | RK_BIT(RK_R_SETTINGS) | RK_BIT(RK_R_STATUS);
        rk_resolve(&u, &o);
        CHECK(o.routes[RK_R_USB_TOUCH] == K(TOUCH) && o.routes[RK_R_SERIAL_TOUCH] == K(TOUCH) &&
              o.routes[RK_R_SETTINGS] == K(SETTINGS), "mask-routes-kept");
        memcpy(u.rec_owned, o.routes, sizeof(u.rec_owned));
        u.mask_roles = 0;
        u.upgrade = 1;
        rk_resolve(&u, &o);
        CHECK(has(&o, RK_F_95, "usb-touch"), "package-after-retry");
    }

    /* An exclusion of a cleared kind stays in effect on such a retry. */
    in.rec_kinds = K(MOUSE) | K(GAMEPAD);
    in.rec_live[RK_R_PS2_POINTER] = K(MOUSE);
    rk_resolve(&in, &o);
    CHECK(!o.excl && left(&o, RK_F_98SE, "Options:/NOTP") && (o.keep & in.installed), "mask-exclusion-stays");

    /* Settings refused: only the route that would have been planned waits. */
    init(&in, d);
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    in.detect[RK_R_I2C_DIGITIZER] = RK_NOT_FOUND;
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    CHECK(o.pending == RK_BIT(RK_R_SERIAL_TOUCH), "blocked-pending-planned-only");
    CHECK((o.locked & K(SETTINGS)) && !(o.ticked & K(SETTINGS)) &&
          !(o.rec_kinds & K(SETTINGS)), "waiting-lock-stands");
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_LOCKED_DROP, "waiting-lock-refuses-drop");
    memset(&in.sw, 0, sizeof(in.sw));
    sw(&in, "/ADD:TOUCH");
    in.record = 1;
    in.rec_live[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.detect[RK_R_I2C_DIGITIZER] = RK_UNDETECTABLE;
    rk_resolve(&in, &o);
    CHECK(!o.roles, "blocked-no-fallback-route");

    /* NT 4.0: serial touch in effect, the USB package installed for a
     * device to come. An upgrade keeps both. */
    init(&in, RK_F_NT34);
    in.record = 1;
    in.upgrade = 1;
    in.rec_kinds = K(TOUCH) | K(SETTINGS);
    in.rec_live[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.rec_owned[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.rec_owned[RK_R_USB_TOUCH] = K(TOUCH);
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_NT34, "rdctser") && has(&o, RK_F_NT34, "rdctouch"), "upgrade-keeps-package");

    /* An SMBus pad and an I2C mouse; clearing Mice takes the I2C route out
     * although Touch pads could use it. */
    init(&in, RK_F_NT_X86);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(MOUSE);
    in.rec_live[RK_R_SMB_PAD] = in.rec_owned[RK_R_SMB_PAD] = K(TOUCHPAD);
    in.rec_live[RK_R_I2C_POINTER] = in.rec_owned[RK_R_I2C_POINTER] = K(MOUSE);
    in.detect[RK_R_SMB_PAD] = RK_FOUND;
    in.detect[RK_R_I2C_POINTER] = RK_FOUND;
    in.ident[RK_R_I2C_POINTER] = K(MOUSE);
    sw(&in, "/DROP:MOUSE");
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_NT_X86, "rdcsmb") &&
          !(o.keep & (1UL << rk_component_index(RK_F_NT_X86, "rdchidm"))), "route-of-another-kind");
    in.installed = ~0UL;
    in.route[RK_R_SMB_PAD] = RK_MISSING;
    rk_resolve(&in, &o);
    CHECK((o.keep & (1UL << rk_component_index(RK_F_NT_X86, "rdcsmb"))) &&
          !(o.keep & (1UL << rk_component_index(RK_F_NT_X86, "rdchidm"))) &&
          o.routes[RK_R_SMB_PAD] == K(TOUCHPAD) && !o.routes[RK_R_I2C_POINTER], "held-by-pair");

    /* A serial route installed earlier whose port is gone locks nothing. */
    init(&in, RK_F_NT34);
    in.record = 1;
    in.rec_kinds = K(TOUCH) | K(SETTINGS);
    in.rec_owned[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
    in.route[RK_R_USB_TOUCH] = RK_REFUSED;
    in.route[RK_R_I2C_DIGITIZER] = RK_REFUSED;
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_OK && (o.greyed & K(TOUCH)) && (o.rec_kinds & K(TOUCH)) &&
          !o.missing && !(o.locked & K(SETTINGS)), "gone-port-no-lock");
    in.installed = ~0UL;
    in.route[RK_R_USB_TOUCH] = RK_MISSING;
    memset(&in.sw, 0, sizeof(in.sw));
    rk_resolve(&in, &o);
    CHECK((o.pending & RK_BIT(RK_R_USB_TOUCH)) &&
          !(o.keep & (1UL << rk_component_index(RK_F_NT34, "rdctser"))), "gone-port-not-held");

    /* An identified I2C keyboard whose bus driver cannot be had yet: ticked
     * and pending, with or without the dialog. */
    {
        struct rk_input u;
        init(&u, RK_F_NT_X86);
        u.detect[RK_R_I2C_KEYBOARD] = RK_FOUND;
        u.ident[RK_R_I2C_KEYBOARD] = K(KEYBOARD);
        u.route[RK_R_I2C_KEYBOARD] = RK_MISSING;
        rk_resolve(&u, &o);
        CHECK((o.ticked & K(KEYBOARD)) && (o.missing & K(KEYBOARD)) &&
              o.pending == RK_BIT(RK_R_I2C_KEYBOARD) && o.status == RK_OK, "found-waits-ticked");
        CHECK(o.state[RK_K_KEYBOARD] == RK_ST_MISSING, "found-waits-state");
        u.choice_given = 1;
        u.choice = o.ticked;
        rk_resolve(&u, &o);
        CHECK(o.pending == RK_BIT(RK_R_I2C_KEYBOARD) && (o.rec_kinds & K(KEYBOARD)),
              "found-waits-dialog");
    }

    /* An identified PS/2 mouse whose route waits is no pending work of
     * Touch pads, alone or beside Mice. */
    {
        struct rk_input u;
        struct rk_result one;
        init(&u, RK_F_NT34);
        u.detect[RK_R_PS2_POINTER] = RK_FOUND;
        u.ident[RK_R_PS2_POINTER] = K(MOUSE);
        u.route[RK_R_PS2_POINTER] = RK_MISSING;
        u.route[RK_R_USB_TOUCHPAD] = RK_ABSENT;
        sw(&u, "/ADD:TOUCHPAD");
        sw(&u, "/DROP:MOUSE");
        rk_resolve(&u, &o);
        CHECK(!o.pending && !o.missing && (o.idle & K(TOUCHPAD)), "pending-other-kind");
        u.route[RK_R_USB_TOUCHPAD] = RK_USABLE;
        rk_resolve(&u, &o);
        CHECK(!o.pending && !o.missing && !(o.roles & RK_BIT(RK_R_PS2_POINTER)) && has(&o, RK_F_NT34, "rdcutpad"),
              "pending-other-kind-usb");
        memset(&u.sw, 0, sizeof(u.sw));
        sw(&u, "/ADD:TOUCHPAD");
        rk_resolve(&u, &one);
        u.targets = &one;
        u.target_count = 1;
        rk_resolve(&u, &o);
        CHECK(o.pending == RK_BIT(RK_R_PS2_POINTER) && o.missing == K(MOUSE) &&
              one.missing == K(MOUSE), "pending-per-kind");
        init(&u, RK_F_NT34);
        u.detect[RK_R_PS2_POINTER] = RK_FOUND;
        u.ident[RK_R_PS2_POINTER] = K(TOUCHPAD);
        u.route[RK_R_PS2_POINTER] = RK_MISSING;
        sw(&u, "/ADD:MOUSE");
        rk_resolve(&u, &o);
        CHECK(o.missing == K(TOUCHPAD) && (o.idle & K(MOUSE)), "pending-pad-not-mouse");

        /* An older record served both kinds on that port: with the mouse
         * identified and cleared, the binding goes. */
        init(&u, RK_F_NT34);
        u.record = 1;
        u.rec_kinds = K(TOUCHPAD) | K(MOUSE);
        u.rec_live[RK_R_PS2_POINTER] = u.rec_owned[RK_R_PS2_POINTER] = K(TOUCHPAD) | K(MOUSE);
        u.detect[RK_R_PS2_POINTER] = RK_FOUND;
        u.ident[RK_R_PS2_POINTER] = K(MOUSE);
        u.route[RK_R_PS2_POINTER] = RK_MISSING;
        u.route[RK_R_USB_TOUCHPAD] = RK_ABSENT;
        sw(&u, "/ADD:TOUCHPAD");
        sw(&u, "/DROP:MOUSE");
        rk_resolve(&u, &o);
        CHECK(!o.keep && !o.routes[RK_R_PS2_POINTER], "held-not-other-kind");
        u.route[RK_R_USB_TOUCHPAD] = RK_USABLE;
        rk_resolve(&u, &o);
        CHECK(!o.routes[RK_R_PS2_POINTER] && !(o.keep & (1UL << rk_component_index(RK_F_NT34, "rdcps2"))) &&
                  has(&o, RK_F_NT34, "rdcutpad"), "held-not-other-kind-usb");
    }

    /* Hosted touch held for its host, serial usable, Settings refused: the
     * planned sibling does not hide the held binding from the lock. */
    in.rec_owned[RK_R_SERIAL_TOUCH] = 0;
    in.rec_owned[RK_R_USB_TOUCH] = K(TOUCH);
    in.route[RK_R_SERIAL_TOUCH] = RK_USABLE;
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_LOCKED_DROP && (o.pending & RK_BIT(RK_R_SERIAL_TOUCH)) &&
          (o.keep & (1UL << rk_component_index(RK_F_NT34, "rdctouch"))), "held-beside-planned");
    in.route[RK_R_SETTINGS] = RK_MISSING;
    rk_resolve(&in, &o);
    CHECK(o.why[RK_K_SETTINGS] && !strcmp(o.why[RK_K_SETTINGS], "LOCK_CALIBRATE"), "held-lock-reason");
    memset(&in.sw, 0, sizeof(in.sw));
    sw(&in, "/DROP:ALL");
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_OK && (o.ticked & K(SETTINGS)) && (o.rec_kinds & K(SETTINGS)) &&
          (o.keep & (1UL << rk_component_index(RK_F_NT34, "settings-client"))) &&
          !has(&o, RK_F_NT34, "settings-client"), "held-lock-keeps-request");
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    rk_resolve(&in, &o);
    CHECK(!(o.ticked & K(SETTINGS)) && (o.rec_kinds & K(SETTINGS)) && (o.missing & K(SETTINGS)),
          "held-lock-greyed-request");

    /* 95: hosted touch held for a missing host keeps its Settings program. */
    init(&in, RK_F_95);
    in.record = 1;
    in.rec_kinds = K(TOUCH) | K(SETTINGS);
    in.rec_live[RK_R_USB_TOUCH] = K(TOUCH);
    in.rec_owned[RK_R_USB_TOUCH] = K(TOUCH);
    in.route[RK_R_USB_TOUCH] = RK_MISSING;
    in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_LOCKED_DROP && (o.locked & K(SETTINGS)) &&
          (o.keep & (1UL << rk_component_index(RK_F_95, "settings-client"))), "held-route-locks");
    memset(&in.sw, 0, sizeof(in.sw));
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    in.installed = 1UL << rk_component_index(RK_F_95, "settings-client");
    in.rec_kinds = K(TOUCH);
    rk_resolve(&in, &o);
    CHECK((o.keep & in.installed) != 0, "held-route-keeps-program");
    sw(&in, "/DROP:SETTINGS");
    rk_resolve(&in, &o);
    CHECK(o.status == RK_LOCKED_DROP && (o.keep & in.installed) && (o.locked & K(SETTINGS)),
          "held-route-refused-program");
    memset(&in.sw, 0, sizeof(in.sw));
    in.route[RK_R_SETTINGS] = RK_USABLE;
    sw(&in, "/DROP:TOUCH");
    rk_resolve(&in, &o);
    CHECK(!(o.locked & K(SETTINGS)), "cleared-route-unlocks");

    /* Touch recorded without Settings, a port configured since: the masked
     * program is not installed, so the route waits and the pair stays. */
    init(&in, RK_F_98SE);
    in.record = 1;
    in.rec_kinds = K(TOUCH);
    in.rec_declined = K(MOUSE);
    in.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH) |
                    RK_BIT(RK_R_SETTINGS) | RK_BIT(RK_R_STATUS);
    rk_resolve(&in, &o);
    CHECK(!has(&o, RK_F_98SE, "serial-touch") && (o.pending & RK_BIT(RK_R_SERIAL_TOUCH)),
          "mask-program-not-installed");
    CHECK((o.locked & K(SETTINGS)) && o.lock_waits == K(SETTINGS) && o.why[RK_K_SETTINGS] &&
          !has(&o, RK_F_98SE, "settings-client") && !(o.ticked & K(SETTINGS)), "mask-lock-shown");
    CHECK(o.rec_kinds == K(TOUCH) && o.rec_declined == K(MOUSE), "mask-pair-exact");
    in.rec_live[RK_R_SETTINGS] = K(SETTINGS);
    rk_resolve(&in, &o);
    CHECK(has(&o, RK_F_98SE, "serial-touch") && !has(&o, RK_F_98SE, "settings-client") &&
          (o.keep & (1UL << rk_component_index(RK_F_98SE, "settings-client"))),
          "mask-program-installed-kept");
    CHECK(o.rec_kinds == K(TOUCH) && o.ticked == K(TOUCH), "mask-lock-not-recorded");

    /* A game pad package left out of the retry needs no Settings now. */
    init(&in, RK_F_98SE);
    in.record = 1;
    in.rec_kinds = K(GAMEPAD);
    in.rec_owned[RK_R_USB_PAD] = K(GAMEPAD);
    in.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH) |
                    RK_BIT(RK_R_SETTINGS) | RK_BIT(RK_R_STATUS);
    rk_resolve(&in, &o);
    CHECK(!o.locked && !o.lock_waits && !o.missing &&
          o.routes[RK_R_USB_PAD] == K(GAMEPAD), "mask-left-out-no-lock");

    /* An I2C mouse, and I2C touch added while Settings cannot be had: the
     * touch exclusion stays until the route is installed. */
    init(&in, RK_F_98SE);
    in.record = 1;
    in.rec_kinds = K(MOUSE);
    in.rec_live[RK_R_I2C_POINTER] = in.rec_owned[RK_R_I2C_POINTER] = K(MOUSE);
    in.detect[RK_R_I2C_POINTER] = RK_FOUND;
    in.ident[RK_R_I2C_POINTER] = K(MOUSE);
    in.detect[RK_R_I2C_DIGITIZER] = RK_FOUND;
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    sw(&in, "/ADD:TOUCH");
    rk_resolve(&in, &o);
    CHECK((o.kind_pending[RK_K_TOUCH] & RK_BIT(RK_R_I2C_DIGITIZER)) &&
          excl(&o, RK_F_98SE, "WinHid:TouchEnable=0"), "pending-keeps-exclusion");
    in.route[RK_R_SETTINGS] = RK_USABLE;
    rk_resolve(&in, &o);
    CHECK((o.roles & RK_BIT(RK_R_I2C_DIGITIZER)) &&
          !excl(&o, RK_F_98SE, "WinHid:TouchEnable=0"), "installed-lifts-exclusion");
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    in.rec_kinds = K(MOUSE) | K(TOUCH);
    in.rec_live[RK_R_I2C_DIGITIZER] = K(TOUCH);
    rk_resolve(&in, &o);
    CHECK(o.routes[RK_R_I2C_DIGITIZER] == K(TOUCH) &&
          !excl(&o, RK_F_98SE, "WinHid:TouchEnable=0"), "live-touch-stays-served");
    in.rec_live[RK_R_I2C_DIGITIZER] = 0;
    in.rec_owned[RK_R_I2C_DIGITIZER] = K(TOUCH);
    rk_resolve(&in, &o);
    CHECK(o.routes[RK_R_I2C_DIGITIZER] == K(TOUCH) &&
          excl(&o, RK_F_98SE, "WinHid:TouchEnable=0"), "idle-package-not-served");

    /* TouchEnable of 9x is read by the serial route too: live serial touch
     * keeps it, whatever I2C touch waits for. */
    in.rec_owned[RK_R_I2C_DIGITIZER] = 0;
    in.rec_live[RK_R_SERIAL_TOUCH] = K(TOUCH);
    rk_resolve(&in, &o);
    CHECK((o.pending & RK_BIT(RK_R_I2C_DIGITIZER)) &&
          !excl(&o, RK_F_98SE, "WinHid:TouchEnable=0"), "shared-setting-serves-serial");

    /* An I2C pad selected again beside a PS/2 mouse: the PS/2 option stays,
     * because no target has pads on that port. */
    init(&in, RK_F_DOS);
    in.record = 1;
    in.rec_kinds = K(MOUSE);
    in.rec_live[RK_R_PS2_POINTER] = in.rec_owned[RK_R_PS2_POINTER] = K(MOUSE);
    in.detect[RK_R_I2C_POINTER] = RK_FOUND;
    in.ident[RK_R_I2C_POINTER] = K(TOUCHPAD);
    sw(&in, "/ADD:TOUCHPAD");
    rk_resolve(&in, &o);
    CHECK(o.kind_roles[RK_K_TOUCHPAD] == (RK_BIT(RK_R_I2C_POINTER) | RK_BIT(RK_R_WHEEL)) &&
          excl(&o, RK_F_DOS, "RDCHDRV:/NOTP"), "i2c-pad-keeps-notp");
    {
        struct rk_input tree = in;
        struct rk_result t[2];
        tree.choice_given = 1;
        tree.choice = o.requested;
        tree.cleared = o.cleared;
        rk_resolve(&tree, &t[0]);
        tree.route[RK_R_I2C_POINTER] = RK_REFUSED;
        rk_resolve(&tree, &t[1]);
        in.targets = t;
        in.target_count = 2;
        rk_resolve(&in, &o);
        CHECK((o.routes[RK_R_I2C_POINTER] & K(TOUCHPAD)) && o.routes[RK_R_PS2_POINTER] == K(MOUSE) &&
              excl(&o, RK_F_DOS, "RDCHDRV:/NOTP"), "i2c-pad-keeps-notp-targets");

        /* Serial touch installs with its program on the DOS profile and
         * waits for its own on the tree: the wait stays visible. */
        init(&in, RK_F_DOS);
        sw(&in, "/ADD:TOUCH");
        rk_resolve(&in, &o);
        tree = in;
        tree.choice_given = 1;
        tree.choice = o.requested;
        rk_resolve(&tree, &t[0]);
        tree.route[RK_R_SETTINGS] = RK_REFUSED;
        rk_resolve(&tree, &t[1]);
        in.targets = t;
        in.target_count = 2;
        rk_resolve(&in, &o);
        CHECK(!t[0].lock_waits && t[1].lock_waits == K(SETTINGS) && o.lock_waits == K(SETTINGS) &&
              (o.pending & RK_BIT(RK_R_SERIAL_TOUCH)), "target-wait-visible");
    }

    /* A held I2C keyboard beside a kept I2C mouse is not a cleared kind: no
     * coupling note. */
    init(&in, RK_F_NT34);
    in.pinch_keyboard = 1;
    in.record = 1;
    in.rec_kinds = K(MOUSE) | K(KEYBOARD);
    in.rec_live[RK_R_I2C_POINTER] = K(MOUSE);
    in.rec_owned[RK_R_I2C_KEYBOARD] = K(KEYBOARD);
    in.route[RK_R_I2C_KEYBOARD] = RK_REFUSED;
    in.detect[RK_R_I2C_KEYBOARD] = RK_FOUND;
    rk_resolve(&in, &o);
    CHECK((o.missing & K(KEYBOARD)) && !(o.coupled & K(KEYBOARD)), "held-no-note");
    in.rec_owned[RK_R_I2C_KEYBOARD] = 0;
    rk_resolve(&in, &o);
    CHECK(!o.missing && !(o.coupled & K(KEYBOARD)), "request-no-note");

    /* Hosted touch held for its host and serial waiting for Settings, with
     * and without an installed Settings program. */
    init(&in, RK_F_NT34);
    in.record = 1;
    in.rec_kinds = K(TOUCH);
    in.rec_live[RK_R_USB_TOUCH] = K(TOUCH);
    in.route[RK_R_USB_TOUCH] = RK_MISSING;
    in.route[RK_R_SETTINGS] = RK_REFUSED;
    rk_resolve(&in, &o);
    CHECK((o.locked & K(SETTINGS)) && o.lock_waits == K(SETTINGS), "held-lock-waits");
    in.installed = rk_route_comps(RK_F_NT34, RK_R_SETTINGS);
    rk_resolve(&in, &o);
    CHECK(o.lock_waits == K(SETTINGS), "held-lock-component-no-proof");
    in.rec_live[RK_R_SETTINGS] = K(SETTINGS);
    rk_resolve(&in, &o);
    CHECK((o.locked & K(SETTINGS)) && !o.lock_waits, "held-lock-has-program");

    /* 98 SE retry with live serial touch whose port just failed the owner
     * check: the retry leaves TouchEnable alone, the full run settles it. */
    init(&in, RK_F_98SE);
    in.record = 1;
    in.rec_kinds = K(TOUCH) | K(MOUSE);
    in.rec_owned[RK_R_SERIAL_TOUCH] = K(TOUCH);
    in.rec_live[RK_R_I2C_POINTER] = K(MOUSE);
    in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
    in.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH);
    rk_resolve(&in, &o);
    CHECK(!excl(&o, RK_F_98SE, "WinHid:TouchEnable=0") && o.excl_leave &&
          (o.missing & K(TOUCH)), "retry-leaves-setting");

    /* I2C touch found on that retry reads the same setting: it waits for
     * the full run, and the setting stays untouched. */
    in.rec_live[RK_R_SETTINGS] = K(SETTINGS);
    in.detect[RK_R_I2C_DIGITIZER] = RK_FOUND;
    rk_resolve(&in, &o);
    CHECK(o.excl_leave && !excl(&o, RK_F_98SE, "WinHid:TouchEnable=0") &&
          !(o.roles & RK_BIT(RK_R_I2C_DIGITIZER)) && (o.pending & RK_BIT(RK_R_I2C_DIGITIZER)),
          "retry-shared-setting-waits");
    in.rec_owned[RK_R_I2C_DIGITIZER] = K(TOUCH);
    rk_resolve(&in, &o);
    CHECK(o.excl_leave && !(o.roles & RK_BIT(RK_R_I2C_DIGITIZER)) &&
          (o.pending & RK_BIT(RK_R_I2C_DIGITIZER)), "retry-idle-package-waits");
    in.rec_owned[RK_R_I2C_DIGITIZER] = 0;
    in.detect[RK_R_I2C_DIGITIZER] = RK_NOT_FOUND;
    in.rec_live[RK_R_SETTINGS] = 0;
    in.mask_roles = 0;
    rk_resolve(&in, &o);
    CHECK(excl(&o, RK_F_98SE, "WinHid:TouchEnable=0") && !o.excl_leave, "full-run-writes-setting");

    /* Mice on PS/2 under /NOTP, pads on I2C, and the port now has a pad: a
     * retry leaves the option and the binding, the pad waits. */
    init(&in, RK_F_98SE);
    in.record = 1;
    in.rec_kinds = K(TOUCHPAD) | K(MOUSE);
    in.rec_live[RK_R_PS2_POINTER] = in.rec_owned[RK_R_PS2_POINTER] = K(MOUSE);
    in.rec_live[RK_R_I2C_POINTER] = in.rec_owned[RK_R_I2C_POINTER] = K(TOUCHPAD);
    in.detect[RK_R_PS2_POINTER] = RK_FOUND;
    in.ident[RK_R_PS2_POINTER] = K(TOUCHPAD);
    in.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH);
    rk_resolve(&in, &o);
    CHECK(left(&o, RK_F_98SE, "Options:/NOTP") && !excl(&o, RK_F_98SE, "Options:/NOTP") &&
          o.routes[RK_R_PS2_POINTER] == K(MOUSE) &&
          (o.kind_pending[RK_K_TOUCHPAD] & RK_BIT(RK_R_PS2_POINTER)), "retry-other-kind-reader");
}

/* Rules every result keeps, over many mixed inputs (fixed seed). */
static unsigned long seed = 12345;

static unsigned rnd(unsigned n)
{
    seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL;
    return (unsigned)((seed >> 16) & 0x7FFF) % n;
}

static unsigned rnd_kinds(void)
{
    return rnd(1u << RK_KIND_COUNT);
}

static unsigned role_mask(int role)
{
    unsigned m = 0;
    int k;
    for (k = 0; k < RK_KIND_COUNT; k++)
        if (rk_kind_roles(k) & RK_BIT(role))
            m |= RK_BIT(k);
    return m;
}

static void one_rule(int ok, const char *name, int *bad)
{
    if (!ok && !*bad) {
        *bad = 1;
        CHECK(ok, name);
    }
}

/* Every pair the record owns stays unless it has a reason to go. */
static int pairs_accounted(const struct rk_input *in, const struct rk_result *o, unsigned wanted)
{
    int r;
    for (r = 0; r < RK_ROLE_COUNT; r++) {
        unsigned gone = (in->rec_live[r] | in->rec_owned[r]) & role_mask(r) & wanted &
                        ~o->routes[r] & ~o->cleared;
        unsigned named = (in->ident[r] | in->maybe[r]) & role_mask(r);
        if (role_mask(r) & RK_PROGRAM_KINDS)
            gone &= in->rec_live[r];
        if ((RK_FOLLOW_ROLES & RK_BIT(r)) || !gone || in->route[r] == RK_NO_PORT)
            continue;
        if ((RK_SINGLE_ROLES & RK_BIT(r)) && in->detect[r] >= RK_POSSIBLE && named &&
            !(gone & named))
            continue;
        return 0;
    }
    return 1;
}

/* The same for the three calls of a DOS-line run with two targets. */
static void t_target_rules(void)
{
    long n;
    int bad = 0;
    for (n = 0; n < 60000L && !bad; n++) {
        struct rk_input in, one[2];
        struct rk_result o, t[2];
        int r, i;
        unsigned held = 0, others = 0;
        unsigned long keep = 0;
        memset(&in, 0, sizeof(in));
        in.family = RK_F_DOS;
        in.record = 1;
        in.rec_kinds = rnd_kinds();
        in.rec_declined = rnd_kinds() & RK_DEVICE_KINDS & ~in.rec_kinds;
        if (rnd(2)) {
            in.sw.drop = rnd_kinds();
            in.sw.add = rnd_kinds() & ~in.sw.drop;
        }
        if (rnd(2)) {
            in.choice_given = 1;
            in.choice = rnd_kinds();
        }
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            in.detect[r] = (unsigned char)rnd(4);
            in.ident[r] = rnd(2) ? rnd_kinds() : 0;
            in.keep_routes[r] = rnd(4) ? 0 : rnd_kinds() & role_mask(r);
        }
        one[0] = one[1] = in;
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            for (i = 0; i < 2; i++) {
                one[i].keep_routes[r] = 0;
                one[i].route[r] = (unsigned char)(rnd(2) ? RK_USABLE : rnd(4));
                one[i].rec_owned[r] = rnd(3) ? 0 : rnd_kinds() & role_mask(r);
                in.rec_owned[r] |= one[i].rec_owned[r];
            }
            in.route[r] = one[0].route[r] < one[1].route[r] ? one[0].route[r] : one[1].route[r];
        }
        rk_resolve(&in, &o);
        for (i = 0; i < 2; i++) {
            one[i].choice_given = 1;
            one[i].choice = o.requested;
            one[i].cleared = o.cleared;
            memset(&one[i].sw, 0, sizeof(one[i].sw));
            rk_resolve(&one[i], &t[i]);
            keep |= t[i].keep;
            held |= t[i].missing;
            one_rule(pairs_accounted(&one[i], &t[i], o.requested | in.rec_kinds),
                     "target-rule-pairs", &bad);
        }
        in.targets = t;
        in.target_count = 2;
        rk_resolve(&in, &o);
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            one_rule(o.routes[r] == (t[0].routes[r] | t[1].routes[r]), "target-rule-routes", &bad);
            if (in.keep_routes[r])
                keep |= rk_route_comps(RK_F_DOS, r);
            others |= in.keep_routes[r];
        }
        if (others & K(TOUCH))
            keep |= 1UL << rk_component_index(RK_F_DOS, "rdcthlpw");
        one_rule(keep == o.keep, "target-rule-keep", &bad);
        one_rule(held == o.missing && (held & RK_DEVICE_KINDS & ~o.rec_kinds) == 0,
                 "target-rule-held", &bad);
        one_rule((o.still_used & ~others) == 0 && !(o.still_used & o.ticked),
                 "target-rule-still-used", &bad);
        one_rule(!((t[0].locked | t[1].locked) & in.sw.drop & ~(in.choice_given ? in.choice : 0)) ||
                 o.status == RK_LOCKED_DROP, "target-rule-refusal", &bad);
        one_rule(!(o.rec_kinds & o.rec_declined) && !(o.ticked & o.greyed), "target-rule-pair", &bad);
        if (bad)
            printf("target rules: case %ld\n", n);
    }
    CHECK(!bad, "target-rules-hold");
}

static void t_rules(void)
{
    long n;
    int bad = 0;
    for (n = 0; n < 200000L && !bad; n++) {
        struct rk_input in;
        struct rk_result o;
        int r, k, f = (int)rnd(RK_FAMILY_COUNT), frozen;
        unsigned pend = 0, planned = 0;
        unsigned long comps = 0;
        memset(&in, 0, sizeof(in));
        in.family = f;
        in.record = (int)rnd(2);
        in.upgrade = (int)rnd(2);
        in.pinch_keyboard = (int)rnd(2);
        if (in.record) {
            in.rec_kinds = rnd_kinds();
            in.rec_declined = rnd_kinds() & RK_DEVICE_KINDS & ~in.rec_kinds;
        }
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            in.route[r] = (unsigned char)(rnd(2) ? RK_USABLE : rnd(4));
            in.detect[r] = (unsigned char)rnd(4);
            in.ident[r] = rnd(2) ? rnd_kinds() : 0;
            in.maybe[r] = rnd(3) ? 0 : rnd_kinds();
            if (in.record) {
                in.rec_live[r] = rnd(3) ? 0 : rnd_kinds() & in.rec_kinds;
                in.rec_owned[r] = rnd(3) ? in.rec_live[r] : rnd_kinds() & in.rec_kinds;
                in.rec_live[r] &= role_mask(r);
                in.rec_owned[r] &= role_mask(r);
                if (in.rec_owned[r] | in.rec_live[r])
                    in.installed |= rk_route_comps(f, r);
            }
        }
        if (!rnd(4))
            in.route[RK_R_SERIAL_TOUCH] = RK_NO_PORT;
        if (rnd(2)) {
            in.sw.drop = rnd_kinds();
            in.sw.add = rnd_kinds() & ~in.sw.drop;
        }
        if (rnd(2)) {
            in.choice_given = 1;
            in.choice = rnd_kinds();
        }
        if (!rnd(4))
            in.mask_roles = RK_BIT(RK_R_USB_PAD) | RK_BIT(RK_R_USB_TOUCH) |
                            RK_BIT(RK_R_SETTINGS) | RK_BIT(RK_R_STATUS);
        frozen = in.record && in.mask_roles;
        rk_resolve(&in, &o);

        one_rule(!(o.ticked & o.greyed), "rule-greyed-not-ticked", &bad);
        one_rule(!(o.rec_kinds & o.rec_declined), "rule-pair-disjoint", &bad);
        one_rule((o.comps & ~o.keep) == 0, "rule-comps-kept", &bad);
        one_rule((o.missing & RK_DEVICE_KINDS & ~o.rec_kinds) == 0 || frozen, "rule-missing-recorded", &bad);
        one_rule(!(o.roles & in.mask_roles), "rule-mask-not-planned", &bad);
        for (k = 0; k < RK_KIND_COUNT; k++) {
            planned |= o.kind_roles[k];
            pend |= o.kind_pending[k];
            one_rule(!o.kind_roles[k] || (o.ticked & RK_BIT(k)), "rule-planned-ticked", &bad);
            one_rule(!o.kind_pending[k] || (o.missing & RK_BIT(k)), "rule-pending-missing", &bad);
            one_rule(!(o.kind_roles[k] & o.kind_pending[k]), "rule-planned-not-pending", &bad);
            one_rule(!(o.idle & RK_BIT(k)) || !(o.kind_roles[k] || (o.missing & RK_BIT(k))),
                     "rule-idle-alone", &bad);
        }
        one_rule(planned == o.roles && pend == o.pending, "rule-unions", &bad);
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            unsigned own = in.rec_live[r] | in.rec_owned[r], plan = 0;
            for (k = 0; k < RK_KIND_COUNT; k++)
                if (o.kind_roles[k] & RK_BIT(r))
                    plan |= RK_BIT(k);
            if (o.roles & RK_BIT(r))
                comps |= rk_route_comps(f, r);
            one_rule(!plan || (in.route[r] == RK_USABLE && rk_route_comps(f, r)),
                     "rule-only-usable-planned", &bad);
            one_rule(!(o.routes[r] & ~(plan | own)), "rule-routes-known", &bad);
            one_rule((plan & ~o.routes[r]) == 0, "rule-routes-planned", &bad);
            one_rule(!o.routes[r] || (rk_route_comps(f, r) & ~o.keep) == 0,
                     "rule-routes-kept", &bad);
            /* A held pair is reported unless the retry left the role out. */
            if (!(RK_FOLLOW_ROLES & RK_BIT(r)) && !(in.mask_roles & RK_BIT(r)))
                one_rule(((o.routes[r] & ~plan) & ~o.missing) == 0, "rule-hold-reported", &bad);
        }
        one_rule((comps & ~o.comps) == 0, "rule-comps-planned", &bad);
        one_rule(pairs_accounted(&in, &o, in.rec_kinds), "rule-pairs", &bad);
        /* Touch is planned only with the program that calibrates it. */
        if (o.kind_roles[RK_K_TOUCH])
            one_rule((o.keep & rk_route_comps(f, RK_R_SETTINGS)) == rk_route_comps(f, RK_R_SETTINGS),
                     "rule-touch-has-settings", &bad);
        if (frozen)
            for (k = 0; rk_excl_row(f, (unsigned)k); k++)
                one_rule(!((o.excl >> k) & 1) || !(in.installed & rk_excl_row(f, (unsigned)k)->comps),
                         "rule-retry-no-setting", &bad);
        if (frozen) {
            one_rule(o.rec_kinds == in.rec_kinds && o.rec_declined == in.rec_declined &&
                     o.status == RK_OK, "rule-retry-record", &bad);
            one_rule((in.installed & ~o.keep) == 0, "rule-retry-keeps-installed", &bad);
            for (r = 0; r < RK_ROLE_COUNT; r++)
                one_rule(((in.rec_live[r] | in.rec_owned[r]) & ~o.routes[r]) == 0,
                         "rule-retry-keeps-routes", &bad);
        } else {
            /* A kind that was cleared keeps nothing of its own. */
            for (r = 0; r < RK_ROLE_COUNT; r++)
                one_rule(!(o.routes[r] & o.cleared & ~o.locked), "rule-cleared-gone", &bad);
        }
        /* An exclusion never turns off a kind its drivers serve. */
        for (k = 0; rk_excl_row(f, (unsigned)k); k++) {
            const struct rk_excl *e = rk_excl_row(f, (unsigned)k);
            for (r = 0; ((o.excl >> k) & 1) && r < RK_ROLE_COUNT; r++)
                one_rule(e->setting != 0 && (!(rk_route_comps(f, r) & e->comps) ||
                         (!(o.kind_roles[e->kind] & RK_BIT(r)) &&
                          !(o.routes[r] & (in.rec_live[r] | (o.kind_pending[e->kind] & RK_BIT(r) ? 0 : ~0u)) &
                            RK_BIT(e->kind)))),
                         "rule-exclusion-not-served", &bad);
        }
        if (bad)
            printf("rules: case %ld family %d\n", n, f);
    }
    CHECK(!bad, "rules-hold");
}

int main(void)
{
    t_switch_parser();
    t_defaults_98se();
    t_greyed();
    t_prerequisite();
    t_ps2();
    t_i2c_shared();
    t_later_runs();
    t_switch_rules();
    t_legacy_and_table();
    t_routes();
    t_kept_masked();
    t_evidence();
    t_per_kind();
    t_rules();
    t_target_rules();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
