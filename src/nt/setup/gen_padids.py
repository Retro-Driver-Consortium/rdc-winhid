# SPDX-License-Identifier: GPL-2.0-or-later
"""Write padids.h, the hardware IDs Setup gives the hosted game pad driver.

    python gen_padids.py           write the header
    python gen_padids.py --check   fail when the header is stale

The IDs are the [Models] of src/wdm/pad/rdcupad9.inf, the full device list. A
registry value longer than a snapshot is journaled as the SHA-256 of its
UTF-16 text, so the digest is here too. A release that changes the list keeps
the earlier one for Setup's inverse: Setup writes only lists it holds.
"""
import hashlib
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
INF = HERE.parents[1] / "wdm/pad/rdcupad9.inf"
HEADER = HERE / "padids.h"


def ids(inf=INF):
    text = inf.read_text(encoding="ascii")
    models = re.search(r"^\[Models\]\s*$(.*?)^\[", text, re.M | re.S)[1]
    found = re.findall(r"^%\w+%\s*=\s*RDCUPAD\s*,\s*(USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4})\s*$", models, re.M)
    lines = [l for l in models.splitlines() if l.strip() and not l.lstrip().startswith(";")]
    if not found or len(found) != len(lines) or len(set(found)) != len(found):
        raise SystemExit(f"{inf.name}: a [Models] line is not one plain hardware ID")
    return found


def header():
    names = ids()
    if ids(INF.with_name("rdcupadw.inf")) != names:
        raise SystemExit("rdcupadw.inf: its [Models] are not those of rdcupad9.inf")
    value = "".join(n + "\0" for n in names) + "\0"
    digest = hashlib.sha256(value.encode("utf-16-le")).digest()
    out = ["/* SPDX-License-Identifier: GPL-2.0-or-later */",
           "/* Written by gen_padids.py from src/wdm/pad/rdcupad9.inf. */",
           "#ifndef RDC_PADIDS_H", "#define RDC_PADIDS_H", "",
           "static const char pad_hardware_ids[] ="]
    out += ['    "%s\\0"' % n.replace("\\", "\\\\") for n in names]
    out[-1] += ";"
    out += ["", "/* SHA-256 of the list as the registry holds it. */",
            "static const unsigned char pad_ids_digest[32] = {"]
    for i in range(0, 32, 8):
        out.append("    " + ", ".join("0x%02x" % b for b in digest[i:i + 8]) + ("," if i < 24 else ""))
    out += ["};", "", "#endif", ""]
    return "\r\n".join(out).encode("ascii")


def main():
    data = header()
    if sys.argv[1:] == ["--check"]:
        if not HEADER.is_file() or HEADER.read_bytes() != data:
            raise SystemExit("padids.h is stale: run gen_padids.py")
        return
    if sys.argv[1:]:
        raise SystemExit(__doc__)
    HEADER.write_bytes(data)


if __name__ == "__main__":
    main()
