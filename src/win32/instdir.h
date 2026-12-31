/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The folder a user chose for RDC WinHID on Windows NT 3.1 to 7, which Setup
 * names in the registry (record 0050). For the programs that start another one
 * of it and are not in it themselves, or must not trust their own place. */
#ifndef RDC_INSTDIR_H
#define RDC_INSTDIR_H
#include <windows.h>

#define INSTDIR_LONGEST 80

/* folder has room for MAX_PATH. 0: none is named, so it is the default. */
static int instdir_named(char *folder)
{
    /* 0x100: the 64-bit view, where Setup writes on 64-bit Windows. */
    static const REGSAM views[] = { KEY_QUERY_VALUE, KEY_QUERY_VALUE | 0x100 };
    unsigned i;
    for (i = 0; i < 2; ++i) {
        DWORD type = 0, size = MAX_PATH - 1, version = GetVersion();
        HKEY key;
        LONG status;
        if (i && ((version & 0xFF) < 5 || (version & 0xFFFF) == 5))
            break;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\RDC\\WinHid Setup", 0, views[i], &key) !=
            ERROR_SUCCESS)
            continue;
        status = RegQueryValueExA(key, "Folder", NULL, &type, (BYTE *)folder, &size);
        RegCloseKey(key);
        if (status != ERROR_SUCCESS || type != REG_SZ || size >= MAX_PATH)
            continue;
        folder[size] = 0;
        size = (DWORD)lstrlenA(folder);
        if (size > 3 && size <= INSTDIR_LONGEST && folder[1] == ':' && folder[2] == '\\' &&
            folder[size - 1] != '\\')
            return 1;
    }
    return 0;
}
#endif
