# SPDX-License-Identifier: GPL-2.0-or-later
"""Catalog release fixtures with a fake catalog and destination OS evidence."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess
import sys
from tempfile import mkstemp

ROOT = Path(__file__).resolve().parents[4]
SCRIPTS = ROOT / "scripts"
sys.path.insert(0, str(SCRIPTS))
import package
from package import version_values
from stand_in import stand_in
from unittest.mock import patch

NAMES = ("RDCPS2", "RDCSMB", "RDCSMOU", "RDCHIDI", "RDCHIDK", "RDCHIDM", "RDCSKBD")
ROWS = ("2000-SP4", "XP-SP3", "Server2003-SP2", "Vista-SP2", "7-SP1")
TARGETS = ("XP_X86", "Server2003_X86", "Vista_X86", "7_X86")


def rejected(action, expected):
    try:
        action()
    except ValueError as error:
        assert expected in str(error), f"Accepted invalid evidence: {expected}; got {error}"
    else:
        raise AssertionError(f"Accepted invalid evidence: {expected}")


def s5_catalog_hashes(check, work):
    cat, inf, sysfile = [work / name for name in ("rdcps2.cat", "RDCPS2.INF", "rdcps2.sys")]
    for path in (cat, inf, sysfile):
        path.write_bytes(path.name.encode("ascii"))
    paths = (inf, sysfile)
    digests = {path: hashlib.sha1(path.read_bytes()).hexdigest() for path in paths}
    for row in ROWS:
        signatures = {"sha1-signature"}
        accepted = {"sha1-signature"}
        members = set(digests.values())

        def verify():
            check["verify_catalog"](cat, paths, row, lambda path: (
                hashlib.sha1(path.read_bytes()).hexdigest()), lambda _: members,
                lambda _: signatures, {(row, cat.name): (check["package_digest"](
                    cat, paths), accepted)})

        verify()
        # The SHA-256 signature of a dual-signed catalog is filtered by the
        # inspector. It cannot substitute for the SHA-1 signature on this OS.
        accepted.add("sha256-signature")
        verify()
        signatures.clear()
        rejected(verify, "SHA-1 signature")
        signatures.add("sha1-signature")
        accepted.remove("sha1-signature")
        rejected(verify, "OS acceptance")
        accepted.add("sha1-signature")
        members.remove(digests[inf])
        members.add(hashlib.sha256(inf.read_bytes()).hexdigest())
        rejected(verify, "SHA-1 member")
        members.add(digests[inf])
        before = sysfile.read_bytes()
        sysfile.write_bytes(b"tampered payload")
        rejected(verify, "SHA-1 member")
        sysfile.write_bytes(before)


def s5_catalog_release(check, work):
    sources = {name: inf_source(name + ".INF").read_bytes()
               for name in (*NAMES, "RDCTOUCH")}
    missing = [name for name in NAMES if version_values(name, sources[name])[
        "catalogfile"] != [name.lower() + ".cat"]]
    assert not missing, "Missing CatalogFile: " + ", ".join(missing)
    for name, data in sources.items():
        (work / (name + ".INF")).write_bytes(data)
    for name in ("rdcps2", "rdcsmb", "rdchidi", "rdctouch"):
        (work / (name + ".sys")).write_bytes(name.encode("ascii"))
    packages = check["packages"](work)
    for cat, _ in packages:
        cat.write_bytes(cat.name.encode("ascii"))
    assert len(packages) == 8
    assert check["TARGETS"] == TARGETS
    assert check["ROWS"] == ROWS
    receipt = {(row, cat.name): (check["package_digest"](cat, paths), {"signature"})
               for row in ROWS for cat, paths in packages}
    digest = lambda path: hashlib.sha1(path.read_bytes()).hexdigest()
    catalogs = {cat: {digest(path) for path in paths} for cat, paths in packages}
    signatures = {cat: {"signature"} for cat, _ in packages}

    def verify():
        check["verify_release"](work, receipt, digest, catalogs.__getitem__, signatures.__getitem__)

    verify()
    cat, paths = packages[0]
    original = cat.read_bytes()
    cat.unlink()
    rejected(verify, "missing catalog")
    cat.write_bytes(b"")
    for row in ROWS:
        receipt[row, cat.name] = (check["package_digest"](cat, paths), {"signature"})
    rejected(verify, "missing catalog")
    cat.write_bytes(original)
    for row in ROWS:
        receipt[row, cat.name] = (check["package_digest"](cat, paths), {"signature"})
    for row in ROWS:
        entry = receipt.pop((row, cat.name))
        rejected(verify, row)
        receipt[row, cat.name] = entry
    member = digest(paths[-1])
    catalogs[cat].remove(member)
    rejected(verify, "SHA-1 member")
    catalogs[cat].add(member)
    payload = paths[-1]
    original = payload.read_bytes()
    payload.write_bytes(b"wrong payload")
    catalogs[cat].add(digest(payload))
    rejected(verify, "OS acceptance")
    payload.write_bytes(original)
    signatures[cat].clear()
    rejected(verify, "SHA-1 signature")
    signatures[cat].add("signature")
    extra = work / "EXTRA.INF"
    extra.write_bytes(b"[Version]\r\n")
    rejected(verify, "CatalogFile")
    extra.unlink()

    keyboard = work / "RDCSKBD.INF"
    keyboard_bytes = keyboard.read_bytes()
    keyboard.unlink()
    rejected(verify, "rdcskbd.inf: missing INF")
    keyboard.write_bytes(keyboard_bytes)
    expanded = work / "RDCPS2.INF"
    expanded.write_bytes(expanded.read_bytes().replace(
        b"CopyFiles=RDCPS2.Copy", b"CopyFiles=RDCPS2.Copy,@extra.sys"))
    rejected(verify, "missing payload extra.sys")
    catalogs[work / "rdcps2.cat"].add(digest(expanded))
    (work / "extra.sys").write_bytes(b"new file")
    rejected(verify, "SHA-1 member extra.sys")


def s5_packaging_gate(work, package=package):
    build, output = work / "build", work / "release"
    build.mkdir()
    entries = {}
    for name in NAMES:
        inf = ROOT / "src/nt/inf" / (name + ".INF")
        raw = inf.read_bytes().replace(b"@DRIVER_VER@", b"/".join((b"01", b"01", b"2000,1.2.3.4")))
        (build / inf.name).write_bytes(raw)
        cat = name.lower() + ".cat"
        (build / cat).write_bytes(b"nonempty but mismatched")
        for filename, tag in ((inf.name, "required"), (cat, "signed")):
            target = "nt-x86/" + filename
            entries[target] = package.Entry(target, "build", filename, tag)
    for name in ("rdcps2.sys", "rdcsmb.sys", "rdchidi.sys"):
        (build / name).write_bytes(stand_in(build / name, name.encode("ascii")))
        target = "nt-x86/" + name
        entries[target] = package.Entry(target, "build", name, "required")
    entries[package.CHECKSUM] = package.Entry(package.CHECKSUM, "generated", "sha256", "required")

    def stage(release):
        package.stage(work, build, output, entries, False, release)

    with patch.object(package, "release_readme", return_value=b""), \
            patch.object(package, "settings_text", return_value=b""), \
            patch.object(package, "check_repo"):
        rejected(lambda: stage(True), "catalog evidence")
        assert not output.exists()
        stage(False)
        rejected(lambda: package.verify(output, entries, True, root=work, build=build),
                 "catalog evidence")
        import check_catalogs
        receipt = work / "retail.json"
        receipt.write_bytes(b"[]")

        class Catalog:
            def file_hash(self, path):
                return path.name

            def members(self, path):
                assert path.parts[-2] == "nt-x86"
                return set()

        with patch.object(check_catalogs, "WindowsCatalog", Catalog):
            rejected(lambda: package.stage(work, build, output, entries, False, True,
                                           catalog_evidence=receipt), "missing SHA-1 member")
            rejected(lambda: package.verify(output, entries, True, root=work, build=build,
                                            catalog_evidence=receipt), "missing SHA-1 member")

        keyboard = "nt-x86/RDCSKBD.INF"
        entries[keyboard] = package.Entry(keyboard, "build", "RDCSKBD.INF", "optional")
        (output / keyboard).unlink()
        # The fixture first measures a signed build directory with all seven INFs.
        rows = []
        members = {}
        for cat, paths in check_catalogs.packages(build):
            members[cat.name] = {path.name.lower() for path in paths}
            rows.extend(dict(baseline=row, catalog=cat.name,
                             package_sha256=check_catalogs.package_digest(cat, paths),
                             accepted_sha1=["signature"]) for row in ROWS)
        receipt.write_text(json.dumps(rows), encoding="ascii")

        class AcceptedCatalog:
            def file_hash(self, path):
                return path.name.lower()

            def members(self, path):
                return members[path.name]

        with patch.object(check_catalogs, "WindowsCatalog", AcceptedCatalog), \
                patch.object(check_catalogs, "signed_sha1", return_value={"signature"}):
            package.stage(work, build, output, entries, False, True, catalog_evidence=receipt)
            package.verify(output, entries, True, root=work, build=build, catalog_evidence=receipt)
            assert not (output / keyboard).exists()
            seventh = [row for row in rows if (row["baseline"], row["catalog"]) !=
                       ("7-SP1", "rdcskbd.cat")]
            receipt.write_text(json.dumps(seventh), encoding="ascii")
            rejected(lambda: package.stage(work, build, output, entries, False, True,
                                           catalog_evidence=receipt), "7-SP1 rdcskbd.cat")
            rejected(lambda: package.verify(output, entries, True, root=work, build=build,
                                            catalog_evidence=receipt), "7-SP1 rdcskbd.cat")
            receipt.write_text(json.dumps(rows), encoding="ascii")
            (build / "RDCSKBD.INF").write_bytes((build / "RDCSKBD.INF").read_bytes() + b"; changed\r\n")
            rejected(lambda: package.verify(output, entries, True, root=work, build=build,
                                            catalog_evidence=receipt), "rdcskbd.cat: missing matching OS acceptance")


# The INFs of the untried ids, by whether they are the Windows 98 one.
UNTRIED_INFS = {"rdctchu.inf": False, "rdctch9u.inf": True}

def inf_source(name):
    """The one tracked INF of this name under src, so a new INF row needs no mapping here."""
    try:
        tracked = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z", "src"],
                                 capture_output=True, check=True)
    except (OSError, subprocess.CalledProcessError) as error:
        raise SystemExit(f"{name}: cannot list tracked source files") from error
    paths = [ROOT / item.decode("utf-8") for item in tracked.stdout.split(b"\0") if item]
    if not paths:
        raise SystemExit(f"{name}: tracked source file list is empty")
    found = [item for item in paths if item.name.lower() == name.lower()]
    if len(found) != 1:
        raise SystemExit(f"{name}: expected one tracked source INF, found {len(found)}")
    return found[0]


def tracked_inf_failures():
    cases = (
        ({"side_effect": FileNotFoundError()}, "cannot list tracked source files"),
        ({"side_effect": subprocess.CalledProcessError(1, "git")},
         "cannot list tracked source files"),
        ({"return_value": subprocess.CompletedProcess([], 0, b"")}, "list is empty"),
    )
    for run, reason in cases:
        with patch.object(subprocess, "run", **run):
            try:
                inf_source("RDCHIDI.INF")
            except SystemExit as error:
                assert reason in str(error), str(error)
            else:
                raise AssertionError("Accepted unavailable tracked source list")


def shipped_entry_layout(work, implementation=package):
    import check_catalogs

    build, output = (work / name for name in ("build", "release"))
    entries = implementation.layout(ROOT)
    stamp_pad_infs = runpy.run_path(str(ROOT / "src/wdm/pad/build.py"))["stamp_infs"]
    stamp_touchpad_infs = runpy.run_path(str(ROOT / "src/wdm/usbpad/build.py"))["stamp_infs"]
    write_inf = runpy.run_path(str(ROOT / "src/wdm/build.py"))["write_inf"]
    x86 = work / "x86-evidence"
    x86.mkdir(parents=True)
    for name, entry in entries.items():
        if entry.kind != "build":
            continue
        path = build / entry.source
        path.parent.mkdir(parents=True, exist_ok=True)
        data = entry.source.encode("ascii")
        if path.suffix.lower() == ".cat":
            # What the stand-in for the signature check reads as the signer.
            data += b"signing/rdchid.cer"
        if entry.source.startswith("host/pad/") and path.suffix.lower() == ".inf":
            stamp_pad_infs(path.parent, (path.name,), path.parent.name)
            data = path.read_bytes()
        elif entry.source.startswith("host/usbpad-driver/") and path.suffix.lower() == ".inf":
            stamp_touchpad_infs(path.parent, (path.name,), ())
            data = path.read_bytes()
        elif path.name.lower() in UNTRIED_INFS:
            # Not tracked: the WDM build makes it from its template.
            write_inf(path, legacy=UNTRIED_INFS[path.name.lower()], release=True, untried=True)
            data = path.read_bytes()
            if name.startswith("nt-x64/"):
                catalog = implementation.NT_CATALOGS[path.name.lower()].encode("ascii")
                data = data.replace(b"CatalogFile = " + path.with_suffix(".cat").name.lower().encode("ascii"),
                                    b"CatalogFile = " + catalog)
        elif path.suffix.lower() == ".inf":
            # The platform repository keeps PLATI2C.INF.
            data = (b"[Version]\r\nCatalogFile = plati2c.cat\r\nDriverVer=@DRIVER_VER@\r\n"
                    b"[SourceDisksFiles]\r\nplati2c.sys=1\r\n"
                    b"[Install]\r\nCopyFiles=Copy\r\n[Copy]\r\nplati2c.sys\r\n"
                    if path.name == "PLATI2C.INF" else inf_source(path.name).read_bytes())
            data = data.replace(b"@DRIVER_VER@", b"/".join((b"01", b"01", b"2000,1.2.3.4")))
            if name.startswith("nt-x64/"):
                catalog = implementation.NT_CATALOGS[path.name.lower()].encode("ascii")
                data = data.replace(b"CatalogFile = " + path.with_suffix(".cat").name.lower().encode("ascii"),
                                    b"CatalogFile = " + catalog)
        else:
            data = stand_in(path, data,
                            "amd64" in entry.source.lower())
        path.write_bytes(data)
        if name.startswith("nt-x86/") and path.suffix.lower() in {".inf", ".sys", ".cat"}:
            (x86 / name.split("/")[1]).write_bytes(data)
    for name, arch, other in (("nt-x86/RDCUPADX.INF", b"NTx86", b"NTamd64"),
                              ("nt-x64/RDCUPADX.INF", b"NTamd64", b"NTx86")):
        data = (build / entries[name].source).read_bytes()
        decorations = (arch, arch + b".6.0", arch + b".6.2")
        assert b"%Provider%=Models," + b",".join(decorations) + b"\r\n" in data, name
        for decoration in decorations:
            assert b"[Models." + decoration + b"]" in data, name
        assert b"[Models." + other not in data, name

    pad_rows = {"rdcupad2.cat": ("2000-SP4",),
                "rdcupadx.cat": ("XP-SP3", "Server2003-SP2", "Vista-SP2", "7-SP1")}
    rows, members, signatures = [], {}, {}
    for cat, paths in check_catalogs.packages(x86):
        members[cat.name] = {path.name.lower() for path in paths}
        signatures[cat.name] = {"signature"}
        rows.extend(dict(baseline=row, catalog=cat.name,
                         package_sha256=check_catalogs.package_digest(cat, paths),
                         accepted_sha1=["signature"]) for row in pad_rows.get(cat.name, ROWS))
    assert members["rdcupad2.cat"] == {"rdcupad2.inf", "rdcupad.sys"}
    assert members["rdcupadx.cat"] == {"rdcupadx.inf", "rdcupad.sys"}
    assert members["rdcutpad.cat"] == {"rdcutpad.inf", "rdcutpad.sys"}
    receipt = work / "catalog.json"
    receipt.write_text(json.dumps(rows), encoding="ascii")

    class AcceptedCatalog:
        def file_hash(self, path):
            return path.name.lower()

        def members(self, path):
            return members[path.name]

    def verify(path):
        implementation.verify(path, entries, True, root=ROOT, build=build,
                              catalog_evidence=receipt)

    with patch.object(implementation, "release_readme", return_value=b""), \
            patch.object(implementation, "settings_text", return_value=b""), \
            patch.object(implementation, "check_repo"), \
            patch.object(check_catalogs, "WindowsCatalog", AcceptedCatalog), \
            patch.object(check_catalogs, "signed_by",
                         side_effect=lambda cat, cer: cer.read_bytes() in cat.read_bytes()), \
            patch.object(check_catalogs, "signed_sha1", side_effect=lambda path: signatures[path.name]):
        implementation.stage(ROOT, build, output, entries, False, True,
                             catalog_evidence=receipt)
        verify(output)
        legacy = output / "98-me/RDCUPAD9.INF"
        assert not version_values(legacy.name, legacy.read_bytes())["catalogfile"]
        legacy = output / "98-me/RDCUTP9X.INF"
        assert not version_values(legacy.name, legacy.read_bytes())["catalogfile"]
        for cat in pad_rows:
            members[cat].remove("rdcupad.sys")
            rejected(lambda: verify(output), f"{cat}: missing SHA-1 member")
            members[cat].add("rdcupad.sys")
            signatures[cat].clear()
            rejected(lambda: verify(output), f"{cat}: missing valid SHA-1 signature")
            signatures[cat].add("signature")
            for row in pad_rows[cat]:
                incomplete = [item for item in rows if (item["baseline"], item["catalog"]) != (row, cat)]
                receipt.write_text(json.dumps(incomplete), encoding="ascii")
                rejected(lambda: verify(output), f"{row} {cat}: missing matching OS acceptance")
            receipt.write_text(json.dumps(rows), encoding="ascii")


def run_catalog_fixtures(work, check_path=None, fixture=None):
    if fixture is None:
        tracked_inf_failures()
        print("tracked_inf_failures passed")
        shipped_entry_layout(work / "shipped-entries")
        print("shipped_entry_layout passed")
        s5_packaging_gate(work)
        print("s5_packaging_gate passed")
        packager = SCRIPTS / "package.py"
        original = packager.read_text(encoding="ascii")
        gate = 'if any(name.startswith("nt-x86/") for name in files):'
        assert original.count(gate) == 1
        mutant = work / "package-mutant"
        mutant.mkdir()
        from types import ModuleType

        implementation = ModuleType('package_mutant')
        vars(implementation).update(vars(package))
        exec(compile(original.replace(gate, 'if False:'), str(packager), 'exec'), vars(implementation))
        try:
            s5_packaging_gate(mutant, implementation)
        except AssertionError as error:
            assert str(error) == "Accepted invalid evidence: catalog evidence"
        else:
            raise AssertionError("Release catalog gate mutant survived")
        print("1 packager catalog gate mutation rejected")
    for case in (s5_catalog_hashes, s5_catalog_release):
        if fixture and case.__name__ != fixture:
            continue
        folder = work / case.__name__
        folder.mkdir()
        path = check_path or SCRIPTS / "check_catalogs.py"
        if case is s5_catalog_release:
            # The first release failure must enumerate all seven declarations.
            missing = [name for name in NAMES if not version_values(name, (
                inf_source(name + ".INF")).read_bytes())["catalogfile"]]
            assert not missing, "Missing CatalogFile: " + ", ".join(missing)
        assert path.is_file(), "No catalog check for SHA-1 membership and OS acceptance"
        check = runpy.run_path(str(path))
        if case is s5_catalog_release:
            fd, filename = mkstemp(dir=ROOT / "src/nt/inf", suffix=".INF")
            decoy = Path(filename)
            try:
                with os.fdopen(fd, "wb") as stream:
                    stream.write(b"[Version]\r\nCatalogFile=decoy.cat\r\n")
                case(check, folder)
                assert not (folder / decoy.name).exists()
            finally:
                decoy.unlink()
        else:
            case(check, folder)
        print(case.__name__ + " passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    parser.add_argument("fixture", nargs="?", choices=("s5_catalog_hashes", "s5_catalog_release"))
    parser.add_argument("--check", type=Path)
    args = parser.parse_args()
    run_catalog_fixtures(args.work, check_path=args.check, fixture=args.fixture)
    if args.fixture is None and args.check is None:
        run_mutations = runpy.run_path(str(Path(__file__).with_name("tcatalog_mutations.py")))
        run_mutations["run_catalog_mutations"](args.work, SCRIPTS, Path(__file__).resolve())
