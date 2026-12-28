# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile and replay the frozen NT registry and setting decisions."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
GOLDEN = "golden/nt-settings.tsv"
FREEZE = "9c85322d5b13fd95a544bb8f55cefa5b140b395e"
HOST = "src/host/nt/"
ENGINE = "src/common/winusbnt/"
PS2 = "src/input/ps2nt/"
SMB = "src/smbus/smbtpnt/"
HIDI = "src/i2c/i2chidnt/"


def lf(path):
    return path.read_bytes().replace(b"\r\n", b"\n")


def blob(path):
    data = lf(path)
    return hashlib.sha1(f"blob {len(data)}\0".encode() + data).hexdigest()


def once(data, old, new):
    if data.count(old) != 1:
        raise ValueError(f"expected one source anchor: {old!r}")
    return data.replace(old, new)


def match(data, pattern):
    found = re.findall(pattern, data, re.M)
    if len(found) != 1:
        raise ValueError(f"expected one source match: {pattern}")
    return found[0]


def function(data, name):
    return match(data, rf"(^[a-zA-Z][^\n]*\b{name}\([^;]*?\)\s*\{{(?:[^\n]*\}}\n|[\s\S]*?^\}}))")


def section(data, start, end):
    first = data.index(start)
    return data[first:data.index(end, first)]


def get(data, name):
    return match(data, rf'(OsGetConfig\("{name}", [^\n)]*\))')


class Build:
    def __init__(self, platform, work, mutation):
        self.platform = platform
        self.work = work
        self.mutation = mutation
        self.cases = []
        self.code = []

    def read(self, path):
        data = lf(self.platform / path).decode("ascii")
        if self.mutation and self.mutation[0] == path:
            data = once(data, *self.mutation[1:])
        return data

    def write(self, name, data):
        path = self.work / name
        path.write_text(data, encoding="ascii")
        return path

    def add(self, names, drivers, variants, phase, source, site, body):
        case = f"case_{len(self.cases)}"
        self.code.append(f"static void {case}(void)\n{{\n{body}\n}}")
        for name in names.split():
            for driver in drivers.split():
                for variant in variants.split():
                    self.cases.append((name, driver, variant, phase, source + ":" + site, case))

    def expr(self, names, drivers, variants, phase, source, site, value):
        self.add(names, drivers, variants, phase, source, site, f"    result({value});")

    def stage(self):
        ntos = self.read(HOST + "ntos.c")
        ntinput = self.read(HOST + "ntinput.c")
        service = self.read(HOST + "ntservice.c").split('#include "ntdrv.h"', 1)[1]
        reader = section(ntos, "UNICODE_STRING NtRegistryPath", "\n#endif")
        reader = once(reader, "    for (i = 0; Config[i].Name != NULL; i++) {",
                      "    if (!strcmp(Name, FixtureName())) {\n"
                      "        Taken = 1; DefaultValue = Default;\n"
                      "    }\n"
                      "    for (i = 0; Config[i].Name != NULL; i++) {")
        wdmids = self.read(HOST + "wdm/wdmids.c")
        self.write("readers.inc", "\n".join([
            reader, service, function(ntinput, "ClassParams"),
            section(ntinput, "static LONG MouSpeed", "\n#ifndef USB_WDM\n/* NT 3.1"),
            self.read(HOST + "hidin.c"),
            *[function(wdmids, name) for name in
              ("ReadId", "WdmFindRole", "CountFilter", "CountService", "MatchInstance")],
        ]))
        thidin = self.read(HOST + "test/thidin.c")
        tinput = self.read(HOST + "test/tinputops.c")
        self.write("stubs.inc", "\n".join([
            section(thidin, "static ULONG Now", "void UsbMemSet"),
            section(thidin, "/* what OsKbdInput", "static void ResetLog"),
            *[function(thidin, name) for name in
              ("UsbMemSet", "UsbMemCpy", "UsbMemCmp", "OsTimeMs", "OsLock", "OsUnlock",
               "OsAlloc", "OsFree", "OsWakeWorker", "UsbLog")],
            function(tinput, "TestInitUnicodeString"),
            function(tinput, "TestCreateRegistryKey"),
        ]) + "\n" + (HERE / "registry.inc").read_text(encoding="ascii"))
        self.decisions(ntos, ntinput)
        entries = ["    {" + ", ".join(f'"{part}"' for part in row[:-1]) +
                   f", {row[-1]}" + "}," for row in self.cases]
        self.write("decisions.inc", "\n".join(self.code + [
            "static const struct {",
            "    const char *name, *driver, *variant, *phase, *site;",
            "    void (*run)(void);",
            "} decisions[] = {",
            *entries,
            "};",
        ]) + "\n")
        ptp = ENGINE + "ptp.c"
        ptp_source = (self.write("ptp.c", self.read(ptp))
                      if self.mutation and self.mutation[0] == ptp else self.platform / ptp)
        return [ptp_source, self.platform / HOST / "hidparse.c"]

    def decisions(self, ntos, ntinput):
        all_drivers = "platps2 platsmb plathidi"
        both = "legacy wdm"
        legacy = HOST + "ntmain.c"
        wdm = HOST + "wdm/wdmmain.c"
        for variant, path in (("legacy", legacy), ("wdm", wdm)):
            self.expr("DebugLevel", all_drivers, variant, "start", path, "DriverEntry",
                      get(self.read(path), "DebugLevel"))
        self.expr("DebugPort", all_drivers, both, "start", HOST + "ntos.c",
                  "NtOsInit", get(ntos, "DebugPort"))
        for name, prefix in (("BootWaitMs", ""), ("NoPollTimer", "!"), ("TimerResolution", "!!")):
            self.expr(name, all_drivers, "legacy", "start", legacy, "DriverEntry",
                      prefix + get(self.read(legacy), name))
        self.expr("ClockCheck", "platps2 plathidi", "legacy", "runtime", HOST + "ntos.c",
                  "NtClockCheck", "!!" + get(ntos, "ClockCheck"))

        fields = {"Tap": "Tap", "TapTime": "TapMs", "Scroll": "ScrollMode", "Speed": "Speed",
                  "ScrollSpeed": "ScrollSpeed", "Accel": "Accel", "Swipe": "Swipe",
                  "TapDrag": "TapDrag", "EdgeScroll": "EdgeScroll"}
        for name, field in fields.items():
            for drivers, setup in (
                ("platps2", "PtpInitPad(&pad, 0, 1000, 0, 1000, 0, NULL, NULL);"),
                ("platsmb plathidi", "HID_PTP_LAYOUT layout = {0}; PtpInit(&pad, &layout);"),
            ):
                body = f"    PTP_STATE pad;\n    {setup}\n    result(pad.{field});"
                if name == "EdgeScroll" and drivers == "platps2":
                    body += ("\n    PtpInitPad(&pad, 0, 1000, 0, 1000, PTP_PAD_ONEFINGER, NULL, NULL);\n"
                             "    size_t used = strlen(Observation);\n"
                             "    snprintf(Observation + used, sizeof(Observation) - used, \"/%u\", pad.EdgeScroll);")
                self.add("Touchpad" + name, drivers, both, "device-init", ENGINE + "ptp.c", "Settings", body)

        for name, field in (("Speed", "Speed"), ("Accel", "Accel"),
                            ("InvertWheel", "InvWheel"), ("SwapButtons", "Swap")):
            prefix = "" if name == "Speed" else "!!"
            for drivers, variant in ((all_drivers, "legacy"), ("platsmb plathidi", "wdm")):
                self.add("Mouse" + name, drivers, variant, "runtime", HOST + "ntinput.c", "MouseSettings",
                         f"    MouseSettings();\n    result({prefix}Mou{field});")

        for name in ("DisableKeyboard", "DisableMouse"):
            drivers = "platps2 plathidi" if name.endswith("Keyboard") else all_drivers
            self.expr(name, drivers, "legacy", "start", HOST + "ntinput.c", "NtInputCreatePorts",
                      "!" + get(ntinput, name))
            path = HOST + "wdm/wdmhidi.c"
            self.expr(name, "plathidi", "wdm", "start", path, "Init", "!" + get(self.read(path), name))
        path = HOST + "wdm/wdmsmb.c"
        self.expr("DisableMouse", "platsmb", "wdm", "start", path, "Init",
                  "!" + get(self.read(path), "DisableMouse"))
        self.expr("ReportWheel", "platsmb plathidi", both, "runtime", HOST + "hidin.c",
                  "HidMouseHasWheel", "HidMouseHasWheel()")
        self.add("TouchHoldTime", "plathidi", both, "runtime", HOST + "hidin.c", "DigiReport",
                 """    HID_DEV dev = {0};
    HID_MOUSE_LAYOUT layout = {0};
    USB_MOUSE_EVENT event = {0};
    UCHAR buttons = 1, report = 0;
    layout.App = 0x000D0004;
    DigiReport(&dev, 0, &layout, &report, 1, &buttons, &event);
    result(TouchHold);""")
        path = HIDI + "i2chid.c"
        self.expr("TouchpadGestures", "plathidi", both, "device-init", path, "HidStart",
                  get(self.read(path), "TouchpadGestures") + " != 0")
        self.ps2()
        self.smb()
        self.enum_roles()

    def enum_roles(self):
        ps2 = match(self.read(HOST + "wdm/wdmps2.c"), r'PS2_FILTER\("(\*PNP0F13)"\)')
        smb = match(self.read(HOST + "wdm/wdmsmb.c"), r'SMB_ROLE\(L"(PCI[^"]+)"\)')
        hid = match(self.read(HOST + "wdm/wdmhidi.c"), r'\{ L"(PLATI2C[^"]+)", WDM_BUS')
        self.code.append(
            'static const char *const EnumIds[] = {' +
            ', '.join(f'"{value}"' for value in (ps2, smb, hid)) + '};')


    def ps2(self):
        path = PS2 + "ntps2.c"
        source = self.read(path)
        setup = function(source, "MouseSetup")
        init = function(source, "NtPs2Init")
        self.expr("Ps2Touchpad", "platps2", "legacy", "device-init", path, "MouseSetup",
                  get(setup, "Ps2Touchpad") + " != 0")
        guard = match(init, r"if \((mode == 0[^\n]*)\) \{")
        self.add("Ps2", "platps2", "legacy", "start", path, "NtPs2Init",
                 f"    ULONG mode = {get(init, 'Ps2')};\n    result(!({guard}));")
        rate = section(setup, "        static const UCHAR rates[]", "    }\n    Send(TRUE, 0xE6)")
        rate = once(rate, "SetRate(rate);", "fixture_rate = rate;")
        rate = once(rate, "Send(TRUE, 0xE8); Send(TRUE,", "fixture_resolution = (")
        for name, field in (("Ps2MouseRate", "rate"), ("Ps2MouseResolution", "resolution")):
            self.add(name, "platps2", "legacy", "device-init", path, "MouseSetup",
                     "    ULONG fixture_rate = 0, fixture_resolution = 0;\n" + rate +
                     f"    result(fixture_{field});")
        path = HOST + "wdm/wdmps2.c"
        self.expr("Ps2 Ps2Touchpad", "platps2", "wdm", "device-init", path, "FilterAttach",
                  match(self.read(path), r"f->Want = ([^\n;]+);"))

    def smb(self):
        path = SMB + "smbtp.c"
        source = self.read(path)
        init = function(source, "SmbusInit")
        self.code.append(function(source, "GetMode"))
        self.expr("Smbus", "platsmb", "legacy wdm", "start", path, "GetMode", "GetMode()")
        probes = [match(function(source, "DirectProbe"),
                        rf'if \(([^\n]+)\) Probe\(SMB_PAD_{pad}, ([^\n]+), NULL, NULL\);')
                  for pad in ("SYNAPTICS", "ELAN")]
        syn, elan = (f"({cond}) ? {addr} : 0" for cond, addr in probes)
        takeover = section(source, '    ov = OsGetConfig("SmbusTouchpad"', '    if (Probe(info.Kind')
        code = section(source, "#define RMI_ADDR", "#define ELAN_ADDR")
        code += match(source, r"^#define ELAN_ADDR[^\n]+") + "\n"
        self.code.append(code)
        self.code.append("enum { SMB_PAD_SYNAPTICS, SMB_PAD_ELAN };\n"
                         "static UCHAR takeover(int kind)\n{\n"
                         "    struct { int Kind; } info = { kind };\n"
                         "    ULONG ov;\n    UCHAR addr;\n" + takeover + "    return addr;\n}")
        direct = (f"    ULONG ov = {get(init, 'SmbusTouchpad')};\n"
                  '    char direct[24];\n'
                  '    if (!ov) strcpy(direct, "auto");\n'
                  f'    else snprintf(direct, sizeof(direct), "%u/%u", {syn}, {elan});\n')
        self.add("SmbusTouchpad", "platsmb", "legacy", "start/runtime", path,
                 "DirectProbe+SmbusTouchpadTakeOver", direct +
                 '    snprintf(Observation, sizeof(Observation), "%s;%u/%u", direct,\n'
                 '             takeover(SMB_PAD_SYNAPTICS), takeover(SMB_PAD_ELAN));')
        self.add("SmbusTouchpad", "platsmb", "wdm", "start", path, "DirectProbe", direct +
                 '    strcpy(Observation, direct);')
        owned = section(source, "#define SMB_OWNED_MAX", "#ifdef PLAT_SMB_WDM\nvoid SmbusSetOwned")
        self.code.append(owned.replace("#endif\n", "") + "\nstatic BOOLEAN SmbOwnedRead;\n" +
                         function(source, "ReadSmbOwned"))
        scan = match(init, r"if \((SmbOwnedCount == [^\n]*)\) \{")
        loop = match(init, r"for \(i = 0; (i < SMB_OWNED_MAX[^\n;]+); i\+\+\)")
        invalid = match(init, r"if \((key & [^\n]+)\) continue;")
        self.add("SmbOwnedCount", "platsmb", "legacy", "start", path, "SmbusInit",
                 f"""    ULONG i;
    SmbOwnedRead = FALSE;
    ReadSmbOwned();
    for (i = 0; {loop}; i++) {{}}
    if ({scan}) strcpy(Observation, "scan");
    else result(i);""")
        self.add(" ".join(f"SmbOwned{i}" for i in range(8)), "platsmb", "legacy", "start",
                 path, "SmbusInit", f"""    ULONG key;
    SmbOwnedRead = FALSE;
    ReadSmbOwned();
    key = SmbOwnedList[Name[strlen(Name) - 1] - '0'];
    if ({invalid}) strcpy(Observation, "rejected");
    else result(key);""")


def matrix():
    axes = (HERE / "inputs.txt").read_text(encoding="ascii").splitlines()
    groups = {}
    paths = []
    for line in axes:
        if not line or line.startswith("#"):
            continue
        record, *fields = line.split()
        if record == "cases":
            group, *cases = fields
            if group in groups:
                raise ValueError(f"duplicate case group: {group}")
            groups[group] = [tuple(case.split(":", 1)) for case in cases]
        elif record == "matrix":
            paths.append(fields)
        else:
            raise ValueError(f"unknown matrix record: {record}")
    rows = []
    for drivers, variants, keys, tests, *names in paths:
        for driver in drivers.split(","):
            for variant in variants.split(","):
                for key in keys.split(","):
                    for name in names:
                        for kind, payload in groups[tests]:
                            rows.append(f"{driver} {variant} {name} {key} {kind} {payload}")
    if not rows or len(rows) != len(set(rows)):
        raise ValueError("empty or duplicate matrix")
    return rows


def sources(platform):
    paths = set()
    for subtree in (HOST, ENGINE, PS2, SMB, HIDI, "src/common/smbus", "include"):
        paths.update(path.relative_to(platform).as_posix() for path in
                     (platform / subtree).glob("*") if path.suffix in (".c", ".h"))
    paths.update(path.relative_to(platform).as_posix() for path in
                 (platform / HOST / "wdm").glob("*") if path.suffix in (".c", ".h"))
    paths.update(HOST + path for path in ("build.py", "build_wdm.py",
                                         "test/thidin.c", "test/tinputops.c"))
    return sorted(paths)


def capture_header(platform):
    return (f"group=nt-settings freeze={FREEZE} blobs " +
            " ".join(f"platform/{path}={blob(platform / path)}" for path in sources(platform)) +
            f"\ninputs={blob(HERE / 'inputs.txt')}\n").encode("ascii")


def run(platform, rows, mutation=None):
    out = ROOT / "out"
    out.mkdir(exist_ok=True)
    with TemporaryDirectory(prefix="nt-settings.", dir=out) as tmp:
        work = Path(tmp)
        build = Build(platform, work, mutation)
        extra = build.stage()
        exe = work / "fixture"
        subprocess.run(["gcc", "-m32", "-fshort-wchar", "-DUSB_HARNESS", "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", "-I", work, "-I", platform / HOST,
                        "-I", platform / ENGINE, "-o", exe, HERE / "fixture.c", *extra],
                       check=True, env={**os.environ, "TMPDIR": tmp})
        body = subprocess.check_output([exe], input=("\n".join(rows) + "\n").encode("ascii"))
    if len(body.splitlines()) != len(rows):
        raise ValueError("expected one observation per matrix row")
    return b"driver\tvariant\tname\tpath\ttype\tinput\tconsumer-phase\tdecision\tdefault\tstored\teffective\tstatus\n" + body


def inventory(data):
    return f"{hashlib.sha256(data).hexdigest()}  {GOLDEN}\n".encode("ascii")


def checked_golden():
    data = lf(HERE / GOLDEN)
    if lf(HERE / "golden-sha256.txt") != inventory(data):
        raise ValueError("golden SHA-256 inventory differs")
    files = [p.relative_to(HERE).as_posix() for p in (HERE / "golden").rglob("*") if p.is_file()]
    if files != [GOLDEN]:
        raise ValueError("golden file set differs from inventory")
    return data


def compare(expected, actual):
    if expected == actual:
        return 0
    for line, (old, new) in enumerate(zip(expected.splitlines(), actual.splitlines()), 1):
        if old != new:
            print(f"replay differs at line {line}\nexpected {old.decode()}\nobserved {new.decode()}",
                  file=sys.stderr)
            break
    else:
        print("replay line count differs", file=sys.stderr)
    return 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--check-golden", action="store_true")
    modes.add_argument("--capture", type=Path, metavar="NEWDIR")
    modes.add_argument("--mutations", action="store_true")
    args = parser.parse_args()
    if args.check_golden:
        checked_golden()
        print("golden SHA-256 inventory verified")
        return 0
    platform = Path(os.environ["PLATFORMDIR"]).resolve(strict=True)
    if platform.name != "platform-9c85322" or (platform / ".git").exists():
        raise ValueError("PLATFORMDIR must name the platform-9c85322 export")
    frozen = checked_golden() if (HERE / GOLDEN).exists() or not args.capture else None
    header = capture_header(platform)
    if frozen is not None and not frozen.startswith(header):
        raise ValueError("PLATFORMDIR source/header blobs or inputs differ from the frozen capture")
    rows = matrix()
    settings = re.findall(r'^\s*\{ "([^"]+)",\s+L"', section(
        lf(platform / HOST / "ntos.c").decode("ascii"), "static CFG_ENTRY Config", "{ NULL"), re.M)
    keys = {tuple(row.split()[:4]) for row in rows}
    for driver in ("platps2", "platsmb", "plathidi"):
        for variant in ("legacy", "wdm"):
            for name in settings:
                for key in ("parameters", "service"):
                    if (driver, variant, name, key) not in keys:
                        raise ValueError(f"matrix omits {driver} {variant} {name} {key}")
    body = run(platform, rows)
    if frozen is not None and compare(frozen[len(header):], body):
        return 1
    if args.capture:
        dest = args.capture.resolve()
        defaults = {"RDC_SCRATCH": "C:/rdc-scratch", "RDC_VM": "C:/rdc-vm"} if os.name == "nt" else {}
        outside = [os.environ.get(name) or defaults.get(name) for name in ("RDC_SCRATCH", "RDC_VM")]
        allowed = [ROOT] + [Path(folder).resolve() for folder in outside if folder]
        if not any(base in dest.parents for base in allowed):
            raise ValueError("capture destination is outside the writable roots")
        dest.mkdir()
        (dest / "golden").mkdir()
        data = header + body
        (dest / GOLDEN).write_bytes(data.replace(b"\n", b"\r\n"))
        (dest / "golden-sha256.txt").write_bytes(inventory(data).replace(b"\n", b"\r\n"))
        print(f"captured {len(rows)} rows")
    elif args.mutations:
        for line in (HERE / "mutations.txt").read_text(encoding="ascii").splitlines():
            if not line or line.startswith("#"):
                continue
            label, path, old, new = line.split("\t")
            changed = run(platform, rows, (path, old, new))
            if compare(body, changed) != 1:
                raise ValueError(f"mutation survived: {label}")
            print(f"{label}: replay rejected (1)")
    else:
        print(f"replayed {len(rows)} rows")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        print(f"fixture: {exc}", file=sys.stderr)
        sys.exit(2)
