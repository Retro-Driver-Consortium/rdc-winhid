# SPDX-License-Identifier: GPL-2.0-or-later
"""Calibrate a skewed serial panel on NT 3.1, 3.5, 3.51 or 4.0 with RDCTSER."""

import argparse
import json
from pathlib import Path
import shutil
import socket
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / 'serial-readings'))
import calpanel
from run_serial import PROFILES, read_log, wait_poweroff, write_ppm

BOOTS = {'cal': ('install', 'calibrate', 'kept'),
         'auto': ('install', 'fenced', 'calibrate', 'kept'),
         'noframes': ('install', 'noframes')}


# Exit code of a run whose probes passed: the pictures are still to be read.
PICTURES_OWED = 3
# Picture under screens/ and what it has to show.
_CAL = {'calibrate-preview': 'the result check of the calibration',
        'calibrate-saved': 'Calibration saved.',
        'kept-reset': 'Another pointer is needed to reset this screen. Calibrate it instead.',
        'kept-target-1': 'the second target, before Esc',
        'kept-abandoned': 'the desktop: the capture ended'}
PICTURES = {'cal': _CAL, 'auto': _CAL,
            'noframes': {'noframes-checked-0': 'No valid frames.'}}


def client(system):
    return 'RDCHCFN.EXE' if system in ('nt31', 'nt35') else 'RDCHCF32.EXE'


def run(args):
    sys.path.insert(0, str(args.shared))
    import qemuguest as q
    import run_e0

    system = args.system
    profile = PROFILES[system]
    nt3 = profile['family'] == 'nt3'

    class Reading(run_e0.Reading):
        def prepare(self):
            Path(self.shots).mkdir(parents=True)
            self.disk = str(Path(self.dir) / 'disk.qcow2')
            q.new_overlay(self.qimg, args.base, q.image_format(self.qimg, args.base), self.disk)
            self.medium = str(Path(self.dir) / 'medium')
            medium = Path(self.medium)
            (medium / 'PKG').mkdir(parents=True)
            for name in ('SPROBE.EXE', client(system)):
                shutil.copyfile(args.package / name, medium / name)
            for name in ('RDCTSER.SYS', 'RDCTSER.INI'):
                shutil.copyfile(args.package / name, medium / 'PKG' / name)

        def qemu_args(self, tag):
            command = super().qemu_args(tag)
            index = command.index('qemu-xhci,id=xh,p2=4,p3=0')
            del command[index - 1:index + 1]
            index = command.index('reboot=shutdown')
            del command[index - 1:index + 1]
            index = command.index('-serial')
            command[index:index] = [
                '-chardev', f'socket,id=touch,host=127.0.0.1,port={self.qmp + 2},server=on,wait=off',
                '-serial', 'chardev:touch']
            return command

        def key(self, key, wait=2):
            q.send_chord(self.qmp, key, self.layout)
            time.sleep(wait)

        def type_run(self, command):
            if nt3:
                self.key('alt-f')
                self.key('r', 3)
            else:
                self.key('ctrl-esc')
                self.key('r')
            q.send_text(self.qmp, command, self.layout, gap=.15)
            self.key('ret')

        def logon(self, first):
            self.key('ctrl-alt-delete', 4)
            self.key('alt-u')
            q.send_text(self.qmp, 'Administrator', self.layout, gap=.15)
            self.key('ret', 32 if nt3 else 30)
            if not nt3 or first:
                self.key('ret')
            time.sleep(15 if nt3 else 25)

        def shutdown_sample(self, deadline):
            path = str(Path(self.dir) / 'g.ppm')
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return None
            try:
                q.qmp(self.qmp, 'screendump', {'filename': path},
                      transaction_timeout=min(2, remaining))
                return q.read_ppm(path)
            except (OSError, q.QmpError, ValueError, IndexError):
                return None

        def send(self, packets):
            for packet in packets:
                self.serial.sendall(packet)
                time.sleep(0.055)

        def screen(self):
            path = str(Path(self.dir) / 'now.ppm')
            q.qmp(self.qmp, 'screendump', {'filename': path})
            return Path(path).read_bytes()

        def settle(self, before=None, seconds=40):
            """Wait for a screen that stands still and, with before, differs
            from it. A program that shows nothing fails the run here."""
            deadline = time.monotonic() + seconds
            while time.monotonic() < deadline:
                first = self.screen()
                time.sleep(1.5)
                if first == self.screen() and first != before:
                    return first
            raise RuntimeError('the screen did not change')

        def probe(self, proc, log, command, quiet=False):
            """Run the probe (it types the command), touch in its windows, and
            wait for the end of this run."""
            before = read_log(log).count('probe-end')
            start = len(read_log(log))
            drive = None
            for letter in 'DEFG' if nt3 else 'DE':
                self.type_run(command.format(d=letter))
                deadline = time.monotonic() + 30
                while time.monotonic() < deadline:
                    if 'begin tap ' in read_log(log)[start:] or 'serialcomm' in read_log(log)[start:]:
                        drive = letter
                        break
                    time.sleep(0.2)
                if drive:
                    break
                self.shot(f'medium-{letter}')
                self.key('esc')
            if not drive:
                raise RuntimeError('no probe on COM2')
            self.drive = drive
            played = []
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline:
                text = read_log(log)
                for name in ('tap', 'drag'):
                    if name not in played and f'begin {name} ' in text[start:]:
                        time.sleep(0.3)
                        if not quiet:
                            self.send(calpanel.phase(name))
                        played.append(name)
                if text.count('probe-end') > before:
                    return
                if proc.poll() is not None:
                    raise RuntimeError('guest exited during a probe')
                time.sleep(0.1)
            raise RuntimeError('probe did not finish')

        def calibrate_screen(self, tag, frames=True, abandon=False, checks=1):
            """The calibration program by keyboard alone, with a picture of
            every step."""
            before = self.screen()
            self.type_run(f'{self.drive}:\\{client(system)} /CALIBRATE')
            shown = self.settle(before)
            self.shot(tag + '-open')
            for check in range(checks):
                # "Touch and move on the screen to check the serial stream."
                self.key('ret', 0.3)
                if frames:
                    self.send(calpanel.touch(0.4, 0.4, 30) + calpanel.touch(0.6, 0.5, 30))
                # The check takes two seconds; the next box can follow late.
                time.sleep(10)
                shown = self.settle()
                self.shot(f'{tag}-checked-{check}')
            if not frames:
                self.key('ret', 4)
                self.shot(tag + '-closed')
                return
            self.key('ret', 1)  # Press Enter to start.
            shown = self.settle(shown)
            for index in range(4):
                self.shot(f'{tag}-target-{index}')
                if abandon and index == 1:
                    self.key('esc', 4)
                    self.shot(tag + '-abandoned')
                    return
                self.send(calpanel.target(index))
                time.sleep(4)
                shown = self.settle(shown)
            self.shot(tag + '-preview')
            self.key('a', 3)
            self.settle(shown)
            self.shot(tag + '-saved')
            self.key('ret', 3)

        def reset(self, tag):
            before = self.screen()
            self.type_run(f'{self.drive}:\\{client(system)} /RESET')
            self.settle(before)
            self.shot(tag + '-reset')
            self.key('ret', 3)
            self.shot(tag + '-reset-closed')

        def boot(self, tag, mode):
            port = self.qmp + 2
            if not q.port_free(port):
                raise RuntimeError(f'COM1 socket port {port} is in use')
            proc = self.start(tag)
            log = Path(self.dir) / f'serial-{tag}.log'
            try:
                with socket.create_connection(('127.0.0.1', port), timeout=4) as serial:
                    self.serial = serial
                    time.sleep(profile['boot_seconds'])
                    self.logon(tag == 'install')
                    self.shot(tag + '-desktop')
                    probe = '{d}:\\SPROBE.EXE probe'
                    last = '{d}:\\SPROBE.EXE run {d} reading'
                    if tag == 'install':
                        # In the auto reading the driver has to find the controller.
                        touch = ' "COM1 9600 auto"' if mode == 'auto' else ''
                        self.probe(proc, log, '{d}:\\SPROBE.EXE run {d} control' + touch)
                    else:
                        auto = mode == 'auto'
                        if auto and tag == 'kept':
                            # The touch that is detected moves nothing.
                            self.send(calpanel.touch(0.5, 0.5))
                            time.sleep(1)
                        # In the auto reading the calibration starts with no
                        # controller detected, so nothing is sent before it.
                        self.probe(proc, log, probe, quiet=auto and tag == 'calibrate')
                        if tag == 'fenced':
                            pass  # Detected now, and still without a fit.
                        elif tag == 'calibrate':
                            # Undetected: one check finds it, one verifies.
                            self.calibrate_screen(tag, checks=2 if auto else 1)
                        elif tag == 'noframes':
                            self.calibrate_screen(tag, frames=False)
                        else:
                            self.reset(tag)
                            self.probe(proc, log, probe)
                            self.calibrate_screen(tag, abandon=True, checks=0)
                        self.probe(proc, log, last)
                    deadline = time.monotonic() + 180
                    while time.monotonic() < deadline:
                        lines = read_log(log).splitlines()
                        if 'E0 SERIAL FAILED' in lines:
                            raise RuntimeError(f'{tag}: probe or install failed')
                        if 'E0 SERIAL POWEROFF' in lines:
                            def save(screen):
                                write_ppm(Path(self.shots) / f'{tag}-shutdown.ppm', screen)

                            return wait_poweroff(proc, time.monotonic(), self.shutdown_sample,
                                                 save, system)
                        time.sleep(0.2)
                    raise RuntimeError(f'{tag}: no shutdown')
            finally:
                q.stop_qemu(proc, self.qmp)

    args.guest, args.layout = system, None
    reading = Reading(args, profile=profile)
    folder = Path(reading.dir)
    error = None
    poweroff = {}
    try:
        reading.prepare()
        for tag in BOOTS[args.mode]:
            poweroff[tag] = reading.boot(tag, args.mode)
            if poweroff[tag]['outcome'] == 'timeout':
                raise RuntimeError(f'{tag}: Windows shutdown timed out')
            if poweroff[tag].get('exit_code', 0) != 0:
                raise RuntimeError(f"{tag}: QEMU exited with code {poweroff[tag]['exit_code']}")
    except Exception as exc:
        error = str(exc)
        print(error, file=sys.stderr)
    checks = calpanel.judge({tag: read_log(folder / f'serial-{tag}.log') for tag in BOOTS[args.mode]})
    # What the program's boxes say is not on any port: those pictures are
    # part of the reading, and the run is no pass until they are read.
    result = {'system': system, 'mode': args.mode, 'error': error, 'poweroff': poweroff,
              'checks': checks, 'pictures_to_read': PICTURES[args.mode]}
    (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
    print(json.dumps(result, indent=2))
    if error is not None or not all(checks.values()):
        return 1
    return PICTURES_OWED


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('base', 'package', 'shared', 'work', 'qemu'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--port', type=int, required=True)
    parser.add_argument('--system', choices=sorted(PROFILES), default='nt4')
    parser.add_argument('--mode', choices=sorted(BOOTS), default='cal')
    return run(parser.parse_args())


if __name__ == '__main__':
    sys.exit(main())
