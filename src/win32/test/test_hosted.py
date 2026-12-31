# SPDX-License-Identifier: GPL-2.0-or-later
"""The hosted device lines' host test, and planted faults it must catch."""
import argparse
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

import guard

# (text of hosted.c, replacement, a failure the test must then report)
FAULTS = (
    ('if (game_pad()) line', 'if (!game_pad()) line', 'a game pad has its line'),
    ('            if (bridge.Pad[i].Present) there = 1;\n    CloseHandle(device);',
     '            if (bridge.Pad[i].Present) there = 1;', 'every object is closed again'),
    ('if (bridge.Pad[i].Present) there = 1;', 'there = 1;',
     'a game pad driver without a pad gives no line'),
    ('got == sizeof(bridge) && ', '', 'a short table gives no line'),
    ('(RDCH_ST_R_DEVICE_FAULT | RDCH_ST_R_BINDING_REFUSED)', 'RDCH_ST_R_BINDING_REFUSED',
     'a screen that is gone or did not start gives no line'),
    ('(status->rows[i].state & RDCH_ST_S_PRESENT) &&', '',
     'a screen that is not present gives no line'),
    ('status->rows[i].kind == RDCH_ST_KIND_SCREEN &&', '', 'a pen alone is no touch screen'),
    ('(RDCH_ST_R_DEVICE_FAULT | RDCH_ST_R_BINDING_REFUSED)', 'RDCH_ST_R_DEVICE_FAULT',
     'a refused screen gives no line'),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--watcom', required=True, type=Path)
    parser.add_argument('--temp-root', required=True, type=Path)
    args = parser.parse_args()
    watcom = args.watcom.resolve()
    client = Path(__file__).resolve().parents[1]
    src = client.parents[0]
    core = src / 'core'
    compiler = watcom / 'binnt64/wcl386.exe'
    if not compiler.is_file():
        compiler = watcom / 'binnt/wcl386.exe'
    includes = (client, src / 'include', core / 'calib', core / 'diag', core / 'status',
                core / 'store')
    source = (client / 'hosted.c').read_text(encoding='ascii')

    with TemporaryDirectory(prefix='hosted-', dir=args.temp_root.resolve()) as folder:
        work = Path(folder)
        env = dict(os.environ, WATCOM=str(watcom),
                   INCLUDE=os.pathsep.join(str(watcom / part) for part in ('h/nt', 'h')),
                   PATH=str(compiler.parent) + os.pathsep + os.environ['PATH'])

        stand_ins = guard.build(watcom, work)

        def build(code, strict):
            (work / 'hosted.c').write_text(code.replace('"../wdm/pad/', '"'), encoding='ascii')
            test = (client / 'test/thosted.c').read_text(encoding='ascii')
            (work / 'thosted.c').write_text(test.replace('"../hosted.c"', '"hosted.c"')
                                            .replace('"../../wdm/pad/', '"'),
                                            encoding='ascii')
            subprocess.run([compiler, '-bt=nt', '-q', '-wx', *(['-we'] if strict else []),
                            '-fe=thosted.exe', '-i=' + folder,
                            *('-i=' + str(path) for path in includes), '-i=' + str(src / 'wdm/pad'),
                            'thosted.c', core / 'status/rdchstat.c', core / 'diag/rdchdiag.c',
                            stand_ins, 'user32.lib'],
                           cwd=work, env=env, check=True, capture_output=not strict)
            guard.check(work / 'thosted.exe')
            return subprocess.run([work / 'thosted.exe'], cwd=work, env=env,
                                  capture_output=True, text=True, timeout=60)

        result = build(source, True)
        print(result.stdout, end='')
        if result.returncode:
            raise SystemExit('the hosted device test failed')
        for site, replacement, assertion in FAULTS:
            if source.count(site) != 1:
                raise SystemExit('Expected one site for: ' + assertion)
            result = build(source.replace(site, replacement), False)
            if result.returncode == 0 or 'FAIL: ' + assertion not in result.stdout.splitlines():
                raise SystemExit(f'Planted fault not caught: {assertion}\n{result.stdout}')
            print('Rejected planted fault at: ' + assertion)


if __name__ == '__main__':
    main()
