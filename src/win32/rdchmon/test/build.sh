#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
ulimit -c 0
cd "$(dirname "$0")/../../../.."
: "${TMPDIR:?Set TMPDIR to a scratch build directory}"
out=$(cd "$TMPDIR" && pwd -P)
export TMPDIR="$out" TMP="$out" TEMP="$out"
mon=src/win32/rdchmon
touch=src/core/touch/core
calib=src/core/calib
store=src/core/store
cc=${CC:-gcc}
flags="-std=c89 -pedantic -Wall -Wextra -Werror -O2"
"$cc" $flags -I"$mon" "$mon/test/tmonlogic.c" "$mon/monlogic.c" -o "$out/tmonlogic"
"$out/tmonlogic"
"$cc" $flags -I"$mon" -I"$touch" -I"$calib" -I"$store" -Isrc/include \
    "$mon/test/tmonstream.c" "$mon/monstream.c" "$mon/serialwire.c" \
    "$touch/twser.c" "$touch/twcfg.c" "$calib/calib.c" "$store/inifmt.c" \
    "$store/rdchcrc.c" src/core/diag/rdchdiag.c -o "$out/tmonstream"
"$out/tmonstream"
# Every altered copy runs; any that is not rejected fails the run at its end.
uncaught=0
compile_quick() {
    "$cc" $flags -I"$mon" "$mon/test/tmonquick.c" "$1" -o "$2"
}
compile_quick "$mon/monquick.c" "$out/tmonquick"
"$out/tmonquick"

reject_quick() {
    name=$1
    awk -v target="$2" -v replacement="$3" -v before="${5-}" '
        index($0, target) && (!length(before) || index(previous, before)) {
            ++sites
            offset = index($0, target)
            $0 = substr($0, 1, offset - 1) replacement substr($0, offset + length(target))
        }
        { previous = $0; print }
        END { if (sites != 1) exit 1 }
    ' "$mon/monquick.c" > "$out/quick-$name.c"
    compile_quick "$out/quick-$name.c" "$out/quick-$name"
    if ("$out/quick-$name") > "$out/quick-$name.log" 2>&1 ||
       ! grep -Fq "$4" "$out/quick-$name.log"; then
        cat "$out/quick-$name.log"
        echo "Quick-save fixture did not reject $name"
        uncaught=1
        return 0
    fi
    echo "Rejected quick-save alteration: $name"
}

reject_quick skip-terminate '            ops->terminate(ctx);' '            (void)ctx;' 'f->terms ==' 'elapsed >= MON_QUICK_LIMIT) {'
reject_quick wait-after-terminate '            ops->terminate(ctx);' \
    '            ops->terminate(ctx); ops->wait(ctx, delay = 1, &code);' '!f->terms && !f->closed' 'elapsed >= MON_QUICK_LIMIT) {'
reject_quick key-off-by-one 'keys[setting][1]' 'keys[setting - 1][1]' 'k.vk == vk[i]'
reject_quick trim-wrong 'quick->path[used] = 0;' 'quick->path[used ? used - 1 : 0] = 0;' 'strcmp(quick.path, path)'
reject_quick allow-second 'if (quick->state != QUICK_IDLE) return 0;' \
    'if (quick->state == QUICK_DONE) return 0;' '!mon_quick_begin(&quick)'
reject_quick free-at-terminate 'if (!child_pending) quick->state = QUICK_IDLE;' \
    '(void)child_pending; quick->state = QUICK_IDLE;' '!mon_quick_begin(&quick)'
reject_quick stale-hot-key-vk '((lparam >> 16) & 0xffffUL) == current[1]' '1' \
    '!mon_quick_key_match(&key, ctrl_alt_f12)'
reject_quick stale-hot-key-modifiers '(lparam & 0xffffUL) == current[0]' '1' \
    '!mon_quick_key_match(&key, shift_alt_f9)'
reject_quick exit-post-once 'while (!post(ctx)) {' 'if (!post(ctx)) {' 'later.posts == 4'
reject_quick exit-full-queue-succeeds 'if (now(ctx) - start >= MON_QUICK_POST_LIMIT) return 0;' \
    'if (now(ctx) - start >= MON_QUICK_POST_LIMIT) return 1;' '!mon_quick_post(&full'

"$cc" $flags -I"$mon" -Isrc/include -Isrc/core/status -Isrc/core/diag \
    "$mon/test/tmonstatus.c" "$mon/monstatus.c" src/core/status/rdchstat.c src/core/diag/rdchdiag.c \
    -o "$out/tmonstatus"
"$out/tmonstatus"

# Record 0013, section 14: each altered copy must fail the Status fixture.
reject_status() {
    name=$1
    awk -v target="$2" -v replacement="$3" '
        index($0, target) {
            ++sites
            offset = index($0, target)
            $0 = substr($0, 1, offset - 1) replacement substr($0, offset + length(target))
        }
        { print }
        END { if (sites != 1) exit 1 }
    ' "$mon/monstatus.c" > "$out/status-$name.c"
    "$cc" $flags -I"$mon" -Isrc/include -Isrc/core/status -Isrc/core/diag \
        "$mon/test/tmonstatus.c" "$out/status-$name.c" src/core/status/rdchstat.c \
        src/core/diag/rdchdiag.c -o "$out/status-$name"
    if ("$out/status-$name") > "$out/status-$name.log" 2>&1 ||
       ! grep -Fq "$4" "$out/status-$name.log"; then
        cat "$out/status-$name.log"
        echo "Status fixture did not reject $name"
        uncaught=1
        return 0
    fi
    echo "Rejected tray Status alteration: $name"
}

reject_status last-used-never-updated 'if (k->touched) *kept = k->touched;' 'if (0) *kept = k->touched;' \
    'last == RDCH_ST_KIND_SCREEN'
reject_status last-used-reset-on-incomplete 'else if (*kept && !k->present[*kept] && complete) *kept = 0;' \
    'else if (*kept && !k->present[*kept] && complete >= 0) *kept = 0;' 'kept == RDCH_ST_KIND_SCREEN'
reject_status last-used-disabled-shown 'if (*kept && k->ready[*kept]) return *kept;' \
    'if (*kept && k->present[*kept]) return *kept;' 'RDCH_ST_KIND_PAD && kept == RDCH_ST_KIND_SCREEN'
reject_status earlier-start-wins 'u->since[kind] > u->since[best]' 'u->since[kind] < u->since[best]' \
    'used(&use, T, T) == RDCH_ST_KIND_STICK'
reject_status calibrate-always-shown 'return k->capture;' 'return k != 0;' '!mon_menu_calibrate(&k)'
reject_status tip-cut-in-state 'used = put_text(out, 0, size, head);' 'used = put_text(out, 0, size - 8, head);' \
    'In use by another session")'
reject_status tip-device-line-overflow 'n = size - used - 2 - 3;' 'n = size - used - 2;' \
    'strlen(tip) == 63'
reject_status stick-not-pad-active 'if (kind == RDCH_ST_KIND_PAD || kind == RDCH_ST_KIND_STICK) *pad = 1;' \
    'if (kind == RDCH_ST_KIND_PAD) *pad = 1;' 'rank == READY && pad == 1'

"$cc" $flags -I"$mon" "$mon/test/tmonstart.c" "$mon/monstart.c" -o "$out/tmonstart"
"$out/tmonstart"

# Record 0009, 4.4: each altered copy must fail the fixture of the start check.
reject_start() {
    name=$1
    awk -v target="$2" -v replacement="$3" -v before="${5-}" '
        index($0, target) && (!length(before) || index(previous, before)) {
            ++sites
            offset = index($0, target)
            $0 = substr($0, 1, offset - 1) replacement substr($0, offset + length(target))
        }
        { previous = $0; print }
        END { if (sites != 1) exit 1 }
    ' "$mon/monstart.c" > "$out/start-$name.c"
    "$cc" $flags -I"$mon" "$mon/test/tmonstart.c" "$out/start-$name.c" -o "$out/start-$name"
    if ("$out/start-$name") > "$out/start-$name.log" 2>&1 ||
       ! grep -Fq "$4" "$out/start-$name.log"; then
        cat "$out/start-$name.log"
        echo "Start fixture did not reject $name"
        uncaught=1
        return 0
    fi
    echo "Rejected start check alteration: $name"
}

reject_start windows-8 'major >= 5' 'major >= 5 && major < 10' 'mon_start_system(10, 0)'
reject_start nt4 'major >= 5' 'major >= 4' '!mon_start_system(4, 0)'
reject_start game-pad-left-out ' || same(service, "RDCUPAD")' '' 'f.shows == 1'
reject_start any-service 'if (!mon_start_ours(d.service)) continue;' '' 'f.log[0] == START_NONE'
reject_start signature-code-left-out ' || p == 52' '' 'f.shows == 1'
reject_start blocked-code-left-out ' || p == 48' '' 'f.shows == 1'
reject_start any-code 'return p == 10' 'return p' 'f.log[0] == START_NONE'
reject_start unreadable-shown 'if (!d.readable) {' 'if (0) {' 'f.log[0] == START_UNREADABLE'
reject_start unreadable-second-look '!d->readable ? START_UNREADABLE : failed(d)' 'failed(d)' \
    'f.log[0] == START_UNREADABLE'
reject_start broken-list 'if (more < 0 || !n) {' 'if (!n) {' 'f.log[0] == START_UNREADABLE'
reject_start no-second-look 'result = look(ops, ctx, found[i], &d);' 'result = found[i][0] ? START_SHOWN : START_NONE; (void)look;' \
    'f.walks == 2'
reject_start no-second-wait 'if (!ops->wait(ctx, MON_START_SECOND)) return;' '' 'look(f) == 2'
reject_start setup-at-first-look 'if (ops->busy(ctx)) {' 'if (0) {' 'f.log[0] == START_BUSY' MON_START_FIRST
reject_start setup-at-second-look 'if (ops->busy(ctx)) {' 'if (0) {' 'f.log[0] == START_BUSY' 'result = look'
reject_start broken-list-second-look 'return more < 0 ? START_UNREADABLE : result;' 'return result;' \
    'f.log[0] == START_UNREADABLE'
reject_start every-start-message 'if (ops->told(ctx, d.id)) result' 'if (ops->told(ctx, d.id) && 0) result' \
    'f.log[0] == START_TOLD'
reject_start setup-before-box 'ops->busy(ctx) || !ops->wait' '!ops->wait' 'f.log[0] == START_CLOSED'
reject_start end-before-mark 'if (!ops->wait(ctx, 0)) return;' '' '!f.told_calls && !f.logs'
reject_start end-before-box '!ops->wait(ctx, 0) || !ops->show' '!ops->show' 'f.untold == 1'
reject_start mark-kept 'ops->untell(ctx, d.id);' '' 'f.untold == 1'
reject_start failed-box-counted '!ops->show(ctx, &d)' '(ops->show(ctx, &d), 0)' 'f.untold == 2'

# The Windows side on the calls of test/fakewin. An altered copy lies in a
# tree of its own, because the fixture includes startwin.c by its place.
compile_startwin() {
    "$cc" $flags -Wno-cast-function-type -I"$1/test/fakewin" -I"$mon" -Isrc/include -Isrc/win32 \
        "$1/test/tstartwin.c" "$mon/monstart.c" -o "$2"
}
compile_startwin "$mon" "$out/tstartwin"
"$out/tstartwin"

reject_startwin() {
    name=$1
    tree=$out/startwin-$name
    mkdir -p "$tree/test/fakewin"
    cp "$mon/test/tstartwin.c" "$tree/test/"
    cp "$mon/test/fakewin/windows.h" "$mon/test/fakewin/setupapi.h" "$tree/test/fakewin/"
    awk -v target="$2" -v replacement="$3" '
        index($0, target) {
            ++sites
            offset = index($0, target)
            $0 = substr($0, 1, offset - 1) replacement substr($0, offset + length(target))
        }
        { print }
        END { if (sites != 1) exit 1 }
    ' "$mon/startwin.c" > "$tree/startwin.c"
    compile_startwin "$tree" "$tree/test/tstartwin"
    if ("$tree/test/tstartwin") > "$tree/run.log" 2>&1 || ! grep -Fq "$4" "$tree/run.log"; then
        cat "$tree/run.log"
        echo "Start box fixture did not reject $name"
        uncaught=1
        return 0
    fi
    echo "Rejected start box alteration: $name"
}

reject_startwin end-not-noted 'ended = 1;' 'ended = 0;' 'boxes == 1 && sets == 1 && deletes == 1'
reject_startwin end-by-return-value 'return shown != 0 && !cut && !ended;' 'return shown != 0 && !cut;' \
    'boxes == 1 && sets == 1 && deletes == 1'
reject_startwin setup-not-noted 'return shown != 0 && !cut && !ended;' 'return shown != 0 && !ended;' \
    'boxes == 1 && deletes == 1'
reject_startwin restore-on-no 'shown == IDYES' 'shown != 0' '!restores'
reject_startwin restore-after-cut 'shown == IDYES && !cut && !ended' 'shown == IDYES && !ended' '!restores'
reject_startwin restore-never '        start_restore();' '        (void)start_restore;' 'restores == 1'
reject_startwin restore-without-elevation 'system_major >= 6 ? "runas" : NULL' 'NULL' 'runas'
reject_startwin restore-default-folder 'if (instdir_named(image))' 'if (0 && instdir_named(image))' 'Own programs'
reject_startwin restore-wrong-switch '"/restore"' '""' '/restore'
reject_startwin restore-wrong-library 'LoadLibraryA("shell32.dll")' 'LoadLibraryA("shell.dll")' 'h == H(H_SHELL)'
reject_startwin box-other-buttons 'MB_YESNO | ' 'MB_RETRYCANCEL | ' '== MB_YESNO'
reject_startwin setup-not-watched 'if (cut || !start_busy(NULL)) return;' 'if (!cut) return;' 'quits == 1'
reject_startwin freed-under-worker '!= WAIT_OBJECT_0) continue;' '== WAIT_OBJECT_0) continue;' \
    '!closed_worker'
exit "$uncaught"
