#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host test of the 9x gesture engine: sh build.sh (WSL or Linux, gcc).
set -eu
cd "$(dirname "$0")/../../../../.."
out=${OUTDIR:-$PWD/out/host/ptp9}
platform=${PLATFORMDIR:-$PWD/../plat-dev}
case "$platform" in ?:[\\/]*) platform=$(wslpath -u "$platform");; esac
mkdir -p "$out"
engine=src/core/engine/dos9x/ptp.c

build()
{
    gcc -std=gnu99 -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Wno-unknown-pragmas \
        -Wno-format -Wno-unused-variable -fsanitize=address,undefined -fno-sanitize-recover=all \
        -D__cdecl= -DPKG_HID -DWIN9X -DHID_LIVE -I"$out" -Isrc/include -Isrc/vxd -Isrc/dos/core \
        -Isrc/core/engine/dos9x -Isrc/core/status \
        -I"$platform/src/common/winusb9x" -I"$platform/include" -I"$platform/src/host/9x/vxd" \
        -I"$platform/src/host/9x/inc" -include src/vxd/test/tvxdstub.h \
        -o "$1" src/core/engine/dos9x/test/tptp9.c src/core/status/rdchlive.c
}

cp "$engine" "$out/ptp-under-test.inc"
build "$out/tptp9"
"$out/tptp9"

# Altered copies: each must build and fail.
n=0
alter()
{
    n=$((n + 1))
    sed "$1" "$engine" > "$out/ptp-under-test.inc"
    if cmp -s "$engine" "$out/ptp-under-test.inc"; then echo "FAIL alteration $n did not apply: $1"; exit 1; fi
    build "$out/tptp9_alt"
    if timeout 60 "$out/tptp9_alt" > "$out/alt$n.log" 2>&1; then echo "FAIL alteration $n passed: $1"; exit 1; fi
}
alter 's/    if (!active) return;/    ;/'
alter 's/if (row->c\[k\].x == c->x \&\& row->c\[k\].y == c->y) break;/;/'
alter 's/    if (RDCH_LIVE_ON(&rdch_live)) rdch_live_touch/    if (0) rdch_live_touch/'
alter 's/row->x_max = p->xmin + p->xrange;/row->x_max = p->xrange;/'
alter 's/    row->hw_buttons = p->curbtn;/    row->hw_buttons = p->btnheld;/'
alter 's/if (!p->nprev \&\& !p->btnheld \&\& !p->tapup \&\& !p->dragging) p->cfg/p->cfg/'
alter 's/if (!p->nprev \&\& !p->btnheld \&\& !p->tapup \&\& !p->dragging) p->cfg/if (!p->nprev) p->cfg/'
# drag lock, pinch, acceleration
alter 's/if (sum > PTP_PINCH_MM10 \* 100L/if (sum > 0/'
alter 's/ \&\& sum > p->scrollsum) {/) {/'
alter 's/p->zoomacc = p->pinchsum - dz;/p->zoomacc = 0;/'
alter 's/ else if (p->scrollsum > PTP_PAN_MM10 \* 100L) {/ else if (0) {/'
alter '/zoomacc %=/,/return 0/s/p->clicked = 1;/;/'
alter 's/    if (ptp_ctrl(PTP_CTRL_WAITS)) return;/    ;/'
alter 's/    int taken = ctrl_pads || ptp_ctrl(PTP_CTRL_DOWN);/    int taken = ptp_ctrl(PTP_CTRL_DOWN) || 1;/'
alter 's/    int taken = ctrl_pads || ptp_ctrl(PTP_CTRL_DOWN);/    int taken = ptp_ctrl(PTP_CTRL_DOWN);/'
alter 's/        if (p->ctrl != 2) ctrl_up(p);/        ctrl_up(p);/'
alter 's/        if (p->ctrl != 2) ctrl_up(p);/        ;/'
alter 's/    emit(p, 0, 0, zoom, 0);/    emit(p, 0, 0, -zoom, 0);/'
alter 's/    if (p->curbtn) ctrl_up(p);/    ;/'
alter 's/ >= PTP_CTRL_9X_MS) ctrl_up(p);/ >= PTP_CTRL_MS) ctrl_up(p);/'
alter 's/    if (plat_ms() - p->zoom_ms >= PTP_CTRL_MS) {/    if (0) {/'
alter 's/        if (!p->zoom) p->zoom_ms = plat_ms();/        if (!p->ctrl) p->zoom_ms = plat_ms();/'
alter 's/        if (!--ctrl_pads \&\& ptp_ctrl)/        --ctrl_pads; if (ptp_ctrl)/'
alter 's/ptps\[i\].tapup || ptps/ptps/'
alter 's/^        ctrl_up(p);/        ;/'
alter 's/    return p->pinchmode ? 2 : 1;/    return 2;/'
alter 's/if (!p->cfg.pinch || !ptp_ctrl) return/if (!p->cfg.pinch) return/'
alter 's/if (!p->cfg.pinch || !ptp_ctrl) return/if (!ptp_ctrl) return/'
alter 's/    if (!p->cfg.scroll) return 0;/    ;/'
alter 's/if (p->cfg.draglock \&\& /if (/'
alter 's/ \&\& p->maxn < 2 \&\& !still/ \&\& !still/'
alter 's/ \&\& !still \&\& (p->resumed/ \&\& (p->resumed/'
alter 's/(p->resumed || p->travel >= TAP_UM)/1/'
alter 's/ \&\& !(p->dragging \&\& p->resumed)) {/) {/'
alter 's/^        p->locked = 0;/        ;/'
alter 's/                u32 gain = finger_counts(bx, by, p->xrange, p->cfg.speed);/                u32 gain = finger_counts(bx, by, p->xrange, 100);/'
alter 's/if (p->cfg.accel) {/if (1) {/'
alter 's/ - was \* (s32)permille \/ range;/;/'
echo "PASS $n altered copies each failed"
