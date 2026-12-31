# SPDX-License-Identifier: GPL-2.0-or-later
"""Check NT, 95, 98 and Me registry setting names, readers, package coverage and documentation."""
import argparse
import csv
from collections import defaultdict
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "src/include"), str(ROOT / "src/nt")]
import build as nt_build
import build_wdm as wdm_build
from gen_rdchset import agent_touch_settings, header, legacy_images, settings, w2k_images
from platform_paths import moved_paths

SERVICES = {"rdcps2": "ps2", "rdcsmb": "smb", "rdchidi": "hidi", "rdctser": "tser"}
PACKAGES = {
    **{f"{service.upper()}.{extension}": image
       for service, image in SERVICES.items() for extension in (("REG", "INI") if image == "tser" else ("INF", "REG", "INI"))},
    "RDCSMOU.INF": "smb",
    "RDCSKBD.INF": "smb",
    "RDCHIDK.INF": "hidi",
    "RDCHIDM.INF": "hidi",
}
TOKENS = re.compile(r'"(?:\\.|[^"\\])*"|' + r"'(?:\\.|[^'\\])*'|//[^\n]*|/\*.*?\*/", re.S)
# Consume other tokens so text inside a C string cannot stand in for a call.
CALLS = re.compile(r'\b(OsGetConfig|RdcGetConfig)\s*\(\s*(?:"(\w+)"|(RDC_SET_\w+)\b)|' +
                   r'\b(NtClockCheck)\s*\(\s*\)|' +
                   TOKENS.pattern, re.S)
PARAMETERS = re.compile(r"^parameters(?:\\|$)", re.I)
SERVICE_PARAMETERS = re.compile(r"\\services\\([^\\]+)\\parameters(?:\\|$)", re.I)
BUILDS = {"legacy": nt_build.IMAGES, "wdm": wdm_build.IMAGES}
BUILD_SYSTEMS = {"legacy": "legacy NT", "wdm": "Windows 2000 to 7"}
# Both pinned entry points call NtOsInit, which reads DebugPort in ntos.c.
# Legacy ntmain.c and WDM wdmmain.c read DebugLevel; only ntmain.c reads
# the boot wait and timer settings. ClockCheck requires a legacy image
# call to NtClockCheck. Config[] entries alone do not establish a consumer.
HOST_READS = {
    "legacy": ("DebugPort", "DebugLevel", "BootWaitMs", "NoPollTimer", "TimerResolution"),
    "wdm": ("DebugPort", "DebugLevel"),
}
BUILD_DEFINES = {"USB_WDM", "USB_HARNESS", "RDC_WDM_PINCH", "PLAT_HIDI_TOUCH",
                 *wdm_build.IMAGE_DEFINES.values()}
CONDITIONAL = re.compile(r"^\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)")


def split_inf(line):
    return [part.strip().strip('"') for part in next(csv.reader([line], skipinitialspace=True))]


def inf_writes(lines, values=False):
    sections = {}
    section = ""
    for number, line in lines:
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1].lower()
        else:
            sections.setdefault(section, []).append((number, line))
    owners = {}
    for section, entries in sections.items():
        for _, line in entries:
            key, sep, value = line.partition("=")
            if sep and key.strip().lower() == "addservice":
                fields = split_inf(value)
                if len(fields) >= 3 and fields[0].lower() in SERVICES:
                    owners.setdefault(fields[2].lower(), set()).add(SERVICES[fields[0].lower()])
    relative = {}
    for section, images in owners.items():
        for _, line in sections.get(section, ()):
            key, sep, value = line.partition("=")
            if sep and key.strip().lower() == "addreg":
                for entry in split_inf(value):
                    relative.setdefault(entry.lower(), set()).update(images)

    for section, entries in sections.items():
        for number, line in entries:
            if not re.match(r"^HK(?:R|LM)\s*,", line, re.I):
                continue
            fields = split_inf(line)
            if len(fields) < 3 or not fields[2]:
                continue
            root, key, name = fields[:3]
            extra = (fields[4] if len(fields) > 4 else None,) if values else ()
            if root.upper() == "HKR" and PARAMETERS.match(key):
                for image in sorted(relative.get(section, ())):
                    yield (number, image, name, *extra)
                if section not in relative:
                    yield (number, None, name, *extra)
            elif root.upper() == "HKLM":
                match = SERVICE_PARAMETERS.search("\\" + key)
                if match and match[1].lower() in SERVICES:
                    yield (number, SERVICES[match[1].lower()], name, *extra)


def installer_writes(path, values=False):
    """(line, image, name) of each Parameters value; with values, its text too."""
    lines = [(number, line.strip()) for number, line in
             enumerate(path.read_text(encoding="ascii").splitlines(), 1)
             if line.strip() and not line.lstrip().startswith(";")]
    if path.suffix.lower() == ".inf":
        yield from inf_writes(lines, values)
        return
    image = None
    for number, line in lines:
        if line.startswith(("[", "\\")):
            match = SERVICE_PARAMETERS.search(line.rstrip("]"))
            image = SERVICES.get(match[1].lower()) if match else None
        elif image and "=" in line:
            name, value = (part.strip() for part in line.split("=", 1))
            yield (number, image, name.strip('"'), *((value,) if values else ()))


def dword_value(text):
    """The number an installer line writes: INF 0x..., REG dword:..., REGINI REG_DWORD 0x..."""
    if text is None:
        return None
    text = text.strip()
    try:
        if text.lower().startswith("dword:"):
            return int(text[6:], 16)
        if text.upper().startswith("REG_DWORD"):
            return int(text[9:].strip(), 0)
        return int(text, 0)
    except ValueError:
        return None


def image_sources():
    moved = moved_paths()
    sources = defaultdict(set)
    for build, images in BUILDS.items():
        for image in images:
            for folder, name in nt_build.image_sources(image):
                path = f"src/{folder}/{name}"
                sources[moved.get(path, path)].add((build, image.function))
    return sources


def condition(directive, expression, defines):
    if directive in {"ifdef", "ifndef"}:
        expression = ("!" if directive == "ifndef" else "") + f"defined({expression})"
    if expression in {"0", "1"}:
        return expression == "1"
    match = re.fullmatch(r"(!?)\s*defined(?:\s*\(\s*(\w+)\s*\)|\s+(\w+))", expression)
    if match:
        flag = match[2] or match[3]
        if flag in BUILD_DEFINES:
            return (flag in defines) != bool(match[1])
    return None


def build_source(source, build, image):
    # Follow the image and build flags. An unrelated condition may vary
    # between kits or architectures, so keep both branches in the scan.
    defines = set()
    if build == "wdm":
        defines.update(("USB_WDM", "RDC_WDM_PINCH"))
        image_define = wdm_build.IMAGE_DEFINES.get("rdc" + image)
        if image_define:
            defines.add(image_define)
    if image == "hidi":
        defines.add("PLAT_HIDI_TOUCH")
    active = True
    stack = []
    for line in source.splitlines(keepends=True):
        match = CONDITIONAL.match(line)
        if not match:
            if active:
                yield line
            continue
        directive, expression = match.groups()
        if directive in {"if", "ifdef", "ifndef"}:
            test = condition(directive, expression.strip(), defines)
            stack.append((active, test is not True))
            active = active and test is not False
        elif directive == "endif":
            active, _ = stack.pop()
        else:
            parent, remaining = stack[-1]
            test = True if directive == "else" else condition(directive, expression.strip(), defines)
            active = parent and remaining and test is not False
            stack[-1] = parent, remaining and test is not True


def touch_reads(hid, host, build, serial=False):
    # TouchHost passes its setting names to the HID image's registry callback.
    callback_name = "TouchSetting" if serial else "TouchConfig"
    lookup = r"ReadValue\(\(HANDLE\)Context,\s*wide," if serial else r"RdcGetConfig\s*\(\s*Name\s*,"
    callback = re.search(rf"^static long {callback_name}\([^\n]+\)\s*\{{(.*?)^\}}", hid, re.M | re.S)
    if not callback or not re.search(lookup, callback[1]):
        return
    table = re.search(r"\bsettings\[\]\s*=\s*\{(.*?)^\};", host, re.M | re.S)
    if (table and re.search(rf"\bTouchHostLoadConfig\([^,]+,\s*{callback_name}\s*,", hid)
            and re.search(r"\breader\(ctx,\s*settings\[i\]\.name\s*,", host)):
        for name in re.findall(r'\{\s*"(\w+)"\s*,', table[1]):
            # TouchConfig returns the default for TouchFeedback, sends
            # TouchHoldTime to the host, and looks up TouchNative on WDM
            # only (on Windows 7). Other table names use the winhid cache.
            if (name != "TouchFeedback" and (serial or name != "TouchHoldTime") and
                    (name != "TouchNative" or build == "wdm")):
                yield name
    if re.search(rf"\bTouchHostEnabled\(\s*{callback_name}\s*,", hid):
        enabled = re.search(r"^int TouchHostEnabled\([^\n]+\)\s*\{(.*?)^\}", host, re.M | re.S)
        if enabled:
            yield from re.findall(r'\breader\(ctx,\s*"(\w+)"\s*,', enabled[1])


def stick_reads(active, tpoint):
    # TpHostSettings reads the Stick rows by name from tpoint.c's table,
    # through a callback that hands the name to RdcGetConfig.
    call = re.search(r"\bTpHostSettings\s*\(\s*[^,]+,\s*(\w+)\s*,", active)
    if not call:
        return
    callback = re.search(r"^static wh_u32 " + call[1] + r"\([^\n]+\)\s*\{(.*?)^\}", active, re.M | re.S)
    table = re.search(r"\bHostNames\[TP_SETTING_COUNT\]\s*=\s*\{(.*?)^\};", tpoint, re.M | re.S)
    if (callback and table and re.search(r"\bRdcGetConfig\s*\(\s*Name\s*,", callback[1]) and
            re.search(r"\bGet\(Ctx,\s*HostNames\[i\]\.Name\s*,", tpoint)):
        yield from re.findall(r'\{\s*"(\w+)"\s*,\s*[01]\s*\}', table[1])


def check(root, report_missing):
    include = root / "src/include"
    output = include / "rdchset.h"
    errors = []
    try:
        expected = header(include)
        rows = {row["name"].lower(): row for row in settings(include)}
    except ValueError as error:
        print(error, file=sys.stderr)
        return True
    if not output.is_file() or output.read_bytes() != expected:
        errors.append("rdchset.h is stale. Run src/include/gen_rdchset.py.")
    agent_reader = (root / "src/win32/sertouch.c").read_text(encoding="ascii")
    serial_reader = (root / "src/win32/rdchmon/monserial.c").read_text(encoding="ascii")
    for source, symbols in ((agent_reader, ("RDC_SET_AGENT_TOUCH", "RDC_SET_TouchEnable")),
                            (serial_reader, ("RDC_SET_SerialTouch",))):
        for symbol in symbols:
            if not re.search(r"\b" + symbol + r"\b", source):
                errors.append(f"RDCHMON does not use generated setting {symbol}")
    core_config = (root / "src/core/touch/core/twcfg.c").read_text(encoding="ascii")
    core_names = core_config.split("tw_config_names[] = {", 1)[1].split("};", 1)[0]
    for row in agent_touch_settings(include):
        if f'"{row["touchwin_name"]}"' not in core_names:
            errors.append(f'{row["name"]}: missing serial engine setting {row["touchwin_name"]}')
    allowed = {name: {"legacy": legacy_images(row), "wdm": w2k_images(row)}
               for name, row in rows.items()}
    docs = {}
    without_effect = {}
    driver_written = set()
    for row in rows.values():
        path = row["doc"]
        if path not in docs:
            page = root / path
            docs[path] = page.read_text(encoding="ascii") if page.is_file() else ""
            section = re.search(r"^#+ What the drivers write themselves\s*\n(.*?)(?=^#|\Z)",
                                docs[path], re.M | re.S)
            if section:
                driver_written.update(name.lower() for name in re.findall(r"\x60(\w+)\x60", section[1]))
            sections = re.findall(r"^#+ [^\n]+ with no effect yet\s*\n(.*?)(?=^#|\Z)",
                                  docs[path], re.M | re.S)
            without_effect[path] = {name for section in sections for name in
                                    re.findall(r"^\|\s*`(\w+)`\s*\|", section, re.M)}
        if not re.search(r"\b" + re.escape(row["name"]) + r"\b", docs[path]):
            errors.append(f"{path}: {row['name']} is undocumented")
        elif row["reader"] == "later" and row["name"] not in without_effect[path]:
            errors.append(f"{path}: {row['name']} is not marked as having no effect yet")

    for row in rows.values():
        defaults = row["default"].split(";")
        if "unset" in defaults:
            if (row["type"] != "dword" or len(defaults) != 1 or
                    int(row["min"], 0) <= 0xFFFFFFFF <= int(row["max"], 0)):
                errors.append(f"{row['name']}: default unset needs a dword whose range excludes 0xFFFFFFFF")

    units = image_sources()
    tpoint_source = TOKENS.sub(lambda m: m[0] if m[0].startswith('"') else " ",
                               (root / "src/core/ps2/tpoint.c").read_text(encoding="ascii"))
    hid = "src/core/hid/nt/hidin.c"
    touch_host = "src/core/touch/host/touchhost.c"
    smbtp = "src/core/smbus/nt/smbtp.c"
    sources = {}
    reads = defaultdict(set)

    def check_read(path, call, name):
        row = rows.get(name.lower())
        if row is None:
            errors.append(f"{path}: {call} setting {name} is unknown")
            return
        reader = row["reader"]
        # "stored": the program checks the range itself, whichever call reads it
        if reader not in {"RdcGetConfig": {"winhid", "stored"}, "OsGetConfig": {"host", "stored"}}[call]:
            errors.append(f"{path}: {call} setting {name} has reader {reader}")

    source_dirs = [root / "src/nt", *(root / "src/core").glob("*/nt"), root / "src/core/ps2",
                   root / "src/core/touch/host"]
    for directory in source_dirs:
        for path in sorted(directory.glob("*") if directory == root / "src/core/ps2"
                           else directory.rglob("*")):
            if path.suffix.lower() not in {".c", ".h", ".inc"} or "test" in path.relative_to(directory).parts:
                continue
            content = TOKENS.sub(lambda m: ("\n" * m[0].count("\n") or " ") if m[0].startswith("/") else m[0],
                                 path.read_text(encoding="ascii"))
            relative = path.relative_to(root).as_posix()
            sources[relative] = content
            for call, literal, constant, _ in CALLS.findall(content):
                if call:
                    check_read(relative, call, literal or constant.removeprefix("RDC_SET_"))

    for build, images in BUILDS.items():
        for image in images:
            key = build, image.function
            # RDCTSER shares the debug settings reader and supplies its own startup.
            host_reads = ("DebugPort", "DebugLevel") if image.function == "tser" else HOST_READS[build]
            reads[key].update(name.lower() for name in host_reads)
            for relative, content in sources.items():
                if key not in units[relative]:
                    continue
                active = "".join(build_source(content, *key))
                for call, literal, constant, clock_check in CALLS.findall(active):
                    if clock_check and build == "legacy":
                        reads[key].add("clockcheck")
                    elif call:
                        name = literal or constant.removeprefix("RDC_SET_")
                        # PS/2 supplies its own mouse wheel capability,
                        # leaving the HID wheel callback unset.
                        if relative == hid and name == "ReportWheel" and image.function == "ps2":
                            continue
                        reads[key].add(name.lower())
                for name in stick_reads(active, tpoint_source):
                    check_read(relative, "RdcGetConfig", name)
                    reads[key].add(name.lower())
                if relative == hid and key in units[touch_host]:
                    for name in touch_reads(active, sources.get(touch_host, ""), build):
                        check_read(hid, "RdcGetConfig", name)
                        reads[key].add(name.lower())
                if relative == "src/nt/img_tser.c" and key in units[touch_host]:
                    reads[key].update(name.lower() for name in
                                      touch_reads(active, sources[touch_host], build, serial=True))
                    reads[key].update(name.lower() for name in re.findall(
                        r'\bReadValue\(key,\s*L"(\w+)",\s*REG_SZ\s*,', active))
                # The legacy ownership reader constructs SmbOwned0 through
                # SmbOwned7 for the variable-name OsGetConfig call.
                if (relative == smbtp and '"SmbOwned%u"' in active and
                        re.search(r"\bOsGetConfig\s*\(\s*name\s*,", active)):
                    for i in range(8):
                        name = f"SmbOwned{i}"
                        check_read(smbtp, "OsGetConfig", name)
                        reads[key].add(name.lower())

    for name, row in rows.items():
        if row["reader"] == "winhid":
            for image in sorted(set(row["nt_images"].split(",")) - {"-"}):
                expected = [build for build in BUILDS if image in allowed[name][build]]
                missing_builds = [build for build in expected if name not in reads[build, image]]
                if missing_builds:
                    system = "" if missing_builds == expected else f" on {BUILD_SYSTEMS[missing_builds[0]]}"
                    errors.append(f"{row['name']} has no RdcGetConfig call in {image}{system}")
    coverage = defaultdict(set)
    for path in sorted((root / "src/nt/inf").iterdir()):
        extension = path.suffix.lower()
        if extension not in {".reg", ".ini", ".inf"}:
            continue
        build = "wdm" if extension == ".inf" else "legacy"
        for number, image, name, value in installer_writes(path, values=True):
            row = rows.get(name.lower())
            if row and row["default"] == "unset" and dword_value(value) != 0xFFFFFFFF:
                errors.append(f"{path.name}:{number}: {name} is unset by default and must be written 0xFFFFFFFF")
            if row is None and name.lower() not in driver_written:
                errors.append(f"{path.name}:{number}: unknown Parameters value {name}")
            elif row and row["reader"] == "later":
                errors.append(f"{path.name}:{number}: {name} has reader later")
            elif image is None or (row and image not in row["nt_images"].split(",")):
                errors.append(f"{path.name}:{number}: {name} does not belong to {image or 'an image service'}")
            elif row and (image not in allowed[name.lower()][build] or name.lower() not in reads[build, image]):
                errors.append(f"{path.name}:{number}: {name} is not read by {image} on {BUILD_SYSTEMS[build]}")
            else:
                coverage[(path.name, image)].add(name.lower())

    missing = {}
    for filename, image in sorted(PACKAGES.items()):
        build = "wdm" if filename.endswith(".INF") else "legacy"
        names = [row["name"] for name, row in rows.items()
                 if row["reader"] in {"host", "winhid", "stored", "serial"} and row["where"] == "parameters"
                 and name not in driver_written and image in allowed[name][build]
                 and name not in coverage[(filename, image)]]
        if names:
            missing[filename] = names
            print(f"{filename} unwritten: {', '.join(sorted(names))}")
    for error in errors:
        print(error, file=sys.stderr)
    return bool(errors or (missing and not report_missing))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--report-missing", action="store_true",
                        help="report existing installer omissions without failing for those omissions")
    args = parser.parse_args()
    failed = check(args.root, args.report_missing)
    if (args.root / "src/vxd").is_dir():    # not in the NT fixtures' trees
        # Windows 95, 98 and Me: what RDCHID.VXD reads, and its two INFs
        sys.path.insert(0, str(ROOT / "src/vxd/test"))
        from hdrcheck import check_rdchid_options
        failed = bool(check_rdchid_options(args.root)) or failed
    return failed


if __name__ == "__main__":
    sys.exit(main())
