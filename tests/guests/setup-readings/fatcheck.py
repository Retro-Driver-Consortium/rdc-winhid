# SPDX-License-Identifier: GPL-2.0-or-later
"""A FAT12, FAT16 or FAT32 volume read on its own, not through the library the rig
writes with: every chain must end, be as long as its file, share no cluster
and leave none behind, and both copies of the table must agree."""
import struct


class Volume:
    def __init__(self, image, offset):
        self.disk = image
        image.seek(offset)
        boot = image.read(512)
        (self.sector, self.per, reserved, copies, self.roots, small, _, self.fatlen) = struct.unpack_from("<HBHBHHBH", boot, 11)
        total = small or struct.unpack_from("<I", boot, 32)[0]
        wide = not self.fatlen              # FAT32
        if wide:
            self.fatlen = struct.unpack_from("<I", boot, 36)[0]
        if not self.fatlen or not self.per or self.sector != 512:
            raise ValueError("not a FAT volume")
        self.end = 0x0FFFFFF8 if wide else 0xFFF8
        self.first = struct.unpack_from("<I", boot, 44)[0] if wide else None
        self.root = offset + 512 * (reserved + copies * self.fatlen)
        self.data = self.root + 32 * self.roots
        self.count = (total - (self.data - offset) // 512) // self.per
        image.seek(offset + 512 * reserved)
        tables = [image.read(512 * self.fatlen) for _ in range(copies)]
        # The sectors of the table whose copies differ, each with its copies.
        rows = ((n, *(t[512 * n:512 * n + 512] for t in tables)) for n in range(self.fatlen))
        self.torn = {row for row in rows if len(set(row[1:])) > 1}
        if wide:
            self.fat = [v & 0x0FFFFFFF for v in struct.unpack_from(f"<{self.count + 2}I", tables[0])]
        elif self.count < 4085:
            t, self.fat = tables[0], []
            for n in range(self.count + 2):
                pair = struct.unpack_from("<H", t, n * 3 // 2)[0]
                value = pair >> 4 if n & 1 else pair & 0xFFF
                self.fat.append(value | 0xF000 if value >= 0xFF0 else value)
        else:
            self.fat = list(struct.unpack_from(f"<{self.count + 2}H", tables[0]))
        self.size = 512 * self.per

    def cluster(self, number):
        self.disk.seek(self.data + (number - 2) * self.size)
        return self.disk.read(self.size)

    def chain(self, start):
        """The clusters from start, and what is wrong with them or None."""
        found, seen = [], set()
        if start >= self.end:
            return found, "starts at an end mark"
        while start < self.end:
            if start == 0:
                return found, "runs into a free cluster"
            if not 2 <= start < self.count + 2:
                return found, f"leaves the volume at {start:#x}"
            if start in seen:
                return found, "goes round"
            seen.add(start)
            found.append(start)
            start = self.fat[start]
        return found, None


def problems(image, offset):
    """What is wrong with the volume at offset, as a list of lines."""
    wrong, lost, torn = examine(image, offset)
    return (["the copies of the table differ"] if torn else []) + wrong + (
        [f"{len(lost)} clusters belong to no file"] if lost else [])


def loose_ends(volume, lost):
    """What is wrong with the chains among the clusters of no file: each must
    end, stay among them and share nothing."""
    wrong, targets = [], [volume.fat[n] for n in lost if volume.fat[n] < volume.end]
    if len(targets) != len(set(targets)) or not set(targets) <= lost:
        wrong.append("a chain of no file leaves its clusters or shares one")
    # Without shared clusters, one that no chain's start reaches is in a ring.
    reached = set()
    for start in lost - set(targets):
        reached.update(volume.chain(start)[0])
    if not wrong and reached != lost:
        wrong.append("a chain of no file runs in a ring")
    return wrong


def examine(image, offset):
    """What is wrong but for what a power cut can leave, and that: the set of
    clusters of no file and of the table's sectors whose copies differ."""
    volume = Volume(image, offset)
    wrong, owner = [], {}
    if volume.first is None:
        image.seek(volume.root)
        todo = [("", image.read(32 * volume.roots))]
    else:
        clusters, fault = volume.chain(volume.first)
        if fault:
            return wrong + [f"the root folder: {fault}"], set(), volume.torn
        owner.update((number, "the root folder") for number in clusters)
        todo = [("", b"".join(volume.cluster(c) for c in clusters))]
    while todo:
        folder, entries = todo.pop()
        for at in range(0, len(entries), 32):
            entry = entries[at:at + 32]
            if entry[0] == 0:
                break
            if entry[0] == 0xE5 or entry[11] & 8 or entry[:1] == b".":
                continue
            stem, tail = entry[:8].decode("cp437").rstrip(), entry[8:11].decode("cp437").rstrip()
            name = f"{folder}/{stem}{'.' + tail if tail else ''}"
            start, size = struct.unpack_from("<HI", entry, 26)
            if volume.first is not None:
                start |= struct.unpack_from("<H", entry, 20)[0] << 16
            is_folder = bool(entry[11] & 16)
            clusters, fault = volume.chain(start) if start or is_folder else ([], None)
            if fault:
                wrong.append(f"{name}: {fault} after {len(clusters)} clusters")
            elif not is_folder and len(clusters) != (size + volume.size - 1) // volume.size:
                wrong.append(f"{name}: {size} bytes in {len(clusters)} clusters")
            taken = next((number for number in clusters if number in owner), None)
            if taken is not None:
                wrong.append(f"{name} and {owner[taken]} share cluster {taken}")
            for number in clusters:
                owner.setdefault(number, name)
            if is_folder and not fault and taken is None:
                todo.append((name, b"".join(volume.cluster(c) for c in clusters)))
    lost = {n for n in range(2, volume.count + 2) if volume.fat[n] and volume.fat[n] != volume.end - 1 and n not in owner}
    return wrong + loose_ends(volume, lost), lost, volume.torn
