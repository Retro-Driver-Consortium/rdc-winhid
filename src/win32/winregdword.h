/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_WINREGDWORD_H
#define RDCH_WINREGDWORD_H

static DWORD ReadDword(HKEY key, const char *name, DWORD fallback)
{
    DWORD type, value, size = sizeof(value);

    if (key && RegQueryValueExA(key, name, NULL, &type, (BYTE *)&value, &size) == ERROR_SUCCESS &&
        type == REG_DWORD && size == sizeof(value))
        return value;
    return fallback;
}

#endif
