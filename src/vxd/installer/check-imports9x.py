# SPDX-License-Identifier: GPL-2.0-or-later
"""Import check of the 95 and 98-me SETUP.EXE (record 0033 section 11).

    python check-imports9x.py [--allow LIST] IMAGE...

Each image must be an x86 Win32 GUI executable with PE subsystem version
3.10 and no delay-load imports, importing by name only and only from
KERNEL32, USER32, GDI32, ADVAPI32 and VERSION, each name a row of the allow list
(s9x-imports.allow beside this script). The allow list holds only names
Windows 95 retail (4.00.950) exports; its header says where that was read.
Prints every import, then a count; any failure exits non-zero.

OLE32 and SHELL32 (the Start menu items) are loaded at run time with
LoadLibraryA and GetProcAddress, never imported: their rows carry the word
"runtime", an import from either module fails the check, and an image
naming one of the two DLLs must hold at least one of its runtime names.
The check prints the runtime names it finds in the image as text.
A KERNEL32 row may carry the word too: a name NT 3.1 does not export, looked
up in the loaded KERNEL32.DLL. An import of it fails the check.

Subsystem 3.10 rather than 4.0: Windows 95 runs either, and with 3.10 the
NT 3.1 loader starts the image too, so that NT is refused by Setup's own
message naming the right folder (record 0033 section 3.2) rather than by
the loader.
"""
import sys
from pathlib import Path

import pefile

MODULES = {'KERNEL32.DLL', 'USER32.DLL', 'GDI32.DLL', 'ADVAPI32.DLL', 'VERSION.DLL'}
# Loaded at run time only: SHELL32's names are missing on NT 3.1 and 3.5
# and OLE32 is not there at all, so an import would stop the NT 3.1
# loader before Setup could say which folder to run.
RUNTIME_MODULES = {'OLE32.DLL', 'SHELL32.DLL'}


def read_allow(path):
    rows = set()
    runtime = set()
    for number, line in enumerate(path.read_text(encoding='ascii').splitlines(), 1):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        words = line.split()
        word = words[0]
        module, bang, name = word.partition('!')
        if not bang or not name or module.upper() != module:
            raise SystemExit(f'{path.name}:{number}: not MODULE!NAME: {line}')
        late = words[1:] == ['runtime']
        if words[1:] and not late:
            raise SystemExit(f'{path.name}:{number}: unknown words: {line}')
        if (module in RUNTIME_MODULES) != late and not (late and module == 'KERNEL32.DLL') \
                or (module not in MODULES and not late):
            raise SystemExit(f'{path.name}:{number}: module not allowed here: {module}')
        if word in rows or word in runtime:
            raise SystemExit(f'{path.name}:{number}: row given twice: {word}')
        (runtime if late else rows).add(word)
    if not rows:
        raise SystemExit(f'{path.name}: no rows')
    return rows, runtime


def ascii_strings(data):
    """NUL-terminated printable runs, as GetProcAddress and LoadLibraryA
    take their names."""
    found = set()
    start = None
    for i, b in enumerate(data):
        if 0x20 <= b < 0x7f:
            if start is None:
                start = i
        else:
            if start is not None and b == 0 and i - start >= 4:
                found.add(data[start:i].decode('ascii'))
            start = None
    return found


def check(path, allowed, runtime):
    image = pefile.PE(str(path))
    opt = image.OPTIONAL_HEADER
    if (image.FILE_HEADER.Machine != 0x14c or opt.Magic != 0x10b or
            image.FILE_HEADER.Characteristics & 0x2000):
        raise SystemExit(f'{path}: not an x86 Win32 executable')
    if opt.Subsystem != 2:
        raise SystemExit(f'{path}: not a Win32 GUI image (subsystem {opt.Subsystem})')
    if (opt.MajorSubsystemVersion, opt.MinorSubsystemVersion) != (3, 10):
        raise SystemExit(f'{path}: subsystem version '
                         f'{opt.MajorSubsystemVersion}.{opt.MinorSubsystemVersion}, '
                         'expected 3.10')
    if opt.DATA_DIRECTORY[13].VirtualAddress:
        raise SystemExit(f'{path}: unexpected delay-import directory')
    found = []
    for module in getattr(image, 'DIRECTORY_ENTRY_IMPORT', ()):
        dll = module.dll.decode('ascii').upper()
        for entry in module.imports:
            if not entry.name:
                # Windows 95's KERNEL32 refuses imports by ordinal.
                found.append((dll, f'#{entry.ordinal}'))
            else:
                found.append((dll, entry.name.decode('ascii')))
    if not found:
        raise SystemExit(f'{path}: no imports read')
    bad = []
    for dll, name in found:
        row = f'{dll}!{name}'
        print(row)
        if dll not in MODULES or row not in allowed:
            bad.append(row)
    if bad:
        raise SystemExit(f'{path}: imports not on the allow list: {sorted(bad)}')
    names = ascii_strings(bytes(image.__data__))
    text = {s.upper() for s in names}
    for dll in sorted(RUNTIME_MODULES | {'KERNEL32.DLL'}):
        late = sorted(r for r in runtime if r.partition('!')[0] == dll and
                      r.partition('!')[2] in names)
        for row in late:
            print(f'{row} (run time)')
        if dll in RUNTIME_MODULES and dll in text and not late:
            raise SystemExit(f'{path}: names {dll} but none of its runtime rows')
    print(f'{path} import check: {len({d for d, _ in found})} modules, '
          f'{len(found)} imports')


def main(argv):
    allow = Path(__file__).resolve().parent / 's9x-imports.allow'
    images = []
    i = 0
    while i < len(argv):
        if argv[i] == '--allow' and i + 1 < len(argv):
            allow = Path(argv[i + 1])
            i += 2
        else:
            images.append(Path(argv[i]))
            i += 1
    if not images:
        raise SystemExit(__doc__)
    allowed, runtime = read_allow(allow)
    for image in images:
        check(image, allowed, runtime)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
