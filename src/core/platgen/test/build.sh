# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
cd "$(dirname "$0")/../../../.."
root=$(pwd -P)
: "${PLATFORMDIR:?Set PLATFORMDIR to the pinned platform checkout}"
[ -f "$PLATFORMDIR/src/common/winusb9x/winapi.h" ]
[ ! -L "$root/out" ]
[ ! -L "$root/out/host-platgen" ]
out=$root/out/host-platgen
mkdir -p "$out"
out=$(cd "$out" && pwd -P)
[ "$out" = "$root/out/host-platgen" ]
export TMPDIR="$out"

test_bin=$out/tplatgen
[ ! -L "$test_bin" ]
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
    -Isrc/include -Isrc/core/platgen -I"$PLATFORMDIR/src/common/winusb9x" -I"$PLATFORMDIR/include" -o "$test_bin" \
    src/core/platgen/test/tplatgen.c src/core/platgen/platgen.c
"$test_bin"

test_bin=$out/tcoexist
[ ! -L "$test_bin" ]
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
    -Isrc/include -Isrc/vxd -Isrc/core/platgen \
    -isystem "$PLATFORMDIR/src/common/winusb9x" -I"$PLATFORMDIR/include" \
    -isystem "$PLATFORMDIR/src/i2c/i2chid" -o "$test_bin" \
    src/core/platgen/test/tcoexist.c src/core/platgen/platgen.c src/vxd/coexist.c
"$test_bin"
