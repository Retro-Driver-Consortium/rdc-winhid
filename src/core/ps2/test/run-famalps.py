#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the ALPS family fixtures, then their planted faults.

Run from the checkout in WSL or Linux with GCC and x86 multilib:
    python3 src/core/ps2/test/run-famalps.py <new build directory> [--id A-07]
tfamalps.c is built for the NT host (x86 and x64) and the DOS/9x host, with
every ALPS family on and with every one off. Each build must pass; every row
of famalps-mutations.txt must then build and print its expected FAIL line in
the build it names.
"""

import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[4]
PS2 = "src/core/ps2"
TREES = ("src/core/ps2", "src/core/engine/nt", "src/core/touch/test/host/parity-stubs", "src/include",
         "src/nt", "qemu-models/hw/input")
SOURCES = ("ps2", "synaptics", "elan", "alps", "alps_v3", "alps_v7", "mouse", "alps_v1", "alps_v4", "alps_v6",
           "alps_v8", "synold", "elan_v1", "focaltech", "cypress", "sentelic", "lifebook", "byd", "vmmouse",
           "ps2opt", "test/famdev", "test/tfamalps")
FAMILIES = ("V1", "V3_V5", "V4", "V6", "V7", "V8")
NT = ("-DUSB_HARNESS",)
DOS = ("-DPS2_DOS9X", "-DPS2_DOS9X_TEST")
INCLUDES = {
    NT: (PS2, "src/core/engine/nt", "src/nt", "src/include", "src/core/touch/test/host/parity-stubs", PS2 + "/test"),
    DOS: (PS2, "src/include", PS2 + "/test"),
}
BUILDS = {
    "nt": ("-m32", NT, 1), "nt64": ("-m64", NT, 1), "nt-off": ("-m32", NT, 0),
    "dos": ("-m32", DOS, 1), "dos-off": ("-m32", DOS, 0),
}


def read_table():
    rows = []
    table = ROOT / PS2 / "test/famalps-mutations.txt"
    for number, line in enumerate(table.read_text(encoding="ascii").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        row = json.loads(line)
        if (type(row) is not list or len(row) != 6 or not all(isinstance(v, str) for v in row)
                or not re.fullmatch(r"A-\d\d\d?", row[0]) or row[1] not in BUILDS
                or not row[3] or row[3] == row[4] or not row[5].startswith("FAIL ")):
            raise ValueError(f"{table.name}:{number}: invalid row")
        rows.append(row)
    if len({row[0] for row in rows}) != len(rows):
        raise ValueError("duplicate mutation ids")
    return rows


def build(work, kind, name):
    arch, host, on = BUILDS[kind]
    exe = work / name
    # The core calls UsbFormat undeclared in the harness build, as its other host fixtures do.
    subprocess.run(["gcc", "-std=gnu99", arch, "-Wall", "-Wextra", "-Wno-unused-parameter", "-Werror",
                    "-Wno-error=implicit-function-declaration", "-Wno-implicit-function-declaration",
                    "-Wno-format", "-Wno-builtin-declaration-mismatch", *host,
                    *(f"-DPS2_FAM_ALPS_{f}={on}" for f in FAMILIES),
                    *(arg for path in INCLUDES[host] for arg in ("-I", str(work / path))),
                    *(str(work / PS2 / (s + ".c")) for s in SOURCES), "-o", str(exe)],
                   check=True, capture_output=True)
    return subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("output", type=Path, help="new writable build directory")
    parser.add_argument("--id", help="run only this mutation")
    parser.add_argument("--no-mutations", action="store_true")
    args = parser.parse_args()
    rows = read_table()
    if args.id:
        rows = [row for row in rows if row[0] == args.id]
        if not rows:
            raise SystemExit(f"unknown mutation {args.id}")
    work = args.output.resolve()
    work.mkdir(parents=True, exist_ok=False)
    for tree in TREES:
        for path in (ROOT / tree).rglob("*.[ch]"):
            target = work / path.relative_to(ROOT)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(path.read_bytes().replace(b"\r\n", b"\n"))
    failed = False
    for kind in BUILDS:
        try:
            result = build(work, kind, "tfamalps-" + kind)
        except subprocess.CalledProcessError as error:
            sys.stdout.write(error.stderr.decode("utf-8", "replace")[-3000:])
            return 1
        print(kind + ": " + result.stdout.replace("\n", "\n" + kind + ": ").rsplit("\n", 1)[0])
        failed |= result.returncode != 0
    if failed:
        print("FAIL unmutated fixtures")
        return 1
    if args.no_mutations:
        return 0
    failures = []
    for ident, kind, name, before, after, expected in rows:
        path = work / PS2 / name
        saved = path.read_bytes()
        text = saved.decode("ascii")
        if text.count(before) != 1:
            failures.append(f"{ident}: anchor not unique in {name}")
            continue
        try:
            path.write_bytes(text.replace(before, after).encode("ascii"))
            try:
                result = build(work, kind, "mutant")
            except subprocess.CalledProcessError as error:
                failures.append(f"{ident}: mutant does not build: {error.stderr[-400:]!r}")
                continue
            lines = result.stdout.splitlines()
            if result.returncode and expected in lines:
                print(f"PASS mutation {ident} {expected}")
            elif not result.returncode:
                failures.append(f"{ident}: mutation survived")
            else:
                failures.append(f"{ident}: expected {expected!r}, got {lines[:6]}")
        finally:
            path.write_bytes(saved)
    for failure in failures:
        print(f"FAIL mutation {failure}")
    print(f"{len(rows) - len(failures)} of {len(rows)} ALPS mutations hit their expected check")
    shutil.rmtree(work, ignore_errors=True)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
