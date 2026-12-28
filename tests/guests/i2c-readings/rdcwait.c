/* SPDX-License-Identifier: GPL-2.0-or-later */
/* RDCWAIT.EXE seconds - sleep for NT 4.0 guests without a working ping. */
#include <windows.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    Sleep(argc > 1 ? (DWORD)atoi(argv[1]) * 1000 : 1000);
    return 0;
}
