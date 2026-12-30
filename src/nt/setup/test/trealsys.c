/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <wchar.h>
#include <string.h>
#include "../realsys.h"

#ifndef REAL_SYS_HOST_TEST
#include <windows.h>

static DWORD test_version;
static const wchar_t *configured_shell;
static int progman_window, tray_window;
static DWORD shell_type = REG_SZ;
static int terminal_suite;
static LONG WINAPI fake_product_key(HKEY base, LPCSTR name, DWORD options,
                                    REGSAM access, PHKEY key)
{
    (void)base;
    (void)name;
    (void)options;
    (void)access;
    *key = (HKEY)1;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_product_value(HKEY key, LPCSTR name, LPDWORD reserved,
                                     LPDWORD type, LPBYTE data, LPDWORD bytes)
{
    static const char suite[] = "Terminal Server\0";
    (void)key;
    (void)name;
    (void)reserved;
    if (!terminal_suite)
        return ERROR_FILE_NOT_FOUND;
    if (*bytes < sizeof(suite))
        return ERROR_MORE_DATA;
    *bytes = sizeof(suite);
    *type = REG_MULTI_SZ;
    memcpy(data, suite, sizeof(suite));
    return ERROR_SUCCESS;
}

static DWORD WINAPI fake_version(void)
{
    return test_version;
}

static const wchar_t *windows_directory = L"C:\\WINNT";
static UINT WINAPI fake_windows_directory(LPWSTR out, UINT cap)
{
    (void)cap;
    wcscpy(out, windows_directory);
    return (UINT)wcslen(out);
}

static DWORD WINAPI fake_module_file(HMODULE module, LPWSTR out, DWORD cap)
{
    (void)module;
    (void)cap;
    wcscpy(out, L"C:\\Media\\SETUP.EXE");
    return (DWORD)wcslen(out);
}

static BOOL WINAPI fake_volume(LPCSTR root, LPSTR label, DWORD label_size,
                               LPDWORD serial, LPDWORD max_name, LPDWORD flags,
                               LPSTR fs, DWORD fs_size)
{
    (void)root; (void)label; (void)label_size; (void)serial;
    (void)max_name; (void)flags; (void)fs; (void)fs_size;
    return FALSE;
}

LONG WINAPI fake_open_key(HKEY base, LPCWSTR name, DWORD options,
                          REGSAM access, PHKEY key)
{
    (void)options;
    if (base != HKEY_LOCAL_MACHINE || access != KEY_QUERY_VALUE ||
        wcscmp(name, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon"))
        return ERROR_ACCESS_DENIED;
    *key = (HKEY)1;
    return ERROR_SUCCESS;
}

LONG WINAPI fake_query_value(HKEY key, LPCWSTR name, LPDWORD reserved,
                            LPDWORD type, LPBYTE data, LPDWORD bytes)
{
    DWORD size;
    (void)reserved;
    if (key != (HKEY)1 || wcscmp(name, L"Shell") || !configured_shell)
        return ERROR_FILE_NOT_FOUND;
    size = ((DWORD)wcslen(configured_shell) + 1) * sizeof(wchar_t);
    if (size > *bytes)
        return ERROR_MORE_DATA;
    wcscpy((wchar_t *)data, configured_shell);
    *type = shell_type;
    *bytes = size;
    return ERROR_SUCCESS;
}

LONG WINAPI fake_close_key(HKEY key)
{
    return key == (HKEY)1 ? ERROR_SUCCESS : ERROR_INVALID_HANDLE;
}

HWND WINAPI fake_find_window(LPCSTR cls, LPCSTR title)
{
    if (title)
        return NULL;
    if (!strcmp(cls, "Progman"))
        return progman_window ? (HWND)1 : NULL;
    if (!strcmp(cls, "Shell_TrayWnd"))
        return tray_window ? (HWND)2 : NULL;
    return NULL;
}


static const char *mutex_name;
static int mutex_security;
static DWORD mutex_wait;
static unsigned mutex_aces, mutex_trustees;
static int mutex_inaccessible, mutex_existing, mutex_bad_owner, mutex_bad_dacl;
static unsigned mutex_reads;

static BOOL WINAPI fake_mutex_security(HANDLE handle, SECURITY_INFORMATION requested,
                                      PSECURITY_DESCRIPTOR out, DWORD length, LPDWORD needed)
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    SECURITY_DESCRIPTOR descriptor;
    DWORD storage[32];
    PACL acl = (PACL)storage;
    PSID system = NULL, admin = NULL;
    BOOL ok = FALSE;
    (void)handle;
    ++mutex_reads;
    if (requested == (OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION) &&
        AllocateAndInitializeSid(&nt, 1, SECURITY_LOCAL_SYSTEM_RID,
            0, 0, 0, 0, 0, 0, 0, &system) &&
        AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admin) &&
        InitializeAcl(acl, sizeof(storage), ACL_REVISION) &&
        AddAccessAllowedAce(acl, ACL_REVISION, MUTEX_ALL_ACCESS, system) &&
        AddAccessAllowedAce(acl, ACL_REVISION, MUTEX_ALL_ACCESS, admin) &&
        InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) &&
        SetSecurityDescriptorOwner(&descriptor,
            admin, FALSE) &&
        SetSecurityDescriptorDacl(&descriptor, TRUE, mutex_bad_dacl ? NULL : acl, FALSE)) {
        if (mutex_bad_owner)
            *GetSidSubAuthority(admin, 1) = DOMAIN_ALIAS_RID_USERS;
        *needed = length;
        ok = MakeSelfRelativeSD(&descriptor, out, needed);
    }
    if (admin)
        FreeSid(admin);
    if (system)
        FreeSid(system);
    return ok;
}

static HANDLE WINAPI fake_mutex(LPSECURITY_ATTRIBUTES sa, BOOL owner, LPCSTR name)
{
    BOOL present, defaulted;
    PACL acl;
    (void)owner;
    mutex_name = name;
    mutex_security = sa != NULL;
    mutex_aces = 0;
    mutex_trustees = 0;
    if (sa && GetSecurityDescriptorDacl(sa->lpSecurityDescriptor, &present, &acl, &defaulted) &&
        present && acl) {
        unsigned i;
        const SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
        mutex_aces = acl->AceCount;
        for (i = 0; i < mutex_aces; ++i) {
            ACCESS_ALLOWED_ACE *ace;
            PSID sid;
            if (!GetAce(acl, i, (void **)&ace) || ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE ||
                ace->Header.AceFlags || ace->Mask != MUTEX_ALL_ACCESS)
                continue;
            sid = &ace->SidStart;
            if (!IsValidSid(sid) ||
                memcmp(GetSidIdentifierAuthority(sid), &nt, sizeof(nt)))
                continue;
            if (*GetSidSubAuthorityCount(sid) == 1 &&
                *GetSidSubAuthority(sid, 0) == SECURITY_LOCAL_SYSTEM_RID)
                mutex_trustees |= 1;
            if (*GetSidSubAuthorityCount(sid) == 2 &&
                *GetSidSubAuthority(sid, 0) == SECURITY_BUILTIN_DOMAIN_RID &&
                *GetSidSubAuthority(sid, 1) == DOMAIN_ALIAS_RID_ADMINS)
                mutex_trustees |= 2;
        }
    }
    SetLastError(mutex_existing ? ERROR_ALREADY_EXISTS : ERROR_SUCCESS);
    return mutex_inaccessible ? NULL : (HANDLE)1;
}

static DWORD WINAPI fake_wait(HANDLE handle, DWORD timeout)
{
    (void)handle;
    (void)timeout;
    return mutex_wait;
}

/* Release and close results of the fake mutex handle, injected apart. */
static int release_fails, close_fails;
static unsigned releases, closes;

static BOOL WINAPI fake_release(HANDLE handle)
{
    (void)handle;
    ++releases;
    return !release_fails;
}

static BOOL WINAPI fake_close(HANDLE handle)
{
    if (handle != (HANDLE)1)
        return CloseHandle(handle);
    ++closes;
    return !close_fails;
}

/* What RtlGetVersion names, as major * 256 + minor; 0: there is none, as
 * on NT 3.1 to 4.0. */
static unsigned running_version;
static LONG WINAPI fake_running_version(OSVERSIONINFOW *version)
{
    version->dwMajorVersion = running_version >> 8;
    version->dwMinorVersion = running_version & 255;
    version->dwBuildNumber = 19045;
    return 0;
}
static FARPROC WINAPI fake_proc(HMODULE module, LPCSTR name)
{
    if (!strcmp(name, "RtlGetVersion"))
        return running_version ? (FARPROC)fake_running_version : NULL;
    return GetProcAddress(module, name);
}

#define GetProcAddress fake_proc
#define CreateMutexA fake_mutex
#define WaitForSingleObject fake_wait
#define ReleaseMutex fake_release
#define CloseHandle fake_close
#define GetKernelObjectSecurity fake_mutex_security
#define GetVersion fake_version
#define GetWindowsDirectoryW fake_windows_directory
#define GetModuleFileNameW fake_module_file
#define GetVolumeInformationA fake_volume
#define RegOpenKeyExA fake_product_key
#define RegQueryValueExA fake_product_value
#define RegOpenKeyExW fake_open_key
#define RegQueryValueExW fake_query_value
#define RegCloseKey fake_close_key
#define FindWindowA fake_find_window
#ifndef TEST_SYSTEM_SOURCE
#define TEST_SYSTEM_SOURCE "../realsys.c"
#endif
#include TEST_SYSTEM_SOURCE
#endif

static unsigned failures;
#define CHECK(expr) do { \
    if (!(expr)) { \
        printf("FAIL line %d: %s\n", __LINE__, #expr); \
        ++failures; \
    } \
} while (0)

static void version(unsigned long expected_major, unsigned long expected_minor,
                    unsigned long expected_build, enum setup_os expected_os)
{
    unsigned long major, minor, build;
    enum setup_os os;
    unsigned long packed = (expected_build << 16) |
                           (expected_minor << 8) | expected_major;

    CHECK(real_nt_version(packed, &major, &minor, &build, &os));
    CHECK(major == expected_major && minor == expected_minor &&
          build == expected_build && os == expected_os);
}

#ifndef REAL_SYS_HOST_TEST
/* A compatibility mode names an earlier Windows than the running one. */
static void compatibility_modes(void)
{
    static const struct {
        enum setup_family family;
        unsigned named_major, named_minor, running, major, minor;
        enum setup_os os;
    } cases[] = {
        { SETUP_NT34, 4, 0, 0x0A00, 6, 2, OS_OTHER },
        { SETUP_NT34, 4, 0, 0x0601, 6, 1, OS_OTHER },
        { SETUP_NT34, 4, 0, 0x0501, 5, 1, OS_OTHER },
        { SETUP_NT34, 4, 0, 0, 4, 0, OS_NT40 },        /* NT 4.0 itself */
        { SETUP_NT34, 6, 1, 0x0A00, 6, 2, OS_OTHER },
        { SETUP_NT_X86, 6, 1, 0x0A00, 6, 2, OS_OTHER },
        { SETUP_NT_X86, 5, 1, 0x0603, 6, 2, OS_OTHER },
        { SETUP_NT_X86, 5, 1, 0x0601, 5, 1, OS_OTHER }, /* not newer than 7 */
        { SETUP_NT_X86, 4, 0, 0x0A00, 4, 0, OS_NT40 }   /* refused by that name */
    };
    DWORD before = test_version;
    struct real_system r;
    unsigned i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        test_version = (1381UL << 16) | (cases[i].named_minor << 8) | cases[i].named_major;
        running_version = cases[i].running;
        real_open(&r, cases[i].family);
        CHECK(r.os_major == cases[i].major && r.os_minor == cases[i].minor && r.os == cases[i].os);
    }
    running_version = 0;
    test_version = before;
}

static void shell_detection(void)
{
    struct real_system r;

    test_version = (1381UL << 16) | 4;
    configured_shell = L"PROGMAN.EXE";
    progman_window = 1;
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_PROGRAM_MANAGER);
    /* As NT 3.1 has it. */
    configured_shell = L"progman,wowexec";
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_PROGRAM_MANAGER);
    configured_shell = L"progman.exe, wowexec";
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_PROGRAM_MANAGER);
    configured_shell = L"progman2.exe";
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
    configured_shell = L"custom.exe,progman.exe";
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
    configured_shell = L"PROGMAN.EXE";
    progman_window = 0;
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
    tray_window = 1;
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
    configured_shell = L"Explorer.exe";
    progman_window = 1;
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_START_MENU);
    /* From NT 4.0 RunOnce there is no taskbar yet. */
    tray_window = 0;
    {
        DWORD version = test_version;
        test_version = (1381UL << 16) | 4;
        CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_START_MENU);
        test_version = (1057UL << 16) | (51UL << 8) | 3;
        CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
        test_version = version;
    }
    tray_window = 1;
    configured_shell = L"custom.exe";
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
    configured_shell = NULL;
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
    configured_shell = L"Explorer.exe";
    shell_type = REG_BINARY;
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
    test_version = (1057UL << 16) | (51UL << 8) | 3;
    CHECK(!real_open(&r, SETUP_NT34) && r.shell == SHELL_UNKNOWN);
}
#endif

#ifndef REAL_SYS_HOST_TEST
/* A conflict and a successful unlock each need every API result. */
static void lock_results(struct real_system *r)
{
    unsigned closed;
    memset(r, 0, sizeof(*r));
    r->os_major = 5;
    mutex_existing = 0;
    mutex_wait = WAIT_TIMEOUT;
    closed = closes;
    CHECK(real_lock(r) == PORT_CONFLICT && !r->lock && closes == closed + 1);
    close_fails = 1;
    CHECK(real_lock(r) == PORT_FAILURE && !r->lock);
    close_fails = 0;

    mutex_wait = WAIT_OBJECT_0;
    CHECK(real_unlock_checked(r));
    CHECK(real_lock(r) == PORT_OK && r->lock);
    releases = closes = 0;
    CHECK(real_unlock_checked(r) && !r->lock && releases == 1 && closes == 1);
    CHECK(real_lock(r) == PORT_OK && r->lock);
    release_fails = 1;
    CHECK(!real_unlock_checked(r) && !r->lock && releases == 2 && closes == 2);
    release_fails = 0;
    CHECK(real_lock(r) == PORT_OK && r->lock);
    close_fails = 1;
    CHECK(!real_unlock_checked(r) && !r->lock && releases == 3 && closes == 3);
    CHECK(real_lock(r) == PORT_OK && r->lock);
    release_fails = 1;
    CHECK(!real_unlock_checked(r) && !r->lock && releases == 4 && closes == 4);
    release_fails = close_fails = 0;
}
#endif

int main(void)
{
    unsigned long major, minor, build;
    enum setup_os os;
    wchar_t path[SETUP_ROOT];

    version(3, 10, 511, OS_NT31);
    version(3, 50, 807, OS_NT35);
    version(3, 51, 1057, OS_NT351);
    version(4, 0, 1381, OS_NT40);
    version(5, 0, 2195, OS_OTHER);
    version(5, 2, 3790, OS_OTHER);
    version(6, 1, 7601, OS_OTHER);
    CHECK(!real_nt_version(0x80000a04UL, &major, &minor, &build, &os));

    CHECK(real_canonical_path(L"c:/WINNT//system32/.././", path, SETUP_ROOT));
    CHECK(!wcscmp(path, L"C:\\WINNT"));
    CHECK(real_canonical_path(L"e:\\pkg\\..\\", path, SETUP_ROOT));
    CHECK(!wcscmp(path, L"E:\\"));
    CHECK(real_canonical_path(L"//server/share/pkg/../SETUP.EXE", path, SETUP_ROOT));
    CHECK(!wcscmp(path, L"\\\\server\\share\\SETUP.EXE"));
    CHECK(!real_canonical_path(L"C:relative", path, SETUP_ROOT));
    CHECK(!real_canonical_path(L"\\relative", path, SETUP_ROOT));
    CHECK(!real_canonical_path(L"C:\\..\\WINNT", path, SETUP_ROOT));
    CHECK(!real_canonical_path(L"\\\\server\\share\\..", path, SETUP_ROOT));
    CHECK(!real_canonical_path(L"\\\\server", path, SETUP_ROOT));
    CHECK(!real_canonical_path(L"\\\\?\\C:\\WINNT", path, SETUP_ROOT));
    CHECK(!real_canonical_path(L"C:\\WINNT.", path, SETUP_ROOT));
    CHECK(!real_canonical_path(L"C:\\WINNT", path, 8));
    CHECK(real_canonical_path(L"C:\\WINNT", path, 9));
#ifndef REAL_SYS_HOST_TEST
    shell_detection();
    compatibility_modes();
    {
        /* No ANSI code page has all three letters, so the ANSI path would
         * name another folder. */
        struct real_system r;
        windows_directory = L"C:\\W\x0416\x05d0\x3042";
        CHECK(real_open(&r, SETUP_NT34) == 1);
        windows_directory = L"C:\\WINNT";
        CHECK(!real_open(&r, SETUP_NT34) && !strcmp(r.system_root, "C:\\WINNT"));
    }
    {
        struct real_system r;
        (void)fake_mutex_security;
        memset(&r, 0, sizeof(r));
        r.os_major = 5;
        mutex_wait = WAIT_ABANDONED;
        CHECK(real_lock(&r) == PORT_PENDING && r.lock);
        CHECK(!strcmp(mutex_name, "Global\\RDCNTSetup") && mutex_security && mutex_aces == 2 &&
              mutex_trustees == 3);
        r.lock = NULL;
        mutex_existing = 1;
        mutex_wait = WAIT_OBJECT_0;
        mutex_bad_dacl = 1;
        CHECK(real_lock(&r) != PORT_OK && !r.lock);
        r.lock = NULL;
        mutex_bad_dacl = 0;
        mutex_bad_owner = 1;
        CHECK(real_lock(&r) != PORT_OK && !r.lock);
        r.lock = NULL;
        mutex_bad_owner = 0;
        CHECK(real_lock(&r) == PORT_OK && r.lock && mutex_reads == 3);
        r.lock = NULL;
        mutex_existing = 0;
        r.os_major = 4;
        mutex_inaccessible = 1;
        CHECK(real_lock(&r) != PORT_OK && !r.lock);
        CHECK(!strcmp(mutex_name, "RDCNTSetup"));
        terminal_suite = 1;
        CHECK(real_lock(&r) != PORT_OK && !r.lock);
        CHECK(!strcmp(mutex_name, "Global\\RDCNTSetup"));
        mutex_inaccessible = 0;
        mutex_wait = WAIT_TIMEOUT;
        CHECK(real_lock(&r) != PORT_OK && !r.lock);
        lock_results(&r);
    }
#endif
    printf("Real system helper failures: %u\n", failures);
    return failures != 0;
}
