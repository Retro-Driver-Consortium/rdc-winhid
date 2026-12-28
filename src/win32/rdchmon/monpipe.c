/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "monserial.h"

#define FIRST_INSTANCE 0x00080000UL
#define REJECT_REMOTE 8
#define STATUS_IDLE_MS 5000
#define FIRST_REQUEST_MS 500
#define STATUS_DRAIN_MS 250
#define OWNER_ACCESS (READ_CONTROL | SYNCHRONIZE | MUTEX_MODIFY_STATE)

typedef DWORD (WINAPI *console_fn)(void);
typedef BOOL (WINAPI *member_fn)(HANDLE, PSID, PBOOL);
typedef BOOL (WINAPI *cancel_fn)(HANDLE);
typedef BOOL (WINAPI *pipe_session_fn)(HANDLE, PULONG);

struct pipe_instance {
    HANDLE pipe, thread, event;
};

static struct pipe_instance instance;
static HANDLE stopping;
static PSID admins, system_sid, interactive, network_sid;
static member_fn member;
static cancel_fn cancel_io;

DWORD mon_pipe_console(void)
{
    console_fn active = (console_fn)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                   "WTSGetActiveConsoleSessionId");
    DWORD version = GetVersion();
    if (active) return active();
    return LOWORD(version) == 5 ? 0 : MAXDWORD;
}

static void facts(HANDLE pipe, int *activity, int *authorized, int *cross_session)
{
    HANDLE token;
    DWORD session = 0, size, active = mon_pipe_console();
    BOOL admin = FALSE, local = FALSE, remote = TRUE;
    int known = 0;
    /* TokenImpersonationLevel returns a Win32 DWORD even with short enums. */
    DWORD level;

    *activity = *authorized = *cross_session = 0;
    if (!ImpersonateNamedPipeClient(pipe)) return;
    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token)) {
        known = GetTokenInformation(token, (TOKEN_INFORMATION_CLASS)12,
                                    &session, sizeof session, &size) &&
                GetTokenInformation(token, TokenImpersonationLevel,
                                    &level, sizeof level, &size) &&
                level >= SecurityIdentification;
        if (known) {
            *cross_session = session != active;
            if (!member(token, network_sid, &remote) || remote ||
                !member(token, interactive, &local) || !local) known = 0;
            if (!member(token, admins, &admin)) admin = FALSE;
        }
        CloseHandle(token);
    }
    /* Running a subsequent operation as the prior client would violate the
       privilege boundary. End the process if reversion ever fails. */
    if (!RevertToSelf()) ExitProcess(1);
    *activity = rdch_pipe_activity(known, session, active);
    *authorized = rdch_pipe_authority(known, session, active, admin);
}

static int finish_io(struct pipe_instance *p, OVERLAPPED *ov, BOOL ok, DWORD *got,
                     DWORD timeout)
{
    HANDLE events[2];
    if (ok) return 1;
    if (GetLastError() != ERROR_IO_PENDING) return 0;
    events[0] = stopping;
    events[1] = p->event;
    if (WaitForMultipleObjects(2, events, FALSE, timeout) != WAIT_OBJECT_0 + 1) {
        cancel_io(p->pipe);
        GetOverlappedResult(p->pipe, ov, got, TRUE);
        return 0;
    }
    return GetOverlappedResult(p->pipe, ov, got, FALSE) != 0;
}

static void reset_io(OVERLAPPED *ov, HANDLE event)
{
    mon_zero(ov, sizeof *ov);
    ov->hEvent = event;
    ResetEvent(event);
}

static DWORD WINAPI serve(void *context)
{
    struct pipe_instance *p = context;
    OVERLAPPED ov;
    rdch_u8 request[RDCH_SERIAL_MESSAGE], reply[RDCH_SERIAL_MESSAGE];
    struct rdch_pipe_request r;
    DWORD got;
    LONG request_epoch;
    unsigned status, written;
    int activity, authorized, protected_client, first_request, framed, cross_session;
    enum rdch_pipe_connection policy;
    ULONG client_session;
    pipe_session_fn client_session_id = (pipe_session_fn)GetProcAddress(
        GetModuleHandleA("kernel32.dll"), "GetNamedPipeClientSessionId");
    BOOL connected;

    while (WaitForSingleObject(stopping, 0) == WAIT_TIMEOUT) {
        reset_io(&ov, p->event);
        connected = ConnectNamedPipe(p->pipe, &ov);
        if (!connected && GetLastError() == ERROR_PIPE_CONNECTED) connected = TRUE;
        if (!finish_io(p, &ov, connected, &got, INFINITE)) {
            DWORD error = GetLastError();
            if (error != ERROR_NO_DATA && error != ERROR_BROKEN_PIPE) break;
            DisconnectNamedPipe(p->pipe);
            continue;
        }
        if (client_session_id && client_session_id(p->pipe, &client_session) &&
            client_session != mon_pipe_console()) {
            DisconnectNamedPipe(p->pipe);
            continue;
        }
        protected_client = 0;
        first_request = 1;
        while (WaitForSingleObject(stopping, 0) == WAIT_TIMEOUT) {
            reset_io(&ov, p->event);
            /* Status-only clients do not need to reserve the sole instance
               while idle. An authorized client may be waiting on a dialog. */
            if (!finish_io(p, &ov, ReadFile(p->pipe, request, sizeof request, &got, &ov),
                           &got, protected_client ? INFINITE :
                           first_request ? FIRST_REQUEST_MS : STATUS_IDLE_MS))
                break;
            first_request = 0;
            request_epoch = mon_serial_epoch();
            facts(p->pipe, &activity, &authorized, &cross_session);
            framed = rdch_pipe_request(&r, request, got);
            policy = rdch_pipe_connection(cross_session, authorized, framed);
            if (policy == RDCH_PIPE_DROP) break;
            written = 0;
            status = RDCH_CAP_MALFORMED;
            if (framed) {
                status = mon_serial_call(&r, p, request_epoch, activity, authorized,
                                         request + RDCH_SERIAL_REQUEST,
                                         reply + RDCH_SERIAL_REPLY, &written);
                if (request_epoch != mon_serial_epoch()) break;
            }
            rdch_put16(reply, (rdch_u16)status);
            rdch_put16(reply + 2, (rdch_u16)written);
            reset_io(&ov, p->event);
            if (!finish_io(p, &ov, WriteFile(p->pipe, reply, written + RDCH_SERIAL_REPLY,
                                            &got, &ov), &got, STATUS_IDLE_MS))
                break;
            if (policy == RDCH_PIPE_ONE_SHOT) {
                /* Disconnect discards a queued reply. Give the client a
                   bounded interval to read it and close its handle. */
                reset_io(&ov, p->event);
                finish_io(p, &ov, ReadFile(p->pipe, request, sizeof request, &got, &ov),
                          &got, STATUS_DRAIN_MS);
                break;
            }
            protected_client = 1;
        }
        mon_zero(request, sizeof request);
        mon_zero(reply, sizeof reply);
        mon_serial_disconnect(p);
        DisconnectNamedPipe(p->pipe);
    }
    return 0;
}

int mon_pipe_serving(void)
{
    return WaitForSingleObject(instance.thread, 0) == WAIT_TIMEOUT;
}

void mon_pipe_stop(void)
{
    if (stopping) SetEvent(stopping);
    if (instance.thread) {
        WaitForSingleObject(instance.thread, INFINITE);
        CloseHandle(instance.thread);
    }
    if (instance.event) CloseHandle(instance.event);
    if (instance.pipe && instance.pipe != INVALID_HANDLE_VALUE) CloseHandle(instance.pipe);
    mon_zero(&instance, sizeof instance);
    if (stopping) CloseHandle(stopping);
    if (admins) FreeSid(admins);
    if (system_sid) FreeSid(system_sid);
    if (interactive) FreeSid(interactive);
    if (network_sid) FreeSid(network_sid);
    stopping = NULL;
    admins = system_sid = interactive = network_sid = NULL;
}

int mon_pipe_owner_security(PSECURITY_DESCRIPTOR sd, PSID user)
{
    PSID owner;
    PACL dacl;
    BOOL present, defaulted;
    ACCESS_ALLOWED_ACE *ace;
    void *entry;

    if (!GetSecurityDescriptorOwner(sd, &owner, &defaulted) ||
        !owner || !EqualSid(owner, user) ||
        !GetSecurityDescriptorDacl(sd, &present, &dacl, &defaulted) ||
        !present || !dacl || !IsValidAcl(dacl) || dacl->AceCount != 1 ||
        !GetAce(dacl, 0, &entry))
        return 0;
    ace = entry;
    return ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && !ace->Header.AceFlags &&
           ace->Mask == OWNER_ACCESS && EqualSid(&ace->SidStart, user);
}

int mon_mutex_security(PSECURITY_DESCRIPTOR sd, PACL dacl, DWORD size, PSID user)
{
    /* Limit claims to this account, including when the agent is elevated. */
    return InitializeAcl(dacl, size, ACL_REVISION) &&
           AddAccessAllowedAce(dacl, ACL_REVISION, OWNER_ACCESS, user) &&
           InitializeSecurityDescriptor(sd, SECURITY_DESCRIPTOR_REVISION) &&
           SetSecurityDescriptorOwner(sd, user, FALSE) &&
           SetSecurityDescriptorDacl(sd, TRUE, dacl, FALSE);
}

DWORD mon_mutex_claim(const char *name, HANDLE *claim)
{
    union { TOKEN_USER user; BYTE bytes[256]; } identity;
    union { DWORD align; BYTE bytes[256]; } security;
    union { DWORD align; BYTE bytes[128]; } acl;
    SECURITY_DESCRIPTOR sd;
    SECURITY_ATTRIBUTES sa;
    HANDLE token, mutex;
    DWORD size, result;
    BOOL known;
    PSID user;

    *claim = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return ERROR_GEN_FAILURE;
    known = GetTokenInformation(token, TokenUser, identity.bytes, sizeof identity.bytes, &size);
    CloseHandle(token);
    if (!known) return ERROR_GEN_FAILURE;
    user = identity.user.User.Sid;
    if (!mon_mutex_security(&sd, (PACL)acl.bytes, sizeof acl.bytes, user))
        return ERROR_GEN_FAILURE;
    sa.nLength = sizeof sa;
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = FALSE;

    mutex = CreateMutexA(&sa, FALSE, name);
    /* An existing mutex can allow OWNER_ACCESS without allowing full access. */
    if (!mutex && GetLastError() == ERROR_ACCESS_DENIED)
        mutex = OpenMutexA(OWNER_ACCESS, FALSE, name);
    if (!mutex) return GetLastError();
    result = ERROR_GEN_FAILURE;
    if (GetKernelObjectSecurity(mutex, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                (PSECURITY_DESCRIPTOR)security.bytes, sizeof security.bytes, &size) &&
        mon_pipe_owner_security((PSECURITY_DESCRIPTOR)security.bytes, user)) {
        DWORD wait = WaitForSingleObject(mutex, 0);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) {
            *claim = mutex;
            return ERROR_SUCCESS;
        }
        if (wait == WAIT_TIMEOUT) result = ERROR_BUSY;
    }
    CloseHandle(mutex);
    return result;
}

HANDLE mon_pipe_guard(void)
{
    HANDLE mutex;

    mon_mutex_claim("Global\\RdcHidSerialOwner", &mutex);
    return mutex;
}

int mon_pipe_dacl(PACL dacl, DWORD size, PSID administrator, PSID system,
                  PSID local, PSID network)
{
    return InitializeAcl(dacl, size, ACL_REVISION) &&
           AddAccessDeniedAce(dacl, ACL_REVISION, FILE_ALL_ACCESS, network) &&
           AddAccessAllowedAce(dacl, ACL_REVISION, FILE_ALL_ACCESS, administrator) &&
           AddAccessAllowedAce(dacl, ACL_REVISION, FILE_ALL_ACCESS, system) &&
           AddAccessAllowedAce(dacl, ACL_REVISION, FILE_READ_DATA | FILE_WRITE_DATA |
                              FILE_READ_ATTRIBUTES | SYNCHRONIZE, local);
}

int mon_pipe_start(int first, int remote_filter)
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    SECURITY_ATTRIBUTES sa;
    SECURITY_DESCRIPTOR sd;
    union { DWORD align; BYTE bytes[256]; } acl;
    PACL dacl = (PACL)acl.bytes;
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    HMODULE advapi = GetModuleHandleA("advapi32.dll");
    DWORD thread_id;

    cancel_io = (cancel_fn)GetProcAddress(kernel, "CancelIo");
    member = (member_fn)GetProcAddress(advapi, "CheckTokenMembership");
    stopping = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!stopping || !cancel_io || !member ||
        !AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admins) ||
        !AllocateAndInitializeSid(&nt, 1, SECURITY_LOCAL_SYSTEM_RID,
                                  0, 0, 0, 0, 0, 0, 0, &system_sid) ||
        !AllocateAndInitializeSid(&nt, 1, SECURITY_INTERACTIVE_RID,
                                  0, 0, 0, 0, 0, 0, 0, &interactive) ||
        !AllocateAndInitializeSid(&nt, 1, SECURITY_NETWORK_RID,
                                  0, 0, 0, 0, 0, 0, 0, &network_sid) ||
        !mon_pipe_dacl(dacl, sizeof acl.bytes, admins, system_sid, interactive, network_sid) ||
        !InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorDacl(&sd, TRUE, dacl, FALSE))
        goto fail;

    sa.nLength = sizeof sa;
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = FALSE;
    /* The logon agent can create the first instance without giving
       interactive clients the right to create a second one. Reuse it
       serially and revoke all connection tokens before accepting again. */
    instance.pipe = CreateNamedPipeA(RDCH_SERIAL_PIPE,
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FIRST_INSTANCE : 0),
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | (remote_filter ? REJECT_REMOTE : 0),
        1, RDCH_SERIAL_MESSAGE, RDCH_SERIAL_MESSAGE, 0, &sa);
    instance.event = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (instance.pipe == INVALID_HANDLE_VALUE || !instance.event) goto fail;
    instance.thread = CreateThread(NULL, 0, serve, &instance, 0, &thread_id);
    if (!instance.thread) goto fail;
    return 1;

fail:
    mon_pipe_stop();
    return 0;
}
