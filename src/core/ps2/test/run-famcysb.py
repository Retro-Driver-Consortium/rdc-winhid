#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the Cypress, Sentelic and BYD fixtures, then their planted faults.

Run from the checkout in WSL or Linux with GCC (32-bit and 64-bit):
    python3 src/core/ps2/test/run-famcysb.py <new build directory> [--id C-07] [-j 4]
Every build must pass as written; every row of famcysb-mutations.txt must
then build and print its expected FAIL line.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[4]
PS2 = "src/core/ps2/"
TABLE = ROOT / PS2 / "test/famcysb-mutations.txt"
SOURCES = [PS2 + name + ".c" for name in (
    "ps2", "synaptics", "elan", "alps", "alps_v3", "alps_v7", "mouse", "alps_v1", "alps_v4",
    "alps_v6", "alps_v8", "synold", "elan_v1", "focaltech", "cypress", "sentelic", "lifebook",
    "byd", "vmmouse", "ps2opt", "test/famdev", "test/tfamcysb")]
NT = ["-DUSB_HARNESS", "-Isrc/core/ps2", "-Isrc/core/engine/nt", "-Isrc/nt", "-Isrc/include",
      "-Isrc/core/touch/test/host/parity-stubs", "-Isrc/core/ps2/nt/test", "-Isrc/core/ps2/test"]
DOS = ["-DPS2_DOS9X", "-DPS2_DOS9X_TEST", "-Isrc/core/ps2", "-Isrc/include", "-Isrc/core/ps2/test"]
ON = ["-DPS2_FAM_CYPRESS=1", "-DPS2_FAM_SENTELIC=1", "-DPS2_FAM_BYD=1"]
OFF = ["-DPS2_FAM_CYPRESS=0", "-DPS2_FAM_SENTELIC=0", "-DPS2_FAM_BYD=0"]
# The fixture's transport repeats a refused byte as the adapters do and has the
# single send of its own; the 64-bit build keeps the default of ps2opt.c.
ONCE = "-DWH_PS2_HOST_SEND_ONCE"
BUILDS = {
    "nt": ["-m32", ONCE, *NT, *ON],
    "nt64": ["-m64", *NT, *ON],
    "nt-off": ["-m32", ONCE, *NT, *OFF],
    "dos": ["-m32", ONCE, *DOS, *ON],
    "dos-off": ["-m32", ONCE, *DOS, *OFF],
}
WARN = ["-std=gnu99", "-Wall", "-Wextra", "-Werror", "-Wno-format", "-Wno-unused-parameter",
        "-Wno-implicit-function-declaration"]


def read_table():
    rows = []
    for number, line in enumerate(TABLE.read_text(encoding="ascii").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        row = json.loads(line)
        if (type(row) is not list or len(row) != 6 or not all(isinstance(v, str) for v in row)
                or not re.fullmatch(r"C-\d\d\d?", row[0]) or row[1] not in BUILDS
                or PS2 + row[2] not in SOURCES or not row[3] or row[3] == row[4]
                or not row[5].startswith("FAIL ")):
            raise ValueError(f"{TABLE.name}:{number}: invalid row")
        rows.append(row)
    if len({row[0] for row in rows}) != len(rows):
        raise ValueError("duplicate mutation ids")
    return rows


def gcc(*args):
    subprocess.run([os.environ.get("CC", "gcc"), *args], cwd=ROOT, check=True,
                   capture_output=True, text=True)


def obj(work, build, source):
    return work / build / (Path(source).stem + ".o")


def compile_one(work, build, source):
    gcc(*WARN, *BUILDS[build], "-c", "-o", str(obj(work, build, source)), source)


def link_run(work, build, name, replaced=None, by=None):
    objects = [str(by if source == replaced else obj(work, build, source)) for source in SOURCES]
    exe = work / build / name
    gcc(BUILDS[build][0], "-o", str(exe), *objects)
    return subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)


def mutate(work, row):
    ident, build, name, before, after, expected = row
    source = PS2 + name
    text = (ROOT / source).read_bytes().replace(b"\r\n", b"\n").decode("ascii")
    if text.count(before) != 1:
        return f"{ident}: anchor not unique in {name}"
    path = work / build / f"{ident}.c"
    path.write_bytes(text.replace(before, after).encode("ascii"))
    try:
        gcc(*[w for w in WARN if w != "-Werror"], *BUILDS[build], "-c",
            "-o", str(path.with_suffix(".o")), str(path))
        result = link_run(work, build, ident, source, path.with_suffix(".o"))
    except subprocess.CalledProcessError as error:
        return f"{ident}: mutant does not build: {error.stderr[-400:]!r}"
    except subprocess.TimeoutExpired:
        return f"{ident}: mutant does not end"
    if not result.returncode:
        return f"{ident}: mutation survived"
    lines = result.stdout.splitlines()
    if expected not in lines:
        return f"{ident}: expected {expected!r}, got {lines[-4:]}"
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("output", type=Path, help="new writable build directory")
    parser.add_argument("--id", help="run only this mutation")
    parser.add_argument("-j", type=int, default=4, help="compilers at a time")
    args = parser.parse_args()
    rows = read_table()
    if args.id:
        rows = [row for row in rows if row[0] == args.id]
        if not rows:
            raise SystemExit(f"unknown mutation {args.id}")
    work = args.output.resolve()
    work.mkdir(parents=True, exist_ok=False)
    bad = 0
    with ThreadPoolExecutor(max_workers=args.j) as pool:
        for build in BUILDS:
            (work / build).mkdir()
        try:
            list(pool.map(lambda job: compile_one(work, *job),
                          [(build, source) for build in BUILDS for source in SOURCES]))
        except subprocess.CalledProcessError as error:
            print(f"FAIL compile\n{error.stderr[-2000:]}")
            return 1
        for build in BUILDS:
            result = link_run(work, build, "tfamcysb")
            print(f"{build}: {result.stdout}", end="")
            bad += result.returncode != 0
        if bad:
            print("FAIL unmutated fixtures")
            return 1
        failures = 0
        for row, failure in zip(rows, pool.map(lambda row: mutate(work, row), rows)):
            failures += failure is not None
            print(f"FAIL mutation {failure}" if failure else f"PASS mutation {row[0]} {row[1]} {row[5]}")
    print(f"{len(rows) - failures} of {len(rows)} mutations hit their expected check")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
