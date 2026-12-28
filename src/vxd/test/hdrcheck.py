# hdrcheck.py <snapshot core/usb.h>: the host's usb.h must hold the snapshot's
# core/usb.h lines 293-345 (the HID mouse, gesture engine, ps2tp, kbc and smbtp
# declarations) with the same text, so the modules include it unchanged.
# The snapshot path is given on the command line; line endings are ignored.
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[3]
VXD_INF = ROOT / "src" / "vxd" / "inf"
DOS_INF = ROOT / "src" / "dos" / "inf"


def raw_inf_sections(path):
    sections = {}
    for line in path.read_text(encoding="ascii").splitlines():
        line = line.partition(";")[0].strip().lower()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            name = line[1:-1]
            if name in sections:
                raise ValueError("duplicate section " + line)
            rows = sections[name] = []
        else:
            rows.append(line)
    return sections


def touch_defaults():
    host = (ROOT / "src/core/touch/host/touchhost.c").read_text(encoding="ascii")
    table = (ROOT / "src/include/touch-settings.tsv").read_text(encoding="ascii")
    defaults = {}
    for line in table.splitlines():
        fields = line.split("\t")
        if len(fields) > 3 and fields[2] == "u32":
            defaults[fields[0]] = int(fields[3])
    # Feedback belongs to the agent, and native mode to the NT driver.
    expected = set(re.findall(r'^\s*\{ "(Touch\w+)",', host, re.M))
    expected.add("TouchEnable")
    expected.difference_update({"TouchFeedback", "TouchNative"})
    defaults["TouchZoomCtrlHold"] = 1500
    return {name: defaults.get(name) for name in expected}


def check_rdchid_options():
    host = (ROOT / "src/vxd/platvxd.c").read_text(encoding="ascii")
    using = (ROOT / "docs/using/rdchid-options.md").read_text(encoding="ascii")
    path = VXD_INF / "PLATDEV.INF"
    try:
        key = r'hklm,"software\rdc\winhid",'
        documented = (ROOT / "docs/using/winhid-touch-i2c.md").read_text(encoding="ascii")
        values = {}
        for name, default in touch_defaults().items():
            if default is None or ("\x60%s\x60" % name) not in documented:
                raise ValueError("missing touch default or documentation for " + name)
            values[name.lower()] = default
        # The move-check PLAT.VXD reads the touch values (vxd_touch_config)
        # until task 3.7 retires it, so PLATDEV.INF keeps exactly those rows.
        touch_rows = set()
        for name, value in values.items():
            data = ",".join("%02x" % byte for byte in value.to_bytes(4, "little"))
            touch_rows.add(key + name + ",3," + data)
        platdev = raw_inf_sections(path)
        if (set(platdev.get("winhid.touch.addreg", [])) != touch_rows
                or len(platdev.get("winhid.touch.addreg", [])) != len(touch_rows)
                or any(key in row for name, rows in platdev.items()
                       if name != "winhid.touch.addreg" for row in rows)):
            raise ValueError("move-check INF must write exactly the touch defaults")
        values.update(debuglevel=1, ps2poll=0)
        for setting in ("Options", "DebugLevel", "Ps2Poll"):
            if ('vmm_reg_query(key, "%s"' % setting not in host
                    or "\x60%s\x60" % setting not in using):
                raise ValueError("missing reader or documentation for " + setting)
        expected = {key + 'options,2,""', key + 'serialtouch,2,""'}
        for name, value in values.items():
            data = ",".join("%02x" % byte for byte in value.to_bytes(4, "little"))
            expected.add(key + name + ",3," + data)

        mouse_ids = ("*pnp0f13", "*pnp0f03", "*pnp0f0b", "*pnp0f0e",
                     "*pnp0f12", "*pnp0f19", "*pnp0f1c")
        packages = [
            ("RDCMOU.INF", "mouse", mouse_ids, "ps/2 pointing device (rdc)"),
            ("RDCSMBD.INF", "system", (r"pci\cc_0c05",), "smbus touch pad controller (rdc)"),
        ]
        for filename, device_class, ids, description in packages:
            path = VXD_INF / filename
            sections = raw_inf_sections(path)
            files = ["rdchid.vxd"]
            install_rows = ["copyfiles=rdc.copy", "addreg=rdc.device,winhid.settings"]
            if device_class == "mouse":
                files += ["rdcmou.drv", "rdcwhl.exe"]
                install_rows += ["logconfig=rdc.irq", "updateinis=rdc.inis"]
                if sections.get("rdc.inis") != [
                        'system.ini,boot,"mouse.drv=*","mouse.drv=rdcmou.drv"',
                        'system.ini,boot.description,"mouse.drv=*","mouse.drv=%device%"',
                        'system.ini,386enh,"mouse=*","mouse=*vmouse, msmouse.vxd"']:
                    raise ValueError("incorrect SYSTEM.INI mouse updates")
                if sections.get("rdc.irq") != ["configpriority=hardwired", "irqconfig=12"]:
                    raise ValueError("incorrect PS/2 resource configuration")
            else:
                static_key = r'hklm,"system\currentcontrolset\services\vxd\rdchid",'
                if (sections.get("rdc.staticinstall") != [
                        "copyfiles=rdc.copy", "addreg=rdc.static,winhid.settings"]
                        or sections.get("rdc.static") != [static_key + "staticvxd,,rdchid.vxd",
                                                          static_key + "start,1,00"]):
                    raise ValueError("incorrect standalone static VxD install")
            version = sections.get("version", [])
            strings = sections.get("strings", [])
            if (not {'signature="$chicago$"', "class=" + device_class,
                     "provider=%provider%"} <= set(version)
                    or 'provider="retro driver consortium"' not in strings
                    or 'device="%s"' % description not in strings):
                raise ValueError("incorrect signature, class, provider or device name")
            if (sections.get("manufacturer") != ["%provider%=rdc"]
                    or sorted(sections.get("rdc", [])) !=
                    sorted("%device%=rdc.install," + device_id for device_id in ids)):
                raise ValueError("incorrect hardware IDs")
            if sections.get("rdc.device") != ["hkr,,devloader,,rdchid.vxd",
                                               'hkr,,driverdesc,,"%device%"']:
                raise ValueError("incorrect DevLoader or DriverDesc")
            if (sections.get("rdc.install") != install_rows
                    or sections.get("rdc.copy") != files
                    or sections.get("sourcedisksfiles") != [name + "=1" for name in files]
                    or "defaultdestdir=11" not in sections.get("destinationdirs", [])):
                raise ValueError("incorrect install directives or file list")
            settings = sections.get("winhid.settings", [])
            if len(settings) != len(expected) or set(settings) != expected:
                raise ValueError("incorrect WinHid default, type or no-clobber flag")
            if any(key in row for name, rows in sections.items() if name != "winhid.settings"
                   for row in rows):
                raise ValueError("WinHid settings outside [WinHid.Settings]")
    except (OSError, ValueError) as exc:
        print("RDCHID INF check: %s: %s" % (path.name, exc), file=sys.stderr)
        return 1
    print("RDCHID INF check: 2 device bindings and %d no-clobber defaults passed"
          % (len(packages) * len(expected)))
    return 0


def inf_logical_lines(inf):
    # XP DDK, General Syntax Rules for INF Files: Line Format, Continuation, and Comments.
    pending = []
    for number, raw in enumerate(inf.read_text(encoding="ascii").splitlines(), 1):
        line = re.match(r'(?:"[^"]*(?:"|$)|%%|%[^%]+%|[^";])*', raw)[0].strip()
        if not pending:
            start = number
        if line.endswith("\\") and line.count('"') % 2 == 0:
            pending.append(line.rstrip("\\").rstrip())
        else:
            yield start, "".join(pending) + line
            pending.clear()
    if pending:
        yield start, "".join(pending)


def inf_lines(inf):
    strings = {}
    lines = []
    in_strings = False
    for number, line in inf_logical_lines(inf):
        if line.startswith("[") and line.endswith("]"):
            in_strings = line[1:-1].strip().lower() == "strings"
        if in_strings:
            key, sep, value = line.partition("=")
            if sep:
                value = value.strip()
                if value.startswith('"') and value.endswith('"'):
                    value = value[1:-1].replace('""', '"')
                strings[key.strip().lower()] = value.replace("%%", "%")
        else:
            lines.append((number, line))

    def resolve(match):
        name = match[1]
        if name is None:
            return "%"
        return strings.get(name.lower(), match[0])

    return [(number, re.sub(r"%%|%([^%]+)%", resolve, line).strip()) for number, line in lines]


def inf_sections(inf):
    sections = {"": []}
    section = ""
    for _, line in inf_lines(inf):
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1].strip().lower()
            sections.setdefault(section, [])
        elif line:
            sections[section].append(line)
    return sections


def inf_fields(row):
    # A comma is outside quotes when an even number of quotes follows it.
    fields = re.split(r',(?=(?:[^"]*"[^"]*")*[^"]*$)', row)
    fields = [field.strip().lower() for field in fields]
    return [field[1:-1].replace('""', '"') if field.startswith('"') and field.endswith('"')
            else field for field in fields]


def serial_rows(rows):
    for row in rows:
        fields = inf_fields(row)
        if len(fields) >= 3 and fields[2] == "serialtouch":
            yield fields


def check_serial_setting():
    platdev = inf_sections(VXD_INF / "PLATDEV.INF")
    if any(fields for rows in platdev.values() for fields in serial_rows(rows)):
        print("SerialTouch settings check: PLATDEV.INF must omit SerialTouch", file=sys.stderr)
        return 1
    host = (ROOT / "src/vxd/platvxd.c").read_text(encoding="ascii")
    using = (ROOT / "docs/using/winhid-touch-serial.md").read_text(encoding="ascii")
    if 'vmm_reg_query(key, "SerialTouch"' not in host or "\x60SerialTouch\x60" not in using:
        print("SerialTouch settings check: missing reader or documentation", file=sys.stderr)
        return 1
    inf = VXD_INF / "RDCSMBD.INF"
    if not inf.exists():
        print("SerialTouch settings check: RDCSMBD.INF is absent, skipping StaticInstall "
              "SerialTouch and Options rows and Touch* defaults")
        return 0
    sections = inf_sections(inf)
    directives = {"addreg": [], "delreg": []}
    pending = ["rdc.staticinstall"]
    seen = set()
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        for line in sections.get(name, ()):
            directive, sep, value = line.partition("=")
            directive = directive.strip().lower()
            if not sep:
                continue
            if directive == "needs":
                pending.extend(inf_fields(value))
            elif directive in directives:
                directives[directive].extend(inf_fields(value))
    key = r"software\rdc\winhid"
    defaults = {name.lower(): (name, default) for name, default in touch_defaults().items()}
    for name in directives["delreg"]:
        for row in sections.get(name, ()):
            fields = inf_fields(row)
            if len(fields) < 2 or fields[0] != "hklm":
                continue
            subkey = fields[1].rstrip("\\")
            value = fields[2] if len(fields) >= 3 else ""
            if ((not value and (not subkey or key == subkey or key.startswith(subkey + "\\"))) or
                    (subkey == key and value in ("serialtouch", "options"))):
                print("SerialTouch settings check: RDCSMBD.INF StaticInstall deletes "
                      "SerialTouch, Options or their key", file=sys.stderr)
                return 1
            if subkey == key and value in defaults:
                print("SerialTouch settings check: RDCSMBD.INF StaticInstall deletes %s"
                      % defaults[value][0], file=sys.stderr)
                return 1
    values = {}
    for name in directives["addreg"]:
        for row in sections.get(name, ()):
            fields = inf_fields(row)
            if len(fields) >= 3 and fields[:2] == ["hklm", r"software\rdc\winhid"]:
                values.setdefault(fields[2], []).append((fields[3:], row.endswith('""')))
    serial = values.get("serialtouch", ())
    if not serial or any(len(fields) != 2 or not re.fullmatch(r"(?:0x)?0*2", fields[0]) or
                         fields[1] or not empty for fields, empty in serial):
        print("SerialTouch settings check: RDCSMBD.INF StaticInstall must write only "
              "empty REG_SZ SerialTouch rows without overwriting (AddReg flag 2)", file=sys.stderr)
        return 1
    options = values.get("options", ())
    if not options or any(len(fields) != 2 or not re.fullmatch(r"(?:0x)?0*2", fields[0]) or
                          fields[1] or not empty for fields, empty in options):
        print("SerialTouch settings check: RDCSMBD.INF StaticInstall must write empty "
              "Options without overwriting (AddReg flag 2)", file=sys.stderr)
        return 1
    touch_rows = {name for name in values if name.startswith("touch")}
    failed = False
    for name in sorted(defaults.keys() | touch_rows):
        display, default = defaults.get(name, (name, None))
        rows = values.get(name, ())
        data = [f"{byte:02x}" for byte in default.to_bytes(4, "little")] if default is not None else []
        if (default is None or len(rows) != 1 or rows[0][0][1:] != data or
                not re.fullmatch(r"(?:0x)?0*3", rows[0][0][0])):
            print("SerialTouch settings check: RDCSMBD.INF StaticInstall must write %s "
                  "as a four-byte binary default without overwriting (AddReg flag 3)" % display,
                  file=sys.stderr)
            failed = True
    if failed:
        return 1
    print("SerialTouch settings check: documented reader, installer rows and %d Touch* defaults passed"
          % len(defaults))
    return 0


def check_infs():
    checks = [
        ("PLATDEV.INF", r'\bwin4g\b', "WIN4G startup belongs to PLATINST"),
        ("PLATMOU.INF", r'\bload\s*=', "WIN.INI startup belongs to PLATINST"),
    ]
    for name, entry, message in checks:
        path = VXD_INF / name
        for number, line in inf_lines(path):
            line = line.lower()
            if (re.match(r'^"?(system|win)\.ini"?\s*,', line)
                    and re.search(entry, line)):
                print("INF check: %s:%d: %s" % (name, number, message), file=sys.stderr)
                return 1
    path = VXD_INF / "PLATMOU.INF"
    mouse_updates = []
    for line in inf_sections(path).get("platmou.inis", ()):
        fields = inf_fields(line)
        if (fields[:2] == ["system.ini", "386enh"]
                and any(field.startswith("mouse=") for field in fields[2:])):
            mouse_updates.append(fields[2:])
    if mouse_updates != [["mouse=*", "mouse=*vmd"]]:
        print("INF check: PLATMOU.INF [PLATMOU.Inis] must set [386Enh] mouse=*vmd",
              file=sys.stderr)
        return 1
    infs = sorted(path for directory in (DOS_INF, VXD_INF)
                  for path in directory.glob("*.INF"))
    for path in infs:
        for number, line in inf_lines(path):
            if re.search(r'\b(?:PLAT\.PDR|PLATDSK\.INF|IOSUBSYS)\b', line, re.I):
                print("INF check: %s:%d: obsolete IOS package entry" % (path.name, number),
                      file=sys.stderr)
                return 1
    print("INF check: 3 startup entry checks and %d package INF checks passed" % len(infs))
    return check_serial_setting() or check_rdchid_options()


def main(argv):
    if len(argv) < 2:
        return check_infs()
    host = ROOT / "src" / "dos" / "core" / "usb.h"
    with open(host, "r", errors="replace") as f:
        host_lines = f.read().splitlines()
    with open(argv[1], "r", errors="replace") as f:
        snap_lines = f.read().splitlines()
    if len(snap_lines) < 345:
        print("Header check: %s is shorter than 345 lines" % argv[1], file=sys.stderr)
        return 1
    # the host usb.h body: from the first declaration to the last one
    if "struct hiddev;" not in host_lines or "int smbtp_active(void);" not in host_lines:
        print("Header check: the host usb.h body is not there", file=sys.stderr)
        return 1
    start = host_lines.index("struct hiddev;")
    end = host_lines.index("int smbtp_active(void);")
    body = host_lines[start:end + 1]
    want = snap_lines[292:345]      # core/usb.h lines 293-345, 1-based
    if len(body) != len(want):
        print("Header check: %d declaration lines in the host usb.h, %d in the snapshot" %
              (len(body), len(want)), file=sys.stderr)
        return 1
    bad = 0
    for i, (a, b) in enumerate(zip(body, want)):
        if a != b:
            bad += 1
            print("Header check: line %d differs" % (start + i + 1), file=sys.stderr)
            print("  host:     " + a, file=sys.stderr)
            print("  snapshot: " + b, file=sys.stderr)
    if bad:
        print("Header check: %d line(s) differ" % bad, file=sys.stderr)
        return 1
    print("Header check: usb.h matches core/usb.h lines 293-345")
    return check_infs()


if __name__ == "__main__":
    sys.exit(main(sys.argv))
