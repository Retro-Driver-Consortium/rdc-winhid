# SPDX-License-Identifier: GPL-2.0-or-later
import argparse
from pathlib import Path

import pefile

ALLOWED = {'KERNEL32.DLL', 'USER32.DLL', 'GDI32.DLL', 'COMDLG32.DLL', 'ADVAPI32.DLL'}


def read_inventory(inventory):
    try:
        return {
            line for line in inventory.read_text(encoding='ascii').splitlines()
            if line and not line.startswith('#')
        }
    except OSError as error:
        raise SystemExit(str(error)) from error


def check(path, nt31=False, win95=False, client=False, nt351=False, *,
          exact=False, baseline=None):
    image = pefile.PE(path)
    if (image.FILE_HEADER.Machine != 0x14c or
            image.OPTIONAL_HEADER.Magic != 0x10b or
            image.OPTIONAL_HEADER.Subsystem != 2 or
            image.FILE_HEADER.Characteristics & 0x2000):
        raise SystemExit('Expected an x86 Win32 GUI executable')
    version = (4, 0) if win95 and not client else (3, 10)
    if (image.OPTIONAL_HEADER.MajorSubsystemVersion,
            image.OPTIONAL_HEADER.MinorSubsystemVersion) != version:
        raise SystemExit(f'Expected Win32 subsystem version {version[0]}.{version[1]}')
    if image.OPTIONAL_HEADER.DATA_DIRECTORY[13].VirtualAddress:
        raise SystemExit('Unexpected delay-import directory')
    imports = getattr(image, 'DIRECTORY_ENTRY_IMPORT', ())
    found = set()
    floor_root = Path(__file__).resolve().parent / 'rdchmon' / 'nt31'
    if nt351:
        floor_root = floor_root.parent.parent / 'nt351'
    check_floor = nt31 or nt351
    if win95:
        win95_allowed = read_inventory(
            floor_root.parent.parent / 'rdchcf32-win95.imports' if client
            else floor_root.with_name('win95.imports'))
    missing = []
    symbols = set()
    count = 0
    for module in imports:
        name = module.dll.decode('ascii').upper()
        found.add(name)
        exports = floor_root / (name[:-4].lower() + '.exp')
        floor = (set(exports.read_text(encoding='ascii').split())
                 if check_floor and exports.is_file() else set())
        for symbol in module.imports:
            entry = symbol.name.decode('ascii') if symbol.name else f'#{symbol.ordinal}'
            symbols.add(f'{name}!{entry}')
            print(f'{name}!{entry}')
            if check_floor and entry not in floor:
                missing.append(f'{name}!{entry}')
            count += 1
    if not found or found - ALLOWED:
        raise SystemExit(f'Unexpected static import modules: {sorted(found - ALLOWED)}')
    if win95 and symbols != win95_allowed:
        raise SystemExit(f'Windows 95 floor import mismatch. '
                         f'Unexpected {sorted(symbols - win95_allowed)}. '
                         f'Missing {sorted(win95_allowed - symbols)}.')
    if missing:
        raise SystemExit(f'Imports absent from {floor_root.name}: {sorted(missing)}')
    if exact:
        allowed = read_inventory(
            Path(__file__).with_name(Path(path).stem.lower() + '.imports'))
        if symbols != allowed:
            raise SystemExit(f'{Path(path).stem} import mismatch. '
                             f'Unexpected {sorted(symbols - allowed)}. '
                             f'Missing {sorted(allowed - symbols)}.')
    if baseline is not None and symbols != import_set(pefile.PE(baseline)):
        raise SystemExit(f'{Path(path).stem} static imports differ from the baseline image')
    print(f'{Path(path).stem} import check: {len(found)} modules, {count} imports')


def import_set(image):
    return {
        module.dll.decode('ascii').upper() + '!' +
        (entry.name.decode('ascii') if entry.name else f'#{entry.ordinal}')
        for module in getattr(image, 'DIRECTORY_ENTRY_IMPORT', ())
        for entry in module.imports
    }


def check_cpl(path):
    image = pefile.PE(path)
    if (image.FILE_HEADER.Machine != 0x14c or
            image.OPTIONAL_HEADER.Magic != 0x10b or
            image.OPTIONAL_HEADER.AddressOfEntryPoint or
            image.OPTIONAL_HEADER.DATA_DIRECTORY[13].VirtualAddress or
            not image.FILE_HEADER.Characteristics & 0x2000):
        raise SystemExit('Expected an x86 Control Panel DLL without an entry point')
    if (image.OPTIONAL_HEADER.Subsystem != 2 or
            (image.OPTIONAL_HEADER.MajorSubsystemVersion,
             image.OPTIONAL_HEADER.MinorSubsystemVersion) != (3, 10)):
        raise SystemExit('Expected Win32 GUI subsystem version 3.10')
    exports = getattr(image, 'DIRECTORY_ENTRY_EXPORT', None)
    if exports is None or [entry.name for entry in exports.symbols] != [b'CPlApplet']:
        raise SystemExit('Expected the CPlApplet export')
    floor = Path(__file__).resolve().parent / 'rdchmon' / 'nt31'
    for module in image.DIRECTORY_ENTRY_IMPORT:
        name = module.dll.decode('ascii').lower()
        if name not in ('kernel32.dll', 'user32.dll', 'advapi32.dll'):
            raise SystemExit(f'Unexpected Control Panel import module {name}')
        allowed = set((floor / (name[:-4] + '.exp')).read_text(encoding='ascii').split())
        for symbol in module.imports:
            if symbol.name is None or symbol.name.decode('ascii') not in allowed:
                raise SystemExit(f'Unexpected Control Panel import {name}!{symbol.name}')
    print('RDCHID.CPL import and export check passed')


def check_store(path):
    root = Path(__file__).resolve().parent
    allowed = {
        line for line in (root / 'store' / 'imports.allow').read_text(
            encoding='ascii').splitlines() if line and not line.startswith('#')
    }
    image = pefile.PE(path)
    if (image.FILE_HEADER.Machine != 0x14c or
            image.OPTIONAL_HEADER.Magic != 0x10b or
            not image.FILE_HEADER.Characteristics & 0x2000 or
            image.OPTIONAL_HEADER.AddressOfEntryPoint or
            image.OPTIONAL_HEADER.DATA_DIRECTORY[13].VirtualAddress):
        raise SystemExit('Expected an x86 import-check DLL without an entry point')
    actual = import_set(image)
    if not actual or actual != allowed:
        raise SystemExit(f'Store import mismatch. Unexpected {sorted(actual - allowed)}. '
                         f'Missing {sorted(allowed - actual)}.')
    for module in {name.split('!')[0] for name in actual}:
        exports = root / 'rdchmon' / 'nt31' / (module[:-4].lower() + '.exp')
        floor = set(exports.read_text(encoding='ascii').split())
        missing = {symbol for dll, symbol in (name.split('!') for name in actual)
                   if dll == module and symbol not in floor}
        if missing:
            raise SystemExit(f'{module} imports absent from NT 3.1: {sorted(missing)}')
    print(f'Win32 store import check: {len(actual)} imports')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--store', action='store_true')
    parser.add_argument('--cpl', action='store_true')
    floor = parser.add_mutually_exclusive_group()
    floor.add_argument('--nt31', action='store_true')
    floor.add_argument('--nt351', action='store_true')
    floor.add_argument('--win95', action='store_true')
    floor.add_argument('--win95-client', action='store_true')
    parser.add_argument('--exact', action='store_true')
    parser.add_argument('--same-as', metavar='BASELINE')
    parser.add_argument('image')
    args = parser.parse_args()
    if args.store or args.cpl:
        if ((args.store and args.cpl) or args.nt31 or args.nt351 or args.win95 or
                args.win95_client or args.exact or args.same_as):
            parser.error('--store and --cpl cannot be combined with other checks')
        if args.store:
            check_store(args.image)
        else:
            check_cpl(args.image)
    else:
        check(args.image, nt31=args.nt31, nt351=args.nt351,
              win95=args.win95 or args.win95_client, client=args.win95_client,
              exact=args.exact or args.same_as is not None,
              baseline=args.same_as)
