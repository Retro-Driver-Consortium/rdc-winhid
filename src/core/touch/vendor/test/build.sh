#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host tests of the vendor packet touch panel decoders and their start programs (run
# through tb_run of src/core/touch/bind).
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../../build/host-tvendor}
mkdir -p "$OUT"

CFLAGS="-std=c89 -pedantic -Wall -Wextra -Werror -O2"

gcc $CFLAGS -o "$OUT/tvtest" tvtest.c ../tvendor.c ../tvstart.c ../../bind/tbind.c
"$OUT/tvtest"

# The same tests under the address and undefined behaviour sanitizers, where the compiler has them.
if echo 'int main(void){return 0;}' | gcc -x c -fsanitize=address,undefined -o "$OUT/sancheck" - 2>/dev/null; then
    gcc $CFLAGS -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$OUT/tvtest_san" tvtest.c ../tvendor.c ../tvstart.c ../../bind/tbind.c
    "$OUT/tvtest_san" > "$OUT/tvtest_san.log" 2>&1 || { cat "$OUT/tvtest_san.log"; echo "FAIL the tests under the sanitizers"; exit 1; }
    echo "PASS the tests under the sanitizers"
else
    echo "PASS the sanitizers are not available here: skipped"
fi

# planted <name> <file> <sed expression> <the FAIL line that must appear>
planted()
{
    name=$1; file=$2; expr=$3; want=$4
    mkdir -p "$OUT/$name"
    cp ../tvendor.c ../tvendor.h ../tvstart.c ../tvstart.h "$OUT/$name/"
    sed "$expr" "../$file" > "$OUT/$name/$file"
    if cmp -s "../$file" "$OUT/$name/$file"; then
        echo "FAIL the $name fault did not apply"
        exit 1
    fi
    sed 's#"\.\./tvendor\.h"#"tvendor.h"#; s#"\.\./tvstart\.h"#"tvstart.h"#' tvtest.c > "$OUT/$name/tvtest.c"
    # "../core/twcore.h" of tvendor.h is found through -I.. (this directory's parent)
    gcc $CFLAGS -I.. -o "$OUT/$name/tvtest" "$OUT/$name/tvtest.c" \
        "$OUT/$name/tvendor.c" "$OUT/$name/tvstart.c" ../../bind/tbind.c 2>"$OUT/$name/build.log" || {
        cat "$OUT/$name/build.log"; echo "FAIL the $name fault did not build"; exit 1; }
    status=0
    "$OUT/$name/tvtest" > "$OUT/$name/run.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "FAIL $want (line" "$OUT/$name/run.log"; then
        cat "$OUT/$name/run.log"
        echo "FAIL the planted $name fault did not fail \"$want\""
        exit 1
    fi
    echo "PASS the planted $name fault fails \"$want\""
}

# A report type mask that keeps the touch bit takes no touching eGalax report.
planted egalaxmask tvendor.c 's/^#define EGALAX_PKT_TYPE_MASK        0xFE/#define EGALAX_PKT_TYPE_MASK        0xFF/' \
    "egalax down"
# Saving one byte too few of an incomplete packet breaks the split reads.
planted asmoffbyone tvendor.c 's/s->buf_len = (tw_u16)rem;/s->buf_len = (tw_u16)(rem - 1);/' \
    "egalax split at 1"
# The 3M position with its bytes swapped.
planted mtouchorder tvendor.c 's/s->x = ((tw_u32)pkt\[8\] << 8) | pkt\[7\];/s->x = ((tw_u32)pkt[7] << 8) | pkt[8];/' \
    "mtouch down"
# The DMC coordinate rate of 130 points instead of 150.
planted dmcrate tvstart.c 's/^#define TSC10_RATE_150      0x45/#define TSC10_RATE_150      0x44/' \
    "start dmc"

echo "PASS all vendor decoder tests"
