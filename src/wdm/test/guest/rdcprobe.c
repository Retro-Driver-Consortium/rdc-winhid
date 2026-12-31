/* SPDX-License-Identifier: GPL-2.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "../../../include/rdctctl.h"
#include "../../../include/rdchctl.h"
#include "../../../include/rdchdiag.h"
#include "../../../core/status/rdchlive.h"

/* Microsoft Learn: HIDD_ATTRIBUTES and HIDP_CAPS ("Syntax").
 * Only the layout and the exported user-mode ABI are needed. */
typedef struct {
    ULONG size;
    USHORT vid, pid, version;
} HID_ATTRIBUTES;

typedef struct {
    USHORT usage, page, input_bytes, output_bytes, feature_bytes;
    USHORT reserved[17];
    USHORT links, input_buttons, input_values, input_indices;
    USHORT output_buttons, output_values, output_indices;
    USHORT feature_buttons, feature_values, feature_indices;
} HID_CAPS;

/* Microsoft Learn: SP_DEVICE_INTERFACE_DATA and
 * SP_DEVICE_INTERFACE_DETAIL_DATA_A ("Syntax" and "Remarks"). */
typedef struct {
    DWORD size;
    GUID interface_class;
    DWORD flags;
    DWORD reserved; /* ULONG_PTR on x86 */
} DEVICE_INTERFACE;

#pragma pack(push, 1)
typedef struct {
    DWORD size;
    char path[1];
} DEVICE_DETAIL;
#pragma pack(pop)

#define PRESENT_INTERFACES (0x02 | 0x10) /* DIGCF_PRESENT | DIGCF_DEVICEINTERFACE */
#define HIDP_SUCCESS 0x00110000L
#define TEST_VID 0x1209

typedef VOID (WINAPI *GET_GUID)(GUID *);
typedef BOOLEAN (WINAPI *GET_ATTRIBUTES)(HANDLE, HID_ATTRIBUTES *);
typedef BOOLEAN (WINAPI *GET_PREPARSED)(HANDLE, void **);
typedef BOOLEAN (WINAPI *FREE_PREPARSED)(void *);
typedef LONG (WINAPI *GET_CAPS)(void *, HID_CAPS *);
typedef HANDLE (WINAPI *GET_DEVICES)(const GUID *, LPCSTR, HWND, DWORD);
typedef BOOL (WINAPI *ENUM_INTERFACE)(HANDLE, void *, const GUID *, DWORD,
                                      DEVICE_INTERFACE *);
typedef BOOL (WINAPI *GET_DETAIL)(HANDLE, DEVICE_INTERFACE *, DEVICE_DETAIL *,
                                   DWORD, DWORD *, void *);
typedef BOOL (WINAPI *DESTROY_DEVICES)(HANDLE);

typedef struct {
    GET_GUID get_guid;
    GET_ATTRIBUTES get_attributes;
    GET_PREPARSED get_preparsed;
    FREE_PREPARSED free_preparsed;
    GET_CAPS get_caps;
    GET_DEVICES get_devices;
    ENUM_INTERFACE enum_interface;
    GET_DETAIL get_detail;
    DESTROY_DEVICES destroy_devices;
} HID_API;

#define LOAD_PROC(api, module, type, member, name) \
    (((api)->member = (type)GetProcAddress(module, name)) != NULL)

static int load_api(HID_API *api, HMODULE hid, HMODULE setup)
{
    return LOAD_PROC(api, hid, GET_GUID, get_guid, "HidD_GetHidGuid") &&
           LOAD_PROC(api, hid, GET_ATTRIBUTES, get_attributes, "HidD_GetAttributes") &&
           LOAD_PROC(api, hid, GET_PREPARSED, get_preparsed, "HidD_GetPreparsedData") &&
           LOAD_PROC(api, hid, FREE_PREPARSED, free_preparsed, "HidD_FreePreparsedData") &&
           LOAD_PROC(api, hid, GET_CAPS, get_caps, "HidP_GetCaps") &&
           LOAD_PROC(api, setup, GET_DEVICES, get_devices, "SetupDiGetClassDevsA") &&
           LOAD_PROC(api, setup, ENUM_INTERFACE, enum_interface, "SetupDiEnumDeviceInterfaces") &&
           LOAD_PROC(api, setup, GET_DETAIL, get_detail, "SetupDiGetDeviceInterfaceDetailA") &&
           LOAD_PROC(api, setup, DESTROY_DEVICES, destroy_devices, "SetupDiDestroyDeviceInfoList");
}

static int read_interface(FILE *log, const HID_API *api, DWORD index,
                          const char *path, unsigned int *found)
{
    HID_ATTRIBUTES attr;
    HID_CAPS caps = { 0 };
    HANDLE device;
    void *preparsed;
    LONG status = 0;
    DWORD caps_error = 0;
    int caps_ok = 0;

    /* Access 0 also opens mouse and keyboard collections held by Windows. */
    device = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    if (device == INVALID_HANDLE_VALUE) {
        fprintf(log, "HID %lu VID=? PID=? UsagePage=? Usage=? open_error=%lu path=%s\n",
                index, GetLastError(), path);
        return 1;
    }

    attr.size = sizeof(attr);
    if (!api->get_attributes(device, &attr)) {
        fprintf(log, "HID %lu VID=? PID=? UsagePage=? Usage=? attributes_error=%lu path=%s\n",
                index, GetLastError(), path);
        CloseHandle(device);
        return 1;
    }
    if (api->get_preparsed(device, &preparsed)) {
        status = api->get_caps(preparsed, &caps);
        caps_ok = status == HIDP_SUCCESS;
        api->free_preparsed(preparsed);
    } else {
        caps_error = GetLastError();
    }
    CloseHandle(device);

    fprintf(log, "HID %lu VID=%04X PID=%04X", index, attr.vid, attr.pid);
    if (caps_ok) {
        fprintf(log, " UsagePage=%04X Usage=%04X\n", caps.page, caps.usage);
    } else {
        fprintf(log, " UsagePage=? Usage=? caps_status=%08lX preparsed_error=%lu path=%s\n",
                (unsigned long)status, caps_error, path);
    }

    if (attr.vid != TEST_VID)
        return 1;

    ++*found;
    fprintf(log, "caps VID=%04X PID=%04X Version=%04X",
            attr.vid, attr.pid, attr.version);
    if (caps_ok) {
        fprintf(log, " UsagePage=%04X Usage=%04X InputReportByteLength=%u"
                " OutputReportByteLength=%u FeatureReportByteLength=%u"
                " NumberLinkCollectionNodes=%u NumberInputButtonCaps=%u"
                " NumberInputValueCaps=%u NumberFeatureValueCaps=%u",
                caps.page, caps.usage, caps.input_bytes, caps.output_bytes,
                caps.feature_bytes, caps.links, caps.input_buttons,
                caps.input_values, caps.feature_values);
    }
    fprintf(log, "\npath %s\n", path);
    return caps_ok;
}

static int enumerate_interfaces(FILE *log, const HID_API *api,
                                unsigned int *found)
{
    GUID guid;
    HANDLE devices;
    DEVICE_INTERFACE iface;
    DEVICE_DETAIL *detail;
    DWORD index, size, error;
    int ok = 1;

    api->get_guid(&guid);
    devices = api->get_devices(&guid, NULL, NULL, PRESENT_INTERFACES);
    if (devices == INVALID_HANDLE_VALUE) {
        fprintf(log, "SetupDiGetClassDevsA error=%lu\n", GetLastError());
        return 0;
    }

    for (index = 0; ; ++index) {
        iface.size = sizeof(iface);
        if (!api->enum_interface(devices, NULL, &guid, index, &iface)) {
            error = GetLastError();
            if (error != ERROR_NO_MORE_ITEMS) {
                fprintf(log, "SetupDiEnumDeviceInterfaces error=%lu\n", error);
                ok = 0;
            }
            break;
        }

        size = 0;
        api->get_detail(devices, &iface, NULL, 0, &size, NULL);
        error = GetLastError();
        if (error != ERROR_INSUFFICIENT_BUFFER || size < sizeof(*detail)) {
            fprintf(log, "HID %lu VID=? PID=? UsagePage=? Usage=? detail_size_error=%lu\n",
                    index, error);
            ok = 0;
            continue;
        }
        detail = malloc(size);
        if (!detail) {
            fprintf(log, "HID %lu VID=? PID=? UsagePage=? Usage=? allocation_failed\n",
                    index);
            ok = 0;
            break;
        }
        detail->size = sizeof(*detail);
        if (!api->get_detail(devices, &iface, detail, size, NULL, NULL)) {
            fprintf(log, "HID %lu VID=? PID=? UsagePage=? Usage=? detail_error=%lu\n",
                    index, GetLastError());
            ok = 0;
        } else if (!read_interface(log, api, index, detail->path, found)) {
            ok = 0;
        }
        free(detail);
    }
    api->destroy_devices(devices);
    return ok;
}

static int read_caps(FILE *log)
{
    HMODULE hid, setup;
    HID_API api;
    unsigned int found = 0;
    int ok = 0;

    hid = LoadLibraryA("hid.dll");
    setup = LoadLibraryA("setupapi.dll");
    if (!hid || !setup || !load_api(&api, hid, setup))
        fprintf(log, "error loading HID or SetupAPI functions\n");
    else
        ok = enumerate_interfaces(log, &api, &found);
    if (setup)
        FreeLibrary(setup);
    if (hid)
        FreeLibrary(hid);
    fprintf(log, "RESULT rdcprobe caps found %u\n", found);
    return ok;
}

#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif

static FILE *test_log;
static DWORD test_start, test_ms;
static DWORD escape_start;
static int escape_held, move_logged, last_x, last_y;
static const char window_class[] = "rdcprobe";
static HANDLE hold_device = INVALID_HANDLE_VALUE;
#define HOLD_SAMPLE_GAP 750
static DWORD hold_limit, hold_start, hold_sample;
static USHORT hold_id, hold_event, hold_x, hold_y, hold_slop;
static int hold_tracking, hold_enabled, hold_reached;

static void sample_hold(void);
static void record_hold(DWORD ticks, int right);
static HANDLE open_hold_device(void);

static int check_hold(const char *path, int right)
{
    const char *const buttons[] = {
        "WM_LBUTTONDOWN", "WM_LBUTTONUP", "WM_RBUTTONDOWN", "WM_RBUTTONUP",
        "WM_MBUTTONDOWN", "WM_MBUTTONUP"
    };
    FILE *log = fopen(path, "r");
    unsigned next = right ? 2 : 0;
    unsigned count = 0;
    char line[128], event[32];
    unsigned long ticks, duration, threshold, evidence_at = 0;
    int ok = 1, evidence = 0;
    if (!log) {
        perror(path);
        return 1;
    }
    while (fgets(line, sizeof(line), log)) {
        unsigned i;
        if (sscanf(line, "%lu %31s", &ticks, event) != 2) continue;
        if (!strcmp(event, "hold-duration")) {
            evidence = sscanf(line, "%lu %31s %lu %lu", &ticks, event, &duration, &threshold) == 4 &&
                       threshold >= 200 && threshold <= 5000 && duration >= threshold;
            evidence_at = ticks;
            continue;
        }
        for (i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
            if (!strcmp(event, buttons[i])) {
                if (count >= 2 || i != next + count) ok = 0;
                if (!count && (!evidence || evidence_at != ticks)) ok = 0;
                count++;
                break;
            }
        }
    }
    if (ferror(log) || count != 2) ok = 0;
    fclose(log);
    printf("RESULT rdcprobe hold %s %s\n", right ? "right" : "left", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

static const char *key_name(WPARAM key)
{
    switch (key) {
    case VK_CONTROL: return "VK_CONTROL";
    case VK_MENU: return "VK_MENU";
    case VK_SHIFT: return "VK_SHIFT";
    case VK_TAB: return "VK_TAB";
    case VK_LWIN: return "VK_LWIN";
    case VK_ESCAPE: return "VK_ESCAPE";
    case VK_LEFT: return "VK_LEFT";
    case VK_RIGHT: return "VK_RIGHT";
    }
    return NULL;
}

static LRESULT CALLBACK test_window(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    DWORD ticks = GetTickCount() - test_start;
    const char *event;
    const char *key;
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    int dx, dy;

    if (!test_log) return DefWindowProcA(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_LBUTTONDOWN:
        if (hold_device != INVALID_HANDLE_VALUE) record_hold(ticks, 0);
        event = "WM_LBUTTONDOWN";
        break;
    case WM_LBUTTONUP: event = "WM_LBUTTONUP"; break;
    case WM_RBUTTONDOWN:
        if (hold_device != INVALID_HANDLE_VALUE) record_hold(ticks, 1);
        event = "WM_RBUTTONDOWN";
        break;
    case WM_RBUTTONUP: event = "WM_RBUTTONUP"; break;
    case WM_MBUTTONDOWN: event = "WM_MBUTTONDOWN"; break;
    case WM_MBUTTONUP: event = "WM_MBUTTONUP"; break;
    case WM_MOUSEMOVE:
        dx = abs(x - last_x);
        dy = abs(y - last_y);
        if (move_logged && dx <= 8 && dy <= 8 && dx * dx + dy * dy <= 64)
            return 0;
        move_logged = 1;
        last_x = x;
        last_y = y;
        event = "WM_MOUSEMOVE";
        break;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        fprintf(test_log, "%lu %s %d %u\n", ticks,
                msg == WM_MOUSEWHEEL ? "WM_MOUSEWHEEL" : "WM_MOUSEHWHEEL",
                (short)HIWORD(wp), (unsigned)LOWORD(wp));
        return 0;
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        /* Alt combinations may arrive as system key messages. */
        key = key_name(wp);
        if (key)
            fprintf(test_log, "%lu %s %s\n", ticks,
                    msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN ?
                    "WM_KEYDOWN" : "WM_KEYUP", key);
        return DefWindowProcA(hwnd, msg, wp, lp);
    case WM_TIMER:
        if (hold_device != INVALID_HANDLE_VALUE) sample_hold();
        if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
            if (!escape_held) {
                escape_held = 1;
                escape_start = ticks;
            }
        } else {
            escape_held = 0;
        }
        if (ticks >= test_ms || (escape_held && ticks - escape_start >= 2000))
            DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }

    fprintf(test_log, "%lu %s %d %d\n", ticks, event, x, y);
    return 0;
}

static int test_input(FILE *log, DWORD seconds)
{
    WNDCLASSA wc;
    HWND window;
    MSG msg;
    BOOL result;

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = test_window;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = window_class;
    if (!RegisterClassA(&wc)) {
        fprintf(log, "RegisterClassA error=%lu\n", GetLastError());
        return 0;
    }

    test_ms = seconds * 1000;
    test_start = GetTickCount();
    window = CreateWindowExA(WS_EX_TOPMOST, window_class, window_class,
                             WS_POPUP, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                             GetSystemMetrics(SM_CYSCREEN), NULL, NULL,
                             wc.hInstance, NULL);
    if (!window) {
        fprintf(log, "CreateWindowExA error=%lu\n", GetLastError());
        return 0;
    }

    test_start = GetTickCount();
    if (!SetTimer(window, 1, 50, NULL)) {
        fprintf(log, "SetTimer error=%lu\n", GetLastError());
        DestroyWindow(window);
        return 0;
    }
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    if (fputs("ready\n", log) == EOF || fflush(log) != 0) {
        DestroyWindow(window);
        return 0;
    }
    test_log = log;
    while ((result = GetMessageA(&msg, NULL, 0, 0)) > 0)
        DispatchMessageA(&msg);

    if (result == -1) {
        fprintf(log, "GetMessageA error=%lu\n", GetLastError());
        DestroyWindow(window);
    }
    fprintf(log, "end %lu\n", GetTickCount() - test_start);
    return result == 0 && fputs("done\n", log) != EOF;
}

/* The control and troubleshooting output and error strings are drafts. */
typedef struct {
    struct rdctctl_header hdr;
    union {
        struct tw_info info;
        struct tw_cmd cmd;
        struct tw_touch contacts;
    } data;
} CONTROL_PACKET;

static int control_request(HANDLE device, DWORD code, unsigned index,
                           CONTROL_PACKET *packet, DWORD in, DWORD out)
{
    DWORD used;
    packet->hdr.size = sizeof(packet->hdr);
    packet->hdr.version = RDCTCTL_VERSION;
    packet->hdr.index = index;
    packet->hdr.result = 0xA5A5A5A5UL;
    if (!DeviceIoControl(device, code, packet, sizeof(packet->hdr) + in,
                         packet, sizeof(packet->hdr) + out, &used, NULL))
        return 0;
    if (used != sizeof(packet->hdr) + out || packet->hdr.result ||
        packet->hdr.size != sizeof(packet->hdr) ||
        packet->hdr.version != RDCTCTL_VERSION || packet->hdr.index != index) {
        SetLastError(ERROR_INVALID_DATA);
        return 0;
    }
    return 1;
}

/* Carry each down ID's first eligible sample through consecutive polls.
 * A contact down in the baseline is ineligible until it disappears.
 */
static int held_sample(const struct tw_touch *previous, const struct tw_touch *current,
                       DWORD since[TW_MAXTOUCH], DWORD now, int armed)
{
    DWORD next[TW_MAXTOUCH];
    unsigned i, j;
    int held = 0;
    for (i = 0; i < current->n; i++) {
        next[i] = 0xFFFFFFFFUL;
        if (!armed || !(current->p[i].flags & TWT_DOWN)) continue;
        next[i] = now;
        if (previous) {
            for (j = 0; j < previous->n; j++) {
                if ((previous->p[j].flags & TWT_DOWN) && previous->p[j].id == current->p[i].id) {
                    next[i] = since[j];
                    break;
                }
            }
        }
        if (next[i] != 0xFFFFFFFFUL && now - next[i] >= 500) held = 1;
    }
    memcpy(since, next, current->n * sizeof(next[0]));
    return held;
}

/* STATUS_NO_SUCH_DEVICE as Win32 reports it: ERROR_FILE_NOT_FOUND on XP and 7 (guest readings),
 * ERROR_NO_SUCH_DEVICE (433) on later systems; ERROR_DEV_NOT_EXIST (55) as the probe accepted before. */
#ifndef ERROR_NO_SUCH_DEVICE
#define ERROR_NO_SUCH_DEVICE 433L
#endif
static int no_such_index(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_NO_SUCH_DEVICE || error == ERROR_DEV_NOT_EXIST;
}

static int control_poll(HANDLE device, DWORD seconds, int require_contact)
{
    CONTROL_PACKET packet;
    struct tw_touch previous[RDCTCTL_SLOTS];
    DWORD since[RDCTCTL_SLOTS][TW_MAXTOUCH];
    int armed = 0, sustained = 0;
    int available[RDCTCTL_SLOTS] = {0};
    unsigned ready[RDCTCTL_SLOTS], count = 0, i, j, slot;
    unsigned samples = 0, held = 0, unavailable = 0;
    DWORD start;
    for (i = 0; i < RDCTCTL_SLOTS; i++) {
        if (!control_request(device, IOCTL_RDCTCTL_INFO, i, &packet, 0,
                             sizeof(packet.data.info))) {
            DWORD error = GetLastError();
            if (no_such_index(error)) break;
            printf("info index=%u error=%lu\n", i, error);
            if (error == ERROR_NOT_READY) continue;
            return 0;
        }
        if (packet.data.info.magic != TW_MAGIC || !packet.data.info.ndev ||
            packet.data.info.ndev > RDCTCTL_SLOTS) {
            printf("info index=%u invalid response\n", i);
            return 0;
        }
        if (require_contact && (packet.data.info.flags & TWI_NATIVE)) {
            printf("info index=%u native mode\n", i);
            return 0;
        }
        if (!count) printf("ndev=%u\n", packet.data.info.ndev);
        ready[count++] = i;
        printf("info index=%u vid=%04X pid=%04X flags=%02X\n", i,
               packet.data.info.vid, packet.data.info.pid, packet.data.info.flags);
    }
    if (!count) return 0;
    fflush(stdout);
    start = GetTickCount();
    do {
        for (slot = 0; slot < count; slot++) {
            struct tw_touch *t = &packet.data.contacts;
            i = ready[slot];
            if (!control_request(device, IOCTL_RDCTCTL_CONTACTS, i, &packet, 0,
                                 sizeof(*t))) {
                if (available[i] != -1) printf("contacts index=%u error=%lu\n", i, GetLastError());
                available[i] = -1;
                unavailable++;
                continue;
            }
            if (t->magic != TW_MAGIC || t->n > TW_MAXTOUCH) {
                printf("contacts index=%u invalid response\n", i);
                return 0;
            }
            samples++;
            if (t->n) held++;
            if (require_contact && held_sample(available[i] == 1 ? &previous[i] : NULL,
                                               t, since[i], GetTickCount() - start, armed))
                sustained = 1;
            if (available[i] == 1 && previous[i].n == t->n &&
                !memcmp(previous[i].p, t->p, t->n * sizeof(t->p[0])))
                continue;
            printf("contacts index=%u seq=%u n=%u", i, t->seq, t->n);
            for (j = 0; j < t->n; j++)
                printf(" id=%u x=%u y=%u flags=%02X", t->p[j].id, t->p[j].x,
                       t->p[j].y, t->p[j].flags);
            putchar('\n');
            previous[i] = *t;
            available[i] = 1;
        }
        if (require_contact && !armed) {
            if (unavailable || puts("ready") == EOF || fflush(stdout) != 0) return 0;
            armed = 1;
        } else fflush(stdout);
        Sleep(50);
    } while (GetTickCount() - start < seconds * 1000);
    printf("poll samples=%u held=%u unavailable=%u\n", samples, held, unavailable);
    return samples != 0 && unavailable == 0 && (!require_contact || sustained);
}

static int disconnected_error(DWORD error)
{
    return error == ERROR_DEVICE_NOT_CONNECTED || no_such_index(error);
}

static HANDLE open_control(DWORD access)
{
    return CreateFileA("\\\\.\\RdcTouch", access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, 0, NULL);
}

static int loadmark(void)
{
    UCHAR devices[RDCH_EV_MAX * RDCH_EV_SIZE];
    HANDLE device = open_control(GENERIC_READ);
    DWORD used, offset, highest = 0;
    BOOL listed;

    if (device == INVALID_HANDLE_VALUE) {
        fputs("loadmark control open failed\n", stderr);
        return 1;
    }
    listed = DeviceIoControl(device, RDCHCTL_LIST_DEVICES, NULL, 0,
                             devices, sizeof(devices), &used, NULL);
    CloseHandle(device);
    if (!listed || used > sizeof(devices) || used % RDCH_EV_SIZE) {
        fputs("loadmark invalid List devices reply\n", stderr);
        return 1;
    }
    if (!used) {
        fputs("loadmark no device\n", stderr);
        return 1;
    }
    for (offset = 0; offset < used; offset += RDCH_EV_SIZE) {
        struct rdch_evidence entry;
        if (rdch_evidence_read(&entry, devices + offset, RDCH_EV_SIZE) != RDCH_READ_OK) {
            fputs("loadmark invalid device entry\n", stderr);
            return 1;
        }
        if (entry.index > highest) highest = entry.index;
    }
    printf("loadmark %lu\n", highest);
    return 0;
}

static char *child_command(int argc, char **argv)
{
    size_t capacity = 1;
    char *line, *out;
    int i;

    for (i = 0; i < argc; ++i) {
        size_t length = strlen(argv[i]);
        if (length > 32767) return NULL;
        capacity += 2 * length + 3;
    }
    line = malloc(capacity);
    if (!line) return NULL;
    out = line;
    for (i = 0; i < argc; ++i) {
        const char *arg = argv[i];
        if (i) *out++ = ' ';
        *out++ = '"';
        /* Double backslashes before a quote, including the closing quote. */
        for (;;) {
            size_t slashes = strspn(arg, "\\");
            arg += slashes;
            if (*arg == '"' || !*arg) slashes *= 2;
            memset(out, '\\', slashes);
            out += slashes;
            if (!*arg) break;
            if (*arg == '"') *out++ = '\\';
            *out++ = *arg++;
        }
        *out++ = '"';
    }
    *out = '\0';
    return line;
}

static int runwait(DWORD seconds, const char *outfile, int argc, char **argv)
{
    SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
    STARTUPINFOA startup;
    PROCESS_INFORMATION child;
    HANDLE output, input;
    DWORD result = 1, waited;
    char *command = child_command(argc, argv);

    if (!command) {
        fputs("runwait command unavailable\n", stderr);
        return 1;
    }
    output = CreateFileA(outfile, GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (output == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "runwait output open error=%lu\n", GetLastError());
        free(command);
        return 1;
    }
    input = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        &inherit, OPEN_EXISTING, 0, NULL);
    if (input == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "runwait input open error=%lu\n", GetLastError());
        CloseHandle(output);
        free(command);
        return 1;
    }
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input;
    startup.hStdOutput = startup.hStdError = output;

    /* Let CreateProcess resolve the executable when given a bare program name. */
    if (!CreateProcessA(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                        NULL, NULL, &startup, &child)) {
        fprintf(stderr, "runwait start error=%lu\n", GetLastError());
        CloseHandle(input);
        CloseHandle(output);
        free(command);
        return 1;
    }
    free(command);
    CloseHandle(input);
    CloseHandle(output);
    CloseHandle(child.hThread);

    waited = WaitForSingleObject(child.hProcess, seconds * 1000);
    if (waited == WAIT_TIMEOUT) {
        if (!TerminateProcess(child.hProcess, 124) &&
            WaitForSingleObject(child.hProcess, 0) != WAIT_OBJECT_0)
            fputs("runwait terminate failed\n", stderr);
        fputs("runwait timeout\n", stderr);
        result = 124;
    } else if (waited != WAIT_OBJECT_0 || !GetExitCodeProcess(child.hProcess, &result)) {
        fputs("runwait wait failed\n", stderr);
        result = 1;
    }
    CloseHandle(child.hProcess);
    return (int)result;
}

static int wait_control_gone(DWORD seconds)
{
    DWORD start = GetTickCount();
    do {
        HANDLE device = open_control(GENERIC_READ);
        if (device == INVALID_HANDLE_VALUE) {
            DWORD error = GetLastError();
            if (disconnected_error(error)) return 0;
            printf("control open error=%lu\n", error);
            return 1;
        }
        CloseHandle(device);
        Sleep(50);
    } while (GetTickCount() - start < seconds * 1000);
    puts("control device removal timed out");
    return 1;
}

static DWORD replug_poll(HANDLE device)
{
    CONTROL_PACKET packet;
    if (!control_request(device, IOCTL_RDCTCTL_CONTACTS, 0, &packet, 0,
                         sizeof(packet.data.contacts))) return GetLastError();
    if (packet.data.contacts.magic != TW_MAGIC || packet.data.contacts.n > TW_MAXTOUCH)
        return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}

static DWORD replug_version(HANDLE device)
{
    DWORD version[3], used;
    const DWORD caps = RDCHCAP_VALID | RDCHCAP_USB_TOUCH | RDCHCAP_GET_LOG |
        RDCHCAP_GET_DIAGNOSTICS | RDCHCAP_LIST_DEVICES | RDCHCAP_SET_LEVEL | RDCHCAP_TOUCH_FUNCTIONS |
        RDCHCAP_STATUS | RDCHCAP_GET_SNAPSHOT | RDCHCAP_SNAPSHOT_DETAIL | RDCHCAP_CALIB;
    if (!DeviceIoControl(device, RDCHCTL_GET_VERSION, NULL, 0,
                         version, sizeof(version), &used, NULL)) return GetLastError();
    if (used != sizeof(version) || version[0] != 0x0100 || version[1] != caps ||
        version[2] != RDCH_DRV_TOUCH) return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}

static DWORD snapshot_scope(HANDLE device, DWORD index, DWORD function, DWORD expected)
{
    static UCHAR answer[RDCH_SN_MAX];
    UCHAR request[4];
    struct rdch_snapshot header;
    struct rdch_snapshot_block block;
    DWORD used;
    rdch_u32 needed, bytes, offset = RDCH_SN_SIZE;
    int found = 0;

    rdch_put32(request, index);
    if (!DeviceIoControl(device, RDCHCTL_GET_SNAPSHOT, request, sizeof(request),
                         answer, RDCH_SN_SIZE, &used, NULL)) return GetLastError();
    needed = rdch_get32(answer + 8);
    if (used != RDCH_SN_SIZE || needed <= RDCH_SN_SIZE || needed > sizeof(answer) ||
        rdch_get32(answer) != RDCH_SN_MAGIC_RHSN || rdch_get32(answer + 4) != RDCH_DIAG_VERSION ||
        rdch_get32(answer + 12) != RDCH_DRV_TOUCH || rdch_get32(answer + 16) != index ||
        rdch_get32(answer + 20) != function) return ERROR_INVALID_DATA;
    /* A larger buffer tolerates report capture growing between the reads. */
    if (!DeviceIoControl(device, RDCHCTL_GET_SNAPSHOT, request, sizeof(request),
                         answer, sizeof(answer), &used, NULL)) return GetLastError();
    if (used > sizeof(answer) || rdch_snapshot_read(&header, answer, used, &bytes) != RDCH_READ_OK ||
        bytes != used || header.driver != RDCH_DRV_TOUCH || header.index != index ||
        header.function != function) return ERROR_INVALID_DATA;
    while (offset < bytes) {
        if (rdch_snapshot_next(&block, answer, bytes, &offset) != RDCH_READ_OK)
            return ERROR_INVALID_DATA;
        if (block.type == expected && block.length) found = 1;
    }
    if (!found) return ERROR_INVALID_DATA;
    printf("Get snapshot index=%08lx required=%lu complete=%lu\n", index, (DWORD)needed, used);
    return ERROR_SUCCESS;
}

static DWORD replug_snapshots(HANDLE device)
{
    UCHAR devices[RDCH_EV_MAX * RDCH_EV_SIZE];
    struct rdch_evidence entry;
    DWORD used, offset, error;

    if (!DeviceIoControl(device, RDCHCTL_LIST_DEVICES, NULL, 0,
                         devices, sizeof(devices), &used, NULL)) return GetLastError();
    if (!used || used > sizeof(devices) || used % RDCH_EV_SIZE) return ERROR_INVALID_DATA;
    for (offset = 0; offset < used; offset += RDCH_EV_SIZE) {
        if (rdch_evidence_read(&entry, devices + offset, RDCH_EV_SIZE) != RDCH_READ_OK)
            return ERROR_INVALID_DATA;
        if (entry.function == RDCH_FN_USB_TOUCH) {
            error = snapshot_scope(device, entry.index, RDCH_FN_USB_TOUCH, RDCH_SN_BINDING);
            if (error) return error;
            return snapshot_scope(device, RDCH_SN_SCOPE_DRIVER, 0, RDCH_SN_DRIVER);
        }
    }
    return ERROR_NOT_FOUND;
}

static int control_present(void)
{
    HANDLE device = open_control(GENERIC_READ);
    DWORD error;
    if (device == INVALID_HANDLE_VALUE) {
        printf("control open error=%lu\n", GetLastError());
        return 1;
    }
    error = replug_version(device);
    if (!CloseHandle(device)) error = GetLastError();
    if (error) printf("control presence check failed, error=%lu\n", error);
    return error != ERROR_SUCCESS;
}

static int replug_signal(HANDLE port, const char *line)
{
    DWORD used, bytes = (DWORD)strlen(line);
    if (port == INVALID_HANDLE_VALUE) return 1;
    if (WriteFile(port, line, bytes, &used, NULL) && used == bytes) return 1;
    puts("replug port write failed");
    return 0;
}

static int control_replug(HANDLE device, DWORD seconds, HANDLE port)
{
    DWORD start = GetTickCount(), error, last_error = ERROR_SUCCESS;
    unsigned samples = 0, disconnected = 0;
    int retired = 0;

    error = replug_version(device);
    if (error != ERROR_SUCCESS) {
        printf("old handle Get version before unplug error=%lu\n", error);
        return 0;
    }
    do {
        error = replug_poll(device);
        if (error != last_error) printf("old handle contacts error=%lu\n", error);
        last_error = error;
        if (error == ERROR_SUCCESS) {
            if (disconnected) {
                puts("unexpected contacts response during replug");
                return 0;
            }
            if (!samples++) {
                error = replug_snapshots(device);
                if (error) {
                    printf("old handle Get snapshot error=%lu\n", error);
                    return 0;
                }
                puts("old handle responding before unplug");
                if (!replug_signal(port, "E0 WANT unplug mtouch\r\n")) return 0;
            }
        } else if (!samples) return 0;
        else if (disconnected_error(error)) {
            HANDLE fresh;
            DWORD fresh_error;
            disconnected++;
            /* Surprise removal can unlist the device before retiring the object. */
            if (!retired) {
                DWORD version_error = replug_version(device);
                if (version_error != ERROR_SUCCESS) {
                    if (!disconnected_error(version_error)) {
                        printf("old handle Get version during unplug error=%lu\n", version_error);
                        return 0;
                    }
                    retired = 1;
                    if (!replug_signal(port, "E0 WANT plug mtouch\r\n")) return 0;
                }
            }
            fresh = retired ? open_control(GENERIC_READ) : INVALID_HANDLE_VALUE;
            if (fresh != INVALID_HANDLE_VALUE) {
                fresh_error = replug_poll(fresh);
                if (fresh_error == ERROR_SUCCESS) {
                    /* Verify both control objects while both handles are open. */
                    fresh_error = replug_version(fresh);
                    if (fresh_error != ERROR_SUCCESS) {
                        CloseHandle(fresh);
                        printf("fresh handle Get version error=%lu\n", fresh_error);
                        return 0;
                    }
                    fresh_error = replug_snapshots(fresh);
                    if (fresh_error) {
                        CloseHandle(fresh);
                        printf("fresh handle Get snapshot error=%lu\n", fresh_error);
                        return 0;
                    }
                    error = replug_version(device);
                    if (!disconnected_error(error)) {
                        CloseHandle(fresh);
                        printf("old handle Get version after replug error=%lu\n", error);
                        return 0;
                    }
                    error = replug_poll(device);
                    CloseHandle(fresh);
                    printf("old handle samples=%u disconnected=%u\n", samples, disconnected);
                    printf("fresh handle responding, old handle contacts error=%lu\n", error);
                    return disconnected_error(error);
                }
                CloseHandle(fresh);
                if (fresh_error != ERROR_NOT_READY && !disconnected_error(fresh_error)) {
                    printf("fresh handle contacts error=%lu\n", fresh_error);
                    return 0;
                }
            }
        } else if (error != ERROR_NOT_READY) return 0;
        fflush(stdout);
        Sleep(50);
    } while (GetTickCount() - start < seconds * 1000);
    if (disconnected && !retired) puts("old control object retirement timed out");
    printf("old handle samples=%u disconnected=%u\n", samples, disconnected);
    return 0;
}

static int control_get_config(HANDLE device, CONTROL_PACKET *packet)
{
    if (!control_request(device, IOCTL_RDCTCTL_GETCFG, 0, packet, 0,
                         sizeof(packet->data.cmd))) {
        printf("GETCFG error=%lu\n", GetLastError());
        return 0;
    }
    if (packet->data.cmd.magic != TW_MAGIC || packet->data.cmd.op != TWC_GETCFG) {
        puts("GETCFG invalid response");
        return 0;
    }
    return 1;
}

static HANDLE open_hold_device(void)
{
    CONTROL_PACKET packet;
    HANDLE device = CreateFileA("\\\\.\\RdcTouch", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
    if (device != INVALID_HANDLE_VALUE) {
        if (control_get_config(device, &packet) && !(packet.data.cmd.cfg.flags & TWF_NATIVE)) {
            hold_enabled = (packet.data.cmd.cfg.flags & TWF_HOLD) != 0;
            hold_limit = packet.data.cmd.cfg.hold_ms;
            hold_slop = packet.data.cmd.cfg.slop;
            return device;
        }
        CloseHandle(device);
    }
    return INVALID_HANDLE_VALUE;
}

static int hold_contact(CONTROL_PACKET *packet)
{
    return control_request(hold_device, IOCTL_RDCTCTL_CONTACTS, 0, packet, 0,
                           sizeof(packet->data.contacts)) &&
           packet->data.contacts.magic == TW_MAGIC && !(packet->data.contacts.flags & TWI_NATIVE);
}

static int hold_finished(const struct tw_touch *t)
{
    if (!hold_tracking || t->time - hold_sample > HOLD_SAMPLE_GAP || t->n || t->evn != 1)
        return 0;
    if (hold_enabled)
        return hold_reached && t->ev == TWE_RCLICK && t->evseq == (USHORT)(hold_event + 2);
    return (t->ev == TWE_TAP || t->ev == TWE_DTAP) && t->evseq == (USHORT)(hold_event + 1);
}

static void sample_hold(void)
{
    CONTROL_PACKET packet;
    const struct tw_touch *t = &packet.data.contacts;
    if (!hold_contact(&packet)) {
        hold_tracking = 0;
    } else if (t->n == 1 && (t->p[0].flags & TWT_DOWN)) {
        if (hold_tracking && hold_id == t->p[0].id && t->time - hold_sample <= HOLD_SAMPLE_GAP &&
            labs((long)t->p[0].x - hold_x) + labs((long)t->p[0].y - hold_y) <= hold_slop &&
            ((t->state == TWS_PEND && t->evseq == hold_event) ||
             (hold_enabled && t->state == TWS_HELD && t->ev == TWE_HELD &&
              t->evseq == (USHORT)(hold_event + 1)))) {
            hold_sample = t->time;
            hold_reached = t->state == TWS_HELD;
        } else if (t->state == TWS_PEND) {
            hold_start = hold_sample = t->time;
            hold_id = t->p[0].id;
            hold_x = t->p[0].x;
            hold_y = t->p[0].y;
            hold_event = t->evseq;
            hold_tracking = 1;
            hold_reached = 0;
        } else hold_tracking = 0;
    } else if (!hold_finished(t)) {
        hold_tracking = 0;
    }
}

static void record_hold(DWORD ticks, int right)
{
    CONTROL_PACKET packet;
    /* Only contact samples contribute to the duration. */
    if (right == hold_enabled && hold_contact(&packet) && hold_finished(&packet.data.contacts))
        fprintf(test_log, "%lu hold-duration %lu %lu\n", ticks, hold_sample - hold_start, hold_limit);
    hold_tracking = 0;
}

static int control_print_config(HANDLE device)
{
    CONTROL_PACKET packet;
    const char *const *name;
    if (!control_get_config(device, &packet)) return 0;
    for (name = tw_config_names; *name; name++)
        printf("%s=%ld\n", *name, (long)tw_config_get(&packet.data.cmd.cfg, *name));
    return 1;
}

static int control_command(HANDLE device, unsigned index, UCHAR op)
{
    CONTROL_PACKET packet;
    ZeroMemory(&packet.data.cmd, sizeof(packet.data.cmd));
    packet.data.cmd.magic = TW_MAGIC;
    packet.data.cmd.op = op;
    return control_request(device, IOCTL_RDCTCTL_COMMAND, index, &packet,
                           sizeof(packet.data.cmd), 0);
}

static int control_deny(HANDLE device)
{
    DWORD error;
    if (control_command(device, 0, TWC_SETCFG)) {
        puts("SETCFG unexpectedly succeeded");
        return 0;
    }
    error = GetLastError();
    printf("SETCFG error=%lu\n", error);
    return error == ERROR_ACCESS_DENIED;
}

static int write_setting(const char *key_path, const char *name, DWORD value, DWORD *hold_time)
{
    OSVERSIONINFOA os;
    HKEY key;
    LONG error;
    ZeroMemory(&os, sizeof(os));
    os.dwOSVersionInfoSize = sizeof(os);
    if (!GetVersionExA(&os)) {
        printf("GetVersionExA error=%lu\n", GetLastError());
        return 0;
    }
    if (os.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS) {
        puts("On Windows 98 the settings are in <RegistryPath>\\Parameters.");
        if (!key_path) {
            puts("Supply the full Parameters key path relative to HKLM after the value.");
            return 0;
        }
    } else {
        if (key_path) {
            puts("The optional Parameters key path is for Windows 98.");
            return 0;
        }
        key_path = "SYSTEM\\CurrentControlSet\\Services\\RDCTOUCH\\Parameters";
    }
    error = RegOpenKeyExA(HKEY_LOCAL_MACHINE, key_path, 0,
                          KEY_SET_VALUE | (hold_time ? KEY_QUERY_VALUE : 0), &key);
    if (error != ERROR_SUCCESS) {
        printf("RegOpenKeyExA HKLM\\%s error=%ld\n", key_path, error);
        return 0;
    }
    error = RegSetValueExA(key, name, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    if (error == ERROR_SUCCESS && hold_time) {
        DWORD value_read, type, bytes = sizeof(value_read);
        if (RegQueryValueExA(key, "TouchHoldTime", NULL, &type, (BYTE *)&value_read, &bytes) == ERROR_SUCCESS &&
            (type == REG_DWORD || type == REG_BINARY) && bytes == sizeof(value_read))
            *hold_time = value_read;
    }
    RegCloseKey(key);
    if (error != ERROR_SUCCESS) {
        printf("RegSetValueExA %s error=%ld\n", name, error);
        return 0;
    }
    return 1;
}

static int control_set(HANDLE device, const char *name, const char *value, const char *key_path)
{
    CONTROL_PACKET packet;
    struct tw_config expected_config;
    char registry_name[64], *end;
    long requested, expected, observed;
    int hold_off;
    DWORD hold_time = 900;
    errno = 0;
    requested = strtol(value, &end, 0);
    if (value == end || *end || errno == ERANGE || requested < 0) {
        puts("invalid setting value");
        return 0;
    }

    if (!_strnicmp(name, "Touch", 5)) {
        name += 5;
        if (!tw_stricmp(name, "Hold")) name = "RightClickHold";
    }
    tw_config_default(&expected_config);
    if (!tw_config_set(&expected_config, name, requested) ||
        !tw_stricmp(name, "TapTime") || !tw_stricmp(name, "PadSpeed") ||
        !tw_stricmp(name, "Native")) {
        printf("unknown reloadable config setting %s\n", name);
        return 0;
    }
    sprintf(registry_name, "Touch%s", !tw_stricmp(name, "RightClickHold") ? "Hold" : name);
    hold_off = !tw_stricmp(name, "HoldTime") && requested == 0;
    if (hold_off) name = "RightClickHold";
    expected = hold_off ? 0 : tw_config_get(&expected_config, name);

    if (!write_setting(key_path, registry_name, (DWORD)requested,
                       expected && !tw_stricmp(name, "RightClickHold") ? &hold_time : NULL)) return 0;
    if (!hold_time) {
        puts("TouchHoldTime is zero and switches off press-and-hold.");
        expected = 0;
    }
    if (!control_command(device, 0, TWC_RELOAD)) {
        printf("RELOAD error=%lu\n", GetLastError());
        return 0;
    }
    if (!control_get_config(device, &packet)) return 0;
    observed = tw_config_get(&packet.data.cmd.cfg, name);
    printf("setting index=0 name=%s requested=%ld expected=%ld observed=%ld\n",
           name, requested, expected, observed);
    return observed == expected;
}

enum control_test { CTL_POLL, CTL_SET, CTL_GET, CTL_DENY, CTL_HELD, CTL_REPLUG };

static int test_control(enum control_test test, DWORD seconds, char **args, const char *key_path,
                        DWORD ready_wait)
{
    static const char *const labels[] = {"poll", "set", "get", "deny", "held", "replug"};
    DWORD access = GENERIC_READ;
    DWORD start = GetTickCount();
    int ok = 0;
    if (test == CTL_SET || test == CTL_DENY) access |= GENERIC_WRITE;
    do {
        HANDLE device = open_control(access);
        if (device == INVALID_HANDLE_VALUE) {
            DWORD error = GetLastError();
            printf("control open error=%lu\n", error);
            if (!disconnected_error(error)) break;
        } else {
            switch (test) {
            case CTL_POLL:
            case CTL_HELD: ok = control_poll(device, seconds, test == CTL_HELD); break;
            case CTL_REPLUG: {
                HANDLE port = INVALID_HANDLE_VALUE;
                if (key_path) port = CreateFileA(key_path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
                if (!key_path || port != INVALID_HANDLE_VALUE) ok = control_replug(device, seconds, port);
                else printf("replug port open error=%lu\n", GetLastError());
                if (port != INVALID_HANDLE_VALUE) CloseHandle(port);
                break;
            }
            case CTL_SET: ok = control_set(device, args[0], args[1], key_path); break;
            case CTL_GET: ok = control_print_config(device); break;
            case CTL_DENY: ok = control_deny(device); break;
            }
            CloseHandle(device);
        }
        if (ok || !ready_wait) break;
        Sleep(50);
    } while (GetTickCount() - start < ready_wait * 1000);
    printf("RESULT rdcprobe ctl %s %s\n", ok ? "PASS" : "FAIL", labels[test]);
    if (test == CTL_HELD && fflush(stdout) != 0) return 1;
    return ok ? 0 : 1;
}

static int read_diagnostics(HANDLE device, DWORD code, UCHAR *buffer, DWORD size, DWORD *used)
{
    int header_only = code == RDCHCTL_GET_LOG && size == RDCH_LG_SIZE;

    if (!DeviceIoControl(device, code, NULL, 0, buffer, size, used, NULL)) {
        fprintf(stderr, "diagnostic request %08lX failed, error=%lu\n", code, GetLastError());
        return 0;
    }
    if (*used < RDCH_LG_SIZE || *used > size ||
        rdch_get32(buffer + RDCH_LG_MAGIC) != RDCH_LG_MAGIC_RHLG ||
        rdch_get32(buffer + RDCH_LG_VERSION) != RDCH_DIAG_VERSION ||
        (header_only ? rdch_get32(buffer + RDCH_LG_BYTES) < *used :
                       rdch_get32(buffer + RDCH_LG_BYTES) != *used)) {
        fputs("invalid diagnostic answer\n", stderr);
        return 0;
    }
    return 1;
}

static int window_logged(const UCHAR *text, DWORD bytes, DWORD index, int mark_only)
{
    char prefix[64];
    const char marker[] = "test window ready";
    const char tap[] = "gesture: tap ";
    unsigned length = (unsigned)sprintf(prefix, "rdctouch: device %lu: ", index);
    int marked = 0, tapped = 0;
    while (bytes) {
        const UCHAR *end = memchr(text, '\n', bytes);
        DWORD line;
        if (!end) break;
        line = (DWORD)(end - text);
        if (line > length && !memcmp(text, prefix, length)) {
            DWORD message = line - length;
            if (message == sizeof(marker) - 1 && !memcmp(text + length, marker, message)) {
                if (mark_only) return 1;
                marked = 1;
                tapped = 0;
            } else if (marked && message >= sizeof(tap) &&
                       !memcmp(text + length, tap, sizeof(tap) - 1)) {
                tapped = 1;
            }
        }
        bytes -= line + 1;
        text = end + 1;
    }
    return tapped;
}

static int check_window(HANDLE device, const UCHAR *text, DWORD bytes, DWORD ids, int mark_only)
{
    UCHAR devices[RDCH_EV_MAX * RDCH_EV_SIZE];
    DWORD used, offset;
    int serving = 0;
    if (!DeviceIoControl(device, RDCHCTL_LIST_DEVICES, NULL, 0, devices, sizeof(devices), &used, NULL) ||
        used > sizeof(devices) || used % RDCH_EV_SIZE) {
        fputs("invalid List devices reply\n", stderr);
        return 0;
    }
    for (offset = 0; offset < used; offset += RDCH_EV_SIZE) {
        struct rdch_evidence entry;
        if (rdch_evidence_read(&entry, devices + offset, RDCH_EV_SIZE) == RDCH_READ_OK &&
            entry.function == RDCH_FN_USB_TOUCH && entry.protocol == RDCH_PROTOCOL_USB_TOUCH &&
            entry.route == RDCH_ROUTE_USB && entry.fw1 == ids &&
            (entry.state == RDCH_STATE_SERVED || entry.state == RDCH_STATE_FALLBACK)) {
            serving = 1;
            if (window_logged(text, bytes, entry.index, mark_only)) {
                if (!mark_only)
                    printf("touch device index=%lu vid=%04lX pid=%04lX state=%lu\n",
                           entry.index, ids & 0xFFFFUL, ids >> 16, entry.state);
                return 1;
            }
        }
    }
    if (!mark_only) fputs(serving ? "touch device has no tap after the gesture window marker\n" :
                    "touch device is missing or stopped in List devices\n", stderr);
    return 0;
}

#define LOG_ANSWER_SIZE (RDCH_LG_SIZE + RDCH_HEAD_SIZE + RDCH_VXD_RING_SIZE)

static int read_log(HANDLE device, UCHAR *answer, DWORD *head_bytes, DWORD *ring_bytes)
{
    DWORD used, head, ring;
    if (!read_diagnostics(device, RDCHCTL_GET_LOG, answer, LOG_ANSWER_SIZE, &used)) return 0;
    head = rdch_get32(answer + RDCH_LG_HEAD_BYTES);
    ring = rdch_get32(answer + RDCH_LG_RING_BYTES);
    if (head > RDCH_HEAD_SIZE || ring > RDCH_VXD_RING_SIZE ||
        RDCH_LG_SIZE + head + ring != used ||
        rdch_get32(answer + RDCH_LG_HEAD_OFFSET) != (head ? RDCH_LG_SIZE : 0) ||
        rdch_get32(answer + RDCH_LG_RING_OFFSET) != (ring ? RDCH_LG_SIZE + head : 0)) {
        fputs("invalid log text offsets or lengths\n", stderr);
        return 0;
    }
    *head_bytes = head;
    *ring_bytes = ring;
    return 1;
}

static int print_diagnostics(HANDLE device, const DWORD *ids)
{
    static const char *const header[] = {
        "magic", "version", "bytes", "driver", "driver_ver", "level", "level_read", "flags",
        "ring_size", "dropped", "head_offset", "head_bytes", "ring_offset", "ring_bytes",
        "refusals", "uptime_ms"
    };
    static UCHAR answer[LOG_ANSWER_SIZE];
    DWORD used, head, ring, offset, count, i;
    if (!read_log(device, answer, &head, &ring)) return 0;
    for (i = 0; i < sizeof(header) / sizeof(header[0]); i++) {
        DWORD word = rdch_get32(answer + i * 4);
        if (!i || i == 4 || i == 7) printf("%s=%08lX\n", header[i], word);
        else printf("%s=%lu\n", header[i], word);
    }
    puts("head");
    fwrite(answer + RDCH_LG_SIZE, 1, head, stdout);
    puts("ring");
    fwrite(answer + RDCH_LG_SIZE + head, 1, ring, stdout);
    if (ids) {
        if (rdch_get32(answer + RDCH_LG_LEVEL) != RDCH_LEVEL_DIAG) {
            fputs("live diagnostic level is not 2\n", stderr);
            return 0;
        }
        if (!check_window(device, answer + RDCH_LG_SIZE + head, ring, *ids, 0)) return 0;
    }

    if (!read_diagnostics(device, RDCHCTL_GET_DIAGNOSTICS, answer, sizeof(answer), &used))
        return 0;
    count = rdch_get32(answer + RDCH_LG_REFUSALS);
    if (count > RDCH_RF_SLOTS || used != RDCH_LG_SIZE + count * RDCH_RF_SIZE) {
        fputs("invalid refusal record count\n", stderr);
        return 0;
    }
    printf("current refusals=%lu\n", count);
    for (i = 0, offset = RDCH_LG_SIZE; i < count; i++, offset += RDCH_RF_SIZE) {
        struct rdch_refusal rf;
        unsigned j;
        if (rdch_refusal_read(&rf, answer + offset, RDCH_RF_SIZE) != RDCH_READ_OK) {
            fputs("invalid refusal record\n", stderr);
            return 0;
        }
        printf("refusal driver=%lu driver_ver=%08lX function=%lu step=%lu reason=%lu "
               "status=%08lX detail=%lu detail2=%lu flags=%08lX attempt=%lu "
               "uptime_ms=%lu waited_ms=%lu wait_limit_ms=%lu vid=%04lX pid=%04lX "
               "hid_version=%04lX\n", rf.id.driver, rf.driver_ver, rf.id.function,
               rf.step, rf.reason, rf.status, rf.detail, rf.detail2, rf.flags, rf.attempt,
               rf.uptime_ms, rf.waited_ms, rf.wait_limit_ms, rf.hid_ids & 0xFFFFUL,
               rf.hid_ids >> 16, rf.hid_version);
        if (rf.text[0]) printf("%.*s\n", (int)sizeof(rf.text), rf.text);
        for (j = 0; j < rf.value_count; j++)
            printf("value code=%lu value=%lu\n", rf.values[j].code, rf.values[j].value);
    }
    return !ferror(stdout);
}

static int mark_gesture_window(HANDLE device, DWORD ids)
{
    static UCHAR before[LOG_ANSWER_SIZE], after[LOG_ANSWER_SIZE];
    CONTROL_PACKET packet;
    unsigned i;
    for (i = 0; i < RDCTCTL_SLOTS; i++) {
        if (!control_request(device, IOCTL_RDCTCTL_INFO, i, &packet, 0, sizeof(packet.data.info))) {
            DWORD error = GetLastError();
            if (error == ERROR_NOT_READY) continue;
            break;
        }
        if (packet.data.info.magic == TW_MAGIC &&
            (packet.data.info.vid | ((DWORD)packet.data.info.pid << 16)) == ids) {
            DWORD old_head, new_head, old_ring, new_ring, overlap;
            const UCHAR *old_text, *new_text;
            if (!read_log(device, before, &old_head, &old_ring) ||
                !control_command(device, i, TWC_MARK) ||
                !read_log(device, after, &new_head, &new_ring)) break;
            old_text = before + RDCH_LG_SIZE + old_head;
            new_text = after + RDCH_LG_SIZE + new_head;
            if (new_ring < old_ring) break;
            overlap = old_ring;
            /* A full ring can retain a suffix of the first reading. */
            if (new_ring == RDCH_VXD_RING_SIZE)
                while (overlap && memcmp(old_text + old_ring - overlap, new_text, overlap)) overlap--;
            if ((!old_ring || overlap) && overlap < new_ring &&
                !memcmp(old_text + old_ring - overlap, new_text, overlap) &&
                check_window(device, new_text + overlap, new_ring - overlap, ids, 1)) return 1;
            break;
        }
    }
    fputs("could not mark the touch gesture window\n", stderr);
    return 0;
}

enum diagnostic_test { DIAG_READ, DIAG_SET, DIAG_MARK };

static int test_diagnostics(enum diagnostic_test test, unsigned long level,
                            const char *key_path, const DWORD *ids)
{
    HANDLE device;
    int ok;
    DWORD used, access = GENERIC_READ;
    UCHAR input[4];
    if (test == DIAG_SET || test == DIAG_MARK) access |= GENERIC_WRITE;
    device = CreateFileA("\\\\.\\RdcTouch", access,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (device == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "control open error=%lu\n", GetLastError());
        return 1;
    }
    if (test == DIAG_SET) {
        if (!write_setting(key_path, "DebugLevel", level, NULL)) {
            CloseHandle(device);
            return 1;
        }
        rdch_put32(input, level);
        ok = DeviceIoControl(device, RDCHCTL_SET_LEVEL, input, sizeof(input), NULL, 0, &used, NULL);
        if (ok) {
            UCHAR header[RDCH_LG_SIZE];
            ok = read_diagnostics(device, RDCHCTL_GET_LOG, header, sizeof(header), &used);
            if (ok && (rdch_get32(header + RDCH_LG_LEVEL) != level ||
                       rdch_get32(header + RDCH_LG_LEVEL_READ) != level)) {
                fputs("diagnostic levels do not match the requested level\n", stderr);
                ok = 0;
            }
            if (ok) printf("level=%lu\n", level);
        } else fprintf(stderr, "set level failed, error=%lu\n", GetLastError());
    } else if (test == DIAG_MARK) ok = mark_gesture_window(device, *ids);
    else ok = print_diagnostics(device, ids);
    CloseHandle(device);
    return ok ? 0 : 1;
}

/* The live data (record 0047) of one device for some seconds: a line for each
 * row that changed, and what an answer took. */
static int test_live(const char *name, unsigned long seconds)
{
    static UCHAR bytes[RDCH_LV_MAX_BLOCK];
    static struct rdch_live_row last[RDCH_LV_MAX_ROWS];
    struct rdch_live_row row;
    struct rdch_live_head head;
    char path[80];
    HANDLE device;
    DWORD used, start, answers = 0, withheld = 0, period = 0, periods = 0;
    unsigned i;

    if (strlen(name) > 60) return 1;
    sprintf(path, "\\\\.\\%s", name);
    device = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (device == INVALID_HANDLE_VALUE) {
        printf("RESULT rdcprobe live FAIL open error=%lu\n", GetLastError());
        return 1;
    }
    start = GetTickCount();
    while (GetTickCount() - start < seconds * 1000) {
        if (!DeviceIoControl(device, RDCHCTL_LIVE, NULL, 0, bytes, sizeof(bytes), &used, NULL) ||
            !rdch_live_head(&head, bytes, used)) {
            printf("RESULT rdcprobe live FAIL answer error=%lu\n", GetLastError());
            CloseHandle(device);
            return 1;
        }
        ++answers;
        if (head.flags & RDCH_LV_F_WITHHELD) ++withheld;
        if (head.period != period) {
            period = head.period;
            ++periods;
        }
        for (i = 0; i < head.count && i < RDCH_LV_MAX_ROWS; i++) {
            unsigned k;
            rdch_u32 age;

            if (!rdch_live_read(&row, bytes, used, i)) {
                printf("RESULT rdcprobe live FAIL row %u\n", i);
                CloseHandle(device);
                return 1;
            }
            age = row.age_ms;
            row.age_ms = 0;
            if (!memcmp(&row, &last[i], sizeof(row))) continue;
            last[i] = row;
            printf("live %lu id=%lX gen=%lu kind=%u flags=%lX fingers=%u hw=%lX sent=%lX events=%lu age=%lu "
                   "touches=%lu lifts=%lu presses=%u,%u,%u sum=%ld,%ld wheel=%ld pan=%ld", GetTickCount() - start,
                   row.id, row.generation, row.kind, row.flags, row.fingers, row.hw_buttons, row.sent_buttons,
                   row.events, age, row.touches, row.lifts, row.presses[0], row.presses[1], row.presses[2],
                   row.sum_x, row.sum_y, row.wheel, row.pan);
            for (k = 0; k < row.contacts; k++)
                printf(" c%u=%ld,%ld/%u,%u/p%u/f%u", row.c[k].id, row.c[k].x, row.c[k].y, row.c[k].screen_x,
                       row.c[k].screen_y, row.c[k].pressure, row.c[k].flags);
            putchar('\n');
            fflush(stdout);
        }
        Sleep(30);
    }
    CloseHandle(device);
    printf("RESULT rdcprobe live PASS answers=%lu withheld=%lu periods=%lu\n", answers, withheld, periods);
    return 0;
}

int main(int argc, char **argv)
{
    FILE *log;
    int caps, test, hold_test, ok;
    unsigned long seconds = 60;

    /* The help strings for the control and troubleshooting commands are drafts. */
    if (argc >= 2 && !strcmp(argv[1], "diag")) {
        DWORD ids;
        int mark = argc == 5 && !strcmp(argv[2], "mark");
        const char *hex = "0123456789abcdefABCDEF";
        if (argc == 2) return test_diagnostics(DIAG_READ, 0, NULL, NULL);
        if ((argc == 4 || mark) && strlen(argv[2 + mark]) == 4 && strlen(argv[3 + mark]) == 4 &&
            strspn(argv[2 + mark], hex) == 4 && strspn(argv[3 + mark], hex) == 4) {
            ids = strtoul(argv[2 + mark], NULL, 16) | (strtoul(argv[3 + mark], NULL, 16) << 16);
            return test_diagnostics(mark ? DIAG_MARK : DIAG_READ, 0, NULL, &ids);
        }
        fputs("usage: rdcprobe diag [[mark] vid pid]\n", stderr);
        return 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "live")) {
        if (argc == 4 && strtoul(argv[3], NULL, 10)) return test_live(argv[2], strtoul(argv[3], NULL, 10));
        fputs("usage: rdcprobe live <device name> <seconds>\n", stderr);
        return 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "level")) {
        unsigned long level;
        if ((argc == 3 || argc == 4) && argv[2][0] &&
            strspn(argv[2], "0123456789") == strlen(argv[2])) {
            errno = 0;
            level = strtoul(argv[2], NULL, 10);
            if (errno != ERANGE && level <= RDCH_LEVEL_MAX)
                return test_diagnostics(DIAG_SET, level, argc == 4 ? argv[3] : NULL, NULL);
        }
        fputs("usage: rdcprobe level <n> [98 Parameters key path relative to HKLM]\n", stderr);
        return 1;
    }

    if (argc >= 2 && !strcmp(argv[1], "checkhold")) {
        if (argc == 4 && (!strcmp(argv[3], "left") || !strcmp(argv[3], "right")))
            return check_hold(argv[2], !strcmp(argv[3], "right"));
        fputs("usage: rdcprobe checkhold <logfile> <left|right>\n", stderr);
        return 1;
    }

    if (argc >= 2 && !strcmp(argv[1], "loadmark")) {
        if (argc == 2) return loadmark();
        fputs("usage: rdcprobe loadmark\n", stderr);
        return 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "runwait")) {
        if (argc >= 5 && argv[2][0] && strspn(argv[2], "0123456789") == strlen(argv[2])) {
            seconds = strtoul(argv[2], NULL, 10);
            if (seconds && seconds <= 2147483UL)
                return runwait(seconds, argv[3], argc - 4, argv + 4);
        }
        fputs("usage: rdcprobe runwait seconds outfile program [args...]\n", stderr);
        return 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "ctlpresent")) {
        if (argc == 2) return control_present();
        fputs("usage: rdcprobe ctlpresent\n", stderr);
        return 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "ctlwaitgone")) {
        if (argc == 3 && argv[2][0] && strspn(argv[2], "0123456789") == strlen(argv[2])) {
            seconds = strtoul(argv[2], NULL, 10);
            if (seconds && seconds <= 2147483UL) return wait_control_gone(seconds);
        }
        fputs("usage: rdcprobe ctlwaitgone <seconds>\n", stderr);
        return 1;
    }
    if (argc >= 2 && (!strcmp(argv[1], "ctl") || !strcmp(argv[1], "ctlheld") ||
                      !strcmp(argv[1], "ctlreplug"))) {
        enum control_test mode = CTL_POLL;
        DWORD ready_wait = 0;
        if (!strcmp(argv[1], "ctlheld")) mode = CTL_HELD;
        if (!strcmp(argv[1], "ctlreplug")) mode = CTL_REPLUG;
        if (argc == 4 && mode == CTL_POLL && argv[3][0] &&
            strspn(argv[3], "0123456789") == strlen(argv[3]))
            ready_wait = strtoul(argv[3], NULL, 10);
        if ((argc == 3 || (argc == 4 && (mode == CTL_REPLUG || ready_wait))) && argv[2][0] &&
            strspn(argv[2], "0123456789") == strlen(argv[2]))
            seconds = strtoul(argv[2], NULL, 10);
        else if (argc != 2)
            seconds = 0;
        if (!seconds || seconds > 2147483UL || ready_wait > 2147483UL) {
            fputs("usage: rdcprobe ctl [seconds [ready-wait-seconds]]\n"
                  "       rdcprobe ctlheld [seconds]\n"
                  "       rdcprobe ctlreplug [seconds [port]]\n", stderr);
            return 1;
        }
        return test_control(mode, seconds, NULL, argc == 4 ? argv[3] : NULL, ready_wait);
    }
    if (argc >= 2 && !strcmp(argv[1], "ctlset")) {
        if (argc != 4 && argc != 5) {
            fputs("usage: rdcprobe ctlset <name> <value> [98 Parameters key path relative to HKLM]\n", stderr);
            return 1;
        }
        return test_control(CTL_SET, 0, argv + 2, argc == 5 ? argv[4] : NULL, 0);
    }
    if (argc == 2 && !strcmp(argv[1], "ctlget"))
        return test_control(CTL_GET, 0, NULL, NULL, 0);
    if (argc == 2 && !strcmp(argv[1], "ctldeny"))
        return test_control(CTL_DENY, 0, NULL, NULL, 0);

    caps = argc == 3 && strcmp(argv[1], "caps") == 0;
    hold_test = argc >= 2 && strcmp(argv[1], "testhold") == 0;
    test = (argc == 3 || argc == 4) && (!strcmp(argv[1], "test") || hold_test);
    if (test && argc == 4 && argv[3][0] &&
        strspn(argv[3], "0123456789") == strlen(argv[3]))
        seconds = strtoul(argv[3], NULL, 10);
    else if (test && argc == 4)
        seconds = 0;

    if ((!caps && !test) || seconds == 0 || seconds > 2147483UL) {
        fprintf(stderr, "usage: rdcprobe caps <logfile>\n"
                        "       rdcprobe test|testhold <logfile> [seconds]\n"
                        "       rdcprobe ctl [seconds [ready-wait-seconds]]\n"
                        "       rdcprobe ctlheld [seconds]\n"
                        "       rdcprobe ctlreplug [seconds [port]]\n"
                        "       rdcprobe ctlpresent\n"
                        "       rdcprobe ctlwaitgone <seconds>\n"
                        "       rdcprobe checkhold <logfile> <left|right>\n"
                        "       rdcprobe ctlset <name> <value> [98 Parameters key path relative to HKLM]\n"
                        "       rdcprobe ctlget\n"
                        "       rdcprobe ctldeny\n"
                        "       rdcprobe diag [[mark] vid pid]\n"
                        "       rdcprobe level <n> [98 Parameters key path relative to HKLM]\n");
        return 1;
    }
    log = fopen(argv[2], "w");
    if (!log) {
        perror(argv[2]);
        return 1;
    }
    if (hold_test) {
        hold_device = open_hold_device();
        hold_tracking = 0;
    }
    if (hold_test && hold_device == INVALID_HANDLE_VALUE) {
        /* Draft. */
        fputs("testhold requires the translated touch device.\n", log);
        ok = 0;
    } else {
        ok = caps ? read_caps(log) : test_input(log, seconds);
    }
    if (hold_device != INVALID_HANDLE_VALUE) {
        CloseHandle(hold_device);
        hold_device = INVALID_HANDLE_VALUE;
    }
    if (ferror(log))
        ok = 0;
    if (fclose(log) != 0)
        ok = 0;
    return ok ? 0 : 1;
}
