#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host test of the collection-step prefixes of tdevid.h (record 0030, section 9 item 3).
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../build/host-tdevid}
mkdir -p "$OUT"
CFLAGS="-std=c89 -pedantic -Wall -Wextra -Werror -O2"
gcc $CFLAGS -o "$OUT/tdevidtest" tdevidtest.c
"$OUT/tdevidtest"

# planted NAME SED-EXPRESSION EXPECTED-FAILING-CASE
planted()
{
    mkdir -p "$OUT/$1/guest"
    sed "$2" guest/tdevid.h > "$OUT/$1/guest/tdevid.h"
    if cmp -s guest/tdevid.h "$OUT/$1/guest/tdevid.h"; then
        echo "FAIL the $1 mutation did not apply"
        exit 1
    fi
    sed 's|#include "guest/tdevid.h"|#include "guest/tdevid.h" /* planted */|' tdevidtest.c > "$OUT/$1/tdevidtest.c"
    gcc $CFLAGS -o "$OUT/$1/tdevidtest" "$OUT/$1/tdevidtest.c"
    status=0
    "$OUT/$1/tdevidtest" > "$OUT/$1.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "FAIL $3:" "$OUT/$1.log"; then
        cat "$OUT/$1.log"
        printf 'FAIL the %s mutation did not fail: %s\n' "$1" "$3"
        exit 1
    fi
    printf 'PASS the %s mutation fails: %s\n' "$1" "$3"
}

# A prefix that drops the function part reaches the sibling's collections.
planted dropmi 's/    if (mi) tdev_put(hid, \&h, mi, 6);/    (void)mi;/' 'USB\VID_1209&PID_0007&MI_01'
# A prefix that keeps the revision matches no instance id.
planted keeprev 's/        rev = 1;/        rev = 1; mi = p;/' 'usb\vid_04f3&pid_2d4a&rev_5711'
# A node matched by a prefix of its hardware id: a whole-device id would take a function node.
planted idprefix 's/        if (!id\[i\] \&\& start + i == at) return 1;/        if (!id[i]) return 1;/' 'a prefix of an id'
echo "PASS tdevid host tests"
