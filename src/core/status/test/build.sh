#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
cd "$(dirname "$0")/../../../.."
root=$(pwd -P)
[ ! -L "$root/out" ]
[ ! -L "$root/out/host-status" ]
out=$root/out/host-status
mkdir -p "$out"
out=$(cd "$out" && pwd -P)
[ "$out" = "$root/out/host-status" ]
export TMPDIR="$out"

test_bin=$out/tstatus
[ ! -L "$test_bin" ]
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
    -Isrc/include -Isrc/core/status -o "$test_bin" \
    src/core/status/test/tstatus.c src/core/status/rdchstat.c
"$test_bin"

# Record 0013, section 14: each altered decoder must fail the fixture.
reject_status() {
    altered=$out/rdchstat-$1.c
    [ ! -L "$altered" ]
    awk -v target="$2" -v replacement="$3" '
        index($0, target) {
            ++sites
            offset = index($0, target)
            $0 = substr($0, 1, offset - 1) replacement substr($0, offset + length(target))
        }
        { print }
        END { if (sites != 1) exit 1 }
    ' src/core/status/rdchstat.c > "$altered"
    gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
        -Isrc/include -Isrc/core/status -o "$out/tstatus-$1" \
        src/core/status/test/tstatus.c "$altered"
    if "$out/tstatus-$1" > "$out/tstatus-$1.log" 2>&1 ||
       ! grep -Fq "FAIL $4" "$out/tstatus-$1.log"; then
        cat "$out/tstatus-$1.log"
        echo "Status fixture did not reject $1"
        exit 1
    fi
    echo "Rejected Status decoder alteration: $1"
}

reject_status unknown-kind-refuses 'if (!RDCH_ST_KNOWN_KIND(kind)) {' \
    'if (!RDCH_ST_KNOWN_KIND(kind)) { R->count = R->unknown = 0; return 0; } if (0) {' \
    'reader drops unknown kinds'
reject_status withheld-not-masked '            R->rows[i].state &= ~ACTIVITY_BITS;' '            (void)0;' \
    'reader drops unknown kinds'
reject_status kind-zero-accepted '!kind || ' '' 'reader drops unknown kinds'
reject_status stick-fit-allowed '(row->fit_required || row->cal_valid || row->caps ||' \
    '(row->cal_valid || row->caps ||' 'stick rejects fit required'

watcom=${WATCOM:-}
if [ -z "$watcom" ] && command -v cmd.exe >/dev/null 2>&1; then
    watcom=$(cmd.exe /d /c set WATCOM 2>/dev/null | tr -d '\r' |
        sed -n 's/^[Ww][Aa][Tt][Cc][Oo][Mm]=//p')
fi
watcom=${watcom:-$root/tools/watcom}
case "$watcom" in ?:[\\/]*) watcom=$(wslpath -u "$watcom");; esac
if [ -d "$watcom" ]; then watcom=$(cd "$watcom" && pwd -P); fi

compile_target()
{
    bits=$1
    compiler_name=$2
    model=$3
    compiler=
    if [ -x "$watcom/binl64/$compiler_name" ]; then
        compiler=$watcom/binl64/$compiler_name
    fi
    for kit in binnt64 binnt; do
        if [ -z "$compiler" ] && [ -f "$watcom/$kit/$compiler_name.exe" ]; then
            compiler=$watcom/$kit/$compiler_name.exe
            break
        fi
    done
    if [ -z "$compiler" ]; then
        echo "SKIP $bits-bit compile-only check (Open Watcom unavailable at WATCOM or tools/watcom)"
        return
    fi

    object=$out/rdchstat-$bits.obj
    [ ! -L "$object" ]
    (
        cd "$out"
        case "$compiler" in
            *.exe)
                root_win=$(wslpath -w "$root")
                out_win=$(wslpath -w "$out")
                watcom_win=$(wslpath -w "$watcom")
                WATCOM="$watcom_win" INCLUDE="$watcom_win\h" TEMP="$out_win" TMP="$out_win" \
                WSLENV="${WSLENV:+$WSLENV:}WATCOM:INCLUDE:TEMP:TMP" \
                    "$compiler" -q "$model" -s -zl -ox -wx -we \
                    "-I$root_win\src\include" "-fo=$(wslpath -w "$object")" \
                    "$(wslpath -w "$root/src/core/status/rdchstat.c")"
                ;;
            *)
                WATCOM="$watcom" INCLUDE="$watcom/h" TEMP="$out" TMP="$out" \
                    "$compiler" -q "$model" -s -zl -ox -wx -we \
                    "-I$root/src/include" "-fo=$object" \
                    "$root/src/core/status/rdchstat.c"
                ;;
        esac
    )
    echo "PASS $bits-bit compile-only check"
}

compile_target 16 wcc -ml
compile_target 32 wcc386 -mf
