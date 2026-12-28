# SPDX-License-Identifier: GPL-2.0-or-later
"""Run or check a two-boot serial desktop reading."""

import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import socket
import struct
import subprocess
import sys
import time

from run_serial import packets, read_log, smartset
from serial_judge import PHASES, near, windows

BOOTS = ('control', 'reading')
# The further boots of a port stress run (port_stress.c), with RDCHID installed.
# They come before the reading boot, whose tap and drag then also show that touch
# works after a forced restart and a shutdown.
EXITS = ('force', 'stop')
# KERNEL32 of the first Windows 95 release can fault at 0137:BFF76510 in a forced
# restart, with or without RDCHID. Its message waits for a key. The digest is of
# the message's two lines on the 720x400 text screen.
FAULT_SHA256 = 'd389223683f3f082d19ff842896147b1b45dde759aa18b762a8a7502d75295cf'
FAULT_KEYS = r'(?:, \d keys at the KERNEL32 fault)?'
EXIT_FLAGS = {'force': 6, 'stop': 1}  # EWX_REBOOT | EWX_FORCE, EWX_SHUTDOWN
CYCLES = 60
PROFILES = ('2000', 'xp', '98se', '98fe', 'me', '95rtm', '95osr2')
AGENT = ('2000', 'xp')
# The guests set up from the MS-DOS boot floppy. The first edition of Windows
# 98 needs the same machine and the same way in as Windows 95.
W95 = ('95rtm', '95osr2', '98fe')
# The machine the Windows 95 bases were installed on and the 95 readings of
# rdc-usb-windows tests/guests/installer/inst_w95.py use. At full TCG speed
# Windows 95 stops at "While initializing device IOS: Windows protection error".
W95_HARDWARE = ['-machine', 'pc,usb=off', '-cpu', 'pentium', '-m', '64',
                '-rtc', 'base=localtime', '-icount', 'shift=2']
W95_NAMES = {'95rtm': 'Windows 95 (4.00.950)', '95osr2': 'Windows 95 OSR2 (4.00.1111)',
             '98fe': 'Windows 98 (4.10.1998)'}
# The MS-DOS 7.1 boot floppy of the OSR2 floppy set (Boot.img).
BOOT95_SHA256 = '134df44178444675237cf51fb1b7f7f60af1fc5f4170e8ceff5bd11d6965d6c9'
BOOT95_DROP = ('JO.SYS', 'AUTOEXEC.BAT', 'CONFIG.SYS')
# Seconds: the wait for the probe's first line, the probe after it and the
# restart. -icount makes the 95 guests about three times slower.
LIMITS = {'default': (300, 100, 100), '95': (900, 300, 300)}
SETUP95_LIMIT = 600
# SDESK's "os" line: platform, version and build of each profile's system.
SYSTEMS = {'2000': ('2', '5.0', '2195'), 'xp': ('2', '5.1', '2600'), '98se': ('1', '4.10', '2222'),
           '98fe': ('1', '4.10', '1998'),
           'me': ('1', '4.90', '3000'), '95rtm': ('1', '4.0', '950'), '95osr2': ('1', '4.0', '1111')}
FAILURES = ('failed ', 'shutdown-error ')
# Signatures of the Windows 2000 logon dialogs, excluding the editable fields.
WINDOWS = {
    '2000-gina-error': ((10, 11),
                        'ffffffffffff102c73ffffffffffff102873102c73102c73102c73ffffffffffff102c7318307bffffffffffff',
                        ((2, 4, 130, 16), (60, 45, 235, 33)),
                        '2355d4f71d6fda6912361017f1dd6087661f89614daf960c07e4692f38d5b994'),
    '2000-logon': ((10, 11),
                   '102873ffffffffffff102873102873ffffffffffff102873ffffffffffff102c73102c73ffffffffffff18307b',
                   ((2, 4, 120, 17), (70, 24, 259, 84)),
                   '8abaa51445e9fee60b923a5eacf0b4839cc78dddba4b7d73bb489676f8fee993'),
}

# The serial rig's D: window has a different active title gradient. Match
# the title and address text so the drive icon can vary independently.
EXPLORER_2000 = ((24, 9), 'ffffffffffffffffffffffffffffff08246b10287308286b',
                 ((22, 5, 21, 17), (78, 77, 16, 13)),
                 'e61f6c1da79e9f1cca62aab40a2a8b5c6b8e14ff41d4f588cab9f1d0aea87859')
EXPLORER_2000_KIND = 'w2k-explorer-d'
INACTIVE_EXPLORER_2000_KIND = 'w2k-explorer-d-inactive'
RESTART_2000_KIND = 'w2k-restart-serial'
RESTART_2000_PROMPT = 'corepin-2000-restart'
WINDOW_2000_LIMIT = 6

# The shared restart templates require 800x600. These two signatures use
# J25's 1024x768 capture. Leave the buttons and cursor out of the dialog hash.
INACTIVE_EXPLORER_2000 = ((24, 9), 'd6d3ced6d3ced6d3ced6d3ced6d3ce848284848684848284',
                          ((22, 5, 21, 17), (78, 77, 16, 13)),
                          '7421efd87f16822268071f4eabad168ec1960387c7d996d83a63a43f7711d8fa')
RESTART_2000 = ((18, 11), '102873ffffffffffff102873102c73102873102c73ffffffffffff102873102c73102c73',
                ((3, 3, 153, 18), (64, 32, 557, 28), (64, 72, 213, 15)),
                'f6c844316de59a7fb2b0fd36a1f7d6ea74f70fa6d6a66e6a7651439dacb7158f')


def register_2000_windows(screens):
    for kind, signature in {
        **WINDOWS,
        EXPLORER_2000_KIND: EXPLORER_2000,
        INACTIVE_EXPLORER_2000_KIND: INACTIVE_EXPLORER_2000,
        RESTART_2000_KIND: RESTART_2000,
    }.items():
        templates = screens.WINDOW_TEMPLATES.get(kind, ())
        if signature not in templates:
            screens.WINDOW_TEMPLATES[kind] = (*templates, signature)


def window_2000_action(screens, screen):
    if screens.window_match(screen, RESTART_2000_KIND) is not None or screens.fixed_match(
            screen, RESTART_2000_PROMPT):
        return 'alt-n', 'restart-deferred'
    if screens.window_match(screen, EXPLORER_2000_KIND) is not None:
        return 'alt-f4', 'explorer-closed'
    if screens.window_match(screen, INACTIVE_EXPLORER_2000_KIND) is not None:
        # Switch windows and wait for the active title before sending Close.
        return 'alt-esc', 'explorer-inactive'
    return None


def handle_2000_window(reading, watcher, screen, action):
    key, label = action
    reading.send_input(key)
    name = watcher.keep(screen, label)
    reading.note(f'Windows 2000: {label} ({name})')


def clear_2000_windows(reading, screens, watcher, screen):
    for _ in range(WINDOW_2000_LIMIT):
        action = window_2000_action(screens, screen)
        if action is None:
            return screen
        handle_2000_window(reading, watcher, screen, action)
        time.sleep(1)
        screen = watcher.capture()
    if window_2000_action(screens, screen) is not None:
        reading.note('Windows 2000: window handling limit reached')
        return None
    return screen


def stream(phase):
    if phase == 'tap':
        # Establish pen-up and allow automatic framing before the first contact.
        yield from (smartset(1500, 1700, False) for _ in range(5))
    yield from packets(phase)


def probe_captures(folder, guest, tag):
    channels = ('serial',) if guest in AGENT else ('parallel', 'debugcon')
    paths = (folder / f'{channel}-{tag}.log' for channel in channels)
    return [path for path in paths if path.is_file() and path.stat().st_size]


def desktop_qemu_args(command, folder, guest, tag, touch_port, stress=False):
    index = command.index('qemu-xhci,id=xh,p2=4,p3=0')
    del command[index - 1:index + 1]
    if tag == 'setup':
        return command

    index = command.index('-serial')
    if guest not in AGENT:
        del command[index:index + 2]
        command[command.index('-parallel') + 1] = f'file:{folder / f"parallel-{tag}.log"}'

    command[index:index] = [
        '-chardev', f'socket,id=touch,host=127.0.0.1,port={touch_port},server=on,wait=off',
        '-serial', 'chardev:touch']
    if stress:
        if tag in EXITS:
            # A restart must show as the BIOS starting again, not as QEMU's exit.
            index = command.index('reboot=shutdown')
            del command[index - 1:index + 1]
        command += ['-serial', 'null',
                    '-chardev', f'file,id=ports,path={folder / f"ports-{tag}.log"}',
                    '-device', 'isa-debugcon,iobase=0x402,chardev=ports']
    return command


def saved_system(log, guest, setup95):
    """The capture is from the profile's system. Captures of the earlier
    profiles that predate the os line still count; Windows 95 has none."""
    lines = re.findall(r'^os.*$', log, re.M)
    if not lines:
        return guest not in W95 and not setup95
    match = re.fullmatch(r'os (\d+) (\S+) (\d+) \[.*\]', lines[0])
    return len(lines) == 1 and bool(match) and match.groups() == SYSTEMS[guest]


def port_recovered(log):
    """No refusal of COM1 stands. While Windows starts another owner may
    still have the port open (VCOMM's IE_OPEN, -2): RDCHID tries again every
    two seconds, so one refusal counts as recovered when the next line about
    the port says it is served. A second one, or any other, fails. The probe
    prints the driver's startup log and then its live one, so a second copy
    counts once, but only when it repeats the first from the banner on, for
    as long as both last."""
    lines = [row for row in log.splitlines() if row]
    banners = [index for index, row in enumerate(lines) if row.startswith('vxd: RDCHID ')]
    if len(banners) == 2 and not banners[0]:
        first, live = lines[:banners[1]], lines[banners[1]:]
        shared = min(len(first), len(live))
        if first[:shared] == live[:shared]:
            lines = max(first, live, key=len)
    rows = [row[len('sertouch: '):] for row in lines if row.startswith('sertouch: COM1: ')]
    refused = 0
    for index, row in enumerate(rows):
        if not re.search(r'port busy|VCOMM .+ failed', row, re.I):
            continue
        served = index + 1 < len(rows) and re.fullmatch(r'COM1: \S+ at 9600 baud', rows[index + 1])
        refused += 1
        if refused > 1 or row != 'COM1: VCOMM open failed (error -2)' or not served:
            return False
    return bool(rows)


def judge(folder, guest, restarts=None):
    logs = {}
    for tag in BOOTS:
        captures = probe_captures(folder, guest, tag)
        logs[tag] = read_log(captures[0]) if len(captures) == 1 else ''
    expected = b''.join(packet for phase in PHASES for packet in stream(phase))
    checks = {}
    setup = [row.strip() for row in read_log(folder / 'serial-setup.log').splitlines()
             if re.match(r'E0 SETUP (\w+ 95|FAIL)', row)]
    for tag, log in logs.items():
        sent = folder / f'com1-{tag}.bin'
        required = {f'boot {tag}', 'desktop-shell', 'probe-end', 'reboot'}
        if tag == 'control':
            required.add('installed')
        checks[tag + '-complete'] = (required.issubset(log.splitlines())
                                      and tuple(windows(log)) == PHASES
                                      and not any(row.startswith(FAILURES) for row in log.splitlines()))
        checks[tag + '-system'] = saved_system(log, guest, bool(setup))
        checks[tag + '-playback'] = sent.is_file() and sent.read_bytes() == expected
    if guest in W95:
        checks['dos-setup'] = setup == ['E0 SETUP OK 95']
        checks['restarted'] = restarts == {tag: 0 for tag in BOOTS}
    control, reading = (logs[tag] for tag in BOOTS)
    idle = windows(control)
    # The observed explanation is that Windows sends WM_MOUSEMOVE when a window
    # is shown under a still pointer or when pointer capture or the foreground
    # window changes. The judge tolerates only moves at exactly the playback
    # window's start position, with no button events and no cursor movement.
    checks['control-no-input'] = len(idle) == len(PHASES) and all(
        start == end and all(kind == 'WM_MOUSEMOVE' and (x, y) == start
                             for kind, x, y in events)
        for start, end, events in idle.values())
    if guest in AGENT:
        checks['control-no-agent'] = 'agent-absent' in control.splitlines()
        checks['agent-on-desktop'] = 'agent-active' in reading.splitlines()
    else:
        checks['control-no-vxd'] = bool(re.search(r'^vxd-absent \d+$', control, re.M))
        _, start, body = reading.partition('vxd-log-begin\n')
        log, end, _ = body.partition('vxd-log-end\n')
        checks['vxd-log'] = bool(start and end)
        checks['vcomm-ready'] = bool(re.search(r'sertouch: COM1: \S+ at 9600 baud', log))
        checks['no-port-refusal'] = port_recovered(log)

    screen = re.search(r'^screen ([1-9]\d*) ([1-9]\d*)$', reading, re.M)
    size = tuple(map(int, screen.groups())) if screen else None
    seen = windows(reading)
    for phase, initial, final in (('tap', (1500, 1700), (1500, 1700)),
                                  ('drag', (1000, 1100), (2800, 2500))):
        checks[phase] = False
        if not size or phase not in seen:
            continue
        start, end, events = seen[phase]
        buttons = [(i, kind, (x, y)) for i, (kind, x, y) in enumerate(events) if 'BUTTON' in kind]
        if [kind for _, kind, _ in buttons] != ['WM_LBUTTONDOWN', 'WM_LBUTTONUP']:
            continue
        down, up = buttons
        motion = events if phase == 'tap' else events[down[0] + 1:up[0]]
        checks[phase] = (start != end and near(down[2], initial, size)
                         and near(up[2], final, size) and near(end, final, size)
                         and any(kind == 'WM_MOUSEMOVE' and (x, y) != start
                                 for kind, x, y in motion)
                         and (phase == 'tap' or down[2] != up[2]))
    return checks


def kernel32_fault(screen):
    if not screen or (screen.w, screen.h) != (720, 400):
        return False
    return sha256(screen.rgb[176 * 720 * 3:208 * 720 * 3]).hexdigest() == FAULT_SHA256


def port_reopens(log):
    """The opens of COM1 at the end of the probe's copy of the live log. Each
    reload of port_stress.c names the other baud rate and the last one the
    first setting, so a skipped or merged reload breaks the alternation."""
    live = log.rpartition('vxd: RDCHID ')[2]
    rows = re.findall(r'^sertouch: COM1: (.*)$', live, re.M)
    if rows[-1:] != ['auto at 9600 baud']:
        return 0
    count = 0
    for row, wanted in zip(reversed(rows[:-1]), ('elo at 9600 baud', 'elo at 19200 baud') * CYCLES):
        if row != wanted:
            break
        count += 1
    return count


def left_windows(log, tag):
    """RDCHID served COM1, another program went on opening COM2 without a
    refusal, and only then did it ask Windows to leave. A restart starts the
    BIOS again, a shutdown does not."""
    before, asked, after = log.partition(f'\nexit {EXIT_FLAGS[tag]} after ')
    opens = re.match(r'\d+ (\d+) opens, com2 refused (\d+)\n', after)
    first = re.findall(r'^opens \d+ (\d+), com2 refused (\d+) error \d+$', before, re.M)
    restarted = 'BUILD: gcc' in after  # SeaBIOS, on the same debug port
    return bool(asked and opens and 'served' in before.splitlines()
                and len(first) == 1 and int(first[0][0]) < int(opens[1]) and first[0][1] == opens[2]
                and not re.search(r'^failed', log, re.M) and restarted == (tag == 'force'))


def judge_ports(folder, guest, exits):
    """RDCHID opened its port again after every reload, another program opened
    COM2 all the while and LPT1 unless Windows has none, and Windows left both
    times. Everything but QEMU's exit code and the keys is read from the saved
    logs."""
    ports = {}
    for tag in ('reading',) + EXITS:
        path = folder / f'ports-{tag}.log'
        ports[tag] = read_log(path) if path.exists() else ''
    log = ports['reading'].splitlines()
    captures = probe_captures(folder, guest, 'reading')
    probe = read_log(captures[0]) if len(captures) == 1 else ''

    def count(port):
        rows = [re.fullmatch(rf'{port} opened (\d+) refused (\d+) error (\d+)', row) for row in log]
        rows = [tuple(map(int, row.groups())) for row in rows if row]
        return rows[0] if len(rows) == 1 else (0, 1, 0)

    # "cycle N opens M": M grows between any two services that are listed.
    opens = [int(row.split()[-1]) for row in log if re.fullmatch(r'cycle \d+ opens \d+', row)]
    lpt1, com2 = count('lpt1'), count('com2')
    return {
        'ports-cycles': f'cycles {CYCLES + 1}' in log and 'ports-end' in log
                        and not any(row.startswith('failed') for row in log),
        'ports-reopened': port_reopens(probe) == CYCLES,
        'ports-progress': len(opens) == CYCLES // 10 and all(a < b for a, b in zip(opens, opens[1:])),
        'ports-com2': com2[0] > 0 and com2[1] == 0,
        'ports-lpt1': (lpt1[0] > 0 and lpt1[1] == 0) or (lpt1[0] == 0 and lpt1[2] == 2),
        'ports-force': bool(re.fullmatch(r'restarted after \d+ s' + (FAULT_KEYS if guest == '95rtm' else ''),
                                         exits.get('force', ''))) and left_windows(ports['force'], 'force'),
        'ports-stop': exits.get('stop', '').startswith('qemu exit 0 ') and left_windows(ports['stop'], 'stop'),
    }


def put_batch(path, script):
    path.write_bytes(script.replace('\n', '\r\n').encode('ascii'))


def stage_poller(shared, medium, guest):
    nt = guest in AGENT
    names = ('E0SETUP.CMD', 'E0RUN.VBS', 'E0SETNT.REG', 'E0OFF.VBS') if nt else (
        'E0SETUP.BAT', 'E0SETUP.REG')
    for name in names:
        shutil.copyfile(shared / 'guest' / name, medium / name)
    name = 'E0POLL.' + ('CMD' if nt else 'BAT')
    script = (shared / 'guest' / name).read_text(encoding='ascii')
    # The bootstrap has its own COM1 log. The installed poller must leave
    # COM1 available for serial touch, including when VCOMM already owns it.
    script = ''.join(line for line in script.splitlines(keepends=True)
                     if not line.lower().startswith('mode com1:'))
    put_batch(medium / name, re.sub(r'>COM1\b', '>NUL', script, flags=re.I))


def stage_probe_leg(medium, guest, tag, stress=False):
    extension, wait = ('CMD', '/wait ') if guest in AGENT else ('BAT', '/w ')
    if guest in W95:
        # On Windows 95 a console still running at the probe's restart holds
        # Windows at a "Closing - E0POLL" box (the rdchid readings' rig95
        # references closing-e0poll.png and terminated-e0poll.png), so the
        # poller ends once the probe has started.
        wait = ''
    # E0POLL passes the medium letter. SDESK loads its siblings from there.
    mark = f'echo {tag}>>C:\\E0\\LEG.TXT\n' if guest in W95 else ''
    if tag in EXITS:
        put_batch(medium / 'E0LEG.BAT', f'@echo off\nstart %1:\\PORTS.EXE {tag}\n')
        return
    if stress:
        if tag == 'control' and guest not in W95:
            put_batch(medium / 'E0COM2.REG', 'REGEDIT4\n' + com2_reg(8))
            mark += 'regedit /s %1:\\E0COM2.REG\n'
        mark += f'start /w %1:\\PORTS.EXE {tag}\n'
    put_batch(medium / ('E0LEG.' + extension),
              f'@echo off\n{mark}start {wait}%1:\\SDESK.EXE {tag}\n')


class Fat12:
    """Root files of a FAT12 floppy image, after the Fat12 class of
    rdc-usb-windows tests/guests/winwdm-usbd/run_wwusbd.py: enough to give
    a boot floppy another AUTOEXEC.BAT and CONFIG.SYS."""

    def __init__(self, data):
        self.img = bytearray(data)
        bps, self.spc, self.res, self.nfat, self.nroot, total, _, self.spf = \
            struct.unpack_from('<HBHBHHBH', self.img, 11)
        if bps != 512 or not self.spc or not self.nfat or not self.spf or total * 512 != len(self.img):
            raise ValueError('not a FAT12 floppy image')
        self.root = (self.res + self.nfat * self.spf) * 512
        self.data = self.root + self.nroot * 32
        self.clusters = (total * 512 - self.data) // (self.spc * 512)

    def fat(self, cluster):
        offset = self.res * 512 + cluster * 3 // 2
        value = self.img[offset] | self.img[offset + 1] << 8
        return value >> 4 if cluster & 1 else value & 0xfff

    def set_fat(self, cluster, value):
        for copy in range(self.nfat):
            offset = (self.res + copy * self.spf) * 512 + cluster * 3 // 2
            old = self.img[offset] | self.img[offset + 1] << 8
            new = (old & 0xf) | value << 4 if cluster & 1 else (old & 0xf000) | value
            self.img[offset:offset + 2] = new.to_bytes(2, 'little')

    def entries(self):
        for index in range(self.nroot):
            offset = self.root + index * 32
            entry = self.img[offset:offset + 32]
            if not entry[0]:
                return
            if entry[0] == 0xe5 or entry[11] & 0x08 or entry[11] == 0x0f:
                continue
            stem = entry[:8].decode('ascii', 'replace').rstrip()
            ext = entry[8:11].decode('ascii', 'replace').rstrip()
            yield (offset, stem + ('.' + ext if ext else ''),
                   *struct.unpack_from('<HI', entry, 26))

    def names(self):
        return [name for _, name, _, _ in self.entries()]

    def chain(self, cluster):
        seen = set()
        while 2 <= cluster < 0xff8:
            if cluster in seen or cluster >= self.clusters + 2:
                raise ValueError('broken FAT12 cluster chain')
            seen.add(cluster)
            yield cluster
            cluster = self.fat(cluster)

    def read(self, name):
        per = self.spc * 512
        for _, found, first, size in self.entries():
            if found.upper() == name.upper():
                data = b''.join(self.img[self.data + (c - 2) * per:self.data + (c - 1) * per]
                                for c in self.chain(first))
                if len(data) < size:
                    raise ValueError(f'{name}: chain shorter than its size')
                return bytes(data[:size])
        raise KeyError(name)

    def delete(self, name):
        for offset, found, first, _ in list(self.entries()):
            if found.upper() == name.upper():
                for cluster in list(self.chain(first)):
                    self.set_fat(cluster, 0)
                self.img[offset] = 0xe5
                return True
        return False

    def add(self, name, data):
        stem, _, ext = name.upper().partition('.')
        if not 0 < len(stem) <= 8 or len(ext) > 3:
            raise ValueError('not an 8.3 name: ' + name)
        self.delete(name)
        per = self.spc * 512
        need = (len(data) + per - 1) // per
        free = [c for c in range(2, self.clusters + 2) if not self.fat(c)][:need]
        if len(free) < need:
            raise ValueError('no room for ' + name)
        for index, cluster in enumerate(free):
            self.set_fat(cluster, free[index + 1] if index + 1 < need else 0xfff)
            start = self.data + (cluster - 2) * per
            self.img[start:start + per] = data[index * per:(index + 1) * per].ljust(per, b'\0')
        for index in range(self.nroot):
            offset = self.root + index * 32
            if self.img[offset] in (0, 0xe5):
                entry = bytearray(32)
                entry[:11] = stem.ljust(8).encode('ascii') + ext.ljust(3).encode('ascii')
                entry[11] = 0x20
                struct.pack_into('<HHHI', entry, 22, 12 << 11, 15 << 9 | 1 << 5 | 1,
                                 free[0] if need else 0, len(data))
                self.img[offset:offset + 32] = entry
                return
        raise ValueError('no free root entry for ' + name)


def crlf(text):
    return text.replace('\n', '\r\n').encode('ascii')


# The floppy's MS-DOS copies the poller from the medium (D:) to C:\E0 and
# leaves a C:\AUTOEXEC.BAT that imports the Run value at the first start from
# the disk, before Windows loads: the first release's real-mode REGEDIT
# refuses the floppy's MS-DOS 7.1 ("Incorrect MS-DOS version"), as
# rdc-usb-windows tests/guests/installer/inst_w95.py records. The bases'
# own AUTOEXEC.BAT is "@ECHO OFF".
SETUP95_BATCH = r"""@ECHO OFF
C:
IF NOT EXIST D:\E0POLL.BAT GOTO medium
IF NOT EXIST D:\E0SETUP.REG GOTO medium
IF NOT EXIST D:\E0COM1.REG GOTO medium
IF NOT EXIST C:\E0\NUL MD C:\E0
IF EXIST C:\AUTOEXEC.BAT DEL C:\AUTOEXEC.BAT
IF EXIST C:\E0\E0POLL.BAT DEL C:\E0\E0POLL.BAT
IF EXIST C:\E0\E0SETUP.REG DEL C:\E0\E0SETUP.REG
IF EXIST C:\E0\E0COM1.REG DEL C:\E0\E0COM1.REG
IF EXIST C:\AUTOEXEC.BAT GOTO copy
IF EXIST C:\E0\E0POLL.BAT GOTO copy
IF EXIST C:\E0\E0SETUP.REG GOTO copy
IF EXIST C:\E0\E0COM1.REG GOTO copy
COPY /Y D:\E0POLL.BAT C:\E0\E0POLL.BAT
COPY /Y D:\E0SETUP.REG C:\E0\E0SETUP.REG
COPY /Y D:\E0COM1.REG C:\E0\E0COM1.REG
COPY /Y D:\E0AUTO.BAT C:\AUTOEXEC.BAT
IF NOT EXIST C:\E0\E0POLL.BAT GOTO copy
IF NOT EXIST C:\E0\E0SETUP.REG GOTO copy
IF NOT EXIST C:\E0\E0COM1.REG GOTO copy
IF NOT EXIST C:\AUTOEXEC.BAT GOTO copy
ECHO E0 SETUP OK 95>COM1
GOTO end
:medium
ECHO E0 SETUP FAIL 95 medium>COM1
GOTO end
:copy
ECHO E0 SETUP FAIL 95 copy>COM1
:end
"""
# Both bases were installed on a machine without serial ports, so Windows has
# no COM1. This is the key and driver entry that Windows 95 makes for a
# standard port at 3F8h, IRQ 4 (MSPORTS.INF, ComPort). BootConfig has the
# layout of the bases' own LPT1 and PS/2 mouse keys. SERIAL.VXD and
# SERENUM.VXD are already in WINDOWS\SYSTEM.
COM1_BOOTCONFIG = (bytes.fromhex('0004000000000000')
                   + struct.pack('<IIHHHHHBB', 0x14, 2, 0, 12, 0x3f8, 0x3ff, 0, 0, 3)
                   + struct.pack('<IIHHHH', 0x10, 4, 0, 4, 0, 0) + bytes(4))
COM2_BOOTCONFIG = (bytes.fromhex('0004000000000000')
                   + struct.pack('<IIHHHHHBB', 0x14, 2, 0, 12, 0x2f8, 0x2ff, 0, 0, 3)
                   + struct.pack('<IIHHHH', 0x10, 4, 0, 3, 0, 0) + bytes(4))
COM1_REG = r"""REGEDIT4

[HKEY_LOCAL_MACHINE\Enum\Root\*PNP0500\0000]
"Class"="Ports"
"HardwareID"="*PNP0500"
"DeviceDesc"="Communications Port (COM1)"
"FRIENDLYNAME"="Communications Port (COM1)"
"Mfg"="(Standard port types)"
"PortName"="COM1"
"Driver"="Ports\\0001"
"ConfigFlags"=hex:00,00,00,00
"BootConfig"=hex:%s

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Ports\0001]
"DriverDesc"="Communications Port"
"InfPath"="MSPORTS.INF"
"InfSection"="ComPort"
"DevLoader"="*vcomm"
"Enumerator"="serenum.vxd"
"PortDriver"="serial.vxd"
"Contention"="*vcd"
"PortSubClass"=hex:01
"DCB"=hex:1c,00,00,00,80,25,00,00,11,33,00,00,00,00,0a,00,0a,00,08,00,00,11,13,00,00,00
""" % ','.join(f'{byte:02x}' for byte in COM1_BOOTCONFIG)
DISK95_AUTOEXEC = r"""@ECHO OFF
IF EXIST C:\E0\REG.DON GOTO end
C:
CD \WINDOWS
REGEDIT /L:SYSTEM.DAT /R:USER.DAT \E0\E0SETUP.REG
REGEDIT /L:SYSTEM.DAT /R:USER.DAT \E0\E0COM1.REG
IF EXIST C:\E0\RUN.TXT DEL C:\E0\RUN.TXT
REGEDIT /L:SYSTEM.DAT /R:USER.DAT /E \E0\RUN.TXT HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run
CD \
IF NOT EXIST C:\E0\RUN.TXT GOTO end
C:\WINDOWS\COMMAND\FIND.EXE "START.EXE /m C:\\E0\\E0POLL.BAT" C:\E0\RUN.TXT>NUL
IF ERRORLEVEL 1 GOTO end
ECHO done>C:\E0\REG.DON
:end
"""


def com2_reg(index):
    """COM1_REG's keys for a standard port at 2F8h, IRQ 3, under free numbers."""
    listed = lambda data: ','.join(f'{byte:02x}' for byte in data)
    text = COM1_REG.split('REGEDIT4\n', 1)[1].replace('COM1', 'COM2')
    for old, new in (('*PNP0500\\0000', f'*PNP0500\\{index:04d}'),
                     ('Ports\\\\0001', f'Ports\\\\{index:04d}'), ('Ports\\0001', f'Ports\\{index:04d}'),
                     (listed(COM1_BOOTCONFIG), listed(COM2_BOOTCONFIG))):
        if text.count(old) != 1:
            raise ValueError('COM1_REG no longer has ' + old)
        text = text.replace(old, new)
    return text


def setup95_floppy(boot):
    """The boot floppy with the set-up batch, from the verified OSR2 Boot.img."""
    if sha256(boot).hexdigest() != BOOT95_SHA256:
        raise ValueError('the Windows 95 boot floppy is not the OSR2 Boot.img')
    image = Fat12(boot)
    for name in BOOT95_DROP:
        image.delete(name)
    image.add('AUTOEXEC.BAT', crlf(SETUP95_BATCH))
    image.add('CONFIG.SYS', crlf('FILES=30\n'))
    if (image.read('AUTOEXEC.BAT') != crlf(SETUP95_BATCH)
            or image.read('CONFIG.SYS') != crlf('FILES=30\n')
            or 'JO.SYS' in image.names()):
        raise ValueError('the set-up floppy did not read back as written')
    return bytes(image.img)


def stage_setup95(medium, stress=False):
    put_batch(medium / 'E0AUTO.BAT', DISK95_AUTOEXEC)
    put_batch(medium / 'E0COM1.REG', COM1_REG + (com2_reg(2) if stress else ''))


def setup95_args(command, floppy):
    command = list(command)
    command[command.index('order=c')] = 'order=a'
    return command + ['-drive', f'file={floppy},format=raw,if=floppy,index=0,readonly=on']


def limits(guest):
    return LIMITS['95' if guest in W95 else 'default']


def run(args):
    sys.path.insert(0, str(args.shared))
    import qemuguest as q
    import run_e0

    if args.guest == '2000':
        register_2000_windows(run_e0.screens)

    class DesktopReading(run_e0.Reading):
        def prepare(self):
            Path(self.shots).mkdir(parents=True)
            self.disk = str(Path(self.dir) / 'disk.qcow2')
            q.new_overlay(self.qimg, args.base, q.image_format(self.qimg, args.base), self.disk)
            self.medium = str(Path(self.dir) / 'medium')
            Path(self.medium).mkdir()
            hashes = {}
            names = ('RDCHMON.EXE',) if args.guest in AGENT else (
                'RDCHID.VXD', 'RDCMOU.DRV', 'RDCWHL.EXE', 'RDCSTAGE.EXE')
            for name in ('SDESK.EXE', *names):
                source = args.package / name
                staged = Path(self.medium) / name
                shutil.copyfile(source, staged)
                hashes[name] = sha256(staged.read_bytes()).hexdigest()
            if args.stress:
                shutil.copyfile(args.package / 'PORTS.EXE', Path(self.medium) / 'PORTS.EXE')
                hashes['PORTS.EXE'] = sha256((args.package / 'PORTS.EXE').read_bytes()).hexdigest()
            stage_poller(args.shared, Path(self.medium), args.guest)
            if args.guest in W95:
                stage_setup95(Path(self.medium), args.stress)
                self.floppy = Path(self.dir) / 'setup-a.img'
                self.floppy.write_bytes(setup95_floppy(args.boot_floppy.read_bytes()))
            return hashes

        def qemu_args(self, tag):
            command = desktop_qemu_args(super().qemu_args(tag), Path(self.dir), args.guest,
                                        tag, self.qmp + 2, args.stress)
            if args.guest in W95 and tag == 'setup':
                command = setup95_args(command, self.floppy)
            return command

        def setup_boot(self):
            if args.guest not in W95:
                return super().setup_boot()
            # MS-DOS from the floppy: no screen of Windows 95 is read or typed into.
            proc = self.start('setup')
            serial = Path(self.dir) / 'serial-setup.log'
            try:
                started = time.monotonic()
                enter_at = started + 20
                while time.monotonic() - started < SETUP95_LIMIT:
                    lines = q.serial_lines(str(serial))
                    if any(line.startswith('E0 SETUP FAIL') for line in lines):
                        raise RuntimeError(f'setup: {lines[-1]}')
                    if any(line.startswith('E0 SETUP OK 95') for line in lines):
                        # MS-DOS has closed the copies; let the disk settle before QEMU quits.
                        time.sleep(3)
                        self.note('setup: poller copied and registry import staged from MS-DOS')
                        return
                    if proc.poll() is not None:
                        raise RuntimeError(f'setup: QEMU exited before the set-up ({proc.returncode})')
                    if time.monotonic() >= enter_at:
                        # A DOS prompt such as "press any key", as inst_w95.py answers it.
                        q.send_chord(self.qmp, 'ret', self.layout)
                        enter_at = time.monotonic() + 15
                    time.sleep(1)
                self.shot('setup-timeout')
                raise RuntimeError('setup: E0 SETUP OK 95 did not arrive on COM1')
            finally:
                q.stop_qemu(proc, self.qmp)

        def logon_2000(self, tag, *, submit=True):
            screen = self.shot(f'{tag}-logon')
            if screen is None:
                return False
            if run_e0.screens.window_match(screen, '2000-gina-error'):
                raise RuntimeError(f'{tag}: Windows reported that msgina.dll failed to load')
            if submit and run_e0.screens.window_match(screen, '2000-logon'):
                q.send_chord(self.qmp, 'ret', self.layout)
                self.note(f'{tag}: submitted the base image logon dialog')
                return True
            return False

        def wait_desktop(self, proc, minimum, maximum):
            ready = super().wait_desktop(proc, minimum, maximum)
            if ready and proc.poll() is None and args.guest == '2000':
                if self.logon_2000('setup'):
                    ready = super().wait_desktop(proc, 20, maximum)
            if not ready or proc.poll() is not None:
                raise RuntimeError(f'setup: guest exited before desktop (QEMU exit {proc.poll()})')
            if args.guest == '2000':
                watcher = self.setup_watcher()
                clear_2000_windows(self, run_e0.screens, watcher, watcher.capture())
                self.setup_shots = watcher.n
            return ready

        def defer_2000_restart(self, watcher, screen, ready):
            # The shared Run gate calls this before checking the desktop.
            return clear_2000_windows(self, run_e0.screens, watcher, screen)

        def boot(self, tag):
            port = self.qmp + 2
            if not q.port_free(port):
                raise RuntimeError(f'COM1 socket port {port} is in use')
            stage_probe_leg(Path(self.medium), args.guest, tag, args.stress)
            proc = self.start(tag)
            folder = Path(self.dir)
            played = []
            try:
                with socket.create_connection(('127.0.0.1', port), timeout=4) as serial:
                    watcher = None
                    if args.guest == '2000':
                        watcher = self.setup_watcher()
                        watcher.prefix = f'{tag}-input-'
                        window_at = time.monotonic()
                        window_attempts = 0
                    started = False
                    submitted_logon = False
                    logon_at = time.monotonic() + 20
                    first, probe, restart = limits(args.guest)
                    if args.stress:
                        first = 900  # port_stress.c runs before the probe
                    deadline = time.monotonic() + first
                    while time.monotonic() < deadline:
                        captures = probe_captures(folder, args.guest, tag)
                        if len(captures) > 1:
                            raise RuntimeError(f'{tag}: both parallel and debugcon captures contain data')
                        lines = read_log(captures[0]).splitlines() if captures else []
                        # Once sampling starts, service the timed serial phases without screen polling.
                        if any(row.startswith('begin ') for row in lines):
                            watcher = None
                        if watcher is not None and time.monotonic() >= window_at:
                            screen = watcher.capture()
                            action = window_2000_action(run_e0.screens, screen)
                            if action is None:
                                window_attempts = 0
                            elif window_attempts < WINDOW_2000_LIMIT:
                                handle_2000_window(self, watcher, screen, action)
                                window_attempts += 1
                                if window_attempts == WINDOW_2000_LIMIT:
                                    self.note(f'{tag}: Windows 2000 window handling limit reached')
                            window_at = time.monotonic() + 2
                        if not started and f'boot {tag}' in lines:
                            started = True
                            deadline = time.monotonic() + probe
                            self.note(f'{tag}: poller launched the desktop probe')
                        if not started and args.guest == '2000' and time.monotonic() >= logon_at:
                            if self.logon_2000(tag, submit=not submitted_logon):
                                submitted_logon = True
                            logon_at = time.monotonic() + 20
                        for phase in PHASES:
                            if phase in played or not any(row.startswith(f'begin {phase} ') for row in lines):
                                continue
                            if any(row.startswith(f'end {phase} ') for row in lines):
                                raise RuntimeError(f'{tag}: missed {phase} window')
                            with (folder / f'com1-{tag}.bin').open('ab') as capture:
                                for packet in stream(phase):
                                    serial.sendall(packet)
                                    capture.write(packet)
                                    time.sleep(0.055)
                            played.append(phase)
                            self.note(f'{tag}: played {phase}')
                            if phase == 'tap':
                                self.shot(f'{tag}-targets')
                        if any(row.startswith(FAILURES) for row in lines):
                            raise RuntimeError(f'{tag}: guest reported {lines[-1]}')
                        if 'reboot' in lines:
                            try:
                                code = proc.wait(timeout=restart)
                            except subprocess.TimeoutExpired:
                                self.shot(f'{tag}-restart-timeout')
                                raise RuntimeError(f'{tag}: guest did not restart') from None
                            if code != 0:
                                raise RuntimeError(f'{tag}: guest reboot failed')
                            self.restarts[tag] = code
                            return
                        if proc.poll() is not None:
                            raise RuntimeError(f'{tag}: QEMU exited before completion ({proc.returncode})')
                        time.sleep(0.1)
                    self.shot(f'{tag}-timeout')
                    if args.guest in W95:
                        # What still runs: Windows 95's Close Program list.
                        q.send_chord(self.qmp, 'ctrl-alt-delete', self.layout)
                        time.sleep(20)
                        self.shot(f'{tag}-timeout-tasks')
                    if not started:
                        raise RuntimeError(f'{tag}: poller probe did not report')
                    raise RuntimeError(f'{tag}: probe timed out')
            finally:
                q.stop_qemu(proc, self.qmp)

        def leave(self, tag):
            """A forced restart or a shutdown while RDCHID holds its port and
            another program opens ports without a pause."""
            stage_probe_leg(Path(self.medium), args.guest, tag)
            proc = self.start(tag)
            log = Path(self.dir) / f'ports-{tag}.log'
            try:
                with socket.create_connection(('127.0.0.1', self.qmp + 2), timeout=4):
                    deadline = time.monotonic() + 900
                    while not re.search(r'^exit \d+', read_log(log) if log.exists() else '', re.M):
                        if proc.poll() is not None or time.monotonic() > deadline:
                            self.shot(f'{tag}-no-start')
                            return 'did not start'
                        time.sleep(1)
                    left, last, n, keys = time.monotonic(), None, 0, 0
                    while time.monotonic() - left < 420:
                        if proc.poll() is not None:
                            return f'qemu exit {proc.returncode} after {time.monotonic() - left:.0f} s'
                        if 'BUILD: gcc' in read_log(log).partition('\nexit ')[2]:
                            return (f'restarted after {time.monotonic() - left:.0f} s'
                                    + (f', {keys} keys at the KERNEL32 fault' if keys else ''))
                        # Looked at every second: a restarted guest that is stopped
                        # after its BIOS starts in the start menu the next time.
                        until = time.monotonic() + 15
                        while (time.monotonic() < until and proc.poll() is None
                               and 'BUILD: gcc' not in read_log(log).partition('\nexit ')[2]):
                            time.sleep(1)
                        if (tag == 'force' and args.guest == '95rtm' and proc.poll() is None
                                and time.monotonic() - left > 60 and keys < 5):
                            if kernel32_fault(self.shot(f'force-message-{keys + 1}')):
                                keys += 1
                                q.send_chord(self.qmp, 'ret', self.layout)
                        if tag == 'stop' and proc.poll() is None:
                            n += 1
                            name = f'{tag}-{n:02d}'
                            self.shot(name)
                            path = Path(self.shots) / (name + '.png')
                            digest = sha256(path.read_bytes()).hexdigest() if path.exists() else None
                            if digest and digest == last and time.monotonic() - left > 90:
                                return f'screen {name} {digest[:16]} stands'
                            last = digest
                    self.shot(f'{tag}-timeout')
                    return 'timeout'
            finally:
                q.stop_qemu(proc, self.qmp)

    args.layout = None
    os.environ['RDCU_QEMU_ACCEL'] = 'tcg'
    if args.guest in W95:
        if args.boot_floppy is None:
            raise SystemExit('--boot-floppy is required for the Windows 95 profiles')
        profile = dict(name=W95_NAMES[args.guest], family='9x', layout='qwerty',
                       hw=W95_HARDWARE, vga='VGA')
    else:
        profile = dict(run_e0.PROFILES[args.guest], audio_driver=None, signing_ignore=False)
    reading = DesktopReading(args, profile=profile)
    reading.restarts = {}
    reading.exits = {}
    folder = Path(reading.dir)
    error = None
    hashes = {}
    try:
        hashes = reading.prepare()
        reading.setup_boot()
        reading.boot('control')
        for tag in EXITS if args.stress else ():
            reading.exits[tag] = reading.leave(tag)
            reading.note(f'{tag}: {reading.exits[tag]}')
        reading.boot('reading')
    except Exception as exc:
        error = str(exc)
    result = {'guest': args.guest, 'error': error, 'package_sha256': hashes,
              'restarts': reading.restarts, 'checks': judge(folder, args.guest, reading.restarts)}
    if args.stress:
        result['exits'] = reading.exits
        result['checks'].update(judge_ports(folder, args.guest, reading.exits))
    if args.guest in W95:
        result['boot_floppy_sha256'] = BOOT95_SHA256
    data = json.dumps(result, indent=2) + '\n'
    (folder / 'result.json').write_text(data, encoding='ascii')
    print(data, end='')
    return int(error is not None or not all(result['checks'].values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('one')
    for name in ('base', 'package', 'shared', 'work', 'qemu'):
        one.add_argument('--' + name, type=Path, required=True)
    one.add_argument('--port', type=int, required=True)
    one.add_argument('--guest', choices=PROFILES, required=True)
    one.add_argument('--boot-floppy', type=Path)
    one.add_argument('--stress', action='store_true', help='with PORTS.EXE (port_stress.c), on 9x')
    saved = commands.add_parser('check')
    saved.add_argument('folder', type=Path)
    floppy = commands.add_parser('floppy', help='verify the 95 boot floppy and build the set-up copy in memory')
    floppy.add_argument('image', type=Path)
    args = parser.parse_args()
    if args.command == 'one':
        return run(args)
    if args.command == 'floppy':
        setup95_floppy(args.image.read_bytes())
        print('boot floppy ok')
        return 0
    result = json.loads((args.folder / 'result.json').read_text(encoding='ascii'))
    checks = judge(args.folder, result['guest'], result.get('restarts'))
    if 'PORTS.EXE' in result['package_sha256']:
        checks.update(judge_ports(args.folder, result['guest'], result.get('exits', {})))
    print(json.dumps(checks, indent=2))
    return int(result['error'] is not None or not all(checks.values()))


if __name__ == '__main__':
    sys.exit(main())
