# SPDX-License-Identifier: GPL-2.0-or-later
set -eu

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
src=$(CDPATH= cd -- "$here/../../../.." && pwd)
out=$(CDPATH= cd -- "$src/../out/host/9x/test" && pwd)
work=$(mktemp -d "$out/i2c-mutants.XXXXXX")
trap 'rm -f -- "$work/original.c" "$work/mutant.c" "$work/i2ctest" "$work/result"; rmdir -- "$work"' EXIT
trap 'exit 1' HUP INT TERM

# modtest.py --i2c prepares the PTP fixtures and stages the platform's i2cif.h and i2cif_stub.h.
cd "$out"
tr -d '\r' < "$here/../i2c.c" > "$work/original.c"
touch="$src/core/touch"

build()
{
    # The shared PTP fixture's log formats assume a 32-bit long on Watcom.
    TMPDIR="$work" gcc -std=gnu99 -Wno-format -O2 -DWIN9X -DI2C_TEST_SOURCE='"mutant.c"' \
        -I"$work" -I"$here/.." -I"$out" -I"$src/core/hid" -I"$src/include" -I"$src/core/engine/dos9x" -I"$src/dos/core" -I"$touch/host" \
        -I"$out/../stage/src/tests/host/tp" -I"$out/../stage/src/core" \
        -o "$work/i2ctest" "$here/i2ctest.c" "$src/core/hid/hidwalk.c" "$src/core/hid/hidkeyboard.c" "$touch/host/touchhost.c" \
        "$touch/core/twhid.c" "$touch/core/twgest.c" "$touch/core/twcfg.c" \
        -I"$src/core/calib" -I"$src/core/store" "$src/core/calib/calib.c" \
        "$src/core/store/inifmt.c" "$src/core/store/rdchcrc.c"
}

cp "$work/original.c" "$work/mutant.c"
build
"$work/i2ctest"

total=0
caught=0
mutant()
{
    name=$1
    shift
    total=$((total + 1))
    sed "$@" "$work/original.c" > "$work/mutant.c"
    if cmp -s "$work/original.c" "$work/mutant.c"; then
        printf 'mutation did not apply: %s\n' "$name" >&2
        exit 1
    fi
    build
    status=0
    "$work/i2ctest" > "$work/result" 2>&1 || status=$?
    if [ "$status" -eq 1 ] && grep -q '^FAIL ' "$work/result"; then
        caught=$((caught + 1))
        printf 'caught %s\n' "$name"
    else
        printf 'mutation did not fail a check: %s (exit %s)\n' "$name" "$status" >&2
        cat "$work/result" >&2
    fi
}

mutant 'TouchEnable ignored' -e '/if (!TouchHostEnabled/d'
mutant 'registry settings ignored' -e 's/TouchHostLoadConfig(\&cfg, touch_config/TouchHostLoadConfig(\&cfg, NULL/'
mutant 'SET_REPORT uses output report type' -e 's/hid_cmd(d, 3, 3, d->touch_mode_id/hid_cmd(d, 3, 2, d->touch_mode_id/'
mutant 'mode switch error ignored' -e 's/if (!r) return state;/return state;/'
mutant 'busy mode write falls back to the mouse' -e 's/if (r == I2C_XFER_BUSY \&\& owner_mode) \*nomem = 1;//'
mutant 'busy mode write after reset dropped' -e 's/if (mode == I2C_XFER_BUSY) d->touch_mode_due = 1;/if (mode == I2C_XFER_BUSY) mode = 0;/'
mutant 'busy resend falls back to the mouse' -e 's/if (mode == I2C_XFER_BUSY) return 1;//'
mutant 'pending mode write never sent' -e 's/if (d->touch_mode_due \&\& d->touch) {/if (0) {/'
mutant 'unnumbered mode payload treated as report ID' -e 's/numbered = d->touch_mode_id != 0;/numbered = 1;/'
mutant 'input report includes I2C length' -e 's/TouchHostReport(d->touch, d->buf + 2, len - 2U/TouchHostReport(d->touch, d->buf, len/'
mutant 'host tick omitted' -e '/if (d->touch) TouchHostTick/d'
mutant 'pointer delivered as relative' -e 's/owner_report(ctx, 1, event/owner_report(ctx, 0, event/'
mutant 'vertical wheel dropped' -e 's/event->data.pointer.wheel, event/0, event/'
mutant 'horizontal pan dropped' -e 's/event->data.pointer.hwheel,/0,/'
mutant 'E0 prefix dropped' -e '/if (event->data.key.scan \& TOUCHHOST_SCAN_E0)/d'
mutant 'key break sent as make' -e 's/(event->data.key.make ? 0 : 0x80)/0/'
mutant 'host reset omitted on removal' -e '/^static void drop_device/,/^}/ { s/if (d->touch) touch_drop(d);//; }'
mutant 'keyboard repeat ticks before the waiting reports are read' -e 's/expire_reset(d, now);$/&\n        KBD_TICK(d, now, 1);/'

mutant 'reset sentinel ignored' -e 's/if (reset_complete(d, len))/if (0)/'
mutant 'unsolicited zero completes reset' -e 's/if (len || !d->reset_pending)/if (len)/'
mutant 'reset never expires' -e 's/now - d->reset_started >= RESET_TIMEOUT_MS/0/'
mutant 'reset mode failure ignored' -e 's/else if (mode) touch_fallback(d);/else if (!mode) touch_fallback(d);/'
mutant 'mode-less touch attempts feature write' -e 's/if (len == TOUCHHOST_NOMODE) return state;/if (len == TOUCHHOST_NOMODE) len = 1;/'

printf 'caught %s of %s\n' "$caught" "$total"
[ "$caught" -eq "$total" ]
