"""Audit raw PCI and register references and the linked SMBus adapter."""
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]

RAW = re.compile(r"\bUNDEF\b.*\|\s+(?:__imp_)?_?(?:OsPciWrite|HalSetBusDataByOffset|pci_wr8|pci_enable)(?:@\d+|_)?\s*$", re.M)
# Only the claim owner object may touch controller registers. The engine,
# pad code and adapter reach them through the adapter's checked hooks, so a
# START written straight to a port or a mapping is caught here.
RAW_IO = re.compile(r"\bUNDEF\b.*\|\s+(?:__imp_)?_?(?:OsIn(?:8|16|32)|OsOut(?:8|16|32)|"
                    r"OsMmio(?:Rd|Wr)(?:8|16|32)|(?:READ|WRITE)_(?:PORT|REGISTER)_U(?:CHAR|SHORT|LONG))"
                    r"(?:@\d+)?\s*$", re.M)
BINDING = ("smbus", "smbtp", "smbtpdec", "plat_smb_bus")


def binding_errors(symbols, stem, prefix, suffix):
    """Return the binding rule violations in one object's symbol dump."""
    errors = []
    if stem in BINDING and RAW_IO.search(symbols):
        errors.append("raw register reference")
    if stem == "smbus" and not re.search(
            rf"\bUNDEF\b.*\|\s+{prefix}PlatSmbPacedBlock{suffix}\s*$", symbols, re.M):
        errors.append("missing engine reference to PlatSmbPacedBlock")
    if stem == "plat_smb_bus" and not re.search(
            rf"\bUNDEF\b.*\|\s+{prefix}PlatSmbOwner\s*$", symbols, re.M):
        errors.append("missing adapter reference to PlatSmbOwner")
    return errors


# Inline register access leaves no symbol, so the bound sources are read
# too. Code that only builds without PLAT_SMB_BOUND is skipped.
SOURCES = ("src/core/smbus/nt/smbus.c", "src/core/smbus/nt/smbtp.c",
           "src/core/smbus/nt/smbtpdec.c", "src/common/smbus/plat_smb_bus.c")
RAW_SOURCE = re.compile(r"\bvolatile\b[^;=]*\*|\b(?:__asm|_?_?outp\w*|__out(?:byte|word|dword)(?:string)?|"
                        r"_?inp(?:w|d)?|__in(?:byte|word|dword)(?:string)?|"
                        r"(?:READ|WRITE)_(?:PORT|REGISTER)_\w+|Os(?:In|Out)(?:8|16|32)|"
                        r"OsMmio(?:Rd|Wr)\w*|Mmio(?:Rd|Wr)(?:8|16|32))\b")


def source_errors(text):
    """Return raw register access on lines that build with PLAT_SMB_BOUND."""
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n"), text, flags=re.S)
    stack, errors, active = [], [], []
    for number, line in enumerate(text.splitlines(), 1):
        line = line.split("//")[0]
        word = line.split()
        if word and word[0] in ("#if", "#ifdef", "#ifndef"):
            name = word[1] if len(word) > 1 else ""
            stack.append(None if name != "PLAT_SMB_BOUND" or word[0] == "#if"
                         else word[0] == "#ifdef")
            continue
        if word and word[0] in ("#else", "#elif"):
            if stack and stack[-1] is not None:
                stack[-1] = None if word[0] == "#elif" else not stack[-1]
            continue
        if word and word[0] == "#endif":
            if stack:
                stack.pop()
            continue
        if False in stack:
            continue
        active.append((number, line))
        if RAW_SOURCE.search(line):
            errors.append(f"line {number}: raw register access")
    # A cast or declaration split over lines, including macro bodies.
    joined = " ".join(line for _, line in active)
    if not errors and RAW_SOURCE.search(joined):
        errors.append("raw register access across lines")
    return errors


def check_sources(paths):
    for name in SOURCES:
        source = paths.platform_file(name) if name.startswith("src/common/") else ROOT / name
        errors = source_errors(source.read_text(encoding="ascii"))
        if errors:
            raise ValueError(f"{name}: {errors[0]}")


def self_check():
    """Negative controls: each rule rejects a crafted dump and accepts a clean one."""
    row = "008 00000000 UNDEF  notype ()    External     | {}\n"
    engine = row.format("_PlatSmbPacedBlock@36")
    adapter = row.format("_PlatSmbOwner")
    cases = (
        ("smbus", engine, []),
        ("smbus", engine + row.format("_OsOut8@8"), ["raw register reference"]),
        ("smbus", engine + row.format("__imp__WRITE_PORT_UCHAR@8"), ["raw register reference"]),
        ("smbtp", row.format("_OsMmioWr8@8"), ["raw register reference"]),
        ("smbus", "", ["missing engine reference to PlatSmbPacedBlock"]),
        ("plat_smb_bus", adapter, []),
        ("plat_smb_bus", "", ["missing adapter reference to PlatSmbOwner"]),
        ("platclaim", row.format("_OsOut8@8"), []),
    )
    for stem, symbols, expected in cases:
        found = binding_errors(symbols, stem, "_", "@36")
        if found != expected:
            raise ValueError(f"audit self-check {stem}: {found}, expected {expected}")
    intrinsics = ("inp", "_inp", "inpw", "_inpw", "inpd", "_inpd", "__inbyte",
             "__inword", "__indword", "__inbytestring", "__inwordstring", "__indwordstring",
             "__outbytestring", "__outwordstring", "__outdwordstring", "READ_PORT_UCHAR",
             "READ_PORT_USHORT", "READ_PORT_ULONG", "READ_PORT_BUFFER_UCHAR")
    for name in intrinsics:
        if not source_errors(f"#ifdef PLAT_SMB_BOUND\n{name}(p);\n#endif\n"):
            raise ValueError(f"audit self-check missed {name}")
    sources = (
        ("x = PlatSmbRead8(w, 0, &v);\n", []),
        ("*(volatile UCHAR *)p = 0x48;\n", ["line 1: raw register access"]),
        ("#ifndef PLAT_SMB_BOUND\nOsOut8(p, 0x48);\n#else\nOsOut8(p, 0x48);\n#endif\n",
         ["line 4: raw register access"]),
        ("#ifdef PLAT_SMB_BOUND\nx = 1;\n#else\nMmioWr8(p, 0x48);\n#endif\n", []),
        ("/* OsOut8 in a comment */\nx = 1;\n", []),
        ("#define POKE(p, v) (*(volatile UCHAR *)(p) = (v))\nPOKE(p, 0x48);\n",
         ["line 1: raw register access"]),
        ("*(volatile UCHAR\n  *)p = 0x48;\n", ["raw register access across lines"]),
    )
    for text, expected in sources:
        found = source_errors(text)
        if found != expected:
            raise ValueError(f"audit self-check source {text!r}: {found}, expected {expected}")


def check_nt(build, image, paths):
    check_sources(paths)
    output = Path(build.out_dir)
    objects = output / "obj" / image.name
    link_map = (output / (image.name + ".map")).read_text(encoding="ascii")
    for symbol, owner in (("PlatSmbOwner", "platclaim"), ("PlatSmbPacedBlock", "plat_smb_bus")):
        rows = re.findall(rf"^\s*[\da-f]+:[\da-f]+\s+_{symbol}(?:@\d+)?\s+.*\s+(\w+)\.obj\s*$",
                          link_map, re.M | re.I)
        if rows != [owner]:
            raise ValueError(f"{image.name}: {symbol} providers {rows}, expected {owner}")
    # Combined-image PCI relocation, ACPI OpRegions and I2C/GPIO are separate bindings.
    unrelated = {"platutil"}
    if image.name == "platnt":
        unrelated.update(("aml", "i2cctrl", "gpio"))
    for _, name in build.image_sources(image):
        stem = Path(name).stem
        if stem in unrelated:
            continue
        result = subprocess.run([str(Path(build.cl).with_name("DUMPBIN.EXE")), "/symbols",
                                 str(objects / (stem + ".obj"))],
                                env=build.env(), capture_output=True, text=True, check=True)
        if RAW.search(result.stdout) and stem != "platclaim":
            raise ValueError(f"{image.name}: raw PCI write reference in {name}")
        for error in binding_errors(result.stdout, stem, "_", "@36"):
            raise ValueError(f"{image.name}: {error} in {name}")


def check_wdm(build, image, output, linker, arch, paths):
    check_sources(paths)
    link_map = (output / (image.name + ".map")).read_text(encoding="ascii")
    prefix = "_" if arch == "x86" else ""
    suffix = "@36" if arch == "x86" else ""
    for symbol, owner in (("PlatSmbOwner", "wdmsmb"), ("PlatSmbPacedBlock", "plat_smb_bus")):
        symbol = prefix + symbol + (suffix if symbol == "PlatSmbPacedBlock" else "")
        rows = re.findall(rf"^\s*[\da-f]+:[\da-f]+\s+{symbol}\s+.*\s+(\w+)\.obj\s*$",
                          link_map, re.M | re.I)
        if rows != [owner]:
            raise ValueError(f"{arch}: {symbol} providers {rows}, expected {owner}")
    for _, name in build.image_sources(image):
        stem = Path(name).stem
        result = subprocess.run([str(linker), "/dump", "/symbols", str(output / (stem + ".obj"))],
                                capture_output=True, text=True, check=True)
        if bool(RAW.search(result.stdout)) != (stem == "wdmsmb"):
            raise ValueError(f"{arch}: unexpected raw PCI write reference status in {name}")
        for error in binding_errors(result.stdout, stem, prefix, suffix):
            raise ValueError(f"{arch}: {error} in {name}")
    print(f"{arch}: SMBus binding object and map checks passed")


if __name__ == "__main__":
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    import build

    from platform_paths import checked_platform

    self_check()
    paths = checked_platform()
    for image in build.IMAGES:
        if image.function == "smb":
            check_nt(build, image, paths)
    print("SMBus binding object and map checks passed")
