/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>

/* LKGPROBE <tag> [mark]
 * The tag (1 to 16 letters or digits) is echoed so the leg can match each
 * COM1 line to the invocation that produced it. With mark, the probe first
 * writes RdcLkgMarker into the current set's Control key and flushes it, so
 * the set the loader selects at the next boot can be told apart. */
#define MARKER_VALUE 0x524C4B47UL /* "RLKG" */
#define TAG_LIMIT 16

static const char hex[] = "0123456789ABCDEF";

static char *put_text(char *end, const char *text)
{
    lstrcpyA(end, text);
    return end + lstrlenA(end);
}

static char *put_hex(char *end, DWORD value)
{
    unsigned shift;
    for (shift = 32; shift; shift -= 4)
        *end++ = hex[(value >> (shift - 4)) & 15];
    return end;
}

/* Appends XXXXXXXX, absent, error:XXXXXXXX or invalid:XXXXXXXX (the type). */
static char *put_dword(char *end, HKEY key, LONG opened, const char *name, DWORD *out, int *valid)
{
    DWORD value = 0, type = 0, size = sizeof(value);
    LONG status = opened == ERROR_SUCCESS ?
                  RegQueryValueExA(key, name, NULL, &type, (BYTE *)&value, &size) : opened;
    *valid = 0;
    /* A missing key is an error; only a missing value in an open key is absent. */
    if (opened == ERROR_SUCCESS && status == ERROR_FILE_NOT_FOUND)
        return put_text(end, "absent");
    if (status != ERROR_SUCCESS)
        return put_hex(put_text(end, "error:"), (DWORD)status);
    if (type != REG_DWORD || size != sizeof(value))
        return put_hex(put_text(end, "invalid:"), type);
    *valid = 1;
    if (out)
        *out = value;
    return put_hex(end, value);
}

/* A failed open leaves the handle unspecified; never pass that value on. */
static LONG open_query(const char *path, HKEY *key)
{
    LONG status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, key);
    if (status != ERROR_SUCCESS)
        *key = NULL;
    return status;
}

static int alnum(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static const char *skip_spaces(const char *s)
{
    while (*s == ' ' || *s == '\t')
        ++s;
    return s;
}

void WINAPI LkgProbeEntry(void)
{
    static const char *const names[] = { "Current", "Default", "Failed", "LastKnownGood" };
    char line[256] = "LKG tag=";
    char tag[TAG_LIMIT + 1];
    char set_key[40];
    char *end = line + 8;
    const char *arg = GetCommandLineA();
    HANDLE serial;
    HKEY key, control;
    LONG opened, status;
    DWORD lkg = 0, written, length, number;
    unsigned i, n = 0;
    int mark = 0, valid, lkg_valid = 0;

    /* Skip the program name, quoted or not. */
    if (*arg == '"') {
        for (++arg; *arg && *arg != '"'; ++arg)
            ;
        if (*arg)
            ++arg;
    } else {
        while (*arg && *arg != ' ' && *arg != '\t')
            ++arg;
    }
    arg = skip_spaces(arg);
    while (alnum(*arg) && n < TAG_LIMIT)
        tag[n++] = *arg++;
    tag[n] = 0;
    if (*arg && *arg != ' ' && *arg != '\t')
        n = 0;
    arg = skip_spaces(arg);
    if (arg[0] && (arg[0] | 32) == 'm' && (arg[1] | 32) == 'a' && (arg[2] | 32) == 'r' &&
        (arg[3] | 32) == 'k' && *skip_spaces(arg + 4) == 0)
        mark = 1;
    else if (*arg)
        n = 0;

    serial = CreateFileA("COM1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (serial == INVALID_HANDLE_VALUE)
        ExitProcess(2);
    if (!n) {
        end = put_text(end, "invalid usage");
    } else {
        end = put_text(end, tag);
        if (mark) {
            DWORD marker = MARKER_VALUE;
            opened = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control", 0,
                                   KEY_SET_VALUE, &control);
            status = opened;
            if (opened == ERROR_SUCCESS) {
                status = RegSetValueExA(control, "RdcLkgMarker", 0, REG_DWORD,
                                        (const BYTE *)&marker, sizeof(marker));
                if (status == ERROR_SUCCESS)
                    status = RegFlushKey(control);
                RegCloseKey(control);
            }
            end = put_text(end, " Mark=");
            end = status == ERROR_SUCCESS ? put_text(end, "written") :
                  put_hex(put_text(end, "error:"), (DWORD)status);
        }
        opened = open_query("SYSTEM\\Select", &key);
        for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
            *end++ = ' ';
            end = put_text(end, names[i]);
            *end++ = '=';
            end = put_dword(end, key, opened, names[i], i == 3 ? &lkg : NULL, &valid);
            if (i == 3)
                lkg_valid = valid;
        }
        if (opened == ERROR_SUCCESS)
            RegCloseKey(key);

        end = put_text(end, " Marker=");
        opened = open_query("SYSTEM\\CurrentControlSet\\Control", &control);
        end = put_dword(end, control, opened, "RdcLkgMarker", NULL, &valid);
        if (opened == ERROR_SUCCESS)
            RegCloseKey(control);

        end = put_text(end, " LkgMarker=");
        if (!lkg_valid || lkg < 1 || lkg > 999) {
            end = put_text(end, "none"); /* No readable LastKnownGood set number. */
        } else {
            char *k = put_text(set_key, "SYSTEM\\ControlSet");
            number = lkg;
            *k++ = (char)('0' + number / 100);
            *k++ = (char)('0' + number / 10 % 10);
            *k++ = (char)('0' + number % 10);
            put_text(k, "\\Control");
            opened = open_query(set_key, &control);
            end = put_dword(end, control, opened, "RdcLkgMarker", NULL, &valid);
            if (opened == ERROR_SUCCESS)
                RegCloseKey(control);
        }
    }
    *end++ = '\r';
    *end++ = '\n';
    length = (DWORD)(end - line);
    status = WriteFile(serial, line, length, &written, NULL) && written == length ? 0 : 3;
    CloseHandle(serial);
    ExitProcess(n ? (DWORD)status : 4);
}
