# SPDX-License-Identifier: GPL-2.0-or-later
"""Build everything a release holds into out/, the pinned platform files included.

    python scripts/cut-build.py [--platform-dir DIR] --certificate FILE

The kits come from the environment as the build scripts take them: WATCOM,
NASM, MSVC6DIR, NTDDKDIR, WINDDK71DIR and WIN98DDK. DIR (default PLATFORMDIR)
is a clean checkout of rdc-platform-drivers at the commit in
src/platform.commit. FILE is the public certificate (.cer) of the key that
signs the catalogs; it goes into the package for 64-bit Windows. Stops at the
first failing step. Then the catalogs of
the Windows 2000 to 7 packages are made from these files, signed, put beside
their INFs in out/ and accepted on each system (scripts/README.md); do not
build again after that, as a rebuild makes new bytes and the USB touch build
refuses a catalog it did not write. Then stage the package:

    python scripts/package.py --build-dir out --out DIR --release
        --include-optional RDCSKBD.INF --catalog-evidence FILE
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
KITS = ("WATCOM", "NASM", "MSVC6DIR", "NTDDKDIR", "WINDDK71DIR", "WIN98DDK")
# (file under the platform checkout's out/, place under this repository's out/)
PLATFORM_FILES = (
    ("host/nt/nt4/plati2c.sys", "platform/nt4/plati2c.sys"),
)
CERTIFICATE_PLACE = "out/signing/rdchid.cer"
PLATFORM_FOLDERS = tuple(("host/nt/wdm/%s/plati2c" % arch,) * 2 for arch in ("x86", "amd64"))


def place(root, platform, certificate):
    """Puts the platform's files and the certificate where the packager
    takes them, then checks what lies there."""
    for source, name in PLATFORM_FILES:
        destination = root / "out" / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(platform / "out" / source, destination)
    for source, name in PLATFORM_FOLDERS:
        shutil.copytree(platform / "out" / source, root / "out" / name, dirs_exist_ok=True)
    if certificate is not None:
        certificate_place = root / CERTIFICATE_PLACE
        certificate_place.parent.mkdir(parents=True, exist_ok=True)
        certificate_place.write_bytes(certificate)
    check_placed(root, platform, certificate)


def check_placed(root, platform, certificate):
    pairs = [(platform / "out" / source, root / "out" / name) for source, name in PLATFORM_FILES]
    for source, name in PLATFORM_FOLDERS:
        folder = platform / "out" / source
        pairs += [(path, root / "out" / name / path.relative_to(folder)) for path in folder.rglob("*") if path.is_file()]
    for source, destination in pairs:
        if not destination.is_file() or destination.read_bytes() != source.read_bytes():
            sys.exit(f"cut-build: {destination} is not {source}")
    if certificate is not None:
        certificate_place = root / CERTIFICATE_PLACE
        if not certificate_place.is_file() or certificate_place.read_bytes() != certificate:
            sys.exit(f"cut-build: {certificate_place} is not the certificate given")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--platform-dir", type=Path, default=os.environ.get("PLATFORMDIR"))
    parser.add_argument("--certificate", type=Path)
    args = parser.parse_args()
    missing = [name for name in KITS if not os.environ.get(name)]
    if missing or args.platform_dir is None:
        parser.error("set " + ", ".join(missing or ["PLATFORMDIR or --platform-dir"]))
    platform = args.platform_dir.resolve()
    certificate = None
    if args.certificate is not None:
        certificate = args.certificate.read_bytes()
        # A certificate is a sequence that opens with a sequence; a file with
        # a private key in it opens with a version number.
        if certificate[:2] != b"0\x82" or certificate[4:5] != b"0":
            parser.error("--certificate is not a DER certificate")
        if b"rdc-winhid guest test" in certificate:
            parser.error("--certificate is the test certificate")
    env = dict(os.environ, PLATFORMDIR=str(platform), PYTHONDONTWRITEBYTECODE="1")
    python = [sys.executable, "-B"]

    def run(command, cwd=ROOT):
        print("== " + " ".join(map(str, command)), flush=True)
        if subprocess.call(command, cwd=cwd, env=env):
            sys.exit("cut-build: failed: " + " ".join(map(str, command)))

    def cmd(script, *extra, cwd=ROOT):
        run(["cmd.exe", "/c", script, *extra], cwd)

    # Never the certificate of an earlier run.
    certificate_place = ROOT / CERTIFICATE_PLACE
    if certificate_place.exists():
        certificate_place.unlink()

    run(["powershell", "-NoProfile", "-File", r"scripts\check-platform-pin.ps1", "-PlatformDir", str(platform)])
    run(python + [r"scripts\check_core.py"])
    cmd(r"src\host\9x\build.cmd", cwd=platform)
    cmd(r"src\host\9x\build-win.cmd", cwd=platform)
    cmd(r"src\host\nt\build.cmd", "all", cwd=platform)
    run(python + [r"src\host\nt\build_wdm.py", "plati2c", "both"], platform)
    for script in (r"src\vxd\build.cmd", r"src\vxd\build-win.cmd", r"src\vxd\pad95\build.cmd",
                   r"src\win32\build.cmd"):
        cmd(script)
    run(python + [r"src\win32\rdchmon\build.py"])
    run(python + [r"src\nt\build.py", "all", "-PlatformDir", str(platform)])
    run(python + [r"src\nt\build_wdm.py", "all", "both"])
    run(python + [r"src\wdm\build.py", "both"])
    run(python + [r"src\wdm\pad\build.py"])
    run(python + [r"src\wdm\pad\build.py", "legacy"])
    run(python + [r"src\wdm\usbpad\build.py"])
    run(python + [r"src\nt\setup\build.py"])
    run(python + [r"src\nt\setup\build64.py"])
    run(python + [r"src\win32\launch\build.py"])

    place(ROOT, platform, certificate)
    cmd(r"src\vxd\installer\build9x.cmd")
    # build9x must not have touched what was placed.
    check_placed(ROOT, platform, certificate)
    print("cut-build: done")


if __name__ == "__main__":
    main()
