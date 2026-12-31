# SPDX-License-Identifier: GPL-2.0-or-later
"""Build RDCHMON.EXE for NT or Windows 9x."""
import argparse
import os
from pathlib import Path
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = Path(os.environ.get("RDCH_WIN32_OUT") or ROOT / "out/host/win32/rdchmon")
STACK_RESERVE = 1024 * 1024
LIBRARIES = ("kernel32", "user32", "gdi32", "advapi32")


def check_imports(image):
    data = image.read_bytes()

    def u16(offset):
        return struct.unpack_from("<H", data, offset)[0]

    def u32(offset):
        return struct.unpack_from("<I", data, offset)[0]

    def string(offset):
        return data[offset:data.index(b"\0", offset)].decode("ascii")

    pe = u32(0x3c)
    opt = pe + 24
    if (data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0"
            or u16(pe + 4) != 0x14c or u16(opt) != 0x10b):
        raise ValueError("expected an x86 PE32 image")
    if (u16(opt + 48), u16(opt + 50), u16(opt + 68)) != (3, 10, 2):
        raise ValueError("expected Windows subsystem 3.10")
    directories = u32(opt + 92)
    if directories < 2 or u32(opt + 104) == 0:
        raise ValueError("missing import directory")
    if directories > 13 and u32(opt + 96 + 13 * 8):
        raise ValueError("unexpected delay-import directory")
    first_section = opt + u16(pe + 20)
    sections = range(first_section, first_section + 40 * u16(pe + 6), 40)

    def offset(rva):
        for section in sections:
            start = u32(section + 12)
            if start <= rva < start + u32(section + 16):
                pos = u32(section + 20) + rva - start
                if pos < len(data):
                    return pos
        raise ValueError("invalid import RVA 0x%x" % rva)

    allowed = {}
    for library in LIBRARIES:
        exports = HERE / "nt31" / (library + ".exp")
        allowed[library + ".dll"] = set(exports.read_text(encoding="ascii").split())

    errors = []
    start, size = u32(opt + 104), u32(opt + 108)
    for relative in range(0, size - 19, 20):
        desc = offset(start + relative)
        lookup, stamp, chain, name, iat = struct.unpack_from("<5I", data, desc)
        if not (lookup or stamp or chain or name or iat):
            break
        dll = string(offset(name)).lower()
        if dll not in allowed:
            errors.append("unexpected DLL " + dll)
            continue
        thunk = lookup or iat
        while True:
            entry = u32(offset(thunk))
            if entry == 0:
                break
            if entry & 0x80000000:
                errors.append("%s ordinal %d has no named allow-list entry" %
                              (dll, entry & 0xffff))
            else:
                symbol = string(offset(entry) + 2)
                if symbol not in allowed[dll]:
                    errors.append("%s!%s is absent from the NT 3.1 export list" % (dll, symbol))
            thunk += 4
    else:
        raise ValueError("unterminated import directory")
    if errors:
        raise ValueError("\n".join(errors))


def build(host_test):
    kit = Path(os.environ.get("MSVC6DIR") or ROOT / "tools/msvc600").resolve()
    vc = kit / "VC98"
    env = dict(os.environ, INCLUDE=str(vc / "Include"), LIB=str(vc / "Lib"))
    env["PATH"] = os.pathsep.join([str(vc / "Bin"), str(kit / "Common/MSDev98/Bin"),
                                  env.get("PATH", "")])
    out = OUT / "test" if host_test else OUT
    out.mkdir(parents=True, exist_ok=True)
    env["TEMP"] = env["TMP"] = str(out)
    for option in ("CL", "_CL_", "LINK", "_LINK_"):
        env.pop(option, None)
    cl = vc / "Bin/cl.exe"
    if host_test:
        exe = out / "tmonlogic.exe"
        subprocess.run([cl, "/nologo", "/W3", "/WX", HERE / "test/tmonlogic.c",
                        HERE / "monlogic.c", "/Fe" + str(exe)],
                       cwd=out, env=env, check=True)
        subprocess.run([exe], cwd=out, env=env, check=True)
        return

    watcom = Path(os.environ.get("WATCOM") or ROOT / "tools/watcom").resolve()
    out = Path(os.environ.get("RDCH_WIN32_OBJ") or out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    env["TEMP"] = env["TMP"] = str(out)
    includes = ("include", "core/diag", "core/status", "core/calib", "core/store",
                "core/touch/core", "win32/store", "win32")
    extra = [HERE / (name + ".c") for name in
             ("serialwire", "monstream", "monserial", "monpipe", "montray", "monpop", "monfirst", "monquick", "quickwin", "monsound",
              "monstatus", "monstart", "startwin")]
    extra.append(HERE.parent / "sertouch.c")
    extra += [ROOT / "src/core" / name for name in
              ("diag/rdchdiag.c", "status/rdchstat.c", "status/rdchlive.c", "calib/calibcap.c",
               "calib/calib.c", "store/inifmt.c", "store/rdchcrc.c", "store/rdchbind.c",
               "touch/core/twser.c", "touch/core/twcfg.c", "touch/core/twgest.c")]
    extra += [ROOT / "src" / name for name in
              ("nt/setup/calrecord.c", "nt/setup/portboot.c", "nt/setup/portfile.c", "nt/setup/realsys.c",
               "nt/setup/setupapply.c", "nt/setup/setupplan.c",
               "win32/calcli/calflow.c", "win32/calcli/calstore.c", "win32/store/winapi_real.c",
               "win32/store/winfile.c", "win32/store/winreg.c",
               "core/store/receipt.c", "core/store/storereg.c", "core/store/recover.c",
               "core/store/storeio.c")]
    wcc = watcom / "binnt64/wcc386.exe"
    if not wcc.is_file():
        wcc = watcom / "binnt/wcc386.exe"
    wenv = dict(env, WATCOM=str(watcom),
                INCLUDE=os.pathsep.join(str(watcom / name) for name in ("h/nt", "h")))
    wenv["PATH"] = os.pathsep.join([str(wcc.parent), wenv.get("PATH", "")])
    for source in extra:
        subprocess.run([wcc, "-q", "-bt=nt", "-mf", "-ecc", "-s", "-zl", "-ox", "-wx", "-we", "-zm",
                        *("-i=" + str(ROOT / "src" / name) for name in includes),
                        "-fo=" + source.stem + ".obj", source],
                       cwd=out, env=wenv, check=True)

    exe = OUT.resolve() / "RDCHMON.EXE"
    candidate = out / "rdchmon-link.exe"
    subprocess.run([cl, "/nologo", "/c", "/O1", "/W3", "/WX", "/Gs999999",
                    "/DMON_STATUS_PROGRAM",
                    *("/I" + str(ROOT / "src" / name) for name in includes),
                    HERE / "rdchmon.c", HERE / "monlogic.c", HERE / "monio.c"],
                   cwd=out, env=env, check=True)
    # WLINK reads both MSVC COFF and Watcom OMF without translating
    # function COMDATs through the older Microsoft linker's converter.
    response = out / "rdchmon.lnk"
    response.write_text("\n".join([
        "system nt_win", "option nodefaultlibs, quiet, eliminate, start='_RdcMonEntry@0'",
        f"option stack={STACK_RESERVE}, map",
        "runtime windows=3.10", "name rdchmon-link.exe",
        "file rdchmon.obj, monlogic.obj, monio.obj",
        *("file " + source.stem + ".obj" for source in extra),
        *("library '" + str(watcom / "lib386/nt" / (name + ".lib")) + "'"
          for name in LIBRARIES),
    ]) + "\n", encoding="ascii")
    subprocess.run([wcc.with_name("wlink.exe"), "@rdchmon.lnk"],
                   cwd=out, env=wenv, check=True)
    wrc = wcc.with_name("wrc.exe")
    subprocess.run([sys.executable, "-B", ROOT / "scripts/gen-build-id.py", out / "buildid.h"],
                   check=True)
    subprocess.run([wrc, "-q", "-bt=nt", "-r", "-i=" + str(HERE), "-i=" + str(out),
                    "-i=" + str(ROOT / "src/include"), "-fo=montray.res", HERE / "montray.rc"], cwd=out, env=wenv, check=True)
    subprocess.run([wrc, "-q", "montray.res", candidate], cwd=out, env=wenv, check=True)
    check_imports(candidate)
    subprocess.run([sys.executable, "-B", HERE.parent / "check-stack.py",
                    "--reserve", str(STACK_RESERVE), "--segment", ".text",
                    "--segment", "_TEXT", "--segment", "TRANSFER CODE", candidate],
                   cwd=out, env=env, check=True)
    candidate.replace(exe)
    print("RDCHMON.EXE passed the NT 3.1 import check")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--host-test", action="store_true")
    mode.add_argument("--win95", action="store_true", help="build the Windows 9x tray")
    mode.add_argument("--check-imports", type=Path, metavar="IMAGE")
    args = parser.parse_args()
    try:
        if args.check_imports:
            check_imports(args.check_imports)
            print("NT 3.1 import check passed")
        elif args.win95:
            env = dict(os.environ)
            if env.get("RDCH_WIN32_OUT"):
                env.setdefault("RDCH_MON9X_OUT", str(OUT.resolve() / "9x"))
            subprocess.run(["cmd.exe", "/d", "/c", "src\\win32\\build.cmd", "mon9x"],
                           cwd=ROOT, env=env, check=True)
        else:
            build(args.host_test)
    except (OSError, ValueError, struct.error, subprocess.CalledProcessError) as error:
        sys.exit(str(error))


if __name__ == "__main__":
    main()
