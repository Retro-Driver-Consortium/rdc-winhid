#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host tests of the I2C route quirks (record 0031): i2cquirk.c.
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../../build/host-i2cquirk}
mkdir -p "$OUT"

CFLAGS="-std=c89 -pedantic -Wall -Wextra -Werror -O2"

gcc $CFLAGS -o "$OUT/tquirk" tquirk.c ../i2cquirk.c
"$OUT/tquirk"

# The same tests under the address and undefined behaviour sanitizers, where the compiler has them.
if echo 'int main(void){return 0;}' | gcc -x c -fsanitize=address,undefined -o "$OUT/sancheck" - 2>/dev/null; then
    gcc $CFLAGS -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$OUT/tquirk_san" tquirk.c ../i2cquirk.c
    "$OUT/tquirk_san" > "$OUT/tquirk_san.log" 2>&1 || { cat "$OUT/tquirk_san.log"; echo "FAIL the tests under the sanitizers"; exit 1; }
    echo "PASS the tests under the sanitizers"
else
    echo "PASS the sanitizers are not available here: skipped"
fi

# planted <name> <sed expression> <the FAIL line that must appear>
planted()
{
    name=$1; expr=$2; want=$3
    mkdir -p "$OUT/$name"
    sed "$expr" ../i2cquirk.c > "$OUT/$name/i2cquirk.c"
    if cmp -s ../i2cquirk.c "$OUT/$name/i2cquirk.c"; then
        echo "FAIL the $name fault did not apply"
        exit 1
    fi
    # the altered copy finds i2cquirk.h and i2cseq.h through -I.. (this directory's parent)
    gcc $CFLAGS -I.. -o "$OUT/$name/tquirk" tquirk.c "$OUT/$name/i2cquirk.c" 2>"$OUT/$name/build.log" || {
        cat "$OUT/$name/build.log"; echo "FAIL the $name fault did not build"; exit 1; }
    status=0
    "$OUT/$name/tquirk" > "$OUT/$name/run.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "FAIL $want" "$OUT/$name/run.log"; then
        cat "$OUT/$name/run.log"
        echo "FAIL the planted $name fault did not fail \"$want\""
        exit 1
    fi
    echo "PASS the planted $name fault fails \"$want\""
}

# A lookup that stops at the first matching row (i2c_hid_lookup_quirk has no break).
planted firstwins 's/            quirks = t\[i\].quirks;/            { quirks = t[i].quirks; break; }/' \
    "quirk last row wins"
# BAD_INPUT_SIZE clamping one byte short.
planted clamp 's/        ret_size = size;/        ret_size = (tw_u16)(size - 1);/' \
    "input oversized clamped"
# The HID route taken without the _DSM register, ahead of the protocol decoders.
planted routeorder 's/if (hid \&\& !ignored \&\& dsm == I2CQ_DSM_OK) return I2CQ_ROUTE_HID;/if (hid \&\& !ignored) return I2CQ_ROUTE_HID;/' \
    "acpi elan hid without dsm"
# Constant inputs counted by the group scan.
planted constinput 's/if (!(data \& 1) \&\& has_usage/if (has_usage/' \
    "group constant input"

# Alternative delimiter sets taken as usages.
planted delimiter 's/if (branch > 1 \&\& (tag == 0x0/if (branch > 99 \&\& (tag == 0x0/' \
    "group delimiter alternative ignored"

echo "PASS all I2C quirk tests"
