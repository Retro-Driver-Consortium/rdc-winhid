# SPDX-License-Identifier: GPL-2.0-or-later
"""Write the build ID header shared by the client and the drivers.

With no argument the header goes to the client's resource folder. A path
argument writes it there instead. The header defines RDCH_BUILD (text for a
version resource), RDCH_BUILD_TEXT (the same, NUL-terminated for a VERSIONINFO
string) and RDCH_BUILD_ID (the number a driver puts in its snapshot)."""
import os
import re
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent
def resolve_build():
    override = os.environ.get("RDCH_BUILD_ID", "")
    if re.fullmatch(r"[0-9a-fA-F]{8}", override):
        return override.lower().encode("ascii")
    try:
        # An archive unpacked inside another checkout must not take that
        # checkout's HEAD: use git only when this tree is its top level.
        top = subprocess.check_output(
            ["git", "rev-parse", "--show-toplevel"], cwd=root, stderr=subprocess.DEVNULL
        ).strip().decode("utf-8", "replace")
        head = b""
        if top and Path(top).resolve() == root:
            head = subprocess.check_output(
                ["git", "rev-parse", "HEAD"], cwd=root, stderr=subprocess.DEVNULL
            ).strip()
    except (OSError, subprocess.CalledProcessError):
        head = b""
    if re.fullmatch(b"[0-9a-fA-F]{8,}", head):
        return head[:8].lower()
    try:
        archive = (root / "scripts" / "build-id.txt").read_bytes()
    except OSError:
        archive = b""
    if re.fullmatch(rb"[0-9a-fA-F]{8}(?:\r?\n)?", archive):
        return archive[:8].lower()
    return b"00000000"


if len(sys.argv) > 2:
    sys.exit("usage: gen-build-id.py [header]")
build = resolve_build()
try:
    header = Path(sys.argv[1]) if len(sys.argv) == 2 else root / "out" / "win32" / "obj" / "buildid.h"
    header.parent.mkdir(parents=True, exist_ok=True)
    header.write_bytes(b'#define RDCH_BUILD "' + build + b'"\r\n'
                       b'#define RDCH_BUILD_TEXT "' + build + b'\\0"\r\n'
                       b'#define RDCH_BUILD_ID 0x' + build + b'UL\r\n')
except (OSError, ValueError) as error:
    sys.exit(f"gen-build-id.py: {error}")
