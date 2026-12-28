/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A stand-in for RDCHDI.EXE in t_s9xwin.c: a helper that never ends by
   itself, as one waiting on a Windows dialog does. For an index job it
   first writes the END line of its result. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    char line[400], result[400];
    int index = 0;
    FILE *f = argc > 2 ? fopen(argv[2], "r") : NULL;

    result[0] = 0;
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strcmp(line, "JOB index")) index = 1;
        if (!strncmp(line, "RESULT ", 7)) strcpy(result, line + 7);
    }
    if (f) fclose(f);
    if (index && result[0] && (f = fopen(result, "w")) != NULL) {
        fputs("RESULT indexed\nEND\n", f);
        fclose(f);
    }
    Sleep(600000);
    return 0;
}
