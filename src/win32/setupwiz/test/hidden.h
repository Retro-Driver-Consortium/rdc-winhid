/* SPDX-License-Identifier: GPL-2.0-or-later */
/* For host tests that open windows: the test runs itself again on a desktop of
 * its own, which is never shown, with no error boxes and a time limit. */
#ifndef RDC_TEST_HIDDEN_H
#define RDC_TEST_HIDDEN_H

#define HIDDEN_LIMIT 60000

/* -1 in the run on the hidden desktop, which goes on with the test; else the
 * exit code for main. */
static int hidden_run(int argc)
{
    char desktop[64], line[MAX_PATH + 16];
    STARTUPINFOA start;
    PROCESS_INFORMATION child;
    DWORD code = 1;
    HDESK own;

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    if (argc > 1)
        return -1;
    wsprintfA(desktop, "rdctest%lu", GetCurrentProcessId());
    own = CreateDesktopA(desktop, NULL, NULL, 0, GENERIC_ALL, NULL);
    line[0] = '"';
    if (!own || !GetModuleFileNameA(NULL, line + 1, MAX_PATH)) {
        printf("FAIL: no hidden desktop\n");
        return 1;
    }
    lstrcatA(line, "\" hidden");
    ZeroMemory(&start, sizeof(start));
    start.cb = sizeof(start);
    start.lpDesktop = desktop;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    if (!CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &start, &child)) {
        printf("FAIL: the hidden run did not start\n");
        CloseDesktop(own);
        return 1;
    }
    if (WaitForSingleObject(child.hProcess, HIDDEN_LIMIT) != WAIT_OBJECT_0) {
        printf("FAIL: the test did not end in time\n");
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, 5000);
    } else
        GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    CloseDesktop(own);
    return (int)code;
}

#endif
