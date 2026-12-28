/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * RUNOUT file command: runs a Windows program with its standard output in
 * a file, waits for it and ends with its exit code. COMMAND.COM of Windows
 * 95 does not wait for a program with a window, and what a redirection
 * gives one is not relied on.
 */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    char *p = GetCommandLineA(), path[MAX_PATH];
    SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
    STARTUPINFOA start = { sizeof(start) };
    PROCESS_INFORMATION process;
    DWORD code;
    int n = 0;

    while (*p && *p != ' ') p++;
    while (*p == ' ') p++;
    while (*p && *p != ' ' && n < MAX_PATH - 1) path[n++] = *p++;
    path[n] = 0;
    while (*p == ' ') p++;
    if (!n || !*p) return 255;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdOutput = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, NULL);
    if (start.hStdOutput == INVALID_HANDLE_VALUE) return 254;
    start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    start.hStdError = start.hStdOutput;
    if (!CreateProcessA(NULL, p, NULL, NULL, TRUE, 0, NULL, NULL, &start, &process)) return 253;
    WaitForSingleObject(process.hProcess, INFINITE);
    if (!GetExitCodeProcess(process.hProcess, &code)) code = 252;
    printf("exit %lu\n", code);
    return (int)code;
}
