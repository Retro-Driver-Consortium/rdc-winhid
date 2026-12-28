# SPDX-License-Identifier: GPL-2.0-or-later
import json
import os
from pathlib import Path
import re
import sys
import time

HERE = Path(__file__).resolve().parent
# The probe writes this RdcLkgMarker value into the set it marks.
MARKER = '524C4B47'
SELECT = ('Current', 'Default', 'Failed', 'LastKnownGood')
VALUE = r'(?:[0-9A-F]{8}|absent|(?:error|invalid):[0-9A-F]{8})'
LINE = re.compile(r'LKG tag=(?P<tag>[0-9A-Za-z]{1,16})(?: Mark=(?P<Mark>written|error:[0-9A-F]{8}))?'
                  + ''.join(f' {name}=(?P<{name}>{VALUE})' for name in SELECT)
                  + f' Marker=(?P<Marker>{VALUE}) LkgMarker=(?P<LkgMarker>{VALUE}|none)')


class Inconclusive(Exception):
    """The reading ran but cannot show which set the loader selected."""


def hexfield(value):
    return re.fullmatch(r'[0-9A-F]{8}', value) is not None


def set_number(value):
    """A control set number names ControlSet001 to ControlSet999."""
    return hexfield(value) and 1 <= int(value, 16) <= 999


def parse(line, tag, mark):
    match = LINE.fullmatch(line)
    if not match or match['tag'] != tag or (match['Mark'] is not None) != mark:
        raise RuntimeError('unexpected probe line')
    if mark and match['Mark'] != 'written':
        raise RuntimeError('the probe could not write the marker')
    fields = match.groupdict()
    for name in ('Current', 'Default', 'LastKnownGood'):
        if not hexfield(fields[name]):
            raise RuntimeError(f'Select {name} is unreadable')
    return fields


def baseline_distinct(before):
    """The marker sits in the default set alone, and Last Known Good is another set."""
    return (before['Marker'] == MARKER and before['LkgMarker'] == 'absent' and
            set_number(before['Current']) and before['Default'] == before['Current'] and
            set_number(before['LastKnownGood']) and before['LastKnownGood'] != before['Current'])


def classify(before, after):
    """Return None when the saved Last Known Good set booted, else why not."""
    if (all(set_number(after[name]) for name in ('Current', 'Default', 'LastKnownGood')) and
            set_number(before['Default']) and
            after['Marker'] == 'absent' and after['Current'] == before['LastKnownGood'] and
            after['Failed'] == before['Default']):
        return None
    if after['Marker'] == MARKER and after['Current'] == before['Default']:
        return 'the default configuration booted'
    if all(after[name] == before[name] for name in SELECT):
        return 'Select values did not change after the loader selection'
    return 'the booted set is not the saved Last Known Good set'


def reading(q, qemu, base, work):
    qimg = qemu.with_name('qemu-img.exe')
    work.mkdir(parents=True)
    disk = work / 'disk.qcow2'
    serial = work / 'serial.log'
    q.new_overlay(qimg, base, q.image_format(qimg, base), disk)
    port = int(os.environ['GUESTQ_PORTBASE'])
    args = ['-L', str(qemu.parent / 'share'), '-machine', 'pc', '-cpu', 'pentium',
            '-accel', 'tcg', '-m', '128', '-rtc', 'base=localtime',
            '-display', 'none', '-nic', 'none', '-monitor', 'none', '-parallel', 'none',
            '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off',
            '-serial', 'file:' + str(serial),
            '-drive', f'if=ide,index=0,format=qcow2,file={disk}',
            '-drive', f'if=ide,index=1,format=raw,snapshot=on,file=fat:16:{HERE / "medium"}',
            '-boot', 'order=c']
    proc = q.start_qemu(str(qemu), args, work, 'nt40', port, guest='nt4')

    def key(chord):
        q.send_chord(port, chord, 'qwerty')

    def run(command):
        key('ctrl-esc')
        time.sleep(2)
        key('r')
        time.sleep(2)
        q.send_text(port, command, 'qwerty', gap=.15)
        key('ret')

    counter = [0]
    found = []

    def logon():
        time.sleep(85)
        key('ctrl-alt-delete')
        time.sleep(4)
        key('alt-u')
        q.send_text(port, 'Administrator', 'qwerty')
        key('ret')
        time.sleep(32)
        key('ret')
        time.sleep(15)

    def probe(phase, mark=False):
        # A fresh tag per invocation, so a delayed line from an earlier
        # run of the probe can never be taken for this one.
        for drive in found or 'DEFG':
            counter[0] += 1
            tag = f'{phase}{counter[0]}'
            run(f'{drive}:\\LKGPROBE.EXE {tag}' + (' mark' if mark else ''))
            for attempt in range(20):
                for line in q.serial_lines(serial, prefix=''):
                    if f'LKG tag={tag} ' not in line:
                        continue
                    line = line[line.index('LKG tag='):].strip()
                    print(f'{phase} probe: {line}', flush=True)
                    fields = parse(line, tag, mark)
                    found[:] = [drive]
                    return fields
                if proc.poll() is not None:
                    raise RuntimeError('guest stopped')
                time.sleep(1)
            key('esc')
        q.qmp(port, 'screendump', {'filename': str(work / f'timeout-{counter[0]}.ppm')})
        raise RuntimeError('no result on COM1')

    def loader_screen():
        path = work / 'loader.vga'
        q.qmp(port, 'pmemsave', {'val': 0xb8000, 'size': 4000, 'filename': str(path)})
        data = path.read_bytes()
        rows = [data[i:i + 160:2].decode('cp437').strip(' \x00') for i in range(0, len(data), 160)]
        return '\n'.join(row for row in rows if row and all(c.isprintable() for c in row))

    try:
        logon()
        # Mark only after logon has had time to copy the current set to
        # Last Known Good, so the marker exists in the default set alone.
        time.sleep(60)
        probe('mark', mark=True)
        time.sleep(10)
        before = probe('base')
        if not baseline_distinct(before):
            raise Inconclusive('the default and Last Known Good sets were not established as distinct')
        run(f'{found[0]}:\\RDCOFF.EXE reboot')

        def wait_for_screen(matches, seconds, error):
            deadline = time.monotonic() + seconds
            while time.monotonic() < deadline:
                screen = loader_screen()
                if matches(screen.lower()):
                    return screen
                if proc.poll() is not None:
                    raise RuntimeError('guest stopped')
                time.sleep(.08)
            print(screen, flush=True)
            raise RuntimeError(error)

        def recovery_menu(screen):
            return 'hardware profile/configuration recovery menu' in screen

        def lkg_selected(screen):
            # The loader advertises the key that switches away from the active configuration.
            return (recovery_menu(screen) and 'switch to the default configuration' in screen
                    and "press 'd'" in screen)

        prompt = wait_for_screen(lambda screen: 'press spacebar now' in screen,
                                 75, 'loader spacebar prompt was not captured')
        print(prompt, flush=True)
        key('spc')
        menu = wait_for_screen(
            lambda screen: recovery_menu(screen) and ("press 'l'" in screen or lkg_selected(screen)),
            10, 'recovery menu did not offer a configuration switch')
        print(menu, flush=True)
        if not lkg_selected(menu.lower()):
            key('l')
        selected = wait_for_screen(lkg_selected, 10, 'loader did not confirm Last Known Good')
        print(selected, flush=True)
        q.qmp(port, 'screendump', {'filename': str(work / 'loader-selection.ppm')})
        key('ret')
        logon()
        after = probe('after')
        reason = classify(before, after)
        if reason:
            raise Inconclusive(reason)
        print('result: last known good selected', flush=True)
    finally:
        q.stop_qemu(proc, port)


def main():
    machine = os.environ.get('GUESTQ_MACHINE')
    dry_run = os.environ.get('GUESTQ_DRYRUN') == '1'
    if machine != ('local' if dry_run else 'box3'):
        raise ValueError('Use local for an input check and box3 for a real run')
    job = os.environ.get('GUESTQ_ID', '')
    if os.environ.get('GUESTQ_OWNER') != 'winhid-a2' or not re.fullmatch(
            r'winhid-a2-lkg-nt40-r[0-9]+', job):
        raise ValueError('Queue owner or ID does not match the reading')

    sites = json.loads((HERE / 'site.json').read_text(encoding='ascii'))['machines']
    config = next(entry for entry in sites.values() if entry['queue_machine'] == machine)
    vm = Path(config['vm'])
    qemu = Path(config['qemu'])
    base = Path(config['images']['nt4']['path'])
    rig = Path(config['rig'])
    for directory in (vm, qemu.parent / 'share'):
        if not directory.is_dir():
            raise FileNotFoundError(directory)
    for source in (qemu, qemu.with_name('qemu-img.exe'), base, rig / 'qemuguest.py',
                   HERE / 'medium/LKGPROBE.EXE', HERE / 'medium/RDCOFF.EXE'):
        if not source.is_file():
            raise FileNotFoundError(source)
    sys.path.insert(0, str(rig))
    import qemuguest as q

    if dry_run:
        print(f'nt40 guest inputs present: {base}')
    else:
        reading(q, qemu, base, vm / 'winhid-a2' / job)


if __name__ == '__main__':
    start = time.monotonic()
    code = 0
    try:
        main()
    except Inconclusive as error:
        print(f'result: inconclusive ({error})', flush=True)
        code = 2
    except (OSError, ValueError, RuntimeError) as error:
        print(error, flush=True)
        code = 1
    print(f'exit {code}, seconds {time.monotonic() - start:.0f}', flush=True)
    raise SystemExit(code)
