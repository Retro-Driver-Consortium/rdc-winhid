/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "setupcore.h"
#include "calkeep.h"

/* The keys are named in full here and nowhere in Setup's record: a binding
 * can be longer than a record's name. */
#define SERVICES "SYSTEM\\CurrentControlSet\\Services\\"
/* Outside every key Setup creates, so none of them has a subkey of ours when
 * it is deleted. */
#define STORE "SOFTWARE\\RDC WinHID calibration\\"
#define KEEP_PATH 512
#define KEEP_NAME 256
#define KEEP_DATA 1024
#define KEEP_DEPTH 4

static const struct kept {
    unsigned driver;
    const char *service, *parameters, *store;
} kept[] = {
    { CMP_PS2, SERVICES "RDCPS2", SERVICES "RDCPS2\\Parameters", STORE "RDCPS2" },
    { CMP_HIDI, SERVICES "RDCHIDI", SERVICES "RDCHIDI\\Parameters", STORE "RDCHIDI" },
    { CMP_HOSTED, SERVICES "WDMHOST\\Drivers\\RDCTOUCH",
      SERVICES "WDMHOST\\Drivers\\RDCTOUCH\\Parameters", STORE "RDCTOUCH" },
    { CMP_SERIAL, SERVICES "RDCTSER", SERVICES "RDCTSER\\Parameters", STORE "RDCTSER" },
};

static const char attribution[] = "LegacyConfigurationBinding";

static int joined(char *out, const char *key, const char *name)
{
    if (lstrlenA(key) + lstrlenA(name) + 2 > KEEP_PATH)
        return 0;
    lstrcpyA(out, key);
    lstrcatA(out, "\\");
    lstrcatA(out, name);
    return 1;
}

static int subkey(HKEY key, char *name)
{
    DWORD length = KEEP_NAME;
    FILETIME written;
    return RegEnumKeyExA(key, 0, name, &length, NULL, NULL, NULL, &written) == ERROR_SUCCESS;
}

/* Deletes a key and everything below it; NT deletes only a key without
 * subkeys. */
static int drop(HKEY root, const char *path, unsigned depth)
{
    char name[KEEP_NAME], child[KEEP_PATH];
    HKEY key;
    LONG error = RegOpenKeyExA(root, path, 0, KEY_READ, &key);
    if (error == ERROR_FILE_NOT_FOUND)
        return 1;
    if (error != ERROR_SUCCESS)
        return 0;
    while (depth < KEEP_DEPTH && subkey(key, name))
        if (!joined(child, path, name) || !drop(root, child, depth + 1))
            break;
    RegCloseKey(key);
    return RegDeleteKeyA(root, path) == ERROR_SUCCESS;
}

/* Copies one value. A value that is there already stays when keep is set. */
static int put(HKEY key, const char *name, DWORD type, const BYTE *data, DWORD length, int keep)
{
    if (keep && RegQueryValueExA(key, name, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
        return 1;
    return RegSetValueExA(key, name, 0, type, data, length) == ERROR_SUCCESS;
}

/* Copies a key with its values and subkeys. 1 when everything is at to. */
static int copy_tree(HKEY root, const char *from, const char *to, int keep, unsigned depth)
{
    char name[KEEP_NAME], source_child[KEEP_PATH], target_child[KEEP_PATH];
    BYTE data[KEEP_DATA];
    DWORD i, length, size, type, disposition;
    FILETIME written;
    HKEY source, target;
    LONG error;
    int ok = 1;
    if (depth >= KEEP_DEPTH || RegOpenKeyExA(root, from, 0, KEY_READ, &source) != ERROR_SUCCESS)
        return 0;
    if (RegCreateKeyExA(root, to, 0, "", REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE, NULL,
                        &target, &disposition) != ERROR_SUCCESS) {
        RegCloseKey(source);
        return 0;
    }
    for (i = 0; ok; ++i) {
        length = sizeof(name);
        size = sizeof(data);
        error = RegEnumValueA(source, i, name, &length, NULL, &type, data, &size);
        if (error == ERROR_NO_MORE_ITEMS)
            break;
        ok = error == ERROR_SUCCESS && put(target, name, type, data, size, keep);
    }
    for (i = 0; ok; ++i) {
        length = sizeof(name);
        error = RegEnumKeyExA(source, i, name, &length, NULL, NULL, NULL, &written);
        if (error == ERROR_NO_MORE_ITEMS)
            break;
        ok = error == ERROR_SUCCESS && joined(source_child, from, name) &&
             joined(target_child, to, name) &&
             copy_tree(root, source_child, target_child, keep, depth + 1);
    }
    if (ok)
        ok = RegFlushKey(target) == ERROR_SUCCESS;
    RegCloseKey(target);
    RegCloseKey(source);
    return ok;
}

/* The source goes only when its copy is complete. 1 when nothing is left
 * that has no copy. */
static int move_tree(HKEY root, const char *from, const char *to, int keep, int forget)
{
    HKEY key;
    LONG error = RegOpenKeyExA(root, from, 0, KEY_READ, &key);
    if (error != ERROR_SUCCESS)
        return error == ERROR_FILE_NOT_FOUND;
    RegCloseKey(key);
    if (!copy_tree(root, from, to, keep, 0))
        return 0;
    if (forget)
        drop(root, from, 0);
    return 1;
}

static int move_value(HKEY root, const char *from, const char *to, const char *name, int keep,
                      int forget)
{
    BYTE data[KEEP_DATA];
    DWORD size = sizeof(data), type, disposition;
    HKEY source, target;
    LONG error = RegOpenKeyExA(root, from, 0, KEY_READ | KEY_SET_VALUE, &source);
    int ok = 0;
    if (error != ERROR_SUCCESS)
        return error == ERROR_FILE_NOT_FOUND;
    error = RegQueryValueExA(source, name, NULL, &type, data, &size);
    if (error == ERROR_FILE_NOT_FOUND)
        ok = 1;
    else if (error == ERROR_SUCCESS &&
             RegCreateKeyExA(root, to, 0, "", REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE,
                             NULL, &target, &disposition) == ERROR_SUCCESS) {
        ok = put(target, name, type, data, size, keep) && RegFlushKey(target) == ERROR_SUCCESS;
        if (ok && forget)
            RegDeleteValueA(source, name);
        RegCloseKey(target);
    }
    RegCloseKey(source);
    return ok;
}

int calkeep_set_aside(HKEY root, unsigned drivers)
{
    char from[KEEP_PATH], to[KEEP_PATH];
    unsigned i;
    int ok = 1;
    for (i = 0; i < sizeof(kept) / sizeof(kept[0]); ++i) {
        const struct kept *k = &kept[i];
        if (!(drivers & k->driver))
            continue;
        if (!joined(from, k->parameters, "Calibration") || !joined(to, k->store, "Calibration") ||
            !move_tree(root, from, to, 0, 1))
            ok = 0;
        if (!move_value(root, k->parameters, k->store, attribution, 0, 1))
            ok = 0;
        /* What a driver last reported; it writes it again. */
        if (joined(from, k->parameters, "CalibrationStatus"))
            drop(root, from, 0);
    }
    return ok;
}

static int there(HKEY root, const char *path)
{
    HKEY key;
    if (RegOpenKeyExA(root, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return 0;
    RegCloseKey(key);
    return 1;
}

/* A service the SCM will delete at the next start takes what is put into it. */
static int stays(HKEY root, const char *service)
{
    DWORD flag = 0, size = sizeof(flag), type;
    HKEY key;
    if (RegOpenKeyExA(root, service, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExA(key, "DeleteFlag", NULL, &type, (BYTE *)&flag, &size) != ERROR_SUCCESS)
        flag = 0;
    RegCloseKey(key);
    return !flag;
}

void calkeep_put_back(HKEY root, unsigned drivers, int forget)
{
    char from[KEEP_PATH], to[KEEP_PATH];
    unsigned i;
    for (i = 0; i < sizeof(kept) / sizeof(kept[0]); ++i) {
        const struct kept *k = &kept[i];
        /* Setup makes the Parameters key; a fit put back ahead of it would
         * make a change that waits for that step fail. */
        if (!(drivers & k->driver) || !stays(root, k->service) || !there(root, k->parameters))
            continue;
        if (joined(from, k->store, "Calibration") && joined(to, k->parameters, "Calibration"))
            move_tree(root, from, to, 1, forget);
        move_value(root, k->store, k->parameters, attribution, 1, forget);
    }
}

void calkeep_purge(HKEY root, unsigned drivers)
{
    unsigned i;
    for (i = 0; i < sizeof(kept) / sizeof(kept[0]); ++i)
        if (drivers & kept[i].driver)
            drop(root, kept[i].store, 0);
}
