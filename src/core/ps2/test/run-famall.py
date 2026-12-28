#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the combined fixtures of all PS/2 pad families, then their
planted faults: the whole NT and DOS/9x probe orders with every family on, the
evidence of the DOS and 9x layer and its single send, and the Elantech middle
button. The same programs then print a trace of every pad with its own family
or generation, which must equal the file of its build in famtrace/.

Run from the checkout in WSL or Linux with GCC (32-bit libraries installed):
    PLATFORMDIR=<platform checkout> python3 src/core/ps2/test/run-famall.py <new build directory> [--id N-01] [--no-faults] [--capture]
Every suite of the unmutated sources must pass; every row of
famall-mutations.txt must then build and print its expected FAIL line, or, for
a T row, change the trace of the pad it names. --capture writes the traces of
this checkout to famtrace/ instead of comparing them: read the difference
before it is kept.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import queue
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[4]
PS2 = "src/core/ps2"
TREES = (PS2, "src/core/engine/nt", "src/core/touch/test/host/parity-stubs", "src/include")
FILES = ("qemu-models/hw/input/fampad_core.c", "qemu-models/hw/input/fampad_core.h")
GLOBS = ("src/nt/*.h", "src/dos/*.h", "src/dos/core/*.h", "src/vxd/*.h", "src/core/store/*.h")
SKIP = shutil.ignore_patterns("golden", "qemu", "__pycache__", "*.pyc")
TABLE = ROOT / PS2 / "test/famall-mutations.txt"
GOLDEN = ROOT / PS2 / "test/famtrace"
CORE = [f"{PS2}/{name}.c" for name in (
    "ps2", "synaptics", "elan", "alps", "alps_v3", "alps_v7", "mouse", "tpoint", "alps_v1", "alps_v4", "alps_v6",
    "alps_v8", "synold", "elan_v1", "focaltech", "cypress", "sentelic", "lifebook", "byd", "vmmouse", "ps2opt",
    "test/famdev")]
HOST = ["-DWH_PS2_HOST_IDENTITY", "-DWH_PS2_HOST_SEND_ONCE", f"-I{PS2}", "-Isrc/include", f"-I{PS2}/test"]
# The NT builds have every family on by themselves.
NT = ["-DUSB_HARNESS", *HOST, "-Isrc/core/engine/nt", "-Isrc/nt", "-Isrc/core/touch/test/host/parity-stubs",
      *CORE, f"{PS2}/test/tfamall.c"]
DOS = ["-m32", "-D__cdecl=", "-DPS2_DOS9X", "-DPS2_DOS9X_TEST",
       *(f"-DPS2_FAM_{name}=1" for name in (
           "ALPS_V1", "ALPS_V3_V5", "ALPS_V4", "ALPS_V6", "ALPS_V7", "ALPS_V8", "SYN_OLD", "ELAN_V1", "FOCALTECH",
           "CYPRESS", "SENTELIC", "LIFEBOOK", "BYD")),
       f"-I{PS2}/dos9x/test", f"-I{PS2}/dos9x", "-Isrc/dos/core", f"-I{PS2}/test/trace", "-Isrc/vxd", *HOST,
       "-I@PLATFORM@/include", *CORE, f"{PS2}/dos9x/test/tfam9x.c"]
SUITES = {
    "nt": ["-m32", *NT],
    "wdm": ["-m32", "-DRDC_WDM_PINCH", *NT],
    "nt64": ["-m64", "-DRDC_WDM_PINCH", *NT],
    "9x": ["-DPKG_HID", *DOS],
    "dos": ["-DRDCH_DOS_RESIDENT", *DOS],
}


def read_table():
    rows = []
    for number, line in enumerate(TABLE.read_text(encoding="ascii").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        row = json.loads(line)
        if (type(row) is not list or len(row) != 6 or not all(isinstance(v, str) for v in row)
                or not re.fullmatch(r"[NDEBT]-\d\d", row[0]) or row[2] not in SUITES
                or not row[3] or row[3] == row[4] or not row[5].startswith("FAIL ")):
            raise ValueError(f"{TABLE.name}:{number}: invalid row")
        rows.append(row)
    if len({row[0] for row in rows}) != len(rows):
        raise ValueError("duplicate mutation ids")
    return rows


def copy_sources(work):
    work.mkdir(parents=True)
    for tree in TREES:
        shutil.copytree(ROOT / tree, work / tree, ignore=SKIP)
    names = [ROOT / name for name in FILES]
    for pattern in GLOBS:
        names += [path for path in ROOT.glob(pattern) if path.is_file()]
    for path in names:
        target = work / path.relative_to(ROOT)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
    for path in work.rglob("*.[ch]"):
        path.write_bytes(path.read_bytes().replace(b"\r\n", b"\n"))


def build(work, suite, platform):
    exe = work / suite
    flags = [flag.replace("@PLATFORM@", platform) for flag in SUITES[suite]]
    subprocess.run([os.environ.get("CC", "gcc"), "-std=gnu99", "-w", "-Wno-implicit-function-declaration",
                    "-Wno-incompatible-pointer-types", *flags, "-o", str(exe)], cwd=work,
                   check=True, capture_output=True)
    return subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=120)


TRACED = tuple(SUITES)


def sections(text):
    """The trace as {pad: lines}."""
    parts = {}
    for line in text.splitlines():
        if line.startswith("@@ "):
            parts[line[3:]] = lines = []
        elif parts:
            lines.append(line)
        else:
            raise ValueError("a trace starts with its pad")
    return parts


def trace(work, suite):
    run = subprocess.run([str(work / suite), "trace"], cwd=work, capture_output=True, text=True, timeout=120)
    return run.stdout if not run.returncode else f"@@ trace\nexit {run.returncode}\n"


def compare(work, suite):
    """One FAIL line for each pad whose trace is not the golden one."""
    path = GOLDEN / f"{suite}.txt"
    if not path.is_file():
        return [f"FAIL trace {suite}: no {path.name} in famtrace"]
    want, got = sections(path.read_text(encoding="ascii")), sections(trace(work, suite))
    lines = []
    for name in list(want) + [name for name in got if name not in want]:
        if want.get(name) == got.get(name):
            continue
        a, b = want.get(name, []), got.get(name, [])
        at = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
        lines.append(f"FAIL trace {suite}: {name}")
        lines.append(f"  line {at + 1}: expected {(a[at:at + 1] or ['the end'])[0]!r}, got {(b[at:at + 1] or ['the end'])[0]!r}")
    return lines


def fault(work, row, platform):
    ident, name, suite, before, after, expected = row
    path = work / name
    saved = path.read_bytes()
    text = saved.decode("ascii")
    if text.count(before) != 1:
        return f"{ident}: anchor not unique in {name} ({text.count(before)})"
    try:
        path.write_bytes(text.replace(before, after).encode("ascii"))
        try:
            result = build(work, suite, platform)
        except subprocess.CalledProcessError as error:
            return f"{ident}: mutant does not build: {error.stderr[-400:]!r}"
        except subprocess.TimeoutExpired:
            return f"{ident}: mutant does not end"
        lines = result.stdout.splitlines()
        if ident.startswith("T-"):
            # what only the trace shows: every check of the fixture still passes
            if result.returncode:
                return f"{ident}: a check fails as well: {[line for line in lines if line.startswith('FAIL')][:4]}"
            lines = compare(work, suite)
            if expected in lines:
                print(f"PASS mutation {ident} {expected}", flush=True)
                return None
            return f"{ident}: expected {expected!r}, got {lines[:4]}"
        if result.returncode and expected in lines:
            print(f"PASS mutation {ident} {expected}", flush=True)
            return None
        if not result.returncode:
            return f"{ident}: mutation survived"
        return f"{ident}: expected {expected!r}, got {[line for line in lines if line.startswith('FAIL')][:4]}"
    finally:
        path.write_bytes(saved)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("output", type=Path, help="new writable build directory")
    parser.add_argument("--id", help="run only this mutation")
    parser.add_argument("--no-faults", action="store_true", help="only the unmutated suites")
    parser.add_argument("--capture", action="store_true", help="write famtrace/ and stop")
    parser.add_argument("-j", type=int, default=4, help="parallel builds")
    args = parser.parse_args()
    platform = os.environ.get("PLATFORMDIR")
    if not platform or not (Path(platform) / "src/common/winusb9x/core.h").is_file():
        raise SystemExit("PLATFORMDIR does not name a platform checkout")
    platform = str(Path(platform).resolve())
    rows = [] if args.no_faults or args.capture else read_table()
    if args.id:
        rows = [row for row in rows if row[0] == args.id]
        if not rows:
            raise SystemExit(f"unknown mutation {args.id}")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    trees = queue.Queue()
    for n in range(max(1, min(args.j, 8))):
        copy_sources(output / str(n))
        trees.put(output / str(n))

    def suite_run(work, suite, platform):
        result = build(work, suite, platform)
        if result.returncode or suite not in TRACED:
            return result, []
        if args.capture:
            GOLDEN.mkdir(exist_ok=True)
            (GOLDEN / f"{suite}.txt").write_bytes(trace(work, suite).encode("ascii").replace(b"\n", b"\r\n"))
        return result, compare(work, suite)

    def task(function, *values):
        work = trees.get()
        try:
            return function(work, *values, platform)
        finally:
            trees.put(work)

    failed = False
    with ThreadPoolExecutor(max_workers=trees.qsize()) as workers:
        for suite, result in [(suite, workers.submit(task, suite_run, suite)) for suite in SUITES]:
            try:
                result, differences = result.result()
            except subprocess.CalledProcessError as error:
                failed = True
                print(f"FAIL suite {suite} does not build:\n{error.stderr.decode(errors='replace')[-1500:]}")
                continue
            print(f"{'PASS' if not result.returncode else 'FAIL'} suite {suite}: {result.stdout.splitlines()[-1]}")
            if result.returncode:
                failed = True
                print(result.stdout)
            if differences:
                failed = True
                print("\n".join(differences))
            elif suite in TRACED:
                print(f"PASS trace {suite}")
        if failed:
            return 1
        failures = [text for text in workers.map(lambda row: task(fault, row), rows) if text]
    for text in failures:
        print(f"FAIL mutation {text}")
    if rows:
        print(f"{len(rows) - len(failures)} of {len(rows)} planted faults hit their expected check")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
