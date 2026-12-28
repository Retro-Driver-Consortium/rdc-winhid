# SPDX-License-Identifier: GPL-2.0-or-later
"""Check that gen_tbprof.py rejects malformed profile rows and detects a stale output."""
import importlib.util
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
GEN = HERE.parent / "gen_tbprof.py"
HEADER = "vid\tpid\tmi\tbcd\tclass\ttransport\tdecoder\tquirks\tstart\tgroup\tsource"
GOOD = "1234\t0001\tany\t*\t*\thid\thid\t-\t-\tnone\tA"
TVSTART = HERE.parent.parent / "vendor" / "tvstart.c"
DUMP = "docs/issues/README.md"


def auto_evidence(ids, classes):
    """An evidence row with these classes for each shipped id of an id list."""
    lines = ["id\tclasses\tdump"]
    for line in ids.splitlines():
        if line.strip() and not line.startswith("#") and not line.startswith("test-only "):
            lines.append(f"{line.split(' ')[0]}\t{classes}\t{DUMP}")
    return "\n".join(lines) + "\n"


def gen(out, table_text, *extra, ids="# no shipped ids\n", classes="03", evidence=None):
    table = out / "t.tsv"
    table.write_bytes(table_text.replace("\n", "\r\n").encode("latin-1"))
    (out / "ids.txt").write_bytes(ids.replace("\n", "\r\n").encode("ascii"))
    if evidence is None:
        evidence = auto_evidence(ids, classes)
    (out / "ev.tsv").write_bytes(evidence.replace("\n", "\r\n").encode("ascii"))
    return subprocess.run([sys.executable, str(GEN), "--table", str(table),
                           "--ids", str(out / "ids.txt"), "--evidence", str(out / "ev.tsv"),
                           "--out", str(out / "t.inc"), *extra],
                          capture_output=True, text=True)


def row(vid="1234", pid="0001", mi="any", bcd="*", cls="*", transport="hid", decoder="hid",
        quirks="-", start="-", group="none", source="A"):
    return "\t".join((vid, pid, mi, bcd, cls, transport, decoder, quirks, start, group,
                      source)) + "\n"


def table(*rows):
    return HEADER + "\n" + "".join(rows)


SHIP = "# shipped\nUSB\\VID_1234&PID_0001\ntest-only USB\\VID_1234&PID_0002\n"


def check_programs():
    """The generator's table of programs with a required whole step agrees with tvstart.c."""
    spec = importlib.util.spec_from_file_location("gen_tbprof", GEN)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    text = TVSTART.read_text(encoding="ascii")
    arrays = {}
    for match in re.finditer(r"static const struct tb_step (\w+)\[\] = \{(.*?)\n\};", text,
                             re.DOTALL):
        steps = match.group(2).split("{ TB_STEP_")[1:]
        arrays[match.group(1)] = any(re.search(r"\bREQ\b|TB_SF_REQUIRED", step) and
                                     re.search(r"\bWHOLE\b|TB_REPLAY_WHOLE", step)
                                     for step in steps)
    rows = re.findall(r'\{ "([a-z0-9-]+)",\s+TV_\w+,\s+\w+,\s+(?:N\((\w+)\)|0),', text)
    failures = 0
    if len(rows) < 19 or not arrays:
        print("FAIL the start programs of tvstart.c were not found")
        return 1
    for name, steps in rows:
        whole = arrays.get(steps, False) if steps else False
        if module.PROGRAMS.get(name) != whole:
            print(f"FAIL gen_tbprof.py PROGRAMS[{name!r}] disagrees with tvstart.c ({whole})")
            failures += 1
    if not failures:
        print(f"PASS the generator's program table matches tvstart.c ({len(rows)} programs)")
    return failures


def main():
    global GEN
    out = Path(sys.argv[1])
    if len(sys.argv) > 2:
        GEN = Path(sys.argv[2])     # a planted fault's copy of the generator
    out.mkdir(parents=True, exist_ok=True)
    failures = 0
    untried = "# shipped\nUSB\\VID_1234&PID_0003 untried\n"
    result = gen(out, table(row(pid="0003", transport="vendor", decoder="gunze")), ids=untried,
                 evidence="id\tclasses\tdump\n")
    if result.returncode:
        print(f"FAIL an untried id with a row and no evidence was refused: {result.stderr.strip()}")
        failures += 1
    result = gen(out, table(row()), ids=untried, evidence="id\tclasses\tdump\n")
    if result.returncode != 1 or "has no profile row" not in result.stderr:
        print("FAIL an untried id without a profile row was taken")
        failures += 1
    bad = [
        ("no header", GOOD + "\n", "header"),
        ("wrong header", HEADER.replace("bcd", "rev") + "\n" + GOOD + "\n", "header"),
        ("header without class", HEADER.replace("\tclass", "") + "\n" + GOOD + "\n", "header"),
        ("short row", table(row()[:-3] + "\n"), "columns"),
        ("long row", table(row()[:-1] + "\textra\n"), "columns"),
        ("vid not hex", table(row(vid="12G4")), "vid"),
        ("pid too short", table(row(pid="001")), "pid"),
        ("mi star", table(row(mi="*")), "mi"),
        ("mi three digits", table(row(mi="100")), "mi"),
        ("mi word", table(row(mi="all")), "mi"),
        ("bcd one value", table(row(bcd="0100")), "bcd"),
        ("bcd backwards", table(row(bcd="0200-0100")), "backwards"),
        ("class one digit", table(row(cls="3")), "class"),
        ("class word", table(row(cls="hid")), "class"),
        ("hid transport, vendor class", table(row(cls="FF")), "class 03"),
        ("transport", table(row(transport="bulk")), "transport"),
        ("decoder", table(row(decoder="egalx")), "decoder"),
        ("vendor with hid decoder", table(row(transport="vendor")), "vendor packet"),
        ("unknown quirk", table(row(quirks="not-seen-up")), "quirk"),
        ("start name", table(row(start="Egalax")), "start"),
        ("group", table(row(group="pen")), "group"),
        ("group tag", table(row(group="pen-touch:")), "group"),
        ("empty source", table(row(source="")), "source"),
        ("quote in source", table(row(source='a"b')), "source"),
        ("not ASCII", table(row(source="caf\xe9")), "ASCII"),
        ("duplicate", table(row(), row(source="B")), "overlaps"),
        ("overlapping bcd", table(row(mi="01", bcd="0100-01FF"), row(mi="01", bcd="01FF-0300")),
         "overlaps"),
        ("any meets a number", table(row(mi="01"), row(mi="any", bcd="0100-0100")), "overlaps"),
        ("any meets whole", table(row(mi="whole"), row(mi="any")), "overlaps"),
        ("class * meets 03", table(row(mi="01", cls="03"), row(mi="01")), "overlaps"),
        ("bcd * meets a range", table(row(mi="02", cls="FF", transport="vendor", decoder="panjit"),
                                      row(mi="02", bcd="0000-0001", cls="FF", transport="vendor",
                                          decoder="panjit")), "overlaps"),
        ("unknown start program", table(row(start="foo")), "known program"),
        ("a required whole program on any", table(row(cls="FF", transport="vendor",
                                                      decoder="egalax")), "required whole"),
        ("a required whole program on a function",
         table(row(mi="01", cls="FF", transport="vendor", decoder="panjit", start="mtouch")),
         "required whole"),
        ("dmc by default on a function",
         table(row(mi="00", cls="FF", transport="vendor", decoder="dmc")), "required whole"),
    ]
    whole = "USB\\VID_1234&PID_0001\n"
    rev = "USB\\VID_1234&PID_0001&REV_0100\n"
    rev_mi = "USB\\VID_1234&PID_0001&REV_0200&MI_01 hosted\n"
    vendor = dict(cls="FF", transport="vendor", decoder="panjit")
    # (name, ids, table): the generator must reject each for a gap.
    coverage = [
        ("gap at the top", whole, table(row(bcd="0000-7FFF"))),
        ("gap at the bottom", whole, table(row(bcd="0001-FFFF"))),
        ("gap in the middle", whole, table(row(bcd="0000-00FF"), row(bcd="0101-FFFF"))),
        ("whole-device rows with a gap", whole, table(row(mi="whole", bcd="0000-0FFF"))),
        ("one class covered, the other not", whole,
         table(row(cls="03"), row(bcd="0000-00FF", **vendor))),
        ("an MI id whose function rows leave a gap", "USB\\VID_1234&PID_0001&MI_01\n",
         table(row(mi="whole"), row(mi="01", bcd="0000-0100"))),
        ("a revision outside the rows", rev, table(row(bcd="0000-00FF"))),
        ("a revision covered for one class only", rev,
         table(row(cls="03", bcd="0100-0100"), row(bcd="0200-FFFF", **vendor))),
        ("a revision and MI outside the function rows", rev_mi,
         table(row(mi="01", bcd="0000-01FF"))),
        ("a lower-case id with tags", "usb\\vid_1234&pid_0001 hosted\n",
         table(row(bcd="0000-00FF"))),
    ]
    # (name, ids, classes the evidence names, table, message): evidence-driven refusals.
    by_evidence = [
        ("an evidenced class with no row", whole, "03,FF", table(row(cls="03")),
         "class FF: rows do not cover"),
        ("a vendor class with no row and no HID", whole, "FF", table(row(pid="0009")),
         "class FF: rows do not cover"),
        ("a row class the evidence does not name", whole, "03",
         table(row(cls="03"), row(mi="whole", **vendor)), "not in its evidence"),
        ("a revision id with an evidenced class missing", rev, "03,FF",
         table(row(cls="03", bcd="0100-0100")), "class FF: rows do not cover revision 0100"),
        ("a * HID row does not serve a vendor class", whole, "03,FF", table(row()),
         "class FF: rows do not cover"),
        ("a * vendor row does not serve HID", whole, "03,FF",
         table(row(transport="vendor", decoder="panjit")), "class 03: rows do not cover"),
    ]
    # Revision-qualified ids of one model whose class changes between revisions.
    two_revs = "USB\\VID_1234&PID_0001&REV_0100\nUSB\\VID_1234&PID_0001&REV_0200\n"
    two_revs_ev = ("id\tclasses\tdump\nUSB\\VID_1234&PID_0001&REV_0100\t03\t" + DUMP +
                   "\nUSB\\VID_1234&PID_0001&REV_0200\tFF\t" + DUMP + "\n")
    result = gen(out, table(row(cls="03", bcd="0100-0100"), row(bcd="0200-0200", **vendor)),
                 ids=two_revs, evidence=two_revs_ev)
    if result.returncode != 0:
        print(f"FAIL a class change between revisions was refused: {result.stderr.strip()}")
        failures += 1
    result = gen(out, table(row(cls="03", bcd="0100-0200"), row(bcd="0200-0200", **vendor)),
                 ids=two_revs, evidence=two_revs_ev)
    if result.returncode != 1 or "not in its evidence" not in result.stderr:
        print(f"FAIL a HID row reaching the vendor revision was accepted: {result.stderr.strip()}")
        failures += 1
    result = gen(out, table(row(cls="03"), row(mi="whole", **vendor)), ids=whole, classes="03,FF")
    if result.returncode != 0:
        print(f"FAIL HID and vendor rows for their classes were refused: {result.stderr.strip()}")
        failures += 1
    for name, ids, classes, text, message in by_evidence:
        result = gen(out, text, ids=ids, classes=classes)
        if result.returncode != 1 or message not in result.stderr:
            print(f"FAIL evidence accepted or misreported: {name}: {result.stderr.strip()}")
            failures += 1
    # (name, ids, evidence text, message): the evidence file itself.
    ev_head = "id\tclasses\tdump\n"
    ev_whole = "USB\\VID_1234&PID_0001\t03\t" + DUMP + "\n"
    bad_evidence = [
        ("a shipped id with no evidence row", whole, ev_head, "has no evidence row"),
        ("evidence for an id that is not shipped", whole,
         ev_head + ev_whole + "USB\\VID_1234&PID_0002\t03\t" + DUMP + "\n", "not a shipped id"),
        ("evidence for another revision", rev, ev_head + ev_whole, "not a shipped id"),
        ("a second evidence row", whole, ev_head + ev_whole + ev_whole, "second evidence row"),
        ("a missing dump", whole, ev_head + "USB\\VID_1234&PID_0001\t03\tdocs/none.md\n",
         "is not a file"),
        ("a dump outside the repository", whole,
         ev_head + "USB\\VID_1234&PID_0001\t03\t../x.md\n", "is not a file"),
        ("a one-digit class", whole, ev_head + "USB\\VID_1234&PID_0001\t3\t" + DUMP + "\n",
         "classes"),
        ("a repeated class", whole,
         ev_head + "USB\\VID_1234&PID_0001\t03,03\t" + DUMP + "\n", "classes"),
        ("tags in an evidence id", whole,
         ev_head + "USB\\VID_1234&PID_0001 hosted\t03\t" + DUMP + "\n", "not an id"),
        ("a wrong evidence header", whole, "id\tclass\tdump\n" + ev_whole, "header"),
    ]
    for name, ids, evidence, message in bad_evidence:
        result = gen(out, table(row()), ids=ids, evidence=evidence)
        if result.returncode != 1 or message not in result.stderr:
            print(f"FAIL evidence file accepted or misreported: {name}: {result.stderr.strip()}")
            failures += 1
    for name, text, message in bad:
        result = gen(out, text)
        if result.returncode != 1 or message not in result.stderr:
            print(f"FAIL generator accepted or misreported: {name}: {result.stderr.strip()}")
            failures += 1
    for name, ids, text in coverage:
        result = gen(out, text, ids=ids, classes="03,FF" if "FF" in text else "03")
        if result.returncode != 1 or "gap" not in result.stderr:
            print(f"FAIL coverage accepted or misreported: {name}: {result.stderr.strip()}")
            failures += 1
        # The same rows for an id that is not shipped are only candidates.
        if gen(out, text).returncode != 0:
            print(f"FAIL coverage applied to an id that is not shipped: {name}")
            failures += 1
    # (name, ids, table): the generator must take each.
    good = [
        ("whole and a number do not meet", SHIP,
         table(row(mi="whole", bcd="0000-00FF"), row(mi="whole", bcd="0100-FFFF"),
               row(mi="01", cls="03"), row(mi="01", **vendor))),
        ("a test-only id with a gap", SHIP, table(row(pid="0002", bcd="0000-0001"))),
        ("an id with no row", SHIP, table(row(pid="0009"))),
        ("function rows do not bind a whole-device id", whole,
         table(row(mi="01", bcd="0000-0001"))),
        ("a revision covered by a range", rev, table(row(bcd="0100-01FF"))),
        ("a revision covered for each class", rev,
         table(row(cls="03", bcd="0100-0100"), row(bcd="0000-0100", **vendor))),
        ("a revision and MI covered by an any row", rev_mi,
         table(row(mi="any", bcd="0200-0200"), row(mi="whole", bcd="0000-0001"))),
        ("a revision on a function covered by its MI row", rev_mi,
         table(row(mi="01", bcd="01FF-0200"))),
        ("a HID id with no row at all", whole, table(row(pid="0009"))),
        ("a required whole program on a whole row", whole,
         table(row(cls="03"), row(mi="whole", cls="FF", transport="vendor", decoder="egalax"))),
        ("tags and upper-case hex", "USB\\VID_1234&PID_0001&REV_00AB hosted\n"
         "USB\\VID_1234&PID_0001&REV_00ac\n", table(row(bcd="00AB-00AC"))),
    ]
    for name, ids, text in good:
        two_classes = ("a revision covered for each class",
                       "a required whole program on a whole row")
        result = gen(out, text, ids=ids, classes="03,FF" if name in two_classes else "03")
        if result.returncode != 0:
            print(f"FAIL generator refused: {name}: {result.stderr.strip()}")
            failures += 1
    for line in ("USB\\VID_1234\n", "USB\\VID_1234&PID_0001&MI_01&REV_0100\n",
                 "USB\\VID_1234&PID_0001&REV_100\n", "USB\\VID_1234&PID_0001  hosted\n",
                 "USB\\VID_1234&PID_0001 hosted,\n", "USB\\VID_1234&PID_0001&MI_001\n"):
        result = gen(out, table(row()), ids=line)
        if result.returncode != 1 or "not an id" not in result.stderr:
            print(f"FAIL a malformed id list line was accepted: {line.strip()}")
            failures += 1
    text = good[0][2]
    if gen(out, text, "--check", ids=SHIP).returncode != 1:
        print("FAIL --check accepted a missing or stale output")
        failures += 1
    elif gen(out, text, ids=SHIP).returncode != 0 or \
            gen(out, text, "--check", ids=SHIP).returncode != 0:
        print("FAIL --check refused the output just generated")
        failures += 1
    else:
        inc = out / "t.inc"
        inc.write_bytes(inc.read_bytes() + b" ")
        if gen(out, text, "--check", ids=SHIP).returncode != 1:
            print("FAIL --check accepted a stale output")
            failures += 1
    failures += check_programs()
    if failures:
        print(f"FAIL generator validation: {failures} cases")
        return 1
    print(f"PASS generator validation: {len(bad)} malformed tables, {len(coverage)} coverage "
          f"gaps, {len(by_evidence)} evidence gaps and {len(bad_evidence)} bad evidence files "
          f"rejected, {len(good)} good tables taken, stale output found")
    return 0


if __name__ == "__main__":
    sys.exit(main())
