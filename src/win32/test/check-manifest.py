# SPDX-License-Identifier: GPL-2.0-or-later
import re
import sys
from xml.etree import ElementTree

import pefile

image = pefile.PE(sys.argv[1])
resources = getattr(image, "DIRECTORY_ENTRY_RESOURCE", None)
if resources is None:
    raise SystemExit("Expected a resource directory with an application manifest")
kind = next((entry for entry in resources.entries if entry.id == 24), None)
if kind is None:
    raise SystemExit("Expected an application manifest resource")
if sys.argv[2:] == ["--cpl"]:
    name = next((entry for entry in kind.directory.entries if entry.id == 2), None)
    if name is None:
        raise SystemExit("Expected the library's application manifest")
    data = name.directory.entries[0].data.struct
    manifest = ElementTree.fromstring(image.get_data(data.OffsetToData, data.Size))
    identity = manifest.find("{urn:schemas-microsoft-com:asm.v1}assemblyIdentity")
    if identity is None or identity.attrib != {
            "type": "win32", "name": "RDC.WinHID.ControlPanel", "version": "1.0.0.0",
            "processorArchitecture": "x86"}:
        raise SystemExit("Expected the applet's assembly identity")
    supported = {item.get("Id") for item in manifest.iter(
        "{urn:schemas-microsoft-com:compatibility.v1}supportedOS")}
    if supported != {"{e2011457-1546-43c5-a5fe-008deee3d3f0}",
                     "{35138b9a-5d96-4fbd-8e2d-a2440225f93a}"}:
        raise SystemExit("Expected Windows Vista and 7 named in the manifest")
    level = manifest.find(".//{urn:schemas-microsoft-com:asm.v3}requestedExecutionLevel")
    if level is None or level.attrib != {"level": "asInvoker", "uiAccess": "false"}:
        raise SystemExit("Expected the applet's asInvoker level")
    print("RDCHID.CPL compatibility manifest checked")
    sys.exit(0)
name = next((entry for entry in kind.directory.entries if entry.id == 1), None)
if name is None:
    raise SystemExit("Expected the process application manifest")
data = name.directory.entries[0].data.struct
manifest = ElementTree.fromstring(image.get_data(data.OffsetToData, data.Size))
level = manifest.find(".//{urn:schemas-microsoft-com:asm.v3}requestedExecutionLevel")
if level is None or level.attrib != {"level": "asInvoker", "uiAccess": "false"}:
    raise SystemExit("Expected the asInvoker application manifest")
if sys.argv[2:] == ["--manifest-only"]:
    print("RDCHCFN asInvoker manifest checked")
    sys.exit(0)
dpi = manifest.find(".//{http://schemas.microsoft.com/SMI/2005/WindowsSettings}dpiAware")
if dpi is None or dpi.text != "true":
    raise SystemExit("Expected the DPI-aware application manifest")
for group in getattr(image, "FileInfo", ()):
    for item in group:
        for table in getattr(item, "StringTable", ()):
            if re.fullmatch(b"[0-9a-fA-F]{8}", table.entries.get(b"Build", b"")):
                print("RDCHCF32 manifest and build resource checked")
                sys.exit(0)
raise SystemExit("Expected the Build version string")
