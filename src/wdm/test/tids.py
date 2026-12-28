# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the shipped and guest RDCTOUCH INF policies."""
from datetime import datetime, timezone
import importlib.util
from io import StringIO
from pathlib import Path
import re
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_ids import (HERE, HOSTED_95_INF, PICK_ID, check_ids, fields, read_sections,
                       touch_ids)
from mktestinf import OUT, test_ids, write_inf


class InfText(StringIO):
    def read_text(self, *, encoding):
        assert encoding == "ascii"
        return self.getvalue()


def section_bytes(data):
    # Windows reads a heading behind blanks or tabs as a heading too.
    blocks = re.split(rb"(?m)^(?=[ \t]*\[)", data)
    return {block.splitlines()[0].strip(): block for block in blocks[1:]}


def check_nt_sections(inf):
    baseline = Path(__file__).with_name("rdctouch-nt-sections.txt")
    expected = section_bytes(baseline.read_bytes())
    actual = section_bytes(inf)
    for heading, section in expected.items():
        assert actual.get(heading) == section, "NT section changed: " + heading.decode("ascii")
    assert b"DefaultDestDir = 12" in actual[b"[DestinationDirs]"].splitlines()
    # Setup prefers a section with an architecture suffix to the plain one, so
    # no install section may appear that the baseline does not hold.
    for heading in actual:
        assert heading in expected or not re.match(rb"(?i)\[rdc7?_install\.", heading), \
            "new NT section: " + heading.decode("ascii")


def check_settings_map(inf, section):
    table = (HERE.parent / "include/touch-settings.tsv").read_text(encoding="ascii")
    expected = {row.split("\t")[0].casefold() for row in table.splitlines()
                if row.startswith("Touch")}
    # Record 0002, section 24: DebugLevel is the driver's, not a touch table row.
    expected.add("debuglevel")
    params = section_bytes(inf)[section].decode("ascii")
    names = [fields(row)[2] for row in params.splitlines()[1:] if row]
    assert len(names) == len(expected) and set(names) == expected, section
    print("%d shared Parameters match the settings map, plus TouchNativeAuto" % len(names))


def reject(case, changed, *, test_inf=False, legacy=False, hosted95=False, reason=None,
           inventory=None):
    try:
        if inventory is None:
            check_ids(InfText(changed), test_inf=test_inf, legacy=legacy, hosted95=hosted95)
        else:
            check_ids(InfText(changed), inventory, test_inf=test_inf, legacy=legacy,
                      hosted95=hosted95)
    except ValueError as error:
        if reason:
            assert reason in str(error), (case, str(error))
        return str(error)
    raise AssertionError("accepted " + case)


def check_package_infs():
    nt = HERE / "rdctouch.inf"
    legacy = HERE / "rdctch9x.inf"
    raw = nt.read_bytes()
    parts = section_bytes(raw)
    failures = []
    if (b"[RDC_Install]" in parts or b"rdctch9x.sys" in raw or b"LayoutFile" in raw):
        failures.append("FAIL NT INF contains 98/Me installation material")
    if not legacy.is_file():
        failures.append("FAIL 98/Me INF is missing")
    elif b"Class       = HID\r\n" not in legacy.read_bytes():
        failures.append("FAIL 98/Me INF must select setup class HID")
    if failures:
        raise SystemExit("\n".join(failures))
    # Windows 2000 takes the undecorated section: every row installs RDC_Install,
    # and at least one binds an ID that a device can report. Its rows are one to
    # a line and unquoted: read_sections() knows neither quotes nor continuations.
    for line in parts[b"[RDC]"].splitlines():
        text = line.partition(b";")[0].rstrip()
        assert b'"' not in text and not text.endswith(b"\\"), line
    bound = []
    for row in read_sections(InfText(raw.decode("ascii")))["rdc"]:
        label, _, value = row.partition("=")
        entry = fields(value)
        assert label.strip().casefold() == "%devicename%" and len(entry) == 2 \
            and entry[0] == "rdc_install" and entry[1], row
        bound.append(entry[1].upper())
    assert set(bound) - {PICK_ID}
    assert parts[b"[RDC_Install.NT]"]
    print("PASS separate NT and 98/Me INFs and Windows 2000 fallback Models")


def check_hosted_95():
    check_settings_map(HOSTED_95_INF.read_bytes(), b"[RDC_95Params]")
    inf = HOSTED_95_INF.read_text(encoding="ascii")
    check_ids(InfText(inf), hosted95=True)
    hardware_line = "%DeviceName% = RDC_Install, USB\\VID_0430&PID_056A\n"
    for case, old, new, reason in (
            ("wrong DevLoader", "*WDMKIT", "*ntkern", "devloader,,*wdmkit"),
            ("wrong NTMPDriver", "HKR,,NTMPDriver,,RDCTOUCH.SYS",
             "HKR,,NTMPDriver,,HIDUSB.SYS", "ntmpdriver,,rdctouch.sys"),
            ("DestinationDirs", "[Manufacturer]",
             "[DestinationDirs]\nRDC_95Copy = 10,System32\\Drivers\n\n[Manufacturer]",
             "must omit DestinationDirs"),
            ("HIDCLASS source file", "[Manufacturer]",
             "[SourceDisksFiles]\nhidclass.sys = 1\n\n[Manufacturer]",
             "must omit SourceDisksFiles"),
            ("source disk", "[Manufacturer]",
             "[SourceDisksNames]\n1 = %Provider%,,,\n\n[Manufacturer]",
             "must omit SourceDisksNames"),
            ("retail HIDCLASS copy", "[RDC_Install]\n",
             "[RDC_Install]\nCopyFiles = RDC_95Copy\n",
             "must omit CopyFiles"),
            ("LayoutFile", "[Version]\n", "[Version]\nLayoutFile = layout.inf\n",
             "must omit LayoutFile"),
            ("extra hardware ID", hardware_line, hardware_line +
             hardware_line.replace("0430&PID_056A", "04F3&PID_2D4A"),
             "differs from the expected touch IDs"),
            ("wrong class", "Class       = HIDClass", "Class       = HID",
             "class must be hidclass"),
            ("missing hardware ID", hardware_line, "", "differs from the expected touch IDs"),
            ("generic compatible ID", hardware_line,
             hardware_line.replace(r"VID_0430&PID_056A", "Class_03"),
             "differs from the expected touch IDs"),
            ("missing ClassName string", 'ClassName  = "Human Interface Devices"\n', "",
             "must define ClassName once"),
            ("empty ClassName string", 'ClassName  = "Human Interface Devices"', 'ClassName  = ""',
             "ClassName must be exactly"),
            ("wrong ClassName caption", 'ClassName  = "Human Interface Devices"',
             'ClassName  = "Wrong caption"', "ClassName must be exactly"),
            ("ClassName string reference", 'ClassName  = "Human Interface Devices"',
             "ClassName  = %MissingCaption%", "ClassName must be exactly"),
            ("ClassName trailing text", 'ClassName  = "Human Interface Devices"',
             'ClassName  = "Human Interface Devices (RDC)"', "ClassName must be exactly"),
            ("ClassName extra field", 'ClassName  = "Human Interface Devices"',
             'ClassName  = "Human Interface Devices", extra', "ClassName must be exactly"),
            ("lower-case ClassName caption", 'ClassName  = "Human Interface Devices"',
             'ClassName  = "human interface devices"', "ClassName must be exactly"),
            ("invalid DriverVer", "DriverVer   = @DRIVER_VER@", "DriverVer   = invalid",
             "DriverVer must be")):
        assert old in inf, case
        altered = inf.replace(old, new, 1)
        if case == "retail HIDCLASS copy":
            altered += "\n[RDC_95Copy]\nhidclass.sys\n"
        reject(case, altered, hosted95=True, reason=reason)
        print("PASS hosted 95 rejects " + case)
    today = datetime.now(timezone.utc)
    stamped = inf.replace("@DRIVER_VER@", today.strftime("%m/%d/%Y,1.0.0.0"), 1)
    check_ids(InfText(stamped), hosted95=True)
    print("PASS hosted 95 accepts a stamped DriverVer")
    reject("impossible DriverVer date", inf.replace("@DRIVER_VER@", today.strftime("02/30/%Y,1.0.0.0"), 1),
           hosted95=True, reason="DriverVer must be")
    print("PASS hosted 95 rejects impossible DriverVer date")


# ---- the id list grammar, subsets and reservation (record 0030 sections 3.2 to 3.4) ----

def grammar_checks(ids):
    """Named checks of an id-grammar module; returns the names of those that fail."""
    failed = []

    def case(name, test):
        try:
            if not test():
                failed.append(name)
        except Exception as error:  # a mutant may raise where the module should not
            failed.append("%s (%s)" % (name, error))

    def rejects(text):
        try:
            ids.parse(text)
        except ValueError:
            return True
        return False

    full = ids.parse("USB\\VID_1209&PID_0007&REV_0100&MI_01 hosted\n")[0]
    case("REV and MI id kept whole",
         lambda: full.id == "USB\\VID_1209&PID_0007&REV_0100&MI_01" and
         full.key() == (0x1209, 7, 0x100, 1) and full.tags == ["hosted"])
    case("MI id kept whole", lambda: ids.parse("usb\\vid_1209&pid_0007&mi_00\n")[0].id ==
         "USB\\VID_1209&PID_0007&MI_00")
    case("REV id kept whole", lambda: ids.parse("USB\\VID_1209&PID_0007&REV_00ab\n")[0].rev ==
         0xAB)
    case("test-only line with REV and MI",
         lambda: ids.parse("test-only USB\\VID_1209&PID_0007&REV_0100&MI_01\n")[0].test)
    for name, text in (("MI before REV", "USB\\VID_1209&PID_0007&MI_01&REV_0100"),
                       ("three-digit REV", "USB\\VID_1209&PID_0007&REV_100"),
                       ("three-digit MI", "USB\\VID_1209&PID_0007&MI_001"),
                       ("five-digit PID", "USB\\VID_1209&PID_00070"),
                       ("unknown tag", "USB\\VID_1209&PID_0007 retail"),
                       ("repeated tag", "USB\\VID_1209&PID_0007 hosted,hosted"),
                       ("two spaces before the tags", "USB\\VID_1209&PID_0007  hosted"),
                       ("a leading space", " USB\\VID_1209&PID_0007"),
                       ("a tab after the tags", "USB\\VID_1209&PID_0007 hosted\t"),
                       ("a vertical tab between ids",
                        "USB\\VID_1209&PID_0007\vUSB\\VID_1209&PID_0008"),
                       ("trailing comma", "USB\\VID_1209&PID_0007 hosted,"),
                       ("a class id", "USB\\Class_03"),
                       ("duplicate id", "USB\\VID_1209&PID_0007\nusb\\vid_1209&pid_0007 hosted"),
                       ("test-only id also shipped",
                        "USB\\VID_1209&PID_0007\ntest-only USB\\VID_1209&PID_0007")):
        case("rejects " + name, lambda text=text: rejects(text + "\n"))
    listed = ids.parse("USB\\VID_04F3&PID_2D4A\nUSB\\VID_0430&PID_056A hosted\n"
                       "test-only USB\\VID_1209&PID_0005 hosted\n")
    untried = ids.parse("USB\\VID_04F3&PID_2D4A\nUSB\\VID_056A&PID_0010 untried\n")
    case("an untried id is in no ordinary subset",
         lambda: ids.subset(untried) == {"USB\\VID_04F3&PID_2D4A"}
         and ids.subset(untried, "untried") == {"USB\\VID_056A&PID_0010"})
    case("hosted subset is the tagged shipped ids",
         lambda: ids.subset(listed, "hosted") == {"USB\\VID_0430&PID_056A"})
    case("every shipped id is in the untagged subset",
         lambda: ids.subset(listed) == {"USB\\VID_04F3&PID_2D4A", "USB\\VID_0430&PID_056A"})
    # Section 3.4: reserving a function leaves its sibling; a revision only itself.
    mi0, mi1 = ids.node_ids(0x1209, 7, 0x100, 0), ids.node_ids(0x1209, 7, 0x100, 1)
    whole = ids.node_ids(0x1209, 7, 0x100)
    case("reserving MI_01 leaves MI_00 available",
         lambda: ids.reserved(mi1, ["USB\\VID_1209&PID_0007&MI_01"]) and
         not ids.reserved(mi0, ["USB\\VID_1209&PID_0007&MI_01"]))
    case("a whole-device id reserves no function node",
         lambda: ids.reserved(whole, ["USB\\VID_1209&PID_0007"]) and
         not ids.reserved(mi0, ["USB\\VID_1209&PID_0007"]))
    case("REV id reserves only its revision",
         lambda: ids.reserved(whole, ["USB\\VID_1209&PID_0007&REV_0100"]) and
         not ids.reserved(ids.node_ids(0x1209, 7, 0x200), ["USB\\VID_1209&PID_0007&REV_0100"]))
    case("a revisionless id reserves every revision",
         lambda: ids.reserved(ids.node_ids(0x1209, 7, 0x200), ["usb\\vid_1209&pid_0007"]))
    return failed


def mutant(name, old, new):
    source = (HERE.parent / "include" / "touch_ids.py").read_text(encoding="ascii")
    assert old in source, "the %s mutation did not apply" % name
    with TemporaryDirectory(dir=OUT) as temp:
        path = Path(temp) / ("touch_ids_%s.py" % name)
        path.write_text(source.replace(old, new, 1), encoding="ascii")
        spec = importlib.util.spec_from_file_location("touch_ids_" + name, path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
    return module


def check_grammar():
    failed = grammar_checks(touch_ids)
    if failed:
        raise SystemExit("\n".join("FAIL id grammar: " + name for name in failed))
    print("PASS id grammar, package subsets and reservation (record 0030 sections 3.2 to 3.4)")
    listed = touch_ids.read(HERE.parent / "include" / "touch-ids.txt")
    assert touch_ids.subset(listed, "hosted") == {"USB\\VID_0430&PID_056A"}
    assert touch_ids.subset(listed) == {"USB\\VID_04F3&PID_2D4A", "USB\\VID_0430&PID_056A"}
    print("PASS touch-ids.txt: two shipped ids, the CF-F3 alone hosted")
    for name, old, new, expected in (
            ("dropmi", 'self.id = match.group("id").upper()',
             'self.id = re.sub("(?i)&MI_[0-9A-F]{2}", "", match.group("id")).upper()',
             "MI id kept whole"),
            ("hostedall", "if (UNTRIED not in entry.tags if tag is None else tag in entry.tags)}", "if True}",
             "hosted subset is the tagged shipped ids"),
            ("revwide", "ids = {value.upper() for value in reserved_ids}",
             'ids = {value.upper() for value in reserved_ids} | {re.sub("&REV_[0-9A-F]{4}", "", '
             'value.upper()) for value in reserved_ids}', "REV id reserves only its revision")):
        failed = grammar_checks(mutant(name, old, new))
        if not any(item.startswith(expected) for item in failed):
            raise SystemExit("FAIL the %s mutation did not fail: %s (failed: %s)" %
                             (name, expected, failed))
        print("PASS the %s mutation fails: %s" % (name, expected))


def check_round_trip():
    """A REV and MI test-only id goes into the guest INF whole, in upper case, without tags."""
    fixture = ("USB\\VID_04F3&PID_2D4A\nUSB\\VID_0430&PID_056A hosted\n"
               "test-only USB\\VID_1209&PID_0005\n"
               "test-only usb\\vid_1209&pid_0007&rev_0100&mi_01 hosted\n")
    with TemporaryDirectory(dir=OUT) as temp:
        for legacy, name in ((False, "RDCTOUCH-TEST.INF"), (True, "rdctch9x.inf")):
            path = Path(temp) / name
            write_inf(path, test=True, legacy=legacy, ids_text=fixture)
            guest = path.read_text(encoding="ascii")
            assert "RDC_Install, USB\\VID_1209&PID_0007&REV_0100&MI_01\n" in guest, name
            assert "hosted" not in guest.split("[Strings]")[0].lower(), name
            check_ids(InfText(guest), InfText(fixture), test_inf=True, legacy=legacy)
            reject("a guest INF missing the function id",
                   guest.replace("USB\\VID_1209&PID_0007&REV_0100&MI_01", "USB\\VID_1209&PID_0007"),
                   test_inf=True, legacy=legacy, inventory=InfText(fixture),
                   reason="differs from the expected touch IDs")
    print("PASS a test-only REV and MI id round-trips through mktestinf.py into both guest INFs")
    hosted = HOSTED_95_INF.read_text(encoding="ascii")
    untagged = fixture.replace("PID_056A hosted", "PID_056A")
    reject("a list with no hosted id", hosted, hosted95=True, inventory=InfText(untagged),
           reason="hosted tag")
    retagged = fixture.replace("PID_056A hosted", "PID_056A").replace(
        "USB\\VID_04F3&PID_2D4A", "USB\\VID_04F3&PID_2D4A hosted")
    reject("the hosted INF against another hosted subset", hosted, hosted95=True,
           inventory=InfText(retagged), reason="differs from the expected touch IDs")
    print("PASS the hosted 95 INF follows the hosted tag")


def check_compatible_slot():
    """An id moved into another row's compatible-id field no longer binds as a hardware id."""
    rows = re.compile(r"(%DeviceName% = \w+, USB\\VID_04F3&PID_2D4A)\n"
                      r"%DeviceName% = \w+, (USB\\VID_0430&PID_056A)\n")
    for path, legacy in ((HERE / "rdctouch.inf", False), (HERE / "rdctch9x.inf", True)):
        text = path.read_text(encoding="ascii")
        moved, count = rows.subn(r"\1, \2\n", text)
        assert count, path.name
        reject(path.name + " with a shipped id in a compatible-id field", moved, legacy=legacy,
               reason="a row of its own")
    print("PASS a shipped id in a compatible-id field rejected")


def main():
    OUT.mkdir(exist_ok=True)
    check_grammar()
    check_round_trip()
    check_compatible_slot()
    check_hosted_95()
    OUT.mkdir(exist_ok=True)
    check_package_infs()
    path = HERE / "rdctouch.inf"
    raw = path.read_bytes()
    check_nt_sections(raw)
    print("NT sections match the baseline")
    try:
        check_nt_sections(raw.replace(b"[Version]", b" \t[RDC_Install.NTx86]\r\nX=1\r\n[Version]", 1))
    except AssertionError as error:
        assert "RDC_Install.NTx86" in str(error)
    else:
        raise AssertionError("an indented NT install section was accepted")
    print("Indented NT install section rejected")
    check_settings_map(raw, b"[RDC_Params]")
    legacy_raw = (HERE / "rdctch9x.inf").read_bytes()
    check_settings_map(legacy_raw, b"[RDC_98Params]")
    inf = path.read_text(encoding="ascii")
    legacy_inf = legacy_raw.decode("ascii").replace("\r\n", "\n")
    check_ids(InfText(inf))
    for case, old, new, reason in (
            ("missing NT CopyFiles", "CopyFiles = RDC_Copy\n", "", "[RDC_Install.NT]"),
            ("extra Windows 7 CopyFiles", "[RDC7_Install.NT]\n", "[RDC7_Install.NT]\nCopyFiles = Wrong\n",
             "[RDC7_Install.NT]"),
            ("wrong NT copy section", "[RDC_Copy]\nrdctouch.sys\n", "[RDC_Copy]\nwrong.sys\n", "[RDC_Copy]"),
            ("wrong NT copy destination", "DefaultDestDir = 12\n", "DefaultDestDir = 11\n", "[DestinationDirs]"),
            ("wrong explicit NT copy destination", "DefaultDestDir = 12\n",
             "DefaultDestDir = 12\nRDC_Copy = 11\n", "[DestinationDirs]")):
        assert old in inf, case
        reject(case, inf.replace(old, new, 1), reason=reason)
    print("PASS NT CopyFiles, copy section and destination")
    check_ids(InfText(legacy_inf), legacy=True)
    with TemporaryDirectory(dir=OUT) as temp:
        guest_path = Path(temp) / "RDCTOUCH-TEST.INF"
        write_inf(guest_path, test=True)
        guest_raw = guest_path.read_bytes()
        guest = guest_path.read_text(encoding="ascii")
        legacy_path = Path(temp) / "rdctch9x.inf"
        write_inf(legacy_path, test=True, legacy=True)
        legacy_guest = legacy_path.read_text(encoding="ascii")
    for contents in (guest, legacy_guest):
        assert re.search(r"^DriverVer\s*= \d{2}/\d{2}/\d{4},1\.0\.0\.0$", contents, re.M)
    check_ids(InfText(guest), test_inf=True)
    check_ids(InfText(legacy_guest), legacy=True, test_inf=True)
    for row in ("", "AddService = WrongService, 0x00000002\n", "AddService = , 0\n"):
        altered = guest.replace("AddService = , 0x00000002\n", row)
        assert altered != guest
        reject("incorrect NT guest null service", altered, test_inf=True,
               reason="[RDC_Control.NT.Services]")
    print("PASS deleted or changed NT guest null-service directive rejected")
    for label, contents, test_inf in (("shipped 98/Me INF", legacy_inf, False),
                                      ("guest 98/Me INF", legacy_guest, True)):
        bare = contents.replace("[Version]\n", "[Version]\nCatalogFile = rdctouch.cat\n", 1)
        reject(label + " with CatalogFile", bare, test_inf=test_inf, legacy=True, reason="CatalogFile")
        wrong_class = contents.replace("Class       = HID\n", "Class       = HIDClass\n")
        reject(label + " with HIDClass", wrong_class, test_inf=test_inf, legacy=True, reason="class must be hid")
        assert "[RDC_98Copy]\nrdctouch.sys,rdctch9x.sys\n" in contents
        assert "[SourceDisksFiles]\nrdctch9x.sys = 1\n" in contents
    print("PASS shipped and guest 98/Me INFs copy RDCTCH9X.SYS with the HID class and no catalog")

    # Remove only the generated model rows and appended guest sections.
    ids = (HERE.parent / "include/touch-ids.txt").read_text(encoding="ascii")
    guest_ids = [id_.encode("ascii") for id_ in test_ids(ids)]
    guest_nt, _, _ = guest_raw.partition(b"\r\n[RDC_Control]\r\n")
    guest_nt = b"".join(row for row in guest_nt.splitlines(keepends=True)
                       if not row.startswith(b"%DeviceName% = RDC_Control, ")
                       and not any(row.endswith(b", " + id_ + b"\r\n") for id_ in guest_ids))
    check_nt_sections(guest_nt)
    print("Guest NT sections match the baseline after removing guest bindings")

    hid_cases = (
        ("missing HID file copy", "RDC_98Copy, RDC_98HidCopy", "RDC_98Copy",
         "must copy HIDCLASS.SYS and HIDPARSE.SYS"),
        ("missing layout files", "layout.inf, layout1.inf, layout2.inf", "layout.inf",
         "LayoutFile must list"),
        ("HIDUSB copy", "hidparse.sys,,,0x22", "hidusb.sys,,,0x22",
         "must copy HIDCLASS.SYS and HIDPARSE.SYS"),
        ("HID file without version protection", "hidclass.sys,,,0x22", "hidclass.sys,,,2",
         "must copy HIDCLASS.SYS and HIDPARSE.SYS"),
        ("package supplies HIDCLASS", "rdctch9x.sys = 1", "rdctch9x.sys = 1\nhidclass.sys = 1",
         "must come from the Windows layout"),
    )
    for label, contents, test_inf in (("shipped 98/Me INF", legacy_inf, False), ("guest 98/Me INF", legacy_guest, True)):
        for case, before, after, reason in hid_cases:
            changed = contents.replace(before, after, 1)
            assert changed != contents, case
            error = reject(label + " " + case, changed, test_inf=test_inf, legacy=True, reason=reason)
            if case == "missing HID file copy":
                print("Altered %s rejected: %s" % (label, error))

    native = "%DeviceName% = RDC7_Install,"
    plain = "%DeviceName% = RDC_Install,"
    binding = re.search(r"^%DeviceName% = RDC_Install, [^;\s]+", inf, re.M)[0]
    cases = [
        ("wrong ID", inf.replace(binding, binding[:-1] + "0", 1)),
        ("missing ID", inf.replace(binding, "", 1)),
        ("duplicate ID", inf.replace(binding, binding + "\n" + binding, 1)),
        ("test-only ID", inf.replace(binding, plain + r" USB\VID_1209&PID_0005", 1)),
        ("native on fallback", inf.replace(plain, native, 1)),
        ("fallback service on Windows 7",
         inf.replace("0x00000002, RDC7_Service", "0x00000002, RDC_Service")),
        ("native service on fallback",
         inf.replace("0x00000002, RDC_Service", "0x00000002, RDC7_Service")),
        ("fallback AddReg on Windows 7",
         inf.replace("RDC_Params, RDC_NativeDefault", "RDC_Params, RDC_TranslateDefault")),
        ("Windows 7 automatic value",
         inf.replace("TouchNativeAuto, 0x00010001, 1", "TouchNativeAuto, 0x00010001, 0")),
        ("fallback automatic value",
         inf.replace("TouchNativeAuto, 0x00010001, 0", "TouchNativeAuto, 0x00010001, 1")),
        ("TouchNative without NOCLOBBER",
         inf.replace("TouchNative, 0x00010003, 0", "TouchNative, 0x00010001, 0")),
        ("TouchNative defaults to forced mode",
         inf.replace("TouchNative, 0x00010003, 0", "TouchNative, 0x00010003, 1")),
        ("service omits RDC_Params",
         inf.replace("RDC_Params, RDC_NativeDefault", "RDC_NativeDefault")),
    ]
    for decoration in ("NTx86.6.1.1", "NTamd64.6.1.1"):
        block = re.search(r"^\[RDC\." + re.escape(decoration) + r"\]\n[^\[]+", inf, re.M)[0]
        cases.extend([
            ("missing " + decoration, inf.replace(block, "").replace(", " + decoration, "")),
            ("plain install on " + decoration, inf.replace(block, block.replace(native, plain))),
        ])
    for decoration in ("NTx86.6.2", "NTamd64.6.2"):
        heading = "[RDC." + decoration + "]"
        cases.extend([
            ("missing empty " + decoration, inf.replace(heading, "")),
            ("missing decoration " + decoration, inf.replace(", " + decoration, "")),
            ("binding on " + decoration, inf.replace(heading, heading + "\n" + binding)),
        ])
    for case, changed in cases:
        assert changed != inf, case
        reject(case, changed)

    loader = "HKR,,DevLoader,,*ntkern\n"
    altered = legacy_inf.replace(loader, "", 1)
    assert altered != legacy_inf
    error = reject("missing DevLoader", altered, legacy=True, reason="HKR,,devloader")
    print("Altered INF rejected: " + error)
    setting = "TouchScrollStep, 3, 28, 0a, 00, 00"
    legacy_cases = (
        ("9x Parameters DWORD flag", "0x00010001, 28, 0a, 00, 00", "unsupported 9x AddReg flag"),
        ("9x Parameters byte order", "3, 0a, 28, 00, 00", "match the NT fallback"),
        ("9x Parameters without NOCLOBBER", "1, 28, 0a, 00, 00", "NOCLOBBER flags"),
        ("9x Parameters short data", "3, 28, 0a, 00", "must be four binary bytes"),
    )
    for case, replacement, reason in legacy_cases:
        altered = legacy_inf.replace(setting, "TouchScrollStep, " + replacement, 1)
        assert altered != legacy_inf, case
        error = reject(case, altered, legacy=True, reason=reason)
        if case == "9x Parameters DWORD flag":
            print("Altered INF rejected: " + error)
    failures = []
    for case, row in (("missing disk 1", ""), ("unused disk 2", "1 = %Provider%,,,\n2 = %Provider%,,,\n")):
        changed = legacy_inf.replace("1 = %Provider%,,,\n", row, 1)
        assert changed != legacy_inf, case
        try:
            reject(case, changed, legacy=True, reason="SourceDisksNames")
        except AssertionError as error:
            failures.append(str(error))
    if failures:
        raise SystemExit("\n".join(failures))
    print("PASS missing and unused 98/Me source disks rejected")
    print("INF binding, policy and settings cases passed")


if __name__ == "__main__":
    main()
