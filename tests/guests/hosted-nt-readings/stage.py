# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage the hosted NT touch reading (README.md): a new folder with the rig,
its medium and inputs.json, every kit file checked against its kit's list."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import judge as J  # noqa: E402

ROOT = HERE.parents[2]
RIG_FILES = ('README.md', 'leg.ps1', 'run_legs.py', 'judge.py', 'test_judge.py', 'stage.py',
             'hntprobe.c', 'build-probe.cmd')
# What the leg runs from each kit; the whole kit folder is staged so each
# Setup finds what it expects beside it.
WINWDM_NEEDED = ('nt3-4/SETUP.EXE', 'nt3-4/nt4/SETUP.EXE', 'nt3-4/host/HOSTCTL.EXE',
                 'nt3-4/host/WDMHOST.SYS')
USB_NEEDED = ('tools/rdcuinst/RDCUINST.EXE', 'nt3-4/rdcuxhci.sys', 'nt3-4/rdcuxhcw.inf',
              'nt3-4/rdcuusbd.sys', 'USBDRV/hid/nt3-4/hidclass.sys',
              'USBDRV/hid/nt3-4/rdcuhdu.sys', 'USBDRV/hid/nt3-4/rdcuhdu.inf')
TOUCH_INF = ROOT / 'src/wdm/rdctoucw.inf'
TOUCH_IDS = ROOT / 'src/include/touch-ids.txt'
TEST_ID = 'USB\\VID_1209&PID_0005'
IMAGE_PATH = '\\SystemRoot\\System32\\drivers\\RDCTOUCH.SYS'


def digest(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def verify_kit(folder, listing, pin, needed):
    """The list is the released one, every file of the folder is listed with
    its digest, every listed file is there, and so are the files the leg
    runs. -> {name: sha256}."""
    if digest(folder / listing) != pin:
        raise ValueError(f'{folder / listing}: not the released list')
    rows = J.kit_rows((folder / listing).read_text(encoding='ascii'))
    found = {p.relative_to(folder).as_posix() for p in folder.rglob('*') if p.is_file()}
    found.discard(listing)
    if found != set(rows):
        raise ValueError(f'{folder}: unlisted {sorted(found - set(rows))}, '
                         f'missing {sorted(set(rows) - found)}')
    for name, expected in rows.items():
        actual = digest(folder / name)
        if actual != expected:
            raise ValueError(f'{folder / name}: sha256 {actual}, listed {expected}')
    for name in needed:
        if name not in rows:
            raise ValueError(f'{folder}: {name} not in the kit')
    return rows


def touch_ids(path=TOUCH_IDS):
    """The hosted IDs of touch-ids.txt (record 0030, section 3.3), in file order, then the rig's test ID."""
    sys.path.insert(0, str(ROOT / 'src/include'))
    import touch_ids as grammar
    entries = grammar.read(path)
    if TEST_ID not in [e.id for e in entries if e.test]:
        raise ValueError(f'{path}: {TEST_ID} is not a test-only ID')
    return [e.id for e in grammar.shipped(entries) if 'hosted' in e.tags] + [TEST_ID]


def inf_params(path=TOUCH_INF, section='RDC_95Params'):
    """{name: dword} of the section's 'HKR, Parameters, Name, 3, b0..b3' rows."""
    values, inside = {}, False
    for raw in path.read_text(encoding='ascii').splitlines():
        line = raw.split(';', 1)[0].strip()
        if line.startswith('['):
            inside = line == f'[{section}]'
            continue
        if not inside or not line:
            continue
        parts = [p.strip() for p in line.split(',')]
        if parts[:2] != ['HKR', 'Parameters'] or parts[3] != '3' or len(parts) != 8:
            raise ValueError(f'{path}: unexpected {section} row: {raw!r}')
        values[parts[2]] = int.from_bytes(bytes(int(b, 16) for b in parts[4:]), 'little')
    if 'TouchNative' not in values or values['TouchNative'] != 0:
        raise ValueError(f'{path}: {section} must carry TouchNative 0 (translate)')
    return values


def binding():
    """The RDCTOUCH binding WinHID Setup writes, with the rig's test ID."""
    return {'ImagePath': IMAGE_PATH, 'HardwareIds': touch_ids(), 'Start': 3,
            'Parameters': inf_params()}


def check_legacy_image(path):
    data = path.read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    if data[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', data, pe + 4)[0] != 0x14c:
        raise ValueError(f'{path}: not an x86 PE image')
    opt = pe + 24
    section, file_align = struct.unpack_from('<II', data, opt + 32)
    subsystem = struct.unpack_from('<H', data, opt + 68)[0]
    if section != file_align or subsystem != 1:
        raise ValueError(f'{path}: not the x86-legacy native image')


def git(*args):
    return subprocess.run(['git', '-C', str(ROOT), *args], check=True, capture_output=True,
                          text=True).stdout.strip()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('out', type=Path, help='a new stage folder')
    ap.add_argument('--winwdm', type=Path, required=True, help='rdc-winwdm 1.6 release folder')
    ap.add_argument('--usb', type=Path, required=True, help='rdc-usb-windows 0.2.0.0 release folder')
    ap.add_argument('--touch', type=Path, required=True, help='x86-legacy rdctouch.sys')
    ap.add_argument('--touch-source', required=True,
                    help='how the image was made (recorded in inputs.json)')
    ap.add_argument('--probe', type=Path, required=True, help='HNTPROBE.EXE built by build-probe.cmd')
    a = ap.parse_args(argv)
    out = a.out.resolve()
    if out.exists():
        raise SystemExit(f'{out} exists: stage into a new folder')
    wwdm = verify_kit(a.winwdm, *J.KITS['WWDM'], WINWDM_NEEDED)
    usb = verify_kit(a.usb, *J.KITS['USB'], USB_NEEDED)
    check_legacy_image(a.touch)
    checker = subprocess.run([sys.executable, '-B', str(ROOT / 'src/win32/check-imports.py'), '--nt31',
                              str(a.probe)], capture_output=True, text=True)
    if checker.returncode:
        raise SystemExit('HNTPROBE.EXE fails the NT 3.1 import check:\n' + checker.stdout + checker.stderr)
    bind = binding()
    medium = out / 'medium'
    shutil.copytree(a.winwdm, medium / 'WWDM')
    shutil.copytree(a.usb, medium / 'USB')
    (medium / 'TOUCH').mkdir()
    shutil.copyfile(a.touch, medium / 'TOUCH/RDCTOUCH.SYS')
    shutil.copyfile(a.probe, medium / 'HNTPROBE.EXE')
    for name in RIG_FILES:
        shutil.copyfile(HERE / name, out / name)
    (out / 'binding.json').write_text(json.dumps(bind, indent=1) + '\n', encoding='ascii')
    (out / 'probe-imports.txt').write_text(checker.stdout, encoding='ascii')
    # Re-read what was copied: the medium is what the leg checks again.
    verify_kit(medium / 'WWDM', *J.KITS['WWDM'], WINWDM_NEEDED)
    verify_kit(medium / 'USB', *J.KITS['USB'], USB_NEEDED)
    status = git('status', '--porcelain', '--', 'src/wdm', 'src/include', 'src/core')
    files = {p.relative_to(out).as_posix(): digest(p) for p in sorted(out.rglob('*')) if p.is_file()}
    inputs = {
        'commit': git('rev-parse', 'HEAD'),
        'driver_sources_clean': not status,
        'touch_source': a.touch_source,
        'touch_sha256': digest(a.touch),
        'probe_sha256': digest(a.probe),
        'winwdm_files': len(wwdm),
        'usb_files': len(usb),
        'files': files,
    }
    (out / 'inputs.json').write_text(json.dumps(inputs, indent=1) + '\n', encoding='ascii')
    print(f'staged {out}: {len(files)} files, winwdm {len(wwdm)} and usb {len(usb)} kit files verified')
    print(f'RDCTOUCH.SYS {inputs["touch_sha256"]} ({a.touch_source}); sources clean: {not status}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
