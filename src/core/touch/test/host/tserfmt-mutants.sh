# SPDX-License-Identifier: GPL-2.0-or-later
# Planted faults in twser.c's older serial formats: each altered copy must build and fail a
# named check of tserfmt.c.
set -e

out=$1
work=$(mktemp -d "$out/serfmt-mutants.XXXXXX")
trap 'rm -f -- "$work/original.c" "$work/mutant.c" "$work/tserfmt" "$work/result"; rmdir -- "$work"' EXIT
trap 'exit 1' HUP INT TERM
tr -d '\r' < ../../core/twser.c > "$work/original.c"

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
    gcc -std=c89 -pedantic -Wall -Wextra -O2 -I../../core \
        -o "$work/tserfmt" tserfmt.c "$work/mutant.c" ../../core/twcfg.c \
        -I../../../calib -I../../../store \
        ../../../calib/calib.c ../../../store/inifmt.c ../../../store/rdchcrc.c
    status=0
    "$work/tserfmt" > "$work/result" 2>&1 || status=$?
    if [ "$status" -eq 1 ] && grep -q '^check failed at line ' "$work/result"; then
        caught=$((caught + 1))
        printf 'caught %s: ' "$name"
        cat "$work/result"
    else
        printf 'mutation did not fail a check: %s (exit %s)\n' "$name" "$status" >&2
        cat "$work/result" >&2
    fi
}

mutant 'a lift names the remembered controller' \
    's/if (t != 1 || before != 1) return 0;/;/'
mutant 'one packet names the remembered controller' \
    's/if (s->n - at < 2 \* len || /if (s->n - at < len || /; s/if (t != 1 || before != 1) return 0;/if (t != 1) return 0;/'
mutant 'two stored fits still pick one' \
    's/if (found != TW_SER_AUTO) return TW_SER_AUTO;/;/'
mutant 'ELO legacy sync bits not checked' \
    -e 's/if (!elo_legacy_ok(p)) return -1;/(void)elo_legacy_ok;/'
mutant 'ELO6B short packet not ended at byte 4' \
    -e 's/if (s->proto == TW_SER_ELO6B \&\& s->n >= 5 \&\& s->buf\[4\]) l = 5;//'
mutant 'ELO6B pressure high bits taken as touch' \
    -e 's/else \*t = (p\[5\] \& 0xF0) ? 2 : p\[5\] != 0;/else *t = p[5] != 0;/'
mutant 'ELO4B reports a lift' -e 's/if (proto == TW_SER_ELO4B) \*t = 1;/if (proto == TW_SER_ELO4B) *t = 0;/'
mutant 'ELO3B touch bit inverted' -e 's/\*t = !(p\[1\] \& 0x80);/*t = (p[1] \& 0x80) != 0;/'
mutant 'PenMount checksum not checked' -e 's/return p\[5\] == (tw_u8)~(total \& 0xFF);/return 1;/'
mutant 'PenMount 6000 lead byte not checked' \
    -e 's/if ((p\[0\] \& 0xBF) != 0x30 || !pm_sum_ok(p)) return -1;/if (!pm_sum_ok(p)) return -1;/' \
    -e 's/case TW_SER_PM6000:   return (b \& 0xBF) == 0x30 ? 6 : 0;/case TW_SER_PM6000:   return 6;/'
mutant 'PenMount 3000 at 10 bits' -e 's/\*x = scale((tw_u32)p\[2\] \* 256 + p\[1\], 11);/*x = scale((tw_u32)p[2] * 256 + p[1], 10);/'
mutant 'PenMount 3000 pointer stays on a lifted slot' -e 's/if (s->ptr > 1 || !s->act\[s->ptr\])/if (s->ptr > 1)/'
mutant 'PenMount 3000 slots kept over the idle lift' -e '/^int tw_ser_idle/,/^}/{/slots_clear(s);/d;}'
mutant 'AUTO tries a legacy ELO format' \
    -e 's/static const tw_u8 candidates\[\] = { TW_SER_ELO, TW_SER_MTOUCH, TW_SER_EGALAX };/static const tw_u8 candidates[] = { TW_SER_ELO, TW_SER_MTOUCH, TW_SER_EGALAX, TW_SER_ELO4B };/'
mutant 'PenMount 3000 rate' -e 's/9600, 9600, 19200, 38400 };/9600, 9600, 19200, 19200 };/'

printf 'caught %s of %s\n' "$caught" "$total"
[ "$caught" -eq "$total" ]
