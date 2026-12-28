# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
ulimit -c 0
cd "$(dirname "$0")/../../../.."
root=$(pwd -P)
[ ! -L "$root/out" ]
[ ! -L "$root/out/host-store" ]
out=$root/out/host-store
mkdir -p "$out"
[ "$(cd "$out" && pwd -P)" = "$out" ]
export TMPDIR="$out"

store=src/core/store
if [ "$#" -eq 0 ]; then
    for source in "$store"/test/t*.c; do
        name=${source##*/t}
        set -- "$@" "${name%.c}"
    done
fi

for name do
    case "$name" in
        ''|*[!a-zA-Z0-9_]*) echo "Invalid test name: $name" >&2; exit 1 ;;
    esac
    binary=$out/t$name
    [ ! -L "$binary" ]
    gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
        -Isrc/include -I"$store" -I"$store/test" -o "$binary" \
        "$store/test/t$name.c" "$store"/*.c "$store/test/fakestore.c"
    "$binary"
done
