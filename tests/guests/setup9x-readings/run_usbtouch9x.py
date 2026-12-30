# SPDX-License-Identifier: GPL-2.0-or-later
"""Read USB touch on Windows 98, 98 SE and Me as the 98-me SETUP.EXE installs
it (record 0033 section 5), with the simulated screens of cff3emu.py.

  run_usbtouch9x.py stage --stage DIR --kit KIT --shared RIG/guests --watcom DIR
  run_usbtouch9x.py one --base IMG --package DIR --shared DIR --work DIR
                        --cdrom ISO --qemu EXE --port N

The screen is on a UHCI controller through usbredir from the first start, as a
built-in panel is, so Windows takes it with its own HID driver first. Then
Setup installs, and each boot reads the device tree and the driver files; the
drag boots play a finger across the screen. In the second boot the P14s
screen is plugged in while the first one runs, so Windows installs it beside
a running RDCTOUCH.SYS, and two fingers play on it. QEMU needs usb-redir (a stock
build has it); PORT+3 and PORT+4 serve the screens.
"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import threading
import socket
import struct
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
for folder in (HERE, HERE.parent / 'rdchid-readings'):
    if folder.is_dir():
        sys.path.insert(0, str(folder))
from judge import Capture, PROBE_EVENTS
from run_rdchid import serial_text
import cff3emu
for folder in (HERE, HERE.parent / 'setup-readings'):
    if (folder / 'fatcheck.py').is_file():
        sys.path.insert(0, str(folder))
import disk9x
from fatcheck import Volume
import vxdlist9x

# boot: what Setup does in it
BOOTS = {
    'inbox': None,          # Windows' own HID driver takes the screen
    'install': 'SETUP',
    'installed': None,      # drag, tap, press and hold
    'calibrate': None,      # the first screen calibrated by a mirrored touch, then reset
    'second': None,         # the second screen plugged in, both used, it unplugged and back
    'replug': None,         # unplugged, plugged again, drag
    'restarted': None,      # drag
    'update': 'SETUP',      # --vmd update: this package over another one
    'updated': None,        # drag
    'standby': None,        # --standby: a second mouse, standby, resume
    'remove': 'REMOVE',
    'removed': None,
}
# --restarts: starts with a touch and nothing else, each ended by a restart.
AFTER_INSTALL, AFTER_REMOVE = (tuple(f'{when}{n}' for n in range(1, 6)) for when in ('ins', 'rem'))
BOOTS.update(dict.fromkeys(AFTER_INSTALL + AFTER_REMOVE))
# --quick: the screen is back GAP seconds after it went, before Windows has
# taken the old device out of its tree, again and again.
ROUNDS, GAP = tuple(f'round{n}' for n in range(6)), 6
BOOTS['quick'] = None
# --removals: installed and removed again and again; does each restart come?
# With --norestore System Restore of Me is taken out of the start first.
CYCLES = tuple((f'cin{n}', f'cout{n}') for n in range(1, 6))
for pair in CYCLES:
    assert not set(pair) & set(BOOTS)
    BOOTS.update(zip(pair, ('SETUP', 'REMOVE')))
BOOTS['cend'] = None        # Windows came up after the last removal
# --vmd: [386Enh] mouse=*vmd is written, as another product can leave it, and
# the USB touch screen part is installed alone. 'windows' is without Setup. The
# others are what else such a product (WINUSB here) can leave, put there by hand:
# its mouse.drv (a copy of Windows' own under its name, or no file), its device=
# line and its loader on the PS/2 mouse, each without a file. 'update' installs
# the package KIT0 (stage --before), then writes the line and runs KIT1 over it.
FULL = ('inbox', 'install', 'installed', 'replug', 'remove', 'removed')
VMD = {'setup': FULL, 'device': FULL, 'loader': FULL, 'windows': ('inbox', 'installed'),
       'update': ('inbox', 'install', 'installed', 'update', 'updated', 'remove', 'removed'),
       'other': ('inbox', 'install'), 'gone': ('inbox', 'install')}
LINE_INF = r'''[Version]
Signature="$CHICAGO$"
[setup]
UpdateInis=Line.Inis
[windows]
UpdateInis=Line.Inis
[update]
UpdateInis=Line.Inis
[loader]
UpdateInis=Line.Inis
AddReg=Loader.Reg
[device]
UpdateInis=Line.Inis,Device.Inis
[other]
UpdateInis=Line.Inis,Driver.Inis
[gone]
UpdateInis=Line.Inis,Driver.Inis
[Line.Inis]
system.ini,386Enh,"mouse=*","mouse=*vmd"
[Driver.Inis]
system.ini,boot,"mouse.drv=*","mouse.drv=winmouse.drv"
[Device.Inis]
system.ini,386Enh,,"device=winusb.vxd"
[Loader.Reg]
HKLM,System\CurrentControlSet\Services\Class\Mouse\0000,DevLoader,,WINUSB.VXD
'''


def line_boot(vmd):
    # the boot that writes the line: before Setup, or for the next start
    return 'inbox' if vmd in ('windows', 'gone') else 'update' if vmd == 'update' else 'install'


RUNSERVICES = r'HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\RunServices'
DRAGS = ('installed', 'second', 'replug', 'restarted', 'updated')
# The probes of a touch boot (eight letters at most: RDE9.COM of 98 FE opens
# their logs by DOS names), and what the host plays in each: the screen
# (0 the first, 1 the second) and the gesture.
PROBES = {'installed': ('drag', 'tap', 'hold'), 'calibrate': (),
          'second': ('drag2', 'tap2', 'scroll2', 'drag'),
          'restarted': ('drag', 'drag2')}
PANELS = ('USB\\VID_0430&PID_056A', 'USB\\VID_04F3&PID_2D4A')
# --unlisted: a screen no INF names, and one our driver cannot start on.
UNLISTED = ('USB\\VID_1209&PID_0005', 'USB\\VID_1209&PID_0006')
UNLISTED_PROBES = ('drag', 'tap', 'hold', 'tap2', 'scroll2')
HOLD = 700                  # ms before the right button of a press and hold (the driver's 900, a slow clock allowed)
PLAYS = {'drag': (0, 'drag'), 'before': (0, 'drag'), 'after': (0, 'drag'), 'left': (0, 'drag'),
         'mirrored': (0, 'drag'), 'normal': (0, 'drag'), 'again': (1, 'drag'), 'tap': (0, 'tap'),
         'hold': (0, 'hold'), 'drag2': (1, 'drag'), 'tap2': (1, 'two_tap'), 'scroll2': (1, 'two_scroll')}
PLAYS.update(dict.fromkeys(ROUNDS, (0, 'drag')))
# --mouse: a plain USB mouse of QEMU instead of the screen, as the control for
# what Setup's pointing part does to Windows' own USB mouse support.
MOUSE_BOOTS = ('inbox', 'install', 'installed', 'remove', 'removed')
GUESTS = ('98se', 'me', '98fe')
# --standby: the probes of the standby boot, before the sleep and after it.
# With --mouse a second USB mouse is plugged in first, and 'second' is it.
STANDBY = {True: (('second',), ('after-drag', 'after-second', 'after-tap')),
           False: (('before',), ('after',))}
PROBE_EVENTS.update({name: PROBE_EVENTS['drag'] for name in ('before', 'after', 'left', 'mirrored', 'normal', 'again', 'drag2')})
PROBE_EVENTS.update({name: PROBE_EVENTS['tap'] for name in ('tap2',)})
PROBE_EVENTS.update(dict.fromkeys(ROUNDS, PROBE_EVENTS['drag']))
PROBE_EVENTS['hold'] = PROBE_EVENTS['drag']
PROBE_EVENTS['scroll2'] = PROBE_EVENTS['scroll-down']
MOUSE_PROBES = {'drag': 'HID', 'tap': 'PS/2', 'second': 'second', 'after-drag': 'HID',
                'after-second': 'second', 'after-tap': 'PS/2'}
# Windows 98 first edition: its COM1 fails from the second start, so each line
# goes to port 0E9h through RDE9.COM (the touch T3 readings' helper, staged
# with --rde9); its base runs D:\JOB.BAT at every start and cannot switch off.
CUT = (0.25, 0.75)          # the drag, as a part of the screen
KEYS = {'enum-usb': r'HKEY_LOCAL_MACHINE\Enum\USB', 'enum-hid': r'HKEY_LOCAL_MACHINE\Enum\HID',
        'class-hid': r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HID',
        'class-hidclass': r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HIDClass',
        'class-mouse': r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Mouse',
        'dyn': r'HKEY_DYN_DATA\Config Manager\Enum'}


def batch(tag, mouse=False, unlisted=False, norestore=False, nowheel=False, control=False, rest=5, vmd=None):
    body = []

    def send(label, path):
        body.append(f'call %XC%:\\E0SEND.BAT {label} {path}')

    def export(label, key):
        path = r'C:\E0\KEY.REG'
        body.extend((f'if exist {path} del {path}', f'start /w regedit /e {path} "{key}"', '%RS% delay 1500'))
        send(label, path)

    def probes(names):
        for probe in names:
            path = rf'C:\E0\{probe}.LOG'
            for ext in ('RDY', 'BEG', 'END'):
                body.append(rf'if exist C:\E0\PROBE.{ext} del C:\E0\PROBE.{ext}')
            body.extend((rf'start %RS% probe {path} 0', r'%RS% probe-wait C:\E0\PROBE.RDY',
                         'if errorlevel 1 goto fail', f'echo E0 WANT {probe}>COM1',
                         r'%RS% probe-wait C:\E0\PROBE.BEG', 'if errorlevel 1 goto fail',
                         f'echo E0 PROBE-BEGIN {probe}>COM1', r'%RS% probe-wait C:\E0\PROBE.END',
                         'if errorlevel 1 goto fail'))
            send(probe, path)

    if tag == 'inbox':
        body.append('%RS% delay 180000')    # the wizards, answered by the host
        if norestore:
            # An empty value starts nothing.
            body.extend((r'echo REGEDIT4>C:\E0\SR.REG', r'echo.>>C:\E0\SR.REG',
                         r'echo [HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\RunServices]>>C:\E0\SR.REG',
                         r'echo "*StateMgr"="">>C:\E0\SR.REG', r'start /w regedit /s C:\E0\SR.REG'))
    else:
        body.append('%RS% delay 45000')
    if tag == 'cend' or re.fullmatch(r'c(in|out)\d', tag):
        # What the last boot left, before anything else happens here.
        send('was-record', r'C:\RDCHID\RDCH9X.REC')
        send('was-system-ini', r'%windir%\SYSTEM.INI')
        export('was-runservices', RUNSERVICES)
        for label, folder in (('was-folder', r'C:\RDCHID'), ('was-drivers', r'%windir%\SYSTEM32\DRIVERS\RDC*.*'),
                              ('was-system', r'%windir%\SYSTEM\RDC*.*'), ('was-inf', r'%windir%\INF\OTHER')):
            body.append(rf'dir {folder} >C:\E0\DIR.TXT')
            send(label, r'C:\E0\DIR.TXT')
    if tag in AFTER_INSTALL + AFTER_REMOVE:
        body.extend(('echo E0 WANT touch>COM1', '%RS% delay 10000'))
    if tag == 'replug':
        body.extend(('echo E0 WANT unplug>COM1', '%RS% delay 20000'))
        export('unplugged', KEYS['dyn'])
        body.extend(('echo E0 WANT plug>COM1', '%RS% delay 45000'))
    if tag == 'second':
        # The first screen works, then Windows' wizard for the second one,
        # which the host answers.
        probes(('before',))
        body.extend(('echo E0 WANT plug2>COM1', '%RS% delay 180000'))
    if vmd and tag == line_boot(vmd):
        if vmd == 'other':
            body.append(r'copy %windir%\SYSTEM\MOUSE.DRV %windir%\SYSTEM\WINMOUSE.DRV')
        body.extend((rf'start /w rundll setupx.dll,InstallHinfSection {vmd} 132 %XC%:\LINE.INF', '%RS% delay 5000'))
        send('line-set', r'%windir%\SYSTEM.INI')
    if BOOTS[tag] and control:
        # --removals --control: a program that waits stands for Setup.
        body.extend(('echo E0 SETUP start>COM1', 'start /w %RS% delay 60000', 'echo E0 EXIT setup =none >COM1', '%RS% delay 20000'))
    elif BOOTS[tag]:
        exe = r'C:\RDCHID\SETUP.EXE /uninstall' if BOOTS[tag] == 'REMOVE' else r'%XC%:\KIT1\98-me\SETUP.EXE'
        drop = '/DROP:mouse ' if nowheel and BOOTS[tag] == 'SETUP' else ''      # RDCMOU.DRV and RDCWHL.EXE stay out
        if vmd and BOOTS[tag] == 'SETUP':
            drop = '/ADD:touch /DROP:mouse,touchpad ' if tag == 'install' else ''
            if vmd == 'update' and tag == 'install':
                exe = exe.replace('KIT1', 'KIT0')
        body.extend((r'if exist C:\E0\SETUP.LOG del C:\E0\SETUP.LOG', 'echo E0 SETUP start>COM1',
                     rf'start /w {exe} /yes {drop}/nopause /log C:\E0\SETUP.LOG'))
        codes = (6, 5, 4, 3, 2, 1)
        body.extend(f'if errorlevel {code} goto x{code}' for code in codes)
        body.extend(('echo E0 EXIT setup =0 >COM1', 'goto exited'))
        for code in codes:
            body.extend((f':x{code}', f'echo E0 EXIT setup ={code} >COM1', 'goto exited'))
        body.append(':exited')
        send('setup-log', r'C:\E0\SETUP.LOG')
        body.append('%RS% delay 20000')
        if tag == 'remove' and unlisted:
            # The screen runs on our driver until the restart, whose file is
            # gone by now: it still works, and plugged in again it comes up
            # with Windows' driver, which has no use for a touch here.
            probes(('drag',))
            body.extend(('echo E0 WANT unplug>COM1', '%RS% delay 20000'))
            export('unplugged', KEYS['dyn'])
            body.extend(('echo E0 WANT plug>COM1', '%RS% delay 60000'))
    if tag == 'cend' or re.fullmatch(r'c(in|out)\d', tag):
        export('runservices', RUNSERVICES)
    for label, key in KEYS.items():
        export(label, key)
    send('record', r'C:\RDCHID\RDCH9X.REC')
    send('system-ini', r'%windir%\SYSTEM.INI')
    for label, folder in (('drivers', r'%windir%\SYSTEM32\DRIVERS\RDC*.*'), ('inf-other', r'%windir%\INF\OTHER')):
        body.append(rf'dir {folder} >C:\E0\DIR.TXT')
        send(label, r'C:\E0\DIR.TXT')
    if tag == 'quick':
        probes(ROUNDS[:1])
        for name in ROUNDS[1:]:
            body.extend(('echo E0 WANT quick>COM1', '%RS% delay 40000'))
            probes((name,))
        export('dyn-quick', KEYS['dyn'])
    if tag == 'standby':
        before, after = STANDBY[mouse]
        if mouse:
            # 98 SE asks its wizard for the second mouse; the host needs the time.
            body.extend(('echo E0 WANT plug2>COM1', '%RS% delay 180000'))
        probes(before)
        body.extend(('echo E0 WANT sleep>COM1', '%RS% delay 3000',
                     r'start %XC%:\STANDBY.EXE', '%RS% delay 60000',
                     'echo E0 WOKE>COM1', '%RS% delay 30000'))
        probes(after)
    if tag == 'calibrate':
        probes(('before',))
        for want, switch, probe in (('fit', '/CALIBRATE', 'mirrored'), ('reset', '/RESET', 'normal')):
            body.extend((rf'start C:\RDCHID\RDCHCF32.EXE {switch}', '%RS% delay 8000', f'echo E0 WANT {want}>COM1',
                         f'%RS% delay {150000 if want == "fit" else 30000}'))
            probes((probe,))
    if tag in DRAGS or tag in ('inbox', 'removed'):
        probes(('drag', 'tap') if mouse else UNLISTED_PROBES if unlisted and tag == 'installed'
               else PROBES.get(tag, ('drag',)))
        if mouse:
            body.extend((r'if exist C:\E0\DOS.RDY del C:\E0\DOS.RDY', r'start /max %XC%:\DOSMOUSE.EXE C:\E0\DOS.LOG',
                         '%RS% delay 4000', 'echo E0 WANT dos>COM1', '%RS% delay 14000'))
            send('dos', r'C:\E0\DOS.LOG')
    if tag == 'second':
        body.extend(('echo E0 WANT unplug2>COM1', '%RS% delay 20000'))
        probes(('left',))
        export('dyn-one', KEYS['dyn'])
        body.extend(('echo E0 WANT plug2>COM1', '%RS% delay 45000'))
        probes(('again',))
        export('dyn-again', KEYS['dyn'])
    # rest: the seconds the host has for its screen and memory before the end
    body.extend(('echo E0 WANT still>COM1', f'%RS% delay {rest}000'))
    return '\n'.join(['@echo off', 'set XC=%1', r'set RS=%XC%:\RDCSTAGE.EXE', f'echo E0 BEGIN {tag}>COM1', *body,
                      f'echo E0 END {tag}>COM1', 'goto off', ':fail', f'echo E0 ERROR {tag}>COM1', ':off',
                      'echo E0 POWEROFF>COM1', 'start %RS% restart', ''])


def lines_begun(lines):
    return any(line.startswith('E0 BEGIN') for line in lines)


def dragged(boot, name='drag'):
    """The finger arrived: the button went down and up where it was, a move
    apart, in the screen's proportion."""
    good, events = boot.events(name)
    down = [(int(x), int(y)) for _, msg, x, y in events if msg == 'WM_LBUTTONDOWN']
    up = [(int(x), int(y)) for _, msg, x, y in events if msg == 'WM_LBUTTONUP']
    if not good or not down or not up or not all(down[0]):
        return False, f'events {len(events)} down {down} up {up}'
    ratios = [up[-1][axis] / down[0][axis] for axis in (0, 1)]
    want = CUT[1] / CUT[0]
    return all(abs(ratio - want) < 0.2 for ratio in ratios), f'down {down[0]} up {up[-1]}'


def ends(boot, name):
    """Where the button went down and where it came up."""
    good, events = boot.events(name)
    down = [(int(x), int(y)) for _, msg, x, y in events if msg == 'WM_LBUTTONDOWN']
    up = [(int(x), int(y)) for _, msg, x, y in events if msg == 'WM_LBUTTONUP']
    return (down[0], up[-1]) if good and down and up else None


def calibrated(boot):
    """The drag of the mirrored fit runs from right to left, that after the
    reset from left to right again, over the same places."""
    before, mirrored, normal = (ends(boot, name) for name in ('before', 'mirrored', 'normal'))
    detail = f'before {before} mirrored {mirrored} normal {normal}'
    if not before or not mirrored or not normal:
        return False, detail
    across = before[1][0] - before[0][0]
    near = across // 10

    def like(one, two):
        return all(abs(a - b) <= near for p, r in zip(one, two) for a, b in zip(p, r))
    return (across >= 100 and like(normal, before)
            and like(mirrored, ((before[1][0], before[0][1]), (before[0][0], before[1][1])))), detail


def clicked(boot, name, wanted, after=0):
    """One whole click of the wanted button and none of another, no sooner
    than after ms from the finger's arrival, which moved the pointer."""
    good, events = boot.events(name)
    rows = [(int(tick), msg) for tick, msg, _, _ in events if 'BUTTON' in msg]
    moved = [int(tick) for tick, msg, _, _ in events if msg == 'WM_MOUSEMOVE']
    waited = rows[0][0] - moved[0] if rows and moved else -1
    return (good and [msg for _, msg in rows] == [wanted + 'DOWN', wanted + 'UP'] and (not after or waited >= after),
            f'{rows} {waited} ms after the first movement')


def present(boot, block='dyn', panels=PANELS, driver='RDCTOUCH.SYS'):
    """For each screen: 'bound' when one node of it is there now, without a
    problem, and the class key that very node names loads the driver;
    'absent' when none is there, whatever its problem; else what is wrong."""
    def section(text, path):
        found = re.search(r'^\[HKEY_LOCAL_MACHINE\\' + re.escape(path) + r'\][^\n]*\n(.*?)(?=^\[|\Z)', text,
                          re.M | re.S | re.I)
        return found[1] if found else ''
    out = []
    for ident in panels:
        prefix = ident.replace('\\', '\\\\') + '\\\\'
        rows = [(key[1], row) for row in (boot.block(block) or '').split('\n\n')
                if (key := re.search(r'^"HardWareKey"="(.*)"', row, re.M)) and key[1].startswith(prefix)]
        if boot.block(block) is None:
            out.append('not read')
        elif not rows:
            out.append('absent')
        elif len(rows) > 1:
            out.append('twice')
        elif '"Problem"=hex:00,00,00,00' not in rows[0][1]:
            out.append('problem')
        else:
            name = re.search(r'^"Driver"="(.*)"', section(boot.block('enum-usb') or '', 'Enum\\' + rows[0][0].replace('\\\\', '\\')), re.M)
            key = section(hid_classes(boot), 'System\\CurrentControlSet\\Services\\Class\\'
                          + name[1].replace('\\\\', '\\')) if name else ''
            out.append('bound' if f'"NTMPDRIVER"="{driver}"' in key.upper() else 'other driver')
    return tuple(out)


def phase(boot):
    found = re.search(r'^Phase=(\w+)', boot.block('record') or '', re.M)
    return found and found[1]


# The notches of the whole two-finger scroll: a run that saw only some of them is no pass.
SCROLL_NOTCHES = 12


def scrolled(boot, name):
    good, events = boot.events(name)
    notches = [int(value) for _, msg, value, _ in events if msg == 'WM_MOUSEWHEEL']
    # Natural scrolling: fingers down, the view goes up.
    buttons = [msg for _, msg, _, _ in events if 'BUTTON' in msg]
    return (good and sum(notches) == SCROLL_NOTCHES * 120 and min(notches, default=0) > 0 and not buttons,
            f'{len(notches)} messages, {sum(notches) // 120} notches {notches} {buttons}')


def touch_binding(boot):
    """The NTMPDriver of each HID class key."""
    return re.findall(r'^"NTMPDriver"="([^"]*)"', hid_classes(boot), re.M | re.I)


def hid_classes(boot):
    """98 and 98 SE name the class HID, Me and 95 HIDClass."""
    return '\n'.join(boot.block(name) or '' for name in ('class-hid', 'class-hidclass'))


def e9ify(text):
    out = []
    for line in text.split('\n'):
        m = re.match(r'^(.*?)type (\S+?)\s*>COM1\s*$', line, re.I)
        if m:
            line = m.group(1) + 'D:\\RDE9.COM -f ' + m.group(2)
        else:
            m = re.match(r'^(.*?)echo(?:\.| (.*?))\s*>COM1\s*$', line, re.I)
            if m:
                line = m.group(1) + 'D:\\RDE9.COM' + (' ' + m.group(2) if m.group(2) else '')
        out.append(line)
    return '\n'.join(out)


def mouse_line(boot, block='system-ini'):
    found = re.search(r'^mouse=.*$', boot.block(block) or '', re.M | re.I)
    return found.group(0).strip() if found else None


def events_of(boot, name):
    """(message, x, y) of a probe's log."""
    return [(m.group(1), int(m.group(2)), int(m.group(3))) for m in
            re.finditer(r'^[0-9]+ (WM_[A-Z]+) (-?[0-9]+) (-?[0-9]+)', boot.block(name) or '', re.M)]


def one_mouse(boot, name):
    """How far the pointer went with one mouse, its clicks and wheel."""
    events = events_of(boot, name)
    at = [(x, y) for msg, x, y in events if msg == 'WM_MOUSEMOVE']
    across = max(x for x, _ in at) - min(x for x, _ in at) if at else 0
    down = max(y for _, y in at) - min(y for _, y in at) if at else 0
    clicks = sum(msg == 'WM_LBUTTONDOWN' for msg, _, _ in events)
    wheel = len(re.findall('WM_MOUSEWHEEL', boot.block(name) or ''))
    return (across > 10 or down > 10) and clicks == 1, f'moved {across},{down} clicks {clicks} wheel {wheel}'


def moved(boot):
    """Each mouse arrived: the USB one moved to the right, then the PS/2 one
    down, from where the probe put the pointer."""
    good, events = boot.events('drag')
    at = [(int(x), int(y)) for _, msg, x, y in events if msg == 'WM_MOUSEMOVE']
    if not good or not at:
        return False, f'events {len(events)}'
    across = max(x for x, _ in at) - min(x for x, _ in at)
    down = max(y for _, y in at) - min(y for _, y in at)
    return across > 40 and down > 40, f'x over {across}, y over {down}'


def no_setup(boot, serial, tag):
    """Is this a start of a guest that never had RDC's Setup?"""
    # Nothing of RDC is there, shown by listings that were read at
    # the begin of this start, and by what it could still export. A
    # shortcut left in StartUp is not read; its program is in the folder.
    def listing(name, path):
        text = boot.block(name) or ''
        whole = re.search(rf'^\s*Directory of C:\\{path}\s*$', text, re.M | re.I) and 'bytes free' in text
        return whole and not re.search(r'^(RDC|SETUP|RETROD)\S*\s|Retro Driver', text, re.M | re.I)

    def absent(name, parent):
        # The parent's name and no entry: Me writes "File not found" to
        # the screen, and after the name comes the free space alone.
        text = boot.block(name) or ''
        rest = re.split(rf'^\s*Directory of C:\\{parent}\s*$', text, flags=re.M | re.I)
        return len(rest) == 2 and re.fullmatch(r'\s*((File|Path) not found|[\d,.]+ (bytes|MB) free)\s*', rest[1], re.I)

    # Nowhere in the whole log, but where its record is said to be missing.
    rest = '\n'.join(x for x in serial.split('\n') if not x.startswith('E0 LOG-MISSING '))
    # The cycles have the pause of Setup in its place, the first and the last start have not.
    pause = [x.strip() for x in serial.split('\n') if x.startswith(('E0 SETUP', 'E0 EXIT setup'))]
    if re.search(r'RDC|RETROD|Retro Driver', rest, re.I) or pause != ([] if tag in ('inbox', 'cend') else ['E0 SETUP start', 'E0 EXIT setup =none']):
        return False
    missing = ('record',) if tag == 'inbox' else ('was-record', 'record')
    if (not all(f'E0 LOG-MISSING {name} C:\\RDCHID\\RDCH9X.REC' in serial.split('\n') for name in missing)
            or re.search(r'^E0 LOG-BEGIN (was-record|record|setup-log)$', serial, re.M)):
        return False
    if tag == 'inbox':
        return True             # it reads no listings of its own; the next start reads what it left
    ini, services = boot.block('was-system-ini') or '', boot.block('was-runservices') or ''
    return bool(listing('was-drivers', r'WINDOWS\\SYSTEM32\\DRIVERS') and listing('was-system', r'WINDOWS\\SYSTEM')
                 and (listing('was-inf', r'WINDOWS\\INF\\OTHER') or absent('was-inf', r'WINDOWS\\INF'))
                 and absent('was-folder', '')
                 and '[386Enh]' in ini and 'RDC' not in ini.upper()
                 and boot.block('class-mouse')
                 and 'RunServices]' in services and 'RDC' not in services.upper())


def judge(serials, played, exits, mouse=False, ps2only=False, sent=None, starts=None, control=False, unlisted=False,
          norestore=False, vmd=None):
    checks = {}
    panels = UNLISTED if unlisted else PANELS

    def check(name, ok, detail=''):
        checks[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': str(detail)}

    for tag, action in BOOTS.items():
        if tag not in serials:
            continue
        boot = Capture(serials[tag], played=tuple(played.get(tag, ())))
        check(f'{tag}.complete', boot.phase_completed(tag, '9x') and exits.get(tag) == 0, exits.get(tag))
        if tag in ('inbox', 'cend') and control:
            check(f'{tag}.no-setup', no_setup(boot, serials[tag], tag), 'read')
        if re.fullmatch(r'c(in|out)\d', tag):
            # A cycle counts with Setup's own result, in the only start of this
            # boot, with System Restore as this run wants it.
            log = boot.block('setup-log') or ''
            if control:
                check(f'{tag}.no-setup', no_setup(boot, serials[tag], tag), 'read')
            else:
                check(f'{tag}.setup', boot.exit('setup') == 3 and 'Step failed' not in log and log.strip() != '', f"exit {boot.exit('setup')}")
            record = boot.block('record') or ''
            check(f'{tag}.record', ('Phase=' in record) == (action == 'SETUP' and not control), record[:60])
            check(f'{tag}.restart', exits.get(tag) == 0, exits.get(tag))
            check(f'{tag}.one-start', (starts or {}).get(tag) == 1, (starts or {}).get(tag))
            services = boot.block('was-runservices') or ''     # as this start began
            value = re.search(r'^"\*StateMgr"="(.*)"', services, re.M)
            check(f'{tag}.system-restore', value is not None and (value[1] == '') == norestore,
                  ('on' if value[1] else 'off') if value else 'not read')
            continue
        if tag == 'cend':
            continue
        if tag == 'quick':
            for name in ROUNDS:
                good, detail = (bool(boot.events(name)[0]), 'read') if control else dragged(boot, name)
                check(f'quick.{name}', good, detail)
            where = present(boot, 'dyn-quick', driver='HIDUSB.SYS' if control else 'RDCTOUCH.SYS')
            check('quick.one-device', where[0] == 'bound', where)
        if vmd:
            line = (mouse_line(boot) or '').lower().replace(' ', '')
            if tag == line_boot(vmd):
                check(f'{tag}.line-set', (mouse_line(boot, 'line-set') or '').lower() == 'mouse=*vmd', mouse_line(boot, 'line-set'))
            if vmd in ('other', 'gone') and tag == 'install':
                code, log = boot.exit('setup'), boot.block('setup-log') or ''
                check('install.refused', code not in (0, 3) and 'names another mouse driver' in log, f'exit {code}')
                check('install.line-kept', line == 'mouse=*vmd', line)
                check('install.no-driver', 'RDCTOUCH.SYS' not in [name.upper() for name in touch_binding(boot)], touch_binding(boot))
                continue
            if vmd not in ('windows', 'other', 'gone') and tag != 'inbox':
                check(f'{tag}.line-right', line == 'mouse=*vmouse,msmouse.vxd', line)
                check(f'{tag}.one-start', (starts or {}).get(tag) == 1, (starts or {}).get(tag))
            if vmd not in ('windows', 'other', 'gone') and tag == 'install':
                check('install.touch-alone', not re.search(r'SYSTEM\\RDCMOU[.]DRV', boot.block('record') or '', re.I), 'the record')
            if vmd == 'windows':
                continue
        if control and not mouse:
            continue            # did Windows get through the same steps
        if action:
            code = boot.exit('setup')
            check(f'{tag}.setup', code == 3 or code == 0 and tag != 'update', f'exit {code}')
        drivers = [name.upper() for name in touch_binding(boot)]
        if mouse:
            check(f'{tag}.mouse-line', True, mouse_line(boot))
            if tag == 'standby':
                for name in STANDBY[True][0] + STANDBY[True][1]:
                    check(f'standby.{name}', *one_mouse(boot, name))
            if tag in ('inbox', 'installed', 'removed'):
                if not ps2only:
                    check(f'{tag}.usb-mouse', *one_mouse(boot, 'drag'))
                works, detail = one_mouse(boot, 'tap')
                stock = one_mouse(Capture(serials.get('inbox', '')), 'tap')[0]
                if tag == 'installed':
                    check(f'{tag}.ps2-mouse', works, detail)
                else:
                    # Windows' own driver, before and after: the same either way.
                    check(f'{tag}.ps2-mouse', works == stock, f'{detail}; before the install it moved: {stock}')
                check(f'{tag}.dos', True, ' | '.join((boot.block('dos') or 'none').split('\n')[:3]
                                                    + (boot.block('dos') or '').split('\n')[-3:]))
            if tag == 'removed':
                before = Capture(serials.get('inbox', ''))
                check('removed.line-back', mouse_line(boot) == mouse_line(before), (mouse_line(before), mouse_line(boot)))
            continue
        if tag in ('inbox',):
            check('inbox.binding', 'HIDUSB.SYS' in drivers and 'RDCTOUCH.SYS' not in drivers, drivers)
        if tag in DRAGS:
            check(f'{tag}.binding', 'RDCTOUCH.SYS' in drivers, drivers)
            for name in (UNLISTED_PROBES if unlisted and tag == 'installed' else PROBES.get(tag, ('drag',))) + (('before', 'left', 'again') if tag == 'second' else ()):
                action = PLAYS[name][1]
                if action == 'drag':
                    check(f'{tag}.{name}', *dragged(boot, name))
                elif action == 'two_scroll':
                    check(f'{tag}.{name}', *scrolled(boot, name))
                else:
                    check(f'{tag}.{name}', *clicked(boot, name, 'WM_LBUTTON' if action == 'tap'
                                                    else 'WM_RBUTTON', HOLD if action == 'hold' else 0))
        if tag == 'installed' and unlisted:
            # The other one went back after this start and runs from the next;
            # installed.binding shows its driver.
            check('installed.one-taken', present(boot, panels=panels) in (('bound', 'other driver'), ('bound', 'problem')),
                  present(boot, panels=panels))
        if tag == 'second':
            check('second.both-there', present(boot) == ('bound', 'bound'), present(boot))
            check('second.unplugged', present(boot, 'dyn-one') == ('bound', 'absent'), present(boot, 'dyn-one'))
            check('second.back', present(boot, 'dyn-again') == ('bound', 'bound'), present(boot, 'dyn-again'))
            check('second.one-start', (starts or {}).get(tag) == 1, (starts or {}).get(tag))
        if tag == 'calibrate':
            check('calibrate.fit-and-reset', *calibrated(boot))
        wanted = re.findall(r'^echo E0 WANT ([\w-]+)>COM1', batch(tag, unlisted=unlisted), re.M)
        idle = [name for name in wanted if name in PLAYS and not ((sent or {}).get(tag) or {}).get(name)]
        check(f'{tag}.reports-sent', not idle or tag in ('inbox', 'removed'), idle)
        if tag == 'standby':
            check('standby.binding', 'RDCTOUCH.SYS' in drivers, drivers)
            for name in STANDBY[False][0] + STANDBY[False][1]:
                check(f'standby.{name}', *dragged(boot, name))
        if tag == 'installed':
            record = boot.block('record') or ''
            check('installed.verified', re.search(r'^Phase=done$', record, re.M) and 'Pending=' not in record,
                  'the check after the restart did not end done')
            before = phase(Capture(serials.get('install', '')))
            check('installed.checked-after-restart', before == 'restart' and phase(boot) == 'done',
                  f'the record said {before} before the restart, {phase(boot)} after it')
        if tag == 'remove' and unlisted:
            check('remove.drag', *dragged(boot, 'drag'))
            check('remove.unplugged', present(boot, 'unplugged', panels)[0] == 'absent', present(boot, 'unplugged', panels))
            check('remove.replugged', present(boot, panels=panels, driver='HIDUSB.SYS')[0] == 'bound',
                  present(boot, panels=panels, driver='HIDUSB.SYS'))
        if tag == 'removed':
            # Both screens, the one plugged in after Setup ran too.
            check('removed.binding', 'RDCTOUCH.SYS' not in drivers and 'HIDUSB.SYS' in drivers
                  and present(boot, panels=panels) == ('other driver', 'absent' if vmd else 'other driver'),
                  f'{drivers} {present(boot, panels=panels)}')
            check('removed.files', boot.block('drivers') is not None
                  and not re.search(r'^RDCTOUCH', boot.block('drivers') or '', re.M | re.I), boot.block('drivers'))
            check('removed.inf', boot.block('inf-other') is not None
                  and not re.search(r'^RDCTCH9X', boot.block('inf-other') or '', re.M | re.I), boot.block('inf-other'))
    return checks


def boots(mouse, ps2only, standby, control=False, unlisted=False, restarts=False, quick=False, removals=False, vmd=None):
    if vmd:
        return VMD[vmd]
    if removals:
        return ('inbox', *(tag for pair in CYCLES for tag in pair), 'cend')
    if quick:
        return ('inbox', 'quick') if control else ('inbox', 'install', 'quick')
    if restarts:
        return (('inbox', *AFTER_INSTALL, *AFTER_REMOVE) if control
                else ('inbox', 'install', *AFTER_INSTALL, 'remove', *AFTER_REMOVE))
    if unlisted:
        return MOUSE_BOOTS
    if control:                         # Setup not run: Windows' own drivers
        return ('inbox', 'standby') if mouse else ('inbox', 'second', 'replug', 'restarted')
    if ps2only:
        return ('inbox',)
    names = list(MOUSE_BOOTS if mouse else [tag for tag in BOOTS if tag not in ('standby', 'quick', 'update', 'updated', *AFTER_INSTALL, *AFTER_REMOVE)
                                             and not re.fullmatch(r'c(in|out)\d|cend', tag)])
    if standby:
        names.insert(names.index('remove'), 'standby')
    return tuple(names)


CHAIN_END = 'end of chain\n'


def ended(data, cr3, rows):
    """Whether the VxD chain was read to its last block."""
    block = vxdlist9x._block(data, cr3, rows[-1][0]) if rows else None
    return block is not None and block[0] == 0


def watch_end(port, reasons):
    """A monitor of its own that hears why the emulator ends: guest-reset for
    a restart, guest-shutdown for a switching off. It reads until the emulator
    has gone."""
    deadline = time.monotonic() + 60
    while True:
        try:
            link = socket.create_connection(('127.0.0.1', port), 2)
            break
        except OSError:
            if time.monotonic() > deadline:
                return
            time.sleep(0.2)
    link.settimeout(None)
    try:
        with link, link.makefile('rb') as lines:
            link.sendall(b'{"execute": "qmp_capabilities"}\r\n')
            for line in lines:
                said = json.loads(line)
                if said.get('event') == 'SHUTDOWN':
                    reasons.append(said.get('data', {}).get('reason'))
    except (OSError, ValueError):
        pass                    # what was heard stays heard


def restart_checks(folder, result, wanted, serials):
    """What a restart series claims of each start beyond its batch: one start
    only, ended by the guest's reset, and RDCHID.VXD loaded where it is
    installed and not where it was removed."""
    rows = {}

    def row(name, ok, detail):
        rows[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': str(detail)}

    for tag in wanted:
        if tag not in serials or tag == 'inbox':
            continue
        starts = result.get('starts', {}).get(tag)
        row(f'{tag}.one-start', starts == 1, starts)
        reasons = result.get('shutdowns', {}).get(tag)
        row(f'{tag}.reset', reasons == ['guest-reset'], reasons)
        if result.get('control') or not (tag in ('install', 'remove') or tag in AFTER_INSTALL or tag in AFTER_REMOVE):
            continue
        listing = folder / f'vxds-{tag}.txt'
        if not listing.is_file():
            row(f'{tag}.vxd', False, 'the list of VxDs was not read')
            continue
        text = listing.read_text(encoding='ascii')
        if not text.endswith(CHAIN_END):
            row(f'{tag}.vxd', False, 'the chain of VxDs was not read to its end')
            continue
        loaded = re.search(r'\bRDCHID\b', text) is not None
        row(f'{tag}.vxd', loaded != (tag in AFTER_REMOVE), 'RDCHID loaded' if loaded else 'RDCHID not loaded')
    return rows


def finish(folder, result, save=True):
    serials = {tag: serial_text((folder / f'serial-{tag}.log').read_bytes())
               for tag in BOOTS if (folder / f'serial-{tag}.log').is_file()}
    mouse, ps2only = bool(result.get('mouse')), bool(result.get('ps2only'))
    result['checks'] = judge(serials, result['played'], result['exits'], mouse, ps2only,
                             result.get('sent'), result.get('starts'), bool(result.get('control')),
                             bool(result.get('unlisted')), bool(result.get('norestore')), result.get('vmd'))
    standby = bool(result.get('standby'))
    wanted = boots(mouse, ps2only, standby, bool(result.get('control')), bool(result.get('unlisted')),
                   bool(result.get('restarts')), bool(result.get('quick')), bool(result.get('removals')), result.get('vmd'))
    if standby:
        result['checks']['standby.suspended'] = {'status': 'PASS' if result.get('slept') else 'FAIL',
                                                 'detail': result.get('slept')}
    # The rig answers a message box and goes on. Setup shows none in its own
    # boot: one there is a program of Windows that stopped.
    for tag in ('install', 'remove', *(tag for pair in CYCLES for tag in pair)):
        if tag in serials:
            shown = sorted(path.name for path in (folder / 'screens').glob(f'{tag}-w*-box.png'))
            result['checks'][f'{tag}.no-box'] = {'status': 'FAIL' if shown else 'PASS', 'detail': ' '.join(shown)}
    if result.get('restarts'):
        result['checks'].update(restart_checks(folder, result, wanted, serials))
    missing = [tag for tag in wanted if tag not in serials]
    bad = missing + [name for name, row in result['checks'].items() if row['status'] != 'PASS']
    result['verdict'] = 'FAIL' if bad or result['error'] else 'PASS'
    if save:
        (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
    for name, row in result['checks'].items():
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
        def put(self, name, script):
            if args.guest == '98fe':
                script = e9ify(script.replace('\r\n', '\n'))
            Path(self.medium, name).write_bytes(script.replace('\r\n', '\n').replace('\n', '\r\n').encode('ascii'))

        def prepare(self):
            Path(self.shots).mkdir(parents=True)
            self.disk = str(Path(self.dir) / 'disk.qcow2')
            q.new_overlay(self.qimg, args.base, q.image_format(self.qimg, args.base), self.disk)
            self.medium = str(Path(self.dir) / 'medium')
            Path(self.medium).mkdir()
            hashes = {}
            for source in sorted(args.package.rglob('*')):
                if source.is_file():
                    name = source.relative_to(args.package).as_posix()
                    target = Path(self.medium, name)
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(source, target)
                    hashes[name] = sha256(target.read_bytes()).hexdigest()
            for name in ('E0SETUP.BAT', 'E0SETUP.REG', 'E0POLL.BAT', 'E0SEND.BAT'):
                self.put(name, (args.shared / 'guest' / name).read_text(encoding='ascii'))
            self.put('LINE.INF', LINE_INF)
            if args.guest == '98fe':
                self.put('JOB.BAT', '@echo off\nif not exist C:\\E0\\NUL md C:\\E0\necho E0 BOOT 9x>COM1\n'
                                    'call D:\\E0LEG.BAT D\n')
            return hashes

        def setup_boot(self):
            if args.guest != '98fe':
                return super().setup_boot()

        def start(self, tag):
            process = super().start(tag)
            if args.restarts and tag != 'setup':
                listener = threading.Thread(target=watch_end, daemon=True,
                                            args=(args.port + 6, self.shutdowns.setdefault(tag, [])))
                listener.start()
                self.listeners.append(listener)
            return process

        def qemu_args(self, tag):
            command = super().qemu_args(tag)
            if args.restarts and tag != 'setup':
                command += ['-qmp', f'tcp:127.0.0.1:{args.port + 6},server=on,wait=off']
            index = command.index('qemu-xhci,id=xh,p2=4,p3=0')
            if tag == 'setup':
                # The poller goes onto the disk on a machine with no USB
                # yet: the controller's own installation would take the keys.
                del command[index - 1:index + 1]
                return command
            command[index] = 'piix3-usb-uhci,id=xh'
            if args.guest == '98fe':
                for number, part in enumerate(command):
                    if part.startswith('file:') and 'serial-' in part:
                        command[number] = 'file:' + str(Path(self.dir) / f'com1-{tag}.log')
                    elif part.startswith('file,id=dbg,path='):
                        command[number] = 'file,id=dbg,path=' + str(Path(self.dir) / f'serial-{tag}.log')
            if args.ps2only:
                pass
            elif args.mouse:
                command += ['-device', 'usb-mouse,bus=xh.0']
            else:
                for number in (0, 1):
                    command += ['-chardev', f'socket,id=cf{number},host=127.0.0.1,port={args.port + 3 + number}',
                                '-device', f'usb-redir,chardev=cf{number},bus=xh.0']
            if args.guest == '98se':
                command += ['-drive', 'if=none,id=cd0,media=cdrom,readonly=on,file=' + str(args.cdrom),
                            '-device', 'ide-cd,drive=cd0,bus=ide.1,unit=0']
            return command

        def vxd_list(self, name):
            """The loaded VxDs, from the guest's memory. In a restart series the
            guest stands still meanwhile: its restart is near and must not cut
            the copy."""
            held = args.restarts
            try:
                if held:
                    q.qmp(self.qmp, 'stop')
                ram = Path(self.dir) / 'ram.bin'
                registers = q.hmp(self.qmp, 'info registers')
                cr3 = int(re.search(r'CR3=([0-9a-fA-F]+)', registers).group(1), 16)
                q.qmp(self.qmp, 'pmemsave', {'val': 0, 'size': 256 << 20, 'filename': str(ram)},
                      transaction_timeout=120)
                data = ram.read_bytes()
                ram.unlink()
                rows = vxdlist9x.vxds(data, cr3)
                (Path(self.dir) / f'vxds-{name}.txt').write_text(''.join(
                    f'{row[0]:08x} id {row[1]:04x} v{row[2]}.{row[3]:02d} {row[4]:8} services {row[5]}\n'
                    for row in rows) + (CHAIN_END if ended(data, cr3, rows) else ''), encoding='ascii')
                self.note(f'{name}: STMGR.EXE paths in memory: {len(re.findall(rb"RESTORE.STMGR[.]EXE", data, re.I))}')
                vmd = [row for row in rows if row[1] == 0x0C or row[4] in ('VMD', 'VMOUSE', 'MSMOUSE')]
                self.note(f'{name}: {len(rows)} VxDs; mouse ones {vmd}')
            except Exception as exc:
                self.note(f'{name}: the VxD list was not read: {exc!r}')
            finally:
                if held:
                    try:
                        q.qmp(self.qmp, 'cont')
                    except Exception as exc:
                        self.note(f'{name}: the guest was not set going again: {exc!r}')

        def stopped(self, name):
            """A stop: ten register samples, the screen and the memory are kept."""
            try:
                samples = []
                for _ in range(10):
                    samples.append(q.hmp(self.qmp, 'info registers'))
                    time.sleep(1)
                (Path(self.dir) / f'registers-{name}.txt').write_text('\n\n'.join(samples), encoding='ascii')
                self.shot(f'{name}-stopped')
                q.qmp(self.qmp, 'pmemsave', {'val': 0, 'size': 256 << 20,
                                             'filename': str(Path(self.dir) / f'ram-{name}.bin')},
                      transaction_timeout=120)
                self.note(f'{name}: registers and memory kept')
            except Exception as exc:
                self.note(f'{name}: the stop was not recorded: {exc!r}')

        def install_seen(self):
            return True     # the wizards are answered, not escaped

        def copy_dirs_9x(self):
            cd = {'98se': [r'E:\WIN98'], 'me': [r'C:\WINDOWS\OPTIONS\INSTALL'], '98fe': [r'C:\WIN98']}[args.guest]
            return cd + [r'D:\KIT1\98-me', r'C:\RDCHID\PKG', r'C:\WINDOWS\OPTIONS\CABS',
                    r'C:\WINDOWS\SYSTEM32\DRIVERS', r'C:\WINDOWS\SYSTEM']

        def pick_mouse(self, which):
            listing = q.hmp(self.qmp, 'info mice')
            found = re.findall(r'Mouse #([0-9]+): ([^\r\n]*)', listing)
            if which in ('HID', 'second'):
                # The first USB mouse, or the one plugged in later.
                numbers = sorted(int(n) for n, name in found if 'HID' in name)
                wanted = numbers[:1] if which == 'HID' else numbers[1:2]
                found = [(n, name) for n, name in found if int(n) in wanted]
                which = 'HID'
            for number, name in found:
                if which in name:
                    q.hmp(self.qmp, f'mouse_set {number}')
                    self.note(f'mouse {name}; {q.hmp(self.qmp, "info mice").strip()!r}')
                    return True
            return False

        def motion(self, which):
            """A small movement right and down, one click and two wheel notches."""
            def send(*events):
                q.qmp(self.qmp, 'input-send-event', {'events': list(events)})
                time.sleep(0.2)
            if not self.pick_mouse(which):
                self.note(f'no {which} mouse')
                return
            for _ in range(10):
                send({'type': 'rel', 'data': {'axis': 'x', 'value': 4}}, {'type': 'rel', 'data': {'axis': 'y', 'value': 2}})
            for down in (True, False):
                send({'type': 'btn', 'data': {'button': 'left', 'down': down}})
            for _ in range(2):
                for down in (True, False):
                    send({'type': 'btn', 'data': {'button': 'wheel-down', 'down': down}})

        def one_probe(self, tag, serial, name, which):
            q.send_chord(self.qmp, 'f7', self.layout)
            deadline = time.monotonic() + 300
            while f'E0 PROBE-BEGIN {name}' not in q.serial_lines(serial):
                if time.monotonic() >= deadline:
                    # F7 did not arrive: see whether the pointer still moves.
                    self.shot(f'{tag}-{name}-no-probe')
                    self.motion(which)
                    time.sleep(2)
                    self.shot(f'{tag}-{name}-no-probe-moved')
                    raise RuntimeError(f'{tag}: the probe {name} did not begin')
                time.sleep(0.25)
            self.motion(which)
            time.sleep(2)
            q.send_chord(self.qmp, 'f8', self.layout)
            self.played.setdefault(tag, []).append(name)

        def disk_text(self, name):
            """SYSTEM.INI as it is on the disk now."""
            try:
                raw = Path(self.dir) / 'disk.raw'
                disk9x.convert(self.qimg, self.disk, raw)
                with raw.open('rb') as image:
                    offset = 512 * struct.unpack_from('<I', image.read(512), 454)[0]
                    volume = Volume(image, offset)
                    start = disk9x.names(volume, volume.first)['WINDOWS'][0]
                    first, size, _ = disk9x.names(volume, start)['SYSTEM.INI']
                    data = b''.join(volume.cluster(c) for c in volume.chain(first)[0])[:size]
                raw.unlink()
                (Path(self.dir) / f'{name}-SYSTEM.INI').write_bytes(data)
                self.note(f'{name}: {re.findall(rb"(?im)^(?:mouse|device=.vmouse)[^\r\n]*", data)}')
            except Exception as exc:
                self.note(f'{name}: SYSTEM.INI was not read: {exc!r}')

        def sleep_and_wake(self, tag):
            def status():
                return q.qmp(self.qmp, 'query-status')['status']
            deadline = time.monotonic() + 90
            while True:
                try:
                    state = status()
                except OSError:
                    self.note(f'{tag}: QEMU ended: the guest switched off instead of standing by')
                    return
                if state == 'suspended':
                    break
                if time.monotonic() >= deadline:
                    self.note(f'{tag}: the guest did not suspend; status {state}')
                    self.shot(f'{tag}-no-sleep')
                    return
                time.sleep(0.5)
            time.sleep(15)
            q.qmp(self.qmp, 'system_wakeup')
            time.sleep(1)
            self.slept = f'suspended, woken by system_wakeup; status {status()}'
            self.note(f'{tag}: {self.slept}')

        def event(self, tag, text):
            if args.removals:
                with (Path(self.dir) / f'events-{tag}.log').open('a') as out:
                    out.write(f'{time.monotonic():.2f} {text}\n')

        def watch_tasks(self, tag, serial, alive):
            """Windows' MSGSRV32 takes part in every restart, and a restart that
            does not come has it asleep with events waiting (issue 0012). Its
            task's event count is read each second, from outside, beside the
            guest's markers, which are read before and after each sample;
            events9x.py says what the log shows. The memory is kept once, when ten samples in a row have events waiting."""
            if self.task.get('tag') != tag:
                self.task = {'tag': tag, 'at': None, 'next': 0, 'row': 0, 'kept': False, 'lines': 0, 'looked': False}
            task = self.task

            def markers():
                lines = q.serial_lines(serial)
                for line in lines[task['lines']:]:
                    if line.startswith('E0 ') and 'LOG-' not in line:
                        self.event(tag, 'mark ' + line)
                    if line == 'E0 POWEROFF':
                        task['asked'] = time.monotonic()
                task['lines'] = len(lines)
                return lines

            lines = markers()
            now = time.monotonic()
            if not alive or f'E0 BEGIN {tag}' not in lines or now < task['next']:
                return
            task['next'] = now + 1
            if not task['looked']:
                task['looked'] = True
                ram = Path(self.dir) / 'tasks.bin'
                q.qmp(self.qmp, 'pmemsave', {'val': 0, 'size': 256 << 20, 'filename': str(ram)}, transaction_timeout=120)
                data = ram.read_bytes()
                ram.unlink()
                found = [m.start() - 0xF2 for m in re.finditer(b'MSGSRV32TD', data) if (m.start() & 0xFFF) >= 0xF2]
                task['at'] = found[0] if len(found) == 1 else None
                self.event(tag, f'task {[hex(x) for x in found]}')
            if task['at'] is None:
                return
            answer = q.hmp(self.qmp, f'xp /1hx {task["at"] + 6:#x}') + q.hmp(self.qmp, f'xp /1wx {task["at"] + 0xF2:#x}')
            values = [int(x, 16) for x in re.findall(r': (0x[0-9a-f]+)', answer)]
            if len(values) != 2 or values[1] != 0x5347534D:         # "MSGS"
                self.event(tag, f'moved {answer!r}')
                task['at'] = None
                return
            self.event(tag, f'events {values[0]}')
            markers()
            self.event(tag, 'read')
            task['row'] = task['row'] + 1 if values[0] else 0
            if task['row'] >= 10 and not task['kept']:
                task['kept'] = True
                self.note(f'{tag}: MSGSRV32 has {values[0]} events waiting in ten samples')
                # The guest stands still meanwhile, so nothing is missed.
                q.qmp(self.qmp, 'stop')
                self.event(tag, 'held')
                since = time.monotonic()
                (Path(self.dir) / f'registers-{tag}-events.txt').write_text(q.hmp(self.qmp, 'info registers'), encoding='ascii')
                q.qmp(self.qmp, 'pmemsave', {'val': 0, 'size': 256 << 20, 'filename': str(Path(self.dir) / f'ram-{tag}-events.bin')},
                      transaction_timeout=120)
                self.event(tag, 'goes on')
                q.qmp(self.qmp, 'cont')
                if 'asked' in task:         # the guest did not run meanwhile
                    task['held'] = task.get('held', 0) + time.monotonic() - since

        def drag(self, tag, serial, name='drag'):
            q.send_chord(self.qmp, 'f7', self.layout)
            deadline = time.monotonic() + 300
            while f'E0 PROBE-BEGIN {name}' not in q.serial_lines(serial):
                if time.monotonic() >= deadline:
                    raise RuntimeError(f'{tag}: the probe did not begin')
                time.sleep(0.25)
            if args.mouse:
                listing = q.hmp(self.qmp, 'info mice')
                self.note(f'{tag}: {listing.strip()!r}')
                found = [(int(n), name) for n, name in re.findall(r'Mouse #([0-9]+): ([^\r\n]*)', listing)]
                for wanted, axis in (('HID', 'x'), ('PS/2', 'y')):
                    for number, name in found:
                        if wanted in name:
                            q.hmp(self.qmp, f'mouse_set {number}')
                            for _ in range(20):
                                q.qmp(self.qmp, 'input-send-event', {'events': [
                                    {'type': 'rel', 'data': {'axis': axis, 'value': 8}}]})
                                time.sleep(0.1)
                            self.note(f'{tag}: moved {name} along {axis}')
                            break
            else:
                number, action = PLAYS[name]
                screen = panels[0 if args.unlisted else number]
                start, end = (int(part * cff3emu.MAXIMUM) for part in CUT)
                sent = {'drag': lambda: screen.drag(start, start, end, end, pause=0.03),
                        'tap': lambda: screen.tap(end, start),
                        'hold': lambda: screen.tap(start, end, held=2.5),
                        'two_tap': screen.two_tap, 'two_scroll': screen.two_scroll}[action]()
                self.note(f'{tag}: {name}: {sent} reports sent')
                self.sent.setdefault(tag, {})[name] = sent
            time.sleep(3)
            q.send_chord(self.qmp, 'f8', self.layout)
            self.played.setdefault(tag, []).append(name)

        def target(self):
            """The red target on the calibration window, as eighths of it."""
            screen = q.grab(self.qmp, self.watcher.scratch)
            for x in (1, 7):
                for y in (1, 7):
                    at = screen.w * x // 8, screen.h * y // 8
                    near = [tuple(screen.px(at[0] + dx, at[1] + dy))[:3] for dx in range(-8, 9, 2) for dy in (-6, 0, 6)]
                    if sum(red > 120 and green < 90 and blue < 90 for red, green, blue in near) >= 3:
                        return x, y
            return None

        def calibrate(self, tag):
            """Enter begins; each target is touched mirrored in X; A accepts."""
            self.shot(f'{tag}-start')
            q.send_chord(self.qmp, 'ret', self.layout)
            time.sleep(4)
            for step in range(16):
                target = self.target()
                self.shot(f'{tag}-target{step}')
                self.note(f'{tag}: target {target}')
                if target is None:
                    break
                x, y = (cff3emu.MAXIMUM * eighths // 8 for eighths in target)
                panels[0].tap(cff3emu.MAXIMUM - x, y, held=1.5)
                time.sleep(4)
            self.shot(f'{tag}-accept')
            q.send_chord(self.qmp, 'a', self.layout)
            time.sleep(6)
            self.shot(f'{tag}-accepted')

        def boot(self, tag, starts=1):
            self.put('E0LEG.BAT', batch(tag, args.mouse, args.unlisted, args.norestore, args.nowheel, args.removals and args.control,
                                       rest=15 if args.restarts else 5, vmd=args.vmd))
            self.starts[tag] = starts
            log = Path(self.dir) / f'events-{tag}.log'
            if args.removals and log.exists():      # a second try begins anew, in a file of its own
                log.rename(log.with_name(f'events-{tag}-try{starts - 1}.log'))
            self.task = {}
            if tag == 'second' and not args.mouse:
                panels[1].unplug()      # a further start plugs it in again
            proc = self.start(tag)
            serial = str(Path(self.dir) / f'serial-{tag}.log')
            deadline = time.monotonic() + {'inbox': 2400, 'calibrate': 1800, 'second': 1800, 'standby': 1800, 'quick': 1800, **{t: 1500 for p in CYCLES for t in p}}.get(tag, 900)
            answer_at = time.monotonic() + 240
            seen, look_at, off_at = 0, time.monotonic() + 45, None
            press_at = time.monotonic() + 15 if args.vmd == 'device' and tag not in ('inbox', 'install') else None
            live_at = time.monotonic()
            watcher = Watcher(self.qmp, self.layout, '9x', self.shots, self.note)
            watcher.prefix = tag + '-'
            self.watcher = watcher
            try:
                # an emulator that has ended is read as such, also at the limit
                while True:
                    if time.monotonic() >= deadline:
                        if not args.restarts:
                            break
                        try:
                            proc.wait(10)
                        except subprocess.TimeoutExpired:
                            break
                    lines = q.serial_lines(serial)
                    if args.removals:
                        try:
                            self.watch_tasks(tag, serial, proc.poll() is None)
                        except (OSError, q.QmpError, ValueError):
                            # The restart ends the emulator, also in the middle of a sample.
                            try:
                                proc.wait(10)
                            except subprocess.TimeoutExpired:
                                pass
                            if proc.poll() is None:
                                raise
                            self.event(tag, 'ended in a sample')
                        if off_at:
                            off_at = self.task['asked'] + 300 + self.task.get('held', 0)
                    for line in lines[seen:]:
                        if line.startswith('E0 ') and 'LOG-' not in line:
                            self.note(f'{tag}: {line}')
                        if line == 'E0 POWEROFF':
                            # the same begin as in the event log
                            off_at = (self.task['asked'] + self.task.get('held', 0) if args.removals else time.monotonic()) + 300
                        want = line[8:] if line.startswith('E0 WANT ') else ''
                        if args.mouse and want in MOUSE_PROBES:
                            self.one_probe(tag, serial, want, MOUSE_PROBES[want])
                        elif not args.mouse and want in PLAYS:
                            self.drag(tag, serial, want)
                        if want == 'plug2' and not args.mouse:
                            panels[1].plug()
                        elif want == 'plug2':
                            q.qmp(self.qmp, 'device_add', {'driver': 'usb-mouse', 'bus': 'xh.0', 'id': 'mouse2'})
                            self.note(f'{tag}: a second USB mouse plugged in; {q.hmp(self.qmp, "info mice").strip()!r}')
                        if want == 'touch':
                            low, high = (int(part * cff3emu.MAXIMUM) for part in CUT)
                            self.note(f'{tag}: {panels[0].drag(low, low, high, high, pause=0.03)} reports sent')
                        if want == 'sleep':
                            self.sleep_and_wake(tag)
                        if line == 'E0 WANT dos':
                            self.shot(f'{tag}-dos')
                            for which in ('HID', 'PS/2'):
                                self.motion(which)
                                time.sleep(1.5)
                        if want == 'fit':
                            self.calibrate(tag)
                        if want in ('fit', 'reset'):
                            time.sleep(3)
                            self.shot(f'{tag}-{want}-message')
                            q.send_chord(self.qmp, 'ret', self.layout)
                        if line == 'E0 WANT quick':
                            panels[0].unplug()
                            time.sleep(GAP)
                            panels[0].plug()
                            count = self.quick = getattr(self, 'quick', 0) + 1
                            self.note(f'{tag}: the screen went and is back after {GAP} s, {count}')
                            for after in (3, 9):
                                time.sleep(after)
                                self.shot(f'{tag}-{count}-after{after}')
                        if line == 'E0 WANT still' and tag == 'quick':
                            self.stopped('quick-end')
                        if line == 'E0 WANT unplug':
                            panels[0].unplug()
                        if line == 'E0 WANT unplug2':
                            panels[1].unplug()
                        if line == 'E0 WANT plug':
                            panels[0].plug()
                        if line == 'E0 WANT still':
                            if args.restarts and tag != 'inbox':
                                # The restart is near: nothing of it may run
                                # before the screen and the memory are taken.
                                try:
                                    q.qmp(self.qmp, 'stop')
                                except Exception as exc:
                                    self.note(f'{tag}: the guest was not stopped: {exc!r}')
                            try:
                                self.shot(f'{tag}-still')
                            except Exception:
                                try:        # the monitor closes before the process has gone
                                    proc.wait(10)
                                except subprocess.TimeoutExpired:
                                    raise
                            if tag != 'inbox':
                                self.vxd_list(tag)
                    seen = len(lines)
                    if tag == 'installed' and args.unlisted and not lines_begun(lines) and time.monotonic() > answer_at:
                        # Setup's message on the screen it gave back can come up
                        # behind Windows' own start, without the keyboard.
                        for chord in ('alt-tab', 'ret'):
                            q.send_chord(self.qmp, chord, self.layout)
                            time.sleep(1)
                        self.note(f'{tag}: a message without the keyboard answered')
                        answer_at = time.monotonic() + 60
                    if press_at and time.monotonic() >= press_at:
                        # A device= line without its file stops the start until a key.
                        self.shot(f'{tag}-press')
                        q.send_chord(self.qmp, 'esc', self.layout)
                        press_at = time.monotonic() + 15 if not lines else None
                    code = proc.poll()
                    if code is not None:
                        if args.removals:       # what the guest wrote last comes first
                            self.watch_tasks(tag, serial, False)
                        self.event(tag, f'exit {code}')
                        self.exits[tag] = code
                        if code == 0 and starts < 4 and f'E0 END {tag}' not in q.serial_lines(serial):
                            self.note(f'{tag}: Windows restarted itself, start {starts + 1}')
                            live = Path(self.shots) / f'{tag}-live.png'
                            if live.is_file():
                                shutil.copyfile(live, Path(self.shots) / f'{tag}-restart{starts}.png')
                            self.disk_text(f'{tag}-restart{starts}')
                            Path(serial).replace(Path(self.dir) / f'serial-{tag}-start{starts}.log')
                            return self.boot(tag, starts + 1)
                        if code != 0:
                            raise RuntimeError(f'{tag}: QEMU ended with {code}')
                        return
                    if time.monotonic() >= live_at and proc.poll() is None:
                        live_at = time.monotonic() + 2
                        try:
                            self.shot(f'{tag}-live')
                        except Exception:
                            pass
                    if off_at and args.guest == '98fe' and time.monotonic() >= off_at - 240:
                        self.note(f'{tag}: 98 FE does not switch off; stopped by the host')
                        self.exits[tag] = 0
                        return
                    if off_at and time.monotonic() >= off_at and args.removals and proc.poll() is not None:
                        continue                # it ended just now
                    if off_at and time.monotonic() >= off_at and args.restarts:
                        try:        # one that ends at the limit has restarted
                            proc.wait(10)
                            continue
                        except subprocess.TimeoutExpired:
                            pass
                    if off_at and time.monotonic() >= off_at:
                        if args.removals:
                            self.event(tag, 'forced')
                        self.shot(f'{tag}-not-off')
                        if args.removals:
                            # Counted, and the power switched off as a user would.
                            self.stopped(tag)
                            self.note(f'{tag}: RESTART DID NOT COME in 300 s; switched off by the host')
                            self.exits[tag] = 'no restart'
                            return
                        raise RuntimeError(f'{tag}: Windows did not restart after the batch')
                    # Wizards and copy prompts, whenever they come, but not under
                    # the probe's window, which the keys would go to.
                    probing = any(f'E0 WANT {n}' in lines and f'E0 LOG-BEGIN {n}' not in lines
                                  for n in (*MOUSE_PROBES, *PLAYS, 'dos'))
                    if not off_at and not probing and time.monotonic() >= look_at:
                        watcher.look()
                        look_at = time.monotonic() + 10
                    time.sleep(0.25)
                code = proc.poll()
                if args.removals:       # as before an exit: what the guest wrote last comes first
                    self.watch_tasks(tag, serial, False)
                self.event(tag, 'timeout' if code is None else f'exit {code}')
                if code is not None:
                    self.exits[tag] = code
                self.shot(f'{tag}-timeout')
                self.vxd_list(f'{tag}-timeout')
                raise RuntimeError(f'{tag}: timed out')
            except RuntimeError:
                if proc.poll() is None:
                    self.stopped(tag)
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
    reading.played, reading.exits, reading.slept = {}, {}, None
    reading.sent, reading.starts, reading.task = {}, {}, {}
    reading.shutdowns, reading.listeners = {}, []
    panels, error, hashes = [], None, {}
    try:
        hashes = reading.prepare()
        panels.append(cff3emu.Panel(args.port + 3, str(Path(reading.dir) / 'cff3.log'),
                                    cff3emu.UNLISTED if args.unlisted else cff3emu.CFF3))
        panels.append(cff3emu.Panel(args.port + 4, str(Path(reading.dir) / 'p14s.log'),
                                    cff3emu.NOWHERE if args.unlisted else cff3emu.P14S, attached=args.unlisted))
        reading.setup_boot()
        for tag in boots(args.mouse, args.ps2only, args.standby, args.control, args.unlisted, args.restarts, args.quick, args.removals, args.vmd):
            reading.boot(tag)
    except Exception as exc:
        error = str(exc)
    finally:
        for panel in panels:
            panel.close()
    for listener in reading.listeners:
        listener.join(10)
    return finish(Path(reading.dir), {'vmd': args.vmd, 'control': args.control, 'quick': args.quick, 'removals': args.removals, 'norestore': args.norestore, 'nowheel': args.nowheel, 'restarts': args.restarts, 'unlisted': args.unlisted, 'standby': args.standby, 'slept': reading.slept, 'ps2only': args.ps2only, 'guest': args.guest, 'mouse': args.mouse, 'base': args.base.name, 'error': error,
                                      'package_sha256': hashes, 'played': reading.played,
                                      'exits': reading.exits, 'sent': reading.sent, 'starts': reading.starts,
                                      'shutdowns': reading.shutdowns})


def stage(args):
    """One folder for the box: this rig, the shared rig, the kit's 9x folder
    and the guest helper."""
    out = args.stage.resolve()
    out.mkdir(parents=True)
    rdchid = HERE.parent / 'rdchid-readings'
    for source in (HERE / 'disk9x.py', HERE.parent / 'setup-readings/fatcheck.py', HERE / 'vxdlist9x.py', HERE / 'run_usbtouch9x.py', HERE / 'cff3emu.py', HERE / 'leg_usbtouch.ps1',
                   rdchid / 'judge.py', rdchid / 'run_rdchid.py', HERE.parents[2] / 'src/win32/setupallow.h'):
        shutil.copyfile(source, out / source.name)
    if args.rde9:
        shutil.copyfile(args.rde9, out / 'pkg-rde9.com')
    shutil.copytree(args.shared, out / 'rig/guests', ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
    for folder in ('98-me', 'tools'):
        shutil.copytree(args.kit / folder, out / 'pkg/KIT1' / folder)
    shutil.copyfile(args.kit / 'SHA256.TXT', out / 'pkg/KIT1/SHA256.TXT')
    if args.before:
        for folder in ('98-me', 'tools'):
            shutil.copytree(args.before / folder, out / 'pkg/KIT0' / folder)
        shutil.copyfile(args.before / 'SHA256.TXT', out / 'pkg/KIT0/SHA256.TXT')
    watcom = args.watcom.resolve()
    build = out / 'build'
    build.mkdir()
    env = dict(os.environ, WATCOM=str(watcom), INCLUDE=f'{watcom / "h"};{watcom / "h/nt"}',
               PATH=str(watcom / 'binnt64') + os.pathsep + os.environ['PATH'])
    subprocess.run([str(watcom / 'binnt64/wcl386.exe'), '-bt=nt', '-q', '-wx', '-we', '-fe=RDCSTAGE.EXE',
                    str(rdchid / 'rdcstage.c')], cwd=build, env=env, check=True)
    shutil.copyfile(build / 'RDCSTAGE.EXE', out / 'pkg/RDCSTAGE.EXE')
    dos = dict(env, INCLUDE=str(watcom / 'h'))
    subprocess.run([str(watcom / 'binnt64/wcl.exe'), '-bt=dos', '-q', '-wx', '-we', '-fe=DOSMOUSE.EXE',
                    str(HERE / 'dosmouse.c')], cwd=build, env=dos, check=True)
    shutil.copyfile(build / 'DOSMOUSE.EXE', out / 'pkg/DOSMOUSE.EXE')
    subprocess.run([str(watcom / 'binnt64/wcl386.exe'), '-bt=nt', '-q', '-wx', '-we', '-fe=STANDBY.EXE',
                    str(HERE / 'standby.c')], cwd=build, env=env, check=True)
    shutil.copyfile(build / 'STANDBY.EXE', out / 'pkg/STANDBY.EXE')
    if args.rde9:
        (out / 'pkg-rde9.com').replace(out / 'pkg/RDE9.COM')
    shutil.rmtree(build)
    print('staged', out)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('one')
    for name in ('base', 'package', 'shared', 'work', 'qemu', 'cdrom'):
        one.add_argument('--' + name, type=Path, required=True)
    one.add_argument('--port', type=int, required=True)
    one.add_argument('--mouse', action='store_true')
    one.add_argument('--ps2only', action='store_true',
                     help='with --mouse: no USB mouse, the first boot alone (does Windows move the PS/2 one)')
    one.add_argument('--standby', action='store_true',
                     help='a boot after the install that suspends and wakes the guest (with --mouse, '
                          'after a second USB mouse is plugged in)')
    one.add_argument('--unlisted', action='store_true',
                     help='two screens no INF names, the second with a collection the driver cannot start on')
    one.add_argument('--restarts', action='store_true',
                     help='five restarts after the installation and five after the removal; ten with --control')
    one.add_argument('--removals', action='store_true', help='five times: installed, restarted, removed, restarted')
    one.add_argument('--nowheel', action='store_true', help='with --removals: without the mouse driver and its wheel program')
    one.add_argument('--norestore', action='store_true', help='with --removals, on Me: System Restore does not start')
    one.add_argument('--quick', action='store_true',
                     help='after the installation the screen goes and is back after 6 s, five times; the memory is kept')
    one.add_argument('--control', action='store_true',
                     help='without Setup: with --mouse --standby the first boot and the standby boot, else the '
                          'boots with both screens on the driver of Windows')
    one.add_argument('--vmd', choices=VMD, help='SYSTEM.INI mouse=*vmd: written before Setup installs the touch screen alone, '
                     'without Setup, or with more of what another product leaves')
    one.add_argument('--guest', choices=GUESTS, default='98se')
    put = commands.add_parser('stage')
    for name in ('stage', 'kit', 'shared', 'watcom'):
        put.add_argument('--' + name, type=Path, required=True)
    put.add_argument('--before', type=Path, help='for --vmd update: the package that is there first')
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
