# SPDX-License-Identifier: GPL-2.0-or-later
import ast
import dataclasses
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import zipfile
from zlib import compress, crc32, decompress

from judge import (HEADINGS, SETUP_STATUS_NAMES, Capture, cf_system, earlier_refusal, judge, registry_settings, report_log,
                   quick_zip, report_ok, report_section, setup_message, setup_report_ok, setup_rows_ok, text)
from run_rdchid import LEGS, SMB_PACKAGE, main, make_phase, nt4_logon, phase_plan, record_result, serial_text


def temporary_directory():
    return tempfile.TemporaryDirectory(dir=os.environ.get('RDC_WINHID_TEST_TMP'))


SETUP_OMITTED = 'Setup log unavailable.'
LOG_WARNING = 'The log level is 2: pointer and touch reports are in the log.'
def png_chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', crc32(kind + data))


def window_png(width=640, height=480, *, varied=True, pixels=None):
    if pixels is None:
        row = bytes((0,)) + b'\x10\x20\x30' * (width - 1)
        row += b'\x30\x20\x10' if varied else b'\x10\x20\x30'
        pixels = compress(row * height)
    header = struct.pack('>2I5B', width, height, 8, 2, 0, 0, 0)
    return (b'\x89PNG\r\n\x1a\n' + png_chunk(b'IHDR', header)
            + png_chunk(b'IDAT', pixels) + png_chunk(b'IEND', b''))


WINDOW_PNG = window_png()
PS2_SERVED = 'PS/2 Synaptics (RDCHID.VXD) - Served'
NOIRQ_DEVICE = {
    'refuse': 'Not started - Why: no interrupt from the PS/2 mouse port',
    'poll': 'Served with fewer features - Why: no interrupt: polled',
}


def report(*, guest='98se', refusals='', setup=None, level=1, poll=0,
           origin='Command line', explicit=True, missing=(), log=None, device_state=None,
           system_level=None):
    # Text follows report.c, winreport.c and inventory.c for each guest.
    versions = {'95': '4.0, build 1111', '98fe': '4.10, build 1998',
                '98se': '4.10, build 2222',
                'me': '4.90, build 3000', 'xp': '5.1, build 2600 Service Pack 3',
                'nt4': '4.0, build 1381 Service Pack 6'}
    local_day = '-'.join(('2000', '1', '1'))
    system = (f'RDCHCF32 1.0\nWindows {versions[guest]} \n'
              f'Processor architecture: 0\nLocal time: {local_day} 10:19:0\n'
              f'Minutes since Windows started: 1\nMade by: {origin}')
    if 'System' in missing:
        system += '\nSMBIOS maker, model or BIOS version could not be read.'
    else:
        system += '\nComputer maker: QEMU\nComputer model: PC\nBIOS version: SeaBIOS'
    if guest in ('xp', 'nt4'):
        devices = ('PS/2 Compatible Mouse - Mouse - PS/2 - driver: i8042prt'
                   ' - status: 00000008 - problem: 00000000'
                   if guest == 'xp' else 'i8042prt - Pointer Port - start type: 1')
        devices += '\n' + LIMIT
        drivers = LIMIT
        settings = 'No settings found.' if explicit else ''
        coexist = 'No platform input drivers found.' if explicit else ''
        incomplete = ['Devices', 'Drivers and logs']
    else:
        if system_level is None:
            system_level = level
        system += f'\nRDCHID.VXD log level: {system_level}'
        if system_level == 2:
            system += '\n' + LOG_WARNING
        devices = ('PS/2 Pointing Device (RDC) - Mouse - PS/2 - class driver: Mouse\\0000'
                   ' - status: none - problem: none - DevLoader of the PS/2 mouse: RDCHID.VXD\n'
                   f'{device_state or PS2_SERVED}\nDevice index: 0\nModel: Synaptics 7.2\n'
                   'Function: 1\nProtocol: 4\nRoute: 1\nX minimum: 000005C0\n'
                   'X maximum: 000015EC\nY minimum: 00000580\nY maximum: 0000120A\n'
                   'X units/mm: 85\nY units/mm: 64\nFirmware 1: 00024717')
        if log is None:
            log = f'vxd: RDCHID 1.0, log level {level}' if level else 'No log bytes captured.'
        warning = LOG_WARNING + '\n' if level == 2 else ''
        drivers = ('File: RDCHID.VXD\nVersion: 1.0\nState: loaded\nStart type: 0\n'
                   f'RDCHID.VXD log level: {level}\n{warning}Log flags: 00000000\nStart head\n{log}\n\nRing (oldest first)\n{log}')
        settings = ('HKLM\\Software\\RDC\\WinHid\nOptions = \n'
                    f'DebugLevel = {level}\nPs2Poll = {poll}')
        coexist = ('SYSTEM.INI mouse.drv: rdcmou.drv\nSYSTEM.INI mouse: *vmd\n'
                   'DOS USB driver presence could not be read.')
        incomplete = ['Coexistence']
    if setup is None:
        setup = SETUP_OMITTED
    incomplete = [heading for heading in HEADINGS if heading in incomplete or heading in missing]
    bodies = (('System', system), ('Devices', devices), ('Refusal records', refusals or ('No refusal records.' if explicit else '')),
              ('Drivers and logs', drivers), ('Settings', settings), ('Coexistence', coexist),
              ('Setup log', setup))
    return (''.join(name + '\n' + (body + '\n' if body else '') + '\n' for name, body in bodies)
            + 'End of the report.\n'
            + ('Incomplete: ' + ', '.join(incomplete) if incomplete else ''))


def refusal_bytes(function, step, reason, values=()):
    data = bytearray(b'RHRF' + struct.pack('<8I', 1, 320, 3, 0x01000000, 400, function, step, reason)
            + bytes(284))
    struct.pack_into('<I', data, 104, len(values))
    for index, (code, value) in enumerate(values):
        struct.pack_into('<II', data, 192 + 8 * index, code, value)
    return bytes(data)


def refusal_report(function, step, reason, step_name, why, source='current start', *, values=()):
    data = refusal_bytes(function, step, reason, values)
    dump = '\n'.join(data[i:i + 16].hex(' ').upper() for i in range(0, len(data), 16))
    return (f'RDCHID.VXD ({source}) - Why: {why}\nDriver version: 01000000\n'
            f'Uptime (ms): 400\nFunction: {function}\nStep: {step}\n{step_name}\nReason: {reason}\n'
            'Status: 00000000\nDetail: 00000000\nDetail 2: 00000000\nFlags: 00000000\n'
            'Attempt: 0\nWaited (ms): 0\nWait limit (ms): 0\nRecord bytes\n' + dump)


# Shortened from the Windows 98 SE coexistence report before the platform switches.
COEX_REPORT = (r'''System
RDCHCF32 1.0
Windows 4.10, build 2222
SMBIOS maker, model or BIOS version could not be read.
RDCHID.VXD log level: 1

Devices
Standard PS/2 Port Mouse - Mouse - PS/2 - class driver: Mouse\0000 - status: 08006E23 - problem: 0000000A - configuration flags: 00000000 - DevLoader of the PS/2 mouse: RDCHID.VXD

Refusal records
''' + '\n'.join(refusal_report(fn, 2, 3, 'Coexistence', "the platform's input driver is active")
                 for fn in (3, 1)) + r'''

Drivers and logs
File: RDCHID.VXD
Version: 1.0
State: loaded
Start type: 0
RDCHID.VXD log level: 1
Log flags: 00000000
Start head
vxd: RDCHID 1.0, log level 1

Ring (oldest first)
vxd: RDCHID 1.0, log level 1

Settings
HKLM\Software\RDC\WinHid
''' + 'Options = \n' + '''DebugLevel = 1
Ps2Poll = 0

Coexistence
SYSTEM.INI mouse.drv: rdcmou.drv
SYSTEM.INI mouse: *vmd
DOS USB driver presence could not be read.

Setup log
Setup log unavailable.

End of the report.
Incomplete: System, Coexistence''')


def block(name, body):
    return f'E0 LOG-BEGIN {name}\n{body}\nE0 LOG-END {name}\n'


def files(group, entries):
    return ('E0 FILES-BEGIN ' + group + '\n' +
            ''.join(f'E0 FILE-BEGIN {group} {name} {len(data)}\n{data.hex()}\n'
                    f'E0 FILE-END {group} {name}\n' for name, data in entries.items()) +
            'E0 FILES-END ' + group + '\n')


# Wire layout from hid_snapshot_answer, text from cf_snapshot and decode_block.
PS2_ID = bytes.fromhex('17 47 02 00')
PS2_STATE = (4, 1, 0, 1, 1472, 5612, 1408, 4618, 85, 64)
PS2_REGS = (0xffffffff, 0x20, 1)
NAV50 = (
    (1, 0x00, '02 47 17'), (1, 0x03, '01 C0 B1'), (1, 0x02, 'D0 47 31'),
    (1, 0x09, 'A4 00 00'), (1, 0x0C, '0A 00 00'), (1, 0x08, '55 80 40'),
    (1, 0x0D, 'AF 56 90'), (5, 0x14, 'C1'),
)
PS2_QUERIES = b''.join(struct.pack('<BBH', op, len(answer.split()), address) + bytes.fromhex(answer)
                       for op, address, answer in NAV50)
PS2_BLOCKS = ((1, PS2_ID), (4, struct.pack('<10I', *PS2_STATE)),
              (3, struct.pack('<3I', *PS2_REGS)), (2, PS2_QUERIES))


def snapshot(name, *, index=0, function=1, blocks=PS2_BLOCKS, queries=NAV50,
             identity=0x024717, state=PS2_STATE):
    payload = b''.join(struct.pack('<II', kind, len(data)) + data for kind, data in blocks)
    raw = b'RHSN' + struct.pack('<7I', 1, 32 + len(payload), 3, index, function, 0, 1) + payload
    fields = ('Protocol', 'State', 'Reason', 'Route', 'X minimum', 'X maximum',
              'Y minimum', 'Y maximum', 'X units/mm', 'Y units/mm',
              '8042 status byte', 'Aux interrupt evidence')
    values = dict(zip(fields, state + PS2_REGS[1:]))
    decoded = (f'RDCHID.VXD\nDriver device index: {index}\nFunction: {function}\n'
               'Flags: 00000000\nLog level: 1\nWithheld below log level 2.\n'
               f'PS/2 identify\nIdentity: {identity:08X}\nPS/2 protocol state\n'
               + ''.join(f'{field}: {values[field]:08X}\n' for field in fields[:10])
               + '8042 state\n' + ''.join(f'{field}: {values[field]:08X}\n' for field in fields[10:])
               + 'PS/2 queries\n' + ''.join(f'Operation {op}, address {addr:04X}\n{reply}\n'
                                           for op, addr, reply in queries))
    return {name + '.S0': decoded.replace('\n', '\r\n').encode('ascii'),
            name + '.R0': raw, name + '.SET': CF98_SETTINGS.encode('ascii')}


REDACTED = '<private field>'


def quick_readme_fixture(entries):
    rows = ['Read the report before you share it.', '']
    for name in entries:
        if name == 'REPORT.TXT':
            label = 'report'
        elif name == 'RDCHSET.TXT':
            label = 'settings'
        elif name.endswith('.S0'):
            label = 'decoded snapshot'
        elif name.endswith('.R0'):
            label = 'raw snapshot'
        else:
            continue
        rows.append(f'{name} - {label}')
    rows.extend(('README.TXT - this list', '', 'Some parts could not be saved.', ''))
    return '\r\n'.join(rows).encode('ascii')


def quick_files(guest, origin, stamp, snap=(), settings=None):
    directory = '-'.join(('2000', '01', '01_' + stamp))
    if settings is None:
        settings = CF98_SETTINGS if guest == '98se' else LIMIT + '\n' + NO_SETTINGS
    body = report(guest=guest, origin=origin)
    entries = {'REPORT.TXT': body.replace('\n', '\r\n').encode('ascii'),
               'RDCHSET.TXT': settings.replace('\n', '\r\n').encode('ascii'),
               **{name: data for name, data in dict(snap).items() if not name.endswith('.SET')}}
    entries['README.TXT'] = quick_readme_fixture(entries)
    quick = {f'{directory}/{name}': data for name, data in entries.items()}
    if guest == 'xp':
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, 'w') as out:
            for name, data in entries.items():
                out.writestr(name, data)
        quick[directory + '.zip'] = archive.getvalue()
    return quick


def snapshot_checks(first, second, device_report=None):
    serial = (cf_settings() + block('report', report() if device_report is None else device_report)
              + files('snap1', first) + files('snap2', second))
    return judge('cf32-98se', {'config': Capture(serial)})


def refusal(*entries, values=()):
    result = '[HKEY_LOCAL_MACHINE\\Software\\RDC\\WinHid\\Diagnostics]\n'
    for slot, (fn, step, reason) in enumerate(entries):
        data = refusal_bytes(fn, step, reason, values)
        pairs = [f'{byte:02x}' for byte in data]
        result += f'"Refusal{slot}"=hex:' + ',\\\n  '.join(
            ','.join(pairs[i:i + 24]) for i in range(0, len(pairs), 24)) + '\n'
    return result


STATIC = ('[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\VxD\\RDCHID]\n'
          '"StaticVxD"="RDCHID.VXD"\n"Start"=hex:00')
def platform_fixture(options):
    return ('SYSTEM.INI [386Enh] device=win4g.vxd present\n'
            'SYSTEM.INI [386Enh] device=plat.vxd present\n'
            f'SYSTEM.INI [PLATDRV] Options={options}')


def binding_fixture(level, poll, platform_options=None):
    body = (f'Options=\nDebugLevel={level} (4 bytes, type 3)\nPs2Poll={poll} (4 bytes, type 3)\n'
            'StaticVxD=RDCHID.VXD\nStart=0 (1 bytes, type 3)\n'
            'Enum\\ROOT\\*PNP0F0E\\0000 Driver=Mouse\\0000\nDevLoader=RDCHID.VXD\n'
            'DriverDesc=PS/2 Pointing Device (RDC)\nSYSTEM.INI [boot] mouse.drv=rdcmou.drv\n'
            'SYSTEM.INI [boot.description] mouse.drv=PS/2 Pointing Device (RDC)\n'
            'SYSTEM.INI [386Enh] mouse=*vmd\nWIN.INI [windows] load: C:\\WINDOWS\\SYSTEM\\RDCWHL.EXE present')
    return body if platform_options is None else body + '\n' + platform_fixture(platform_options)


def guest_window(title=None, *, visible=1, foreground=1):
    return (f'E0 WANT window\nE0 UI-WINDOW {visible} {foreground} {title or TITLE}\n'
            'E0 UI main\n')


def phase_fixture(tag, body, os_family='9x'):
    return f'E0 BOOT {os_family}\nE0 BEGIN {tag}\n{body}E0 END {tag}\nE0 POWEROFF\n'


def stage_fixture(level=1, platform_options=None):
    return phase_fixture('stage', block('stage', binding_fixture(level, 0, platform_options))
                         + 'E0 CHECK stage PASS\n')


STAGE = stage_fixture()
MOVE = '4000 WM_MOUSEMOVE 20 10\n4200 WM_MOUSEMOVE 45 20\nend 11000'
TAP = '4000 WM_LBUTTONDOWN 45 20\n4060 WM_LBUTTONUP 45 20\nend 11000'
LOG = 'vxd: RDCHID 1.0, log level 1\nps2: touchpad Synaptics 7.2 on IRQ 12'
EARLIER_REFUSAL = refusal_report(1, 6, 34, 'Resources', 'no interrupt from the PS/2 mouse port',
                                 'from an earlier start')
NOIRQ = ('ps2: the PS/2 mouse port has data but IRQ 12 never arrived; the touch pad cannot be served'
         ' (Ps2Poll 1 reads it without the interrupt)')
POLL = 'ps2: IRQ 12 never arrived; the PS/2 mouse port is polled every 2 ms (Ps2Poll 1)'
POLL_KEYS = ['4300 WM_KEYDOWN 65', '4400 WM_KEYUP 65', '4500 WM_KEYDOWN 88',
             '4600 WM_KEYUP 88', '4700 WM_KEYDOWN 90', '4800 WM_KEYUP 90']
LIMIT = 'Not read on this version of the driver.'
NO_SETTINGS = 'No settings found.'
CF98_SETTINGS = ('HKLM\\Software\\RDC\\WinHid\nOptions = \nDebugLevel = 1\nPs2Poll = 0\n'
                 'SerialTouch = \nWheelLines = 305419896\nDevice0\nTouchpadSpeed = 2')
CF98_REG = ('REGEDIT4\n\n[HKEY_LOCAL_MACHINE\\Software\\RDC\\WinHid]\n'
            '"Options"=""\n"DebugLevel"=hex:01,00,00,00\n"Ps2Poll"=hex:00,00,00,00\n'
            '"SerialTouch"=""\n"SecretToken"="rig-private-canary"\n'
            '"WheelLines"=hex:78,56,' + '\\' + '\n  34,12\n'
            '[HKEY_LOCAL_MACHINE\\Software\\RDC\\WinHid\\Device0]\n'
            '"TouchpadSpeed"=dword:00000002\n' + refusal((1, 6, 34)))


def cf_settings(guest='98se', settings=None, registry=CF98_REG):
    if settings is None:
        settings = CF98_SETTINGS if guest == '98se' else NO_SETTINGS
    return ('E0 EXIT settings =0\n' + block('settings', settings)
            + (block('winhid-reg', registry) if guest == '98se' else ''))


TITLE = 'RDC WinHID Settings 0.2.0.0'



def reading(log, *events, diagnostic='', settings='01,00,00,00', poll=0, extra='', tag='read',
            guest='98se', anchored=True):
    played = tuple(name for name, _ in events)
    level = int(settings[:2])
    settings_text = f'HKLM\\Software\\RDC\\WinHid\nOptions = \nDebugLevel = {level}\nPs2Poll = {poll}'
    log = log.removeprefix('Start head\nRing (oldest first)').lstrip('\n')
    warning = LOG_WARNING + '\n' if level == 2 else ''
    log_text = (warning + 'Log flags: 00000000\nStart head\n' + (log or 'No log bytes captured.')
                + '\nRing (oldest first)\nNo log bytes captured.')
    startup = LOG.replace('level 1', f'level {level}') if tag in ('level1', 'level2') else log
    startup = startup or 'No log bytes captured.'
    if not extra and diagnostic:
        matching = {
            'refuse': (((1, 6, 34),), 'Resources', 'no interrupt from the PS/2 mouse port'),
            'poll': (((1, 6, 23),), 'Resources', 'no interrupt: polled'),
            'platform': (((1, 2, 3), (2, 2, 3), (6, 2, 3)), 'Coexistence',
                         "the platform's input driver is active"),
            'switches': (((3, 2, 3),), 'Coexistence', "the platform's input driver is active"),
        }.get(tag)
        if matching is not None:
            expected, step_name, why = matching
            extra = '\n'.join(
                refusal_report(fn, step, reason, step_name, why) for fn, step, reason in expected)
    switches = '/NOPS2 /NOKBC /NOSMB /NOTP'
    platform_options = switches if tag == 'switches' else '' if tag == 'platform' else None
    device = 'PS/2 Synaptics (RDCHID.VXD) - ' + NOIRQ_DEVICE[tag] if tag in NOIRQ_DEVICE else None
    saved = report(guest=guest, refusals=extra, level=level, poll=poll, log=startup,
                   device_state=device)
    if tag == 'switches':
        saved = saved.replace('DOS USB driver presence could not be read.',
                              'SYSTEM.INI PLATDRV options: /NOPS2 /NOKBC /NOSMB /NOTP\n'
                              'DOS USB driver presence could not be read.')
    serial = ('E0 CHECK binding PASS\nE0 EXIT log =0\nE0 EXIT report =3\nE0 EXIT settings =0\n'
              + block('binding', binding_fixture(level, poll, platform_options))
              + block('log', log_text) + block('report', saved)
              + block('settings', settings_text) + block('vxd-reg', STATIC) + block('winhid-reg',
                  '[HKEY_LOCAL_MACHINE\\Software\\RDC\\WinHid]\n'
                  f'"Options"=""\n"DebugLevel"=hex:{settings}\n"Ps2Poll"=hex:0{poll},00,00,00\n'
                  + diagnostic))
    next_values = {'level0': (1, 0), 'level1': (2, 0), 'restart': (1, 1), 'platform': (1, 0)}
    if tag in next_values:
        next_level, next_poll = next_values[tag]
        read_back = f'Options=\nDebugLevel={next_level} (4 bytes, type 3)\nPs2Poll={next_poll} (4 bytes, type 3)'
        if tag == 'platform':
            read_back += '\n' + platform_fixture(switches)
        serial += block('next-settings', read_back)
    if 'keys' in played:
        serial += 'E0 DONE keys\n'
    if anchored:
        events = [(name, 'inject-begin 3900\n' + data.replace('end 11000', 'inject-end 6000\nend 11000'))
                  for name, data in events]
    probes = ''.join(f'E0 WANT {name}\nE0 PROBE-BEGIN {name}\n' + block(name, data) for name, data in events)
    return Capture(phase_fixture(tag, serial + probes), played)


class RunnerTest(unittest.TestCase):
    def test_saved_screenshot_folder_matches_the_shared_rig(self):
        # The recheck must look where run_e0 saves a run's pictures.
        import run_rdchid
        here = Path(__file__).resolve().parent
        for shared in (here / 'rig' / 'guests' / 'run_e0.py', here / 'rig95' / 'guests' / 'run_e0.py'):
            if not shared.is_file():
                continue
            text = shared.read_text(encoding='ascii', errors='replace')
            self.assertIn(f"self.shots = os.path.join(self.dir, '{run_rdchid.SHOTS}')", text, shared)

    def invoke(self, *args):
        stderr = io.StringIO()
        with patch.object(sys, 'argv', ['run_rdchid.py', *args]), redirect_stderr(stderr):
            try:
                code = main()
            except SystemExit as err:
                code = err.code
        return code, stderr.getvalue()

    def run_args(self, port, work):
        return ('one', '--leg', 'ptr-98se', '--port', port, '--base', 'base',
                '--package', 'package', '--work', str(work), '--qemu', 'qemu')

    def test_runner_usage_errors(self):
        for args, message in (((), 'usage:'), (('wrong',), 'invalid choice'),
                              (self.run_args('oops', '.'), 'invalid int value'),
                              (self.run_args('65534', '.'), 'consecutive VNC')):
            with self.subTest(args=args):
                code, stderr = self.invoke(*args)
                self.assertIn(message, stderr)
                self.assertIn(code, (1, 4))

    def test_smbxp_launch_uses_xp_firmware_settings_and_orders_ide(self):
        from run_rdchid import runner

        class SharedReading:
            def __init__(self, args, profile):
                self.dir = self.shots = args.work
                self.qemu = args.qemu
                self.qmp, self.vnc = 47400, 41501

            def qemu_args(self, tag):
                return ['-machine', 'pc', '-name', 'xp', '-device', 'qemu-xhci,id=xh,p2=4,p3=0',
                        '-action', 'reboot=shutdown', '-drive', 'if=none,id=hd0,format=qcow2,file=disk',
                        '-device', 'ide-hd,drive=hd0,bus=ide.0,unit=0',
                        '-drive', 'if=none,id=md0,format=raw,file=medium',
                        '-device', 'ide-hd,drive=md0,bus=ide.0,unit=1', '-boot', 'order=c']

        shared = SimpleNamespace(Reading=SharedReading, PROFILES={'xp': {}},
                                 screens=SimpleNamespace(ModalWatcher=object))
        q = SimpleNamespace(port_free=lambda port: True, read_rig_png=lambda path: None)
        with temporary_directory() as work, patch.dict(sys.modules, run_e0=shared, qemuguest=q), \
                patch.object(sys, 'path', sys.path[:]):
            read = runner(SimpleNamespace(guest='xp', family='smb', leg='smbxp',
                                          work=work, qemu='qemu'))
        argv = read.qemu_args('setup')
        settle = read.qemu_args('settle')
        self.assertEqual('reboot=shutdown', settle[settle.index('-action') + 1])
        self.assertEqual('reboot=reset', argv[argv.index('-action') + 1])
        self.assertEqual([arg for arg in argv if arg.startswith('if=none,')],
                         [arg for arg in settle if arg.startswith('if=none,')])
        self.assertEqual('q35', argv[argv.index('-machine') + 1])
        self.assertEqual('order=c', argv[argv.index('-boot') + 1])
        self.assertEqual('q35-pcihost.x-pci-hole64-fix=off', argv[argv.index('-global') + 1])
        controller = argv.index('piix3-ide,id=xpide')
        disks = {'hd0': 'ide-hd,drive=hd0,bus=xpide.0,unit=0,lcyls=1024,lheads=255,lsecs=63',
                 'md0': 'ide-hd,drive=md0,bus=xpide.0,unit=1'}
        for drive, device in disks.items():
            disk = argv.index(device)
            self.assertLess(controller, disk)
            self.assertLess(next(i for i, arg in enumerate(argv)
                                 if arg.startswith(f'if=none,id={drive},')), disk)

        mutant = argv[:controller - 1] + argv[controller + 1:] + argv[controller - 1:controller + 1]
        with temporary_directory() as work, patch.object(read, 'dir', work), \
                patch.object(read, 'qemu_args', return_value=mutant), \
                patch('run_rdchid.subprocess.Popen') as launch:
            def reject(argv, *, stderr, **kwargs):
                self.assertEqual(['-S', '-display', 'none'], argv[-3:])
                stderr.write(b"Bus 'xpide.0' not found")
                proc = launch.return_value.__enter__.return_value
                proc.wait.return_value = proc.poll.return_value = 1
                return launch.return_value

            launch.side_effect = reject
            with self.assertRaisesRegex(RuntimeError, "Bus 'xpide.0' not found"):
                read.check_launch('setup')

    def test_smbxp_restart_requires_the_active_caption_and_question(self):
        from run_rdchid import smbxp_restart_match

        path = Path(__file__).resolve().parent / 'screen-templates' / 'smbxp-restart.png'
        data = path.read_bytes()
        width, height = struct.unpack_from('>II', data, 16)
        length, chunk = struct.unpack_from('>I4s', data, 33)
        self.assertEqual(b'IDAT', chunk)
        rows = decompress(data[41:41 + length])
        stride = width * 3 + 1
        rgb = b''.join(rows[start + 1:start + stride] for start in range(0, len(rows), stride))
        template = SimpleNamespace(w=width, h=height, rgb=rgb)
        screen = SimpleNamespace(w=width + 2, h=height + 1,
                                 rgb=bytes((width + 2) * 3) + b''.join(
                                     bytes(3) + rgb[start:start + stride - 1] + bytes(3)
                                     for start in range(0, len(rgb), stride - 1)))
        self.assertTrue(smbxp_restart_match(screen, template))
        for x, y, expected in ((7, 17, False), (65, 85, False), (312, 65, True)):
            with self.subTest(x=x, y=y):
                offset = ((y + 1) * screen.w + x + 1) * 3
                pixels = bytearray(screen.rgb)
                pixels[offset] ^= 0xff
                changed = SimpleNamespace(w=screen.w, h=screen.h, rgb=bytes(pixels))
                self.assertEqual(expected, smbxp_restart_match(changed, template))

    def test_temporary_directory_uses_configured_parent_or_system_default(self):
        variable = 'RDC_WINHID_TEST_TMP'
        parent = str(Path(__file__).resolve().parents[1])
        for value in (parent, None):
            with self.subTest(configured=value is not None), patch.dict(os.environ):
                if value is None:
                    os.environ.pop(variable, None)
                else:
                    os.environ[variable] = value
                with patch.object(tempfile, 'TemporaryDirectory', side_effect=RuntimeError) as create:
                    with self.assertRaises(RuntimeError):
                        self.test_existing_run_folder()
                create.assert_called_once_with(dir=value)

    def test_existing_run_folder(self):
        with temporary_directory() as temp:
            work = Path(temp)
            run = work / '98se'
            run.mkdir()
            marker = run / 'result.json'
            marker.write_bytes(b'previous reading')
            with patch('run_rdchid.runner', return_value=SimpleNamespace(dir=run)), \
                    patch.dict(os.environ):
                code, stderr = self.invoke(*self.run_args('47400', work))
            self.assertIn('run folder already exists', stderr)
            self.assertIn(code, (1, 4))
            self.assertEqual(b'previous reading', marker.read_bytes())

    def test_missing_preparation_input_is_a_rig_fault(self):
        from run_rdchid import package_names

        class SharedReading:
            def __init__(self, args, profile=None):
                self.dir = args.work / '98se'
                self.shots = self.dir / 'screens'
                self.qimg = 'qemu-img'
                self.boots = []

            def note(self, message):
                pass

        for missing in ('base', 'RDCHID.VXD'):
            with self.subTest(missing=missing), temporary_directory() as temp:
                root = Path(temp)
                base, pkg = root / 'base', root / 'pkg'
                pkg.mkdir()
                if missing != 'base':
                    base.touch()
                for name in package_names('ptr', '98se'):
                    if name != missing:
                        (pkg / name).touch()

                calls = []

                def image_format(tool, image):
                    calls.append(image)
                    with image.open('rb'):
                        return 'raw'

                q = SimpleNamespace(image_format=image_format, new_overlay=lambda *args: None,
                                    sha256_file=lambda path: 'fixture')
                shared = SimpleNamespace(Reading=SharedReading, PROFILES={'98se': {}})
                stdout = io.StringIO()
                with patch.dict(sys.modules, run_e0=shared, qemuguest=q), \
                        patch.object(sys, 'path', sys.path[:]), patch.dict(os.environ), \
                        redirect_stdout(stdout):
                    code, stderr = self.invoke('one', '--leg', 'ptr-98se', '--port', '47400',
                                               '--base', str(base), '--package', str(pkg),
                                               '--work', temp, '--qemu', temp)
                self.assertEqual('', stderr)
                self.assertEqual(4, code, stdout.getvalue())
                self.assertIn('VERDICT RIG-FAULT', stdout.getvalue())
                run = root / '98se'
                saved = json.loads((run / 'result.json').read_bytes())
                self.assertTrue(saved['rig_fault'])
                self.assertIn(missing, saved['error'])
                self.assertEqual([], calls)
                self.assertFalse((run / 'medium').exists())

    def test_rejudge_rejects_unusable_result(self):
        cases = (
            ('missing', None, 'No such file'),
            ('not JSON', b'{invalid', 'Expecting property name'),
            ('wrong shape', b'[]', 'JSON object'),
            ('wrong observations shape', b'{"leg":"ptr-98se","error":"","observations":[]}',
             'observations'),
        )
        with temporary_directory() as temp:
            run = Path(temp)
            saved = run / 'result.json'
            for name, data, reason in cases:
                with self.subTest(name=name):
                    if data is not None:
                        saved.write_bytes(data)
                    check = subprocess.run(
                        [sys.executable, '-B', str(Path(__file__).with_name('run_rdchid.py')),
                         'check', str(run)], capture_output=True, text=True)
                    self.assertEqual(4, check.returncode, check.stderr)
                    self.assertIn(str(saved), check.stderr)
                    self.assertIn(reason, check.stderr)
                    self.assertNotIn('Traceback', check.stderr)
                    self.assertEqual('', check.stdout)

    def test_rejudge_saved_run_without_rewriting_it(self):
        with temporary_directory() as temp:
            run = Path(temp)
            result = json.dumps({'leg': 'cf32-xp', 'error': '', 'observations': {'config': {}},
                                 'checks': {}, 'verdict': 'PASS'}).encode('ascii')
            (run / 'result.json').write_bytes(result)
            for explicit in (True, False):
                with self.subTest(explicit=explicit):
                    capture = ('E0 EXIT report =3\r\n' +
                               block('report', report(guest='xp', explicit=explicit))).encode('ascii')
                    serial = run / 'serial-config.log'
                    serial.write_bytes(capture)
                    stdout = io.StringIO()
                    with redirect_stdout(stdout):
                        code, stderr = self.invoke('check', str(run))
                    self.assertEqual('', stderr)
                    self.assertEqual(1, code)  # Only the saved report was supplied.
                    self.assertIn(('PASS' if explicit else 'FAIL') + ' config.report 3',
                                  stdout.getvalue())
                    self.assertEqual(result, (run / 'result.json').read_bytes())
                    self.assertEqual(capture, serial.read_bytes())
                    self.assertEqual({'result.json', 'serial-config.log'},
                                     {entry.name for entry in run.iterdir()})

    def test_rejudge_requires_guest_window_title_with_original_png(self):
        with temporary_directory() as temp:
            run = Path(temp)
            path = run / 'screens' / 'config-window.png'
            path.parent.mkdir()
            chunk = b'tEXtComment\x00Replacement'
            alternate = (WINDOW_PNG[:-12] + (len(chunk) - 4).to_bytes(4, 'big') + chunk
                         + crc32(chunk).to_bytes(4, 'big') + WINDOW_PNG[-12:])
            proof = {'screenshot': True, 'title': TITLE, 'ocr': True}
            serial = run / 'serial-config.log'
            digest = hashlib.sha256(WINDOW_PNG).hexdigest()
            for name, png, expected_digest, guest_line, expected in (
                ('missing digest', WINDOW_PNG, None, guest_window(),
                 'FAIL config.window Window screenshot SHA-256 missing'),
                ('changed PNG', alternate, digest, guest_window(),
                 'FAIL config.window Window screenshot SHA-256 mismatch'),
                ('matching PNG', WINDOW_PNG, digest, guest_window(),
                 'PASS config.window Guest reported visible foreground title: ' + TITLE),
                ('runner title only', WINDOW_PNG, digest, '', 'NEEDS-PERSON config.window '),
                ('window is hidden', WINDOW_PNG, digest, guest_window(visible=0), 'FAIL config.window '),
                ('window is unfocused', WINDOW_PNG, digest, guest_window(foreground=0),
                 'FAIL config.window '),
                ('different live title', WINDOW_PNG, digest, guest_window('Other window'),
                 'FAIL config.window '),
                ('title in a transferred report', WINDOW_PNG, digest, block('report', guest_window()),
                 'NEEDS-PERSON config.window '),
            ):
                with self.subTest(name=name):
                    path.write_bytes(png)
                    serial.write_text(guest_line, encoding='ascii')
                    evidence = dict(proof)
                    if expected_digest is not None:
                        evidence['screenshot_sha256'] = expected_digest
                    saved = run / 'result.json'
                    before = json.dumps({'leg': 'cf32-xp', 'error': '', 'observations': {
                        'config': evidence}}).encode('ascii')
                    saved.write_bytes(before)
                    stdout = io.StringIO()
                    with redirect_stdout(stdout):
                        _, stderr = self.invoke('check', str(run))
                    self.assertEqual('', stderr)
                    self.assertIn(expected, stdout.getvalue())
                    self.assertEqual(before, saved.read_bytes())

    def test_rejudge_requires_a_readable_window_png(self):
        with temporary_directory() as temp:
            run = Path(temp)
            path = run / 'screens' / 'config-window.png'
            path.parent.mkdir()
            capture = {'screenshot': True, 'title': TITLE,
                       'screenshot_sha256': hashlib.sha256(WINDOW_PNG).hexdigest()}
            result = {'leg': 'cf32-xp', 'error': '', 'observations': {'config': capture}}
            saved = run / 'result.json'
            (run / 'serial-config.log').write_text(guest_window(), encoding='ascii')
            for name, png, status in (
                ('missing', None, 'FAIL'),
                ('empty', b'', 'FAIL'),
                ('invalid signature', b'not a PNG', 'FAIL'),
                ('truncated', WINDOW_PNG[:24], 'FAIL'),
                ('header only', WINDOW_PNG[:33], 'FAIL'),
                ('zero width', WINDOW_PNG[:16] + bytes(4) + WINDOW_PNG[20:], 'FAIL'),
                ('bad checksum', WINDOW_PNG[:-1] + b'\x00', 'FAIL'),
                ('too narrow', window_png(639, 480), 'FAIL'),
                ('too short', window_png(640, 479), 'FAIL'),
                ('flat color', window_png(varied=False), 'FAIL'),
                ('invalid deflate data', window_png(pixels=b'invalid'), 'FAIL'),
                ('incomplete pixels', window_png(pixels=compress(bytes(1921))), 'FAIL'),
                ('invalid filter', window_png(pixels=compress((b'\x05' + bytes(1920)) * 480)), 'FAIL'),
                ('valid', WINDOW_PNG, 'PASS'),
            ):
                with self.subTest(name=name):
                    if png is not None:
                        path.write_bytes(png)
                        capture['screenshot_sha256'] = hashlib.sha256(png).hexdigest()
                    before = json.dumps(result).encode('ascii')
                    saved.write_bytes(before)
                    stdout = io.StringIO()
                    with redirect_stdout(stdout):
                        _, stderr = self.invoke('check', str(run))
                    self.assertEqual('', stderr)
                    self.assertIn(f'{status} config.window ', stdout.getvalue())
                    self.assertEqual(before, saved.read_bytes())

    def test_playback_waits_for_matching_probe_acknowledgement(self):
        from run_rdchid import runner

        for tag, name, acknowledged in (('read', 'tap', True), ('read', 'tap', False),
                                         ('poll', 'keys', True)):
            with self.subTest(tag=tag, name=name, acknowledged=acknowledged):
                begin = 'E0 PROBE-BEGIN ' + name
                serial = [begin, 'E0 WANT ' + name, 'E0 PROBE-BEGIN drag']
                actions = []
                now = 0

                def sleep(seconds):
                    nonlocal now
                    now += seconds
                    if acknowledged and begin not in serial[2:]:
                        self.assertEqual([('key', 'f7')], actions)
                        serial.append(begin)

                class SharedReading:
                    def __init__(self, args, profile=None):
                        self.dir = '.'
                        self.qmp = 0
                        self.layout = 'qwerty'

                    def note(self, message):
                        self.message = message

                q = SimpleNamespace(send_chord=lambda port, key, layout: actions.append(('key', key)),
                                    qmp=lambda port, name, args, timeout: actions.append(('frame', args['value'])))
                shared = SimpleNamespace(Reading=SharedReading, PROFILES={'98se': {}})
                clock = SimpleNamespace(monotonic=lambda: now, sleep=sleep)
                with patch.dict(sys.modules, run_e0=shared, qemuguest=q), \
                        patch.object(sys, 'path', sys.path[:]), patch('run_rdchid.time', clock):
                    reading = runner(SimpleNamespace(guest='98se'))
                    reading.serial_lines = lambda: serial
                    evidence = {'played': []}
                    if acknowledged:
                        reading.perform(tag, name, evidence, 1)
                        if name == 'tap':
                            self.assertEqual([('key', 'f7'), ('frame', '480:480'), ('frame', ''),
                                              ('frame', ''), ('key', 'f8')], actions)
                        else:
                            self.assertEqual(['f7', 'a', 'x', 'z', 'f8'],
                                             [value for kind, value in actions if kind == 'key'])
                            for index, event in enumerate(actions):
                                if event in (('key', 'a'), ('key', 'x'), ('key', 'z')):
                                    kind, frame = actions[index - 1]
                                    self.assertEqual('frame', kind)
                                    self.assertTrue(frame)
                            self.assertEqual([('frame', ''), ('key', 'f8')], actions[-2:])
                        self.assertEqual([name], evidence['played'])
                        self.assertIn('0.250', reading.message)
                    else:
                        with self.assertRaisesRegex(RuntimeError, 'did not acknowledge'):
                            reading.perform(tag, name, evidence, 1)
                        self.assertEqual([('key', 'f7')], actions)
                        self.assertEqual([], evidence['played'])

    def test_batch_waits_for_probe_before_playback_and_capture(self):
        for guest in ('95', '98fe', '98se', 'me'):
            with self.subTest(guest=guest):
                batch = make_phase('read', 'ptr', guest).splitlines()
                want = batch.index('echo E0 WANT scroll-down>COM1')
                self.assertEqual([
                    r'start %RS% probe C:\E0\EVENTS.LOG ' + str(int(guest == '95')),
                    r'%RS% probe-wait C:\E0\PROBE.RDY',
                    'if errorlevel 1 goto fail',
                    'echo E0 WANT scroll-down>COM1',
                    r'%RS% probe-wait C:\E0\PROBE.BEG',
                    'if errorlevel 1 goto fail',
                    'echo E0 PROBE-BEGIN scroll-down>COM1',
                    r'%RS% probe-wait C:\E0\PROBE.END',
                    'if errorlevel 1 goto fail',
                    r'call %XC%:\E0SEND.BAT scroll-down C:\E0\EVENTS.LOG',
                ], batch[want - 3:want + 7])

    def test_window_keys_wait_for_dialogs_and_stop_after_two_retries(self):
        from run_rdchid import runner

        variants = (('98se', 'folder', False, WINDOW_PNG), ('xp', 'folder', False, WINDOW_PNG),
                    ('nt4', 'file', False, WINDOW_PNG), ('98se', 'folder', True, WINDOW_PNG),
                    ('98se', 'folder', False, b''))
        for guest, picker, broken_menu, png in variants:
            with self.subTest(guest=guest, picker=picker, broken_menu=broken_menu):
                with temporary_directory() as temp:
                    root = Path(temp)
                    serial = root / 'serial-config.log'
                    actions, typed = [], []
                    now = 0
                    item = 0
                    app_state = ''
                    menu_open = False
                    report_tries = 0

                    def append(line):
                        with serial.open('a', encoding='ascii') as stream:
                            stream.write(('DSs' if guest == 'nt4' else '') + line + '\n')

                    def set_state(state):
                        nonlocal app_state
                        app_state = state
                        append('E0 UI ' + state)

                    def key(port, chord, layout):
                        nonlocal item, menu_open, report_tries
                        actions.append(chord)
                        if chord == 'alt-f':
                            self.assertEqual(app_state, 'main')
                            menu_open = True
                            item = 0
                        elif chord == 'esc':
                            menu_open = False
                        elif chord == 'down' and menu_open:
                            item += 1
                        elif chord == 'ret' and menu_open:
                            menu_open = False
                            if item == 0:
                                report_tries += 1
                                if not broken_menu and report_tries == 2:
                                    set_state('file')
                            else:
                                set_state(picker if item == 1 else 'quick-saved')
                        elif chord == 'ret' and app_state in ('file', 'folder'):
                            set_state('report-saved' if item == 0 else
                                      'snapshot-saved' if guest == '98se' else 'snapshot-unavailable')
                        elif chord == 'ret' and app_state.endswith(('saved', 'unavailable')):
                            set_state('main')
                        elif chord == 'alt-f4':
                            self.assertEqual(app_state, 'main')
                            set_state('closed')

                    def sleep(seconds):
                        nonlocal now
                        now += seconds
                        if not app_state:
                            set_state('main')

                    class SharedReading:
                        def __init__(self, args, profile=None):
                            self.dir = self.shots = root
                            self.qmp = 0
                            self.layout = 'qwerty'

                        def shot(self, name):
                            (root / (name + '.png')).write_bytes(png)
                            actions.append(name)
                            return True

                        def note(self, message):
                            actions.append(message)

                    append('E0 WANT window')
                    append(r'E0 UI-PATH C:\WINDOWS\Desktop\ZRDCSNAP')
                    q = SimpleNamespace(send_chord=key,
                                        send_text=lambda port, path, layout: typed.append(path),
                                        serial_lines=lambda path: path.read_text('ascii').splitlines())
                    shared = SimpleNamespace(Reading=SharedReading, PROFILES={guest: {}})
                    with patch.dict(sys.modules, {'qemuguest': q, 'run_e0': shared}), \
                            patch('run_rdchid.time', SimpleNamespace(sleep=sleep, monotonic=lambda: now)):
                        reading = runner(SimpleNamespace(guest=guest))
                        reading.serial = serial
                        evidence = {}
                        reading.perform('config', 'window', evidence, 0)
                    self.assertNotIn('title', evidence)
                    self.assertEqual(bool(png), evidence['screenshot'])
                    self.assertEqual(hashlib.sha256(png).hexdigest() if png else None,
                                     evidence.get('screenshot_sha256'))
                    self.assertEqual('config-window', actions[0])
                    self.assertEqual('alt-f4', actions[-1])
                    self.assertEqual(3 if broken_menu else 2, report_tries)
                    self.assertEqual(broken_menu, (root / 'config-save-report-failed.png').exists())
                    if not broken_menu:
                        self.assertEqual(r'C:\RDCRIG\UIREPORT.TXT', typed[0])
                    if picker == 'file':
                        self.assertEqual(r'C:\WINDOWS\Desktop\ZRDCSNAP\RDCHSET.TXT', typed[-1])
                    else:
                        self.assertIn('z', actions)

    def run_medium(self, work, leg, target=None, change=None, outcome='normal'):
        starts = []
        stops = []
        drives = []
        commands = []
        keys = []
        key_events = []
        setup_jobs = []
        qemu_commands = []
        disk_at_start = []
        title = None
        bypass = outcome.startswith('run-')
        stall = outcome in ('stall', 'stall-twice', 'stall-no-end', 'setup-undelivered')
        late_9x = leg.endswith(('-98se', '-me'))
        real_prepare = late_9x or target == 'exec-batch'
        setup_ok = 'E0 SETUP OK 9x'
        shutdown = 'rundll32.exe shell32.dll,SHExitWindowsEx 5'
        boot_medium = None
        typed = None

        def launch_setup_shutdown(command):
            if command != r'C:\E0\E0OFF.BAT' or outcome == 'setup-undelivered':
                return
            install = (boot_medium / 'E0SETUP.BAT').read_text('ascii')
            copy = r'copy %1:\E0OFF.BAT C:\E0\E0OFF.BAT >NUL'
            self.assertLess(install.index(copy), install.index('echo ' + setup_ok))
            batch = (boot_medium / 'E0OFF.BAT').read_text('ascii').splitlines()
            end = batch.index('echo E0 END setup>COM1')
            off = batch.index('echo E0 POWEROFF>COM1')
            self.assertLess(end, off)
            self.assertLess(off, batch.index(shutdown))
            serial = work / guest / 'serial-setup.log'
            with serial.open('ab') as stream:
                stream.write(b'E0 END setup\nE0 POWEROFF\n')
        guest = leg.split('-')[1]
        clock = iter(range(0, 10000, 1000 if outcome == 'timeout' else 1))
        logon_test = outcome.startswith('logon-')
        now = boot_start = 0
        boot_at = None

        def sleep(seconds):
            nonlocal now
            now += seconds

        class SetupRetry(Exception):
            pass

        class SharedReading:
            def __init__(self, args, profile=None):
                self.dir = args.work / args.guest
                self.qmp = args.port
                self.layout = 'qwerty'
                self.qimg = 'qemu-img'
                self.shots = self.dir / 'screens'
                self.boots = []
                self.boot_sampler = SimpleNamespace(join=lambda: None)

            def qemu_args(self, tag):
                return ['-name', 'e0', '-drive', 'if=none,id=hd0,file=disk.qcow2',
                        '-drive', 'if=none,id=md0,format=raw,file=fat:16:' + self.medium,
                        '-action', 'reboot=shutdown',
                        '-device', 'qemu-xhci,id=xh,p2=4,p3=0']

            def start(self, tag):
                nonlocal boot_medium, title, boot_start, boot_at
                boot_medium = Path(self.medium)
                boot_start = now
                boot_at = 30 if outcome == 'logon-ready' else None
                title = 'Run' if outcome == 'run-visible' else 'desktop'
                starts.append(tag)
                job = Path(self.medium, 'JOB.BAT')
                setup_jobs.append(job.read_text('ascii') if job.exists() else None)
                disk = Path(self.disk)
                disk_at_start.append(disk.read_bytes())
                disk.write_bytes(disk.read_bytes() + b' ' + tag.encode('ascii'))
                serial = self.dir / f'serial-{tag}.log'
                if tag == 'setup':
                    lines = ('DSsDSsE0 SETUP OK nt\n' if guest == 'nt4' and outcome != 'nt4-no-answer'
                             else 'E0 SETUP OK 9x\n' if guest != 'nt4' and outcome != 'run-no-setup' else '')
                    if guest == '98fe':
                        lines += 'E0 END setup\nE0 POWEROFF\n'
                elif logon_test and tag == target:
                    lines = ''
                else:
                    lines = ('' if stall and tag == target and outcome == 'stall-no-end'
                             else f'E0 END {tag}\n')
                    if tag == 'identity' and outcome != 'logon-unset':
                        lines = 'E0 CHECK identity PASS\n' + lines
                    lines += 'E0 POWEROFF\n' + block('log', f'boot {len(starts)}')
                    if guest == 'nt4':
                        lines = 'DSs' + lines.replace('\nE0 ', '\nDSsE0 ')
                serial.write_bytes(lines.encode('ascii'))
                self.boots.append(tag)
                argv = self.qemu_args(tag)
                qemu_commands.append(argv)
                drives.append([arg for arg in argv if 'id=md0,' in arg][0])
                return SimpleNamespace(poll=lambda: None, returncode=0)

            def setup_boot(self):
                proc = self.start('setup')
                try:
                    if late_9x:
                        command = r'D:\E0SETUP.BAT D' if outcome == 'run-other' else shutdown
                        if self.run_box(command) is False:
                            raise RuntimeError('shut down command withheld after the set-up')
                        if not self.wait_off(proc):
                            raise RuntimeError('the guest did not switch off after the set-up')
                finally:
                    stop(proc, self.qmp)

            def run_box(self, command):
                commands.append(('shared', command))
                if bypass or (guest == 'me' and stall and target == 'setup'):
                    return False
                launch_setup_shutdown(command)
                return True

            def read_setup_boot(self, tag):
                proc = self.start(tag)
                try:
                    if leg == 'ptr-95' and tag == 'setup':
                        raise SetupRetry('retry setup')
                    if outcome == 'exception' and tag == target:
                        raise RuntimeError('setup stopped')
                finally:
                    stop(proc, self.qmp)

            def wait_off(self, proc):
                tag = starts[-1]
                if stall and tag == target and (outcome == 'stall-twice' or starts.count(tag) == 1):
                    Path(self.dir, f'poweroff-regs-{tag}-60.txt').write_bytes(b'registers')
                    return False
                return True

            def setup_watcher(self):
                return self.setup_watch_class()

            def setup_watch_class(self, *args):
                return SimpleNamespace(capture=lambda: title,
                                       escape98=lambda: keys.append('wizard') or False)

            def enable_fault_recording(self, watcher):
                return watcher

            def track_usbd(self, watcher):
                pass

            def wait_desktop(self, proc, minimum, maximum):
                return outcome != 'exception'

            def nt4_logon(self, name):
                pass

            def shot(self, name):
                Path(self.shots, name + '.png').write_bytes(b'screenshot')

            def note(self, message):
                commands.append(('note', message))
                if logon_test:
                    with (self.dir / 'host.log').open('a', encoding='ascii') as stream:
                        print(message, file=stream)

        def prepare(read):
            package = Path(read.medium, 'PKG')
            package.mkdir(parents=True)
            (package / 'RDCHID.VXD').write_bytes(b'driver')
            Path(read.medium, 'E0SETUP.BAT').write_bytes(b'setup')
            Path(read.disk).write_bytes(b'overlay')
            Path(read.shots).mkdir()

        def stop(proc, port):
            tag = starts[-1]
            stops.append(tag)
            if tag == target:
                medium = work / leg.split('-')[1] / 'medium'
                if change == 'remove':
                    (medium / 'PKG' / 'RDCHID.VXD').unlink()
                elif change == 'replace':
                    (medium / 'E0SETUP.BAT').write_bytes(b'other')
                elif change == 'add':
                    (medium / 'PKG' / 'ADDED.TXT').write_bytes(b'new file')

        def serial_lines(path):
            tag = path.stem.removeprefix('serial-')
            if outcome == 'exception' and tag == target:
                raise OSError('serial capture failed')
            if logon_test and tag == target and boot_at is not None:
                elapsed = now - boot_start
                if elapsed >= boot_at:
                    lines = 'E0 BOOT 9x\n'
                    if elapsed >= boot_at + 30:
                        lines += f'E0 END {tag}\nE0 POWEROFF\n'
                    path.write_bytes(lines.encode('ascii'))
            return [line for line in path.read_text('ascii').splitlines() if line.startswith('E0 ')]

        def send_chord(port, chord, layout):
            nonlocal title, boot_at
            keys.append(chord)
            if logon_test and starts[-1] == target:
                key_events.append((now - boot_start, chord))
                if outcome == 'logon-second' and len(key_events) == 2:
                    boot_at = now - boot_start
            if outcome != 'run-no-title' and chord == 'r' and keys[-2:] == ['ctrl-esc', 'r']:
                title = 'Run'
            if chord == 'ret':
                launch_setup_shutdown(typed)

        def send_text(port, command, layout):
            nonlocal typed
            typed = command
            commands.append(('typed', command))

        q = SimpleNamespace(stop_qemu=stop, serial_lines=serial_lines, send_chord=send_chord,
                            send_text=send_text,
                            new_overlay=lambda tool, base, fmt, disk: Path(disk).write_bytes(b'overlay'),
                            image_format=lambda tool, base: 'raw',
                            sha256_file=lambda path: hashlib.sha256(path.read_bytes()).hexdigest())
        screens = SimpleNamespace(titlebar=lambda screen: screen if screen == 'Run' else None)
        shared = SimpleNamespace(Reading=SharedReading, PROFILES={'98se': {}, 'me': {}, 'xp': {}}, screens=screens)

        class EarlyReading(SharedReading):
            def setup_boot(self):
                try:
                    self.read_setup_boot('setup')
                except SetupRetry:
                    self.read_setup_boot('setup-2')

            def qemu_args(self, tag):
                argv = super().qemu_args(tag)
                return argv[:-2]

        from run_rdchid import HERE, package_names, runner

        stage = work / 'stage-inputs'
        if real_prepare:
            guest_files = stage / 'rig' / 'guests' / 'guest'
            guest_files.mkdir(parents=True)
            (guest_files / 'E0SEND.BAT').write_bytes(b'fixture\r\n')
            if guest == 'nt4':
                nt4_files = stage / 'nt4'
                nt4_files.mkdir()
                for name in ('E0SETUP4.CMD', 'E0POLL4.CMD', 'E0SETNT4.REG', 'RDCOFF.EXE'):
                    (nt4_files / name).write_bytes(b'fixture\r\n')
            elif guest == 'xp':
                for name in ('E0SETUP.CMD', 'E0POLL.CMD', 'E0RUN.VBS'):
                    (guest_files / name).write_bytes(b'fixture\r\n')
            else:
                (guest_files / 'E0SETUP.BAT').write_bytes(
                    b'@echo off\r\necho E0 SETUP OK 9x>COM1\r\n:fail\r\n')
                for name in ('E0POLL.BAT', 'E0SETUP.REG'):
                    (guest_files / name).write_bytes(b'fixture\r\n')
            for name in ('RDLEG.BAT', 'RDEXEC.BAT'):
                shutil.copyfile(HERE / name, stage / name)
            package = stage / 'pkg'
            package.mkdir()
            for name in package_names(leg.split('-')[0], guest):
                (package / name).write_bytes(b'package input')

        def fake_runner(args):
            if real_prepare:
                args.package = package
                args.base = stage / 'base'
                args.base.touch()
            read = runner(args)
            if not real_prepare:
                read.prepare = lambda: prepare(read)
            read.nt4_logon = lambda name: None
            read.nt4_run = lambda command: commands.append(('nt4', command))
            return read

        stdout = io.StringIO()
        early = SimpleNamespace(Plat=EarlyReading, run_e0=shared, q=q, FE_HARDWARE=[],
                                fe_e9x=lambda data: data.replace(b'echo E0 ', b'RDE9X ').replace(b'>COM1', b''))
        self.activity = SimpleNamespace(commands=commands, keys=keys, setup_jobs=setup_jobs,
                                        disk_at_start=disk_at_start, key_events=key_events,
                                        qemu_commands=qemu_commands)
        fake_time = SimpleNamespace(monotonic=lambda: now if logon_test else next(clock), sleep=sleep)
        with patch.dict(sys.modules, run_e0=shared, qemuguest=q, plat9x_rig=early), \
                patch.object(sys, 'path', sys.path[:]), patch.dict(os.environ), \
                patch('run_rdchid.HERE', stage if real_prepare else HERE), \
                patch('run_rdchid.runner', side_effect=fake_runner), \
                patch('run_rdchid.LEGS', (*LEGS, leg)), patch('run_rdchid.time', fake_time), \
                patch('run_rdchid.judge', return_value={}), redirect_stdout(stdout):
            args = self.run_args('47400', work)
            code, stderr = self.invoke(*args[:2], leg, *args[3:])
        self.assertEqual('', stderr)
        saved = work / leg.split('-')[1] / 'result.json'
        return code, stdout.getvalue(), json.loads(saved.read_bytes()), starts, stops, drives

    def test_9x_logon_accepts_the_second_enter(self):
        for guest in ('98se', 'me', '98fe', '95'):
            with self.subTest(guest=guest), temporary_directory() as temp:
                work = Path(temp)
                code, stdout, _, starts, stops, _ = self.run_medium(
                    work, 'cf32-' + guest, 'config', outcome='logon-second')
                self.assertEqual(0, code, stdout)
                self.assertEqual(starts, stops)
                self.assertEqual([(45, 'ret'), (65, 'ret')], self.activity.key_events)
                injected = [key for key in self.activity.keys if key != 'wizard']
                self.assertEqual(['ret', 'ret'], injected)
                self.assertFalse(any(kind == 'typed' for kind, _ in self.activity.commands))
                log = (work / guest / 'host.log').read_text('ascii')
                for attempt in (1, 2):
                    self.assertIn(f'config: sent Enter for Windows logon (attempt {attempt})', log)

    def test_9x_logon_skips_enter_if_the_boot_marker_arrives(self):
        with temporary_directory() as temp:
            code, stdout, _, _, _, _ = self.run_medium(
                Path(temp), 'cf32-98se', 'config', outcome='logon-ready')
            self.assertEqual(0, code, stdout)
            self.assertEqual([], self.activity.keys)

    def test_9x_logon_limits_enter_and_saves_the_timeout_screen(self):
        with temporary_directory() as temp:
            work = Path(temp)
            code, _, result, starts, stops, _ = self.run_medium(
                work, 'cf32-98se', 'config', outcome='logon-timeout')
            self.assertEqual(1, code)
            self.assertEqual('config: timed out waiting for the guest', result['error'])
            self.assertEqual(starts, stops)
            self.assertTrue((work / '98se' / 'screens' / 'config-timeout.png').is_file())
            self.assertEqual([(seconds, 'ret') for seconds in range(45, 146, 20)],
                             self.activity.key_events)

    def test_9x_logon_skips_other_boots(self):
        cases = (('cf32-98se', 'identity', 'logon-timeout'),
                 ('cf32-98se', 'config', 'logon-unset'),
                 ('ptr-98se', 'read', 'logon-timeout'),
                 ('cf32-xp', 'config', 'logon-timeout'),
                 ('cf32-nt4', 'config', 'logon-timeout'))
        for leg, tag, outcome in cases:
            with self.subTest(leg=leg, tag=tag), temporary_directory() as temp:
                code, _, result, _, _, _ = self.run_medium(Path(temp), leg, tag, outcome=outcome)
                self.assertEqual(1, code)
                self.assertEqual(f'{tag}: timed out waiting for the guest', result['error'])
                self.assertEqual([], self.activity.keys)

    def test_nt4_prefixed_serial(self):
        raw = ('DSsDSsE0 SETUP OK nt\nDSsE0 EXIT report =3 \nDSsE0 LOG-BEGIN report\n'
               'log body mentions E0 END config\nlog body mentions E0 BOOT nt\n'
               'DSsE0 LOG-END report\nDSsE0 END config\nE0 odd E0 BOOT nt\n')
        boot = Capture(raw)
        self.assertTrue(boot.has('E0 SETUP OK nt'))
        self.assertTrue(boot.has('E0 END config'))
        self.assertFalse(boot.has('E0 BOOT nt'))
        self.assertEqual(3, boot.exit('report'))
        self.assertEqual('log body mentions E0 END config\nlog body mentions E0 BOOT nt',
                         boot.block('report'))
        boot = Capture(raw.replace('DSsE0 END config\n', ''))
        self.assertFalse(boot.has('E0 END config'))

    def test_nt4_setup_and_phase_read_prefixed_serial(self):
        with temporary_directory() as temp:
            code, stdout, _, starts, _, _ = self.run_medium(Path(temp), 'cf32-nt4')
            self.assertEqual(0, code, stdout)
            self.assertEqual(['setup', 'identity', 'config'], starts)
            self.assertIn(('nt4', r'D:\RDCOFF.EXE off'), self.activity.commands)

    def test_cf32_switch_launcher_uses_helper_only_on_nt4(self):
        for guest in ('nt4', 'xp', '98se'):
            with self.subTest(guest=guest), temporary_directory() as temp:
                work = Path(temp)
                code, stdout, _, _, _, _ = self.run_medium(work, 'cf32-' + guest, 'exec-batch')
                self.assertEqual(0, code, stdout)
                batch = (work / guest / 'medium' / 'RDEXEC.BAT').read_text('ascii').splitlines()
                launcher = '%RS% run' if guest == 'nt4' else 'start /w'
                check = batch.index('if errorlevel 4 goto unexpected')
                self.assertEqual(launcher + r' C:\RDCRIG\RDCHCF32.EXE %2 %3', batch[check - 1])

    def test_nt4_logon_stops_at_the_boot_marker(self):
        for boots_after, expected in ((0, ['ret']), (10, ['ret']), (31, ['ret', 'ret'])):
            with self.subTest(boots_after=boots_after):
                pressed, clock = [], [0]

                def booted():
                    return pressed[-1] == 'ret' and clock[0] >= 3 + boots_after

                def sleep(seconds):
                    clock[0] += seconds

                nt4_logon('Administrator', pressed.append, pressed.append, booted, sleep)
                self.assertEqual(['ctrl-alt-delete', 'alt-u', 'home', 'shift-end', 'Administrator',
                                  *expected], pressed)
                self.assertLess(clock[0], 63)

    def test_nt_batches_do_not_use_copy_y(self):
        # COPY in Windows NT 4.0 refuses /Y, and a batch never asks before it overwrites.
        for family, guest in (('cf32', 'nt4'), ('cf32', 'xp')):
            for tag in phase_plan(family, guest):
                with self.subTest(guest=guest, tag=tag):
                    self.assertNotIn('copy /y', make_phase(tag, family, guest).lower())

    def test_nt4_setup_timeout_saves_screen(self):
        with temporary_directory() as temp:
            code, stdout, _, _, _, _ = self.run_medium(Path(temp), 'cf32-nt4', outcome='nt4-no-answer')
            self.assertIn('NT4 poller setup gave no confirmation', stdout)
            self.assertEqual(1, code)
            self.assertTrue((Path(temp) / 'nt4' / 'screens' / 'setup-no-answer.png').is_file())

    def test_98se_me_recovers_with_start_run_for_shutdown_only(self):
        for guest in ('98se', 'me'):
            with self.subTest(guest=guest), \
                    temporary_directory() as temp:
                code, stdout, _, _, _, _ = self.run_medium(Path(temp), 'ptr-' + guest,
                                                          outcome='run-fallback')
                self.assertEqual(0, code, stdout)
                self.assertEqual(['ctrl-esc', 'r', 'home', 'shift-end', 'ret'], self.activity.keys)
                self.assertIn(('typed', r'C:\E0\E0OFF.BAT'), self.activity.commands)
                self.assertTrue(any(kind == 'note' and 'Start, Run' in line
                                    for kind, line in self.activity.commands))

    def test_shutdown_fallback_checks_marker_title_and_try_limit(self):
        for outcome, tries in (('run-visible', 0), ('run-no-setup', 0),
                               ('run-other', 0), ('run-no-title', 3)):
            with self.subTest(outcome=outcome), \
                    temporary_directory() as temp:
                code, stdout, _, _, _, _ = self.run_medium(Path(temp), 'ptr-98se', outcome=outcome)
                self.assertEqual(1, code, stdout)
                self.assertIn('shut down command withheld after the set-up', stdout)
                self.assertEqual(['ctrl-esc', 'r'] * tries, self.activity.keys)
                self.assertFalse(any(kind == 'typed' for kind, _ in self.activity.commands))

    def test_98fe_setup_job_is_on_medium_for_setup_only(self):
        with temporary_directory() as temp:
            code, stdout, _, starts, _, _ = self.run_medium(Path(temp), 'ptr-98fe')
            self.assertEqual(0, code, stdout)
            self.assertEqual(['setup', 'stage', 'read'], starts)
            job, *later = self.activity.setup_jobs
            self.assertIsNotNone(job)
            self.assertIn(r'call D:\E0SETUP.BAT D', job)
            restart = 'rundll32.exe shell32.dll,SHExitWindowsEx 6'
            self.assertIn(restart, job.splitlines())
            for tag in ('stage', 'read'):
                self.assertEqual(restart, make_phase(tag, 'ptr', '98fe').splitlines()[-1])
            for argv in self.activity.qemu_commands:
                self.assertEqual('reboot=shutdown', argv[argv.index('-action') + 1])
            self.assertLess(job.index('call '), job.index('RDE9X '))
            self.assertEqual([None, None], later)
            self.assertNotIn('ret', self.activity.keys)
            self.assertIn('wizard', self.activity.keys)

    def test_poweroff_stall_retries_completed_boot_from_saved_overlay(self):
        for guest, tag in (('98se', 'stage'), ('me', 'read'), ('98fe', 'setup'),
                           ('98se', 'setup'), ('me', 'setup')):
            with self.subTest(guest=guest), \
                    temporary_directory() as temp:
                run = Path(temp) / guest
                code, stdout, result, starts, stops, _ = self.run_medium(
                    Path(temp), 'ptr-' + guest, tag, outcome='stall')
                self.assertEqual(0, code, stdout)
                self.assertEqual(2, starts.count(tag))
                self.assertEqual(starts, stops)
                i = starts.index(tag)
                self.assertEqual(*self.activity.disk_at_start[i:i + 2])
                stall, = result['poweroff_stall']
                self.assertEqual(tag, stall['tag'])
                self.assertIs(tag == 'read', stall['rdchid_installed'])
                self.assertTrue(stall['registers'])
                for name in stall['registers'] + [stall['screenshot']]:
                    self.assertIn(tag + '-stall1', name)
                    self.assertTrue((run / name).is_file())
                installed = 'yes' if tag == 'read' else 'no'
                note = f'NOTE poweroff-stall {tag} rdchid {installed}'
                self.assertIn(note, stdout)
                output = io.StringIO()
                with redirect_stdout(output), patch('run_rdchid.judge', return_value={}) as rejudge:
                    self.assertEqual(0, record_result(run, result, save=False))
                judged = rejudge.call_args.args[1]
                self.assertNotIn(tag + '-stall1', judged)
                if tag != 'setup':
                    self.assertEqual(f'boot {i + 2}', judged[tag].block('log'))
                self.assertIn(note, output.getvalue())
                first_serial = (run / f'serial-{tag}-stall1.log').read_text('ascii')
                self.assertIn(f'E0 END {tag}\nE0 POWEROFF\n', first_serial)
                if tag != 'setup':
                    first_log = run / 'evidence' / (tag + '-stall1') / 'log.txt'
                    final_log = run / 'evidence' / tag / 'log.txt'
                    self.assertEqual(f'boot {i + 1}'.encode('ascii'), first_log.read_bytes())
                    self.assertEqual(f'boot {i + 2}'.encode('ascii'), final_log.read_bytes())

    def test_setup_without_guest_shutdown_confirmation_is_not_a_stall(self):
        for guest in ('98se', 'me'):
            with self.subTest(guest=guest), \
                    temporary_directory() as temp:
                code, stdout, result, starts, stops, _ = self.run_medium(
                    Path(temp), 'ptr-' + guest, 'setup', outcome='setup-undelivered')
                self.assertEqual(1, code, stdout)
                self.assertIn('the guest did not switch off after the set-up', result['error'])
                self.assertEqual(['setup'], starts)
                self.assertEqual(starts, stops)
                self.assertNotIn('poweroff_stall', result)
                run = Path(temp) / guest
                self.assertEqual('E0 SETUP OK 9x\n', (run / 'serial-setup.log').read_text('ascii'))
                self.assertFalse((run / 'serial-setup-stall1.log').exists())

    def test_poweroff_retry_stops_after_second_stall_or_without_end(self):
        for outcome, trials in (('stall-twice', 2), ('stall-no-end', 1)):
            with self.subTest(outcome=outcome), \
                    temporary_directory() as temp:
                code, stdout, result, starts, _, _ = self.run_medium(
                    Path(temp), 'ptr-98se', 'stage', outcome=outcome)
                self.assertEqual(1, code, stdout)
                self.assertEqual(['setup'] + ['stage'] * trials, starts)
                self.assertIn('guest did not finish shutdown', result['error'])
                self.assertEqual(2 if trials == 2 else 0, len(result.get('poweroff_stall', [])))

    def assert_medium_fault(self, run, tag, name, expected_boots):
        code, stdout, result, starts, stops, _ = run
        self.assertEqual(4, code, stdout)
        self.assertIn('VERDICT RIG-FAULT', stdout)
        self.assertIs(result['rig_fault'], True)
        self.assertEqual('RIG-FAULT', result['verdict'])
        self.assertEqual(f'rig: the medium changed during {tag}: {name}', result['error'])
        self.assertEqual(expected_boots, starts)
        self.assertEqual(starts, stops)

    def test_medium_added_file_is_a_rig_fault(self):
        for outcome in ('normal', 'timeout', 'exception'):
            with self.subTest(outcome=outcome), temporary_directory() as temp:
                run = self.run_medium(Path(temp), 'ptr-98se', 'stage', 'add', outcome)
                self.assert_medium_fault(run, 'stage', 'PKG/ADDED.TXT', ['setup', 'stage'])

    def test_medium_loss_overrides_read_timeout(self):
        with temporary_directory() as temp:
            run = self.run_medium(Path(temp), 'ptr-98se', 'stage', 'remove', 'timeout')
            self.assert_medium_fault(run, 'stage', 'PKG/RDCHID.VXD', ['setup', 'stage'])

    def test_medium_content_change_on_read_return_or_exception(self):
        for outcome in ('normal', 'exception'):
            with self.subTest(outcome=outcome), \
                    temporary_directory() as temp:
                run = self.run_medium(Path(temp), 'ptr-98se', 'stage', 'replace', outcome)
                self.assert_medium_fault(run, 'stage', 'E0SETUP.BAT', ['setup', 'stage'])

    def test_medium_loss_during_setup_stops_the_run(self):
        for leg, outcome in (('ptr-98se', 'normal'), ('ptr-95', 'normal'),
                             ('cf32-nt4', 'exception')):
            with self.subTest(leg=leg), \
                    temporary_directory() as temp:
                run = self.run_medium(Path(temp), leg, 'setup', 'remove', outcome)
                self.assert_medium_fault(run, 'setup', 'PKG/RDCHID.VXD', ['setup'])

    def test_unchanged_medium_preserves_success(self):
        with temporary_directory() as temp:
            code, stdout, result, starts, stops, _ = self.run_medium(Path(temp), 'ptr-98se')
            self.assertEqual(0, code, stdout)
            self.assertEqual('PASS', result['verdict'])
            self.assertFalse(result.get('rig_fault', False))
            self.assertEqual(['setup', 'stage', 'read'], starts)
            self.assertEqual(starts, stops)

    def test_vvfat_medium_uses_snapshot(self):
        with temporary_directory() as temp:
            _, _, _, _, _, drives = self.run_medium(Path(temp), 'ptr-98se')
            self.assertEqual(3, len(drives))
            for drive in drives:
                self.assertIn('snapshot=on', drive.split(','))

    def test_rejudge_preserves_saved_rig_fault(self):
        with temporary_directory() as temp:
            run = Path(temp)
            saved = run / 'result.json'
            data = json.dumps({'leg': 'ptr-98se', 'error': 'rig: the medium changed during setup: E0SETUP.BAT',
                               'observations': {}, 'rig_fault': True, 'verdict': 'RIG-FAULT'}).encode('ascii')
            saved.write_bytes(data)
            stdout = io.StringIO()
            with redirect_stdout(stdout):
                code, stderr = self.invoke('check', str(run))
            self.assertEqual('', stderr)
            self.assertEqual(4, code, stdout.getvalue())
            self.assertIn('VERDICT RIG-FAULT', stdout.getvalue())
            self.assertEqual(data, saved.read_bytes())

    def test_staged_package_matches_both_launchers_for_each_leg(self):
        self.check_staged_package()

    def test_leg_dryrun_accepts_apostrophe_in_stage_path(self):
        self.check_staged_package(stage_name="test's stage", reading='ptr-98se')

    def check_staged_package(self, stage_name='stage', reading=None):
        import stage as stager
        from run_rdchid import package_names

        powershell = shutil.which('powershell.exe') or shutil.which('pwsh')
        if not powershell:
            self.skipTest('PowerShell is unavailable')

        with temporary_directory() as temp:
            root = Path(temp)
            shared = root / 'shared'
            worktree = root / 'worktree'
            qemu = root / 'qemu'
            staged = root / stage_name
            model = root / 'model'
            bases = root / 'bases'
            common = ('run_e0.py', 'qemuguest.py', 'screens.py', 'guest/E0SEND.BAT',
                      'guest/E0SETUP.BAT', 'guest/E0SETUP.REG', 'guest/E0POLL.BAT')
            inputs = {
                worktree / 'out/9x': ('RDCHID.VXD', 'RDCMOU.DRV', 'RDCWHL.EXE'),
                worktree / 'out/win32': ('RDCHCF32.EXE',),
                shared / 'pkg/9x': ('PLAT.VXD', 'WIN4G.VXD', 'PLATDEV.INF'),
                shared / 'rig/guests': (*common, 'guest/E0SETUP.CMD', 'guest/E0POLL.CMD',
                                        'guest/E0RUN.VBS'),
                shared / 'rig95/guests': (*common, 'rig98/rig98_plan.py'),
                shared / 'rig95/ref95': ('desktop-95.png', 'closing-e0poll.png',
                                         'terminated-e0poll.png'),
                shared / 'rig95/ref98': (),
                shared / 'rig95': ('plat9x_rig.py', 'wizard95.json', 'wizard98.json', 'RDE9X.COM'),
                shared / 'rig/i2c': ('E0SETUP4.CMD', 'E0POLL4.CMD', 'E0SETNT4.REG'),
                shared / 'rig/tools': ('RDCOFF.EXE',),
                model: ('qemu-system-x86_64.exe', 'qemu-img.exe', 'pc-bios/bios-256k.bin'),
                bases: tuple(stager.BASES.values()),
            }
            for folder, names in inputs.items():
                folder.mkdir(parents=True, exist_ok=True)
                for name in names:
                    path = folder / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.touch()

            original = (stager.HERE.parents[2] / 'src/win32/setupallow.h').read_bytes()
            header = worktree / 'src/win32/setupallow.h'
            header.parent.mkdir(parents=True)
            alternate = original.replace(b'"%SystemRoot%"', b'"%AlternateRoot%"')
            self.assertNotEqual(original, alternate)
            header.write_bytes(original if reading else alternate)

            def build_helper(command, *, cwd, env, check):
                (cwd / 'RDCSTAGE.EXE').touch()

            digest = hashlib.sha256(b'').hexdigest()
            args = SimpleNamespace(stage=staged, shared=shared, worktree=worktree,
                                   watcom=root / 'watcom', model=model, qemu=qemu,
                                   vm=root, bases=bases, remote_root=root)
            with patch.object(stager, 'QEMU_SHA', digest), \
                    patch.object(stager.subprocess, 'run', build_helper), redirect_stdout(io.StringIO()):
                stager.stage(args)
            self.assertEqual(header.read_bytes(), (staged / 'setupallow.h').read_bytes(),
                             'staged allow-list must come from the client worktree')
            staged_files = {path.name for path in (staged / 'pkg').iterdir() if path.is_file()}
            script = staged / 'leg.ps1'
            script.write_text(script.read_text('ascii').replace(stager.QEMU_SHA, digest),
                              encoding='ascii')

            env = {key: value for key, value in os.environ.items()
                   if not key.upper().startswith(('RDC_WINHID_', 'GUESTQ_'))}
            env.update(GUESTQ_DRYRUN='1', GUESTQ_PORTBASE='0', TEMP=temp, TMP=temp,
                       RDC_WINHID_PYTHON=sys.executable)
            for leg in ((reading,) if reading else tuple(leg for leg in LEGS if leg != 'smbxp')):
                with self.subTest(leg=leg):
                    required = set(package_names(*leg.split('-', 1)))
                    self.assertLessEqual(required, staged_files)
                    dry = subprocess.run(
                        [powershell, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                         '-File', str(script), leg],
                        cwd=temp, env=env, capture_output=True, text=True, timeout=30,
                        creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                    missing = re.findall(r'^missing: .*/pkg/([^\r\n]+)', dry.stdout, re.M)
                    self.assertEqual([], missing, dry.stdout)
                    self.assertEqual(0, dry.returncode, dry.stdout + dry.stderr)
                    hashed = re.findall(r'^[0-9a-f]{64} (\S+)$', dry.stdout, re.M)
                    self.assertCountEqual(required, hashed)

    def test_leg_run_folder_beside_stage(self):
        powershell = shutil.which('powershell.exe') or shutil.which('pwsh')
        if not powershell:
            self.skipTest('PowerShell is unavailable')
        here = Path(__file__).resolve().parent
        with temporary_directory() as temp:
            root = Path(temp)
            stage = root / 'stage'
            stage.mkdir()
            # Exercise preflight with an empty QEMU fixture and its matching hash.
            real_hash = 'd41f41b9445e3834b26e76e344e714a8cf44302ddab06fd8ca91a003b0e9f17c'
            script = (here / 'leg.ps1').read_text(encoding='ascii')
            (stage / 'leg.ps1').write_text(
                script.replace(real_hash, hashlib.sha256(b'').hexdigest()), encoding='ascii')
            for name in ('base.qcow2', 'qemu/qemu-system-x86_64.exe', 'qemu/qemu-img.exe',
                         'qemu/pc-bios/bios-256k.bin', 'run_rdchid.py', 'judge.py',
                         'RDLEG.BAT', 'RDEXEC.BAT', 'rig/guests/run_e0.py',
                         'rig/guests/qemuguest.py', 'rig/guests/screens.py',
                         'rig/guests/guest/E0SEND.BAT', 'rig/guests/guest/E0SETUP.BAT',
                         'rig/guests/guest/E0SETUP.REG', 'rig/guests/guest/E0POLL.BAT',
                         'pkg/RDCSTAGE.EXE', 'pkg/RDCHCF32.EXE', 'pkg/RDCHID.VXD',
                         'pkg/RDCMOU.DRV', 'pkg/RDCWHL.EXE', 'setupallow.h'):
                path = stage / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            stub = root / 'python.ps1'
            # The dry run only loads the runner's modules.
            stub.write_text("$i = [Array]::IndexOf($args, '--work')\n"
                            "if ($i -lt 0) { exit 0 }\n"
                            "New-Item -ItemType Directory -Path (Join-Path $args[$i + 1] '98se') | Out-Null\n"
                            "exit 4\n", encoding='ascii')
            env = {key: value for key, value in os.environ.items()
                   if not key.upper().startswith(('RDC_WINHID_', 'GUESTQ_'))}
            env.update(GUESTQ_ID='medium-test', TEMP=temp, TMP=temp,
                       RDC_WINHID_VM=temp, RDC_WINHID_BASES=temp,
                       RDC_WINHID_BASE_98SE=str(stage / 'base.qcow2'),
                       RDC_WINHID_PYTHON=str(stub), RDC_WINHID_QEMU_DIR=str(stage / 'qemu'))
            command = [powershell, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                       '-File', str(stage / 'leg.ps1'), 'ptr-98se']
            options = dict(cwd=temp, capture_output=True, text=True, timeout=30,
                           creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
            dry = subprocess.run(command, env=dict(env, GUESTQ_DRYRUN='1'), **options)
            self.assertEqual(0, dry.returncode, dry.stdout + dry.stderr)
            self.assertIn('dry run ok', dry.stdout)
            self.assertFalse((root / 'runs').exists())
            run = subprocess.run(command, env=env, **options)
            self.assertEqual(4, run.returncode, run.stdout + run.stderr)
            expected = root / 'runs' / 'medium-test' / '98se'
            self.assertIn('results ' + expected.as_posix(), run.stdout.replace('\\', '/'))
            self.assertTrue(expected.is_dir())
            self.assertFalse((stage / 'work').exists())

    def test_leg_dryrun_requires_paths_without_site(self):
        powershell = shutil.which('powershell.exe') or shutil.which('pwsh')
        if not powershell:
            self.skipTest('PowerShell is unavailable')
        here = Path(__file__).resolve().parent
        with temporary_directory() as temp:
            leg = Path(temp) / 'leg.ps1'
            shutil.copyfile(here / leg.name, leg)
            env = {key: value for key, value in os.environ.items()
                   if not key.upper().startswith(('RDC_WINHID_', 'GUESTQ_'))}
            env.update(GUESTQ_DRYRUN='1', TEMP=temp, TMP=temp)
            for missing, overrides in (('VM', {}), ('BASES', {'RDC_WINHID_VM': temp})):
                with self.subTest(missing=missing):
                    run = subprocess.run(
                        [powershell, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                         '-File', str(leg), 'ptr-98se'],
                        env={**env, **overrides}, cwd=temp, capture_output=True, text=True,
                        timeout=30, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                    self.assertEqual(4, run.returncode, run.stdout + run.stderr)
                    self.assertIn(f'missing: RDC_WINHID_{missing} or GUESTQ_RROOT', run.stdout)


class JudgeTest(unittest.TestCase):
    def assert_pass(self, leg, boots):
        checks = judge(leg, boots)
        self.assertTrue(checks)
        self.assertEqual([], [name for name, row in checks.items() if row['status'] != 'PASS'])
        return checks

    def test_loaded_report_rejects_unavailable_log(self):
        boot = reading(LOG)
        saved = boot.block('report')
        start = saved.index('RDCHID.VXD log level: 1', saved.index('\nDrivers and logs\n'))
        end = saved.index('\n\nSettings\n', start)
        for marker in (LIMIT, 'RDCHID.VXD is not loaded.'):
            with self.subTest(marker=marker):
                changed = saved[:start] + marker + saved[end:] + ', Drivers and logs'
                changed = changed.replace('Incomplete: Coexistence, Drivers and logs',
                                          'Incomplete: Drivers and logs, Coexistence')
                if marker != LIMIT:
                    changed = changed.replace('Version: 1.0\nState: loaded\n', '')
                serial = boot.serial.replace(block('report', saved), block('report', changed))
                self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(serial)})['read.report']['status'])

    def test_system_requires_smbios_evidence_and_matching_incomplete(self):
        unavailable = 'SMBIOS maker, model or BIOS version could not be read.'
        fields = ('Computer maker: QEMU\nComputer model: PC\nBIOS version: SeaBIOS')
        for guest in ('98se', 'xp', 'nt4'):
            full = report(guest=guest)
            good = full.replace(fields + '\n', '')
            marked = report(guest=guest, missing=('System',))
            for label, bad in (
                    ('missing', good),
                    ('partial', full.replace('BIOS version: SeaBIOS\n', '')),
                    ('empty', full.replace('PC\n', ' \n')),
                    ('duplicate', full.replace(fields, fields + '\nBIOS version: Other')),
                    ('unmarked error', marked.replace('Incomplete: System, ', 'Incomplete: ')),
                    ('bare incomplete', marked.replace(unavailable + '\n', '')),
                    ('contradictory', marked.replace(unavailable, fields + '\n' + unavailable))):
                with self.subTest(guest=guest, mutation=label):
                    self.assertFalse(report_ok(bad, 3, guest))
            self.assertTrue(report_ok(full, 3, guest))
            self.assertTrue(report_ok(marked, 3, guest))
            fallback = full.replace('Computer maker:', 'Windows BIOS inventory, computer maker:')
            fallback = fallback.replace('Computer model:', 'Windows BIOS inventory, computer model:')
            fallback = fallback.replace('BIOS version:', 'Windows BIOS inventory, BIOS version:')
            self.assertTrue(report_ok(fallback, 3, guest))

            mixed = full.replace('Computer model: PC', 'Windows BIOS inventory, computer model: PC')
            with self.subTest(guest=guest, source='per-field fallback'):
                self.assertTrue(report_ok(mixed, 3, guest))
                self.assertFalse(report_ok(mixed.replace('BIOS version: SeaBIOS\n', ''), 3, guest))
                self.assertTrue(report_ok(fallback.replace('Windows BIOS inventory, computer maker:',
                                                         'Computer maker: QEMU\nWindows BIOS inventory, computer maker:'),
                                          3, guest))

    def test_snapshot_sets_require_one_pair_per_device(self):
        a = snapshot('1010101A')
        b = snapshot('1010101B')
        extra = {'1010101A.R1': a['1010101A.R0'], '1010101A.S1': a['1010101A.S0']}
        for label, first, second in (
                ('duplicate in both', a | extra, a | b | extra),
                ('duplicate in second', a, a | b | {name.replace('A.', 'B.'): data
                                                    for name, data in extra.items()}),
                ('wrong ordinal', {name.replace('.R0', '.R9').replace('.S0', '.S9'): data
                                   for name, data in a.items()},
                 {name.replace('.R0', '.R9').replace('.S0', '.S9'): data
                  for name, data in (a | b).items()})):
            with self.subTest(mutation=label):
                checks = snapshot_checks(first, second)
                self.assertEqual('FAIL', checks['config.snapshot-no-overwrite']['status'])

    def test_snapshot_requires_every_reported_device_in_each_set(self):
        single = report()
        start = single.index('\n' + PS2_SERVED)
        end = single.index('\n\nRefusal records', start)
        device = single[start:end].replace('Device index: 0', 'Device index: 7')
        multiple = single[:end] + device + single[end:]
        first, second = snapshot('1010101A'), snapshot('1010101B')
        for base, entries in (('1010101A', first), ('1010101B', second)):
            other = snapshot(base, index=7)
            entries[base + '.S1'] = other[base + '.S0']
            entries[base + '.R1'] = other[base + '.R0']
        both = first | second
        self.assertEqual('PASS', snapshot_checks(first, both, multiple)['config.snapshot-no-overwrite']['status'])
        for key, initial, later in (
                ('first incomplete', snapshot('1010101A'), snapshot('1010101A') | second),
                ('later incomplete', first, first | snapshot('1010101B'))):
            with self.subTest(mutation=key):
                self.assertEqual('FAIL', snapshot_checks(initial, later, multiple)[
                    'config.snapshot-no-overwrite']['status'])

    def test_snapshot_rejects_duplicate_pairs_in_window_and_quick_save(self):
        snap = snapshot('1010101A')
        snap.update({'1010101A.R1': snap['1010101A.R0'], '1010101A.S1': snap['1010101A.S0']})
        for bundle, status_marker, check in (('ui-snap', 'snapshot-saved', 'window-snapshot'),
                                             ('quick', None, 'quicksave'),
                                             ('ui-quick', 'quick-saved', 'window-quicksave')):
            with self.subTest(bundle=bundle):
                entries = snap if bundle == 'ui-snap' else quick_files('98se', 'Quick save', '010101', snap)
                if bundle != 'ui-snap':
                    readme = next(name for name in entries if name.endswith('/README.TXT'))
                    entries[readme] = entries[readme].replace(
                        b'README.TXT - this list', b'1010101A.S1 - decoded snapshot\r\n'
                        b'1010101A.R1 - raw snapshot\r\nREADME.TXT - this list')
                serial = (cf_settings() + block('vxd-reg', STATIC) + block('ui-report', report(origin='Save Report'))
                          + ('E0 UI ' + status_marker + '\n' if status_marker else 'E0 EXIT quick =3\n')
                          + files(bundle, entries))
                self.assertEqual('FAIL', judge('cf32-98se', {'config': Capture(serial)})[
                    'config.' + check]['status'])

    def test_snapshot_validates_flags_base_and_unique_start_queries(self):
        first = snapshot('1010101A')
        bad_flags = dict(first)
        raw = bytearray(bad_flags['1010101A.R0'])
        struct.pack_into('<I', raw, 24, 4)
        bad_flags['1010101A.R0'] = bytes(raw)
        bad_flags['1010101A.S0'] = bad_flags['1010101A.S0'].replace(b'Flags: 00000000', b'Flags: 00000004')
        bad_day = {name.replace('1010101', '1000101'): data for name, data in first.items()}
        duplicate = snapshot('1010101A', queries=NAV50 + NAV50[:1],
                             blocks=PS2_BLOCKS[:-1] + ((2, PS2_QUERIES + PS2_QUERIES[:7]),))
        for label, bad in (('unknown flag', bad_flags), ('day zero', bad_day), ('repeat query', duplicate)):
            with self.subTest(mutation=label):
                self.assert_bad_snapshot(bad)

    def test_report_rejects_contradictory_sections_and_missing_record_fields(self):
        good = report()
        for label, before, after in (
                ('refusal heading only', 'No refusal records.', EARLIER_REFUSAL.splitlines()[0]),
                ('conflicting refusal', 'No refusal records.', EARLIER_REFUSAL.replace('Reason: 34', 'Reason: 0')),
                ('junk after no refusals', 'No refusal records.', 'No refusal records.\nFunction: 1'),
                ('junk after omitted setup log', SETUP_OMITTED, SETUP_OMITTED + '\n   '),
                ('junk before System', 'System\n', 'Junk\n\nSystem\n'),
                ('duplicate loaded state', 'State: loaded', 'State: loaded\nState: loaded'),
                ('contradictory index', 'Device index: 0', 'Device index: 0\nDevice index: 1'),
        ):
            with self.subTest(mutation=label):
                self.assertFalse(report_ok(good.replace(before, after, 1), 3, '98se',
                                           level=1, poll=0, ps2_state='Served'))
        for guest in ('xp', 'nt4'):
            with self.subTest(guest=guest):
                self.assertFalse(report_ok(report(guest=guest).replace(
                    'Drivers and logs\n' + LIMIT, 'Drivers and logs\n' + LIMIT + '\nFile: RDCHID.VXD'),
                    3, guest))

    def test_log_rejects_contradictory_metadata_and_buffer_markers(self):
        boot = reading(LOG)
        saved = boot.block('log')
        replacements = (
            ('false full', 'Log flags: 00000000', 'Log flags: 00000000\nStart head full.'),
            ('missing full', 'Log flags: 00000000', 'Log flags: 00000002'),
            ('unknown flags', 'Log flags: 00000000', 'Log flags: 80000000'),
            ('duplicate lost count', 'Log flags: 00000000', 'Log flags: 00000000\nBytes lost: 0\nBytes lost: 1'),
            ('empty plus data', 'Start head\n', 'Start head\nNo log bytes captured.\n'),
            ('duplicate empty', 'No log bytes captured.', 'No log bytes captured.\nNo log bytes captured.'),
            ('metadata in buffer', 'Start head\n', 'Start head\nLog flags: 00000000\n'),
            ('garbage in metadata', 'Start head\n', 'placeholder\nStart head\n'),
        )
        for label, before, after in replacements:
            with self.subTest(mutation=label):
                serial = boot.serial.replace(block('log', saved), block('log', saved.replace(before, after, 1)))
                self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(serial)})['read.log']['status'])

    def test_singleton_markers_and_read_backs_reject_conflicts(self):
        boot = reading(LOG)
        for label, check, serial in (
                ('duplicate end', 'completed', boot.serial + 'E0 END read\n'),
                ('batch error', 'completed', boot.serial + 'E0 ERROR read\n'),
                ('conflicting check', 'binding', boot.serial + 'E0 CHECK binding FAIL\n'),
                ('conflicting value', 'binding', boot.serial.replace('DevLoader=RDCHID.VXD',
                                                                    'DevLoader=RDCHID.VXD\nDevLoader=BAD.VXD')),
                ('duplicate hive section', 'registry', boot.serial.replace(STATIC, STATIC + '\n\n' + STATIC)),
                ('duplicate registry value', 'registry', boot.serial.replace('"Ps2Poll"=hex:00,00,00,00',
                                          '"Ps2Poll"=hex:00,00,00,00\n"Ps2Poll"=hex:01,00,00,00')),
        ):
            with self.subTest(mutation=label):
                self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(serial)})['read.' + check]['status'])

    def test_capture_rejects_conflicting_or_case_alias_file_evidence(self):
        for label, serial in (
                ('case alias', files('quick', {'a/Foo.txt': b'1', 'A/foo.TXT': b'2'})),
                ('missing and present', 'E0 LOG-MISSING quick Reports\n' + files('quick', {})),
        ):
            with self.subTest(mutation=label):
                self.assertIsNone(Capture(serial).files('quick'))
        self.assertIsNone(Capture('E0 LOG-MISSING settings SET.TXT\n' + block('settings', 'x')).block('settings'))

    def test_probe_rejects_wrong_numeric_evidence_and_early_end(self):
        for label, rows in (
                ('unknown message', MOVE.replace('end', '4300 WM_FAKE 1 2\nend')),
                ('out of range coordinate', MOVE.replace('45 20', '65536 20')),
                ('short drain', MOVE.replace('end 11000', 'end 7600') + '\n'),
        ):
            with self.subTest(mutation=label):
                boot = reading(LOG, ('drag', rows.replace('end 7600\n', 'inject-end 6000\nend 7600')),
                               anchored=label != 'short drain')
                if label == 'short drain':
                    boot = Capture(boot.serial.replace('4000 WM_MOUSEMOVE', 'inject-begin 3900\n4000 WM_MOUSEMOVE'),
                                   boot.played)
                self.assertEqual('FAIL', judge('ptr-98se', {'read': boot})['read.drag']['status'])
        wheel = reading(LOG, ('scroll-down', '4000 WM_MOUSEWHEEL -1 0\nend 11000'))
        self.assertEqual('FAIL', judge('ptr-98se', {'read': wheel})['read.scroll-down']['status'])
        wheel = reading(LOG, ('scroll-down', '4000 WM_MOUSEWHEEL -120 0\n4100 WM_VSCROLL 5\nend 11000'))
        self.assertEqual('FAIL', judge('ptr-98se', {'read': wheel})['read.scroll-down']['status'])

    def test_no_motion_counts_motion_after_the_delivery_margin(self):
        events = 'inject-begin 3900\ninject-end 6000\n8000 WM_MOUSEMOVE 45 20\nend 11000'
        boot = reading(NOIRQ, ('drag', events), tag='refuse', anchored=False)
        self.assertEqual('FAIL', judge('noirq-98se', {'refuse': boot})['refuse.no-motion']['status'])

    def test_refusal_registry_rejects_duplicate_slot_and_bad_wire_size(self):
        valid = refusal((1, 6, 34))
        large = valid.replace('40,01,00,00', '41,01,00,00', 1).rstrip() + ',00\n'
        for label, reg in (('duplicate slot', valid + valid.split('\n', 1)[1]),
                           ('oversize record', large),
                           ('retired PS/2 value', refusal((1, 6, 34), values=((26, 0x12),)))):
            with self.subTest(mutation=label):
                boot = reading(NOIRQ, tag='refuse', diagnostic=reg)
                self.assertEqual('FAIL', judge('noirq-98se', {'refuse': boot})['refuse.reason-34']['status'])

    def test_poll_log_rejects_retired_aux_interrupt_bit(self):
        for row in ('ps2: 8042 aux interrupt bit 1', NOIRQ + '; 8042 aux interrupt bit 0',
                    NOIRQ + '; 8042 aux interrupt bit unknown'):
            boot = reading(POLL + '\n' + row, tag='poll', poll=1)
            checks = judge('noirq-98se', {'poll': boot})
            for name in ('log', 'report'):
                with self.subTest(row=row, copy=name):
                    self.assertEqual('FAIL', checks[f'poll.{name}']['status'])

    def test_full_ring_rejects_retired_aux_interrupt_bit_in_leading_fragment(self):
        boot = reading(LOG)
        ring = 'Ring (oldest first)\n'
        for name in ('log', 'report'):
            original = boot.block(name)
            full_ring = original.replace('Log flags: 00000000', 'Log flags: 00000001\nRing full.')
            ring_body = 'No log bytes captured.' if name == 'log' else LOG
            for fragment, expected in (
                    ('interrupt)', 'PASS'),
                    ('8042 aux interrupt bit 1', 'FAIL'),
                    ('served (Ps2Poll 1 reads it without the interrupt); 8042 aux interrupt bit unknown',
                     'FAIL')):
                with self.subTest(copy=name, fragment=fragment):
                    changed = full_ring.replace(ring + ring_body,
                                                ring + fragment + '\n' + LOG.split('\n')[-1])
                    serial = boot.serial.replace(block(name, original), block(name, changed))
                    checks = judge('ptr-98se', {'read': Capture(serial)})
                    self.assertEqual(expected, checks[f'read.{name}']['status'])

    def test_settings_reject_unmatched_report_values_on_pointer_leg(self):
        boot = reading(LOG)
        saved = boot.block('report')
        changed = saved.replace('Ps2Poll = 0\n', 'Ps2Poll = 0\nMouseSpeed = 7\n')
        serial = boot.serial.replace(block('report', saved), block('report', changed))
        self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(serial)})['read.settings']['status'])

    def test_report_system_checks_client_version_and_real_clock(self):
        good = report()
        for label, before, after in (
                ('wrong client', 'RDCHCF32 1.0', 'RDCHCF32 9.9'),
                ('wrong architecture', 'Processor architecture: 0', 'Processor architecture: 9'),
                ('impossible clock', '10:19:0', '25:19:0'),
                ('wrong origin', 'Made by: Command line', 'Made by: Quick save')):
            with self.subTest(mutation=label):
                boot = reading(LOG)
                serial = boot.serial.replace(block('report', boot.block('report')),
                                             block('report', good.replace(before, after)))
                self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(serial)})['read.report']['status'])

    def test_quick_save_rejects_impossible_folder_stamp(self):
        quick = quick_files('nt4', 'Quick save', '250101')
        boot = Capture(cf_settings('nt4') + 'E0 EXIT quick =3\n' + files('quick', quick))
        self.assertEqual('FAIL', judge('cf32-nt4', {'config': boot})['config.quicksave']['status'])

    def test_report_logs_preserve_same_boot_startup(self):
        boot = reading(LOG)
        saved = boot.block('report')
        for label, replacement in (
                ('empty', 'No log bytes captured.'),
                ('unrelated', 'ps2: wrong device'),
                ('different boot', 'vxd: RDCHID 1.0, log level 1\npnp: unrelated enumeration')):
            with self.subTest(mutation=label):
                changed = saved.replace('vxd: RDCHID 1.0, log level 1', replacement)
                serial = boot.serial.replace(block('report', saved), block('report', changed))
                failed = [name for name, result in judge('ptr-98se', {'read': Capture(serial)}).items()
                          if name.startswith('read.report') and result['status'] == 'FAIL']
                self.assertTrue(failed)

    def test_snapshot_validates_nav50_answers_and_8042_state(self):
        queries = NAV50[:2] + ((1, 2, '00 00 00'),) + NAV50[3:]
        payload = PS2_QUERIES.replace(bytes.fromhex('D0 47 31'), bytes(3))
        with self.subTest(mutation='coherent wrong capability bytes'):
            self.assert_bad_snapshot(snapshot('1010101A', queries=queries,
                                              blocks=PS2_BLOCKS[:-1] + ((2, payload),)))
        entries = snapshot('1010101A')
        name = '1010101A.R0'
        entries[name] = entries[name].replace(struct.pack('<3I', *PS2_REGS),
                                              struct.pack('<3I', 0x12, *PS2_REGS[1:]))
        with self.subTest(mutation='retired controller byte with valid interrupt evidence'):
            self.assert_bad_snapshot(entries)

    def test_snapshot_rejects_matching_legacy_command_byte_pair(self):
        from judge import snapshot_pair_ok

        entries = snapshot('1010101A')
        raw = entries['1010101A.R0'].replace(struct.pack('<3I', *PS2_REGS),
                                             struct.pack('<3I', 0x12, *PS2_REGS[1:]))
        decoded = entries['1010101A.S0'].replace(b'8042 state\r\n',
                                                b'8042 state\r\n8042 command byte: 00000012\r\n')
        self.assertFalse(snapshot_pair_ok(raw, decoded, (0, 0x024717, PS2_STATE)))

    def test_mouse_bindings_match_stager_inf_and_driver(self):
        from judge import binding_read_back

        here = Path(__file__).resolve().parent
        vxd = here.parents[2] / 'src' / 'vxd'
        stager = (here / 'rdcstage.c').read_text(encoding='ascii')
        inf = (vxd / 'inf' / 'RDCMOU.INF').read_text(encoding='ascii')
        driver = (vxd / 'pnpin.c').read_text(encoding='ascii')
        enumerators = re.findall(r'"(\w+)"', re.search(r'enumerators\[\] = \{([^}]+)\}', stager)[1])
        self.assertEqual({'ROOT', 'ACPI', 'BIOS', 'ISAPNP'}, set(enumerators))
        stager_ids = set(re.findall(r'"\*(PNP0F[0-9A-F]{2})"', stager))
        inf_ids = set(re.findall(r'^%Device%=RDC\.Install,\*(PNP0F[0-9A-F]{2})$', inf, re.M))
        driver_ids = set(re.findall(r'"(PNP0F[0-9A-F]{2})"',
                                    re.search(r'mice\[\] = \{([^}]+)\}', driver)[1]))
        self.assertEqual(inf_ids, stager_ids)
        self.assertEqual(driver_ids, stager_ids)
        for bus in (*enumerators, 'USB'):
            for device in (f'PNP0F{i:02X}' for i in range(256)):
                with self.subTest(bus=bus, device=device):
                    body = binding_fixture(1, 0).replace(r'ROOT\*PNP0F0E', bus + r'\*' + device)
                    expected = bus in enumerators and device in stager_ids
                    self.assertEqual(expected, bool(binding_read_back(body, 1, 0)))

    def test_report_binding_requires_mouse_route_and_wheel_read_back(self):
        boot = reading(LOG)
        binding = boot.block('binding')
        for label, before, after in (
                ('missing devnode', 'Driver=Mouse\\0000', 'Driver=Other'),
                ('wrong mouse description', '[boot.description] mouse.drv=PS/2', '[boot.description] mouse.drv=RDC'),
                ('wrong 386Enh route', '[386Enh] mouse=*vmd', '[386Enh] mouse=*other'),
                ('wheel missing', 'RDCWHL.EXE present', 'RDCWHL.EXE missing')):
            with self.subTest(mutation=label):
                serial = boot.serial.replace(block('binding', binding), block('binding', binding.replace(before, after)))
                self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(serial)})['read.binding']['status'])

    def test_report_registry_rejects_unterminated_exported_string(self):
        boot = reading(LOG)
        reg = boot.block('winhid-reg')
        for label, bad in (
                ('unterminated', reg.replace('"Options"=""', '"Options"=hex(1):')),
                ('extra bytes', reg.replace('"Options"=""', '"Options"=hex(1):00,78,00')),
                ('duplicate withheld name', reg + '\n"Unknown"="one"\n"unknown"="two"')):
            with self.subTest(mutation=label):
                if label == 'unterminated':
                    bad = bad.replace('hex(1):\n', 'hex(1):78\n')
                self.assertIsNone(registry_settings(bad))
        for line in ('"StickPrivate"="4294967295"', '"StickPrivate"=dword:ffffffff', '"StickSpeed"="4294967295"'):
            with self.subTest(line=line):       # only a stick setting's own number is left out
                got = registry_settings(reg + '\n' + line)
                if 'Private' in line:
                    self.assertIn('stickprivate', [row[1] for row in got[1]])
                else:
                    self.assertIsNone(got)

    def test_boot_end_cannot_stand_in_for_phase_boundaries(self):
        boot = reading(LOG)
        for label, markers in (
                ('missing boot', 'E0 BEGIN read\nE0 END read\nE0 POWEROFF\n'),
                ('missing shutdown', 'E0 BOOT 9x\nE0 BEGIN read\nE0 END read\n'),
                ('wrong order', 'E0 BOOT 9x\nE0 END read\nE0 BEGIN read\nE0 POWEROFF\n'),
                ('wrong family', 'E0 BOOT nt\nE0 BEGIN read\nE0 END read\nE0 POWEROFF\n')):
            with self.subTest(mutation=label):
                serial = '\n'.join(line for line in boot.serial.split('\n') if not line.startswith(
                    ('E0 BOOT ', 'E0 BEGIN ', 'E0 END ', 'E0 POWEROFF'))) + markers
                self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(serial)})['read.completed']['status'])

    def test_ui_save_markers_cannot_follow_close_or_report_both_outcomes(self):
        report_body = report(guest='nt4', origin='Save Report')
        for label, markers, rejected in (
                ('after close', 'E0 UI closed\nE0 UI report-saved\n', 'window-report'),
                ('duplicate', 'E0 UI report-saved\nE0 UI report-saved\nE0 UI closed\n', 'window-report'),
                ('both outcomes', 'E0 UI snapshot-saved\nE0 UI snapshot-unavailable\nE0 UI closed\n',
                 'window-snapshot')):
            with self.subTest(mutation=label):
                serial = markers + block('ui-report', report_body) + files('ui-snap', {})
                self.assertEqual('FAIL', judge('cf32-nt4', {'config': Capture(serial)})[
                    'config.' + rejected]['status'])

    def test_refusal_reason_must_be_observed_in_the_same_boot_report(self):
        for tag, log, reason in (('refuse', NOIRQ, 34), ('poll', POLL, 23)):
            with self.subTest(boot=tag):
                boot = reading(log, tag=tag, poll=int(tag == 'poll'), diagnostic=refusal((1, 6, reason)))
                saved = boot.block('report')
                body = report_section(saved, 'Refusal records', 'Drivers and logs').strip('\n')
                serial = boot.serial.replace(block('report', saved),
                                             block('report', saved.replace(body, 'No refusal records.')))
                self.assertEqual('FAIL', judge('noirq-98se', {tag: Capture(serial)})[f'{tag}.reason-{reason}']['status'])

    def test_coexistence_refusals_must_be_in_the_same_boot_report(self):
        option = ' on its Options line'
        prefix = "vxd: the platform's input driver serves the "
        notes = '\n'.join((prefix + 'PS/2 mouse port; set /NOPS2 /NOKBC' + option,
                           prefix + 'SMBus touch pad; set /NOSMB' + option,
                           prefix + 'touch pad; set /NOTP' + option))
        boot = reading(notes, tag='platform', diagnostic=refusal((1, 2, 3), (2, 2, 3), (6, 2, 3)))
        saved = boot.block('report')
        body = report_section(saved, 'Refusal records', 'Drivers and logs').strip('\n')
        serial = boot.serial.replace(block('report', saved),
                                     block('report', saved.replace(body, 'No refusal records.')))
        rows = judge('coex-98se', {'platform': Capture(serial)})
        for fn in (1, 2, 6):
            with self.subTest(function=fn):
                self.assertEqual('FAIL', rows[f'platform.function-{fn}']['status'])

    def test_levels_key_stimulus_uses_injected_event_window(self):
        before = 'inject-begin 3900\n4000 WM_MOUSEMOVE 20 10\n4200 WM_MOUSEMOVE 45 20\n'
        for label, events in (
                ('delivery after F8', 'inject-end 6000\n6100 WM_KEYDOWN 65\nend 11000'),
                ('key without release', '4300 WM_KEYDOWN 65\ninject-end 6000\nend 11000')):
            with self.subTest(mutation=label):
                boot = reading(LOG, ('keys', before + events), tag='level1', anchored=False)
                self.assertEqual('FAIL', judge('levels-me', {'level1': boot})['level1.keys-injected']['status'])

    def test_probe_requires_the_serial_playback_handshake(self):
        boot = reading(LOG, ('drag', MOVE))
        clean = boot.serial.replace('E0 WANT drag\n', '').replace('E0 PROBE-BEGIN drag\n', '')
        for label, handshake in (('absent', ''), ('wrong order', 'E0 PROBE-BEGIN drag\nE0 WANT drag\n'),
                                 ('duplicate request', 'E0 WANT drag\nE0 WANT drag\nE0 PROBE-BEGIN drag\n')):
            with self.subTest(mutation=label):
                changed = clean.replace('E0 LOG-BEGIN drag\n', handshake + 'E0 LOG-BEGIN drag\n')
                self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(changed, boot.played)})[
                    'read.drag']['status'])

    def test_report_refusal_record_bytes_must_match_the_rendered_record(self):
        body = EARLIER_REFUSAL
        for label, bad in (
                ('missing payload', body.split('\nRecord bytes\n')[0]),
                ('short payload', body.rsplit('\n', 1)[0]),
                ('different reason', body.replace('22 00 00 00', '17 00 00 00', 1)),
                ('different driver', body.replace('03 00 00 00\n', '04 00 00 00\n', 1)),
                ('retired PS/2 value', refusal_report(
                    1, 6, 34, 'Resources', 'no interrupt from the PS/2 mouse port',
                    values=((26, 0x12),)))):
            with self.subTest(mutation=label):
                self.assertFalse(report_ok(report(refusals=bad), 3, '98se'))

    def test_saved_quick_and_window_report_logs_agree_with_the_switch_read(self):
        command = 'Log flags: 00000000\nStart head\n' + LOG + '\nRing (oldest first)\n' + LOG
        good = report(log=LOG, origin='Save Report')
        for target in ('Save Report', '/quicksave REPORT.TXT', 'Quick save REPORT.TXT'):
            with self.subTest(save=target):
                serial = block('log', command)
                serial += block('ui-report', good if target != 'Save Report' else good.replace(LOG, 'ps2: other pad'))
                for group, stamp, name in (('quick', '010101', '/quicksave REPORT.TXT'),
                                           ('ui-quick', '010102', 'Quick save REPORT.TXT')):
                    bundle = quick_files('98se', 'Quick save', stamp, snapshot('1010101A'))
                    key = next(path for path in bundle if path.endswith('/REPORT.TXT'))
                    saved = good.replace('Save Report', 'Quick save')
                    bundle[key] = (saved if target != name else saved.replace(LOG, 'ps2: other pad')).encode('ascii')
                    serial += files(group, bundle)
                checks = judge('cf32-98se', {'config': Capture(serial)})
                self.assertEqual([target], checks.get('config.saved-report-logs', {}).get('detail'))

    def test_level_two_requires_actual_packet_bytes(self):
        for label, line in (('non-hex', 'ps2: report broken'),
                            ('bad byte count', 'ps2: report 3 bytes: 08 00'),
                            ('malformed octet', 'ps2: packet 8Z 00')):
            with self.subTest(mutation=label):
                boot = reading(LOG.replace('level 1', 'level 2') + '\n' + line,
                               settings='02,00,00,00', tag='level2')
                self.assertEqual('FAIL', judge('levels-98se', {'level2': boot})['level2.packet-lines']['status'])

    def test_log_full_flags_require_nonempty_buffers(self):
        boot = reading(LOG)
        body = boot.block('log')
        for flag, label in (('00000001', 'Ring full.'), ('00000002', 'Start head full.')):
            with self.subTest(buffer=label):
                changed = body.replace('Log flags: 00000000', f'Log flags: {flag}\n{label}')
                if label == 'Start head full.':
                    changed = changed.replace(LOG, 'No log bytes captured.')
                serial = boot.serial.replace(block('log', body), block('log', changed))
                self.assertEqual('FAIL', judge('ptr-98se', {'read': Capture(serial)})['read.log']['status'])

    def test_snapshot_new_directory_starts_with_set_a(self):
        first = snapshot('1010101B')
        second = first | snapshot('1010101C')
        self.assertEqual('FAIL', snapshot_checks(first, second)['config.snapshot-no-overwrite']['status'])

    def test_quick_zip_rejects_data_outside_the_expected_members(self):
        expected = {'REPORT.TXT': b'a report'}
        for label, archive_comment, member_comment, extra in (
                ('archive comment', b'RigPrivate', b'', b''),
                ('member comment', b'', b'RigPrivate', b''),
                ('extra field', b'', b'', b'\x10\xff\x04\x00data'),
                ('prefix', b'', b'', b''),
                ('trailer', b'', b'', b'')):
            with self.subTest(mutation=label):
                buffer = io.BytesIO()
                with zipfile.ZipFile(buffer, 'w') as archive:
                    archive.comment = archive_comment
                    info = zipfile.ZipInfo('REPORT.TXT')
                    info.comment = member_comment
                    info.extra = extra
                    archive.writestr(info, expected['REPORT.TXT'])
                data = buffer.getvalue()
                if label == 'prefix':
                    data = b'unlisted bytes' + data
                if label == 'trailer':
                    data += b'unlisted bytes'
                self.assertFalse(quick_zip(data, expected))

    def test_quick_zip_rejects_disagreeing_local_headers(self):
        expected = {'REPORT.TXT': b'a report', 'README.TXT': b'member list'}
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, 'w') as archive:
            for name, body in expected.items():
                archive.writestr(name, body)
        valid = buffer.getvalue()
        self.assertTrue(quick_zip(valid, expected))
        with zipfile.ZipFile(io.BytesIO(valid)) as archive:
            offsets = [item.header_offset for item in archive.infolist()]
        for offset in offsets:
            for name, relative, value in (
                    ('CRC', 14, bytes(4)),
                    ('compressed size', 18, bytes(4)),
                    ('uncompressed size', 22, bytes(4)),
                    ('CRC and both sizes', 14, bytes(12)),
                    ('name', 30, b'X'),
                    ('method', 8, struct.pack('<H', zipfile.ZIP_DEFLATED)),
                    ('data descriptor flag', 6, struct.pack('<H', 8))):
                with self.subTest(header=offset, field=name):
                    at = offset + relative
                    damaged = valid[:at] + value + valid[at + len(value):]
                    self.assertFalse(quick_zip(damaged, expected))

    def test_batch_exit_lines_survive_cmd_redirection(self):
        batch = Path(__file__).with_name('RDEXEC.BAT').read_text(encoding='ascii')
        lines = [line for line in batch.splitlines() if line.startswith('echo E0 EXIT ')]
        self.assertEqual(5, len(lines))
        for line, expected in zip(lines, (0, 1, 2, 3, 255)):
            with self.subTest(code=expected):
                # CMD consumes the digit adjacent to > as the output handle.
                serial = re.sub(r'[0-9]?>COM1$', '', line).removeprefix('echo ')
                serial = serial.replace('%1', 'batch')
                self.assertEqual(expected, Capture(serial + '\n').exit('batch'))

    def test_level_checks_require_log_and_keys_evidence(self):
        level = reading('', settings='00,00,00,00', tag='level0')
        for capture in (Capture(), level, Capture(level.serial.replace('EXIT log =0', 'EXIT log =1'))):
            checks = judge('levels-me', {'level0': capture})
            self.assertEqual('FAIL', checks['level0.keyboard-private']['status'])
        for capture in (Capture(), Capture(level.serial.replace('EXIT log =0', 'EXIT log =1'))):
            checks = judge('levels-me', {'level0': capture})
            for name in ('ordinary-lines-absent', 'packet-lines'):
                self.assertEqual('FAIL', checks['level0.' + name]['status'])

    def test_nt_log_requires_complete_block(self):
        serial = 'E0 EXIT log =3\n'
        for leg in ('cf32-xp', 'cf32-nt4'):
            self.assertEqual('FAIL', judge(leg, {'config': Capture(serial)})['config.log']['status'])
            self.assertEqual('PASS', judge(leg, {'config': Capture(serial + block('log', LIMIT))})
                             ['config.log']['status'])

    def test_window_requires_visible_foreground_guest_title(self):
        for capture, expected in (
                (Capture(), 'FAIL'),
                (Capture(screenshot=True), 'NEEDS-PERSON'),
                (Capture(guest_window('Other window'), screenshot=True), 'FAIL'),
                (Capture(guest_window(visible=0), screenshot=True), 'FAIL'),
                (Capture(guest_window(foreground=0), screenshot=True), 'FAIL'),
                (Capture(guest_window(), screenshot=True), 'PASS'),
        ):
            with self.subTest(serial=capture.serial, expected=expected):
                row = judge('cf32-xp', {'config': capture})['config.window']
                self.assertEqual(expected, row['status'])
                if expected == 'PASS':
                    self.assertIn('picture was not read', row['detail'])

    def test_leg_verdict_needs_person(self):
        result = {'leg': 'cf32-xp', 'observations': {}, 'error': ''}
        checks = {'config.window': {'status': 'NEEDS-PERSON', 'detail': ''}}
        with patch('run_rdchid.judge', return_value=checks), redirect_stdout(io.StringIO()):
            self.assertEqual(3, record_result(Path('.'), result, save=False))
            self.assertEqual('NEEDS-PERSON', result['verdict'])
            checks['config.log'] = {'status': 'FAIL', 'detail': ''}
            self.assertEqual(1, record_result(Path('.'), result, save=False))
            self.assertEqual('FAIL', result['verdict'])

    def test_report_rejects_headings_without_evidence(self):
        self.assertFalse(report_ok(
            'System\nDevices\nRefusal records\nDrivers and logs\nSettings\n'
            'Coexistence\nSetup log\nEnd of the report.', 3, '98se'))

    def test_report_requires_explicit_section_results(self):
        for guest, section in (('98se', 'Refusal records'), ('xp', 'Refusal records'),
                               ('xp', 'Settings'), ('nt4', 'Coexistence')):
            with self.subTest(guest=guest, section=section):
                explicit = report(guest=guest)
                start = explicit.index(section + '\n') + len(section) + 1
                end = explicit.index('\n\n', start) + 1
                code = 3
                self.assertFalse(report_ok(report(guest=guest, explicit=False), code, guest))
                self.assertFalse(report_ok(explicit[:start] + explicit[end:], code, guest))

    def test_report_rejects_bare_9x_log_labels(self):
        good = report()
        line = 'vxd: RDCHID 1.0, log level 1\n'
        self.assertFalse(report_ok(good.replace(line, ''), 3, '98se'))
        self.assertFalse(report_ok(good.replace(line, '', 1), 3, '98se'))
        self.assertTrue(report_ok(good.replace(line, 'No log bytes captured.\n'), 3, '98se'))

    def test_9x_devices_failure_matches_incomplete(self):
        for guest in ('95', '98fe', '98se', 'me'):
            good = report(guest=guest)
            incomplete = report(guest=guest, missing=('Devices',))
            with self.subTest(guest=guest):
                self.assertFalse(report_ok(incomplete, 3, guest))
            for error in ('Some Windows device information could not be read.', LIMIT):
                with self.subTest(guest=guest, error=error):
                    self.assertFalse(report_ok(good.replace('\n\nRefusal records',
                                                            f'\n{error}\n\nRefusal records'), 3, guest))
                    self.assertTrue(report_ok(incomplete.replace('\n\nRefusal records',
                                                                 f'\n{error}\n\nRefusal records'), 3, guest))

    def test_9x_log_metadata_is_not_captured_text(self):
        good = report()
        log = 'vxd: RDCHID 1.0, log level 1'
        for heading in ('Start head', 'Ring (oldest first)'):
            for metadata in ('Log flags: 00000000', 'Start head full.', 'Ring full.',
                             'Bytes lost: 0', 'RDCHID.VXD log level: 1', 'Log level: 1',
                             'The log level is 2: pointer and touch reports are in the log.',
                             'File: RDCHID.VXD', 'Version: 1.0', 'State: loaded',
                             'Start type: Windows device initialization', 'Platform: PLAT.VXD',
                             'File version: 1.0.0.0'):
                with self.subTest(heading=heading, metadata=metadata):
                    bad = good.replace(f'{heading}\n{log}', f'{heading}\n{metadata}')
                    self.assertFalse(report_ok(bad, 3, '98se'))

    def test_9x_report_rejects_contradictory_driver_state(self):
        good = report()
        not_loaded = 'RDCHID.VXD is not loaded.'
        flags = 'Log flags: 00000000'
        self.assertFalse(report_ok(good.replace(flags, f'{not_loaded}\n{flags}'), 3, '98se'))
        incomplete = report(missing=('Drivers and logs',))
        before = incomplete.partition('RDCHID.VXD log level: 1\n' + flags)[0]
        after = '\n\nSettings\n' + incomplete.partition('\n\nSettings\n')[2]
        self.assertTrue(report_ok(before + LIMIT + after, 3, '98se'))
        contradictory = before + not_loaded + after
        self.assertTrue(report_ok(contradictory.replace('Version: 1.0\nState: loaded\n', ''),
                                  3, '98se'))
        self.assertFalse(report_ok(contradictory, 3, '98se'))

    def test_report_log_headings_are_unique_and_in_drivers_section(self):
        good = report()
        for heading in ('Start head', 'Ring (oldest first)'):
            for section in ('Settings', 'Setup log'):
                with self.subTest(heading=heading, section=section):
                    source = good if section == 'Settings' else report(setup='Start head full.')
                    bad = source.replace(f'\n{section}\n', f'\n{section}\n{heading}\n')
                    self.assertFalse(report_ok(bad, 3, '98se'))
            with self.subTest(heading=heading, guest='xp'):
                self.assertFalse(report_ok(report(guest='xp', setup=heading), 3, 'xp'))

    def test_report_matches_unavailable_results_to_incomplete(self):
        for guest, heading, empty, unavailable in (
                ('98se', 'Refusal records', 'No refusal records.', 'Live refusal records could not be read.'),
                ('xp', 'Refusal records', 'No refusal records.', 'Refusal records could not be read.'),
                ('xp', 'Settings', 'No settings found.', 'Settings could not be read.'),
                ('nt4', 'Coexistence', 'No platform input drivers found.',
                 'Platform input drivers could not be read.'),
                ):
            with self.subTest(guest=guest, heading=heading):
                good = report(guest=guest)
                marked = report(guest=guest, missing=(heading,))
                code = 3
                self.assertFalse(report_ok(marked, 3, guest))
                self.assertFalse(report_ok(good.replace(empty, unavailable), code, guest))
                self.assertTrue(report_ok(marked.replace(empty, unavailable), 3, guest))

    def test_9x_coexistence_is_incomplete_without_dos_presence(self):
        good = report()
        self.assertTrue(report_ok(good, 3, '98se'))
        self.assertFalse(report_ok(good.replace('Incomplete: Coexistence', ''), 0, '98se'))
        self.assertFalse(report_ok(good.replace('DOS USB driver presence could not be read.\n', ''),
                                   3, '98se'))

    def test_coexistence_refusal_step_is_report_body(self):
        for newline in ('\n', '\r\n'):
            with self.subTest(newline=newline):
                saved = COEX_REPORT.replace('\n', newline)
                self.assertTrue(report_ok(saved, 3, '98se', 'Start type: 0',
                                          level=1, poll=0, platform_options=''))

    def test_coexistence_section_starts_after_settings(self):
        self.assertEqual(
            'SYSTEM.INI mouse.drv: rdcmou.drv\nSYSTEM.INI mouse: *vmd\n'
            'DOS USB driver presence could not be read.\n',
            report_section(COEX_REPORT, 'Coexistence', 'Setup log'))

    def test_earlier_refusal_ignores_section_name_inside_record(self):
        record = EARLIER_REFUSAL.replace('\nStep: 6', '\nDrivers and logs\nStep: 6')
        self.assertTrue(earlier_refusal(report(refusals=record)))

    def test_coexistence_report_requires_one_section_heading(self):
        label = '\n\nCoexistence\n'
        for replacement in ('\nCoexistence\n', label + '\nCoexistence\n'):
            with self.subTest(replacement=replacement):
                self.assertFalse(report_ok(COEX_REPORT.replace(label, replacement), 3, '98se'))

    def test_report_log_ignores_section_name_inside_log(self):
        saved = COEX_REPORT.replace('log level 1\n\nRing', 'log level 1\nSettings\n\nRing')
        self.assertIn('\nSettings\n\nRing (oldest first)\n', report_log(saved) or '')

    def test_report_with_no_profile_entries(self):
        good = report()
        empty = good.replace('SYSTEM.INI mouse.drv: rdcmou.drv\nSYSTEM.INI mouse: *vmd',
                             'No SYSTEM.INI coexistence entries found.')
        self.assertTrue(report_ok(empty, 3, '98se'))
        self.assertFalse(report_ok(empty.replace('No SYSTEM.INI coexistence entries found.', ''),
                                   3, '98se'))
        self.assertFalse(report_ok(empty.replace('No SYSTEM.INI coexistence entries found.',
                                                'No SYSTEM.INI coexistence entries found.\n'
                                                'SYSTEM.INI mouse: *vmd'), 3, '98se'))

    def test_report_rejects_unknown_incomplete_section(self):
        self.assertFalse(report_ok(report() + 'Incomplete: Missing', 3, '98se'))

    def test_report_checks_guest_and_section_evidence(self):
        good = report()
        self.assertTrue(report_ok(good, 3, '98se'))
        self.assertFalse(report_ok(good, 0, '98se'))
        self.assertFalse(report_ok(good, 3, 'me'))
        devices = good.partition('\nDevices\n')[2].partition('\nRefusal records\n')[0]
        self.assertFalse(report_ok(good.replace(devices, '\n'), 3, '98se'))
        for line in ('File: RDCHID.VXD', 'DebugLevel = 1',
                     'DOS USB driver presence could not be read.', SETUP_OMITTED):
            with self.subTest(line=line):
                self.assertFalse(report_ok('\n'.join(row for row in good.splitlines()
                                                    if not row.startswith(line)), 3, '98se'))

    def test_nt_report_requires_explicit_markers_in_both_sections(self):
        for guest in ('xp', 'nt4'):
            good = report(guest=guest)
            self.assertTrue(report_ok(good, 3, guest))
            sections = good.partition('Drivers and logs\n')
            for part in (0, 2):
                with self.subTest(guest=guest, part=part):
                    bad = list(sections)
                    bad[part] = bad[part].replace(LIMIT, '')
                    self.assertFalse(report_ok(''.join(bad), 3, guest))

    def test_nt_report_accepts_service_fields_before_unavailable_log(self):
        denied = ('rdcps2\nStart type: <unreadable>\nFile: <unreadable>\n'
                  'File version: <unreadable>\nService state could not be read.\n')
        readable = ('rdcsmb\nStart type: 1\nFile: rdcsmb.sys\n'
                    'File version: 1.0.0.0\nService state: 4\n')
        for guest in ('xp', 'nt4'):
            original = report(guest=guest)
            marker = 'Drivers and logs\n' + LIMIT
            for name, body, expected in (
                    ('access denied', denied + LIMIT, True),
                    ('SCM readable', denied.replace('Service state could not be read.',
                                                   'Service state: 4') + LIMIT, True),
                    ('multiple services', denied + readable + LIMIT, True),
                    ('missing marker', denied, False),
                    ('duplicate marker', denied + LIMIT + '\n' + LIMIT, False),
                    ('missing field', denied.replace('File: <unreadable>\n', '') + LIMIT, False),
                    ('bad state', denied.replace('Service state could not be read.',
                                                 'Service state: invalid') + LIMIT, False),
                    ('record after marker', LIMIT + '\n' + denied, False)):
                with self.subTest(guest=guest, case=name):
                    saved = original.replace(marker, 'Drivers and logs\n' + body)
                    self.assertEqual(expected, report_ok(saved, 3, guest))

    def test_pointer_pass(self):
        boots = {'stage': Capture(STAGE), 'read': reading(
            LOG, ('drag', MOVE), ('tap', TAP),
            ('scroll-down', '4000 WM_MOUSEWHEEL -120 0\nend 11000'),
            ('scroll-up', '4000 WM_MOUSEWHEEL 120 0\nend 11000'))}
        self.assert_pass('ptr-98se', boots)

    def test_pointer_registry_rejects_retired_ps2_refusal_value(self):
        events = (('drag', MOVE), ('tap', TAP),
                  ('scroll-down', '4000 WM_MOUSEWHEEL -120 0\nend 11000'),
                  ('scroll-up', '4000 WM_MOUSEWHEEL 120 0\nend 11000'))
        boots = {'stage': Capture(STAGE), 'read': reading(LOG, *events)}
        self.assert_pass('ptr-98se', boots)
        invalid = refusal((1, 6, 34), values=((26, 0x12),))
        boots['read'] = reading(LOG, *events, diagnostic=invalid)
        checks = judge('ptr-98se', boots)
        self.assertEqual(['read.registry'], [name for name, row in checks.items()
                                            if row['status'] != 'PASS'])
        self.assertEqual('Invalid refusal record in WinHid registry export', checks['read.registry']['detail'])
        current = refusal((1, 6, 34))
        # A second copy of the Diagnostics key, its record in another slot.
        retired = refusal((1, 6, 34), values=((26, 0x12),)).replace('"Refusal0"=', '"Refusal1"=', 1)
        for label, reg in (('valid first', current + '\n' + retired),
                           ('retired first', retired + '\n' + current)):
            with self.subTest(sections=label):
                boots['read'] = reading(LOG, *events, diagnostic=reg)
                checks = judge('ptr-98se', boots)
                self.assertEqual(['read.registry'], [name for name, row in checks.items()
                                                    if row['status'] != 'PASS'])

    def test_smbxp_package_hashes_match_stage(self):
        hashes = {name: hashlib.sha256(name.encode('ascii')).hexdigest() for name in SMB_PACKAGE}
        changed = {**hashes, 'rdcsmb.sys': '0' * 64}
        with temporary_directory() as temp:
            for actual, staged, status in ((hashes, hashes, 'PASS'),
                                           (changed, hashes, 'FAIL'),
                                           (hashes, None, 'FAIL')):
                with self.subTest(actual=actual, staged=staged):
                    result = {'leg': 'smbxp', 'observations': {}, 'error': '',
                              'package_sha256': actual, 'staged_package_sha256': staged}
                    with redirect_stdout(io.StringIO()):
                        record_result(Path(temp), result, save=False)
                    self.assertEqual(status, result['checks']['package.hashes']['status'])

    def test_smbxp_evidence_and_mutations(self):
        def make(phase, *body, **evidence):
            return Capture(f'E0 BOOT nt\nE0 BEGIN {phase}\n' + ''.join(body) +
                           f'E0 END {phase}\nE0 POWEROFF\n', **evidence)

        self.assertEqual(('install', 'override', 'discover', 'after'), phase_plan('smb', 'xp'))
        # The instance, the after boot's controller row (started, problem 0),
        # the find record (exit 0), the RDCSMB start and the pad attachment come
        # from a real XP run. The controller-enum listing and the move-four
        # capture below are synthetic: that run had no restart Enum query and
        # no move-four reading.
        instance = r'PCI\VEN_8086&DEV_2930&SUBSYS_11001AF4&REV_02\3&11583659&0&FB'
        pci = f'0 | status=00000008 | problem=0 | {instance} | SMBus Touch Pad Controller (RDC)'
        events = 'inject-begin 3900\n4000 WM_MOUSEMOVE 10 10\n4200 WM_MOUSEMOVE 20 10\ninject-end 4500\nend 7200'

        def motion(name):
            return f'E0 WANT {name}\nE0 PROBE-BEGIN {name}\n' + block(name, events)

        names = ('move-one', 'move-two', 'move-three')
        play = ''.join(motion(name) for name in names[:2])
        third = motion('move-three')
        sample = {'configured': 1, 'bad': 0, 'version-reads': 1, 'map-writes': 5, 'reports': 10}
        model = {name: {'before': sample, 'after': dict(sample, reports=20)} for name in names}
        pad = ('winusbnt: smbus: syn: Synaptics pad, RMI4 SMBus version 2\n'
               'winusbnt: smbus: syn on ich9: touch pad on SMBus (polled), gestures\n')
        discovery = 'winusbnt: smbus: mouse discovery: 1 interfaces, 1 PS/2 IDs, first PNP0F13\n'
        removed = block('removed', f'E0CM: remove {instance}\nE0CM: done, restart needed')
        refusal = removed + 'E0 EXIT remove =3\n' + block('controller-after-remove', pci)
        starts = 'E0 EXIT install-controller =0\nE0 EXIT install-mouse =0\n'

        def read(phase='discover', mode=2, addr=0, log=discovery + pad,
                 controller=pci, first=play, end=refusal + third, counters=model):
            settings = (f'    Smbus REG_DWORD 0x{mode:x}\n    SmbusTouchpad REG_DWORD 0x{addr:x}\n'
                        '    DebugLevel REG_DWORD 0x1\n    DebugPort REG_DWORD 0x2f8')
            return make(phase, block('controller', controller),
                        block('settings-smb', settings), first, end,
                        played=names if phase == 'discover' else names[:2],
                        driver_log=log, model=counters)

        row = f'4 | status=0180200A | problem=0 | {instance} | SM Bus Controller'
        key = 'HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Enum\\' + instance
        enum = ('\n! REG.EXE VERSION 3.0\n\n' + key + '\n'
                '    DeviceDesc\tREG_SZ\tSM Bus Controller\n'
                '    Capabilities\tREG_DWORD\t0x0\n'
                '    Service\tREG_SZ\trdcsmb\n'
                '    Mfg\tREG_SZ\tRDC\n\n' +
                ''.join(f'{key}\\{sub}\n' for sub in ('Device Parameters', 'LogConf', 'Control')))
        rebind = ('winusbnt: smbus: mouse discovery: 2 interfaces, 1 PS/2 IDs, first PNP0F13\n'
                  'winusbnt: nt: rdcsmb 0.1.0.0, log level 1 (as read 1)\n'
                  'winusbnt: pointer class driver connected\n'
                  'winusbnt: smbus: mouse discovery: 3 interfaces, 1 PS/2 IDs, first PNP0F13\n'
                  'winusbnt: smbus: rmi4 2c: Synaptics TM3053-003, RMI4 SMBus version 2, '
                  'F12 3000x2000, 5 objects, F30 buttons (click pad)\n'
                  'winusbnt: smbus: rmi4 2c on SMBus 2930 at 00:1f.3: touch pad on SMBus (polled), gestures\n')
        fourth = motion('move-four')
        rising = {'move-four': {'before': sample, 'after': dict(sample, reports=20)}}

        def after(tree=row, found=instance, code=0, listing=enum, listed=0, move=fourth,
                  log=rebind, counters=rising, early='', late='', played=('move-four',)):
            records = (block('controller', tree) + block('controller-find', found) +
                       f'E0 EXIT controller-find ={code}\n')
            enumerated = (block('controller-enum', listing) +
                          f'E0 EXIT controller-enum ={listed}\n') if listing is not None else ''
            return Capture(f'E0 BOOT nt\n{early}E0 BEGIN after\n{records}{enumerated}{move}'
                           f'E0 END after\n{late}E0 POWEROFF\n',
                           played=played, driver_log=log, model=counters)

        boots = {'install': make('install', starts),
                 'override': read('override', 1, 0x2c, pad, end=''),
                 'discover': read(),
                 'after': after()}
        stopped = pci.replace('00000008', '00000000')
        checks = judge('smbxp', boots)
        self.assertEqual([], [key for key, row in checks.items() if row['status'] != 'PASS'])
        self.assertEqual({'discover.removal.refused', 'discover.removal.restart'},
                         {key for key in checks if key.startswith('discover.removal')})
        self.assertEqual('DeviceDesc SM Bus Controller, FriendlyName (absent)',
                         checks['discover.removal.restart']['detail'])
        named = enum.replace('    Mfg', '    FriendlyName\tREG_SZ\tSMBus Touch Pad Controller (RDC)\n    Mfg')
        for listing in (named, enum.replace('\t', '    '), enum.replace('rdcsmb', 'RdcSmb')):
            with self.subTest(listing=listing):
                checks = judge('smbxp', dict(boots, after=after(listing=listing)))
                self.assertEqual('PASS', checks['discover.removal.restart']['status'])
        self.assertIn('FriendlyName SMBus Touch Pad Controller (RDC)',
                      judge('smbxp', dict(boots, after=after(listing=named)))[
                          'discover.removal.restart']['detail'])

        for check, bad in (
                ('ids', read(log=discovery.replace('PNP0F13', 'PNP0F03') + pad)),
                ('ids', read(log=pad + discovery)),
                ('ids', read(log=discovery.removeprefix('winusbnt: ') + pad)),
                ('settings', read(addr=0x2c)),
                ('pad', read(log=discovery)),
                ('controller', read(controller=pci.replace('problem=0', 'problem=10'))),
                ('controller', read(controller=stopped)),
                ('controller', read(controller=instance)),
                ('move-two.pointer', read(first=play.replace('20 10', '10 10'))),
                ('move-two.traffic', read(counters=dict(model, **{
                    'move-two': {'before': sample, 'after': sample}}))),
                ('move-one.traffic', read(counters=dict(model, **{
                    'move-one': {'before': sample, 'after': dict(sample, reports=20, bad=1)}}))),
                ('removal.refused', read(end=block('removed', f'E0CM: remove {instance}\nE0CM: done') +
                                         'E0 EXIT remove =0\n')),
                ('removal.refused', read(end=refusal.replace('=3', '=2') + third)),
                ('removal.refused', read(end='E0 EXIT remove =0\n' + refusal + third)),
                ('removal.refused', read(end=refusal.replace(', restart needed', '') + third)),
                ('removal.refused', read(end=refusal.replace('2930', '2931', 1) + third)),
                ('removal.refused', read(end=refusal.replace('problem=0', 'problem=10') + third)),
                ('removal.refused', read(end=third + refusal)),
                ('removal.refused', read(end='E0 END discover\n' + refusal + third)),
                ('removal.refused', read(first=refusal + play, end=third)),
                ('removal.refused', read(end=refusal + third.replace('20 10', '10 10'))),
                ('removal.refused', read(counters=dict(model, **{
                    'move-three': {'before': sample, 'after': sample}}))),
                ('removal.refused', read(counters={name: model[name] for name in names[:2]})),
                ('completed', read(end=refusal + third + 'E0 ERROR discover\n'))):
            with self.subTest(check=check, capture=bad):
                self.assertEqual('FAIL', judge('smbxp', dict(boots, discover=bad))['discover.' + check]['status'])

        attach = rebind.splitlines(keepends=True)[-1]
        banner = 'winusbnt: nt: rdcsmb 0.1.0.0, log level 1 (as read 1)\n'
        other = instance.replace('&FB', '&F8')
        subkey = enum.replace('    Service\tREG_SZ\trdcsmb\n', '    Service\tREG_SZ\tpci\n') + (
            key + '\\Control\n    Service\tREG_SZ\trdcsmb\n')
        enum_record = block('controller-enum', enum) + 'E0 EXIT controller-enum =0\n'
        for label, bad in (
                ('no pad attachment', after(log=rebind.replace(attach, ''))),
                ('pad attachment before the start', after(log=attach + rebind.replace(attach, ''))),
                ('no RDCSMB start', after(log=rebind.replace(banner, ''))),
                ('no driver log', after(log=None)),
                ('not started', after(tree=row.replace('0180200A', '01802002'))),
                ('problem nonzero', after(tree=row.replace('problem=0', 'problem=10'))),
                ('controller absent', after(tree='', found='', code=1)),
                ('different instance', after(tree=row.replace(instance, other), found=other,
                                             listing=enum.replace(instance, other))),
                ('find differs from the tree', after(found=other)),
                ('find exit 1', after(code=1)),
                ('Service not rdcsmb', after(listing=enum.replace('rdcsmb', 'pci'))),
                ('Service not REG_SZ', after(listing=enum.replace('Service\tREG_SZ', 'Service\tREG_EXPAND_SZ'))),
                ('Service missing', after(listing=enum.replace('    Service\tREG_SZ\trdcsmb\n', ''))),
                ('Service twice', after(listing=enum.replace('    Mfg', '    Service\tREG_SZ\trdcsmb\n    Mfg'))),
                ('Service only in a subkey', after(listing=subkey)),
                ('Service only under a lowercase subkey header', after(listing=enum.replace(
                    '    Service\tREG_SZ\trdcsmb\n', '') + (
                    key.lower() + '\\control\n    Service\tREG_SZ\trdcsmb\n'))),
                ('Service data with a leading blank', after(listing=enum.replace(
                    'Service\tREG_SZ\trdcsmb', 'Service\tREG_SZ\t rdcsmb'))),
                ('Service data with a trailing blank', after(listing=enum.replace(
                    'Service\tREG_SZ\trdcsmb', 'Service\tREG_SZ\trdcsmb '))),
                ('Service data with a trailing vertical tab', after(listing=enum.replace(
                    'Service\tREG_SZ\trdcsmb', 'Service\tREG_SZ\trdcsmb\x0b'))),
                ('Service data with a trailing form feed', after(listing=enum.replace(
                    'Service\tREG_SZ\trdcsmb', 'Service\tREG_SZ\trdcsmb\x0c'))),
                ('Service data with a leading blank, space layout', after(listing=enum.replace(
                    '\t', '    ').replace('REG_SZ    rdcsmb', 'REG_SZ     rdcsmb'))),
                ('Enum listing with a stray line', after(listing=enum.replace(
                    '    Service\tREG_SZ\trdcsmb\n', 'junk\n    Service\tREG_SZ\trdcsmb\n'))),
                ('Enum listing with a bare carriage return in a value', after(listing=enum.replace(
                    'Service\tREG_SZ\trdcsmb', 'Service\tREG_SZ\trdcsmb\rjunk'))),
                ('Enum listing with a fragment after a marker-like value', after(listing=enum.replace(
                    '    Mfg\tREG_SZ\tRDC', '    Mfg\tREG_SZ\tE0 LOG-END controller-enum x\rrdcsmb'))),
                ('Enum banner after the first line', after(listing=enum.replace(
                    '    Capabilities', '! REG.EXE VERSION 3.0\n    Capabilities'))),
                ('Enum header with garbage', after(listing=enum.replace(
                    '    Capabilities', 'HKEY_ garbage\n    Capabilities'))),
                ('Enum value name with NUL', after(listing=enum.replace('    Mfg', '    \x00Mfg'))),
                ('Enum value data with DEL', after(listing=enum.replace('\tRDC', '\tR\x7fDC'))),
                ('Enum key of another instance', after(listing=enum.replace(instance, other))),
                ('reg query failed', after(listed=1)),
                ('no enum record', after(listing=None)),
                ('missing move-four', after(move='', played=())),
                ('move-four not played', after(played=())),
                ('move-four without pointer events', after(move=fourth.replace('20 10', '10 10'))),
                ('move-four counter not rising', after(counters={
                    'move-four': {'before': sample, 'after': sample}})),
                ('move-four counters missing', after(counters={})),
                ('enum record before the phase', after(listing=None, early=enum_record)),
                ('move-four after the phase', after(move='', late=fourth)),
                ('records before the phase', Capture(
                    'E0 BOOT nt\n' + block('controller', row) + block('controller-find', instance) +
                    'E0 EXIT controller-find =0\nE0 BEGIN after\n' + enum_record + fourth +
                    'E0 END after\nE0 POWEROFF\n', played=('move-four',), driver_log=rebind, model=rising)),
                ('batch error', after(move=fourth + 'E0 ERROR after\n')),
                ('no after boot', Capture())):
            with self.subTest(after=label):
                self.assertEqual('FAIL', judge('smbxp', dict(boots, after=bad))[
                    'discover.removal.restart']['status'])

        # The serial log reaches the judge through serial_text, as in
        # record_result: CRLF lines pass, a bare CR inside Service data stays.
        for label, listing, status in (
                ('CRLF listing', enum, 'PASS'),
                ('Service data with a bare CR', enum.replace(
                    'Service\tREG_SZ\trdcsmb\n', 'Service\tREG_SZ\trdcsmb\rjunk\n'), 'FAIL'),
                ('Service data ending in a CR before the CRLF', enum.replace(
                    'Service\tREG_SZ\trdcsmb\n', 'Service\tREG_SZ\trdcsmb\r\n'), 'FAIL'),
                ('Service as the last value, CR before the CRLF',
                 '\n! REG.EXE VERSION 3.0\n\n' + key + '\n    Service\tREG_SZ\trdcsmb\r\n', 'FAIL'),
                ('Service as the last value, clean',
                 '\n! REG.EXE VERSION 3.0\n\n' + key + '\n    Service\tREG_SZ\trdcsmb\n', 'PASS'),
                ('Service row ending in three CRs', enum.replace(
                    'Service\tREG_SZ\trdcsmb\n', 'Service\tREG_SZ\trdcsmb\r\r\n'), 'FAIL'),
                ('Service row forged behind marker text', enum.replace(
                    '    Service\tREG_SZ\trdcsmb\n', '').replace(
                    '    Mfg\tREG_SZ\tRDC', '    Mfg\tREG_SZ\tE0 LOG-END controller-enum x\r'
                    '    Service\tREG_SZ\trdcsmb'), 'FAIL'),
                ('Value ending in marker text stays data', enum.replace(
                    '    Mfg\tREG_SZ\tRDC\n', '    Mfg\tREG_SZ\tE0 LOG-END controller-enum\n'), 'PASS')):
            with self.subTest(serial=label):
                capture = after(listing=listing)
                raw = capture.serial.replace('\n', '\r\n').encode('latin-1')
                ingested = dataclasses.replace(capture, serial=serial_text(raw))
                self.assertEqual(status, judge('smbxp', dict(boots, after=ingested))[
                    'discover.removal.restart']['status'])

    def test_missing_capture_fails(self):
        for leg in LEGS:
            with self.subTest(leg=leg):
                checks = judge(leg, {})
                self.assertTrue(checks)
                self.assertEqual([], [name for name, row in checks.items()
                                      if row['status'] != 'FAIL'])

    def test_registry_requires_values_in_winhid_section(self):
        read = reading(LOG)
        header = '[HKEY_LOCAL_MACHINE\\Software\\RDC\\WinHid]'
        self.assertEqual('PASS', judge('ptr-98se', {'read': read})['read.registry']['status'])
        misplaced = Capture(read.serial.replace(header, header + '\n' + header[:-1] + '\\Device0]'))
        self.assertEqual('FAIL', judge('ptr-98se', {'read': misplaced})['read.registry']['status'])
        extra = Capture(read.serial.replace('"DebugLevel"=hex:01,00,00,00',
                                           '"DebugLevel"=hex:01,00,00,00,00'))
        self.assertEqual('FAIL', judge('ptr-98se', {'read': extra})['read.registry']['status'])

    def test_9x_start_exit_code(self):
        batch = make_phase('config', 'cf32', '98se')
        self.assertIn(r'RDEXEC.BAT start-exit /log C:\RDCRIG\STARTERR\BAD.TXT', batch)
        for marker, expected in (('', 'FAIL'), ('E0 EXIT start-exit =0\n', 'FAIL'),
                                 ('E0 EXIT start-exit =2\n', 'PASS')):
            checks = judge('cf32-98se', {'config': Capture(marker)})
            self.assertEqual(expected, checks['config.start-exit']['status'])

    def test_95_fallback_requires_opposite_directions_on_same_route(self):
        boots = {'stage': Capture(STAGE), 'read': reading(
            LOG, ('drag', MOVE), ('tap', TAP),
            ('scroll-down', '4000 WM_VSCROLL 1\nend 11000'),
            ('scroll-up', '4000 WM_VSCROLL 0\nend 11000'), guest='95')}
        checks = self.assert_pass('ptr-95', boots)
        self.assertEqual('WM_VSCROLL', checks['read.wheel-route']['detail'])
        read = boots['read']
        boots['read'] = Capture(read.serial.replace('WM_VSCROLL 0', 'WM_MOUSEWHEEL 120'), read.played)
        self.assertEqual('FAIL', judge('ptr-95', boots)['read.wheel-route']['status'])

    def test_restart_matches_the_rendered_refusal_heading(self):
        restart = reading('', diagnostic=refusal((1, 6, 34)), extra=EARLIER_REFUSAL, tag='restart')
        checks = judge('noirq-98se', {'restart': restart})
        self.assertEqual('PASS', checks['restart.earlier-refusal']['status'])

    def test_noirq_poll_requires_all_keyboard_events_during_drag_in_order(self):
        required = POLL_KEYS
        for guest in ('98se', 'me', '95'):
            for case, keys, after, status in (
                    ('complete', required, [], 'PASS'),
                    ('no keys', [], [], 'FAIL'),
                    ('missing make', required[1:], [], 'FAIL'),
                    ('missing break', required[:-1], [], 'FAIL'),
                    ('wrong order', required[:4] + ['4700 WM_KEYUP 90', '4800 WM_KEYDOWN 90'],
                     [], 'FAIL'),
                    ('extra key', required + ['4900 WM_KEYDOWN 66', '5000 WM_KEYUP 66'],
                     [], 'FAIL'),
                    ('late break', required[:-1], ['6010 WM_KEYUP 90'], 'FAIL')):
                with self.subTest(guest=guest, case=case):
                    events = '\n'.join(['inject-begin 3900', *MOVE.splitlines()[:2],
                                        *keys, 'inject-end 6000', *after, 'end 11000'])
                    poll = reading(POLL, ('keys', events), ('tap', TAP), tag='poll', guest=guest,
                                   poll=1, anchored=False)
                    checks = judge('noirq-' + guest, {'poll': poll})
                    self.assertEqual(status, checks['poll.keys-injected']['status'])

    def test_poll_tap_waits_for_release_until_probe_end(self):
        down = '6564 WM_LBUTTONDOWN 45 20'
        up = '8484 WM_LBUTTONUP 45 20'
        for label, press, release, expected in (
                ('late release', down, up, 'PASS'),
                ('late press', '8250 WM_LBUTTONDOWN 45 20', up, 'FAIL'),
                ('after probe end', down, '11001 WM_LBUTTONUP 45 20', 'FAIL'),
                ('missing release', down, '', 'FAIL')):
            with self.subTest(label=label):
                rows = ['inject-begin 6000', 'inject-end 6715']
                if label != 'late press':
                    rows.insert(1, press)
                else:
                    rows.append(press)
                if release:
                    rows.append(release)
                rows.append('end 11000')
                poll = reading(POLL, ('tap', '\n'.join(rows)), tag='poll', poll=1, anchored=False)
                tap = judge('noirq-98se', {'poll': poll})['poll.tap']
                self.assertEqual(expected, tap['status'])
                if expected == 'PASS':
                    self.assertEqual('1920 guest ms between press and release', tap['detail'])

    def test_noirq_poll_batch_requests_keyboard_drag_and_tap(self):
        for guest in ('98se', 'me', '95'):
            with self.subTest(guest=guest):
                batch = make_phase('poll', 'noirq', guest)
                self.assertEqual(['keys', 'tap'], re.findall(r'^echo E0 WANT (\w+)>COM1$', batch, re.M))

    def test_noirq_pass_and_poll_motion_forbidden_on_first_boot(self):
        boots = {'stage': Capture(STAGE),
                 'refuse': reading(NOIRQ, ('drag', 'end 11000'), tag='refuse',
                                   diagnostic=refusal((1, 6, 34))),
                 'restart': reading('', diagnostic=refusal((1, 6, 34)), extra=EARLIER_REFUSAL, tag='restart'),
                 'poll': reading(POLL, ('keys', MOVE.replace('end 11000', '\n'.join(
                                     [*POLL_KEYS, 'end 11000']))), ('tap', TAP),
                                 diagnostic=refusal((1, 6, 23)), poll=1, tag='poll')}
        self.assert_pass('noirq-98se', boots)
        boots['refuse'] = reading(NOIRQ, ('drag', MOVE), tag='refuse',
                                  diagnostic=refusal((1, 6, 34)))
        self.assertEqual('FAIL', judge('noirq-98se', boots)['refuse.no-motion']['status'])

    def test_noirq_report_requires_state_and_reason_on_the_ps2_device(self):
        for tag, reason, log, poll in (('refuse', 34, NOIRQ, 0), ('poll', 23, POLL, 1)):
            original = reading(log, tag=tag, diagnostic=refusal((1, 6, reason)), poll=poll)
            saved = original.block('report')
            heading = 'PS/2 Synaptics (RDCHID.VXD) - ' + NOIRQ_DEVICE[tag]
            state, why = heading.split(' - Why: ')
            wrong_reason = NOIRQ_DEVICE['poll' if tag == 'refuse' else 'refuse'].split(' - Why: ')[1]
            for case, changed, expected in (
                    ('correct', saved, 'PASS'),
                    ('served', saved.replace(heading, PS2_SERVED), 'FAIL'),
                    ('missing reason', saved.replace(heading, state), 'FAIL'),
                    ('wrong reason', saved.replace(why, wrong_reason), 'FAIL'),
                    ('other bus', saved.replace(heading, heading.replace('PS/2 Synaptics', 'SMBus RMI4')), 'FAIL'),
                    ('other function', saved.replace('Function: 1', 'Function: 2'), 'FAIL'),
                    ('outside Devices', saved.replace(heading, PS2_SERVED)
                     .replace('No refusal records.', 'No refusal records.\n' + heading), 'FAIL')):
                with self.subTest(tag=tag, case=case):
                    serial = original.serial.replace(block('report', saved), block('report', changed))
                    rows = judge('noirq-98se', {tag: Capture(serial)})
                    self.assertEqual(expected, rows[f'{tag}.report']['status'], case)

    def test_noirq_matches_earlier_start_to_same_record(self):
        separate = (EARLIER_REFUSAL.replace('Reason: 34', 'Reason: 23') + '\n' +
                    EARLIER_REFUSAL.replace('from an earlier start', 'current start'))
        restart = reading('', diagnostic=refusal((1, 6, 34)), extra=separate, tag='restart')
        checks = judge('noirq-98se', {'restart': restart})
        self.assertEqual('FAIL', checks['restart.earlier-refusal']['status'])

    def test_level_two_requires_per_packet_lines_and_checks_privacy(self):
        keys = MOVE.replace('end 11000', '\n'.join([*POLL_KEYS, 'end 11000']))
        boots = {'stage': Capture(stage_fixture(0)),
                 'level0': reading('Start head\nRing (oldest first)', ('keys', keys),
                                   settings='00,00,00,00', tag='level0', guest='me'),
                 'level1': reading(LOG, ('keys', keys), tag='level1', guest='me'),
                 'level2': reading(LOG.replace('level 1', 'level 2') + '\nps2: packet 80 00',
                                   ('keys', keys), settings='02,00,00,00',
                                   tag='level2', guest='me')}
        read = boots['level2']
        saved = read.block('report')
        updated = saved.replace('ps2: touchpad Synaptics 7.2 on IRQ 12\n\nRing',
                                'ps2: touchpad Synaptics 7.2 on IRQ 12\nps2: packet 80 00\n\nRing', 1)
        boots['level2'] = Capture(read.serial.replace(block('report', saved), block('report', updated)), read.played)
        self.assert_pass('levels-me', boots)
        read = boots['level2']
        unmarked = Capture(read.serial.replace('E0 DONE keys\n', ''), read.played)
        checks = judge('levels-me', {'level2': unmarked})
        self.assertEqual('PASS', checks['level2.keys-injected']['status'])
        self.assertEqual('FAIL', checks['level2.keyboard-private']['status'])
        boots['level2'] = Capture(read.serial.replace('ps2: packet 80 00', 'vxd: keyboard scan code 1e'),
                                  read.played)
        checks = judge('levels-me', boots)
        self.assertEqual('FAIL', checks['level2.packet-lines']['status'])
        self.assertEqual('FAIL', checks['level2.keyboard-private']['status'])

    def test_levels_require_warning_before_each_log_only_at_two(self):
        warning = LOG_WARNING + '\n'
        for level in range(3):
            tag = f'level{level}'
            startup = LOG.replace('level 1', f'level {level}') if level else ''
            original = reading(startup, settings=f'0{level},00,00,00', tag=tag)
            for name in ('log', 'report'):
                body = original.block(name)
                start = 'Log flags: 00000000\n'
                level_line = f'RDCHID.VXD log level: {level}\n'
                if level == 2:
                    without = body.replace(warning + start, start)
                    cases = (
                        ('missing', without),
                        ('duplicate', body.replace(start, warning + start)),
                        ('misplaced', without.replace('Start head\n', 'Start head\n' + warning)),
                        ('altered', body.replace(warning + start, warning.lower() + start)),
                    )
                else:
                    cases = (
                        ('before log', body.replace(start, warning + start)),
                        ('inside log', body.replace('Start head\n', 'Start head\n' + warning)),
                    )
                if name == 'report':
                    log_start = warning + start if level == 2 else start
                    wrong_level = 1 if level == 2 else 2
                    system_header = level_line + (warning if level == 2 else '')
                    cases += (
                        ('wrong System warning', body.replace(
                            system_header, level_line + ('' if level == 2 else warning), 1)),
                        ('missing log level', body.replace(level_line + log_start, log_start)),
                        ('wrong log level', body.replace(level_line + log_start,
                                                         f'RDCHID.VXD log level: {wrong_level}\n{log_start}')),
                    )
                for case, changed in (('correct', body), *cases):
                    expected = 'PASS' if case == 'correct' else 'FAIL'
                    with self.subTest(level=level, name=name, case=case):
                        serial = original.serial.replace(block(name, body), block(name, changed))
                        checks = judge('levels-98se', {tag: Capture(serial)})
                        self.assertEqual(expected, checks[f'{tag}.{name}']['status'])

    def test_levels_match_the_configured_level_in_each_reading(self):
        for level in range(3):
            tag = f'level{level}'
            startup = LOG.replace('level 1', f'level {level}') if level else ''
            original = reading(startup, settings=f'0{level},00,00,00', tag=tag, guest='me')
            checks = judge('levels-me', {tag: original})
            self.assertEqual('PASS', checks[f'{tag}.report']['status'])
            self.assertEqual('PASS', checks[f'{tag}.log']['status'])

            saved = original.block('report')
            level_line = f'RDCHID.VXD log level: {level}'
            wrong_line = f'RDCHID.VXD log level: {1 if level == 2 else 2}'
            drivers, log = saved.split('\nDrivers and logs\n', 1)
            command_log = original.block('log')
            for label, name, body, changed in (
                    ('System', 'report', saved,
                     drivers.replace(level_line, wrong_line) + '\nDrivers and logs\n' + log),
                    ('Drivers and logs', 'report', saved,
                     drivers + '\nDrivers and logs\n' + log.replace(level_line, wrong_line)),
                    ('/log startup', 'log', command_log,
                     command_log.replace(startup if level else 'No log bytes captured.',
                                         LOG.replace('level 1', f'level {1 if level == 2 else 2}'), 1))):
                with self.subTest(level=level, evidence=label):
                    self.assertNotEqual(body, changed)
                    serial = original.serial.replace(block(name, body), block(name, changed))
                    checks = judge('levels-me', {tag: Capture(serial)})
                    self.assertEqual('FAIL', checks[f'{tag}.{name}']['status'])

    def test_reading_report_matches_staged_settings_and_driver(self):
        for tag, poll, log, leg in (('read', 0, LOG, 'ptr-98se'),
                                    ('poll', 1, POLL, 'noirq-98se')):
            original = reading(log, tag=tag, poll=poll)
            saved = original.block('report')
            self.assertEqual('PASS', judge(leg, {tag: original})[f'{tag}.report']['status'])
            cases = (
                ('Options = ', 'Options = /NOPS2'),
                ('DebugLevel = 1', 'DebugLevel = 0'),
                (f'Ps2Poll = {poll}', f'Ps2Poll = {1 - poll}'),
                ('File: RDCHID.VXD', 'File: PLAT.VXD\nFile: RDCHID.VXD'),
                ('Version: 1.0', 'Version: 1.1'),
                ('SYSTEM.INI mouse.drv: rdcmou.drv', 'SYSTEM.INI mouse.drv: mouse.drv'),
                ('SYSTEM.INI mouse: *vmd', 'SYSTEM.INI mouse: *other'),
            )
            for field, value in cases:
                with self.subTest(tag=tag, field=field):
                    changed = saved.replace(field, value, 1)
                    self.assertNotEqual(saved, changed)
                    serial = original.serial.replace(block('report', saved), block('report', changed))
                    checks = judge(leg, {tag: Capture(serial)})
                    self.assertEqual('PASS', checks[f'{tag}.binding']['status'])
                    self.assertEqual('FAIL', checks[f'{tag}.report']['status'])

    def test_coexistence_report_matches_the_platform_switches(self):
        switches = 'SYSTEM.INI PLATDRV options: /NOPS2 /NOKBC /NOSMB /NOTP'
        for tag, expected, wrong in (('platform', '', switches + '\n'),
                                     ('switches', switches + '\n',
                                      switches.replace(' /NOTP', '') + '\n')):
            original = reading(LOG, tag=tag)
            saved = original.block('report')
            anchor = 'DOS USB driver presence could not be read.'
            for status, options in (('PASS', expected), ('FAIL', wrong)):
                with self.subTest(boot=tag, status=status):
                    body = saved.replace(switches + '\n', '')
                    changed = body.replace(anchor, options + anchor)
                    serial = original.serial.replace(block('report', saved), block('report', changed))
                    self.assertEqual(status, judge('coex-98se', {tag: Capture(serial)})[f'{tag}.report']['status'])

    def test_report_matches_the_guest_windows_build(self):
        for guest, good, wrong in (('98se', '2222', '1998'), ('98fe', '1998', '2222'),
                                   ('95', '1111', '2222'), ('me', '3000', '2222'),
                                   ('nt4', '1381', '950'), ('xp', '2600', '2222')):
            leg, tag = ('cf32-' + guest, 'config') if guest in ('xp', 'nt4') else ('ptr-' + guest, 'read')
            with self.subTest(guest=guest):
                original = reading(LOG, guest=guest, tag=tag)
                saved = original.block('report')
                self.assertEqual('PASS', judge(leg, {tag: original})[f'{tag}.report']['status'])
                changed = saved.replace(f'build {good}', f'build {wrong}')
                self.assertNotEqual(saved, changed)
                serial = original.serial.replace(block('report', saved), block('report', changed))
                checks = judge(leg, {tag: Capture(serial)})
                self.assertEqual('FAIL', checks[f'{tag}.report']['status'])
                if tag == 'config':
                    self.assertEqual('FAIL', checks['config.report-system']['status'])

    def test_reading_report_matches_the_nav50_profile(self):
        tag = 'level0'
        original = reading('', settings='00,00,00,00', tag=tag)
        saved = original.block('report')
        check = f'{tag}.report'
        self.assertEqual('PASS', judge('levels-98se', {tag: original})[check]['status'])
        for field, expected, wrong in (
                ('Model', 'Synaptics 7.2', 'Synaptics 7.3'),
                ('Protocol', '4', '5'),
                ('Route', '1', '2'),
                ('X minimum', '000005C0', '000005C1'),
                ('X maximum', '000015EC', '000015ED'),
                ('Y minimum', '00000580', '00000581'),
                ('Y maximum', '0000120A', '0000120B'),
                ('X units/mm', '85', '84'),
                ('Y units/mm', '64', '63'),
                ('Firmware 1', '00024717', '00024718')):
            with self.subTest(field=field):
                changed = saved.replace(f'{field}: {expected}\n', f'{field}: {wrong}\n', 1)
                self.assertNotEqual(saved, changed)
                # A correct field elsewhere in the report cannot make up for the wrong one.
                changed = changed.replace('\n\nCoexistence\n', f'\n{field}: {expected}\n\nCoexistence\n')
                serial = original.serial.replace(block('report', saved), block('report', changed))
                self.assertEqual('FAIL', judge('levels-98se', {tag: Capture(serial)})[check]['status'])

    def test_report_warnings_follow_each_read(self):
        warning = LOG_WARNING + '\n'
        for system_level in range(3):
            for log_level in range(3):
                saved = report(level=log_level, system_level=system_level)
                system_row = f'RDCHID.VXD log level: {system_level}\n'
                system_header = system_row + (warning if system_level == 2 else '')
                mutations = {
                    'correct': saved,
                    'wrong count in System': saved.replace(
                        system_header, system_row + warning * (2 if system_level == 2 else 1), 1),
                    'warning in Devices': saved.replace('\nDevices\n', '\nDevices\n' + warning, 1),
                }
                if system_level == 2:
                    mutations.update({
                        'missing from System': saved.replace(system_header, system_row, 1),
                        'misplaced in System': saved.replace(system_header, warning + system_row, 1),
                        'altered in System': saved.replace(system_header,
                                                           system_row + warning.lower(), 1),
                    })
                for name, body in mutations.items():
                    with self.subTest(system_level=system_level, log_level=log_level, case=name):
                        self.assertEqual(name == 'correct', report_ok(body, 3, '98se'))

    def test_level_zero_rejects_ordinary_lines_in_both_log_readings(self):
        tag = 'level0'
        original = reading('', settings='00,00,00,00', tag=tag)
        check = f'{tag}.ordinary-lines-absent'
        self.assertEqual('PASS', judge('levels-98se', {tag: original})[check]['status'])
        for name, heading in (('log', 'Start head'), ('report', 'Start head'),
                              ('report', 'Ring (oldest first)')):
            with self.subTest(name=name, heading=heading):
                body = original.block(name)
                changed = body.replace(heading + '\nNo log bytes captured.',
                                       heading + '\nps2: touchpad Synaptics 7.2 on IRQ 12', 1)
                serial = original.serial.replace(block(name, body), block(name, changed))
                checks = judge('levels-98se', {tag: Capture(serial)})
                self.assertEqual('PASS', checks[f'{tag}.log']['status'])
                self.assertEqual('PASS', checks[f'{tag}.report']['status'])
                self.assertEqual('FAIL', checks[check]['status'])

    def test_levels_require_startup_evidence_in_saved_log(self):
        empty = 'No log bytes captured.'
        for level in (1, 2):
            tag = f'level{level}'
            startup = LOG.replace('level 1', f'level {level}')
            banner, pad = startup.split('\n')
            original = reading(startup, settings=f'0{level},00,00,00', tag=tag)
            saved = original.block('report')
            for head, ring, full, version_status, pad_status in (
                    (startup, empty, False, 'PASS', 'PASS'),
                    (empty, empty, False, 'FAIL', 'FAIL'),
                    (empty, startup, False, 'FAIL', 'FAIL'),
                    ('vxd: later startup work', startup, True, 'PASS', 'PASS'),
                    (banner, pad, True, 'PASS', 'PASS'),
                    (banner, empty, True, 'PASS', 'FAIL'),
                    (pad, empty, False, 'FAIL', 'PASS')):
                with self.subTest(level=level, head=head, ring=ring, full=full):
                    flags = '00000002\nStart head full.' if full else '00000000'
                    changed = saved.replace(
                        f'Log flags: 00000000\nStart head\n{startup}\n\nRing (oldest first)\n{startup}',
                        f'Log flags: {flags}\nStart head\n{head}\n\nRing (oldest first)\n{ring}')
                    self.assertNotEqual(saved, changed)
                    serial = original.serial.replace(block('report', saved), block('report', changed))
                    checks = judge('levels-98se', {tag: Capture(serial)})
                    self.assertEqual('PASS', checks[f'{tag}.log']['status'])
                    self.assertEqual('PASS', checks[f'{tag}.report']['status'])
                    self.assertEqual((version_status, pad_status),
                                     (checks[f'{tag}.version']['status'], checks[f'{tag}.pad']['status']))

    def test_levels_reject_packets_from_all_buses_below_two(self):
        for level in (0, 1):
            tag = f'level{level}'
            for prefix in ('ps2', 'smb', 'i2c'):
                row = f'{prefix}: report 3 bytes: 08 00 00'
                for location in ('/log', 'Start head', 'Ring (oldest first)'):
                    with self.subTest(level=level, prefix=prefix, location=location):
                        log = 'Start head\nRing (oldest first)' if level == 0 else LOG
                        if location == '/log':
                            log += '\n' + row
                        original = reading(log, settings=f'0{level},00,00,00', tag=tag)
                        serial = original.serial
                        if location != '/log':
                            head, report_start, rest = serial.partition('E0 LOG-BEGIN report\n')
                            before = location + '\n'
                            if level == 0:
                                before += 'No log bytes captured.\n'
                            serial = head + report_start + rest.replace(before, location + '\n' + row + '\n', 1)
                        checks = judge('levels-98se', {tag: Capture(serial)})
                        self.assertEqual('PASS', checks[f'{tag}.log']['status'])
                        self.assertEqual('PASS', checks[f'{tag}.report']['status'])
                        self.assertEqual('FAIL', checks[f'{tag}.packet-lines']['status'])

    def test_level_two_packet_evidence_requires_ps2(self):
        tag = 'level2'
        for prefix, expected in (('smb', 'FAIL'), ('i2c', 'FAIL'), ('ps2', 'PASS')):
            with self.subTest(prefix=prefix):
                original = reading(LOG.replace('level 1', 'level 2')
                                   + f'\n{prefix}: report 3 bytes: 08 00 00',
                                   settings='02,00,00,00', tag=tag)
                checks = judge('levels-98se', {tag: original})
                self.assertEqual('PASS', checks[f'{tag}.log']['status'])
                self.assertEqual(expected, checks[f'{tag}.packet-lines']['status'])

    def test_keyboard_private_rejects_injected_scan_bytes_in_every_log_copy(self):
        tag = 'level1'
        keys = MOVE.replace('end 11000', '\n'.join([*POLL_KEYS, 'end 11000']))
        original = reading(LOG, ('keys', keys), tag=tag)
        self.assertEqual('PASS', judge('levels-98se', {tag: original})[f'{tag}.keyboard-private']['status'])
        for name in ('log', 'report'):
            saved = original.block(name)
            for heading in ('Start head', 'Ring (oldest first)'):
                for row in ('vxd: rx 1E 9E', 'vxd: rx 2D 0xAD', r'vxd: rx 2C\xAC',
                            'vxd: rx 1E\nvxd: rx 9E\nvxd: rx 2D\nvxd: rx AD\nvxd: rx 2C\nvxd: rx AC',
                            'vxd: keyboard rx 1E 9E 2D AD 2C AC',
                            '1e,9E/2d:AD-2C|ac', '1E9e2DAD2cac',
                            '0x1e, 0X9e, 0x2d, 0xad, 0x2c, 0xac',
                            '1eh 9eh 2dh adh 2ch ach', '1E 9E\n2D AD\n2C AC',
                            '1e 9e 2d\nad 2c ac'):
                    with self.subTest(copy=name, heading=heading, row=row):
                        source = saved.replace(heading + '\nNo log bytes captured.',
                                               heading + '\n', 1)
                        changed = source.replace(heading + '\n',
                                                 heading + '\nvxd: log data\n' + row + '\n', 1)
                        self.assertNotEqual(source, changed)
                        serial = original.serial.replace(block(name, saved), block(name, changed), 1)
                        boot = Capture(serial, original.played)
                        self.assertEqual('FAIL', judge('levels-98se', {tag: boot})[
                            f'{tag}.keyboard-private']['status'])

    def test_keyboard_private_accepts_pointer_bytes_in_every_log_copy(self):
        tag = 'level2'
        keys = MOVE.replace('end 11000', '\n'.join([*POLL_KEYS, 'end 11000']))
        original = reading(LOG.replace('level 1', 'level 2'), ('keys', keys),
                           settings='02,00,00,00', tag=tag)
        packets = ('ps2: report 3 bytes: 08 1E 9E\n'
                   'smb: packet 09 2D AD\n'
                   'vxd: rx 9E\nvxd: rx 1E\n')
        for name in ('log', 'report'):
            saved = original.block(name)
            heading = 'Ring (oldest first)\n'
            changed = saved.replace(heading + 'No log bytes captured.', heading)
            changed = changed.replace(heading, heading + packets)
            self.assertNotEqual(saved, changed)
            boot = Capture(original.serial.replace(block(name, saved), block(name, changed), 1),
                           original.played)
            with self.subTest(copy=name):
                self.assertEqual('PASS', judge('levels-98se', {tag: boot})[
                    f'{tag}.keyboard-private']['status'])

    def test_levels_checks_report_head_and_ring(self):
        keys = MOVE.replace('end 11000', '\n'.join([*POLL_KEYS, 'end 11000']))
        for level in range(3):
            tag = f'level{level}'
            log = LOG.replace('level 1', f'level {level}') if level else ''
            original = reading(log, ('keys', keys), settings=f'0{level},00,00,00', tag=tag)
            for heading in ('Start head', 'Ring (oldest first)'):
                for row, check, expected in (
                        ('vxd: keyboard scan code 1e', 'keyboard-private', 'FAIL'),
                        ('i2c: report 6 bytes', 'keyboard-private', 'FAIL'),
                        ('i2c: report 6 bytes: 00 01 02', 'keyboard-private', 'FAIL'),
                        ('ps2: 8042 command byte read succeeded', 'keyboard-private', 'FAIL'),
                        ('ps2: packet 80 00', 'packet-lines', 'PASS' if level == 2 else 'FAIL')):
                    with self.subTest(level=level, heading=heading, row=row):
                        prefix, start, rest = original.serial.partition('E0 LOG-BEGIN report\n')
                        changed = prefix + start + rest.replace(heading + '\n', heading + '\n' + row + '\n', 1)
                        boot = Capture(changed, original.played)
                        checks = judge('levels-98se', {tag: boot})
                        self.assertEqual(expected, checks[f'{tag}.{check}']['status'])
        boot = Capture(original.serial.replace(SETUP_OMITTED, 'vxd: keyboard scan code 1e'),
                       original.played)
        self.assertEqual('PASS', judge('levels-98se', {tag: boot})[f'{tag}.keyboard-private']['status'])

    def test_9x_report_start_type_matches_same_boot_export(self):
        original = reading(LOG).serial
        start = 'Start type: 0'
        fallback = 'Start type: Windows device initialization'
        for serial, expected in (
                (original, 'PASS'),
                (original.replace(start, ''), 'FAIL'),
                (original.replace(start, fallback), 'FAIL'),
                (original.replace(start, 'Start type: 1'), 'FAIL'),
                (original.replace(block('vxd-reg', STATIC), block('vxd-reg', 'REGEDIT4'))
                 .replace(start, fallback), 'PASS'),
                (original.replace(block('vxd-reg', STATIC), block('vxd-reg', 'REGEDIT4')), 'FAIL'),
                (original.replace('\n"Start"=hex:00', '').replace(start, fallback), 'FAIL')):
            with self.subTest(expected=expected, start_type=serial.split('State: loaded\n')[1].splitlines()[0]):
                checks = judge('ptr-98se', {'read': Capture(serial)})
                self.assertEqual(expected, checks['read.report']['status'])

    def test_98se_sidecars_require_every_setting(self):
        base = (cf_settings() + block('vxd-reg', STATIC)
                + block('report', report()) + 'E0 EXIT quick =3\n'
                + block('ui-report', report(origin='Save Report'))
                + 'E0 UI snapshot-saved\nE0 UI quick-saved\n')
        first = snapshot('1010101A')
        later = dict(first, **snapshot('1010101B'))
        quick = quick_files('98se', 'Quick save', '010101', first)
        ui_quick = quick_files('98se', 'Quick save', '010102', first)
        groups = {'snap1': first, 'snap2': later, 'quick': quick,
                  'ui-snap': first, 'ui-quick': ui_quick}
        cases = (
            ('snap1', '1010101A.SET', 'snapshot-no-overwrite'),
            ('snap2', '1010101B.SET', 'snapshot-no-overwrite'),
            ('quick', next(name for name in quick if name.endswith('/RDCHSET.TXT')), 'quicksave'),
            ('ui-snap', '1010101A.SET', 'window-snapshot'),
            ('ui-quick', next(name for name in ui_quick if name.endswith('/RDCHSET.TXT')),
             'window-quicksave'),
        )
        for group, name, key in cases:
            for mutation, changed in (
                    ('unchanged', CF98_SETTINGS),
                    ('junk', 'junk'),
                    ('missing', CF98_SETTINGS.replace('WheelLines = 305419896\n', '')),
                    ('wrong', CF98_SETTINGS.replace('TouchpadSpeed = 2', 'TouchpadSpeed = 3')),
                    ('duplicate', CF98_SETTINGS + '\nTouchpadSpeed = 3')):
                with self.subTest(group=group, mutation=mutation):
                    captures = dict(groups)
                    captures[group] = dict(groups[group], **{name: changed.encode('ascii')})
                    if group == 'snap1':
                        captures['snap2'] = dict(later, **{name: changed.encode('ascii')})
                    serial = base + ''.join(files(tag, data) for tag, data in captures.items())
                    checks = judge('cf32-98se', {'config': Capture(serial)})
                    self.assertEqual('PASS' if mutation == 'unchanged' else 'FAIL',
                                     checks['config.' + key]['status'])

    def test_cf32_98se_requires_both_seeded_registry_values(self):
        secret = '"SecretToken"="rig-private-canary"'
        serial_touch = '"SerialTouch"=""'
        registry = CF98_REG
        settings = CF98_SETTINGS
        no_serial_touch = settings.replace('SerialTouch = \n', '')
        for case, export, dump, extra, settings_status, privacy_status in (
                ('both present', registry, settings, '', 'PASS', 'PASS'),
                ('missing secret', registry.replace(secret, ''), settings, '', 'PASS', 'FAIL'),
                ('wrong secret', registry.replace(secret, '"SecretToken"="different"'),
                 settings, '', 'PASS', 'FAIL'),
                ('secret under Device0', registry.replace(secret, '').replace(
                    '"TouchpadSpeed"', secret + '\n"TouchpadSpeed"'), settings, '', 'PASS', 'FAIL'),
                ('leaked secret data', registry, settings, block('log', 'rig-private-canary'),
                 'PASS', 'FAIL'),
                ('missing SerialTouch', registry.replace(serial_touch, ''), no_serial_touch,
                 '', 'FAIL', 'PASS'),
                ('missing output SerialTouch', registry, no_serial_touch, '', 'FAIL', 'PASS')):
            with self.subTest(case=case):
                capture = Capture(cf_settings(settings=dump, registry=export) + extra)
                checks = judge('cf32-98se', {'config': capture})
                self.assertEqual(settings_status, checks['config.settings']['status'])
                self.assertEqual(privacy_status, checks['config.settings-private']['status'])

    def test_cf32_batch_seeds_98se_settings_before_running_client(self):
        seed = '%RS% seed-settings SecretToken rig-private-canary'
        batch = make_phase('config', 'cf32', '98se').splitlines()
        self.assertIn(seed, batch)
        seed_index = batch.index(seed)
        self.assertEqual('if errorlevel 1 goto fail', batch[seed_index + 1])
        self.assertLess(seed_index, next(i for i, line in enumerate(batch) if 'RDEXEC.BAT log' in line))
        for guest in ('xp', 'nt4'):
            self.assertNotIn(seed, make_phase('config', 'cf32', guest))

    def test_98se_settings_ignores_unlisted_registry_values(self):
        registry = CF98_REG.replace('"Options"=""', '"Options"=""\n"Unrelated"=hex:01,02,03')
        rows = judge('cf32-98se', {'config': Capture(cf_settings(registry=registry))})
        self.assertEqual('PASS', rows['config.settings']['status'])

    def test_98se_secret_data_is_absent_from_all_client_outputs(self):
        base = cf_settings()
        leak = 'SecretToken = rig-private-canary'
        cases = [('withheld', '', 'PASS')]
        cases.extend((name, block(name, leak), 'FAIL') for name in ('log', 'report', 'ui-report'))
        cases.append(('settings', base.replace('Device0\n', leak + '\nDevice0\n'), 'FAIL'))
        cases.extend((group, files(group, {'other.txt': leak.encode('ascii')}), 'FAIL')
                     for group in ('snap1', 'snap2', 'quick', 'ui-snap', 'ui-quick'))
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as out:
            out.writestr('other.txt', leak)
        cases.append(('zip', files('quick', {'other.zip': archive.getvalue()}), 'FAIL'))
        for name, extra, status in cases:
            with self.subTest(output=name):
                rows = judge('cf32-98se', {'config': Capture(extra if name == 'settings' else base + extra)})
                row = rows.get('config.settings-private', {})
                self.assertEqual(status, row.get('status'))
                self.assertNotIn('rig-private-canary', row['detail'])

    def test_settings_rejects_type_marks_and_unknown_names(self):
        for name, body in (
                ('type mark', 'rdcps2\nPs2Poll = <unsupported value type>'),
                ('unknown name', 'rdcps2\nUnrelated = 0')):
            with self.subTest(mutation=name):
                rows = judge('cf32-xp', {'config': Capture(cf_settings('xp', body))})
                self.assertEqual('FAIL', rows['config.settings']['status'])

    def test_98se_registry_settings_require_driver_types(self):
        for name, old, new, settings in (
                ('numeric quoted string', '"WheelLines"=hex:78,56,' + '\\' + '\n  34,12',
                 '"WheelLines"="305419896"', CF98_SETTINGS),
                ('options DWORD', '"Options"=""', '"Options"=dword:00000000',
                 CF98_SETTINGS.replace('Options = \n', 'Options = 0\n')),
                ('options expand string', '"Options"=""', '"Options"=hex(2):00', CF98_SETTINGS)):
            with self.subTest(mutation=name):
                boot = Capture(cf_settings(settings=settings, registry=CF98_REG.replace(old, new)))
                rows = judge('cf32-98se', {'config': boot})
                self.assertEqual('FAIL', rows['config.settings']['status'])

    def test_client_settings_include_helper_strings_and_numeric_options(self):
        for guest in ('xp', '98se'):
            with self.subTest(guest=guest):
                source = r'HKCU\Software\RDC\WinHid'
                values = '\nBackKeys = Alt+Left\nForwardKeys = Alt+Right\nNoAutoScroll = EDIT'
                if guest == '98se':
                    values = CF98_SETTINGS + '\n' + source + values
                    serial = cf_settings(settings=values)
                else:
                    values = source + values
                    serial = cf_settings(guest, values)
                checks = judge(f'cf32-{guest}', {'config': Capture(serial)})
                self.assertEqual('PASS', checks['config.settings']['status'])
        names = ('BootWaitMs', 'ClockCheck', 'DebugPort', 'I2cHidAml', 'I2cHidGpio',
                 'NoPollTimer', 'TimerResolution')
        dump = 'rdcps2\n' + '\n'.join(f'{name} = 1' for name in names)
        checks = judge('cf32-xp', {'config': Capture(cf_settings('xp', dump))})
        self.assertEqual('PASS', checks['config.settings']['status'])

    def test_nt_settings_require_unsigned_decimal_for_numeric_names(self):
        for value in ('fast', '-1', '01', '4294967296'):
            with self.subTest(value=value):
                boot = Capture(cf_settings('xp', f'rdcps2\nMouseSpeed = {value}'))
                self.assertEqual('FAIL', judge('cf32-xp', {'config': boot})['config.settings']['status'])

    def test_next_settings_requires_the_saved_transition_read_back(self):
        original = reading(LOG, tag='restart')
        serial = re.sub(r'E0 LOG-BEGIN next-settings\n.*?E0 LOG-END next-settings\n', '', original.serial, flags=re.S)
        for body, expected in (
                (None, 'FAIL'),
                ('Options=\nDebugLevel=1 (4 bytes, type 3)\nPs2Poll=0 (4 bytes, type 3)', 'FAIL'),
                ('Options=\nDebugLevel=1 (4 bytes, type 3)\nPs2Poll=1 (4 bytes, type 3)', 'PASS')):
            with self.subTest(body=body):
                capture = Capture(serial + (block('next-settings', body) if body is not None else ''))
                rows = judge('noirq-98se', {'restart': capture})
                self.assertEqual(expected, rows.get('restart.next-settings', {}).get('status'))

    def test_noirq_requires_the_complete_refusal_and_configured_poll_interval(self):
        boot = reading(NOIRQ + ' by design', tag='refuse')
        poll = reading(POLL.replace('2 ms', '30 ms'), tag='poll', poll=1)
        rows = judge('noirq-98se', {'refuse': boot, 'poll': poll})
        for key in ('refuse.missing-irq-line', 'poll.interval'):
            with self.subTest(check=key):
                self.assertEqual('FAIL', rows[key]['status'])

    def test_coexist_log_explanation_must_be_an_exact_line(self):
        line = "i2c: the platform is too old to say whether it runs its own I2C client"
        boot = reading(LOG + '\nvxd: expected but did not see ' + line, tag='switches',
                       diagnostic=refusal((3, 2, 3)))
        self.assertEqual('FAIL', judge('coex-98se', {'switches': boot})['switches.i2c-held']['status'])

    def test_nt_snapshot_refusal_requires_both_exact_exits_and_empty_bundles(self):
        for guest in ('xp', 'nt4'):
            good = 'E0 EXIT snap1 =1\nE0 EXIT snap2 =1\n' + files('snap1', {}) + files('snap2', {})
            for group in ('snap1', 'snap2'):
                marker = f'E0 EXIT {group} =1\n'
                for label, serial, expected in (
                        ('good', good, 'PASS'),
                        ('incomplete', good.replace(marker, marker.replace('=1', '=3')), 'FAIL'),
                        ('missing exit', good.replace(marker, ''), 'FAIL'),
                        ('missing bundle', good.replace(files(group, {}), ''), 'FAIL'),
                        ('file', good.replace(files(group, {}), files(group, {'wrong.txt': b'x'})), 'FAIL')):
                    with self.subTest(guest=guest, group=group, mutation=label):
                        rows = judge('cf32-' + guest, {'config': Capture(serial)})
                        self.assertEqual(expected, rows['config.snapshot-unavailable']['status'])

    def test_configuration_log_requires_the_client_reading(self):
        for guest, code, log, expected in (
                ('xp', 3, LIMIT, 'PASS'), ('nt4', 3, LIMIT, 'PASS'),
                ('xp', 1, LIMIT, 'FAIL'), ('nt4', 3, '', 'FAIL'),
                ('98se', 0, 'arbitrary text', 'FAIL'),
                ('98se', 0, 'Log flags: 00000000\nStart head\nRing (oldest first)', 'FAIL'),
                ('98se', 0, 'Log flags: 00000000\nStart head\n' + LOG
                 + '\nRing (oldest first)\nNo log bytes captured.', 'PASS')):
            with self.subTest(guest=guest, code=code, log=log):
                rows = judge('cf32-' + guest, {'config': Capture(f'E0 EXIT log ={code}\n' + block('log', log))})
                self.assertEqual(expected, rows['config.log']['status'])

    def test_reading_settings_requires_valid_same_boot_values_and_success(self):
        good = 'HKLM\\Software\\RDC\\WinHid\nOptions = \nDebugLevel = 1\nPs2Poll = 0'
        serial = reading(LOG).serial
        for label, data, expected in (
                ('good', serial, 'PASS'),
                ('arbitrary text', serial.replace(block('settings', good), block('settings', 'junk')), 'FAIL'),
                ('wrong value', serial.replace('Ps2Poll = 0\nE0 LOG-END settings',
                                               'Ps2Poll = 1\nE0 LOG-END settings'), 'FAIL'),
                ('incomplete', serial.replace('EXIT settings =0', 'EXIT settings =3'), 'FAIL')):
            with self.subTest(mutation=label):
                rows = judge('ptr-98se', {'read': Capture(data)})
                self.assertEqual(expected, rows['read.settings']['status'])

    def test_98se_snapshot_requires_success_and_exact_file_sets(self):
        first = snapshot('1010101A')
        second = dict(first, **snapshot('1010101B'))
        base = cf_settings() + block('report', report())
        good_exits = 'E0 EXIT snap1 =0\nE0 EXIT snap2 =0\n'
        for key, serial in (
                ('snapshot-exits', base + good_exits.replace('snap1 =0', 'snap1 =3')
                 + files('snap1', first) + files('snap2', second)),
                ('snapshot-no-overwrite', base + good_exits
                 + files('snap1', first) + files('snap2', dict(second, **{'wrong.txt': b'extra'})))):
            with self.subTest(check=key):
                rows = judge('cf32-98se', {'config': Capture(serial)})
                self.assertEqual('FAIL', rows['config.' + key]['status'])

    def test_98se_ps2_sidecar_cannot_claim_an_unavailable_snapshot(self):
        first = snapshot('1010101A')
        key = '1010101A.SET'
        first[key] = (b'The snapshot of this device is not read on this version of the driver.\r\n'
                      + first[key])
        rows = snapshot_checks(first, dict(first, **snapshot('1010101B')))
        self.assertEqual('FAIL', rows['config.snapshot-no-overwrite']['status'])

    def test_read_back_requires_saved_helper_output(self):
        boot = reading(LOG)
        for body in (None, 'DevLoader=Other.vxd'):
            stage = 'E0 CHECK stage PASS\nE0 END stage\n'
            if body is not None:
                stage += block('stage', body)
            binding = '' if body is None else block('binding', body)
            data = re.sub(r'E0 LOG-BEGIN binding\n.*?E0 LOG-END binding\n', '', boot.serial, flags=re.S)
            rows = judge('ptr-98se', {'stage': Capture(stage), 'read': Capture(data + binding)})
            for key in ('stage.read-back', 'read.binding'):
                with self.subTest(check=key, body=body):
                    self.assertEqual('FAIL', rows[key]['status'])

    def test_capture_rejects_duplicate_transfers(self):
        for label, serial, reader in (
                ('text', block('log', LOG) + block('log', ''), Capture.block),
                ('files', files('snap1', {}) + files('snap1', {'wrong.txt': b'x'}), Capture.files)):
            with self.subTest(transfer=label):
                self.assertIsNone(reader(Capture(serial), 'log' if label == 'text' else 'snap1'))

    def test_quicksave_requires_file_list_and_exact_bundle(self):
        good = quick_files('nt4', 'Quick save', '010101')
        name = next(name for name in good if name.endswith('/README.TXT'))
        malformed = b'Read the report before you share it. REPORT.TXT RDCHSET.TXT README.TXT'
        base = cf_settings('nt4') + 'E0 EXIT quick =3\n'
        for label, entries in (
                ('extra root file', dict(good, **{'wrong.txt': b'extra'})),
                ('filenames in prose', dict(good, **{name: malformed}))):
            with self.subTest(mutation=label):
                rows = judge('cf32-nt4', {'config': Capture(base + files('quick', entries))})
                self.assertEqual('FAIL', rows['config.quicksave']['status'])

    def test_quicksave_zip_rejects_unlisted_directory_entries(self):
        entries = quick_files('xp', 'Quick save', '010101')
        name = next(name for name in entries if name.endswith('.zip'))
        archive = io.BytesIO(entries[name])
        with zipfile.ZipFile(archive, 'a') as out:
            out.writestr('unexpected/', b'')
        entries[name] = archive.getvalue()
        rows = judge('cf32-xp', {'config': Capture(files('quick', entries))})
        self.assertEqual('FAIL', rows['config.zip']['status'])

    def test_98se_report_rejects_junk_in_place_of_log_lines(self):
        good = report()
        self.assertTrue(report_ok(good, 3, '98se'))
        self.assertFalse(report_ok(good.replace('vxd: RDCHID 1.0, log level 1', 'arbitrary text'),
                                   3, '98se'))

    def test_configuration_reports_match_the_settings_switch(self):
        switch = 'rdcps2\nMouseSpeed = 1'
        plain = report(guest='nt4').replace(NO_SETTINGS, switch)
        window = plain.replace('Command line', 'Save Report')
        quick_report = plain.replace('Command line', 'Quick save')
        quick = quick_files('nt4', 'Quick save', '010101', settings=LIMIT + '\n' + switch)
        ui_quick = quick_files('nt4', 'Quick save', '010102', settings=LIMIT + '\n' + switch)
        base = cf_settings('nt4', switch)
        for target, replacement, status in (
                ('none', '', 'PASS'),
                ('report', 'MouseSpeed = 2', 'FAIL'),
                ('ui-report', 'MouseSpeed = <unsupported value type>', 'FAIL'),
                ('quick', 'MouseSpeed = 2', 'FAIL'),
                ('ui-quick', 'MouseSpeed = <unsupported value type>', 'FAIL')):
            with self.subTest(report=target):
                reports = {'report': plain, 'ui-report': window, 'quick': quick_report, 'ui-quick': quick_report}
                if target in reports:
                    reports[target] = reports[target].replace('MouseSpeed = 1', replacement)
                serial = base + block('report', reports['report']) + block('ui-report', reports['ui-report'])
                for group, entries in (('quick', quick), ('ui-quick', ui_quick)):
                    name = next(name for name in entries if name.endswith('/REPORT.TXT'))
                    serial += files(group, dict(entries, **{name: reports[group].encode('ascii')}))
                rows = judge('cf32-nt4', {'config': Capture(serial)})
                self.assertEqual(status, rows.get('config.report-settings', {}).get('status'))

    def test_static_registration_requires_values_in_the_service_key(self):
        good = reading(LOG).serial
        for old, replacement in (
                ('"StaticVxD"="RDCHID.VXD"\n', ''),
                ('"Start"=hex:00', '"Start"=hex:00,00')):
            with self.subTest(value=old):
                registry = STATIC.replace(old, replacement)
                if not replacement:
                    registry += '\n[HKEY_LOCAL_MACHINE\\Other]\n' + old
                rows = judge('ptr-98se', {'read': Capture(good.replace(STATIC, registry))})
                self.assertEqual('FAIL', rows['read.registry']['status'])

    def test_earlier_refusal_rejects_a_cleared_or_contradictory_report_record(self):
        for changed in (EARLIER_REFUSAL.replace('Why: no interrupt from the PS/2 mouse port', 'Refusal cleared.'),
                        EARLIER_REFUSAL + '\nReason: 23'):
            with self.subTest(record=changed):
                boot = reading(LOG, diagnostic=refusal((1, 6, 34)), extra=changed, tag='restart')
                self.assertEqual('FAIL', judge('noirq-98se', {'restart': boot})['restart.earlier-refusal']['status'])

    def test_configuration_system_fields_require_values(self):
        good = report(guest='xp')
        for line in ('RDCHCF32 1.0', 'Processor architecture: 0', 'Minutes since Windows started: 1'):
            with self.subTest(field=line):
                bad = good.replace(line, line.rsplit(' ', 1)[0] + ' ')
                rows = judge('cf32-xp', {'config': Capture(block('report', bad))})
                self.assertEqual('FAIL', rows['config.report-system']['status'])

    def test_probe_rejects_input_outside_playback_window(self):
        cases = (
            ('ptr-98se', 'read', 'drag', 'drag', MOVE),
            ('ptr-98se', 'read', 'tap', 'tap', TAP),
            ('ptr-98se', 'read', 'scroll-down', 'scroll-down',
             '4000 WM_MOUSEWHEEL -120 0\nend 11000'),
            ('ptr-95', 'read', 'scroll-up', 'scroll-up',
             '4000 WM_VSCROLL 0\nend 11000'),
            ('levels-me', 'level1', 'keys', 'keys-injected',
             '\n'.join([*POLL_KEYS, 'end 11000'])),
        )
        for leg, tag, name, check, sample in cases:
            events, _, _ = sample.rpartition('\n')
            early = re.sub(r'(?m)^4([0-9]{3}) ', r'2\1 ', events)
            for label, payload, expected in (
                    ('early', events + '\ninject-begin 5500\ninject-end 7600', 'FAIL'),
                    ('mixed', early + '\ninject-begin 3900\n' + events + '\ninject-end 6000', 'FAIL'),
                    ('late', 'inject-begin 2000\ninject-end 2400\n' + events, 'FAIL'),
                    ('unanchored-early', early, 'FAIL'),
                    ('in-window', 'inject-begin 3900\n' + events + '\ninject-end 6000', 'PASS'),
                    ('drain', 'inject-begin 2000\ninject-end 2800\n' + events, 'PASS')):
                with self.subTest(action=name, timing=label):
                    boot = reading(LOG, (name, payload + '\nend 11000'), tag=tag,
                                   guest=leg.split('-')[1], anchored=False)
                    status = 'FAIL' if name == 'keys' and label == 'drain' else expected
                    self.assertEqual(status, judge(leg, {tag: boot})[f'{tag}.{check}']['status'])

    def test_open_mouse_requires_a_valid_driver_string(self):
        stage = Path(__file__).with_name('rdcstage.c').read_text(encoding='ascii')
        query = re.search(r'static int read_string\([^\n]*\n\{(.*?)\n\}', stage, re.S)[1]
        self.assertRegex(query, r'length && length <= size && value\[length - 1\] ==')
        open_mouse = re.search(r'static int open_mouse\([^\n]*\n\{(.*?)\n\}', stage, re.S)[1]
        self.assertRegex(open_mouse, r'if \(!read_string\(instance, "Driver", driver, sizeof\(driver\)\)\)'
                                    r' \{\s+RegCloseKey\(instance\);\s+continue;\s+\}')

    def test_scroll_rejects_button_events_in_the_observation_window(self):
        for leg, action, wheel in (
                ('ptr-98se', 'scroll-down', '4000 WM_MOUSEWHEEL -120 0'),
                ('ptr-95', 'scroll-up', '4000 WM_VSCROLL 0')):
            for buttons, start, tail, want in (
                    ('', '', '', 'PASS'),
                    ('4050 WM_LBUTTONDOWN 45 20\n4060 WM_LBUTTONUP 45 20\n', '', '', 'FAIL'),
                    ('4050 WM_RBUTTONDOWN 45 20\n4060 WM_RBUTTONUP 45 20\n', '', '', 'FAIL'),
                    ('4050 WM_MBUTTONDBLCLK 45 20\n', '', '', 'FAIL'),
                    ('4050 WM_XBUTTONUP 45 20\n', '', '', 'FAIL'),
                    ('', '', '7500 WM_LBUTTONUP 45 20\n', 'FAIL'),
                    ('', '3800 WM_LBUTTONDOWN 45 20\n', '7501 WM_LBUTTONUP 45 20\n', 'PASS')):
                with self.subTest(leg=leg, buttons=buttons or start or tail):
                    events = f'{start}inject-begin 3900\n{wheel}\n{buttons}inject-end 6000\n{tail}end 11000'
                    boot = reading(LOG, (action, events), guest=leg.split('-')[1], anchored=False)
                    check = judge(leg, {'read': boot})[f'read.{action}']
                    self.assertEqual(want, check['status'])
                    if want == 'FAIL':
                        self.assertIn('button', check['detail'])

    def test_motion_probes_reject_unexpected_buttons(self):
        for leg, tag, name, payload in (
                ('ptr-98se', 'read', 'drag', MOVE),
                ('levels-me', 'level1', 'keys',
                 MOVE.replace('end 11000', '\n'.join([*POLL_KEYS, 'end 11000'])))):
            for button in ('WM_LBUTTONDOWN', 'WM_RBUTTONDBLCLK', 'WM_MBUTTONUP', 'WM_XBUTTONDOWN'):
                with self.subTest(probe=name, button=button):
                    sample = payload.replace('4200 WM_MOUSEMOVE', f'4100 {button} 30 15\n4200 WM_MOUSEMOVE')
                    boot = reading(LOG, (name, sample), tag=tag, guest=leg.split('-')[1])
                    complete, rows = boot.events(name)
                    self.assertTrue(complete)
                    self.assertIn(button, [row[1] for row in rows])
                    checks = judge(leg, {tag: boot})
                    self.assertEqual('FAIL', checks[f'{tag}.drag']['status'])
                    self.assertIn(button, checks[f'{tag}.drag']['detail'])

    def test_stage_records_all_pointer_buttons(self):
        stage = Path(__file__).with_name('rdcstage.c').resolve()
        watcom = Path(os.environ.get('WATCOM', stage.parents[3] / 'tools' / 'watcom')).resolve()
        bins = [watcom / name for name in ('binnt64', 'binnt')]
        compiler = next((folder / 'wcl386.exe' for folder in bins
                         if (folder / 'wcl386.exe').is_file()), bins[0] / 'wcl386.exe')
        env = dict(os.environ, WATCOM=str(watcom),
                   INCLUDE=f'{watcom / "h"};{watcom / "h" / "nt"}',
                   PATH=os.pathsep.join([*(str(folder) for folder in bins), os.environ['PATH']]))
        with temporary_directory() as tmp:
            source = Path(tmp) / 'probe_fixture.c'
            source.write_text(r"""
#include <windows.h>

static UINT class_style;
static ATOM WINAPI fake_register(const WNDCLASSA *cls)
{
    class_style = cls->style;
    return 0;
}

static LRESULT WINAPI fake_default(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    (void)window;
    (void)message;
    (void)wparam;
    (void)lparam;
    return 0;
}

#define RegisterClassA fake_register
#define DefWindowProcA fake_default
#define main rdcstage_main
#include "rdcstage.c"
#undef main

int main(void)
{
    UINT message;
    input_probe("probe.tmp", 0);
    probe_log = stdout;
    probe_active = 1;
    probe_start = GetTickCount();
    for (message = WM_LBUTTONDOWN; message <= WM_MBUTTONDBLCLK; ++message)
        probe_window(NULL, message, 0, MAKELPARAM(15, -10));
    for (message = 0x020b; message <= 0x020d; ++message)
        probe_window(NULL, message, MAKEWPARAM(0, 1), MAKELPARAM(15, -10));
    printf("double clicks enabled: %d\n", (class_style & CS_DBLCLKS) != 0);
    return 0;
}
""", encoding='ascii')
            built = subprocess.run(
                [str(compiler), '-q', '-bt=nt', '-wx', '-we', '-fe=probe_fixture.exe',
                 '-i=' + str(stage.parent), str(source)],
                cwd=tmp, env=env, capture_output=True, text=True)
            self.assertEqual(0, built.returncode, built.stdout + built.stderr)
            rows = subprocess.check_output([str(Path(tmp) / 'probe_fixture.exe')],
                                           cwd=tmp, text=True).splitlines()
        self.assertEqual([f'WM_{button}BUTTON{event} 15 -10' for button in 'LRMX'
                          for event in ('DOWN', 'UP', 'DBLCLK')],
                         [row.split(' ', 1)[1] for row in rows[:-1]])
        self.assertEqual('double clicks enabled: 1', rows[-1])

    def test_probe_footer_and_wheel_records_must_be_valid(self):
        bad_drag = 'end 11000\n' + MOVE.rsplit('\n', 1)[0]
        bad_wheel = '4000 WM_MOUSEWHEEL -120 0\n4100 WM_MOUSEWHEEL invalid 0\nend 11000'
        boot = reading(LOG, ('drag', bad_drag), ('scroll-down', bad_wheel))
        rows = judge('ptr-98se', {'read': boot})
        for key in ('read.drag', 'read.scroll-down'):
            with self.subTest(check=key):
                self.assertEqual('FAIL', rows[key]['status'])

    def test_xp_bios_inventory_is_not_a_second_version_line(self):
        saved = report(guest='xp', origin='Quick save')
        saved = saved.replace('Processor architecture: 0', 'Processor architecture: 0\n'
                              'Windows BIOS inventory, BIOS version: BOCHS  - 1')
        self.assertTrue(cf_system(saved, 'xp', 'Quick save'))
        duplicate = saved.replace('Processor architecture: 0',
                                  'Windows 5.1, build 2600\nProcessor architecture: 0')
        self.assertFalse(cf_system(duplicate, 'xp', 'Quick save'))

    def test_quick_save_report_uses_crlf(self):
        saved = report(guest='xp', origin='Quick save').replace('\n', '\r\n')
        self.assertTrue(setup_report_ok(saved))
        displaced = saved.replace('Made by: Quick save\r\n', 'Made by: unknown\r\n')
        displaced = displaced.replace(SETUP_OMITTED, SETUP_OMITTED + '\r\nMade by: Quick save')
        self.assertFalse(cf_system(displaced, 'xp', 'Quick save'))

    def test_ansi_setup_bytes_are_not_line_separators(self):
        saved = report(guest='xp')
        self.assertFalse(setup_report_ok(saved.replace(SETUP_OMITTED, SETUP_OMITTED + '\x85')))
        self.assertFalse(setup_report_ok(saved.replace(SETUP_OMITTED + '\n', SETUP_OMITTED + '\x85')))

    def test_setup_allow_list(self):
        fixtures = Path(__file__).resolve().parents[3] / 'src/win32/test/setupcases.h'
        for line in fixtures.read_text(encoding='ascii').splitlines():
            if not line.startswith('SETUP_CASE('):
                continue
            name, source, expected = ast.literal_eval(line[len('SETUP_CASE'):])
            with self.subTest(case=name):
                self.assertTrue(setup_rows_ok(expected.split('\n')))
                if source != expected:
                    self.assertFalse(setup_rows_ok(source.split('\n')))

    def test_setup_status_names_match_client(self):
        client = Path(__file__).resolve().parents[3] / 'src/win32/privacy.c'
        source = client.read_text(encoding='ascii')
        names = re.search(r'static int setup_status\(.*?names\[\] = \{(.*?)\};', source, re.S)[1]
        self.assertEqual(SETUP_STATUS_NAMES, set(re.findall(r'"([a-z0-9_]+)"', names.lower())))

    def test_utf16_setup_path_requires_printable_ascii(self):
        setup = '%SystemRoot%\\SYSTEM\\'
        good = (setup + 'KERNEL.DLL').encode('utf-16')
        bad = (setup + '\u212aERNEL.DLL').encode('utf-16')
        self.assertTrue(setup_rows_ok([text(good)]))
        self.assertFalse(setup_rows_ok([text(bad)]))

    def test_setup_message_slots_are_checked(self):
        pattern = 'Setup version %v port %s'
        self.assertTrue(setup_message('setup version 0.0.1.0 port 12', pattern))
        self.assertFalse(setup_message('Setup version 4.10.2222 port each', pattern))
        self.assertTrue(setup_message('Setup version 4.10.2222 port <private field>', pattern))

    def test_setup_message_can_end_at_a_private_slot(self):
        self.assertTrue(setup_message('Setup version <private field>', 'Setup version %v port %s'))

    def test_setup_log_is_exact_and_complete(self):
        for guest in ('98se', 'me', '95', '98fe', 'xp', 'nt4'):
            saved = report(guest=guest)
            with self.subTest(guest=guest):
                self.assertTrue(report_ok(saved, 3, guest))
                self.assertFalse(report_ok(report(guest=guest, missing=('Setup log',)), 3, guest))
                for bad in ('', 'No setup log. ', '<private field>', SETUP_OMITTED + '\n<private field>',
                            SETUP_OMITTED + '\n', ' ' + SETUP_OMITTED):
                    self.assertFalse(report_ok(saved.replace(SETUP_OMITTED, bad), 3, guest))

    def test_setup_heading_cannot_reappear_in_devices(self):
        good = report(guest='xp')
        self.assertTrue(setup_report_ok(good, required=True))
        for separator in ('', '\n'):
            with self.subTest(separator=separator):
                duplicate = good.replace('Devices\n', 'Devices\n' + separator + 'Setup log\n')
                self.assertFalse(setup_report_ok(duplicate, required=True))
                self.assertFalse(report_ok(duplicate, 3, 'xp'))

    def test_setup_canary_in_saved_outputs(self):
        identity = block('identity', 'Computer=RDC-RIG-PC\nUser=RdcRigUser')
        good = report(guest='xp')
        for location in ('none', 'devices', 'log', 'settings', 'bundle', 'zip member', 'zip name'):
            with self.subTest(location=location):
                canary = 'rDcRiGpRiVaCy'
                cli = good
                extra = ''
                quick = {'fixture/REPORT.TXT': good.encode('ascii')}
                if location == 'devices':
                    cli = good.replace('Devices\n', 'Devices\nSetup log\n' + canary + '\n')
                elif location in ('log', 'settings'):
                    extra = block(location, canary)
                elif location == 'bundle':
                    quick['fixture/notes.dat'] = canary.encode('ascii')
                elif location.startswith('zip '):
                    archive = io.BytesIO()
                    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as zipped:
                        if location == 'zip member':
                            zipped.writestr('notes.dat', canary.encode('utf-16'))
                        else:
                            zipped.writestr(canary + '.dat', b'Plain text')
                    quick['fixture.zip'] = archive.getvalue()
                serial = (identity + block('report', cli) + block('ui-report', good)
                          + files('quick', quick)
                          + files('ui-quick', {'window/REPORT.TXT': good.encode('ascii')}) + extra)
                rows = judge('cf32-xp', {'config': Capture(serial)})
                self.assertEqual('PASS' if location == 'none' else 'FAIL',
                                 rows['config.privacy']['status'])
                if location != 'none':
                    self.assertIn('Setup canary found in saved output',
                                  rows['config.privacy']['detail'])

    def test_privacy_requires_each_report_artifact(self):
        for guest in ('98se', 'nt4', 'xp'):
            identity = block('identity', 'Computer=RDC-RIG-PC\nUser=RdcRigUser')
            good = report(guest=guest)
            artifacts = {
                'report': block('report', good),
                'ui-report': block('ui-report', good.replace('Command line', 'Save Report')),
                'quick': files('quick', {'fixture/REPORT.TXT': good.encode('ascii')}),
                'ui-quick': files('ui-quick', {'window/REPORT.TXT': good.encode('ascii')}),
            }
            for missing in (None, *artifacts, 'all'):
                with self.subTest(guest=guest, missing=missing):
                    serial = identity + ''.join(data for name, data in artifacts.items()
                                                if missing not in (name, 'all'))
                    rows = judge('cf32-' + guest, {'config': Capture(serial)})
                    self.assertEqual('PASS' if missing is None else 'FAIL',
                                     rows['config.privacy']['status'])

    def test_setup_privacy_checks_every_report_copy(self):
        for guest in ('98se', 'xp', 'nt4'):
            with self.subTest(guest=guest):
                self.check_setup_privacy_copies(guest)

    def check_setup_privacy_copies(self, guest):
        identity = block('identity', 'Computer=RDC-RIG-PC\nUser=RdcRigUser')
        good = report(guest=guest)
        copies = {
            'report': good, 'ui-report': good.replace('Command line', 'Save Report'),
            'quick': good.replace('Command line', 'Quick save'),
            'ui-quick': good.replace('Command line', 'Quick save'),
        }
        for changed in (None, *copies, 'zip'):
            with self.subTest(changed=changed):
                serial = identity
                for label, body in copies.items():
                    if label == changed:
                        body = body.replace(SETUP_OMITTED, REDACTED)
                    if label in ('report', 'ui-report'):
                        serial += block(label, body)
                        continue
                    entries = {'fixture/REPORT.TXT': body.encode('ascii')}
                    if label == 'quick':
                        archive = io.BytesIO()
                        member = body.replace(SETUP_OMITTED, REDACTED) if changed == 'zip' else body
                        with zipfile.ZipFile(archive, 'w') as zipped:
                            zipped.writestr('REPORT.TXT', member)
                        entries['fixture.zip'] = archive.getvalue()
                    serial += files(label, entries)
                checks = judge('cf32-' + guest, {'config': Capture(serial)})
                self.assertEqual('FAIL' if changed else 'PASS', checks['config.privacy']['status'])

    def test_setup_privacy_rejects_report_copies_without_report_headings(self):
        identity = block('identity', 'Computer=RDC-RIG-PC\nUser=RdcRigUser')
        for label in ('report', 'ui-report', 'quick', 'ui-quick', 'zip'):
            with self.subTest(copy=label):
                if label in ('report', 'ui-report'):
                    serial = block(label, 'Truncated report')
                elif label == 'zip':
                    archive = io.BytesIO()
                    with zipfile.ZipFile(archive, 'w') as zipped:
                        zipped.writestr('REPORT.TXT', 'Truncated report')
                    serial = files('quick', {'fixture.zip': archive.getvalue()})
                else:
                    serial = files(label, {'fixture/REPORT.TXT': b'Truncated report'})
                rows = judge('cf32-xp', {'config': Capture(identity + serial)})
                self.assertEqual('FAIL', rows['config.privacy']['status'])
                self.assertIn('Setup log section differs from the required status line',
                              rows['config.privacy']['detail'])

    def test_setup_filter_withholds_seeded_identity(self):
        root = Path(__file__).resolve().parents[3]
        client = root / 'src' / 'win32'
        stage = Path(__file__).with_name('rdcstage.c').read_text(encoding='ascii')
        fixture = re.search(r'fprintf\(file, ("RdcRigPrivacy .*"), machine, user\)', stage)[1]
        watcom = Path(os.environ.get('WATCOM', root / 'tools' / 'watcom')).resolve()
        bins = [watcom / name for name in ('binnt64', 'binnt')]
        compiler = next((folder / 'wcl386.exe' for folder in bins
                         if (folder / 'wcl386.exe').is_file()), bins[0] / 'wcl386.exe')
        env = dict(os.environ, WATCOM=str(watcom),
                   INCLUDE=f'{watcom / "h"};{watcom / "h" / "nt"}',
                   PATH=os.pathsep.join([*(str(folder) for folder in bins), os.environ['PATH']]))
        with temporary_directory() as tmp:
            source = Path(tmp) / 'privacy_fixture.c'
            source.write_text(r"""
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include "privacy.h"

static int emit(void *context, const void *data, unsigned count)
{
    return fwrite(data, 1, count, context) == count;
}

int main(void)
{
    struct cf_private_paths privacy = { 0, "RdcRigUser", "RDC-RIG-PC", 0, 0, 0, 0 };
    struct cf_output out = { emit, stdout, 0 };
    char line[128];
    int n = sprintf(line, FIXTURE, privacy.computer, privacy.user);
    if (setmode(fileno(stdout), O_BINARY) < 0) return 1;
    cf_private_setup_text(&out, line, n, &privacy, 0);
    return out.failed;
}
""".replace('FIXTURE', fixture), encoding='ascii')
            built = subprocess.run(
                [str(compiler), '-q', '-bt=nt', '-ze', '-we', '-fe=privacy_fixture.exe',
                 '-i=' + str(client), '-i=' + str(root / 'src' / 'include'), str(source),
                 str(client / 'privacy.c'), str(client / 'report.c'),
                 *(str(root / 'src/core/diag' / name) for name in (
                     'rdchdiag.c', 'snapblk.c', 'snapexport.c', 'hiddump.c', 'usbdump.c',
                     'rptout.c', 'findings.c', 'sha256.c'))],
                cwd=tmp, env=env, capture_output=True, text=True)
            self.assertEqual(0, built.returncode, built.stdout + built.stderr)
            actual, = subprocess.check_output(
                [str(Path(tmp) / 'privacy_fixture.exe')], cwd=tmp, text=True).splitlines()
        self.assertEqual(REDACTED, actual)

    def test_9x_settings_match_inf_defaults_with_empty_serial_touch(self):
        root = Path(__file__).resolve().parents[3]
        for name in ('RDCMOU.INF', 'RDCSMBD.INF'):
            with self.subTest(inf=name):
                inf = (root / 'src' / 'vxd' / 'inf' / name).read_text(encoding='ascii')
                values = re.findall(r'^HKLM,"Software\\RDC\\WinHid",(\w+),([23]),(.*)$',
                                    inf, re.M)
                reg = ['REGEDIT4', '', r'[HKEY_LOCAL_MACHINE\Software\RDC\WinHid]']
                settings = [r'HKLM\Software\RDC\WinHid']
                self.assertIn(('SerialTouch', '2', '""'), values)
                for key, flags, data in values:
                    if flags == '2':
                        raw, rendered = data, data[1:-1]
                    else:
                        raw = 'hex:' + data.lower()
                        rendered = str(int.from_bytes(bytes.fromhex(data.replace(',', ' ')), 'little'))
                    reg.append(f'"{key}"={raw}')
                    if key in ('StickSensitivity', 'StickSpeed'):
                        self.assertEqual('4294967295', rendered)        # not set: no line of its own
                        continue
                    settings.append(f'{key} = {rendered}')
                export = '\n'.join(reg)
                dump = '\n'.join(settings)
                for raw, rendered, expected in (('""', '', 'PASS'), ('hex(1):00', '', 'PASS'),
                                                ('"COM1"', 'COM1', 'FAIL'),
                                                ('dword:00000000', '0', 'FAIL'),
                                                ('hex:00,00,00,00', '0', 'FAIL')):
                    serial = cf_settings(settings=dump.replace('SerialTouch = ', 'SerialTouch = ' + rendered),
                                         registry=export.replace('"SerialTouch"=""', '"SerialTouch"=' + raw))
                    rows = judge('cf32-98se', {'config': Capture(serial)})
                    self.assertEqual(expected, rows['config.settings']['status'], raw)

    def test_9x_user_serial_touch_uses_existing_numeric_settings_rules(self):
        dump = CF98_SETTINGS + '\nHKCU\\Software\\RDC\\WinHid\nSerialTouch = 0'
        capture = Capture(cf_settings(settings=dump))
        self.assertEqual('PASS', judge('cf32-98se', {'config': capture})['config.settings']['status'])

    def test_9x_readable_inventory_requires_a_windows_row(self):
        good = report()
        inventory = good.split('Devices\n', 1)[1].split('\n', 1)[0]
        self.assertTrue(report_ok(good, 3, '98se'))
        smbus = 'SMBus Touchpad Controller - System - SMBus - status: none - problem: none'
        self.assertTrue(report_ok(good.replace(inventory, smbus), 3, '98se'))
        driver_only = good.replace(inventory + '\n', '')
        self.assertFalse(report_ok(driver_only, 3, '98se'))
        unavailable = driver_only.replace('Devices\n', 'Devices\nSome Windows device information could not be read.\n')
        unavailable = unavailable.replace('Incomplete: Coexistence', 'Incomplete: Devices, Coexistence')
        self.assertTrue(report_ok(unavailable, 3, '98se'))

    def test_unread_driver_evidence_does_not_excuse_missing_windows_inventory(self):
        saved = report(missing=('Devices',))
        inventory = saved.split('Devices\n', 1)[1].split('\n', 1)[0]
        evidence = saved.split(inventory + '\n', 1)[1].split('\n\nRefusal records', 1)[0]
        saved = saved.replace(evidence, LIMIT)
        self.assertTrue(report_ok(saved, 3, '98se'))
        self.assertFalse(report_ok(saved.replace(inventory + '\n', ''), 3, '98se'))

    def test_privacy_rejects_names_in_bundle_and_zip_member_paths(self):
        identity = block('identity', 'Computer=RDC-RIG-PC\nUser=RdcRigUser')
        saved = block('report', report(guest='xp'))
        quick = quick_files('xp', 'Quick save', '010101')
        folder = next(name.partition('/')[0] for name in quick if '/' in name)
        archive = io.BytesIO()
        with zipfile.ZipFile(archive, 'w') as out:
            out.writestr('prefixRdcRigUsersuffix.txt', b'Plain text.')
        for extra in ({folder + '/RDC-RIG-PC.TXT': b'Plain text.'},
                      {folder + '.zip': archive.getvalue()}):
            with self.subTest(paths=list(extra)):
                boot = Capture(identity + saved + files('quick', quick | extra))
                privacy = judge('cf32-xp', {'config': boot})['config.privacy']
                self.assertEqual('FAIL', privacy['status'])
                self.assertTrue({'RdcRigUser', 'RDC-RIG-PC'}.intersection(privacy['detail']))

    def test_privacy_status_must_be_in_setup_log(self):
        safe = report(guest='nt4')
        for section in ('No setup log.', 'File: C:\\RDCHINST.LOG\nRDC WinHID Setup',
                        'File: %SystemRoot%\\Temp\\RDCH0003.LOG\n' + SETUP_OMITTED):
            self.assertTrue(setup_report_ok(safe.replace('Setup log\n' + SETUP_OMITTED,
                                                         'Setup log\n' + section), required=True))
        for section in ('RDC WinHID Setup', 'File: C:\\RDCHINST.LOG', 'File: C:\\OTHER.LOG\nline'):
            self.assertFalse(setup_report_ok(safe.replace('Setup log\n' + SETUP_OMITTED,
                                                          'Setup log\n' + section), required=True))
        moved = safe.replace('Setup log\n' + SETUP_OMITTED, 'Setup log\nRDC WinHID Setup')
        moved = moved.replace('Made by: Command line', 'Made by: Command line\n' + SETUP_OMITTED)
        identity = block('identity', 'Computer=RDC-RIG-PC\nUser=RdcRigUser')
        quick = files('quick', quick_files('nt4', 'Quick save', '010101'))
        rows = judge('cf32-nt4', {'config': Capture(identity + block('report', moved) + quick)})
        self.assertEqual('FAIL', rows['config.privacy']['status'])

    def test_identity_read_back_rejects_conflicting_duplicate_values(self):
        report_text = report(guest='nt4')
        identity = block('identity', 'Computer=Other\nComputer=RDC-RIG-PC\nUser=RdcRigUser')
        quick = files('quick', quick_files('nt4', 'Quick save', '010101'))
        rows = judge('cf32-nt4', {'config': Capture(identity + block('report', report_text) + quick)})
        self.assertEqual('FAIL', rows['config.privacy']['status'])

    def test_98se_settings_switch_requires_registry_agreement(self):
        for mutation, settings, registry in (
                ('unchanged', CF98_SETTINGS, CF98_REG),
                ('missing export', CF98_SETTINGS, 'REGEDIT4'),
                ('missing', CF98_SETTINGS.replace('WheelLines = 305419896\n', ''), CF98_REG),
                ('wrong', CF98_SETTINGS.replace('DebugLevel = 1', 'DebugLevel = 2'), CF98_REG),
                ('extra', CF98_SETTINGS + '\nPs2Poll = 0', CF98_REG),
                ('malformed export', CF98_SETTINGS, CF98_REG.replace('78,56,', 'zz,56,'))):
            with self.subTest(mutation=mutation):
                serial = cf_settings(settings=settings, registry=registry)
                checks = judge('cf32-98se', {'config': Capture(serial)})
                self.assertEqual('PASS' if mutation == 'unchanged' else 'FAIL',
                                 checks['config.settings']['status'])

    def test_nt_sidecars_match_the_settings_switch(self):
        settings = 'rdcps2\nDebugLevel = 1\nHKCU\\Software\\RDC\\WinHid\nTrayIcon = 0'
        for guest in ('xp', 'nt4'):
            base = cf_settings(guest, settings) + 'E0 EXIT quick =3\nE0 UI quick-saved\n'
            for mutation, body in (
                    ('unchanged', settings), ('junk', 'junk'),
                    ('missing', settings.replace('TrayIcon = 0', '')),
                    ('wrong', settings.replace('DebugLevel = 1', 'DebugLevel = 2'))):
                with self.subTest(guest=guest, mutation=mutation):
                    sidecar = LIMIT + '\n' + body
                    serial = (base + files('quick', quick_files(guest, 'Quick save', '010101',
                                                               settings=sidecar))
                              + files('ui-quick', quick_files(guest, 'Quick save', '010102',
                                                             settings=sidecar)))
                    checks = judge('cf32-' + guest, {'config': Capture(serial)})
                    for key in ('config.quicksave', 'config.window-quicksave'):
                        self.assertEqual('PASS' if mutation == 'unchanged' else 'FAIL',
                                         checks[key]['status'], key)
                    if guest == 'xp':
                        self.assertEqual('PASS', checks['config.zip']['status'])
                        self.assertEqual('PASS', checks['config.window-zip']['status'])

    def test_window_saves_require_separate_evidence(self):
        for guest in ('98se', 'xp', 'nt4'):
            nt = guest != '98se'
            with self.subTest(guest=guest):
                plain = report(guest=guest)
                base = cf_settings(guest) + block('vxd-reg', STATIC) + block('report', plain)
                ui_report = plain.replace('Command line', 'Save Report')
                snap = {} if nt else snapshot('1010101A')
                ui_state = 'snapshot-unavailable' if nt else 'snapshot-saved'
                quick = quick_files(guest, 'Quick save', '010102', snap)
                good = (base + block('ui-report', ui_report) + 'E0 UI report-saved\n'
                        + files('ui-snap', snap) + f'E0 UI {ui_state}\n'
                        + files('ui-quick', quick) + 'E0 UI quick-saved\nE0 UI closed\n')
                keys = ['config.window-report', 'config.window-snapshot', 'config.window-quicksave']
                if guest == 'xp':
                    keys.append('config.window-zip')
                for key in keys:
                    with self.subTest(check=key):
                        self.assertEqual('FAIL', judge('cf32-' + guest, {'config': Capture(base)})
                                         .get(key, {}).get('status'))
                        self.assertEqual('PASS', judge('cf32-' + guest, {'config': Capture(good)})
                                         [key]['status'])
                mutations = [
                    ('window-report', good.replace(block('ui-report', ui_report), block('ui-report', plain))),
                    ('window-report', good.replace(block('ui-report', ui_report),
                                                   block('ui-report', ui_report.replace(SETUP_OMITTED, '<computer> <user>')))),
                    ('window-snapshot', good.replace(f'E0 UI {ui_state}\n', '')),
                    ('window-snapshot', good.replace(files('ui-snap', snap),
                                                     files('ui-snap', snapshot('1010101B', index=7)))),
                    ('window-quicksave', good.replace(files('ui-quick', quick), files('quick', quick))),
                ]
                altered = dict(quick)
                report_name = next(name for name in quick if name.endswith('/REPORT.TXT'))
                altered[report_name] = plain.encode('ascii')
                mutations.append(('window-quicksave', good.replace(files('ui-quick', quick),
                                                                    files('ui-quick', altered))))
                if guest == 'xp':
                    mutations.append(('window-zip', good.replace(files('ui-quick', quick),
                                                                 files('ui-quick', altered))))
                for name, serial in mutations:
                    with self.subTest(mutation=name):
                        self.assertEqual('FAIL', judge('cf32-' + guest, {'config': Capture(serial)})
                                         .get('config.' + name, {}).get('status'))

    def test_window_saves_require_completion_and_name_missing_files(self):
        plain = report(guest='xp')
        ui_report = plain.replace('Command line', 'Save Report')
        quick = quick_files('xp', 'Quick save', '010101')
        distinct = quick_files('xp', 'Quick save', '010102')
        base = (block('report', plain) + files('quick', quick)
                + block('ui-report', ui_report) + 'E0 UI report-saved\n'
                + files('ui-snap', {}) + 'E0 UI snapshot-unavailable\n'
                + 'E0 UI quick-saved\n' + files('ui-quick', distinct) + 'E0 UI closed\n')
        cases = (
            ('config.window-close', base.replace('E0 UI closed\n', ''), ''),
            ('config.window-report', base.replace('E0 UI report-saved\n', ''), ''),
            ('config.window-quicksave', base.replace('E0 UI quick-saved\n', ''), ''),
            ('config.window-quicksave', base.replace(files('ui-quick', distinct),
                                                      files('ui-quick', quick)), ''),
            ('config.window-report', base.replace(block('ui-report', ui_report),
                                                 r'E0 LOG-MISSING ui-report C:\RDCRIG\UIREPORT.TXT' + '\n'),
             'UIREPORT.TXT missing'),
            ('config.window-quicksave', base.replace(files('ui-quick', distinct),
                                                      files('ui-quick', {})), 'REPORT.TXT missing'),
            ('config.window-zip', base.replace(files('ui-quick', distinct),
                                               files('ui-quick', {k: v for k, v in distinct.items()
                                                                  if not k.endswith('.zip')})), '.zip missing'),
        )
        for key, serial, detail in cases:
            with self.subTest(key=key, detail=detail):
                row = judge('cf32-xp', {'config': Capture(serial)}).get(key, {})
                self.assertEqual('FAIL', row.get('status'))
                self.assertIn(detail, row['detail'])

    def test_config_batch_transfers_window_saves_after_switch_outputs(self):
        for guest in ('98se', 'xp', 'nt4'):
            with self.subTest(guest=guest):
                batch = make_phase('config', 'cf32', guest)
                steps = ('%RS% move-quick>COM1', r'bundle C:\RDCRIG\CLIQUICK quick>COM1',
                         'echo E0 WANT window>COM1', r'window-watch>COM1',
                         r'E0SEND.BAT ui-report C:\RDCRIG\UIREPORT.TXT',
                         f'ui-snapshot {"98se" if guest == "98se" else "nt"}>COM1',
                         r'bundle C:\RDCRIG\Reports ui-quick>COM1')
                for step in steps:
                    self.assertIn(step, batch)
                self.assertEqual(sorted(batch.index(step) for step in steps),
                                 [batch.index(step) for step in steps])
                lines = batch.splitlines()
                self.assertLessEqual(max(len(line.replace('%RS%', r'D:\PKG\RDCSTAGE.EXE')
                                             .replace('%XC%', 'D').replace('%windir%', r'C:\WINDOWS'))
                                         for line in lines), 126)
                self.assertLessEqual(len(lines), 100)
                self.assertLessEqual(len(batch.replace('\n', '\r\n')), 4096)

    def test_window_still_runs_when_switch_quick_output_is_missing(self):
        for guest in ('98se', 'xp', 'nt4'):
            with self.subTest(guest=guest):
                batch = make_phase('config', 'cf32', guest)
                lines = batch.splitlines()
                move = lines.index('%RS% move-quick>COM1')
                self.assertEqual('if errorlevel 1 goto fail', lines[move + 1])
                self.assertFalse(any(line.lower().startswith('ren ') for line in lines))
                bundle = lines.index(r'%RS% bundle C:\RDCRIG\CLIQUICK quick>COM1')
                self.assertEqual('echo E0 WANT window>COM1', lines[bundle + 1])

    def test_cf32_98se_passes_with_a_withheld_registry_secret(self):
        plain = report(log=LOG).replace(
            'HKLM\\Software\\RDC\\WinHid\nOptions = \nDebugLevel = 1\nPs2Poll = 0', CF98_SETTINGS)
        first = snapshot('1010101A')
        second = dict(first, **snapshot('1010101B'))
        switch_quick = quick_files('98se', 'Quick save', '010101', first)
        window_quick = quick_files('98se', 'Quick save', '010102', first)
        for entries in (switch_quick, window_quick):
            report_name = next(name for name in entries if name.endswith('/REPORT.TXT'))
            entries[report_name] = plain.replace('Command line', 'Quick save').encode('ascii')
        serial = ('E0 CHECK binding PASS\nE0 EXIT log =0\nE0 EXIT report =3\n'
                  + block('binding', binding_fixture(1, 0))
                  + block('log', 'Log flags: 00000000\nStart head\n' + LOG
                          + '\nRing (oldest first)\nNo log bytes captured.')
                  + cf_settings()
                  + block('vxd-reg', STATIC) + block('report', plain)
                  + block('identity', 'Computer=RDC-RIG-PC\nUser=RdcRigUser')
                  + 'E0 EXIT start-exit =2\nE0 EXIT snap1 =0\nE0 EXIT snap2 =0\nE0 EXIT quick =3\n'
                  + files('snap1', first) + files('snap2', second) + files('quick', switch_quick)
                  + block('ui-report', plain.replace('Command line', 'Save Report'))
                  + 'E0 UI report-saved\nE0 UI snapshot-saved\nE0 UI quick-saved\nE0 UI closed\n'
                  + files('ui-snap', first) + files('ui-quick', window_quick))
        self.assert_pass('cf32-98se', {'stage': Capture(STAGE),
                                     'identity': Capture(phase_fixture('identity', 'E0 CHECK identity PASS\n')),
                                     'config': Capture(phase_fixture('config', guest_window() + serial), screenshot=True)})

    def test_cf32_98se_saved_reports_match_the_controlled_boot(self):
        saved = report()
        for field, wrong in (('RDCHID.VXD log level: 1', 'RDCHID.VXD log level: 0'),
                             ('Model: Synaptics 7.2', 'Model: Synaptics 7.3')):
            with self.subTest(field=field):
                before = saved.replace(field, wrong, 1)
                self.assertNotEqual(saved, before)
                for status, body in (('PASS', saved), ('FAIL', before)):
                    window = body.replace('Command line', 'Save Report')
                    quick = quick_files('98se', 'Quick save', '010101', snapshot('1010101A'))
                    name = next(path for path in quick if path.endswith('/REPORT.TXT'))
                    quick[name] = body.replace('Command line', 'Quick save').encode('ascii')
                    serial = (cf_settings() + block('vxd-reg', STATIC) + block('ui-report', window)
                              + 'E0 UI report-saved\nE0 EXIT quick =3\n' + files('quick', quick))
                    checks = judge('cf32-98se', {'config': Capture(serial)})
                    self.assertEqual((status, status), (checks['config.window-report']['status'],
                                                       checks['config.quicksave']['status']))

    def test_cf32_xp_pass_and_zip_content_mismatch_fails(self):
        safe_report = report(guest='xp')
        directory = '-'.join(('2000', '01', '01_010101'))
        quick = quick_files('xp', 'Quick save', '010101')
        window = (block('ui-report', safe_report.replace('Command line', 'Save Report'))
                  + files('ui-snap', {}) + 'E0 UI report-saved\nE0 UI snapshot-unavailable\n'
                  + files('ui-quick', quick_files('xp', 'Quick save', '010102'))
                  + 'E0 UI quick-saved\nE0 UI closed\n')
        identity = 'Computer=RDC-RIG-PC\nUser=RdcRigUser\n'
        serial = ('E0 EXIT report =3\nE0 EXIT snap1 =1\nE0 EXIT snap2 =1\n'
                  'E0 EXIT quick =3\nE0 EXIT log =3\n'
                  + block('identity', identity) + block('report', safe_report) + block('log', LIMIT)
                  + cf_settings('xp') + files('snap1', {}) + files('snap2', {})
                  + window + files('quick', quick))
        self.assert_pass('cf32-xp', {'identity': Capture(phase_fixture('identity', 'E0 CHECK identity PASS\n', 'nt')),
                                    'config': Capture(phase_fixture('config', guest_window() + serial, 'nt'),
                                                      screenshot=True)})
        quick[directory + '/RDCHSET.TXT'] = b'Other settings'
        changed = serial[:serial.index('E0 FILES-BEGIN quick')] + files('quick', quick)
        checks = judge('cf32-xp', {'config': Capture(changed, screenshot=True)})
        self.assertEqual('FAIL', checks['config.zip']['status'])
        leaked = serial.replace('Setup log\n' + SETUP_OMITTED, 'Setup log\nRdcRigUser')
        checks = judge('cf32-xp', {'config': Capture(leaked, screenshot=True)})
        self.assertEqual('FAIL', checks['config.privacy']['status'])

    def test_broken_refusal_and_unsafe_file_are_failed_evidence(self):
        data = files('quick', {'../outside': b'file'})
        self.assertIsNone(Capture(data).files('quick'))
        malformed = '[HKEY_LOCAL_MACHINE\\Software\\RDC\\WinHid\\Diagnostics]\n"Refusal0"=hex:5,48'
        checks = judge('noirq-95', {'refuse': reading(NOIRQ, diagnostic=malformed)})
        self.assertEqual('FAIL', checks['refuse.reason-34']['status'])

    def test_coexist_requires_each_function_and_i2c_hold(self):
        lines = []
        for device, options in (('PS/2 mouse port', '/NOPS2 /NOKBC'),
                                ('SMBus touch pad', '/NOSMB'), ('touch pad', '/NOTP')):
            lines.append(f"vxd: the platform's input driver serves the {device}; set {options} on its Options line")
        boots = {'stage': Capture(stage_fixture(platform_options='')),
                 'platform': reading('\n'.join(lines), tag='platform',
                                     diagnostic=refusal((1, 2, 3), (2, 2, 3), (6, 2, 3))),
                 'switches': reading(LOG + "\ni2c: the platform is too old to say whether it runs its own I2C client",
                                     ('drag', MOVE), tag='switches', diagnostic=refusal((3, 2, 3)))}
        self.assert_pass('coex-98se', boots)
        boots['platform'] = reading('\n'.join(lines), tag='platform', diagnostic=refusal((1, 2, 3), (2, 2, 3)))
        self.assertEqual('FAIL', judge('coex-98se', boots)['platform.function-6']['status'])

    def assert_bad_snapshot(self, first, device_report=None):
        checks = snapshot_checks(first, dict(first, **snapshot('1010101B')), device_report)
        self.assertEqual('FAIL', checks['config.snapshot-no-overwrite']['status'])

    def test_quicksave_snapshots_use_the_packaged_report_devices(self):
        folder = '-'.join(('2000', '01', '01_010101'))
        contents = snapshot('1010101A', index=7)
        del contents['1010101A.SET']
        contents.update({'RDCHSET.TXT': CF98_SETTINGS.encode('ascii'),
                         'README.TXT': b'', 'REPORT.TXT': b''})
        contents['README.TXT'] = quick_readme_fixture(contents)
        quick_report = report(origin='Quick save')
        for device_report, expected in ((quick_report.replace('Device index: 0', 'Device index: 7'),
                                         'PASS'), (quick_report, 'FAIL')):
            with self.subTest(expected=expected):
                contents['REPORT.TXT'] = device_report.encode('ascii')
                serial = (cf_settings() + block('report', report()) + block('vxd-reg', STATIC)
                          + 'E0 EXIT quick =3\n'
                          + files('quick', {f'{folder}/{name}': data
                                            for name, data in contents.items()}))
                checks = judge('cf32-98se', {'config': Capture(serial)})
                self.assertEqual(expected, checks['config.quicksave']['status'])

    def test_snapshot_requires_raw_blocks(self):
        self.assert_bad_snapshot(snapshot('1010101A', blocks=()))

    def test_snapshot_requires_each_ps2_block(self):
        for kind, _ in PS2_BLOCKS:
            with self.subTest(kind=kind):
                self.assert_bad_snapshot(snapshot('1010101A', blocks=tuple(
                    block for block in PS2_BLOCKS if block[0] != kind)))

    def test_snapshot_rejects_duplicate_block(self):
        self.assert_bad_snapshot(snapshot('1010101A', blocks=PS2_BLOCKS + PS2_BLOCKS[:1]))

    def test_snapshot_rejects_implausible_block_lengths(self):
        for kind, _ in PS2_BLOCKS:
            with self.subTest(kind=kind):
                self.assert_bad_snapshot(snapshot('1010101A', blocks=tuple(
                    (tag, data[:-1] if tag == kind else data) for tag, data in PS2_BLOCKS)))

    def test_snapshot_requires_nav50_start_queries(self):
        for queries in [(), *(NAV50[:i] + NAV50[i + 1:] for i in range(len(NAV50))),
                        NAV50[:-1] + ((1, 0x14, 'C1'),),
                        NAV50[:-1] + ((5, 0x14, 'C1 00'),),
                        ((1, 0, '02 47 80'),) + NAV50[1:]]:
            with self.subTest(queries=queries):
                payload = b''.join(struct.pack('<BBH', op, len(answer.split()), addr)
                                   + bytes.fromhex(answer) for op, addr, answer in queries)
                self.assert_bad_snapshot(snapshot('1010101A', queries=queries,
                                                  blocks=PS2_BLOCKS[:-1] + ((2, payload),)))

    def test_snapshot_matches_served_report_identity_and_protocol_state(self):
        good = report()
        other_id = 0x024718
        queries = ((1, 0, '02 47 18'),) + NAV50[1:]
        payload = PS2_QUERIES[:6] + b'\x18' + PS2_QUERIES[7:]
        blocks = ((1, struct.pack('<I', other_id)), *PS2_BLOCKS[1:-1], (2, payload))
        self.assert_bad_snapshot(snapshot('1010101A', blocks=blocks, queries=queries,
                                          identity=other_id), good)
        state = PS2_STATE[:5] + (5614,) + PS2_STATE[6:]
        blocks = (PS2_BLOCKS[0], (4, struct.pack('<10I', *state)), *PS2_BLOCKS[2:])
        self.assert_bad_snapshot(snapshot('1010101A', blocks=blocks, state=state), good)
        for old, changed in (
                ('Firmware 1: 00024717', 'Firmware 1: 00024718'),
                ('Protocol: 4', 'Protocol: 5'), ('Route: 1', 'Route: 2'),
                ('X minimum: 000005C0', 'X minimum: 000005C1'),
                ('X maximum: 000015EC', 'X maximum: 000015ED'),
                ('Y minimum: 00000580', 'Y minimum: 00000581'),
                ('Y maximum: 0000120A', 'Y maximum: 0000120B'),
                ('X units/mm: 85', 'X units/mm: 84'), ('Y units/mm: 64', 'Y units/mm: 63'),
                (' - Served\n', ' - Served with fewer features\n'),
                (' - Served\n', ' - Served - Why: unknown reason\n'),
                ('Firmware 1: 00024717', 'Firmware 1: 00024717\nFirmware 1: 00024717')):
            with self.subTest(field=old, change=changed):
                self.assert_bad_snapshot(snapshot('1010101A'), good.replace(old, changed))
        other_device = good.split('\nPS/2 Synaptics', 1)[1].split('\n\nRefusal records\n')[0]
        moved = good.replace('Firmware 1: 00024717', '')
        moved = moved.replace('\nRefusal records\n',
                              'PS/2 Synaptics' + other_device.replace('Device index: 0', 'Device index: 7')
                              + '\n\nRefusal records\n')
        self.assert_bad_snapshot(snapshot('1010101A'), moved)

    def test_snapshot_query_block_fits_driver_capture(self):
        too_long = ((2, bytes(4) * 513),)
        self.assert_bad_snapshot(snapshot('1010101A', blocks=PS2_BLOCKS[:-1] + too_long))

    def test_snapshot_rejects_packet_blocks_below_level_two(self):
        for kind in (5, 9):
            with self.subTest(kind=kind):
                extra = ((kind, bytes.fromhex('03 08 00 00')),)
                self.assert_bad_snapshot(snapshot('1010101A', blocks=PS2_BLOCKS + extra))

    def test_snapshot_index_must_be_listed_in_devices_section(self):
        first = snapshot('1010101A', index=7)
        unrelated = report().replace('\nSetup log\n', '\nSetup log\nDevice index: 7\nFunction: 1\n')
        self.assert_bad_snapshot(first, unrelated)

    def test_snapshot_requires_ps2_function(self):
        listed_smb = report().replace('\nRefusal records\n',
                                      'SMBus RMI4 (RDCHID.VXD) - Served\nDevice index: 7\n'
                                      'Function: 2\n\nRefusal records\n')
        self.assert_bad_snapshot(snapshot('1010101A', index=7, function=2), listed_smb)

    def test_snapshot_index_and_function_must_be_from_same_device(self):
        unrelated = report().replace('Device index: 0',
                                     'Device index: 7\nFunction: 2\n'
                                     'PS/2 Synaptics (RDCHID.VXD) - Served\nDevice index: 0')
        self.assert_bad_snapshot(snapshot('1010101A', index=7), unrelated)

    def test_snapshot_text_matches_raw_device_index_and_function(self):
        for field, wrong in ((b'Driver device index: 0', b'Driver device index: 1'),
                             (b'Function: 1', b'Function: 2')):
            with self.subTest(field=field):
                first = snapshot('1010101A')
                first['1010101A.S0'] = first['1010101A.S0'].replace(field, wrong)
                self.assert_bad_snapshot(first)

    def test_snapshot_text_requires_block_headings(self):
        for heading in (b'PS/2 identify', b'PS/2 protocol state', b'8042 state', b'PS/2 queries'):
            with self.subTest(heading=heading):
                first = snapshot('1010101A')
                first['1010101A.S0'] = first['1010101A.S0'].replace(heading + b'\r\n', b'')
                self.assert_bad_snapshot(first)

    def test_snapshot_text_identity_matches_raw_bytes(self):
        first = snapshot('1010101A')
        first['1010101A.S0'] = first['1010101A.S0'].replace(b'00024717', b'80470200')
        self.assert_bad_snapshot(first)

    def test_snapshot_text_matches_every_raw_field(self):
        first = snapshot('1010101A')
        key = '1010101A.S0'
        rows = first[key].splitlines(keepends=True)
        start = rows.index(b'PS/2 protocol state\r\n')
        fields = [row for row in rows[start:] if b':' in row]
        fields += [b'Operation 1, address 0000\r\n', b'02 47 17\r\n']
        for field in fields:
            for replacement in (b'', field[:-4] + b'FF\r\n',
                                field.replace(b'Operation 1', b'Operation 2')):
                if field == replacement:
                    continue
                with self.subTest(field=field, replacement=replacement):
                    damaged = dict(first, **{key: first[key].replace(field, replacement)})
                    self.assert_bad_snapshot(damaged)

    def test_snapshot_queries_include_zero_length_and_wrapped_records(self):
        wrapped = bytes(range(17))
        queries = PS2_BLOCKS[-1][1] + b'\x03\x00\x34\x12\x09\x11\xCD\xAB' + wrapped
        first = snapshot('1010101A', blocks=PS2_BLOCKS[:-1] + ((2, queries),))
        name = '1010101A.S0'
        first[name] += (b'Operation 3, address 1234\r\nOperation 9, address ABCD\r\n'
                        b'00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F\r\n10\r\n')
        checks = snapshot_checks(first, dict(first, **snapshot('1010101B')))
        self.assertEqual('PASS', checks['config.snapshot-no-overwrite']['status'])
        first[name] = first[name].replace(b'\r\n10\r\n', b'\r\n')
        self.assert_bad_snapshot(first)

    def test_cf32_takes_both_snapshots_before_transferring_either(self):
        for guest in ('98se', 'xp', 'nt4'):
            with self.subTest(guest=guest):
                batch = make_phase('config', 'cf32', guest)
                steps = (r'%RS% wait-minute', r'RDEXEC.BAT snap1 /snapshot C:\RDCRIG\SNAPS',
                         r'%RS% copy-snaps C:\RDCRIG\SNAPS C:\RDCRIG\SNAP1',
                         r'RDEXEC.BAT snap2 /snapshot C:\RDCRIG\SNAPS',
                         r'%RS% bundle C:\RDCRIG\SNAP1 snap1>COM1',
                         r'%RS% bundle C:\RDCRIG\SNAPS snap2>COM1')
                self.assertTrue(all(step in batch for step in steps),
                                [step for step in steps if step not in batch])
                positions = [batch.index(step) for step in steps]
                self.assertEqual(sorted(positions), positions)

    def test_snapshot_minute_rollover_has_its_own_failure(self):
        first = snapshot('1010101A')
        checks = snapshot_checks(first, dict(first, **snapshot('1010102A')))
        minute = checks.get('config.snapshot-same-minute', {})
        self.assertEqual('FAIL', minute.get('status'), minute)
        self.assertIn('different minutes', minute['detail'])
        self.assertEqual('PASS', checks['config.snapshot-no-overwrite']['status'])

    def test_snapshot_needs_the_next_letter_in_the_same_minute(self):
        first = snapshot('1010101A')
        checks = snapshot_checks(first, dict(first, **snapshot('1010101C')))
        self.assertEqual('PASS', checks.get('config.snapshot-same-minute', {}).get('status'))
        self.assertEqual('FAIL', checks['config.snapshot-no-overwrite']['status'])

    def test_snapshot_overwrite_or_truncated_transfer_fails(self):
        first = snapshot('1010101A')
        second = dict(first, **snapshot('1010101B'))
        checks = snapshot_checks(first, second)
        self.assertEqual('PASS', checks['config.snapshot-no-overwrite']['status'])
        for extension in ('.S0', '.SET'):
            changed = dict(second, **{'1010101A' + extension: b'Overwritten'})
            checks = snapshot_checks(first, changed)
            self.assertEqual('FAIL', checks['config.snapshot-no-overwrite']['status'])
        serial = block('report', report()) + files('snap1', first) + files('snap2', second)
        checks = judge('cf32-98se', {'config': Capture(serial.replace('E0 FILES-END snap2', ''))})
        self.assertEqual('FAIL', checks['config.snapshot-no-overwrite']['status'])


if __name__ == '__main__':
    unittest.main()
