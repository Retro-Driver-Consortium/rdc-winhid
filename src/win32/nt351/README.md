<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Windows NT 3.51 exports

These lists record the named exports of retail Windows NT 3.51 x86 DLLs
for the RDCHCF32 import check. The input files were extracted offline
from WINNT35/system32 in the NT 3.51 guest base image (nt351-base.img).
The read-only copies were SHA-256 checked against the extraction
inventory. pefile, run with Python in isolated mode, read the PE export
directories and fixed file versions. The lists contain one name per
line in ASCII sort order and omit ordinal-only exports.

| File | File version | SHA-256 |
| --- | --- | --- |
| kernel32.dll | 3.51.1048.1 | `78c9331410cdbfa3ecc9fae20a89f919580824a218bb4c05b734b53192f9f21e` |
| user32.dll | 3.51.1039.1 | `a99c97503b767c00515caa975adaceeb2466014b969252c23e485786745c1848` |
| gdi32.dll | 3.51.1037.1 | `8f04b7f6fc29ce5410f658d7327130f13c071c2447d26b8927e750decfc2e801` |
| advapi32.dll | 3.51.1016.1 | `691d044ad2a155c61b68340ca5c6564543d03e1b7e5bd80f6dccb5eaccfff143` |
| comdlg32.dll | 3.51.1016.1 | `a2e5a768728a688742ff25a286b4bd8975a3c4d2b9e7fc3dfa8b88332dc01230` |
