#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
hid=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
out=${1:?Usage: sh test-hold.sh scratch-output-directory}
mkdir -p "$out"
export TMPDIR="$(CDPATH= cd -- "$out" && pwd)"

python3 -B "$hid/gen_kbdhold.py" --check
"${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror \
    "$hid/test/tkbdhold.c" "$hid/kbdhold.c" -o "$out/tkbdhold"
"$out/tkbdhold" "$hid/kbdhold.tsv" "$out/c-table.bin"
"${NASM:-nasm}" -f bin -I "$hid/" -o "$out/asm-table.bin" "$hid/test/tkbdhold.asm"
cmp "$out/asm-table.bin" "$out/c-table.bin"
printf 'Matching NASM and C table bytes: %s\n' "$(wc -c < "$out/c-table.bin")"
