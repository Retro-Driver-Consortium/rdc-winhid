/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The touch pad page's settings: which each driver reads, where it stores
 * them, and how they are read and written. */
#ifndef CF_PADSET_H
#define CF_PADSET_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "padmodel.h"

#define PADSET_KEYS 32
#define PADSET_PATH 128

/* One storage place found on this computer. */
struct padset_device {
    unsigned place;
    int pad, stick;
    /* Registry keys under HKEY_LOCAL_MACHINE. More than one only for USB
     * pads on Windows 95, 98 and Me, which each have a key. */
    unsigned keys;
    char key[PADSET_KEYS][PADSET_PATH];
};

/* The registry, as the host test replaces it. */
struct padset_registry {
    void *context;
    LONG (*open)(void *, const char *path, REGSAM access, int create, HKEY *key);
    void (*close)(void *, HKEY);
    LONG (*query)(void *, HKEY, const char *name, DWORD *type, BYTE *data, DWORD *size);
    LONG (*set)(void *, HKEY, const char *name, DWORD type, const BYTE *data, DWORD size);
    LONG (*remove)(void *, HKEY, const char *name);
};

extern const struct padset_registry padset_windows_registry;

unsigned padset_fields(const struct padset_device *, const struct padset_system *);
/* The key path of a place; USB pads on 9x are found by the caller instead. */
int padset_key(unsigned place, const struct padset_system *, char *path);
void padset_load(const struct padset_registry *, const struct padset_device *,
                 const struct padset_system *, struct padset_values *);
/* ERROR_SUCCESS when the caller may write this place. */
LONG padset_access(const struct padset_registry *, const struct padset_device *,
                   const struct padset_system *);
/* Writes what differs between before and after among the fields. defaults
 * says Restore defaults was used: the NT drivers then also get the power-on
 * values of the stick settings the page does not show, where one is set, and
 * RDCHID, which takes a missing value as its default, has the values left at
 * their default deleted. */
LONG padset_save(const struct padset_registry *, const struct padset_device *,
                 const struct padset_system *, const struct padset_values *before,
                 const struct padset_values *after, int defaults);
#endif
