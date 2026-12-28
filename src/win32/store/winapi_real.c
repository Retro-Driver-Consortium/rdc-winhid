/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "winapi.h"

#define MUTEX_RIGHTS (SYNCHRONIZE | MUTEX_MODIFY_STATE | READ_CONTROL)

static unsigned last_error(void)
{
    DWORD error = GetLastError();

    return error ? (unsigned)error : ERROR_GEN_FAILURE;
}

static unsigned open_file(const char *name, rdch_u32 access, rdch_u32 share,
                          rdch_u32 mode, void **out)
{
    HANDLE h = CreateFileA(name, access, share, NULL, mode,
                           FILE_ATTRIBUTE_NORMAL, NULL);

    if (h == INVALID_HANDLE_VALUE)
        return last_error();
    *out = h;
    return 0;
}

static unsigned close_handle(void *handle)
{
    return CloseHandle(handle) ? 0 : last_error();
}

static unsigned read_file(void *h, void *bytes, rdch_u32 len, rdch_u32 *got)
{
    DWORD count;

    if (!ReadFile(h, bytes, len, &count, NULL))
        return last_error();
    *got = count;
    return 0;
}

static unsigned seek_file(void *h, int end, rdch_u32 offset,
                          rdch_u32 *position)
{
    LONG high = 0;
    DWORD low, err;

    /* With a high word supplied, an absolute offset with bit 31 set
     * is still positive. A nonzero returned high word exceeds rdch_u32. */
    SetLastError(0);
    low = SetFilePointer(h, (LONG)offset, &high, end ? FILE_END : FILE_BEGIN);
    if (low == (DWORD)-1) {
        err = GetLastError();
        if (err)
            return (unsigned)err;
    }
    if (high)
        return RDCH_WIN_TOO_LARGE;
    if (position)
        *position = low;
    return 0;
}

static unsigned backing_volume(const char *directory, char *volume,
                               unsigned capacity)
{
    typedef BOOL (WINAPI *volume_path_fn)(LPCSTR, LPSTR, DWORD);
    HMODULE kernel = GetModuleHandleA("KERNEL32.DLL");
    volume_path_fn get_path, get_name;
    char root[MAX_PATH];
    static const char prefix[] = "\\\\?\\Volume{";
    unsigned len, i;

    if (!kernel)
        return last_error();
    get_path = (volume_path_fn)GetProcAddress(kernel, "GetVolumePathNameA");
    get_name = (volume_path_fn)GetProcAddress(kernel,
        "GetVolumeNameForVolumeMountPointA");
    /* The volume GUID path identifies the mounted device even when the
     * directory and its drive root are on different volumes. */
    if (!get_path || !get_name)
        return ERROR_CALL_NOT_IMPLEMENTED;
    if (!get_path(directory, root, sizeof root) ||
        !get_name(root, volume, capacity))
        return last_error();
    for (len = 0; len < capacity && volume[len]; ++len)
        ;
    if (len != sizeof("\\\\?\\Volume{00000000-0000-0000-0000-000000000000}\\") - 1 ||
        len >= capacity || volume[len - 1] != '\\' || volume[len - 2] != '}')
        return ERROR_INVALID_NAME;
    for (i = 0; i < sizeof prefix - 1; ++i)
        if (volume[i] != prefix[i])
            return ERROR_INVALID_NAME;
    /* CreateFile opens the volume device when the trailing slash is absent. */
    volume[len - 1] = 0;
    return 0;
}

static unsigned attributes(const char *path, rdch_u32 *flags)
{
    DWORD result = GetFileAttributesA(path);

    if (result == (DWORD)-1)
        return last_error();
    *flags = result;
    return 0;
}

static unsigned write_file(void *h, const void *bytes, rdch_u32 len,
                           rdch_u32 *got)
{
    DWORD count;

    if (!WriteFile(h, bytes, len, &count, NULL))
        return last_error();
    *got = count;
    return 0;
}

static unsigned flush_file(void *h)
{
    return FlushFileBuffers(h) ? 0 : last_error();
}

static unsigned move_file(const char *from, const char *to)
{
    return MoveFileA(from, to) ? 0 : last_error();
}

static unsigned delete_file(const char *name)
{
    return DeleteFileA(name) ? 0 : last_error();
}

static unsigned mkdir(const char *name)
{
    return CreateDirectoryA(name, NULL) ? 0 : last_error();
}

static unsigned reset_drive(unsigned drive)
{
    /* Record 0013 section 7.2, Win9x VWIN32 DOS register packet. */
    struct {
        DWORD ebx, edx, ecx, eax, edi, esi, flags;
    } regs;
    HANDLE h;
    DWORD returned;
    unsigned err, closed;

    h = CreateFileA("\\\\.\\VWIN32", 0, 0, NULL, 0,
                    FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return last_error();
    regs.ebx = regs.edi = regs.esi = 0;
    regs.edx = drive;
    regs.ecx = 1;
    regs.eax = 0x710d;
    regs.flags = 1;
    if (!DeviceIoControl(h, 1, &regs, sizeof(regs), &regs,
                         sizeof(regs), &returned, NULL))
        err = last_error();
    else
        err = (regs.flags & 1) || (regs.eax & 0xffffUL) == 0x7100 ?
              ERROR_GEN_FAILURE : 0;
    closed = close_handle(h);
    return err ? err : closed;
}

static void delay(unsigned ms)
{
    Sleep(ms);
}

static int version(int *win9x, unsigned *major)
{
    DWORD info = GetVersion();

    *major = (unsigned)(info & 0xff);
    *win9x = (info & 0x80000000UL) != 0;
    return *major >= (*win9x ? 4u : 3u);
}

static int native64(void)
{
    typedef void (WINAPI *native_info_fn)(LPSYSTEM_INFO);
    HMODULE kernel = GetModuleHandleA("KERNEL32.DLL");
    native_info_fn fn;
    SYSTEM_INFO info;

    if (!kernel)
        return 0;
    fn = (native_info_fn)GetProcAddress(kernel, "GetNativeSystemInfo");
    if (!fn)
        return 0;
    fn(&info);
    return info.wProcessorArchitecture == 9;
}

static unsigned open_key(const char *name, rdch_u32 access, void **out)
{
    HKEY key;
    LONG err = RegOpenKeyExA(HKEY_LOCAL_MACHINE, name, 0, access, &key);

    if (!err)
        *out = key;
    return (unsigned)err;
}

static unsigned query_value(void *key, const char *name, rdch_u32 *type,
                            void *buf, rdch_u32 *size)
{
    DWORD value_type, len = *size;
    LONG err;

    err = RegQueryValueExA(key, name, NULL, &value_type, buf, &len);
    if (!err) {
        *type = value_type;
        *size = len;
    }
    return (unsigned)err;
}

static unsigned set_value(void *key, const char *name, rdch_u32 type,
                          const void *buf, rdch_u32 len)
{
    return (unsigned)RegSetValueExA(key, name, 0, type, buf, len);
}

static unsigned delete_value(void *key, const char *name)
{
    return (unsigned)RegDeleteValueA(key, name);
}

static unsigned flush_key(void *key)
{
    return (unsigned)RegFlushKey(key);
}

static unsigned close_key(void *key)
{
    return (unsigned)RegCloseKey(key);
}

/* These entry points are required on NT and are loaded only on that route. */
typedef BOOL (WINAPI *InitializeSid_fn)(PSID, PSID_IDENTIFIER_AUTHORITY, BYTE);
typedef PDWORD (WINAPI *GetSidSubAuthority_fn)(PSID, DWORD);
typedef BOOL (WINAPI *InitializeAcl_fn)(PACL, DWORD, DWORD);
typedef BOOL (WINAPI *AddAccessAllowedAce_fn)(PACL, DWORD, DWORD, PSID);
typedef BOOL (WINAPI *InitializeSecurityDescriptor_fn)(PSECURITY_DESCRIPTOR, DWORD);
typedef BOOL (WINAPI *SetSecurityDescriptorOwner_fn)(PSECURITY_DESCRIPTOR, PSID, BOOL);
typedef BOOL (WINAPI *SetSecurityDescriptorDacl_fn)(PSECURITY_DESCRIPTOR, BOOL, PACL, BOOL);
typedef BOOL (WINAPI *GetKernelObjectSecurity_fn)(HANDLE, SECURITY_INFORMATION,
    PSECURITY_DESCRIPTOR, DWORD, LPDWORD);
typedef BOOL (WINAPI *GetSecurityDescriptorOwner_fn)(PSECURITY_DESCRIPTOR, PSID *, LPBOOL);
typedef BOOL (WINAPI *EqualSid_fn)(PSID, PSID);
typedef BOOL (WINAPI *GetSecurityDescriptorDacl_fn)(PSECURITY_DESCRIPTOR,
    LPBOOL, PACL *, LPBOOL);
typedef BOOL (WINAPI *GetAclInformation_fn)(PACL, LPVOID, DWORD, ACL_INFORMATION_CLASS);
typedef BOOL (WINAPI *GetAce_fn)(PACL, DWORD, LPVOID *);
typedef HANDLE (WINAPI *OpenMutexA_fn)(DWORD, BOOL, LPCSTR);

struct nt_security {
    InitializeSid_fn InitializeSid;
    GetSidSubAuthority_fn GetSidSubAuthority;
    InitializeAcl_fn InitializeAcl;
    AddAccessAllowedAce_fn AddAccessAllowedAce;
    InitializeSecurityDescriptor_fn InitializeSecurityDescriptor;
    SetSecurityDescriptorOwner_fn SetSecurityDescriptorOwner;
    SetSecurityDescriptorDacl_fn SetSecurityDescriptorDacl;
    GetKernelObjectSecurity_fn GetKernelObjectSecurity;
    GetSecurityDescriptorOwner_fn GetSecurityDescriptorOwner;
    EqualSid_fn EqualSid;
    GetSecurityDescriptorDacl_fn GetSecurityDescriptorDacl;
    GetAclInformation_fn GetAclInformation;
    GetAce_fn GetAce;
    OpenMutexA_fn OpenMutexA;
};

static int nt_security(struct nt_security *s)
{
    HMODULE advapi = GetModuleHandleA("ADVAPI32.DLL");
    HMODULE kernel = GetModuleHandleA("KERNEL32.DLL");

    if (!advapi || !kernel)
        return 0;
#define LOAD(name, dll) \
    s->name = (name##_fn)GetProcAddress(dll, #name); \
    if (!s->name) return 0
    LOAD(InitializeSid, advapi);
    LOAD(GetSidSubAuthority, advapi);
    LOAD(InitializeAcl, advapi);
    LOAD(AddAccessAllowedAce, advapi);
    LOAD(InitializeSecurityDescriptor, advapi);
    LOAD(SetSecurityDescriptorOwner, advapi);
    LOAD(SetSecurityDescriptorDacl, advapi);
    LOAD(GetKernelObjectSecurity, advapi);
    LOAD(GetSecurityDescriptorOwner, advapi);
    LOAD(EqualSid, advapi);
    LOAD(GetSecurityDescriptorDacl, advapi);
    LOAD(GetAclInformation, advapi);
    LOAD(GetAce, advapi);
    LOAD(OpenMutexA, kernel);
#undef LOAD
    return 1;
}

/* Long-aligned storage for the fixed S-1-5 principals. */
struct principals {
    DWORD system[3], admins[4], interactive[3];
};

static int principals(const struct nt_security *security, struct principals *p, int admission)
{
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    PSID system = p->system, admins = p->admins;

    if (!security->InitializeSid(system, &authority, 1) ||
        !security->InitializeSid(admins, &authority, 2))
        return 0;
    *security->GetSidSubAuthority(system, 0) = SECURITY_LOCAL_SYSTEM_RID;
    *security->GetSidSubAuthority(admins, 0) = SECURITY_BUILTIN_DOMAIN_RID;
    *security->GetSidSubAuthority(admins, 1) = DOMAIN_ALIAS_RID_ADMINS;
    if (admission) {
        if (!security->InitializeSid(p->interactive, &authority, 1))
            return 0;
        *security->GetSidSubAuthority(p->interactive, 0) = SECURITY_INTERACTIVE_RID;
    }
    return 1;
}

static unsigned create_nt_mutex(const struct nt_security *security,
                                const char *name, int admission, HANDLE *out)
{
    struct principals p;
    SECURITY_DESCRIPTOR sd;
    SECURITY_ATTRIBUTES sa;
    DWORD acl_space[20];
    PACL acl = (PACL)acl_space;
    HANDLE h;
    unsigned err;

    if (!principals(security, &p, admission) ||
        !security->InitializeAcl(acl, sizeof(acl_space), ACL_REVISION) ||
        !security->AddAccessAllowedAce(acl, ACL_REVISION, MUTEX_RIGHTS, p.system) ||
        !security->AddAccessAllowedAce(acl, ACL_REVISION, MUTEX_RIGHTS, p.admins) ||
        (admission && !security->AddAccessAllowedAce(acl, ACL_REVISION, MUTEX_RIGHTS, p.interactive)) ||
        !security->InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION) ||
        !security->SetSecurityDescriptorOwner(&sd, p.admins, FALSE) ||
        !security->SetSecurityDescriptorDacl(&sd, TRUE, acl, FALSE))
        return last_error();

    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = FALSE;
    h = CreateMutexA(&sa, FALSE, name);
    if (!h && GetLastError() == ERROR_INVALID_OWNER) {
        if (!security->SetSecurityDescriptorOwner(&sd, p.system, FALSE))
            return last_error();
        h = CreateMutexA(&sa, FALSE, name);
    }
    if (!h) {
        err = last_error();
        /* CreateMutex requests all access when another writer won the race. */
        if (err != ERROR_ACCESS_DENIED)
            return err;
        h = security->OpenMutexA(MUTEX_RIGHTS, FALSE, name);
        if (!h)
            return last_error();
    }
    *out = h;
    return 0;
}

static unsigned open_named_mutex(const char *name, int nt, int admission, void **out)
{
    struct nt_security functions;
    HANDLE h;
    unsigned err;

    if (nt) {
        if (!nt_security(&functions))
            return ERROR_PROC_NOT_FOUND;
        /* A typed open rejects collisions with other named objects. */
        h = functions.OpenMutexA(MUTEX_RIGHTS, FALSE, name);
        if (!h) {
            err = last_error();
            return err == ERROR_FILE_NOT_FOUND ? create_nt_mutex(&functions, name, admission, out) : err;
        }
    } else {
        h = CreateMutexA(NULL, FALSE, name);
        if (!h)
            return last_error();
    }
    *out = h;
    return 0;
}

static int validate_named_mutex(void *h, int admission)
{
    struct nt_security functions;
    const struct nt_security *security = &functions;
    struct principals p;
    DWORD storage[64], length, i;
    PSECURITY_DESCRIPTOR sd = (PSECURITY_DESCRIPTOR)storage;
    ACL_SIZE_INFORMATION info;
    PACL acl;
    PSID owner;
    PVOID entry;
    ACCESS_ALLOWED_ACE *ace;
    BOOL present, defaulted;
    unsigned seen = 0, bit;

    if (!nt_security(&functions) || !principals(security, &p, admission) ||
        !security->GetKernelObjectSecurity(h, OWNER_SECURITY_INFORMATION |
                                 DACL_SECURITY_INFORMATION, sd,
                                 sizeof(storage), &length) ||
        !security->GetSecurityDescriptorOwner(sd, &owner, &defaulted) || !owner ||
        (!security->EqualSid(owner, p.system) && !security->EqualSid(owner, p.admins)) ||
        !security->GetSecurityDescriptorDacl(sd, &present, &acl, &defaulted) ||
        !present || !acl ||
        !security->GetAclInformation(acl, &info, sizeof(info), AclSizeInformation) ||
        info.AceCount != (admission ? 3U : 2U))
        return 0;
    for (i = 0; i < info.AceCount; ++i) {
        if (!security->GetAce(acl, i, &entry))
            return 0;
        ace = entry;
        if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE ||
            ace->Header.AceFlags || ace->Header.AceSize < sizeof(*ace) ||
            ace->Mask != MUTEX_RIGHTS)
            return 0;
        if (ace->Header.AceSize == FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) +
                                   sizeof(p.system) &&
            security->EqualSid(&ace->SidStart, p.system))
            bit = 1;
        else if (ace->Header.AceSize == FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) +
                                        sizeof(p.admins) &&
                 security->EqualSid(&ace->SidStart, p.admins))
            bit = 2;
        else if (admission && ace->Header.AceSize == FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) +
                                                  sizeof(p.interactive) &&
                 security->EqualSid(&ace->SidStart, p.interactive))
            bit = 4;
        else
            return 0;
        if (seen & bit)
            return 0;
        seen |= bit;
    }
    return seen == (admission ? 7U : 3U);
}

static unsigned open_mutex(const char *name, int nt, void **out)
{
    return open_named_mutex(name, nt, 0, out);
}

static int validate_mutex(void *h)
{
    return validate_named_mutex(h, 0);
}

int rdch_win_setup_mutex(const char *name, int nt, void **out)
{
    void *handle;
    DWORD status;

    if (open_named_mutex(name, nt, 1, &handle))
        return 0;
    if (nt && !validate_named_mutex(handle, 1)) {
        CloseHandle(handle);
        return 0;
    }
    status = WaitForSingleObject(handle, 0);
    if (status != WAIT_OBJECT_0 && status != WAIT_ABANDONED) {
        CloseHandle(handle);
        return 0;
    }
    *out = handle;
    return 1;
}

static rdch_u32 wait_mutex(void *h, unsigned timeout)
{
    return WaitForSingleObject(h, timeout);
}

static void release_mutex(void *h)
{
    ReleaseMutex(h);
}

const struct rdch_winapi rdch_winapi_real = {
    open_file, close_handle, read_file, seek_file, write_file, flush_file,
    move_file,
    delete_file, mkdir, attributes, reset_drive, delay, version, native64, open_key,
    query_value, set_value, delete_value, flush_key, close_key, open_mutex,
    validate_mutex, wait_mutex, release_mutex, backing_volume
};
