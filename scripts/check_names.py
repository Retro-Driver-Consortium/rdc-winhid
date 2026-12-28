# SPDX-License-Identifier: GPL-2.0-or-later
"""Check NT package names, retired names in NT packages and guest files, and the one product version."""
import argparse
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
PROVIDER = "Retro Driver Consortium"
RETIRED = re.compile(r"\bplat(?:ps2|smb|hidi|smou|hidk|himo)\b", re.I)
# rdc-platform-drivers keeps these service names for its own NT images, and RDCHCF32 reports them
# (src/win32/client.c); the judge of its readings may name them there and nowhere else.
PLATFORM_SERVICES = {
    "tests/guests/rdchid-readings/judge.py": {"platps2", "platsmb", "plathidi"},
}


def sections(path):
    entries = {}
    section = ""
    for raw in path.read_text(encoding="ascii").splitlines():
        line = raw.strip()
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1].lower()
        elif line and not line.startswith(";") and "=" in line:
            key, value = line.split("=", 1)
            entries.setdefault(section, []).append((key.strip(), value.strip()))
    return entries


def inf_service_names(entries, resolve):
    for rows in entries.values():
        for key, value in rows:
            if key.lower() != "addservice":
                continue
            fields = value.split(",")
            if len(fields) < 3:
                continue
            service = resolve(fields[0].strip())
            section = resolve(fields[2].partition(";")[0].strip()).lower()
            for name, display in entries.get(section, ()):
                if name.lower() == "displayname":
                    yield service, resolve(display)


SERVICE_KEY = re.compile(
    r"(?:hkey_local_machine|\\registry\\machine)\\system\\currentcontrolset\\services\\([^\\]+)",
    re.I,
)


def registry_service_names(path, content):
    if path.suffix.lower() == ".reg":
        for section, rows in sections(path).items():
            match = SERVICE_KEY.fullmatch(section)
            if match:
                for key, value in rows:
                    if key.strip('"').lower() == "displayname":
                        yield match[1], value.strip('"')
    else:
        match = None
        for raw in content.splitlines():
            line = raw.strip()
            if not line or line.startswith(";"):
                continue
            if not raw[0].isspace():
                match = SERVICE_KEY.fullmatch(line)
            elif match:
                value = re.fullmatch(r"DisplayName\s*=\s*REG_SZ\s+(.+)", line, re.I)
                if value:
                    yield match[1], value[1].strip('"')


def check_service_names(path, names, seen, errors):
    for service, display in dict.fromkeys(names):
        service = service.upper()
        first_path, first_display = seen.setdefault(service, (path.name, display))
        if display != first_display:
            errors.append(f"{path.name}: {service} DisplayName {display!r} differs from "
                          f"{first_path}: {first_display!r}")


def check(directory):
    errors = []
    seen = {}
    for path in sorted(directory.iterdir()):
        extension = path.suffix.lower()
        if extension not in {".inf", ".reg", ".ini"}:
            continue
        content = path.read_text(encoding="ascii")
        active = "\n".join(line for line in content.splitlines()
                           if not line.lstrip().startswith(";"))
        retired = {match.lower() for match in RETIRED.findall(path.name + "\n" + active)}
        for name in sorted(retired):
            errors.append(f"{path.name}: retired name {name}")
        for child in ("PLATSMB", "PLATHIDI"):
            if re.search(r"(?<!\\)\b" + child + r"\\", active, re.I):
                errors.append(f"{path.name}: retired {child} child ID")
        if extension != ".inf":
            check_service_names(path, registry_service_names(path, content), seen, errors)
            continue

        entries = sections(path)
        strings = {key.lower(): value.strip('"') for key, value in entries.get("strings", ())}

        def resolve(value):
            value = value.strip('"')
            if value.startswith("%") and value.endswith("%"):
                return strings.get(value[1:-1].lower(), value)
            return value

        check_service_names(path, inf_service_names(entries, resolve), seen, errors)
        providers = [resolve(value) for key, value in entries.get("version", ())
                     if key.lower() == "provider"]
        if providers != [PROVIDER]:
            errors.append(f"{path.name}: Provider is {', '.join(providers) or 'missing'}")
        models = set()
        for key, value in entries.get("manufacturer", ()):
            if resolve(key) != PROVIDER:
                errors.append(f"{path.name}: Manufacturer is {resolve(key)}")
            model, *decorations = (part.strip().lower() for part in value.split(","))
            models.add(model)
            models.update(f"{model}.{decoration}" for decoration in decorations)
        if not models:
            errors.append(f"{path.name}: missing Manufacturer")
        descriptions = {resolve(key) for model in models for key, _ in entries.get(model, ())}
        if not descriptions:
            errors.append(f"{path.name}: missing device descriptions")
        for description in sorted(descriptions):
            if not description.endswith(" (RDC)"):
                errors.append(f"{path.name}: device description lacks (RDC): {description}")
    return errors


def check_guests(root):
    errors = []
    for path in sorted((root / "tests/guests").rglob("*")):
        if not path.is_file():
            continue
        name = path.relative_to(root).as_posix()
        data = path.read_bytes()
        content = data.decode("ascii", errors="replace") if b"\x00" not in data else ""
        retired = {match.lower() for match in RETIRED.findall(name + "\n" + content)}
        for match in sorted(retired - PLATFORM_SERVICES.get(name, set())):
            errors.append(f"{name}: retired name {match}")
    return errors


VERSION_HEADER = "src/include/rdchver.h"
VERSION_LINE = re.compile(
    r"^#define RDCH_PRODUCT_VERSION_AS\(form\) form\((\d+), (\d+), (\d+), (\d+)\)$", re.M)
VERSION_COPY = re.compile(r"^[ \t]*#[ \t]*define[ \t]+\w*(?:SETUP|PRODUCT)_VERSION\w*[ \t]+\"?\d", re.M)
# An image resource of another product keeps its own product version.
PRODUCT_NAME = re.compile(r'"ProductName"\s*,\s*"(?!RDC WinHID["\\])')
RESOURCE_VERSION = re.compile(r'^[ \t]*(?:PRODUCTVERSION\b(?![ \t]+RDCH_PRODUCT_VERSION_PARTS\s*$)|'
                              r'VALUE[ \t]+"ProductVersion"(?!\s*,\s*RDCH_PRODUCT_VERSION\s*$))', re.M)
VERSION_SOURCES = {".asm", ".c", ".cmd", ".h", ".inc", ".py", ".rc"}


def check_version(root):
    """The product version is written once, in rdchver.h."""
    header = root / VERSION_HEADER
    lines = VERSION_LINE.findall(header.read_text(encoding="ascii")) if header.is_file() else []
    if len(lines) != 1:
        return [f"{VERSION_HEADER}: {len(lines)} product version lines"]
    text = ".".join(lines[0])
    copy = re.compile(r"(?<![\d.])" + re.escape(text) + r"(?![\d.])")
    errors = []
    for path in sorted((root / "src").rglob("*")):
        name = path.relative_to(root).as_posix()
        if (path.suffix.lower() not in VERSION_SOURCES or "/test/" in name or not path.is_file()):
            continue
        content = path.read_text(encoding="ascii", errors="replace")
        if copy.search(content) or VERSION_COPY.search(content):
            errors.append(f"{name}: second copy of the product version; use {VERSION_HEADER}")
        elif (path.suffix.lower() == ".rc" and not PRODUCT_NAME.search(content) and
              RESOURCE_VERSION.search(content)):
            errors.append(f"{name}: the product version does not come from {VERSION_HEADER}")
    return errors


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    root = parser.parse_args().root
    failures = check(root / "src/nt/inf") + check_guests(root) + check_version(root)
    for failure in failures:
        print(failure)
    sys.exit(bool(failures))
