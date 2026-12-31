/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: setupargs.c */
/* s5-tests: folder_rules folder_names folder_found folder_made folder_forgotten folder_exposure */
/* portdir.c over a registry of its own, a drive whose kind the test says, and
 * real folders below the current one. No key of this machine is touched. */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "setupreal.h"
#pragma comment(lib, "advapi32.lib")

static const char *test;
static int failures;
#define CHECK(value) do { if (!(value)) { ++failures; printf("%s FAIL %d\n", test, __LINE__); } } while (0)

static char value[200];                 /* the name in the registry */
static int have_value, have_record, foreign_key, refuse_read, refuse_write, writes, record_unread;
static UINT drive_kind = DRIVE_FIXED;
static DWORD longest_name = 255;
static int volume_fails, subst;

#define KEY_FOLDER ((HKEY)1)
#define KEY_RDC ((HKEY)2)
#define KEY_SOFTWARE ((HKEY)3)
#define KEY_RECORD ((HKEY)4)

static LONG fake_open(HKEY root, LPCSTR name, DWORD options, REGSAM access, PHKEY key)
{
    (void)root; (void)options; (void)access;
    if (!strcmp(name, "Software\\RDC\\WinHid\\Setup")) {
        *key = KEY_RECORD;
        return record_unread ? ERROR_ACCESS_DENIED : have_record ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    }
    if (!strcmp(name, "Software\\RDC")) {
        *key = KEY_RDC;
        return have_value || foreign_key || have_record ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    }
    if (!strcmp(name, "Software")) {
        *key = KEY_SOFTWARE;
        return ERROR_SUCCESS;
    }
    CHECK(0);
    return ERROR_FILE_NOT_FOUND;
}

static int stateless;                   /* the record has only what was left out */

static LONG fake_get(HKEY key, LPCSTR name, LPDWORD a, LPDWORD b, LPBYTE c, LPDWORD d)
{
    (void)a; (void)b; (void)c; (void)d;
    CHECK(key == KEY_RECORD && !strcmp(name, "State"));
    return stateless ? ERROR_FILE_NOT_FOUND : ERROR_SUCCESS;
}

static LONG fake_create(HKEY root, LPCSTR name, DWORD zero, LPSTR kind, DWORD options, REGSAM access,
                        LPSECURITY_ATTRIBUTES security, PHKEY key, LPDWORD made)
{
    (void)root; (void)zero; (void)kind; (void)options; (void)access; (void)security; (void)made;
    CHECK(!strcmp(name, SETUP_FOLDER_KEY));
    *key = KEY_FOLDER;
    return refuse_write ? ERROR_ACCESS_DENIED : ERROR_SUCCESS;
}

static LONG fake_set(HKEY key, LPCSTR name, DWORD zero, DWORD type, const BYTE *data, DWORD size)
{
    (void)zero;
    CHECK(key == KEY_FOLDER && !strcmp(name, SETUP_FOLDER_VALUE) && type == REG_SZ &&
          size == strlen((const char *)data) + 1);
    strcpy(value, (const char *)data);
    have_value = 1;
    ++writes;
    return ERROR_SUCCESS;
}

static int rdc_deleted;

static LONG fake_delete(HKEY key, LPCSTR name)
{
    if (key == KEY_RDC && !strcmp(name, "WinHid Setup")) {
        if (!have_value)
            return ERROR_FILE_NOT_FOUND;
        have_value = 0;
        return ERROR_SUCCESS;
    }
    CHECK(key == KEY_SOFTWARE && !strcmp(name, "RDC"));
    rdc_deleted = 1;
    return ERROR_SUCCESS;
}

static LONG fake_info(HKEY key, LPSTR a, LPDWORD b, LPDWORD c, LPDWORD keys, LPDWORD d, LPDWORD e,
                      LPDWORD values, LPDWORD f, LPDWORD g, LPDWORD h, PFILETIME i)
{
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i;
    CHECK(key == KEY_RDC);
    *keys = (DWORD)(foreign_key + have_record);
    *values = 0;
    return ERROR_SUCCESS;
}

static LONG fake_close(HKEY key) { (void)key; return ERROR_SUCCESS; }
static LONG fake_flush(HKEY key) { (void)key; return ERROR_SUCCESS; }
static UINT WINAPI fake_kind(LPCSTR root) { CHECK(strlen(root) == 3); return drive_kind; }

static BOOL fake_volume(LPCSTR root, LPSTR a, DWORD b, LPDWORD c, LPDWORD longest, LPDWORD d, LPSTR e, DWORD f)
{
    (void)root; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    *longest = longest_name;
    return !volume_fails;
}

static DWORD WINAPI fake_query(LPCSTR name, LPSTR target, DWORD size)
{
    (void)name; (void)size;
    strcpy(target, subst ? "\\??\\C:\\ELSEWHERE" : "\\Device\\Harddisk0\\Partition1");
    return 40;
}

/* The access lists of the folders above: kind 0 only administrators, 1 users
 * may delete, 2 users may read, 3 inherited only, 4 no list. */
static char listed[MAX_PATH];
static int listed_kind;

static BOOL WINAPI fake_security(LPCSTR path, SECURITY_INFORMATION what, PSECURITY_DESCRIPTOR out,
                                 DWORD size, LPDWORD needed)
{
    static const BYTE users[] = { 1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 0x21, 2, 0, 0 };
    static const BYTE admins[] = { 1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 0x20, 2, 0, 0 };
    static struct { ACL acl; ACE_HEADER header; ACCESS_MASK mask; BYTE sid[16]; } list;
    int kind = !lstrcmpiA(path, listed) ? listed_kind : 0;
    (void)what; (void)size; (void)needed;
    memset(&list, 0, sizeof(list));
    list.acl.AclRevision = ACL_REVISION;
    list.acl.AclSize = sizeof(list);
    list.acl.AceCount = 1;
    list.header.AceSize = sizeof(list) - sizeof(ACL);
    list.header.AceFlags = kind == 3 ? INHERIT_ONLY_ACE | CONTAINER_INHERIT_ACE : 0;
    list.mask = kind == 2 ? FILE_GENERIC_READ : FILE_ALL_ACCESS;
    memcpy(list.sid, kind ? users : admins, 16);
    return InitializeSecurityDescriptor(out, SECURITY_DESCRIPTOR_REVISION) &&
           SetSecurityDescriptorDacl(out, kind != 4, kind == 4 ? NULL : &list.acl, FALSE);
}

void *real_resolve(const char *dll, const char *name, enum setup_os floor)
{
    (void)dll; (void)floor;
    return !strcmp(name, "QueryDosDeviceA") ? (void *)fake_query :
           !strcmp(name, "GetFileSecurityA") ? (void *)fake_security : NULL;
}

int real_folder_named(const struct real_system *r, char folder[SETUP_FOLDER])
{
    (void)r;
    folder[0] = 0;
    if (refuse_read)
        return 0;
    if (have_value)
        strcpy(folder, value);
    return 1;
}

#define RegOpenKeyExA fake_open
#define RegCreateKeyExA fake_create
#define RegSetValueExA fake_set
#define RegQueryValueExA fake_get
#define RegDeleteKeyA fake_delete
#define RegQueryInfoKeyA fake_info
#define RegCloseKey fake_close
#define RegFlushKey fake_flush
#define GetDriveTypeA fake_kind
#define GetVolumeInformationA fake_volume
#include "../portdir.c"

static char here[MAX_PATH];
static struct real_system r;

static const char *at(const char *name)
{
    static char path[4][MAX_PATH];
    static unsigned n;
    char *p = path[n++ & 3];
    sprintf(p, "%s\\%s", here, name);
    return p;
}

static void touch(const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    CloseHandle(h);
}

/* A short root, as the folder may have 80 characters. */
static void world(enum setup_os os, unsigned long major)
{
    memset(&r, 0, sizeof(r));
    r.family = SETUP_NT_X86;
    r.arch = ARCH_X86;
    r.os = os;
    r.os_major = major;
    strcpy(r.system_root, at("WIN"));
    sprintf(r.install_dir, "%s\\RDCHID", r.system_root);
    have_value = have_record = foreign_key = refuse_read = refuse_write = writes = record_unread = 0;
    volume_fails = subst = rdc_deleted = 0;
    drive_kind = DRIVE_FIXED;
    longest_name = 255;
    listed[0] = 0;
    CreateDirectoryA(r.system_root, NULL);
    if (have_value)
        strcpy(r.install_dir, value);
}

static void named(const char *folder)
{
    strcpy(value, folder);
    strcpy(r.install_dir, folder);
    have_value = r.folder_named = 1;
}

static void folder_rules(void)
{
    char inside[MAX_PATH];
    world(OS_NT40, 4);
    CHECK(!real_folder_find(&r, 0) && !r.folder_bound);
    CHECK(!real_folder_take(&r, NULL, 1) && !r.folder_due);
    CHECK(!real_folder_take(&r, at("New one"), 1) && r.folder_due && !strcmp(r.install_dir, at("New one")));
    CHECK(real_folder_take(&r, "D:\\", 1) == FOLDER_NAME && real_folder_take(&r, "\\\\s\\x", 1) == FOLDER_NAME);
    /* A refused one leaves the choice before it. */
    CHECK(!strcmp(r.install_dir, at("New one")));
    CHECK(real_folder_take(&r, r.system_root, 1) == FOLDER_WINDOWS);
    sprintf(inside, "%s\\System32\\RDC", r.system_root);
    CHECK(real_folder_take(&r, inside, 1) == FOLDER_WINDOWS);
    sprintf(inside, "%s\\rdchid", r.system_root);
    CHECK(!real_folder_take(&r, inside, 1));
    CreateDirectoryA(at("empty"), NULL);
    CHECK(!real_folder_take(&r, at("empty"), 1));
    CreateDirectoryA(at("full"), NULL);
    CreateDirectoryA(at("full\\sub"), NULL);
    CHECK(real_folder_take(&r, at("full"), 1) == FOLDER_HELD);
    CHECK(!real_folder_take(&r, at("full\\new"), 1));
    {
        char line[3 * MAX_PATH];
        CreateDirectoryA(at("real"), NULL);
        sprintf(line, "cmd /d /c mklink /J \"%s\"", at("link"));
        sprintf(line + strlen(line), " \"%s\" >nul", at("real"));
        CHECK(!system(line) && real_folder_take(&r, at("link\\x"), 1) == FOLDER_LINK);
    }
    touch(at("a file"));
    CHECK(real_folder_take(&r, at("a file"), 1) == FOLDER_HELD);
    CHECK(real_folder_take(&r, at("a file\\x"), 1) == FOLDER_HELD);
    drive_kind = DRIVE_REMOVABLE;
    CHECK(real_folder_take(&r, at("New"), 1) == FOLDER_NO_DISK);
    drive_kind = DRIVE_REMOTE;
    CHECK(real_folder_take(&r, at("New"), 1) == FOLDER_NO_DISK);
    drive_kind = DRIVE_FIXED;
    subst = 1;
    CHECK(real_folder_take(&r, at("New"), 1) == FOLDER_NO_DISK);
    subst = 0;
    volume_fails = 1;
    CHECK(real_folder_take(&r, at("New"), 1) == FOLDER_UNREAD);
    volume_fails = 0;
    longest_name = 12;
    CHECK(real_folder_take(&r, at("LONGER~NAME"), 1) == FOLDER_SHORT);
    longest_name = 20;
    CHECK(real_folder_take(&r, at("abcdefghijklmnopqrstu"), 1) == FOLDER_NAME);
    longest_name = 255;
    r.os_major = 3;
    CHECK(real_folder_take(&r, at("New one"), 1) == FOLDER_BLANK && !real_folder_take(&r, at("New"), 1));
}

/* The names the disk has: another case, and the 8.3 one where there is one. */
static void folder_names(void)
{
    char brief[MAX_PATH];
    world(OS_NT40, 4);
    CreateDirectoryA(at("Some longer name"), NULL);
    CHECK(!real_folder_take(&r, at("SOME LONGER NAME\\x"), 1));
    CHECK(!lstrcmpiA(r.install_dir, at("Some longer name\\x")));
    if (GetShortPathNameA(at("Some longer name"), brief, sizeof(brief)) && strchr(brief, '~')) {
        strcat(brief, "\\x");
        CHECK(!real_folder_take(&r, brief, 1) && !lstrcmpiA(r.install_dir, at("Some longer name\\x")));
    } else
        printf("no 8.3 names on this disk\n");
}

static void folder_found(void)
{
    char inside[MAX_PATH];
    /* An installation of an earlier version: a record, and no name. */
    world(OS_OTHER, 5);
    have_record = 1;
    CHECK(!real_folder_find(&r, 0) && r.folder_bound);
    CHECK(real_folder_take(&r, at("New"), 1) == FOLDER_MOVE && !r.folder_due);
    sprintf(inside, "%s\\RDCHID\\", r.system_root);
    CHECK(!real_folder_take(&r, inside, 1) && !real_folder_take(&r, NULL, 1) && !r.folder_due);
    stateless = 1;
    CHECK(real_folder_find(&r, 0) == FOLDER_TAKEN && !r.folder_bound &&
          real_folder_take(&r, at("New"), 1) == FOLDER_TAKEN && real_folder_prepare(&r));
    stateless = 0;
    /* A name, and files in the folder. */
    world(OS_OTHER, 5);
    CreateDirectoryA(at("mine"), NULL);
    touch(at("mine\\SETUP.EXE"));
    named(at("mine"));
    CHECK(!real_folder_find(&r, 0) && r.folder_bound && real_folder_take(&r, at("New"), 1) == FOLDER_MOVE);
    CHECK(!real_folder_take(&r, at("MINE"), 1));
    /* A first try that was cut: the name is only what is offered. */
    world(OS_OTHER, 5);
    named(at("not there"));
    CHECK(!real_folder_find(&r, 0) && !r.folder_bound && !real_folder_take(&r, NULL, 1) && r.folder_due &&
          !strcmp(r.install_dir, at("not there")));
    CHECK(!real_folder_take(&r, at("New"), 1));
    /* Its files deleted by somebody: still there. */
    have_record = 1;
    CHECK(!real_folder_find(&r, 0) && r.folder_bound);
    /* Its disk is gone. */
    drive_kind = DRIVE_NO_ROOT;
    CHECK(real_folder_find(&r, 0) == FOLDER_GONE && !real_folder_find(&r, 1) && r.folder_bound);
    drive_kind = DRIVE_REMOVABLE;
    CHECK(real_folder_find(&r, 1) == FOLDER_GONE);
    drive_kind = DRIVE_FIXED;
    volume_fails = 1;
    CHECK(real_folder_find(&r, 1) == FOLDER_GONE);
    volume_fails = 0;
    /* A registry that cannot be read never counts as no name. */
    r.folder_named = -1;
    CHECK(real_folder_find(&r, 1) == FOLDER_GONE);
    r.folder_named = 1;
    record_unread = 1;
    CHECK(real_folder_find(&r, 1) == FOLDER_GONE);
    /* NT 3.1 to 4.0: the record is a folder of files. */
    world(OS_NT40, 4);
    r.family = SETUP_NT34;
    sprintf(r.record_dir, "%s\\RDCHID\\Record", r.system_root);
    CHECK(!real_folder_find(&r, 0) && !r.folder_bound);
    CreateDirectoryA(r.install_dir, NULL);
    CreateDirectoryA(r.record_dir, NULL);
    CHECK(!real_folder_find(&r, 0) && !r.folder_bound);
    touch(at("WIN\\RDCHID\\Record\\HEAD0.BIN"));
    CHECK(!real_folder_find(&r, 0) && r.folder_bound);
}

static void folder_made(void)
{
    world(OS_OTHER, 5);
    /* The default needs nothing; a name left by an earlier try goes. */
    CHECK(real_folder_prepare(&r) && !writes);
    named(at("old try"));
    CHECK(!real_folder_find(&r, 0));
    {
        char def[MAX_PATH];
        sprintf(def, "%s\\RDCHID", r.system_root);
        CHECK(!real_folder_take(&r, def, 1) && real_folder_prepare(&r) && !have_value && !writes);
    }
    /* With the folders above it. */
    world(OS_OTHER, 5);
    CHECK(!real_folder_find(&r, 0) && !real_folder_take(&r, at("a\\b\\c"), 1) && real_folder_prepare(&r));
    CHECK(have_value && !strcmp(value, at("a\\b\\c")) && r.folder_bound && !r.folder_due);
    CHECK(GetFileAttributesA(at("a\\b\\c")) != (DWORD)-1);
    /* Not once more by the same run. */
    writes = 0;
    CHECK(real_folder_prepare(&r) && !writes);
    /* Another Setup came first, or put something in it. */
    world(OS_OTHER, 5);
    CHECK(!real_folder_take(&r, at("late"), 1));
    strcpy(value, at("theirs"));
    have_value = 1;
    CHECK(!real_folder_prepare(&r) && !strcmp(value, at("theirs")));
    world(OS_OTHER, 5);
    CHECK(!real_folder_take(&r, at("late"), 1));
    have_record = 1;
    CHECK(!real_folder_prepare(&r) && !writes);
    have_record = 0;
    CreateDirectoryA(at("late"), NULL);
    touch(at("late\\x"));
    CHECK(!real_folder_prepare(&r) && !writes);
    world(OS_OTHER, 5);
    CHECK(!real_folder_take(&r, at("unwritten"), 1));
    refuse_write = 1;
    CHECK(!real_folder_prepare(&r) && !have_value);
}

static void folder_forgotten(void)
{
    world(OS_OTHER, 5);
    CHECK(real_folder_forget(&r) && !rdc_deleted);
    named(at("x"));
    CHECK(real_folder_forget(&r) && !have_value && rdc_deleted && !r.folder_named);
    world(OS_OTHER, 5);
    named(at("x"));
    foreign_key = 1;
    CHECK(real_folder_forget(&r) && !have_value && !rdc_deleted);
    CHECK(real_folder_forget(&r));
}

static void folder_exposure(void)
{
    char root[4];
    world(OS_OTHER, 5);
    CreateDirectoryA(at("above"), NULL);
    CHECK(!real_folder_take(&r, at("above\\RDC"), 1) && !real_folder_exposed(&r));
    strcpy(listed, at("above"));
    for (listed_kind = 1; listed_kind < 5; ++listed_kind)
        CHECK(real_folder_exposed(&r) == (listed_kind == 1 || listed_kind == 4));
    listed_kind = 1;
    /* Not taken before the user knows, and the choice before it stays. */
    CHECK(real_folder_take(&r, at("other"), 0) == FOLDER_TAKEN);
    CHECK(real_folder_take(&r, at("above\\RDC"), 0) == FOLDER_SHARED && !strcmp(r.install_dir, at("other")));
    CHECK(real_folder_take(&r, at("above\\RDC"), 1) == FOLDER_TAKEN);
    CHECK(strstr(real_folder_line(&r), "Other users") && strstr(real_folder_line(&r), at("above\\RDC")));
    memcpy(root, here, 3);
    root[3] = 0;
    strcpy(listed, root);
    CHECK(real_folder_exposed(&r));
    /* The chosen folder itself is made anew. */
    strcpy(listed, at("above\\RDC"));
    CHECK(!real_folder_exposed(&r) && !strstr(real_folder_line(&r), "Other users"));
    strcpy(listed, at("above"));
    r.os_major = 4;
    CHECK(!real_folder_exposed(&r));
    r.os_major = 5;
    sprintf(r.install_dir, "%s\\RDCHID", r.system_root);
    CHECK(!real_folder_exposed(&r) && !real_folder_line(&r)[0]);
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } tests[] = {
        { "folder_rules", folder_rules }, { "folder_names", folder_names }, { "folder_found", folder_found },
        { "folder_made", folder_made }, { "folder_forgotten", folder_forgotten },
        { "folder_exposure", folder_exposure }
    };
    char name[32];
    unsigned i;
    int ran = 0;
    /* Folders of at most 80 characters: the build's own is too deep. */
    if (argc < 2)
        return 2;
    sprintf(name, "\\rdcdir%lu", GetCurrentProcessId());
    for (i = 0; i < 3; ++i) {
        static const char *const where[] = { "PUBLIC", "ProgramData", "SystemDrive" };
        if (GetEnvironmentVariableA(where[i], here, 40) && strlen(here) < 40 &&
            CreateDirectoryA(strcat(here, name), NULL))
            break;
    }
    if (i == 3) {
        printf("no short folder for the test\n");
        return 2;
    }
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i)
        if (!strcmp(argv[1], tests[i].name)) {
            char line[MAX_PATH + 40];
            test = tests[i].name;
            tests[i].run();
            ran = 1;
            sprintf(line, "cmd /d /c rd /s /q \"%s\"", here);
            system(line);
            if (!failures)
                printf("%s ok\n", test);
        }
    return failures || !ran;
}
