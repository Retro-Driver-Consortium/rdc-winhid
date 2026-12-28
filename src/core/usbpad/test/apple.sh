#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host test of the Apple family of src/core/usbpad over the whole path: sh apple.sh.
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../out/host/usbpad-apple}
mkdir -p "$OUT"
FLAGS="-std=gnu89 -Wall -Wno-unknown-pragmas -DUSB_HARNESS -DRDC_WDM_PINCH -I. -I.. -I../../../nt \
    -I../../../include -I../../hid -I../../hid/nt -I../../engine/nt -I../../touch/apple"
REST="tuapple.c ../upad.c ../../touch/apple/tapple.c ../../engine/nt/ptp.c ../../hid/nt/hidparse.c \
    ../../hid/hidwalk.c ../../hid/hidkeyboard.c"

# build OUTFILE UAPPLE.C
build()
{
    gcc $FLAGS -O1 -o "$1" "$2" $REST
}

build "$OUT/tuapple" ../uapple.c
"$OUT/tuapple"

# The same under the sanitizers, where the compiler has them.
if echo 'int main(void){return 0;}' | gcc -x c -fsanitize=address,undefined -o "$OUT/sancheck" - 2>/dev/null; then
    gcc $FLAGS -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$OUT/tuapple_san" ../uapple.c $REST
    "$OUT/tuapple_san" > "$OUT/san.log" 2>&1 || { cat "$OUT/san.log"; echo "FAIL under the sanitizers"; exit 1; }
    echo "PASS under the sanitizers"
fi

# Altered copies of uapple.c: each must build and fail.
n=0
alter()
{
    n=$((n + 1))
    sed "$1" ../uapple.c > "$OUT/uapple_alt.c"
    if cmp -s ../uapple.c "$OUT/uapple_alt.c"; then echo "FAIL alteration $n did not apply: $1"; exit 1; fi
    sed -i 's#"\.\./touch/apple/tapple\.h"#"tapple.h"#' "$OUT/uapple_alt.c"
    build "$OUT/tuapple_alt" "$OUT/uapple_alt.c"
    if "$OUT/tuapple_alt" > "$OUT/alt$n.log" 2>&1; then echo "FAIL alteration $n passed: $1"; exit 1; fi
}
alter 's/ta_match_interface(cls, protocol) \&\&/cls == 3 \&\&/'
alter 's/int on = op == UFAM_START \&\& a->Gestures;/int on = a->Gestures;/'
alter 's/int on = op == UFAM_START \&\& a->Gestures;/int on = op == UFAM_START;/'
alter 's/Setup(\&c, (UCHAR)(op == UFAM_STOP ? UFAM_SF_OPTIONAL : 0), s, data);/Setup(\&c, 0, s, data);/'
alter 's/UFAM_SF_STALL_OK | UFAM_SF_OWN_IFACE/UFAM_SF_OWN_IFACE/'
alter 's/UFAM_SF_STALL_OK | UFAM_SF_OWN_IFACE/UFAM_SF_STALL_OK/'
alter 's/a->Touch\[i\].Id = f->t\[i\].id;/a->Touch[i].Id = 0;/'
alter 's/PtpFrame(\&p->Ptp, a->Touch, f->n, f->buttons);/PtpFrame(\&p->Ptp, a->Touch, f->n, 0);/'
alter 's/if (MouseReport(p, a->cfg == NULL, rep, len)) return;/;/'
alter 's/        rep++;/        ;/'
alter 's/if (rep\[0\] > MOUSE_BTNS) return 0;/;/'
alter 's/} else if (mt2 || len < 3 || len > 4) {/} else if (mt2 || len < 3) {/'
alter 's/} else if (mt2 || len < 3 || len > 4) {/} else if (len < 3 || len > 4) {/'
alter 's/(mt2 ? 4u : 5u)/4u/'
alter 's/} else if (op != UFAM_STOP) {/} else if (1) {/'
alter 's/if (ta_bcm_mode_write(a->cfg, a->Saved, a->SavedLen, on, \&c) != 1) return -1;/if (ta_bcm_mode_write(a->cfg, a->Saved, a->SavedLen, on, \&c) != 1) return 0;/'
alter 's/if (MouseReport(p, a->cfg == NULL, rep, len)) return;/if (MouseReport(p, a->cfg == NULL, rep, len) || !a->Gestures) return;/'
alter 's/for (i = 0; i < n; i++) Frame(p, a, \&a->Frame\[i\]);/;/'
alter 's/if (p->MouseLen) return upad_family_report(p, rep, len);/;/'
alter 's/    upad_mouse(p, 0, 0, 0);/    ;/'
echo "PASS $n altered copies of uapple.c each failed"
