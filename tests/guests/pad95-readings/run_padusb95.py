#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The whole Windows 95 game pad route (record 0037, sections 3 and 5): both
released kits, RDCUPAD.SYS bound by RDCUPADW.INF to the simulated pad, and
RDCUPAD.VXD under VJOYD. See README.md.

  run_padusb95.py run --guest 95|95rtm --rig RIG --base IMG --pay DIR --sim rdcupdem.py --python EXE
                      --work DIR --port N --qemu EXE [--hc xhci|uhci|ehci] [--check]
  run_padusb95.py judge DIR

The USB controller is there from the first start, as rdc-usb-windows' Setup
installs for the controllers it finds. Starts: b1 both Setups, the pad files
and the joystick keys; b2 the installed controller, Windows makes the
joystick's key and JOYBIND.EXE gives it the settings; b3 the pad there from the start; b4 the pad, unplugged and plugged
again. JOYPROBE.EXE watches WinMM in b3 and b4.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run_pad95 as fixed  # noqa: E402

FULL = 6554             # an end counts within a tenth of 0..65535
BUTTONS = 0x7FF         # a wired 360-protocol pad with the Guide button
SL = 'start /w @SL@ %d\n'
P = '%XC%:\\PKG\\'
PAD_FILES = (('RDCUPAD.SYS', 'C:\\WINDOWS\\SYSTEM32\\DRIVERS'), ('RDCUPADW.INF', 'C:\\WINDOWS\\INF\\OTHER'),
             ('RDCUPAD.VXD', 'C:\\WINDOWS\\SYSTEM'), ('VJOYD.VXD', 'C:\\WINDOWS\\SYSTEM'),
             ('MSJSTICK.DRV', 'C:\\WINDOWS\\SYSTEM'), ('JOY.CPL', 'C:\\WINDOWS\\SYSTEM'))
CONTROLLER = {'xhci': ('qemu-xhci,id=hc,p2=4,p3=0', 'hc.0'), 'uhci': ('piix3-usb-uhci,id=hc', 'hc.0'),
              'ehci': ('usb-ehci,id=hc', 'hc.0')}
KEYS = (('enum-usb', r'HKEY_LOCAL_MACHINE\Enum\USB'), ('enum-root-media', r'HKEY_LOCAL_MACHINE\Enum\Root\Media'),
        ('class-hid', r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HIDClass'),
        ('joystick', r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\control\MediaResources\joystick'),
        ('dyn', r'HKEY_DYN_DATA\Config Manager\Enum'))


def look(tag):
    """What Windows made of it: the registry keys and the driver folders."""
    text = ''
    for name, key in KEYS:
        path = 'C:\\E0\\K.REG'
        text += (f'if exist {path} del {path}\nstart /w regedit /e {path} "{key}"\n'
                 f'call %XC%:\\E0SEND.BAT {name}-{tag} {path}\n')
    for name, folder in (('drivers', 'SYSTEM32\\DRIVERS'), ('inf-other', 'INF\\OTHER'), ('winwdm', 'WINWDM')):
        text += f'dir C:\\WINDOWS\\{folder}>C:\\E0\\DIR.TXT\ncall %XC%:\\E0SEND.BAT {name}-{tag} C:\\E0\\DIR.TXT\n'
    return text + f'for %%f in (C:\\WINDOWS\\WINWDM\\*.LOG) do call %XC%:\\E0SEND.BAT wwlog-{tag} %%f\n'


def probe(tag, seconds, word=''):
    path = 'C:\\E0\\JOY.TXT'
    return (f'if exist {path} del {path}\necho E0 PROBE {tag}>COM1\n{word}'
            f'start /w {P}JOYPROBE.EXE {seconds} {path}\ncall %XC%:\\E0SEND.BAT joy-{tag} {path}\n')


def phases(guest, mode, common):
    copies = 'if not exist C:\\WINDOWS\\INF\\OTHER\\NUL md C:\\WINDOWS\\INF\\OTHER\n'
    for name, folder in PAD_FILES:
        copies += f'copy {P}PAD\\{name} {folder}\\{name}\nif not exist {folder}\\{name} echo E0 MISSING {name}>COM1\n'
    return [common.state('before') + common.setup('95')
            + 'echo E0 UW begin>COM1\nstart /w ' + P
            + 'UW\\TOOLS\\RDCUINST\\RDCUINST.EXE /yes /nopause /log C:\\E0\\UW.LOG\necho E0 UW end>COM1\n'
            + 'call %XC%:\\E0SEND.BAT uwlog C:\\E0\\UW.LOG\n' + copies + 'regedit /s %XC%:\\PKG\\PAD\\PAD.REG\n'
            + look('installed'),
            common.WAIT + SL % 60000 + 'start ' + P + 'JOYBIND.EXE\n' + SL % 60000 + look('controllers'),
            common.WAIT + SL % 60000 + probe('plugged', 240) + look('plugged'),
            common.WAIT + SL % 40000 + probe('again', 150) + 'echo E0 PAD out>COM1\n' + SL % 15000 + probe('gone', 10)
            + 'echo E0 PAD in>COM1\n' + SL % 40000 + probe('back', 150) + look('end')]


def reading_class(common, q):
    class Reading(common.Reading):
        PADS = ('b3', 'b4')
        INSTALLED = 'E0 UW end'     # the line after rdc-usb-windows' Setup
        BARE = ('setup',)           # no USB controller
        sim = None

        def prepare(self):
            super().prepare()
            self.pad_files()

        def pad_files(self):
            text = fixed.registry()
            run = text.index('[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]')
            text = text[:run] + text[text.index('[HKEY_LOCAL_MACHINE\\Enum', run):]
            Path(self.medium, 'PKG', 'PAD', 'PAD.REG').write_bytes(fixed.crlf(text))

        def hda_on(self, tag):
            return False

        def pad_socket(self):
            """A new simulator for each plug: it serves one connection."""
            self.sims = getattr(self, 'sims', 0) + 1
            port = self.qmp + 3 + self.sims
            log = os.path.join(self.dir, f'pad-{self.sims}.log')
            self.sim = subprocess.Popen(
                [self.a.python, '-B', self.a.sim, '--port', str(port), '--log', log]
                + (['--speed', 'high'] if self.a.hc == 'ehci' else []),
                stdout=open(os.path.join(self.dir, f'sim-{self.sims}.out'), 'wb'), stderr=subprocess.STDOUT)
            time.sleep(2)
            return port

        def end_sim(self):
            if self.sim and self.sim.poll() is None:
                self.sim.kill()
                self.sim.wait()

        def qemu_args(self, tag):
            args = super().qemu_args(tag)
            args += ['-chardev', 'file,id=probe,path=' + os.path.join(self.dir, f'probe-{tag}.log'),
                     '-device', 'isa-debugcon,iobase=0x402,chardev=probe']
            if tag in self.BARE:
                return args
            controller, self.bus = CONTROLLER[self.a.hc]
            args += ['-device', controller]
            if tag in self.PADS and not self.a.check:
                self.end_sim()
                args += ['-chardev', f'socket,id=pad0,host=127.0.0.1,port={self.pad_socket()}',
                         '-device', f'usb-redir,id=pad,chardev=pad0,bus={self.bus}']
                self.chardev = 'pad0'
            return args

        def on_line(self, line, watcher):
            super().on_line(line, watcher)
            if line == 'E0 PAD out':
                self.note('device_del %s' % q.qmp(self.qmp, 'device_del', {'id': 'pad'}, allow_error=True))
                time.sleep(3)
                self.note('chardev-remove %s' % q.qmp(self.qmp, 'chardev-remove', {'id': self.chardev},
                                                      allow_error=True))
                self.end_sim()
            elif line == 'E0 PAD in':
                port = self.pad_socket()
                self.chardev = f'pad{self.sims}'
                self.note('chardev-add %s' % q.qmp(self.qmp, 'chardev-add', {'id': self.chardev, 'backend': {
                    'type': 'socket', 'data': {'addr': {'type': 'inet', 'data': {
                        'host': '127.0.0.1', 'port': str(port)}}, 'server': False}}}, allow_error=True))
                self.note('device_add %s' % q.qmp(self.qmp, 'device_add', {
                    'driver': 'usb-redir', 'id': 'pad', 'chardev': self.chardev, 'bus': self.bus}, allow_error=True))
    return Reading


def blue(screen, x, y):
    return tuple(screen.px(x, y))[:3] == (0, 0, 168)


def hardware_question(screen):
    """Windows' question for a new device, at its place on the 640x480 desktop: 'box' (New Hardware Found, first
    release), 'disk' (Install From Disk, which the box opens) or 'wizard' (Update Device Driver Wizard, OSR2)."""
    if (screen.w, screen.h) != (640, 480) or blue(screen, 635, 116) or blue(screen, 635, 33):
        return None
    if blue(screen, 420, 116) and not blue(screen, 120, 116) and not blue(screen, 420, 100):
        return 'box'
    if blue(screen, 420, 171) and not blue(screen, 420, 155) and not blue(screen, 420, 185) and not blue(screen, 120, 171):
        return 'disk'
    if blue(screen, 420, 33) and not blue(screen, 15, 33) and not blue(screen, 420, 15):
        return 'wizard'
    return None


def watcher_class(common, q):
    class Watcher(common.OrdWatcher):
        """The answers of the rdc-usb-windows guide: Next and Finish in the wizard, never Cancel, which makes Windows
        forget the device; in the box no driver for the controller before that package is installed, and after it
        the driver from the folder where the packages put their INF files."""
        asked, typed, boot = 0, 0, None

        def hardware(self):
            try:
                screen = q.grab(self.port, self.scratch)
            except Exception:
                return False
            what = hardware_question(screen)
            if not what:
                self.asked = 0
                return False
            self.asked += 1
            if self.boot != self.prefix:
                self.boot, self.typed = self.prefix, 0
            self.keep(screen, f'hardware-{what}')
            if any(line.startswith(self.owner.INSTALLED) for line in self.owner.all_lines()):
                keys = ('ret',) if what != 'box' or self.typed < 2 and self.asked < 7 else ('alt-d', 'ret')
            else:
                keys = ('ret',) if what == 'wizard' else ('alt-d', 'ret')
            if what == 'disk' and self.typed >= 2:      # no driver there: Cancel, then no driver in the box
                keys = ('esc',)
            elif what == 'disk':
                self.typed += 1
                q.send_text(self.port, 'C:\\WINDOWS\\INF\\OTHER', self.layout)
                time.sleep(1)
                self.keep(q.grab(self.port, self.scratch), 'hardware-typed')
            for key in keys:
                q.send_chord(self.port, key, self.layout)
                time.sleep(1)
            self.log(f'{what} for new hardware: {" ".join(keys)}')
            return True

        def look(self):
            if self.owner.anh or not self.hardware():
                super().look()

        def escape98(self, allow_restart=False):
            return self.hardware() or super().escape98(allow_restart)
    return Watcher


def joy(folder, tag):
    path = folder / 'logs' / f'joy-{tag}.txt'
    return [line.strip() for line in path.read_text(errors='replace').splitlines()] if path.is_file() else []


def seen(lines, pad):
    found = re.search(rf'^JOY seen {pad} samples (\d+) errors (\d+) last (\d+) buttons ([0-9a-f]{{8}}) povs \d+((?: \d+)*)$',
                      '\n'.join(lines), re.M)
    if not found:
        return None
    return {'samples': int(found[1]), 'errors': int(found[2]), 'last': int(found[3]), 'buttons': int(found[4], 16),
            'pov': {int(value) for value in found[5].split()}}


def pad_checks(check, folder, tag):
    """WinMM saw every button, the hat and both ends of every axis of the pad as joystick 1."""
    lines = joy(folder, tag)
    caps = next((line for line in lines if line.startswith('JOY caps 0 ')), 'none')
    # The button count is the joystick settings', not the pad's: it is shown.
    check(f'{tag}.caps', re.match(r'JOY caps 0 rc 0 name ', caps), caps)
    got = seen(lines, 0)
    check(f'{tag}.samples', got and got['samples'] > 100, got)
    check(f'{tag}.buttons', got and got['buttons'] == BUTTONS, got and hex(got['buttons']))
    check(f'{tag}.pov', got and {0, 9000, 18000, 27000, 65535} <= got['pov'], got and sorted(got['pov']))
    for axis in range(5):
        row = next((line for line in lines if line.startswith(f'JOY axis 0 {axis} ')), '').split()
        check(f'{tag}.axis-{axis}', len(row) == 6 and int(row[4]) <= FULL and int(row[5]) >= 65535 - FULL,
              ' '.join(row[4:]))
    second = seen(lines, 1)
    check(f'{tag}.second-empty', second and not second['samples'] and second['last'] == 167, second)


def judge(folder):
    folder = Path(folder)
    checks = []

    def check(name, ok, detail=''):
        checks.append(bool(ok))
        print(('PASS ' if ok else 'FAIL ') + f'{name}  {detail}')

    for tag in ('plugged', 'again', 'back'):
        pad_checks(check, folder, tag)
    gone = seen(joy(folder, 'gone'), 0)
    check('gone.unplugged', gone and not gone['samples'] and gone['last'] == 167, gone)
    print('VERDICT ' + ('PASS' if all(checks) else 'FAIL'))
    return 0 if all(checks) else 1


def run(args, phases, reading_class, judge, max_boots):
    sys.path[:0] = [str(args.rig), str(args.rig / 'vendor')]
    import hda95ord as common
    from hda98 import q
    common.phases = lambda guest, mode: phases(guest, mode, common)
    args.mode, args.late, args.cd = 'pad', False, None
    args.base, args.pay, args.work, args.qemu = map(str, (args.base, args.pay, args.work, args.qemu))
    reading = reading_class(common, q)(args)
    reading.max_boots = max_boots
    reading.STILL_S = 300
    reading.prepare()
    if args.check:
        print(Path(reading.medium, 'E0LEG.BAT').read_text())
        print(' '.join(reading.qemu_args('b3')))
        return 0

    def make(mode):
        watcher = watcher_class(common, q)(reading.qmp, reading.layout, mode, reading.shots, reading.note)
        watcher.owner = reading
        return watcher
    try:
        reading.leg(make_watcher=make)
    except Exception as error:
        reading.note(f'stopped: {error!r}')
    finally:
        reading.end_sim()
        args.check = True           # finish() asks for the command line again
        reading.finish()
    reading.note('reading ' + ('ended' if reading.ended() else 'did not reach its end'))
    return judge(reading.dir) if reading.ended() else 2


def main(phases=phases, reading_class=reading_class, judge=judge, max_boots=6):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    verbs = parser.add_subparsers(dest='verb', required=True)
    one = verbs.add_parser('run')
    one.add_argument('--guest', choices=('95', '95rtm'), required=True)
    one.add_argument('--hc', choices=sorted(CONTROLLER), default='xhci')
    for name in ('rig', 'base', 'pay', 'work', 'qemu'):
        one.add_argument('--' + name, type=Path, required=True)
    one.add_argument('--sim', required=True)
    one.add_argument('--python', required=True)
    one.add_argument('--port', type=int, required=True)
    one.add_argument('--check', action='store_true')
    verbs.add_parser('judge').add_argument('folder', type=Path)
    args = parser.parse_args()
    return judge(args.folder) if args.verb == 'judge' else run(args, phases, reading_class, judge, max_boots)


if __name__ == '__main__':
    sys.exit(main())
