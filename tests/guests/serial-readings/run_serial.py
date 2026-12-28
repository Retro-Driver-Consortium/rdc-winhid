# SPDX-License-Identifier: GPL-2.0-or-later
"""Read serial touch on NT 3.1, 3.5, 3.51 or 4.0, or judge a saved run."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import shutil
import socket
import struct
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from serial_judge import PHASES, POWEROFF_LIMITS, judge


def _profile(family, cpu, memory, boot_seconds, extra=()):
    return {
        'family': family, 'layout': 'qwerty', 'vga': 'VGA', 'boot_seconds': boot_seconds,
        'hw': ['-machine', 'pc', '-cpu', cpu, '-m', memory, '-rtc', 'base=localtime', *extra],
    }


# NT 3.x: the processors, memory and seconds to the logon prompt of the
# earlier NT 3.x Program Manager legs on the same bases. NT 3.51 also takes
# the machine options of rdc-usb-windows tests/guests/nt/ntvm.py SYSTEMS (no
# local APIC, -icount), with which the queue's TCG boxes have run this base.
PROFILES = {
    'nt4': _profile('nt4', 'pentium', '128', 105),
    'nt31': _profile('nt3', '486', '32', 60),
    'nt35': _profile('nt3', 'pentium', '64', 100),
    'nt351': _profile('nt3', 'pentium,-apic', '64', 100, ('-icount', 'shift=auto,sleep=on')),
}
PROFILE = PROFILES['nt4']

# The medium files per family: NT 4.0 runs SPROBE.CMD, which imports the
# registry files with regedit and shuts down with RDCOFF.EXE. NT 3.x has no
# regedit import and RDCOFF's runtime does not load on NT 3.1, so SPROBE.EXE
# runs the whole boot there and writes RDCTSER.INI itself.
MEDIUM = {'nt4': ('SERIAL.REG', 'SPROBE.EXE', 'RDCOFF.EXE'), 'nt3': ('SPROBE.EXE',)}
PACKAGE = {'nt4': ('RDCTSER.SYS', 'RDCTSER.REG', 'RDCTSER.INI'), 'nt3': ('RDCTSER.SYS', 'RDCTSER.INI')}

# The shutdown message in each system's 640x480 VGA capture: the rows and
# columns of the message glyphs, without the pointer, dialog chrome or
# palette, and the SHA-256 of their dark-pixel mask.
SAFE_SCREENS = {
    'nt4': {'rows': (164, 180), 'columns': (242, 430),
            'sha256': 'd90653e7f7298d28c3a4df87e09851c1ea718b900a1387965b11ac2f636fe496'},
    # The three NT 3.x systems draw the same message box.
    **{system: {'rows': (166, 184), 'columns': (228, 456),
                'sha256': '1b49103b1a62efa59a4d2488f8e47739be72808117adbc3841c7cee2d44a98e2'}
       for system in ('nt31', 'nt35', 'nt351')},
}


def smartset(x, y, touch):
    # Same status, pressure and checksum as pk_elo in the serial host fixture.
    report = struct.pack('<2sBHHH', b'UT', 1 if touch else 4, x, y, 0x80)
    return report + bytes([(0xaa + sum(report)) & 255])


def packets(phase):
    if phase == 'tap':
        yield smartset(1500, 1700, True)
        yield smartset(1500, 1700, False)
    elif phase == 'drag':
        for step in range(13):
            yield smartset(1000 + step * 150, 1100 + step * 1400 // 12, True)
        yield smartset(2800, 2500, False)
    else:
        raise ValueError(phase)


def read_log(path):
    if path.is_file():
        return path.read_text(encoding='ascii', errors='replace').replace('\x00', '')
    return ''


class Screen:
    def __init__(self, w, h, rgb):
        self.w, self.h, self.rgb = w, h, rgb


def read_ppm(path):
    """A binary PPM (P6, maximum 255) as saved from QEMU's screendump."""
    data = Path(path).read_bytes()
    fields, i = [], 0
    while len(fields) < 4:
        while i < len(data) and data[i:i + 1].isspace():
            i += 1
        if data[i:i + 1] == b'#':
            while i < len(data) and data[i] != 10:
                i += 1
            continue
        start = i
        while i < len(data) and not data[i:i + 1].isspace():
            i += 1
        if start == i:
            raise ValueError('truncated PPM header')
        fields.append(data[start:i])
    if fields[0] != b'P6' or fields[3] != b'255':
        raise ValueError('not an 8-bit P6 PPM')
    w, h = int(fields[1]), int(fields[2])
    rgb = data[i + 1:i + 1 + w * h * 3]
    if len(rgb) != w * h * 3:
        raise ValueError('truncated PPM pixels')
    return Screen(w, h, rgb)


def write_ppm(path, screen):
    Path(path).write_bytes(b'P6 %d %d 255\n' % (screen.w, screen.h) + bytes(screen.rgb))


def glyphs(screen, rows, columns):
    """SHA-256 of the dark-pixel mask of a box of the screen."""
    stride = screen.w * 3
    dark = bytes(red < 64 for y in range(*rows)
                 for red in screen.rgb[y * stride + columns[0] * 3:y * stride + columns[1] * 3:3])
    return sha256(dark).hexdigest()


def verified(folder, system, poweroff):
    """The poweroff entries whose saved shutdown screen shows the system's
    message. The rig saves the capture it matched, and a saved safe-screen
    entry without a matching one does not count. The first NT 3.x readings, made before
    the message was recorded, say safe-screen-unverified: their saved
    screens decide too."""
    if not isinstance(poweroff, dict):
        return poweroff
    result = {}
    for tag, observation in poweroff.items():
        if isinstance(observation, dict) and observation.get('outcome') in (
                'safe-screen', 'safe-screen-unverified'):
            capture = folder / 'screens' / f'{tag}-shutdown.ppm'
            try:
                shown = safe_screen(read_ppm(capture), system)
            except (OSError, ValueError):
                shown = False
            if not shown:
                continue
            observation = dict(observation, outcome='safe-screen')
        result[tag] = observation
    return result


def check(folder, played, poweroff=None, system='nt4'):
    checks = judge(read_log(folder / 'serial-control.log'),
                   read_log(folder / 'serial-reading.log'), played,
                   verified(folder, system, poweroff), system=system)
    expected = b''.join(packet for phase in PHASES for packet in packets(phase))
    for tag in ('control', 'reading'):
        capture = folder / f'com1-{tag}.bin'
        checks[f'{tag}-capture'] = capture.is_file() and capture.read_bytes() == expected
    return checks


def safe_screen(screen, system='nt4'):
    """Match the shutdown message in the system's Standard PC VGA capture."""
    spec = SAFE_SCREENS.get(system)
    if not spec or (screen.w, screen.h) != (640, 480):
        return False
    return glyphs(screen, spec['rows'], spec['columns']) == spec['sha256']


def wait_poweroff(proc, started, sample, save, system='nt4'):
    """Observe shutdown before the caller stops QEMU."""
    deadline = started + POWEROFF_LIMITS[system]
    last = None
    while time.monotonic() < deadline:
        code = proc.poll()
        now = time.monotonic()
        if code is None:
            screen = sample(deadline)
            code = proc.poll()
            now = time.monotonic()
        if now > deadline:
            break
        if code is not None:
            return {'outcome': 'exited', 'exit_code': code, 'elapsed_seconds': now - started}
        if screen is not None:
            last = screen
            if safe_screen(screen, system):
                save(screen)
                return {'outcome': 'safe-screen', 'elapsed_seconds': now - started}
        time.sleep(max(0, min(1, deadline - time.monotonic())))
    if last is not None:
        save(last)
    return {'outcome': 'timeout', 'elapsed_seconds': time.monotonic() - started}


def medium_files(system):
    """The medium's top-level and PKG files for a system, by family."""
    family = PROFILES[system]['family']
    return MEDIUM[family], PACKAGE[family]


def run(args):
    sys.path.insert(0, str(args.shared))
    import qemuguest as q
    import run_e0

    system = args.system
    profile = PROFILES[system]
    nt3 = profile['family'] == 'nt3'

    class SerialReading(run_e0.Reading):
        def prepare(self):
            Path(self.shots).mkdir(parents=True)
            self.disk = str(Path(self.dir) / 'disk.qcow2')
            q.new_overlay(self.qimg, args.base, q.image_format(self.qimg, args.base), self.disk)
            self.medium = str(Path(self.dir) / 'medium')
            medium = Path(self.medium)
            package = medium / 'PKG'
            package.mkdir(parents=True)
            top, packaged = medium_files(system)
            for name in top:
                source = HERE / name if name == 'SERIAL.REG' else args.package / name
                shutil.copyfile(source, medium / name)
            if not nt3:
                # RDCOFF's default (EWX_SHUTDOWN) reaches the Standard PC dialog.
                # EWX_POWEROFF can reset this guest instead.
                probe = (HERE / 'SPROBE.CMD').read_bytes()
                (medium / 'SPROBE.CMD').write_bytes(probe.replace(b'RDCOFF.EXE off', b'RDCOFF.EXE'))
            for name in packaged:
                shutil.copyfile(args.package / name, package / name)

        def qemu_args(self, tag):
            command = super().qemu_args(tag)
            index = command.index('qemu-xhci,id=xh,p2=4,p3=0')
            del command[index - 1:index + 1]
            # A guest reset must not turn into a successful process exit.
            index = command.index('reboot=shutdown')
            del command[index - 1:index + 1]
            index = command.index('-serial')
            port = self.qmp + 2
            command[index:index] = [
                '-chardev', f'socket,id=touch,host=127.0.0.1,port={port},server=on,wait=off',
                '-serial', 'chardev:touch']
            return command

        def key(self, key):
            q.send_chord(self.qmp, key, self.layout)

        def type_run(self, command):
            if nt3:
                # Program Manager: File, Run.
                self.key('alt-f')
                time.sleep(2)
                self.key('r')
                time.sleep(3)
                q.send_text(self.qmp, command, self.layout, gap=.15)
            else:
                self.key('ctrl-esc')
                time.sleep(2)
                self.key('r')
                time.sleep(2)
                q.send_text(self.qmp, command, self.layout)
            self.key('ret')

        def logon(self, first):
            if nt3:
                # The logon of the earlier NT 3.x legs on these bases; only
                # the first logon of the overlay takes the extra Enter.
                self.key('ctrl-alt-delete')
                time.sleep(4)
                self.key('alt-u')
                q.send_text(self.qmp, 'Administrator', self.layout, gap=.15)
                self.key('ret')
                time.sleep(32)
                if first:
                    self.key('ret')
                time.sleep(15)
                return
            self.key('ctrl-alt-delete')
            time.sleep(3)
            self.key('alt-u')
            q.send_text(self.qmp, 'Administrator', self.layout)
            self.key('ret')
            time.sleep(30)
            self.key('ret')
            time.sleep(25)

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
                # A guest soft-off can close QMP before the process exits.
                return None

        def start_probe(self, proc, log, tag):
            if nt3:
                letters, seconds, escapes = 'DEFG', 25, 1
            else:
                letters, seconds, escapes = 'DE', 30, 2
            for letter in letters:
                if nt3:
                    self.type_run(f'{letter}:\\SPROBE.EXE run {letter} {tag}')
                else:
                    self.type_run(f'{letter}:\\SPROBE.CMD {letter} {tag}')
                deadline = time.monotonic() + seconds
                while time.monotonic() < deadline:
                    if f'E0 SERIAL BOOT {tag}' in read_log(log):
                        return
                    if proc.poll() is not None:
                        raise RuntimeError(f'{tag}: guest exited before probe')
                    time.sleep(0.1)
                self.shot(f'{tag}-medium-{letter}')
                for _ in range(escapes):
                    self.key('esc')
                    time.sleep(2 if nt3 else 0.5)
            raise RuntimeError(f'{tag}: no probe startup on COM2')

        def boot(self, tag, played):
            port = self.qmp + 2
            if not q.port_free(port):
                raise RuntimeError(f'COM1 socket port {port} is in use')
            proc = self.start(tag)
            log = Path(self.dir) / f'serial-{tag}.log'
            try:
                with socket.create_connection(('127.0.0.1', port), timeout=4) as serial:
                    time.sleep(profile['boot_seconds'])
                    self.logon(tag == 'control')
                    self.shot(tag + '-desktop')
                    self.start_probe(proc, log, tag)

                    deadline = time.monotonic() + (180 if nt3 else 90)
                    while time.monotonic() < deadline:
                        lines = read_log(log).splitlines()
                        if 'E0 SERIAL POWEROFF' in lines:
                            started = time.monotonic()
                            if tag == 'control' and 'E0 SERIAL INSTALLED' not in lines:
                                raise RuntimeError('install did not finish')

                            def save(screen):
                                q.write_png(str(Path(self.shots) / f'{tag}-safe-screen.png'), screen)
                                write_ppm(Path(self.shots) / f'{tag}-shutdown.ppm', screen)

                            return wait_poweroff(proc, started, self.shutdown_sample, save, system)
                        for phase in PHASES:
                            if phase not in played and any(line.startswith(f'begin {phase} ') for line in lines):
                                if any(line.startswith(f'end {phase} ') for line in lines):
                                    raise RuntimeError(f'{tag}: missed {phase} window')
                                with (Path(self.dir) / f'com1-{tag}.bin').open('ab') as record:
                                    for packet in packets(phase):
                                        serial.sendall(packet)
                                        record.write(packet)
                                        time.sleep(0.055)
                                played.append(phase)
                                self.note(f'{tag}: played {phase}')
                        if 'E0 SERIAL FAILED' in lines or proc.poll() is not None:
                            raise RuntimeError(f'{tag}: probe or install failed')
                        time.sleep(0.1)
                    raise RuntimeError(f'{tag}: timed out waiting for probe or shutdown')
            finally:
                q.stop_qemu(proc, self.qmp)

    args.guest, args.layout = system, None
    reading = SerialReading(args, profile=profile)
    folder = Path(reading.dir)
    played = {}
    poweroff = {}
    error = None
    try:
        reading.prepare()
        for tag in ('control', 'reading'):
            played[tag] = []
            observation = reading.boot(tag, played[tag])
            poweroff[tag] = observation
            if observation['outcome'] == 'timeout':
                raise RuntimeError(f'{tag}: Windows shutdown timed out')
            if observation.get('exit_code', 0) != 0:
                raise RuntimeError(f"{tag}: QEMU exited with code {observation['exit_code']}")
    except Exception as exc:
        error = str(exc)
        print(error, file=sys.stderr)
    result = {'system': system, 'error': error, 'played': played, 'poweroff': poweroff,
              'checks': check(folder, played, poweroff, system)}
    (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
    print(json.dumps(result, indent=2))
    return int(error is not None or not all(result['checks'].values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('one')
    for name in ('base', 'package', 'shared', 'work', 'qemu'):
        one.add_argument('--' + name, type=Path, required=True)
    one.add_argument('--port', type=int, required=True)
    one.add_argument('--system', choices=sorted(PROFILES), default='nt4')
    saved = commands.add_parser('check')
    saved.add_argument('folder', type=Path)
    mask = commands.add_parser('glyphs', help='print the SAFE_SCREENS digest of a box of a saved PPM')
    mask.add_argument('ppm', type=Path)
    for name in ('top', 'bottom', 'left', 'right'):
        mask.add_argument(name, type=int)
    args = parser.parse_args()
    if args.command == 'one':
        return run(args)
    if args.command == 'glyphs':
        screen = read_ppm(args.ppm)
        if not (0 <= args.top < args.bottom <= screen.h and 0 <= args.left < args.right <= screen.w):
            parser.error(f'box outside the {screen.w}x{screen.h} screen')
        print(f'{screen.w}x{screen.h} rows ({args.top}, {args.bottom}) columns ({args.left}, {args.right}) '
              + glyphs(screen, (args.top, args.bottom), (args.left, args.right)))
        return 0
    result = json.loads((args.folder / 'result.json').read_text(encoding='ascii'))
    system = result.get('system', 'nt4')
    if system not in PROFILES:
        parser.error(f'unknown system {system!r} in result.json')
    checks = check(args.folder, result['played'], result.get('poweroff'), system)
    print(json.dumps(checks, indent=2))
    return int(result['error'] is not None or not all(checks.values()))


if __name__ == '__main__':
    sys.exit(main())
