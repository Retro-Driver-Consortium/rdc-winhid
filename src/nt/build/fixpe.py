"""Sets the PE checksum and verifies that every import exists in NT 3.1, 3.5, 3.51 and 4.0."""
import os, sys, pefile
path = sys.argv[1]
pe = pefile.PE(path)
here = os.path.dirname(os.path.abspath(__file__))
VERSIONS = ("nt31rtm", "nt31", "nt35", "nt351", "nt4")
bad = []
observed = {
    "%s!%s" % (imp.dll.decode().lower(), s.name.decode() if s.name else "#%d" % s.ordinal)
    for imp in pe.DIRECTORY_ENTRY_IMPORT for s in imp.imports
}
if len(sys.argv) == 3:
    with open(sys.argv[2], encoding="ascii") as allow:
        expected = set(allow.read().split())
    if observed != expected:
        print("unexpected imports:", ", ".join(sorted(observed - expected)))
        print("allow-listed imports absent:", ", ".join(sorted(expected - observed)))
        sys.exit(1)
    print("%d imports match %s" % (len(observed), os.path.basename(sys.argv[2])))
for v in VERSIONS:
    exports = {}
    for dll, f in (("ntoskrnl.exe", "ntoskrnl.exp"), ("hal.dll", "hal.exp")):
        exports[dll] = set(open(os.path.join(here, v, f)).read().split())
    for imp in pe.DIRECTORY_ENTRY_IMPORT:
        dll = imp.dll.decode().lower()
        for s in imp.imports:
            name = s.name.decode() if s.name else "#%d" % s.ordinal
            if dll not in exports or name not in exports[dll]:
                bad.append("%s!%s (%s)" % (dll, name, v))
if bad:
    print("imports missing:", ", ".join(bad))
    sys.exit(1)
if pe.FILE_HEADER.Characteristics & 0x2000:
    print("image has the DLL flag set")
    sys.exit(1)
if not pe.OPTIONAL_HEADER.DATA_DIRECTORY[5].Size:
    print("image has no relocations")
    sys.exit(1)
pe.OPTIONAL_HEADER.CheckSum = pe.generate_checksum()
pe.write(path)
n = sum(len(i.imports) for i in pe.DIRECTORY_ENTRY_IMPORT)
print("%s: %d bytes, %d imports, all present in NT 3.1-4.0" % (path, os.path.getsize(path), n))
