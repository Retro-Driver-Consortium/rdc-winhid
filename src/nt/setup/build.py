# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the NT Setup entries and check their API floor."""
import argparse
import importlib.util
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
from types import SimpleNamespace
from xml.etree.ElementTree import ParseError

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = ROOT / "out/host/nt/setup"
MONITOR = ROOT / "src/win32/rdchmon"
FAMILIES = {"nt3-4": "SETUP_NT34", "nt-x86": "SETUP_NT_X86", "nt-x64": "SETUP_NT_X64"}
SOURCES = (
    "setupplan.c", "setupapply.c", "realsys.c", "setupreal.c", "portreg.c",
    "portscm.c", "portfile.c", "portshell.c", "portrestart.c", "portboot.c", "porthost.c",
    "setupfacts.c",
    "portinf_api.c", "portinf_logic.c", "portinf_select.c", "portinf_trust.c", "infsetup.c",
    "setupargs.c", "setupui.c", "setupmain.c", "calrecord.c", "setupcal.c", "calmigrate.c",
    "setupx64.c", "calkeep.c", "setuplog.c", "portdir.c", "setupview.c", "setupearly.c", "progdde.c",
)
WIN32 = ROOT / "src/win32"
STORE = ROOT / "src/core/store"
CALIBRATION = (
    *(WIN32 / "calcli" / (name + ".c") for name in ("calflow", "calstore", "calserialreg")),
    *(WIN32 / "store" / (name + ".c") for name in ("winfile", "winreg", "winapi_real")),
    WIN32 / "rdchmon/serialwire.c",
    *(WIN32 / "setupwiz" / (name + ".c") for name in ("wizwin", "wizpage", "wiztext", "wizart", "wizbrowse")),
    WIN32 / "ui" / "uikit.c",
    ROOT / "src/core/calib/calib.c",
    ROOT / "src/core/diag/rdchdiag.c",
    *(STORE / (name + ".c") for name in ("rdchcrc", "rdchbind", "receipt",
                                        "storereg", "inifmt", "recover", "storeio")),
)
INCLUDES = (ROOT / "src/include", STORE, ROOT / "src/core/status", ROOT / "src/core/calib",
            ROOT / "src/core/diag", WIN32 / "store")
RESOURCES = ("setup.rc", "setup.manifest")
LIBRARIES = ("kernel32", "user32", "gdi32", "advapi32")
ENTRIES = (("SETUP.EXE", "windows", 2), ("RDCHCMD.EXE", "console", 3))
STACK_RESERVE = 1024 * 1024
STACK_COMMIT = 4096
COMPILE_OPTIONS = ("/nologo", "/c", "/O1", "/Gy", "/W3", "/WX", "/Gs%d" % STACK_COMMIT)
GATES = {
    "OS_NT31": (3, 10), "OS_NT35": (3, 50), "OS_NT351": (3, 51),
    "OS_NT40": (4, 0), "OS_OTHER": (5, 0),
}
# Match the resolver identifier only in code. Preserve literals for the
# argument match and skip comments between tokens.
C_TOKENS = re.compile(
    r'/\*[\s\S]*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\''
    r'|[A-Za-z_][A-Za-z_0-9]*|[^\s]'
)
CALL = re.compile(r'\( "([A-Za-z0-9_.]+)" , "([A-Za-z_][A-Za-z_0-9]*)" , (\w+) \)')


def load_script(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    # These checks also run from read-only checkouts.
    saved = sys.dont_write_bytecode
    sys.dont_write_bytecode = True
    try:
        spec.loader.exec_module(module)
    finally:
        sys.dont_write_bytecode = saved
    return module


class ConsoleImports:
    def __init__(self, data, offset):
        self.data = data[:offset] + b"\x02" + data[offset + 1:]

    def read_bytes(self):
        return self.data


def check_imports(image, subsystem=None):
    monitor = load_script("rdchmon_build", MONITOR / "build.py")
    monitor.LIBRARIES = LIBRARIES
    if subsystem is None:
        subsystem = 3 if image.name.upper() == "RDCHCMD.EXE" else 2
    data = image.read_bytes()
    optional = struct.unpack_from("<I", data, 0x3c)[0] + 24
    if subsystem == 3:
        offset = optional + 68
        if struct.unpack_from("<H", data, offset)[0] != 3:
            raise ValueError("expected console subsystem 3.10")
        # Reuse the monitor's PE, version and import checks on the
        # validated console image with its Windows subsystem check adapted.
        image = ConsoleImports(data, offset)
    monitor.check_imports(image)
    reserve, commit = struct.unpack_from("<II", data, optional + 72)
    if (reserve, commit) != (STACK_RESERVE, STACK_COMMIT):
        raise ValueError("expected stack reserve/commit %d/%d, found %d/%d"
                         % (STACK_RESERVE, STACK_COMMIT, reserve, commit))


def runtime_calls(source):
    tokens = [token for token in C_TOKENS.finditer(source)
              if not token.group().startswith(("/*", "//"))]
    for index, token in enumerate(tokens):
        if token.group() != "real_resolve":
            continue
        following = [item.group() for item in tokens[index + 1:index + 8]]
        if following[:4] == ["(", "const", "char", "*"]:
            continue
        line = source.count("\n", 0, token.start()) + 1
        call = CALL.fullmatch(" ".join(following))
        if not call:
            raise ValueError("line %d: real_resolve requires literal DLL, name and OS gate" % line)
        dll, name, gate = call.groups()
        yield line, dll.lower(), name, gate


def check_runtime(directory=HERE):
    allowed = {}
    policy = directory / "runtime-names.txt"
    for line, row in enumerate(policy.read_text(encoding="ascii").splitlines(), 1):
        row = row.strip()
        if not row or row.startswith("#"):
            continue
        fields = row.split(None, 3)
        if len(fields) != 4 or fields[2] not in GATES:
            raise ValueError("%s:%d: expected DLL, name, OS gate and rationale" % (policy, line))
        dll, name, gate, _ = fields
        key = dll.lower(), name
        if key in allowed:
            raise ValueError("%s:%d: duplicate runtime name %s!%s" % (policy, line, *key))
        allowed[key] = gate

    errors = []
    used = set()
    for path in sorted(directory.glob("*.c")):
        try:
            for line, dll, name, gate in runtime_calls(path.read_text(encoding="ascii")):
                key = dll, name
                used.add(key)
                minimum = allowed.get(key)
                if minimum is None:
                    problem = "unlisted runtime name %s!%s" % (dll, name)
                elif gate not in GATES or GATES[gate] < GATES[minimum]:
                    problem = "%s!%s gate %s requires %s or later" % (dll, name, gate, minimum)
                else:
                    continue
                errors.append("%s:%d: %s" % (path.name, line, problem))
        except ValueError as error:
            errors.append("%s: %s" % (path.name, error))
    for dll, name in sorted(allowed.keys() - used):
        errors.append("%s: unused runtime name %s!%s" % (policy, dll, name))
    if errors:
        raise ValueError("\n".join(errors))


def invoke(command, directory, env):
    flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    result = subprocess.run(command, cwd=directory, env=env, creationflags=flags,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                            errors="replace")
    if result.stdout:
        print(result.stdout, end="", flush=True)
    if result.returncode:
        raise ValueError("%s exited with status %d" % (Path(command[0]).name, result.returncode))


def capture(command, directory, env):
    flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    return subprocess.run(command, cwd=directory, env=env, creationflags=flags, check=True,
                          stdout=subprocess.PIPE, text=True, errors="replace").stdout


def compiler_environment():
    kit = Path(os.environ.get("MSVC6DIR") or ROOT / "tools/msvc600").resolve()
    vc = kit / "VC98"
    bin_dir = vc / "Bin"
    common = kit / "Common/MSDev98/Bin"
    env = dict(os.environ, INCLUDE=str(vc / "Include"), LIB=str(vc / "Lib"))
    env["PATH"] = os.pathsep.join([str(bin_dir), str(common), env.get("PATH", "")])
    for option in ("CL", "_CL_", "LINK", "_LINK_"):
        env.pop(option, None)
    return vc, common, env


def build(out, partial, manifest):
    files = {path.name: path for path in HERE.glob("*") if path.is_file()}
    missing = [name for name in SOURCES + RESOURCES if name not in files]
    if missing and not partial:
        raise ValueError("missing Setup inputs: " + ", ".join(missing))
    if missing:
        print("Partial Setup build, compiling available sources: missing " + ", ".join(missing))
    if "setup.manifest" in files:
        manifest.check_xml(files["setup.manifest"].read_bytes())

    vc, common, env = compiler_environment()
    bin_dir = vc / "Bin"
    rc = bin_dir / "rc.exe"
    if not rc.is_file():
        rc = common / "rc.exe"

    sources = [files[name] for name in SOURCES if name in files] + list(CALIBRATION)
    for tag, family in FAMILIES.items():
        directory = out / tag
        directory.mkdir(parents=True, exist_ok=True)
        env["TEMP"] = env["TMP"] = env["TMPDIR"] = str(directory)
        compile_args = [bin_dir / "cl.exe", *COMPILE_OPTIONS,
                        *("/I" + str(path) for path in INCLUDES),
                        "/DFAMILY=" + family]
        # The build ID the log names.
        subprocess.run([sys.executable, "-B", str(ROOT / "scripts" / "gen-build-id.py"),
                        str(directory / "buildid.h")], check=True)
        compile_args += ["/I" + str(directory), "/DRDCH_LOG_BUILD"]
        built = sources
        if family != "SETUP_NT34":
            # The other two install through INF files and keep their images unchanged.
            compile_args.append("/DSETUP_INF_ENGINE")
            built = [path for path in sources if path.name != "calkeep.c"]
        shared = [path for path in built if path.name != "setupmain.c"]
        invoke([*compile_args, *built],
               directory, env)
        if partial:
            continue
        resource = directory / "setup.res"
        invoke([rc, "/i", ROOT / "src/include", "/fo", resource, files["setup.rc"]], HERE, env)
        # Link only the compiler's x86 stack probe helper, with no CRT startup.
        probe = directory / "chkstk.obj"
        invoke([bin_dir / "lib.exe", "/nologo", r"/extract:build\intel\st_obj\chkstk.obj",
                "/out:" + str(probe), vc / "Lib/LIBC.LIB"], directory, env)
        invoke([*compile_args, "/DSETUP_CONSOLE=1", "/Fosetupcmd.obj", files["setupmain.c"]],
               directory, env)
        for name, route, subsystem in ENTRIES:
            entry = "setupcmd.obj" if subsystem == 3 else "setupmain.obj"
            candidate = directory / (route + "-link.exe")
            invoke([bin_dir / "link.exe", "/nologo", "/nodefaultlib", "/opt:ref", "/entry:RdcSetupEntry",
                    "/subsystem:" + route + ",3.10",
                    "/stack:%d,%d" % (STACK_RESERVE, STACK_COMMIT),
                    "/out:" + str(candidate), entry, probe,
                    *(path.with_suffix(".obj").name for path in shared), resource,
                    *(name + ".lib" for name in LIBRARIES)], directory, env)
            check_imports(candidate, subsystem)
            manifest.check_image(candidate)
            candidate.replace(directory / name)
            print("%s/%s passed the NT 3.1 import and manifest checks" % (tag, name))
        if family == "SETUP_NT_X64":
            native_worker().build(directory, manifest, SimpleNamespace(**globals()))


def native_worker():
    return load_script("setup_build64", HERE / "build64.py")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check-sources", action="store_true")
    mode.add_argument("--check-image", type=Path, action="append", metavar="PE")
    mode.add_argument("--partial", action="store_true", help="compile available inputs without linking")
    parser.add_argument("--out", type=Path, default=OUT, metavar="DIR")
    args = parser.parse_args()
    manifest = load_script("setup_manifest", HERE / "check_manifest.py")
    try:
        subprocess.run([sys.executable, "-B", str(HERE / "gen_padids.py"), "--check"], check=True)
        check_runtime()
        if args.check_image:
            for image in args.check_image:
                worker = native_worker()
                if worker.is_worker(image):
                    worker.check_image(image, SimpleNamespace(**globals()))
                    manifest.check_image(image)
                    print("%s passed the AMD64 image, import and manifest checks" % image)
                    continue
                check_imports(image)
                manifest.check_image(image)
                print("%s passed the NT 3.1 import and manifest checks" % image)
        elif args.check_sources:
            source = HERE / "setup.manifest"
            if source.is_file():
                manifest.check_xml(source.read_bytes())
            print("Setup source checks passed")
        else:
            build(args.out.resolve(), args.partial, manifest)
    except (OSError, ValueError, ParseError, struct.error, subprocess.SubprocessError) as error:
        sys.exit(str(error))


if __name__ == "__main__":
    main()
