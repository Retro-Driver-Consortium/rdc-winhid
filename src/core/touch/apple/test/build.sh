#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host tests of the Apple USB trackpad decoders and mode switches (record 0032, section 11.1).
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../../build/host-tapple}
mkdir -p "$OUT"

CFLAGS="-std=c89 -pedantic -Wall -Wextra -Werror -O2"

gcc $CFLAGS -o "$OUT/tatest" tatest.c ../tapple.c
"$OUT/tatest"

# The same tests under the address and undefined behaviour sanitizers, where the compiler has them.
if echo 'int main(void){return 0;}' | gcc -x c -fsanitize=address,undefined -o "$OUT/sancheck" - 2>/dev/null; then
    gcc $CFLAGS -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$OUT/tatest_san" tatest.c ../tapple.c
    "$OUT/tatest_san" > "$OUT/tatest_san.log" 2>&1 || { cat "$OUT/tatest_san.log"; echo "FAIL the tests under the sanitizers"; exit 1; }
    echo "PASS the tests under the sanitizers"
else
    echo "PASS the sanitizers are not available here: skipped"
fi

# The same tests with a 32-bit long, as the driver targets have it (the tracker's 64-bit
# pairs and every tw_u32 hold to 32 bits there), where the compiler can build them.
if echo 'int main(void){return 0;}' | gcc -m32 -x c -o "$OUT/m32check" - 2>/dev/null; then
    gcc $CFLAGS -m32 -o "$OUT/tatest32" tatest.c ../tapple.c
    "$OUT/tatest32" > "$OUT/tatest32.log" 2>&1 || { cat "$OUT/tatest32.log"; echo "FAIL the tests with a 32-bit long"; exit 1; }
    echo "PASS the tests with a 32-bit long"
else
    echo "PASS a 32-bit build is not available here: skipped"
fi

# planted <name> <sed expression> <the FAIL line that must appear>: a sed-altered tapple.c
# must build and fail the named check.
planted()
{
    name=$1; expr=$2; want=$3
    mkdir -p "$OUT/$name"
    cp ../tapple.h "$OUT/$name/"
    sed "$expr" ../tapple.c > "$OUT/$name/tapple.c"
    if cmp -s ../tapple.c "$OUT/$name/tapple.c"; then
        echo "FAIL the $name fault did not apply"
        exit 1
    fi
    sed 's#"\.\./tapple\.h"#"tapple.h"#' tatest.c > "$OUT/$name/tatest.c"
    # "../core/twcore.h" of tapple.h is found through -I.. (this
    # directory's parent)
    gcc $CFLAGS -I.. -o "$OUT/$name/tatest" "$OUT/$name/tatest.c" "$OUT/$name/tapple.c" 2>"$OUT/$name/build.log" || {
        cat "$OUT/$name/build.log"; echo "FAIL the $name fault did not build"; exit 1; }
    status=0
    "$OUT/$name/tatest" > "$OUT/$name/run.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "FAIL $want" "$OUT/$name/run.log"; then
        cat "$OUT/$name/run.log"
        echo "FAIL the planted $name fault did not fail \"$want\""
        exit 1
    fi
    echo "PASS the planted $name fault fails \"$want\""
}

# The tracker costing X linearly, as the sum of the axis distances does: parallel motion
# along X ties and swaps.
planted trackcost 's/wsquare_add(r, (tw_u32)dx);/{ struct wide t; wset(\&t, (tw_u32)dx); wadd(r, \&t); }/' \
    "track parallel motion at an axis-sum tie keeps ids"
# The TYPE4 finger blocks read without the extra header word.
planted type4delta 's/^#define DELTA_TYPE4         (1 \* 2)/#define DELTA_TYPE4         (0 * 2)/' \
    "bcm type4 one finger"
# The Magic Trackpad 2 Y bits taken one bit too low in t[1].
planted mt2ybits 's/(tw_s32)(t\[1\] >> 5)/(tw_s32)(t[1] >> 4)/' \
    "mt2 fixed block"
# The TYPE1 switch back to HID mode writes 0 instead of 8.
planted modeoff 's/^#define USBMSG_TYPE1        8, 0x300, 0, 0, 0x1, 0x8/#define USBMSG_TYPE1        8, 0x300, 0, 0, 0x1, 0x0/' \
    "mode wellspring off"

echo "PASS all Apple trackpad tests"
