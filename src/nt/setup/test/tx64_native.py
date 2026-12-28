# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the built 32-bit console entry with the built native worker.

    python -I tx64_native.py <output directory of build.py>

Needs 64-bit Windows. It starts only /LIST, which changes nothing, without
elevation, so that the worker answers with a refusal: administrator access
is missing, or the x64 INF port is still held. What it reads is the session
itself between the two real images: the pipes, the frames, the shared
standard output and the exit status, and the refusal of a changed worker."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

ENTRY = "RDCHCMD.EXE"
WORKER = "RDCH64.EXE"


def run(command):
    # The manifests ask for elevation. This keeps the caller's token.
    env = dict(os.environ, __COMPAT_LAYER="RunAsInvoker")
    result = subprocess.run([str(part) for part in command], env=env, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=60,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    return result.returncode, result.stdout


def expect(name, reading, reasons):
    code, text = reading
    results = re.findall(r"^Result (\d+), reason (\d+)", text, re.M)
    if code != 1 or len(results) != 1 or results[0][0] != "1" or int(results[0][1]) not in reasons:
        raise SystemExit("%s: exit %d, expected one result 1 with reason %s\n%s"
                         % (name, code, reasons, text))
    print("%s ok (reason %s)" % (name, results[0][1]))


def main():
    images = Path(sys.argv[1]) / "nt-x64"
    with TemporaryDirectory(prefix="tx64-") as temporary:
        media = Path(temporary) / "media one"
        folder = media / "nt-x64"
        folder.mkdir(parents=True)
        for name in (ENTRY, WORKER):
            shutil.copyfile(images / name, folder / name)
        worker = folder / WORKER
        inventory = media / "SHA256.TXT"
        rows = "".join("%s  nt-x64/%s\r\n" % (hashlib.sha256((folder / name).read_bytes()).hexdigest(), name)
                       for name in (ENTRY, WORKER))
        inventory.write_bytes(rows.encode("ascii"))
        # 3 is REASON_ACCESS and 17 is REASON_UNQUALIFIED, from the worker.
        expect("the worker answers", run([folder / ENTRY, "/LIST"]), (3, 17))
        # 1 is REASON_REQUEST, refused before any worker starts.
        expect("a bad switch stays in the entry", run([folder / ENTRY, "/LIST", "/X"]), (1,))
        code, text = run([worker, "4", "8"])
        if code != 1 or text:
            raise SystemExit("the worker without a session: exit %d\n%s" % (code, text))
        print("the worker without a session ok")
        # 4 is REASON_SOURCE, from the entry.
        worker.write_bytes(worker.read_bytes() + b"\0")
        expect("a changed worker is refused", run([folder / ENTRY, "/LIST"]), (4,))
        inventory.unlink()
        expect("a missing inventory is refused", run([folder / ENTRY, "/LIST"]), (4,))


if __name__ == "__main__":
    main()
