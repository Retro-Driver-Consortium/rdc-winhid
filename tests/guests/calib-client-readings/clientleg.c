/* SPDX-License-Identifier: GPL-2.0-or-later */
#define main calibration_fixture_main
#include "../calib-readings/calguest.c"
#undef main

#ifdef LEG_XP
#include "rdchctl.h"
#include "rdchstat.h"
#endif

#define USB_BIND "USB_1209_0005_I00_STW0001"
#define SERIAL_ROOT "Software\\RDC\\WinHid\\Serial\\Parameters"
static const char usb9[] = "Software\\RDC\\WinHid\\Calibration\\" USB_BIND;
#define USBNT_ROOT "SYSTEM\\CurrentControlSet\\Services\\rdctouch\\Parameters"
static const char usbnt[] = USBNT_ROOT "\\Calibration\\" USB_BIND;
static const char serial[] = SERIAL_ROOT "\\Calibration\\SER_COM2_MTOUCH";

static void hex_line(const char *label, const BYTE *bytes, unsigned size)
{
    unsigned i;
    printf("E0 CLIENT %s ", label);
    for (i = 0; i < size; ++i) printf("%02x", (unsigned)bytes[i]);
    puts("");
    fflush(stdout);
}

static int read_value(HKEY key, const char *value, BYTE *data)
{
    DWORD size = 76, type;
    return RegQueryValueExA(key, value, NULL, &type, data, &size) == ERROR_SUCCESS &&
           type == REG_BINARY && size == 76;
}

static int record(const char *path, const char *label, int damage)
{
    HKEY key;
    BYTE data[76], backup[76], expected[76];
    int ok;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0,
                      damage ? KEY_READ | KEY_WRITE : KEY_READ, &key) != ERROR_SUCCESS)
        return 1;
    ok = read_value(key, "TouchCalData", data);
    if (ok && damage) {
        memcpy(expected, data, sizeof expected);
        expected[75] ^= 1;
        ok = RegSetValueExA(key, "TouchCalBackup", 0, REG_BINARY, data, sizeof data) == ERROR_SUCCESS &&
             RegSetValueExA(key, "TouchCalData", 0, REG_BINARY, expected, sizeof expected) == ERROR_SUCCESS &&
             RegFlushKey(key) == ERROR_SUCCESS &&
             read_value(key, "TouchCalBackup", backup) && !memcmp(data, backup, sizeof backup) &&
             read_value(key, "TouchCalData", data) && !memcmp(data, expected, sizeof data);
        if (ok) hex_line("backup", backup, sizeof backup);
    }
    if (ok) hex_line(label, data, sizeof data);
    if (ok && !strcmp(label, "serial-fit")) {
        ok = read_value(key, "TouchCalBackup", backup);
        if (ok) hex_line("stream-record", backup, sizeof backup);
    }
    RegCloseKey(key);
    return !ok;
}

static int serial_setup(void)
{
    static const char setting[] = "COM2 9600 mtouch";
    HKEY root, key;
    int ok;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, SERIAL_ROOT, 0, NULL, 0,
                        KEY_ALL_ACCESS, NULL, &root, NULL) != ERROR_SUCCESS) return 1;
    ok = RegCreateKeyExA(root, "Calibration\\SER_COM2_MTOUCH", 0, NULL, 0, KEY_ALL_ACCESS,
                         NULL, &key, NULL) == ERROR_SUCCESS;
    if (ok) {
        RegCloseKey(key);
        ok = RegSetValueExA(root, "SerialTouch", 0, REG_SZ, (const BYTE *)setting,
                            sizeof setting) == ERROR_SUCCESS && RegFlushKey(root) == ERROR_SUCCESS;
    }
    RegCloseKey(root);
    return !ok;
}

#ifdef LEG_XP
static int xp_install_check(void)
{
    HKEY key;
    DWORD native = 1, size = sizeof native, type = 0;
    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, USBNT_ROOT, 0, KEY_READ, &key);

    if (result == ERROR_SUCCESS) {
        result = RegQueryValueExA(key, "TouchNativeAuto", NULL, &type,
                                  (BYTE *)&native, &size);
        RegCloseKey(key);
    }
    printf("E0 CLIENT xp-service-settings %ld %lu %lu\n", result, type, native);
    return result != ERROR_SUCCESS || type != REG_DWORD || size != sizeof native || native != 0;
}

static int serial_uart(void)
{
    HANDLE port = CreateFileA("\\\\.\\COM2", GENERIC_READ | GENERIC_WRITE, 0, NULL,
                               OPEN_EXISTING, 0, NULL);
    DWORD error = port == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    printf("E0 CLIENT serial-com2-open %lu\n", error);
    if (port != INVALID_HANDLE_VALUE) CloseHandle(port);
    return 0;
}

static unsigned word(const BYTE *bytes)
{
    return bytes[0] | ((unsigned)bytes[1] << 8);
}

static DWORD pipe_exchange(DWORD op, const BYTE *input, WORD length, WORD capacity,
                           BYTE *reply, DWORD *size)
{
    static const char name[] = "\\\\.\\pipe\\RdcHidSerial";
    HANDLE pipe;
    BYTE request[32];
    DWORD count, started, error = 0;

    *size = 0;
    pipe = CreateFileA(name, FILE_READ_DATA | FILE_WRITE_DATA, 0, NULL,
                       OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY &&
        WaitNamedPipeA(name, 2000))
        pipe = CreateFileA(name, FILE_READ_DATA | FILE_WRITE_DATA, 0, NULL,
                           OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (pipe == INVALID_HANDLE_VALUE) return GetLastError();
    memcpy(request, &op, 4);
    memcpy(request + 4, &length, 2);
    memcpy(request + 6, &capacity, 2);
    if (length) memcpy(request + 8, input, length);
    if (!WriteFile(pipe, request, 8 + length, &count, NULL)) {
        error = GetLastError();
    } else if (count != 8UL + length) {
        error = ERROR_INVALID_DATA;
    } else {
        started = GetTickCount();
        for (;;) {
            if (!PeekNamedPipe(pipe, NULL, 0, NULL, &count, NULL)) {
                error = GetLastError();
                break;
            }
            if (count) {
                if (count > (DWORD)capacity + 4)
                    error = ERROR_INVALID_DATA;
                else if (!ReadFile(pipe, reply, count, size, NULL))
                    error = GetLastError();
                break;
            }
            if (GetTickCount() - started >= 1000) {
                error = ERROR_SEM_TIMEOUT;
                break;
            }
            Sleep(10);
        }
    }
    CloseHandle(pipe);
    return error;
}

static void serial_account(void)
{
    typedef BOOL (WINAPI *membership_fn)(HANDLE, PSID, PBOOL);
    typedef DWORD (WINAPI *console_fn)(void);
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    DWORD session = ~0UL, size;
    HANDLE token;
    PSID sid;
    BOOL admin = FALSE;
    membership_fn membership = (membership_fn)GetProcAddress(
        GetModuleHandleA("advapi32.dll"), "CheckTokenMembership");
    console_fn console = (console_fn)GetProcAddress(
        GetModuleHandleA("kernel32.dll"), "WTSGetActiveConsoleSessionId");

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        GetTokenInformation(token, (TOKEN_INFORMATION_CLASS)12, &session, sizeof session, &size);
        CloseHandle(token);
    }
    if (membership && AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &sid)) {
        if (!membership(NULL, sid, &admin)) admin = FALSE;
        FreeSid(sid);
    }
    printf("E0 CLIENT serial-account session=%lu console=%lu admin=%d\n",
           session, console ? console() : ~0UL, (int)admin);
}

static int serial_probe(void)
{
    BYTE reply[4 + RDCH_ST_MAX_BLOCK], request[24] = {1};
    DWORD error, size;
    unsigned i, kind, caps, byte;
    struct rdch_st_reply checked;

    serial_account();
    error = pipe_exchange(RDCHCTL_STATUS, NULL, 0, RDCH_ST_MAX_BLOCK, reply, &size);
    printf("E0 CLIENT serial-status io=%lu bytes=%lu transport=%u\n",
           error, size, size >= 4 ? word(reply) : 0xffffU);
    if (error || size < 4 + RDCH_ST_HEADER_SIZE || word(reply) ||
        word(reply + 2) != size - 4) return 0;
    /* Decode the whole reply before using a row (record 0013, section 14.2). */
    if (!rdch_st_decode(&checked, reply + 4, size - 4)) {
        printf("E0 CLIENT serial-status decode=0\n");
        return 0;
    }
    printf("E0 CLIENT serial-status flags=%u rows=%u unknown=%u\n",
           (unsigned)checked.flags, (unsigned)checked.count, (unsigned)checked.unknown);
    /* Use the decoded rows only: they carry the withheld view. */
    for (i = 0; i < checked.count; ++i) {
        kind = checked.rows[i].kind;
        caps = checked.rows[i].caps;
        printf("E0 CLIENT serial-row kind=%u caps=%u state=%lu reason=%lu\n",
               kind, caps, (unsigned long)checked.rows[i].state,
               (unsigned long)checked.rows[i].reason);
        if (kind != RDCH_ST_KIND_SCREEN || !(caps & RDCH_ST_CAP_CAPTURE)) continue;
        for (byte = 0; byte < 4; ++byte) {
            request[4 + byte] = (BYTE)(checked.rows[i].id >> (8 * byte));
            request[8 + byte] = (BYTE)(checked.rows[i].generation >> (8 * byte));
        }
        request[12] = (BYTE)kind;
        request[13] = (BYTE)(kind >> 8);
        error = pipe_exchange(RDCHCTL_CAL_IDENTITY, request, sizeof request, 485, reply, &size);
        printf("E0 CLIENT serial-identity io=%lu bytes=%lu transport=%u result=%u\n",
               error, size, size >= 4 ? word(reply) : 0xffffU,
               size >= 28 ? word(reply + 24) : 0xffffU);
        break;
    }
    return 0;
}

#endif

struct windows {
    DWORD pid;
    HWND view, dialog;
};

struct dialogue {
    const char *mailbox;
    int stream;
    int ok;
};

static int send_line(const char *mailbox, const char *line)
{
    char pending[MAX_PATH], ready[MAX_PATH];
    DWORD began;
    FILE *file;
    int ok;

    if (!mailbox)
        return fwrite(line, 1, strlen(line) - 2, stdout) == strlen(line) - 2 &&
               putchar('\n') != EOF && fflush(stdout) == 0;
    sprintf(pending, "%s\\CLMSG.TMP", mailbox);
    sprintf(ready, "%s\\CLMSG.TXT", mailbox);
    file = fopen(pending, "wb");
    if (!file) return 0;
    ok = fputs(line, file) != EOF;
    if (fclose(file) || !ok || !MoveFileA(pending, ready)) return 0;
    /* The DOS poller owns COM1 and removes each line after relaying it. */
    began = GetTickCount();
    while (GetFileAttributesA(ready) != INVALID_FILE_ATTRIBUTES) {
        if (GetTickCount() - began >= 10000UL) return 0;
        Sleep(25);
    }
    return 1;
}

static int mailbox_done(const char *mailbox, int result)
{
    char path[MAX_PATH];
    HANDLE marker;

    sprintf(path, "%s\\%s", mailbox, result ? "CLFAIL.ON" : "CLPASS.ON");
    marker = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (marker == INVALID_HANDLE_VALUE) return 1;
    CloseHandle(marker);
    return result;
}

static BOOL CALLBACK find_windows(HWND window, LPARAM context)
{
    struct windows *w = (struct windows *)context;
    DWORD pid;
    char name[40];
    GetWindowThreadProcessId(window, &pid);
    if (pid != w->pid || !IsWindowVisible(window) ||
        !GetClassNameA(window, name, sizeof name)) return TRUE;
    if (!strcmp(name, "RdcHidCalibration")) w->view = window;
    if (!strcmp(name, "#32770")) w->dialog = window;
    return TRUE;
}

static BOOL CALLBACK dialog_text(HWND child, LPARAM context)
{
    struct dialogue *dialog = (struct dialogue *)context;
    char message[200], kind[20], line[224];
    GetClassNameA(child, kind, sizeof kind);
    if (!strcmp(kind, "Static") && GetWindowTextA(child, message, sizeof message)) {
        sprintf(line, "E0 CLIENT dialog %s\r\n", message);
        dialog->ok = send_line(dialog->mailbox, line);
        if (!dialog->ok) return FALSE;
        if (!strcmp(message, "Touch and move on the screen to check the serial stream.")) {
            dialog->stream = 1;
            dialog->ok = send_line(dialog->mailbox, "E0 CLIENT want stream\r\n");
        }
    }
    return TRUE;
}

static unsigned pixel(unsigned step, unsigned mask, unsigned extent)
{
    DWORD unit = step & mask ? 57343UL : 8192UL;
    return (unsigned)((unit * (extent - 1) + 32767UL) / 65535UL);
}

static int target(HWND window, unsigned step, RECT *rect, unsigned *x, unsigned *y)
{
    HDC dc;
    COLORREF color, red;
    if (!GetClientRect(window, rect) || rect->right < 64 || rect->bottom < 64) return -1;
    *x = pixel(step, 1, rect->right);
    *y = pixel(step, 2, rect->bottom);
    dc = GetDC(window);
    if (!dc) return -1;
    color = GetPixel(dc, *x, *y);
    /* The retail 98 SE VGA driver can map the pen to its fixed palette. */
    red = GetNearestColor(dc, RGB(200, 0, 0));
    ReleaseDC(window, dc);
    if (color == CLR_INVALID || red == CLR_INVALID) return -1;
    return color == red;
}

static int run(const char *program, const char *command, const char *mailbox)
{
    STARTUPINFOA start;
    PROCESS_INFORMATION child;
    struct windows w;
    HWND prior_view = NULL, prior_dialog = NULL;
    char line[MAX_PATH + 32];
    DWORD code = 255, began, dismiss_at = 0;
    int close_posted = 0;
    unsigned step = 0, x, y;
    RECT rect;
    int capture = !strcmp(command, "CALIBRATE"), accepted = 0;
    if (strlen(program) >= MAX_PATH) return 1;
    sprintf(line, "E0 CLIENT launch %s\r\n", command);
    if (!send_line(mailbox, line)) return 1;
    sprintf(line, "\"%s\" /%s", program, command);
    ZeroMemory(&start, sizeof start);
    start.cb = sizeof start;
    if (!CreateProcessA(program, line, NULL, NULL, FALSE, 0, NULL, NULL, &start, &child)) {
        sprintf(line, "E0 CLIENT launch-error %s %lu\r\n", command, GetLastError());
        send_line(mailbox, line);
        return 1;
    }
    CloseHandle(child.hThread);
    w.pid = child.dwProcessId;
    began = GetTickCount();
    while (WaitForSingleObject(child.hProcess, 60) == WAIT_TIMEOUT &&
           GetTickCount() - began < 180000UL) {
        w.view = w.dialog = NULL;
        EnumWindows(find_windows, (LPARAM)&w);
        if (w.dialog && w.dialog != prior_dialog) {
            HWND button;
            struct dialogue dialog;
            dialog.mailbox = mailbox;
            dialog.stream = 0;
            dialog.ok = 1;
            EnumChildWindows(w.dialog, dialog_text, (LPARAM)&dialog);
            if (!dialog.ok) break;
            /* Leave the dialog visible while the host saves its screen. */
            Sleep(dialog.stream ? 3500 : 2500);
            button = GetDlgItem(w.dialog, IDOK);
            if (button) PostMessageA(button, BM_CLICK, 0, 0);
            else PostMessageA(w.dialog, WM_CLOSE, 0, 0);
            dismiss_at = GetTickCount();
            close_posted = !button;
        } else if (w.dialog) {
            DWORD elapsed = GetTickCount() - dismiss_at;

            if (elapsed >= 8000UL) {
                send_line(mailbox, "E0 CLIENT dialog-timeout\r\n");
                break;
            }
            if (!close_posted && elapsed >= 3000UL) {
                PostMessageA(w.dialog, WM_CLOSE, 0, 0);
                close_posted = 1;
            }
        }
        prior_dialog = w.dialog;
        if (capture && w.view && !w.dialog) {
            if (w.view != prior_view) {
                if (!PostMessageA(w.view, WM_KEYDOWN, VK_RETURN, 0) ||
                    !send_line(mailbox, "E0 CLIENT window Enter posted\r\n")) break;
            }
            if (step < 4 && target(w.view, step, &rect, &x, &y) == 1) {
                sprintf(line, "E0 CLIENT want target %u %u %u %ld %ld\r\n",
                        step++, x, y, rect.right, rect.bottom);
                if (!send_line(mailbox, line)) break;
            } else if (step == 4 && !accepted && target(w.view, 3, &rect, &x, &y) == 0) {
                if (!PostMessageA(w.view, WM_KEYDOWN, 'A', 0) ||
                    !send_line(mailbox, "E0 CLIENT Accept posted\r\n")) break;
                accepted = 1;
            }
        }
        prior_view = w.view;
    }
    if (WaitForSingleObject(child.hProcess, 0) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &code);
    else {
        TerminateProcess(child.hProcess, 255);
        WaitForSingleObject(child.hProcess, 5000);
    }
    CloseHandle(child.hProcess);
    sprintf(line, "E0 CLIENT exit %s %lu\r\n", command, code);
    if (!send_line(mailbox, line)) return 1;
    return code == 0 || code == 4 ? 0 : 1;
}

int main(int argc, char **argv)
{
#ifdef LEG_XP
    if (argc == 2 && !strcmp(argv[1], "xp-install-check")) return xp_install_check();
    if (argc == 2 && !strcmp(argv[1], "serial-uart")) return serial_uart();
    if (argc == 2 && !strcmp(argv[1], "serial-probe")) return serial_probe();
#endif
    if (argc == 2 && !strcmp(argv[1], "serial-setup")) return serial_setup();
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "run") &&
        (!strcmp(argv[3], "CALIBRATE") || !strcmp(argv[3], "REPAIR") || !strcmp(argv[3], "RESET"))) {
        const char *mailbox = argc == 5 ? argv[4] : NULL;
        int result;
        if (mailbox && strlen(mailbox) + sizeof("\\CLMSG.TMP") > MAX_PATH) return 1;
        result = run(argv[2], argv[3], mailbox);
        return mailbox ? mailbox_done(mailbox, result) : result;
    }
    if (argc == 3) {
        if (!strcmp(argv[1], "usb9")) return record(usb9, argv[2], !strcmp(argv[2], "damaged"));
        if (!strcmp(argv[1], "usbnt")) return record(usbnt, argv[2], 0);
        if (!strcmp(argv[1], "serial")) return record(serial, argv[2], 0);
    }
    return calibration_fixture_main(argc, argv);
}
