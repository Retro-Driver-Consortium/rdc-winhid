# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage the Windows 98 DDK files RDCHDI.EXE is built against.

    python -B stageddk.py <98 DDK folder> <obj folder>

Copies the four members the helper is compiled and linked against into
<obj>\\inc and <obj>, each held to its SHA-256 (the values rdc-usb-windows
records for the Windows 98 DDK it builds RDCUDI.EXE with): setupx.h and
setupx.lib, and the 98 windows.h and prsht.h, since Open Watcom's windows.h
is the Windows 3.1 one, which lacks HKEY and NMHDR. A member that is missing
or hashes otherwise stops the build; nothing is staged from a kit that
fails.
"""

import hashlib
import os
import shutil
import sys

MEMBERS = [
    (r"inc\win98\inc16\SETUPX.H", r"inc\setupx.h",
     "aef84421a79596dcf6c7aaa90af03466e73a1a36bf83ae953138a9252421e815"),
    (r"inc\win98\inc16\PRSHT.H", r"inc\prsht.h",
     "e829f4c657e9ad3ec259b8ea8786a22064b1f1a9976ec6b090cc01d7ee4418a5"),
    (r"inc\win98\inc16\WINDOWS.H", r"inc\windows.h",
     "2578d377949f1b46909ee300572acb4c0f9e5010032a4bb215a93688844d9b9a"),
    (r"lib\win98\SETUPX.LIB", r"setupx.lib",
     "726554e15a456db37c9960aa12975e35080227403681e5bc132c94c052a98e4c"),
]


def native(path):
    return path.replace("\\", os.sep)


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: stageddk.py <98 DDK folder> <obj folder>")
    ddk, obj = sys.argv[1], sys.argv[2]
    found = []
    for member, to, want in MEMBERS:
        src = os.path.join(ddk, native(member))
        if not os.path.isfile(src):
            sys.exit("stageddk: %s is not in %s (set WIN98DDK)" % (member, ddk))
        with open(src, "rb") as f:
            got = hashlib.sha256(f.read()).hexdigest()
        if got != want:
            sys.exit("stageddk: %s hashes to %s, not %s" % (src, got, want))
        found.append((src, os.path.join(obj, native(to))))
    os.makedirs(os.path.join(obj, "inc"), exist_ok=True)
    for src, dst in found:
        shutil.copyfile(src, dst)
    print("stageddk: %d members staged" % len(found))


if __name__ == "__main__":
    main()
