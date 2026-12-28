#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
platform=${1:-"$here/../../../../plat-dev"}
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT

nt="$platform/src/common/winusbnt"
# USB_HARNESS defines ULONG as unsigned long, so build with the ILP32 ABI.
gcc -m32 -DUSB_HARNESS \
    -I"$nt" -I"$platform/src/host/nt" -I"$platform/src/i2c/i2chidnt" \
    "$here/check-ssdt.c" "$nt/acpi.c" "$nt/aml.c" -o "$scratch/check-ssdt"

python3 -I -B - "$here/ssdt-i2chid.aml" "$scratch" <<'PY'
from pathlib import Path
from struct import pack
import sys

table = Path(sys.argv[1]).read_bytes()
scratch = Path(sys.argv[2])


def altered(before, after):
    if len(before) != len(after) or table.count(before) != 1:
        raise ValueError("expected one mutation site")
    copy = bytearray(table.replace(before, after))
    copy[9] = 0
    copy[9] = -sum(copy) & 0xFF
    return copy


(scratch / "wrong-hid.aml").write_bytes(altered(b"PNP0C50\0", b"PNP0C51\0"))
(scratch / "wrong-address.aml").write_bytes(
    altered(pack("<IH", 400_000, 0x2C), pack("<IH", 400_000, 0x2D))
)
broken = bytearray(table)
broken[9] ^= 1
(scratch / "bad-checksum.aml").write_bytes(broken)
PY

"$scratch/check-ssdt" "$here/ssdt-i2chid.aml"

reject() {
    status=0
    "$scratch/check-ssdt" "$scratch/$1.aml" || status=$?
    if [ "$status" -ne "$2" ]; then
        printf 'FAIL %s (expected exit %s, got %s)\n' "$1" "$2" "$status" >&2
        exit 1
    fi
    printf 'PASS %s rejected (exit %s)\n' "$1" "$status"
}

reject wrong-hid 3
reject wrong-address 4
reject bad-checksum 2
