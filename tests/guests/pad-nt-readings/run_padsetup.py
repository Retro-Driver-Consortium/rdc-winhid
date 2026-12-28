# SPDX-License-Identifier: GPL-2.0-or-later
"""The game pad through winhid Setup on Windows NT 3.1 to 4.0 (README.md).

  run_padsetup.py stage OUT --kits KITS --winwdm18 DIR --kit KIT --old-image rdcupad.sys --probe JOYPROBE.EXE
                        --groups PMGROUPS.EXE
  run_padsetup.py run LEG SYSTEM --bases DIR... --qemu EXE --python EXE --work DIR --port N [--check]
  run_padsetup.py judge WORK

SYSTEM is nt31, nt35, nt351 or nt40; with -ntfs the guest first makes its drive
NTFS with its own CONVERT (the nt31 base is NTFS as its Setup made it).
After each restart the pad is read first, then the same Setup command finishes
the change, as for a user who runs it again.
LEG is early18 (life18 with the host's early start switched off, which Setup
switches on and leaves so at the removal, because rdc-usb-windows' drivers use
the host too), reg18 (with the host unregistered, which Setup cannot repair
and says so), life17 or life18 (install, read, upgrade, read, remove, look again; over
rdc-winwdm 1.7 or a build of 1.8), or cut17-S or cut18-S: the machine loses its
power S seconds after Setup starts, then Setup runs again.
The rig types a HOSTCTL command only where Setup's message tells the user to
run one (rdc-winwdm 1.7 on NT 3.1 to 3.51), and to set the host back in early18
and reg18."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run_pad as P  # noqa: E402

R = P.R
HOST = R.SVC + r'\WDMHOST'
PAD = HOST + r'\Drivers\RDCUPAD'
NOTE = r'SOFTWARE\RDC\WinHidHost'
KIT = r'%M%\{}\nt3-4\RDCHCMD.EXE'
IMAGES = ('RDCUPAD.SYS', 'RDCUPADB.SYS')
MESSAGE = 'its driver host is not set up'


def setup(label, kit, arguments):
    return [f'run {label} 900 {KIT.format(kit)} {arguments} /yes /nopause /log C:\\HNT\\{label}.LOG',
            f'type {label}L C:\\HNT\\{label}.LOG']


def state(tag):
    return ([f'mark state {tag}', f'regvals {HOST}', f'regdump {PAD}', f'regvals {P.DRIVERS32}', f'regvals {NOTE}',
             r'file %S%\RDCUPJOY.DLL', 'svc WDMHOST'] + [f'file %S%\\drivers\\{n}' for n in IMAGES])


def groups(tag):
    """What Program Manager has of Setup's items, and whether the status helper runs."""
    return [f'run PM{tag} 90 %M%\\PMGROUPS.EXE C:\\HNT\\PM{tag}.TXT', f'type PM{tag}L C:\\HNT\\PM{tag}.TXT']


def reading(tag):
    return [f'mark pad {tag}', f'run JOY{tag} 200 %M%\\JOYPROBE.EXE {P.SECONDS} C:\\HNT\\JOY{tag}.TXT',
            f'type JOY C:\\HNT\\JOY{tag}.TXT', 'mark padend']


CONVERT = [('convert', ['info', 'run CONV 300 cmd.exe /c echo Y| convert C: /FS:NTFS', 'off'], None),
           ('converting', ['off'], None)]


# The driver host as Setup has to put right itself: what the rig undoes after both installations.
UNDONE = {'early18': 'early off', 'reg18': 'host unregister'}


def boots(leg, system):
    """[(tag, lines, seconds after "run KIT start" to cut the power or None)].
    After a restart the same command finishes the change (DONE1 to DONE4)."""
    kind, _, at = leg.partition('-')
    old = kind.endswith('17')
    winwdm = 'WWDM' if old else 'W18'
    named = old and system != 'nt40'        # 1.7 leaves the host unregistered there
    a = ['info', 'mkdir C:\\HNT',
         f'run WWSET 1200 %M%\\{winwdm}\\nt3-4\\' + ('nt4\\' if system == 'nt40' else '') + 'SETUP.EXE /S',
         f'regvals {HOST}', 'off']
    b = ['info']
    if named:
        b += setup('REFUSED', 'KOLD', '/gamepad') + state('refused') + \
             [f'run HREG 300 %M%\\{winwdm}\\nt3-4\\host\\HOSTCTL.EXE host register']
    b += [r'run INST 1800 %M%\USB\tools\rdcuinst\RDCUINST.EXE /yes /nopause /log C:\HNT\INST.LOG']
    if kind in UNDONE:
        b += [f'run HOFF 300 %M%\\{winwdm}\\nt3-4\\host\\HOSTCTL.EXE {UNDONE[kind]}', f'regvals {HOST}']
    b += ['off']
    install = ['info'] + state('before') + setup('KIT', 'KOLD', '/gamepad') + state('installed') + groups('SET') + ['off']
    rows = [('winwdm', a, None), ('usb', b, None)]
    if named:       # what that run installed without the pads is finished first
        rows.append(('settle', ['info'] + setup('SETTLE', 'KOLD', '/gamepad') + ['off'], None))
    if kind.startswith('cut'):
        again = ['info'] + state('cut') + setup('AGAIN', 'KOLD', '/gamepad') + setup('AGAIN2', 'KOLD', '/gamepad') + \
            state('installed') + ['off']
        return rows + [('reading-install', install, int(at)), ('reading-again', again, None),
                       ('reading-first', ['info'] + reading('1') + setup('DONE1', 'KOLD', '/gamepad') + ['off'], None)]
    return rows + [
        ('reading-install', install, None),
        ('reading-first', ['info'] + groups('LOGON') + reading('1') + setup('DONE1', 'KOLD', '/gamepad') +
         setup('UPGRADE', 'K', '/upgrade') + state('upgraded') + ['off'], None),
        ('reading-second', ['info'] + groups('UP') + reading('2') + setup('DONE2', 'K', '/upgrade') +
         setup('REMOVE', 'K', '/uninstall /purge') + state('removed') + ['off'], None),
        ('reading-retire', ['info'] + setup('DONE3', 'K', '/uninstall /purge') + state('retired') + ['off'], None),
        ('reading-gone', ['info'] + setup('DONE4', 'K', '/uninstall /purge') + state('gone') + groups('GONE') + ['off'], None)]


class Boot(P.Boot):
    def __init__(self, leg, tag, script, first, cut):
        super().__init__(leg, tag, script, first)
        self.cut, self.cut_at, self.was_cut = cut, None, False
        self.pad_log = f'{tag}-pad.log'

    def qemu_args(self):
        args = super().qemu_args()
        if self.cut is not None:
            # The cut ends QEMU without closing its image. Written through, the
            # disk then has every write the guest completed.
            disk = next(i for i, x in enumerate(args) if x.startswith('if=ide,index=0,') and x.endswith(str(self.leg.disk)))
            args[disk] += ',cache=writethrough'
        return args

    def start_probe(self):
        """The medium is D:. On NT 3.x Setup's helper says at the logon that it has finished and waits for
        OK, and a slow guest loses the first keys, so D: is tried again; what is open is closed first."""
        for attempt in range(6):
            for _ in range(3 if attempt else 0):
                self.keys('esc')
                time.sleep(2)
            self.run_box(f'D:\\HNTPROBE.EXE D: D:\\{self.script}')
            deadline = time.monotonic() + 45
            while time.monotonic() < deadline:
                if any(l.startswith('HNT start ') for l in self.lines()):
                    return True
                if self.proc.poll() is not None:
                    return False
                time.sleep(1)
            self.screendump(f'try{attempt}')
        return False

    def react(self, line):
        if self.cut is not None and self.cut_at is None and line.startswith('HNT run KIT start '):
            self.cut_at = time.monotonic() + self.cut
        super().react(line)

    def lines(self):
        found = super().lines()
        if self.cut_at and time.monotonic() >= self.cut_at and self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait()
            self.was_cut = True
        return found


class Convert(P.Boot):
    """The start that converts the drive: no logon. It ends with a restart."""
    def logon(self):
        limit = time.monotonic() + 1800
        while self.proc.poll() is None and time.monotonic() < limit:
            time.sleep(5)

    def start_probe(self):
        return False

    def go(self):
        for _ in range(3):      # NT 3.5 restarts more than once before it is done
            super().go()
            if self.proc.returncode == 0 and self.leg.file_system() == 'NTFS':
                return 'complete'
        return 'not converted'


class Leg(P.Leg):
    def __init__(self, a):
        self.ntfs = a.system.endswith('-ntfs')
        a.system = a.system.removesuffix('-ntfs')
        super().__init__(a)
        self.leg = a.leg

    def file_system(self):
        head = self.work / 'head.bin'
        subprocess.run([str(self.qimg), 'dd', '-f', 'qcow2', '-O', 'raw', 'bs=512', 'count=2048', f'if={self.disk}',
                        f'of={head}'], check=True, capture_output=True)
        data = head.read_bytes()
        at = int.from_bytes(data[454:458], 'little') * 512
        return data[at + 3:at + 11].decode('latin-1').strip()

    def run(self):
        P.preflight()
        self.work.mkdir(parents=True)
        shutil.copytree(HERE / 'medium', self.medium)
        rows = boots(self.leg, self.system)
        if self.ntfs:
            rows = CONVERT + rows
        for n, (tag, lines, _) in enumerate(rows):
            text = '\r\n'.join(lines) + '\r\n'
            R.check_script(text)
            (self.medium / f'BOOT{n}.TXT').write_bytes(text.encode('ascii'))
        fmt = 'qcow2' if self.base.suffix == '.qcow2' else 'raw'
        subprocess.run([str(self.qimg), 'create', '-f', 'qcow2', '-F', fmt, '-b', str(self.base), str(self.disk)],
                       check=True, capture_output=True)
        inputs = json.loads((HERE / 'inputs.json').read_text(encoding='ascii'))
        ev = {'leg': self.leg, 'system': self.system, 'ntfs': self.ntfs or self.system == 'nt31', 'base': str(self.base), 'inputs': inputs, 'boots': {}}
        for n, (tag, _, cut) in enumerate(rows):
            boot = (Convert(self, tag, f'BOOT{n}.TXT', False) if tag == 'converting' else
                    Boot(self, tag, f'BOOT{n}.TXT', n == 0, cut))
            outcome = boot.go()
            if cut is not None and boot.was_cut and 'before the probe asked' in outcome:
                outcome = 'cut'
            print(f'{tag}: {outcome}', flush=True)
            ev['boots'][tag] = boot.evidence(outcome)
            pad = self.work / f'{tag}-pad.log'
            ev['boots'][tag]['pad'] = pad.read_text(encoding='utf-8').splitlines()[:400] if pad.is_file() else []
            (self.work / 'evidence.json').write_text(json.dumps(ev, indent=1) + '\n', encoding='ascii')
            if outcome != ('cut' if cut is not None else 'complete'):
                return outcome, ev
        return 'complete', ev


def between(lines, start, stops=('HNT mark ', 'HNT run ')):
    out, on = [], False
    for line in lines:
        if on and line.startswith(stops):
            break
        if on:
            out.append(line)
        on = on or line == f'HNT mark {start}'
    return out


def ended(lines, label):
    m = next((re.match(rf'HNT run {label} exit=(\d+)', l) for l in lines if l.startswith(f'HNT run {label} exit=')), None)
    return int(m[1]) if m else None


def finished(lines, label):
    """The change is through, with nothing left."""
    return ended(lines, label) == 0 and not undone(lines, label)


def undone(lines, label):
    """What Setup says it could not do, the Program Manager items among them."""
    return [l.split('Not done: ', 1)[1] for l in lines if f'HNT out {label} Not done: ' in l]


def judge(ev):
    """[(name, ok, detail)]"""
    system, leg, out = ev['system'], ev['leg'], []
    all_boots = ev['boots']
    files = ev['inputs']['files']
    new, old = files['medium/K/nt3-4/RDCUPAD.SYS'], files['medium/KOLD/nt3-4/RDCUPAD.SYS']

    def add(name, ok, detail=''):
        out.append((name, bool(ok), detail))

    def lines(tag):
        return all_boots.get(tag, {}).get('lines', [])

    def present(rows):
        text = '\n'.join(rows)
        return dict(key=f'reg {PAD}'.lower() + '|imagepath' in text.lower(),
                    joystick='joystick sz rdcupjoy.dll' in text.lower(),
                    images=set(re.findall(r'HNT file .*?(?:RDCUPADB?)\.SYS size=\d+ sha256=([0-9a-f]{64})', text, re.I)),
                    library=bool(re.search(r'HNT file .*RDCUPJOY\.DLL size=', text, re.I)),
                    note='|hoststart ' in text.lower())

    def pad(tag, number):
        rows = P.joy_lines(lines(tag))
        for name, ok, detail in P.J.check(rows, system in ('nt351', 'nt40')):
            add(f'{number}-{name}', ok, detail)
        add(f'{number}-bound', any('RDCUPAD start device -> 0' in l for l in all_boots.get(tag, {}).get('debug', [])))

    typed = [l for boot in all_boots.values() for l in boot['lines'] if re.match(r'HNT run \S+ start .*HOSTCTL', l, re.I)]
    named = '17' in leg and system != 'nt40'
    add('typed-hostctl', len(typed) == int(named or leg in UNDONE), typed)
    if leg in UNDONE:
        def host(tag, start):
            return [l for l in between(lines(tag), start) if re.match(r'HNT reg SYSTEM\\\S*WDMHOST\|(Start|Group) ', l, re.I)]
        add('undone', ended(lines('usb'), 'HOFF') in (0, 3), ended(lines('usb'), 'HOFF'))
    if leg == 'early18':
        plan = '\n'.join(l for l in lines('reading-install') if 'HNT out KIT ' in l)
        add('plan-names-it', 'HOSTCTL early on' in plan)
        before, after = host('reading-install', 'state before'), host('reading-install', 'state installed')
        add('set-up', before != after and any('Keyboard Port' in l for l in after), [before, after])
        add('note', present(between(lines('reading-install'), 'state installed'))['note'])
        # The drivers of rdc-usb-windows are in the host too, so the removal leaves it as it is.
        add('left-for-others', host('reading-gone', 'state gone') == after, host('reading-gone', 'state gone'))
    if named:
        rows = lines('usb')
        text = '\n'.join(l for l in rows if 'REFUSED' in l)
        add('refused-message', ended(rows, 'REFUSED') in (1, 3, 4) and MESSAGE in text, ended(rows, 'REFUSED'))
        got = present(between(rows, 'state refused'))
        add('refused-nothing', not got['key'] and not got['images'] and not got['joystick'], str(got))
    if leg == 'reg18':
        # The installed kit has no HOST folder to register the host from, so Setup leaves the pads
        # out, names the command and writes nothing of them.
        rows = lines('reading-install')
        got = present(between(rows, 'state installed'))
        add('refused-message', ended(rows, 'KIT') == 4 and any(MESSAGE in l for l in rows), ended(rows, 'KIT'))
        add('refused-nothing', not (got['key'] or got['images'] or got['joystick'] or got['note']), str(got))
        return out
    add('winwdm', ended(lines('winwdm'), 'WWSET') in (0, 3), ended(lines('winwdm'), 'WWSET'))
    add('usb', ended(lines('usb'), 'INST') in (0, 3), ended(lines('usb'), 'INST'))
    run = 'reading-again' if leg.startswith('cut') else 'reading-install'
    labels = ('AGAIN', 'AGAIN2') if leg.startswith('cut') else ('KIT',)
    codes = [ended(lines(run), label) for label in labels]
    add('install-exit', codes[-1] in ((0, 3) if leg.startswith('cut') else (3,)), codes)
    # On NT 3.x the helper makes the items at the next logon (judged there), so only others count here.
    left = [l for l in undone(lines(run), labels[-1]) + undone(lines('reading-first'), 'UPGRADE')
            if system == 'nt40' or not l.startswith('Program Manager')]
    add('items', not left, left)
    got = present(between(lines(run), 'state installed'))
    add('installed', got['key'] and got['joystick'] and got['library'] and old in got['images'], str(got))
    if leg.startswith('cut'):
        add('cut', all_boots.get('reading-install', {}).get('outcome') == 'cut')
        pad('reading-first', 1)
        add('install-finished', finished(lines('reading-first'), 'DONE1'), ended(lines('reading-first'), 'DONE1'))
        return out
    pad('reading-first', 1)
    add('install-finished', finished(lines('reading-first'), 'DONE1'), ended(lines('reading-first'), 'DONE1'))
    if system != 'nt40':
        for label, tag in (('SET', 'reading-install'), ('LOGON', 'reading-first'), ('UP', 'reading-second'),
                           ('GONE', 'reading-gone')):
            rows = [l.split(f'HNT out PM{label}L ', 1)[1] for l in lines(tag) if f'HNT out PM{label}L ' in l]
            text = '\n'.join(rows)
            here = [name in text for name in ('RDC WinHID Settings', 'Read Me', 'Uninstall RDC WinHID', 'RDCHMON')]
            add(f'groups-{label.lower()}', rows and ('/shellitems' in text if label == 'SET' else not any(here) if label == 'GONE' else all(here)), rows)
        rows = [l for l in lines('reading-first') if 'HNT out PMLOGONL PM helper' in l]
        add('helper-runs', rows and rows[0].endswith('runs'), rows)
    add('upgrade-exit', ended(lines('reading-first'), 'UPGRADE') == 3, ended(lines('reading-first'), 'UPGRADE'))
    got = present(between(lines('reading-first'), 'state upgraded'))
    add('upgraded', got['key'] and new in got['images'], str(got))
    pad('reading-second', 2)
    add('upgrade-finished', finished(lines('reading-second'), 'DONE2'), ended(lines('reading-second'), 'DONE2'))
    add('remove-exit', ended(lines('reading-second'), 'REMOVE') in (0, 3), ended(lines('reading-second'), 'REMOVE'))
    ends = [ended(lines('reading-retire'), 'DONE3'), ended(lines('reading-gone'), 'DONE4')]
    add('remove-finished', finished(lines('reading-retire'), 'DONE3') or finished(lines('reading-gone'), 'DONE4'), ends)
    got = present(between(lines('reading-gone'), 'state gone'))
    add('gone', not (got['key'] or got['joystick'] or got['library'] or got['images'] or got['note']), str(got))
    return out


def verdict(ev):
    checks = judge(ev)
    for name, ok, detail in checks:
        print(f'{"ok  " if ok else "FAIL"} {name}  {detail}')
    passed = all(ok for _, ok, _ in checks)
    print(f'{ev["leg"]} {ev["system"]} {"NTFS" if ev["ntfs"] else "FAT"}: {"PASS" if passed else "FAIL"}')
    return 0 if passed else 1


def stage(a):
    out = a.out.resolve()
    if out.exists():
        raise SystemExit(f'{out} exists: stage into a new folder')
    medium = out / 'medium'
    import stage as hosted_stage
    for folder, (listing, pin) in P.KITS.items():
        hosted_stage.verify_kit(a.kits / folder, listing, pin, ())
        shutil.copytree(a.kits / folder, medium / folder)
    shutil.copytree(a.winwdm18, medium / 'W18')
    for name in ('K', 'KOLD'):
        shutil.copytree(a.kit, medium / name)
    shutil.copyfile(a.old_image, medium / 'KOLD/nt3-4/RDCUPAD.SYS')
    # Setup checks each file against the package's list.
    listing = medium / 'KOLD/SHA256.TXT'
    text = listing.read_bytes().decode('ascii')
    new, old = R.digest(a.kit / 'nt3-4/RDCUPAD.SYS'), R.digest(a.old_image)
    if text.lower().count(new) != 1:
        raise SystemExit('the kit\'s SHA256.TXT does not name its driver once')
    at = text.lower().index(new)
    listing.write_bytes((text[:at] + old + text[at + 64:]).encode('ascii'))
    if R.digest(a.old_image) == R.digest(a.kit / 'nt3-4/RDCUPAD.SYS'):
        raise SystemExit('--old-image is the kit\'s own driver: an upgrade would change nothing')
    shutil.copyfile(a.kits / 'HNTPROBE.EXE', medium / 'HNTPROBE.EXE')
    shutil.copyfile(a.probe, medium / 'JOYPROBE.EXE')
    shutil.copyfile(a.groups, medium / 'PMGROUPS.EXE')
    (out / 'hosted').mkdir()
    for name in ('run_legs.py', 'judge.py', 'stage.py'):
        shutil.copyfile(P.HOSTED / name, out / 'hosted' / name)
    for name in ('run_pad.py', 'run_padsetup.py', 'judge.py', 'legsetup.ps1', 'README.md'):
        shutil.copyfile(HERE / name, out / name)
    shutil.copyfile(P.ROOT / 'src/wdm/pad/test/sim/rdcupdem.py', out / 'rdcupdem.py')
    files = {p.relative_to(out).as_posix(): R.digest(p) for p in sorted(out.rglob('*')) if p.is_file()}
    commit = subprocess.run(['git', '-C', str(P.ROOT), 'rev-parse', 'HEAD'], check=True, capture_output=True,
                            text=True).stdout.strip()
    (out / 'inputs.json').write_text(json.dumps({'commit': commit, 'files': files}, indent=1) + '\n', encoding='ascii')
    print(f'staged {out}: {len(files)} files at {commit[:8]}')
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='verb', required=True)
    s = sub.add_parser('stage')
    s.add_argument('out', type=Path)
    for name in ('kits', 'winwdm18', 'kit', 'old-image', 'probe', 'groups'):
        s.add_argument('--' + name, type=Path, required=True)
    r = sub.add_parser('run')
    r.add_argument('leg')
    r.add_argument('system', choices=sorted(R.PROFILES) + ['nt35-ntfs', 'nt351-ntfs', 'nt40-ntfs'])
    r.add_argument('--bases', nargs='+', required=True)
    for name in ('qemu', 'python', 'work'):
        r.add_argument('--' + name, type=Path, required=True)
    r.add_argument('--port', type=int, required=True)
    r.add_argument('--check', action='store_true')
    j = sub.add_parser('judge')
    j.add_argument('work', type=Path)
    a = ap.parse_args(argv)
    if a.verb == 'stage':
        return stage(a)
    if a.verb == 'judge':
        return verdict(json.loads((a.work / 'evidence.json').read_text(encoding='ascii')))
    if not re.fullmatch(r'life1[78]|cut1[78]-\d{1,3}|early18|reg18', a.leg):
        raise SystemExit('LEG is life17, life18, early18, reg18, cut17-S or cut18-S')
    inputs = P.preflight()
    if a.check:
        R.find_base(a.bases, R.PROFILES[a.system.removesuffix('-ntfs')][0])
        counts = [R.check_script('\r\n'.join(l) + '\r\n') for _, l, _ in CONVERT + boots(a.leg, a.system.removesuffix('-ntfs'))]
        print(f'{a.leg} {a.system}: {len(inputs["files"])} staged files verified, scripts {counts}')
        return 0
    try:
        outcome, ev = Leg(a).run()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f'rig: {error}')
        return 4
    code = verdict(ev)
    if outcome != 'complete':
        print(f'{a.system}: a boot did not complete: {outcome}')
        return 2
    return code


if __name__ == '__main__':
    sys.exit(main())
