# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the interactive Setup hand-off on a queue-owned NT 4.0 overlay."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from client_judge import TAP, target_sample
from judge import COMPLETE, OFFER, judge
from stage import digest, verify_package
sys.path.insert(0, str(HERE / 'rig/i2c'))
import run_i2c as i2c
from i2c_gestures import frame

q = i2c.q


class SetupReading(i2c.I2CReading):
    def prepare(self):
        Path(self.shots).mkdir(parents=True)
        self.disk = str(Path(self.dir) / 'disk.qcow2')
        q.new_overlay(self.qimg, self.a.base, q.image_format(self.qimg, self.a.base), self.disk)
        medium = Path(self.dir) / 'medium'
        self.medium = str(medium)
        shutil.copytree(HERE / 'pkg', medium / 'PKG')
        for name in ('E0SETUP4.CMD', 'SETUPLG.EXE', 'RDCOFF.EXE', 'PLATI2C.SYS', 'PLATI2C.REG'):
            shutil.copyfile(HERE / name, medium / name)
        shutil.copyfile(HERE / self.ssdt_name, Path(self.dir) / self.ssdt_name)
        self.played = []

    def logon(self):
        # Do not send a trailing Return. RunOnce may already have opened a dialog.
        q.send_chord(self.qmp, 'ctrl-alt-delete', self.layout)
        time.sleep(3)
        q.send_chord(self.qmp, 'alt-u', self.layout)
        q.send_text(self.qmp, 'Administrator', self.layout)
        q.send_chord(self.qmp, 'ret', self.layout)

    def touch(self, x, y, hold):
        device = '/machine/peripheral/tp'
        before = q.qmp(self.qmp, 'qom-get', {'path': device, 'property': 'reports'})
        for value, delay in (('', .35), (frame((x, y)), hold), ('', .1)):
            q.qmp(self.qmp, 'qom-set', {'path': device, 'property': 'frame', 'value': value})
            time.sleep(delay)
        after = q.qmp(self.qmp, 'qom-get', {'path': device, 'property': 'reports'})
        if after <= before:
            raise RuntimeError('I2C model did not deliver input reports')

    def on_line(self, tag, line):
        if line in (OFFER, COMPLETE) or line.startswith('E0 SETUP result '):
            try:
                self.shot(tag + '-' + str(self.seen))
            except (OSError, q.QmpError) as exc:
                self.note(f'screenshot unavailable: {exc}')
        if tag != 'b2':
            if line.startswith('E0 SETUP want '):
                raise RuntimeError('calibration input requested outside the continuation boot')
            return
        if line.startswith('E0 SETUP want target '):
            step, x, y, width, height = map(int, line.split()[5:])
            if step != len(self.played):
                raise ValueError('target sequence changed')
            raw = target_sample(step, x, y, width, height, 32767)
            self.note(f'target {step}, model sample {raw}')
            self.touch(*raw, 1.5)
            self.played.append(step)
        elif line == 'E0 SETUP want tap':
            if self.played != [0, 1, 2, 3]:
                raise ValueError('live tap requested before four targets')
            self.touch(*TAP, .2)
            self.played.append('tap')

    def boot(self, tag):
        proc = self.start(tag)
        serial = Path(self.dir) / f'serial-{tag}.log'
        self.seen = 0
        try:
            try:
                proc.wait(timeout=120)
            except subprocess.TimeoutExpired:
                self.logon()
            else:
                raise RuntimeError(f'{tag}: QEMU exited before logon')
            deadline = time.monotonic() + 900
            while time.monotonic() < deadline:
                lines = q.serial_lines(serial)
                for line in lines[self.seen:]:
                    self.seen += 1
                    self.note(f'{tag}: {line}')
                    self.on_line(tag, line)
                    if line.startswith('E0 SETUP error '):
                        raise RuntimeError(line)
                if tag == 'b1' and proc.poll() is not None:
                    if proc.returncode or 'E0 SETUP restart' not in lines:
                        raise RuntimeError('Setup did not restart the guest')
                    return
                if tag != 'b1' and 'E0 SETUP observer-exit 0' in lines:
                    self.nt4_run_box(r'C:\E0\RDCOFF.EXE off')
                    if not self.wait_off(proc):
                        raise RuntimeError(f'{tag}: guest did not power off')
                    return
                if proc.poll() is not None:
                    raise RuntimeError(f'{tag}: premature QEMU exit')
                time.sleep(.2)
            self.shot(tag + '-timeout')
            raise RuntimeError(f'{tag}: timed out waiting for Setup')
        finally:
            q.stop_qemu(proc, self.qmp)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('base', 'work', 'qemu'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--port', type=int, default=0)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    args.guest, args.layout = 'nt4', None
    args.dev_id, args.pci_class = 0x9d61, 0x0c80
    args.base = str(args.base.resolve())
    qemu = args.qemu.resolve()
    args.qemu = str(qemu)
    try:
        manifest = json.loads((HERE / 'inputs.json').read_text(encoding='ascii'))
        for name, sha256 in manifest['sha256'].items():
            if digest(HERE / name) != sha256:
                raise ValueError('staged input changed: ' + name)
        verify_package(HERE / 'pkg')
        if digest(qemu) != manifest['model_sha256']:
            raise ValueError('unexpected I2C model QEMU image')
        for path in (Path(args.base), qemu.with_name('qemu-img.exe'),
                     qemu.parent / 'pc-bios/bios-256k.bin'):
            if not path.is_file():
                raise FileNotFoundError(path)
    except (OSError, ValueError) as exc:
        print(f'input error: {exc}')
        return 4
    if args.check:
        print('NT 4.0 Setup inputs verified')
        return 0
    if not 5900 <= args.port <= 65534:
        parser.error('a queue port block is required')

    args.work.mkdir(parents=True, exist_ok=False)
    reading = SetupReading(args)
    error, ended = None, []
    try:
        reading.prepare()
        reading.setup_boot()
        for tag in ('b1', 'b2', 'b3'):
            reading.boot(tag)
            ended.append(tag)
    except (Exception, SystemExit) as exc:
        error = str(exc)
    folder = Path(reading.dir)
    logs = [q.serial_lines(folder / f'serial-b{n}.log') for n in (1, 2, 3)]
    checks, evidence = judge(*logs, getattr(reading, 'played', []))
    checks['three guest boots ended'] = ended == ['b1', 'b2', 'b3'] and error is None
    result = dict(checks=checks, evidence=evidence, error=error, ended=ended)
    (args.work / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
    print(json.dumps(result), flush=True)
    return 0 if all(checks.values()) else 1


if __name__ == '__main__':
    sys.exit(main())
