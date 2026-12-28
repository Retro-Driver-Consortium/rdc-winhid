# SPDX-License-Identifier: GPL-2.0-or-later
"""Check NT Setup sources and any supplied SETUP.EXE images."""
from pathlib import Path
import subprocess
import sys


if __name__ == "__main__":
    build = Path(__file__).resolve().parents[1] / "src/nt/setup/build.py"
    images = [arg for image in sys.argv[1:] for arg in ("--check-image", image)]
    sys.exit(subprocess.call([sys.executable, "-B", build, *(images or ["--check-sources"])]))
