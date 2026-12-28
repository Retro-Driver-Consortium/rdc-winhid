# SPDX-License-Identifier: GPL-2.0-or-later
"""Read a USB game pad on Windows 98, 98 SE and Me as the 98-me SETUP.EXE
installs it (record 0033 section 5), with the pad simulator rdcupdem.py.

  run_pad9x.py stage --stage DIR --kit KIT --shared RIG/guests --watcom DIR --joytest EXE [--rde9 COM]
  run_pad9x.py one --base IMG --package DIR --shared DIR --work DIR --qemu EXE --port N --guest 98fe|98se|me
                   [--cdrom ISO] [--present]

A UHCI controller is there from the first start, and the pad through
usbredir from the second: Setup installs first and the pad is plugged later.
With --present the pad is there before Setup runs. JOYTEST.EXE reads WinMM:
every button, both ends of every axis and the hat. Then the pad is unplugged
and plugged again, and the kit is removed.
"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
for folder in (HERE, HERE.parent / 'rdchid-readings'):
    if folder.is_dir():
        sys.path.insert(0, str(folder))
from judge import Capture
from run_rdchid import serial_text
from run_usbtouch9x import e9ify

GUESTS = ('98se', 'me', '98fe')
BOOTS = ('first', 'install', 'plugged', 'used', 'replug', 'remove', 'removed')
SETUP = {'install': r'%XC%:\KIT1\98-me\SETUP.EXE /yes /nopause /ADD:GAMEPAD',
         'remove': r'C:\RDCHID\SETUP.EXE /uninstall /yes /nopause'}
JOY = {'used': ('used',), 'replug': ('before', 'after')}
KEYS = {'enum-usb': r'HKEY_LOCAL_MACHINE\Enum\USB', 'enum-hid': r'HKEY_LOCAL_MACHINE\Enum\HID',
        'class-hid': r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HID',
        'class-hidclass': r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HIDClass',
        'joystick': r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\MediaResources\joystick',
        'dyn': r'HKEY_DYN_DATA\Config Manager\Enum'}
CD = {'98se': [r'E:\WIN98'], 'me': [r'C:\WINDOWS\OPTIONS\INSTALL'], '98fe': [r'C:\WIN98']}


def batch(tag, seconds, pad_layout=None):
    body = []

    def send(label, path):
        body.append(f'call %XC%:\\E0SEND.BAT {label} {path}')

    def joytest(name):
        path = r'C:\E0\JOY.TXT'
        body.extend((f'if exist {path} del {path}', 'echo E0 WANT answer>COM1',
                     f'start /w %XC%:\\JOYTEST.EXE {seconds} {path}', 'echo E0 WANT no-answer>COM1'))
        send(f'joy-{name}', path)

    body.append(f'%RS% delay {180000 if tag in ("first", "plugged", "removed") else 60000}')   # the wizards, answered by the host
    if tag in SETUP:
        body.extend((r'if exist C:\E0\SETUP.LOG del C:\E0\SETUP.LOG',
                     rf'start /w {SETUP[tag]} /log C:\E0\SETUP.LOG'))
        for code in range(6, 0, -1):
            body.append(f'if errorlevel {code} goto x{code}')
        body.extend(('echo E0 EXIT setup =0 >COM1', 'goto exited'))
        for code in range(6, 0, -1):
            body.extend((f':x{code}', f'echo E0 EXIT setup ={code} >COM1', 'goto exited'))
        body.append(':exited')
        send('setup-log', r'C:\E0\SETUP.LOG')
        body.append('%RS% delay 20000')
    names = JOY.get(tag, ())
    if names:
        joytest(names[0])
    if tag == 'replug':
        body.extend(('echo E0 WANT unplug>COM1', '%RS% delay 20000', 'echo E0 WANT plug>COM1', '%RS% delay 45000'))
        joytest(names[1])
    if tag == 'removed':                # with the driver gone, Windows meets the pad as a new device
        body.extend(('echo E0 WANT unplug>COM1', '%RS% delay 20000', 'echo E0 WANT plug>COM1', '%RS% delay 120000'))
    for label, key in KEYS.items():
        path = r'C:\E0\KEY.REG'
        body.extend((f'if exist {path} del {path}', f'start /w regedit /e {path} "{key}"', '%RS% delay 1500'))
        send(label, path)
    if tag == 'plugged' and pad_layout is not None:     # the pad reads its settings when it starts
        body.extend((r'start /w regedit /s %XC%:\LAYOUT.REG', '%RS% delay 3000'))
    send('record', r'C:\RDCHID\RDCH9X.REC')
    for label, folder in (('drivers', r'%windir%\SYSTEM32\DRIVERS'), ('inf-other', r'%windir%\INF\OTHER')):
        body.append(rf'dir {folder} >C:\E0\DIR.TXT')
        send(label, r'C:\E0\DIR.TXT')
    return '\n'.join(['@echo off', 'set XC=%1', r'set RS=%XC%:\RDCSTAGE.EXE', f'echo E0 BEGIN {tag}>COM1', *body,
                      'echo E0 WANT still>COM1', '%RS% delay 3000', f'echo E0 END {tag}>COM1',
                      'echo E0 POWEROFF>COM1', 'start %RS% restart', ''])


def bound(boot):
    text = (boot.block('class-hid') or '') + (boot.block('class-hidclass') or '')
    return [name.upper() for name in re.findall(r'^"NTMPDriver"="([^"]*)"', text, re.M | re.I)]


def judge(serials, exits):
    checks = {}

    def check(name, ok, detail=''):
        checks[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': str(detail)}

    for tag in BOOTS:
        if tag not in serials:
            continue
        boot = Capture(serials[tag], played=())
        check(f'{tag}.complete', boot.phase_completed(tag, '9x') and exits.get(tag) == 0, exits.get(tag))
        if tag in SETUP:
            code = boot.exit('setup')
            check(f'{tag}.setup', code in (0, 3), f'exit {code}')
        if tag == 'install':
            text = (boot.block('drivers') or '').upper()
            check('install.files', re.search(r'^RDCUPAD +SYS', text, re.M), 'RDCUPAD.SYS in SYSTEM32\\DRIVERS')
        if tag in ('plugged', 'used', 'replug'):
            check(f'{tag}.binding', 'RDCUPAD.SYS' in bound(boot), bound(boot))
        for name in JOY.get(tag, ()):
            text = boot.block(f'joy-{name}') or ''
            last = re.findall(r'^(?:PASS|FAIL).*', text, re.M)
            check(f'{tag}.joy-{name}', last and last[-1].startswith('PASS: 1 '), last[-1] if last else 'no report')
        if tag == 'removed':
            check('removed.binding', 'RDCUPAD.SYS' not in bound(boot), bound(boot))
            node = re.findall(r'(?m)^\[HKEY_LOCAL_MACHINE\\Enum\\USB\\VID_2DC8&PID_3106\\[^\]]*\]', boot.block('enum-usb') or '')
            check('removed.found-again', node and 'Game Pad (RDC)' not in (boot.block('enum-usb') or ''), node)
            for block, name in (('drivers', 'RDCUPAD'), ('inf-other', 'RDCUPAD9')):
                text = boot.block(block)
                check(f'removed.{block}', text is not None and not re.search(rf'^{name}', text, re.M | re.I), name)
    return checks


def finish(folder, result, save=True):
    serials = {tag: serial_text((folder / f'serial-{tag}.log').read_bytes())
               for tag in BOOTS if (folder / f'serial-{tag}.log').is_file()}
    checks = result['checks'] = judge(serials, result['exits'])
    missing = [tag for tag in BOOTS if tag not in serials]
    bad = missing + [name for name, row in checks.items() if row['status'] != 'PASS']
    result['verdict'] = 'FAIL' if bad or result['error'] else 'PASS'
    if save:
        (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
        for tag, text in serials.items():
            (folder / f'serial-{tag}.txt').write_text(text, encoding='utf-8')
    for name, row in checks.items():
        print(row['status'], name, row['detail'])
    print('not run:', ' '.join(missing) or 'none')
    print('error', result['error'])
    print('VERDICT', result['verdict'])
    return int(result['verdict'] != 'PASS')


def run(args):
    sys.path.insert(0, str(args.shared))
    import qemuguest as q
    import run_e0

    class Watcher(run_e0.screens.Watcher):
        """Restart questions are No: a restart would end the boot's batch."""
        @property
        def restart_key(self):
            return 'alt-n'

        @restart_key.setter
        def restart_key(self, value):
            pass

    class Reading(run_e0.Reading):
        sim, sims = None, 0

        def put(self, name, script):
            if args.guest == '98fe':
                script = e9ify(script.replace('\r\n', '\n'))
            Path(self.medium, name).write_bytes(script.replace('\r\n', '\n').replace('\n', '\r\n').encode('ascii'))

        def prepare(self):
            Path(self.shots).mkdir(parents=True)
            self.disk = str(Path(self.dir) / 'disk.qcow2')
            q.new_overlay(self.qimg, args.base, q.image_format(self.qimg, args.base), self.disk)
            self.medium = str(Path(self.dir) / 'medium')
            shutil.copytree(args.package, self.medium)
            for name in ('E0SETUP.BAT', 'E0SETUP.REG', 'E0POLL.BAT', 'E0SEND.BAT'):
                self.put(name, (args.shared / 'guest' / name).read_text(encoding='ascii'))
            if args.pad_layout is not None:
                self.put('LAYOUT.REG', 'REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class'
                                       f'\\HIDClass\\0000]\n"RdcUsbPadLayout"=hex:{args.pad_layout:02x},00,00,00\n\n')
            if args.guest == '98fe':
                self.put('JOB.BAT', '@echo off\nif not exist C:\\E0\\NUL md C:\\E0\necho E0 BOOT 9x>COM1\n'
                                    'call D:\\E0LEG.BAT D\n')
            return {path.relative_to(self.medium).as_posix(): sha256(path.read_bytes()).hexdigest()
                    for path in sorted(Path(self.medium).rglob('*')) if path.is_file()}

        def setup_boot(self):
            if args.guest != '98fe':
                return super().setup_boot()

        def simulator(self):
            """A new simulator for each plug: it serves one connection."""
            self.end_simulator()
            self.sims += 1
            port = args.port + 3 + self.sims % 5
            self.sim = subprocess.Popen(
                [sys.executable, '-B', str(HERE / 'rdcupdem.py'), '--port', str(port), '--log',
                 str(Path(self.dir) / f'pad-{self.sims}.log')],
                stdout=(Path(self.dir) / f'sim-{self.sims}.out').open('wb'), stderr=subprocess.STDOUT)
            time.sleep(2)
            self.chardev = f'pad{self.sims}'
            return port

        def end_simulator(self):
            if self.sim and self.sim.poll() is None:
                self.sim.kill()
                self.sim.wait()

        def qemu_args(self, tag):
            command = super().qemu_args(tag)
            index = command.index('qemu-xhci,id=xh,p2=4,p3=0')
            if tag == 'setup':
                del command[index - 1:index + 1]
                return command
            command[index] = 'piix3-usb-uhci,id=xh'
            if args.guest == '98fe':
                for number, part in enumerate(command):
                    if part.startswith('file:') and 'serial-' in part:
                        command[number] = 'file:' + str(Path(self.dir) / f'com1-{tag}.log')
                    elif part.startswith('file,id=dbg,path='):
                        command[number] = 'file,id=dbg,path=' + str(Path(self.dir) / f'serial-{tag}.log')
            if args.present or tag not in ('first', 'install'):
                port = self.simulator()
                command += ['-chardev', f'socket,id={self.chardev},host=127.0.0.1,port={port}',
                            '-device', f'usb-redir,id=pad,chardev={self.chardev},bus=xh.0']
            if args.guest == '98se':
                command += ['-drive', 'if=none,id=cd0,media=cdrom,readonly=on,file=' + str(args.cdrom),
                            '-device', 'ide-cd,drive=cd0,bus=ide.1,unit=0']
            return command

        def install_seen(self):
            return True     # the wizards are answered, not escaped

        def copy_dirs_9x(self):
            return CD[args.guest] + [r'D:\KIT1\98-me', r'C:\RDCHID\PKG', r'C:\WINDOWS\OPTIONS\CABS',
                                     r'C:\WINDOWS\SYSTEM32\DRIVERS', r'C:\WINDOWS\SYSTEM']

        def plug_pad(self, there):
            if not there:
                q.qmp(self.qmp, 'device_del', {'id': 'pad'}, allow_error=True)
                time.sleep(3)
                q.qmp(self.qmp, 'chardev-remove', {'id': self.chardev}, allow_error=True)
                self.end_simulator()
                return
            port = self.simulator()
            self.note('plug %s %s' % (q.qmp(self.qmp, 'chardev-add', {'id': self.chardev, 'backend': {
                'type': 'socket', 'data': {'addr': {'type': 'inet', 'data': {'host': '127.0.0.1', 'port': str(port)}},
                                           'server': False}}}, allow_error=True),
                q.qmp(self.qmp, 'device_add', {'driver': 'usb-redir', 'id': 'pad', 'chardev': self.chardev,
                                               'bus': 'xh.0'}, allow_error=True)))

        def answer(self):
            """Enter for JOYTEST's message box, which waits behind a full-screen DOS window for the desktop."""
            try:
                full = q.grab(self.qmp, str(Path(self.dir) / 'answer.ppm')).h == 400
            except Exception:
                return
            for key in ('ctrl-esc', 'esc') if full else ('ret',):
                q.send_chord(self.qmp, key, self.layout)
                time.sleep(1)

        def boot(self, tag, starts=1):
            self.put('E0LEG.BAT', batch(tag, args.seconds, args.pad_layout))
            proc = self.start(tag)
            serial = str(Path(self.dir) / f'serial-{tag}.log')
            deadline = time.monotonic() + 2400
            seen, look_at, off_at, live_at, answer_at = 0, time.monotonic() + 45, None, 0, None
            watcher = Watcher(self.qmp, self.layout, '9x', self.shots, self.note)
            watcher.prefix = tag + '-'
            watcher.copy_dirs = self.copy_dirs_9x()
            self.watcher = watcher
            try:
                while time.monotonic() < deadline:
                    lines = q.serial_lines(serial)
                    for line in lines[seen:]:
                        if line.startswith('E0 ') and 'LOG-' not in line:
                            self.note(f'{tag}: {line}')
                        if line == 'E0 POWEROFF':
                            off_at = time.monotonic() + 300
                        elif line in ('E0 WANT plug', 'E0 WANT unplug'):
                            self.plug_pad(line == 'E0 WANT plug')
                        elif line in ('E0 WANT answer', 'E0 WANT no-answer'):
                            answer_at = time.monotonic() + 30 if line == 'E0 WANT answer' else None
                        elif line == 'E0 WANT still':
                            self.shot(f'{tag}-still')
                    seen = len(lines)
                    code = proc.poll()
                    if code is not None:
                        self.exits[tag] = code
                        if code == 0 and starts < 4 and f'E0 END {tag}' not in lines:
                            self.note(f'{tag}: Windows restarted itself, start {starts + 1}')
                            Path(serial).replace(Path(self.dir) / f'serial-{tag}-start{starts}.log')
                            return self.boot(tag, starts + 1)
                        if code:
                            raise RuntimeError(f'{tag}: QEMU ended with {code}')
                        return
                    if off_at and args.guest == '98fe' and time.monotonic() >= off_at - 240:
                        self.note(f'{tag}: 98 FE does not switch off; stopped by the host')
                        self.exits[tag] = 0
                        return
                    if off_at and time.monotonic() >= off_at:
                        raise RuntimeError(f'{tag}: Windows did not restart after the batch')
                    if time.monotonic() >= live_at:
                        live_at = time.monotonic() + 15
                        self.shot(f'{tag}-live')
                    if answer_at and time.monotonic() >= answer_at:
                        answer_at = time.monotonic() + 20
                        self.answer()
                    elif not off_at and not answer_at and time.monotonic() >= look_at:
                        watcher.look()
                        look_at = time.monotonic() + 10
                    time.sleep(0.5)
                raise RuntimeError(f'{tag}: timed out')
            except RuntimeError:
                if proc.poll() is None:
                    (Path(self.dir) / f'registers-{tag}.txt').write_text(
                        '\n\n'.join(q.hmp(self.qmp, 'info registers') for _ in range(5)), encoding='ascii')
                    self.shot(f'{tag}-stopped')
                raise
            finally:
                q.stop_qemu(proc, self.qmp)

    args.layout = None
    os.environ['RDCU_QEMU_ACCEL'] = 'tcg'
    if args.guest == '98fe':
        profile = dict(name='Windows 98 FE', family='9x', layout='qwerty', audio_driver=None, signing_ignore=False,
                       vga='VGA', hw=['-machine', 'pc,acpi=off', '-cpu', 'pentium3', '-m', '256',
                                      '-icount', 'shift=auto,sleep=on'])
        run_e0.PORTS.setdefault('98fe', args.port)
    else:
        profile = dict(run_e0.PROFILES[args.guest], audio_driver=None, signing_ignore=False)
    reading = Reading(args, profile=profile)
    reading.exits = {}
    error, hashes = None, {}
    try:
        hashes = reading.prepare()
        reading.setup_boot()
        for tag in BOOTS:
            reading.boot(tag)
    except Exception as exc:
        error = repr(exc)
    finally:
        reading.end_simulator()
    return finish(Path(reading.dir), {'guest': args.guest, 'present': args.present, 'base': args.base.name,
                                      'error': error, 'exits': reading.exits, 'package_sha256': hashes})


def stage(args):
    """One folder for the box: this rig, the shared rig, the kit's 98-me
    folder and the guest helpers."""
    out = args.stage.resolve()
    out.mkdir(parents=True)
    root, rdchid = HERE.parents[2], HERE.parent / 'rdchid-readings'
    for source in (HERE / 'run_pad9x.py', HERE / 'run_usbtouch9x.py', HERE / 'cff3emu.py', HERE / 'disk9x.py',
                   HERE / 'vxdlist9x.py', HERE.parent / 'setup-readings/fatcheck.py', HERE / 'leg_pad.ps1',
                   rdchid / 'judge.py', rdchid / 'run_rdchid.py', root / 'src/win32/setupallow.h',
                   root / 'src/wdm/pad/test/sim/rdcupdem.py'):
        shutil.copyfile(source, out / source.name)
    shutil.copytree(args.shared, out / 'rig/guests', ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
    shutil.copytree(args.kit / '98-me', out / 'pkg/KIT1/98-me')
    if (args.kit / 'tools').is_dir():
        shutil.copytree(args.kit / 'tools', out / 'pkg/KIT1/tools')
    shutil.copyfile(args.kit / 'SHA256.TXT', out / 'pkg/KIT1/SHA256.TXT')
    shutil.copyfile(args.joytest, out / 'pkg/JOYTEST.EXE')
    if args.rde9:
        shutil.copyfile(args.rde9, out / 'pkg/RDE9.COM')
    watcom = args.watcom.resolve()
    build = out / 'build'
    build.mkdir()
    env = dict(os.environ, WATCOM=str(watcom), INCLUDE=f'{watcom / "h"};{watcom / "h/nt"}',
               PATH=str(watcom / 'binnt64') + os.pathsep + os.environ['PATH'])
    subprocess.run([str(watcom / 'binnt64/wcl386.exe'), '-bt=nt', '-q', '-wx', '-we', '-fe=RDCSTAGE.EXE',
                    str(rdchid / 'rdcstage.c')], cwd=build, env=env, check=True)
    shutil.copyfile(build / 'RDCSTAGE.EXE', out / 'pkg/RDCSTAGE.EXE')
    shutil.rmtree(build)
    print('staged', out)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('one')
    for name in ('base', 'package', 'shared', 'work', 'qemu'):
        one.add_argument('--' + name, type=Path, required=True)
    one.add_argument('--cdrom', type=Path)
    one.add_argument('--port', type=int, required=True)
    one.add_argument('--guest', choices=GUESTS, required=True)
    one.add_argument('--seconds', type=int, default=120, help='of each JOYTEST run, by the guest clock')
    one.add_argument('--pad-layout', type=int, choices=(0, 1, 2),
                     help='RdcUsbPadLayout of the first pad, set after its first start')
    one.add_argument('--present', action='store_true', help='the pad is there before Setup runs')
    put = commands.add_parser('stage')
    for name in ('stage', 'kit', 'shared', 'watcom', 'joytest'):
        put.add_argument('--' + name, type=Path, required=True)
    put.add_argument('--rde9', type=Path, help='RDE9.COM, for 98 FE')
    saved = commands.add_parser('check')
    saved.add_argument('folder', type=Path)
    args = parser.parse_args()
    if args.command == 'stage':
        return stage(args)
    if args.command == 'check':
        return finish(args.folder, json.loads((args.folder / 'result.json').read_text(encoding='ascii')), save=False)
    return run(args)


if __name__ == '__main__':
    sys.exit(main())
