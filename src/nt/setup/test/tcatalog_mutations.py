# SPDX-License-Identifier: GPL-2.0-or-later
"""Reject mutations that bypass native x86 catalog release gates."""
import subprocess
import sys
from pathlib import Path

MUTATIONS = (
    ("empty catalog", "if not cat.is_file() or not cat.stat().st_size:", "if not cat.is_file():"),
    ("missing member", "if file_hash(path) not in member_hashes:", "if False:"),
    ("missing SHA-1 signature", "if not signature_ids:",
     "if False:"),
    ("wrong package bytes", "observed[0] != package_digest(cat, paths)", "False"),
    ("wrong accepted signature", "not signature_ids.intersection(observed[1])", "False"),
    ("missing Windows 2000 gate", "for row in ROWS:", "for row in ROWS[1:]:"),
    ("omit keyboard from acceptance", "sorted(REQUIRED_INFS - files.keys())",
     "sorted(REQUIRED_INFS - files.keys() - {'rdcskbd.inf'})"),
    ("omit direct CopyFiles payload", "sources.add(file_name(item[1:]))", "pass"),
    ("missing CatalogFile", 'errors.append(f"{inf.name}: expected CatalogFile = {cat} in [Version]")',
     'pass'),
)


def run_catalog_mutations(work, scripts, fixture):
    original = (scripts / "check_catalogs.py").read_text(encoding="ascii")
    for index, (name, before, after) in enumerate(MUTATIONS):
        assert original.count(before) == 1, name
        folder = work / f"catalog-mutation-{index}"
        folder.mkdir()
        mutant = folder / "check_catalogs.py"
        mutant.write_text(original.replace(before, after), encoding="ascii", newline="\n")
        case = "s5_catalog_hashes" if index in (1, 2, 4) else "s5_catalog_release"
        result = subprocess.run(
            [sys.executable, "-B", "-I", str(fixture), str(folder), case, "--check", str(mutant)],
            text=True, capture_output=True)
        assert result.returncode == 1 and "AssertionError: Accepted invalid evidence:" in result.stderr, (
            name, result.stdout, result.stderr)
    print(f"{len(MUTATIONS)} catalog mutations rejected", flush=True)
