/* SPDX-License-Identifier: GPL-2.0-or-later */
/* porthost.c over a registry, files and a HOSTCTL of the fixture's own. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define NODES 48
static struct node { char path[160], value[24]; BYTE data[160]; DWORD type, size; } nodes[NODES];
static unsigned node_count, failures;
static char files[8][64], ran[200];
static unsigned file_count, exit_code, note_at_run, early_text = 1;

static void fail(int line, const char *what)
{
    printf("FAIL line %d: %s\n", line, what);
    ++failures;
}
#define CHECK(c) do { if (!(c)) fail(__LINE__, #c); } while (0)

/* A key is a node with no value name. */
static struct node *find(const char *path, const char *value)
{
    unsigned i;
    for (i = 0; i < node_count; ++i)
        if (!lstrcmpiA(nodes[i].path, path) && !lstrcmpiA(nodes[i].value, value))
            return &nodes[i];
    return NULL;
}

static struct node *add(const char *path, const char *value, DWORD type, const void *data, DWORD size)
{
    struct node *n = find(path, value);
    if (!n)
        n = &nodes[node_count++];
    strcpy(n->path, path);
    strcpy(n->value, value);
    n->type = type;
    n->size = size;
    if (size)
        memcpy(n->data, data, size);
    return n;
}

static void key(const char *path) { add(path, "", 0, NULL, 0); }
static void number(const char *path, const char *value, DWORD n) { add(path, value, REG_DWORD, &n, 4); }

static const char *denied; /* A key or value that cannot be read. */
static unsigned claims, claim_busy, waits_out;

static LONG WINAPI fake_open(HKEY root, LPCSTR path, DWORD zero, REGSAM access, PHKEY out)
{
    char full[160];
    struct node *n;
    CHECK(!zero && access);
    full[0] = 0;
    if (root != HKEY_LOCAL_MACHINE) {
        strcpy(full, ((struct node *)root)->path);
        strcat(full, "\\");
    }
    strcat(full, path);
    if (denied && !lstrcmpiA(full, denied))
        return ERROR_ACCESS_DENIED;
    n = find(full, "");
    *out = (HKEY)n;
    return n ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

static LONG WINAPI fake_create(HKEY root, LPCSTR path, DWORD zero, LPSTR cls, DWORD options, REGSAM access,
                               LPSECURITY_ATTRIBUTES security, PHKEY out, LPDWORD made)
{
    char full[160];
    CHECK(!zero && cls && !options && access && !security);
    full[0] = 0;
    if (root != HKEY_LOCAL_MACHINE) {
        strcpy(full, ((struct node *)root)->path);
        strcat(full, "\\");
    }
    strcat(full, path);
    *made = find(full, "") ? REG_OPENED_EXISTING_KEY : REG_CREATED_NEW_KEY;
    if (*made == REG_CREATED_NEW_KEY)
        key(full);
    *out = (HKEY)find(full, "");
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_query(HKEY root, LPCSTR value, LPDWORD zero, LPDWORD type, LPBYTE data, LPDWORD size)
{
    struct node *n = find(((struct node *)root)->path, value);
    CHECK(!zero);
    if (denied && !lstrcmpiA(value, denied))
        return ERROR_ACCESS_DENIED;
    if (!n)
        return ERROR_FILE_NOT_FOUND;
    if (*size < n->size)
        return ERROR_MORE_DATA;
    *type = n->type;
    *size = n->size;
    memcpy(data, n->data, n->size);
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_set(HKEY root, LPCSTR value, DWORD zero, DWORD type, const BYTE *data, DWORD size)
{
    CHECK(!zero);
    add(((struct node *)root)->path, value, type, data, size);
    return ERROR_SUCCESS;
}

static unsigned flushes;
static LONG WINAPI fake_flush(HKEY root) { (void)root; ++flushes; return ERROR_SUCCESS; }
static LONG WINAPI fake_close(HKEY root) { (void)root; return ERROR_SUCCESS; }

static const char *child(const struct node *n, const char *path)
{
    unsigned length = (unsigned)strlen(path);
    return !n->value[0] && !_strnicmp(n->path, path, length) && n->path[length] == '\\' &&
           !strchr(n->path + length + 1, '\\') ? n->path + length + 1 : NULL;
}

static LONG WINAPI fake_enum(HKEY root, DWORD index, LPSTR name, DWORD size)
{
    unsigned i;
    for (i = 0; i < node_count; ++i) {
        const char *leaf = child(&nodes[i], ((struct node *)root)->path);
        if (leaf && !index--) {
            CHECK(strlen(leaf) < size);
            strcpy(name, leaf);
            return ERROR_SUCCESS;
        }
    }
    return ERROR_NO_MORE_ITEMS;
}

static LONG WINAPI fake_info(HKEY root, LPSTR cls, LPDWORD length, LPDWORD zero, LPDWORD keys, LPDWORD a, LPDWORD b,
                             LPDWORD values, LPDWORD c, LPDWORD d, LPDWORD e, PFILETIME written)
{
    unsigned i;
    /* NT 3.1 and 3.5 end a process that leaves out a result. */
    CHECK(cls && length && !zero && keys && a && b && values && c && d && e && written);
    *keys = *values = 0;
    for (i = 0; i < node_count; ++i) {
        *keys += child(&nodes[i], ((struct node *)root)->path) != NULL;
        *values += nodes[i].value[0] && !lstrcmpiA(nodes[i].path, ((struct node *)root)->path);
    }
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_delete(HKEY root, LPCSTR path)
{
    char gone[160];
    unsigned i;
    CHECK(root == HKEY_LOCAL_MACHINE);
    if (!find(path, ""))
        return ERROR_FILE_NOT_FOUND;
    for (i = 0; i < node_count; ++i)
        if (child(&nodes[i], path))
            return ERROR_ACCESS_DENIED;
    strcpy(gone, path);
    for (i = 0; i < node_count;)
        if (!lstrcmpiA(nodes[i].path, gone))
            nodes[i] = nodes[--node_count];
        else
            ++i;
    return ERROR_SUCCESS;
}

static DWORD WINAPI fake_attributes(LPCSTR path)
{
    unsigned i;
    for (i = 0; i < file_count; ++i)
        if (!lstrcmpiA(files[i], path))
            return FILE_ATTRIBUTE_NORMAL;
    return 0xffffffffUL;
}

static const char *image_text(void)
{
    return early_text ? "xxHOSTCTL HOSTCTL early [on|off]xx" : "xxHOSTCTL host register, and nothing newerxx";
}

static const char *host_words; /* The driver host's log; without it the host does not run. */
/* The class stand-in's answer about HID pads; without it there is none. */
static const unsigned char *stand;
static DWORD stand_bytes;
static HANDLE WINAPI fake_file(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD how,
                               DWORD flags, HANDLE from)
{
    (void)flags;
    if (!strcmp(path, "\\\\.\\RdcuHidClass")) {
        CHECK(!access && share == (FILE_SHARE_READ | FILE_SHARE_WRITE) && how == OPEN_EXISTING);
        return stand ? (HANDLE)5 : INVALID_HANDLE_VALUE;
    }
    CHECK(access == GENERIC_READ && how == OPEN_EXISTING && !security && !from);
    (void)share;
    if (!strcmp(path, "\\\\.\\WDMHOST"))
        return host_words ? (HANDLE)4 : INVALID_HANDLE_VALUE;
    return fake_attributes(path) == 0xffffffffUL ? INVALID_HANDLE_VALUE : (HANDLE)1;
}

static DWORD WINAPI fake_size(HANDLE file, LPDWORD high)
{
    (void)file; (void)high;
    return (DWORD)strlen(image_text());
}

static BOOL WINAPI fake_read(HANDLE file, LPVOID data, DWORD size, LPDWORD got, LPOVERLAPPED at)
{
    (void)file; (void)at;
    memcpy(data, image_text(), size);
    *got = size;
    return TRUE;
}

static BOOL WINAPI fake_control(HANDLE file, DWORD code, LPVOID in, DWORD in_size, LPVOID out, DWORD size,
                                LPDWORD got, LPOVERLAPPED at)
{
    if (code == 0x222304UL) {       /* the stand-in's table of HID pads */
        CHECK(file && !in && !in_size && !at && size == 2048);
        if (!stand_bytes)
            return FALSE;
        memcpy(out, stand, stand_bytes);
        *got = stand_bytes;
        return TRUE;
    }
    CHECK(file && code == 0x222400UL && !in && !in_size && !at && strlen(host_words) <= size);
    memcpy(out, host_words, strlen(host_words));
    *got = (DWORD)strlen(host_words);
    return TRUE;
}

static BOOL WINAPI fake_done(HANDLE handle) { (void)handle; return TRUE; }

static BOOL WINAPI fake_process(LPCSTR tool, LPSTR command, LPSECURITY_ATTRIBUTES a, LPSECURITY_ATTRIBUTES b,
                                BOOL inherit, DWORD flags, LPVOID env, LPCSTR directory, LPSTARTUPINFOA startup,
                                LPPROCESS_INFORMATION child_process)
{
    struct node *note = find("Software\\RDC\\WinHidHost", "HostStart");
    CHECK(tool && !a && !b && inherit == (claims != 0) && !flags && !env && !directory && startup->cb == sizeof(*startup));
    strcat(ran, command);
    strcat(ran, ";");
    note_at_run = note ? note->data[0] : 0;
    child_process->hProcess = child_process->hThread = (HANDLE)2;
    return TRUE;
}

/* realsys.c's part: a claim that is there once on the PC. */
static BOOL WINAPI fake_duplicate(HANDLE from, HANDLE what, HANDLE to, LPHANDLE out, DWORD access, BOOL inherit,
                                  DWORD options)
{
    CHECK(from == to && what == (HANDLE)3 && !access && inherit && options == DUPLICATE_SAME_ACCESS);
    *out = (HANDLE)4;
    return TRUE;
}

static DWORD WINAPI fake_wait(HANDLE handle, DWORD limit)
{
    CHECK(handle == (HANDLE)2 && limit);
    return waits_out ? WAIT_TIMEOUT : WAIT_OBJECT_0;
}
static BOOL WINAPI fake_exit(HANDLE handle, LPDWORD code) { (void)handle; *code = exit_code; return TRUE; }

#undef GetFileAttributesA
#define RegOpenKeyExA fake_open
#define RegCreateKeyExA fake_create
#define RegQueryValueExA fake_query
#define RegSetValueExA fake_set
#define RegFlushKey fake_flush
#define RegCloseKey fake_close
#define RegEnumKeyA fake_enum
#define RegQueryInfoKeyA fake_info
#define RegDeleteKeyA fake_delete
#define GetFileAttributesA fake_attributes
#define CreateFileA fake_file
#define GetFileSize fake_size
#define ReadFile fake_read
#define CloseHandle fake_done
#define DeviceIoControl fake_control
#define CreateProcessA fake_process
#define WaitForSingleObject fake_wait
#define DuplicateHandle fake_duplicate
#define TerminateProcess(process, code) ((void)(process), 0)
#define GetExitCodeProcess fake_exit
#ifndef TEST_HOST_SOURCE
#define TEST_HOST_SOURCE "../porthost.c"
#endif
#include TEST_HOST_SOURCE
#include "../../../wdm/pad/test/host/hidpadv.h"

void *real_setup_claim(const struct real_system *s)
{
    (void)s;
    if (claim_busy)
        return NULL;
    ++claims;
    return (HANDLE)3;
}

void real_zero(void *data, unsigned size) { memset(data, 0, size); }

#define SERVICE "SYSTEM\\CurrentControlSet\\Services\\WDMHOST"
#define NOTE "Software\\RDC\\WinHidHost"

static struct real_system machine;

static void fresh(void)
{
    memset(nodes, 0, sizeof(nodes));
    memset(files, 0, sizeof(files));
    memset(&machine, 0, sizeof(machine));
    node_count = file_count = exit_code = 0;
    early_text = 1;
    ran[0] = 0;
    strcpy(machine.system_root, "C:\\WINNT");
    key("Software");
    key("SYSTEM\\Select");
    number("SYSTEM\\Select", "Current", 1);
    number("SYSTEM\\Select", "Default", 1);
    number("SYSTEM\\Select", "LastKnownGood", 2);
}

static void file(const char *path) { strcpy(files[file_count++], path); }

static void kits(void)
{
    static const char *const at[] = { "C:\\WINNT\\WINWDM\\HOST\\", "C:\\WINNT\\WINWDM\\" };
    char path[64];
    unsigned i;
    int kit;
    fresh();
    CHECK(!host_kit(&machine, 0, &kit) && !kit);
    for (i = 0; i < 2; ++i) {
        fresh();
        strcpy(path, at[i]);
        strcat(path, "HOSTCTL.EXE");
        file(path);
        /* The host's file has to be beside the command that copies it. */
        CHECK(!host_kit(&machine, 0, &kit) && kit);
        CHECK(host_kit(&machine, 1, &kit) == HOST_EARLY && !lstrcmpiA(machine.host_tool, path));
        strcpy(path, at[i]);
        strcat(path, "WDMHOST.SYS");
        file(path);
        CHECK(host_kit(&machine, 0, &kit) == (HOST_REGISTER | HOST_EARLY));
        early_text = 0;
        CHECK(!host_kit(&machine, 1, &kit) && kit);
    }
    fresh();
    key("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\WdmKit");
    add("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\WdmKit", "InstallLocation", REG_SZ,
        "D:\\Kit\\", 8);
    file("D:\\Kit\\HOSTCTL.EXE");
    file("C:\\WINNT\\WINWDM\\HOSTCTL.EXE");
    CHECK(host_kit(&machine, 1, &kit) == HOST_EARLY && !strcmp(machine.host_tool, "D:\\Kit\\HOSTCTL.EXE"));
    exit_code = 2;
    CHECK(real_host_run(&machine, "early on") == 2 && strstr(ran, "HOSTCTL.EXE") && strstr(ran, " early on;"));
}

static void notes(void)
{
    fresh();
    flushes = 0;
    CHECK(real_host_note(HOST_REGISTER | HOST_EARLY) && flushes == 1);
    CHECK(find(NOTE, SETUP_HOST_NOTE)->data[0] == (HOST_REGISTER | HOST_EARLY | HOST_PARENT_MADE));
    CHECK(real_host_note(HOST_REGISTER));
    CHECK(find(NOTE, SETUP_HOST_NOTE)->data[0] == (HOST_REGISTER | HOST_PARENT_MADE));
    CHECK(real_host_note(0) && !find(NOTE, "") && !find("Software\\RDC", ""));
    CHECK(real_host_note(0));
    /* Something else came into the key above, or it was there before. */
    CHECK(real_host_note(HOST_EARLY));
    key("Software\\RDC\\Other");
    CHECK(real_host_note(0) && !find(NOTE, "") && find("Software\\RDC", ""));
    fresh();
    key("Software\\RDC");
    CHECK(real_host_note(HOST_EARLY) && real_host_note(0) && find("Software\\RDC", ""));
}

static void prepared(unsigned note)
{
    fresh();
    key(SERVICE);
    key(SERVICE "\\Drivers");
    file("C:\\WINNT\\WINWDM\\HOSTCTL.EXE");
    CHECK(real_host_note(note));
}

static void give_back(void)
{
    fresh();
    CHECK(real_host_give_back(&machine) && !ran[0]);
    /* Another Setup prepares the host now. */
    prepared(HOST_REGISTER);
    claim_busy = 1;
    CHECK(!real_host_claim(&machine) && real_host_give_back(&machine) && !ran[0] && find(NOTE, ""));
    claim_busy = 0;
    CHECK(real_host_claim(&machine) && claims);
    prepared(HOST_REGISTER | HOST_EARLY);
    CHECK(real_host_give_back(&machine) && strstr(ran, " host unregister;") && !find(NOTE, ""));
    CHECK(note_at_run & HOST_REGISTER);
    prepared(HOST_EARLY);
    CHECK(real_host_give_back(&machine) && strstr(ran, " early restore;"));
    prepared(HOST_EARLY | HOST_WAS_OFF);
    CHECK(real_host_give_back(&machine) && strstr(ran, " early off;"));
    /* Setup's own driver waits for a restart: the note stays. */
    prepared(HOST_EARLY);
    key(SERVICE "\\Drivers\\RDCUPAD");
    CHECK(real_host_give_back(&machine) && !ran[0] && find(NOTE, ""));
    /* Another driver uses the host, here or in a set that can start. */
    prepared(HOST_EARLY);
    key(SERVICE "\\Drivers\\rdcuxhci");
    CHECK(real_host_give_back(&machine) && !ran[0] && !find(NOTE, ""));
    prepared(HOST_REGISTER);
    key("SYSTEM\\ControlSet002\\Services\\WDMHOST\\Drivers");
    key("SYSTEM\\ControlSet002\\Services\\WDMHOST\\Drivers\\rdcuxhci");
    CHECK(real_host_give_back(&machine) && !ran[0] && !find(NOTE, ""));
    prepared(HOST_REGISTER);
    key("SYSTEM\\ControlSet002\\Services\\WDMHOST\\Drivers");
    key("SYSTEM\\ControlSet002\\Services\\WDMHOST\\Drivers\\RDCUPAD");
    number("SYSTEM\\ControlSet002\\Services\\WDMHOST\\Drivers\\RDCUPAD", "Start", 4);
    CHECK(real_host_give_back(&machine) && strstr(ran, " host unregister;"));
    /* Last Known Good would still start Setup's own driver. */
    prepared(HOST_REGISTER);
    key("SYSTEM\\ControlSet002\\Services\\WDMHOST\\Drivers");
    key("SYSTEM\\ControlSet002\\Services\\WDMHOST\\Drivers\\RDCUPAD");
    number("SYSTEM\\ControlSet002\\Services\\WDMHOST\\Drivers\\RDCUPAD", "Start", 3);
    CHECK(real_host_give_back(&machine) && !ran[0] && find(NOTE, ""));
    /* What cannot be read keeps the host and the note. */
    {
        static const char *const locked[] = {
            "SYSTEM\\Select", "LastKnownGood", "SYSTEM\\ControlSet001\\Services\\WDMHOST\\Drivers",
            SERVICE "\\Drivers", SERVICE
        };
        unsigned i;
        for (i = 0; i < 5; ++i) {
            prepared(HOST_REGISTER);
            denied = locked[i];
            CHECK(real_host_give_back(&machine) && !ran[0] && find(NOTE, ""));
            denied = NULL;
        }
    }
    /* What did not work is tried again. */
    prepared(HOST_REGISTER);
    exit_code = 1;
    CHECK(!real_host_give_back(&machine) && find(NOTE, ""));
    exit_code = 0;
    CHECK(real_host_give_back(&machine) && !find(NOTE, ""));
    prepared(HOST_EARLY);
    exit_code = 3;
    CHECK(real_host_give_back(&machine));
    prepared(HOST_EARLY);
    file_count = 0;
    CHECK(!real_host_give_back(&machine) && !ran[0]);
    /* The host itself is gone. */
    fresh();
    CHECK(real_host_note(HOST_REGISTER) && real_host_give_back(&machine) && !ran[0] && !find(NOTE, ""));
}

/* One that neither ends nor can be ended: no other command runs beside it. */
static void survivor(void)
{
    int kit;
    fresh();
    file("C:\\WINNT\\WINWDM\\HOSTCTL.EXE");
    CHECK(host_kit(&machine, 1, &kit) == HOST_EARLY);
    waits_out = 1;
    CHECK(real_host_run(&machine, "early on") == -1 && ran[0]);
    waits_out = 0;
    ran[0] = 0;
    CHECK(real_host_run(&machine, "early restore") == -1 && !ran[0]);
    /* It may register the host yet: the note stays. */
    CHECK(real_host_note(HOST_REGISTER) && !real_host_give_back(&machine) && find(NOTE, ""));
}

static void device(const char *name, DWORD mark)
{
    char path[160];
    strcpy(path, SERVICE "\\Devices\\");
    strcat(path, name);
    key(path);
    strcat(path, "\\Device Parameters");
    key(path);
    if (mark)
        number(path, "RdcUsbHidTouchPad", mark);
}

/* A touch screen has its own mark, and neither is taken for the other. */
static void screens_marked(void)
{
    static const char want[] = "USB\\VID_1234&PID_7777\0";
    struct setup_snapshot list;
    fresh();
    key(SERVICE "\\Devices");
    device("USB#VID_1234&PID_ABCD#5", 1);
    device("USB#VID_1234&PID_7777#1", 0);
    device("USB#VID_1234&PID_8888#1", 0);
    number(SERVICE "\\Devices\\USB#VID_1234&PID_7777#1\\Device Parameters", "RdcUsbHidTouchScreen", 1);
    number(SERVICE "\\Devices\\USB#VID_1234&PID_8888#1\\Device Parameters", "RdcUsbHidTouchScreen", 0);
    memset(&list, 0, sizeof(list));
    list.presence = STATE_ABSENT;
    screens(&machine, &list);
    CHECK(list.presence == STATE_PRESENT && list.length == sizeof(want) && !memcmp(list.bytes, want, sizeof(want)));
    /* Another device of that ID has a keyboard now: the ID an earlier run took goes. */
    device("USB#VID_1234&PID_7777#2", 0);
    number(SERVICE "\\Devices\\USB#VID_1234&PID_7777#2\\Device Parameters", "RdcUsbHidTouchScreen", 0);
    screens(&machine, &list);
    CHECK(list.presence == STATE_ABSENT);
}

/* The host's log names the devices of a rdc-usb-windows that marks none. */
#define CHILD(node, id, service) "host: node " node " child of 1: " id " (Pad) instance 5 -> " service "\n"
#define STARTED(node) "host: node " node " rdcuhdu start device -> 0\n"
static void pads_in_log(void)
{
    static const char want[] = "USB\\VID_1234&PID_ABCD\0";
    static const char *const other[] = {
        /* a mouse; a keyboard beside the pad; a pad whose start failed; one of
         * another driver; the word of another device; one interface of several, whose word may be about
         * another one; a last line that is cut */
        CHILD("2", "USB\\VID_1234&PID_ABCD", "rdcuhdu") "hid 1234:abcd: reports of a pointer\n" STARTED("2"),
        CHILD("2", "USB\\VID_1234&PID_ABCD", "rdcuhdu") "hid 1234:abcd: reports of a touchpad and a keyboard\n"
            STARTED("2"),
        CHILD("2", "USB\\VID_1234&PID_ABCD", "rdcuhdu") "hid 1234:abcd: reports of a touchpad\n"
            "host: node 2 rdcuhdu start device -> c0000001\n",
        CHILD("2", "USB\\VID_1234&PID_ABCD", "RDCTOUCH") "hid 1234:abcd: reports of a touchpad\n" STARTED("2"),
        CHILD("2", "USB\\VID_1234&PID_ABCD", "rdcuhdu") "hid 1234:abce: reports of a touchpad\n" STARTED("2"),
        "hid 1234:abcd: reports of a touchpad\n" STARTED("2"),
        CHILD("2", "USB\\VID_1234&PID_ABCD", "rdcuhdu") "hid 1234:abcd: reports of a touchpad\n" STARTED("21"),
        CHILD("2", "USB\\VID_1234&PID_ABCD", "rdcuhdu") "hid 1234:abcd: reports of a touchpad\n"
            CHILD("3", "USB\\VID_1234&PID_0001", "rdcuhdu") STARTED("2"),
        CHILD("2", "HID\\VID_1234&PID_ABCD", "rdcuhdu") "hid 1234:abcd: reports of a touchpad\n" STARTED("2"),
        CHILD("2", "USB\\VID_1234&PID_ABCD&MI_00", "rdcuhdu") "hid 1234:abcd: reports of a touchpad\n" STARTED("2"),
        CHILD("2", "USB\\VID_1234&PID_ABCD", "rdcuhdu") "hid 1234:abcd: reports of a touchpad\n"
            "host: node 2 rdcuhdu start device -> 0"
    };
    struct setup_snapshot list;
    unsigned i;
    fresh();
    for (i = 0; i < sizeof(other) / sizeof(other[0]); ++i) {
        memset(&list, 0, sizeof(list));
        list.presence = STATE_ABSENT;
        host_words = other[i];
        touchpads(&machine, &list);
        if (list.presence != STATE_ABSENT) {
            printf("log %u\n", i);
            CHECK(!"another device taken from the log");
        }
    }
    memset(&list, 0, sizeof(list));
    list.presence = STATE_ABSENT;
    host_words = "ng of a line\n"
                 "host: node 2 child of 1: USB\\VID_1234&PID_ABCD (Pad) instance 9-0000:00:05.0-3 -> rdcuhdu\r\n"
                 "ptp: touchpad, 5 contact slot(s)\nhid 1234:abcd: reports of a touchpad\n" STARTED("2")
                 CHILD("3", "USB\\VID_1234&PID_0002", "rdcuhdu") "hid 1234:0002: reports of a keyboard\n" STARTED("3")
                 CHILD("14", "USB\\VID_1234&PID_00FF&REV_0100&MI_01", "rdcuhdu")
                 "hid 1234:00ff: reports of a touchpad\n" STARTED("14") "hid 12";
    touchpads(&machine, &list);
    host_words = NULL;
    CHECK(list.presence == STATE_PRESENT && list.length == sizeof(want) && !memcmp(list.bytes, want, sizeof(want)));
}

/* The marked devices, once each, by an ID of a known shape. */
static void pads_found(void)
{
    static const char want[] = "USB\\VID_1234&PID_ABCD\0USB\\VID_1234&PID_00FF&MI_01\0";
    struct setup_snapshot list;
    unsigned i;
    char name[40];
    fresh();
    memset(&list, 0, sizeof(list));
    list.presence = STATE_ABSENT;
    touchpads(&machine, &list);
    CHECK(list.presence == STATE_ABSENT);
    key(SERVICE "\\Devices");
    device("USB#VID_1234&PID_ABCD#5", 1);
    device("usb#vid_1234&pid_abcd#6", 1);
    device("USB#VID_1234&PID_00FF&REV_0100&MI_01#7&1", 1);
    device("USB#VID_1234&PID_1111#1", 0);
    device("USB#VID_1234&PID_2222#1", 2);
    device("USB#CLASS_03#1", 1);
    device("USB#VID_1234&PID_333#1", 1);
    device("USB#VID_1234&PID_4444", 1);
    device("USB#VID_1234&PID_5555&MI_01&X#1", 1);
    touchpads(&machine, &list);
    CHECK(list.presence == STATE_PRESENT && list.type == SETUP_MULTI_SZ && list.length == sizeof(want) &&
          !memcmp(list.bytes, want, sizeof(want)));
    /* What an earlier installation wrote stays first, and a full list ends. */
    for (i = 0; i < 6; ++i) {
        sprintf(name, "USB#VID_7777&PID_000%u#1", i);
        device(name, 1);
    }
    touchpads(&machine, &list);
    CHECK(!memcmp(list.bytes, want, sizeof(want) - 1) && list.length <= SETUP_DATA &&
          !list.bytes[list.length - 1] && !list.bytes[list.length - 2]);
}

/* What Setup learns of HID game pads: each vector's table as the stand-in's
 * answer. */
static void hid_pads_asked(void)
{
    int n, i, want, got;

    fresh();
    stand = NULL;
    CHECK(hid_pads(&machine) == -1);
    for (n = 0; n < HIDPADV_COUNT; ++n) {
        const HIDPADV *v = &hidpadv[n];

        stand = v->Bytes;
        stand_bytes = v->Len;
        want = v->Expect ? 0 : -1;
        for (i = 0; v->Expect && i < 4; ++i)
            if (v->Expect[i * 16])
                want = 1;
        got = hid_pads(&machine);
        if (got != want)
            printf("vector: %s\n", v->Name);
        CHECK(got == want);
    }
    stand = NULL;
}

int main(void)
{
    kits();
    hid_pads_asked();
    pads_found();
    screens_marked();
    pads_in_log();
    notes();
    give_back();
    survivor();
    printf("Driver host checks: %u failures\n", failures);
    return failures != 0;
}
