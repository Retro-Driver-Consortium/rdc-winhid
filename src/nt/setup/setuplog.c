/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "realsys.h"
#include "setupreal.h"
#include "setuplog.h"
#ifdef RDCH_LOG_BUILD
#include "buildid.h"
#else
#define RDCH_BUILD "00000000"
#endif

#define LOG_LINE 1024
#define LOG_COPY (640UL * 1024)
/* A run that finds its log over this keeps it as the one older copy. */
#define LOG_MOST 0x40000UL

static HANDLE log_file;
/* The folder Setup runs from, then the one above it. */
static char package_dirs[2][SETUP_ROOT];

void setup_log_to(void *file)
{
    log_file = file == INVALID_HANDLE_VALUE ? NULL : file;
}

void setup_log_package(const char *folder)
{
    unsigned i = 0, parent = 0;
    for (; folder[i] && i + 1 < SETUP_ROOT; ++i) {
        package_dirs[0][i] = package_dirs[1][i] = folder[i];
        if (folder[i] == '\\' && folder[i + 1])
            parent = i;
    }
    /* A root alone names nobody. */
    package_dirs[0][i > 3 ? i : 0] = 0;
    /* Setup copies files from the folder above as well. */
    package_dirs[1][parent > 3 ? parent : 0] = 0;
}

/* --- what a line must not carry ---------------------------------------- */

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static int begins(const char *text, const char *with)
{
    while (*with && lower(*with) == lower(*text)) {
        ++with;
        ++text;
    }
    return !*with;
}

/* A character that cannot be part of an instance ID as a line writes it. */
static int id_end(char c)
{
    return (unsigned char)c <= ' ' || c == ',' || c == '"' || c == ']' || c == ')' || c == ';';
}

static int word_char(char c)
{
    return (c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z') || c == '_';
}

void setup_log_clean(const char *in, char *out, unsigned size)
{
    static const char *const buses[] = {
        "1394\\", "ACPI\\", "ACPI_HAL\\", "BIOS\\", "BTH\\", "BTHENUM\\", "BTHLE\\", "DISPLAY\\", "FDC\\", "HID\\", "IDE\\", "ISAPNP\\",
        "LPTENUM\\", "MF\\", "PCI\\", "PCIIDE\\", "PCMCIA\\", "PLATI2C\\", "RDCHIDI\\", "RDCSMB\\",
        "ROOT\\", "SCSI\\", "SERENUM\\", "STORAGE\\", "SW\\", "UMB\\", "USB\\", "USBSTOR\\", "V1394\\"
    };
    static const char *const profiles[] = { "Documents and Settings\\", "DOCUME~1\\", "Profiles\\", "Users\\" };
    unsigned n = 0, i = 0, k, j;

    if (!size)
        return;
    while (in[i] && n + 1 < size) {
        char before = i ? in[i - 1] : 0;
        for (j = 0; j < 2 && !(package_dirs[j][0] && begins(in + i, package_dirs[j])); ++j)
            ;
        if (j < 2) {
            const char *p;
            for (k = 0; k < 2 && in[i + k] && n + 1 < size; ++k)
                out[n++] = in[i + k];
            for (p = "\\..."; *p && n + 1 < size;)
                out[n++] = *p++;
            i += (unsigned)lstrlenA(package_dirs[j]);
            continue;
        }
        /* A server's name in a path to another computer. */
        if (in[i] == '\\' && in[i + 1] == '\\' && word_char(in[i + 2]) && (!i || id_end(before) || before == '=') &&
            n + 4 < size) {
            out[n++] = '\\';
            out[n++] = '\\';
            out[n++] = '*';
            for (i += 2; in[i] && in[i] != '\\' && !id_end(in[i]); ++i)
                ;
            continue;
        }
        if (before == '\\') {
            for (k = 0; k < sizeof(profiles) / sizeof(profiles[0]); ++k)
                if (begins(in + i, profiles[k]))
                    break;
            if (k < sizeof(profiles) / sizeof(profiles[0])) {
                const char *p = profiles[k];
                unsigned m = (unsigned)lstrlenA(p);
                while (*p && n + 1 < size)
                    out[n++] = *p++;
                if (n + 1 < size)
                    out[n++] = '*';
                for (i += m; in[i] && in[i] != '\\' && in[i] != '"' && in[i] != '\r' && in[i] != '\n' &&
                             !(in[i] == ':' && in[i + 1] == ' '); ++i)
                    ;
                continue;
            }
        }
        /* After anything but a letter or digit: an ID can be a value's name. */
        if (!word_char(before)) {
            for (k = 0; k < sizeof(buses) / sizeof(buses[0]); ++k)
                if (begins(in + i, buses[k]))
                    break;
            if (k < sizeof(buses) / sizeof(buses[0])) {
                unsigned m = (unsigned)lstrlenA(buses[k]);
                /* The device ID, then nothing of the instance. */
                for (j = 0; j < m && n + 1 < size; ++j)
                    out[n++] = in[i++];
                while (in[i] && in[i] != '\\' && !id_end(in[i]) && n + 1 < size)
                    out[n++] = in[i++];
                if (in[i] == '\\')
                    for (++i; in[i] && in[i] != '\\' && !id_end(in[i]) &&
                              !(in[i] == ':' && (unsigned char)in[i + 1] <= ' '); ++i)
                        ;
                continue;
            }
        }
        out[n++] = in[i++];
    }
    out[n] = 0;
}

const char *setup_log_copy(const char *text)
{
    /* Static: the required log must not fail for want of memory. */
    static char copy[LOG_COPY];
    setup_log_clean(text, copy, LOG_COPY);
    return copy;
}

/* --- writing ------------------------------------------------------------ */

/* The log is opened through to the disk, so a crash leaves the last step
 * readable. A failed write is let pass. */
static int room(const char *path);
static char room_path[SETUP_ROOT];
static unsigned since_room;

static void emit(const char *text, unsigned length)
{
    DWORD written, error = GetLastError();
    /* Setup copies files meanwhile: the drive is looked at again, and the
     * detail lines end before they take what the run needs. */
    if (log_file && (since_room += length) > 4096) {
        since_room = 0;
        if (room_path[0] && !room(room_path))
            log_file = NULL;
    }
    if (log_file && length)
        (void)WriteFile(log_file, text, length, &written, NULL);
    SetLastError(error);
}

static void add(char *line, const char *s)
{
    unsigned n = (unsigned)lstrlenA(line);
    while (s && *s && n + 1 < LOG_LINE)
        line[n++] = *s++;
    line[n] = 0;
}

static void add_number(char *line, unsigned long v)
{
    char digits[11];
    unsigned i = sizeof(digits) - 1;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    add(line, digits + i);
}

static void add_hex(char *line, unsigned long v, unsigned digits)
{
    char text[9];
    unsigned i;
    for (i = 0; i < digits; ++i)
        text[i] = "0123456789ABCDEF"[(v >> (4 * (digits - 1 - i))) & 15];
    text[digits] = 0;
    add(line, text);
}

/* Cleaned, with its line end unless more of the line follows. */
static void put_line(const char *line, int end)
{
    static char clean[LOG_LINE + 4];
    unsigned n;
    setup_log_clean(line, clean, LOG_LINE);
    n = (unsigned)lstrlenA(clean);
    if (end) {
        clean[n++] = '\r';
        clean[n++] = '\n';
    }
    emit(clean, n);
}

void setup_log(const char *a, const char *b, const char *c)
{
    char line[LOG_LINE];
    DWORD error = GetLastError();
    line[0] = 0;
    add(line, a);
    add(line, b);
    add(line, c);
    put_line(line, 1);
    SetLastError(error);
}

void setup_log_line(const char *text)
{
    setup_log(text, NULL, NULL);
}

void setup_log_number(const char *before, unsigned long n, const char *after)
{
    char text[11];
    char line[LOG_LINE];
    line[0] = 0;
    add_number(line, n);
    lstrcpyA(text, line);
    setup_log(before, text, after);
}

void setup_log_lines(const char *tag, const char *text)
{
    char one[LOG_LINE];
    while (text && *text) {
        unsigned n = 0;
        while (*text && *text != '\n') {
            if (*text != '\r' && n + 1 < sizeof(one))
                one[n++] = *text;
            ++text;
        }
        if (*text)
            ++text;
        one[n] = 0;
        if (n)
            setup_log(tag, one, NULL);
    }
}

/* Whether the name is free, or holds a log Setup wrote: any other file of
 * that name stays. */
static int our_or_none(const char *path)
{
    static const char title[] = "RDC WinHID Setup";
    char head[sizeof(title) - 1];
    DWORD got = 0;
    unsigned i = 0;
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);

    if (file == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    if (ReadFile(file, head, sizeof(head), &got, NULL) && got == sizeof(head))
        while (i < sizeof(head) && head[i] == title[i])
            ++i;
    CloseHandle(file);
    return i == sizeof(head);
}

int setup_log_full(const char *path)
{
    WIN32_FIND_DATAA found;
    HANDLE find = FindFirstFileA(path, &found);

    if (find == INVALID_HANDLE_VALUE)
        return 0;
    FindClose(find);
    return !(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
           (found.nFileSizeHigh || found.nFileSizeLow > LOG_MOST);
}

void setup_log_roll(const char *path)
{
    static char old[SETUP_ROOT], passing[SETUP_ROOT];
    unsigned n = (unsigned)lstrlenA(path);

    if (n < 4 || n >= sizeof(old) || path[n - 4] != '.')
        return;
    lstrcpyA(old, path);
    lstrcpyA(old + n - 3, "OLD");
    if (!our_or_none(old))
        return;
    /* The earlier copy stands aside and goes only when the log has its name:
     * a rename that fails costs neither file. */
    lstrcpyA(passing, old);
    passing[n - 1] = '~';
    if (!our_or_none(passing))
        return;
    DeleteFileA(passing);
    (void)MoveFileA(old, passing);
    if (!MoveFileA(path, old)) {
        (void)MoveFileA(passing, old);
        return;
    }
    DeleteFileA(passing);
}

/* Room enough that the detail lines cannot take what the report and the
 * record of this run need. */
#define LOG_ROOM (1024UL * 1024)

static int room(const char *path)
{
    char root[4];
    DWORD sectors, bytes, clusters, all;
    if (!path[0] || path[1] != ':')
        return 1;
    root[0] = path[0];
    lstrcpyA(root + 1, ":\\");
    if (!GetDiskFreeSpaceA(root, &sectors, &bytes, &clusters, &all) || !sectors || !bytes)
        return 1;
    return clusters > LOG_ROOM / (sectors * bytes);
}

int setup_log_room(const char *path)
{
    unsigned i;
    for (i = 0; path[i] && i + 1 < sizeof(room_path); ++i)
        room_path[i] = path[i];
    room_path[i] = 0;
    since_room = 0;
    return room(room_path);
}

/* --- the start of a run -------------------------------------------------- */

static void registry_text(const char *key, const char *name, char *out, DWORD size)
{
    HKEY handle;
    DWORD type = 0, length = size - 1;
    out[0] = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE, &handle) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExA(handle, name, NULL, &type, (LPBYTE)out, &length) != ERROR_SUCCESS ||
        type != REG_SZ || length >= size)
        length = 0;
    out[length] = 0;
    RegCloseKey(handle);
}

void setup_log_start(const char *version, const char *switches, const char *package)
{
    static const char current[] = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    char line[LOG_LINE], text[128], pack[32];
    SYSTEMTIME now;
    SYSTEM_INFO system;

    setup_log_line("---- RDC WinHID Setup run ----");
    GetLocalTime(&now);
    wsprintfA(text, "%04u-%02u-%02u %02u:%02u:%02u", now.wYear, now.wMonth, now.wDay, now.wHour,
              now.wMinute, now.wSecond);
    line[0] = 0;
    add(line, "Start: version ");
    add(line, version);
    add(line, ", build " RDCH_BUILD ", ");
    add(line, text);
    put_line(line, 1);
    line[0] = 0;
    add(line, "Start: Windows NT ");
    registry_text(current, "CurrentVersion", text, sizeof(pack));
    add(line, text);
    registry_text(current, "CurrentBuildNumber", text, sizeof(pack));
    add(line, ", build ");
    add(line, text);
    registry_text(current, "CSDVersion", pack, sizeof(pack));
    add(line, ", ");
    add(line, pack[0] ? pack : "no service pack");
    GetSystemInfo(&system);
    add(line, ", language 0x");
    add_hex(line, GetSystemDefaultLangID(), 4);
    add(line, ", code page ");
    add_number(line, GetACP());
    add(line, ", processor ");
    add_number(line, system.dwProcessorType);
    put_line(line, 1);
    line[0] = 0;
    add(line, "Start: switches");
    add(line, switches[0] ? switches : " none");
    put_line(line, 1);
    setup_log("Start: run from ", package, NULL);
}

void setup_log_end(unsigned result, unsigned reason, unsigned exit_code, int restart, unsigned long seconds)
{
    setup_log_number("End: result ", result, restart ? ", restart needed" : ", no restart needed");
    setup_log_number("End: reason ", reason, "");
    setup_log_number("End: exit code of the work ", exit_code, "");
    setup_log_number("End: seconds taken ", seconds, "");
}

/* --- what was found, chosen and planned ---------------------------------- */

const char *setup_log_component(unsigned bit)
{
    return bit == CMP_PS2 ? "PS/2 keyboards, mice and touch pads" :
           bit == CMP_SMB ? "SMBus touch pads" :
           bit == CMP_HIDI ? "I2C touch pads and touch screens" :
           bit == CMP_SERIAL ? "serial touch screens" :
           bit == CMP_HOSTED ? "USB touch screens" :
           bit == CMP_PAD ? "USB game pads" :
           bit == CMP_TOUCHPAD ? "USB touch pads" :
           bit == CMP_COMMON ? "programs" : "another product's part";
}

void setup_log_rows(const struct setup_devices *devices)
{
    unsigned i;
    for (i = 0; i < devices->count; ++i) {
        const struct setup_device_row *row = &devices->row[i];
        char line[LOG_LINE];
        line[0] = 0;
        add(line, "Found: ");
        add(line, row->name);
        if (!row->found) {
            add(line, ": not found");
            put_line(line, 1);
            continue;
        }
        if (row->instance[0]) {
            add(line, "; ");
            add(line, row->instance);
        }
        if (row->hardware_id[0]) {
            add(line, "; ");
            add(line, row->hardware_id);
        }
        add(line, "; driver ");
        add(line, row->provider[0] ? row->provider : "");
        add(line, row->provider[0] && row->driver[0] ? ", " : "");
        add(line, row->driver);
        add(line, row->provider[0] || row->driver[0] ? "" : "none");
        add(line, row->can_leave ? "; offered" : "; cannot be changed");
        if (row->reason[0]) {
            add(line, ": ");
            add(line, row->reason);
        }
        put_line(line, 1);
    }
}

/* --- values -------------------------------------------------------------- */

static const char *kind_word(enum setup_kind kind)
{
    static const char *const words[] = {
        "value", "key tree", "file", "service", "service start type", "Start menu item",
        "driver package", "device driver", "file at the next start", "program", "key"
    };
    return (unsigned)kind < sizeof(words) / sizeof(words[0]) ? words[kind] : "object";
}

static void add_object(char *line, const struct setup_object *o)
{
    add(line, kind_word(o->kind));
    add(line, " ");
    add(line, o->name);
    if (o->value[0]) {
        add(line, " [");
        add(line, o->value);
        add(line, "]");
    }
}

static const char *files_root;

/* Whether a value that was there holds a path that is not Windows' own: it
 * can name a user, and is not written out. */
static int foreign_path(const char *text)
{
    const char *p;
    for (p = text; *p; ++p)
        if ((p[0] == ':' && p[1] == '\\') || (p == text && p[0] == '\\' && p[1] == '\\'))
            break;
    if (!*p)
        return 0;
    if (*text == '"')
        ++text;
    return !files_root || !files_root[0] || !begins(text, files_root);
}

static void add_value(char *line, const struct setup_snapshot *s, int was)
{
    unsigned i, n = s->length;
    if (s->presence == STATE_ABSENT) {
        add(line, "absent");
        return;
    }
    if (s->presence != STATE_PRESENT) {
        add(line, "unknown");
        return;
    }
    if (n > sizeof(s->bytes))
        n = sizeof(s->bytes);
    if (s->type == REG_SZ || s->type == REG_EXPAND_SZ || s->type == REG_MULTI_SZ || s->type == SETUP_COMMAND) {
        char text[200];
        unsigned m = 0;
        for (i = 0; i < n && m + 3 < sizeof(text); ++i)
            if (s->bytes[i])
                text[m++] = s->bytes[i] < ' ' ? '?' : (char)s->bytes[i];
            else if (i + 1 < n && s->bytes[i + 1]) {
                text[m++] = ';';
                text[m++] = ' ';
            }
        text[m] = 0;
        if (was && foreign_path(text)) {
            add(line, "a path, not shown");
            return;
        }
        add(line, "\"");
        add(line, text);
        add(line, "\"");
        return;
    }
    if (s->type == SETUP_SERVICE_DATA && n >= 3) {
        add(line, "start ");
        add_number(line, s->bytes[0]);
        add(line, ", type ");
        add_number(line, s->bytes[1]);
        add(line, ", error control ");
        add_number(line, s->bytes[2]);
        return;
    }
    if (s->type == REG_DWORD && n == 4) {
        add(line, "dword ");
        add_number(line, s->bytes[0] | ((unsigned long)s->bytes[1] << 8) |
                   ((unsigned long)s->bytes[2] << 16) | ((unsigned long)s->bytes[3] << 24));
        return;
    }
    /* Other data is not written out: it can hold anything. */
    add_number(line, n);
    add(line, " bytes");
}

void setup_log_plan(const struct setup_plan *p)
{
    unsigned i, bit;
    for (i = 0; i < p->count; ++i) {
        const struct setup_step *s = &p->steps[i];
        char line[LOG_LINE];
        line[0] = 0;
        add(line, "Plan: step ");
        add_number(line, s->id);
        add(line, s->action == STEP_RESTART ? ": restart Windows" :
                  s->action == STEP_INVENTORY ? ": keep " :
                  s->action == STEP_STOP_AGENT ? ": stop " :
                  s->action == STEP_DEFER_FILE ? ": at the next start " :
                  s->action == STEP_PROVIDER_REGISTRATION ? ": register " :
                  s->intended.presence == STATE_ABSENT ? ": remove " : ": write ");
        if (s->action != STEP_RESTART)
            add_object(line, &s->object);
        add(line, " (");
        for (bit = 1; bit < CMP_PROVIDER_FIRST && !(s->component & bit); bit <<= 1)
            ;
        add(line, setup_log_component(s->component & bit));
        add(line, s->action == STEP_INVENTORY ? ", as it is wanted)" : ")");
        put_line(line, 1);
    }
}

/* --- files --------------------------------------------------------------- */

void setup_log_describe(const char *path, char *out, unsigned size)
{
    typedef DWORD (WINAPI *size_call)(LPSTR, LPDWORD);
    typedef BOOL (WINAPI *info_call)(LPSTR, DWORD, DWORD, LPVOID);
    typedef BOOL (WINAPI *query_call)(const LPVOID, LPSTR, LPVOID *, PUINT);
    static unsigned char block[4096];
    char line[128];
    WIN32_FIND_DATAA found;
    HANDLE find;
    size_call size_of;
    info_call info;
    query_call query;
    VS_FIXEDFILEINFO *fixed = NULL;
    DWORD ignored, bytes;
    UINT length = 0;
    DWORD error = GetLastError();
    unsigned n, i;

    lstrcpyA(line, " (not there)");
    find = FindFirstFileA(path, &found);
    if (find != INVALID_HANDLE_VALUE) {
    FindClose(find);
    lstrcpyA(line, " (");
    size_of = (size_call)real_resolve("version.dll", "GetFileVersionInfoSizeA", OS_NT31);
    info = (info_call)real_resolve("version.dll", "GetFileVersionInfoA", OS_NT31);
    query = (query_call)real_resolve("version.dll", "VerQueryValueA", OS_NT31);
    if (size_of && info && query) {
        bytes = size_of((LPSTR)path, &ignored);
        if (bytes && bytes <= sizeof(block) && info((LPSTR)path, 0, bytes, block) &&
            query(block, "\\", (LPVOID *)&fixed, &length) && length >= sizeof(*fixed)) {
            add_number(line, HIWORD(fixed->dwFileVersionMS));
            add(line, ".");
            add_number(line, LOWORD(fixed->dwFileVersionMS));
            add(line, ".");
            add_number(line, HIWORD(fixed->dwFileVersionLS));
            add(line, ".");
            add_number(line, LOWORD(fixed->dwFileVersionLS));
            add(line, ", ");
        }
    }
    add_number(line, found.nFileSizeLow);
    add(line, " bytes)");
    }
    for (n = (unsigned)lstrlenA(out), i = 0; line[i] && n + 1 < size; ++i)
        out[n++] = line[i];
    out[n] = 0;
    SetLastError(error);
}

/* The same for a file named below the root of the port wrappers. */
static void add_file(char *line, const char *name)
{
    static char path[SETUP_ROOT + SETUP_NAME];
    if (!files_root || lstrlenA(files_root) + 1 >= SETUP_ROOT)
        return;
    lstrcpyA(path, files_root);
    lstrcatA(path, "\\");
    lstrcatA(path, name);
    setup_log_describe(path, line, LOG_LINE);
}

/* --- the port wrappers ---------------------------------------------------- */

static struct setup_ports under;
/* The last reading: the engine reads an object before it writes it. */
static struct setup_object seen_object;
static struct setup_snapshot seen;
static int seen_there;

static void copy_bytes(void *to, const void *from, unsigned n)
{
    volatile unsigned char *t = to;
    const unsigned char *f = from;
    while (n--)
        *t++ = *f++;
}

static enum setup_status remember(enum setup_status status, const struct setup_object *o,
                                  const struct setup_snapshot *s)
{
    DWORD error = GetLastError();
    seen_there = status == PORT_OK;
    if (seen_there) {
        copy_bytes(&seen_object, o, sizeof(seen_object));
        copy_bytes(&seen, s, sizeof(seen));
    }
    SetLastError(error);
    return status;
}

/* The line up to the call, on the disk before it: its result follows. */
static void before_write(const char *verb, const struct setup_object *o, const struct setup_snapshot *s,
                         const struct setup_snapshot *old)
{
    char line[LOG_LINE];
    DWORD error = GetLastError();
    int is_file = o->kind == OBJ_FILE || o->kind == OBJ_DEFERRED;

    line[0] = 0;
    add(line, verb);
    /* The verb says what kind it is. */
    add(line, o->name);
    if (o->value[0]) {
        add(line, " [");
        add(line, o->value);
        add(line, "]");
    }
    if (!old && seen_there && seen_object.kind == o->kind && !lstrcmpiA(seen_object.name, o->name) &&
        !lstrcmpiA(seen_object.value, o->value))
        old = &seen;
    if (is_file) {
        if (s->presence == STATE_ABSENT)
            add(line, ": delete, was");
        else
            add(line, ": was");
        add_file(line, o->name);
    } else {
        if (old) {
            add(line, " was ");
            add_value(line, old, 1);
        }
        add(line, ", now ");
        add_value(line, s, 0);
    }
    put_line(line, 0);
    SetLastError(error);
}

static enum setup_status after_write(enum setup_status status, const struct setup_object *o)
{
    char line[LOG_LINE];
    DWORD error = GetLastError();

    line[0] = 0;
    if (status == PORT_OK) {
        add(line, ": OK");
        if (o && o->kind == OBJ_FILE) {
            add(line, ", now");
            add_file(line, o->name);
        }
    } else if (status == PORT_NO_CHANGE)
        add(line, ": nothing to change");
    else {
        add(line, status == PORT_PENDING ? ": left for later" : status == PORT_CONFLICT ? ": refused, not as expected" :
                  status == PORT_PROMPT ? ": stopped by a question of Windows" :
                  status == PORT_DEFERRED ? ": not confirmed" : ": failed");
        if (error) {
            add(line, ", Windows error ");
            add_number(line, error);
        }
    }
    seen_there = 0;
    put_line(line, 1);
    SetLastError(error);
    return status;
}

#define READ(port, field)                                                                   \
    static enum setup_status read_##port##_##field(void *c, const struct setup_object *o,    \
                                                   struct setup_snapshot *s)                \
    {                                                                                       \
        return remember(under.port.field(c, o, s), o, s);                                   \
    }
#define WRITE(port, field, verb)                                                            \
    static enum setup_status write_##port##_##field(void *c, const struct setup_object *o,   \
                                                    const struct setup_snapshot *s)         \
    {                                                                                       \
        before_write(verb, o, s, NULL);                                                     \
        SetLastError(NO_ERROR);                                                             \
        return after_write(under.port.field(c, o, s), o);                                   \
    }
#define CHECKED(port, field, verb)                                                          \
    static enum setup_status checked_##port##_##field(void *c, const struct setup_object *o, \
                                                      const struct setup_snapshot *s,       \
                                                      const struct setup_snapshot *old)     \
    {                                                                                       \
        before_write(verb, o, s, old);                                                      \
        SetLastError(NO_ERROR);                                                             \
        return after_write(under.port.field(c, o, s, old), o);                              \
    }

READ(registry, read)
READ(files, inspect)
READ(files, read_deferred)
READ(files, read_private)
READ(services, configuration)
READ(inf, inspect)
READ(inf, binding)
READ(shell, read)
/* Software\RDC, Software\RDC\WinHid and the Retained keys below it stay
 * while they hold what a removal keeps (settings, calibrations, the
 * installation identity): the port says so with ERROR_DIR_NOT_EMPTY, and that
 * is nothing to change. */
static int kept_key(const char *name)
{
    const char *kept = "Software\\RDC\\WinHid\\Retained\\";
    if (!lstrcmpiA(name, "Software\\RDC") || !lstrcmpiA(name, "Software\\RDC\\WinHid") ||
        !lstrcmpiA(name, "Software\\RDC\\WinHid\\Retained"))
        return 1;
    /* One driver's: the names are Setup's own, so their case is known. */
    while (*kept && *name == *kept)
        ++name, ++kept;
    return !*kept;
}

static enum setup_status write_registry_remove_key(void *c, const struct setup_object *o,
                                                   const struct setup_snapshot *s)
{
    enum setup_status status;
    before_write("Registry: remove key ", o, s, NULL);
    SetLastError(NO_ERROR);
    status = under.registry.remove_key(c, o, s);
    if (status == PORT_CONFLICT && GetLastError() == ERROR_DIR_NOT_EMPTY && kept_key(o->name)) {
        after_write(PORT_NO_CHANGE, o);
        return status;
    }
    return after_write(status, o);
}
WRITE(registry, write, "Registry: set ")
CHECKED(registry, write_checked, "Registry: set ")
WRITE(files, replace, "Copy: ")
CHECKED(files, replace_checked, "Copy: ")
WRITE(files, write_deferred, "Copy at the next start: ")
WRITE(files, write_private, "Kept copy: ")
WRITE(services, configure, "Service: set ")
WRITE(services, stop, "Service: stop ")
WRITE(inf, publish, "INF: ")
WRITE(inf, bind, "Device: ")
WRITE(shell, write, "Shortcut: ")

static enum setup_status agent_state(void *c, const struct setup_object *o, const struct setup_snapshot *a,
                                     const struct setup_snapshot *b, const struct setup_snapshot *d)
{
    setup_log("Program: ", b->presence == STATE_ABSENT ? "stop " : "start ", o->name);
    SetLastError(NO_ERROR);
    return under.agent_state(c, o, a, b, d);
}

/* Once only: a port that is already wrapped keeps what is under it. */
#define TAP(kind, port, field)                                                              \
    if (ports->port.field && ports->port.field != kind##_##port##_##field) {                \
        under.port.field = ports->port.field;                                               \
        ports->port.field = kind##_##port##_##field;                                        \
    }

/* In place: the fact gathering and the apply must go on sharing one table
 * (setupfacts.c reads the record only then). */
void setup_log_ports(struct setup_ports *ports, const char *root)
{
    files_root = root;
    seen_there = 0;
    TAP(read, registry, read);
    TAP(read, files, inspect);
    TAP(read, files, read_deferred);
    TAP(read, files, read_private);
    TAP(read, services, configuration);
    TAP(read, inf, inspect);
    TAP(read, inf, binding);
    TAP(read, shell, read);
    TAP(write, registry, remove_key);
    TAP(write, registry, write);
    TAP(checked, registry, write_checked);
    TAP(write, files, replace);
    TAP(checked, files, replace_checked);
    TAP(write, files, write_deferred);
    TAP(write, files, write_private);
    TAP(write, services, configure);
    TAP(write, services, stop);
    TAP(write, inf, publish);
    TAP(write, inf, bind);
    TAP(write, shell, write);
    if (ports->agent_state && ports->agent_state != agent_state) {
        under.agent_state = ports->agent_state;
        ports->agent_state = agent_state;
    }
}
