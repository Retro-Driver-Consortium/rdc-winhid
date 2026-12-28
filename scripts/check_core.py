# SPDX-License-Identifier: GPL-2.0-or-later
"""Check that the units of src/core a host outside Windows is to compile stay fit for it.

    python scripts/check_core.py [--root DIR] [--no-self-test] [--no-example] [--report]

WATCOM and MSVC6DIR name the kits, else tools/watcom and tools/msvc600.

Every .c file under src/core outside a test folder (and src/core/host) belongs to one set of SETS or
is listed in ELSEWHERE with its reason. Each unit of a set must
  - compile by itself with Open Watcom wcc386 (32-bit flat) and with the NT
    compiler (the watcom set with wcc386 alone), without warnings (the NT
    compiler's C4761 excepted);
  - include nothing but files of src/core, src/include, the headers NEUTRAL lists
    and the compiler headers STD lists;
  - use no floating point;
  - and, the units of a set taken together, call nothing outside the set but the
    names the set's host interface lists.
The check then plants one fault for each of these rules and requires each to be
caught, and builds and runs the example host src/core/test/hostex.c.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]

# Headers of the compiler itself that a unit may include (and what they include).
STD = {"limits.h", "stddef.h", "stdarg.h", "string.h", "_comdecl.h", "_comsnts.h", "_preincl.h", "_cdefs.h"}
# Headers outside src/core and src/include that a unit needs today. They hold no
# operating system declaration. Moving them into src/core is a later step.
NEUTRAL = {"src/dos/core/usb.h", "src/nt/usbinput.h", "src/nt/rdchsetrd.h"}

# Compiler helpers (not the host's): string primitives, and what either compiler
# calls for them.
HELPERS = {"memset", "memcpy", "memcmp", "memmove", "strlen", "strcmp", "strncmp", "strcpy"}

# Sets: units (globs under the root), defines, extra include folders, host interface.
SETS = {
    # Built as it is, with no host header at all. Every unit not named elsewhere.
    "portable": {"units": None, "defines": [], "include": [], "host": set()},
    # The PS/2 pads and the gesture engine as a DOS core takes them.
    "dos-ps2": {
        "units": ["src/core/ps2/*.c", "src/core/ps2/dos9x/kbc.c", "src/core/ps2/dos9x/ps2tp.c",
                  "src/core/engine/dos9x/ptp.c",
                  # the SMBus pass-through to a pad's stick, which runs the TrackPoint unit
                  "src/core/smbus/rmif*.c", "src/core/smbus/dos9x/smbf*.c"],
        "defines": ["PS2_DOS9X", "RDCH_DOS_RESIDENT", "WH_PS2_HOST_SEND_ONCE"] + ["PS2_FAM_%s=1" % f for f in (
            "ALPS_V1", "ALPS_V3_V5", "ALPS_V4", "ALPS_V6", "ALPS_V7", "ALPS_V8", "SYN_OLD", "ELAN_V1",
            "FOCALTECH", "CYPRESS", "SENTELIC", "LIFEBOOK", "BYD", "VMMOUSE")],
        "include": ["src/core/host", "src/dos/core"],
        "host": {"ksnprintf", "strlcpy", "plat_ms", "plat_udelay", "plat_mouse", "irq_save",
                 "irq_restore", "inb", "outb", "kbc_aux_frame_pending", "dos_aux_drop_frame"},
    },
    # Host calls written in Watcom's inline assembly, for a flat Watcom host: the NT
    # build has its own.
    "watcom": {
        "units": ["src/core/ps2/dos9x/vmw*.c"],
        "defines": [],
        "include": [],
        "host": set(),
        "compilers": ("wcc386",),
    },
    # USB precision touch pads: descriptor in, pointer reports out.
    "usbpad": {
        "units": ["src/core/usbpad/*.c", "src/core/engine/nt/ptp.c", "src/core/hid/nt/hidparse.c",
                  "src/core/hid/hidwalk.c", "src/core/hid/hidkeyboard.c", "src/core/touch/apple/*.c"],
        "defines": ["USB_HARNESS", "RDC_WDM_PINCH"],
        "include": ["src/core/host", "src/nt", "src/core/engine/nt", "src/core/hid/nt"],
        "host": {"OsTimeMs", "OsGetConfig", "OsLock", "OsUnlock", "RdcGetConfig", "UsbMemSet",
                 "UsbMemCpy", "UsbLog"},
    },
    # USB game pads: the pad table, the start sequences, packet decoding and the HID report
    # made of them. These still lie beside the driver, outside src/core, and are held to the
    # same rules so that a host can take them as they are.
    "gamepad": {
        "units": ["src/wdm/pad/rdcup" + u + ".c" for u in
                  ("dcf", "ddt", "dgi", "did", "dxu", "ds3", "dns", "drp", "brc")],
        "defines": [],
        "include": ["src/wdm/pad"],
        "headers": ["src/wdm/pad/rdcupdco.h", "src/wdm/pad/rdcupbr.h"],
        "host": set(),
    },
}

# Not for a host outside Windows today, each with why.
ELSEWHERE = {
    "src/core/wheel/rdchwheel.c": "Windows only: a kernel filter (wdm.h)",
    "src/core/platgen/platgen.c": "Windows only: a Win32 program's part (winapi.h)",
    "src/core/hid/nt/hidin.c": "Windows only: NT kernel delivery of HID reports",
    "src/core/i2chid/nt/i2chid.c": "Windows only: NT kernel I2C HID function driver",
    "src/core/smbus/nt/smbtp.c": "Windows only: NT kernel SMBus pad driver",
    "src/core/smbus/nt/smbus.c": "Windows only: NT kernel SMBus host and PCI code",
    "src/core/smbus/nt/smbtpdec.c": "not yet: decoders tied to the NT driver's smbtp.h",
    "src/core/ps2/dos9x/ps2.c": "Windows only: the 3.x and 9x VxD host of the PS/2 pads (vxd.h)",
    "src/core/smbus/dos9x/smbtp.c": "not yet: needs the platform's PCI and SMBus headers",
    "src/core/i2chid/dos9x/i2c.c": "not yet: needs the platform's I2C interface and VxD headers",
}


class Kits:
    def __init__(self, root):
        self.watcom = Path(os.environ.get("WATCOM") or root / "tools" / "watcom")
        self.msvc = Path(os.environ.get("MSVC6DIR") or root / "tools" / "msvc600")
        self.wcc = self.watcom / "binnt64" / "wcc386.exe"
        if not self.wcc.is_file():
            self.wcc = self.watcom / "binnt" / "wcc386.exe"
        vc = self.msvc / "VC98" if (self.msvc / "VC98").is_dir() else self.msvc
        self.cl = next((p for p in (vc / "Bin" / "cl.exe", vc / "bin" / "cl.exe") if p.is_file()), vc / "Bin" / "cl.exe")
        self.clinc = vc / "Include"
        missing = [str(p) for p in (self.wcc, self.cl) if not p.is_file()]
        if missing:
            sys.exit("check_core: compiler not found (set WATCOM and MSVC6DIR): " + ", ".join(missing))
        self.env_wcc = dict(os.environ, WATCOM=str(self.watcom), INCLUDE=str(self.watcom / "h"))
        common = [vc.parent / "Common" / "MSDev98" / "Bin", vc / "Bin"]
        self.env_cl = dict(os.environ, INCLUDE=str(self.clinc), CL="",
                           PATH=os.pathsep.join([str(p) for p in common] + [os.environ.get("PATH", "")]))


def omf_names(data):
    """Undefined and public names of an OMF object."""
    ext, pub, i = [], [], 0

    def index(b, j):
        return (j + 2, ((b[j] & 0x7F) << 8) | b[j + 1]) if b[j] & 0x80 else (j + 1, b[j])

    while i < len(data):
        kind, size = data[i], data[i + 1] | data[i + 2] << 8
        body = data[i + 3:i + 3 + size - 1]
        i += 3 + size
        if kind == 0xBC:        # CEXTDEF: the names are in LNAMES; no unit should need one
            ext.append("__communal_external")
        if kind == 0x8C:
            j = 0
            while j < len(body):
                n = body[j]
                ext.append(body[j + 1:j + 1 + n].decode("latin-1"))
                j, _ = index(body, j + 1 + n)
        elif kind in (0x90, 0x91):
            j, group = index(body, 0)
            j, segment = index(body, j)
            if not group and not segment:
                j += 2
            while j < len(body):
                n = body[j]
                pub.append(body[j + 1:j + 1 + n].decode("latin-1"))
                j += 1 + n + (4 if kind == 0x91 else 2)
                j, _ = index(body, j)
        elif kind == 0xB0:      # COMDEF: communal variables count as defined
            j = 0
            while j < len(body):
                n = body[j]
                pub.append(body[j + 1:j + 1 + n].decode("latin-1"))
                j += 1 + n
                j, _ = index(body, j)
                dtype = body[j]
                j += 1
                for _ in range(2 if dtype == 0x61 else 1):
                    v = body[j]
                    j += {0x81: 3, 0x84: 4, 0x88: 5}.get(v, 1)
    return ext, pub


def coff_names(data):
    """Undefined and public names of a COFF object."""
    _, _, _, table, count, _, _ = struct.unpack_from("<HHIIIHH", data, 0)
    strings = table + 18 * count
    ext, pub, i = [], [], 0
    while i < count:
        entry = data[table + 18 * i:table + 18 * i + 18]
        raw, value, section, _, storage, aux = struct.unpack("<8sIhHBB", entry)
        if raw[:4] == b"\0\0\0\0":
            at = strings + struct.unpack("<I", raw[4:])[0]
            name = data[at:data.index(b"\0", at)]
        else:
            name = raw.rstrip(b"\0")
        if storage == 2:
            (ext if section == 0 and value == 0 else pub).append(name.decode("latin-1"))
        elif storage == 105:    # a weak external is a reference too
            ext.append(name.decode("latin-1"))
        i += 1 + aux
    return ext, pub


# Listed host names that are variables, not functions.
HOST_DATA = {"kbc_aux_frame_pending"}


def plain(name, compiler):
    """A symbol as C wrote it: without what the compiler's calling convention adds."""
    if name.startswith("__"):
        return name
    if compiler == "cl":
        # a stdcall or fastcall name keeps its "@bytes", so it matches no listed call
        return name[1:] if name.startswith("_") else name
    if name.endswith("_"):          # register call
        return name[:-1]
    # "_name" is data, or a cdecl call, which a host declaring the call as listed does not give
    return name[1:] if name.startswith("_") and name[1:] in HOST_DATA else name


def strip_comments(text):
    text = text.replace("\\\n", "")    # the compiler joins these lines before it reads a token
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', " ", text, flags=re.S)


# The type names and the constants: a folded expression leaves no symbol behind.
FLOATING = r"\b(float|double)\b|(?<![\w.])(\d+\.\d*|\.\d+|\d+[eE][+-]?\d+)"


def include_dirs(root, spec):
    found = sorted({p.parent for p in (root / "src/core").rglob("*.h")
                    if "test" not in p.parts and not p.relative_to(root).as_posix().startswith("src/core/host/")
                    and not {"nt", "dos9x"} & set(p.relative_to(root).parts)})
    return [root / d for d in spec["include"]] + found + [root / "src/include"]


def under(path, folder):
    try:
        return path.relative_to(folder).as_posix()
    except ValueError:
        return None


def run(command, env, cwd):
    return subprocess.run(command, env=env, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          encoding="latin-1", errors="replace")


def compile_unit(kits, root, compiler, spec, unit, work):
    """Compiles one unit. Returns (errors, undefined names, public names, object)."""
    incs = include_dirs(root, spec)
    stem = unit.relative_to(root).as_posix().replace("/", "-")[:-2]
    obj = work / (stem + "-" + compiler + ".obj")
    if compiler == "wcc386":
        base = [str(kits.wcc), "-q", "-bt=windows", "-mf", "-s", "-zl", "-ox", "-we", "-wx", "-zp4", "-ei",
                "-zm", "-zq"]
        base += ["-D" + d for d in spec["defines"]] + ["-i=" + str(i) for i in incs]
        env = kits.env_wcc
        build = base + ["-fo=" + str(obj), str(unit)]
        pre = base + ["-pl", str(unit)]
    else:
        base = [str(kits.cl), "/nologo", "/TC"]
        base += ["/D" + d for d in spec["defines"]] + ["/I" + str(i) for i in incs]
        env = kits.env_cl
        build = base + ["/c", "/W3", "/Zl", "/O1", "/GF", "/Gy", "/Fo" + str(obj), str(unit)]
        pre = base + ["/E", str(unit)]
    where = unit.relative_to(root).as_posix() + " (" + compiler + ")"
    done = run(build, env, work)
    # C4761 (a wider argument narrowed to the parameter's type) is the one warning let pass
    warned = [w for w in re.findall(r"warning C(\d+)", done.stdout) if w != "4761"]
    if done.returncode or warned or not obj.is_file():
        first = [line for line in done.stdout.splitlines() if re.search(r"rror|arning", line)]
        return ["compile: " + where + ": " + (first[0] if first else done.stdout.strip()[:300])], [], [], None
    errors = []
    listed = run(pre, env, work)
    if listed.returncode:
        errors.append("include: " + where + ": the preprocessor failed")
    seen = set(re.findall(r'^#line\s+\d+\s+"((?:[^"\\\n]|\\.)*)"', listed.stdout, flags=re.M))
    if not seen:
        errors.append("include: " + where + ": the preprocessor named no file")
    real_root = root.resolve()
    compiler_headers = (kits.watcom / "h" if compiler == "wcc386" else kits.clinc).resolve()
    for name in seen:
        path = Path(name.replace("\\\\", "\\"))
        path = (path if path.is_absolute() else work / path).resolve()
        inside = under(path, real_root)
        if inside is not None and re.search(FLOATING,
                                            strip_comments(path.read_text(encoding="latin-1"))):
            errors.append("float: " + where + ": " + inside + " uses floating point")
        if inside is None:
            if path.name.lower() not in STD or under(path, compiler_headers) is None:
                errors.append("include: " + where + " includes " + path.name + ", not a header a unit may use")
        elif not (inside.startswith(("src/core/", "src/include/")) or inside in NEUTRAL
                  or inside in spec.get("headers", ()) or inside == unit.relative_to(root).as_posix()):
            errors.append("include: " + where + " includes " + inside + ", outside src/core and src/include")
    data = obj.read_bytes()
    ext, pub = omf_names(data) if compiler == "wcc386" else coff_names(data)
    return errors, ext, pub, obj


def check_set(kits, root, name, spec, units, work, compilers=("wcc386", "cl")):
    errors = []
    for compiler in compilers:
        wanted, defined, users = {}, set(), {}
        for unit in units:
            bad, ext, pub, _ = compile_unit(kits, root, compiler, spec, unit, work)
            errors += bad
            for symbol in pub:
                # "??" names are string literals, which the linker folds
                if symbol in defined and not symbol.startswith("??"):
                    errors.append("twice: " + unit.relative_to(root).as_posix() + " (" + compiler + ") defines "
                                  + symbol + ", which another unit of set " + name + " defines")
            defined.update(pub)
            for symbol in ext:
                users.setdefault(symbol, unit.relative_to(root).as_posix())
        for symbol, user in sorted(users.items()):
            if symbol in defined:
                continue
            if re.search(r"fltused|_?FI.RQQ|__8087|__init_8087|__CHP|__F[DS][ADMS]\b", symbol):
                errors.append("float: " + user + " (" + compiler + ") needs " + symbol)
            elif plain(symbol, compiler) not in spec["host"] | HELPERS:
                wanted[plain(symbol, compiler)] = user
        for symbol, user in wanted.items():
            errors.append("outside: " + user + " (" + compiler + ") calls " + symbol
                          + ", which the host interface of set " + name + " does not list")
    return errors


def assign(root, problems):
    units = {p.relative_to(root).as_posix(): p for p in (root / "src/core").rglob("*.c")
             if "test" not in p.relative_to(root).parts
             and not p.relative_to(root).as_posix().startswith("src/core/host/")}
    for spec in SETS.values():
        for pattern in spec["units"] or []:
            if not pattern.startswith("src/core/"):
                units.update({p.relative_to(root).as_posix(): p for p in root.glob(pattern)})
    sets, taken = {}, set()
    for name, spec in SETS.items():
        if spec["units"] is None:
            continue
        found = []
        for pattern in spec["units"]:
            folder, _, leaf = pattern.rpartition("/")
            found += [rel for rel in units if rel.rpartition("/")[0] == folder and Path(rel).match(leaf)]
        sets[name] = sorted(set(found))
        for rel in sets[name]:
            if rel in taken or rel in ELSEWHERE:
                problems.append("list: " + rel + " is in more than one set or also in ELSEWHERE")
        for pattern in spec["units"]:
            if "*" not in pattern and pattern not in units:
                problems.append("list: set " + name + " names " + pattern + ", which is not there")
        taken.update(found)
    sets["portable"] = sorted(set(units) - taken - set(ELSEWHERE))
    return {name: [units[r] for r in sets[name]] for name in SETS}


# One fault for each rule: (rule, text of a unit, what each compiler's run must report).
PLANTED = (
    ("compile", "int planted(void) { return not_declared_anywhere; }\n", ("compile:", "compile:")),
    # Watcom's own folder has no windows.h, so it stops at the compile there
    ("os header", "#include <windows.h>\nint planted(void) { return 0; }\n", ("compile:", "include:")),
    ("compiler's os header", "#include <conio.h>\nint planted(void) { return 0; }\n", ("include:", "include:")),
    ("outside header", '#include "../../win32/zip.h"\nint planted(void) { return 0; }\n',
     ("include:", "include:")),
    ("outside call", "void KeStallExecutionProcessor(unsigned long us);\n"
                     "void planted(void) { KeStallExecutionProcessor(5); }\n",
     ("outside:", "outside:")),
    ("floating point", "double planted(int a) { return a * 1.5; }\n", ("float:", "float:")),
    ("floating point folded away", "int planted(void) { return 1.5 > 1.0; }\n", ("float:", "float:")),
    ("floating point without the word", "int planted(int a) { return (int)(a * 1.5); }\n",
     ("float:", "float:")),
)


def self_test(kits, root, work):
    failures = []
    tree = work / "planted-tree"
    shutil.copytree(root / "src", tree / "src")
    folder = tree / "src/core/planted-check"
    folder.mkdir()
    unit = folder / "planted.c"
    for rule, text, expected in PLANTED:
        unit.write_text(text, encoding="ascii")
        for compiler, wanted in zip(("wcc386", "cl"), expected):
            found = check_set(kits, tree, "portable", SETS["portable"], [unit], work, (compiler,))
            if not any(e.startswith(wanted) for e in found):
                failures.append("self-test: the planted fault '%s' was not caught by %s: %s"
                                % (rule, compiler, found))
    return failures


def example(kits, root, work):
    """Builds the example host with the engine it drives, runs it, compares what it prints."""
    spec = SETS["dos-ps2"]
    source = root / "src/core/test/hostex.c"
    objects = []
    for unit in (source, root / "src/core/engine/dos9x/ptp.c"):
        errors, _, _, obj = compile_unit(kits, root, "cl", spec, unit, work) if unit != source else ([], [], [], None)
        if unit == source:
            obj = work / "hostex.obj"
            command = [str(kits.cl), "/nologo", "/TC", "/c", "/W3", "/WX", "/O1", "/Fo" + str(obj)]
            command += ["/D" + d for d in spec["defines"]] + ["/I" + str(i) for i in include_dirs(root, spec)]
            done = run(command + [str(unit)], kits.env_cl, work)
            errors = [] if not done.returncode else ["example: " + done.stdout.strip()[:600]]
        if errors:
            return errors
        objects.append(obj)
    program = work / "hostex.exe"
    env = dict(kits.env_cl, LIB=str(kits.clinc.parent / "Lib"))
    # the units are compiled without a default library (/Zl); the program names it
    done = run([str(kits.cl.with_name("link.exe")), "/nologo", "/OUT:" + str(program)]
               + [str(o) for o in objects] + ["libc.lib", "kernel32.lib"], env, work)
    if done.returncode:
        return ["example: link: " + done.stdout.strip()[:600]]
    done = run([str(program), str(root / "src/core/test/hostex-trace.txt")], env, work)
    wanted = (root / "src/core/test/hostex.txt").read_text(encoding="ascii").split("\n")
    if done.returncode or done.stdout.split("\n") != wanted:
        return ["example: its output differs from src/core/test/hostex.txt:\n" + done.stdout]
    return []


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--no-self-test", action="store_true")
    parser.add_argument("--no-example", action="store_true")
    parser.add_argument("--report", action="store_true", help="list the sets and the units left out")
    args = parser.parse_args()
    root = args.root.resolve()
    kits = Kits(root)
    errors = []
    sets = assign(root, errors)
    for rel in ELSEWHERE:
        if not (root / rel).is_file():
            errors.append("list: ELSEWHERE names " + rel + ", which is not there")
    with tempfile.TemporaryDirectory(prefix="check-core-") as folder:
        work = Path(folder)
        for name, units in sets.items():
            errors += check_set(kits, root, name, SETS[name], units, work, SETS[name].get("compilers", ("wcc386", "cl")))
        if not args.no_self_test:
            errors += self_test(kits, root, work)
        if not args.no_example:
            errors += example(kits, root, work)
    if args.report:
        for name, units in sets.items():
            print("set %s:" % name)
            for unit in units:
                print("  " + unit.relative_to(root).as_posix())
        for rel, why in ELSEWHERE.items():
            print("left out: %s: %s" % (rel, why))
    for error in errors:
        print("check_core: " + error)
    if errors:
        sys.exit(1)
    print("check_core: %s units, two compilers, %s planted faults caught" % (
        sum(len(u) for u in sets.values()), 0 if args.no_self_test else len(PLANTED)))


if __name__ == "__main__":
    main()
