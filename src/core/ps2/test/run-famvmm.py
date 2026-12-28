#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the VMware absolute mouse fixtures, then their planted faults.

Run from the checkout in WSL or Linux with GCC (32-bit libraries installed):
    PLATFORMDIR=<platform checkout> python3 src/core/ps2/test/run-famvmm.py <new build directory> [--id V-01] [--no-faults]
The copying, building and fault steps are run-famfocal.py's.
"""

import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("famfocal", HERE / "run-famfocal.py")
base = importlib.util.module_from_spec(spec)
spec.loader.exec_module(base)

FIXTURE = [f"{base.PS2}/test/tfamvmm.c"]
base.TABLE = HERE / "famvmm-mutations.txt"
base.SUITES = {
    "core-nt": ["-m32", *base.NT, *FIXTURE],
    "core-nt64": ["-m64", "-DRDC_WDM_PINCH", *base.NT, *FIXTURE],
    "core-dos": ["-m32", *base.DOS, "-DPS2_FAM_VMMOUSE=1", *FIXTURE],
    "core-off": ["-m32", *base.DOS, *FIXTURE],
    # the NT host calls alone: no file of the PS/2 core
    "tools": ["-m32", "-fshort-wchar", "-D_M_AMD64", "-Isrc/nt/ps2/test/vmwstub", "-Isrc/include",
              "src/nt/ps2/test/vmwstub/tvmwtools.c", "src/nt/vmwhost.c"],
}
base.FILES = (*base.FILES, "src/nt/vmwhost.c")
base.GLOBS = (*base.GLOBS, "src/nt/ps2/test/vmwstub/*")


def build(work, suite, platform, plain=base.build):
    if suite != "tools":
        return plain(work, suite, platform)
    exe = work / suite
    subprocess.run([os.environ.get("CC", "gcc"), "-std=gnu99", "-w", *base.SUITES[suite], "-o", str(exe)], cwd=work,
                   check=True, capture_output=True)
    return subprocess.run([str(exe)], cwd=work, capture_output=True, text=True, timeout=120)


base.build = build


def read_table():
    rows = []
    for line in base.TABLE.read_text(encoding="ascii").splitlines():
        if line and not line.startswith("#"):
            row = json.loads(line)
            if len(row) != 6 or row[2] not in base.SUITES or row[3] == row[4] or not row[5].startswith("FAIL "):
                raise ValueError(f"invalid row: {line}")
            rows.append(row)
    return rows


base.read_table = read_table
base.__doc__ = __doc__
sys.exit(base.main())
