#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host test of HID_I2C_ASK_FIRST (askfirst.c), and the same without the option and with
# altered copies, which must fail. Linux with gcc -m32, from the repository's root:
#   PLATFORMDIR=... sh src/core/i2chid/dos9x/test/askfirst.sh OUT
set -eu
OUT=${1:?output folder}
P=${PLATFORMDIR:?the pinned platform checkout}
mkdir -p "$OUT"
T=src/core/i2chid/dos9x/test

build() {       # name, folder of i2c.c, options
    name=$1; from=$2; shift 2
    gcc -m32 -g -O1 -fno-builtin-strlcpy -w -DPKG_HID -DWIN9X -DRDCH_DOS_MODULE "-D__cdecl=" "-D__watcall=" "$@" \
        -I$T/dosmod -I"$from" -Isrc/dos/core -Isrc/core/i2chid/dos9x -Isrc/core/calib -Isrc/core/store -Isrc/include -Isrc/vxd \
        -Isrc/core/hid -Isrc/core/touch -Isrc/core/touch/host -I"$P/src/common/winusb9x" -I"$P/include" \
        -I"$P/include/i2c/9x" -I"$P/src/host/9x/core" -I"$P/src/i2c/i2chid" \
        $T/askfirst.c "$from/i2c.c" src/dos/core/hidmouse.c src/core/engine/dos9x/ptp.c src/core/hid/hidwalk.c \
        -o "$OUT/$name"
}

build askfirst src/core/i2chid/dos9x -DHID_I2C_ASK_FIRST
"$OUT/askfirst"
build without src/core/i2chid/dos9x
if "$OUT/without" > /dev/null; then echo "askfirst: passes without the option"; exit 1; fi

alter() {       # name, sed expression: an altered copy of i2c.c has to fail by a check of the test
    mkdir -p "$OUT/$1.src"
    sed "$2" src/core/i2chid/dos9x/i2c.c > "$OUT/$1.src/i2c.c"
    if cmp -s src/core/i2chid/dos9x/i2c.c "$OUT/$1.src/i2c.c"; then echo "askfirst: $1 changes nothing"; exit 1; fi
    build "$1" "$OUT/$1.src" -DHID_I2C_ASK_FIRST
    if "$OUT/$1" > "$OUT/$1.log"; then echo "askfirst: $1 passes"; exit 1; fi
    grep -q "askfirst: FAILED" "$OUT/$1.log" || { echo "askfirst: $1 does not run to its end"; exit 1; }
    echo "altered copy fails: $1"
}
alter taken-anyway 's/^    if (!taken) {\(.\{0,1\}\)$/    if (taken > 5) {\1/'
alter slept 's/^        d->no_sleep = 1;/        d->no_sleep = 0;/'
alter tried-again 's/^        if (!KBD_WANTED()) leave_alone(d);  *.. before the one try .*/        ;/'
alter table-full 's/        i = left_next;/        return;/'
alter unread-left 's/^    if (!taken \&\& !is_garbled(d, rd, rdlen)) leave_alone(d);/    ;/'
alter stop-in-read 's/if (result \&\& !d->raw_result \&\& taken > 0/if (0 \&\& taken > 0/'
alter try-lost 's/if (setup_transient(d->raw_result)) not_tried(d);/;/'
alter stop-hides-busy 's/^    d->raw_result = result;/    d->raw_result = d->closing || setup_cancelled(d->bus) ? I2C_IF_NOT_READY + 100 : result;/'
alter pad-awake 's/^    taken_as_ours(d);  .*/    ;/'
alter any-path 's/!strncmp(left_alone.i..path, path, sizeof(left_alone.i..path))/1/'
alter unknown-left 's/if (\*result || !rd\[0\] || rd\[0\] == 0xFF) return -1;/if (*result) return -1;/'
alter one-try 's/tries < 3/tries < 1/'
alter letters-taken 's/^    if (may_be_keyboard(rd, rdlen).*) {/    if (rdlen < 0) {/'
alter letters-after 's/if (taken < 0 \&\& may_be_keyboard(rd, rdlen).*) {/if (taken > 5) {/'
alter all-keys 's/it->UMin <= 0x0007001DUL \&\& last >= 0x00070004UL/it->UMin >= 0x00070000UL/'
alter no-list 's/for (k = 0; k < it->NUsages; k++)/for (k = 0; k < 0; k++)/'
alter broken-taken 's/^        return 1;\(.\{0,1\}\)$/        return 0;\1/'
alter left-forgotten 's/^        leave_alone(d);  *.. known now.*/        ;/'
alter overflow-taken 's/ids) != HID_PARSE_OK)/ids) < HID_PARSE_OK)/'
alter busy-loses 's/for (i = 0; i < 20 \&\& !TRYING() \&\& result == I2C_XFER_BUSY; i++) {\(.\{0,1\}\)$/for (i = 0; i < 0; i++) {\1/'
alter blank-known 's/^        if (!\*result \&\& (!rd\[0\] || rd\[0\] == 0xFF)) continue;  .*/        ;/'
alter busy-asleep 's/for (i = 0; i < 20 \&\& !TRYING() \&\& result == I2C_XFER_BUSY; i++) {\(.\{0,1\}\)$/for (i = 0; i < 20 \&\& taken < 0 \&\& result == I2C_XFER_BUSY; i++) {\1/'
alter reset-busy-loses 's/for (i = 0; i < 20 \(.*as below.*\)/for (i = 0; i < 0 \1/'
alter end-busy-loses 's/if (result == I2C_XFER_BUSY) continue;/;/'
alter try-kept 's/^            forget_left(d);/            ;/'
alter nothing-ours 's/^        if (!taken) {\(.\{0,1\}\)$/        if (taken > 5) {\1/'
alter told-anew 's/if (taken > 0 \&\& descriptor_sum(rd, rdlen) != d->asked_sum) {/if (taken > 5) {/'
alter list-cut 's/if (it->NUsages >= 32) /if (it->NUsages > 32) /'
