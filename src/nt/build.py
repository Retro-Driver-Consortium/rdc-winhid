# build.py - build the images for Windows NT 3.1 - 4.0.
#   python build.py <image|all> [-PlatformDir checkout]
# Compiles the host files and the NT line modules with MSVC 6.0 and the NT 4.0
# DDK in kernel mode, compiles the version resource with rc.exe and cvtres, and
# links each image against the DDK's int64.lib, ntoskrnl.lib and hal.lib.
# Each file reports compiled, or failed with its first error.  Objects go to
# out/host/nt/nt4/obj/<image>/. After the link, build/fixpe.py checks imports
# against the export lists of NT 3.1 RTM, 3.1, 3.5, 3.51 and 4.0 and sets the checksum.
# The finished image is checked for NT 3.1 alignment, header versions and lock imports.
# The link map is scanned so no USB host symbol is left in the image.
# The kit paths come from MSVC6DIR and NTDDKDIR, and without them from
# tools/msvc600 and tools/ntddk under the repository root.
# kbdmou.h is not needed: the reduced ntdrv.h declares the two items it used.
import argparse
import os
import re
import shutil
import subprocess
import sys
from collections import namedtuple
from pathlib import Path

from platform_paths import ROOT, checked_platform, platform_argument

# Resource reporting imports such as IoReportResourceUsage are still allowed.
LOCK_IMPORT = re.compile(
    rb"^(Ke\w*Mut(ex|ant)\w*|Ex\w*Resource\w*|ExConvertExclusiveToShared(Lite)?|FsRtl\w*Resource\w*)$"
)


here = os.path.dirname(os.path.abspath(__file__))
root = str(ROOT)

msvc6 = os.environ.get("MSVC6DIR") or os.path.join(root, "tools", "msvc600")
ntddk = os.environ.get("NTDDKDIR") or os.path.join(root, "tools", "ntddk")

vc98 = os.path.join(msvc6, "VC98")
cl = os.path.join(vc98, "Bin", "CL.EXE")
mspdb = os.path.join(msvc6, "Common", "MSDev98", "Bin")
rc = os.path.join(mspdb, "RC.EXE")
cvtres = os.path.join(vc98, "Bin", "CVTRES.EXE")
link = os.path.join(ntddk, "bin", "link.exe")
fixpe_py = os.path.join(here, "build", "fixpe.py")

nt_out = os.path.join(root, "out", "host", "nt")
out_dir = os.path.join(nt_out, "nt4")

RETIRED_IMAGES = ("platsd", "plati2c", "platrel", "platnt")
RETIRED_FILES = tuple(
    pattern.format(image=image, extension=extension)
    for image in RETIRED_IMAGES
    for pattern in ("{image}.{extension}", "nt4/{image}.{extension}",
                    "test-reset/{image}-testreset.{extension}")
    for extension in ("sys", "map", "inf")
)
RETIRED_DIRS = tuple(
    f"{directory}/obj/{image}"
    for image in RETIRED_IMAGES
    for directory in ("nt4", "test-reset")
) + (
    "wdm/x86/platsd", "wdm/amd64/platsd",
    "wdm/x86/plati2c", "wdm/amd64/plati2c",
)


def remove_retired_outputs(output):
    output = Path(output).absolute()
    for name in (*RETIRED_FILES, *RETIRED_DIRS):
        path = output / name
        if path.resolve() != path:
            raise RuntimeError("redirected retired output: " + str(path))
        if name in RETIRED_DIRS and path.is_dir():
            shutil.rmtree(path)
        else:
            path.unlink(missing_ok=True)


Image = namedtuple("Image", "name output sources entry service version description function")

# The calibration producer of the images that own a touch screen.
CAL_SOURCES = (
    ("nt", "calnt.c"),
    ("core/calib", "calibcap.c"),
    ("core/calib", "calibload.c"),
    ("core/calib", "calibfeed.c"),
    ("core/store", "rdchbind.c"),
)

TOUCH_SOURCES = (
    ("core/touch/host", "touchhost.c"),
    ("core/touch/core", "twhid.c"),
    ("core/touch/core", "twgest.c"),
    ("core/touch/core", "twcfg.c"),
    ("core/calib", "calib.c"),
    ("core/store", "inifmt.c"),
    ("core/store", "rdchcrc.c"),
)

SERIAL_SOURCES = (
    ("nt", "twntser.c"),
    ("core/touch/core", "twser.c"),
    ("win32/rdchmon", "monstream.c"),
)

I2C_CLIENT_SOURCES = (("include/i2c/nt", "i2copen.c"),
                      ("include", "plat_i2c_validate.c"))

HID_CORE_SOURCES = (("core/hid", "hidwalk.c"), ("core/hid", "hidkeyboard.c"))

INPUT_SOURCES = (
    ("host/nt", "ntservice.c"),
    ("host/nt", "ntos.c"),
    ("host/nt", "ntmain.c"),
    ("host/nt", "platutil.c"),
    ("host/nt", "ntinput.c"),
    ("core/hid/nt", "hidparse.c"),
    ("core/hid/nt", "hidin.c"),
    ("host/nt", "padif.c"),
    ("common/winusbnt", "ptp.c"),
) + HID_CORE_SOURCES

PS2_SOURCES = tuple(("core/ps2", name) for name in (
    "ps2.c", "synaptics.c", "elan.c", "alps.c", "alps_v3.c", "alps_v7.c", "mouse.c", "tpoint.c", "tpguest.c",
    # record 0027 families and the optional host call defaults
    "alps_v1.c", "alps_v4.c", "alps_v6.c", "alps_v8.c", "synold.c", "elan_v1.c", "focaltech.c",
    "cypress.c", "sentelic.c", "lifebook.c", "byd.c", "vmmouse.c", "ps2opt.c",
))

# The host calls of the VMware absolute mouse (record 0027 section 7).
VMW_SOURCES = (("nt", "vmwhost.c"),)
# The SMBus image's TrackPoint behind RMI4 F03 (record 0027, section 10).
SMB_CORE_SOURCES = (("core/ps2", "tpoint.c"), ("core/smbus", "rmif03.c"), ("nt", "rdcf03.c"))

# The combined platnt, PCI relocation and I2C controller images stay in the platform build.
IMAGES = (
    Image(
        "rdcps2", "rdcps2.sys", INPUT_SOURCES + PS2_SOURCES + VMW_SOURCES + (
            ("input/ps2nt", "ntps2.c"),
        ), ("host/nt", "img_ps2.c"), "RDCPS2", (0, 1, 1, 0),
        "PS/2 Pointing Device (RDC)", "ps2",
    ),
    Image(
        "rdcsmb", "rdcsmb.sys", INPUT_SOURCES + (
            ("common/winusbnt", "acpi.c"),
            ("host/nt", "platclaim.c"),
            ("host/nt", "platsmb.c"),
            ("common/smbus", "plat_smb_bus.c"),
            ("core/smbus/nt", "smbus.c"),
            ("core/smbus/nt", "smbtp.c"),
            ("core/smbus/nt", "smbtpdec.c"),
        ) + SMB_CORE_SOURCES, ("host/nt", "img_smb.c"), "RDCSMB", (0, 1, 1, 0),
        "SMBus Touch Pad Controller (RDC)", "smb",
    ),
    Image(
        "rdchidi", "rdchidi.sys", (
            ("host/nt", "ntos.c"),
            ("host/nt", "ntmain.c"),
            ("host/nt", "platutil.c"),
            ("host/nt", "ntinput.c"),
            ("core/hid/nt", "hidparse.c"),
            ("core/hid/nt", "hidin.c"),
            ("common/winusbnt", "ptp.c"),
            ("core/i2chid/nt", "i2chid.c"),
            ("core/i2chid/quirks", "i2cquirk.c"),
            ("core/touch/elants", "telan.c"),
        ) + I2C_CLIENT_SOURCES + HID_CORE_SOURCES + TOUCH_SOURCES + CAL_SOURCES, ("host/nt", "img_hidi.c"), "RDCHIDI", (0, 1, 1, 0),
        "HID over I2C Device (RDC)", "hidi",
    ),
    Image(
        "rdctser", "rdctser.sys", (
            ("host/nt", "ntos.c"),
            ("host/nt", "platutil.c"),
            ("host/nt", "ntinput.c"),
            ("nt", "rdchset.c"),
        ) + TOUCH_SOURCES + CAL_SOURCES + SERIAL_SOURCES, ("nt", "img_tser.c"), "RDCTSER", (0, 1, 1, 0),
        "Serial Touch Screen (RDC)", "tser",
    ),
)

# Each object belongs to a function, or is shared by an explicit set of functions.
# Host objects and each image's own entry and resource are checked by source list.
MODULE_FUNCTIONS = {
    "ntservice": {"ps2", "smb"},
    "ntinput": {"ps2", "smb", "hidi", "tser"},
    "hidparse": {"ps2", "smb", "hidi"},
    "hidin": {"ps2", "smb", "hidi"},
    **{Path(name).stem: {"ps2", "smb", "hidi"} for _, name in HID_CORE_SOURCES},
    "ptp": {"ps2", "smb", "hidi"},
    "ntps2": {"ps2"},
    "wdmps2": {"ps2"},
    "vmwhost": {"ps2"},
    "vmw64": {"ps2"},
    **{Path(name).stem: {"ps2"} for _, name in PS2_SOURCES},
    "tpoint": {"ps2", "smb"},
    "rmif03": {"smb"},
    "rdcf03": {"smb"},
    "padif": {"ps2", "smb"},
    "platclaim": {"smb"},
    "platsmb": {"smb"},
    "plat_smb_bus": {"smb"},
    "wdmsmb": {"smb"},
    "padids": {"ps2", "smb"},
    "smbus": {"smb"},
    "smbtp": {"smb"},
    "smbtpdec": {"smb"},
    "acpi": {"smb"},
    "i2chid": {"hidi"},
    "i2cquirk": {"hidi"},
    "telan": {"hidi"},
    "i2copen": {"hidi"},
    "plat_i2c_validate": {"hidi"},
    **{Path(name).stem: {"hidi", "tser"} for _, name in TOUCH_SOURCES},
    **{Path(name).stem: {"tser"} for _, name in SERIAL_SOURCES},
    **{Path(name).stem: {"hidi", "tser"} for _, name in CAL_SOURCES},
}

SERIAL_DIAG_SOURCES = (("core/diag", "rdchdiag.c"), ("core/diag", "hidlog.c"))

IMAGE_SUPPORT_SOURCES = (("nt", "rdchset.c"), ("nt", "rdchentry.c"),
                         ("nt", "rdchctl.c"), ("nt", "rdcrefuse.c"),
                         ("core/status", "rdchstat.c"), ("core/status", "rdchlive.c"),
                         ("core/status", "rdchreload.c"))
COMMON_MODULES = {"ntos", "ntmain", "platutil", "rdchset", "rdchentry", "rdchctl", "rdcrefuse", "rdchstat", "rdchlive", "rdchreload", "rdchdiag", "hidlog"}
LINK_LIBRARIES = {"int64", "ntoskrnl", "hal"}


def image_sources(image):
    support = IMAGE_SUPPORT_SOURCES
    if image.function == "tser":
        support = support[2:] + SERIAL_DIAG_SOURCES
    return (*image.sources, image.entry, *support)


def write_version_header(image, output_dir):
    values = {
        "PLAT_IMAGE_NAME": '"%s"' % image.name,
        "PLAT_SERVICE_NAME": 'L"%s"' % image.service,
        "PLAT_FILE_VERSION": ",".join(map(str, image.version)),
        "PLAT_FILE_VERSION_STRING": '"%s"' % ".".join(map(str, image.version)),
        "PLAT_FILE_DESCRIPTION": '"%s"' % image.description,
        "PLAT_FILE_NAME": '"%s"' % image.output,
    }
    with open(os.path.join(output_dir, "platver.h"), "w", encoding="ascii") as header:
        for name, value in values.items():
            header.write("#define %s %s\n" % (name, value))


def include_dirs(paths):
    return [
        ROOT / "src/nt",
        ROOT / "src/include",
        ROOT / "src/core/hid",
        ROOT / "src/core/engine/nt",
        ROOT / "src/core/status",
        ROOT / "src/core/calib",
        ROOT / "src/core/store",
        ROOT / "src/nt/ps2",
        ROOT / "src/core/ps2",
        ROOT / "src/core/smbus",
        ROOT / "src/core/smbus/nt",
        ROOT / "src/core/i2chid/nt",
        ROOT / "src/core/i2chid/quirks",
        ROOT / "src/core/touch/elants",
        ROOT / "src/core/touch/host",
        ROOT / "src/win32/rdchmon",
        ROOT / "src/core/touch/core",
        paths.directory / "include",
        paths.directory / "src/host/nt",
        paths.directory / "src/common/smbus",
        paths.directory / "src/common/winusbnt",
        paths.directory / "src/i2c/i2chidnt",
        paths.directory / "src/pci/pcirelocnt",
    ]


def input_header(paths):
    # The platform's ntdrv.h uses a quoted include next to its own copy.
    # Load the moved header first so its guard selects the winhid declarations.
    return "/FI" + str(paths.resolve("src/host/nt/usbinput.h"))


flags = ["/nologo", "/c", "/TC", "/W3", "/WX", "/Gz", "/Zp8", "/Oxs", "/Gy",
         "-D_X86_=1", "-Di386=1", "-DSTD_CALL", "-DCONDITION_HANDLING=1",
         "-DNT_UP=1", "-DNT_INST=0", "-DWIN32=100", "-D_NT1X_=100",
         "-DWINNT=1", "-D_WIN32_WINNT=0x0400", "-DWIN32_LEAN_AND_MEAN=1",
         "-DDBG=0", "-DFPO=1"]


def env():
    e = dict(os.environ)
    e["PATH"] = os.path.join(vc98, "Bin") + ";" + mspdb + ";" + e["PATH"]
    e["INCLUDE"] = os.path.join(vc98, "Include")
    e["LIB"] = os.path.join(ntddk, "libfre", "i386")
    return e


# the "Usb" helpers of record 0002 section 2 that may stay in the image; any
# other symbol of USB host code (Usb*, Xhci*, Ehci*, Uhci*, Ohci*, Msc*) fails
USB_HELPERS = {
    "UsbDebugLevel", "UsbMemCpy", "UsbMemSet", "UsbMemCmp",
    "UsbVFormat", "UsbFormat", "UsbLog", "UsbPollWantMs",
    "UsbPciRelocateBar", "UsbPciRelocateAll",
}


def scan_map(path, image, common_modules=COMMON_MODULES, libraries=LINK_LIBRARIES,
             usb_symbols=()):
    with open(path, errors="replace") as mapfile:
        txt = mapfile.read()
    if image.entry[1] == "img_ps2.c":
        acpi = set(re.findall(r"\b_?(AcpiInit|AcpiTable)(?:@\d+)?\b", txt))
        if acpi:
            sys.exit("map scan: ACPI symbols present in legacy rdcps2: " +
                     ", ".join(sorted(acpi)))
    found = set()
    for m in re.finditer(r'\b_?(Usb|Xhci|Ehci|Uhci|Ohci|Msc)\w*(?:@\d+)?\b', txt, re.I):
        name = re.sub(r'@\d+$', '', m.group(0).lstrip('_'))
        found.add(name)
    bad = sorted(found - USB_HELPERS - set(usb_symbols))
    if bad:
        sys.exit("map scan: USB host symbols present: " + ", ".join(bad))
    print("map scan clean (no USB host symbol)")

    records = re.findall(
        r"^[ \t]*[0-9a-f]+:[0-9a-f]+[ \t]+(\S+)[ \t]+[0-9a-f]+[ \t]+(?:f[ \t]+)?(\S+)[ \t]*$",
        txt, re.I | re.M)
    # This MSVC linker marks tentative data definitions as <common>.
    objects = {obj.lower() for _, obj in records
               if obj.lower() not in {"<absolute>", "<linker-defined>"}}
    declared = {os.path.splitext(name)[0].lower() + ".obj"
                for _, name in image_sources(image)}
    resource = os.path.splitext(image.output)[0].lower() + ".res.obj"
    entry = os.path.splitext(image.entry[1])[0].lower()
    permitted = common_modules | {entry} | {
        module for module, functions in MODULE_FUNCTIONS.items()
        if image.function in functions
    }
    bad = sorted(obj for obj in objects
                 if obj != resource and obj not in libraries and obj.partition(":")[0] not in libraries
                 and (obj not in declared or obj[:-4] not in permitted))
    if not objects:
        sys.exit("map scan: no object records for " + image.name)
    if bad:
        sys.exit("map scan: unexpected modules in " + image.name + ": " + ", ".join(bad))
    print("map scan clean (only %s modules and shared code)" % image.name)


def source_path(paths, folder, name):
    if (folder, name) in I2C_CLIENT_SOURCES:
        return paths.platform_file(folder + "/" + name)
    path = "src/" + folder + "/" + name
    if (folder, name) in PS2_SOURCES + SMB_CORE_SOURCES + TOUCH_SOURCES + CAL_SOURCES + HID_CORE_SOURCES + IMAGE_SUPPORT_SOURCES + VMW_SOURCES + SERIAL_SOURCES + SERIAL_DIAG_SOURCES or folder == "nt/wdm" or name == "img_tser.c" \
            or folder in ("core/i2chid/quirks", "core/touch/elants"):
        return ROOT / path
    return paths.resolve(path)


def include_flags(paths, output_dir):
    includes = [output_dir, *include_dirs(paths), Path(ntddk) / "inc"]
    if (Path(ntddk) / "inc/ddk").is_dir():
        includes.append(Path(ntddk) / "inc/ddk")
    return [arg for directory in includes for arg in ("-I", directory)]


def compile_flags(name, image):
    defines = ["/DRDC_NT_STATUS", "/DRDC_SET_IMAGE=RDC_SET_IMAGE_" + image.function.upper()]
    if image.function in ("hidi", "tser"):
        defines.append("/DRDC_NT_CAL")
    if image.function == "tser":
        defines.append("/DRDC_NT_SERIAL")
        if name == "ntos.c":
            defines.append("/FI" + str(ROOT / "src/nt/tserhost.h"))
        return [*flags, *defines]
    if name == "ntmain.c":
        defines.append("/DDriverEntry=PlatDriverEntry")
    if image.function == "ps2":
        defines += ["/DWH_PS2_HOST_SEND_ONCE", "/DWH_PS2_HOST_VMW_BACKDOOR", "/DWH_PS2_HOST_VMW_CPUID"]
    if image.function == "hidi":
        defines.append("/DPLAT_HIDI_TOUCH")
    if image.function == "smb":
        defines += ["-DPLAT_SMB_LEGACY", "-DPLAT_SMB_ONLY"]
    return [*flags, *defines]


def compile_source(paths, folder, name, output_dir, image):
    src = source_path(paths, folder, name)
    obj = os.path.join(output_dir, name[:-2] + ".obj")
    cmd = [cl, *compile_flags(name, image), input_header(paths),
           *include_flags(paths, output_dir), src, "/Fo" + obj]
    return subprocess.run(cmd, env=env(), cwd=output_dir, capture_output=True, text=True)


def build_image(paths, image, image_dir=out_dir):
    import pefile

    print("building " + image.output)
    object_dir = os.path.join(image_dir, "obj", image.name)
    os.makedirs(object_dir, exist_ok=True)
    write_version_header(image, object_dir)
    sources = image_sources(image)
    fails = 0
    for folder, name in sources:
        r = compile_source(paths, folder, name, object_dir, image)
        lines = (r.stdout + r.stderr).splitlines()
        if r.returncode == 0:
            print("%-12s compiled" % name)
            continue
        fails += 1
        errs = [ln.strip() for ln in lines if "error" in ln.lower()]
        first = errs[0] if errs else (lines[-1].strip() if lines else "failed")
        print("%-12s FAILED   %s" % (name, first))
    if fails:
        sys.exit("%d file(s) failed" % fails)

    # the version resource: rc.exe, then cvtres to a COFF object
    stem = os.path.splitext(image.output)[0]
    res = os.path.join(object_dir, stem + ".res")
    res_obj = res + ".obj"
    rc_cmd = [rc, "/i", object_dir, "/i", os.path.join(here, "..", "include"), "/fo", res, os.path.join(here, "rdchid.rc")]
    r = subprocess.run(rc_cmd, env=env(), cwd=object_dir, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("rdchid.rc: " + ((r.stdout + r.stderr).strip() or "failed"))
    print("rdchid.rc    compiled")
    r = subprocess.run([cvtres, "/MACHINE:IX86", "/OUT:" + res_obj, res],
                       env=env(), cwd=object_dir, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("cvtres: " + ((r.stdout + r.stderr).strip() or "failed"))

    # link: int64.lib first (NT 3.1-3.51 lack the 64-bit helpers ntoskrnl exports on 4.0)
    sysimg = os.path.join(image_dir, image.output)
    mapfile = os.path.join(image_dir, stem + ".map")
    objs = [os.path.join(object_dir, name[:-2] + ".obj") for _, name in sources]
    cmd = [link, "/OUT:" + sysimg, "/driver", "/subsystem:native,3.10", "/entry:DriverEntry@8",
           "/nodefaultlib", "/base:0x10000", "/align:0x200", "/osversion:3.10", "/MAP:" + mapfile,
           os.path.join(ntddk, "libfre", "i386", "int64.lib"),
           os.path.join(ntddk, "libfre", "i386", "ntoskrnl.lib"),
           os.path.join(ntddk, "libfre", "i386", "hal.lib"),
           res_obj] + objs
    r = subprocess.run(cmd, cwd=object_dir, capture_output=True, text=True)
    if r.returncode != 0:
        errs = [ln.strip() for ln in (r.stdout + r.stderr).splitlines() if "error" in ln.lower()]
        sys.exit("link: " + (errs[0] if errs else ((r.stdout + r.stderr).strip() or "failed")))
    print("%-12s linked" % os.path.basename(sysimg))

    # the import check against NT 3.1 RTM, 3.1, 3.5, 3.51 and 4.0, then the checksum
    check = [sys.executable, fixpe_py, sysimg]
    if image.function == "tser":
        check.append(os.path.join(here, "build", "rdctser.allow"))
    r = subprocess.run(check, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit((r.stdout + r.stderr).strip() or "fixpe failed")
    print((r.stdout + r.stderr).strip())

    with pefile.PE(sysimg, fast_load=True) as pe:
        section = pe.OPTIONAL_HEADER.SectionAlignment
        file_alignment = pe.OPTIONAL_HEADER.FileAlignment
        subsystem = (pe.OPTIONAL_HEADER.MajorSubsystemVersion,
                     pe.OPTIONAL_HEADER.MinorSubsystemVersion)
        os_version = (pe.OPTIONAL_HEADER.MajorOperatingSystemVersion,
                      pe.OPTIONAL_HEADER.MinorOperatingSystemVersion)
        pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])
        lock_imports = sorted({
            entry.name.decode("ascii")
            for dll in pe.DIRECTORY_ENTRY_IMPORT if dll.dll.lower() == b"ntoskrnl.exe"
            for entry in dll.imports if entry.name and LOCK_IMPORT.fullmatch(entry.name)
        })
    if min(section, file_alignment) < 0x200:
        Path(sysimg).unlink()
        sys.exit("%s: section alignment 0x%x, file alignment 0x%x (minimum 0x200)" %
                 (image.output, section, file_alignment))

    if os_version > (3, 10):
        Path(sysimg).unlink()
        sys.exit("%s: operating system version %d.%d (maximum 3.10)" %
                 (image.output, *os_version))

    if subsystem > (3, 10):
        Path(sysimg).unlink()
        sys.exit("%s: subsystem version %d.%d (maximum 3.10)" %
                 (image.output, *subsystem))

    if lock_imports:
        Path(sysimg).unlink()
        sys.exit("%s: imports %s" % (image.output, ", ".join(lock_imports)))
    scan_map(mapfile, image)


def main():
    names = {image.name: image for image in IMAGES}
    parser = argparse.ArgumentParser(description="Build the NT input images.")
    parser.add_argument("image", choices=[*names, "all"])
    platform_argument(parser)
    args = parser.parse_args()
    paths = checked_platform(args.platform_dir)
    remove_retired_outputs(nt_out)
    for image in IMAGES if args.image == "all" else (names[args.image],):
        build_image(paths, image)
    if args.image == "all":
        result = subprocess.run([sys.executable, ROOT / "src/win32/rdchmon/build.py"])
        if result.returncode:
            sys.exit(result.returncode)


if __name__ == "__main__":
    main()
