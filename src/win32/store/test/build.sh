# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
ulimit -c 0
cd "$(dirname "$0")/../../../.."
root=$(pwd -P)
[ ! -L "$root/out" ]
out=$root/out/host-winstore
[ ! -L "$out" ]
mkdir -p "$out"
[ "$(cd "$out" && pwd -P)" = "$out" ]
export TMPDIR="$out"
[ ! -L "$out/twinstore" ]
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 \
    -Isrc/core/store -Isrc/win32/store -o "$out/twinstore" \
    src/win32/store/test/twinstore.c src/win32/store/winfile.c \
    src/win32/store/winreg.c src/core/store/*.c
"$out/twinstore" "$@"
