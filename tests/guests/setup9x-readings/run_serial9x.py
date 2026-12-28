# SPDX-License-Identifier: GPL-2.0-or-later
# The serial touch screen set up by the 95, 98 and Me SETUP.EXE in one guest
# (record 0033 section 5.4): install with /serial=COM2, the check at the next
# start, removal. COM2 is a second serial port with nothing on it; COM1 stays
# the evidence's. The command line is run_setup9x.py's.
import re
import sys

import run_setup9x as base
from judge import Capture
from run_desktop_serial import com2_reg

# boot: (what Setup does in it, no power cut)
BOOTS = {'before': (None, None), 'install': ('INSTALL', None), 'installed': (None, None),
         'uninstall': ('REMOVE', None), 'removed': (None, None)}
SETTINGS = r'HKEY_LOCAL_MACHINE\Software\RDC\WinHid'
ITEM = 'calibrate touch screen.lnk'


def batch(tag, guest):
    work = BOOTS[tag][0]
    body = []

    def send(label, path):
        body.append(f'call %XC%:\\E0SEND.BAT {label} {path}')

    def export(label, key):
        path = r'C:\E0\KEY.REG'
        body.extend((f'if exist {path} del {path}', f'start /w regedit /e {path} "{key}"',
                     '%RS% delay 1500'))
        send(label, path)

    def listing(label, what):
        body.append(rf'dir /b "{what}" >C:\E0\DIR.TXT')
        send(label, r'C:\E0\DIR.TXT')

    send('record', r'C:\RDCHID\RDCH9X.REC')
    export('winhid', SETTINGS)
    if tag == 'before':
        # How this Windows names its ports.
        export('ports-bios', r'HKEY_LOCAL_MACHINE\Enum\BIOS')
        export('ports-root', r'HKEY_LOCAL_MACHINE\Enum\Root')
        export('ports-acpi', r'HKEY_LOCAL_MACHINE\Enum\ACPI')
    # The folder above shows that the listing works where the group is gone.
    listing('programs', r'%windir%\Start Menu\Programs')
    listing('items', r'%windir%\Start Menu\Programs\RDC WinHID')
    if tag == 'installed':
        body.extend((r'if exist C:\E0\REPORT.TXT del C:\E0\REPORT.TXT',
                     r'start /w C:\RDCHID\RDCHCF32.EXE /report C:\E0\REPORT.TXT'))
        send('report', r'C:\E0\REPORT.TXT')
    if work:
        command = (rf'%XC%:\KIT1\{base.FOLDER[guest]}\SETUP.EXE /serial=COM2' if work == 'INSTALL'
                   else r'C:\RDCHID\SETUP.EXE /uninstall')
        body.extend((r'if exist C:\E0\SETUP.LOG del C:\E0\SETUP.LOG',
                     rf'start /w {command} /yes /nopause /log C:\E0\SETUP.LOG'))
        codes = (6, 5, 4, 3, 2, 1)
        body.extend(f'if errorlevel {code} goto x{code}' for code in codes)
        body.extend(('echo E0 EXIT setup =0 >COM1', 'goto exited'))
        for code in codes:
            body.extend((f':x{code}', f'echo E0 EXIT setup ={code} >COM1', 'goto exited'))
        body.append(':exited')
        send('setup-log', r'C:\E0\SETUP.LOG')
        send('record-after', r'C:\RDCHID\RDCH9X.REC')
        export('winhid-after', SETTINGS)
        listing('programs-after', r'%windir%\Start Menu\Programs')
        listing('items-after', r'%windir%\Start Menu\Programs\RDC WinHID')
    return '\n'.join(['@echo off', 'set XC=%1', r'set RS=%XC%:\RDCSTAGE.EXE', f'echo E0 BEGIN {tag}>COM1', *body,
                      f'echo E0 END {tag}>COM1', 'echo E0 POWEROFF>COM1', 'start %RS% restart', ''])


def port_value(text):
    """The text of SerialTouch in an export; None with no value; the line itself
    when it is not a string."""
    found = re.search(r'^"SerialTouch"=(.*?)\r?$', text or '', re.M | re.I)
    if not found:
        return None
    value = found.group(1)
    return value[1:-1] if len(value) > 1 and value[0] == value[-1] == '"' else value


def rows(text):
    return [line.strip().lower() for line in (text or '').splitlines()]


def judge(serials, played, exits):
    boots = {tag: Capture(serials.get(tag, '')) for tag in BOOTS}
    checks = {}

    def check(name, ok, detail=''):
        checks[name] = {'status': 'PASS' if ok else 'FAIL', 'detail': '' if ok else str(detail)}

    for tag, boot in boots.items():
        check(f'{tag}.complete', boot.phase_completed(tag, '9x') and exits.get(tag) == 0, exits.get(tag))
        if BOOTS[tag][0]:
            # Setup's own log says how it ended; START /W's errorlevel beside it.
            log = boot.block('setup-log') or ''
            # The line is "Result: Result: N", the report logged under its own word.
            said = re.findall(r'^(?:Result: )+([0-9]+)\r?$', log, re.M)
            # An install ends with the restart result.
            good = ('3',) if tag == 'install' else ('0', '3')
            check(f'{tag}.setup', bool(said) and said[-1] in good and str(boot.exit('setup')) == said[-1],
                  f'log {said}, launcher {boot.exit("setup")}')
    before, install, installed, removed = (boots[t] for t in ('before', 'install', 'installed', 'removed'))
    ports = ''.join(before.block(f'ports-{bus}') or '' for bus in ('bios', 'root', 'acpi'))
    check('before.com2', re.search(r'^"PortName"="COM2"\r?$', ports, re.M | re.I), 'Windows has no COM2: the rig')
    check('before.no-port', (before.block('winhid') is not None or before.missing('winhid'))
          and port_value(before.block('winhid')) in (None, ''), before.block('winhid'))
    record = r'^SerialSet==COM2\|\r?$'
    check('install.port', port_value(install.block('winhid-after')) == 'COM2', install.block('winhid-after'))
    check('install.record', re.search(record, install.block('record-after') or '', re.M),
          'the record does not name the port')
    check('install.item', ITEM in rows(install.block('items-after')), install.block('items-after'))
    check('installed.port', port_value(installed.block('winhid')) == 'COM2', installed.block('winhid'))
    check('installed.done', re.search(r'^Phase=done\r?$', installed.block('record') or '', re.M)
          and re.search(record, installed.block('record') or '', re.M), installed.block('record'))
    check('installed.item', ITEM in rows(installed.block('items')), installed.block('items'))
    # The removal keeps the settings, so the key is there to be read.
    check('removed.port', removed.block('winhid') is not None and port_value(removed.block('winhid')) in (None, ''),
          removed.block('winhid'))
    # The group is gone from the folder above, or lists without the item.
    above = rows(removed.block('programs'))
    check('removed.item', above and above != [''] and ('rdc winhid' not in above or (
          removed.block('items') is not None and ITEM not in rows(removed.block('items')))),
          (removed.block('programs'), removed.block('items')))
    check('removed.record', removed.missing('record'), removed.block('record'))
    return checks


base.BOOTS = BOOTS
base.batch = batch
base.judge_setup = judge
base.EXTRA_QEMU[:] = ['-serial', 'null']
# Windows 95 finds no legacy port by itself: it gets the key of a standard
# COM2 (the serial readings'). COM1 stays without one, as the evidence needs.
# The Windows 98 SE base has no COM2 either.
base.PORTS95[0] = base.PORTS98[0] = 'REGEDIT4\n' + com2_reg(2)
base.ONCE.update(tag for tag, (work, _) in BOOTS.items() if work)

if __name__ == '__main__':
    sys.exit(base.main())
