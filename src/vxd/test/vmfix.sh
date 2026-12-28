#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Record 0039: the host cases of the VMOUSE cancel hook, and planted faults
# that they must catch. The assembled entry needs nasm and a 32-bit gcc.
set -eu
CDPATH= cd "$(dirname "$0")/../../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

c_test()
{
    gcc -std=c99 -Wall -Wextra -Werror -D__cdecl= -no-pie -Isrc/include ${NOUNUSED:-} \
        -o "$work/t" "$1/test/tvmfix.c"
}

asm_test()
{
    nasm -f elf32 -DVMFIX_TEST -o "$work/a.o" "$1/vmfix.asm" 2> "$work/nasm.log" ||
        { cat "$work/nasm.log"; return 1; }
    set -- $(for s in vmfix_entry vmfix_probe vmfix_hook vmfix_unhook vmfix_filter vmfix_ret \
        test_cli test_service; do echo --redefine-sym "_$s=$s"; done)
    objcopy "$@" --globalize-symbol vmfix_next "$work/a.o"
    gcc -m32 -std=gnu99 -Wall -Wextra -Werror -no-pie -o "$work/u" src/vxd/test/tvmfixasm.c "$work/a.o"
}

c_test "$PWD/src/vxd"
"$work/t"
asm_test src/vxd
"$work/u"

# Planted faults: each must build and then fail.
mutant()
{
    name=$1; file=$2; expr=$3
    rm -rf "$work/m"; mkdir -p "$work/m/test"
    cp src/vxd/vmfix.c src/vxd/vmfix.h src/vxd/vmfix.asm "$work/m/"
    cp src/vxd/test/tvmfix.c "$work/m/test/"
    sed -i "$expr" "$work/m/$file"
    if cmp -s "src/vxd/$file" "$work/m/$file"; then echo "FAIL $name: nothing altered"; exit 1; fi
    if [ "$file" = vmfix.asm ]; then
        asm_test "$work/m" || { echo "FAIL $name: does not build"; exit 1; }
        run=$work/u
    else
        NOUNUSED=-Wno-unused-parameter c_test "$work/m" || { echo "FAIL $name: does not build"; exit 1; }
        run=$work/t
    fi
    if "$run" > "$work/$name.log" 2>&1; then echo "FAIL $name: not caught"; exit 1; fi
    # by a check, not by a crash
    grep -q '^FAIL ' "$work/$name.log" || { echo "FAIL $name: no check failed"; exit 1; }
    echo "PASS altered vmfix ($name)"
}

mutant no-run-mark vmfix.c 's/!(node\[2\] \& NODE_RUN) \&\& //'
mutant no-data vmfix.c 's/ \&\& node\[1\] == data//'
mutant no-procedure vmfix.c 's/ \&\& node\[0\] >= vmfix_low \&\& node\[0\] <= vmfix_high//'
mutant no-third vmfix.c 's/site->low -= VMFIX_THIRD;/;/'
mutant any-caller vmfix.c 's/ || ret != vmfix_ret//'
mutant two-routines vmfix.c 's/if (found != 1) return 0;/if (!found) return 0;/'
mutant on-95 vmfix.c 's/version < 0x40A/version < 0x400/'
mutant late-state vmfix.c 's/^    vmfix_ret = (rdch_u32)(unsigned long)(code + site.ret);/    (void)0;/'
mutant state-after-hook vmfix.c 's/^    vmfix_ret = (rdch_u32)(unsigned long)(code + site.ret);/    (void)0;/; s/^    return VMFIX_ON;/    vmfix_ret = (rdch_u32)(unsigned long)(code + site.ret);\n    return VMFIX_ON;/'
mutant late-bounds vmfix.c 's/^    vmfix_high = site.high;/    (void)0;/; s/^    return VMFIX_ON;/    vmfix_high = site.high;\n    return VMFIX_ON;/'
mutant asm-no-header vmfix.asm '0,/^        jmp dword \[vmfix_next\]/s//        nop/'
mutant no-slot-check vmfix.c 's/if (site.slot \&\& /if (0 \&\& site.slot \&\& /'
mutant no-trial vmfix.c 's/if (!vmfix_probe()) return VMFIX_NO_LAYOUT;/;/'
mutant asm-interrupts vmfix.asm 's/^        INTSOFF                         ; to.*$//'
mutant asm-any-caller vmfix.asm 's/^        jne .other\r\?$//'
mutant asm-keeps-handle vmfix.asm 's/^        mov esi, eax\r\?$//'
mutant asm-probe-proc vmfix.asm 's/^        cmp dword \[esi\], probe_event/        cmp esi, esi/'
mutant asm-probe-mark vmfix.asm 's/^        jz .done  .*VMM has not marked it/        nop/'
mutant any-absolute vmfix.c 's/at >= 5 \&\& p\[-5\] == 0xBE/at >= 5/'
mutant short-form-only vmfix.c 's/if (at < 26 /if (1 || at < 26 /'
echo "PASS vmfix"
