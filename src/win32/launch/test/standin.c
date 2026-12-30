/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Stands in for a package Setup in the host test: writes what it was given
   to standard output and ends with the code the test asks for. It opens no
   window. */
#include <windows.h>

static void put(const char *text)
{
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, lstrlenA(text), &written, NULL);
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "\n", 1, &written, NULL);
}

void __stdcall RdcStandinEntry(void)
{
    static char text[33000];
    char *p;
    unsigned code = 0;

    GetModuleFileNameA(NULL, text, sizeof(text));
    put(text);
    GetCurrentDirectoryA(sizeof(text), text);
    put(text);
    put(GetCommandLineA());
    /* Whether the launcher handed its standard handles on. */
    text[0] = 0;
    if (GetEnvironmentVariableA("RDC_STANDIN_SEEN", text, sizeof(text))) {
        STARTUPINFOA start;
        HANDLE file = CreateFileA(text, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        DWORD written;
        const char *how;
        GetStartupInfoA(&start);
        how = start.dwFlags & STARTF_USESTDHANDLES ? "handed" : "kept";
        WriteFile(file, how, lstrlenA(how), &written, NULL);
        CloseHandle(file);
    }
    text[0] = 0;
    GetEnvironmentVariableA("RDC_STANDIN_EXIT", text, sizeof(text));
    for (p = text; *p >= '0' && *p <= '9'; ++p)
        code = code * 10 + (unsigned)(*p - '0');
    ExitProcess(code);
}
