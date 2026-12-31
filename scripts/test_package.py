# SPDX-License-Identifier: GPL-2.0-or-later
"""Host fixtures for the release packager."""
from datetime import datetime, timezone
from contextlib import redirect_stdout
import hashlib
from io import StringIO
import os
from pathlib import Path
import re
import runpy
from shutil import copyfile
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from gen_settings_txt import read_rows, table_meanings, wrapped
from stand_in import stand_in
from package import (ROOT, check_repo, collect, image_check, layout, release_readme, source_path, verify,
                     version_values)

GIT_DIR = None
if (ROOT / ".git").exists():
    GIT_DIR = subprocess.check_output(
        ["git", "--no-optional-locks", "rev-parse", "--absolute-git-dir"],
        cwd=ROOT, text=True).strip()
HISTORY_REQUIRED = "requires repository history and index (source export has no .git)"


# Keep this table independent of the manifest read by the packager.
PAYLOAD = dict(line.split() for line in """
readme.txt                 repo:scripts/readme-release-template.txt
SETTINGS.TXT               generated:settings
LICENSE                    repo:LICENSE
SHA256.TXT                 generated:sha256
SETUP.EXE                  build:host/win32/launch/SETUP.EXE
NOTICE.TXT                 repo:NOTICE.md
NOTICEP.TXT                repo:docs/from-platform/NOTICE.md
tools/RDCHCF32.EXE         build:win32/RDCHCF32.EXE
95/RDCHID.VXD              build:9x/RDCHID.VXD
95/RDCMOU.DRV              build:9x/RDCMOU.DRV
95/RDCWHL.EXE              build:9x/RDCWHL.EXE
95/RDCMOU.INF              repo:src/vxd/inf/RDCMOU.INF
95/RDCSMBD.INF             repo:src/vxd/inf/RDCSMBD.INF
95/RDCTOUCH.SYS            build:host/wdm/package/95/rdctouch.sys
95/RDCTOUCW.INF            build:host/wdm/package/95/rdctoucw.inf
95/RDCUPAD.SYS             build:host/pad/legacy/rdcupad.sys
95/RDCUPADW.INF            build:host/pad/legacy/rdcupadw.inf
95/RDCUPAD.VXD             build:9x-pad95/RDCUPAD.VXD
95/RDCUTPAD.SYS            build:host/usbpad-driver/x86/rdcutpad.sys
95/RDCUTPW.INF             build:host/usbpad-driver/x86/rdcutpw.inf
95/RDCHMON.EXE             build:9x/RDCHMON.EXE
95/SETUP.EXE               build:95/SETUP.EXE
95/RDCHDI.EXE              build:95/RDCHDI.EXE
95/PLAT.VXD                build:platform/9x/PLAT.VXD
95/PLATDEV.INF             build:platform/9x/PLATDEV.INF
95/RDCHID.CPL              build:win32/RDCHID.CPL
98-me/RDCHID.VXD           build:9x/RDCHID.VXD
98-me/RDCMOU.DRV           build:9x/RDCMOU.DRV
98-me/RDCWHL.EXE           build:9x/RDCWHL.EXE
98-me/RDCMOU.INF           repo:src/vxd/inf/RDCMOU.INF
98-me/RDCSMBD.INF          repo:src/vxd/inf/RDCSMBD.INF
98-me/RDCTOUCH.SYS         build:host/wdm/package/98/rdctouch.sys
98-me/RDCTCH9X.INF         build:host/wdm/package/98/rdctch9x.inf
98-me/RDCTCH9U.INF         build:host/wdm/package/98/rdctch9u.inf
98-me/RDCHMON.EXE          build:9x/RDCHMON.EXE
98-me/SETUP.EXE            build:98-me/SETUP.EXE
98-me/RDCHDI.EXE           build:98-me/RDCHDI.EXE
98-me/PLAT.VXD             build:platform/9x/PLAT.VXD
98-me/PLATDEV.INF          build:platform/9x/PLATDEV.INF
98-me/RDCHID.CPL           build:win32/RDCHID.CPL
98-me/RDCUPAD.SYS          build:host/pad/x86/rdcupad.sys
98-me/RDCUPAD9.INF         build:host/pad/x86/rdcupad9.inf
98-me/RDCUTPAD.SYS         build:host/usbpad-driver/x86/rdcutpad.sys
98-me/RDCUTP9X.INF         build:host/usbpad-driver/x86/rdcutp9x.inf
98-me/RDCUTAP9.INF         build:host/usbpad-driver/x86/rdcutap9.inf
nt3-4/RDCPS2.SYS           build:host/nt/nt4/rdcps2.sys
nt3-4/RDCPS2.INI           repo:src/nt/inf/RDCPS2.INI
nt3-4/RDCPS2.REG           repo:src/nt/inf/RDCPS2.REG
nt3-4/RDCSMB.SYS           build:host/nt/nt4/rdcsmb.sys
nt3-4/RDCSMB.INI           repo:src/nt/inf/RDCSMB.INI
nt3-4/RDCSMB.REG           repo:src/nt/inf/RDCSMB.REG
nt3-4/RDCHIDI.SYS          build:host/nt/nt4/rdchidi.sys
nt3-4/RDCHIDI.INI          repo:src/nt/inf/RDCHIDI.INI
nt3-4/RDCHIDI.REG          repo:src/nt/inf/RDCHIDI.REG
nt3-4/PLATI2C.SYS          build:platform/nt4/plati2c.sys
nt3-4/RDCTSER.SYS          build:host/nt/nt4/rdctser.sys
nt3-4/RDCTSER.INI          repo:src/nt/inf/RDCTSER.INI
nt3-4/RDCTSER.REG          repo:src/nt/inf/RDCTSER.REG
nt3-4/RDCTOUCH.SYS         build:host/wdm/package/95/rdctouch.sys
nt3-4/RDCUPAD.SYS          build:host/pad/legacy/rdcupad.sys
nt3-4/RDCUPJOY.DLL         build:host/pad/legacy/rdcupjoy.dll
nt3-4/RDCUTPAD.SYS         build:host/usbpad-driver/x86/rdcutpad.sys
nt3-4/RDCHMON.EXE          build:host/win32/rdchmon/RDCHMON.EXE
nt3-4/SETUP.EXE            build:host/nt/setup/nt3-4/SETUP.EXE
nt3-4/RDCHCMD.EXE          build:host/nt/setup/nt3-4/RDCHCMD.EXE
nt3-4/RDCHID.CPL           build:win32/RDCHID.CPL
nt3-4/RDCHCFN.EXE          build:win32/RDCHCFN.EXE
nt-x86/RDCPS2.SYS          build:host/nt/wdm/x86/rdcps2/rdcps2.sys
nt-x86/RDCPS2.INF          build:host/nt/wdm/x86/rdcps2/RDCPS2.INF
nt-x86/rdcps2.cat          build:host/nt/wdm/x86/rdcps2/rdcps2.cat
nt-x86/RDCSMB.SYS          build:host/nt/wdm/x86/rdcsmb/rdcsmb.sys
nt-x86/RDCSMB.INF          build:host/nt/wdm/x86/rdcsmb/RDCSMB.INF
nt-x86/RDCSKBD.INF         build:host/nt/wdm/x86/rdcsmb/RDCSKBD.INF
nt-x86/RDCSMOU.INF         build:host/nt/wdm/x86/rdcsmb/RDCSMOU.INF
nt-x86/rdcsmb.cat          build:host/nt/wdm/x86/rdcsmb/rdcsmb.cat
nt-x86/rdcsmou.cat         build:host/nt/wdm/x86/rdcsmb/rdcsmou.cat
nt-x86/rdcskbd.cat         build:host/nt/wdm/x86/rdcsmb/rdcskbd.cat
nt-x86/RDCHIDI.SYS         build:host/nt/wdm/x86/rdchidi/rdchidi.sys
nt-x86/RDCHIDI.INF         build:host/nt/wdm/x86/rdchidi/RDCHIDI.INF
nt-x86/RDCHIDK.INF         build:host/nt/wdm/x86/rdchidi/RDCHIDK.INF
nt-x86/RDCHIDM.INF         build:host/nt/wdm/x86/rdchidi/RDCHIDM.INF
nt-x86/RDCHIDU.INF         build:host/nt/wdm/x86/rdchidi/RDCHIDU.INF
nt-x86/rdchidi.cat         build:host/nt/wdm/x86/rdchidi/rdchidi.cat
nt-x86/rdchidk.cat         build:host/nt/wdm/x86/rdchidi/rdchidk.cat
nt-x86/rdchidm.cat         build:host/nt/wdm/x86/rdchidi/rdchidm.cat
nt-x86/rdchidu.cat         build:host/nt/wdm/x86/rdchidi/rdchidu.cat
nt-x86/PLATI2C.SYS         build:host/nt/wdm/x86/plati2c/plati2c.sys
nt-x86/PLATI2C.INF         build:host/nt/wdm/x86/plati2c/PLATI2C.INF
nt-x86/plati2c.cat         build:host/nt/wdm/x86/plati2c/plati2c.cat
nt-x86/RDCTOUCH.SYS        build:host/wdm/package/nt/rdctouch.sys
nt-x86/RDCTOUCH.INF        build:host/wdm/package/nt/rdctouch.inf
nt-x86/rdctouch.cat        build:host/wdm/package/nt/rdctouch.cat
nt-x86/RDCTCHU.INF         build:host/wdm/package/nt/rdctchu.inf
nt-x86/rdctchu.cat         build:host/wdm/package/nt/rdctchu.cat
nt-x86/RDCUPAD.SYS         build:host/pad/x86/rdcupad.sys
nt-x86/RDCUPAD2.INF        build:host/pad/x86/rdcupad2.inf
nt-x86/RDCUPADX.INF        build:host/pad/x86/rdcupadx.inf
nt-x86/rdcupad2.cat        build:host/pad/x86/rdcupad2.cat
nt-x86/rdcupadx.cat        build:host/pad/x86/rdcupadx.cat
nt-x86/RDCUTPAD.SYS        build:host/usbpad-driver/x86/rdcutpad.sys
nt-x86/RDCUTPAD.INF        build:host/usbpad-driver/x86/rdcutpad.inf
nt-x86/RDCUTAPL.INF        build:host/usbpad-driver/x86/rdcutapl.inf
nt-x86/rdcutpad.cat        build:host/usbpad-driver/x86/rdcutpad.cat
nt-x86/rdcutapl.cat        build:host/usbpad-driver/x86/rdcutapl.cat
nt-x86/RDCHMON.EXE         build:host/win32/rdchmon/RDCHMON.EXE
nt-x86/SETUP.EXE           build:host/nt/setup/nt-x86/SETUP.EXE
nt-x86/RDCHCMD.EXE         build:host/nt/setup/nt-x86/RDCHCMD.EXE
nt-x86/RDCHID.CPL          build:win32/RDCHID.CPL
nt-x64/RDCPS2.SYS          build:host/nt/wdm/amd64/rdcps2/rdcps2.sys
nt-x64/RDCPS2.INF          build:host/nt/wdm/amd64/rdcps2/RDCPS2.INF
nt-x64/rdchid.cer          build:signing/rdchid.cer
nt-x64/rdcps2.cat          build:host/nt/wdm/amd64/rdcps2/rdcps2.cat
nt-x64/RDCSMB.SYS          build:host/nt/wdm/amd64/rdcsmb/rdcsmb.sys
nt-x64/RDCSMB.INF          build:host/nt/wdm/amd64/rdcsmb/RDCSMB.INF
nt-x64/RDCSKBD.INF         build:host/nt/wdm/amd64/rdcsmb/RDCSKBD.INF
nt-x64/RDCSMOU.INF         build:host/nt/wdm/amd64/rdcsmb/RDCSMOU.INF
nt-x64/rdcsmb.cat          build:host/nt/wdm/amd64/rdcsmb/rdcsmb.cat
nt-x64/RDCHIDI.SYS         build:host/nt/wdm/amd64/rdchidi/rdchidi.sys
nt-x64/RDCHIDI.INF         build:host/nt/wdm/amd64/rdchidi/RDCHIDI.INF
nt-x64/RDCHIDK.INF         build:host/nt/wdm/amd64/rdchidi/RDCHIDK.INF
nt-x64/RDCHIDM.INF         build:host/nt/wdm/amd64/rdchidi/RDCHIDM.INF
nt-x64/RDCHIDU.INF         build:host/nt/wdm/amd64/rdchidi/RDCHIDU.INF
nt-x64/rdchidi.cat         build:host/nt/wdm/amd64/rdchidi/rdchidi.cat
nt-x64/PLATI2C.SYS         build:host/nt/wdm/amd64/plati2c/plati2c.sys
nt-x64/PLATI2C.INF         build:host/nt/wdm/amd64/plati2c/PLATI2C.INF
nt-x64/plati2c.cat         build:host/nt/wdm/amd64/plati2c/plati2c.cat
nt-x64/AMD64/RDCTOUCH.SYS  build:host/wdm/package/nt/AMD64/rdctouch.sys
nt-x64/RDCTOUCH.INF        build:host/wdm/package/nt/rdctouch.inf
nt-x64/rdctouch.cat        build:host/wdm/package/nt/rdctouch.cat
nt-x64/RDCTCHU.INF         build:host/wdm/package/nt/rdctchu.inf
nt-x64/rdctchu.cat         build:host/wdm/package/nt/rdctchu.cat
nt-x64/RDCUPAD.SYS         build:host/pad/amd64/rdcupad.sys
nt-x64/RDCUPADX.INF        build:host/pad/amd64/rdcupadx.inf
nt-x64/rdcupadx.cat        build:host/pad/amd64/rdcupadx.cat
nt-x64/RDCUTPAD.SYS        build:host/usbpad-driver/amd64/rdcutpad.sys
nt-x64/RDCUTPAD.INF        build:host/usbpad-driver/amd64/rdcutpad.inf
nt-x64/RDCUTAPL.INF        build:host/usbpad-driver/amd64/rdcutapl.inf
nt-x64/rdcutpad.cat        build:host/usbpad-driver/amd64/rdcutpad.cat
nt-x64/rdcutapl.cat        build:host/usbpad-driver/amd64/rdcutapl.cat
nt-x64/RDCHMON.EXE         build:host/win32/rdchmon/RDCHMON.EXE
nt-x64/SETUP.EXE           build:host/nt/setup/nt-x64/SETUP.EXE
nt-x64/RDCHCMD.EXE         build:host/nt/setup/nt-x64/RDCHCMD.EXE
nt-x64/RDCHID.CPL          build:win32/RDCHID.CPL
nt-x64/RDCH64.EXE          build:host/nt/setup/nt-x64/RDCH64.EXE
""".strip().splitlines())
BUILD_FILES = {source.split(":", 1)[1] for source in PAYLOAD.values()
               if source.startswith("build:")}
DRAFT_ONLY = {"nt-x64/RDCHID.CPL"}
RELEASE_README = b"Release readme fixture\r\n"
DRIVER_VER = datetime.now(timezone.utc).strftime("%m/%d/%Y,1.0.0.0").encode("ascii")
# The platform repository keeps this INF; the package checks read its [Version].
PLATI2C_INF = b"[Version]\r\nCatalogFile = plati2c.cat\r\nDriverVer=@DRIVER_VER@\r\n"
NT_CATALOGS = {
    "RDCPS2.INF": "rdcps2.cat",
    "RDCSMB.INF": "rdcsmb.cat",
    "RDCSKBD.INF": "rdcsmb.cat",
    "RDCSMOU.INF": "rdcsmb.cat",
    "RDCHIDI.INF": "rdchidi.cat",
    "RDCHIDK.INF": "rdchidi.cat",
    "RDCHIDM.INF": "rdchidi.cat",
    "RDCHIDU.INF": "rdchidi.cat",
    "RDCTOUCH.INF": "rdctouch.cat",
    "RDCTCHU.INF": "rdctchu.cat",
    "PLATI2C.INF": "plati2c.cat",
}

NT_RELEASE_CATALOGS = {f"{family}/{inf}": inf.lower().replace(".inf", ".cat")
                       if family == "nt-x86" else catalog
                       for family in ("nt-x86", "nt-x64")
                       for inf, catalog in NT_CATALOGS.items()}
# The USB game pad INFs of src/wdm/pad: the Windows 2000 INF is for x86 alone.
PAD_CATALOGS = {"nt-x86/RDCUPAD2.INF": "rdcupad2.cat", "nt-x86/RDCUPADX.INF": "rdcupadx.cat",
                "nt-x64/RDCUPADX.INF": "rdcupadx.cat"}
NT_RELEASE_CATALOGS.update(PAD_CATALOGS)
stamp_pad_infs = runpy.run_path(str(ROOT / "src/wdm/pad/build.py"))["stamp_infs"]
# The USB touch pad INF of src/wdm/usbpad, for both architectures.
NT_RELEASE_CATALOGS.update({f"{family}/RDCUTPAD.INF": "rdcutpad.cat" for family in ("nt-x86", "nt-x64")})
NT_RELEASE_CATALOGS.update({f"{family}/RDCUTAPL.INF": "rdcutapl.cat" for family in ("nt-x86", "nt-x64")})
stamp_touchpad_infs = runpy.run_path(str(ROOT / "src/wdm/usbpad/build.py"))["stamp_infs"]


# The catalog staging section of scripts/README.md as it was, stored here:
# the test does not depend on a branch of the clone.
README_HEADING = (
    '## Original catalog staging instructions'
)
README_CATALOG = (
    'For nt-x64, supply rdcps2.cat, rdcsmb.cat and rdchidi.cat beside the'
    ' stamped INFs. Supply rdctouch.cat beside the stamped INF under '
    'host/wdm/package/nt. Both release folders receive a copy of that '
    'combined USB touch catalog. Each modern NT INF must declare its '
    "package's signed catalog exactly once in [Version]. For nt-x64, "
    'include RDCSKBD.INF in the rdcsmb.cat coverage even when staging '
    'omits the optional INF. The maintainers verify signature validity '
    'and coverage during signing. Draft staging removes declarations for '
    'absent catalogs. Release verification also checks each modern NT '
    "INF's stamped DriverVer and both USB touch SYS files against the "
    'combined build package.'
)


class PackageTests(unittest.TestCase):
    def setUp(self):
        temporary = TemporaryDirectory(prefix="package-test-")
        self.addCleanup(temporary.cleanup)
        self.repo = Path(temporary.name) / "repo"
        repo_files = {source.split(":", 1)[1] for source in PAYLOAD.values()
                      if source.startswith("repo:")}
        repo_files.update({
            "scripts/package.py", "scripts/gen_settings_txt.py", "scripts/release-layout.txt",
            "scripts/settings-template.txt",
            "src/include/rdchset.tsv", "src/include/touch-settings.tsv",
            "src/wdm/rdctouch.inf", "src/wdm/usbpad/rdcutpad.inf", "docs/using/nt-settings.md", "docs/using/rdchid-options.md",
            "docs/using/status.md",
        })
        for name in repo_files:
            path = self.repo / name
            path.parent.mkdir(parents=True, exist_ok=True)
            copyfile(ROOT / name, path)
        self.release_readme = self.repo / "scripts/readme-release-template.txt"
        self.release_readme.write_bytes(RELEASE_README)
        self.settings_template = self.repo / "scripts/settings-template.txt"
        self.draft_settings = b"DRAFT\r\n" + self.settings_template.read_bytes()
        self.build = Path(temporary.name) / "build"
        self.output = Path(temporary.name) / "release"
        for source in BUILD_FILES:
            path = self.build / source
            path.parent.mkdir(parents=True, exist_ok=True)
            if path.name in {"rdctouch.inf", "rdctoucw.inf", "rdctch9x.inf", "rdctchu.inf",
                             "rdctch9u.inf"}:
                template = {"rdctchu.inf": "rdctouch.inf", "rdctch9u.inf": "rdctch9x.inf"}.get(path.name, path.name)
                data = (ROOT / "src/wdm" / template).read_bytes()
                data = data.replace(b"rdctouch.cat", b"rdctchu.cat") if path.name == "rdctchu.inf" else data
            elif source == "platform/9x/PLATDEV.INF":
                # The pinned platform tree's INF stands outside this checkout;
                # the relocated copy is the same kind of ASCII CRLF INF.
                data = (ROOT / "src/vxd/inf/PLATDEV.INF").read_bytes()
            elif source.startswith("host/pad/") and path.suffix.lower() == ".inf":
                stamp_pad_infs(path.parent, (path.name,), path.parent.name)
                continue
            elif source.startswith("host/usbpad-driver/") and path.suffix.lower() == ".inf":
                stamp_touchpad_infs(path.parent, (path.name,), ())
                continue
            elif path.name == "PLATI2C.INF":
                data = PLATI2C_INF
            elif path.suffix.lower() == ".inf":
                data = (ROOT / "src/nt/inf" / path.name).read_bytes()
                if source.startswith("host/nt/wdm/amd64/"):
                    individual = path.with_suffix(".cat").name.lower().encode("ascii")
                    shared = NT_CATALOGS[path.name].encode("ascii")
                    data = data.replace(b"CatalogFile = " + individual, b"CatalogFile = " + shared)
            else:
                data = source.encode("ascii") + b"\x00\xff"
                if path.suffix == ".cat":
                    # The x64 catalogs carry their signer's certificate.
                    data += b"signing/rdchid.cer\x00\xff"
                data = stand_in(path, data, "amd64" in source.lower())
            path.write_bytes(data.replace(b"@DRIVER_VER@", DRIVER_VER))

    def run_cli(self, *args, code=0, message=None, script_root=None):
        script = (script_root or self.repo) / "scripts/package.py"
        command = [sys.executable, "-I", script, *args]
        env = dict(os.environ)
        if GIT_DIR is not None:
            env.update(GIT_DIR=GIT_DIR, GIT_WORK_TREE=str(self.repo))
        if "--release" in args:
            # Model committed fixture wording and the code under test. Check all other
            # inputs against the existing HEAD and index in the fixture working tree.
            launcher = f"""
import sys
from pathlib import Path
sys.dont_write_bytecode = True
sys.argv = sys.argv[1:]
sys.path.insert(0, str(Path(sys.argv[0]).parent))
import package
import types
# Layout fixtures use placeholder catalog bytes. tcatalog.py exercises
# catalog acceptance through staging and verification.
catalog = types.ModuleType('check_catalogs')
catalog.read_evidence = lambda path: None
catalog.WindowsCatalog = lambda: types.SimpleNamespace(file_hash=None, members=None)
catalog.signed_sha1 = None
catalog.signed_by = lambda cat, certificate: certificate.read_bytes() in cat.read_bytes()
catalog.verify_release = lambda *args, **kwargs: None
sys.modules['check_catalogs'] = catalog
sys.argv.extend(['--catalog-evidence', 'fixture.json'])
check_repo = package.check_repo
original = Path({str(ROOT)!r})
fixture_head = {{
    package.RELEASE_README: {RELEASE_README!r},
    "scripts/settings-template.txt": (original / "scripts/settings-template.txt")
        .read_bytes(),
    **{{name: (original / name).read_bytes()
        for name in ("scripts/package.py", "scripts/gen_settings_txt.py",
                     "scripts/release-layout.txt")}},
}}
def check_fixture(root, sources):
    if {GIT_DIR is not None!r}:
        check_repo(root, {{name for name in sources
                          if name not in fixture_head or
                          (root / name).read_bytes() != fixture_head[name]}})
package.check_repo = check_fixture
sys.exit(package.main())
"""
            command = [sys.executable, "-I", "-c", launcher, script, *args]
        result = subprocess.run(command,
                                cwd=self.repo, capture_output=True, text=True,
                                env=env)
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        if message:
            self.assertIn(message, result.stderr)
        return result

    def stage(self, *args, **kwargs):
        return self.run_cli("--build-dir", self.build, "--out", self.output, *args, **kwargs)

    def check(self, *args, with_build=True, **kwargs):
        if with_build and "--release" in args and "--build-dir" not in args:
            args += ("--build-dir", self.build)
        return self.run_cli("--check", self.output, *args, **kwargs)

    def actual_inventory(self):
        files = sorted(path.relative_to(self.output).as_posix()
                       for path in self.output.rglob("*") if path.is_file()
                       and path != self.output / "SHA256.TXT")
        return "".join(
            f"{hashlib.sha256((self.output / name).read_bytes()).hexdigest()}  {name}\r\n"
            for name in files
        ).encode("ascii")

    def rehash(self):
        (self.output / "SHA256.TXT").write_bytes(self.actual_inventory())

    def assert_payload_mapping(self):
        self.assertEqual(
            {name: f"{entry.kind}:{entry.source}" for name, entry in layout(self.repo).items()},
            PAYLOAD,
        )

    def test_placeholder_is_refused(self):
        stub = bytes.fromhex("308200053003020100")
        (self.build / "platform/nt4/plati2c.sys").write_bytes(stub)
        self.stage("--allow-missing-draft", code=1, message="nt3-4/PLATI2C.SYS: a placeholder")

    def test_images_are_of_their_kind(self):
        good = (self.build / "platform/nt4/plati2c.sys").read_bytes()
        cat = b"0\x82\x03\x9a0\x82" + bytes(900)
        for bad in (cat, b"MZ" + bytes(62), good[:-1], good + b"x"):
            (self.build / "platform/nt4/plati2c.sys").write_bytes(bad)
            self.stage("--allow-missing-draft", code=1, message="nt3-4/PLATI2C.SYS: not a PE image")

    def test_images_cut_short_or_misplaced_are_refused(self):
        def put(data, at, value, size=4):
            data[at:at + size] = value.to_bytes(size, "little")
        ne = bytearray(stand_in(Path("a.drv"), b""))
        put(ne, 0x40 + 0x26, 0x80, 2)           # a resource table with one entry
        put(ne, 0xa0, 4, 2)                     # alignment shift
        put(ne, 0x40 + 0x24, 0x60, 2)
        put(ne, 0xa2, 0x8010, 2)
        put(ne, 0xa4, 1, 2)
        put(ne, 0xaa, 0x20, 2)
        put(ne, 0xac, 1, 2)
        ne += bytes(0x210 - len(ne))
        image_check("95/A.DRV", bytes(ne))
        le = bytearray(stand_in(Path("a.vxd"), b"xx"))
        put(le, 0x40 + 0x88, len(le))           # nonresident names after the pages
        put(le, 0x40 + 0x8c, 4)
        le += b"name"
        image_check("95/A.VXD", bytes(le))
        for path, data in (("95/A.DRV", ne[:-1]), ("95/A.VXD", le[:-1]),
                           ("nt3-4/A.SYS", stand_in(Path("a.sys"), b"", True)),
                           ("nt-x64/A.SYS", stand_in(Path("a.sys"), b""))):
            with self.subTest(path=path), self.assertRaises(ValueError):
                image_check(path, bytes(data))

    def test_cut_build_places_the_certificate_apart(self):
        cut = runpy.run_path(str(ROOT / "scripts/cut-build.py"))
        certificate = b"0\x82\x00\x050\x03stand-in certificate"
        with TemporaryDirectory(prefix="cut-test-") as temporary:
            temporary = Path(temporary)
            platform = temporary / "platform"
            for source, _ in cut["PLATFORM_FILES"]:
                (platform / "out" / source).parent.mkdir(parents=True, exist_ok=True)
                (platform / "out" / source).write_bytes(source.encode("ascii"))
            for source, _ in cut["PLATFORM_FOLDERS"]:
                (platform / "out" / source).mkdir(parents=True)
                (platform / "out" / source / "plati2c.sys").write_bytes(source.encode("ascii"))
            root = temporary / "repo"
            cut["place"](root, platform, certificate)
            self.assertEqual((root / "out/signing/rdchid.cer").read_bytes(), certificate)
            for source, name in cut["PLATFORM_FILES"]:
                self.assertEqual((root / "out" / name).read_bytes(), source.encode("ascii"))
            # The earlier script wrote the certificate over the last file
            # copied; that copy of it must stop.
            text = (ROOT / "scripts/cut-build.py").read_text(encoding="utf-8")
            altered = text.replace("certificate_place.write_bytes(certificate)", "destination.write_bytes(certificate)")
            self.assertNotEqual(altered, text)
            (temporary / "altered.py").write_text(altered, encoding="utf-8")
            old = runpy.run_path(str(temporary / "altered.py"))
            with self.assertRaises(SystemExit):
                old["place"](temporary / "other", platform, certificate)

    def test_complete_layout(self):
        self.assert_payload_mapping()
        self.stage("--release", "--include-optional", "RDCSKBD.INF")
        self.check("--release")
        self.assertEqual({path.relative_to(self.output).as_posix()
                          for path in self.output.rglob("*") if path.is_file()},
                         PAYLOAD.keys() - DRAFT_ONLY)
        self.assertEqual((self.output / "SHA256.TXT").read_bytes(), self.actual_inventory())
        self.assertEqual((self.output / "readme.txt").read_bytes(), RELEASE_README)
        text = (self.output / "SETTINGS.TXT").read_text(encoding="ascii")
        self.assertFalse(text.startswith("DRAFT"))
        self.assertIn("SMBus pinch needs the optional RDCSKBD.INF keyboard child",
                      " ".join(text.split()))
        for name, source in PAYLOAD.items():
            kind, path = source.split(":", 1)
            if kind == "generated" or name == "readme.txt" or name in DRAFT_ONLY:
                continue
            with self.subTest(path=name):
                root = self.build if kind == "build" else self.repo
                self.assertEqual((self.output / name).read_bytes(), (root / path).read_bytes())
        entries = layout(self.repo)
        hosted95 = (self.output / "95/RDCTOUCW.INF").read_bytes()
        self.assertIn(b"DriverVer   = " + DRIVER_VER, hosted95)
        for directive in (b"CatalogFile", b"LayoutFile", b"CopyFiles",
                          b"[DestinationDirs]", b"[SourceDisksFiles]", b"[SourceDisksNames]"):
            self.assertNotIn(directive, hosted95)
        self.assertIn(b"HKR,,NTMPDriver,,RDCTOUCH.SYS", hosted95)
        native98 = (self.output / "98-me/RDCTCH9X.INF").read_bytes()
        self.assertIn(b"HKR,,NTMPDriver,,RDCTOUCH.SYS", native98)
        for family in ("nt-x86", "nt-x64"):
            touch = (self.output / family / "RDCTOUCH.INF").read_bytes()
            self.assertIn(b"DriverVer   = " + DRIVER_VER, touch)
            self.assertIn(b"2 = %Provider%,,,\\AMD64", touch)
            self.assertEqual(entries[f"{family}/RDCSKBD.INF"].tag, "optional")

    def test_payload_mapping_rejects_swapped_architectures(self):
        path = self.repo / "scripts/release-layout.txt"
        manifest = path.read_bytes()
        for filename in (b"rdcsmb.sys", b"RDCSMB.INF", b"rdcsmb.cat"):
            x86 = b"host/nt/wdm/x86/rdcsmb/" + filename
            amd64 = b"host/nt/wdm/amd64/rdcsmb/" + filename
            manifest = manifest.replace(x86, b"SWAP").replace(amd64, x86).replace(b"SWAP", amd64)
        path.write_bytes(manifest)
        with self.assertRaises(AssertionError):
            self.assert_payload_mapping()

    def test_staging_readme(self):
        self.stage()
        readme = (self.output / "readme.txt").read_bytes()
        self.assertEqual(readme, RELEASE_README)        # a test kit has the release's
        self.assertIn(b"RDC WinHID", release_readme(ROOT))
        self.check("--release", code=1, message="SETTINGS.TXT: does not match the generated settings")

    def test_release_requires_readme_template(self):
        self.release_readme.unlink()
        self.stage("--release", code=1, message="release readme not written")
        self.assertFalse(self.output.exists())
        self.release_readme.write_bytes(RELEASE_README)
        self.stage("--release")
        self.release_readme.unlink()
        self.check("--release", code=1, message="release readme not written")

    def test_release_optional_keyboard_infs_default_to_omitted(self):
        self.stage("--release", "--include-optional", "RDCSMB.INF",
                   code=1, message="Unknown optional filename")
        self.stage("--release")
        self.check("--release")
        text = " ".join((self.output / "SETTINGS.TXT").read_text(encoding="ascii").split())
        self.assertNotIn("RDCSKBD.INF", text)
        self.assertIn("Pinch on SMBus pads is not available in this package.", text)
        for family in ("nt-x86", "nt-x64"):
            self.assertTrue((self.build / PAYLOAD[f"{family}/RDCSKBD.INF"][6:]).is_file())
            self.assertTrue((self.output / family / "RDCSMB.INF").is_file())
            self.assertFalse((self.output / family / "RDCSKBD.INF").exists())

    def test_draft_optional_keyboard_infs_default_to_included(self):
        self.stage()
        for family in ("nt-x86", "nt-x64"):
            self.assertTrue((self.output / family / "RDCSKBD.INF").is_file())
        self.output = self.output.with_name("draft-excluded")
        self.stage("--exclude-optional", "RDCSKBD.INF")
        text = (self.output / "SETTINGS.TXT").read_text(encoding="ascii")
        self.assertTrue(text.startswith("DRAFT\n"))
        self.assertNotIn("RDCSKBD.INF", text)
        for family in ("nt-x86", "nt-x64"):
            self.assertFalse((self.output / family / "RDCSKBD.INF").exists())

    def test_release_checks_reference_text_with_matching_hashes(self):
        self.stage("--release")
        for name, changed, expected in (
            ("readme.txt", b"Unrelated readme\r\n", "release template"),
            ("SETTINGS.TXT", b"", "generated settings"),
        ):
            with self.subTest(file=name):
                path = self.output / name
                original = path.read_bytes()
                path.write_bytes(changed)
                self.rehash()
                self.check("--release", code=1, message=f"{name}: does not match the {expected}")
                path.write_bytes(original)
        self.rehash()
        self.check("--release")

    @unittest.skipUnless(GIT_DIR, HISTORY_REQUIRED)
    def test_release_rejects_dirty_settings_inputs_even_if_output_matches(self):
        self.stage("--release")
        self.check("--release", "--repo-root", self.repo, script_root=ROOT)
        for name in (
            "scripts/release-layout.txt",
            "scripts/settings-template.txt",
            "src/include/rdchset.tsv",
            "src/include/touch-settings.tsv",
            "docs/using/nt-settings.md",
            "docs/using/rdchid-options.md",
            "src/wdm/rdctouch.inf",
            "src/wdm/usbpad/rdcutpad.inf",
        ):
            with self.subTest(input=name):
                path = self.repo / name
                original = path.read_bytes()
                if name.endswith("touch-settings.tsv"):
                    changed = original.replace(b"Enable sideways scrolling.",
                                               b"Enable horizontal scrolling.")
                    self.assertNotEqual(changed, original)
                else:
                    changed = original + b"\r\n"
                path.write_bytes(changed)
                try:
                    self.regenerate_release_settings()
                    result = self.check("--release", "--repo-root", self.repo, script_root=ROOT,
                                        code=1, message="Repository files differ from HEAD:")
                    self.assertIn(name, result.stderr)
                finally:
                    path.write_bytes(original)

    def regenerate_release_settings(self):
        files = collect(self.repo, self.build, layout(self.repo), False, True)
        (self.output / "SETTINGS.TXT").write_bytes(files["SETTINGS.TXT"])
        self.rehash()

    @unittest.skipUnless(GIT_DIR, HISTORY_REQUIRED)
    def test_release_rejects_untracked_settings_input_even_if_output_matches(self):
        self.stage("--release")
        name = "docs/using/untracked-package-fixture.md"
        copyfile(self.repo / "docs/using/nt-settings.md", self.repo / name)
        table = self.repo / "src/include/rdchset.tsv"
        table.write_bytes(table.read_bytes().replace(b"docs/using/nt-settings.md", name.encode("ascii")))
        self.regenerate_release_settings()
        self.check("--release", code=1, message=f"Repository files absent from HEAD: {name}")

    def test_touch_images_match_combined_package(self):
        compiler_outputs = {
            "95/RDCTOUCH.SYS": "host/wdm/x86/rdctouch/rdctouch.sys",
            "98-me/RDCTOUCH.SYS": "host/wdm/x86/rdctouch/rdctouch.sys",
            "nt3-4/RDCTOUCH.SYS": "host/wdm/x86/rdctouch/rdctouch.sys",
            "nt-x86/RDCTOUCH.SYS": "host/wdm/x86/rdctouch/rdctouch.sys",
            "nt-x64/AMD64/RDCTOUCH.SYS": "host/wdm/amd64/rdctouch/rdctouch.sys",
        }
        for source in compiler_outputs.values():
            path = self.build / source
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(stand_in(path, source.encode("ascii"), "amd64" in source))
        self.stage("--release")
        for name, source in compiler_outputs.items():
            with self.subTest(image=name):
                path = self.output / name
                combined = (self.build / PAYLOAD[name][6:]).read_bytes()
                self.assertEqual(path.read_bytes(), combined)
                path.write_bytes((self.build / source).read_bytes())
                self.rehash()
                self.check("--release", "--build-dir", self.build, code=1,
                           message=f"{name}: does not match the combined RDCTOUCH package")
                path.write_bytes(combined)
        self.rehash()
        self.check("--release", "--build-dir", self.build)
        manifest = self.repo / "scripts/release-layout.txt"
        x86 = "nt-x86/RDCTOUCH.SYS"
        manifest.write_bytes(manifest.read_bytes().replace(
            PAYLOAD[x86].encode("ascii"), ("build:" + compiler_outputs[x86]).encode("ascii")))
        self.output = self.output.with_name("mismatched-touch")
        self.stage("--release", code=1,
                   message=f"{x86}: does not match the combined RDCTOUCH package")
        self.assertFalse(self.output.exists())

    def test_missing_required_build_file(self):
        (self.build / "9x/RDCHID.VXD").unlink()
        self.stage("--allow-missing-draft", code=1, message="Missing required file: 95/RDCHID.VXD")
        self.assertFalse(self.output.exists())

    def test_missing_required_package_file_with_matching_hashes(self):
        self.stage()
        (self.output / "95/RDCHID.VXD").unlink()
        self.rehash()
        self.check(code=1, message="Missing required file: 95/RDCHID.VXD")

    def test_extra_file_with_matching_hashes(self):
        self.stage()
        (self.output / "95/EXTRA.EXE").write_bytes(b"extra")
        self.rehash()
        self.check(code=1, message="Unexpected file: 95/EXTRA.EXE")

    def test_changed_byte(self):
        self.stage()
        path = self.output / "nt3-4/RDCPS2.SYS"
        path.write_bytes(path.read_bytes()[:-1] + b"X")
        self.check(code=1, message="SHA256.TXT does not match")

    def test_missing_checksum_entry(self):
        self.stage()
        path = self.output / "SHA256.TXT"
        path.write_bytes(b"".join(path.read_bytes().splitlines(keepends=True)[1:]))
        self.check(code=1, message="SHA256.TXT does not match")

    def test_unsorted_inventory(self):
        self.stage()
        path = self.output / "SHA256.TXT"
        path.write_bytes(b"".join(reversed(path.read_bytes().splitlines(keepends=True))))
        self.check(code=1, message="SHA256.TXT does not match")

    def test_extra_empty_folder(self):
        self.stage()
        (self.output / "nt-x86" / "AMD64").mkdir()
        self.check(code=1, message="Unexpected folder: nt-x86/AMD64")

    def test_missing_program(self):
        (self.build / "host/nt/setup/nt-x64/RDCH64.EXE").unlink()
        self.stage("--allow-missing-draft", code=1, message="Missing required file: nt-x64/RDCH64.EXE")
        self.assertFalse(self.output.exists())

    def test_release_requires_programs(self):
        cases = (
            ("host/nt/setup/nt-x64/RDCH64.EXE", "nt-x64/RDCH64.EXE"),
            ("win32/RDCHCF32.EXE", "tools/RDCHCF32.EXE"),
            ("win32/RDCHCFN.EXE", "nt3-4/RDCHCFN.EXE"),
            ("host/win32/rdchmon/RDCHMON.EXE", "nt3-4/RDCHMON.EXE"),
        )
        for index, (source, name) in enumerate(cases):
            with self.subTest(name=name):
                self.output = self.output.with_name(f"missing-program-{index}")
                self.stage()
                path = self.build / source
                parked = path.rename(path.with_suffix(".missing"))
                try:
                    (self.output / name).unlink()
                    self.rehash()
                    self.check("--release", code=1, message=f"Missing required file: {name}")
                finally:
                    parked.rename(path)

    def test_stamped_nt_catalogs(self):
        with patch.object(sys, "path", [str(ROOT / "src/nt"), *sys.path]):
            import build_wdm

        def assert_one_catalog(name, content):
            self.assertEqual(len(version_values(name, content)["catalogfile"]), 1,
                             f"{name}: expected one CatalogFile in [Version]")

        stamped = self.build / "stamped"
        with (patch.object(build_wdm, "compile_image", return_value=()),
              patch.object(build_wdm, "run"),
              patch.object(build_wdm, "check_forbidden_symbols"),
              patch.object(build_wdm.build, "scan_map"),
              patch.object(build_wdm.smbaudit, "check_wdm"),
              redirect_stdout(StringIO())):
            for arch in ("x86", "amd64"):
                for image in build_wdm.IMAGES:
                    (stamped / arch / image.name).mkdir(parents=True)
                    build_wdm.build_image(None, image, arch, self.build / "kit", stamped)
        expected = {name for name in NT_CATALOGS if name not in ("RDCTOUCH.INF", "RDCTCHU.INF", "PLATI2C.INF")}
        for arch in ("x86", "amd64"):
            with self.subTest(arch=arch):
                paths = list((stamped / arch).glob("*/*.INF"))
                self.assertCountEqual((path.name for path in paths), expected)
                for path in paths:
                    original = (ROOT / "src/nt/inf" / path.name).read_bytes()
                    actual = path.read_bytes()
                    version = re.search(rb"(?m)^DriverVer=(.+)\r$", actual)[1]
                    self.assertRegex(version, rb"^[0-9]{2}/[0-9]{2}/[0-9]{4},[0-9.]+$")
                    individual = path.with_suffix(".cat").name.lower()
                    catalog = individual if arch == "x86" else NT_CATALOGS[path.name]
                    expected_inf = original.replace(b"@DRIVER_VER@", version)
                    if arch == "amd64":
                        self.assertEqual(path.parent.name + ".cat", catalog)
                        expected_inf = expected_inf.replace(
                            b"CatalogFile = " + individual.encode("ascii"),
                            b"CatalogFile = " + catalog.encode("ascii"))
                    self.assertEqual(actual, expected_inf)
                    assert_one_catalog(path.name, actual)
                    declaration = b"CatalogFile = " + catalog.encode("ascii") + b"\r\n"
                    duplicate = actual.replace(declaration, declaration * 2, 1)
                    with self.assertRaisesRegex(AssertionError, r"expected one CatalogFile"):
                        assert_one_catalog(path.name, duplicate)

    def test_decorated_catalogs_in_release_and_draft(self):
        self.stage("--release")
        for family, decoration in (("nt-x86", "NTx86"), ("nt-x64", "NTamd64")):
            name = f"{family}/RDCPS2.INF"
            staged = self.output / name
            source = self.build / PAYLOAD[name][6:]
            original = source.read_bytes()
            declaration = b"CatalogFile = rdcps2.cat\r\n"
            for suffix in (decoration, "NTcustom.6.1"):
                for catalog in ("absent.cat", "rdcsmb.cat", "rdcps2.cat"):
                    with self.subTest(family=family, suffix=suffix, catalog=catalog):
                        decorated = f"  cAtAlOgFiLe.{suffix} = {catalog} ; fixture\r\n".encode("ascii")
                        modified = original.replace(declaration, declaration + decorated)
                        source.write_bytes(modified)
                        staged.write_bytes(modified)
                        self.rehash()
                        self.check("--release", code=1, message=f"{name}: decorated CatalogFile")
            source.write_bytes(original.replace(
                declaration, f"CatalogFile.{decoration} = absent.cat\r\n".encode("ascii")))

        self.output = self.output.with_name("draft-decorated")
        self.stage()
        self.check()
        for family in ("nt-x86", "nt-x64"):
            data = (self.output / family / "RDCPS2.INF").read_bytes()
            self.assertNotIn(b"catalogfile", data.lower())

    def test_release_refuses_the_test_signer(self):
        for name in ("nt-x64/rdchid.cer", "nt-x86/rdcps2.cat"):
            with self.subTest(file=name):
                path = self.build / PAYLOAD[name][6:]
                original = path.read_bytes()
                path.write_bytes(original + b" rdc-winhid guest test ")
                self.stage("--release", code=1, message=f"{name}: signed with the test certificate")
                path.write_bytes(original)

    def test_release_refuses_another_signer(self):
        path = self.build / PAYLOAD["nt-x64/rdchid.cer"][6:]
        path.write_bytes(b"another certificate")
        self.stage("--release", code=1, message="not signed with nt-x64/rdchid.cer")

    def test_release_refuses_a_draft_only_file(self):
        self.stage("--release")
        name = "nt-x64/RDCHID.CPL"
        (self.output / name).write_bytes((self.build / PAYLOAD[name][6:]).read_bytes())
        self.rehash()
        self.check("--release", code=1, message=f"{name}: draft-only file in a release")

    def test_release_requires_catalog(self):
        catalogs = {name: source[6:] for name, source in PAYLOAD.items() if name.endswith(".cat")}
        for name, source in catalogs.items():
            with self.subTest(file=name):
                path = self.build / source
                original = path.read_bytes()
                path.unlink()
                self.stage("--release", code=1, message=f"Missing signed file: {name}")
                path.write_bytes(original)
        for source in set(catalogs.values()):
            (self.build / source).unlink()
        self.stage()
        self.check()
        for name, catalog in NT_RELEASE_CATALOGS.items():
            original = (self.build / PAYLOAD[name][6:]).read_bytes()
            self.assertEqual((self.output / name).read_bytes(),
                             original.replace(f"CatalogFile = {catalog}\r\n".encode("ascii"), b""))

    def test_release_catalog_version_section(self):
        self.stage("--release", "--include-optional", "RDCSKBD.INF")
        for name, catalog in NT_RELEASE_CATALOGS.items():
            path = self.output / name
            original = path.read_bytes()
            declaration = f"CatalogFile = {catalog}\r\n".encode("ascii")
            self.assertIn(declaration, original)
            removed = original.replace(declaration, b"")
            expected_catalog = f"{name}: expected CatalogFile = {catalog} in [Version]"
            wrong = "rdcps2.cat" if catalog == "rdcsmb.cat" else "rdcsmb.cat"
            wrong_declaration = f"CatalogFile = {wrong}\r\n".encode("ascii")
            cases = [
                (removed, expected_catalog),
                (original.replace(declaration, declaration * 2), expected_catalog),
                (removed + b"\r\n[Strings]\r\n" + declaration,
                 f"{name}: CatalogFile must be in [Version]"),
                (original.replace(declaration, wrong_declaration), expected_catalog),
            ]
            for modified, error in cases:
                with self.subTest(file=name, error=error):
                    path.write_bytes(modified)
                    self.rehash()
                    self.check("--release", code=1, message=error)
            path.write_bytes(original)
        for name in (name for name in PAYLOAD if name.endswith(".cat")):
            path = self.output / name
            original = path.read_bytes()
            path.write_bytes(b"")
            self.rehash()
            self.check("--release", code=1, message=f"{name}: empty catalog")
            path.write_bytes(original)
        self.rehash()
        self.check("--release")

    def test_release_rejects_inf_without_catalog_or_manifest_row(self):
        self.stage("--release")
        manifest = self.repo / "scripts/release-layout.txt"
        rows = manifest.read_bytes()
        for family in ("nt-x86", "nt-x64"):
            with self.subTest(family=family):
                name = f"{family}/RDCPS2.INF"
                catalog = self.output / family / "rdcps2.cat"
                catalog_data = catalog.read_bytes()
                catalog.unlink()
                manifest.write_bytes(b"".join(
                    line for line in rows.splitlines(keepends=True)
                    if line.split()[:2] != [family.encode("ascii"), b"rdcps2.cat"]))
                staged = self.output / name
                source = self.build / PAYLOAD[name][6:]
                originals = {path: path.read_bytes() for path in (staged, source)}
                for path, original in originals.items():
                    path.write_bytes(original.replace(b"CatalogFile = rdcps2.cat\r\n", b""))
                self.rehash()
                self.check("--release", code=1, message=f"{name}: expected CatalogFile")
                for path, original in originals.items():
                    path.write_bytes(original)
                self.rehash()
                self.check("--release", code=1, message=f"{name}: missing catalog rdcps2.cat")
                catalog.write_bytes(catalog_data)
                manifest.write_bytes(rows)

    def test_release_rejects_catalog_from_another_source_package(self):
        self.stage("--release")
        manifest = self.repo / "scripts/release-layout.txt"
        rows = manifest.read_bytes()
        for family, arch in (("nt-x86", "x86"), ("nt-x64", "amd64")):
            with self.subTest(family=family):
                source = f"host/nt/wdm/{arch}/rdcps2/rdcps2.cat"
                wrong = f"host/nt/wdm/{arch}/rdcsmb/rdcps2.cat"
                manifest.write_bytes(rows.replace(source.encode(), wrong.encode()))
                copyfile(self.build / source, self.build / wrong)
                self.check("--release", code=1,
                           message=f"{family}/RDCPS2.INF: rdcps2.cat must be a signed row from the same package")

    def test_release_requires_signed_manifest_tag_for_catalog(self):
        self.stage("--release")
        manifest = self.repo / "scripts/release-layout.txt"
        rows = manifest.read_bytes()
        for family in ("nt-x86", "nt-x64"):
            with self.subTest(family=family):
                row = rb"(?m)^(" + family.encode("ascii") + rb" +rdcps2\.cat .* )signed\r$"
                manifest.write_bytes(re.sub(row, rb"\g<1>required\r", rows))
                self.check("--release", code=1,
                           message=f"{family}/RDCPS2.INF: rdcps2.cat must be a signed row from the same package")

    def test_release_rejects_missing_staged_catalog(self):
        self.stage("--release")
        for family in ("nt-x86", "nt-x64"):
            with self.subTest(family=family):
                name = f"{family}/rdcps2.cat"
                catalog = self.output / name
                original = catalog.read_bytes()
                catalog.unlink()
                self.rehash()
                self.check("--release", code=1, message=f"Missing signed file: {name}")
                catalog.write_bytes(original)

    def test_release_accepts_quoted_catalog_name(self):
        inf = self.build / PAYLOAD["nt-x86/RDCPS2.INF"][6:]
        inf.write_bytes(inf.read_bytes().replace(
            b"CatalogFile = rdcps2.cat\r\n", b'  catalogFILE = "RDCPS2.CAT" ; fixture\r\n'))
        self.stage("--release")
        self.check("--release")

    def test_release_rejects_malformed_driver_ver_with_matching_hashes(self):
        self.stage("--release")
        for name in ("nt-x64/RDCTOUCH.INF", "nt-x86/RDCPS2.INF"):
            path = self.output / name
            original = path.read_bytes()
            stamp, version = DRIVER_VER.split(b",", 1)
            for invalid in (b"invalid", b"1/" + stamp[3:] + b"," + version,
                            b"13/" + stamp[3:] + b"," + version, stamp + b",1.0.0",
                            stamp + b",1.0.0.x", stamp + b", " + version):
                with self.subTest(file=name, driver_ver=invalid):
                    path.write_bytes(original.replace(DRIVER_VER, invalid))
                    self.rehash()
                    self.check("--release", code=1,
                               message=f"{name}: expected stamped DriverVer in [Version]")
            path.write_bytes(original)
        self.rehash()
        self.check("--release")

    def test_manifest_traversal(self):
        root = self.build.parent
        scripts = root / "scripts"
        scripts.mkdir()
        manifest = scripts / "release-layout.txt"
        for row in (
            "../95 FILE.EXE build:9x/RDCHID.VXD required",
            "95 FILE.EXE build:../outside/FILE.EXE required",
            "95 FILE.EXE repo:C:/outside/FILE.EXE required",
            r"95 FILE.EXE build:9x\..\FILE.EXE required",
        ):
            with self.subTest(row=row):
                manifest.write_text(row + "\nroot SHA256.TXT generated:sha256 required\n",
                                    encoding="ascii")
                with self.assertRaisesRegex(ValueError, "Invalid manifest path"):
                    layout(root)

    def test_checksum_traversal(self):
        self.stage()
        outside = self.output.parent / "outside.txt"
        outside.write_bytes(b"outside\r\n")
        checksum = self.output / "SHA256.TXT"
        traversal = hashlib.sha256(outside.read_bytes()).hexdigest()
        checksum.write_bytes(f"{traversal}  ../outside.txt\r\n".encode("ascii") +
                             checksum.read_bytes())
        self.check(code=1, message="SHA256.TXT does not match")

    def make_link(self, link, target, directory=False):
        try:
            link.symlink_to(target, target_is_directory=directory)
        except (OSError, NotImplementedError) as error:
            self.skipTest(f"Cannot create a {'directory' if directory else 'file'} symlink: {error}")

    def make_junction(self, link, target, followed=True):
        result = subprocess.run(["cmd.exe", "/d", "/c", "mklink", "/J", str(link), str(target)],
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.addCleanup(link.rmdir)
        if not followed:
            return
        try:
            os.listdir(link)
        except OSError as error:
            if error.winerror != 448:
                raise
            self.skipTest(f"Windows refuses to follow a junction in this session: {error}")

    def test_build_source_symlink(self):
        path = self.build / "9x/RDCHID.VXD"
        target = path.rename(path.with_suffix(".real"))
        self.make_link(path, target)
        self.stage(code=1, message="Redirected source:")

    def test_repo_source_symlink(self):
        root = self.build.parent / "linked-repo"
        scripts = root / "scripts"
        scripts.mkdir(parents=True)
        (scripts / "release-layout.txt").write_bytes(
            b"root readme.txt repo:scripts/readme-release-template.txt required\r\n"
            b"root SHA256.TXT generated:sha256 required\r\n")
        template = scripts / "readme-release-template.txt"
        target = template.with_suffix(".real")
        target.write_bytes(b"DRAFT\r\n")
        self.make_link(template, target)
        with self.assertRaisesRegex(ValueError, "Redirected source:"):
            collect(root, self.build, layout(root), False)

    @unittest.skipUnless(os.name == "nt", "Windows junctions require mklink /J")
    def test_build_source_junction(self):
        path = self.build / "9x"
        # Keep the target inside the build root so resolution alone cannot reject it.
        target = path.rename(path.with_name("original-9x"))
        self.make_junction(path, target)
        self.stage(code=1, message="Redirected source:")

    def test_source_path_outside_build_root(self):
        outside = self.build.parent / "outside.vxd"
        outside.write_bytes(b"outside")
        with self.assertRaisesRegex(ValueError, "Redirected source:"):
            source_path(self.build, "../outside.vxd")

    @unittest.skipUnless(os.name == "nt", "Windows junctions require mklink /J")
    def test_redirected_output_root(self):
        self.stage()
        path = self.output
        target = path.rename(path.with_name("moved-release"))
        self.make_junction(path, target)
        self.check(code=1, message="Redirected package path:")

    def test_source_escapes_build_root(self):
        path = self.build / "9x/RDCHID.VXD"
        target = path.rename(self.build.parent / "outside.vxd")
        self.make_link(path, target)
        self.stage(code=1, message="Redirected source:")

    def test_linked_output_file(self):
        self.stage()
        path = self.output / "nt3-4/RDCPS2.SYS"
        target = path.rename(self.output.parent / "rdcps2.sys")
        self.make_link(path, target)
        self.check(code=1, message="Redirected package entry: nt3-4/RDCPS2.SYS")

    def test_output_file_link_metadata(self):
        self.stage()
        linked = self.output / "nt3-4/RDCPS2.SYS"
        original = Path.lstat

        def lstat(path):
            if path == linked:
                return SimpleNamespace(st_mode=stat.S_IFLNK)
            return original(path)

        with patch.object(Path, "lstat", lstat):
            with self.assertRaisesRegex(ValueError, "Redirected package entry: nt3-4/RDCPS2.SYS"):
                verify(self.output, layout(ROOT))

    def test_linked_output_directory(self):
        self.stage()
        path = self.output / "nt3-4"
        target = path.rename(self.output.parent / "moved")
        if os.name == "nt":
            self.make_junction(path, target, followed=False)
        else:
            self.make_link(path, target, directory=True)
        self.check(code=1, message="Redirected package entry: nt3-4")

    def test_missing_template(self):
        root = self.build.parent
        scripts = root / "scripts"
        scripts.mkdir()
        (scripts / "release-layout.txt").write_bytes(
            b"root readme.txt repo:scripts/readme-release-template.txt required\r\n"
            b"root SHA256.TXT generated:sha256 required\r\n")
        with self.assertRaisesRegex(ValueError, "Missing required file: readme.txt"):
            collect(root, self.build, layout(root), False)

    def test_text_mutations_with_matching_hashes(self):
        self.stage()
        for bad, message in ((b"\xff\r\n", "ASCII"), (b"test\n", "CRLF"),
                             (b"test\r\r\n", "CRLF"), (b"test", "CRLF")):
            with self.subTest(bad=bad):
                (self.output / "readme.txt").write_bytes(bad)
                self.rehash()
                self.check(code=1, message=f"readme.txt: expected {message}")

    def test_determinism(self):
        self.stage()
        first = (self.output / "SHA256.TXT").read_bytes()
        self.stage()
        self.assertEqual((self.output / "SHA256.TXT").read_bytes(), first)
        self.output = self.output.with_name("second")
        self.stage()
        self.assertEqual((self.output / "SHA256.TXT").read_bytes(), first)

    def test_wrap_preserves_hyphenated_words(self):
        prefix = "x" * 65
        self.assertEqual(wrapped(f"{prefix} touch-screen-settings"),
                         [prefix, "  touch-screen-settings"])

    def test_table_meanings_collapse_double_spaces(self):
        self.assertEqual(table_meanings("| `Option` | 0 | 0..1 | First.  Second. |"),
                         {"Option": "First. Second."})

    def test_release_requires_build_dir(self):
        self.stage("--release")
        self.check("--release", with_build=False, code=1, message="--release requires --build-dir")

    def test_release_checks_payload_against_sources(self):
        self.stage("--release")
        for name, changed, kind in (
            ("nt-x64/RDCPS2.SYS", None, "build"),
            ("nt-x86/RDCHIDI.INF", None, "build"),
            ("95/RDCMOU.INF", None, "repo"),
        ):
            with self.subTest(name=name):
                path = self.output / name
                original = path.read_bytes()
                mutation = changed or original.replace(b"(RDC)", b"(XYZ)")
                if name.endswith(".SYS"):
                    mutation = original[:-1] + b"X"      # another build of the same kind
                self.assertNotEqual(original, mutation)
                path.write_bytes(mutation)
                self.rehash()
                self.check("--release", code=1, message=f"{name}: does not match {kind} source")
                path.write_bytes(original)
        self.rehash()
        self.check("--release")

    @unittest.skipUnless(GIT_DIR, HISTORY_REQUIRED)
    def test_release_rejects_dirty_repo_source_even_if_payload_matches(self):
        self.stage("--release")
        source = self.repo / "src/vxd/inf/RDCMOU.INF"
        changed = source.read_bytes() + b"; fixture change\r\n"
        source.write_bytes(changed)
        for family in ("95", "98-me"):
            (self.output / family / source.name).write_bytes(changed)
        self.rehash()
        self.check("--release", code=1, message="Repository files differ from HEAD:")

    def test_release_reports_missing_git(self):
        with patch("package.subprocess.run", side_effect=FileNotFoundError):
            with self.assertRaisesRegex(ValueError, "git is not available"):
                check_repo(self.repo, {"LICENSE"})

    def test_settings_wording_gate(self):
        self.stage("--release")
        self.settings_template.write_bytes(self.draft_settings)
        self.check("--release", code=1, message="settings wording not approved")
        self.output = self.output.with_name("draft-settings")
        self.stage("--release", code=1, message="settings wording not approved")
        self.stage()
        self.assertTrue((self.output / "SETTINGS.TXT").read_bytes().startswith(b"DRAFT\r\n"))

    def test_inventory_requires_two_spaces(self):
        self.stage()
        inventory = self.output / "SHA256.TXT"
        inventory.write_bytes(inventory.read_bytes().replace(b"  ", b" *"))
        self.check(code=1, message="SHA256.TXT does not match")

    def test_scripts_readme_retains_original_paragraphs(self):
        readme = (ROOT / "scripts/README.md").read_text(encoding="ascii")
        for paragraph in (README_HEADING, README_CATALOG):
            self.assertIn(paragraph, readme.strip().split("\n\n"))
        self.assertIn("python -I scripts/test_package.py", readme)
        record = ROOT / "docs/testing/release-layout-host.md"
        self.assertIn("python -I scripts/test_package.py", record.read_text(encoding="ascii"))

    def test_settings_template_indentation(self):
        self.stage("--release")
        lines = (self.output / "SETTINGS.TXT").read_text(encoding="ascii").splitlines()
        for line in (
            r"  \Parameters. The input drivers fall back to the service key for",
            "  missing values. Restart the driver or Windows after editing.",
            "  on systems without notification.",
            "  Default: Internet Explorer_Server,_WwG,EXCEL7,MozillaWindowClass,",
            "  OperaWindowClass (one comma-separated value).",
            "  Restart the I2C device or Windows after changing touch settings.",
            "  RDCHIDI and, on Windows 2000 to 7, RDCTOUCH use the machine-wide NT",
            "  service Parameters for the named image. On Windows 95, 98 and Me,",
            "  Restart RDCHIDI after editing its settings.",
            "  To apply TouchNative or TouchNativeAuto, restart the USB device. On",
            "  Windows XP to 7, also uninstall its HID devices in Device Manager, hidden",
            "  ones too, then plug it in again.",
        ):
            with self.subTest(line=line):
                self.assertTrue(line in lines, f"Missing indented line: {line!r}")

    def test_host_record_current_count(self):
        record = (ROOT / "docs/testing/release-layout-host.md").read_text(encoding="ascii")
        current, history_heading, history = record.partition("## History\n")
        self.assertTrue(history_heading)
        count = unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__]).countTestCases()
        self.assertEqual(re.findall(r"(\d+) tests", current), [str(count)])
        self.assertIn("The amd64 WDM build stamped", history)

    def test_manifest_catalog_tag_alignment(self):
        manifest = (self.repo / "scripts/release-layout.txt").read_text(encoding="ascii")
        columns = {line.split()[1]: line.rindex("signed") for line in manifest.splitlines()
                   if line.startswith("nt-x86 ") and line.endswith(" signed")}
        self.assertEqual(columns["rdchidi.cat"], columns["rdcsmb.cat"])

    def test_settings(self):
        self.stage()
        data = (self.output / "SETTINGS.TXT").read_bytes()
        self.assertTrue(data.endswith(b"\r\n"))
        self.assertNotRegex(data.replace(b"\r\n", b""), rb"[\r\n]")
        lines = data.decode("ascii").splitlines()
        for line in lines:
            self.assertLess(len(line), 80, line)
        for table in ("rdchset.tsv", "touch-settings.tsv"):
            for row in read_rows(ROOT / "src/include" / table):
                name = row["name"]
                if row.get("reader") == "later" or name in {"SerialTouch", "SerialDevice"}:
                    self.assertNotIn(name, data.decode("ascii"))
                    continue
                expected_count = 2 if name in {
                    "XButtons", "AutoScrollSpeed", "NoAutoScroll"
                } else 1
                self.assertEqual(sum(bool(re.match(rf"^{re.escape(name)}\s", line))
                                     for line in lines), expected_count, name)
        for expected in (
            'Options                 string ""                  -',
            "Ps2Poll                 u32    0                   0..1",
            "  9x default: 1 (REG_BINARY or REG_DWORD).",
            "  9x default: 1500 (REG_BINARY or REG_DWORD).",
            "  NT images: RDCPS2, RDCSMB, RDCHIDI",
            "  Storage: NT service Parameters (machine-wide).",
            r"  Storage: HKCU\Software\RDC\WinHid (per-user).",
            r"  Storage: HKLM\Software\RDC\WinHid (machine-wide).",
            "TouchNativeAuto         u32    By USB model        0..1",
            "  RDCHIDI always translates input, even with native selected.",
        ):
            self.assertIn(expected, lines)
        self.assertRegex(data.decode("ascii"),
                         r"DebugLevel[^\r\n]*\r\n(?: +[^\r\n]*\r\n)*"
                         r" +Also read by RDCHID\.VXD on 95, 98 and Me")
        self.assertRegex(data.decode("ascii"), r"TouchHoldTime\s+u32\s+900\s+0 or 200\.\.5000")
        text = data.decode("ascii")
        feedback = lines.index("TouchFeedback           u32    1                   0..1")
        self.assertEqual(lines[feedback + 1], "  Reads: RDCTOUCH")
        self.assertEqual(lines[feedback + 2].strip(),
                         "Reserved for visual feedback. It has no effect yet.")
        self.assertRegex(text, r"XButtons\s+dword\s+See below")
        self.assertIn("Default: 1 on Windows NT 3.x and 4.0, 0 on Windows 2000 to 7.", text)
        for family in ("95", "98-me", "nt3-4", "nt-x86", "nt-x64"):
            self.assertRegex(text.split("NT input and helper settings")[0],
                             rf"(?m)^\s*{family} +.+screen and pen\r$")
        wheel = text.split("Windows 95, 98 and Me wheel settings", 1)[1].split(
            "Screen and pen settings", 1)[0]
        self.assertIn("RDCWHL.EXE reads WIN.INI [WinWheel] at startup.", wheel)
        self.assertEqual(
            [line for line in wheel.splitlines() if re.match(r"^\w+ +(?:int|string) ", line)],
            [
                "Lines                   int    3                   1..20",
                "Invert                  int    0                   0..1",
                "AutoScroll              int    1                   0..1",
                "XButtons                int    1                   0..1",
                "AutoScrollSpeed         int    100                 10..1000",
                "NoAutoScroll            string See below           -",
            ],
        )
        wheel_prose = " ".join(wheel.split())
        for meaning in (
            "Scroll lines per wheel notch for fallback scroll messages.",
            "Native wheel dispatch bypasses Lines.", "reverse the wheel direction.",
            "A wheel click in a window with scroll bars starts autoscroll",
            "Alt+Left and Alt+Right.", "Autoscroll speed in percent.",
            "Comma-separated window classes that receive the middle button themselves.",
            "Internet Explorer_Server,_WwG,EXCEL7,MozillaWindowClass, OperaWindowClass",
        ):
            self.assertIn(meaning, wheel_prose)
        prose = " ".join(text.split())
        self.assertIn("To apply TouchNative or TouchNativeAuto, restart the USB device. On "
                      "Windows XP to 7, also uninstall its HID devices in Device Manager, "
                      "hidden ones too, then plug it in again.", prose)
        self.assertIn("INF defaults: 1 on Windows 7 client, 0 on fallback models.", prose)
        self.assertIn("SMBus pinch needs the optional RDCSKBD.INF keyboard child.", prose)
        self.assertNotRegex(text, r"docs/using|project documentation|TWC_RELOAD|Set level|"
                                  r"host levels|nt3,nt4|w2k-7|child\.  On|7\.  Pinch")
        self.assertIn("Before Vista, RDCHIDI touch-screen horizontal scrolling needs RDCHMON. "
                      "The driver drops it when RDCHMON is absent or WheelMode is 1.", prose)
        self.assertNotIn("rdchid-options.md", text)
        self.assertEqual(text.count("9x log levels:"), 1)
        self.assertRegex(text, r"DebugLevel[^\r\n]*\r\n(?: +[^\r\n]*\r\n)*"
                               r" +9x log levels: 0 off, 1 errors")
        self.assertIn(
            "Three- and four-finger actions: 0 none, 1 middle click, 2 Alt + Tab, "
            "3 Alt + Shift + Tab, 4 Ctrl + Esc, 5 Windows + D, 6 Alt + Left, "
            "7 Alt + Right, 8 Alt + F4, 9 Windows + Tab, 10 right click.",
            " ".join(text.split()),
        )


if __name__ == "__main__":
    if GIT_DIR is None:
        print("SKIP package history checks: " + HISTORY_REQUIRED, flush=True)
    unittest.main()
