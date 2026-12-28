# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify native x86 catalog membership and retail baseline evidence offline."""
import argparse
import ctypes as ct
from ctypes import wintypes as wt
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from package import version_values

TARGETS = ("XP_X86", "Server2003_X86", "Vista_X86", "7_X86")
ROWS = ("2000-SP4", "XP-SP3", "Server2003-SP2", "Vista-SP2", "7-SP1")
PAD_ROWS = {"rdcupad2.inf": ROWS[:1], "rdcupadx.inf": ROWS[1:]}
REQUIRED_INFS = frozenset(name + ".inf" for name in (
    "rdcps2", "rdcsmb", "rdcsmou", "rdcskbd", "rdchidi", "rdchidk", "rdchidm"))
BASENAME = re.compile(r"[a-z0-9_][a-z0-9_.-]*")
STOCK_INCLUDES = {"keyboard.inf", "msmouse.inf", "input.inf"}
SHA1_OID = b"1.3.14.3.2.26"


def file_name(text):
    name = text.strip()
    if name.startswith('"') and name.endswith('"'):
        name = name[1:-1]
    if not BASENAME.fullmatch(name) or name.endswith("."):
        raise ValueError(f"unsupported INF file or section name: {text}")
    return name


def copy_sources(content):
    # Take the union across local install sections, including undecorated
    # and NT alternatives. The shipped dual-architecture INFs share the
    # same local file names. Stock Include files are supplied by Windows.
    sections = {}
    section = None
    for raw in content.decode("ascii").lower().splitlines():
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            if section in sections:
                raise ValueError(f"duplicate INF section: {section}")
            sections[section] = []
        else:
            if section is None or line.endswith("\\"):
                raise ValueError("unsupported INF syntax")
            sections[section].append(line)

    sources = set()
    lists = set()
    for lines in sections.values():
        for line in lines:
            key, _, value = line.partition("=")
            key = key.strip()
            if key == "include" and any(file_name(item) not in STOCK_INCLUDES
                                        for item in value.split(",")):
                raise ValueError("unsupported local INF Include")
            if key == "copyfiles":
                for item in value.split(","):
                    item = item.strip()
                    if item.startswith("@"):
                        sources.add(file_name(item[1:]))
                    else:
                        lists.add(file_name(item))
    for name in lists:
        if not sections.get(name):
            raise ValueError(f"missing CopyFiles section: {name}")
        for line in sections[name]:
            fields = line.split(",")
            destination = file_name(fields[0])
            source = fields[1].strip() if len(fields) > 1 else ""
            if len(fields) > 4 or "=" in line:
                raise ValueError(f"unsupported CopyFiles entry: {line}")
            sources.add(file_name(source) if source else destination)
    if not sources:
        raise ValueError("no local CopyFiles payload")
    return sorted(sources)


def packages(stage, *, omitted_keyboard=None):
    files = {}
    for path in stage.iterdir():
        name = path.name.lower()
        if name in files:
            raise ValueError(f"{path.name}: ambiguous package name")
        files[name] = path
    if omitted_keyboard is not None:
        files.setdefault("rdcskbd.inf", omitted_keyboard)
    errors = [f"{name}: missing INF" for name in sorted(REQUIRED_INFS - files.keys())]
    result = []
    for name, inf in sorted(files.items()):
        if inf.suffix.lower() != ".inf":
            continue
        cat = inf.with_suffix(".cat").name.lower()
        if version_values(name, inf.read_bytes())["catalogfile"] != [cat]:
            errors.append(f"{inf.name}: expected CatalogFile = {cat} in [Version]")
            continue
        if name not in REQUIRED_INFS and name not in ("rdctouch.inf", "rdctchu.inf", "plati2c.inf", "rdcutpad.inf", "rdcutapl.inf", "rdchidu.inf") and name not in PAD_ROWS:
            errors.append(f"{inf.name}: unknown x86 payload")
            continue
        paths = [inf]
        for payload in copy_sources(inf.read_bytes()):
            if payload not in files or not files[payload].is_file():
                errors.append(f"{inf.name}: missing payload {payload}")
            else:
                paths.append(files[payload])
        result.append((files.get(cat, stage / cat), tuple(paths)))
    if errors:
        raise ValueError("\n".join(errors))
    return result


def package_digest(catalog, paths):
    # SIP excludes parts of PE files. The retail receipt also binds every byte.
    receipt = hashlib.sha256()
    for path in (catalog, *paths):
        receipt.update(path.name.lower().encode("ascii") + b"\0")
        receipt.update(hashlib.sha256(path.read_bytes()).digest())
    return receipt.hexdigest()


def verify_catalog(cat, paths, row, file_hash, members, signatures, evidence):
    if not cat.is_file() or not cat.stat().st_size:
        raise ValueError(f"{row} {cat.name}: missing catalog")
    member_hashes = members(cat)
    for path in paths:
        if file_hash(path) not in member_hashes:
            raise ValueError(f"{row} {cat.name}: missing SHA-1 member {path.name}")
    signature_ids = signatures(cat)
    if not signature_ids:
        raise ValueError(f"{row} {cat.name}: missing valid SHA-1 signature")
    observed = evidence.get((row, cat.name.lower()))
    if (observed is None or observed[0] != package_digest(cat, paths) or
            not signature_ids.intersection(observed[1])):
        raise ValueError(f"{row} {cat.name}: missing matching OS acceptance")


def verify_release(stage, evidence, file_hash, members, signatures, *, omitted_keyboard=None):
    for cat, paths in packages(stage, omitted_keyboard=omitted_keyboard):
        applicable_rows = PAD_ROWS.get(paths[0].name.lower(), ROWS)
        for row in ROWS:
            if row in applicable_rows:
                verify_catalog(cat, paths, row, file_hash, members, signatures, evidence)


class Blob(ct.Structure):
    _fields_ = [("size", wt.DWORD), ("data", ct.c_void_p)]


class Attribute(ct.Structure):
    _fields_ = [("oid", ct.c_char_p), ("value", Blob)]


class IndirectData(ct.Structure):
    _fields_ = [("subject", Attribute), ("algorithm", Attribute), ("digest", Blob)]


class Member(ct.Structure):
    # Leading fields of CRYPTCATMEMBER from the public SDK mscat.h.
    _fields_ = [("size", wt.DWORD), ("tag", wt.LPWSTR), ("filename", wt.LPWSTR),
                ("subject", wt.DWORD * 4), ("flags", wt.DWORD),
                ("indirect", ct.POINTER(IndirectData))]


class WindowsCatalog:
    def __init__(self):
        import msvcrt

        self.handle = msvcrt.get_osfhandle
        trust = ct.WinDLL("wintrust", use_last_error=True)
        self.calc = trust.CryptCATAdminCalcHashFromFileHandle
        self.calc.argtypes = (wt.HANDLE, ct.POINTER(wt.DWORD), ct.c_void_p, wt.DWORD)
        self.calc.restype = wt.BOOL
        self.open = trust.CryptCATOpen
        self.open.argtypes = (wt.LPWSTR, wt.DWORD, ct.c_void_p, wt.DWORD, wt.DWORD)
        self.open.restype = wt.HANDLE
        self.enum = trust.CryptCATEnumerateMember
        self.enum.argtypes = (wt.HANDLE, ct.POINTER(Member))
        self.enum.restype = ct.POINTER(Member)
        self.close = trust.CryptCATClose
        self.close.argtypes = (wt.HANDLE,)
        self.close.restype = wt.BOOL

    def file_hash(self, path):
        size = wt.DWORD(20)
        digest = (ct.c_ubyte * size.value)()
        with path.open("rb") as stream:
            if not self.calc(self.handle(stream.fileno()), ct.byref(size), digest, 0):
                raise ct.WinError(ct.get_last_error())
        if size.value != len(digest):
            raise ValueError(f"{path.name}: SIP did not return a SHA-1 hash")
        return bytes(digest).hex()

    def members(self, path):
        handle = self.open(str(path), 4, None, 0, 0)  # CRYPTCAT_OPEN_EXISTING
        if handle in (None, ct.c_void_p(-1).value):
            raise ct.WinError(ct.get_last_error())
        hashes = set()
        try:
            member = self.enum(handle, None)
            while member:
                entry = member.contents
                if entry.indirect:
                    data = entry.indirect.contents
                    if data.algorithm.oid == SHA1_OID and data.digest.size == 20 and data.digest.data:
                        digest = ct.string_at(data.digest.data, 20).hex()
                        if entry.tag and entry.tag.lower() == digest:
                            hashes.add(digest)
                member = self.enum(handle, member)
        finally:
            self.close(handle)
        return hashes


def signed_by(path, certificate):
    script = Path(__file__).with_name("catalog_signatures.ps1")
    result = subprocess.run(
        ["powershell.exe", "-NoProfile", "-NonInteractive", "-File", str(script), str(path),
         "-Certificate", str(certificate)],
        capture_output=True, text=True, check=False, creationflags=subprocess.CREATE_NO_WINDOW)
    return not result.returncode and "signed" in result.stdout.split()


def signed_sha1(path):
    # Check the CMS signature locally without a certificate chain or retrieval.
    # The separate retail receipt supplies trust on the destination system.
    script = Path(__file__).with_name("catalog_signatures.ps1")
    result = subprocess.run(
        ["powershell.exe", "-NoProfile", "-NonInteractive", "-File", str(script), str(path)],
        capture_output=True, text=True, check=False, creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode:
        raise ValueError(f"{path.name}: could not inspect catalog signatures")
    return set(result.stdout.splitlines())


def read_evidence(path):
    rows = json.loads(path.read_text(encoding="ascii"))
    evidence = {}
    if not isinstance(rows, list):
        raise ValueError("Expected an array of catalog evidence records")
    for entry in rows:
        if not isinstance(entry, dict) or not {"baseline", "catalog", "package_sha256", "accepted_sha1"} <= entry.keys():
            raise ValueError("Incomplete catalog evidence record")
        baseline, name = entry["baseline"], entry["catalog"]
        digest, signers = entry["package_sha256"], entry["accepted_sha1"]
        if (not isinstance(baseline, str) or not isinstance(name, str) or
                not isinstance(digest, str) or not re.fullmatch(r"[0-9a-f]{64}", digest) or
                not isinstance(signers, list) or not signers or
                not all(isinstance(signer, str) for signer in signers)):
            raise ValueError("Invalid catalog evidence record")
        key = baseline, name
        if key in evidence or key[0] not in ROWS:
            raise ValueError(f"{key}: duplicate or unknown baseline evidence")
        evidence[key] = digest, set(signers)
    return evidence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path, help="staged nt-x86 directory")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--evidence", type=Path, help="maintainer's retail acceptance records")
    mode.add_argument("--inspect", action="store_true", help="print local package and signature IDs")
    args = parser.parse_args()
    try:
        stage = args.stage.resolve(strict=True)
        catalog = WindowsCatalog()
        if args.inspect:
            for cat, paths in packages(stage):
                for path in paths:
                    if catalog.file_hash(path) not in catalog.members(cat):
                        raise ValueError(f"{cat.name}: missing SHA-1 member {path.name}")
                print(json.dumps({"catalog": cat.name.lower(), "package_sha256": package_digest(cat, paths),
                                  "local_sha1": sorted(signed_sha1(cat))}))
        else:
            evidence = read_evidence(args.evidence)
            verify_release(stage, evidence, catalog.file_hash, catalog.members, signed_sha1)
            print("Native x86 catalog checks passed on five acceptance rows")
    except (ValueError, OSError, KeyError, TypeError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
