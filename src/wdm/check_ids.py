# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the shipped bindings and automatic-mode policy in the RDCTOUCH INF."""
import csv
from datetime import date
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "include"))
import touch_ids  # noqa: E402  (record 0030 sections 3.2 to 3.4: the one id grammar)

NT_INF = HERE / "rdctouch.inf"
LEGACY_INF = HERE / "rdctch9x.inf"
HOSTED_95_INF = HERE / "rdctoucw.inf"
# Record 0030 section 3.3: the hosted 95 INF binds the ids tagged "hosted".
HOSTED_TAG = "hosted"
# No device reports it: Setup binds this model to a screen it knows by its HID
# collection, so every INF has it once (record 0002 section 25).
PICK_ID = r"USB\RDCTOUCH_PICK"
# The caption Windows and the released Windows 95 rdcuhdu.inf use (record 0002).
HOSTED_95_CLASS_NAME = "Human Interface Devices"
CLASS_GUID = "{745a17a0-74d3-11d0-b6fe-00a0c90f57da}"
# The build stamps @DRIVER_VER@ as mm/dd/yyyy,w.x.y.z (mktestinf.stamp, scripts/package.py).
DRIVER_VER = re.compile(r"([0-9]{2})/([0-9]{2})/([0-9]{4}),[0-9]+(?:\.[0-9]+){3}")
DRIVER_VER_PLACEHOLDER = "@DRIVER_VER@"


MODELS = {
    "rdc": "rdc_install",
    "rdc.ntx86": "rdc_install",
    "rdc.ntamd64": "rdc_install",
    "rdc.ntx86.6.1.1": "rdc7_install",
    "rdc.ntamd64.6.1.1": "rdc7_install",
    "rdc.ntx86.6.2": None,
    "rdc.ntamd64.6.2": None,
}


def fields(value):
    return [field.strip().casefold()
            for field in next(csv.reader([value], skipinitialspace=True))]


def directives(sections, section, directive):
    for row in sections.get(section, ()):
        key, sep, value = row.partition("=")
        if sep and key.strip().casefold() == directive:
            yield fields(value)


def check_auto_policy(sections):
    native = []
    for row in sections.get("rdc_params", ()):
        entry = fields(row)
        if entry[:3] == ["hkr", "parameters", "touchnative"]:
            native.append(entry[3:])
    if (len(native) != 1 or len(native[0]) != 2
            or int(native[0][0], 0) != 0x00010003 or int(native[0][1], 0) != 0):
        raise ValueError("[RDC_Params] must write TouchNative as DWORD 0 with NOCLOBBER")

    for install, service, auto in (("rdc_install", "rdc_service", 0),
                                   ("rdc7_install", "rdc7_service", 1)):
        services = install + ".nt.services"
        entries = [entry for entry in directives(sections, services, "addservice")
                   if entry and entry[0] == "rdctouch"]
        if (len(entries) != 1 or len(entries[0]) < 3 or entries[0][2] != service
                or not int(entries[0][1], 0) & 2):
            raise ValueError("[%s] must associate RDCTOUCH through [%s]" % (services, service))

        defaults = []
        params = 0
        for names in directives(sections, service, "addreg"):
            for name in names:
                params += name == "rdc_params"
                for row in sections.get(name, ()):
                    entry = fields(row)
                    if entry[:3] == ["hkr", "parameters", "touchnativeauto"]:
                        defaults.append(entry[3:])
        if params != 1:
            raise ValueError("[%s] must include RDC_Params once" % service)
        if (len(defaults) != 1 or len(defaults[0]) != 2
                or int(defaults[0][0], 0) != 0x00010001 or int(defaults[0][1], 0) != auto):
            raise ValueError("[%s] must write TouchNativeAuto as DWORD %d" % (service, auto))


def check_version(sections, legacy, hosted95, catalog="rdctouch.cat"):
    signature = "$chicago$" if legacy or hosted95 else "$windows nt$"
    class_name = "hid" if legacy else "hidclass"
    for key, value in (("signature", signature), ("class", class_name), ("classguid", CLASS_GUID)):
        if list(directives(sections, "version", key)) != [[value]]:
            raise ValueError("[Version] %s must be %s" % (key, value))
    catalogs = [row.partition("=")[0].strip().casefold() for row in sections["version"]
                if row.partition("=")[0].strip().casefold().startswith("catalogfile")]
    if (legacy or hosted95) and catalogs:
        raise ValueError("[Version] must omit CatalogFile on 9x")
    if not (legacy or hosted95) and (catalogs != ["catalogfile"] or
                       list(directives(sections, "version", "catalogfile")) != [[catalog]]):
        raise ValueError("[Version] must name %s with CatalogFile" % catalog)
    if not legacy and list(directives(sections, "version", "layoutfile")):
        raise ValueError("[Version] must omit LayoutFile on NT and hosted 95")


def check_driver_ver(sections):
    versions = [row.partition("=")[2].strip() for row in sections["version"]
                if row.partition("=")[0].strip().casefold() == "driverver"]
    if len(versions) != 1:
        raise ValueError("[Version] must carry one DriverVer")
    if versions[0] == DRIVER_VER_PLACEHOLDER:
        return
    match = DRIVER_VER.fullmatch(versions[0])
    try:
        if match is None:
            raise ValueError
        month, day, year = map(int, match.groups())
        date(year, month, day)
    except ValueError:
        raise ValueError("[Version] DriverVer must be %s or mm/dd/yyyy,w.x.y.z" %
                         DRIVER_VER_PLACEHOLDER) from None


def check_hosted_95_install(sections):
    check_driver_ver(sections)
    for name, label in (("destinationdirs", "DestinationDirs"),
                        ("sourcedisksfiles", "SourceDisksFiles"),
                        ("sourcedisksnames", "SourceDisksNames")):
        if any(section.split(".", 1)[0] == name for section in sections):
            raise ValueError("hosted 95 must omit " + label)
    if any(list(directives(sections, section, "copyfiles")) for section in sections):
        raise ValueError("hosted 95 must omit CopyFiles; Setup places RDCTOUCH.SYS")
    install = sections.get("rdc_install", ())
    if [row.partition("=")[0].strip().casefold() for row in install] != ["addreg"]:
        raise ValueError("[RDC_Install] must use AddReg only on hosted 95")
    if (list(directives(sections, "classinstall", "addreg")) != [["rdc_95class"]] or
            [fields(row) for row in sections.get("rdc_95class", ())] !=
            [["hkr", "", "", "", "%classname%"]]):
        raise ValueError("hosted 95 must register the HID setup class")
    names = [row.partition("=")[2] for row in sections.get("strings", ())
             if row.partition("=")[1] and row.partition("=")[0].strip().casefold() == "classname"]
    if len(names) != 1:
        raise ValueError("[Strings] must define ClassName once for the HID setup class")
    caption = [field.strip() for field in next(csv.reader([names[0]], skipinitialspace=True))]
    if caption != [HOSTED_95_CLASS_NAME]:
        raise ValueError('[Strings] ClassName must be exactly "%s"' % HOSTED_95_CLASS_NAME)


def check_legacy_install(sections, nt_sections, *, hosted95=False):
    if not hosted95:
        install = sections.get("rdc_install", ())
        if sorted(row.partition("=")[0].strip().casefold() for row in install) != ["addreg", "copyfiles"]:
            raise ValueError("[RDC_Install] must use CopyFiles and AddReg only")
        copies, = directives(sections, "rdc_install", "copyfiles")
        check_98_copy(sections, copies)
    for name in sections:
        if ".nt" in name or name.startswith(("sourcedisksfiles.", "rdc_install.")):
            raise ValueError("unexpected decorated section in 9x INF: " + name)
    check_legacy_registry(sections, nt_sections, "*wdmkit" if hosted95 else "*ntkern")


def check_98_copy(sections, copies):
    if (not copies or ".nt" in copies[0] or
            [fields(row) for row in sections.get(copies[0], ())] != [["rdctouch.sys", "rdctch9x.sys"]]):
        raise ValueError("[RDC_Install] must copy RDCTCH9X.SYS as RDCTOUCH.SYS")
    if list(directives(sections, "sourcedisksfiles", "rdctch9x.sys")) != [["1"]]:
        raise ValueError("[SourceDisksFiles] must list RDCTCH9X.SYS on disk 1")
    if list(directives(sections, "destinationdirs", copies[0])) != [["10", r"system32\drivers"]]:
        raise ValueError(r"[RDC_Install] must copy RDCTOUCH.SYS to 10,System32\Drivers")

    hid_files = {"hidclass.sys", "hidparse.sys"}
    hid_rows = [fields(row) for name in copies[1:] for row in sections.get(name, ())]
    if (len(copies) != 2 or ".nt" in copies[1] or len(hid_rows) != 2
            or {row[0] for row in hid_rows} != hid_files
            or any(len(row) != 4 or row[1:3] != ["", ""] or int(row[3], 0) != 0x22
                   for row in hid_rows)):
        raise ValueError("[RDC_Install] must copy HIDCLASS.SYS and HIDPARSE.SYS only, with flags 0x22")
    if list(directives(sections, "destinationdirs", copies[1])) != [["10", r"system32\drivers"]]:
        raise ValueError(r"[RDC_Install] must copy the HID files to 10,System32\Drivers")
    if list(directives(sections, "version", "layoutfile")) != [
            ["layout.inf", "layout1.inf", "layout2.inf"]]:
        raise ValueError("[Version] LayoutFile must list layout.inf, layout1.inf and layout2.inf")
    for name, rows in sections.items():
        if name == "sourcedisksfiles" or name.startswith("sourcedisksfiles."):
            if any(row.partition("=")[0].strip().casefold() in hid_files for row in rows):
                raise ValueError("HIDCLASS.SYS and HIDPARSE.SYS must come from the Windows layout")

def check_legacy_registry(sections, nt_sections, devloader):
    names, = directives(sections, "rdc_install", "addreg")
    if any(".nt" in name or name not in sections for name in names):
        raise ValueError("[RDC_Install] AddReg must name existing undecorated sections")
    rows = [fields(row) for name in names for row in sections[name]]
    for row in rows:
        if len(row) < 4 or int(row[3] or "0", 0) not in (0, 1, 2, 3):
            raise ValueError("[RDC_Install] unsupported 9x AddReg flag: " + ", ".join(row))
    loader = ["hkr", "", "devloader"]
    driver = ["hkr", "", "ntmpdriver"]
    for key, value in ((loader, devloader), (driver, "rdctouch.sys")):
        if [row for row in rows if row[:3] == key] != [key + ["", value]]:
            raise ValueError("[RDC_Install] must write HKR,,%s,,%s" % (key[2], value))

    params = []
    for root, key, name, flag, *data in rows:
        if key != "parameters":
            continue
        if (len(data) != 4 or not all(re.fullmatch(r"[0-9a-f]{2}", byte) for byte in data)
                or int(flag or "0", 0) not in (1, 3)):
            raise ValueError("[RDC_Install] %s must be four binary bytes" % name)
        params.append((root, key, name, int(flag, 0), bytes.fromhex(" ".join(data))))

    nt_params = []
    for section in ("rdc_params", "rdc_translatedefault"):
        for row in nt_sections[section]:
            root, key, name, flag, value = fields(row)
            nt_params.append((root, key, name, int(flag, 0) & 3,
                              int(value, 0).to_bytes(4, "little")))
    if sorted(params) != sorted(nt_params):
        raise ValueError("[RDC_Install] Parameters must match the NT fallback values and NOCLOBBER flags")


def read_sections(inf):
    sections = {}
    section = []
    for row in inf.read_text(encoding="ascii").splitlines():
        row = row.partition(";")[0].strip()
        if row.startswith("[") and row.endswith("]"):
            name = row[1:-1].casefold()
            if name in sections:
                raise ValueError("duplicate INF section: " + name)
            section = sections[name] = []
        elif row:
            section.append(row)
    return sections


def check_nt_install(sections):
    if any(name == "rdc_install" or name.startswith("rdc_98") for name in sections):
        raise ValueError("unexpected 98/Me installation section in NT INF")
    for section, expected in (("sourcedisksfiles", ["1"]), ("sourcedisksfiles.amd64", ["2"])):
        if (list(directives(sections, section, "rdctouch.sys")) != [expected] or
                list(directives(sections, section, "rdctch9x.sys"))):
            raise ValueError("[%s] must list only the native RDCTOUCH.SYS image" % section)
    for section in ("RDC_Install.NT", "RDC7_Install.NT"):
        if list(directives(sections, section.casefold(), "copyfiles")) != [["rdc_copy"]]:
            raise ValueError("[%s] CopyFiles must name RDC_Copy" % section)
    if [fields(row) for row in sections.get("rdc_copy", ())] != [["rdctouch.sys"]]:
        raise ValueError("[RDC_Copy] must copy RDCTOUCH.SYS")
    destinations = list(directives(sections, "destinationdirs", "rdc_copy"))
    if not destinations:
        destinations = list(directives(sections, "destinationdirs", "defaultdestdir"))
    if destinations != [["12"]]:
        raise ValueError("[DestinationDirs] must copy RDCTOUCH.SYS to directory 12")
    check_auto_policy(sections)


def check_setup_list(inventory, header=HERE.parent / "include/untried-ids.h"):
    """The Setup programs' list of untried ids is the inventory's."""
    listed = re.findall(r'^    "(USB\\\\[^"]+)",', header.read_text(encoding="ascii"), re.M)
    listed = {entry.replace("\\\\", "\\").upper() for entry in listed}
    expected = touch_ids.subset(touch_ids.parse(inventory.read_text(encoding="ascii")), touch_ids.UNTRIED)
    if listed != {entry.upper() for entry in expected}:
        raise ValueError("untried-ids.h differs from the untried ids of touch-ids.txt")


def check_ids(inf=None, inventory=HERE.parent / "include/touch-ids.txt", *, test_inf=False,
              legacy=False, hosted95=False, untried=False):
    if inf is None:
        check_ids(NT_INF, inventory)
        check_ids(LEGACY_INF, inventory, legacy=True)
        check_ids(HOSTED_95_INF, inventory, hosted95=True)
        check_setup_list(inventory)
        return
    try:
        entries = touch_ids.parse(inventory.read_text(encoding="ascii"))
    except ValueError as error:
        raise ValueError("invalid touch ID inventory: %s" % error) from None
    shipped = touch_ids.subset(entries)
    test = {entry.id for entry in entries if entry.test}
    if not shipped:
        raise ValueError("invalid shipped and test-only touch ID inventory")
    expected = shipped | test if test_inf else shipped
    if hosted95:
        expected = touch_ids.subset(entries, HOSTED_TAG)
        if not expected:
            raise ValueError("no shipped touch ID carries the hosted tag")
    expected = expected | {PICK_ID}
    if untried:
        # Setup picks no unlisted screen into these: the listed untried ids alone.
        expected = touch_ids.subset(entries, touch_ids.UNTRIED)

    sections = read_sections(inf)
    models_map = {"rdc": "rdc_install"} if legacy or hosted95 else MODELS
    check_version(sections, legacy, hosted95, "rdctchu.cat" if untried else "rdctouch.cat")
    if hosted95:
        check_hosted_95_install(sections)
    names = set()
    files = set()
    for section, rows in sections.items():
        base = section.split(".", 1)[0]
        if base == "sourcedisksnames":
            names.update(row.split("=", 1)[0].strip() for row in rows if "=" in row)
        elif base == "sourcedisksfiles":
            for row in rows:
                _, sep, value = row.partition("=")
                if sep:
                    files.update(fields(value)[:1] or [""])
    if names != files:
        raise ValueError("SourceDisksNames and SourceDisksFiles must use the same disk IDs")
    checked = set()
    for entry in sections.get("manufacturer", ()):
        base, *decorations = next(csv.reader([entry.split("=", 1)[1]], skipinitialspace=True))
        for name in [base, *(base + "." + decoration for decoration in decorations)]:
            models = name.casefold()
            if models in checked or models not in models_map:
                raise ValueError("unexpected Manufacturer Models entry: " + name)
            if models not in sections:
                raise ValueError("missing Models section: " + name)
            install_name = models_map[models]
            if install_name is None:
                if sections[models]:
                    raise ValueError("[%s] must be empty" % name)
                checked.add(models)
                continue
            ids = []
            control = 0
            for row in sections[models]:
                label, value = row.split("=", 1)
                install, *bindings = fields(value)
                if (test_inf and label.strip().casefold() == "%devicename%"
                        and install == "rdc_control" and bindings == ["hid_device_up:ff54_u:0057"]):
                    control += 1
                    continue
                # The class list of 9x has each name once, so the picked line has its own there.
                named = "%screenname%" if (legacy or hosted95) and bindings[:1] == [PICK_ID.casefold()] else "%devicename%"
                if label.strip().casefold() != named or install != install_name or not bindings:
                    raise ValueError("[%s] requires %%DeviceName%%, %s and inventoried IDs: %s" %
                                     (name, install_name, row))
                # A second field is a compatible id, which ranks below a hardware id (3.4).
                if len(bindings) != 1:
                    raise ValueError("[%s] must bind each ID by a row of its own: %s" % (name, row))
                ids.append(bindings[0].upper())
            if len(ids) != len(expected) or set(ids) != expected:
                raise ValueError("[%s] differs from the expected touch IDs" % name)
            if control != int(test_inf):
                raise ValueError("[%s] requires one guest control binding" % name)
            checked.add(models)
    if checked != models_map.keys() or any(
            (s == "rdc" or s.startswith("rdc.nt")) and s not in checked for s in sections):
        raise ValueError("Manufacturer must list all RDCTOUCH Models sections")
    if legacy or hosted95:
        check_legacy_install(sections, read_sections(NT_INF), hosted95=hosted95)
    else:
        check_nt_install(sections)
    if test_inf:
        if sections.get("rdc_control") != []:
            raise ValueError("[RDC_Control] must be an empty guest null install section")
        if not legacy:
            if sections.get("rdc_control.nt") != []:
                raise ValueError("[RDC_Control.NT] must be an empty guest null install section")
            if sections.get("rdc_control.nt.services") != ["AddService = , 0x00000002"]:
                raise ValueError("[RDC_Control.NT.Services] must contain the associated null AddService")
    print("%d %s touch ID(s) in each of %d binding sections, with %d empty sections" %
          (len(expected), "shipped and test" if test_inf else "shipped",
           sum(name is not None for name in models_map.values()),
           sum(name is None for name in models_map.values())))


if __name__ == "__main__":
    try:
        check_ids()
    except (OSError, ValueError) as error:
        raise SystemExit(str(error))
