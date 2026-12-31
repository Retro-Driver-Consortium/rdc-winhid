/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WINVER 0x0500
#define _WIN32_WINNT 0x0500
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "../monserial.h"

static DWORD mutex_error;

static DWORD denied_mutex(const char *name, HANDLE *claim)
{
    (void)name;
    *claim = NULL;
    return mutex_error;
}

static DWORD clock_ahead;               /* time a stall took inside a poll */
static DWORD fixture_ticks(void) { return GetTickCount() + clock_ahead; }

#define mon_mutex_claim denied_mutex
#define GetTickCount fixture_ticks

/* The serial store as monserial.c reads it: a setting and one binding's fit.
 * With neither set, every key is absent. */
static const char *fake_setting, *fake_binding;
static BYTE fake_fit[64 + 32];
static DWORD fake_size;

static LONG WINAPI fake_open(HKEY parent, LPCSTR sub, DWORD options, REGSAM access, PHKEY key)
{
    (void)options; (void)access;
    if (parent == (HKEY)2 && fake_binding && !strcmp(sub, fake_binding)) *key = (HKEY)3;
    else if (strstr(sub, "Calibration") && fake_binding) *key = (HKEY)2;
    else if (!strstr(sub, "Calibration") && fake_setting) *key = (HKEY)1;
    else return ERROR_FILE_NOT_FOUND;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_enum(HKEY key, DWORD at, LPSTR name, LPDWORD size, LPDWORD reserved,
                             LPSTR cls, LPDWORD cls_size, PFILETIME written)
{
    (void)key; (void)reserved; (void)cls; (void)cls_size; (void)written;
    if (at) return ERROR_NO_MORE_ITEMS;
    strcpy(name, fake_binding);
    *size = (DWORD)strlen(name);
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_query(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type,
                              LPBYTE out, LPDWORD size)
{
    (void)reserved;
    if (key == (HKEY)1 && !strcmp(name, "SerialTouch")) {
        *type = REG_SZ;
        *size = (DWORD)strlen(fake_setting) + 1;
        memcpy(out, fake_setting, *size);
    } else if (key == (HKEY)3 && !strcmp(name, "TouchCalData") && fake_size) {
        *type = REG_BINARY;
        *size = fake_size;
        memcpy(out, fake_fit, fake_size);
    } else {
        return ERROR_FILE_NOT_FOUND;
    }
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_close(HKEY key) { (void)key; return ERROR_SUCCESS; }

#define RegOpenKeyExA fake_open
#define RegEnumKeyExA fake_enum
#define RegQueryValueExA fake_query
#define RegCloseKey fake_close
#include "monserial-under-test.inc"
#undef RegOpenKeyExA
#undef RegEnumKeyExA
#undef RegQueryValueExA
#undef RegCloseKey
#undef GetTickCount
#undef mon_mutex_claim

static int port_mutex_result(void)
{
    struct serial_port p;

    mon_zero(&p, sizeof p);
    mutex_error = ERROR_ACCESS_DENIED;
    if (open_port(&p, 7, 9600) != PORT_BUSY) {
        puts("FAIL access denied on the serial mutex should report port busy");
        return 0;
    }
    mutex_error = ERROR_INVALID_HANDLE;
    if (open_port(&p, 7, 9600) != PORT_FAILED) {
        puts("FAIL unexpected serial mutex error should report failure");
        return 0;
    }
    puts("PASS serial mutex access denied reports port busy");
    return 1;
}

typedef BOOL (WINAPI *restrict_fn)(HANDLE, DWORD, DWORD, PSID_AND_ATTRIBUTES,
    DWORD, PLUID_AND_ATTRIBUTES, DWORD, PSID_AND_ATTRIBUTES, PHANDLE);

/* Whether this process belongs to a group: a job sent over the network has
 * NETWORK, which the pipe refuses, and not INTERACTIVE, which it lets in. */
static int member(PSID group)
{
    typedef BOOL (WINAPI *member_fn)(HANDLE, PSID, PBOOL);
    member_fn check = (member_fn)GetProcAddress(GetModuleHandleA("advapi32.dll"), "CheckTokenMembership");
    BOOL is = FALSE;

    return check && check(NULL, group, &is) && is;
}

static void pipe_security(void)
{
    int at_the_pc;
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID admin, system, local, network;
    SECURITY_DESCRIPTOR sd;
    SECURITY_ATTRIBUTES sa;
    union { DWORD align; BYTE bytes[256]; } buffer;
    PACL dacl = (PACL)buffer.bytes;
    void *entry;
    ACCESS_ALLOWED_ACE *ace;
    SID_AND_ATTRIBUTES disabled[2], restricted;
    HANDLE token, filtered, server, client;
    char name[80];
    restrict_fn create_restricted = (restrict_fn)GetProcAddress(
        GetModuleHandleA("advapi32.dll"), "CreateRestrictedToken");

    assert(AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                    DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admin));
    assert(AllocateAndInitializeSid(&nt, 1, SECURITY_LOCAL_SYSTEM_RID,
                                    0, 0, 0, 0, 0, 0, 0, &system));
    assert(AllocateAndInitializeSid(&nt, 1, SECURITY_INTERACTIVE_RID,
                                    0, 0, 0, 0, 0, 0, 0, &local));
    assert(AllocateAndInitializeSid(&nt, 1, SECURITY_NETWORK_RID,
                                    0, 0, 0, 0, 0, 0, 0, &network));
    assert(mon_pipe_dacl(dacl, sizeof buffer.bytes, admin, system, local, network));
    assert(GetAce(dacl, 3, &entry));
    ace = entry;
    assert(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && EqualSid(&ace->SidStart, local));
    assert(ace->Mask == (FILE_READ_DATA | FILE_WRITE_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE));
    assert(!(ace->Mask & FILE_CREATE_PIPE_INSTANCE));

    assert(InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION));
    assert(SetSecurityDescriptorDacl(&sd, TRUE, dacl, FALSE));
    sa.nLength = sizeof sa;
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = FALSE;
    sprintf(name, "\\\\.\\pipe\\RdcSerialRestrictedTest%lu", GetCurrentProcessId());
    server = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE, 1, 800, 800, 0, &sa);
    assert(server != INVALID_HANDLE_VALUE);
    assert(create_restricted != NULL);
    assert(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_IMPERSONATE, &token));
    disabled[0].Sid = admin;
    disabled[1].Sid = system;
    disabled[0].Attributes = disabled[1].Attributes = 0;
    restricted.Sid = local;
    restricted.Attributes = 0;
    assert(create_restricted(token, 1, 2, disabled, 0, NULL, 1, &restricted, &filtered));
    assert(ImpersonateLoggedOnUser(filtered));
    client = CreateFileA(name, FILE_READ_DATA | FILE_WRITE_DATA, 0, NULL, OPEN_EXISTING,
                         FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
                         NULL);
    assert(RevertToSelf());
    at_the_pc = member(local) && !member(network);
    if (at_the_pc) {
        assert(client != INVALID_HANDLE_VALUE);
        CloseHandle(client);
    } else {
        assert(client == INVALID_HANDLE_VALUE);
        puts("SKIP serial pipe opened by a restricted token: only in a session at the PC itself");
    }
    CloseHandle(filtered);
    CloseHandle(token);
    CloseHandle(server);

    assert(mon_mutex_security(&sd, dacl, sizeof buffer.bytes, system));
    assert(dacl->AceCount == 1 && GetAce(dacl, 0, &entry));
    ace = entry;
    assert(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && EqualSid(&ace->SidStart, system));
    assert(ace->Mask == (READ_CONTROL | SYNCHRONIZE | MUTEX_MODIFY_STATE));
    assert(mon_pipe_owner_security(&sd, system));
    assert(!mon_pipe_owner_security(&sd, local));
    assert(SetSecurityDescriptorOwner(&sd, local, FALSE));
    assert(!mon_pipe_owner_security(&sd, system));
    assert(SetSecurityDescriptorOwner(&sd, system, FALSE));
    assert(AddAccessAllowedAce(dacl, ACL_REVISION, SYNCHRONIZE, local));
    assert(!mon_pipe_owner_security(&sd, system));
    assert(SetSecurityDescriptorDacl(&sd, TRUE, NULL, FALSE));
    assert(!mon_pipe_owner_security(&sd, system));

    FreeSid(network);
    FreeSid(local);
    FreeSid(system);
    FreeSid(admin);
    puts(at_the_pc ? "PASS production pipe DACL restricted-token open and mutex security decisions" :
                     "PASS production pipe DACL refuses a network session, and mutex security decisions");
}

static HANDLE opening, resume_open;

static enum port_result slow_open(struct serial_port *p, unsigned number, rdch_u32 rate)
{
    assert(number == 7 && rate == 9600);
    assert(SetEvent(opening));
    assert(WaitForSingleObject(resume_open, 5000) == WAIT_OBJECT_0);
    p->handle = CreateEventA(NULL, TRUE, FALSE, NULL);
    assert(p->handle != NULL);
    return PORT_OPEN;
}

static DWORD WINAPI open_thread(void *unused)
{
    (void)unused;
    EnterCriticalSection(&lock);
    try_open(1, epoch, slow_open);
    LeaveCriticalSection(&lock);
    return 0;
}

static DWORD WINAPI probe(void *unused)
{
    struct rdch_pipe_request request;
    rdch_u8 row[RDCH_ST_ENTRY_SIZE];
    rdch_u8 reply[RDCH_ST_HEADER_SIZE + RDCH_ST_ENTRY_SIZE];
    unsigned got = 0;
    int unavailable;

    (void)unused;
    request.operation = RDCHCTL_STATUS;
    request.length = 0;
    request.capacity = sizeof reply;
    assert(mon_serial_call(&request, NULL, epoch, 1, 0, NULL, reply, &got) == RDCH_CAP_OK);
    assert(got == sizeof reply);
    assert(mon_serial_view(row, &unavailable) && !unavailable);
    return 0;
}

static void slow_port(void)
{
    HANDLE reading_view;
    DWORD completed;

    InitializeCriticalSection(&lock);
    rdch_st_init(&status, RDCH_ST_F_STATUS | RDCH_ST_F_CAPTURE_ABI);
    configured = available = 1;
    session_id = mon_pipe_console();
    index = 7;
    protocol = 1;
    baud = 9600;
    generation = 1;
    mon_stream_start(&check, &check, 1, GetTickCount());
    opening = CreateEventA(NULL, TRUE, FALSE, NULL);
    resume_open = CreateEventA(NULL, TRUE, FALSE, NULL);
    assert(opening && resume_open);
    worker = CreateThread(NULL, 0, open_thread, NULL, 0, NULL);
    assert(worker && WaitForSingleObject(opening, 5000) == WAIT_OBJECT_0);
    reading_view = CreateThread(NULL, 0, probe, NULL, 0, NULL);
    assert(reading_view != NULL);
    completed = WaitForSingleObject(reading_view, 1000);
    mon_serial_session_change(2);
    assert(SetEvent(resume_open));
    assert(WaitForSingleObject(worker, 5000) == WAIT_OBJECT_0);
    assert(completed == WAIT_OBJECT_0);
    assert(port == NULL && connection.handle == NULL);
    CloseHandle(reading_view);
    CloseHandle(worker);
    CloseHandle(opening);
    CloseHandle(resume_open);
    DeleteCriticalSection(&lock);
    puts("PASS Status and tray view during a blocked serial open, stale result discarded");
}

#include "tsertouch.inc"

int main(void)
{
    if (!port_mutex_result()) return 1;
    pipe_security();
    slow_port();
    serial_fixture();
    first_touch();
    return 0;
}
