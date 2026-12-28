# SPDX-License-Identifier: GPL-2.0-or-later
import struct
import sys
from zlib import crc32
from zipfile import ZIP_STORED, ZipFile

with ZipFile(sys.argv[1]) as archive:
    assert archive.namelist() == ['REPORT.TXT', 'EMPTY.TXT']
    assert all(info.compress_type == ZIP_STORED for info in archive.infolist())
    assert archive.read('REPORT.TXT') == b'123456789'
    assert archive.read('EMPTY.TXT') == b''
    assert archive.testzip() is None
print('ZIP interoperability: 5 passed')

# Walk the stored members using only local headers, as a streaming reader does.
expected = [('REPORT.TXT', b'123456789'), ('EMPTY.TXT', b'')]
with open(sys.argv[1], 'rb') as archive:
    for name, data in expected:
        signature, _, flags, method, _, crc, stored, size, name_len, extra_len = (
            struct.unpack('<IHHHIIIIHH', archive.read(30))
        )
        assert signature == 0x04034b50, 'missing local header'
        assert not flags & 8, 'stored member uses a data descriptor'
        assert method == ZIP_STORED and stored == size == len(data)
        assert crc == crc32(data)
        assert archive.read(name_len).decode('ascii') == name
        archive.read(extra_len)
        assert archive.read(stored) == data
    assert archive.read(4) == b'PK\x01\x02', 'extra bytes after stored members'
print('ZIP streaming: 2 members passed')
