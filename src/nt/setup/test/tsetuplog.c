/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The detail lines of RDCHINST.LOG (setuplog.c): what a line must not carry,
 * the older copy, a log that cannot be written, and the lines of an install
 * and a removal. With SETUP_SAMPLE_LOG set the latter are printed. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "../setupreal.h"
#include "../setuplog.h"

int log_flow(void);

static unsigned failures, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; \
    printf("FAIL line %u: %s\n", (unsigned)__LINE__, #x); } } while (0)

void *real_resolve(const char *module, const char *name, enum setup_os min_os)
{
    HMODULE handle = LoadLibraryA(module);
    (void)min_os;
    return handle ? (void *)GetProcAddress(handle, name) : NULL;
}

/* A function, as the compiler cannot quote these strings in a macro. */
static void expect(unsigned line, int held)
{
    ++checks;
    if (!held) {
        ++failures;
        printf("FAIL line %u\n", line);
    }
}

static int cleaned(const char *in, const char *want)
{
    char out[512];
    setup_log_clean(in, out, sizeof(out));
    if (strcmp(out, want))
        printf("  %s\n", out);
    return !strcmp(out, want);
}

static char text[512 * 1024];

static const char *read_back(const char *path)
{
    FILE *f = fopen(path, "rb");
    size_t n = 0;
    if (f) {
        n = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
    }
    text[n] = 0;
    return text;
}

static void put(const char *path, unsigned bytes)
{
    FILE *f = fopen(path, "wb");
    unsigned i;
    for (i = 0; f && i < bytes; ++i)
        fputc('x', f);
    if (f)
        fclose(f);
}

static void put_log(const char *path, unsigned bytes)
{
    FILE *f = fopen(path, "wb");
    unsigned i;
    if (!f)
        return;
    fputs("RDC WinHID Setup\r\n", f);
    for (i = 0; i < bytes; ++i)
        fputc('x', f);
    fclose(f);
}

static DWORD size_of(const char *path)
{
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA(path, &d);
    if (h == INVALID_HANDLE_VALUE)
        return 0xFFFFFFFFUL;
    FindClose(h);
    return d.nFileSizeLow;
}

/* Keys that stay because they hold what a removal keeps are not logged as
 * refused; another key that is not removed still is. */
static enum setup_status conflict_key(void *ctx, const struct setup_object *o, const struct setup_snapshot *tag)
{
    (void)o; (void)tag;
    SetLastError(ctx ? ERROR_ACCESS_DENIED : ERROR_DIR_NOT_EMPTY);
    return PORT_CONFLICT;
}

static void kept_keys(const char *log)
{
    static const char *const name[5] = { "Software\\RDC\\WinHid", "Software\\RDC",
        "Software\\RDC\\WinHid\\Retained", "Software\\RDC\\WinHid\\Retained\\RDCUTPAD",
        "Software\\Other" };
    static struct setup_ports ports;
    static struct setup_snapshot tag;
    static struct setup_object o;
    const char *got, *at;
    unsigned i;
    ports.registry.remove_key = conflict_key;
    setup_log_ports(&ports, "C:\\WINNT");
    for (i = 0; i < 5; ++i) {
        o.kind = OBJ_KEY;
        lstrcpyA(o.name, name[i]);
        CHECK(ports.registry.remove_key(NULL, &o, &tag) == PORT_CONFLICT);
    }
    /* A refusal for any other reason stays one. */
    lstrcpyA(o.name, name[0]);
    CHECK(ports.registry.remove_key(&o, &o, &tag) == PORT_CONFLICT);
    got = read_back(log);
    at = strstr(got, ": refused, not as expected, Windows error 5");
    expect(__LINE__, at != NULL);
    for (i = 0; i < 5; ++i) {
        char line[128];
        sprintf(line, "Registry: remove key %s", name[i]);
        at = strstr(got, line);
        while (at && at[strlen(line)] != ',' && at[strlen(line)] != ':')
            at = strstr(at + 1, line);
        expect(__LINE__, at != NULL);
        if (at) {
            const char *end = strstr(at, "\r\n"), *refused = strstr(at, "refused");
            expect(__LINE__, (refused && refused < end) == (i == 4));
            refused = strstr(at, ": nothing to change");
            expect(__LINE__, (refused && refused < end) == (i != 4));
        }
    }
}

int main(void)
{
    const char *log = "RDCHINST.LOG", *old = "RDCHINST.OLD", *got;
    HANDLE file, closed;
    int failed;

    expect(__LINE__, cleaned("Device: USB\\VID_056A&PID_0001\\SERIAL99, install", "Device: USB\\VID_056A&PID_0001, install"));
    expect(__LINE__, cleaned("[HID\\VID_1&PID_2&Col01\\7&1a&0&0000]", "[HID\\VID_1&PID_2&Col01]"));
    expect(__LINE__, cleaned("PCI\\VEN_8086&DEV_9C60\\3&11583659&0&A8: OK", "PCI\\VEN_8086&DEV_9C60: OK"));
    expect(__LINE__, cleaned("HKLM\\SYSTEM\\CurrentControlSet\\Enum\\ACPI\\ELAN0001\\1 [x]",
                  "HKLM\\SYSTEM\\CurrentControlSet\\Enum\\ACPI\\ELAN0001 [x]"));
    expect(__LINE__, cleaned("\"C:\\Documents and Settings\\Ann Smith\\Start Menu\"",
                  "\"C:\\Documents and Settings\\*\\Start Menu\""));
    expect(__LINE__, cleaned("C:\\WINNT\\Profiles\\Ann: OK", "C:\\WINNT\\Profiles\\*: OK"));
    expect(__LINE__, cleaned("C:\\Users\\ann\\x\r\nD:\\USB\\VID_1\\S1\r\n", "C:\\Users\\*\\x\r\nD:\\USB\\VID_1\r\n"));
    expect(__LINE__, cleaned("Registry: set X [USB\\VID_1\\SER9] was absent",
                             "Registry: set X [USB\\VID_1] was absent"));
    expect(__LINE__, cleaned("was \"\\\\OFFICEPC\\share\\a.exe\"", "was \"\\\\*\\share\\a.exe\""));
    expect(__LINE__, cleaned("System32\\Drivers\\RDCPS2.SYS", "System32\\Drivers\\RDCPS2.SYS"));
    setup_log_package("D:\\Alice\\KIT\\NT3-4");
    expect(__LINE__, cleaned("run from D:\\Alice\\KIT\\NT3-4", "run from D:\\..."));
    expect(__LINE__, cleaned("Copy: D:\\Alice\\KIT\\readme.txt", "Copy: D:\\...\\readme.txt"));
    setup_log_package("C:\\WINNT\\Profiles\\Alice");
    expect(__LINE__, cleaned("run from C:\\WINNT\\Profiles\\Alice", "run from C:\\..."));
    setup_log_package("D:\\");
    expect(__LINE__, cleaned("run from D:\\", "run from D:\\"));

    DeleteFileA(log);
    DeleteFileA(old);
    put(log, 0x40000);
    CHECK(!setup_log_full(log));
    /* A file of the older copy's name that Setup did not write stays. */
    put(old, 5);
    put(log, 0x40001);
    setup_log_roll(log);
    CHECK(size_of(log) == 0x40001 && size_of(old) == 5);
    put_log(old, 5);
    CHECK(setup_log_full(log));
    setup_log_roll(log);
    CHECK(size_of(log) == 0xFFFFFFFFUL && size_of(old) == 0x40001);
    CHECK(size_of("RDCHINST.OL~") == 0xFFFFFFFFUL);
    /* A log that is held open keeps its name, and the earlier copy stays. */
    put(log, 0x40002);
    closed = CreateFileA(log, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    setup_log_roll(log);
    CHECK(size_of(log) == 0x40002 && size_of(old) == 0x40001);
    CloseHandle(closed);
    DeleteFileA(old);

    /* A log that cannot be written is let pass, and the error code stays. */
    put(log, 0);
    closed = CreateFileA(log, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    setup_log_to(closed);
    SetLastError(1234);
    setup_log("lost", NULL, NULL);
    CHECK(GetLastError() == 1234);
    CloseHandle(closed);

    file = CreateFileA(log, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_FLAG_WRITE_THROUGH, NULL);
    setup_log_to(file);
    setup_log_start("0.0.1.0", " /yes /log", "D:\\KIT");
    setup_log_number("End: result ", 3, ", restart needed");
    got = read_back(log);
    CHECK(strstr(got, "---- RDC WinHID Setup run ----\r\nStart: version 0.0.1.0, build "));
    CHECK(strstr(got, "Start: switches /yes /log\r\n"));
    CHECK(strstr(got, "End: result 3, restart needed\r\n"));
    failed = log_flow();
    failures += failed;
    kept_keys(log);
    setup_log_to(NULL);
    CloseHandle(file);
    got = read_back(log);
    CHECK(strstr(got, "Plan: step 1: ") && strstr(got, "Registry: set ") && strstr(got, "Copy: ") &&
          strstr(got, "Service: ") && strstr(got, ": OK"));
    CHECK(strstr(got, "---- removal ----") && strstr(strstr(got, "---- removal ----"), ": remove "));
    if (getenv("SETUP_SAMPLE_LOG"))
        fputs(got, stdout);
    DeleteFileA(log);
    printf("Setup log fixture: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
