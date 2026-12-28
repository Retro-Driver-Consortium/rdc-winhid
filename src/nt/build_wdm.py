# Build per-function WDM images directly with the WDK 7.1 compiler.
import argparse
from datetime import datetime, timezone
import os
from pathlib import Path
import re
import subprocess
import sys

import build
from platform_paths import checked_platform, platform_argument

HERE = Path(build.here)
ROOT = Path(build.root)
sys.path.insert(0, str(HERE / "test"))
import smbaudit

OUT = ROOT / "out" / "host" / "nt" / "wdm"
WDM_COMMON = {"wdmmain", "wdmbus", "wdmids"}
WDM_LIBRARIES = {"ntoskrnl", "hal", "libcntpr", "bufferoverflowk"}
ARCHES = {
    "x86": ("wxp", "i386", ("x86", "x86"), "X86", "5.01", "0x05010000",
            ("/Gz", "/D_X86_=1", "/Di386=1")),
    "amd64": ("wnet", "amd64", ("x86", "amd64"), "X64", "5.02", "0x05020000",
              ("/D_AMD64_=1", "/DAMD64=1")),
}
INPUT_SOURCES = (
    ("host/nt", "ntos.c"),
    ("host/nt", "platutil.c"),
    ("host/nt", "ntinput.c"),
    ("core/hid/nt", "hidin.c"),
    ("core/hid/nt", "hidparse.c"),
    ("host/nt/wdm", "wdmmain.c"),
    ("host/nt/wdm", "wdmbus.c"),
    ("host/nt/wdm", "wdmids.c"),
    ("common/winusbnt", "ptp.c"),
) + build.HID_CORE_SOURCES
LEGACY_IMAGES = {image.name: image for image in build.IMAGES}
# The I2C controller WDM image stays in the platform build.
IMAGES = (
    LEGACY_IMAGES["rdcps2"]._replace(
        sources=INPUT_SOURCES + build.PS2_SOURCES + build.VMW_SOURCES + (("nt", "padids.c"),),
        entry=("host/nt/wdm", "wdmps2.c"),
    ),
    LEGACY_IMAGES["rdcsmb"]._replace(
        sources=INPUT_SOURCES + (
            ("nt", "padids.c"),
            ("host/nt", "platclaim.c"),
            ("common/smbus", "plat_smb_bus.c"),
            ("core/smbus/nt", "smbus.c"),
            ("core/smbus/nt", "smbtp.c"),
            ("core/smbus/nt", "smbtpdec.c"),
        ) + build.SMB_CORE_SOURCES,
        entry=("host/nt/wdm", "wdmsmb.c"),
    ),
    LEGACY_IMAGES["rdchidi"]._replace(
        sources=INPUT_SOURCES + (
            ("core/i2chid/nt", "i2chid.c"),
            ("core/i2chid/quirks", "i2cquirk.c"),
            ("core/touch/elants", "telan.c"),
        ) + build.I2C_CLIENT_SOURCES + build.TOUCH_SOURCES + build.CAL_SOURCES,
        entry=("host/nt/wdm", "wdmhidi.c"),
    ),
)
# The filter supplies the host identity of record 0027 section 3.3 and the
# single send of section 6.3.
IMAGE_DEFINES = {"rdcps2": ("WH_PS2_HOST_IDENTITY", "WH_PS2_HOST_SEND_ONCE",
                            "WH_PS2_HOST_VMW_BACKDOOR", "WH_PS2_HOST_VMW_CPUID"),
                 "rdcsmb": ("PLAT_SMB_WDM",), "rdchidi": ("PLAT_HIDI_WDM",)}
# x64 has no inline assembler: the sources assembled for amd64 alone.
AMD64_ASM = {"rdcps2": ("vmw64.asm",)}
IMAGE_INFS = {
    "rdcps2": ("RDCPS2.INF",),
    "rdcsmb": ("RDCSMB.INF", "RDCSMOU.INF", "RDCSKBD.INF"),
    "rdchidi": ("RDCHIDI.INF", "RDCHIDK.INF", "RDCHIDM.INF", "RDCHIDU.INF"),
}


def kit_path():
    configured = os.environ.get("WINDDK71DIR")
    if configured:
        return Path(configured).resolve()
    return ROOT / "tools" / "winddk71"


def compile_image(paths, image, arch, output, kit):
    _, _, bin_parts, _, _, ntddi, machine_flags = ARCHES[arch]
    compiler = kit.joinpath("bin", *bin_parts, "cl.exe")
    output.mkdir(parents=True, exist_ok=True)
    build.write_version_header(image, output)
    includes = [output, *build.include_dirs(paths),
                kit / "inc/ddk", kit / "inc/api", kit / "inc/crt"]
    flags = ["/nologo", "/c", "/TC", "/X", "/W3", "/WX", "/GS", "/Oxs", "/Gy", "/Zl", "/Zp8",
             "/DUSB_WDM=1", "/DRDC_WDM_PINCH=1", "/DDBG=0", "/DNTDDI_VERSION=" + ntddi,
             "/D_WIN32_WINNT=" + ntddi[:6], *machine_flags]
    flags += ["/D" + define for define in IMAGE_DEFINES.get(image.name, ())]
    if image.function == "hidi":
        flags += ["/DPLAT_HIDI_TOUCH", "/DRDC_NT_CAL"]
    flags += ["/DRDC_NT_STATUS", "/DRDC_SET_IMAGE=RDC_SET_IMAGE_" + image.function.upper()]
    for folder, name in build.image_sources(image):
        obj = output / (Path(name).stem + ".obj")
        source = HERE / name if folder == "nt" else build.source_path(paths, folder, name)
        cmd = [compiler, *flags, build.input_header(paths), *["/I" + str(path) for path in includes],
               source, "/Fo" + str(obj)]
        if name == "wdmmain.c":
            cmd.append("/DDriverEntry=PlatDriverEntry")
        if name == "platclaim.c":
            cmd.append("/DPLAT_SMB_ONLY")
        yield name, subprocess.run(cmd, cwd=output, capture_output=True, text=True)
    for name in AMD64_ASM.get(image.name, ()) if arch == "amd64" else ():
        cmd = [kit.joinpath("bin", *bin_parts, "ml64.exe"), "/nologo", "/c",
               "/Fo" + str(output / (Path(name).stem + ".obj")), HERE / name]
        yield name, subprocess.run(cmd, cwd=output, capture_output=True, text=True)


def run(cmd, output):
    result = subprocess.run(cmd, cwd=output, capture_output=True, text=True)
    if result.returncode:
        sys.exit((result.stdout + result.stderr).strip() or "exit %d" % result.returncode)
    if result.stdout.strip():
        print(result.stdout.strip())


def check_forbidden_symbols(mapfile, image):
    if image.function != "smb":
        return
    txt = mapfile.read_text(errors="replace")
    acpi = sorted(set(re.findall(r"\b_?(AcpiInit|AcpiTable)(?:@\d+)?\b", txt)))
    if acpi:
        sys.exit("map scan: ACPI symbols present in WDM " + image.name + ": " + ", ".join(acpi))


def build_image(paths, image, arch, kit, output_root=OUT):
    target, libarch, bin_parts, machine, subsystem, _, _ = ARCHES[arch]
    output = output_root / arch / image.name
    print("building %s (%s %s)" % (image.name, target, arch))
    failed = False
    for name, result in compile_image(paths, image, arch, output, kit):
        if result.returncode:
            failed = True
            print((result.stdout + result.stderr).strip())
        else:
            print("%-14s compiled" % name)
    if failed:
        sys.exit("WDM compile failed")

    tools = kit.joinpath("bin", *bin_parts)
    libs = kit / "lib" / target / libarch
    stem = Path(image.output).stem
    res = output / (stem + ".res")
    res_obj = output / (stem + ".res.obj")
    sysimg = output / image.output
    mapfile = output / (stem + ".map")
    objects = [output / (Path(name).stem + ".obj") for _, name in build.image_sources(image)]
    if arch == "amd64":
        objects += [output / (Path(name).stem + ".obj") for name in AMD64_ASM.get(image.name, ())]
    run([kit / "bin/x86/rc.exe", "/x", "/i", output, "/i", HERE.parent / "include", "/i", kit / "inc/api",
         "/fo", res, HERE / "rdchid.rc"], output)
    run([tools / "cvtres.exe", "/NOLOGO", "/MACHINE:" + machine, "/OUT:" + str(res_obj), res], output)
    libraries = [libs / (lib + ".lib") for lib in sorted(WDM_LIBRARIES)]
    allowed = WDM_LIBRARIES
    if arch == "amd64":
        # VC9 puts its x64 GS unwind helper in a static CRT library.
        # Permit only that object from the library in the resulting map.
        libraries.append(kit / "lib/Crt/amd64/libcmt.lib")
        allowed = allowed | {"libcmt:gshandler.obj"}
    entry = "GsDriverEntry@8" if arch == "x86" else "GsDriverEntry"
    run([tools / "link.exe", "/NOLOGO", "/WX", "/IGNORE:4078", "/DRIVER", "/NODEFAULTLIB",
         "/ENTRY:" + entry, "/MACHINE:" + machine, "/SUBSYSTEM:NATIVE," + subsystem,
         "/OUT:" + str(sysimg), "/MAP:" + str(mapfile), res_obj, *objects,
         *libraries], output)
    checker = [sys.executable, HERE / "build/fixpe5.py", sysimg, libarch]
    if arch == "x86":
        checker.append("--windows-2000")
    run(checker, output)
    check_forbidden_symbols(mapfile, image)
    scanned = image
    if arch == "amd64":
        scanned = image._replace(sources=image.sources +
                                 tuple(("nt", name) for name in AMD64_ASM.get(image.name, ())))
    build.scan_map(mapfile, scanned, build.COMMON_MODULES | WDM_COMMON, allowed)
    if image.function == "smb":
        smbaudit.check_wdm(build, image, output, tools / "link.exe", arch, paths)
    stamp_infs(image, output, arch)


def stamp_infs(image, output, arch):
    stamp = datetime.now(timezone.utc).strftime("%m/%d/%Y")
    version = ".".join(map(str, image.version))
    driver_ver = ("%s,%s" % (stamp, version)).encode("ascii")
    for name in IMAGE_INFS[image.name]:
        inf = HERE / "inf" / name
        content = inf.read_bytes().replace(b"@DRIVER_VER@", driver_ver)
        if arch == "amd64":
            # The x64 package still uses a shared catalog for each image.
            content = content.replace(
                b"CatalogFile = " + inf.stem.lower().encode("ascii") + b".cat",
                b"CatalogFile = " + image.name.encode("ascii") + b".cat")
        (output / name).write_bytes(content)


def main():
    names = {image.name: image for image in IMAGES}
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", choices=[*names, "all"])
    parser.add_argument("arch", choices=[*ARCHES, "x64", "both"])
    platform_argument(parser)
    args = parser.parse_args()
    paths = checked_platform(args.platform_dir)
    build.remove_retired_outputs(OUT.parent)
    kit = kit_path()
    if not kit.is_dir():
        sys.exit("WinDDK71 kit missing at " + str(kit))
    arch_arg = "amd64" if args.arch == "x64" else args.arch
    for arch in ARCHES if arch_arg == "both" else (arch_arg,):
        for image in IMAGES if args.image == "all" else (names[args.image],):
            build_image(paths, image, arch, kit)


if __name__ == "__main__":
    main()
