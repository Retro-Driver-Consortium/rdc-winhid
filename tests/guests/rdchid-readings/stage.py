# SPDX-License-Identifier: GPL-2.0-or-later
"""Assemble a Windows guest queue stage from already available local inputs."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PureWindowsPath
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
from run_rdchid import DRIVER, LEGS, PLATFORM, SMB_PACKAGE, SMB_PACKAGE_MANIFEST, SMB_QEMU_SHA

QEMU_SHA = 'd41f41b9445e3834b26e76e344e714a8cf44302ddab06fd8ca91a003b0e9f17c'
BASES = {'95': 'dos-win95-osr2.img', '98fe': 'w98fe-pci.img', '98se': 'w98se-nonusb.qcow2',
         'me': 'winme-stock-base.qcow2', 'xp': 'winxp-base.qcow2', 'nt4': 'nt40-std-pic.img'}
NOTES = {
    'ptr': 'Synaptics motion, tap, scroll both ways and driver outputs',
    'levels': 'Levels 0, 1 and 2 with injected pointer activity and keys',
    'noirq': 'Missing IRQ 12, persisted reason after restart and opt-in polling',
    'coex': 'PLAT input refusals, switch handoff and old I2C interface hold',
    'cf32': 'Configuration outputs, privacy, window and snapshot collision or refusal',
}


def stage(args):
    smb_tools = getattr(args, 'smb_tools', None)
    if smb_tools:
        stage_smb(args, smb_tools)
        return
    args.stage.mkdir(parents=True, exist_ok=True)
    for name in ('leg.ps1', 'run_rdchid.py', 'judge.py', 'test_judge.py', 'stage.py', 'rdcstage.c',
                 'RDLEG.BAT', 'RDEXEC.BAT', 'README.md'):
        shutil.copyfile(HERE / name, args.stage / name)

    skip = shutil.ignore_patterns('__pycache__', '*.pyc')
    # The judge reads the client's allow-list tables.
    shutil.copyfile(args.worktree / 'src' / 'win32' / 'setupallow.h', args.stage / 'setupallow.h')
    shutil.copytree(args.shared / 'rig' / 'guests', args.stage / 'rig' / 'guests',
                    dirs_exist_ok=True, ignore=skip)
    shared95 = args.shared / 'rig95'
    target95 = args.stage / 'rig95'
    for name in ('guests', 'ref95', 'ref98'):
        shutil.copytree(shared95 / name, target95 / name, dirs_exist_ok=True, ignore=skip)
    for name in ('plat9x_rig.py', 'wizard95.json', 'wizard98.json', 'RDE9X.COM'):
        shutil.copyfile(shared95 / name, target95 / name)

    nt4 = args.stage / 'nt4'
    nt4.mkdir(exist_ok=True)
    for name in ('E0SETUP4.CMD', 'E0POLL4.CMD', 'E0SETNT4.REG'):
        shutil.copyfile(args.shared / 'rig' / 'i2c' / name, nt4 / name)
    shutil.copyfile(args.shared / 'rig' / 'tools' / 'RDCOFF.EXE', nt4 / 'RDCOFF.EXE')

    package = args.stage / 'pkg'
    package.mkdir(exist_ok=True)
    for root, files in ((args.worktree / 'out' / '9x', DRIVER),
                        (args.worktree / 'out' / 'win32', ('RDCHCF32.EXE',)),
                        (args.shared / 'pkg' / '9x', PLATFORM)):
        for name in files:
            source = root / name
            if source.is_file():
                shutil.copyfile(source, package / name)
            else:
                print(f'missing package input: {source}', flush=True)
                if (package / name).exists():
                    raise RuntimeError(f'refusing to use stale staged {name} without its source')

    build_helper(args, package)

    with (args.model / 'qemu-system-x86_64.exe').open('rb') as source:
        if hashlib.file_digest(source, 'sha256').hexdigest() != QEMU_SHA:
            raise ValueError('QEMU source differs from the pinned synpad build')
    shutil.copytree(args.model, args.qemu, dirs_exist_ok=True)
    if not (args.model / 'qemu-img.exe').is_file():
        if not args.qemu_img:
            print('missing overlay tool: pass --qemu-img with the local shared rig copy', flush=True)
        else:
            shutil.copyfile(args.qemu_img, args.qemu / 'qemu-img.exe')

    vm = args.vm or args.qemu.parent.parent
    bases = args.bases or vm / 'bases'
    site = {'vm': vm.as_posix(), 'bases': bases.as_posix(), 'qemu': args.qemu.as_posix()}
    (args.stage / 'site.json').write_text(json.dumps(site, indent=2) + '\n', encoding='ascii')

    jobs = args.stage.parent / 'GUESTJOBS.txt'
    lines = ['RDCHID guest readings. Stage the scratch rig and synpad QEMU VM folder together.']
    for leg in (leg for leg in LEGS if leg != 'smbxp'):
        family, guest = leg.split('-', 1)
        limit = {'ptr': 65, 'levels': 95, 'noirq': 100, 'coex': 75, 'cf32': 80}[family]
        if guest == '95':
            limit += 25
        note = NOTES[family]
        if leg == 'cf32-xp':
            note += ' and stored ZIP'
        lines.append('GUESTQ ' + json.dumps({
            'id': leg, 'owner': 'winhidvxd', 'machine': 'either', 'kind': 'windows',
            'priority': 6, 'release_blocking': False, 'max_minutes': limit,
            'command': {'local': (args.stage / 'leg.ps1').as_posix(),
                        'remote': (args.remote_root / 'scratch/winhidvxd/rig/leg.ps1').as_posix()},
            'args': [leg], 'bases': [BASES[guest]], 'note': note,
        }))
    jobs.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print(f'Staged {args.stage} and {args.qemu}')
    print(f'Queue manifest {jobs}')


def build_helper(args, package):
    build = args.stage / 'build'
    build.mkdir(exist_ok=True)
    env = dict(os.environ, WATCOM=str(args.watcom), TEMP=str(build), TMP=str(build),
               INCLUDE=f'{args.watcom / "h"};{args.watcom / "h" / "nt"}')
    env['PATH'] = str(args.watcom / 'binnt64') + os.pathsep + env['PATH']
    subprocess.run([str(args.watcom / 'binnt64' / 'wcl386.exe'), '-bt=nt', '-q', '-wx', '-we',
                    '-fe=RDCSTAGE.EXE', str(args.stage / 'rdcstage.c')],
                   cwd=build, env=env, check=True)
    shutil.copyfile(build / 'RDCSTAGE.EXE', package / 'RDCSTAGE.EXE')


def stage_smb(args, tools):
    package = args.stage / 'pkg'
    guests = args.shared / 'rig' / 'guests'
    if not guests.is_dir():
        guests = args.shared / 'guests'
    # Probe the local rig in isolation before writing a partial stage.
    probe = (
        'import inspect, sys; sys.path.insert(0, sys.argv[1]); '
        'import run_e0; inspect.signature(run_e0.Reading.__init__).bind(None, None, profile=None)'
    )
    result = subprocess.run([sys.executable, '-I', '-B', '-c', probe, str(guests)],
                            capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(f'Incompatible --shared rig at {guests}: use the winhidi2c stage '
                         'with a run_e0.Reading constructor that accepts profile.\n'
                         + result.stderr.rstrip())

    image = args.worktree / 'out' / 'host' / 'nt' / 'wdm' / 'x86' / 'rdcsmb'
    with (args.model / 'qemu-system-x86_64.exe').open('rb') as source:
        if hashlib.file_digest(source, 'sha256').hexdigest() != SMB_QEMU_SHA:
            raise ValueError('Emulator source differs from the selected SMBus build')

    package.mkdir(parents=True, exist_ok=True)
    for name in ('leg.ps1', 'run_rdchid.py', 'judge.py', 'SMBXP.CMD', 'rdcstage.c',
                 'RDLEG.BAT', 'RDEXEC.BAT', 'README.md'):
        shutil.copyfile(HERE / name, args.stage / name)
    shutil.copyfile(args.worktree / 'src/win32/setupallow.h', args.stage / 'setupallow.h')
    templates = args.stage / 'screen-templates'
    templates.mkdir(exist_ok=True)
    shutil.copyfile(HERE / 'screen-templates' / 'smbxp-restart.png', templates / 'smbxp-restart.png')
    shutil.copytree(guests, args.stage / 'rig' / 'guests', dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
    for name in SMB_PACKAGE:
        if name == 'RDCSTAGE.EXE':
            continue
        root = tools if name in ('TDEVINST.EXE', 'E0CM.EXE') else image
        shutil.copyfile(root / name, package / name)
    build_helper(args, package)
    hashes = {}
    for name in SMB_PACKAGE:
        with (package / name).open('rb') as source:
            hashes[name] = hashlib.file_digest(source, 'sha256').hexdigest()
    (args.stage / SMB_PACKAGE_MANIFEST).write_text(json.dumps(hashes, indent=2) + '\n',
                                                   encoding='ascii')
    if args.model != args.qemu:
        shutil.copytree(args.model, args.qemu, dirs_exist_ok=True)

    job = {'id': 'smbxp', 'owner': 'winhidvxd', 'machine': 'either', 'kind': 'windows',
           'priority': 6, 'release_blocking': False, 'max_minutes': 65,
           'command': {'local': (args.stage / 'leg.ps1').as_posix(),
                       'remote': (args.remote_root / 'scratch/winhidvxd/smb/leg.ps1').as_posix()},
           'args': ['smbxp'], 'bases': [BASES['xp']], 'note': 'SMBus pad discovery, query-remove and restart'}
    jobs = args.stage.parent / 'GUESTJOBS.txt'
    jobs.write_text('GUESTQ ' + json.dumps(job) + '\n', encoding='ascii')
    print(f'Staged {args.stage} and {args.qemu}')
    print(f'Queue manifest {jobs}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('stage', 'model', 'qemu', 'watcom'):
        parser.add_argument('--' + option, type=Path, required=True)
    parser.add_argument('--shared', type=Path, required=True,
                        help='existing winhidi2c stage containing rig/guests')
    parser.add_argument('--vm', type=Path, help='local VM root (defaults to two levels above --qemu)')
    parser.add_argument('--bases', type=Path, help='local bases folder (defaults to bases under the VM root)')
    parser.add_argument('--qemu-img', type=Path, help='local overlay tool if the model bin lacks it')
    parser.add_argument('--smb-tools', type=Path, help='stage only smbxp using this folder for E0CM and TDEVINST')
    parser.add_argument('--worktree', type=Path, default=HERE.parents[2])
    args = parser.parse_args()
    for key, value in vars(args).items():
        if value is not None:
            setattr(args, key, value.resolve())
    remote = os.environ.get('GUESTQ_RROOT') or os.environ.get('RDC_WINHID_REMOTE_ROOT')
    if not remote or not PureWindowsPath(remote).is_absolute():
        parser.error('set RDC_WINHID_REMOTE_ROOT or GUESTQ_RROOT to the absolute remote queue root')
    args.remote_root = PureWindowsPath(remote)
    stage(args)


if __name__ == '__main__':
    sys.exit(main())
