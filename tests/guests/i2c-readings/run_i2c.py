# SPDX-License-Identifier: GPL-2.0-or-later
"""Read HID-over-I2C touch on an E0 guest, or recheck a saved reading."""

import argparse
import faulthandler
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
GUESTS = HERE.parent / 'guests'
# leg.ps1 runs Python with -I, which leaves the script folder off sys.path.
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(GUESTS))
from i2c_gestures import GESTURES, check_gestures
import qemuguest as q
import run_e0
from rigcore import dialogs, wizard9x

screens = run_e0.screens
NT4_PROFILE = {
    'family': 'nt4', 'layout': 'qwerty', 'vga': 'VGA', 'host_poweroff': True,
    'hw': ['-machine', 'pc', '-cpu', 'pentium', '-m', '128', '-rtc', 'base=localtime'],
}
NT4_MEDIUM = {
    HERE / 'E0SETUP4.CMD': 'E0SETUP4.CMD',
    HERE / 'E0SETNT4.REG': 'E0SETNT4.REG',
    HERE / 'E0POLL4.CMD': 'E0POLL4.CMD',
    HERE / 'ILEG4.CMD': 'E0LEG.CMD',
    HERE.parent / 'tools' / 'RDCOFF.EXE': 'RDCOFF.EXE',
    HERE.parent / 'tools' / 'RDCWAIT.EXE': 'RDCWAIT.EXE',
}
MOUSE_TOOL = HERE.parent / 'bin' / 'IMOUSE.EXE'
PLATMOU_PACKAGE = ('PLATMOU.DRV', 'PLATWHL.EXE', 'PLATMOU.INF')
PACKAGES = {
    'nt': ('plati2c.sys', 'rdchidi.sys', 'PLATI2C.INF', 'RDCHIDI.INF',
           'RDCHIDK.INF', 'RDCHIDM.INF', 'rdcprobe9x.exe', 'TDEVINST.EXE'),
    '9x': ('PLAT.VXD', 'WIN4G.VXD', 'PLATDEV.INF', 'rdcprobe9x.exe',
           *PLATMOU_PACKAGE),
    'nt4': ('plati2c.sys', 'rdchidi.sys', 'PLATI2C.REG', 'RDCHIDI.REG', 'rdcprobe9x.exe'),
}


def serial_block(path, name):
    """Read one complete E0 log block from a serial capture."""
    if not path.is_file():
        return ''
    start = f'E0 LOG-BEGIN {name}\n'
    end = f'\nE0 LOG-END {name}\n'
    _, found, rest = path.read_text(encoding='latin-1').replace('\x00', '').partition(start)
    content, closed, _ = rest.partition(end)
    return content if found and closed else ''


class I2CReading(run_e0.Reading):
    ssdt_name = 'ssdt-i2chid.aml'
    package_files = None
    stage_mouse_tool = True

    def __init__(self, args):
        super().__init__(args, profile=NT4_PROFILE if args.guest == 'nt4' else None)
        self.model_kind = 'mtouch'
        self.probes = {}
        self.probe_start = None
        self.error = None
        self.pci_id = f'PCI\\VEN_8086&DEV_{args.dev_id:04X}'

    def prepare(self):
        os.makedirs(self.shots)
        self.disk = os.path.join(self.dir, 'disk.qcow2')
        fmt = q.image_format(self.qimg, self.a.base)
        q.new_overlay(self.qimg, self.a.base, fmt, self.disk)
        self.medium = os.path.join(self.dir, 'medium')
        medium = Path(self.medium)
        package = medium / 'PKG'
        package.mkdir(parents=True)
        if self.a.guest == 'nt4':
            for source, name in NT4_MEDIUM.items():
                shutil.copyfile(source, medium / name)
        else:
            self.stage_guest(self.medium, None, matrix=True)
            extension = 'BAT' if self.p['family'] == '9x' else 'CMD'
            shutil.copyfile(HERE / f'ILEG.{extension}', medium / f'E0LEG.{extension}')
            shutil.copyfile(self.a.e0cm, medium / 'E0CM.EXE')
            if self.p['family'] == '9x' and self.stage_mouse_tool:
                shutil.copyfile(MOUSE_TOOL, medium / MOUSE_TOOL.name)
        for filename in self.package_files or PACKAGES[self.p['family']]:
            shutil.copyfile(self.a.package / filename, package / filename)
        if self.a.guest != 'nt4':
            (package / 'HWID.TXT').write_bytes((self.pci_id + '\r\n').encode('ascii'))
        shutil.copyfile(self.a.ssdt, Path(self.dir) / self.ssdt_name)
        self.note(f'overlay {self.disk} over {self.a.base} ({fmt})')

    def qemu_args(self, tag):
        args = super().qemu_args(tag)
        args[args.index('-machine') + 1] = 'pc'
        args[args.index('-name') + 1] = 'i2c-' + self.a.guest
        if self.a.guest == '2000' and 'reboot=shutdown' in args:
            # the msgina failure box's Restart reboots the guest; keep QEMU alive through it
            args[args.index('reboot=shutdown')] = 'reboot=reset'
        index = args.index('qemu-xhci,id=xh,p2=4,p3=0')
        del args[index - 1:index + 1]
        if tag != 'setup':
            controller = ('dw-i2c-pci,id=i2c0,bus=pci.0,addr=0x15'
                          f',pci-class=0x{self.a.pci_class:04x},device-id=0x{self.a.dev_id:04x}')
            args += ['-device', controller, '-device',
                     f'i2c-hid,id=tp,bus=i2c0.0,address=0x2c,kind={self.model_kind},desc-reg=0x20',
                     '-acpitable', f'file={self.ssdt_name}']
        return args

    def start(self, tag):
        # start_qemu inherits the process cwd. All other paths are absolute.
        cwd = os.getcwd()
        os.chdir(self.dir)
        try:
            proc = super().start(tag)
        finally:
            os.chdir(cwd)
        if self.a.guest == '2000':
            import threading
            threading.Thread(target=self.msgina_watch, args=(proc,), daemon=True).start()
        return proc

    def msgina_watch(self, proc):
        """The 2000 base can come up at 'The Logon User Interface DLL msgina.dll failed to load' (grey box over
        the blue desktop; Return is Restart): the wwzipleg rig's w2kfix test, run every 20 s while QEMU lives."""
        ppm = os.path.join(self.dir, 'msgina-%d.ppm' % proc.pid)
        while proc.poll() is None:
            time.sleep(20)
            try:
                scr = q.grab(self.qmp, ppm)
                if (scr.w, scr.h) == (800, 600) and all(abs(a - b) < 10 for a, b in zip(scr.px(400, 250), (213, 210, 203))) \
                        and scr.px(50, 580) == scr.px(50, 50) and scr.px(240, 139)[2] > 100:
                    self.note('2000: the msgina failure box: Return (Restart)')
                    q.send_chord(self.qmp, 'ret', self.layout)
                    time.sleep(60)
            except Exception:
                pass

    def nt4_logon(self):
        try:
            self.nt4_logon_keys()
        except (OSError, q.QmpError) as err:
            self.note('nt4: logon keys stopped (guest gone): %s' % err)

    def nt4_logon_keys(self):
        # NT 4.0 base: Begin Logon box, Administrator with the blank password (wwzipleg legrig NT_LOGON)
        q.send_chord(self.qmp, 'ctrl-alt-delete', self.layout)
        time.sleep(3)
        q.send_chord(self.qmp, 'alt-u', self.layout)
        time.sleep(1)
        q.send_text(self.qmp, 'Administrator', self.layout)
        q.send_chord(self.qmp, 'ret', self.layout)
        time.sleep(30)
        q.send_chord(self.qmp, 'ret', self.layout)
        self.note('nt4: logon sent')
        time.sleep(60)

    def nt4_run_box(self, command):
        q.send_chord(self.qmp, 'ctrl-esc', self.layout)
        time.sleep(2)
        q.send_chord(self.qmp, 'r', self.layout)
        time.sleep(2)
        q.send_text(self.qmp, command, self.layout)
        q.send_chord(self.qmp, 'ret', self.layout)

    def setup_boot(self):
        if self.a.guest != 'nt4':
            return super().setup_boot()
        proc = self.start('setup')
        serial = os.path.join(self.dir, 'serial-setup.log')
        try:
            try:
                proc.wait(timeout=120)
            except subprocess.TimeoutExpired:
                pass
            else:
                raise RuntimeError('setup: QEMU exited before the desktop')
            self.nt4_logon()
            self.shot('setup-desktop')
            for letter in ('D', 'E'):
                if letter == 'E':
                    # A wrong drive can leave both an error and the Run dialog open.
                    for _ in range(2):
                        q.send_chord(self.qmp, 'esc', self.layout)
                        time.sleep(1)
                seen = len(q.serial_lines(serial, prefix=''))
                self.nt4_run_box(f'{letter}:\\E0SETUP4.CMD {letter}')
                deadline = time.monotonic() + 90
                while time.monotonic() < deadline:
                    lines = q.serial_lines(serial, prefix='')[seen:]
                    if any('E0 SETUP' in line for line in lines):
                        break
                    if proc.poll() is not None:
                        raise RuntimeError('setup: QEMU exited before the poller was installed')
                    time.sleep(1)
                if any('E0 SETUP OK' in line for line in q.serial_lines(serial, prefix='')):
                    break
                self.shot(f'setup-try-{letter}')
            else:
                raise RuntimeError('E0SETUP4 did not say OK on COM1')
            self.note(f'setup: poller set up from {letter}:')
            time.sleep(3)
            self.nt4_run_box(f'{letter}:\\RDCOFF.EXE off')
            if not self.wait_off(proc):
                raise RuntimeError('the guest did not switch off after the set-up')
            self.note('setup: switched off')
        finally:
            q.stop_qemu(proc, self.qmp)

    def set_frame(self, frame):
        return q.qmp(self.qmp, 'qom-set', {
            'path': '/machine/peripheral/tp', 'property': 'frame', 'value': frame})

    def gesture(self, tag, name):
        if name not in GESTURES or self.probe_start is None:
            raise RuntimeError(f'unexpected gesture request {name}')
        self.note(f'playing {name}')
        record = {'name': name, 'start_ms': round((time.monotonic() - self.probe_start) * 1000)}
        self.probes[tag]['played'].append(record)
        for step in GESTURES[name]:
            if isinstance(step, str):
                try:
                    self.set_frame(step)
                except q.QmpError as err:
                    # the model refuses a frame when its input queue is full: the guest does not read it
                    self.note('frame refused: %s' % err)
                    record['refused'] = str(err)
                    break
            else:
                time.sleep(step)
        record['end_ms'] = round((time.monotonic() - self.probe_start) * 1000)
        # the model's own counters: input reports the guest read, resets, power state, input mode
        state = {}
        for prop in ('reports', 'resets', 'power', 'input_mode'):
            try:
                state[prop] = q.qmp(self.qmp, 'qom-get', {'path': '/machine/peripheral/tp', 'property': prop})
            except Exception as err:
                state[prop] = 'err %s' % err
        record['model'] = state
        self.note('model after %s: %s' % (name, state))
        try:
            self.shot('g-%s' % name)
        except Exception:
            pass

    def wizard_ocr(self, screen):
        png = Path(self.dir) / 'wizard-ocr.png'
        q.write_png(str(png), screen)
        raw = subprocess.check_output(
            ['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
             str(GUESTS / 'rigcore' / 'shake_ocr.ps1'), str(png)], encoding='utf-8', timeout=15)
        return ' '.join(row['text'] for row in json.loads(raw))

    def observe_wizard(self, watcher, screen=None):
        return dialogs.observe(watcher.capture if screen is None else lambda: screen,
                               lambda shot: dialogs.foreground9x(shot, self.wizard_ocr), self.wizard_ocr)

    def wizard_9x(self, watcher, staging):
        """Advance the Add New Hardware wizard and accept its install restart."""
        screen = watcher.capture()
        watcher.check_black_screen(screen)
        if screen is None:
            return
        watcher.check_fatal_exception(screen)
        kind = screens.legacy_dialog98(screen)
        title, *_ = dialogs.foreground9x(screen, None) or ('',)
        if title not in wizard9x.WIZARDS + ('System Settings Change',) and kind not in ('wizard', 'restart'):
            watcher.look9x(screen)
            return
        if staging:
            # first boot: only the files are staged. The wizard of the new device blocks the logon-started poller,
            # so it is escaped (as run_e0 does before an install); the staged INF is used from the next boot on
            watcher.escape98()
            return
        window = self.observe_wizard(watcher, screen)
        page = wizard9x.match(window)
        if page is None and not staging and re.search(r'Floppy\s+disk\s+drives', window.text or '', re.I):
            # the search-locations page: Next with nothing checked searches the hard drive's driver database
            now = time.monotonic()
            if now - getattr(self, 'last_search_next', -999) > 40:
                self.last_search_next = now
                watcher.send_9x('I2C search-locations', q.send_chord, 'ret', self.layout)
                self.note('9x wizard search-locations: ret (direct)')
            return
        if page is None:
            if kind == 'restart' and not staging:
                watcher.look9x(screen)
            return
        if page.name in ('copy-files', 'insert-disk'):
            watcher.look9x(screen)
            return
        wizard = getattr(watcher, 'i2c_wizard', None)
        if page.name in wizard9x.SUBJECT:
            # The I2C controller is the only new PCI device on a reading boot.
            # Its generic heading varies with PCI class and guest version.
            starts, end = wizard9x.SUBJECT[page.name]
            words = ' '.join(window.text.split())
            for phrase in starts:
                match = re.search(r'\b' + phrase + r'\b\s*:?\s*(.*)', words, re.I)
                if match:
                    subject = re.split(end, match[1], maxsplit=1, flags=re.I)[0].strip()
                    if subject and (wizard is None or wizard.subject != subject.casefold()):
                        wizard = watcher.i2c_wizard = wizard9x.Wizard(
                            subject=subject, directory=self.dir, wait_timeout=120,
                            wait_after_driver_ready=True)
                        self.note(f'9x wizard device: {subject}')
                    break
        def refresh():
            return self.observe_wizard(watcher)

        if page.name == 'search-locations' and not staging:
            # the pixel-pinned checkbox check of the shared wizard never matched here: Next with nothing checked
            # searches the hard drive's driver database, where PLATDEV.INF was staged
            now = time.monotonic()
            if now - getattr(self, 'last_search_next', -999) > 40:
                self.last_search_next = now
                watcher.send_9x('I2C search-locations', q.send_chord, 'ret', self.layout)
                self.note('9x wizard search-locations: ret (direct)')
            return

        def press(key):
            if page.name == 'restart':
                watcher.restart_requested = True
            watcher.send_9x('I2C ' + page.name, q.send_chord, key, self.layout)

        if page.name == 'restart' and not staging:
            # ME may render a different Yes focus rectangle from 98 SE.
            if dialogs.guarded_key(window, refresh, press, 'alt-y'):
                self.note('9x wizard restart: Yes')
            return
        if wizard is None or page.name == 'restart':
            return
        options = {}
        if page.name in ('search-choice', 'me-search-choice'):
            options['manual_selected'] = wizard9x.radio_choice(window, page.name)
        if page.name == 'updated-driver':
            options['updated_selected'] = wizard9x.radio_choice(window, page.name)
        if page.name == 'search-locations':
            options['configure_search'] = lambda current, _: wizard9x.default_search(current)
        step = wizard.step(window, refresh, press, **options)
        if step.key:
            self.note(f'9x wizard {step.page}: {step.key} ({step.status})')
        if step.status in ('STUCK', 'INSTALL-ERROR', 'NO-DRIVER'):
            if step.status == 'NO-DRIVER':
                self.note('9x wizard: a device without a driver in the staged files (%s): finished without one' % step.page)
                watcher.i2c_wizard = None
            else:
                raise RuntimeError(f'9x wizard {step.page}: {step.status}')

    def leg(self):
        if self.a.guest == 'nt4':
            return self.nt4_leg()
        is9x = self.p['family'] == '9x'
        for number in range(1, (5 if is9x else 3) + 1):
            tag = f'b{number}'
            self.serial = os.path.join(self.dir, f'serial-{tag}.log')
            self.probe_start = None
            phase = None
            seen = 0
            if is9x and number in (2, 3):
                install_gate = Path(self.medium) / 'PKG' / 'INSTALL.ON'
                if number == 2:
                    install_gate.touch()
                else:
                    install_gate.unlink()
            proc = self.start(tag)
            watcher = screens.Watcher(self.qmp, self.layout, '9x' if is9x else 'xp', self.shots, self.note)
            watcher.prefix = tag + '-'
            watcher.copy_dirs = [r'C:\WINDOWS\INF', *self.copy_dirs_9x()] if is9x else []
            start = time.monotonic()
            last_look = start
            booted = False
            try:
                while True:
                    lines = q.serial_lines(self.serial)
                    for line in lines[seen:]:
                        self.note('guest: ' + line)
                        if line.startswith('E0 BOOT'):
                            booted = watcher.watch_black = True
                        elif line.startswith('E0 PHASE '):
                            phase = int(line.split()[2])
                        elif line == 'E0 WANT quiet':
                            self.note('before controller install: ' + watcher.cancel_fnh())
                        elif line == 'E0 PROBE START':
                            self.probe_start = time.monotonic()
                            screen = watcher.capture()
                            self.probes[tag] = {'played': [], 'size': [screen.w, screen.h] if screen else None}
                        elif line.startswith('E0 WANT gesture '):
                            self.gesture(tag, line.split()[3])
                    seen = len(lines)
                    if 'E0 POWEROFF' in lines:
                        if not self.wait_off(proc):
                            raise RuntimeError(f'{tag}: guest did not complete shutdown')
                        break
                    if proc.poll() is not None:
                        if len(q.serial_lines(self.serial)) > seen:
                            continue
                        if is9x and watcher.restart_requested and proc.returncode == 0:
                            self.note(f'{tag}: wizard restart completed')
                            break
                        raise RuntimeError(f'{tag}: QEMU exited before shutdown (code {proc.returncode})')
                    now = time.monotonic()
                    if now - last_look >= 4 and self.probe_start is None:
                        if is9x:
                            if phase != 1:
                                self.wizard_9x(watcher, staging=number == 1)
                        elif not booted and now - start >= 90:
                            self.note('before poller: ' + watcher.cancel_fnh(2))
                        else:
                            watcher.look()
                        last_look = time.monotonic()
                    if (not booted and now - start > 1500) or now - start > 3600:
                        raise RuntimeError(f'{tag}: timed out waiting for the guest')
                    time.sleep(0.2)
            except (OSError, q.QmpError):
                if is9x and watcher.restart_requested:
                    if proc.wait(timeout=30) != 0:
                        raise
                elif not self.exited_after_poweroff(proc):
                    raise
            finally:
                q.stop_qemu(proc, self.qmp)
            if self.ended():
                return True
            if is9x and 'E0 CHECK package-staged FAIL' in lines:
                raise RuntimeError(f'{tag}: 9x package staging failed')
            if is9x and 'E0 CHECK mouse-binding FAIL' in lines:
                raise RuntimeError(f'{tag}: PLATMOU settings did not persist')
        return False

    def nt4_leg(self):
        for tag in ('b1', 'b2'):
            self.serial = os.path.join(self.dir, f'serial-{tag}.log')
            self.probe_start = None
            seen = 0
            proc = self.start(tag)
            last_line = time.monotonic()
            t_boot = time.monotonic()
            logged = False
            try:
                while True:
                    if not logged and time.monotonic() - t_boot > 110:
                        logged = True
                        if proc.poll() is None and not any('E0 BOOT' in l for l in q.serial_lines(self.serial, prefix='')):
                            import threading
                            threading.Thread(target=self.nt4_logon, daemon=True).start()
                    lines = [l.strip() for l in q.serial_lines(self.serial, prefix='')]
                    if len(lines) > seen:
                        last_line = time.monotonic()
                    for line in lines[seen:]:
                        if line.startswith('E0 '):
                            self.note('guest: ' + line)
                        if line == 'E0 PROBE START':
                            self.probe_start = time.monotonic()
                            screen = self.shot(f'{tag}-probe')
                            self.probes[tag] = {'played': [], 'size': [screen.w, screen.h] if screen else None}
                        elif line.startswith('E0 WANT gesture '):
                            self.gesture(tag, line.split()[3])
                    seen = len(lines)
                    if 'E0 POWEROFF' in lines or any(l.endswith('E0 POWEROFF') for l in lines):
                        try:
                            if not self.wait_off(proc):
                                raise RuntimeError(f'{tag}: guest did not complete shutdown')
                        except (OSError, q.QmpError):
                            pass
                        break
                    if proc.poll() is not None:
                        if len(q.serial_lines(self.serial, prefix='')) > seen:
                            continue
                        raise RuntimeError(f'{tag}: QEMU exited before shutdown (code {proc.returncode})')
                    if time.monotonic() - last_line >= 25 * 60:
                        self.shot(f'{tag}-serial-stall')
                        raise RuntimeError(f'{tag}: no new COM1 line for 25 minutes')
                    time.sleep(0.2)
            except (OSError, q.QmpError) as err:
                import traceback
                self.note('nt4 loop: %s' % traceback.format_exc().replace('\n', ' | '))
                if not any(l.strip().endswith('E0 POWEROFF') for l in q.serial_lines(self.serial, prefix='')):
                    raise
            finally:
                try:
                    q.stop_qemu(proc, self.qmp)
                except (OSError, q.QmpError):
                    pass
            if self.ended():
                return True
        return False

    def finish(self):
        logs = self.logs()
        folder = Path(self.dir) / 'logs'
        folder.mkdir(exist_ok=True)
        for name, content in logs.items():
            if re.fullmatch(r'[\w#-]+', name):
                (folder / (name.replace('#', '_') + '.txt')).write_text(content, encoding='latin-1')
        probe_boot = next(reversed(self.probes), None)
        result = {
            'guest': self.a.guest, 'base': str(self.a.base), 'package': str(self.a.package),
            'hardware_id': self.pci_id, 'pci_class': f'0x{self.a.pci_class:04x}',
            'layout': self.layout, 'boots': self.boots, 'ended': self.ended(), 'error': self.error,
            'probe_boot': probe_boot, 'probes': self.probes, 'lines': self.all_lines(),
            'qemu_args': {tag: self.qemu_args(tag) for tag in ('setup', 'b1')},
        }
        result['gestures'] = saved_checks(Path(self.dir), result)
        path = Path(self.dir) / 'result.json'
        path.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
        print_checks(result['gestures'])
        self.note(f'record written: {path}')


def saved_checks(folder, result):
    boot = result['probe_boot']
    probe = result['probes'].get(boot, {})
    log = serial_block(folder / f'serial-{boot}.log', 'events') if boot else ''
    return check_gestures(log, probe)


def print_checks(checks):
    for name, check in checks.items():
        print(f"{name} {check['status']}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('one', help='run setup and reading boots')
    one.add_argument('--guest', choices=('98se', 'me', '2000', 'xp', 'nt4'), required=True)
    for option in ('base', 'package', 'work', 'qemu', 'ssdt'):
        one.add_argument('--' + option, type=Path, required=True)
    one.add_argument('--e0cm', type=Path, help='required for 98 SE, ME, 2000 and XP')
    one.add_argument('--port', type=int, required=True)
    one.add_argument('--pci-class', type=lambda value: int(value, 0), choices=(0x0c80, 0x1180),
                     default=0x0c80, metavar='{0x0c80,0x1180}')
    one.add_argument('--dev-id', type=lambda value: int(value, 0), choices=(0x9d61, 0x31ac),
                     default=0x9d61, metavar='{0x9d61,0x31ac}')
    one.add_argument('--layout', choices=('qwerty', 'dvorak'))
    check = commands.add_parser('check', help='recheck the serial capture beside a saved result.json')
    check.add_argument('result', type=Path, help='result.json or its folder')
    args = parser.parse_args()
    if args.command == 'check':
        path = args.result / 'result.json' if args.result.is_dir() else args.result
        checks = saved_checks(path.parent, json.loads(path.read_text(encoding='utf-8')))
        print_checks(checks)
        return 0 if all(check['status'] == 'PASS' for check in checks.values()) else 1

    args.qemu = str(args.qemu.resolve())
    if not 5900 <= args.port < 65535:
        one.error('--port must be between 5900 and 65534 (VNC uses the next port)')
    if args.guest == 'nt4':
        if args.layout == 'dvorak':
            one.error('NT4 uses the qwerty layout')
        paths = [args.base, Path(args.qemu), args.ssdt, *NT4_MEDIUM]
        family = 'nt4'
    else:
        if args.e0cm is None:
            one.error('--e0cm is required for this guest')
        paths = [args.base, args.e0cm, Path(args.qemu), args.ssdt]
        family = run_e0.PROFILES[args.guest]['family']
    if family == '9x':
        paths.append(MOUSE_TOOL)
    paths.extend(args.package / name for name in PACKAGES[family])
    missing = [str(path) for path in paths if not path.is_file()]
    if missing:
        one.error('missing files: ' + ', '.join(missing))
    reading = I2CReading(args)
    if Path(reading.dir).exists():
        one.error(f'{reading.dir} already exists')
    ended = False
    try:
        reading.prepare()
        with (Path(reading.dir) / 'stacks.txt').open('w') as stacks:
            faulthandler.dump_traceback_later(900, repeat=True, file=stacks)
            try:
                for attempt in (1, 2, 3):
                    try:
                        reading.setup_boot()
                        break
                    except Exception as err:
                        if attempt == 3:
                            raise
                        # the shared set-up is flaky (a console window or a late desktop withholds a typed
                        # command): note it, put the folder aside and start the guest again from a new overlay
                        reading.note('set-up try %d failed: %s' % (attempt, err))
                        faulthandler.cancel_dump_traceback_later()
                        stacks.close()
                        old_dir = reading.dir
                        reading.finish_quiet = True
                        os.replace(old_dir, old_dir + '-try%d' % attempt)
                        reading = I2CReading(args)
                        reading.prepare()
                        stacks = (Path(reading.dir) / 'stacks.txt').open('w')
                        faulthandler.dump_traceback_later(900, repeat=True, file=stacks)
                ended = reading.leg()
            finally:
                faulthandler.cancel_dump_traceback_later()
    except Exception as error:
        reading.error = str(error)
        if args.guest == '2000' and not reading.phase_seen(1):
            reading.error += ' (Windows 2000 did not reach phase 1 with ACPI enabled)'
        if not Path(reading.dir).is_dir():
            raise
        reading.note('stopped: ' + reading.error)
    finally:
        if Path(reading.dir).is_dir():
            reading.finish()
    return 0 if ended else 1


if __name__ == '__main__':
    sys.exit(main())
