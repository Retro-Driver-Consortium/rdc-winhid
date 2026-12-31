# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and check the USB touch pad driver (design record 0034).

With --rig IDS the INFs also list the given USB\\VID_...&PID_... ids, for the test guests only."""
import argparse
from datetime import datetime, timezone
import hashlib
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
from tempfile import mkdtemp

PAD = Path(__file__).resolve().parent
SRC = PAD.parents[1]
TOOLS = PAD.parents[2] / "tools"
OUT = PAD.parents[2] / "out"
CORE = SRC / "core"
DRIVER_SOURCES = [PAD / "rdcutpmd.c", PAD / "rdcutpub.c", PAD / "rdcutpos.c", PAD / "rdcutpch.c",
                  PAD / "rdcutplv.c", CORE / "status/rdchlive.c", CORE / "status/rdchreload.c",
                  CORE / "wheel/rdchwheel.c", CORE / "usbpad/upad.c", CORE / "engine/nt/ptp.c", CORE / "hid/nt/hidparse.c", CORE / "hid/hidwalk.c",
                  CORE / "usbpad/uapple.c", CORE / "touch/apple/tapple.c"]
INCLUDES = [PAD, CORE / "usbpad", CORE / "status", CORE / "wheel", CORE / "hid", CORE / "hid/nt", CORE / "engine/nt", CORE / "touch/apple",
            SRC / "nt", SRC / "include"]
# USB_HARNESS: the engine takes no headers of the input drivers' platform.
CORE_FLAGS = ["/DUSB_HARNESS=1", "/DRDC_WDM_PINCH=1", "/DPTP_LIVE=1"]
VERSION = ".".join(re.search(r"RDCH_PRODUCT_VERSION_AS\(form\) form\((\d+), (\d+), (\d+), (\d+)\)",
                             (SRC / "include/rdchver.h").read_text(encoding="ascii")).groups())
# Windows 95 and NT 3.1 to 4.0 run the x86 image under rdc-winwdm; rdcutpw.inf is Windows 95's.
INF_NAMES = ("rdcutp9x.inf", "rdcutpw.inf", "rdcutpad.inf")
# The Apple trackpads nobody has tried have INFs of their own, so that no plug takes one
# unasked. The last of each list is the one for Windows 2000 and later.
UNTRIED_INF_NAMES = ("rdcutap9.inf", "rdcutapw.inf", "rdcutapl.inf")
CATALOGS = {"rdcutpad.inf": "rdcutpad.cat", "rdcutapl.inf": "rdcutapl.cat"}

sys.dont_write_bytecode = True
sys.path.insert(0, str(PAD.parent))
from check_imports import pe_imports, read_allow


def kit(var, default):
    return Path(os.environ.get(var) or TOOLS / default).resolve()


def output_dir(path):
    path = path.resolve()
    if not path.is_relative_to(OUT) or path == OUT:
        raise ValueError(f"output must be inside {OUT}: {path}")
    path.mkdir(parents=True, exist_ok=True)
    return path


def tool_env(directory, *bins, includes=(), libraries=()):
    env = os.environ.copy()
    for key in ("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WLINK", "WRC"):
        env.pop(key, None)
    scratch = directory / "tmp"
    scratch.mkdir(exist_ok=True)
    env.update(PATH=os.pathsep.join([*map(str, bins), env.get("PATH", "")]),
               INCLUDE=os.pathsep.join(map(str, includes)),
               LIB=os.pathsep.join(map(str, libraries)),
               TEMP=str(scratch), TMP=str(scratch), TMPDIR=str(scratch))
    return env


def run(command, directory, env):
    return subprocess.run(command, cwd=directory, env=env, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, errors="replace",
                          creationflags=subprocess.CREATE_NO_WINDOW, timeout=120)


def compile_step(command, directory, env, *, log="build.log", strict=False, retry=False):
    result = run(command, directory, env)
    with (directory / log).open("a", encoding="ascii", errors="backslashreplace") as stream:
        print(subprocess.list2cmdline(list(map(str, command))), result.stdout, sep="\n", file=stream)
    if retry and result.returncode and re.search(r"fatal error (?:C1900|C1001)\b", result.stdout, re.I):
        return compile_step(command, directory, env, log=log, strict=strict)
    if result.returncode or (strict and re.search("warning", result.stdout, re.I)):
        raise ValueError(f"{Path(command[0]).name} failed (exit {result.returncode})\n{result.stdout}")
    return result.stdout


def msvc_paths():
    msvc = kit("MSVC6DIR", "MSVC600")
    return msvc / "VC98", msvc / "Common/MSDev98/Bin"


def check_image(image, arch, directory, env, linker):
    x86 = arch == "x86"
    arch_headers = (("14C", r"4\.00") if x86 else ("8664", r"5\.02"))
    command = [linker.with_name("DUMPBIN.EXE")] if x86 else [linker, "/dump"]
    headers = compile_step([*command, "/headers", image], directory, env)
    for pattern in (arch_headers[0] + " machine", arch_headers[1] + " subsystem version",
                    r"1 subsystem \(Native\)"):
        if not re.search(r"^\s*" + pattern, headers, re.M | re.I):
            raise ValueError(f"{image.name}: expected PE header {pattern}")
    imports = set(pe_imports(image, 0x14c if x86 else 0x8664))
    allow = PAD / f"rdcutpad-{arch}.imports"
    lists = [(allow, {tuple(line.strip().split("!", 1))
                      for line in allow.read_text(encoding="ascii").splitlines()
                      if line.strip() and not line.lstrip().startswith("#")})]
    if x86:
        for name in ("win98-first.exports", "win98-second.exports"):
            inventory = PAD.parent / name
            lists.append((inventory, read_allow(inventory)))
    errors = []
    for inventory, allowed in lists:
        missing = imports - allowed
        if missing:
            names = ", ".join("!".join(pair) for pair in sorted(missing))
            errors.append(f"{inventory.name}: disallowed imports: {names}")
    if errors:
        raise ValueError("\n".join(errors))
    print(f"{arch}: checked PE headers and {len(imports)} imports")


def stamp_infs(directory, names, rig):
    stamp = datetime.now(timezone.utc).strftime("%m/%d/%Y")
    driver_ver = f"{stamp},{VERSION}".encode("ascii")
    for name in names:
        source = (PAD / name).read_bytes()
        if source.count(b"@DRIVER_VER@") != 1:
            raise ValueError(f"{name}: expected one @DRIVER_VER@ token")
        catalog = b"\r\nCatalogFile = " + CATALOGS[name].encode("ascii") if name in CATALOGS else b""
        source = source.replace(b"@DRIVER_VER@", driver_ver + catalog)
        if rig and name in INF_NAMES:
            line = b"%Pad%=RDCUTPAD,USB\\RDCUTPAD_PICK\r\n"
            extra = b"".join(b"%Pad%=RDCUTPAD," + each.encode("ascii") + b"\r\n" for each in rig)
            source = source.replace(line, line + extra)
        (directory / name).write_bytes(source)


def build_driver(arch, directory, rig):
    x86 = arch == "x86"
    if x86:
        vc, rc_dir = msvc_paths()
        ddk = kit("NTDDKDIR", "ntddk")
        bin_dir = vc / "BIN"
        rc_inc = vc / "Include"
        includes = [ddk / "inc/ddk/wdm", ddk / "inc/ddk", ddk / "inc", rc_inc]
        env = tool_env(directory, bin_dir, rc_dir)
        flags = """/Gz /Gy /GF /Zp8 /Zl /D_X86_=1 /Di386=1 /DSTD_CALL
                   /DCONDITION_HANDLING=1 /DNT_UP=1 /DNT_INST=0 /DWIN32=100
                   /D_NT1X_=100 /DWINNT=1 /D_WIN32_WINNT=0x0500
                   /DWIN32_LEAN_AND_MEAN=1 /DDEVL=1 /Oxs /DDBG=0""".split()
        link_target = ["/SUBSYSTEM:NATIVE,4.00", "/ENTRY:DriverEntry@8",
                       "/BASE:0x10000", "/ALIGN:0x20"]
        machine = "IX86"
        libs = ddk / "libfre/i386"
        libraries = ["wdm.lib", "hidclass.lib"]
    else:
        wdk = kit("WINDDK71DIR", "WinDDK71")
        rc_dir = wdk / "bin/x86"
        bin_dir = rc_dir / "amd64"
        rc_inc = wdk / "inc/api"
        includes = [wdk / "inc/ddk", rc_inc, wdk / "inc/crt"]
        env = tool_env(directory, bin_dir, rc_dir)
        flags = """/GS- /Gy /GF /Zl /D_AMD64_=1 /DAMD64=1 /D_WIN64=1
                   /DNTDDI_VERSION=0x05020000 /D_WIN32_WINNT=0x0502 /DWINVER=0x0502
                   /DWIN32_LEAN_AND_MEAN=1 /Oxs /DDBG=0""".split()
        link_target = ["/SUBSYSTEM:NATIVE,5.02", "/ENTRY:DriverEntry", "/BASE:0x10000"]
        machine = "AMD64"
        libs = wdk / "lib/wnet/amd64"
        libraries = ["ntoskrnl.lib", "hal.lib", "hidclass.lib"]
    objects = []
    for source in DRIVER_SOURCES:
        obj = directory / (source.stem + ".obj")
        # The engine and parsers are built at the warning level of their own images.
        level = ["/W3", "/WX"] if source.parent == PAD else ["/W3"]
        compile_step([bin_dir / "cl.exe", "/nologo", "/c", *level, *flags, *CORE_FLAGS,
                      *[f"/I{path}" for path in (*INCLUDES, *includes)],
                      f"/Fo{obj}", source], directory, env)
        objects.append(obj)

    header = directory / "rdcuver.h"
    header.write_bytes(('#define RDCU_VERSION_TUPLE ' + VERSION.replace(".", ",") +
                        '\r\n#define RDCU_VERSION_STRING "' + VERSION +
                        '\\0"\r\n').encode("ascii"))
    resource = directory / "rdcutpad.res"
    compile_step([rc_dir / "rc.exe", "/l", "0x409", f"/i{rc_inc}", f"/I{directory}",
                  f"/fo{resource}", PAD / "rdcutpad.rc"], directory, env)
    image = directory / "rdcutpad.sys"
    linker = bin_dir / "link.exe"
    compile_step([linker, "/nologo", "/DRIVER", *link_target, "/NODEFAULTLIB",
                  "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE",
                  "/MERGE:_TEXT=.text", f"/MACHINE:{machine}", "/RELEASE",
                  f"/MAP:{directory / 'rdcutpad.map'}", f"/OUT:{image}", *objects,
                  resource, *[libs / lib for lib in libraries]], directory, env)
    check_image(image, arch, directory, env, linker)
    stamp_infs(directory, INF_NAMES + UNTRIED_INF_NAMES if x86
               else (INF_NAMES[-1], UNTRIED_INF_NAMES[-1]), rig)


def build_tools(directory):
    vc, common = msvc_paths()
    env = tool_env(directory, vc / "BIN", common, includes=[vc / "Include"], libraries=[vc / "Lib"])
    compile_step([vc / "BIN/CL.EXE", "/nologo", "/W3", "/WX", "/O1", "/MT", "/FePADPROBE.EXE",
                  "/Fopadprobe.obj", PAD / "test/guest/padprobe.c", "user32.lib", "gdi32.lib",
                  "/link", "/SUBSYSTEM:WINDOWS,4.0"], directory, env)
    compile_step([vc / "BIN/CL.EXE", "/nologo", "/W3", "/WX", "/O1", "/MT", "/FePADINST.EXE",
                  "/Fopadinst.obj", PAD / "test/guest/padinst.c", "/link", "/SUBSYSTEM:CONSOLE,4.0"],
                 directory, env)


def build_one(root, name, arch, rig, errors):
    destination = root / name
    if os.path.normcase(os.path.abspath(destination)) != os.path.normcase(str(destination.resolve())) or destination.is_symlink():
        raise ValueError(f"{destination} is a link; output stays inside {root}")
    # Everything is built apart and swapped in whole: a folder that cannot be replaced
    # (a locked image) stays as it was, and no file of an earlier build or catalog survives.
    directory = Path(mkdtemp(prefix=f".{name}-new-", dir=root))
    try:
        if arch is None:
            build_tools(directory)
        else:
            build_driver(arch, directory, rig)
    except errors as error:
        raise ValueError(f"{error}\n  build files: {directory}") from error
    shutil.rmtree(directory / "tmp")
    lines = []
    for file in sorted(directory.iterdir()):
        content = file.read_bytes()
        lines.append(f"  {name}\\{file.name} {len(content)} bytes, SHA-256 {hashlib.sha256(content).hexdigest()}")
    backup = None
    if destination.exists():
        backup = Path(mkdtemp(prefix=f".{name}-old-", dir=root))
        backup.rmdir()
        try:
            destination.rename(backup)
        except OSError as error:
            shutil.rmtree(directory)
            raise ValueError(f"{destination} is in use and was left as it was: {error}") from error
    try:
        directory.rename(destination)
    except OSError as error:
        detail = ""
        if backup is not None:
            try:
                backup.rename(destination)
            except OSError as again:
                detail = f"; the earlier folder is kept as {backup.name}, and the next build puts it back: {again}"
        raise ValueError(f"cannot publish {destination}: {error}{detail}\n  build files: {directory}") from error
    print("\n".join(lines))
    if backup is not None:
        try:
            shutil.rmtree(backup)
        except OSError as error:
            print(f"build.py: the earlier {name} folder stays as {backup.name} until the next build: {error}",
                  file=sys.stderr)
    return True


def recover_and_sweep(root, names):
    """A folder lost to a failed rollback comes back before anything is swept; one that cannot be
    brought back is the only copy and stays out of the sweep."""
    keep = set()
    for name in names:
        kept = sorted(root.glob(f".{name}-old-*"))
        if not (root / name).exists() and len(kept) == 1:
            try:
                kept[0].rename(root / name)
            except OSError as error:
                keep.add(kept[0])
                print(f"build.py: cannot restore {kept[0].name} as {name}: {error}; it stays, the only copy",
                      file=sys.stderr)
    for stale in [*root.glob(".*-new-*"), *root.glob(".*-old-*")]:
        if stale in keep:
            continue
        try:
            shutil.rmtree(stale)
        except OSError as error:
            print(f"build.py: cannot remove the abandoned {stale.name}: {error}", file=sys.stderr)
    return keep


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=("x86", "amd64", "both"), default="both", nargs="?")
    parser.add_argument("--tools", action="store_true")
    parser.add_argument("--rig", action="append", default=[], metavar="ID")
    parser.add_argument("--output-root", type=Path, default=OUT / "host/usbpad-driver")
    args = parser.parse_args()
    # An Apple trackpad is bound by its own INFs alone: an id given here would go into the
    # ordinary ones, a whole composite device too.
    if any("VID_05AC" in each.upper() for each in args.rig):
        parser.exit(1, "build.py: --rig takes no Apple id\n")
    errors = (OSError, ValueError, struct.error, subprocess.SubprocessError)
    try:
        root = output_dir(args.output_root)
    except errors as error:
        parser.exit(1, f"build.py: {error}\n")
    targets = ("x86", "amd64") if args.arch == "both" else (args.arch,)
    builds = [(arch, arch) for arch in targets]
    if args.tools:
        builds.append(("tools", None))
    failed = False
    # One build at a time for one output root; abandoned stages and backups of an earlier build go first.
    lock = root / ".build.lock"
    try:
        lock.mkdir()
    except OSError:
        print(f"build.py: another build holds {lock} (remove it if none runs)", file=sys.stderr)
        return 1
    try:
        recover_and_sweep(root, [name for name, _ in builds])
        for name, arch in builds:
            try:
                failed |= not build_one(root, name, arch, args.rig, errors)
            except errors as error:
                failed = True
                print(f"build.py ({name}): {error}", file=sys.stderr)
    finally:
        lock.rmdir()
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
