# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the SETUP.EXE of the package's top folder and check what it needs.

The host test (--host-test) builds a copy that shows no box, asks for no
elevation and is told which system it runs on, and lets it start stand-in
programs in a folder of its own. It starts no Setup."""
import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = ROOT / "out/host/win32/launch"
LIBRARIES = ("kernel32", "user32")
SOURCES = ("launch.c", "pick.c", "../../nt/setup/setupargs.c")
TIMEOUT = 60


def load_script(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


SETUP = load_script("setup_build", ROOT / "src/nt/setup/build.py")
MANIFEST = load_script("setup_manifest", ROOT / "src/nt/setup/check_manifest.py")


def check_imports(image):
    """Both loaders' lists: NT 3.1's exports and the Windows 95 names."""
    monitor = load_script("rdchmon_build", ROOT / "src/win32/rdchmon/build.py")
    monitor.LIBRARIES = LIBRARIES
    monitor.check_imports(image)
    subprocess.run([sys.executable, "-B", ROOT / "src/vxd/installer/check-imports9x.py", image],
                   check=True)


def check_image(image):
    check_imports(image)
    MANIFEST.check_image(image)


class Kit:
    def __init__(self, out):
        self.out = out
        out.mkdir(parents=True, exist_ok=True)
        self.vc, self.common, self.env = SETUP.compiler_environment()
        self.env["TEMP"] = self.env["TMP"] = str(out)

    def run(self, *command, cwd=None):
        SETUP.invoke(list(command), cwd or self.out, self.env)

    def resource(self, name, manifest):
        rc = self.vc / "Bin/rc.exe"
        if not rc.is_file():
            rc = self.common / "rc.exe"
        resource = self.out / (name + ".res")
        script = self.out / (name + ".rc")
        script.write_text('1 24 "%s"\n1 ICON "%s"\n' % (
            manifest.as_posix(), (HERE.parent / "icons/setup.ico").as_posix()), encoding="ascii")
        self.run(rc, "/fo", resource, script)
        return resource

    def program(self, name, sources, entry, resource, options=()):
        """A windowed image with no C runtime, subsystem 3.10. Relocations
        stay, which Win32s needs to load it and say that it is not served."""
        objects = self.out / name
        objects.mkdir(exist_ok=True)
        self.run(self.vc / "Bin/cl.exe", "/nologo", "/c", "/O1", "/Gy", "/W3", "/WX", *options,
                 *sources, cwd=objects)
        image = self.out / (name + ".exe")
        self.run(self.vc / "Bin/link.exe", "/nologo", "/nodefaultlib", "/opt:ref", "/fixed:no",
                 "/entry:" + entry, "/subsystem:windows,3.10", "/out:" + str(image),
                 *(objects / (source.stem + ".obj") for source in sources), resource,
                 *(library + ".lib" for library in LIBRARIES))
        return image


def build(out):
    kit = Kit(out)
    manifest = HERE / "launch.manifest"
    MANIFEST.check_xml(manifest.read_bytes())
    image = kit.program("candidate", [HERE / name for name in SOURCES], "RdcLaunchEntry",
                        kit.resource("launch", manifest))
    check_image(image)
    image.replace(out / "SETUP.EXE")
    print("SETUP.EXE passed the NT 3.1 and Windows 95 import and manifest checks")


def surroundings(**more):
    """This environment without the file name the stand-in would write to."""
    kept = {name: value for name, value in os.environ.items() if name.upper() != "RDC_STANDIN_SEEN"}
    return dict(kept, **more)


def start(program, arguments, cwd, env):
    """The command line exactly as given, behind the quoted program."""
    return subprocess.run('"%s"%s' % (program, arguments), cwd=cwd, env=env, timeout=TIMEOUT,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          creationflags=subprocess.CREATE_NO_WINDOW)


def host_test(out):
    import ctypes
    # No error box for this process or what it starts.
    ctypes.windll.kernel32.SetErrorMode(0x8003)
    kit = Kit(out)

    unit = out / "tpick.exe"
    units = out / "unit"
    units.mkdir(exist_ok=True)
    kit.run(kit.vc / "Bin/cl.exe", "/nologo", "/W3", "/WX", HERE / "test/tpick.c", HERE / "pick.c",
            "/Fe" + str(unit), cwd=units)
    result = subprocess.run([unit], timeout=TIMEOUT, creationflags=subprocess.CREATE_NO_WINDOW,
                            stdout=subprocess.PIPE, text=True)
    print(result.stdout, end="")
    if result.returncode:
        raise ValueError("tpick failed")

    text = (HERE / "launch.manifest").read_text(encoding="ascii")
    if text.count('level="requireAdministrator"') != 1:
        raise ValueError("launch.manifest: expected one requested level")
    invoker = out / "invoker.manifest"
    invoker.write_text(text.replace('level="requireAdministrator"', 'level="asInvoker"'),
                       encoding="ascii")
    resource = kit.resource("invoker", invoker)
    launcher = kit.program("launch-test", [HERE / name for name in SOURCES], "RdcLaunchEntry",
                           resource, ("/DLAUNCH_TEST",))
    standin = kit.program("standin", [HERE / "test/standin.c"], "RdcStandinEntry", resource)

    package = out / "a package"
    if package.exists():
        shutil.rmtree(package)
    elsewhere = out / "elsewhere"
    elsewhere.mkdir(exist_ok=True)
    package.mkdir()
    shutil.copyfile(launcher, package / "SETUP.EXE")
    for folder in ("95", "98-me", "nt3-4", "nt-x86", "nt-x64"):
        (package / folder).mkdir()
        shutil.copyfile(standin, package / folder / "SETUP.EXE")
        if folder.startswith("nt"):
            shutil.copyfile(standin, package / folder / "RDCHCMD.EXE")

    failed = []

    def check(what, good):
        if not good:
            failed.append(what)
            print("FAIL " + what)

    def run(system, arguments, code=0):
        env = surroundings(RDC_LAUNCH_SYSTEM=system, RDC_STANDIN_EXIT=str(code))
        return start(package / "SETUP.EXE", arguments, elsewhere, env)

    def started(what, system, arguments, folder, program="SETUP.EXE", code=0):
        result = run(system, arguments, code)
        lines = result.stdout.decode("mbcs").split("\n")
        image = str(package / folder / program)
        check(what, result.returncode == code and not result.stderr and len(lines) == 4 and
              lines[0].lower() == image.lower() and lines[1].lower() == str(elsewhere).lower() and
              lines[2].lower() == ('"%s"%s' % (image, arguments)).lower() and
              lines[2].endswith(arguments))

    # platform major minor arch
    started("95", "1 4 0 0", "", "95")
    started("98", "1 4 10 0", " /usb", "98-me")
    started("9x takes /yes itself", "1 4 90 0", " /yes /nopause", "98-me")
    started("NT 3.1, quoting", "2 3 10 0", '  /serial=COM2  "/log" "a b\\c d.txt" ', "nt3-4",
            "RDCHCMD.EXE")
    started("2000", "2 5 0 0", "", "nt-x86")
    started("7 x64, /list in the window", "2 6 1 1", " /list", "nt-x64")
    started("7 x64, /list with /yes in the window", "2 6 1 1", " /list /yes", "nt-x64")
    started("7 x64, /list without a window", "2 6 1 1", " /list /nopause", "nt-x64", "RDCHCMD.EXE")
    started("7 x64 unattended", "2 6 1 1", " /unattended", "nt-x64", "RDCHCMD.EXE", 3)
    for code in (1, 2, 5, 259, 70000):
        started("exit code %d" % code, "2 5 1 0", "", "nt-x86", code=code)
    started("long command line", "2 5 1 0", " /x" + "y" * 20000, "nt-x86")
    # A line the Setup refuses is refused in its window, also with /yes.
    for system, folder in (("2 3 51 0", "nt3-4"), ("2 5 0 0", "nt-x86"), ("2 6 1 1", "nt-x64")):
        started("unknown switch with /yes, " + folder, system, " /yes /bogus", folder)
        started("switches that exclude each other, " + folder, system,
                " /yes /uninstall /upgrade", folder)

    # An empty program name stays one, which the Setup refuses.
    result = subprocess.run('"" /uninstall', executable=str(package / "SETUP.EXE"), cwd=elsewhere,
                            env=surroundings(RDC_LAUNCH_SYSTEM="2 5 0 0"), timeout=TIMEOUT,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    lines = result.stdout.decode("mbcs").split("\n")
    check("empty program name", result.returncode == 0 and len(lines) == 4 and
          lines[0].lower() == str(package / "nt-x86" / "SETUP.EXE").lower() and
          lines[2] == '"" /uninstall')

    # So is a name whose quote is left open.
    result = subprocess.run('"setup /uninstall', executable=str(package / "SETUP.EXE"), cwd=elsewhere,
                            env=surroundings(RDC_LAUNCH_SYSTEM="2 5 0 0"), timeout=TIMEOUT,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    lines = result.stdout.decode("mbcs").split("\n")
    check("program name with an open quote", len(lines) == 4 and lines[2] == '"setup /uninstall')

    # Every standard handle on NUL and no console to attach, as on Windows 2000.
    seen = out / "handles.txt"
    seen.unlink(missing_ok=True)
    subprocess.run([package / "SETUP.EXE", "/unattended"], cwd=elsewhere, timeout=TIMEOUT,
                   env=surroundings(RDC_LAUNCH_SYSTEM="2 5 0 0", RDC_LAUNCH_NO_ATTACH="1",
                            RDC_STANDIN_SEEN=str(seen)),
                   stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   creationflags=subprocess.CREATE_NO_WINDOW)
    check("output to NUL without a console to attach is handed on",
          seen.is_file() and seen.read_text(encoding="ascii") == "handed")

    # With the child's longer path the line passes the limit: it goes as it came.
    arguments = " /x" + "y" * (32760 - len(str(package / "SETUP.EXE")))
    result = run("2 5 1 0", arguments)
    lines = result.stdout.decode("mbcs").split("\n")
    check("longest command line", result.returncode == 0 and len(lines) == 4 and
          lines[2].lower() == ('"%s"%s' % (package / "SETUP.EXE", arguments)).lower())

    def refused(what, system, message):
        result = run(system, "")
        check(what, result.returncode == 1 and not result.stdout and
              result.stderr.decode("ascii") == message)

    unsupported = "RDC WinHID Setup does not support this version of Windows or this processor."
    missing = "A file of the package is missing. Extract the whole package again."
    started("8 x64", "2 6 2 1", "", "nt-x64")
    started("8.1 x86", "2 6 3 0", "", "nt-x86")
    started("10 and 11 x64", "2 10 0 1", "", "nt-x64")
    refused("10 on another processor", "2 10 0 2", unsupported)
    refused("Win32s", "0 3 10 0", unsupported)
    (package / "nt-x86/SETUP.EXE").unlink()
    refused("missing program", "2 5 0 0", missing)
    shutil.rmtree(package / "nt3-4")
    refused("missing folder", "2 4 0 0", missing)
    # Held open with no sharing: Windows cannot start it, and shows no box.
    create = ctypes.windll.kernel32.CreateFileW
    create.restype = ctypes.c_void_p
    held = create(str(package / "95/SETUP.EXE"), 0x80000000, 0, None, 3, 0, None)
    try:
        refused("a file that does not start", "1 4 0 0",
                "Setup could not be started. Windows error 32.")
    finally:
        ctypes.windll.kernel32.CloseHandle(ctypes.c_void_p(held))

    # A folder the ANSI code page cannot hold, unless that page is UTF-8.
    if ctypes.windll.kernel32.GetACP() != 65001:
        # Georgian letters: in no ANSI code page.
        foreign = out / "a package \u10d0\u10d1"
        if foreign.exists():
            shutil.rmtree(foreign)
        (foreign / "nt-x86").mkdir(parents=True)
        shutil.copyfile(launcher, foreign / "SETUP.EXE")
        shutil.copyfile(standin, foreign / "nt-x86/SETUP.EXE")
        result = start(foreign / "SETUP.EXE", "", elsewhere,
                       surroundings(RDC_LAUNCH_SYSTEM="2 5 0 0"))
        check("a folder outside the code page", result.returncode == 1 and not result.stdout and
              result.stderr == b"Setup could not be started. Windows error 1113.")

    # The shipped source without the test's switch: what it asks Windows.
    build(out / "shipped")
    if failed:
        raise ValueError("%d launch checks failed" % len(failed))
    print("PASS launch host test")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--host-test", action="store_true")
    mode.add_argument("--check-image", type=Path, metavar="PE")
    parser.add_argument("--out", type=Path, metavar="DIR")
    args = parser.parse_args()
    try:
        if args.check_image:
            check_image(args.check_image)
        elif args.host_test:
            host_test((args.out or OUT / "test").resolve())
        else:
            build((args.out or OUT).resolve())
    except (OSError, ValueError, struct.error, subprocess.SubprocessError) as error:
        sys.exit(str(error))


if __name__ == "__main__":
    main()
