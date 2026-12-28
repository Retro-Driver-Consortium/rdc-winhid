#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host fixtures of the 9x calibration producer, and altered copies that each
# check must catch.
set -eu
ulimit -c 0
CDPATH= cd "$(dirname "$0")/../../.."
out=${1:-out/host/vxdcal}
mkdir -p "$out/mutant"

build() {
    gcc -std=c89 -pedantic -Wall -Wextra -Werror -O1 -DPKG_HID -DWIN9X \
        -Isrc/vxd/test/serial-stubs -Isrc/vxd -Isrc/include -Isrc/core/calib \
        -Isrc/core/store -Isrc/core/status -Isrc/core/diag -Isrc/core/touch/core \
        -Isrc/win32/rdchmon -o "$2" src/vxd/test/tvxdcal.c "$1" \
        src/core/calib/calibcap.c src/core/calib/calibload.c \
        src/core/calib/calibfeed.c src/core/calib/calib.c \
        src/core/store/rdchbind.c src/core/store/inifmt.c src/core/store/rdchcrc.c \
        src/win32/rdchmon/monstream.c src/core/touch/core/twser.c \
        src/core/diag/rdchdiag.c
}

build src/vxd/vxdcal.c "$out/tvxdcal"
"$out/tvxdcal"

mutant() {
    name=$1
    sed "$2" src/vxd/vxdcal.c > "$out/mutant/vxdcal.c"
    if cmp -s src/vxd/vxdcal.c "$out/mutant/vxdcal.c"; then
        echo "FAIL altered copy $name is unchanged"
        exit 1
    fi
    build "$out/mutant/vxdcal.c" "$out/mutant/$name"
    if "$out/mutant/$name" > "$out/mutant/$name.log" 2>&1; then
        echo "FAIL altered calibration ($name)"
        exit 1
    fi
    echo "PASS altered calibration ($name)"
}

mutant no-required-gate 's/!units\[index\].required || usable/1 || usable/'
mutant no-readback 's/if (!u->readback_valid || memcmp(expected, u->readback, RDCH_CAL_BYTES))/if (0 \&\& memcmp(expected, u->readback, RDCH_CAL_BYTES))/'
mutant no-exact-spelling 's/if (same_name(name, id)) found = 1;/found |= same_name(name, id) + 1;/'
mutant no-generation 's/if (generation != u->cap.route.generation) {/if (0) {/'
mutant no-fit-check 's/!u->ops->fit(u->ctx, \&cap->installed)) {/!u->ops->fit(u->ctx, \&cap->installed) \&\& 0) {/'
mutant no-rebind-hold 's/feed.down = feed.hold = u->feed.down;/feed.down = u->feed.down;/'
mutant no-verify-state 's/(u->check.state == RDCH_STREAM_VERIFIED ? u->baud : 0))/u->baud)/'
mutant no-leave-hold 's/    rdch_cap_feed_leave(&u->feed, kind);/    (void)kind;/'
mutant no-fit-rate 's/(!verified(u) || record->verified != u->baud))/!verified(u))/'
mutant no-verified-capture 's/return !u->serial || verified(u);/return 1;/'
mutant no-spent-check 's/            mon_stream_forget(&u->check);\r\{0,1\}$/            (void)0;/'
mutant no-cancel-refusal 's/u->check.state != RDCH_STREAM_VERIFIED \&\& u->check.state != RDCH_STREAM_NO_FRAMES/0/'
mutant no-passive-status 's/        int captured = u->cap.lease.value \&\& plat_ms() - u->cap.renewed < 5000UL \&\&/        int captured = (rdch_cap_tick(\&u->cap), u->cap.lease.value) \&\&/'
mutant no-reset-credential 's/(record->verified != u->baud || (!verified(u) && !stored_verified(u)))))/record->verified != u->baud))/; /^static int stored_verified/i __attribute__((unused))'
mutant no-check-binding 's/if (!u->protocol || u->protocol == start->protocol) check = u->check;/check = u->check;/'
mutant no-collection 's/if (captured \&\& u->cap.lease.kind == row->kind) {/if (captured) {/'
mutant no-unverified-load 's/context.verified_baud = 0;/(void)0;/'
mutant no-stored-credential 's/(!verified(u) \&\& !stored_verified(u))/!verified(u)/; /^static int stored_verified/i __attribute__((unused))'
mutant no-other-rate 's/return r->verified \&\& r->verified != u->baud;/return 0;/'
mutant check-kept-when-lost 's/check->state = RDCH_STREAM_CANCELLED;/(void)0;/'
mutant saved-superseded-check 's/u->check_superseded = verified(u);/u->check_superseded = 0;/'
mutant superseded-stays 's/u->check_superseded = 0;/(void)0;/'
mutant no-fence 's/u->fencing = u->ops->fence \&\& u->ops->fence(u->ctx);/(void)0;/'
mutant lost-takes-check 's/^            u->lost)/            0)/'
mutant lost-captures 's/if (u->lost) return 0;/(void)0;/'
mutant fence-runs-out 's/if (u->fencing) u->check.started = now;/(void)0;/'
