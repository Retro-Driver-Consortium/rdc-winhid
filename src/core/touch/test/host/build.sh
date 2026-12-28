#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../../build/host-touch}
mkdir -p "$OUT"

calib_build()
{
    gcc -I../../../calib -I../../../store "$@" \
        ../../../calib/calib.c ../../../store/inifmt.c ../../../store/rdchcrc.c
}

python3 tgestures.py

# Use the emulator's descriptors so the host tests exercise the same layouts.
sed -n '/BEGIN MTOUCH DESC/,/END MTOUCH DESC/p' ../qemu/dev-mtouch.c |
    sed 's/uint8_t/unsigned char/' > "$OUT/mtdesc.inc"

calib_build -std=c89 -pedantic -Wall -Wextra -Wno-long-long -O2 -I"$OUT" \
    -o "$OUT/twtest" twtest.c ../../core/twhid.c ../../core/twgest.c \
    ../../core/twcfg.c ../../core/twser.c
fixtures=../../../../../tests/guests/stepa-readings
TW_RIG_HOLD="$fixtures/held-drag.csv" \
    TW_RIG_REJECTED_HOLD="$fixtures/rejected-slow-stimulus.csv" \
    TW_RIG_STARVED_HOLD="$fixtures/old-starved-hold.csv" "$OUT/twtest" "$@"

# The older serial formats of twser.c (ELO legacy, PenMount 6000 and 3000) and their planted faults.
calib_build -std=c89 -pedantic -Wall -Wextra -O2 -o "$OUT/tserfmt" tserfmt.c ../../core/twser.c \
    ../../core/twcfg.c
"$OUT/tserfmt"
sh ./tserfmt-mutants.sh "$OUT"

# Replay the arrived orientation and scaling at each mapping site.
sed 's/tw_cal_map(e, \&x, \&y);/tw_cal_orient(\&e->cfg, \&x, \&y); e->st.rawx = x; e->st.rawy = y; tw_cal_scale(\&e->cfg, \&x, \&y);/' \
    ../../core/twgest.c > "$OUT/twgest_legacy.c"
cmp -s ../../core/twgest.c "$OUT/twgest_legacy.c" && { echo "FAIL the legacy mapping was not substituted"; exit 1; }
calib_build -std=c89 -pedantic -Wall -Wextra -Wno-long-long -O2 -I"$OUT" -I../../core \
    -o "$OUT/twtest_legacy" twtest.c ../../core/twhid.c "$OUT/twgest_legacy.c" \
    ../../core/twcfg.c ../../core/twser.c
"$OUT/twtest_legacy" --legacy-output "$OUT/twtest_legacy.out"
"$OUT/twtest" --legacy-output "$OUT/twtest.out"
cmp "$OUT/twtest_legacy.out" "$OUT/twtest.out"
echo "PASS no-fit engine output matches the legacy mapping byte for byte"

calib_build -std=c89 -pedantic -Wall -Wextra -O2 -o "$OUT/tcff3" \
    tcff3.c ../../core/twhid.c ../../core/twgest.c ../../core/twcfg.c
"$OUT/tcff3"

gcc -std=c89 -pedantic -Wall -Wextra -O2 -o "$OUT/tp14s" \
    tp14s.c ../../core/twhid.c
"$OUT/tp14s"

# A parser that binds every report id to the digitizer must fail the collection binding check.
sed 's/if (!h->anyid || h->d\[di\].repid == id) return di;/return di;/' \
    ../../core/twhid.c > "$OUT/twhid_anyid.c"
cmp -s ../../core/twhid.c "$OUT/twhid_anyid.c" && { echo "FAIL the any-id mutation did not apply"; exit 1; }
gcc -std=c89 -pedantic -Wall -Wextra -O2 -I../../core -o "$OUT/tp14s_anyid" \
    tp14s.c "$OUT/twhid_anyid.c"
status=0
"$OUT/tp14s_anyid" > "$OUT/tp14s-anyid.log" 2>&1 || status=$?
if [ "$status" -ne 1 ] || ! grep -Fq 'tw_hid_collection(hid, 2) < 0' "$OUT/tp14s-anyid.log"; then
    cat "$OUT/tp14s-anyid.log"
    echo "FAIL binding every report id did not fail the P14s collection binding check"
    exit 1
fi
echo "PASS binding every report id fails the P14s collection binding check"

# Reading the contact's X at the wrong offset must fail the real P14s capture check.
sed 's/c.x = scale(r, len, &s->x);/{ struct tw_field o = s->x; o.off -= 8; c.x = scale(r, len, \&o); }/' \
    ../../core/twhid.c > "$OUT/twhid_xoff.c"
cmp -s ../../core/twhid.c "$OUT/twhid_xoff.c" && { echo "FAIL the X offset mutation did not apply"; exit 1; }
gcc -std=c89 -pedantic -Wall -Wextra -O2 -I../../core -o "$OUT/tp14s_xoff" \
    tp14s.c "$OUT/twhid_xoff.c"
status=0
"$OUT/tp14s_xoff" > "$OUT/tp14s-xoff.log" 2>&1 || status=$?
if [ "$status" -ne 1 ] || ! grep -Fq 'f->c[i].x == norm(x, XMAX)' "$OUT/tp14s-xoff.log"; then
    cat "$OUT/tp14s-xoff.log"
    echo "FAIL reading X at the wrong offset did not fail the P14s real capture check"
    exit 1
fi
echo "PASS reading X at the wrong offset fails the P14s real capture check"

# The target sampler needs a fresh sequence for each tip-down frame.
sed '/^static void track(/,/^}/ s/if (k) e->st.rawseq++;/if (k) (void)k;/' \
    ../../core/twgest.c > "$OUT/twgest_nocal.c"
calib_build -std=c89 -pedantic -Wall -Wextra -O2 -I../../core -o "$OUT/tcff3_nocal" \
    tcff3.c ../../core/twhid.c "$OUT/twgest_nocal.c" ../../core/twcfg.c
status=0
"$OUT/tcff3_nocal" > "$OUT/tcff3-nocal.log" 2>&1 || status=$?
if [ "$status" -ne 1 ] || ! grep -Fq 'info.rawdown && info.rawseq == seq + 2' "$OUT/tcff3-nocal.log"; then
    cat "$OUT/tcff3-nocal.log"
    echo "FAIL the altered engine did not fail the calibration tap sample check"
    exit 1
fi
echo "PASS the altered engine fails the calibration tap sample check"

# Substituting mapped pointer coordinates must fail raw target capture.
sed 's/i->rawx = s->rawx;/i->rawx = s->scrx;/' \
    ../../core/twcfg.c > "$OUT/twcfg_mappedraw.c"
calib_build -std=c89 -pedantic -Wall -Wextra -O2 -I../../core -o "$OUT/tcff3_mappedraw" \
    tcff3.c ../../core/twhid.c ../../core/twgest.c "$OUT/twcfg_mappedraw.c"
status=0
"$OUT/tcff3_mappedraw" > "$OUT/tcff3-mappedraw.log" 2>&1 || status=$?
if [ "$status" -ne 1 ] || ! grep -Fq 'info.rawx == rawx && info.rawy == rawy' "$OUT/tcff3-mappedraw.log"; then
    cat "$OUT/tcff3-mappedraw.log"
    echo "FAIL mapped pointer coordinates did not fail raw target capture"
    exit 1
fi
echo "PASS mapped pointer coordinates fail raw target capture"

# Tip-only digitizers need the tip fallback for the range flag.
sed 's/if (range < 0) range = tip;/if (range < 0) range = 0;/' \
    ../../core/twhid.c > "$OUT/twhid_notiprange.c"
calib_build -std=c89 -pedantic -Wall -Wextra -O2 -I../../core -o "$OUT/tcff3_notiprange" \
    tcff3.c "$OUT/twhid_notiprange.c" ../../core/twgest.c ../../core/twcfg.c
status=0
"$OUT/tcff3_notiprange" > "$OUT/tcff3-notiprange.log" 2>&1 || status=$?
if [ "$status" -ne 1 ] || ! grep -Fq 'frame.c[0].flags == (TW_CF_RANGE | TW_CF_TIP)' "$OUT/tcff3-notiprange.log"; then
    cat "$OUT/tcff3-notiprange.log"
    echo "FAIL the altered parser did not fail the tip-only contact check"
    exit 1
fi
echo "PASS the altered parser fails the tip-only contact check"

calib_build -std=c89 -pedantic -Wall -Wextra -O2 -o "$OUT/tdescbuild" \
    tdescbuild.c ../../core/descbuild.c ../../core/twhid.c ../../core/twcfg.c \
    ../../core/twgest.c
"$OUT/tdescbuild"

calib_build -std=c89 -pedantic -Wall -Wextra -O2 -o "$OUT/tsettings" \
    tsettings.c ../../core/twcfg.c
"$OUT/tsettings" ../../../../include/touch-settings.tsv

gcc -std=c89 -pedantic -Wall -Wextra -O2 -o "$OUT/trdcmap" ../../../../wdm/test/trdcmap.c
"$OUT/trdcmap" ../../../../wdm/rdctouch.c ../../../../include/touch-settings.tsv

calib_build -std=c89 -pedantic -Wall -Wextra -O2 -Iparity-stubs \
    -DUSB_HARNESS -I../../../engine/nt -I../../../../nt -I../../../../include -I../../../../dos/core -o "$OUT/tparity" \
    tparity.c parity-stubs/hosts.c ../../../engine/nt/ptp.c \
    ../../../engine/dos9x/ptp.c ../../core/twcfg.c ../../core/twgest.c
"$OUT/tparity"

calib_build -std=c89 -pedantic -Wall -Wextra -O2 -I"$OUT" -o "$OUT/ttouchhost" \
    ttouchhost.c ../../host/touchhost.c ../../core/twhid.c ../../core/twgest.c \
    ../../core/twcfg.c
"$OUT/ttouchhost"
sh ./ttouchhost-mutants.sh "$OUT"

sh ./tt4model-mutants.sh "$OUT"

gcc -std=c89 -pedantic -Wall -Wextra -O2 -o "$OUT/thidbounds" \
    thidbounds.c ../../core/twhid.c
for case in large vendor maximum count total product offsets ranges pairs pairs1 pairs2; do
    timeout 2 "$OUT/thidbounds" "$case"
done

# The altered copy without the first-wins line must fail the pairs case.
grep -v 'FIRST-WINS' ../../core/twhid.c > "$OUT/twhid_nofirst.c"
gcc -std=c89 -O2 -I../../core -o "$OUT/thidbounds_nofirst" thidbounds.c "$OUT/twhid_nofirst.c"
if "$OUT/thidbounds_nofirst" pairs >/dev/null 2>&1; then
    echo "FAIL the altered parser still passes the pairs case"; exit 1
fi
echo "PASS the altered parser (no first-wins line) fails the pairs case"
# The altered copy without the same-item exception must fail the pairs1 case.
sed 's/ || f <= repeat || (repeat < g.rcount \&\& (tw_u32)t->off < (tw_u32)base + repeat \* g.rsize)//' ../../core/twhid.c > "$OUT/twhid_noitem.c"
if cmp -s ../../core/twhid.c "$OUT/twhid_noitem.c"; then echo "FAIL the same-item alteration did not apply"; exit 1; fi
gcc -std=c89 -O2 -I../../core -o "$OUT/thidbounds_noitem" thidbounds.c "$OUT/twhid_noitem.c"
if "$OUT/thidbounds_noitem" pairs1 >/dev/null 2>&1; then
    echo "FAIL the altered parser still passes the pairs1 case"; exit 1
fi
echo "PASS the altered parser (no same-item limit) fails the pairs1 case"
# The altered copy without the count-repeat guard must fail the pairs2 case.
sed 's/ || (repeat < g.rcount \&\& (tw_u32)t->off < (tw_u32)base + repeat \* g.rsize)//' ../../core/twhid.c > "$OUT/twhid_norep.c"
if cmp -s ../../core/twhid.c "$OUT/twhid_norep.c"; then echo "FAIL the count-repeat alteration did not apply"; exit 1; fi
gcc -std=c89 -O2 -I../../core -o "$OUT/thidbounds_norep" thidbounds.c "$OUT/twhid_norep.c"
if "$OUT/thidbounds_norep" pairs2 >/dev/null 2>&1; then
    echo "FAIL the altered parser still passes the pairs2 case"; exit 1
fi
echo "PASS the altered parser (no count-repeat guard) fails the pairs2 case"

calib_build -std=c89 -pedantic -Wall -Wextra -O2 -o "$OUT/thidhybrid" \
    thidhybrid.c ../../host/touchhost.c ../../core/twhid.c ../../core/twgest.c ../../core/twcfg.c
"$OUT/thidhybrid"
# A boundary that keeps the epoch must fail the fixture.
sed 's/host->hid.partial\[i\].frame.physical_flags |= TW_CF_CUT;/;/' ../../host/touchhost.c > "$OUT/touchhost_kept.c"
if cmp -s ../../host/touchhost.c "$OUT/touchhost_kept.c"; then
    echo "boundary mutant did not apply"
    exit 1
fi
calib_build -std=c89 -pedantic -Wall -Wextra -O2 -I../../host -o "$OUT/thidhybrid_kept" \
    thidhybrid.c "$OUT/touchhost_kept.c" ../../core/twhid.c ../../core/twgest.c ../../core/twcfg.c
if "$OUT/thidhybrid_kept" > "$OUT/thidhybrid-kept.log" 2>&1; then
    echo "FAIL the boundary mutant passed"
    exit 1
fi

# Force every digitizer to use the same accumulator.
sed 's/partial = \&h->partial\[di\];/partial = \&h->partial[0];/' ../../core/twhid.c > "$OUT/twhid_shared.c"
if cmp -s ../../core/twhid.c "$OUT/twhid_shared.c"; then
    echo "FAIL the shared accumulator alteration did not apply"
    exit 1
fi
calib_build -std=c89 -pedantic -Wall -Wextra -O2 -I../../core -o "$OUT/thidhybrid_shared" \
    thidhybrid.c ../../host/touchhost.c "$OUT/twhid_shared.c" ../../core/twgest.c ../../core/twcfg.c
status=0
"$OUT/thidhybrid_shared" > "$OUT/thidhybrid-shared.log" 2>&1 || status=$?
if [ "$status" -ne 1 ] || ! grep -q 'f.app == TW_APP_TOUCHSCREEN && f.n == 8' "$OUT/thidhybrid-shared.log"; then
    cat "$OUT/thidhybrid-shared.log"
    echo "FAIL the shared accumulator did not fail the interleaved frame check"
    exit 1
fi
echo "PASS the altered parser (shared accumulator) fails the interleaved frame check"

# The core suites of records 0030 to 0032, the I2C HID quirks of record 0031 among them:
# each under the same build root, and any failure fails this step.
ROOT_OUT=$(cd "$OUT/.." && pwd)
for suite in bind vendor apple elants; do
    OUT="$ROOT_OUT/host-t$suite" sh "../../$suite/test/build.sh"
done
OUT="$ROOT_OUT/host-i2cquirk" sh ../../../i2chid/quirks/test/build.sh
echo "PASS the core suites of records 0030 to 0032"

# The collection-step prefixes of record 0030, section 9.
OUT="$(cd "$OUT" && pwd)/tdevid" sh ../../../../wdm/test/tdevid.sh
