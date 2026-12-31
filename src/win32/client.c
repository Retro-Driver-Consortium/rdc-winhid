/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "client.h"
#include "calcli/calmain.h"

struct cf_app app;
const char *const cf_services[] = {
    "rdcps2", "rdcsmb", "rdchidi", "rdchidc", "rdctouch", "rdcutpad",
    "platps2", "platsmb", "plathidi", NULL
};

/* Record 0007, section 12 lists the approved strings. A string not in it is a draft. */
static const char usage[] =
    "Usage: RDCHCF32 [/touchpad | /trackpoint | /touchscreen | /pen | /calibrate | /report file | /snapshot [folder] | /quicksave | /log [file] | /settings [file]]";

unsigned cf_type_switch(const char *option)
{
    /* Fixed names, case-insensitive (record 0013, section 14.4). */
    if (lstrcmpiA(option, "/touchpad") == 0) return RDCH_ST_KIND_PAD;
    if (lstrcmpiA(option, "/trackpoint") == 0) return RDCH_ST_KIND_STICK;
    if (lstrcmpiA(option, "/touchscreen") == 0) return RDCH_ST_KIND_SCREEN;
    if (lstrcmpiA(option, "/pen") == 0) return RDCH_ST_KIND_PEN;
    return 0;
}

void cf_zero(void *dst, unsigned n)
{
    char *p = dst;
    while (n--) *p++ = 0;
}

const char *cf_path_next(const char *path)
{
    return path + (IsDBCSLeadByte((BYTE)*path) && path[1] ? 2 : 1);
}

const char *cf_basename(const char *path)
{
    const char *name = path;
    for (; *path; path = cf_path_next(path))
        if (*path == '\\' || *path == '/' || *path == ':') name = path + 1;
    return name;
}

void cf_parent(char *path)
{
    char *name = (char *)cf_basename(path);
    /* Keep the slash of a drive root. */
    if (name - path > 3) --name;
    *name = 0;
}

int cf_join(char *out, const char *dir, const char *name)
{
    unsigned a, b = (unsigned)lstrlenA(name);
    const char *p;
    int slash = 0;

    for (p = dir; *p; p = cf_path_next(p))
        slash = *p != '\\' && *p != '/';
    a = (unsigned)(p - dir);
    if (a + slash + b >= CF_PATH) return 0;
    if (out != dir) lstrcpyA(out, dir);
    if (slash) out[a++] = '\\';
    lstrcpyA(out + a, name);
    return 1;
}

LONG cf_dword(HKEY key, const char *name, DWORD *value)
{
    BYTE bytes[4];
    rdch_u32 number;
    DWORD type, size = sizeof(bytes);
    LONG result = RegQueryValueExA(key, name, NULL, &type, bytes, &size);

    if (result != ERROR_SUCCESS) return result;
    if (!cf_reg_number(type, bytes, size, &number)) return ERROR_INVALID_DATA;
    *value = number;
    return ERROR_SUCCESS;
}

LONG cf_reg_text_result(HKEY key, const char *name, char *text, DWORD size)
{
    DWORD type, bytes;
    LONG rc;

    if (size < 2) return ERROR_INVALID_PARAMETER;
    bytes = size - 2;
    rc = RegQueryValueExA(key, name, NULL, &type, (BYTE *)text, &bytes);
    if (rc == ERROR_SUCCESS && bytes > size - 2) rc = ERROR_INVALID_DATA;
    if (rc == ERROR_SUCCESS && type != REG_SZ && type != REG_EXPAND_SZ && type != REG_MULTI_SZ)
        rc = ERROR_INVALID_DATA;
    if (rc != ERROR_SUCCESS) {
        text[0] = 0;
        return rc;
    }
    text[bytes] = 0;
    text[bytes + 1] = 0;
    return ERROR_SUCCESS;
}

int cf_reg_text(HKEY key, const char *name, char *text, DWORD size)
{
    return cf_reg_text_result(key, name, text, size) == ERROR_SUCCESS;
}

int cf_service_key(const char *service, const char *subkey, HKEY *key)
{
    char path[CF_PATH];
    if (!cf_join(path, CF_SERVICES, service) || (subkey && !cf_join(path, path, subkey)))
        return ERROR_BUFFER_OVERFLOW;
    return (int)RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, key);
}

int cf_docs(char *out)
{
    /* Explorer keeps Personal in one of these two keys. */
#define EXPLORER "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\"
    HKEY key;
    DWORD n;
    char text[CF_PATH];

    if (RegOpenKeyExA(HKEY_CURRENT_USER, EXPLORER "User Shell Folders", 0, KEY_READ, &key)
        == ERROR_SUCCESS) {
        if (cf_reg_text(key, "Personal", text, sizeof(text))) {
            RegCloseKey(key);
            n = ExpandEnvironmentStringsA(text, out, CF_PATH);
            if (n && n <= CF_PATH && GetFileAttributesA(out) != 0xffffffffUL) return 1;
        } else {
            RegCloseKey(key);
        }
    }
    if (RegOpenKeyExA(HKEY_CURRENT_USER, EXPLORER "Shell Folders", 0, KEY_READ, &key)
        == ERROR_SUCCESS) {
        int ok = cf_reg_text(key, "Personal", out, CF_PATH);
        RegCloseKey(key);
        if (ok && out[0]) return 1;
    }
    return app.profile[0] && cf_join(out, app.profile, "My Documents") &&
           GetFileAttributesA(out) != 0xffffffffUL;
}

/* Windows 9x has no NT service control manager. Keep those entry points
 * out of its loader's import resolution. */
typedef SC_HANDLE (WINAPI *open_scm_fn)(LPCSTR, LPCSTR, DWORD);
typedef SC_HANDLE (WINAPI *open_service_fn)(SC_HANDLE, LPCSTR, DWORD);
typedef BOOL (WINAPI *query_service_fn)(SC_HANDLE, LPSERVICE_STATUS);
typedef BOOL (WINAPI *close_service_fn)(SC_HANDLE);

static open_service_fn open_service;
static query_service_fn query_service;
static close_service_fn close_service;

SC_HANDLE cf_open_scm(void)
{
    HMODULE dll = GetModuleHandleA("ADVAPI32.DLL");
    open_scm_fn open;
    if (app.vxd || !dll) return NULL;
    open = (open_scm_fn)GetProcAddress(dll, "OpenSCManagerA");
    open_service = (open_service_fn)GetProcAddress(dll, "OpenServiceA");
    query_service = (query_service_fn)GetProcAddress(dll, "QueryServiceStatus");
    close_service = (close_service_fn)GetProcAddress(dll, "CloseServiceHandle");
    if (!open || !open_service || !query_service || !close_service) return NULL;
    return open(NULL, NULL, SC_MANAGER_CONNECT);
}

int cf_service_status(SC_HANDLE manager, const char *service, DWORD *state)
{
    SERVICE_STATUS status;
    SC_HANDLE handle;
    int ok;
    if (!manager) return 0;
    handle = open_service(manager, service, SERVICE_QUERY_STATUS);
    if (!handle) return 0;
    ok = query_service(handle, &status);
    close_service(handle);
    if (ok) *state = status.dwCurrentState;
    return ok;
}

void cf_close_scm(SC_HANDLE manager)
{
    if (manager) close_service(manager);
}

int cf_ioctl(DWORD code, const DWORD *value, void *out, DWORD size, DWORD *got)
{
    *got = 0;
    return app.device != INVALID_HANDLE_VALUE &&
           DeviceIoControl(app.device, code, (void *)value, value ? sizeof(*value) : 0,
                           out, size, got, NULL);
}

int cf_level(DWORD *level)
{
    BYTE header[RDCH_LG_SIZE];
    DWORD got;
    HKEY key;

    if (app.vxd) {
        if ((app.caps & RDCHCAP_GET_LOG) &&
            cf_ioctl(RDCHCTL_GET_LOG, NULL, header, sizeof(header), &got) &&
            got == sizeof(header) && rdch_get32(header) == RDCH_LG_MAGIC_RHLG &&
            rdch_get32(header + RDCH_LG_VERSION) == RDCH_DIAG_VERSION) {
            *level = rdch_get32(header + RDCH_LG_LEVEL);
            return *level <= RDCH_LEVEL_MAX;
        }
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, CF_MACHINE_KEY, 0, KEY_READ, &key)
            == ERROR_SUCCESS) {
            LONG result = cf_dword(key, "DebugLevel", level);
            RegCloseKey(key);
            return result == ERROR_SUCCESS && *level <= RDCH_LEVEL_MAX;
        }
    }
    return 0;
}

int cf_set_level(DWORD level)
{
    DWORD got;
    return level <= RDCH_LEVEL_MAX && app.vxd && (app.caps & RDCHCAP_SET_LEVEL) &&
           cf_ioctl(RDCHCTL_SET_LEVEL, &level, NULL, 0, &got);
}

int cf_file_write(void *context, const void *data, unsigned n)
{
    HANDLE file = (HANDLE)context;
    const char *p = data;
    DWORD wrote;

    while (n) {
        if (!WriteFile(file, p, n, &wrote, NULL) || !wrote) return 0;
        p += wrote;
        n -= wrote;
    }
    return 1;
}

int cf_file_flush(void *ctx)
{
    return FlushFileBuffers((HANDLE)ctx) != 0;
}

int cf_finish(HANDLE file, int result)
{
    if (result != CF_FAILED && !FlushFileBuffers(file)) result = CF_FAILED;
    if (!CloseHandle(file)) result = CF_FAILED;
    return result;
}

HANDLE cf_output_file(const char *name, DWORD creation)
{
    return CreateFileA(name, GENERIC_WRITE, FILE_SHARE_READ, NULL, creation,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

struct cf_box {
    unsigned used;
    char text[32768];
};

int cf_message(void *ctx, const void *text, unsigned n)
{
    struct cf_box *box = ctx;
    if (n >= sizeof(box->text) - box->used) return 0;
    CopyMemory(box->text + box->used, text, n);
    box->used += n;
    box->text[box->used] = 0;
    return 1;
}

int cf_one_output(const char *path, int (*render)(struct cf_output *))
{
    struct cf_output o;
    struct cf_box *box = NULL;
    HANDLE file = INVALID_HANDLE_VALUE, std = GetStdHandle(STD_OUTPUT_HANDLE);
    char temp[CF_PATH];
    int valid = std != NULL && std != INVALID_HANDLE_VALUE;
    int result;

    o.failed = 0;
    o.write = cf_file_write;
    temp[0] = 0;
    if (path) {
        if (!cf_save_beside(path, temp)) return CF_FAILED;
        file = cf_output_file(temp[0] ? temp : path, CREATE_ALWAYS);
        if (file == INVALID_HANDLE_VALUE) return cf_save_place(temp, path, CF_FAILED);
        o.context = file;
    } else if (cf_redirected(valid, valid ? GetFileType(std) : 0)) {
        o.context = std;
    } else {
        box = GlobalAlloc(GPTR, sizeof(*box));
        if (!box) return CF_FAILED;
        o.write = cf_message;
        o.context = box;
    }
    result = render(&o) ? CF_DONE : CF_INCOMPLETE;
    if (o.failed) result = CF_FAILED;
    if (file != INVALID_HANDLE_VALUE) result = cf_save_place(temp, path, cf_finish(file, result));
    if (box) {
        if (o.failed) lstrcpyA(box->text, "The output is too large for a message. Specify an output file.");
        if (!MessageBoxA(NULL, box->text, CF_TITLE, MB_OK)) result = CF_FAILED;
        GlobalFree(box);
    }
    return result;
}

static int print_usage(struct cf_output *o)
{
    cf_text(o, usage);
    cf_text(o, "\r\n");
    return !o->failed;
}

/* Parse only the two argument slots this program accepts. A quoted path
 * can contain spaces, including a final backslash before its closing quote. */
static int argument(const char **line, char *arg, unsigned capacity)
{
    const char *p = *line;
    unsigned used = 0, width;
    int quoted = 0;
    while (*p == ' ' || *p == '\t') ++p;
    if (!*p) return 0;
    while (*p) {
        if (*p == '"') {
            quoted = !quoted;
            ++p;
        } else if (!quoted && (*p == ' ' || *p == '\t')) {
            break;
        } else {
            width = (unsigned)(cf_path_next(p) - p);
            if (width >= capacity - used) return -1;
            while (width--) arg[used++] = *p++;
        }
    }
    *line = p;
    arg[used] = 0;
    return !quoted && used ? 1 : -1;
}

static int quicksave_command(char *path)
{
    int result = cf_quicksave(path);
    HANDLE std = GetStdHandle(STD_OUTPUT_HANDLE);
    int valid = std != NULL && std != INVALID_HANDLE_VALUE;

    if ((result == CF_DONE || result == CF_INCOMPLETE) && path[0] &&
        cf_redirected(valid, valid ? GetFileType(std) : 0) &&
        cf_file_write(std, path, lstrlenA(path)))
        cf_file_write(std, "\r\n", 2);
    return result;
}

static int command(const char *line)
{
    char option[32], path[CF_PATH], extra[2];
    int n, arg;
    unsigned kind;

    n = cal_command_line(line, NULL);
    if (n >= 0) return n;
    n = argument(&line, option, sizeof(option));
    if (!n) return cf_window(0xff);
    arg = argument(&line, path, sizeof(path));
    if (n < 0 || arg < 0 || (arg && argument(&line, extra, sizeof(extra)))) {
        cf_one_output(NULL, print_usage);
        return CF_REFUSED;
    }
    if (lstrcmpiA(option, "/DIAGNOSTICS") == 0 && !arg) return cf_window(0);    /* UA_REPORT */
    /* The page started again with administrator rights. */
    if (lstrcmpiA(option, "/padsettings") == 0)
        return cf_window_page(arg ? path : "");
    /* An argument after a type switch falls through to the usage. */
    kind = cf_type_switch(option);
    if (kind && !arg) return cf_window_select(kind);
    if (lstrcmpiA(option, "/report") == 0 && arg)
        return cf_save_report(path, "Command line", CREATE_ALWAYS);
    if (lstrcmpiA(option, "/snapshot") == 0) return cf_snapshots(arg ? path : NULL, NULL, 0);
    if (lstrcmpiA(option, "/quicksave") == 0 && !arg) return quicksave_command(path);
    if (lstrcmpiA(option, "/log") == 0) return cf_one_output(arg ? path : NULL, cf_read_log);
    if (lstrcmpiA(option, "/settings") == 0) return cf_one_output(arg ? path : NULL, cf_read_settings);
    if (lstrcmpiA(option, "/?") == 0 && !arg) return cf_one_output(NULL, print_usage);
    cf_one_output(NULL, print_usage);
    return CF_REFUSED;
}

static void start_device(void)
{
    BYTE version[12];
    DWORD got;

    app.device = INVALID_HANDLE_VALUE;
    if (!app.vxd) return;
    app.device = CreateFileA("\\\\.\\RDCHID", 0, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (app.device != INVALID_HANDLE_VALUE) {
        if (!cf_ioctl(RDCHCTL_GET_VERSION, NULL, version, sizeof(version), &got) ||
            !cf_version(version, got, &app.version, &app.caps)) app.caps = 0;
    }
}

static void start_paths(void)
{
    DWORD n;
    n = GetModuleFileNameA(NULL, app.program, sizeof(app.program));
    if (n && n < sizeof(app.program)) cf_parent(app.program);
    else app.program[0] = 0;
    if (GetWindowsDirectoryA(app.windows, sizeof(app.windows)) >= sizeof(app.windows))
        app.windows[0] = 0;
    if (GetSystemDirectoryA(app.system, sizeof(app.system)) >= sizeof(app.system))
        app.system[0] = 0;
    if (GetEnvironmentVariableA("USERPROFILE", app.profile, sizeof(app.profile)) >=
        sizeof(app.profile)) app.profile[0] = 0;
    if (GetEnvironmentVariableA("USERDOMAIN", app.domain, sizeof(app.domain)) >=
        sizeof(app.domain)) app.domain[0] = 0;
    n = sizeof(app.user);
    if (!GetUserNameA(app.user, &n)) app.user[0] = 0;
    n = sizeof(app.computer);
    if (!GetComputerNameA(app.computer, &n)) app.computer[0] = 0;
    app.privacy.profile = app.profile;
    app.privacy.user = app.user;
    app.privacy.computer = app.computer;
    app.privacy.domain = app.domain;
    app.privacy.windows = app.windows;
    app.privacy.system = app.system;
    app.privacy.program = app.program;
}

#ifdef CAL_NT31
void cf_nt31_copy(char *out, const char *text, unsigned size)
{
    const char *next;
    unsigned width;
    if (!size) return;
    while (*text) {
        next = cf_path_next(text);
        width = (unsigned)(next - text);
        if (width >= size) break;
        size -= width;
        while (text != next) *out++ = *text++;
    }
    *out = 0;
}

static void legacy_version(void)
{
    DWORD packed = GetVersion();
    app.os.dwMajorVersion = LOBYTE(LOWORD(packed));
    app.os.dwMinorVersion = HIBYTE(LOWORD(packed));
    app.os.dwBuildNumber = HIWORD(packed) & 0x7fffU;
    app.os.dwPlatformId = packed & 0x80000000UL ?
                          VER_PLATFORM_WIN32_WINDOWS : VER_PLATFORM_WIN32_NT;
}
#endif

void cf_start(void);
#ifdef __WATCOMC__
#pragma aux cf_start "_cf_start" aborts;
#ifndef CAL_NT31
#ifndef CF_STACK_RESERVE
#error Define the linked stack reserve for the 9x client
#endif
#define CF_STACK_TOUCH 2048U
#define CF_STACK_DEPTH 112U
#define CF_STACK_OVERHEAD 64U
#define CF_STACK_MARGIN 16384U

#if CF_STACK_DEPTH * (CF_STACK_TOUCH + CF_STACK_OVERHEAD) + CF_STACK_MARGIN > CF_STACK_RESERVE
#error Stack pre-commit exceeds the linked stack reserve
#endif

/* A call crosses at most one guard page. Keep a volatile access after
   the recursive call so every frame remains live until the deepest touch.
   Budget for the saved registers, argument and return address per call,
   plus the loader and entry frames. */
static void commit_stack(unsigned depth);
/* Keep the compiler from inlining the entry call or collapsing recursion. */
static void (*volatile stack_commit_step)(unsigned) = commit_stack;

static void commit_stack(unsigned depth)
{
    volatile BYTE page[CF_STACK_TOUCH];
    unsigned i;
    for (i = 0; i < sizeof page; ++i) page[i] = 0;
    if (depth > 1) stack_commit_step(depth - 1);
    page[0] = (BYTE)depth;
}
#endif
#endif
void cf_start(void)
{
    const char *line = GetCommandLineA();
    char executable[CF_PATH];
    int result;
    app.instance = GetModuleHandleA(NULL);
    app.os.dwOSVersionInfoSize = sizeof(app.os);
#ifdef CAL_NT31
    legacy_version();
#else
    if (!GetVersionExA(&app.os)) ExitProcess(CF_FAILED);
#endif
    app.vxd = app.os.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS;
#if defined(__WATCOMC__) && !defined(CAL_NT31)
    if (app.vxd) stack_commit_step(CF_STACK_DEPTH);
#endif
    start_paths();
    start_device();
    if (argument(&line, executable, sizeof(executable)) != 1) ExitProcess(CF_REFUSED);
    result = command(line);
    if (app.device != INVALID_HANDLE_VALUE) CloseHandle(app.device);
    ExitProcess(result);
}
