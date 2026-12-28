#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the FocalTech, Lifebook and probe gate fixtures, with the
adapters' single send, then their planted faults.

Run from the checkout in WSL or Linux with GCC (32-bit libraries installed):
    PLATFORMDIR=<platform checkout> python3 src/core/ps2/test/run-famfocal.py <new build directory> [--id G-07] [--no-faults]
Every suite of the unmutated sources must pass; every row of
famfocal-mutations.txt must then build and print its expected FAIL line.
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
FILES = ("src/nt/padids.c", "src/nt/wdm/wdmps2.c", "src/nt/ps2/ntps2.c",
         "qemu-models/hw/input/fampad_core.c", "qemu-models/hw/input/fampad_core.h")
GLOBS = ("src/nt/*.h", "src/nt/ps2/test/*", "src/nt/ps2/test/filter/*", "src/nt/ps2/test/filter/wdm/*",
         "src/dos/core/*.h", "src/vxd/*.h", "src/core/store/*.h", "src/core/smbus/nt/*.h")
SKIP = shutil.ignore_patterns("golden", "qemu", "__pycache__", "*.pyc")
TABLE = ROOT / PS2 / "test/famfocal-mutations.txt"
CORE = [f"{PS2}/{name}.c" for name in (
    "ps2", "synaptics", "elan", "alps", "alps_v3", "alps_v7", "mouse", "tpoint", "alps_v1", "alps_v4",
    "alps_v6", "alps_v8", "synold", "elan_v1", "focaltech", "cypress", "sentelic", "lifebook", "byd", "vmmouse", "tpguest")]
NT = ["-DUSB_HARNESS", f"-I{PS2}", "-Isrc/core/engine/nt", "-Isrc/nt", "-Isrc/include",
      "-Isrc/core/touch/test/host/parity-stubs", f"-I{PS2}/test"]
DOS = ["-DPS2_DOS9X", "-DPS2_DOS9X_TEST", f"-I{PS2}", "-Isrc/include", f"-I{PS2}/test"]
ON = ["-DPS2_FAM_FOCALTECH=1", "-DPS2_FAM_LIFEBOOK=1"]
FILTER = ["-pthread", "-fshort-wchar", "-DWH_PS2_HOST_IDENTITY", "-DWH_PS2_HOST_SEND_ONCE",
          "-DWH_PS2_HOST_VMW_BACKDOOR", "-DWH_PS2_HOST_VMW_CPUID", "-Isrc/nt/ps2/test/filter", "-Isrc/nt/ps2/test", "-Isrc/nt/wdm", *NT]
LEGACY = ["-D__stdcall=", "-Isrc/nt/ps2/test", "-Isrc/nt/ps2", "-DUSB_HARNESS", f"-I{PS2}", "-Isrc/core/engine/nt",
          "-Isrc/nt", "-Isrc/include", "-Isrc/core/smbus/nt", f"-I{PS2}/test", "-I@PLATFORM@/src/host/nt"]
VXD = ["-D__cdecl=", "-DPKG_HID", f"-I{PS2}/dos9x/test", f"-I{PS2}/dos9x", "-Isrc/dos/core",
       f"-I{PS2}/test/trace", "-Isrc/vxd", *DOS, "-I@PLATFORM@/include"]
FIXTURE = [f"{PS2}/test/tfamfocal.c", f"{PS2}/test/famdev.c"]
FILTER_SOURCES = ["src/nt/ps2/test/tfltgate.c", "src/nt/padids.c", f"{PS2}/ps2opt.c"]
SUITES = {
    "core-nt": ["-m32", *NT, *FIXTURE],
    "core-nt64": ["-m64", "-DRDC_WDM_PINCH", *NT, *FIXTURE],
    "core-dos": ["-m32", *DOS, *ON, *FIXTURE],
    "core-off": ["-m32", *DOS, *FIXTURE],
    "filter": ["-m32", *FILTER, *FILTER_SOURCES],
    "filter-off": ["-m32", "-DPS2_FAM_FOCALTECH=0", *FILTER, *FILTER_SOURCES],
    "nt": ["-m32", *LEGACY, "src/nt/ps2/test/tps2gate.c"],
    "nt-off": ["-m32", "-DPS2_FAM_FOCALTECH=0", *LEGACY, "src/nt/ps2/test/tps2gate.c"],
    "vxd": ["-m32", *VXD, *ON, "-DPS2_FAM_VMMOUSE=1", f"{PS2}/dos9x/test/tgate9x.c"],
    "vxd-off": ["-m32", *VXD, f"{PS2}/dos9x/test/tgate9x.c"],
    "vxd-smbus-fallback": ["-m32", *VXD, f"{PS2}/dos9x/test/tfall9x.c"],
}


def read_table():
    rows = []
    for number, line in enumerate(TABLE.read_text(encoding="ascii").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        row = json.loads(line)
        if (type(row) is not list or len(row) != 6 or not all(isinstance(v, str) for v in row)
                or not re.fullmatch(r"[GFLAS]-\d\d", row[0]) or row[2] not in SUITES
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
                    "-Wno-incompatible-pointer-types", *flags, *CORE, "-o", str(exe)], cwd=work,
                   check=True, capture_output=True)
    return subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=120)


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
    parser.add_argument("-j", type=int, default=4, help="parallel builds")
    args = parser.parse_args()
    platform = os.environ.get("PLATFORMDIR")
    if not platform or not (Path(platform) / "src/host/nt/usbos.h").is_file():
        raise SystemExit("PLATFORMDIR does not name a platform checkout")
    platform = str(Path(platform).resolve())
    rows = [] if args.no_faults else read_table()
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

    def task(function, *values):
        work = trees.get()
        try:
            return function(work, *values, platform)
        finally:
            trees.put(work)

    failed = False
    with ThreadPoolExecutor(max_workers=trees.qsize()) as workers:
        for suite, result in [(suite, workers.submit(task, build, suite)) for suite in SUITES]:
            try:
                result = result.result()
            except subprocess.CalledProcessError as error:
                failed = True
                print(f"FAIL suite {suite} does not build:\n{error.stderr.decode(errors='replace')[-1500:]}")
                continue
            lines = result.stdout.splitlines()
            passed = sum(line.startswith("ok  ") for line in lines)
            print(f"{'PASS' if not result.returncode else 'FAIL'} suite {suite}: {passed} checks")
            if result.returncode:
                failed = True
                print("\n".join(line for line in lines if not line.startswith("ok  ")))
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
