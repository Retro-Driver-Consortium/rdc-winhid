#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host tests of the ELAN I2C touch screen decoder (record 0031, section 7): telan.c.
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../../build/host-telan}
mkdir -p "$OUT"

CFLAGS="-std=c89 -pedantic -Wall -Wextra -Werror -O2"

gcc $CFLAGS -o "$OUT/telantest" telantest.c ../telan.c
"$OUT/telantest"

# The same tests under the address and undefined behaviour sanitizers, where the compiler has them.
if echo 'int main(void){return 0;}' | gcc -x c -fsanitize=address,undefined -o "$OUT/sancheck" - 2>/dev/null; then
    gcc $CFLAGS -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$OUT/telantest_san" telantest.c ../telan.c
    "$OUT/telantest_san" > "$OUT/telantest_san.log" 2>&1 || { cat "$OUT/telantest_san.log"; echo "FAIL the tests under the sanitizers"; exit 1; }
    echo "PASS the tests under the sanitizers"
else
    echo "PASS the sanitizers are not available here: skipped"
fi

# planted <name> <sed expression> <the FAIL line that must appear>
planted()
{
    name=$1; expr=$2; want=$3
    mkdir -p "$OUT/$name"
    sed "$expr" ../telan.c > "$OUT/$name/telan.c"
    if cmp -s ../telan.c "$OUT/$name/telan.c"; then
        echo "FAIL the $name fault did not apply"
        exit 1
    fi
    # the altered copy finds telan.h through -I.. (this directory's parent)
    gcc $CFLAGS -I.. -o "$OUT/$name/telantest" telantest.c "$OUT/$name/telan.c" 2>"$OUT/$name/build.log" || {
        cat "$OUT/$name/build.log"; echo "FAIL the $name fault did not build"; exit 1; }
    status=0
    "$OUT/$name/telantest" > "$OUT/$name/run.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "FAIL $want" "$OUT/$name/run.log"; then
        cat "$OUT/$name/run.log"
        echo "FAIL the planted $name fault did not fail \"$want\""
        exit 1
    fi
    echo "PASS the planted $name fault fails \"$want\""
}

# The checksum taken over the checksum byte too.
planted checksum 's/for (i = 0; i < FW_POS_CHECKSUM; i++)/for (i = 0; i <= FW_POS_CHECKSUM; i++)/' \
    "elan single down"
# X taken from the Y nibble of the shared byte.
planted xnibble 's/tw_u16 x = (tw_u16)(((pos\[0\] \& 0xf0) << 4) | pos\[1\]);/tw_u16 x = (tw_u16)(((pos[0] \& 0x0f) << 8) | pos[1]);/' \
    "elan 12-bit position"
# The wait packet not entering the queue-header state.
planted waitstate 's/            s->wait_queue = 1;/            s->wait_queue = 0;/' \
    "elan wait skips until normal"
# The slot walk not ended by the finger count.
planted fingercount 's/for (i = 0; i < TE_MAX_CONTACTS \&\& n_fingers; i++)/for (i = 0; i < TE_MAX_CONTACTS; i++)/' \
    "elan count limits the slots"

echo "PASS all ELAN decoder tests"
