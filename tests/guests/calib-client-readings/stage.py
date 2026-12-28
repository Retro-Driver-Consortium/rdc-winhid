# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the guest helper and stage both calibration jobs without submitting."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

from run_legs import BASES, CD, HERE, T3_FILES, digest

OWNER = 'winhidcalib2'
STAGE = 'calib-client-stage'
IGNORE = shutil.ignore_patterns('__pycache__', '*.pyc', '*.bak*', 'qemu_d.flag')


def copy_files(source, dest, names):
    dest.mkdir(parents=True, exist_ok=True)
    for name in names:
        shutil.copyfile(source / name, dest / name)


def stage(args):
    dest = args.temp_root / STAGE
    if dest.exists():
        raise ValueError(f'{dest} already exists')
    prior = args.k4_stage
    t2 = args.t2_stage
    manifest = json.loads((prior / 'inputs.json').read_text(encoding='ascii'))['sha256']
    for name in ('pkg/RDCTCH9X.SYS', 'pkg/RDCTCH9X.INF', 'fixtures/absent.txt',
                 *('rig/touch9x/' + name for name in T3_FILES)):
        path = prior / name
        if name not in manifest or not path.is_file() or digest(path) != manifest[name]:
            raise ValueError('K4 start-load stage input missing or changed: ' + name)

    work = args.temp_root / 'clientleg-tools'
    work.mkdir(parents=True, exist_ok=True)
    compiler = args.watcom / 'binnt64/wcl386.exe'
    env = dict(os.environ, WATCOM=str(args.watcom), TEMP=str(work), TMP=str(work), TMPDIR=str(work),
               INCLUDE=f'{args.watcom / "h"};{args.watcom / "h/nt"}')
    env['PATH'] = str(compiler.parent) + os.pathsep + env['PATH']
    sources = HERE.parents[2] / 'src'
    for helper, flags in (
        ('CLIENTLG.EXE', []),
        ('CLIENTXP.EXE', ['-dLEG_XP', f'-i={sources / "include"}',
                          f'-i={sources / "core/status"}']),
    ):
        # The XP probe decodes Status with the clients' decoder (record 0013, s14.2).
        decoder = [str(sources / 'core/status/rdchstat.c')] if helper == 'CLIENTXP.EXE' else []
        subprocess.run([str(compiler), '-bt=nt', '-q', '-wx', '-we', f'-fe={helper}',
                        *flags, str(HERE / 'clientleg.c'), *decoder, 'advapi32.lib',
                        'user32.lib', 'gdi32.lib'], cwd=work, env=env, check=True)
    dest.mkdir()
    copy_files(prior / 'pkg', dest / 'pkg9x', ('RDCTCH9X.SYS', 'RDCTCH9X.INF'))
    copy_files(t2 / 'pkg', dest / 'pkgxp', ('RDCTOUCH-TEST.INF', 'TDEVINST.EXE'))
    shutil.copyfile(args.k4_x86, dest / 'pkgxp/RDCTOUCH.SYS')
    for package in ('pkg9x', 'pkgxp', 'pkgserial'):
        copy_files(args.binaries, dest / package, ('RDCHCF32.EXE',))
        helper = 'CLIENTLG.EXE' if package == 'pkg9x' else 'CLIENTXP.EXE'
        shutil.copyfile(work / helper, dest / package / 'CLIENTLG.EXE')
    copy_files(args.binaries, dest / 'pkgserial', ('RDCHMON.EXE',))

    copy_files(prior / 'rig/touch9x', dest / 'legacy/touch9x', T3_FILES)
    shutil.copytree(prior / 'rig/guests', dest / 'legacy/guests', ignore=IGNORE)
    copy_files(prior / 'fixtures', dest, ('absent.txt',))
    shutil.copytree(t2 / 'rig/guests', dest / 'nt/guests', ignore=IGNORE)
    copy_files(t2 / 'rig/touch', dest / 'nt/touch', ('run_touch.py',))
    copy_files(t2 / 'rig/bin', dest / 'nt/bin', ('E0CM.EXE',))
    shutil.copyfile(HERE.parent / 'calib-readings/judge.py', dest / 'start_judge.py')
    copy_files(HERE, dest, ('run_legs.py', 'judge.py', 'test_judge.py', 'leg.ps1',
                            'CLIENT.BAT', 'CLIENT.CMD', 'CLRUN.BAT', 'README.txt'))
    hashes = {path.relative_to(dest).as_posix(): digest(path)
              for path in sorted(dest.rglob('*')) if path.is_file()}
    (dest / 'inputs.json').write_text(json.dumps({'sha256': hashes}, indent=2) + '\n', encoding='ascii')

    jobs = []
    for guest, base in BASES.items():
        jobs.append('GUESTQ ' + json.dumps({
            'id': f'{OWNER}-client-{guest}{args.job_suffix}', 'owner': OWNER, 'machine': 'box3',
            'kind': 'windows', 'priority': 10, 'release_blocking': False, 'max_minutes': 240,
            'command': args.remote_stage.replace('\\', '/').rstrip('/') + '/leg.ps1',
            'args': [guest], 'bases': [base, CD] if guest == '98se' else [base],
        }))
    (dest / 'GUESTJOBS.txt').write_text('\n'.join(jobs) + '\n', encoding='ascii')
    print(f'{dest}: three overlay packages and two job specs for test machine A')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ('k4-stage', 'k4-x86', 't2-stage', 'binaries', 'watcom', 'temp-root'):
        parser.add_argument('--' + flag, required=True, type=lambda path: Path(path).resolve())
    parser.add_argument('--remote-stage', required=True)
    parser.add_argument('--job-suffix', default='')
    args = parser.parse_args()
    if not re.fullmatch(r'(?:-[A-Za-z0-9_-]+)?', args.job_suffix):
        parser.error('--job-suffix must be empty or a hyphen followed by a job suffix')
    stage(args)


if __name__ == '__main__':
    main()
