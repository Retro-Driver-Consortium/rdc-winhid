# SPDX-License-Identifier: GPL-2.0-or-later
"""No-guest self-test of the hosted NT touch reading: a made-up passing run,
then planted faults that must each fail their named check (some name part of
its detail, where another cause could fail the same check); the probe's and
the judge's constants against the headers; the phase scripts; the stage's
kit check against a tampered copy."""
import copy
from pathlib import Path
import re
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
import judge as J  # noqa: E402
import run_legs as R  # noqa: E402
import stage as S  # noqa: E402

D = J.DRIVERS
T = J.TOUCH_KEY
SHA = 'ab' * 32
SCREEN = (640, 480)
CENTRE = (320, 240)
PROBE_SHA = 'ef' * 32
# Made-up kits with one file each; the released lists' own digests are
# judge.py's KITS, which check_stage holds.
KIT_FILES = {'WWDM': ('nt3-4/SETUP.EXE', '11' * 32), 'USB': ('SETUP.EXE', '22' * 32)}
KIT_LISTS = {f'{k}/{J.KITS[k][0]}': f'{digest}  {name}\r\n' for k, (name, digest) in KIT_FILES.items()}
KITS = {k: (J.KITS[k][0], S.hashlib.sha256(KIT_LISTS[f'{k}/{J.KITS[k][0]}'].encode('ascii')).hexdigest())
        for k in KIT_FILES}
FAILS = []


def say(ok, text):
    print(('PASS ' if ok else 'FAIL ') + text)
    if not ok:
        FAILS.append(text)


def binding():
    return S.binding()


def reg_lines(path, values=None):
    if values is None:
        return [f'HNT reg {path} absent 2']
    out = [f'HNT reg {path} key']
    for name, (kind, text) in values.items():
        # safe_copy in hntprobe.c writes a backslash as \\x5C.
        text = text.replace('\\', '\\x5C')
        out.append(f'HNT reg {path}|{name} {kind} {text}')
    return out


def touch_lines(name, events, cursor):
    out = [f'HNT touch-wait {name} cursor={CENTRE[0]},{CENTRE[1]} screen={SCREEN[0]},{SCREEN[1]}']
    out += [f'HNT ev {name} {k} {x} {y} held={int(h)} t={i * 40}' for i, (k, x, y, h) in enumerate(events)]
    out.append(f'HNT touch {name} done events={len(events)} downs=1 ups=1 moves=0 held_moves=0 '
               f'cursor={cursor[0]},{cursor[1]} ms=2000')
    return out


def at(point):
    x, y = J.mapped(point, SCREEN)
    return round(x), round(y)


def ctl_lines(label, opened=True, flags=1, state=3):
    if not opened:
        return [f'HNT ctl {label} open-error=2']
    return [f'HNT ctl {label} open ok',
            f'HNT ctl {label} version bytes=12 version=100 caps=80ab0f10 driver=7',
            f'HNT ctl {label} status bytes=40 version=1 header=16 total=40 entry=24 flags={flags:x} count=1 revision=3',
            f'HNT ctl {label} row 0 id=1 generation=1 kind=2 state={state:x} reason=0 fit=0 valid=0 caps=0']


def good():
    bind = binding()
    drivers = {'ImagePath': ('sz', '\\SystemRoot\\System32\\drivers\\rdcuxhci.sys')}
    hdu = {'ImagePath': ('sz', '\\SystemRoot\\System32\\drivers\\rdcuhdu.sys')}
    params = {k: ('dword', str(v)) for k, v in bind['Parameters'].items()}
    control = (['HNT start drive=D: script=D:\\CONTROL.TXT', 'HNT mark phase install',
                'HNT run WWSET exit=0 ms=1000', 'HNT run INST exit=0 ms=1000', 'HNT mark phase control',
                'HNT run START exit=0 ms=10', f'HNT svc WDMHOST state={J.SERVICE_RUNNING}']
               + ctl_lines('control', opened=False)
               + reg_lines(f'{D}\\rdcuxhci', drivers) + reg_lines(f'{D}\\rdcuhdu', hdu)
               + reg_lines(T) + reg_lines(f'{J.SERVICES}\\RDCTOUCH')
               + ['HNT mark phase stage',
                  f'HNT file C:\\WINNT\\system32\\drivers\\RDCTOUCH.SYS size=1000 sha256={SHA}',
                  'HNT run BOOT exit=0 ms=10']
               + reg_lines(J.GROUP_ORDER, {'List': ('multi', 'Base|Pointer Port|Keyboard Port|Pointer Class|Keyboard Class')})
               + reg_lines(J.HOST, {'Start': ('dword', '3')})
               + reg_lines(T, {'ImagePath': ('sz', bind['ImagePath']),
                               'HardwareIds': ('multi', '|'.join(bind['HardwareIds'])),
                               'Start': ('dword', '3')})
               + reg_lines(T + '\\Parameters', params) + reg_lines(f'{J.SERVICES}\\RDCTOUCH')
               + ['HNT end failures=0', 'HNT poweroff request privilege=1 failures=0', 'HNT poweroff ok'])
    tap, drag, tap2 = (J.TOUCHES[n]['points'] for n in ('tap', 'drag', 'tap2'))
    s, e = at(drag[0]), at(drag[1])
    moves = [('M', s[0] + (e[0] - s[0]) * i // 6, s[1] + (e[1] - s[1]) * i // 6, True) for i in range(1, 6)]
    reading = (['HNT start drive=D: script=D:\\READING.TXT', 'HNT mark phase reading',
                f'HNT svc WDMHOST state={J.SERVICE_RUNNING}']
               + reg_lines(J.HOST, {'Start': ('dword', '1'), 'Group': ('sz', 'Pointer Port')})
               + reg_lines(T, {'HostStatus': ('dword', '0'), 'HostDevices': ('dword', '1')})
               + reg_lines(f'{D}\\rdcuhdu', hdu)
               + ctl_lines('reading')
               + ['HNT dialogs before count=0']
               + touch_lines('tap', [('M', *at(tap[0]), False), ('D', *at(tap[0]), True), ('U', *at(tap[0]), False)],
                             at(tap[0]))
               + touch_lines('drag', [('D', *s, True)] + moves + [('U', *e, False)], e)
               + ['HNT mark phase replug', 'HNT plug-wait unplug', 'HNT waitctl unplug absent ok ms=900 state=-1',
                  'HNT plug-wait replug', 'HNT waitctl replug present ok ms=9000 state=1']
               + ctl_lines('replug') + ['HNT dialogs after count=0']
               + touch_lines('tap2', [('D', *at(tap2[0]), True), ('U', *at(tap2[0]), False)], at(tap2[0]))
               + ['HNT end failures=0', 'HNT poweroff request privilege=1 failures=0', 'HNT poweroff ok'])
    child = 'host: node {n} child of 3: USB\\VID_1209&PID_0005 (USB touch) instance HNT0001 -> {s}'
    cdebug = [child.format(n=4, s='rdcuhdu'), 'host: node 4 rdcuhdu start device -> 0', 'host: shutdown: 2 stack(s)']
    rdebug = [child.format(n=4, s='RDCTOUCH'), 'host: node 4 RDCTOUCH start device -> 0',
              'host: node 4 surprise removal -> 0', 'host: node 4 remove -> 0',
              child.format(n=5, s='RDCTOUCH'), 'host: node 5 RDCTOUCH start device -> 0',
              'host: shutdown: 2 stack(s) given shutdown power']
    medium = {f'{k}/{name}': digest for k, (name, digest) in KIT_FILES.items()}
    medium.update({f'{k}/{listing}': pin for k, (listing, pin) in KITS.items()})
    medium.update({'TOUCH/RDCTOUCH.SYS': SHA, 'HNTPROBE.EXE': PROBE_SHA})
    return {'system': 'nt40', 'host_order': 'rig-group', 'touch_sha256': SHA, 'probe_sha256': PROBE_SHA,
            'medium': medium, 'kit_lists': dict(KIT_LISTS), 'binding': bind,
            'boots': {'control': {'outcome': 'complete', 'lines': control, 'debug': cdebug,
                                  'marks': {'poweroff': 2}, 'actions': [],
                                  'shutdown': {'outcome': 'halted'}},
                      'reading': {'outcome': 'complete', 'lines': reading, 'debug': rdebug,
                                  'marks': {'unplug': 2, 'replug': 4, 'poweroff': 6},
                                  'actions': [{'kind': 'touch', 'detail': 'tap', 'ok': True},
                                              {'kind': 'touch', 'detail': 'drag', 'ok': True},
                                              {'kind': 'unplug', 'detail': 'mt1', 'ok': True},
                                              {'kind': 'replug', 'detail': 'mt2 on port 1', 'ok': True},
                                              {'kind': 'touch', 'detail': 'tap2', 'ok': True}],
                                  'shutdown': {'outcome': 'exited', 'exit_code': 0}}}}


def edit_lines(ev, boot, fn):
    ev['boots'][boot]['lines'] = fn(ev['boots'][boot]['lines'])
    return ev


def drop(prefix):
    return lambda lines: [l for l in lines if not l.startswith(prefix)]


def swap(old, new):
    return lambda lines: [l.replace(old, new) for l in lines]


def faults():
    """(check name, change[, detail]) rows: each change must fail that check,
    with the detail text where it is given."""
    def debug(boot, fn):
        def change(ev):
            ev['boots'][boot]['debug'] = fn(ev['boots'][boot]['debug'])
            return ev
        return change

    def lines(boot, fn):
        return lambda ev: edit_lines(ev, boot, fn)

    def shift(name, dx):
        def fn(ls):
            out = []
            for l in ls:
                m = re.match(r'^(HNT ev ' + name + r' [DU]) (\d+) (.*)$', l)
                out.append(f'{m.group(1)} {int(m.group(2)) + dx} {m.group(3)}' if m else l)
            return out
        return fn

    def actions(fn):
        def change(ev):
            ev['boots']['reading']['actions'] = fn(ev['boots']['reading']['actions'])
            return ev
        return change

    def medium(name, digest):
        def change(ev):
            if digest is None:
                del ev['medium'][name]
            else:
                ev['medium'][name] = digest
            return ev
        return change

    def kit_list(name, text):
        def change(ev):
            ev['kit_lists'][name] = text
            return ev
        return change

    def top(key, value):
        def change(ev):
            ev[key] = value
            return ev
        return change

    def cursor(name, start=None, end=None):
        # The whole phase's snapshots replaced, the messages left as they were.
        def fn(ls):
            out = []
            for l in ls:
                if start and l.startswith(f'HNT touch-wait {name} '):
                    l = re.sub(r'cursor=\S+', f'cursor={start[0]},{start[1]}', l)
                if end and l.startswith(f'HNT touch {name} done '):
                    l = re.sub(r'cursor=\S+', f'cursor={end[0]},{end[1]}', l)
                out.append(l)
            return out
        return lines('reading', fn)

    def unplayed(name, how):
        def fn(rows):
            out = []
            for a in rows:
                if a['kind'] == 'touch' and a['detail'] == name:
                    out += {'missing': [], 'refused': [dict(a, ok=False)], 'twice': [a, a]}[how]
                else:
                    out.append(a)
            return out
        return actions(fn)

    def insert_debug(boot, after, line):
        # A line inside a phase: the marks after it move with it.
        def change(ev):
            b = ev['boots'][boot]
            b['debug'] = b['debug'][:after] + [line] + b['debug'][after:]
            b['marks'] = {k: v + (v >= after) for k, v in b['marks'].items()}
            return ev
        return change

    def field(boot, key, value):
        def change(ev):
            ev['boots'][boot][key] = value
            return ev
        return change

    def start_four(ev):
        # The saved binding and its readback agree on a disabled entry.
        ev['binding'] = dict(ev['binding'], Start=4)
        return edit_lines(ev, 'control', swap(f'{T}|Start dword 3', f'{T}|Start dword 4'))

    # Other IDs or defaults in the saved binding and its readback alike.
    def other_ids(ev):
        shipped = ev['binding']['HardwareIds'][:-1]
        ev['binding'] = dict(ev['binding'], HardwareIds=['USB\\VID_DEAD&PID_BEEF', J.DEVICE_ID])
        return edit_lines(ev, 'control', swap('|'.join(shipped).replace('\\', '\\x5C'), 'USB\\x5CVID_DEAD&PID_BEEF'))

    def other_default(ev):
        ev['binding'] = dict(ev['binding'], Parameters=dict(ev['binding']['Parameters'], TouchHoldTime=901))
        return edit_lines(ev, 'control', swap('TouchHoldTime dword 900', 'TouchHoldTime dword 901'))

    def swap_taps(ev):
        rows = ev['boots']['reading']['actions']
        rows[0], rows[-1] = rows[-1], rows[0]
        return ev

    points = {n: [at(p) for p in J.TOUCHES[n]['points']] for n in J.TOUCHES}
    child = 'host: node {n} child of 3: USB\\VID_1209&PID_0005 (USB touch) instance HNT0001 -> {s}'
    return [
        ('kit-files', medium('USB/SETUP.EXE', '33' * 32), 'differ from USB/SHA256.TXT, first USB/SETUP.EXE'),
        ('kit-files', medium('WWDM/nt3-4/SETUP.EXE', None), 'first WWDM/nt3-4/SETUP.EXE'),
        ('kit-files', medium('WWDM/EXTRA.SYS', '33' * 32), 'first WWDM/EXTRA.SYS'),
        ('kit-files', kit_list('USB/SHA256.TXT', '33' * 32 + '  SETUP.EXE\r\n'), 'USB/SHA256.TXT is not the released'),
        ('kit-files', top('kit_lists', {}), 'is not the released'),
        ('kit-files', medium('TOUCH/RDCTOUCH.SYS', '33' * 32), 'not the staged image'),
        ('kit-files', medium('HNTPROBE.EXE', '33' * 32), 'not the staged probe'),
        ('phases-complete', lines('reading', drop('HNT end failures=0'))),
        ('phases-complete', lines('control', swap('HNT end failures=0', 'HNT end failures=1'))),
        ('install-winwdm', lines('control', swap('WWSET exit=0', 'WWSET exit=2'))),
        ('install-usb', lines('control', swap('INST exit=0', 'INST exit=1'))),
        ('install-usb', lines('control', drop(f'HNT reg {D}\\rdcuhdu'))),
        ('control-host-running', lines('control', swap('state=4', 'state=1'))),
        ('control-node-seen', debug('control', lambda d: d[2:])),
        ('control-no-rdctouch', lines('control', swap('HNT ctl control open-error=2', 'HNT ctl control open ok'))),
        ('control-no-rdctouch', debug('control', lambda d: [x.replace('-> rdcuhdu', '-> RDCTOUCH') for x in d])),
        ('control-no-rdctouch', lines('control', drop(f'HNT reg {T} absent'))),
        ('control-shutdown', field('control', 'shutdown', {'outcome': 'timeout'})),
        ('control-shutdown', debug('control', lambda d: d[:2])),
        ('staged-image', lines('control', swap(SHA, 'cd' * 32))),
        ('staged-image', top('touch_sha256', '.*')),
        ('binding-keys', lines('control', swap('|USB\\x5CVID_1209&PID_0005', ''))),
        ('binding-keys', lines('control', swap('TouchHoldTime dword 900', 'TouchHoldTime dword 901'))),
        ('binding-keys', lines('control', lambda ls: ls + [f'HNT reg {J.SERVICES}\\RDCTOUCH key'])),
        ('binding-keys', lines('control', swap(f'{T}|Start dword 3', f'{T}|Start dword 4'))),
        ('host-start', lines('reading', swap(f'{J.HOST}|Start dword 1', f'{J.HOST}|Start dword 3'))),
        ('host-start', lines('reading', drop(f'HNT reg {J.HOST}|Group'))),
        # The rig's own Group write under a label that denies it.
        ('host-start', top('host_order', 'hostctl-boot')),
        ('host-start', top('host_order', None)),
        ('host-start', lines('control', swap('Pointer Port|Keyboard Port|Pointer Class', 'Pointer Class|Keyboard Port|Pointer Port'))),
        ('host-start', lines('control', drop(f'HNT reg {J.GROUP_ORDER}|List'))),
        ('host-start', lines('control', swap(f'{J.GROUP_ORDER}|List multi', f'{J.GROUP_ORDER}|List sz'))),
        ('binding-keys', start_four, 'Start is not 3'),
        ('binding-keys', other_ids, 'not the IDs'),
        ('binding-keys', other_default, 'not the IDs and defaults'),
        ('action-order', swap_taps, "('touch', 'tap2'), ('touch', 'drag')"),
        ('action-order', actions(lambda a: a + [dict(a[0], ok=False)])),
        ('reading-host-running', lines('reading', swap('state=4', 'state=1'))),
        ('host-status', lines('reading', swap('HostStatus dword 0', 'HostStatus dword 3221225486'))),
        ('function-driver', debug('reading', lambda d: [x for x in d if 'node 4 RDCTOUCH start' not in x])),
        ('function-driver', insert_debug('reading', 2, child.format(n=4, s='rdcother')), 'RDCOTHER'),
        ('function-driver', insert_debug('reading', 2, child.format(n=9, s='no function driver')), 'NO FUNCTION DRIVER'),
        ('function-driver', insert_debug('reading', 2, 'host: node 4 rdcother start device -> 0'), 'RDCTOUCH None'),
        ('function-driver', insert_debug('reading', 2, 'host: node 4 RDCTOUCH start device -> c0000001'), 'RDCTOUCH None'),
        ('generic-not-claiming', debug('reading', lambda d: d + [d[0].replace('-> RDCTOUCH', '-> rdcuhdu')])),
        ('generic-not-claiming', lines('reading', drop(f'HNT reg {D}\\rdcuhdu'))),
        ('control-device', lines('reading', swap('ctl reading open ok', 'ctl reading open-error=2'))),
        ('control-device', lines('reading', swap('reading version bytes=12 version=100', 'reading version bytes=12 version=200'))),
        ('control-device', lines('reading', swap('reading status bytes=40 version=1 header=16 total=40 entry=24 flags=1',
                                                 'reading status bytes=40 version=1 header=16 total=40 entry=24 flags=5'))),
        ('control-device', lines('reading', swap('HNT ctl reading row 0 id=1 generation=1 kind=2 state=3',
                                                 'HNT ctl reading row 0 id=1 generation=1 kind=2 state=23'))),
        ('tap', lines('reading', shift('tap', 60))),
        ('tap', lines('reading', drop('HNT ev tap U'))),
        ('tap', cursor('tap', end=CENTRE), 'to (320, 240)'),
        ('tap', cursor('tap', start=points['tap'][0]), 'cursor ('),
        ('tap', unplayed('tap', 'missing'), 'not played'),
        ('tap', unplayed('tap', 'refused'), 'not played'),
        ('tap', unplayed('tap', 'twice'), 'not played'),
        ('drag', cursor('drag', end=CENTRE), 'to (320, 240)'),
        ('drag', cursor('drag', end=points['drag'][0]), 'cursor ('),
        ('drag', cursor('drag', start=points['drag'][1]), 'cursor ('),
        ('drag', unplayed('drag', 'refused'), 'not played'),
        ('drag', lines('reading', drop('HNT ev drag M'))),
        ('drag', lines('reading', shift('drag', -90))),
        ('unplug', actions(lambda a: [x for x in a if x['kind'] != 'unplug'])),
        ('unplug', lines('reading', drop('HNT waitctl unplug'))),
        ('unplug', debug('reading', lambda d: [x for x in d if 'node 4 surprise' not in x and 'node 4 remove' not in x])),
        ('replug', lines('reading', swap('waitctl replug present ok', 'waitctl replug present timeout'))),
        ('replug', debug('reading', lambda d: [x for x in d if 'node 5' not in x])),
        ('replug', lines('reading', swap('HNT ctl replug row 0 id=1 generation=1 kind=2 state=3',
                                         'HNT ctl replug row 0 id=1 generation=1 kind=2 state=1'))),
        ('unplug', debug('reading', lambda d: [x.replace('node 4 remove ->', 'node 4 noted ->') for x in d]), 'replug []'),
        ('function-driver', insert_debug('reading', 2, 'host: node 4 remove -> 0'), 'RDCTOUCH None'),
        ('replug', insert_debug('reading', 6, 'host: node 5 remove -> 0'), 'RDCTOUCH None'),
        ('replug', insert_debug('reading', 6, child.format(n=5, s='rdcother')), 'RDCOTHER'),
        ('replug', insert_debug('reading', 6, 'host: node 5 rdcother start device -> 0'), 'RDCTOUCH None'),
        ('tap-after-replug', lines('reading', shift('tap2', -70))),
        ('tap-after-replug', cursor('tap2', start=points['tap2'][0], end=points['tap2'][0]), 'cursor ('),
        ('tap-after-replug', unplayed('tap2', 'missing'), 'not played'),
        ('no-new-prompt', lines('reading', lambda ls: [x for y in ls for x in (
            [y, 'HNT dialog after Insert Disk'] if y.startswith('HNT dialogs after') else [y])])),
        ('reading-shutdown', field('reading', 'shutdown', {'outcome': 'exited', 'exit_code': 1})),
        ('reading-shutdown', lines('reading', drop('HNT poweroff ok'))),
    ]


def check_constants():
    probe = (HERE / 'hntprobe.c').read_text(encoding='ascii')
    ctl = (ROOT / 'src/include/rdchctl.h').read_text(encoding='ascii')
    stat = (ROOT / 'src/core/status/rdchstat.h').read_text(encoding='ascii')
    diag = (ROOT / 'src/include/rdchdiag.h').read_text(encoding='ascii')

    def define(text, name):
        m = re.search(r'#define\s+' + name + r'\s+\(1U?L? << (\d+)\)', text)
        if m:
            return 1 << int(m.group(1))
        m = re.search(r'#define\s+' + name + r'\s+\(?(0x[0-9a-fA-F]+|\d+)', text)
        return int(m.group(1), 0) if m else None
    say(define(probe, 'HNT_GET_VERSION') == define(ctl, 'RDCHCTL_GET_VERSION'), 'probe Get version code')
    say(define(probe, 'HNT_STATUS') == define(ctl, 'RDCHCTL_STATUS'), 'probe Status code')
    say(define(probe, 'HNT_STATUS_MAX') == define(stat, 'RDCH_ST_MAX_BLOCK'), 'probe Status buffer size')
    say(J.CAPS_NEEDED == define(ctl, 'RDCHCAP_VALID') | define(ctl, 'RDCHCAP_USB_TOUCH') |
        define(ctl, 'RDCHCAP_STATUS'), 'judge capability bits')
    say(J.DRIVER_TOUCH == define(diag, 'RDCH_DRV_TOUCH'), 'judge driver id')
    say(J.ST_WITHHELD == define(stat, 'RDCH_ST_F_WITHHELD') and J.KIND_SCREEN == define(stat, 'RDCH_ST_KIND_SCREEN'),
        'judge Status flag and kind')
    src = (ROOT / 'src/wdm/rdctouch.c').read_text(encoding='ascii')
    say('L"\\\\DosDevices\\\\RdcTouch"' in src and '"\\\\\\\\.\\\\RdcTouch"' in probe,
        'probe opens the link RDCTOUCH.SYS makes')


def check_scripts():
    bind = S.binding()
    for system in R.PROFILES:
        for order in R.HOST_ORDERS:
            texts = R.scripts(system, bind, order)
            try:
                counts = [R.check_script(t) for t in texts.values()]
                ok = all(counts)
            except ValueError as error:
                ok, counts = False, str(error)
            c = texts['CONTROL.TXT']
            ok = ok and (('nt4\\SETUP.EXE' in c) == (system == 'nt40')) and (('host register' in c) == (system != 'nt40'))
            ok = ok and (('Group "Pointer Port"' in c) == (order == 'rig-group'))
            ok = ok and ((' boot\r\n' in c) == (order != 'as-installed'))
            ok = ok and (('run START' in texts['READING.TXT']) == (order == 'as-installed'))
            ok = ok and all(f'regdword {J.TOUCH_KEY}\\Parameters {k} {v}' in c for k, v in bind['Parameters'].items())
            say(ok, f'{system} {order} scripts {counts}')
    bad = R.scripts('nt40', bind, 'rig-group')['READING.TXT'].replace('touch tap 30', 'touch swipe 30')
    try:
        R.check_script(bad)
        say(False, 'a touch with no host script is refused')
    except ValueError:
        say(True, 'a touch with no host script is refused')


def check_replug():
    args = R.device_args('mt2')
    say(args == {'driver': 'usb-mtouch', 'id': 'mt2', 'bus': 'hc.0', 'port': '1', 'mode': 0, 'maxc': 5, 'rate': 40,
                 'serial': 'HNT0001', 'trace': True}, 'the replug names the same device with typed properties')


def check_lines():
    start = 'HNT start drive=D: script=D:\\CONTROL.TXT'
    say(R.probe_lines(f'DSsDSs{start}\r\nHNT mark a\r\nHNT par') == [start, 'HNT mark a'],
        'mouse detection bytes before the first line, and an unfinished last line')
    say(R.probe_lines('') == R.probe_lines('DSs') == [] and R.probe_lines(f'x\r\nDSs{start}\r\n') == [],
        'only the first line may carry them')


def check_stage():
    say(set(R.ORDER_NOTES) == set(J.HOST_START), 'every host order has a note and an expected start')
    source = (HERE / 'stage.py').read_text(encoding='ascii')
    say(all(source.count(f"*J.KITS['{k}']") == 2 for k in J.KITS), 'the stage checks both kits against the released lists')
    bind = S.binding()
    ids = S.touch_ids()
    say(J.binding_problem(bind) == '' and S.IMAGE_PATH == J.IMAGE_PATH, 'the staged binding is the one the judge expects '
        f'({J.binding_digest(bind)})')
    earlier = dict(bind, HardwareIds=['USB\\VID_04F3&PID_2D4A'] + bind['HardwareIds'])
    say(J.binding_problem(earlier) and not J.binding_problem(earlier, J.binding_digest(earlier)),
        'an earlier binding passes only with its own digest')
    say(ids == ['USB\\VID_0430&PID_056A', J.DEVICE_ID], f'binding IDs: the hosted ones, then the test ID {ids}')
    p = bind['Parameters']
    say(p.get('TouchNative') == 0 and p.get('TouchHoldTime') == 900 and p.get('TouchXMax') == 0xffff and
        'TouchNativeAuto' not in p, f'{len(p)} Parameters from RDC_95Params')
    with tempfile.TemporaryDirectory() as tmp:
        kit = Path(tmp) / 'kit'
        (kit / 'a').mkdir(parents=True)
        (kit / 'a/x.sys').write_bytes(b'one')
        (kit / 'SHA256.TXT').write_bytes(f'{S.hashlib.sha256(b"one").hexdigest()}  a/x.sys\r\n'.encode('ascii'))
        pin = S.digest(kit / 'SHA256.TXT')
        say(S.verify_kit(kit, 'SHA256.TXT', pin, ('a/x.sys',)) == {'a/x.sys': S.hashlib.sha256(b'one').hexdigest()},
            'kit list read')
        for what, change in (('tampered file', lambda: (kit / 'a/x.sys').write_bytes(b'two')),
                             ('unlisted file', lambda: (kit / 'a/y.sys').write_bytes(b'y')),
                             ('needed file missing', None)):
            if change:
                change()
            try:
                S.verify_kit(kit, 'SHA256.TXT', pin, ('a/x.sys',) if change else ('a/z.sys',))
                say(False, f'kit check refuses a {what}')
            except ValueError:
                say(True, f'kit check refuses a {what}')
            (kit / 'a/x.sys').write_bytes(b'one')
            if (kit / 'a/y.sys').exists():
                (kit / 'a/y.sys').unlink()
        # A kit that agrees with its own list, which is not the released one.
        (kit / 'a/x.sys').write_bytes(b'two')
        (kit / 'SHA256.TXT').write_bytes(f'{S.hashlib.sha256(b"two").hexdigest()}  a/x.sys\r\n'.encode('ascii'))
        try:
            S.verify_kit(kit, 'SHA256.TXT', pin, ('a/x.sys',))
            say(False, 'kit check refuses another release')
        except ValueError:
            say(True, 'kit check refuses another release')


def main():
    base = good()
    results = J.judge(base, KITS)
    names = [n for n, _, _ in results]
    say(all(ok for _, ok, _ in results), 'the made-up passing run passes: ' +
        ', '.join(f'{n} ({d})' for n, ok, d in results if not ok))
    say(dict((n, ok) for n, ok, _ in J.judge(base))['kit-files'] is False, 'a list other than the released one is refused')
    for name, change, *detail in faults():
        if name not in names:
            say(False, f'planted fault names an unknown check {name}')
            continue
        got = {n: (ok, d) for n, ok, d in J.judge(change(copy.deepcopy(base)), KITS)}
        ok, text = got[name]
        say(not ok and all(d in text for d in detail), f'planted fault fails {name}' +
            (f' ({detail[0]})' if detail else '') + ('' if not ok else ': it passed') )
    planted = {row[0] for row in faults()}
    say(planted == set(names), f'every check has a planted fault (missing {sorted(set(names) - planted)})')
    check_constants()
    check_scripts()
    check_lines()
    check_replug()
    check_stage()
    print(f'test_judge: {len(FAILS)} failure(s)')
    return 1 if FAILS else 0


if __name__ == '__main__':
    sys.exit(main())
