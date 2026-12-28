# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage the 95 and 98-me Setup reading: two kits, the shared rig, the pad
emulator and the guest helper in one folder.

  stage.py --stage DIR --kit1 KIT [--kit2 KIT] --shared RIG/guests --qemu BIN
           --qemu-img EXE --boot95 Boot.img --watcom DIR [--serial DIR]

The kits are folders scripts/package.py staged, of two builds whose driver
files differ. Without --kit2 the second is the first with a mark after the
end of each driver file, which no loader reads: one Setup then does every
step, and the files still tell which kit put them there. --serial is tests/guests/serial-readings, for the Windows 95
start from MS-DOS.
"""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
RDCHID = HERE.parent / 'rdchid-readings'


def mark(kit):
    listing = kit / 'SHA256.TXT'
    text = listing.read_text(encoding='ascii')
    for folder in ('95', '98-me'):
        for name in ('RDCHID.VXD', 'RDCMOU.DRV', 'RDCWHL.EXE'):
            path = kit / folder / name
            old = sha256(path.read_bytes()).hexdigest()
            with path.open('ab') as out:
                out.write(b'KIT2')
            row = f'{old}  {folder}/{name}'
            if row not in text:
                raise ValueError(f'{listing}: no row for {folder}/{name}')
            text = text.replace(row, f'{sha256(path.read_bytes()).hexdigest()}  {folder}/{name}')
    listing.write_bytes(text.encode('ascii').replace(b'\r\n', b'\n').replace(b'\n', b'\r\n'))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--kit2', type=Path)
    for name in ('stage', 'kit1', 'shared', 'qemu', 'qemu-img', 'boot95', 'watcom'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--fat', type=Path, default=HERE.parent / 'setup-readings/fatcheck.py')
    parser.add_argument('--serial', type=Path, default=HERE.parent / 'serial-readings')
    args = parser.parse_args()
    stage = args.stage.resolve()
    stage.mkdir(parents=True)
    skip = shutil.ignore_patterns('__pycache__', '*.pyc')
    for name in ('run_setup9x.py', 'run_serial9x.py', 'run_calser9x.py', 'calstep9x.py', 'disk9x.py',
                 'leg.ps1'):
        shutil.copyfile(HERE / name, stage / name)
    for name in ('judge.py', 'run_rdchid.py'):
        shutil.copyfile(RDCHID / name, stage / name)
    shutil.copyfile(HERE.parents[2] / 'src/win32/setupallow.h', stage / 'setupallow.h')
    for name in ('run_desktop_serial.py', 'run_serial.py', 'serial_judge.py'):
        shutil.copyfile(args.serial / name, stage / name)
    shutil.copyfile(args.fat, stage / 'fatcheck.py')
    (stage / 'boot95').mkdir()
    shutil.copyfile(args.boot95, stage / 'boot95/Boot.img')
    shutil.copytree(args.shared, stage / 'rig/guests', ignore=skip)
    shutil.copytree(args.qemu, stage / 'qemu')
    shutil.copyfile(args.qemu_img, stage / 'qemu/qemu-img.exe')
    for name, kit in (('KIT1', args.kit1), ('KIT2', args.kit2 or args.kit1)):
        # The guest needs the 9x folders, the tools and the list of hashes.
        for folder in ('95', '98-me', 'tools'):
            if (kit / folder).is_dir():
                shutil.copytree(kit / folder, stage / 'pkg' / name / folder)
        shutil.copyfile(kit / 'SHA256.TXT', stage / 'pkg' / name / 'SHA256.TXT')
    if not args.kit2:
        mark(stage / 'pkg/KIT2')
    watcom = args.watcom.resolve()
    build = stage / 'build'
    build.mkdir()
    env = dict(os.environ, WATCOM=str(watcom), INCLUDE=f'{watcom / "h"};{watcom / "h/nt"}',
               PATH=str(watcom / 'binnt64') + os.pathsep + os.environ['PATH'])
    subprocess.run([str(watcom / 'binnt64/wcl386.exe'), '-bt=nt', '-q', '-wx', '-we', '-fe=RDCSTAGE.EXE',
                    str(RDCHID / 'rdcstage.c')], cwd=build, env=env, check=True)
    shutil.copyfile(build / 'RDCSTAGE.EXE', stage / 'pkg/RDCSTAGE.EXE')
    shutil.rmtree(build)
    print('staged', stage)


if __name__ == '__main__':
    main()
