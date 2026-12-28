# SPDX-License-Identifier: GPL-2.0-or-later
"""Read the 95 and 98-me SETUP.EXE in one guest: install, upgrade, power
cuts and removal (record 0033 section 11).

  run_setup9x.py one --guest G --base IMG --package DIR --shared DIR --work DIR
                     --qemu EXE --port N [--boot-floppy IMG] [--until BOOT]
  run_setup9x.py check DIR      judge a saved reading again

Every boot runs one batch from a read-only medium and sends its evidence on
COM1. The pad is QEMU's Synaptics model on the PS/2 port.
"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import sys
import time

HERE = Path(__file__).resolve().parent
for folder in (HERE, HERE.parent / 'rdchid-readings', HERE.parent / 'serial-readings'):
    if folder.is_dir():
        sys.path.insert(0, str(folder))
from judge import Capture, positions
from run_rdchid import serial_text, touch_path

GUESTS = ('98se', 'me', '95osr2', '95rtm')
W95 = ('95rtm', '95osr2')
FOLDER = {'95rtm': '95', '95osr2': '95', '98se': '98-me', 'me': '98-me'}
FILES = ('RDCHID.VXD', 'RDCMOU.DRV', 'RDCWHL.EXE')
CUT_EXIT = 0x10 << 1 | 1   # isa-debug-exit's status for the value written
DONE = 'done'   # the power goes when Setup has ended
EXTRA_QEMU = []   # more devices, for a reading built on this one
# The ports given to Windows 95 before its first start: none here.
PORTS95 = ['REGEDIT4\n\n']
# The same for Windows 98 SE, imported once at the rig's set-up.
PORTS98 = ['REGEDIT4\n\n']
# Boots that are not run again once their batch has begun.
ONCE = set()
# 'E0 WANT what' lines another reading answers: what(reading, q, tag, log).
WANTS = {}
# boot: (kit installed by it, where the power goes or None)
BOOTS = {
    'before': (None, None),
    'install': ('KIT1', None),
    'installed': (None, None),
    'upgrade': ('KIT2', None),
    'upgraded': (None, None),
    # The power goes as Setup copies its package, with the driver files
    # staged and queued in WININIT.INI, and just after they are in place.
    'cut-package': ('KIT1', (r'C:\RDCHID\RDCHSET.LCK', 'there', 400)),
    'after-package': ('KIT1', None),
    'cut-staged': ('KIT2', (r'%windir%\WININIT.INI', 'RDCWHL.~', 200)),
    'after-staged': ('KIT2', None),
    'cut-placed': ('KIT1', (r'%windir%\SYSTEM\RDCHID.~VX', 'gone', 0)),
    'after-placed': ('KIT1', None),
    'recovered': (None, None),
    # The power goes at the moment the driver is deleted, which is after the
    # registry must be on the disk; the second time as Setup's removal has
    # just said it is done.
    'cut-removing': ('REMOVE', (r'%windir%\SYSTEM\RDCHID.VXD', 'gone', 0)),
    'after-removing': ('REMOVE', None),
    'removed-once': (None, None),
    'again': ('KIT1', None),
    'repair': ('KIT1', None),   # the saved originals lost before it
    'cut-removed': ('REMOVE', DONE),
    'removed': (None, None),
}
REMOVED = ('removed-once', 'removed')
NODES = ('before', *REMOVED)   # boots that show the mouse as Device Manager does
CHECKED = {'installed': 1, 'upgraded': 2, 'recovered': 1}
MOUSE = r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Mouse'
VXD = r'HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\VxD\RDCHID'
RUNONCE = r'HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\RunOnce'


def left_files(listing):
    """Setup's files in a DIR listing, but for empty staged names (NAME.~XT): one
    deleted just before a power cut can be back (record 0033 section 6.2)."""
    rows = re.findall(r'^(RDC(?:HID|MOU|WHL)\S*) +(\S*) +([0-9,]+) ', listing, re.I | re.M)
    named = re.findall(r'^RDC(?:HID|MOU|WHL)', listing, re.I | re.M)
    return len(named) != len(rows) or any(size != '0' or not tail.startswith('~') for _, tail, size in rows)


# Windows 95's "Registry Problem" box, 640x480: its title and its button.
REGISTRY_BOX = (((180, 113, 290, 128), '2cf4d01f00a0aa52bb5c706d86721424673087c155237d18dde1e726d51c2727'),
                ((238, 338, 400, 353), 'f24480eb6eade32384baf767f5c7dc366e10b1a1cec81b3e0aadc1b4643a9ca9'))


def registry_box(screen):
    """Whether the screen shows that Windows 95 is about to put an older
    registry back."""
    if (screen.w, screen.h) != (640, 480):
        return False
    for (left, top, right, bottom), want in REGISTRY_BOX:
        part = bytes(v for y in range(top, bottom) for x in range(left, right) for v in screen.px(x, y))
        if sha256(part).hexdigest() != want:
            return False
    return True


def boot_mouse(ini):
    """The mouse.drv lines of SYSTEM.INI's [boot] section, and no other's."""
    found, inside = [], False
    for line in ini.lower().splitlines():
        line = line.strip()
        if line.startswith('['):
            inside = line == '[boot]'
        elif inside and re.match(r'mouse\.drv[ \t]*=', line):
            found.append(line)
    return found


def may_answer(repairs, name, start):
    """Whether this start's waiting screens may be answered by a key. The
    starts after Windows put an older registry back get none, and neither does
    the boot that reads what the removal run again left: a message about a file
    that is not there then holds the start until the reading fails."""
    if name.startswith('removed-once'):
        if 'after-removing' + name[len('removed-once'):] in repairs:
            return False
    # no other boot has a second outcome, so its screens are answered as ever
    return not name.startswith('after-removing') or name not in repairs or start <= repairs[name]


def folder_empty(boot, cut_at_end=False):
    """The removal ran from Setup's own folder, whose running SETUP.EXE goes
    at the restart; the folder itself goes by the RunOnce command after that.
    A power cut as Setup ended can lose that command and leave the folder,
    empty or with the lock file Setup had just deleted, empty."""
    names = boot.block('folder')
    lock = r'|RDCHSET\.LCK|RDCHID-THERE' if cut_at_end else ''
    return names is not None and all(re.fullmatch(r'\.{0,2}|(?:File|Path) not found|Invalid directory' + lock, line.strip(), re.I)
                                     for line in names.splitlines())


def batch(tag, guest):
    kit, cut = BOOTS[tag]
    body = []

    def send(label, path):
        body.append(f'call %XC%:\\E0SEND.BAT {label} {path}')

    def same(label, a, b):
        body.append(f'%RS% same {a} {b} >C:\\E0\\SAME.TXT')
        send(label, r'C:\E0\SAME.TXT')

    def export(label, key):
        path = r'C:\E0\KEY.REG'
        body.extend((f'if exist {path} del {path}', f'start /w regedit /e {path} "{key}"',
                     '%RS% delay 1500'))
        send(label, path)

    if tag == 'before':
        body.extend((r'copy %windir%\SYSTEM.INI C:\E0\SYSTEM.OLD >NUL',
                     r'copy %windir%\WIN.INI C:\E0\WIN.OLD >NUL'))
    else:
        # What the start before this one left, first of all.
        for name in FILES:
            for number in ('1', '2'):
                same(f'file-{name[3:6]}-{number}', rf'%windir%\SYSTEM\{name}',
                     rf'%XC%:\KIT{number}\{FOLDER[guest]}\{name}')
    send('system-ini', r'%windir%\SYSTEM.INI')
    send('wininit', r'%windir%\WININIT.INI')
    send('wininit-bak', r'%windir%\WININIT.BAK')
    send('record', r'C:\RDCHID\RDCH9X.REC')
    export('mouse', MOUSE)
    export('vxd', VXD)
    export('runonce', RUNONCE)
    if tag == 'removed-once':
        # every VxD's key: that Setup's is gone is read among the others
        export('vxd-keys', VXD.rpartition('\\')[0])
    if tag in NODES:
        for bus in ('BIOS', 'ACPI', 'ROOT'):
            export(f'enum-{bus.lower()}', rf'HKEY_LOCAL_MACHINE\Enum\{bus}')
    for label, folder in (('system-dir', r'%windir%\SYSTEM\RDC*.*'), ('inf-other', r'%windir%\INF\OTHER')):
        body.append(rf'dir {folder} >C:\E0\DIR.TXT')
        send(label, r'C:\E0\DIR.TXT')
    if tag in CHECKED or tag in REMOVED:
        body.append(r'dir /b "%windir%\Start Menu\Programs\StartUp" >C:\E0\DIR.TXT')
        send('startup', r'C:\E0\DIR.TXT')
    if not cut:
        path = r'C:\E0\EVENTS.LOG'
        for ext in ('RDY', 'BEG', 'END'):
            body.append(rf'if exist C:\E0\PROBE.{ext} del C:\E0\PROBE.{ext}')
        body.extend((rf'start %RS% probe {path} 0',
                     r'%RS% probe-wait C:\E0\PROBE.RDY', 'if errorlevel 1 goto fail', 'echo E0 WANT drag>COM1',
                     r'%RS% probe-wait C:\E0\PROBE.BEG', 'if errorlevel 1 goto fail', 'echo E0 PROBE-BEGIN drag>COM1',
                     r'%RS% probe-wait C:\E0\PROBE.END', 'if errorlevel 1 goto fail'))
        send('drag', path)
    if tag in CHECKED:
        body.extend((r'if exist C:\E0\REPORT.TXT del C:\E0\REPORT.TXT',
                     r'start /w C:\RDCHID\RDCHCF32.EXE /report C:\E0\REPORT.TXT'))
        send('report', r'C:\E0\REPORT.TXT')
    if tag in REMOVED:
        same('system-ini-back', r'%windir%\SYSTEM.INI', r'C:\E0\SYSTEM.OLD')
        same('win-ini-back', r'%windir%\WIN.INI', r'C:\E0\WIN.OLD')
        body.append(r'dir /a /b C:\RDCHID >C:\E0\DIR.TXT')
        body.append(r'if exist C:\RDCHID\NUL echo RDCHID-THERE>>C:\E0\DIR.TXT')
        send('folder', r'C:\E0\DIR.TXT')
    if tag in REMOVED:
        body.extend(('start rundll32.exe shell32.dll,Control_RunDLL sysdm.cpl,,1', '%RS% delay 20000',
                     'echo E0 WANT still>COM1', '%RS% delay 8000'))
    if tag == 'repair':
        for name in ('RDCHPS.SET', 'RDCHSMB.INI'):
            body.append(rf'if exist C:\RDCHID\{name} del C:\RDCHID\{name}')
    if kit:
        exe = (r'C:\RDCHID\SETUP.EXE /uninstall' if kit == 'REMOVE'
               else rf'%XC%:\{kit}\{FOLDER[guest]}\SETUP.EXE')
        command = rf'{exe} /yes /nopause /log C:\E0\SETUP.LOG'
        body.append(r'if exist C:\E0\SETUP.LOG del C:\E0\SETUP.LOG')
        if cut and cut != DONE:
            path, when, after = cut
            # What Windows' [rename] leaves there at the next start is this cut's.
            body.append(r'if exist %windir%\WININIT.BAK del %windir%\WININIT.BAK')
            body.extend(('echo E0 DONE cut-armed>COM1', f'start {command}', f'%RS% cut {path} {when} {after}',
                         'echo E0 DONE cut-missed>COM1', 'goto fail'))
        else:
            body.append(f'start /w {command}')
            codes = (6, 5, 4, 3, 2, 1)
            body.extend(f'if errorlevel {code} goto x{code}' for code in codes)
            body.extend(('echo E0 EXIT setup =0 >COM1', 'goto exited'))
            for code in codes:
                body.extend((f':x{code}', f'echo E0 EXIT setup ={code} >COM1', 'goto exited'))
            body.append(':exited')
            if cut == DONE:
                body.extend((r'%RS% cut %windir%\WIN.INI there 0', 'goto fail'))
            send('setup-log', r'C:\E0\SETUP.LOG')
            send('record-after', r'C:\RDCHID\RDCH9X.REC')
            send('wininit-after', r'%windir%\WININIT.INI')
    return '\n'.join(['@echo off', 'set XC=%1', r'set RS=%XC%:\RDCSTAGE.EXE', f'echo E0 BEGIN {tag}>COM1', *body,
                      f'echo E0 END {tag}>COM1', 'goto off', ':fail', f'echo E0 ERROR {tag}>COM1', ':off',
                      'echo E0 POWEROFF>COM1', 'start %RS% restart', ''])


def version_set(boot):
    """1 or 2 when the three files are one kit's, 0 when all are absent, else None."""
    words = {n: [(boot.block(f'file-{name[3:6]}-{n}') or '').strip() for name in FILES] for n in ('1', '2')}
    if words['1'] == ['absent'] * 3:
        return 0
    return next((int(n) for n in ('1', '2') if words[n] == ['same'] * 3), None)


def starts_a_vxd(boot):
    """A StaticVxD value in the key of Setup's VxD; names have no case."""
    return '"staticvxd"' in (boot.block('vxd') or '').lower()


def renamed_lines(lines):
    """The driver files that WININIT lines rename from their own staged copy,
    in the same folder."""
    return [name for name in FILES if re.search(
        rf'^([^=\r\n]*\\){re.escape(name)}=\1{re.escape(name[:7] + "~" + name[7:9])}[ \t\r]*$', lines, re.I | re.M)]


def mouse_loaders(boot):
    """The DevLoader of each mouse class key."""
    return re.findall(r'^"DevLoader"="([^"]*)"', boot.block('mouse') or '', re.M | re.I)


def mouse_nodes(boot):
    """(key, DeviceDesc, Class) of each Enum node with a mouse id."""
    found = []
    for bus in ('bios', 'acpi', 'root'):
        for part in re.split(r'^(?=\[)', boot.block(f'enum-{bus}') or '', flags=re.M):
            if re.match(r'\[[^\]]*\\\*(?:PNP0F|SYN)[^\\\]]*\\[^\\\]]*\]', part, re.I) and '"HardwareID"' in part:
                values = dict(re.findall(r'^"(DeviceDesc|Class)"="([^"]*)"', part, re.M))
                key = part.split(']', 1)[0][1:].upper()
                found.append((key, values.get('DeviceDesc', ''), values.get('Class', '')))
    return sorted(found)


def judge_setup(serials, played, exits, repaired=()):
    """repaired: the boots whose screen showed Windows putting an older registry
    back. Their starts after it were sent no key (may_answer)."""
    boots = {tag: Capture(serials.get(tag, ''), played=tuple(played.get(tag, ()))) for tag in BOOTS}
    checks = {}

    def check(name, ok, detail=''):
        checks[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': '' if ok else str(detail)}

    for tag, boot in boots.items():
        kit_run, cut = BOOTS[tag]
        if cut == DONE:
            code = boot.exit('setup')
            check(f'{tag}.setup', code in (0, 3), f'exit {code}')
            check(f'{tag}.power', code is not None and exits.get(tag) == CUT_EXIT
                  and not boot.has(f'E0 END {tag}'), exits.get(tag))
            continue
        if tag == 'cut-staged':
            # The set that the queued renames replace: only then does the new
            # set at the next start show that this Setup put it there.
            check(f'{tag}.old-set', version_set(boot) == 1, f'files of kit {version_set(boot)}')
        if cut:
            check(f'{tag}.power', boot.has('E0 DONE cut-armed') and exits.get(tag) == CUT_EXIT
                  and not boot.has('E0 DONE cut-missed') and not boot.has(f'E0 END {tag}'), exits.get(tag))
            continue
        check(f'{tag}.complete', boot.phase_completed(tag, '9x') and exits.get(tag) == 0, exits.get(tag))
        good, events = boot.events('drag')
        check(f'{tag}.pointer', good and len(set(positions(events))) > 5, len(events))
        ini = (boot.block('system-ini') or '').lower()
        ours = 'mouse.drv=rdcmou.drv' in ini
        kit = 0 if tag == 'before' else version_set(boot)
        if tag not in ('before', 'after-removing'):
            check(f'{tag}.driver-set', kit is not None, 'the three files are of no single kit')
        # Every start has the whole of Setup's binding or of Windows' own.
        served = 'RDCHID.VXD' in [name.upper() for name in mouse_loaders(boot)]
        # The removal stopped as it deleted them: files may stay, unnamed,
        # by the class key, the INI file and the start of a VxD.
        named = served or ours or starts_a_vxd(boot)
        # A key that is not there is said so; a transfer cut short is no answer.
        read = tag != 'after-removing' or boot.missing('vxd') or boot.block('vxd') is not None
        whole = not named if tag == 'after-removing' else served == ours == bool(kit)
        if tag == 'after-removing' and tag in repaired:
            # Windows' own older copy of the registry may name the driver that
            # the removal deleted; the INI file is Setup's to have handed back.
            # Then: a pointer (above), a start that needed no key (complete,
            # above), and the removal run again leaving no key or file of the
            # driver, which the boot after reads (a reading that stops before it
            # does not pass).
            was = (boots['before'].block('system-ini') or '').lower()
            whole = not ours and bool(boot_mouse(was)) and boot_mouse(ini) == boot_mouse(was)
            keys = (boots['removed-once'].block('vxd-keys') or '').lower()
            again = boots['removed-once']
            listing = again.block('system-dir')
            check(f'{tag}.repair-removed', again.phase_completed('removed-once', '9x') and again.missing('vxd')
                  and version_set(again) == 0 and folder_empty(again) and listing is not None
                  and '\\services\\vxd\\' in keys and '\\services\\vxd\\rdchid' not in keys
                  and not left_files(listing) and mouse_loaders(again)
                  and sorted(mouse_loaders(again)) == sorted(mouse_loaders(boots['before'])),
                  'the removal run again left a key or a file, or was not read')
        check(f'{tag}.binding', '[boot]' in ini and whole and read,
              f'files {kit} loader {served} mouse.drv {ours}')
        if kit_run:
            code = boot.exit('setup')
            check(f'{tag}.setup', code in (0, 3), f'exit {code}')
        if tag in CHECKED or tag in REMOVED:
            # The status program's Startup item: there once installed, gone
            # with the removal.
            listing = boot.block('startup')
            started = listing is not None and 'rdchmon.lnk' in listing.lower()
            check(f'{tag}.startup', listing is not None and started == (tag in CHECKED), listing)
        if tag in CHECKED:
            record = boot.block('record') or ''
            check(f'{tag}.kit', kit == CHECKED[tag], f'files of kit {kit}')
            check(f'{tag}.verified', re.search(r'^Phase=done$', record, re.M) and 'Pending=' not in record
                  and boot.block('runonce') is not None and 'RDCWinHid' not in boot.block('runonce'),
                  'the check after the restart did not end done')
            check(f'{tag}.report', 'Synaptics' in (boot.block('report') or ''), 'the pad is not in the report')
            check(f'{tag}.queue', (boot.missing('wininit') or boot.block('wininit') is not None)
                  and not re.search(r'RDC\w+\.', boot.block('wininit') or '', re.I), 'work still queued')
    after = {tag: version_set(boots[tag]) for tag in ('after-package', 'after-staged', 'after-placed')}
    # The old set before the switch, and one whole set from it on.
    check('cut-package.old-set', after['after-package'] == 2, after)
    # Windows' own [rename] finishes a queued set, whatever the cut left:
    # it ran the lines and kept them as WININIT.BAK.
    ran = boots['after-staged'].block('wininit-bak') or ''
    check('cut-staged.rename-ran', boots['after-staged'].missing('wininit')
          and renamed_lines(ran) == list(FILES), ran)
    check('cut-staged.new-set', after['after-staged'] == 2, after)
    check('cut-placed.new-set', after['after-placed'] == 1, after)
    for tag in REMOVED:
        removed = boots[tag]
        check(f'{tag}.files', version_set(removed) == 0 and folder_empty(removed, tag == 'removed')
              and removed.block('system-dir') is not None and not left_files(removed.block('system-dir')),
              'files left')
        check(f'{tag}.ini', all((removed.block(name) or '').strip() == 'same'
                                for name in ('system-ini-back', 'win-ini-back')), 'an INI file is not as before')
        check(f'{tag}.keys', mouse_loaders(removed) and sorted(mouse_loaders(removed)) == sorted(
            mouse_loaders(boots['before'])) and removed.missing('vxd'),
            'keys are not as before')
        nodes = mouse_nodes(removed)
        check(f'{tag}.device', nodes and all(name and kind.lower() == 'mouse' for _, name, kind in nodes)
              and nodes == mouse_nodes(boots['before']), nodes)
    return checks


def run(args):
    sys.path.insert(0, str(args.shared))
    import qemuguest as q
    import disk9x
    import run_e0
    from run_desktop_serial import (SETUP95_LIMIT, W95_HARDWARE, W95_NAMES, setup95_args, setup95_floppy,
                                    stage_setup95)

    class Reading(run_e0.Reading):
        def put(self, name, script):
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
            if args.guest not in W95:
                # The poller starts from the StartUp folder: a power cut can make
                # Windows put an older registry back, without a Run value of ours.
                go = 'C:\\WINDOWS\\STARTM~1\\PROGRAMS\\STARTUP\\E0GO.BAT'
                self.put('E0GO.BAT', '@echo off\nstart /m C:\\E0\\E0POLL.BAT\ncls\n')
                self.put('E0SETUP.REG', PORTS98[0] if args.guest == '98se' else 'REGEDIT4\n\n')
                script = (args.shared / 'guest/E0SETUP.BAT').read_text(encoding='ascii')
                line = 'regedit /s %1:\\E0SETUP.REG\n'
                if script.count(line) != 1:
                    raise RuntimeError('E0SETUP.BAT has no line to follow')
                keep = line if args.guest == '98se' else ''     # it imports PORTS98
                self.put('E0SETUP.BAT', script.replace(line, keep + f'copy %1:\\E0GO.BAT {go} >NUL\n'
                                                             f'if not exist {go} goto fail\n'))
            if args.guest in W95:
                stage_setup95(Path(self.medium))
                # The serial readings give Windows a COM1 of its own. This
                # evidence goes there from MS-DOS boxes, as the installer
                # readings of rdc-usb-windows send it, with no such port.
                self.put('E0COM1.REG', PORTS95[0])
                self.floppy = Path(self.dir) / 'setup-a.img'
                self.floppy.write_bytes(setup95_floppy(args.boot_floppy.read_bytes()))
            return hashes

        def qemu_args(self, tag):
            command = super().qemu_args(tag)
            # The cut ends QEMU without closing its image. Written through, the
            # disk then has every write the guest completed, and no other.
            disk = command.index('if=none,id=hd0,format=qcow2,file=' + self.disk)
            command[disk] += ',cache=writethrough'
            index = command.index('qemu-xhci,id=xh,p2=4,p3=0')
            del command[index - 1:index + 1]
            command += ['-device', 'synpad,id=tp,profile=nav50',
                        '-device', 'isa-debug-exit,iobase=0x501,iosize=0x01',
                        '-L', str(Path(args.qemu).parent / 'pc-bios'), *EXTRA_QEMU]
            if args.guest in W95 and tag == 'setup':
                command = setup95_args(command, self.floppy)
            return command

        def setup_boot(self):
            if args.guest not in W95:
                return super().setup_boot()
            proc = self.start('setup')
            serial = str(Path(self.dir) / 'serial-setup.log')
            try:
                started = time.monotonic()
                enter_at = started + 20
                while time.monotonic() - started < SETUP95_LIMIT:
                    lines = q.serial_lines(serial)
                    if any(line.startswith('E0 SETUP FAIL') for line in lines) or proc.poll() is not None:
                        break
                    if any(line.startswith('E0 SETUP OK 95') for line in lines):
                        time.sleep(3)
                        return
                    if time.monotonic() >= enter_at:
                        q.send_chord(self.qmp, 'ret', self.layout)
                        enter_at = time.monotonic() + 15
                    time.sleep(1)
                self.shot('setup-failed')
                raise RuntimeError('setup: the poller was not copied from MS-DOS')
            finally:
                q.stop_qemu(proc, self.qmp)

        def touch(self, frame):
            q.qmp(self.qmp, 'qom-set', {'path': '/machine/peripheral/tp', 'property': 'touch',
                                        'value': frame}, timeout=5)

        def drag(self, tag, serial):
            q.send_chord(self.qmp, 'f7', self.layout)
            deadline = time.monotonic() + 300
            while 'E0 PROBE-BEGIN drag' not in q.serial_lines(serial):
                if time.monotonic() >= deadline:
                    raise RuntimeError(f'{tag}: the probe did not begin')
                time.sleep(0.25)
            try:
                for frame, delay in touch_path('drag'):
                    self.touch(frame)
                    time.sleep(delay * (3 if args.guest in W95 else 1))
            finally:
                self.touch('')
            q.send_chord(self.qmp, 'f8', self.layout)
            self.played[tag] = ['drag']

        def read_disk(self, tag, name):
            """The disk as the cut left it, before anything starts from it."""
            raw = Path(self.dir) / 'cut.raw'
            folder = FOLDER[args.guest]
            kits = {kit: {name: Path(self.medium, kit, folder, name).read_bytes() for name in FILES}
                    for kit in ('KIT1', 'KIT2')}
            try:
                disk9x.convert(self.qimg, self.disk, raw)
                with raw.open('rb') as image:
                    lines = disk9x.read_cut(image, kits, Path(self.dir) / f'disk-{name}')
            except Exception as exc:
                lines = [f'not read: {exc}']
            finally:
                raw.unlink(missing_ok=True)
            self.disks[name] = lines
            for line in lines:
                self.note(f'{name}: disk: {line}')

        def repeat(self, tag, count):
            """The same cut count times, each from the same disk, and the starts after it."""
            after = list(BOOTS)[list(BOOTS).index(tag) + 1]
            follow = after_repeat(tag)
            keep = self.disk + '.keep'
            shutil.copyfile(self.disk, keep)
            for number in range(1, count + 1):
                shutil.copyfile(keep, self.disk)
                self.boot(tag, f'{tag}-{number}')
                fault = ''
                try:
                    for each in follow:
                        self.boot(each, f'{each}-{number}')
                except Exception as exc:
                    fault = str(exc)
                for each in (tag, *follow):
                    serial = Path(self.dir) / f'serial-{each}.log'
                    if not serial.is_file():
                        continue
                    if each != tag and f'E0 END {each}' not in serial.read_text(encoding='latin-1'):
                        fault = fault or 'Windows restarted without running the batch'
                    serial.replace(serial.with_name(f'serial-{each}-{number}.log'))
                self.nexts[f'{tag}-{number}'] = fault
            Path(keep).unlink()

        def boot(self, tag, name=None, starts=1):
            self.put('E0LEG.BAT', batch(tag, args.guest))
            proc = self.start(tag)
            serial = str(Path(self.dir) / f'serial-{tag}.log')
            deadline = time.monotonic() + (2400 if args.guest in W95 else 1200)
            began, seen, look_at, off_at, keys = False, 0, time.monotonic() + 60, None, 0
            looks = 0
            watcher = run_e0.screens.Watcher(self.qmp, self.layout, '9x', self.shots, self.note)
            watcher.prefix = tag + '-'
            try:
                while time.monotonic() < deadline:
                    lines = q.serial_lines(serial)
                    for line in lines[seen:]:
                        if line.startswith('E0 ') and 'LOG-' not in line:
                            self.note(f'{tag}: {line}')
                        began |= line == f'E0 BEGIN {tag}'
                        if line == 'E0 POWEROFF':
                            off_at = time.monotonic() + (900 if args.guest in W95 else 240)
                        if line == 'E0 WANT drag':
                            self.drag(tag, serial)
                        if line.startswith('E0 WANT ') and line[8:] in WANTS:
                            WANTS[line[8:]](self, q, tag, serial)
                        if line == 'E0 WANT still':
                            self.shot(f'{name or tag}-devices')
                    seen = len(lines)
                    code = proc.poll()
                    if code is not None:
                        self.exits[tag] = code
                        # Windows 98 and Me restart by themselves after they put an
                        # older registry back; the reading goes on with the next start.
                        if code == 0 and not BOOTS[tag][1] and starts < 4 and f'E0 END {tag}' not in q.serial_lines(serial) and not (tag in ONCE and began):
                            self.note(f'{tag}: Windows restarted itself, start {starts + 1}')
                            Path(serial).replace(Path(self.dir) / f'serial-{name or tag}-start{starts}.log')
                            return self.boot(tag, name, starts + 1)
                        if code != (CUT_EXIT if BOOTS[tag][1] else 0):
                            raise RuntimeError(f'{tag}: QEMU ended with {code}')
                        if BOOTS[tag][1]:
                            self.read_disk(tag, name or tag)
                        return
                    if off_at and time.monotonic() >= off_at:
                        self.shot(f'{name or tag}-not-off')
                        raise RuntimeError(f'{tag}: Windows did not restart after the batch')
                    if not began and time.monotonic() >= look_at:
                        # Only the New Hardware wizard and a text screen (a start that waits for a
                        # key, as before ScanDisk) are answered, each with its picture and a line in
                        # the log; any other box stays.
                        screen = self.shot(f'{name or tag}-wait')
                        if screen and args.guest in W95 and registry_box(screen):
                            self.shot(f'{name or tag}-registry-problem')
                            self.note(f'{tag}: Windows says Registry Problem')
                            self.repaired.setdefault(name or tag, starts)
                        if not may_answer(self.repaired, name or tag, starts):
                            look_at = time.monotonic() + 45
                            continue
                        if screen and (screen.w, screen.h) == (720, 400):   # 80 by 25 text
                            keys += 1
                            self.shot(f'{name or tag}-key-{keys}')
                            # S: ScanDisk's Skip Undo, whose Enter asks for a disk in drive A.
                            key = 'ret' if keys % 2 else 's'
                            self.note(f'{tag}: a text screen waits, key {key} sent ({keys})')
                            q.send_chord(self.qmp, key, self.layout)
                        else:
                            watcher.escape98()
                            looks += 1
                            if args.guest in W95 and looks % 3 == 0:
                                # Windows 95's own "Registry Problem" and the question to restart.
                                self.note(f'{tag}: a box that Escape does not close, Enter sent')
                                q.send_chord(self.qmp, 'ret', self.layout)
                        look_at = time.monotonic() + 45
                    time.sleep(0.25)
                self.shot(f'{name or tag}-timeout')
                raise RuntimeError(f'{tag}: timed out')
            finally:
                q.stop_qemu(proc, self.qmp)

    args.layout = None
    os.environ['RDCU_QEMU_ACCEL'] = 'tcg'
    if args.guest in W95:
        profile = dict(name=W95_NAMES[args.guest], family='9x', layout='qwerty', hw=W95_HARDWARE, vga='VGA')
    else:
        profile = dict(run_e0.PROFILES[args.guest], audio_driver=None, signing_ignore=False)
    reading = Reading(args, profile=profile)
    reading.played, reading.exits, reading.disks, reading.nexts = {}, {}, {}, {}
    reading.repaired = {}
    error, hashes = None, {}
    try:
        hashes = reading.prepare()
        reading.setup_boot()
        for tag in BOOTS:
            if tag == args.repeat:
                reading.repeat(tag, args.times)
                break
            reading.boot(tag)
            if tag == args.until:
                break
    except Exception as exc:
        error = str(exc)
    return finish(Path(reading.dir), {'guest': args.guest, 'base': args.base.name, 'until': args.until, 'error': error,
                                      'package_sha256': hashes, 'played': reading.played, 'exits': reading.exits,
                                      'repeat': args.repeat, 'disks': reading.disks, 'nexts': reading.nexts,
                                      'repaired': sorted(reading.repaired)})


def after_repeat(tag):
    """The boots that follow each of a repeated cut: the next one, and after a
    cut removal also the one that reads what the removal run again left."""
    tags = list(BOOTS)
    first = tags.index(tag) + 1
    return tags[first:first + (2 if tag == 'cut-removing' else 1)]


def queued_files(lines):
    """1 when WININIT.INI holds lines, not only the blanks of a deleted one."""
    return any(line.startswith('WINDOWS/WININIT.INI: ') and 'only blanks' not in line and ': 0 bytes' not in line
               for line in lines)


def disk_fault(lines, removing=False, renamed=()):
    """What a cut left on the disk that no start of Windows can finish, or None:
    a file whose clusters do not match its size, or a driver file that is of
    neither kit and has no whole staged copy to replace it. A deleted
    WININIT.INI that is back is blank and queues nothing. A removal empties a
    driver file before it deletes it. `renamed` names the driver files that the
    next start is known to have replaced from their staged copies: one of those
    may have been caught over a free cluster as it was written."""
    if not lines or any(line.startswith('not read') for line in lines):
        return 'the disk was not read'
    files = {line.split(': ')[0].rpartition('/')[2]: line for line in lines if '/' in line.split(': ')[0]}
    if not files:
        return 'no file was read from the disk'
    queued = queued_files(lines)
    for name, line in files.items():
        if name == 'WININIT.INI' and 'only blanks' in line:
            continue
        replaced = (name in renamed and queued and ': whole' in files.get(name[:7] + '~' + name[7:9], '')
                    and not re.search(r'leaves the volume|goes round|end mark', line))
        if re.search(r'free cluster|leaves the volume|goes round|end mark', line) and not replaced:
            return line
        # A size with no cluster, or with too few (disk9x), is a broken entry,
        # also when the next start would replace the file.
        if re.search(r'(: |; )[1-9][0-9]* bytes, date .*; (0 clusters|too few clusters)', line):
            return line
    for name in FILES:
        staged = files.get(name[:7] + '~' + name[7:9], '')
        if removing and ': 0 bytes' in files.get(name, ''):
            continue
        if name in files and ': whole' not in files[name] and not (': whole' in staged and queued):
            return files[name]
    return None


def renamed_at_next_start(folder, checks):
    """The driver files whose own rename line Windows ran at the start after the
    cut with the files staged, which then had one whole kit."""
    log = folder / 'serial-after-staged.log'
    if checks.get('after-staged.driver-set', {}).get('status') != 'PASS' or not log.is_file():
        return ()
    ran = Capture(serial_text(log.read_bytes())).block('wininit-bak') or ''
    return renamed_lines(ran)


def not_run(checks, started):
    """The checks of boots that never started are no failures of Setup."""
    needs = {'cut-package.old-set': 'after-package', 'cut-staged.rename-ran': 'after-staged',
             'cut-staged.new-set': 'after-staged',
             'cut-placed.new-set': 'after-placed'}
    for name, row in checks.items():
        if needs.get(name, name.split('.')[0]) not in started:
            row.update(status='NOT RUN', detail='')
    return checks


def finish(folder, result, save=True):
    serials = {tag: serial_text((folder / f'serial-{tag}.log').read_bytes())
               for tag in BOOTS if (folder / f'serial-{tag}.log').is_file()}
    repaired = result.get('repaired', [])
    result['checks'] = not_run(judge_setup(serials, result['played'], result['exits'], repaired), serials)
    for name, lines in result.get('disks', {}).items():
        fault = disk_fault(lines, re.sub(r'-[0-9]+$', '', name) == 'cut-removing',
                           renamed_at_next_start(folder, result['checks']) if name == 'cut-staged' else ())
        result['checks'][f'{name}.disk'] = {'status': 'FAIL' if fault else 'PASS', 'detail': fault or ''}
    # Every cut that a serial log shows has its disk read.
    for tag in serials:
        if BOOTS[tag][1] and tag not in result.get('disks', {}):
            result['checks'][f'{tag}.disk'] = {'status': 'FAIL', 'detail': 'no reading of the disk'}
    for name, fault in result.get('nexts', {}).items():
        result['checks'][f'{name}.next-start'] = {'status': 'FAIL' if fault else 'PASS', 'detail': fault}
        # The starts after a repeated cut are judged as those boots of a full
        # reading, against the guest as it was before the first install.
        tag, number = name.rsplit('-', 1)
        for each in (tag, *after_repeat(tag)):
            log = folder / f'serial-{each}-{number}.log'
            text = serial_text(log.read_bytes()) if log.is_file() else ''
            seen = {'before': serials.get('before', ''), each: text}
            # a repeated cut's starts are named with its number
            if each == 'after-removing':
                log = folder / f'serial-removed-once-{number}.log'
                seen['removed-once'] = serial_text(log.read_bytes()) if log.is_file() else ''
            rows = judge_setup(seen, result['played'], result['exits'],
                               [each] if f'{each}-{number}' in repaired else [])
            for check, row in rows.items():
                # Of the cut's own boot: how Setup and the power ended.
                if check.startswith(f'{each}.') and (each != tag or check.split('.')[1] in ('setup', 'power')
                                                  or check == 'cut-staged.old-set'):
                    result['checks'][f'{each}-{number}.{check.split(".", 1)[1]}'] = row
            if each == 'after-staged':
                # Windows ran the queued renames, unless the cut came after
                # Setup had placed the files and nothing was queued.
                row = rows['cut-staged.rename-ran']
                disk = result.get('disks', {}).get(name)
                if disk and not queued_files(disk) and not disk_fault(disk):
                    row = {'status': 'PASS', 'detail': 'the cut came after Setup had placed the files'}
                result['checks'][f'{name}.rename-ran'] = row
            kit = {'after-package': 2, 'after-staged': 2, 'after-placed': 1}.get(each)
            if kit:
                found = version_set(Capture(text))
                result['checks'][f'{each}-{number}.kit'] = {'status': 'PASS' if found == kit else 'FAIL',
                                                          'detail': '' if found == kit else f'files of kit {found}'}
    cut = result.get('disks', {}).get('cut-staged')
    if cut and 'cut-staged.rename-ran' in result['checks'] and not queued_files(cut) and not disk_fault(cut):
        result['checks']['cut-staged.rename-ran'] = {'status': 'PASS', 'detail': 'the cut came after Setup had placed the files'}
    # A short reading (--until) is judged by the boots it was asked for.
    tags = list(BOOTS)
    asked = tags[:tags.index(result.get('until') or tags[-1]) + 1]
    if result.get('repeat'):   # its own serial logs, one for each time
        asked = tags[:tags.index(result['repeat'])]
    missing = [tag for tag in asked if tag not in serials]
    bad = missing + [name for name, row in result['checks'].items() if row['status'] not in ('PASS', 'NOT RUN')]
    result['verdict'] = 'FAIL' if bad or result['error'] else 'PASS'
    if save:
        (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
    for name, row in result['checks'].items():
        if row['status'] != 'NOT RUN':
            print(row['status'], name, row['detail'])
    print('not run:', ' '.join(tag for tag in BOOTS if tag not in serials) or 'none')
    print('error', result['error'])
    print('VERDICT', result['verdict'])
    return int(result['verdict'] != 'PASS')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('one', allow_abbrev=False)
    for name in ('base', 'package', 'shared', 'work', 'qemu'):
        one.add_argument('--' + name, type=Path, required=True)
    one.add_argument('--port', type=int, required=True)
    one.add_argument('--guest', choices=GUESTS, required=True)
    one.add_argument('--boot-floppy', type=Path)
    one.add_argument('--until', choices=list(BOOTS))
    one.add_argument('--repeat', choices=[tag for tag, (_, cut) in BOOTS.items() if cut])
    one.add_argument('--times', type=int, default=6)
    saved = commands.add_parser('check')
    saved.add_argument('folder', type=Path)
    args = parser.parse_args()
    if args.command == 'check':
        return finish(args.folder, json.loads((args.folder / 'result.json').read_text(encoding='ascii')), save=False)
    if args.guest in W95 and not args.boot_floppy:
        parser.error('--boot-floppy is required for Windows 95')
    return run(args)


if __name__ == '__main__':
    sys.exit(main())
