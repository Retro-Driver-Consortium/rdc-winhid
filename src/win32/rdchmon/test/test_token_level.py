# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise RDCHMON's pipe token query with Watcom short enums."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'test'))
import guard    # noqa: E402  keeps the program away from this PC


HARNESS = r"""
#include <stdio.h>
#include <windows.h>

typedef char watcom_short_enums_required[
    sizeof(SECURITY_IMPERSONATION_LEVEL) < sizeof(DWORD) ? 1 : -1];

static unsigned membership_calls, reversions;
static DWORD query_bytes, impersonation_level = SecurityIdentification;
static int local_admin = 1, local_interactive = 1, remote_client;
static DWORD client_session;
static PSID network_sid = (PSID)1, interactive = (PSID)2, admins = (PSID)3;

static DWORD mon_pipe_console(void) { return 0; }
static BOOL mock_impersonate(HANDLE pipe) { return pipe != NULL; }
static BOOL mock_open(HANDLE thread, DWORD access, BOOL as_self, HANDLE *token)
{
    (void)thread;
    if (access != TOKEN_QUERY || !as_self) return FALSE;
    *token = (HANDLE)1;
    return TRUE;
}

static BOOL mock_token(HANDLE token, TOKEN_INFORMATION_CLASS kind,
                       void *value, DWORD bytes, DWORD *required)
{
    DWORD result;
    if (token != (HANDLE)1) return FALSE;
    *required = sizeof(DWORD);
    if (kind == TokenImpersonationLevel) {
        query_bytes = bytes;
        result = impersonation_level;
    } else if ((int)kind == 12) { /* TokenSessionId in the NT headers. */
        result = client_session;
    } else return FALSE;
    if (bytes < *required) return FALSE;
    *(DWORD *)value = result;
    return TRUE;
}

static BOOL member(HANDLE token, PSID sid, BOOL *yes)
{
    if (token != (HANDLE)1) return FALSE;
    ++membership_calls;
    *yes = sid == network_sid ? remote_client :
           sid == interactive ? local_interactive : local_admin;
    return TRUE;
}

static BOOL mock_close(HANDLE token) { return token == (HANDLE)1; }
static BOOL mock_revert(void) { ++reversions; return TRUE; }
static int rdch_pipe_activity(int known, DWORD client, DWORD active)
{ return known && client == active; }
static int rdch_pipe_authority(int known, DWORD client, DWORD active, int admin)
{ return admin && rdch_pipe_activity(known, client, active); }

#define ImpersonateNamedPipeClient mock_impersonate
#define OpenThreadToken mock_open
#define GetTokenInformation mock_token
#define CloseHandle mock_close
#define RevertToSelf mock_revert

FACTS_FUNCTION

static int expect(const char *label, int expected_activity, int expected_authority,
                  int expected_cross_session, unsigned calls)
{
    int activity, authorized, cross_session;
    membership_calls = 0;
    query_bytes = 0;
    reversions = 0;
    facts((HANDLE)1, &activity, &authorized, &cross_session);
    if (activity == expected_activity && authorized == expected_authority &&
        cross_session == expected_cross_session && membership_calls == calls &&
        reversions == 1 && query_bytes == sizeof(DWORD))
        return 1;
    printf("FAIL %s: enum=%u query=%lu activity=%d authorized=%d cross=%d membership=%u revert=%u\n",
           label, (unsigned)sizeof(SECURITY_IMPERSONATION_LEVEL), query_bytes,
           activity, authorized, cross_session, membership_calls, reversions);
    return 0;
}

int main(void)
{
    if (!expect("identification-level console administrator", 1, 1, 0, 3)) return 1;
    local_admin = 0;
    if (!expect("interactive non-administrator", 1, 0, 0, 3)) return 1;
    local_admin = 1;
    remote_client = 1;
    if (!expect("network client", 0, 0, 0, 2)) return 1;
    remote_client = 0;
    local_interactive = 0;
    if (!expect("non-interactive administrator", 0, 0, 0, 3)) return 1;
    local_interactive = 1;
    client_session = 1;
    if (!expect("non-console administrator", 0, 0, 1, 3)) return 1;
    client_session = 0;
    impersonation_level = SecurityAnonymous;
    if (!expect("anonymous client", 0, 0, 0, 0)) return 1;
    printf("PASS pipe facts: enum=%u TokenImpersonationLevel buffer=%lu\n",
           (unsigned)sizeof(SECURITY_IMPERSONATION_LEVEL), query_bytes);
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--watcom', type=Path, required=True)
    parser.add_argument('--temp-root', type=Path, required=True)
    parser.add_argument('--source', type=Path,
                        default=Path(__file__).resolve().parents[1] / 'monpipe.c')
    args = parser.parse_args()
    source = args.source.read_text(encoding='ascii')
    facts = re.search(r'^static void facts\(.*?^\}', source, re.M | re.S)
    if facts is None:
        parser.error(f"could not find facts() in {args.source}")

    watcom = args.watcom.resolve()
    compiler = watcom / 'binnt64/wcl386.exe'
    if not compiler.is_file():
        compiler = watcom / 'binnt/wcl386.exe'
    with TemporaryDirectory(prefix='token-level-', dir=args.temp_root.resolve()) as folder:
        work = Path(folder)
        env = dict(os.environ, WATCOM=str(watcom),
                   INCLUDE=os.pathsep.join(str(watcom / p) for p in ('h/nt', 'h')),
                   TEMP=folder, TMP=folder, TMPDIR=folder)
        env['PATH'] = str(compiler.parent) + os.pathsep + env['PATH']
        harness = HARNESS.replace('FACTS_FUNCTION', facts.group())
        (work / 'fixture.c').write_text(harness, encoding='ascii')
        subprocess.run([str(compiler), '-q', '-bt=nt', '-ecc', '-wx', '-we',
                        '-fe=fixture.exe', 'fixture.c', str(guard.build(watcom, work)), 'kernel32.lib'],
                       cwd=work, env=env, check=True)
        guard.check(work / 'fixture.exe')
        return subprocess.run([str(work / 'fixture.exe')], cwd=work, env=env).returncode


if __name__ == '__main__':
    raise SystemExit(main())
