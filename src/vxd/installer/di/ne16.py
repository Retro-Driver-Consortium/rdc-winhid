# SPDX-License-Identifier: GPL-2.0-or-later
"""The imports and exports of a 16-bit Windows (NE) image.

The format as Microsoft's "Executable-File Header Format" describes the
segmented (new) executable, read as rdc-usb-windows reads it (its
scripts/gap/ne.py for the exports, the NE reader of its
scripts/check-imports.ps1 for the imports), whose approach this ports:

- The NE header's offset is at 0x3C of the MS-DOS header. In the NE header:
  the entry table's offset (0x04, from the header) and length (0x06), the
  segment count (0x1C), the module-reference count (0x1E), the segment
  table (0x22), the resident-name table (0x26), the module-reference table
  (0x28) and the imported-names table (0x2A), all from the header; the
  nonresident-name table's length (0x20) and offset (0x2C, from the start
  of the file); the alignment shift (0x32).
- Exports: each ordinal the entry table defines (bundles of a count byte,
  0 ending the table, and an indicator byte: 0 an unused run of count
  ordinals, 0xFF movable entries of six bytes, any other value fixed
  entries of three bytes; ordinals count from 1), with the name a name
  table gives it (length byte, characters, ordinal word; the first entry
  of each table is the module's name or its description).
- Imports: a 16-bit image has no import table. Each import is a relocation
  record of a segment whose flags carry 0x0100, of target type 1 (a module
  index and an ordinal) or 2 (a module index and an offset into the
  imported-names table); the module index is 1-based into the
  module-reference table, whose entries are offsets into the
  imported-names table of length-prefixed names. Types 0 (internal) and 3
  (an operating-system fixup) import nothing.

Every read is held to the file's bounds and to what the format defines; a
read past them, a name that is not printable or a record of a kind the
format does not define raises NeError, so a failed read is never taken for
an absence.
"""

import struct


class NeError(Exception):
    pass


class Ne:
    def __init__(self, path):
        with open(path, 'rb') as f:
            self.b = f.read()
        if self.b[:2] != b'MZ':
            raise NeError('no MZ header')
        self.ne = self.u32(0x3C)
        if self.b[self.ne:self.ne + 2] != b'NE':
            raise NeError('no NE header at 0x%X' % self.ne)
        self.need(self.ne, 0x40)

    def need(self, off, n):
        if off < 0 or off + n > len(self.b):
            raise NeError('read past the end of the file at 0x%X' % off)

    def u8(self, off):
        self.need(off, 1)
        return self.b[off]

    def u16(self, off):
        self.need(off, 2)
        return struct.unpack_from('<H', self.b, off)[0]

    def u32(self, off):
        self.need(off, 4)
        return struct.unpack_from('<I', self.b, off)[0]

    def names(self, off, end=None):
        """A name table: [(name, ordinal)], its first entry first. The
        first entry (the module name or a description, which may hold
        spaces) may be any printable ASCII; a later name has no space."""
        out = []
        p = off
        while True:
            if end is not None and p >= end:
                raise NeError('a name table at 0x%X has no end within its '
                              'length' % off)
            n = self.u8(p)
            if n == 0:
                return out
            self.need(p + 1, n + 2)
            raw = self.b[p + 1:p + 1 + n]
            low = 0x20 if not out else 0x21
            if any(c < low or c > 0x7E for c in raw):
                raise NeError('a name at 0x%X is not printable' % p)
            out.append((raw.decode('ascii'), self.u16(p + 1 + n)))
            p += 1 + n + 2

    def ordinals(self):
        off = self.ne + self.u16(self.ne + 0x04)
        length = self.u16(self.ne + 0x06)
        self.need(off, length)
        end = off + length
        p = off
        ordinal = 1
        got = set()
        while p < end:
            count = self.u8(p)
            if count == 0:
                break
            ind = self.u8(p + 1)
            p += 2
            if ind == 0:
                ordinal += count
                continue
            size = 6 if ind == 0xFF else 3
            if p + count * size > end:
                raise NeError('an entry bundle runs past the entry table')
            for _ in range(count):
                got.add(ordinal)
                ordinal += 1
            p += count * size
        return got

    def exports(self):
        """(module, {ordinal: name}), '' for an ordinal with no name."""
        res = self.names(self.ne + self.u16(self.ne + 0x26))
        if not res:
            raise NeError('no module name in the resident-name table')
        module = res[0][0]
        nres_off = self.u32(self.ne + 0x2C)
        nres_len = self.u16(self.ne + 0x20)
        nres = self.names(nres_off, nres_off + nres_len) if nres_len else []
        defined = self.ordinals()
        table = dict((o, '') for o in defined)
        for name, o in res[1:] + nres[1:]:
            if o not in defined:
                raise NeError('%s names ordinal %d, which the entry table '
                              'does not define' % (name, o))
            if table[o] and table[o] != name:
                raise NeError('ordinal %d has two names, %s and %s'
                              % (o, table[o], name))
            table[o] = name
        return module, table

    def imports(self):
        """Every import a relocation record makes, "module!#n" or
        "module!NAME", the module in lower case, in file order (with
        repeats)."""
        ne = self.ne
        seg_count = self.u16(ne + 0x1C)
        mod_count = self.u16(ne + 0x1E)
        seg_tab = ne + self.u16(ne + 0x22)
        mod_tab = ne + self.u16(ne + 0x28)
        imp_tab = ne + self.u16(ne + 0x2A)
        shift = self.u16(ne + 0x32)
        if shift > 16:
            raise NeError('an alignment shift of %d' % shift)
        if seg_count == 0:
            raise NeError('no segment')
        self.need(seg_tab, 8 * seg_count)
        self.need(mod_tab, 2 * mod_count)

        def name_at(off, what):
            p = imp_tab + off
            n = self.u8(p)
            self.need(p + 1, n)
            raw = self.b[p + 1:p + 1 + n]
            if n == 0 or any(c < 0x21 or c > 0x7E for c in raw):
                raise NeError('%s at imported-names offset %d is not a '
                              'printable name' % (what, off))
            return raw.decode('ascii')

        modules = [name_at(self.u16(mod_tab + 2 * m),
                           "module %d's name" % (m + 1)).lower()
                   for m in range(mod_count)]
        out = []
        for s in range(seg_count):
            e = seg_tab + 8 * s
            sector = self.u16(e)
            length = self.u16(e + 2) or 0x10000
            flags = self.u16(e + 4)
            if not flags & 0x0100:
                continue
            if sector == 0:
                raise NeError('segment %d has relocations but no data in '
                              'the file' % (s + 1))
            relocs = (sector << shift) + length
            count = self.u16(relocs)
            self.need(relocs + 2, 8 * count)
            for r in range(count):
                p = relocs + 2 + 8 * r
                src = self.u8(p)
                tflags = self.u8(p + 1)
                if src not in (0, 2, 3, 5, 11, 12, 13):
                    raise NeError("segment %d's record %d has source type "
                                  "0x%02X" % (s + 1, r + 1, src))
                if tflags & 0xF8:
                    raise NeError("segment %d's record %d sets target flags "
                                  "0x%02X" % (s + 1, r + 1, tflags))
                kind = tflags & 3
                if kind in (1, 2):
                    mi = self.u16(p + 4)
                    if mi < 1 or mi > mod_count:
                        raise NeError("segment %d's record %d names module "
                                      "%d of %d" % (s + 1, r + 1, mi,
                                                    mod_count))
                    arg = self.u16(p + 6)
                    if kind == 1:
                        out.append('%s!#%d' % (modules[mi - 1], arg))
                    else:
                        out.append('%s!%s' % (modules[mi - 1],
                                              name_at(arg, 'an import')))
        return out
