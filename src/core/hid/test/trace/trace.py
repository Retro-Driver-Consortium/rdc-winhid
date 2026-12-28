# SPDX-License-Identifier: GPL-2.0-or-later
"""Capture or replay the K1 host fixtures with isolated instrumented sources."""

import argparse
import hashlib
import json
import os
import shlex
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from scenarios import corpus, dos_mouse_cases

TRACE = Path(__file__).resolve().parent
ROOT = TRACE.parents[4]
GOLDEN = TRACE / "golden"
MANIFEST = TRACE / "golden-sha256.txt"
HID = ROOT / "src/core/hid"
DOS = ROOT / "src/dos/core"
INCLUDE = ROOT / "src/include"
TOUCH = ROOT / "src/core/touch"
CALIB = ROOT / "src/core/calib"
ENGINE = ROOT / "src/core/engine/nt"
GROUPS = {
    "nt-legacy": ["-DUSB_HARNESS", "-DPLAT_HIDI_TOUCH"],
    "nt-wdm": ["-DUSB_HARNESS", "-DPLAT_HIDI_TOUCH", "-DPLAT_HIDI_WDM"],
    "dos9x-plain": [],
    "dos9x-pkg-hid": ["-DWIN9X", "-DPKG_HID"],
}


def git(path, *args):
    return subprocess.check_output(["git", "--no-optional-locks", "-C", path, *args],
                                   text=True).strip()


def platform_path():
    platform = Path(os.environ["PLATFORMDIR"]).resolve()
    pin = (ROOT / "src/platform.commit").read_text(encoding="ascii").strip()
    if (platform / ".git").exists():
        if Path(git(platform, "rev-parse", "--show-toplevel")).resolve() != platform:
            raise ValueError("PLATFORMDIR must name the pinned checkout root")
        if git(platform, "rev-parse", "HEAD") != pin:
            raise ValueError("PLATFORMDIR checkout is off the pin")
    elif platform.name != "platform-" + pin:
        raise ValueError("PLATFORMDIR export must be named platform-<pin>")
    return platform


def replace_once(source, old, new):
    if source.count(old) != 1:
        raise ValueError("temporary instrumentation or mutation anchor missing or ambiguous")
    return source.replace(old, new)


def nt_inputs(build, mutation):
    copies = {}
    walker = HID / "hidwalk.c"
    parse = walker.read_text(encoding="ascii")
    parse = replace_once(parse, '#include "hidwalk.h"',
                         '#include "hidwalk.h"\n#include <stdio.h>\n'
                         'static void TraceItem(void *ctx, const HP_ITEM *item);')
    call = "                Cb(Ctx, &it);"
    parse = replace_once(parse, call, """                if (Cb == TraceItem) {
                    printf("callback tag=%lx type=%lu bytes=%lu data=%08lx depth=%d ",
                           tag, type, size, data, depth);
                }
""" + call)
    copies[walker] = parse + '\n#define MAX_IDS HID_WALK_REPORTS\n#include "walk.inc"\n'
    if mutation:
        name, old, new, _ = mutation
        path = ROOT / name
        copies[path] = replace_once(path.read_text(encoding="ascii"), old + "\n", new + "\n")
    for original, source in copies.items():
        (build / original.name).write_text(source, encoding="ascii")
    sources = [TRACE / "nt.c", HID / "nt/hidparse.c", HID / "nt/hidin.c", walker,
               HID / "hidkeyboard.c", ENGINE / "ptp.c",
               CALIB / "calib.c", TOUCH / "host/touchhost.c", *(TOUCH / "core" / name
                   for name in ("twhid.c", "twgest.c", "twcfg.c"))]
    return [build / p.name if p in copies else p for p in sources], {
        build / p.name: p for p in copies
    }


def dependencies(command, sources):
    deps = set()
    for source in sources:
        result = subprocess.check_output([*command, "-MM", "-MT", "deps", source])
        deps.update(Path(path).resolve() for path in
                    shlex.split(os.fsdecode(result).replace("\\\n", ""))[1:])
    return deps


def header(group, deps, originals, platform):
    paths = {originals.get(path, path) for path in deps}
    paths.update((TRACE / "trace.py", TRACE / "scenarios.py", ROOT / "src/platform.commit"))
    platform_names = {path.relative_to(platform).as_posix() for path in paths
                      if path.is_relative_to(platform)}
    pinned = None
    if platform_names and (platform / ".git").exists():
        tree = git(platform, "ls-tree", "-r", "HEAD", "--", *sorted(platform_names))
        pinned = {line.split("\t", 1)[1]: line.split()[2] for line in tree.splitlines()}
    entries = []
    for path in paths:
        raw = path.read_bytes().replace(b"\r\n", b"\n")
        oid = hashlib.sha1(b"blob %d\0" % len(raw) + raw).hexdigest()
        if path.is_relative_to(platform):
            relative = path.relative_to(platform).as_posix()
            if pinned is not None and pinned.get(relative) != oid:
                raise ValueError(f"platform input differs from pin: {relative}")
            name = "platform/" + relative
        else:
            name = path.relative_to(ROOT).as_posix()
        entries.append(f"{name}={oid}")
    return ("group=" + group + " blobs " + " ".join(sorted(entries)) + "\r\n").encode("ascii")


def build_group(group, build, platform, mutation):
    flags = GROUPS[group]
    plat = platform / "src"
    nt = group.startswith("nt-")
    if nt:
        sources, originals = nt_inputs(build, mutation)
        flags = [*flags, "-DPLAT_I2C_NT_FIXTURE", "-DPLAT_NT_CALL=", "-include", "usbinput.h"]
        includes = [TRACE, ROOT / "src/nt", HID, ENGINE, INCLUDE, TOUCH, TOUCH / "host",
                    CALIB, ROOT / "src/core/store", ROOT / "src/core/status",
                    ROOT / "src/core/i2chid/nt", platform / "include", plat / "host/nt",
                    plat / "i2c/i2chidnt", plat / "common/winusbnt"]
    else:
        sources, originals = [TRACE / "dos.c", DOS / "hidmouse.c", HID / "hidwalk.c"], {}
        includes = [DOS, HID, INCLUDE, platform / "include",
                    plat / "host/9x/inc", plat / "host/9x/core",
                    plat / "common/winusb9x", ROOT / "src/vxd", plat / "host/9x/vxd",
                    plat / "i2c/i2chid", plat / "smbus", ROOT / "src/core/ps2/dos9x"]
    command = ["gcc", "-m32", "-std=gnu99", "-fno-builtin", "-ffunction-sections",
               "-fdata-sections", "-D__cdecl=", "-Wno-unknown-pragmas", *flags,
               *(part for path in includes for part in ("-I", str(path)))]
    binary = build / "fixture"
    stamp = header(group, dependencies(command, sources), originals, platform)
    subprocess.run([*command, *sources, "-Wl,--gc-sections", "-o", binary], check=True)
    return binary, stamp


def collect(build, platform, mutation=None):
    result = {}
    for group in GROUPS:
        folder = build / group
        folder.mkdir()
        binary, stamp = build_group(group, folder, platform, mutation)
        count = 0
        scenarios = corpus()
        if not group.startswith("nt-"):
            scenarios.update(dos_mouse_cases())
        for name, (kind, data) in scenarios.items():
            if not group.startswith("nt-"):
                if kind != "p":
                    continue
                data = "\n".join(line for line in data.splitlines() if not line.startswith("f ")) + "\n"
            body = subprocess.check_output([binary, kind], input=data.encode("ascii"), timeout=20)
            desc_line = data.split("\n", 2)[1 if data.startswith("!") else 0]
            desc = desc_line.split(" ", 1)
            digest = hashlib.sha256(bytes.fromhex(desc[1])).hexdigest()
            body = f"descriptor {desc[0]} sha256={digest}\n".encode("ascii") + body
            result[f"{group}/{name}.txt"] = stamp + body.replace(b"\n", b"\r\n")
            count += 1
        print(f"{group}: {count} scenarios", flush=True)
    return result


def files_in(folder):
    return {p.relative_to(folder).as_posix(): p.read_bytes()
            for p in folder.rglob("*") if p.is_file()}


def inventory(files):
    return "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n"
                   for name, data in sorted(files.items()))


def check_golden():
    frozen = files_in(GOLDEN)
    if not frozen or inventory(frozen) != MANIFEST.read_text(encoding="ascii"):
        raise ValueError("golden inventory differs from golden-sha256.txt")
    return frozen


def body(data):
    return data.split(b"\r\n", 1)[1]


def compare(frozen, actual):
    if frozen.keys() != actual.keys():
        raise ValueError(f"missing scenarios: {sorted(frozen.keys() - actual.keys())}; "
                         f"extra scenarios: {sorted(actual.keys() - frozen.keys())}")
    expected = {name: body(data) for name, data in frozen.items()}
    seen = set()
    for line in (TRACE / "ledger.txt").read_text(encoding="ascii").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        name, decision, before, after = json.loads(line)
        old, new = (b"".join(s.encode("ascii") + b"\r\n" for s in lines)
                    for lines in (before, after))
        if (name not in expected or name in seen or not decision or not old or old == new
                or (b"\r\n" + expected[name]).count(b"\r\n" + old) != 1):
            raise ValueError(f"invalid or stale ledger entry: {name} {decision}")
        seen.add(name)
        expected[name] = (b"\r\n" + expected[name]).replace(b"\r\n" + old,
                                                            b"\r\n" + new, 1)[2:]
    differences = [name for name in sorted(expected) if expected[name] != body(actual[name])]
    for name in differences:
        print(f"trace differs (unlisted difference or stale ledger entry): {name}", file=sys.stderr)
    return differences


def read_mutation():
    rows = [line.split("\t") for line in (TRACE / "mutations.txt").read_text(
        encoding="ascii").splitlines() if line and not line.startswith("#")]
    if len(rows) != 1 or rows[0][0] != "src/core/hid/hidkeyboard.c" or len(rows[0]) != 4:
        raise ValueError("expected one hidkeyboard.c mutation")
    return rows[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--capture", type=Path, metavar="NEW_DIRECTORY")
    mode.add_argument("--check-golden", action="store_true")
    mode.add_argument("--mutations", action="store_true", help="replay the temporary MapUsage mutant")
    args = parser.parse_args()
    frozen = None if args.capture else check_golden()
    if args.check_golden:
        print(f"golden inventory: {len(frozen)} scenarios")
        return 0
    platform = platform_path()
    out = ROOT / "out"
    out.mkdir(exist_ok=True)
    mutation = read_mutation() if args.mutations else None
    with TemporaryDirectory(prefix="hid-trace-", dir=out) as temp:
        os.environ["TMPDIR"] = temp
        results = collect(Path(temp), platform, mutation)
    if args.capture:
        args.capture.mkdir()
        for name, data in results.items():
            path = args.capture / name
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(data)
        (args.capture / "golden-sha256.txt").write_bytes(
            inventory(results).replace("\n", "\r\n").encode("ascii"))
        return 0
    differences = compare(frozen, results)
    if mutation and mutation[3] not in differences:
        raise ValueError("MapUsage mutation did not change " + mutation[3])
    return int(bool(differences))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, KeyError, OSError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
