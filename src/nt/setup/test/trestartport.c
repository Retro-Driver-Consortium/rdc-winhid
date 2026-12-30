/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include "../../../include/rdchctl.h"
#include "../../../include/rdchdiag.h"
#include "../../../include/rdchmonstop.h"

static int unreadable, window_present, singleton_present, file_opens;
static int event_present, event_stale;
static unsigned long boot_nonce;
static unsigned boot_writes;

struct real_system;
static int i2c_running, platform_running, independent = 1, wrong_image, wrong_endpoint;
/* The PS/2 check boot: the two services, the driver's answer and the map. */
static int ps2_case, ps2_running, stock_running, ps2_endpoint, ps2_short, stock_keyboard;
static DWORD ps2_ports;
static int extra_dependency, platform_absent;
static int serial_running, serial_present, serial_reply_short;
static DWORD serial_state, serial_reason;
static DWORD rdc_config_tag;
static DWORD platform_config_start = SERVICE_DISABLED;
static DWORD platform_registry_start = SERVICE_DISABLED;
static DWORD platform_registry_type = REG_DWORD;
static unsigned process_opens;
static int foreign_agent, agent_exited, graceful_exit, force_exit, replacement_agent;
static int native_agent, wrong_main_base, window_released, windowless, mapped_foreign;
static int loader_foreign, session_agent, stale_headers, primary_foreign, no_full_image;
static int release_marked, image_in_use;
static unsigned write_probes;
static DWORD exit_code = RDCHMON_EXIT_RELEASED;
static const struct real_system *gate_sys;
static unsigned close_posts, terminations, grace_waited;
static WNDPROC dialog_proc;
static HWND dialog = (HWND)1;

static LONG WINAPI fake_key(HKEY root, LPCSTR name, DWORD opts, REGSAM access, PHKEY key)
{
    (void)root; (void)opts; (void)access;
    if (!lstrcmpiA(name, "SYSTEM\\CurrentControlSet\\Services\\plathidi")) {
        if (platform_absent)
            return ERROR_FILE_NOT_FOUND;
        *key = (HKEY)3;
        return ERROR_SUCCESS;
    }
    *key = (HKEY)(lstrcmpA(name, "SYSTEM\\Select") ? 2 : 1);
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_value(HKEY key, LPCSTR name, LPDWORD reserved,
                             LPDWORD type, LPBYTE bytes, LPDWORD length)
{
    (void)name; (void)reserved; (void)length;
    *type = key == (HKEY)3 ? platform_registry_type : REG_DWORD;
    *(DWORD *)bytes = key == (HKEY)3 ? platform_registry_start : 1;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_close_key(HKEY key) { (void)key; return ERROR_SUCCESS; }

static SC_HANDLE WINAPI fake_manager(LPCSTR machine, LPCSTR db, DWORD access)
{
    (void)machine; (void)db; (void)access;
    return (SC_HANDLE)1;
}

static int bus_gone, bus_stopped, bus_starting;
static SC_HANDLE WINAPI fake_service(SC_HANDLE manager, LPCSTR name, DWORD access)
{
    (void)manager; (void)access;
    if (!lstrcmpA(name, "RDCHIDI"))
        return (SC_HANDLE)3;
    if (!lstrcmpA(name, "RDCTSER"))
        return (SC_HANDLE)7;
    if (!lstrcmpA(name, "kbdclass"))
        return (SC_HANDLE)4;
    if (ps2_case && !lstrcmpA(name, "RDCPS2"))
        return (SC_HANDLE)5;
    if (ps2_case && !lstrcmpA(name, "i8042prt"))
        return (SC_HANDLE)6;
    if (bus_starting && !lstrcmpA(name, "plati2c"))
        return (SC_HANDLE)8;
    if (bus_stopped && !lstrcmpA(name, "plati2c"))
        return (SC_HANDLE)1;
    if (!lstrcmpA(name, "i8042prt") || !lstrcmpA(name, "mouclass") ||
        (!lstrcmpA(name, "plati2c") && !bus_gone))
        return (SC_HANDLE)2;
    if ((!lstrcmpA(name, "plathidi") && platform_absent) || (!lstrcmpA(name, "plati2c") && bus_gone)) {
        SetLastError(ERROR_SERVICE_DOES_NOT_EXIST);
        return NULL;
    }
    return (SC_HANDLE)1;
}

static BOOL WINAPI fake_status(SC_HANDLE service, LPSERVICE_STATUS status)
{
    if (service == (SC_HANDLE)8) {
        status->dwCurrentState = SERVICE_START_PENDING;
        return bus_starting == 1;
    }
    status->dwCurrentState = service == (SC_HANDLE)2 ||
                             (service == (SC_HANDLE)3 && i2c_running) ||
                             (service == (SC_HANDLE)4 && independent) ||
                             (service == (SC_HANDLE)5 && ps2_running) ||
                             (service == (SC_HANDLE)6 && stock_running) ||
                             (service == (SC_HANDLE)7 && serial_running) ||
                             (service == (SC_HANDLE)1 && platform_running) ?
                             SERVICE_RUNNING : SERVICE_STOPPED;
    return TRUE;
}

static BOOL WINAPI fake_config(SC_HANDLE service, LPQUERY_SERVICE_CONFIGW cfg,
                               DWORD capacity, LPDWORD needed)
{
    (void)capacity; (void)needed;
    if (service == (SC_HANDLE)1) {
        ZeroMemory(cfg, sizeof(*cfg));
        cfg->dwStartType = platform_config_start;
        return TRUE;
    }
    if (service != (SC_HANDLE)3)
        return FALSE;
    ZeroMemory(cfg, sizeof(*cfg));
    cfg->dwServiceType = SERVICE_KERNEL_DRIVER;
    cfg->dwStartType = SERVICE_SYSTEM_START;
    cfg->dwErrorControl = SERVICE_ERROR_NORMAL;
    cfg->dwTagId = rdc_config_tag;
    cfg->lpLoadOrderGroup = L"Pointer Port";
    cfg->lpBinaryPathName = wrong_image ? L"other.sys" : L"System32\\Drivers\\RDCHIDI.SYS";
    cfg->lpDependencies = extra_dependency ? L"plati2c\0" : L"\0";
    return TRUE;
}

static DWORD WINAPI fake_device(LPCSTR name, LPSTR target, DWORD size)
{
    (void)size;
    if (!lstrcmpA(name, "C:")) {
        /* The target list ends with a second terminator. */
        lstrcpyA(target, "\\Device\\HarddiskVolume1");
        target[lstrlenA(target) + 1] = 0;
        return lstrlenA(target) + 2;
    }
    if (!lstrcmpA(name, "RDCPS2") && ps2_endpoint)
        return lstrlenA(lstrcpyA(target, "\\Device\\RdcPs2"));
    if (lstrcmpA(name, "RDCHIDI")) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return 0;
    }
    return lstrlenA(lstrcpyA(target, wrong_endpoint ? "\\Device\\Other" : "\\Device\\RdcHidi"));
}

static BOOL WINAPI fake_ioctl(HANDLE file, DWORD code, LPVOID in, DWORD in_size,
                              LPVOID out, DWORD out_size, LPDWORD used, LPOVERLAPPED pending)
{
    DWORD *reply = out;
    (void)in; (void)in_size; (void)pending;
    if (file == (HANDLE)9) {
        if (code != RDCHCTL_GET_VERSION || out_size != 4 * sizeof(DWORD))
            return FALSE;
        reply[0] = 0;
        reply[1] = RDCHCAP_VALID | RDCHCAP_PS2;
        reply[2] = RDCH_DRV_PS2;
        if (!ps2_short)
            reply[3] = ps2_ports;
        *used = ps2_short ? 3 * sizeof(DWORD) : out_size;
        return TRUE;
    }
    if (file == (HANDLE)10 && code == RDCHCTL_LIST_DEVICES && out_size >= RDCH_EV_SIZE) {
        ZeroMemory(out, RDCH_EV_SIZE);
        reply[RDCH_EV_BYTES / 4] = RDCH_EV_SIZE;
        reply[RDCH_EV_VERSION / 4] = RDCH_DIAG_VERSION;
        reply[RDCH_EV_FUNCTION / 4] = RDCH_FN_SERIAL_TOUCH;
        reply[RDCH_EV_STATE / 4] = serial_state;
        reply[RDCH_EV_REASON / 4] = serial_reason;
        *used = serial_reply_short ? 8 : RDCH_EV_SIZE;
        return TRUE;
    }
    if (file != (HANDLE)3 || code != RDCHCTL_GET_VERSION || out_size != 3 * sizeof(DWORD))
        return FALSE;
    reply[0] = 0;
    reply[1] = RDCHCAP_VALID | RDCHCAP_I2C_HID;
    reply[2] = RDCH_DRV_I2CHID;
    *used = out_size;
    return TRUE;
}

static BOOL WINAPI fake_close_service(SC_HANDLE service) { (void)service; return TRUE; }

static ATOM WINAPI fake_class(const WNDCLASSA *klass) { dialog_proc = klass->lpfnWndProc; return 1; }
static BOOL WINAPI fake_unclass(LPCSTR name, HINSTANCE instance)
{
    (void)name; (void)instance; return TRUE;
}

static HWND WINAPI fake_window(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style,
                               int x, int y, int w, int h, HWND parent, HMENU menu,
                               HINSTANCE instance, LPVOID param)
{
    (void)ex; (void)cls; (void)title; (void)style; (void)x; (void)y;
    (void)w; (void)h; (void)parent; (void)menu; (void)instance; (void)param;
    return dialog;
}

static BOOL WINAPI fake_destroy(HWND window) { (void)window; return TRUE; }
static HCURSOR WINAPI fake_cursor(HINSTANCE instance, LPCSTR id)
{
    (void)instance; (void)id; return NULL;
}

static HWND WINAPI fake_foreground(void) { return dialog; }

static UINT WINAPI fake_timer(HWND window, UINT id, UINT delay, TIMERPROC proc)
{
    (void)window; (void)delay; (void)proc; return id;
}

static BOOL WINAPI fake_kill(HWND window, UINT id) { (void)window; (void)id; return TRUE; }
static BOOL WINAPI fake_show(HWND window, int how) { (void)window; (void)how; return TRUE; }
static BOOL WINAPI fake_message(LPMSG msg, HWND window, UINT min, UINT max)
{
    static int messages;
    (void)window; (void)min; (void)max;
    msg->hwnd = dialog; msg->message = messages++ ? WM_MOUSEMOVE : WM_KEYDOWN; msg->wParam = 'A'; msg->lParam = 0;
    return TRUE;
}

static LRESULT WINAPI fake_dispatch(const MSG *msg)
{
    return dialog_proc(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}

static DWORD WINAPI fake_ticks(void) { static DWORD time; time += 1; return time; }

/* Each OpenProcess handle carries its process and the rights asked for. */
#define AGENT_PID 10
#define SESSION_PID 11
static struct { DWORD pid, access; } opened[64];

static HANDLE WINAPI fake_process(DWORD access, BOOL inherit, DWORD pid)
{
    (void)inherit;
    ++process_opens;
    if (unreadable || (pid == SESSION_PID && session_agent == 3) ||
        process_opens >= sizeof(opened) / sizeof(opened[0]))
        return NULL;
    opened[process_opens].pid = pid;
    opened[process_opens].access = access;
    return (HANDLE)(0x1000 + process_opens);
}

static DWORD handle_pid(HANDLE process, DWORD rights)
{
    DWORD slot = (DWORD)process - 0x1000;
    if ((DWORD)process <= 0x1000 || slot >= sizeof(opened) / sizeof(opened[0]) ||
        !opened[slot].pid || (opened[slot].access & rights) != rights)
        return 0;
    return opened[slot].pid;
}

static BOOL WINAPI fake_modules(HANDLE process, HMODULE *module, DWORD size, DWORD *length)
{
    (void)size;
    if (handle_pid(process, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ) != AGENT_PID)
        return FALSE;
    *module = (HMODULE)1;
    *length = sizeof(*module);
    return TRUE;
}

static const char *loader_path(DWORD pid)
{
    if (pid == SESSION_PID)
        return session_agent == 2 ? "C:\\Other\\RDCHMON.EXE" : "C:\\Windows\\RDCHID\\RDCHMON.EXE";
    return foreign_agent || loader_foreign ?
           "C:\\Other\\RDCHMON.EXE" : "C:\\Windows\\RDCHID\\RDCHMON.EXE";
}

static DWORD WINAPI fake_path(HANDLE process, HMODULE module, LPSTR path, DWORD length)
{
    (void)module; (void)length;
    if (handle_pid(process, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ) != AGENT_PID)
        return 0;
    return lstrlenA(lstrcpyA(path, loader_path(AGENT_PID)));
}

/* The kernel's name for the file behind the image mapping. */
static DWORD WINAPI fake_mapped(HANDLE process, LPVOID base, LPSTR name, DWORD length)
{
    DWORD pid = handle_pid(process, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ);
    int other = pid == SESSION_PID ? session_agent == 2 : foreign_agent || mapped_foreign;
    (void)length;
    if (!pid || base != (LPVOID)0x400000)
        return 0;
    return lstrlenA(lstrcpyA(name, other ? "\\Device\\HarddiskVolume1\\Other\\RDCHMON.EXE" :
                                           "\\Device\\HarddiskVolume1\\Windows\\RDCHID\\RDCHMON.EXE"));
}

/* The kernel's name for the primary executable, fixed at process creation. */
static const char *primary_name(HANDLE process)
{
    DWORD pid = handle_pid(process, PROCESS_QUERY_INFORMATION);
    int other = pid == SESSION_PID ? session_agent == 2 : foreign_agent || primary_foreign;
    if (!pid)
        return NULL;
    return other ? "\\Device\\HarddiskVolume1\\Other\\RDCHMON.EXE" :
                   "\\Device\\HarddiskVolume1\\Windows\\RDCHID\\RDCHMON.EXE";
}

static BOOL WINAPI fake_full_image(HANDLE process, DWORD flags, LPSTR name, DWORD *length)
{
    const char *primary = primary_name(process);
    if (!primary || flags != 1 || *length <= (DWORD)lstrlenA(primary))
        return FALSE;
    *length = lstrlenA(lstrcpyA(name, primary));
    return TRUE;
}

static DWORD WINAPI fake_image_file(HANDLE process, LPSTR name, DWORD length)
{
    const char *primary = primary_name(process);
    if (!primary || length <= (DWORD)lstrlenA(primary))
        return 0;
    return lstrlenA(lstrcpyA(name, primary));
}

/* A replacement starts once the first monitor is seen gone. */
static void replace_agent(void)
{
    if (agent_exited && replacement_agent) {
        agent_exited = 0;
        replacement_agent = 0;
        window_released = 0;
    }
}

static int agent_listed(void)
{
    replace_agent();
    return !agent_exited && (window_present || windowless);
}

static HANDLE WINAPI fake_snapshot(DWORD flags, DWORD pid)
{
    if (flags == TH32CS_SNAPPROCESS && !pid)
        return (HANDLE)5;
    if (flags == (TH32CS_SNAPMODULE | 0x10) && pid == AGENT_PID)
        return (HANDLE)6;
    if (flags == (TH32CS_SNAPMODULE | 0x10) && pid == SESSION_PID)
        return (HANDLE)7;
    return INVALID_HANDLE_VALUE;
}

static unsigned listing;

static BOOL WINAPI fake_process_next(HANDLE snapshot, LPPROCESSENTRY32 entry)
{
    if (snapshot == (HANDLE)5 && listing == 0 && agent_listed()) {
        listing = 1;
        entry->th32ProcessID = AGENT_PID;
        lstrcpyA(entry->szExeFile, "RDCHMON.EXE");
        return TRUE;
    }
    if (snapshot == (HANDLE)5 && listing < 2 && session_agent) {
        listing = 2;
        entry->th32ProcessID = SESSION_PID;
        lstrcpyA(entry->szExeFile, "RDCHMON.EXE");
        return TRUE;
    }
    SetLastError(ERROR_NO_MORE_FILES);
    return FALSE;
}

static BOOL WINAPI fake_process_first(HANDLE snapshot, LPPROCESSENTRY32 entry)
{
    listing = 0;
    return fake_process_next(snapshot, entry);
}

static BOOL WINAPI fake_snapshot_module(HANDLE snapshot, LPMODULEENTRY32 entry)
{
    if (snapshot != (HANDLE)6 && snapshot != (HANDLE)7)
        return FALSE;
    lstrcpyA(entry->szExePath, loader_path(snapshot == (HANDLE)6 ? AGENT_PID : SESSION_PID));
    entry->modBaseAddr = (BYTE *)0x400000;
    entry->modBaseSize = 4096;
    return TRUE;
}

static BOOL WINAPI fake_session(DWORD pid, DWORD *session)
{
    *session = pid == SESSION_PID ? 2 : 1;
    return TRUE;
}

static int window_alive(void)
{
    return window_present && !agent_exited && !(window_released && close_posts);
}

static DWORD WINAPI fake_wait(HANDLE process, DWORD delay)
{
    if (handle_pid(process, SYNCHRONIZE) != AGENT_PID)
        return WAIT_FAILED;
    if (delay && !terminations) {
        grace_waited = delay;
        if (graceful_exit && close_posts)
            agent_exited = 1;
    }
    return agent_exited ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

static BOOL WINAPI fake_exit_code(HANDLE process, LPDWORD code)
{
    if (handle_pid(process, PROCESS_QUERY_INFORMATION) != AGENT_PID)
        return FALSE;
    *code = agent_exited ? exit_code : STILL_ACTIVE;
    return TRUE;
}

static BOOL WINAPI fake_post(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)wp; (void)lp;
    if (window != dialog || msg != WM_CLOSE || !window_alive())
        return FALSE;
    ++close_posts;
    return TRUE;
}

static BOOL WINAPI fake_terminate(HANDLE process, UINT code)
{
    (void)code;
    if (handle_pid(process, PROCESS_TERMINATE) != AGENT_PID) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    ++terminations;
    if (force_exit)
        agent_exited = 1;
    return TRUE;
}

#define PostMessageA fake_post
#define TerminateProcess fake_terminate
#define GetExitCodeProcess fake_exit_code
static BOOL WINAPI fake_memory_read(HANDLE, LPCVOID, LPVOID, DWORD, LPDWORD);
static DWORD WINAPI fake_mapping(HANDLE, LPCVOID, PMEMORY_BASIC_INFORMATION, DWORD);
#define ReadProcessMemory fake_memory_read
#define VirtualQueryEx fake_mapping
static BOOL WINAPI fake_close(HANDLE handle) { (void)handle; return TRUE; }

static HWND WINAPI fake_find(LPCSTR cls, LPCSTR title)
{
    replace_agent();
    (void)cls; (void)title;
    return window_alive() ? dialog : NULL;
}

/* The release mark stays readable until the window is reused. */
static LONG WINAPI fake_window_long(HWND window, int index)
{
    return window == dialog && index == RDCHMON_MARK_INDEX && release_marked ?
           RDCHMON_RELEASED_MARK : 0;
}

static DWORD WINAPI fake_owner(HWND window, LPDWORD pid)
{
    if (window != dialog || !window_alive())
        return 0;
    *pid = AGENT_PID;
    return 20;
}

#define RegOpenKeyExA fake_key
#define RegQueryValueExA fake_value
#define RegCloseKey fake_close_key
#define OpenSCManagerA fake_manager
#define OpenServiceA fake_service
#define QueryServiceStatus fake_status
#define QueryServiceConfigW fake_config
#define QueryDosDeviceA fake_device
#define DeviceIoControl fake_ioctl
#define CloseServiceHandle fake_close_service
#define RegisterClassA fake_class
#define UnregisterClassA fake_unclass
#define CreateWindowExA fake_window
#define DestroyWindow fake_destroy
#define LoadCursorA fake_cursor
#define GetForegroundWindow fake_foreground
#define SetTimer fake_timer
#define KillTimer fake_kill
#define ShowWindow fake_show
#define GetMessageA fake_message
#define DispatchMessageA fake_dispatch
#define GetTickCount fake_ticks
#define OpenProcess fake_process
#define WaitForSingleObject fake_wait
#define CloseHandle fake_close
static HANDLE WINAPI fake_mutex(DWORD access, BOOL inherit, LPCSTR name)
{
    (void)access; (void)inherit; (void)name;
    if (singleton_present && !agent_exited)
        return (HANDLE)2;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return NULL;
}

#define OpenMutexA fake_mutex
#define FindWindowA fake_find
#define GetWindowThreadProcessId fake_owner
#define GetWindowLongA fake_window_long
static HANDLE WINAPI fake_file(LPCSTR path, DWORD access, DWORD share,
                              LPSECURITY_ATTRIBUTES security, DWORD create,
                              DWORD attr, HANDLE templ)
{
    (void)path; (void)access; (void)share; (void)security; (void)create;
    (void)attr; (void)templ;
    if (!lstrcmpA(path, "\\\\.\\RDCHIDI"))
        return (HANDLE)3;
    if (!lstrcmpA(path, "\\\\.\\RDCPS2"))
        return (HANDLE)9;
    if (!lstrcmpA(path, "\\\\.\\RDCTSER"))
        return serial_present ? (HANDLE)10 : INVALID_HANDLE_VALUE;
    ++file_opens;
    if (!lstrcmpiA(path, "C:\\Windows\\RDCHID\\RDCHMON.EXE") && (access & GENERIC_WRITE)) {
        /* Any session's image mapping refuses a write open. */
        ++write_probes;
        if (image_in_use) {
            SetLastError(ERROR_SHARING_VIOLATION);
            return INVALID_HANDLE_VALUE;
        }
        return (HANDLE)8;
    }
    if (!lstrcmpiA(path, "C:\\Windows\\RDCHID\\RDCHMON.EXE"))
        return (HANDLE)4;
    return INVALID_HANDLE_VALUE;
}

static void agent_headers(IMAGE_DOS_HEADER *dos, IMAGE_NT_HEADERS *nt)
{
    if (dos) {
        ZeroMemory(dos, sizeof(*dos));
        dos->e_magic = IMAGE_DOS_SIGNATURE;
        dos->e_lfanew = 128;
    }
    if (nt) {
        ZeroMemory(nt, sizeof(*nt));
        nt->Signature = IMAGE_NT_SIGNATURE;
        nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
        nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
        nt->OptionalHeader.SizeOfImage = 4096;
    }
}

static DWORD file_offset;

static DWORD WINAPI fake_seek(HANDLE file, LONG offset, PLONG high, DWORD method)
{
    if (file != (HANDLE)4 || high || method != FILE_BEGIN)
        return 0xffffffffUL;
    return file_offset = (DWORD)offset;
}

static BOOL WINAPI fake_read_file(HANDLE file, LPVOID buffer, DWORD length, LPDWORD got,
                                  LPOVERLAPPED overlapped)
{
    if (file != (HANDLE)4 || overlapped)
        return FALSE;
    if (!file_offset && length == sizeof(IMAGE_DOS_HEADER))
        agent_headers(buffer, NULL);
    else if (file_offset == 128 && length == sizeof(IMAGE_NT_HEADERS)) {
        agent_headers(NULL, buffer);
        if (stale_headers)
            ((IMAGE_NT_HEADERS *)buffer)->FileHeader.TimeDateStamp = 1;
    } else
        return FALSE;
    *got = length;
    return TRUE;
}

#define SetFilePointer fake_seek
#define ReadFile fake_read_file

static HANDLE WINAPI fake_log(LPCSTR system, LPCSTR source)
{
    (void)system; (void)source;
    return (HANDLE)1;
}

static BOOL WINAPI fake_read_log(HANDLE log, DWORD flags, DWORD start, LPVOID buffer,
                                 DWORD capacity, DWORD *used, DWORD *needed)
{
    EVENTLOGRECORD *record = buffer;
    const char *source = "Microsoft-Windows-Kernel-General";
    (void)log; (void)flags; (void)start; (void)capacity; (void)needed;
    if (!event_present)
        return FALSE;
    ZeroMemory(record, sizeof(*record));
    record->Length = (sizeof(*record) + lstrlenA(source) + 4) & ~3UL;
    record->EventID = 12;
    record->RecordNumber = 17;
    record->TimeGenerated = event_stale ? 600 : 1000;
    lstrcpyA((char *)(record + 1), source);
    *used = record->Length;
    return TRUE;
}

static void WINAPI fake_clock(LPSYSTEMTIME clock)
{
    ZeroMemory(clock, sizeof(*clock));
    clock->wYear = 1970;
    clock->wMonth = clock->wDay = 1;
    clock->wMinute = 17;
}

static ULONGLONG WINAPI fake_ticks64(void) { return 20000; }

#define CreateFileA fake_file
#define OpenEventLogA fake_log
#define ReadEventLogA fake_read_log
#define CloseEventLog fake_close
#define GetSystemTime fake_clock
#ifdef TEST_RESTART_APPLY
#define real_fill_restart fixture_fill_restart
#define real_fill_agent fixture_fill_agent
#define real_fill_files fixture_fill_files
#define real_restart_boot fixture_restart_boot
#define real_prepare_restart_boot fixture_prepare_restart_boot
#define real_setup_boot_witness fixture_setup_boot_witness
#define real_setup_boot_unmarked fixture_setup_boot_unmarked
#define real_resolve fixture_resolve
#define main restart_port_main
#endif
unsigned long real_setup_boot_witness(const struct real_system *sys, int establish)
{
    (void)sys;
    if (establish && !boot_nonce)
        boot_nonce = ++boot_writes;
    return boot_nonce;
}

static int boot_unreadable;
int real_setup_boot_unmarked(void)
{
    return !boot_nonce && !boot_unreadable;
}

#ifndef TEST_RESTART_APPLY
#include "../setupreal.h"
enum setup_status real_registry_enumerate(void *ctx, const struct setup_object *map,
                                          unsigned index, struct setup_entry *entry)
{
    (void)ctx; (void)map; (void)index; (void)entry;
    return PORT_FAILURE;
}

/* setupfacts.c has its own fixture; here only its answer matters. */
void real_input_ports(void *ctx, setup_list list, int pointer, struct real_input_ports *out)
{
    (void)ctx;
    ZeroMemory(out, sizeof(*out));
    if (list != real_registry_enumerate || pointer || stock_keyboard < 0)
        return;
    out->read = 1;
    out->stock = (unsigned)stock_keyboard;
}
#endif

#ifndef TEST_BOOT_SOURCE
#define TEST_BOOT_SOURCE "../portboot.c"
#endif
#include TEST_BOOT_SOURCE
#ifndef TEST_RESTART_SOURCE
#define TEST_RESTART_SOURCE "../portrestart.c"
#endif
#include TEST_RESTART_SOURCE

#ifdef TEST_RESTART_APPLY
enum setup_status fixture_legacy_activation(const struct setup_object *function, DWORD tag, int timed)
{
    struct real_system sys;
    enum setup_status status;
    clear_restart(&sys, sizeof(sys));
    sys.os_major = 4;
    sys.os = OS_NT40;
    i2c_running = 1;
    rdc_config_tag = tag;
    status = restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI, function, timed, 0);
    rdc_config_tag = 0;
    i2c_running = 0;
    return status;
}
#endif

static BOOL WINAPI fake_module_info(HANDLE process, HMODULE module,
                                    struct module_information *info, DWORD size)
{
    (void)module; (void)size;
    if (handle_pid(process, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ) != AGENT_PID)
        return FALSE;
    info->base = (LPVOID)0x400000;
    info->size = 4096;
    return TRUE;
}

static LONG WINAPI fake_basic(HANDLE process, ULONG kind, PVOID buffer, ULONG size, PULONG returned)
{
    if (kind || size != 6 * sizeof(DWORD) ||
        handle_pid(process, PROCESS_QUERY_INFORMATION) != AGENT_PID)
        return -1;
    ZeroMemory(buffer, size);
    ((DWORD *)buffer)[1] = 0x1000;
    *returned = size;
    return 0;
}

static DWORD WINAPI fake_mapping(HANDLE process, LPCVOID base,
                                 PMEMORY_BASIC_INFORMATION info, DWORD length)
{
    if (!handle_pid(process, PROCESS_QUERY_INFORMATION) || base != (LPCVOID)0x400000 ||
        length != sizeof(*info))
        return 0;
    ZeroMemory(info, length);
    info->Type = MEM_IMAGE;
    info->AllocationBase = (LPVOID)base;
    return length;
}

static BOOL WINAPI fake_memory_read(HANDLE process, LPCVOID address, LPVOID buffer,
                                    DWORD length, LPDWORD read)
{
    const WCHAR *path = foreign_agent ? L"C:\\Other\\RDCHMON.EXE" : L"C:\\Windows\\RDCHID\\RDCHMON.EXE";
    if (handle_pid(process, PROCESS_VM_READ) != AGENT_PID)
        return FALSE;
    ZeroMemory(buffer, length);
    if (!native_agent && address != (LPCVOID)0x400000 && address != (LPCVOID)0x400080)
        return FALSE;
    if (address == (LPCVOID)0x1000 && length == 4 * sizeof(DWORD)) {
        ((DWORD *)buffer)[2] = 0x400000;
        ((DWORD *)buffer)[3] = 0x2000;
    } else if (address == (LPCVOID)0x2014 && length == sizeof(LIST_ENTRY)) {
        ((LIST_ENTRY *)buffer)->Flink = (LIST_ENTRY *)0x3008;
    } else if (address == (LPCVOID)0x3000 && length == sizeof(struct legacy_module)) {
        struct legacy_module *image = buffer;
        image->memory_order.Flink = (LIST_ENTRY *)0x2014;
        image->base = (const BYTE *)(wrong_main_base ? 0x500000 : 0x400000);
        image->path_length = image->path_capacity = (USHORT)(lstrlenW(path) * sizeof(WCHAR));
        image->path = (const WCHAR *)0x5000;
    } else if (address == (LPCVOID)0x5000 && length == lstrlenW(path) * sizeof(WCHAR)) {
        CopyMemory(buffer, path, length);
    } else if ((address == (LPCVOID)0x400000 || address == (LPCVOID)0x500000) &&
               length == sizeof(IMAGE_DOS_HEADER)) {
        agent_headers(buffer, NULL);
    } else if ((address == (LPCVOID)0x400080 || address == (LPCVOID)0x500080) &&
               length == sizeof(IMAGE_NT_HEADERS)) {
        agent_headers(NULL, buffer);
    } else
        return FALSE;
    *read = length;
    return TRUE;
}

void *real_resolve(const char *dll, const char *name, enum setup_os gate)
{
    (void)dll; (void)gate;
    if (!lstrcmpA(name, "NtQueryInformationProcess")) return (void *)fake_basic;
    if (!lstrcmpA(name, "EnumProcessModules")) return native_agent ? NULL : (void *)fake_modules;
    if (!lstrcmpA(name, "GetModuleFileNameExA")) return native_agent ? NULL : (void *)fake_path;
    if (!lstrcmpA(name, "GetModuleInformation")) return native_agent ? NULL : (void *)fake_module_info;
    if (!lstrcmpA(name, "GetMappedFileNameA")) return native_agent ? NULL : (void *)fake_mapped;
    /* The primary image name readers start with XP; the resolver gate keeps
     * them from NT 4.0 and earlier. */
    if (gate == OS_OTHER && gate_sys && gate_sys->os_major < 5 &&
        (!lstrcmpA(name, "QueryFullProcessImageNameA") || !lstrcmpA(name, "GetProcessImageFileNameA")))
        return NULL;
    if (!lstrcmpA(name, "QueryFullProcessImageNameA"))
        return no_full_image ? NULL : (void *)fake_full_image;
    if (!lstrcmpA(name, "GetProcessImageFileNameA")) return (void *)fake_image_file;
    if (!lstrcmpA(name, "GetTickCount64")) return (void *)fake_ticks64;
    if (!lstrcmpA(name, "CreateToolhelp32Snapshot")) return (void *)fake_snapshot;
    if (!lstrcmpA(name, "Process32First")) return (void *)fake_process_first;
    if (!lstrcmpA(name, "Process32Next")) return (void *)fake_process_next;
    if (!lstrcmpA(name, "Module32First")) return (void *)fake_snapshot_module;
    if (!lstrcmpA(name, "ProcessIdToSessionId")) return (void *)fake_session;
    return NULL;
}

static enum setup_status fake_inspect(void *ctx, const struct setup_object *object,
                                      struct setup_snapshot *image)
{
    (void)ctx; (void)object;
    ZeroMemory(image, sizeof(*image));
    image->presence = STATE_PRESENT;
    image->type = SETUP_BACKUP;
    return PORT_OK;
}

void real_fill_files(struct real_system *sys, struct setup_files_port *files)
{
    (void)sys;
    files->inspect = fake_inspect;
}

static int failures;
#define CHECK(name, cond) do { if (!(cond)) { puts("FAIL " name); ++failures; } } while (0)

static UINT WINAPI fake_raw_info(HANDLE device, UINT command, LPVOID path, PUINT chars)
{
    (void)command; (void)chars;
    return lstrlenA(lstrcpyA(path, device == (HANDLE)11 ? "Expected" : "Fallback"));
}

static BOOL WINAPI fake_open_interface(HDEVINFO set, PCSTR path, DWORD flags,
                                       PSP_DEVICE_INTERFACE_DATA data)
{
    (void)set; (void)flags;
    data->Reserved = lstrcmpA(path, "Expected") ? 32 : 31;
    return TRUE;
}

static BOOL WINAPI fake_detail(HDEVINFO set, PSP_DEVICE_INTERFACE_DATA interface_data,
                               PSP_DEVICE_INTERFACE_DETAIL_DATA_A path, DWORD size,
                               PDWORD needed, PSP_DEVINFO_DATA device_data)
{
    (void)set; (void)path; (void)size; (void)needed;
    device_data->DevInst = interface_data->Reserved;
    return TRUE;
}

static BOOL WINAPI fake_open_device(HDEVINFO set, PCSTR instance, HWND parent,
                                    DWORD flags, PSP_DEVINFO_DATA data)
{
    (void)set; (void)parent; (void)flags;
    data->DevInst = lstrcmpA(instance, "Recorded") ? 0 : 31;
    return TRUE;
}

static DWORD WINAPI fake_devnode_status(PULONG flags, PULONG problem, DWORD id, ULONG opts)
{
    (void)problem; (void)id; (void)opts;
    *flags = RDC_DN_STARTED;
    return 0;
}

#ifndef TEST_RESTART_APPLY
static void ps2_check(void)
{
    static const struct setup_object pointer = { OBJ_DEVICE, "PointerPort", "" };
    static const struct {
        const char *name;
        enum setup_verify what;
        int running, stock, endpoint, answer, keyboard;
        DWORD ports;
        int pointer;
        enum setup_status wanted;
    } cases[] = {
        { "PS/2 check boot with both ports", VERIFY_RDC_INPUT, 1, 0, 1, 1, 0, 3, 1, PORT_OK },
        { "PS/2 check boot of a PC without a pointer", VERIFY_RDC_INPUT, 1, 0, 1, 1, 0, 1, 0, PORT_OK },
        { "PS/2 check boot with the pointer lost", VERIFY_RDC_INPUT, 1, 0, 1, 1, 0, 1, 1, PORT_CONFLICT },
        { "PS/2 check boot without the keyboard", VERIFY_RDC_INPUT, 1, 0, 1, 1, 0, 2, 1, PORT_CONFLICT },
        { "PS/2 check boot with RDCPS2 stopped", VERIFY_RDC_INPUT, 0, 0, 1, 1, 0, 3, 1, PORT_CONFLICT },
        { "PS/2 check boot beside i8042prt", VERIFY_RDC_INPUT, 1, 1, 1, 1, 1, 3, 1, PORT_CONFLICT },
        { "PS/2 check boot without the control device", VERIFY_RDC_INPUT, 1, 0, 0, 1, 0, 3, 1, PORT_PENDING },
        { "PS/2 check boot with an answer without ports", VERIFY_RDC_INPUT, 1, 0, 1, 0, 0, 3, 1, PORT_FAILURE },
        { "stock check boot", VERIFY_STOCK_INPUT, 0, 1, 0, 1, 1, 0, 0, PORT_OK },
        { "stock check boot without its keyboard port", VERIFY_STOCK_INPUT, 0, 1, 0, 1, 0, 0, 0, PORT_CONFLICT },
        { "stock check boot with an unread map", VERIFY_STOCK_INPUT, 0, 1, 0, 1, -1, 0, 0, PORT_FAILURE },
        { "stock check boot with RDCPS2 running", VERIFY_STOCK_INPUT, 1, 1, 1, 1, 1, 3, 0, PORT_CONFLICT },
        { "stock check boot with i8042prt stopped", VERIFY_STOCK_INPUT, 0, 0, 0, 1, 1, 0, 0, PORT_CONFLICT }
    };
    struct real_system sys;
    unsigned i;
    clear_restart(&sys, sizeof(sys));
    sys.family = SETUP_NT34;
    sys.os_major = 4;
    sys.os = OS_NT40;
    ps2_case = 1;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        ps2_running = cases[i].running;
        stock_running = cases[i].stock;
        ps2_endpoint = cases[i].endpoint;
        ps2_short = !cases[i].answer;
        stock_keyboard = cases[i].keyboard;
        ps2_ports = cases[i].ports;
        /* The drivers answer, so an unattended check decides as well. */
        if (restart_verify(&sys, cases[i].what, CMP_PS2,
                           cases[i].pointer ? &pointer : NULL, 1, 0) != cases[i].wanted) {
            printf("FAIL %s\n", cases[i].name);
            ++failures;
        }
    }
    CHECK("PS/2 check of another component",
          restart_verify(&sys, VERIFY_RDC_INPUT, CMP_SMB, NULL, 1, 0) == PORT_FAILURE);
    sys.family = SETUP_NT_X86;
    CHECK("PS/2 check outside NT 3.1 to 4.0",
          restart_verify(&sys, VERIFY_RDC_INPUT, CMP_PS2, NULL, 1, 0) == PORT_FAILURE);
    ps2_case = 0;
}
#endif

int main(void)
{
    struct real_system sys;
    struct setup_restart_port port = { 0 };
    struct setup_request request = { 0 };
    struct running_agent agent;
    struct input_check check;
    struct raw_event event;
    struct setup_object object;
    struct setup_snapshot image = { STATE_PRESENT, SETUP_BACKUP, 0, { 0 } };
    struct setup_snapshot absent = { STATE_ABSENT, 0, 0, { 0 } };
    char wanted[] = "C:\\Windows\\RDCHID\\RDCHMON.EXE";
    int running;
    unsigned long boot, first = 0, control;

    clear_restart(&sys, sizeof(sys));
    sys.os_major = 4;
    sys.os = OS_NT40;
#ifndef TEST_RESTART_APPLY
    ps2_check();
#endif
    clear_restart(&object, sizeof(object));
    object.kind = OBJ_DEVICE;
    lstrcpyA(object.name, "\\Device\\Serial1");
    lstrcpyA(object.value, "COM2");
    CHECK("stopped serial driver fails the check boot",
          restart_verify(&sys, VERIFY_RDC_SERIAL, CMP_SERIAL, &object, 0, 1) == PORT_CONFLICT);
    serial_running = serial_present = 1;
    serial_state = RDCH_STATE_STOPPED;
    CHECK("idle serial driver reports no refusal",
          restart_verify(&sys, VERIFY_RDC_SERIAL, CMP_SERIAL, &object, 0, 1) == PORT_OK &&
          !sys.serial_refused[0]);
    serial_state = RDCH_STATE_DECLINED;
    serial_reason = RDCH_REASON_SERIAL_NO_ANSWER;
    CHECK("refused serial port is named and kept",
          restart_verify(&sys, VERIFY_RDC_SERIAL, CMP_SERIAL, &object, 0, 1) == PORT_OK &&
          !lstrcmpA(sys.serial_refused, "COM2"));
    serial_reply_short = 1;
    CHECK("an incomplete serial answer is no refusal",
          restart_verify(&sys, VERIFY_RDC_SERIAL, CMP_SERIAL, &object, 0, 1) == PORT_OK &&
          !sys.serial_refused[0]);
    serial_running = serial_present = serial_reply_short = 0;
    real_fill_restart(&sys, &port);
    sys.request = &request;
    request.mode = SETUP_PREVIEW;
    CHECK("empty preview does not establish a token",
          port.boot(&sys, &boot, &control) == PORT_OK && boot && control == 1 && !boot_writes);
    boot_unreadable = 1;
    CHECK("unreadable token holds a preview",
          port.boot(&sys, &boot, &control) == PORT_PENDING && !boot_writes);
    boot_unreadable = 0;
    sys.lock = (void *)1;
    CHECK("preview cannot prepare a token",
          port.prepare_boot && port.prepare_boot(&sys) == PORT_FAILURE && !boot_writes);
    request.mode = SETUP_INTERACTIVE;
    sys.lock = NULL;
    CHECK("preparation requires the Setup lock",
          port.prepare_boot && port.prepare_boot(&sys) == PORT_FAILURE && !boot_writes);
    sys.lock = (void *)1;
    CHECK("APPLY establishes a token",
          port.prepare_boot && port.prepare_boot(&sys) == PORT_OK && boot_writes == 1);
    CHECK("APPLY reuses the same boot token",
          port.prepare_boot && port.prepare_boot(&sys) == PORT_OK && boot_writes == 1);
    first = boot_nonce;
    request.mode = SETUP_PREVIEW;
    sys.lock = NULL;
    CHECK("legacy preview reads the same boot",
          port.boot(&sys, &boot, &control) == PORT_OK &&
          boot == first && control == 1 && boot_writes == 1);
    boot_nonce = 0; /* A new kernel session rebuilds the hardware hive. */
    CHECK("new boot stays without a token in preview",
          port.boot(&sys, &boot, &control) == PORT_OK && boot != first && boot_writes == 1);
    request.mode = SETUP_UNATTENDED;
    CHECK("a run that changes targets needs a token",
          port.boot(&sys, &boot, &control) == PORT_PENDING && boot_writes == 1);
    sys.lock = (void *)1;
    sys.os_major = 5;
    CHECK("NT 5 APPLY establishes a new boot token",
          port.prepare_boot && port.prepare_boot(&sys) == PORT_OK &&
          port.boot(&sys, &boot, &control) == PORT_OK &&
          boot != first && control == 1 && boot_writes == 2);
    first = boot;
    sys.os_major = 4;
    boot_nonce = 0; /* Deletion leaves the services in their old state. */
    request.mode = SETUP_PREVIEW;
    sys.lock = NULL;
    CHECK("deleted key stays absent in preview",
          port.boot(&sys, &boot, &control) == PORT_OK && boot != first && boot_writes == 2);
    request.mode = SETUP_INTERACTIVE;
    sys.lock = (void *)1;
    CHECK("APPLY replaces a deleted token",
          port.prepare_boot && port.prepare_boot(&sys) == PORT_OK &&
          port.boot(&sys, &boot, &control) == PORT_OK && boot != first && boot_writes == 3);
    clear_restart(&object, sizeof(object));
    object.kind = OBJ_DEVICE;
    lstrcpyA(object.name, "PLATI2C\\HID");
    platform_running = 1;
    CHECK("service state blocks stand-down while the platform service runs",
          port.verify(&sys, VERIFY_I2C_STOOD_DOWN, CMP_HIDI, &object, 0, 0) == PORT_CONFLICT);
    platform_running = 0;
    CHECK("service state blocks activation while the RDC service is stopped",
          port.verify(&sys, VERIFY_RDC_I2C, CMP_HIDI, &object, 0, 0) == PORT_CONFLICT);
    CHECK("service state blocks hand-back while the platform service is stopped",
          port.verify(&sys, VERIFY_PLATFORM_I2C, CMP_HIDI, &object, 0, 0) == PORT_CONFLICT);
    i2c_running = 1;
    CHECK("service state blocks release while the RDC service runs",
          port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI, &object, 0, 0) == PORT_CONFLICT);
    CHECK("live legacy I2C prerequisites", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                           &object, 0, 0) == PORT_OK);
    CHECK("legacy activation needs nobody at the PC", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                                       &object, 1, 0) == PORT_OK);
    rdc_config_tag = 23;
    CHECK("legacy activation with nonzero SCM Tag", restart_verify(&sys, VERIFY_RDC_I2C,
          CMP_HIDI, &object, 0, 0) == PORT_CONFLICT);
    rdc_config_tag = 0;
    platform_config_start = SERVICE_DEMAND_START;
    CHECK("legacy activation with enabled SCM Start", restart_verify(&sys, VERIFY_RDC_I2C,
          CMP_HIDI, &object, 0, 0) == PORT_CONFLICT);
    platform_config_start = SERVICE_DISABLED;
    platform_registry_start = SERVICE_DEMAND_START;
    CHECK("legacy activation with enabled registry Start", restart_verify(&sys, VERIFY_RDC_I2C,
          CMP_HIDI, &object, 0, 0) == PORT_CONFLICT);
    platform_registry_start = SERVICE_DISABLED;
    platform_absent = 1;
    CHECK("legacy activation with absent plathidi", restart_verify(&sys, VERIFY_RDC_I2C,
          CMP_HIDI, &object, 0, 0) == PORT_OK);
    platform_absent = 0;
    wrong_image = 1;
    CHECK("running legacy I2C wrong image", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                           &object, 1, 1) == PORT_CONFLICT);
    wrong_image = 0;
    extra_dependency = 1;
    CHECK("running legacy I2C extra dependency", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                                &object, 0, 0) == PORT_CONFLICT);
    extra_dependency = 0;
    wrong_endpoint = 1;
    CHECK("running legacy I2C wrong endpoint", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                              &object, 1, 1) == PORT_CONFLICT);
    wrong_endpoint = 0;
    independent = 0;
    CHECK("missing independent keyboard", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                          &object, 0, 0) == PORT_PENDING);
    independent = 1;
    ps2_case = 1;
    CHECK("legacy I2C without any controller driver", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                                     &object, 0, 0) == PORT_PENDING);
    ps2_running = 1;
    CHECK("legacy I2C beside RDCPS2", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                     &object, 0, 0) == PORT_OK);
    ps2_running = ps2_case = 0;
    bus_gone = 1;
    i2c_running = 0;
    CHECK("a registered RDCHIDI without its bus driver", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                                       &object, 0, 0) == PORT_OK);
    bus_gone = 0;
    bus_stopped = 1;
    CHECK("a bus driver that did not start", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                            &object, 0, 0) == PORT_CONFLICT);
    bus_stopped = 0;
    i2c_running = 1;
    bus_starting = 1;
    CHECK("a bus driver that is still starting", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                                &object, 0, 0) == PORT_PENDING);
    bus_starting = 2;
    CHECK("a bus driver without a status", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                          &object, 0, 0) == PORT_FAILURE);
    bus_starting = i2c_running = 0;
    CHECK("a stopped RDCHIDI beside its bus driver", restart_verify(&sys, VERIFY_RDC_I2C, CMP_HIDI,
                                                                    &object, 0, 0) == PORT_CONFLICT);
    i2c_running = 1;
    i2c_running = 0;
    real_fill_restart(&sys, &port);
    CHECK("legacy released I2C", port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI,
                                             &object, 0, 0) == PORT_OK);
    i2c_running = 1;
    CHECK("legacy release with running RDCHIDI", port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI,
                                                            &object, 0, 0) == PORT_CONFLICT);
    i2c_running = 0;
    platform_running = 1;
    CHECK("legacy release with running plathidi", port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI,
                                                             &object, 0, 0) == PORT_CONFLICT);
    platform_running = 0;
    platform_config_start = SERVICE_DEMAND_START;
    CHECK("legacy release with enabled SCM Start", port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI,
                                                               &object, 0, 0) == PORT_CONFLICT);
    platform_config_start = SERVICE_DISABLED;
    platform_registry_start = SERVICE_DEMAND_START;
    CHECK("legacy release with enabled registry Start", port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI,
                                                                    &object, 0, 0) == PORT_CONFLICT);
    platform_registry_start = SERVICE_DISABLED;
    platform_registry_type = REG_BINARY;
    CHECK("legacy release with untyped registry Start", port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI,
                                                                    &object, 0, 0) == PORT_CONFLICT);
    platform_registry_type = REG_DWORD;
    platform_absent = 1;
    CHECK("legacy release with absent plathidi", port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI,
                                                            &object, 0, 0) == PORT_OK);
    platform_absent = 0;
    lstrcpyA(object.name, "Other");
    CHECK("legacy release with wrong function", port.verify(&sys, VERIFY_RELEASED_I2C, CMP_HIDI,
                                                           &object, 0, 0) == PORT_CONFLICT);
    sys.os_major = 6;
    CHECK("missing boot event", real_restart_boot(&sys, &boot, &control) == PORT_PENDING);
    event_present = 1;
    CHECK("current boot event", real_restart_boot(&sys, &first, &control) == PORT_OK &&
                               first && control == 1);
    CHECK("stable boot token", real_restart_boot(&sys, &boot, &control) == PORT_OK && first == boot);
    event_stale = 1;
    CHECK("stale boot event", real_restart_boot(&sys, &boot, &control) == PORT_PENDING);

    clear_restart(&check, sizeof(check));
    clear_restart(&event, sizeof(event));
    check.info = fake_raw_info;
    check.open_interface = fake_open_interface;
    check.detail = fake_detail;
    check.open_device = fake_open_device;
    check.status = fake_devnode_status;
    check.instance = "Recorded";
    check.type_mask = 1UL << RDC_RAW_MOUSE;
    event.type = RDC_RAW_MOUSE;
    event.size = sizeof(event);
    event.data.mouse.x = 1;
    event.device = (HANDLE)12;
    CHECK("fallback Raw Input", !recorded_activity(&check, &event, sizeof(event)));
    event.device = (HANDLE)11;
    CHECK("recorded Raw Input", recorded_activity(&check, &event, sizeof(event)));
    event.data.mouse.x = 0;
    CHECK("empty Raw Input", !recorded_activity(&check, &event, sizeof(event)));

    gate_sys = &sys;
    sys.os_major = 4;
    unreadable = 1;
    CHECK("unrelated PSAPI process", find_agent(&sys, wanted, &agent, 0) == PORT_OK &&
                                     !agent.process && !process_opens);
    singleton_present = 1;
    CHECK("singleton without window", find_agent(&sys, wanted, &agent, 0) == PORT_PENDING);
    window_present = 1;
    CHECK("unreadable PSAPI agent", find_agent(&sys, wanted, &agent, 0) == PORT_PENDING);
    unreadable = 0;
    CHECK("inspectable PSAPI agent", find_agent(&sys, wanted, &agent, 0) == PORT_OK &&
                                    agent.process && agent.size == 4096);
    if (agent.process)
        CloseHandle(agent.process);
    clear_restart(&object, sizeof(object));
    object.kind = OBJ_PROCESS;
    lstrcpyA(object.name, AGENT_FILE);
    lstrcpyA(sys.system_root, "C:\\Windows");
    foreign_agent = 1;
    CHECK("foreign agent left alone", apply_agent(&sys, &object, &image, &absent, &absent) ==
                                     PORT_PENDING && !close_posts && !terminations);
    foreign_agent = 0;
    graceful_exit = 1;
    stale_headers = 1;
    CHECK("an NT 4.0 monitor with other headers stays pending",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING &&
          !close_posts && !terminations && !agent_exited);
    stale_headers = 0;
    CHECK("NT 4.0 observation offers the stop of a running monitor",
          read_agent(&sys, &running) == PORT_OK && running);
    CHECK("a monitor that started since the plan is stopped",
          apply_agent(&sys, &object, &image, &absent, &absent) == PORT_OK &&
          close_posts == 1 && !terminations && agent_exited);
    agent_exited = close_posts = grace_waited = 0;
    CHECK("gentle stop on NT 4.0",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_OK &&
          close_posts == 1 && !terminations && agent_exited);
    graceful_exit = agent_exited = 0;
    close_posts = grace_waited = 0;
    window_present = singleton_present = 0;
    CHECK("absent agent", apply_agent(&sys, &object, &image, &image, &absent) ==
                          PORT_OK && !close_posts && !terminations && !write_probes);
    sys.terminal_server = 1;
    CHECK("an unmapped image on Terminal Server is absent",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_OK && write_probes == 1);
    image_in_use = 1;
    CHECK("another Terminal Server session's mapping holds the stop",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING);
    CHECK("another Terminal Server session's mapping holds the observation",
          read_agent(&sys, &running) == PORT_PENDING && !running);
    image_in_use = 0;
    sys.terminal_server = -1;
    image_in_use = 1;
    CHECK("an unreadable Terminal Server state holds the stop",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING);
    image_in_use = 0;
    sys.terminal_server = 0;

    sys.os_major = 6;
    sys.arch = ARCH_AMD64;
    window_present = singleton_present = 1;
    foreign_agent = 1;
    CHECK("foreign Tool Help agent left alone", apply_agent(&sys, &object, &image, &absent, &absent) ==
          PORT_OK && !close_posts && !terminations);
    foreign_agent = 0;
    loader_foreign = 1;
    CHECK("a Tool Help record naming another path over the installed image stays pending",
          apply_agent(&sys, &object, &image, &absent, &absent) == PORT_PENDING && !close_posts);
    loader_foreign = 0;
    mapped_foreign = 1;
    CHECK("a loader path over another mapped image stays pending",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING &&
          !close_posts && !terminations);
    CHECK("observation of a monitor mapping another image stays pending",
          read_agent(&sys, &running) == PORT_PENDING && !running);
    mapped_foreign = 0;
    primary_foreign = 1;
    CHECK("a foreign primary image with a mapping of the installed file stays pending",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING &&
          !close_posts && !terminations);
    CHECK("observation of a foreign primary image stays pending",
          read_agent(&sys, &running) == PORT_PENDING && !running);
    primary_foreign = 0;
    stale_headers = 1;
    CHECK("a mapped image with other headers stays pending",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING &&
          !close_posts && !terminations);
    CHECK("observation of a mapped image with other headers stays pending",
          read_agent(&sys, &running) == PORT_PENDING && !running);
    stale_headers = 0;
    CHECK("observation of a bound monitor", read_agent(&sys, &running) == PORT_OK && running);
    graceful_exit = 1;
    CHECK("gentle agent stop", apply_agent(&sys, &object, &image, &image, &absent) ==
                               PORT_OK && close_posts == 1 && !terminations && agent_exited &&
                               grace_waited >= RDCHMON_CLOSE_MS + RDCHMON_RELEASE_MS);
    agent_exited = 0;
    close_posts = grace_waited = 0;
    no_full_image = 1;
    CHECK("the PSAPI primary image name binds the stop",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_OK &&
          close_posts == 1 && agent_exited);
    agent_exited = 0;
    close_posts = 0;
    primary_foreign = 1;
    CHECK("the PSAPI primary image name of another file holds the stop",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING && !close_posts);
    primary_foreign = no_full_image = 0;
    exit_code = RDCHMON_EXIT_INPUT_OWED;
    CHECK("an exit with input owed is held for a restart",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_DEFERRED &&
          close_posts == 1 && !terminations && agent_exited);
    agent_exited = 0;
    close_posts = 0;
    exit_code = 0;
    CHECK("an exit without the release code is held for a restart",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_DEFERRED &&
          close_posts == 1 && agent_exited);
    agent_exited = graceful_exit = 0;
    exit_code = RDCHMON_EXIT_RELEASED;
    close_posts = grace_waited = 0;
    CHECK("a window kept after the grace time is held",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_DEFERRED &&
          close_posts == 1 && !terminations && !agent_exited &&
          grace_waited >= RDCHMON_CLOSE_MS + RDCHMON_RELEASE_MS);
    close_posts = grace_waited = 0;
    release_marked = force_exit = 1;
    CHECK("forced agent stop after grace",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_OK &&
          close_posts == 1 && terminations == 1 && agent_exited &&
          grace_waited >= RDCHMON_CLOSE_MS + RDCHMON_RELEASE_MS);
    agent_exited = force_exit = 0;
    close_posts = terminations = 0;
    CHECK("agent still running", apply_agent(&sys, &object, &image, &image, &absent) ==
                                 PORT_DEFERRED && close_posts == 1 && terminations == 1 && !agent_exited);
    close_posts = terminations = 0;
    window_released = 1;
    CHECK("a release mark on a window no longer owned is held",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_DEFERRED &&
          close_posts == 1 && !terminations && !agent_exited);
    release_marked = 0;
    close_posts = 0;
    CHECK("a window ended without the release mark is held",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_DEFERRED &&
          close_posts == 1 && !terminations && !agent_exited);
    window_released = 0;
    close_posts = 0;
    graceful_exit = replacement_agent = 1;
    CHECK("replacement agent still running", apply_agent(&sys, &object, &image, &image, &absent) ==
          PORT_PENDING && close_posts == 1 && !terminations && !agent_exited);
    graceful_exit = 0;
    close_posts = 0;
    session_agent = 1;
    graceful_exit = 1;
    CHECK("another session's installed image holds the stop",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING &&
          !close_posts && !terminations && !agent_exited);
    CHECK("another session's installed image holds the observation",
          read_agent(&sys, &running) == PORT_PENDING && !running);
    session_agent = 3;
    CHECK("an unqualified process of another session holds the stop",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING && !close_posts);
    session_agent = 2;
    CHECK("owned x86 agent on x64 beside another session's other image",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_OK &&
          close_posts == 1 && !terminations && agent_exited);
    session_agent = 1;
    CHECK("removal beside another session's installed image stays pending",
          apply_agent(&sys, &object, &image, &absent, &absent) == PORT_PENDING && !terminations);
    session_agent = 0;
    graceful_exit = agent_exited = 0;
    close_posts = 0;
    window_present = 0;
    windowless = 1;
    grace_waited = 0;
    CHECK("a monitor without its window here stays pending",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_PENDING &&
          !close_posts && !terminations && !agent_exited && !grace_waited);
    windowless = 0;
    window_present = 1;

    /* What a removal by the 2000 to 7 Setup asks of the status program. */
    graceful_exit = 1;
    foreign_agent = 1;
    CHECK("a removal leaves another copy running",
          real_stop_status(&sys) == 0 && !close_posts && !terminations && !agent_exited);
    foreign_agent = 0;
    CHECK("a removal ends the installed one",
          real_stop_status(&sys) == 1 && close_posts == 1 && agent_exited);
    agent_exited = 0;
    close_posts = 0;
    session_agent = 1;
    CHECK("another session's runs on, the one here ends",
          real_stop_status(&sys) == -1 && close_posts == 1 && agent_exited);
    agent_exited = graceful_exit = 0;
    close_posts = 0;
    window_present = 0;
    CHECK("another session's alone runs on",
          real_stop_status(&sys) == -1 && !close_posts && !terminations);
    session_agent = 0;
    CHECK("none runs", real_stop_status(&sys) == 0 && !close_posts);
    windowless = 1;
    CHECK("one without its window here runs on",
          real_stop_status(&sys) == -1 && !close_posts && !terminations);
    windowless = 0;
    window_present = 1;

    sys.os_major = 3;
    sys.os = OS_NT31;
    sys.arch = ARCH_X86;
    native_agent = 1;
    sys.os = OS_NT351;
    CHECK("NT 3.51 without PSAPI uses the loader record",
          find_agent(&sys, wanted, &agent, 0) == PORT_OK && agent.process);
    if (agent.process)
        CloseHandle(agent.process);
    sys.os = OS_NT40;
    CHECK("NT 4.0 without PSAPI uses the loader record",
          find_agent(&sys, wanted, &agent, 0) == PORT_OK && agent.process);
    if (agent.process)
        CloseHandle(agent.process);
    sys.os = OS_NT31;
    sys.arch = ARCH_UNKNOWN;
    CHECK("missing PSAPI on unknown architecture stays pending",
          find_agent(&sys, wanted, &agent, 0) == PORT_PENDING && !agent.process);
    if (agent.process)
        CloseHandle(agent.process);
    sys.arch = ARCH_X86;
    foreign_agent = 1;
    CHECK("foreign NT 3.1 image left alone", apply_agent(&sys, &object, &image, &absent, &absent) ==
          PORT_PENDING && !close_posts && !terminations);
    foreign_agent = 0;
    wrong_main_base = 1;
    CHECK("loader entry must be the main image",
          find_agent(&sys, wanted, &agent, 0) == PORT_PENDING && !agent.process);
    if (agent.process)
        CloseHandle(agent.process);
    wrong_main_base = 0;
    CHECK("owned NT 3.1 loader record", find_agent(&sys, wanted, &agent, 0) == PORT_OK &&
          agent.process && agent.size == 4096);
    if (agent.process)
        CloseHandle(agent.process);
    graceful_exit = 1;
    stale_headers = 1;
    CHECK("NT 3.1 observation of other headers stays pending",
          read_agent(&sys, &running) == PORT_PENDING && !running);
    stale_headers = 0;
    CHECK("NT 3.1 observation offers the stop of a running monitor",
          read_agent(&sys, &running) == PORT_OK && running);
    CHECK("gentle stop on NT 3.1",
          apply_agent(&sys, &object, &image, &image, &absent) == PORT_OK &&
          close_posts == 1 && !terminations && agent_exited);
    graceful_exit = agent_exited = 0;
    if (!failures)
        puts("Restart port fixtures passed");
    return failures != 0;
}
