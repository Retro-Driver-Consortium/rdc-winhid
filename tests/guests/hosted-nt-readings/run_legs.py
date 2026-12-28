# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the hosted NT touch reading on one system, or judge a saved one.

  run_legs.py run SYSTEM --host-order ORDER --bases DIR... --qemu EXE --work DIR --port N [--check]
  run_legs.py judge WORK

SYSTEM is nt31, nt35, nt351 or nt40. ORDER says who arranges the host's
start (ORDER_NOTES). --check verifies the stage and the
queue machine's inputs and writes the phase scripts to a temporary folder,
starting no guest. Python standard library only. See README.md."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import judge as J  # noqa: E402

QEMU_SHA = 'b8321f779d3aef51c6d3043d0783cd602a19d54d82fff637ddb91efef3605daa'
# base, cpu, memory MB, seconds to the logon prompt (TCG), shell
PROFILES = {
    'nt31': ('nt31-base.img', '486', '64', 60, 'progman'),
    'nt35': ('nt35-base.img', 'pentium', '64', 100, 'progman'),
    'nt351': ('nt351-base.img', 'pentium', '64', 100, 'progman'),
    'nt40': ('nt40-std-pic.img', 'pentium', '128', 85, 'explorer'),
}
BOOT_MINUTES = 75
POWEROFF_SECONDS = 180
DEVICE = 'usb-mtouch,id={id},bus=hc.0,port=1,mode=0,maxc=5,rate=40,serial=HNT0001,trace=on'
HOSTCTL = r'%M%\WWDM\nt3-4\host\HOSTCTL.EXE'
SVC = r'SYSTEM\CurrentControlSet\Services'
GROUP_ORDER = r'SYSTEM\CurrentControlSet\Control\ServiceGroupOrder'
# How the host's start is arranged before the reading boot. Mouclass must
# find the stand-in's pointer port when it starts, so the host has to start
# before the "Pointer Class" group (rdc-usb-function-drivers record 0032,
# section 8, W5). No released kit arranges that. Each note goes into the
# verdict and result.json, so that a pass is not read as a user's install.
ORDER_NOTES = {
    'rig-group': 'the rig itself wrote Group "Pointer Port" on WDMHOST after HOSTCTL boot; '
                 'no released kit does, so this does not show pointer input on a user\'s install',
    'hostctl-boot': 'WDMHOST at system start with no group, as HOSTCTL boot leaves it when a user runs it by hand',
    'as-installed': 'WDMHOST on demand start, as both kits\' Setups leave it; started by HOSTCTL start after the logon',
}
HOST_ORDERS = tuple(ORDER_NOTES)


def digest(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


# ---------------------------------------------------------------- scripts

def scripts(system, bind, host_order):
    """{name: text} of the phase scripts HNTPROBE.EXE runs (CRLF)."""
    touch = SVC + r'\WDMHOST\Drivers\RDCTOUCH'
    c = ['# Control boot: install both kits, read the device without RDCTOUCH, stage it.',
         'info', 'mkdir C:\\HNT', 'mark phase install']
    if system == 'nt40':
        c += [r'run WWSET 1200 %M%\WWDM\nt3-4\nt4\SETUP.EXE /S']
    else:
        c += [r'run WWSET 1200 %M%\WWDM\nt3-4\SETUP.EXE /S',
              f'run HREG 300 {HOSTCTL} host register']
    c += [f'regvals {SVC}\\WDMHOST',
          r'run INST 1800 %M%\USB\tools\rdcuinst\RDCUINST.EXE /yes /nopause /log C:\HNT\INST.LOG',
          r'type INSTLOG C:\HNT\INST.LOG',
          'mark phase control',
          f'run START 300 {HOSTCTL} start',
          f'run HOLD 120 {HOSTCTL} hold NUL 30',
          f'run TREE 120 {HOSTCTL} tree',
          f'run HLOG 120 {HOSTCTL} log',
          'svc WDMHOST',
          'ctl control',
          f'regvals {SVC}\\WDMHOST',
          f'regdump {SVC}\\WDMHOST\\Drivers',
          f'regvals {touch}',
          f'regvals {SVC}\\RDCTOUCH',
          f'regvals {SVC}\\Mouclass\\Parameters',
          f'regvals {SVC}\\Kbdclass\\Parameters',
          'mark phase stage',
          r'copy %M%\TOUCH\RDCTOUCH.SYS %S%\drivers\RDCTOUCH.SYS',
          r'file %S%\drivers\RDCTOUCH.SYS',
          f'regsz {touch} ImagePath {bind["ImagePath"]}',
          f'regmulti {touch} HardwareIds {"|".join(bind["HardwareIds"])}',
          f'regdword {touch} Start {bind["Start"]}',
          f'regvals {GROUP_ORDER}']
    c += [f'regdword {touch}\\Parameters {name} {v}' for name, v in bind['Parameters'].items()]
    if host_order != 'as-installed':
        c += [f'run BOOT 120 {HOSTCTL} boot']
    if host_order == 'rig-group':
        c += [f'regsz {SVC}\\WDMHOST Group "Pointer Port"']
    c += [f'regvals {SVC}\\WDMHOST', f'regdump {touch}', f'regvals {SVC}\\RDCTOUCH', 'off']
    r = ['# Reading boot: the device on the bus from power-on, the host at system start.',
         'info', 'mark phase reading',
         'svc WDMHOST']
    if host_order == 'as-installed':
        r += [f'run START 300 {HOSTCTL} start', 'sleep 20', 'svc WDMHOST']
    r += [f'regvals {SVC}\\WDMHOST',
         f'regdump {SVC}\\WDMHOST\\Drivers',
         f'regvals {SVC}\\RDCTOUCH',
         f'regvals {SVC}\\Mouclass\\Parameters',
         f'run TREE 120 {HOSTCTL} tree',
         f'run HLOG 120 {HOSTCTL} log',
         'ctl reading',
         'dialogs before',
         'touch tap 30',
         'touch drag 40',
         'mark phase replug',
         'plug unplug',
         'waitctl absent 90 unplug',
         f'run TREE2 120 {HOSTCTL} tree',
         'plug replug',
         'waitctl present 120 replug',
         'sleep 5',
         'ctl replug',
         'dialogs after',
         'touch tap2 30',
         f'run HLOG2 120 {HOSTCTL} log',
         f'regdump {touch}',
         'off']
    return {'CONTROL.TXT': '\r\n'.join(c) + '\r\n', 'READING.TXT': '\r\n'.join(r) + '\r\n'}


VERBS = {'info', 'mkdir', 'mark', 'run', 'type', 'regvals', 'regdump', 'regsz', 'regmulti', 'regdword',
         'copy', 'file', 'svc', 'ctl', 'waitctl', 'touch', 'plug', 'dialogs', 'sleep', 'off'}


def check_script(text):
    lines = [l for l in text.split('\r\n') if l and not l.startswith('#')]
    for line in lines:
        if line.split(' ', 1)[0] not in VERBS:
            raise ValueError(f'unknown probe verb: {line}')
        if len(line) > 1000:
            raise ValueError(f'probe line too long: {line[:60]}')
    if lines[-1] != 'off':
        raise ValueError('a phase script must end with off')
    for line in lines:
        if line.startswith('touch ') and line.split()[1] not in J.TOUCHES:
            raise ValueError(f'no host script for {line}')
    return len(lines)


# ---------------------------------------------------------------- QEMU and QMP

class QmpError(Exception):
    pass


def qmp(port, command, arguments=None, timeout=10.0):
    with socket.create_connection(('127.0.0.1', port), timeout=timeout) as s:
        f = s.makefile('rwb')
        f.readline()

        def send(cmd, args=None):
            msg = {'execute': cmd}
            if args:
                msg['arguments'] = args
            f.write((json.dumps(msg) + '\r\n').encode('ascii'))
            f.flush()
            while True:
                line = f.readline()
                if not line:
                    raise QmpError(f'{cmd}: connection closed')
                answer = json.loads(line)
                if 'return' in answer:
                    return answer['return']
                if 'error' in answer:
                    raise QmpError(f'{cmd}: {answer["error"]}')
        send('qmp_capabilities')
        return send(command, arguments)


QCODES = {' ': 'spc', '\\': 'backslash', ':': ('shift', 'semicolon'), '.': 'dot', '-': 'minus',
          '_': ('shift', 'minus'), '/': 'slash', ',': 'comma'}


def key_codes(c):
    if c.isalpha():
        return ('shift', c.lower()) if c.isupper() else (c,)
    if c.isdigit():
        return (c,)
    code = QCODES[c]
    return code if isinstance(code, tuple) else (code,)


def send_keys(port, codes, hold_ms=80):
    qmp(port, 'send-key', {'keys': [{'type': 'qcode', 'data': k} for k in codes], 'hold-time': hold_ms})


def read_ppm(path):
    data = Path(path).read_bytes()
    m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s', data)
    return int(m.group(1)), int(m.group(2)), data[m.end():]


def probe_lines(text):
    """The probe's complete lines. serial.sys looks for a mouse while NT
    starts, and what it writes to COM1 then can stand before the first line."""
    done = text.replace('\x00', '')
    done = done[:done.rfind('\n') + 1]
    lines = [l.strip() for l in done.splitlines()]
    if lines:
        lines[0] = re.sub(r'^\S+?(?=HNT start )', '', lines[0])
    return [l for l in lines if l.startswith('HNT ')]


def device_args(name):
    """DEVICE as device_add takes it: QMP wants the model's numbers and
    booleans typed, where the command line takes text."""
    driver, *items = DEVICE.format(id=name).split(',')
    args = {'driver': driver}
    for item in items:
        key, text = item.split('=', 1)
        args[key] = int(text) if key in ('mode', 'maxc', 'rate') else text == 'on' if key == 'trace' else text
    return args


class Boot:
    def __init__(self, leg, tag, script, first):
        self.leg, self.tag, self.script, self.first = leg, tag, script, first
        self.work = leg.work
        self.serial = self.work / f'{tag}-serial.log'
        self.debug = self.work / f'{tag}-debug.log'
        self.actions, self.marks, self.handled = [], {}, set()
        self.proc = None
        self.shutdown = {}

    def lines(self):
        if not self.serial.is_file():
            return []
        return probe_lines(self.serial.read_bytes().decode('ascii', 'replace'))

    def debug_lines(self):
        if not self.debug.is_file():
            return []
        return self.debug.read_bytes().decode('ascii', 'replace').replace('\x00', '').splitlines()

    def act(self, kind, detail, fn):
        row = {'time': time.time(), 'kind': kind, 'detail': detail, 'ok': False}
        try:
            row['reply'] = fn()
            row['ok'] = True
        except (OSError, QmpError) as error:
            row['error'] = str(error)
        self.actions.append(row)
        print(f'{self.tag}: {kind} {detail} -> {"ok" if row["ok"] else row.get("error")}', flush=True)
        return row['ok']

    def mark(self, name):
        self.marks[name] = len(self.debug_lines())

    def qemu_args(self):
        leg = self.leg
        args = [str(leg.qemu), '-L', str(leg.qemu.parent / 'pc-bios'), '-machine', 'pc', '-cpu', leg.cpu,
                '-accel', 'tcg', '-m', leg.mem, '-rtc', 'base=localtime', '-no-reboot', '-display', 'none',
                '-nic', 'none', '-monitor', 'none', '-parallel', 'none', '-vga', 'std',
                '-qmp', f'tcp:127.0.0.1:{leg.port},server=on,wait=off',
                '-serial', f'file:{self.serial}', '-debugcon', f'file:{self.debug}',
                '-drive', f'if=ide,index=0,format=qcow2,file={leg.disk}',
                '-drive', f'if=ide,index=1,format=raw,snapshot=on,file=fat:16:{leg.medium}',
                '-device', 'qemu-xhci,id=hc,addr=0x5,p2=4,p3=4',
                '-device', DEVICE.format(id='mt1'), '-boot', 'order=c']
        return args

    def keys(self, *codes):
        if self.proc.poll() is None:
            try:
                send_keys(self.leg.port, codes)
            except (OSError, QmpError) as error:
                print(f'{self.tag}: keys {codes}: {error}', flush=True)

    def text(self, value):
        for c in value:
            self.keys(*key_codes(c))
            time.sleep(.12)

    def logon(self):
        self.keys('ctrl', 'alt', 'delete')
        time.sleep(4)
        self.keys('alt', 'u')
        self.text('Administrator')
        self.keys('ret')
        if self.first:
            # The first-logon sequence of the NT Setup legs on these bases.
            time.sleep(32)
            self.keys('ret')
            time.sleep(15)
        else:
            time.sleep(40)

    def run_box(self, command):
        if self.leg.shell == 'progman':
            self.keys('alt', 'f')
            time.sleep(2)
            self.keys('r')
        else:
            self.keys('ctrl', 'esc')
            time.sleep(2)
            self.keys('r')
        time.sleep(3)
        self.text(command)
        self.keys('ret')

    def start_probe(self):
        for drive in 'DEFG':
            self.run_box(f'{drive}:\\HNTPROBE.EXE {drive}: {drive}:\\{self.script}')
            deadline = time.monotonic() + 40
            while time.monotonic() < deadline:
                if any(l.startswith('HNT start ') for l in self.lines()):
                    return True
                if self.proc.poll() is not None:
                    return False
                time.sleep(1)
            self.keys('esc')
            time.sleep(2)
        return False

    def screendump(self, name):
        path = self.work / f'{self.tag}-{name}.ppm'
        try:
            qmp(self.leg.port, 'screendump', {'filename': str(path)})
            return path
        except (OSError, QmpError):
            return None

    def react(self, line):
        """The host's answers to the probe's wait lines."""
        if line in self.handled:
            return
        m = re.match(r'^HNT touch-wait (\S+) ', line)
        if m:
            self.handled.add(line)
            name = m.group(1)
            time.sleep(1)
            self.act('touch', name, lambda: qmp(self.leg.port, 'qom-set', {
                'path': '/machine/peripheral/mt1' if not self.leg.replugged else '/machine/peripheral/mt2',
                'property': 'script', 'value': J.TOUCHES[name]['script']}))
            return
        if line == 'HNT plug-wait unplug':
            self.handled.add(line)
            self.mark('unplug')
            self.act('unplug', 'mt1', lambda: qmp(self.leg.port, 'device_del', {'id': 'mt1'}))
        elif line == 'HNT plug-wait replug':
            self.handled.add(line)
            self.mark('replug')
            if self.act('replug', 'mt2 on port 1', lambda: qmp(self.leg.port, 'device_add', device_args('mt2'))):
                self.leg.replugged = True

    def wait_poweroff(self):
        started = time.monotonic()
        self.mark('poweroff')
        previous, same = None, 0
        while time.monotonic() - started < POWEROFF_SECONDS:
            code = self.proc.poll()
            if code is not None:
                return {'outcome': 'exited', 'exit_code': code, 'seconds': round(time.monotonic() - started)}
            time.sleep(5)
            path = self.screendump('shutdown')
            if path and path.is_file():
                screen = path.read_bytes()
                same = same + 1 if screen == previous else 0
                previous = screen
                host = any('host: shutdown:' in l for l in self.debug_lines()[self.marks['poweroff']:])
                # NT 3.1 to 4.0 stop at their "safe to turn off" screen.
                if same >= 2 and host and time.monotonic() - started >= 20:
                    return {'outcome': 'halted', 'seconds': round(time.monotonic() - started)}
        return {'outcome': 'timeout', 'seconds': round(time.monotonic() - started)}

    def go(self):
        argv = self.qemu_args()
        (self.work / f'{self.tag}-argv.json').write_text(json.dumps(argv, indent=1) + '\n', encoding='ascii')
        log = (self.work / f'{self.tag}-qemu.log').open('wb')
        flags = getattr(subprocess, 'CREATE_NO_WINDOW', 0)
        self.proc = subprocess.Popen(argv, cwd=self.work, stdout=log, stderr=subprocess.STDOUT,
                                     creationflags=flags)
        outcome = 'boot time limit reached'
        try:
            time.sleep(self.leg.boot_s)
            if self.proc.poll() is not None:
                return 'QEMU exited before the logon'
            self.logon()
            if not self.start_probe():
                self.screendump('noprobe')
                return 'the probe did not start'
            limit = time.monotonic() + BOOT_MINUTES * 60
            while time.monotonic() < limit:
                lines = self.lines()
                for line in lines:
                    self.react(line)
                if any(l.startswith('HNT poweroff ') for l in lines):
                    self.shutdown = self.wait_poweroff()
                    return 'complete'
                if self.proc.poll() is not None:
                    self.screendump('exit')
                    return f'QEMU exited ({self.proc.returncode}) before the probe asked to power off'
                time.sleep(1)
            self.screendump('timeout')
            return outcome
        finally:
            if self.proc.poll() is None:
                self.screendump('final')
                try:
                    qmp(self.leg.port, 'quit', timeout=5)
                    self.proc.wait(timeout=20)
                except (OSError, QmpError, subprocess.TimeoutExpired):
                    self.proc.kill()
                    self.proc.wait()
            log.close()

    def evidence(self, outcome):
        return {'outcome': outcome, 'lines': self.lines(), 'debug': self.debug_lines(),
                'marks': self.marks, 'actions': self.actions, 'shutdown': self.shutdown}


class Leg:
    def __init__(self, a):
        self.a = a
        self.system = a.system
        base, self.cpu, self.mem, self.boot_s, self.shell = PROFILES[a.system]
        self.base = find_base(a.bases, base)
        self.qemu = a.qemu.resolve()
        self.qimg = self.qemu.with_name('qemu-img.exe')
        self.port = a.port
        self.work = a.work.resolve()
        self.disk = self.work / 'disk.qcow2'
        self.medium = self.work / 'medium'
        self.replugged = False

    def run(self):
        inputs = preflight(self.a)
        bind = json.loads((HERE / 'binding.json').read_text(encoding='ascii'))
        self.work.mkdir(parents=True)
        shutil.copytree(HERE / 'medium', self.medium)
        # What the guest is given, hashed from the copy it reads.
        medium = {p.relative_to(self.medium).as_posix(): digest(p)
                  for p in sorted(self.medium.rglob('*')) if p.is_file()}
        lists = {f'{folder}/{listing}': (self.medium / folder / listing).read_bytes().decode('latin-1')
                 for folder, (listing, _) in J.KITS.items()}
        for name, text in scripts(self.system, bind, self.a.host_order).items():
            (self.medium / name).write_bytes(text.encode('ascii'))
        fmt = 'qcow2' if self.base.suffix == '.qcow2' else 'raw'
        subprocess.run([str(self.qimg), 'create', '-f', 'qcow2', '-F', fmt, '-b', str(self.base), str(self.disk)],
                       check=True, capture_output=True)
        ev = {'system': self.system, 'host_order': self.a.host_order, 'base': str(self.base),
              'base_sha256': digest(self.base) if self.a.hash_base else None,
              'touch_sha256': inputs['touch_sha256'], 'probe_sha256': inputs['probe_sha256'],
              'medium': medium, 'kit_lists': lists, 'binding': bind, 'commit': inputs['commit'],
              'touch_source': inputs['touch_source'], 'boots': {}}
        outcome = 'complete'
        for tag, script, first in (('control', 'CONTROL.TXT', True), ('reading', 'READING.TXT', False)):
            boot = Boot(self, tag, script, first)
            outcome = boot.go()
            print(f'{tag}: {outcome}', flush=True)
            ev['boots'][tag] = boot.evidence(outcome)
            (self.work / 'evidence.json').write_text(json.dumps(ev, indent=1) + '\n', encoding='ascii')
            if outcome != 'complete':
                break
        return outcome, ev


def find_base(dirs, name):
    for d in dirs:
        p = Path(d) / name
        if p.is_file():
            return p.resolve()
    raise FileNotFoundError(f'{name} in none of {[str(d) for d in dirs]}')


def preflight(a):
    """The stage as stage.py left it, the medium's kits and the machine's QEMU."""
    inputs = json.loads((HERE / 'inputs.json').read_text(encoding='ascii'))
    for name, expected in inputs['files'].items():
        path = (HERE / name).resolve()
        if not path.is_relative_to(HERE) or not path.is_file() or digest(path) != expected:
            raise ValueError(f'staged input changed or missing: {name}')
    staged = {p.relative_to(HERE).as_posix() for p in (HERE / 'medium').rglob('*') if p.is_file()}
    extra = staged - set(inputs['files'])
    if extra:
        raise ValueError(f'unstaged files on the medium: {sorted(extra)}')
    if digest(HERE / 'medium/TOUCH/RDCTOUCH.SYS') != inputs['touch_sha256']:
        raise ValueError('RDCTOUCH.SYS is not the staged image')
    for path in (a.qemu, a.qemu.with_name('qemu-img.exe'), a.qemu.parent / 'pc-bios/bios-256k.bin'):
        if not Path(path).is_file():
            raise FileNotFoundError(path)
    if digest(a.qemu) != QEMU_SHA:
        raise ValueError('unexpected QEMU binary: the usb-mtouch build is required')
    return inputs


def check(a):
    inputs = preflight(a)
    base = find_base(a.bases, PROFILES[a.system][0])
    bind = json.loads((HERE / 'binding.json').read_text(encoding='ascii'))
    with tempfile.TemporaryDirectory() as tmp:
        counts = {}
        for name, text in scripts(a.system, bind, a.host_order).items():
            (Path(tmp) / name).write_bytes(text.encode('ascii'))
            counts[name] = check_script(text)
    leg = Leg(a)
    argv = Boot(leg, 'control', 'CONTROL.TXT', True).qemu_args()
    print(f'{a.system}: stage {len(inputs["files"])} files verified at {inputs["commit"][:8]}, '
          f'RDCTOUCH.SYS {inputs["touch_sha256"][:16]} ({inputs["touch_source"]})')
    print(f'{a.system}: base {base}, QEMU usb-mtouch build {QEMU_SHA[:16]}, {len(argv)} arguments')
    print(f'{a.system}: scripts {counts}, host order {a.host_order}')
    return 0


def judge_folder(work, pin=None):
    ev = json.loads((Path(work) / 'evidence.json').read_text(encoding='ascii'))
    results = J.judge(ev, pin=pin)
    outcomes = {tag: boot.get('outcome') for tag, boot in ev.get('boots', {}).items()}
    complete = list(outcomes) == ['control', 'reading'] and all(o == 'complete' for o in outcomes.values())
    for name, ok, detail in results:
        print(f'{"PASS" if ok else "FAIL"} {name}: {detail}', flush=True)
    passed = complete and all(ok for _, ok, _ in results)
    note = ORDER_NOTES.get(ev.get('host_order'), 'unknown')
    (Path(work) / 'result.json').write_text(json.dumps(
        {'system': ev.get('system'), 'host_order': ev.get('host_order'), 'host_order_note': note,
         'outcomes': outcomes,
         'passed': passed, 'checks': [[n, ok, d] for n, ok, d in results]}, indent=1) + '\n', encoding='ascii')
    print(f'verdict {"pass" if passed else "fail"} ({outcomes})', flush=True)
    print(f'host order {ev.get("host_order")}: {note}', flush=True)
    if not complete:
        return 2
    return 0 if passed else 1


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('run')
    r.add_argument('system', choices=sorted(PROFILES))
    r.add_argument('--bases', type=Path, nargs='+', required=True)
    r.add_argument('--qemu', type=Path, required=True)
    r.add_argument('--work', type=Path, required=True)
    r.add_argument('--port', type=int, required=True)
    r.add_argument('--host-order', choices=HOST_ORDERS, required=True)
    r.add_argument('--hash-base', action='store_true')
    r.add_argument('--check', action='store_true')
    j = sub.add_parser('judge')
    j.add_argument('work', type=Path)
    j.add_argument('--binding', metavar='SHA256', help='the binding digest the run was recorded with')
    a = ap.parse_args(argv)
    if a.cmd == 'judge':
        return judge_folder(a.work, a.binding)
    if a.check:
        return check(a)
    if a.work.exists():
        raise SystemExit(f'{a.work} exists: a reading starts in a new folder')
    if not 5900 <= a.port <= 65533:
        raise SystemExit('a queue port block is required')
    Leg(a).run()
    return judge_folder(a.work)


if __name__ == '__main__':
    start = time.monotonic()
    try:
        code = main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        print(f'hosted NT reading: {error}', flush=True)
        code = 4
    print(f'exit {code}, seconds {time.monotonic() - start:.0f}', flush=True)
    raise SystemExit(code)
