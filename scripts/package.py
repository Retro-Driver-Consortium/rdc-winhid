# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage or verify the WinHID release layout."""
import argparse
from dataclasses import dataclass
from datetime import date
import hashlib
import os
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from gen_settings_txt import generate

ROOT = Path(__file__).resolve().parents[1]
CHECKSUM = "SHA256.TXT"
TEXT_SUFFIXES = {".inf", ".ini", ".reg", ".txt"}
RELEASE_README = "scripts/readme-release-template.txt"
RELEASE_LAYOUT = "scripts/release-layout.txt"
TOUCH_PACKAGE_IMAGES = {
    # Windows 95 Setup takes this legacy image directly from the release.
    "95/RDCTOUCH.SYS": "host/wdm/package/95/rdctouch.sys",
    # The same image, which 98 SE loads from its own INF.
    "98-me/RDCTOUCH.SYS": "host/wdm/package/98/rdctouch.sys",
    # The same legacy image, hosted by WDMHOST.SYS on NT 3.1 to 4.0.
    "nt3-4/RDCTOUCH.SYS": "host/wdm/package/95/rdctouch.sys",
    "nt-x86/RDCTOUCH.SYS": "host/wdm/package/nt/rdctouch.sys",
    "nt-x64/AMD64/RDCTOUCH.SYS": "host/wdm/package/nt/AMD64/rdctouch.sys",
}
NT_CATALOGS = {
    "rdcps2.inf": "rdcps2.cat",
    **dict.fromkeys(("rdcsmb.inf", "rdcsmou.inf", "rdcskbd.inf"), "rdcsmb.cat"),
    **dict.fromkeys(("rdchidi.inf", "rdchidk.inf", "rdchidm.inf", "rdchidu.inf"), "rdchidi.cat"),
    "rdctouch.inf": "rdctouch.cat",
    "rdctchu.inf": "rdctchu.cat",
    "rdcutapl.inf": "rdcutapl.cat",
    "plati2c.inf": "plati2c.cat",
    "rdcupad2.inf": "rdcupad2.cat",
    "rdcupadx.inf": "rdcupadx.cat",
    "rdcutpad.inf": "rdcutpad.cat",
}
DRIVER_VER = re.compile(r"([0-9]{2})/([0-9]{2})/([0-9]{4}),[0-9]+(?:\.[0-9]+){3}")
CATALOG_KEY = r"CatalogFile(?:\.[^\s=;]+)?"
CATALOG_LINE = re.compile(
    rb"(?im)^[ \t]*" + CATALOG_KEY.encode("ascii") + rb"[ \t]*=([^;\r\n]*)(?:;[^\r\n]*)?\r\n")


@dataclass(frozen=True)
class Entry:
    path: str
    kind: str
    source: str
    tag: str


def relative_path(value):
    if not all(re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9_.-]*", part)
               and not part.endswith(".") for part in value.split("/")):
        raise ValueError(f"Invalid manifest path: {value}")
    return value


def layout(root):
    entries = {}
    folded = set()
    for line in source_path(root, RELEASE_LAYOUT).read_text(encoding="ascii").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        folder, name, source, tag = line.split()
        kind, source = source.split(":", 1)
        if (kind not in {"build", "repo", "generated"} or
                tag not in {"required", "optional", "draft", "draft-only", "signed"}):
            raise ValueError(f"Invalid manifest entry: {line}")
        path = relative_path(name if folder == "root" else f"{folder}/{name}")
        if "/" in name or path.casefold() in folded:
            raise ValueError(f"Invalid or duplicate manifest file: {path}")
        entries[path] = Entry(path, kind, relative_path(source), tag)
        folded.add(path.casefold())
    if entries.get(CHECKSUM) != Entry(CHECKSUM, "generated", "sha256", "required"):
        raise ValueError(f"Manifest needs generated {CHECKSUM}")
    return entries


# What the kit job of a test once wrote for a file that was missing.
PLACEHOLDER = bytes.fromhex("308200053003020100")


def image_kind(content):
    """"PE", "NE", "LE" or "MZ" for a program file whose size fits its own
    headers, else None."""
    def number(at, size=4):
        if at < 0 or at + size > len(content):
            raise ValueError
        return int.from_bytes(content[at:at + size], "little")
    try:
        if content[:2] != b"MZ":
            return None
        head = number(0x3c) if len(content) >= 0x40 and number(0x18, 2) >= 0x40 else 0
        magic = content[head:head + 2] if head else b""
        if magic == b"PE":
            optional = head + 24
            size = number(head + 20, 2)
            table = optional + size
            ends = [number(table + 40 * i + 16) + number(table + 40 * i + 20) for i in range(number(head + 6, 2))]
            directories = optional + (96 if number(optional, 2) == 0x10b else 112)
            signature = number(directories + 36) if number(directories - 4) > 4 else 0
            if not ends or number(head + 2, 2) or table + 40 * len(ends) > len(content):
                return None
            return "PE" if max(ends) + signature == len(content) else None
        if magic == b"NE":
            table = head + number(head + 0x22, 2)
            shift = number(head + 0x32, 2) or 9
            ends = [table + 8 * number(head + 0x1c, 2)]
            for i in range(number(head + 0x1c, 2)):
                at, length = number(table + 8 * i, 2), number(table + 8 * i + 2, 2)
                if at:
                    end = (at << shift) + (length or 0x10000)
                    if number(table + 8 * i + 4, 2) & 0x100:            # relocations follow
                        end += 2 + 8 * number(end, 2)
                    ends.append(end)
            ends.append(number(head + 0x2c) + number(head + 0x20, 2))        # nonresident names
            resources = head + number(head + 0x24, 2)
            if resources != head + number(head + 0x26, 2):
                scale, at = number(resources, 2), resources + 2
                while number(at, 2):
                    count = number(at + 2, 2)
                    for i in range(count):
                        entry = at + 8 + 12 * i
                        ends.append((number(entry, 2) + number(entry + 2, 2)) << scale)
                    at += 8 + 12 * count
            return "NE" if max(ends) <= len(content) else None
        if magic in (b"LE", b"LX"):
            pages, page = number(head + 0x14), number(head + 0x28)
            end = number(head + 0x80) + (pages - 1) * page + number(head + 0x2c) if magic == b"LE" else head + 0xc4
            names = number(head + 0x88) + number(head + 0x8c)
            debug = number(head + 0x98) + number(head + 0x9c)
            resource = number(head + 0xb8) + number(head + 0xbc) if magic == b"LE" else 0   # a VxD's version
            return "LE" if pages and max(end, names, debug, resource) <= len(content) else None
        if head:
            return None
        last, pages = number(2, 2), number(4, 2)
        size = pages * 512 - ((512 - last) if last else 0)
        return "MZ" if 0 < size <= len(content) else None
    except ValueError:
        return None


def image_check(path, content):
    """A program or driver is one of its kind; nothing is the placeholder."""
    if content == PLACEHOLDER:
        raise ValueError(f"{path}: a placeholder, not a file")
    name = PurePosixPath(path)
    suffix = name.suffix.lower()
    wanted = {".sys": ("PE",), ".exe": ("PE", "NE"), ".dll": ("PE", "NE"), ".cpl": ("PE", "NE"),
              ".drv": ("NE",), ".vxd": ("LE",)}.get(suffix)
    if wanted and image_kind(content) not in wanted:
        raise ValueError(f"{path}: not a {' or '.join(wanted)} image of the size its headers give")
    if suffix == ".sys":
        head = int.from_bytes(content[0x3c:0x40], "little")
        machine = int.from_bytes(content[head + 4:head + 6], "little")
        subsystem = int.from_bytes(content[head + 92:head + 94], "little")
        if subsystem != 1 or machine != (0x8664 if name.parts[0] == "nt-x64" else 0x14c):
            raise ValueError(f"{path}: not a driver for this folder's systems")


def text_check(path, content):
    if path == "LICENSE" or PurePosixPath(path).suffix.lower() in TEXT_SUFFIXES:
        if re.search(rb"[^\x09\x0a\x0d\x20-\x7e]", content):
            raise ValueError(f"{path}: expected ASCII text")
        if (content and not content.endswith(b"\r\n") or
                re.search(rb"[\r\n]", content.replace(b"\r\n", b""))):
            raise ValueError(f"{path}: expected CRLF line endings")


def inventory(files):
    return "".join(f"{files[path]}  {path}\r\n" for path in sorted(files)).encode("ascii")


def digest(content):
    return hashlib.sha256(content).hexdigest()


def redirected(info):
    return (stat.S_ISLNK(info.st_mode) or
            getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT)


def source_path(root, name):
    path = root / name
    if root != root.resolve() or root not in path.resolve().parents:
        raise ValueError(f"Redirected source: {path}")
    current = root
    for part in (None, *PurePosixPath(name).parts):
        if part is not None:
            current /= part
        try:
            info = current.lstat()
        except FileNotFoundError:
            break
        if redirected(info):
            raise ValueError(f"Redirected source: {current}")
    return path


def required(entry, release):
    return entry.tag == "required" or release and entry.tag in {"draft", "signed"}


def package_paths(output, entries):
    folders = {parent.as_posix() for name in entries
               for parent in PurePosixPath(name).parents if parent.parts}
    if output != output.resolve():
        raise ValueError(f"Redirected package path: {output}")
    if not output.is_dir():
        raise ValueError(f"Package directory missing: {output}")
    pending = [output]
    while pending:
        for path in pending.pop().iterdir():
            name = path.relative_to(output).as_posix()
            info = path.lstat()
            if redirected(info):
                raise ValueError(f"Redirected package entry: {name}")
            if stat.S_ISDIR(info.st_mode):
                if name not in folders:
                    raise ValueError(f"Unexpected folder: {name}")
                pending.append(path)
            elif name not in entries or not stat.S_ISREG(info.st_mode):
                raise ValueError(f"Unexpected file: {name}")
            else:
                yield name


def catalog_filename(value):
    value = value.strip()
    if value.startswith('"') and value.endswith('"'):
        value = value[1:-1]
    return value.casefold()


def version_values(name, content):
    values = {"catalogfile": [], "driverver": []}
    active = False
    for line in content.decode("ascii").splitlines():
        line = line.partition(";")[0].strip()
        if line.startswith("["):
            active = line.lower() == "[version]"
        else:
            key, equals, value = line.partition("=")
            key = key.strip().lower()
            if equals and re.fullmatch(CATALOG_KEY, key, re.IGNORECASE):
                if not active:
                    raise ValueError(f"{name}: CatalogFile must be in [Version]")
                if key != "catalogfile":
                    raise ValueError(f"{name}: decorated CatalogFile is not allowed in release: {key}")
                values[key].append(catalog_filename(value))
            elif equals and active and key == "driverver":
                values[key].append(value.strip())
    return values


def stamped_driver_ver(versions):
    if len(versions) != 1:
        return False
    match = DRIVER_VER.fullmatch(versions[0])
    if match is None:
        return False
    month, day, year = map(int, match.groups())
    try:
        date(year, month, day)
    except ValueError:
        return False
    return True


def settings_text(root, files, release, sources=None):
    def source(name):
        if sources is not None:
            sources.add(name)
        return source_path(root, name)

    return generate(source, files, release)


def release_readme(root):
    path = source_path(root, RELEASE_README)
    content = path.read_bytes() if path.is_file() else b""
    if not content.strip() or re.search(rb"(?im)^[ \t]*DRAFT\b", content):
        raise ValueError("release readme not written")
    return content


def package_key(entry):
    return (PurePosixPath(entry.path).parent, entry.kind, PurePosixPath(entry.source).parent)


def check_repo(root, sources):
    if not sources:
        return

    def git(*args):
        try:
            result = subprocess.run(
                ["git", "--no-optional-locks", "--literal-pathspecs", "-c", "core.fsmonitor=false",
                 "-C", root, *args], capture_output=True,
            )
        except FileNotFoundError as error:
            raise ValueError("git is not available for release verification") from error
        if result.returncode:
            raise ValueError("Cannot check repository files against HEAD: " +
                             os.fsdecode(result.stderr).strip())
        return os.fsdecode(result.stdout)

    paths = sorted(sources)
    tracked = set(git("ls-tree", "-r", "--name-only", "-z", "HEAD", "--", *paths).split("\0"))
    missing = sources - tracked
    if missing:
        raise ValueError("Repository files absent from HEAD: " + ", ".join(sorted(missing)))
    status = git("status", "--porcelain", "--untracked-files=all", "--", *paths)
    if status:
        raise ValueError("Repository files differ from HEAD:\n" + status.rstrip())


# The subject of the throwaway certificate that signs packages for the guest
# readings. Nothing that names it is released.
TEST_SIGNER = b"rdc-winhid guest test"


def verify(output, entries, release=False, *, root=ROOT, build=None, catalog_evidence=None):
    if release and build is None:
        raise ValueError("--release requires --build-dir")
    files = set(package_paths(output, entries))
    expected_text = {}
    if release:
        sources = {RELEASE_LAYOUT, RELEASE_README, "scripts/package.py", "scripts/gen_settings_txt.py"}
        expected_text = {
            "readme.txt": (release_readme(root), "release template"),
            "SETTINGS.TXT": (settings_text(root, files, release, sources), "generated settings"),
        }
    for entry in entries.values():
        if required(entry, release) and entry.path not in files:
            raise ValueError(f"Missing {entry.tag} file: {entry.path}")
    hashes = {}
    if release:
        file_names = {name.casefold(): name for name in files}
    for name in sorted(files - {CHECKSUM}):
        content = (output / name).read_bytes()
        image_check(name, content)
        text_check(name, content)
        if build is not None and name in TOUCH_PACKAGE_IMAGES:
            combined_image = source_path(build, TOUCH_PACKAGE_IMAGES[name])
            if content != combined_image.read_bytes():
                raise ValueError(f"{name}: does not match the combined RDCTOUCH package")
        if name in expected_text:
            expected, source = expected_text[name]
            if content != expected:
                raise ValueError(f"{name}: does not match the {source}")
        if release:
            if entries[name].tag == "draft-only":
                raise ValueError(f"{name}: draft-only file in a release")
            # The x64 catalogs are signed with the certificate that ships.
            signer = "nt-x64/rdchid.cer"
            if name.startswith("nt-x64/") and name.endswith(".cat") and content and signer in files:
                certificate = (output / signer).read_bytes()
                # The test certificate is named for what it is, below.
                signed = TEST_SIGNER in certificate
                if not signed:
                    from check_catalogs import signed_by
                    signed = signed_by(output / name, output / signer)
                if not signed:
                    raise ValueError(f"{name}: not signed with {signer}")
            if TEST_SIGNER in content:
                raise ValueError(f"{name}: signed with the test certificate")
            if entries[name].tag == "signed" and not content:
                raise ValueError(f"{name}: empty catalog")
            path = PurePosixPath(name)
            if path.suffix.lower() == ".inf":
                values = version_values(name, content)
                catalogs = values["catalogfile"]
                modern_nt = path.parts[0] in {"nt-x86", "nt-x64"}
                expected = NT_CATALOGS.get(path.name.casefold()) if modern_nt else None
                if expected and path.parts[0] == "nt-x86":
                    expected = path.with_suffix(".cat").name.lower()
                if modern_nt and expected is None:
                    raise ValueError(f"{name}: no modern NT catalog mapping")
                if modern_nt and catalogs != [expected]:
                    raise ValueError(f"{name}: expected CatalogFile = {expected} in [Version]")
                if catalogs:
                    if len(catalogs) != 1 or not re.fullmatch(r"[a-z0-9_-][a-z0-9_.-]*\.cat",
                                                               catalogs[0]):
                        raise ValueError(f"{name}: invalid CatalogFile in [Version]")
                    declared = (path.parent / catalogs[0]).as_posix().casefold()
                    catalog = file_names.get(declared)
                    if catalog is None:
                        raise ValueError(f"{name}: missing catalog {catalogs[0]}")
                    if not (output / catalog).stat().st_size:
                        raise ValueError(f"{catalog}: empty catalog")
                    if modern_nt and (entries[catalog].tag != "signed" or
                                      package_key(entries[catalog]) != package_key(entries[name])):
                        raise ValueError(f"{name}: {catalogs[0]} must be a signed row from the same package")
                if modern_nt and not stamped_driver_ver(values["driverver"]):
                    raise ValueError(f"{name}: expected stamped DriverVer in [Version]")
            entry = entries[name]
            if name not in expected_text and entry.kind in {"build", "repo"}:
                source_root = build if entry.kind == "build" else root
                if content != source_path(source_root, entry.source).read_bytes():
                    raise ValueError(f"{name}: does not match {entry.kind} source {entry.source}")
                if entry.kind == "repo":
                    sources.add(entry.source)
        hashes[name] = digest(content)
    checksum = (output / CHECKSUM).read_bytes()
    text_check(CHECKSUM, checksum)
    if checksum != inventory(hashes):
        raise ValueError(f"{CHECKSUM} does not match the package inventory")
    if release:
        if any(name.startswith("nt-x86/") for name in files):
            if catalog_evidence is None:
                raise ValueError("Native x86 release requires catalog evidence (--catalog-evidence)")
            from check_catalogs import WindowsCatalog, read_evidence, signed_sha1, verify_release

            keyboard = "nt-x86/RDCSKBD.INF"
            omitted = None
            if keyboard not in files:
                entry = entries.get(keyboard)
                if entry is None or entry.tag != "optional" or entry.kind != "build":
                    raise ValueError("Missing acceptance source for RDCSKBD.INF")
                omitted = source_path(build, entry.source)
            evidence = read_evidence(catalog_evidence)
            catalog = WindowsCatalog()
            verify_release(output / "nt-x86", evidence, catalog.file_hash, catalog.members,
                           signed_sha1, omitted_keyboard=omitted)
        check_repo(root, sources)


def collect(root, build, entries, allow_missing_draft, release=False,
            exclude_optional=(), include_optional=()):
    files = {}
    errors = []
    for entry in entries.values():
        if entry.path in {CHECKSUM, "SETTINGS.TXT"}:
            continue
        if release and entry.tag == "draft-only":
            continue
        filename = PurePosixPath(entry.path).name
        if entry.tag == "optional":
            if filename in exclude_optional or release and filename not in include_optional:
                continue
        if release and entry.path == "readme.txt":
            content = release_readme(root)
        elif entry.kind == "generated":
            raise ValueError(f"Unknown generator: {entry.source}")
        else:
            source = source_path(root if entry.kind == "repo" else build, entry.source)
            if source.is_file():
                content = source.read_bytes()
            else:
                detail = f"Missing {entry.tag} file: {entry.path} ({source})"
                draft = entry.tag in {"draft", "draft-only"}
                if draft:
                    print(f"Warning: {detail}", file=sys.stderr)
                if (required(entry, release) or filename in include_optional or
                        draft and not allow_missing_draft):
                    errors.append(detail)
                continue
        text_check(entry.path, content)
        files[entry.path] = content
    if errors:
        raise ValueError("\n".join(errors))
    if "SETTINGS.TXT" in entries:
        if entries["SETTINGS.TXT"] != Entry("SETTINGS.TXT", "generated", "settings", "required"):
            raise ValueError("Manifest needs generated SETTINGS.TXT")
        files["SETTINGS.TXT"] = settings_text(root, files, release)
    if not release:
        file_names = {name.casefold() for name in files}
        for name, content in files.items():
            path = PurePosixPath(name)
            if path.suffix.lower() != ".inf":
                continue

            def keep_catalog(match):
                catalog = catalog_filename(match[1].decode("ascii"))
                declared = (path.parent / catalog).as_posix().casefold()
                return match[0] if declared in file_names else b""

            files[name] = CATALOG_LINE.sub(keep_catalog, content)
    files[CHECKSUM] = inventory({name: digest(data) for name, data in files.items()})
    return files


def stage(root, build, output, entries, allow_missing_draft, release=False,
          exclude_optional=(), include_optional=(), *, catalog_evidence=None):
    if output != output.resolve() or output == build or output in build.parents:
        raise ValueError(f"Invalid package destination: {output}")
    files = collect(root, build, entries, allow_missing_draft, release,
                    exclude_optional, include_optional)
    if output.exists():
        stale = set(package_paths(output, entries)) - files.keys()
        if stale:
            raise ValueError("Use a fresh output directory; stale files: " + ", ".join(sorted(stale)))
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix=".winhid-package-", dir=output.parent) as temporary:
        staged = Path(temporary)
        for name, data in files.items():
            path = staged / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        verify(staged, entries, release, root=root, build=build, catalog_evidence=catalog_evidence)
        # Replace files individually on repeat runs and publish the inventory last.
        for name in files:
            path = output / name
            path.parent.mkdir(parents=True, exist_ok=True)
            (staged / name).replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo-root", type=Path, default=ROOT)
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--allow-missing-draft", action="store_true")
    parser.add_argument("--release", action="store_true")
    parser.add_argument("--catalog-evidence", type=Path, help="retail x86 catalog acceptance records")
    parser.add_argument("--check", type=Path, metavar="DIR")
    parser.add_argument("--exclude-optional", action="append", default=[], metavar="NAME",
                        help="omit all optional rows with this filename in draft staging")
    parser.add_argument("--include-optional", action="append", default=[], metavar="NAME",
                        help="include all optional rows with this filename in release staging")
    args = parser.parse_args()
    stage_mode = args.check is None
    if (stage_mode and (args.build_dir is None or args.out is None) or
            args.release and (args.allow_missing_draft or args.exclude_optional) or
            not args.release and args.include_optional or
            not stage_mode and (args.out is not None or args.allow_missing_draft or
                                args.exclude_optional or args.include_optional or
                                args.build_dir is not None and not args.release)):
        parser.exit(1, "Use --check DIR [--release --build-dir DIR] or --build-dir DIR --out DIR "
                    "[--release [--include-optional NAME] | "
                    "[--allow-missing-draft] [--exclude-optional NAME]] [--repo-root DIR]\n")
    try:
        root = Path(os.path.abspath(args.repo_root))
        build = Path(os.path.abspath(args.build_dir)) if args.build_dir is not None else None
        entries = layout(root)
        if stage_mode:
            optional = {PurePosixPath(entry.path).name for entry in entries.values()
                        if entry.tag == "optional"}
            unknown = (set(args.exclude_optional) | set(args.include_optional)) - optional
            if unknown:
                raise ValueError("Unknown optional filename: " + ", ".join(sorted(unknown)))
            stage(root, build, Path(os.path.abspath(args.out)), entries,
                  args.allow_missing_draft, args.release, args.exclude_optional, args.include_optional,
                  catalog_evidence=args.catalog_evidence)
        else:
            verify(Path(os.path.abspath(args.check)), entries, args.release, root=root, build=build,
                   catalog_evidence=args.catalog_evidence)
    except (OSError, ValueError, RuntimeError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
