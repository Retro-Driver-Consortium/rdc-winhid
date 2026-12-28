# SPDX-License-Identifier: GPL-2.0-or-later
"""Generate unsigned SHA-1 catalogs for the staged native x86 INF packages."""
import argparse
import ctypes
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_catalogs import TARGETS, WindowsCatalog, packages


def generate(stage, tool, work):
    catalog = WindowsCatalog()
    staged = [(cat, paths) for cat, paths in packages(stage)
              if cat.name.lower() != "rdctouch.cat"]
    outputs = [cat for cat, _ in staged]
    for output in outputs:
        if output.exists():
            raise ValueError(f"{output.name}: remove the existing catalog from generation staging")
    with TemporaryDirectory(prefix="inf2cat-", dir=work) as scratch:
        temporary = Path(scratch)
        command = [str(tool), "/driver:" + str(temporary), "/os:" + ",".join(TARGETS)]
        for _, paths in staged:
            for path in paths:
                shutil.copyfile(path, temporary / path.name)
        env = dict(os.environ, TEMP=scratch, TMP=scratch)
        result = subprocess.run(command, cwd=temporary, env=env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                creationflags=subprocess.CREATE_NO_WINDOW)
        print(result.stdout, end="")
        result.check_returncode()
        for cat, paths in staged:
            hashes = catalog.members(temporary / cat.name)
            for path in paths:
                if catalog.file_hash(path) not in hashes:
                    raise ValueError(f"{cat.name}: generated catalog lacks SHA-1 member {path.name}")
        for output in outputs:
            with output.open("xb") as stream:
                stream.write((temporary / output.name).read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path, help="directory containing the stamped x86 INFs and SYS files")
    parser.add_argument("--kit", type=Path, required=True, help="local WinDDK71 kit")
    parser.add_argument("--work-dir", type=Path, required=True, help="parent directory for temporary files")
    args = parser.parse_args()
    try:
        # Suppress the Windows error dialog if Inf2Cat cannot run on the host.
        ctypes.windll.kernel32.SetErrorMode(0x8003)
        tool = (args.kit / "bin/selfsign/Inf2Cat.exe").resolve(strict=True)
        generate(args.stage.resolve(strict=True), tool, args.work_dir.resolve(strict=True))
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
