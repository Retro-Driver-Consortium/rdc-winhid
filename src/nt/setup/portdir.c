/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The folder Setup installs in (record 0050): whether an installation is in
 * one, which others can be taken, and the registry's word for it. */
#include <windows.h>
#include "setupreal.h"

#define ATTRIBUTE_LINK 0x400
#define NATIVE_VIEW 0x100

enum look { LOOK_NONE, LOOK_EMPTY, LOOK_HELD, LOOK_NO_DISK, LOOK_LINK, LOOK_FAIL };

static int missing(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

/* A letter made by SUBST is not there at the next start. */
static int substituted(char letter)
{
    typedef DWORD (WINAPI *query_fn)(LPCSTR, LPSTR, DWORD);
    query_fn query = (query_fn)real_resolve("kernel32.dll", "QueryDosDeviceA", OS_NT31);
    char name[] = "X:", target[SETUP_ROOT];
    name[0] = letter;
    return query && query(name, target, sizeof(target)) &&
           target[0] == '\\' && target[1] == '?' && target[2] == '?' && target[3] == '\\';
}

static int no_root(const char *folder)
{
    char root[] = "X:\\";
    root[0] = folder[0];
    return GetDriveTypeA(root) == DRIVE_NO_ROOT;
}

/* folder gets the names the disk has for those of its parts that are there:
 * the file port compares them, and takes no 8.3 name of a longer one. */
static enum look look(char folder[SETUP_FOLDER], unsigned long *longest)
{
    char root[] = "X:\\", path[SETUP_FOLDER + 4], real[SETUP_FOLDER];
    WIN32_FIND_DATAA found;
    DWORD attributes, parts = 0;
    HANDLE find;
    UINT mode;
    unsigned i, n = 3, start = 3;
    int known, held = 0;

    *longest = 255;
    root[0] = folder[0];
    if (GetDriveTypeA(root) != DRIVE_FIXED || substituted(folder[0]))
        return LOOK_NO_DISK;
    /* No box for a disk that is not ready. */
    mode = SetErrorMode(SEM_FAILCRITICALERRORS);
    known = GetVolumeInformationA(root, NULL, 0, NULL, &parts, NULL, NULL, 0);
    SetErrorMode(mode);
    if (!known)
        return LOOK_FAIL;
    *longest = parts;
    lstrcpyA(real, root);
    for (i = 3; ; ++i) {
        if (folder[i] && folder[i] != '\\')
            continue;
        for (n = 0; n < i; ++n)
            path[n] = folder[n];
        path[n] = 0;
        attributes = GetFileAttributesA(path);
        if (attributes == (DWORD)-1)
            /* What is below a folder that is not there is not there. */
            return missing(GetLastError()) ? LOOK_NONE : LOOK_FAIL;
        if (attributes & ATTRIBUTE_LINK)
            return LOOK_LINK;
        if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
            return LOOK_HELD;
        find = FindFirstFileA(path, &found);
        if (find == INVALID_HANDLE_VALUE)
            return LOOK_FAIL;
        FindClose(find);
        /* The rest of the name goes behind the longer part. */
        if (lstrcmpiA(found.cFileName, path + start)) {
            char longer[SETUP_ROOT * 2];
            for (n = 0; n < start; ++n)
                longer[n] = folder[n];
            longer[n] = 0;
            lstrcatA(longer, found.cFileName);
            n = (unsigned)lstrlenA(longer);
            lstrcatA(longer, folder + i);
            if (!setup_folder_text(longer, real))
                return LOOK_FAIL;
            lstrcpyA(folder, real);
            i = n;
        }
        if (!folder[i])
            break;
        start = i + 1;
    }
    lstrcpyA(path, folder);
    lstrcatA(path, "\\*");
    find = FindFirstFileA(path, &found);
    if (find == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? LOOK_EMPTY : LOOK_FAIL;
    do
        held = lstrcmpA(found.cFileName, ".") && lstrcmpA(found.cFileName, "..");
    while (!held && FindNextFileA(find, &found));
    if (!held && GetLastError() != ERROR_NO_MORE_FILES) {
        FindClose(find);
        return LOOK_FAIL;
    }
    FindClose(find);
    return held ? LOOK_HELD : LOOK_EMPTY;
}

void real_folder_default(const struct real_system *r, char *out)
{
    lstrcpyA(out, r->system_root);
    lstrcatA(out, "\\RDCHID");
}

static int is_default(const struct real_system *r, const char *folder)
{
    char def[SETUP_ROOT + 8];
    real_folder_default(r, def);
    return !lstrcmpiA(folder, def);
}

static LONG open_key(const struct real_system *r, const char *name, REGSAM access, HKEY *key)
{
    return RegOpenKeyExA(HKEY_LOCAL_MACHINE, name, 0,
                         access | (r->arch == ARCH_AMD64 && r->os_major >= 5 ? NATIVE_VIEW : 0), key);
}

/* 1 an installation is recorded, 0 none, -1 that cannot be read. */
static int recorded(const struct real_system *r)
{
    char path[SETUP_ROOT + 4];
    WIN32_FIND_DATAA found;
    HANDLE find;
    HKEY key;
    LONG status;
    int any = 0;

    if (r->family != SETUP_NT34) {
        status = open_key(r, "Software\\RDC\\WinHid\\Setup", KEY_QUERY_VALUE, &key);
        if (status == ERROR_SUCCESS) {
            /* Without its state it only keeps what the user left out, or
             * was cut before anything changed. */
            status = RegQueryValueExA(key, "State", NULL, NULL, NULL, NULL);
            RegCloseKey(key);
            if (status == ERROR_SUCCESS)
                return 1;
        }
        return missing((DWORD)status) ? 0 : -1;
    }
    lstrcpyA(path, r->record_dir);
    lstrcatA(path, "\\*");
    find = FindFirstFileA(path, &found);
    if (find == INVALID_HANDLE_VALUE)
        return missing(GetLastError()) ? 0 : -1;
    do
        any = lstrcmpA(found.cFileName, ".") && lstrcmpA(found.cFileName, "..");
    while (!any && FindNextFileA(find, &found));
    FindClose(find);
    return any;
}

enum setup_folder_code real_folder_find(struct real_system *r, int removal)
{
    char folder[SETUP_FOLDER];
    unsigned long longest;
    int there = recorded(r);

    r->folder_bound = r->folder_due = 0;
    if (r->folder_named < 0 || there < 0)
        return FOLDER_GONE;
    if (!r->folder_named) {
        r->folder_bound = there;
        return FOLDER_TAKEN;
    }
    lstrcpyA(folder, r->install_dir);
    switch (look(folder, &longest)) {
    case LOOK_HELD:
        r->folder_bound = 1;
        return FOLDER_TAKEN;
    case LOOK_NONE:
    case LOOK_EMPTY:
        /* With a record its files were deleted by somebody: they come back
         * there. Without one it is what an earlier try had chosen. */
        r->folder_bound = there;
        return FOLDER_TAKEN;
    case LOOK_NO_DISK:
        r->folder_bound = 1;
        return removal && no_root(folder) ? FOLDER_TAKEN : FOLDER_GONE;
    default:
        r->folder_bound = 1;
        return FOLDER_GONE;
    }
}

static enum setup_folder_code judge(const struct real_system *r, char folder[SETUP_FOLDER])
{
    char system32[SETUP_ROOT + 10];
    unsigned long longest;
    enum look there;

    if (is_default(r, folder))
        return FOLDER_TAKEN;
    there = look(folder, &longest);
    if (is_default(r, folder))
        return FOLDER_TAKEN;
    lstrcpyA(system32, r->system_root);
    lstrcatA(system32, "\\System32");
    if (setup_folder_holds(r->system_root, folder) || setup_folder_holds(system32, folder))
        return FOLDER_WINDOWS;
    switch (there) {
    case LOOK_NONE:
    case LOOK_EMPTY:
        break;
    case LOOK_HELD:
        return FOLDER_HELD;
    case LOOK_NO_DISK:
        return FOLDER_NO_DISK;
    case LOOK_LINK:
        return FOLDER_LINK;
    default:
        return FOLDER_UNREAD;
    }
    if (!setup_folder_fits(folder, longest, 1))
        return longest <= 12 ? FOLDER_SHORT : FOLDER_NAME;
    if (r->os_major < 4 && !setup_folder_fits(folder, longest, 0))
        return FOLDER_BLANK;
    return FOLDER_TAKEN;
}

/* Everybody, users, those who logged on, and guests. */
static int ordinary_user(const BYTE *sid, DWORD size)
{
    DWORD first, second;
    if (size < 12 || sid[0] != 1 || sid[2] | sid[3] | sid[4] | sid[5] | sid[6])
        return 0;
    first = sid[8] | ((DWORD)sid[9] << 8) | ((DWORD)sid[10] << 16) | ((DWORD)sid[11] << 24);
    if (sid[1] == 1)
        return (sid[7] == 1 && !first) || (sid[7] == 5 && (first == 4 || first == 11));
    if (sid[1] != 2 || sid[7] != 5 || first != 32 || size < 16)
        return 0;
    second = sid[12] | ((DWORD)sid[13] << 8);
    return second == 545 || second == 546;
}

static int gives(const struct real_system *r, const char *path, ACCESS_MASK wanted)
{
    typedef BOOL (WINAPI *get_fn)(LPCSTR, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR, DWORD, LPDWORD);
    get_fn get = (get_fn)real_resolve("advapi32.dll", "GetFileSecurityA", OS_NT31);
    static DWORD space[4096];
    DWORD size = 0, i;
    BOOL present = FALSE, defaulted;
    PACL acl = NULL;
    (void)r;
    if (!get || !get(path, DACL_SECURITY_INFORMATION, space, sizeof(space), &size) ||
        !GetSecurityDescriptorDacl(space, &present, &acl, &defaulted))
        return 0;
    /* No list: everybody may do everything. */
    if (!present || !acl)
        return 1;
    for (i = 0; i < acl->AceCount; ++i) {
        ACCESS_ALLOWED_ACE *ace;
        if (!GetAce(acl, i, (void **)&ace) || ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE ||
            (ace->Header.AceFlags & INHERIT_ONLY_ACE))
            continue;
        if ((ace->Mask & (wanted | GENERIC_ALL)) &&
            ordinary_user((const BYTE *)&ace->SidStart,
                          ace->Header.AceSize - (DWORD)FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart)))
            return 1;
    }
    return 0;
}

/* 1 when others than administrators may replace a folder above it. */
static int exposed(const struct real_system *r, const char *folder)
{
    char path[SETUP_ROOT];
    unsigned i;

    if (r->os_major < 5 || is_default(r, folder))
        return 0;
    lstrcpyA(path, folder);
    path[3] = 0;
    /* A FAT volume has no lists at all: gives() finds none to read there. */
    if (gives(r, path, FILE_DELETE_CHILD | WRITE_DAC | WRITE_OWNER))
        return 1;
    lstrcpyA(path, folder);
    for (i = 3; path[i]; ++i) {
        if (path[i] != '\\')
            continue;
        path[i] = 0;
        if (GetFileAttributesA(path) != (DWORD)-1 &&
            gives(r, path, DELETE | FILE_DELETE_CHILD | WRITE_DAC | WRITE_OWNER))
            return 1;
        path[i] = '\\';
    }
    return 0;
}

int real_folder_exposed(const struct real_system *r)
{
    return r->folder_due && exposed(r, r->install_dir);
}

enum setup_folder_code real_folder_take(struct real_system *r, const char *text, int known)
{
    char folder[SETUP_FOLDER], now[SETUP_FOLDER], was[SETUP_FOLDER];
    unsigned long longest;
    enum setup_folder_code why;

    if (!text) {
        if (r->folder_bound || !r->folder_named)
            return FOLDER_TAKEN;
        text = r->install_dir;
    }
    why = setup_folder_name(text, folder);
    if (why != FOLDER_TAKEN)
        return why;
    if (r->folder_bound) {
        if (!lstrcmpiA(folder, r->install_dir))
            return FOLDER_TAKEN;
        /* Another name of the same folder. */
        (void)look(folder, &longest);
        return lstrcmpiA(folder, r->install_dir) ? FOLDER_MOVE : FOLDER_TAKEN;
    }
    lstrcpyA(now, folder);
    why = judge(r, now);
    if (why != FOLDER_TAKEN)
        return why;
    if (!known && exposed(r, now))
        return FOLDER_SHARED;
    if (!real_folder_named(r, was))
        return FOLDER_GONE;
    lstrcpyA(r->install_dir, now);
    lstrcpyA(r->folder_was, was);
    r->folder_due = 1;
    return FOLDER_TAKEN;
}

/* The access list of a folder of programs that run as administrator: all for
 * administrators and the system, reading and running for users, for what is
 * made in it too, and nothing from above. */
struct program_ace {
    ACE_HEADER header;
    ACCESS_MASK mask;
    BYTE revision, count;
    SID_IDENTIFIER_AUTHORITY authority;
    DWORD sub[2];
};

static struct {
    ACL acl;
    struct program_ace ace[3];
    SECURITY_DESCRIPTOR descriptor;
    SECURITY_ATTRIBUTES attributes;
} guard;

static SECURITY_ATTRIBUTES *guarded(const struct real_system *r)
{
    static const SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    static const DWORD sub[3][2] = { { 18, 0 }, { 32, 544 }, { 32, 545 } };
    unsigned i;

    guard.acl.AclRevision = ACL_REVISION;
    guard.acl.Sbz1 = 0;
    guard.acl.AceCount = 3;
    guard.acl.Sbz2 = 0;
    guard.acl.AclSize = (WORD)(sizeof(guard.acl) + sizeof(guard.ace));
    for (i = 0; i < 3; ++i) {
        guard.ace[i].header.AceType = ACCESS_ALLOWED_ACE_TYPE;
        guard.ace[i].header.AceFlags = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
        guard.ace[i].header.AceSize = sizeof(guard.ace[i]);
        guard.ace[i].mask = i == 2 ? FILE_GENERIC_READ | FILE_GENERIC_EXECUTE : FILE_ALL_ACCESS;
        guard.ace[i].revision = SID_REVISION;
        /* The system's SID has one part; the rest of its entry is unused. */
        guard.ace[i].count = (BYTE)(i ? 2 : 1);
        guard.ace[i].authority = nt;
        guard.ace[i].sub[0] = sub[i][0];
        guard.ace[i].sub[1] = sub[i][1];
    }
    if (!InitializeSecurityDescriptor(&guard.descriptor, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorDacl(&guard.descriptor, TRUE, &guard.acl, FALSE))
        return NULL;
    if (r->os_major >= 5)
        guard.descriptor.Control |= 0x1000; /* SE_DACL_PROTECTED */
    guard.attributes.nLength = sizeof(guard.attributes);
    guard.attributes.lpSecurityDescriptor = &guard.descriptor;
    guard.attributes.bInheritHandle = FALSE;
    return &guard.attributes;
}

static int make_folder(const struct real_system *r)
{
    char path[SETUP_ROOT];
    DWORD attributes;
    SECURITY_ATTRIBUTES *security = guarded(r);
    unsigned i;

    if (!security)
        return 0;
    lstrcpyA(path, r->install_dir);
    for (i = 3; path[i]; ++i) {
        if (path[i] != '\\')
            continue;
        path[i] = 0;
        CreateDirectoryA(path, NULL);
        path[i] = '\\';
    }
    /* An empty one is made anew: its owner could change its access. */
    if (!RemoveDirectoryA(path) && !missing(GetLastError()))
        return 0;
    if (!CreateDirectoryA(path, security))
        return 0;
    attributes = GetFileAttributesA(path);
    return attributes != (DWORD)-1 && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attributes & ATTRIBUTE_LINK);
}

static int name_folder(const struct real_system *r, const char *folder)
{
    HKEY key;
    DWORD made;
    LONG status = RegCreateKeyExA(HKEY_LOCAL_MACHINE, SETUP_FOLDER_KEY, 0, NULL, 0,
                                  KEY_SET_VALUE | KEY_QUERY_VALUE |
                                  (r->arch == ARCH_AMD64 && r->os_major >= 5 ? NATIVE_VIEW : 0),
                                  NULL, &key, &made);
    if (status != ERROR_SUCCESS)
        return 0;
    status = RegSetValueExA(key, SETUP_FOLDER_VALUE, 0, REG_SZ, (const BYTE *)folder,
                            (DWORD)lstrlenA(folder) + 1);
    if (status == ERROR_SUCCESS)
        status = RegFlushKey(key);
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

int real_folder_prepare(struct real_system *r)
{
    char was[SETUP_FOLDER], folder[SETUP_FOLDER];

    if (!r->folder_due)
        return 1;
    /* Another Setup can have installed since the folder was judged. */
    if (!real_folder_named(r, was) || lstrcmpiA(was, r->folder_was) || recorded(r))
        return 0;
    if (is_default(r, r->install_dir))
        return !was[0] || real_folder_forget(r);
    lstrcpyA(folder, r->install_dir);
    if (judge(r, folder) != FOLDER_TAKEN || !make_folder(r) || !name_folder(r, r->install_dir))
        return 0;
    r->folder_named = r->folder_bound = 1;
    r->folder_due = 0;
    return 1;
}

int real_folder_forget(struct real_system *r)
{
    HKEY key;
    LONG status = open_key(r, "Software\\RDC", KEY_ALL_ACCESS, &key);
    DWORD keys = 1, values = 1;

    if (status != ERROR_SUCCESS)
        return missing((DWORD)status);
    status = RegDeleteKeyA(key, "WinHid Setup");
    if (status == ERROR_SUCCESS)
        status = RegFlushKey(key);
    if (missing((DWORD)status)) {
        RegCloseKey(key);
        return 1;
    }
    if (status == ERROR_SUCCESS &&
        RegQueryInfoKeyA(key, NULL, NULL, NULL, &keys, NULL, NULL, &values, NULL, NULL, NULL, NULL) !=
            ERROR_SUCCESS)
        keys = 1;
    RegCloseKey(key);
    /* The key of all RDC products goes with its last content. */
    if (status == ERROR_SUCCESS && !keys && !values &&
        open_key(r, "Software", KEY_CREATE_SUB_KEY | KEY_ENUMERATE_SUB_KEYS, &key) == ERROR_SUCCESS) {
        (void)RegDeleteKeyA(key, "RDC");
        RegCloseKey(key);
    }
    r->folder_named = 0;
    return status == ERROR_SUCCESS;
}

const char *real_folder_line(const struct real_system *r)
{
    static char line[SETUP_FOLDER + 160];
    line[0] = 0;
    if (is_default(r, r->install_dir) || lstrlenA(r->install_dir) > SETUP_FOLDER_LONGEST)
        return line;
    lstrcpyA(line, "Install in: ");
    lstrcatA(line, r->install_dir);
    lstrcatA(line, "\r\n");
    if (real_folder_exposed(r))
        lstrcatA(line, "Other users of this computer can change a folder above it, and with it "
                       "the programs of RDC WinHID.\r\n");
    return line;
}
