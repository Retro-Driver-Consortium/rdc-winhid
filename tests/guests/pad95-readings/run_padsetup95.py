#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A game pad on Windows 95 from three packages, each by its own Setup: rdc-winwdm, rdc-usb-windows, then the 95
SETUP.EXE of this repository, which does the rest (record 0033 section 5, record 0037 section 5). See README.md.

  run_padsetup95.py run --guest 95|95rtm --rig RIG --base IMG --pay DIR --sim rdcupdem.py --python EXE
                        --work DIR --port N --qemu EXE [--hc xhci|uhci] [--check]
  run_padsetup95.py judge DIR

The USB controller is there from the first start. Starts: b1 rdc-winwdm; b2 rdc-usb-windows; b3 the installed
controller; b4 what OLD\\95\\SETUP.EXE
(a Setup that looks for WINWDM.386 in SYSTEM) and this one say of the same disk, then the installation, first with
/yes and, when that leaves the joystick driver to the user, once more with its dialogs; b5 the pad, unplugged and
plugged again; b6 the removal; b7 what is left, and what Windows
makes of the pad without it.
"""
import argparse
import os
from pathlib import Path
import re
import sys
import threading
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run_padusb95 as usb  # noqa: E402

SL, P = usb.SL, usb.P
CABINETS = 'C:\\WIN95'      # where both base images keep the installation files
KIT = P + 'WINHID\\95\\SETUP.EXE'
OLD = P + 'OLD\\95\\SETUP.EXE'
KEYS = usb.KEYS + (('oem', r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\control\MediaProperties\PrivateProperties\Joystick\OEM'),
                   ('class-media', r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\MEDIA'))
FOLDERS = (('system-vxd', 'SYSTEM\\*.VXD'), ('system-drv', 'SYSTEM\\*.DRV'), ('rdchid', '..\\RDCHID'))


def look(tag):
    keep, usb.KEYS = usb.KEYS, KEYS
    try:
        text = usb.look(tag)
    finally:
        usb.KEYS = keep
    for name, folder in FOLDERS:
        path = 'C:\\RDCHID' if folder.startswith('..') else 'C:\\WINDOWS\\' + folder
        text += f'dir {path}>C:\\E0\\DIR.TXT\ncall %XC%:\\E0SEND.BAT {name}-{tag} C:\\E0\\DIR.TXT\n'
    # Windows' own copies of an INF that came by "Driver from disk".
    text += ('echo REM>C:\\E0\\OEM.TXT\n'
             'for %%f in (C:\\WINDOWS\\INF\\OEM*.INF) do find /i "RDCUPAD" %%f>>C:\\E0\\OEM.TXT\n'
             f'call %XC%:\\E0SEND.BAT inf-copies-{tag} C:\\E0\\OEM.TXT\n')
    return text + f'call %XC%:\\E0SEND.BAT record-{tag} C:\\RDCHID\\RDCH9X.REC\n'


def program(tag, command, log='', start='start /w '):
    """A program, its exit code on the serial port and its log."""
    text = f'echo E0 RUN {tag}>COM1\n'
    if log:
        text += f'if exist {log} del {log}\n'
    text += f'{start}{command}\n'
    codes = range(6, 0, -1)
    text += ''.join(f'if errorlevel {code} goto {tag}{code}\n' for code in codes)
    text += f'echo E0 EXIT {tag} =0 >COM1\ngoto {tag}x\n'
    text += ''.join(f':{tag}{code}\necho E0 EXIT {tag} ={code} >COM1\ngoto {tag}x\n' for code in codes)
    return text + f':{tag}x\n' + (f'call %XC%:\\E0SEND.BAT log-{tag} {log}\n' if log else '')


def listed(tag, setup):
    """What a Setup would do; /list writes it to its standard output alone."""
    out = 'C:\\E0\\LIST.TXT'
    return program(tag, f'{P}RUNOUT.EXE {out} {setup} /list /nopause /add:TOUCH', out, start='')


def phases(guest, mode, common):
    log = 'C:\\E0\\S.LOG'
    first = program('sy', f'{KIT} /yes /nopause /add:GAMEPAD /log {log}', log)
    # Left to the user (exit 4): the same Setup with its dialogs, answered by the host.
    asked = ('if not exist C:\\WINDOWS\\SYSTEM\\VJOYD.VXD goto ask\ngoto noask\n:ask\n'
             + program('sa', f'{KIT} /nopause /add:GAMEPAD /log {log}', log) + ':noask\n')
    return [common.state('before') + program('ww', P + 'WWDM\\95\\SETUP.EXE /S'),
            common.WAIT + program('uw', P + 'UW\\TOOLS\\RDCUINST\\RDCUINST.EXE /yes /nopause /log C:\\E0\\UW.LOG',
                                  'C:\\E0\\UW.LOG'),
            common.WAIT + SL % 90000 + look('controllers'),
            common.WAIT + SL % 20000 + listed('ol', OLD) + listed('nl', KIT) + first + asked + look('installed'),
            common.WAIT + SL % 60000 + usb.probe('plugged', 240) + look('plugged') + 'echo E0 PAD out>COM1\n' + SL % 15000
            + usb.probe('gone', 10) + 'echo E0 PAD in>COM1\n' + SL % 40000 + usb.probe('back', 150),
            common.WAIT + SL % 20000 + program('rm', f'C:\\RDCHID\\SETUP.EXE /uninstall /yes /nopause /log {log}', log),
            common.WAIT + SL % 40000 + usb.probe('removed', 10) + look('removed')]


def copy_question(screen):
    """Windows' "Copy files from" question, at its place on the 640x480 desktop."""
    return ((screen.w, screen.h) == (640, 480) and usb.blue(screen, 300, 45) and not usb.blue(screen, 300, 30)
            and not usb.blue(screen, 300, 60) and tuple(screen.px(420, 185))[:3] == (192, 199, 200)
            and not usb.blue(screen, 20, 45))


def restart_question(screen):
    """Setup's "Restart Windows now?", which is wider than its result box and narrower than Windows' messages."""
    return ((screen.w, screen.h) == (640, 480) and usb.blue(screen, 200, 190) and not usb.blue(screen, 140, 190)
            and not usb.blue(screen, 200, 182) and not usb.blue(screen, 200, 206))


def reading_class(common, q):
    base = usb.reading_class(common, q)

    class Reading(base):
        PADS = ('b5', 'b7')
        INSTALLED = 'E0 EXIT uw'
        asking = False

        def pad_files(self):
            pass                    # this repository's Setup places them

        def on_line(self, line, watcher):
            super().on_line(line, watcher)
            if line == 'E0 RUN sa':
                self.asking = self.anh = True       # no key of the watcher's
                threading.Thread(target=self.answer, daemon=True).start()
            elif line.startswith('E0 EXIT sa'):
                self.asking = self.anh = False

        def answer(self):
            """Next, Yes to the plan, the Windows files' folder to Windows' own copy question, then No to a restart
            and Enter to what is left, each on a picture."""
            time.sleep(15)
            for number, key in enumerate(['ret', 'y'] + ['ret'] * 80):
                if not self.asking:
                    return
                self.shot(f'ask-{number:02}')
                try:
                    screen = q.grab(self.qmp, str(Path(self.dir) / 'ask.ppm'))
                    copy, restart = copy_question(screen), restart_question(screen)
                except Exception:
                    time.sleep(8)
                    continue
                if number > 1:
                    key = 'n' if restart else 'ret'
                if copy:
                    for chord in ('home', 'shift-end'):
                        q.send_chord(self.qmp, chord, self.layout)
                    q.send_text(self.qmp, CABINETS, self.layout)
                    time.sleep(1)
                    self.shot(f'ask-{number:02}-typed')
                    key = 'ret'
                q.send_chord(self.qmp, key, self.layout)
                self.note(f'ask {number}: {key}')
                time.sleep(8)
    return Reading


def judge(folder):
    folder = Path(folder)
    checks = []

    def check(name, ok, detail=''):
        checks.append(bool(ok))
        print(('PASS ' if ok else 'FAIL ') + f'{name}  {detail}')

    def text(name):
        path = folder / 'logs' / f'{name}.txt'
        return path.read_text(encoding='latin-1') if path.is_file() else ''

    serial = '\n'.join(path.read_text(encoding='latin-1') for path in sorted(folder.glob('serial-b*.log')))
    codes = dict(re.findall(r'E0 EXIT (\w+) =(\d)', serial))
    missing = 'rdc-winwdm 1.5 or later is not installed'
    check('old.looks-in-system', missing in text('log-ol'), codes.get('ol'))
    check('new.finds-winwdm', 'Drivers and programs to install:' in text('log-nl') and missing not in text('log-nl'), codes.get('nl'))
    if 'sa' in codes:
        check('setup.unattended', codes.get('sy') == '4' and "joystick driver is missing" in text('log-sy'), codes)
        check('setup.asked', codes['sa'] == '3', codes)
    else:
        check('setup.unattended', codes.get('sy') == '3', codes)
    root = text('enum-root-media-plugged')
    found = re.search(r'"Driver"="M[^"]*\\\\([0-9]{4})"', root[root.find('*RDCUPAD') - 400 if '*RDCUPAD' in root else 0:])
    there = {name: re.findall(r'(?im)^HIDCLASS SYS .*$', text(f'{name}-plugged')) for name in ('winwdm', 'drivers')}
    check('host.hidclass', there['winwdm'] and not there['drivers'], there)     # the host reads its own folder alone
    host = folder / 'debugcon-b5.log'
    refused = re.findall(r'^WINWDM.*(?:could not load|missing import|refused).*', host.read_text(encoding='latin-1')
                         if host.is_file() else '', re.M)
    check('driver.loads', host.is_file() and not refused, refused[:3])
    check('device.there', '*RDCUPAD' in root and found, found and found[1])
    check('device.settings', found and f'msjstick.drv<{found[1]}>\\CurrentJoystickSettings' in text('joystick-plugged')
          and text('joystick-plugged').count('OEMName"="RDCUPAD"') == 4)
    check('verify.done', re.search(r'^Phase=done', text('record-plugged'), re.M))
    for tag in ('plugged', 'back'):
        usb.pad_checks(check, folder, tag)
    gone = usb.seen(usb.joy(folder, 'gone'), 0)
    check('gone.unplugged', gone and not gone['samples'] and gone['last'] == 167, gone)
    check('removed.exit', codes.get('rm') == '3', codes.get('rm'))
    left = [name for name, block in (('driver', 'drivers'), ('INF', 'inf-other'), ('VxD', 'system-vxd'))
            if not text(f'{block}-removed') or re.search(r'^RDCUPAD', text(f'{block}-removed'), re.M | re.I)]
    check('removed.files', not left, left)
    check('removed.binding', 'rdcupad.sys' not in text('class-hid-removed').lower(),
          re.findall(r'"InfPath".*', text('class-hid-removed')))
    check('removed.found-again', 'VID_2DC8&PID_3106\\' in text('enum-usb-removed') and
          'Game Pad (RDC)' not in text('enum-usb-removed'))
    check('removed.inf-copies', text('inf-copies-removed') and 'RDCUPAD' not in
          re.sub(r'(?m)^-+.*$', '', text('inf-copies-removed')).upper(), text('inf-copies-removed')[:200])
    names = [name for name in ('enum-root-media', 'joystick', 'oem', 'class-media') if 'RDCUPAD' in text(f'{name}-removed').upper()]
    check('removed.settings', not names, names)
    print('VERDICT ' + ('PASS' if all(checks) else 'FAIL'))
    return 0 if all(checks) else 1


if __name__ == '__main__':
    sys.exit(usb.main(phases, reading_class, judge, max_boots=9))
