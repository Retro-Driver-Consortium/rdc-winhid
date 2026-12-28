# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise build ID selection in a checkout and a plain archive."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("gen-build-id.py").resolve()


class BuildIdTest(unittest.TestCase):
    def setUp(self):
        # Keep even temporary files in the build workspace.
        temp = tempfile.TemporaryDirectory(dir=OUTPUT)
        self.addCleanup(temp.cleanup)
        self.archive = Path(temp.name)
        self.scripts = self.archive / "scripts"
        self.scripts.mkdir()
        self.script = self.scripts / SCRIPT.name
        shutil.copyfile(SCRIPT, self.script)
        self.header = self.archive / "build.h"
        self.env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(OUTPUT))
        self.env.pop("RDCH_BUILD_ID", None)

    def check_build(self, expected, script=None):
        result = subprocess.run(
            [sys.executable, "-B", str(script or self.script), str(self.header)],
            env=self.env, capture_output=True, text=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.header.read_text().splitlines(), [
            f'#define RDCH_BUILD "{expected}"',
            f'#define RDCH_BUILD_TEXT "{expected}\\0"',
            f'#define RDCH_BUILD_ID 0x{expected}UL',
        ])

    def test_override_beats_archive_and_git(self):
        (self.scripts / "build-id.txt").write_text("ca11ab1e\n", encoding="ascii")
        self.env["RDCH_BUILD_ID"] = "1234ABCD"
        self.check_build("1234abcd")
        self.check_build("1234abcd", SCRIPT)

    def test_git_ignores_bad_override(self):
        try:
            head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=SCRIPT.parent,
                                  capture_output=True, text=True)
        except OSError:
            self.skipTest("requires git")
        if head.returncode:
            self.skipTest("requires a git checkout")
        self.env["RDCH_BUILD_ID"] = "1234abcd "
        self.check_build(head.stdout[:8].lower(), SCRIPT)

    def test_archive_id_ignores_bad_override(self):
        self.env["RDCH_BUILD_ID"] = "no-id"
        (self.scripts / "build-id.txt").write_bytes(b"CA11AB1E\r\n")
        self.check_build("ca11ab1e")

    def test_archive_without_id_or_git(self):
        self.env["PATH"] = str(self.archive)
        self.check_build("00000000")

    def test_archive_inside_another_checkout(self):
        # No ceiling: git would find the enclosing checkout's HEAD.
        self.env.pop("GIT_CEILING_DIRECTORIES", None)
        (self.scripts / "build-id.txt").write_text("ca11ab1e\n", encoding="ascii")
        self.check_build("ca11ab1e")

    def test_archive_with_invalid_id_file(self):
        (self.scripts / "build-id.txt").write_bytes(b"12345678\n87654321\n")
        self.check_build("00000000")


if __name__ == "__main__":
    OUTPUT = Path(sys.argv.pop(1)).resolve()
    unittest.main()
