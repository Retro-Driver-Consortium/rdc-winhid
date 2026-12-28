"""Check the shared event layout and tie the C extension model to NASM."""
import os
from pathlib import Path
import re
import struct
import subprocess
import sys

from capcheck import ASM_EQUATE, flip_bit, literal


def mismatches(c_layout, equates):
    errors = []
    for name, expected in c_layout.items():
        asm = int(literal(equates, ASM_EQUATE % name, "platid.inc " + name)[1], 16)
        if asm != expected:
            errors.append("%s: C = 0x%X, asm = 0x%X" % (name, expected, asm))
    return errors


def check_handler(loader):
    def instructions(source):
        lines = (line.partition(";")[0].strip() for line in source.splitlines())
        return [" ".join(line.split()) for line in lines if line]

    code = instructions(loader)

    def expect(block):
        expected = instructions(block)
        start = code.index(expected[0])
        if code[start:start + len(expected)] != expected:
            raise ValueError("winstor.asm differs from the model at " + expected[0])

    # Pin the complete modeled paths, including the registers touched and
    # the ordering of writes. Windows chaining and the other functions
    # remain outside the C model.
    expect("""
ext_load:
mov dword [cs:plat_ext.ext_signature], 0
inc dword [cs:plat_ext.ext_instance]
jnz ext_clear_table
inc dword [cs:plat_ext.ext_instance]
ext_clear_table:
pushf
push ax
push edx
xor edx, edx
call ext_set_table
pop edx
pop ax
popf
ret
ext_set_table:
mov dword [cs:plat_ext.ext_signature], 0
mov [cs:plat_ext.ext_table], edx
mov word [cs:plat_ext.ext_checksum], 0
ext_publish:
push bx
mov ax, (PLAT_QUERY_SIG & 0FFFFh) + (PLAT_QUERY_SIG >> 16)
mov bx, plat_ext + 4
.sum: add ax, [cs:bx]
add bx, 2
cmp bx, plat_ext_end
jb .sum
neg ax
mov [cs:plat_ext.ext_checksum], ax
mov dword [cs:plat_ext.ext_signature], PLAT_QUERY_SIG
pop bx
ret
""")
    expect("""
.n4: cmp al, 08h
jne .n9
mov di, event_ring
jmp short .info
.n9: cmp al, 09h
jne .na
mov di, plat_ext
.info: push cs
pop es
xor ax, ax
iret
.na: cmp al, 0Ah
jne .nb
call ext_set_table
xor ax, ax
iret
.nb: cmp al, 0Bh
jne .unknown
""")
    expect("""
.unknown:
mov ax, 0FFFFh
iret
""")
    expect("""
.now30: cmp ah, [cs:mplex]
je .ours
cmp ax, 1605h
je .winstart
cmp ax, 1606h
je .winexit
jmp far [cs:old2f]
""")
    expect("""
.winstart:
test dx, 1
jnz .chain
call ext_clear_table
pushf
call far [cs:old2f]
""")
    expect("""
.winexit:
test dx, 1
jnz .chain
call ext_clear_table
cmp byte [cs:handover], 0
je .chain
""")
    expect("""
call ext_load
mov al, 2Fh
mov di, old2f
mov dx, int2f
call hook
""")


def check_extension(out, loader_path, equates, platform):
    loader = loader_path.read_text(encoding="ascii")
    check_handler(loader)
    listing = out / "winstor-ring.lst"
    image = out / "winstor-ring.bin"
    nasm = Path(os.environ["NASM"]) / "nasm.exe"
    subprocess.run([str(nasm), "-w+error", "-f", "bin", "-DPKG_PLAT", "-I", str(loader_path.parent) + os.sep,
                    "-I", str(platform / "src" / "host" / "9x" / "inc") + os.sep,
                    "-l", str(listing), "-o", str(image), str(loader_path)],
                   cwd=out, check=True)
    asm_listing = listing.read_text(encoding="ascii")
    symbol = r"^\s*\d+ ([0-9A-F]+)\s+\S+\s+\.%s\s+[dw]+\b"
    fields = {"ext_signature": 0, "ext_version": 4, "ext_size": 6,
              "ext_instance": 8, "ext_table": 12, "ext_checksum": 16}
    offsets = {name: int(literal(asm_listing, symbol % name, name)[1], 16) for name in fields}
    base = offsets["ext_signature"]
    if any(offsets[name] - base != offset for name, offset in fields.items()):
        raise ValueError("assembled extension offsets differ from the model")
    if image.read_bytes()[base:base + 32] != struct.pack("<IHHIIH14x", 0, 1, 32, 0, 0, 0):
        raise ValueError("assembled extension defaults differ from the model")
    if int(literal(equates, ASM_EQUATE % "PLAT_QUERY_SIG", "extension signature")[1], 16) != 0x50434452:
        raise ValueError("extension signature differs from the model")
    print("Extension check: assembled layout, publish order, load and INT 2Fh paths match the C model")
    return loader


def main():
    root = Path(__file__).resolve().parents[3]
    platform = Path(os.environ.get("PLATFORMDIR") or root.parent / "plat-dev")
    eq_file = platform / "src" / "host" / "9x" / "inc" / "platid.inc"
    loader_file = platform / "src" / "host" / "9x" / "dos" / "winstor.asm"
    try:
        test = Path(sys.argv[1]).resolve()
        probe = subprocess.check_output([str(test), "--layout"], encoding="ascii")
        c_layout = {name: int(value) for name, value in (line.split() for line in probe.splitlines())}
        equates = eq_file.read_text(encoding="ascii")
        errors = mismatches(c_layout, equates)
        if errors:
            raise ValueError("\n".join(errors))
        print("Ring layout check: %d C and asm values match" % len(c_layout))
        loader = check_extension(test.parent, loader_file, equates, platform)
        if "--self-test" in sys.argv[2:]:
            for name in ("WR_HEAD", "WRE_KEY", "WIN_RING_HEADER"):
                mutated = flip_bit(equates, ASM_EQUATE % name, name)
                if not mismatches(c_layout, mutated):
                    raise ValueError("%s mutation escaped" % name)
            print("Ring layout check: 3/3 mutations caught")
            checksum = "mov [cs:plat_ext.ext_checksum], ax"
            signature = "mov dword [cs:plat_ext.ext_signature], PLAT_QUERY_SIG"
            mutations = (("pop bx\n        ret", "pop ax\n        ret"),
                         ("inc dword [cs:plat_ext.ext_instance]", "dec dword [cs:plat_ext.ext_instance]"),
                         ("mov di, plat_ext", "mov di, event_ring"),
                         (checksum + "\n        " + signature, signature + "\n        " + checksum),
                         ("call ext_clear_table\n        cmp byte [cs:handover], 0",
                          "nop\n        cmp byte [cs:handover], 0"))
            for old, new in mutations:
                if old not in loader:
                    raise ValueError("extension mutation anchor missing: " + old)
                try:
                    check_handler(loader.replace(old, new))
                except ValueError:
                    continue
                raise ValueError("extension mutation escaped: " + old)
            print("Extension check: %d/%d mutations caught" % (len(mutations), len(mutations)))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print("Ring layout check: %s" % error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
