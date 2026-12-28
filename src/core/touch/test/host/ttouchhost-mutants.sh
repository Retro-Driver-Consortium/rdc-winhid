# SPDX-License-Identifier: GPL-2.0-or-later
set -e

out=$1
work=$(mktemp -d "$out/touchhost-mutants.XXXXXX")
trap 'rm -f -- "$work/original.c" "$work/mutant.c" "$work/ttouchhost" "$work/result"; rmdir -- "$work"' EXIT
trap 'exit 1' HUP INT TERM
tr -d '\r' < ../../host/touchhost.c > "$work/original.c"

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
    gcc -std=c89 -pedantic -Wall -Wextra -O2 -I"$out" -I../../host \
        -o "$work/ttouchhost" ttouchhost.c "$work/mutant.c" \
        ../../core/twhid.c ../../core/twgest.c ../../core/twcfg.c \
        -I../../../calib -I../../../store \
        ../../../calib/calib.c ../../../store/inifmt.c ../../../store/rdchcrc.c
    status=0
    "$work/ttouchhost" > "$work/result" 2>&1 || status=$?
    if [ "$status" -eq 1 ] && grep -q '^check failed at line ' "$work/result"; then
        caught=$((caught + 1))
        printf 'caught %s: ' "$name"
        cat "$work/result"
    else
        printf 'mutation did not fail a check: %s (exit %s)\n' "$name" "$status" >&2
        cat "$work/result" >&2
    fi
}

mutant 'swapped X/Y' \
    -e 's/pointer.x = out->x/pointer.x = out->y/' \
    -e 's/pointer.y = out->y/pointer.y = out->x/'
mutant 'modifier released before key' \
    -e '/if (key_changed .*tw_key_scan(host->key), 0);/d' \
    -e '/emit_modifiers(host, .*~out->keys), 0);/a\
    if (key_changed && host->key) emit_key(host, tw_key_scan(host->key), 0);'
mutant 'missing reset releases' -e '/^    tw_engine_reset(&host->engine);/d'
mutant 'collection switch leaves prior input held' -e '/if (TouchHostBusy(host)) tw_engine_reset/d'
mutant 'empty frame takes over' -e '/if (!frame->n) return 0;/d'
mutant 'report count allows a palm-only frame to take over' \
    -e '/return accept_frame(host, \&frame, now_ms);/c\
                if (!frame.n \&\& rep[len - 1] \&\& host->app != frame.app) {\
                    if (TouchHostBusy(host)) tw_engine_reset(\&host->engine);\
                    host->app = frame.app;\
                } else return accept_frame(host, \&frame, now_ms);'
mutant 'empty frame from current collection ignored' \
    -e '/if (!frame->n) return 0;/d' \
    -e '/if (host->app != frame->app)/i\    if (!frame->n) return 0;'
mutant 'pen hover cannot take over' \
    -e 's/if (!frame->n) return 0;/if (!frame->n || !(frame->c[0].flags \& TW_CF_TIP)) return 0;/'
mutant 'mode-less digitizers rejected' -e 's/n = TOUCHHOST_NOMODE;/return -1;/'
mutant 'mode-less composite claims the mouse' -e '/if (tw_hid_find(\&host->hid, TW_APP_MOUSE)/d'
mutant 'input report ID off by one' -e 's/rep\[0\] == digi->repid/rep[0] == digi->repid + 1/'
mutant 'tick skipped while busy' -e 's/if (TouchHostBusy(host))/if (!TouchHostBusy(host))/'
mutant 'E0 flag dropped' -e 's/event.data.key.scan = scan;/event.data.key.scan = scan \& 0xff;/'
mutant 'feature report sets mouse mode' -e 's/tw_hid_mode_report(\&host->hid, 2,/tw_hid_mode_report(\&host->hid, 0,/'
mutant 'touch pad claimed' -e 's/return app == TW_APP_TOUCHSCREEN/return app == TW_APP_TOUCHPAD || app == TW_APP_TOUCHSCREEN/'
mutant 'parallel scroll sign flipped' -e 's/pointer.wheel = out->wheel/pointer.wheel = -out->wheel/'
mutant 'horizontal scroll dropped' -e 's/pointer.hwheel = out->hwheel/pointer.hwheel = 0/'
mutant 'no hybrid continuation' -e 's/if (tw_hid_input/if ((rep[len - 1] != 0 || !host->hid.partial[i].expect) \&\& tw_hid_input/'
mutant 'pending hybrid frame survives reset' \
    -e '/tw_hid_restart(&host->hid);/d'
mutant 'short report passes input length check' \
    -e 's@(digi->inbits + 7L) / 8@(digi->inbits + 7L) / 64@'
mutant 'invalid setting clamped instead of ignored' \
    -e '/if (value < settings\[i\].min .*settings\[i\].max) continue;/d'
mutant 'zero HoldTime ignored' -e 's/if (disable_hold) /if (!disable_hold) /'
mutant 'live config update discarded' \
    -e 's/return tw_config_set(\&host->engine.cfg, name, value);/return 0;/'

mutant 'contact count byte omitted' \
    -e 's/(tw_u32)len, \&frame, epoch/(tw_u32)(len - 1), \&frame, epoch/'
mutant 'partial hybrid frame forwarded' \
    -e 's/if (tw_hid_input_epoch(\(.*\), \&frame, epoch, frame_epoch))/if (tw_hid_input_epoch(\1, \&frame, epoch, frame_epoch) || (frame = host->hid.partial[i].frame, 1))/'
mutant 'duplicate key make' \
    -e '/if (key_changed .*tw_key_scan(host->key), 1);/p'
mutant 'TouchEnable ignored' -e 's/return !found || value != 0;/return !found || value >= 0;/'

printf 'caught %s of %s\n' "$caught" "$total"
[ "$caught" -eq "$total" ]
