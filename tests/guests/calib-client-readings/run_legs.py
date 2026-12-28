# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the calibration client against RDCTOUCH and the RDCHMON COM2 route."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

from judge import TAP, judge, target_sample

HERE = Path(__file__).resolve().parent
BASES = {'98se': 'w98se-nonusb.qcow2', 'xp': 'winxp-base.qcow2'}
CD = 'win98se-4.10.2222.iso'
QEMU_SHA = 'b8321f779d3aef51c6d3043d0783cd602a19d54d82fff637ddb91efef3605daa'
INSTALL_FILES = ('T9LEG2.BAT', 'T9REG.EXE', 'RDCUDI.EXE', 'RDSLEEP.EXE')
T3_FILES = ('run_t3.py', 'E0CM.EXE', 'gestures.txt', *INSTALL_FILES)


def digest(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def packet(x, y, down):
    # MicroTouch Format Tablet, src/core/touch/core/twser.c.
    return bytes((0xc0 if down else 0x80, x & 127, x >> 7, y & 127, y >> 7))


def check_mailbox(helper, folder):
    # Exercise the staged Win32 helper without starting a client or a VM.
    ready = folder / 'CLMSG.TXT'
    with subprocess.Popen([str(helper), 'run', str(folder / 'missing.exe'), 'CALIBRATE', str(folder)],
                          creationflags=subprocess.CREATE_NO_WINDOW) as child:
        lines = []
        try:
            deadline = time.monotonic() + 10
            while child.poll() is None and time.monotonic() < deadline:
                if ready.is_file():
                    lines.append(ready.read_text(encoding='ascii').strip())
                    ready.unlink()
                time.sleep(.025)
            if (child.poll() != 1 or len(lines) != 2 or
                    lines[0] != 'E0 CLIENT launch CALIBRATE' or
                    lines[1] != 'E0 CLIENT launch-error CALIBRATE 2' or
                    not (folder / 'CLFAIL.ON').is_file() or (folder / 'CLPASS.ON').exists()):
                raise ValueError(f'guest helper mailbox launch failure check: {lines!r}')
        finally:
            if child.poll() is None:
                child.kill()


def case_reading(kind, rig, start_judge):
    parent = rig.T3 if kind == '98se' else rig.Touch
    q = rig.q

    class Reading(parent):
        max_boots = 1 if kind == 'serial' else 2

        def prepare(self):
            rig.run_e0.Reading.prepare(self)
            self.played = []
            self.dialog_count = 0
            self.feed = None

        def stage_guest(self, medium, helper, *, matrix=False):
            super().stage_guest(medium, helper, matrix=True)
            medium = Path(medium)
            if kind == '98se':
                shutil.copyfile(HERE / 'CLIENT.BAT', medium / 'E0LEG.BAT')
                shutil.copyfile(HERE / 'CLRUN.BAT', medium / 'CLRUN.BAT')
                shutil.copyfile(HERE / 'absent.txt', medium / 'CAL.IN')
                for name in INSTALL_FILES:
                    shutil.copyfile(Path(rig.HERE) / name, medium / name)
            else:
                shutil.copyfile(HERE / 'CLIENT.CMD', medium / 'E0LEG.CMD')
            if kind == 'serial':
                (medium / 'SERIAL.ON').touch()

        def install_seen(self):
            return kind != 'xp' or 'E0 CLIENT installed' in self.all_lines()

        def qemu_args(self, tag):
            argv = super().qemu_args(tag)
            if kind == 'serial':
                argv += ['-serial', f'tcp:127.0.0.1:{self.qmp + 2},server=on,wait=off,nodelay=on']
            return argv

        def plug(self, what):
            if kind == 'serial' or what != 'mtouch' or self.plugged:
                raise ValueError('unexpected plug request')
            if self.boots[-1] == 'b1' and kind == '98se':
                fixture = (HERE / 'absent.txt').read_text(encoding='ascii')
                if start_judge.seed_marker(fixture) not in self.all_lines():
                    raise ValueError('missing clean binding check')
            if self.boots[-1] == 'b2':
                first = q.serial_lines(Path(self.dir) / 'serial-b1.log')
                if 'E0 CLIENT installed' not in first or 'E0 POWEROFF' not in first:
                    raise ValueError('first boot did not complete install and request power-off')
            q.qmp(self.qmp, 'device_add', dict(driver='usb-mtouch', id='mt', bus='xh.0', port='1',
                                               mode=0, maxc=5, rate=40, serial='TW0001',
                                               trace=self.boots[-1] == 'b2'))
            self.plugged.add(what)

        def serial_level(self, x, y, down, seconds):
            frame = packet(x, y, down)
            until = time.monotonic() + seconds
            count = 0
            while time.monotonic() < until:
                self.feed.sendall(frame)
                count += 1
                time.sleep(.05)
            return count

        def send_serial(self, x, y, seconds):
            count = self.serial_level(x, y, True, seconds)
            self.feed.sendall(packet(x, y, False))
            return count + 1

        def stream_feed(self):
            count, i = 0, 0
            until = time.monotonic() + 90
            try:
                while not self.stream_stop.is_set() and time.monotonic() < until:
                    count += self.send_serial(6500 + (i % 55) * 18, 4500, .055)
                    i += 1
            except OSError as error:
                self.note(f'COM2 stream feed ended: {error}')
            self.note(f'COM2 stream complete: {count} frames')

        def stop_stream(self):
            thread = getattr(self, 'stream_thread', None)
            if thread:
                self.stream_stop.set()
                thread.join(10)
                self.stream_thread = None

        def on_line(self, line, watcher):
            if line.startswith('E0 CLIENT dialog '):
                self.stop_stream()
                self.note(line)
                self.dialog_count += 1
                shot = Path(self.dir).resolve() / f'client-dialog-{self.dialog_count:02}.ppm'
                try:
                    q.qmp(self.qmp, 'screendump', {'filename': str(shot)}, timeout=2.0)
                except (OSError, q.QmpError) as error:
                    self.note(f'Client dialog screenshot failed: {error}')
                else:
                    self.note(f'Client dialog screenshot: {shot.name}')
                return
            if not line.startswith('E0 CLIENT want '):
                return super().on_line(line, watcher)
            self.note(line)
            if kind != 'serial' and (self.boots[-1] != 'b2' or 'mtouch' not in self.plugged):
                raise ValueError('input requested before measurement boot')
            action, *fields = line.split()[3:]
            if action == 'stream' and kind == 'serial' and not self.played:
                self.feed = socket.create_connection(('127.0.0.1', self.qmp + 2), timeout=5)
                # The helper waits before dismissing the dialog. Continue across COM open and purge.
                first = [packet(6500, 4500, down).hex(' ') for down in (True, False)]
                self.note(f'COM2 TCP {self.qmp + 2}: stream start, first down {first[0]}, up {first[1]}')
                # The helper dismisses the dialog on the guest clock, which runs
                # slower than the host's. Keep the feed going until the client
                # answers (a target request or a dialog) so Start always meets frames.
                self.stream_stop = threading.Event()
                self.stream_thread = threading.Thread(target=self.stream_feed, daemon=True)
                self.stream_thread.start()
                self.played.append(action)
            elif action == 'target':
                self.stop_stream()
                step, x, y, width, height = map(int, fields)
                if step != sum(isinstance(item, int) for item in self.played):
                    raise ValueError('unexpected target sequence')
                raw_x, raw_y = target_sample(step, x, y, width, height,
                                              16383 if kind == 'serial' else 32767)
                if kind == 'serial':
                    # A new capture lease needs a lift before it can use a press.
                    lift = self.serial_level(raw_x, raw_y, False, .30)
                    count = self.send_serial(raw_x, raw_y, 1.5)
                    self.note(f'COM2 target {step}: lift {packet(raw_x, raw_y, False).hex(" ")}'
                              f' x{lift}, down {packet(raw_x, raw_y, True).hex(" ")}'
                              f' x{count - 1}, then lift')
                else:
                    self.play_usb(raw_x, raw_y, 1500, target=True)
                self.played.append(step)
            elif action == 'tap':
                if kind == 'serial':
                    # The monitor resumes the port after the client exits, on the guest clock:
                    # lift first, then hold the touch well past the resume.
                    tap = [round(v * 16383 / 32767) for v in TAP]
                    self.serial_level(*tap, False, .6)
                    self.send_serial(*tap, 1.5)
                else:
                    self.play_usb(*TAP, 180)
                self.played.append(action)
            elif action == 'mouse' and kind == '98se':
                q.hmp(self.qmp, 'mouse_move -100 -80')
                self.played.append(action)
            else:
                raise ValueError('unexpected input request')

        def play_usb(self, x, y, hold, *, target=False):
            # Begin and the first touch after a Reset need an observed lift.
            # A new target can also arrive before the old script reaches its
            # trailing lift.
            script = f'u 1; s; w 250; d 1 {x} {y}; s; w {hold}; u 1; s'
            path = '/machine/peripheral/mt'
            q.qmp(self.qmp, 'qom-set', {'path': path, 'property': 'script', 'value': script})
            self.note(f'QMP accepted {path} script: {script}')

    return Reading


def run_case(args, kind, rig, start_judge):
    reading = case_reading(kind, rig, start_judge)(args)
    q = rig.q
    folder = Path(reading.dir)
    ended, error = False, None
    try:
        reading.prepare()
        reading.setup_boot()
        ended = reading.leg()
    except (Exception, SystemExit) as exc:
        error = str(exc)
    finally:
        if hasattr(reading, 'stop_stream'):
            reading.stop_stream()
        if getattr(reading, 'feed', None):
            reading.feed.close()
    folder.mkdir(parents=True, exist_ok=True)
    b1, b2 = [q.serial_lines(folder / f'serial-b{i}.log') for i in (1, 2)]
    setup, lines = ([], b1) if kind == 'serial' else (b1, b2)
    blocks = {}
    if kind != 'serial':
        reset_at = next((i for i, line in enumerate(lines)
                         if line.startswith('E0 CAL cursor reset ')), len(lines))
        try:
            for phase, section in (('fit', lines[:reset_at]), ('reset', lines[reset_at:])):
                candidates = []
                for name, data in start_judge.snapshots(section).items():
                    (folder / (name if phase == 'fit' else 'reset-' + name)).write_bytes(data)
                    candidate = start_judge.touch_blocks(data)
                    if candidate is not None:
                        candidates.append(candidate)
                if len(candidates) == 1:
                    blocks[phase] = candidates[0]
        except (ValueError, struct.error) as exc:
            error = error or str(exc)
    checks, evidence = judge(kind, setup, lines, getattr(reading, 'played', []),
                             blocks.get('fit'), blocks.get('reset'))
    checks['runner ended'] = ended and error is None
    result = dict(kind=kind, checks=checks, evidence=evidence, error=error)
    (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
    print(json.dumps(result), flush=True)
    return all(checks.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--guest', choices=BASES, required=True)
    for name in ('base', 'qemu', 'work'):
        parser.add_argument('--' + name, required=True)
    parser.add_argument('--cdrom')
    parser.add_argument('--port', type=int, required=True)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    args.reading = 'main'
    args.e0help = args.uac1 = args.layout = None
    root = Path(args.work)
    legacy = args.guest == '98se'
    rig_dir = HERE / ('legacy/touch9x' if legacy else 'nt/touch')
    sys.path.insert(0, str(rig_dir))
    try:
        import start_judge
        rig = __import__('run_t3' if legacy else 'run_touch')
        manifest = json.loads((HERE / 'inputs.json').read_text(encoding='ascii'))
        for name, expected in manifest['sha256'].items():
            if digest(HERE / name) != expected:
                raise ValueError('staged input changed: ' + name)
        args.e0cm = str(rig_dir / 'E0CM.EXE' if legacy else HERE / 'nt/bin/E0CM.EXE')
        qemu = Path(args.qemu)
        need = [Path(args.base), qemu.parent / 'qemu-img.exe', qemu.parent / 'pc-bios/bios-256k.bin',
                Path(args.e0cm)]
        if legacy:
            if not args.cdrom:
                raise ValueError('98 SE requires retail media')
            need.append(Path(args.cdrom))
        for path in need:
            if not path.is_file():
                raise FileNotFoundError(path)
        if digest(qemu) != QEMU_SHA:
            raise ValueError('unexpected USB model QEMU image')
        if legacy and args.check:
            reading = case_reading('98se', rig, start_judge)(args)
            with tempfile.TemporaryDirectory(prefix='client-medium-', dir=HERE.parent) as folder:
                reading.stage_guest(folder, reading.guest_helper())
                medium = Path(folder)
                shutil.copyfile(args.e0cm, medium / 'E0CM.EXE')
                shutil.copytree(HERE / 'pkg9x', medium / 'PKG')
                for name in (*INSTALL_FILES, 'CAL.IN', 'E0LEG.BAT', 'E0POLL.BAT',
                             'E0SEND.BAT', 'E0EXIT.BAT', 'CLRUN.BAT', 'E0CM.EXE', 'PKG/CLIENTLG.EXE',
                             'PKG/RDCHCF32.EXE', 'PKG/RDCTCH9X.INF', 'PKG/RDCTCH9X.SYS'):
                    if not (medium / name).is_file():
                        raise FileNotFoundError(medium / name)
                if (medium / 'E0LEG.CMD').exists():
                    raise ValueError('unexpected NT entry point on 98 SE medium')
                check_mailbox(medium / 'PKG/CLIENTLG.EXE', medium)
    except (ImportError, ValueError, OSError) as exc:
        print(f'input error: {exc}', flush=True)
        return 4
    if args.check:
        print(f'check ok: {args.guest}, {len(manifest["sha256"])} staged files', flush=True)
        return 0
    if not 5900 <= args.port <= 65533:
        parser.error('a queue port block is required')
    root.mkdir(parents=True, exist_ok=False)
    results = {}
    for kind in (('98se',) if legacy else ('xp', 'serial')):
        args.work = str(root / kind)
        args.package = str(HERE / ('pkg9x' if legacy else 'pkgxp' if kind == 'xp' else 'pkgserial'))
        results[kind] = run_case(args, kind, rig, start_judge)
    (root / 'result.json').write_text(json.dumps(results, indent=2) + '\n', encoding='ascii')
    return 0 if all(results.values()) else 1


if __name__ == '__main__':
    sys.exit(main())
