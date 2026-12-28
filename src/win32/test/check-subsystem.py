# SPDX-License-Identifier: GPL-2.0-or-later
"""Check subsystem versions and reject missing exports from copied floors."""
import contextlib
import io
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch

checker = Path(__file__).resolve().parents[1] / 'check-imports.py'
check = runpy.run_path(str(checker))['check']
header = SimpleNamespace(Magic=0x10b, Subsystem=2, DATA_DIRECTORY=[None] * 13 +
                         [SimpleNamespace(VirtualAddress=0)])
modules = {}
for entry in checker.with_name('rdchcf32.imports').read_text(encoding='ascii').splitlines():
    if not entry or entry.startswith('#'):
        continue
    dll, symbol = entry.split('!', 1)
    modules.setdefault(dll, []).append(SimpleNamespace(name=symbol.encode('ascii'), ordinal=0))
image = SimpleNamespace(FILE_HEADER=SimpleNamespace(Machine=0x14c, Characteristics=2),
                        OPTIONAL_HEADER=header, DIRECTORY_ENTRY_IMPORT=[
                            SimpleNamespace(dll=dll.encode('ascii'), imports=symbols)
                            for dll, symbols in modules.items()])
with patch('pefile.PE', return_value=image), contextlib.redirect_stdout(io.StringIO()):
    for major, minor in ((3, 10), (4, 10), (3, 0)):
        header.MajorSubsystemVersion, header.MinorSubsystemVersion = major, minor
        try:
            check('RDCHCF32.EXE', exact=True)
        except SystemExit as err:
            if (major, minor) == (3, 10) or '3.10' not in str(err):
                raise
        else:
            if (major, minor) != (3, 10):
                raise AssertionError(f'Accepted subsystem version {major}.{minor}')
    header.MajorSubsystemVersion, header.MinorSubsystemVersion = 3, 10
    modules['KERNEL32.DLL'].append(SimpleNamespace(name=b'UnexpectedImport', ordinal=0))
    try:
        check('RDCHCF32.EXE', exact=True)
    except SystemExit as err:
        if 'UnexpectedImport' not in str(err):
            raise
    else:
        raise AssertionError('Accepted an extra import from an allowed DLL')
print('Win32 subsystem and exact imports: 4 checks passed')


if len(sys.argv) > 1:
    cfn, cf32 = (Path(arg).resolve() for arg in sys.argv[1:])
    with TemporaryDirectory(prefix='import-floors-', dir=Path.cwd()) as temp:
        root = Path(temp)
        copied_checker = root / checker.name
        shutil.copyfile(checker, copied_checker)
        for flag, floor, executable in (
            ('--nt31', Path('rdchmon/nt31'), cfn),
            ('--nt351', Path('nt351'), cf32),
        ):
            shutil.copytree(checker.parent / floor, root / floor)
            command = [sys.executable, '-B', str(copied_checker), flag, str(executable)]
            subprocess.run(command, stdout=subprocess.DEVNULL, check=True)

            inventory = root / floor / 'kernel32.exp'
            names = inventory.read_text(encoding='ascii').splitlines()
            names.remove('CreateFileA')
            inventory.write_text('\n'.join(names) + '\n', encoding='ascii')
            result = subprocess.run(command, stdout=subprocess.DEVNULL,
                                    stderr=subprocess.PIPE, text=True)
            expected = f"Imports absent from {floor.name}: ['KERNEL32.DLL!CreateFileA']"
            if result.returncode == 0 or expected not in result.stderr:
                raise AssertionError(f'{flag} did not reject missing CreateFileA: {result.stderr}')
            print(f'{flag} rejected {executable.name} with CreateFileA missing from the floor')
