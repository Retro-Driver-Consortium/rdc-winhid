# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the CF-F3 driver fixture with WinDDK 7.1."""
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


def main():
    configured = os.environ.get("WINDDK71DIR")
    kit = Path(configured).resolve() if configured else ROOT / "tools/winddk71"
    compiler = kit / "bin/x86/x86/cl.exe"
    if not compiler.is_file():
        print(f"WinDDK71 compiler missing at {compiler} (set WINDDK71DIR)", file=sys.stderr)
        return 1

    includes = (CORE, SRC / "core/calib", SRC / "core/store", SRC / "core/status", SRC / "include",
                kit / "inc/ddk", kit / "inc/api", kit / "inc/crt")
    sources = [HERE / "tcff3drv.c", *[CORE / name for name in
               ("twhid.c", "twgest.c", "twcfg.c", "descbuild.c")], *TOUCH_BIND, *[SRC / "core/diag" / name for name in ("rdchdiag.c", "snapblk.c", "snapexport.c", "hiddump.c", "rptout.c")], SRC / "core/status/rdchstat.c", SRC / "core/status/rdchlive.c", SRC / "core/status/rdchreload.c",
               *[SRC / "core/calib" / name for name in ("calib.c", "calibload.c", "calibcap.c")],
               *[SRC / "core/store" / name for name in ("rdchbind.c", "inifmt.c", "rdchcrc.c")]]
    libraries = (kit / "lib/Crt/i386", kit / "lib/wxp/i386")
    flags = ["/nologo", "/W3", "/WX", "/MT", "/X", "/Gz", "/D_X86_=1", "/Di386=1",
             "/DNTDDI_VERSION=0x05010000", "/D_WIN32_WINNT=0x0501"]

    OUT.mkdir(parents=True, exist_ok=True)
    failed = False
    with TemporaryDirectory(prefix="tcff3drv-", dir=OUT) as directory:
        work = Path(directory)
        env = os.environ.copy()
        for name in ("CL", "_CL_", "LINK", "_LINK_", "LIB"):
            env.pop(name, None)
        env.update(TEMP=directory, TMP=directory, TMPDIR=directory)

        for mode, defines in (("native", ["/DRDCTOUCH_NT_CONTROL"]), ("legacy", [])):
            exe = work / f"tcff3drv-{mode}.exe"
            command = [compiler, *flags, *defines, *[f"/I{path}" for path in includes],
                       *sources, f"/Fe{exe}", "/link",
                       *[f"/LIBPATH:{path}" for path in libraries], "kernel32.lib"]
            build = subprocess.run(command, cwd=work, env=env)
            print(f"CF-F3 {mode} build exit {build.returncode}", flush=True)
            if build.returncode:
                failed = True
                continue
            test = subprocess.run([exe], cwd=work, env=env)
            print(f"CF-F3 {mode} fixture exit {test.returncode}", flush=True)
            failed |= test.returncode != 0
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
