# SPDX-License-Identifier: GPL-2.0-or-later
"""Drive T3's retail 9x install and collect calibration start-load evidence."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import sys

from judge import CASES, POINTS, judge, seed_marker

HERE = Path(__file__).resolve().parent
BASES = {'98se': 'w98se-nonusb.qcow2', 'me': 'winme-stock-base.qcow2'}
CD = 'win98se-4.10.2222.iso'
QEMU_SHA = 'b8321f779d3aef51c6d3043d0783cd602a19d54d82fff637ddb91efef3605daa'
PACKAGE = ('RDCTCH9X.INF', 'RDCTCH9X.SYS', 'RDCHCF32.EXE', 'CALGUEST.EXE')
INSTALL_FILES = ('T9LEG2.BAT', 'T9REG.EXE', 'RDCUDI.EXE', 'RDSLEEP.EXE')
T3_FILES = ('run_t3.py', 'E0CM.EXE', 'gestures.txt', *INSTALL_FILES)


def digest(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def read_inputs():
    manifest = json.loads((HERE / 'inputs.json').read_text(encoding='ascii'))
    for name, sha in manifest['sha256'].items():
        if digest(HERE / name) != sha:
            raise ValueError('staged input changed: ' + name)
    fixtures = {case: (HERE / 'fixtures' / (case + '.txt')).read_text(encoding='ascii')
                for case in CASES}
    seal = bytes.fromhex(fixtures['canonical'].split()[2])
    coefficients = struct.unpack_from('<6i', seal, 16)
    return fixtures, coefficients


def run_case(args, case, fixture, coefficients, t3):
    class Reading(t3.T3):
        max_boots = 2

        def stage_guest(self, medium, helper, *, matrix=False):
            # The base prepare() calls stage_guest(), before any QEMU boot.
            # Omit the xHCI phase scripts and give E0POLL.BAT our E0LEG.BAT.
            super().stage_guest(medium, helper, matrix=True)
            medium = Path(medium)
            shutil.copyfile(HERE / 'CALLEG.BAT', medium / 'E0LEG.BAT')
            for name in INSTALL_FILES:
                shutil.copyfile(Path(t3.HERE) / name, medium / name)
            (medium / 'CAL.IN').write_text(fixture, encoding='ascii')

        def prepare(self):
            # The T3 parent logs probe files specific to its own phase script.
            t3.run_e0.Reading.prepare(self)
            self.note('calibration fixture: ' + fixture.strip())

        def plug(self, what):
            if what != 'mtouch' or self.plugged:
                raise ValueError('unexpected USB plug request')
            tag = self.boots[-1]
            if tag == 'b1' and seed_marker(fixture) not in self.all_lines():
                raise ValueError('registry seed was not verified before plug')
            if tag == 'b2':
                first_boot = t3.q.serial_lines(Path(self.dir) / 'serial-b1.log')
                if 'E0 CAL installed' not in first_boot or 'E0 POWEROFF' not in first_boot:
                    raise ValueError('first boot did not complete install and request power-off')
            # Fix the serial explicitly because the model can synthesize one from the bus.
            t3.q.qmp(self.qmp, 'device_add', {
                'driver': 'usb-mtouch', 'id': 'mt', 'bus': 'xh.0', 'port': '1',
                'mode': 0, 'maxc': 5, 'serial': 'TW0001',
            })
            self.plugged.add(what)
            self.note('USB ' + t3.q.hmp(self.qmp, 'info usb').strip())

        def on_line(self, line, watcher):
            if not line.startswith('E0 WANT cal-touch '):
                return super().on_line(line, watcher)
            label = line.split()[3]
            if self.boots[-1] != 'b2' or 'mtouch' not in self.plugged or label not in POINTS:
                raise ValueError('unexpected touch request')
            x, y = POINTS[label]
            script = f'd 1 {x} {y}; s; w 180; u 1; s'
            self.play('mt', script)
            self.played.append(label)
            self.note(f'played {label}: {script}')

    args.work = str(Path(args.root, case))
    reading = Reading(args)
    ended = False
    error = None
    try:
        reading.prepare()
        reading.setup_boot()
        ended = reading.leg()
    except Exception as exc:
        error = str(exc)
        print(f'{case}: {exc}', flush=True)
    folder = Path(reading.dir)
    folder.mkdir(parents=True, exist_ok=True)
    install, measure = [t3.q.serial_lines(folder / f'serial-{boot}.log') for boot in ('b1', 'b2')]
    checks, cursor, block, raw = judge(install, measure, fixture, reading.played, coefficients)
    checks['reading ended'] = ended and error is None
    for name, data in raw.items():
        (folder / name).write_bytes(data)
    logs = folder / 'logs'
    logs.mkdir(exist_ok=True)
    for name, body in reading.logs().items():
        safe = re.sub(r'[^A-Za-z0-9_.-]', '_', name)
        (logs / (safe + '.txt')).write_text(body, encoding='latin-1')
    result = {'case': case, 'guest': args.guest, 'checks': checks, 'cursor': cursor,
              'block_22': block, 'error': error, 'boot_tags': reading.boots}
    (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
    ok = all(checks.values())
    print(f'{args.guest}/{case}: {"PASS" if ok else "FAIL"} {checks}', flush=True)
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--guest', choices=BASES, required=True)
    for name in ('base', 'qemu', 'work'):
        parser.add_argument('--' + name, required=True)
    parser.add_argument('--cdrom')
    parser.add_argument('--port', type=int, required=True)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    args.root = args.work
    args.package = str(HERE / 'pkg')
    args.reading = 'main'
    t3_dir = HERE / 'rig/touch9x'
    sys.path.insert(0, str(t3_dir))
    try:
        import run_t3 as t3
        args.e0cm = str(t3_dir / 'E0CM.EXE')
        fixtures, coefficients = read_inputs()
        qemu = Path(args.qemu)
        bios = qemu.parent / 'pc-bios'
        need = [Path(args.base), qemu.parent / 'qemu-img.exe', bios / 'bios-256k.bin']
        if args.guest == '98se' and not args.cdrom:
            raise ValueError('98 SE requires the retail CD')
        if args.cdrom:
            need.append(Path(args.cdrom))
        for path in need:
            if not path.is_file():
                raise FileNotFoundError(path)
        if digest(qemu) != QEMU_SHA:
            raise ValueError('unexpected usb-mtouch QEMU image')
    except (ImportError, ValueError, OSError) as error:
        print(f'input error: {error}', flush=True)
        return 4
    for name in PACKAGE:
        print(f'{digest(HERE / "pkg" / name)} {name}', flush=True)
    if args.check:
        print(f'check ok: {args.guest}, {len(fixtures)} calibration cases', flush=True)
        return 0
    if not 5900 <= args.port <= 65534:
        parser.error('a queue port block is required')
    Path(args.root).mkdir(parents=True, exist_ok=False)
    results = {case: run_case(args, case, fixture, coefficients, t3)
               for case, fixture in fixtures.items()}
    (Path(args.root) / 'result.json').write_text(json.dumps(results, indent=2) + '\n', encoding='ascii')
    return 0 if all(results.values()) else 1


if __name__ == '__main__':
    sys.exit(main())
