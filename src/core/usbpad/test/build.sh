#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host test of src/core/usbpad: sh build.sh (WSL or Linux, gcc).
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../out/host/usbpad}
mkdir -p "$OUT"

# build OUTFILE UPAD.C
build()
{
    gcc -std=gnu89 -O1 -Wall -Wno-unknown-pragmas -DUSB_HARNESS -DRDC_WDM_PINCH -I. -I.. -I../../../nt \
        -I../../../include -I../../hid -I../../hid/nt -I../../engine/nt \
        -o "$1" tupad.c "$2" ../../engine/nt/ptp.c ../../hid/nt/hidparse.c ../../hid/hidwalk.c \
        ../../hid/hidkeyboard.c
}

build "$OUT/tupad" ../upad.c
"$OUT/tupad"

# Altered copies of upad.c: each must build and fail.
n=0
alter()
{
    n=$((n + 1))
    sed "$1" ../upad.c > "$OUT/upad_alt.c"
    if cmp -s ../upad.c "$OUT/upad_alt.c"; then echo "FAIL alteration $n did not apply: $1"; exit 1; fi
    build "$OUT/tupad_alt" "$OUT/upad_alt.c"
    if "$OUT/tupad_alt" > "$OUT/alt$n.log" 2>&1; then echo "FAIL alteration $n passed: $1"; exit 1; fi
}
alter 's/!p->Layout.ModeValid) {/0) {/'
alter 's/if (p->Plain \&\& !p->HaveMouse) return -1;/;/'
alter 's/case 0x00010002:/case 0x00010001: case 0x00010002:/'
alter 's/if (!p->Mouse.UsesIds) MouseReport(p, Rep, Len);/if (0) ;/'
alter 's/p->Mouse.Kind == HID_PTR_MOUSE \&\& p->Mouse.X.Relative \&\&/p->Mouse.Kind == HID_PTR_MOUSE \&\& 0 \&\&/'
alter 's/if (!p->Gestures) {/if (0) {/'
alter 's/UCHAR b = (UCHAR)(p->EngineButtons | p->MouseButtons);/UCHAR b = p->EngineButtons;/'
alter 's/if (e == NULL || e->Keyboard || e->Buttons != b)/if (e == NULL || e->Keyboard)/'
alter 's/if (p->Count == UPAD_QUEUE) Drop(p);/if (p->Count == UPAD_QUEUE) p->Count--;/'
alter 's/if (e->Dx || e->Dy || e->Wheel || e->Pan) return 8;/;/'
alter 's/if (held) Append(p, 0, 0);/;/'
alter 's/if (!p->Pinch) return FALSE;/return FALSE;/'
alter 's/if (down != p->Ctrl) {/{/'
alter 's/if (p->Pinch) UsbMemCpy(Out + sizeof(MouseDesc)/if (0) UsbMemCpy(Out + sizeof(MouseDesc)/'
alter 's/if (down \&\& !p->Ctrl \&\& p->Zoom != NULL) return TRUE;/;/'
alter 's/if (p->Zoom != NULL \&\& p->Zoom(p->ZoomContext, Detents)) return;/if (p->Zoom != NULL) { p->Zoom(p->ZoomContext, Detents); return; }/'
alter 's/        Append(p, 1, 1);/        ;/'
alter 's/if (Keys(It) \&\&/if (0 \&\& Keys(It) \&\&/'
alter 's/if (It->Main != 8 || (It->Flags \& 1)) return;/if (It->Main != 8) return;/'
alter 's/\*other |= UPAD_OTHER_KEYBOARD;/;/'
alter 's/page >= 0x0100 \&\&/page >= 0x000C \&\&/'
alter 's/page >= 0x0100 \&\&/page >= 0xFF00 \&\&/'
alter 's/ \&\& page != 0xF1D0//'
alter 's/e->Buttons == p->SentButtons || !InGap(p))/1)/'
alter 's/if (p->Gap \&\& (p->Count ? .*return 1;/;/'
alter 's/if (p->Gap \&\& (p->Count ? .*return 1;/if (upad_owed(p)) return 1;/'
alter 's/if (p->Nudge == 1 \&\& .*/;/'
alter 's/if (p->Nudge \&\& p->Count == 0 \&\& !InGap(p)) {/if (0) {/'
alter 's/if (p->Nudge \&\& p->Count == 0 \&\& !InGap(p)) {/if (p->Nudge \&\& p->Count == 0) {/'
alter 's/p->Nudge ? 1 : -1/1/'
alter 's/            p->Nudge = 0; .*/            ;/'
alter 's/return p->Gap \&\& OsTimeMs/return OsTimeMs/'
alter 's/ || type == p->PadType) return;/) return;/'
alter 's/    if (p->EngineButtons) EngineOut(.*/    ;/'
echo "PASS $n altered copies of upad.c each failed"
