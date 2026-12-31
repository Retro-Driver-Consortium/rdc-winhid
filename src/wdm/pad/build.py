# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and check the USB game pad driver and optional guest tools."""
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
TOOLS = PAD.parents[2] / "tools"
OUT = PAD.parents[2] / "out"
SOURCES = ("rdcupdxu", "rdcupdgi", "rdcupdid", "rdcupds3", "rdcupdns", "rdcupddt", "rdcupdcf", "rdcupdrp")
DRIVER_SOURCES = ("rdcupdmd", "rdcupdub", *SOURCES, "rdcuplat")
VERSION = "1.0.0.0"
# The legacy bridge image of record 0037 (Windows 95 and NT 3.1 to 4.0, hosted).
BRIDGE_SOURCES = ("rdcupbrk", "rdcupbrc", "rdcupv95")
INF_NAMES = ("rdcupad9.inf", "rdcupad2.inf", "rdcupadx.inf")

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


def check_image(image, arch, directory, env, linker, allow_name=None):
    x86 = arch == "x86"
    arch_headers = (("14C", r"4\.00") if x86 else ("8664", r"5\.02"))
    command = [linker.with_name("DUMPBIN.EXE")] if x86 else [linker, "/dump"]
    headers = compile_step([*command, "/headers", image], directory, env)
    for pattern in (arch_headers[0] + " machine", arch_headers[1] + " subsystem version",
                    r"1 subsystem \(Native\)"):
        if not re.search(r"^\s*" + pattern, headers, re.M | re.I):
            raise ValueError(f"{image.name}: expected PE header {pattern}")
    imports = set(pe_imports(image, 0x14c if x86 else 0x8664))
    allow = PAD / (allow_name or f"rdcupad-{arch}.imports")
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


def one_architecture(data, arch):
    """rdcupadx.inf for one architecture: the other one's models are left out, so a driver search of
    the wrong folder finds no device in it instead of installing an image of the wrong machine.
    Vista and 7 (6.0) and Windows 8 and later (6.2) read models of their own, with fewer of the Xbox
    360-protocol lines (those behind the compatible-only id): Vista and 7 serve other makers' pads
    by a compatible ID of the device, which a line here would outrank, so only Microsoft's ids stay,
    less 045E:028F, which their own INF does not name by its id either; Windows 8 and later serve
    them all."""
    keep, drop = (b"NTx86", b"NTamd64") if arch == "x86" else (b"NTamd64", b"NTx86")
    line = b"%Provider%=Models,NTx86,NTamd64\r\n"
    section = {name: re.compile(rb"\[Models\." + name + rb"\]\r\n.*?(?=\[)", re.S) for name in (keep, drop)}
    if data.count(line) != 1 or any(len(found.findall(data)) != 1 for found in section.values()):
        raise ValueError("rdcupadx.inf: its Manufacturer line or models sections are not as expected")
    models = section[keep].search(data)[0]

    def later(version, kept):
        rows = models.replace(b"." + keep + b"]", b"." + keep + version + b"]").splitlines(True)
        return b"".join(row for row in rows if b",USB\\RDCUPAD_360," not in row or
                        kept and kept in row and b"&PID_028F" not in row)
    decorations = b",".join((keep, keep + b".6.0", keep + b".6.2"))
    data = section[drop].sub(b"", data.replace(line, b"%Provider%=Models," + decorations + b"\r\n"))
    return data.replace(models, models + later(b".6.0", b"USB\\VID_045E&") + later(b".6.2", None))


def stamp_infs(directory, names, arch):
    stamp = datetime.now(timezone.utc).strftime("%m/%d/%Y")
    driver_ver = f"{stamp},{VERSION}".encode("ascii")
    for name in names:
        source = (PAD / name).read_bytes()
        if source.count(b"@DRIVER_VER@") != 1:
            raise ValueError(f"{name}: expected one @DRIVER_VER@ token")
        catalog = (b"" if name in ("rdcupad9.inf", "rdcupadw.inf")
                   else b"\r\nCatalogFile = " + name.replace(".inf", ".cat").encode("ascii"))
        if name == "rdcupadx.inf":
            source = one_architecture(source, arch)
        (directory / name).write_bytes(source.replace(b"@DRIVER_VER@", driver_ver + catalog))


def version_header():
    return ('#define RDCU_VERSION_TUPLE ' + VERSION.replace(".", ",") +
            '\r\n#define RDCU_VERSION_STRING "' + VERSION + '\\0"\r\n').encode("ascii")


def build_driver(arch, directory, trace, bridge=False):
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
        if trace:
            flags.append("/DXP_TRACE_E9=1")
        if bridge:
            flags.append("/DXP_WITH_BRIDGE=1")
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
    for name in (*DRIVER_SOURCES, *(BRIDGE_SOURCES if bridge else ()), *(("../../core/status/rdchlive",) if bridge else ())):
        obj = directory / (Path(name).name + ".obj")
        compile_step([bin_dir / "cl.exe", "/nologo", "/c", "/W3", "/WX", *flags,
                      *[f"/I{path}" for path in (*includes, PAD, PAD.parents[1] / "include")],
                      f"/Fo{obj}", PAD / (name + ".c")], directory, env)
        objects.append(obj)

    (directory / "rdcuver.h").write_bytes(version_header())
    resource = directory / "rdcupad.res"
    compile_step([rc_dir / "rc.exe", "/l", "0x409", f"/i{rc_inc}", f"/I{directory}",
                  f"/I{PAD.parents[1] / 'include'}", f"/fo{resource}", PAD / "rdcupad.rc"], directory, env)
    image = directory / "rdcupad.sys"
    linker = bin_dir / "link.exe"
    compile_step([linker, "/nologo", "/DRIVER", *link_target, "/NODEFAULTLIB",
                  "/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF", "/MERGE:_PAGE=PAGE",
                  "/MERGE:_TEXT=.text", f"/MACHINE:{machine}", "/RELEASE",
                  f"/MAP:{directory / 'rdcupad.map'}", f"/OUT:{image}", *objects,
                  resource, *[libs / lib for lib in libraries]], directory, env)
    check_image(image, arch, directory, env, linker,
                "rdcupad-legacy.imports" if bridge else None)
    if not trace and not bridge:
        stamp_infs(directory, INF_NAMES if x86 else INF_NAMES[-1:], arch)


def build_joystick(directory):
    """RDCUPJOY.DLL, WinMM's joystick driver on NT 3.1 to 4.0 (record 0037, section 4)."""
    vc, common = msvc_paths()
    env = tool_env(directory, vc / "BIN", common,
                   includes=[vc / "Include", PAD], libraries=[vc / "Lib"])
    (directory / "rdcuver.h").write_bytes(version_header())
    resource = directory / "rdcupjoy.res"
    compile_step([common / "RC.EXE", "/l", "0x409", f"/i{vc / 'Include'}", f"/I{directory}",
                  f"/fo{resource}", PAD / "rdcupjoy.rc"], directory, env)
    compile_step([vc / "BIN/CL.EXE", "/nologo", "/c", "/W3", "/WX", "/O1", "/GF", "/Gy", "/Zl",
                  "/Forupjoy.obj", PAD / "rdcupjoy.c"], directory, env)
    compile_step([vc / "BIN/CL.EXE", "/nologo", "/c", "/W3", "/WX", "/O1", "/GF", "/Gy", "/Zl",
                  "/Forupmrg.obj", PAD / "rdcupmrg.c"], directory, env)
    image = directory / "rdcupjoy.dll"
    compile_step([vc / "BIN/LINK.EXE", "/nologo", "/DLL", "/NODEFAULTLIB", "/INCREMENTAL:NO",
                  "/SUBSYSTEM:WINDOWS,3.10", "/ENTRY:DllMain@12", "/RELEASE",
                  "/OPT:REF", f"/DEF:{PAD / 'rdcupjoy.def'}", f"/OUT:{image}", "rupjoy.obj", "rupmrg.obj",
                  resource,
                  "kernel32.lib", "winmm.lib"], directory, env)
    imports = set(pe_imports(image, 0x14c))
    allowed = {tuple(line.split("!", 1)) for line in
               (PAD / "rdcupjoy.imports").read_text(encoding="ascii").splitlines()
               if line.strip() and not line.startswith("#")}
    if imports - allowed:
        names = ", ".join("!".join(pair) for pair in sorted(imports - allowed))
        raise ValueError(f"rdcupjoy.imports: disallowed imports: {names}")


def build_tools(directory):
    vc, common = msvc_paths()
    env = tool_env(directory, vc / "BIN", common,
                   includes=[vc / "Include"], libraries=[vc / "Lib"])
    for name, library in (("JOYTEST", "winmm.lib"), ("HIDTEST", "setupapi.lib")):
        compile_step([vc / "BIN/CL.EXE", "/nologo", "/W3", "/WX", "/O1", "/MD",
                      f"/Fe{name}.EXE", f"/Fo{name.lower()}.obj",
                      PAD / "test/guest" / (name.lower() + ".c"), library,
                      "user32.lib", "/link", "/SUBSYSTEM:WINDOWS,4.0"], directory, env)


def build_one(root, name, arch, trace, errors):
    destination = root / name
    if os.path.normcase(os.path.abspath(destination)) != os.path.normcase(str(destination.resolve())) or destination.is_symlink():
        raise ValueError(f"{destination} is a link; output stays inside {root}")
    # Everything is built apart and swapped in whole: a folder that cannot be replaced
    # (a locked image) stays as it was, and no file of an earlier build or catalog survives.
    directory = Path(mkdtemp(prefix=f".{name}-new-", dir=root))
    try:
        if arch is None:
            build_tools(directory)
        elif arch == "legacy":
            build_driver("x86", directory, False, bridge=True)
            build_joystick(directory)
            stamp_infs(directory, ("rdcupadw.inf",), "x86")
        else:
            build_driver(arch, directory, trace)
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
    parser.add_argument("arch", choices=("x86", "amd64", "both", "legacy"), default="both", nargs="?")
    parser.add_argument("--trace", action="store_true")
    parser.add_argument("--tools", action="store_true")
    parser.add_argument("--output-root", type=Path, default=OUT / "host/pad")
    args = parser.parse_args()
    errors = (OSError, ValueError, struct.error, subprocess.SubprocessError)
    try:
        root = output_dir(args.output_root)
    except errors as error:
        parser.exit(1, f"build.py: {error}\n")
    targets = ("x86", "amd64") if args.arch == "both" else (args.arch,)
    builds = [("trace", "x86")] if args.trace else [(arch, arch) for arch in targets]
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
                failed |= not build_one(root, name, arch, args.trace, errors)
            except errors as error:
                failed = True
                print(f"build.py ({name}): {error}", file=sys.stderr)
    finally:
        lock.rmdir()
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
