#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host tests of the Wacom decoders, their mode program and the presented descriptors.
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../../build/host-twacom}
mkdir -p "$OUT"

CFLAGS="-std=c89 -pedantic -Wall -Wextra -Werror -Wno-long-long -O2"
CORE="../../core/twhid.c ../../bind/tbind.c"

gcc $CFLAGS -o "$OUT/twctest" twctest.c ../twacom.c ../twcdesc.c $CORE
"$OUT/twctest"

if echo 'int main(void){return 0;}' | gcc -x c -fsanitize=address,undefined -o "$OUT/sancheck" - 2>/dev/null; then
    gcc $CFLAGS -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$OUT/twctest_san" twctest.c ../twacom.c ../twcdesc.c $CORE
    "$OUT/twctest_san" > "$OUT/twctest_san.log" 2>&1 || { cat "$OUT/twctest_san.log"; echo "FAIL the tests under the sanitizers"; exit 1; }
    echo "PASS the tests under the sanitizers"
else
    echo "PASS the sanitizers are not available here: skipped"
fi

# planted <name> <file> <sed expression> <the FAIL line that must appear>
planted()
{
    name=$1; file=$2; expr=$3; want=$4
    mkdir -p "$OUT/$name"
    cp ../twacom.c ../twacom.h ../twcdesc.c ../twcdesc.h "$OUT/$name/"
    sed "$expr" "../$file" > "$OUT/$name/$file"
    if cmp -s "../$file" "$OUT/$name/$file"; then
        echo "FAIL the $name fault did not apply"
        exit 1
    fi
    sed 's#"\.\./twacom\.h"#"twacom.h"#; s#"\.\./twcdesc\.h"#"twcdesc.h"#' twctest.c > "$OUT/$name/twctest.c"
    # "../core/twcore.h" and "../bind/tbind.h" are found through -I.. (this directory's parent)
    gcc $CFLAGS -I.. -o "$OUT/$name/twctest" "$OUT/$name/twctest.c" \
        "$OUT/$name/twacom.c" "$OUT/$name/twcdesc.c" $CORE 2>"$OUT/$name/build.log" || {
        cat "$OUT/$name/build.log"; echo "FAIL the $name fault did not build"; exit 1; }
    status=0
    "$OUT/$name/twctest" > "$OUT/$name/run.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "FAIL $want (line" "$OUT/$name/run.log"; then
        cat "$OUT/$name/run.log"
        echo "FAIL the planted $name fault did not fail \"$want\""
        exit 1
    fi
    echo "PASS the planted $name fault fails \"$want\""
}

planted graphirepressure twacom.c 's/((d\[7\] \& 0x03) << 8)/((d[7] \& 0x00) << 8)/' \
    "graphire pressure"
planted bamboofar twacom.c 's/if (!s->range) return TWC_NONE;         \/\* not yet/if (0) return TWC_NONE; \/* not yet/' \
    "bamboo far"
planted tpcrubber twacom.c 's/(d\[1\] \& 0x0C) != 0/(d[1] \& 0x04) != 0/' \
    "tpc eraser hover"
planted mttpcstride twacom.c 's/? 11 : 7;/? 11 : 8;/' \
    "six contacts"
planted moderetries twacom.c 's/steps\[2\].retries = 5;/steps[2].retries = 4;/' \
    "six mismatches end as an optional failure"
planted nativetip twcdesc.c 's/native ? 0x04 : 0x05/native ? 0x05 : 0x05/' \
    "graphire eraser, native"

echo "PASS all Wacom decoder tests"
