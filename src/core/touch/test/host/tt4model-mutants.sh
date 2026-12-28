# SPDX-License-Identifier: GPL-2.0-or-later
set -eu

out=$(CDPATH= cd -- "$1" && pwd)
model=../../../../nt/i2chid/test/qemu/i2c_hid_dev.c
work=$(mktemp -d "$out/t4model.XXXXXX")
# Only the generated headers and altered model live in this directory.
trap 'rm -r -- "$work"' EXIT
trap 'exit 1' HUP INT TERM

# Supply just the QEMU interfaces used by the model. It still parses bytes
# and runs its I2C callbacks, frame property and input handler itself.
for header in qemu/osdep.h hw/i2c/i2c.h hw/core/irq.h hw/core/qdev-properties.h \
              ui/input.h qemu/module.h qapi/error.h qapi/visitor.h \
              qom/object.h system/memory.h system/address-spaces.h; do
    mkdir -p "$work/${header%/*}"
    printf '/* QEMU interface supplied by t4-qemu-stubs.h. */\n' > "$work/$header"
done

build()
{
    TMPDIR="$work" gcc -std=gnu89 -Wall -Wextra -Wno-unused-parameter \
        -Wno-unused-function -Wno-unused-variable -Wno-unused-const-variable \
        -O2 -I"$work" "$@" -o "$work/tt4model" \
        tt4model.c ../../host/touchhost.c ../../core/twhid.c \
        ../../core/twgest.c ../../core/twcfg.c \
        -I../../../calib -I../../../store \
        ../../../calib/calib.c ../../../store/inifmt.c ../../../store/rdchcrc.c
}

build
"$work/tt4model"
tr -d '\r' < "$model" > "$work/original.c"

mutant()
{
    name=$1
    sed -e "$2" "$work/original.c" > "$work/altered.c"
    if cmp -s "$work/original.c" "$work/altered.c"; then
        printf 'mutation did not apply: %s\n' "$name" >&2
        exit 1
    fi
    build '-DT4_MODEL_SOURCE="altered.c"'
    status=0
    "$work/tt4model" > "$work/result" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -q '^T4 protocol check failed' "$work/result"; then
        printf 'mutation did not fail a protocol check: %s\n' "$name" >&2
        cat "$work/result" >&2
        exit 1
    fi
    printf 'caught %s: ' "$name"
    grep '^T4 protocol check failed' "$work/result"
}

mutant 'interrupt output missing' '/qdev_init_gpio_out_named(dev, \&s->irq/d'
mutant 'interrupt stays low' 's/qemu_set_irq(s->irq, s->reset_pending || s->qn != 0);/qemu_set_irq(s->irq, 0);/'
mutant 'empty input looks like reset by default' 's/"empty-poll", I2cHidDev, empty_poll, 1/"empty-poll", I2cHidDev, empty_poll, 0/'
mutant 'zero empty poll ignored' 's/s->empty_poll ? 0xffff : 0/0xffff/'
mutant 'hybrid empty frame drops lifts' 's/!count \&\& s->mt_down_count/!count \&\& s->mt_down_count \&\& slots != 1/'
mutant 'parallel empty frame drops lifts' 's/!count \&\& s->mt_down_count/!count \&\& s->mt_down_count \&\& slots == 1/'
mutant 'empty frame keeps tips down' '/lifts\[i\]\.tip = 0;/d'
mutant 'pen property omitted' "s/if (value\[0\] == 'p'/if (0 \&\& value[0] == 'p'/"
mutant 'absolute pen path omitted' '/if (s->kind == K_MPEN \&\& s->input_mode == 2)/s/K_MPEN/K_MOUSE/'
mutant 'input GET_REPORT omitted' 's/(type == 1 \&\& hid_report_size/(type == 0 \&\& hid_report_size/'
mutant 'advertised output without a report' '/^    if (s->kind == K_KBD) {$/s/s->kind == K_KBD/1/'
mutant 'physical axis bounds changed' 's/0x46, 0xb8, 0x0b/0x46, 0x00, 0x00/'
mutant 'Input Mode 1 rejected' 's/s->wbuf\[9\] <= 2/(s->wbuf[9] == 0 || s->wbuf[9] == 2)/'
mutant 'Input Mode 1 sends all contacts' 's/if (s->input_mode == 1 \&\& count)/if (0 \&\& count)/'
