# SPDX-License-Identifier: GPL-2.0-or-later
"""Setup's files as a power cut left them on the guest's disk, read from the
image before Windows starts on it again and finishes or repairs anything."""
import struct
import subprocess

from fatcheck import Volume

FOLDERS = ('WINDOWS', 'WINDOWS/SYSTEM', 'RDCHID')


def names(volume, start):
    """The entries of the folder that starts at cluster start (None: the root)."""
    if start is None:
        volume.disk.seek(volume.root)
        rows = volume.disk.read(32 * volume.roots)
    else:
        rows = b''.join(volume.cluster(c) for c in volume.chain(start)[0])
    found = {}
    for at in range(0, len(rows), 32):
        row = rows[at:at + 32]
        if row[0] == 0:
            break
        if row[0] == 0xE5 or row[11] & 8 or row[:1] == b'.':
            continue
        stem, tail = (part.decode('cp437').rstrip() for part in (row[:8], row[8:11]))
        first, size = struct.unpack_from('<HI', row, 26)
        if volume.first is not None:
            first |= struct.unpack_from('<H', row, 20)[0] << 16
        found[stem + ('.' + tail if tail else '')] = first, size, bool(row[11] & 16)
    return found


def compare(data, want):
    """Where data differs from the file it should be, in sectors."""
    if data == want:
        return 'whole'
    rows = [n for n in range(0, max(len(data), len(want)), 512) if data[n:n + 512] != want[n:n + 512]]
    zero = sum(not any(data[n:n + 512]) for n in rows)
    return (f'{len(data)} of {len(want)} bytes, {len(rows)} sectors differ, {zero} of them zero, '
            f'from {rows[0]:#x} to {rows[-1]:#x}')


def read_cut(image, kits, save):
    """What is there of Setup's files, as lines. image: a raw disk open for
    reading; kits: name to {file name: bytes}; save: folder for the files."""
    image.seek(0)
    table = image.read(512)
    offset = 512 * struct.unpack_from('<I', table, 446 + 8)[0]
    volume = Volume(image, offset)
    lines = [f'{len(volume.torn)} sectors of the two tables differ'] if volume.torn else []
    for folder in FOLDERS:
        start = volume.first
        for part in folder.split('/'):
            row = names(volume, start).get(part)
            if not row or not row[2]:
                break
            start = row[0]
        else:
            for name, (first, size, is_folder) in sorted(names(volume, start).items()):
                if is_folder or not (name.startswith('RDC') or name.startswith('WININIT') or
                                     name in ('SYSTEM.INI', 'SYSTEM.DAT', 'USER.DAT')):
                    continue
                clusters, fault = volume.chain(first) if first else ([], None)
                data = b''.join(volume.cluster(c) for c in clusters)[:size]
                save.mkdir(parents=True, exist_ok=True)
                (save / f'{folder.replace("/", "_")}_{name}').write_bytes(data)
                state = [f'{size} bytes, date {stamp(volume, start, name)}', fault or f'{len(clusters)} clusters from {first}']
                if len(clusters) * volume.size < size:
                    state.append(f'too few clusters ({len(clusters)})')
                for kit, files in kits.items():
                    want = files.get(next((f for f in files if f[:7] == name[:7] and
                                           name.partition('.')[2] in (f.partition('.')[2], '~' + f.partition('.')[2][:2])), None))
                    if want is not None:
                        state.append(f'{kit}: {compare(data, want)}')
                if data and not data.strip():
                    state.append('only blanks')
                lines.append(f'{folder}/{name}: ' + '; '.join(state))
    return lines


def stamp(volume, start, name):
    """The entry's date and time words, to tell a new entry from the old one."""
    rows = b''.join(volume.cluster(c) for c in volume.chain(start)[0]) if start is not None else b''
    stem, _, tail = name.partition('.')
    at = rows.find(stem.ljust(8).encode('cp437') + tail.ljust(3).encode('cp437'))
    return '%04x %04x' % struct.unpack_from('<HH', rows, at + 22)[::-1] if at >= 0 else 'none'


def convert(qemu_img, disk, raw):
    subprocess.run([qemu_img, 'convert', '-O', 'raw', disk, str(raw)], check=True, capture_output=True)
