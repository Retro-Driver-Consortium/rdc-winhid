# SPDX-License-Identifier: GPL-2.0-or-later
"""Supply unimplemented entry points so every fixture runs before the code."""
import re
from pathlib import Path

base = Path(__file__).resolve().parents[1]
names = """cf_bytes cf_text cf_number cf_hex cf_dump cf_report cf_redirected
cf_reg_number cf_hardware_key_matches cf_version cf_log_level cf_log cf_refusal cf_refusal_summary cf_reason cf_snapshot
cf_snapshot_base cf_snapshot_name cf_snapshot_settings_name cf_snapshot_set_available
cf_class_guid_reference cf_secret cf_setting_value_name cf_private_text cf_private_version_text cf_private_setup_text cf_crc_update cf_zip""".split()
stubs = []
for header in ('report', 'privacy', 'zip'):
    source = (base / (header + '.h')).read_text(encoding='ascii')
    for result, name, args in re.findall(
        r'^(void |int |rdch_u32 |const char \*)(cf_\w+)\(([^;]*)\);', source, re.M
    ):
        result = result.strip()
        if name not in names:
            continue
        params = []
        for i, arg in enumerate(args.split(',')):
            # Only writer declarations with named parameters need the name removed.
            arg = re.sub(r'([* ])(current|driver|function|index|month|day|hour|minute|'
                         r'raw|valid_handle|file_type|dos_time)$', r'\1', arg.strip())
            params.append(f'{arg} a{i}')
        body = ' '.join(f'(void)a{i};' for i in range(len(params)))
        if result != 'void':
            # Make the missing implementation fail even for negative cases
            # where practical. The paired positive cases cover the zero stubs.
            body += ' return 0;'
        stubs.append(f'{result} {name}({", ".join(params)}) {{ {body} }}')
Path('baseline.c').write_text(
    '#include "report.h"\n#include "privacy.h"\n#include "zip.h"\n' + '\n'.join(stubs) + chr(10),
    encoding='ascii',
)
