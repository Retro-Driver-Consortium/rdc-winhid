#!/usr/bin/env python3
"""stage.py - build the staging tree that mirrors WINUSB 1.4's layout.

Reads layout.txt (this folder): one line per file with the winhid or platform
path, WINUSB 1.4's path under src/, and the SHA-256 of the file here. The
hash is of the file's bytes with CRLF normalised to LF, so it is the same
whatever line endings a checkout gives the working tree. Every file is
hashed before it is copied; a file changed here without layout.txt being
updated stops the run, naming the file and its hash.

The tree is written under out/host/9x/stage/src/ (never outside out/). The
three test folders each carry an identical tp.h; they stage as the one
src/tests/host/tp/tp.h. The module sources include usb.h unguarded, and the
host's usb.h is written new later (record 0001, section 3.3), so a
placeholder src/core/usb.h with an empty body is written here; tp.h defines
USB_H, so that body is never read."""

import hashlib
import pathlib
import shutil
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "src" / "nt"))
from platform_paths import ROOT, checked_platform

STAGE = ROOT / "out" / "host" / "9x" / "stage"
SRC = STAGE / "src"
LAYOUT = HERE / "layout.txt"
# Files written here after the move have no platform origin; they are read
# from this checkout, as src/nt/test/stage.py does for its local sources.
PS2_SOURCES = ("ps2pad.c", "synaptics.c", "elan.c", "alps.c", "alps_v3.c", "alps_v7.c", "tpoint.c", "mouse.c",
               "alps_v1.c", "alps_v4.c", "alps_v6.c", "alps_v8.c", "synold.c", "elan_v1.c", "focaltech.c",
               "cypress.c", "sentelic.c", "lifebook.c", "byd.c", "vmmouse.c", "ps2opt.c")
PS2_HEADERS = ("ps2.h", "ps2priv.h", "mouse.h", "tpoint.h", "dos9x/ps2host.h", "elan-stick.h")
LOCAL_SOURCES = {"src/core/ps2/" + name for name in (*PS2_SOURCES, *PS2_HEADERS)}
LOCAL_SOURCES.remove("src/core/ps2/ps2pad.c")
LOCAL_SOURCES.add("src/core/ps2/ps2.c")
LOCAL_SOURCES.add("src/core/ps2/dos9x/test/ps2model.h")

USB_H_STUB = (
    "/* usb.h - placeholder for the staged module tests. tp.h defines USB_H,\n"
    "   so the host's usb.h (written new, record 0001 section 3.3) is never\n"
    "   read here; the module sources include this name unguarded, so the\n"
    "   staged tree holds a file under it with an empty body. */\n"
    "#ifndef USB_H\n"
    "#define USB_H\n"
    "#endif\n"
)


def hash_lf(data):
    return hashlib.sha256(data.replace(b"\r\n", b"\n")).hexdigest()


def read_map():
    entries = []
    for line in LAYOUT.read_text(encoding="ascii").splitlines():
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        parts = s.split()
        if len(parts) != 3:
            raise SystemExit("layout.txt: expected three columns: %s" % line)
        repo_path, win_path, want = parts
        if len(want) != 64 or any(c not in "0123456789abcdef" for c in want):
            raise SystemExit("layout.txt: bad hash on line: %s" % line)
        entries.append((repo_path, win_path, want))
    if not entries:
        raise SystemExit("layout.txt: no files listed")
    return entries


def stage():
    paths = checked_platform()
    entries = read_map()
    written = {}
    for repo_path, win_path, want in entries:
        try:
            src = (paths.require_file(ROOT / repo_path) if repo_path in LOCAL_SOURCES
                   else paths.layout_file(repo_path))
        except ValueError as error:
            raise SystemExit(str(error))
        data = src.read_bytes()
        got = hash_lf(data)
        if got != want:
            raise SystemExit(
                "hash mismatch: %s\n"
                "  in layout.txt: %s\n"
                "  here:          %s\n"
                "update layout.txt if the change is intended" % (repo_path, want, got))
        dst = STAGE / win_path
        resolved = dst.resolve()
        if not resolved.is_relative_to(SRC) or resolved == SRC:
            raise SystemExit("layout.txt: path escapes staged src: %s" % win_path)
        norm = data.replace(b"\r\n", b"\n")
        if dst in written:
            # several folders here carry the same WINUSB file (tp.h): they must agree
            if written[dst] != norm:
                raise SystemExit("layout.txt: %s is mapped from files that differ" % win_path)
            continue
        written[dst] = norm

    # A dropped input must not survive in the next test layout.
    if SRC.resolve() != SRC:
        raise SystemExit("redirected test stage: " + str(SRC))
    if SRC.exists():
        shutil.rmtree(SRC)
    for dst, norm in written.items():
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(norm)
    (SRC / "core" / "usb.h").parent.mkdir(parents=True, exist_ok=True)
    (SRC / "core" / "usb.h").write_bytes(USB_H_STUB.encode("ascii"))
    (SRC / "core" / "hidtrace.h").write_bytes((ROOT / "src/include/hidtrace.h").read_bytes())
    for name in ("ptpcfg.h", "ptpgain.h"):
        (SRC / "core" / name).write_bytes((ROOT / "src/include" / name).read_bytes())
    return SRC


if __name__ == "__main__":
    try:
        out = stage()
    except SystemExit as e:
        print(str(e), file=sys.stderr)
        sys.exit(1)
    print("staged under %s" % out)
