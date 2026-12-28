#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
import argparse
from concurrent.futures import ProcessPoolExecutor
import json
from multiprocessing import get_context
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
import trace

DECISIONS = {f"D-PS-{n:02d}" for n in range(1, 58)}
INPUT_DIRS = ("src/core/ps2", "src/core/engine", "src/core/store", "src/core/touch/test/host/parity-stubs",
              "src/dos/core", "src/include", "src/nt", "src/vxd")


def read_matrix():
    rows = []
    table = trace.TRACE / "mutations.txt"
    for number, line in enumerate(table.read_text(encoding="ascii").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        row = json.loads(line)
        if (type(row) is not list or len(row) != 6 or not all(isinstance(v, str) for v in row)
                or row[0] not in DECISIONS or not re.fullmatch(r"(?:dos9x/)?[a-z0-9_]+\.c", row[2])
                or not row[3] or row[3] == row[4] or not row[5]):
            raise ValueError(f"{table.name}:{number}: invalid mutation")
        rows.append(row)
    if {row[0] for row in rows} != DECISIONS or len({tuple(row[:5]) for row in rows}) != len(rows):
        raise ValueError("Mutation matrix has missing decisions or duplicate substitutions")
    return rows


def ignore_sources(folder, names):
    ignored = {"golden", "out", "__pycache__"}
    return [name for name in names if name in ignored or
            (Path(folder, name).is_file() and Path(name).suffix not in {".c", ".h", ".inc"})]


def run_partition(work, rows):
    source = work / "source"
    build = work / "build"
    for directory in INPUT_DIRS:
        shutil.copytree(trace.ROOT / directory, source / directory, ignore=ignore_sources)
    trace.ROOT = source
    jobs = {group + "/" + fixture.stem: (group, fixture, sources, flags, includes)
            for group, fixture, sources, flags, includes in trace.decision_jobs(build)}
    failures = []
    for decision, suite, file, before, after, assertion in rows:
        path = source / trace.PS2 / file
        saved = path.read_bytes()
        current = saved.decode("ascii").replace("\r\n", "\n")
        label = f"{decision} {assertion}"
        if suite not in jobs or current.count(before) != 1:
            failures.append(f"{label}: unknown suite or non-unique source anchor")
            continue
        try:
            path.write_bytes(current.replace(before, after).encode("ascii"))
            trace.stage(build)
            trace.compile_fixture(build, *jobs[suite], provenance=False, report_failures=False)
        except subprocess.CalledProcessError as error:
            expected = f"FAIL {label}".encode("ascii")
            output = (error.stdout or b"") + (error.stderr or b"")
            qualified = re.compile(rb"FAIL .+:\d+: " + re.escape(label.encode("ascii")))
            if not any(line == expected or qualified.fullmatch(line) for line in output.splitlines()):
                observed = (output or b"compiler failed").decode("ascii", "replace").splitlines()
                failures.append(f"{label}: expected this assertion, got {observed[-8:]}")
                continue
            print(f"PASS mutation {label}", flush=True)
        else:
            failures.append(f"{label}: mutation survived")
        finally:
            path.write_bytes(saved)
    return failures


def check_balanced_origin_mutation(output):
    ledger = trace.TRACE / "ledger.txt"
    lines = ledger.read_text(encoding="ascii").splitlines()
    deltas = {"D-PS-06": 1, "D-PS-07": -1}
    for index, line in enumerate(lines):
        if not line.startswith("["):
            continue
        row = json.loads(line)
        if row[:2] == ["dos9x-pkg-hid", "alps-detection"] and row[3] == "origin":
            row[4] += deltas.pop(row[2][0][0])
            lines[index] = json.dumps(row)
    if deltas:
        raise ValueError("missing origin mutation anchors")
    output.mkdir(parents=True, exist_ok=True)
    mutant = output / "balanced-origin-ledger.txt"
    mutant.write_text("\n".join(lines) + "\n", encoding="ascii")
    try:
        trace.read_ledger(mutant)
    except ValueError as error:
        if "D-PS-06: origin disagrees with staged captures" not in str(error):
            raise
        print("PASS equal and opposite clock origins rejected")
    else:
        raise ValueError("equal and opposite clock origin mutation survived")


def main():
    parser = argparse.ArgumentParser(description="Run the PS/2 decision mutation table.")
    parser.add_argument("output", type=Path, help="new writable build directory")
    parser.add_argument("--decision", choices=sorted(DECISIONS))
    args = parser.parse_args()
    rows = read_matrix()
    if not args.decision:
        check_balanced_origin_mutation(args.output)
    if args.decision:
        rows = [row for row in rows if row[0] == args.decision]
    count = min(4, len(rows))
    with ProcessPoolExecutor(max_workers=count, mp_context=get_context("fork")) as pool:
        work = args.output.resolve()
        results = [pool.submit(run_partition, work / str(index), rows[index::count])
                   for index in range(count)]
        failures = [failure for result in results for failure in result.result()]
    for failure in failures:
        print(f"FAIL mutation {failure}", file=sys.stderr)
    print(f"{len(rows) - len(failures)} of {len(rows)} PS/2 mutations hit their expected assertion")
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
