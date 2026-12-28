# SPDX-License-Identifier: GPL-2.0-or-later
"""The game pad reading on Windows NT 3.1 to 4.0 (README.md).

  run_pad.py stage OUT --kits HOSTED-STAGE/medium --image rdcupad.sys --dll rdcupjoy.dll --probe JOYPROBE.EXE
  run_pad.py run SYSTEM --bases DIR... --qemu EXE --python EXE --work DIR --port N [--check]
  run_pad.py judge WORK

stage makes a folder that runs on its own: this rig, the hosted touch rig's
guest driver (../hosted-nt-readings) and the pad simulator."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
HOSTED = HERE / 'hosted' if (HERE / 'hosted').is_dir() else HERE.parent / 'hosted-nt-readings'
sys.path.insert(0, str(HOSTED))
sys.path.insert(0, str(HERE))
import run_legs as R  # noqa: E402
import judge as hosted_judge  # noqa: E402,F401  (run_legs uses its own)
import importlib.util  # noqa: E402

spec = importlib.util.spec_from_file_location('pad_judge', HERE / 'judge.py')
J = importlib.util.module_from_spec(spec)
spec.loader.exec_module(J)

PAD_ID = 'USB\\VID_2DC8&PID_3106'     # the simulator's wired 360-protocol pad
SECONDS = 60
# The lists of rdc-winwdm 1.7 and rdc-usb-windows 0.2.1.0.
KITS = {
    'WWDM': ('SHA256SUMS', '3902f7a3b6462fb9107bfa715c88222751f600a3dd2bcbf4386e1881b5b30dd7'),
    'USB': ('SHA256.TXT', '945da873e7ca727c44c346907efb1c0fd611098ab1b453862c01cd7eac707f4f'),
}
DRIVERS32 = r'SOFTWARE\Microsoft\Windows NT\CurrentVersion\Drivers32'


def scripts(system):
    pad = R.SVC + r'\WDMHOST\Drivers\RDCUPAD'
    c = ['# Control boot: install both kits, stage the pad driver and the joystick driver.',
         'info', 'mkdir C:\\HNT', 'mark phase install']
    if system == 'nt40':
        c += [r'run WWSET 1200 %M%\WWDM\nt3-4\nt4\SETUP.EXE /S']
    else:
        c += [r'run WWSET 1200 %M%\WWDM\nt3-4\SETUP.EXE /S', f'run HREG 300 {R.HOSTCTL} host register']
    c += [r'run INST 1800 %M%\USB\tools\rdcuinst\RDCUINST.EXE /yes /nopause /log C:\HNT\INST.LOG',
          'mark phase stage',
          r'copy %M%\PAD\RDCUPAD.SYS %S%\drivers\RDCUPAD.SYS',
          r'file %S%\drivers\RDCUPAD.SYS',
          r'copy %M%\PAD\RDCUPJOY.DLL %S%\RDCUPJOY.DLL',
          r'file %S%\RDCUPJOY.DLL',
          f'regsz {pad} ImagePath \\SystemRoot\\System32\\drivers\\RDCUPAD.SYS',
          f'regmulti {pad} HardwareIds {PAD_ID}',
          f'regdword {pad} Start 3',
          f'regsz "{DRIVERS32}" joystick rdcupjoy.dll',
          f'regvals "{DRIVERS32}"',
          f'regdump {pad}', 'off']
    r = ['# Reading boot: the pad on the bus from power-on, the host started after the logon.',
         'info', 'mark phase reading',
         f'run START 300 {R.HOSTCTL} start', 'sleep 30', 'svc WDMHOST',
         f'run TREE 120 {R.HOSTCTL} tree', f'run HLOG 120 {R.HOSTCTL} log',
         f'run JOY 200 %M%\\JOYPROBE.EXE {SECONDS} C:\\HNT\\JOY.TXT',
         r'type JOY C:\HNT\JOY.TXT',
         f'run HLOG2 120 {R.HOSTCTL} log', 'off']
    return {'CONTROL.TXT': '\r\n'.join(c) + '\r\n', 'READING.TXT': '\r\n'.join(r) + '\r\n'}


def joy_lines(lines):
    return [l[len('HNT out JOY '):] for l in lines if l.startswith('HNT out JOY ')]


def verdict(system, ev):
    boot = ev['boots'].get('reading', {})
    lines = joy_lines(boot.get('lines', []))
    checks = J.check(lines, system in ('nt351', 'nt40'))
    debug = boot.get('debug', [])
    bound = any('RDCUPAD start device -> 0' in l for l in debug)
    checks.insert(0, ('bound', bound, 'host: ... RDCUPAD start device -> 0'))
    checks.append(('pad-input', any('x360_start_request' in l for l in ev.get('pad', [])), 'simulator trace'))
    for name, ok, detail in checks:
        print(f'{"ok  " if ok else "FAIL"} {name}  {detail}')
    passed = all(ok for _, ok, _ in checks)
    print(f'{system}: {"PASS" if passed else "FAIL"}')
    return 0 if passed else 1


class Boot(R.Boot):
    pad_log = 'pad.log'

    def qemu_args(self):
        args = super().qemu_args()
        # The hosted rig's touch screen gives way to the pad.
        i = next(i for i, a in enumerate(args) if a.startswith('usb-mtouch'))
        del args[i - 1:i + 1]
        if self.tag.startswith('reading'):
            args += ['-chardev', f'socket,id=pad,host=127.0.0.1,port={self.leg.port + 1}',
                     '-device', 'usb-redir,chardev=pad,bus=hc.0,port=1',
                     '-d', 'cpu_reset', '-D', str(self.work / f'{self.tag}-cpu.log'), '-no-shutdown']
        return args

    def lines(self):
        found = super().lines()
        if self.tag.startswith('reading') and self.proc and self.proc.poll() is None:
            self.check_stopped(found)
        return found

    def check_stopped(self, found):
        """-no-shutdown holds a machine that reset itself (a triple fault) or
        powered off; a reset before the probe's power-off keeps its registers,
        stack and memory for the record."""
        try:
            if R.qmp(self.leg.port, 'query-status')['status'] != 'shutdown':
                return
            if not any(l.startswith('HNT poweroff ') for l in found):
                text = ''
                for command in ('info registers', 'x /96wx $esp', 'x /48bx $eip', 'info tlb'):
                    reply = R.qmp(self.leg.port, 'human-monitor-command', {'command-line': command})
                    text += f'== {command}\n{reply[:20000]}\n'
                (self.work / 'crash.txt').write_text(text, encoding='ascii', errors='replace')
                R.qmp(self.leg.port, 'dump-guest-memory',
                      {'paging': False, 'protocol': f'file:{self.work / "crash.elf"}'}, timeout=120)
            R.qmp(self.leg.port, 'quit')
            self.proc.wait(timeout=30)
        except (OSError, R.QmpError, subprocess.TimeoutExpired) as error:
            print(f'{self.tag}: stopped-machine check: {error}', flush=True)

    def go(self):
        if not self.tag.startswith('reading'):
            return super().go()
        sim = subprocess.Popen([str(self.leg.python), '-B', str(self.leg.sim), '--port', str(self.leg.port + 1),
                                '--log', str(self.work / self.pad_log)],
                               stdout=(self.work / f'{self.tag}-sim.out').open('wb'), stderr=subprocess.STDOUT,
                               creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        try:
            time.sleep(2)
            return super().go()
        finally:
            if sim.poll() is None:
                sim.kill()
            sim.wait()


class Leg(R.Leg):
    def __init__(self, a):
        super().__init__(a)
        self.python = a.python
        self.sim = HERE / 'rdcupdem.py'

    def run(self):
        preflight()
        self.work.mkdir(parents=True)
        shutil.copytree(HERE / 'medium', self.medium)
        for name, text in scripts(self.system).items():
            R.check_script(text)
            (self.medium / name).write_bytes(text.encode('ascii'))
        fmt = 'qcow2' if self.base.suffix == '.qcow2' else 'raw'
        subprocess.run([str(self.qimg), 'create', '-f', 'qcow2', '-F', fmt, '-b', str(self.base), str(self.disk)],
                       check=True, capture_output=True)
        ev = {'system': self.system, 'base': str(self.base),
              'inputs': json.loads((HERE / 'inputs.json').read_text(encoding='ascii')), 'boots': {}}
        outcome = 'complete'
        for tag, script, first in (('control', 'CONTROL.TXT', True), ('reading', 'READING.TXT', False)):
            boot = Boot(self, tag, script, first)
            outcome = boot.go()
            print(f'{tag}: {outcome}', flush=True)
            ev['boots'][tag] = boot.evidence(outcome)
            pad = self.work / 'pad.log'
            ev['pad'] = pad.read_text(encoding='utf-8').splitlines()[:400] if pad.is_file() else []
            (self.work / 'evidence.json').write_text(json.dumps(ev, indent=1) + '\n', encoding='ascii')
            if outcome != 'complete':
                break
        return outcome, ev


def preflight():
    inputs = json.loads((HERE / 'inputs.json').read_text(encoding='ascii'))
    for name, expected in inputs['files'].items():
        path = HERE / name
        if not path.is_file() or R.digest(path) != expected:
            raise ValueError(f'staged input changed or missing: {name}')
    return inputs


def stage(a):
    out = a.out.resolve()
    if out.exists():
        raise SystemExit(f'{out} exists: stage into a new folder')
    medium = out / 'medium'
    for folder, (listing, pin) in KITS.items():
        import stage as hosted_stage
        hosted_stage.verify_kit(a.kits / folder, listing, pin, ())
        shutil.copytree(a.kits / folder, medium / folder)
    shutil.copyfile(a.kits / 'HNTPROBE.EXE', medium / 'HNTPROBE.EXE')
    shutil.copyfile(a.probe, medium / 'JOYPROBE.EXE')
    (medium / 'PAD').mkdir()
    shutil.copyfile(a.image, medium / 'PAD/RDCUPAD.SYS')
    shutil.copyfile(a.dll, medium / 'PAD/RDCUPJOY.DLL')
    (out / 'hosted').mkdir()
    for name in ('run_legs.py', 'judge.py', 'stage.py'):
        shutil.copyfile(HOSTED / name, out / 'hosted' / name)
    for name in ('run_pad.py', 'judge.py', 'leg.ps1', 'README.md'):
        shutil.copyfile(HERE / name, out / name)
    shutil.copyfile(ROOT / 'src/wdm/pad/test/sim/rdcupdem.py', out / 'rdcupdem.py')
    files = {p.relative_to(out).as_posix(): R.digest(p) for p in sorted(out.rglob('*')) if p.is_file()}
    commit = subprocess.run(['git', '-C', str(ROOT), 'rev-parse', 'HEAD'], check=True, capture_output=True,
                            text=True).stdout.strip()
    (out / 'inputs.json').write_text(json.dumps({'commit': commit, 'files': files}, indent=1) + '\n',
                                     encoding='ascii')
    print(f'staged {out}: {len(files)} files at {commit[:8]}')
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='verb', required=True)
    s = sub.add_parser('stage')
    s.add_argument('out', type=Path)
    for name in ('kits', 'image', 'dll', 'probe'):
        s.add_argument('--' + name, type=Path, required=True)
    r = sub.add_parser('run')
    r.add_argument('system', choices=sorted(R.PROFILES))
    r.add_argument('--bases', nargs='+', required=True)
    r.add_argument('--qemu', type=Path, required=True)
    r.add_argument('--python', type=Path, required=True)
    r.add_argument('--work', type=Path, required=True)
    r.add_argument('--port', type=int, required=True)
    r.add_argument('--check', action='store_true')
    j = sub.add_parser('judge')
    j.add_argument('work', type=Path)
    a = ap.parse_args(argv)
    if a.verb == 'stage':
        return stage(a)
    if a.verb == 'judge':
        ev = json.loads((a.work / 'evidence.json').read_text(encoding='ascii'))
        return verdict(ev['system'], ev)
    inputs = preflight()
    if a.check:
        R.find_base(a.bases, R.PROFILES[a.system][0])
        counts = {n: R.check_script(t) for n, t in scripts(a.system).items()}
        for path in (a.qemu, a.qemu.with_name('qemu-img.exe'), a.python):
            if not path.is_file():
                raise FileNotFoundError(path)
        print(f'{a.system}: {len(inputs["files"])} staged files verified, scripts {counts}')
        return 0
    try:
        outcome, ev = Leg(a).run()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f'rig: {error}')
        return 4
    if outcome != 'complete':
        print(f'{a.system}: a boot did not complete: {outcome}')
        return 2
    return verdict(a.system, ev)


if __name__ == '__main__':
    sys.exit(main())
