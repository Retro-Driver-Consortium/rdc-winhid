/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Guest staging and read-back adapted from i2c-readings/imouse.c. */
#include <windows.h>
#include <shlobj.h>
#include <conio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const enumerators[] = { "ROOT", "ACPI", "BIOS", "ISAPNP" };
static const char *const mouse_ids[] = {
    "*PNP0F13", "*PNP0F03", "*PNP0F0B", "*PNP0F0E",
    "*PNP0F12", "*PNP0F19", "*PNP0F1C"
};
static const char loader[] = "RDCHID.VXD";
static const char description[] = "PS/2 Pointing Device (RDC)";
static const char switches[] = "/NOPS2 /NOKBC /NOSMB /NOTP";
static const char service[] = "System\\CurrentControlSet\\Services\\VxD\\RDCHID";
static const char settings[] = "Software\\RDC\\WinHid";
static const char computer[] = "RDC-RIG-PC";
static const char username[] = "RdcRigUser";

static int read_string(HKEY key, const char *name, char *value, DWORD size)
{
    DWORD type, length = size;
    return RegQueryValueExA(key, name, NULL, &type, (BYTE *)value, &length) == ERROR_SUCCESS &&
           type == REG_SZ && length && length <= size && value[length - 1] == '\0';
}

static int make_key(const char *path, HKEY *key)
{
    return RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, 0,
                          KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, key, NULL) == ERROR_SUCCESS;
}

static int set_string(HKEY key, const char *name, const char *value)
{
    return RegSetValueExA(key, name, 0, REG_SZ, (const BYTE *)value,
                          (DWORD)strlen(value) + 1) == ERROR_SUCCESS;
}

static int seed_settings(const char *name, const char *value)
{
    HKEY key;
    int ok;

    if (!make_key(settings, &key)) return 0;
    ok = set_string(key, name, value) && set_string(key, "SerialTouch", "");
    RegCloseKey(key);
    return ok;
}

static int string_is(HKEY key, const char *name, const char *expected)
{
    char value[256];
    int ok = read_string(key, name, value, sizeof(value));
    printf("%s=%s\n", name, ok ? value : "<missing>");
    return ok && !_stricmp(value, expected);
}

static int binary_value(HKEY key, const char *name, DWORD expected, DWORD size, int write)
{
    DWORD value = 0, type = 0, length = size;
    int ok;

    if (write && RegSetValueExA(key, name, 0, REG_BINARY, (const BYTE *)&expected, size)
        != ERROR_SUCCESS) return 0;
    ok = RegQueryValueExA(key, name, NULL, &type, (BYTE *)&value, &length) == ERROR_SUCCESS;
    printf("%s=%lu (%lu bytes, type %lu)\n", name, value, length, type);
    return ok && type == REG_BINARY && length == size && value == expected;
}

static int open_mouse(HKEY *key, REGSAM access)
{
    HKEY parent, instance;
    char path[128], child[64], driver[32];
    DWORD index, length;
    unsigned bus, id;

    for (bus = 0; bus < sizeof(enumerators) / sizeof(enumerators[0]); ++bus) {
        for (id = 0; id < sizeof(mouse_ids) / sizeof(mouse_ids[0]); ++id) {
            sprintf(path, "Enum\\%s\\%s", enumerators[bus], mouse_ids[id]);
            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_ENUMERATE_SUB_KEYS, &parent)
                != ERROR_SUCCESS) continue;
            for (index = 0; ; ++index) {
                length = sizeof(child);
                if (RegEnumKeyExA(parent, index, child, &length, NULL, NULL, NULL, NULL)
                    != ERROR_SUCCESS) break;
                if (RegOpenKeyExA(parent, child, 0, KEY_QUERY_VALUE, &instance)
                    != ERROR_SUCCESS) continue;
                if (!read_string(instance, "Driver", driver, sizeof(driver))) {
                    RegCloseKey(instance);
                    continue;
                }
                RegCloseKey(instance);
                if (strlen(driver) != 10 || _strnicmp(driver, "Mouse\\", 6) ||
                    strspn(driver + 6, "0123456789") != 4) continue;
                printf("%s\\%s Driver=%s\n", path, child, driver);
                sprintf(path, "System\\CurrentControlSet\\Services\\Class\\%s", driver);
                RegCloseKey(parent);
                return RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, access, key) == ERROR_SUCCESS;
            }
            RegCloseKey(parent);
        }
    }
    puts("No PS/2 mouse software key");
    return 0;
}

static int profile(const char *ini, const char *section, const char *name,
                   const char *expected, int write)
{
    char value[256];
    if (write && !WritePrivateProfileStringA(section, name, expected, ini)) return 0;
    GetPrivateProfileStringA(section, name, "<missing>", value, sizeof(value), ini);
    printf("SYSTEM.INI [%s] %s=%s\n", section, name, value);
    return !_stricmp(value, expected);
}

static int wheel_startup(char *ini, int write)
{
    char wheel[MAX_PATH], programs[1024], copy[1024], *token;
    UINT size = GetSystemDirectoryA(wheel, sizeof(wheel));
    DWORD used;
    int present = 0;

    if (!size || size + sizeof("\\RDCWHL.EXE") > sizeof(wheel)) return 0;
    strcat(wheel, "\\RDCWHL.EXE");
    strcpy(strrchr(ini, '\\') + 1, "WIN.INI");
    used = GetPrivateProfileStringA("windows", "load", "", programs, sizeof(programs), ini);
    if (used == sizeof(programs) - 1) return 0;
    strcpy(copy, programs);
    for (token = strtok(copy, " ,\t"); token; token = strtok(NULL, " ,\t"))
        if (!_stricmp(token, wheel)) present = 1;
    if (present || !write) {
        printf("WIN.INI [windows] load: %s %s\n", wheel, present ? "present" : "missing");
        return present;
    }
    if (used + strlen(wheel) + 2 > sizeof(programs)) return 0;
    if (used) strcat(programs, " ");
    strcat(programs, wheel);
    return profile(ini, "windows", "load", programs, 1);
}

static int plat_devices(const char *ini, int write)
{
    static char section[16384];
    static const char *const devices[] = { "device=win4g.vxd", "device=plat.vxd" };
    char *entry;
    unsigned i;
    DWORD used = GetPrivateProfileSectionA("386Enh", section, sizeof(section), ini);
    int present;

    if (used >= sizeof(section) - 2) return 0;
    for (i = 0; i < 2; ++i) {
        present = 0;
        for (entry = section; *entry; entry += strlen(entry) + 1)
            if (!_stricmp(entry, devices[i])) present = 1;
        if (!present && write && strlen(devices[i]) + 2 <= sizeof(section) - (entry - section)) {
            strcpy(entry, devices[i]);
            entry[strlen(entry) + 1] = '\0';
            continue;
        }
        printf("SYSTEM.INI [386Enh] %s %s\n", devices[i], present ? "present" : "missing");
        if (!present) return 0;
    }
    if (write)
        return WritePrivateProfileSectionA("386Enh", section, ini) && plat_devices(ini, 0);
    return 1;
}

static int configure(const char *mode, DWORD level, DWORD poll, int coex)
{
    char ini[MAX_PATH];
    UINT length;
    HKEY key;
    int stage = !strcmp(mode, "stage"), write = strcmp(mode, "status") != 0;
    int ok;

    length = GetWindowsDirectoryA(ini, sizeof(ini));
    if (!length || length + sizeof("\\SYSTEM.INI") > sizeof(ini)) return 0;
    strcat(ini, "\\SYSTEM.INI");
    if (write ? !make_key(settings, &key) :
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, settings, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    ok = (!write || set_string(key, "Options", "")) && string_is(key, "Options", "");
    ok = binary_value(key, "DebugLevel", level, 4, write) && ok;
    ok = binary_value(key, "Ps2Poll", poll, 4, write) && ok;
    if (write && RegFlushKey(key) != ERROR_SUCCESS) ok = 0;
    RegCloseKey(key);
    if (coex) {
        ok = plat_devices(ini, stage) && ok;
        ok = profile(ini, "PLATDRV", "Options", coex == 2 ? switches : "", write) && ok;
    }
    if (!stage && write) return ok;
    if (stage ? !make_key(service, &key) :
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, service, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    ok = (!stage || set_string(key, "StaticVxD", loader)) && string_is(key, "StaticVxD", loader) && ok;
    ok = binary_value(key, "Start", 0, 1, stage) && ok;
    RegCloseKey(key);
    if (!open_mouse(&key, KEY_QUERY_VALUE | (stage ? KEY_SET_VALUE : 0))) return 0;
    if (stage) ok = set_string(key, "DevLoader", loader) && set_string(key, "DriverDesc", description) && ok;
    ok = string_is(key, "DevLoader", loader) && string_is(key, "DriverDesc", description) && ok;
    RegCloseKey(key);
    ok = profile(ini, "boot", "mouse.drv", "rdcmou.drv", stage) && ok;
    ok = profile(ini, "boot.description", "mouse.drv", description, stage) && ok;
    ok = profile(ini, "386Enh", "mouse", "*vmd", stage) && ok;
    WritePrivateProfileStringA(NULL, NULL, NULL, ini);
    return wheel_startup(ini, stage) && ok;
}

static int send_file(const char *path, const char *group, const char *name, DWORD size)
{
    unsigned char data[32];
    FILE *file = fopen(path, "rb");
    size_t n, i;
    DWORD sent = 0;

    if (!file) return 0;
    printf("E0 FILE-BEGIN %s %s %lu\n", group, name, size);
    while ((n = fread(data, 1, sizeof(data), file)) != 0) {
        for (i = 0; i < n; ++i) printf("%02x", (unsigned)data[i]);
        putchar('\n');
        sent += (DWORD)n;
    }
    if (ferror(file) || sent != size) {
        fclose(file);
        return 0;
    }
    fclose(file);
    printf("E0 FILE-END %s %s\n", group, name);
    return !ferror(stdout);
}

static int send_directory(const char *root, const char *group, const char *relative, unsigned depth)
{
    WIN32_FIND_DATAA item;
    char search[MAX_PATH], path[MAX_PATH], name[MAX_PATH];
    HANDLE find;
    char *p;
    int ok = 1;

    if (depth > 2 || strlen(root) + strlen(relative) + 4 >= MAX_PATH) return 0;
    sprintf(search, "%s/%s*", root, relative);
    for (p = search; *p; ++p) if (*p == '/') *p = '\\';
    find = FindFirstFileA(search, &item);
    if (find == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    do {
        if (!strcmp(item.cFileName, ".") || !strcmp(item.cFileName, "..")) continue;
        if (strlen(root) + strlen(relative) + strlen(item.cFileName) + 3 >= MAX_PATH) {
            ok = 0;
            break;
        }
        sprintf(name, "%s%s", relative, item.cFileName);
        sprintf(path, "%s/%s", root, name);
        for (p = path; *p; ++p) if (*p == '/') *p = '\\';
        if (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            strcat(name, "/");
            ok = send_directory(root, group, name, depth + 1);
        } else {
            ok = !item.nFileSizeHigh && send_file(path, group, name, item.nFileSizeLow);
        }
    } while (ok && FindNextFileA(find, &item));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = 0;
    FindClose(find);
    return ok;
}

static int move_quick(void)
{
    DWORD error;

    /* Use the same directory rename on COMMAND.COM and CMD.EXE. A refused
       switch leaves no directory, so the window reading can still run. */
    if (MoveFileA("C:\\RDCRIG\\Reports", "C:\\RDCRIG\\CLIQUICK")) return 1;
    error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        printf("E0 LOG-MISSING quick Reports\n");
        return 1;
    }
    printf("E0 ERROR quick\n");
    return 0;
}

static const char snapshot_dir[] = "ZRDCSNAP";

static int desktop_snapshot_path(char *path)
{
    LPITEMIDLIST id;
    IMalloc *allocator;
    int ok = 0;

    if (SHGetMalloc(&allocator) != S_OK) return 0;
    if (SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOPDIRECTORY, &id) == S_OK) {
        ok = SHGetPathFromIDListA(id, path);
        allocator->lpVtbl->Free(allocator, id);
    }
    allocator->lpVtbl->Release(allocator);
    if (!ok || strlen(path) + sizeof(snapshot_dir) + 1 > MAX_PATH) return 0;
    strcat(path, "\\");
    strcat(path, snapshot_dir);
    return 1;
}

static BOOL CALLBACK window_notice(HWND child, LPARAM parameter)
{
    const char **state = (const char **)parameter;
    char name[16], text[MAX_PATH + 100];
    DWORD_PTR copied;

    if (!GetClassNameA(child, name, sizeof(name)) || strcmp(name, "Static")) return TRUE;
    if (!SendMessageTimeoutA(child, WM_GETTEXT, sizeof(text), (LPARAM)text,
                             SMTO_ABORTIFHUNG, 250, &copied) ||
        !copied || copied >= sizeof(text)) return TRUE;
    /* CF_UNAVAILABLE includes a line ending even in the MessageBox text. */
    while (copied && (text[copied - 1] == '\r' || text[copied - 1] == '\n')) --copied;
    text[copied] = 0;
    if (!strcmp(text, "Not read on this version of the driver."))
        *state = "snapshot-unavailable";
    else if (!strcmp(text, "Choose a folder for the snapshot."))
        *state = "folder";
    else if (!strncmp(text, "The files are saved in ", sizeof("The files are saved in ") - 1)) {
        if (strstr(text, "\\UIREPORT.TXT.")) *state = "report-saved";
        else if (strstr(text, "\\ZRDCSNAP.")) *state = "snapshot-saved";
        else if (strstr(text, "C:\\RDCRIG\\Reports\\")) *state = "quick-saved";
        else return TRUE;
    } else return TRUE;
    return FALSE;
}

static const char *window_state(DWORD process, int *reported)
{
    HWND active = GetForegroundWindow();
    DWORD owner = 0;
    char title[100], name[32];
    const char *state = "other";

    if (active) GetWindowThreadProcessId(active, &owner);
    if (owner != process) return "unfocused";
    if (!GetWindowTextA(active, title, sizeof(title)) ||
        !GetClassNameA(active, name, sizeof(name))) return state;
    if (!strcmp(name, "RdcHidControl")) {
        if (!*reported && !strpbrk(title, "\r\n")) {
            printf("E0 UI-WINDOW %d %d %s\n", IsWindowVisible(active) != 0,
                   GetForegroundWindow() == active, title);
            *reported = 1;
        }
        return "main";
    }
    if (!_stricmp(title, "Save As")) return "file";
    EnumChildWindows(active, window_notice, (LPARAM)&state);
    return state;
}

static int watch_window(void)
{
    STARTUPINFOA start;
    PROCESS_INFORMATION process;
    char path[MAX_PATH];
    const char *previous = "";
    DWORD until;
    int closed = 0, reported = 0;

    /* The old folder browser has only a tree. A unique desktop child can
       be selected by keyboard without guessing drive labels or tree order. */
    if (!desktop_snapshot_path(path) || !CreateDirectoryA(path, NULL)) return 0;
    printf("E0 UI-PATH %s\n", path);
    fflush(stdout);
    memset(&start, 0, sizeof(start));
    start.cb = sizeof(start);
    if (!CreateProcessA("C:\\RDCRIG\\RDCHCF32.EXE", NULL, NULL, NULL,
                        FALSE, 0, NULL, NULL, &start, &process)) return 0;
    CloseHandle(process.hThread);
    until = GetTickCount();
    while (GetTickCount() - until < 240000UL) {
        const char *state;
        if (WaitForSingleObject(process.hProcess, 150) == WAIT_OBJECT_0) {
            printf("E0 UI closed\n");
            closed = 1;
            break;
        }
        state = window_state(process.dwProcessId, &reported);
        if (strcmp(state, previous)) {
            printf("E0 UI %s\n", state);
            fflush(stdout);
            previous = state;
        }
    }
    CloseHandle(process.hProcess);
    return closed;
}

static int send_ui_snapshot(int nt)
{
    static const char *const patterns[] = { "*.R?", "*.S?", "*.SET" };
    WIN32_FIND_DATAA item;
    char folder[MAX_PATH], search[MAX_PATH];
    unsigned i;

    if (!desktop_snapshot_path(folder)) {
        printf("E0 LOG-MISSING ui-snap %s\n", snapshot_dir);
        return 0;
    }
    if (!nt && strlen(folder) + 7 <= sizeof(search)) {
        for (i = 0; i < sizeof(patterns) / sizeof(patterns[0]); ++i) {
            HANDLE find;
            sprintf(search, "%s\\%s", folder, patterns[i]);
            find = FindFirstFileA(search, &item);
            if (find == INVALID_HANDLE_VALUE)
                printf("E0 LOG-MISSING ui-snap %s\n", patterns[i]);
            else
                FindClose(find);
        }
    }
    if (GetFileAttributesA(folder) == 0xffffffffUL) {
        printf("E0 LOG-MISSING ui-snap %s\n", snapshot_dir);
        return 0;
    }
    printf("E0 FILES-BEGIN ui-snap\n");
    if (!send_directory(folder, "ui-snap", "", 0)) return 0;
    printf("E0 FILES-END ui-snap\n");
    return 1;
}

static int copy_snapshots(const char *source, const char *target)
{
    WIN32_FIND_DATAA item;
    char from[MAX_PATH], to[MAX_PATH];
    HANDLE find;
    size_t from_len = strlen(source), to_len = strlen(target);
    int ok = 1;

    if (from_len + 3 > sizeof(from) || !CreateDirectoryA(target, NULL)) return 0;
    sprintf(from, "%s\\*", source);
    find = FindFirstFileA(from, &item);
    if (find == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    do {
        size_t size;
        if (!strcmp(item.cFileName, ".") || !strcmp(item.cFileName, "..")) continue;
        size = strlen(item.cFileName) + 2;
        /* Snapshot sets are flat. Fail if the saved copy would omit anything. */
        if ((item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            from_len + size > sizeof(from) || to_len + size > sizeof(to)) {
            ok = 0;
            break;
        }
        sprintf(from, "%s\\%s", source, item.cFileName);
        sprintf(to, "%s\\%s", target, item.cFileName);
        ok = CopyFileA(from, to, TRUE) != 0;
    } while (ok && FindNextFileA(find, &item));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = 0;
    FindClose(find);
    return ok;
}

static int wait_snapshot_minute(void)
{
    SYSTEMTIME now;

    for (;;) {
        GetLocalTime(&now);
        if (now.wSecond < 15) return 1;
        Sleep((60UL - now.wSecond) * 1000 - now.wMilliseconds);
    }
}

typedef DWORD (WINAPI *rename_user_fn)(LPCWSTR, LPCWSTR, DWORD, LPBYTE, LPDWORD);

static int rename_account(void)
{
    char current[256], value[256];
    WCHAR old_name[256], new_name[32], *set_name = new_name;
    DWORD length = sizeof(current), result;
    HMODULE net;
    rename_user_fn rename_user;
    HKEY key;

    if (!GetUserNameA(current, &length)) return 0;
    if (!_stricmp(current, username)) return 1;
    if (!MultiByteToWideChar(CP_ACP, 0, current, -1, old_name, 256) ||
        !MultiByteToWideChar(CP_ACP, 0, username, -1, new_name, 32)) return 0;
    net = LoadLibraryA("NETAPI32.DLL");
    if (!net) return 0;
    rename_user = (rename_user_fn)GetProcAddress(net, "NetUserSetInfo");
    result = rename_user ? rename_user(NULL, old_name, 0, (BYTE *)&set_name, NULL) : ERROR_NOT_SUPPORTED;
    FreeLibrary(net);
    if (result != ERROR_SUCCESS) {
        printf("Account rename failed: %lu\n", result);
        return 0;
    }
    if (!make_key("Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", &key))
        return 0;
    if (read_string(key, "DefaultUserName", value, sizeof(value)) && !_stricmp(value, current))
        result = set_string(key, "DefaultUserName", username) ? ERROR_SUCCESS : ERROR_WRITE_FAULT;
    length = sizeof(current);
    if (GetComputerNameA(current, &length) &&
        read_string(key, "DefaultDomainName", value, sizeof(value)) && !_stricmp(value, current) &&
        !set_string(key, "DefaultDomainName", computer)) result = ERROR_WRITE_FAULT;
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

static int set_identity(int nt)
{
    HKEY key;
    int ok;

    if (nt) return rename_account() && SetComputerNameA(computer);
    ok = SetComputerNameA(computer);
    if (make_key("System\\CurrentControlSet\\Services\\VxD\\VNETSUP", &key)) {
        ok = set_string(key, "ComputerName", computer) || ok;
        RegCloseKey(key);
    }
    if (make_key("System\\CurrentControlSet\\Control\\ComputerName\\ComputerName", &key)) {
        ok = set_string(key, "ComputerName", computer) || ok;
        RegCloseKey(key);
    }
    if (make_key("Network\\Logon", &key)) {
        ok = set_string(key, "username", username) && ok;
        RegCloseKey(key);
    } else ok = 0;
    return ok;
}

static int read_identity(void)
{
    char value[256];
    DWORD size = sizeof(value);
    const char *env = getenv("USERNAME");
    int ok = GetComputerNameA(value, &size);

    printf("Computer=%s\n", ok ? value : "<missing>");
    size = sizeof(value);
    printf("User=%s\n", GetUserNameA(value, &size) ? value : "<missing>");
    if (env) printf("EnvironmentUser=%s\n", env);
    return ok;
}

static int privacy_fixture(const char *path)
{
    char machine[256], user[256];
    DWORD size = sizeof(machine);
    FILE *file;
    int ok;

    if (!GetComputerNameA(machine, &size)) return 0;
    size = sizeof(user);
    if (!GetUserNameA(user, &size)) return 0;
    file = fopen(path, "wt");
    if (!file) return 0;
    ok = fprintf(file, "RdcRigPrivacy %s %s\n", machine, user) > 0;
    return fclose(file) == 0 && ok;
}

/* The older headers omit the X-button messages. */
#ifndef WM_XBUTTONDOWN
#define WM_XBUTTONDOWN   0x020b
#define WM_XBUTTONUP     0x020c
#define WM_XBUTTONDBLCLK 0x020d
#endif

#define PROBE_TIMEOUT 90000UL
#define PROBE_SETTLE 4000UL
#define PROBE_DRAIN 2000UL /* Keep recording beyond the judge's 1500 ms tail. */

static const char probe_ready[] = "C:\\E0\\PROBE.RDY";
static const char probe_began[] = "C:\\E0\\PROBE.BEG";
static const char probe_done[] = "C:\\E0\\PROBE.END";
static FILE *probe_log;
static DWORD probe_start, probe_end;
static int probe_active, probe_is_ready, probe_has_begun, probe_has_ended, probe_ok;
static POINT probe_pointer;

static int probe_mark(const char *path)
{
    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    return file != INVALID_HANDLE_VALUE && CloseHandle(file);
}

static int probe_wait(const char *path)
{
    DWORD start = GetTickCount();
    do {
        if (GetFileAttributesA(path) != 0xffffffffUL) return 1;
        Sleep(100);
    } while (GetTickCount() - start < PROBE_TIMEOUT);
    return 0;
}

static LRESULT CALLBACK probe_window(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    DWORD ms = GetTickCount() - probe_start;
    const char *event;
    int x = (short)LOWORD(lparam), y = (short)HIWORD(lparam);

    if (message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    if (!probe_active) return DefWindowProcA(window, message, wparam, lparam);

    switch (message) {
    case WM_TIMER:
        if (probe_has_ended && ms - probe_end >= PROBE_DRAIN) {
            probe_ok = 1;
            DestroyWindow(window);
        } else if (ms >= PROBE_TIMEOUT) {
            DestroyWindow(window);
        } else if (!probe_is_ready && ms >= PROBE_SETTLE) {
            probe_is_ready = probe_mark(probe_ready);
            if (!probe_is_ready) DestroyWindow(window);
        }
        return 0;
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        if (wparam == VK_F7 || wparam == VK_F8) {
            if (message == WM_KEYDOWN && probe_is_ready) {
                if (wparam == VK_F7 && !probe_has_begun) {
                    probe_has_begun = 1;
                    if (fprintf(probe_log, "inject-begin %lu\n", ms) < 0 ||
                        fflush(probe_log) || !probe_mark(probe_began)) DestroyWindow(window);
                } else if (wparam == VK_F8 && probe_has_begun && !probe_has_ended) {
                    probe_has_ended = 1;
                    probe_end = ms;
                    fprintf(probe_log, "inject-end %lu\n", ms);
                }
            }
            return 0;
        }
        fprintf(probe_log, "%lu %s %u\n", ms,
                message == WM_KEYDOWN || message == WM_SYSKEYDOWN ? "WM_KEYDOWN" : "WM_KEYUP",
                (unsigned)wparam);
        return 0;
    case WM_VSCROLL:
        fprintf(probe_log, "%lu WM_VSCROLL %u\n", ms, (unsigned)LOWORD(wparam));
        return 0;
    case 0x020a: /* WM_MOUSEWHEEL on headers and guests from before wheel support. */
        fprintf(probe_log, "%lu WM_MOUSEWHEEL %d %u\n", ms,
                (short)HIWORD(wparam), (unsigned)LOWORD(wparam));
        return 0;
    case WM_MOUSEMOVE:
        /* Showing the window can queue a move at the existing cursor position. */
        if (x == probe_pointer.x && y == probe_pointer.y) return 0;
        probe_pointer.x = x;
        probe_pointer.y = y;
        event = "WM_MOUSEMOVE";
        break;
    case WM_LBUTTONDOWN: event = "WM_LBUTTONDOWN"; break;
    case WM_LBUTTONUP: event = "WM_LBUTTONUP"; break;
    case WM_LBUTTONDBLCLK: event = "WM_LBUTTONDBLCLK"; break;
    case WM_RBUTTONDOWN: event = "WM_RBUTTONDOWN"; break;
    case WM_RBUTTONUP: event = "WM_RBUTTONUP"; break;
    case WM_RBUTTONDBLCLK: event = "WM_RBUTTONDBLCLK"; break;
    case WM_MBUTTONDOWN: event = "WM_MBUTTONDOWN"; break;
    case WM_MBUTTONUP: event = "WM_MBUTTONUP"; break;
    case WM_MBUTTONDBLCLK: event = "WM_MBUTTONDBLCLK"; break;
    case WM_XBUTTONDOWN: event = "WM_XBUTTONDOWN"; break;
    case WM_XBUTTONUP: event = "WM_XBUTTONUP"; break;
    case WM_XBUTTONDBLCLK: event = "WM_XBUTTONDBLCLK"; break;
    default:
        return DefWindowProcA(window, message, wparam, lparam);
    }

    fprintf(probe_log, "%lu %s %d %d\n", ms, event, x, y);
    return message >= WM_XBUTTONDOWN && message <= WM_XBUTTONDBLCLK;
}

static int input_probe(const char *file, int legacy)
{
    WNDCLASSA cls;
    HWND window;
    MSG msg;
    BOOL result;

    probe_log = fopen(file, "wt");
    if (!probe_log) return 0;
    memset(&cls, 0, sizeof(cls));
    cls.style = CS_DBLCLKS;
    cls.lpfnWndProc = probe_window;
    cls.hInstance = GetModuleHandleA(NULL);
    cls.hCursor = LoadCursor(NULL, IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.lpszClassName = "RdcRigProbe";
    if (RegisterClassA(&cls)) {
        SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2);
        window = CreateWindowExA(legacy ? 0 : WS_EX_TOPMOST, cls.lpszClassName,
                                 "RDC rig input probe",
                                 legacy ? WS_OVERLAPPEDWINDOW | WS_VSCROLL : WS_POPUP,
                                 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                                 NULL, NULL, cls.hInstance, NULL);
        if (window) {
            ShowWindow(window, legacy ? SW_SHOWMAXIMIZED : SW_SHOW);
            SetForegroundWindow(window);
            SetFocus(window);
            if (GetCursorPos(&probe_pointer) && ScreenToClient(window, &probe_pointer) &&
                SetTimer(window, 1, 100, NULL)) {
                probe_start = GetTickCount();
                probe_active = 1;
                while ((result = GetMessageA(&msg, NULL, 0, 0)) > 0) DispatchMessageA(&msg);
                if (result == -1) DestroyWindow(window);
                probe_ok = result == 0 && probe_ok &&
                           fprintf(probe_log, "end %lu\n", GetTickCount() - probe_start) > 0 &&
                           !ferror(probe_log);
            } else {
                DestroyWindow(window);
            }
        }
    }
    return fclose(probe_log) == 0 && probe_ok && probe_mark(probe_done);
}

static DWORD run_command(void)
{
    static const char space[] = " \t";
    const char *line = GetCommandLineA();
    char *command;
    STARTUPINFOA startup = {0};
    PROCESS_INFORMATION child;
    DWORD result = 255;
    DWORD waited;

    /* Keep the child's arguments quoted as they were passed to the helper. */
    if (*line == '"')
        line += strcspn(line + 1, "\"") + 2;
    else
        line += strcspn(line, space);
    line += strspn(line, space);
    line += strcspn(line, space);
    line += strspn(line, space);
    command = LocalAlloc(LMEM_FIXED, lstrlenA(line) + 1);
    if (!command)
        return result;
    lstrcpyA(command, line);
    startup.cb = sizeof(startup);
    if (CreateProcessA(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &child)) {
        CloseHandle(child.hThread);
        waited = WaitForSingleObject(child.hProcess, 120000);
        if (waited == WAIT_OBJECT_0) {
            if (!GetExitCodeProcess(child.hProcess, &result))
                result = 255;
        } else if (waited == WAIT_TIMEOUT) {
            TerminateProcess(child.hProcess, result);
        }
        CloseHandle(child.hProcess);
    }
    LocalFree(command);
    return result;
}

/* ---- the Setup legs (tests/guests/setup9x-readings) ---- */

/* One word on two files: same, differs or absent (the first is not
   there). */
static int compare_files(const char *a, const char *b)
{
    FILE *x = fopen(a, "rb"), *y = fopen(b, "rb");
    int c, d, same = y != NULL;

    if (!x) {
        printf("absent\n");
        if (y) fclose(y);
        return 1;
    }
    while (same) {
        c = getc(x);
        d = getc(y);
        if (c != d) same = 0;
        else if (c == EOF) break;
    }
    printf(same ? "same\n" : "differs\n");
    fclose(x);
    if (y) fclose(y);
    return 1;
}

/* 1 when the file at path can be read and holds text. */
static int file_holds(const char *path, const char *text)
{
    static char data[4096];
    DWORD got = 0;
    unsigned i, n = strlen(text);
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);

    if (f == INVALID_HANDLE_VALUE) return 0;
    if (!ReadFile(f, data, sizeof(data), &got, 0)) got = 0;
    CloseHandle(f);
    for (i = 0; i + n <= got; i++)
        if (!memcmp(data + i, text, n)) return 1;
    return 0;
}

/* Waits for path to be there and, with gone, to have gone again; then the
   power goes: QEMU's isa-debug-exit ends the emulator at that
   instruction, with what the guest has written so far on its disk.
   Windows 95, 98 and Me let a program write a port nobody owns. Returns
   when nothing of this happened in ten minutes. */
static int cut_at(const char *path, const char *when, unsigned after)
{
    DWORD start = GetTickCount();
    int gone = !strcmp(when, "gone"), text = !gone && strcmp(when, "there"), seen = 0;

    while (GetTickCount() - start < 600000UL) {
        int there = text ? file_holds(path, when) : GetFileAttributesA(path) != 0xffffffffUL;
        if (there) seen = 1;
        if (seen && (!gone || !there)) {
            if (after) Sleep(after);
            outp(0x501, 0x10);
            return 0;
        }
        Sleep(0);
    }
    return 0;
}

/* A restart once the batch that started this has ended: Windows 95 and 98
   wait for a console still running, this program's own among them. */
static int restart_windows(void)
{
    FreeConsole();
    Sleep(5000);
    return ExitWindowsEx(EWX_REBOOT | EWX_FORCE, 0) != 0;
}

static BOOL CALLBACK box_static(HWND child, LPARAM parameter)
{
    char name[16], text[256];
    DWORD_PTR copied;

    if (GetClassNameA(child, name, sizeof(name)) && !strcmp(name, "Static") &&
        SendMessageTimeoutA(child, WM_GETTEXT, sizeof(text), (LPARAM)text,
                            SMTO_ABORTIFHUNG, 250, &copied) &&
        copied && copied < sizeof(text))
        lstrcpynA((char *)parameter, text, 256);
    return TRUE;
}

static BOOL CALLBACK box_window(HWND window, LPARAM parameter)
{
    char name[16], title[64];

    if (GetClassNameA(window, name, sizeof(name)) && !strcmp(name, "#32770") &&
        GetWindowTextA(window, title, sizeof(title)) &&
        !strncmp(title, "RDC WinHID Calibration", sizeof("RDC WinHID Calibration") - 1))
        EnumChildWindows(window, box_static, parameter);
    return TRUE;
}

/* The text of each message box of the calibration program, a line each, to
   file, until the file stop is there (10 minutes at most). */
static int box_watch(const char *file, const char *stop)
{
    char last[256] = "", text[256];
    DWORD start = GetTickCount();
    FILE *out;

    while (GetFileAttributesA(stop) == 0xFFFFFFFF && GetTickCount() - start < 600000) {
        text[0] = 0;
        EnumWindows(box_window, (LPARAM)text);
        if (text[0] && strcmp(text, last)) {
            strcpy(last, text);
            out = fopen(file, "a");
            if (!out) return 0;
            fprintf(out, "%s\n", text);
            fclose(out);
        }
        Sleep(200);
    }
    return 1;
}

int main(int argc, char **argv)
{
    int ok = 0;

    if (argc >= 2 && !strcmp(argv[1], "run"))
        ExitProcess(argc >= 3 ? run_command() : 255);
    if (argc == 5 && (!strcmp(argv[1], "stage") || !strcmp(argv[1], "status") ||
                      !strcmp(argv[1], "configure")))
        ok = configure(argv[1], strtoul(argv[2], NULL, 10), strtoul(argv[3], NULL, 10), atoi(argv[4]));
    else if (argc == 4 && !strcmp(argv[1], "bundle")) {
        printf("E0 FILES-BEGIN %s\n", argv[3]);
        ok = send_directory(argv[2], argv[3], "", 0);
        if (ok) printf("E0 FILES-END %s\n", argv[3]);
    } else if (argc == 2 && !strcmp(argv[1], "move-quick"))
        ok = move_quick();
    else if (argc == 4 && !strcmp(argv[1], "box-watch"))
        ok = box_watch(argv[2], argv[3]);
    else if (argc == 2 && !strcmp(argv[1], "window-watch"))
        ok = watch_window();
    else if (argc == 3 && !strcmp(argv[1], "ui-snapshot"))
        ok = send_ui_snapshot(!strcmp(argv[2], "nt"));
    else if (argc == 4 && !strcmp(argv[1], "copy-snaps"))
        ok = copy_snapshots(argv[2], argv[3]);
    else if (argc == 2 && !strcmp(argv[1], "wait-minute"))
        ok = wait_snapshot_minute();
    else if (argc == 4 && !strcmp(argv[1], "probe"))
        ok = input_probe(argv[2], atoi(argv[3]));
    else if (argc == 3 && !strcmp(argv[1], "probe-wait"))
        ok = probe_wait(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "delay")) {
        Sleep(strtoul(argv[2], NULL, 10));
        ok = 1;
    } else if (argc == 3 && !strcmp(argv[1], "identity"))
        ok = set_identity(!strcmp(argv[2], "nt"));
    else if (argc == 3 && !strcmp(argv[1], "privacy"))
        ok = privacy_fixture(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "seed-settings"))
        ok = seed_settings(argv[2], argv[3]);
    else if (argc == 4 && !strcmp(argv[1], "same"))
        ok = compare_files(argv[2], argv[3]);
    else if (argc == 5 && !strcmp(argv[1], "cut"))
        ok = cut_at(argv[2], argv[3], (unsigned)atoi(argv[4]));
    else if (argc == 2 && !strcmp(argv[1], "restart"))
        ok = restart_windows();
    else if (argc == 2 && !strcmp(argv[1], "who"))
        ok = read_identity();
    return ok ? 0 : 1;
}
