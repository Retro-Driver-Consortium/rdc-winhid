# SPDX-License-Identifier: GPL-2.0-or-later
# Check that the host links no USB symbols and keeps VxD constants outside BSS.
import argparse
from pathlib import Path
import re
import subprocess
import sys

PREFIXES = ("usb_", "uhci_", "ehci_", "xhci_", "msc_")
# These shared codecs read descriptor bytes already in memory.
USB_DESCRIPTOR_VALIDATOR = re.compile(
    r"^\s*[0-9a-f]+:[0-9a-f]+[*+]?\s+_?rdch_usb_(?:device|config)_valid_?\s*$",
    re.IGNORECASE,
)
VXD_MAPS = ("vxd.map", "vxd9x.map")
CONTROLLER_PREFIXES = ("dw_", "gpio_", "acpi_", "aml_", "i2cif_", "i2c_", "pci_reloc")
CONTROLLER_SYMBOL = re.compile(
    r"^\s*[0-9a-f]+:[0-9a-f]+[*+]?\s+_?(?:" + "|".join(CONTROLLER_PREFIXES) + r")",
    re.IGNORECASE | re.MULTILINE,
)
CONTROLLER_OBJECT = re.compile(
    r"^\s*Module:.*\b(?:dwi2c|gpio|acpi|aml|i2cif|i2c(?:9x)?|pci_?reloc)\.obj\b.*$",
    re.IGNORECASE | re.MULTILINE,
)
PS2_RELATIVE = re.compile(
    r"\b_?(?:Ps2Mouse(?:Identify|ReadParameters|Setup|Feed|Decode|Apply)|"
    r"wh_ps2_(?:mouse_\w+|reset_notice))_?\b",
    re.IGNORECASE,
)
SERIAL_OBJECTS = ("sertouch", "twser", "touchhost", "twhid", "twgest", "twcfg")
CONST_SEGMENTS = ("CONST", "CONST2")
ADDRESS = r"([0-9a-fA-F]+):([0-9a-fA-F]+)"
CONST_ROW = re.compile(
    rf"[ \t]*(CONST2?)[ \t]+\S+[ \t]+\S+[ \t]+{ADDRESS}"
    r"[ \t]+([0-9a-fA-F]+)(?:[ \t]+\S+)*[ \t]*"
)
BSS_ROW = re.compile(rf"^[ \t]*{ADDRESS}[*+]?[ \t]+_bss_begin[ \t]*$", re.MULTILINE)


def check_vxd_layout(contents):
    labels = BSS_ROW.findall(contents)
    if len(labels) != 1:
        raise ValueError("expected one _bss_begin label")
    bss_selector, bss_offset = (int(value, 16) for value in labels[0])
    seen = set()
    for line in contents.splitlines():
        fields = line.split(None, 1)
        if not fields or fields[0] not in CONST_SEGMENTS:
            continue
        name = fields[0]
        row = CONST_ROW.fullmatch(line)
        if row is None:
            raise ValueError(f"malformed {name} segment row: {line.strip()}")
        selector, offset, size = (int(value, 16) for value in row.groups()[1:])
        if selector != bss_selector or offset + size > bss_offset:
            raise ValueError(f"{name} must end at or before _bss_begin in the same selector")
        seen.add(name)
    for name in CONST_SEGMENTS:
        if name not in seen:
            raise ValueError(f"missing {name} segment")


def self_test(contents):
    label = BSS_ROW.search(contents)
    bss_offset = int(label[2], 16)
    lines = contents.splitlines()
    mutations = [(contents[:label.start()] + contents[label.end():], "_bss_begin")]
    for index, line in enumerate(lines):
        row = CONST_ROW.fullmatch(line)
        if row is None:
            continue
        name, selector, _, size = row.groups()
        # Preserve the row shape while placing its end exactly on the boundary.
        prefix = f"{name} DATA DGROUP {selector}:"
        start = bss_offset - int(size, 16)
        at_boundary = f"{prefix}{start:08x} {size}"
        overlap = f"{prefix}{start + 1:08x} {size}"
        check_vxd_layout("\n".join(lines[:index] + [at_boundary] + lines[index + 1:]))
        check_vxd_layout(f"{contents}\n{at_boundary} extra field\n")
        mutations.extend((
            (f"{contents}\n{overlap} extra field\n", name),
            (f"{contents}\n{prefix}invalid {size}\n", f"malformed {name}"),
            (f"{contents}\n{prefix}{start:08x} {size}z extra field\n", f"malformed {name}"),
        ))
    for name in CONST_SEGMENTS:
        missing = "\n".join(line for line in lines if line.split(None, 1)[:1] != [name])
        mutations.append((missing, f"missing {name}"))
    for mutated, expected in mutations:
        try:
            check_vxd_layout(mutated)
        except ValueError as error:
            if expected in str(error):
                continue
            raise
        raise ValueError(f"self-test accepted invalid {expected} layout")


def check_snapshot_stack(contents):
    errors = []
    functions = 0
    name = None
    code = False
    for line in contents.splitlines():
        segment = re.fullmatch(r"(\w+)\s+SEGMENT\b.*", line)
        if segment:
            code = "'CODE'" in line
            name = None
            continue
        if re.fullmatch(r"\w+\s+ENDS\s*", line):
            code = False
            name = None
            continue
        label = re.fullmatch(r"([a-zA-Z_]\w*):", line)
        if label and not re.fullmatch(r"L\d+", label[1]):
            # Only labels in a code segment are functions; data labels do not count.
            name = label[1] if code else None
            functions += bool(code)
        local = re.fullmatch(r"\s*sub\s+esp,\s*(\d+|[0-9a-f]+H)\s*", line, re.IGNORECASE)
        if name and local:
            amount = local[1]
            size = int(amount[:-1], 16) if amount.upper().endswith("H") else int(amount)
            if size > 256:
                errors.append(f"{name}: {size} bytes of stack locals exceeds 256")
    if errors:
        raise ValueError(", ".join(errors))
    if not functions:
        raise ValueError("no function labels in a code segment of the listing")


def snapshot_stack_self_test():
    """The gate rejects an over-bound frame and a listing with no code."""
    code = "_TEXT\t\tSEGMENT\tBYTE PUBLIC USE32 'CODE'\nf_:\n\tsub\t\tesp,%s\n\tret\n_TEXT\t\tENDS\n"
    data = "CONST\t\tSEGMENT\tDWORD PUBLIC USE32 'DATA'\ntable_:\n\tDB\t0\nCONST\t\tENDS\n"
    check_snapshot_stack(code % "100H")
    for bad in (code % "101H", data):
        try:
            check_snapshot_stack(bad)
        except ValueError:
            continue
        raise ValueError("stack self-test accepted an invalid listing")


def check_controller(contents):
    forbidden = [line.strip() for line in contents.splitlines()
                 if CONTROLLER_SYMBOL.match(line) or CONTROLLER_OBJECT.match(line)]
    if forbidden:
        raise ValueError("Platform controller code in RDCHID:\n  " + "\n  ".join(forbidden))


# wlink keeps the first definition of a symbol and goes on: W1027, "redefinition
# of ... ignored". The image then runs on whichever object is named first.
REDEFINED = re.compile(r"\bW1027\b|\bredefinition of\b", re.IGNORECASE)


def link(command):
    """Run the linker; a symbol defined twice fails like a link error."""
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="ascii", errors="replace")
    print(result.stdout, end="", flush=True)
    if result.returncode:
        return result.returncode
    twice = [line.strip() for line in result.stdout.splitlines() if REDEFINED.search(line)]
    if twice:
        print("Link check: symbols defined twice:\n  " + "\n  ".join(twice), file=sys.stderr)
        return 1
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("maps", nargs="+")
    parser.add_argument("--self-test", action="store_true", help="mutate each VxD map")
    parser.add_argument("--rdchid", action="store_true", help="also reject platform controller code")
    parser.add_argument("--snapshot-stack", action="store_true", help="check snapshot and decoder stack frames")
    parser.add_argument("--link", action="store_true", help="run the named linker command, strictly")
    args = parser.parse_args()
    if args.link:
        return link(args.maps)
    if args.snapshot_stack:
        try:
            snapshot_stack_self_test()
            for path in args.maps:
                try:
                    check_snapshot_stack(Path(path).read_text(encoding="ascii"))
                except ValueError as error:
                    raise ValueError(f"{path}: {error}") from error
        except (OSError, ValueError) as error:
            print(f"Stack check: {error}", file=sys.stderr)
            return 1
        print("Snapshot and descriptor decoder stack staging fits 256 bytes")
        return 0

    for path in args.maps:
        try:
            with open(path, encoding="ascii", errors="replace") as map_file:
                contents = map_file.read()
            found = [line for line in contents.splitlines()
                     if any(prefix in line.lower() for prefix in PREFIXES)
                     and not (args.rdchid and USB_DESCRIPTOR_VALIDATOR.fullmatch(line))]
            if found:
                raise ValueError("USB symbols in the core:\n  " + "\n  ".join(found))
            relative = [line.strip() for line in contents.splitlines()
                        if PS2_RELATIVE.search(line)]
            vxd = args.rdchid or Path(path).name.lower() in VXD_MAPS
            if relative and not vxd:
                raise ValueError("VxD relative PS/2 code in the DOS core:\n  " + "\n  ".join(relative))
            if vxd and not all(symbol in contents for symbol in ("Ps2MouseFeed_", "wh_ps2_mouse_mode_")):
                raise ValueError("missing common VxD relative PS/2 path")
            if args.rdchid:
                check_controller(contents)
                for obj in SERIAL_OBJECTS:
                    pattern = rf"^\s*Module:.*\b{obj}\.obj\b"
                    if not re.search(pattern, contents, re.IGNORECASE | re.MULTILINE):
                        raise ValueError(f"missing {obj}.obj in RDCHID")
            if args.rdchid or args.self_test or Path(path).name.lower() in VXD_MAPS:
                check_vxd_layout(contents)
            if args.self_test:
                self_test(contents)
                print(f"Link check: {path} layout mutation tests passed")
        except (OSError, ValueError) as error:
            print(f"Link check: {path}: {error}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
