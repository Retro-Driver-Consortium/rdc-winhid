# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the NT 4.0 observer and stage queue inputs without submitting."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
BASE = 'nt40-std-pic.img'
OWNER = 'winhidcalib2'
PAYLOAD = ('readme.txt', 'SETTINGS.TXT', 'nt3-4/SETUP.EXE', 'nt3-4/RDCHMON.EXE',
           'tools/RDCHCF32.EXE', 'nt3-4/RDCHID.CPL', 'nt3-4/RDCPS2.SYS',
           'nt3-4/RDCSMB.SYS', 'nt3-4/RDCHIDI.SYS')
SOURCES = ('run_setup.py', 'stage.py', 'judge.py', 'test_judge.py', 'leg.ps1',
           'E0SETUP4.CMD', 'README.md')
IGNORE = shutil.ignore_patterns('__pycache__', '*.pyc', '*.bak*')


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def verify_package(package):
    rows = {}
    for line in (package / 'SHA256.TXT').read_text(encoding='ascii').splitlines():
        match = re.fullmatch(r'([0-9a-fA-F]{64})  (.+)', line)
        if not match:
            raise ValueError('invalid Setup inventory row: ' + line)
        sha256, name = match.groups()
        if name.casefold() in rows:
            raise ValueError('duplicate Setup inventory row: ' + name)
        rows[name.casefold()] = sha256.lower()
    for name in PAYLOAD:
        path = package / name
        if not path.is_file() or rows.get(name.casefold()) != digest(path):
            raise ValueError('missing or changed Setup payload: ' + name)


def compile_helper(watcom, work):
    compiler = watcom / 'binnt64/wcl386.exe'
    env = dict(os.environ, WATCOM=str(watcom), TEMP=str(work), TMP=str(work),
               TMPDIR=str(work), INCLUDE=f'{watcom / "h"};{watcom / "h/nt"}')
    env['PATH'] = str(compiler.parent) + os.pathsep + env['PATH']
    link = work / 'nt4.lnk'
    link.write_text('option osversion=4.0\n', encoding='ascii')
    subprocess.run([str(compiler), '-bt=nt', '-q', '-wx', '-we',
                    '-fe=SETUPLG.EXE', '-l=nt', f'@{link}',
                    str(HERE / 'setupleg.c'), 'advapi32.lib', 'user32.lib', 'gdi32.lib'],
                   cwd=work, env=env, check=True)
    image = (work / 'SETUPLG.EXE').read_bytes()
    header = struct.unpack_from('<I', image, 60)[0] + 24
    if struct.unpack_from('<2H', image, header + 48) != (4, 0):
        raise ValueError('SETUPLG.EXE must target subsystem version 4.0')


def copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


def assemble(args, dest, helper):
    source = HERE.parent
    for name in SOURCES:
        copy(HERE / name, dest / name)
    copy(source / 'calib-client-readings/judge.py', dest / 'client_judge.py')
    for name in ('run_i2c.py', 'i2c_gestures.py'):
        copy(source / 'i2c-readings' / name, dest / 'rig/i2c' / name)
    rigs = args.i2c_stage / 'rig'
    for name in ('run_e0.py', 'screens.py', 'qemuguest.py'):
        copy(rigs / 'guests' / name, dest / 'rig/guests' / name)
    for name in ('rig98', 'rigcore'):
        shutil.copytree(rigs / 'guests' / name, dest / 'rig/guests' / name, ignore=IGNORE)
    for path in (helper, rigs / 'tools/RDCOFF.EXE', args.i2c_stage / 'ssdt-i2chid.aml',
                 *(args.i2c_stage / 'pkg/nt4' / name for name in ('PLATI2C.REG', 'plati2c.sys'))):
        name = path.name if path.suffix.lower() == '.aml' else path.name.upper()
        copy(path, dest / name)
    if args.package:
        for name in (*PAYLOAD, 'SHA256.TXT'):
            copy(args.package / name, dest / 'pkg' / name)
        verify_package(dest / 'pkg')
    hashes = {path.relative_to(dest).as_posix(): digest(path)
              for path in sorted(dest.rglob('*')) if path.is_file()}
    return {'sha256': hashes, 'model_sha256': digest(args.qemu)}


def stage(args):
    if args.package:
        verify_package(args.package)
    if not args.dry_run and args.out.exists():
        raise ValueError(f'an output stage already exists at {args.out}')
    with tempfile.TemporaryDirectory(prefix='setup-stage-', dir=args.temp_root) as tmp:
        work = Path(tmp)
        compile_helper(args.watcom, work)
        dest = work / 'stage' if args.dry_run else args.out
        manifest = assemble(args, dest, work / 'SETUPLG.EXE')
        (dest / 'inputs.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='ascii')
        subprocess.run([sys.executable, '-I', '-B', str(dest / 'run_setup.py'), '--help'],
                       cwd=work, stdout=subprocess.DEVNULL, check=True)
        if args.dry_run:
            print(f'Dry run OK. Built SETUPLG.EXE and checked {len(manifest["sha256"])} staged files.')
            if not args.package:
                print('K8 release payload check skipped. A full stage requires --package.')
            return
        spec = dict(id=f'{OWNER}-setup-nt40-r{args.run}', owner=OWNER, machine='either',
                    kind='windows', priority=10, release_blocking=False, max_minutes=90,
                    command=args.remote_stage.replace('\\', '/').rstrip('/') + '/leg.ps1',
                    args=['nt40'], bases=[BASE])
        (dest / 'GUESTJOBS.txt').write_text('GUESTQ ' + json.dumps(spec) + '\n', encoding='ascii')
        print(f'{dest} ready for operator sync')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('i2c-stage', 'watcom', 'temp-root', 'qemu', 'package', 'out'):
        parser.add_argument('--' + name, type=lambda p: Path(p).resolve(),
                            required=name not in ('package', 'out'))
    parser.add_argument('--remote-stage')
    parser.add_argument('--run', type=int, default=1)
    parser.add_argument('--dry-run', action='store_true')
    args = parser.parse_args()
    if args.run < 1:
        parser.error('--run must be positive')
    if not args.dry_run and not (args.package and args.out and args.remote_stage):
        parser.error('a full stage requires --package, --out and --remote-stage')
    try:
        stage(args)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(4, f'stage error: {exc}\n')


if __name__ == '__main__':
    main()
