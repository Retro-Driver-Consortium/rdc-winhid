/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * PMGROUPS.EXE OUTFILE : what Program Manager answers for the groups that
 * Setup fills (its group list, "RDC WinHID" and "Startup"), and whether the
 * status program's helper runs. It only asks. Built as the probe of
 * ../progman-readings, with user32, kernel32 and no C runtime.
 */
#include <windows.h>
#include <ddeml.h>

static HANDLE out;
static DWORD instance;

static void line(const char *text, const char *more)
{
    DWORD n;
    WriteFile(out, text, lstrlenA(text), &n, NULL);
    WriteFile(out, more, lstrlenA(more), &n, NULL);
    WriteFile(out, "\r\n", 2, &n, NULL);
}

static HDDEDATA CALLBACK callback(UINT type, UINT fmt, HCONV conv, HSZ a, HSZ b, HDDEDATA data,
                                  DWORD c, DWORD d)
{
    (void)type; (void)fmt; (void)conv; (void)a; (void)b; (void)data; (void)c; (void)d;
    return NULL;
}

static void ask(HCONV conv, const char *item)
{
    HSZ name = DdeCreateStringHandleA(instance, item, CP_WINANSI);
    HDDEDATA data = DdeClientTransaction(NULL, 0, conv, name, CF_TEXT, XTYP_REQUEST, 10000, NULL);
    static char text[16384];
    char *p, *start;
    DWORD n;

    if (!data) {
        line("PM none ", item);
    } else {
        line("PM group ", item);
        n = DdeGetData(data, (LPBYTE)text, sizeof(text) - 1, 0);
        text[n] = 0;
        for (p = start = text; *p; p++)
            if (*p == '\r' || *p == '\n') {
                *p = 0;
                if (*start) line("PM   ", start);
                start = p + 1;
            }
        if (*start) line("PM   ", start);
        DdeFreeDataHandle(data);
    }
    DdeFreeStringHandle(instance, name);
}

void WINAPI ProbeEntry(void)
{
    char *p = GetCommandLineA();
    HSZ service;
    HCONV conv;

    if (*p == '"') {
        for (p++; *p && *p != '"'; p++) {}
        if (*p) p++;
    } else {
        for (; *p && *p != ' '; p++) {}
    }
    while (*p == ' ') p++;
    out = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE)
        ExitProcess(2);
    line("PM helper ", FindWindowA("RdcHidMon", NULL) ? "runs" : "absent");
    if (DdeInitializeA(&instance, callback, APPCMD_CLIENTONLY, 0) != DMLERR_NO_ERROR)
        ExitProcess(3);
    service = DdeCreateStringHandleA(instance, "PROGMAN", CP_WINANSI);
    conv = DdeConnect(instance, service, service, NULL);
    if (!conv) {
        line("PM no answer", "");
        ExitProcess(4);
    }
    ask(conv, "PROGMAN");
    ask(conv, "RDC WinHID");
    ask(conv, "Startup");
    DdeDisconnect(conv);
    DdeUninitialize(instance);
    CloseHandle(out);
    ExitProcess(0);
}
