# SPDX-License-Identifier: GPL-2.0-or-later
"""Check rdchkind.tsv against record 0011 section 3.5 and the driver sources.

- The kinds table (3.5.1): tokens in order and the roles of each kind.
- The role table (3.5.2): each family's route is absent exactly where the
  record says so, and otherwise names the same components as the record's
  cell (MARKS).
- Each exclusion setting has a reader that reads it.
"""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import gen_rdchkind  # noqa: E402

ROOT = HERE.parents[2]
RECORD = ROOT / "docs/design/0011-install-and-use.md"
COLUMNS = (("95",), ("98FE", "98SE", "ME"), ("NT_X86", "NT_X64"), ("NT34",), ("DOS",))


# How the record's 3.5.2 cells name each component. A component of a route
# must be named in that route's cell, and a component named there must be
# in the route. The wording is per family group where it differs.
MARKS = {
    ("95", "98FE", "98SE", "ME"): {
        "vxd": r"RDCHID\.VXD", "mouse-driver": r"mouse\.drv",
        "ps2-binding": r"RDCMOU\.INF", "smbus-binding": r"RDCSMBD\.INF",
        "i2c-client": r"I2C client", "i2c-bus": r"I2C bus",
        "serial-touch": r"serial touch", "usb-touch": r"RDCTOUCH",
        "game-pads": r"RDCUPAD\.SYS", "usb-touchpad": r"RDCUTPAD\.SYS", "rdcwhl": r"RDCWHL",
        "settings-client": r"RDCHCF32", "rdchmon": r"RDCHMON",
        "status-view": r"status view"},
    ("NT_X86", "NT_X64", "NT34"): {
        "rdcps2": r"RDCPS2", "rdcsmb": r"RDCSMB", "rdcsmou": r"RDCSMOU",
        "rdcskbd": r"RDCSKBD", "rdchidi": r"RDCHIDI", "rdchidm": r"RDCHIDM",
        "rdchidk": r"RDCHIDK", "i2c-bus": r"I2C bus", "rdctser": r"RDCTSER",
        "machine-store": r"machine store", "rdctouch": r"RDCTOUCH",
        "rdcupad": r"RDCUPAD\.SYS", "rdcutpad": r"RDCUTPAD\.SYS", "rdchmon": r"RDCHMON",
        "rdchmon-agent": r"RDCHMON agent", "settings-client": r"RDCHCF32",
        "status-view": r"status view"},
    ("DOS",): {
        "rdchdrv": r"RDCHDRV\.SYS", "ps2-port": r"PS/2 port",
        "win-binding": r"RDCMOU\.DRV|Windows binding", "rdchid386": r"RDCHID\.386|Windows binding",
        "rdchi2c": r"RDCHI2C\.MOD", "plat-pair": r"platform pair",
        "serial-touch": r"serial touch", "rdcwhl": r"RDCWHL",
        "rdchcfg": r"RDCHCFG\.EXE", "win3-tools": r"RDCHCFGW\.EXE",
        "status-view": r"status"},
}


def component_errors(role, fam, cell, comps):
    marks = next(m for fams, m in MARKS.items() if fam in fams)
    named = {c for c, pat in marks.items() if re.search(pat, cell)}
    out = []
    for c in comps:
        if c not in marks:
            out.append(f"3.5.2 {role} {fam}: component {c} has no mark in check_kinds.py")
        elif c not in named:
            out.append(f"3.5.2 {role} {fam}: the record does not name {c}")
    for c in sorted(named - set(comps)):
        out.append(f"3.5.2 {role} {fam}: the record names {c}, the table does not plan it")
    return out


def section(text, start, end):
    a = text.index(start)
    b = text.index(end, a + len(start))
    return text[a:b]


def table_rows(text):
    rows = []
    for line in text.splitlines():
        if line.startswith("|") and not re.match(r"^\|[-| ]+\|$", line):
            rows.append([c.strip() for c in line.strip().strip("|").split("|")])
    return rows[1:]


def absent_families(cell, col):
    """Families of the column the record marks absent for this cell."""
    low = cell.lower()
    if low.startswith("absent"):
        return set(col)
    out = set()
    if "absent on 98 first edition" in low:
        out.add("98FE")
    if "absent on 98 first edition and me" in low:
        out.add("ME")
    return out


def reader_reads(reader, setting):
    path = ROOT / reader
    if not path.is_file():
        return False
    text = path.read_text(encoding="latin-1")
    if ":" not in setting:
        return False
    name = setting.split(":", 1)[1].split("=", 1)[0].lstrip("/")
    if name == "TouchEnable":
        # The setting's name is in touchhost.c, which asks the reader the
        # image passes: that must be a function of this file which hands
        # the name on, not NULL.
        host = (ROOT / "src/core/touch/host/touchhost.c").read_text(encoding="latin-1")
        call = re.search(r"TouchHostEnabled\((\w+),", text)
        if not call or call.group(1) == "NULL" or \
                not re.search(r'reader\(ctx, "TouchEnable"', host):
            return False
        body = re.search(r"\b" + call.group(1) + r"\([^;{]*\bchar \*(\w+)[^;{]*\)\s*\{(.*?)^\}",
                         text, re.S | re.M)
        return bool(body and re.search(r"\w*[Cc]onfig\w*\([^;()]*\b" + body.group(1) + r"\b",
                                       body.group(2)))
    return name in text or name.lower() in text.lower()


def main():
    errors = []
    try:
        t = gen_rdchkind.load()
    except gen_rdchkind.TableError as e:
        print(f"rdchkind.tsv: {e}")
        return 1
    text = RECORD.read_text(encoding="utf-8")
    kinds_sec = section(text, "#### 3.5.1 Kinds", "#### 3.5.2")
    rows = table_rows(kinds_sec)
    tokens = [r[1].strip("`") for r in rows]
    if tokens != [k[0] for k in t["kinds"]]:
        errors.append(f"3.5.1 tokens {tokens} differ from the table")
    for r, k in zip(rows, t["kinds"]):
        roles = [x.strip() for x in r[3].split(",")]
        if roles != k[2]:
            errors.append(f"3.5.1 {k[0]}: roles {roles} differ from {k[2]}")
    role_sec = section(text, "#### 3.5.2 Roles", "#### 3.5.3")
    roles_seen = []
    for r in table_rows(role_sec):
        if len(r) != 6:
            continue
        role = r[0]
        roles_seen.append(role)
        prev_absent = None
        for i, (cell, col) in enumerate(zip(r[1:], COLUMNS)):
            if cell == "as 95":
                marked = set(col) if prev_absent else set()
            else:
                marked = absent_families(cell, col)
            if i == 0:
                prev_absent = bool(marked)
            for fam in col:
                route = t["routes"].get((fam, role))
                if route is None:
                    errors.append(f"3.5.2 {role}: no route for {fam}")
                    continue
                if (route[0] is None) != (fam in marked):
                    errors.append(f"3.5.2 {role} {fam}: record says "
                                  f"{'absent' if fam in marked else 'a route'}, table differs")
                elif route[0] is not None:
                    text_cell = r[1] if cell == "as 95" else cell
                    if text_cell.startswith("as I2C_POINTER"):
                        text_cell = pointer_cell[i]
                    errors += component_errors(role, fam, text_cell, route[0])
        if role == "I2C_POINTER":
            pointer_cell = r[1:]
    if roles_seen != [r[0] for r in t["roles"]]:
        errors.append(f"3.5.2 roles {roles_seen} differ from the table")
    for fam, kind, comp, when, setting, reader, where in t["excls"]:
        for source in reader.split(",") if setting != "-" else ():
            if not reader_reads(source, setting):
                errors.append(f"{where}: {source} does not read {setting}")
    for e in errors:
        print(e)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
