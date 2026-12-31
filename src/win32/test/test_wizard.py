# SPDX-License-Identifier: GPL-2.0-or-later
"""The Setup window's pages and keyboard (src/win32/setupwiz/demo), kept away
from this PC by guard.py: every page drawn with pretend devices, then the real
window worked by keys on a desktop that is not shown."""
import argparse
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

import guard

PAGES = ('wizpage.c', 'wiztext.c', 'wizart.c', 'wizbrowse.c')
# (program, its sources, the arguments, what its last line must say)
TESTS = (
    ('t_wizpage', ('demo/t_wizpage.c', 'demo/pretend.c', *PAGES, 'demo/nowindow.c'), (),
     r'[1-9]\d* pages drawn, 0 faults'),
    # Without "run" it starts itself again on a desktop of its own, which the guard stops; the guard has one too.
    ('t_wizwin', ('demo/t_wizwin.c', 'wizwin.c', *PAGES), ('run',), r'[1-9]\d* checks, 0 faults'),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--watcom', required=True, type=Path)
    parser.add_argument('--temp-root', required=True, type=Path)
    args = parser.parse_args()
    win32 = Path(__file__).resolve().parents[1]
    tools, env = guard.tools(args.watcom)
    with TemporaryDirectory(prefix='wizard-', dir=args.temp_root.resolve()) as folder:
        work = Path(folder)
        stand_ins = guard.build(args.watcom, work)
        for name, sources, more, said in TESTS:
            image = work / (name + '.exe')
            subprocess.run([str(tools / 'wcl386.exe'), '-zq', '-bt=nt', '-l=nt', '-ze', '-wx', '-we',
                            '-fe=' + str(image), *(str(win32 / 'setupwiz' / source) for source in sources),
                            str(win32 / 'ui/uikit.c'), str(stand_ins), 'user32.lib', 'gdi32.lib'],
                           cwd=work, env=env, check=True)
            guard.check(image)
            result = subprocess.run([str(image), *more], cwd=work, env=dict(os.environ, TEMP=folder, TMP=folder),
                                    capture_output=True, text=True, timeout=180)
            print(result.stdout + result.stderr, end='', flush=True)
            last = (result.stdout.splitlines() or [''])[-1]
            if result.returncode or not re.fullmatch(said, last):
                raise SystemExit(f'{name}: failed, exit {result.returncode}')


if __name__ == '__main__':
    main()
