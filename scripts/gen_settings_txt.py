# SPDX-License-Identifier: GPL-2.0-or-later
"""Generate the ASCII release settings reference."""
import csv
from pathlib import PurePosixPath
import re
from textwrap import wrap


def read_rows(path):
    with path.open(encoding="ascii") as source:
        return list(csv.DictReader((line for line in source
                                    if line.strip() and not line.startswith("#")),
                                   delimiter="\t"))


def table_meanings(page):
    meanings = {}
    for line in page.splitlines():
        if line.startswith("| `") and line.endswith("|"):
            fields = [field.strip() for field in line[1:-1].split("|")]
            if re.fullmatch(r"`\w+`", fields[0]) and len(fields) in (4, 5):
                meaning = fields[-1].replace("`", "").replace("**Draft.**", "")
                meaning = " ".join(meaning.split())
                meanings.setdefault(fields[0][1:-1], []).append(meaning)
    return {name: values[0] for name, values in meanings.items() if len(values) == 1}


def wrapped(text, initial_indent="", subsequent_indent="  "):
    return wrap(text, width=79, initial_indent=initial_indent,
                subsequent_indent=subsequent_indent, break_on_hyphens=False,
                break_long_words=False)


def row_lines(row, systems, meaning, *details, default=None):
    minimum, maximum = row["min"], row["max"]
    if " or " in minimum:
        first, minimum = minimum.split(" or ", 1)
        limits = f"{first} or {minimum}..{maximum}"
    else:
        limits = "-" if minimum == maximum == "-" else f"{minimum}..{maximum}"
    columns = (row["name"], row["type"], default or row["default"] or '""', limits)
    return [
        format_columns(*columns),
        *wrapped(f"Reads: {systems}", "  ", "    "),
        *(line for detail in (meaning, *details)
          for line in wrapped(detail, "  ")),
    ]


def format_columns(name, kind, default, limits):
    return f"{name:23} {kind:6} {default:19} {limits}"


NINE_STORE = r"HKLM\Software\RDC\WinHid"
NT_LOCATIONS = {
    "parameters": "NT service Parameters (machine-wide)",
    "hklm-winhid": NINE_STORE + " (machine-wide)",
    "hkcu": r"HKCU\Software\RDC\WinHid (per-user)",
}
IMAGE_NAMES = {"ps2": "RDCPS2", "smb": "RDCSMB", "hidi": "RDCHIDI"}
OPTIONS_DOC = "docs/using/rdchid-options.md"
TOUCH_SETTINGS = "src/include/touch-settings.tsv"
WINWHEEL = (
    ("Lines", "int", "3", "1..20"),
    ("Invert", "int", "0", "0..1"),
    ("AutoScroll", "int", "1", "0..1"),
    ("XButtons", "int", "1", "0..1"),
    ("AutoScrollSpeed", "int", "100", "10..1000"),
    ("NoAutoScroll", "string", "See below", "-"),
)


def inf_rows(path, section):
    active = False
    for line in path.read_text(encoding="ascii").splitlines():
        line = line.strip()
        if line.startswith("["):
            active = line == f"[{section}]"
        elif active and line and not line.startswith(";"):
            yield line


def nine_settings(source):
    defaults = {}
    for name in ("RDCMOU.INF", "RDCSMBD.INF"):
        rows = {}
        for line in inf_rows(source(f"src/vxd/inf/{name}"), "WinHid.Settings"):
            hive, key, setting, flags, *data = next(csv.reader([line]))
            if hive + "\\" + key != NINE_STORE:
                raise ValueError(f"Unexpected 9x settings location in {name}")
            if flags == "2" and len(data) == 1:
                rows[setting] = ("string", data[0] or '""')
            elif flags == "3" and len(data) == 4:
                value = int.from_bytes(bytes.fromhex(" ".join(data)), "little")
                rows[setting] = ("u32", str(value))
            else:
                raise ValueError(f"Unexpected 9x setting in {name}: {setting}")
        if defaults and rows != defaults:
            raise ValueError("9x INF settings disagree")
        defaults = rows
    return defaults


def nine_detail(name, defaults):
    kind, default = defaults.pop(name)
    if kind == "u32":
        kind = "REG_BINARY or REG_DWORD"
    return f"9x default: {default} ({kind})."


def usb_defaults(source):
    inf = source("src/wdm/rdctouch.inf")
    return {
        section: {fields[2]: fields[4] for fields in
                  ([field.strip() for field in line.split(",")]
                   for line in inf_rows(inf, section))}
        for section in ("RDC_Params", "RDC_TranslateDefault", "RDC_NativeDefault")
    }


def pad_defaults(source):
    """The USB touch pad driver's values, the same in each of its INFs."""
    rows = {}
    for line in inf_rows(source("src/wdm/usbpad/rdcutpad.inf"), "RDCUTPAD.Params"):
        fields = [field.strip() for field in line.split(",")]
        rows[fields[2]] = fields[4]
    return rows


def template_wording(template):
    sections = {}
    key = None
    for line in template.splitlines():
        if not line:
            if key is not None:
                section[key] += "\n"
        elif line.startswith("[") and line.endswith("]"):
            section = sections.setdefault(line[1:-1], {})
            key = None
        elif line.startswith("    "):
            # Four spaces mark continuations. Any further spaces are prose.
            section[key] += "\n" + line[4:]
        else:
            name, separator, value = line.partition("=")
            if not separator:
                raise ValueError(f"Invalid settings template line: {line}")
            key = name.strip()
            section[key] = value.removeprefix(" ")
    return {name: {key: value.strip("\n") for key, value in section.items()}
            for name, section in sections.items()}


def generate(source, files, release):
    template = source("scripts/settings-template.txt").read_text(encoding="ascii")
    first, _, body = template.partition("\n")
    draft = first.strip().upper() == "DRAFT"
    if release and draft:
        raise ValueError("settings wording not approved")
    wording = template_wording(body if draft else template)
    prose = wording["reference"]

    def details(key, **values):
        return " ".join(prose[key].split()).format(**values)

    nine = nine_settings(source)
    nine.pop("SerialTouch", None)
    nine.pop("SerialDevice", None)
    usb = usb_defaults(source)
    usb_params = usb["RDC_Params"]
    pads = pad_defaults(source)
    heading = format_columns("Name", "Type", "Default", "Range")
    lines = ["DRAFT"] if not release else []
    lines.extend((*prose["intro"].splitlines(), "",
                  *prose["nt"].splitlines(), "", heading))
    docs = {}
    for row in read_rows(source("src/include/rdchset.tsv")):
        if row["reader"] == "later":
            continue
        doc = row["doc"]
        if doc not in docs:
            docs[doc] = table_meanings(source(doc).read_text(encoding="ascii"))
        name = row["name"]
        meaning = details(name) if name in prose else docs[doc].get(name)
        if not meaning:
            raise ValueError(f"Missing settings meaning for {name}")
        systems = row["systems"].replace("nt3,nt4", prose["legacy"])
        systems = systems.replace(",w2k-7", " and " + prose["modern"])
        for key, image in IMAGE_NAMES.items():
            systems = re.sub(rf"\b{key}\b", image, systems)
        systems = systems.replace("(", " (").replace(",RD", ", RD")
        images = [image for image in row["nt_images"].split(",") if image != "tser"]
        if images != ["-"]:
            images = "NT images: " + ", ".join(IMAGE_NAMES[image] for image in images)
        else:
            images = "NT image: RDCHMON"
        notes = [images, f"Storage: {NT_LOCATIONS[row['where']]}."]
        if name in nine:
            notes.extend((details("nine_reader", store=NINE_STORE), nine_detail(name, nine),
                          details("restart_windows")))
            if name == "DebugLevel":
                notes.append(details("nine_log"))
        if name == "TouchpadPinch":
            families = sorted(PurePosixPath(path).parent.name for path in files
                              if PurePosixPath(path).name == "RDCSKBD.INF")
            if families and len(families) < 2:
                notes.append(details("pinch_family", folder=families[0]))
            notes.append(details("pinch_present" if families else "pinch_absent"))
        if name in pads:
            if pads.pop(name) != row["default"]:
                raise ValueError(f"USB touch pad default differs: {name}")
            notes.append(details("pad_reader"))
        if name in usb_params:
            notes.extend((details("usb_reader"), details("usb_log_default", value=usb_params.pop(name)),
                          details("usb_log")))
        default = None
        if row["default"] == "unset":
            default = prose["not_set"]
            notes.append(details("stick_not_set"))
        if row["default"] == "1@nt3,nt4;0@w2k-7":
            default = prose["see_below"]
            notes.append(details("xbuttons_default", legacy=prose["legacy"], modern=prose["modern"]))
        lines.extend(row_lines(row, systems, meaning, *notes, default=default))

    lines.extend(("", *prose["nine"].format(store=NINE_STORE).splitlines(), "", heading))
    for name, limits in (("Options", "-"), ("Ps2Poll", "0..1")):
        kind, default = nine.pop(name)
        lines.extend((format_columns(name, kind, default, limits),
                      "  Reads: RDCHID.VXD", *wrapped(details(name), "  ")))

    lines.extend(("", prose["options_heading"]))
    for line in source(OPTIONS_DOC).read_text(encoding="ascii").splitlines():
        if line.startswith("| `/"):
            switch, meaning = (field.strip().replace("`", "")
                               for field in line.strip("|").split("|"))
            lines.extend(wrapped(f"{switch} {' '.join(meaning.split())}", "  ", "    "))
    lines.extend(("", *prose["wheel"].splitlines(), "", heading))
    for name, kind, default, limits in WINWHEEL:
        lines.append(format_columns(name, kind, default, limits))
        lines.extend(wrapped(" ".join(wording["winwheel"][name].split()), "  "))
    lines.extend(prose["wheel_default"].splitlines())

    lines.extend(("", *prose["screen"].format(store=NINE_STORE).splitlines(), "", heading))
    for row in read_rows(source(TOUCH_SETTINGS)):
        name = row["name"]
        if name in {"SerialTouch", "SerialDevice"}:
            continue
        images = []
        notes = []
        if name in nine:
            notes.append(nine_detail(name, nine))
            images.append("RDCHID.VXD")
        if name == "TouchNative":
            images.append("RDCHIDI (Windows 7)")
            notes.append(details("i2c_native"))
        elif name != "TouchFeedback":
            images.append("RDCHIDI")
        if name == "TouchHorizontalScroll":
            notes.append(details("i2c_scroll"))
        if name in usb_params:
            images.append("RDCTOUCH")
            default = usb_params.pop(name)
            if default != row["default"]:
                notes.append(details("usb_default", value=default))
        meaning = details(name) if name in prose else row["meaning"]
        lines.extend(row_lines(row, ", ".join(images), meaning, *notes))
    legend = re.search(r"^# Actions: (.+)\n# (.+)$",
                       source(TOUCH_SETTINGS).read_text(encoding="ascii"), re.MULTILINE)
    if legend is None:
        raise ValueError("Missing touch action legend")
    if nine or usb_params or pads:
        raise ValueError("Missing settings reference rows: " +
                         ", ".join(sorted(nine.keys() | usb_params.keys() | pads.keys())))
    lines.extend(("", *wrapped(details("actions", legend=" ".join(legend.groups()))), ""))
    fallback = usb["RDC_TranslateDefault"]["TouchNativeAuto"]
    native = usb["RDC_NativeDefault"]["TouchNativeAuto"]
    lines.extend((
        format_columns("TouchNativeAuto", "u32", prose["by_usb_model"], "0..1"),
        *wrapped(details("native_auto", native=native, fallback=fallback), "  "),
    ))
    if any(len(line) >= 80 for line in lines):
        raise ValueError("SETTINGS.TXT line exceeds 79 columns")
    return ("\r\n".join(lines) + "\r\n").encode("ascii")
