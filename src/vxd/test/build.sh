#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
ulimit -c 0
CDPATH= cd "$(dirname "$0")/../../.."
root=$(pwd -P)
out=${OUTDIR:-$root/out/host/coexist}
mode=${1:-}
platform=${PLATFORMDIR:-$root/../plat-dev}
case "$platform" in ?:[\\/]*) platform=$(wslpath -u "$platform");; esac
mkdir -p "$out"
# The controller paths src/core/store/test/tbind.c takes, as the pinned
# platform's own tests give them.
grep -qF '"_SB_.PCI0.I2C1"' "$platform/src/i2c/i2chid/test/i2cif_test.c"
grep -qF '"_SB_.PCI0.I2C1"' "$platform/src/host/nt/test/tlogical.inc"
grep -qF '"\\_SB_.PCI0.I2C1"' "$platform/src/i2c/i2chidnt/test/ti2cown.c"
export TMPDIR="${TMPDIR:-$out}"
build_vxd_host()
{
    gcc -std=c99 -Wall -Wextra -Werror -D__cdecl= -DPKG_HID \
        -Isrc/include -Isrc/vxd -Isrc/dos/core \
        -I"$platform/src/common/winusb9x" -I"$platform/include" -I"$platform/src/host/9x/vxd" \
        -I"$platform/src/host/9x/inc" -I"$platform/src/i2c/i2chid" -I"$platform/src/input/ps2tp" \
        -include src/vxd/test/tvxdstub.h "$@"
}

build_input_poll()
{
    # Only the event and poll paths have VMM stubs in this fixture.
    # The host stubs and platform headers use different integer types on LP64.
    build_vxd_host -DWIN9X -DPLAT_I2C_SUFFIX_PUBLISHED=0 -Isrc/core/touch/host \
        -Isrc/core/hid -I"$platform/src/common/i2c" -Wno-unknown-pragmas -Wno-incompatible-pointer-types \
        -ffunction-sections -fdata-sections -Wl,--gc-sections "$@" \
        -o "$out/tinputpoll" src/vxd/test/tinputpoll.c src/core/hid/kbdmerge.c
    "$out/tinputpoll"
}

if [ "${1:-}" = --input-poll ]; then
    shift
    build_input_poll "$@"
    exit
fi

build_input_poll
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 \
    -Isrc/include -Isrc/vxd -isystem "$platform/src/common/winusb9x" -I"$platform/include" \
    -isystem "$platform/src/i2c/i2chid" \
    -o "$out/tcoexist" src/vxd/test/tcoexist.c src/vxd/coexist.c
"$out/tcoexist"
python3 -B src/vxd/test/status-mutants.py "$out/status"

touch=src/core/touch
serial_out=$out/serial
mkdir -p "$serial_out"
build_serial() {
    gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -DPKG_HID \
        -Isrc/vxd/test/serial-stubs -I"$serial_out" -Isrc/vxd -Isrc/include \
        -Isrc/core/calib -Isrc/core/store -Isrc/core/status -Isrc/core/diag -o "$serial_out/$1" src/vxd/test/tsertouch.c "$touch/host/touchhost.c" \
        "$touch/core/twhid.c" "$touch/core/twgest.c" "$touch/core/twcfg.c" \
        "$touch/core/twser.c" src/core/diag/rdchdiag.c \
        src/core/calib/calib.c src/core/store/inifmt.c src/core/store/rdchcrc.c \
        src/core/store/rdchbind.c
}
build_serial tsertouch
"$serial_out/tsertouch"
PLATFORMDIR="$platform" sh src/vxd/test/calib.sh "$out/vxdcal"
for fixture in retry lost-port core-start serving remove-failure close-failure stalled-retry short-command legacy-refusal alloc-refusal wait-refusal line-empty line-false line-persistent-empty line-persistent-false line-clear-fails reload-port reload-stopped reload-blocked disable-pen disable-pen-deferred disable-pinch disable-pinch-deferred calibrate-drag silent-contact noisy-contact late-event reload-calibration reload-calibration-deferred calibrate-required calibrate-auto contact-gap expired-options deferred-refusal suspended-tap suspended-partial suspended-full reload-no-port suspended-setup auto-taps auto-broken auto-remembered expired-vcomm expired-memory suspend-in-ack suspend-in-read suspend-in-empty suspend-in-clear suspend-in-close delayed-open delayed-read delayed-loss-close frame-log-interrupts delayed-options suspend-failed-ack suspend-lost-ack suspend-lost-read status-after-suspend suspend-in-packet-log loss-remove-fails loss-both-fail deferred-loss-delay port-wait port-loss-wait port-setup-wait port-busy port-unprotected; do
    "$serial_out/tsertouch" "$fixture"
done

for fixture in line-typo reload-typo typo-refusal unknown; do
    status=0
    "$serial_out/tsertouch" "$fixture" || status=$?
    test "$status" -eq 2
done

# Use a distinct include directory for the altered source selected by the test.
mkdir -p "$serial_out/mutant"
for mutant in notification debug-port pointer-sink key-sink tick setup-any-time late-batch late-tick late-queue late-half late-tail late-drop late-read fence late-look; do
    fixture=
    case "$mutant" in
        notification)
            sed '/(void)port; (void)ref; (void)event; (void)subevent;/a\    sertouch_event();' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            expected='reads == old_reads'
            ;;
        debug-port)
            sed 's/serial.number == 1 \&\& ((own_opts | platform_opts)/serial.number == 0 \&\& ((own_opts | platform_opts)/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            expected='reason == 56'
            ;;
        pointer-sink)
            sed 's/plat_serial_mouse_abs(event->data.pointer.x,/plat_serial_mouse_abs(0,/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            expected='x > 16000'
            ;;
        key-sink)
            sed 's/if (event->data.key.scan \& TOUCHHOST_SCAN_E0)/if (0)/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            expected='scan_count == 4'
            ;;
        tick)
            sed 's/TouchHostTick(serial.host, now);/(void)now;/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            expected='released & TW_BTN_'
            ;;
        setup-any-time)
            sed '/^static void setup_port/,/^}/s/ \&\& vxd_serial_port_time(0)//' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=port-setup-wait
            expected='port_time'
            ;;
        late-batch)
            sed 's/if (!tw_ser_quiet_lift(serial.decoder.proto) \&\& contact_idle(at)) end_idle/end_idle/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=late-event
            expected='status_touching && !status_lifts'
            ;;
        late-tick)
            sed '/^void sertouch_tick/,/^}/s/vxd_queue_serial();/{ struct tw_frame frame; if (tw_ser_idle(\&serial.decoder, \&frame)) serve_frame(\&frame, now); }/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=late-event
            expected='status_touching && events == queued + 1'
            ;;
        late-queue)
            sed 's/ \&\& !stat.in_queue//' src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=late-event
            expected='status_touching && !status_lifts'
            ;;
        late-half)
            sed '/^    if (serial.decoder.n) return /d' src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=late-event
            expected='status_touching && !status_lifts'
            ;;
        late-tail)
            sed 's/^        serial.last_byte = now;/        if (contact_idle(now)) serial.decoder.n = 0;\n&/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=late-event
            expected='serial.last_contact == now'
            ;;
        late-drop)
            sed '/^void sertouch_tick/,/^}/s/vxd_queue_serial();/serial.decoder.n = 0; &/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=late-event
            expected='serial.decoder.n == 2'
            ;;
        late-read)
            sed 's/^            at = arrived;/            at = now, (void)arrived;/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=contact-gap
            expected='serial.decoder.good == good + 1'
            ;;
        fence)
            sed 's/if (queued > serial.stale_bytes) serial.stale_bytes = queued;/(void)queued;/' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=contact-gap
            expected='serial.decoder.good == good'
            ;;
        late-look)
            sed '/^            cleared_at = plat_ms();/{s/.*/            ;/;n;s/.*/&\n            cleared_at = plat_ms();/}' \
                src/vxd/sertouch.c > "$serial_out/mutant/sertouch.c"
            fixture=late-event
            expected='status_touching && !status_lifts'
            ;;
    esac
    cmp -s src/vxd/sertouch.c "$serial_out/mutant/sertouch.c" && exit 1
    (
        serial_out=$serial_out/mutant
        build_serial tsertouch
        if "$serial_out/tsertouch" $fixture > "$serial_out/$mutant.log" 2>&1; then
            echo "FAIL altered serial touch ($mutant)"
            exit 1
        fi
        cat "$serial_out/$mutant.log"
        grep -q "$expected" "$serial_out/$mutant.log"
    )
    echo "PASS altered serial touch ($mutant)"
done

if [ "$mode" = --gcc-only ]; then exit 0; fi

sh src/vxd/test/vmfix.sh

# These copies exercise the VMM lifecycle fixture, which links assembled VxD
# entry thunks and runs with the same host toolchain as test.cmd.
life_out=$root/out/host/serial/life
for mutant in split-unload no-exit-stop no-unload-stop no-core-tick serial-no-wait cancel-poll-for-key \
    skip-continuation close-replay frame-replay keep-ps2 no-absent-options cancel-exit-poll exit-motion \
    open-any-time close-any-time ignore-other-open no-open-wake no-open-retry unload-inside open-unhooked no-hook-header \
    ps2-id-star ps2-id-keyboard ps2-id-owner ps2-abs-buttons \
    appy-each-tick appy-no-hold appy-hold-for-good appy-no-limit appy-i2c-deaf appy-serial-deaf \
    appy-restart-deaf appy-lost-timer appy-late-look appy-after-kernel appy-stale-poll \
    appy-no-timer-tick appy-no-timer-held appy-serial-partial \
    appy-ctrl-owed appy-limit-reset \
    appy-smbus-held appy-asked-held appy-late-load \
    screen-no-mark screen-no-busy screen-any-open screen-older-takes; do
    mkdir -p "$life_out/$mutant"
    source=src/vxd/platvxd.c
    case "$mutant" in
        split-unload)
            sed '/serial_shutdown_pending = hid_unloading = 1;/{i\
        irq_restore(f);
n;n;n;n;/irq_restore(f);/d;
}' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        no-exit-stop)
            sed '/^static void hid_shutdown_serial/,/^}/s/stopped = stop .*sertouch_stop();/stopped = stop;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        no-unload-stop)
            sed 's/busy = !sertouch_stop();/busy = 0;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        serial-no-wait)
            sed '/^static int hid_queue_serial/,/^}/s/PEF_SYSTEM_WORK/(PEF_SYSTEM_WORK \& ~PEF_WAIT_NOT_CRIT)/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        cancel-poll-for-key)
            sed '/^static void run_serial_work/, /^}/s/vmm_cancel_timeout(key_timer)/vmm_cancel_timeout(poll_timer)/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        skip-continuation)
            sed '/^static void enqueue_keys/,/^}/s/        make = 0;/        if (make) make = 1;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        close-replay)
            sed '/^static void replay_keys/,/^}/s/(!hid_exit_closed || hid_release_only())/!hid_exit_closed/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        frame-replay)
            sed '/^static void replay_keys/,/^}/s/enqueue_keys(sc++, 1, 0);/enqueue_keys(sc++, 1, 1);/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        keep-ps2)
            sed '/^u32 __cdecl vxd_control/,/^}/{ /        vxd_release_aux_buttons();/d; }' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        no-absent-options)
            sed 's/(plat_checked \&\& !facts.plat_present/(!options_only \&\& plat_checked \&\& !facts.plat_present/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        cancel-exit-poll)
            sed 's/if (msg != 0x04 || !hid_release_only()) cancel_poll_timer();/cancel_poll_timer();/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        exit-motion)
            sed '/^static void deliver_batch/,/^}/{ /            dx = dy = dz = dw = abs = 0;/d; }' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        open-any-time)
            sed '/^int vxd_serial_port_time/,/^}/s/(closing \&\& !available)/!closing || !available/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        close-any-time)
            sed '/^int vxd_serial_port_time/,/^}/s/(closing \&\& !available)/closing/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        ignore-other-open)
            sed '/^int vxd_serial_open_begin/,/^}/s/if (open_count) open_retry = 1;/if (0) open_retry = 1;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        no-open-wake)
            sed '/^void vxd_serial_open_end/,/^}/s/unsigned waiters = open_waiters;/unsigned waiters = 0;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        no-open-retry)
            sed '/^void __cdecl vxd_open_leave/,/^}/{ /serial_deferred = /d; }' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        unload-inside)
            sed '/^static int unhook_port_open/,/^}/s/!open_inside \&\& //' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        open-unhooked)
            sed '/^int vxd_serial_open_begin/,/^}/{ /    if (!open_hooked) return -1;/d; }' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        no-hook-header)
            source=src/vxd/vxdent.asm
            sed '/^        jmp short _open_hook/,/^        jmp dword/d' "$source" > "$life_out/$mutant/vxdent.asm"
            ;;
        ps2-id-star)
            source=src/vxd/pnpin.c
            sed "/^wh_s32 wh_ps2_identity/,/^}/{ /if (\*s == '\*') s++;/d; }" "$source" > "$life_out/$mutant/pnpin.c"
            ;;
        ps2-id-keyboard)
            source=src/vxd/pnpin.c
            sed "/^wh_s32 wh_ps2_identity/,/^}/s/input_kind(s) != 'M'/!input_kind(s)/" "$source" > "$life_out/$mutant/pnpin.c"
            ;;
        ps2-id-owner)
            source=src/vxd/pnpin.c
            sed "/^wh_s32 wh_ps2_identity/,/^}/{ /if (gate_owner \&\&/d; }" "$source" > "$life_out/$mutant/pnpin.c"
            ;;
        ps2-abs-buttons)
            sed '/^void vxd_ps2_mouse_abs/,/^}/s/m_ps2_buttons =/m_usb_buttons =/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        screen-no-mark)
            sed 's/m_bqabs\[head\] = MBQ_SCREEN;/;/' "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        screen-no-busy)
            sed 's/result = HID_SCREEN_BUSY;/result = HID_SCREEN_OK;/' "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        screen-any-open)
            sed 's/if (!mcb_sel \&\& hid_mouse_selection != HID_MOUSE_RDC) {/if (0) {/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        screen-older-takes)
            sed 's/if (edge_abs != MBQ_SCREEN \&\& abs/if (0 \&\& abs/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-each-tick)
            sed '/^void __cdecl vxd_timer/,/^}/s/if (!appy_poll_due(plat_ms()))/if (0)/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-no-hold)
            sed '/^static int appy_poll_held/,/^}/s/return programs_ending(now) .*/return 0;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-hold-for-good)
            sed '/^static int programs_ending/,/^}/{ /programs_last_ms >= PROGRAMS_END_MS/d; s/return programs_end \&\& now.*/return programs_end;/; }' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-no-limit)
            sed '/^static int programs_ending/,/^}/s/now - programs_since_ms < PROGRAMS_LIMIT_MS;/1;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-restart-deaf)
            sed '/^static int appy_work_due/,/^}/s/pnp_poll_due(now)/0/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-lost-timer)
            sed '/^void __cdecl vxd_timer/,/^}/{ /RECOVER_POLL(0, "timer-paced")/d; }' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-late-look)
            sed '/^void __cdecl vxd_dispatch_poll/,/^}/s/hid_exit_closed || appy_poll_held(plat_ms())/hid_exit_closed/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-after-kernel)
            sed '/^static int appy_poll_held/,/^}/s/kernel_gone || //' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-stale-poll)
            sed '/^void __cdecl vxd_poll_appy/,/^}/s/!kernel_gone \&\& //' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-no-timer-tick)
            sed '/^void __cdecl vxd_timer/,/^}/s/!poll_timer \&\& !key_timer \&\& !queue_event/0 \&\& !queue_event/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-no-timer-held)
            sed '/^void __cdecl vxd_dispatch_poll/,/^}/s/ || poll_timer || key_timer/ || 1/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-serial-partial)
            source=src/vxd/sertouch.c
            sed '/^int sertouch_tick_wanted/,/^}/s/(serial.decoder.n \&\& serial.decoder.proto != TW_SER_AUTO)/0/' \
                "$source" > "$life_out/$mutant/sertouch.c"
            ;;
        appy-ctrl-owed)
            source=src/vxd/sertouch.c
            sed '/^int sertouch_tick_wanted/,/^}/s/TouchHostBusy(serial.host) ||/0 ||/' \
                "$source" > "$life_out/$mutant/sertouch.c"
            ;;
        appy-limit-reset)
            sed '/^static int programs_ending/,/^}/s/return programs_end \&\& now - programs_since_ms < PROGRAMS_LIMIT_MS;/if (programs_end \&\& now - programs_since_ms >= PROGRAMS_LIMIT_MS) { programs_end = 0; return 0; } return programs_end;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-smbus-held)
            sed '/^static int appy_poll_held/,/^}/s/ \&\& !smbtp_active();/;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-asked-held)
            sed '/^static int appy_work_due/,/^}/s/poll_asked ||/0 ||/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-late-load)
            sed 's/kernel_gone = state != SYSSTATE_IF_CLEAR \&\& state >= SYSSTATE_KERNEL32TERMINATED;/kernel_gone = 0;/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-i2c-deaf)
            sed '/^static int appy_work_due/,/^}/s/hid_i2c_appy_wanted() || //' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        appy-serial-deaf)
            sed '/^static int appy_work_due/,/^}/s/sertouch_tick_wanted(now)/0/' \
                "$source" > "$life_out/$mutant/platvxd.c"
            ;;
        no-core-tick)
            source=src/dos/core/corent.c
            sed '/^void core_poll(void)/,/^}/{ /        sertouch_tick();/d; }' "$source" > "$life_out/$mutant/corent.c"
            ;;
    esac
    if cmp -s "$source" "$life_out/$mutant/${source##*/}"; then
        echo "FAIL serial touch alteration did not apply ($mutant)"
        exit 1
    fi
done
PLATFORMDIR=$platform
export PLATFORMDIR
for name in PLATFORMDIR/p WATCOM NASM RDCH_BUILD_ID_APART; do
    case ":${WSLENV:-}:" in
        *:"$name":*) ;;
        *) WSLENV="${WSLENV:+$WSLENV:}$name" ;;
    esac
done
export WSLENV
cmd.exe /d /c 'src\vxd\test\test.cmd serial-mutants'
exit 0
