# SPDX-License-Identifier: GPL-2.0-or-later
"""Build RDCTOUCH with the WinDDK 7.1 compiler."""
import argparse
from pathlib import Path
from shutil import rmtree
import stat
import struct
import subprocess
import sys

import pefile

from check_ids import check_ids
from check_imports import check, pe_imports, read_allow
from mktestinf import (HOSTED_95_INF, LEGACY_SOURCE, NATIVE_98_INF, TEST_9X_HELP, TEST_9X_OPTION,
                       write_inf, write_package)

HERE = Path(__file__).resolve().parent
NT = HERE.parent / "nt"
OUT = HERE.parents[1] / "out" / "host" / "wdm"
CORE = HERE.parent / "core" / "touch" / "core"
sys.path.insert(0, str(NT))
import build_wdm as wdm

DIAG = tuple(HERE.parent / "core" / "diag" / name for name in
             ("rdchdiag.c", "snapblk.c", "snapexport.c", "hiddump.c", "rptout.c"))
STORE = tuple(HERE.parent / "core" / "store" / name for name in
              ("rdchbind.c", "inifmt.c", "rdchcrc.c"))
CALIB = HERE.parent / "core/calib/calib.c"
STATUS = HERE.parent / "core" / "status" / "rdchstat.c"
CORE_SOURCES = (*(CORE / name for name in ("twhid.c", "twgest.c", "twcfg.c", "descbuild.c")),
                *(CORE.parent / name for name in ("bind/tbind.c", "bind/tbpanel.c", "bind/tpass.c",
                                                  "bind/tgroup.c", "vendor/tvendor.c", "vendor/tvstart.c",
                                                  "wacom/twacom.c", "wacom/twcdesc.c")))
SUPPORT_SOURCES = (*CORE_SOURCES, *DIAG, *STORE, CALIB,
                   CALIB.with_name("calibload.c"), CALIB.with_name("calibcap.c"), STATUS,
                   STATUS.with_name("rdchlive.c"), STATUS.with_name("rdchreload.c"))
# The image of rdc-winwdm's hosts, 98 and Me also answers the wheel requests of RDCHMON.
LEGACY_SOURCES = (HERE.parent / "core" / "wheel" / "rdchwheel.c", HERE / "rdcscreen95.c")
HID_LIBRARY = {"hidclass"}
TARGETS = (*wdm.ARCHES, "x86-legacy")
HID_IMPORT = ("hidclass.sys", "HidRegisterMinidriver")
NT_PACKAGE_PATHS = {
    "rdctouch.inf": stat.S_IFREG,
    "rdctchu.inf": stat.S_IFREG,
    "rdctouch.sys": stat.S_IFREG,
    "amd64": stat.S_IFDIR,
    "amd64/rdctouch.sys": stat.S_IFREG,
}
LEGACY_PACKAGE_PATHS = {"rdctch9x.inf": stat.S_IFREG, LEGACY_SOURCE: stat.S_IFREG}
HOSTED_95_PACKAGE_PATHS = {HOSTED_95_INF: stat.S_IFREG, "rdctouch.sys": stat.S_IFREG}
NATIVE_98_PACKAGE_PATHS = {NATIVE_98_INF: stat.S_IFREG, "rdctch9u.inf": stat.S_IFREG, "rdctouch.sys": stat.S_IFREG}

EXPORTS_98 = {
    "Windows 98 first edition": "win98-first.exports",
    "Windows 98 SE": "win98-second.exports",
}
IMAGE = wdm.build.Image("rdctouch", "rdctouch.sys",
                        tuple(("", source.name) for source in SUPPORT_SOURCES),
                        ("", "rdctouch.c"), "RDCTOUCH", (1, 0, 0, 0),
                        "USB Touch Device (RDC)", None)


def check_system_imports(image, build_target, kit, linker):
    x86 = build_target != "amd64"
    imports = set(pe_imports(image, 0x14c if x86 else 0x8664))
    if build_target == "x86-legacy":
        missing = []
        for edition, inventory in EXPORTS_98.items():
            exports = read_allow(HERE / inventory)
            for pair in sorted(imports - exports):
                missing.append("%s: %s!%s" % (edition, *pair))
        if missing:
            raise ValueError("missing target exports: " + ", ".join(missing))
        print("%d imports checked against Windows 98 first edition and Windows 98 SE exports" % len(imports))
        return

    table = NT / "build" / ("w2k" if x86 else "xp64")
    modules = {"ntoskrnl.exe", "hal.dll", "hidclass.sys"}
    export_sets = {}
    for module in {module for module, _ in imports} & modules:
        stem = module.split(".")[0]
        if stem not in HID_LIBRARY:
            export_sets[module] = set((table / (stem + ".exp")).read_text(encoding="ascii").split())
        if not x86:
            library = kit / "lib/win7/amd64" / (stem + ".lib")
            members = subprocess.check_output(
                [linker, "/dump", "/nologo", "/linkermember:1", library],
                text=True, cwd=image.parent)
            # Only import entries count. Import libraries may also contain code.
            fields = (line.split() for line in members.splitlines())
            win7 = {parts[-1][6:] for parts in fields if parts and parts[-1].startswith("__imp_")}
            export_sets[module] = export_sets.get(module, win7) & win7
    if x86:
        export_sets[HID_IMPORT[0]] = {HID_IMPORT[1]}
    missing = [(module, name) for module, name in sorted(imports)
               if name not in export_sets.get(module, ())]
    if missing:
        raise ValueError("missing target exports: " + ", ".join("%s!%s" % item for item in missing))
    outside = imports - read_allow(HERE / (build_target + "-imports.allow"))
    if outside:
        raise ValueError("outside the %s allow list: %s" %
                         (build_target, ", ".join("%s!%s" % pair for pair in sorted(outside))))
    print("%d imports checked against %s" %
          (len(imports), "Windows 2000 tables and the HID class export" if x86 else
           "XP x64 kernel/HAL tables and Windows 7 x64 WDK import libraries"))


def finish_pe(image, build_target):
    # Match the header and checksum handling of the NT WDM build.
    with pefile.PE(str(image)) as pe:
        if pe.FILE_HEADER.Characteristics & 0x2000 or not pe.OPTIONAL_HEADER.DATA_DIRECTORY[5].Size:
            raise ValueError("expected a relocatable kernel image")
        if (build_target == "x86-legacy" and
                pe.OPTIONAL_HEADER.SectionAlignment != pe.OPTIONAL_HEADER.FileAlignment):
            raise ValueError("x86-legacy SectionAlignment must equal FileAlignment")
        if build_target != "amd64":
            pe.OPTIONAL_HEADER.MinorOperatingSystemVersion = 0
            pe.OPTIONAL_HEADER.MinorSubsystemVersion = 0
        pe.OPTIONAL_HEADER.CheckSum = pe.generate_checksum()
        pe.write(str(image))


def build_id_of(header):
    """The number the generated header gives RDCH_BUILD_ID."""
    for line in header.read_text(encoding="ascii").splitlines():
        parts = line.split()
        if parts[:2] == ["#define", "RDCH_BUILD_ID"]:
            return int(parts[2].rstrip("UL"), 16)
    raise ValueError(f"{header}: no RDCH_BUILD_ID")


def build_image(build_target, kit, output_root=None):
    legacy = build_target == "x86-legacy"
    sources = (*SUPPORT_SOURCES, *(LEGACY_SOURCES if legacy else ()))
    declared = IMAGE._replace(sources=tuple(("", source.name) for source in sources))
    arch = "x86" if legacy else build_target
    target, libarch, bin_parts, machine, subsystem, ntddi, machine_flags = wdm.ARCHES[arch]
    output = (output_root or OUT) / build_target / IMAGE.name
    output.mkdir(parents=True, exist_ok=True)
    # Older builds placed an incomplete NT package in the compiler output.
    (output / "rdctouch.inf").unlink(missing_ok=True)
    if arch == "x86" and not legacy:
        (output / LEGACY_SOURCE).unlink(missing_ok=True)
    tools = kit.joinpath("bin", *bin_parts)
    includes = [CORE, CALIB.parent, STORE[0].parent, STATUS.parent, HERE.parent / "include",
                kit / "inc/ddk", kit / "inc/api", kit / "inc/crt"]
    flags = ["/nologo", "/c", "/TC", "/X", "/W3", "/WX", "/GS", "/Oxs", "/Gy", "/Zl", "/Zp8",
             "/DUSB_WDM=1", "/DDBG=0", "/DNTDDI_VERSION=" + ntddi,
             "/D_WIN32_WINNT=" + ntddi[:6], *machine_flags]
    if not legacy:
        flags.append("/DRDCTOUCH_NT_CONTROL")
    build_header = output / "rdch-build.h"
    subprocess.run([sys.executable, "-B", str(HERE.parents[1] / "scripts" / "gen-build-id.py"),
                    str(build_header)], check=True)
    build_id = build_id_of(build_header)
    objects = []
    for source in (HERE / "rdctouch.c", *sources):
        obj = output / (source.stem + ".obj")
        forced = ["/FI" + str(build_header)] if source.name == "rdctouch.c" else []
        wdm.run([tools / "cl.exe", *flags, *forced, *["/I" + str(path) for path in includes],
                 source, "/Fo" + str(obj)], output)
        objects.append(obj)
    res = output / "rdctouch.res"
    wdm.run([kit / "bin/x86/rc.exe", "/i", HERE.parent / "include", "/i", kit / "inc/api",
             "/fo" + str(res), HERE / "rdctouch.rc"], output)
    res_obj = output / "rdctouch-res.obj"
    wdm.run([tools / "cvtres.exe", "/NOLOGO", "/MACHINE:" + machine, "/OUT:" + str(res_obj), res], output)
    objects.append(res_obj)

    libs = kit / "lib" / target / libarch
    allowed = wdm.WDM_LIBRARIES | HID_LIBRARY
    libraries = [libs / (lib + ".lib") for lib in sorted(allowed)]
    if arch == "amd64":
        libraries.append(kit / "lib/Crt/amd64/libcmt.lib")
        allowed |= {"libcmt:gshandler.obj"}
    entry = "GsDriverEntry@8" if arch == "x86" else "GsDriverEntry"
    image = output / IMAGE.output
    mapfile = output / "rdctouch.map"
    linker = tools / "link.exe"
    alignment = ["/ALIGN:0x20"] if legacy else []
    wdm.run([linker, "/NOLOGO", "/WX", "/IGNORE:4078", "/DRIVER", "/NODEFAULTLIB",
             "/ENTRY:" + entry, "/MACHINE:" + machine, "/SUBSYSTEM:NATIVE," + subsystem,
             *alignment, "/OUT:" + str(image), "/MAP:" + str(mapfile), *objects, *libraries], output)
    finish_pe(image, build_target)
    if build_id and struct.pack("<I", build_id) not in image.read_bytes():
        raise ValueError(f"{image}: build ID {build_id:08x} not in the image")
    check_system_imports(image, build_target, kit, linker)
    imports = check(image) if legacy else None
    wdm.build.scan_map(mapfile, declared, {source.stem for source in sources},
                       allowed)
    if imports is not None:
        handoff = (output_root or HERE.parent / "include") / "winwdm-imports-touch.txt"
        header = ("# SPDX-License-Identifier: GPL-2.0-or-later",
                  "# Generated by src/wdm/build.py from the RDCTOUCH x86 image.")
        content = [*header, *("%s!%s" % pair for pair in sorted(set(imports)))]
        handoff.write_bytes(("\r\n".join(content) + "\r\n").encode("ascii"))


def is_junction(info):
    return (sys.platform == "win32" and
            info.st_reparse_tag == stat.IO_REPARSE_TAG_MOUNT_POINT)


def checked_root(path):
    path = path.absolute()
    for entry in (*reversed(path.parents), path):
        try:
            info = entry.lstat()
        except (FileNotFoundError, NotADirectoryError):
            continue
        if stat.S_ISLNK(info.st_mode) or is_junction(info):
            raise ValueError("output path resolves outside its build path: %s" % entry)
    return path.resolve()


def clean_package(folder, owned, invalidate_first=False):
    outside = "package destination resolves outside its build path: %s" % folder
    if invalidate_first:
        # Check the ancestor first so cleanup never operates through its link.
        for entry in (folder.parent, folder):
            try:
                info = entry.lstat()
            except (FileNotFoundError, NotADirectoryError):
                continue
            if stat.S_ISLNK(info.st_mode):
                entry.unlink()
                raise ValueError(outside)
            if is_junction(info):
                entry.rmdir()
                raise ValueError(outside)
    if folder.resolve() != folder:
        raise ValueError(outside)
    if not folder.exists():
        return
    def is_owned(path, relative):
        expected = owned.get(relative.lower())
        return expected is not None and stat.S_IFMT(path.lstat().st_mode) == expected

    if invalidate_first:
        # A foreign entry must not keep a stale test package installable.
        for path in folder.iterdir():
            expected = owned.get(path.name.lower())
            if expected is None:
                continue
            info = path.lstat()
            kind = stat.S_IFMT(info.st_mode)
            if kind == expected or kind == stat.S_IFLNK:
                if (kind == stat.S_IFREG and sys.platform == "win32" and
                        info.st_file_attributes & stat.FILE_ATTRIBUTE_READONLY):
                    path.chmod(stat.S_IWRITE)
                path.unlink()
    extra = []
    for path in folder.rglob("*"):
        relative = path.relative_to(folder).as_posix()
        if invalidate_first or not is_owned(path, relative):
            extra.append(relative)
    if extra:
        raise FileExistsError("package folder holds files this build did not write: %s: %s"
                              % (folder, ", ".join(sorted(extra))))
    if invalidate_first:
        folder.rmdir()
    else:
        rmtree(folder)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=[*TARGETS, "both"], default="both", nargs="?")
    parser.add_argument("--output-root", type=Path)
    parser.add_argument(TEST_9X_OPTION, action="store_true", help=TEST_9X_HELP)
    args = parser.parse_args()
    try:
        root = checked_root(args.output_root or OUT)
        output_root = root if args.output_root else None
        nt = root / "package/nt"
        legacy = root / "package/9x"
        hosted95 = root / "package/95"
        native98 = root / "package/98"
        targets = TARGETS if args.arch == "both" else (args.arch,)
        for target in targets:
            checked_root(root / target / IMAGE.name)
        if not args.test_9x_package:
            clean_package(legacy, LEGACY_PACKAGE_PATHS, invalidate_first=True)
        if any(target != "x86-legacy" for target in targets):
            clean_package(nt, NT_PACKAGE_PATHS)
        publish_legacy = args.test_9x_package and "x86-legacy" in targets
        if publish_legacy:
            clean_package(legacy, LEGACY_PACKAGE_PATHS)
        if "x86-legacy" in targets:
            clean_package(hosted95, HOSTED_95_PACKAGE_PATHS)
            clean_package(native98, NATIVE_98_PACKAGE_PATHS)
        kit = wdm.kit_path()
        if not kit.is_dir():
            parser.error("WinDDK71 kit missing at %s (set WINDDK71DIR)" % kit)
        check_ids()
        for target in targets:
            build_image(target, kit, output_root)
        if args.arch == "both":
            write_package(nt / "rdctouch.inf", root, {
                "rdctouch.sys": "x86/rdctouch/rdctouch.sys",
                "AMD64/rdctouch.sys": "amd64/rdctouch/rdctouch.sys",
            })
            # The untried ids have INFs of their own, so that no plug takes one unasked.
            write_inf(nt / "rdctchu.inf", untried=True)
        if "x86-legacy" in targets:
            write_package(hosted95 / HOSTED_95_INF, root,
                          {"rdctouch.sys": "x86-legacy/rdctouch/rdctouch.sys"},
                          template=HOSTED_95_INF)
            write_package(native98 / NATIVE_98_INF, root,
                          {"rdctouch.sys": "x86-legacy/rdctouch/rdctouch.sys"},
                          legacy=True, release=True)
            write_inf(native98 / "rdctch9u.inf", legacy=True, release=True, untried=True)
        if publish_legacy:
            write_package(legacy / "rdctch9x.inf", root,
                          {LEGACY_SOURCE: "x86-legacy/rdctouch/rdctouch.sys"}, legacy=True)
    except (OSError, ValueError, struct.error, subprocess.CalledProcessError) as error:
        parser.exit(1, "%s\n" % error)


if __name__ == "__main__":
    main()

