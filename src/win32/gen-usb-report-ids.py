# SPDX-License-Identifier: GPL-2.0-or-later
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'include'))
import touch_ids  # noqa: E402  (record 0030 sections 3.2 to 3.4: the one id grammar)

MODEL = re.compile(r'USB\\VID_([0-9A-F]{4})&PID_([0-9A-F]{4})', re.I)


def add_model(ids, model, path):
    match = MODEL.fullmatch(model)
    if not match:
        raise SystemExit(f'Invalid USB model ID in {path.name}')
    ids.add(tuple(int(field, 16) for field in match.groups()))


def read_lines(path):
    if not path.is_file():
        raise SystemExit(f'Missing USB model list: {path.name}')
    return path.read_text(encoding='ascii').splitlines()


def main():
    src = Path(__file__).resolve().parent.parent
    ids = set()
    path = src / 'include' / 'touch-ids.txt'
    try:
        entries = touch_ids.read(path)
    except (OSError, ValueError) as error:
        raise SystemExit(f'{path.name}: {error}') from None
    # The report lists devices by VID and PID; revisions and functions of one model are one row.
    ids.update((entry.vid, entry.pid) for entry in touch_ids.shipped(entries))

    for name in ('rdcupad2.inf', 'rdcupad9.inf', 'rdcupadx.inf'):
        path = src / 'wdm' / 'pad' / name
        models = set()
        for line in read_lines(path):
            fields = line.partition(';')[0].split(',')
            for field in fields[1:]:
                model = field.strip()
                # The compatible-only id of rdcupadx.inf is no device's.
                if model.upper().startswith('USB\\') and model.upper() != 'USB\\RDCUPAD_360':
                    add_model(models, model, path)
        if not models:
            raise SystemExit(f'Empty USB model list: {path.name}')
        ids.update(models)

    output = Path(sys.argv[1])
    output.write_bytes(''.join(f'        {{0x{vid:04X}, 0x{pid:04X}}},\r\n'
                               for vid, pid in sorted(ids)).encode('ascii'))


if __name__ == '__main__':
    main()
