#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Read USB touch on Windows 95 as the 95 SETUP.EXE installs it over the
released rdc-winwdm and rdc-usb-windows, with the simulated CF-F3 screen of
cff3emu.py.

  run_touch95.py run --guest 95|95rtm --rig RIG --base IMG --pay DIR --work DIR --port N --qemu EXE
                     [--hc xhci|uhci|ehci] [--unlisted] [--regress] [--calibrate] [--plain-screen] [--check]
  run_touch95.py judge DIR

The judge only ever says PASS or NOT PASS. A line that is not PASS is read by a
person, in the logs and pictures: whether the product, the rig or the capture
failed is not decided here.

PAY holds what the medium's PKG folder gets: 95\\SETUP.EXE (rdc-winwdm), UW
(rdc-usb-windows), KIT1 (this repository's kit), RDCSTAGE.EXE and the rig's
SLEEPW.EXE and EXITW.EXE. RIG is the folder of the rig's hda95ord.py.

The USB controller is there from the first start, as rdc-usb-windows' Setup
installs for the controllers it finds. Starts: b1 rdc-winwdm and
rdc-usb-windows, in one go as users do; b2 the installed controller; b3 the
screen, which the HID driver of rdc-usb-windows takes (Windows 95 at times
installs a new device only at the start after the one that found it); b4 the
same, then this Setup;
b5 the first touch after a start, drag, tap, press and hold, a long run of
taps, the screen unplugged and plugged again, drag, the PS/2 mouse; b6 the
first touch after another restart, then Setup's removal; b7 what is left,
the old mouse driver among it. --regress adds a USB mouse and keyboard beside
the screen in b5 and b6. --calibrate adds a calibration by mirrored touches
in b5, read again after the restart and then reset.
--unlisted plugs in a screen that no INF names: rdc-usb-windows 0.2.2.0 and
later marks it (RdcUsbHidTouchScreen = 1 in its Enum key), and Setup goes by that.

The PS/2 mouse is read in b4 before this Setup, in b5 with it installed and in
b7 after its removal. Installed, it must work. Before and after it must be the
same, works or dead: the CF-F3 screen says it is a HID boot mouse, and the
emulator's BIOS then leaves the PS/2 port off (docs/issues 0015).
--plain-screen plugs in the CF-F3 screen without that boot-mouse marking; the
PS/2 mouse must then work all three times. Only that run can show a removal
that leaves the mouse dead.
"""
import argparse
import json
from pathlib import Path
import re
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'rdchid-readings'), str(HERE.parent / 'pad95-readings')]
import cff3emu
import run_padusb95
import run_usbtouch9x as touch
from run_rdchid import serial_text

P = '%XC%:\\PKG\\'
SL = 'start /w @SL@ %d\n'
CONTROLLER = {'xhci': 'qemu-xhci,id=hc,p2=4,p3=0', 'uhci': 'piix3-usb-uhci,id=hc', 'ehci': 'usb-ehci,id=hc'}
KEYS = {'enum-usb': r'HKEY_LOCAL_MACHINE\Enum\USB',
        'class-hid': r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HIDClass',
        'uninstall': r'HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Uninstall',
        'vxd': r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\VxD',
        'wdmkit': r'HKEY_LOCAL_MACHINE\Software\WdmKit', 'dyn': r'HKEY_DYN_DATA\Config Manager\Enum'}
PROBES = {'b4': ('mpre',), 'b5': ('first', 'drag', 'tap', 'hold', 'loop', 'after', 'mps2'),
          'b6': ('first',), 'b7': ('mgone',)}
LOOP = 200                     # taps of the long run
TAP_REPORTS = 10               # what Panel.tap() sends when all of it arrives
# Where each tap of the long run lands on the 640x480 desktop: no two at the
# same place, so a lost tap or a doubled one shows wherever it is, and each
# farther from the one before than the gesture engine's double-tap snap
# (DoubleTapSlop 2500 of 65535, some 24 pixels).
PLACES = [(80 + 48 * (i % 10), 40 + 20 * (i // 10)) for i in range(LOOP)]
PLAYS = dict(touch.PLAYS, first=(0, 'tap'), reloaded=(0, 'drag'), beside=(0, 'tap'), loop=(0, 'loop'), kept=(0, 'drag'), normal=(0, 'drag'),
             mirrored=(0, 'drag'), mps2=(0, 'mps2'), mgone=(0, 'mps2'), mpre=(0, 'mps2'))
for name in ('first', 'loop', 'beside'):
    touch.PROBE_EVENTS[name] = touch.PROBE_EVENTS['tap']
for name in ('kept', 'normal', 'mirrored', 'reloaded'):
    touch.PROBE_EVENTS[name] = touch.PROBE_EVENTS['drag']
for name in ('mpre', 'mps2', 'mgone'):
    touch.PROBE_EVENTS[name] = touch.PROBE_EVENTS['keys']
CALIBRATE = 'start C:\\RDCHID\\RDCHCF32.EXE %s\n'
SETUPS = {'b4': 'install', 'b6': 'remove'}
REGRESS = False
CALIBRATION = False


def calibrate_on():
    global CALIBRATION
    CALIBRATION = True
    PROBES['b5'] += ('mirrored',)
    PROBES['b6'] += ('kept', 'normal', 'reloaded')


CLICKS = 520                    # fast left clicks
RCLICKS = 60
KEYS_TYPED = 'axzqwertyuiopsdfghjklcvbnm' * 3


def regress_on():
    global REGRESS
    REGRESS = True
    PROBES['b5'] += ('mbasic', 'mfast', 'mkeys', 'mreplug', 'beside')
    PROBES['b6'] += ('mrestart', 'beside')
    for name in ('mbasic', 'mfast', 'mkeys', 'mreplug', 'mrestart'):
        PLAYS[name] = (0, name)
        touch.PROBE_EVENTS[name] = touch.PROBE_EVENTS['keys']


def holds(events):
    """(press, release, places) of each left press: the places the pointer
    reached while held, the press place not counted."""
    found, down, places = [], None, set()
    for _, msg, x, y in events:
        at = int(x), int(y)
        if msg in ('WM_LBUTTONDOWN', 'WM_LBUTTONDBLCLK'):
            down, places = at, set()
        elif down is not None and msg == 'WM_MOUSEMOVE':
            places.add(at)
        elif down is not None and msg == 'WM_LBUTTONUP':
            found.append((down, at, places - {down}))
            down = None
    return found


def moved_while_held(events):
    return any(len(places) >= 2 for _, _, places in holds(events))


def boot_mouse(system_ini):
    """mouse.drv of [boot]."""
    section = re.search(r'^\[boot\]\s*$(.*?)(?=^\[|\Z)', system_ini or '', re.M | re.S | re.I)
    found = section and re.search(r'^mouse\.drv=(.*?)\s*$', section[1], re.M | re.I)
    return found and found[1].lower()


def no_right(events):
    """A drag is no press and hold: no right button comes with it."""
    if any('RBUTTON' in msg or 'MBUTTON' in msg for _, msg, _, _ in events):
        return False
    if goes_back(events):
        return False
    for down, up, places in holds(events):      # and the moves stay on the way
        if any(not (min(down[i], up[i]) - 16 <= place[i] <= max(down[i], up[i]) + 16) for place in places for i in (0, 1)):
            return False
        across, along = up[0] - down[0], up[1] - down[1]
        length = (across * across + along * along) ** 0.5
        if length and any(abs(across * (y - down[1]) - along * (x - down[0])) / length > 16 for x, y in places):
            return False
    return True


def dir_names(listing):
    """The names of the files in a DIR of Windows 95."""
    return {line[:12].strip().upper() for line in (listing or '').splitlines()
            if line[:1] not in ('', ' ', '.') and '<DIR>' not in line
            and not line.upper().startswith('RDCTOUCW')}


def hub_driven(enum_usb):
    """The controller's root hub still has its driver."""
    return bool(re.search(r'^\[[^\n]*\\Enum\\USB\\RDC\w*ROOT_HUB\\[^\n]*\]\n(?:(?!\[).*\n)*?"Driver"=',
                          (enum_usb or '').replace('\r', ''), re.M))


def usb_driven(enum_usb):
    """The Enum\\USB keys that have a driver."""
    return {key.upper() for key, body in re.findall(r'^\[([^\n]*\\Enum\\USB\\[^\n]*)\]\n((?:(?!\[).*\n)*)',
                                                    (enum_usb or '').replace('\r', ''), re.M) if '\n"Driver"=' in '\n' + body}


def hid_entries_missing(enum_usb, classes):
    """HIDClass entries that a USB device names and the class export lacks."""
    named = re.findall(r'^"Driver"="HIDClass\\\\(\d+)"', (enum_usb or '').replace('\r', ''), re.M | re.I)
    there = re.findall(r'\\Class\\HIDClass\\(\d+)\]', classes or '', re.I)
    return sorted(set(named) - set(there))


def key_names(export):
    """The keys of a registry export."""
    return set(re.findall(r'^\[([^\n]*?)\]\s*$', (export or '').replace('\r', ''), re.M))


def usb_bindings(enum_usb, classes):
    """Enum\\USB key to what drives it: the class entry's values for a HID
    device, else the Driver value."""
    text = (classes or '').replace('\r', '')
    entries = {number: tuple(sorted(body.split('\n\n')[0].strip().split('\n'))) for number, body in
               re.findall(r'^\[[^\n]*\\Class\\HIDClass\\(\d+)\]\n((?:(?!\[).*\n?)*)', text, re.M | re.I)}
    out = {}
    for key, body in re.findall(r'^\[([^\n]*\\Enum\\USB\\[^\n]*)\]\n((?:(?!\[).*\n?)*)',
                                (enum_usb or '').replace('\r', ''), re.M):
        if driver := re.search(r'^"Driver"="(.*)"', body, re.M):
            hid = re.fullmatch(r'HIDClass\\\\(\d+)', driver[1], re.I)
            flags = re.search(r'^"ConfigFlags"=(.*)$', body, re.M)
            out[key.upper()] = (entries.get(hid[1]) if hid else driver[1].upper(), flags and flags[1].strip())
    return out


def kept_lines(drivers, system):
    """The DIR lines (name, size, date) of what the released packages put there."""
    return {line.rstrip() for line in (drivers or '').splitlines()
            if line[:1] not in ('', ' ', '.') and '<DIR>' not in line and line[9:12] != 'LOG'
            and not line.startswith(('File not', 'Total'))} | {
        line.rstrip() for line in (system or '').splitlines()
        if line.upper().startswith('RDC') and not line.upper().startswith(('RDCHID', 'RDCMOU'))}


def files_listed(listing):
    """The file lines of a DIR /S."""
    return [line for line in (listing or '').splitlines()
            if line[:1] not in ('', ' ', '.') and '<DIR>' not in line
            and not line.startswith(('File not', 'Total', 'Directory', 'Volume'))]


def removal_checks(check, capture, text, host_log, last):
    """What a finished removal leaves, against the look before Setup."""
    before = lambda name: capture('b4').block(f'{name}-before')
    left = lambda name: capture(last).block(f'{name}-{last}')
    block = left('system')
    check(f'{last}.no-wheel-program', None if block is None else not re.search('RDCWHL|RDCHMON', block, re.I))
    entry = capture('b4').block('uninstall-b4') or ''
    # The path the removal of this reading is run by, so it is there and is the program.
    ours = re.search(r'^\[[^\n]*\\Uninstall\\RDCWinHid\]\s*\n((?:(?!\[).*\n?)*)', entry.replace('\r', ''), re.M | re.I)
    check('b4.remove-entry', True if ours and re.search(r'^"UninstallString"="C:\\\\RDCHID\\\\SETUP\.EXE /uninstall"\s*$', ours[1], re.M | re.I)
          else None if not entry else False)
    ini = left('win-ini')
    check(f'{last}.win-ini-clean', None if not ini else not re.search('RDCHID|RDCWHL|RDCHMON|RDCMOU', ini, re.I))
    classes = left('class-hid')
    check(f'{last}.no-touch-class-entry', None if not classes else 'RDCTOUCH' not in classes.upper())
    for name in ('uninstall', 'vxd'):
        had, has = key_names(before(name)), key_names(left(name))
        check(f'{last}.{name}-keys-as-before', had == has if had and has else None, sorted(had ^ has)[:5])
    own = left('own') if left('own') is not None else capture(last).block(f'own-{last}')
    check(f'{last}.nothing-in-RDCHID', None if own is None else not files_listed(own), files_listed(own)[:5])
    had = kept_lines(before('drivers'), before('system'))
    has = kept_lines(left('drivers'), left('system'))
    check(f'{last}.files-unchanged', had <= has if had and has else None, sorted(had - has)[:5])
    block = left('iosubsys')
    check(f'{last}.nothing-in-iosubsys', None if block is None else
          not re.search('RDCHID|RDCMOU|RDCTOUCH|PLAT', block, re.I))


def class_entries(export):
    """The HIDClass entries of a class export: key to values; the touch driver's
    own is Setup's."""
    text = (export or '').replace('\r', '')
    found = re.findall(r'^\[([^\n]*\\Class\\HIDClass\\\d+)\]\n((?:(?!\[).*\n?)*)', text, re.M | re.I)
    return {key.upper(): tuple(sorted(x for x in body.split('\n') if x.strip())) for key, body in found
            if 'RDCTOUCH' not in body.upper()}


def entries_lost(capture, names, last):
    """The entries seen under the given looks, the first counting, that the
    last one lacks or holds with other values. had is empty when a look is not
    there: nothing is read then."""
    had = {}
    if any(capture(tag).block(f'class-hid-{name}') is None for tag, name in names):
        return had, []
    for tag, name in names:
        for key, values in class_entries(capture(tag).block(f'class-hid-{name}')).items():
            had.setdefault(key, values)
    has = class_entries(capture(last).block(f'class-hid-{last}'))
    return had, sorted(key for key, values in had.items() if has.get(key) != values)


def bindings_before(capture, names):
    """Each USB key's driver, the look before Setup counting first."""
    out = {}
    for tag, name in names:
        out.update(usb_bindings(capture(tag).block(f'enum-usb-{name}'), capture(tag).block(f'class-hid-{name}')))
    return out


def goes_back(events):
    """While the left button is held, a move behind one already made (4 pixels
    of jitter)."""
    start, way, far, last = None, None, 0.0, None
    release = next(((int(x), int(y)) for _, msg, x, y in events if msg == 'WM_LBUTTONUP'), None)
    for _, msg, x, y in events:
        at = int(x), int(y)
        if msg in ('WM_LBUTTONDOWN', 'WM_LBUTTONDBLCLK') and release:
            start, way, far, last = at, (release[0] - at[0], release[1] - at[1]), 0.0, None
        elif msg == 'WM_LBUTTONUP':
            if start and (length := (way[0] ** 2 + way[1] ** 2) ** 0.5):
                along = ((at[0] - start[0]) * way[0] + (at[1] - start[1]) * way[1]) / length
                if along < far - 1 or last and max(abs(at[0] - last[0]), abs(at[1] - last[1])) > 8:
                    return True
            start = None
        elif start and msg == 'WM_MOUSEMOVE' and (length := (way[0] ** 2 + way[1] ** 2) ** 0.5):
            along = ((at[0] - start[0]) * way[0] + (at[1] - start[1]) * way[1]) / length
            if along < far - 4:
                return True
            far, last = max(far, along), at
    return False


def regress_judge(boot, tag, name, sent, check):
    every = (boot.block(name) or '').splitlines()
    begin = next((i for i, x in enumerate(every) if x.startswith('inject-begin')), len(every))
    end = next((i for i, x in enumerate(every) if x.startswith('inject-end')), len(every))
    rows = [line.split() for line in every[begin:end]]
    rows = [r for r in rows if len(r) >= 3 and r[0].isdigit() and r[1].startswith('WM_')]
    n = {}
    for r in rows:
        n[r[1]] = n.get(r[1], 0) + 1
    def count(*names):
        return sum(n.get('WM_' + x, 0) for x in names)
    lines = (boot.block(name) or '').splitlines()
    # Whole: the injection was marked done and the probe wrote its last line.
    whole = any(x.startswith('inject-end') for x in lines) and bool(lines) and bool(re.fullmatch(r'end [0-9]+', lines[-1]))
    # What the rig could not do says nothing about the product: not read.
    injected = bool(sent.get(name)) and not sent[name].get('blocked')
    check(f'{tag}.{name}-injected', True if injected else None, sent.get(name))
    whole = whole and injected
    if name != 'mkeys':
        want = 'HID' if name in ('mbasic', 'mfast', 'mreplug', 'mrestart') else 'PS/2'
        via = (sent.get(name) or {}).get('via') or ''
        check(f'{tag}.{name}-mouse', True if want in via and not via.startswith('changed') else None, via or 'not read')
        if not (want in via and not via.startswith('changed')):
            whole = False
    for button, key in (('L', 'left'), ('R', 'right'), ('M', 'middle')):
        down, up = count(f'{button}BUTTONDOWN', f'{button}BUTTONDBLCLK'), count(f'{button}BUTTONUP')
        want = sent.get(name, {}).get(key, 0)
        check(f'{tag}.{name}-{key}', down == up == want if whole else None, f'sent {want} down {down} up {up}')
        state = [r[1].endswith('UP') for r in rows if r[1].startswith(f'WM_{button}BUTTON')]
        check(f'{tag}.{name}-{key}-in-turn', state == [i % 2 == 1 for i in range(len(state))] if whole else None, f'{len(state)} events')
    print(f'NOTE {tag}.{name}  double clicks {count("LBUTTONDBLCLK")} moves {count("MOUSEMOVE")} wheel {count("MOUSEWHEEL")} keydown {count("KEYDOWN")}')
    late = [r for r in every[end:] if ' WM_KEYDOWN ' in r and r.split()[2] not in ('118', '119')]
    check(f'{tag}.{name}-no-later-key', not late if whole else None, late[:3])
    if name != 'mkeys':
        spots = [(int(r[2]), int(r[3])) for r in rows if r[1] == 'WM_MOUSEMOVE']
        wrong = [(a, b) for a, b in zip(spots, spots[1:]) if b[0] < a[0] or b[1] < a[1]]
        check(f'{tag}.{name}-direction', not wrong and len(set(spots)) >= 2 and spots[-1][0] > spots[0][0] and spots[-1][1] > spots[0][1]
              if whole else None, wrong[:3] or (spots[:1], spots[-1:]))
        check(f'{tag}.{name}-moves', count('MOUSEMOVE') > 0 if whole else None, count('MOUSEMOVE'))
    after = [r for r in every[end:] if ' WM_' in r and 'BUTTON' in r]
    check(f'{tag}.{name}-none-after', not after if whole else None, after[:3])
    if name == 'mfast':
        seen = ''.join('L' if 'LBUTTON' in r[1] else 'R' for r in rows if 'BUTTON' in r[1])
        check(f'{tag}.{name}-series-apart', 'RL' not in seen if whole else None, seen.count('RL'))
    if name == 'mbasic':
        order = ' '.join(r[1][3] + ('U' if r[1].endswith('UP') else 'D') for r in rows if 'BUTTON' in r[1])
        check(f'{tag}.{name}-overlap', order.replace('CD', 'DD').count('LD RD LU RU') >= 2 if whole else None, order)
        check(f'{tag}.{name}-doubleclick', count('LBUTTONDBLCLK') >= 1 if whole else None, count('LBUTTONDBLCLK'))
        spots = [(int(r[2]), int(r[3])) for r in rows if r[1] == 'WM_MOUSEMOVE']
        check(f'{tag}.{name}-moved', len(spots) > 3 if whole else None, len(spots))
        drags = [(abs(a[0] - b[0]) + abs(a[1] - b[1]), len(places))
                 for a, b, places in holds([(0, r[1], r[2], r[3]) for r in rows])]
        check(f'{tag}.{name}-drag', any(far > 40 and steps >= 2 for far, steps in drags) if whole else None,
              f'far and places while held, per press: {drags}')
    keys = [int(r[2]) for r in rows if r[1] == 'WM_KEYDOWN' and int(r[2]) not in (118, 119)]
    want = sent.get(name, {}).get('keys', '')
    check(f'{tag}.{name}-keys', keys == [ord(c.upper()) for c in want] if whole else None, f'sent {len(want)} got {len(keys)}')



def look(tag):
    text = ''
    for name, key in KEYS.items():
        text += ('if exist C:\\E0\\K.REG del C:\\E0\\K.REG\n'
                 f'start /w regedit /e C:\\E0\\K.REG "{key}"\ncall %XC%:\\E0SEND.BAT {name}-{tag} C:\\E0\\K.REG\n')
    for name, folder in (('drivers', 'SYSTEM32\\DRIVERS'), ('inf-other', 'INF\\OTHER'), ('inf', 'INF'), ('system', 'SYSTEM'), ('iosubsys', 'SYSTEM\\IOSUBSYS')):
        text += f'dir C:\\WINDOWS\\{folder}>C:\\E0\\DIR.TXT\ncall %XC%:\\E0SEND.BAT {name}-{tag} C:\\E0\\DIR.TXT\n'
    text += f'call %XC%:\\E0SEND.BAT system-ini-{tag} C:\\WINDOWS\\SYSTEM.INI\n'
    text += f'call %XC%:\\E0SEND.BAT win-ini-{tag} C:\\WINDOWS\\WIN.INI\n'
    return text + f'call %XC%:\\E0SEND.BAT record-{tag} C:\\RDCHID\\RDCH9X.REC\n'


def setup(tag, command):
    log = f'C:\\E0\\{tag}.LOG'
    text = f'if exist {log} del {log}\nstart /w {command} /yes /nopause /log {log}\n'
    for code in range(6, 0, -1):
        text += f'if errorlevel {code} goto {tag}{code}\n'
    text += f'echo E0 EXIT {tag} =0 >COM1\ngoto {tag}x\n'
    for code in range(6, 0, -1):
        text += f':{tag}{code}\necho E0 EXIT {tag} ={code} >COM1\ngoto {tag}x\n'
    return text + f':{tag}x\ncall %XC%:\\E0SEND.BAT {tag}-log {log}\n' + SL % 20000


def probe(name):
    text = ''.join(f'if exist C:\\E0\\PROBE.{ext} del C:\\E0\\PROBE.{ext}\n' for ext in ('RDY', 'BEG', 'END'))
    text += f'if exist C:\\E0\\{name}.LOG del C:\\E0\\{name}.LOG\n'
    return text + (f'start {P}RDCSTAGE.EXE probe C:\\E0\\{name}.LOG 0\n{P}RDCSTAGE.EXE probe-wait C:\\E0\\PROBE.RDY\n'
                   f'echo E0 WANT {name}>COM1\n{P}RDCSTAGE.EXE probe-wait C:\\E0\\PROBE.BEG\n'
                   f'echo E0 PROBE-BEGIN {name}>COM1\n{P}RDCSTAGE.EXE probe-wait C:\\E0\\PROBE.END\n'
                   f'call %XC%:\\E0SEND.BAT {name} C:\\E0\\{name}.LOG\n')


def phases(common):
    settle = common.WAIT + SL % 60000
    return [common.setup('95') + 'echo E0 UW begin>COM1\nstart /w ' + P
            + 'UW\\TOOLS\\RDCUINST\\RDCUINST.EXE /yes /nopause /log C:\\E0\\UW.LOG\necho E0 UW end>COM1\n'
            + 'call %XC%:\\E0SEND.BAT uwlog C:\\E0\\UW.LOG\n',
            settle + look('b2'),
            settle + look('b3'),
            settle + SL % 60000 + probe('mpre') + look('before') + setup('install', P + 'KIT1\\95\\SETUP.EXE') + look('b4'),
            settle + look('b5') + probe('first') + probe('drag') + probe('tap') + probe('hold') + probe('loop')
            + 'echo E0 SCREEN out>COM1\n' + SL % 20000 + look('unplugged')
            + 'echo E0 SCREEN in>COM1\n' + SL % 45000 + look('back') + probe('after') + probe('mps2')
            + (CALIBRATE % '/CALIBRATE' + SL % 8000 + 'echo E0 WANT fit>COM1\n' + SL % 150000 + probe('mirrored')
               if CALIBRATION else '')
            + ('echo E0 USB in>COM1\n' + SL % 150000 + 'echo E0 USB kbd>COM1\n' + SL % 200000 + look('usb') + probe('mbasic') + probe('mfast') + probe('mkeys')
               + 'echo E0 USB replug>COM1\n' + SL % 180000 + probe('mreplug') + probe('beside') if REGRESS else ''),
            settle + probe('first') + (probe('kept') if CALIBRATION else '')
            + (CALIBRATE % '/RESET' + SL % 8000 + 'echo E0 WANT reset>COM1\n' + SL % 30000 + probe('normal')
               # The screen again, so the driver reads what is saved.
               + 'echo E0 SCREEN out>COM1\n' + SL % 20000 + 'echo E0 SCREEN in>COM1\n' + SL % 45000 + probe('reloaded')
               if CALIBRATION else '') + ('echo E0 USB in>COM1\n' + SL % 150000 + 'echo E0 USB kbd>COM1\n' + SL % 200000 + probe('mrestart') + probe('beside') if REGRESS else '') + setup('remove', 'C:\\RDCHID\\SETUP.EXE /uninstall') + look('b6'),
            settle + look('b7') + 'dir /s C:\\RDCHID>C:\\E0\\OWN.TXT\ncall %XC%:\\E0SEND.BAT own-b7 C:\\E0\\OWN.TXT\n'
            + probe('mgone')]


def reading_class(common, q):
    class Reading(common.Reading):
        screen = None
        INSTALLED = 'E0 UW end'

        def hda_on(self, tag):
            return False

        def qemu_args(self, tag):
            args = super().qemu_args(tag)
            if tag == 'setup':
                return args
            args += ['-device', CONTROLLER[self.a.hc]]
            if tag in ('b1', 'b2'):
                return args
            return args + ['-chardev', f'socket,id=cf,host=127.0.0.1,port={self.qmp + 4}',
                           '-device', 'usb-redir,chardev=cf,bus=hc.0']

        usb_keys = False        # the keys go to the USB keyboard once it is plugged in
        mirrored = False        # the calibration in force

        def usb_plug(self, driver, ident):
            # Always the same port: Windows 95 names the device by it, and asks once.
            q.qmp(self.qmp, 'device_add', {'driver': driver, 'bus': 'hc.0', 'id': ident,
                                           'port': {'umouse': '3', 'ukbd': '4'}[ident]})
            self.usb_keys = self.usb_keys or driver == 'usb-kbd'
            time.sleep(5)

        def click_next(self):
            """Next or Finish of Windows' wizard, by the screen: until the USB
            keyboard has its driver the emulator's keys go nowhere. The button
            stands at a fixed place below the title bar."""
            screen = q.grab(self.qmp, str(Path(self.dir) / 'grab.ppm'))
            for y in range(screen.h):
                run = 0
                for x in range(screen.w):
                    red, green, blue = tuple(screen.px(x, y))[:3]
                    run = run + 1 if blue > 100 and red < 60 and green < 60 else 0
                    if run == 100:
                        at_x, at_y = x - 99 + 302, y + 295
                        across = cff3emu.MAXIMUM * at_x // screen.w
                        self.screen.tap(cff3emu.MAXIMUM - across if self.mirrored else across,
                                        cff3emu.MAXIMUM * at_y // screen.h)
                        self.note(f'wizard: touched ({at_x}, {at_y})')
                        return True
            return False

        def usb_input(self, name):
            def send(*events, wait=0.15):
                q.qmp(self.qmp, 'input-send-event', {'events': list(events)})
                time.sleep(wait)
            def rel(x, y):
                return [{'type': 'rel', 'data': {'axis': 'x', 'value': x}}, {'type': 'rel', 'data': {'axis': 'y', 'value': y}}]
            def btn(button, down):
                return {'type': 'btn', 'data': {'button': button, 'down': down}}
            done = {'left': 0, 'right': 0, 'middle': 0, 'keys': ''}
            def click(button, wait=0.15):
                send(btn(button, True), wait=wait)
                send(btn(button, False), wait=wait)
                done[button] += 1
            def typed(text, wait):
                for c in text:
                    q.send_chord(self.qmp, c, self.layout)
                    time.sleep(wait)
                done['keys'] += text
            for _ in range(8):
                send(*rel(5, 3))
            if name == 'mbasic':
                click('left')
                time.sleep(1.5)
                click('left', 0.06)
                click('left', 0.06)
                time.sleep(1.5)
                click('right')
                click('middle')
                send(btn('left', True), btn('right', True))      # both in one report
                send(btn('left', False), btn('right', False))
                send(btn('left', True))                          # and overlapping
                send(btn('right', True))
                send(btn('left', False))
                send(btn('right', False))
                done['left'] += 2
                done['right'] += 2
                time.sleep(1.5)
                send(btn('left', True))
                for _ in range(20):
                    send(*rel(8, 6), wait=0.05)
                send(btn('left', False))
                done['left'] += 1
                for way in ('wheel-up', 'wheel-down') * 3:
                    send(btn(way, True))
                    send(btn(way, False))
            elif name == 'mfast':
                for i in range(CLICKS):
                    click('left', 0.025)
                for i in range(RCLICKS):
                    click('right', 0.02)
            elif name == 'mkeys':
                typed(KEYS_TYPED, 0.12)
            else:                                   # mrestart, mfew, mreplug
                for _ in range(20):
                    click('left', 0.1)
                click('right')
                if name != 'mfew':
                    typed('axzaxz', 0.2)
            self.note(f"{name}: {done['left']} left {done['right']} right {len(done['keys'])} keys")
            return done

        def loop(self):
            whole = 0
            for x, y in PLACES:
                whole += self.screen.tap((2 * x + 1) * cff3emu.MAXIMUM // 1280,
                                         (2 * y + 1) * cff3emu.MAXIMUM // 960) == TAP_REPORTS
                time.sleep(0.06)        # the probe ends after 90 s
            return whole

        def target(self):
            """The red target on the calibration window, as eighths of it."""
            screen = q.grab(self.qmp, str(Path(self.dir) / 'grab.ppm'))
            for x in (1, 7):
                for y in (1, 7):
                    at = screen.w * x // 8, screen.h * y // 8
                    near = [tuple(screen.px(at[0] + dx, at[1] + dy))[:3]
                            for dx in range(-8, 9, 2) for dy in (-6, 0, 6)]
                    if sum(red > 120 and green < 90 and blue < 90 for red, green, blue in near) >= 3:
                        return x, y
            return None

        def calibrate(self):
            """Enter begins; each target is touched mirrored in X; A accepts."""
            q.send_chord(self.qmp, 'ret', self.layout)
            time.sleep(4)
            for step in range(16):
                target = self.target()
                self.shot(f'fit-target{step}')
                if target is None:
                    break
                x, y = (cff3emu.MAXIMUM * eighths // 8 for eighths in target)
                self.screen.tap(cff3emu.MAXIMUM - x, y, held=1.5)
                time.sleep(4)
            q.send_chord(self.qmp, 'a', self.layout)
            self.mirrored = True
            time.sleep(6)
            self.shot('fit-accepted')

        def play(self, name):
            q.send_chord(self.qmp, 'f7', self.layout)
            end = time.monotonic() + 300
            while f'E0 PROBE-BEGIN {name}' not in q.serial_lines(self.serial):
                if time.monotonic() >= end:
                    self.shot(f'{name}-no-probe')
                    raise RuntimeError(f'the probe {name} did not begin')
                time.sleep(0.25)
            if PLAYS[name][1] not in ('tap', 'drag', 'hold', 'loop'):
                blocked = run_padusb95.hardware_question(q.grab(self.qmp, str(Path(self.dir) / 'grab.ppm')))
                # The emulator gives relative motion to one mouse: a USB mouse
                # that the guest never polls leaves it with the PS/2 mouse.
                via = next((m['name'] for m in q.qmp(self.qmp, 'query-mice') if m.get('current')), '')
                self.sent[name] = self.usb_input('mfew' if name in ('mpre', 'mps2', 'mgone') else name)
                after = next((m['name'] for m in q.qmp(self.qmp, 'query-mice') if m.get('current')), '')
                self.sent[name]['via'] = via if after == via else f'changed: {via}, then {after}'
                if blocked:
                    self.sent[name]['blocked'] = blocked
                    self.shot(f'{name}-blocked')
                time.sleep(4)
                q.send_chord(self.qmp, 'f8', self.layout)
                return
            low, high = (int(part * cff3emu.MAXIMUM) for part in touch.CUT)
            if PLAYS[name][1] == 'drag':        # a slow guest sees the press before the first move
                self.screen._report(1, low, low)
                time.sleep(0.3)
            earlier = self.sent.get(name)
            sent = {'loop': lambda: self.loop(),
                    'drag': lambda: self.screen.drag(low, low, high, high, pause=0.03),
                    'tap': lambda: self.screen.tap(high, low),
                    'hold': lambda: self.screen.tap(low, high, held=2.5)}[PLAYS[name][1]]()
            self.sent[name] = sent if earlier is None else min(earlier, sent)    # played in two starts
            self.note(f'{name}: {sent} reports sent')
            time.sleep(3)
            q.send_chord(self.qmp, 'f8', self.layout)

        def on_line(self, line, watcher):
            super().on_line(line, watcher)
            if line.startswith('E0 WANT ') and line[8:] in PLAYS:
                self.play(line[8:])
            elif line == 'E0 WANT fit':
                self.calibrate()
            elif line == 'E0 WANT reset':
                self.mirrored = False
                time.sleep(4)
                q.send_chord(self.qmp, 'ret', self.layout)
                self.shot('reset')
            elif line == 'E0 USB in':
                self.usb_keys = False
                self.usb_plug('usb-mouse', 'umouse')
            elif line == 'E0 USB kbd':
                self.usb_plug('usb-kbd', 'ukbd')
            elif line == 'E0 USB replug':
                for ident in ('umouse', 'ukbd'):
                    q.qmp(self.qmp, 'device_del', {'id': ident})
                    time.sleep(8)
                self.usb_plug('usb-mouse', 'umouse')
                self.usb_plug('usb-kbd', 'ukbd')
            elif line == 'E0 SCREEN out':
                self.screen.unplug()
            elif line == 'E0 SCREEN in':
                self.screen.plug()
    return Reading


def ps2_state(boot, name, sent):
    """'works', 'dead', 'partial', or None when the reading cannot say. 'dead' is
    no mouse message anywhere in the probe's log, 'works' every click sent
    between the two injection marks."""
    lines = (boot.block(name) or '').splitlines()
    sent = sent.get(name) or {}
    begin = next((i for i, x in enumerate(lines) if x.startswith('inject-begin')), None)
    stop = next((i for i, x in enumerate(lines) if x.startswith('inject-end')), None)
    whole = begin is not None and stop is not None and begin < stop and bool(re.fullmatch(r'end [0-9]+', lines[-1]))
    via = sent.get('via') or ''
    if (not whole or sent.get('blocked') or 'PS/2' not in via or via.startswith('changed')
            or (sent.get('left'), sent.get('right')) != (20, 1)):
        return None

    def kinds(rows):
        return [x.split()[1] for x in rows if len(x.split()) > 1 and x.split()[1].startswith('WM_')]
    if not any(k.endswith(('MOUSEMOVE', 'BUTTONDOWN', 'BUTTONDBLCLK', 'BUTTONUP', 'MOUSEWHEEL')) for k in kinds(lines)):
        return 'dead'
    inside = kinds(lines[begin:stop])
    down = [sum(k in (f'WM_{b}BUTTONDOWN', f'WM_{b}BUTTONDBLCLK') for k in inside) for b in 'LR']
    up = [inside.count(f'WM_{b}BUTTONUP') for b in 'LR']
    return 'works' if 'WM_MOUSEMOVE' in inside and down == up == [20, 1] else 'partial'


def ps2_installed(check, boot, name, sent):
    """The PS/2 mouse while this product is installed: it must work."""
    state = ps2_state(boot, name, sent)
    check(f'b5.{name}-ps2-works', state == 'works' if state else None, state)


def ps2_beside(check, capture, sent, folder):
    """The PS/2 mouse before this Setup and after its removal."""
    # The run records whether its screen says it is a boot mouse; without that nothing may be dead.
    record = Path(folder) / 'screen.txt'
    mode = record.read_text().strip() if record.is_file() else ''
    allowed = ('works', 'dead') if mode == 'marked' else ('works',)
    before, after = (ps2_state(capture(tag), name, sent) for tag, name in (('b4', 'mpre'), ('b7', 'mgone')))
    print(f'NOTE PS/2 mouse before Setup: {before}; after the removal: {after}; screen {mode or "not recorded"}')
    check('b4.mpre-ps2', before in allowed if before else None, before)
    check('b7.mgone-ps2-as-before', after == before and after in allowed if before and after else None,
          f'before {before} after {after}')


def judge(folder):
    folder = Path(folder)
    if (folder / 'regress.txt').is_file() and not REGRESS:
        regress_on()
    if ((folder / 'calibrate.txt').is_file() or (folder / 'screens' / 'fit-accepted.png').is_file()) and not CALIBRATION:
        calibrate_on()
    unlisted = (folder / 'unlisted.txt').is_file()
    panels = (touch.UNLISTED if unlisted else touch.PANELS)[:1]
    text = {tag: serial_text((folder / f'serial-{tag}.log').read_bytes()) for tag in ('b1', 'b4', 'b5', 'b6', 'b7')
            if (folder / f'serial-{tag}.log').is_file()}
    sent = json.loads((folder / 'sent.json').read_text()) if (folder / 'sent.json').is_file() else {}
    checks = []
    host_log = (folder / 'host.log').read_text(errors='replace') if (folder / 'host.log').is_file() else ''

    def check(name, ok, detail=''):
        checks.append(None if ok is None else bool(ok))     # None: the log was cut
        print(('NOTREAD ' if ok is None else 'PASS ' if ok else 'FAIL ') + f'{name}  {detail}')

    def capture(tag):
        return touch.Capture(text.get(tag, ''), played=PROBES.get(tag, ()))

    def binding(tag, look_tag):
        """present(), over the block names of this rig and Windows 95's class."""
        boot = capture(tag)

        class Blocks:
            @staticmethod
            def block(name):
                return boot.block(f'{name}-{look_tag}')
        return touch.present(Blocks, panels=panels)[0]

    for tag in ('b1', 'b4', 'b5', 'b6', 'b7'):
        check(f'{tag}.whole', 'E0 POWEROFF' in text.get(tag, ''))
        check(f'{tag}.powered-off', True if f'boot {tag} ended (exit 0)' in host_log else None)
    for tag, name in SETUPS.items():
        code = capture(tag).exit(name)
        check(f'{tag}.{name}', None if code is None else code in (0, 3), f'exit {code}')
    # Before this Setup the HID driver of rdc-usb-windows holds the screen.
    check('b4.screen-there', binding('b4', 'before') == 'other driver', binding('b4', 'before'))
    if unlisted:
        rows = re.findall(r'^\[(HKEY_LOCAL_MACHINE\\Enum\\USB[^\n]*)\]\n((?:(?!\[).*\n?)*)',
                          capture('b4').block('enum-usb-before') or '', re.M)
        marks = [f'{key}: {value[1]}' for key, body in rows
                 if (value := re.search(r'^"RdcUsbHidTouchScreen"=(.*)$', body, re.M))]
        check('b4.marked', any(panels[0].lower() in mark.lower() and mark.endswith('dword:00000001') for mark in marks),
              '; '.join(marks) or 'no mark')
    check('b5.bound', binding('b5', 'b5') == 'bound', binding('b5', 'b5'))
    check('b5.unplugged', binding('b5', 'unplugged') == 'absent', binding('b5', 'unplugged'))
    check('b5.back', binding('b5', 'back') == 'bound', binding('b5', 'back'))
    record = capture('b5').block('record-b5') or ''
    check('b5.verified', re.search(r'^Phase=done$', record, re.M) and 'Pending=' not in record)
    for tag, names in PROBES.items():
        for name in names:
            boot, action = capture(tag), PLAYS[name][1]
            if name in ('mpre', 'mgone'):
                continue                # ps2_beside() below
            if action in ('tap', 'drag', 'hold'):
                # A send that did not all arrive says nothing about the product.
                whole_send = sent.get(name) == {'tap': TAP_REPORTS, 'drag': 62, 'hold': 252}[action]
                check(f'{tag}.{name}-all-sent', True if whole_send else None, sent.get(name))
                graded, events = boot.events(name)
                if graded:
                    rows = len(re.findall(r'WM_[LRM]BUTTON\w+ ', boot.block(name) or ''))
                    used = sum('BUTTON' in msg for _, msg, _, _ in events)
                    check(f'{tag}.{name}-no-later-click', rows == used, f'{rows} in the log, {used} graded')
            if action not in ('tap', 'drag', 'hold', 'loop'):
                regress_judge(boot, tag, name, sent, check)
                continue
            if name == 'loop':
                good, events = boot.events(name)
                seen = [(msg, int(x), int(y)) for _, msg, x, y in events if 'BUTTON' in msg] if good else []
                turns = [msg == 'WM_LBUTTONUP' for msg, _, _ in seen]
                check(f'{tag}.loop', None if not good or sent.get(name) != LOOP else turns == [i % 2 == 1 for i in range(2 * LOOP)]
                      and all(msg.startswith('WM_LBUTTON') and abs(x - PLACES[i // 2 % LOOP][0]) < 8
                              and abs(y - PLACES[i // 2 % LOOP][1]) < 8 for i, (msg, x, y) in enumerate(seen)),
                      f'{LOOP} taps, down {turns.count(False)} up {turns.count(True)}, log {"whole" if good else "cut"}')
                check(f'{tag}.loop-sent', True if sent.get(name) == LOOP else None, sent.get(name))
                every = len(re.findall(r'WM_[LRM]BUTTON\w+ ', boot.block(name) or ''))
                check(f'{tag}.loop-no-later-click', every == len(seen) if good else None, f'{every} in the log, {len(seen)} graded')
                continue
            if name in ('mirrored', 'kept'):
                # Touched from low to high; the mirrored fit gives it from
                # right to left.
                good, events = boot.events(name)
                down, up = ([(int(x), int(y)) for _, msg, x, y in events if msg == want]
                            for want in ('WM_LBUTTONDOWN', 'WM_LBUTTONUP'))
                ok = (good and len(down) == len(up) == 1 and abs(down[0][0] - 480) < 16 and abs(down[0][1] - 120) < 16
                      and abs(up[0][0] - 160) < 16 and abs(up[0][1] - 360) < 16 and moved_while_held(events) and no_right(events))
                check(f'{tag}.{name}', ok if good else None, f'down {down} up {up}')
                continue
            if name in ('first', 'beside'):
                # RDCHID.VXD moves the pointer of this screen (record 0040).
                good, events = boot.events(name)
                seen = [(msg, int(x), int(y)) for _, msg, x, y in events if 'BUTTON' in msg] if good else []
                if good and len(re.findall(r'WM_[LRM]BUTTON\w+ ', boot.block(name) or '')) != len(seen):
                    check(f'{tag}.{name}-no-later-click', False, 'a button message after the graded ones')
                # Mirrored from the calibration in b5 to its reset in b6.
                mirrored = CALIBRATION and (tag, name) in (('b5', 'beside'), ('b6', 'first'))
                at = 160 if mirrored else 480
                right = ([msg for msg, _, _ in seen] == ['WM_LBUTTONDOWN', 'WM_LBUTTONUP']
                         and all(abs(x - at) < 16 and abs(y - 120) < 8 for _, x, y in seen))
                check(f'{tag}.{name}', right if good else None, seen)
                continue
            if action == 'drag':
                # A slow guest gives the press with a later place of the drag.
                good, events = boot.events(name)
                down, up = ([(int(x), int(y)) for _, msg, x, y in events if msg == want]
                            for want in ('WM_LBUTTONDOWN', 'WM_LBUTTONUP'))
                ok = (good and len(down) == len(up) == 1 and abs(up[0][0] - 480) < 8 and abs(up[0][1] - 360) < 8
                      and 0 <= down[0][0] - 152 < 64 and abs(down[0][0] * 3 - down[0][1] * 4) < 12
                      and moved_while_held(events) and no_right(events))
                check(f'{tag}.{name}', ok if good else None, f'down {down} up {up}')
                check(f'{tag}.{name}-sent', True if sent.get(name) else None, sent.get(name))
                continue
            check(f'{tag}.{name}', *(touch.dragged(boot, name) if action == 'drag' else touch.clicked(
                boot, name, 'WM_LBUTTON' if action == 'tap' else 'WM_RBUTTON', touch.HOLD if action == 'hold' else 0)))
            if action in ('tap', 'hold'):
                graded, events = boot.events(name)
                x, y = (480, 120) if action == 'tap' else (160, 360)
                off = [(int(a), int(b)) for _, msg, a, b in events if 'BUTTON' in msg and (abs(int(a) - x) >= 16 or abs(int(b) - y) >= 16)]
                check(f'{tag}.{name}-place', not off if graded else None, off)
    ps2_installed(check, capture('b5'), 'mps2', sent)
    ps2_beside(check, capture, sent, folder)
    def mouse_line(tag, look_tag):
        return boot_mouse(capture(tag).block(f'system-ini-{look_tag}'))
    old, new, back = mouse_line('b4', 'before'), mouse_line('b4', 'b4'), mouse_line('b7', 'b7')
    check('b4.mouse-driver', new == 'rdcmou.drv', new)
    check('b7.mouse-driver-back', old and back == old, f'before {old} after {back}')
    left = capture('b7')
    # The screen goes back to the HID driver that had it, and what the two
    # released packages put there is still there.
    check('b7.screen-back', binding('b7', 'b7') == 'other driver', binding('b7', 'b7'))
    check('b7.hub-driven', hub_driven(left.block('enum-usb-b7')))
    had = bindings_before(capture, ([('b5', 'usb')] if REGRESS else [('b5', 'back')]) + [('b4', 'before')])
    has = usb_bindings(left.block('enum-usb-b7'), left.block('class-hid-b7'))
    other = [key for key, value in had.items() if has.get(key) != value]
    check('b7.usb-drivers-as-before', not other if had and has else None, other[:5])
    had, lost = entries_lost(capture, [('b4', 'before'), ('b5', 'back')] + ([('b5', 'usb')] if REGRESS else []), 'b7')
    check('b7.hid-entries-kept', not lost if had and left.block('class-hid-b7') else None, lost[:3])
    removal_checks(check, capture, text, host_log, 'b7')
    missing = hid_entries_missing(left.block('enum-usb-b7'), left.block('class-hid-b7'))
    check('b7.hid-entries-there', left.block('class-hid-b7') and not missing, missing)
    for name in ('drivers', 'system', 'inf', 'inf-other'):
        had, has = dir_names(capture('b4').block(f'{name}-before')), dir_names(left.block(f'{name}-b7'))
        check(f'b7.nothing-lost-in-{name}', had and had <= has, sorted(had - has)[:10])
    for name, own in (('drivers', 'RDCTOUCH'), ('inf-other', 'RDCTOUCW'), ('inf', 'RDCTOUCW'), ('system', 'RDCHID'), ('system', 'RDCMOU')):
        block = left.block(f'{name}-b7')
        check(f'b7.no-{own.lower()}-in-{name}', block is not None and 'Directory of' in block and not re.search(own, block, re.I))
    check('b7.no-record', 'E0 LOG-MISSING record-b7 ' in text.get('b7', ''))
    before = capture('b4').block('wdmkit-before')
    check('b7.winwdm-kept', before and before == left.block('wdmkit-b7'))
    print('VERDICT ' + ('PASS' if all(checks) else 'NOT PASS'))
    return 0 if all(checks) else 1


def run(args):
    sys.path[:0] = [str(args.rig), str(args.rig / 'vendor')]
    import hda95ord as common
    from hda98 import q
    common.phases = lambda guest, mode: phases(common)
    args.mode, args.late, args.cd = 'touch', False, None
    args.base, args.pay, args.work, args.qemu = map(str, (args.base, args.pay, args.work, args.qemu))
    if args.regress:
        regress_on()
    if args.calibrate:
        calibrate_on()
    reading = reading_class(common, q)(args)
    reading.max_boots, reading.STILL_S, reading.sent = 9, 300, {}
    reading.prepare()
    if args.check:
        print(Path(reading.medium, 'E0LEG.BAT').read_text())
        print(' '.join(reading.qemu_args('b5')))
        return 0
    reading.screen = cff3emu.Panel(reading.qmp + 4, str(Path(reading.dir) / 'cff3.log'),
                                   cff3emu.UNLISTED if args.unlisted else
                                   cff3emu.CFF3_PLAIN if args.plain_screen else cff3emu.CFF3)
    marked = reading.screen.model['boot'] != (0, 0)     # UNLISTED has no boot-mouse marking either
    (Path(reading.dir) / 'screen.txt').write_text('marked\n' if marked else 'plain\n', encoding='ascii')
    if args.unlisted:
        (Path(reading.dir) / 'unlisted.txt').write_text('a screen no INF names\n', encoding='ascii')
    if args.calibrate:
        (Path(reading.dir) / 'calibrate.txt').write_text('calibration by mirrored touches\n', encoding='ascii')
    if args.regress:
        (Path(reading.dir) / 'regress.txt').write_text('mouse and keyboard beside the screen\n', encoding='ascii')

    def make(mode):
        class Watcher(run_padusb95.watcher_class(common, q)):
            def hardware(self):
                if reading.usb_keys and run_padusb95.hardware_question(q.grab(self.port, self.scratch)) == 'wizard':
                    return reading.click_next()
                return super().hardware()
        watcher = Watcher(reading.qmp, reading.layout, mode, reading.shots, reading.note)
        watcher.owner = reading
        return watcher
    try:
        reading.leg(make_watcher=make)
    except Exception as error:
        reading.note(f'stopped: {error!r}')
    finally:
        reading.screen.close()
        args.check = True           # finish() asks for the command line again
        reading.finish()
        (Path(reading.dir) / 'sent.json').write_text(json.dumps(reading.sent) + '\n', encoding='ascii')
    reading.note('reading ' + ('ended' if reading.ended() else 'did not reach its end'))
    code = judge(reading.dir)
    return code if reading.ended() else 2


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    verbs = parser.add_subparsers(dest='verb', required=True)
    one = verbs.add_parser('run')
    one.add_argument('--guest', choices=('95', '95rtm'), required=True)
    one.add_argument('--hc', choices=sorted(CONTROLLER), default='xhci')
    for name in ('rig', 'base', 'pay', 'work', 'qemu'):
        one.add_argument('--' + name, type=Path, required=True)
    one.add_argument('--port', type=int, required=True)
    one.add_argument('--unlisted', action='store_true', help='a screen no INF names')
    one.add_argument('--plain-screen', action='store_true', help='the screen without the boot-mouse marking')
    one.add_argument('--check', action='store_true')
    one.add_argument('--calibrate', action='store_true', help='calibrate and keep it over a restart')
    one.add_argument('--regress', action='store_true', help='USB mouse and keyboard beside the screen')
    verbs.add_parser('judge').add_argument('folder', type=Path)
    args = parser.parse_args()
    return judge(args.folder) if args.verb == 'judge' else run(args)


if __name__ == '__main__':
    sys.exit(main())
