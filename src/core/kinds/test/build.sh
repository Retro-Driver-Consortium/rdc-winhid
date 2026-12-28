#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
cd "$(dirname "$0")/../../../.."
root=$(pwd -P)
[ ! -L "$root/out" ]
[ ! -L "$root/out/host-kinds" ]
out=$root/out/host-kinds
mkdir -p "$out"
out=$(cd "$out" && pwd -P)
[ "$out" = "$root/out/host-kinds" ]
export TMPDIR="$out"

python3 -B src/core/kinds/gen_rdchkind.py --check
python3 -B src/core/kinds/check_kinds.py

test_bin=$out/tkinds
[ ! -L "$test_bin" ]
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
    -Isrc/core/kinds -c -o "$out/rdchkind.o" src/core/kinds/rdchkind.c
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 \
    -Isrc/core/kinds -c -o "$out/tkinds.o" src/core/kinds/test/tkinds.c
gcc -o "$test_bin" "$out/tkinds.o" "$out/rdchkind.o"
"$test_bin"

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

    object=$out/rdchkind-$bits.obj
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
                    "-I$root_win\src\core\kinds" "-fo=$(wslpath -w "$object")" \
                    "$(wslpath -w "$root/src/core/kinds/rdchkind.c")"
                ;;
            *)
                WATCOM="$watcom" INCLUDE="$watcom/h" TEMP="$out" TMP="$out" \
                    "$compiler" -q "$model" -s -zl -ox -wx -we \
                    "-I$root/src/core/kinds" "-fo=$object" \
                    "$root/src/core/kinds/rdchkind.c"
                ;;
        esac
    )
    echo "PASS $bits-bit compile-only check"
}

compile_target 16 wcc -ml
compile_target 32 wcc386 -mf
