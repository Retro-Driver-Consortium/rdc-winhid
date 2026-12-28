# SPDX-License-Identifier: GPL-2.0-or-later
"""Resolve the NT build inputs across the winhid and pinned platform trees."""
import argparse
import os
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_PLATFORM = ROOT.parent / "plat-dev"


def platform_argument(parser):
    parser.add_argument("-PlatformDir", "--platform-dir", type=Path,
                        default=os.environ.get("PLATFORMDIR") or DEFAULT_PLATFORM)


def moved_paths():
    lines = (ROOT / "docs/provenance/path-map.txt").read_text(encoding="ascii").splitlines()
    layout_move = dict(line.split("\t") for line in lines if "\t" in line)
    platform_move = dict(line.split(" -> ") for line in lines if " -> " in line)
    moved = {}
    for old, local in platform_move.items():
        while local in layout_move:
            local = layout_move[local]
        moved[old] = local
    return moved


class PlatformPaths:
    def __init__(self, directory=None):
        self.directory = Path(directory or os.environ.get("PLATFORMDIR") or DEFAULT_PLATFORM).resolve()
        pin = (ROOT / "src/platform.commit").read_text(encoding="ascii").strip()
        if not re.fullmatch(r"[0-9a-f]{40}", pin):
            raise ValueError("invalid platform commit in src/platform.commit: " + pin)
        if not self.directory.is_dir():
            raise ValueError("platform checkout missing: " + str(self.directory))
        result = self.git("rev-parse", "--show-toplevel", "HEAD")
        if result.returncode:
            raise ValueError("cannot read platform checkout HEAD at %s: %s" %
                             (self.directory, os.fsdecode(result.stderr).strip()))
        top, head = os.fsdecode(result.stdout).splitlines()
        if Path(top).resolve() != self.directory:
            raise ValueError("PLATFORMDIR must name the checkout root: " + str(self.directory))
        if head != pin:
            raise ValueError("platform checkout %s is at %s, expected %s" % (self.directory, head, pin))
        self.moved = moved_paths()
        self.local_paths = set(self.moved.values())
        references = (ROOT / "src/include/platform-files.txt").read_text(
            encoding="ascii").splitlines()
        self.references = {line for line in references if line and not line.startswith("#")}
        self.check_worktree()
        self.check_input_header()

    def git(self, *args):
        return subprocess.run(["git", "--no-optional-locks", "--literal-pathspecs",
                               "-C", self.directory, *args], capture_output=True)

    def git_output(self, *args):
        result = self.git(*args)
        if result.returncode:
            raise ValueError("git %s failed: %s" %
                             (args[0], os.fsdecode(result.stderr).strip()))
        return os.fsdecode(result.stdout).split("\0")[:-1]

    def check_worktree(self):
        references = sorted(self.references)
        diff = self.git("diff", "--quiet", "HEAD", "--", *references)
        if diff.returncode == 1:
            changed = self.git_output("diff", "--name-only", "--no-renames", "-z", "HEAD", "--", *references)
            raise ValueError("platform files differ from the pin: " + ", ".join(changed))
        if diff.returncode:
            raise ValueError("git diff failed: " + os.fsdecode(diff.stderr).strip())

        # Limit the scan to directories that supply build inputs.
        directories = sorted({PurePosixPath(path).parent.as_posix() for path in references})
        status = self.git_output("status", "--porcelain", "-z", "--untracked-files=all",
                                 "--ignored=matching", "--no-renames", "--", *directories)
        changed = []
        for entry in status:
            name = entry[3:]
            if entry.startswith("!! "):
                if name.endswith(".pyc") and not name.endswith("/"):
                    continue
                # Git reports an ignored cache directory as a single entry.
                folder = self.directory / name
                if (name.endswith("/") and folder.name == "__pycache__" and folder.is_dir()
                        and all(item.suffix == ".pyc" and item.is_file() for item in folder.iterdir())):
                    continue
            changed.append(name)
        if changed:
            raise ValueError("non-clean platform input directories: " + ", ".join(sorted(changed)))
        for path in references:
            self.platform_file(path)

    def check_input_header(self):
        platform_header = self.directory / "src/host/nt/usbinput.h"
        if platform_header.is_file():
            def declarations(path):
                data = path.read_bytes().replace(b"\r\n", b"\n")
                return re.sub(rb"/\*.*?\*/", b" ", data, flags=re.S)

            if declarations(ROOT / "src/nt/usbinput.h") != declarations(platform_header):
                raise ValueError("usbinput.h fork differs: src/nt/usbinput.h and "
                                 "platform src/host/nt/usbinput.h declarations must match")

    @staticmethod
    def require_file(path):
        if not path.is_file():
            raise ValueError("build input missing: " + str(path))
        return path

    def platform_file(self, path):
        if path not in self.references:
            raise ValueError("platform build input missing from platform-files.txt: " + path)
        return self.require_file(self.directory / path)

    def resolve(self, old_path):
        if old_path in self.moved:
            return self.require_file(ROOT / self.moved[old_path])
        return self.layout_file(old_path)

    def layout_file(self, path):
        if path in self.local_paths:
            return self.require_file(ROOT / path)
        return self.platform_file(path)


def checked_platform(directory=None):
    try:
        return PlatformPaths(directory)
    except (OSError, ValueError) as error:
        sys.exit("platform pin: " + str(error))


def main():
    parser = argparse.ArgumentParser(description="Check the NT platform pin and referenced files.")
    platform_argument(parser)
    paths = checked_platform(parser.parse_args().platform_dir)
    print("platform pin PASS (%d files)" % len(paths.references))


if __name__ == "__main__":
    main()
