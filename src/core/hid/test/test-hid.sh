#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
hid=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
src=$(CDPATH= cd -- "$hid/../.." && pwd)
out=${1:?Usage: sh test-hid.sh scratch-output-directory}
platform=${PLATFORMDIR:?Set PLATFORMDIR to the pinned platform checkout}/src
mkdir -p "$out"
export TMPDIR="$(CDPATH= cd -- "$out" && pwd)"

"${CC:-gcc}" -m32 -std=c89 -pedantic -Wall -Wextra -Werror \
    -I "$src/include" -I "$hid" "$hid/test/thid_layout.c" -o "$out/layout-portable"
"${CC:-gcc}" -m32 -std=gnu99 -DUSB_HARNESS -DPLAT_HIDI_TOUCH -D__cdecl= \
    -include usbinput.h -I "$src/include" -I "$hid" -I "$src/nt" \
    -I "$platform/host/nt" -I "$platform/common/winusbnt" \
    "$hid/test/thid_layout.c" -o "$out/layout-nt"
"$out/layout-portable" > "$out/layout-portable.txt"
"$out/layout-nt" > "$out/layout-nt.txt"
diff -u "$out/layout-nt.txt" "$out/layout-portable.txt"
printf '%s\n' 'Portable and NT HID layouts and constants match'

"${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror \
    -I "$src/include" -I "$hid" "$hid/test/tkbd_ring.c" \
    "$hid/hidkeyboard.c" "$hid/hidwalk.c" -o "$out/tkbd_ring"
"$out/tkbd_ring"
"${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror \
    -I "$src/include" -I "$hid" "$hid/test/thid_walk_bounds.c" \
    "$hid/hidwalk.c" -o "$out/thid_walk_bounds"
"$out/thid_walk_bounds"
"${CC:-gcc}" -std=c89 -pedantic -Wall -Wextra -Werror \
    -I "$src/include" -I "$hid" "$hid/test/tkbd_batch.c" \
    "$hid/hidwalk.c" -o "$out/tkbd_batch"
"$out/tkbd_batch"
sh "$hid/test/test-hold.sh" "$out/hold"
"${CC:-gcc}" -std=c89 -Wall -Wextra -Werror -I "$src/include" -I "$hid" "$hid/test/tkbdmerge.c" "$hid/kbdmerge.c" -o "$out/tkbdmerge" && "$out/tkbdmerge"
