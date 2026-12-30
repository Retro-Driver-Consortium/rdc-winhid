/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "setupreal.h"
#include "realsys.h"
#include "../../wdm/pad/rdcupmrg.c"   /* XpHidRead */

/* rdc-winwdm's HOSTCTL.EXE on NT 3.1 to 4.0 (record 0011 section 7.6.9):
 * which of its commands would make the driver host usable, and their run.
 * Only a kit in the place its own Setup records or uses is taken. */

#define KIT_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\WdmKit"
#define TOOL_LIMIT 0x400000UL
#define TOOL_WAIT 120000UL

static int join(char *out, const char *directory, const char *name)
{
    int n = lstrlenA(directory);
    while (n && directory[n - 1] == '\\')
        --n;
    if (!n || n + 1 + lstrlenA(name) >= SETUP_ROOT)
        return 0;
    lstrcpyA(out, directory);
    out[n] = '\\';
    lstrcpyA(out + n + 1, name);
    return 1;
}

static int plain_file(const char *path)
{
    DWORD attributes = GetFileAttributesA(path);
    return attributes != 0xffffffffUL && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

/* Kits before 1.7 have no early start: their HOSTCTL lacks its text. */
static int knows_early(const char *path)
{
    static const char want[] = "HOSTCTL early";
    const DWORD n = sizeof(want) - 1;
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD size, got = 0, i, j;
    char *image;
    int found = 0;
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    size = GetFileSize(file, NULL);
    if (size >= n && size <= TOOL_LIMIT &&
        (image = VirtualAlloc(NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) != NULL) {
        if (ReadFile(file, image, size, &got, NULL) && got == size)
            for (i = 0; !found && i <= size - n; ++i) {
                for (j = 0; j < n && image[i + j] == want[j]; ++j)
                    ;
                found = j == n;
            }
        VirtualFree(image, 0, MEM_RELEASE);
    }
    CloseHandle(file);
    return found;
}

static int kit_folder(char *out)
{
    DWORD type = 0, size = SETUP_ROOT - 1;
    HKEY key;
    LONG error;
    out[0] = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, KIT_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    error = RegQueryValueExA(key, "InstallLocation", NULL, &type, (LPBYTE)out, &size);
    RegCloseKey(key);
    if (error != ERROR_SUCCESS || type != REG_SZ || size >= SETUP_ROOT) {
        out[0] = 0;
        return 0;
    }
    out[size] = 0;
    return out[0] != 0;
}

static unsigned host_kit(void *context, int present, int *kit)
{
    struct real_system *system = context;
    char folder[2][SETUP_ROOT], tool[SETUP_ROOT], image[SETUP_ROOT];
    unsigned place, count = 0;
    *kit = 0;
    system->host_tool[0] = 0;
    count += kit_folder(folder[count]);
    count += join(folder[count], system->system_root, "WINWDM");
    for (place = 0; place < 2 * count; ++place) {
        const char *base = folder[place / 2];
        if (!join(tool, base, place % 2 ? "HOSTCTL.EXE" : "HOST\\HOSTCTL.EXE") || !plain_file(tool))
            continue;
        *kit = 1;
        if (!knows_early(tool))
            continue;
        /* The command copies WDMHOST.SYS from its own folder. */
        if (!present && (!join(image, base, place % 2 ? "WDMHOST.SYS" : "HOST\\WDMHOST.SYS") ||
                         !plain_file(image)))
            continue;
        lstrcpyA(system->host_tool, tool);
        return present ? HOST_EARLY : HOST_REGISTER | HOST_EARLY;
    }
    return 0;
}

static HANDLE claim; /* real_host_claim. */
static int surviving; /* A HOSTCTL that could not be ended. */

int real_host_run(const struct real_system *system, const char *arguments)
{
    char command[SETUP_ROOT + 32];
    STARTUPINFOA startup;
    PROCESS_INFORMATION child;
    DWORD code = 0;
    HANDLE process = GetCurrentProcess(), kept = NULL;
    int result = -1;
    if (surviving || !system->host_tool[0] || lstrlenA(arguments) > 24)
        return -1;
    lstrcpyA(command, "\"");
    lstrcatA(command, system->host_tool);
    lstrcatA(command, "\" ");
    lstrcatA(command, arguments);
    real_zero(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    /* HOSTCTL inherits the claim: it may outlive a Setup the user ends. */
    if (claim && !DuplicateHandle(process, claim, process, &kept, 0, TRUE, DUPLICATE_SAME_ACCESS))
        return -1;
    code = CreateProcessA(system->host_tool, command, NULL, NULL, kept != NULL, 0, NULL, NULL,
                          &startup, &child);
    if (kept)
        CloseHandle(kept);
    if (!code)
        return -1;
    if (WaitForSingleObject(child.hProcess, TOOL_WAIT) == WAIT_OBJECT_0) {
        if (GetExitCodeProcess(child.hProcess, &code))
            result = (int)code;
    } else {
        /* Ended, so that it writes nothing after this run. */
        TerminateProcess(child.hProcess, 1);
        surviving = WaitForSingleObject(child.hProcess, 10000) != WAIT_OBJECT_0;
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return result;
}

/* One Setup at a time from the first command to the end of its run, and of
 * HOSTCTL's if that lasts longer: another one must not take the host back or
 * judge it meanwhile. */
int real_host_claim(const struct real_system *system)
{
    if (!claim)
        claim = real_setup_claim(system);
    return claim != NULL;
}

/* The note of what Setup ran stands before the first command and goes after
 * the last one, so that a stop anywhere leaves it. It has a key of its own:
 * the installation record's key is made and removed by the plan. */
int real_host_note(unsigned note)
{
    HKEY parent, key;
    DWORD made, old = 0, size = sizeof(old), type, keys = 0, values = 0, unused[6];
    FILETIME written;
    LONG error;
    if (note) {
        error = RegCreateKeyExA(HKEY_LOCAL_MACHINE, SETUP_HOST_NOTE_PARENT, 0, "", 0,
                                KEY_CREATE_SUB_KEY, NULL, &parent, &made);
        if (error != ERROR_SUCCESS)
            return 0;
        if (made == REG_CREATED_NEW_KEY)
            note |= HOST_PARENT_MADE;
        error = RegCreateKeyExA(parent, SETUP_HOST_NOTE_LEAF, 0, "", 0,
                                KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &key, &made);
        RegCloseKey(parent);
        if (error != ERROR_SUCCESS)
            return 0;
        if (RegQueryValueExA(key, SETUP_HOST_NOTE, NULL, &type, (LPBYTE)&old, &size) == ERROR_SUCCESS &&
            type == REG_DWORD && size == sizeof(old))
            note |= old & HOST_PARENT_MADE;
        error = RegSetValueExA(key, SETUP_HOST_NOTE, 0, REG_DWORD, (const BYTE *)&note, sizeof(note));
        if (error == ERROR_SUCCESS)
            error = RegFlushKey(key);
        RegCloseKey(key);
        return error == ERROR_SUCCESS;
    }
    error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, SETUP_HOST_NOTE_KEY, 0, KEY_QUERY_VALUE, &key);
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        return 1;
    if (error != ERROR_SUCCESS)
        return 0;
    RegQueryValueExA(key, SETUP_HOST_NOTE, NULL, &type, (LPBYTE)&old, &size);
    RegCloseKey(key);
    if (RegDeleteKeyA(HKEY_LOCAL_MACHINE, SETUP_HOST_NOTE_KEY) != ERROR_SUCCESS)
        return 0;
    /* The key above it goes only when Setup made it here and nothing is in it. */
    if ((old & HOST_PARENT_MADE) &&
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, SETUP_HOST_NOTE_PARENT, 0, KEY_QUERY_VALUE, &parent) == ERROR_SUCCESS) {
        char name[4];
        DWORD length = sizeof(name);
        error = RegQueryInfoKeyA(parent, name, &length, NULL, &keys, &unused[0], &unused[1], &values,
                                 &unused[2], &unused[3], &unused[4], &written);
        RegCloseKey(parent);
        if ((error == ERROR_SUCCESS || error == ERROR_MORE_DATA) && !keys && !values)
            RegDeleteKeyA(HKEY_LOCAL_MACHINE, SETUP_HOST_NOTE_PARENT);
    }
    return 1;
}

/* The drivers of the host in one control set: 1 for one of Setup's, 2 for
 * another one, 4 when the list cannot be read. In a set other than the
 * running one a driver of Setup's counts while its Start is below 4. */
static unsigned host_users(unsigned long set)
{
    char path[64], name[SETUP_NAME];
    unsigned found = 0, i, k;
    HKEY key;
    LONG error;
    if (set)
        wsprintfA(path, "SYSTEM\\ControlSet%03lu\\" SETUP_TOUCH_HOST "\\Drivers", set);
    else
        lstrcpyA(path, "SYSTEM\\CurrentControlSet\\" SETUP_TOUCH_HOST "\\Drivers");
    error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_ENUMERATE_SUB_KEYS, &key);
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        return 0;
    if (error != ERROR_SUCCESS)
        return 4;
    for (i = 0; (error = RegEnumKeyA(key, i, name, sizeof(name))) == ERROR_SUCCESS; ++i) {
        for (k = 0; k < SETUP_HOSTED_COUNT && lstrcmpiA(name, setup_hosted[k].name); ++k)
            ;
        if (k == SETUP_HOSTED_COUNT)
            found |= 2;
        else if (!set)
            found |= 1;
        else {
            DWORD start = 0, type = 0, size = sizeof(start);
            HKEY own;
            if (RegOpenKeyExA(key, name, 0, KEY_QUERY_VALUE, &own) != ERROR_SUCCESS) {
                found |= 4;
                continue;
            }
            error = RegQueryValueExA(own, "Start", NULL, &type, (LPBYTE)&start, &size);
            RegCloseKey(own);
            if (error != ERROR_FILE_NOT_FOUND)
                found |= error != ERROR_SUCCESS || type != REG_DWORD ? 4U : start < 4 ? 1U : 0;
        }
    }
    RegCloseKey(key);
    return error == ERROR_NO_MORE_ITEMS ? found : 4;
}

/* Take back what the note says, once none of Setup's drivers is with the
 * host. It stays as it is for another driver, in any control set that can
 * start. The note stays while a driver of Setup's or something that cannot be
 * read keeps the host. 0 when the user has to be told. */
int real_host_give_back(struct real_system *system)
{
    static const char *const selects[] = { "Current", "Default", "LastKnownGood" };
    unsigned users, i;
    LONG error;
    int kit, code, done = 1;
    HKEY key;
    DWORD set, type, size = sizeof(set);
    unsigned note = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, SETUP_HOST_NOTE_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 1;
    /* The note is only right once no other Setup is at the host. */
    if (!real_host_claim(system)) {
        RegCloseKey(key);
        return 1;
    }
    if (RegQueryValueExA(key, SETUP_HOST_NOTE, NULL, &type, (LPBYTE)&set, &size) == ERROR_SUCCESS &&
        type == REG_DWORD && size == sizeof(set))
        note = (unsigned)set;
    RegCloseKey(key);
    if (!(note & (HOST_REGISTER | HOST_EARLY)))
        return 1;
    if (surviving)
        return 0;
    users = host_users(0);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\Select", 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 1;
    else {
        for (i = 0; i < 3; ++i) {
            size = sizeof(set);
            error = RegQueryValueExA(key, selects[i], NULL, &type, (LPBYTE)&set, &size);
            if (error == ERROR_FILE_NOT_FOUND || (error == ERROR_SUCCESS && type == REG_DWORD && !set))
                continue;
            users |= error == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(set) && set < 1000 ?
                     host_users(set) : 4U;
        }
        RegCloseKey(key);
    }
    if (users & 5)
        return 1;
    error = users ? ERROR_FILE_NOT_FOUND :
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\" SETUP_TOUCH_HOST, 0,
                          KEY_QUERY_VALUE, &key);
    if (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
        return 1;
    if (error == ERROR_SUCCESS) {
        RegCloseKey(key);
        done = 0;
        if (host_kit(system, 1, &kit)) {
            code = real_host_run(system, note & HOST_REGISTER ? "host unregister" :
                                         note & HOST_WAS_OFF ? "early off" : "early restore");
            /* 3: the PC starts from USB by now and needs the early start. */
            done = code == 0 || (code == 3 && !(note & HOST_REGISTER));
        }
    }
    /* What did not work is tried again at the next run. */
    if (done)
        real_host_note(0);
    return done;
}

/* USB\VID_v&PID_p, with &MI_nn for one interface: what stands before the
 * second # of a device key's name, or before the space after a device ID in
 * the host's log, without a revision. */
static int device_id(const char *key, char end, char *id, unsigned size)
{
    static const char shape[] = "USB#VID_xxxx&PID_xxxx", part[] = "&MI_xx";
    const char *want = shape;
    unsigned i, n = 0, at = 0;
    for (;;) {
        for (i = 0; want[i]; ++i, ++at) {
            char c = key[at], w = want[i];
            if (c >= 'a' && c <= 'z')
                c = (char)(c - 'a' + 'A');
            if (c == '\\' && end == ' ')
                c = '#';
            if (w == 'x' ? !((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')) : c != w)
                return 0;
            if (n + 1 >= size)
                return 0;
            id[n++] = c == '#' ? '\\' : c;
        }
        if (want == shape && (key[at] == '&' && (key[at + 1] == 'R' || key[at + 1] == 'r')))
            while (key[++at] && key[at] != '&' && key[at] != end)
                ;
        if (key[at] == end) {
            id[n] = 0;
            return 1;
        }
        if (want == part)
            return 0;
        want = part;
    }
}

static void add_id(struct setup_snapshot *list, const char *id)
{
    unsigned at = 0, n = (unsigned)lstrlenA(id) + 1;
    if (list->presence == STATE_PRESENT)
        for (; at < list->length && list->bytes[at]; at += (unsigned)lstrlenA((const char *)list->bytes + at) + 1)
            if (!lstrcmpiA((const char *)list->bytes + at, id))
                return;
    if (at + n + 1 > SETUP_DATA)
        return;
    list->presence = STATE_PRESENT;
    list->type = SETUP_MULTI_SZ;
    lstrcpyA((char *)list->bytes + at, id);
    list->bytes[at + n] = 0;
    list->length = at + n + 1;
}

static void drop_id(struct setup_snapshot *list, const char *id)
{
    unsigned at, n, i;
    if (list->presence != STATE_PRESENT)
        return;
    for (at = 0; at < list->length && list->bytes[at]; at += n) {
        n = (unsigned)lstrlenA((const char *)list->bytes + at) + 1;
        if (lstrcmpiA((const char *)list->bytes + at, id))
            continue;
        for (i = at; i + n < list->length; ++i)
            list->bytes[i] = list->bytes[i + n];
        list->length -= n;
        if (!list->bytes[0])
            list->presence = STATE_ABSENT;
        return;
    }
}

static const char *after(const char *line, const char *text)
{
    while (*text)
        if (*line++ != *text++)
            return NULL;
    return line;
}

static int ends(const char *line, const char *text)
{
    int n = lstrlenA(line), m = lstrlenA(text);
    return n >= m && !lstrcmpA(line + n - m, text);
}

/* What the driver host wrote while it started the USB devices, for a
 * rdc-usb-windows that leaves no mark. Three lines name a touch pad: the new
 * device with the generic HID driver, that driver's word about its reports
 * (which would name a keyboard beside the pad), and the start of the same
 * node. Anything else between two devices belongs to neither. */
static void touchpad_log(char *log, struct setup_snapshot *list)
{
    char id[40], seen[4 + 4 + 2];
    const char *p, *node = NULL;
    char *line, *next;
    unsigned i, digits = 0;
    int pad = 0;
    for (line = log; *line; line = next) {
        for (next = line; *next && *next != '\n'; ++next)
            ;
        if (!*next)
            return;             /* a line the end of the buffer cut */
        *next++ = 0;
        if (next - line > 1 && ends(line, "\r"))
            line[lstrlenA(line) - 1] = 0;
        if ((p = after(line, "host: node ")) != NULL) {
            for (i = 0; p[i] >= '0' && p[i] <= '9'; ++i)
                ;
            if (after(p + i, " child of ")) {
                node = NULL;
                pad = 0;
                if (!ends(line, " -> rdcuhdu"))
                    continue;
                for (p += i; *p && *p != ':'; ++p)
                    ;
                if (*p && p[1] == ' ' && device_id(p + 2, ' ', id, sizeof(id))) {
                    node = line + sizeof("host: node ") - 1;
                    digits = i;
                }
            } else if (node && pad && i == digits && after(p + i, " rdcuhdu start device -> 0") &&
                       ends(line, "-> 0")) {
                for (i = 0; i < digits && p[i] == node[i]; ++i)
                    ;
                /* The driver's word names no interface: beside a keyboard on
                   another interface it could be about either. */
                if (i == digits && !id[sizeof("USB\\VID_xxxx&PID_xxxx") - 1])
                    add_id(list, id);
                node = NULL;
            }
        } else if (node && (p = after(line, "hid ")) != NULL && lstrlenA(p) > 9 && p[4] == ':' && p[9] == ':') {
            /* The same VID and PID as the ID: USB\VID_vvvv&PID_pppp. */
            for (i = 0; i < 4; ++i) {
                seen[i] = id[8 + i];
                seen[5 + i] = id[17 + i];
            }
            seen[4] = ':';
            seen[9] = 0;
            for (i = 0; i < 9 && (p[i] >= 'a' && p[i] <= 'f' ? p[i] - 'a' + 'A' : p[i]) == seen[i]; ++i)
                ;
            pad = i == 9 && !lstrcmpA(p + 9, ": reports of a touchpad");
        }
    }
}

static void host_log(struct setup_snapshot *list)
{
    enum { ROOM = 16385 };
    HANDLE host = CreateFileA("\\\\.\\WDMHOST", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, 0, NULL);
    DWORD got = 0;
    char *log;
    if (host == INVALID_HANDLE_VALUE)
        return;
    log = VirtualAlloc(NULL, ROOM, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    /* IOCTL 0x900 of the host: its log, as HOSTCTL log prints it. */
    if (log && DeviceIoControl(host, 0x222400UL, NULL, 0, log, ROOM - 1, &got, NULL) && got < ROOM) {
        log[got] = 0;
        touchpad_log(log, list);
    }
    if (log)
        VirtualFree(log, 0, MEM_RELEASE);
    CloseHandle(host);
}

/* rdc-usb-windows 0.2.2.0 and later leave this value in the key of a device
 * that has such a HID collection: 1, or 0 with a keyboard beside it. The host
 * binds by ID, so one device with a 0 keeps every device of its ID out, one
 * that an earlier run took too. */
static void marked_as(const char *value, DWORD wanted, struct setup_snapshot *list)
{
    static const char below[] = "\\Device Parameters";
    char name[260 + sizeof(below)], id[40];
    HKEY devices, key;
    DWORD i, size, type, mark;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\" SETUP_TOUCH_HOST "\\Devices", 0,
                      KEY_ENUMERATE_SUB_KEYS, &devices) != ERROR_SUCCESS)
        return;
    for (i = 0; i < 1024 && RegEnumKeyA(devices, i, name, 260) == ERROR_SUCCESS; ++i) {
        if (!device_id(name, '#', id, sizeof(id)))
            continue;
        lstrcatA(name, below);
        if (RegOpenKeyExA(devices, name, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
            continue;
        size = sizeof(mark);
        if (RegQueryValueExA(key, value, NULL, &type, (LPBYTE)&mark, &size) == ERROR_SUCCESS &&
            type == REG_DWORD && size == sizeof(mark) && mark == wanted) {
            if (wanted)
                add_id(list, id);
            else
                drop_id(list, id);
        }
        RegCloseKey(key);
    }
    RegCloseKey(devices);
}

static void marked(const char *value, struct setup_snapshot *list)
{
    marked_as(value, 1, list);
    marked_as(value, 0, list);
}

static void touchpads(void *context, struct setup_snapshot *list)
{
    (void)context;
    host_log(list);
    marked("RdcUsbHidTouchPad", list);
}

static void screens(void *context, struct setup_snapshot *list)
{
    (void)context;
    marked("RdcUsbHidTouchScreen", list);
}

static int hid_pads(void *context)
{
    static XU8 bytes[XP_HID_TABLE_MAX];
    XP_HID_PAD pads[XP_HID_PADS];
    HANDLE device = CreateFileA("\\\\.\\RdcuHidClass", 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
    DWORD got = 0;
    BOOL answered;
    unsigned i;

    (void)context;
    if (device == INVALID_HANDLE_VALUE)
        return -1;
    answered = DeviceIoControl(device, IOCTL_RDCUHC_PADS, NULL, 0, bytes, sizeof(bytes), &got,
                               NULL);
    CloseHandle(device);
    if (!answered || got > sizeof(bytes) || !XpHidRead(bytes, got, pads))
        return -1;
    for (i = 0; i < XP_HID_PADS; i++)
        if (pads[i].Present)
            return 1;
    return 0;
}

void real_fill_host(struct real_system *system)
{
    if (!system->fact_hid_pads)
        system->fact_hid_pads = hid_pads;
    if (!system->fact_screens)
        system->fact_screens = screens;
    if (!system->fact_touchpads)
        system->fact_touchpads = touchpads;
    if (!system->fact_host_kit)
        system->fact_host_kit = host_kit;
}
