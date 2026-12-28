# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and check RDCH64.EXE, the native worker of the nt-x64 Setup entry.

build.py calls build() with its own module after the 32-bit entries. The
worker is the same Setup core compiled for AMD64 with the WinDDK 7.1
compiler, SETUP_NATIVE_WORKER set, and the worker end of the session."""
import os
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
IMAGE = "RDCH64.EXE"
MACHINE = 0x8664
WORKER_SOURCES = ("rdch64main.c",)
IMPORTS = HERE / "x64-imports.allow"
# Windows Server 2003 and XP x64, the first system of the family.
OS_FLOOR = (5, 2)
# /GS- keeps the image free of the compiler's startup code. The pointer
# truncation warnings are errors through /WX.
COMPILE_OPTIONS = ("/nologo", "/c", "/O1", "/Gy", "/GS-", "/W3", "/WX", "/D_AMD64_", "/DWIN64", "/D_WIN64",
                   "/DWINVER=0x0502", "/D_WIN32_WINNT=0x0502",
                   "/DFAMILY=SETUP_NT_X64", "/DSETUP_NATIVE_WORKER=1", "/DSETUP_INF_ENGINE",
                   "/DSETUPWIZ_RAISE_BOXES")


def compiler_environment():
    kit = Path(os.environ.get("WINDDK71DIR") or ROOT / "tools/WinDDK71").resolve()
    bin_dir = kit / "bin/x86/amd64"
    if not (bin_dir / "cl.exe").is_file():
        raise ValueError("Set WINDDK71DIR to the WinDDK 7.1 kit: %s needs its amd64 compiler" % IMAGE)
    env = dict(os.environ)
    env["INCLUDE"] = os.pathsep.join(str(kit / "inc" / name) for name in ("api", "crt", "ddk"))
    env["LIB"] = str(kit / "lib/wnet/amd64")
    env["PATH"] = os.pathsep.join([str(bin_dir), str(kit / "bin/x86"), env.get("PATH", "")])
    for option in ("CL", "_CL_", "LINK", "_LINK_"):
        env.pop(option, None)
    return kit, bin_dir, env


def is_worker(image):
    """Whether a PE file is for AMD64, so that it is checked here."""
    data = image.read_bytes()
    if data[:2] != b"MZ" or len(data) < 64:
        raise ValueError("expected a PE image")
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    return data[pe:pe + 4] == b"PE\0\0" and struct.unpack_from("<H", data, pe + 4)[0] == MACHINE


def allowed_imports(path):
    rows = [line.split() for line in path.read_text(encoding="ascii").splitlines()
            if line.strip() and not line.startswith("#")]
    if any(len(row) != 2 for row in rows):
        raise ValueError("%s: expected DLL and name rows" % path.name)
    names = {(dll.lower(), name) for dll, name in rows}
    if len(names) != len(rows):
        raise ValueError("%s: duplicate row" % path.name)
    return names


def check_image(image, common, allow=IMPORTS):
    """PE32+ header, stack and static imports. common is build.py."""
    data = image.read_bytes()
    u16 = lambda at: struct.unpack_from("<H", data, at)[0]
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    optional = pe + 24
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0" or u16(pe + 4) != MACHINE:
        raise ValueError("expected an AMD64 PE image")
    if u16(optional) != 0x20b:
        raise ValueError("expected a PE32+ optional header")
    if u16(pe + 22) & 0x2002 != 2:
        raise ValueError("expected an executable image, not a DLL")
    if u16(optional + 68) != 3:
        raise ValueError("expected the console subsystem")
    for name, at in (("operating system", optional + 40), ("subsystem", optional + 48)):
        if struct.unpack_from("<HH", data, at) != OS_FLOOR:
            raise ValueError("expected %s version %d.%02d" % ((name,) + OS_FLOOR))
    reserve, commit = struct.unpack_from("<QQ", data, optional + 72)
    if (reserve, commit) != (common.STACK_RESERVE, common.STACK_COMMIT):
        raise ValueError("expected stack reserve/commit %d/%d, found %d/%d"
                         % (common.STACK_RESERVE, common.STACK_COMMIT, reserve, commit))
    reader = common.load_script("wdm_check_imports", ROOT / "src/wdm/check_imports.py")
    found = set(reader.pe_imports(image, MACHINE))
    listed = allowed_imports(allow)
    errors = ["%s!%s is absent from %s" % (dll, name, allow.name)
              for dll, name in sorted(found - listed)]
    errors += ["%s: unused import %s!%s" % (allow.name, dll, name)
               for dll, name in sorted(listed - found)]
    if errors:
        raise ValueError("\n".join(errors))


def build(directory, manifest, common):
    kit, bin_dir, env = compiler_environment()
    objects = directory / "x64"
    objects.mkdir(parents=True, exist_ok=True)
    env["TEMP"] = env["TMP"] = env["TMPDIR"] = str(objects)
    source = HERE / "setup64.manifest"
    manifest.check_xml(source.read_bytes())
    if b'processorArchitecture="amd64"' not in source.read_bytes():
        raise ValueError("expected an amd64 worker manifest")

    compile_args = [bin_dir / "cl.exe", *COMPILE_OPTIONS, "/Gs%d" % common.STACK_COMMIT,
                    *("/I" + str(path) for path in common.INCLUDES)]
    # The build ID the log names.
    common.subprocess.run([common.sys.executable, "-B", str(ROOT / "scripts" / "gen-build-id.py"),
                           str(objects / "buildid.h")], check=True)
    compile_args += ["/I" + str(objects), "/DRDCH_LOG_BUILD"]
    # The structure layouts against the kit's own headers.
    common.invoke([*compile_args, HERE / "test/tx64_layout.c"], objects, env)
    sources = [HERE / name for name in common.SOURCES + WORKER_SOURCES if name != "calkeep.c"] + list(common.CALIBRATION)
    common.invoke([*compile_args, *sources], objects, env)
    resource = objects / "setup.res"
    common.invoke([kit / "bin/x86/rc.exe", "/dSETUP_NATIVE_WORKER", "/fo", resource,
                   HERE / "setup.rc"], HERE, env)
    # Only the compiler's own helpers, with no startup code. They are
    # copied out of the static library so that nothing else can come in.
    library = kit / "lib/Crt/amd64/libcmt.lib"
    listing = common.capture([bin_dir / "link.exe", "/lib", "/nologo", "/list", library], objects, env)
    helpers = []
    for name in HELPERS:
        members = [line.strip() for line in listing.splitlines()
                   if line.strip().replace("/", "\\").lower().endswith("\\" + name)]
        if len(members) != 1:
            raise ValueError("expected one %s in %s" % (name, library))
        common.invoke([bin_dir / "link.exe", "/lib", "/nologo", "/extract:" + members[0],
                       "/out:" + str(objects / name), library], objects, env)
        helpers.append(name)
    candidate = objects / "worker-link.exe"
    common.invoke([bin_dir / "link.exe", "/nologo", "/nodefaultlib", "/opt:ref", "/machine:amd64",
                   "/entry:RdcSetupEntry", "/subsystem:console,%d.%02d" % OS_FLOOR,
                   "/osversion:%d.%02d" % OS_FLOOR,
                   "/stack:%d,%d" % (common.STACK_RESERVE, common.STACK_COMMIT),
                   "/out:" + str(candidate), *helpers,
                   *(path.with_suffix(".obj").name for path in sources), resource,
                   *(name + ".lib" for name in common.LIBRARIES)], objects, env)
    check_image(candidate, common)
    manifest.check_image(candidate)
    candidate.replace(directory / IMAGE)
    print("%s/%s passed the AMD64 image, import and manifest checks" % (directory.name, IMAGE))


HELPERS = ("chkstk.obj", "memset.obj", "memcpy.obj")
