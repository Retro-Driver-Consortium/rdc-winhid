#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
ulimit -c 0
cd "$(dirname "$0")/../../../.."
: "${TMPDIR:?Set TMPDIR to a build directory outside the source tree}"
scratch=$(cd "$TMPDIR" && pwd -P)
export TMPDIR="$scratch" TMP="$scratch" TEMP="$scratch"
mode=${1:-host}
if [ "$mode" = host ] || [ "$mode" = core ]; then
    out=$scratch
    client=src/win32/calcli
    calib=src/core/calib
    store=src/core/store
    mon=src/win32/rdchmon
    touch=src/core/touch/core
    [ ! -L "$out/tcalcore" ]
    compile_core() {
        "${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
        -I"$client" -I"$calib" -I"$store" -Isrc/include -Isrc/core/status \
        -I"$mon" -I"$touch" -o "$1" "$client/test/tcalcore.c" "$2" \
        "$mon/monstream.c" "$touch/twser.c" "$touch/twcfg.c" src/core/diag/rdchdiag.c \
        "$calib/calibcap.c" "$calib/calib.c" "$store/inifmt.c" "$store/rdchcrc.c"
    }
    compile_core "$out/tcalcore" "$client/calcore.c"
    "$out/tcalcore"
    (
        work=$(mktemp -d "$TMPDIR/tcalpoll.XXXXXXXX")
        trap 'rm -f "$work/calcore.c" "$work/tcalcore" "$work/mutant.log"; rmdir "$work"' EXIT
        reject_poll() {
            awk -v condition="$2" '
                /key = ui->poll_key\(ui->ctx\);/ {
                    print
                    if (getline <= 0 || $0 !~ /if \(display_changed\(c->session\)\)/) exit 1
                    at = index($0, "if (") + 4
                    $0 = substr($0, 1, at - 1) condition " && " substr($0, at)
                    ++sites
                }
                { print }
                END { if (sites != 1) exit 1 }
            ' "$client/calcore.c" > "$work/calcore.c"
            compile_core "$work/tcalcore" "$work/calcore.c"
            if "$work/tcalcore" "$1" > "$work/mutant.log" 2>&1 ||
               ! grep -Fq "$3" "$work/mutant.log"; then
                cat "$work/mutant.log"
                exit 1
            fi
            echo "Rejected ignored display notification during $1"
        }
        # A client that waits for a lift first ignores the first touch.
        sed 's/^    c\.up = 1;\r\{0,1\}$/    c.up = 0;/' "$client/calcore.c" > "$work/calcore.c"
        cmp -s "$client/calcore.c" "$work/calcore.c" && { echo "FAIL the first touch alteration did not apply"; exit 1; }
        compile_core "$work/tcalcore" "$work/calcore.c"
        if "$work/tcalcore" > "$work/mutant.log" 2>&1 ||
           ! grep -Fq 'capture(&f, &s, &record) == CAL_OK' "$work/mutant.log"; then
            cat "$work/mutant.log"
            exit 1
        fi
        echo "Rejected the first touch ignored"
        # A check that is not repeated misses a touch that comes later.
        sed 's/^            if (\*verified || /            if (1 || *verified || /' "$client/calcore.c" > "$work/calcore.c"
        cmp -s "$client/calcore.c" "$work/calcore.c" && { echo "FAIL the single check alteration did not apply"; exit 1; }
        compile_core "$work/tcalcore" "$work/calcore.c"
        if "$work/tcalcore" > "$work/mutant.log" 2>&1 ||
           ! grep -Fq 'took >= 4500' "$work/mutant.log"; then
            cat "$work/mutant.log"
            exit 1
        fi
        echo "Rejected a stream check that is not repeated"
        # A fourth point worked out from the other three is not the touch.
        sed '/^    fit\.protocol = opts->protocol;/i\
    c.source[3].x = (rdch_u16)(c.source[1].x + c.source[2].x - c.source[0].x); c.source[3].y = (rdch_u16)(c.source[1].y + c.source[2].y - c.source[0].y);' "$client/calcore.c" > "$work/calcore.c"
        cmp -s "$client/calcore.c" "$work/calcore.c" && { echo "FAIL the computed point alteration did not apply"; exit 1; }
        compile_core "$work/tcalcore" "$work/calcore.c"
        if "$work/tcalcore" > "$work/mutant.log" 2>&1 ||
           ! grep -Fq 'memcmp(record.q, expected.q' "$work/mutant.log"; then
            cat "$work/mutant.log"
            exit 1
        fi
        echo "Rejected a fourth point computed from the other three"
        sed '/result = capture_target(&c, i, hold_ms/a\
        if (result == CAL_TIMEOUT && i == 3) { c.source[3].x = (rdch_u16)(c.source[1].x + c.source[2].x - c.source[0].x); c.source[3].y = (rdch_u16)(c.source[1].y + c.source[2].y - c.source[0].y); result = CAL_OK; }' "$client/calcore.c" > "$work/calcore.c"
        cmp -s "$client/calcore.c" "$work/calcore.c" && { echo "FAIL the missed point alteration did not apply"; exit 1; }
        compile_core "$work/tcalcore" "$work/calcore.c"
        if "$work/tcalcore" > "$work/mutant.log" 2>&1 ||
           ! grep -Fq 'capture(&f, &s, &record) == CAL_TIMEOUT' "$work/mutant.log"; then
            cat "$work/mutant.log"
            exit 1
        fi
        echo "Rejected a fit made after the last point timed out"
        reject_poll idle-target accepted 'CAL_DISPLAY_CHANGED && f.draws == 1 && !f.preview'
        reject_poll idle-preview '!accepted' 'CAL_DISPLAY_CHANGED && f.preview && f.cleared'
    )
    [ ! -L "$out/tcalui_logic" ]
    "${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror -O2 \
        -I"$client" -I"$calib" -I"$store" -Isrc/include -Isrc/core/status \
        -Isrc/win32/store \
        -o "$out/tcalui_logic" "$client/test/tcalui_logic.c" "$client/calui_logic.c" \
        "$calib/calib.c" "$store/inifmt.c" "$store/rdchcrc.c"
    "$out/tcalui_logic"
    (
        work=$(mktemp -d "$TMPDIR/tcalui.XXXXXXXX")
        trap 'rm -f "$work/calui_logic.c" "$work/tcalui_logic" "$work/mutant.log"; rmdir "$work"' EXIT
        sed 's|height / 2 + CAL_POINTER_REACH + 8|height / 2|' "$client/calui_logic.c" > "$work/calui_logic.c"
        if cmp -s "$client/calui_logic.c" "$work/calui_logic.c"; then
            echo "FAIL the prompt alteration did not apply"; exit 1
        fi
        "${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror -O2 \
            -I"$client" -I"$calib" -I"$store" -Isrc/include -Isrc/core/status \
            -Isrc/win32/store \
            -o "$work/tcalui_logic" "$client/test/tcalui_logic.c" "$work/calui_logic.c" \
            "$calib/calib.c" "$store/inifmt.c" "$store/rdchcrc.c"
        if "$work/tcalui_logic" > "$work/mutant.log" 2>&1 ||
           ! grep -Fq 'CAL_POINTER_REACH' "$work/mutant.log"; then
            cat "$work/mutant.log"
            exit 1
        fi
        echo "Rejected the instruction line on the centre pointer"
    )
    [ "$mode" = host ] || exit 0
fi
[ "$mode" = host ] || [ "$mode" = store ] || exit 2
out=$(mktemp -d "$TMPDIR/tcalstore.XXXXXXXX")
trap 'rm -f "$out/tcalstore" "$out/calflow-mutant.c" "$out/storereg-mutant.c" "$out/storereg-entry-mutant.c" "$out/calstore-mutant.c" "$out/mutant.log"; rmdir "$out"' EXIT
store=src/core/store
compile_store() {
    flow_source=$1
    shift
    for source in "$store"/*.c; do
        if [ "$source" != "$reg" ]; then set -- "$@" "$source"; fi
    done
    gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 \
    -I"$store" -I"$store/test" -Isrc/core/calib -Isrc/include -Isrc/core/status -Isrc/win32/store -Isrc/win32/calcli \
    -o "$out/tcalstore" src/win32/calcli/test/tcalstore.c \
    src/win32/calcli/calstore.c "$flow_source" src/win32/store/winfile.c src/win32/store/winreg.c \
    src/core/calib/calib.c src/core/diag/rdchdiag.c src/win32/rdchmon/serialwire.c "$store/test/fakestore.c" \
    "$@"
}
reg=$store/storereg.c
flow=src/win32/calcli/calflow.c
compile_store "$flow" "$reg"
"$out/tcalstore"

# Without the reason test RDCHID.VXD's serial screen on auto is never detected.
sed 's/(serial_source || (row->reason \& RDCH_ST_R_SERIAL_STREAM_UNVERIFIED) != 0)/serial_source/' \
    "$flow" > "$out/calflow-mutant.c"
cmp -s "$flow" "$out/calflow-mutant.c" && { echo "FAIL the auto alteration did not apply"; exit 1; }
compile_store "$out/calflow-mutant.c" "$reg"
if "$out/tcalstore" > "$out/mutant.log" 2>&1 ||
   ! grep -Fq 'cal_serial_undetected(&row, 0)' "$out/mutant.log"; then
    cat "$out/mutant.log"
    exit 1
fi
echo "Rejected auto detection for serial-only producers alone"
sed 's/^               cal_serial_undetected(row, serial_source);/               (serial_source > 32000);/' \
    "$flow" > "$out/calflow-mutant.c"
cmp -s "$flow" "$out/calflow-mutant.c" && { echo "FAIL the listing alteration did not apply"; exit 1; }
compile_store "$out/calflow-mutant.c" "$reg"
if "$out/tcalstore" > "$out/mutant.log" 2>&1 ||
   ! grep -Fq 'cal_listed(&row, 1, 1)' "$out/mutant.log"; then
    cat "$out/mutant.log"
    exit 1
fi
echo "Rejected Reset not listed for an undetected serial screen"
compile_store "$flow" "$reg"

# A store that keeps the four original serial protocols must refuse the newer ports.
sed 's/s->port.protocol <= RDCH_BIND_PROTOCOLS);/s->port.protocol <= 4);/' \
    src/win32/calcli/calstore.c > "$out/calstore-mutant.c"
cmp -s src/win32/calcli/calstore.c "$out/calstore-mutant.c" && { echo "FAIL the port limit alteration did not apply"; exit 1; }
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 \
    -I"$store" -I"$store/test" -Isrc/core/calib -Isrc/include -Isrc/core/status -Isrc/win32/store -Isrc/win32/calcli \
    -o "$out/tcalstore" src/win32/calcli/test/tcalstore.c \
    "$out/calstore-mutant.c" "$flow" src/win32/store/winfile.c src/win32/store/winreg.c \
    src/core/calib/calib.c src/core/diag/rdchdiag.c src/win32/rdchmon/serialwire.c "$store/test/fakestore.c" \
    $(for source in "$store"/*.c; do echo "$source"; done)
if "$out/tcalstore" > "$out/mutant.log" 2>&1 ||
   ! grep -Fq 'newer_protocol_ports' "$out/mutant.log"; then
    cat "$out/mutant.log"
    exit 1
fi
echo "Rejected the four-protocol serial port limit"

# A first stream check allowed on the modern serial root alone leaves
# RDCTSER's screen without a store ("Calibration store unavailable").
sed 's/!(s->flag == 2 \&\& s->serial)/!(s->flag == 2 \&\& s->kind == CAL_STORE_SERIAL)/' \
    src/win32/calcli/calstore.c > "$out/calstore-mutant.c"
cmp -s src/win32/calcli/calstore.c "$out/calstore-mutant.c" && { echo "FAIL the first check alteration did not apply"; exit 1; }
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 \
    -I"$store" -I"$store/test" -Isrc/core/calib -Isrc/include -Isrc/core/status -Isrc/win32/store -Isrc/win32/calcli \
    -o "$out/tcalstore" src/win32/calcli/test/tcalstore.c \
    "$out/calstore-mutant.c" "$flow" src/win32/store/winfile.c src/win32/store/winreg.c \
    src/core/calib/calib.c src/core/diag/rdchdiag.c src/win32/rdchmon/serialwire.c "$store/test/fakestore.c" \
    $(for source in "$store"/*.c; do echo "$source"; done)
if "$out/tcalstore" > "$out/mutant.log" 2>&1 ||
   ! grep -Fq 'cal_store_verify(&a, &r, &base) == CAL_STORE_OK && flag_seen == 2' "$out/mutant.log"; then
    cat "$out/mutant.log"
    exit 1
fi
echo "Rejected the first stream check on the modern serial route alone"
compile_store "$flow" "$reg"

awk '
    /} else if \(!boot\) {/ { ++sites; print; getline; sub(/CAL_SKIP/, "CAL_UNAVAILABLE_EXIT") }
    { print }
    END { if (sites != 1) exit 1 }
' "$flow" > "$out/calflow-mutant.c"
compile_store "$out/calflow-mutant.c" "$reg"
if "$out/tcalstore" > "$out/mutant.log" 2>&1 ||
   ! grep -Fq 'r.confirmed && cal_finish_first_use(&f->step) && !f->offers && !f->launches' "$out/mutant.log"; then
    cat "$out/mutant.log"
    exit 1
fi
echo "Rejected omitted Pending-to-deferral transition"

awk '
    /if \(set_value\(r, value\) != RDCH_REG_OK \|\| flush\(r\) != RDCH_REG_OK\)/ {
        ++sites
        sub(/ \|\| flush\(r\) != RDCH_REG_OK/, "")
    }
    { print }
    END { if (sites != 1) exit 1 }
' "$reg" > "$out/storereg-mutant.c"
compile_store "$flow" "$out/storereg-mutant.c"
if "$out/tcalstore" hosted-95 > "$out/mutant.log" 2>&1 ||
   ! grep -Fq 'cal_store_commit(&a, &r, &current) == CAL_STORE_UNCONFIRMED' "$out/mutant.log"; then
    cat "$out/mutant.log"
    exit 1
fi
echo "Rejected hosted 95 canonical publication without flush"
if "$out/tcalstore" hosted-95-reset > "$out/mutant.log" 2>&1 ||
   ! grep -Fq 'cal_store_reset(&a, &current) == CAL_STORE_UNCONFIRMED' "$out/mutant.log"; then
    cat "$out/mutant.log"
    exit 1
fi
echo "Rejected hosted 95 Reset publication without flush"

awk '
    /io = flush\(r\);/ {
        ++sites
        sub(/io = flush\(r\);/, "io = d.arg == RDCH_ENTRY ? RDCH_REG_OK : flush(r);")
    }
    { print }
    END { if (sites != 1) exit 1 }
' "$reg" > "$out/storereg-entry-mutant.c"
compile_store "$flow" "$out/storereg-entry-mutant.c"
reject_entry() {
    if "$out/tcalstore" "first-hosted-95-$1" > "$out/mutant.log" 2>&1 ||
       ! grep -Fq "$2 == CAL_STORE_UNCONFIRMED" "$out/mutant.log"; then
        cat "$out/mutant.log"
        exit 1
    fi
    echo "Rejected hosted 95 first $1 without the recovery entry flush"
}
reject_entry save 'cal_store_commit(&a, &candidate, &baseline)'
reject_entry reset 'cal_store_reset(&a, &baseline)'
