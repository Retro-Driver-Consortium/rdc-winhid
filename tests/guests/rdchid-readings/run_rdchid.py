# SPDX-License-Identifier: GPL-2.0-or-later
"""Run one RDCHID reading on a new overlay or judge a saved COM1 capture."""

import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from zlib import crc32, decompressobj, error as ZlibError

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from judge import (Capture, PROBE_KEY_SEQUENCE, SETTINGS_CANARY, VXD_REG_KEY,
                   judge, serial_markers)

LEGS = ('ptr-98se', 'ptr-me', 'ptr-95', 'ptr-98fe', 'levels-98se', 'levels-me',
        'noirq-98se', 'noirq-me', 'noirq-95', 'coex-98se',
        'cf32-98se', 'cf32-xp', 'cf32-nt4', 'smbxp')
SMB_PACKAGE_MANIFEST = 'package-sha256.json'
SMB_PACKAGE = ('rdcsmb.sys', 'RDCSMB.INF', 'RDCSMOU.INF', 'TDEVINST.EXE', 'E0CM.EXE', 'RDCSTAGE.EXE')
SMB_QEMU_SHA = 'e65aa65aa36567292e97846f45bf0d9137192c36e785ba987e898c4540027c15'
PKG = ('RDCSTAGE.EXE', 'RDCHCF32.EXE')
DRIVER = ('RDCHID.VXD', 'RDCMOU.DRV', 'RDCWHL.EXE')
PLATFORM = ('PLAT.VXD', 'WIN4G.VXD', 'PLATDEV.INF')
STALL_GUESTS = ('98fe', '98se', 'me')
SHUTDOWN_9X = 'rundll32.exe shell32.dll,SHExitWindowsEx'
RESTART_FE = SHUTDOWN_9X + ' 6'
SETUP_OFF_9X = r'C:\E0\E0OFF.BAT'
NT4_PROFILE = {
    'family': 'nt4', 'layout': 'qwerty', 'vga': 'VGA', 'host_poweroff': True,
    'hw': ['-machine', 'pc', '-cpu', 'pentium', '-m', '128', '-rtc', 'base=localtime'],
}
WINHID_KEY = r'HKEY_LOCAL_MACHINE\Software\RDC\WinHid'
SHOTS = 'screens'  # the folder name run_e0 gives a run's pictures


def screenshot_digest(path):
    digest = sha256()
    try:
        with path.open('rb') as stream:
            header = stream.read(33)
            if len(header) != 33 or header[:16] != b'\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR':
                return None
            width, height = struct.unpack('>II', header[16:24])
            # The rig writes unfiltered RGB scan lines, including for old captures.
            if not (640 <= width <= 4096 and 480 <= height <= 4096
                    and header[24:29] == b'\x08\x02\x00\x00\x00'):
                return None
            stride = width * 3 + 1
            raw_size = stride * height
            if crc32(header[12:29]) != int.from_bytes(header[29:], 'big'):
                return None

            # Hash the same bytes that pass the PNG checks.
            digest.update(header)
            compressed = bytearray()
            data_ended = False
            while len(chunk := stream.read(8)) == 8:
                digest.update(chunk)
                size, kind = struct.unpack('>I4s', chunk)
                if size >= 2**31 or not kind.isalpha() or not kind[2:3].isupper():
                    return None
                if kind == b'IDAT':
                    if data_ended or len(compressed) + size > raw_size + 65536:
                        return None
                else:
                    if (kind == b'IEND' and size) or (kind != b'IEND' and kind[0:1].isupper()):
                        return None
                    data_ended |= bool(compressed)
                checksum = crc32(kind)
                while size:
                    data = stream.read(min(size, 65536))
                    if not data:
                        return None
                    size -= len(data)
                    checksum = crc32(data, checksum)
                    digest.update(data)
                    if kind == b'IDAT':
                        compressed.extend(data)
                check = stream.read(4)
                if check != checksum.to_bytes(4, 'big'):
                    return None
                digest.update(check)
                if kind == b'IEND':
                    if not compressed or stream.read(1):
                        return None
                    decoder = decompressobj()
                    raw = decoder.decompress(compressed, raw_size + 1)
                    if (len(raw) != raw_size or not decoder.eof or decoder.unused_data
                            or any(raw[::stride])):
                        return None
                    flat_row = raw[1:4] * width
                    if any(raw[pos + 1:pos + stride] != flat_row for pos in range(0, raw_size, stride)):
                        return digest.hexdigest()
                    return None
    except (OSError, ZlibError):
        return None
    return None


def package_names(family, guest):
    if family == 'smb':
        return SMB_PACKAGE
    return PKG + (DRIVER if guest not in ('xp', 'nt4') else ()) + (PLATFORM if family == 'coex' else ())


def phase_plan(family, guest):
    def phase(*tags):
        return ('stage', *tags)

    if family == 'smb':
        return ('install', 'override', 'discover', 'after')
    if family == 'ptr':
        return phase('read')
    if family == 'levels':
        return phase('level0', 'level1', 'level2')
    if family == 'noirq':
        return phase('refuse', 'restart', 'poll')
    if family == 'coex':
        return phase('platform', 'switches')
    return ('identity', 'config') if guest in ('xp', 'nt4') else phase('identity', 'config')


def stage_settings(family, tag):
    level = int(tag[-1]) if tag.startswith('level') else int(family != 'levels')
    poll = int(tag == 'poll')
    coex = 2 if tag == 'switches' else int(family == 'coex')
    return f'{level} {poll} {coex}'


def make_phase(tag, family, guest):
    if family == 'smb':
        return (HERE / 'SMBXP.CMD').read_text(encoding='ascii').replace('@PHASE@', tag)
    nt = guest in ('xp', 'nt4')
    body = []

    def say(line):
        body.append(f'echo E0 {line}>COM1')

    def send(label, file):
        body.append(f'call %XC%:\\E0SEND.BAT {label} {file}')

    def helper(command, label, filename):
        body.extend((f'%RS% {command} >C:\\E0\\{filename}', 'if errorlevel 1 goto fail'))
        send(label, f'C:\\E0\\{filename}')

    def cf(label, switch, path='', send_as=None):
        if send_as:
            body.append(f'if exist {path} del {path}')
        body.append(f'call %XC%:\\RDEXEC.BAT {label} /{switch} {path}'.rstrip())
        if send_as:
            send(send_as, path)

    def exports():
        for label, key, name in (('vxd-reg', VXD_REG_KEY, 'VXD.REG'), ('winhid-reg', WINHID_KEY, 'HID.REG')):
            path = 'C:\\E0\\' + name
            body.extend((f'if exist {path} del {path}', f'start /w regedit /e {path} "{key}"',
                         '%RS% delay 1200'))
            send(label, path)

    def probe(name):
        path = r'C:\E0\EVENTS.LOG'
        ready, began, done = (r'C:\E0\PROBE.' + ext for ext in ('RDY', 'BEG', 'END'))
        for marker in (ready, began, done):
            body.extend((f'if exist {marker} del {marker}', f'if exist {marker} goto fail'))
        legacy = int(guest == '95' and name.startswith('scroll-'))
        body.extend((f'start %RS% probe {path} {legacy}', f'%RS% probe-wait {ready}',
                     'if errorlevel 1 goto fail'))
        say('WANT ' + name)
        body.extend((f'%RS% probe-wait {began}', 'if errorlevel 1 goto fail'))
        say('PROBE-BEGIN ' + name)
        body.extend((f'%RS% probe-wait {done}', 'if errorlevel 1 goto fail'))
        send(name, path)
        if name == 'keys':
            say('DONE keys')

    if tag == 'stage':
        body.extend((r'copy /y %XC%:\PKG\RDCHCF32.EXE C:\RDCRIG\RDCHCF32.EXE >NUL',
                     'if errorlevel 1 goto fail'))
        for name in DRIVER:
            body.extend((f'copy /y %XC%:\\PKG\\{name} %windir%\\SYSTEM\\{name} >NUL',
                         'if errorlevel 1 goto fail'))
        if family == 'coex':
            for name in PLATFORM:
                body.extend((f'copy /y %XC%:\\PKG\\{name} %windir%\\INF\\{name} >NUL',
                             'if errorlevel 1 goto fail'))
            for name in PLATFORM[:2]:
                body.extend((f'copy /y %XC%:\\PKG\\{name} %windir%\\SYSTEM\\{name} >NUL',
                             'if errorlevel 1 goto fail'))
        helper(f'stage {stage_settings(family, tag)}', 'stage', 'STAGE.TXT')
        say('CHECK stage PASS')
    elif tag == 'identity':
        if nt:
            body.extend((r'copy %XC%:\PKG\RDCHCF32.EXE C:\RDCRIG\RDCHCF32.EXE >NUL',
                         'if errorlevel 1 goto fail'))
        body.extend((f'%RS% identity {"nt" if nt else "9x"}', 'if errorlevel 1 goto fail'))
        say('CHECK identity PASS')
    else:
        if not nt:
            helper(f'status {stage_settings(family, tag)}', 'binding', 'BIND.TXT')
            say('CHECK binding PASS')
        if tag == 'config':
            if guest == '98se':
                name, value = SETTINGS_CANARY
                body.extend((f'%RS% seed-settings {name} {value}', 'if errorlevel 1 goto fail'))
            helper('who', 'identity', 'WHO.TXT')
            body.extend((r'%RS% privacy C:\RDCRIG\RDCHSETUP.LOG', 'if errorlevel 1 goto fail'))
        if tag == 'read':
            for name in ('drag', 'tap', 'scroll-down', 'scroll-up'):
                probe(name)
        elif tag.startswith('level') or tag == 'poll':
            probe('keys')
            if tag == 'poll':
                probe('tap')
        elif tag in ('refuse', 'switches'):
            probe('drag')

        cf('log', 'log', r'C:\E0\LOG.TXT', 'log')
        cf('report', 'report', r'C:\E0\REPORT.TXT', 'report')
        cf('settings', 'settings', r'C:\E0\SET.TXT', 'settings')
        if not nt:
            exports()
        if tag == 'config':
            if not nt:
                # An output path in a missing directory returns 2 without opening a dialog.
                body.append(r'if exist C:\RDCRIG\STARTERR\NUL goto fail')
                cf('start-exit', 'log', r'C:\RDCRIG\STARTERR\BAD.TXT')
            body.extend((r'md C:\RDCRIG\SNAPS', '%RS% wait-minute', 'if errorlevel 1 goto fail'))
            cf('snap1', 'snapshot', r'C:\RDCRIG\SNAPS')
            body.extend((r'%RS% copy-snaps C:\RDCRIG\SNAPS C:\RDCRIG\SNAP1', 'if errorlevel 1 goto fail'))
            cf('snap2', 'snapshot', r'C:\RDCRIG\SNAPS')
            # Transfer after both saves so COM1 cannot consume the minute.
            body.extend((r'%RS% bundle C:\RDCRIG\SNAP1 snap1>COM1', 'if errorlevel 1 goto fail',
                         r'%RS% bundle C:\RDCRIG\SNAPS snap2>COM1', 'if errorlevel 1 goto fail'))
            cf('quick', 'quicksave')
            # Quick save always uses Reports beside this executable.
            body.extend(('%RS% move-quick>COM1', 'if errorlevel 1 goto fail',
                         r'%RS% bundle C:\RDCRIG\CLIQUICK quick>COM1'))
            say('WANT window')
            body.append('%RS% window-watch>COM1')
            send('ui-report', r'C:\RDCRIG\UIREPORT.TXT')
            body.append(f'%RS% ui-snapshot {"nt" if nt else guest}>COM1')
            body.append(r'if not exist C:\RDCRIG\Reports\NUL echo E0 LOG-MISSING ui-quick Reports>COM1')
            body.append(r'%RS% bundle C:\RDCRIG\Reports ui-quick>COM1')
        next_tag = {'level0': 'level1', 'level1': 'level2', 'restart': 'poll',
                    'platform': 'switches'}.get(tag)
        if next_tag:
            helper(f'configure {stage_settings(family, next_tag)}', 'next-settings', 'NEXT.TXT')

    if guest == '95':
        say('NATIVE95 shutdown')
        power = 'start /m RUNDLL.EXE USER.EXE,ExitWindows\nexit'
    elif guest == 'nt4':
        power = '%XC%:\\RDCOFF.EXE off'
    elif guest == 'xp':
        power = 'shutdown -s -f -t 0'
    elif guest == '98fe':
        power = RESTART_FE
    else:
        power = SHUTDOWN_9X + ' 5'
    return ((HERE / 'RDLEG.BAT').read_text(encoding='ascii').replace('@TAG@', tag)
            .replace('@BODY@', '\n'.join(body)).replace('@POWER@', power))


def touch_path(name):
    """Frames in per mille of the active pad (model's qom-set touch property)."""
    if name == 'tap':
        return [('480:480', 0.075), ('', 0.35)]
    if name in ('drag', 'keys'):
        return [(f'{270 + i * 23}:{340 + i * 7}', 0.055) for i in range(20)] + [('', 0.3)]
    if name in ('scroll-down', 'scroll-up'):
        ys = list(range(220, 801, 25))
        if name == 'scroll-up':
            ys.reverse()
        return [(f'370:{y} f=2 second=600:{y}', 0.055) for y in ys] + [('', 0.3)]
    raise ValueError(f'Unknown touch sequence {name}')


def nt4_logon(name, press, type_text, booted, sleep):
    """Log on as run_i2c.py does, but send nothing more once the batch runs: a short batch
    switches the guest off within the fixed wait, and a later key would reach a closed port."""
    def started():
        for _ in range(30):
            if booted():
                return True
            sleep(1)
        return booted()

    press('ctrl-alt-delete')
    sleep(3)
    for chord in ('alt-u', 'home', 'shift-end'):
        press(chord)
    type_text(name)
    press('ret')
    if not started():
        press('ret')
        started()


class PoweroffStall(RuntimeError):
    pass


def smbxp_restart_match(screen, template):
    if screen is None:
        return False

    def row(image, x, y, width):
        start = (y * image.w + x) * 3
        return image.rgb[start:start + width * 3]

    # Match the active caption, restart question and Yes label. Skip the
    # body text where the pointer rests and the button's focus outline.
    patches = ((6, 10, 148, 14), (64, 79, 218, 16), (265, 115, 23, 12))
    anchor = row(template, 6, 16, 148)
    offset = screen.rgb.find(anchor)
    while offset >= 0:
        y, column = divmod(offset, screen.w * 3)
        left, top = column // 3 - 6, y - 16
        if (column % 3 == 0 and left >= 0 and top >= 0
                and left + template.w <= screen.w and top + template.h <= screen.h
                and all(row(screen, left + x, top + line, width) == row(template, x, line, width)
                        for x, y, width, height in patches for line in range(y, y + height))):
            return True
        offset = screen.rgb.find(anchor, offset + 1)
    return False


def runner(args):
    early = args.guest in ('95', '98fe')
    nt4 = args.guest == 'nt4'
    nt = nt4 or args.guest == 'xp'
    fe = args.guest == '98fe'
    smb = getattr(args, 'family', None) == 'smb'
    shared = HERE / 'rig' / 'guests'
    early_shared = HERE / 'rig95'
    sys.path.insert(0, str(early_shared / 'guests' if early else shared))
    if early:
        sys.path.insert(0, str(early_shared))
        import plat9x_rig as plat
        run_e0, q = plat.run_e0, plat.q
        base_class = plat.Plat
        if fe:
            run_e0.PROFILES['98fe'] = dict(run_e0.PROFILES['98se'], hw=plat.FE_HARDWARE, host_poweroff=True)
    else:
        import qemuguest as q
        import run_e0
        base_class = run_e0.Reading

    if smb:
        screens = run_e0.screens

        class SmbWatcher(screens.ModalWatcher):
            def restart_visible(self, screen):
                return smbxp_restart_match(screen, self.restart_template)

            def accept_restart(self, screen):
                if self.restart_visible(screen) and self.restart_visible(again := self.capture()):
                    self.answer(again, 'smbxp-restart-yes', 'alt-y')
                    return True
                return False

            def cancel_wizard(self, screen):
                kinds = ('xp-fnh', 'xp-fnh-no-driver')
                if any(screens.window_match(screen, kind) is not None for kind in kinds):
                    again = self.capture()
                    if any(screens.window_match(again, kind) is not None for kind in kinds):
                        self.answer(again, 'fnh-cancel', 'esc')
                        return True
                return False

    class Reading(base_class):
        def __init__(self):
            if early:
                super().__init__(args)
                self.reset_traces = ()
            else:
                profile = NT4_PROFILE if nt4 else dict(run_e0.PROFILES[args.guest], signing_ignore=smb)
                super().__init__(args, profile=profile)
            self.disk = str(Path(self.dir, 'disk.qcow2'))
            self.medium = str(Path(self.dir, 'medium'))
            self.observations = {}
            self.poweroff_stall = []
            self.error = None
            self.rig_fault = False
            self.hashes = {}
            self.staged_hashes = None
            self.serial = None
            self.identity_set = False
            if smb:
                self.restart_template = q.read_rig_png(HERE / 'screen-templates' / 'smbxp-restart.png')

        def put_batch(self, name, script):
            data = script.replace('\r\n', '\n').encode('ascii')
            if fe:
                data = plat.fe_e9x(data)
            Path(self.medium, name).write_bytes(data.replace(b'\n', b'\r\n'))

        def prepare(self):
            names = package_names(args.family, args.guest)
            for source in (args.base, *(args.package / name for name in names)):
                if not source.is_file():
                    raise FileNotFoundError(f'missing preparation input: {source}')
                with source.open('rb'):
                    pass

            Path(self.shots).mkdir()
            package = Path(self.medium, 'PKG')
            package.mkdir(parents=True)
            for name in names:
                dest = package / name
                shutil.copyfile(args.package / name, dest)
                self.hashes[name] = q.sha256_file(dest)
                self.note(f'{name} sha256 {self.hashes[name]}')
            if args.family == 'smb':
                manifest = args.package.parent / SMB_PACKAGE_MANIFEST
                self.staged_hashes = json.loads(manifest.read_text(encoding='ascii'))
                if not smb_hashes_match(self.hashes, self.staged_hashes):
                    raise ValueError('SMBus package SHA-256 differs from the staged manifest')
            base_format = q.image_format(self.qimg, args.base)
            q.new_overlay(self.qimg, args.base, base_format, self.disk)
            guest_files = (early_shared / 'guests' if early else shared) / 'guest'
            if nt4:
                for name in ('E0SETUP4.CMD', 'E0POLL4.CMD', 'E0SETNT4.REG', 'RDCOFF.EXE'):
                    shutil.copyfile(HERE / 'nt4' / name, Path(self.medium, name))
            elif nt:
                for name in ('E0SETUP.CMD', 'E0POLL.CMD', 'E0RUN.VBS'):
                    shutil.copyfile(guest_files / name, Path(self.medium, name))
            else:
                setup = (guest_files / 'E0SETUP.BAT').read_text(encoding='ascii')
                if fe:
                    setup = setup.replace(r'if not exist C:\E0\NUL',
                                          'copy %1:\\RDE9X.COM %windir%\\RDE9X.COM >NUL\n'
                                          r'if not exist C:\E0\NUL', 1)
                    shutil.copyfile(early_shared / 'RDE9X.COM', Path(self.medium, 'RDE9X.COM'))
                if args.guest in ('98se', 'me'):
                    # Use the poller's disk directory so Run does not need the medium letter.
                    ok = 'echo E0 SETUP OK 9x>COM1'
                    if ok not in setup:
                        raise RuntimeError('E0SETUP.BAT has no 9x setup confirmation')
                    setup = setup.replace(ok, f'copy %1:\\E0OFF.BAT {SETUP_OFF_9X} >NUL\n'
                                          'if errorlevel 1 goto fail\n' + ok, 1)
                    self.put_batch('E0OFF.BAT', '@echo off\necho E0 END setup>COM1\n'
                                   'echo E0 POWEROFF>COM1\n' + SHUTDOWN_9X + ' 5\n')
                self.put_batch('E0SETUP.BAT', setup)
                self.put_batch('E0POLL.BAT', (guest_files / 'E0POLL.BAT').read_text(encoding='ascii'))
                shutil.copyfile(guest_files / 'E0SETUP.REG', Path(self.medium, 'E0SETUP.REG'))
            self.put_batch('E0SEND.BAT', (guest_files / 'E0SEND.BAT').read_text(encoding='ascii'))
            # NT 4.0 START /WAIT loses the child's exit code.
            launch = '%RS% run' if nt4 else 'start /w'
            self.put_batch('RDEXEC.BAT', (HERE / 'RDEXEC.BAT').read_text(encoding='ascii')
                           .replace('@LAUNCH@', launch))

        def qemu_args(self, tag):
            argv = super().qemu_args(tag)
            if fe and ('-action' not in argv or argv[argv.index('-action') + 1] != 'reboot=shutdown'):
                raise RuntimeError('the 98 FE profile requires -action reboot=shutdown')
            argv[argv.index('-name') + 1] = 'rdchid-' + args.leg
            index = next(i for i, arg in enumerate(argv) if arg.startswith('if=none,id=md0,'))
            options, file_option = argv[index].split(',file=', 1)
            options = [option for option in options.split(',') if not option.startswith('snapshot=')]
            argv[index] = ','.join(options + ['snapshot=on', 'file=' + file_option])
            if not early:
                xhci = argv.index('qemu-xhci,id=xh,p2=4,p3=0')
                del argv[xhci - 1:xhci + 1]
            if smb:
                argv[argv.index('-machine') + 1] = 'q35'
                # A guest reset must not satisfy the shutdown check.
                if tag != 'settle':
                    argv[argv.index('reboot=shutdown')] = 'reboot=reset'
                # q35's AHCI cannot boot this XP base. QEMU needs the
                # PIIX3 controller realised before its IDE children.
                ide = next(i for i, value in enumerate(argv) if value.startswith('ide-hd,'))
                argv[ide - 1:ide - 1] = ['-device', 'piix3-ide,id=xpide']
                for i, value in enumerate(argv):
                    if value.startswith('ide-hd,'):
                        argv[i] = value.replace('bus=ide.0', 'bus=xpide.0')
                        if value.startswith('ide-hd,drive=hd0,'):
                            # q35 does not put this add-on controller's translation in CMOS.
                            # Give SeaBIOS the logical geometry of the XP base on pc.
                            argv[i] += ',lcyls=1024,lheads=255,lsecs=63'
                # The default 64-bit PCI window makes this XP base stop with ACPI 0xA5.
                argv += ['-global', 'q35-pcihost.x-pci-hole64-fix=off',
                         '-device', 'smbus-rmi4tp,id=tp,bus=i2c,address=0x2c',
                         '-serial', 'file:' + str(Path(self.dir, f'driver-{tag}.log'))]
            if not nt and tag not in ('setup', 'stage'):
                argv += ['-device', 'synpad,id=tp,profile=nav50']
                if args.family == 'noirq':
                    argv += ['-global', 'i8042.x-aux-irq=off']
            return argv + ['-L', str(Path(args.qemu).parent / 'pc-bios')]

        def check_launch(self, tag):
            for port in (self.qmp, self.vnc + 5900):
                if not q.port_free(port):
                    raise RuntimeError(f'port {port} is in use')
            argv = self.qemu_args(tag) + ['-S', '-display', 'none']
            # Keep the snapshot of the FAT medium with the disposable disk.
            env = dict(os.environ, TEMP=self.dir, TMP=self.dir, TMPDIR=self.dir)
            flags = getattr(subprocess, 'CREATE_NO_WINDOW', 0)
            with tempfile.TemporaryFile(dir=self.dir) as err:
                with subprocess.Popen([self.qemu, *argv], stdin=subprocess.DEVNULL,
                                      stdout=subprocess.DEVNULL, stderr=err,
                                      env=env, creationflags=flags) as proc:
                    try:
                        try:
                            code = proc.wait(timeout=8)
                        except subprocess.TimeoutExpired:
                            status = q.qmp(self.qmp, 'query-status', transaction_timeout=3)
                            if status != {'running': False, 'status': 'prelaunch'}:
                                raise RuntimeError(f'unexpected QMP status: {status}')
                            q.qmp(self.qmp, 'quit', transaction_timeout=3)
                            code = proc.wait(timeout=5)
                            if code == 0:
                                print(f'PASS {tag}: QEMU devices realised, prelaunch, QMP quit',
                                      flush=True)
                                return
                        err.seek(0)
                        raise RuntimeError(f'QEMU exited with {code}: '
                                           + err.read().decode('ascii', 'replace').strip())
                    finally:
                        if proc.poll() is None:
                            proc.kill()

        def start(self, tag):
            self.serial = Path(self.dir, f'serial-{tag}.log')
            return super().start(tag)

        def serial_lines(self):
            if not nt4:
                return q.serial_lines(self.serial)
            try:
                data = self.serial.read_bytes().decode('latin-1')
            except FileNotFoundError:
                return []
            # QEMU may still be writing the last line.
            return [line for _, line in serial_markers(data.split('\n')[:-1])]

        def checked_boot(self, tag, boot, *boot_args):
            if args.guest not in STALL_GUESTS:
                return self.check_medium(tag, boot, *boot_args)
            backup = Path(self.dir, 'disk-before-boot.qcow2')
            try:
                for attempt in (1, 2):
                    shutil.copyfile(self.disk, backup)
                    try:
                        return self.check_medium(tag, boot, *boot_args)
                    except PoweroffStall:
                        self.keep_stall(tag, attempt)
                        if attempt == 2:
                            raise
                        # A stopped guest may have left registry writes in memory.
                        backup.replace(self.disk)
            finally:
                backup.unlink(missing_ok=True)

        def check_medium(self, tag, boot, *boot_args):
            medium = Path(self.medium)
            hashes = {path: q.sha256_file(path) for path in medium.rglob('*') if path.is_file()}
            try:
                return boot(*boot_args)
            finally:
                after = {path for path in medium.rglob('*') if path.is_file()}
                changed = hashes.keys() ^ after
                for path in hashes.keys() & after:
                    try:
                        if q.sha256_file(path) == hashes[path]:
                            continue
                    except OSError:
                        pass
                    changed.add(path)
                if changed:
                    self.rig_fault = True
                    names = ', '.join(sorted(path.relative_to(medium).as_posix() for path in changed))
                    raise RuntimeError(f'rig: the medium changed during {tag}: {names}')

        def wait_off(self, proc, *pos, **kw):
            if super().wait_off(proc, *pos, **kw):
                return True
            tag = self.boots[-1]
            if args.guest in STALL_GUESTS and proc.poll() is None:
                lines = self.serial_lines()
                if f'E0 END {tag}' in lines and 'E0 POWEROFF' in lines:
                    try:
                        self.shot(f'{tag}-poweroff-stall')
                    except (OSError, q.QmpError, ValueError) as err:
                        self.note(f'{tag}: poweroff screen not read: {err}')
                    error = ('the guest did not switch off after the set-up' if tag == 'setup'
                             else f'{tag}: guest did not finish shutdown')
                    raise PoweroffStall(error)
            return False

        def keep_stall(self, tag, attempt):
            folder = Path(self.dir)
            saved_tag = f'{tag}-stall{attempt}'
            self.boots[-1] = saved_tag
            self.observations[saved_tag] = self.observations.pop(tag, {})
            for name in ('serial-{}.log', 'debugcon-{}.log', 'qemu-{}.err',
                         'qemu-{}.out', 'qemu-{}.log', 'accel-{}.txt', 'cmdline-{}.txt'):
                path = folder / name.format(tag)
                if path.is_file():
                    path.rename(folder / name.format(saved_tag))

            registers = []
            prefix = f'poweroff-regs-{tag}-'
            for path in sorted(folder.glob(prefix + '*.txt')):
                if not path.stem[len(prefix):].isdigit():
                    continue
                dest = path.with_name(f'poweroff-regs-{saved_tag}-' + path.name[len(prefix):])
                path.rename(dest)
                registers.append(dest.name)
            screenshot = None
            for path in Path(self.shots).glob('*.png'):
                if path.name.startswith(tag + '-') and not path.name.startswith(tag + '-stall'):
                    dest = path.with_name(saved_tag + path.name[len(tag):])
                    path.rename(dest)
                    if path.name == f'{tag}-poweroff-stall.png':
                        screenshot = dest.relative_to(folder).as_posix()
                elif path.name.startswith(prefix) and path.stem[len(prefix):].isdigit():
                    path.rename(path.with_name(f'poweroff-regs-{saved_tag}-' + path.name[len(prefix):]))
            self.poweroff_stall.append({'tag': tag, 'attempt': attempt, 'registers': registers,
                                        'screenshot': screenshot,
                                        'rdchid_installed': tag not in ('setup', 'stage')})
            self.note(f'{tag}: saved power-off stall as {saved_tag}')

        def run_box(self, text, **kwargs):
            setup_shutdown = args.guest in ('98se', 'me') and text == SHUTDOWN_9X + ' 5'
            if setup_shutdown:
                text = SETUP_OFF_9X
            sent = super().run_box(text, **kwargs)
            if sent is not False or not setup_shutdown or 'E0 SETUP OK 9x' not in self.serial_lines():
                return sent
            watcher = self.setup_watcher()
            for attempt in range(1, 4):
                screen = watcher.capture()
                if screen is None or run_e0.screens.titlebar(screen) is not None:
                    return False
                q.send_chord(self.qmp, 'ctrl-esc', self.layout)
                time.sleep(2)
                q.send_chord(self.qmp, 'r', self.layout)
                time.sleep(2)
                screen = watcher.capture()
                if screen is not None and run_e0.screens.titlebar(screen) is not None:
                    q.send_chord(self.qmp, 'home', self.layout)
                    q.send_chord(self.qmp, 'shift-end', self.layout)
                    q.send_text(self.qmp, text, self.layout)
                    q.send_chord(self.qmp, 'ret', self.layout)
                    self.note(f'setup: shutdown sent via Start, Run (attempt {attempt})')
                    return True
            return False

        def nt4_run(self, command):
            q.send_chord(self.qmp, 'ctrl-esc', self.layout)
            time.sleep(2)
            q.send_chord(self.qmp, 'r', self.layout)
            time.sleep(2)
            q.send_text(self.qmp, command, self.layout)
            q.send_chord(self.qmp, 'ret', self.layout)

        def nt4_logon(self, name):
            nt4_logon(name, lambda chord: q.send_chord(self.qmp, chord, self.layout),
                      lambda text: q.send_text(self.qmp, text, self.layout),
                      lambda: 'E0 BOOT nt' in self.serial_lines(), time.sleep)

        def settle_watcher(self, tag):
            watcher = SmbWatcher(self.qmp, self.layout, 'xp', self.shots, self.note)
            watcher.prefix = tag + '-'
            watcher.restart_template = self.restart_template
            return watcher

        def smbxp_desktop(self, proc, tag, seconds, *, settle=False):
            watcher = self.settle_watcher(tag)
            started = time.monotonic()
            deadline = started + seconds
            desktop_since = None
            power_requested = False
            while time.monotonic() < deadline:
                if proc.poll() is not None:
                    if settle and power_requested and proc.returncode == 0:
                        self.note('settle: XP shut down')
                        return
                    raise RuntimeError(f'{tag}: QEMU exited before XP was ready')
                if power_requested:
                    time.sleep(1)
                    continue
                screen = watcher.capture()
                if watcher.accept_restart(screen):
                    power_requested = settle
                    desktop_since = None
                    if not settle:
                        time.sleep(5)
                    continue
                if watcher.cancel_wizard(screen):
                    desktop_since = None
                    time.sleep(2)
                    continue
                if (screens.run_desktop_match(screen, 'desktop-xp')
                        or screens.setup_run_variant(screen, 'desktop-xp', allow_balloon=False)):
                    now = time.monotonic()
                    if desktop_since is None:
                        desktop_since = now
                    # XP can show its desktop while Plug and Play is still starting.
                    if now - desktop_since >= 15 and (not settle or now - started >= 120):
                        watcher.keep(screen, 'clean-desktop')
                        if not settle:
                            return
                        q.qmp(self.qmp, 'system_powerdown', transaction_timeout=3)
                        power_requested = True
                else:
                    desktop_since = None
                time.sleep(1)
            self.shot(f'{tag}-hardware-timeout')
            raise RuntimeError(f'{tag}: XP hardware did not settle')

        def settle_smbxp(self):
            proc = self.start('settle')
            try:
                self.smbxp_desktop(proc, 'settle', 300, settle=True)
            finally:
                q.stop_qemu(proc, self.qmp)

        def wait_desktop(self, proc, minimum, maximum):
            if smb:
                self.smbxp_desktop(proc, 'setup-ready', maximum)
                return True
            return super().wait_desktop(proc, minimum, maximum)

        def setup_boot(self):
            if fe:
                job = Path(self.medium, 'JOB.BAT')
                self.put_batch(job.name, '@echo off\ncall D:\\E0SETUP.BAT D\n'
                               'echo E0 END setup>COM1\necho E0 POWEROFF>COM1\n' + RESTART_FE + '\n')
                try:
                    return self.checked_boot('setup', self.setup_fe)
                finally:
                    job.unlink()
            if early:
                return super().setup_boot()
            if smb:
                self.checked_boot('settle', self.settle_smbxp)
            boot = self.setup_nt4 if nt4 else super().setup_boot
            return self.checked_boot('setup', boot)

        def read_setup_boot(self, tag):
            # The early 9x rig can retry setup. Check each attempt before it can retry.
            return self.checked_boot(tag, super().read_setup_boot, tag)

        def setup_fe(self):
            tag = 'setup'
            proc = self.start(tag)
            try:
                watcher = self.enable_fault_recording(
                    self.setup_watch_class(self.qmp, self.layout, '9x', self.shots, self.note))
                watcher.prefix = tag + '-'
                self.track_usbd(watcher)
                deadline = time.monotonic() + 300
                while time.monotonic() < deadline:
                    watcher.escape98()
                    if 'E0 SETUP OK 9x' in self.serial_lines():
                        if not self.wait_off(proc) or proc.returncode != 0:
                            raise RuntimeError('the guest did not switch off after the set-up')
                        self.note('setup: switched off')
                        return
                    if proc.poll() is not None:
                        break
                    time.sleep(5)
                self.shot('setup-no-answer')
                raise RuntimeError('E0SETUP did not say OK on COM1')
            finally:
                q.stop_qemu(proc, self.qmp)
                self.boot_sampler.join()

        def setup_nt4(self):
            proc = self.start('setup')
            try:
                if not self.wait_desktop(proc, 100, 160):
                    raise RuntimeError('NT4 stopped before setup logon')
                self.nt4_logon('Administrator')
                self.shot('setup-desktop')
                for letter in ('D', 'E'):
                    self.nt4_run(f'{letter}:\\E0SETUP4.CMD {letter}')
                    deadline = time.monotonic() + 90
                    while time.monotonic() < deadline and proc.poll() is None:
                        if 'E0 SETUP OK nt' in self.serial_lines():
                            self.nt4_run(f'{letter}:\\RDCOFF.EXE off')
                            if not self.wait_off(proc):
                                raise RuntimeError('NT4 did not shut down after setup')
                            return
                        time.sleep(1)
                    if letter == 'D' and proc.poll() is None:
                        q.send_chord(self.qmp, 'esc', self.layout)
                        q.send_chord(self.qmp, 'esc', self.layout)
                    if proc.poll() is not None:
                        break
                self.shot('setup-no-answer')
                raise RuntimeError('NT4 poller setup gave no confirmation')
            finally:
                q.stop_qemu(proc, self.qmp)

        def window_saves(self, tag, evidence):
            # The watch helper reports only the client's foreground window.
            # It returns when Alt+F4 closes the client, so the batch can send
            # the files without a fixed pause while dialogs are still open.
            def state():
                rows = self.serial_lines()
                want = next((i for i, row in enumerate(rows) if row == 'E0 WANT window'), len(rows))
                return next((row[6:] for row in reversed(rows[want:]) if row.startswith('E0 UI ')), '')

            def wait(*expected, seconds=10):
                deadline = time.monotonic() + seconds
                while time.monotonic() < deadline:
                    current = state()
                    if current in expected:
                        return current
                    if current == 'closed':
                        return None
                    time.sleep(0.2)
                return None

            def keys(*chords):
                for chord in chords:
                    q.send_chord(self.qmp, chord, self.layout)
                    time.sleep(0.2)

            def file_name(path):
                # Save As opens on REPORT's offered name or the legacy
                # folder picker's RDCHSET.TXT. Alt+N works with both edits.
                keys('alt-n', 'home', 'shift-end')
                q.send_text(self.qmp, path, self.layout)
                keys('ret')

            def dismiss():
                if state() not in ('', 'unfocused', 'closed'):
                    keys('esc')

            def menu(index, *expected):
                # Only File has a mnemonic. Ctrl+S would bypass the Report
                # menu entry, so exercise it by position with the others.
                for attempt in range(3):
                    if state() in expected:
                        return state()
                    if state() == 'main':
                        keys('alt-f', 'home', *('down',) * index, 'ret')
                        ready = wait(*expected, seconds=6)
                        if ready:
                            return ready
                    if attempt < 2 and state() != 'closed':
                        dismiss()
                        wait('main', *expected, seconds=3)
                return None

            def fail(action):
                self.note(f'{tag}: {action} did not complete; foreground state {state()!r}')
                self.shot(f'{tag}-{action}-failed')

            for attempt in range(3):
                if wait('main', seconds=8):
                    break
                # XP can leave the child of its hidden poller in the background.
                if attempt < 2 and state() == 'unfocused':
                    keys('alt-tab')
            else:
                fail('window')
                return
            path = Path(self.shots, f'{tag}-window.png')
            self.shot(f'{tag}-window')
            digest = screenshot_digest(path)
            evidence['screenshot'] = digest is not None
            if digest is not None:
                evidence['screenshot_sha256'] = digest

            def finish_save(action, notice):
                if wait(notice, seconds=12):
                    if notice == 'snapshot-unavailable':
                        self.shot(f'{tag}-snapshot-unavailable')
                    keys('ret')
                else:
                    fail(action)
                if not wait('main', seconds=3):
                    dismiss()

            try:
                if menu(0, 'file'):
                    file_name(r'C:\RDCRIG\UIREPORT.TXT')
                    finish_save('save-report', 'report-saved')
                else:
                    fail('save-report')
                    dismiss()

                picker = menu(1, 'folder', 'file') if wait('main') else None
                if picker == 'folder':
                    # The classic tree has no path edit. Z selects the unique
                    # desktop child created by the helper.
                    keys('home', 'right', 'z', 'ret')
                elif picker == 'file':
                    # folder_dialog discards the filename from classic Save As.
                    folder = next((row[11:] for row in self.serial_lines()
                                   if row.startswith('E0 UI-PATH ')), '')
                    if folder.upper().endswith(r'\ZRDCSNAP'):
                        file_name(folder + r'\RDCHSET.TXT')
                if picker:
                    notice = 'snapshot-unavailable' if nt else 'snapshot-saved'
                    finish_save('save-snapshot', notice)
                else:
                    fail('save-snapshot')
                    dismiss()

                if wait('main') and menu(2, 'quick-saved'):
                    keys('ret')
                else:
                    fail('quick-save')
            finally:
                if not wait('main', seconds=3):
                    dismiss()
                if wait('main', seconds=3):
                    keys('alt-f4')
                if not wait('closed', seconds=6):
                    fail('window-close')

        def perform(self, tag, name, evidence, want_index):
            if name == 'window':
                self.window_saves(tag, evidence)
                return

            if smb and name == 'quiet':
                watcher = run_e0.screens.Watcher(self.qmp, self.layout, 'xp', self.shots, self.note)
                self.note(watcher.cancel_fnh())
                return

            frames = None if smb else touch_path(name)
            want = time.monotonic()
            q.send_chord(self.qmp, 'f7', self.layout)
            deadline = want + 90
            while f'E0 PROBE-BEGIN {name}' not in self.serial_lines()[want_index + 1:]:
                if time.monotonic() >= deadline:
                    raise RuntimeError(f'{tag}: probe did not acknowledge playback start for {name}')
                time.sleep(0.25)

            start = time.monotonic()
            if smb:
                self.smb_motion(tag, name, q)
                q.send_chord(self.qmp, 'f8', self.layout)
                evidence['played'].append(name)
                return
            try:
                for i, (frame, delay) in enumerate(frames):
                    q.qmp(self.qmp, 'qom-set', {'path': '/machine/peripheral/tp',
                                                'property': 'touch', 'value': frame}, timeout=5)
                    if name == 'keys' and i in (3, 8, 13):
                        q.send_chord(self.qmp, PROBE_KEY_SEQUENCE[(i - 3) // 5], self.layout)
                    time.sleep(delay)
            finally:
                q.qmp(self.qmp, 'qom-set', {'path': '/machine/peripheral/tp',
                                            'property': 'touch', 'value': ''}, timeout=5)
            end = time.monotonic()
            q.send_chord(self.qmp, 'f8', self.layout)
            evidence['played'].append(name)
            self.note(f'{tag} {name}: playback {(start - want):.3f} to {(end - want):.3f} s after WANT (host)')

        def smb_motion(self, tag, name, q):
            def sample():
                return {prop: q.qmp(self.qmp, 'qom-get', {
                            'path': '/machine/peripheral/tp', 'property': prop}, timeout=5)
                        for prop in ('configured', 'version-reads', 'map-writes', 'reports', 'bad')}

            def send(events):
                q.qmp(self.qmp, 'input-send-event', {'events': events}, timeout=5)

            mice = q.qmp(self.qmp, 'query-mice', timeout=5)
            model = [mouse for mouse in mice if mouse['name'] == 'RMI4 SMBus touch pad' and mouse['absolute']]
            if len(model) != 1:
                raise RuntimeError('the SMBus touch pad is missing from the input devices')
            q.qmp(self.qmp, 'human-monitor-command',
                  {'command-line': 'mouse_set ' + str(model[0]['index'])}, timeout=5)
            center = 12000 if name == 'move-one' else 18000
            before = sample()
            try:
                for i in range(12):
                    events = [{'type': 'abs', 'data': {'axis': 'x', 'value': center + i * 360}}]
                    if i == 0:
                        events.extend(({'type': 'abs', 'data': {'axis': 'y', 'value': 14000}},
                                       {'type': 'btn', 'data': {'button': 'left', 'down': True}}))
                    send(events)
                    time.sleep(0.06)
            finally:
                send([{'type': 'btn', 'data': {'button': 'left', 'down': False}}])
            path = Path(self.dir, f'model-{tag}-{name}.json')
            path.write_text(json.dumps({'before': before, 'after': sample()}) + '\n', encoding='ascii')

        def read_boot(self, tag):
            extension = 'CMD' if nt else 'BAT'
            self.put_batch('E0LEG.' + extension, make_phase(tag, args.family, args.guest))
            self.identity_set = self.checked_boot(tag, self.read_phase, tag)

        def read_phase(self, tag):
            logon_at = None
            logon_attempts = 0
            if not nt and tag == 'config' and self.identity_set:
                logon_at = time.monotonic() + 45
            proc = self.start(tag)
            evidence = self.observations[tag] = {'played': [], 'screenshot': False}
            seen = 0
            start = time.monotonic()
            deadline = start + (1200 if early or nt4 else 900)
            attempted = False
            try:
                while time.monotonic() < deadline:
                    lines = self.serial_lines()
                    for index, line in enumerate(lines[seen:], seen):
                        self.note('guest: ' + line if not line.startswith('E0 FILE-') else line)
                        if line.startswith('E0 WANT '):
                            self.perform(tag, line[8:], evidence, index)
                    seen = len(lines)
                    if 'E0 POWEROFF' in lines:
                        if not self.wait_off(proc) or proc.returncode != 0:
                            raise RuntimeError(f'{tag}: guest did not finish shutdown')
                        if f'E0 END {tag}' not in lines:
                            raise RuntimeError(f'{tag}: guest batch did not finish')
                        return tag == 'identity' and 'E0 CHECK identity PASS' in lines
                    if proc.poll() is not None:
                        if len(self.serial_lines()) > seen:
                            continue
                        raise RuntimeError(f'{tag}: QEMU exited before the phase ended')
                    if nt4 and not attempted and time.monotonic() - start >= 120:
                        attempted = True
                        if 'E0 BOOT nt' not in lines:
                            self.nt4_logon('RdcRigUser' if tag == 'config' else 'Administrator')
                    if logon_at is not None:
                        now = time.monotonic()
                        if 'E0 BOOT 9x' in lines:
                            logon_at = None
                        elif now >= logon_at:
                            # Windows may ask for confirmation of the empty password.
                            # Read again before sending Enter in case the poller just started.
                            if 'E0 BOOT 9x' in self.serial_lines():
                                logon_at = None
                            else:
                                q.send_chord(self.qmp, 'ret', self.layout)
                                logon_attempts += 1
                                self.note(f'{tag}: sent Enter for Windows logon (attempt {logon_attempts})')
                                logon_at = now + 20 if logon_attempts < 6 else None
                    time.sleep(0.25)
                self.shot(f'{tag}-timeout')
                raise RuntimeError(f'{tag}: timed out waiting for the guest')
            finally:
                q.stop_qemu(proc, self.qmp)
                if early:
                    self.boot_sampler.join()

        def finish(self):
            result = {'leg': args.leg, 'base': str(args.base), 'error': self.error,
                      'boots': self.boots, 'package_sha256': self.hashes, 'observations': self.observations}
            if args.family == 'smb':
                result['staged_package_sha256'] = self.staged_hashes
            if self.poweroff_stall:
                result['poweroff_stall'] = self.poweroff_stall
            if self.rig_fault:
                result['rig_fault'] = True
            return record_result(Path(self.dir), result)

    return Reading()


def smb_hashes_match(actual, staged):
    return (isinstance(staged, dict) and set(staged) == set(SMB_PACKAGE) and
            all(isinstance(value, str) and re.fullmatch(r'[0-9a-f]{64}', value)
                for value in staged.values()) and actual == staged)


def serial_text(data):
    """Serial log bytes as text with LF line ends.

    CRLF, and the CRCRLF some 9x guests write, become LF, and a bare CR also
    becomes LF. The controller-enum transfer is registry data written by an XP
    guest, which uses CRLF only: there just CRLF becomes LF, and any other CR
    stays, so enum_values rejects a value that carries one.
    """
    text = data.decode('latin-1')
    parts = re.split(r'(\nE0 LOG-BEGIN controller-enum[^\n]*\n.*?(?=\r?\nE0 LOG-END controller-enum[ \t\r]*(?:\n|$)))',
                     text, flags=re.S)
    return ''.join(part.replace('\r\n', '\n') if index % 2 else
                   re.sub(r'\r', '\n', re.sub(r'(?<!\r)\r{1,2}\n', '\n', part))
                   for index, part in enumerate(parts))


def record_result(folder, result, save=True):
    boots = {}
    for tag, evidence in result['observations'].items():
        path = folder / f'serial-{tag}.log'
        serial = serial_text(path.read_bytes()) if path.is_file() else ''
        evidence = dict(evidence)
        # Legacy observations carried runner-written title and OCR fields.
        evidence.pop('title', None)
        evidence.pop('ocr', None)
        if tag == 'config':
            expected = evidence.pop('screenshot_sha256', None)
            # run_e0 keeps a run's pictures in 'screens'; the test stubs use the same name.
            observed = screenshot_digest(folder / SHOTS / 'config-window.png')
            error = ''
            if expected is None and (observed or evidence.get('screenshot')):
                error = 'Window screenshot SHA-256 missing'
            elif observed is not None and observed != expected:
                error = 'Window screenshot SHA-256 mismatch'
            evidence.update(screenshot=observed is not None and not error, screenshot_error=error)
        if result['leg'] == 'smbxp':
            driver = folder / f'driver-{tag}.log'
            evidence['driver_log'] = driver.read_text(encoding='latin-1') if driver.is_file() else None
            evidence['model'] = {}
            for name in ('move-one', 'move-two', 'move-three', 'move-four'):
                path = folder / f'model-{tag}-{name}.json'
                if path.is_file():
                    try:
                        evidence['model'][name] = json.loads(path.read_text(encoding='ascii'))
                    except (ValueError, OSError):
                        pass
        capture = Capture(serial, **evidence)
        boots[tag] = capture
        if save:
            output = folder / 'evidence' / tag
            output.mkdir(parents=True, exist_ok=True)
            for name in ('stage', 'binding', 'next-settings', 'log', 'report', 'settings',
                         'vxd-reg', 'winhid-reg', 'identity', 'ui-report', 'drag', 'tap', 'keys',
                         'scroll-down', 'scroll-up', 'controller', 'settings-smb',
                         'removed', 'controller-after-remove', 'controller-find', 'controller-enum',
                         'move-one', 'move-two', 'move-three', 'move-four'):
                data = capture.block(name)
                if data is not None:
                    (output / f'{name}.txt').write_bytes(data.encode('latin-1'))
            for group in ('snap1', 'snap2', 'quick', 'ui-snap', 'ui-quick'):
                for name, data in (capture.files(group) or {}).items():
                    dest = output / group / name
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    dest.write_bytes(data)
    stalls = result.get('poweroff_stall', [])
    stalled_tags = {f"{row['tag']}-stall{row['attempt']}" for row in stalls}
    result['checks'] = judge(result['leg'], {tag: boot for tag, boot in boots.items()
                                           if tag not in stalled_tags})
    for row in stalls:
        installed = 'yes' if row['rdchid_installed'] else 'no'
        tag = row['tag']
        result['checks'][f"poweroff-stall.{tag}.{row['attempt']}"] = {
            'status': 'NOTE', 'detail': f'poweroff-stall {tag} rdchid {installed}'}
    if result['leg'] == 'smbxp':
        ok = smb_hashes_match(result.get('package_sha256'), result.get('staged_package_sha256'))
        result['checks']['package.hashes'] = {
            'status': 'PASS' if ok else 'FAIL',
            'detail': '' if ok else 'Package SHA-256 differs from the staged manifest'}
    statuses = {row['status'] for row in result['checks'].values()}
    if result.get('rig_fault'):
        verdict = 'RIG-FAULT'
    elif result['error'] or 'FAIL' in statuses:
        verdict = 'FAIL'
    else:
        verdict = 'NEEDS-PERSON' if 'NEEDS-PERSON' in statuses else 'PASS'
    result['verdict'] = verdict
    if save:
        (folder / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='ascii')
    for name, row in result['checks'].items():
        if row['status'] == 'NOTE':
            print(f"NOTE {row['detail']}", flush=True)
        else:
            print(f"{row['status']} {name} {row['detail']}", flush=True)
    print(f'VERDICT {verdict}', flush=True)
    return {'PASS': 0, 'FAIL': 1, 'NEEDS-PERSON': 3, 'RIG-FAULT': 4}[verdict]


def load_result(path):
    result = json.loads(path.read_text(encoding='ascii'))
    if not isinstance(result, dict):
        raise ValueError('expected a JSON object')
    if result.get('leg') not in LEGS:
        raise ValueError('leg must name a supported reading')
    if 'error' not in result or not isinstance(result['error'], (str, type(None))):
        raise ValueError('error must be a string or null')
    if not isinstance(result.get('rig_fault', False), bool):
        raise ValueError('rig_fault must be a boolean')

    observations = result.get('observations')
    if not isinstance(observations, dict):
        raise ValueError('observations must be an object')
    evidence_types = {'played': list, 'screenshot': bool, 'title': str, 'ocr': bool,
                      'screenshot_sha256': str}
    for tag, evidence in observations.items():
        if not isinstance(evidence, dict):
            raise ValueError(f'observations[{tag!r}] must be an object')
        for name, value in evidence.items():
            if name not in evidence_types or not isinstance(value, evidence_types[name]):
                raise ValueError(f'invalid observations[{tag!r}][{name!r}]')
        digest = evidence.get('screenshot_sha256')
        if digest is not None and not re.fullmatch(r'[0-9a-f]{64}', digest):
            raise ValueError(f'invalid observations[{tag!r}].screenshot_sha256')
        if any(not isinstance(name, str) for name in evidence.get('played', [])):
            raise ValueError(f'observations[{tag!r}].played must contain strings')

    stalls = result.get('poweroff_stall', [])
    if not isinstance(stalls, list):
        raise ValueError('poweroff_stall must be an array')
    for index, row in enumerate(stalls):
        if (not isinstance(row, dict) or not isinstance(row.get('tag'), str)
                or type(row.get('attempt')) is not int
                or not isinstance(row.get('rdchid_installed'), bool)):
            raise ValueError(f'poweroff_stall[{index}] needs a tag, attempt and rdchid_installed')
    return result


class ReadingParser(argparse.ArgumentParser):
    def error(self, message):
        self.print_usage(sys.stderr)
        self.exit(4, f'{self.prog}: error: {message}\n')


def main():
    parser = ReadingParser(description=__doc__)
    modes = parser.add_subparsers(dest='command', required=True)
    for command, legs in (('one', LEGS), ('launch-check', ('smbxp',))):
        run = modes.add_parser(command)
        run.add_argument('--leg', choices=legs, required=True)
        run.add_argument('--port', type=int, required=True)
        for option in ('base', 'package', 'work', 'qemu'):
            run.add_argument('--' + option, required=True, type=Path)
    recheck = modes.add_parser('check')
    recheck.add_argument('run', type=Path)
    args = parser.parse_args()
    if args.command == 'check':
        path = args.run / 'result.json'
        try:
            result = load_result(path)
        except (OSError, ValueError, RecursionError) as err:
            reason = err.strerror if isinstance(err, OSError) else str(err)
            print(f'{path}: {reason}', file=sys.stderr)
            return 4
        return record_result(args.run, result, save=False)
    if not 5900 <= args.port <= 65533:
        parser.error('--port must leave room for consecutive VNC and screen QMP ports')
    args.family, args.guest = ('smb', 'xp') if args.leg == 'smbxp' else args.leg.split('-', 1)
    args.qemu = str(args.qemu.resolve())
    args.base = args.base.resolve()
    args.package = args.package.resolve()
    args.work = args.work.resolve()
    args.pkg = args.package
    args.layout = None
    args.capture_95 = args.capture_98 = False
    args.fe = args.guest == '98fe'
    os.environ['RDCU_QEMU_ACCEL'] = 'tcg'
    if args.command == 'launch-check':
        phase = 'prepare'
        try:
            args.work.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(prefix='smbxp-launch-', dir=args.work.parent) as work:
                args.work = Path(work)
                read = runner(args)
                Path(read.dir).mkdir()
                read.prepare()
                for phase in ('settle', 'setup', *phase_plan(args.family, args.guest)):
                    read.check_launch(phase)
        except Exception as err:
            print(f'FAIL {phase}: {err}', flush=True)
            return 4
        return 0
    read = runner(args)
    try:
        Path(read.dir).mkdir(parents=True)
    except FileExistsError:
        parser.error(f'run folder already exists: {read.dir}')
    preparing = True
    try:
        read.prepare()
        preparing = False
        read.setup_boot()
        for tag in phase_plan(args.family, args.guest):
            read.read_boot(tag)
    except Exception as err:
        if preparing:
            read.rig_fault = True
        read.error = str(err)
        print(f'ERROR {err}', flush=True)
    return read.finish()


if __name__ == '__main__':
    sys.exit(main())
