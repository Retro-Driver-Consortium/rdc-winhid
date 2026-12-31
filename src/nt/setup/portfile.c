/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <stddef.h>
#include "setupreal.h"
#include "progdir.h"
#include "facthash.h"
#include "../../core/store/receipt.h"

#define TOKEN_SIZE 40
#define REPARSE 0x400
#define OPEN_REPARSE 0x00200000
#define SPECIAL (FILE_ATTRIBUTE_DIRECTORY | REPARSE | 0x4800)
#define PRIVATE_ACCESS (FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | \
                        FILE_DELETE_CHILD | DELETE | WRITE_DAC | WRITE_OWNER)
#define SEC (OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION)
#define QUEUE_KEY "SYSTEM\\CurrentControlSet\\Control\\Session Manager"
#define QUEUE_VALUE L"PendingFileRenameOperations"
#define QUEUE_SUBKEY QUEUE_KEY "\\FileRenameOperations"
typedef BOOL (WINAPI *move_fn)(LPCSTR, LPCSTR, DWORD);
typedef BOOL (WINAPI *security_get)(LPCSTR, SECURITY_INFORMATION,
                                    PSECURITY_DESCRIPTOR, DWORD, LPDWORD);
typedef BOOL (WINAPI *handle_security_get)(HANDLE, SECURITY_INFORMATION,
                                           PSECURITY_DESCRIPTOR, DWORD, LPDWORD);
typedef BOOL (WINAPI *handle_security_set)(HANDLE, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR);
/* winnt.h of the later SDKs: the mandatory label and the NT 5.x
 * protection requests that accompany a DACL or SACL write. */
#define LABEL_SECURITY 0x00000010UL
#define PROTECTED_DACL 0x80000000UL
#define PROTECTED_SACL 0x40000000UL
#define UNPROTECTED_DACL 0x20000000UL
#define UNPROTECTED_SACL 0x10000000UL
#define TOKEN_VERSION 3

static void clear_bytes(void *out, DWORD n)
{
    unsigned char *p = out;
    while (n--)
        *p++ = 0;
}

static int equal_bytes(const void *a, const void *b, DWORD n)
{
    const unsigned char *x = a, *y = b;
    while (n--)
        if (*x++ != *y++)
            return 0;
    return 1;
}

static char upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

static int relative_name(const char *p, unsigned limit)
{
    unsigned i, n = 0, stem = 0;
    char name[5];
    for (i = 0; i < limit; ++i) {
        char c = upper(p[i]);
        if (!c || c == '\\') {
            if (!n || (stem && n == stem + 1))
                return 0;
            if (!stem)
                stem = n;
            if (stem <= 4) {
                name[stem] = 0;
                if (!lstrcmpA(name, "CON") || !lstrcmpA(name, "PRN") ||
                    !lstrcmpA(name, "AUX") || !lstrcmpA(name, "NUL") ||
                    (stem == 4 && name[3] >= '0' && name[3] <= '9' &&
                     (equal_bytes(name, "COM", 3) || equal_bytes(name, "LPT", 3))))
                    return 0;
            }
            if (!c)
                return 1;
            n = stem = 0;
            continue;
        }
        if (c == '.' && n && !stem)
            stem = n;
        else if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
                 c != '_' && c != '-')
            return 0;
        if (n < 4)
            name[n] = c;
        ++n;
    }
    return 0;
}

static int missing(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

static int join(char *out, const char *dir, const char *leaf)
{
    int n = lstrlenA(dir);
    if (n < 3 || dir[1] != ':' || dir[2] != '\\' ||
        n + lstrlenA(leaf) + 2 > SETUP_ROOT)
        return 0;
    lstrcpyA(out, dir);
    if (out[n - 1] != '\\')
        lstrcatA(out, "\\");
    lstrcatA(out, leaf);
    return 1;
}

static int parents(char *path, int create)
{
    unsigned i;
    DWORD attrs, error;
    for (i = 3; path[i]; ++i) {
        if (path[i] != '\\')
            continue;
        path[i] = 0;
        if (create)
            CreateDirectoryA(path, NULL);
        attrs = GetFileAttributesA(path);
        error = GetLastError();
        path[i] = '\\';
        if (attrs == (DWORD)-1)
            return !create && missing(error);
        if (!(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & REPARSE))
            return 0;
    }
    return 1;
}

/* NT security descriptors, ACLs and SIDs use the public Win32 layouts. */
struct private_sid {
    BYTE revision, count;
    SID_IDENTIFIER_AUTHORITY authority;
    DWORD sub[2];
};

static const struct private_sid system_sid = { 1, 1, { { 0, 0, 0, 0, 0, 5 } }, { 18, 0 } };
static const struct private_sid admin_sid = { 1, 2, { { 0, 0, 0, 0, 0, 5 } }, { 32, 544 } };

static const struct private_sid users_sid = { 1, 2, { { 0, 0, 0, 0, 0, 5 } }, { 32, 545 } };

static const struct private_sid interactive_sid = { 1, 1, { { 0, 0, 0, 0, 0, 5 } }, { 4, 0 } };
#define DISPOSITION_ACL 2
#define DISPOSITION_ACCESS FILE_GENERIC_READ
#define CALIBRATION_ACL 3
#define WITNESS_PARENT "HARDWARE"
#define CALIBRATION_KEY "RDCWinHidCalibrationWitness"
#define SETUP_BOOT_KEY "RDCWinHidSetupBoot"

#define PARENT_ACCESS (FILE_GENERIC_READ | FILE_GENERIC_EXECUTE)

struct private_acl {
    ACL acl;
    ACE_HEADER system_header;
    DWORD system_mask;
    BYTE system[12];
    ACE_HEADER admin_header;
    DWORD admin_mask;
    struct private_sid administrators;
    ACE_HEADER users_header;
    DWORD users_mask;
    struct private_sid users;
};

struct private_security {
    struct private_acl acl;
    SECURITY_DESCRIPTOR descriptor;
    SECURITY_ATTRIBUTES attributes;
};

static SECURITY_ATTRIBUTES *private_attributes(struct private_security *p,
                                               const struct real_system *r, int ntfs,
                                               int parent_acl)
{
    if (!ntfs)
        return NULL;
    clear_bytes(p, sizeof(*p));
    p->acl.acl.AclRevision = ACL_REVISION;
    p->acl.acl.AclSize = parent_acl ? sizeof(p->acl) :
                         offsetof(struct private_acl, users_header);
    p->acl.acl.AceCount = parent_acl ? 3 : 2;
    p->acl.system_header.AceSize = sizeof(ACE_HEADER) + sizeof(DWORD) + 12;
    p->acl.system_mask = PRIVATE_ACCESS;
    {
        const BYTE *sid = (const BYTE *)&system_sid;
        unsigned i;
        for (i = 0; i < 12; ++i)
            p->acl.system[i] = sid[i];
    }
    p->acl.admin_header.AceSize = sizeof(ACE_HEADER) + sizeof(DWORD) + 16;
    p->acl.admin_mask = PRIVATE_ACCESS;
    p->acl.administrators = admin_sid;
    if (parent_acl) {
        p->acl.users_header.AceSize = sizeof(ACE_HEADER) + sizeof(DWORD) + 16;
        p->acl.users_mask = PARENT_ACCESS;
        p->acl.users = users_sid;
    }
    if (parent_acl == DISPOSITION_ACL || parent_acl == CALIBRATION_ACL) {
        p->acl.users = interactive_sid;
        p->acl.users_header.AceSize -= sizeof(DWORD);
        p->acl.acl.AclSize -= sizeof(DWORD);
        p->acl.users_mask = DISPOSITION_ACCESS;
    }
    if (parent_acl == CALIBRATION_ACL) {
        p->acl.system_mask = KEY_ALL_ACCESS;
        p->acl.admin_mask = KEY_ALL_ACCESS;
        p->acl.users_mask = KEY_READ;
    }
    p->descriptor.Revision = SECURITY_DESCRIPTOR_REVISION;
    p->descriptor.Control = SE_DACL_PRESENT;
    if (r->os_major >= 5)
        p->descriptor.Control |= SE_DACL_PROTECTED;
    p->descriptor.Owner = (PSID)&admin_sid;
    p->descriptor.Dacl = &p->acl.acl;
    p->attributes.nLength = sizeof(p->attributes);
    p->attributes.lpSecurityDescriptor = &p->descriptor;
    return &p->attributes;
}

static int sid_principal(const BYTE *sid, DWORD len)
{
    if (len >= 12 && equal_bytes(sid, &system_sid, 12))
        return 1;
    if (len >= 16 && equal_bytes(sid, &admin_sid, 16))
        return 2;
    return 0;
}

/* NT's convert leaves every file and folder of a FAT volume in one form:
 * the Administrators group owns it, and its access list is one inherited
 * entry that gives everyone full control. */
static int converted_form(const void *data, DWORD n)
{
    static const BYTE everyone[12] = { 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0 };
    const SECURITY_DESCRIPTOR_RELATIVE *sd = data;
    const BYTE *bytes = data, *ace;
    const ACL *acl;
    if (n < sizeof(*sd) || sd->Revision != SECURITY_DESCRIPTOR_REVISION ||
        (sd->Control & (SE_SELF_RELATIVE | SE_DACL_PRESENT | SE_DACL_PROTECTED)) !=
        (SE_SELF_RELATIVE | SE_DACL_PRESENT) ||
        sd->Owner < sizeof(*sd) || sd->Owner > n ||
        sid_principal(bytes + sd->Owner, n - sd->Owner) != 2 ||
        sd->Dacl < sizeof(*sd) || sd->Dacl % sizeof(DWORD) || sd->Dacl > n - sizeof(ACL))
        return 0;
    acl = (const ACL *)(bytes + sd->Dacl);
    if (acl->AceCount != 1 || acl->AclSize < sizeof(*acl) + 20 || acl->AclSize > n - sd->Dacl)
        return 0;
    ace = (const BYTE *)(acl + 1);
    return ace[0] == ACCESS_ALLOWED_ACE_TYPE &&
           ace[1] == (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE) && ace[2] == 20 && !ace[3] &&
           (ace[4] | ((DWORD)ace[5] << 8) | ((DWORD)ace[6] << 16) | ((DWORD)ace[7] << 24)) ==
           0x001f01ffUL && /* the value of NT's own headers, not of every SDK's name */
           equal_bytes(ace + 8, everyone, 12);
}

static int converted_object(const char *path)
{
    security_get get = (security_get)real_resolve("advapi32.dll", "GetFileSecurityA", OS_NT31);
    BYTE data[256];
    DWORD n = 0;
    if (!get || !get(path, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, data,
                     sizeof(data), &n))
        return 0;
    /* NT 3.1 leaves the length of a successful read unset. */
    return converted_form(data, n && n <= sizeof(data) ? n : sizeof(data));
}

/* The system volume was FAT when Setup made its record and has since been
 * converted: the record folder and Windows' own System32 are both in the
 * converted form. Everyone may then change anything Windows runs, as on FAT,
 * so the record is trusted as it was there, and no file of this installation
 * has a descriptor of its own. A folder that another user planted is owned by
 * that user, and a record Setup made on NTFS has its private list. */
static int converted_volume;

static int volume_was_converted(const struct real_system *r)
{
    char system32[SETUP_ROOT];
    return r->family == SETUP_NT34 && (r->fs == FS_NTFS || r->fs == FS_FAT) &&
           r->system_root[0] && r->record_dir[0] &&
           lstrlenA(r->system_root) + sizeof("\\System32") <= sizeof(system32) &&
           lstrcpyA(system32, r->system_root) && lstrcatA(system32, "\\System32") &&
           converted_object(system32) && converted_object(r->record_dir);
}

static int private_descriptor(const void *data, DWORD n, int protected_dacl,
                              int parent_acl)
{
    const SECURITY_DESCRIPTOR_RELATIVE *sd = data;
    const BYTE *bytes = data, *ace;
    const ACL *acl;
    DWORD left, size, mask;
    unsigned i, principals = 0;
    unsigned principal;
    if (n < sizeof(*sd) || sd->Revision != SECURITY_DESCRIPTOR_REVISION ||
        (sd->Control & (SE_SELF_RELATIVE | SE_DACL_PRESENT)) !=
        (SE_SELF_RELATIVE | SE_DACL_PRESENT) ||
        (protected_dacl && !(sd->Control & SE_DACL_PROTECTED)) ||
        sd->Owner < sizeof(*sd) || sd->Owner > n ||
        !sid_principal(bytes + sd->Owner, n - sd->Owner) ||
        sd->Dacl < sizeof(*sd) || sd->Dacl % sizeof(DWORD) ||
        sd->Dacl > n - sizeof(ACL))
        return 0;
    acl = (const ACL *)(bytes + sd->Dacl);
    if (acl->AclSize < sizeof(*acl) || acl->AclSize > n - sd->Dacl ||
        acl->AceCount != (parent_acl ? 3 : 2))
        return 0;
    ace = (const BYTE *)(acl + 1);
    left = acl->AclSize - sizeof(*acl);
    for (i = 0; i < acl->AceCount; ++i) {
        if (left < 8 || ace[0] != ACCESS_ALLOWED_ACE_TYPE || ace[1])
            return 0;
        size = ace[2] | ((DWORD)ace[3] << 8);
        mask = ace[4] | ((DWORD)ace[5] << 8) | ((DWORD)ace[6] << 16) |
               ((DWORD)ace[7] << 24);
        if (size < 8 || size > left)
            return 0;
        principal = sid_principal(ace + 8, size - 8);
        if (parent_acl && size == 24 && equal_bytes(ace + 8, &users_sid, 16))
            principal = 4;
        if ((parent_acl == DISPOSITION_ACL || parent_acl == CALIBRATION_ACL) && size == 20 &&
            equal_bytes(ace + 8, &interactive_sid, 12))
            principal = 8;
        if (!principal || size != ((principal == 1 || principal == 8) ? 20UL : 24UL) ||
            mask != (DWORD)(parent_acl == CALIBRATION_ACL ?
                            (principal == 8 ? KEY_READ : KEY_ALL_ACCESS) :
                            principal == 8 ? DISPOSITION_ACCESS :
                            principal == 4 ? PARENT_ACCESS : PRIVATE_ACCESS))
            return 0;
        principals |= principal;
        ace += size;
        left -= size;
    }
    if (parent_acl == CALIBRATION_ACL)
        return principals == 11U && !left;
    return principals == (parent_acl == DISPOSITION_ACL ? 11U : parent_acl ? 7U : 3U);
}

static int private_volume(const char *path, int *ntfs)
{
    char root[] = "X:\\", fs[16];
    DWORD flags;
    root[0] = path[0];
    if (!GetVolumeInformationA(root, NULL, 0, NULL, NULL, &flags, fs, sizeof(fs)))
        return 0;
    *ntfs = !lstrcmpiA(fs, "NTFS");
    if (*ntfs && converted_volume) {
        *ntfs = 0;
        return 1;
    }
    return *ntfs ? (flags & FS_PERSISTENT_ACLS) != 0 :
           !(flags & FS_PERSISTENT_ACLS) &&
           (!lstrcmpiA(fs, "FAT") || !lstrcmpiA(fs, "FAT32") || !lstrcmpiA(fs, "HPFS"));
}

static int private_acl_ok(const struct real_system *r, const char *path, int ntfs,
                          int parent_acl)
{
    security_get get;
    DWORD n = 0, actual = 0;
    void *data;
    int ok;
    if (!ntfs)
        return 1;
    get = (security_get)real_resolve("advapi32.dll", "GetFileSecurityA", OS_NT31);
    if (!get || get(path, SEC, NULL, 0, &n) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || !n)
        return 0;
    data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n);
    if (!data)
        return 0;
    /* NT 3.1 leaves the length of a successful read unset; the check then
     * stays within the buffer. */
    ok = get(path, SEC, data, n, &actual) && actual <= n &&
         private_descriptor(data, actual ? actual : n, r->os_major >= 5, parent_acl);
    HeapFree(GetProcessHeap(), 0, data);
    return ok;
}

static int private_object(const struct real_system *r, const char *path, int dir, int ntfs)
{
    DWORD attrs = GetFileAttributesA(path);
    if (attrs == (DWORD)-1)
        return missing(GetLastError());
    return !(attrs & (REPARSE | 0x4800)) &&
           !!(attrs & FILE_ATTRIBUTE_DIRECTORY) == dir &&
           private_acl_ok(r, path, ntfs, 0);
}

static void parent(char *dir, const char *path);

/* Validate the application's fixed parent even when the record is absent.
 * A missing SystemRoot or other ancestor is never a creation request. */
static int record_parent_path(const struct real_system *r, char *app)
{
    char expected[SETUP_ROOT];
    DWORD attrs = GetFileAttributesA(r->system_root);
    if (attrs == (DWORD)-1 || !(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & REPARSE))
        return 0;
    if (r->provider_id[0])
        return join(app, r->system_root, SETUP_PROVIDER_DIR) &&
               join(expected, app, r->provider_id) &&
               !lstrcmpiA(expected, r->record_dir) && parents(app, 0);
    return join(app, r->system_root, "RDCHID") &&
           join(expected, app, "Record") && !lstrcmpiA(expected, r->record_dir) &&
           parents(app, 0);
}

static int record_parent_ok(const struct real_system *r, const char *app,
                            int ntfs, int create)
{
    struct private_security security;
    DWORD attrs = GetFileAttributesA(app);
    if (attrs == (DWORD)-1) {
        if (!missing(GetLastError()))
            return 0;
        if (!create)
            return 1;
        if (!CreateDirectoryA(app, private_attributes(&security, r, ntfs, 1)) &&
            GetLastError() != ERROR_ALREADY_EXISTS)
            return 0;
        attrs = GetFileAttributesA(app);
    }
    return attrs != (DWORD)-1 && (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attrs & (REPARSE | 0x4800)) && private_acl_ok(r, app, ntfs, 1);
}

static int prepare_record(struct real_system *r, char *path, int *ntfs)
{
    struct private_security security;
    char dir[SETUP_ROOT], app[SETUP_ROOT];
    DWORD attrs;
    parent(dir, path);
    if (r->provider_id[0]) {
        char outer[SETUP_ROOT];
        if (!join(outer, r->system_root, "RDCPLAT") ||
            !private_volume(path, ntfs) || !record_parent_ok(r, outer, *ntfs, 1))
            return 0;
    }
    if (!record_parent_path(r, app) || lstrcmpiA(dir, r->record_dir) ||
        !private_volume(path, ntfs) || !record_parent_ok(r, app, *ntfs, 1))
        return 0;
    attrs = GetFileAttributesA(dir);
    if (attrs == (DWORD)-1 &&
        (!missing(GetLastError()) ||
         (!CreateDirectoryA(dir, private_attributes(&security, r, *ntfs, 0)) &&
          GetLastError() != ERROR_ALREADY_EXISTS)))
        return 0;
    return parents(path, 0) && private_object(r, dir, 1, *ntfs) &&
           private_object(r, path, 0, *ntfs);
}

static int target_path(struct real_system *r, const struct setup_object *o, char *path)
{
    return (o->kind == OBJ_FILE || o->kind == OBJ_DEFERRED) && !o->value[0] &&
           relative_name(o->name, sizeof(o->name)) &&
           real_target(r, o->name, path) &&
           parents(path, 0);
}

static void parent(char *dir, const char *path)
{
    int n = lstrlenA(path);
    lstrcpyA(dir, path);
    while (n > 3 && dir[n - 1] != '\\')
        --n;
    dir[n > 3 ? n - 1 : n] = 0;
}

static int transfer(HANDLE h, void *buf, DWORD n, int write)
{
    DWORD done;
    return !n || ((write ? WriteFile(h, buf, n, &done, NULL) :
                           ReadFile(h, buf, n, &done, NULL)) && done == n);
}

static HANDLE open_file(const char *path, DWORD access)
{
    DWORD attrs = GetFileAttributesA(path);
    if (attrs == (DWORD)-1)
        return INVALID_HANDLE_VALUE;
    if (attrs & SPECIAL) {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileA(path, access, FILE_SHARE_READ, NULL,
                       OPEN_EXISTING, 0, NULL);
}

static enum setup_status flush_volume(const char *path);

/* FlushFileBuffers requires a writable handle. Flush the containing
 * volume while a read-attributes handle keeps the file in place. */
static enum setup_status flush_path(const char *path)
{
    HANDLE h = open_file(path, FILE_READ_ATTRIBUTES);
    int ok;
    if (h == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? PORT_OK : PORT_FAILURE;
    ok = flush_volume(path) == PORT_OK;
#ifdef SETUP_SAVE_RETRY
    {
        DWORD error = GetLastError();
        CloseHandle(h);
        SetLastError(error);
    }
#else
    CloseHandle(h);
#endif
    return ok ? PORT_OK : PORT_FAILURE;
}

/* The Win32 volume flush needs administrator access. FAT and HPFS lack
 * a portable directory flush, so require the volume route there too. */
static enum setup_status flush_volume(const char *path)
{
    char volume[] = "\\\\.\\X:";
    HANDLE h;
    int ok;
    if (path[1] != ':' || path[2] != '\\')
        return PORT_FAILURE;
    volume[4] = path[0];
    h = CreateFileA(volume, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    ok = FlushFileBuffers(h);
#ifdef SETUP_SAVE_RETRY
    {
        DWORD error = GetLastError();
        CloseHandle(h);
        SetLastError(error);
    }
#else
    CloseHandle(h);
#endif
    return ok ? PORT_OK : PORT_FAILURE;
}

static int delete_path(const char *path)
{
    DWORD attrs = GetFileAttributesA(path);
    return attrs == (DWORD)-1 ? missing(GetLastError()) :
           !(attrs & SPECIAL) && DeleteFileA(path);
}

static move_fn move_ex(void)
{
    return (move_fn)real_resolve("kernel32.dll", "MoveFileExA", OS_NT35);
}

static HANDLE new_temporary(struct real_system *r, const char *path, char *stage, int ntfs)
{
    struct private_security security;
    SECURITY_ATTRIBUTES *sa;
    char dir[SETUP_ROOT];
    HANDLE h;
    unsigned i, unique = (GetTickCount() ^ GetCurrentProcessId()) & 0xffff;
    parent(dir, path);
    sa = private_attributes(&security, r, ntfs, 0);
    for (i = 0; i < 32; ++i) {
        unique = (unique % 0xffff) + 1;
        if (!GetTempFileNameA(dir, "RDC", unique, stage))
            break;
        h = CreateFileA(stage, GENERIC_WRITE, FILE_SHARE_READ, sa, CREATE_NEW, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            if (private_object(r, stage, 0, ntfs))
                return h;
            CloseHandle(h);
            break;
        }
        if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS)
            break;
    }
    return INVALID_HANDLE_VALUE;
}

static HANDLE private_temporary(struct real_system *r, char *path, char *stage)
{
    int ntfs;
    return prepare_record(r, path, &ntfs) ? new_temporary(r, path, stage, ntfs) :
           INVALID_HANDLE_VALUE;
}

static int private_file_info(HANDLE h, BY_HANDLE_FILE_INFORMATION *info)
{
    return GetFileInformationByHandle(h, info) && !(info->dwFileAttributes & SPECIAL) &&
           info->nNumberOfLinks == 1;
}

/* Write a private record in place. A torn write is caught by the reader's
 * validation; the caller keeps another slot. */
static enum setup_status write_in_place(struct real_system *r, char *path,
                                        const void *buf, DWORD n)
{
    struct private_security security;
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE h;
    int ntfs, ok;
    if (!prepare_record(r, path, &ntfs))
        return PORT_FAILURE;
    h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ,
                    private_attributes(&security, r, ntfs, 0), OPEN_ALWAYS,
                    r->os_major >= 5 ? OPEN_REPARSE : 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    ok = private_file_info(h, &info) && private_object(r, path, 0, ntfs) &&
         transfer(h, (void *)buf, n, 1) &&
         SetEndOfFile(h) && FlushFileBuffers(h);
    CloseHandle(h);
    return ok ? flush_volume(path) : PORT_FAILURE;
}

static enum setup_status write_header(struct real_system *r, char *path,
                                      const void *buf, DWORD n)
{
    return n == sizeof(struct setup_header) ? write_in_place(r, path, buf, n) : PORT_FAILURE;
}

#ifdef SETUP_SAVE_RETRY
/* A second process that opens a progress slot, such as a Setup that Windows
 * started meanwhile, refuses its replacement or its flush for a moment. */
#define RECORD_TRIES 50
#define RECORD_WAIT 100

static int record_busy(struct real_system *r, unsigned call, unsigned tries)
{
    DWORD error = GetLastError();
    r->record_error = error;
    r->record_call = call;
    r->record_tries = tries;
    if ((error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED) ||
        tries >= RECORD_TRIES)
        return 0;
    Sleep(RECORD_WAIT);
    return 1;
}
#endif

static enum setup_status write_record(struct real_system *r, char *path,
                                      const void *buf, DWORD n)
{
    move_fn move = move_ex();
    HANDLE h;
    char stage[SETUP_ROOT];
    int ok;
    h = private_temporary(r, path, stage);
    if (h == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
#ifdef SETUP_SAVE_RETRY
    /* A short write sets no error of its own. */
    SetLastError(ERROR_SUCCESS);
#endif
    ok = transfer(h, (void *)buf, n, 1) && FlushFileBuffers(h);
#ifdef SETUP_SAVE_RETRY
    {
        DWORD error = GetLastError();
        CloseHandle(h);
        SetLastError(error);
    }
#else
    CloseHandle(h);
#endif
    if (ok) {
        if (move)
            ok = move(stage, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        else
            ok = r->os == OS_NT31 && flush_path(path) == PORT_OK &&
                 delete_path(path) && MoveFileA(stage, path);
    }
#ifdef SETUP_SAVE_RETRY
    if (!ok) {
        DWORD error = GetLastError();
        delete_path(stage);
        SetLastError(error);
    }
#else
    if (!ok)
        delete_path(stage);
#endif
    return ok ? PORT_OK : PORT_FAILURE;
}

static enum setup_status read_record(const char *path, void *buf, DWORD n, DWORD prefix)
{
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE h = open_file(path, GENERIC_READ);
    enum setup_status status = PORT_FAILURE;
    if (h == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? PORT_NO_CHANGE : PORT_FAILURE;
    if (private_file_info(h, &info) && !info.nFileSizeHigh) {
        if (info.nFileSizeLow == n) {
            if (transfer(h, buf, n, 0))
                status = PORT_OK;
        } else {
            /* A length conflict hands back the leading
             * version of a progress record when complete. */
            status = PORT_CONFLICT;
            if (prefix && info.nFileSizeLow >= prefix && n >= prefix &&
                !transfer(h, buf, prefix, 0))
                status = PORT_FAILURE;
        }
    }
    CloseHandle(h);
    return status;
}

static int record_path(struct real_system *r, const char *name, char *path)
{
    char app[SETUP_ROOT];
    int ntfs;
    return record_parent_path(r, app) && join(path, r->record_dir, name) &&
           parents(path, 0) && private_volume(path, &ntfs) &&
           record_parent_ok(r, app, ntfs, 0) && private_object(r, r->record_dir, 1, ntfs) &&
           private_object(r, path, 0, ntfs);
}

static DWORD crc(DWORD sum, const void *p, DWORD n);

/* The shell list is independent of the driver journal and generations. It
 * keeps two slots, each ending in a sequence and a checksum. A write goes in
 * place to the slot that does not hold the newest valid list, so an
 * interruption on any version leaves the earlier list readable and leaves
 * no staged file. Erasure drops the older slot first. */
#define SHELL_SLOT_TAIL 8

static void copy_bytes(void *out, const void *in, DWORD n)
{
    BYTE *o = out;
    const BYTE *i = in;
    while (n--)
        *o++ = *i++;
}

static int shell_slot_newer(DWORD a, DWORD b)
{
    return (long)(a - b) > 0;
}

enum setup_status real_shell_record(struct real_system *r, void *data, unsigned size,
                                    int operation)
{
    static const char *const names[2] = { "SHELL0.BIN", "SHELL1.BIN" };
    char path[2][SETUP_ROOT];
    HANDLE heap = GetProcessHeap();
    enum setup_status state[2], result = PORT_FAILURE;
    DWORD sequence[2], check, slot_size = size + SHELL_SLOT_TAIL;
    BYTE *buf;
    unsigned i;
    int newest = -1, damaged = 0;
    if (!heap || size > 0x100000 || !record_path(r, names[0], path[0]) ||
        !record_path(r, names[1], path[1]))
        return PORT_FAILURE;
    buf = HeapAlloc(heap, 0, 2 * slot_size);
    if (!buf)
        return PORT_FAILURE;
    for (i = 0; i < 2; ++i) {
        BYTE *slot = buf + i * slot_size;
        state[i] = read_record(path[i], slot, slot_size, 0);
        if (state[i] == PORT_FAILURE)
            goto done;
        if (state[i] != PORT_OK) {
            damaged |= state[i] == PORT_CONFLICT;
            continue;
        }
        copy_bytes(&sequence[i], slot + size, 4);
        copy_bytes(&check, slot + size + 4, 4);
        if (check != ~crc(MAXDWORD, slot, size + 4)) {
            state[i] = PORT_CONFLICT;
            damaged = 1;
        } else if (newest < 0 || shell_slot_newer(sequence[i], sequence[newest]))
            newest = (int)i;
    }
    if (!operation) {
        if (newest >= 0) {
            copy_bytes(data, buf + newest * slot_size, size);
            result = PORT_OK;
        } else
            result = damaged ? PORT_CONFLICT : PORT_NO_CHANGE;
    } else if (operation < 0) {
        i = newest < 0 ? 0 : 1 - newest;
        result = delete_path(path[i]) && delete_path(path[1 - i]) &&
                 flush_volume(path[0]) == PORT_OK ? PORT_OK : PORT_FAILURE;
    } else {
        BYTE *slot = buf + (newest == 0 ? slot_size : 0);
        DWORD next = newest < 0 ? 1 : sequence[newest] + 1;
        copy_bytes(slot, data, size);
        copy_bytes(slot + size, &next, 4);
        check = ~crc(MAXDWORD, slot, size + 4);
        copy_bytes(slot + size + 4, &check, 4);
        result = write_in_place(r, path[newest == 0], slot, slot_size);
    }
done:
    HeapFree(heap, 0, buf);
    return result;
}

static int store_path(struct real_system *r, enum setup_store s, char *path)
{
    static const char *names[] = {
        "PLAN.BIN", "PROG0.BIN", "PROG1.BIN", "GEN0.BIN", "GEN1.BIN",
        "HEAD0.BIN", "HEAD1.BIN", "HIDIROOT.BIN"
    };
    return (unsigned)s < sizeof(names) / sizeof(names[0]) &&
           record_path(r, names[s], path);
}

static enum setup_status store_read(void *ctx, enum setup_store s, void *buf, unsigned n)
{
    char path[SETUP_ROOT];
    return store_path(ctx, s, path) ?
           read_record(path, buf, n,
                       (DWORD)sizeof(((struct setup_progress *)0)->version)) :
           PORT_FAILURE;
}

static enum setup_status store_write(void *ctx, enum setup_store s, const void *buf, unsigned n)
{
    char path[SETUP_ROOT];
    if (!store_path(ctx, s, path))
        return PORT_FAILURE;
    if (s == STORE_HEADER0 || s == STORE_HEADER1)
        return write_header(ctx, path, buf, n);
#ifdef SETUP_SAVE_RETRY
    if (s == STORE_PROGRESS0 || s == STORE_PROGRESS1) {
        unsigned tries = 1;
        while (write_record(ctx, path, buf, n) != PORT_OK)
            if (!record_busy(ctx, 1, tries++))
                return PORT_FAILURE;
        return PORT_OK;
    }
#endif
    return write_record(ctx, path, buf, n);
}

static enum setup_status store_flush(void *ctx, enum setup_store s)
{
    char path[SETUP_ROOT];
#ifdef SETUP_SAVE_RETRY
    if (!store_path(ctx, s, path))
        return PORT_FAILURE;
    if (s == STORE_PROGRESS0 || s == STORE_PROGRESS1) {
        unsigned tries = 1;
        while (flush_path(path) != PORT_OK || flush_volume(path) != PORT_OK)
            if (!record_busy(ctx, 2, tries++))
                return PORT_FAILURE;
        return PORT_OK;
    }
    if (flush_path(path) != PORT_OK)
        return PORT_FAILURE;
#else
    if (!store_path(ctx, s, path) || flush_path(path) != PORT_OK)
        return PORT_FAILURE;
#endif
    return flush_volume(path);
}

static enum setup_status retire_route(struct real_system *r);

static enum setup_status store_erase(void *ctx, enum setup_store s)
{
    char path[SETUP_ROOT];
    /* Every plan ends here, by commit, rollback or cancellation. A plan
     * whose retirement is incomplete stays, and the close is retried. */
    if (s == STORE_PLAN && retire_route(ctx) != PORT_OK)
        return PORT_FAILURE;
    if (!store_path(ctx, s, path) || flush_path(path) != PORT_OK || !delete_path(path))
        return PORT_FAILURE;
    return flush_volume(path);
}

static int private_path(struct real_system *r, const struct setup_object *o, char *path)
{
    char name[13];
    unsigned i, n;
    if (o->kind != OBJ_FILE || o->value[0] || !relative_name(o->name, sizeof(o->name)))
        return 0;
    n = (unsigned)lstrlenA(o->name);
    if (n > 8)
        return 0;
    for (i = 0; i < n; ++i)
        if (o->name[i] == '.' || o->name[i] == '\\')
            return 0;
    lstrcpyA(name, o->name);
    lstrcatA(name, ".PVT");
    return record_path(r, name, path);
}

static enum setup_status read_private(void *ctx, const struct setup_object *o,
                                      struct setup_snapshot *s)
{
    char path[SETUP_ROOT];
    enum setup_status status;
    clear_bytes(s, sizeof(*s));
    if (!private_path(ctx, o, path))
        return PORT_FAILURE;
    status = read_record(path, s, sizeof(*s), 0);
    if (status == PORT_NO_CHANGE) {
        s->presence = STATE_ABSENT;
        return PORT_OK;
    }
    return status == PORT_OK && s->presence == STATE_PRESENT && s->length <= SETUP_DATA ?
           PORT_OK : PORT_FAILURE;
}

static enum setup_status write_private(void *ctx, const struct setup_object *o,
                                       const struct setup_snapshot *s)
{
    char path[SETUP_ROOT];
    if (!private_path(ctx, o, path))
        return PORT_FAILURE;
    if (s->presence == STATE_ABSENT) {
        if (flush_path(path) != PORT_OK || !delete_path(path))
            return PORT_FAILURE;
    } else if (s->presence != STATE_PRESENT || s->length > SETUP_DATA ||
               write_record(ctx, path, s, sizeof(*s)) != PORT_OK) {
        return PORT_FAILURE;
    }
    return flush_volume(path);
}

struct metadata {
    DWORD version, attributes, size, security;
    FILETIME created, accessed, written;
};
struct file_image {
    struct metadata meta;
    unsigned char *data, *security;
};

static void release_image(struct file_image *im)
{
    if (im->data)
        HeapFree(GetProcessHeap(), 0, im->data);
    if (im->security)
        HeapFree(GetProcessHeap(), 0, im->security);
    im->data = im->security = NULL;
}

static int alloc_image(struct file_image *im)
{
    if (im->meta.size > MAXDWORD - im->meta.security ||
        im->meta.size + im->meta.security > MAXDWORD - sizeof(im->meta))
        return 0;
    im->data = HeapAlloc(GetProcessHeap(), 0, im->meta.size + 1);
    if (im->meta.security)
        im->security = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, im->meta.security);
    return im->data && (!im->meta.security || im->security);
}

/* SE_DACL_UNTRUSTED (0x0040) and SE_SERVER_SECURITY (0x0080) only steer
 * a server's access check on a descriptor built for one request (winnt.h).
 * Neither is stored with a file, so a descriptor carrying one is not a
 * file descriptor this port can save and restore. */
#define SD_SERVER_CONTROL 0x00c0
/* SE_RM_CONTROL_VALID (winnt.h, NT 5): Sbz1 holds resource manager bits. */
#define SD_RM_CONTROL_VALID 0x4000

/* SECURITY_DESCRIPTOR_RELATIVE and the SID/ACL headers (winnt.h).
 * Offsets are DWORD-aligned and component order is unspecified. */
static DWORD security_extent(const void *buffer, DWORD limit)
{
    const SECURITY_DESCRIPTOR_RELATIVE *sd = buffer;
    const BYTE *bytes = buffer;
    DWORD at[4], end[4], size, extent = sizeof(*sd);
    unsigned i, j;

    if (limit < sizeof(*sd) || sd->Revision != SECURITY_DESCRIPTOR_REVISION ||
        !(sd->Control & SE_SELF_RELATIVE) || (sd->Control & SD_SERVER_CONTROL) ||
        (sd->Sbz1 && !(sd->Control & SD_RM_CONTROL_VALID)) ||
        (sd->Sacl && !(sd->Control & SE_SACL_PRESENT)) ||
        (sd->Dacl && !(sd->Control & SE_DACL_PRESENT)))
        return 0;
    at[0] = sd->Owner;
    at[1] = sd->Group;
    at[2] = sd->Sacl;
    at[3] = sd->Dacl;
    for (i = 0; i < 4; ++i) {
        if (!at[i]) {
            end[i] = 0;
            continue;
        }
        if ((at[i] & 3) || at[i] < sizeof(*sd) || at[i] > limit)
            return 0;
        if (i < 2) {
            const SID *sid;
            if (limit - at[i] < offsetof(SID, SubAuthority))
                return 0;
            sid = (const SID *)(bytes + at[i]);
            if (sid->Revision != SID_REVISION || sid->SubAuthorityCount > SID_MAX_SUB_AUTHORITIES)
                return 0;
            size = offsetof(SID, SubAuthority) + sizeof(DWORD) * sid->SubAuthorityCount;
        } else {
            const ACL *acl;
            if (limit - at[i] < sizeof(*acl))
                return 0;
            acl = (const ACL *)(bytes + at[i]);
            size = acl->AclSize;
            if (acl->AclRevision < MIN_ACL_REVISION || acl->AclRevision > MAX_ACL_REVISION ||
                size < sizeof(*acl) || (size & 3) ||
                acl->AceCount > (size - sizeof(*acl)) / sizeof(ACE_HEADER))
                return 0;
        }
        if (size > limit - at[i])
            return 0;
        end[i] = at[i] + size;
        for (j = 0; j < i; ++j)
            if (at[i] < end[j] && at[j] < end[i])
                return 0;
        if (end[i] > extent)
            extent = end[i];
    }
    return extent;
}

/* NTFS need not return a descriptor as it was written: NT 3.1 places the
 * owner and group first and marks a SACL present where there is none. One
 * order and one mark for "no SACL" make equal security an equal image. The
 * parts have passed security_extent. */
static int canonical_security(struct file_image *im)
{
    const SECURITY_DESCRIPTOR_RELATIVE *from = (const SECURITY_DESCRIPTOR_RELATIVE *)im->security;
    SECURITY_DESCRIPTOR_RELATIVE *to;
    BYTE *out;
    DWORD at[4], size[4], total = sizeof(*to);
    unsigned i;
    at[0] = from->Sacl;
    at[1] = from->Dacl;
    at[2] = from->Owner;
    at[3] = from->Group;
    for (i = 0; i < 4; ++i) {
        const BYTE *part = im->security + at[i];
        size[i] = !at[i] ? 0 : i < 2 ? ((const ACL *)part)->AclSize :
                  offsetof(SID, SubAuthority) + sizeof(DWORD) * ((const SID *)part)->SubAuthorityCount;
        total += size[i];
    }
    out = HeapAlloc(GetProcessHeap(), 0, total);
    if (!out)
        return 0;
    to = (SECURITY_DESCRIPTOR_RELATIVE *)out;
    *to = *from;
    if (!at[0])
        to->Control &= ~(SE_SACL_PRESENT | SE_SACL_DEFAULTED);
    total = sizeof(*to);
    for (i = 0; i < 4; ++i) {
        copy_bytes(out + total, im->security + at[i], size[i]);
        at[i] = size[i] ? total : 0;
        total += size[i];
    }
    to->Sacl = at[0];
    to->Dacl = at[1];
    to->Owner = at[2];
    to->Group = at[3];
    HeapFree(GetProcessHeap(), 0, im->security);
    im->security = out;
    im->meta.security = total;
    return 1;
}

static int read_security(HANDLE h, handle_security_get get, SECURITY_INFORMATION what,
                         struct file_image *im)
{
    DWORD capacity = im->meta.security, length;
    unsigned attempt;

    /* NT 3.1 can report a different size when reading the descriptor. */
    for (attempt = 0; attempt < 3; ++attempt) {
        length = 0;
        if (get(h, what, im->security, capacity, &length)) {
            if (length > capacity)
                return 0;
            /* NT 3.1 can leave the output length unset on success. */
            return security_extent(im->security, length ? length : capacity) &&
                   canonical_security(im);
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || length <= capacity ||
            length > MAXDWORD - sizeof(im->meta) - im->meta.size || attempt == 2)
            return 0;
        HeapFree(GetProcessHeap(), 0, im->security);
        capacity = length;
        im->security = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, capacity);
        if (!im->security)
            return 0;
    }
    return 0;
}

/* FindFirstFile reports the primary spelling even when a short alias
 * matched. Check ancestors too, before following a path through them. */
static enum setup_status exact_path(char *path)
{
    WIN32_FIND_DATAA info;
    char *p, *leaf = path + 3;
    for (p = leaf; ; ++p) {
        HANDLE find;
        char end = *p;
        if (end && end != '\\')
            continue;
        *p = 0;
        find = FindFirstFileA(path, &info);
        *p = end;
        if (find == INVALID_HANDLE_VALUE)
            return missing(GetLastError()) ? PORT_NO_CHANGE : PORT_PENDING;
        FindClose(find);
        *p = 0;
        if (lstrcmpiA(leaf, info.cFileName) || (info.dwFileAttributes & REPARSE) ||
            !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != !!end) {
            *p = end;
            return PORT_CONFLICT;
        }
        *p = end;
        if (!end)
            return PORT_OK;
        leaf = p + 1;
    }
}

/* The immediate file route is qualified on FAT and NTFS only. The private
 * record keeps its HPFS support; file effects there stay pending until
 * that filesystem has its own qualification. */
static enum setup_status route_volume(const char *path, int *ntfs)
{
    char root[] = "X:\\", fs[16];
    DWORD flags;
    root[0] = path[0];
    if (!GetVolumeInformationA(root, NULL, 0, NULL, NULL, &flags, fs, sizeof(fs)))
        return PORT_PENDING;
    *ntfs = !lstrcmpiA(fs, "NTFS");
    if (*ntfs && converted_volume) {
        *ntfs = 0;
        return PORT_OK;
    }
    if (*ntfs)
        return flags & FS_PERSISTENT_ACLS ? PORT_OK : PORT_PENDING;
    return !(flags & FS_PERSISTENT_ACLS) &&
           (!lstrcmpiA(fs, "FAT") || !lstrcmpiA(fs, "FAT32")) ? PORT_OK : PORT_PENDING;
}

/* Reading or writing a SACL needs SeSecurityPrivilege enabled, and without
 * it a SACL cannot even be seen to exist. The privilege stays enabled for
 * the Setup process. Where it cannot be enabled, NTFS file effects hold. */
static int security_privilege(void)
{
    TOKEN_PRIVILEGES enable;
    HANDLE token;
    int ok;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return 0;
    enable.PrivilegeCount = 1;
    enable.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    ok = LookupPrivilegeValueA(NULL, SE_SECURITY_NAME, &enable.Privileges[0].Luid);
    if (ok) {
        SetLastError(ERROR_SUCCESS);
        ok = AdjustTokenPrivileges(token, FALSE, &enable, 0, NULL, NULL) &&
             GetLastError() != ERROR_NOT_ALL_ASSIGNED;
    }
    CloseHandle(token);
    return ok;
}

static enum setup_status route_ready(const char *path, int *ntfs)
{
    enum setup_status status = route_volume(path, ntfs);
    return status == PORT_OK && *ntfs && !security_privilege() ? PORT_PENDING : status;
}

/* Owner, group, DACL and SACL, and the mandatory label where NT 6.x has one. */
static SECURITY_INFORMATION route_security(const struct real_system *r)
{
    return SEC | SACL_SECURITY_INFORMATION | (r->os_major >= 6 ? LABEL_SECURITY : 0);
}

#define HELD_LIMIT 16
struct held_path {
    HANDLE dir[HELD_LIMIT];
    unsigned count;
};

static void release_path(struct held_path *h)
{
    while (h->count)
        CloseHandle(h->dir[--h->count]);
}

static const char *leaf_of(const char *path)
{
    const char *p, *leaf = path;
    for (p = path; *p; ++p)
        if (*p == '\\')
            leaf = p + 1;
    return leaf;
}

/* Compare one directory entry with the spelling used to reach it. */
static enum setup_status entry_name(const char *path, int dir)
{
    WIN32_FIND_DATAA info;
    HANDLE find = FindFirstFileA(path, &info);
    if (find == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? PORT_NO_CHANGE : PORT_PENDING;
    FindClose(find);
    return lstrcmpiA(leaf_of(path), info.cFileName) || (info.dwFileAttributes & REPARSE) ||
           !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != dir ?
           PORT_CONFLICT : PORT_OK;
}

/* Open every ancestor below the volume root and keep it open without
 * delete sharing, so that none can be renamed or removed while the route
 * works below it. A rename needs DELETE on the object renamed. Each held
 * directory is then checked by handle and by its primary entry name.
 * A missing ancestor means the target is absent. */
static enum setup_status hold_path(const struct real_system *r, const char *path,
                                   struct held_path *h)
{
    char prefix[SETUP_ROOT];
    BY_HANDLE_FILE_INFORMATION info;
    enum setup_status status = PORT_OK;
    unsigned i;
    h->count = 0;
    if (!path[0] || path[1] != ':' || path[2] != '\\')
        return PORT_CONFLICT;
    for (i = 0; path[i] && status == PORT_OK; ++i) {
        HANDLE d;
        if (i + 1 >= SETUP_ROOT) {
            status = PORT_CONFLICT;
            break;
        }
        prefix[i] = path[i];
        if (i < 3 || path[i] != '\\')
            continue;
        prefix[i] = 0;
        if (h->count == HELD_LIMIT) {
            status = PORT_PENDING;
            break;
        }
        d = CreateFileA(prefix, FILE_TRAVERSE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS |
                        (r->os_major >= 5 ? OPEN_REPARSE : 0), NULL);
        if (d == INVALID_HANDLE_VALUE) {
            status = missing(GetLastError()) ? PORT_NO_CHANGE : PORT_PENDING;
            break;
        }
        h->dir[h->count++] = d;
        if (!GetFileInformationByHandle(d, &info))
            status = PORT_PENDING;
        else if (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                 (info.dwFileAttributes & REPARSE))
            status = PORT_CONFLICT;
        else if ((status = entry_name(prefix, 1)) == PORT_NO_CHANGE)
            status = PORT_PENDING;
        prefix[i] = '\\';
    }
    if (status != PORT_OK)
        release_path(h);
    return status;
}

/* With the ancestors held, open the leaf with neither write nor delete
 * sharing and check its entry again: the open handle now pins the name. */
static enum setup_status open_leaf(const struct real_system *r, const char *path,
                                   DWORD access, int ntfs, HANDLE *out)
{
    enum setup_status status = entry_name(path, 0);
    HANDLE h;
    if (status != PORT_OK)
        return status;
    if (ntfs)
        access |= READ_CONTROL | ACCESS_SYSTEM_SECURITY;
    h = CreateFileA(path, access, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                    r->os_major >= 5 ? OPEN_REPARSE : 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? PORT_NO_CHANGE : PORT_PENDING;
    status = entry_name(path, 0);
    if (status == PORT_OK) {
        *out = h;
        return PORT_OK;
    }
    CloseHandle(h);
    return status == PORT_NO_CHANGE ? PORT_PENDING : status;
}

#ifndef BACKUP_OBJECT_ID
#define BACKUP_OBJECT_ID 7
#endif
#define OBJECT_ID_SIZE 64

/* BackupRead and BackupSeek are NT 3.1 exports. Read the stream headers
 * without taking backup privileges or requesting the security stream,
 * which is read separately from the same handle. Probing one guessed
 * stream name cannot establish absence. A nonempty file must report one
 * unnamed data stream of exactly the size the handle reports. NTFS on
 * NT 5 and later gives a file an object ID once a shell link tracks it;
 * that one stream is link-tracking metadata outside the token, and it is
 * neither carried to a replacement nor restored with a saved image. Any
 * other stream, extended attributes included, is refused. */
static enum setup_status unnamed_data(HANDLE h, DWORD size)
{
    WIN32_STREAM_ID stream;
    const DWORD header = offsetof(WIN32_STREAM_ID, cStreamName);
    LPVOID context = NULL;
    DWORD count, low, high;
    int seen = 0, object_id = 0;
    enum setup_status status = PORT_PENDING;
    for (;;) {
        if (!BackupRead(h, (LPBYTE)&stream, header, &count, FALSE, FALSE, &context))
            break;
        if (!count) {
            if (seen || !size)
                status = PORT_OK;
            break;
        }
        if (count != header)
            break;
        if (stream.dwStreamId == BACKUP_OBJECT_ID && !object_id && !stream.dwStreamNameSize) {
            DWORD n = stream.Size.LowPart;
            object_id = 1;
            if (stream.Size.HighPart || n > OBJECT_ID_SIZE ||
                (n && (!BackupSeek(h, n, 0, &low, &high, &context) || low != n || high)))
                break;
            continue;
        }
        if (seen || stream.dwStreamId != BACKUP_DATA || stream.dwStreamNameSize ||
            stream.dwStreamAttributes) {
            status = PORT_CONFLICT;
            break;
        }
        seen = 1;
        if (stream.Size.HighPart || stream.Size.LowPart != size)
            break;
        if (size && (!BackupSeek(h, size, 0, &low, &high, &context) ||
                     low != size || high))
            break;
    }
    if (context && !BackupRead(h, NULL, 0, &count, TRUE, FALSE, &context))
        status = PORT_PENDING;
    if (status == PORT_OK && SetFilePointer(h, 0, NULL, FILE_BEGIN) != 0)
        status = PORT_PENDING;
    return status;
}

/* The data, streams and security all come from the one checked handle. */
static enum setup_status capture_handle(const struct real_system *r, HANDLE h, int ntfs,
                                        struct file_image *im)
{
    BY_HANDLE_FILE_INFORMATION info;
    handle_security_get get = NULL;
    SECURITY_INFORMATION what = route_security(r);
    enum setup_status status;
    int ok = 1;
    clear_bytes(im, sizeof(*im));
    if (!GetFileInformationByHandle(h, &info) || info.nFileSizeHigh || !info.nNumberOfLinks)
        return PORT_PENDING;
    if ((info.dwFileAttributes & SPECIAL) || info.nNumberOfLinks > 1)
        return PORT_CONFLICT;
    if (ntfs) {
        status = unnamed_data(h, info.nFileSizeLow);
        if (status != PORT_OK)
            return status;
        get = (handle_security_get)real_resolve("advapi32.dll", "GetKernelObjectSecurity",
                                                OS_NT31);
        ok = get && !get(h, what, NULL, 0, &im->meta.security) &&
             GetLastError() == ERROR_INSUFFICIENT_BUFFER && im->meta.security;
    }
    im->meta.version = 1;
    im->meta.attributes = info.dwFileAttributes;
    im->meta.size = info.nFileSizeLow;
    im->meta.created = info.ftCreationTime;
    im->meta.accessed = info.ftLastAccessTime;
    im->meta.written = info.ftLastWriteTime;
    ok = ok && alloc_image(im) && transfer(h, im->data, im->meta.size, 0);
    /* A descriptor that fails validation is invalid evidence, not a busy file. */
    if (ok && get && !read_security(h, get, what, im)) {
        release_image(im);
        return PORT_FAILURE;
    }
    if (!ok)
        release_image(im);
    return ok ? PORT_OK : PORT_PENDING;
}

static enum setup_status capture(const struct real_system *r, const char *path,
                                 struct file_image *im)
{
    struct held_path held;
    enum setup_status status;
    HANDLE h;
    int ntfs;
    char root[] = "X:\\";
    clear_bytes(im, sizeof(*im));
    /* The drive of a chosen folder is gone, and what was in it (record 0050). */
    root[0] = path[0];
    if (GetDriveTypeA(root) == DRIVE_NO_ROOT)
        return PORT_NO_CHANGE;
    status = route_ready(path, &ntfs);
    if (status == PORT_OK)
        status = hold_path(r, path, &held);
    if (status != PORT_OK)
        return status;
    status = open_leaf(r, path, GENERIC_READ, ntfs, &h);
    if (status == PORT_OK) {
        status = capture_handle(r, h, ntfs, im);
        CloseHandle(h);
    }
    release_path(&held);
    return status;
}

static DWORD hash(DWORD sum, const void *p, DWORD n)
{
    const unsigned char *in = p;
    while (n--)
        sum = (sum ^ *in++) * 16777619UL;
    return sum;
}

static DWORD crc(DWORD sum, const void *p, DWORD n)
{
    const unsigned char *in = p;
    unsigned bit;
    while (n--) {
        sum ^= *in++;
        for (bit = 0; bit < 8; ++bit)
            sum = (sum >> 1) ^ ((sum & 1) ? 0xedb88320UL : 0);
    }
    return sum;
}

static void encode_word(unsigned char *out, DWORD value)
{
    unsigned i;
    for (i = 0; i < 4; ++i)
        out[i] = (unsigned char)(value >> (8 * i));
}

static DWORD decode_word(const unsigned char *p)
{
    return (DWORD)p[0] | ((DWORD)p[1] << 8) |
           ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24);
}

static DWORD object_key(const struct setup_object *o)
{
    DWORD seed = 2166136261UL;
    const char *p;
    for (p = o->name; *p; ++p) {
        char c = upper(*p);
        seed = hash(seed, &c, 1);
    }
    return seed;
}

/* Version 3 tokens carry the SACL, and the label where one exists. */
static void token(const struct setup_object *o, const struct file_image *im,
                  struct setup_snapshot *s)
{
    struct fact_hash sha;
    DWORD key = object_key(o);
    clear_bytes(s, sizeof(*s));
    s->presence = STATE_PRESENT;
    s->type = SETUP_BACKUP;
    s->length = TOKEN_SIZE;
    encode_word(s->bytes, TOKEN_VERSION);
    encode_word(s->bytes + 4, key);
    hash_begin(&sha);
    hash_add(&sha, s->bytes, 8);
    /* The times are saved with the undo image and put back, but they are no
     * part of the identity. Reading changes the last access, and FAT keeps
     * a coarser time than the one NT 3.51 reports until the next restart. */
    hash_add(&sha, &im->meta, offsetof(struct metadata, created));
    hash_add(&sha, im->data, im->meta.size);
    hash_add(&sha, im->security, im->meta.security);
    hash_end(&sha, s->bytes + 8);
}

static int valid_token(const struct setup_object *o, const struct setup_snapshot *s)
{
    return s->presence == STATE_PRESENT && s->type == SETUP_BACKUP && s->length == TOKEN_SIZE &&
           decode_word(s->bytes) == TOKEN_VERSION && decode_word(s->bytes + 4) == object_key(o);
}

static int matching(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    return a->presence == b->presence && (a->presence == STATE_ABSENT ||
           (a->type == b->type && a->length == b->length && a->length <= SETUP_DATA &&
            equal_bytes(a->bytes, b->bytes, a->length)));
}

static void short_name(char *name, DWORD key, const char *ext)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned i;
    for (i = 0; i < 8; ++i)
        name[i] = digits[(key >> (28 - 4 * i)) & 15];
    lstrcpyA(name + 8, ext);
}

/* A temporary is named after its destination, so that a leftover from an
 * interrupted attempt is attributable. It is removed before reuse, and
 * only after the checks of discard_temporary. */
static int temp_name(const char *path, char *temp)
{
    int n = lstrlenA(path);
    if (n < 5 || path[n - 4] != '.')
        return 0;
    lstrcpyA(temp, path);
    temp[n - 1] = '$';
    return 1;
}

static enum setup_status discard_temporary(const struct real_system *r, const char *temp,
                                           const struct file_image *im, int ntfs);

static HANDLE fresh_temporary(struct real_system *r, const char *path, char *temp,
                              int ntfs, DWORD access, const struct file_image *im)
{
    struct private_security security;
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE h;
    if (!temp_name(path, temp) || discard_temporary(r, temp, im, ntfs) != PORT_OK)
        return INVALID_HANDLE_VALUE;
    h = CreateFileA(temp, access, FILE_SHARE_READ, private_attributes(&security, r, ntfs, 0),
                    CREATE_NEW, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return h;
    if (private_file_info(h, &info) && private_object(r, temp, 0, ntfs))
        return h;
    CloseHandle(h);
    delete_path(temp);
    return INVALID_HANDLE_VALUE;
}

static HANDLE record_temporary(struct real_system *r, char *path, char *temp)
{
    int ntfs;
    return prepare_record(r, path, &ntfs) ? fresh_temporary(r, path, temp, ntfs, GENERIC_WRITE, NULL) :
           INVALID_HANDLE_VALUE;
}

static int backup_path(struct real_system *r, const struct setup_snapshot *s, char *path)
{
    char name[13];
    short_name(name, decode_word(s->bytes + 8), ".BAK");
    return record_path(r, name, path);
}

static enum setup_status read_backup(char *path, struct file_image *im)
{
    BY_HANDLE_FILE_INFORMATION info;
    enum setup_status status = exact_path(path);
    HANDLE h;
    int ok;
    if (status != PORT_OK)
        return status;
    h = open_file(path, GENERIC_READ);
    clear_bytes(im, sizeof(*im));
    if (h == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? PORT_NO_CHANGE : PORT_FAILURE;
    ok = private_file_info(h, &info) && !info.nFileSizeHigh &&
         info.nFileSizeLow >= sizeof(im->meta) && transfer(h, &im->meta, sizeof(im->meta), 0) &&
         im->meta.version == 1 && !(im->meta.attributes & SPECIAL) &&
         im->meta.size <= info.nFileSizeLow - sizeof(im->meta) &&
         im->meta.security == info.nFileSizeLow - sizeof(im->meta) - im->meta.size &&
         alloc_image(im) && transfer(h, im->data, im->meta.size, 0) &&
         transfer(h, im->security, im->meta.security, 0);
    CloseHandle(h);
    if (!ok)
        release_image(im);
    return ok ? PORT_OK : PORT_FAILURE;
}

static int verify_image(const struct setup_object *o, const struct setup_snapshot *s,
                        struct file_image *im)
{
    struct setup_snapshot actual;
    token(o, im, &actual);
    if (matching(s, &actual))
        return 1;
    release_image(im);
    return 0;
}

static int package_path(struct real_system *r, const struct setup_object *o, char *path)
{
    unsigned i;
    char root[SETUP_ROOT];
    const char *p, *name = o->name;
    for (p = name; *p; ++p)
        if (*p == '\\')
            name = p + 1;
    parent(root, r->package_dir);
    if (!lstrcmpiA(name, "README.TXT") || !lstrcmpiA(name, "SETTINGS.TXT"))
        return join(path, root, name) && parents(path, 0);
    if (!lstrcmpiA(name, "RDCHCF32.EXE"))
        return join(path, root, "tools\\RDCHCF32.EXE") && parents(path, 0);
    /* The kit has one image for both installed names of a touch driver. */
    if (!lstrcmpiA(o->name, SETUP_TSER_IMAGE_B))
        name = "RDCTSER.SYS";
    for (i = 0; i < SETUP_HOSTED_COUNT; ++i)
        if (!lstrcmpiA(o->name, setup_hosted[i].image[1]))
            name = setup_hosted[i].package;
    if (!lstrcmpiA(o->name, SETUP_PAD_LIBRARY_B))
        name = "RDCUPJOY.DLL";
    return join(path, r->package_dir, name) && parents(path, 0);
}

/* The even-second midday FILETIME leaves room for FAT local-time
 * conversion. Readback must match before publication. */
static enum setup_status package_image(const struct real_system *r,
                                       const char *live, const char *path,
                                       struct file_image *im)
{
    static const FILETIME stamp = { 0xbaa22000UL, 0x01bf544fUL };
    BY_HANDLE_FILE_INFORMATION info;
    enum setup_status status;
    HANDLE h;
    int ntfs, ok;
    clear_bytes(im, sizeof(*im));
    status = route_volume(live, &ntfs);
    if (status != PORT_OK)
        return status;
    h = open_file(path, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    ok = GetFileInformationByHandle(h, &info) && !info.nFileSizeHigh &&
         !(info.dwFileAttributes & SPECIAL);
    if (ok) {
        im->meta.version = 1;
        im->meta.attributes = FILE_ATTRIBUTE_ARCHIVE;
        im->meta.size = info.nFileSizeLow;
        im->meta.created = im->meta.accessed = im->meta.written = stamp;
        ok = alloc_image(im) && transfer(h, im->data, im->meta.size, 0);
    }
    CloseHandle(h);
    if (ok && ntfs) {
        struct file_image installed;
        status = capture(r, live, &installed);
        if (status == PORT_OK) {
            im->security = installed.security;
            im->meta.security = installed.meta.security;
            installed.security = NULL;
            release_image(&installed);
        } else if (status == PORT_NO_CHANGE) {
            /* A new file has an explicit descriptor and no SACL. */
            struct private_security security;
            DWORD length = 0;
            private_attributes(&security, r, 1, 1);
            security.descriptor.Group = (PSID)&admin_sid;
            MakeSelfRelativeSD(&security.descriptor, NULL, &length);
            im->security = length ? HeapAlloc(GetProcessHeap(), 0, length) : NULL;
            ok = im->security &&
                 MakeSelfRelativeSD(&security.descriptor, im->security, &length);
            im->meta.security = length;
            ok = ok && canonical_security(im);
        } else {
            release_image(im);
            return status;
        }
    }
    if (!ok)
        release_image(im);
    return ok ? PORT_OK : PORT_FAILURE;
}

/* Verify the manifest digest against the same bytes used to encode the token. */
static enum setup_status source_snapshot(void *ctx, const struct setup_object *o,
                                         const char *source, const unsigned char *digest,
                                         struct setup_snapshot *s)
{
    char path[SETUP_ROOT], live[SETUP_ROOT];
    struct file_image im;
    struct fact_hash sha;
    unsigned char actual[32];
    enum setup_status status;
    int ok;
    if (!target_path(ctx, o, live) || !package_path(ctx, o, path) ||
        lstrcmpiA(source, path))
        return PORT_FAILURE;
    status = package_image(ctx, live, path, &im);
    if (status != PORT_OK)
        return status;
    hash_begin(&sha);
    hash_add(&sha, im.data, im.meta.size);
    hash_end(&sha, actual);
    ok = equal_bytes(actual, digest, sizeof(actual));
    if (ok)
        token(o, &im, s);
    release_image(&im);
    return ok ? PORT_OK : PORT_CONFLICT;
}

static int resolve_image(struct real_system *r, const struct setup_object *o,
                         const struct setup_snapshot *s, struct file_image *im)
{
    char live[SETUP_ROOT], path[SETUP_ROOT];
    enum setup_status status;
    if (!target_path(r, o, live) || !valid_token(o, s) || !backup_path(r, s, path))
        return 0;
    status = read_backup(path, im);
    if (status != PORT_NO_CHANGE)
        return status == PORT_OK && verify_image(o, s, im);
    if (capture(r, live, im) == PORT_OK && verify_image(o, s, im))
        return 1;
    return package_path(r, o, path) && package_image(r, live, path, im) == PORT_OK &&
           verify_image(o, s, im);
}

static enum setup_status inspect(void *ctx, const struct setup_object *o,
                                 struct setup_snapshot *s)
{
    struct file_image im;
    char path[SETUP_ROOT];
    enum setup_status status;
    clear_bytes(s, sizeof(*s));
    if (!target_path(ctx, o, path))
        return PORT_CONFLICT;
    status = capture(ctx, path, &im);
    if (status == PORT_OK) {
        token(o, &im, s);
        release_image(&im);
    } else if (status == PORT_NO_CHANGE) {
        s->presence = STATE_ABSENT;
        return PORT_OK;
    }
    return status;
}

static enum setup_status image(void *ctx, const struct setup_object *o,
                               const struct setup_snapshot *s)
{
    struct file_image im;
    if (s->presence == STATE_ABSENT)
        return s->length ? PORT_FAILURE : PORT_OK;
    if (s->presence != STATE_PRESENT || s->length > SETUP_DATA)
        return PORT_FAILURE;
    if (o->kind == OBJ_SUBTREE && s->type == SETUP_BACKUP) {
        struct real_system *r = ctx;
        const struct real_registry_backups *backups = r->reg_priv;
        return s->length && backups && backups->verify ? backups->verify(r, o, s) : PORT_FAILURE;
    }
    if (o->kind != OBJ_FILE && o->kind != OBJ_DEFERRED)
        return s->type == SETUP_BACKUP ? PORT_FAILURE : PORT_OK;
    if (o->kind == OBJ_DEFERRED && s->type == SETUP_DELETE && !s->length)
        return PORT_OK;
    if (!resolve_image(ctx, o, s, &im))
        return PORT_FAILURE;
    release_image(&im);
    return PORT_OK;
}

static int save_image(struct real_system *r, const struct setup_object *o,
                      const struct setup_snapshot *s)
{
    char path[SETUP_ROOT], stage[SETUP_ROOT];
    struct file_image im;
    HANDLE h;
    int ok;
    if (s->presence == STATE_ABSENT)
        return !s->length;
    if (!backup_path(r, s, path) || !resolve_image(r, o, s, &im))
        return 0;
    if (GetFileAttributesA(path) != (DWORD)-1) {
        ok = flush_path(path) == PORT_OK;
        h = INVALID_HANDLE_VALUE;
    } else {
        h = missing(GetLastError()) ? record_temporary(r, path, stage) : INVALID_HANDLE_VALUE;
        ok = h != INVALID_HANDLE_VALUE;
    }
    if (h != INVALID_HANDLE_VALUE) {
        ok = transfer(h, &im.meta, sizeof(im.meta), 1) &&
             transfer(h, im.data, im.meta.size, 1) &&
             transfer(h, im.security, im.meta.security, 1) && FlushFileBuffers(h);
        CloseHandle(h);
        if (!ok || !MoveFileA(stage, path)) {
            delete_path(stage);
            ok = 0;
        }
    }
    release_image(&im);
    if (!ok || flush_volume(path) != PORT_OK || read_backup(path, &im) != PORT_OK)
        return 0;
    ok = verify_image(o, s, &im);
    release_image(&im);
    return ok;
}

static enum setup_status save(void *ctx, const struct setup_step *s)
{
    unsigned i;
    if (s->action == STEP_PROVIDER_REGISTRATION) {
        for (i = 0; i < s->related_count; ++i) {
            const struct setup_effect *e = &s->related[i];
            if (e->object.kind == OBJ_FILE &&
                (!save_image(ctx, &e->object, &e->first_original) ||
                 !save_image(ctx, &e->object, &e->inverse) ||
                 !save_image(ctx, &e->object, &e->intended)))
                return PORT_FAILURE;
        }
        return PORT_OK;
    }
    if (s->object.kind != OBJ_FILE)
        return PORT_OK;
    return save_image(ctx, &s->object, &s->first_original) &&
           save_image(ctx, &s->object, &s->inverse) &&
           save_image(ctx, &s->object, &s->intended) ? PORT_OK : PORT_FAILURE;
}

/* The stage is written, secured and flushed through one handle. The
 * descriptor write includes the SACL, so an inherited audit entry that
 * the image does not carry is removed rather than kept. */
static int stage_image(struct real_system *r, const char *path, const struct file_image *im)
{
    handle_security_set set;
    char temp[SETUP_ROOT];
    HANDLE h;
    int ntfs, ok;
    if (route_volume(path, &ntfs) != PORT_OK || ntfs != (im->meta.security != 0) ||
        (ntfs && !security_privilege()))
        return 0;
    h = fresh_temporary(r, path, temp, ntfs, GENERIC_WRITE |
                        (ntfs ? WRITE_DAC | WRITE_OWNER | ACCESS_SYSTEM_SECURITY : 0), im);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    ok = transfer(h, im->data, im->meta.size, 1) &&
         SetFileTime(h, &im->meta.created, &im->meta.accessed, &im->meta.written);
    if (ok && ntfs) {
        SECURITY_INFORMATION what = route_security(r);
        set = (handle_security_set)real_resolve("advapi32.dll", "SetKernelObjectSecurity",
                                                OS_NT31);
        if (r->os_major >= 5) {
            const SECURITY_DESCRIPTOR *descriptor = (const SECURITY_DESCRIPTOR *)im->security;
            what |= descriptor->Control & SE_DACL_PROTECTED ? PROTECTED_DACL : UNPROTECTED_DACL;
            what |= descriptor->Control & SE_SACL_PROTECTED ? PROTECTED_SACL : UNPROTECTED_SACL;
        }
        ok = set && set(h, what, im->security);
    }
    if (ok)
        ok = SetFileAttributesA(temp, im->meta.attributes) && FlushFileBuffers(h);
    CloseHandle(h);
    if (ok)
        ok = MoveFileA(temp, path);
    if (!ok)
        delete_path(temp);
    return ok;
}

static int sibling(DWORD key, const char *path, const char *ext, char *out)
{
    char dir[SETUP_ROOT], name[13];
    parent(dir, path);
    short_name(name, key, ext);
    return join(out, dir, name) && lstrcmpiA(out, path);
}

static int staged_name(const struct setup_object *o, const char *path,
                       const char *ext, char *out)
{
    return sibling(object_key(o), path, ext, out);
}

static int stage_matches(struct real_system *r, const struct setup_object *o, const char *path,
                         const struct setup_snapshot *s)
{
    struct file_image im;
    int ok;
    if (capture(r, path, &im) != PORT_OK)
        return 0;
    ok = verify_image(o, s, &im);
    release_image(&im);
    return ok;
}

static enum setup_status durable_stage(struct real_system *r, const struct setup_object *o, const char *path,
                         const struct setup_snapshot *s, const struct file_image *im)
{
    char name[SETUP_ROOT];
    enum setup_status status;
    lstrcpyA(name, path);
    status = exact_path(name);
    if (status == PORT_NO_CHANGE && !stage_image(r, path, im))
        return PORT_FAILURE;
    if (status != PORT_OK && status != PORT_NO_CHANGE)
        return status;
    return flush_volume(path) == PORT_OK && stage_matches(r, o, path, s) ?
           PORT_OK : PORT_CONFLICT;
}

/* A stage and an interruption proof are named for one direction of one
 * step of one saved plan: its transaction, the journal serial it was
 * admitted at and its checksum. A later plan never reuses either. */
struct route_bind {
    unsigned long transaction, serial, checksum;
    unsigned step, effect, direction;
};

struct replacement {
    unsigned long version;
    struct route_bind bind;
    char path[SETUP_ROOT];
    struct setup_snapshot before, after;
};
#define PROOF_VERSION 2

typedef int (*plan_visit)(struct real_system *, void *, const struct route_bind *,
                          const struct setup_object *, const struct setup_snapshot *,
                          const struct setup_snapshot *, const struct setup_snapshot *,
                          const struct setup_snapshot *);

/* Read the saved plan in sequence and fold it into the checksum that
 * APPLY wrote, with the checksum field itself taken as zero. */
static int plan_bytes(HANDLE h, void *buf, DWORD n, DWORD *at, DWORD *sum)
{
    const DWORD field = offsetof(struct setup_saved_plan, checksum);
    const unsigned char zero = 0, *p = buf;
    DWORD i;
    if (!transfer(h, buf, n, 0))
        return 0;
    for (i = 0; i < n; ++i, ++*at)
        *sum = crc(*sum, *at >= field && *at < field + sizeof(DWORD) ? &zero : p + i, 1);
    return 1;
}

/* Visit every file effect of the durable plan, primary or related, with
 * its expected, intended, inverse and first original images. Results
 * count only when the whole plan matches its checksum. */
static enum setup_status plan_scan(struct real_system *r, plan_visit visit, void *ctx)
{
    const DWORD header = offsetof(struct setup_saved_plan, steps);
    char path[SETUP_ROOT];
    BY_HANDLE_FILE_INFORMATION info;
    struct setup_saved_plan *head;
    struct setup_step *step;
    struct route_bind b;
    DWORD at = 0, sum = MAXDWORD;
    HANDLE h;
    unsigned i, k;
    enum setup_status status = PORT_PENDING;
    if (!store_path(r, STORE_PLAN, path))
        return PORT_PENDING;
    h = open_file(path, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? PORT_NO_CHANGE : PORT_PENDING;
    head = HeapAlloc(GetProcessHeap(), 0, header);
    step = HeapAlloc(GetProcessHeap(), 0, sizeof(*step));
    if (head && step && private_file_info(h, &info) && !info.nFileSizeHigh &&
        info.nFileSizeLow == sizeof(struct setup_saved_plan) &&
        plan_bytes(h, head, header, &at, &sum) && head->version == SETUP_PLAN_FORMAT &&
        head->length == sizeof(struct setup_saved_plan) && head->plan.count <= SETUP_LIMIT) {
        clear_bytes(&b, sizeof(b));
        b.transaction = head->transaction;
        b.serial = head->serial;
        b.checksum = head->checksum;
        status = PORT_OK;
        for (i = 0; status == PORT_OK && i < head->plan.count; ++i) {
            if (!plan_bytes(h, step, sizeof(*step), &at, &sum)) {
                status = PORT_PENDING;
                break;
            }
            b.step = i;
            if (step->action == STEP_PROVIDER_REGISTRATION) {
                for (k = 0; status == PORT_OK && k < step->related_count &&
                            k < SETUP_EFFECT_LIMIT(step->object.kind); ++k) {
                    const struct setup_effect *e = &step->related[k];
                    b.effect = k + 1;
                    if (e->object.kind == OBJ_FILE && visit &&
                        !visit(r, ctx, &b, &e->object, &e->expected, &e->intended,
                               &e->inverse, &e->first_original))
                        status = PORT_FAILURE;
                }
            } else if (step->object.kind == OBJ_FILE &&
                       (step->action == STEP_WRITE || step->action == STEP_DEFER_FILE)) {
                b.effect = 0;
                if (visit && !visit(r, ctx, &b, &step->object, &step->expected, &step->intended,
                                    &step->inverse, &step->first_original))
                    status = PORT_FAILURE;
            }
        }
        if (status == PORT_OK && ~sum != head->checksum)
            status = PORT_PENDING;
    }
    if (head)
        HeapFree(GetProcessHeap(), 0, head);
    if (step)
        HeapFree(GetProcessHeap(), 0, step);
    CloseHandle(h);
    return status;
}

struct bind_search {
    const struct setup_object *object;
    const struct setup_snapshot *wanted;
    struct route_bind found;
    struct setup_snapshot from;
    unsigned matches;
};

/* The forward direction leads from expected to intended, the inverse
 * from intended to inverse. Each image names one direction only. */
static int bind_visit(struct real_system *r, void *ctx, const struct route_bind *b,
                      const struct setup_object *o, const struct setup_snapshot *expected,
                      const struct setup_snapshot *intended, const struct setup_snapshot *inverse,
                      const struct setup_snapshot *original)
{
    struct bind_search *q = ctx;
    (void)r;
    (void)original;
    if (o->kind != q->object->kind || lstrcmpA(o->name, q->object->name) ||
        lstrcmpA(o->value, q->object->value))
        return 1;
    if (matching(q->wanted, intended) || matching(q->wanted, inverse)) {
        int forward = matching(q->wanted, intended);
        q->found = *b;
        q->found.direction = forward ? 0 : 1;
        q->from = forward ? *expected : *intended;
        ++q->matches;
    }
    return 1;
}

/* Attribute a transition to exactly one step and direction of the saved
 * plan. A present prior image must be that direction's starting image. */
static enum setup_status bind_step(struct real_system *r, const struct setup_object *o,
                                   const struct setup_snapshot *wanted,
                                   const struct setup_snapshot *before, struct route_bind *out)
{
    struct bind_search q;
    enum setup_status status;
    clear_bytes(&q, sizeof(q));
    q.object = o;
    q.wanted = wanted;
    status = plan_scan(r, bind_visit, &q);
    if (status != PORT_OK || q.matches != 1 ||
        (before->presence == STATE_PRESENT && !matching(before, &q.from)))
        return PORT_PENDING;
    *out = q.found;
    return PORT_OK;
}

static DWORD bind_key(const struct setup_object *o, const struct route_bind *b)
{
    return hash(object_key(o), b, sizeof(*b));
}

static int stage_path(const struct setup_object *o, const struct route_bind *b,
                      const char *path, char *out)
{
    return sibling(bind_key(o, b), path, ".NEW", out);
}

static int proof_path(struct real_system *r, const struct setup_object *o,
                      const struct route_bind *b, char *out)
{
    char name[13];
    short_name(name, bind_key(o, b), ".RPL");
    return record_path(r, name, out);
}

static int proof_matches(char *marker, const struct route_bind *b, const char *path,
                         const struct setup_snapshot *before, const struct setup_snapshot *after)
{
    struct replacement proof;
    return exact_path(marker) == PORT_OK &&
           read_record(marker, &proof, sizeof(proof), 0) == PORT_OK &&
           proof.version == PROOF_VERSION && equal_bytes(&proof.bind, b, sizeof(*b)) &&
           equal_bytes(proof.path, path, lstrlenA(path) + 1) &&
           matching(&proof.before, before) && matching(&proof.after, after);
}

/* The saved original remains in the private record. This durable record
 * attributes the gap between unlink and publication to one direction of
 * one step of the saved plan. */
static enum setup_status write_proof(struct real_system *r, const struct setup_object *o,
                                     const struct route_bind *b, const char *path,
                                     const struct setup_snapshot *before,
                                     const struct setup_snapshot *after)
{
    char marker[SETUP_ROOT], temp[SETUP_ROOT];
    struct replacement proof;
    enum setup_status status;
    HANDLE h;
    int ok;
    if (!proof_path(r, o, b, marker))
        return PORT_PENDING;
    clear_bytes(&proof, sizeof(proof));
    proof.version = PROOF_VERSION;
    proof.bind = *b;
    lstrcpyA(proof.path, path);
    proof.before = *before;
    proof.after = *after;
    status = exact_path(marker);
    if (status == PORT_NO_CHANGE) {
        h = record_temporary(r, marker, temp);
        if (h == INVALID_HANDLE_VALUE)
            return PORT_PENDING;
        ok = transfer(h, &proof, sizeof(proof), 1) && FlushFileBuffers(h);
        CloseHandle(h);
        if (!ok || !MoveFileA(temp, marker)) {
            delete_path(temp);
            return PORT_PENDING;
        }
    } else if (status != PORT_OK)
        return status;
    if (!proof_matches(marker, b, path, before, after))
        return PORT_CONFLICT;
    return flush_volume(marker);
}

static int proof_stage(struct real_system *r, const struct setup_object *o, const char *path,
                       const struct setup_snapshot *before, const struct setup_snapshot *after,
                       unsigned direction)
{
    char marker[SETUP_ROOT], stage[SETUP_ROOT];
    struct route_bind b;
    return valid_token(o, before) && valid_token(o, after) &&
           bind_step(r, o, after, before, &b) == PORT_OK && b.direction == direction &&
           proof_path(r, o, &b, marker) && proof_matches(marker, &b, path, before, after) &&
           stage_path(o, &b, path, stage) && stage_matches(r, o, stage, after);
}

static enum setup_status file_intermediate(void *ctx, const struct setup_step *s,
                                           const struct setup_snapshot *now)
{
    char path[SETUP_ROOT];
    if (now->presence != STATE_ABSENT || s->action != STEP_WRITE ||
        s->object.kind != OBJ_FILE || !target_path(ctx, &s->object, path))
        return PORT_CONFLICT;
    return proof_stage(ctx, &s->object, path, &s->expected, &s->intended, 0) ||
           proof_stage(ctx, &s->object, path, &s->intended, &s->inverse, 1) ?
           PORT_OK : PORT_CONFLICT;
}

/* FileRenameInformation and FileDispositionInformation, classes 10
 * and 13 in the public NT DDK, act on the file object we checked. */
struct file_io_status {
    void *status, *information;
};

struct file_rename {
    BOOLEAN replace;
    HANDLE root;
    ULONG length;
    WCHAR name[SETUP_ROOT];
};

typedef LONG (WINAPI *set_file_info)(HANDLE, struct file_io_status *,
                                     const void *, ULONG, ULONG);

static set_file_info file_info_setter(void)
{
    return (set_file_info)real_resolve("ntdll.dll", "NtSetInformationFile", OS_NT31);
}

/* The stage temporary's descriptor once it is written: the image's own. */
static int image_security(const struct real_system *r, HANDLE h, const struct file_image *im)
{
    handle_security_get get = (handle_security_get)real_resolve("advapi32.dll",
                                                                "GetKernelObjectSecurity", OS_NT31);
    SECURITY_INFORMATION what = route_security(r);
    struct file_image now;
    int ok;
    clear_bytes(&now, sizeof(now));
    if (!get || !im->meta.security || get(h, what, NULL, 0, &now.meta.security) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || !now.meta.security)
        return 0;
    now.security = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, now.meta.security);
    ok = now.security && read_security(h, get, what, &now) &&
         now.meta.security == im->meta.security &&
         equal_bytes(now.security, im->security, now.meta.security);
    release_image(&now);
    return ok;
}

/* A leftover temporary is removed only while it is evidently this route's
 * own: a plain, writable, single-link file under its plan-bound name. A
 * stage temporary is no larger than the image being staged; its data is
 * not compared, because a cut can leave the size durable before the data.
 * On NTFS it carries the private descriptor it was created with or the
 * image's own, written after the data. A record temporary carries the
 * private descriptor. FAT has no descriptor; there the checks of the
 * record directory stand for a record temporary's. The removal acts on
 * the checked handle, which shares neither write nor delete. A file that
 * is not evidently this route's own is a conflict and is left in place. */
static enum setup_status discard_temporary(const struct real_system *r, const char *temp,
                                           const struct file_image *im, int ntfs)
{
    BY_HANDLE_FILE_INFORMATION info;
    set_file_info set = file_info_setter();
    struct file_io_status io;
    BOOLEAN remove = TRUE;
    HANDLE h;
    int ok;
    DWORD attrs = GetFileAttributesA(temp);
    if (attrs == (DWORD)-1)
        return missing(GetLastError()) ? PORT_OK : PORT_PENDING;
    if (attrs & (SPECIAL | FILE_ATTRIBUTE_READONLY))
        return PORT_CONFLICT;
    h = CreateFileA(temp, GENERIC_READ | DELETE |
                    (ntfs && im ? READ_CONTROL | ACCESS_SYSTEM_SECURITY : 0),
                    FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return PORT_PENDING;
    ok = private_file_info(h, &info) && !info.nFileSizeHigh &&
         !(info.dwFileAttributes & FILE_ATTRIBUTE_READONLY);
    if (ok && im) {
        ok = info.nFileSizeLow <= im->meta.size &&
             (!ntfs || private_object(r, temp, 0, ntfs) || image_security(r, h, im));
    } else if (ok) {
        ok = private_object(r, temp, 0, ntfs);
    }
    if (!ok) {
        CloseHandle(h);
        return PORT_CONFLICT;
    }
    if (set) {
        ok = !set(h, &io, &remove, sizeof(remove), 13);
        CloseHandle(h);
        return ok && GetFileAttributesA(temp) == (DWORD)-1 && missing(GetLastError()) ?
               PORT_OK : PORT_PENDING;
    }
    CloseHandle(h);
    return delete_path(temp) ? PORT_OK : PORT_PENDING;
}

/* Open with delete access and capture through the same handle. The
 * caller holds the ancestors, so the verified handle is the named file. */
static enum setup_status open_checked(const struct real_system *r, const struct setup_object *o,
                                      const char *path, const struct setup_snapshot *wanted,
                                      HANDLE *checked)
{
    struct file_image im;
    enum setup_status status;
    HANDLE h;
    int ntfs;
    status = route_ready(path, &ntfs);
    if (status != PORT_OK)
        return status;
    status = open_leaf(r, path, GENERIC_READ | DELETE, ntfs, &h);
    if (status != PORT_OK)
        return status == PORT_NO_CHANGE ? PORT_CONFLICT : status;
    status = capture_handle(r, h, ntfs, &im);
    if (status == PORT_OK) {
        if (verify_image(o, wanted, &im))
            release_image(&im);
        else
            status = PORT_CONFLICT;
    }
    if (status == PORT_OK)
        *checked = h;
    else
        CloseHandle(h);
    return status;
}

/* The disposition takes effect when the last handle closes. An opener
 * that shares delete keeps the name, pending deletion, until it closes. */
static enum setup_status unlink_handle(set_file_info set, HANDLE h, const char *path)
{
    struct file_io_status io;
    BOOLEAN remove = TRUE;
    LONG result = set(h, &io, &remove, sizeof(remove), 13);
    CloseHandle(h);
    if (result)
        return PORT_PENDING;
    return entry_name(path, 0) == PORT_NO_CHANGE ? PORT_OK : PORT_PENDING;
}

void real_delete_same(const char *path, const char *same_as)
{
    static BYTE ours[4096], theirs[4096];
    set_file_info set = file_info_setter();
    /* One handle from the reading to the deletion: what is deleted is what
     * was read, and nobody can put another file there in between. */
    HANDLE a = CreateFileA(path, GENERIC_READ | DELETE, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, 0, NULL);
    HANDLE b = CreateFileA(same_as, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD n = 0, m = 0, i;
    int same = a != INVALID_HANDLE_VALUE && b != INVALID_HANDLE_VALUE;

    while (same) {
        same = ReadFile(a, ours, sizeof(ours), &n, NULL) &&
               ReadFile(b, theirs, sizeof(theirs), &m, NULL) && n == m;
        if (!same || !n)
            break;
        for (i = 0; i < n; ++i)
            if (ours[i] != theirs[i])
                same = 0;
    }
    if (b != INVALID_HANDLE_VALUE)
        CloseHandle(b);
    if (same && set)
        (void)unlink_handle(set, a, path);
    else if (a != INVALID_HANDLE_VALUE)
        CloseHandle(a);
}

/* A program that runs cannot be deleted, and NT 4.0 starts the installed
 * SETUP.EXE to finish its own removal. Such a file can still be renamed: the
 * file that was checked goes, through its handle, to a free name in the
 * folder over the application's (Windows' own, or one the user chose), which
 * is deleted at the next restart. NT 3.1 has this too:
 * its Session Manager keeps the list as "FileRenameOperations". */
static enum setup_status move_running(struct real_system *r, set_file_info set,
                                      const struct held_path *held,
                                      const struct setup_object *o, const char *path,
                                      const struct setup_snapshot *wanted)
{
    move_fn move = (move_fn)real_resolve("kernel32.dll", "MoveFileExA", OS_NT31);
    struct file_io_status io;
    struct file_rename rename;
    char name[13], aside[SETUP_ROOT], over[SETUP_ROOT];
    enum setup_status status;
    DWORD id = GetTickCount();
    HANDLE h, root = INVALID_HANDLE_VALUE;
    unsigned i, n;
    int k;
    if (!move || !held->count || lstrcmpiA(o->name, "RDCHID\\SETUP.EXE"))
        return PORT_PENDING;
    parent(aside, path);
    parent(over, aside);
    if (held->count == 1) {
        /* The drive's root is not among the held folders. */
        root = CreateFileA(over, FILE_TRAVERSE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (root == INVALID_HANDLE_VALUE)
            return PORT_PENDING;
    }
    status = open_checked(r, o, path, wanted, &h);
    if (status != PORT_OK) {
        if (root != INVALID_HANDLE_VALUE)
            CloseHandle(root);
        return status;
    }
    status = PORT_PENDING;
    for (n = 0; n < 16; ++n, ++id) {
        lstrcpyA(name, "RDC00000.TMP");
        for (i = 0; i < 5; ++i)
            name[3 + i] = "0123456789ABCDEF"[(id >> (16 - i * 4)) & 15];
        if (!join(aside, over, name) || entry_name(aside, 0) != PORT_NO_CHANGE)
            continue;
        clear_bytes(&rename, sizeof(rename));
        k = MultiByteToWideChar(CP_ACP, 0, name, -1, rename.name, SETUP_ROOT);
        if (k <= 1)
            break;
        rename.length = (k - 1) * sizeof(WCHAR);
        rename.root = root != INVALID_HANDLE_VALUE ? root : held->dir[held->count - 2];
        if (set(h, &io, &rename, offsetof(struct file_rename, name) + rename.length, 10))
            continue;
        if (move(aside, NULL, MOVEFILE_DELAY_UNTIL_REBOOT)) {
            status = PORT_OK;
        } else {
            /* Without the delete the file keeps its name. */
            k = MultiByteToWideChar(CP_ACP, 0, leaf_of(path), -1, rename.name, SETUP_ROOT);
            rename.length = (k - 1) * sizeof(WCHAR);
            rename.root = held->dir[held->count - 1];
            (void)set(h, &io, &rename, offsetof(struct file_rename, name) + rename.length, 10);
        }
        break;
    }
    CloseHandle(h);
    if (root != INVALID_HANDLE_VALUE)
        CloseHandle(root);
    return status == PORT_OK && entry_name(path, 0) != PORT_NO_CHANGE ? PORT_PENDING : status;
}

/* NT 3.1 to 4.0 have no qualified replacement at the next start for a driver
 * they have loaded. An upgrade puts the new file at the name now, under the net
 * of heal_net. Where Windows refuses both the replacement and the deletion of
 * the loaded file, the checked file is renamed aside in its own folder and
 * deleted at the next restart. */
static int loaded_driver(const struct real_system *r, const char *name)
{
    static const char *const images[] = {
        "System32\\Drivers\\RDCPS2.SYS", "System32\\Drivers\\RDCSMB.SYS",
        "System32\\Drivers\\RDCHIDI.SYS"
    };
    unsigned i;
    for (i = 0; r->family == SETUP_NT34 && i < sizeof(images) / sizeof(images[0]); ++i)
        if (!lstrcmpiA(name, images[i]))
            return 1;
    return 0;
}

/* A name nothing has, in the folder of path: prefix and five digits. */
static int free_name(const char *path, const char *prefix, char name[13], char out[SETUP_ROOT])
{
    char dir[SETUP_ROOT];
    DWORD id = GetTickCount();
    unsigned i, n;
    parent(dir, path);
    for (n = 0; n < 16; ++n, ++id) {
        lstrcpyA(name, prefix);
        lstrcatA(name, "00000.TMP");
        for (i = 0; i < 5; ++i)
            name[3 + i] = "0123456789ABCDEF"[(id >> (16 - i * 4)) & 15];
        if (join(out, dir, name) && entry_name(out, 0) == PORT_NO_CHANGE)
            return 1;
    }
    out[0] = 0;
    return 0;
}

static enum setup_status move_aside(struct real_system *r, set_file_info set,
                                    const struct held_path *held,
                                    const struct setup_object *o, const char *path,
                                    const struct setup_snapshot *wanted, char aside[SETUP_ROOT])
{
    struct file_io_status io;
    struct file_rename rename;
    char name[13];
    enum setup_status status;
    HANDLE h;
    int k;
    aside[0] = 0;
    if (!held->count)
        return PORT_PENDING;
    status = open_checked(r, o, path, wanted, &h);
    if (status != PORT_OK)
        return status;
    status = PORT_PENDING;
    clear_bytes(&rename, sizeof(rename));
    if (free_name(path, "RDC", name, aside) &&
        (k = MultiByteToWideChar(CP_ACP, 0, name, -1, rename.name, SETUP_ROOT)) > 1) {
        rename.length = (k - 1) * sizeof(WCHAR);
        rename.root = held->dir[held->count - 1];
        if (!set(h, &io, &rename, offsetof(struct file_rename, name) + rename.length, 10))
            status = PORT_OK;
    }
    CloseHandle(h);
    if (status != PORT_OK)
        aside[0] = 0;
    return status;
}

static int queue_path(const WCHAR *, const char *, const char *);

/* Whether Session Manager's list of NT 4.0, one value of source and target
 * pairs, holds the move of from to to. */
static int list_holds(const struct real_system *r, const char *from, const char *to)
{
    DWORD type, size = 0, units, at = 0, first;
    WCHAR *data;
    HKEY key;
    int found = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, QUEUE_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExW(key, QUEUE_VALUE, NULL, &type, NULL, &size) == ERROR_SUCCESS &&
        type == REG_MULTI_SZ && size >= 2 * sizeof(WCHAR) && !(size % sizeof(WCHAR)) &&
        (data = HeapAlloc(GetProcessHeap(), 0, size)) != NULL) {
        if (RegQueryValueExW(key, QUEUE_VALUE, NULL, &type, (BYTE *)data, &size) == ERROR_SUCCESS) {
            units = size / sizeof(WCHAR);
            while (!found && at < units && data[at]) {
                first = at;
                while (at < units && data[at])
                    ++at;
                if (++at >= units)
                    break;
                found = queue_path(data + first, from, r->system_root) &&
                        queue_path(data + at, to, r->system_root);
                while (at < units && data[at])
                    ++at;
                ++at;
            }
        }
        HeapFree(GetProcessHeap(), 0, data);
    }
    RegCloseKey(key);
    return found;
}

/* NT 3.x keeps the list as a key of that name with one value for each file,
 * named by the source and holding the target. Whether it holds the move of
 * from to to; with take, the value of from goes, and no other. */
static int named_move(const struct real_system *r, const char *from, const char *to, int take)
{
    /* Windows 95 to Me lack these two, and the settings program of those
     * systems links this file. */
    typedef LONG (WINAPI *enum_value_fn)(HKEY, DWORD, LPWSTR, LPDWORD, LPDWORD, LPDWORD,
                                         LPBYTE, LPDWORD);
    typedef LONG (WINAPI *delete_value_fn)(HKEY, LPCWSTR);
    enum_value_fn enumerate =
        (enum_value_fn)real_resolve("advapi32.dll", "RegEnumValueW", OS_NT31);
    delete_value_fn drop =
        (delete_value_fn)real_resolve("advapi32.dll", "RegDeleteValueW", OS_NT31);
    WCHAR name[SETUP_ROOT], data[SETUP_ROOT];
    DWORD index, chars, size, type;
    HKEY key;
    LONG got;
    int found = 0;
    if (!enumerate || !drop ||
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, QUEUE_SUBKEY, 0,
                      KEY_QUERY_VALUE | (take ? KEY_SET_VALUE : 0), &key) != ERROR_SUCCESS)
        return 0;
    for (index = 0; !found; ++index) {
        chars = SETUP_ROOT;
        size = sizeof(data) - sizeof(WCHAR);
        got = enumerate(key, index, name, &chars, NULL, &type, (BYTE *)data, &size);
        if (got == ERROR_MORE_DATA)
            continue; /* another program's value, longer than any of ours */
        if (got != ERROR_SUCCESS)
            break;
        data[size / sizeof(WCHAR)] = 0;
        found = queue_path(name, from, r->system_root) && type == REG_SZ &&
                queue_path(data, to, r->system_root);
    }
    if (found && take)
        found = drop(key, name) == ERROR_SUCCESS && RegFlushKey(key) == ERROR_SUCCESS;
    RegCloseKey(key);
    return found;
}

/* The net's copy of an image has a name taken from the image, so that the
 * run which closes the plan finds a copy that a power cut left and can tell
 * it by its bytes. */
static int net_name(const char *path, const struct setup_snapshot *s, char out[SETUP_ROOT])
{
    char dir[SETUP_ROOT], name[13];
    unsigned long id;
    unsigned i;
    id = ((unsigned long)s->bytes[8] << 12) | ((unsigned long)s->bytes[9] << 4) |
         (s->bytes[10] >> 4);
    lstrcpyA(name, "RDB00000.TMP");
    for (i = 0; i < 5; ++i)
        name[3 + i] = "0123456789ABCDEF"[(id >> (16 - i * 4)) & 15];
    parent(dir, path);
    return join(out, dir, name);
}

/* A power cut while the old driver gives its name to the new one could leave the
 * next start without it, and a PC without its keyboard cannot log on to run
 * Setup. So before the old file leaves the name a copy of the new driver is written and
 * flushed, and Session Manager is told to move it to the driver's name at
 * the next start, which it does only where nothing has that name. The list
 * is flushed and read back; the other entries in it stay. Once the renames
 * are on the disk the copy is deleted, so the entry then moves nothing. */
static enum setup_status heal_net(struct real_system *r, const struct setup_object *o,
                                  const struct setup_snapshot *s, const char *path,
                                  char copy[SETUP_ROOT])
{
    move_fn move = (move_fn)real_resolve("kernel32.dll", "MoveFileExA", OS_NT31);
    struct file_image im;
    char name[13];
    enum setup_status status;
    HKEY key;
    HANDLE h;
    LONG flushed;
    int kept = 0;
    if (!move || !net_name(path, s, copy)) {
        copy[0] = 0;
        return PORT_PENDING;
    }
    /* A copy that an earlier run left is used again. Anything else at that
     * name stays, and the copy takes a free one. */
    if (GetFileAttributesA(copy) != (DWORD)-1) {
        if (open_checked(r, o, copy, s, &h) == PORT_OK) {
            CloseHandle(h);
            kept = 1;
        } else if (!free_name(path, "RDB", name, copy)) {
            copy[0] = 0;
            return PORT_PENDING;
        }
    }
    if (!kept) {
        if (!resolve_image(r, o, s, &im)) {
            copy[0] = 0;
            return PORT_PENDING;
        }
        status = durable_stage(r, o, copy, s, &im);
        release_image(&im);
        if (status != PORT_OK)
            return status;
    }
    if (!move(copy, path, MOVEFILE_DELAY_UNTIL_REBOOT))
        return PORT_PENDING;
    /* Where the move finds the name taken, the copy goes. Not on NT 3.x: its
     * list has one value for a source, so a deletion would take the move's
     * place. */
    if (!named_move(r, copy, path, 0))
        (void)move(copy, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, QUEUE_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return PORT_PENDING;
    flushed = RegFlushKey(key);
    RegCloseKey(key);
    return flushed == ERROR_SUCCESS && (list_holds(r, copy, path) || named_move(r, copy, path, 0)) ?
           PORT_OK : PORT_PENDING;
}

/* Rename the checked stage into the held parent with replacement
 * disabled. A name that appears after the last check is a collision. With
 * replace the stage takes the place of the file at the name in one call. */
static enum setup_status publish_handle(set_file_info set, const struct held_path *held,
                                        HANDLE stage, const char *path, int replace)
{
    struct file_io_status io;
    struct file_rename rename;
    enum setup_status status;
    int n;
    if (!held->count)
        return PORT_PENDING;
    clear_bytes(&rename, sizeof(rename));
    n = MultiByteToWideChar(CP_ACP, 0, leaf_of(path), -1, rename.name, SETUP_ROOT);
    if (n <= 1)
        return PORT_PENDING;
    rename.length = (n - 1) * sizeof(WCHAR);
    rename.root = held->dir[held->count - 1];
    if (replace) {
        rename.replace = TRUE;
        return set(stage, &io, &rename, offsetof(struct file_rename, name) + rename.length, 10) ?
               PORT_PENDING : PORT_OK;
    }
    status = entry_name(path, 0);
    if (status != PORT_NO_CHANGE)
        return status == PORT_PENDING ? PORT_PENDING : PORT_CONFLICT;
    if (!set(stage, &io, &rename, offsetof(struct file_rename, name) + rename.length, 10))
        return PORT_OK;
    return entry_name(path, 0) == PORT_NO_CHANGE ? PORT_PENDING : PORT_CONFLICT;
}

/* NT 3.1 through 7 on FAT or NTFS, with the native setter, and on NTFS
 * the privilege that makes the SACL visible. */
static int route_qualified(const struct real_system *r)
{
    if (r->fs != FS_FAT && r->fs != FS_NTFS)
        return 0;
    if (r->family == SETUP_NT34 ? r->os < OS_NT31 || r->os > OS_NT40 :
        r->os_major < 5 || r->os_major > 6 || (r->os_major == 6 && r->os_minor > 1))
        return 0;
    return file_info_setter() && (r->fs != FS_NTFS || security_privilege());
}

/* A read-only file refuses the delete disposition, so its unlink would
 * fail after the proof is written. Such a file is held before planning. */
static enum setup_status file_effects(void *ctx, const struct setup_step *s)
{
    struct real_system *r = ctx;
    struct setup_snapshot live;
    char path[SETUP_ROOT];
    enum setup_status status;
    DWORD attrs;
    if (!route_qualified(r) || !matching(&s->expected, &s->inverse) ||
        (s->expected.presence != STATE_ABSENT && !valid_token(&s->object, &s->expected)) ||
        (s->intended.presence != STATE_ABSENT && !valid_token(&s->object, &s->intended)))
        return PORT_PENDING;
    status = inspect(r, &s->object, &live);
    if (status != PORT_OK || live.presence != STATE_PRESENT)
        return status;
    attrs = target_path(r, &s->object, path) ? GetFileAttributesA(path) : (DWORD)-1;
    return attrs != (DWORD)-1 && !(attrs & FILE_ATTRIBUTE_READONLY) ? PORT_OK : PORT_PENDING;
}

/* Hold the target's ancestors from staging through publication. The
 * stage and the target are checked and held open before the target is
 * unlinked, so a sharing or identity failure changes nothing. */
static enum setup_status replace_checked(void *ctx, const struct setup_object *o,
                                         const struct setup_snapshot *s,
                                         const struct setup_snapshot *before)
{
    struct real_system *r = ctx;
    set_file_info set = file_info_setter();
    struct file_image im;
    struct route_bind bind;
    struct held_path held;
    struct setup_snapshot live;
    char path[SETUP_ROOT], stage[SETUP_ROOT], backup[SETUP_ROOT], aside[SETUP_ROOT];
    char copy[SETUP_ROOT];
    enum setup_status status;
    HANDLE target = INVALID_HANDLE_VALUE, staged = INVALID_HANDLE_VALUE;
    int replaced = 0;
    aside[0] = copy[0] = 0;
    if (!target_path(r, o, path))
        return PORT_CONFLICT;
    if (!set || !route_qualified(r))
        return PORT_PENDING;
    status = inspect(r, o, &live);
    if (status != PORT_OK)
        return status;
    if (!matching(&live, before))
        return PORT_CONFLICT;
    if (matching(s, before))
        return PORT_OK;
    /* The legacy RDCHIDI.SYS takes this route too, and on NT 3.1 to 4.0 the
     * route lifts the hold on a present legacy preimage: the native setter is an
     * NT 3.1 export, so its unlink and rename act on checked handles. */
    /* A read-only image, present or wanted, would refuse its unlink after
     * the proof is written, so it is held before anything changes. */
    if (before->presence == STATE_PRESENT) {
        if (!valid_token(o, before) || !backup_path(r, before, backup) ||
            read_backup(backup, &im) != PORT_OK || !verify_image(o, before, &im))
            return PORT_PENDING;
        status = im.meta.attributes & FILE_ATTRIBUTE_READONLY ? PORT_PENDING : PORT_OK;
        release_image(&im);
        if (status != PORT_OK)
            return status;
    }
    if (s->presence == STATE_PRESENT) {
        status = bind_step(r, o, s, before, &bind);
        if (status != PORT_OK)
            return status;
        if (!valid_token(o, s) || !stage_path(o, &bind, path, stage) ||
            !resolve_image(r, o, s, &im))
            return PORT_PENDING;
        if (im.meta.attributes & FILE_ATTRIBUTE_READONLY) {
            release_image(&im);
            return PORT_PENDING;
        }
    }
    status = hold_path(r, path, &held);
    if (status != PORT_OK) {
        if (s->presence == STATE_PRESENT)
            release_image(&im);
        return status == PORT_NO_CHANGE ? PORT_PENDING : status;
    }
    if (s->presence == STATE_PRESENT) {
        status = durable_stage(r, o, stage, s, &im);
        release_image(&im);
    }
    if (status == PORT_OK && before->presence == STATE_PRESENT)
        status = open_checked(r, o, path, before, &target);
    if (status == PORT_OK && s->presence == STATE_PRESENT)
        status = open_checked(r, o, stage, s, &staged);
    if (status == PORT_OK && target != INVALID_HANDLE_VALUE && staged != INVALID_HANDLE_VALUE)
        status = write_proof(r, o, &bind, path, before, s);
    /* A driver that Windows may have loaded: nothing touches the old file
     * before the net is there. Then one rename replaces it, so that the name
     * is never without a file (on FAT that call is not one step on the disk,
     * which the net covers). Only where the call is refused is the file
     * deleted, or renamed aside where its deletion is refused too. */
    if (status == PORT_OK && target != INVALID_HANDLE_VALUE && staged != INVALID_HANDLE_VALUE &&
        loaded_driver(r, o->name)) {
        status = heal_net(r, o, s, path, copy);
        if (status == PORT_OK) {
            CloseHandle(target);
            target = INVALID_HANDLE_VALUE;
            replaced = publish_handle(set, &held, staged, path, 1) == PORT_OK;
            if (!replaced)
                status = open_checked(r, o, path, before, &target);
        }
    }
    if (status == PORT_OK && target != INVALID_HANDLE_VALUE) {
        status = unlink_handle(set, target, path);
        target = INVALID_HANDLE_VALUE;
        if (status == PORT_PENDING && s->presence == STATE_ABSENT)
            status = move_running(r, set, &held, o, path, before);
        else if (status == PORT_PENDING && copy[0])
            status = move_aside(r, set, &held, o, path, before, aside);
    }
    if (status == PORT_OK && staged != INVALID_HANDLE_VALUE && !replaced)
        status = publish_handle(set, &held, staged, path, 0);
    if (aside[0]) {
        move_fn move = (move_fn)real_resolve("kernel32.dll", "MoveFileExA", OS_NT31);
        /* A failed publication gives the old driver its name back. One that
         * cannot be queued for deletion stays as a file nothing loads. */
        if (status != PORT_OK)
            (void)MoveFileA(aside, path);
        else if (move)
            (void)move(aside, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
    /* The net is taken back at every end that leaves a file at the name, once
     * that file is on the disk: without its copy the order moves nothing. */
    if (copy[0] && flush_volume(r->system_root) == PORT_OK &&
        GetFileAttributesA(path) != (DWORD)-1) {
        (void)delete_path(copy);
        (void)named_move(r, copy, path, 1);
    }
    if (target != INVALID_HANDLE_VALUE)
        CloseHandle(target);
    if (staged != INVALID_HANDLE_VALUE)
        CloseHandle(staged);
    release_path(&held);
    return status;
}

/* Remove one exact file through a checked handle under held ancestors. */
static enum setup_status remove_checked(struct real_system *r, const struct setup_object *o,
                                        const char *path, const struct setup_snapshot *wanted)
{
    set_file_info set = file_info_setter();
    struct held_path held;
    enum setup_status status;
    HANDLE h;
    if (!set)
        return PORT_PENDING;
    status = hold_path(r, path, &held);
    if (status != PORT_OK)
        return status;
    status = open_checked(r, o, path, wanted, &h);
    if (status == PORT_OK)
        status = unlink_handle(set, h, path);
    release_path(&held);
    return status;
}

/* After the plan closes, by commit or rollback, remove its proofs and the
 * stages it did not publish, with the temporaries of its stages, proofs
 * and saved images. A stage is removed only while it is its exact image,
 * and a temporary only under the checks of discard_temporary. Something
 * of this plan that cannot be removed now fails the close, so the plan,
 * which lists what to retire, stays for the next run. A name that is not
 * evidently this plan's own is left; it is bound to this plan, so it is
 * never reused. */
static void retire_temporary(struct real_system *r, const char *name,
                             const struct file_image *im, unsigned *failures)
{
    char temp[SETUP_ROOT];
    struct held_path held;
    enum setup_status status;
    int ntfs;
    if (!temp_name(name, temp) || GetFileAttributesA(temp) == (DWORD)-1)
        return;
    /* The folder checked is the folder of the file that goes. */
    status = hold_path(r, temp, &held);
    if (status == PORT_OK) {
        status = private_volume(temp, &ntfs) ? discard_temporary(r, temp, im, ntfs) : PORT_PENDING;
        release_path(&held);
    } else if (status == PORT_NO_CHANGE)
        return;
    if (status != PORT_OK && status != PORT_CONFLICT)
        ++*failures;
}

static int retire_visit(struct real_system *r, void *ctx, const struct route_bind *b,
                        const struct setup_object *o, const struct setup_snapshot *expected,
                        const struct setup_snapshot *intended, const struct setup_snapshot *inverse,
                        const struct setup_snapshot *original)
{
    const struct setup_snapshot *images[4];
    char path[SETUP_ROOT], name[SETUP_ROOT];
    struct route_bind bound = *b;
    struct file_image im;
    unsigned *failures = ctx, direction, i;
    if (!target_path(r, o, path))
        return 1;
    for (direction = 0; direction < 2; ++direction) {
        const struct setup_snapshot *from = direction ? intended : expected;
        const struct setup_snapshot *to = direction ? inverse : intended;
        bound.direction = direction;
        if (to->presence != STATE_PRESENT || !valid_token(o, to))
            continue;
        if (from->presence == STATE_PRESENT && proof_path(r, o, &bound, name)) {
            if (proof_matches(name, &bound, path, from, to) && !delete_path(name))
                ++*failures;
            retire_temporary(r, name, NULL, failures);
        }
        if (stage_path(o, &bound, path, name)) {
            if (GetFileAttributesA(name) != (DWORD)-1) {
                enum setup_status status = remove_checked(r, o, name, to);
                if (status != PORT_OK && status != PORT_CONFLICT)
                    ++*failures;
            }
            /* Without the image a leftover cannot be told from a foreign file. */
            if (resolve_image(r, o, to, &im)) {
                retire_temporary(r, name, &im, failures);
                release_image(&im);
            }
        }
    }
    images[0] = expected;
    images[1] = intended;
    images[2] = inverse;
    images[3] = original;
    /* The net's copy that a power cut left goes while it is exactly one of
     * this plan's images. */
    for (i = 0; i < 4 && loaded_driver(r, o->name); ++i) {
        if (images[i]->presence != STATE_PRESENT || !valid_token(o, images[i]) ||
            !net_name(path, images[i], name))
            continue;
        if (GetFileAttributesA(name) != (DWORD)-1) {
            enum setup_status status = remove_checked(r, o, name, images[i]);
            if (status != PORT_OK && status != PORT_CONFLICT)
                ++*failures;
        }
        /* The temporary of a copy that was cut while it was written. */
        if (resolve_image(r, o, images[i], &im)) {
            retire_temporary(r, name, &im, failures);
            release_image(&im);
        }
    }
    for (i = 0; i < 4; ++i)
        if (valid_token(o, images[i]) && backup_path(r, images[i], name))
            retire_temporary(r, name, NULL, failures);
    return 1;
}

/* The volume of a chosen application folder, where it is neither Windows' nor
 * the record's. One that is gone has nothing left to write. */
static enum setup_status flush_programs(const struct real_system *r)
{
    char root[] = "X:\\";
    if (!r->install_dir[0] || upper(r->install_dir[0]) == upper(r->system_root[0]) ||
        upper(r->install_dir[0]) == upper(r->record_dir[0]))
        return PORT_OK;
    root[0] = r->install_dir[0];
    return GetDriveTypeA(root) == DRIVE_NO_ROOT ? PORT_OK : flush_volume(root);
}

/* A plan that does not validate names nothing attributable, and an
 * unreadable one fails the erase that follows. */
static enum setup_status retire_route(struct real_system *r)
{
    unsigned failures = 0;
    enum setup_status status = plan_scan(r, NULL, NULL);
    if (status != PORT_OK)
        return PORT_OK;
    status = plan_scan(r, retire_visit, &failures);
    if (status == PORT_OK && failures)
        status = PORT_PENDING;
    if (status == PORT_OK &&
        (flush_volume(r->system_root) != PORT_OK || flush_volume(r->record_dir) != PORT_OK ||
         flush_programs(r) != PORT_OK))
        status = PORT_FAILURE;
    return status;
}

static int wide_prefix(const WCHAR *name, const char *prefix)
{
    while (*prefix) {
        if (*name > 127 || upper((char)*name++) != upper(*prefix++))
            return 0;
    }
    return 1;
}

static int queue_path(const WCHAR *name, const char *path, const char *system_root)
{
    if (wide_prefix(name, "\\??\\"))
        name += 4;
    else if (wide_prefix(name, "\\DosDevices\\"))
        name += 12;
    else if (wide_prefix(name, "\\SystemRoot\\") && *system_root) {
        unsigned i;
        for (i = 0; system_root[i]; ++i)
            if (upper(path[i]) != upper(system_root[i]))
                return 0;
        path += lstrlenA(system_root);
        name += 11;
    }
    return wide_prefix(name, path) && !name[lstrlenA(path)];
}

/* Session Manager stores source/destination pairs, with an empty
 * destination for delete. Accept the old DOS-device spelling and empty
 * tail as well as the native DOS prefix and explicit final terminator.
 * A plain destination is a rename. The NT 5.x replacement form marks
 * its destination with '!'. Check the actual entry written by the OS;
 * an older API that cannot queue a replacement is not emulated by
 * inserting an independent delete into the shared queue. */
static int scan_queue(const WCHAR *data, DWORD units, const char *target,
                      const char *stage, const char *root, int *operation)
{
    DWORD at = 0, from, to;
    int match, bang;
    *operation = 0;
    while (at < units && data[at]) {
        from = at;
        while (at < units && data[at])
            ++at;
        if (++at >= units)
            return 0;
        to = at;
        while (at < units && data[at])
            ++at;
        if (at == units || (at + 1 == units && at != to))
            return 0;
        ++at;
        bang = data[to] == L'!';
        match = 0;
        if (queue_path(data + from, target, root))
            match = !data[to] ? 1 : -1;
        else if (queue_path(data + to + bang, target, root))
            match = queue_path(data + from, stage, root) ? (bang ? 2 : 3) : -1;
        else if (queue_path(data + from, stage, root) ||
                 queue_path(data + to + bang, stage, root))
            match = -1;
        if (match) {
            if (*operation || match < 0)
                *operation = -1;
            else
                *operation = match;
        }
    }
    while (at < units)
        if (data[at++])
            return 0;
    return 1;
}

static enum setup_status query_queue(const char *target, const char *stage,
                                      const char *root, int *operation)
{
    HKEY key;
    LONG error;
    DWORD type, size = 0, actual;
    WCHAR *data;
    *operation = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, QUEUE_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return PORT_FAILURE;
    error = RegQueryValueExW(key, QUEUE_VALUE, NULL, &type, NULL, &size);
    if (error == ERROR_SUCCESS) {
        if (type != REG_MULTI_SZ || !size || size % sizeof(WCHAR)) {
            error = ERROR_INVALID_DATA;
        } else {
            data = HeapAlloc(GetProcessHeap(), 0, size);
            if (!data) {
                error = ERROR_NOT_ENOUGH_MEMORY;
            } else {
                actual = size;
                error = RegQueryValueExW(key, QUEUE_VALUE, NULL, &type, (BYTE *)data, &actual);
                if (error == ERROR_SUCCESS &&
                    (type != REG_MULTI_SZ || actual != size ||
                     !scan_queue(data, actual / sizeof(WCHAR), target, stage, root, operation)))
                    error = ERROR_INVALID_DATA;
                HeapFree(GetProcessHeap(), 0, data);
            }
        }
    } else if (error == ERROR_FILE_NOT_FOUND) {
        error = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return error == ERROR_SUCCESS ? PORT_OK : PORT_FAILURE;
}

static enum setup_status read_deferred(void *ctx, const struct setup_object *o,
                                       struct setup_snapshot *s)
{
    struct real_system *r = ctx;
    char path[SETUP_ROOT], stage[SETUP_ROOT];
    struct file_image im;
    int operation;
    enum setup_status status;
    clear_bytes(s, sizeof(*s));
    if (o->kind != OBJ_DEFERRED || !target_path(r, o, path) ||
        !staged_name(o, path, ".QUE", stage) ||
        query_queue(path, stage, r->system_root, &operation) != PORT_OK)
        return PORT_FAILURE;
    if (operation < 0)
        return PORT_CONFLICT;
    if (!operation) {
        s->presence = STATE_ABSENT;
    } else if (operation == 1) {
        /* A target-only entry has no transaction identifier. */
        return PORT_PENDING;
    } else {
        if (operation == 3) {
            if (GetFileAttributesA(path) != (DWORD)-1)
                return PORT_CONFLICT;
            if (!missing(GetLastError()))
                return PORT_FAILURE;
        }
        status = capture(r, stage, &im);
        if (status != PORT_OK)
            return status == PORT_NO_CHANGE ? PORT_PENDING : status;
        token(o, &im, s);
        release_image(&im);
    }
    return PORT_OK;
}

static enum setup_status queue_precheck(struct real_system *r, const struct setup_object *o)
{
    struct setup_snapshot current;
    enum setup_status status = read_deferred(r, o, &current);
    if (status != PORT_OK)
        return status;
    return current.presence == STATE_ABSENT ? PORT_OK : PORT_CONFLICT;
}

static enum setup_status write_deferred(void *ctx, const struct setup_object *o,
                                        const struct setup_snapshot *s)
{
    struct real_system *r = ctx;
    move_fn move = move_ex();
    char path[SETUP_ROOT], stage[SETUP_ROOT];
    enum setup_status status;
    struct file_image im;
    int ok;
    if (!move || s->presence != STATE_PRESENT || o->kind != OBJ_DEFERRED ||
        !target_path(r, o, path) || !staged_name(o, path, ".QUE", stage))
        return PORT_FAILURE;
    status = queue_precheck(r, o);
    if (status != PORT_OK)
        return status;
    if (s->type == SETUP_DELETE && !s->length) {
        if (flush_path(path) != PORT_OK)
            return PORT_FAILURE;
        /* MoveFileEx cannot attach a unique identity to a delete entry.
         * Even an exact entry after append could belong to another writer. */
        return PORT_PENDING;
    }
    if (r->os_major < 5) {
        if (GetFileAttributesA(path) != (DWORD)-1)
            return PORT_CONFLICT;
        if (!missing(GetLastError()))
            return PORT_FAILURE;
    }
    if (!resolve_image(r, o, s, &im))
        return PORT_FAILURE;
    ok = durable_stage(r, o, stage, s, &im) == PORT_OK;
    release_image(&im);
    if (!ok)
        return PORT_FAILURE;
    status = queue_precheck(r, o);
    if (status != PORT_OK)
        return status;
    return move(stage, path, MOVEFILE_DELAY_UNTIL_REBOOT |
                (r->os_major >= 5 ? MOVEFILE_REPLACE_EXISTING : 0)) ?
           PORT_OK : PORT_FAILURE;
}

static enum setup_status flush_deferred(void *ctx, const struct setup_object *o)
{
    HKEY key;
    LONG status;
    (void)ctx;
    (void)o;
    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, QUEUE_KEY, 0, KEY_QUERY_VALUE, &key);
    if (status != ERROR_SUCCESS)
        return PORT_FAILURE;
    status = RegFlushKey(key);
    RegCloseKey(key);
    return status == ERROR_SUCCESS ? PORT_OK : PORT_FAILURE;
}

static enum setup_status flush_file(void *ctx, const struct setup_object *o)
{
    char path[SETUP_ROOT];
    return target_path(ctx, o, path) ? flush_path(path) : PORT_FAILURE;
}

static enum setup_status flush_namespace(void *ctx, const struct setup_object *o)
{
    char path[SETUP_ROOT];
    struct real_system *r = ctx;
    char dir[SETUP_ROOT];
    HANDLE h;
    int ok;
    if (!target_path(r, o, path))
        return PORT_FAILURE;
    if (r->fs == FS_NTFS) {
        parent(dir, path);
        h = CreateFileA(dir, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            ok = FlushFileBuffers(h);
            CloseHandle(h);
            if (ok)
                return PORT_OK;
        }
    }
    return flush_volume(path);
}

static enum setup_status barrier(void *ctx)
{
    struct real_system *r = ctx;
    /* Each writer flushes and closes its data handles before returning.
     * The file port uses the root and record volumes and the queue hive. */
    if (flush_volume(r->system_root) != PORT_OK)
        return PORT_FAILURE;
    if (upper(r->system_root[0]) != upper(r->record_dir[0]) &&
        flush_volume(r->record_dir) != PORT_OK)
        return PORT_FAILURE;
    if (flush_programs(r) != PORT_OK)
        return PORT_FAILURE;
    return flush_deferred(r, NULL);
}

static int retained(const struct setup_snapshot *candidate, const struct setup_entry *entries,
                    unsigned count)
{
    unsigned i, j;
    DWORD key = decode_word(candidate->bytes + 8);
    for (i = 0; i < count; ++i) {
        const struct setup_snapshot *images[4];
        images[0] = &entries[i].original;
        images[1] = &entries[i].installed;
        images[2] = &entries[i].live;
        images[3] = &entries[i].old_default;
        for (j = 0; j < 4; ++j)
            if (images[j]->type == SETUP_BACKUP && images[j]->length == TOKEN_SIZE &&
                decode_word(images[j]->bytes + 8) == key)
                return 1;
    }
    return 0;
}

static int valid_retirement_plan(struct setup_saved_plan *saved)
{
    const unsigned off = offsetof(struct setup_saved_plan, checksum);
    const unsigned start = off + sizeof(saved->checksum);
    const unsigned char *bytes = (const unsigned char *)saved;
    const DWORD zero = 0;
    unsigned extent;
    DWORD sum;
    if (saved->version != SETUP_PLAN_FORMAT || saved->length != sizeof(*saved) ||
        saved->plan.count > SETUP_LIMIT)
        return 0;
    extent = offsetof(struct setup_saved_plan, steps) +
             saved->plan.count * sizeof(saved->steps[0]);
    sum = crc(crc(crc(MAXDWORD, bytes, off), &zero, sizeof(zero)),
              bytes + start, extent - start);
    return ~sum == saved->checksum;
}

static int retire_image(struct real_system *r, const struct setup_object *o,
                        const struct setup_snapshot *s, const struct setup_entry *entries,
                        unsigned count)
{
    char path[SETUP_ROOT];
    struct file_image im;
    enum setup_status status;
    if (!valid_token(o, s) || retained(s, entries, count))
        return 1;
    if (!backup_path(r, s, path))
        return 0;
    status = read_backup(path, &im);
    if (status == PORT_NO_CHANGE)
        return 1;
    if (status != PORT_OK || !verify_image(o, s, &im))
        return 0;
    release_image(&im);
    return flush_path(path) == PORT_OK && delete_path(path);
}

static enum setup_status retire(void *ctx, const struct setup_entry *entries, unsigned count)
{
    struct real_system *r = ctx;
    struct setup_saved_plan *saved;
    unsigned i;
    int ok;
    /* Finalize has already published both selectors. Only reclaim
     * attributable images of this completed plan, never arbitrary BAKs. */
    saved = HeapAlloc(GetProcessHeap(), 0, sizeof(*saved));
    if (!saved)
        return PORT_FAILURE;
    ok = store_read(r, STORE_PLAN, saved, sizeof(*saved)) == PORT_OK &&
         valid_retirement_plan(saved) &&
         count <= SETUP_LIMIT;
    for (i = 0; ok && i < saved->plan.count; ++i) {
        const struct setup_step *s = &saved->steps[i];
        char path[SETUP_ROOT];
        if (s->action == STEP_PROVIDER_REGISTRATION) {
            unsigned k;
            for (k = 0; ok && k < s->related_count && k < SETUP_EFFECT_LIMIT(s->object.kind); ++k) {
                const struct setup_effect *e = &s->related[k];
                if (e->object.kind == OBJ_FILE)
                    ok = retire_image(r, &e->object, &e->first_original, entries, count) &&
                         retire_image(r, &e->object, &e->inverse, entries, count) &&
                         retire_image(r, &e->object, &e->intended, entries, count);
            }
            continue;
        }
        if (s->object.kind != OBJ_FILE || (s->action != STEP_WRITE &&
                                           s->action != STEP_DEFER_FILE))
            continue;
        ok = target_path(r, &s->object, path) &&
             retire_image(r, &s->object, &s->first_original, entries, count) &&
             retire_image(r, &s->object, &s->inverse, entries, count) &&
             retire_image(r, &s->object, &s->intended, entries, count);
    }
    HeapFree(GetProcessHeap(), 0, saved);
    return ok ? flush_volume(r->record_dir) : PORT_FAILURE;
}

static DWORD local_identity_bits(void)
{
    SYSTEMTIME now;
    DWORD bits = GetTickCount() ^ GetCurrentProcessId();

    GetSystemTime(&now);
    return hash(bits, &now, sizeof(now));
}

/* Zero means no nonce. Only the Setup restart nonce accepts the local
 * inputs alone. The calibration witness requires a usable local UUID. */
static DWORD witness_nonce(int local_fallback)
{
    typedef LONG (WINAPI *uuid_create)(GUID *);
    uuid_create create = (uuid_create)real_resolve("rpcrt4.dll", "UuidCreate", OS_NT31);
    GUID uuid;
    DWORD nonce = local_fallback ? local_identity_bits() : 2166136261UL;
    int unique = 0;

    /* Old RPC runtimes can lack a UUID address on machines without a NIC. */
    if (create) {
        LONG status = create(&uuid);
        /* Local uniqueness suffices. The nonce is public and the key is protected. */
        if (status == ERROR_SUCCESS || status == RPC_S_UUID_LOCAL_ONLY) {
            nonce = hash(nonce, &uuid, sizeof(uuid));
            unique = 1;
        }
    }
    if (!unique && !local_fallback)
        return 0;
    return nonce ? nonce : 1;
}

static int witness_acl_ok(const struct real_system *r, HKEY key)
{
    DWORD descriptor[32];
    DWORD size = sizeof(descriptor);

    return RegGetKeySecurity(key, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                             descriptor, &size) == ERROR_SUCCESS &&
           size <= sizeof(descriptor) &&
           private_descriptor(descriptor, size, r->os_major >= 5, CALIBRATION_ACL);
}

static unsigned long volatile_witness(const struct real_system *r, unsigned view, int establish,
                                      const char *path, const char *leaf, int local_fallback)
{
    struct private_security security;
    HKEY parent, key;
    DWORD nonce = 0, type, size = sizeof(nonce);
    LONG status;
    const REGSAM access = KEY_QUERY_VALUE | READ_CONTROL | view |
                          (establish ? KEY_SET_VALUE : 0);

    /* The hardware hive is rebuilt at boot, including any pre-existing key. */
    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path,
                           0, access, &key);
    if (establish && (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND)) {
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, WITNESS_PARENT, 0,
                          KEY_CREATE_SUB_KEY | view, &parent) != ERROR_SUCCESS)
            return 0;
        status = RegCreateKeyExA(parent, leaf, 0, NULL, REG_OPTION_VOLATILE,
                                 access, private_attributes(&security, r, 1, CALIBRATION_ACL),
                                 &key, NULL);
        RegCloseKey(parent);
    }
    if (status != ERROR_SUCCESS)
        return 0;
    if (witness_acl_ok(r, key)) {
        status = RegQueryValueExA(key, "BootNonce", NULL, &type, (BYTE *)&nonce, &size);
        if (establish && status == ERROR_FILE_NOT_FOUND) {
            nonce = witness_nonce(local_fallback);
            if (nonce && RegSetValueExA(key, "BootNonce", 0, REG_DWORD,
                                        (const BYTE *)&nonce, sizeof(nonce)) != ERROR_SUCCESS)
                nonce = 0;
        } else if (status != ERROR_SUCCESS || type != REG_DWORD || size != sizeof(nonce)) {
            nonce = 0;
        }
    }
    RegCloseKey(key);
    return nonce;
}

unsigned long real_calibration_witness(const struct real_system *r, unsigned view, int establish)
{
    return volatile_witness(r, view, establish, WITNESS_PARENT "\\" CALIBRATION_KEY,
                            CALIBRATION_KEY, 0);
}

unsigned long real_setup_boot_witness(const struct real_system *r, int establish)
{
    return volatile_witness(r, 0, establish, WITNESS_PARENT "\\" SETUP_BOOT_KEY,
                            SETUP_BOOT_KEY, 1);
}

/* Only a missing key says so. One that is there and cannot be read does not. */
int real_setup_boot_unmarked(void)
{
    HKEY key;
    LONG status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, WITNESS_PARENT "\\" SETUP_BOOT_KEY, 0,
                                KEY_QUERY_VALUE | READ_CONTROL, &key);

    if (status == ERROR_SUCCESS)
        RegCloseKey(key);
    return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND;
}

static unsigned long new_identity(void *ctx)
{
    struct real_system *r = ctx;
    DWORD bits = hash(local_identity_bits(), r->system_root, lstrlenA(r->system_root));
    return bits ? bits : 1;
}

void real_fill_files(struct real_system *r, struct setup_files_port *p)
{
    r->source_snapshot = source_snapshot;
    p->inspect = inspect;
    p->read_deferred = read_deferred;
    p->read_private = read_private;
    p->replace = NULL;
    p->replace_checked = NULL;
    r->fact_file_effects = NULL;
    converted_volume = volume_was_converted(r);
    if (converted_volume)
        r->fs = FS_FAT;
    if (route_qualified(r)) {
        p->replace_checked = replace_checked;
        r->fact_file_effects = file_effects;
        r->fact_exact_routes |= 1U << OBJ_FILE;
    }
    p->write_deferred = write_deferred;
    p->write_private = write_private;
    p->flush_file = flush_file;
    p->flush_namespace = flush_namespace;
    p->flush_deferred = flush_deferred;
}

void real_fill_stores(struct real_system *r, struct setup_apply_port *p)
{
    (void)r;
    p->file_intermediate = file_intermediate;
    p->image = image;
    p->save = save;
    p->read = store_read;
    p->write = store_write;
    p->flush = store_flush;
    p->erase = store_erase;
    p->barrier = barrier;
    p->retire = retire;
    p->new_identity = new_identity;
}


static int calibration_receipt_path(void *ctx, unsigned slot, char *path)
{
    return slot < 2 && record_path(ctx, slot ? RDCH_RECEIPT_SLOT1 : RDCH_RECEIPT_SLOT0, path);
}

static enum rdch_receipt_read calibration_receipt_read(void *ctx, unsigned slot,
                                                       rdch_u8 *buf, unsigned *length)
{
    char path[SETUP_ROOT];
    HANDLE h;
    BY_HANDLE_FILE_INFORMATION info;
    DWORD bytes;
    int ok;

    if (!calibration_receipt_path(ctx, slot, path))
        return RDCH_RECEIPT_UNREADABLE;
    h = open_file(path, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? RDCH_RECEIPT_MISSING : RDCH_RECEIPT_UNREADABLE;
    ok = private_file_info(h, &info);
    if (ok) {
        *length = info.nFileSizeHigh || info.nFileSizeLow > RDCH_RECEIPT_SIZE ?
                  RDCH_RECEIPT_SIZE + 1 : info.nFileSizeLow;
        bytes = *length > RDCH_RECEIPT_SIZE ? RDCH_RECEIPT_SIZE : *length;
        ok = !bytes || transfer(h, buf, bytes, 0);
    }
    return CloseHandle(h) && ok ? RDCH_RECEIPT_PRESENT : RDCH_RECEIPT_UNREADABLE;
}

static int calibration_receipt_write(void *ctx, unsigned slot, const rdch_u8 *buf,
                                     unsigned length)
{
    char path[SETUP_ROOT];
    return length == RDCH_RECEIPT_SIZE && calibration_receipt_path(ctx, slot, path) &&
           write_record(ctx, path, buf, length) == PORT_OK;
}

static int calibration_receipt_flush(void *ctx, unsigned slot)
{
    char path[SETUP_ROOT];
    return calibration_receipt_path(ctx, slot, path) &&
           flush_volume(path) == PORT_OK;
}

static int calibration_receipt_delete(void *ctx, unsigned slot)
{
    char path[SETUP_ROOT];
    return calibration_receipt_path(ctx, slot, path) && delete_path(path);
}

const struct rdch_receipt_io real_calibration_receipts = {
    calibration_receipt_read, calibration_receipt_write,
    calibration_receipt_flush, calibration_receipt_delete
};

int real_calibration_target(struct real_system *r, char *path)
{
    /* The installer permits ACL-free recovery media. A client must
     * have a private record before accepting a command from it. */
    return r->fs == FS_NTFS && record_path(r, "HEAD0.BIN", path);
}

void real_calibration_read_port(struct real_system *r, struct setup_ports *ports,
                                struct setup_apply_port *apply)
{
    ports->context = apply->context = r;
    apply->targets = ports;
    apply->read = store_read;
    apply->write = store_write;
    apply->flush = store_flush;
}

static HANDLE calibration_image_open(
    struct real_system *r, const struct setup_generation *inventory, char *client)
{
    static const char early[] = "RDCHID\\RDCHCFN.EXE";
    static const char later[] = "RDCHID\\RDCHCF32.EXE";
    const char *name = r->os == OS_NT31 || r->os == OS_NT35 ? early : later;
    const struct setup_entry *entry;
    struct file_image im;
    HANDLE image;
    unsigned i;
    int ok;

    for (i = 0; i < inventory->count; ++i) {
        entry = &inventory->entries[i];
        if (entry->object.kind == OBJ_FILE && lstrcmpA(entry->object.name, name) == 0)
            break;
    }
    if (i == inventory->count || !(entry->flags & ENTRY_OWNED) ||
        (entry->flags & ENTRY_SHARED) || entry->owners != CMP_COMMON ||
        !target_path(r, &entry->object, client))
        return INVALID_HANDLE_VALUE;

    image = open_file(client, GENERIC_READ);
    if (image == INVALID_HANDLE_VALUE)
        return image;
    ok = capture(r, client, &im) == PORT_OK;
    if (ok) {
        ok = verify_image(&entry->object, &entry->installed, &im);
        release_image(&im);
    }
    if (ok)
        return image;
    CloseHandle(image);
    return INVALID_HANDLE_VALUE;
}

int real_calibration_image(struct real_system *r, const struct setup_generation *inventory,
                           char *path)
{
    HANDLE image = calibration_image_open(r, inventory, path);
    if (image == INVALID_HANDLE_VALUE)
        return 0;
    CloseHandle(image);
    return 1;
}

/* This sibling has the parent ACL with no inheritance. Neither the
 * private record directory nor its files need any extra ACEs. */
static int disposition_path(struct real_system *r, char *path, int *exists)
{
    char app[SETUP_ROOT];
    DWORD attrs;
    if (r->fs != FS_NTFS || !record_parent_path(r, app) ||
        !record_parent_ok(r, app, 1, 0) || !join(path, app, "DISPOSITION"))
        return 0;
    attrs = GetFileAttributesA(path);
    *exists = attrs != (DWORD)-1;
    return *exists ? !(attrs & (REPARSE | 0x4800 | FILE_ATTRIBUTE_DIRECTORY)) &&
                     private_acl_ok(r, path, 1, DISPOSITION_ACL) : missing(GetLastError());
}

void *real_calibration_public_lock(struct real_system *r)
{
    char path[SETUP_ROOT];
    HANDLE h;
    BY_HANDLE_FILE_INFORMATION info;
    int exists;
    if (!disposition_path(r, path, &exists) || !exists)
        return NULL;
    h = open_file(path, GENERIC_READ);
    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    /* A byte beyond EOF serializes readers that may prompt. The open
     * denies writers and replacement until the client releases admission. */
    if (private_file_info(h, &info) && LockFile(h, 4096, 0, 1, 0))
        return h;
    CloseHandle(h);
    return NULL;
}

int real_calibration_disposition(struct real_system *r, unsigned long identity)
{
    char path[SETUP_ROOT];
    DWORD data[3];
    int exists;
    return identity && disposition_path(r, path, &exists) && exists &&
           read_record(path, data, sizeof(data), 0) == PORT_OK &&
           data[0] == 1 && data[1] == identity && data[2] == 1;
}

int real_calibration_publish(struct real_system *r, unsigned long identity, int allowed)
{
    char path[SETUP_ROOT];
    struct private_security security;
    DWORD data[3];
    HANDLE h;
    BY_HANDLE_FILE_INFORMATION info;
    int exists, ok;

    if (r->fs != FS_NTFS)
        return !allowed;
    if (!disposition_path(r, path, &exists))
        return 0;
    if (!exists && !allowed)
        return 1;
    data[0] = 1;
    data[1] = identity;
    data[2] = allowed != 0;
    h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ,
                    private_attributes(&security, r, 1, DISPOSITION_ACL),
                    exists ? OPEN_EXISTING : CREATE_NEW, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    ok = private_file_info(h, &info) && private_acl_ok(r, path, 1, DISPOSITION_ACL) &&
         transfer(h, data, sizeof(data), 1) && SetEndOfFile(h) && FlushFileBuffers(h);
    CloseHandle(h);
    return ok && flush_volume(path) == PORT_OK;
}

static HANDLE public_image_open(struct real_system *r, char *client)
{
    char app[SETUP_ROOT];
    HANDLE image;
    BY_HANDLE_FILE_INFORMATION info;
    if (r->os_major < 5 || r->fs != FS_NTFS || !record_parent_path(r, app) ||
        !record_parent_ok(r, app, 1, 0) || !join(client, app, "RDCHCF32.EXE"))
        return INVALID_HANDLE_VALUE;
    image = open_file(client, GENERIC_READ);
    if (image != INVALID_HANDLE_VALUE &&
        (!private_file_info(image, &info) || !private_acl_ok(r, client, 1, 1))) {
        CloseHandle(image);
        image = INVALID_HANDLE_VALUE;
    }
    return image;
}

int real_calibration_public_image(struct real_system *r, char *path)
{
    HANDLE image = public_image_open(r, path);
    if (image == INVALID_HANDLE_VALUE)
        return 0;
    CloseHandle(image);
    return 1;
}

int real_calibration_first_use(struct real_system *r)
{
    char client[SETUP_ROOT], command[SETUP_ROOT + 32];
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    HANDLE image;
    int ok;

    image = public_image_open(r, client);
    if (image == INVALID_HANDLE_VALUE)
        return 0;
    clear_bytes(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    wsprintfA(command, "\"%s\" /CALIBRATE /FIRSTUSE", client);
    ok = CreateProcessA(client, command, NULL, NULL, FALSE, 0, NULL,
                        r->install_dir, &startup, &process);
    CloseHandle(image);
    if (ok) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    return ok;
}

unsigned long real_calibration_child(struct real_system *r, const struct setup_generation *inventory,
                                     unsigned long attempt, int *started)
{
    char client[SETUP_ROOT], record[SETUP_ROOT], command[2 * SETUP_ROOT + 90];
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    HANDLE image;
    MSG msg;
    DWORD status, code = 3;
    int quit = 0, quit_code = 0, ok;

    if (started)
        *started = 0;
    if (!inventory->identity || inventory->removal_marker ||
        inventory->count > SETUP_LIMIT || lstrcmpA(inventory->root, r->system_root) ||
        !record_path(r, "HEAD0.BIN", record))
        return code;
    image = calibration_image_open(r, inventory, client);
    if (image == INVALID_HANDLE_VALUE)
        return code;

    clear_bytes(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    if (attempt)
        wsprintfA(command, "\"%s\" /CALIBRATE /SETUPRUN /TARGET \"%s\" /ROUTE NT /ATTEMPT %lu",
                  client, record, attempt);
    else
        wsprintfA(command, "\"%s\" /CALIBRATE /SETUPQUERY /TARGET \"%s\" /ROUTE NT",
                  client, record);
    ok = CreateProcessA(client, command, NULL, NULL, FALSE, 0, NULL,
                        r->install_dir, &startup, &process);
    CloseHandle(image);
    if (!ok)
        return code;
    if (started)
        *started = 1;

    CloseHandle(process.hThread);
    for (;;) {
        status = MsgWaitForMultipleObjects(1, &process.hProcess, FALSE, INFINITE, QS_ALLINPUT);
        if (status == WAIT_OBJECT_0) {
            if (!GetExitCodeProcess(process.hProcess, &code) || code > 7)
                code = 3;
            break;
        }
        if (status != WAIT_OBJECT_0 + 1) {
            code = 3;
            break;
        }
        while (WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT &&
               PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                quit = 1;
                quit_code = (int)msg.wParam;
            } else {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
        }
    }
    CloseHandle(process.hProcess);
    if (quit)
        PostQuitMessage(quit_code);
    return code;
}
