#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host test of HID_I2C_MODULE_KBD (modkbd.c), and the same with
# altered copies, which must fail. Linux with gcc -m32, from the repository's root:
#   PLATFORMDIR=... sh src/core/i2chid/dos9x/test/modkbd.sh OUT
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
        $T/modkbd.c src/core/hid/hidkeyboard.c "$from/i2c.c" src/dos/core/hidmouse.c src/core/engine/dos9x/ptp.c src/core/hid/hidwalk.c \
        -o "$OUT/$name"
}

O="-DHID_I2C_ASK_FIRST -DHID_I2C_MODULE_KBD"
build modkbd src/core/i2chid/dos9x $O
"$OUT/modkbd"

alter() {       # name, file, sed expression: altered copies of the three files have to fail
    mkdir -p "$OUT/$1.src"
    cp src/core/i2chid/dos9x/i2c.c src/core/i2chid/dos9x/i2c-client.inc src/core/i2chid/dos9x/i2c-kbd.inc "$OUT/$1.src/"
    sed "$3" "src/core/i2chid/dos9x/$2" > "$OUT/$1.src/$2"
    if cmp -s "src/core/i2chid/dos9x/$2" "$OUT/$1.src/$2"; then echo "modkbd: $1 changes nothing"; exit 1; fi
    build "$1" "$OUT/$1.src" $O
    if "$OUT/$1" > "$OUT/$1.log"; then echo "modkbd: $1 passes"; exit 1; fi
    grep -q "modkbd: FAILED" "$OUT/$1.log" || { echo "modkbd: $1 does not run to its end"; exit 1; }
    echo "altered copy fails: $1"
}
alter always-taken i2c-kbd.inc 's/^    if (!plat_kbd_wanted()) return 0;/    ;/'
alter letters-wanted i2c.c 's/#define KBD_WANTED() plat_kbd_wanted()/#define KBD_WANTED() 1/'
alter not-again i2c-kbd.inc 's/^        if (!d->waking .*) set_up_again(d);/        ;/'
alter lights-lost i2c-kbd.inc 's/^    if (d->kbd) d->kbd->leds = leds;/    ;/'
alter slow-tick i2c.c 's/kbd_down(d) ? 200UL/kbd_down(d) ? 250UL/'
alter repeats-reset i2c-kbd.inc 's/HidKbdRepeatStop(&k->ring.Timer, &k->ring.Repeat);/if (d->again == AGAIN_ASKED) HidKbdRepeatStop(\&k->ring.Timer, \&k->ring.Repeat);/'
alter repeats-on i2c-kbd.inc 's/HidKbdRepeatStop(&k->ring.Timer, &k->ring.Repeat);/;/'
alter shift-stays i2c.c 's/^        kbd_release(d);  .*/        ;/'
alter release-owed i2c-kbd.inc 's/^        hidkbd_ring_tick(&k->ring, now, kbd_emit, NULL);\(.\{0,1\}\)$/        if (!d->again) hidkbd_ring_tick(\&k->ring, now, kbd_emit, NULL);\1/'
alter silent-pad i2c.c 's/if (silent \&\& !KBD_PRESENT(d)) {/if (0) {/'
alter resets-on i2c.c 's/^            d->again = AGAIN_RESET;/            ;/'
alter modes-lost i2c.c 's/d->again = d->ptp ? AGAIN_MODES : AGAIN_NO;/d->again = AGAIN_NO;/'
alter modes-every-poll i2c.c 's/^    d->again_at = now;/    if (d->again != AGAIN_MODES) d->again_at = now;/'
alter end-not-told i2c.c 's/if (d->again == AGAIN_RESET \&\& !d->reset_pending) {/if (0) {/'
alter given-up i2c.c 's/        if (!hid_cmd(d, 8, 0, 0, NULL, 0) \&\& !start_reset(d))/        hid_cmd(d, 8, 0, 0, NULL, 0), start_reset(d);/'
alter flaky-lost i2c.c 's/^        d->kbd->faults = 0;  .*/        ;/'
alter mute-refused i2c.c 's/^            if (!plat_kbd_wanted())/            if (1)/'
alter fault-final i2c-client.inc 's/later_add(o, a, s.resource, !path, d)) {/0) {/'
alter bus-final i2c-client.inc 's/if (path \&\& KBD_WANTED() \&\& later_add(o, a, s.resource, 0, NULL)) {/if (0) {/'
alter one-try i2c.c 's/^        if (!KBD_WANTED()) leave_alone(d);      .*/        leave_alone(d);/'
alter blank-taken i2c.c 's/result = rd_status = -1;/;/'
alter slept-between i2c.c 's/^    if (KBD_WANTED()) d->no_sleep = 1; .*set up again soon.*/    d->no_sleep = 0;/'
alter waits i2c.c 's/^    if (TRYING()) {             .*/    if (0) {/'
alter end-never i2c-client.inc 's/else if (plat_ms() - l->at >= (l->missed ? WAKING_MS : RESET_TIMEOUT_MS)) {/else if (0) {/'
alter kept-trying i2c-client.inc 's/^        if (!KBD_WANTED()) {            .*/        if (0) {/'
alter garbled-final i2c.c 's/^        d->garbled = 1;/        d->garbled = 0;/'
alter garbled-left i2c.c 's/^        d->garbled = 1;/        d->garbled = (u8)!(TRYING() \&\& trying->sum == d->asked_sum);/'
alter same-every-second i2c-client.inc 's/#define LATER_SLOW_MS 8000UL/#define LATER_SLOW_MS 1000UL/'
alter no-memory-final i2c-client.inc 's/^                result = HID_SETUP_RETRY;/                ;/'
alter pathless-final i2c-client.inc 's/if ((path || d->descriptor_found) \&\& later_add/if (path \&\& later_add/'
alter asked-thrice i2c.c 's/^        if (TRYING() \&\& \*result) break;/        ;/'
alter hung-every-poll i2c.c 's/^        d->missed = result < 0 .*;/        d->missed = 0;/'
alter end-every-poll i2c-client.inc 's/l->phase == LATER_RESET \&\& l->missed \&\&/0 \&\&/'
alter line-not-heard i2c-client.inc 's/^            if (!l->seen \&\& plat_ms.*goto out;/            ;/'
alter reset-hurried i2c-client.inc 's/(l->missed ? WAKING_MS : RESET_TIMEOUT_MS)/RESET_TIMEOUT_MS/'
alter reset-each-second i2c-client.inc 's/l->phase == LATER_READY \&\& l->at - l->reset_at >= WAKING_MS/l->phase == LATER_READY/'
alter resume-hurried i2c-kbd.inc 's/if (!d->waking || .*) set_up_again/if (1) set_up_again/'
alter read-at-once i2c.c 's/(d->again_at == now ||/(0 ||/'
alter line-passed-over i2c.c 's/d->gctl\[0\] \&\& now - d->again_at < RESET_TIMEOUT_MS/0 \&\& now - d->again_at < RESET_TIMEOUT_MS/'
alter guard-cleared i2c.c 's/^        d->missed = result < 0 .*;/&  if (result >= 0) d->waking = 0;/'
alter lights-missed i2c.c 's/^            kbd_restart(d);/            ;/'
alter modes-missed i2c.c 's/^            if (d->ptp) d->again = AGAIN_MODES;/            ;/'
alter later-missed i2c-client.inc 's/if (starting \&\& !reason \&\& KBD_WANTED()) d->waking = d->relight = 1;/;/'
alter missed-for-good i2c.c 's/d->waking \&\& now - d->reset_started < SETTLED_MS/d->waking/'
alter four-seconds i2c.c 's/#define WAKING_MS 5000UL/#define WAKING_MS 4000UL/'
alter half-second i2c.c 's/now - d->again_at < RESET_TIMEOUT_MS . 2/now - d->again_at < 900/'
alter no-switch-later i2c.c 's/if (d->again == AGAIN_RESET \&\& KBD_WANTED() \&\&/if (d->again == AGAIN_RESET \&\&/'
alter unpowered i2c.c 's/^        d->powered = 1;  .*/        ;/'
alter guess-by-guess i2c.c 's/plat_ms() - asked_at >= SLOW_MS/0/'
alter list-kept i2c-client.inc 's/^        if (l->owner == o) l->gone = 1;/        ;/'
alter every-poll i2c-client.inc 's/#define LATER_MS 1000UL/#define LATER_MS 0UL/'
alter modes-final i2c.c 's/if (result \&\& KBD_WANTED()) {   .*/if (0) {/'
alter reads-on i2c.c 's/^            kbd_wish(d);  .*/            ;/'
alter slow-watch i2c.c 's/kbd_down(d) ? 200UL : 1000UL/1000UL/'
alter wish-ignored i2c-kbd.inc 's/^        leave_device(d);/        ;/'
alter forgotten i2c-client.inc 's/^    leave_alone(d);/    ;/'
alter slept i2c-client.inc 's/^    d->no_sleep = 1;/    d->sleep_due = 1;/'
alter rate-fixed i2c-kbd.inc 's/HidKbdTypematic(&k->ring.Timer, delay, rate);/;/'
