/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SPROBE.EXE: the guest probe of the RDCTSER.SYS serial readings.
 *
 *   SPROBE probe                     probe once, report on COM2 (NT 4.0, from SPROBE.CMD)
 *   SPROBE run <drive> <tag>         the whole NT 3.x boot: probe, install on the
 *                                    control boot, then Windows shutdown
 *   SPROBE install <ini> <value> [dry]
 *                                    write the REGINI subset of <ini> and
 *                                    Parameters\SerialTouch=<value>; dry prints
 *                                    the writes on standard output instead
 *
 * The image uses no C runtime: the MSVC 6.0 runtime imports GetVersionExA
 * and GetEnvironmentStringsW, which the NT 3.1 kernel32 does not export. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>

/* The port names are NT object-manager names. Opening a port would exercise
 * its create dispatch and may be denied after mouclass has claimed it. */
typedef struct {
    USHORT Length, MaximumLength;
    WCHAR *Buffer;
} NT_STRING;
typedef struct {
    ULONG Length;
    HANDLE RootDirectory;
    NT_STRING *ObjectName;
    ULONG Attributes;
    void *SecurityDescriptor, *SecurityQualityOfService;
} NT_ATTRIBUTES;
typedef struct {
    NT_STRING Name, Type;
} DIRECTORY_ENTRY;
typedef LONG (WINAPI *OPEN_DIR)(HANDLE *, ACCESS_MASK, NT_ATTRIBUTES *);
typedef LONG (WINAPI *QUERY_DIR)(HANDLE, void *, ULONG, BOOLEAN, BOOLEAN,
                                ULONG *, ULONG *);

#define SERVICE_KEY "System\\CurrentControlSet\\Services\\RDCTSER"
#define SETTLE_MS 5000

static HANDLE sink = INVALID_HANDLE_VALUE;

static void out(const char *format, ...)
{
    char line[1100];
    va_list args;
    DWORD written;
    int length;

    va_start(args, format);
    length = wvsprintfA(line, format, args);
    va_end(args);
    if (length < 0)
        return;
    line[length++] = '\r';
    line[length++] = '\n';
    if (sink != INVALID_HANDLE_VALUE && sink != NULL)
        WriteFile(sink, line, (DWORD)length, &written, NULL);
}

static void zero(void *memory, DWORD size)
{
    volatile BYTE *byte = (volatile BYTE *)memory;
    while (size--)
        *byte++ = 0;
}

static BOOL open_com2(void)
{
    DCB dcb;
    COMMTIMEOUTS timeouts;
    int attempt;

    for (attempt = 0; attempt < 20; attempt++) {
        sink = CreateFileA("COM2", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (sink != INVALID_HANDLE_VALUE)
            break;
        Sleep(250);
    }
    if (sink == INVALID_HANDLE_VALUE)
        return FALSE;
    zero(&dcb, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (GetCommState(sink, &dcb)) {
        dcb.BaudRate = 115200;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        SetCommState(sink, &dcb);
    }
    zero(&timeouts, sizeof(timeouts));
    timeouts.WriteTotalTimeoutConstant = 2000;
    SetCommTimeouts(sink, &timeouts);
    return TRUE;
}

static BOOL same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static void narrow(char *target, int size, const NT_STRING *source)
{
    int i, count = source->Length / 2;

    if (count > size - 1)
        count = size - 1;
    for (i = 0; i < count; i++)
        target[i] = source->Buffer[i] < 128 ? (char)source->Buffer[i] : '?';
    target[count] = 0;
}

static BOOL objects(void)
{
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    OPEN_DIR open_dir = (OPEN_DIR)GetProcAddress(ntdll, "NtOpenDirectoryObject");
    QUERY_DIR query_dir = (QUERY_DIR)GetProcAddress(ntdll, "NtQueryDirectoryObject");
    static WCHAR path[] = L"\\Device";
    NT_STRING name;
    NT_ATTRIBUTES attrs;
    union {
        DIRECTORY_ENTRY entry;
        char bytes[1024];
    } result;
    char text[260];
    HANDLE dir;
    ULONG context = 0;
    LONG status;

    name.Length = sizeof(path) - sizeof(WCHAR);
    name.MaximumLength = sizeof(path);
    name.Buffer = path;
    zero(&attrs, sizeof(attrs));
    attrs.Length = sizeof(attrs);
    attrs.ObjectName = &name;
    attrs.Attributes = 0x40; /* OBJ_CASE_INSENSITIVE */
    if (!open_dir || !query_dir || open_dir(&dir, 1, &attrs) < 0)
        return FALSE;
    while ((status = query_dir(dir, &result, sizeof(result), TRUE, FALSE,
                               &context, NULL)) >= 0) {
        DIRECTORY_ENTRY *entry = &result.entry;
        narrow(text, sizeof(text), &entry->Type);
        if (same(text, "Device")) {
            narrow(text, sizeof(text), &entry->Name);
            out("device %s", text);
        }
    }
    CloseHandle(dir);
    return status == (LONG)0x8000001a; /* STATUS_NO_MORE_ENTRIES */
}

static void map(const char *kind)
{
    char path[80], name[128], value[512];
    HKEY key;
    DWORD index, namesize, size, type;
    LONG status;

    wsprintfA(path, "HARDWARE\\DEVICEMAP\\%s", kind);
    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
    if (status != ERROR_SUCCESS) {
        out("map-status %s %ld", kind, status);
        return;
    }
    for (index = 0;; index++) {
        namesize = sizeof(name);
        size = sizeof(value) - 1;
        status = RegEnumValueA(key, index, name, &namesize, NULL,
                               &type, (BYTE *)value, &size);
        if (status != ERROR_SUCCESS)
            break;
        value[size] = 0;
        if (type == REG_SZ)
            out("map %s %s %s", kind, name, value);
    }
    RegCloseKey(key);
    out("map-status %s %ld", kind, status);
}

/* DEVICEMAP\\SERIALCOMM as it is stored: each value's name, type, size and
 * text between brackets, then what each COM name links to. Setup compares
 * the two, and the forms may differ between the systems. */
static void serial_ports(void)
{
    static const char *const ports[] = { "COM1", "COM2" };
    char name[128], value[512];
    HKEY key;
    DWORD index, namesize, size, type;
    LONG status;

    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0,
                           KEY_QUERY_VALUE, &key);
    if (status == ERROR_SUCCESS) {
        for (index = 0;; index++) {
            namesize = sizeof(name);
            size = sizeof(value) - 1;
            status = RegEnumValueA(key, index, name, &namesize, NULL,
                                   &type, (BYTE *)value, &size);
            if (status != ERROR_SUCCESS)
                break;
            value[size] = 0;
            out("serialcomm type=%lu size=%lu [%s] [%s]", type, size, name,
                type == REG_SZ ? value : "");
        }
        RegCloseKey(key);
    }
    out("serialcomm-status %ld", status);
    for (index = 0; index < sizeof(ports) / sizeof(ports[0]); index++) {
        if (QueryDosDeviceA(ports[index], value, sizeof(value)))
            out("link %s [%s]", ports[index], value);
        else
            out("link-error %s %lu", ports[index], GetLastError());
    }
}

/* Whether COM1 can be opened. A reader that owns the port keeps it from
 * every other opener. */
static void port_owner(void)
{
    HANDLE port = CreateFileA("COM1", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);

    if (port == INVALID_HANDLE_VALUE) {
        out("com1-open error %lu", GetLastError());
        return;
    }
    CloseHandle(port);
    out("com1-open ok");
}

static void service_of(const char *label, const char *name)
{
    SC_HANDLE scm, svc;
    SERVICE_STATUS status;

    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) {
        out("%s-scm-error %lu", label, GetLastError());
        return;
    }
    svc = OpenServiceA(scm, name, SERVICE_QUERY_STATUS);
    if (svc && QueryServiceStatus(svc, &status))
        out("%s %lu %lu", label, status.dwServiceType, status.dwCurrentState);
    else
        out("%s-error %lu", label, GetLastError());
    if (svc)
        CloseServiceHandle(svc);
    CloseServiceHandle(scm);
}

static void service(const char *label)
{
    service_of(label, "RDCTSER");
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    const char *event;
    switch (msg) {
    case WM_MOUSEMOVE: event = "WM_MOUSEMOVE"; break;
    case WM_LBUTTONDOWN: event = "WM_LBUTTONDOWN"; break;
    case WM_LBUTTONUP: event = "WM_LBUTTONUP"; break;
    case WM_RBUTTONDOWN: event = "WM_RBUTTONDOWN"; break;
    case WM_RBUTTONUP: event = "WM_RBUTTONUP"; break;
    case WM_MBUTTONDOWN: event = "WM_MBUTTONDOWN"; break;
    case WM_MBUTTONUP: event = "WM_MBUTTONUP"; break;
    default: return DefWindowProcA(window, msg, wp, lp);
    }
    out("%s %d %d", event, (int)(short)LOWORD(lp), (int)(short)HIWORD(lp));
    return 0;
}

static void pump(void)
{
    MSG message;
    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&message);
}

static BOOL sample(const char *phase)
{
    POINT point;
    DWORD start;

    if (!GetCursorPos(&point))
        return FALSE;
    out("begin %s %ld %ld", phase, point.x, point.y);
    start = GetTickCount();
    while (GetTickCount() - start < 5000) {
        pump();
        Sleep(10);
    }
    if (!GetCursorPos(&point))
        return FALSE;
    out("end %s %ld %ld", phase, point.x, point.y);
    return TRUE;
}

static int probe(void)
{
    WNDCLASSA cls;
    HWND window;
    int width = GetSystemMetrics(SM_CXSCREEN);
    int height = GetSystemMetrics(SM_CYSCREEN);

    service("service");
    if (!objects())
        return 1;
    out("devices-end");
    map("PointerPort");
    map("KeyboardPort");
    map("PointerClass");
    service_of("serial-service", "Serial");
    serial_ports();
    out("screen %d %d", width, height);
    zero(&cls, sizeof(cls));
    cls.lpfnWndProc = window_proc;
    cls.hInstance = GetModuleHandleA(NULL);
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.hCursor = LoadCursorA(NULL, IDC_ARROW);
    cls.lpszClassName = "RdcSerialProbe";
    if (!RegisterClassA(&cls))
        return 1;
    window = CreateWindowExA(WS_EX_TOPMOST, cls.lpszClassName, "", WS_POPUP | WS_VISIBLE,
                             0, 0, width, height, NULL, NULL, cls.hInstance, NULL);
    if (!window)
        return 1;
    SetForegroundWindow(window);
    if (!SetCursorPos(width / 8, height / 8))
        return 1;
    Sleep(500);
    pump();
    if (!sample("tap") || !sample("drag"))
        return 1;
    DestroyWindow(window);
    pump();
    port_owner();
    service("final-service");
    out("probe-end");
    return 0;
}

/* ------------------------------------------------------------ install */

static BOOL space(char c)
{
    return c == ' ' || c == '\t';
}

static char *trim(char *text)
{
    char *end;

    while (space(*text))
        text++;
    end = text + lstrlenA(text);
    while (end > text && (space(end[-1]) || end[-1] == '\r'))
        *--end = 0;
    return text;
}

static BOOL prefix(const char *text, const char *head)
{
    char save;
    char *cut = (char *)text;
    int length = lstrlenA(head);
    BOOL same;

    if (lstrlenA(text) < length)
        return FALSE;
    save = cut[length];
    cut[length] = 0;
    same = !lstrcmpiA(cut, head);
    cut[length] = save;
    return same;
}

static BOOL number(const char *text, DWORD *value)
{
    DWORD result = 0;
    int base = 10, digits = 0;

    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text += 2;
    }
    for (; *text; text++, digits++) {
        int digit;
        char c = *text;
        if (c >= '0' && c <= '9')
            digit = c - '0';
        else if (base == 16 && c >= 'a' && c <= 'f')
            digit = c - 'a' + 10;
        else if (base == 16 && c >= 'A' && c <= 'F')
            digit = c - 'A' + 10;
        else
            return FALSE;
        if (result > (0xffffffffUL - (DWORD)digit) / (DWORD)base)
            return FALSE;
        result = result * (DWORD)base + (DWORD)digit;
    }
    *value = result;
    return digits > 0;
}

/* Create a key one level at a time below HKLM. */
static LONG create_key(const char *path, HKEY *key)
{
    char part[300];
    HKEY parent = HKEY_LOCAL_MACHINE, child;
    int i = 0, j;
    LONG status;
    DWORD disposition;

    for (;;) {
        for (j = 0; path[i] && path[i] != '\\'; i++, j++) {
            if (j >= (int)sizeof(part) - 1)
                return ERROR_INVALID_PARAMETER;
            part[j] = path[i];
        }
        part[j] = 0;
        if (!j)
            return ERROR_INVALID_PARAMETER;
        status = RegCreateKeyExA(parent, part, 0, NULL, REG_OPTION_NON_VOLATILE,
                                 KEY_WRITE | KEY_READ, NULL, &child, &disposition);
        if (parent != HKEY_LOCAL_MACHINE)
            RegCloseKey(parent);
        if (status != ERROR_SUCCESS)
            return status;
        parent = child;
        if (!path[i])
            break;
        i++;
    }
    *key = parent;
    return ERROR_SUCCESS;
}

static BOOL write_value(HKEY key, const char *path, const char *name, DWORD type,
                        const BYTE *data, DWORD size, BOOL dry)
{
    LONG status;

    if (type == REG_DWORD)
        out("%s %s %s REG_DWORD 0x%08lx", dry ? "would-set" : "set", path, name,
            *(const DWORD *)data);
    else
        out("%s %s %s REG_SZ %s", dry ? "would-set" : "set", path, name, (const char *)data);
    if (dry)
        return TRUE;
    status = RegSetValueExA(key, name, 0, type, data, size);
    if (status != ERROR_SUCCESS) {
        out("install-error set %s %s %ld", path, name, status);
        return FALSE;
    }
    return TRUE;
}

/* The REGINI subset of RDCTSER.INI: ';' comments, unindented key lines
 * under \Registry\Machine\, and indented "Name = REG_SZ text" or
 * "Name = REG_DWORD number" lines. "" is an empty REG_SZ. */
static BOOL install(const char *ini, const char *touch, BOOL dry)
{
    static const char root[] = "\\Registry\\Machine\\";
    HANDLE file;
    HGLOBAL memory;
    char *text, *line, *next, path[300];
    DWORD size, got;
    HKEY key = NULL;
    BOOL ok = TRUE, have_key = FALSE;
    int keys = 0, values = 0;

    path[0] = 0;
    file = CreateFileA(ini, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        out("install-error open %s %lu", ini, GetLastError());
        return FALSE;
    }
    size = GetFileSize(file, NULL);
    if (size == 0xffffffff || size > 65536 ||
        !(memory = GlobalAlloc(GMEM_FIXED, size + 1))) {
        CloseHandle(file);
        out("install-error size %s", ini);
        return FALSE;
    }
    text = (char *)memory;
    if (!ReadFile(file, text, size, &got, NULL) || got != size) {
        CloseHandle(file);
        GlobalFree(memory);
        out("install-error read %s", ini);
        return FALSE;
    }
    CloseHandle(file);
    text[size] = 0;

    for (line = text; ok && line; line = next) {
        char *body, *name, *type, *data;
        int indented;

        next = line;
        while (*next && *next != '\n')
            next++;
        if (*next)
            *next++ = 0;
        else
            next = NULL;
        indented = space(*line);
        body = trim(line);
        if (!*body || *body == ';')
            continue;
        if (!indented) {
            if (!prefix(body, root) || !body[sizeof(root) - 1] ||
                lstrlenA(body) >= (int)sizeof(path)) {
                out("install-error key %s", body);
                ok = FALSE;
                break;
            }
            if (key)
                RegCloseKey(key);
            key = NULL;
            lstrcpyA(path, body + sizeof(root) - 1);
            if (!dry && create_key(path, &key) != ERROR_SUCCESS) {
                out("install-error create %s", path);
                ok = FALSE;
                break;
            }
            have_key = TRUE;
            keys++;
            continue;
        }
        if (!have_key) {
            out("install-error value-without-key %s", body);
            ok = FALSE;
            break;
        }
        for (type = body; *type && *type != '='; type++)
            ;
        if (*type != '=') {
            out("install-error line %s", body);
            ok = FALSE;
            break;
        }
        *type++ = 0;
        name = trim(body);
        type = trim(type);
        for (data = type; *data && !space(*data); data++)
            ;
        if (*data)
            *data++ = 0;
        data = trim(data);
        if (!*name) {
            out("install-error name %s", type);
            ok = FALSE;
        } else if (!lstrcmpiA(type, "REG_SZ")) {
            int length = lstrlenA(data);
            if (length >= 2 && data[0] == '"' && data[length - 1] == '"') {
                data[length - 1] = 0;
                data++;
                length -= 2;
            }
            ok = write_value(key, path, name, REG_SZ, (const BYTE *)data,
                             (DWORD)length + 1, dry);
        } else if (!lstrcmpiA(type, "REG_DWORD")) {
            DWORD value;
            if (!number(data, &value)) {
                out("install-error number %s %s", name, data);
                ok = FALSE;
            } else {
                ok = write_value(key, path, name, REG_DWORD, (const BYTE *)&value,
                                 sizeof(value), dry);
            }
        } else {
            out("install-error type %s %s", name, type);
            ok = FALSE;
        }
        values++;
    }
    if (key)
        RegCloseKey(key);
    key = NULL;
    GlobalFree(memory);
    if (ok && (!keys || !values)) {
        out("install-error empty %s", ini);
        ok = FALSE;
    }
    if (ok) {
        if (!dry && create_key(SERVICE_KEY "\\Parameters", &key) != ERROR_SUCCESS) {
            out("install-error create " SERVICE_KEY "\\Parameters");
            return FALSE;
        }
        ok = write_value(key, SERVICE_KEY "\\Parameters", "SerialTouch", REG_SZ,
                         (const BYTE *)touch, (DWORD)lstrlenA(touch) + 1, dry);
        if (key) {
            RegFlushKey(key);
            RegCloseKey(key);
        }
    }
    if (ok)
        out("install-done %d keys %d values", keys, values + 1);
    return ok;
}

/* EWX_SHUTDOWN | EWX_FORCE after enabling the shutdown privilege, as
 * RDCOFF.EXE does by default. RDCOFF's runtime does not load on NT 3.1. */
static BOOL power_off(void)
{
    HANDLE token;
    TOKEN_PRIVILEGES privileges;

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        if (LookupPrivilegeValueA(NULL, "SeShutdownPrivilege", &privileges.Privileges[0].Luid)) {
            privileges.PrivilegeCount = 1;
            privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(token, FALSE, &privileges, 0, NULL, NULL);
        }
        CloseHandle(token);
    }
    return ExitWindowsEx(EWX_SHUTDOWN | EWX_FORCE, 0);
}

static int run(const char *drive, const char *tag, const char *touch)
{
    char source[64], target[MAX_PATH + 32], ini[64];
    UINT length;
    int control = !lstrcmpiA(tag, "control");

    if (!open_com2())
        return 2;
    out("E0 SERIAL BOOT %s", tag);
    if (probe())
        goto failed;
    if (control) {
        wsprintfA(source, "%s:\\PKG\\RDCTSER.SYS", drive);
        length = GetSystemDirectoryA(target, MAX_PATH);
        if (!length || length >= MAX_PATH)
            goto failed;
        lstrcatA(target, "\\drivers\\rdctser.sys");
        if (!CopyFileA(source, target, FALSE)) {
            out("copy-error %lu", GetLastError());
            goto failed;
        }
        out("copied %s", target);
        wsprintfA(ini, "%s:\\PKG\\RDCTSER.INI", drive);
        if (!install(ini, touch, FALSE))
            goto failed;
        /* The delay the NT 4.0 script takes after each registry import. */
        Sleep(SETTLE_MS);
        out("E0 SERIAL INSTALLED");
    }
    out("E0 SERIAL POWEROFF");
    if (power_off())
        return 0;
    out("shutdown-error %lu", GetLastError());
failed:
    out("E0 SERIAL FAILED");
    return 1;
}

/* ------------------------------------------------------------ entry */

static int split(char *line, char **argv, int most)
{
    int argc = 0;

    while (*line && argc < most) {
        while (space(*line))
            line++;
        if (!*line)
            break;
        if (*line == '"') {
            argv[argc++] = ++line;
            while (*line && *line != '"')
                line++;
        } else {
            argv[argc++] = line;
            while (*line && !space(*line))
                line++;
        }
        if (*line)
            *line++ = 0;
    }
    return argc;
}

void __stdcall entry(void)
{
    char *argv[8];
    int argc = split(GetCommandLineA(), argv, 8);
    int code = 3;

    if (argc == 2 && !lstrcmpiA(argv[1], "probe")) {
        code = open_com2() ? probe() : 2;
    } else if ((argc == 4 || argc == 5) && !lstrcmpiA(argv[1], "run") &&
               lstrlenA(argv[2]) == 1) {
        code = run(argv[2], argv[3], argc == 5 ? argv[4] : "COM1 9600 elo");
    } else if ((argc == 4 || (argc == 5 && !lstrcmpiA(argv[4], "dry")))
               && !lstrcmpiA(argv[1], "install")) {
        sink = GetStdHandle(STD_OUTPUT_HANDLE);
        code = install(argv[2], argv[3], argc == 5) ? 0 : 1;
    }
    if (sink != INVALID_HANDLE_VALUE && sink != NULL && sink != GetStdHandle(STD_OUTPUT_HANDLE)) {
        FlushFileBuffers(sink);
        CloseHandle(sink);
    }
    ExitProcess((UINT)code);
}
