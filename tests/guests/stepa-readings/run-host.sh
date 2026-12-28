# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
cd "$(dirname "$0")"
if [ "$#" -lt 1 ]; then
    echo "usage: sh run-host.sh /path/to/rig/guests [--dump]" >&2
    exit 2
fi
"${PYTHON:-python3}" -I -B -c '
from pathlib import Path
import runpy
import sys
sys.path[:0] = [str(Path.cwd()), str(Path(sys.argv[1]).resolve())]
if sys.argv[2:] == ["--dump"]:
    runpy.run_module("dump_hold", run_name="__main__")
else:
    import unittest
    unittest.main(module="test_stepa", argv=["test_stepa"])
' "$@"
