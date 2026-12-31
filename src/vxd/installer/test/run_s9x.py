# SPDX-License-Identifier: GPL-2.0-or-later
"""Run every test of a built t_s9x image, RDCH_JOBS (default 4) at a time.

    python run_s9x.py T_S9X.EXE REPOSITORY PLATFORM

The image names its own tests (--list), so none can be left out here. Each
runs in a process of its own and must end with exit 0, no failed check and at
least one passed; the sum is what the image prints when it runs them all in
one process.
"""
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import os
import re
import subprocess
import sys
import time

LIMIT = 3600


def main():
    image = [os.path.abspath(sys.argv[1]), sys.argv[2], sys.argv[3]]
    quiet = {"creationflags": subprocess.CREATE_NO_WINDOW, "stdin": subprocess.DEVNULL}
    listed = subprocess.run(image + ["--list"], capture_output=True, text=True, check=True, **quiet)
    names = listed.stdout.split()
    if not names or any(count > 1 for count in Counter(names).values()):
        raise SystemExit("run_s9x: the image lists no test, or one twice")

    def one(name):
        started = time.time()
        try:
            reading = subprocess.run(image + [name], capture_output=True, text=True, errors="replace",
                                     timeout=LIMIT, **quiet)
        except subprocess.TimeoutExpired:
            return name, 0, "over the time limit\n", LIMIT
        counts = re.findall(r"^t_s9x \(.*\): (\d+) passed, (\d+) failed$", reading.stdout, re.M)
        good = reading.returncode == 0 and len(counts) == 1 and int(counts[0][0]) > 0 and counts[0][1] == "0"
        text = "" if good else "exit %d\n%s%s" % (reading.returncode, reading.stdout, reading.stderr)
        return name, int(counts[0][0]) if good else 0, text, time.time() - started

    # The sweeps of power cuts take minutes each: they start first, so that none is alone at the end.
    order = sorted(names, key=lambda name: not re.search("interrupted|cut|only_pointer", name))
    with ThreadPoolExecutor(max_workers=max(1, int(os.environ.get("RDCH_JOBS") or 4))) as workers:
        results = list(workers.map(one, order))
    for name, _, text, _ in results:
        if text:
            print("FAIL %s: %s" % (name, text))
    failed = sum(bool(text) for _, _, text, _ in results)
    print("longest: " + ", ".join("%s %.0f s" % (r[0], r[3]) for r in sorted(results, key=lambda r: -r[3])[:5]))
    print("%s: %d tests, %d checks passed, %d tests failed" % (
        os.path.basename(image[0]), len(results), sum(r[1] for r in results), failed))
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
