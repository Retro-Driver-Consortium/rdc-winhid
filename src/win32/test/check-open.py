# SPDX-License-Identifier: GPL-2.0-or-later
"""Keep the client from dynamically loading the 9x VxD by file name."""
from pathlib import Path
import re

source = Path(__file__).resolve().parents[1] / 'client.c'
if re.search(r'CreateFileA?\s*\([^;]*"[^"\r\n]*RDCHID\.VXD"', source.read_text(), re.I):
    raise SystemExit('Client opens RDCHID.VXD by file name')
print('Client opens the running VxD by module name only')
