/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>

static BOOL stamp(LPCSTR path, DWORD tick)
{
    char line[16];
    int length;
    HFILE file = _lcreat(path, 0);

    if (file == HFILE_ERROR) return FALSE;
    length = wsprintf(line, "%lu\r\n", tick);
    length = _lwrite(file, line, length) == length;
    return _lclose(file) != HFILE_ERROR && length;
}

int PASCAL WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    DWORD seconds = 0, digit, start, end;
    BOOL logging, have_seconds = FALSE;

    (void)instance;
    (void)previous;
    (void)show;
    while (*command == ' ' || *command == '\t') ++command;
    while (*command >= '0' && *command <= '9') {
        have_seconds = TRUE;
        digit = *command++ - '0';
        if (seconds > (0xFFFFFFFFUL / 1000UL - digit) / 10UL) return 2;
        seconds = seconds * 10UL + digit;
    }
    if (*command && *command != ' ' && *command != '\t') return 2;
    while (*command == ' ' || *command == '\t') ++command;
    logging = lstrcmp(command, "log") == 0;
    if (*command && !logging) return 2;
    if (!have_seconds) seconds = 8;

    start = GetTickCount();
    if (logging && !stamp("C:\\E0\\BSTART.TXT", start)) return 1;
    /* Keep the Win16 mutex for the whole stimulus window. */
    do {
        end = GetTickCount();
    } while (end - start < seconds * 1000UL);
    if (logging && !stamp("C:\\E0\\BEND.TXT", end)) return 1;
    return 0;
}
