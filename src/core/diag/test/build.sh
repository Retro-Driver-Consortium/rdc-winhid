#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
cd "$(dirname "$0")/../../../.."
root=$(pwd -P)
out=$root/build/host-diag
mkdir -p "$out"
export TMPDIR="$out"

# GCC exercises the wrapper with the winlib declarations it actually uses.
cat > "$out/core.h" <<'EOF'
/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CORE_H
#define CORE_H
typedef unsigned char u8;
typedef unsigned int u32;
#define __cdecl
#define MIN(a, b) ((a) < (b) ? (a) : (b))
extern u32 dbg_level;
u32 irq_save(void);
void irq_restore(u32 flags);
void plat_putc(char byte);
void log_init(void);
void log_copy(char *dst, u32 max, u32 *n);
int ksnprintf(char *buf, u32 n, const char *fmt, ...);
void kprintf(const char *fmt, ...);
#endif
EOF
gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding -DPKG_HID \
    -I"$out" -Isrc/include -Isrc/vxd -o "$out/tdiag" \
    src/core/diag/test/tdiag.c src/core/diag/rdchdiag.c src/vxd/hidlog.c src/core/diag/hidlog.c
"$out/tdiag"

gcc -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
    -Isrc/include -o "$out/tearlydiag" \
    src/core/diag/test/tearlydiag.c src/core/diag/earlydiag.c \
    src/core/diag/rdchdiag.c src/core/diag/hidlog.c
"$out/tearlydiag"
python3 -E -B src/core/diag/test/tearlysinks.py

dump_sources="src/core/diag/test/tdump.c src/core/diag/rdchdiag.c src/core/diag/snapblk.c src/core/diag/snapexport.c src/core/diag/hiddump.c src/core/diag/usbdump.c src/core/diag/rptout.c src/core/diag/findings.c src/core/diag/sha256.c"
dump_flags="-std=c89 -pedantic -Wall -Wextra -Werror -Isrc/include"
gcc $dump_flags -O2 -o "$out/tdump" $dump_sources
"$out/tdump"
if printf 'int main(void) { return 0; }\n' |
    gcc -x c - -fsanitize=address,undefined -no-pie -o "$out/sanitize-probe"; then
    gcc $dump_flags -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
        -no-pie -o "$out/tdump-sanitize" $dump_sources
    "$out/tdump-sanitize"
else
    echo "SKIP address and undefined behavior sanitizer checks"
fi

watcom=${WATCOM:-}
if [ -z "$watcom" ] && command -v cmd.exe >/dev/null 2>&1; then
    watcom=$(cmd.exe /d /c set WATCOM 2>/dev/null | tr -d '\r' |
        sed -n 's/^[Ww][Aa][Tt][Cc][Oo][Mm]=//p')
fi
watcom=${watcom:-$root/tools/watcom}
platform=${PLATFORMDIR:-$root/../plat-dev}
case "$watcom" in ?:[\\/]*) watcom=$(wslpath -u "$watcom");; esac
case "$platform" in ?:[\\/]*) platform=$(wslpath -u "$platform");; esac

compiler=
for kit in binnt64 binnt; do
    if [ -f "$watcom/$kit/wcc386.exe" ]; then
        compiler=$watcom/$kit/wcc386.exe
        break
    fi
done
if [ -z "$compiler" ]; then
    echo "SKIP 9x compile-only check (Open Watcom unavailable at WATCOM or tools/watcom)"
else

# The 9x CF from src/vxd/build.cmd.
root_win=$(wslpath -w "$root")
out_win=$(wslpath -w "$out")
platform_win=$(wslpath -w "$platform")
watcom_win=$(wslpath -w "$watcom")

compile_target()
{
    target=$1
    shift
    mkdir -p "$out/$target"
    target_win=$(wslpath -w "$out/$target")
    for source in "$@"; do
        object=$(basename "$source" .c).obj
        if [ "$source" = src/core/diag/hidlog.c ]; then
            object=rdchring.obj
        fi
        set -- -nt=_LTEXT -nc=CODE -DWIN9X -DPKG_HID \
            "-I$root_win\src\vxd" "-I$platform_win\src\host\9x\vxd"
        WATCOM="$watcom_win" INCLUDE="$watcom_win\h" TEMP="$out_win" TMP="$out_win" \
        WSLENV="${WSLENV:+$WSLENV:}WATCOM:INCLUDE:TEMP:TMP" \
            "$compiler" -q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei \
            "-I$root_win\src\dos\core" "-I$root_win\src\core\hid" "-I$root_win\src\include" \
            "-I$platform_win\include" "-I$platform_win\src\host\9x\inc" "-I$platform_win\src\common\winusb9x" \
            "-I$platform_win\src\i2c\i2chid" "-I$root_win\src\core\smbus\dos9x" \
            "-I$root_win\src\core\ps2\dos9x" "$@" \
            "-fo=$target_win\\$object" "$(wslpath -w "$root/$source")"
    done
    echo "PASS $target compile-only check"
}

compile_target 9x src/core/diag/rdchdiag.c src/core/diag/hidlog.c \
    src/core/diag/earlydiag.c src/vxd/hidlog.c
fi

compiler16=
for kit in binnt64 binnt; do
    if [ -f "$watcom/$kit/wcc.exe" ]; then
        compiler16=$watcom/$kit/wcc.exe
        break
    fi
done
if [ -z "$compiler16" ]; then
    echo "SKIP 16-bit compile-only check (Open Watcom wcc unavailable)"
else
    mkdir -p "$out/16-bit"
    root_win=$(wslpath -w "$root")
    out_win=$(wslpath -w "$out")
    watcom_win=$(wslpath -w "$watcom")
    for module in hiddump usbdump rptout findings sha256 snapblk snapexport; do
        WATCOM="$watcom_win" INCLUDE="$watcom_win\h" TEMP="$out_win" TMP="$out_win" \
        WSLENV="${WSLENV:+$WSLENV:}WATCOM:INCLUDE:TEMP:TMP" \
            "$compiler16" -ml -zq -wx -we -s -os "-I$root_win\src\include" \
            "-fo=$out_win\16-bit\\$module.obj" "$(wslpath -w "$root/src/core/diag/$module.c")"
    done
    echo "PASS 16-bit compile-only check"
fi
