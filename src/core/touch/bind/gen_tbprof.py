# SPDX-License-Identifier: GPL-2.0-or-later
"""Generate tbprof.inc, the profile rows of record 0030 section 4, from touch-profiles.tsv."""
import argparse
from pathlib import Path
import re
import sys

BIND = Path(__file__).resolve().parent
INCLUDE = BIND.parent.parent.parent / "include"
TABLE = INCLUDE / "touch-profiles.tsv"
IDS = INCLUDE / "touch-ids.txt"
EVIDENCE = INCLUDE / "touch-evidence.tsv"
sys.path.insert(0, str(INCLUDE))
import touch_ids  # noqa: E402  (the one id grammar, record 0030 sections 3.2 to 3.4)
ROOT = INCLUDE.parent.parent
OUTPUT = BIND / "tbprof.inc"
COLUMNS = ["vid", "pid", "mi", "bcd", "class", "transport", "decoder", "quirks", "start", "group",
           "source"]
TRANSPORTS = {"hid": "TB_TRANSPORT_HID", "vendor": "TB_TRANSPORT_VENDOR",
              "wacom": "TB_TRANSPORT_WACOM"}
# Record 0030 sections 8.2 and 8.4. A decoder name is accepted here before its code lands, so
# that a row can be reviewed with its decoder; the driver refuses a name it does not carry.
DECODERS = {"hid", "egalax", "etouch", "panjit", "mtouch", "itm", "eturbo", "gunze", "dmc",
            "irtouch", "irtouch-hires", "idealtek", "gtouch", "gotop", "jastec", "e2i", "zytronic", "tc45",
            "nexio", "elo", "wacom-graphire", "wacom-intuos", "wacom-pl", "wacom-ptu",
            "wacom-dtu", "wacom-tpc", "wacom-bamboo"}
# The start programs a row may name, and whether each has a required step marked whole: a
# request to the device, which section 4.4 keeps off function nodes. "hid" is the default HID
# program (tb_hid_program); the vendor programs are those of src/core/touch/vendor/tvstart.c,
# which the host tests compare with this table.
PROGRAMS = {"hid": False, "egalax": True, "etouch": False, "panjit": False, "mtouch": True,
            "itm": False, "eturbo": False, "gunze": False, "dmc": True, "irtouch": False,
            "irtouch-hires": False, "idealtek": False, "gtouch": False, "gotop": False,
            "jastec": False, "e2i": False, "zytronic": False, "tc45": False, "nexio": False,
            "elo": False,
            # The Wacom mode switch (src/core/touch/wacom/twacom.c): HID class requests only.
            "wacom-graphire": False, "wacom-bamboo": False, "wacom-tpc": False}
# Record 0030 section 4.2: each flag arrives with the first row that needs it.
QUIRKS = {}
HEX4 = re.compile(r"[0-9A-Fa-f]{4}")
HEX2 = re.compile(r"[0-9A-Fa-f]{2}")
NAME = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*")
SOURCE = re.compile(r"[ -~]+")


def read_rows(path):
    data = path.read_bytes()
    try:
        text = data.decode("ascii")
    except UnicodeDecodeError:
        raise ValueError(f"{path.name}: not ASCII")
    rows = []
    header = None
    for number, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        fields = line.split("\t")
        if header is None:
            if fields != COLUMNS:
                raise ValueError(f"line {number}: the header must be {' '.join(COLUMNS)}")
            header = fields
            continue
        if len(fields) != len(COLUMNS):
            raise ValueError(f"line {number}: {len(fields)} columns, {len(COLUMNS)} expected")
        rows.append((number, dict(zip(COLUMNS, fields))))
    if header is None:
        raise ValueError(f"{path.name}: no header row")
    return rows


def parse_row(number, row):
    where = f"line {number}"
    for key in ("vid", "pid"):
        if not HEX4.fullmatch(row[key]):
            raise ValueError(f"{where}: {key} {row[key]!r} is not four hexadecimal digits")
    vid, pid = int(row["vid"], 16), int(row["pid"], 16)
    if row["mi"] in ("whole", "any"):
        mi = row["mi"]
    elif HEX2.fullmatch(row["mi"]):
        mi = int(row["mi"], 16)
    else:
        raise ValueError(f"{where}: mi {row['mi']!r} is not whole, any or 00 to FF")
    if row["bcd"] == "*":
        bcd = None
    else:
        parts = row["bcd"].split("-")
        if len(parts) != 2 or not all(HEX4.fullmatch(part) for part in parts):
            raise ValueError(f"{where}: bcd {row['bcd']!r} is not * or llll-hhhh")
        bcd = (int(parts[0], 16), int(parts[1], 16))
        if bcd[0] > bcd[1]:
            raise ValueError(f"{where}: bcd range {row['bcd']} runs backwards")
    if row["class"] == "*":
        cls = None
    elif HEX2.fullmatch(row["class"]):
        cls = int(row["class"], 16)
    else:
        raise ValueError(f"{where}: class {row['class']!r} is not * or two hexadecimal digits")
    if row["transport"] in ("hid", "wacom") and cls not in (None, 3):
        raise ValueError(f"{where}: the {row['transport']} transport serves class 03 only")
    if row["transport"] not in TRANSPORTS:
        raise ValueError(f"{where}: transport {row['transport']!r} is not hid, vendor or wacom")
    if row["decoder"] not in DECODERS:
        raise ValueError(f"{where}: unknown decoder {row['decoder']!r}")
    if row["transport"] == "vendor" and (row["decoder"] == "hid" or
                                         row["decoder"].startswith("wacom-")):
        raise ValueError(f"{where}: decoder {row['decoder']} is not a vendor packet decoder")
    if (row["transport"] == "wacom") != row["decoder"].startswith("wacom-"):
        raise ValueError(f"{where}: the wacom transport takes the wacom- decoders and they "
                         f"take it")
    if row["quirks"] == "-":
        quirks = []
    else:
        quirks = row["quirks"].split(",")
        for quirk in quirks:
            if quirk not in QUIRKS:
                raise ValueError(f"{where}: unknown quirk {quirk!r}")
        if len(set(quirks)) != len(quirks):
            raise ValueError(f"{where}: repeated quirk")
    if row["start"] != "-" and row["start"] not in PROGRAMS:
        raise ValueError(f"{where}: start {row['start']!r} is not - or a known program")
    program = row["start"] if row["start"] != "-" else \
        "hid" if row["transport"] == "hid" else row["decoder"]
    if program not in PROGRAMS:
        raise ValueError(f"{where}: decoder {row['decoder']} has no start program; name one")
    if PROGRAMS[program] and mi != "whole":
        raise ValueError(f"{where}: program {program} has a required whole step, so its rows "
                         f"take mi whole only (record 0030 section 4.4)")
    if row["group"] == "none":
        group = None
    elif row["group"].startswith("pen-touch:") and NAME.fullmatch(row["group"][10:]):
        group = row["group"][10:]
    else:
        raise ValueError(f"{where}: group {row['group']!r} is not none or pen-touch:<tag>")
    source = row["source"]
    if not SOURCE.fullmatch(source) or source != source.strip() or '"' in source or \
            "\\" in source:
        raise ValueError(f"{where}: source {source!r} is empty or not plain text")
    return {"vid": vid, "pid": pid, "mi": mi, "bcd": bcd, "cls": cls, "transport": row["transport"],
            "decoder": row["decoder"], "quirks": quirks, "start": row["start"],
            "group": group, "source": source, "test": source.startswith("test-only"),
            "line": number}


def scopes_meet(a, b):
    return a == "any" or b == "any" or a == b


def check_overlap(rows):
    """Record 0030 section 4.1: rows of one id whose mi scopes, classes and bcd ranges all
    intersect are rejected."""
    for index, row in enumerate(rows):
        for other in rows[:index]:
            if (row["vid"], row["pid"]) != (other["vid"], other["pid"]):
                continue
            a = row["bcd"] or (0, 0xFFFF)
            b = other["bcd"] or (0, 0xFFFF)
            if scopes_meet(row["mi"], other["mi"]) and \
                    (row["cls"] is None or other["cls"] is None or row["cls"] == other["cls"]) \
                    and a[0] <= b[1] and b[0] <= a[1]:
                raise ValueError(f"line {row['line']}: overlaps line {other['line']} "
                                 f"(mi, class and bcd intersect)")


def shipped_ids(path):
    """The shipped ids of touch-ids.txt as (vid, pid, rev or None, mi or None), read with the
    one grammar of record 0030 section 3.2 (src/include/touch_ids.py)."""
    try:
        return {entry.key() for entry in touch_ids.shipped(touch_ids.read(path))
                if touch_ids.UNTRIED not in entry.tags}
    except ValueError as error:
        raise ValueError(f"{path.name}: {error}") from None


def covers(ranges, rev):
    """A revision-qualified id needs its revision covered; a revisionless one 0000 to FFFF."""
    if rev is not None:
        return any(lo <= rev <= hi for lo, hi in ranges)
    reach = -1
    for lo, hi in sorted(ranges):
        if lo > reach + 1:
            break
        reach = max(reach, hi)
    return reach >= 0xFFFF


EVIDENCE_COLUMNS = ["id", "classes", "dump"]


def read_evidence(path, shipped, root):
    """Section 4.1: one row per shipped id naming the interface classes its descriptor dumps
    show and where the dump is recorded; no row for an id that is not shipped."""
    evidence = {}
    header = None
    for number, line in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        fields = line.split("\t")
        if header is None:
            if fields != EVIDENCE_COLUMNS:
                raise ValueError(f"{path.name} line {number}: the header must be "
                                 f"{' '.join(EVIDENCE_COLUMNS)}")
            header = fields
            continue
        where = f"{path.name} line {number}"
        if len(fields) != len(EVIDENCE_COLUMNS):
            raise ValueError(f"{where}: {len(fields)} columns, {len(EVIDENCE_COLUMNS)} expected")
        match = touch_ids.ID_RE.fullmatch(fields[0])
        if not match:
            raise ValueError(f"{where}: not an id: {fields[0]!r}")
        vid, pid, rev, mi = match.group("vid", "pid", "rev", "mi")
        key = (int(vid, 16), int(pid, 16), int(rev, 16) if rev else None,
               int(mi, 16) if mi else None)
        classes = fields[1].split(",")
        if not all(HEX2.fullmatch(c) for c in classes) or len(set(classes)) != len(classes):
            raise ValueError(f"{where}: classes {fields[1]!r} are not distinct two-digit hex")
        dump = fields[2]
        if not dump or dump.startswith("/") or ".." in dump.split("/") or \
                not (root / dump).is_file():
            raise ValueError(f"{where}: dump {dump!r} is not a file of the repository")
        if key in evidence:
            raise ValueError(f"{where}: a second evidence row for {fields[0]}")
        if key not in shipped:
            raise ValueError(f"{where}: {fields[0]} is not a shipped id of touch-ids.txt")
        evidence[key] = {int(c, 16) for c in classes}
    if header is None:
        raise ValueError(f"{path.name}: no header row")
    for key in shipped:
        if key not in evidence:
            vid, pid, rev, mi = key
            raise ValueError(f"shipped id {vid:04X}:{pid:04X}"
                             f"{'' if rev is None else f' REV {rev:04X}'}"
                             f"{'' if mi is None else f' MI {mi:02X}'} has no evidence row")
    return evidence


def serves(row, cls):
    """Whether a row's transport takes an interface of class cls (tb_select, section 5.2):
    hid takes 03 only; vendor takes its named class, or under "*" any class but 03."""
    if row["transport"] == "hid":
        return cls == 3 and row["cls"] in (None, 3)
    return row["cls"] == cls if row["cls"] is not None else cls != 3


def check_coverage(rows, shipped, evidence):
    """Section 4.1: for each class a shipped id's evidence names, the rows of its mi scope (the
    id's MI or any, else whole or any) whose transport serves that class cover its revision,
    or 0000 to FFFF without one. A HID class with no row is the default profile's; any other
    class needs rows. A row of the scope that reaches the id's revision with a named class
    the evidence does not name is refused."""
    for key in sorted(shipped, key=lambda i: tuple(-1 if v is None else v for v in i)):
        vid, pid, rev, mi = key
        scope = {mi, "any"} if mi is not None else {"whole", "any"}
        applying = [row for row in rows if not row["test"] and row["vid"] == vid and
                    row["pid"] == pid and row["mi"] in scope]
        node = f"MI_{mi:02X}" if mi is not None else "whole device"
        name = f"shipped id {vid:04X}:{pid:04X} ({node})"
        for row in applying:
            lo, hi = row["bcd"] or (0, 0xFFFF)
            if rev is not None and not lo <= rev <= hi:
                continue
            if row["cls"] is not None and row["cls"] not in evidence[key]:
                raise ValueError(f"line {row['line']}: {name}: class {row['cls']:02X} "
                                 f"is not in its evidence")
        for cls in sorted(evidence[key]):
            ranges = [row["bcd"] or (0, 0xFFFF) for row in applying if serves(row, cls)]
            if not ranges and cls == 3 and not any(row["cls"] in (None, 3) for row in applying):
                continue
            if not covers(ranges, rev):
                what = f"revision {rev:04X}" if rev is not None else "bcd 0000 to FFFF"
                raise ValueError(f"{name} class {cls:02X}: rows do not cover {what} (a gap)")


def check_untried(rows, path):
    """An untried id has no dump to check rows against; it must at least have a row."""
    for entry in touch_ids.shipped(touch_ids.read(path)):
        if touch_ids.UNTRIED in entry.tags and not any(
                not row["test"] and (row["vid"], row["pid"]) == (entry.vid, entry.pid) for row in rows):
            raise ValueError(f"untried id {entry.id} has no profile row")


MI = {"whole": "TB_MI_WHOLE", "any": "TB_MI_ANY"}


def generate(table, ids, evidence_path=EVIDENCE, root=ROOT):
    rows = [parse_row(number, row) for number, row in read_rows(table)]
    check_overlap(rows)
    shipped = shipped_ids(ids)
    check_coverage(rows, shipped, read_evidence(evidence_path, shipped, root))
    check_untried(rows, ids)
    lines = ["/* SPDX-License-Identifier: GPL-2.0-or-later */",
             "/* Generated by gen_tbprof.py from touch-profiles.tsv: the rows of a",
             "   struct tb_profile array. Do not edit. */"]
    for row in rows:
        lo, hi = row["bcd"] if row["bcd"] else (0, 0xFFFF)
        quirks = " | ".join("TB_Q_" + QUIRKS[q] for q in row["quirks"]) or "0UL"
        group = f'"{row["group"]}"' if row["group"] else "NULL"
        mi = MI.get(row["mi"], str(row["mi"]))
        cls = "TB_CLASS_ANY" if row["cls"] is None else f"0x{row['cls']:02X}"
        lines.append(
            f'    {{ 0x{row["vid"]:04X}, 0x{row["pid"]:04X}, {mi}, '
            f'0x{lo:04X}, 0x{hi:04X}, {0 if row["bcd"] else 1}, {cls}, '
            f'{TRANSPORTS[row["transport"]]}, "{row["decoder"]}", {quirks}, '
            f'"{row["start"]}", {group}, "{row["source"]}", {1 if row["test"] else 0} }},')
    lines.append("")
    return "\r\n".join(lines).encode("ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="fail when the output is stale")
    parser.add_argument("--table", type=Path, default=TABLE)
    parser.add_argument("--ids", type=Path, default=IDS, help="the shipped id list")
    parser.add_argument("--evidence", type=Path, default=EVIDENCE,
                        help="the descriptor evidence of each shipped id")
    parser.add_argument("--out", type=Path, default=OUTPUT)
    args = parser.parse_args()
    try:
        expected = generate(args.table, args.ids, args.evidence)
    except (OSError, ValueError) as error:
        parser.exit(1, f"gen_tbprof.py: {error}\n")
    if args.check:
        if not args.out.is_file() or args.out.read_bytes() != expected:
            parser.exit(1, f"{args.out.name} is stale. Run src/core/touch/bind/gen_tbprof.py.\n")
    else:
        args.out.write_bytes(expected)


if __name__ == "__main__":
    main()
