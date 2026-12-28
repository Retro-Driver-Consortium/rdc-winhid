# SPDX-License-Identifier: GPL-2.0-or-later
"""Synthetic descriptors and report streams, keyed by their frozen filenames."""

# Short-item encodings follow HID 1.11 sections 6.2.2.2 and 6.2.2.4-8.
# The boot, pen, touch and hybrid-pad layouts follow the thidin fixtures.
KEYBOARD = "05 01 09 06 a1 01"
MODIFIERS = "05 07 19 e0 29 e7 15 00 25 01 75 01 95 08 81 02"
RESERVED = "75 08 95 01 81 01"
ARRAY = "05 07 19 00 29 e7 15 00 26 e7 00 75 08 95 06 81 00"
LEDS = "05 08 19 01 29 05 15 00 25 01 75 01 95 05 91 02 75 03 95 01 91 01"
BOOT = f"{KEYBOARD} {MODIFIERS} {RESERVED} {ARRAY} {LEDS} c0"
MOUSE_APP = "05 01 09 02 a1 01"
MOUSE = """
    05 01 09 01 a1 00
    05 09 19 01 29 03 15 00 25 01 75 01 95 03 81 02
    75 05 95 01 81 01
    05 01 09 30 09 31 09 38 15 81 25 7f 75 08 95 03 81 06
    05 0c 0a 38 02 95 01 81 06 c0
"""
COORDINATES = "05 01 09 30 09 31 15 00 25 ff 75 08 95 02 81 02"
PEN = f"""
    05 0d 09 02 a1 01 85 03 09 20 a1 02
    09 42 09 32 09 44 09 45 15 00 25 01 75 01 95 04 81 02
    75 04 95 01 81 01 {COORDINATES} c0 c0
"""
TOUCH = f"""
    05 0d 09 04 a1 01 85 02 09 22 a1 02
    09 42 09 47 15 00 25 01 75 01 95 02 81 02
    75 06 95 01 81 01 {COORDINATES} c0 c0
"""
PTP = """
    05 0d 09 05 a1 01 85 01 09 22 a1 02
    09 42 15 00 25 01 75 08 95 01 81 02
    09 51 25 0f 81 02
    05 01 09 30 09 31 26 e8 03 75 10 95 02 81 02 c0
    05 0d 09 54 25 0a 75 08 95 01 81 02
    05 09 09 01 09 02 09 03 25 01 75 01 95 03 81 02
    75 05 95 01 81 01
    05 0d 85 02 09 55 25 0a 75 08 b1 02
    09 59 25 02 b1 02
    85 03 09 60 25 01 b1 02 c0
    09 0e a1 01 85 04 09 52 25 03 b1 02 c0
"""


def boot(key=0, mods=0):
    return f"{mods:02x} 00 {key:02x} 00 00 00 00 00"


def reports(*packets):
    return [f"r {len(packet.split())} {packet}" for packet in packets]


def scenario(kind, desc, actions=(), *, debug_level=None):
    values = bytes.fromhex(desc)
    setup = "" if debug_level is None else f"!{debug_level}\n"
    return kind, setup + f"{len(values)} {values.hex(' ')}\n" + "\n".join(actions) + "\n"


def dos_mouse_cases():
    relative = "05 01 09 30 09 31 15 81 25 7f 75 08 95 02 81 06"
    wide = "05 01 09 30 09 31 16 00 80 26 ff 7f 75 10 95 02 81 06"
    touch = TOUCH.replace("85 02", "85 01")
    touch_no_id = touch.replace("85 01", "")
    mouse = f"{MOUSE_APP} 85 04 {MOUSE} c0"
    mouse_no_id = mouse.replace("85 04", "")
    config = "05 0d 09 0e a1 01 85 02 09 55 b1 02 85 03 09 52 b1 02 c0"
    touch_and_mouse = f"{touch} {config} {mouse}"
    wrapped = "06 00 ff 09 01 a1 01"
    other = "05 01 09 04 a1 01 85 05"
    touch1 = "01 01 40 80"
    mouse4 = "04 01 05 fb 00 00"
    dual = reports(mouse4, touch1, mouse4, "02 01", "03 01", "09 01", "")
    end_checks = reports(mouse4, touch1)
    absolute = "05 01 09 30 09 31 75 20 95 02 81 02"
    vendor_reports = " ".join(
        f"85 {report_id:02x} 09 02 {tag} 02"
        for report_id, tag in zip(range(0x10, 0x22), ("81", "91", "b1") * 6)
    )
    vendor = f"{wrapped} 15 00 25 ff 75 08 95 01 {vendor_reports} c0"
    return {
        "mouse-after-many-report-ids": scenario(
            "p", f"{vendor} {mouse.replace('85 04', '85 1f')}",
            ["a", *reports("11 ff", "1f aa 01 05 fb 00 00"), "d 1"]),
        "digitizer-after-many-report-ids": scenario(
            "p", f"{mouse} {vendor} {touch.replace('85 01', '85 20')}",
            ["a", *reports(mouse4, "21 ff", "20 01 40 80"), "d 2"]),
        "mouse-signed-16": scenario("p", f"{MOUSE_APP} {wide} c0",
                                     reports("fe ff 00 80", "02 00 01 00")),
        "mouse-short-field": scenario("p", f"{MOUSE_APP} {wide} c0",
                                       reports("01 00 91")),
        "mouse-two-applications": scenario("p", f"""
            {MOUSE_APP} 85 03 {relative} c0
            {MOUSE_APP} 85 04 {COORDINATES} c0
        """, reports("03 fd 04", "04 10 20")),
        "mouse-no-local-usage": scenario("p", f"""
            {MOUSE_APP} 05 09 19 01 29 01 15 00 25 01 75 08 95 01 81 02
            81 02 {relative} c0
        """, reports("01 00 fd 04", "00 01 05 fc")),
        "mouse-empty-numbered": scenario("p", f"{MOUSE_APP} 85 07 {relative} c0",
                                         reports("", "07 01 02")),
        "mouse-usage-cap": scenario("p", f"""
            {MOUSE_APP} 05 09 {"09 06 " * 15} 09 01 09 02
            15 00 25 01 75 01 95 12 81 02
            75 06 95 01 09 05 81 01
            05 01 09 30 09 31 15 80 25 ff 75 08 95 02 81 02 c0
        """, reports("00 80 ff 80 ff", "00 00 02 20 40")),
        "mouse-touch-setup-debug-off": scenario("p", touch_and_mouse, debug_level=0),
        "mouse-touch-and-compatibility": scenario("p", touch_and_mouse, [
            "a", *dual, "s", *reports(mouse4, "01 01 40 80"), "m", "a", *end_checks,
        ]),
        "mouse-before-touch": scenario("p", f"{mouse} {config} {touch}", dual),
        "mouse-touch-same-id": scenario("p", f"{touch} {mouse.replace('85 04', '85 01')}",
                                         end_checks),
        "mouse-touch-same-id-mouse-first": scenario(
            "p", f"{mouse.replace('85 04', '85 01')} {touch}",
            reports("01 01 05 fb 00 00 01 40 80")),
        "mouse-touch-without-id": scenario("p", f"{touch_no_id} {mouse}",
                                           reports("01 40 80", mouse4)),
        "mouse-second-without-id": scenario("p", f"a4 {touch} b4 {mouse_no_id}",
                                             reports(touch1, "00 01 05 fb 00 00")),
        "mouse-touch-split-axes": scenario("p", f"""
            05 0d 09 04 a1 01 85 01 05 01 15 00 25 ff 75 08 95 01
            09 30 81 02 85 05 09 31 81 02 c0 {mouse}
        """, reports(mouse4, touch1, "05 80")),
        "mouse-touch-skip-extra-pen": scenario("p", f"{touch} {PEN} {mouse}",
                                               reports(mouse4, "03 01 40 80", touch1)),
        "mouse-touch-nested-tip": scenario("p", f"""
            {MOUSE_APP} 85 04 {relative}
            05 0d 09 02 a1 01 09 42 15 00 25 01 75 01 95 01 81 02 c0 c0 {touch}
        """, reports("04 05 fb 01", touch1)),
        "mouse-touch-wrapped": scenario("p", f"{wrapped} {mouse} c0 {touch}", end_checks),
        "mouse-wrapped-fields-after-inner-close": scenario("p", f"""
            {wrapped} 85 04 {relative}
            {MOUSE_APP} 09 30 95 01 81 06 c0
            09 31 81 06 c0 {touch}
        """, reports("04 aa bb 05 fb", touch1)),
        "mouse-touch-cut-off": scenario("p", f"{mouse} {touch.rstrip()[:-2]}", end_checks),
        "mouse-first-cut-off": scenario("p", mouse[:-2], end_checks),
        "mouse-touch-truncated-long": scenario("p", f"{mouse} fe 04 00 00", end_checks),
        "mouse-truncated-short": scenario("p", f"{mouse} 26 ff", end_checks),
        "mouse-touch-unmatched-end": scenario(
            "p", f"{mouse} c0 {wrapped} {touch} c0", end_checks),
        "mouse-touch-trailing-pop": scenario("p", f"{mouse} b4 {touch}", end_checks),
        "mouse-touch-trailing-push": scenario("p", f"{mouse} {'a4 ' * 9} {touch}", end_checks),
        "mouse-leading-pop": scenario("p", f"b4 {mouse}", end_checks),
        "mouse-leading-push": scenario("p", f"{'a4 ' * 9} {mouse}", end_checks),
        "mouse-open-pop": scenario("p", mouse.replace("85 04", "85 04 b4"), end_checks),
        "mouse-touch-shared-prefix": scenario("p", f"""
            {touch} 05 01 09 04 a1 01 85 04 09 30 75 08 95 01 81 02 c0 {mouse}
        """, reports("04 aa 01 05 fb 00 00", touch1)),
        "mouse-relative-zero-min": scenario("p", f"""
            {MOUSE_APP} 85 04 09 30 09 31 09 38 15 00 25 7f 75 08 95 03 81 06 c0
        """, reports("04 fb 05 ff", "04 fb fb ff")),
        "mouse-zero-count": scenario("p", f"""
            {MOUSE_APP} 85 04 75 08 95 00 81 03 {relative} c0
        """, reports("04 05 fb")),
        "mouse-constant-usage": scenario("p", f"""
            {MOUSE_APP} 85 04 09 30 75 08 95 01 81 03 {relative} c0
        """, reports("04 63 05 fb")),
        "mouse-absolute-wide": scenario("p", f"""
            {MOUSE_APP} 15 00 27 ff ff 0f 00 {absolute} c0
        """, reports("ff ff 0f 00 00 00 00 00", "ff ff 07 00 ff ff 0f 00",
                     "00 00 00 00 ff ff 07 00")),
        "mouse-absolute-signed-span": scenario("p", f"""
            {MOUSE_APP} 17 01 00 00 80 27 ff ff ff 7f {absolute} c0
        """, reports("ff ff ff 7f 01 00 00 80", "00 00 00 00 ff ff ff ff")),
        "mouse-absolute-unsigned-span": scenario("p", f"""
            {MOUSE_APP} 15 00 27 ff ff ff ff {absolute} c0
        """, reports("ff ff ff ff 00 00 00 80")),
        "mouse-touch-large-count": scenario("p", f"""
            {other} 75 08 97 ff ff ff 7f 81 02 c0 {mouse} {touch}
        """, end_checks),
        "mouse-touch-large-size": scenario("p", f"""
            {mouse} {other} 77 00 00 01 00 95 01 81 03 c0 {touch}
        """, end_checks),
        "mouse-touch-large-offset": scenario("p", f"""
            {mouse} {other} 75 08 96 01 10 81 03 c0 {touch}
        """, end_checks),
        "mouse-touch-input-after-boundary": scenario("p", f"""
            {mouse} {other} 75 08 96 00 10 81 03 95 01 81 03 c0 {touch}
        """, end_checks),
        "mouse-field-offset-within-boundary": scenario("p", f"""
            {MOUSE_APP} 75 08 96 fe 0f 81 01 {relative} c0
        """, ["p 4094 2 05 fb"]),
        "mouse-field-offset-past-boundary": scenario("p", f"""
            {MOUSE_APP} 75 08 96 ff 0f 81 01 {relative} c0
        """, ["p 4095 2 05 fb"]),
    }


def corpus():
    return {
        "boot-keyboard": scenario("k", BOOT, [
            "y 200 20", *reports(boot(4, 2)), "t 1199", "t 1200", "t 1249", "t 1250",
            *reports(boot(1)), "b 8 04 00 05 01 00 00 00 00", *reports(boot(5, 1),
                     boot(0x48), boot(), boot(0x48, 1), boot(), boot(0x46), boot(),
                     boot(0x46, 4), boot(0, 4), boot(), boot(0x64), boot()),
            "t 1400", *[f"l {n}" for n in range(8)], "l 7", "l 0",
        ]),
        "keyboard-right-special": scenario("k", BOOT, reports(
            boot(0x48, 0x10), boot(), boot(0x46, 0x40), boot(0, 0x40), boot())),
        "keyboard-modifier-bits": scenario("k", BOOT, reports(
            *(packet for bit in range(8) for packet in (boot(0, 1 << bit), boot())))),
        "keyboard-repeat-owner": scenario("k", BOOT, [
            "y 200 20", *reports(boot(4), "00 00 04 05 00 00 00 00"),
            "t 1200", *reports(boot(5)), "t 1250", *reports(boot()), "t 1300",
        ]),
        "keyboard-typematic-bounds": scenario("k", BOOT, [
            "y 99 1", *reports(boot(4)), "t 1099", "t 1500", "t 1533", *reports(boot()),
            "y 100 2", *reports(boot(4)), "t 1632", "t 1633", "t 2133", *reports(boot()),
            "y 2000 50", *reports(boot(4)), "t 4132", "t 4133", "t 4153", *reports(boot()),
            "y 2001 51", *reports(boot(4)), "t 6153", "t 6173", *reports(boot()),
        ]),
        "keyboard-usage-fallback": scenario("k", f"""
            {KEYBOARD} {ARRAY} 05 08 09 01 09 02 15 00 25 01 75 01 95 03 91 02 c0
        """, ["l 2", "l 4"]),
        "keyboard-bitmap-after-modifiers": scenario("k",
            f"{KEYBOARD} 05 07 " + " ".join(f"09 {usage:02x}" for usage in
                (*range(0xe0, 0xe8), *range(4, 12))) + " 15 00 25 01 75 01 95 10 81 02 c0",
            reports("10 01", "00 02", "00 00")),
        "keyboard-array-zero": scenario("k", f"""
            {KEYBOARD} 05 07 19 05 29 08 15 01 25 04 75 08 95 01 81 00 c0
        """, reports("00", "01", "00")),
        "truncated-short-one-byte": scenario("w", "05 01 09 02 a1 01 75 08 95 01 09 30 82 02"),
        "top-level-physical": scenario("w", "05 01 09 02 a1 00 75 08 95 01 09 30 81 06 c0"),
        "keyboard-bitmap-id": scenario("k", f"""
            {KEYBOARD} 85 07 {MODIFIERS}
            19 04 29 13 75 01 95 10 81 02 c0
        """, reports("07 10 3f 00", "07 20 7f 00", "07 00 00 80", "08 00 ff ff", "07 00 00 00")),
        "keyboard-array-16": scenario("k", f"""
            {KEYBOARD} 05 07 19 00 29 e7 15 00 26 e7 00 75 10 95 08 81 00 c0
        """, reports("e4 00 04 00 05 00 06 00 07 00 08 00 09 00 0a 00",
                     "01 00 e0 00 00 00", "00 00 00 00")),
        "keyboard-led-id": scenario("k", f"""
            {KEYBOARD} 85 05 {MODIFIERS} {RESERVED} {ARRAY}
            85 09 75 05 95 01 91 01 {LEDS} c0
        """, [*reports("05 " + boot(0x39), "05 " + boot()), "l 2", "l 4", "l 1", "l 7", "l 0"]),
        "keyboard-vendor-first": scenario("k", f"""
            {KEYBOARD} 85 06 06 00 ff 09 01 75 08 95 01 81 02
            85 05 {ARRAY} c0
        """, reports("06 04", "05 04 00 00 00 00 00", "06 00", "05 00 00 00 00 00 00")),
        "keyboard-consumer": scenario("k", f"""
            {KEYBOARD} 85 01 {MODIFIERS} {RESERVED} {ARRAY} c0
            05 0c 09 01 a1 01 85 02 19 00 2a ff 03 15 00 26 ff 03 75 10 95 01 81 00 c0
            05 01 09 80 a1 01 85 03 19 81 29 83 15 01 25 03 75 08 95 01 81 00 c0
        """, reports("02 e9 00", "02 ea 00", "03 01", "03 02", "03 03",
                     *("01 " + boot(key) for key in (0x65, 0x66, 0x85, *range(0x87, 0x8d), 0x73, 0x74, 0)))),
        "mouse-wheel-pan": scenario("p", f"{MOUSE_APP} {MOUSE} c0",
                                    reports("05 fb 07 ff 02", "02 7f 81 01 fe", "00", "00 00 00 00 00")),
        "mouse-report-ids": scenario("p", f"""
            {MOUSE_APP} 85 05 {MOUSE}
            85 06 05 01 09 30 09 31 75 08 95 02 81 06 c0
        """, reports("06 aa bb", "05 03 fe 05 01 ff", "05 00 00 00 00 00")),
        "digitizer-pen": scenario("p", PEN, reports("03 02 40 80", "03 07 ff 00", "03 0a 01 fe", "03 00 00 00")),
        "touch-screen": scenario("p", TOUCH, reports("02 03 12 ef", "02 01 ff ff", "02 02 00 00")),
        "touch-and-pen": scenario("p", f"{TOUCH} {PEN}", reports("02 03 30 70", "03 07 ff 00", "02 00 00 00")),
        "ptp-features": scenario("p", PTP, [
            *reports("01 01 03 e8 03 f4 01 01 07", "01 00 03 00 00 00 00 00 00"),
            "f 3 02 0a 00", "f 3 02 0a 02", "f 2 03 01", "f 2 04 03",
        ]),
        "long-items": scenario("w", "fe 04 77 81 a1 c0 ff 05 01 75 08 95 01 82 02 00 fe 05 77 aa"),
        "push-pop": scenario("w", """
            05 01 09 02 a1 01 75 08 95 01 a4 05 09 75 01 a4
            85 07 95 03 a4 95 04 a4 95 05 a4 95 06
            19 01 29 06 81 02 b4 19 01 29 04 81 02 b4 81 01 b4 81 01 b4
            09 30 81 06 b4 c0
        """),
        "truncated": scenario("w", "05 01 09 02 a1 01 75 08 95 01 09 30 81 06 27 01 02"),
        "oversized": scenario("w", "05 01 09 02 a1 01 " + "00 " * 4096 + "75 08 95 01 09 30 81 06 c0"),
        "walker-limits": scenario("w",
            "05 01 09 02 a1 01 " + "09 01 a1 02 " * 8 + "75 20 95 21 "
            + " ".join(f"09 {i:02x}" for i in range(34)) + " 83 02 00 00 00 "
            + "75 00 95 00 81 02 75 21 95 01 81 02 75 01 96 ff ff 81 01 95 02 81 01 "
            + " ".join(f"85 {i:02x} 81 02" for i in range(1, 18)) + " c0 " * 9),
    }
