# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the calibration allocation fixtures against freshly built client objects."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'test'))
import guard    # noqa: E402  keeps the program away from this PC

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--watcom', required=True, type=Path)
    parser.add_argument('--objects', required=True, type=Path)
    parser.add_argument('--temp-root', required=True, type=Path)
    args = parser.parse_args()
    watcom = args.watcom.resolve()
    compiler = watcom / 'binnt64/wcl386.exe'
    if not compiler.is_file():
        compiler = watcom / 'binnt/wcl386.exe'
    objects = args.objects.resolve()
    for image in ('rdchcf32', 'rdchcfn'):
        manifest = objects / (image + '.lnk')
        if not manifest.is_file():
            parser.error(f'Missing {manifest}. Run src/win32/build.cmd first '
                         'using the same Win32 object directory.')
    result = 0
    with TemporaryDirectory(prefix='cal-alloc-', dir=args.temp_root.resolve()) as folder:
        env = dict(os.environ, WATCOM=str(watcom), TEMP=folder, TMP=folder, TMPDIR=folder,
                   INCLUDE=os.pathsep.join(str(watcom / p) for p in ('h/nt', 'h')))
        env['PATH'] = str(compiler.parent) + os.pathsep + env['PATH']
        stand_ins = guard.build(watcom, folder)
        for image, define in (('rdchcf32', []), ('rdchcfn', ['-dCAL_NT31'])):
            print(image, flush=True)
            inputs = []
            for line in (objects / (image + '.lnk')).read_text(encoding='ascii').splitlines():
                if line.startswith('file '):
                    inputs.extend(str(objects / name) for name in line[5:].split(', ')
                                  if name not in ('calmain.obj', 'calmainn.obj'))
                elif line.startswith("library '"):
                    inputs.append(line[9:-1])
                elif line == 'library winstore.lib':
                    inputs.append(str(objects / 'winstore.lib'))
            for item in inputs:
                if not Path(item).is_file():
                    parser.error(f'Missing {item}. Run src/win32/build.cmd first '
                                 'using the same Win32 object directory.')
            subprocess.run([compiler, '-q', '-bt=nt', '-wx', '-we', *define,
                            *('-i=' + str(SRC / p) for p in
                              ('include', 'core/diag', 'core/status', 'core/calib',
                               'core/store', 'win32/store')),
                            '-fe=talloc.exe', HERE / 'talloc.c', stand_ins, *inputs],
                           cwd=folder, env=env, check=True)
            guard.check(Path(folder) / 'talloc.exe')
            result |= subprocess.run([str(Path(folder) / 'talloc.exe')],
                                     cwd=folder, env=env, check=False).returncode
    return result


if __name__ == '__main__':
    raise SystemExit(main())
