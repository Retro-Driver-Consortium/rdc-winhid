# SPDX-License-Identifier: GPL-2.0-or-later
"""The Apple trackpad INFs (design record 0032, section 3) against the rest of the tree:
python apple_inf.py. They list the same single interfaces, each of a family the decoder has and
reads, differ from the ordinary INFs in nothing else that installs, and no other INF names Apple."""
from pathlib import Path
import re
import sys

PAD = Path(__file__).resolve().parents[1]
SRC = PAD.parents[1]
PAIRS = {"rdcutapl.inf": "rdcutpad.inf", "rdcutap9.inf": "rdcutp9x.inf", "rdcutapw.inf": "rdcutpw.inf"}
MODEL = re.compile(r"^%Pad%=RDCUTPAD,USB\\VID_05AC&PID_([0-9A-F]{4})&MI_(0[12])$")


def lines(text):
    return [line.rstrip() for line in text.splitlines() if line.strip() and not line.startswith(";")]


def family_ids(source):
    """{product id: tp_type} of the bcm5974 table of tapple.c."""
    rows = re.findall(r'\{\s*"wellspring\w*",\s*0x(\w{4}), 0x(\w{4}), 0x(\w{4}),.*?DATAFORMAT\((TYPE\d)\)',
                      source, re.S)
    return {pid.upper(): kind for *pids, kind in rows for pid in pids}


def check(infs, table):
    """The faults of {name: text} against {product id: tp_type}."""
    faults = []
    first = None
    for name, ordinary in PAIRS.items():
        mine = lines(infs[name])
        models = [line for line in mine if "VID_" in line]
        matches = [MODEL.match(line) for line in models]
        if not models or not all(matches):
            faults.append(f"{name}: a model line that is not one interface of an Apple device")
            continue
        # one list in every model section: Windows 2000 and later have one each
        sections = {}
        section = ""
        for line in mine:
            if line.startswith("["):
                section = line
            elif "VID_" in line:
                match = MODEL.match(line)
                sections.setdefault(section, []).append((match[1], match[2]))
        ids = next(iter(sections.values()))
        first = first or ids
        if any(other != first for other in sections.values()):
            faults.append(f"{name}: not the ids of the others")
        if name == "rdcutapl.inf" and len(sections) != 3:
            faults.append(f"{name}: a model section without the ids")
        if len({pid for pid, _ in ids}) != len(ids):
            faults.append(f"{name}: an id twice")
        for pid, _ in ids:
            if pid == "0265":
                continue
            if pid not in table:
                faults.append(f"{name}: {pid} is in no family")
            elif table[pid] == "TYPE1":
                faults.append(f"{name}: {pid} has its button where it is not read")
        theirs = [line for line in lines(infs[ordinary]) if "RDCUTPAD_PICK" not in line]
        rest = [line for line in mine if "VID_" not in line and not line.startswith("Pad=")]
        theirs = [line for line in theirs if not line.startswith("Pad=")]
        rest = [line.replace("rdcutapl.cat", "rdcutpad.cat") for line in rest]
        if rest != theirs:
            faults.append(f"{name}: installs otherwise than {ordinary}")
    for name, text in infs.items():
        if name not in PAIRS and any("VID_05AC" in line.upper() and "RDCUTPAD" in line.upper()
                                     for line in lines(text)):
            faults.append(f"{name}: an ordinary INF names an Apple device")
    return faults


def main():
    infs = {path.name.lower(): path.read_text(encoding="ascii")
            for path in SRC.rglob("*") if path.suffix.lower() == ".inf"}
    table = family_ids((SRC / "core/touch/apple/tapple.c").read_text(encoding="ascii"))
    faults = check(infs, table)
    for fault in faults:
        print("FAIL", fault)
    altered = [
        ("rdcutapl.inf", "&MI_01\n", "\n"),
        ("rdcutapl.inf", "PID_0236&", "PID_0223&"),
        ("rdcutapl.inf", "PID_0236&", "PID_027A&"),
        ("rdcutap9.inf", "%Pad%=RDCUTPAD,USB\\VID_05AC&PID_0290&MI_02\n", ""),
        ("rdcutapw.inf", "HostedWheel,0x00000003,01", "HostedWheel,0x00000003,00"),
        ("rdcutapl.inf", "TouchpadTap,0x00010003,1", "TouchpadTap,0x00010003,0"),
        ("rdcutpad.inf", "USB\\RDCUTPAD_PICK\n", "USB\\VID_05AC&PID_0265&MI_01\n"),
    ]
    for name, old, new in altered:
        if old not in infs[name]:
            faults.append("altered")
            print(f"FAIL the alteration of {name} did not apply: {old!r}")
        elif not check({**infs, name: infs[name].replace(old, new, 1)}, table):
            faults.append("altered")
            print(f"FAIL an altered {name} passed: {old!r}")
    if not faults:
        print(f"PASS the Apple INFs, and {len(altered)} altered copies each failed")
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
