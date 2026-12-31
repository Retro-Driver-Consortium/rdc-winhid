# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the P14s driver fixture and its altered drivers."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SRC = ROOT / "src"
CORE = SRC / "core/touch/core"
TOUCH_BIND = tuple(SRC / "core/touch" / name for name in
                   ("bind/tbind.c", "bind/tbpanel.c", "bind/tpass.c", "bind/tgroup.c",
                    "vendor/tvendor.c", "vendor/tvstart.c", "wacom/twacom.c", "wacom/twcdesc.c"))
OUT = Path(os.environ.get("RDCTOUCH_HOST_OUT", ROOT / "out/host/wdm"))
MUTATIONS = (
    ("unrounded-read", "X->ReadLen = ((largest + X->InMax - 1) / X->InMax) * X->InMax;",
     "X->ReadLen = largest;", "extension.ReadLen == P14S_READ_LEN"),
    ("no-short-check", "if (!bits || N != expected || (N > X->ReadLen && !X->Panel)) {",
     "if (!bits || N > expected || N > X->ReadLen) {", "extension.Eng.st.frames == frames"),
    ("no-oversize-check", "if (!bits || N != expected || (N > X->ReadLen && !X->Panel)) {",
     "if (!bits || N < expected) {", "extension.Eng.st.frames == frames"),
)


def main():
    configured = os.environ.get("WINDDK71DIR")
    kit = Path(configured).resolve() if configured else ROOT / "tools/winddk71"
    compiler = kit / "bin/x86/x86/cl.exe"
    if not compiler.is_file():
        print(f"WinDDK71 compiler missing at {compiler} (set WINDDK71DIR)", file=sys.stderr)
        return 1

    includes = (CORE, SRC / "core/calib", SRC / "core/store", SRC / "core/status", SRC / "include",
                kit / "inc/ddk", kit / "inc/api", kit / "inc/crt")
    sources = [HERE / "tp14sdrv.c", *[CORE / name for name in
               ("twhid.c", "twgest.c", "twcfg.c", "descbuild.c")], *TOUCH_BIND,
               *[SRC / "core/diag" / name for name in ("rdchdiag.c", "snapblk.c", "snapexport.c", "hiddump.c", "rptout.c", "findings.c", "usbdump.c")], SRC / "core/status/rdchstat.c", SRC / "core/status/rdchlive.c", SRC / "core/status/rdchreload.c",
               *[SRC / "core/calib" / name for name in ("calib.c", "calibload.c", "calibcap.c")],
               *[SRC / "core/store" / name for name in ("rdchbind.c", "inifmt.c", "rdchcrc.c")]]
    libraries = (kit / "lib/Crt/i386", kit / "lib/wxp/i386")
    flags = ["/nologo", "/W3", "/WX", "/MT", "/X", "/Gz", "/D_X86_=1", "/Di386=1",
             "/DNTDDI_VERSION=0x05010000", "/D_WIN32_WINNT=0x0501"]
    driver = (HERE.parent / "rdctouch.c").read_bytes()

    OUT.mkdir(parents=True, exist_ok=True)
    failed = False
    with TemporaryDirectory(prefix="tp14sdrv-", dir=OUT) as directory:
        work = Path(directory)
        env = os.environ.copy()
        for name in ("CL", "_CL_", "LINK", "_LINK_", "LIB"):
            env.pop(name, None)
        env.update(TEMP=directory, TMP=directory, TMPDIR=directory)

        def run(args):
            return subprocess.run(args, cwd=work, env=env,
                                  creationflags=subprocess.CREATE_NO_WINDOW,
                                  capture_output=True, text=True, encoding="ascii", errors="replace")

        variants = [("fixture", [], None)]
        for name, old, new, assertion in MUTATIONS:
            original = old.encode("ascii")
            if driver.count(original) != 1:
                print(f"FAIL P14s {name} replacement must match once", flush=True)
                failed = True
                continue
            copy = work / f"{name}.c"
            copy.write_bytes(driver.replace(original, new.encode("ascii")))
            # The copied source still resolves its relative headers from src/wdm.
            variants.append((name, [f'/DP14S_DRIVER_SOURCE="{copy.name}"',
                                    f"/I{work}", f"/I{HERE.parent}"], assertion))

        for mode, defines in (("native", ["/DRDCTOUCH_NT_CONTROL"]), ("legacy", [])):
            for name, variant_flags, assertion in variants:
                exe = work / f"tp14sdrv-{mode}-{name}.exe"
                command = [compiler, *flags, *defines, *variant_flags,
                           *[f"/I{path}" for path in includes], *sources, f"/Fe{exe}", "/link",
                           *[f"/LIBPATH:{path}" for path in libraries], "kernel32.lib"]
                build = run(command)
                print(f"P14s {mode} {name} build exit {build.returncode}", flush=True)
                if build.returncode:
                    print(build.stdout + build.stderr, end="", flush=True)
                    failed = True
                    continue
                if assertion is None:
                    for policy, args in (("translate", []), ("native reports", ["--native"])):
                        test = run([exe, *args])
                        print(test.stdout + test.stderr, end="", flush=True)
                        print(f"P14s {mode} {policy} fixture exit {test.returncode}", flush=True)
                        failed |= test.returncode != 0
                else:
                    test = run([exe])
                    print(f"P14s {mode} {name} fixture exit {test.returncode}", flush=True)
                    if test.returncode == 1 and any(
                            line.startswith("FAIL line ") and line.endswith(": " + assertion)
                            for line in test.stdout.splitlines()):
                        print(f"PASS P14s {mode} {name} fails the expected assertion", flush=True)
                    else:
                        print(test.stdout + test.stderr, end="", flush=True)
                        print(f"FAIL P14s {mode} {name} did not fail the expected assertion", flush=True)
                        failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
