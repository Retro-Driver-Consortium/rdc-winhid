# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise import validation with small hand-built PE32 images.

--junctions runs the folder link checks alone. It exits 3 where Windows refuses
to follow a junction (WinError 448): those checks were not run there.
"""
import argparse
from contextlib import redirect_stdout
from io import StringIO
import os
from pathlib import Path
import runpy
import stat
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_imports import pe_imports


def image(directory_size, populated):
    data = bytearray(0x280)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 0x3c, 0x80)
    data[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<HH", data, 0x84, 0x14c, 1)
    struct.pack_into("<H", data, 0x94, 0xe0)
    struct.pack_into("<H", data, 0x98, 0x10b)
    struct.pack_into("<I", data, 0x98 + 92, 16)
    struct.pack_into("<II", data, 0x98 + 104, 0x1000, directory_size)
    struct.pack_into("<IIII", data, 0x180, 0x80, 0x1000, 0x80, 0x200)
    if populated:
        struct.pack_into("<IIIII", data, 0x200, 0x1030, 0, 0, 0x1040, 0x1030)
        struct.pack_into("<I", data, 0x230, 0x1050)
        data[0x240:0x248] = b"HAL.DLL\0"
        data[0x252:0x263] = b"KeGetCurrentIrql\0"
    return data


JUNCTION_NOT_RUN = 3  # neither a pass (0) nor a failure (1; argparse uses 2)


def make_folder_link(link, target):
    if sys.platform == "win32":
        subprocess.run(["cmd", "/d", "/c", "mklink", "/J", str(link), str(target)],
                       check=True, capture_output=True, text=True)
    else:
        link.symlink_to(target, target_is_directory=True)


def remove_folder_link(link):
    if sys.platform == "win32":
        link.rmdir()
    else:
        link.unlink()


def follow_folder_link(link):
    os.listdir(link)


def check_pe():
    with TemporaryDirectory() as directory:
        path = Path(directory) / "touch.sys"
        path.write_bytes(image(40, True))
        assert list(pe_imports(path, 0x14c)) == [("hal.dll", "KeGetCurrentIrql")]
        for size, populated, message in ((40, False, "empty PE import directory"),
                                         (0x81, True, "unmapped PE import RVA")):
            path.write_bytes(image(size, populated))
            try:
                list(pe_imports(path, 0x14c))
            except ValueError as error:
                assert message in str(error), error
            else:
                raise AssertionError("accepted malformed image: " + message)
    print("3 PE import checker cases passed")


def check_native(images, kit):
    build = runpy.run_path(str(Path(__file__).resolve().parents[1] / "build.py"))
    check = build["check_system_imports"]
    failed = []
    for arch, machine in (("x86", 0x14c), ("amd64", 0x8664)):
        path = images / arch / "rdctouch" / "rdctouch.sys"
        bins = build["wdm"].ARCHES[arch][2]
        linker = kit.joinpath("bin", *bins, "link.exe")
        imports = list(pe_imports(path, machine))
        # Both targets export this routine, so the export check alone accepts it.
        extra = ("ntoskrnl.exe", "PsGetVersion")
        assert extra not in imports
        check(path, arch, kit, linker)
        with patch.dict(check.__globals__, pe_imports=lambda *_: iter([*imports, extra])):
            try:
                check(path, arch, kit, linker)
            except ValueError as error:
                assert str(error) == "outside the %s allow list: %s!%s" % (arch, *extra), error
            else:
                failed.append(arch)
    assert not failed, "accepted extra import ntoskrnl.exe!PsGetVersion on " + ", ".join(failed)
    print("2 native allow-list cases passed")


def check_affinity(images):
    expected = {("ntoskrnl.exe", name) for name in
                ("KeQueryActiveProcessors", "KeSetSystemAffinityThread", "KeRevertToUserAffinityThread")}
    passed = True
    for arch, machine in (("x86", 0x14c), ("amd64", 0x8664), ("x86-legacy", 0x14c)):
        path = images / arch / "rdctouch" / "rdctouch.sys"
        present = set(pe_imports(path, machine)) & expected
        wanted = set() if arch == "x86-legacy" else expected
        ok = present == wanted
        print("%s affinity imports: %s (%d/%d)" % (arch, "PASS" if ok else "FAIL",
                                                   len(present), len(wanted)))
        passed &= ok
    assert passed


def check_no_usbd_imports(images):
    bad = []
    for arch, machine in (("x86", 0x14c), ("amd64", 0x8664), ("x86-legacy", 0x14c)):
        path = images / arch / "rdctouch" / "rdctouch.sys"
        bad.extend("%s: %s!%s" % (arch, *pair)
                   for pair in pe_imports(path, machine) if pair[0] == "usbd.sys")
    assert not bad, ", ".join(bad)


def check_legacy_alignment(images):
    import pefile

    for arch in ("x86-legacy", "x86", "amd64"):
        path = images / arch / "rdctouch" / "rdctouch.sys"
        with pefile.PE(str(path), fast_load=True) as pe:
            header = pe.OPTIONAL_HEADER
            actual = (header.SectionAlignment, header.FileAlignment)
        expected = (0x20, 0x20) if arch == "x86-legacy" else (0x1000, 0x200)
        assert actual == expected, "%s has alignment %#x/%#x" % (arch, *actual)


def check_alignment_guard(images):
    build = runpy.run_path(str(Path(__file__).resolve().parents[1] / "build.py"))
    native = images / "x86" / "rdctouch" / "rdctouch.sys"
    with TemporaryDirectory() as directory:
        path = Path(directory) / "touch.sys"
        raw = native.read_bytes()
        path.write_bytes(raw)
        try:
            build["finish_pe"](path, "x86-legacy")
        except ValueError as error:
            assert "SectionAlignment must equal FileAlignment" in str(error), error
            assert path.read_bytes() == raw
        else:
            raise AssertionError("accepted an image with mismatched alignments")


def check_packages(images):
    from mktestinf import write_test_package

    sources = {
        "rdctouch.sys": images / "x86/rdctouch/rdctouch.sys",
        "rdctch9x.sys": images / "x86-legacy/rdctouch/rdctouch.sys",
        "AMD64/rdctouch.sys": images / "amd64/rdctouch/rdctouch.sys",
    }
    assert sources["rdctch9x.sys"].read_bytes() != sources["rdctouch.sys"].read_bytes()
    assert not any(images.glob("*/rdctouch/*.inf")), "compiler folder retained an INF"
    for legacy, name, expected in (
            (False, "rdctouch.inf", {"rdctouch.sys", "AMD64/rdctouch.sys"}),
            (True, "rdctch9x.inf", {"rdctch9x.sys"})):
        family = "9x" if legacy else "nt"
        folder = images / "package" / family
        shipped = folder / name
        text = shipped.read_bytes()
        assert b"@DRIVER_VER@" not in text and b"DriverVer" in text
        staged = {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()}
        # The untried ids have an INF of their own beside the NT package.
        wanted = expected | {name} | (set() if legacy else {"rdctchu.inf"})
        assert staged == wanted, "package/%s holds %s, not %s" % (family, sorted(staged), sorted(wanted))
        for binary in expected:
            assert (folder / binary).read_bytes() == sources[binary].read_bytes()
        with TemporaryDirectory(dir=images) as directory:
            guest = Path(directory)
            inf = guest / (name if legacy else "RDCTOUCH-TEST.INF")
            write_test_package(inf, images, legacy=legacy)
            assert {p.relative_to(guest).as_posix() for p in guest.rglob("*") if p.is_file()} == expected | {inf.name}
            assert (b"rdctouch.sys,rdctch9x.sys" in inf.read_bytes()) == legacy
            for binary in expected:
                assert (guest / binary).read_bytes() == sources[binary].read_bytes()


def check_98_exports(images, kit):
    build = runpy.run_path(str(Path(__file__).resolve().parents[1] / "build.py"))
    check = build["check_system_imports"]
    path = images / "x86-legacy" / "rdctouch" / "rdctouch.sys"
    imports = list(pe_imports(path, 0x14c))
    cases = (("USBD_CreateConfigurationRequestEx", ("Windows 98 first edition", "Windows 98 SE")),
             ("USBD_RegisterHcFilter", ("Windows 98 SE",)),
             ("_USBD_RegisterHcFilter@8", ("Windows 98 first edition",)))
    # Give the export check sole responsibility for rejecting the planted names.
    for name, missing in cases:
        with patch.dict(check.__globals__,
                        pe_imports=lambda *_: iter([*imports, ("usbd.sys", name)])):
            try:
                check(path, "x86-legacy", kit, None)
            except ValueError as error:
                assert str(error) == "missing target exports: " + ", ".join(
                    "%s: usbd.sys!%s" % (edition, name) for edition in missing), error
            else:
                raise AssertionError("accepted usbd.sys!%s on x86-legacy" % name)


def check_98_allow_is_independent(images, kit):
    source = Path(__file__).resolve().parents[1]
    build = runpy.run_path(str(source / "build.py"))
    check = build["check_system_imports"]
    image = images / "x86-legacy/rdctouch/rdctouch.sys"
    pair = ("ntoskrnl.exe", "FixtureOnly98Export")
    with TemporaryDirectory(dir=images) as directory:
        tables = Path(directory)
        allow = (source / "wdm10-imports.allow").read_text(encoding="ascii")
        row = " ".join(pair) + "\n"
        (tables / "wdm10-imports.allow").write_text(allow + row, encoding="ascii")
        for edition in ("first", "second"):
            name = "win98-" + edition + ".exports"
            path = source / name
            original = path.read_text(encoding="ascii") if path.exists() else ""
            (tables / name).write_text(original + (row if edition == "first" else ""), encoding="ascii")
        with patch.dict(check.__globals__, HERE=tables, pe_imports=lambda *_: [pair]):
            try:
                check(image, "x86-legacy", kit, None)
            except ValueError as error:
                assert str(error) == "missing target exports: Windows 98 SE: ntoskrnl.exe!FixtureOnly98Export", error
            else:
                raise AssertionError("allow-listed fixture export was accepted on both editions")


def check_test_restage(images):
    from mktestinf import write_test_package

    with TemporaryDirectory(dir=images) as directory:
        folder = Path(directory)
        out = folder / "guest"
        old_amd64 = out / "AMD64/rdctouch.sys"
        old_amd64.parent.mkdir(parents=True)
        old_amd64.write_bytes(b"stale AMD64")
        source = images / "package/9x/rdctch9x.sys"
        assert source.is_file()
        try:
            write_test_package(out / "rdctch9x.inf", images, legacy=True)
        except FileExistsError:
            assert old_amd64.read_bytes() == b"stale AMD64"
            assert not (out / "rdctch9x.inf").exists()
            assert not (out / "rdctch9x.sys").exists()
        else:
            raise AssertionError("restaging accepted a used destination")


def check_restage_guard():
    import mktestinf

    with TemporaryDirectory() as directory:
        images = Path(directory) / "images"
        package = images / "package/9x"
        package.mkdir(parents=True)
        for name in ("rdctch9x.inf", "rdctch9x.sys"):
            (package / name).write_bytes(b"checked package")
        check_test_restage(images)
        stage = mktestinf.write_test_package

        def overwrite(inf, *args, **kwargs):
            old_amd64 = inf.parent / "AMD64/rdctouch.sys"
            old_amd64.unlink()
            old_amd64.parent.rmdir()
            stage(inf, *args, **kwargs)

        with patch.object(mktestinf, "write_test_package", overwrite):
            try:
                check_test_restage(images)
            except AssertionError as error:
                assert str(error) == "restaging accepted a used destination", error
            else:
                raise AssertionError("used-destination check accepted successful restaging")


def check_current_legacy_package(images):
    from mktestinf import write_test_package

    with TemporaryDirectory(dir=images) as directory:
        folder = Path(directory)
        targets = folder / "images"
        for name, data in (("x86/rdctouch/rdctouch.sys", b"x86"),
                           ("x86/rdctouch/rdctch9x.sys", b"previous legacy"),
                           ("x86-legacy/rdctouch/rdctouch.sys", b"unchecked legacy"),
                           ("package/9x/rdctch9x.sys", b"current legacy"),
                           ("package/9x/rdctch9x.inf", b"checked INF")):
            path = targets / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        guest = folder / "guest"
        inf = guest / "rdctch9x.inf"
        write_test_package(inf, targets, legacy=True)
        assert (guest / "rdctch9x.sys").read_bytes() == b"current legacy", "published stale legacy image"


def reject_unbuilt_guest(output, *, legacy=False):
    from mktestinf import write_test_package

    inf = output / "guest" / ("rdctch9x.inf" if legacy else "RDCTOUCH-TEST.INF")
    try:
        write_test_package(inf, output, legacy=legacy)
    except FileNotFoundError:
        assert not inf.parent.exists()
    else:
        raise AssertionError("staged a guest package from unchecked compiler outputs")


def check_single_nt_package(images):
    from shutil import copytree

    source = Path(__file__).resolve().parents[1]
    with TemporaryDirectory(dir=images) as directory:
        output = Path(directory)
        for folder in ("amd64", "package/nt"):
            copytree(images / folder, output / folder)
        result = subprocess.run([sys.executable, source / "build.py", "x86",
                                 "--output-root", output], capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr
        assert (output / "x86/rdctouch/rdctouch.sys").is_file()
        reject_unbuilt_guest(output)
        assert not (output / "package/nt").exists()


def check_failed_legacy_package(images):
    from shutil import copytree

    source = Path(__file__).resolve().parents[1]
    build = runpy.run_path(str(source / "build.py"))
    check = build["check"]
    with TemporaryDirectory(dir=images) as directory:
        output = Path(directory)
        copytree(images / "package/9x", output / "package/9x")
        copytree(images / "package/95", output / "package/95")
        copytree(images / "package/98", output / "package/98")
        with patch.object(sys, "argv", ["build.py", "x86-legacy", "--test-9x-package",
                                      "--output-root", str(output)]):
            with patch.dict(check.__globals__, read_allow=lambda _: set()):
                try:
                    build["main"]()
                except SystemExit as error:
                    assert error.code == 1
                else:
                    raise AssertionError("legacy build accepted a failing import check")
        assert (output / "x86-legacy/rdctouch/rdctouch.sys").is_file()
        reject_unbuilt_guest(output, legacy=True)
        assert not (output / "package/9x").exists()
        assert not (output / "package/95").exists()
        assert not (output / "package/98").exists()


def check_default_package(images, target):
    source = Path(__file__).resolve().parents[1]
    with TemporaryDirectory(dir=images) as directory:
        output = Path(directory)
        result = subprocess.run([sys.executable, source / "build.py", target,
                                 "--output-root", output], capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr
        image = output / "x86-legacy/rdctouch/rdctouch.sys"
        package = output / "package/95"
        staged = {path.name for path in package.iterdir()}
        assert staged == {"rdctoucw.inf", "rdctouch.sys"}, "package/95 holds %s" % sorted(staged)
        assert (package / "rdctouch.sys").read_bytes() == image.read_bytes()
        check_ids = runpy.run_path(str(source / "check_ids.py"))["check_ids"]
        check_ids(package / "rdctoucw.inf", hosted95=True)
        native = output / "package/98"
        staged = {path.name for path in native.iterdir()}
        # rdctch9u.inf: the untried ids, in an INF of their own.
        assert staged == {"rdctch9x.inf", "rdctch9u.inf", "rdctouch.sys"}, "package/98 holds %s" % sorted(staged)
        assert (native / "rdctouch.sys").read_bytes() == image.read_bytes()
        assert b"rdctch9x.sys" not in (native / "rdctch9x.inf").read_bytes()
        assert list(output.rglob("rdctch9x.inf")) == [native / "rdctch9x.inf"], "a second rdctch9x.inf"
        assert not (output / "package/9x").exists(), "default build wrote package/9x"
        reject_unbuilt_guest(output, legacy=True)


def check_single_legacy_package(images):
    source = Path(__file__).resolve().parents[1]
    with TemporaryDirectory(dir=images) as directory:
        output = Path(directory)
        package = output / "package/9x"
        package.mkdir(parents=True)
        alias = package / "rdctch9x.sys"
        alias.write_bytes(b"old legacy")
        result = subprocess.run([sys.executable, source / "build.py", "x86-legacy",
                                 "--test-9x-package",
                                 "--output-root", output], capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr
        image = output / "x86-legacy/rdctouch/rdctouch.sys"
        assert alias.read_bytes() == image.read_bytes(), "legacy rebuild did not refresh its package"
        assert (package / "rdctch9x.inf").is_file(), "opt-in build did not publish rdctch9x.inf"
        assert not list(output.rglob("rdctouch.inf")), "legacy rebuild published an NT INF"

        result = subprocess.run([sys.executable, source / "build.py", "x86-legacy",
                                 "--output-root", output], capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr
        assert not (output / "package/9x").exists(), "default rebuild kept the test package"


def check_foreign_package_entry(foreign_name, target, opt_in, directory_entry):
    from contextlib import redirect_stderr
    from io import StringIO
    from mktestinf import LEGACY_SOURCE

    source = Path(__file__).resolve().parents[1]
    main = runpy.run_path(str(source / "build.py"))["main"]
    with TemporaryDirectory() as directory:
        output = Path(directory)
        legacy = output / "package/9x"
        legacy.mkdir(parents=True)
        foreign = output / foreign_name
        stale = [legacy / name for name in ("rdctch9x.inf", LEGACY_SOURCE)
                 if legacy / name != foreign]
        for path in stale:
            path.write_bytes(b"stale")
        foreign.parent.mkdir(parents=True, exist_ok=True)
        if directory_entry:
            foreign.mkdir()
        else:
            foreign.write_bytes(b"kept")
        argv = ["build.py", target, "--output-root", str(output)]
        if opt_in:
            argv.append("--test-9x-package")
        errors = StringIO()
        with patch.object(sys, "argv", argv), redirect_stderr(errors):
            with patch.object(main.__globals__["wdm"], "kit_path", return_value=output):
                with patch.dict(main.__globals__, check_ids=lambda: None,
                                build_image=lambda *_: None, write_package=lambda *_, **__: None):
                    try:
                        main()
                    except SystemExit as error:
                        assert error.code == 1, errors.getvalue()
                    else:
                        raise AssertionError("build accepted or deleted a foreign entry: " + foreign_name)
        if not opt_in:
            remaining = [path.name for path in stale if path.exists()]
            assert not remaining, "stale 9x files remain: " + ", ".join(remaining)
        if directory_entry:
            assert foreign.is_dir() and not list(foreign.iterdir()), "build changed " + foreign_name
        else:
            assert foreign.is_file() and foreign.read_bytes() == b"kept", "build changed " + foreign_name
        diagnostic = errors.getvalue()
        family, name = foreign_name.removeprefix("package/").split("/", 1)
        assert "did not write: %s: %s" % (output / "package" / family, name) in diagnostic, diagnostic
        if family == "nt" and not opt_in:
            assert not legacy.exists(), "empty 9x folder remains"


def check_linked_legacy_files():
    from contextlib import redirect_stderr
    from io import StringIO
    from types import SimpleNamespace
    import stat

    source = Path(__file__).resolve().parents[1]
    main = runpy.run_path(str(source / "build.py"))["main"]
    with TemporaryDirectory() as directory:
        output = Path(directory).resolve()
        package = output / "package/9x"
        package.mkdir(parents=True)
        names = ("rdctch9x.inf", "rdctch9x.sys")
        mocked_links = set()
        targets = {}
        for name in names:
            target = output / name
            targets[target] = name.encode("ascii")
            target.write_bytes(targets[target])
            leaf = package / name
            try:
                leaf.symlink_to(target)
            except OSError as error:
                if sys.platform != "win32" or error.winerror != 1314:
                    raise
                leaf.write_bytes(b"link placeholder")
                mocked_links.add(leaf)

        real_lstat = Path.lstat

        def lstat(path):
            info = real_lstat(path)
            if path in mocked_links:
                return SimpleNamespace(st_mode=stat.S_IFLNK, st_reparse_tag=0)
            return info

        errors = StringIO()
        with patch.object(Path, "lstat", lstat), redirect_stderr(errors):
            with patch.object(sys, "argv", ["build.py", "x86", "--output-root", str(output)]):
                with patch.object(main.__globals__["wdm"], "kit_path", return_value=output):
                    with patch.dict(main.__globals__, check_ids=lambda: None, build_image=lambda *_: None):
                        try:
                            main()
                        except SystemExit as error:
                            assert error.code == 1, errors.getvalue()
                            raise AssertionError(errors.getvalue().strip()) from error
        assert not package.exists(), "default build kept the 9x package"
        assert {target: target.read_bytes() for target in targets} == targets


def check_redirected_legacy_package(component):
    source = Path(__file__).resolve().parents[1]
    with TemporaryDirectory() as directory:
        output = Path(directory).resolve()
        target = output / "target"
        root_link = component in ("root", "root/child")
        supplied_root = output / component if root_link else output
        if root_link:
            target_root = target / "child" if component == "root/child" else target
            target_package = target_root / "package/9x"
        else:
            target_package = target / "9x" if component == "package" else target
        target_package.mkdir(parents=True)
        files = {"rdctch9x.inf": b"test INF", "rdctch9x.sys": b"test image"}
        for name, data in files.items():
            (target_package / name).write_bytes(data)
        link = output / ("root" if root_link else component)
        link.parent.mkdir(parents=True, exist_ok=True)
        make_folder_link(link, target)
        try:
            argv = [sys.executable, source / "build.py", "x86-legacy", "--output-root", supplied_root]
            if root_link:
                # Stop the old build before it can compile, even if it removes both test files.
                (target_package / "foreign").write_bytes(b"kept")
                result = subprocess.run(argv, capture_output=True, text=True)
                assert {p.name: p.read_bytes() for p in target_package.iterdir()} == {
                    **files, "foreign": b"kept"}, "build touched the junction target"
                assert result.returncode == 1 and "resolves outside its build path" in result.stderr
                assert link.resolve() == target, "build removed the supplied root link"
                return
            result = subprocess.run([*argv, "--test-9x-package"], capture_output=True, text=True)
            assert result.returncode == 1 and "resolves outside its build path" in result.stderr
            assert link.resolve() == target, "opt-in build removed the redirected entry"

            result = subprocess.run(argv, capture_output=True, text=True)
            assert result.returncode == 1 and "resolves outside its build path" in result.stderr
            assert target.is_dir()
            assert {p.name: p.read_bytes() for p in target_package.iterdir()} == files
            assert not link.exists() and not link.is_symlink(), "redirected entry remains"
            assert not (output / "package/9x").exists(), "redirected 9x package remains"
        finally:
            if link.is_symlink():
                link.unlink()
            elif link.exists() and link.resolve() == target:
                link.rmdir()


def check_redirected_compiler_output(component):
    source = Path(__file__).resolve().parents[1]
    main = runpy.run_path(str(source / "build.py"))["main"]
    wdm = main.__globals__["wdm"]
    with TemporaryDirectory() as directory:
        folder = Path(directory).resolve()
        output = folder / "output"
        target = folder / "target"
        compiler = target / "rdctouch" if component == "x86" else target
        compiler.mkdir(parents=True)
        inf = compiler / "rdctouch.inf"
        inf.write_bytes(b"keep this INF")
        link = output / component
        link.parent.mkdir(parents=True)
        make_folder_link(link, target)
        try:
            with (patch.object(sys, "argv", ["build.py", "x86", "--output-root", str(output)]),
                  patch.object(wdm, "kit_path", return_value=folder),
                  patch.object(wdm, "run", side_effect=ValueError("compiler invoked")) as run,
                  patch.dict(main.__globals__, check_ids=lambda: None)):
                try:
                    main()
                except SystemExit as error:
                    assert error.code == 1
                else:
                    raise AssertionError("accepted redirected compiler output")
                assert inf.is_file() and inf.read_bytes() == b"keep this INF", "target INF changed"
                run.assert_not_called()
                assert link.resolve() == target
        finally:
            if sys.platform == "win32":
                link.rmdir()
            else:
                link.unlink()


def check_read_only_legacy_package():
    source = Path(__file__).resolve().parents[1]
    main = runpy.run_path(str(source / "build.py"))["main"]
    wdm = main.__globals__["wdm"]
    with TemporaryDirectory() as directory:
        output = Path(directory)
        package = output / "package/9x"
        package.mkdir(parents=True)
        files = [package / name for name in ("rdctch9x.inf", "rdctch9x.sys")]
        for path in files:
            path.write_bytes(b"stale package")
            path.chmod(stat.S_IREAD)
        try:
            with (patch.object(sys, "argv", ["build.py", "x86", "--output-root", str(output)]),
                  patch.object(wdm, "kit_path", return_value=output),
                  patch.dict(main.__globals__, check_ids=lambda: None, build_image=lambda *_: None)):
                try:
                    main()
                except SystemExit as error:
                    remaining = [path.name for path in files if path.exists()]
                    raise AssertionError("exit %s, remaining files: %s" % (error.code, remaining)) from error
            assert not package.exists(), "default build kept the read-only package"
        finally:
            for path in files:
                if path.exists():
                    path.chmod(stat.S_IWRITE)


def run_cases(cases, failures):
    for label, case, args in cases:
        try:
            case(*args)
        except AssertionError as error:
            failures.append("FAIL %s: %s" % (label, error))
        else:
            print("PASS " + label)


def junction_cases():
    cases = [("Default build removes redirected " + component, check_redirected_legacy_package, (component,))
             for component in ("package/9x", "package")]
    cases += [
        ("Default build preserves output-root junction target", check_redirected_legacy_package, ("root",)),
        ("Default build preserves output-root ancestor junction target",
         check_redirected_legacy_package, ("root/child",)),
        ("Default build preserves compiler ancestor link target", check_redirected_compiler_output, ("x86",)),
        ("Default build preserves compiler folder link target",
         check_redirected_compiler_output, ("x86/rdctouch",)),
    ]
    return cases


def check_junctions():
    refused = False
    with TemporaryDirectory() as directory:
        target = Path(directory) / "target"
        target.mkdir()
        link = Path(directory) / "link"
        make_folder_link(link, target)
        try:
            follow_folder_link(link)
        except OSError as error:
            if getattr(error, "winerror", None) != 448:
                raise
            refused = True
        finally:
            remove_folder_link(link)
    # Said only now: a failed cleanup is a failure, not a run that was left out.
    if refused:
        print("Junction checks not run here: Windows refuses to follow a junction (WinError 448)")
        return JUNCTION_NOT_RUN
    failures = []
    run_cases(junction_cases(), failures)
    if failures:
        raise SystemExit("\n".join(failures))
    return 0


def check_junction_refusal(check):
    def refuse(winerror):
        def follow(_):
            error = OSError("faked refusal")
            error.winerror = winerror
            raise error
        return follow

    # No junction is made here: the default part must not depend on one.
    no_link = {"make_folder_link": lambda *_: None, "remove_folder_link": lambda _: None}
    output = StringIO()
    with patch.dict(check.__globals__, follow_folder_link=refuse(448), **no_link), redirect_stdout(output):
        result = check()
    text = output.getvalue()
    assert result == JUNCTION_NOT_RUN and "not run here" in text and "pass" not in text.lower(), (
        "refused junction reported as %r: %s" % (result, text.strip()))
    with patch.dict(check.__globals__, follow_folder_link=refuse(5), **no_link), redirect_stdout(StringIO()):
        try:
            check()
        except OSError as error:
            assert error.winerror == 5, error
        else:
            raise AssertionError("accepted another error while following a junction")


def check_junction_refusal_guard():
    check_junction_refusal(check_junctions)

    def passes():
        print("PASS Junction checks")
        return 0

    try:
        check_junction_refusal(passes)
    except AssertionError as error:
        assert str(error) == "refused junction reported as 0: PASS Junction checks", error
    else:
        raise AssertionError("refusal check accepted a refused junction reported as passed")


def check_package_cleanup():
    failures = []
    for label, foreign, targets, switches, directory_entry in (
            ("Stale 9x files cleared before NT foreign-file check", "package/nt/rdctouch.cat",
             ("both", "x86", "amd64"), (False,), False),
            ("Stale 9x files cleared alongside a foreign file", "package/9x/rdctouch.cat",
             ("both", "x86", "amd64", "x86-legacy"), (False,), False),
            ("NT-named file preserved in 9x package", "package/9x/rdctouch.sys",
             ("both", "x86-legacy"), (False, True), False),
            ("9x-named file preserved in NT package", "package/nt/rdctch9x.inf",
             ("both", "x86", "amd64"), (False, True), False),
            ("NT amd64 file kept and reported", "package/nt/amd64",
             ("x86", "amd64", "both"), (False,), False),
            ("9x INF directory kept and reported", "package/9x/rdctch9x.inf",
             ("x86-legacy",), (False, True), True),
            ("9x SYS directory kept and reported", "package/9x/rdctch9x.sys",
             ("x86-legacy",), (False, True), True)):
        case_failures = []
        for target in targets:
            for opt_in in switches:
                try:
                    check_foreign_package_entry(foreign, target, opt_in, directory_entry)
                except AssertionError as error:
                    variant = target + (" --test-9x-package" if opt_in else "")
                    case_failures.append("FAIL %s (%s): %s" % (label, variant, error))
        if case_failures:
            failures.extend(case_failures)
        else:
            print("PASS " + label)
    cases = [("Default build unlinks both 9x package files", check_linked_legacy_files, ())]
    if sys.platform == "win32":
        cases.append(("Default build removes read-only 9x package", check_read_only_legacy_package, ()))
    run_cases(cases, failures)
    if failures:
        raise SystemExit("\n".join(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    part = parser.add_mutually_exclusive_group()
    part.add_argument("--native", nargs=2, type=Path, metavar=("IMAGES", "KIT"))
    part.add_argument("--junctions", action="store_true", help="run the folder link checks alone")
    args = parser.parse_args()
    if args.junctions:
        sys.exit(check_junctions())
    check_pe()
    check_package_cleanup()
    check_restage_guard()
    print("PASS Used-destination check rejects successful restaging")
    check_junction_refusal_guard()
    print("PASS Refused junction is reported as not run")
    if args.native:
        images, kit = (path.resolve() for path in args.native)
        check_native(images, kit)
        check_affinity(images)
        failures = []
        for label, case, inputs in (
                ("No USBD imports", check_no_usbd_imports, (images,)),
                ("Legacy PE alignment", check_legacy_alignment, (images,)),
                ("Legacy PE rejects mismatched alignments", check_alignment_guard, (images,)),
                ("Windows 98 export tables", check_98_exports, (images, kit)),
                ("Windows 98 build and guest packages", check_packages, (images,)),
                ("Windows 98 allow list independent of export tables", check_98_allow_is_independent, (images, kit)),
                ("Current legacy test package", check_current_legacy_package, (images,)),
                ("Test package used destination", check_test_restage, (images,)),
                ("Single NT rebuild invalidates combined package", check_single_nt_package, (images,)),
                ("Failed legacy import check invalidates package", check_failed_legacy_package, (images,)),
                ("Combined default stages hosted 95 only for legacy", check_default_package, (images, "both")),
                ("Legacy default stages hosted 95 only", check_default_package, (images, "x86-legacy")),
                ("Opt-in legacy target writes its test package and default rebuild removes it", check_single_legacy_package, (images,))):
            try:
                case(*inputs)
            except AssertionError as error:
                failures.append("FAIL %s: %s" % (label, error))
            else:
                print("PASS " + label)
        if failures:
            raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main()
