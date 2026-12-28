"""Sets the PE checksum and verifies that every import exists in Windows 2000 (i386) or XP x64 (amd64)."""
import os, sys, pefile
path, arch = sys.argv[1], sys.argv[2]
pe = pefile.PE(path)
here = os.path.dirname(os.path.abspath(__file__))
v = "w2k" if arch == "i386" else "xp64"
bad = []
for imp in pe.DIRECTORY_ENTRY_IMPORT:
    dll = imp.dll.decode().lower()
    export_path = os.path.join(here, v, dll.split(".")[0] + ".exp")
    if dll not in ("ntoskrnl.exe", "hal.dll", "portcls.sys", "ks.sys", "usbd.sys", "hidclass.sys"):
        allowed = set()
    elif not os.path.isfile(export_path):
        allowed = set()
    else:
        with open(export_path, encoding="ascii") as exports:
            allowed = set(exports.read().split())
    for s in imp.imports:
        name = s.name.decode() if s.name else "#%d" % s.ordinal
        if name not in allowed:
            bad.append("%s!%s" % (dll, name))
if bad:
    print("imports missing in %s:" % v, ", ".join(bad))
    sys.exit(1)
if pe.FILE_HEADER.Characteristics & 0x2000:
    print("image has the DLL flag set")
    sys.exit(1)
if not pe.OPTIONAL_HEADER.DATA_DIRECTORY[5].Size:
    print("image has no relocations")
    sys.exit(1)
if arch == "i386" and sys.argv[3:] == ["--windows-2000"]:
    pe.OPTIONAL_HEADER.MinorOperatingSystemVersion = 0
    pe.OPTIONAL_HEADER.MinorSubsystemVersion = 0
pe.OPTIONAL_HEADER.CheckSum = pe.generate_checksum()
pe.write(path)
n = sum(len(i.imports) for i in pe.DIRECTORY_ENTRY_IMPORT)
print("%s: %d bytes, %d imports, all present in %s" % (path, os.path.getsize(path), n,
      "Windows 2000" if v == "w2k" else "Windows XP x64"))
