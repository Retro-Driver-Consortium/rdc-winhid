# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise each SerialTouch installer check against a complete fixture."""
from contextlib import redirect_stderr, redirect_stdout
from inspect import getsource
from io import StringIO
from pathlib import Path
from tempfile import TemporaryDirectory
import sys

import hdrcheck


KEY = r'HKLM,"Software\RDC\WinHid"'
ROW = KEY + ',SerialTouch,2,""'
OPTIONS = KEY + ',Options,2,""'
PREFIX = "SerialTouch settings check: "
STATIC = PREFIX + "RDCSMBD.INF StaticInstall "
SERIAL = STATIC + "must write only empty REG_SZ SerialTouch rows without overwriting (AddReg flag 2)"
OPTION = STATIC + "must write empty Options without overwriting (AddReg flag 2)"
DELETE = STATIC + "deletes SerialTouch, Options or their key"
TOUCH = STATIC + "must write TouchEnable as a four-byte binary default without overwriting (AddReg flag 3)"


def replace(text, old, new):
    if text.count(old) != 1:
        raise AssertionError("Fixture edit must match once: " + old)
    return text.replace(old, new)


def main(output):
    source_root, source_inf = hdrcheck.ROOT, hdrcheck.VXD_INF
    host_path = Path("src/vxd/platvxd.c")
    using_path = Path("docs/using/winhid-touch-serial.md")
    host = (source_root / host_path).read_text(encoding="ascii")
    using = (source_root / using_path).read_text(encoding="ascii")
    plat = (source_inf / "PLATDEV.INF").read_text(encoding="ascii")
    touch = plat.split("[WinHid.Touch.AddReg]\n", 1)[1].split("\n[", 1)[0].strip()
    writer = ('[Version]\nSignature="$CHICAGO$"\n' + "[RDC.StaticInstall]\nAddReg=Serial, Options\nNeeds=Second, Second\n"
              "[Second]\nAddReg=Touch\nDelReg=Remove.Values\n[Serial]\n" +
              ROW + "\n[Options]\n" + OPTIONS + "\n[Touch]\n" + touch +
              "\n[Remove.Values]\n" + KEY + ",Other\n[Unused]\n" + KEY + ",SerialTouch\n")
    enable = next(row for row in touch.splitlines() if ",TouchEnable," in row)
    base = {"writer": writer, "plat": plat, "host": host, "using": using}
    dependencies = {Path(name): (source_root / name).read_text(encoding="ascii") for name in (
        "src/core/touch/host/touchhost.c", "src/include/touch-settings.tsv")}
    good = PREFIX + "documented reader, installer rows and %d Touch* defaults passed" % len(
        hdrcheck.touch_defaults())
    absent = PREFIX + ("RDCSMBD.INF is absent, skipping StaticInstall "
                       "SerialTouch and Options rows and Touch* defaults")
    missing = PREFIX + "missing reader or documentation"
    added = PREFIX + "PLATDEV.INF must omit SerialTouch"
    cases = {
        "valid": ("writer", writer, 0, good),
        "absent writer": ("writer", None, 0, absent),
        "PLATDEV row": ("plat", plat + "\n[Unused]\n  " + ROW + "\n", 1, added),
        "missing reader": ("host", replace(host, 'vmm_reg_query(key, "SerialTouch"',
                                            'vmm_reg_query(key, "SerialTemp"'), 1, missing),
        "missing documentation": ("using", using.replace("`SerialTouch`", "`SerialTemp`"), 1, missing),
    }

    def change(name, old, new, message, status=1):
        cases[name] = ("writer", replace(writer, old, new), status, message)

    change("continued AddReg", "AddReg=Serial, Options",
           "AddReg=Serial," + "\\" + "\n    Options", good, 0)
    change("continued AddReg before comment", "AddReg=Serial, Options",
           "AddReg=Serial," + "\\" + " ; comment with a quote \"\n    Options", good, 0)
    change("comment backslash does not continue AddReg", "AddReg=Serial, Options",
           "AddReg=Serial, Options ; comment " + "\\", good, 0)
    cases["continuation outside a quoted field"] = ("writer", writer.replace(
        "AddReg=Serial, Options", 'AddReg=Serial,"Ignored;Path' + '\\' + '",' + '\\' +
        '\n    "Options' + '\\' + '"').replace("[Options]", "[Options" + '\\' + "]"), 0, good)
    change("comment-only line ends continuation", "AddReg=Serial, Options",
           "AddReg=Serial," + "\\" + "\n; comment\n    Options", OPTION)
    change("continued Strings value", ROW, ROW.replace("SerialTouch", "%Port%") +
           "\n[Strings]\nPort=Serial " + "\\" + "\n    Touch", good, 0)
    change("missing SerialTouch", ROW, "", SERIAL)
    change("unreferenced SerialTouch", "AddReg=Serial, Options", "AddReg=Options", SERIAL)
    change("blank in quoted SerialTouch name", ROW, ROW.replace("SerialTouch", '"SerialTouch "'), SERIAL)
    change("blank in quoted SerialTouch data", ROW, ROW.replace('""', '" "'), SERIAL)
    change("blanks around quoted SerialTouch field", ROW,
           ROW.replace("SerialTouch", ' 	"SerialTouch" 	').replace('""', ' 	"" '), good, 0)
    change("SerialTouch type", ROW, ROW.replace(",2,", ",3,"), SERIAL)
    change("SerialTouch overwrite", ROW, ROW.replace(",2,", ",0,"), SERIAL)
    change("SerialTouch data", ROW, ROW.replace('""', '"COM1"""'), SERIAL)
    change("SerialTouch missing quotes", ROW, ROW[:-2], SERIAL)
    change("SerialTouch extra field", ROW, ROW + ',""', SERIAL)
    change("SerialTouch conflict", ROW, ROW + "\n" + ROW.replace(",2,", ",3,"), SERIAL)
    change("missing Options", OPTIONS, "", OPTION)
    change("unreferenced Options", "AddReg=Serial, Options", "AddReg=Serial", OPTION)
    change("Options overwrite", OPTIONS, OPTIONS.replace(",2,", ",0,"), OPTION)
    change("Options data", OPTIONS, OPTIONS.replace('""', '"/D"""'), OPTION)
    change("Options missing quotes", OPTIONS, OPTIONS[:-2], OPTION)
    change("Options extra field", OPTIONS, OPTIONS + ',""', OPTION)
    change("delete SerialTouch through Needs", KEY + ",Other", KEY + ',"SerialTouch"', DELETE)
    change("delete Options", KEY + ",Other", KEY + ",Options", DELETE)
    change("delete WinHid key", KEY + ",Other", KEY, DELETE)
    change("delete parent key", KEY + ",Other", r'HKLM,"Software\RDC"', DELETE)
    change("delete root", KEY + ",Other", 'HKLM,""', DELETE)
    change("delete TouchEnable", KEY + ",Other", KEY + ',"touchEnable"',
           STATIC + "deletes TouchEnable")
    change("delete TouchEnable through Strings", KEY + ",Other",
           KEY + ',%tOuCh%\n[Strings]\nTouch="TouchEnable"',
           STATIC + "deletes TouchEnable")
    bad_row = ROW.replace(",2,", ",0,").replace('"', '""')
    change("overwriting AddReg through Strings", ROW,
           ROW + '\n%BadRow%\n[Strings]\nBadRow="' + bad_row + '"', SERIAL)
    cases["valid installer with Strings"] = ("writer", writer.replace(
        "AddReg=Serial, Options", "%add%=Serial%%, Options%%%missing%").replace(
        "Needs=Second, Second", "Needs=%need%, Second").replace(
        "[Serial]", "[Serial%]").replace("[Options]", "[%optionsSection%]").replace(
        ROW, '%key%,%sErIaL%,%flags%,""') +
        '\n[sTrInGs]\nadd=AddReg\nneed=Second\noptionsSection="Options%%%missing%"\n' +
        'key="HKLM,""Software\\RDC\\WinHid"""\nSerial=SerialTouch\nflags=2\n', 0, good)
    cases["PLATDEV row through Strings"] = ("plat",
        plat + "\n[Unused]\n" + KEY + ",%Serial%,2,\"\"\n" +
        '[Strings]\nSerial="SerialTouch"\n', 1, added)
    change("missing TouchEnable", enable, "", TOUCH)
    change("unreferenced touch defaults", "AddReg=Touch", "AddReg=Missing",
           TOUCH)
    change("TouchEnable overwrite", enable, enable.replace(",3,", ",1,"), TOUCH)
    change("TouchEnable data", enable, enable.replace(",3,01,", ",3,00,"), TOUCH)
    change("TouchEnable type", enable, enable.replace(",3,01,00,00,00", ',2,"1"'), TOUCH)
    change("duplicate TouchEnable", enable, enable + "\n" + enable, TOUCH)
    change("unexpected touch value", enable, enable + "\n" + enable.replace(
        "TouchEnable", "TouchExtra"), TOUCH.replace("TouchEnable", "touchextra"))
    change("hex SerialTouch flags", ROW, ROW.replace(",2,", ",0x02,"), good, 0)
    change("hex Touch flags", enable, enable.replace(",3,", ",0x03,"), good, 0)
    change("unrelated directive", "DelReg=Remove.Values", "DelReg=Remove.Values\nCopyFiles=Files",
           good, 0)
    change("non-HKLM delete", KEY + ",Other", KEY.replace("HKLM", "HKCU"), good, 0)
    change("short delete row", KEY + ",Other", "HKLM", good, 0)
    change("wrong SerialTouch key", ROW, ROW.replace("WinHid", "Other"), SERIAL)
    change("short AddReg row", ROW, KEY, SERIAL)

    def run(case, checker):
        field, value, _, _ = cases[case]
        contents = dict(base, **{field: value})
        with TemporaryDirectory(dir=output) as directory:
            hdrcheck.ROOT = hdrcheck.VXD_INF = root = Path(directory)
            files = dict(dependencies)
            files.update({host_path: contents["host"], using_path: contents["using"],
                          Path("PLATDEV.INF"): contents["plat"],
                          Path("RDCSMBD.INF"): contents["writer"]})
            for path, data in files.items():
                if data is not None:
                    target = root / path
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.write_text(data, encoding="ascii")
            messages = StringIO()
            with redirect_stdout(messages), redirect_stderr(messages):
                status = checker()
            return status, messages.getvalue().splitlines()

    # Each copy removes one validation or one alternative of a validation.
    mutations = (
        ("PLATDEV row", "if any(fields for rows in platdev", "if False and any(fields for rows in platdev"),
        ("missing reader", 'if \'vmm_reg_query(key, "SerialTouch"\' not in host or ',
         "if "),
        ("missing documentation", 'not in host or "\\x60SerialTouch\\x60" not in using', "not in host"),
        ("absent writer", "if not inf.exists():", "if False:"),
        ("delete SerialTouch through Needs", 'if directive == "needs":', "if False:"),
        ("valid", "if name in seen:", "if False:"),
        ("unrelated directive", "elif directive in directives:", "else:"),
        ("valid", "            if not sep:\n                continue",
         "            if sep:\n                continue"),
        ("delete SerialTouch through Needs", 'for name in directives["delreg"]:', "for name in ():"),
        ("valid", 'for name in directives["addreg"]:', "for name in ():"),
        ("short delete row", "len(fields) < 2 or ", ""),
        ("wrong SerialTouch key", r' and fields[:2] == ["hklm", r"software\rdc\winhid"]', ""),
        ("short AddReg row", "len(fields) >= 3 and fields[:2]", "fields[:2]"),
        ("delete Options", 'value in ("serialtouch", "options")', 'value == "serialtouch"'),
        ("delete SerialTouch through Needs", 'value in ("serialtouch", "options")', 'value == "options"'),
        ("delete WinHid key", "or key == subkey", ""),
        ("delete parent key", 'or key.startswith(subkey + "\\\\")', ""),
        ("delete root", "not subkey or ", ""),
        ("delete TouchEnable", "if subkey == key and value in defaults:", "if False:"),
        ("non-HKLM delete", ' or fields[0] != "hklm"', ""),
        ("missing SerialTouch", "if not serial or any(", "if any("),
        ("SerialTouch type", ' or not re.fullmatch(r"(?:0x)?0*2", fields[0])', ""),
        ("SerialTouch data", "fields[1] or not empty for fields, empty in serial", "not empty for fields, empty in serial"),
        ("SerialTouch missing quotes", "fields[1] or not empty for fields, empty in serial", "fields[1] for fields, empty in serial"),
        ("SerialTouch extra field", "len(fields) != 2 or not re.fullmatch", "len(fields) < 2 or not re.fullmatch"),
        ("missing Options", "if not options or any(", "if any("),
        ("Options overwrite", ' or not re.fullmatch(r"(?:0x)?0*2", fields[0])', ""),
        ("Options data", "fields[1] or not empty for fields, empty in options", "not empty for fields, empty in options"),
        ("Options missing quotes", "fields[1] or not empty for fields, empty in options", "fields[1] for fields, empty in options"),
        ("Options extra field", "len(fields) != 2 or not re.fullmatch", "len(fields) < 2 or not re.fullmatch"),
        ("unexpected touch value", "defaults.keys() | touch_rows", "defaults.keys()"),
        ("missing TouchEnable", "        if (default is None",
         "        if not rows:\n            continue\n        if (default is None"),
        ("duplicate TouchEnable", "len(rows) != 1", "not rows"),
        ("TouchEnable data", " or rows[0][0][1:] != data", ""),
        ("TouchEnable overwrite", 'not re.fullmatch(r"(?:0x)?0*3", rows[0][0][0])', "False"),
        ("TouchEnable data", "    if failed:\n        return 1", "    if failed:\n        return 0"),
        ("valid installer with Strings", '.lower() == "strings"', '.lower() == "stringz"'),
        ("valid installer with Strings", '            if sep:', '            if not sep:'),
        ("valid installer with Strings", """value[1:-1].replace('""', '"')""", "value"),
        ("valid installer with Strings", 'value.replace("%%", "%")', 'value'),
        ("delete TouchEnable through Strings", "strings.get(name.lower(), match[0])",
         "strings.get(name, match[0])"),
        ("valid installer with Strings", '            return "%"', '            return "%%"'),
        ("valid installer with Strings", "strings.get(name.lower(), match[0])",
         'strings.get(name.lower(), "")'),
        ("overwriting AddReg through Strings", 're.sub(r"%%|%([^%]+)%", resolve, line)', "line"),
    )
    failed = 0
    try:
        original = hdrcheck.check_serial_setting
        for name, (_, _, status, message) in cases.items():
            actual, messages = run(name, original)
            passed = actual == status and message in messages
            failed += not passed
            print("%s SerialTouch INF (%s)" % ("PASS" if passed else "FAIL", name))
            if not passed:
                print("  expected exit %d and %r, got %d and %r" %
                      (status, message, actual, messages))

        functions = (hdrcheck.inf_lines, hdrcheck.inf_sections, original)
        checker = "\n\n".join(getsource(fn) for fn in functions)
        for name, old, new in mutations:
            if name.startswith("SerialTouch"):
                altered = checker.replace(old, new, 1)
            elif name.startswith("Options") and checker.count(old) == 2:
                before, tail = checker.split("    options = ", 1)
                altered = before + "    options = " + replace(tail, old, new)
            else:
                altered = replace(checker, old, new)
            if altered == checker:
                raise AssertionError("Checker alteration did not apply: " + name)
            scope = vars(hdrcheck).copy()
            exec(compile(altered, hdrcheck.__file__, "exec"), scope)

            def altered_check():
                scope["ROOT"], scope["VXD_INF"] = hdrcheck.ROOT, hdrcheck.VXD_INF
                return scope["check_serial_setting"]()

            _, _, status, message = cases[name]
            try:
                actual, messages = run(name, altered_check)
                caught = actual != status or message not in messages
            except (FileNotFoundError, IndexError, KeyError, ValueError):
                # The unaltered checker must return a status and message for every fixture.
                caught = True
            failed += not caught
            print("%s SerialTouch INF altered copy (%s)" % ("PASS" if caught else "FAIL", name))
    finally:
        hdrcheck.ROOT, hdrcheck.VXD_INF = source_root, source_inf
    print("SerialTouch INF self-check: %d cases, %d altered copies, %d failed" %
          (len(cases), len(mutations), failed))
    return int(bool(failed))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
