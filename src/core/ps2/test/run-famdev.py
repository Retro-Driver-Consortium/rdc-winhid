#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the scripted PS/2 pad self-check, then its planted faults.

Run from the checkout in WSL or Linux with GCC:
    python3 src/core/ps2/test/run-famdev.py <new build directory> [--id F-07]
The unmutated build must pass; every row of famdev-mutations.txt must then
build and print its expected FAIL line.
"""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[4]
FILES = (
    "src/include/wh_types.h",
    "src/include/wh_transport.h",
    "src/core/ps2/test/famdev.h",
    "src/core/ps2/test/famdev.c",
    "src/core/ps2/test/tfamdev.c",
    "qemu-models/hw/input/fampad_core.h",
    "qemu-models/hw/input/fampad_core.c",
)
TABLE = ROOT / "src/core/ps2/test/famdev-mutations.txt"


def read_table():
    rows = []
    for number, line in enumerate(TABLE.read_text(encoding="ascii").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        row = json.loads(line)
        if (type(row) is not list or len(row) != 5 or not all(isinstance(v, str) for v in row)
                or not re.fullmatch(r"F-\d\d", row[0]) or row[1] not in FILES
                or not row[2] or row[2] == row[3] or not row[4].startswith("FAIL ")):
            raise ValueError(f"{TABLE.name}:{number}: invalid row")
        rows.append(row)
    if len({row[0] for row in rows}) != len(rows):
        raise ValueError("duplicate mutation ids")
    return rows


def build(work, name):
    exe = work / name
    cc = os.environ.get("CC", "gcc")
    subprocess.run([cc, "-std=c89", "-pedantic", "-Wall", "-Wextra", "-Werror",
                    "-I", str(work / "src/include"), "-I", str(work / "src/core/ps2/test"),
                    str(work / "src/core/ps2/test/tfamdev.c"),
                    str(work / "src/core/ps2/test/famdev.c"), "-o", str(exe)],
                   check=True, capture_output=True)
    return subprocess.run([str(exe)], capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("output", type=Path, help="new writable build directory")
    parser.add_argument("--id", help="run only this mutation")
    args = parser.parse_args()
    rows = read_table()
    if args.id:
        rows = [row for row in rows if row[0] == args.id]
        if not rows:
            raise SystemExit(f"unknown mutation {args.id}")
    work = args.output.resolve()
    work.mkdir(parents=True, exist_ok=False)
    for name in FILES:
        (work / name).parent.mkdir(parents=True, exist_ok=True)
        data = (ROOT / name).read_bytes().replace(b"\r\n", b"\n")
        (work / name).write_bytes(data)
    result = build(work, "tfamdev")
    print(result.stdout, end="")
    if result.returncode:
        print("FAIL unmutated self-check")
        return 1
    failures = []
    for ident, name, before, after, expected in rows:
        path = work / name
        saved = path.read_bytes()
        text = saved.decode("ascii")
        if text.count(before) != 1:
            failures.append(f"{ident}: anchor not unique in {name}")
            continue
        try:
            path.write_bytes(text.replace(before, after).encode("ascii"))
            try:
                result = build(work, "mutant")
            except subprocess.CalledProcessError as error:
                failures.append(f"{ident}: mutant does not build: {error.stderr[-400:]!r}")
                continue
            lines = result.stdout.splitlines()
            if result.returncode == 1 and expected in lines:
                print(f"PASS mutation {ident} {expected}")
            elif not result.returncode:
                failures.append(f"{ident}: mutation survived")
            else:
                failures.append(f"{ident}: expected {expected!r}, got {lines[-4:]}")
        finally:
            path.write_bytes(saved)
    for failure in failures:
        print(f"FAIL mutation {failure}")
    print(f"{len(rows) - len(failures)} of {len(rows)} fampad mutations hit their expected check")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
