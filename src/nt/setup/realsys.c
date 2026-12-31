/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "realsys.h"

int real_nt_version(unsigned long version, unsigned long *major,
                    unsigned long *minor, unsigned long *build,
                    enum setup_os *os)
{
    *major = version & 0xff;
    *minor = (version >> 8) & 0xff;
    *build = 0;
    *os = OS_OTHER;
    if (version & 0x80000000UL)
        return 0;
    *build = version >> 16;
    if (*major == 3) {
        switch (*minor) {
        case 10: *os = OS_NT31; break;
        case 50: *os = OS_NT35; break;
        case 51: *os = OS_NT351; break;
        }
    } else if (*major == 4 && *minor == 0) {
        *os = OS_NT40;
    }
    return 1;
}

static int separator(wchar_t c)
{
    return c == L'\\' || c == L'/';
}

int real_canonical_path(const wchar_t *in, wchar_t *out, unsigned capacity)
{
    unsigned used, floor, length, i, unc_parts = 0;
    const wchar_t *part;
    wchar_t drive = in[0];

    if (capacity < 4 || !drive)
        return 0;
    if (drive >= L'a' && drive <= L'z')
        drive -= L'a' - L'A';
    if (drive >= L'A' && drive <= L'Z' && in[1] == L':' && separator(in[2])) {
        out[0] = drive;
        out[1] = L':';
        out[2] = L'\\';
        used = 3;
        in += 3;
    } else if (separator(in[0]) && separator(in[1]) && in[2] &&
               !separator(in[2])) {
        out[0] = out[1] = L'\\';
        used = 2;
        unc_parts = 2;
        in += 2;
    } else {
        return 0;
    }
    floor = used;
    while (*in) {
        if (separator(*in)) {
            ++in;
            continue;
        }
        part = in;
        while (*in && !separator(*in)) {
            if (*in < L' ' || *in == L':' || *in == L'?' || *in == L'*' ||
                *in == L'"' || *in == L'<' || *in == L'>' || *in == L'|')
                return 0;
            ++in;
        }
        length = (unsigned)(in - part);
        if (!unc_parts && part[0] == L'.') {
            if (length == 1)
                continue;
            if (length == 2 && part[1] == L'.') {
                if (used == floor)
                    return 0;
                while (used > floor && out[used - 1] != L'\\')
                    --used;
                if (used > floor)
                    --used;
                continue;
            }
        }
        if (part[length - 1] == L'.' || part[length - 1] == L' ')
            return 0;
        if (out[used - 1] != L'\\') {
            if (used == capacity - 1)
                return 0;
            out[used++] = L'\\';
        }
        if (length >= capacity - used)
            return 0;
        for (i = 0; i < length; ++i)
            out[used++] = part[i];
        if (unc_parts) {
            --unc_parts;
            floor = used;
        }
    }
    out[used] = 0;
    return unc_parts == 0;
}

void real_zero(void *data, unsigned length)
{
    volatile unsigned char *byte = data;
    while (length--)
        *byte++ = 0;
}

#ifndef REAL_SYS_HOST_TEST
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "setupreal.h"

#define REAL_AMD64 9 /* PROCESSOR_ARCHITECTURE_AMD64 in newer SDKs. */

typedef BOOL (WINAPI *wow64_query)(HANDLE, BOOL *);
typedef VOID (WINAPI *native_info)(LPSYSTEM_INFO);

static int append(char *path, unsigned capacity, const char *tail)
{
    unsigned used = 0;
    while (path[used])
        ++used;
    while (*tail && used < capacity - 1)
        path[used++] = *tail++;
    path[used] = 0;
    return *tail == 0;
}

void *real_resolve(const char *module, const char *name, enum setup_os min_os)
{
    unsigned long major, minor, build;
    enum setup_os os;
    HMODULE handle;
    FARPROC address;
    UINT length;
    const char *p;
    char path[SETUP_ROOT];

    if (!real_nt_version(GetVersion(), &major, &minor, &build, &os))
        return NULL;
    /* The core groups NT 5 and later under OS_OTHER. Callers gate
     * individual releases in that range using the numeric version. */
    if (major < 5 && (min_os == OS_OTHER || os < min_os))
        return NULL;
    if (!module || !*module || !name || !*name)
        return NULL;
    for (p = module; *p; ++p)
        if (*p == '\\' || *p == '/' || *p == ':')
            return NULL;

    handle = GetModuleHandleA(module);
    if (handle)
        return (void *)GetProcAddress(handle, name);
    length = GetSystemDirectoryA(path, sizeof(path));
    if (!length || length >= sizeof(path) ||
        !append(path, sizeof(path), "\\") || !append(path, sizeof(path), module))
        return NULL;
    handle = LoadLibraryA(path);
    if (!handle)
        return NULL;
    /* Keep resolved entry points valid for the life of Setup. */
    address = GetProcAddress(handle, name);
    if (!address)
        FreeLibrary(handle);
    return (void *)address;
}

/* A compatibility mode names an earlier version to GetVersion, and the rules
 * for Windows 8 and later would be lost with it. RtlGetVersion names the
 * running one; what Windows 8.1 and later report here is 6.2. One that names
 * NT 4.0 or earlier would also let the Setup of NT 3.1 to 4.0 take a later
 * Windows for its own; the other Setups refuse such a name by themselves. */
static void newer_than_reported(struct real_system *s)
{
    typedef LONG (WINAPI *version_query)(OSVERSIONINFOW *);
    OSVERSIONINFOW version;
    version_query query;
    int old = s->os_major < 5;

    if (old ? s->family != SETUP_NT34 : s->os_major > 6 || (s->os_major == 6 && s->os_minor >= 2))
        return;
    /* NT 3.1 to 4.0 themselves have no RtlGetVersion. */
    query = (version_query)(old ? real_resolve("ntdll.dll", "RtlGetVersion", OS_NT31) :
                                  real_resolve("ntdll.dll", "RtlGetVersion", OS_OTHER));
    real_zero(&version, sizeof(version));
    version.dwOSVersionInfoSize = sizeof(version);
    if (!query || query(&version) != 0 || version.dwMajorVersion < 5)
        return;
    if (version.dwMajorVersion > 6 || (version.dwMajorVersion == 6 && version.dwMinorVersion >= 2)) {
        s->os_major = 6;
        s->os_minor = 2;
    } else if (old) {
        s->os_major = version.dwMajorVersion;
        s->os_minor = version.dwMinorVersion;
    } else {
        return;
    }
    s->os = OS_OTHER;
    s->os_build = version.dwBuildNumber;
}

static enum setup_arch architecture(const struct real_system *s)
{
    SYSTEM_INFO info;
    BOOL wow = FALSE;
    wow64_query query;
    native_info native;
    typedef BOOL (WINAPI *machine_query)(HANDLE, USHORT *, USHORT *);
    machine_query machines;
    USHORT process, machine;

    /* On an ARM64 processor the calls below show an x86 or x64 view. */
    if (s->os_major >= 6) {
        machines = (machine_query)real_resolve("kernel32.dll", "IsWow64Process2", OS_OTHER);
        if (machines && (!machines(GetCurrentProcess(), &process, &machine) ||
                         (machine != 0x014c && machine != 0x8664)))
            return ARCH_UNKNOWN;
    }
    GetSystemInfo(&info);
    if (info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL &&
        (s->os_major > 5 || (s->os_major == 5 && s->os_minor >= 1))) {
        query = (wow64_query)real_resolve("kernel32.dll", "IsWow64Process", OS_OTHER);
        if (query && !query(GetCurrentProcess(), &wow))
            return ARCH_UNKNOWN;
        if (!query && (s->os_major > 5 || s->os_minor >= 2))
            return ARCH_UNKNOWN;
        if (wow) {
            native = (native_info)real_resolve("kernel32.dll", "GetNativeSystemInfo",
                                              OS_OTHER);
            if (!native)
                return ARCH_UNKNOWN;
            native(&info);
            if (info.wProcessorArchitecture != REAL_AMD64)
                return ARCH_UNKNOWN;
        }
    }
    if (info.wProcessorArchitecture == REAL_AMD64)
        return ARCH_AMD64;
    if (info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL)
        return ARCH_X86;
    return ARCH_UNKNOWN;
}

/* Winlogon's Shell is a list, and a program in it may lack its ".exe": NT 3.1
 * has "progman,wowexec". The first one is the shell. */
static int first_shell(const wchar_t *command, const wchar_t *name)
{
    unsigned i;
    while (*command == L' ')
        ++command;
    for (i = 0; name[i]; ++i) {
        wchar_t c = command[i];
        if (c >= L'A' && c <= L'Z')
            c += L'a' - L'A';
        if (c != name[i])
            return 0;
    }
    command += i;
    if (command[0] == L'.' && (command[1] == L'e' || command[1] == L'E') &&
        (command[2] == L'x' || command[2] == L'X') && (command[3] == L'e' || command[3] == L'E'))
        command += 4;
    while (*command == L' ')
        ++command;
    return !*command || *command == L',';
}

enum setup_shell real_detect_shell(void)
{
    static const wchar_t winlogon[] =
        L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon";
    wchar_t command[128];
    HKEY key;
    DWORD bytes = sizeof(command), type = 0;
    LONG error;
    HWND tray;
    unsigned length;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, winlogon, 0, KEY_QUERY_VALUE, &key)
        != ERROR_SUCCESS)
        return SHELL_UNKNOWN;
    error = RegQueryValueExW(key, L"Shell", NULL, &type, (BYTE *)command, &bytes);
    RegCloseKey(key);
    if (error != ERROR_SUCCESS || type != REG_SZ ||
        bytes < sizeof(*command) || bytes > sizeof(command) ||
        bytes % sizeof(*command))
        return SHELL_UNKNOWN;
    length = bytes / sizeof(*command) - 1;
    if (command[length])
        return SHELL_UNKNOWN;

    /* Explorer can also own a Progman window. Require Winlogon and
     * the current desktop to agree before selecting a route. */
    tray = FindWindowA("Shell_TrayWnd", NULL);
    /* NT 4.0 runs RunOnce, and Setup finishing from it, before Explorer has
     * its taskbar. Its Start menu is files, so no window is needed. */
    if ((tray || (BYTE)GetVersion() >= 4) && first_shell(command, L"explorer"))
        return SHELL_START_MENU;
    if (!tray && first_shell(command, L"progman") && FindWindowA("Progman", NULL))
        return SHELL_PROGRAM_MANAGER;
    return SHELL_UNKNOWN;
}

static int path_to_ansi(const wchar_t *path, char *out)
{
    wchar_t check[SETUP_ROOT];
    unsigned i;

    if (!WideCharToMultiByte(CP_ACP, 0, path, -1, out, SETUP_ROOT, NULL, NULL) ||
        !MultiByteToWideChar(CP_ACP, 0, out, -1, check, SETUP_ROOT))
        return 0;
    /* Port paths use ANSI. A lossy conversion could address another file. */
    for (i = 0; path[i] == check[i]; ++i)
        if (!path[i])
            return 1;
    return 0;
}

static int lock_global(const struct real_system *s);

int real_open(struct real_system *s, enum setup_family family)
{
    wchar_t raw[SETUP_ROOT], path[SETUP_ROOT];
    char volume[4], fs[16];
    unsigned length;

    real_zero(s, sizeof(*s));
    s->family = family;
    if (!real_nt_version(GetVersion(), &s->os_major, &s->os_minor, &s->os_build,
                         &s->os) || s->os_major < 3)
        return 1;
    newer_than_reported(s);
    s->arch = architecture(s);
    s->terminal_server = s->os_major == 4 ? lock_global(s) : 0;
    if (s->family == SETUP_NT34 && s->arch == ARCH_X86 &&
        s->os >= OS_NT31 && s->os <= OS_NT40)
        s->shell = real_detect_shell();

    length = GetWindowsDirectoryW(raw, SETUP_ROOT);
    if (!length || length >= SETUP_ROOT ||
        !real_canonical_path(raw, path, SETUP_ROOT) ||
        path[1] != L':' || !path[3])
        return 1;
    if (!path_to_ansi(path, s->system_root))
        return 1;
    volume[0] = s->system_root[0];
    volume[1] = ':';
    volume[2] = '\\';
    volume[3] = 0;
    if (GetVolumeInformationA(volume, NULL, 0, NULL, NULL, NULL, fs, sizeof(fs))) {
        if (!lstrcmpiA(fs, "NTFS"))
            s->fs = FS_NTFS;
        else if (!lstrcmpiA(fs, "FAT") || !lstrcmpiA(fs, "FAT32"))
            s->fs = FS_FAT;
        else if (!lstrcmpiA(fs, "HPFS"))
            s->fs = FS_HPFS;
    }

    length = GetModuleFileNameW(NULL, raw, SETUP_ROOT);
    if (!length || length >= SETUP_ROOT ||
        !real_canonical_path(raw, path, SETUP_ROOT))
        return 1;
    length = 0;
    while (path[length])
        ++length;
    while (length && path[length - 1] != L'\\')
        --length;
    if (length <= 2)
        return 1;
    s->other_launch_image = lstrcmpiW(path + length, L"SETUP.EXE") != 0;
    path[length == 3 && path[1] == L':' ? length : length - 1] = 0;
    if (!path_to_ansi(path, s->package_dir) ||
        !append(s->record_dir, SETUP_ROOT, s->system_root) ||
        !append(s->record_dir, SETUP_ROOT, "\\RDCHID") ||
        !append(s->install_dir, SETUP_ROOT, s->record_dir) ||
        !append(s->record_dir, SETUP_ROOT, "\\Record"))
        return 1;
    {
        /* A chosen folder (record 0050). The record stays below SystemRoot. */
        char folder[SETUP_FOLDER];
        if (!real_folder_named(s, folder))
            s->folder_named = -1;
        else if (folder[0]) {
            s->folder_named = 1;
            lstrcpyA(s->install_dir, folder);
        }
    }
    return 0;
}

int real_folder_named(const struct real_system *s, char folder[SETUP_FOLDER])
{
    char value[SETUP_FOLDER + 1];
    DWORD type = 0, size = sizeof(value) - 1;
    HKEY key;
    LONG status;

    folder[0] = 0;
    /* 0x100: the native view, from a 32-bit Setup on 64-bit Windows. */
    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, SETUP_FOLDER_KEY, 0,
                           KEY_QUERY_VALUE | (s->arch == ARCH_AMD64 && s->os_major >= 5 ? 0x100 : 0), &key);
    if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND)
        return 1;
    if (status != ERROR_SUCCESS)
        return 0;
    status = RegQueryValueExA(key, SETUP_FOLDER_VALUE, NULL, &type, (LPBYTE)value, &size);
    RegCloseKey(key);
    if (status == ERROR_FILE_NOT_FOUND)
        return 1;
    if (status != ERROR_SUCCESS)
        return 0;
    value[size] = 0;
    /* Setup judges the rest of it (portdir.c). */
    if (type != REG_SZ || lstrlenA(value) < 4 || lstrlenA(value) > SETUP_FOLDER_LONGEST || value[1] != ':' ||
        value[2] != '\\')
        return 0;
    lstrcpyA(folder, value);
    return 1;
}


/* NT 4.0 TSE has per-session namespaces with a shared Global namespace.
 * ProductSuite is used by the Settings store to select the same scope. */
static int lock_global(const struct real_system *s)
{
    HKEY key;
    LONG status;
    DWORD type, size;
    char suites[512];
    unsigned i;

    if (s->os_major != 4)
        return s->os_major >= 5;
    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE,
        "SYSTEM\\CurrentControlSet\\Control\\ProductOptions", 0, KEY_QUERY_VALUE, &key);
    if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND)
        return 0;
    if (status != ERROR_SUCCESS)
        return -1;
    size = sizeof(suites);
    status = RegQueryValueExA(key, "ProductSuite", NULL, &type, (LPBYTE)suites, &size);
    if (RegCloseKey(key) != ERROR_SUCCESS)
        return -1;
    if (status == ERROR_FILE_NOT_FOUND)
        return 0;
    if (status != ERROR_SUCCESS || type != REG_MULTI_SZ || size > sizeof(suites))
        return -1;
    if (!size)
        return 0;
    if (size < 2 || suites[size - 1] || suites[size - 2])
        return -1;
    for (i = 0; i < size - 1 && suites[i]; i += lstrlenA(suites + i) + 1)
        if (!lstrcmpiA(suites + i, "Terminal Server"))
            return 1;
    return i == size - 1 || (i == 0 && size == 2) ? 0 : -1;
}

static int trusted_setup_mutex(HANDLE handle, PSID system, PSID admins)
{
    DWORD descriptor[128], needed;
    BOOL present, defaulted;
    PACL acl;
    PSID owner;
    unsigned i, trustees = 0;

    if (!GetKernelObjectSecurity(handle, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                 descriptor, sizeof(descriptor), &needed) ||
        !GetSecurityDescriptorOwner(descriptor, &owner, &defaulted) || !owner ||
        !IsValidSid(owner) || !(EqualSid(owner, admins) || EqualSid(owner, system)) ||
        !GetSecurityDescriptorDacl(descriptor, &present, &acl, &defaulted) ||
        !present || !acl || !IsValidAcl(acl) || acl->AceCount != 2)
        return 0;
    for (i = 0; i < 2; ++i) {
        ACCESS_ALLOWED_ACE *ace;
        PSID sid;
        if (!GetAce(acl, i, (void **)&ace) ||
            ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE || ace->Header.AceFlags ||
            ace->Mask != MUTEX_ALL_ACCESS ||
            ace->Header.AceSize < FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + 8)
            return 0;
        sid = &ace->SidStart;
        if (!IsValidSid(sid) || GetLengthSid(sid) > ace->Header.AceSize -
            (DWORD)FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart))
            return 0;
        if (EqualSid(sid, system))
            trustees |= 1;
        if (EqualSid(sid, admins))
            trustees |= 2;
    }
    return trustees == 3;
}

static HANDLE create_setup_mutex(const char *name, int *existed)
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID system = NULL, admins = NULL;
    SECURITY_ATTRIBUTES attributes;
    SECURITY_DESCRIPTOR descriptor;
    DWORD space[32];
    PACL acl = (PACL)space;
    HANDLE handle = NULL;

    if (AllocateAndInitializeSid(&nt, 1, SECURITY_LOCAL_SYSTEM_RID,
            0, 0, 0, 0, 0, 0, 0, &system) &&
        AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admins) &&
        InitializeAcl(acl, sizeof(space), ACL_REVISION) &&
        AddAccessAllowedAce(acl, ACL_REVISION, MUTEX_ALL_ACCESS, system) &&
        AddAccessAllowedAce(acl, ACL_REVISION, MUTEX_ALL_ACCESS, admins) &&
        InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) &&
        SetSecurityDescriptorOwner(&descriptor, admins, FALSE) &&
        SetSecurityDescriptorDacl(&descriptor, TRUE, acl, FALSE)) {
        attributes.nLength = sizeof(attributes);
        attributes.lpSecurityDescriptor = &descriptor;
        attributes.bInheritHandle = FALSE;
        handle = CreateMutexA(&attributes, FALSE, name);
        *existed = handle && GetLastError() == ERROR_ALREADY_EXISTS;
        if (*existed && !trusted_setup_mutex(handle, system, admins)) {
            CloseHandle(handle);
            handle = NULL;
        }
    }
    if (admins)
        FreeSid(admins);
    if (system)
        FreeSid(system);
    return handle;
}

/* A handle that is there once on the whole PC, for as long as this process
 * or a child that inherited it runs. NULL when another one has it. */
void *real_setup_claim(const struct real_system *s)
{
    int global = lock_global(s), existed = 0;
    HANDLE mutex;
    if (global < 0)
        return NULL;
    mutex = create_setup_mutex(global ? "Global\\RDCNTDriverHost" : "RDCNTDriverHost", &existed);
    if (mutex && existed) {
        CloseHandle(mutex);
        mutex = NULL;
    }
    return mutex;
}

enum setup_status real_lock(void *ctx)
{
    struct real_system *s = ctx;
    HANDLE mutex;
    DWORD waited;
    int global, existed;

    if (s->lock)
        return PORT_CONFLICT;
    global = lock_global(s);
    if (global < 0)
        return PORT_FAILURE;
    mutex = create_setup_mutex(global ? "Global\\RDCNTSetup" : "RDCNTSetup", &existed);
    if (!mutex)
        return PORT_FAILURE;
    waited = WaitForSingleObject(mutex, 0);
    /* A pending lock result transfers ownership and requires record inspection.
     * The Settings caller is owed by the 5.7 RDC WinHID Settings slice. */
    if (waited == WAIT_OBJECT_0 || waited == WAIT_ABANDONED) {
        s->lock = mutex;
        return waited == WAIT_ABANDONED ? PORT_PENDING : PORT_OK;
    }
    /* A conflict is reported only when the temporary handle is gone. */
    if (!CloseHandle(mutex))
        return PORT_FAILURE;
    return waited == WAIT_TIMEOUT ? PORT_CONFLICT : PORT_FAILURE;
}

/* Nonzero when both the release and the close succeeded or no lock was held. */
int real_unlock_checked(struct real_system *s)
{
    int ok = 1;
    if (s->lock) {
        ok = ReleaseMutex(s->lock) != 0;
        if (!CloseHandle(s->lock))
            ok = 0;
        s->lock = NULL;
    }
    return ok;
}

void real_unlock(void *ctx)
{
    (void)real_unlock_checked(ctx);
}

void real_close(struct real_system *s)
{
    real_unlock(s);
}
#endif
