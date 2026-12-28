# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
ulimit -c 0
cd "$(dirname "$0")/../../../.."
root=$(pwd -P)
: "${TMPDIR:?Set TMPDIR to a build directory outside the source tree}"
out=$(cd "$TMPDIR" && pwd -P)
export TMPDIR="$out" TMP="$out" TEMP="$out"

calib=src/core/calib
store=src/core/store
case "${1:-host}" in
    host)
        [ ! -L "$out/tcalib" ]
        "${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
            -I"$calib" -I"$store" -o "$out/tcalib" \
            "$calib/test/tcalib.c" "$calib/calib.c" "$store/inifmt.c" "$store/rdchcrc.c"
        "$out/tcalib"
        [ ! -L "$out/tcap" ]
        "${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
            -I"$calib" -I"$store" -Isrc/include -Isrc/core/status -I"$store/test" -o "$out/tcap" \
            "$calib/test/tcap.c" "$calib/calibcap.c" "$calib/calib.c" \
            "$store/inifmt.c" "$store/rdchcrc.c" "$store/test/fakestore.c"
        "$out/tcap"
        [ ! -L "$out/tcload" ]
        "${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror -O2 -ffreestanding \
            -I"$calib" -I"$store" -Isrc/include -Isrc/core/status -o "$out/tcload" \
            "$calib/test/tcload.c" "$calib/calibload.c" "$calib/calibcap.c" \
            "$calib/calib.c" "$store/inifmt.c" "$store/rdchcrc.c"
        "$out/tcload"
        ;;
    --dos)
        : "${WATCOM:?Set WATCOM to the Open Watcom kit path}"
        export WATCOM
        bin=$WATCOM/binl64
        set -- "$calib/test/tcalib.c" "$calib/calib.c" "$store/inifmt.c" "$store/rdchcrc.c" \
            "$calib/test/tcap.c" "$calib/calibcap.c" "$store/test/fakestore.c" \
            "$calib/test/tcload.c" "$calib/calibload.c"
        cd "$out"
        for source do
            obj=${source##*/}
            obj=${obj%.c}.obj
            [ ! -L "$obj" ]
            "$bin/wcc" -q -ml -bt=dos -ox -s -wx -we -za -fr \
                "-i=$WATCOM/h" "-i=$root/$calib" "-i=$root/$store" "-i=$root/src/include" \
                "-i=$root/src/core/status" "-i=$root/$store/test" \
                "-fo=$obj" "$root/$source"
        done
        for prog in tcalib tcap tcload; do
            [ ! -L $prog.exe ]
            [ ! -L $prog.map ]
            [ ! -L $prog.lnk ]
            if [ $prog = tcalib ]; then files=tcalib.obj,calib.obj,inifmt.obj,rdchcrc.obj
            elif [ $prog = tcap ]; then files=tcap.obj,calibcap.obj,calib.obj,inifmt.obj,rdchcrc.obj,fakestore.obj
            else files=tcload.obj,calibload.obj,calibcap.obj,calib.obj,inifmt.obj,rdchcrc.obj; fi
            {
                printf '%s\n' 'format dos' "option quiet, stack=16384, map=$prog.map"
                printf "libpath '%s'\n" "$WATCOM/lib286" "$WATCOM/lib286/dos"
                printf '%s\n' "name $prog.exe" "file $files"
            } >$prog.lnk
            "$bin/wlink" @$prog.lnk
        done
        printf '%s\n' 'PASS built 16-bit DOS tcalib.exe, tcap.exe and tcload.exe'
        ;;
    *) exit 2 ;;
esac
