# SPDX-License-Identifier: GPL-2.0-or-later
"""Prepare the local stage for test machine A. This command only copies and builds host inputs."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zlib

from judge import CASES
from run_calib import BASES, CD, HERE, T3_FILES, digest

ROOT = HERE.parents[2]


def compile_tools(watcom, work):
    compiler = watcom / 'binnt64/wcl386.exe'
    env = dict(os.environ, WATCOM=str(watcom), TEMP=str(work), TMP=str(work), TMPDIR=str(work),
               INCLUDE=f'{watcom / "h"};{watcom / "h/nt"}')
    env['PATH'] = str(compiler.parent) + os.pathsep + env['PATH']
    src = ROOT / 'src'
    core = src / 'core'
    flags = [str(compiler), '-bt=nt', '-q', '-wx', '-we']
    subprocess.run([*flags, '-fe=CALGUEST.EXE', str(HERE / 'calguest.c'),
                    'advapi32.lib', 'user32.lib'], cwd=work, env=env, check=True)
    subprocess.run([*flags, '-fe=FIXTURE.EXE',
                    *('-i=' + str(path) for path in (src / 'include', core / 'calib', core / 'store')),
                    str(HERE / 'fixture.c'), str(core / 'calib/calib.c'),
                    *(str(core / 'store' / name) for name in ('rdchbind.c', 'inifmt.c', 'rdchcrc.c'))],
                   cwd=work, env=env, check=True)
    binding, hex_data = subprocess.check_output([str(work / 'FIXTURE.EXE')], cwd=work, env=env,
                                                text=True).splitlines()
    seal = bytes.fromhex(hex_data)
    if (binding != 'USB_1209_0005_I00_STW0001' or len(seal) != 76 or seal[:4] != b'RDC1' or
            zlib.crc32(seal[:72]) != int.from_bytes(seal[72:], 'little')):
        raise ValueError('unexpected model identity or sealed record from fixture tool')
    return binding, seal


def stage(args):
    dest = args.temp_root / args.stage_name
    if dest.exists():
        raise ValueError(f'{dest} already exists; choose a new --stage-name')
    work = args.temp_root / 'calib-tools'
    work.mkdir(parents=True, exist_ok=True)
    binding, seal = compile_tools(args.watcom, work)
    dest.mkdir()
    package = dest / 'pkg'
    package.mkdir()
    legacy = args.images / 'package/9x/rdctch9x.sys'
    if digest(legacy) != digest(args.images / 'x86-legacy/rdctouch/rdctouch.sys'):
        raise ValueError('9x package does not contain the built x86-legacy image')
    shutil.copyfile(legacy, package / 'RDCTCH9X.SYS')
    sys.path.insert(0, str(ROOT / 'src/wdm'))
    from mktestinf import write_inf
    write_inf(package / 'RDCTCH9X.INF', test=True, legacy=True)
    inf = (package / 'RDCTCH9X.INF').read_text(encoding='ascii')
    if not re.search(r'^%DeviceName% = RDC_Install, USB\\VID_1209&PID_0005\s*$', inf, re.M):
        raise ValueError('guest INF is missing the usb-mtouch test ID')
    shutil.copyfile(args.client, package / 'RDCHCF32.EXE')
    shutil.copyfile(work / 'CALGUEST.EXE', package / 'CALGUEST.EXE')

    fixtures = dest / 'fixtures'
    fixtures.mkdir()
    for case in CASES:
        key = binding.lower() if case == 'case-only' else binding
        payload = seal[:-1] + bytes([seal[-1] ^ 1]) if case == 'damaged' else seal
        extra = '' if case == 'absent' else ' ' + payload.hex()
        (fixtures / (case + '.txt')).write_bytes(f'{case} {key}{extra}\r\n'.encode('ascii'))

    rig = dest / 'rig'
    touch = rig / 'touch9x'
    touch.mkdir(parents=True)
    for name in T3_FILES:
        shutil.copyfile(args.t3 / 'touch9x' / name, touch / name)
    shutil.copytree(args.t3 / 'guests', rig / 'guests',
                    ignore=shutil.ignore_patterns('__pycache__', '*.pyc', '*.bak*', 'qemu_d.flag'))
    for name in ('leg.ps1', 'run_calib.py', 'judge.py', 'test_judge.py', 'CALLEG.BAT', 'README.txt'):
        shutil.copyfile(HERE / name, dest / name)
    manifest = {path.relative_to(dest).as_posix(): digest(path)
                for path in sorted(dest.rglob('*')) if path.is_file()}
    (dest / 'inputs.json').write_text(json.dumps({'sha256': manifest}, indent=2) + '\n', encoding='ascii')

    jobs = []
    for guest, base in BASES.items():
        jobs.append('GUESTQ ' + json.dumps({
            'id': f'winhidcalib-start-{guest}-{args.stage_name}', 'owner': 'winhidcalib', 'machine': 'box3',
            'kind': 'windows', 'priority': 10, 'release_blocking': False, 'max_minutes': 240,
            'command': args.remote_stage.replace('\\', '/').rstrip('/') + '/leg.ps1', 'args': [guest],
            'bases': [base, CD] if guest == '98se' else [base],
        }))
    (dest / 'GUESTJOBS.txt').write_text('\n'.join(jobs) + '\n', encoding='ascii')
    print(f'{dest}: five fixtures, package hashes and two deferred job specs for test machine A')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('images', 'watcom', 't3', 'temp-root'):
        parser.add_argument('--' + option, required=True, type=lambda path: Path(path).resolve())
    parser.add_argument('--client', type=Path, default=ROOT / 'out/win32/RDCHCF32.EXE')
    parser.add_argument('--stage-name', default='calib-stage')
    parser.add_argument('--remote-stage', required=True,
                        help='path to the staged directory on the queue machine')
    args = parser.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_-]*', args.stage_name):
        parser.error('--stage-name must be a simple directory name')
    stage(args)


if __name__ == '__main__':
    main()
