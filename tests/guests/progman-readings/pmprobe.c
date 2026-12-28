/* SPDX-License-Identifier: GPL-2.0-or-later */
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <ddeml.h>
#include <objbase.h>
#include <shlobj.h>

static HANDLE serial;
static DWORD instance;
static HCONV conversation;
static char windows_dir[MAX_PATH], target[MAX_PATH];
static const char shell_folders[] =
    "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders";
static const char groups_key[] =
    "Software\\Microsoft\\Windows NT\\CurrentVersion\\Program Manager\\Groups";

static void log_text(const char *line)
{
    DWORD written;
    WriteFile(serial, line, lstrlenA(line), &written, NULL);
    WriteFile(serial, "\r\n", 2, &written, NULL);
}

static void result(const char *operation, DWORD value)
{
    char line[340];
    wsprintfA(line, "%s = 0x%08lX", operation, value);
    log_text(line);
}

static void dump(const BYTE *data, DWORD length)
{
    static const char hex[] = "0123456789ABCDEF";
    char line[72];
    DWORD offset, i, count;
    BYTE byte;
    for (offset = 0; offset < length; offset += 16) {
        count = length - offset < 16 ? length - offset : 16;
        for (i = 0; i < 16; ++i) {
            byte = i < count ? data[offset + i] : 0;
            line[3*i] = i < count ? hex[byte >> 4] : ' ';
            line[3*i+1] = i < count ? hex[byte & 15] : ' ';
            line[3*i+2] = ' ';
            if (i < count)
                line[49+i] = byte >= 32 && byte <= 126 ? (char)byte : '.';
        }
        line[48] = '|';
        line[49+count] = '|';
        line[50+count] = 0;
        log_text(line);
    }
}

static void registry_values(HKEY root, const char *scope)
{
    HKEY key;
    DWORD index, name_size, data_size, type;
    LONG status;
    char name[MAX_PATH], data[MAX_PATH], line[560];
    status = RegOpenKeyExA(root, groups_key, 0, KEY_READ, &key);
    result(scope, status);
    if (status != ERROR_SUCCESS)
        return;
    for (index = 0; ; ++index) {
        name_size = sizeof(name);
        data_size = sizeof(data);
        status = RegEnumValueA(key, index, name, &name_size, NULL, &type,
                               (BYTE *)data, &data_size);
        if (status == ERROR_NO_MORE_ITEMS)
            break;
        if (status != ERROR_SUCCESS) {
            result("RegEnumValue", status);
            continue;
        }
        data[sizeof(data)-1] = 0;
        wsprintfA(line, "%s %s type %lu %s", scope, name, type,
                  type == REG_SZ ? data : "");
        log_text(line);
    }
    RegCloseKey(key);
}

static void disk(const char *phase)
{
    WIN32_FIND_DATAA found;
    HANDLE search, file;
    DWORD bytes, total, hash, i, error;
    BYTE data[512];
    char pattern[MAX_PATH], path[MAX_PATH], line[360];
    log_text(phase);
    wsprintfA(pattern, "%s\\*.grp", windows_dir);
    search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) {
        result("FindFirstFile *.grp", GetLastError());
        return;
    }
    do {
        if (lstrlenA(windows_dir) + lstrlenA(found.cFileName) + 2 > sizeof(path))
            continue;
        wsprintfA(path, "%s\\%s", windows_dir, found.cFileName);
        file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, 0, NULL);
        hash = 2166136261UL;
        total = 0;
        error = 0;
        if (file != INVALID_HANDLE_VALUE) {
            for (;;) {
                if (!ReadFile(file, data, sizeof(data), &bytes, NULL)) {
                    error = GetLastError();
                    break;
                }
                if (!bytes)
                    break;
                total += bytes;
                for (i = 0; i < bytes; ++i)
                    hash = (hash ^ data[i]) * 16777619UL;
            }
            CloseHandle(file);
        } else {
            error = GetLastError();
        }
        wsprintfA(line, "FILE %s size %lu read %lu FNV1a %08lX error %lu",
                  found.cFileName, found.nFileSizeLow, total, hash, error);
        log_text(line);
    } while (FindNextFileA(search, &found));
    FindClose(search);
}

static HDDEDATA CALLBACK callback(UINT type, UINT format, HCONV conv,
                                  HSZ first, HSZ second, HDDEDATA data,
                                  DWORD one, DWORD two)
{
    return NULL;
}

static BOOL request(const char *name, BOOL quiet)
{
    HSZ item;
    HDDEDATA reply;
    DWORD status = 0, size, copied, error;
    BYTE *data;
    if (!quiet) {
        log_text("REQUEST");
        log_text(name);
    }
    item = DdeCreateStringHandleA(instance, name, CP_WINANSI);
    if (!item) {
        result("DdeCreateStringHandleA", DdeGetLastError(instance));
        return FALSE;
    }
    reply = DdeClientTransaction(NULL, 0, conversation, item, CF_TEXT,
                                 XTYP_REQUEST, 3000, &status);
    error = DdeGetLastError(instance);
    DdeFreeStringHandle(instance, item);
    if (!quiet || reply) {
        result("REQUEST transaction", status);
        result("REQUEST DDE error", error);
    }
    if (!reply)
        return FALSE;
    size = DdeGetData(reply, NULL, 0, 0);
    result("REQUEST bytes", size);
    data = size ? (BYTE *)GlobalAlloc(GMEM_FIXED, size) : NULL;
    if (data) {
        copied = DdeGetData(reply, data, size, 0);
        if (copied == size)
            dump(data, copied);
        else
            result("DdeGetData bytes copied", copied);
        GlobalFree((HGLOBAL)data);
    } else if (size) {
        result("GlobalAlloc", GetLastError());
    }
    DdeFreeDataHandle(reply);
    return TRUE;
}

static BOOL execute(const char *command, BOOL measure)
{
    HDDEDATA ack;
    DWORD status = 0, error, start, elapsed;
    log_text("EXECUTE");
    log_text(command);
    if (measure)
        disk("DISK before");
    ack = DdeClientTransaction((BYTE *)command, lstrlenA(command)+1,
                               conversation, 0, 0, XTYP_EXECUTE, 3000, &status);
    start = GetTickCount();
    error = DdeGetLastError(instance);
    if (measure)
        disk("DISK immediately after");
    result("EXECUTE acknowledged", ack != NULL);
    result("EXECUTE transaction", status);
    result("EXECUTE DDE error", error);
    if (measure) {
        elapsed = GetTickCount() - start;
        if (elapsed < 2000)
            Sleep(2000 - elapsed);
        disk("DISK after two seconds");
        request("RDC PROBE", FALSE);
    }
    return ack != NULL;
}

static void window(const char *label, HWND handle)
{
    DWORD pid = 0, tid;
    char cls[80] = "", title[120] = "", line[320];
    tid = GetWindowThreadProcessId(handle, &pid);
    GetClassNameA(handle, cls, sizeof(cls));
    GetWindowTextA(handle, title, sizeof(title));
    wsprintfA(line, "%s hwnd %08lX pid %lu tid %lu class <%s> title <%s>",
              label, (DWORD)handle, pid, tid, cls, title);
    log_text(line);
}

static void dde(DWORD expected_pid, BOOL writes)
{
    HSZ name;
    HCONVLIST list = NULL;
    DWORD status;
    CONVINFO info = { sizeof(info) };
    char add[340], personal[320], common[320];
    HWND progman = FindWindowA("Progman", NULL);
    DWORD shell_pid = 0, peer_pid = 0;
    BOOL duplicate;

    window("Progman window", progman);
    status = DdeInitializeA(&instance, callback, APPCMD_CLIENTONLY, 0);
    result("DdeInitializeA", status);
    if (status)
        return;
    name = DdeCreateStringHandleA(instance, "PROGMAN", CP_WINANSI);
    if (name) {
        conversation = DdeConnect(instance, name, name, NULL);
        result("DdeConnect PROGMAN/PROGMAN", DdeGetLastError(instance));
        if (expected_pid) {
            if (conversation)
                DdeDisconnect(conversation);
            conversation = NULL;
            list = DdeConnectList(instance, name, name, NULL, NULL);
            result("DdeConnectList PROGMAN/PROGMAN", DdeGetLastError(instance));
            if (list) {
                while ((conversation = DdeQueryNextServer(list, conversation)) != NULL) {
                    peer_pid = 0;
                    if (DdeQueryConvInfo(conversation, QID_SYNC, &info))
                        GetWindowThreadProcessId(info.hwndPartner, &peer_pid);
                    if (peer_pid == expected_pid)
                        break;
                }
            }
        }
        DdeFreeStringHandle(instance, name);
    }
    if (!conversation)
        goto done;
    status = DdeQueryConvInfo(conversation, QID_SYNC, &info);
    result("DdeQueryConvInfo", status);
    result("Conversation status", info.wStatus);
    window("DDE partner", info.hwndPartner);
    GetWindowThreadProcessId(progman, &shell_pid);
    GetWindowThreadProcessId(info.hwndPartner, &peer_pid);
    result("DDE partner PID matches Progman window", shell_pid && shell_pid == peer_pid);
    request("Groups", FALSE);
    request("Startup", FALSE);
    request("StartUp (Common)", FALSE);
    request("Common Startup", FALSE);
    registry_values(HKEY_CURRENT_USER, "HKCU Program Manager Groups");
    registry_values(HKEY_LOCAL_MACHINE, "HKLM Program Manager Groups");
    if (!writes)
        goto disconnect;

    wsprintfA(personal, "%s\\RDCPERS.GRP", windows_dir);
    wsprintfA(common, "%s\\RDCCOMM.GRP", windows_dir);
    duplicate = request("RDC PROBE", FALSE);
    if (duplicate || GetFileAttributesA(personal) != (DWORD)-1 ||
        GetFileAttributesA(common) != (DWORD)-1) {
        log_text("Existing probe group or file, skipping writes");
        goto disconnect;
    }
    wsprintfA(add, "[CreateGroup(\"RDC PROBE\",\"%s\",0)]", personal);
    if (!execute(add, TRUE)) {
        log_text("Personal CreateGroup failed, skipping item writes");
        goto disconnect;
    }
    execute("[ShowGroup(\"RDC PROBE\",1,0)]", TRUE);
    wsprintfA(add, "[AddItem(\"%s\",\"RDC ORIGINAL\")]", target);
    if (execute(add, TRUE)) {
        execute("[DeleteItem(\"RDC MISSING\")]", TRUE);
        if (execute("[ReplaceItem(\"RDC ORIGINAL\")]", TRUE)) {
            wsprintfA(add, "[AddItem(\"%s\",\"RDC REPLACEMENT\")]", target);
            execute(add, TRUE);
        }
        if (execute("[ReplaceItem(\"RDC REPLACEMENT\")]", TRUE)) {
            execute("[AddItem()]", TRUE);
            wsprintfA(add, "[AddItem(\"%s\",\"RDC RECOVERED\")]", target);
            execute(add, TRUE);
            execute("[DeleteItem(\"RDC RECOVERED\")]", TRUE);
        }
    }
    wsprintfA(add, "[AddItem(\"%s\",\"RDC PERSONAL\")]", target);
    execute(add, TRUE);
    wsprintfA(add, "[CreateGroup(\"RDC PROBE\",\"%s\",1)]", common);
    if (execute(add, TRUE)) {
        execute("[ShowGroup(\"RDC PROBE\",1,1)]", TRUE);
        wsprintfA(add, "[AddItem(\"%s\",\"RDC COMMON\")]", target);
        execute(add, TRUE);
        request("Groups", FALSE);
        request("RDC PROBE", FALSE);
        registry_values(HKEY_CURRENT_USER, "HKCU Program Manager Groups");
        registry_values(HKEY_LOCAL_MACHINE, "HKLM Program Manager Groups");
        execute("[DeleteGroup(\"RDC PROBE\",1)]", TRUE);
    }
    execute("[ShowGroup(\"RDC PROBE\",1,0)]", TRUE);
    execute("[DeleteItem(\"RDC PERSONAL\")]", TRUE);
    execute("[DeleteGroup(\"RDC PROBE\",0)]", TRUE);
    request("Groups", FALSE);
disconnect:
    if (!list)
        DdeDisconnect(conversation);
done:
    if (list)
        DdeDisconnectList(list);
    DdeUninitialize(instance);
}

typedef HRESULT (WINAPI *co_init_fn)(LPVOID);
typedef void (WINAPI *co_uninit_fn)(void);
typedef HRESULT (WINAPI *co_create_fn)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
typedef HWND (WINAPI *get_shell_fn)(void);

static const GUID shell_link = { 0x00021401, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID link_a = { 0x000214EE, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID persist_file = { 0x0000010B, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static HRESULT link_object(co_create_fn create, IShellLinkA **link, IPersistFile **file)
{
    HRESULT hr = create(&shell_link, NULL, CLSCTX_INPROC_SERVER, &link_a, (void **)link);
    result("CoCreateInstance CLSID_ShellLink/IID_IShellLinkA", hr);
    if (SUCCEEDED(hr)) {
        hr = (*link)->lpVtbl->QueryInterface(*link, &persist_file, (void **)file);
        result("QueryInterface IID_IPersistFile", hr);
        if (FAILED(hr))
            (*link)->lpVtbl->Release(*link);
    }
    return hr;
}

static void link_round_trip(co_create_fn create, HKEY key, const char *value)
{
    IShellLinkA *link;
    IPersistFile *file;
    DWORD size = MAX_PATH, type = 0, error;
    HRESULT hr;
    WIN32_FIND_DATAA found;
    char path[MAX_PATH], restored[MAX_PATH];
    WCHAR wide[MAX_PATH];
    static const char leaf[] = "\\RDC PROBE.lnk";

    log_text(value);
    error = RegQueryValueExA(key, value, NULL, &type, (BYTE *)path, &size);
    result("RegQueryValueExA", error);
    result("Registry type", type);
    if (error || type != REG_SZ || !size || size > sizeof(path) - sizeof(leaf) ||
        path[size-1])
        return;
    log_text(path);
    lstrcatA(path, leaf);
    if (GetFileAttributesA(path) != (DWORD)-1 || GetLastError() != ERROR_FILE_NOT_FOUND) {
        log_text("Link leaf is not proved absent");
        return;
    }
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, wide, MAX_PATH))
        return;
    if (FAILED(link_object(create, &link, &file)))
        return;
    hr = link->lpVtbl->SetPath(link, target);
    result("IShellLinkA SetPath", hr);
    if (SUCCEEDED(hr)) {
        hr = file->lpVtbl->Save(file, wide, TRUE);
        result("IPersistFile Save", hr);
    }
    file->lpVtbl->Release(file);
    link->lpVtbl->Release(link);
    if (SUCCEEDED(hr) && SUCCEEDED(link_object(create, &link, &file))) {
        hr = file->lpVtbl->Load(file, wide, STGM_READ);
        result("Fresh IPersistFile Load", hr);
        if (SUCCEEDED(hr)) {
            hr = link->lpVtbl->GetPath(link, restored, MAX_PATH, &found, SLGP_RAWPATH);
            result("Fresh IShellLinkA GetPath", hr);
            if (hr == S_OK) {
                log_text(restored);
                result("Link target matches", !lstrcmpiA(restored, target));
            }
        }
        file->lpVtbl->Release(file);
        link->lpVtbl->Release(link);
    }
    result("Delete link", DeleteFileA(path) ? 0 : GetLastError());
}

static void com(void)
{
    HMODULE ole = LoadLibraryA("OLE32.DLL");
    co_init_fn init;
    co_uninit_fn uninit;
    co_create_fn create;
    HRESULT hr;
    HKEY key;
    LONG error;
    if (!ole) {
        result("LoadLibrary OLE32", GetLastError());
        return;
    }
    init = (co_init_fn)GetProcAddress(ole, "CoInitialize");
    uninit = (co_uninit_fn)GetProcAddress(ole, "CoUninitialize");
    create = (co_create_fn)GetProcAddress(ole, "CoCreateInstance");
    if (init && uninit && create) {
        result("COM worker thread", GetCurrentThreadId());
        hr = init(NULL);
        result("CoInitialize", hr);
        if (SUCCEEDED(hr)) {
            error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, shell_folders, 0, KEY_READ, &key);
            result("Open HKLM Shell Folders", error);
            if (!error) {
                link_round_trip(create, key, "Common Programs");
                link_round_trip(create, key, "Common Startup");
                RegCloseKey(key);
            }
            uninit();
        }
    } else {
        log_text("COM exports missing");
    }
    FreeLibrary(ole);
}

static void nt4_progman(void)
{
    STARTUPINFOA start = { sizeof(start) };
    PROCESS_INFORMATION process;
    char path[MAX_PATH];
    get_shell_fn shell = (get_shell_fn)GetProcAddress(GetModuleHandleA("USER32.DLL"),
                                                     "GetShellWindow");
    if (shell)
        window("Desktop shell", shell());
    window("Explorer taskbar", FindWindowA("Shell_TrayWnd", NULL));
    com();
    log_text("Existing desktop DDE");
    dde(0, FALSE);

    log_text("Standalone Program Manager DDE");
    wsprintfA(path, "%s\\System32\\PROGMAN.EXE", windows_dir);
    if (!CreateProcessA(path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &start, &process)) {
        result("Launch Program Manager", GetLastError());
        return;
    }
    result("Launched Program Manager PID", process.dwProcessId);
    result("Program Manager WaitForInputIdle", WaitForInputIdle(process.hProcess, 5000));
    Sleep(1500);
    dde(process.dwProcessId, TRUE);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

static DWORD WINAPI worker(void *argument)
{
    DWORD version = GetVersion();
    UINT length;
    log_text("PMPROBE BEGIN");
    result("GetVersion", version);
    length = GetWindowsDirectoryA(windows_dir, sizeof(windows_dir));
    if (length && length < sizeof(windows_dir) - 32) {
        wsprintfA(target, "%s\\SYSTEM32\\NOTEPAD.EXE", windows_dir);
        if (GetFileAttributesA(target) == (DWORD)-1)
            wsprintfA(target, "%s\\NOTEPAD.EXE", windows_dir);
        log_text(target);
        if (LOBYTE(LOWORD(version)) == 4)
            nt4_progman();
        else
            dde(0, TRUE);
    }
    log_text("PMPROBE END");
    return 0;
}

void WINAPI ProbeEntry(void)
{
    DCB config = { sizeof(config) };
    COMMTIMEOUTS timeouts = { 0 };
    HANDLE thread;
    DWORD id, status;
    serial = CreateFileA("COM1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (serial == INVALID_HANDLE_VALUE)
        ExitProcess(2);
    if (GetCommState(serial, &config)) {
        config.fOutxCtsFlow = FALSE;
        config.fOutxDsrFlow = FALSE;
        config.fOutX = FALSE;
        config.fInX = FALSE;
        SetCommState(serial, &config);
    }
    timeouts.WriteTotalTimeoutConstant = 2000;
    SetCommTimeouts(serial, &timeouts);
    thread = CreateThread(NULL, 0, worker, NULL, 0, &id);
    if (thread) {
        status = WaitForSingleObject(thread, 180000);
        CloseHandle(thread);
        if (status != WAIT_OBJECT_0) {
            result("PMPROBE watchdog", status);
            ExitProcess(3);
        }
    } else {
        result("CreateThread", GetLastError());
    }
    CloseHandle(serial);
    ExitProcess(thread ? 0 : 4);
}
